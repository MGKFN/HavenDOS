#include "javascript.h"
#include "../../../third_party/duktape/duktape.h"
#include <haven.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define JS_MEMORY (8u * 1024u * 1024u)
#define JS_INTERRUPTS 256
#define JS_SOURCE (32 * 1024)
typedef union { size_t size; long double align; } allocation;
typedef struct {
    hb_js_state *state;
    hb_dom *dom;
    size_t used;
    int interrupts, work;
} js_context;
static hb_response script_response;

static void *js_alloc(void *ud,size_t n) {
    js_context *c=ud;
    if(!n || n>JS_MEMORY-sizeof(allocation) || n+sizeof(allocation)>JS_MEMORY-c->used)return 0;
    allocation *p=malloc(n+sizeof *p);
    if(!p)return 0;
    p->size=n;c->used+=n+sizeof *p;return p+1;
}
static void js_free(void *ud,void *ptr) {
    if(!ptr)return;
    js_context *c=ud;allocation *p=(allocation *)ptr-1;
    c->used-=p->size+sizeof *p;free(p);
}
static void *js_realloc(void *ud,void *ptr,size_t n) {
    if(!ptr)return js_alloc(ud,n);
    if(!n){js_free(ud,ptr);return 0;}
    js_context *c=ud;allocation *p=(allocation *)ptr-1;
    size_t old=p->size;
    if(n>JS_MEMORY-sizeof *p || (n>old && n-old>JS_MEMORY-c->used))return 0;
    p=realloc(p,n+sizeof *p);if(!p)return 0;
    c->used=c->used-old+n;p->size=n;return p+1;
}
static void js_fatal(void *ud,const char *message) {
    (void)ud;(void)message;abort();
}
int hb_duk_interrupt(void *ud) {
    js_context *c=ud;
    if(++c->interrupts>JS_INTERRUPTS){c->state->timed_out=1;return 1;}
    return 0;
}
double hb_duk_cbrt(double x) { return x<0?-pow(-x,1.0/3.0):pow(x,1.0/3.0); }
/* The SDK clock has second precision. Interpret its calendar as UTC. */
double hb_duk_now(void) {
    hv_date d=hv_now();int y=d.year,m=d.month;
    if(y<1970 || y>9999 || m<1 || m>12)return 0;
    int days=0;
    for(int i=1970;i<y;++i)days+=365+(i%4==0 && (i%100!=0 || i%400==0));
    static const int month[]={31,28,31,30,31,30,31,31,30,31,30,31};
    for(int i=1;i<m;++i)days+=month[i-1]+(i==2 && y%4==0 && (y%100!=0 || y%400==0));
    days+=d.day>0?d.day-1:0;
    return ((double)days*86400+d.hour*3600+d.minute*60+d.second)*1000;
}
static js_context *context(duk_context *ctx) {
    duk_memory_functions f;duk_get_memory_functions(ctx,&f);return f.udata;
}
static int dom_budget(duk_context *ctx,js_context *c) {
    if(c->work>1000000-c->dom->count) {
        c->state->timed_out=1;
        duk_error(ctx,DUK_ERR_RANGE_ERROR,"DOM operation limit");
        return 0;
    }
    c->work+=c->dom->count;return 1;
}
/* Only elements with text-only children may be changed. Detached subtrees
   remain owned by the document arena, so arbitrary DOM surgery is avoided. */
static int set_text(hb_dom *d,int node,const char *text,int len) {
    if(node<=0 || node>=d->count || len<0 || len>=256)return 0;
    int first=d->nodes[node].first;
    for(int i=first;i>=0;i=d->nodes[i].next)
        if(strcmp(d->nodes[i].tag,"#text"))return 0;
    int offset=hb_dom_string(d,text,len);if(!offset)return 0;
    if(first<0)first=hb_dom_add(d,node,"#text");
    if(first<0)return 0;
    d->nodes[first].text=offset;
    for(int i=d->nodes[first].next;i>=0;i=d->nodes[i].next)d->nodes[i].text=0;
    return 1;
}
void hb_js_replay(const hb_js_state *s,hb_dom *d) {
    for(int i=0;i<s->count;++i)
        set_text(d,s->changes[i].node,s->changes[i].text,(int)strlen(s->changes[i].text));
}
static duk_ret_t get_text(duk_context *ctx) {
    js_context *c=context(ctx);char text[256];
    if(!dom_budget(ctx,c))return 0;
    hb_dom_text_content(c->dom,duk_get_current_magic(ctx),text,sizeof text);
    duk_push_string(ctx,text);return 1;
}
static duk_ret_t put_text(duk_context *ctx) {
    js_context *c=context(ctx);int node=duk_get_current_magic(ctx);
    if(!dom_budget(ctx,c))return 0;
    duk_size_t len;const char *text=duk_to_lstring(ctx,0,&len);
    if(len>=256 || memchr(text,0,len))return 0;
    int slot=0;
    while(slot<c->state->count && c->state->changes[slot].node!=node)++slot;
    if(slot>=HB_JS_CHANGES || !set_text(c->dom,node,text,(int)len))return 0;
    if(slot==c->state->count)++c->state->count;
    c->state->changes[slot].node=node;
    memcpy(c->state->changes[slot].text,text,len);c->state->changes[slot].text[len]=0;
    return 0;
}
static duk_ret_t get_id(duk_context *ctx) {
    js_context *c=context(ctx);const char *id=duk_require_string(ctx,0);
    if(!dom_budget(ctx,c))return 0;
    for(int i=1;i<c->dom->count;++i) {
        if(!c->dom->nodes[i].id[0] || strcmp(c->dom->nodes[i].id,id))continue;
        duk_push_object(ctx);duk_push_string(ctx,"textContent");
        duk_push_c_function(ctx,get_text,0);duk_set_magic(ctx,-1,i);
        duk_push_c_function(ctx,put_text,1);duk_set_magic(ctx,-1,i);
        duk_def_prop(ctx,-4,DUK_DEFPROP_HAVE_GETTER|DUK_DEFPROP_HAVE_SETTER);
        return 1;
    }
    duk_push_null(ctx);return 1;
}
static duk_ret_t console_log(duk_context *ctx) {
    js_context *c=context(ctx);
    const char *s=duk_safe_to_string(ctx,0);
    strncpy(c->state->console,s,sizeof c->state->console-1);
    c->state->console[sizeof c->state->console-1]=0;return 0;
}
static int same_origin(const hb_url *a,const hb_url *b) {
    return a->secure==b->secure && a->port==b->port && !strcmp(a->host,b->host);
}
static int script_type(const char *s) {
    return !s[0] || !strcmp(s,"text/javascript") || !strcmp(s,"application/javascript") ||
        !strcmp(s,"text/ecmascript") || !strcmp(s,"application/ecmascript");
}
void hb_js_run(hb_js_state *s,hb_dom *d,const hb_url *base,hb_shield *shield) {
    if(s->initialized){hb_js_replay(s,d);return;}
    s->initialized=1;
    int count=d->count,found=0;
    for(int i=0;i<count;++i)if(!strcmp(d->nodes[i].tag,"script") && script_type(d->nodes[i].type)){found=1;break;}
    if(!found)return;
    js_context c={s,d,0,0,0};
    duk_context *ctx=duk_create_heap(js_alloc,js_realloc,js_free,&c,js_fatal);
    if(!ctx){s->failed++;return;}
    /* Do not expose Duktape's native finalizer and debug hooks to pages. */
    duk_push_global_object(ctx);duk_del_prop_string(ctx,-1,"Duktape");duk_pop(ctx);
    duk_push_object(ctx);duk_push_c_function(ctx,get_id,1);duk_put_prop_string(ctx,-2,"getElementById");
    duk_put_global_string(ctx,"document");
    duk_push_object(ctx);duk_push_c_function(ctx,console_log,1);duk_put_prop_string(ctx,-2,"log");
    duk_put_global_string(ctx,"console");
    for(int i=0;i<count && s->scripts<4 && !s->timed_out;++i) {
        const hb_node *n=&d->nodes[i];
        if(strcmp(n->tag,"script") || !script_type(n->type))continue;
        ++s->scripts;
        const char *source=0;int len=0;
        if(n->href) {
            char url[HB_URL_CAP];hb_url target,final;
            if(!hb_url_resolve(base,d->text+n->href,url,sizeof url) || !hb_url_parse(url,&target) ||
               !same_origin(base,&target) || !hb_fetch_same_origin(&script_response,url,shield,base) ||
               !hb_url_parse(script_response.url,&final) || !same_origin(base,&final) ||
               script_response.length>JS_SOURCE) {++s->failed;continue;}
            char *type=script_response.type;int k=0;
            while(type[k] && type[k]!=';' && type[k]!=' ')++k;
            type[k]=0;
            if(!type[0] || !script_type(type)){++s->failed;continue;}
            source=script_response.body;len=script_response.length;
        } else if(n->text) {source=d->text+n->text;len=(int)strlen(source);}
        if(!source || len>JS_SOURCE){++s->failed;continue;}
        if(duk_peval_lstring(ctx,source,(duk_size_t)len)!=0)++s->failed;
        duk_pop(ctx);
    }
    duk_destroy_heap(ctx);
    memset(&script_response,0,sizeof script_response);
}

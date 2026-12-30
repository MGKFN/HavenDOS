#include "forms.h"
#include <string.h>
void hb_forms_init(hb_forms *f,const hb_dom *d) {
    memset(f,0,sizeof *f);f->focus=-1;f->initialized=1;
    for(int i=0;i<d->count && f->count<HB_FIELDS;++i) {
        const hb_node *n=&d->nodes[i];
        if(strcmp(n->tag,"input") && strcmp(n->tag,"button"))continue;
        hb_field *v=&f->fields[f->count++];v->node=i;
        if(n->value) {
            strncpy(v->value,d->text+n->value,sizeof v->value-1);
        }
    }
}
int hb_form_index(const hb_forms *f,int node) {
    for(int i=0;i<f->count;++i)if(f->fields[i].node==node)return i;
    return -1;
}
static int encode(char *out,int cap,int *at,const char *s) {
    const char *hex="0123456789ABCDEF";
    while(*s) {
        unsigned char c=(unsigned char)*s++;
        int safe=(c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.'||c=='~';
        if(*at+(safe?1:3)>=cap)return 0;
        if(safe)out[(*at)++]=(char)c;
        else {out[(*at)++]='%';out[(*at)++]=hex[c>>4];out[(*at)++]=hex[c&15];}
    }
    out[*at]=0;return 1;
}
static int ancestor(const hb_dom *d,int i) {
    for(int p=d->nodes[i].parent;p>=0;p=d->nodes[p].parent)
        if(!strcmp(d->nodes[p].tag,"form"))return p;
    return -1;
}
int hb_form_submit(const hb_forms *f,const hb_dom *d,int node,const hb_url *base,char *out,int cap) {
    if(node<0 || node>=d->count || cap<2)return 0;
    int form=ancestor(d,node);
    if(form<0)return 0;
    const hb_node *a=&d->nodes[form];
    if(a->method[0] && strcmp(a->method,"get"))return 0;
    char target[HB_URL_CAP];hb_url u;
    if(a->href && d->text[a->href]) {
        if(!hb_url_resolve(base,d->text+a->href,target,sizeof target))return 0;
    } else strcpy(target,base->full);
    if(!hb_url_parse(target,&u) || u.secure!=base->secure || u.port!=base->port || strcmp(u.host,base->host))return 0;
    if(strlen(u.full)>=(size_t)cap-1)return 0;
    strcpy(out,u.full);int at=(int)strlen(out), query=strchr(out,'?')!=0;
    for(int i=0;i<f->count;++i) {
        const hb_node *n=&d->nodes[f->fields[i].node];
        if(ancestor(d,f->fields[i].node)!=form)continue;
        if(!strcmp(n->type,"password"))return 0;
        if(!n->name || !strcmp(n->type,"submit") || !strcmp(n->tag,"button"))continue;
        if(at+2>=cap)return 0;
        out[at++]=query?'&':'?';query=1;out[at]=0;
        if(!encode(out,cap,&at,d->text+n->name) || at+1>=cap)return 0;
        out[at++]='=';out[at]=0;
        if(!encode(out,cap,&at,f->fields[i].value))return 0;
    }
    return 1;
}

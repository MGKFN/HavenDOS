#include "forms.h"
#include <string.h>
int hb_form_kind(const hb_dom *d,int node) {
    if(node<0 || node>=d->count)return HB_FIELD_DISABLED;
    const hb_node *n=&d->nodes[node];
    if(n->flags&HB_DISABLED)return HB_FIELD_DISABLED;
    if(!strcmp(n->tag,"textarea"))return HB_FIELD_TEXTAREA;
    if(!strcmp(n->tag,"select"))return HB_FIELD_SELECT;
    if(!strcmp(n->type,"button"))return HB_FIELD_DISABLED;          /* it only does something with a script */
    if(!strcmp(n->tag,"button"))return !strcmp(n->type,"reset")?HB_FIELD_DISABLED:HB_FIELD_SUBMIT;
    if(!strcmp(n->type,"password"))return HB_FIELD_PASSWORD;
    if(!strcmp(n->type,"submit") || !strcmp(n->type,"image"))return HB_FIELD_SUBMIT;
    if(!strcmp(n->type,"checkbox"))return HB_FIELD_CHECK;
    if(!strcmp(n->type,"radio"))return HB_FIELD_RADIO;
    if(!strcmp(n->type,"hidden"))return HB_FIELD_HIDDEN;
    if(!strcmp(n->type,"reset") || !strcmp(n->type,"file"))return HB_FIELD_DISABLED;
    return HB_FIELD_TEXT;
}
/* Options may be nested in optgroups. Only count options belonging to this select. */
static int option_node(const hb_dom *d,int select,int ordinal) {
    if(select<0 || select>=d->count || ordinal<0 || ordinal>=32)return -1;
    for(int i=select+1;i<d->count;++i) {
        if(strcmp(d->nodes[i].tag,"option"))continue;
        int p=d->nodes[i].parent;
        while(p>=0 && strcmp(d->nodes[p].tag,"select"))p=d->nodes[p].parent;
        if(p==select && ordinal--==0)return i;
    }
    return -1;
}
int hb_form_option(const hb_dom *d,int select,int ordinal,char *out,int cap) {
    int i=option_node(d,select,ordinal);
    if(i<0 || cap<=0)return 0;
    const hb_node *n=&d->nodes[i];
    if(n->value) {strncpy(out,d->text+n->value,(size_t)cap-1);out[cap-1]=0;}
    else hb_dom_text_content(d,i,out,cap);
    return 1;
}
int hb_form_option_text(const hb_dom *d,int select,int ordinal,char *out,int cap) {
    int i=option_node(d,select,ordinal);char raw[256];
    if(i<0 || cap<=0)return 0;
    hb_dom_text_content(d,i,raw,sizeof raw);
    int k=0,gap=0;
    for(const char *p=raw;*p && k<cap-2;++p) {
        if((unsigned char)*p<=32){gap=k>0;continue;}
        if(gap){out[k++]=' ';gap=0;}
        out[k++]=*p;
    }
    out[k]=0;
    return k?1:hb_form_option(d,select,ordinal,out,cap);
}
int hb_form_select(hb_forms *f,const hb_dom *d,int field,int ordinal) {
    if(field<0 || field>=f->count)return 0;
    int node=f->fields[field].node,option=option_node(d,node,ordinal);
    if(hb_form_kind(d,node)!=HB_FIELD_SELECT || option<0 || (d->nodes[option].flags&HB_DISABLED))return 0;
    f->fields[field].selected=ordinal;
    return hb_form_option(d,node,ordinal,f->fields[field].value,sizeof f->fields[field].value);
}
void hb_form_toggle(hb_forms *f,const hb_dom *d,int field) {
    if(field<0 || field>=f->count)return;
    hb_field *v=&f->fields[field];const hb_node *n=&d->nodes[v->node];
    int kind=hb_form_kind(d,v->node);
    if(kind==HB_FIELD_CHECK)v->checked=!v->checked;
    if(kind!=HB_FIELD_RADIO)return;
    for(int i=0;i<f->count;++i) {
        const hb_node *other=&d->nodes[f->fields[i].node];
        if(hb_form_kind(d,f->fields[i].node)==HB_FIELD_RADIO && n->name && other->name &&
           !strcmp(d->text+n->name,d->text+other->name)) {
            int a=n->parent,b=other->parent;
            while(a>=0 && strcmp(d->nodes[a].tag,"form"))a=d->nodes[a].parent;
            while(b>=0 && strcmp(d->nodes[b].tag,"form"))b=d->nodes[b].parent;
            if(a==b)f->fields[i].checked=0;
        }
    }
    v->checked=1;
}
void hb_forms_init(hb_forms *f,const hb_dom *d) {
    memset(f,0,sizeof *f);f->focus=-1;f->initialized=1;
    for(int i=0;i<d->count && f->count<HB_FIELDS;++i) {
        const hb_node *n=&d->nodes[i];
        if(strcmp(n->tag,"input") && strcmp(n->tag,"button") && strcmp(n->tag,"textarea") && strcmp(n->tag,"select"))continue;
        hb_field *v=&f->fields[f->count++];v->node=i;
        v->checked=(n->flags&HB_CHECKED)!=0;
        if(n->value) {
            strncpy(v->value,d->text+n->value,sizeof v->value-1);
        }
        if(!strcmp(n->tag,"textarea") || (!strcmp(n->tag,"button") && !n->value))
            hb_dom_text_content(d,i,v->value,sizeof v->value);
        if(!strcmp(n->tag,"select")) {
            int chosen=-1;
            for(int j=0;;++j) {
                int opt=option_node(d,i,j);if(opt<0)break;
                if(!(d->nodes[opt].flags&HB_DISABLED) && (chosen<0 || (d->nodes[opt].flags&HB_SELECTED)))chosen=j;
            }
            if(chosen>=0)hb_form_select(f,d,f->count-1,chosen);
        }
    }
}
int hb_form_index(const hb_forms *f,int node) {
    for(int i=0;i<f->count;++i)if(f->fields[i].node==node)return i;
    return -1;
}
int hb_form_label(const hb_forms *f,const hb_dom *d,int label) {
    if(label<0 || label>=d->count)return -1;
    const hb_node *l=&d->nodes[label];
    for(int i=0;i<f->count;++i) {
        const hb_node *n=&d->nodes[f->fields[i].node];
        if(l->href && n->id[0] && !strcmp(d->text+l->href,n->id))return i;
        if(!l->href)for(int p=n->parent;p>=0;p=d->nodes[p].parent)if(p==label)return i;
    }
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
    strcpy(out,u.full);
    char *end=strchr(out,'#');if(end)*end=0;
    end=strchr(out,'?');if(end)*end=0;
    int at=(int)strlen(out),query=0;
    for(int i=0;i<f->count;++i) {
        const hb_node *n=&d->nodes[f->fields[i].node];
        if(ancestor(d,f->fields[i].node)!=form)continue;
        int kind=hb_form_kind(d,f->fields[i].node);
        if(kind==HB_FIELD_PASSWORD)return 0;
        if(!n->name || (kind==HB_FIELD_SUBMIT && f->fields[i].node!=node) || kind==HB_FIELD_DISABLED ||
           ((kind==HB_FIELD_CHECK || kind==HB_FIELD_RADIO) && !f->fields[i].checked))continue;
        if(at+2>=cap)return 0;
        out[at++]=query?'&':'?';query=1;out[at]=0;
        if(!encode(out,cap,&at,d->text+n->name) || at+1>=cap)return 0;
        out[at++]='=';out[at]=0;
        const char *value=f->fields[i].value;
        if(kind==HB_FIELD_SUBMIT)value=n->value?d->text+n->value:"";
        if(!n->value && (kind==HB_FIELD_CHECK || kind==HB_FIELD_RADIO))value="on";
        if(!encode(out,cap,&at,value))return 0;
    }
    return 1;
}

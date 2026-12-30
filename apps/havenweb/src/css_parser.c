#include "css_parser.h"
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#define FG 1u
#define BG 2u
#define SIZE 4u
#define BOLD 8u
#define MARGIN 16u
#define PAD 32u
#define BORDER 64u
#define ALIGN 128u
#define HIDDEN 256u
static int eq(const char *a, const char *b) { return !strcmp(a,b); }
static int number(const char *s) {
    int n=0;
    if(*s=='-')return -1;
    while(*s>='0' && *s<='9') {
        if(n>100)return 101;
        n=n*10+*s++-'0';
    }
    return n;
}
static int hex(char c) {
    if (c >= '0' && c <= '9') return c-'0';
    if (c >= 'a' && c <= 'f') return c-'a'+10;
    if (c >= 'A' && c <= 'F') return c-'A'+10;
    return -1;
}
static int color(const char *v, unsigned *out) {
    if (*v == '#') {
        int n = (int)strlen(++v); unsigned x = 0;
        if (n != 3 && n != 6) return 0;
        for (int i = 0; i < n; ++i) {
            int h = hex(v[i]); if (h < 0) return 0;
            x = (x << 4) | (unsigned)h;
        }
        if (n == 3) x = ((x & 0xf00) << 12) | ((x & 0xf00) << 8) |
                         ((x & 0xf0) << 8) | ((x & 0xf0) << 4) | ((x & 15) << 4) | (x & 15);
        *out = x; return 1;
    }
    static const struct { const char *name; unsigned rgb; } names[] = {
        {"black",0x000000},{"white",0xffffff},{"red",0xff0000},{"blue",0x0000ff},
        {"green",0x008000},{"gray",0x808080},{"yellow",0xffff00},{"navy",0x000080}
    };
    for (unsigned i=0;i<sizeof names/sizeof names[0];++i)
        if (eq(v,names[i].name)) { *out=names[i].rgb; return 1; }
    return 0;
}
static unsigned declarations(const char *p, int len, hb_style *s) {
    unsigned m = 0;
    while (len > 0) {
        int n=0; while (n<len && p[n]!=';') ++n;
        char item[192]; int take=n < (int)sizeof item-1 ? n : (int)sizeof item-1;
        memcpy(item,p,(size_t)take); item[take]=0;
        p += n < len ? n+1 : n; len -= n < len ? n+1 : n;
        char *k=item; while (*k==' ' || *k=='\n' || *k=='\t' || *k=='\r') ++k;
        char *v=strchr(k,':'); if (!v) continue;
        *v++=0; while (*v==' ' || *v=='\t') ++v;
        int z=(int)strlen(k); while (z && k[z-1]==' ') k[--z]=0;
        z=(int)strlen(v); while (z && (v[z-1]==' ' || v[z-1]=='\n' || v[z-1]=='\r')) v[--z]=0;
        if (eq(k,"color") && color(v,&s->fg)) m|=FG;
        else if ((eq(k,"background") || eq(k,"background-color")) && color(v,&s->bg)) { m|=BG; s->has_bg=1; }
        else if (eq(k,"font-size")) { int x=number(v); if (x>=8 && x<=48) { s->size=x; m|=SIZE; } }
        else if (eq(k,"font-weight")) { s->bold=eq(v,"bold") || number(v)>=600; m|=BOLD; }
        else if (eq(k,"margin") || eq(k,"padding")) {
            int x=number(v); if (x<0) x=0; if (x>64) x=64;
            if (eq(k,"margin")) { s->margin=x; m|=MARGIN; }
            else { s->padding=x; m|=PAD; }
        } else if (eq(k,"border")) {
            int x=number(v); if (x>=0 && x<=8) { s->border_width=x; s->border=0x808080; m|=BORDER; }
        } else if (eq(k,"text-align")) { s->align=eq(v,"center")?1:eq(v,"right")?2:0; m|=ALIGN; }
        else if (eq(k,"display")) { s->hidden=eq(v,"none"); m|=HIDDEN; }
    }
    return m;
}
static void apply(hb_style *s, const hb_style *v, unsigned m) {
    if(m&FG)s->fg=v->fg;
    if(m&BG){s->bg=v->bg;s->has_bg=1;}
    if(m&SIZE)s->size=v->size;
    if(m&BOLD)s->bold=v->bold;
    if(m&MARGIN)s->margin=v->margin;
    if(m&PAD)s->padding=v->padding;
    if(m&BORDER){s->border=v->border;s->border_width=v->border_width;}
    if(m&ALIGN)s->align=v->align;
    if(m&HIDDEN)s->hidden=v->hidden;
}
void hb_css_init(hb_css *c, const hb_dom *d) {
    c->count=0;
    for(int i=0;i<d->count && c->count<256;++i) {
        if(!eq(d->nodes[i].tag,"style") || !d->nodes[i].text) continue;
        const char *p=d->text+d->nodes[i].text;
        while(*p && c->count<256) {
            while(isspace((unsigned char)*p))++p;
            const char *a=p; while(*p && *p!='{' && *p!='}')++p;
            if(*p!='{')break;
            int n=(int)(p-a); ++p;
            const char *b=p; while(*p && *p!='}')++p;
            if(!*p)break;
            if(n>0 && n<64 && !memchr(a,',',(size_t)n)) {
                while(n && isspace((unsigned char)a[n-1]))--n;
                hb_css_rule *r=&c->rules[c->count++]; memset(r,0,sizeof *r);
                memcpy(r->selector,a,(size_t)n); r->mask=declarations(b,(int)(p-b),&r->values);
            }
            ++p;
        }
    }
}
static int matches(const char *sel, const hb_node *n) {
    if(!*sel) return 0;
    if(*sel=='#') return eq(sel+1,n->id);
    if(*sel=='.') {
        size_t z=strlen(sel+1); const char *p=n->cls;
        while(*p) {
            while(*p==' ')++p;
            const char *a=p; while(*p && *p!=' ')++p;
            if((size_t)(p-a)==z && !memcmp(a,sel+1,z))return 1;
        }
        return 0;
    }
    return eq(sel,n->tag) || eq(sel,"*");
}
hb_style hb_css_style(const hb_css *c, const hb_node *n, hb_style parent) {
    hb_style s=parent;
    s.margin=s.padding=s.border_width=s.has_bg=s.hidden=0;
    if(eq(n->tag,"head") || eq(n->tag,"script") || eq(n->tag,"style") || eq(n->tag,"title") || eq(n->tag,"meta") || eq(n->tag,"link")) s.hidden=1;
    if(eq(n->tag,"p") || eq(n->tag,"ul") || eq(n->tag,"ol") || eq(n->tag,"table")) s.margin=8;
    if(eq(n->tag,"h1") || eq(n->tag,"h2") || eq(n->tag,"h3") || eq(n->tag,"h4")) {
        s.size=eq(n->tag,"h1")?32:eq(n->tag,"h2")?26:eq(n->tag,"h3")?21:18;
        s.bold=1; s.margin=8;
    }
    if(eq(n->tag,"b") || eq(n->tag,"strong") || eq(n->tag,"th"))s.bold=1;
    if(eq(n->tag,"a"))s.fg=0x4285dd;
    for(int specificity=0;specificity<3;++specificity) for(int i=0;i<c->count;++i) {
        const hb_css_rule *r=&c->rules[i]; int sp=r->selector[0]=='#'?2:r->selector[0]=='.'?1:0;
        if(sp==specificity && matches(r->selector,n))apply(&s,&r->values,r->mask);
    }
    if(n->style[0]) { hb_style v; memset(&v,0,sizeof v); unsigned m=declarations(n->style,(int)strlen(n->style),&v); apply(&s,&v,m); }
    return s;
}

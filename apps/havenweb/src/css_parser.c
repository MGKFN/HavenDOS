#include "css_parser.h"
#include <string.h>

/* Each bit represents a separately cascading property. */
#define FG       (1u<<0)
#define BG       (1u<<1)
#define SIZE     (1u<<2)
#define BOLD     (1u<<3)
#define M(i)     (1u<<(4+(i)))
#define P(i)     (1u<<(8+(i)))
#define BORDER_W (1u<<12)
#define BORDER_C (1u<<13)
#define ALIGN    (1u<<14)
#define DISPLAY  (1u<<15)
#define WIDTH    (1u<<16)
#define HEIGHT   (1u<<17)
static char lower(char c){return c>='A' && c<='Z'?c+32:c;}
static int ws(char c){return c==' ' || c=='\t' || c=='\n' || c=='\r' || c=='\f';}
static int ident(char c){c=lower(c);return (c>='a' && c<='z') || (c>='0' && c<='9') || c=='-' || c=='_';}
static int eq(const char *a,const char *b){return !strcmp(a,b);}
static int hex(char c) {
    if(c>='0' && c<='9')return c-'0';
    c=lower(c);return c>='a' && c<='f'?c-'a'+10:-1;
}
static int color(const char *v,unsigned *out) {
    if(*v=='#') {
        int n=(int)strlen(++v);unsigned x=0;
        if(n!=3 && n!=6)return 0;
        for(int i=0;i<n;++i){int h=hex(v[i]);if(h<0)return 0;x=(x<<4)|(unsigned)h;}
        if(n==3)x=((x&0xf00)<<12)|((x&0xf00)<<8)|((x&0xf0)<<8)|((x&0xf0)<<4)|((x&15)<<4)|(x&15);
        *out=x;return 1;
    }
    static const struct {const char *name;unsigned rgb;} names[]={
        {"black",0},{"white",0xffffff},{"red",0xff0000},{"blue",0x0000ff},
        {"green",0x008000},{"gray",0x808080},{"grey",0x808080},{"yellow",0xffff00},
        {"navy",0x000080},{"orange",0xffa500},{"purple",0x800080},{"teal",0x008080}
    };
    for(unsigned i=0;i<sizeof names/sizeof names[0];++i)
        if(eq(v,names[i].name)){*out=names[i].rgb;return 1;}
    return 0;
}
/* Only nonnegative integral px values, and percentages where explicitly allowed. */
static int length(const char *v,int percent,int max,int *number,int *pct) {
    if(*v<'0' || *v>'9')return 0;
    int n=0;
    while(*v>='0' && *v<='9') {
        if(n>max/10 || n*10+*v-'0'>max)return 0;
        n=n*10+*v++-'0';
    }
    int p=0;
    if(eq(v,"%") && percent){if(n>100)return 0;p=1;}
    else if(*v && !eq(v,"px"))return 0;
    *number=n;if(pct)*pct=p;return 1;
}
static int split_values(char *v,char **parts,int cap) {
    int n=0;
    while(*v) {
        while(ws(*v))++v;
        if(!*v)break;
        if(n>=cap)return -1;
        parts[n++]=v;
        while(*v && !ws(*v))++v;
        if(*v)*v++=0;
    }
    return n;
}
static unsigned spacing(const char *key,char *v,hb_style *s,int padding) {
    const char *base=padding?"padding":"margin";
    static const char *const suffix[]={"-top","-right","-bottom","-left"};
    int *edges=padding?s->padding:s->margin;
    unsigned mask=0;
    if(eq(key,base)) {
        char *parts[4];int n=split_values(v,parts,4),a[4];
        if(n<1)return 0;
        for(int i=0;i<n;++i)if(!length(parts[i],0,64,&a[i],0))return 0;
        edges[0]=a[0];edges[1]=n>1?a[1]:a[0];
        edges[2]=n>2?a[2]:a[0];edges[3]=n>3?a[3]:edges[1];
        for(int i=0;i<4;++i)mask|=padding?P(i):M(i);
    } else {
        int z=(int)strlen(base);
        if(strncmp(key,base,(size_t)z))return 0;
        for(int i=0;i<4;++i)if(eq(key+z,suffix[i]) && length(v,0,64,&edges[i],0))
            mask|=padding?P(i):M(i);
    }
    return mask;
}
static unsigned declaration(char *key,char *v,hb_style *s) {
    unsigned m=0;int n,pct;
    if(eq(key,"color") && color(v,&s->fg))return FG;
    if((eq(key,"background") || eq(key,"background-color")) && color(v,&s->bg))return BG;
    if(eq(key,"font-size") && length(v,0,48,&n,0) && n>=8){s->size=n;return SIZE;}
    if(eq(key,"font-weight")) {
        if(eq(v,"bold") || eq(v,"normal") || (length(v,0,900,&n,0) && n>=100)) {
            s->bold=eq(v,"bold") || (!eq(v,"normal") && length(v,0,900,&n,0) && n>=600);
            return BOLD;
        }
    }
    if(eq(key,"margin") || !strncmp(key,"margin-",7))return spacing(key,v,s,0);
    if(eq(key,"padding") || !strncmp(key,"padding-",8))return spacing(key,v,s,1);
    if(eq(key,"border-width") && length(v,0,8,&n,0)){s->border_width=n;return BORDER_W;}
    if(eq(key,"border-color") && color(v,&s->border))return BORDER_C;
    if(eq(key,"border")) {
        if(eq(v,"none")){s->border_width=0;return BORDER_W;}
        char *parts[4];int count=split_values(v,parts,4);
        if(count<1)return 0;
        for(int i=0;i<count;++i) {
            if(length(parts[i],0,8,&n,0)){s->border_width=n;m|=BORDER_W;}
            else if(color(parts[i],&s->border))m|=BORDER_C;
            else if(eq(parts[i],"none")){s->border_width=0;m|=BORDER_W;}
        }
        return m;
    }
    if(eq(key,"text-align")) {
        if(eq(v,"left") || eq(v,"center") || eq(v,"right")) {
            s->align=eq(v,"center")?1:eq(v,"right")?2:0;return ALIGN;
        }
    }
    if(eq(key,"display")) {
        if(eq(v,"block") || eq(v,"inline") || eq(v,"none")) {
            s->display=eq(v,"block")?HB_BLOCK:eq(v,"none")?HB_NONE:HB_INLINE;return DISPLAY;
        }
    }
    if(eq(key,"width") && length(v,1,4096,&n,&pct)){s->width=n;s->width_percent=pct;return WIDTH;}
    if(eq(key,"height") && length(v,0,4096,&n,0)){s->height=n;return HEIGHT;}
    return 0;
}
static unsigned declarations(const char *p,int len,hb_style *s) {
    unsigned mask=0;
    while(len>0) {
        char item[256];int n=0,k=0;
        while(n<len && p[n]!=';') {
            if(n+1<len && p[n]=='/' && p[n+1]=='*') {
                n+=2;while(n+1<len && !(p[n]=='*' && p[n+1]=='/'))++n;
                if(n+1<len)n+=2;
                continue;
            }
            if(k<(int)sizeof item-1)item[k++]=lower(p[n]);
            ++n;
        }
        item[k]=0;p+=n+(n<len);len-=n+(n<len);
        char *key=item;while(ws(*key))++key;
        char *v=strchr(key,':');if(!v)continue;
        *v++=0;while(ws(*v))++v;
        k=(int)strlen(key);while(k && ws(key[k-1]))key[--k]=0;
        k=(int)strlen(v);while(k && ws(v[k-1]))v[--k]=0;
        mask|=declaration(key,v,s);
    }
    return mask;
}
static void apply(hb_style *s,const hb_style *v,unsigned m) {
    if(m&FG)s->fg=v->fg;
    if(m&BG){s->bg=v->bg;s->has_bg=1;}
    if(m&SIZE)s->size=v->size;
    if(m&BOLD)s->bold=v->bold;
    for(int i=0;i<4;++i){if(m&M(i))s->margin[i]=v->margin[i];if(m&P(i))s->padding[i]=v->padding[i];}
    if(m&BORDER_W)s->border_width=v->border_width;
    if(m&BORDER_C)s->border=v->border;
    if(m&ALIGN)s->align=v->align;
    if(m&DISPLAY)s->display=v->display;
    if(m&WIDTH){s->width=v->width;s->width_percent=v->width_percent;}
    if(m&HEIGHT)s->height=v->height;
}
/* Compound selectors only. Reject combinators and pseudo selectors. */
static int selector(const char *p,int n,unsigned *specificity) {
    int i=0;unsigned sp=0;
    if(i<n && p[i]=='*')++i;
    else if(i<n && ident(p[i]) && p[i]!='-' && p[i]!='_') {
        while(i<n && ident(p[i]))++i;
        ++sp;
    }
    while(i<n) {
        if(p[i]!='.' && p[i]!='#')return 0;
        char kind=p[i++];int start=i;
        while(i<n && ident(p[i]))++i;
        if(i==start)return 0;
        sp+=kind=='#'?10000u:100u;
    }
    if(!n)return 0;
    *specificity=sp;return 1;
}
static int has_class(const char *classes,const char *p,int n) {
    while(*classes) {
        while(ws(*classes))++classes;
        const char *a=classes;while(*classes && !ws(*classes))++classes;
        if(classes-a==n && !memcmp(a,p,(size_t)n))return 1;
    }
    return 0;
}
static int matches(const char *p,const hb_node *n) {
    if(*p=='*')++p;
    else if(*p!='.' && *p!='#') {
        int i=0;while(ident(p[i])){if(lower(p[i])!=n->tag[i] || i>=(int)sizeof n->tag-1)return 0;++i;}
        if(n->tag[i])return 0;
        p+=i;
    }
    while(*p) {
        char kind=*p++;const char *a=p;while(ident(*p))++p;
        int z=(int)(p-a);
        if(kind=='.'){if(!has_class(n->cls,a,z))return 0;}
        else if((int)strlen(n->id)!=z || memcmp(n->id,a,(size_t)z))return 0;
    }
    return 1;
}
void hb_css_init(hb_css *c,const hb_dom *d) {
    c->count=0;
    for(int node=0;node<d->count && c->count<256;++node) {
        if(!eq(d->nodes[node].tag,"style") || !d->nodes[node].text)continue;
        const char *p=d->text+d->nodes[node].text;
        while(*p && c->count<256) {
            while(ws(*p))++p;
            if(p[0]=='/' && p[1]=='*') {
                p+=2;while(*p && !(p[0]=='*' && p[1]=='/'))++p;
                if(*p)p+=2;
                continue;
            }
            const char *a=p;while(*p && *p!='{' && *p!='}')++p;
            if(*p!='{')break;
            const char *end=p++;const char *body=p;
            while(*p && *p!='}')++p;
            if(!*p)break;
            hb_style values;memset(&values,0,sizeof values);
            unsigned mask=declarations(body,(int)(p-body),&values);
            while(a<end && c->count<256) {
                const char *b=a;while(b<end && *b!=',')++b;
                const char *left=a,*right=b;
                while(left<right && ws(*left))++left;
                while(right>left && ws(right[-1]))--right;
                int n=(int)(right-left);unsigned sp;
                if(n>0 && n<64 && selector(left,n,&sp)) {
                    /* Stable insertion preserves source order for equal specificity. */
                    int at=c->count++;
                    while(at>0 && c->rules[at-1].specificity>sp){c->rules[at]=c->rules[at-1];--at;}
                    hb_css_rule *r=&c->rules[at];memset(r,0,sizeof *r);
                    memcpy(r->selector,left,(size_t)n);r->values=values;r->mask=mask;r->specificity=sp;
                }
                a=b<end?b+1:end;
            }
            ++p;
        }
    }
}
static int block_tag(const char *t) {
    static const char *const tags[]={"document","html","body","div","p","section","article","header","footer","nav",
        "main","ul","ol","li","table","thead","tbody","tfoot","tr","td","th","h1","h2","h3","h4","h5","h6",
        "pre","form","blockquote","hr"};
    for(unsigned i=0;i<sizeof tags/sizeof tags[0];++i)if(eq(t,tags[i]))return 1;
    return 0;
}
hb_style hb_css_style(const hb_css *c,const hb_node *n,hb_style parent) {
    hb_style s;memset(&s,0,sizeof s);
    s.fg=parent.fg;s.size=parent.size?parent.size:16;s.bold=parent.bold;s.align=parent.align;
    s.paint_bg=parent.paint_bg;s.has_paint_bg=parent.has_paint_bg;
    s.width=s.height=-1;s.border=0x808080;s.display=block_tag(n->tag)?HB_BLOCK:HB_INLINE;
    if(eq(n->tag,"#text") || eq(n->tag,"document"))return s;
    if(eq(n->tag,"head") || eq(n->tag,"script") || eq(n->tag,"style") || eq(n->tag,"title") ||
       eq(n->tag,"meta") || eq(n->tag,"link") || eq(n->tag,"base"))s.display=HB_NONE;
    if(eq(n->tag,"p") || eq(n->tag,"ul") || eq(n->tag,"ol") || eq(n->tag,"table"))
        s.margin[HB_TOP]=s.margin[HB_BOTTOM]=8;
    if(eq(n->tag,"ul") || eq(n->tag,"ol"))s.padding[HB_LEFT]=24;
    if(eq(n->tag,"td") || eq(n->tag,"th"))for(int i=0;i<4;++i)s.padding[i]=4;
    if(n->tag[0]=='h' && n->tag[1]>='1' && n->tag[1]<='6' && !n->tag[2]) {
        static const int sizes[]={32,26,21,18,16,15};
        s.size=sizes[n->tag[1]-'1'];s.bold=1;s.margin[HB_TOP]=s.margin[HB_BOTTOM]=8;
    }
    if(eq(n->tag,"b") || eq(n->tag,"strong") || eq(n->tag,"th"))s.bold=1;
    if(eq(n->tag,"a"))s.fg=0x4285dd;
    for(int i=0;i<c->count;++i)if(matches(c->rules[i].selector,n))apply(&s,&c->rules[i].values,c->rules[i].mask);
    if(n->style[0]) {
        hb_style v;memset(&v,0,sizeof v);
        unsigned m=declarations(n->style,(int)strlen(n->style),&v);apply(&s,&v,m);
    }
    if(s.has_bg){s.paint_bg=s.bg;s.has_paint_bg=1;}
    return s;
}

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
#define MIN_W    (1u<<18)
#define MAX_W    (1u<<19)
#define MIN_H    (1u<<20)
#define MAX_H    (1u<<21)
#define SPACE    (1u<<22)
#define LINE     (1u<<23)
#define UNDER    (1u<<24)
#define MARKER   (1u<<25)
enum { UNIT_PX, UNIT_EM, UNIT_REM, UNIT_PERCENT };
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
/* Parse a bounded decimal length in hundredths of its specified unit. */
static int dimension(const char *v,int percent,int *value,int *unit) {
    if(*v<'0' || *v>'9')return 0;
    int whole=0,frac=0,digits=0;
    while(*v>='0' && *v<='9') {
        if(whole>409 || whole*10+*v-'0'>4096)return 0;
        whole=whole*10+*v++-'0';
    }
    if(*v=='.') {
        ++v;if(*v<'0' || *v>'9')return 0;
        while(*v>='0' && *v<='9') {
            if(digits<2){frac=frac*10+*v-'0';++digits;}++v;
        }
        if(digits==1)frac*=10;
    }
    if(eq(v,"px") || (!*v && !whole && !frac))*unit=UNIT_PX;
    else if(eq(v,"em"))*unit=UNIT_EM;
    else if(eq(v,"rem"))*unit=UNIT_REM;
    else if(percent && eq(v,"%") && whole<=1000)*unit=UNIT_PERCENT;
    else return 0;
    *value=whole*100+frac;return 1;
}
static int pixels(int value,int unit,int font) {
    if(unit==UNIT_EM){int p=value*font/100;return p>4096?4096:p;}
    if(unit==UNIT_REM){int p=value*16/100;return p>4096?4096:p;}
    if(unit==UNIT_PERCENT)return value*font/10000;
    return value/100;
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
        for(int i=0;i<n;++i) {
            if(eq(parts[i],"auto"))a[i]=0;
            else if(!length(parts[i],0,64,&a[i],0))return 0;
        }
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
    if(eq(key,"font-size") && dimension(v,1,&n,&pct)) {
        s->size_value=n;s->size_unit=pct;return SIZE;
    }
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
    if(eq(key,"white-space") && (eq(v,"normal") || eq(v,"pre") || eq(v,"pre-wrap"))) {
        s->white_space=eq(v,"normal")?0:eq(v,"pre")?1:2;return SPACE;
    }
    if(eq(key,"text-decoration") && (eq(v,"none") || eq(v,"underline"))) {
        s->underline=eq(v,"underline");return UNDER;
    }
    if(eq(key,"line-height")) {
        if(eq(v,"normal")){s->line_value=0;s->line_unit=UNIT_PX;return LINE;}
        if(dimension(v,1,&n,&pct)){s->line_value=n;s->line_unit=pct;return LINE;}
        char em[32];int z=(int)strlen(v);
        if(z>0 && z<(int)sizeof em-3) {
            memcpy(em,v,(size_t)z);strcpy(em+z,"em");
            if(dimension(em,0,&n,&pct)){s->line_value=n;s->line_unit=pct;return LINE;}
        }
    }
    if(eq(key,"display")) {
        if(eq(v,"none"))s->display=HB_NONE;
        else if(!strncmp(v,"inline",6))s->display=HB_INLINE;
        else if(eq(v,"block") || eq(v,"flow-root") || eq(v,"list-item") || eq(v,"flex") || eq(v,"grid"))s->display=HB_BLOCK;
        else return 0;
        return DISPLAY;
    }
    if(eq(key,"list-style") || eq(key,"list-style-type")) {
        s->no_marker=!strncmp(v,"none",4);return MARKER;
    }
    if(eq(key,"width") && dimension(v,1,&n,&pct)){
        s->width=n;s->width_unit=pct;return WIDTH;
    }
    if(eq(key,"height") && dimension(v,0,&n,&pct)){s->height=n;s->height_unit=pct;return HEIGHT;}
    if((eq(key,"min-width") || eq(key,"max-width") || eq(key,"min-height") || eq(key,"max-height")) &&
       dimension(v,0,&n,&pct)) {
        /* Resolve these lengths after the final font size is known. */
        int packed=n*4+pct;
        if(eq(key,"min-width")){s->min_width=packed;return MIN_W;}
        if(eq(key,"max-width")){s->max_width=packed;return MAX_W;}
        if(eq(key,"min-height")){s->min_height=packed;return MIN_H;}
        s->max_height=packed;return MAX_H;
    }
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
    if(m&SIZE){s->size_value=v->size_value;s->size_unit=v->size_unit;}
    if(m&BOLD)s->bold=v->bold;
    for(int i=0;i<4;++i){if(m&M(i))s->margin[i]=v->margin[i];if(m&P(i))s->padding[i]=v->padding[i];}
    if(m&BORDER_W)s->border_width=v->border_width;
    if(m&BORDER_C)s->border=v->border;
    if(m&ALIGN)s->align=v->align;
    if(m&DISPLAY)s->display=v->display;
    if(m&WIDTH){s->width=v->width;s->width_unit=v->width_unit;}
    if(m&HEIGHT){s->height=v->height;s->height_unit=v->height_unit;}
    if(m&MIN_W)s->min_width=v->min_width;
    if(m&MAX_W)s->max_width=v->max_width;
    if(m&MIN_H)s->min_height=v->min_height;
    if(m&MAX_H)s->max_height=v->max_height;
    if(m&SPACE)s->white_space=v->white_space;
    if(m&LINE){s->line_value=v->line_value;s->line_unit=v->line_unit;}
    if(m&UNDER)s->underline=v->underline;
    if(m&MARKER)s->no_marker=v->no_marker;
}
static int compound(const char *p,int n,unsigned *specificity) {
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
        sp+=kind=='#'?65536u:256u;
    }
    if(!n)return 0;
    *specificity=sp;return 1;
}
/* Split a selector into compounds and the combinator preceding each one. */
static int components(const char *p,int n,int *start,int *len,int *child,unsigned *specificity) {
    int i=0,count=0;unsigned total=0,sp;
    while(i<n) {
        if(count>=16)return 0;
        int a=i;
        while(i<n && !ws(p[i]) && p[i]!='>')++i;
        if(i==a || !compound(p+a,i-a,&sp))return 0;
        start[count]=a;len[count]=i-a;total+=sp;++count;
        while(i<n && ws(p[i]))++i;
        if(i==n)break;
        child[count]=p[i]=='>';
        if(child[count]){++i;while(i<n && ws(p[i]))++i;if(i==n)return 0;}
    }
    *specificity=total;return count;
}
static int selector(const char *p,int n,unsigned *specificity) {
    int start[17],len[17],child[17]={0};
    return components(p,n,start,len,child,specificity);
}
static int has_class(const char *classes,const char *p,int n) {
    while(*classes) {
        while(ws(*classes))++classes;
        const char *a=classes;while(*classes && !ws(*classes))++classes;
        if(classes-a==n && !memcmp(a,p,(size_t)n))return 1;
    }
    return 0;
}
static int compound_matches(const char *p,const hb_node *n) {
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
static int matches(hb_css *css,const char *p,const hb_node *n) {
    if(++css->work>4000000){css->exhausted=1;return 0;}
    int start[17],len[17],child[17]={0};unsigned sp;
    int count=components(p,(int)strlen(p),start,len,child,&sp);
    if(!count)return 0;
    char part[64];
    memcpy(part,p+start[count-1],(size_t)len[count-1]);part[len[count-1]]=0;
    if(!compound_matches(part,n))return 0;
    if(count==1)return 1;
    int chain[128],depth=0;
    if(!css->dom || n<css->dom->nodes || n>=css->dom->nodes+css->dom->count)return 0;
    int at=(int)(n-css->dom->nodes);
    while(at>=0 && depth<128){chain[depth++]=at;at=css->dom->nodes[at].parent;}
    /* Dynamic programming avoids exponential backtracking for mixed combinators. */
    int prev[128]={0},next[128];
    for(int k=0;k<count;++k) {
        if(css->work>4000000-depth){css->exhausted=1;return 0;}
        css->work+=depth;
        memcpy(part,p+start[k],(size_t)len[k]);part[len[k]]=0;
        int seen=0;
        for(int j=depth-1;j>=0;--j) {
            int ancestor=j+1<depth && prev[j+1];
            if(ancestor)seen=1;
            next[j]=compound_matches(part,&css->dom->nodes[chain[j]]) &&
                (k==0 || (child[k]?ancestor:seen));
        }
        memcpy(prev,next,(size_t)depth*sizeof prev[0]);
    }
    return depth && prev[0];
}
/* Is what stands in this @ block meant for this browser? Only blocks without a
   condition are: a size or a feature asked for is taken as not there. */
static int at_rule(const char *p,int n) {
    char s[32];int k=0;
    for(int i=0;i<n && k<(int)sizeof s-1;++i)if(!ws(p[i]) || (k && s[k-1]!=' '))s[k++]=ws(p[i])?' ':lower(p[i]);
    while(k && s[k-1]==' ')--k;
    s[k]=0;
    return eq(s,"@media screen") || eq(s,"@media all") || (!strncmp(s,"@layer",6) && (!s[6] || s[6]==' '));
}
/* One character on, or past a whole string or comment: a brace in there is text. */
static const char *css_next(const char *p) {
    if(*p=='"' || *p=='\'') {
        char q=*p++;
        while(*p && *p!=q && *p!='\n'){if(*p=='\\' && p[1])++p;++p;}
        return *p?p+1:p;
    }
    if(*p=='/' && p[1]=='*') {
        p+=2;while(*p && !(*p=='*' && p[1]=='/'))++p;
        return *p?p+2:p;
    }
    return *p=='\\' && p[1]?p+2:p+1;
}
static void add_sheet(hb_css *c,const char *p) {
        while(*p && c->count<256) {
            while(ws(*p))++p;
            if(p[0]=='/' && p[1]=='*') {
                p+=2;while(*p && !(p[0]=='*' && p[1]=='/'))++p;
                if(*p)p+=2;
                continue;
            }
            if(*p=='}'){++p;continue;}
            if(*p=='@') {
                const char *at=p;
                while(*p && *p!='{' && *p!=';' && *p!='}')p=css_next(p);
                if(*p!='{'){if(*p==';')++p;continue;}
                int open=at_rule(at,(int)(p-at));
                ++p;
                if(open)continue;          /* its end is skipped as a lone brace */
                int level=1;
                while(*p && level){if(*p=='{')++level;else if(*p=='}')--level;p=css_next(p);}
                continue;
            }
            const char *a=p;while(*p && *p!='{' && *p!='}')++p;
            if(*p!='{')continue;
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
void hb_css_init_sheets(hb_css *c,const hb_dom *d,const hb_sheets *sheets) {
    c->count=c->work=c->exhausted=0;c->dom=d;
    for(int node=0;node<d->count && c->count<256;++node) {
        const hb_node *n=&d->nodes[node];
        if(eq(n->tag,"style") && n->text)add_sheet(c,d->text+n->text);
        if(eq(n->tag,"link") && sheets)
            for(int i=0;i<sheets->count;++i)
                if(sheets->item[i].node==node && sheets->item[i].state==2)
                    add_sheet(c,sheets->item[i].text);
    }
}
void hb_css_init(hb_css *c,const hb_dom *d) {
    hb_css_init_sheets(c,d,0);
}
static int block_tag(const char *t) {
    static const char *const tags[]={"document","html","body","div","p","section","article","header","footer","nav",
        "main","ul","ol","li","table","thead","tbody","tfoot","tr","td","th","h1","h2","h3","h4","h5","h6",
        "pre","form","blockquote","hr","aside","figure","figcaption","address","fieldset","details","summary",
        "dl","dt","dd","center","noscript"};
    for(unsigned i=0;i<sizeof tags/sizeof tags[0];++i)if(eq(t,tags[i]))return 1;
    return 0;
}
hb_style hb_css_style(hb_css *c,const hb_node *n,hb_style parent) {
    hb_style s;memset(&s,0,sizeof s);
    s.fg=parent.fg;s.size=parent.size?parent.size:16;s.bold=parent.bold;s.align=parent.align;
    s.white_space=parent.white_space;s.line_height=parent.line_height;s.underline=parent.underline;
    s.no_marker=parent.no_marker;s.paint_bg=parent.paint_bg;s.has_paint_bg=parent.has_paint_bg;
    s.width=s.height=-1;s.border=0x808080;s.display=block_tag(n->tag)?HB_BLOCK:HB_INLINE;
    s.line_unit=-1;
    s.min_width=s.max_width=s.min_height=s.max_height=-1;
    if(eq(n->tag,"#text") || eq(n->tag,"document"))return s;
    if(eq(n->tag,"head") || eq(n->tag,"script") || eq(n->tag,"style") || eq(n->tag,"title") ||
       eq(n->tag,"meta") || eq(n->tag,"link") || eq(n->tag,"base") ||
       eq(n->tag,"datalist") || (n->flags&HB_HIDDEN))s.display=HB_NONE;
    if(eq(n->tag,"p") || eq(n->tag,"ul") || eq(n->tag,"ol") || eq(n->tag,"table"))
        s.margin[HB_TOP]=s.margin[HB_BOTTOM]=8;
    if(eq(n->tag,"ul") || eq(n->tag,"ol"))s.padding[HB_LEFT]=24;
    if(eq(n->tag,"dd") || eq(n->tag,"blockquote"))s.margin[HB_LEFT]=24;
    if(eq(n->tag,"center"))s.align=1;
    if(eq(n->tag,"td") || eq(n->tag,"th"))for(int i=0;i<4;++i)s.padding[i]=4;
    if(n->tag[0]=='h' && n->tag[1]>='1' && n->tag[1]<='6' && !n->tag[2]) {
        static const int sizes[]={32,26,21,18,16,15};
        s.size=sizes[n->tag[1]-'1'];s.bold=1;s.margin[HB_TOP]=s.margin[HB_BOTTOM]=8;
    }
    if(eq(n->tag,"b") || eq(n->tag,"strong") || eq(n->tag,"th"))s.bold=1;
    if(eq(n->tag,"a")){s.fg=0x4285dd;s.underline=1;}
    if(eq(n->tag,"pre"))s.white_space=1;
    for(int i=0;i<c->count && !c->exhausted;++i)
        if(matches(c,c->rules[i].selector,n))apply(&s,&c->rules[i].values,c->rules[i].mask);
    if(n->style[0]) {
        hb_style v;memset(&v,0,sizeof v);
        unsigned m=declarations(n->style,(int)strlen(n->style),&v);apply(&s,&v,m);
    }
    if(s.size_value || s.size_unit) {
        int size=pixels(s.size_value,s.size_unit,parent.size?parent.size:16);
        if(size>=8 && size<=48)s.size=size;
    }
    if(s.line_unit>=0) {
        int h=pixels(s.line_value,s.line_unit,s.size);
        s.line_height=h>=8 && h<=128?h:0;
    }
    if(s.width>=0) {
        if(s.width_unit==UNIT_PERCENT){s.width_percent=1;s.width/=100;}
        else s.width=pixels(s.width,s.width_unit,s.size);
    }
    if(s.height>=0)s.height=pixels(s.height,s.height_unit,s.size);
    int *limits[]={&s.min_width,&s.max_width,&s.min_height,&s.max_height};
    for(int i=0;i<4;++i)if(*limits[i]>=0) {
        int packed=*limits[i];*limits[i]=pixels(packed/4,packed%4,s.size);
    }
    if(s.has_bg){s.paint_bg=s.bg;s.has_paint_bg=1;}
    return s;
}

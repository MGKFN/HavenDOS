#include "html_parser.h"
#include "url.h"
#include <string.h>

#define DEPTH 128
static char lower(char c) { return c>='A' && c<='Z'?c+32:c; }
static int alpha(char c) { return lower(c)>='a' && lower(c)<='z'; }
static int space(char c) { return c==' ' || c=='\t' || c=='\r' || c=='\n' || c=='\f'; }
static int eq(const char *a,const char *b) { return !strcmp(a,b); }
static void word(char *out,int cap,const char *s,int n) {
    int i=0;while(i<n && i<cap-1){out[i]=lower(s[i]);++i;}out[i]=0;
}
static int void_tag(const char *s) {
    static const char *const tags[]={"br","img","hr","input","meta","link","area","source","wbr","base","col","embed","param","track"};
    for(unsigned i=0;i<sizeof tags/sizeof tags[0];++i)if(eq(s,tags[i]))return 1;
    return 0;
}
static int hex(char c) {
    if(c>='0' && c<='9')return c-'0';
    c=lower(c);return c>='a' && c<='f'?c-'a'+10:-1;
}
/* Names of U+00A0 to U+00FF, in order. */
static const char latin_names[]=
    "nbsp iexcl cent pound curren yen brvbar sect uml copy ordf laquo not shy reg macr "
    "deg plusmn sup2 sup3 acute micro para middot cedil sup1 ordm raquo frac14 frac12 frac34 iquest "
    "Agrave Aacute Acirc Atilde Auml Aring AElig Ccedil Egrave Eacute Ecirc Euml Igrave Iacute Icirc Iuml "
    "ETH Ntilde Ograve Oacute Ocirc Otilde Ouml times Oslash Ugrave Uacute Ucirc Uuml Yacute THORN szlig "
    "agrave aacute acirc atilde auml aring aelig ccedil egrave eacute ecirc euml igrave iacute icirc iuml "
    "eth ntilde ograve oacute ocirc otilde ouml divide oslash ugrave uacute ucirc uuml yacute thorn yuml ";
/* Decode a semicolon-terminated character reference into UTF-8. */
static int entity(const char *s,int n,char out[4],int *bytes) {
    static const struct { const char *name; unsigned value; } names[]={
        {"amp;",38},{"lt;",60},{"gt;",62},{"quot;",34},{"apos;",39},
        {"ndash;",0x2013},{"mdash;",0x2014},{"hellip;",0x2026},{"euro;",0x20ac},
        {"lsquo;",0x2018},{"rsquo;",0x2019},{"sbquo;",0x201a},{"ldquo;",0x201c},{"rdquo;",0x201d},{"bdquo;",0x201e},
        {"bull;",0x2022},{"trade;",0x2122},{"lsaquo;",0x2039},{"rsaquo;",0x203a},{"prime;",0x2032},{"Prime;",0x2033},
        {"larr;",0x2190},{"uarr;",0x2191},{"rarr;",0x2192},{"darr;",0x2193},{"harr;",0x2194},
        {"minus;",0x2212},{"infin;",0x221e},{"asymp;",0x2248},{"ne;",0x2260},{"le;",0x2264},{"ge;",0x2265},
        {"dagger;",0x2020},{"Dagger;",0x2021},{"permil;",0x2030},{"frasl;",0x2044},
        {"ensp;",0x2002},{"emsp;",0x2003},{"thinsp;",0x2009},{"zwnj;",0x200c},{"zwj;",0x200d},
        {"OElig;",0x152},{"oelig;",0x153},{"Scaron;",0x160},{"scaron;",0x161},{"check;",0x2713},{"star;",0x2606}
    };
    unsigned v=0;int consumed=0;
    if(n>1 && s[0]=='#') {
        int i=1,base=10;
        if(i<n && lower(s[i])=='x'){base=16;++i;}
        int start=i;
        while(i<n && s[i]!=';' && i<10) {
            int d=hex(s[i]);
            if(d<0 || d>=base || v>(0x10ffffu-(unsigned)d)/(unsigned)base)return 0;
            v=v*(unsigned)base+(unsigned)d;++i;
        }
        if(i==start || i>=n || s[i]!=';')return 0;
        consumed=i+1;
        if(!v || (v>=0xd800 && v<=0xdfff) || v>0x10ffff)v=0xfffd;
    } else {
        for(unsigned i=0;i<sizeof names/sizeof names[0];++i) {
            int k=(int)strlen(names[i].name);
            if(k<=n && !memcmp(s,names[i].name,(size_t)k)){v=names[i].value;consumed=k;break;}
        }
        if(!consumed) {
            unsigned code=160;
            for(const char *p=latin_names;*p;++code) {
                int k=0;while(p[k]!=' ')++k;
                if(k<n && s[k]==';' && !memcmp(s,p,(size_t)k)){v=code;consumed=k+1;break;}
                p+=k+1;
            }
        }
        if(!consumed)return 0;
    }
    if(v<128){out[0]=(char)v;*bytes=1;}
    else if(v<2048){out[0]=(char)(0xc0|(v>>6));out[1]=(char)(0x80|(v&63));*bytes=2;}
    else if(v<65536){out[0]=(char)(0xe0|(v>>12));out[1]=(char)(0x80|((v>>6)&63));out[2]=(char)(0x80|(v&63));*bytes=3;}
    else {out[0]=(char)(0xf0|(v>>18));out[1]=(char)(0x80|((v>>12)&63));out[2]=(char)(0x80|((v>>6)&63));out[3]=(char)(0x80|(v&63));*bytes=4;}
    return consumed;
}
static int attribute_string(hb_dom *d,const char *s,int n,int address) {
    char buf[2048],url[2048];int k=0;
    for(int i=0;i<n;) {
        char v[4]={s[i++],0,0,0};int z=1;
        if(v[0]=='&'){int used=entity(s+i,n-i,v,&z);if(used)i+=used;}
        if((unsigned char)v[0]<32)v[0]=' ';
        if(k+z>=(int)sizeof buf)return 0;
        memcpy(buf+k,v,(size_t)z);k+=z;
    }
    if(address) {
        k=hb_url_escape(buf,k,url,sizeof url);
        return k<0?0:hb_dom_string(d,url,k);
    }
    return hb_dom_string(d,buf,k);
}
static int has_token(const char *s,int n,const char *token) {
    int z=(int)strlen(token);
    for(int i=0;i<n;) {
        while(i<n && space(s[i]))++i;
        int a=i;while(i<n && !space(s[i]))++i;
        if(i-a==z) {
            int j=0;while(j<z && lower(s[a+j])==token[j])++j;
            if(j==z)return 1;
        }
    }
    return 0;
}
static int dimension_attr(const char *s,int n) {
    int value=0;
    if(!n)return 0;
    for(int i=0;i<n;++i) {
        if(s[i]<'0' || s[i]>'9' || value>4096/10)return 0;
        value=value*10+s[i]-'0';if(value>4096)return 0;
    }
    return value;
}
static int flush_text(hb_dom *d,int parent,const char *buf,int n) {
    if(!n)return 1;
    int node=hb_dom_add(d,parent,"#text");
    if(node<0)return 0;
    return (d->nodes[node].text=hb_dom_string(d,buf,n))!=0;
}
static int add_text(hb_dom *d,int parent,const char *s,int n) {
    char buf[512];int k=0;
    for(int i=0;i<n;) {
        char v[4]={s[i++],0,0,0};int z=1;
        if(v[0]=='&'){int used=entity(s+i,n-i,v,&z);if(used)i+=used;}
        if(z==1 && (unsigned char)v[0]<32 && !space(v[0]))continue;
        if(k+z>(int)sizeof buf){if(!flush_text(d,parent,buf,k))return 0;k=0;}
        memcpy(buf+k,v,(size_t)z);k+=z;
    }
    return flush_text(d,parent,buf,k);
}
static int heading(const char *s) { return s[0]=='h' && s[1]>='1' && s[1]<='6' && !s[2]; }
static int closes_p(const char *s) {
    return heading(s) || eq(s,"p") || eq(s,"div") || eq(s,"ul") || eq(s,"ol") ||
        eq(s,"table") || eq(s,"section") || eq(s,"article") || eq(s,"form") || eq(s,"pre") || eq(s,"blockquote") ||
        eq(s,"header") || eq(s,"footer") || eq(s,"nav") || eq(s,"main") || eq(s,"aside") || eq(s,"dl") || eq(s,"hr");
}
/* Close optional end tags within their own scope, preserving outer lists/tables. */
static void implied_close(const hb_dom *d,int *stack,int *depth,const char *tag) {
    for(int j=*depth-1;j>0;--j) {
        const char *cur=d->nodes[stack[j]].tag;
        if((closes_p(tag) && eq(cur,"p")) ||
           (eq(tag,"li") && eq(cur,"li")) ||
           ((eq(tag,"dt") || eq(tag,"dd")) && (eq(cur,"dt") || eq(cur,"dd"))) ||
           (eq(tag,"option") && eq(cur,"option")) ||
           (eq(tag,"tr") && eq(cur,"tr")) ||
           ((eq(tag,"td") || eq(tag,"th")) && (eq(cur,"td") || eq(cur,"th"))) ||
           (heading(tag) && heading(cur))) {*depth=j;return;}
        if(eq(cur,"ul") || eq(cur,"ol") || eq(cur,"table") || eq(cur,"tr") || eq(cur,"dl") || eq(cur,"select") || eq(cur,"body"))return;
    }
}
static int raw_end(const char *s,int n,int at,const char *tag) {
    int z=(int)strlen(tag);
    for(int i=at;i+z+2<n;++i) {
        if(s[i]!='<' || s[i+1]!='/')continue;
        int j=0;while(j<z && lower(s[i+2+j])==tag[j])++j;
        if(j==z && (s[i+2+z]=='>' || space(s[i+2+z])))return i;
    }
    return n;
}
/* Elements whose inside is never shown here: drawings, frames and templates. */
static int skipped(const char *s) {
    return eq(s,"svg")?1:eq(s,"template")?2:eq(s,"iframe")?4:eq(s,"math")?8:eq(s,"object")?16:0;
}
/* Line breaks and indents between blocks show nothing, and on a big page they
   are half of all nodes. */
static int layout_space(const hb_dom *d,int parent,const char *s,int n) {
    static const char *const tags[]={"document","html","head","body","div","ul","ol","table","thead","tbody","tfoot","tr",
        "section","article","header","footer","nav","main","aside","form","select","dl","figure"};
    for(int i=0;i<n;++i)if(!space(s[i]))return 0;
    int last=d->nodes[parent].last;
    for(int pass=0;pass<2;++pass) {
        const char *tag=pass?last<0?"div":d->nodes[last].tag:d->nodes[parent].tag;
        int found=pass && (closes_p(tag) || eq(tag,"li") || eq(tag,"td") || eq(tag,"th") || eq(tag,"option") ||
            eq(tag,"script") || eq(tag,"style") || eq(tag,"meta") || eq(tag,"link") || eq(tag,"title") || eq(tag,"br"));
        for(unsigned i=0;!found && i<sizeof tags/sizeof tags[0];++i)found=eq(tag,tags[i]);
        if(!found)return 0;
    }
    return 1;
}
int hb_html_parse(hb_dom *d,const char *s,int len) {
    hb_dom_init(d);
    if(!s || len<0)return 0;
    int stack[DEPTH],depth=1,i=0,unclosed=0;stack[0]=0;
    while(i<len && s[i] && !d->truncated) {
        if(s[i]!='<' || (i+1<len && !alpha(s[i+1]) && s[i+1]!='/' && s[i+1]!='!' && s[i+1]!='?')) {
            int a=i++;
            while(i<len && s[i] && s[i]!='<')++i;
            if(!layout_space(d,stack[depth-1],s+a,i-a) && !add_text(d,stack[depth-1],s+a,i-a))break;
            continue;
        }
        if(i+3<len && !memcmp(s+i,"<!--",4)) {
            i+=4;while(i+2<len && memcmp(s+i,"-->",3))++i;
            i=i+2<len?i+3:len;continue;
        }
        ++i;if(i>=len)break;
        if(s[i]=='!' || s[i]=='?') {while(i<len && s[i]!='>')++i;if(i<len)++i;continue;}
        int closing=s[i]=='/';if(closing)++i;
        if(i>=len || !alpha(s[i])) {
            if(!add_text(d,stack[depth-1],"<",1))break;
            continue;
        }
        int a=i;while(i<len && !space(s[i]) && s[i]!='>' && s[i]!='/')++i;
        char tag[16];word(tag,sizeof tag,s+a,i-a);
        if(closing) {
            for(int j=depth-1;j>0;--j)if(eq(d->nodes[stack[j]].tag,tag)){depth=j;break;}
            while(i<len && s[i]!='>')++i;if(i<len)++i;continue;
        }
        implied_close(d,stack,&depth,tag);
        int node=hb_dom_add(d,stack[depth-1],tag);
        if(node<0)break;
        hb_node *n=&d->nodes[node];int self=0;
        while(i<len && s[i]!='>') {
            while(i<len && space(s[i]))++i;
            if(i>=len || s[i]=='>')break;
            if(s[i]=='/') {self=1;++i;continue;}
            a=i;while(i<len && !space(s[i]) && s[i]!='=' && s[i]!='>' && s[i]!='/')++i;
            if(i==a){++i;continue;}
            char attr[16];word(attr,sizeof attr,s+a,i-a);
            if(eq(attr,"checked"))n->flags|=HB_CHECKED;
            if(eq(attr,"selected"))n->flags|=HB_SELECTED;
            if(eq(attr,"disabled"))n->flags|=HB_DISABLED;
            if(eq(attr,"hidden"))n->flags|=HB_HIDDEN;
            while(i<len && space(s[i]))++i;
            if(i>=len || s[i]!='=')continue;
            ++i;while(i<len && space(s[i]))++i;
            char quote=i<len && (s[i]=='"' || s[i]=='\'')?s[i++]:0;
            a=i;
            if(quote)while(i<len && s[i]!=quote)++i;
            else while(i<len && !space(s[i]) && s[i]!='>')++i;
            int count=i-a;
            if(eq(attr,"rel") && has_token(s+a,count,"stylesheet"))n->flags|=HB_STYLESHEET;
            if(eq(attr,"href") || eq(attr,"src") || eq(attr,"action"))n->href=attribute_string(d,s+a,count,1);
            else if(eq(attr,"for"))n->href=attribute_string(d,s+a,count,0);
            else if(eq(attr,"name"))n->name=attribute_string(d,s+a,count,0);
            else if(eq(attr,"value"))n->value=attribute_string(d,s+a,count,0);
            else if(eq(attr,"alt"))n->alt=attribute_string(d,s+a,count,0);
            else if(eq(attr,"width"))n->attr_width=dimension_attr(s+a,count);
            else if(eq(attr,"height"))n->attr_height=dimension_attr(s+a,count);
            else if(eq(attr,"id") || eq(attr,"class") || eq(attr,"style") || eq(attr,"type") || eq(attr,"method")) {
                char *out=eq(attr,"id")?n->id:eq(attr,"class")?n->cls:eq(attr,"style")?n->style:eq(attr,"type")?n->type:n->method;
                int cap=out==n->id?sizeof n->id:out==n->cls?sizeof n->cls:out==n->style?sizeof n->style:out==n->type?sizeof n->type:sizeof n->method;
                if(count>=cap)count=cap-1;
                memcpy(out,s+a,(size_t)count);out[count]=0;
                if(out==n->type || out==n->method)for(int j=0;j<count;++j)out[j]=lower(out[j]);
            }
            if(quote && i<len)++i;
        }
        if(i<len)++i;
        if(!self && skipped(tag)) {
            /* no end from here on: none later either, so look once */
            int end=unclosed&skipped(tag)?len:raw_end(s,len,i,tag);
            if(end>=len)unclosed|=skipped(tag);
            else {i=end;while(i<len && s[i]!='>')++i;if(i<len)++i;}
        } else if(eq(tag,"script") || eq(tag,"style")) {
            int end=raw_end(s,len,i,tag);
            /* Oversized inline scripts are not executable (32 KiB limit).
               Skip them instead of exhausting the DOM arena and losing the page.
               Keep bounded styles for the same reason. Never execute a prefix. */
            int raw_len=end-i;
            int raw_max=eq(tag,"script") ? 32*1024 : 64*1024;
            if(raw_len<=raw_max && raw_len<HB_TEXT-d->used)
                n->text=hb_dom_string(d,s+i,raw_len);
            i=end;while(i<len && s[i]!='>')++i;if(i<len)++i;
        } else if(!self && !void_tag(tag)) {
            if(depth>=DEPTH){d->truncated=1;break;}
            stack[depth++]=node;
        }
    }
    return !d->truncated;
}

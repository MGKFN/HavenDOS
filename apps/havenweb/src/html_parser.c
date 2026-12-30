#include "html_parser.h"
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
/* Decode a semicolon-terminated character reference into UTF-8. */
static int entity(const char *s,int n,char out[4],int *bytes) {
    static const struct { const char *name; unsigned value; } names[]={
        {"amp;",38},{"lt;",60},{"gt;",62},{"quot;",34},{"apos;",39},{"nbsp;",160},
        {"copy;",169},{"reg;",174},{"ndash;",0x2013},{"mdash;",0x2014},{"hellip;",0x2026},
        {"euro;",0x20ac},{"pound;",163},{"cent;",162}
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
        if(!consumed)return 0;
    }
    if(v<128){out[0]=(char)v;*bytes=1;}
    else if(v<2048){out[0]=(char)(0xc0|(v>>6));out[1]=(char)(0x80|(v&63));*bytes=2;}
    else if(v<65536){out[0]=(char)(0xe0|(v>>12));out[1]=(char)(0x80|((v>>6)&63));out[2]=(char)(0x80|(v&63));*bytes=3;}
    else {out[0]=(char)(0xf0|(v>>18));out[1]=(char)(0x80|((v>>12)&63));out[2]=(char)(0x80|((v>>6)&63));out[3]=(char)(0x80|(v&63));*bytes=4;}
    return consumed;
}
static int attribute_string(hb_dom *d,const char *s,int n) {
    char buf[2048];int k=0;
    for(int i=0;i<n;) {
        char v[4]={s[i++],0,0,0};int z=1;
        if(v[0]=='&'){int used=entity(s+i,n-i,v,&z);if(used)i+=used;}
        for(int j=0;j<z;++j)if((unsigned char)v[j]<32 || (unsigned char)v[j]>=127)return 0;
        if(k+z>=(int)sizeof buf)return 0;
        memcpy(buf+k,v,(size_t)z);k+=z;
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
        eq(s,"table") || eq(s,"section") || eq(s,"article") || eq(s,"form") || eq(s,"pre") || eq(s,"blockquote");
}
/* Close optional end tags within their own scope, preserving outer lists/tables. */
static void implied_close(const hb_dom *d,int *stack,int *depth,const char *tag) {
    for(int j=*depth-1;j>0;--j) {
        const char *cur=d->nodes[stack[j]].tag;
        if((closes_p(tag) && eq(cur,"p")) ||
           (eq(tag,"li") && eq(cur,"li")) ||
           (eq(tag,"tr") && eq(cur,"tr")) ||
           ((eq(tag,"td") || eq(tag,"th")) && (eq(cur,"td") || eq(cur,"th"))) ||
           (heading(tag) && heading(cur))) {*depth=j;return;}
        if(eq(cur,"ul") || eq(cur,"ol") || eq(cur,"table") || eq(cur,"tr") || eq(cur,"body"))return;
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
int hb_html_parse(hb_dom *d,const char *s,int len) {
    hb_dom_init(d);
    if(!s || len<0)return 0;
    int stack[DEPTH],depth=1,i=0;stack[0]=0;
    while(i<len && s[i] && !d->truncated) {
        if(s[i]!='<' || (i+1<len && !alpha(s[i+1]) && s[i+1]!='/' && s[i+1]!='!' && s[i+1]!='?')) {
            int a=i++;
            while(i<len && s[i] && s[i]!='<')++i;
            if(!add_text(d,stack[depth-1],s+a,i-a))break;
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
            while(i<len && space(s[i]))++i;
            if(i>=len || s[i]!='=')continue;
            ++i;while(i<len && space(s[i]))++i;
            char quote=i<len && (s[i]=='"' || s[i]=='\'')?s[i++]:0;
            a=i;
            if(quote)while(i<len && s[i]!=quote)++i;
            else while(i<len && !space(s[i]) && s[i]!='>')++i;
            int count=i-a;
            if(eq(attr,"rel") && has_token(s+a,count,"stylesheet"))n->flags|=HB_STYLESHEET;
            if(eq(attr,"href") || eq(attr,"src") || eq(attr,"action") || eq(attr,"for"))n->href=attribute_string(d,s+a,count);
            else if(eq(attr,"name"))n->name=attribute_string(d,s+a,count);
            else if(eq(attr,"value"))n->value=attribute_string(d,s+a,count);
            else if(eq(attr,"alt"))n->alt=attribute_string(d,s+a,count);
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
        if(eq(tag,"script") || eq(tag,"style")) {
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

#include "html_parser.h"
#include <string.h>
#define DEPTH 128
static char lc(char c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f'; }
static void word(char *out, int cap, const char *s, int n) {
    int i = 0; while (i < n && i < cap - 1) { out[i] = lc(s[i]); ++i; } out[i] = 0;
}
static int is_void(const char *s) {
    return !strcmp(s,"br") || !strcmp(s,"img") || !strcmp(s,"hr") ||
           !strcmp(s,"input") || !strcmp(s,"meta") || !strcmp(s,"link") ||
           !strcmp(s,"area") || !strcmp(s,"source") || !strcmp(s,"wbr") || !strcmp(s,"base");
}
static int entity(const char *s, int n, char *c) {
    static const struct { const char *s; char c; } e[] = {
        {"amp;",'&'}, {"lt;",'<'}, {"gt;",'>'}, {"quot;",'"'}, {"apos;",'\''}, {"nbsp;",' '}
    };
    for (unsigned i = 0; i < sizeof e / sizeof e[0]; ++i) {
        int k = (int)strlen(e[i].s);
        if (n >= k && !memcmp(s,e[i].s,(size_t)k)) { *c = e[i].c; return k; }
    }
    if(n>2 && s[0]=='#') {
        int i=1,base=10,v=0;
        if(s[i]=='x' || s[i]=='X'){base=16;++i;}
        int start=i;
        while(i<n && i<10 && s[i]!=';') {
            int x=s[i]>='0'&&s[i]<='9'?s[i]-'0':lc(s[i])>='a'&&lc(s[i])<='f'?lc(s[i])-'a'+10:-1;
            if(x<0 || x>=base || v>127/base)return 0;
            v=v*base+x;++i;
        }
        if(i>start && i<n && s[i]==';' && v>=32 && v<127){*c=(char)v;return i+1;}
    }
    return 0;
}
static int attribute_string(hb_dom *d,const char *s,int n) {
    char buf[2048];int k=0;
    for(int i=0;i<n && k<(int)sizeof buf-1;) {
        char c=s[i++];
        if(c=='&'){int z=entity(s+i,n-i,&c);if(z)i+=z;}
        if((unsigned char)c<32 || (unsigned char)c>=127)return 0;
        buf[k++]=c;
    }
    if(k<n && n>=(int)sizeof buf)return 0;
    return hb_dom_string(d,buf,k);
}
static int add_text(hb_dom *d, int parent, const char *p, int n) {
    char buf[512]; int k = 0, i = 0, ok = 1;
    while (i < n) {
        char c = p[i++];
        if (c == '&') { int z = entity(p+i,n-i,&c); if (z) i += z; }
        if ((unsigned char)c >= 127) c = '?';
        if ((unsigned char)c < 32 && !space(c)) continue;
        buf[k++] = c;
        if (k == (int)sizeof buf || i == n) {
            int node = hb_dom_add(d,parent,"#text");
            if (node < 0 || !(d->nodes[node].text = hb_dom_string(d,buf,k))) { ok = 0; break; }
            k = 0;
        }
    }
    return ok;
}
int hb_html_parse(hb_dom *d, const char *s, int len) {
    hb_dom_init(d);
    int stack[DEPTH], depth = 1, i = 0; stack[0] = 0;
    while (i < len && s[i]) {
        if (s[i] != '<') {
            int a = i; while (i < len && s[i] && s[i] != '<') ++i;
            if (!add_text(d,stack[depth-1],s+a,i-a)) break;
            continue;
        }
        if (i+3 < len && !memcmp(s+i,"<!--",4)) {
            i += 4; while (i+2 < len && memcmp(s+i,"-->",3)) ++i;
            i = i+2 < len ? i+3 : len; continue;
        }
        ++i;
        if (i >= len) break;
        if (s[i] == '!' || s[i] == '?') {
            while (i < len && s[i] != '>') ++i;
            if (i < len) ++i; continue;
        }
        int closing = s[i] == '/'; if (closing) ++i;
        int a = i;
        while (i < len && !space(s[i]) && s[i] != '>' && s[i] != '/') ++i;
        char tag[16]; word(tag,sizeof tag,s+a,i-a);
        if (i == a) { while (i < len && s[i] != '>') ++i; if (i < len) ++i; continue; }
        if (closing) {
            for (int j = depth-1; j > 0; --j)
                if (!strcmp(d->nodes[stack[j]].tag,tag)) { depth = j; break; }
            while (i < len && s[i] != '>') ++i;
            if (i < len) ++i; continue;
        }
        int node = hb_dom_add(d,stack[depth-1],tag);
        if (node < 0) break;
        hb_node *n = &d->nodes[node]; int self = 0;
        while (i < len && s[i] != '>') {
            while (i < len && space(s[i])) ++i;
            if (i >= len || s[i] == '>') break;
            if (s[i] == '/') { self = 1; ++i; continue; }
            a = i;
            while (i < len && !space(s[i]) && s[i] != '=' && s[i] != '>' && s[i] != '/') ++i;
            if (i == a) { ++i; continue; }
            char attr[16]; word(attr,sizeof attr,s+a,i-a);
            while (i < len && space(s[i])) ++i;
            if (i >= len || s[i] != '=') continue;
            ++i; while (i < len && space(s[i])) ++i;
            char quote = i < len && (s[i] == '"' || s[i] == '\'') ? s[i++] : 0;
            a = i;
            if (quote) while (i < len && s[i] != quote) ++i;
            else while (i < len && !space(s[i]) && s[i] != '>') ++i;
            int count = i-a;
            if (!strcmp(attr,"href") || !strcmp(attr,"src") || !strcmp(attr,"action")) n->href = attribute_string(d,s+a,count);
            else if (!strcmp(attr,"name")) n->name=attribute_string(d,s+a,count);
            else if (!strcmp(attr,"value")) n->value=attribute_string(d,s+a,count);
            else if (!strcmp(attr,"id") || !strcmp(attr,"class") || !strcmp(attr,"style") ||
                     !strcmp(attr,"type") || !strcmp(attr,"method")) {
                char *out = !strcmp(attr,"id") ? n->id : !strcmp(attr,"class") ? n->cls :
                    !strcmp(attr,"type") ? n->type : !strcmp(attr,"method") ? n->method : n->style;
                int cap = out == n->id ? sizeof n->id : out == n->cls ? sizeof n->cls :
                    out == n->type ? sizeof n->type : out == n->method ? sizeof n->method : sizeof n->style;
                if (count >= cap) count = cap-1;
                memcpy(out,s+a,(size_t)count); out[count] = 0;
                if(out==n->type || out==n->method)for(int j=0;j<count;++j)out[j]=lc(out[j]);
            }
            if (quote && i < len) ++i;
        }
        if (i < len) ++i;
        if (!strcmp(tag,"script") || !strcmp(tag,"style")) {
            int start = i, z = (int)strlen(tag);
            while (i+z+2 < len) {
                int j = 0;
                if (s[i] == '<' && s[i+1] == '/') {
                    while (j < z && lc(s[i+2+j]) == tag[j]) ++j;
                    if (j == z) break;
                }
                ++i;
            }
            if (!strcmp(tag,"style")) n->text = hb_dom_string(d,s+start,i-start);
            while (i < len && s[i] != '>') ++i;
            if (i < len) ++i;
        } else if (!self && !is_void(tag)) {
            if (depth >= DEPTH) { d->truncated = 1; break; }
            stack[depth++] = node;
        }
        if (d->truncated) break;
    }
    return !d->truncated;
}

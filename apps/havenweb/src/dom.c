#include "dom.h"
#include <string.h>
void hb_dom_init(hb_dom *d) {
    d->count = 0; d->used = 1; d->text[0] = 0; d->truncated = 0;
    hb_dom_add(d, -1, "document");
}
int hb_dom_add(hb_dom *d, int parent, const char *tag) {
    if (d->count >= HB_NODES || parent >= d->count) { d->truncated = 1; return -1; }
    int i = d->count++; hb_node *n = &d->nodes[i];
    memset(n, 0, sizeof *n); n->parent = parent; n->first = n->last = n->next = -1;
    strncpy(n->tag, tag, sizeof n->tag - 1);
    if (parent >= 0) {
        hb_node *p = &d->nodes[parent];
        if (p->last < 0) p->first = i;
        else d->nodes[p->last].next = i;
        p->last = i;
    }
    return i;
}
int hb_dom_string(hb_dom *d, const char *s, int len) {
    if (len < 0 || len >= HB_TEXT - d->used) { d->truncated = 1; return 0; }
    int i = d->used; memcpy(d->text + i, s, (size_t)len);
    d->text[i+len] = 0; d->used += len + 1; return i;
}
int hb_dom_text_content(const hb_dom *d,int node,char *out,int cap) {
    if(!out || cap<=0)return 0;
    out[0]=0;
    if(!d || node<0 || node>=d->count)return 0;
    int used=0,cur=node,steps=0;
    while(cur>=0 && steps++<d->count) {
        const hb_node *n=&d->nodes[cur];
        if(!strcmp(n->tag,"#text") && n->text>0 && n->text<d->used) {
            const char *s=d->text+n->text;
            while(*s && used<cap-1)out[used++]=*s++;
        }
        if(n->first>=0){cur=n->first;continue;}
        while(cur!=node && d->nodes[cur].next<0)cur=d->nodes[cur].parent;
        if(cur==node)break;
        cur=d->nodes[cur].next;
    }
    out[used]=0;return used;
}

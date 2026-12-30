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

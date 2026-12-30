#include "navigation.h"
#include <string.h>

void hb_nav_init(hb_navigation *n) { memset(n, 0, sizeof *n); n->count = 1; n->tabs[0].count = 1; }
int hb_tab_new(hb_navigation *n, int priv) {
    if (n->count >= HB_TABS) return 0;
    int i = n->count++; memset(&n->tabs[i], 0, sizeof n->tabs[i]);
    n->tabs[i].private_mode = !!priv; n->tabs[i].count = 1; n->active = i; return 1;
}
int hb_tab_close(hb_navigation *n, int i) {
    if (i < 0 || i >= n->count || n->tabs[i].pinned) return 0;
    if (!n->tabs[i].private_mode) { n->closed = n->tabs[i]; n->has_closed = 1; }
    if (n->count == 1) { memset(&n->tabs[0], 0, sizeof n->tabs[0]); n->tabs[0].count=1; n->active = 0; return 1; }
    for (int j = i; j + 1 < n->count; ++j) n->tabs[j] = n->tabs[j+1];
    --n->count;
    memset(&n->tabs[n->count],0,sizeof n->tabs[n->count]);
    if (n->active > i) --n->active;
    if (n->active >= n->count) n->active = n->count - 1;
    return 1;
}
int hb_tab_restore(hb_navigation *n) {
    if (!n->has_closed || !hb_tab_new(n, 0)) return 0;
    n->tabs[n->active] = n->closed; n->has_closed = 0; return 1;
}
int hb_tab_duplicate(hb_navigation *n) {
    int old = n->active;
    if (!hb_tab_new(n, n->tabs[old].private_mode)) return 0;
    n->tabs[n->active] = n->tabs[old]; n->tabs[n->active].pinned = 0; return 1;
}
int hb_nav_go(hb_tab *t, const char *url) {
    hb_url u;
    if (!hb_url_parse(url, &u)) return 0;
    for(int i=t->pos+1;i<t->count;++i)memset(t->trail[i],0,HB_URL_CAP);
    t->count = t->pos + 1;
    if (t->count >= HB_TRAIL) {
        memmove(t->trail, t->trail + 1, (HB_TRAIL - 1) * HB_URL_CAP);
        --t->count; --t->pos;
    }
    strcpy(t->trail[t->count++], u.full); t->pos = t->count - 1; t->scroll = 0; t->anchor_pending=1;return 1;
}
int hb_nav_move(hb_tab *t, int delta) {
    int p = t->pos + delta;
    if (!t->count || p < 0 || p >= t->count) return 0;
    t->pos = p; t->scroll = 0;t->anchor_pending=1;return 1;
}
const char *hb_nav_url(const hb_tab *t) { return t->count ? t->trail[t->pos] : ""; }

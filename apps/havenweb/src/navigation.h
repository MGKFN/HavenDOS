#ifndef HB_NAVIGATION_H
#define HB_NAVIGATION_H
#include "url.h"
#define HB_TABS 8
#define HB_TRAIL 32
typedef struct {
    char trail[HB_TRAIL][HB_URL_CAP];
    int pos, count, pinned, private_mode, scroll, anchor_pending;
} hb_tab;
typedef struct {
    hb_tab tabs[HB_TABS], closed;
    int count, active, has_closed;
} hb_navigation;
void hb_nav_init(hb_navigation *n);
int hb_tab_new(hb_navigation *n, int private_mode);
int hb_tab_close(hb_navigation *n, int index);
int hb_tab_restore(hb_navigation *n);
int hb_tab_duplicate(hb_navigation *n);
int hb_nav_go(hb_tab *t, const char *url);
int hb_nav_move(hb_tab *t, int delta);
const char *hb_nav_url(const hb_tab *t);
#endif

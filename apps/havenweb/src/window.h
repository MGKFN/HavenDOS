#ifndef HB_WINDOW_H
#define HB_WINDOW_H
#include "browser.h"
typedef struct { int x,y,w,h; } hb_rect;
typedef struct {
    hb_rect tabs[HB_TABS], add, back, forward, reload, home, address, shield, mark, downloads, menu, page, status;
} hb_geometry;
hb_geometry hb_geometry_make(int w,int h,int tabs);
int hb_hit(hb_rect r,int x,int y);
void hb_window_draw(hb_browser *b,int w,int h);
#endif

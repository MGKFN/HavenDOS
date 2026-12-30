#ifndef HB_WINDOW_H
#define HB_WINDOW_H
#include "browser.h"
typedef struct { int x,y,w,h; } hb_rect;
typedef struct {
    hb_rect tabs[HB_TABS], add, back, forward, reload, home, address, go, shield, mark, settings, downloads, menu, page, status;
} hb_geometry;
enum { HB_TOOL_BACK, HB_TOOL_FORWARD, HB_TOOL_RELOAD, HB_TOOL_HOME, HB_TOOL_ADDRESS,
       HB_TOOL_GO, HB_TOOL_MARK, HB_TOOL_SETTINGS, HB_TOOL_MENU, HB_TOOL_SHIELD,
       HB_TOOL_DOWNLOADS, HB_TOOLS };
hb_geometry hb_geometry_make(int w,int h,int tabs);
int hb_hit(hb_rect r,int x,int y);
hb_rect hb_tool_rect(const hb_geometry *g,int tool);
void hb_window_draw(hb_browser *b,int w,int h);
#endif

#ifndef HB_BROWSER_H
#define HB_BROWSER_H
#include "navigation.h"
#include "addressbar.h"
#include "network.h"
#include "html_parser.h"
#include "layout.h"
#include "bookmarks.h"
#include "history.h"
#include "downloads.h"
#include "storage.h"
#include "forms.h"
#include "resources.h"
#include "javascript.h"
enum { HB_VIEW_PAGE, HB_VIEW_MARKS, HB_VIEW_HISTORY, HB_VIEW_DOWNLOADS, HB_VIEW_SETTINGS };
typedef struct {
    hb_navigation nav;
    hb_response pages[HB_TABS], closed_page;
    hb_addressbar address;
    hb_settings prefs;
    hb_bookmarks marks;
    hb_history history;
    hb_downloads downloads;
    hb_forms forms[HB_TABS];
    hb_sheets sheets[HB_TABS];
    hb_js_state scripts[HB_TABS];
    hb_shield shield;
    hb_dom dom;
    hb_css css;
    hb_layout layout;
    int view, list_top, custom_edit, edit_index, layout_width, dirty, fetch_images, toolbar_focus;
    char history_query[128];
    unsigned layout_fg;
} hb_browser;
void hb_browser_init(hb_browser *b);
void hb_browser_key(hb_browser *b,int key,int mods);
void hb_browser_click(hb_browser *b,int x,int y,int w,int h);
void hb_browser_context(hb_browser *b,int x,int y,int w,int h);
void hb_browser_scroll(hb_browser *b,int wheel,int w,int h);
void hb_browser_draw(hb_browser *b);
#endif

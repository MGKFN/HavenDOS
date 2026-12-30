#ifndef HB_CSS_H
#define HB_CSS_H
#include "dom.h"

enum { HB_TOP, HB_RIGHT, HB_BOTTOM, HB_LEFT };
enum { HB_INLINE, HB_BLOCK, HB_NONE };
typedef struct {
    unsigned fg, bg, border, paint_bg;
    int size, bold, margin[4], padding[4], border_width, align, display;
    int width, width_percent, height, has_bg, has_paint_bg;
} hb_style;
typedef struct {
    char selector[64];
    hb_style values;
    unsigned mask, specificity;
} hb_css_rule;
typedef struct { hb_css_rule rules[256]; int count; } hb_css;
void hb_css_init(hb_css *c,const hb_dom *d);
hb_style hb_css_style(const hb_css *c,const hb_node *n,hb_style inherited);
#endif

#ifndef HB_CSS_H
#define HB_CSS_H
#include "dom.h"
typedef struct {
    unsigned fg, bg, border;
    int size, bold, margin, padding, border_width, align, hidden, has_bg;
} hb_style;
typedef struct { char selector[64]; hb_style values; unsigned mask; } hb_css_rule;
typedef struct { hb_css_rule rules[256]; int count; } hb_css;
void hb_css_init(hb_css *c, const hb_dom *d);
hb_style hb_css_style(const hb_css *c, const hb_node *n, hb_style inherited);
#endif

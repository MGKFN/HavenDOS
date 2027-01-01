#ifndef HB_CSS_H
#define HB_CSS_H
#include "dom.h"

enum { HB_TOP, HB_RIGHT, HB_BOTTOM, HB_LEFT };
enum { HB_INLINE, HB_BLOCK, HB_NONE };
typedef struct {
    unsigned fg, bg, border, paint_bg;
    int size, bold, margin[4], padding[4], border_width, align, display;
    int width, width_percent, height, has_bg, has_paint_bg;
    int size_value, size_unit, width_unit, height_unit;
    int min_width, max_width, min_height, max_height;
    int line_height, line_value, line_unit, white_space, underline, no_marker;
} hb_style;
typedef struct {
    char selector[64];
    hb_style values;
    unsigned mask, specificity;
} hb_css_rule;
typedef struct { hb_css_rule rules[256]; int count, work, exhausted; const hb_dom *dom; } hb_css;
#define HB_SHEETS 4
#define HB_SHEET_BYTES (32 * 1024)
typedef struct {
    struct { int node, state; char text[HB_SHEET_BYTES+1]; } item[HB_SHEETS];
    int count, initialized;
} hb_sheets;
void hb_css_init(hb_css *c,const hb_dom *d);
void hb_css_init_sheets(hb_css *c,const hb_dom *d,const hb_sheets *sheets);
hb_style hb_css_style(hb_css *c,const hb_node *n,hb_style inherited);
#endif

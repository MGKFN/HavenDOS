#ifndef HB_LAYOUT_H
#define HB_LAYOUT_H
#include "css_parser.h"
#define HB_RUNS 32768
typedef struct {
    int x,y,w,h,link,image,control;
    hb_style style;
    char text[96];
} hb_run;
typedef struct { hb_run runs[HB_RUNS]; int count, height, truncated; } hb_layout;
typedef int (*hb_measure)(const char *, int, int);
void hb_layout_page(hb_layout *out, const hb_dom *d, const hb_css *css,
                    int width, unsigned fg, hb_measure measure);
#endif

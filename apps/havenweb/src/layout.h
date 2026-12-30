#ifndef HB_LAYOUT_H
#define HB_LAYOUT_H
#include "css_parser.h"
#define HB_RUNS 32768
typedef struct {
    int x,y,w,h,link,image,control,box,label;
    hb_style style;
    char text[96];
} hb_run;
typedef struct { hb_run runs[HB_RUNS]; int anchor_y[HB_NODES]; int count, height, truncated; } hb_layout;
typedef int (*hb_measure)(const char *, int, int);
typedef struct { int x,y,w,h; } hb_clip;
/* Intersect a document rectangle, after scrolling, with the viewport. */
int hb_clip_rect(int x,int y,int w,int h,int scroll,int view_w,int view_h,hb_clip *out);
void hb_layout_page(hb_layout *out, const hb_dom *d, hb_css *css,
                    int width, unsigned fg, hb_measure measure);
#endif

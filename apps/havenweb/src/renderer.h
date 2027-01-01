#ifndef HB_RENDERER_H
#define HB_RENDERER_H
#include "layout.h"
#include "forms.h"
#include <haven.h>
void hb_render(const hb_layout *layout,int x,int y,int w,int h,int scroll,hv_theme theme,
               const hb_dom *dom,const hb_forms *forms);
unsigned hb_readable(unsigned fg,unsigned bg);
int hb_render_link(const hb_layout *layout,int x,int y,int scroll);
int hb_render_control(const hb_layout *layout,int x,int y,int scroll);
int hb_render_label(const hb_layout *layout,int x,int y,int scroll);
#endif

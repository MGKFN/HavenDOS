#include "window.h"
#include <string.h>

static hb_rect rect(int x,int y,int w,int h) { return (hb_rect){x,y,w,h}; }
int hb_hit(hb_rect r,int x,int y) {
    return r.w>0 && r.h>0 && x>=r.x && y>=r.y && x<r.x+r.w && y<r.y+r.h;
}
hb_rect hb_tool_rect(const hb_geometry *g,int tool) {
    switch(tool) {
    case HB_TOOL_BACK:return g->back;
    case HB_TOOL_FORWARD:return g->forward;
    case HB_TOOL_RELOAD:return g->reload;
    case HB_TOOL_HOME:return g->home;
    case HB_TOOL_ADDRESS:return g->address;
    case HB_TOOL_GO:return g->go;
    case HB_TOOL_MARK:return g->mark;
    case HB_TOOL_SETTINGS:return g->settings;
    case HB_TOOL_MENU:return g->menu;
    case HB_TOOL_SHIELD:return g->shield;
    case HB_TOOL_DOWNLOADS:return g->downloads;
    default:return (hb_rect){0,0,0,0};
    }
}
hb_geometry hb_geometry_make(int w,int h,int count) {
    hb_geometry g;memset(&g,0,sizeof g);
    if(count<1)count=1;
    if(count>HB_TABS)count=HB_TABS;
    int tw=(w-50)/count;
    if(tw>190)tw=190;
    if(tw<1)tw=1;
    for(int i=0;i<count;++i)g.tabs[i]=rect(6+i*tw,4,tw>3?tw-3:1,29);
    g.add=rect(8+count*tw,4,32,29);
    int compact=w<540, bw=compact?27:34, x=6, y=39;
    g.back=rect(x,y,bw,34);x+=bw+3;
    g.forward=rect(x,y,bw,34);x+=bw+3;
    g.reload=rect(x,y,bw,34);x+=bw+3;
    g.home=rect(x,y,bw,34);x+=bw+3;
    if(!compact){g.shield=rect(x,y,bw,34);x+=bw+3;}
    int right=w-5;
    g.menu=rect(right-bw,y,bw,34);right-=bw+3;
    g.settings=rect(right-bw,y,bw,34);right-=bw+3;
    g.mark=rect(right-bw,y,bw,34);right-=bw+3;
    if(!compact){g.downloads=rect(right-bw,y,bw,34);right-=bw+3;}
    int go_width=compact?32:42;
    g.go=rect(right-go_width,y,go_width,34);
    g.address=rect(x,y,g.go.x-x-3,34);
    if(g.address.w<0)g.address.w=0;
    g.page=rect(0,79,w,h>103?h-103:0);
    g.status=rect(0,h-24,w,24);
    return g;
}

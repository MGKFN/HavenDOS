#include "browser.h"
#include <haven.h>
static hb_browser browser;
HV_STACK(1024 * 1024);
int main(void) {
    hv_input in;
    hv_title("Haven Browser");
    hb_browser_init(&browser);
    while(hv_frame_ms(&in,500)) {
        if(in.key>=0)hb_browser_key(&browser,in.key,hv_mods());
        if(in.pressed && in.inside)hb_browser_click(&browser,in.mx,in.my,hv_width(),hv_height());
        if(in.right && in.inside)hb_browser_context(&browser,in.mx,in.my,hv_width(),hv_height());
        if(in.wheel)hb_browser_scroll(&browser,in.wheel,hv_width(),hv_height());
        hb_browser_draw(&browser);
    }
    return 0;
}

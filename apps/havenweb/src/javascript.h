#ifndef HB_JAVASCRIPT_H
#define HB_JAVASCRIPT_H
#include "dom.h"
#include "network.h"
#define HB_JS_CHANGES 32
typedef struct {
    struct { int node; char text[256]; } changes[HB_JS_CHANGES];
    int count, initialized, scripts, failed, timed_out;
    char console[256];
} hb_js_state;
/* Execute once per navigation. Replay bounded text changes on a rebuilt DOM. */
void hb_js_run(hb_js_state *state,hb_dom *dom,const hb_url *base,hb_shield *shield);
void hb_js_replay(const hb_js_state *state,hb_dom *dom);
#endif

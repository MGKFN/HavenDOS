/* haven_main.c -- DOOM on HavenDOS: the window, the keys and the mouse.
 *
 * Copyright (C) 2026 Tech Haven Studios. Part of a port of doomgeneric
 * (https://github.com/ozkl/doomgeneric), which is Chocolate Doom, which is
 * id Software's DOOM. GPL 2 or later, like the rest: see LICENSE.
 *
 * Changed in the engine itself, marked HAVENDOS there: i_sound.c (does not
 * ask for SDL), i_system.c (errors in a dialog) and g_game.c (what comes
 * after a timed demo). */
#include <haven.h>
#include <stdlib.h>
#include <string.h>
#include "doomgeneric.h"
#include "doomkeys.h"
#include "doomtype.h"
#include "d_event.h"
#include "doomstat.h"

HV_STACK(1024 * 1024);

extern void haven_mix(void);
struct color { uint32_t b : 8, g : 8, r : 8, a : 8; };      /* i_video.h */
extern struct color colors[256];

static hv_input g_in;
static int      g_down;

void haven_error(const char *msg) { hv_message("DOOM stopped", msg); }

/* ── the benchmark: B on the title. The first minute of DOOM's own first demo
   (id's -timedemo), one picture for every step of the game, so every PC draws
   the same 2100 pictures and only the time they take is different. ── */
#define BENCH_PICTURES 2100
static enum { B_OFF, B_RUN, B_DONE, B_STOP } g_bench;
static hv_bench g_b;
extern boolean timingdemo;
void G_TimeDemo(char *name);
boolean G_CheckDemoStatus(void);
void D_StartTitle(void);

void haven_bench_done(void) { if (g_bench == B_RUN) g_bench = B_DONE; }      /* g_game.c: the demo is over */
static int on_title(void) { return !usergame && !menuactive && g_bench == B_OFF; }
static void bench_step(void)
{
    static int n;
    if (g_bench == B_RUN) {
        /* the first pictures load the level and melt the title away */
        if (++n == 3) hv_bench_part(&g_b, "Demo 1");
        hv_bench_frame(&g_b);
        if (n < BENCH_PICTURES + 3) return;
    }
    n = 0;
    if (timingdemo) { int stop = g_bench == B_STOP; G_CheckDemoStatus(); if (stop) g_bench = B_STOP; }
    if (g_bench == B_STOP) hv_bench_stop(&g_b);
    else {
        int r = hv_bench_result(&g_b, "DOOM");
        if (r < 0) exit(0);
        if (r) { hv_bench_begin(&g_b); G_TimeDemo("demo1"); g_bench = B_RUN; return; }
    }
    g_bench = B_OFF;
    D_StartTitle();
}

void DG_Init(void) { }
void DG_SetWindowTitle(const char *title) { (void)title; }
uint32_t DG_GetTicksMs(void) { return hv_ms(); }
void DG_SleepMs(uint32_t ms) { haven_mix(); hv_sleep(ms); }

/* 320x200 into the window: as large as fits at 4:3, which is what those
   pixels were on a monitor in 1993 */
void DG_DrawFrame(void)
{
    static int xs[4096];
    static uint32_t pal[256];
    int w, h, mx, my;

    haven_mix();
    if (!hv_poll(&g_in)) exit(0);                    /* the window was closed */
    uint32_t *c = hv_canvas(&w, &h);
    if (!c || w > 4096) return;
    int dw = w, dh = w * 3 / 4;
    if (dh > h) { dh = h; dw = h * 4 / 3; }
    int x0 = (w - dw) / 2, y0 = (h - dh) / 2;
    if (dw <= 0 || dh <= 0) return;
    memcpy(pal, colors, sizeof pal);
    for (int i = 0; i < 256; i++) pal[i] &= 0xFFFFFF;
    for (int x = 0; x < dw; x++) xs[x] = x * 320 / dw;
    if (y0) { hv_fill(0, 0, w, y0, 0); hv_fill(0, y0 + dh, w, h - y0 - dh, 0); }
    if (x0) { hv_fill(0, 0, x0, h, 0); hv_fill(x0 + dw, 0, w - x0 - dw, h, 0); }
    int last = -1;
    for (int y = 0; y < dh; y++) {
        uint32_t *d = c + (y0 + y) * w + x0;
        int sy = y * 200 / dh;
        if (sy == last) { memcpy(d, d - w, (size_t)dw * 4); continue; }
        const uint8_t *s = (const uint8_t *)DG_ScreenBuffer + sy * 320;
        for (int x = 0; x < dw; x++) d[x] = pal[s[xs[x]]];
        last = sy;
    }
    if (on_title()) {
        hv_round(x0 + dw - 134, y0 + dh - 40, 122, 28, 8, 0x181818);
        hv_text_center(x0 + dw - 134, y0 + dh - 35, 122, "B  Benchmark", 14, 0, 0xd8d8d8, 0x181818);
    }
    hv_sys->present();
    if (g_bench != B_OFF) return;

    /* the mouse turns; up and down do nothing, as people expect today */
    hv_mouse_motion(&mx, &my);
    int down = g_in.down && g_in.inside;
    if ((mx && g_in.inside) || down != g_down) {
        event_t e;
        memset(&e, 0, sizeof e);
        e.type = ev_mouse;
        e.data1 = down;
        e.data2 = g_in.inside ? mx * 4 : 0;
        D_PostEvent(&e);
        g_down = down;
    }
}

int DG_GetKey(int *pressed, unsigned char *key)
{
    /* DOOM's names for the keys of a set 1 scan code */
    static const char plain[] = "\0\0331234567890-=\177\tqwertyuiop[]\r\0asdfghjkl;'`\0\\zxcvbnm,./";
    static unsigned char also;                       /* a second meaning, still to send */
    static int also_down;
    int code, down;
    if (also) { *key = also; *pressed = also_down; also = 0; return 1; }
    while (hv_key_event(&code, &down)) {
        unsigned char k = 0;
        switch (code) {
        case HV_SC_LEFT:  k = KEY_LEFTARROW; break;
        case HV_SC_RIGHT: k = KEY_RIGHTARROW; break;
        case HV_SC_UP:    k = KEY_UPARROW; break;
        case HV_SC_DOWN:  k = KEY_DOWNARROW; break;
        case HV_SC_LCTRL: case HV_SC_RCTRL: k = KEY_FIRE; break;
        case HV_SC_SPACE: k = KEY_USE; break;
        case HV_SC_LSHIFT: case HV_SC_RSHIFT: k = KEY_RSHIFT; break;
        case HV_SC_LALT:  case HV_SC_RALT: k = KEY_LALT; break;
        case HV_SC_HOME:  k = KEY_HOME; break;
        case HV_SC_END:   k = KEY_END; break;
        case HV_SC_PGUP:  k = KEY_PGUP; break;
        case HV_SC_PGDN:  k = KEY_PGDN; break;
        case HV_SC_F11:   break;                     /* full screen: HavenDOS's own */
        case 0x80 | HV_SC_ENTER: k = KEY_ENTER; break;
        default:
            if (code >= HV_SC_F1 && code < HV_SC_F1 + 10) k = (unsigned char)(KEY_F1 + code - HV_SC_F1);
            else if (code < (int)sizeof plain - 1) k = (unsigned char)plain[code];
        }
        if (!k) continue;
        if (g_bench != B_OFF) { if (down && k == 27 && g_bench == B_RUN && demoplayback) g_bench = B_STOP; continue; }
        if (down && k == 'b' && on_title()) { hv_bench_begin(&g_b); G_TimeDemo("demo1"); g_bench = B_RUN; continue; }
        /* WASD walk, and stay letters too: for the menu, and for cheats */
        if (!menuactive || !down) {
            also = k == 'w' ? KEY_UPARROW : k == 's' ? KEY_DOWNARROW : k == 'a' ? KEY_STRAFE_L : k == 'd' ? KEY_STRAFE_R : 0;
            also_down = down;
        }
        *pressed = down; *key = k;
        return 1;
    }
    return 0;
}

int main(void)
{
    static char *args[] = { "doom", "-iwad", "doom1.wad", 0 };
    doomgeneric_Create(3, args);
    for (;;) { doomgeneric_Tick(); if (g_bench != B_OFF) bench_step(); }
}

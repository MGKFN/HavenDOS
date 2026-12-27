/* haven_main.c -- DOOM on HavenDOS: the window, the keys and the mouse.
 *
 * Copyright (C) 2026 Tech Haven Studios. Part of a port of doomgeneric
 * (https://github.com/ozkl/doomgeneric), which is Chocolate Doom, which is
 * id Software's DOOM. GPL 2 or later, like the rest: see LICENSE.
 *
 * Changed in the engine itself, marked HAVENDOS there: i_sound.c (does not
 * ask for SDL), i_system.c (errors in a dialog), g_game.c (what comes after a
 * timed demo), m_menu.c (Graphic Detail opens the panel below), and all that
 * draws, for pictures of up to 1280x800: begin at i_video.h. */
#include <haven.h>
#include <stdlib.h>
#include <string.h>
#include "doomgeneric.h"
#include "doomkeys.h"
#include "doomtype.h"
#include "d_event.h"
#include "doomstat.h"
#include "i_video.h"
#include "w_wad.h"
#include "z_zone.h"

HV_STACK(1024 * 1024);

extern void haven_mix(void);

static hv_input g_in;
static int      g_down, g_had, g_click;    /* the button; the game has the mouse; a click that is not for the game */
int M_PointAt(int x, int y);               /* m_menu.c */

/* ── graphics: G, or Options > Graphic Detail ── */
enum { G_SIZE, G_LIGHT, G_SHAPE, G_FPS, G_N };
static const char *const size_[] = { "320 x 200", "640 x 400", "960 x 600", "1280 x 800" },
                  *const light_[] = { "Normal", "+ 1", "+ 2", "+ 3", "+ 4" },
                  *const shape_[] = { "4:3, as in 1993", "Whole window" }, *const off_on[] = { "Off", "On" };
static hv_setting g_gfx[G_N] = {
    { "Resolution", size_, 4, 0, { 0, 1, 2, 3 } },
    { "Brightness", light_, 5, 0, { -1, -1, -1, -1 } },
    { "Picture", shape_, 2, 0, { -1, -1, -1, -1 } },
    { "Show fps", off_on, 2, 0, { -1, -1, -1, -1 } },
};
static int g_panel;                              /* asked for: opens between two pictures */
static int g_release;                            /* and the keys held before it are let go */
static uint8_t g_held[256];

void haven_graphics(void) { g_panel = 1; }
static void settings(void) { hires_wanted = g_gfx[G_SIZE].now + 1; usegamma = g_gfx[G_LIGHT].now; }
static void panel(void)
{
    g_panel = 0;
    int r = hv_graphics("DOOM", g_gfx, G_N);
    if (r < 0) exit(0);
    if (r) { settings(); I_SetPalette(W_CacheLumpName("PLAYPAL", PU_CACHE)); }
    g_release = 1;
}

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
static void bench_start(void)
{
    hv_bench_begin(&g_b);
    g_b.quality = hv_graphics_name(g_gfx, G_N);
    G_TimeDemo("demo1");
    g_bench = B_RUN;
}
static void bench_step(void)
{
    static int n;
    if (g_bench == B_RUN) {
        /* the first pictures load the level and melt the title away */
        if (++n == 3) hv_bench_part(&g_b, "Demo 1");
        hv_bench_frame(&g_b);
        g_b.w = vid_w; g_b.h = vid_h;           /* what is drawn, not the window */
        if (n < BENCH_PICTURES + 3) return;
    }
    n = 0;
    if (timingdemo) { int stop = g_bench == B_STOP; G_CheckDemoStatus(); if (stop) g_bench = B_STOP; }
    if (g_bench == B_STOP) hv_bench_stop(&g_b);
    else {
        int r = hv_bench_result(&g_b, "DOOM");
        if (r < 0) exit(0);
        if (r) { bench_start(); return; }
    }
    g_bench = B_OFF;
    D_StartTitle();
}

void DG_Init(void) { }
void DG_SetWindowTitle(const char *title) { (void)title; }
uint32_t DG_GetTicksMs(void) { return hv_ms(); }
void DG_SleepMs(uint32_t ms) { haven_mix(); hv_sleep(ms); }

/* The picture into the window: as large as fits at 4:3, which is what 320x200
   was on a monitor in 1993, or all of it */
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
    if (g_gfx[G_SHAPE].now) dh = h;
    else if (dh > h) { dh = h; dw = h * 4 / 3; }
    int x0 = (w - dw) / 2, y0 = (h - dh) / 2;
    if (dw <= 0 || dh <= 0) return;
    memcpy(pal, colors, sizeof pal);
    for (int i = 0; i < 256; i++) pal[i] &= 0xFFFFFF;
    for (int x = 0; x < dw; x++) xs[x] = x * vid_w / dw;
    if (y0) { hv_fill(0, 0, w, y0, 0); hv_fill(0, y0 + dh, w, h - y0 - dh, 0); }
    if (x0) { hv_fill(0, 0, x0, h, 0); hv_fill(x0 + dw, 0, w - x0 - dw, h, 0); }
    int last = -1;
    for (int y = 0; y < dh; y++) {
        uint32_t *d = c + (y0 + y) * w + x0;
        int sy = y * vid_h / dh;
        if (sy == last) { memcpy(d, d - w, (size_t)dw * 4); continue; }
        const uint8_t *s = I_VideoBuffer + sy * vid_w;
        for (int x = 0; x < dw; x++) d[x] = pal[s[xs[x]]];
        last = sy;
    }
    if (g_gfx[G_FPS].now) hv_fps(x0 + 10, y0 + 10);
    if (on_title()) {
        hv_round(x0 + 12, y0 + dh - 40, 112, 28, 8, 0x181818);
        hv_text_center(x0 + 12, y0 + dh - 35, 112, "G  Graphics", 14, 0, 0xd8d8d8, 0x181818);
        hv_round(x0 + dw - 134, y0 + dh - 40, 122, 28, 8, 0x181818);
        hv_text_center(x0 + dw - 134, y0 + dh - 35, 122, "B  Benchmark", 14, 0, 0xd8d8d8, 0x181818);
    }
    hv_sys->present();
    if (g_bench != B_OFF) return;

    int down = g_in.down && g_in.inside, x = g_in.mx - x0, y = g_in.my - y0;
    if (usergame && !menuactive && !paused && gamestate == GS_LEVEL) {
        /* the mouse turns; up and down do nothing, as people expect today */
        hv_mouse_motion(&mx, &my);
        g_had = 1;
    } else {
        mx = my = 0;
        if (g_had) { hv_pointer(HV_PTR_ARROW); g_had = 0; }          /* to choose with */
    }
    static int lx, ly;
    int moved = g_in.mx != lx || g_in.my != ly;                      /* resting on an item does not choose it */
    lx = g_in.mx; ly = g_in.my;
    if (menuactive) {
        if (g_in.inside && (moved || g_in.pressed)) {
            int key = M_PointAt(x * 320 / dw, y * 200 / dh);
            if (key && g_in.pressed) {
                event_t e;
                memset(&e, 0, sizeof e);
                e.type = ev_keydown; e.data1 = key;
                D_PostEvent(&e);
            }
        }
        g_click = down;                                              /* this click is not a shot */
        down = 0;
    } else if (on_title() && g_in.pressed && g_in.inside && y >= dh - 40 && y < dh - 12) {
        if (x >= 12 && x < 124) { g_panel = 1; return; }
        if (x >= dw - 134 && x < dw - 12) { bench_start(); return; }
    }
    if (g_click) { g_click = g_in.down; down = 0; }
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
    if (g_release) {
        also = 0;
        for (int i = 0; i < 256; i++) if (g_held[i]) { g_held[i] = 0; *key = (unsigned char)i; *pressed = 0; return 1; }
        g_release = 0;
    }
    if (also) { *key = also; *pressed = also_down; g_held[also] = (uint8_t)also_down; also = 0; return 1; }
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
        if (down && k == 'b' && on_title()) { bench_start(); continue; }
        if (down && k == 'g' && !menuactive) { g_panel = 1; continue; }
        /* WASD walk, and stay letters too: for the menu, and for cheats */
        if (!menuactive || !down) {
            also = k == 'w' ? KEY_UPARROW : k == 's' ? KEY_DOWNARROW : k == 'a' ? KEY_STRAFE_L : k == 'd' ? KEY_STRAFE_R : 0;
            also_down = down;
        }
        *pressed = down; *key = k; g_held[k] = (uint8_t)down;
        return 1;
    }
    return 0;
}

int main(void)
{
    static char *args[] = { "doom", "-iwad", "doom1.wad", 0 };
    hv_graphics_load(g_gfx, G_N, HV_MEDIUM);
    settings();
    doomgeneric_Create(3, args);
    settings();                                  /* DOOM read its own file */
    for (;;) {
        doomgeneric_Tick();
        if (g_bench != B_OFF) bench_step();
        else if (g_panel) panel();
    }
}

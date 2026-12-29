/* drivers/wm_core.inc -- the window manager's pixels (v0.9.8)
 *
 * Included at the end of drivers/vga.c: it works on the same framebuffer,
 * cell renderer and pointer, and needs their statics.
 *
 * Kyan, 24 Nov 2026: HavenDOS "feels old"; he chose a pixel desktop, step
 * by step -- 0.9.8 is the desktop. Until now the screen WAS one console:
 * the task in front owned every cell, and an app's window -- title bar,
 * taskbar, the desktop around an 80x25 box -- was drawn as characters
 * into that app's own console. Here the screen becomes a stack of LAYERS,
 * drawn in pixels:
 *
 *     the desktop      slot 0's console, on the grid as before
 *     the windows      each an app's console, its viewport only, at any
 *                      pixel position, with a title bar, an edge, round
 *                      corners and a shadow -- bottom to top
 *     the taskbar      painted by a callback (shell/taskbar.c)
 *     a popup          the Start menu (shell/startmenu.c), on top
 *     the pointer      over everything
 *
 * EVERY PIXEL IS PAINTED ONCE, BY ITS OWNER. wm_owner(x,y) is the topmost
 * layer whose shape holds the pixel; a layer paints only pixels it owns,
 * darkened by the shadows of windows above it. So a window moving, a cell
 * of a window behind changing, a menu opening, never paint something that
 * is then painted over: nothing flickers, and no off-screen copy of the
 * screen is needed (a 1920x1080 one would be 8 MB of the 128 MB minimum).
 *
 * Cells are still what apps draw. Each console keeps its own record of what
 * is on the glass (wm_painted[slot][], the desktop's is fbc_painted[]), and
 * a cell that changes is painted where its window is now -- also when the
 * window is behind another, and also when it is not the task running.
 *
 * WM mode is on only while the desktop session runs (vga_wm_enable). Off,
 * every line of the console behaves exactly as it did in 0.9.7.10.
 */
#include "../include/icons.h"
#include "../include/icons_color.h"   /* v0.9.15.1: Kyan's full-colour icons */
#include "../include/font_ui.h"
#include "../include/wm.h"

#define WM_SLOTS 8

typedef struct {
    int       on;
    uint16_t *cells;
    int       vx, vy, vw, vh;      /* its viewport, in its console's cells */
    int       x, y;                /* content's top-left on the screen, px */
    int       mode;                /* WM_FLOAT, WM_MAXED                   */
    int       min;
    char      title[40];
    int       icon;
    int       hover, down;         /* WMP_* of the title bar               */
    int       full;                /* has the whole screen while in front   */
    /* v0.9.9: THE WINDOW'S OWN PIXELS. Its content is pw x ph pixels at
       (x,y); its cells are cw x ch pixels each (the console's cell, or
       its own size when the app zooms), starting padx/pady into the
       content. surf is that content, kept: cells are drawn into it when
       they change, and the screen is copied from it -- a window moved,
       uncovered or resized is a copy, not every glyph drawn again. No
       surface (no memory for one) and the cells are drawn straight to
       the screen, as in 0.9.8. */
    int       cw, ch, pw, ph, padx, pady, skip;
    uint32_t *surf;  uint32_t surf_pg;
    uint8_t  *gl;    uint32_t gl_pg;   int gl_w, gl_h, gl_aa;
    /* v0.9.10: the app draws the surface itself (vga_wm_canvas): cells
       are not drawn into it, and nothing of its console is shown */
    int       own;
    int       edges;               /* v0.9.20.2: WMT_*, snapped only      */
    int       stale;               /* ... its pixels are of its last size   */
    /* v0.9.21: tabs. Each tab is a window of its own (its own task and
       console); one of them shows, with all of their names in its title
       bar, the others are hidden. ntab 0: a window without tabs. */
    int       ntab, hid;
    signed char tab[12];
    char      tabname[24];
} wm_win_t;

static int wm_lite;                                        /* v0.9.10 */
static uint32_t *wm_wall; static uint32_t wm_wall_pg; static int wm_wall_w, wm_wall_h;
extern void *pmm_alloc_big(uint32_t nblocks);   /* above 4 GB on 64-bit: CPU-only pixels */
extern void  pmm_free_big(void *p, uint32_t nblocks);

/* ── v0.9.18.10: THE SCREEN WITHOUT THE POINTER ───────────────────────
   Kyan, 20 Dec: "slowdowns when the mouse moves". Every move of the
   pointer repainted what had been under it from the layers: the
   desktop's cells and icons, a window's surface -- and, over the
   taskbar or the Start menu, the WHOLE bar or menu drawn again (its
   icons, its text, the clock) for a 38-pixel square, twice a move.

   Now every pixel the window manager puts on the screen is also put in
   wm_mir, a copy of the screen in ordinary memory without the pointer.
   A move puts back the old square from the copy and draws the arrow
   over the new one: two small copies, nothing painted. The copy is
   trusted only while wm_mir_ok -- set by a whole-screen paint, cleared
   by any write to the screen that does not come through here (the
   console's own path in vga.c) -- and the old way is used otherwise. */
static uint32_t *wm_mir; static uint32_t wm_mir_pg, wm_mir_w, wm_mir_h;
static int wm_mir_off;                          /* `perf bench` times the old way */
/* the copy is the screen's size, or not used (a mode change until the next whole paint) */
#define MIR_ON (wm_mir && wm_mir_w == fbc_w && wm_mir_h == fbc_h)
static inline void mir_px(int x, int y, uint32_t c)
{
    if (MIR_ON) wm_mir[(uint32_t)y * wm_mir_w + (uint32_t)x] = c;
}
/* ── v0.9.20.2: PAINTED OUT OF SIGHT ───────────────────────────────────
   Kyan, 23 Dec: "some parts do flicker in OS". The taskbar, the Start
   menu, menus, title bars and the icons on the desktop were painted on
   the screen itself: first the background, then the text and icons over
   it, and the pointer last of all. Each repaint blanked them for a
   moment. Now, while the copy is trusted, everything is painted in the
   copy only, and wm_show() puts the finished rectangle on the screen,
   each row once, with the pointer already in it. */
static int wm_direct;                           /* vga_px_direct(): the boot splash */
#define TO_MIR (wm_mir_ok && !wm_direct && MIR_ON)
static int mir_ensure(void)
{
    if (wm_mir && wm_mir_w == fbc_w && wm_mir_h == fbc_h) return 1;
    if (wm_mir) { pmm_free_big(wm_mir, wm_mir_pg); wm_mir = 0; wm_mir_pg = 0; }
    wm_mir_ok = 0;
    uint32_t pg = (fbc_w * fbc_h * 4u + 4095u) / 4096u;
    if (!pg) return 0;
    wm_mir = (uint32_t *)pmm_alloc_big(pg);
    if (!wm_mir) return 0;
    wm_mir_pg = pg; wm_mir_w = fbc_w; wm_mir_h = fbc_h;
    return 1;
}

static wm_win_t  wm_w[WM_SLOTS];
static uint16_t  wm_painted[WM_SLOTS][VGA_CELLS_MAX];
static int       wm_z[WM_SLOTS], wm_nz;       /* window slots, bottom to top */
static int       wm_front;
static int       wm_quiet;       /* v0.9.20.2: vga_wm_quiet() */
static uint16_t *wm_solo_cells;               /* a console that has the whole screen */
static uint16_t  wm_solo_painted[VGA_CELLS_MAX];
static int       wm_solo_depth;
static wm_paint_fn wm_bar_fn;
static wm_paint_fn wm_pop_fn;
static int       wm_pop_x, wm_pop_y, wm_pop_w, wm_pop_h;
/* v0.9.10: a menu, above even the popup (a right-click menu over the
   Start menu, over the desktop, over a window) */
static wm_paint_fn wm_menu_fn;
static int       wm_menu_x, wm_menu_y, wm_menu_w, wm_menu_h;

/* ── metrics ────────────────────────────────────────────────────────── */
int vga_wm_title_h(void){ return fbc_chp >= 24u ? (int)fbc_chp : 2 * (int)fbc_chp; }
/* The taskbar covers the grid's last row(s) and whatever is left of the
   screen below them, so nothing of the desktop's own last row shows. */
/* v0.9.15: and taller -- Kyan, "start menu bar needs bigger": at least
   one and a half title bars (48 px on a 32 px title bar, as on Windows 11),
   whole rows of the grid, at most four. */
int vga_wm_bar_rows(void)
{
    /* v0.9.15.1: 1.25x a title bar (0.9.15 asked 1.5x, which took two rows
       on the HP: 76 px, "a bit too big" -- Kyan, 7 Dec) */
    int tr = fbc_chp >= 24u ? 1 : 2, want = vga_wm_title_h() * 5 / 4;
    while (tr < 4 && (int)fbc_h - ((int)fbc_oy + (g_rows - tr) * (int)fbc_chp) < want) tr++;
    return tr;
}
int vga_wm_bar_h(void)
{
    int tr = vga_wm_bar_rows();
    int y0 = (int)fbc_oy + (g_rows - tr) * (int)fbc_chp;
    int h = (int)fbc_h - y0;
    return h < vga_wm_title_h() ? vga_wm_title_h() : h;
}
int vga_wm_title_rows(void){ return fbc_chp >= 24u ? 1 : 2; }
static int wm_radius(void){ int r = vga_wm_title_h() / 4; return r < 4 ? 4 : r; }
static int wm_shadow(void){ int s = vga_wm_title_h() / 2; return s < 8 ? 8 : s; }
/* v0.9.9: how far a shadow reaches past its layer -- its depth plus the
   offset it is cast at (shadow_at). Every repaint of a layer that moved,
   and the "nothing above" test, use this: with the depth alone, the last
   few rows of an old shadow were left behind when a window moved. */
static int wm_shade_ext(void){ int s = wm_shadow(); return s + s / 3 + 1; }
int vga_wm_font_px(void)
{
    int t = vga_wm_title_h() / 2;
    return t < 12 ? 12 : t > 24 ? 24 : t;
}
int vga_screen_w(void){ return (int)fbc_w; }
/* The pointer reaches the grid, not the margins beside it: whatever has
   to be clicked is laid out between these two. */
void vga_wm_reach(int *x0, int *x1)
{
    *x0 = (int)fbc_ox; *x1 = (int)fbc_ox + g_cols * (int)fbc_cwp;
}
int vga_screen_h(void){ return (int)fbc_h; }
int vga_cell_w(void){ return (int)fbc_cwp; }
int vga_cell_h(void){ return (int)fbc_chp; }
void vga_mouse_px(int col, int row, int fx, int fy, int *x, int *y)
{
    *x = (int)fbc_ox + col * (int)fbc_cwp + fx;
    *y = (int)fbc_oy + row * (int)fbc_chp + fy;
}

/* ── the layers, rebuilt when anything moves ────────────────────────── */
enum { LT_DESK, LT_WIN, LT_BAR, LT_POP, LT_SOLO, LT_MENU };
typedef struct { int type, slot, x0, y0, x1, y1, r, sh; } wm_layer_t;
static wm_layer_t wm_L[WM_SLOTS + 4];
static int        wm_nL;

static void win_content(const wm_win_t *w, int *x0, int *y0, int *x1, int *y1)
{
    *x0 = w->x; *y0 = w->y;
    *x1 = w->x + w->pw; *y1 = w->y + w->ph;
}
static int win_border(const wm_win_t *w){ return w->mode == WM_FLOAT ? 1 : 0; }
static void win_frame(const wm_win_t *w, int *x0, int *y0, int *x1, int *y1)
{
    int b = win_border(w);
    win_content(w, x0, y0, x1, y1);
    if (w->mode == WM_FULL) return;       /* v0.9.9: the content is all of it */
    if (w->mode == WM_TILED) { *y0 -= vga_wm_title_h(); return; }   /* v0.9.9 */
    if (w->mode == WM_MAXED) {            /* edge to edge, from the top */
        /* v0.9.8.2: down to the taskbar, whatever size the content is --
           an 80x25 app maximised sits in the middle of it */
        /* v0.9.9: across as far as the pointer reaches -- its buttons must
           be clickable where the grid does not fill the screen */
        vga_wm_reach(x0, x1); *y0 = 0;
        if (wm_bar_fn && (int)fbc_h - vga_wm_bar_h() > *y1) *y1 = (int)fbc_h - vga_wm_bar_h();
        return;
    }
    *x0 -= b; *x1 += b; *y1 += b; *y0 -= vga_wm_title_h() + b;
}
/* the title bar's rectangle */
static void win_title(const wm_win_t *w, int *x0, int *y0, int *x1, int *y1)
{
    int fx0, fy0, fx1, fy1, cx0, cy0, cx1, cy1, b = win_border(w);
    win_frame(w, &fx0, &fy0, &fx1, &fy1);
    win_content(w, &cx0, &cy0, &cx1, &cy1);
    *x0 = fx0 + b; *x1 = fx1 - b; *y0 = fy0 + b; *y1 = cy0;
    if (w->mode == WM_MAXED) {            /* v0.9.8.2: the grid's title rows */
        int t = (int)fbc_oy + vga_wm_title_rows() * (int)fbc_chp;
        if (t < vga_wm_title_h()) t = vga_wm_title_h();
        if (t < *y1) *y1 = t;
    }
}

/* v0.9.19.5: THE STAGE -- a picture the size of the screen that one console
   draws in pixels, over everything: the sign-in screen, setup, the
   installer, the screensavers. It is a "whole screen" layer like
   vga_wm_solo()'s, so the pointer, the clicks, night light and other
   tasks' windows behave as they do there; only what is painted differs. */
static uint32_t *wm_stage, wm_stage_pg;
static uint16_t *wm_stage_cells;
static int       wm_stage_depth, wm_stage_was_on;
static int       wm_strip;     /* v0.9.19.7: rows at the top that are not the app's */

static int front_full(void)
{
    return wm_front > 0 && wm_front < WM_SLOTS && wm_w[wm_front].on && wm_w[wm_front].full
        && !wm_w[wm_front].min;
}
static void wm_rebuild(void)
{
    wm_nL = 0;
    if (wm_solo_depth || wm_stage_depth) {
        wm_L[wm_nL++] = (wm_layer_t){ LT_SOLO, -1, 0, 0, (int)fbc_w, (int)fbc_h, 0, 0 };
        /* v0.9.19.7: an app on the stage has its right-click menu */
        if (wm_strip && wm_menu_fn)
            wm_L[wm_nL++] = (wm_layer_t){ LT_MENU, -1, wm_menu_x, wm_menu_y, wm_menu_x + wm_menu_w, wm_menu_y + wm_menu_h, 0, 0 };
        return;
    }
    if (front_full()) {           /* a window with the whole screen, in front */
        /* v0.9.9: placed WM_FULL, it is a window the size of the screen --
           its own pixels, its own cell size; otherwise, as in 0.9.8, its
           console at the grid */
        if (wm_w[wm_front].mode == WM_FULL)
            wm_L[wm_nL++] = (wm_layer_t){ LT_WIN, wm_front, 0, 0, (int)fbc_w, (int)fbc_h, 0, 0 };
        else
            wm_L[wm_nL++] = (wm_layer_t){ LT_SOLO, wm_front, 0, 0, (int)fbc_w, (int)fbc_h, 0, 0 };
        return;
    }
    wm_L[wm_nL++] = (wm_layer_t){ LT_DESK, 0, 0, 0, (int)fbc_w, (int)fbc_h, 0, 0 };
    for (int k = 0; k < wm_nz; k++) {
        wm_win_t *w = &wm_w[wm_z[k]];
        if (!w->on || w->min || w->full) continue;
        wm_layer_t L; L.type = LT_WIN; L.slot = wm_z[k];
        win_frame(w, &L.x0, &L.y0, &L.x1, &L.y1);
        L.r = w->mode == WM_FLOAT && !wm_lite ? wm_radius() : 0;
        L.sh = w->mode == WM_FLOAT && !wm_lite ? 1 : 0;
        wm_L[wm_nL++] = L;
    }
    if (wm_bar_fn)
        wm_L[wm_nL++] = (wm_layer_t){ LT_BAR, -1, 0, (int)fbc_h - vga_wm_bar_h(), (int)fbc_w, (int)fbc_h, 0, 0 };
    if (wm_pop_fn)
        wm_L[wm_nL++] = (wm_layer_t){ LT_POP, -1, wm_pop_x, wm_pop_y, wm_pop_x + wm_pop_w,
                                      wm_pop_y + wm_pop_h, wm_lite ? 0 : wm_radius(), !wm_lite };
    if (wm_menu_fn)
        wm_L[wm_nL++] = (wm_layer_t){ LT_MENU, -1, wm_menu_x, wm_menu_y, wm_menu_x + wm_menu_w,
                                      wm_menu_y + wm_menu_h, wm_lite ? 0 : wm_radius() / 2, !wm_lite };
}

static inline int in_layer(const wm_layer_t *L, int x, int y)
{
    if (x < L->x0 || y < L->y0 || x >= L->x1 || y >= L->y1) return 0;
    if (L->r) {
        int r = L->r, cx, cy;
        if (x < L->x0 + r)       cx = L->x0 + r;
        else if (x >= L->x1 - r) cx = L->x1 - r - 1;
        else return 1;
        if (y < L->y0 + r)       cy = L->y0 + r;
        else if (y >= L->y1 - r) {
            /* v0.9.10: a window's content is square to its last pixel
               (blit_surf copies it so): at the bottom only the 1 px edge
               ring is cut by the curve, never the content inside it. The
               per-pixel path used to round the content's corner and the
               fast path did not, so a corner looked different depending
               on what lay above it (test_wm, "canvas moved"). */
            if (L->type == LT_WIN && y < L->y1 - 1 && x >= L->x0 + 1 && x < L->x1 - 1) return 1;
            cy = L->y1 - r - 1;
        }
        else return 1;
        int dx = x - cx, dy = y - cy;
        if (dx * dx + dy * dy > r * r) return 0;
    }
    return 1;
}
static int wm_owner(int x, int y)
{
    for (int i = wm_nL - 1; i > 0; i--) if (in_layer(&wm_L[i], x, y)) return i;
    return 0;
}

/* The shadow of layer j at (x,y): 0..110 of 255, fading out over the
   shadow's depth, a little more below than to the side. */
static int shadow_at(const wm_layer_t *L, int x, int y)
{
    int s = wm_shadow(), off = s / 3;
    int x0 = L->x0 + off / 2, y0 = L->y0 + off, x1 = L->x1 + off / 2, y1 = L->y1 + off;
    /* light from above and a little left: the shadow is below and to the
       right, and fades three times as fast on the other two sides */
    int dx = x < x0 ? 3 * (x0 - x) : (x >= x1 ? x - x1 + 1 : 0);
    int dy = y < y0 ? 3 * (y0 - y) : (y >= y1 ? y - y1 + 1 : 0);
    int d = dx > dy ? dx + dy / 2 : dy + dx / 2;
    if (d >= s) return 0;
    int t = s - d;                         /* 1 .. s */
    return 110 * t * t / (s * s);
}
static inline uint32_t wm_darken(uint32_t c, int a)
{
    uint32_t k = 255u - (uint32_t)a;
    return ((((c >> 16) & 0xFF) * k / 255u) << 16) | ((((c >> 8) & 0xFF) * k / 255u) << 8)
         | ((c & 0xFF) * k / 255u);
}
static uint32_t shade(int owner, int x, int y, uint32_t c)
{
    int a = 0;
    for (int j = owner + 1; j < wm_nL; j++)
        if (wm_L[j].sh) { int s = shadow_at(&wm_L[j], x, y); if (s > a) a = s; }
    return a ? wm_darken(c, a) : c;
}

/* Nothing above layer i -- no layer, no shadow -- touches this rect: its
   pixels can be written without asking each one who owns it. */
static int clear_above(int i, int x0, int y0, int x1, int y1)
{
    int s = wm_shade_ext();
    for (int j = i + 1; j < wm_nL; j++) {
        const wm_layer_t *L = &wm_L[j];
        int e = L->sh ? s : 0;
        if (x1 > L->x0 - e && x0 < L->x1 + e && y1 > L->y0 - e && y0 < L->y1 + e) return 0;
    }
    return 1;
}
/* ... and this rect is wholly under one layer above i: nothing of i shows */
static int covered_above(int i, int x0, int y0, int x1, int y1)
{
    for (int j = i + 1; j < wm_nL; j++) {
        const wm_layer_t *L = &wm_L[j];
        int r = L->r;
        if (x0 >= L->x0 + r && x1 <= L->x1 - r && y0 >= L->y0 && y1 <= L->y1) return 1;
        if (x0 >= L->x0 && x1 <= L->x1 && y0 >= L->y0 + r && y1 <= L->y1 - r) return 1;
    }
    return 0;
}

/* ── one pixel, for the layer being painted ─────────────────────────── */
static int wm_cl;                                /* the layer painting now */
static int wm_cx0, wm_cy0, wm_cx1, wm_cy1;      /* and where it may       */
static int wm_fast;                              /* see clear_above()      */
static int wm_ex, wm_ex0, wm_ey0, wm_ex1, wm_ey1; /* a hole the paint skips */

/* v0.9.19.2: NIGHT LIGHT. Every pixel the window manager puts on the
   screen passes one of four places: wm_px(), a cell row, a window's
   rows and the pointer's restore from the mirror. With night light on,
   each of them takes some green and more blue out on the way -- the
   mirror keeps the true colours, so turning it off is one repaint. Off,
   it costs one test per row. */
static int      wm_night;
static uint32_t wm_nl_g = 256, wm_nl_b = 256;
static inline uint32_t nl_px(uint32_t c)
{
    return (c & 0xFF0000u) | ((((c >> 8) & 255u) * wm_nl_g >> 8) << 8) | (((c & 255u) * wm_nl_b) >> 8);
}
static void fb_row(uint32_t *dst, const uint32_t *src, size_t n)
{
    if (!wm_night) { memcpy32(dst, src, n); return; }
    for (size_t i = 0; i < n; i++) dst[i] = nl_px(src[i]);
}
void vga_wm_repaint_all(void);
void vga_night_set(int on, int warm)
{
    if (warm < 10) warm = 10;
    if (warm > 100) warm = 100;
    wm_nl_g = (uint32_t)(256 - warm * 50 / 100);
    wm_nl_b = (uint32_t)(256 - warm * 150 / 100);
    wm_night = on ? 1 : 0;
    if (wm_is_on) vga_wm_repaint_all();
}

/* v0.9.10: a CANVAS -- every px_* primitive draws into a buffer of the
   caller's instead of onto the screen while one is set (px_canvas_begin):
   a pixel app's window, a picture being built. No layers, no owners. */
static uint32_t *wm_cv;
static int       wm_cvw, wm_cvh;
static inline void wm_px(int x, int y, uint32_t c)
{
    if (x < wm_cx0 || y < wm_cy0 || x >= wm_cx1 || y >= wm_cy1) return;
    if (wm_cv) { wm_cv[(uint32_t)y * (uint32_t)wm_cvw + (uint32_t)x] = c; return; }
    if (wm_ex && x >= wm_ex0 && x < wm_ex1 && y >= wm_ey0 && y < wm_ey1) return;
    if (wm_fast == 2) {                 /* nothing above: only its own round corners */
        if (wm_L[wm_cl].r && !in_layer(&wm_L[wm_cl], x, y)) return;
    } else if (!wm_fast) {
        if (wm_owner(x, y) != wm_cl) return;
        c = shade(wm_cl, x, y, c);
    }
    mir_px(x, y, c);
    if (!TO_MIR) fbc_addr[(uint32_t)y * fbc_pitch + (uint32_t)x] = wm_night ? nl_px(c) : c;
}
/* a row of finished pixels, from (x,y) */
static void wm_row(int x, int y, const uint32_t *src, size_t n)
{
    if (MIR_ON) memcpy32(wm_mir + (uint32_t)y * wm_mir_w + (uint32_t)x, src, n);
    if (!TO_MIR) fb_row(fbc_addr + (uint32_t)y * fbc_pitch + (uint32_t)x, src, n);
}

static void ptr_over_px(int x0, int y0, int x1, int y1)
{
    if (!fbc_ptr_on) return;
    int px1 = fbc_ptr_x + PTR_W * fbc_ptr_s, py1 = fbc_ptr_y + PTR_H * fbc_ptr_s;
    if (px1 <= x0 || fbc_ptr_x >= x1 || py1 <= y0 || fbc_ptr_y >= y1) return;
    uint32_t edge = 0x13161cu, fill = fbc_ptr_down ? 0xe2673fu : 0xe8e4dau;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int)fbc_w) x1 = (int)fbc_w;
    if (y1 > (int)fbc_h) y1 = (int)fbc_h;
    for (int y = (y0 > fbc_ptr_y ? y0 : fbc_ptr_y); y < (y1 < py1 ? y1 : py1); y++) {
        const char *row = ptr_shape[(y - fbc_ptr_y) / fbc_ptr_s];
        for (int x = (x0 > fbc_ptr_x ? x0 : fbc_ptr_x); x < (x1 < px1 ? x1 : px1); x++) {
            char c = row[(x - fbc_ptr_x) / fbc_ptr_s];
            if (c == '1')      fbc_addr[(uint32_t)y * fbc_pitch + (uint32_t)x] = edge;
            else if (c == '2') fbc_addr[(uint32_t)y * fbc_pitch + (uint32_t)x] = fill;
        }
    }
}

/* v0.9.20.2: THE GHOST. Where a dragged window will land, as a pane of
   glass over everything but the window being dragged. Like the pointer it
   is never in the RAM copy: it is mixed in on the way to the screen. */
static struct { int on, slot, x0, y0, x1, y1, r; } wm_gh;
static uint32_t wm_ghrow[4096];
/* how far a round corner of radius r reaches in, d rows from its end */
static int gh_inset(int r, int d)
{
    if (d >= r) return 0;
    int dy = r - d, x = 0;
    while ((x + 1) * (x + 1) + dy * dy <= r * r) x++;
    return r - x;
}
static void gh_mix(uint32_t *row, int y, int x0, int x1)      /* row[0] is x0 */
{
    int d = y - wm_gh.y0 < wm_gh.y1 - 1 - y ? y - wm_gh.y0 : wm_gh.y1 - 1 - y;
    int in = gh_inset(wm_gh.r, d), g0 = wm_gh.x0 + in, g1 = wm_gh.x1 - in, w0 = 0, w1 = 0;
    for (int j = 1; j < wm_nL; j++) {
        const wm_layer_t *L = &wm_L[j];
        if (L->type != LT_WIN || L->slot != wm_gh.slot || y < L->y0 || y >= L->y1) continue;
        int e = y - L->y0 < L->y1 - 1 - y ? y - L->y0 : L->y1 - 1 - y;
        e = gh_inset(L->r, e);
        w0 = L->x0 + e; w1 = L->x1 - e;
    }
    for (int x = g0 > x0 ? g0 : x0; x < (g1 < x1 ? g1 : x1); x++) {
        if (x >= w0 && x < w1) { x = w1 - 1; continue; }
        int rim = d < 2 || x < g0 + 2 || x >= g1 - 2;
        uint32_t c = row[x - x0], a = rim ? 150u : 62u, ia = 256u - a;
        /* towards white, two channels at a time */
        row[x - x0] = ((((c & 0xFF00FFu) * ia + 0xFF00FFu * a) >> 8) & 0xFF00FFu)
                    | ((((c & 0x00FF00u) * ia + 0x00FF00u * a) >> 8) & 0x00FF00u);
    }
}

#include "wm_anim.inc"

/* What was painted in this rectangle, onto the screen (v0.9.20.2). */
static void wm_show(int x0, int y0, int x1, int y1)
{
    if (an_hush && TO_MIR) return;                   /* an_go() shows it */
    if (!TO_MIR) { ptr_over_px(x0, y0, x1, y1); return; }
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int)fbc_w) x1 = (int)fbc_w;
    if (y1 > (int)fbc_h) y1 = (int)fbc_h;
    if (x0 >= x1) return;
    int s = fbc_ptr_s, a = fbc_ptr_x > x0 ? fbc_ptr_x : x0, b = fbc_ptr_x + PTR_W * s;
    if (b > x1) b = x1;
    int over = fbc_ptr_on && a < b && b - a <= (int)FBC_ROW_MAX;
    uint32_t edge = 0x13161cu, fill = fbc_ptr_down ? 0xe2673fu : 0xe8e4dau;
    int fits = x1 - x0 <= (int)(sizeof wm_ghrow / 4);
    int gh = wm_gh.on && fits && x0 < wm_gh.x1 && x1 > wm_gh.x0;
    int an = fits && an_over(x0, y0, x1, y1);
    for (int y = y0; y < y1; y++) {
        const uint32_t *src = wm_mir + (uint32_t)y * wm_mir_w;
        int g = gh && y >= wm_gh.y0 && y < wm_gh.y1;
        if (g || an) {
            memcpy32(wm_ghrow, src + x0, (size_t)(x1 - x0));
            if (an) an_compose(wm_ghrow, y, x0, x1);
            if (g) gh_mix(wm_ghrow, y, x0, x1);
            src = wm_ghrow - x0;
        }
        uint32_t *dst = fbc_addr + (uint32_t)y * fbc_pitch;
        if (!over || y < fbc_ptr_y || y >= fbc_ptr_y + PTR_H * s) {
            fb_row(dst + x0, src + x0, (size_t)(x1 - x0));
            continue;
        }
        /* the pointer's own colours are not dimmed by night light */
        static uint32_t mixrow[FBC_ROW_MAX];
        const char *row = ptr_shape[(y - fbc_ptr_y) / s];
        fb_row(mixrow, src + a, (size_t)(b - a));
        for (int x = a; x < b; x++) {
            char c = row[(x - fbc_ptr_x) / s];
            if (c == '1') mixrow[x - a] = edge;
            else if (c == '2') mixrow[x - a] = fill;
        }
        fb_row(dst + x0, src + x0, (size_t)(a - x0));
        memcpy32(dst + a, mixrow, (size_t)(b - a));
        fb_row(dst + b, src + b, (size_t)(x1 - b));
    }
}

/* ── a whole window at once ──────────────────────────────────────────
   A game's picture, 60 times a second: from its canvas to the RAM copy and
   to the screen in one go, 16 rows at a time, on every core there is
   (kernel/smp.c). Only for a rectangle with nothing on top of it. Rows
   p0..p1 are left for wm_show(): the pointer is on them. */
extern void smp_run(void (*fn)(void *arg, int i), void *arg, int n) __attribute__((weak));
typedef struct { const uint32_t *src; uint32_t stride; int x0, y0, x1, y1, p0, p1; } wm_many_t;
/* The screen is write-combining memory: it goes there 64 bytes at a time,
   and writing exactly those is what it likes best. */
static void fb_stream(uint32_t *dst, const uint32_t *src, size_t n)
{
#ifdef __SSE2__
    while (n && ((uintptr_t)dst & 63)) { *dst++ = *src++; n--; }
    for (; n >= 16; n -= 16, dst += 16, src += 16)
        __asm__ volatile("movdqu (%1), %%xmm0\n movdqu 16(%1), %%xmm1\n movdqu 32(%1), %%xmm2\n movdqu 48(%1), %%xmm3\n"
                         "movntdq %%xmm0, (%0)\n movntdq %%xmm1, 16(%0)\n movntdq %%xmm2, 32(%0)\n movntdq %%xmm3, 48(%0)"
                         :: "r"(dst), "r"(src) : "memory", "xmm0", "xmm1", "xmm2", "xmm3");
    while (n--) *dst++ = *src++;
    __asm__ volatile("sfence" ::: "memory");
#else
    memcpy32(dst, src, n);
#endif
}
static void wm_many_rows(void *arg, int b)
{
    const wm_many_t *m = (const wm_many_t *)arg;
    int y = m->y0 + b * 16, e = y + 16 < m->y1 ? y + 16 : m->y1;
    size_t n = (size_t)(m->x1 - m->x0);
    for (; y < e; y++) {
        const uint32_t *src = m->src + (uint32_t)(y - m->y0) * m->stride;
        if (MIR_ON) memcpy32(wm_mir + (uint32_t)y * wm_mir_w + (uint32_t)m->x0, src, n);
        if (y >= m->p0 && y < m->p1) continue;
        uint32_t *dst = fbc_addr + (uint32_t)y * fbc_pitch + (uint32_t)m->x0;
        if (wm_night) fb_row(dst, src, n); else fb_stream(dst, src, n);
    }
}
/* 0: not this one, the ordinary way does it */
static int wm_many(int i, const uint32_t *surf, int sx, int sy, int stride, int x0, int y0, int x1, int y1)
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int)fbc_w) x1 = (int)fbc_w;
    if (y1 > (int)fbc_h) y1 = (int)fbc_h;
    if (!smp_run || wm_gh.on || an_hush || an_over(x0, y0, x1, y1) || x1 - x0 < 64 || y1 - y0 < 64 || !clear_above(i, x0, y0, x1, y1)) return 0;
    wm_many_t m = { surf + (uint32_t)(y0 - sy) * (uint32_t)stride + (uint32_t)(x0 - sx), (uint32_t)stride, x0, y0, x1, y1, 0, 0 };
    if (TO_MIR && fbc_ptr_on && fbc_ptr_x < x1 && fbc_ptr_x + PTR_W * fbc_ptr_s > x0) {
        m.p0 = fbc_ptr_y > y0 ? fbc_ptr_y : y0;
        m.p1 = fbc_ptr_y + PTR_H * fbc_ptr_s < y1 ? fbc_ptr_y + PTR_H * fbc_ptr_s : y1;
    }
    smp_run(wm_many_rows, &m, (y1 - y0 + 15) / 16);
    if (!TO_MIR) wm_show(x0, y0, x1, y1);                      /* the pointer, over it */
    else if (m.p0 < m.p1) wm_show(x0, m.p0, x1, m.p1);
    return 1;
}

static void clip_set(int x0, int y0, int x1, int y1)
{
    wm_cx0 = x0 < 0 ? 0 : x0; wm_cy0 = y0 < 0 ? 0 : y0;
    wm_cx1 = x1 > (int)fbc_w ? (int)fbc_w : x1; wm_cy1 = y1 > (int)fbc_h ? (int)fbc_h : y1;
}

static void di_over(int x0, int y0, int x1, int y1);
static int  wm_ndi;
/* One cell of layer i, its top-left at screen (sx,sy), within the clip. */
static void wm_cell(int i, uint16_t entry, int sx, int sy)
{
    int x0 = sx, y0 = sy, x1 = sx + (int)fbc_cwp, y1 = sy + (int)fbc_chp;
    if (x0 < wm_cx0) x0 = wm_cx0;
    if (y0 < wm_cy0) y0 = wm_cy0;
    if (x1 > wm_cx1) x1 = wm_cx1;
    if (y1 > wm_cy1) y1 = wm_cy1;
    if (x0 >= x1 || y0 >= y1) return;
    if (covered_above(i, x0, y0, x1, y1)) return;
    wm_cl = i;
    wm_fast = clear_above(i, x0, y0, x1, y1);
    int wall = wm_wall && !wm_lite && wm_L[i].type == LT_DESK && fbc_grad_on && !((entry >> 12) & 0x0F);
    for (int y = y0; y < y1; y++) {
        glyph_row(entry, (uint32_t)(y - sy), (uint32_t)y, g_rowbuf);
        if (wall && y < wm_wall_h) {
            /* v0.9.10: the cell's background pixels are the picture's */
            uint32_t b = fbc_bg0((uint32_t)y), *wl = wm_wall + (uint32_t)y * (uint32_t)wm_wall_w;
            for (int x = x0; x < x1 && x < wm_wall_w; x++)
                if (g_rowbuf[x - sx] == b) g_rowbuf[x - sx] = wl[x];
        }
        if (wm_fast) {
            wm_row(x0, y, g_rowbuf + (x0 - sx), (size_t)(x1 - x0));
        } else {
            for (int x = x0; x < x1; x++) wm_px(x, y, g_rowbuf[x - sx]);
        }
    }
    wm_fast = 0;
    if (wm_L[i].type == LT_DESK && wm_ndi) di_over(x0, y0, x1, y1);   /* the icons on it */
}

/* ── v0.9.9: a window's cells, at the window's own size ─────────────────
   An app that reflows (the Terminal) gets more cells when its window
   grows; an app laid out for 80x25 keeps its 80x25 and its cells grow
   with the window instead -- it zooms. A cell the size of the console's
   own is drawn by glyph_row(), byte for byte as before; any other size
   from a coverage table built for this window from the smooth font's
   32x64 master (or the 8x16 bitmap, nearest, with `font classic`).

   Background 0 -- the theme's gradient -- runs from the top of the
   window's content to the bottom, not the screen's: a window looks the
   same wherever it is moved. */
/* v0.9.10: what the window manager did, for `perf`: pixels copied from
   surfaces, scrolls done by moving pixels, glyphs drawn, and the time
   spent drawing (processor cycles; shell/perf.c turns them into ms) */
static uint32_t wm_stat_px, wm_stat_scroll, wm_stat_glyph, wm_stat_calls;
static uint64_t wm_stat_cyc, wm_stat_max;
static int      wm_stat_depth;
static uint64_t wm_stat_t0;
static inline uint64_t wm_rdtsc(void){ uint32_t lo, hi; __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi)); return ((uint64_t)hi << 32) | lo; }
static inline void stat_in(void){ if (!wm_stat_depth++) wm_stat_t0 = wm_rdtsc(); }
static inline void stat_out(void)
{
    if (--wm_stat_depth) return;
    uint64_t d = wm_rdtsc() - wm_stat_t0;
    wm_stat_cyc += d; wm_stat_calls++;
    if (d > wm_stat_max) wm_stat_max = d;
}
void vga_wm_stats(uint32_t *calls, uint64_t *cyc, uint64_t *worst, uint32_t *glyphs,
                  uint32_t *px, uint32_t *scrolls, int reset)
{
    if (calls) *calls = wm_stat_calls;
    if (cyc) *cyc = wm_stat_cyc;
    if (worst) *worst = wm_stat_max;
    if (glyphs) *glyphs = wm_stat_glyph;
    if (px) *px = wm_stat_px;
    if (scrolls) *scrolls = wm_stat_scroll;
    if (reset) { wm_stat_calls = wm_stat_glyph = wm_stat_px = wm_stat_scroll = 0; wm_stat_cyc = wm_stat_max = 0; }
}
static int      wm_caret_idx = -1;
static uint16_t *wm_caret_cells;
static inline int win_native(const wm_win_t *w)
{
    return w->cw == (int)fbc_cwp && w->ch == (int)fbc_chp;
}
/* v0.9.10: one colour for background 0 inside a window -- the theme
   gradient's dark end -- not the gradient down its height. A window's
   content is the same at any row, so a scroll can MOVE its pixels
   (vga_wm_scroll_cur) instead of drawing every cell again, and what was
   moved is exactly what would be drawn. The desktop keeps its gradient. */
static inline uint32_t win_grad_y(const wm_win_t *w, int ly)
{
    (void)w; (void)ly;
    return fbc_h ? fbc_h - 1u : 0u;
}
static inline uint16_t caret_swap(uint16_t e)
{
    return (uint16_t)((e & 0x00FF) | ((uint16_t)(((e >> 12) & 0x0F) | (((e >> 8) & 0x0F) << 4)) << 8));
}
static inline uint16_t shown_entry(const uint16_t *cells, int idx, uint16_t e)
{
    return (cells == wm_caret_cells && idx == wm_caret_idx) ? caret_swap(e) : e;
}

static void win_glyphs(wm_win_t *w)
{
    if (win_native(w)) return;
    int aa = fbc_smooth && w->cw >= 5 && w->ch >= 10;
    if (w->gl && w->gl_w == w->cw && w->gl_h == w->ch && w->gl_aa == aa) return;
    uint32_t cw = (uint32_t)w->cw, chh = (uint32_t)w->ch;
    uint32_t pg = (256u * cw * chh + 4095u) / 4096u;
    if (w->gl && w->gl_pg < pg) { pmm_free_big(w->gl, w->gl_pg); w->gl = 0; w->gl_pg = 0; }
    if (!w->gl) { w->gl = (uint8_t *)pmm_alloc_big(pg); w->gl_pg = w->gl ? pg : 0; }
    w->gl_w = w->gl_h = 0;
    if (!w->gl) return;                          /* nearest from the bitmap, no table */
    for (uint32_t g = 0; g < 256u; g++) {
        uint8_t *out = &w->gl[g * cw * chh];
        for (uint32_t y = 0; y < chh; y++) {
            if (!aa) {
                uint8_t bits = font8x16[g * FBC_CH + y * FBC_CH / chh];
                for (uint32_t x = 0; x < cw; x++)
                    *out++ = ((bits >> (FBC_CW - 1 - x * FBC_CW / cw)) & 1) ? 255u : 0u;
                continue;
            }
            uint32_t y0 = y * FONT_AA_H_PX / chh, y1 = (y + 1u) * FONT_AA_H_PX / chh;
            if (y1 <= y0) y1 = y0 + 1u;
            for (uint32_t x = 0; x < cw; x++) {
                uint32_t x0 = x * FONT_AA_W / cw, x1 = (x + 1u) * FONT_AA_W / cw, sum = 0, n = 0;
                if (x1 <= x0) x1 = x0 + 1u;
                for (uint32_t sy = y0; sy < y1; sy++)
                    for (uint32_t sx = x0; sx < x1; sx++) { sum += aa_src(g, sx, sy); n++; }
                *out++ = (uint8_t)((sum * 17u + n / 2u) / n);
            }
        }
    }
    w->gl_w = w->cw; w->gl_h = w->ch; w->gl_aa = aa;
}

/* One pixel row (py) of one cell at the window's size, into out[0..cw-1];
   ly is the row's y inside the content, for the gradient. */
static void win_row(const wm_win_t *w, uint16_t entry, int py, int ly, uint32_t *out)
{
    if (win_native(w)) { glyph_row(entry, (uint32_t)py, win_grad_y(w, ly), out); return; }
    uint8_t ch = (uint8_t)(entry & 0xFF), attr = (uint8_t)(entry >> 8);
    uint32_t fg = fbc_rgb[attr & 0x0F];
    uint32_t bg = (fbc_grad_on && ((attr >> 4) & 0x0F) == 0) ? fbc_bg0(win_grad_y(w, ly))
                                                            : fbc_rgb[(attr >> 4) & 0x0F];
    if (w->gl && w->gl_w == w->cw && w->gl_h == w->ch) {
        const uint8_t *a = &w->gl[((uint32_t)ch * (uint32_t)w->ch + (uint32_t)py) * (uint32_t)w->cw];
        for (int px = 0; px < w->cw; px++) {
            uint32_t v = a[px];
            out[px] = !v ? bg : (v == 255u ? fg : aa_mix(fg, bg, v));
        }
        return;
    }
    uint8_t bits = font8x16[(uint32_t)ch * FBC_CH + (uint32_t)py * FBC_CH / (uint32_t)w->ch];
    for (int px = 0; px < w->cw; px++)
        out[px] = ((bits >> (FBC_CW - 1 - px * FBC_CW / w->cw)) & 1) ? fg : bg;
}

/* The content around the cells (what is left over when the window is not
   a whole number of cells): the window's background. */
static inline uint32_t win_pad_px(const wm_win_t *w, int ly)
{
    return fbc_grad_on ? fbc_bg0(win_grad_y(w, ly)) : fbc_rgb[0];
}

/* ── the surface ── */
static void surf_cell(wm_win_t *w, int c, int r, uint16_t e)
{
    if (!w->surf) return;
    wm_stat_glyph++;
    int x0 = w->padx + c * w->cw, y0 = w->pady + r * w->ch;
    if (x0 < 0 || y0 < 0 || x0 + w->cw > w->pw || y0 + w->ch > w->ph) return;
    for (int py = 0; py < w->ch; py++)
        win_row(w, e, py, y0 + py, w->surf + (uint32_t)(y0 + py) * (uint32_t)w->pw + (uint32_t)x0);
}
/* Everything again: the padding, every cell; the record says so. */
static void surf_all(wm_win_t *w, uint16_t *painted)
{
    if (!w->surf) return;
    if (w->own) {                 /* the app draws it: the background until it does */
        uint32_t m = win_pad_px(w, 0);
        for (uint32_t k = 0; k < (uint32_t)w->pw * (uint32_t)w->ph; k++) w->surf[k] = m;
        return;
    }
    int gx1 = w->padx + w->vw * w->cw, gy1 = w->pady + w->vh * w->ch;
    for (int y = 0; y < w->ph; y++) {
        uint32_t m = win_pad_px(w, y), *row = w->surf + (uint32_t)y * (uint32_t)w->pw;
        int band = y < w->pady || y >= gy1;
        for (int x = 0; x < w->pw; x++)
            if (band || x < w->padx || x >= gx1) row[x] = m;
    }
    for (int r = 0; r < w->vh; r++)
        for (int c = 0; c < w->vw; c++) {
            int idx = (w->vy + r) * g_cols + w->vx + c;
            if (idx < 0 || idx >= g_rows * g_cols) continue;
            uint16_t e = w->cells[idx];
            surf_cell(w, c, r, shown_entry(w->cells, idx, e));
            painted[idx] = e;
        }
}
/* Only the cells that changed since they were last drawn into it. */
static void surf_sync(wm_win_t *w, uint16_t *painted)
{
    if (!w->surf || w->own) return;
    for (int r = 0; r < w->vh; r++)
        for (int c = 0; c < w->vw; c++) {
            int idx = (w->vy + r) * g_cols + w->vx + c;
            if (idx < 0 || idx >= g_rows * g_cols) continue;
            uint16_t e = w->cells[idx];
            if (painted[idx] == e) continue;
            surf_cell(w, c, r, shown_entry(w->cells, idx, e));
            painted[idx] = (w->cells == wm_caret_cells && idx == wm_caret_idx) ? 0xFFFF : e;
        }
}
/* A ring 3 app draws straight into its window's pixels (kernel/userland.c):
   take them away from it BEFORE the memory becomes something else. Every
   surface and the stage are freed here, and nowhere else. */
extern void user_unshare(const void *px, uint32_t pages) __attribute__((weak));
static void px_free(uint32_t *px, uint32_t pages)
{
    if (user_unshare) user_unshare(px, pages);
    pmm_free_big(px, pages);
}
static void surf_drop(wm_win_t *w)
{
    if (w->surf) px_free(w->surf, w->surf_pg);
    if (w->gl)   pmm_free_big(w->gl, w->gl_pg);
    w->surf = 0; w->surf_pg = 0; w->gl = 0; w->gl_pg = 0; w->gl_w = w->gl_h = 0;
}
/* v0.9.20.2: an app that draws its own pixels lays itself out again only
   after the resize, and until then its window was black: every snap and
   every pull at an edge blinked. What it had drawn stays, cut off or
   filled out with its last colour, until the app draws (vga_wm_canvas). */
static void surf_make(wm_win_t *w);
static void surf_keep(wm_win_t *w, int opw, int oph)
{
    uint32_t *o = w->surf, opg = w->surf_pg;
    if (!o || opw < 1 || oph < 1) { surf_make(w); surf_all(w, 0); return; }
    w->surf = 0; w->surf_pg = 0;
    surf_make(w);
    if (w->surf) {
        int cw = opw < w->pw ? opw : w->pw, ch = oph < w->ph ? oph : w->ph;
        for (int y = 0; y < w->ph; y++) {
            const uint32_t *src = o + (uint32_t)(y < ch ? y : oph - 1) * (uint32_t)opw;
            uint32_t *dst = w->surf + (uint32_t)y * (uint32_t)w->pw, m = src[opw - 1];
            if (y < ch) memcpy32(dst, src, (size_t)cw);
            else for (int x = 0; x < cw; x++) dst[x] = m;
            for (int x = cw; x < w->pw; x++) dst[x] = m;
        }
        w->stale = 1;
    }
    px_free(o, opg);
}
static void surf_make(wm_win_t *w)
{
    uint32_t pg = ((uint32_t)w->pw * (uint32_t)w->ph * 4u + 4095u) / 4096u;
    if (w->surf && w->surf_pg >= pg) return;
    if (w->surf) { px_free(w->surf, w->surf_pg); w->surf = 0; w->surf_pg = 0; }
    if (!pg) return;
    w->surf = (uint32_t *)pmm_alloc_big(pg);
    w->surf_pg = w->surf ? pg : 0;
}

/* The window's content within the clip, onto the screen: from the
   surface, in tiles, each the fast way when nothing lies over it. */
static void blit_surf(int i, const wm_win_t *w)
{
    int x0 = wm_cx0 > w->x ? wm_cx0 : w->x, y0 = wm_cy0 > w->y ? wm_cy0 : w->y;
    int x1 = wm_cx1 < w->x + w->pw ? wm_cx1 : w->x + w->pw;
    int y1 = wm_cy1 < w->y + w->ph ? wm_cy1 : w->y + w->ph;
    if (x0 >= x1 || y0 >= y1) return;
    for (int ty = y0; ty < y1; ty += 64)
        for (int tx = x0; tx < x1; tx += 64) {
            int a = tx, b = ty, c = tx + 64 < x1 ? tx + 64 : x1, d = ty + 64 < y1 ? ty + 64 : y1;
            if (covered_above(i, a, b, c, d)) continue;
            /* the content is square to its last pixel, as wm_cell() draws it:
               the frame's round corners are outside it */
            int fast = clear_above(i, a, b, c, d);
            wm_cl = i;
            if (fast) {
                for (int y = b; y < d; y++) {
                    const uint32_t *src = w->surf + (uint32_t)(y - w->y) * (uint32_t)w->pw + (uint32_t)(a - w->x);
                    wm_row(a, y, src, (size_t)(c - a));
                }
                wm_stat_px += (uint32_t)((c - a) * (d - b));
                continue;
            }
            wm_fast = 0;
            int sx0 = wm_cx0, sy0 = wm_cy0, sx1 = wm_cx1, sy1 = wm_cy1;
            clip_set(a, b, c, d);
            for (int y = b; y < d; y++) {
                const uint32_t *src = w->surf + (uint32_t)(y - w->y) * (uint32_t)w->pw + (uint32_t)(a - w->x);
                for (int x = a; x < c; x++) wm_px(x, y, src[x - a]);
            }
            wm_cx0 = sx0; wm_cy0 = sy0; wm_cx1 = sx1; wm_cy1 = sy1;
            wm_fast = 0;
        }
}

/* No surface: one cell of a window straight onto the screen, at the
   window's size (wm_cell() is the console's own size) */
static void win_cell_px(int i, const wm_win_t *w, uint16_t entry, int sx, int sy)
{
    if (win_native(w)) { wm_cell(i, entry, sx, sy); return; }
    int x0 = sx, y0 = sy, x1 = sx + w->cw, y1 = sy + w->ch;
    if (x0 < wm_cx0) x0 = wm_cx0;
    if (y0 < wm_cy0) y0 = wm_cy0;
    if (x1 > wm_cx1) x1 = wm_cx1;
    if (y1 > wm_cy1) y1 = wm_cy1;
    if (x0 >= x1 || y0 >= y1 || covered_above(i, x0, y0, x1, y1)) return;
    wm_cl = i;
    wm_fast = clear_above(i, x0, y0, x1, y1);
    for (int y = y0; y < y1; y++) {
        win_row(w, entry, y - sy, y - w->y, g_rowbuf);
        for (int x = x0; x < x1; x++) wm_px(x, y, g_rowbuf[x - sx]);
    }
    wm_fast = 0;
}

/* ── text and icons, for anything painting in pixels ────────────────── */
static const fui_face_t *wm_face(int px, int bold)
{
    const fui_face_t *best = &fui_faces[0];
    for (int i = 0; i < FUI_NFACES; i++) {
        const fui_face_t *f = &fui_faces[i];
        if (f->bold != (bold ? 1 : 0)) continue;
        if (f->px <= px && (best->bold != f->bold || f->px >= best->px)) best = f;
    }
    return best;
}
static inline uint32_t mix(uint32_t fg, uint32_t bg, uint32_t a)
{
    uint32_t ia = 255u - a;
    return ((((fg >> 16) & 0xFF) * a + ((bg >> 16) & 0xFF) * ia) / 255u) << 16
         | ((((fg >> 8) & 0xFF) * a + ((bg >> 8) & 0xFF) * ia) / 255u) << 8
         | (((fg & 0xFF) * a + (bg & 0xFF) * ia) / 255u);
}
/* WM_BG_GRAD: the desktop's own background at that pixel -- the theme's
   gradient, or (v0.9.10) the wallpaper picture */
static inline uint32_t bg_at(uint32_t bg, int x, int y)
{
    if (bg == WM_BG_HERE)                    /* v0.9.19.5: what the canvas already shows */
        return wm_cv && x >= 0 && y >= 0 && x < wm_cvw && y < wm_cvh ? wm_cv[y * wm_cvw + x] : 0;
    if (bg != WM_BG_GRAD) return bg;
    if (wm_wall && !wm_lite && x >= 0 && y >= 0 && x < wm_wall_w && y < wm_wall_h)
        return wm_wall[(uint32_t)y * (uint32_t)wm_wall_w + (uint32_t)x];
    return fbc_bg0((uint32_t)(y < 0 ? 0 : y));
}

int px_text_w(const char *s, int px, int bold)
{
    const fui_face_t *f = wm_face(px, bold);
    int w = 0;
    for (; *s; s++) {
        int c = (uint8_t)*s;
        if (c < FUI_FIRST || c >= FUI_FIRST + FUI_NCH) c = '?';
        w += f->g[c - FUI_FIRST].adv;
    }
    return w;
}
int px_text_h(int px, int bold){ return wm_face(px, bold)->height; }

/* Text with its top at y, clipped at maxw (with an ellipsis), over a
   known background -- so it is blended without reading the screen. */
int px_text(int x, int y, const char *s, int px, int bold, uint32_t fg, uint32_t bg, int maxw)
{
    const fui_face_t *f = wm_face(px, bold);
    int x0 = x, dots = 0;
    if (maxw > 0 && px_text_w(s, px, bold) > maxw) dots = 1;
    int lim = dots ? x0 + maxw - px_text_w("...", px, bold) : 0x7FFFFFFF;
    for (; *s; s++) {
        int c = (uint8_t)*s;
        if (c < FUI_FIRST || c >= FUI_FIRST + FUI_NCH) c = '?';
        const fui_glyph_t *g = &f->g[c - FUI_FIRST];
        if (x + g->adv > lim) break;
        const uint8_t *a = &f->data[g->off];
        for (int gy = 0; gy < g->h; gy++)
            for (int gx = 0; gx < g->w; gx++) {
                uint32_t v = a[gy * g->w + gx];
                if (!v) continue;
                int X = x + g->bx + gx, Y = y + g->by + gy;
                uint32_t b = bg_at(bg, X, Y);
                wm_px(X, Y, v == 255u ? fg : mix(fg, b, v));
            }
        x += g->adv;
    }
    if (dots) x += px_text(x, y, "...", px, bold, fg, bg, 0);
    return x - x0;
}

/* v0.9.19.4: fixed-width text in pixels, from the console's own master
   (font_aa, 32x64 a glyph), so columns line up and the line-drawing
   characters join. A report used the UI font on a grid until now, and an
   "m" wider than its cell came out as dots. Each size is made once. */
#define MONO_SIZES 4
static struct { int w, h; uint8_t *a; uint32_t pg; } mono_c[MONO_SIZES];
static int mono_next;
int px_mono_w(int px){ int w = (px * 6 + 5) / 10; return w < 5 ? 5 : w > 32 ? 32 : w; }
int px_mono_h(int px){ int h = px_mono_w(px) * 2; return h; }
static const uint8_t *mono_glyphs(int w, int h)
{
    for (int i = 0; i < MONO_SIZES; i++) if (mono_c[i].a && mono_c[i].w == w && mono_c[i].h == h) return mono_c[i].a;
    int s = mono_next; mono_next = (mono_next + 1) % MONO_SIZES;
    if (mono_c[s].a) { pmm_free_big(mono_c[s].a, mono_c[s].pg); mono_c[s].a = 0; }
    uint32_t pg = ((uint32_t)(256 * w * h) + 4095u) / 4096u;
    uint8_t *a = (uint8_t *)pmm_alloc_big(pg);
    if (!a) return 0;
    for (int g = 0; g < 256; g++) {
        const unsigned char *src = font_aa + g * (32 * 64 / 2);
        for (int y = 0; y < h; y++) {
            int y0 = y * 64 / h, y1 = (y + 1) * 64 / h; if (y1 <= y0) y1 = y0 + 1;
            for (int x = 0; x < w; x++) {
                int x0 = x * 32 / w, x1 = (x + 1) * 32 / w, sum = 0, n = 0; if (x1 <= x0) x1 = x0 + 1;
                for (int sy = y0; sy < y1; sy++) for (int sx = x0; sx < x1; sx++) {
                    int i = sy * 32 + sx; uint8_t b = src[i / 2];
                    sum += (i & 1) ? (b & 15) : (b >> 4); n++;
                }
                int v = sum * 17 / n; v = v * 5 / 4; if (v > 255) v = 255;
                a[(g * h + y) * w + x] = (uint8_t)v;
            }
        }
    }
    mono_c[s].w = w; mono_c[s].h = h; mono_c[s].a = a; mono_c[s].pg = pg;
    return a;
}
/* n characters of s (n < 0: all) with the top left at x,y. Returns the width. */
int px_mono(int x, int y, const char *s, int n, int px, uint32_t fg, uint32_t bg)
{
    int w = px_mono_w(px), h = px_mono_h(px), x0 = x;
    const uint8_t *a = mono_glyphs(w, h);
    if (!a) return n < 0 ? px_text(x, y, s, px, 0, fg, bg, 0) : 0;
    for (int k = 0; n < 0 ? s[k] != 0 : k < n; k++, x += w) {
        const uint8_t *g = a + (uint32_t)((uint8_t)s[k]) * (uint32_t)(w * h);
        for (int gy = 0; gy < h; gy++) for (int gx = 0; gx < w; gx++) {
            uint32_t v = g[gy * w + gx];
            if (v) wm_px(x + gx, y + gy, v == 255u ? fg : mix(fg, bg_at(bg, x + gx, y + gy), v));
        }
    }
    return x - x0;
}

static int icon_same(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return !*a && !*b;
}
/* v0.9.15.1: an icon number below ICON_COUNT is the family's (a symbol on
   a tile); from ICON_COUNT up it is one of Kyan's full-colour pictures
   that has no family icon (an app new in his set, such as chat). */
/* v0.9.19.1: icons loaded at run time (an App Library app's icon.png)
   number from ICON_COUNT + CICON_COUNT up; see rticon below. */
#define RTICON_MAX 40
#define RTICON_BASE (ICON_COUNT + CICON_COUNT)
static int rticon_find(const char *name);
int wm_icon_find(const char *name)
{
    if (!name) return -1;
    for (int i = 0; i < ICON_COUNT; i++) if (icon_same(icon_name[i], name)) return i;
    for (int i = 0; i < CICON_COUNT; i++) if (icon_same(cicon_name[i], name)) return ICON_COUNT + i;
    int r = rticon_find(name);
    return r < 0 ? -1 : RTICON_BASE + r;
}
/* the full-colour picture drawn instead of family icon `icon`, or -1 */
static int icon_colour_of(int icon)
{
    static signed char memo[ICON_COUNT];
    static int done;
    if (icon >= ICON_COUNT) return icon - ICON_COUNT < CICON_COUNT ? icon - ICON_COUNT : -1;
    if (!done) {
        for (int i = 0; i < ICON_COUNT; i++) {
            memo[i] = -1;
            for (int c = 0; c < CICON_COUNT; c++) if (icon_same(cicon_name[c], icon_name[i])) memo[i] = (signed char)c;
        }
        done = 1;
    }
    return memo[icon];
}
static int icon_size_index(int size)
{
    int k = 0;
    for (int i = 0; i < ICON_SIZES; i++) if (icon_size_px[i] <= size) k = i;
    return k;
}
/* v0.9.19: every app and system name has a full-colour picture now, kept
   at 128x128 and scaled down on first use -- so an icon can be any of
   these sizes (Alt+Tab, the 125-200% display scale), not only the
   family's 16/24/32/48. A family icon (no picture) still snaps to those. */
static const uint8_t cicon_size_px[] = {16, 20, 24, 28, 32, 36, 40, 48, 56, 64, 72, 80, 96, 112, 128};
#define CICON_NSIZES ((int)sizeof cicon_size_px)
int px_icon_size(int want)
{
    int s = cicon_size_px[0];
    for (int i = 0; i < CICON_NSIZES; i++) if (cicon_size_px[i] <= want) s = cicon_size_px[i];
    return s;
}

extern void *kmalloc(uint32_t size) __attribute__((weak));
extern int   png_inflate_zlib(const uint8_t *in, uint32_t inlen, uint8_t *out, uint32_t cap) __attribute__((weak));
#define CIC_CACHE 320
static struct { int16_t icon, size; uint32_t *px; } g_cic[CIC_CACHE];
static int g_ncic;
/* the picture ci at s x s (straight alpha), from the cache or made now */
static const uint32_t *cicon_at(int ci, int s)
{
    for (int i = 0; i < g_ncic; i++) if (g_cic[i].icon == ci && g_cic[i].size == s) return g_cic[i].px;
    if (!kmalloc || !png_inflate_zlib || g_ncic >= CIC_CACHE) return 0;
    static uint8_t raw[CICON_SRC * CICON_SRC * 4];
    const int N = CICON_SRC, st = N * 4;
    if (png_inflate_zlib(&cicon_z[cicon_off[ci]], cicon_off[ci + 1] - cicon_off[ci], raw, sizeof raw) != (int)sizeof raw)
        return 0;
    for (int y = 0; y < N; y++)                        /* undo Sub, then Up */
        for (int x = 4; x < st; x++) raw[y * st + x] = (uint8_t)(raw[y * st + x] + raw[y * st + x - 4]);
    for (int y = 1; y < N; y++)
        for (int x = 0; x < st; x++) raw[y * st + x] = (uint8_t)(raw[y * st + x] + raw[(y - 1) * st + x]);
    uint32_t *out = (uint32_t *)kmalloc((uint32_t)(s * s * 4));
    if (!out) return 0;
    const uint32_t *src = (const uint32_t *)raw;
    /* area average with the colour weighted by alpha, so the edge of the
       squircle does not go dark */
    for (int oy = 0; oy < s; oy++) {
        int y0 = oy * N / s, y1 = (oy + 1) * N / s; if (y1 <= y0) y1 = y0 + 1;
        for (int ox = 0; ox < s; ox++) {
            int x0 = ox * N / s, x1 = (ox + 1) * N / s; if (x1 <= x0) x1 = x0 + 1;
            uint32_t sa = 0, sr = 0, sg = 0, sb = 0, n = 0;
            for (int y = y0; y < y1; y++)
                for (int x = x0; x < x1; x++) {
                    uint32_t v = src[y * N + x], a = v >> 24;
                    sa += a; sr += ((v >> 16) & 0xFF) * a; sg += ((v >> 8) & 0xFF) * a; sb += (v & 0xFF) * a; n++;
                }
            uint32_t a = sa / n;
            out[oy * s + ox] = sa ? (a << 24) | ((sr / sa) << 16) | ((sg / sa) << 8) | (sb / sa) : 0;
        }
    }
    g_cic[g_ncic].icon = (int16_t)ci; g_cic[g_ncic].size = (int16_t)s; g_cic[g_ncic].px = out; g_ncic++;
    return out;
}

/* v0.9.19.1: run-time icons. Each keeps one 128x128 master (box-filtered
   from the PNG once, when registered) and makes the sizes px_icon asks for
   on first use, like the built-in pictures. */
extern void kfree(void *p) __attribute__((weak));
static struct { char name[24]; uint32_t *master; uint32_t *px[CICON_NSIZES]; } rticon[RTICON_MAX];
static int rticon_find(const char *name)
{
    for (int i = 0; i < RTICON_MAX; i++) if (rticon[i].name[0] && icon_same(rticon[i].name, name)) return i;
    return -1;
}
/* box filter, colour weighted by alpha: w*h -> s*s */
static uint32_t *rticon_scale(const uint32_t *src, int w, int h, int s)
{
    uint32_t *o = (uint32_t *)kmalloc((uint32_t)(s * s * 4));
    if (!o) return 0;
    for (int y = 0; y < s; y++) {
        int y0 = y * h / s, y1 = (y + 1) * h / s; if (y1 <= y0) y1 = y0 + 1;
        for (int x = 0; x < s; x++) {
            int x0 = x * w / s, x1 = (x + 1) * w / s; if (x1 <= x0) x1 = x0 + 1;
            uint32_t ar = 0, ag = 0, ab = 0, aa = 0, n = 0;
            for (int yy = y0; yy < y1; yy++)
                for (int xx = x0; xx < x1; xx++) {
                    uint32_t v = src[yy * w + xx], a = v >> 24;
                    ar += ((v >> 16) & 255) * a; ag += ((v >> 8) & 255) * a; ab += (v & 255) * a; aa += a; n++;
                }
            uint32_t A = aa / n;
            o[y * s + x] = aa ? (A << 24) | ((ar / aa) << 16) | ((ag / aa) << 8) | (ab / aa) : 0;
        }
    }
    return o;
}
static const uint32_t *rticon_at(int r, int s)
{
    if (r < 0 || r >= RTICON_MAX || !rticon[r].name[0] || !rticon[r].master) return 0;
    int j = 0;
    while (j < CICON_NSIZES && cicon_size_px[j] != s) j++;
    if (j == CICON_NSIZES) return 0;
    if (!rticon[r].px[j]) rticon[r].px[j] = s == 128 ? rticon[r].master : rticon_scale(rticon[r].master, 128, 128, s);
    return rticon[r].px[j];
}
void wm_icon_unregister(const char *name)
{
    int i = rticon_find(name);
    if (i < 0) return;
    for (int j = 0; j < CICON_NSIZES; j++) {
        if (rticon[i].px[j] && rticon[i].px[j] != rticon[i].master && kfree) kfree(rticon[i].px[j]);
        rticon[i].px[j] = 0;
    }
    if (rticon[i].master && kfree) kfree(rticon[i].master);
    rticon[i].master = 0;
    rticon[i].name[0] = 0;
}
/* argb: w*h 0xAARRGGBB, straight alpha. The icon's number, or -1. */
int wm_icon_register(const char *name, const uint32_t *argb, int w, int h)
{
    if (!name || !*name || !argb || w <= 0 || h <= 0 || !kmalloc) return -1;
    wm_icon_unregister(name);
    int slot = -1;
    for (int i = 0; i < RTICON_MAX; i++) if (!rticon[i].name[0]) { slot = i; break; }
    if (slot < 0) return -1;
    uint32_t *m = rticon_scale(argb, w, h, 128);
    if (!m) return -1;
    rticon[slot].master = m;
    int l = 0; while (name[l] && l < 23) { rticon[slot].name[l] = name[l]; l++; }
    rticon[slot].name[l] = 0;
    return RTICON_BASE + slot;
}

/* An icon: the tile in the icon's colour, lighter at the top, and the
   white symbol, both mixed over bg by their coverage. */
void px_icon(int x, int y, int icon, int size, uint32_t bg)
{
    int k = icon_size_index(size), s = icon_size_px[k];
    const uint32_t *q = 0;
    int ci = -1;
    if (icon >= RTICON_BASE && icon < RTICON_BASE + RTICON_MAX) {
        s = px_icon_size(size); q = rticon_at(icon - RTICON_BASE, s);   /* v0.9.19.1 */
        if (!q) { icon = 0; s = icon_size_px[k]; }
    } else if (icon < 0 || icon >= ICON_COUNT + CICON_COUNT) icon = 0;
    if (!q) ci = icon_colour_of(icon);
    if (ci >= 0) { s = px_icon_size(size); q = cicon_at(ci, s); if (!q) s = icon_size_px[k]; }
    if (q) {
        /* a picture: straight alpha over whatever is behind */
        for (int iy = 0; iy < s; iy++)
            for (int ix = 0; ix < s; ix++) {
                uint32_t v = q[iy * s + ix], a = v >> 24;
                if (!a) continue;
                wm_px(x + ix, y + iy, a == 255u ? (v & 0xFFFFFFu) : mix(v & 0xFFFFFFu, bg_at(bg, x + ix, y + iy), a));
            }
        return;
    }
    if (icon >= ICON_COUNT) icon = 0;
    const uint8_t *p = &icon_px[(uint32_t)icon * ICON_STRIDE + icon_size_off[k]];
    uint32_t base = icon_rgb[icon];
    for (int iy = 0; iy < s; iy++) {
        /* top +15%, bottom -15% */
        int f = 1150 - 300 * iy / (s > 1 ? s - 1 : 1);
        uint32_t r = ((base >> 16) & 0xFF) * (uint32_t)f / 1000u, g = ((base >> 8) & 0xFF) * (uint32_t)f / 1000u,
                 b = (base & 0xFF) * (uint32_t)f / 1000u;
        if (r > 255) r = 255;
        if (g > 255) g = 255;
        if (b > 255) b = 255;
        uint32_t tile = (r << 16) | (g << 8) | b;
        for (int ix = 0; ix < s; ix++) {
            uint8_t v = p[iy * s + ix];
            uint32_t t = (v >> 4) * 17u, sy = (v & 15u) * 17u;
            if (!t && !sy) continue;
            uint32_t c = mix(tile, bg_at(bg, x + ix, y + iy), t);
            if (sy) c = mix(0xf4f2ecu, c, sy);
            wm_px(x + ix, y + iy, c);
        }
    }
}

void px_fill(int x, int y, int w, int h, uint32_t c)
{
    for (int yy = y; yy < y + h; yy++)
        for (int xx = x; xx < x + w; xx++) wm_px(xx, yy, bg_at(c, xx, yy));
}
#include "px_shapes.inc"            /* px_round(), px_line() */
/* v0.9.19.5: glass -- `tint` over what the canvas shows, `a` of 255, with
   round corners. Only on a canvas: it reads what is under it. */
void px_glass(int x, int y, int w, int h, int r, uint32_t tint, int a)
{
    if (!wm_cv) return;
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    for (int yy = y < 0 ? 0 : y; yy < y + h && yy < wm_cvh; yy++)
        for (int xx = x < 0 ? 0 : x; xx < x + w && xx < wm_cvw; xx++) {
            int cx = xx < x + r ? x + r : x + w - r - 1, cy = yy < y + r ? y + r : y + h - r - 1, in = 16;
            if ((xx < x + r || xx >= x + w - r) && (yy < y + r || yy >= y + h - r)) {      /* in a corner */
                in = 0;
                for (int sy = 0; sy < 4; sy++)
                    for (int sx = 0; sx < 4; sx++) {
                        int dx = (xx - cx) * 8 + sx * 2 - 3, dy = (yy - cy) * 8 + sy * 2 - 3;
                        if (dx * dx + dy * dy <= (r * 8 + 4) * (r * 8 + 4)) in++;
                    }
            }
            if (!in) continue;
            uint32_t *p = &wm_cv[yy * wm_cvw + xx];
            *p = mix(tint, *p, (uint32_t)(a * in / 16));
        }
}
/* ── the colours, from the theme's palette ──────────────────────────── */
uint32_t wm_rgb(int role)
{
    switch (role) {
    case WMC_TITLE:      return fbc_rgb[1];
    case WMC_TITLE_OFF:  return fbc_rgb[8];
    case WMC_TEXT:       return fbc_rgb[15];
    case WMC_TEXT_OFF:   return fbc_rgb[7];
    case WMC_EDGE:       return fbc_rgb[8];
    case WMC_ACCENT:     return fbc_rgb[12];
    case WMC_CLOSE:      return fbc_rgb[4];
    case WMC_PANEL:      return fbc_grad_on ? fbc_grad_top : fbc_rgb[0];
    default:             return fbc_rgb[7];
    }
}
static uint32_t lighten(uint32_t c, int a)
{
    return mix(0xffffffu, c, (uint32_t)a);
}

/* ── a window's title bar and edge ──────────────────────────────────── */
static void wm_btn_rect(const wm_win_t *w, int part, int *x0, int *y0, int *x1, int *y1)
{
    int tx0, ty0, tx1, ty1, bw = vga_wm_title_h() * 3 / 2;
    win_title(w, &tx0, &ty0, &tx1, &ty1);
    int k = part == WMP_CLOSE ? 1 : part == WMP_MAX ? 2 : 3;
    *x1 = tx1 - (k - 1) * bw; *x0 = *x1 - bw; *y0 = ty0; *y1 = ty1;
}

void vga_wm_repaint_title(int slot);
/* v0.9.21: tab k in the title bar; k == ntab is the + after the last */
static int tab_title_x(const wm_win_t *w)
{
    int tx0, ty0, tx1, ty1, cx0, cy0, cx1, cy1, th = vga_wm_title_h();
    win_content(w, &cx0, &cy0, &cx1, &cy1);
    win_title(w, &tx0, &ty0, &tx1, &ty1);
    return (w->mode == WM_MAXED ? (cx0 > tx0 ? cx0 : tx0) : tx0) + th / 4;
}
static void tab_rect(const wm_win_t *w, int k, int *x0, int *x1)
{
    int th = vga_wm_title_h(), bx0, by0, bx1, by1, at = tab_title_x(w), isz = px_icon_size(th * 2 / 3);
    wm_btn_rect(w, WMP_MIN, &bx0, &by0, &bx1, &by1);
    int end = bx0 - th * 2, tw;                       /* the +, and a place to drag by */
    at += isz + th / 4;
    if (w->ntab == 1) { tw = px_text_w(w->title, vga_wm_font_px(), 1) + th / 3; if (tw > end - at) tw = end - at; }
    else { tw = (end - at) / w->ntab; if (tw > th * 6) tw = th * 6; }
    if (tw < 1) tw = 1;
    *x0 = at + k * tw; *x1 = *x0 + (k == w->ntab ? th : tw);
}
/* 0: none. 1..n: that tab. -1..-n: its x. 100: the + */
int vga_wm_tab_at(int slot, int x)
{
    if (!vga_wm_is_open(slot) || !wm_w[slot].ntab) return 0;
    const wm_win_t *w = &wm_w[slot];
    for (int k = 0; k <= w->ntab; k++) {
        int a, b; tab_rect(w, k, &a, &b);
        if (x < a || x >= b) continue;
        if (k == w->ntab) return 100;
        if (w->ntab == 1) return 0;
        return x >= b - vga_wm_title_h() * 3 / 4 ? -(k + 1) : k + 1;
    }
    return 0;
}
int vga_wm_tab_slot(int slot, int k) { return vga_wm_is_open(slot) && k > 0 && k <= wm_w[slot].ntab ? wm_w[slot].tab[k - 1] : 0; }
void vga_wm_set_tabs(int slot, const int *slots, int n)
{
    if (!vga_wm_is_open(slot)) return;
    wm_win_t *w = &wm_w[slot]; int same = w->ntab == n;
    if (n > (int)sizeof w->tab) n = (int)sizeof w->tab;
    for (int k = 0; k < n; k++) { if (w->tab[k] != slots[k]) same = 0; w->tab[k] = (signed char)slots[k]; }
    w->ntab = n;
    if (!same && !w->hid) vga_wm_repaint_title(slot);
}
void vga_wm_tab_name(int slot, const char *name)
{
    if (!vga_wm_is_open(slot)) return;
    wm_win_t *w = &wm_w[slot]; int n = 0, same = 1;
    for (; name[n] && n < (int)sizeof w->tabname - 1; n++) { if (w->tabname[n] != name[n]) same = 0; w->tabname[n] = name[n]; }
    if (w->tabname[n]) same = 0;
    w->tabname[n] = 0;
    for (int s = 1; s < WM_SLOTS && !same; s++)
        if (wm_w[s].on && !wm_w[s].hid && wm_w[s].ntab > 1) for (int k = 0; k < wm_w[s].ntab; k++) if (wm_w[s].tab[k] == slot) vga_wm_repaint_title(s);
}
/* hidden: like minimised, and in no list of windows */
void vga_wm_tab_hide(int slot, int on)
{
    if (!vga_wm_is_open(slot)) return;
    wm_w[slot].hid = on;
    vga_wm_anim_hold(1);                    /* the same window to whoever looks at it */
    vga_wm_minimize(slot, on);
    vga_wm_anim_hold(0);
}
int vga_wm_tab_hidden(int slot) { return vga_wm_is_open(slot) && wm_w[slot].hid; }

static void paint_tabs(const wm_win_t *w, int slot, int ty0, int h, uint32_t bg, uint32_t fg)
{
    int fpx = vga_wm_font_px(), th = vga_wm_title_h(), g = th / 8 < 3 ? 3 : th / 8, my = ty0 + h / 2, a, b;
    for (int k = 0; k < w->ntab && w->ntab > 1; k++) {
        tab_rect(w, k, &a, &b);
        const wm_win_t *o = &wm_w[(int)w->tab[k]]; int on = w->tab[k] == slot;
        uint32_t c = on ? lighten(bg, 45) : bg;
        if (on) { px_round(a + 1, ty0 + h / 8, b - a - 2, h - h / 8, th / 5, c, bg); px_fill(a + 1, ty0 + h - th / 4, b - a - 2, th / 4, c); }
        else if (w->tab[k + 1 < w->ntab ? k + 1 : k] != slot) px_fill(b - 1, ty0 + h / 4, 1, h / 2, lighten(bg, 45));
        px_text(a + th / 3, ty0 + (h - px_text_h(fpx, 0)) / 2, o->tabname[0] ? o->tabname : o->title, fpx, 0, on ? fg : mix(fg, bg, 190), c, b - a - th - th / 6);
        int mx = b - th * 3 / 8 - 1;
        px_line(mx - g, my - g, mx + g, my + g, 1, fg, c); px_line(mx + g, my - g, mx - g, my + g, 1, fg, c);
    }
    tab_rect(w, w->ntab, &a, &b);
    int mx = (a + b) / 2, p = g + 1;
    px_line(mx - p, my, mx + p, my, 1, fg, bg); px_line(mx, my - p, mx, my + p, 1, fg, bg);
}

static void wm_paint_title(int i, const wm_win_t *w, int slot)
{
    int cx0, cy0, cx1, cy1, tx0, ty0, tx1, ty1, b = win_border(w);
    int focus = slot == vga_wm_front_slot(), th = vga_wm_title_h();
    int sx0 = wm_cx0, sy0 = wm_cy0, sx1 = wm_cx1, sy1 = wm_cy1;
    win_content(w, &cx0, &cy0, &cx1, &cy1);
    win_title(w, &tx0, &ty0, &tx1, &ty1);
    uint32_t bg = focus ? wm_rgb(WMC_TITLE) : wm_rgb(WMC_TITLE_OFF);
    uint32_t fg = focus ? wm_rgb(WMC_TEXT) : wm_rgb(WMC_TEXT_OFF);
    int fx0, fy0, fx1, fy1;
    win_frame(w, &fx0, &fy0, &fx1, &fy1);
    wm_cl = i;
    wm_fast = clear_above(i, fx0, fy0, fx1, fy1) ? 2 : 0;    /* v0.9.8.1 */
    if (b) {
        /* the edge: a 1 px ring; the title bar and the content are a hole in it */
        wm_ex = 1; wm_ex0 = tx0; wm_ey0 = ty0; wm_ex1 = tx1; wm_ey1 = cy1;
        px_fill(fx0, fy0, fx1 - fx0, fy1 - fy0, focus ? lighten(bg, 50) : wm_rgb(WMC_EDGE));
        wm_ex = 0;
    } else {
        /* edge to edge: the screen beside the grid is the window's too */
        wm_ex = 1; wm_ex0 = cx0; wm_ey0 = cy0; wm_ex1 = cx1; wm_ey1 = cy1;
        px_fill(fx0, ty1, fx1 - fx0, fy1 - ty1, WM_BG_GRAD);
        wm_ex = 0;
    }
    clip_set(sx0 > tx0 ? sx0 : tx0, sy0 > ty0 ? sy0 : ty0, sx1 < tx1 ? sx1 : tx1, sy1 < ty1 ? sy1 : ty1);
    if (wm_cx0 < wm_cx1 && wm_cy0 < wm_cy1) {
        int h = ty1 - ty0;
        px_fill(tx0, ty0, tx1 - tx0, h, bg);
        int fpx = vga_wm_font_px();
        int isz = px_icon_size(th * 2 / 3);
        int tx = (w->mode == WM_MAXED ? (cx0 > tx0 ? cx0 : tx0) : tx0) + th / 4;
        int bx0, by0, bx1, by1;
        px_icon(tx, ty0 + (h - isz) / 2, w->icon, isz, bg);
        tx += isz + th / 4;
        wm_btn_rect(w, WMP_MIN, &bx0, &by0, &bx1, &by1);
        if (w->ntab < 2) px_text(tx, ty0 + (h - px_text_h(fpx, 1)) / 2, w->title, fpx, 1, fg, bg, bx0 - tx - (w->ntab ? th * 2 : th / 4));
        if (w->ntab) paint_tabs(w, slot, ty0, h, bg, fg);        /* v0.9.21 */
        /* the three buttons: minimise, full screen, close */
        for (int part = WMP_MIN; part <= WMP_CLOSE; part++) {
            wm_btn_rect(w, part, &bx0, &by0, &bx1, &by1);
            uint32_t c = bg, ink = fg;
            if (w->hover == part || w->down == part) {
                if (part == WMP_CLOSE) { c = wm_rgb(WMC_CLOSE); ink = 0xffffffu; if (w->down == part) c = wm_darken(c, 40); }
                else c = lighten(bg, w->down == part ? 70 : 40);
                px_fill(bx0, by0, bx1 - bx0, by1 - by0, c);
            }
            int mx = (bx0 + bx1) / 2, my = (by0 + by1) / 2, g = th / 7;
            if (g < 4) g = 4;
            if (part == WMP_MIN) px_line(mx - g, my, mx + g, my, 1, ink, c);
            else if (part == WMP_MAX && w->mode == WM_MAXED) {       /* v0.9.20.2: "put it back" */
                int k = g / 2 < 2 ? 2 : g / 2;
                px_line(mx - g, my - g + k, mx + g - k, my - g + k, 1, ink, c); px_line(mx + g - k, my - g + k, mx + g - k, my + g, 1, ink, c);
                px_line(mx + g - k, my + g, mx - g, my + g, 1, ink, c); px_line(mx - g, my + g, mx - g, my - g + k, 1, ink, c);
                px_line(mx - g + k, my - g, mx + g, my - g, 1, ink, c); px_line(mx + g, my - g, mx + g, my + g - k, 1, ink, c);
            }
            else if (part == WMP_MAX) {
                px_line(mx - g, my - g, mx + g, my - g, 1, ink, c); px_line(mx + g, my - g, mx + g, my + g, 1, ink, c);
                px_line(mx + g, my + g, mx - g, my + g, 1, ink, c); px_line(mx - g, my + g, mx - g, my - g, 1, ink, c);
            } else {
                px_line(mx - g, my - g, mx + g, my + g, 1, ink, c); px_line(mx + g, my - g, mx - g, my + g, 1, ink, c);
            }
        }
    }
    wm_fast = 0;
    wm_cx0 = sx0; wm_cy0 = sy0; wm_cx1 = sx1; wm_cy1 = sy1;
}

/* ── the desktop's icons, in pixels over its cells ──────────────────
   shell/desktop.c still lays its icons out in cells (where a click lands
   is unchanged); with the window manager on it leaves those cells blank
   and registers each tile here, and the tile is painted over them: the
   icon, the name in Plex Sans, a rounded highlight when chosen. */
#define DI_MAX 64
typedef struct { int x0, y0, x1, y1, icon, sel; char name[20]; } wm_di_t;
static wm_di_t wm_di[DI_MAX], wm_di_new[DI_MAX];
static int     wm_ndi_new;

static void di_rect(const wm_di_t *d, int *x0, int *y0, int *x1, int *y1)
{
    *x0 = (int)fbc_ox + d->x0 * (int)fbc_cwp; *y0 = (int)fbc_oy + d->y0 * (int)fbc_chp;
    *x1 = (int)fbc_ox + d->x1 * (int)fbc_cwp; *y1 = (int)fbc_oy + d->y1 * (int)fbc_chp;
}
static void di_paint(const wm_di_t *d)
{
    int x0, y0, x1, y1;
    di_rect(d, &x0, &y0, &x1, &y1);
    int h = y1 - y0, w = x1 - x0, fp = vga_wm_font_px();
    uint32_t bg = WM_BG_GRAD;
    if (d->sel == 2) {           /* v0.9.19.5: a note at the right, not an icon */
        int tw = px_text_w(d->name, fp, 0), ph = px_text_h(fp, 0) + 8, pw = tw + 2 * fp, px = x1 - pw - 8, py = y0 + (h - ph) / 2;
        uint32_t pb = wm_rgb(WMC_PANEL);
        px_round(px, py, pw, ph, ph / 2, pb, WM_BG_GRAD);
        px_text(px + fp, py + 4, d->name, fp, 0, wm_rgb(WMC_TEXT), pb, 0);
        return;
    }
    if (h >= 64) {
        /* v0.9.8.2: the icon on top, its name centred under it, on two
           lines if it needs them -- as every other desktop does */
        int tp = fp > 14 ? fp - 1 : fp, lh = px_text_h(tp, 0);
        int isz = px_icon_size(h - 2 * lh - fp > 48 ? 48 : h - 2 * lh - fp);
        if (d->sel) {
            bg = mix(0xffffffu, fbc_bg0((uint32_t)y0), 40);
            px_round(x0 + 2, y0 + 2, w - 4, h - 4, fp / 2, bg, WM_BG_GRAD);
        }
        int iy = y0 + fp / 2;
        px_icon(x0 + (w - isz) / 2, iy, d->icon, isz, bg);
        int ty = iy + isz + fp / 3, maxw = w - fp / 2;
        char l1[20], l2[20]; int n = 0, cut = -1;
        for (int k = 0; d->name[k]; k++) n = k + 1;
        memcpy(l1, d->name, sizeof l1); l2[0] = 0;
        if (px_text_w(d->name, tp, 0) > maxw) {
            /* break at the last space that lets line one fit */
            for (int k = 0; k < n; k++) {
                if (d->name[k] != ' ') continue;
                char t[20]; memcpy(t, d->name, (size_t)k); t[k] = 0;
                if (px_text_w(t, tp, 0) <= maxw) cut = k;
            }
            if (cut > 0) { l1[cut] = 0; memcpy(l2, d->name + cut + 1, sizeof l2 - (size_t)cut - 1); l2[19] = 0; }
        }
        uint32_t fg = wm_rgb(WMC_TEXT);
        int w1 = px_text_w(l1, tp, 0); if (w1 > maxw) w1 = maxw;
        px_text(x0 + (w - w1) / 2, ty, l1, tp, 0, fg, bg, maxw);
        if (l2[0] && ty + 2 * lh <= y1) {
            int w2 = px_text_w(l2, tp, 0); if (w2 > maxw) w2 = maxw;
            px_text(x0 + (w - w2) / 2, ty + lh, l2, tp, 0, fg, bg, maxw);
        }
        return;
    }
    int isz = px_icon_size(h - h / 5 > 48 ? 48 : h - h / 5);
    if (d->sel) {
        bg = mix(0xffffffu, fbc_bg0((uint32_t)y0), 40);
        px_round(x0, y0, x1 - x0, h, fp / 2, bg, WM_BG_GRAD);
    }
    px_icon(x0 + (h - isz) / 2, y0 + (h - isz) / 2, d->icon, isz, bg);
    int tx = x0 + (h - isz) / 2 + isz + fp / 2;
    px_text(tx, y0 + (h - px_text_h(fp, 0)) / 2, d->name, fp, 0, wm_rgb(WMC_TEXT), bg, x1 - tx - fp / 2);
}
static void di_over(int x0, int y0, int x1, int y1)
{
    for (int k = 0; k < wm_ndi; k++) {
        int a, b, c, d;
        di_rect(&wm_di[k], &a, &b, &c, &d);
        if (c <= x0 || a >= x1 || d <= y0 || b >= y1) continue;
        int sx0 = wm_cx0, sy0 = wm_cy0, sx1 = wm_cx1, sy1 = wm_cy1;
        clip_set(x0 > sx0 ? x0 : sx0, y0 > sy0 ? y0 : sy0, x1 < sx1 ? x1 : sx1, y1 < sy1 ? y1 : sy1);
        wm_fast = 0;
        di_paint(&wm_di[k]);
        wm_cx0 = sx0; wm_cy0 = sy0; wm_cx1 = sx1; wm_cy1 = sy1;
    }
}
void vga_wm_desk_icons_begin(void){ wm_ndi_new = 0; }
void vga_wm_desk_icon(int x0, int y0, int x1, int y1, const char *icon, const char *name, int sel)
{
    if (wm_ndi_new >= DI_MAX) return;
    wm_di_t *d = &wm_di_new[wm_ndi_new++];
    memset(d, 0, sizeof *d);
    d->x0 = x0; d->y0 = y0; d->x1 = x1; d->y1 = y1; d->sel = sel ? 1 : 0;
    d->icon = wm_icon_find(icon);
    if (d->icon < 0) d->icon = wm_icon_find("_app");
    for (int n = 0; name[n] && n < 19; n++) d->name[n] = name[n];
}
void vga_wm_desk_note(int x0, int y0, int x1, int y1, const char *text)
{
    if (wm_ndi_new >= DI_MAX) return;
    vga_wm_desk_icon(x0, y0, x1, y1, "_app", text, 0);
    wm_di_new[wm_ndi_new - 1].sel = 2;
}
/* the new set takes over; what changed is repainted */
void vga_wm_desk_icons_end(void)
{
    wm_di_t old[DI_MAX]; int nold = wm_ndi;
    memcpy(old, wm_di, sizeof old);
    memcpy(wm_di, wm_di_new, sizeof wm_di); wm_ndi = wm_ndi_new;
    if (!wm_is_on || !wm_nL || wm_L[0].type != LT_DESK) return;
    for (int k = 0; k < (nold > wm_ndi ? nold : wm_ndi); k++) {
        if (k < nold && k < wm_ndi && !memcmp(&old[k], &wm_di[k], sizeof old[k])) continue;
        int a, b, c, d;
        if (k < nold) { di_rect(&old[k], &a, &b, &c, &d); vga_wm_repaint_rect(a, b, c, d); }
        if (k < wm_ndi) { di_rect(&wm_di[k], &a, &b, &c, &d); vga_wm_repaint_rect(a, b, c, d); }
    }
}

/* ── painting a rectangle of the screen, every layer ────────────────── */
static void paint_cells(int i, uint16_t *cells, uint16_t *painted, int gx, int gy,
                        int vx, int vy, int vw, int vh)
{
    int cw = (int)fbc_cwp, ch = (int)fbc_chp;
    int c0 = (wm_cx0 - gx) / cw, c1 = (wm_cx1 - gx + cw - 1) / cw;
    int r0 = (wm_cy0 - gy) / ch, r1 = (wm_cy1 - gy + ch - 1) / ch;
    if (wm_cx0 < gx) c0 = 0;
    if (wm_cy0 < gy) r0 = 0;
    if (c1 > vw) c1 = vw;
    if (r1 > vh) r1 = vh;
    int sx0 = wm_cx0, sy0 = wm_cy0, sx1 = wm_cx1, sy1 = wm_cy1;
    for (int r = r0; r < r1; r++)
        for (int c = c0; c < c1; c++) {
            int idx = (vy + r) * g_cols + (vx + c);
            if (idx < 0 || idx >= g_rows * g_cols) continue;
            uint16_t e = cells[idx];
            int sx = gx + c * cw, sy = gy + r * ch;
            if (painted && painted[idx] != e) {
                /* a cell that changed is painted whole, never half old */
                clip_set(sx, sy, sx + cw, sy + ch);
                wm_cell(i, shown_entry(cells, idx, e), sx, sy);
                wm_show(sx, sy, sx + cw, sy + ch);
                painted[idx] = e;
                wm_cx0 = sx0; wm_cy0 = sy0; wm_cx1 = sx1; wm_cy1 = sy1;
            } else wm_cell(i, shown_entry(cells, idx, e), sx, sy);
        }
}

/* v0.9.9: a window's content within the clip -- from its surface, or
   (no surface) its cells and the padding around them, drawn at its size */
static void win_paint_content(int i, wm_win_t *w, int slot)
{
    if (w->surf) {
        surf_sync(w, wm_painted[slot]);
        blit_surf(i, w);
        return;
    }
    if (w->own) {                /* v0.9.10: no memory for its pixels -- its background */
        int x0 = wm_cx0 > w->x ? wm_cx0 : w->x, y0 = wm_cy0 > w->y ? wm_cy0 : w->y;
        int x1 = wm_cx1 < w->x + w->pw ? wm_cx1 : w->x + w->pw, y1 = wm_cy1 < w->y + w->ph ? wm_cy1 : w->y + w->ph;
        wm_cl = i; wm_fast = 0;
        for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) wm_px(x, y, win_pad_px(w, 0));
        return;
    }
    int gx = w->x + w->padx, gy = w->y + w->pady;
    if (win_native(w) && !w->padx && !w->pady) {
        paint_cells(i, w->cells, wm_painted[slot], gx, gy, w->vx, w->vy, w->vw, w->vh);
        return;
    }
    /* the padding */
    {
        int gx1 = gx + w->vw * w->cw, gy1 = gy + w->vh * w->ch;
        int x0 = wm_cx0 > w->x ? wm_cx0 : w->x, y0 = wm_cy0 > w->y ? wm_cy0 : w->y;
        int x1 = wm_cx1 < w->x + w->pw ? wm_cx1 : w->x + w->pw, y1 = wm_cy1 < w->y + w->ph ? wm_cy1 : w->y + w->ph;
        wm_cl = i; wm_fast = 0;
        for (int y = y0; y < y1; y++) {
            uint32_t m = win_pad_px(w, y - w->y);
            for (int x = x0; x < x1; x++)
                if (y < gy || y >= gy1 || x < gx || x >= gx1) wm_px(x, y, m);
        }
    }
    int c0 = (wm_cx0 - gx) / w->cw, c1 = (wm_cx1 - gx + w->cw - 1) / w->cw;
    int r0 = (wm_cy0 - gy) / w->ch, r1 = (wm_cy1 - gy + w->ch - 1) / w->ch;
    if (wm_cx0 < gx) c0 = 0;
    if (wm_cy0 < gy) r0 = 0;
    if (c1 > w->vw) c1 = w->vw;
    if (r1 > w->vh) r1 = w->vh;
    int sx0 = wm_cx0, sy0 = wm_cy0, sx1 = wm_cx1, sy1 = wm_cy1;
    for (int r = r0; r < r1; r++)
        for (int c = c0; c < c1; c++) {
            int idx = (w->vy + r) * g_cols + w->vx + c;
            if (idx < 0 || idx >= g_rows * g_cols) continue;
            uint16_t e = w->cells[idx];
            int sx = gx + c * w->cw, sy = gy + r * w->ch;
            if (wm_painted[slot][idx] != e) {
                clip_set(sx, sy, sx + w->cw, sy + w->ch);
                win_cell_px(i, w, shown_entry(w->cells, idx, e), sx, sy);
                wm_show(sx, sy, sx + w->cw, sy + w->ch);
                wm_painted[slot][idx] = e;
                wm_cx0 = sx0; wm_cy0 = sy0; wm_cx1 = sx1; wm_cy1 = sy1;
            } else win_cell_px(i, w, shown_entry(w->cells, idx, e), sx, sy);
        }
}

static void paint_margins(int i)
{
    int gx0 = (int)fbc_ox, gy0 = (int)fbc_oy;
    int gx1 = gx0 + g_cols * (int)fbc_cwp, gy1 = gy0 + g_rows * (int)fbc_chp;
    wm_cl = i;
    wm_fast = 0;
    for (int y = wm_cy0; y < wm_cy1; y++) {
        uint32_t m = fbc_bg0((uint32_t)y);
        for (int x = wm_cx0; x < wm_cx1; x++)
            if (y < gy0 || y >= gy1 || x < gx0 || x >= gx1)
                wm_px(x, y, wm_L[i].type == LT_DESK ? bg_at(WM_BG_GRAD, x, y) : m);
    }
}

static void paint_layer(int i)
{
    const wm_layer_t *L = &wm_L[i];
    int sx0 = wm_cx0, sy0 = wm_cy0, sx1 = wm_cx1, sy1 = wm_cy1;
    if (L->x1 <= wm_cx0 || L->x0 >= wm_cx1 || L->y1 <= wm_cy0 || L->y0 >= wm_cy1) return;
    wm_cl = i; wm_fast = 0;
    switch (L->type) {
    case LT_DESK:
        paint_margins(i);
        if (!fbc_painted_valid) fbc_forget();
        paint_cells(i, shadow_boot, fbc_painted,
                    (int)fbc_ox, (int)fbc_oy, 0, 0, g_cols, g_rows);
        break;
    case LT_SOLO:
        if (wm_stage_depth) {
            for (int y = wm_cy0; y < wm_cy1; y++) {
                const uint32_t *src = wm_stage + (uint32_t)y * fbc_w + (uint32_t)wm_cx0;
                wm_row(wm_cx0, y, src, (size_t)(wm_cx1 - wm_cx0));
            }
            break;
        }
        paint_margins(i);
        if (L->slot > 0)
            paint_cells(i, wm_w[L->slot].cells, wm_painted[L->slot], (int)fbc_ox, (int)fbc_oy, 0, 0, g_cols, g_rows);
        else
            paint_cells(i, wm_solo_cells, wm_solo_painted, (int)fbc_ox, (int)fbc_oy, 0, 0, g_cols, g_rows);
        break;
    case LT_WIN: {
        wm_win_t *w = &wm_w[L->slot];
        if (w->mode != WM_FULL) wm_paint_title(i, w, L->slot);
        wm_cl = i;
        win_paint_content(i, w, L->slot);
        break; }
    case LT_BAR:
    case LT_MENU:
    case LT_POP: {
        clip_set(wm_cx0 > L->x0 ? wm_cx0 : L->x0, wm_cy0 > L->y0 ? wm_cy0 : L->y0,
                 wm_cx1 < L->x1 ? wm_cx1 : L->x1, wm_cy1 < L->y1 ? wm_cy1 : L->y1);
        if (wm_cx0 < wm_cx1 && wm_cy0 < wm_cy1) {
            wm_cl = i;
            /* v0.9.8.1: the Start menu and the taskbar are on top -- when
               nothing is above the part being painted, no pixel has to ask
               who owns it (Kyan: "buggy" -- the menu took seconds a frame) */
            wm_fast = clear_above(i, wm_cx0, wm_cy0, wm_cx1, wm_cy1) ? 2 : 0;
            if (L->type == LT_BAR) wm_bar_fn(L->x0, L->y0, L->x1, L->y1);
            else if (L->type == LT_MENU) wm_menu_fn(L->x0, L->y0, L->x1, L->y1);
            else                   wm_pop_fn(L->x0, L->y0, L->x1, L->y1);
            wm_fast = 0;
        }
        break; }
    }
    wm_cx0 = sx0; wm_cy0 = sy0; wm_cx1 = sx1; wm_cy1 = sy1;
}

void vga_wm_repaint_rect(int x0, int y0, int x1, int y1)
{
    if (!wm_is_on || !fbc_active || !fbc_addr) return;
    clip_set(x0, y0, x1, y1);
    if (wm_cx0 >= wm_cx1 || wm_cy0 >= wm_cy1) return;
    stat_in();
    for (int i = 0; i < wm_nL; i++) paint_layer(i);
    wm_show(x0, y0, x1, y1);
    stat_out();
    vga_wm_anim_step();
}
void vga_wm_repaint_all(void)
{
    an_kill();
    if (!wm_is_on || !fbc_active || !fbc_addr) return;
    /* every pixel is painted now, so the copy can be trusted from here on */
    wm_mir_ok = mir_ensure() && !wm_mir_off;
    vga_wm_repaint_rect(0, 0, (int)fbc_w, (int)fbc_h);
}

static void layer_rect(int i, int *x0, int *y0, int *x1, int *y1)
{
    const wm_layer_t *L = &wm_L[i];
    int e = L->sh ? wm_shade_ext() : 0;
    *x0 = L->x0 - e; *y0 = L->y0 - e; *x1 = L->x1 + e; *y1 = L->y1 + e;
}
static void repaint_slot(int slot)
{
    for (int i = 0; i < wm_nL; i++)
        if (wm_L[i].type == LT_WIN && wm_L[i].slot == slot) {
            int a, b, c, d; layer_rect(i, &a, &b, &c, &d);
            vga_wm_repaint_rect(a, b, c, d);
        }
}
void vga_wm_repaint_title(int slot)
{
    wm_win_t *w = &wm_w[slot];
    if (!wm_is_on || !w->on || w->min || wm_solo_depth) return;
    int x0, y0, x1, y1;
    win_frame(w, &x0, &y0, &x1, &y1);
    vga_wm_repaint_rect(x0, y0, x1, w->y + 1);
}

/* ── the current console, as apps draw ──────────────────────────────── */
/* Where the CURRENT console is on the screen: 1 the grid (the desktop,
   or a console that has the whole screen), with its layer and record of
   the glass; 2 a window, with its slot (and its layer, or -1 when it is
   not on the screen -- minimised); 0 nowhere. */
static int cur_target(int *layer, uint16_t **painted, int *slot)
{
    *layer = -1; *slot = 0; *painted = 0;
    if (wm_stage_depth) return 0;                  /* the cells are not on the screen */
    if (wm_nL && wm_L[0].type == LT_SOLO) {
        int sl = wm_L[0].slot;
        if (shadow != (sl > 0 ? wm_w[sl].cells : wm_solo_cells)) return 0;
        *painted = sl > 0 ? wm_painted[sl] : wm_solo_painted; *layer = 0;
        return 1;
    }
    if (shadow == shadow_boot) {
        if (!wm_nL || wm_L[0].type != LT_DESK) return 0;      /* a full-screen window over it */
        if (!fbc_painted_valid) fbc_forget();
        *painted = fbc_painted; *layer = 0;
        return 1;
    }
    for (int k = 1; k < WM_SLOTS; k++)
        if (wm_w[k].on && wm_w[k].cells == shadow) {
            *slot = k; *painted = wm_painted[k];
            for (int i = 0; i < wm_nL; i++)
                if (wm_L[i].type == LT_WIN && wm_L[i].slot == k) { *layer = i; break; }
            return 2;
        }
    return 0;      /* a task with no window */
}

/* One cell of the current console that changed. */
static void wm_put_cur_(int idx, uint16_t entry);
static void wm_put_cur(int idx, uint16_t entry){ stat_in(); wm_put_cur_(idx, entry); stat_out(); }
static void wm_put_cur_(int idx, uint16_t entry)
{
    uint16_t *painted; int i, slot;
    int t = cur_target(&i, &painted, &slot);
    if (!t) return;
    if (t == 1) {
        if (painted[idx] == entry) return;
        painted[idx] = entry;
        int sx = (int)fbc_ox + idx % g_cols * (int)fbc_cwp, sy = (int)fbc_oy + idx / g_cols * (int)fbc_chp;
        clip_set(sx, sy, sx + (int)fbc_cwp, sy + (int)fbc_chp);
        wm_cell(i, shown_entry(shadow, idx, entry), sx, sy);
        wm_show(sx, sy, sx + (int)fbc_cwp, sy + (int)fbc_chp);
        return;
    }
    wm_win_t *w = &wm_w[slot];
    if (w->own) return;                                /* v0.9.10: pixels, not cells */
    int cx = idx % g_cols - w->vx, cy = idx / g_cols - w->vy;
    if (cx < 0 || cy < 0 || cx >= w->vw || cy >= w->vh) return;
    if (painted[idx] == entry) return;
    int sx = w->x + w->padx + cx * w->cw, sy = w->y + w->pady + cy * w->ch;
    if (w->surf) {
        surf_cell(w, cx, cy, shown_entry(shadow, idx, entry));
        painted[idx] = (shadow == wm_caret_cells && idx == wm_caret_idx) ? 0xFFFF : entry;
        if (i < 0 || (w->min)) return;
        clip_set(sx, sy, sx + w->cw, sy + w->ch);
        blit_surf(i, w);
    } else {
        if (i < 0) return;                 /* repainted whole when it comes back */
        painted[idx] = entry;
        clip_set(sx, sy, sx + w->cw, sy + w->ch);
        win_cell_px(i, w, shown_entry(shadow, idx, entry), sx, sy);
    }
    wm_show(sx, sy, sx + w->cw, sy + w->ch);
}

static void wm_flush_cur_(void);
static void wm_flush_cur(void){ stat_in(); wm_flush_cur_(); stat_out(); vga_wm_anim_step(); }
static void wm_flush_cur_(void)
{
    uint16_t *painted; int i, slot;
    int t = cur_target(&i, &painted, &slot);
    if (!t) return;
    if (t == 2 && wm_w[slot].own) return;               /* v0.9.10 */
    if (t == 2 && wm_w[slot].surf) {
        /* everything that changed into the surface, then a copy of what
           changed, a band of rows at a time. v0.9.15.1: it was one copy of
           the rectangle round every change -- a clock in the corner and a
           figure lower down made that most of the window, every second
           (System, on the HP: "still laggy", Kyan, 7 Dec). Rows next to
           each other share a band while their changes overlap. */
        wm_win_t *w = &wm_w[slot];
        int bc0 = 0, bc1 = -1, br0 = 0, br1 = -1;
        for (int r = 0; r <= w->vh; r++) {
            int c0 = w->vw, c1 = -1;
            if (r < w->vh)
                for (int c = 0; c < w->vw; c++) {
                    int idx = (w->vy + r) * g_cols + w->vx + c;
                    uint16_t e = shadow[idx];
                    if (painted[idx] == e) continue;
                    surf_cell(w, c, r, shown_entry(shadow, idx, e));
                    painted[idx] = (shadow == wm_caret_cells && idx == wm_caret_idx) ? 0xFFFF : e;
                    if (c < c0) c0 = c;
                    if (c > c1) c1 = c;
                }
            if (c1 >= 0 && bc1 >= 0 && r == br1 + 1 && c0 <= bc1 + 4 && c1 >= bc0 - 4) {
                if (c0 < bc0) bc0 = c0;
                if (c1 > bc1) bc1 = c1;
                br1 = r;
                continue;
            }
            if (bc1 >= 0 && i >= 0 && !w->min) {
                int x0 = w->x + w->padx + bc0 * w->cw, y0 = w->y + w->pady + br0 * w->ch;
                int x1 = w->x + w->padx + (bc1 + 1) * w->cw, y1 = w->y + w->pady + (br1 + 1) * w->ch;
                clip_set(x0, y0, x1, y1);
                blit_surf(i, w);
                wm_show(x0, y0, x1, y1);
            }
            bc0 = c0; bc1 = c1; br0 = br1 = r;
        }
        return;
    }
    int vx = 0, vy = 0, vw = g_cols, vh = g_rows;
    if (t == 2) { wm_win_t *w = &wm_w[slot]; vx = w->vx; vy = w->vy; vw = w->vw; vh = w->vh; if (i < 0) return; }
    for (int r = 0; r < vh; r++)
        for (int c = 0; c < vw; c++) {
            int idx = (vy + r) * g_cols + vx + c;
            if (painted[idx] == shadow[idx]) continue;
            wm_put_cur(idx, shadow[idx]);
        }
}

/* Draw cell idx of the current console again, whatever the record says
   (the caret came or went). */
static void wm_refresh_cur(int idx)
{
    uint16_t *painted; int i, slot;
    if (idx < 0 || idx >= g_rows * g_cols) return;
    if (!cur_target(&i, &painted, &slot)) return;
    painted[idx] = 0xFFFE;
    wm_put_cur(idx, shadow[idx]);
}

/* The caret: the cell under it drawn with its colours swapped. It is a
   property of how a cell is SHOWN (shown_entry), so whatever repaints
   the cell -- a write, an uncovering, a window moved -- keeps it. */
static void wm_caret(int idx)
{
    if (wm_caret_cells == shadow && wm_caret_idx >= 0) {
        int old = wm_caret_idx;
        wm_caret_idx = -1;
        wm_refresh_cur(old);
    }
    wm_caret_idx = -1;
    if (idx < 0 || idx >= g_rows * g_cols) return;
    wm_caret_idx = idx; wm_caret_cells = shadow;
    wm_refresh_cur(idx);
}

/* v0.9.21.4: the current console's caret is at idx now, and its window is
   about to be drawn again. Nothing if the caret is another window's. */
static void wm_caret_moved(int idx)
{
    uint16_t *painted; int i, slot, old = wm_caret_idx;
    if (wm_caret_cells != shadow || idx < 0 || idx >= g_rows * g_cols || idx == old) return;
    wm_caret_idx = idx;
    if (!cur_target(&i, &painted, &slot)) return;
    if (old >= 0) painted[old] = 0xFFFE;
    painted[idx] = 0xFFFE;
}

/* v0.9.10: THE TERMINAL SCROLLS BY MOVING PIXELS. A new line at the
   bottom used to change every cell of the window, and every cell was
   drawn again -- a glyph each, thousands of them, for one line. Now the
   surface's rows move up one cell's height and the record of what was
   drawn moves with them, so the cell writes that follow find nothing
   changed but the new line. Then the window is one copy to the screen.
   Only for the current console, a window with a surface whose shown rows
   are the whole viewport being scrolled. Returns 1 when it did. */
static int vga_wm_scroll_cur_(int vx, int vy, int vw, int vh);
int vga_wm_scroll_cur(int vx, int vy, int vw, int vh)
{
    stat_in(); int r = vga_wm_scroll_cur_(vx, vy, vw, vh); stat_out(); return r;
}
static int vga_wm_scroll_cur_(int vx, int vy, int vw, int vh)
{
    uint16_t *painted; int i, slot;
    if (!wm_is_on || cur_target(&i, &painted, &slot) != 2) return 0;
    wm_win_t *w = &wm_w[slot];
    if (!w->surf || w->own || w->skip || w->vx != vx || w->vy != vy || w->vw != vw || w->vh != vh || vh < 2) return 0;
    int gy = w->pady, rowpx = w->ch * w->pw, gx = w->padx, span = vw * w->cw;
    /* the pixels: rows 1..vh-1 to 0..vh-2 (the padding columns too: the
       same background) */
    for (int r = 0; r < vh - 1; r++)
        for (int py = 0; py < w->ch; py++) {
            uint32_t *dst = w->surf + (uint32_t)(gy + r * w->ch + py) * (uint32_t)w->pw + (uint32_t)gx;
            memcpy32(dst, dst + rowpx, (size_t)span);
        }
    for (int r = 0; r < vh - 1; r++)
        for (int c = 0; c < vw; c++) {
            int d = (vy + r) * g_cols + vx + c, s2 = d + g_cols;
            uint16_t e = painted[s2];
            painted[d] = e;
        }
    for (int c = 0; c < vw; c++) painted[(vy + vh - 1) * g_cols + vx + c] = 0xFFFF;
    if (i >= 0 && !w->min) {
        clip_set(w->x, w->y, w->x + w->pw, w->y + w->ph);
        blit_surf(i, w);
        wm_show(w->x, w->y, w->x + w->pw, w->y + w->ph);
    }
    wm_stat_scroll++;
    return 1;
}

/* ── the pointer, in WM mode: what was under it repainted from layers ── */
static uint32_t wm_ptr_fast, wm_ptr_slow;     /* for `perf` */
static void wm_ptr_touch(void)
{
    int x0 = fbc_ptr_x, y0 = fbc_ptr_y;
    int x1 = x0 + PTR_W * fbc_ptr_s, y1 = y0 + PTR_H * fbc_ptr_s;
    if (MIR_ON && wm_mir_ok) {
        /* v0.9.18.10: from the copy, not from the layers */
        stat_in();
        wm_show(x0, y0, x1, y1);
        wm_ptr_fast++;
        stat_out();
        return;
    }
    wm_ptr_slow++;
    vga_wm_repaint_rect(x0, y0, x1, y1);
}
/* v0.9.20.2: the pointer to (x,y) in one step -- old place and new one in
   the same copy when they overlap, as they do in all but fast moves, so
   it is never off the screen in between. 0: the caller does it in two. */
static int wm_ptr_to(int x, int y, int s, int kind, int down)
{
    if (!wm_is_on || !fbc_ptr_on || !TO_MIR) return 0;
    int a = fbc_ptr_x, b = fbc_ptr_y, c = a + PTR_W * fbc_ptr_s, d = b + PTR_H * fbc_ptr_s;
    int e = x + PTR_W * s, f = y + PTR_H * s;
    fbc_ptr_x = x; fbc_ptr_y = y; fbc_ptr_s = s; fbc_ptr_down = down; ptr_kind = kind;
    stat_in();
    if (x < c && e > a && y < d && f > b)
        wm_show(a < x ? a : x, b < y ? b : y, c > e ? c : e, d > f ? d : f);
    else { wm_show(x, y, e, f); wm_show(a, b, c, d); }
    wm_ptr_fast++;
    stat_out();
    return 1;
}
/* for `perf bench`: the old way for a moment, to time both on one machine */
int vga_wm_mir_force_off(int off)
{
    int was = wm_mir_off;
    wm_mir_off = off;
    if (off) wm_mir_ok = 0;
    else if (was) vga_wm_repaint_all();
    return was;
}
void vga_wm_ptr_stats(uint32_t *fast, uint32_t *slow, int *mir)
{
    if (fast) *fast = wm_ptr_fast;
    if (slow) *slow = wm_ptr_slow;
    if (mir) *mir = wm_mir ? (wm_mir_ok ? 1 : 0) : -1;
}

/* ── the API ────────────────────────────────────────────────────────── */
static void wm_invalidate_all(void)
{
    for (int s = 0; s < WM_SLOTS; s++)
        for (int k = 0; k < VGA_CELLS_MAX; k++) wm_painted[s][k] = 0xFFFF;
    for (int k = 0; k < VGA_CELLS_MAX; k++) wm_solo_painted[k] = 0xFFFF;
    fbc_forget();
    wm_caret_idx = -1;
}

void vga_wm_enable(int on)
{
    if (!fbc_active || !fbc_addr) { wm_is_on = 0; return; }
    if ((on ? 1 : 0) == wm_is_on) return;
    wm_is_on = on ? 1 : 0;
    for (int i = 0; i < DECO_MAX; i++) fbc_deco[i].on = 0;
    wm_invalidate_all();
    wm_rebuild();
    if (wm_is_on) vga_wm_repaint_all();
    else {
        /* back to one console on the screen: the front one repaints */
        fbc_clear_margin();
        g_screen_owner = 0;
        if (g_vis) vga_flush();
    }
}
int vga_wm_on(void){ return wm_is_on; }

void vga_wm_open(int slot, const char *title, const char *icon)
{
    if (slot <= 0 || slot >= WM_SLOTS) return;
    wm_win_t *w = &wm_w[slot];
    surf_drop(w);
    memset(w, 0, sizeof *w);
    w->on = 1; w->cells = shadow;
    w->cw = (int)fbc_cwp; w->ch = (int)fbc_chp;
    w->icon = icon ? wm_icon_find(icon) : -1;
    if (w->icon < 0) w->icon = wm_icon_find("_app");
    int n = 0;
    if (title) for (; title[n] && n < (int)sizeof w->title - 1; n++) w->title[n] = title[n];
    w->title[n] = 0;
    for (int k = 0; k < VGA_CELLS_MAX; k++) wm_painted[slot][k] = 0xFFFF;
    int k = 0;
    for (int j = 0; j < wm_nz; j++) if (wm_z[j] != slot) wm_z[k++] = wm_z[j];
    wm_z[k++] = slot; wm_nz = k;
}

/* v0.9.19.7: the window becomes another app (Text Editor -> Haven Code) */
void vga_wm_retitle(int slot, const char *title, const char *icon)
{
    if (slot <= 0 || slot >= WM_SLOTS || !wm_w[slot].on || !title) return;
    wm_win_t *w = &wm_w[slot];
    int ic = icon ? wm_icon_find(icon) : -1, n = 0, x0, y0, x1, y1;
    if (ic >= 0) w->icon = ic;
    for (; title[n] && n < (int)sizeof w->title - 1; n++) w->title[n] = title[n];
    w->title[n] = 0;
    win_frame(w, &x0, &y0, &x1, &y1);
    if (!w->min) vga_wm_repaint_rect(x0, y0, x1, y0 + vga_wm_title_h() + 4);
}

void vga_wm_close(int slot)
{
    if (slot <= 0 || slot >= WM_SLOTS || !wm_w[slot].on) return;
    int x0, y0, x1, y1, e = wm_shade_ext();
    win_frame(&wm_w[slot], &x0, &y0, &x1, &y1);
    int was = !wm_w[slot].min, full = wm_w[slot].full && slot == wm_front;
    an_t *an = was && !full ? an_win(AN_CLOSE, slot, 0, an_layer(slot) > 0) : 0;
    wm_w[slot].on = 0;
    surf_drop(&wm_w[slot]);
    if (wm_caret_cells == wm_w[slot].cells) { wm_caret_cells = 0; wm_caret_idx = -1; }
    int k = 0;
    for (int j = 0; j < wm_nz; j++) if (wm_z[j] != slot) wm_z[k++] = wm_z[j];
    wm_nz = k;
    wm_rebuild();
    if (full) { wm_invalidate_all(); vga_wm_repaint_all(); }
    else if (was) vga_wm_repaint_rect(x0 - e, y0 - e, x1 + e, y1 + e);
    if (an) an_go(an, 150);
}

/* The viewport the window shows (in its console's cells) and where, at
   the console's own cell size -- 0.9.8's call, kept. */
void vga_wm_geometry(int slot, int vx, int vy, int vw, int vh, int x, int y, int mode)
{
    vga_wm_place(slot, vx, vy, vw, vh, 0, x, y, vw * (int)fbc_cwp, vh * (int)fbc_chp,
                 (int)fbc_cwp, (int)fbc_chp, mode);
}

/* v0.9.9: the whole of a window's geometry. */
void vga_wm_place(int slot, int vx, int vy, int vw, int vh, int skip,
                  int x, int y, int pw, int ph, int cw, int ch, int mode)
{
    if (slot <= 0 || slot >= WM_SLOTS || !wm_w[slot].on) return;
    wm_win_t *w = &wm_w[slot];
    if (skip < 0) skip = 0;
    if (skip >= vh) skip = vh > 0 ? vh - 1 : 0;
    vy += skip; vh -= skip;
    if (cw < 1) cw = 1;
    if (ch < 1) ch = 1;
    if (cw > (int)FBC_ROW_MAX) cw = (int)FBC_ROW_MAX;
    if (pw < vw * cw) pw = vw * cw;
    if (ph < vh * ch) ph = vh * ch;
    int e = wm_shade_ext(), ox0, oy0, ox1, oy1, vis = !w->min && wm_is_on;
    win_frame(w, &ox0, &oy0, &ox1, &oy1);
    int opw = w->pw, oph = w->ph, omode = w->mode;
    an_t *an = 0; an_rect_t was = an_clip((an_rect_t){ ox0, oy0, ox1, oy1 });
    /* it has to come from somewhere on the screen: off it, `was` has a width
       below 0, and an_fx() counts in unsigned steps of it */
    int morph = an_morph && vis && opw > 0 && !an_empty(was) && an_layer(slot) > 0;
    int same = w->vx == vx && w->vy == vy && w->vw == vw && w->vh == vh && w->x == x && w->y == y
            && w->mode == mode && w->pw == pw && w->ph == ph && w->cw == cw && w->ch == ch && w->skip == skip;
    int resized = w->pw != pw || w->ph != ph || w->cw != cw || w->ch != ch
               || w->vw != vw || w->vh != vh || w->vx != vx || w->vy != vy;
    w->vx = vx; w->vy = vy; w->vw = vw; w->vh = vh; w->x = x; w->y = y; w->mode = mode;
    w->pw = pw; w->ph = ph; w->cw = cw; w->ch = ch; w->skip = skip;
    w->padx = (pw - vw * cw) / 2; w->pady = (ph - vh * ch) / 2;
    w->cells = w->cells ? w->cells : shadow;
    if (same && (w->surf || !wm_is_on)) return;
    if (resized || !w->surf) {
        win_glyphs(w);
        if (wm_is_on && w->own && w->surf && !w->min) surf_keep(w, opw, oph);
        else {
            if (wm_is_on) surf_make(w);
            if (w->surf) surf_all(w, wm_painted[slot]);
        }
        if (w->surf) ;
        else for (int k = 0; k < VGA_CELLS_MAX; k++) wm_painted[slot][k] = 0xFFFF;
    }
    wm_rebuild();
    if (!vis) return;
    int nx0, ny0, nx1, ny1;
    win_frame(w, &nx0, &ny0, &nx1, &ny1);
    if (opw < 1) { if (w->ntab < 2) an = an_win(AN_OPEN, slot, 0, an_layer(slot) > 0); }
    else if (morph && omode != WM_FULL && an_win_ok(slot)) {
        an_rect_t f = an_frame(w), all = an_join(an_grow(was, omode == WM_FLOAT ? e : 0), an_grow(f, mode == WM_FLOAT ? e : 0));
        an = an_begin(AN_MORPH, slot, f, all, all);
        if (an) { an->old = an->from = was; an->osh = an_clip(an_grow(was, omode == WM_FLOAT ? e : 0)); an->r = mode == WM_FLOAT ? wm_radius() : 0; }
    } else an_moved(slot);
    if (ox1 > ox0 && (ox0 != nx0 || oy0 != ny0 || ox1 != nx1 || oy1 != ny1))
        vga_wm_repaint_rect(ox0 - e, oy0 - e, ox1 + e, oy1 + e);
    vga_wm_repaint_rect(nx0 - e, ny0 - e, nx1 + e, ny1 + e);
    if (an) an_go(an, an->kind == AN_MORPH ? 220 : 180);
}
void vga_wm_get(int slot, int *x, int *y, int *w, int *h)
{
    wm_win_t *v = &wm_w[slot < 0 || slot >= WM_SLOTS ? 0 : slot];
    if (x) *x = v->x;
    if (y) *y = v->y;
    if (w) *w = v->pw;
    if (h) *h = v->ph;
}
void vga_wm_rect(int slot, int *x, int *y, int *pw, int *ph){ vga_wm_get(slot, x, y, pw, ph); }
int  vga_wm_mode_of(int slot){ return vga_wm_is_open(slot) ? wm_w[slot].mode : -1; }
int  vga_wm_has_surface(int slot){ return vga_wm_is_open(slot) && wm_w[slot].surf != 0; }
/* v0.9.21.1: the app draws it in pixels. A window of text has a surface too. */
int  vga_wm_in_pixels(int slot){ return vga_wm_has_surface(slot) && wm_w[slot].own; }
int vga_wm_is_open(int slot){ return slot > 0 && slot < WM_SLOTS && wm_w[slot].on; }
int vga_wm_is_min(int slot) { return vga_wm_is_open(slot) && wm_w[slot].min; }

void vga_wm_move(int slot, int x, int y)
{
    if (!vga_wm_is_open(slot)) return;
    wm_win_t *w = &wm_w[slot];
    vga_wm_place(slot, w->vx, w->vy - w->skip, w->vw, w->vh + w->skip, w->skip, x, y, w->pw, w->ph,
                 w->cw, w->ch, w->mode);
}

static void z_top(int slot)
{
    int k = 0;
    for (int j = 0; j < wm_nz; j++) if (wm_z[j] != slot) wm_z[k++] = wm_z[j];
    wm_z[k++] = slot; wm_nz = k;
}
void vga_wm_minimize(int slot, int on)
{
    if (!vga_wm_is_open(slot) || wm_w[slot].min == (on ? 1 : 0)) return;
    int x0, y0, x1, y1, e = wm_shade_ext();
    wm_win_t *w = &wm_w[slot];
    an_t *an = 0;
    if (on) an = an_win(AN_CLOSE, slot, 1, an_layer(slot) > 0);
    w->min = on ? 1 : 0;
    if (!on) for (int k = 0; k < VGA_CELLS_MAX; k++) wm_painted[slot][k] = 0xFFFF;
    win_frame(w, &x0, &y0, &x1, &y1);
    wm_rebuild();
    if (!on && an_win_ok(slot)) {
        /* it comes to the front next: already now, or its last part would jump */
        z_top(slot); wm_rebuild();
        an = an_win(AN_OPEN, slot, 1, an_layer(slot) > 0);
    }
    vga_wm_repaint_rect(x0 - e, y0 - e, x1 + e, y1 + e);
    if (an) an_go(an, 220);
}

void vga_wm_raise(int slot)
{
    if (!vga_wm_is_open(slot)) return;
    if (wm_nz && wm_z[wm_nz - 1] == slot) return;
    z_top(slot);
    wm_rebuild();
    repaint_slot(slot);
}

/* Its title bar, and the outline that has the same colour. The outline was
   left out here: a window brought back from the taskbar kept a grey one. */
static void repaint_focus(int slot)
{
    const wm_win_t *w = &wm_w[slot];
    vga_wm_repaint_title(slot);
    if (!wm_is_on || !w->on || w->min || wm_solo_depth || !win_border(w)) return;
    int x0, y0, x1, y1, r = wm_radius() + 1;
    win_frame(w, &x0, &y0, &x1, &y1);
    vga_wm_repaint_rect(x0, w->y, x0 + 1, y1 - r);
    vga_wm_repaint_rect(x1 - 1, w->y, x1, y1 - r);
    vga_wm_repaint_rect(x0, y1 - r, x1, y1);
}

/* The task in front changed (kernel/task.c): its window comes up, and the
   two title bars change colour. */
void vga_wm_front(int slot)
{
    int old = wm_front, was = front_full();
    wm_front = slot;
    if (!wm_is_on || wm_quiet) return;
    if (was || front_full()) {       /* a whole-screen window came or went */
        if (vga_wm_is_open(slot)) {
            int k = 0;
            for (int j = 0; j < wm_nz; j++) if (wm_z[j] != slot) wm_z[k++] = wm_z[j];
            wm_z[k++] = slot; wm_nz = k;
        }
        wm_invalidate_all(); wm_rebuild(); vga_wm_repaint_all();
        return;
    }
    if (vga_wm_is_open(slot)) vga_wm_raise(slot);
    if (vga_wm_is_open(old) && old != slot) repaint_focus(old);
    if (vga_wm_is_open(slot)) repaint_focus(slot);
}
int vga_wm_front_slot(void){ return wm_quiet ? wm_quiet : wm_front; }
/* v0.9.20.2: a window behind comes forward for a moment only to draw itself
   (shell/snap.inc): `slot` goes on looking like the one in front. 0 ends it. */
void vga_wm_quiet(int slot){ wm_quiet = vga_wm_is_open(slot) ? slot : 0; }

void vga_wm_title(int slot, const char *title)
{
    if (!vga_wm_is_open(slot)) return;
    int n = 0;
    for (; title[n] && n < (int)sizeof wm_w[slot].title - 1; n++) wm_w[slot].title[n] = title[n];
    wm_w[slot].title[n] = 0;
    vga_wm_repaint_title(slot);
}
const char *vga_wm_title_of(int slot){ return vga_wm_is_open(slot) ? wm_w[slot].title : ""; }
int vga_wm_icon_of(int slot){ return vga_wm_is_open(slot) ? wm_w[slot].icon : wm_icon_find("_app"); }

/* ── v0.9.20.2: for snapping (include/wm.h) ─────────────────────────── */
void vga_wm_ghost(int slot, int x, int y, int w, int h)
{
    int was = wm_gh.on, a = wm_gh.x0, b = wm_gh.y0, c = wm_gh.x1, d = wm_gh.y1;
    if (!wm_is_on || !TO_MIR) { wm_gh.on = 0; return; }
    wm_gh.on = w > 0 && h > 0; wm_gh.slot = slot;
    wm_gh.x0 = x; wm_gh.y0 = y; wm_gh.x1 = x + w; wm_gh.y1 = y + h;
    wm_gh.r = wm_lite ? 0 : wm_radius();
    if (!wm_gh.on) { if (was) wm_show(a, b, c, d); return; }
    if (was) { x = a < x ? a : x; y = b < y ? b : y; if (wm_gh.x1 > c) c = wm_gh.x1; if (wm_gh.y1 > d) d = wm_gh.y1; }
    else { c = wm_gh.x1; d = wm_gh.y1; }
    wm_show(x, y, c, d);
}
void vga_wm_tile_edges(int slot, int mask){ if (vga_wm_is_open(slot)) wm_w[slot].edges = mask; }
int vga_wm_btn_at(int slot, int part, int *x0, int *y0, int *x1, int *y1)
{
    if (!vga_wm_is_open(slot)) return 0;
    wm_btn_rect(&wm_w[slot], part, x0, y0, x1, y1);
    return 1;
}
void vga_wm_thumb(int slot, int x, int y, int w, int h, uint32_t bg)
{
    if (!vga_wm_is_open(slot) || w < 1 || h < 1) return;
    const wm_win_t *v = &wm_w[slot];
    if (!v->surf || v->pw < 1 || v->ph < 1) { px_fill(x, y, w, h, bg); return; }
    /* four samples a pixel is enough to read as the window */
    for (int yy = 0; yy < h; yy++) {
        const uint32_t *r0 = v->surf + (uint32_t)(yy * v->ph / h) * (uint32_t)v->pw;
        const uint32_t *r1 = v->surf + (uint32_t)((yy * 2 + 1) * v->ph / (h * 2)) * (uint32_t)v->pw;
        for (int xx = 0; xx < w; xx++) {
            int a = xx * v->pw / w, b = (xx * 2 + 1) * v->pw / (w * 2);
            uint32_t p = r0[a], q = r0[b], s = r1[a], t = r1[b];
            wm_px(x + xx, y + yy,
                  ((((p & 0xFCFCFCu) >> 2) + ((q & 0xFCFCFCu) >> 2) + ((s & 0xFCFCFCu) >> 2) + ((t & 0xFCFCFCu) >> 2)) & 0xFFFFFFu));
        }
    }
}

void vga_wm_buttons(int slot, int hover, int down)
{
    if (!vga_wm_is_open(slot)) return;
    wm_win_t *w = &wm_w[slot];
    if (w->hover == hover && w->down == down) return;
    w->hover = hover; w->down = down;
    vga_wm_repaint_title(slot);
}

/* The current console takes the whole screen -- the sign-in screen, a
   screensaver, full screen, Alt+Tab -- until vga_wm_solo(0). */
void vga_wm_solo(int on)
{
    if (!wm_is_on) return;
    if (on) {
        if (wm_solo_depth++ == 0 || wm_solo_cells != shadow) {
            wm_solo_cells = shadow;
            for (int k = 0; k < VGA_CELLS_MAX; k++) wm_solo_painted[k] = 0xFFFF;
        }
    } else {
        if (wm_solo_depth == 0) return;
        if (--wm_solo_depth) return;
        wm_solo_cells = 0;
        wm_invalidate_all();
    }
    wm_rebuild();
    vga_wm_repaint_all();
}
int vga_wm_solo_on(void){ return wm_solo_depth > 0 || wm_stage_depth > 0 || front_full(); }
/* v0.9.21: something else has the whole screen, so nobody sees the window
   `slot`. Its own full screen, or its own stage, does not count. */
int vga_wm_covered(int slot)
{
    if (wm_stage_depth) return wm_stage_cells != shadow;       /* drawn over a solo console too */
    if (wm_solo_depth) return 1;
    return front_full() && wm_front != slot;
}

/* 1: the current console has the stage; pxui_begin() draws on it. 0: no
   pixels here or no memory -- the caller shows its text screen. The window
   manager is switched on for it when it is off (before the desktop). */
int vga_stage_begin(void)
{
    if (!fbc_active || !fbc_addr || fbc_w < 640u || fbc_h < 400u) return 0;
    if (wm_stage_depth) {
        if (wm_stage_cells != shadow) return 0;
        wm_stage_depth++;
        return 1;
    }
    uint32_t pg = (fbc_w * fbc_h * 4u + 4095u) / 4096u;
    wm_stage = (uint32_t *)pmm_alloc_big(pg);
    if (!wm_stage) return 0;
    wm_stage_pg = pg; wm_stage_cells = shadow;
    for (uint32_t k = 0; k < fbc_w * fbc_h; k++) wm_stage[k] = 0;
    wm_stage_was_on = wm_is_on;
    wm_stage_depth = 1;
    if (!wm_is_on) vga_wm_enable(1);
    else { wm_rebuild(); vga_wm_repaint_all(); }
    return 1;
}
void vga_stage_end(void)
{
    if (!wm_stage_depth || wm_stage_cells != shadow) return;
    if (--wm_stage_depth) return;
    wm_strip = 0;
    px_free(wm_stage, wm_stage_pg);
    wm_stage = 0; wm_stage_cells = 0;
    wm_invalidate_all();
    if (!wm_stage_was_on) { vga_wm_enable(0); return; }
    wm_rebuild();
    vga_wm_repaint_all();
}
int vga_stage_on(void){ return wm_stage_depth > 0 && wm_stage_cells == shadow; }
/* v0.9.19.7, the Classic look (shell/classicapps.c): an app that only
   draws in pixels gets the stage below a strip of `h` rows, which shows
   `cells` characters of the console's own font in the colours fg/bg. */
int vga_stage_strip(void){ return vga_stage_on() ? wm_strip : 0; }
void vga_stage_set_strip(const char *text, int n, const uint8_t *accent, uint32_t fg, uint32_t acc, uint32_t bg)
{
    if (!vga_stage_on()) return;
    int cw = (int)fbc_cwp, ch = (int)fbc_chp;
    wm_strip = ch;
    for (int y = 0; y < ch; y++) {
        uint32_t *row = wm_stage + (uint32_t)y * fbc_w;
        for (int x = 0; x < (int)fbc_w; x++) {
            int c = (x - (int)fbc_ox) / cw, on = 0;
            if (x >= (int)fbc_ox && c < n)
                on = font8x16[(uint32_t)(uint8_t)text[c] * FBC_CH + (uint32_t)(y * FBC_CH / ch)]
                     >> (7 - ((x - (int)fbc_ox) % cw) * 8 / cw) & 1;
            row[x] = on ? (accent[c] ? acc : fg) : bg;
        }
    }
    vga_wm_repaint_rect(0, 0, (int)fbc_w, ch);
}
/* The stage steps aside for the lock screen, and comes back as it was. */
void vga_stage_hide(int on)
{
    static int depth;
    if (on) {
        if (!vga_stage_on()) return;
        depth = wm_stage_depth; wm_stage_depth = 0;
        vga_wm_enable(0);
    } else if (depth) {
        wm_stage_depth = depth; depth = 0;
        vga_wm_enable(1);
    }
}
/* the wallpaper picture, the size of the screen, or 0 */
const uint32_t *vga_wall_pixels(void)
{
    return wm_wall && wm_wall_w == (int)fbc_w && wm_wall_h == (int)fbc_h ? wm_wall : 0;
}

/* A window that has the whole screen whenever it is in front: full
   screen, or an app on a grid with no room for a title bar (80x25). */
void vga_wm_full(int slot, int on)
{
    if (!vga_wm_is_open(slot) || wm_w[slot].full == (on ? 1 : 0)) return;
    wm_w[slot].full = on ? 1 : 0;
    if (!wm_is_on) return;
    wm_invalidate_all(); wm_rebuild(); vga_wm_repaint_all();
}

void vga_wm_set_bar(wm_paint_fn fn)
{
    wm_bar_fn = fn;
    wm_rebuild();
    if (wm_is_on) vga_wm_repaint_rect(0, (int)fbc_h - vga_wm_bar_h(), (int)fbc_w, (int)fbc_h);
}
void vga_wm_repaint_bar(void)
{
    if (wm_bar_fn) vga_wm_repaint_rect(0, (int)fbc_h - vga_wm_bar_h(), (int)fbc_w, (int)fbc_h);
}
void vga_wm_set_popup(int x, int y, int w, int h, wm_paint_fn fn)
{
    int e = wm_shade_ext();
    int ox = wm_pop_x, oy = wm_pop_y, ow = wm_pop_w, oh = wm_pop_h, had = wm_pop_fn != 0;
    an_t *an = 0;
    if (!had && fn) an = an_panel(AN_OPEN, x, y, w, h, wm_radius());
    else if (had && !fn) an = an_panel(AN_CLOSE, ox, oy, ow, oh, wm_radius());
    wm_pop_fn = fn; wm_pop_x = x; wm_pop_y = y; wm_pop_w = w; wm_pop_h = h;
    wm_rebuild();
    if (!wm_is_on) return;
    if (had && (!fn || ox != x || oy != y || ow != w || oh != h))
        vga_wm_repaint_rect(ox - e, oy - e, ox + ow + e, oy + oh + e);
    if (fn) vga_wm_repaint_rect(x - e, y - e, x + w + e, y + h + e);
    if (an) an_go(an, fn ? 200 : 120);
}
void vga_wm_repaint_popup(int x0, int y0, int x1, int y1)
{
    if (wm_pop_fn) vga_wm_repaint_rect(x0, y0, x1, y1);
}
void vga_wm_set_menu(int x, int y, int w, int h, wm_paint_fn fn)
{
    int e = wm_shade_ext();
    int ox = wm_menu_x, oy = wm_menu_y, ow = wm_menu_w, oh = wm_menu_h, had = wm_menu_fn != 0;
    an_t *an = 0;
    if (!had && fn) an = an_panel(AN_OPEN, x, y, w, h, wm_radius() / 2);
    else if (had && !fn) an = an_panel(AN_CLOSE, ox, oy, ow, oh, wm_radius() / 2);
    wm_menu_fn = fn; wm_menu_x = x; wm_menu_y = y; wm_menu_w = w; wm_menu_h = h;
    wm_rebuild();
    if (!wm_is_on) return;
    if (had && (!fn || ox != x || oy != y || ow != w || oh != h))
        vga_wm_repaint_rect(ox - e, oy - e, ox + ow + e, oy + oh + e);
    if (fn) vga_wm_repaint_rect(x - e, y - e, x + w + e, y + h + e);
    if (an) an_go(an, fn ? 130 : 90);
}

/* v0.9.9: the band around a floating window's outline that resizes it:
   the outline, and a few pixels outside it -- outside, so a click at the
   very edge of the app's content stays the app's. */
static int wm_grab(void){ int g = vga_wm_title_h() / 4; return g < 6 ? 6 : g; }
static int resize_part(const wm_win_t *w, int x, int y)
{
    int fx0, fy0, fx1, fy1, g = wm_grab(), k = g * 2;
    win_frame(w, &fx0, &fy0, &fx1, &fy1);
    if (x < fx0 - g || x >= fx1 + g || y < fy0 - g || y >= fy1 + g) return 0;
    int inx = x >= fx0 + 1 && x < fx1 - 1, iny = y >= fy0 + 1 && y < fy1 - 1;
    if (inx && iny) return 0;                     /* inside the outline */
    int n = y < fy0 + 1, s = y >= fy1 - 1, wv = x < fx0 + 1, e = x >= fx1 - 1;
    /* a corner is a little more than the band, along both edges */
    if (!n && !s) { n = (wv || e) && y < fy0 + k; s = (wv || e) && y >= fy1 - k; }
    if (!wv && !e) { wv = (n || s) && x < fx0 + k; e = (n || s) && x >= fx1 - k; }
    if (n && wv) return WMP_RS_NW;
    if (n && e)  return WMP_RS_NE;
    if (s && wv) return WMP_RS_SW;
    if (s && e)  return WMP_RS_SE;
    if (n) return WMP_RS_N;
    if (s) return WMP_RS_S;
    if (wv) return WMP_RS_W;
    if (e) return WMP_RS_E;
    return 0;
}

/* v0.9.20.2: a snapped window's inner edges, where it meets the window
   beside it: dragging one changes both */
static int tile_part(const wm_win_t *w, int x, int y)
{
    int fx0, fy0, fx1, fy1, g = 5, m = w->edges;
    if (!m) return 0;
    win_frame(w, &fx0, &fy0, &fx1, &fy1);
    if (x < fx0 - g || x >= fx1 + g || y < fy0 - g || y >= fy1 + g) return 0;
    int n = (m & WMT_N) && y < fy0 + 1, s = (m & WMT_S) && y >= fy1 - 2;
    int l = (m & WMT_W) && x < fx0 + 1, e = (m & WMT_E) && x >= fx1 - 2;
    if ((x < fx0 && !l) || (x >= fx1 && !e) || (y < fy0 && !n) || (y >= fy1 && !s)) return 0;
    if (n && l) return WMP_RS_NW;
    if (n && e) return WMP_RS_NE;
    if (s && l) return WMP_RS_SW;
    if (s && e) return WMP_RS_SE;
    return n ? WMP_RS_N : s ? WMP_RS_S : l ? WMP_RS_W : e ? WMP_RS_E : 0;
}

/* What is under a pixel: the slot whose CONTENT is there (0 the desktop),
   or -1 for the window manager's own -- a title bar, an edge, the taskbar,
   the popup -- with *part saying which. A floating window's resize band
   gives its slot and a WMP_RS_* part. */
int vga_wm_hit(int x, int y, int *slot, int *part)
{
    int s = 0, p = WMP_NONE;
    if (!wm_is_on || (wm_nL && wm_L[0].type == LT_SOLO)) { if (slot) *slot = wm_front; if (part) *part = WMP_CONTENT; return 1; }
    /* v0.9.9: the resize band, of the topmost window whose band it is --
       unless something above that window has the pixel */
    for (int j = wm_nL - 1; j > 0; j--) {
        const wm_layer_t *L = &wm_L[j];
        if (in_layer(L, x, y)) break;
        if (L->type != LT_WIN) continue;
        int md = wm_w[L->slot].mode;
        if (md != WM_FLOAT && md != WM_TILED) continue;
        int rp = md == WM_TILED ? tile_part(&wm_w[L->slot], x, y) : resize_part(&wm_w[L->slot], x, y);
        if (rp) { if (slot) *slot = L->slot; if (part) *part = rp; return 0; }
    }
    int i = wm_owner(x, y);
    const wm_layer_t *L = &wm_L[i];
    switch (L->type) {
    case LT_DESK: s = 0; p = WMP_CONTENT; break;
    case LT_BAR:  s = -1; p = WMP_BAR; break;
    case LT_MENU:
    case LT_POP:  s = -1; p = WMP_POPUP; break;
    case LT_WIN: {
        wm_win_t *w = &wm_w[L->slot];
        int cx0, cy0, cx1, cy1, bx0, by0, bx1, by1;
        s = L->slot;
        if (w->mode == WM_TILED) { int rp = tile_part(w, x, y); if (rp) { p = rp; break; } }
        win_content(w, &cx0, &cy0, &cx1, &cy1);
        if (x >= cx0 && x < cx1 && y >= cy0 && y < cy1) { p = WMP_CONTENT; break; }
        p = WMP_EDGE;
        if (w->mode == WM_FLOAT) { int rp = resize_part(w, x, y); if (rp) { p = rp; break; } }
        int tx0, ty0, tx1, ty1;
        win_title(w, &tx0, &ty0, &tx1, &ty1);
        if (y < ty1 && y >= ty0 && x >= tx0 && x < tx1) {
            p = WMP_TITLE;
            for (int q = WMP_MIN; q <= WMP_CLOSE; q++) {
                wm_btn_rect(w, q, &bx0, &by0, &bx1, &by1);
                if (x >= bx0 && x < bx1) p = q;
            }
        }
        break; }
    default: break;
    }
    if (slot) *slot = s;
    if (part) *part = p;
    return p == WMP_CONTENT;
}

/* v0.9.20.3: whose window is DRAWN at a pixel, resize bands aside: the
   band of the window in front lies over its neighbours. -1: no window. */
int vga_wm_owner(int x, int y)
{
    if (!wm_is_on) return -1;
    const wm_layer_t *L = &wm_L[wm_owner(x, y)];
    return L->type == LT_WIN ? L->slot : -1;
}

/* For the mouse driver: is (x,y) in the CURRENT console's own content,
   and which of its cells? -1 when the window manager does not place the
   current console (it is off, or this is the desktop's grid). The cell
   is the app's: counted from its viewport's top, the hidden header too. */
int vga_wm_cur_map(int x, int y, int *cx, int *cy)
{
    int solo = wm_nL && wm_L[0].type == LT_SOLO;
    if (!wm_is_on || solo || shadow == shadow_boot) {
        if (wm_is_on && !solo && shadow == shadow_boot) {
            int s, p; vga_wm_hit(x, y, &s, &p);
            return -2 + (s == 0 && p == WMP_CONTENT);      /* -2 outside, -1 inside */
        }
        return -1;
    }
    for (int k = 1; k < WM_SLOTS; k++) {
        wm_win_t *w = &wm_w[k];
        if (!w->on || w->cells != shadow) continue;
        int gx = w->x + w->padx, gy = w->y + w->pady;
        int lx = x >= gx ? (x - gx) / w->cw : -1, ly = y >= gy ? (y - gy) / w->ch : -1;
        int in = x >= gx && y >= gy && lx < w->vw && ly < w->vh && !w->min;
        if (in) { int s, p; vga_wm_hit(x, y, &s, &p); in = s == k && p == WMP_CONTENT; }
        if (lx < 0) lx = 0;
        if (ly < 0) ly = 0;
        if (lx > w->vw - 1) lx = w->vw - 1;
        if (ly > w->vh - 1) ly = w->vh - 1;
        *cx = lx; *cy = ly + w->skip;
        return in;
    }
    return 0;      /* a console with no window: nothing of it is on the screen */
}

/* For the mouse driver: does a press at (x,y) belong to the app in front
   (1), or to the window manager (0)? */
int vga_wm_click_is_app(int x, int y)
{
    int s, p;
    if (wm_is_on && wm_strip && wm_menu_fn) return 0;      /* v0.9.19.7: a menu on the stage */
    if (!wm_is_on || (wm_nL && wm_L[0].type == LT_SOLO)) return 1;
    /* v0.9.18.8: while a menu or a panel is up (Start, a flyout, a
       right-click menu), every press is its: it is running its own loop,
       and a click on the desktop or on a window was handed to an app that
       was not reading -- so the menu stayed open (Kyan, 20 Dec: "when
       right clicking the menu keeps open"). The menu closes on it, and a
       right-click is handed on from there (mouse_repost_at). */
    if (wm_pop_fn || wm_menu_fn) return 0;
    vga_wm_hit(x, y, &s, &p);
    return p == WMP_CONTENT && s == wm_front;
}

/* v0.9.9: the primitives straight onto the screen, with no layers -- the
   boot splash draws in pixels before there is a desktop. Off restores
   the clip the window manager painted with. */
void vga_px_direct(int on)
{
    static int sx0, sy0, sx1, sy1, sf;
    if (!fbc_active || !fbc_addr) return;
    if (on == 1) {
        sx0 = wm_cx0; sy0 = wm_cy0; sx1 = wm_cx1; sy1 = wm_cy1; sf = wm_fast;
        clip_set(0, 0, (int)fbc_w, (int)fbc_h);
        wm_fast = 1; wm_direct = 1;
    } else {
        wm_direct = 0;
        wm_cx0 = sx0; wm_cy0 = sy0; wm_cx1 = sx1; wm_cy1 = sy1; wm_fast = sf;
        if (on == 0) return;
        /* 2: done with the pixels -- the cells take the screen back, every
           one painted again, the margin cleared */
        fbc_forget();
        if (!wm_is_on) fbc_clear_margin();
    }
}

/* v0.9.9: what is on the screen at a pixel (0 off it) -- the boot splash
   asks whether its wordmark is still there */
uint32_t vga_px_read(int x, int y)
{
    if (!fbc_active || !fbc_addr || x < 0 || y < 0 || x >= (int)fbc_w || y >= (int)fbc_h) return 0;
    return fbc_addr[(uint32_t)y * fbc_pitch + (uint32_t)x] & 0xFFFFFFu;
}

/* v0.9.10: the screen's own pixels, for a screenshot. Reading the
   framebuffer is slow (it is write-combining memory, made for writes):
   copy it once, then work on the copy. */
uint32_t *vga_fb_pixels(int *w, int *h, int *pitch)
{
    if (!fbc_active || !fbc_addr) return 0;
    if (w) *w = (int)fbc_w;
    if (h) *h = (int)fbc_h;
    if (pitch) *pitch = (int)fbc_pitch;
    return fbc_addr;
}


/* ── v0.9.10: canvases, and windows an app draws in pixels ─────────────
   px_canvas_begin(buf, w, h): px_fill/px_round/px_text/px_icon/px_line
   draw into buf (w x h, 0x00RRGGBB) until px_canvas_end(). Not nested. */
static int cv_sx0, cv_sy0, cv_sx1, cv_sy1, cv_sf;
void px_canvas_begin(uint32_t *buf, int w, int h)
{
    /* v0.9.11: the screen's clip is saved only when no canvas is active.
       Begin twice and the second save stored the CANVAS's clip as "the
       screen's", and the end after it put that back on the screen --
       with wm_fast 1, which skips asking whose pixel is whose. On the HP
       (1 Dec) the Updates app's dialog did that: pointer copies and grey
       blocks over the whole desktop. */
    if (!wm_cv) {
        cv_sx0 = wm_cx0; cv_sy0 = wm_cy0; cv_sx1 = wm_cx1; cv_sy1 = wm_cy1; cv_sf = wm_fast;
    }
    wm_cv = buf; wm_cvw = w; wm_cvh = h;
    wm_cx0 = 0; wm_cy0 = 0; wm_cx1 = w; wm_cy1 = h; wm_fast = 1;
}
int px_canvas_active(void) { return wm_cv != 0; }
/* v0.9.15.1: draw only inside part of the canvas (a list that scrolls) */
void px_canvas_clip(int x0, int y0, int x1, int y1)
{
    if (!wm_cv) return;
    wm_cx0 = x0 < 0 ? 0 : x0; wm_cy0 = y0 < 0 ? 0 : y0;
    wm_cx1 = x1 > wm_cvw ? wm_cvw : x1; wm_cy1 = y1 > wm_cvh ? wm_cvh : y1;
}
void px_canvas_end(void)
{
    if (!wm_cv) return;          /* v0.9.11: an end without a begin restores nothing */
    wm_cv = 0;
    wm_cx0 = cv_sx0; wm_cy0 = cv_sy0; wm_cx1 = cv_sx1; wm_cy1 = cv_sy1; wm_fast = cv_sf;
}

/* The current task's window as a canvas: its surface, the size of its
   content. From now on the window shows only what the app draws. 0 when
   the current console has no window or no memory for its pixels. */
uint32_t *vga_wm_canvas(int *w, int *h)
{
    if (wm_stage_depth && wm_stage_cells == shadow) {
        if (w) *w = (int)fbc_w;
        if (h) *h = (int)fbc_h - wm_strip;
        return wm_stage + (uint32_t)wm_strip * fbc_w;
    }
    for (int k = 1; k < WM_SLOTS; k++) {
        wm_win_t *v = &wm_w[k];
        if (!v->on || v->cells != shadow) continue;
        if (!v->own) {
            v->own = 1;
            if (!v->surf) surf_make(v);
            if (v->surf) surf_all(v, wm_painted[k]);
        }
        if (!v->surf) return 0;
        if (v->stale) { v->stale = 0; surf_all(v, wm_painted[k]); }     /* it draws itself anew */
        if (w) *w = v->pw;
        if (h) *h = v->ph;
        return v->surf;
    }
    return 0;
}
/* v0.9.21.2: and back. The current task's window shows its cells again: the
   Terminal says so after every command, since one that draws in pixels can
   have run in it. Nothing if it is a window of text already. */
void vga_wm_text(void)
{
    if (wm_stage_depth && wm_stage_cells == shadow) return;
    for (int k = 1; k < WM_SLOTS; k++) {
        wm_win_t *v = &wm_w[k];
        if (!v->on || v->cells != shadow || !v->own) continue;
        v->own = 0; v->stale = 0;
        surf_all(v, wm_painted[k]);
        if (!v->min) vga_wm_repaint_rect(v->x, v->y, v->x + v->pw, v->y + v->ph);
    }
}
/* What the app drew in (x,y,w,h) of its canvas, onto the screen. */
void vga_wm_present(int x, int y, int w, int h)
{
    if (wm_stage_depth && wm_stage_cells == shadow) {
        vga_wm_repaint_rect(x, y + wm_strip, x + w, y + wm_strip + h);
        return;
    }
    for (int k = 1; k < WM_SLOTS; k++) {
        wm_win_t *v = &wm_w[k];
        if (!v->on || v->cells != shadow || !v->surf) continue;
        int i = -1;
        for (int j = 0; j < wm_nL; j++) if (wm_L[j].type == LT_WIN && wm_L[j].slot == k) { i = j; break; }
        if (i < 0 || v->min || !wm_is_on) return;
        if (x < 0) { w += x; x = 0; }
        if (y < 0) { h += y; y = 0; }
        if (x + w > v->pw) w = v->pw - x;
        if (y + h > v->ph) h = v->ph - y;
        if (w <= 0 || h <= 0) return;
        stat_in();
        clip_set(v->x + x, v->y + y, v->x + x + w, v->y + y + h);
        /* the longest run of rows with nothing on top (a menu, the taskbar's
           shadow) goes all at once; what is above and below it, piece by piece */
        int cx0 = wm_cx0, cy0 = wm_cy0, cx1 = wm_cx1, cy1 = wm_cy1, a = cy0, b = cy0;
        for (int y0 = cy0, y1 = cy0; y1 < cy1; ) {
            int e = y1 + 32 < cy1 ? y1 + 32 : cy1;
            if (clear_above(i, cx0, y1, cx1, e)) { y1 = e; if (y1 - y0 > b - a) { a = y0; b = y1; } }
            else y0 = y1 = e;
        }
        if (wm_many(i, v->surf, v->x, v->y, v->pw, cx0, a, cx1, b)) wm_stat_px += (uint32_t)((cx1 - cx0) * (b - a));
        else a = b = cy0;
        if (a > cy0) { clip_set(cx0, cy0, cx1, a); blit_surf(i, v); wm_show(cx0, cy0, cx1, a); }
        if (b < cy1) { clip_set(cx0, b, cx1, cy1); blit_surf(i, v); wm_show(cx0, b, cx1, cy1); }
        stat_out();
        vga_wm_anim_step();
        return;
    }
}

/* ── v0.9.10: BEST PERFORMANCE ─────────────────────────────────────────
   Settings -> Display. No shadows (every move repaints only the window's
   own rectangle), square corners (no edge pixel asks whether it is in a
   curve), no wallpaper picture. For old PCs: everything else the same. */
void vga_wm_set_lite(int on)
{
    wm_lite = on ? 1 : 0;
    wm_rebuild();
    if (wm_is_on) vga_wm_repaint_all();
}
int vga_wm_lite(void){ return wm_lite; }

/* ── v0.9.10: A PICTURE AS THE WALLPAPER ───────────────────────────────
   The picture, scaled once to cover the whole screen (cut at the sides or
   top and bottom, never stretched), kept: the desktop's background pixels
   come from it instead of the theme's gradient. Its own memory, freed
   when it is taken off. */
/* v0.9.19.4: the wallpaper's own memory, the size of the screen, made once
   and kept. A new wallpaper is drawn into it. Asking for 4 MB again for
   each one failed on a small PC after a while, and Light mode's wallpaper
   stayed behind the dark desktop. */
uint32_t *vga_wm_wall_buf(void)
{
    uint32_t WW = fbc_w, HH = fbc_h, pg = (WW * HH * 4u + 4095u) / 4096u;
    if (!fbc_active) return 0;
    if (wm_wall && wm_wall_pg != pg) { pmm_free_big(wm_wall, wm_wall_pg); wm_wall = 0; }
    if (!wm_wall) wm_wall = (uint32_t *)pmm_alloc_big(pg);
    if (!wm_wall) { wm_wall_pg = 0; return 0; }
    wm_wall_pg = pg; wm_wall_w = (int)WW; wm_wall_h = (int)HH;
    return wm_wall;
}
void vga_wm_wall_drawn(void)
{
    fbc_forget();
    if (wm_is_on) { wm_invalidate_all(); vga_wm_repaint_all(); }
}
int vga_wm_set_wallpaper(const uint32_t *img, int iw, int ih)
{
    if (!img || iw <= 0 || ih <= 0 || !fbc_active) {
        if (wm_wall) { pmm_free_big(wm_wall, wm_wall_pg); wm_wall = 0; wm_wall_pg = 0; }
    } else {
        uint32_t WW = fbc_w, HH = fbc_h;
        if (!vga_wm_wall_buf()) return -1;
        /* cover: the scale that fills both, the middle of the picture */
        uint64_t sx = (uint64_t)iw * 65536u / WW, sy = (uint64_t)ih * 65536u / HH, k = sx < sy ? sx : sy;
        uint64_t ox = ((uint64_t)iw * 65536u - k * WW) / 2u, oy = ((uint64_t)ih * 65536u - k * HH) / 2u;
        for (uint32_t y = 0; y < HH; y++) {
            uint64_t fy = oy + k * y + k / 2u;
            uint32_t iy = (uint32_t)(fy >> 16); if (iy >= (uint32_t)ih) iy = (uint32_t)ih - 1;
            /* a 2x2 average where the picture is shrunk -- no shimmer */
            uint32_t iy2 = k > 65536u && iy + 1 < (uint32_t)ih ? iy + 1 : iy;
            for (uint32_t x = 0; x < WW; x++) {
                uint64_t fx = ox + k * x + k / 2u;
                uint32_t ix = (uint32_t)(fx >> 16); if (ix >= (uint32_t)iw) ix = (uint32_t)iw - 1;
                uint32_t ix2 = k > 65536u && ix + 1 < (uint32_t)iw ? ix + 1 : ix;
                uint32_t a = img[iy * (uint32_t)iw + ix], b = img[iy * (uint32_t)iw + ix2],
                         c = img[iy2 * (uint32_t)iw + ix], d = img[iy2 * (uint32_t)iw + ix2];
                uint32_t r = (((a >> 16) & 255) + ((b >> 16) & 255) + ((c >> 16) & 255) + ((d >> 16) & 255) + 2) / 4;
                uint32_t g = (((a >> 8) & 255) + ((b >> 8) & 255) + ((c >> 8) & 255) + ((d >> 8) & 255) + 2) / 4;
                uint32_t bl = ((a & 255) + (b & 255) + (c & 255) + (d & 255) + 2) / 4;
                wm_wall[y * WW + x] = (r << 16) | (g << 8) | bl;
            }
        }
    }
    vga_wm_wall_drawn();
    return 0;
}
int vga_wm_has_wallpaper(void){ return wm_wall != 0; }

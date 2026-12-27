/* shell/pxui.c -- the pixel building blocks (v0.9.10).
 *
 * The roadmap's 0.9.10: "pixel buttons, toggles, checkboxes, lists,
 * scrollbars, text fields, dialogs, menus, tooltips, progress bars; theme
 * colours; High Contrast". The apps rebuilt in 0.9.11-0.9.14 are made of
 * these, and they stop zooming then: a pixel app's window is its own
 * canvas (drivers/wm_core.inc vga_wm_canvas) of whatever size the window
 * is, and it lays itself out for it.
 *
 * IMMEDIATE MODE. There is no tree of widgets to keep in step with the
 * app's state: each frame the app calls pxui_button(r, "Open", ...) and
 * the call draws the button and says whether this frame's click was on
 * it. The app's own variables are the state (a list's selection, a
 * toggle's on/off). The Images app (shell/images.c) is the first user.
 *
 * Colours come from the theme's palette, so every theme -- High Contrast
 * included -- gives controls in its own colours; High Contrast also
 * gets 2-pixel outlines and no shading.
 */
#include "../include/pxui.h"
#include "../include/wm.h"
#include "../include/vga.h"
#include "../include/keys.h"
#include "../include/uimouse.h"
#include "../include/pit.h"
#include "../include/string.h"

extern int  task_current(void);
extern int  task_ready(void) __attribute__((weak));
extern int  task_front(void) __attribute__((weak));
extern int  keyboard_getchar(void);
extern void mouse_get_px(int *x, int *y);
extern int  mouse_buttons_raw(void);
extern void kpoll_sleep_ms(uint32_t ms);
extern int  kbd_shift(void);

#ifndef RING3_APP
static uint32_t *g_cv; static int g_w, g_h;
#endif

/* ── colours ── */
static uint32_t lift(uint32_t c, int amt)     /* toward white (amt>0) or black */
{
    int r = (int)((c >> 16) & 255), g = (int)((c >> 8) & 255), b = (int)(c & 255);
    if (amt > 0) { r += (255 - r) * amt / 255; g += (255 - g) * amt / 255; b += (255 - b) * amt / 255; }
    else { r = r * (255 + amt) / 255; g = g * (255 + amt) / 255; b = b * (255 + amt) / 255; }
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}
static int luma(uint32_t c){ return (int)(((c >> 16) & 255) * 3 + ((c >> 8) & 255) * 6 + (c & 255)) / 10; }

/* RING3_APP: the controls below are also built into the built-in apps in ring
   3 (ring3/builtin.c), which have the window, the input and the theme from
   the kernel, that is from here. */
#ifndef RING3_APP
static pxui_theme_t g_th;
const pxui_theme_t *pxui_theme(void)
{
    pxui_theme_t *t = &g_th;
    uint32_t p0 = vga_palette_rgb(0), p15 = vga_palette_rgb(15);
    t->hc = (p0 & 0xFFFFFF) == 0 && (p15 & 0xFFFFFF) == 0xFFFFFF && luma(vga_palette_rgb(8)) > 160;
    t->bg = wm_rgb(WMC_PANEL);
    if (luma(t->bg) > 200 && !t->hc) t->bg = lift(t->bg, -12);
    t->text = wm_rgb(WMC_TEXT);
    t->muted = wm_rgb(WMC_TEXT_OFF);
    t->accent = wm_rgb(WMC_TITLE);
    /* v0.9.19.5: Studio's title colour is a navy that is hard to tell from
       the background: buttons and the chosen row then get the colour the
       Start menu uses */
    { int d = luma(t->accent) - luma(t->bg); if (d < 0) d = -d; if (d < 45) t->accent = wm_rgb(WMC_ACCENT); }
    if (luma(t->accent) < 40 || t->hc) t->accent = vga_palette_rgb(14);       /* HC: yellow */
    t->on_accent = luma(t->accent) > 150 ? 0x101010u : 0xffffffu;
    t->panel = luma(t->bg) > 128 ? lift(t->bg, -14) : lift(t->bg, 14);
    t->raised = luma(t->bg) > 128 ? lift(t->bg, -26) : lift(t->bg, 30);
    t->field = luma(t->bg) > 128 ? 0xffffffu : lift(t->bg, -20);
    t->border = t->hc ? p15 : (luma(t->bg) > 128 ? lift(t->bg, -60) : lift(t->bg, 55));
    t->sel = t->accent; t->sel_text = t->on_accent;
    t->danger = vga_palette_rgb(4);
    if (t->hc) { t->bg = 0; t->panel = 0; t->raised = 0; t->field = 0; t->text = 0xffffffu; t->muted = 0xffffffu; }
    t->px = vga_wm_font_px();
    if (t->px < 13) t->px = 13;
    t->rad = t->hc ? 0 : t->px / 3;
    return t;
}

/* ── the canvas ── */
extern int boot_is_classic(void) __attribute__((weak));
extern int chrome_is_pixel(void) __attribute__((weak));
extern int chrome_on(void) __attribute__((weak));
int pxui_begin(void)
{
    /* v0.9.19.3: the Classic look -- an app whose window was not opened
       for pixels runs its text version, whatever it has in pixels */
    if (!vga_stage_on() && boot_is_classic && boot_is_classic() && chrome_on && chrome_is_pixel && chrome_on() && !chrome_is_pixel()) return 0;
    g_cv = vga_wm_canvas(&g_w, &g_h);
    if (!g_cv) return 0;
    pxui_theme();
    px_canvas_begin(g_cv, g_w, g_h);
    return 1;
}
int  pxui_w(void){ return g_w; }
int  pxui_h(void){ return g_h; }
void pxui_end(void){ px_canvas_end(); }
/* v0.9.11: present keeps the canvas as it was -- it used to begin one
   whether or not one had been begun */
static void put(int x, int y, int w, int h){ int a = px_canvas_active(); px_canvas_end(); vga_wm_present(x, y, w, h); if (a) px_canvas_begin(g_cv, g_w, g_h); }
/* v0.9.21: "Saved as ...", "Not enough memory": toast_push() draws a row of
   text, and under an app that draws in pixels nobody ever saw it. Here it is
   a pill over the window, for each task its own, laid over the picture only
   while that is copied to the screen: the app's canvas stays as it drew it. */
static int slot_here(void);
static void hov_end(void);
extern void *kmalloc(uint32_t);
extern void kfree(void *);
#define TOAST_TICKS 300u
static struct { char s[128]; uint8_t kind, on; uint32_t until; } g_toast[8];
static prect_t toast_box(int me)
{
    int h = px_text_h(g_th.px, 0) + 18, w = px_text_w(g_toast[me].s, g_th.px, 0) + 52;
    if (w > g_w - 24) w = g_w - 24;
    prect_t r = { (g_w - w) / 2, g_h - h - 92, w, h };
    if (r.y < 8) r.y = 8;
    return r;
}
static void present(prect_t r)
{
    int me = slot_here();
    hov_end();
    /* v0.9.21.1: its time is up, and whoever draws all the time must not go
       on drawing it. All of it: r may be only a part of the pill. */
    if (g_toast[me].on && (int32_t)(get_ticks() - g_toast[me].until) >= 0) {
        g_toast[me].on = 0;
        r.x = r.y = 0; r.w = g_w; r.h = g_h;
    }
    if (!g_toast[me].on || !g_cv) { put(r.x, r.y, r.w, r.h); return; }
    prect_t b = toast_box(me);
    if (r.x >= b.x + b.w || r.y >= b.y + b.h || b.x >= r.x + r.w || b.y >= r.y + r.h) { put(r.x, r.y, r.w, r.h); return; }
    uint32_t *keep = b.w > 40 && b.y + b.h <= g_h ? (uint32_t *)kmalloc((uint32_t)b.w * (uint32_t)b.h * 4u) : 0;
    if (!keep) { put(r.x, r.y, r.w, r.h); return; }
    static const uint32_t dot[4] = { 0x4C9DFF, 0x34C759, 0xFFB020, 0xFF5050 };
    uint32_t bg = 0x23262D, at = g_cv[(size_t)(b.y + b.h / 2) * (size_t)g_w + b.x];
    int a = px_canvas_active();
    for (int y = 0; y < b.h; y++) memcpy(keep + (size_t)y * (size_t)b.w, g_cv + (size_t)(b.y + y) * (size_t)g_w + b.x, (size_t)b.w * 4u);
    if (!a) px_canvas_begin(g_cv, g_w, g_h);
    px_round(b.x, b.y, b.w, b.h, b.h / 2, 0x4A4F5A, at);
    px_round(b.x + 1, b.y + 1, b.w - 2, b.h - 2, b.h / 2 - 1, bg, 0x4A4F5A);
    px_round(b.x + 16, b.y + b.h / 2 - 5, 10, 10, 5, dot[g_toast[me].kind & 3], bg);
    px_text(b.x + 34, b.y + 9, g_toast[me].s, g_th.px, 0, 0xF4F6FA, bg, b.w - 50);
    if (!a) px_canvas_end();
    put(r.x, r.y, r.w, r.h);
    for (int y = 0; y < b.h; y++) memcpy(g_cv + (size_t)(b.y + y) * (size_t)g_w + b.x, keep + (size_t)y * (size_t)b.w, (size_t)b.w * 4u);
    kfree(keep);
}
void pxui_present(void){ prect_t r = { 0, 0, g_w, g_h }; present(r); }
void pxui_present_rect(prect_t r){ present(r); }
/* 1: shown here. 0: this task has no pixel window (shell/toast.c goes on) */
int pxui_toast(int kind, const char *s)
{
    int me = slot_here(), a = px_canvas_active();
    /* v0.9.21.1: not under a text app. Asking for its canvas makes a window one
       of pixels for good: F11 in the Terminal left an empty window with
       "Full screen -- F11 ..." in it, and nothing to take that away. */
    if (!me || !(vga_wm_in_pixels(me) || (vga_wm_has_surface(me) && vga_stage_on()))) return 0;
    if (!a) { if (!pxui_begin()) return 0; px_canvas_end(); }
    strncpy(g_toast[me].s, s, sizeof g_toast[me].s - 1); g_toast[me].s[sizeof g_toast[me].s - 1] = 0;
    g_toast[me].kind = (uint8_t)kind; g_toast[me].on = 1; g_toast[me].until = get_ticks() + TOAST_TICKS;
    pxui_present();
    return 1;
}
/* before the app's next look at the keys: the pill goes when its time is up */
static void toast_over(void)
{
    int me = slot_here();
    if (!g_toast[me].on || (int32_t)(get_ticks() - g_toast[me].until) < 0) return;
    g_toast[me].on = 0;
    g_cv = vga_wm_canvas(&g_w, &g_h);
    if (g_cv) pxui_present();
}

/* ── input ── */
extern void mouse_press_px(int *x, int *y);
/* v0.9.20.3: one for each task. An app at work behind the one in front
   polls too, and with one state for all it saw the button come up first:
   the app in front never heard of it, and its button did nothing. */
static struct { int was_down, was_right, last_mx, last_my, again, redraw, wheel; uint32_t last_poll, seen, down_seq; } g_p[8];
static int slot_here(void);
extern void mouse_take_left(int *down, int *edge, uint32_t *seq, uint32_t *dbl);
/* v0.9.20.4: for each task too. An app that goes on behind the front (Discord)
   must not eat the wheel of the one in front, nor lose its own when that one
   closes. And while it is taken, the layer in keyboard_getchar() leaves it
   alone: a notch between the two reads came out as the Up key. */
void pxui_take_wheel(int on){ g_p[slot_here()].wheel = on; }
void pxui_poll(pxui_in_t *in)
{
    int sx, sy, x, y, w, h, s, part, me = slot_here();
    memset(in, 0, sizeof *in);
    /* v0.9.21.1: here, not only in pxui_wait(). A game never waits, so nothing
       took its "Full screen -- F11 ..." down again (Kyan, 25 Dec). */
    toast_over();
    if (g_p[me].wheel && (!task_ready || !task_ready() || !task_front || task_front() == task_current())) { extern int mouse_get_wheel(void); in->wheel = mouse_get_wheel(); }
    /* v0.9.20.3: the layer that makes keys out of clicks for the text apps
       (shell/uimouse.c) runs inside keyboard_getchar() and took every press
       before it got here. It only showed in an app that draws slowly: a
       click that was over before the next look was gone. */
    {
        int um = um_mode();
        int off = UM_ZONES | UM_HINTS | UM_RIGHT | (g_p[me].wheel ? UM_WHEEL : 0);
        if (um & off) um_set_mode(um & ~off);
        in->key = keyboard_getchar();
        um_set_mode(um);
    }
    if (in->key == '\t') in->focus_next = kbd_shift() ? -1 : 1;
    mouse_get_px(&sx, &sy);
    if (vga_stage_on()) { x = 0; y = vga_stage_strip(); }
    else vga_wm_rect(task_current(), &x, &y, &w, &h);
    in->mx = sx - x; in->my = sy - y;
    vga_wm_hit(sx, sy, &s, &part);
    in->in = (s == task_current() || vga_stage_on()) && part == WMP_CONTENT && in->my >= 0;
    /* v0.9.15.4: a whole click between two polls. The button is read as
       it is NOW, so a click that went down and up while the app was busy
       (drawing, fetching a picture) was never seen -- Kyan's first click
       on Discord's profile panel did nothing. The driver latches every
       press; take it here. One older than 5 s is one nobody was polling
       for -- left from before this app -- and is dropped rather than
       turned into a click wherever the pointer is.
       v0.9.19.6: the driver counts the presses and says which made a
       double click. Two presses between two polls come out as two: the
       second waits in `again` for the next poll. */
    {
        uint32_t now = get_ticks(), seq, dbl;
        int down, edge;
        mouse_take_left(&down, &edge, &seq, &dbl);
        if (now - g_p[me].last_poll > 500u) { edge = 0; g_p[me].again = 0; if (!down) g_p[me].seen = seq; }
        g_p[me].last_poll = now;
        in->down = down;
        /* the press this app saw go down, not a later one somewhere else */
        in->released = !down && g_p[me].was_down && g_p[me].down_seq == seq;
        g_p[me].down_seq = seq;
        if (in->in && seq != g_p[me].seen && (edge || (down && !g_p[me].was_down))) {
            in->pressed = 1;
            if (dbl == seq) { if (seq - g_p[me].seen >= 2u) g_p[me].again = 1; else in->dbl = 1; }
            g_p[me].seen = seq;
            if (!down) {
                in->released = 1;
                /* the whole click is behind us: it was where it went down,
                   not where the pointer has gone since */
                mouse_press_px(&sx, &sy);
                in->mx = sx - x; in->my = sy - y;
            }
        } else if (g_p[me].again) {
            g_p[me].again = 0;
            if (in->in) { in->pressed = in->dbl = 1; if (!down) in->released = 1; }
        }
    }
    {
        int r = (mouse_buttons_raw() & 2) != 0;
        in->right = r && !g_p[me].was_right && in->in;
        g_p[me].was_right = r;
    }
    g_p[me].was_down = in->down;
}
/* v0.9.19.7: draw once more although nobody touched anything: something
   else gave the app in task slot `s` new work (a file to open). */
extern int task_current(void) __attribute__((weak));
static int g_wake = -1;
void pxui_wake(int s) { g_wake = s; }
/* v0.9.20.2: include/bgjob.h */
extern uint32_t bg_seq(void) __attribute__((weak));
static struct { uint8_t on; uint32_t seq, at; } g_watch[8];
#else
static int slot_here(void) { return 0; }
#endif
#ifndef RING3_APP
static int slot_here(void) { int s = task_current ? task_current() : 0; return s > 0 && s < 8 ? s : 0; }
void pxui_watch_jobs(int on) { int s = slot_here(); g_watch[s].on = (uint8_t)(on != 0); if (bg_seq) g_watch[s].seq = bg_seq(); }
static int job_news(void)
{
    int s = slot_here();
    if (!g_watch[s].on || !bg_seq || g_watch[s].seq == bg_seq() || get_ticks() - g_watch[s].at < 25u) return 0;
    g_watch[s].seq = bg_seq(); g_watch[s].at = get_ticks();
    return 1;
}
#endif
/* ── v0.9.21.1: what the pointer changes ──────────────────────────────
   Every move of the pointer used to draw the whole window again, and most
   moves change nothing in it. An app whose looks follow the pointer only
   through pxui_hit() says so in each frame (pxui_hover_hits()); the
   answers pxui_hit() gave in that frame are kept, and pxui_wait() comes
   back for a move only when one of them would be another now. A frame ends
   with pxui_present(); one that asked more than HOV_MAX times is drawn
   again at every move, as before. */
#define HOV_MAX 96
static struct { prect_t r[HOV_MAX]; uint8_t was[HOV_MAX], only, done; int n; } g_hov[8];
static int hov_slot(void)
{
    int me = slot_here();
    if (g_hov[me].done) { g_hov[me].done = 0; g_hov[me].only = 0; g_hov[me].n = 0; }
    return me;
}
static void hov_end(void) { g_hov[slot_here()].done = 1; }
void pxui_hover_hits(void) { g_hov[hov_slot()].only = 1; }
#ifndef RING3_APP
/* an app in ring 3 begins: it keeps its own */
void pxui_hover_none(void) { int me = slot_here(); g_hov[me].only = 0; g_hov[me].done = 0; g_hov[me].n = 0; }
#endif
static int over(prect_t r, const pxui_in_t *in)
{
    return in && in->in && in->mx >= r.x && in->my >= r.y && in->mx < r.x + r.w && in->my < r.y + r.h;
}
int pxui_hit(prect_t r, const pxui_in_t *in)
{
    int me = hov_slot(), h = over(r, in);
    if (g_hov[me].n < HOV_MAX) { g_hov[me].r[g_hov[me].n] = r; g_hov[me].was[g_hov[me].n] = (uint8_t)h; }
    if (g_hov[me].n <= HOV_MAX) g_hov[me].n++;
    return h;
}
/* 1: the window would look different with the pointer where it is now */
static int hover_news(int me, const pxui_in_t *in)
{
    if (!g_hov[me].only || g_hov[me].n > HOV_MAX)
        return in->in && (in->mx != g_p[me].last_mx || in->my != g_p[me].last_my);
    for (int i = 0; i < g_hov[me].n; i++) if (over(g_hov[me].r[i], in) != g_hov[me].was[i]) return 1;
    return 0;
}
int pxui_hover_news(const pxui_in_t *in) { return hover_news(slot_here(), in); }
#ifndef RING3_APP
/* until: in ticks, with `out`, which says whether the time was up */
static int wait_core(pxui_in_t *in, uint32_t until, int *out)
{
    /* v0.9.11: never wait with a canvas active. While this waits the
       kernel draws the pointer and repaints windows, and with the canvas
       on, all of that went into this app's buffer instead of the screen. */
    int a = px_canvas_active(), me = slot_here();
    px_canvas_end();
    /* v0.9.19.1: one more frame right after a click, key or wheel. Apps
       handle input while they draw, so whatever a click changed (the
       selected file, a toggle) was drawn only on the NEXT frame -- and
       that waited for the pointer to move. Return at once instead. */
    if (g_p[me].redraw) {
        g_p[me].redraw = 0;
        pxui_poll(in);
        g_p[me].last_mx = in->mx; g_p[me].last_my = in->my;
        if (a) px_canvas_begin(g_cv, g_w, g_h);
        return in->key;
    }
    for (;;) {
        pxui_poll(in);
        if (g_wake >= 0 && task_current && g_wake == task_current()) { g_wake = -1; break; }
        if (job_news()) { in->bg = 1; break; }
        if (in->key >= 0 || in->pressed || in->released || in->wheel || in->right || (in->down && (in->mx != g_p[me].last_mx || in->my != g_p[me].last_my))) break;
        if (hover_news(me, in)) break;
        if (out && (int32_t)(get_ticks() - until) >= 0) { *out = 1; break; }
        kpoll_sleep_ms(8);
    }
    g_p[me].last_mx = in->mx; g_p[me].last_my = in->my;
    g_p[me].redraw = in->key >= 0 || in->pressed || in->released || in->wheel || in->right;
    if (a) px_canvas_begin(g_cv, g_w, g_h);
    return in->key;
}
int pxui_wait(pxui_in_t *in) { return wait_core(in, 0, 0); }
/* v0.9.20.2: pxui_wait(), but back after `ms` when nothing happened --
   for an app that shows something that changes by itself. 1: something
   happened, 0: the time was up. */
int pxui_wait_max(pxui_in_t *in, uint32_t ms)
{
    int out = 0;
    wait_core(in, get_ticks() + ms / 10u, &out);
    return !out;
}
#endif

/* ── drawing ── */
void pxui_fill(prect_t r, uint32_t c){ px_fill(r.x, r.y, r.w, r.h, c); }
void pxui_panel(prect_t r, uint32_t c)
{
    if (g_th.hc) { px_fill(r.x, r.y, r.w, r.h, c); return; }
    px_round(r.x, r.y, r.w, r.h, g_th.rad, c, g_th.bg);
}
void pxui_text_px(int x, int y, const char *s, int px, int bold, uint32_t fg, uint32_t bg, int maxw)
{
    px_text(x, y, s, px, bold, fg, bg, maxw);
}
void pxui_text(int x, int y, const char *s, uint32_t fg, uint32_t bg, int maxw)
{
    px_text(x, y, s, g_th.px, 0, fg, bg, maxw);
}
int pxui_text_w(const char *s){ return px_text_w(s, g_th.px, 0); }
int pxui_line_h(void){ return px_text_h(g_th.px, 0); }

static void outline(prect_t r, uint32_t c, int t)
{
    px_fill(r.x, r.y, r.w, t, c); px_fill(r.x, r.y + r.h - t, r.w, t, c);
    px_fill(r.x, r.y, t, r.h, c); px_fill(r.x + r.w - t, r.y, t, r.h, c);
}
/* a rounded outline: the shape in the border colour, the inside over it */
static void boxed(prect_t r, uint32_t fill, uint32_t edge, uint32_t under)
{
    int t = g_th.hc ? 2 : 1;
    if (g_th.hc || !g_th.rad) { px_fill(r.x, r.y, r.w, r.h, fill); outline(r, edge, t); return; }
    px_round(r.x, r.y, r.w, r.h, g_th.rad, edge, under);
    px_round(r.x + t, r.y + t, r.w - 2 * t, r.h - 2 * t, g_th.rad - t > 0 ? g_th.rad - t : 0, fill, edge);
}
static int text_y(prect_t r){ return r.y + (r.h - pxui_line_h()) / 2; }

/* ── controls ── */
int pxui_button(prect_t r, const char *label, int primary, int enabled, const pxui_in_t *in)
{
    int hot = enabled && pxui_hit(r, in), held = hot && in->down;
    uint32_t fill = primary ? g_th.accent : g_th.raised, fg = primary ? g_th.on_accent : g_th.text;
    if (!enabled) { fill = g_th.panel; fg = g_th.muted; }
    else if (held) fill = lift(fill, luma(fill) > 128 ? -30 : 30);
    else if (hot) fill = lift(fill, luma(fill) > 128 ? -15 : 18);
    if (g_th.hc && hot) { fill = 0xffffffu; fg = 0; }
    boxed(r, fill, hot || primary ? g_th.accent : g_th.border, g_th.bg);
    int tw = pxui_text_w(label);
    px_text(r.x + (r.w - tw) / 2, text_y(r), label, g_th.px, primary, fg, fill, r.w - 8);
    return enabled && in && in->released && pxui_hit(r, in);
}
int pxui_icon_button(prect_t r, const char *icon, const char *tip, const pxui_in_t *in)
{
    int hot = pxui_hit(r, in);
    uint32_t fill = hot ? g_th.raised : g_th.bg;
    if (hot) boxed(r, fill, g_th.border, g_th.bg); else px_fill(r.x, r.y, r.w, r.h, fill);
    int k = wm_icon_find(icon), s = px_icon_size(r.h - 8);
    if (k >= 0) px_icon(r.x + (r.w - s) / 2, r.y + (r.h - s) / 2, k, s, fill);
    if (hot && tip) pxui_tooltip(r.x, r.y + r.h + 4, tip);
    return in && in->released && hot;
}
int pxui_toggle(prect_t r, const char *label, int *on, const pxui_in_t *in)
{
    int h = pxui_line_h() + 4, w = h * 2, used = 0;
    prect_t sw = { r.x + r.w - w, r.y + (r.h - h) / 2, w, h };
    if (in && in->released && pxui_hit(r, in)) { *on = !*on; used = 1; }
    px_fill(r.x, r.y, r.w, r.h, g_th.bg);
    pxui_text(r.x, text_y(r), label, g_th.text, g_th.bg, r.w - w - 8);
    uint32_t track = *on ? g_th.accent : g_th.raised;
    if (g_th.hc) { px_fill(sw.x, sw.y, sw.w, sw.h, track); outline(sw, 0xffffffu, 2); }
    else { px_round(sw.x, sw.y, sw.w, sw.h, h / 2, g_th.border, g_th.bg);
           px_round(sw.x + 1, sw.y + 1, sw.w - 2, sw.h - 2, h / 2 - 1, track, g_th.border); }
    int k = h - 6, kx = *on ? sw.x + sw.w - k - 3 : sw.x + 3;
    px_round(kx, sw.y + 3, k, k, k / 2, *on ? g_th.on_accent : g_th.text, track);
    return used;
}
int pxui_checkbox(prect_t r, const char *label, int *on, const pxui_in_t *in)
{
    int s = pxui_line_h(), used = 0;
    prect_t b = { r.x, r.y + (r.h - s) / 2, s, s };
    if (in && in->released && pxui_hit(r, in)) { *on = !*on; used = 1; }
    px_fill(r.x, r.y, r.w, r.h, g_th.bg);
    boxed(b, *on ? g_th.accent : g_th.field, *on ? g_th.accent : g_th.border, g_th.bg);
    if (*on) {
        uint32_t c = g_th.on_accent;
        px_line(b.x + s / 4, b.y + s / 2, b.x + s * 5 / 12, b.y + s * 3 / 4 - 1, s > 16 ? 2 : 1, c, g_th.accent);
        px_line(b.x + s * 5 / 12, b.y + s * 3 / 4 - 1, b.x + s * 3 / 4, b.y + s / 4, s > 16 ? 2 : 1, c, g_th.accent);
    }
    pxui_text(r.x + s + 8, text_y(r), label, g_th.text, g_th.bg, r.w - s - 8);
    return used;
}

void pxui_scrollbar(prect_t r, int total, int shown, int *top, const pxui_in_t *in)
{
    px_fill(r.x, r.y, r.w, r.h, g_th.panel);
    if (total <= shown || total <= 0) return;
    int th = r.h * shown / total, maxtop = total - shown;
    if (th < r.w * 2) th = r.w * 2;
    if (th > r.h) th = r.h;
    if (*top > maxtop) *top = maxtop;
    if (*top < 0) *top = 0;
    int ty = r.y + (r.h - th) * *top / (maxtop ? maxtop : 1);
    if (in && in->down && pxui_hit(r, in)) {
        int t = (in->my - r.y - th / 2) * maxtop / (r.h - th > 0 ? r.h - th : 1);
        *top = t < 0 ? 0 : t > maxtop ? maxtop : t;
        ty = r.y + (r.h - th) * *top / (maxtop ? maxtop : 1);
    }
    px_round(r.x + 2, ty + 2, r.w - 4, th - 4, (r.w - 4) / 2, g_th.hc ? 0xffffffu : g_th.border, g_th.panel);
}

static const char *item_at(void *ctx, int k) { return ((const char *const *)ctx)[k]; }
int pxui_list(prect_t r, const char *const *items, int n, int *sel, int *top, int focused, const pxui_in_t *in)
{
    return pxui_list_get(r, item_at, (void *)(uintptr_t)items, n, sel, top, focused, in);
}
int pxui_list_get(prect_t r, const char *(*get)(void *ctx, int k), void *ctx, int n, int *sel, int *top, int focused, const pxui_in_t *in)
{
    int lh = pxui_line_h() + 10, sbw = lh / 2 + 4, rows = r.h / lh, opened = 0;
    if (rows < 1) rows = 1;
    if (focused && in) {
        if (in->key == KEY_UP && *sel > 0) (*sel)--;
        if (in->key == KEY_DOWN && *sel < n - 1) (*sel)++;
        if (in->key == KEY_PGUP) *sel = *sel > rows ? *sel - rows : 0;
        if (in->key == KEY_PGDN) *sel = *sel + rows < n ? *sel + rows : n - 1;
        if (in->key == KEY_HOME) *sel = 0;
        if (in->key == KEY_END) *sel = n - 1;
        if ((in->key == '\n' || in->key == '\r') && *sel >= 0 && *sel < n) opened = 1;
    }
    prect_t body = { r.x, r.y, n > rows ? r.w - sbw : r.w, r.h };
    if (in && in->pressed && pxui_hit(body, in)) {
        int k = *top + (in->my - r.y) / lh;
        if (k >= 0 && k < n) { if (in->dbl && k == *sel) opened = 1; *sel = k; }
    }
    if (*sel >= 0) { if (*sel < *top) *top = *sel; if (*sel >= *top + rows) *top = *sel - rows + 1; }
    if (*top > n - rows) *top = n - rows;
    if (*top < 0) *top = 0;
    px_fill(r.x, r.y, r.w, r.h, g_th.field);
    for (int i = 0; i < rows && *top + i < n; i++) {
        int k = *top + i, y = r.y + i * lh;
        prect_t row = { body.x + 2, y + 1, body.w - 4, lh - 2 };
        uint32_t bg = g_th.field, fg = g_th.text;
        if (k == *sel) { bg = focused ? g_th.sel : g_th.raised; fg = focused ? g_th.sel_text : g_th.text; pxui_panel(row, bg); }
        else if (pxui_hit(row, in)) { bg = lift(g_th.field, luma(g_th.field) > 128 ? -10 : 12); px_round(row.x, row.y, row.w, row.h, g_th.rad, bg, g_th.field); }
        px_text(row.x + 8, y + (lh - pxui_line_h()) / 2, get(ctx, k), g_th.px, 0, fg, bg, row.w - 16);
    }
    if (n > rows) {
        prect_t sb = { r.x + r.w - sbw, r.y, sbw, r.h };
        pxui_scrollbar(sb, n, rows, top, in);
    }
    outline(r, focused ? g_th.accent : g_th.border, g_th.hc ? 2 : 1);
    return opened;
}

int pxui_textfield(prect_t r, char *buf, int cap, int *focus, const char *hint, const pxui_in_t *in)
{
    int enter = 0;
    if (in && in->pressed) *focus = pxui_hit(r, in);
    if (*focus && in && in->key > 0) {
        int n = (int)strlen(buf);
        /* v0.9.19: the clipboard, in every field (Kyan: "copy paste OS wide").
           A field has no selection, so Ctrl+C / Ctrl+X take all of it. */
        extern int clip_set(const char *text, int len);
        extern int clip_get(char *out, int max);
        if (in->key == 0x16) {                              /* Ctrl+V */
            char cl[512]; int cn = clip_get(cl, sizeof cl);
            for (int i = 0; i < cn && n < cap - 1; i++) {
                char c = cl[i];
                if (c == '\n' || c == '\r') break;
                if (c == '\t') c = ' ';
                if ((unsigned char)c < 32 || (unsigned char)c > 126) continue;
                buf[n++] = c;
            }
            buf[n] = 0;
        }
        else if (in->key == 3) { if (n) clip_set(buf, n); }                 /* Ctrl+C */
        else if (in->key == 24) { if (n) { clip_set(buf, n); buf[0] = 0; } } /* Ctrl+X */
        else if (in->key == 21) buf[0] = 0;                                 /* Ctrl+U */
        else if (in->key == '\b') { if (n) buf[n - 1] = 0; }
        else if (in->key == '\n' || in->key == '\r') enter = 1;
        else if (in->key >= 32 && in->key < 127 && n < cap - 1) { buf[n] = (char)in->key; buf[n + 1] = 0; }
    }
    boxed(r, g_th.field, *focus ? g_th.accent : g_th.border, g_th.bg);
    int ty = text_y(r), x = r.x + 8;
    if (!buf[0] && hint && !*focus) pxui_text(x, ty, hint, g_th.muted, g_th.field, r.w - 16);
    else {
        /* the end of a long text stays in view */
        const char *s = buf;
        while (*s && pxui_text_w(s) > r.w - 20) s++;
        int w = px_text(x, ty, s, g_th.px, 0, g_th.text, g_th.field, 0);
        if (*focus) px_fill(x + w + 1, ty, 2, pxui_line_h(), g_th.accent);
    }
    return enter;
}

void pxui_progress(prect_t r, int pct)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    int rad = g_th.hc ? 0 : r.h / 2;
    px_round(r.x, r.y, r.w, r.h, rad, g_th.raised, g_th.bg);
    int w = r.w * pct / 100;
    if (w >= r.h || (g_th.hc && w > 0)) px_round(r.x, r.y, w, r.h, rad, g_th.accent, g_th.raised);
    if (g_th.hc) outline(r, 0xffffffu, 2);
}

void pxui_tooltip(int x, int y, const char *text)
{
    int px = g_th.px - 1, w = px_text_w(text, px, 0) + 16, h = px_text_h(px, 0) + 10;
    if (x + w > g_w) x = g_w - w - 2;
    if (y + h > g_h) y = g_h - h - 2;
    if (x < 0) x = 0;
    uint32_t bg = g_th.hc ? 0xffffffu : 0x2a2f38u, fg = g_th.hc ? 0 : 0xf0ece4u;
    px_round(x, y, w, h, g_th.rad / 2, bg, g_th.bg);
    px_text(x + 8, y + 5, text, px, 0, fg, bg, 0);
}

/* ── modal: they run their own loop and return ── */
static int pxui_menu_(int x, int y, const char *const *items, int n)
{
    int lh = pxui_line_h() + 12, w = 0;
    for (int i = 0; i < n; i++) { int t = pxui_text_w(items[i]); if (t > w) w = t; }
    w += 40;
    int h = n * lh + 8;
    if (x + w > g_w) x = g_w - w - 2;
    if (y + h > g_h) y = g_h - h - 2;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    int sel = 0, first = 1, ox = -1, oy = -1;
    pxui_in_t in;
    for (;;) {
        prect_t box = { x, y, w, h };
        boxed(box, g_th.raised, g_th.border, g_th.bg);
        for (int i = 0; i < n; i++) {
            prect_t row = { x + 4, y + 4 + i * lh, w - 8, lh };
            uint32_t bg = i == sel ? g_th.sel : g_th.raised, fg = i == sel ? g_th.sel_text : g_th.text;
            if (i == sel) pxui_panel(row, bg); else px_fill(row.x, row.y, row.w, row.h, bg);
            px_text(row.x + 12, row.y + 6, items[i], g_th.px, 0, fg, bg, row.w - 20);
        }
        pxui_present_rect(box);
        pxui_wait(&in);
        /* v0.9.15.4: a release counts only after a press made inside this
           loop. "Skip the first event, it is the opening click's release"
           was wrong whenever another event came first (the pointer moving):
           the opening release then closed the menu -- or, with the pointer
           over an item, CHOSE it. Discord's profile menu opened under the
           pointer and logged out. */
        if (in.pressed) first = 0;
        if (ox < 0) { ox = in.mx; oy = in.my; }              /* where it rests as the menu opens */
        if (in.released && first) continue;
        if (in.key == 0x1B) return -1;
        if (in.key == KEY_UP && sel > 0) sel--;
        if (in.key == KEY_DOWN && sel < n - 1) sel++;
        if (in.key == '\n' || in.key == '\r') return sel;
        /* v0.9.20.4: the pointer chooses when it moves. A resting one took
           the choice back after every arrow key. */
        if (in.key < 0 && in.in && (in.mx != ox || in.my != oy) &&
            in.mx >= x && in.mx < x + w && in.my >= y + 4 && in.my < y + 4 + n * lh)
            sel = (in.my - y - 4) / lh;
        ox = in.mx; oy = in.my;
        if (in.released) {
            if (!in.in || in.mx < x || in.mx >= x + w || in.my < y || in.my >= y + h) return -1;
            /* v0.9.21: what is under the pointer. A click that came with its
               movement in one step chose the first line. */
            if (in.my >= y + 4 && in.my < y + 4 + n * lh) sel = (in.my - y - 4) / lh;
            return sel;
        }
    }
}

/* v0.9.11: as pxui_dialog, drawn into the window's canvas whether or not
   the caller had one begun */
extern void appptr_show(int on) __attribute__((weak));
int pxui_menu(int x, int y, const char *const *items, int n)
{
    int was = px_canvas_active();
    if (!was && !pxui_begin()) return -1;
    if (appptr_show) appptr_show(1);       /* v0.9.20.2: a game that hides the arrow needs it here */
    int r = pxui_menu_(x, y, items, n);
    if (appptr_show) appptr_show(0);
    if (!was) pxui_end();
    return r;
}

int pxui_dialog(const char *title, const char *msg, const char *const *buttons, int n)
{
    int px = g_th.px, w = px_text_w(msg, px, 0) + 64, bw = 0, lh = pxui_line_h();
    for (int i = 0; i < n; i++) { int t = pxui_text_w(buttons[i]) + 32; if (t > bw) bw = t; }
    if (w < n * (bw + 12) + 48) w = n * (bw + 12) + 48;
    if (w < px_text_w(title, px + 3, 1) + 64) w = px_text_w(title, px + 3, 1) + 64;
    /* v0.9.21.1: a long question, or one of several lines, is wrapped */
    extern int stage_wrap(int x, int y, int w, const char *s, int px, uint32_t fg, uint32_t bg, int draw) __attribute__((weak));
    int many = stage_wrap && (strchr(msg, '\n') || w > g_w - 16), more = 0;
    if (many && w > px * 38 + 48) w = px * 38 + 48;
    if (w > g_w - 16) w = g_w - 16;
    if (many) { more = stage_wrap(0, 0, w - 48, msg, px, 0, 0, 0) - lh; if (more < 0) more = 0; }
    int h = lh * 5 + 48 + more, x = (g_w - w) / 2, y = (g_h - h) / 2, sel = 0;
    pxui_in_t in; memset(&in, 0, sizeof in);
    /* v0.9.11: drawn into the window's canvas whether or not the caller
       had one begun (the Updates app asks from inside the updater, with
       none); the caller gets the canvas back as it had it */
    int was = px_canvas_active(), r = -1;
    if (!was && !pxui_begin()) return -1;
    if (appptr_show) appptr_show(1);
    for (;;) {
        prect_t box = { x, y, w, h };
        boxed(box, g_th.raised, g_th.accent, g_th.bg);
        px_text(x + 24, y + 18, title, px + 3, 1, g_th.text, g_th.raised, w - 48);
        if (many) stage_wrap(x + 24, y + 26 + lh * 3 / 2, w - 48, msg, px, g_th.muted, g_th.raised, 1);
        else px_text(x + 24, y + 26 + lh * 3 / 2, msg, px, 0, g_th.muted, g_th.raised, w - 48);
        for (int i = 0; i < n; i++) {
            prect_t b = { x + w - 24 - (n - i) * (bw + 12) + 12, y + h - lh - 34, bw, lh + 14 };
            if (pxui_button(b, buttons[i], i == sel, 1, &in)) r = i;
        }
        pxui_present_rect(box);
        if (r >= 0) break;
        pxui_wait(&in);
        if (in.key == 0x1B) { r = -1; break; }
        if (in.key == '\n' || in.key == '\r') { r = sel; break; }
        if (in.key == KEY_LEFT && sel > 0) sel--;
        if ((in.key == KEY_RIGHT || in.key == '\t') && sel < n - 1) sel++;
    }
    if (appptr_show) appptr_show(0);
    if (!was) pxui_end();
    return r;
}

/* v0.9.19: a line of text asked for in a box over the window (rename, new
   folder, a password). 1 on OK / Enter with buf filled, 0 on Cancel / Esc.
   buf holds the starting text. secret shows dots. Ctrl+V pastes. */
int pxui_prompt(const char *title, const char *msg, char *buf, int cap, int secret)
{
    return pxui_prompt_any(title, msg, buf, cap, secret) && buf[0];
}
/* the same, and an empty answer is an answer */
int pxui_prompt_any(const char *title, const char *msg, char *buf, int cap, int secret)
{
    int was = px_canvas_active();
    if (!was && !pxui_begin()) return 0;
    int px = g_th.px, lh = pxui_line_h();
    int w = g_w * 2 / 3; if (w < 360) w = 360; if (w > g_w - 16) w = g_w - 16;
    int h = lh * 6 + 56, x = (g_w - w) / 2, y = (g_h - h) / 2, r = -1, focus = 1;
    pxui_in_t in; memset(&in, 0, sizeof in);
    char shown[128];
    for (;;) {
        prect_t box = { x, y, w, h };
        boxed(box, g_th.raised, g_th.accent, g_th.bg);
        px_text(x + 24, y + 16, title, px + 3, 1, g_th.text, g_th.raised, w - 48);
        if (msg && msg[0]) px_text(x + 24, y + 22 + lh * 3 / 2, msg, px, 0, g_th.muted, g_th.raised, w - 48);
        prect_t f = { x + 24, y + 30 + lh * 3, w - 48, lh + 14 };
        if (secret) {
            int n = (int)strlen(buf), k;
            for (k = 0; k < n && k < (int)sizeof shown - 1; k++) shown[k] = '*';
            shown[k] = 0;
            boxed(f, g_th.field, g_th.accent, g_th.raised);
            int tw = px_text(f.x + 8, text_y(f), shown, px, 0, g_th.text, g_th.field, f.w - 16);
            px_fill(f.x + 9 + tw, text_y(f), 2, lh, g_th.accent);
            if (in.key == '\b') { if (n) buf[n - 1] = 0; }
            else if (in.key >= 32 && in.key < 127 && n < cap - 1) { buf[n] = (char)in.key; buf[n + 1] = 0; }
        } else {
            pxui_in_t fin = in; if (fin.key == '\n' || fin.key == '\r') fin.key = -1;
            pxui_textfield(f, buf, cap, &focus, 0, &fin);
            focus = 1;
        }
        prect_t bo = { x + w - 24 - 110, y + h - lh - 30, 110, lh + 14 }, bc = { bo.x - 122, bo.y, 110, lh + 14 };
        if (pxui_button(bo, "OK", 1, 1, &in)) r = 1;
        if (pxui_button(bc, "Cancel", 0, 1, &in)) r = 0;
        pxui_present_rect(box);
        if (r >= 0) break;
        pxui_wait(&in);
        if (in.key == 0x1B) { r = 0; break; }
        if (in.key == '\n' || in.key == '\r') { r = 1; break; }
        if (secret && in.key == '\b') {}   /* handled at the top of the next frame */
    }
    if (!was) pxui_end();
    return r == 1;
}

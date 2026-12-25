/* shell/camera.c -- the Camera app (v0.9.21): the webcam's picture in a
 * window, and photos of it. The driver is usb/uvc.c.
 *
 * The camera is on only while this window can be seen: closing or minimising
 * it, or locking the screen, turns it off, and its light with it. Nothing
 * but this file starts it, and no picture leaves the computer.
 *
 * What is shown is a mirror, as people are used to; a photo is saved the way
 * others see you, unless "Mirror photos" is ticked. A photo of a camera that
 * sends JPEG is the camera's own JPEG, byte for byte, so nothing is lost. */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/wm.h"
#include "../include/vga.h"
#include "../include/pxui.h"
#include "../include/uvc.h"
#include "../include/jpeg.h"
#include "../include/rtc.h"
#include "../include/toast.h"
#include "../include/task.h"
#include "../include/chrome.h"

extern void *kmalloc(uint32_t size);
extern void  kfree(void *p);
extern int   vfs_write(const char *name, const char *data, uint32_t size);
extern int   vfs_mkdir(const char *name);
extern int   vfs_exists(const char *name);
extern int   vfs_using_fat16(void);
extern int   boot_is_live(void);
extern uint32_t boot_ms(void);
extern void  screenshot_dir(char *out);
extern void  images_set_open(const char *path);
extern void  desktop_open_app(const char *id);

static uint32_t *g_px; static int g_w, g_h;                  /* the newest picture, 0x00RRGGBB */
static uint8_t  *g_raw; static uint32_t g_rawn; static int g_rawjpeg;      /* and as the camera sent it, for a photo */
static uint32_t *g_thumb; static char g_photo[160];          /* the last photo, 64 x 48 */
static int g_mode = -1, g_mirror_photo, g_timer;
static const char *g_why;
#define TW 64
#define TH 48

static void num(char *s, uint32_t v) { char r[12]; int j = 0, k = (int)strlen(s); do { r[j++] = (char)('0' + v % 10); v /= 10; } while (v); while (j) s[k++] = r[--j]; s[k] = 0; }
static void two(char *p, int v) { p[0] = (char)('0' + v / 10 % 10); p[1] = (char)('0' + v % 10); }

/* the size to begin with: the biggest up to 1280 x 720, as JPEG if it can
   (raw pictures that big do not fit through USB 2 thirty times a second) */
static int first_mode(const uvc_desc_t *d)
{
    int best = 0; uint32_t bv = 0;
    for (int i = 0; i < d->nmode; i++) {
        const uvc_mode_t *m = &d->mode[i];
        uint32_t v = (uint32_t)m->w * m->h;
        if (v > 1280u * 720u) v = 1;
        if (!m->mjpeg && v > 640u * 480u) v = 2;
        v = v * 2 + m->mjpeg;
        if (v > bv) { bv = v; best = i; }
    }
    return best;
}

static uint32_t *from_yuy2(const uint8_t *p, int w, int h)
{
    uint32_t *o = (uint32_t *)kmalloc((uint32_t)w * (uint32_t)h * 4u), *q = o;
    if (!o) return 0;
    for (int i = 0; i < w * h / 2; i++, p += 4) {
        int u = p[1] - 128, v = p[3] - 128, r = 409 * v + 128, g = -100 * u - 208 * v + 128, b = 516 * u + 128;
        for (int k = 0; k < 2; k++) {
            int y = 298 * (p[2 * k] - 16), R = (y + r) >> 8, G = (y + g) >> 8, B = (y + b) >> 8;
            *q++ = (uint32_t)(R < 0 ? 0 : R > 255 ? 255 : R) << 16 | (uint32_t)(G < 0 ? 0 : G > 255 ? 255 : G) << 8 | (uint32_t)(B < 0 ? 0 : B > 255 ? 255 : B);
        }
    }
    return o;
}
static void mirror(uint32_t *p, int w, int h)
{
    for (int y = 0; y < h; y++, p += w) for (int a = 0, b = w - 1; a < b; a++, b--) { uint32_t t = p[a]; p[a] = p[b]; p[b] = t; }
}
/* a new picture from the camera, if there is one: 1; -1 it is gone */
static int look(void)
{
    const uint8_t *p; uint32_t n; int w, h;
    int r = uvc_poll(&p, &n);
    if (r <= 0) return r;
    const uvc_mode_t *m = &uvc_info()->mode[g_mode];
    const char *why = 0; uint32_t *px = m->mjpeg ? jpeg_decode(p, n, &w, &h, &why) : (w = m->w, h = m->h, from_yuy2(p, w, h));
    if (!px) return 0;                                       /* a damaged one: the next comes at once */
    if (g_px) kfree(g_px);
    g_px = px; g_w = w; g_h = h;
    if (g_raw) kfree(g_raw);
    g_raw = (uint8_t *)kmalloc(n); g_rawn = g_raw ? n : 0; g_rawjpeg = m->mjpeg;
    if (g_raw) memcpy(g_raw, p, n);
    return 1;
}

/* the picture in r, whole, mirrored, smooth */
static void show(uint32_t *cv, int stride, prect_t r, const uint32_t *px, int w, int h, int mir)
{
    int dw = r.w, dh = (int)((int64_t)r.w * h / w);
    if (dh > r.h) { dh = r.h; dw = (int)((int64_t)r.h * w / h); }
    if (dw < 2 || dh < 2) return;
    int ox = r.x + (r.w - dw) / 2, oy = r.y + (r.h - dh) / 2;
    uint32_t fx = (uint32_t)(((int64_t)(w - 1) << 16) / (dw - 1)), fy = (uint32_t)(((int64_t)(h - 1) << 16) / (dh - 1));
    for (int y = 0; y < dh; y++) {
        uint32_t sy = (uint32_t)y * fy, v = sy >> 8 & 255; int ay = (int)(sy >> 16), by = ay + 1 < h ? ay + 1 : ay;
        const uint32_t *a = px + (size_t)ay * (size_t)w, *b = px + (size_t)by * (size_t)w;
        uint32_t *o = cv + (size_t)(oy + y) * (size_t)stride + ox;
        for (int x = 0; x < dw; x++) {
            uint32_t sx = (uint32_t)(mir ? dw - 1 - x : x) * fx, u = sx >> 8 & 255, i = sx >> 16, j = (int)i + 1 < w ? i + 1 : i;
            #define MIX(p, q, t, m) ((((p) & (m)) * (256 - (t)) + ((q) & (m)) * (t)) >> 8 & (m))
            #define TWO(p, q, t) (MIX(p, q, t, 0xFF00FFu) | MIX(p, q, t, 0xFF00u))
            uint32_t up = TWO(a[i], a[j], u), dn = TWO(b[i], b[j], u);
            o[x] = TWO(up, dn, v);
        }
    }
}

static int save_photo(void)
{
    uint8_t h, mi, s, d, mo; uint16_t y; char name[48]; uint8_t *f = 0; uint32_t n = 0;
    if (!g_px) return 0;
    if (g_rawjpeg && g_raw && !g_mirror_photo) {
        f = (uint8_t *)kmalloc(g_rawn + 512);
        if (f) n = jpeg_complete(g_raw, g_rawn, f, g_rawn + 512);
    }
    if (!n) {
        if (f) kfree(f);
        if (g_mirror_photo) mirror(g_px, g_w, g_h);
        f = jpeg_encode(g_px, g_w, g_h, g_w, 92, &n);
        if (g_mirror_photo) mirror(g_px, g_w, g_h);
    }
    if (!f || !n) { if (f) kfree(f); toast_error("Not enough memory for the photo"); return 0; }
    screenshot_dir(g_photo); vfs_mkdir(g_photo); strcat(g_photo, "/");
    char *at = g_photo + strlen(g_photo);
    rtc_get_time(&h, &mi, &s); rtc_get_date(&d, &mo, &y);
    if (vfs_using_fat16()) { strcpy(name, "PH000000.JPG"); two(name + 2, h); two(name + 4, mi); two(name + 6, s); }      /* 8.3 */
    else {
        strcpy(name, "Photo-00000000-000000.jpg");
        two(name + 6, y / 100); two(name + 8, y % 100); two(name + 10, mo); two(name + 12, d); two(name + 15, h); two(name + 17, mi); two(name + 19, s);
        for (int k = 2; k < 10; k++) {                        /* several in one second */
            strcpy(at, name);
            if (!vfs_exists(g_photo)) break;
            strcpy(name + 21, "-0.jpg"); name[22] = (char)('0' + k);
        }
    }
    strcpy(at, name);
    int ok = vfs_write(g_photo, (const char *)f, n) == (int)n;
    kfree(f);
    if (!ok) { g_photo[0] = 0; toast_error("The photo could not be saved: is the disk full?"); return 0; }
    if (!g_thumb) g_thumb = (uint32_t *)kmalloc(TW * TH * 4);
    if (g_thumb) { for (int i = 0; i < TW * TH; i++) g_thumb[i] = 0x1B1E25; prect_t r = { 0, 0, TW, TH }; show(g_thumb, TW, r, g_px, g_w, g_h, g_mirror_photo); }
    char msg[120]; strcpy(msg, "Saved in Pictures: "); strcat(msg, name);
    if (boot_is_live()) strcat(msg, " (live: gone when it restarts)");
    toast_success(msg);
    return 1;
}

static void size_text(const uvc_mode_t *m, char *s)
{
    s[0] = 0; num(s, m->w); strcat(s, " x "); num(s, m->h);
    uint32_t fps = (10000000u + m->interval / 2) / m->interval;
    strcat(s, m->mjpeg ? "" : " raw"); strcat(s, ", "); num(s, fps); strcat(s, " a second");
}
static void size_menu(int x, int y)
{
    static char text[UVC_MODES][48]; const char *item[UVC_MODES];
    const uvc_desc_t *d = uvc_info(); int n = d->nmode;
    for (int i = 0; i < n; i++) { size_text(&d->mode[i], text[i] + 2); text[i][0] = i == g_mode ? '>' : ' '; text[i][1] = ' '; item[i] = text[i]; }
    int k = pxui_menu(x, y, item, n);
    if (k >= 0 && k != g_mode) { uvc_stop(); g_mode = k; g_why = 0; }
}
static void off(void)
{
    uvc_stop();
    if (g_px) kfree(g_px);
    if (g_raw) kfree(g_raw);
    g_px = 0; g_raw = 0; g_rawn = 0;
}

void app_camera(void)
{
    pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    uint32_t searched = 0, count = 0, flash = 0, started = 0; int have = 0, was_have = 0, frames = 0, fps = 0; uint32_t fps_at = 0;
    if (!pxui_begin()) {
        vga_clear(); vga_puts("Camera draws in pixels: open it from the desktop.\nPress a key.");
        { extern int keyboard_waitchar(void); keyboard_waitchar(); }
        return;
    }
    pxui_end();
    g_why = 0; g_timer = 0;
    for (;;) {
        uint32_t now = boot_ms(); int fresh = 0;
        int seen = !vga_wm_is_min(task_current()) && !vga_wm_covered(task_current());
        if (!seen) { if (uvc_running()) off(); count = 0; pxui_wait_max(&in, 300); if (in.key == 0x1B && chrome_take_close()) break; continue; }

        if (!uvc_running() && (!searched || now - searched > 1000)) { searched = now ? now : 1; have = uvc_find(); if (have != was_have) { g_mode = -1; g_why = 0; was_have = have; } }
        if (have && !uvc_running() && !g_why) {
            if (g_mode < 0) g_mode = first_mode(uvc_info());
            if (!uvc_start(g_mode, &g_why)) { if (!g_why) g_why = "The camera did not start."; }
            started = boot_ms(); frames = 0; fps_at = started;
        }
        if (uvc_running()) {
            int r = look();
            if (r < 0) { off(); have = was_have = 0; g_mode = -1; }
            if (r > 0) { fresh = 1; frames++; g_why = 0; }
            now = boot_ms();
            if (now - fps_at >= 2000) { fps = (int)((uint32_t)frames * 1000u / (now - fps_at)); frames = 0; fps_at = now; }
        }

        if (!pxui_begin()) break;
        const pxui_theme_t *t = pxui_theme();
        int W = pxui_w(), H = pxui_h(), lh = pxui_line_h(), bh = lh + 16, bar = 76, act = 0;
        prect_t view = { 0, 0, W, H - bar };
        const uint32_t dark = 0x101216, pill = 0x1B1E25, card = t->bg, ring = t->text, dull = t->border;
        px_fill(0, 0, W, H, dark);
        if (g_px && uvc_running()) show(vga_wm_canvas(0, 0), W, view, g_px, g_w, g_h, 1);
        else {
            const char *a = !have ? "No camera found" : g_why ? "The camera can't be used" : "Starting the camera ...", *b = "";
            if (!have) b = "Plug in a USB webcam. One that is built in may have a switch or a key that turns it off.";
            else if (g_why) b = g_why;
            else if (uvc_running() && now - started > 5000) b = "It sends no picture. Is its cover closed? Another size may help.";
            pxui_text_px(W / 2 - px_text_w(a, 24, 1) / 2, view.h / 2 - 34, a, 24, 1, 0xF2F4F8, dark, W);
            pxui_text((W - pxui_text_w(b)) / 2 < 10 ? 10 : (W - pxui_text_w(b)) / 2, view.h / 2 + 8, b, 0xA7AEBB, dark, W - 20);
        }
        /* the countdown, over the picture */
        if (count) {
            int left = (int)(count - now); char s[8]; s[0] = 0;
            if (left > 0) { num(s, (uint32_t)(left + 999) / 1000); int cw = 96; px_round(W / 2 - cw / 2, view.h / 2 - cw / 2, cw, cw, cw / 2, pill, dark); px_text(W / 2 - px_text_w(s, 44, 1) / 2, view.h / 2 - px_text_h(44, 1) / 2, s, 44, 1, 0xFFFFFF, pill, 0); }
        }
        if (flash && now - flash < 120) px_fill(0, 0, W, view.h, 0xFFFFFF);
        /* the bar: the last photo, the button, the size and the timer */
        int by = H - bar, live = g_px && uvc_running(), cx = W / 2;
        px_fill(0, by, W, bar, card);
        prect_t th = { 14, by + (bar - TH) / 2, TW, TH };
        if (g_thumb && g_photo[0]) {
            uint32_t *cv = vga_wm_canvas(0, 0); int hot = pxui_hit(th, &in);
            if (hot) px_round(th.x - 3, th.y - 3, TW + 6, TH + 6, 5, t->accent, card);
            for (int y = 0; y < TH; y++) for (int x = 0; x < TW && th.x + x < W; x++) cv[(th.y + y) * W + th.x + x] = g_thumb[y * TW + x];
            if (hot && in.pressed) act = 3;
        }
        prect_t sh = { cx - 29, by + bar / 2 - 29, 58, 58 };
        px_round(sh.x, sh.y, 58, 58, 29, live ? ring : dull, card);
        px_round(sh.x + 4, sh.y + 4, 50, 50, 25, card, live ? ring : dull);
        px_round(sh.x + 7, sh.y + 7, 44, 44, 22, !live ? dull : count ? 0xFF453A : pxui_hit(sh, &in) ? t->accent : ring, card);
        if (live && in.pressed && pxui_hit(sh, &in)) act = 1;
        {
            const char *l2 = g_timer ? "Timer: 3 s" : "Timer: off"; char l1[48]; l1[0] = 0;
            if (have && g_mode >= 0) { const uvc_mode_t *m = &uvc_info()->mode[g_mode]; num(l1, m->w); strcat(l1, " x "); num(l1, m->h); } else strcpy(l1, "Size");
            int w1 = pxui_text_w(l1) + 28, w2 = pxui_text_w("Timer: off") + 28;
            prect_t b2 = { W - 14 - w2, by + (bar - bh) / 2, w2, bh }, b1 = { b2.x - 8 - w1, b2.y, w1, bh };
            if (b1.x > cx + 40) { if (pxui_button(b1, l1, 0, have, &in)) act = 2; } else b1.x = b2.x;
            if (b2.x > cx + 40 && pxui_button(b2, l2, 0, 1, &in)) act = 4;
            prect_t c = { th.x + TW + 18, by + (bar - bh) / 2, pxui_text_w("Mirror photos") + 40, bh };
            if (c.x + c.w < cx - 40) pxui_checkbox(c, "Mirror photos", &g_mirror_photo, &in);
            if (act == 2) { pxui_present(); size_menu(b1.x, b1.y - 8); }
        }
        if (live && fps > 0 && W > 560) { char s[90]; s[0] = 0; strcpy(s, uvc_name()); strcat(s, "   "); num(s, (uint32_t)fps); strcat(s, " pictures a second"); int w = pxui_text_w(s) + 16; px_round(8, 8, w, lh + 8, 6, pill, dark); pxui_text(16, 12, s, 0xC9CED8, pill, 0); }
        pxui_present(); pxui_end();
        in.pressed = 0;

        int k = in.key;
        if (act == 0 && live && (k == ' ' || k == '\n' || k == '\r')) act = 1;
        if (k == 't' || k == 'T') act = 4;
        if (k == 'm' || k == 'M') g_mirror_photo ^= 1;
        if (act == 4) g_timer = !g_timer;
        if (act == 1) { if (count) count = 0; else count = now + (g_timer ? 3000u : 0u); if (count && !g_timer) count = now ? now : 1; }
        if (act == 3) { images_set_open(g_photo); desktop_open_app("images"); }
        if (count && (int32_t)(boot_ms() - count) >= 0) { count = 0; if (save_photo()) flash = boot_ms(); }
        if (flash && now - flash > 1000 && now > flash) flash = 0;

        if (act) memset(&in, 0, sizeof in);
        /* a short wait: the camera's packets have to be fetched */
        pxui_wait_max(&in, !uvc_running() ? 300 : fresh ? 2 : 10);
        if (in.key == 0x1B) {                                 /* Esc ends the countdown first */
            int shut = chrome_take_close();
            if (shut || !count) break;
            count = 0; in.key = -1;
        }
    }
    off();
    if (g_thumb) { kfree(g_thumb); g_thumb = 0; }
    g_photo[0] = 0;
}

/* ================================================================
   shell/pxstage.c -- the screens that have the whole display, in the
   0.9.19 look (v0.9.19.5). See include/pxstage.h.

   Kyan, 22 Dec: "why didnt u do whole OS in the new style???" -- the
   sign-in screen, setup and the installer were the last ones in 80x25
   character cells. They run before the desktop, where there is no
   window to draw in, so they get the stage instead (drivers/wm_core.inc).
   ================================================================ */
#include "types.h"
#include "string.h"
#include "keys.h"
#include "pxui.h"
#include "wm.h"
#include "pxgx.h"
#include "pxstage.h"
#include "rtc.h"

extern int      boot_is_classic(void);
extern uint32_t boot_ms(void);
extern void     kpoll_sleep_ms(uint32_t ms);
extern int      cfg_perf_mode(void);
extern int      cfg_setup_done(void);
extern void     images_desktop_start(void);
extern int      wallpaper_builtin_apply(int n);
extern int      vga_wm_lite(void);
extern int      vga_wm_has_wallpaper(void);

int stage_open(void)
{
    if (boot_is_classic()) return 0;
    if (!vga_stage_begin()) return 0;
    /* The desktop's own wallpaper, loaded here because these screens come
       before it (the desktop then finds it loaded). Before setup nobody
       has chosen one and nothing may be written: the default is drawn. */
    if (!vga_wm_has_wallpaper() && !cfg_perf_mode()) {
        if (cfg_setup_done()) images_desktop_start();
        else wallpaper_builtin_apply(6);
    }
    return 1;
}
void stage_close(void){ vga_stage_end(); }

static int lum(uint32_t c){ return (int)(((c >> 16) & 255) * 3 + ((c >> 8) & 255) * 6 + (c & 255)) / 10; }

int stage_frame(stage_t *s)
{
    if (!pxui_begin()) return 0;
    const pxui_theme_t *t = pxui_theme();
    s->W = pxui_w(); s->H = pxui_h(); s->fp = t->px; s->acc = t->accent;
    const uint32_t *w = t->hc || vga_wm_lite() ? 0 : vga_wall_pixels();
    int n = 0, sum = 0;
    if (w) {
        int cw, ch;
        uint32_t *cv = vga_wm_canvas(&cw, &ch);
        memcpy(cv, w, (size_t)cw * (size_t)ch * 4u);
        for (int y = ch / 16; y < ch; y += ch / 8) for (int x = cw / 16; x < cw; x += cw / 8) { sum += lum(w[y * cw + x]); n++; }
    } else {
        for (int y = 0; y < s->H; y += 4)
            px_fill(0, y, s->W, 4, t->hc ? 0 : gx_mix(t->bg, t->accent, 70 * y / (s->H ? s->H : 1)));
        sum = lum(t->bg); n = 1;
    }
    s->light = n && sum / n > 150;
    s->fg = s->light ? 0x1c1c1eu : 0xffffffu;
    s->mu = s->light ? 0x48484au : 0xd8dbe2u;
    return 1;
}
void stage_show(void){ pxui_present(); pxui_end(); }

int stage_wait(pxui_in_t *in, int ms)
{
    static int lx, ly;
    uint32_t t0 = boot_ms();
    for (;;) {
        pxui_poll(in);
        if (in->key >= 0 || in->pressed || in->released || in->wheel || in->right) break;
        if (in->mx != lx || in->my != ly) break;
        if (ms && boot_ms() - t0 >= (uint32_t)ms) break;
        kpoll_sleep_ms(8);
    }
    lx = in->mx; ly = in->my;
    return in->key;
}

int stage_ctext(int cx, int y, const char *s, int px, int bold, uint32_t fg, uint32_t bg, int maxw)
{
    int w = px_text_w(s, px, bold);
    if (maxw > 0 && w > maxw) w = maxw;
    return px_text(cx - w / 2, y, s, px, bold, fg, bg, maxw);
}

int stage_wrap(int x, int y, int w, const char *s, int px, uint32_t fg, uint32_t bg, int draw)
{
    int lh = px_text_h(px, 0) + 3, y0 = y;
    char line[256];
    while (*s) {
        int n = 0, cut = 0;
        while (s[n] && s[n] != '\n' && n < 255) {
            line[n] = s[n]; line[n + 1] = 0;
            if (px_text_w(line, px, 0) > w) break;
            n++;
            if (s[n] == ' ' || !s[n] || s[n] == '\n') cut = n;
        }
        if (!cut) cut = n ? n : (*s != '\n');        /* one word wider than the box */
        memcpy(line, s, (size_t)cut); line[cut] = 0;
        if (draw) px_text(x, y, line, px, 0, fg, bg, 0);
        y += lh;
        s += cut;
        if (*s == '\n') s++;
        else while (*s == ' ') s++;
    }
    return y - y0;
}

prect_t stage_card(stage_t *s, int w, int h)
{
    const pxui_theme_t *t = pxui_theme();
    if (w > s->W - 24) w = s->W - 24;
    if (h > s->H - 24) h = s->H - 24;
    prect_t r = { (s->W - w) / 2, (s->H - h) / 2, w, h };
    int rad = t->hc ? 0 : 18;
    if (!t->hc) {
        px_glass(r.x - 10, r.y - 4, w + 20, h + 22, rad + 10, 0x000000, 18);
        px_glass(r.x - 5, r.y - 1, w + 10, h + 12, rad + 5, 0x000000, 26);
        px_glass(r.x - 1, r.y - 1, w + 2, h + 2, rad + 1, 0xffffff, 46);
    } else px_fill(r.x - 2, r.y - 2, w + 4, h + 4, 0xffffff);
    px_round(r.x, r.y, w, h, rad, t->bg, WM_BG_HERE);
    return r;
}

prect_t stage_page(stage_t *s, const char *icon, const char *title, const char *sub,
                   int step, int n, prect_t *body)
{
    const pxui_theme_t *t = pxui_theme();
    int fp = s->fp, pad = fp * 2;
    prect_t c = stage_card(s, fp * 54, fp * 38);
    int y = c.y + pad, is = px_icon_size(fp * 3 + 8), x = c.x + pad;
    int k = icon ? wm_icon_find(icon) : -1;
    if (k >= 0) { px_icon(x, y, k, is, t->bg); x += is + fp; }
    int big = fp >= 18 ? 32 : 24;
    px_text(x, y - 2, title, big, 1, t->text, t->bg, c.x + c.w - pad - x);
    if (sub) px_text(x, y + px_text_h(big, 1), sub, fp, 0, t->muted, t->bg, c.x + c.w - pad - x);
    int hh = px_text_h(big, 1) + px_text_h(fp, 0);
    if (hh < is) hh = is;
    y += hh + fp;
    int bh = pxui_line_h() + 18;
    body->x = c.x + pad; body->y = y; body->w = c.w - 2 * pad;
    body->h = c.y + c.h - pad - bh - fp - y;
    /* the steps, bottom left: the one now is a pill */
    int d = fp / 2, dx = c.x + pad, dy = c.y + c.h - pad - bh / 2 - d / 2;
    for (int i = 0; i < n; i++) {
        int w = i == step ? d * 3 : d;
        px_round(dx, dy, w, d, d / 2, i == step ? t->accent : i < step ? gx_mix(t->bg, t->accent, 150) : t->raised, t->bg);
        dx += w + d;
    }
    return c;
}

int stage_buttons(prect_t c, const char *first, const char *second, int on, const pxui_in_t *in)
{
    int fp = pxui_theme()->px, pad = fp * 2, bh = pxui_line_h() + 18, r = 0;
    int w1 = pxui_text_w(first) + fp * 3; if (w1 < fp * 8) w1 = fp * 8;
    prect_t b = { c.x + c.w - pad - w1, c.y + c.h - pad - bh, w1, bh };
    if (pxui_button(b, first, 1, on, in)) r = 1;
    if (second) {
        int w2 = pxui_text_w(second) + fp * 3; if (w2 < fp * 7) w2 = fp * 7;
        prect_t b2 = { b.x - w2 - fp, b.y, w2, bh };
        if (pxui_button(b2, second, 0, 1, in)) r = 2;
    }
    if (in && !r) {
        if (on && (in->key == '\n' || in->key == '\r')) r = 1;
        if (second && in->key == 27) r = 2;
    }
    return r;
}

/* a person's circle: their first letter, a colour that stays theirs */
void stage_avatar(int cx, int cy, int r, const char *name)
{
    static const uint32_t col[8] = { 0x0a84ff, 0x5e5ce6, 0xbf5af2, 0xff375f, 0xff9f0a, 0x30b158, 0x32ade6, 0xac8e68 };
    uint32_t h = 7;
    for (const char *p = name; *p; p++) h = h * 31u + (uint8_t)*p;
    uint32_t c = col[h & 7u];
    px_round(cx - r, cy - r, 2 * r, 2 * r, r, c, WM_BG_HERE);
    char s[2] = { name[0] >= 'a' && name[0] <= 'z' ? (char)(name[0] - 32) : name[0] ? name[0] : '?', 0 };
    int px = r >= 44 ? 48 : r >= 28 ? 32 : r >= 18 ? 20 : 14;
    px_text(cx - px_text_w(s, px, 1) / 2, cy - px_text_h(px, 1) / 2, s, px, 1, 0xffffff, c, 0);
}

/* eight dots, one after the other brighter; t in ms */
void stage_spinner(int cx, int cy, int r, uint32_t t, uint32_t c)
{
    static const int8_t dx[8] = { 0, 7, 10, 7, 0, -7, -10, -7 }, dy[8] = { -10, -7, 0, 7, 10, 7, 0, -7 };
    int now = (int)(t / 90u) & 7, d = r / 3; if (d < 3) d = 3;
    for (int i = 0; i < 8; i++) {
        int age = (now - i) & 7;
        px_glass(cx + dx[i] * r / 10 - d / 2, cy + dy[i] * r / 10 - d / 2, d, d, d / 2, c, 255 - age * 28);
    }
}

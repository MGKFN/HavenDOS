/* shell/wallpapers.c -- v0.9.15: built-in wallpapers.

   Kyan's list, 7 Dec: "some build in wallpapers". They are drawn by code,
   not shipped as pictures: nothing added to the ISO, and sharp at whatever
   resolution the screen has. Integer arithmetic only, so they draw the
   same in any task; an ordered dither keeps the gradients from banding.

   The Wallpapers window (Start > System, and the desktop's right-click
   menu) shows them as thumbnails; a click sets one. The choice is kept in
   the config as "builtin:N" in the place a picture's path goes
   (cfg_wall_img), so the desktop draws it again at the next start. */
#include "../include/pxui.h"
#include "../include/wm.h"
#include "../include/string.h"
#include "../include/toast.h"

extern void *kmalloc(uint32_t size);
extern void  kfree(void *p);
extern const char *cfg_wall_img(void);
extern void  cfg_set_wall_img(const char *p);
extern int   cfg_save(void);
extern int   vga_wm_set_wallpaper(const uint32_t *img, int w, int h);
extern int   vga_wm_has_wallpaper(void);
extern int   vga_wm_lite(void);

#define WP_N 10
static const char *const WP_NAME[WP_N] = { "Haven", "Ember", "Ocean", "Aurora", "Dusk", "Paper",
                                          "Bloom", "Tide", "Glow", "Daylight" };
/* v0.9.19: the first four new ones (Kyan: "some default wallpaper",
   "nicer feeling, more premium"). Bloom is what a new desktop starts with. */
#define WP_DEFAULT 6

/* ── a little colour arithmetic, in 8.8 fixed point ───────────────── */
typedef struct { int r, g, b; } c3;                 /* 0..255*256 */
static c3 C(uint32_t rgb){ c3 c = { (int)((rgb >> 16) & 255) << 8, (int)((rgb >> 8) & 255) << 8, (int)(rgb & 255) << 8 }; return c; }
static c3 lerp(c3 a, c3 b, int t)                   /* t 0..256 */
{
    c3 c = { a.r + (b.r - a.r) * t / 256, a.g + (b.g - a.g) * t / 256, a.b + (b.b - a.b) * t / 256 };
    return c;
}
/* 0..256: how near (x,y) is to (cx,cy), falling off smoothly to 0 at r */
static int glow(int x, int y, int cx, int cy, int r)
{
    int dx = x - cx, dy = y - cy;
    int d2 = dx * dx + dy * dy, r2 = r * r;
    if (d2 >= r2) return 0;
    int a = (int)((int64_t)(r2 - d2) * 256 / r2);
    return a * a / 256;
}
/* sine, -256..256, of a phase 0..1023 (a parabola: smooth enough here) */
static int isin(int p)
{
    p &= 1023;
    int s = p < 512 ? 1 : -1, q = p & 511;            /* q: 0..511 */
    int v = q * (512 - q) / 256;                      /* 0..256 */
    return s * v;
}
static uint32_t out(c3 c, int x, int y)
{
    static const int B[4] = { 0, 128, 192, 64 };      /* a 2x2 ordered dither */
    int d = B[(y & 1) * 2 + (x & 1)];
    int r = (c.r + d) >> 8, g = (c.g + d) >> 8, b = (c.b + d) >> 8;
    r = r < 0 ? 0 : r > 255 ? 255 : r;
    g = g < 0 ? 0 : g > 255 ? 255 : g;
    b = b < 0 ? 0 : b > 255 ? 255 : b;
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

static uint32_t px_of(int n, int x, int y, int w, int h)
{
    int ty = y * 256 / (h ? h : 1), tx = x * 256 / (w ? w : 1);
    int big = w > h ? w : h;
    c3 c;
    switch (n) {
    default:
    case 0: /* Haven: graphite, an oxide glow low left, a blue one high right */
        c = lerp(C(0x1f2431), C(0x0c0f15), ty);
        c = lerp(c, C(0xb83d22), glow(x, y, w / 6, h * 11 / 10, big * 7 / 10) * 110 / 256);
        c = lerp(c, C(0x2c5a8c), glow(x, y, w * 9 / 10, -h / 6, big * 6 / 10) * 90 / 256);
        break;
    case 1: /* Ember: warm dark, embers rising from below */
        c = lerp(C(0x241312), C(0x0b0909), ty);
        c = lerp(c, C(0xe2673f), glow(x, y, w / 2, h * 13 / 10, big * 8 / 10) * 150 / 256);
        c = lerp(c, C(0xf29e4c), glow(x, y, w / 3, h * 12 / 10, big * 4 / 10) * 110 / 256);
        c = lerp(c, C(0x7a1f3d), glow(x, y, w * 4 / 5, -h / 5, big * 6 / 10) * 80 / 256);
        break;
    case 2: { /* Ocean: deep blue, three soft swells */
        c = lerp(C(0x0d3550), C(0x03101b), ty);
        for (int k = 0; k < 3; k++) {
            int base = h * (55 + k * 14) / 100;
            int crest = base + isin(tx * (3 + k) + k * 300) * h / (12 * 256);
            if (y > crest) {
                int depth = (y - crest) * 256 / (h / 3 + 1); if (depth > 256) depth = 256;
                c = lerp(c, k == 0 ? C(0x1c6f8a) : k == 1 ? C(0x135a78) : C(0x0a3a55), (256 - depth / 2) * (50 + k * 30) / 256);
            }
        }
        c = lerp(c, C(0x7fd6e0), glow(x, y, w * 3 / 4, h / 8, big / 3) * 60 / 256);
        break; }
    case 3: { /* Aurora: night, green to violet curtains */
        c = lerp(C(0x08101e), C(0x02040a), ty);
        for (int k = 0; k < 2; k++) {
            int centre = h * (30 + k * 12) / 100 + isin(tx * (2 + k) + k * 400) * h / (9 * 256);
            int dist = y - centre; if (dist < 0) dist = -dist * 3;   /* sharp top, long fall */
            int span = h / 5;
            if (dist < span) {
                int a = (span - dist) * 256 / span; a = a * a / 256;
                int u = (tx + k * 90) & 255, tri = u < 128 ? u * 2 : (255 - u) * 2;   /* no seam */
                c3 col = lerp(C(0x3ee6a0), C(0x8a5cf0), tri);
                c = lerp(c, col, a * (k ? 120 : 170) / 256);
            }
        }
        /* a few stars */
        {   uint32_t hsh = (uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u;
            hsh ^= hsh >> 13; hsh *= 0x5bd1e995u; hsh ^= hsh >> 15;
            if (hsh % 1400u == 0 && ty < 170) c = lerp(c, C(0xffffff), 120 + (int)(hsh >> 24) / 2); }
        break; }
    case 4: { /* Dusk: sunset sky, three hills */
        if (ty < 150) c = lerp(C(0x2b1b4a), C(0xc2543a), ty * 256 / 150);
        else          c = lerp(C(0xc2543a), C(0xf2a65a), (ty - 150) * 256 / 106);
        c = lerp(c, C(0xffd39a), glow(x, y, w * 2 / 3, h * 62 / 100, big / 4) * 170 / 256);
        static const uint32_t hill[3] = { 0x5a2a4a, 0x3a1c3a, 0x1e1026 };
        for (int k = 0; k < 3; k++) {
            int top = h * (62 + k * 10) / 100 + isin(tx * (2 + k) + k * 250) * h / ((14 - k * 3) * 256);
            if (y >= top) c = C(hill[k]);
        }
        break; }
    case 6: /* Bloom: soft colour clouds on deep blue, like a lit glass */
        c = lerp(C(0x101a3a), C(0x070a18), ty);
        c = lerp(c, C(0x3b6cf2), glow(x, y, w / 5, h / 4, big * 6 / 10) * 200 / 256);
        c = lerp(c, C(0xc14bd9), glow(x, y, w * 7 / 10, h * 3 / 10, big * 5 / 10) * 170 / 256);
        c = lerp(c, C(0xff7a59), glow(x, y, w * 6 / 10, h * 11 / 10, big * 6 / 10) * 190 / 256);
        c = lerp(c, C(0x2ec5d3), glow(x, y, w / 10, h, big * 4 / 10) * 120 / 256);
        c = lerp(c, C(0xffffff), glow(x, y, w * 45 / 100, h * 45 / 100, big / 4) * 30 / 256);
        break;
    case 7: { /* Tide: layered waves, violet into blue, each lit along its top */
        c = lerp(C(0x1b1446), C(0x0a1030), ty);
        static const uint32_t lay[5] = { 0x3a2a8c, 0x3346b0, 0x2a5fc8, 0x2a7ad6, 0x3aa0e0 };
        for (int k = 0; k < 5; k++) {
            int top = h * (28 + k * 14) / 100 + isin(tx * (2 + (k & 1)) + k * 180) * h / ((10 + k * 2) * 256);
            if (y >= top) {
                int d = y - top;
                c = lerp(C(lay[k]), C(0x0a0f2a), ty * 3 / 4);
                if (d < h / 60 + 2) c = lerp(c, C(0xffffff), (h / 60 + 2 - d) * 60 / (h / 60 + 2));
            }
        }
        break; }
    case 8: { /* Glow: graphite with one ribbon of light */
        c = lerp(C(0x16171c), C(0x0b0b0f), ty);
        int centre = h / 2 + isin(tx * 2 + 700) * h / (5 * 256);
        int dist = y - centre; if (dist < 0) dist = -dist;
        int span = h / 4;
        if (dist < span) {
            int a = (span - dist) * 256 / span; a = a * a / 256;
            c3 col = lerp(C(0xff9f0a), C(0xff375f), tx);
            c = lerp(c, col, a * 170 / 256);
        }
        c = lerp(c, C(0x5e5ce6), glow(x, y, w, 0, big * 5 / 10) * 90 / 256);
        break; }
    case 9: /* Daylight: for light mode -- airy blue, a warm light */
        c = lerp(C(0xdbe9fb), C(0xf5f1ea), ty);
        c = lerp(c, C(0x8fb8f2), glow(x, y, 0, 0, big * 7 / 10) * 160 / 256);
        c = lerp(c, C(0xffd2a8), glow(x, y, w, h, big * 6 / 10) * 150 / 256);
        c = lerp(c, C(0xc6b6f2), glow(x, y, w * 8 / 10, h / 6, big * 3 / 10) * 100 / 256);
        break;
    case 5: /* Paper: the studio's cream, a faint oxide corner */
        c = lerp(C(0xf4ecd8), C(0xe6d9bc), (ty + tx) / 2);
        c = lerp(c, C(0xa8321c), glow(x, y, w + w / 10, h + h / 10, big * 6 / 10) * 70 / 256);
        break;
    }
    return out(c, x, y);
}

static void draw(int n, uint32_t *img, int w, int h)
{
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            img[y * w + x] = px_of(n, x, y, w, h);
}

/* the wallpaper n, at the screen's size; 0 on success */
int wallpaper_builtin_apply(int n)
{
    if (n < 0 || n >= WP_N) return -1;
    int w = vga_screen_w(), h = vga_screen_h();
    /* v0.9.19.3: whole pages when the heap has no 4 MB in one piece --
       after a while of use, Light -> Dark found none, and the Daylight
       wallpaper stayed behind the dark desktop */
    extern void *pmm_alloc_big(uint32_t pages);
    extern void  pmm_free_big(void *p, uint32_t pages);
    uint32_t pg = ((uint32_t)(w * h * 4) + 4095u) / 4096u;
    int big = 0;
    uint32_t *img = (uint32_t *)kmalloc((uint32_t)(w * h * 4));
    if (!img) { img = (uint32_t *)pmm_alloc_big(pg); big = 1; }
    if (!img) return -1;
    draw(n, img, w, h);
    int r = vga_wm_set_wallpaper(img, w, h);
    if (big) pmm_free_big(img, pg); else kfree(img);
    return r;
}

/* v0.9.19: the first start of a desktop gets a wallpaper (once: if the
   person then chooses none, that is kept) */
int wallpaper_default_once(void)
{
    extern int  cfg_wall_set(void);
    extern void cfg_set_wall_set(int v);
    const char *p = cfg_wall_img();
    if (cfg_wall_set() || (p && p[0])) return 0;
    cfg_set_wall_set(1);
    char b[12] = "builtin:"; b[8] = (char)('0' + WP_DEFAULT); b[9] = 0;
    cfg_set_wall_img(b);
    cfg_save();
    return 1;
}

/* v0.9.15.1: for Settings > Appearance */
int wallpaper_builtin_count(void){ return WP_N; }
const char *wallpaper_builtin_name(int n){ return n >= 0 && n < WP_N ? WP_NAME[n] : ""; }

/* "builtin:N" -> N, else -1 */
int wallpaper_builtin_of(const char *p)
{
    if (!p || strncmp(p, "builtin:", 8) || p[8] < '0' || p[8] > '9') return -1;
    return p[8] - '0';
}

/* ── the window ─────────────────────────────────────────────────────── */
static uint32_t *g_thumb[WP_N];
#define TW 240
#define TH 135

void app_wallpapers(void)
{
    pxui_in_t in; memset(&in, 0, sizeof in);
    if (!pxui_begin()) {
        extern void vga_clear(void); extern void vga_puts(const char *); extern int keyboard_waitchar(void);
        vga_clear(); vga_puts("Wallpapers draws in pixels: open it from the desktop. Press a key.");
        keyboard_waitchar(); return;
    }
    pxui_end();
    for (int i = 0; i < WP_N; i++)
        if (!g_thumb[i] && (g_thumb[i] = (uint32_t *)kmalloc(TW * TH * 4))) draw(i, g_thumb[i], TW, TH);
    for (;;) {
        if (!pxui_begin()) break;
        const pxui_theme_t *t = pxui_theme();
        int W = pxui_w(), H = pxui_h(), lh = pxui_line_h(), pad = 16;
        px_fill(0, 0, W, H, t->bg);
        pxui_text_px(pad, pad, "Wallpapers", lh + 8, 1, t->text, t->bg, W / 2);
        pxui_text(pad, pad + lh + 14, vga_wm_lite() ? "Best performance is on (Settings > Display): no wallpaper is drawn."
                                                     : "Click one to put it on the desktop.",
                  t->muted, t->bg, W - 2 * pad);
        int cur = wallpaper_builtin_of(cfg_wall_img());
        /* v0.9.15: the tiles shrink until all of them fit the window --
           at its first size the "None" tile was cut off at the bottom */
        int gy = pad * 2 + lh * 2 + 20, tw = TW, th = TH, cols, rows;
        for (;;) {
            cols = (W - pad) / (tw + pad); if (cols < 1) cols = 1; if (cols > 4) cols = 4;
            rows = (WP_N + 1 + cols - 1) / cols;
            if (gy + rows * (th + lh + pad + 8) <= H || tw <= 96) break;
            tw -= 16; th = tw * 9 / 16;
        }
        int gx = (W - cols * (tw + pad) + pad) / 2;
        int hit = -2;
        for (int i = 0; i <= WP_N; i++) {               /* the last one: the theme's own */
            int cx = gx + (i % cols) * (tw + pad), cy = gy + (i / cols) * (th + lh + pad + 8);
            prect_t r = { cx - 3, cy - 3, tw + 6, th + 6 };
            int on = i < WP_N ? cur == i : cur < 0 && !vga_wm_has_wallpaper();
            if (on) px_fill(r.x, r.y, r.w, r.h, t->accent);
            else if (pxui_hit(r, &in)) px_fill(r.x, r.y, r.w, r.h, t->border);
            if (i < WP_N && g_thumb[i]) {
                uint32_t *cv; int cw, ch;
                cv = vga_wm_canvas(&cw, &ch);
                for (int y = 0; y < th && cy + y < ch; y++)
                    for (int x = 0; x < tw && cx + x < cw; x++)
                        cv[(cy + y) * cw + cx + x] = g_thumb[i][(y * TH / th) * TW + x * TW / tw];
            } else {
                px_fill(cx, cy, tw, th, t->panel);
                pxui_text(cx + 16, cy + th / 2 - lh / 2, "The theme's colours", t->muted, t->panel, tw - 32);
            }
            pxui_text(cx, cy + th + 8, i < WP_N ? WP_NAME[i] : "None", t->text, t->bg, tw);
            if (in.pressed && pxui_hit(r, &in)) hit = i;
        }
        pxui_present();
        pxui_end();
        if (hit >= 0) {
            memset(&in, 0, sizeof in);
            if (hit == WP_N) { vga_wm_set_wallpaper(0, 0, 0); cfg_set_wall_img(""); cfg_save(); toast_info("Wallpaper: the theme's colours"); }
            else if (vga_wm_lite()) toast_warning("Best performance is on: turn it off in Settings > Display first");
            else if (wallpaper_builtin_apply(hit)) toast_error("Not enough memory for a wallpaper");
            else {
                char p[16]; strcpy(p, "builtin:"); p[8] = (char)('0' + hit); p[9] = 0;
                cfg_set_wall_img(p); cfg_save();
                char m[48]; strcpy(m, "Wallpaper: "); strcat(m, WP_NAME[hit]); toast_success(m);
            }
            continue;
        }
        if (pxui_wait(&in) == 0x1B) break;
    }
}

/* shell/images.c -- Images: look at pictures (v0.9.10), and turn, cut and
 * resize them (v0.9.21). PNG, BMP, and since v0.9.21 JPEG and GIF.
 *
 * Kyan, 25 Nov: "maybe add image and screenshot support". The first app
 * made only of the pixel building blocks (shell/pxui.c): its window is
 * its own canvas, of whatever size the window is -- no cells, no zoom.
 *
 *   left     the pictures HavenDOS can find: Pictures (where the PrtSc
 *            key saves), the USB stick's Pictures and its top folder,
 *            and the system disk's top folder
 *   top      Refresh  Fit  -  +  1:1  Set as wallpaper / Remove wallpaper
 *   middle   the picture: fitted to the window, or at a zoom; dragged
 *            with the mouse or moved with the arrow keys when it is
 *            bigger than the window
 *   bottom   its name, size and zoom
 *
 * Keys: Up/Down choose (with the list focused), Tab between the list and
 * the picture, + - 0 (fit) 1 (1:1), W wallpaper, R refresh, Esc closes.
 *
 * Edit (E): the toolbar changes to Turn left, Turn right, Flip, Crop,
 * Resize, Undo, and Save a copy. The file itself is never written to: what
 * was done is a list, and undo is the picture read again and the list done
 * again without its last step.
 */
#include "../include/pxui.h"
#include "../include/png.h"
#include "../include/wm.h"
#include "../include/vga.h"
#include "../include/keys.h"
#include "../include/toast.h"
#include "../include/string.h"
#include "../include/jpeg.h"
#include "../include/photoedit.h"

extern void *kmalloc(size_t size);
extern int   vfs_write(const char *name, const char *data, uint32_t size);
extern int   vfs_exists(const char *name);
extern int   vfs_mkdir(const char *name);
extern void  kfree(void *p);
extern int   chrome_take_close(void);
extern int   vfs_read(const char *name, char *buf, uint32_t bufsz);
extern int   vfs_file_size(const char *name);
extern void  vfs_list_dir(const char *dir, void (*cb)(const char*, int, uint32_t));
extern int   usbv_present(void);
extern void  cfg_set_wall_img(const char *p);
extern const char *cfg_wall_img(void);
extern void  cfg_save(void);
extern int   ui_desk_pattern(void);
extern void  ui_set_desk_pattern(int on);

#define IM_MAX 96
#include "../include/fmpath.h"
static char   g_path[IM_MAX][FM_PATH];
static char   g_name[IM_MAX][48];
static uint32_t g_size[IM_MAX];
static const char *g_label[IM_MAX];
static int    g_n;
static const char *g_dir;

static int ends_with(const char *s, const char *e)
{
    int n = (int)strlen(s), m = (int)strlen(e);
    if (n < m) return 0;
    for (int i = 0; i < m; i++) {
        char a = s[n - m + i], b = e[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
        if (a != b) return 0;
    }
    return 1;
}
static void found(const char *name, int is_dir, uint32_t size)
{
    if (is_dir || g_n >= IM_MAX) return;
    if (!ends_with(name, ".png") && !ends_with(name, ".bmp") && !ends_with(name, ".jpg") && !ends_with(name, ".jpeg") && !ends_with(name, ".gif")) return;
    char *p = g_path[g_n];
    p[0] = 0;
    if (g_dir[0]) { strncpy(p, g_dir, FM_PATH - 2); p[FM_PATH - 2] = 0; strcat(p, "/"); }
    strncat(p, name, FM_PATH - 1 - strlen(p));
    strncpy(g_name[g_n], name, 47); g_name[g_n][47] = 0;
    for (int i = 0; i < g_n; i++) if (!strcmp(g_path[i], p)) return;     /* twice */
    g_size[g_n] = size;
    g_label[g_n] = g_name[g_n];
    g_n++;
}
static void scan(void)
{
    static char home[64];
    extern void screenshot_dir(char *out);
    static const char *dirs[] = { home, "Pictures", "" };
    screenshot_dir(home);
    g_n = 0;
    for (unsigned i = 0; i < sizeof dirs / sizeof dirs[0]; i++) { g_dir = dirs[i]; vfs_list_dir(dirs[i], found); }
    if (usbv_present()) {
        g_dir = "/usb/Pictures"; vfs_list_dir("/usb/Pictures", found);
        g_dir = "/usb"; vfs_list_dir("/usb", found);
    }
}

/* v0.9.13: a picture to open first -- Files and the desktop ask for one */
static char g_open_next[FM_PATH];
void images_set_open(const char *path) { strncpy(g_open_next, path ? path : "", sizeof g_open_next - 1); }
int  images_take_open(char *path) { int r = g_open_next[0] != 0; strcpy(path, g_open_next); g_open_next[0] = 0; return r; }      /* for ring 3 */
static int open_next_index(void)
{
    if (!g_open_next[0]) return 0;
    const char *p = g_open_next[0] == '/' && strncmp(g_open_next, "/usb", 4) ? g_open_next + 1 : g_open_next;
    int i;
    for (i = 0; i < g_n; i++) if (!strcmp(g_path[i], p)) break;
    if (i == g_n && g_n < IM_MAX) {
        const char *base = p;
        for (const char *q = p; *q; q++) if (*q == '/') base = q + 1;
        strncpy(g_path[g_n], p, FM_PATH - 1); g_path[g_n][FM_PATH - 1] = 0;
        strncpy(g_name[g_n], base, 47); g_name[g_n][47] = 0;
        g_size[g_n] = 0; g_label[g_n] = g_name[g_n];
        i = g_n++;
    }
    g_open_next[0] = 0;
    return i < g_n ? i : 0;
}

/* the picture */
static uint32_t *g_img; static int g_iw, g_ih, g_cur = -1;
static char g_err[96];
static int  g_zoom;                  /* 0: fit; else percent */
static int  g_panx, g_pany;

static void load(int i)
{
    if (g_img) { kfree(g_img); g_img = 0; }
    g_err[0] = 0; g_cur = i; g_zoom = 0; g_panx = g_pany = 0;
    if (i < 0 || i >= g_n) return;
    int have = g_size[i] ? (int)g_size[i] : vfs_file_size(g_path[i]);      /* 0: opened from a folder that scan() does not list */
    if (have <= 0) { strcpy(g_err, have ? "Could not read this file." : "This file is empty."); return; }
    uint32_t n = (uint32_t)have;
    if (n > 48u * 1024u * 1024u) { strcpy(g_err, "This file is too big (over 48 MB)."); return; }
    uint8_t *f = (uint8_t *)kmalloc(n + 1);
    if (!f) { strcpy(g_err, "Not enough memory to read this file."); return; }
    int got = vfs_read(g_path[i], (char *)f, n);
    if (got <= 0) { kfree(f); strcpy(g_err, "Could not read this file."); return; }
    g_img = image_decode(f, (uint32_t)got, &g_iw, &g_ih, pxui_theme()->bg);
    kfree(f);
    if (!g_img) { strcpy(g_err, "Cannot show it: "); strncat(g_err, png_error ? png_error : "unknown", 70); }
}

/* ── Edit ────────────────────────────────────────────────────────────── */
#define OPS 64
static int     g_edit, g_ops, g_crop, g_saved;     /* g_saved: how many steps the last copy has */
static pe_op_t g_op[OPS];
static prect_t g_cut;                              /* what Crop keeps, in the picture's pixels */
static prect_t g_at; static int64_t g_k = 1024;    /* where blit() put the picture, and its scale */

static void step(int what, int a, int b, int c, int d)
{
    if (!g_img) return;
    if (g_ops >= OPS) { toast_warning("That is 64 steps: save a copy, then go on with it"); return; }
    pe_op_t o = { what, a, b, c, d };
    if (pe_do(&g_img, &g_iw, &g_ih, &o)) { toast_error("Not enough memory for that"); return; }
    if (g_saved > g_ops) g_saved = -1;
    g_op[g_ops++] = o; g_zoom = 0;
}
static void undo(void)
{
    if (!g_ops) return;
    int n = g_ops - 1;
    load(g_cur);
    for (int i = 0; i < n && g_img; i++) if (pe_do(&g_img, &g_iw, &g_ih, &g_op[i])) { n = i; toast_error("Not enough memory to undo just one step"); break; }
    g_ops = g_img ? n : 0;
}
static int numtext(char *o, int v) { char r[12]; int j = 0, k = 0; do { r[j++] = (char)('0' + v % 10); v /= 10; } while (v); while (j) o[k++] = r[--j]; o[k] = 0; return k; }
static void resize_menu(int x, int y)
{
    static const int pct[] = { 75, 50, 25 };
    char t[5][48]; const char *m[5];
    for (int i = 0; i < 3; i++) {
        int k = numtext(t[i], pct[i]); strcpy(t[i] + k, "%   "); k += 4;
        k += numtext(t[i] + k, pe_other(g_iw, 100, pct[i])); strcpy(t[i] + k, " x "); k += 3; numtext(t[i] + k, pe_other(g_ih, 100, pct[i]));
        m[i] = t[i];
    }
    m[3] = "Another width..."; m[4] = "Another height...";
    int c = pxui_menu(x, y, m, 5);
    if (c < 0) return;
    if (c < 3) { step(PE_RESIZE, pe_other(g_iw, 100, pct[c]), pe_other(g_ih, 100, pct[c]), 0, 0); return; }
    char b[8]; int v = 0;
    numtext(b, c == 3 ? g_iw : g_ih);
    if (!pxui_prompt("Resize", c == 3 ? "Width in pixels. The height follows." : "Height in pixels. The width follows.", b, sizeof b, 0)) return;
    for (char *p = b; *p >= '0' && *p <= '9'; p++) v = v * 10 + *p - '0';
    int nw = c == 3 ? v : pe_other(g_iw, g_ih, v), nh = c == 3 ? pe_other(g_ih, g_iw, v) : v;
    if (v < 1 || nw > 8192 || nh > 8192) { toast_warning("A side is 1 to 8192 pixels"); return; }
    step(PE_RESIZE, nw, nh, 0, 0);
}
/* "photo (edited).jpg" beside it; in Pictures when that place can't be
   written to. A JPEG stays one, everything else becomes a PNG. */
static int save_copy(void)
{
    extern void screenshot_dir(char *out);
    extern int vfs_using_fat16(void);
    static char p[FM_PATH + 32]; static char pics[64];
    if (!g_img) return 0;
    const char *from = g_path[g_cur];
    int jpg = ends_with(from, ".jpg") || ends_with(from, ".jpeg");
    uint32_t n = 0; uint8_t *f = jpg ? jpeg_encode(g_img, g_iw, g_ih, g_iw, 92, &n) : png_encode(g_img, g_iw, g_ih, g_iw, &n);
    if (!f) { toast_error("Not enough memory to save it"); return 0; }
    int done = 0, base = 0;
    for (int i = 0; from[i]; i++) if (from[i] == '/') base = i + 1;
    screenshot_dir(pics);
    for (int place = 0; place < 2 && !done; place++) {
        int short83 = !place ? strncmp(from, "/usb", 4) && vfs_using_fat16() : vfs_using_fat16();
        if (place) vfs_mkdir(pics);
        for (int t = 1; t < 1000; t++) {
            int k = 0;
            if (place) { strcpy(p, pics); k = (int)strlen(p); p[k++] = '/'; } else { memcpy(p, from, (size_t)base); k = base; }
            if (short83) { memcpy(p + k, "EDIT", 4); k += 4; k += numtext(p + k, t); }
            else {
                int e = (int)strlen(from); while (e > base && from[e] != '.') e--;
                if (e == base) e = (int)strlen(from);
                if (k + e - base > FM_PATH - 24) break;
                memcpy(p + k, from + base, (size_t)(e - base)); k += e - base;
                strcpy(p + k, " (edited"); k += 8;
                if (t > 1) { p[k++] = ' '; k += numtext(p + k, t); }
                p[k++] = ')';
            }
            strcpy(p + k, jpg ? ".jpg" : ".png");
            if (vfs_exists(p) > 0) continue;
            done = vfs_write(p, (const char *)f, n) == (int)n;
            break;
        }
    }
    kfree(f);
    if (!done) { toast_error("Could not write the copy: is there room?"); return 0; }
    char m[FM_PATH + 48]; strcpy(m, "Saved as "); strncat(m, p, FM_PATH + 32); toast_success(m);
    g_saved = g_ops;
    return 1;
}
/* 1: gone on without the changes, or there are none that no copy has */
static int may_leave(void)
{
    static const char *const b[] = { "Save a copy", "Don't save", "Go back" };
    if (!g_edit || !g_ops || g_saved == g_ops) return 1;
    int c = pxui_dialog("Images", "Save a copy with your changes?", b, 3);
    return c == 0 ? save_copy() : c == 1;
}
static void edit_end(void) { g_edit = g_ops = g_crop = 0; g_saved = 0; }

/* the frame of Crop: eight handles, and the whole of it moves */
static int g_grab = -1, g_gx, g_gy; static prect_t g_was;
static void crop_frame(uint32_t *cv, int cw, prect_t v, const pxui_in_t *in)
{
    const pxui_theme_t *t = pxui_theme();
    int x0 = g_at.x + (int)(g_cut.x * g_k / 1024), y0 = g_at.y + (int)(g_cut.y * g_k / 1024);
    int x1 = g_at.x + (int)((g_cut.x + g_cut.w) * g_k / 1024), y1 = g_at.y + (int)((g_cut.y + g_cut.h) * g_k / 1024);
    if (in->pressed && pxui_hit(v, in)) {
        int near = 12, l = in->mx > x0 - near && in->mx < x0 + near, r = in->mx > x1 - near && in->mx < x1 + near;
        int u = in->my > y0 - near && in->my < y0 + near, d = in->my > y1 - near && in->my < y1 + near;
        int inx = in->mx > x0 - near && in->mx < x1 + near, iny = in->my > y0 - near && in->my < y1 + near;
        if (l && r) l = in->mx < (x0 + x1) / 2, r = !l;
        if (u && d) u = in->my < (y0 + y1) / 2, d = !u;
        g_grab = inx && iny ? (l ? 1 : 0) | (r ? 2 : 0) | (u ? 4 : 0) | (d ? 8 : 0) : -1;
        g_gx = in->mx; g_gy = in->my; g_was = g_cut;
    }
    if (!in->down) g_grab = -1;
    if (g_grab >= 0) {
        int dx = (int)((int64_t)(in->mx - g_gx) * 1024 / g_k), dy = (int)((int64_t)(in->my - g_gy) * 1024 / g_k);
        int l = g_was.x, r = l + g_was.w, u = g_was.y, d = u + g_was.h;
        if (!g_grab) {
            if (l + dx < 0) dx = -l;
            if (r + dx > g_iw) dx = g_iw - r;
            if (u + dy < 0) dy = -u;
            if (d + dy > g_ih) dy = g_ih - d;
            l += dx; r += dx; u += dy; d += dy;
        }
        if (g_grab & 1) { l += dx; if (l > r - 1) l = r - 1; if (l < 0) l = 0; }
        if (g_grab & 2) { r += dx; if (r < l + 1) r = l + 1; if (r > g_iw) r = g_iw; }
        if (g_grab & 4) { u += dy; if (u > d - 1) u = d - 1; if (u < 0) u = 0; }
        if (g_grab & 8) { d += dy; if (d < u + 1) d = u + 1; if (d > g_ih) d = g_ih; }
        g_cut = (prect_t){ l, u, r - l, d - u };
        x0 = g_at.x + (int)(l * g_k / 1024); x1 = g_at.x + (int)(r * g_k / 1024);
        y0 = g_at.y + (int)(u * g_k / 1024); y1 = g_at.y + (int)(d * g_k / 1024);
    }
    for (int y = g_at.y; y < g_at.y + g_at.h; y++) {               /* what goes is darker */
        if (y < v.y || y >= v.y + v.h) continue;
        uint32_t *row = cv + (size_t)y * (size_t)cw; int in_y = y >= y0 && y < y1;
        for (int x = g_at.x; x < g_at.x + g_at.w; x++) if (!(in_y && x >= x0 && x < x1)) row[x] = row[x] >> 2 & 0x3F3F3F;
    }
    px_fill(x0, y0, x1 - x0, 2, 0xFFFFFF); px_fill(x0, y1 - 2, x1 - x0, 2, 0xFFFFFF);
    px_fill(x0, y0, 2, y1 - y0, 0xFFFFFF); px_fill(x1 - 2, y0, 2, y1 - y0, 0xFFFFFF);
    for (int i = 0; i < 9; i++) {
        if (i == 4) continue;
        int hx = i % 3 == 0 ? x0 : i % 3 == 1 ? (x0 + x1) / 2 : x1, hy = i / 3 == 0 ? y0 : i / 3 == 1 ? (y0 + y1) / 2 : y1;
        px_fill(hx - 5, hy - 5, 10, 10, t->accent); px_fill(hx - 3, hy - 3, 6, 6, 0xFFFFFF);
    }
}

/* the picture into the view rectangle of the canvas, scaled */
static void blit(uint32_t *cv, int cw, prect_t v, int *shown_scale)
{
    const pxui_theme_t *t = pxui_theme();
    px_fill(v.x, v.y, v.w, v.h, t->panel);
    if (!g_img) return;
    /* scale, in 1/1024ths */
    int64_t k;
    if (!g_zoom) {
        int64_t a = (int64_t)v.w * 1024 / g_iw, b = (int64_t)v.h * 1024 / g_ih;
        k = a < b ? a : b;
        if (k > 1024 && (g_iw < 64 || g_ih < 64)) ; else if (k > 1024) k = 1024;   /* fit never blows a picture up */
        if (k < 1) k = 1;
    } else k = (int64_t)g_zoom * 1024 / 100;
    *shown_scale = (int)(k * 100 / 1024);
    int dw = (int)((int64_t)g_iw * k / 1024), dh = (int)((int64_t)g_ih * k / 1024);
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;
    /* pan only when bigger than the view */
    int maxx = dw > v.w ? dw - v.w : 0, maxy = dh > v.h ? dh - v.h : 0;
    if (g_panx < 0) g_panx = 0;
    if (g_pany < 0) g_pany = 0;
    if (g_panx > maxx) g_panx = maxx;
    if (g_pany > maxy) g_pany = maxy;
    int ox = dw < v.w ? v.x + (v.w - dw) / 2 : v.x - g_panx;
    int oy = dh < v.h ? v.y + (v.h - dh) / 2 : v.y - g_pany;
    g_at = (prect_t){ ox, oy, dw, dh }; g_k = k;
    int y0 = oy < v.y ? v.y : oy, y1 = oy + dh > v.y + v.h ? v.y + v.h : oy + dh;
    int x0 = ox < v.x ? v.x : ox, x1 = ox + dw > v.x + v.w ? v.x + v.w : ox + dw;
    int shrink = k < 1024;
    for (int y = y0; y < y1; y++) {
        uint32_t sy = (uint32_t)((int64_t)(y - oy) * 1024 / k), sy2 = sy;
        if (sy >= (uint32_t)g_ih) sy = (uint32_t)g_ih - 1;
        if (shrink) { sy2 = (uint32_t)(((int64_t)(y - oy) * 1024 + 512) / k); if (sy2 >= (uint32_t)g_ih) sy2 = sy; }
        uint32_t *row = cv + (uint32_t)y * (uint32_t)cw;
        const uint32_t *a = g_img + sy * (uint32_t)g_iw, *b = g_img + sy2 * (uint32_t)g_iw;
        for (int x = x0; x < x1; x++) {
            uint32_t sx = (uint32_t)((int64_t)(x - ox) * 1024 / k);
            if (sx >= (uint32_t)g_iw) sx = (uint32_t)g_iw - 1;
            if (!shrink) { row[x] = a[sx]; continue; }
            uint32_t sx2 = (uint32_t)(((int64_t)(x - ox) * 1024 + 512) / k);
            if (sx2 >= (uint32_t)g_iw) sx2 = sx;
            uint32_t p = a[sx], q = a[sx2], r = b[sx], s = b[sx2];
            row[x] = ((((p >> 16) & 255) + ((q >> 16) & 255) + ((r >> 16) & 255) + ((s >> 16) & 255)) / 4 << 16)
                   | ((((p >> 8) & 255) + ((q >> 8) & 255) + ((r >> 8) & 255) + ((s >> 8) & 255)) / 4 << 8)
                   | (((p & 255) + (q & 255) + (r & 255) + (s & 255)) / 4);
        }
    }
}

#ifndef RING3_APP
/* the desktop's picture; path is what it is read from the next time */
int images_wall_set(const uint32_t *px, int w, int h, const char *path)
{
    if (vga_wm_lite() || vga_wm_set_wallpaper(px, w, h)) return -1;
    cfg_set_wall_img(path);
    if (ui_desk_pattern()) ui_set_desk_pattern(0);         /* the pattern's dots would be on top */
    cfg_save();
    return 0;
}
void images_wall_none(void)
{
    vga_wm_set_wallpaper(0, 0, 0);
    cfg_set_wall_img("");
    cfg_save();
}
#else
extern int  images_wall_set(const uint32_t *px, int w, int h, const char *path);
extern void images_wall_none(void);
#endif
static void set_wallpaper(void)
{
    if (!g_img) return;
    if (vga_wm_lite()) { toast_warning("Best performance is on (Settings -> Display): no wallpaper picture"); return; }
    if (images_wall_set(g_img, g_iw, g_ih, g_path[g_cur])) { toast_error("Not enough memory for a wallpaper this size"); return; }
    toast_success("Wallpaper set");
}
static void clear_wallpaper(void) { images_wall_none(); toast_info("Wallpaper removed"); }

extern int boot_is_classic(void);
void app_images(void)
{
    pxui_in_t in; memset(&in, 0, sizeof in);
    if (!pxui_begin()) {
        vga_clear();
        vga_puts("Images draws in pixels: open it from the desktop.\nPress a key.");
        { extern int keyboard_waitchar(void); keyboard_waitchar(); }
        return;
    }
    pxui_end();
    scan();
    int first = open_next_index();
    int sel = first, top = 0, focus = 0 /* 0 list, 1 picture */, dragging = 0, dx0 = 0, dy0 = 0, px0 = 0, py0 = 0;
    if (g_n) load(first);
    for (;;) {
        if (!pxui_begin()) break;
        const pxui_theme_t *t = pxui_theme();
        int W = pxui_w(), H = pxui_h(), lh = pxui_line_h(), bh = lh + 16, pad = 8;
        int sideW = W / 4 < 180 ? 180 : W / 4 > 300 ? 300 : W / 4;
        if (W < 520) sideW = W / 3;
        prect_t bar = { 0, 0, W, bh + 2 * pad }, side = { pad, bar.h, sideW, H - bar.h - lh - 2 * pad - pad };
        prect_t status = { 0, H - lh - 2 * pad, W, lh + 2 * pad };
        prect_t view = { side.x + side.w + pad, bar.h, W - side.w - 3 * pad, side.h };
        px_fill(0, 0, W, H, t->bg);
        /* the toolbar */
        int x = pad, act = 0;
        const char *labels[] = { "Refresh", "Fit", "-", "+", "1:1", "Edit" };
        int menux = 0;
        if (g_edit) {                            /* v0.9.21 */
            static const char *const tools[] = { "Turn left", "Turn right", "Flip", "Crop", "Resize", "Undo" };
            static const char *const crop[] = { "Cut", "Cancel" };
            for (int i = 0; i < (g_crop ? 2 : 6); i++) {
                const char *l = g_crop ? crop[i] : tools[i];
                int w = pxui_text_w(l) + (W < 900 ? 16 : 28); prect_t b = { x, pad, w, bh };
                if (pxui_button(b, l, g_crop && !i, g_img != 0 && (g_crop || i != 5 || g_ops > 0), &in)) { act = (g_crop ? 30 : 20) + i; menux = x; }
                x += w + 6;
            }
            if (!g_crop) {
                int w = pxui_text_w("Save a copy") + 28, w2 = pxui_text_w("Done") + 28;
                prect_t b = { W - pad - w, pad, w, bh }, b2 = { b.x - 6 - w2, pad, w2, bh };
                if (b2.x < x) { b2.x = x; b.x = x + w2 + 6; }
                if (pxui_button(b2, "Done", 0, 1, &in)) act = 40;
                if (pxui_button(b, "Save a copy", 1, g_img != 0 && g_ops > 0, &in)) act = 41;
            }
        } else for (int i = 0; i < 6; i++) {
            int w = pxui_text_w(labels[i]) + 28; if (w < bh) w = bh;
            prect_t b = { x, pad, w, bh };
            if (pxui_button(b, labels[i], 0, i == 0 || g_img != 0, &in)) act = i == 5 ? 8 : i + 1;
            x += w + 6;
        }
        if (!g_edit) {
            int has = vga_wm_has_wallpaper();
            const char *l = has && cfg_wall_img()[0] && g_cur >= 0 && !strcmp(cfg_wall_img(), g_path[g_cur]) ? "Remove wallpaper" : "Set as wallpaper";
            int w = pxui_text_w(l) + 28;
            prect_t b = { W - pad - w, pad, w, bh };
            /* v0.9.19.7: not in the Classic look, which has no picture wallpaper */
            if (!boot_is_classic() && b.x > x && pxui_button(b, l, 1, g_img != 0, &in)) act = l[0] == 'R' ? 7 : 6;
        }
        /* the list */
        if (g_n) {
            int was = sel;
            if (pxui_list(side, g_label, g_n, &sel, &top, focus == 0 && !g_crop, &in)) focus = 1;
            if (g_cur != sel && g_crop) sel = was;
            if (g_cur != sel) { if (may_leave()) { edit_end(); load(sel); } else sel = g_cur; pxui_end(); memset(&in, 0, sizeof in); continue; }
        } else {
            px_fill(side.x, side.y, side.w, side.h, t->field);
            pxui_text(side.x + 10, side.y + 10, "No pictures yet.", t->text, t->field, side.w - 20);
            pxui_text(side.x + 10, side.y + 14 + lh, "PrtSc takes one.", t->muted, t->field, side.w - 20);
        }
        if (in.pressed && pxui_hit(side, &in)) focus = 0;
        /* the picture */
        int scale = 100;
        {
            uint32_t *cv = vga_wm_canvas(0, 0);
            blit(cv, W, view, &scale);
            if (g_crop && g_img) crop_frame(cv, W, view, &in);
            if (!g_img && g_err[0]) pxui_text(view.x + 16, view.y + 16, g_err, t->text, t->panel, view.w - 32);
        }
        if (!g_crop && in.pressed && pxui_hit(view, &in)) { focus = 1; dragging = 1; dx0 = in.mx; dy0 = in.my; px0 = g_panx; py0 = g_pany; }
        if (!in.down) dragging = 0;
        if (dragging) { g_panx = px0 - (in.mx - dx0); g_pany = py0 - (in.my - dy0); }
        /* the status line */
        px_fill(status.x, status.y, status.w, status.h, t->panel);
        {
            char s[160]; s[0] = 0;
            if (g_cur >= 0 && g_cur < g_n) {
                strcat(s, g_path[g_cur]);
                if (g_img) {
                    char num[48]; int k = 0, v;
                    strcat(s, "    ");
                    v = g_iw; k = 0; { char r[12]; int j = 0; do { r[j++] = (char)('0' + v % 10); v /= 10; } while (v); while (j) num[k++] = r[--j]; }
                    num[k++] = ' '; num[k++] = 'x'; num[k++] = ' ';
                    v = g_ih; { char r[12]; int j = 0; do { r[j++] = (char)('0' + v % 10); v /= 10; } while (v); while (j) num[k++] = r[--j]; }
                    num[k++] = ' '; num[k++] = ' '; num[k++] = ' ';
                    v = scale; { char r[12]; int j = 0; do { r[j++] = (char)('0' + v % 10); v /= 10; } while (v); while (j) num[k++] = r[--j]; }
                    num[k++] = '%'; num[k] = 0;
                    strcat(s, num);
                    if (!g_zoom) strcat(s, " (fit)");
                }
                if (g_crop) { strcpy(s, "Cut out "); numtext(s + strlen(s), g_cut.w); strcat(s, " x "); numtext(s + strlen(s), g_cut.h); strcat(s, "    Drag the frame or its corners. Enter cuts, Esc goes back."); }
            } else strcat(s, "Pictures, the top folder and a USB stick are looked in");
            pxui_text(pad * 2, status.y + pad, s, t->muted, t->panel, W - 4 * pad);
        }
        pxui_present();
        pxui_end();

        if (act) memset(&in, 0, sizeof in);      /* the click is used: not again next frame */
        if (act == 1) { scan(); sel = 0; top = 0; load(g_n ? 0 : -1); continue; }
        if (act == 2) { g_zoom = 0; continue; }
        if (act == 3 || act == 4) { int z = g_zoom ? g_zoom : scale; z = act == 4 ? z * 5 / 4 + 1 : z * 4 / 5; g_zoom = z < 5 ? 5 : z > 1600 ? 1600 : z; continue; }
        if (act == 5) { g_zoom = 100; continue; }
        if (act == 6) { set_wallpaper(); continue; }
        if (act == 7) { clear_wallpaper(); continue; }
        if (act == 8) { edit_end(); g_edit = 1; focus = 1; continue; }
        if (act >= 20 && act <= 22) { step(act == 22 ? PE_FLIP : PE_TURN, act == 21, 0, 0, 0); continue; }
        if (act == 23) { g_crop = 1; g_zoom = 0; g_grab = -1; g_cut = (prect_t){ g_iw / 10, g_ih / 10, g_iw - g_iw / 10 * 2, g_ih - g_ih / 10 * 2 }; continue; }
        if (act == 24) { resize_menu(menux, pad + bh); continue; }
        if (act == 25) { undo(); continue; }
        if (act == 30) { g_crop = 0; step(PE_CROP, g_cut.x, g_cut.y, g_cut.w, g_cut.h); continue; }
        if (act == 31) { g_crop = 0; continue; }
        if (act == 40) { if (may_leave()) { int had = g_ops; edit_end(); if (had) load(g_cur); } continue; }
        if (act == 41) { if (save_copy()) { char keep[FM_PATH]; strcpy(keep, g_path[g_cur]); scan(); for (sel = 0; sel < g_n && strcmp(g_path[sel], keep); sel++) ; if (sel == g_n) { images_set_open(keep); sel = open_next_index(); } g_cur = sel; } continue; }

        int k = pxui_wait(&in);
        int shut = k == 0x1B && chrome_take_close();      /* the window's X, not the key */
        if (g_crop && !shut) {
            if (k == '\n' || k == '\r') { g_crop = 0; step(PE_CROP, g_cut.x, g_cut.y, g_cut.w, g_cut.h); }
            else if (k == 0x1B) { g_crop = 0; in.key = -1; }
            continue;
        }
        if (k == 0x1B) {
            if (!may_leave()) { memset(&in, 0, sizeof in); continue; }
            if (g_edit && !shut) { int had = g_ops; edit_end(); if (had) load(g_cur); in.key = -1; continue; }
            break;
        }
        if (g_edit) {
            if (k == 26) { undo(); continue; }                          /* Ctrl+Z */
            if (k == 19) { act = 0; if (g_ops) save_copy(); continue; }  /* Ctrl+S */
        } else if ((k == 'e' || k == 'E') && g_img) { edit_end(); g_edit = 1; focus = 1; continue; }
        if (k == '\t') { focus = !focus; continue; }
        if (k == '+' || k == '=') { int z = g_zoom ? g_zoom : scale; z = z * 5 / 4 + 1; g_zoom = z > 1600 ? 1600 : z; }
        else if (k == '-') { int z = g_zoom ? g_zoom : scale; z = z * 4 / 5; g_zoom = z < 5 ? 5 : z; }
        else if (k == '0') g_zoom = 0;
        else if (k == '1') g_zoom = 100;
        else if ((k == 'w' || k == 'W') && !boot_is_classic()) set_wallpaper();
        else if ((k == 'r' || k == 'R') && focus == 0 && !g_edit) { scan(); sel = 0; top = 0; load(g_n ? 0 : -1); }
        else if (focus == 1) {
            int st = 64;
            if (k == KEY_LEFT) g_panx -= st;
            if (k == KEY_RIGHT) g_panx += st;
            if (k == KEY_UP) g_pany -= st;
            if (k == KEY_DOWN) g_pany += st;
        }
        /* with the list focused, the key is the list's: it reads it from
           `in` when it is drawn next */
    }
    if (g_img) { kfree(g_img); g_img = 0; }
    g_cur = -1; edit_end();
}

#ifndef RING3_APP
/* v0.9.10: at the desktop's start -- Best performance, or the picture
   wallpaper set last time (read and decoded again: what is kept is its
   path, in the config) */
void images_desktop_start(void)
{
    extern int cfg_perf_mode(void);
    extern int vfs_exists(const char *name);
    { extern int cfg_night(void), cfg_night_warm(void); extern void vga_night_set(int, int);
      if (cfg_night()) vga_night_set(1, cfg_night_warm()); }          /* v0.9.19.2 */
    if (cfg_perf_mode()) { vga_wm_set_lite(1); return; }
    { extern int wallpaper_default_once(void); wallpaper_default_once(); }   /* v0.9.19 */
    const char *p = cfg_wall_img();
    if (!p || !p[0] || vga_wm_has_wallpaper()) return;
    {   /* v0.9.15: a built-in one is drawn, not read */
        extern int wallpaper_builtin_of(const char *p);
        extern int wallpaper_builtin_apply(int n);
        int n = wallpaper_builtin_of(p);
        if (n >= 0) { wallpaper_builtin_apply(n); return; }
    }
    /* the size: read in growing pieces (vfs has no stat that every
       filesystem answers) */
    uint32_t cap = 1u << 20;
    for (;;) {
        uint8_t *f = (uint8_t *)kmalloc(cap);
        if (!f) return;
        int n = vfs_read(p, (char *)f, cap);
        if (n < 0) { kfree(f); return; }
        if ((uint32_t)n < cap || cap >= 32u << 20) {
            int w, h;
            uint32_t *img = image_decode(f, (uint32_t)n, &w, &h, 0);
            kfree(f);
            if (img) { vga_wm_set_wallpaper(img, w, h); kfree(img); }
            return;
        }
        kfree(f); cap <<= 1;
    }
}
#endif

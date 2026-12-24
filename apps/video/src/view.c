/* view.c -- from the three planes of a film's picture to the window: turned
 * upright, any size, smooth. Only whole numbers, for 32-bit HavenDOS. */
#include "view.h"
#include <stdlib.h>
#include <string.h>

/* one plane, turned to the right by 0, 90, 180 or 270 degrees; packed */
static void turned(uint8_t *to, const uint8_t *s, int stride, int w, int h, int turn)
{
    if (!turn) { for (int y = 0; y < h; y++) memcpy(to + (size_t)y * (size_t)w, s + (ptrdiff_t)y * stride, (size_t)w); return; }
    int W = turn == 180 ? w : h, H = turn == 180 ? h : w;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++, to++) {
        int sx = turn == 90 ? y : turn == 180 ? w - 1 - x : w - 1 - y, sy = turn == 90 ? h - 1 - x : turn == 180 ? h - 1 - y : x;
        *to = s[(ptrdiff_t)sy * stride + sx];
    }
}
int keep(keep_t *k, const pic_t *p)
{
    size_t n = (size_t)p->w * (size_t)p->h; int cw = (p->w + 1) / 2, ch = (p->h + 1) / 2;
    size_t c = (size_t)cw * (size_t)ch, all = p->rgb ? n * 4 : n + 2 * c;
    if (all > k->cap) {
        free(k->mem); k->cap = 0; k->w = 0;
        if (!(k->mem = malloc(all))) return 0;
        k->cap = all;
    }
    int on = p->turn == 90 || p->turn == 270;
    k->w = on ? p->h : p->w; k->h = on ? p->w : p->h; k->hd = p->hd;
    if (p->rgb) { k->rgb = (uint32_t *)(void *)k->mem; memcpy(k->rgb, p->rgb, n * 4); return 1; }
    k->rgb = 0; k->y = k->mem; k->u = k->y + n; k->v = k->u + c;
    turned(k->y, p->y, p->ys, p->w, p->h, p->turn);
    turned(k->u, p->u, p->uvs, cw, ch, p->turn); turned(k->v, p->v, p->uvs, cw, ch, p->turn);
    return 1;
}
void keep_free(keep_t *k) { free(k->mem); memset(k, 0, sizeof *k); }

/* where pixel i of n lies among m: which one, and how far to the next, in 256ths */
static void where(int i, int n, int m, int *at, int *f)
{
    int64_t p = ((int64_t)(2 * i + 1) * m * 128) / n - 128;
    if (p < 0) p = 0;
    if (p > (int64_t)(m - 1) * 256) p = (int64_t)(m - 1) * 256;
    *at = (int)(p >> 8); *f = (int)(p & 255);
}
static void between(uint8_t *to, const uint8_t *s, int w, int h, int at, int f)      /* row at + f/256 */
{
    const uint8_t *a = s + (size_t)at * (size_t)w, *b = at + 1 < h ? a + w : a;
    if (!f) { memcpy(to, a, (size_t)w); return; }
    for (int x = 0; x < w; x++) to[x] = (uint8_t)((a[x] * (256 - f) + b[x] * f) >> 8);
}

typedef struct { int at; short f, f2; int at2; } col_t;
static uint8_t  clip[1024];             /* clip[v + 384]: v held to 0..255 */
static int ly[256], rv[256], gu[256], gv[256], bu[256], tables = -1;
static void coefficients(int hd)
{
    /* BT.601 and BT.709, 16..235 to 0..255, in 65536ths */
    static const int k[2][4] = { { 104597, 25675, 53279, 132201 }, { 117489, 13975, 34925, 138438 } };
    if (tables == hd) return;
    for (int i = 0; i < 1024; i++) clip[i] = (uint8_t)(i < 384 ? 0 : i > 639 ? 255 : i - 384);
    for (int i = 0; i < 256; i++) {
        ly[i] = 76309 * (i - 16) + 32768 + (384 << 16);
        rv[i] = k[hd][0] * (i - 128); gu[i] = -k[hd][1] * (i - 128); gv[i] = -k[hd][2] * (i - 128); bu[i] = k[hd][3] * (i - 128);
    }
    tables = hd;
}
static void draw_rgb(const keep_t *k, uint32_t *px, int stride, int w, int h, const col_t *c)
{
    for (int y = 0; y < h; y++, px += stride) {
        int at, f; where(y, h, k->h, &at, &f);
        const uint32_t *a = k->rgb + (size_t)at * (size_t)k->w, *b = at + 1 < k->h ? a + k->w : a;
        for (int x = 0; x < w; x++) {
            uint32_t i = (uint32_t)c[x].at, j = i + ((int)i + 1 < k->w), g = (uint32_t)c[x].f, v = (uint32_t)f;
            #define MIX(p, q, t, m) ((((p) & (m)) * (256 - (t)) + ((q) & (m)) * (t)) >> 8 & (m))
            #define TWO(p, q, t) (MIX(p, q, t, 0xFF00FFu) | MIX(p, q, t, 0xFF00u))
            uint32_t up = TWO(a[i], a[j], g), dn = TWO(b[i], b[j], g);
            px[x] = TWO(up, dn, v);
        }
    }
}
void draw_kept(const keep_t *k, uint32_t *px, int stride, int w, int h)
{
    static col_t *c; static int cw, cfrom, cc; static uint8_t *row; static int rowcap;
    int hw = (k->w + 1) / 2, hh = (k->h + 1) / 2;
    if (w <= 0 || h <= 0 || k->w <= 0) return;
    if (cw != w || cfrom != k->w) {
        if (cc < w) { free(c); cc = 0; cw = 0; if (!(c = malloc((size_t)w * sizeof *c))) return; cc = w; }
        for (int x = 0; x < w; x++) { int f; where(x, w, k->w, &c[x].at, &f); c[x].f = (short)f; where(x, w, hw, &c[x].at2, &f); c[x].f2 = (short)f; }
        cw = w; cfrom = k->w;
    }
    if (k->rgb) { draw_rgb(k, px, stride, w, h, c); return; }
    if (rowcap < 2 * k->w + 8) { free(row); rowcap = 0; if (!(row = malloc((size_t)(2 * k->w + 8)))) return; rowcap = 2 * k->w + 8; }
    coefficients(!!k->hd);
    uint8_t *ry = row, *ru = ry + k->w + 1, *rv_ = ru + hw + 1;
    for (int y = 0; y < h; y++, px += stride) {
        int at, f;
        where(y, h, k->h, &at, &f); between(ry, k->y, k->w, k->h, at, f); ry[k->w] = ry[k->w - 1];
        where(y, h, hh, &at, &f); between(ru, k->u, hw, hh, at, f); between(rv_, k->v, hw, hh, at, f); ru[hw] = ru[hw - 1]; rv_[hw] = rv_[hw - 1];
        const col_t *q = c;
        for (int x = 0; x < w; x++, q++) {
            int i = q->at, g = q->f, j = q->at2, t = q->f2;
            int Y = ly[(ry[i] * (256 - g) + ry[i + 1] * g) >> 8], U = (ru[j] * (256 - t) + ru[j + 1] * t) >> 8, V = (rv_[j] * (256 - t) + rv_[j + 1] * t) >> 8;
            px[x] = (uint32_t)clip[(Y + rv[V]) >> 16] << 16 | (uint32_t)clip[(Y + gu[U] + gv[V]) >> 16] << 8 | clip[(Y + bu[U]) >> 16];
        }
    }
}

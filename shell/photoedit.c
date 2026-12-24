/* shell/photoedit.c -- turning, cutting and resizing a picture, v0.9.21.
 * Only pixels here; the buttons are in shell/images.c. */
#include "../include/photoedit.h"
#include "../include/string.h"
extern void *kmalloc(size_t n);
extern void  kfree(void *p);

static uint32_t *room(int w, int h) { return w > 0 && h > 0 ? (uint32_t *)kmalloc((size_t)w * (size_t)h * 4) : 0; }
static int put(uint32_t **img, int *w, int *h, uint32_t *n, int nw, int nh)
{
    kfree(*img); *img = n; *w = nw; *h = nh;
    return 0;
}
int pe_turn(uint32_t **img, int *w, int *h, int right)
{
    int W = *w, H = *h; uint32_t *n = room(H, W); const uint32_t *s = *img;
    if (!n) return -1;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++)
        n[right ? (size_t)x * H + (H - 1 - y) : (size_t)(W - 1 - x) * H + y] = *s++;
    return put(img, w, h, n, H, W);
}
int pe_flip(uint32_t **img, int *w, int *h)
{
    for (int y = 0; y < *h; y++) {
        uint32_t *a = *img + (size_t)y * *w, *b = a + *w - 1;
        while (a < b) { uint32_t t = *a; *a++ = *b; *b-- = t; }
    }
    return 0;
}
int pe_crop(uint32_t **img, int *w, int *h, int x, int y, int cw, int ch)
{
    if (x < 0) { cw += x; x = 0; }
    if (y < 0) { ch += y; y = 0; }
    if (cw > *w - x) cw = *w - x;
    if (ch > *h - y) ch = *h - y;
    uint32_t *n = room(cw, ch);
    if (!n) return -1;
    for (int j = 0; j < ch; j++) memcpy(n + (size_t)j * cw, *img + (size_t)(y + j) * *w + x, (size_t)cw * 4);
    return put(img, w, h, n, cw, ch);
}
/* One side at a time: the average of what a pixel covers when it gets
   smaller, straight lines between two when it gets bigger. 16.16. */
static void line(const uint32_t *s, int n, int sstep, uint32_t *d, int m, int dstep)
{
    uint32_t k = (uint32_t)(((uint64_t)n << 16) / (uint32_t)m);
    for (int i = 0; i < m; i++) {
        uint64_t r = 0, g = 0, b = 0, t = 0;
        if (n > m) {
            uint64_t a = (uint64_t)i * k, e = i == m - 1 ? (uint64_t)n << 16 : a + k;
            while (a < e) {
                uint32_t at = (uint32_t)(a >> 16); uint64_t nx = ((uint64_t)at + 1) << 16, w = (nx < e ? nx : e) - a;
                uint32_t p = s[(size_t)at * sstep];
                r += (p >> 16 & 255) * w; g += (p >> 8 & 255) * w; b += (p & 255) * w; t += w; a += w;
            }
        } else {
            int64_t c = (int64_t)i * k + k / 2 - 32768;
            if (c < 0) c = 0;
            uint32_t at = (uint32_t)(c >> 16), f = (uint32_t)c & 65535;
            if (at >= (uint32_t)n - 1) { at = (uint32_t)n - 1; f = 0; }
            uint32_t p = s[(size_t)at * sstep], q = f ? s[(size_t)(at + 1) * sstep] : p;
            r = (uint64_t)(p >> 16 & 255) * (65536 - f) + (uint64_t)(q >> 16 & 255) * f;
            g = (uint64_t)(p >> 8 & 255) * (65536 - f) + (uint64_t)(q >> 8 & 255) * f;
            b = (uint64_t)(p & 255) * (65536 - f) + (uint64_t)(q & 255) * f; t = 65536;
        }
        d[(size_t)i * dstep] = (uint32_t)((r + t / 2) / t) << 16 | (uint32_t)((g + t / 2) / t) << 8 | (uint32_t)((b + t / 2) / t);
    }
}
int pe_resize(uint32_t **img, int *w, int *h, int nw, int nh)
{
    int W = *w, H = *h;
    if (nw < 1 || nh < 1) return -1;
    if (nw == W && nh == H) return 0;
    uint32_t *a = room(nw, H), *b = a ? room(nw, nh) : 0;
    if (!b) { if (a) kfree(a); return -1; }
    for (int y = 0; y < H; y++) line(*img + (size_t)y * W, W, 1, a + (size_t)y * nw, nw, 1);
    for (int x = 0; x < nw; x++) line(a + x, H, nw, b + x, nh, nw);
    kfree(a);
    return put(img, w, h, b, nw, nh);
}
int pe_do(uint32_t **img, int *w, int *h, const pe_op_t *o)
{
    switch (o->what) {
    case PE_TURN:   return pe_turn(img, w, h, o->a);
    case PE_FLIP:   return pe_flip(img, w, h);
    case PE_CROP:   return pe_crop(img, w, h, o->a, o->b, o->c, o->d);
    case PE_RESIZE: return pe_resize(img, w, h, o->a, o->b);
    }
    return -1;
}
int pe_other(int side, int from, int to)
{
    int v = (int)(((int64_t)side * to + from / 2) / from);
    return v < 1 ? 1 : v;
}

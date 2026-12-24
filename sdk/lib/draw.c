/* draw.c -- lines, circles and pictures, on the canvas. */
#include <haven.h>
#include <stdlib.h>
#include <string.h>

void hv_text_center(int x, int y, int w, const char *s, int size, int bold, uint32_t fg, uint32_t bg)
{
    hv_text(x + (w - hv_text_w(s, size, bold)) / 2, y, s, size, bold, fg, bg);
}
static inline uint32_t mix(uint32_t under, uint32_t over, uint32_t a)       /* a: 0..255 */
{
    a += a >> 7;
    uint32_t rb = ((over & 0xFF00FFu) * a + (under & 0xFF00FFu) * (256 - a)) >> 8;
    uint32_t g = ((over & 0xFF00u) * a + (under & 0xFF00u) * (256 - a)) >> 8;
    return (rb & 0xFF00FFu) | (g & 0xFF00u);
}
void hv_line(int x0, int y0, int x1, int y1, uint32_t c)
{
    int w, h;
    uint32_t *p = hv_canvas(&w, &h);
    int dx = abs(x1 - x0), dy = -abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx + dy;
    if (!p) return;
    for (;;) {
        if (x0 >= 0 && y0 >= 0 && x0 < w && y0 < h) p[y0 * w + x0] = c;
        if (x0 == x1 && y0 == y1) return;
        int e2 = 2 * e;
        if (e2 >= dy) { e += dy; x0 += sx; }
        if (e2 <= dx) { e += dx; y0 += sy; }
    }
}
void hv_circle(int cx, int cy, int r, uint32_t c)
{
    int w, h;
    uint32_t *p = hv_canvas(&w, &h);
    if (!p || r <= 0) return;
    for (int y = -r; y <= r; y++) {
        if (cy + y < 0 || cy + y >= h) continue;
        for (int x = -r; x <= r; x++) {
            if (cx + x < 0 || cx + x >= w) continue;
            int in = r * r - (x * x + y * y), a = 128 + in * 128 / r;      /* about one pixel of edge */
            if (a <= 0) continue;
            uint32_t *d = &p[(cy + y) * w + cx + x];
            *d = a >= 255 ? c : mix(*d, c, (uint32_t)a);
        }
    }
}
void hv_draw_part(const hv_image *im, int sx, int sy, int sw, int sh, int x, int y)
{
    int w, h;
    uint32_t *p = hv_canvas(&w, &h);
    if (!p || !im) return;
    for (int j = 0; j < sh; j++) {
        if (y + j < 0 || y + j >= h || sy + j < 0 || sy + j >= im->h) continue;
        for (int i = 0; i < sw; i++) {
            if (x + i < 0 || x + i >= w || sx + i < 0 || sx + i >= im->w) continue;
            uint32_t s = im->px[(sy + j) * im->w + sx + i], *d = &p[(y + j) * w + x + i];
            if (s >> 24 == 255) *d = s & 0xFFFFFF;
            else if (s >> 24) *d = mix(*d, s, s >> 24);
        }
    }
}
void hv_draw(const hv_image *im, int x, int y) { if (im) hv_draw_part(im, 0, 0, im->w, im->h, x, y); }
void hv_draw_scaled(const hv_image *im, int x, int y, int dw, int dh)
{
    int w, h;
    uint32_t *p = hv_canvas(&w, &h);
    if (!p || !im || dw <= 0 || dh <= 0) return;
    for (int j = 0; j < dh; j++) {
        if (y + j < 0 || y + j >= h) continue;
        const uint32_t *row = im->px + (j * im->h / dh) * im->w;
        for (int i = 0; i < dw; i++) {
            if (x + i < 0 || x + i >= w) continue;
            uint32_t s = row[i * im->w / dw], *d = &p[(y + j) * w + x + i];
            if (s >> 24 == 255) *d = s & 0xFFFFFF;
            else if (s >> 24) *d = mix(*d, s, s >> 24);
        }
    }
}

/* every new pixel is the average of the piece of the old picture it covers */
hv_image *hv_image_scaled(const hv_image *im, int w, int h)
{
    hv_image *o;
    if (!im || w <= 0 || h <= 0 || w > 4096 || h > 4096 || !(o = malloc(sizeof *o))) return 0;
    o->w = w; o->h = h;
    if (!(o->px = malloc((size_t)w * (size_t)h * 4))) { free(o); return 0; }
    for (int y = 0; y < h; y++) {
        uint32_t y0 = (uint32_t)((uint64_t)y * im->h * 256 / h), y1 = (uint32_t)((uint64_t)(y + 1) * im->h * 256 / h);     /* 24.8 */
        for (int x = 0; x < w; x++) {
            uint32_t x0 = (uint32_t)((uint64_t)x * im->w * 256 / w), x1 = (uint32_t)((uint64_t)(x + 1) * im->w * 256 / w);
            uint64_t a = 0, r = 0, g = 0, b = 0, n = 0;
            if (y1 == y0) y1 = y0 + 1;
            if (x1 == x0) x1 = x0 + 1;
            for (uint32_t j = y0 >> 8; j <= (y1 - 1) >> 8 && j < (uint32_t)im->h; j++) {
                uint32_t hy = (y1 < (j + 1) << 8 ? y1 : (j + 1) << 8) - (y0 > j << 8 ? y0 : j << 8);
                for (uint32_t i = x0 >> 8; i <= (x1 - 1) >> 8 && i < (uint32_t)im->w; i++) {
                    uint32_t hx = (x1 < (i + 1) << 8 ? x1 : (i + 1) << 8) - (x0 > i << 8 ? x0 : i << 8), c = im->px[j * (uint32_t)im->w + i];
                    uint64_t k = (uint64_t)hx * hy, ka = k * (c >> 24);
                    n += k; a += ka;
                    r += ka * (c >> 16 & 255); g += ka * (c >> 8 & 255); b += ka * (c & 255);
                }
            }
            o->px[y * w + x] = a ? (uint32_t)(a / n) << 24 | (uint32_t)(r / a) << 16 | (uint32_t)(g / a) << 8 | (uint32_t)(b / a) : 0;
        }
    }
    return o;
}

/* ── PNG: 8 bits a channel, or a palette of up to 256; not interlaced ── */
typedef struct { const uint8_t *p, *end; uint32_t bits; int n; uint8_t *out; size_t at, cap; int bad; } inf_t;
static uint32_t take(inf_t *z, int n)
{
    while (z->n < n) { uint32_t b = 0; if (z->p < z->end) b = *z->p++; else z->bad = 1; z->bits |= b << z->n; z->n += 8; }
    uint32_t v = z->bits & ((1u << n) - 1);
    z->bits >>= n; z->n -= n;
    return v;
}
typedef struct { uint16_t count[16], sym[288]; } huff_t;
static void build(huff_t *h, const uint8_t *len, int n)
{
    uint16_t at[16];
    memset(h->count, 0, sizeof h->count);
    for (int i = 0; i < n; i++) h->count[len[i]]++;
    h->count[0] = 0;
    at[1] = 0;
    for (int i = 1; i < 15; i++) at[i + 1] = (uint16_t)(at[i] + h->count[i]);
    for (int i = 0; i < n; i++) if (len[i]) h->sym[at[len[i]]++] = (uint16_t)i;
}
static int decode(inf_t *z, const huff_t *h)
{
    int code = 0, first = 0, at = 0;
    for (int l = 1; l < 16; l++) {
        code |= (int)take(z, 1);
        int c = h->count[l];
        if (code - c < first) return h->sym[at + code - first];
        at += c; first = (first + c) << 1; code <<= 1;
    }
    z->bad = 1;
    return 256;
}
static int inflate(inf_t *z)
{
    static const uint16_t LB[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
    static const uint8_t  LX[29] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
    static const uint16_t DB[30] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };
    static const uint8_t  ORD[19] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 };
    huff_t hl, hd;
    uint8_t len[320];
    for (int last = 0; !last && !z->bad;) {
        last = (int)take(z, 1);
        int type = (int)take(z, 2);
        if (type == 0) {
            z->bits = 0; z->n = 0;
            if (z->end - z->p < 4) return -1;
            size_t n = z->p[0] | (size_t)z->p[1] << 8;
            z->p += 4;
            if ((size_t)(z->end - z->p) < n || z->at + n > z->cap) return -1;
            memcpy(z->out + z->at, z->p, n); z->at += n; z->p += n;
            continue;
        }
        if (type == 3) return -1;
        if (type == 1) {
            for (int i = 0; i < 288; i++) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            build(&hl, len, 288);
            memset(len, 5, 30); build(&hd, len, 30);
        } else {
            int nl = (int)take(z, 5) + 257, nd = (int)take(z, 5) + 1, nc = (int)take(z, 4) + 4;
            memset(len, 0, sizeof len);
            for (int i = 0; i < nc; i++) len[ORD[i]] = (uint8_t)take(z, 3);
            build(&hl, len, 19);
            for (int i = 0; i < nl + nd;) {
                int s = decode(z, &hl), v = 0, k = 1;
                if (z->bad) return -1;
                if (s < 16) v = s;
                else if (s == 16) { if (!i) return -1; v = len[i - 1]; k = 3 + (int)take(z, 2); }
                else if (s == 17) k = 3 + (int)take(z, 3);
                else k = 11 + (int)take(z, 7);
                if (i + k > nl + nd) return -1;
                while (k--) len[i++] = (uint8_t)v;
            }
            build(&hd, len + nl, nd);
            build(&hl, len, nl);
        }
        for (;;) {
            int s = decode(z, &hl);
            if (z->bad) return -1;
            if (s < 256) { if (z->at >= z->cap) return -1; z->out[z->at++] = (uint8_t)s; continue; }
            if (s == 256) break;
            s -= 257;
            if (s > 28) return -1;
            size_t n = LB[s] + take(z, LX[s]);
            int d = decode(z, &hd);
            if (z->bad || d > 29) return -1;
            size_t back = DB[d] + take(z, d < 2 ? 0 : d / 2 - 1);
            if (back > z->at || z->at + n > z->cap) return -1;
            while (n--) { z->out[z->at] = z->out[z->at - back]; z->at++; }
        }
    }
    return z->bad ? -1 : 0;
}
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static hv_image *png(const uint8_t *f, size_t n)
{
    uint8_t *idat = 0, *raw = 0, pal[256][4];
    size_t ni = 0;
    hv_image *im = 0;
    if (n < 45 || memcmp(f, "\211PNG\r\n\032\n", 8)) return 0;
    uint32_t w = be32(f + 16), h = be32(f + 20);
    int depth = f[24], ct = f[25], ch = ct == 2 ? 3 : ct == 6 ? 4 : ct == 4 ? 2 : 1;
    if (!w || !h || w > 8192 || h > 8192 || f[28] || (depth != 8 && !(ct == 3 && depth < 8))) return 0;
    memset(pal, 255, sizeof pal);
    if (!(idat = malloc(n))) return 0;
    for (size_t o = 8; o + 12 <= n;) {
        uint32_t l = be32(f + o);
        const uint8_t *d = f + o + 8;
        if (l > n - o - 12) break;
        if (!memcmp(f + o + 4, "IDAT", 4)) { memcpy(idat + ni, d, l); ni += l; }
        if (!memcmp(f + o + 4, "PLTE", 4)) for (uint32_t i = 0; i < l / 3 && i < 256; i++) memcpy(pal[i], d + 3 * i, 3);
        if (!memcmp(f + o + 4, "tRNS", 4) && ct == 3) for (uint32_t i = 0; i < l && i < 256; i++) pal[i][3] = d[i];
        o += 12 + l;
    }
    size_t line = (w * (size_t)(ch * depth) + 7) / 8, bpp = (size_t)(ch * depth + 7) / 8;
    inf_t z = { idat + 2, idat + ni, 0, 0, 0, 0, (line + 1) * h, 0 };
    if (ni < 6 || !(raw = malloc(z.cap))) goto out;
    z.out = raw;
    if (inflate(&z) || z.at != z.cap) goto out;
    if (!(im = malloc(sizeof *im + (size_t)w * h * 4))) goto out;
    im->w = (int)w; im->h = (int)h; im->px = (uint32_t *)(im + 1);
    for (uint32_t y = 0; y < h; y++) {
        uint8_t *r = raw + y * (line + 1) + 1, *up = y ? r - line - 1 : 0;
        for (size_t i = 0; i < line; i++) {
            int a = i >= bpp ? r[i - bpp] : 0, b = up ? up[i] : 0, c = up && i >= bpp ? up[i - bpp] : 0, v = 0;
            switch (r[-1]) {
            case 1: v = a; break;
            case 2: v = b; break;
            case 3: v = (a + b) / 2; break;
            case 4: { int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c); v = pa <= pb && pa <= pc ? a : pb <= pc ? b : c; }
            }
            r[i] = (uint8_t)(r[i] + v);
        }
        for (uint32_t x = 0; x < w; x++) {
            const uint8_t *s = r + x * (size_t)ch;
            uint32_t R, G, B, A = 255;
            if (ct == 3) {
                const uint8_t *e = pal[(r[x * (uint32_t)depth / 8] >> (8 - depth - (int)(x * (uint32_t)depth % 8))) & ((1 << depth) - 1)];
                R = e[0]; G = e[1]; B = e[2]; A = e[3];
            } else if (ch < 3) { R = G = B = s[0]; if (ch == 2) A = s[1]; }
            else { R = s[0]; G = s[1]; B = s[2]; if (ch == 4) A = s[3]; }
            im->px[y * w + x] = A << 24 | R << 16 | G << 8 | B;
        }
    }
out:
    free(raw); free(idat);
    return im;
}
hv_image *hv_image_load(const char *file)
{
    int n;
    uint8_t *f = hv_load(file, &n);
    hv_image *im = f ? png(f, (size_t)n) : 0;
    free(f);
    return im;
}
void hv_image_free(hv_image *im) { if (im && im->px != (uint32_t *)(im + 1)) free(im->px); free(im); }      /* the pixels stand behind it, or on their own */

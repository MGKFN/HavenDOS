/* font.c -- see font.h. Glyphs are made by stb_truetype (public domain)
   once for each size and quarter of a pixel, and kept. */
#include <haven.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <ctype.h>
#include "font.h"
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#define STBTT_assert(x) ((void)0)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "stb/stb_truetype.h"
#pragma GCC diagnostic pop

typedef struct { uint8_t *file; int size, asc, desc, gap, bad; stbtt_fontinfo f; uint16_t gid[0x500]; int16_t adv[0x500]; } face_t;
static face_t g_f[F_FACES];

static face_t *face(int k)
{
    static const char fam[F_FAMILIES][6] = { "sans", "serif", "mono", "calm" };
    static const char sty[4][2] = { "", "b", "i", "z" };
    face_t *f = &g_f[k];
    if (f->file) return f;
    if (f->bad) return k ? face(0) : 0;
    char n[16];
    strcpy(n, fam[k / 4]); strcat(n, sty[k & 3]); strcat(n, ".ttf");
    f->file = hv_load(n, &f->size);
    if (!f->file || !stbtt_InitFont(&f->f, f->file, 0)) { free(f->file); f->file = 0; f->bad = 1; return k ? face(k & 3 ? k & ~3 : 0) : 0; }
    stbtt_GetFontVMetrics(&f->f, &f->asc, &f->desc, &f->gap);
    f->desc = -f->desc;
    for (int c = 32; c < 0x500; c++) {
        int a, l, g = stbtt_FindGlyphIndex(&f->f, c);
        stbtt_GetGlyphHMetrics(&f->f, g, &a, &l);
        f->gid[c] = (uint16_t)g; f->adv[c] = (int16_t)a;
    }
    return f;
}
int font_init(void) { return face(0) != 0; }
int font_family(const char *name)
{
    static const struct { const char *n; int f; } t[] = {
        { "times", F_SERIF }, { "cambria", F_SERIF }, { "georgia", F_SERIF }, { "garamond", F_SERIF }, { "serif", F_SERIF }, { "roman", F_SERIF },
        { "palatino", F_SERIF }, { "book", F_SERIF }, { "tinos", F_SERIF }, { "baskerville", F_SERIF }, { "didot", F_SERIF },
        { "courier", F_MONO }, { "consolas", F_MONO }, { "mono", F_MONO }, { "menlo", F_MONO }, { "cousine", F_MONO }, { "console", F_MONO },
        { "calibri", F_CALM }, { "carlito", F_CALM }, { "aptos", F_CALM }, { "candara", F_CALM }, { "corbel", F_CALM } };
    char l[40];
    int i = 0;
    for (; name[i] && i < 39; i++) l[i] = (char)tolower((unsigned char)name[i]);
    l[i] = 0;
    if (strstr(l, "sans")) return strstr(l, "mono") ? F_MONO : F_SANS;
    for (i = 0; i < (int)(sizeof t / sizeof t[0]); i++) if (strstr(l, t[i].n)) return t[i].f;
    return F_SANS;
}
int font_face(int family, int bold, int italic) { return family * 4 + (bold ? F_BOLD : 0) + (italic ? F_ITALIC : 0); }
void font_metrics(int k, int *a, int *d, int *g) { face_t *f = face(k); *a = f->asc; *d = f->desc; *g = f->gap; }
const uint8_t *font_file(int k, int *size) { face_t *f = face(k); *size = f->size; return f->file; }

int font_glyph(int *k, uint32_t c)
{
    /* Word's bullets come from Symbol and Wingdings, whose signs live at F000 */
    static const uint16_t sym[][2] = { { 0xF0B7, 0x2022 }, { 0xF0A7, 0x25AA }, { 0xF0D8, 0x25BA }, { 0xF0FC, 0x2713 }, { 0xF0A8, 0x25A1 }, { 0xF076, 0x2666 }, { 0xF0E0, 0x2192 }, { 0xF02D, 0x2212 } };
    if (c == 0xA0 || c == 0x202F || c == 0x2002 || c == 0x2003 || c == 0x2009) c = ' ';
    if (c == 0x2011) c = 0x2010;
    if (c >= 0xF000 && c < 0xF100) { uint32_t o = c; for (int i = 0; i < 8; i++) if (sym[i][0] == o) c = sym[i][1]; if (c == o) c -= 0xF000; }
    face_t *f = face(*k);
    int g = c >= 32 && c < 0x500 ? f->gid[c] : stbtt_FindGlyphIndex(&f->f, (int)c);
    if (g || *k == (F_SANS * 4 | (*k & 3))) return g;
    int o = F_SANS * 4 | (*k & 3);
    f = face(o);
    g = c < 0x500 ? f->gid[c] : stbtt_FindGlyphIndex(&f->f, (int)c);
    if (g) *k = o;
    return g;
}
int font_adv(int k, uint32_t c)
{
    int a, l;
    if (c >= 32 && c < 0x500 && c != 0xA0) { face_t *f = face(k); if (f->gid[c]) return f->adv[c]; }
    if (c == 0xAD || c < 32) return 0;
    int g = font_glyph(&k, c);
    stbtt_GetGlyphHMetrics(&face(k)->f, g, &a, &l);
    return a;
}

/* ── the glyphs made so far ── */
#define HN 4096
typedef struct { uint32_t key1, key2; uint8_t *a; int16_t w, h, bx, by; } gly_t;
static gly_t   *g_h;
static int      g_hn;
static uint8_t *g_pool;
static size_t   g_at;
#define POOL (3u * 1024 * 1024)

static gly_t *glyph(int k, int gid, int size, int sub)
{
    uint32_t k1 = (uint32_t)gid << 8 | (uint32_t)k << 2 | (uint32_t)sub, k2 = (uint32_t)size + 1;
    if (!g_h) { g_h = calloc(HN, sizeof *g_h); g_pool = malloc(POOL); }
    if (!g_h || !g_pool) return 0;
    uint32_t i = (k1 * 2654435761u ^ k2 * 40503u) % HN;
    while (g_h[i].key2) { if (g_h[i].key1 == k1 && g_h[i].key2 == k2) return &g_h[i]; i = (i + 1) % HN; }
    stbtt_fontinfo *f = &face(k)->f;
    float s = (float)size / 64.0f / F_EM;
    int x0, y0, x1, y1;
    stbtt_GetGlyphBitmapBoxSubpixel(f, gid, s, s, (float)sub / 4, 0, &x0, &y0, &x1, &y1);
    int w = x1 - x0, h = y1 - y0;
    if (w < 0 || h < 0 || (size_t)w * (size_t)h > POOL / 2) return 0;
    if (g_at + (size_t)(w * h) > POOL || g_hn > HN * 3 / 4) {       /* full: begin again */
        memset(g_h, 0, HN * sizeof *g_h); g_hn = 0; g_at = 0;
        i = (k1 * 2654435761u ^ k2 * 40503u) % HN;
    }
    gly_t *g = &g_h[i];
    g->key1 = k1; g->key2 = k2; g->w = (int16_t)w; g->h = (int16_t)h; g->bx = (int16_t)x0; g->by = (int16_t)y0;
    g->a = g_pool + g_at; g_at += (size_t)(w * h); g_hn++;
    if (w && h) {
        memset(g->a, 0, (size_t)(w * h));
        stbtt_MakeGlyphBitmapSubpixel(f, g->a, w, h, w, s, s, (float)sub / 4, 0, gid);
        for (int q = 0; q < w * h; q++) { int a = g->a[q]; g->a[q] = (uint8_t)(a + a * (255 - a) / 900); }   /* a little fuller: small text reads better */
    }
    return g;
}
static inline uint32_t mix(uint32_t u, uint32_t o, uint32_t a)
{
    a += a >> 7;
    uint32_t rb = ((o & 0xFF00FFu) * a + (u & 0xFF00FFu) * (256 - a)) >> 8, g = ((o & 0xFF00u) * a + (u & 0xFF00u) * (256 - a)) >> 8;
    return (rb & 0xFF00FFu) | (g & 0xFF00u);
}
void font_draw(const view_t *v, int k, uint32_t c, int size, int x, int y, uint32_t color)
{
    if (size < 64 || c <= 32) return;
    int gid = font_glyph(&k, c);
    int px = (x + 8) >> 6, sub = ((x + 8) & 63) >> 4, py = (y + 32) >> 6;
    if (px > v->x1 || py - (size >> 5) > v->y1 || py + (size >> 6) < v->y0) return;
    gly_t *g = glyph(k, gid, size, sub);
    if (!g) return;
    int X = px + g->bx, Y = py + g->by;
    for (int j = 0; j < g->h; j++) {
        int yy = Y + j;
        if (yy < v->y0 || yy >= v->y1) continue;
        const uint8_t *a = g->a + j * g->w;
        uint32_t *d = v->px + (size_t)yy * (size_t)v->w;
        int i0 = X < v->x0 ? v->x0 - X : 0, i1 = X + g->w > v->x1 ? v->x1 - X : g->w;
        for (int i = i0; i < i1; i++) if (a[i]) d[X + i] = a[i] > 250 ? color : mix(d[X + i], color, a[i]);
    }
}

/* ── shapes ── */
void v_fill(const view_t *v, int x, int y, int w, int h, uint32_t c)
{
    int x1 = x + w, y1 = y + h;
    if (x < v->x0) x = v->x0;
    if (y < v->y0) y = v->y0;
    if (x1 > v->x1) x1 = v->x1;
    if (y1 > v->y1) y1 = v->y1;
    for (; y < y1; y++) { uint32_t *d = v->px + (size_t)y * (size_t)v->w; for (int i = x; i < x1; i++) d[i] = c; }
}
void v_frame(const view_t *v, int x, int y, int w, int h, uint32_t c)
{
    v_fill(v, x, y, w, 1, c); v_fill(v, x, y + h - 1, w, 1, c); v_fill(v, x, y, 1, h, c); v_fill(v, x + w - 1, y, 1, h, c);
}
void v_blend(const view_t *v, int x, int y, uint32_t c, int a)
{
    if (x < v->x0 || y < v->y0 || x >= v->x1 || y >= v->y1 || a <= 0) return;
    uint32_t *d = v->px + (size_t)y * (size_t)v->w + x;
    *d = a >= 255 ? c : mix(*d, c, (uint32_t)a);
}
void v_line(const view_t *v, double x0, double y0, double x1, double y1, double t, uint32_t c)
{
    double dx = x1 - x0, dy = y1 - y0, l2 = dx * dx + dy * dy, r = t / 2;
    int ax = (int)floor(fmin(x0, x1) - r - 1), bx = (int)ceil(fmax(x0, x1) + r + 1), ay = (int)floor(fmin(y0, y1) - r - 1), by = (int)ceil(fmax(y0, y1) + r + 1);
    if (ax < v->x0) ax = v->x0;
    if (ay < v->y0) ay = v->y0;
    if (bx > v->x1) bx = v->x1;
    if (by > v->y1) by = v->y1;
    for (int y = ay; y < by; y++) for (int x = ax; x < bx; x++) {
        double px = x + 0.5 - x0, py = y + 0.5 - y0, k = l2 > 0 ? (px * dx + py * dy) / l2 : 0;
        k = k < 0 ? 0 : k > 1 ? 1 : k;
        double ex = px - k * dx, ey = py - k * dy, d = r + 0.5 - sqrt(ex * ex + ey * ey);
        if (d > 0) v_blend(v, x, y, c, d >= 1 ? 255 : (int)(d * 255));
    }
}
void v_disc(const view_t *v, double cx, double cy, double r, uint32_t c) { v_line(v, cx, cy, cx, cy, r * 2, c); }

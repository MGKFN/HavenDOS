/* kernel/jpeg.c -- JPEG (baseline and progressive) and GIF, v0.9.21.
 *
 * The decoder is Sean Barrett's stb_image (third_party/stb, public domain),
 * the one Writer, Sheets and Slides carry; here it serves Images, wallpapers,
 * Discord's pictures and the `haven` module, all through image_decode() in
 * kernel/png.c. Around it: the way a phone was held (EXIF orientation), and
 * the Huffman tables a webcam leaves out (UVC 1.5, 3.2: MJPEG frames may).
 */
#include "../include/jpeg.h"
#include "../include/string.h"
extern void *kmalloc(size_t n);
extern void  kfree(void *p);

#ifndef JPEG_TEST
#define _STDLIB_H
#define _STDLIB_H_
extern int abs(int);
static void *j_realloc(void *p, size_t was, size_t n)
{
    void *q = kmalloc(n);
    if (q && p) memcpy(q, p, was < n ? was : n);
    if (q && p) kfree(p);
    return q;
}
#define STBI_MALLOC(n)            kmalloc(n)
#define STBI_FREE(p)              do { void *q_ = (p); if (q_) kfree(q_); } while (0)
#define STBI_REALLOC_SIZED(p,o,n) j_realloc(p, o, n)
#define abs(x) __builtin_abs(x)
#endif
#define STBI_ONLY_JPEG
#define STBI_ONLY_GIF
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#define STBI_ASSERT(x) ((void)0)
#define STBI_MAX_DIMENSIONS 16384
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#include "../third_party/stb/stb_image.h"

#define MAX_PX (40u * 1000u * 1000u)

/* ── the markers ─────────────────────────────────────────────────────── */
static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
/* the next segment at *at: its marker, *d and *l what is in it; 0 at the picture itself */
static int segment(const uint8_t *f, uint32_t n, uint32_t *at, const uint8_t **d, uint32_t *l)
{
    uint32_t p = *at;
    while (p < n && f[p] != 0xFF) p++;
    while (p < n && f[p] == 0xFF) p++;
    if (p >= n) return 0;
    int m = f[p++];
    if (m == 0xD8 || m == 0x01 || (m >= 0xD0 && m <= 0xD7)) { *l = 0; *d = f + p; *at = p; return m; }
    if (m == 0xD9 || p + 2 > n) return 0;
    uint32_t k = be16(f + p);
    if (k < 2 || p + k > n) return 0;
    *d = f + p + 2; *l = k - 2; *at = p + k;
    return m;
}
int jpeg_info(const uint8_t *f, uint32_t n, int *w, int *h)
{
    const uint8_t *d; uint32_t l, at = 0; int m;
    if (n < 4 || f[0] != 0xFF || f[1] != 0xD8) return 0;
    while ((m = segment(f, n, &at, &d, &l)) != 0) {
        if (m >= 0xC0 && m <= 0xC2 && l >= 6) { *h = (int)be16(d + 1); *w = (int)be16(d + 3); return *w > 0 && *h > 0; }
        if (m == 0xDA) return 0;
    }
    return 0;
}
int jpeg_turn(const uint8_t *f, uint32_t n)
{
    const uint8_t *d; uint32_t l, at = 0; int m;
    while ((m = segment(f, n, &at, &d, &l)) != 0 && m != 0xDA) {
        if (m != 0xE1 || l < 20 || memcmp(d, "Exif\0", 6)) continue;
        d += 6; l -= 6;
        int le = d[0] == 'I';
#define E16(o) (le ? (uint32_t)d[o] | (uint32_t)d[(o) + 1] << 8 : be16(d + (o)))
#define E32(o) (le ? E16(o) | E16((o) + 2) << 16 : E16(o) << 16 | E16((o) + 2))
        uint32_t o = E32(4);
        if (o > l || l - o < 2) return 1;
        uint32_t c = E16(o);
        for (uint32_t i = 0; i < c && o + 2 + (i + 1) * 12 <= l; i++)
            if (E16(o + 2 + i * 12) == 0x112) { uint32_t v = E16(o + 2 + i * 12 + 8); return v >= 1 && v <= 8 ? (int)v : 1; }
        return 1;
    }
    return 1;
}
/* ITU T.81, K.3 to K.6: what a frame without tables was made with */
static const uint8_t DHT[] = {
    0xFF, 0xC4, 0x01, 0xA2,
    0x00, 0,1,5,1,1,1,1,1,1,0,0,0,0,0,0,0, 0,1,2,3,4,5,6,7,8,9,10,11,
    0x10, 0,2,1,3,3,2,4,3,5,5,4,4,0,0,1,0x7D,
    0x01,0x02,0x03,0x00,0x04,0x11,0x05,0x12,0x21,0x31,0x41,0x06,0x13,0x51,0x61,0x07,0x22,0x71,0x14,0x32,0x81,0x91,0xA1,0x08,
    0x23,0x42,0xB1,0xC1,0x15,0x52,0xD1,0xF0,0x24,0x33,0x62,0x72,0x82,0x09,0x0A,0x16,0x17,0x18,0x19,0x1A,0x25,0x26,0x27,0x28,
    0x29,0x2A,0x34,0x35,0x36,0x37,0x38,0x39,0x3A,0x43,0x44,0x45,0x46,0x47,0x48,0x49,0x4A,0x53,0x54,0x55,0x56,0x57,0x58,0x59,
    0x5A,0x63,0x64,0x65,0x66,0x67,0x68,0x69,0x6A,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7A,0x83,0x84,0x85,0x86,0x87,0x88,0x89,
    0x8A,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9A,0xA2,0xA3,0xA4,0xA5,0xA6,0xA7,0xA8,0xA9,0xAA,0xB2,0xB3,0xB4,0xB5,0xB6,
    0xB7,0xB8,0xB9,0xBA,0xC2,0xC3,0xC4,0xC5,0xC6,0xC7,0xC8,0xC9,0xCA,0xD2,0xD3,0xD4,0xD5,0xD6,0xD7,0xD8,0xD9,0xDA,0xE1,0xE2,
    0xE3,0xE4,0xE5,0xE6,0xE7,0xE8,0xE9,0xEA,0xF1,0xF2,0xF3,0xF4,0xF5,0xF6,0xF7,0xF8,0xF9,0xFA,
    0x01, 0,3,1,1,1,1,1,1,1,1,1,0,0,0,0,0, 0,1,2,3,4,5,6,7,8,9,10,11,
    0x11, 0,2,1,2,4,4,3,4,7,5,4,4,0,1,2,0x77,
    0x00,0x01,0x02,0x03,0x11,0x04,0x05,0x21,0x31,0x06,0x12,0x41,0x51,0x07,0x61,0x71,0x13,0x22,0x32,0x81,0x08,0x14,0x42,0x91,
    0xA1,0xB1,0xC1,0x09,0x23,0x33,0x52,0xF0,0x15,0x62,0x72,0xD1,0x0A,0x16,0x24,0x34,0xE1,0x25,0xF1,0x17,0x18,0x19,0x1A,0x26,
    0x27,0x28,0x29,0x2A,0x35,0x36,0x37,0x38,0x39,0x3A,0x43,0x44,0x45,0x46,0x47,0x48,0x49,0x4A,0x53,0x54,0x55,0x56,0x57,0x58,
    0x59,0x5A,0x63,0x64,0x65,0x66,0x67,0x68,0x69,0x6A,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7A,0x82,0x83,0x84,0x85,0x86,0x87,
    0x88,0x89,0x8A,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9A,0xA2,0xA3,0xA4,0xA5,0xA6,0xA7,0xA8,0xA9,0xAA,0xB2,0xB3,0xB4,
    0xB5,0xB6,0xB7,0xB8,0xB9,0xBA,0xC2,0xC3,0xC4,0xC5,0xC6,0xC7,0xC8,0xC9,0xCA,0xD2,0xD3,0xD4,0xD5,0xD6,0xD7,0xD8,0xD9,0xDA,
    0xE2,0xE3,0xE4,0xE5,0xE6,0xE7,0xE8,0xE9,0xEA,0xF2,0xF3,0xF4,0xF5,0xF6,0xF7,0xF8,0xF9,0xFA };
typedef char dht_length[sizeof DHT == 420 ? 1 : -1];

static int has_tables(const uint8_t *f, uint32_t n)
{
    const uint8_t *d; uint32_t l, at = 0; int m;
    while ((m = segment(f, n, &at, &d, &l)) != 0 && m != 0xDA) if (m == 0xC4) return 1;
    return 0;
}
uint32_t jpeg_complete(const uint8_t *f, uint32_t n, uint8_t *out, uint32_t cap)
{
    if (n < 4 || cap < n + sizeof DHT) return 0;
    if (has_tables(f, n)) { memcpy(out, f, n); return n; }
    memcpy(out, f, 2);
    memcpy(out + 2, DHT, sizeof DHT);
    memcpy(out + 2 + sizeof DHT, f + 2, n - 2);
    return n + (uint32_t)sizeof DHT;
}

/* ── pictures ────────────────────────────────────────────────────────── */
uint32_t *jpeg_decode(const uint8_t *f, uint32_t n, int *w, int *h, const char **why)
{
    int sw = 0, sh = 0, c; uint8_t *full = 0;
    *why = "this JPEG is damaged";
    if (!jpeg_info(f, n, &sw, &sh)) return 0;
    if ((uint32_t)sw * (uint64_t)(uint32_t)sh > MAX_PX) { *why = "this JPEG is too big"; return 0; }
    int turn = jpeg_turn(f, n);
    if (!has_tables(f, n)) {
        full = (uint8_t *)kmalloc(n + 512);
        if (!full) { *why = "not enough memory"; return 0; }
        n = jpeg_complete(f, n, full, n + 512); f = full;
    }
    uint32_t *a = (uint32_t *)stbi_load_from_memory(f, (int)n, &sw, &sh, &c, 4);
    if (full) kfree(full);
    if (!a) { const char *r = stbi_failure_reason(); if (r && !strcmp(r, "outofmem")) *why = "not enough memory"; return 0; }
    for (int i = 0; i < sw * sh; i++) { uint32_t p = a[i]; a[i] = (p & 255) << 16 | (p & 0xFF00) | (p >> 16 & 255); }
    *w = sw; *h = sh;
    if (turn == 1) return a;
    if (turn > 4) { *w = sh; *h = sw; }
    uint32_t *b = (uint32_t *)kmalloc((size_t)sw * (size_t)sh * 4);
    if (!b) { kfree(a); *why = "not enough memory"; return 0; }
    for (int y = 0; y < sh; y++) for (int x = 0; x < sw; x++) {
        int X = x, Y = y;
        switch (turn) {
        case 2: X = sw - 1 - x; break;
        case 3: X = sw - 1 - x; Y = sh - 1 - y; break;
        case 4: Y = sh - 1 - y; break;
        case 5: X = y; Y = x; break;
        case 6: X = sh - 1 - y; Y = x; break;
        case 7: X = sh - 1 - y; Y = sw - 1 - x; break;
        case 8: X = y; Y = sw - 1 - x; break;
        }
        b[Y * *w + X] = a[y * sw + x];
    }
    kfree(a);
    return b;
}
uint32_t *gif_decode(const uint8_t *f, uint32_t n, int *w, int *h, uint32_t bg, const char **why)
{
    int c;
    *why = "this GIF is damaged";
    if (n < 10 || (uint32_t)(f[6] | f[7] << 8) * (uint32_t)(f[8] | f[9] << 8) > MAX_PX / 4) return 0;
    uint32_t *a = (uint32_t *)stbi_load_from_memory(f, (int)n, w, h, &c, 4);
    if (!a) return 0;
    for (int i = 0; i < *w * *h; i++) { uint32_t p = a[i]; a[i] = p >> 24 < 128 ? bg & 0xFFFFFF : (p & 255) << 16 | (p & 0xFF00) | (p >> 16 & 255); }
    return a;
}

/* ── writing one ─────────────────────────────────────────────────────────
   Baseline, 4:2:0, the tables of K.1 to K.6. */
static const uint8_t ZZ[64] = { 0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,
    35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63 };
static const uint8_t QY[64] = { 16,11,10,16,24,40,51,61,12,12,14,19,26,58,60,55,14,13,16,24,40,57,69,56,14,17,22,29,51,87,80,62,
    18,22,37,56,68,109,103,77,24,35,55,64,81,104,113,92,49,64,78,87,103,121,120,101,72,92,95,98,112,100,103,99 };
static const uint8_t QC[64] = { 17,18,24,47,99,99,99,99,18,21,26,66,99,99,99,99,24,26,56,99,99,99,99,99,47,66,99,99,99,99,99,99,
    99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99,99 };
typedef struct { uint8_t *b; uint32_t n, cap, acc; int bits, bad; } jw_t;
typedef struct { uint16_t code[256]; uint8_t len[256]; } jh_t;

static void jbyte(jw_t *o, int v)
{
    if (o->n >= o->cap) {
        uint32_t c = o->cap * 2; uint8_t *q = o->bad ? 0 : (uint8_t *)kmalloc(c);
        if (!q) { o->bad = 1; return; }
        memcpy(q, o->b, o->n); kfree(o->b); o->b = q; o->cap = c;
    }
    o->b[o->n++] = (uint8_t)v;
}
static void jw16(jw_t *o, int v) { jbyte(o, v >> 8); jbyte(o, v & 255); }
static void jbits(jw_t *o, uint32_t v, int n)
{
    o->acc = o->acc << n | v; o->bits += n;
    while (o->bits >= 8) { int c = (int)(o->acc >> (o->bits - 8) & 255); jbyte(o, c); if (c == 255) jbyte(o, 0); o->bits -= 8; }
}
static void jhuff(jh_t *h, const uint8_t *t)         /* counts of 16 lengths, then the values */
{
    uint32_t code = 0; const uint8_t *v = t + 16;
    memset(h, 0, sizeof *h);
    for (int l = 1; l <= 16; l++, code <<= 1) for (int i = 0; i < t[l - 1]; i++, code++, v++) { h->code[*v] = (uint16_t)code; h->len[*v] = (uint8_t)l; }
}
static void fdct(float *d)
{
    /* Arai, Agui and Nakajima: 5 multiplications a line, the rest of the scale is in the tables */
    for (int pass = 0; pass < 2; pass++) {
        int s = pass ? 8 : 1, step = pass ? 1 : 8;
        for (int i = 0; i < 8; i++) {
            float *p = d + i * step;
            float t0 = p[0] + p[7 * s], t7 = p[0] - p[7 * s], t1 = p[s] + p[6 * s], t6 = p[s] - p[6 * s];
            float t2 = p[2 * s] + p[5 * s], t5 = p[2 * s] - p[5 * s], t3 = p[3 * s] + p[4 * s], t4 = p[3 * s] - p[4 * s];
            float a = t0 + t3, b = t0 - t3, c = t1 + t2, e = t1 - t2, z = (e + b) * 0.707106781f;
            p[0] = a + c; p[4 * s] = a - c; p[2 * s] = b + z; p[6 * s] = b - z;
            a = t4 + t5; c = t5 + t6; e = t6 + t7;
            float z5 = (a - e) * 0.382683433f, z2 = 0.541196100f * a + z5, z4 = 1.306562965f * e + z5, z3 = c * 0.707106781f, u = t7 + z3, v = t7 - z3;
            p[5 * s] = v + z2; p[3 * s] = v - z2; p[s] = u + z4; p[7 * s] = u - z4;
        }
    }
}
static int block(jw_t *o, float *d, const float *q, int dc, const jh_t *hd, const jh_t *ha)
{
    int c[64], run = 0;
    fdct(d);
    for (int i = 0; i < 64; i++) { float v = d[ZZ[i]] * q[ZZ[i]]; c[i] = (int)(v < 0 ? v - .5f : v + .5f); }
    for (int i = 0; i < 64; i++) {
        int v = i ? c[i] : c[0] - dc;
        if (i && !v) { run++; continue; }
        while (run > 15) { jbits(o, ha->code[0xF0], ha->len[0xF0]); run -= 16; }
        int a = v < 0 ? -v : v, n = 0;
        while (a >> n) n++;
        const jh_t *h = i ? ha : hd; int sym = i ? run << 4 | n : n;
        jbits(o, h->code[sym], h->len[sym]);
        if (n) jbits(o, (uint32_t)(v < 0 ? v - 1 : v) & ((1u << n) - 1), n);
        run = 0;
    }
    if (run) jbits(o, ha->code[0], ha->len[0]);
    return c[0];
}
uint8_t *jpeg_encode(const uint32_t *px, int w, int h, int pitch, int quality, uint32_t *len)
{
    static const float AAN[8] = { 1.0f, 1.387039845f, 1.306562965f, 1.175875602f, 1.0f, 0.785694958f, 0.541196100f, 0.275899379f };
    static jh_t H[4]; static float qf[2][64]; uint8_t qt[2][64];
    jw_t o; memset(&o, 0, sizeof o);
    *len = 0;
    if (w < 1 || h < 1 || w > 65500 || h > 65500) return 0;
    o.cap = (uint32_t)w * (uint32_t)h / 4 + 4096; o.b = (uint8_t *)kmalloc(o.cap);
    if (!o.b) return 0;
    if (quality < 1) quality = 1;
    if (quality > 100) quality = 100;
    int s = quality < 50 ? 5000 / quality : 200 - quality * 2;
    for (int t = 0; t < 2; t++) for (int i = 0; i < 64; i++) {
        int v = ((t ? QC : QY)[i] * s + 50) / 100; v = v < 1 ? 1 : v > 255 ? 255 : v;
        qt[t][i] = (uint8_t)v; qf[t][i] = 1.0f / ((float)v * AAN[i / 8] * AAN[i % 8] * 8.0f);
    }
    jhuff(&H[0], DHT + 5); jhuff(&H[1], DHT + 34); jhuff(&H[2], DHT + 213); jhuff(&H[3], DHT + 242);
    static const uint8_t APP0[20] = { 0xFF,0xD8,0xFF,0xE0,0,16,'J','F','I','F',0,1,1,0,0,1,0,1,0,0 };
    for (int i = 0; i < 20; i++) jbyte(&o, APP0[i]);
    jw16(&o, 0xFFDB); jw16(&o, 132);
    for (int t = 0; t < 2; t++) { jbyte(&o, t); for (int i = 0; i < 64; i++) jbyte(&o, qt[t][ZZ[i]]); }
    jw16(&o, 0xFFC0); jw16(&o, 17); jbyte(&o, 8); jw16(&o, h); jw16(&o, w); jbyte(&o, 3);
    jbyte(&o, 1); jbyte(&o, 0x22); jbyte(&o, 0); jbyte(&o, 2); jbyte(&o, 0x11); jbyte(&o, 1); jbyte(&o, 3); jbyte(&o, 0x11); jbyte(&o, 1);
    for (unsigned i = 0; i < sizeof DHT; i++) jbyte(&o, DHT[i]);
    jw16(&o, 0xFFDA); jw16(&o, 12); jbyte(&o, 3); jbyte(&o, 1); jbyte(&o, 0); jbyte(&o, 2); jbyte(&o, 0x11); jbyte(&o, 3); jbyte(&o, 0x11);
    jbyte(&o, 0); jbyte(&o, 63); jbyte(&o, 0);
    int dy = 0, du = 0, dv = 0;
    for (int my = 0; my < h && !o.bad; my += 16) for (int mx = 0; mx < w; mx += 16) {
        float Y[4][64], U[64], V[64];
        memset(U, 0, sizeof U); memset(V, 0, sizeof V);
        for (int y = 0; y < 16; y++) {
            const uint32_t *r = px + (size_t)(my + y < h ? my + y : h - 1) * (size_t)pitch;
            for (int x = 0; x < 16; x++) {
                uint32_t p = r[mx + x < w ? mx + x : w - 1];
                float R = (float)(p >> 16 & 255), G = (float)(p >> 8 & 255), B = (float)(p & 255);
                Y[(y >> 3) * 2 + (x >> 3)][(y & 7) * 8 + (x & 7)] = 0.299f * R + 0.587f * G + 0.114f * B - 128.0f;
                U[(y >> 1) * 8 + (x >> 1)] += (-0.168736f * R - 0.331264f * G + 0.5f * B) * .25f;
                V[(y >> 1) * 8 + (x >> 1)] += (0.5f * R - 0.418688f * G - 0.081312f * B) * .25f;
            }
        }
        for (int i = 0; i < 4; i++) dy = block(&o, Y[i], qf[0], dy, &H[0], &H[1]);
        du = block(&o, U, qf[1], du, &H[2], &H[3]);
        dv = block(&o, V, qf[1], dv, &H[2], &H[3]);
    }
    if (o.bits) jbits(&o, (1u << (8 - o.bits)) - 1, 8 - o.bits);
    jw16(&o, 0xFFD9);
    if (o.bad) { kfree(o.b); return 0; }
    *len = o.n;
    return o.b;
}

/* zip.c -- see zip.h. Inflate (RFC 1951) checks every length it reads: the
   file may be anybody's. Deflate uses the fixed codes, which is enough for
   XML and keeps it short. */
#include "zip.h"
#include <stdlib.h>
#include <string.h>

uint32_t crc32(uint32_t crc, const void *p, size_t n)
{
    static uint32_t t[256];
    const uint8_t *b = p;
    if (!t[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ c >> 1 : c >> 1; t[i] = c; }
    crc = ~crc;
    while (n--) crc = t[(crc ^ *b++) & 255] ^ crc >> 8;
    return ~crc;
}

/* ── inflate ── */
typedef struct { const uint8_t *p, *end; uint32_t bits; int n, bad; } br_t;
typedef struct { uint16_t fast[512], count[16], sym[288]; } huff_t;      /* fast: codes up to 9 bits, length << 12 | symbol */
static const uint16_t LB[31] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258,0,0 };
static const uint8_t  LX[31] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0,0,0 };
static const uint16_t DB[32] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577,0,0 };

static void need(br_t *z, int n) { while (z->n < n) { uint32_t b = 0; if (z->p < z->end) b = *z->p++; else z->bad++; z->bits |= b << z->n; z->n += 8; } }
static uint32_t take(br_t *z, int n)
{
    if (!n) return 0;
    need(z, n);
    uint32_t v = z->bits & ((1u << n) - 1);
    z->bits >>= n; z->n -= n;
    return v;
}
static int build(huff_t *h, const uint8_t *len, int n)
{
    uint16_t at[17], code[17];
    int left = 1;
    memset(h, 0, sizeof *h);
    for (int i = 0; i < n; i++) h->count[len[i]]++;
    h->count[0] = 0;
    at[1] = code[1] = 0;
    for (int i = 1; i < 16; i++) {
        left = left * 2 - h->count[i];
        if (left < 0) return 0;
        at[i + 1] = (uint16_t)(at[i] + h->count[i]);
        code[i + 1] = (uint16_t)((code[i] + h->count[i]) << 1);
    }
    for (int i = 0; i < n; i++) {
        int l = len[i];
        if (!l) continue;
        h->sym[at[l]++] = (uint16_t)i;
        uint32_t c = code[l]++, r = 0;
        if (l > 9) continue;
        for (int k = 0; k < l; k++) r |= (c >> k & 1) << (l - 1 - k);
        for (; r < 512; r += 1u << l) h->fast[r] = (uint16_t)(l << 12 | i);
    }
    return 1;
}
static int decode(br_t *z, const huff_t *h)
{
    need(z, 15);
    uint32_t f = h->fast[z->bits & 511];
    if (f) { int l = (int)(f >> 12); z->bits >>= l; z->n -= l; return (int)(f & 0xFFF); }
    int code = 0, first = 0, at = 0;
    for (int l = 1; l < 16; l++) {
        code |= (int)take(z, 1);
        int c = h->count[l];
        if (code - c < first) return h->sym[at + code - first];
        at += c; first = (first + c) << 1; code <<= 1;
    }
    z->bad = 99;
    return 256;
}
int inflate_mem(const uint8_t *in, size_t n, uint8_t *out, size_t cap)
{
    static const uint8_t ORD[19] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 };
    static huff_t hl, hd;
    br_t z = { in, in + n, 0, 0, 0 };
    size_t at = 0;
    uint8_t len[320];
    for (int last = 0; !last;) {
        last = (int)take(&z, 1);
        int type = (int)take(&z, 2);
        if (z.bad > 4 || type == 3) return -1;
        if (type == 0) {
            z.p -= z.n / 8; z.bits = 0; z.n = 0;
            if (z.end - z.p < 4) return -1;
            size_t k = z.p[0] | (size_t)z.p[1] << 8;
            z.p += 4;
            if ((size_t)(z.end - z.p) < k || at + k > cap) return -1;
            memcpy(out + at, z.p, k); at += k; z.p += k;
            continue;
        }
        if (type == 1) {
            for (int i = 0; i < 288; i++) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            build(&hl, len, 288);
            memset(len, 5, 32); build(&hd, len, 32);
        } else {
            int nl = (int)take(&z, 5) + 257, nd = (int)take(&z, 5) + 1, nc = (int)take(&z, 4) + 4;
            if (nl > 286 || nd > 30) return -1;
            memset(len, 0, sizeof len);
            for (int i = 0; i < nc; i++) len[ORD[i]] = (uint8_t)take(&z, 3);
            if (!build(&hl, len, 19)) return -1;
            memset(len, 0, sizeof len);
            for (int i = 0; i < nl + nd;) {
                int s = decode(&z, &hl), v = 0, k = 1;
                if (z.bad > 4) return -1;
                if (s < 16) v = s;
                else if (s == 16) { if (!i) return -1; v = len[i - 1]; k = 3 + (int)take(&z, 2); }
                else if (s == 17) k = 3 + (int)take(&z, 3);
                else k = 11 + (int)take(&z, 7);
                if (i + k > nl + nd) return -1;
                while (k--) len[i++] = (uint8_t)v;
            }
            if (!build(&hd, len + nl, nd) || !build(&hl, len, nl)) return -1;
        }
        for (;;) {
            int s = decode(&z, &hl);
            if (z.bad > 4) return -1;                    /* reading ahead at the end is allowed, no more */
            if (s < 256) { if (at >= cap) return -1; out[at++] = (uint8_t)s; continue; }
            if (s == 256) break;
            s -= 257;
            if (s > 28) return -1;
            size_t k = LB[s] + take(&z, LX[s]);
            int d = decode(&z, &hd);
            if (d > 29) return -1;
            size_t back = DB[d] + take(&z, d < 4 ? 0 : d / 2 - 1);
            if (back > at || at + k > cap) return -1;
            while (k--) { out[at] = out[at - back]; at++; }
        }
    }
    return (int)at;
}

/* ── deflate ── */
typedef struct { sb_t *o; uint32_t bits; int n; } bw_t;
static void put(bw_t *w, uint32_t v, int n)
{
    w->bits |= v << w->n; w->n += n;
    while (w->n >= 8) { sb_putc(w->o, (int)(w->bits & 255)); w->bits >>= 8; w->n -= 8; }
}
static void put_rev(bw_t *w, uint32_t c, int n) { uint32_t r = 0; for (int i = 0; i < n; i++) r |= (c >> i & 1) << (n - 1 - i); put(w, r, n); }
static void put_sym(bw_t *w, int s)
{
    if (s < 144) put_rev(w, (uint32_t)(0x30 + s), 8);
    else if (s < 256) put_rev(w, (uint32_t)(0x190 + s - 144), 9);
    else if (s < 280) put_rev(w, (uint32_t)(s - 256), 7);
    else put_rev(w, (uint32_t)(0xC0 + s - 280), 8);
}
#define HB 14
void deflate_mem(const uint8_t *in, size_t n, sb_t *out)
{
    bw_t w = { out, 0, 0 };
    int *head = malloc(sizeof(int) << HB), *prev = malloc(sizeof(int) * 32768);
    if (!head || !prev) { free(head); free(prev); out->bad = 1; return; }
    for (int i = 0; i < 1 << HB; i++) head[i] = -1;
    put(&w, 1, 1); put(&w, 1, 2);
    for (size_t i = 0; i < n;) {
        size_t best = 0, dist = 0, max = n - i < 258 ? n - i : 258;
        if (max >= 4) {
            uint32_t h = ((uint32_t)in[i] | (uint32_t)in[i + 1] << 8 | (uint32_t)in[i + 2] << 16) * 2654435761u >> (32 - HB);
            int c = head[h];
            for (int tries = 48; c >= 0 && i - (size_t)c <= 32000 && tries; tries--) {
                size_t k = 0;
                while (k < max && in[(size_t)c + k] == in[i + k]) k++;
                if (k > best) { best = k; dist = i - (size_t)c; if (k == max) break; }
                int q = prev[c & 32767];
                if (q >= c) break;
                c = q;
            }
        }
        size_t step = best >= 4 ? best : 1;
        if (step > 1) {
            int s = 0, d = 0;
            while (s < 28 && LB[s + 1] <= best) s++;
            put_sym(&w, 257 + s); put(&w, (uint32_t)(best - LB[s]), LX[s]);
            while (d < 29 && DB[d + 1] <= dist) d++;
            put_rev(&w, (uint32_t)d, 5); put(&w, (uint32_t)(dist - DB[d]), d < 4 ? 0 : d / 2 - 1);
        } else put_sym(&w, in[i]);
        for (; step; step--, i++) {
            if (i + 3 > n) continue;
            uint32_t h = ((uint32_t)in[i] | (uint32_t)in[i + 1] << 8 | (uint32_t)in[i + 2] << 16) * 2654435761u >> (32 - HB);
            prev[i & 32767] = head[h]; head[h] = (int)i;
        }
    }
    put_sym(&w, 256);
    if (w.n) put(&w, 0, 8 - w.n);
    free(head); free(prev);
}
void zlib_mem(const uint8_t *in, size_t n, sb_t *out)
{
    uint32_t a = 1, b = 0;
    sb_putc(out, 0x78); sb_putc(out, 0x9C);
    deflate_mem(in, n, out);
    for (size_t i = 0; i < n; i++) { a = (a + in[i]) % 65521; b = (b + a) % 65521; }
    sb_putc(out, (int)(b >> 8)); sb_putc(out, (int)(b & 255)); sb_putc(out, (int)(a >> 8)); sb_putc(out, (int)(a & 255));
}

/* ── the zip itself ── */
static uint32_t r16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t r32(const uint8_t *p) { return r16(p) | r16(p + 2) << 16; }
static void w16(sb_t *b, uint32_t v) { sb_putc(b, (int)(v & 255)); sb_putc(b, (int)(v >> 8 & 255)); }
static void w32(sb_t *b, uint32_t v) { w16(b, v & 0xFFFF); w16(b, v >> 16); }

static zent_t *add(zip_t *z)
{
    if (z->n == z->cap) {
        int c = z->cap ? z->cap * 2 : 32;
        zent_t *e = realloc(z->e, sizeof *e * (size_t)c);
        if (!e) return 0;
        z->e = e; z->cap = c;
    }
    zent_t *e = &z->e[z->n++];
    memset(e, 0, sizeof *e);
    return e;
}
int zip_open(zip_t *z, uint8_t *f, size_t n)
{
    memset(z, 0, sizeof *z);
    z->file = f; z->nfile = n;
    size_t e = n < 22 ? 0 : n - 22;
    if (n < 22) return 0;
    while (r32(f + e) != 0x06054b50) { if (!e || n - e > 66000) return 0; e--; }
    uint32_t count = r16(f + e + 10), at = r32(f + e + 16);
    for (uint32_t i = 0; i < count; i++) {
        if (at > n || n - at < 46 || r32(f + at) != 0x02014b50) return 0;
        const uint8_t *h = f + at;
        uint32_t nl = r16(h + 28), xl = r16(h + 30), cl = r16(h + 32), lo = r32(h + 42), cs = r32(h + 20);
        if (n - at < 46 + (size_t)nl + xl + cl || lo > n || n - lo < 30 || r32(f + lo) != 0x04034b50) return 0;
        size_t d = (size_t)lo + 30 + r16(f + lo + 26) + r16(f + lo + 28);
        if (d > n || n - d < cs || (r16(h + 8) & 1)) return 0;         /* cut off, or with a password */
        zent_t *q = add(z);
        if (!q || !(q->name = strndup((const char *)h + 46, nl))) return 0;
        q->data = f + d; q->csize = cs; q->size = r32(h + 24); q->crc = r32(h + 16); q->method = (int)r16(h + 10);
        if (nl && q->name[nl - 1] == '/') q->gone = 1;                 /* a folder: nothing in it */
        at += 46 + nl + xl + cl;
    }
    return z->n > 0;
}
int zip_find(const zip_t *z, const char *name)
{
    if (*name == '/') name++;
    for (int i = 0; i < z->n; i++) if (!z->e[i].gone && !strcasecmp(z->e[i].name, name)) return i;
    return -1;
}
char *zip_get(const zip_t *z, const char *name, size_t *n)
{
    int i = zip_find(z, name);
    if (n) *n = 0;
    if (i < 0) return 0;
    const zent_t *e = &z->e[i];
    uint32_t size = e->fresh ? e->nfresh : e->size;
    if (size > 256u << 20) return 0;
    char *o = malloc((size_t)size + 1);
    if (!o) return 0;
    if (e->fresh) memcpy(o, e->fresh, size);
    else if (e->method == 0 && e->csize == size) memcpy(o, e->data, size);
    else if (e->method != 8 || inflate_mem(e->data, e->csize, (uint8_t *)o, size) != (int)size || crc32(0, o, size) != e->crc) { free(o); return 0; }
    o[size] = 0;
    if (n) *n = size;
    return o;
}
int zip_put(zip_t *z, const char *name, const void *data, size_t n)
{
    int i = zip_find(z, name);
    char *c = malloc(n + 1);
    if (!c) return 0;
    memcpy(c, data, n); c[n] = 0;
    if (i < 0) {
        zent_t *e = add(z);
        if (!e || !(e->name = strdup(*name == '/' ? name + 1 : name))) { free(c); return 0; }
        i = z->n - 1;
    }
    free(z->e[i].fresh);
    z->e[i].fresh = c; z->e[i].nfresh = (uint32_t)n;
    return 1;
}
void zip_del(zip_t *z, const char *name) { int i = zip_find(z, name); if (i >= 0) z->e[i].gone = 1; }
int zip_write(zip_t *z, sb_t *o)
{
    sb_t dir = { 0 };
    int count = 0;
    for (int i = 0; i < z->n; i++) {
        zent_t *e = &z->e[i];
        if (e->gone) continue;
        uint32_t at = (uint32_t)o->n, crc = e->crc, cs = e->csize, size = e->size;
        int method = e->method;
        const void *data = e->data;
        sb_t c = { 0 };
        if (e->fresh) {
            crc = crc32(0, e->fresh, e->nfresh); size = e->nfresh;
            deflate_mem((const uint8_t *)e->fresh, size, &c);
            if (c.bad) { o->bad = 1; break; }
            method = 8; data = c.p; cs = (uint32_t)c.n;
            if (cs >= size) { method = 0; data = e->fresh; cs = size; }
        }
        for (int k = 0; k < 2; k++) {                    /* in front of the part, and in the list at the end */
            sb_t *b = k ? &dir : o;
            w32(b, k ? 0x02014b50 : 0x04034b50);
            if (k) w16(b, 20);
            w16(b, 20); w16(b, 0x800); w16(b, (uint32_t)method); w16(b, 0); w16(b, 0x5A21);     /* a fixed date: 1 January 2025 */
            w32(b, crc); w32(b, cs); w32(b, size); w16(b, (uint32_t)strlen(e->name)); w16(b, 0);
            if (k) { w16(b, 0); w16(b, 0); w16(b, 0); w32(b, 0); w32(b, at); }
            sb_puts(b, e->name);
        }
        sb_add(o, data, cs);
        sb_free(&c);
        count++;
    }
    uint32_t at = (uint32_t)o->n;
    sb_add(o, dir.p ? dir.p : "", dir.n);
    w32(o, 0x06054b50); w16(o, 0); w16(o, 0); w16(o, (uint32_t)count); w16(o, (uint32_t)count); w32(o, (uint32_t)dir.n); w32(o, at); w16(o, 0);
    int ok = !o->bad && !dir.bad;
    sb_free(&dir);
    return ok;
}
void zip_close(zip_t *z)
{
    for (int i = 0; i < z->n; i++) { free(z->e[i].name); free(z->e[i].fresh); }
    free(z->e); free(z->file);
    memset(z, 0, sizeof *z);
}

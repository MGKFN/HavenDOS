/* mp4in.c -- the index of an .mp4 (ISO/IEC 14496-12 and -14).
 *
 * The box "moov" says where each frame of video and each packet of sound
 * lies in the file and when it is due. It is read whole (a two hour film's is
 * about 6 MB) and turned into one plain table a track. Every number in it is
 * somebody else's: all of them are checked against the box they are in. */
#include "mp4in.h"
#include <stdlib.h>
#include <string.h>

typedef struct { const uint8_t *p; uint32_t n; } box_t;
#define FCC(a, b, c, d) ((uint32_t)(a) << 24 | (uint32_t)(b) << 16 | (uint32_t)(c) << 8 | (uint32_t)(d))

static uint32_t u32(const uint8_t *p) { return FCC(p[0], p[1], p[2], p[3]); }
static uint32_t at32(box_t b, uint32_t o) { return o <= b.n && b.n - o >= 4 ? u32(b.p + o) : 0; }
static uint32_t at16(box_t b, uint32_t o) { return o <= b.n && b.n - o >= 2 ? (uint32_t)b.p[o] << 8 | b.p[o + 1] : 0; }

/* the next box inside b from *at on */
static int next(box_t b, uint32_t *at, uint32_t *name, box_t *in)
{
    if (*at > b.n || b.n - *at < 8) return 0;
    uint32_t left = b.n - *at, n = u32(b.p + *at), head = 8;
    *name = u32(b.p + *at + 4);
    if (n == 1) { if (left < 16 || u32(b.p + *at + 8)) return 0; n = u32(b.p + *at + 12); head = 16; }
    if (n == 0) n = left;
    if (n < head || n > left) return 0;
    in->p = b.p + *at + head; in->n = n - head; *at += n;
    return 1;
}
static box_t find(box_t b, uint32_t name)
{
    uint32_t at = 0, k; box_t in;
    while (next(b, &at, &k, &in)) if (k == name) return in;
    return (box_t){ 0, 0 };
}
static uint8_t *keep(const uint8_t *p, uint32_t n) { uint8_t *q = malloc(n + 8); if (q) { memcpy(q, p, n); memset(q + n, 0, 8); } return q; }

/* esds: descriptors in descriptors; the sound's own setup is number 5 */
static void esds(trk_t *t, box_t b)
{
    uint32_t p = 4;
    while (p + 2 <= b.n) {
        int tag = b.p[p++]; uint32_t n = 0;
        for (int i = 0; i < 4 && p < b.n; i++) { int c = b.p[p++]; n = n << 7 | (c & 127); if (!(c & 128)) break; }
        if (tag == 3) { if (p + 3 > b.n) return; int f = b.p[p + 2]; p += 3 + (f & 128 ? 2 : 0) + (f & 32 ? 2 : 0); if (f & 64) { if (p >= b.n) return; p += 1u + b.p[p]; } }
        else if (tag == 4) { if (p >= b.n) return; if (b.p[p] != 0x40 && b.p[p] != 0x67) { strcpy(t->other, "MP3"); return; } p += 13; }
        else if (tag == 5) { if (n < 2 || n > 64 || p > b.n || b.n - p < n) return; t->extra = keep(b.p + p, n); t->extran = (int)n; t->kind = T_AAC; return; }
        else p += n;
    }
}
static void entry(trk_t *t, box_t stsd, int video)
{
    uint32_t at = 8, name; box_t e, c;
    if (!next(stsd, &at, &name, &e)) return;
    for (int i = 0; i < 4; i++) { int ch = (int)(name >> (24 - 8 * i) & 255); t->other[i] = (char)(ch > 32 && ch < 127 ? ch : '?'); }
    if (video) {
        t->w = (int)at16(e, 24); t->h = (int)at16(e, 26);
        if (e.n < 78) return;
        c = (box_t){ e.p + 78, e.n - 78 };
        if (name == FCC('a','v','c','1') || name == FCC('a','v','c','3')) {
            box_t a = find(c, FCC('a','v','c','C'));
            if (a.n >= 7 && a.n < 65536) { t->extra = keep(a.p, a.n); t->extran = (int)a.n; t->kind = T_AVC; t->other[0] = 0; }
        }
    } else {
        uint32_t skip = 28, ver = at16(e, 8);                    /* QuickTime's longer ones */
        if (ver == 1) skip = 44;
        if (ver == 2) skip = 64;
        if (e.n < skip) return;
        c = (box_t){ e.p + skip, e.n - skip };
        if (name != FCC('m','p','4','a')) return;
        box_t d = find(c, FCC('e','s','d','s'));
        if (!d.p) d = find(find(c, FCC('w','a','v','e')), FCC('e','s','d','s'));
        t->other[0] = 0;
        if (d.p) esds(t, d);
    }
}

static int ms_of(int64_t v, uint32_t scale) { int64_t r = v * 1000 / (int64_t)scale; return r > 0x7FFFFFFF ? 0x7FFFFFFF : r < -0x7FFFFFFF ? -0x7FFFFFFF : (int)r; }

static int table(trk_t *t, box_t stbl, uint32_t scale, int64_t shift, uint32_t fsize)
{
    box_t sz = find(stbl, FCC('s','t','s','z')), sc = find(stbl, FCC('s','t','s','c')), co = find(stbl, FCC('s','t','c','o')), c64 = find(stbl, FCC('c','o','6','4'));
    box_t ts = find(stbl, FCC('s','t','t','s')), ct = find(stbl, FCC('c','t','t','s')), ss = find(stbl, FCC('s','t','s','s'));
    uint32_t one = at32(sz, 4), n = at32(sz, 8), nc = co.p ? at32(co, 4) : at32(c64, 4), nsc = at32(sc, 4);
    if (!n || n > 4000000 || !nc || !nsc || (!one && (sz.n - 12) / 4 < n) || (co.p ? (co.n - 8) / 4 < nc : c64.n < 8 || (c64.n - 8) / 8 < nc) || (sc.n - 8) / 12 < nsc) return 0;
    smp_t *s = calloc(n, sizeof *s);
    if (!s) return 0;
    /* where: runs of chunks with as many samples each */
    uint32_t i = 0;
    for (uint32_t r = 0, c = 0; c < nc && i < n; c++) {
        while (r + 1 < nsc && at32(sc, 8 + (r + 1) * 12) <= c + 1) r++;
        uint32_t per = at32(sc, 12 + r * 12), hi = co.p ? 0 : at32(c64, 8 + c * 8), off = co.p ? at32(co, 8 + c * 4) : at32(c64, 12 + c * 8);
        for (uint32_t k = 0; k < per && i < n; k++, i++) {
            uint32_t z = one ? one : at32(sz, 12 + i * 4);
            if (hi || off > fsize || z > fsize - off || z > 32u << 20) { n = i; break; }       /* a file that was cut short: what is there */
            s[i].off = off; s[i].size = z; off += z;
        }
    }
    n = i < n ? i : n;
    /* when */
    int64_t d = 0; uint32_t e = 0, ne = at32(ts, 4), left = 0, step = 0;
    uint32_t ce = 0, nce = at32(ct, 4), cleft = 0; int32_t cadd = 0;
    for (i = 0; i < n; i++) {
        while (!left && e < ne && 16 + e * 8 <= ts.n) { left = at32(ts, 8 + e * 8); step = at32(ts, 12 + e * 8); e++; }
        while (!cleft && ce < nce && 16 + ce * 8 <= ct.n) { cleft = at32(ct, 8 + ce * 8); cadd = (int32_t)at32(ct, 12 + ce * 8); ce++; }
        s[i].dts = ms_of(d - shift, scale); s[i].pts = ms_of(d + (cleft ? cadd : 0) - shift, scale);
        s[i].key = !ss.p;
        d += step;
        if (left) left--;
        if (cleft) cleft--;
    }
    for (i = 0; ss.p && i < at32(ss, 4) && 12 + i * 4 <= ss.n; i++) { uint32_t k = at32(ss, 8 + i * 4); if (k && k <= n) s[k - 1].key = 1; }
    if (n) s[0].key = 1;
    t->s = s; t->n = (int)n;
    return n > 0;
}
static void track(mp4_t *m, box_t trak, uint32_t mscale, uint32_t fsize)
{
    box_t mdia = find(trak, FCC('m','d','i','a')), hd = find(mdia, FCC('m','d','h','d')), tk = find(trak, FCC('t','k','h','d'));
    uint32_t what = at32(find(mdia, FCC('h','d','l','r')), 8);
    int video = what == FCC('v','i','d','e');
    if (!video && what != FCC('s','o','u','n')) return;
    trk_t *t = video ? &m->v : &m->a;
    if (t->kind) return;                                        /* the first one that can be played */
    uint32_t scale = hd.n && hd.p[0] == 1 ? at32(hd, 20) : at32(hd, 12);
    box_t stbl = find(find(mdia, FCC('m','i','n','f')), FCC('s','t','b','l')), stsd = find(stbl, FCC('s','t','s','d'));
    if (!scale || !stsd.p) return;
    entry(t, stsd, video);
    if (!t->kind) return;
    /* the edit list: the film may begin inside the track, or later */
    int64_t shift = 0;
    box_t el = find(find(trak, FCC('e','d','t','s')), FCC('e','l','s','t'));
    if (el.p) {
        int v1 = el.p[0] == 1, ne = (int)at32(el, 4); uint32_t p = 8;
        for (int i = 0; i < ne && i < 4 && p + (v1 ? 20u : 12u) <= el.n; i++, p += v1 ? 20 : 12) {
            uint32_t len = at32(el, v1 ? p + 4 : p); int32_t start = (int32_t)at32(el, v1 ? p + 12 : p + 4);
            if (start < 0) { if (mscale) shift -= (int64_t)len * scale / mscale; continue; }
            shift += start; break;
        }
    }
    if (video) {                                                /* a phone held upright */
        uint32_t o = tk.n && tk.p[0] == 1 ? 52 : 40; int32_t a = (int32_t)at32(tk, o), b = (int32_t)at32(tk, o + 4);
        t->turn = a > 0 ? 0 : a < 0 ? 180 : b > 0 ? 90 : b < 0 ? 270 : 0;
    }
    if (!table(t, stbl, scale, shift, fsize)) { t->kind = T_NONE; free(t->extra); t->extra = 0; }
}

int mp4_open(mp4_t *m, const src_t *f, const char **why)
{
    uint8_t h[16]; uint32_t at = 0, n = 0, from = 0; int frag = 0;
    memset(m, 0, sizeof *m);
    *why = "This is not an MP4 file, or it is damaged";
    for (int i = 0; i < 4096 && at < f->size && f->size - at >= 8; i++) {
        if (f->at(f->ctx, at, h, 16) < 8) break;
        uint32_t z = u32(h), name = u32(h + 4), head = 8;
        if (z == 1) { if (u32(h + 8)) break; z = u32(h + 12); head = 16; }
        if (z == 0) z = f->size - at;
        if (z < head) break;
        if (name == FCC('m','o','o','v') && z <= f->size - at) { from = at + head; n = z - head; }
        if (name == FCC('m','o','o','f')) { frag = 1; break; }
        if (z > f->size - at) break;
        at += z;
    }
    if (!n) return 0;
    if (n > 64u << 20) return 0;
    uint8_t *b = malloc(n);
    if (!b) { *why = "Not enough memory for this film"; return 0; }
    if (f->at(f->ctx, from, b, n) != (int)n) { free(b); return 0; }
    box_t moov = { b, n }, in, mv = find(moov, FCC('m','v','h','d')); uint32_t p = 0, name;
    uint32_t mscale = mv.n && mv.p[0] == 1 ? at32(mv, 20) : at32(mv, 12);
    while (next(moov, &p, &name, &in)) if (name == FCC('t','r','a','k')) track(m, in, mscale, f->size);
    free(b);
    for (int k = 0; k < 2; k++) {
        trk_t *t = k ? &m->a : &m->v;
        if (!t->n) continue;
        int e = t->s[t->n - 1].pts + (t->n > 1 ? (t->s[t->n - 1].dts - t->s[0].dts) / (t->n - 1) : 0);
        if (e > m->ms) m->ms = e;
    }
    if (m->v.kind || m->a.kind) return 1;
    *why = frag ? "This MP4 is made for streaming (in pieces), which is not supported" : "Nothing in this file can be played";
    return 0;
}
void mp4_close(mp4_t *m) { free(m->v.s); free(m->v.extra); free(m->a.s); free(m->a.extra); memset(m, 0, sizeof *m); }

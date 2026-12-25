/* kernel/gl.c -- v0.9.20.2: 3D, drawn by the processor.

   OpenGL 1.x, the kind of before shaders: glBegin, matrices, eight lights,
   fog, textures, blending, vertex arrays, display lists. Written for
   HavenDOS. TinyGL cannot blend by alpha and wants every texture one size;
   PortableGL has only the later OpenGL, with shaders. What people want to
   bring here (block worlds, the shooters of the nineties) is this one.

   WHO USES IT. Apps in C through haven_abi_t.gl (sdk/lib/gl.c has the
   gl... names), Python apps through the haven3d module, and the 3D
   screensaver directly. All of them get the table at the end of this file.
   If HavenDOS learns to drive a graphics chip one day, that goes behind
   the same table, and apps built today get it.

   A CONTEXT (hv_glctx) is one app's 3D: every function takes it first and
   there is nothing global here that changes, so several apps can draw at
   once. Tasks only switch in calls that can wait, and nothing here waits.

   THE WAY OF A CORNER
     vertex()    object space -> eye -> clip space; light; texgen
     prim()      corners to triangles, by the glBegin mode
     clip_tri()  cuts off what is behind the eye or far outside
     raster()    pixels (gl_raster.inc, which explains itself)

   Depth is 30 bits in a 32-bit number. The stencil buffer is made when
   GL_STENCIL_TEST is first switched on; hardly anything does.

   Compiles on a PC too: tests/test_gl.c draws scenes with it, on 32 and
   64-bit, and tools/gl_compare.py puts them beside Mesa's.              */
#pragma GCC diagnostic ignored "-Wpsabi"        /* four ints in one value, only inside this file */
#ifdef GL_HOSTED
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#else
#include "../include/types.h"
#include "../include/string.h"
#endif
#define HV_GL_NO_FUNCTIONS
#include "../sdk/include/GL/gl.h"
#include "../sdk/include/haven_gl.h"
#include "../include/gl3d.h"

extern void *kmalloc(size_t n);
extern void  kfree(void *p);
extern void *pmm_alloc_contig(uint32_t pages);
extern void  pmm_free_contig(void *p, uint32_t pages);

/* ── arithmetic the compiler has no instruction for by itself ──────── */

#ifdef __x86_64__
static inline float sqrtf_(float x) { __asm__("sqrtss %0, %0" : "+x"(x)); return x; }
static inline int   f2i(float x)    { return (int)x; }
static inline int64_t d2ll(double x) { return (int64_t)x; }
#else
static inline float sqrtf_(float x) { __asm__("fsqrt" : "+t"(x)); return x; }
static inline int   f2i(float x)    { int i; __asm__("fistpl %0" : "=m"(i) : "t"(x) : "st"); return i; }
static inline int64_t d2ll(double x) { int64_t i; __asm__("fistpll %0" : "=m"(i) : "t"(x) : "st"); return i; }
#endif
static inline int ifloor(float x) { int i = f2i(x); return i - (x < (float)i); }
static inline float clampf(float v, float lo, float hi) { return !(v > lo) ? lo : v > hi ? hi : v; }     /* lo when it is no number */
static void sincos_(double deg, float *s, float *c)
{
    long double si, co;
    while (deg > 360) deg = deg > 1e9 ? 0 : deg - 360 * (double)(int64_t)(deg / 360);
    while (deg < -360) deg = deg < -1e9 ? 0 : deg + 360 * (double)(int64_t)(-deg / 360);
    __asm__("fsincos" : "=t"(co), "=u"(si) : "0"((long double)deg * 0.017453292519943295769L));
    *s = (float)si; *c = (float)co;
    if (deg == 90 || deg == -270) { *s = 1; *c = 0; }          /* the turns that must be exact */
    else if (deg == 180 || deg == -180) { *s = 0; *c = -1; }
    else if (deg == 270 || deg == -90) { *s = -1; *c = 0; }
}
/* 2^x for x <= 0, to about 1/5000: fog and highlights */
static float exp2f_(float x)
{
    union { uint32_t u; float f; } k;
    if (x < -120) return 0;
    if (x > 0) return 1;
    int i = ifloor(x);
    float f = x - (float)i;
    k.u = (uint32_t)(i + 127) << 23;
    return k.f * (1 + f * (0.69314f + f * (0.24013f + f * (0.05583f + f * 0.0089f))));
}
static float powf_(float x, float y)                           /* 0 <= x <= 1, y >= 0 */
{
    long double l;
    if (y == 0) return 1;
    if (x <= 0) return 0;
    if (x >= 1) return 1;
    __asm__("fyl2x" : "=t"(l) : "0"((long double)x), "u"((long double)y) : "st(1)");
    return exp2f_((float)l);
}

/* ── what a context holds ──────────────────────────────────────────── */

#define NLIGHT  8
#define NMV     32
#define NPROJ   8
#define NTEXM   8
#define NATTR   16
#define NLEVEL  13                                             /* 4096 down to 1 */
#define TEXMAX  4096

typedef struct tex {
    GLuint id; struct tex *next;
    int w, h, top;                                             /* level 0, and the last level there is */
    int alpha, automip;
    int ws, wt, min, mag;
    float eps, ept;
    uint32_t *px[NLEVEL]; int lw[NLEVEL], lh[NLEVEL], lws[NLEVEL];
    uint32_t batch;                                            /* triangles waiting to be drawn use it: see touch() */
} tex_t;                                                       /* pixels: 0xAARRGGBB */
typedef struct vbuf { GLuint id; struct vbuf *next; uint8_t *p; size_t n; } vbuf_t;
typedef struct dlist { GLuint id; struct dlist *next; uint32_t *w; uint32_t n, cap; } dlist_t;

typedef struct { float amb[4], dif[4], spec[4], pos[4], dir[3], sexp, cut, cutdeg, att[3]; } light_t;
typedef struct { float amb[4], dif[4], spec[4], emi[4], shin; } mat_t;
typedef struct { GLint size; GLenum type; GLsizei stride; const uint8_t *p; vbuf_t *buf; int on; } arr_t;
enum { AR_V, AR_N, AR_C, AR_T, AR_COUNT };

#define ON_ALPHA    0x1u
#define ON_BLEND    0x2u
#define ON_CULL     0x4u
#define ON_DEPTH    0x8u
#define ON_FOG      0x10u
#define ON_LIGHT    0x20u
#define ON_SCISSOR  0x40u
#define ON_STENCIL  0x80u
#define ON_TEX      0x100u
#define ON_GENS     0x200u
#define ON_GENT     0x400u
#define ON_NORMAL   0x800u
#define ON_CMAT     0x1000u
#define ON_OFILL    0x2000u
#define ON_OLINE    0x4000u
#define ON_OPOINT   0x8000u
#define ON_ROUND    0x10000u                                   /* taken, no effect: smooth points and lines, dither */
#define ON_L0       0x100000u                                  /* .. eight of them */

typedef struct {                                               /* all of what glPushAttrib can keep */
    uint32_t on;
    float color[4], normal[3], tc[2];
    float clear[4], cleard; int clears;
    int vx, vy, vw, vh, scx, scy, scw, sch;
    float dn, df;
    int zfunc, zmask, afunc; uint32_t aref; float areff;
    int bsrc, bdst; uint32_t cmask;                            /* 0x00RRGGBB */
    int sfunc, sref; uint32_t smask, swmask; int sfail, szfail, spass; int samask;
    int cull, front, shade, pmode[2];
    float ofac, ounits, lwidth, psize;
    int matmode;
    light_t light[NLIGHT]; mat_t mat[2];
    float lmamb[4]; int twoside, localv, cmface, cmmode;
    int fmode; float fdens, fstart, fend, fcol[4];
    int envmode; float envcol[4]; uint32_t envrgba;
    int genmode[2]; float gobj[2][4], geye[2][4];
    GLuint tex;
} state_t;

typedef struct { float c[4]; float a[7]; float back[4]; } vtx_t;           /* clip space; s t b g r a fog, colours 0..255 */

typedef int32_t i4 __attribute__((vector_size(16)));           /* b g r a */
/* ── what a triangle hands to its rows ─────────────────────────────── */

enum { A_S, A_T, A_B, A_G, A_R, A_A, A_FOG, A_N };              /* what a corner carries */
typedef struct { int32_t x, y; double z; float iw; float a[A_N]; } sv_t;   /* on the screen; a[] over w */

#define SUB   8                                                /* corners are to 1/256 pixel */
#define STEP  16
#define ZBASE 1048576.0                                        /* room for rounding below 0 */
#define ZMAX  1073741824.0

/* The settings, as the rows need them. Every triangle that is written down
   points to the ones it was drawn with. */
typedef struct {
    uint32_t *cb, *zb; uint8_t *sb; int cs, zs;
    int x0, y0, x1, y1;                                        /* draw only here */
    /* depth: skip a pixel when z >= what is there + zk */
    int zt, zw; uint32_t zk;
    uint32_t amin;                                             /* alpha test: pass from here up */
    /* texture */
    const tex_t *tex;
    int minlin, maglin, mips, sametex;
    /* fog */
    int fog; uint32_t fogc; float fa, fb;
    /* for the rare kinds: as in state_t */
    struct {
        uint32_t on, aref, cmask, smask, swmask, envrgba;
        int zfunc, afunc, bsrc, bdst, sfunc, sref, sfail, szfail, spass, envmode;
    } s;
} rs_t;
/* one triangle, ready to be drawn: how everything changes over it, and its sides */
struct tri;
typedef void (*span_fn)(const rs_t *r, const struct tri *t, int y, int x, int n);
typedef struct tri {
    span_fn span; const rs_t *r;
    double z0, zx, zy; uint32_t dz;
    float ox, oy;                                              /* where a0 holds */
    float w0, wx, wy, a0[A_N], ax[A_N], ay[A_N];
    float slo, shi, tlo, thi;
    int32_t flat[4];                                           /* not an i4: memory here is not always at 16 */
    int32_t x[3], y[3];                                        /* the corners, from the top */
    int64_t gl, gs[2];                                         /* the long side and the two short ones: x for one y */
    int ya, yb, yc, right;                                     /* rows ya..yb..yc; right: b is right of the long side */
} tri_t;

/* ── drawing with every core (kernel/smp.c) ──────────────────────────
   A triangle is not drawn at once but written down. When enough are, or
   when somebody wants to see the picture, it is cut into bands of BAND
   rows, and every core takes the next band and draws in it what touches
   it, in the order it was written down. A row belongs to one band, so no
   two cores ever write the same pixel, and the result is to the bit what
   one core would have drawn. */
#define BAND    16
#define NBAND   (4096 / BAND)
#define QTRI    4096                                           /* triangles written down at most */
#define QSET    512                                            /* settings */
#define QBIN    (QTRI * 8)                                     /* "this triangle touches this band" */
#define FEW     24000                                          /* pixels: below it one core is as fast */
typedef struct {
    tri_t t[QTRI]; rs_t r[QSET]; uint16_t bin[QBIN]; uint32_t from[NBAND + 1];
} queue_t;

typedef struct mem {
    struct mem *next, *prev; struct hv_glctx *own; uint32_t pages, bytes;
#ifndef __LP64__
    uint32_t pad[3];                                           /* 32 bytes both ways */
#endif
} mem_t;
#define MEM_MAX (256u * 1024 * 1024)                           /* for one app: textures, meshes, depth */

struct hv_glctx {
    mem_t mem; uint32_t used;                                                 /* everything that was allocated for it */
    GLenum err;
    uint32_t *px; int w, h, stride, vpset;
    int zcap, bw, bh;
    state_t s;
    state_t *attr[NATTR]; GLbitfield attrm[NATTR]; int nattr;
    float mv[NMV][16], proj[NPROJ][16], texm[NTEXM][16];
    int nmv, nproj, ntexm;
    float mvp[16], nm[9]; int texid;                           /* from the tops; dirty when they changed */
    int mdirty, rdirty;
    /* glBegin */
    int in, mode, n, flip;
    vtx_t v[4];
    /* arrays */
    arr_t arr[AR_COUNT];
    vbuf_t *bufs, *bind, *ibind; tex_t *texs, *tex; dlist_t *lists;
    GLuint nextbuf, nexttex, nextlist;
    int urow, usr, usp, ualign, prow, psr, psp, palign;
    /* display lists */
    dlist_t *rec; int recrun, depth;
    /* drawing */
    rs_t r;
    int span_tex, span_col, span_mode;
    int32_t flat[4];
    /* waiting to be drawn */
    tri_t one;                                                 /* without a queue: the one being drawn */
    queue_t *q; int nt, nr, nbin, rnew, late, noq; uint32_t work, batch;
    int zap; uint32_t zapk, zapz;                              /* and before them, the whole picture cleared */
    void (*watch)(void *arg); void *warg; uint32_t beats;      /* gl3d_watch() */
};
typedef hv_glctx C;

#include "gl_raster.inc"

/* ── the queue ─────────────────────────────────────────────────────── */

extern void smp_run(void (*fn)(void *arg, int i), void *arg, int n);         /* include/smp.h */
extern int  smp_cores(void);
static void *get(C *c, size_t n);
static void flush(C *c);

static void clear_rows(C *c, int y0, int y1)
{
    for (int y = y0; y < y1; y++) {
        if (c->zap & 1) { uint32_t *p = c->px + (intptr_t)y * c->stride, k = c->zapk; for (int x = 0; x < c->w; x++) p[x] = k; }
        if (c->zap & 2) { uint32_t *p = c->r.zb + (intptr_t)y * c->bw, k = c->zapz; for (int x = 0; x < c->w; x++) p[x] = k; }
    }
}
static void band(void *arg, int b)
{
    C *c = (C *)arg;
    const queue_t *q = c->q;
    int y0 = b * BAND, y1 = y0 + BAND < c->h ? y0 + BAND : c->h;
    if (c->zap) clear_rows(c, y0, y1);
    for (uint32_t i = q->from[b]; i < q->from[b + 1]; i++) walk(&q->t[q->bin[i]], y0, y1);
}
/* what is waiting is forgotten: drawn, or not wanted any more */
static void drop(C *c)
{
    c->nt = c->nr = c->nbin = 0; c->work = 0; c->zap = 0;
    c->rnew = 1; c->batch++;
}
static void flush(C *c)
{
    queue_t *q = c->q;
    if (!q || (!c->nt && !c->zap)) return;
    if (c->work < FEW) {
        if (c->zap) clear_rows(c, 0, c->h);
        for (int i = 0; i < c->nt; i++) walk(&q->t[i], 0, c->h);
    } else {
        int nb = (c->h + BAND - 1) / BAND;
        uint32_t at = 0;
        memset(q->from, 0, sizeof q->from);
        for (int i = 0; i < c->nt; i++)
            for (int b = q->t[i].ya / BAND, e = (q->t[i].yc - 1) / BAND; b <= e; b++) q->from[b]++;
        for (int b = 0; b <= nb; b++) q->from[b] = at += q->from[b];
        /* from the last to the first: each band's list ends up in order, and from[] at its start */
        for (int i = c->nt; i-- > 0; )
            for (int b = q->t[i].ya / BAND, e = (q->t[i].yc - 1) / BAND; b <= e; b++) q->bin[--q->from[b]] = (uint16_t)i;
        smp_run(band, c, nb);
    }
    drop(c);
}
/* before a texture changes: what was drawn with it as it was */
static void touch(C *c, const tex_t *t) { if (c->nt && t->batch == c->batch) flush(c); }

static tri_t *next_tri(C *c)
{
    queue_t *q = c->q;
    if (!q) { c->one.r = &c->r; return &c->one; }
    if (c->nt == QTRI || c->nbin > QBIN - NBAND) flush(c);
    if (c->rnew) {
        c->rnew = 0;
        if (!c->nr || memcmp(&q->r[c->nr - 1], &c->r, sizeof c->r)) {
            if (c->nr == QSET) { flush(c); c->rnew = 0; }
            memcpy(&q->r[c->nr++], &c->r, sizeof c->r);
        }
        if (c->r.tex) c->tex->batch = c->batch;
    }
    tri_t *t = &q->t[c->nt];
    t->r = &q->r[c->nr - 1];
    return t;
}
static void keep_tri(C *c, int px)
{
    if (!c->q) { walk(&c->one, 0, c->h); return; }
    const tri_t *t = &c->q->t[c->nt++];
    c->nbin += (t->yc - 1) / BAND - t->ya / BAND + 1;
    c->work += (uint32_t)px;
}

/* An app can ask for hours of drawing in one call (a list of lists of
   lists). So whoever runs one that is not trusted can look in now and then,
   and need not come back: nothing is half done here. */
static inline void beat(C *c) { if (__builtin_expect(c->watch != 0, 0) && !(++c->beats & 63)) c->watch(c->warg); }

static void err(C *c, GLenum e) { if (!c->err) c->err = e; }

/* ── memory: a list, so that an app that dies leaves nothing ───────── */

static void *get(C *c, size_t n)
{
    mem_t *m;
    uint32_t pages = 0;
    if (n > MEM_MAX || (c && c->used + (uint32_t)n > MEM_MAX)) { if (c) err(c, GL_OUT_OF_MEMORY); return 0; }
    if (n + sizeof *m >= 16384) {
        pages = (uint32_t)((n + sizeof *m + 4095) / 4096);
        m = (mem_t *)pmm_alloc_contig(pages);
    } else m = (mem_t *)kmalloc(n + sizeof *m);
    if (!m) { if (c) err(c, GL_OUT_OF_MEMORY); return 0; }
    memset(m, 0, n + sizeof *m);
    m->pages = pages; m->bytes = (uint32_t)n;
    if (c) {
        m->own = c; c->used += m->bytes;
        m->next = &c->mem; m->prev = c->mem.prev;
        c->mem.prev->next = m; c->mem.prev = m;
    }
    return m + 1;
}
static void put(void *p)
{
    if (!p) return;
    mem_t *m = (mem_t *)p - 1;
    if (m->next) { m->own->used -= m->bytes; m->prev->next = m->next; m->next->prev = m->prev; }
    if (m->pages) pmm_free_contig(m, m->pages);
    else kfree(m);
}

/* ── display lists: what is written down ───────────────────────────── */

enum {
    OP_ENABLE = 1, OP_DISABLE, OP_PUSHATTR, OP_POPATTR, OP_CLEAR, OP_CLEARCOLOR, OP_CLEARDEPTH, OP_CLEARSTENCIL, OP_VIEWPORT, OP_SCISSOR,
    OP_DEPTHRANGE, OP_DEPTHFUNC, OP_DEPTHMASK, OP_ALPHAFUNC, OP_BLENDFUNC, OP_COLORMASK, OP_SFUNC, OP_SOP, OP_SMASK, OP_CULL, OP_FRONT,
    OP_SHADE, OP_PMODE, OP_POFFSET, OP_LWIDTH, OP_PSIZE, OP_MATMODE, OP_IDENT, OP_LOADM, OP_MULTM, OP_PUSHM, OP_POPM, OP_ROT, OP_TRANS,
    OP_SCALE, OP_LIGHT, OP_LMODEL, OP_MATERIAL, OP_CMATERIAL, OP_FOG, OP_BEGIN, OP_END, OP_VERTEX, OP_COLOR, OP_TEXC, OP_NORMAL,
    OP_BIND, OP_TEXPAR, OP_TEXENV, OP_TEXGEN, OP_CALL
};
typedef union { float f; int32_t i; uint32_t u; } word_t;
static int record(C *c, int op, int n, const word_t *w)        /* 1: only written down, do not do it */
{
    dlist_t *l = c->rec;
    if (l->n + (uint32_t)n + 1 > l->cap) {
        uint32_t cap = l->cap ? l->cap * 2 : 256;
        uint32_t *p = (uint32_t *)get(c, cap * 4);
        if (!p) return !c->recrun;
        if (l->n) memcpy(p, l->w, l->n * 4);
        put(l->w); l->w = p; l->cap = cap;
    }
    l->w[l->n++] = (uint32_t)op | (uint32_t)n << 16;
    for (int i = 0; i < n; i++) l->w[l->n++] = w[i].u;
    return !c->recrun;
}
#define F(x) { .f = (float)(x) }
#define I(x) { .i = (int32_t)(x) }
#define REC(op, ...) if (__builtin_expect(c->rec != 0, 0)) { const word_t w_[] = { __VA_ARGS__ }; if (record(c, op, (int)(sizeof w_ / 4), w_)) return; }
#define REC0(op) if (__builtin_expect(c->rec != 0, 0)) { if (record(c, op, 0, 0)) return; }
#define NOTIN if (c->in) { err(c, GL_INVALID_OPERATION); return; }

/* ── matrices ──────────────────────────────────────────────────────── */

static void mul(float *o, const float *a, const float *b)      /* o = a * b, columns first; o may be a or b */
{
    float t[16];
    for (int j = 0; j < 4; j++)
        for (int i = 0; i < 4; i++)
            t[4 * j + i] = a[i] * b[4 * j] + a[4 + i] * b[4 * j + 1] + a[8 + i] * b[4 * j + 2] + a[12 + i] * b[4 * j + 3];
    memcpy(o, t, sizeof t);
}
static void identity(float *m) { memset(m, 0, 64); m[0] = m[5] = m[10] = m[15] = 1; }
static float *top(C *c)
{
    if (c->s.matmode == GL_PROJECTION) return c->proj[c->nproj];
    if (c->s.matmode == GL_TEXTURE) return c->texm[c->ntexm];
    return c->mv[c->nmv];
}
static void matrices(C *c)                                     /* what follows from the tops */
{
    const float *m = c->mv[c->nmv], *t = c->texm[c->ntexm];
    float *n = c->nm;
    mul(c->mvp, c->proj[c->nproj], m);
    /* normals go by the inverse, turned over */
    n[0] = m[5] * m[10] - m[9] * m[6]; n[1] = m[8] * m[6] - m[4] * m[10]; n[2] = m[4] * m[9] - m[8] * m[5];
    n[3] = m[9] * m[2] - m[1] * m[10]; n[4] = m[0] * m[10] - m[8] * m[2]; n[5] = m[8] * m[1] - m[0] * m[9];
    n[6] = m[1] * m[6] - m[5] * m[2]; n[7] = m[4] * m[2] - m[0] * m[6]; n[8] = m[0] * m[5] - m[4] * m[1];
    float d = m[0] * n[0] + m[4] * n[3] + m[8] * n[6];
    d = d != 0 ? 1 / d : 0;
    for (int i = 0; i < 9; i++) n[i] *= d;
    c->texid = 1;
    for (int i = 0; i < 16; i++) if (t[i] != (i % 5 ? 0.0f : 1.0f)) c->texid = 0;
    c->mdirty = 0;
}
static void g_MatrixMode(C *c, GLenum m)
{
    NOTIN REC(OP_MATMODE, I(m))
    if (m != GL_MODELVIEW && m != GL_PROJECTION && m != GL_TEXTURE) { err(c, GL_INVALID_ENUM); return; }
    c->s.matmode = (int)m;
}
static void g_LoadIdentity(C *c) { NOTIN REC0(OP_IDENT) identity(top(c)); c->mdirty = 1; }
static int recm(C *c, int op, const float *m) { word_t w[16]; memcpy(w, m, 64); return record(c, op, 16, w); }
static void g_LoadMatrixf(C *c, const GLfloat *m) { NOTIN if (c->rec && recm(c, OP_LOADM, m)) return; memcpy(top(c), m, 64); c->mdirty = 1; }
static void g_MultMatrixf(C *c, const GLfloat *m) { NOTIN if (c->rec && recm(c, OP_MULTM, m)) return; float *t = top(c); mul(t, t, m); c->mdirty = 1; }
static void g_PushMatrix(C *c)
{
    NOTIN REC0(OP_PUSHM)
    int pr = c->s.matmode == GL_PROJECTION, tx = c->s.matmode == GL_TEXTURE;
    int *n = pr ? &c->nproj : tx ? &c->ntexm : &c->nmv;
    if (*n + 1 >= (pr ? NPROJ : tx ? NTEXM : NMV)) { err(c, GL_STACK_OVERFLOW); return; }
    float *t = top(c);
    memcpy(t + 16, t, 64);
    ++*n;
}
static void g_PopMatrix(C *c)
{
    NOTIN REC0(OP_POPM)
    int *n = c->s.matmode == GL_PROJECTION ? &c->nproj : c->s.matmode == GL_TEXTURE ? &c->ntexm : &c->nmv;
    if (!*n) { err(c, GL_STACK_UNDERFLOW); return; }
    --*n; c->mdirty = 1;
}
static void g_Rotatef(C *c, GLfloat a, GLfloat x, GLfloat y, GLfloat z)
{
    NOTIN REC(OP_ROT, F(a), F(x), F(y), F(z))
    float l = sqrtf_(x * x + y * y + z * z), s, k, *t = top(c);
    if (l == 0) return;
    x /= l; y /= l; z /= l;
    sincos_(a, &s, &k);
    float o = 1 - k;
    float m[16] = { x * x * o + k, y * x * o + z * s, x * z * o - y * s, 0,  x * y * o - z * s, y * y * o + k, y * z * o + x * s, 0,
                    x * z * o + y * s, y * z * o - x * s, z * z * o + k, 0,  0, 0, 0, 1 };
    mul(t, t, m); c->mdirty = 1;
}
static void g_Translatef(C *c, GLfloat x, GLfloat y, GLfloat z)
{
    NOTIN REC(OP_TRANS, F(x), F(y), F(z))
    float *t = top(c);
    for (int i = 0; i < 4; i++) t[12 + i] += t[i] * x + t[4 + i] * y + t[8 + i] * z;
    c->mdirty = 1;
}
static void g_Scalef(C *c, GLfloat x, GLfloat y, GLfloat z)
{
    NOTIN REC(OP_SCALE, F(x), F(y), F(z))
    float *t = top(c);
    for (int i = 0; i < 4; i++) { t[i] *= x; t[4 + i] *= y; t[8 + i] *= z; }
    c->mdirty = 1;
}

/* ── light ─────────────────────────────────────────────────────────── */

static float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void norm3(float *v) { float l = dot3(v, v); if (l > 0) { l = 1 / sqrtf_(l); v[0] *= l; v[1] *= l; v[2] *= l; } }

static void light(C *c, const float *eye, const float *n, int side, float *out)        /* out: b g r a, 0..255 */
{
    const state_t *s = &c->s;
    const mat_t *m = &s->mat[side];
    float rgb[3];
    for (int k = 0; k < 3; k++) rgb[k] = m->emi[k] + m->amb[k] * s->lmamb[k];
    for (int i = 0; i < NLIGHT; i++) {
        if (!(s->on & (ON_L0 << i))) continue;
        const light_t *l = &s->light[i];
        float L[3], at = 1;
        if (l->pos[3] == 0) { L[0] = l->pos[0]; L[1] = l->pos[1]; L[2] = l->pos[2]; norm3(L); }
        else {
            float iw = 1 / l->pos[3];
            for (int k = 0; k < 3; k++) L[k] = l->pos[k] * iw - eye[k];
            float d2 = dot3(L, L), d = sqrtf_(d2);
            if (d > 0) { L[0] /= d; L[1] /= d; L[2] /= d; }
            at = l->att[0] + l->att[1] * d + l->att[2] * d2;
            at = at > 0 ? 1 / at : 1;
            if (l->cutdeg != 180) {
                float sd[3] = { l->dir[0], l->dir[1], l->dir[2] };
                norm3(sd);
                float k = -dot3(L, sd);
                if (k < l->cut) continue;
                if (l->sexp != 0) at *= powf_(k, l->sexp);
            }
        }
        float nl = dot3(n, L), sp = 0;
        if (nl > 0) {
            float H[3] = { L[0], L[1], L[2] };
            if (s->localv) { float e[3] = { -eye[0], -eye[1], -eye[2] }; norm3(e); H[0] += e[0]; H[1] += e[1]; H[2] += e[2]; }
            else H[2] += 1;
            if (m->spec[0] + m->spec[1] + m->spec[2] > 0) { norm3(H); sp = powf_(dot3(n, H), m->shin); if (m->shin == 0) sp = 1; }
        } else nl = 0;
        for (int k = 0; k < 3; k++) rgb[k] += at * (m->amb[k] * l->amb[k] + nl * m->dif[k] * l->dif[k] + sp * m->spec[k] * l->spec[k]);
    }
    for (int k = 0; k < 3; k++) out[2 - k] = clampf(rgb[k], 0, 1) * 255;
    out[3] = clampf(m->dif[3], 0, 1) * 255;
}
static void color_material(C *c)
{
    state_t *s = &c->s;
    for (int i = 0; i < 2; i++) {
        if (s->cmface == (i ? GL_FRONT : GL_BACK)) continue;
        mat_t *m = &s->mat[i];
        if (s->cmmode == GL_AMBIENT || s->cmmode == GL_AMBIENT_AND_DIFFUSE) memcpy(m->amb, s->color, 16);
        if (s->cmmode == GL_DIFFUSE || s->cmmode == GL_AMBIENT_AND_DIFFUSE) memcpy(m->dif, s->color, 16);
        if (s->cmmode == GL_SPECULAR) memcpy(m->spec, s->color, 16);
        if (s->cmmode == GL_EMISSION) memcpy(m->emi, s->color, 16);
    }
}

/* ── corners ───────────────────────────────────────────────────────── */

static void vertex(C *c, vtx_t *v, float x, float y, float z, float w)
{
    const state_t *s = &c->s;
    const float *m = c->mvp, *e = c->mv[c->nmv];
    for (int i = 0; i < 4; i++) v->c[i] = m[i] * x + m[4 + i] * y + m[8 + i] * z + m[12 + i] * w;
    float eye[4] = { 0, 0, 0, 1 }, n[3] = { 0, 0, 1 };
    int gen = (s->on & ON_TEX) ? (int)(s->on & (ON_GENS | ON_GENT)) : 0, lit = (s->on & ON_LIGHT) != 0;
    if (lit || gen) for (int i = 0; i < 4; i++) eye[i] = e[i] * x + e[4 + i] * y + e[8 + i] * z + e[12 + i] * w;
    else if (s->on & ON_FOG) eye[2] = e[2] * x + e[6] * y + e[10] * z + e[14] * w;
    v->a[A_FOG] = eye[2];
    if (lit || gen) {
        const float *q = s->normal, *N = c->nm;
        n[0] = N[0] * q[0] + N[3] * q[1] + N[6] * q[2];
        n[1] = N[1] * q[0] + N[4] * q[1] + N[7] * q[2];
        n[2] = N[2] * q[0] + N[5] * q[1] + N[8] * q[2];
        if (s->on & ON_NORMAL) norm3(n);
    }
    if (lit) {
        light(c, eye, n, 0, &v->a[A_B]);
        if (s->twoside) { float b[3] = { -n[0], -n[1], -n[2] }; light(c, eye, b, 1, v->back); }
    } else {
        v->a[A_B] = clampf(s->color[2], 0, 1) * 255; v->a[A_G] = clampf(s->color[1], 0, 1) * 255;
        v->a[A_R] = clampf(s->color[0], 0, 1) * 255; v->a[A_A] = clampf(s->color[3], 0, 1) * 255;
    }
    if (!(s->on & ON_TEX)) { v->a[A_S] = v->a[A_T] = 0; return; }
    float tc[2] = { s->tc[0], s->tc[1] };
    if (gen) {
        float sph[2] = { 0, 0 };
        if (s->genmode[0] == GL_SPHERE_MAP || s->genmode[1] == GL_SPHERE_MAP) {
            float u[3] = { eye[0], eye[1], eye[2] };
            norm3(u);
            float k = 2 * dot3(n, u), r0 = u[0] - n[0] * k, r1 = u[1] - n[1] * k, r2 = u[2] - n[2] * k + 1;
            float q = 2 * sqrtf_(r0 * r0 + r1 * r1 + r2 * r2);
            if (q > 0) { sph[0] = r0 / q + 0.5f; sph[1] = r1 / q + 0.5f; }
        }
        const float o[4] = { x, y, z, w };
        for (int k = 0; k < 2; k++) {
            if (!(gen & (int)(ON_GENS << k))) continue;
            const float *p = s->genmode[k] == GL_OBJECT_LINEAR ? s->gobj[k] : s->geye[k], *q = s->genmode[k] == GL_OBJECT_LINEAR ? o : eye;
            tc[k] = s->genmode[k] == GL_SPHERE_MAP ? sph[k] : p[0] * q[0] + p[1] * q[1] + p[2] * q[2] + p[3] * q[3];
        }
    }
    if (!c->texid) {
        const float *t = c->texm[c->ntexm];
        float a = t[0] * tc[0] + t[4] * tc[1] + t[12], b = t[1] * tc[0] + t[5] * tc[1] + t[13], q = t[3] * tc[0] + t[7] * tc[1] + t[15];
        if (q != 0 && q != 1) { a /= q; b /= q; }
        tc[0] = a; tc[1] = b;
    }
    v->a[A_S] = tc[0]; v->a[A_T] = tc[1];
}

/* ── how things are drawn, once the settings are known ─────────────── */

static tex_t *tex_find(C *c, GLuint id) { for (tex_t *t = c->texs; t; t = t->next) if (t->id == id) return t; return 0; }

static void prepare(C *c)
{
    state_t *s = &c->s;
    rs_t *r = &c->r;
    if (c->mdirty) matrices(c);
    r->cb = c->px; r->cs = c->stride; r->zs = c->bw;
    int x0 = s->vx, y0 = c->h - s->vy - s->vh, x1 = s->vx + s->vw, y1 = c->h - s->vy;
    if (s->on & ON_SCISSOR) {
        int a = c->h - s->scy - s->sch, b = c->h - s->scy;
        if (s->scx > x0) x0 = s->scx;
        if (s->scx + s->scw < x1) x1 = s->scx + s->scw;
        if (a > y0) y0 = a;
        if (b < y1) y1 = b;
    }
    r->s.on = s->on; r->s.aref = s->aref; r->s.cmask = s->cmask; r->s.smask = s->smask; r->s.swmask = s->swmask; r->s.envrgba = s->envrgba;
    r->s.zfunc = s->zfunc; r->s.afunc = s->afunc; r->s.bsrc = s->bsrc; r->s.bdst = s->bdst; r->s.sfunc = s->sfunc; r->s.sref = s->sref;
    r->s.sfail = s->sfail; r->s.szfail = s->szfail; r->s.spass = s->spass; r->s.envmode = s->envmode;
    r->x0 = x0 < 0 ? 0 : x0; r->y0 = y0 < 0 ? 0 : y0;
    r->x1 = x1 > c->w ? c->w : x1; r->y1 = y1 > c->h ? c->h : y1;
    int any = 0;
    r->zt = (s->on & ON_DEPTH) != 0;
    r->zw = r->zt && s->zmask;
    r->zk = s->zfunc == GL_LEQUAL;
    if (r->zt && s->zfunc != GL_LESS && s->zfunc != GL_LEQUAL) { if (s->zfunc == GL_ALWAYS) r->zk = 0x80000000u; else any = 1; }
    r->tex = 0;
    if ((s->on & ON_TEX) && c->tex->px[0]) {
        const tex_t *t = r->tex = c->tex;
        r->maglin = t->mag != GL_NEAREST;
        r->minlin = t->min == GL_LINEAR || t->min == GL_LINEAR_MIPMAP_NEAREST || t->min == GL_LINEAR_MIPMAP_LINEAR;
        r->mips = t->min != GL_LINEAR && t->min != GL_NEAREST && t->top > 0;
        r->sametex = !r->mips && r->minlin == r->maglin;
        c->span_tex = (r->minlin | r->maglin) ? T_LIN : T_NEAR;
        if ((t->ws != GL_REPEAT && t->w > 1) || (t->wt != GL_REPEAT && t->h > 1) || (t->w & (t->w - 1)) || (t->h & (t->h - 1))) { c->span_tex = T_ANY; any = 1; }
        if (s->envmode != GL_MODULATE) any = 1;
    } else c->span_tex = T_NONE;
    r->amin = 0;
    if (s->on & ON_ALPHA) {
        if (s->afunc == GL_GREATER && s->aref < 255) r->amin = s->aref + 1;
        else if (s->afunc == GL_GEQUAL) r->amin = s->aref;
        else if (s->afunc == GL_NOTEQUAL && s->aref == 0) r->amin = 1;
        else if (s->afunc != GL_ALWAYS) any = 1;
    }
    int blend = (s->on & ON_BLEND) && !(s->bsrc == GL_ONE && s->bdst == GL_ZERO);
    if (blend && (s->bsrc != GL_SRC_ALPHA || s->bdst != GL_ONE_MINUS_SRC_ALPHA)) any = 1;
    if (s->cmask != 0xFFFFFFu) any = 1;
    if ((s->on & ON_STENCIL) && r->sb) any = 1;
    c->span_mode = any ? M_ANY : blend ? M_BLEND : r->amin ? M_ALPHA : M_OPAQUE;
    if (any && c->span_tex != T_NONE) c->span_tex = T_ANY;
    r->fog = (s->on & ON_FOG) ? s->fmode : 0;
    if (r->fog) {
        r->fogc = (uint32_t)f2i(s->fcol[0] * 255) << 16 | (uint32_t)f2i(s->fcol[1] * 255) << 8 | (uint32_t)f2i(s->fcol[2] * 255);
        r->fb = s->fend;
        r->fa = r->fog == GL_LINEAR ? (s->fend != s->fstart ? 1 / (s->fend - s->fstart) : 1e6f) : s->fdens;
    }
    c->rdirty = 0;
    c->rnew = 1;
    if (!c->q && !c->noq && smp_cores() > 1 && !(c->q = (queue_t *)get(c, sizeof *c->q))) c->noq = 1;
}

/* ── corners to the screen ─────────────────────────────────────────── */

static void project(C *c, const vtx_t *v, const float *col, sv_t *o)
{
    const state_t *s = &c->s;
    float iw = 1 / v->c[3];
    /* the guard band keeps these small; the limits are for a corner at infinity */
    o->x = ifloor(clampf(((float)s->vx + (v->c[0] * iw + 1) * 0.5f * (float)s->vw) * 256 + 0.5f, -8e6f, 8e6f));
    o->y = ifloor(clampf(((float)(c->h - s->vy) - (v->c[1] * iw + 1) * 0.5f * (float)s->vh) * 256 + 0.5f, -8e6f, 8e6f));
    double z = s->dn + ((double)v->c[2] * iw + 1) * 0.5 * (s->df - s->dn);
    o->z = ZBASE + (z < 0 ? 0 : z > 1 ? 1 : z) * ZMAX;
    o->iw = iw;
    o->a[A_S] = v->a[A_S] * iw; o->a[A_T] = v->a[A_T] * iw;
    for (int k = 0; k < 4; k++) o->a[A_B + k] = col[k] * iw;
    o->a[A_FOG] = v->a[A_FOG] * iw;
}
static void flat(C *c, const float *k) { for (int i = 0; i < 4; i++) c->flat[i] = f2i(k[i] * 65536); }

/* a line on the screen: a band as wide as the line, cut upright or level.
   One pixel wide it has exactly one pixel for every step along it. */
static void screen_line(C *c, const sv_t *a, const sv_t *b, float width, double units, double factor)
{
    int dx = b->x - a->x, dy = b->y - a->y, w = f2i((width < 1 ? 1 : width) * 128);
    if (!dx && !dy) return;
    sv_t p[4] = { *a, *a, *b, *b };
    if ((dx < 0 ? -dx : dx) >= (dy < 0 ? -dy : dy)) { p[0].y -= w; p[1].y += w; p[2].y += w; p[3].y -= w; }
    else { p[0].x -= w; p[1].x += w; p[2].x += w; p[3].x -= w; }
    raster(c, &p[0], &p[1], &p[2], units, factor);
    raster(c, &p[0], &p[2], &p[3], units, factor);
}
static void screen_point(C *c, const sv_t *a, float size, double units, double factor)
{
    int w = f2i((size < 1 ? 1 : size) * 128);
    sv_t p[4] = { *a, *a, *a, *a };
    p[0].x -= w; p[0].y -= w; p[1].x += w; p[1].y -= w; p[2].x += w; p[2].y += w; p[3].x -= w; p[3].y += w;
    raster(c, &p[0], &p[1], &p[2], units, factor);
    raster(c, &p[0], &p[2], &p[3], units, factor);
}

#define GUARD 4.0f                                             /* pictures wide: past it a corner is cut off */
static int outcode(const vtx_t *v)                             /* low bits: outside the picture; high: must be cut */
{
    float x = v->c[0], y = v->c[1], z = v->c[2], w = v->c[3], g = GUARD * w;
    int o = 0;
    if (x < -w) o |= 1;
    if (x > w) o |= 2;
    if (y < -w) o |= 4;
    if (y > w) o |= 8;
    if (z < -w) o |= 16 | 256;
    if (z > w) o |= 32 | 512;
    if (x < -g || x > g || y < -g || y > g) o |= 1024;
    if (w < 1e-6f) o |= 256;
    return o;
}
static float dist(const vtx_t *v, int plane)
{
    const float *c = v->c;
    switch (plane) {
    case 0: return c[2] + c[3];
    case 1: return c[3] - c[2];
    case 2: return c[0] + GUARD * c[3];
    case 3: return GUARD * c[3] - c[0];
    case 4: return c[1] + GUARD * c[3];
    case 5: return GUARD * c[3] - c[1];
    }
    return c[3] - 1e-6f;
}
static void between(vtx_t *o, const vtx_t *a, const vtx_t *b, float t)
{
    for (int i = 0; i < 4; i++) o->c[i] = a->c[i] + (b->c[i] - a->c[i]) * t;
    for (int i = 0; i < A_N; i++) o->a[i] = a->a[i] + (b->a[i] - a->a[i]) * t;
    for (int i = 0; i < 4; i++) o->back[i] = a->back[i] + (b->back[i] - a->back[i]) * t;
}

static void draw_line(C *c, const vtx_t *a, const vtx_t *b, const float *ca, const float *cb)
{
    int oa = outcode(a), ob = outcode(b);
    vtx_t p, q;
    sv_t s, t;
    if (oa & ob & 63) return;
    if ((oa | ob) & ~63) {
        /* cut between two t's, so both ends come from the whole line */
        float lo = 0, hi = 1;
        for (int k = 0; k < 7; k++) {
            float d0 = dist(a, k), d1 = dist(b, k);
            if (d0 < 0 && d1 < 0) return;
            if (d0 < 0) { float m = d0 / (d0 - d1); if (m > lo) lo = m; }
            else if (d1 < 0) { float m = d0 / (d0 - d1); if (m < hi) hi = m; }
        }
        if (lo >= hi) return;
        between(&p, a, b, lo); between(&q, a, b, hi);
        float k0[4], k1[4];
        for (int i = 0; i < 4; i++) { k0[i] = ca[i] + (cb[i] - ca[i]) * lo; k1[i] = ca[i] + (cb[i] - ca[i]) * hi; }
        if (p.c[3] < 1e-6f || q.c[3] < 1e-6f) return;
        project(c, &p, k0, &s); project(c, &q, k1, &t);
    } else { project(c, a, ca, &s); project(c, b, cb, &t); }
    c->span_col = memcmp(ca, cb, 16) != 0;
    if (!c->span_col) flat(c, ca);
    screen_line(c, &s, &t, c->s.lwidth, 0, 0);
}
static void prim_line(C *c, const vtx_t *a, const vtx_t *b)    /* b gives the colour when flat */
{
    draw_line(c, a, b, c->s.shade == GL_FLAT ? &b->a[A_B] : &a->a[A_B], &b->a[A_B]);
}
static void prim_point(C *c, const vtx_t *a, const float *col)
{
    sv_t s;
    if (outcode(a)) return;
    project(c, a, col, &s);
    c->span_col = 0;
    flat(c, col);
    screen_point(c, &s, c->s.psize, 0, 0);
}

/* A triangle. pv gives the colour when flat; edges: which sides are the
   shape's own (1: ab, 2: bc, 4: ca), for glPolygonMode's lines. */
static void prim_tri(C *c, const vtx_t *a, const vtx_t *b, const vtx_t *d, const vtx_t *pv, int edges)
{
    const state_t *s = &c->s;
    int oa = outcode(a), ob = outcode(b), od = outcode(d);
    if (oa & ob & od & 63) return;
    /* which side is it seen from: the sign of this is the winding on the
       screen, also when a corner is behind the eye */
    const float *p = a->c, *q = b->c, *r = d->c;
    double det = p[0] * ((double)q[1] * r[3] - (double)r[1] * q[3]) - p[1] * ((double)q[0] * r[3] - (double)r[0] * q[3])
               + p[3] * ((double)q[0] * r[1] - (double)r[0] * q[1]);
    int back = s->front == GL_CCW ? det < 0 : det > 0;
    if ((s->on & ON_CULL) && (s->cull == GL_FRONT_AND_BACK || (s->cull == GL_BACK) == back)) return;
    int mode = s->pmode[back];
    int two = s->twoside && (s->on & ON_LIGHT) && back;
#define COL(v) (two ? (v)->back : &(v)->a[A_B])
    const float *ka = COL(a), *kb = COL(b), *kd = COL(d);
    if (s->shade == GL_FLAT) ka = kb = kd = COL(pv);
    if (mode == GL_LINE) {
        if (edges & 1) draw_line(c, a, b, ka, kb);
        if (edges & 2) draw_line(c, b, d, kb, kd);
        if (edges & 4) draw_line(c, d, a, kd, ka);
        return;
    }
    if (mode == GL_POINT) { prim_point(c, a, ka); if (edges & 1) prim_point(c, b, kb); if (edges & 2) prim_point(c, d, kd); return; }
    c->span_col = (ka != kb) && (memcmp(ka, kb, 16) || memcmp(ka, kd, 16));
    if (!c->span_col) flat(c, ka);
    double un = 0, fa = 0;
    if (s->on & ON_OFILL) { un = s->ounits; fa = s->ofac; }
    if (!((oa | ob | od) & ~63)) {
        sv_t x, y, z;
        project(c, a, ka, &x); project(c, b, kb, &y); project(c, d, kd, &z);
        raster(c, &x, &y, &z, un, fa);
        return;
    }
    /* cut: at most one more corner for each plane */
    vtx_t buf[2][12];
    int n = 3, at = 0, which = oa | ob | od;
    buf[0][0] = *a; buf[0][1] = *b; buf[0][2] = *d;
    memcpy(&buf[0][0].a[A_B], ka, 16); memcpy(&buf[0][1].a[A_B], kb, 16); memcpy(&buf[0][2].a[A_B], kd, 16);
    for (int k = 0; k < 7 && n >= 3; k++) {
        if (k == 0 && !(which & 256)) continue;
        if (k == 1 && !(which & 512)) continue;
        if (k >= 2 && k < 6 && !(which & (1024 | 256))) continue;          /* after a cut at the eye, corners can be far out */
        vtx_t *in = buf[at], *out = buf[at ^= 1];
        int m = 0;
        for (int i = 0; i < n; i++) {
            const vtx_t *u = &in[i], *v = &in[(i + 1) % n];
            float du = dist(u, k), dv = dist(v, k);
            if (du >= 0) out[m++] = *u;
            if ((du >= 0) != (dv >= 0)) {
                /* always from the inside corner: the neighbour gets the same point */
                if (du >= 0) between(&out[m++], u, v, du / (du - dv));
                else between(&out[m++], v, u, dv / (dv - du));
            }
        }
        n = m;
    }
    if (n < 3) return;
    sv_t sv[12];
    vtx_t *f = buf[at];
    for (int i = 0; i < n; i++) { if (f[i].c[3] < 1e-7f) return; project(c, &f[i], &f[i].a[A_B], &sv[i]); }
    for (int i = 1; i + 1 < n; i++) raster(c, &sv[0], &sv[i], &sv[i + 1], un, fa);
}

/* the next corner of a shape that was begun */
static void prim(C *c, const vtx_t *v)
{
    vtx_t *q = c->v;
    int n = c->n;
    if (n < 0x7FFFFFF0) c->n++;
    switch (c->mode) {
    case GL_POINTS: prim_point(c, v, &v->a[A_B]); return;
    case GL_LINES: if (n & 1) prim_line(c, &q[0], v); else q[0] = *v; return;
    case GL_LINE_LOOP: if (!n) q[1] = *v; /* fall through */
    case GL_LINE_STRIP: if (n) prim_line(c, &q[0], v); q[0] = *v; return;
    case GL_TRIANGLES: if (n % 3 < 2) { q[n % 3] = *v; return; } prim_tri(c, &q[0], &q[1], v, v, 7); return;
    case GL_TRIANGLE_STRIP:
        if (n < 2) { q[n] = *v; return; }
        if (n & 1) prim_tri(c, &q[1], &q[0], v, v, 7); else prim_tri(c, &q[0], &q[1], v, v, 7);
        q[0] = q[1]; q[1] = *v; return;
    case GL_TRIANGLE_FAN: if (n < 2) { q[n] = *v; return; } prim_tri(c, &q[0], &q[1], v, v, 7); q[1] = *v; return;
    case GL_POLYGON:
        /* the last side is only known at glEnd: it is drawn there */
        if (n < 2) { q[n] = *v; return; }
        prim_tri(c, &q[0], &q[1], v, &q[0], n == 2 ? 3 : 2); q[1] = *v; return;
    case GL_QUADS:
        if ((n & 3) < 3) { q[n & 3] = *v; return; }
        prim_tri(c, &q[0], &q[1], &q[2], v, 3); prim_tri(c, &q[0], &q[2], v, v, 6); return;
    case GL_QUAD_STRIP:
        if (n < 2) { q[n] = *v; return; }
        if (!(n & 1)) { q[2] = *v; return; }
        /* corners 0 1 3 2 around */
        prim_tri(c, &q[0], &q[1], v, v, 3); prim_tri(c, &q[0], v, &q[2], v, 6);
        q[0] = q[2]; q[1] = *v; return;
    }
}

static int begin(C *c, GLenum mode)
{
    if (c->in) { err(c, GL_INVALID_OPERATION); return 0; }
    if (mode > GL_POLYGON) { err(c, GL_INVALID_ENUM); return 0; }
    c->mode = (int)mode; c->n = 0;
    prepare(c);
    return 1;
}
static void finish(C *c)
{
    if (c->mode == GL_LINE_LOOP && c->n > 1) prim_line(c, &c->v[0], &c->v[1]);
    if (c->mode == GL_POLYGON && c->n > 2 && (c->s.pmode[0] == GL_LINE || c->s.pmode[1] == GL_LINE)) {
        vtx_t z = c->v[1];                                     /* the closing side, as a triangle with no other */
        prim_tri(c, &c->v[0], &z, &z, &c->v[0], 0);
        draw_line(c, &z, &c->v[0], &z.a[A_B], &c->v[0].a[A_B]);
    }
}
static int ready(const C *c) { return c->px && c->r.zb && c->r.x0 < c->r.x1 && c->r.y0 < c->r.y1; }

static void g_Begin(C *c, GLenum mode) { REC(OP_BEGIN, I(mode)) if (begin(c, mode)) c->in = 1; }
static void g_End(C *c)
{
    REC0(OP_END)
    if (!c->in) { err(c, GL_INVALID_OPERATION); return; }
    if (ready(c)) finish(c);
    c->in = 0;
    if (!c->late) flush(c);
}
static void g_Vertex4f(C *c, GLfloat x, GLfloat y, GLfloat z, GLfloat w)
{
    REC(OP_VERTEX, F(x), F(y), F(z), F(w))
    vtx_t v;
    if (!c->in || !ready(c)) return;
    vertex(c, &v, x, y, z, w);
    prim(c, &v);
}
static void g_Color4f(C *c, GLfloat r, GLfloat g, GLfloat b, GLfloat a)
{
    REC(OP_COLOR, F(r), F(g), F(b), F(a))
    float *k = c->s.color;
    k[0] = r; k[1] = g; k[2] = b; k[3] = a;
    if (c->s.on & ON_CMAT) color_material(c);
}
static void g_TexCoord2f(C *c, GLfloat s, GLfloat t) { REC(OP_TEXC, F(s), F(t)) c->s.tc[0] = s; c->s.tc[1] = t; }
static void g_Normal3f(C *c, GLfloat x, GLfloat y, GLfloat z) { REC(OP_NORMAL, F(x), F(y), F(z)) c->s.normal[0] = x; c->s.normal[1] = y; c->s.normal[2] = z; }

/* ── arrays and buffers ────────────────────────────────────────────── */

static int type_size(GLenum t)
{
    switch (t) {
    case GL_BYTE: case GL_UNSIGNED_BYTE: return 1;
    case GL_SHORT: case GL_UNSIGNED_SHORT: return 2;
    case GL_INT: case GL_UNSIGNED_INT: case GL_FLOAT: return 4;
    case GL_DOUBLE: return 8;
    }
    return 0;
}
static arr_t *array(C *c, GLenum a)
{
    switch (a) {
    case GL_VERTEX_ARRAY: return &c->arr[AR_V];
    case GL_NORMAL_ARRAY: return &c->arr[AR_N];
    case GL_COLOR_ARRAY: return &c->arr[AR_C];
    case GL_TEXTURE_COORD_ARRAY: return &c->arr[AR_T];
    }
    err(c, GL_INVALID_ENUM);
    return 0;
}
static void g_ArrayPointer(C *c, GLenum which, GLint size, GLenum type, GLsizei stride, const GLvoid *p)
{
    arr_t *a = array(c, which);
    if (!a) return;
    if (size < 1 || size > 4 || stride < 0) { err(c, GL_INVALID_VALUE); return; }
    if (!type_size(type)) { err(c, GL_INVALID_ENUM); return; }
    a->size = size; a->type = type; a->stride = stride ? stride : size * type_size(type);
    a->p = (const uint8_t *)p; a->buf = c->bind;
}
static void g_EnableClientState(C *c, GLenum a) { arr_t *r = array(c, a); if (r) r->on = 1; }
static void g_DisableClientState(C *c, GLenum a) { arr_t *r = array(c, a); if (r) r->on = 0; }

/* the i-th entry, as floats; norm: whole numbers mean 0..1 */
static int fetch(const arr_t *a, int i, float *o, int norm)
{
    const uint8_t *p;
    if (a->buf) {
        size_t at = (size_t)(uintptr_t)a->p + (size_t)i * (size_t)a->stride, n = (size_t)(a->size * type_size(a->type));
        if (i < 0 || !a->buf->p || at > a->buf->n || n > a->buf->n - at) return 0;         /* past the end of its buffer */
        p = a->buf->p + at;
    } else {
        if (!a->p) return 0;
        p = a->p + (intptr_t)i * a->stride;
    }
    if (a->type == GL_FLOAT) { const float *f = (const float *)p; for (int k = 0; k < a->size; k++) o[k] = f[k]; return 1; }
    for (int k = 0; k < a->size; k++)
        switch (a->type) {
        case GL_UNSIGNED_BYTE:  o[k] = norm ? (float)p[k] * (1.0f / 255) : (float)p[k]; break;
        case GL_BYTE:           o[k] = norm ? (float)(int8_t)p[k] * (1.0f / 127) : (float)(int8_t)p[k]; break;
        case GL_SHORT:          o[k] = norm ? (float)((const int16_t *)p)[k] * (1.0f / 32767) : (float)((const int16_t *)p)[k]; break;
        case GL_UNSIGNED_SHORT: o[k] = norm ? (float)((const uint16_t *)p)[k] * (1.0f / 65535) : (float)((const uint16_t *)p)[k]; break;
        case GL_INT:            o[k] = norm ? (float)((const int32_t *)p)[k] * (1.0f / 2147483647.0f) : (float)((const int32_t *)p)[k]; break;
        case GL_UNSIGNED_INT:   o[k] = norm ? (float)((const uint32_t *)p)[k] * (1.0f / 4294967295.0f) : (float)((const uint32_t *)p)[k]; break;
        case GL_DOUBLE:         o[k] = (float)((const double *)p)[k]; break;
        }
    return 1;
}
static void element(C *c, int i, float *pos)                   /* current colour and the rest from the arrays */
{
    state_t *s = &c->s;
    float f[4];
    if (c->arr[AR_C].on) {
        f[3] = 1;
        if (fetch(&c->arr[AR_C], i, f, 1)) { memcpy(s->color, f, 16); if (s->on & ON_CMAT) color_material(c); }
    }
    if (c->arr[AR_N].on && fetch(&c->arr[AR_N], i, f, 1)) memcpy(s->normal, f, 12);
    if (c->arr[AR_T].on) { f[1] = 0; if (fetch(&c->arr[AR_T], i, f, 0)) memcpy(s->tc, f, 8); }
    pos[0] = pos[1] = pos[2] = 0; pos[3] = 1;
    fetch(&c->arr[AR_V], i, pos, 0);
}
static void g_ArrayElement(C *c, GLint i)
{
    float p[4];
    if (c->rec) {                                              /* written down as what it is now */
        state_t keep = c->s;
        element(c, i, p);
        if (c->arr[AR_C].on) { float *k = c->s.color; g_Color4f(c, k[0], k[1], k[2], k[3]); }
        if (c->arr[AR_N].on) { float *k = c->s.normal; g_Normal3f(c, k[0], k[1], k[2]); }
        if (c->arr[AR_T].on) g_TexCoord2f(c, c->s.tc[0], c->s.tc[1]);
        if (c->arr[AR_V].on) g_Vertex4f(c, p[0], p[1], p[2], p[3]);
        if (!c->recrun) c->s = keep;
        return;
    }
    element(c, i, p);
    if (c->arr[AR_V].on) g_Vertex4f(c, p[0], p[1], p[2], p[3]);
}
/* Corners that were just worked out are kept: a shape's triangles share
   them, and light and matrices are most of the work of small triangles. */
#define NCACHE 32

/* v0.9.20.4: the short way for what games draw most, triangles and squares
   from arrays of floats without light (a world of blocks is 100 000 corners
   a picture). A corner gets its place first; its colour, texture and place
   on the screen only when a triangle that can be seen asks, and then once.
   What it draws is what the long way draws, to the pixel. */
typedef struct { vtx_t v; sv_t s; const float *p; int tag, oc, got; } corner_t;
typedef struct {
    const uint8_t *v, *c, *t; int sv, sc, st;                  /* 0: the current one for all */
    unsigned limit;                                            /* entries in the shortest buffer */
    float col[4], tc[2];
} quick_t;

/* where an array starts, and how many entries it surely has; 0: not this way */
static const uint8_t *quick_array(const arr_t *a, unsigned *limit)
{
    if (!a->buf) return a->p;
    size_t at = (size_t)(uintptr_t)a->p, one = (size_t)(a->size * type_size(a->type));
    if (!a->buf->p || at > a->buf->n || one > a->buf->n - at) return 0;
    size_t k = (a->buf->n - at - one) / (size_t)a->stride + 1;
    if (k < *limit) *limit = (unsigned)k;
    return a->buf->p + at;
}
static int quick_ready(const C *c, GLenum mode, quick_t *q)
{
    const state_t *s = &c->s;
    const arr_t *v = &c->arr[AR_V], *k = &c->arr[AR_C], *t = &c->arr[AR_T];
    if ((mode != GL_TRIANGLES && mode != GL_QUADS) || s->shade == GL_FLAT || s->pmode[0] != GL_FILL || s->pmode[1] != GL_FILL) return 0;
    if ((s->on & (ON_LIGHT | ON_CMAT)) || ((s->on & ON_TEX) && (s->on & (ON_GENS | ON_GENT)))) return 0;
    q->limit = 0x7FFFFFFF;
    if (v->type != GL_FLOAT || v->size != 3 || !(q->v = quick_array(v, &q->limit))) return 0;
    q->sv = v->stride; q->c = q->t = 0; q->sc = q->st = 0;
    if (k->on) { if (k->type != GL_UNSIGNED_BYTE || k->size != 4 || !(q->c = quick_array(k, &q->limit))) return 0; q->sc = k->stride; }
    if (t->on) { if (t->type != GL_FLOAT || t->size != 2 || !(q->t = quick_array(t, &q->limit))) return 0; q->st = t->stride; }
    q->col[0] = clampf(s->color[2], 0, 1) * 255; q->col[1] = clampf(s->color[1], 0, 1) * 255;
    q->col[2] = clampf(s->color[0], 0, 1) * 255; q->col[3] = clampf(s->color[3], 0, 1) * 255;
    q->tc[0] = s->tc[0]; q->tc[1] = s->tc[1];
    return 1;
}
static inline void quick_place(const C *c, const quick_t *q, corner_t *o, int k)
{
    const float *m = c->mvp, *p = (const float *)(q->v + (size_t)(unsigned)k * (size_t)q->sv);
    float x = p[0], y = p[1], z = p[2];
#ifdef __x86_64__
    typedef float f4 __attribute__((vector_size(16)));
    typedef float f4u __attribute__((vector_size(16), aligned(4)));
    const f4u *M = (const f4u *)m;
    f4 r = M[0] * x + M[1] * y + M[2] * z + M[3];
    *(f4u *)o->v.c = r;
#else
    for (int i = 0; i < 4; i++) o->v.c[i] = m[i] * x + m[4 + i] * y + m[8 + i] * z + m[12 + i];
#endif
    o->p = p; o->tag = k; o->got = 0; o->oc = outcode(&o->v);
}
static void quick_rest(const C *c, const quick_t *q, corner_t *o)
{
    const state_t *s = &c->s;
    const float *e = c->mv[c->nmv], *p = o->p;
    float *a = o->v.a;
    a[A_FOG] = (s->on & ON_FOG) ? e[2] * p[0] + e[6] * p[1] + e[10] * p[2] + e[14] : 0;
    if (q->sc) {
        const uint8_t *k = q->c + (size_t)(unsigned)o->tag * (size_t)q->sc;
#define LEVEL(v) ((float)(v) * (1.0f / 255) * 255)              /* rounds as fetch and vertex do */
        a[A_B] = LEVEL(k[2]); a[A_G] = LEVEL(k[1]); a[A_R] = LEVEL(k[0]); a[A_A] = LEVEL(k[3]);
#undef LEVEL
    } else memcpy(&a[A_B], q->col, 16);
    if (!(s->on & ON_TEX)) { a[A_S] = a[A_T] = 0; return; }
    const float *t = q->st ? (const float *)(q->t + (size_t)(unsigned)o->tag * (size_t)q->st) : q->tc;
    float u = t[0], v = t[1];
    if (!c->texid) {
        const float *x = c->texm[c->ntexm];
        float f = x[0] * u + x[4] * v + x[12], g = x[1] * u + x[5] * v + x[13], w = x[3] * u + x[7] * v + x[15];
        if (w != 0 && w != 1) { f /= w; g /= w; }
        u = f; v = g;
    }
    a[A_S] = u; a[A_T] = v;
}
static void quick_tri(C *c, const quick_t *q, corner_t *a, corner_t *b, corner_t *d)
{
    const state_t *s = &c->s;
    if (a->oc & b->oc & d->oc & 63) return;
    if (s->on & ON_CULL) {                                     /* as in prim_tri */
        const float *x = a->v.c, *y = b->v.c, *z = d->v.c;
        double det = x[0] * ((double)y[1] * z[3] - (double)z[1] * y[3]) - x[1] * ((double)y[0] * z[3] - (double)z[0] * y[3])
                   + x[3] * ((double)y[0] * z[1] - (double)z[0] * y[1]);
        int back = s->front == GL_CCW ? det < 0 : det > 0;
        if (s->cull == GL_FRONT_AND_BACK || (s->cull == GL_BACK) == back) return;
    }
    corner_t *k[3] = { a, b, d };
    int cut = (a->oc | b->oc | d->oc) & ~63;
    for (int i = 0; i < 3; i++) {
        if (!k[i]->got) { quick_rest(c, q, k[i]); k[i]->got = 1; }
        if (!cut && k[i]->got == 1) { project(c, &k[i]->v, &k[i]->v.a[A_B], &k[i]->s); k[i]->got = 2; }
    }
    if (cut) { prim_tri(c, &a->v, &b->v, &d->v, &d->v, 7); return; }
    const float *ka = &a->v.a[A_B];
    c->span_col = memcmp(ka, &b->v.a[A_B], 16) || memcmp(ka, &d->v.a[A_B], 16);
    if (!c->span_col) flat(c, ka);
    if (s->on & ON_OFILL) raster(c, &a->s, &b->s, &d->s, s->ounits, s->ofac);
    else raster(c, &a->s, &b->s, &d->s, 0, 0);
}
static void quick_draw(C *c, const quick_t *q, int each, int first, int n, GLenum type, const uint8_t *idx)
{
    corner_t cache[NCACHE + 4], *k[4];                         /* the last four: when a shape's corners want the same place */
    for (int i = 0; i < NCACHE; i++) cache[i].tag = -1;
    for (int i = 0; i + each <= n; i += each) {
        int ok = 1;
        beat(c);
        for (int j = 0; j < each; j++) {
            int at = i + j;
            unsigned x = !idx ? (unsigned)(first + at) : type == GL_UNSIGNED_SHORT ? ((const uint16_t *)idx)[at]
                       : type == GL_UNSIGNED_BYTE ? idx[at] : ((const uint32_t *)idx)[at];
            if (x >= q->limit) { ok = 0; break; }              /* past the end of a buffer */
            corner_t *o = &cache[x & (NCACHE - 1)];
            if (o->tag != (int)x) {
                for (int m = 0; m < j; m++) if (k[m] == o) { o = &cache[NCACHE + j]; break; }
                quick_place(c, q, o, (int)x);
            }
            k[j] = o;
        }
        if (!ok) continue;
        quick_tri(c, q, k[0], k[1], k[2]);
        if (each == 4) quick_tri(c, q, k[0], k[2], k[3]);
    }
}
static void draw(C *c, GLenum mode, int first, int n, GLenum type, const uint8_t *idx)
{
    if (n < 0) { err(c, GL_INVALID_VALUE); return; }
    if (idx && type != GL_UNSIGNED_BYTE && type != GL_UNSIGNED_SHORT && type != GL_UNSIGNED_INT) { err(c, GL_INVALID_ENUM); return; }
    if (!c->arr[AR_V].on) return;
#define INDEX(i) (!idx ? first + (i) : type == GL_UNSIGNED_SHORT ? (int)((const uint16_t *)idx)[i] : type == GL_UNSIGNED_BYTE ? (int)idx[i] : (int)((const uint32_t *)idx)[i])
    if (c->rec) {
        g_Begin(c, mode);
        for (int i = 0; i < n; i++) { beat(c); g_ArrayElement(c, INDEX(i)); }
        g_End(c);
        return;
    }
    if (!begin(c, mode) || !ready(c)) return;
    float p[4];
    quick_t q;
    if (quick_ready(c, mode, &q)) {
        quick_draw(c, &q, mode == GL_QUADS ? 4 : 3, first, n, type, idx);
        if (n > 0) element(c, INDEX(n - 1), p);                /* the last one's colour stays, as the long way leaves it */
        if (!c->late) flush(c);
        return;
    }
    vtx_t cache[NCACHE];
    int tag[NCACHE];
    for (int i = 0; i < NCACHE; i++) tag[i] = -1;
    for (int i = 0; i < n; i++) {
        int k = INDEX(i), h = k & (NCACHE - 1);
        beat(c);
        if (tag[h] != k || k < 0) {
            element(c, k, p);
            vertex(c, &cache[h], p[0], p[1], p[2], p[3]);
            tag[h] = k;
        }
        prim(c, &cache[h]);
    }
    finish(c);
    if (!c->late) flush(c);
}
static void g_DrawArrays(C *c, GLenum mode, GLint first, GLsizei n) { draw(c, mode, first, n, 0, 0); }
static void g_DrawElements(C *c, GLenum mode, GLsizei n, GLenum type, const GLvoid *index)
{
    const uint8_t *p = (const uint8_t *)index;
    if (c->ibind) {
        size_t at = (size_t)(uintptr_t)index, k = (size_t)type_size(type);
        if (!c->ibind->p || n < 0 || at > c->ibind->n || (size_t)n * k > c->ibind->n - at) { err(c, GL_INVALID_OPERATION); return; }
        p = c->ibind->p + at;
    }
    if (p) draw(c, mode, 0, n, type, p);
}

static vbuf_t *buf_find(C *c, GLuint id) { for (vbuf_t *b = c->bufs; b; b = b->next) if (b->id == id) return b; return 0; }
static vbuf_t *buf_new(C *c, GLuint id)
{
    vbuf_t *b = (vbuf_t *)get(c, sizeof *b);
    if (!b) return 0;
    b->id = id; b->next = c->bufs; c->bufs = b;
    if (id >= c->nextbuf) c->nextbuf = id + 1;
    return b;
}
static void g_GenBuffers(C *c, GLsizei n, GLuint *ids) { for (int i = 0; i < n; i++) ids[i] = c->nextbuf++; }
static void g_DeleteBuffers(C *c, GLsizei n, const GLuint *ids)
{
    for (int i = 0; i < n; i++)
        for (vbuf_t **b = &c->bufs; ids[i] && *b; b = &(*b)->next)
            if ((*b)->id == ids[i]) {
                vbuf_t *x = *b;
                *b = x->next;
                if (c->bind == x) c->bind = 0;
                if (c->ibind == x) c->ibind = 0;
                for (int k = 0; k < AR_COUNT; k++) if (c->arr[k].buf == x) { c->arr[k].buf = 0; c->arr[k].p = 0; }
                put(x->p); put(x);
                break;
            }
}
static void g_BindBuffer(C *c, GLenum target, GLuint id)
{
    if (target != GL_ARRAY_BUFFER && target != GL_ELEMENT_ARRAY_BUFFER) { err(c, GL_INVALID_ENUM); return; }
    vbuf_t *b = id ? buf_find(c, id) : 0;
    if (id && !b && !(b = buf_new(c, id))) return;
    if (target == GL_ARRAY_BUFFER) c->bind = b; else c->ibind = b;
}
static void g_BufferData(C *c, GLenum target, GLsizeiptr n, const GLvoid *data, GLenum usage)
{
    vbuf_t *b = target == GL_ARRAY_BUFFER ? c->bind : c->ibind;
    (void)usage;
    if (!b) { err(c, GL_INVALID_OPERATION); return; }
    if (n < 0) { err(c, GL_INVALID_VALUE); return; }
    if ((size_t)n != b->n || !b->p) {
        put(b->p); b->n = 0;
        if (!(b->p = (uint8_t *)get(c, n ? (size_t)n : 1))) return;
        b->n = (size_t)n;
    }
    if (data) memcpy(b->p, data, (size_t)n);
}
static void g_BufferSubData(C *c, GLenum target, GLintptr at, GLsizeiptr n, const GLvoid *data)
{
    vbuf_t *b = target == GL_ARRAY_BUFFER ? c->bind : c->ibind;
    if (!b) { err(c, GL_INVALID_OPERATION); return; }
    if (at < 0 || n < 0 || (size_t)at > b->n || (size_t)n > b->n - (size_t)at) { err(c, GL_INVALID_VALUE); return; }
    memcpy(b->p + at, data, (size_t)n);
}

/* ── textures ──────────────────────────────────────────────────────── */

static tex_t *tex_new(C *c, GLuint id)
{
    tex_t *t = (tex_t *)get(c, sizeof *t);
    if (!t) return 0;
    t->id = id; t->ws = t->wt = GL_REPEAT; t->min = GL_NEAREST_MIPMAP_LINEAR; t->mag = GL_LINEAR;
    t->next = c->texs; c->texs = t;
    if (id >= c->nexttex) c->nexttex = id + 1;
    return t;
}
static void g_GenTextures(C *c, GLsizei n, GLuint *ids) { for (int i = 0; i < n; i++) ids[i] = c->nexttex++; }
static GLboolean g_IsTexture(C *c, GLuint id) { return id && tex_find(c, id) != 0; }
static void use_tex(C *c, GLuint id)
{
    tex_t *t = tex_find(c, id);
    if (!t && !(t = tex_new(c, id))) return;
    c->tex = t; c->s.tex = id;
}
static void g_BindTexture(C *c, GLenum target, GLuint id)
{
    NOTIN REC(OP_BIND, I(id))
    if (target != GL_TEXTURE_2D) { err(c, GL_INVALID_ENUM); return; }
    use_tex(c, id);
}
static void g_DeleteTextures(C *c, GLsizei n, const GLuint *ids)
{
    for (int i = 0; i < n; i++)
        for (tex_t **p = &c->texs; ids[i] && *p; p = &(*p)->next)
            if ((*p)->id == ids[i]) {
                tex_t *t = *p;
                touch(c, t);
                *p = t->next;
                for (int k = 0; k < NLEVEL; k++) put(t->px[k]);
                if (c->tex == t) use_tex(c, 0);
                put(t);
                break;
            }
}

/* one pixel of the app's, in any of the ways it may have them */
static int px_size(GLenum f, GLenum t)
{
    if (t == GL_UNSIGNED_SHORT_5_6_5) return f == GL_RGB ? 2 : 0;
    if (t == GL_UNSIGNED_SHORT_4_4_4_4 || t == GL_UNSIGNED_SHORT_5_5_5_1) return f == GL_RGBA ? 2 : 0;
    if (t == GL_UNSIGNED_SHORT_1_5_5_5_REV) return f == GL_BGRA || f == GL_RGBA ? 2 : 0;
    if (t == GL_UNSIGNED_INT_8_8_8_8 || t == GL_UNSIGNED_INT_8_8_8_8_REV) return f == GL_BGRA || f == GL_RGBA ? 4 : 0;
    int k = t == GL_UNSIGNED_BYTE ? 1 : t == GL_FLOAT ? 4 : 0;
    switch (f) {
    case GL_RED: case GL_ALPHA: case GL_LUMINANCE: return k;
    case GL_LUMINANCE_ALPHA: return 2 * k;
    case GL_RGB: case GL_BGR: return 3 * k;
    case GL_RGBA: case GL_BGRA: return 4 * k;
    }
    return 0;
}
static uint32_t px_read(GLenum f, GLenum t, const uint8_t *p)
{
#define ARGB(a, r, g, b) ((uint32_t)(a) << 24 | (uint32_t)(r) << 16 | (uint32_t)(g) << 8 | (uint32_t)(b))
#define UP5(v) (((v) & 31u) << 3 | ((v) & 31u) >> 2)
    uint32_t v;
    uint8_t q[4] = { 0, 0, 0, 0 };
    switch (t) {
    case GL_UNSIGNED_SHORT_5_6_5: v = (uint32_t)p[0] | (uint32_t)p[1] << 8; return ARGB(255, UP5(v >> 11), (v >> 5 & 63) << 2 | (v >> 9 & 3), UP5(v));
    case GL_UNSIGNED_SHORT_4_4_4_4: v = (uint32_t)p[0] | (uint32_t)p[1] << 8; return ARGB((v & 15) * 17, (v >> 12) * 17, (v >> 8 & 15) * 17, (v >> 4 & 15) * 17);
    case GL_UNSIGNED_SHORT_5_5_5_1: v = (uint32_t)p[0] | (uint32_t)p[1] << 8; return ARGB(v & 1 ? 255 : 0, UP5(v >> 11), UP5(v >> 6), UP5(v >> 1));
    case GL_UNSIGNED_SHORT_1_5_5_5_REV:
        v = (uint32_t)p[0] | (uint32_t)p[1] << 8;
        return f == GL_BGRA ? ARGB(v >> 15 ? 255 : 0, UP5(v >> 10), UP5(v >> 5), UP5(v)) : ARGB(v >> 15 ? 255 : 0, UP5(v), UP5(v >> 5), UP5(v >> 10));
    case GL_UNSIGNED_INT_8_8_8_8: q[0] = p[3]; q[1] = p[2]; q[2] = p[1]; q[3] = p[0]; p = q; break;
    case GL_FLOAT: { const float *s = (const float *)p; int n = px_size(f, t) / 4; for (int i = 0; i < n; i++) q[i] = (uint8_t)f2i(clampf(s[i], 0, 1) * 255); p = q; } break;
    }
    switch (f) {
    case GL_ALPHA: return ARGB(p[0], 255, 255, 255);
    case GL_RED: return ARGB(255, p[0], 0, 0);
    case GL_LUMINANCE: return ARGB(255, p[0], p[0], p[0]);
    case GL_LUMINANCE_ALPHA: return ARGB(p[1], p[0], p[0], p[0]);
    case GL_RGB: return ARGB(255, p[0], p[1], p[2]);
    case GL_BGR: return ARGB(255, p[2], p[1], p[0]);
    case GL_BGRA: return ARGB(p[3], p[2], p[1], p[0]);
    }
    return ARGB(p[3], p[0], p[1], p[2]);
}
/* what a texture was asked to keep of it */
static uint32_t px_keep(GLint in, uint32_t v)
{
    uint32_t l = v >> 16 & 255;
    switch (in) {
    case GL_ALPHA: case GL_ALPHA8: return v | 0xFFFFFFu;
    case 1: case GL_LUMINANCE: case GL_LUMINANCE8: return ARGB(255, l, l, l);
    case 2: case GL_LUMINANCE_ALPHA: case GL_LUMINANCE8_ALPHA8: return ARGB(v >> 24, l, l, l);
    case GL_INTENSITY: case GL_INTENSITY8: return ARGB(l, l, l, l);
    case 3: case GL_RGB: case GL_RGB4: case GL_RGB5: case GL_RGB8: return v | 0xFF000000u;
    }
    return v;
}
static int has_alpha(GLint in) { return px_keep(in, 0) >> 24 == 0; }

static int log2_(int n) { int k = 0; while (n > 1 << k) k++; return k; }
static void set_level(tex_t *t, int l, uint32_t *px, int w, int h)
{
    if (t->px[l] != px) put(t->px[l]);
    t->px[l] = px; t->lw[l] = w; t->lh[l] = h; t->lws[l] = log2_(w);
    if (!l) { t->w = w; t->h = h; t->eps = 1.0f / (512.0f * (float)w); t->ept = 1.0f / (512.0f * (float)h); }
    /* mipmaps count from the start, as far as each is half of the one before */
    t->top = 0;
    for (int i = 1; i < NLEVEL && t->px[i]; i++) {
        int pw = t->lw[i - 1] > 1 ? t->lw[i - 1] / 2 : 1, ph = t->lh[i - 1] > 1 ? t->lh[i - 1] / 2 : 1;
        if (t->lw[i] != pw || t->lh[i] != ph) break;
        t->top = i;
    }
}
static void mipmaps(C *c, tex_t *t)
{
    for (int l = 1; l < NLEVEL && t->px[l - 1] && (t->lw[l - 1] > 1 || t->lh[l - 1] > 1); l++) {
        int pw = t->lw[l - 1], ph = t->lh[l - 1], w = pw > 1 ? pw / 2 : 1, h = ph > 1 ? ph / 2 : 1;
        const uint32_t *s = t->px[l - 1];
        uint32_t *d = t->px[l] && t->lw[l] == w && t->lh[l] == h ? t->px[l] : (uint32_t *)get(c, (size_t)w * (size_t)h * 4);
        if (!d) return;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                int x1 = pw > 1 ? 2 * x + 1 : 0, y1 = ph > 1 ? 2 * y + 1 : 0, x0 = pw > 1 ? 2 * x : 0, y0 = ph > 1 ? 2 * y : 0;
                uint32_t p[4] = { s[y0 * pw + x0], s[y0 * pw + x1], s[y1 * pw + x0], s[y1 * pw + x1] };
                uint32_t rb = 0x20002u, ag = 0x20002u;
                for (int k = 0; k < 4; k++) { rb += p[k] & 0xFF00FFu; ag += p[k] >> 8 & 0xFF00FFu; }
                d[y * w + x] = (rb >> 2 & 0xFF00FFu) | (ag >> 2 & 0xFF00FFu) << 8;
            }
        if (d != t->px[l]) set_level(t, l, d, w, h);
    }
    set_level(t, 0, t->px[0], t->w, t->h);
}
static void copy_in(C *c, tex_t *t, int l, GLint keep, int x, int y, int w, int h, GLenum f, GLenum ty, const uint8_t *p)
{
    int n = px_size(f, ty), row = (c->urow ? c->urow : w) * n, al = c->ualign;
    row = (row + al - 1) / al * al;
    p += c->usr * row + c->usp * n;
    for (int j = 0; j < h; j++, p += row) {
        uint32_t *d = t->px[l] + (intptr_t)(y + j) * t->lw[l] + x;
        if (ty == GL_UNSIGNED_BYTE && f == GL_BGRA && has_alpha(keep) && keep != GL_ALPHA) { memcpy(d, p, (size_t)w * 4); continue; }
        for (int i = 0; i < w; i++) d[i] = px_keep(keep, px_read(f, ty, p + i * n));
    }
}
static void g_TexImage2D(C *c, GLenum target, GLint l, GLint in, GLsizei w, GLsizei h, GLint border, GLenum f, GLenum ty, const GLvoid *px)
{
    NOTIN
    tex_t *t = c->tex;
    if (target != GL_TEXTURE_2D || !px_size(f, ty)) { err(c, GL_INVALID_ENUM); return; }
    if (l < 0 || l >= NLEVEL || w < 0 || h < 0 || w > TEXMAX || h > TEXMAX || border) { err(c, GL_INVALID_VALUE); return; }
    touch(c, t);
    if (!l) for (int k = 1; k < NLEVEL; k++) if (t->px[k] && (w != t->w || h != t->h)) { put(t->px[k]); t->px[k] = 0; }
    if (!w || !h) { if (!l) { put(t->px[0]); t->px[0] = 0; } return; }
    uint32_t *d = t->px[l] && t->lw[l] == w && t->lh[l] == h ? t->px[l] : (uint32_t *)get(c, (size_t)w * (size_t)h * 4);
    if (!d) return;
    if (d != t->px[l]) set_level(t, l, d, w, h);
    if (!l) t->alpha = has_alpha(in);
    if (px) copy_in(c, t, l, in, 0, 0, w, h, f, ty, (const uint8_t *)px);
    if (!l && t->automip) mipmaps(c, t);
}
static void g_TexSubImage2D(C *c, GLenum target, GLint l, GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum ty, const GLvoid *px)
{
    NOTIN
    tex_t *t = c->tex;
    if (target != GL_TEXTURE_2D || !px_size(f, ty)) { err(c, GL_INVALID_ENUM); return; }
    if (l < 0 || l >= NLEVEL || !t->px[l]) { err(c, GL_INVALID_OPERATION); return; }
    if (x < 0 || y < 0 || w < 0 || h < 0 || w > t->lw[l] - x || h > t->lh[l] - y) { err(c, GL_INVALID_VALUE); return; }
    touch(c, t);
    if (px) copy_in(c, t, l, t->alpha ? GL_RGBA : GL_RGB, x, y, w, h, f, ty, (const uint8_t *)px);
    if (!l && t->automip) mipmaps(c, t);
}
static void g_CopyTexSubImage2D(C *c, GLenum target, GLint l, GLint tx, GLint ty, GLint x, GLint y, GLsizei w, GLsizei h)
{
    NOTIN
    tex_t *t = c->tex;
    if (target != GL_TEXTURE_2D) { err(c, GL_INVALID_ENUM); return; }
    if (l < 0 || l >= NLEVEL || !t->px[l] || !c->px) { err(c, GL_INVALID_OPERATION); return; }
    if (tx < 0 || ty < 0 || w < 0 || h < 0 || w > t->lw[l] - tx || h > t->lh[l] - ty) { err(c, GL_INVALID_VALUE); return; }
    flush(c);
    for (int j = 0; j < h; j++) {
        int sy = c->h - 1 - (y + j);
        if (sy < 0 || sy >= c->h) continue;
        for (int i = 0; i < w; i++)
            if (x + i >= 0 && x + i < c->w) t->px[l][(ty + j) * t->lw[l] + tx + i] = c->px[(intptr_t)sy * c->stride + x + i] | 0xFF000000u;
    }
    if (!l && t->automip) mipmaps(c, t);
}
static void g_GenerateMipmap(C *c, GLenum target)
{
    NOTIN
    if (target != GL_TEXTURE_2D) { err(c, GL_INVALID_ENUM); return; }
    touch(c, c->tex);
    if (c->tex->px[0]) mipmaps(c, c->tex);
}
static void g_TexParameteri(C *c, GLenum target, GLenum what, GLint v)
{
    NOTIN REC(OP_TEXPAR, I(target), I(what), I(v))
    tex_t *t = c->tex;
    if (target != GL_TEXTURE_2D) { err(c, GL_INVALID_ENUM); return; }
    if (v == GL_CLAMP) v = GL_CLAMP_TO_EDGE;                   /* without the border colour nobody wants */
    switch (what) {
    case GL_TEXTURE_MIN_FILTER: t->min = v; break;
    case GL_TEXTURE_MAG_FILTER: t->mag = v; break;
    case GL_TEXTURE_WRAP_S: if (t->ws != v) { touch(c, t); t->ws = v; } break;        /* the only two the rows read there */
    case GL_TEXTURE_WRAP_T: if (t->wt != v) { touch(c, t); t->wt = v; } break;
    case GL_GENERATE_MIPMAP: t->automip = v != 0; break;
    case GL_TEXTURE_BASE_LEVEL: case GL_TEXTURE_MAX_LEVEL: break;
    default: err(c, GL_INVALID_ENUM);
    }
}
static int rec4(C *c, int op, GLenum a, GLenum b, const float *v, int n)
{
    word_t w[6] = { I(a), I(b), F(0), F(0), F(0), F(0) };
    for (int i = 0; i < n; i++) w[2 + i].f = v[i];
    return record(c, op, 6, w);
}
static void g_TexEnvfv(C *c, GLenum target, GLenum what, const GLfloat *v)
{
    NOTIN
    if (target != GL_TEXTURE_ENV || (what != GL_TEXTURE_ENV_MODE && what != GL_TEXTURE_ENV_COLOR)) { err(c, GL_INVALID_ENUM); return; }
    if (c->rec && rec4(c, OP_TEXENV, target, what, v, what == GL_TEXTURE_ENV_COLOR ? 4 : 1)) return;
    if (what == GL_TEXTURE_ENV_MODE) c->s.envmode = (int)v[0];
    else {
        uint32_t k[4];
        for (int i = 0; i < 4; i++) { c->s.envcol[i] = clampf(v[i], 0, 1); k[i] = (uint32_t)f2i(c->s.envcol[i] * 255); }
        c->s.envrgba = ARGB(k[3], k[0], k[1], k[2]);
    }
}
static void g_TexGenfv(C *c, GLenum coord, GLenum what, const GLfloat *v)
{
    NOTIN
    if (coord != GL_S && coord != GL_T) return;                /* r and q are not used */
    if (what != GL_TEXTURE_GEN_MODE && what != GL_OBJECT_PLANE && what != GL_EYE_PLANE) { err(c, GL_INVALID_ENUM); return; }
    if (c->rec && rec4(c, OP_TEXGEN, coord, what, v, what == GL_TEXTURE_GEN_MODE ? 1 : 4)) return;
    int k = coord == GL_T;
    if (what == GL_TEXTURE_GEN_MODE) c->s.genmode[k] = (int)v[0];
    else if (what == GL_OBJECT_PLANE) memcpy(c->s.gobj[k], v, 16);
    else {                                                     /* kept in eye space: plane * inverse of the matrix now */
        const float *m = c->mv[c->nmv];
        matrices(c);
        const float *n = c->nm;
        float *o = c->s.geye[k];
        for (int i = 0; i < 3; i++) o[i] = n[i] * v[0] + n[3 + i] * v[1] + n[6 + i] * v[2];
        o[3] = v[3] - (o[0] * m[12] + o[1] * m[13] + o[2] * m[14]);
    }
}
static void g_PixelStorei(C *c, GLenum what, GLint v)
{
    if (v < 0) { err(c, GL_INVALID_VALUE); return; }
    switch (what) {
    case GL_UNPACK_ROW_LENGTH: c->urow = v; break;
    case GL_UNPACK_SKIP_ROWS: c->usr = v; break;
    case GL_UNPACK_SKIP_PIXELS: c->usp = v; break;
    case GL_UNPACK_ALIGNMENT: if (v == 1 || v == 2 || v == 4 || v == 8) c->ualign = v; else err(c, GL_INVALID_VALUE); break;
    case GL_PACK_ROW_LENGTH: c->prow = v; break;
    case GL_PACK_SKIP_ROWS: c->psr = v; break;
    case GL_PACK_SKIP_PIXELS: c->psp = v; break;
    case GL_PACK_ALIGNMENT: if (v == 1 || v == 2 || v == 4 || v == 8) c->palign = v; else err(c, GL_INVALID_VALUE); break;
    default: err(c, GL_INVALID_ENUM);
    }
}

/* ── the picture ───────────────────────────────────────────────────── */

static void g_Clear(C *c, GLbitfield mask)
{
    NOTIN REC(OP_CLEAR, I(mask))
    const state_t *s = &c->s;
    int x0 = 0, y0 = 0, x1 = c->w, y1 = c->h;
    if (!c->px || !c->r.zb) return;
    if (s->on & ON_SCISSOR) {
        int a = c->h - s->scy - s->sch, b = c->h - s->scy;
        if (s->scx > x0) x0 = s->scx;
        if (s->scx + s->scw < x1) x1 = s->scx + s->scw;
        if (a > y0) y0 = a;
        if (b < y1) y1 = b;
    }
    uint32_t k = ARGB(0, f2i(s->clear[0] * 255), f2i(s->clear[1] * 255), f2i(s->clear[2] * 255));
    uint32_t z = (uint32_t)(ZBASE + (double)s->cleard * ZMAX);
    if (!s->zmask) mask &= ~(GLbitfield)GL_DEPTH_BUFFER_BIT;
    if (c->nt) flush(c);                                       /* drawn, though most of it is wiped now: the depth or the scissor may keep some */
    if (c->q && !x0 && !y0 && x1 == c->w && y1 == c->h && (s->cmask == 0xFFFFFFu || !(mask & GL_COLOR_BUFFER_BIT))) {
        /* the whole picture: each band clears itself, just before it is drawn in */
        if (mask & GL_COLOR_BUFFER_BIT) { c->zap |= 1; c->zapk = k; }
        if (mask & GL_DEPTH_BUFFER_BIT) { c->zap |= 2; c->zapz = z; }
        if (c->zap) c->work += (uint32_t)(c->w * c->h) / 4;
        if (!c->late) flush(c);
        mask &= GL_STENCIL_BUFFER_BIT;
        if (!mask) return;
    } else flush(c);
    for (int y = y0; y < y1; y++) {
        if (mask & GL_COLOR_BUFFER_BIT) {
            uint32_t *p = c->px + (intptr_t)y * c->stride;
            if (s->cmask == 0xFFFFFFu) for (int x = x0; x < x1; x++) p[x] = k;
            else for (int x = x0; x < x1; x++) p[x] = (k & s->cmask) | (p[x] & ~s->cmask);
        }
        if ((mask & GL_DEPTH_BUFFER_BIT) && s->zmask) { uint32_t *p = c->r.zb + (intptr_t)y * c->bw; for (int x = x0; x < x1; x++) p[x] = z; }
        if ((mask & GL_STENCIL_BUFFER_BIT) && c->r.sb) {
            uint8_t *p = c->r.sb + (intptr_t)y * c->bw, m = (uint8_t)s->swmask, v = (uint8_t)s->clears;
            for (int x = x0; x < x1; x++) p[x] = (uint8_t)((p[x] & ~m) | (v & m));
        }
    }
}
static void g_ReadPixels(C *c, GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum ty, GLvoid *px)
{
    NOTIN
    flush(c);
    int depth = f == GL_DEPTH_COMPONENT && ty == GL_FLOAT, n = depth ? 4 : ty == GL_UNSIGNED_BYTE ? px_size(f, ty) : 0;
    if (!n || (!depth && n < 3)) { err(c, GL_INVALID_ENUM); return; }
    if (w < 0 || h < 0) { err(c, GL_INVALID_VALUE); return; }
    int row = (c->prow ? c->prow : w) * n;
    row = (row + c->palign - 1) / c->palign * c->palign;
    uint8_t *o = (uint8_t *)px + c->psr * row + c->psp * n;
    int rf = f == GL_RGB || f == GL_RGBA;
    for (int j = 0; j < h; j++, o += row) {
        int sy = c->h - 1 - (y + j);
        for (int i = 0; i < w; i++) {
            int sx = x + i;
            if (sx < 0 || sx >= c->w || sy < 0 || sy >= c->h) continue;
            if (depth) { ((float *)o)[i] = (float)(((double)c->r.zb[(intptr_t)sy * c->bw + sx] - ZBASE) / ZMAX); continue; }
            uint32_t v = c->px[(intptr_t)sy * c->stride + sx];
            uint8_t *p = o + i * n;
            p[rf ? 0 : 2] = (uint8_t)(v >> 16); p[1] = (uint8_t)(v >> 8); p[rf ? 2 : 0] = (uint8_t)v;
            if (n == 4) p[3] = 255;
        }
    }
}

/* ── settings ──────────────────────────────────────────────────────── */

static uint32_t cap_bit(C *c, GLenum cap)
{
    if (cap >= GL_LIGHT0 && cap < GL_LIGHT0 + NLIGHT) return ON_L0 << (cap - GL_LIGHT0);
    switch (cap) {
    case GL_ALPHA_TEST: return ON_ALPHA;       case GL_BLEND: return ON_BLEND;
    case GL_CULL_FACE: return ON_CULL;         case GL_DEPTH_TEST: return ON_DEPTH;
    case GL_FOG: return ON_FOG;                case GL_LIGHTING: return ON_LIGHT;
    case GL_SCISSOR_TEST: return ON_SCISSOR;   case GL_STENCIL_TEST: return ON_STENCIL;
    case GL_TEXTURE_2D: return ON_TEX;         case GL_NORMALIZE: case GL_RESCALE_NORMAL: return ON_NORMAL;
    case GL_TEXTURE_GEN_S: return ON_GENS;     case GL_TEXTURE_GEN_T: return ON_GENT;
    case GL_COLOR_MATERIAL: return ON_CMAT;    case GL_POLYGON_OFFSET_FILL: return ON_OFILL;
    case GL_POLYGON_OFFSET_LINE: return ON_OLINE; case GL_POLYGON_OFFSET_POINT: return ON_OPOINT;
    case GL_DITHER: case GL_LINE_SMOOTH: case GL_POINT_SMOOTH: case GL_POLYGON_SMOOTH: case GL_MULTISAMPLE:
    case GL_TEXTURE_GEN_R: case GL_TEXTURE_GEN_Q: return ON_ROUND;
    }
    err(c, GL_INVALID_ENUM);
    return 0;
}
static void g_Enable(C *c, GLenum cap)
{
    NOTIN REC(OP_ENABLE, I(cap))
    c->s.on |= cap_bit(c, cap);
    if (cap == GL_COLOR_MATERIAL) color_material(c);
    if (cap == GL_STENCIL_TEST && !c->r.sb && c->bw) c->r.sb = (uint8_t *)get(c, (size_t)c->bw * (size_t)c->bh);
}
static void g_Disable(C *c, GLenum cap) { NOTIN REC(OP_DISABLE, I(cap)) c->s.on &= ~cap_bit(c, cap); }
static GLboolean g_IsEnabled(C *c, GLenum cap)
{
    if (cap == GL_VERTEX_ARRAY || cap == GL_NORMAL_ARRAY || cap == GL_COLOR_ARRAY || cap == GL_TEXTURE_COORD_ARRAY) return (GLboolean)array(c, cap)->on;
    return (c->s.on & cap_bit(c, cap)) != 0;
}
static GLenum g_GetError(C *c) { GLenum e = c->err; c->err = 0; return e; }

#define FUNC_OK(f) if ((f) < GL_NEVER || (f) > GL_ALWAYS) { err(c, GL_INVALID_ENUM); return; }
static void g_ClearColor(C *c, GLclampf r, GLclampf g, GLclampf b, GLclampf a)
{
    NOTIN REC(OP_CLEARCOLOR, F(r), F(g), F(b), F(a))
    c->s.clear[0] = clampf(r, 0, 1); c->s.clear[1] = clampf(g, 0, 1); c->s.clear[2] = clampf(b, 0, 1); c->s.clear[3] = clampf(a, 0, 1);
}
static void g_ClearDepth(C *c, GLclampd d) { NOTIN REC(OP_CLEARDEPTH, F(d)) c->s.cleard = clampf((float)d, 0, 1); }
static void g_ClearStencil(C *c, GLint s) { NOTIN REC(OP_CLEARSTENCIL, I(s)) c->s.clears = s; }
static void g_Viewport(C *c, GLint x, GLint y, GLsizei w, GLsizei h)
{
    NOTIN REC(OP_VIEWPORT, I(x), I(y), I(w), I(h))
    if (w < 0 || h < 0) { err(c, GL_INVALID_VALUE); return; }
    if (w > 4096) w = 4096;
    if (h > 4096) h = 4096;
    x = x < -8192 ? -8192 : x > 8192 ? 8192 : x; y = y < -8192 ? -8192 : y > 8192 ? 8192 : y;
    c->s.vx = x; c->s.vy = y; c->s.vw = w; c->s.vh = h; c->vpset = 1;
}
static void g_Scissor(C *c, GLint x, GLint y, GLsizei w, GLsizei h)
{
    NOTIN REC(OP_SCISSOR, I(x), I(y), I(w), I(h))
    if (w < 0 || h < 0) { err(c, GL_INVALID_VALUE); return; }
#define LIM(v) ((v) < -65536 ? -65536 : (v) > 65536 ? 65536 : (v))
    c->s.scx = LIM(x); c->s.scy = LIM(y); c->s.scw = LIM(w); c->s.sch = LIM(h);
}
static void g_DepthRange(C *c, GLclampd n, GLclampd f) { NOTIN REC(OP_DEPTHRANGE, F(n), F(f)) c->s.dn = clampf((float)n, 0, 1); c->s.df = clampf((float)f, 0, 1); }
static void g_DepthFunc(C *c, GLenum f) { NOTIN REC(OP_DEPTHFUNC, I(f)) FUNC_OK(f) c->s.zfunc = (int)f; }
static void g_DepthMask(C *c, GLboolean on) { NOTIN REC(OP_DEPTHMASK, I(on)) c->s.zmask = on != 0; }
static void g_AlphaFunc(C *c, GLenum f, GLclampf ref)
{
    NOTIN REC(OP_ALPHAFUNC, I(f), F(ref))
    FUNC_OK(f)
    c->s.afunc = (int)f; c->s.areff = clampf(ref, 0, 1); c->s.aref = (uint32_t)ifloor(c->s.areff * 255 + 0.5f);
}
static int blend_ok(GLenum f) { return f <= 1 || (f >= GL_SRC_COLOR && f <= GL_SRC_ALPHA_SATURATE); }
static void g_BlendFunc(C *c, GLenum s, GLenum d)
{
    NOTIN REC(OP_BLENDFUNC, I(s), I(d))
    if (!blend_ok(s) || !blend_ok(d)) { err(c, GL_INVALID_ENUM); return; }
    c->s.bsrc = (int)s; c->s.bdst = (int)d;
}
static void g_ColorMask(C *c, GLboolean r, GLboolean g, GLboolean b, GLboolean a)
{
    NOTIN REC(OP_COLORMASK, I(r), I(g), I(b), I(a))
    c->s.cmask = (r ? 0xFF0000u : 0) | (g ? 0xFF00u : 0) | (b ? 0xFFu : 0);
}
static void g_StencilFunc(C *c, GLenum f, GLint ref, GLuint mask)
{
    NOTIN REC(OP_SFUNC, I(f), I(ref), I(mask))
    FUNC_OK(f) c->s.sfunc = (int)f; c->s.sref = ref < 0 ? 0 : ref > 255 ? 255 : ref; c->s.smask = mask & 255;
}
static void g_StencilOp(C *c, GLenum a, GLenum b, GLenum d) { NOTIN REC(OP_SOP, I(a), I(b), I(d)) c->s.sfail = (int)a; c->s.szfail = (int)b; c->s.spass = (int)d; }
static void g_StencilMask(C *c, GLuint m) { NOTIN REC(OP_SMASK, I(m)) c->s.swmask = m & 255; }
static void g_CullFace(C *c, GLenum f) { NOTIN REC(OP_CULL, I(f)) if (f != GL_FRONT && f != GL_BACK && f != GL_FRONT_AND_BACK) { err(c, GL_INVALID_ENUM); return; } c->s.cull = (int)f; }
static void g_FrontFace(C *c, GLenum d) { NOTIN REC(OP_FRONT, I(d)) if (d != GL_CW && d != GL_CCW) { err(c, GL_INVALID_ENUM); return; } c->s.front = (int)d; }
static void g_ShadeModel(C *c, GLenum m) { NOTIN REC(OP_SHADE, I(m)) if (m != GL_FLAT && m != GL_SMOOTH) { err(c, GL_INVALID_ENUM); return; } c->s.shade = (int)m; }
static void g_PolygonMode(C *c, GLenum f, GLenum m)
{
    NOTIN REC(OP_PMODE, I(f), I(m))
    if (m != GL_FILL && m != GL_LINE && m != GL_POINT) { err(c, GL_INVALID_ENUM); return; }
    if (f != GL_BACK) c->s.pmode[0] = (int)m;
    if (f != GL_FRONT) c->s.pmode[1] = (int)m;
}
static void g_PolygonOffset(C *c, GLfloat f, GLfloat u) { NOTIN REC(OP_POFFSET, F(f), F(u)) c->s.ofac = f; c->s.ounits = u; }
static void g_LineWidth(C *c, GLfloat w) { NOTIN REC(OP_LWIDTH, F(w)) if (w <= 0) { err(c, GL_INVALID_VALUE); return; } c->s.lwidth = w > 64 ? 64 : w; }
static void g_PointSize(C *c, GLfloat w) { NOTIN REC(OP_PSIZE, F(w)) if (w <= 0) { err(c, GL_INVALID_VALUE); return; } c->s.psize = w > 256 ? 256 : w; }

static void g_Lightfv(C *c, GLenum li, GLenum what, const GLfloat *v)
{
    if (li < GL_LIGHT0 || li >= GL_LIGHT0 + NLIGHT) { err(c, GL_INVALID_ENUM); return; }
    int four = what == GL_AMBIENT || what == GL_DIFFUSE || what == GL_SPECULAR || what == GL_POSITION;
    if (c->rec && rec4(c, OP_LIGHT, li, what, v, four ? 4 : what == GL_SPOT_DIRECTION ? 3 : 1)) return;
    light_t *l = &c->s.light[li - GL_LIGHT0];
    const float *m = c->mv[c->nmv];
    switch (what) {
    case GL_AMBIENT: memcpy(l->amb, v, 16); break;
    case GL_DIFFUSE: memcpy(l->dif, v, 16); break;
    case GL_SPECULAR: memcpy(l->spec, v, 16); break;
    case GL_POSITION: for (int i = 0; i < 4; i++) l->pos[i] = m[i] * v[0] + m[4 + i] * v[1] + m[8 + i] * v[2] + m[12 + i] * v[3]; break;
    case GL_SPOT_DIRECTION: for (int i = 0; i < 3; i++) l->dir[i] = m[i] * v[0] + m[4 + i] * v[1] + m[8 + i] * v[2]; break;
    case GL_SPOT_EXPONENT: l->sexp = v[0]; break;
    case GL_SPOT_CUTOFF: { float s; l->cutdeg = v[0]; sincos_(v[0], &s, &l->cut); } break;
    case GL_CONSTANT_ATTENUATION: l->att[0] = v[0]; break;
    case GL_LINEAR_ATTENUATION: l->att[1] = v[0]; break;
    case GL_QUADRATIC_ATTENUATION: l->att[2] = v[0]; break;
    default: err(c, GL_INVALID_ENUM);
    }
}
static void g_LightModelfv(C *c, GLenum what, const GLfloat *v)
{
    if (c->rec && rec4(c, OP_LMODEL, what, 0, v, what == GL_LIGHT_MODEL_AMBIENT ? 4 : 1)) return;
    if (what == GL_LIGHT_MODEL_AMBIENT) memcpy(c->s.lmamb, v, 16);
    else if (what == GL_LIGHT_MODEL_TWO_SIDE) c->s.twoside = v[0] != 0;
    else if (what == GL_LIGHT_MODEL_LOCAL_VIEWER) c->s.localv = v[0] != 0;
    else err(c, GL_INVALID_ENUM);
}
static void g_Materialfv(C *c, GLenum face, GLenum what, const GLfloat *v)
{
    if (c->rec && rec4(c, OP_MATERIAL, face, what, v, what == GL_SHININESS ? 1 : 4)) return;
    for (int i = 0; i < 2; i++) {
        if (face == (i ? GL_FRONT : GL_BACK)) continue;
        mat_t *m = &c->s.mat[i];
        switch (what) {
        case GL_AMBIENT: memcpy(m->amb, v, 16); break;
        case GL_DIFFUSE: memcpy(m->dif, v, 16); break;
        case GL_AMBIENT_AND_DIFFUSE: memcpy(m->amb, v, 16); memcpy(m->dif, v, 16); break;
        case GL_SPECULAR: memcpy(m->spec, v, 16); break;
        case GL_EMISSION: memcpy(m->emi, v, 16); break;
        case GL_SHININESS: m->shin = clampf(v[0], 0, 128); break;
        default: err(c, GL_INVALID_ENUM); return;
        }
    }
}
static void g_ColorMaterial(C *c, GLenum f, GLenum m) { NOTIN REC(OP_CMATERIAL, I(f), I(m)) c->s.cmface = (int)f; c->s.cmmode = (int)m; if (c->s.on & ON_CMAT) color_material(c); }
static void g_Fogfv(C *c, GLenum what, const GLfloat *v)
{
    NOTIN
    if (c->rec && rec4(c, OP_FOG, what, 0, v, what == GL_FOG_COLOR ? 4 : 1)) return;
    switch (what) {
    case GL_FOG_MODE:
        if (v[0] != GL_LINEAR && v[0] != GL_EXP && v[0] != GL_EXP2) { err(c, GL_INVALID_ENUM); return; }
        c->s.fmode = (int)v[0]; break;
    case GL_FOG_DENSITY: c->s.fdens = v[0] < 0 ? 0 : v[0]; break;
    case GL_FOG_START: c->s.fstart = v[0]; break;
    case GL_FOG_END: c->s.fend = v[0]; break;
    case GL_FOG_COLOR: for (int i = 0; i < 4; i++) c->s.fcol[i] = clampf(v[i], 0, 1); break;
    case GL_FOG_INDEX: break;
    default: err(c, GL_INVALID_ENUM);
    }
}

static void g_PushAttrib(C *c, GLbitfield mask)
{
    NOTIN REC(OP_PUSHATTR, I(mask))
    if (c->nattr >= NATTR) { err(c, GL_STACK_OVERFLOW); return; }
    state_t *k = (state_t *)get(c, sizeof *k);
    if (!k) return;
    *k = c->s;
    c->attr[c->nattr] = k; c->attrm[c->nattr++] = mask;
}
static void g_PopAttrib(C *c)
{
    NOTIN REC0(OP_POPATTR)
    if (!c->nattr) { err(c, GL_STACK_UNDERFLOW); return; }
    state_t *k = c->attr[--c->nattr], *s = &c->s;
    GLbitfield m = c->attrm[c->nattr];
    uint32_t on = 0;
#define BACK(f) memcpy(&s->f, &k->f, sizeof s->f)
    if (m & GL_CURRENT_BIT) { BACK(color); BACK(normal); BACK(tc); }
    if (m & GL_POINT_BIT) BACK(psize);
    if (m & GL_LINE_BIT) BACK(lwidth);
    if (m & GL_POLYGON_BIT) { BACK(cull); BACK(front); BACK(pmode); BACK(ofac); BACK(ounits); on |= ON_CULL | ON_OFILL | ON_OLINE | ON_OPOINT; }
    if (m & GL_LIGHTING_BIT) { BACK(light); BACK(mat); BACK(lmamb); BACK(twoside); BACK(localv); BACK(cmface); BACK(cmmode); BACK(shade); on |= ON_LIGHT | ON_CMAT | ON_L0 * 255u; }
    if (m & GL_FOG_BIT) { BACK(fmode); BACK(fdens); BACK(fstart); BACK(fend); BACK(fcol); on |= ON_FOG; }
    if (m & GL_DEPTH_BUFFER_BIT) { BACK(zfunc); BACK(zmask); BACK(cleard); on |= ON_DEPTH; }
    if (m & GL_STENCIL_BUFFER_BIT) { BACK(sfunc); BACK(sref); BACK(smask); BACK(swmask); BACK(sfail); BACK(szfail); BACK(spass); BACK(clears); on |= ON_STENCIL; }
    if (m & GL_COLOR_BUFFER_BIT) { BACK(afunc); BACK(aref); BACK(areff); BACK(bsrc); BACK(bdst); BACK(cmask); BACK(clear); on |= ON_ALPHA | ON_BLEND; }
    if (m & GL_VIEWPORT_BIT) { BACK(vx); BACK(vy); BACK(vw); BACK(vh); BACK(dn); BACK(df); }
    if (m & GL_TRANSFORM_BIT) { BACK(matmode); on |= ON_NORMAL; }
    if (m & GL_SCISSOR_BIT) { BACK(scx); BACK(scy); BACK(scw); BACK(sch); on |= ON_SCISSOR; }
    if (m & GL_TEXTURE_BIT) { BACK(envmode); BACK(envcol); BACK(envrgba); BACK(genmode); BACK(gobj); BACK(geye); on |= ON_TEX | ON_GENS | ON_GENT; use_tex(c, k->tex); }
    if (m & GL_ENABLE_BIT) on = 0xFFFFFFFFu;
    s->on = (s->on & ~on) | (k->on & on);
#undef BACK
    put(k);
}

static void copyf(GLfloat *o, const float *s, int n) { for (int i = 0; i < n; i++) o[i] = s[i]; }
static void g_GetFloatv(C *c, GLenum what, GLfloat *v)
{
    const state_t *s = &c->s;
#define ONE(w, x) case w: v[0] = (GLfloat)(x); return;
    switch (what) {
    case GL_MODELVIEW_MATRIX: copyf(v, c->mv[c->nmv], 16); return;
    case GL_PROJECTION_MATRIX: copyf(v, c->proj[c->nproj], 16); return;
    case GL_TEXTURE_MATRIX: copyf(v, c->texm[c->ntexm], 16); return;
    case GL_VIEWPORT: v[0] = (float)s->vx; v[1] = (float)s->vy; v[2] = (float)s->vw; v[3] = (float)s->vh; return;
    case GL_SCISSOR_BOX: v[0] = (float)s->scx; v[1] = (float)s->scy; v[2] = (float)s->scw; v[3] = (float)s->sch; return;
    case GL_MAX_VIEWPORT_DIMS: v[0] = v[1] = 4096; return;
    case GL_DEPTH_RANGE: v[0] = s->dn; v[1] = s->df; return;
    case GL_COLOR_CLEAR_VALUE: copyf(v, s->clear, 4); return;
    case GL_CURRENT_COLOR: copyf(v, s->color, 4); return;
    case GL_CURRENT_NORMAL: copyf(v, s->normal, 3); return;
    case GL_CURRENT_TEXTURE_COORDS: v[0] = s->tc[0]; v[1] = s->tc[1]; v[2] = 0; v[3] = 1; return;
    case GL_FOG_COLOR: copyf(v, s->fcol, 4); return;
    case GL_LIGHT_MODEL_AMBIENT: copyf(v, s->lmamb, 4); return;
    case GL_COLOR_WRITEMASK: v[0] = (s->cmask & 0xFF0000) != 0; v[1] = (s->cmask & 0xFF00) != 0; v[2] = (s->cmask & 0xFF) != 0; v[3] = 1; return;
    case GL_POLYGON_MODE: v[0] = (float)s->pmode[0]; v[1] = (float)s->pmode[1]; return;
    ONE(GL_FOG_MODE, s->fmode) ONE(GL_FOG_DENSITY, s->fdens) ONE(GL_FOG_START, s->fstart) ONE(GL_FOG_END, s->fend)
    ONE(GL_MATRIX_MODE, s->matmode) ONE(GL_MODELVIEW_STACK_DEPTH, c->nmv + 1) ONE(GL_PROJECTION_STACK_DEPTH, c->nproj + 1)
    ONE(GL_DEPTH_FUNC, s->zfunc) ONE(GL_DEPTH_WRITEMASK, s->zmask) ONE(GL_DEPTH_CLEAR_VALUE, s->cleard)
    ONE(GL_ALPHA_TEST_FUNC, s->afunc) ONE(GL_ALPHA_TEST_REF, s->areff) ONE(GL_BLEND_SRC, s->bsrc) ONE(GL_BLEND_DST, s->bdst)
    ONE(GL_CULL_FACE_MODE, s->cull) ONE(GL_FRONT_FACE, s->front) ONE(GL_SHADE_MODEL, s->shade)
    ONE(GL_LINE_WIDTH, s->lwidth) ONE(GL_POINT_SIZE, s->psize) ONE(GL_LIST_INDEX, c->rec ? c->rec->id : 0)
    ONE(GL_MAX_LIGHTS, NLIGHT) ONE(GL_MAX_TEXTURE_SIZE, TEXMAX) ONE(GL_MAX_TEXTURE_UNITS, 1)
    ONE(GL_MAX_MODELVIEW_STACK_DEPTH, NMV) ONE(GL_MAX_PROJECTION_STACK_DEPTH, NPROJ) ONE(GL_MAX_TEXTURE_STACK_DEPTH, NTEXM)
    ONE(GL_RED_BITS, 8) ONE(GL_GREEN_BITS, 8) ONE(GL_BLUE_BITS, 8) ONE(GL_ALPHA_BITS, 0) ONE(GL_DEPTH_BITS, 24) ONE(GL_STENCIL_BITS, 8)
    ONE(GL_TEXTURE_BINDING_2D, s->tex) ONE(GL_ARRAY_BUFFER_BINDING, c->bind ? c->bind->id : 0)
    ONE(GL_ELEMENT_ARRAY_BUFFER_BINDING, c->ibind ? c->ibind->id : 0)
    ONE(GL_UNPACK_ALIGNMENT, c->ualign) ONE(GL_UNPACK_ROW_LENGTH, c->urow) ONE(GL_PACK_ALIGNMENT, c->palign)
    }
#undef ONE
    v[0] = (float)(g_IsEnabled(c, what) != 0);
}
static const GLubyte *g_GetString(C *c, GLenum what)
{
    switch (what) {
    case GL_VENDOR: return (const GLubyte *)"HavenDOS";
    case GL_RENDERER: return (const GLubyte *)"HavenDOS 3D (processor)";
    case GL_VERSION: return (const GLubyte *)"1.5 HavenDOS subset";
    case GL_EXTENSIONS: return (const GLubyte *)"GL_EXT_bgra GL_EXT_texture_object GL_ARB_texture_non_power_of_two GL_SGIS_generate_mipmap GL_ARB_vertex_buffer_object";
    }
    err(c, GL_INVALID_ENUM);
    return (const GLubyte *)"";
}

/* ── display lists: played ─────────────────────────────────────────── */

static dlist_t *list_find(C *c, GLuint id) { for (dlist_t *l = c->lists; l; l = l->next) if (l->id == id) return l; return 0; }
static GLuint g_GenLists(C *c, GLsizei n)
{
    if (n <= 0) return 0;
    GLuint first = c->nextlist;
    c->nextlist += (GLuint)n;
    return first;
}
static GLboolean g_IsList(C *c, GLuint id) { return list_find(c, id) != 0; }
static void g_DeleteLists(C *c, GLuint first, GLsizei n)
{
    for (dlist_t **p = &c->lists; *p;)
        if ((*p)->id >= first && (*p)->id - first < (GLuint)(n < 0 ? 0 : n) && *p != c->rec && !c->depth) {
            dlist_t *l = *p;
            *p = l->next;
            put(l->w); put(l);
        } else p = &(*p)->next;
}
static void g_NewList(C *c, GLuint id, GLenum mode)
{
    NOTIN
    if (!id) { err(c, GL_INVALID_VALUE); return; }
    if (c->rec) { err(c, GL_INVALID_OPERATION); return; }
    dlist_t *l = list_find(c, id);
    if (!l) {
        if (!(l = (dlist_t *)get(c, sizeof *l))) return;
        l->id = id; l->next = c->lists; c->lists = l;
        if (id >= c->nextlist) c->nextlist = id + 1;
    }
    l->n = 0;
    c->rec = l; c->recrun = mode == GL_COMPILE_AND_EXECUTE;
}
static void g_EndList(C *c) { if (!c->rec) { err(c, GL_INVALID_OPERATION); return; } c->rec = 0; }
static void g_CallList(C *c, GLuint id)
{
    REC(OP_CALL, I(id))
    dlist_t *l = list_find(c, id), *rec = c->rec;
    if (!l || l == rec || c->depth >= 32) return;
    c->rec = 0; c->depth++;
    for (uint32_t i = 0; i < l->n;) {
        const word_t *w = (const word_t *)&l->w[i + 1];
        uint32_t op = l->w[i] & 0xFFFF;
        i += 1 + (l->w[i] >> 16);
        beat(c);
        switch (op) {
#define FV(k) &w[k].f
        case OP_VERTEX: g_Vertex4f(c, w[0].f, w[1].f, w[2].f, w[3].f); break;
        case OP_COLOR: g_Color4f(c, w[0].f, w[1].f, w[2].f, w[3].f); break;
        case OP_TEXC: g_TexCoord2f(c, w[0].f, w[1].f); break;
        case OP_NORMAL: g_Normal3f(c, w[0].f, w[1].f, w[2].f); break;
        case OP_BEGIN: g_Begin(c, w[0].u); break;
        case OP_END: g_End(c); break;
        case OP_ENABLE: g_Enable(c, w[0].u); break;
        case OP_DISABLE: g_Disable(c, w[0].u); break;
        case OP_PUSHATTR: g_PushAttrib(c, w[0].u); break;
        case OP_POPATTR: g_PopAttrib(c); break;
        case OP_CLEAR: g_Clear(c, w[0].u); break;
        case OP_CLEARCOLOR: g_ClearColor(c, w[0].f, w[1].f, w[2].f, w[3].f); break;
        case OP_CLEARDEPTH: g_ClearDepth(c, w[0].f); break;
        case OP_CLEARSTENCIL: g_ClearStencil(c, w[0].i); break;
        case OP_VIEWPORT: g_Viewport(c, w[0].i, w[1].i, w[2].i, w[3].i); break;
        case OP_SCISSOR: g_Scissor(c, w[0].i, w[1].i, w[2].i, w[3].i); break;
        case OP_DEPTHRANGE: g_DepthRange(c, w[0].f, w[1].f); break;
        case OP_DEPTHFUNC: g_DepthFunc(c, w[0].u); break;
        case OP_DEPTHMASK: g_DepthMask(c, (GLboolean)w[0].u); break;
        case OP_ALPHAFUNC: g_AlphaFunc(c, w[0].u, w[1].f); break;
        case OP_BLENDFUNC: g_BlendFunc(c, w[0].u, w[1].u); break;
        case OP_COLORMASK: g_ColorMask(c, (GLboolean)w[0].u, (GLboolean)w[1].u, (GLboolean)w[2].u, (GLboolean)w[3].u); break;
        case OP_SFUNC: g_StencilFunc(c, w[0].u, w[1].i, w[2].u); break;
        case OP_SOP: g_StencilOp(c, w[0].u, w[1].u, w[2].u); break;
        case OP_SMASK: g_StencilMask(c, w[0].u); break;
        case OP_CULL: g_CullFace(c, w[0].u); break;
        case OP_FRONT: g_FrontFace(c, w[0].u); break;
        case OP_SHADE: g_ShadeModel(c, w[0].u); break;
        case OP_PMODE: g_PolygonMode(c, w[0].u, w[1].u); break;
        case OP_POFFSET: g_PolygonOffset(c, w[0].f, w[1].f); break;
        case OP_LWIDTH: g_LineWidth(c, w[0].f); break;
        case OP_PSIZE: g_PointSize(c, w[0].f); break;
        case OP_MATMODE: g_MatrixMode(c, w[0].u); break;
        case OP_IDENT: g_LoadIdentity(c); break;
        case OP_LOADM: g_LoadMatrixf(c, FV(0)); break;
        case OP_MULTM: g_MultMatrixf(c, FV(0)); break;
        case OP_PUSHM: g_PushMatrix(c); break;
        case OP_POPM: g_PopMatrix(c); break;
        case OP_ROT: g_Rotatef(c, w[0].f, w[1].f, w[2].f, w[3].f); break;
        case OP_TRANS: g_Translatef(c, w[0].f, w[1].f, w[2].f); break;
        case OP_SCALE: g_Scalef(c, w[0].f, w[1].f, w[2].f); break;
        case OP_LIGHT: g_Lightfv(c, w[0].u, w[1].u, FV(2)); break;
        case OP_LMODEL: g_LightModelfv(c, w[0].u, FV(2)); break;
        case OP_MATERIAL: g_Materialfv(c, w[0].u, w[1].u, FV(2)); break;
        case OP_CMATERIAL: g_ColorMaterial(c, w[0].u, w[1].u); break;
        case OP_FOG: g_Fogfv(c, w[0].u, FV(2)); break;
        case OP_BIND: g_BindTexture(c, GL_TEXTURE_2D, w[0].u); break;
        case OP_TEXPAR: g_TexParameteri(c, w[0].u, w[1].u, w[2].i); break;
        case OP_TEXENV: g_TexEnvfv(c, w[0].u, w[1].u, FV(2)); break;
        case OP_TEXGEN: g_TexGenfv(c, w[0].u, w[1].u, FV(2)); break;
        case OP_CALL: g_CallList(c, w[0].u); break;
#undef FV
        }
    }
    c->depth--; c->rec = rec;
}

/* ── a context ─────────────────────────────────────────────────────── */

static void set4(float *f, float a, float b, float c, float d) { f[0] = a; f[1] = b; f[2] = c; f[3] = d; }
static hv_glctx *gl_create(void)
{
    C *c = (C *)get(0, sizeof *c);
    if (!c) return 0;
    c->mem.next = c->mem.prev = &c->mem;
    state_t *s = &c->s;
    set4(s->color, 1, 1, 1, 1); s->normal[2] = 1;
    s->cleard = 1; s->df = 1;
    s->zfunc = GL_LESS; s->zmask = 1; s->afunc = GL_ALWAYS;
    s->bsrc = GL_ONE; s->bdst = GL_ZERO; s->cmask = 0xFFFFFF;
    s->sfunc = GL_ALWAYS; s->smask = s->swmask = 255; s->sfail = s->szfail = s->spass = GL_KEEP;
    s->cull = GL_BACK; s->front = GL_CCW; s->shade = GL_SMOOTH; s->pmode[0] = s->pmode[1] = GL_FILL;
    s->lwidth = s->psize = 1; s->matmode = GL_MODELVIEW;
    for (int i = 0; i < NLIGHT; i++) {
        light_t *l = &s->light[i];
        set4(l->amb, 0, 0, 0, 1); set4(l->dif, !i, !i, !i, 1); set4(l->spec, !i, !i, !i, 1);
        set4(l->pos, 0, 0, 1, 0); l->dir[2] = -1; l->cutdeg = 180; l->cut = -1; l->att[0] = 1;
    }
    for (int i = 0; i < 2; i++) {
        mat_t *m = &s->mat[i];
        set4(m->amb, 0.2f, 0.2f, 0.2f, 1); set4(m->dif, 0.8f, 0.8f, 0.8f, 1); set4(m->spec, 0, 0, 0, 1); set4(m->emi, 0, 0, 0, 1);
    }
    set4(s->lmamb, 0.2f, 0.2f, 0.2f, 1); s->cmface = GL_FRONT_AND_BACK; s->cmmode = GL_AMBIENT_AND_DIFFUSE;
    s->fmode = GL_EXP; s->fdens = 1; s->fend = 1;
    s->envmode = GL_MODULATE; s->genmode[0] = s->genmode[1] = GL_EYE_LINEAR;
    s->gobj[0][0] = s->gobj[1][1] = s->geye[0][0] = s->geye[1][1] = 1;
    identity(c->mv[0]); identity(c->proj[0]); identity(c->texm[0]); c->mdirty = 1;
    c->ualign = c->palign = 4;
    c->nextbuf = c->nexttex = c->nextlist = 1;
    c->batch = 1;
    use_tex(c, 0);
    if (!c->tex) { put(c); return 0; }
    return c;
}
static void gl_destroy(hv_glctx *c)
{
    if (!c) return;
    while (c->mem.next != &c->mem) put(c->mem.next + 1);
    /* the context itself is not in its own list */
    mem_t *m = (mem_t *)c - 1;
    m->next = 0;
    put(c);
}
static int32_t gl_target(hv_glctx *c, uint32_t *px, int32_t w, int32_t h, int32_t stride)
{
    /* The last picture was finished before it was shown. If not, its memory
       may be gone by now. */
    if (px && px == c->px && w == c->w && h == c->h && stride == c->stride) { c->in = 0; return 1; }
    drop(c);
    if (!px || w <= 0 || h <= 0 || w > 4096 || h > 4096) { c->px = 0; return 0; }
    if (w * h > c->zcap || !c->r.zb) {
        int sb = c->r.sb != 0;
        put(c->r.zb); put(c->r.sb); c->r.zb = 0; c->r.sb = 0; c->zcap = 0;
        /* some room, so that dragging a window's corner does not do this every frame */
        int cap = w * h + w * h / 8;
        if (!(c->r.zb = (uint32_t *)get(c, (size_t)cap * 4))) { c->px = 0; return 0; }
        c->zcap = cap;
        if (sb) c->r.sb = (uint8_t *)get(c, (size_t)cap);
    }
    if (w != c->w || h != c->h) {
        if (!c->vpset || (c->s.vx == 0 && c->s.vy == 0 && c->s.vw == c->w && c->s.vh == c->h)) { c->s.vx = c->s.vy = 0; c->s.vw = w; c->s.vh = h; }
        if (!c->s.scw && !c->s.sch) { c->s.scw = w; c->s.sch = h; }
    }
    c->px = px; c->w = c->bw = w; c->h = c->bh = h; c->stride = stride;
    c->in = 0;
    return 1;
}

/* ── showing it ────────────────────────────────────────────────────── */

static void gl_late(hv_glctx *c, int32_t on) { if (!on) flush(c); c->late = on != 0; }
static void gl_finish(hv_glctx *c) { flush(c); }
typedef struct { const C *c; uint32_t *to; int w, h, stride; uint32_t step; } stretch_t;
static void stretch(void *arg, int b)
{
    const stretch_t *s = (const stretch_t *)arg;
    const C *c = s->c;
    int y0 = b * BAND, y1 = y0 + BAND < s->h ? y0 + BAND : s->h, last = -1;
    for (int y = y0; y < y1; y++) {
        uint32_t *p = s->to + (intptr_t)y * s->stride;
        int sy = y * c->h / s->h;
        if (sy == last) { memcpy(p, p - s->stride, (size_t)s->w * 4); continue; }       /* the same row again */
        const uint32_t *q = c->px + (intptr_t)sy * c->stride;
        uint32_t u = s->step / 2;
        if (s->w == c->w) memcpy(p, q, (size_t)s->w * 4);
        else for (int x = 0; x < s->w; x++, u += s->step) p[x] = q[u >> 16];
        last = sy;
    }
}
static void gl_show(hv_glctx *c, uint32_t *to, int32_t w, int32_t h, int32_t stride)
{
    flush(c);
    if (!to || !c->px || w <= 0 || h <= 0 || w > 8192 || h > 8192 || to == c->px) return;
    stretch_t s = { c, to, w, h, stride, ((uint32_t)c->w << 16) / (uint32_t)w };
    smp_run(stretch, &s, (h + BAND - 1) / BAND);
}

#define ENTRY(ret, name, params, args) g_##name,
#define ENTRY0(ret, name)              g_##name,
static const haven_gl_t g_table = {
    HV_GL_VERSION, sizeof(haven_gl_t), gl_create, gl_destroy, gl_target,
    HV_GL_LIST(ENTRY, ENTRY0)
    gl_late, gl_finish, gl_show,
};
const haven_gl_t *gl3d_table(void) { return &g_table; }
void gl3d_watch(hv_glctx *c, void (*fn)(void *arg), void *arg) { c->watch = fn; c->warg = arg; }

/* kernel/gl_raster.inc -- v0.9.20.2: triangles to pixels. Part of gl.c.

   One triangle, a row at a time. What changes over a triangle (depth, the
   place in the texture, colour, fog) changes evenly over the SCREEN only
   after dividing by w; so 1/w and everything over w are stepped evenly,
   and every 16 pixels one real division gives the exact values. Between
   those points they run in a straight line, in whole numbers. That is one
   division for 16 pixels instead of 16, and nobody sees the difference.

   Two triangles that share a side must never both draw a pixel on it, nor
   both leave it out. Corners are rounded to 1/256 pixel, the corners are
   sorted, and a side is always walked from its upper corner: the same side
   gives the same numbers whichever triangle it belongs to.

   span_t() is written once and compiled for each kind of drawing (textured
   or not, smooth texture or not, ...), so that the loop over the pixels has
   none of those questions left in it. span_any() asks them all, and is
   what draws the rare kinds.                                             */

#define INL static inline __attribute__((always_inline))

/* ── four channels at once ───────────────────────────────────────────

   On 64-bit the processor certainly has SSE2, so those are its own
   instructions. The 32-bit kernel must not use SSE (its interrupts do not
   save it), and does the same with ordinary multiplications. */
#ifdef __SSE2__
typedef uint8_t  u8x16 __attribute__((vector_size(16)));
typedef uint16_t u16x8 __attribute__((vector_size(16)));
typedef char     c16  __attribute__((vector_size(16)));
typedef short    s8x  __attribute__((vector_size(16)));
INL u16x8 dup8(uint32_t x)                                     /* each byte twice: x * 257 */
{
    i4 v = { (int32_t)x, 0, 0, 0 };
    return (u16x8)__builtin_ia32_punpcklbw128((c16)v, (c16)v);
}
INL u16x8 wide8(uint32_t x)
{
    i4 v = { (int32_t)x, 0, 0, 0 }, z = { 0, 0, 0, 0 };
    return (u16x8)__builtin_ia32_punpcklbw128((c16)v, (c16)z);
}
INL uint32_t pack8(u16x8 v) { return (uint32_t)((i4)__builtin_ia32_packuswb128((s8x)v, (s8x)v))[0]; }
INL uint32_t modulate(uint32_t t, i4 c)                        /* c: 0..255 in 8.16 */
{
    i4 h = c >> 9;                                             /* 0..32640 */
    u16x8 k = (u16x8)__builtin_ia32_packssdw128(h, h);
    u16x8 m = (u16x8)__builtin_ia32_pmulhuw128((s8x)dup8(t), (s8x)k);
    return pack8((m + 64) >> 7);
}
INL uint32_t colour(i4 c)
{
    i4 h = c >> 16;
    return pack8((u16x8)__builtin_ia32_packssdw128(h, h));
}
/* a + (b - a) * f / 256, f 0..256 */
INL u16x8 lerpw(u16x8 a, u16x8 b, uint32_t f)
{
    return (a * (uint16_t)(256 - f) + b * (uint16_t)f) >> 8;
}
INL uint32_t lerp8(uint32_t a, uint32_t b, uint32_t f) { return pack8(lerpw(wide8(a), wide8(b), f)); }
INL uint32_t bilerp(uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t fu, uint32_t fv)
{
    return pack8(lerpw(lerpw(wide8(a), wide8(b), fu), lerpw(wide8(c), wide8(d), fu), fv));
}
/* s over d by s's own alpha */
INL uint32_t over(uint32_t s, uint32_t d)
{
    uint32_t a = s >> 24;
    u16x8 v = wide8(s) * (uint16_t)a + wide8(d) * (uint16_t)(255 - a) + 128;
    return pack8((v + (v >> 8)) >> 8);
}
#else
INL uint32_t modulate(uint32_t t, i4 c)
{
    uint32_t r = 0;
    for (int k = 0; k < 4; k++) {
        uint32_t v = (uint32_t)(c[k] >> 8);
        r |= (((t >> (8 * k) & 255u) * (v + (v >> 8)) + 32768u) >> 16) << (8 * k);
    }
    return r;
}
INL uint32_t colour(i4 c)
{
    return (uint32_t)(c[0] >> 16) | (uint32_t)(c[1] >> 16) << 8 | (uint32_t)(c[2] >> 16) << 16 | (uint32_t)(c[3] >> 16) << 24;
}
INL uint32_t lerp8(uint32_t a, uint32_t b, uint32_t f)
{
    uint32_t g = 256 - f;
    uint32_t rb = ((a & 0xFF00FFu) * g + (b & 0xFF00FFu) * f) >> 8;
    uint32_t ag = (a >> 8 & 0xFF00FFu) * g + (b >> 8 & 0xFF00FFu) * f;
    return (rb & 0xFF00FFu) | (ag & 0xFF00FF00u);
}
INL uint32_t bilerp(uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t fu, uint32_t fv)
{
    return lerp8(lerp8(a, b, fu), lerp8(c, d, fu), fv);
}
INL uint32_t over(uint32_t s, uint32_t d)
{
    uint32_t a = s >> 24, b = 255 - a;
    uint32_t rb = (s & 0xFF00FFu) * a + (d & 0xFF00FFu) * b + 0x800080u;
    uint32_t g = (s >> 8 & 255u) * a + (d >> 8 & 255u) * b + 128u;
    rb = (rb + (rb >> 8 & 0xFF00FFu)) >> 8 & 0xFF00FFu;
    return rb | ((g + (g >> 8)) >> 8) << 8;
}
#endif

INL uint32_t fx(float f)                                       /* 16.16; wraps, as a repeating texture does */
{
#ifdef __x86_64__
    return (uint32_t)(int64_t)(f * 65536.0f);
#else
    int64_t i; __asm__("fistpll %0" : "=m"(i) : "t"(f * 65536.0f) : "st"); return (uint32_t)i;
#endif
}
INL i4 colfx(const float *a, float w)
{
    i4 c;
    for (int k = 0; k < 4; k++) c[k] = f2i(clampf(a[A_B + k] * w, 0, 255.0f) * 65536.0f);
    return c;
}
/* how much of the picture is left at distance d: 0..256 in 8.16 */
static int32_t fog_at(const rs_t *r, float d)
{
    float f;
    if (d < 0) d = -d;
    if (r->fog == GL_LINEAR) f = (r->fb - d) * r->fa;
    else if (r->fog == GL_EXP) f = exp2f_(-1.44269504f * r->fa * d);
    else { float k = r->fa * d; f = exp2f_(-1.44269504f * k * k); }
    return f2i(clampf(f, 0, 1) * 16777216.0f);
}
/* the mipmap for this spot: from how far one pixel moves in the texture */
static int level_at(const rs_t *r, float w, float s, float t)
{
    float tw = (float)r->tex->w, th = (float)r->tex->h;
    float ux = (r->ax[A_S] - s * r->wx) * w * tw, vx = (r->ax[A_T] - t * r->wx) * w * th;
    float uy = (r->ay[A_S] - s * r->wy) * w * tw, vy = (r->ay[A_T] - t * r->wy) * w * th;
    float a = ux * ux + vx * vx, b = uy * uy + vy * vy;
    union { float f; uint32_t u; } k;
    k.f = 2.0f * (a > b ? a : b);
    int e = (int)(k.u >> 23 & 255) - 127;                      /* log2, rounded down */
    if (k.f <= 1.0f) return -1;                                /* bigger than the texture */
    return e < 0 ? 0 : e >> 1;
}

INL int wrap(int i, int n, int mode)
{
    if (mode == GL_REPEAT) { if (!(n & (n - 1))) return i & (n - 1); i %= n; return i < 0 ? i + n : i; }
    if (mode == GL_MIRRORED_REPEAT) { int m = 2 * n; i %= m; if (i < 0) i += m; return i < n ? i : m - 1 - i; }
    return i < 0 ? 0 : i >= n ? n - 1 : i;
}

static uint32_t blend_factor(int f, int k, uint32_t s, uint32_t d)         /* 0..255 for channel k */
{
    switch (f) {
    case GL_ZERO:                return 0;
    case GL_ONE:                 return 255;
    case GL_SRC_COLOR:           return s >> (8 * k) & 255;
    case GL_ONE_MINUS_SRC_COLOR: return 255 - (s >> (8 * k) & 255);
    case GL_DST_COLOR:           return d >> (8 * k) & 255;
    case GL_ONE_MINUS_DST_COLOR: return 255 - (d >> (8 * k) & 255);
    case GL_SRC_ALPHA:           return s >> 24;
    case GL_ONE_MINUS_SRC_ALPHA: return 255 - (s >> 24);
    case GL_DST_ALPHA:           return 255;                   /* the window has none: it is opaque */
    case GL_ONE_MINUS_DST_ALPHA: return 0;
    case GL_SRC_ALPHA_SATURATE:  return 0;
    }
    return 255;
}
INL uint32_t div255(uint32_t v) { v += 128; return (v + (v >> 8)) >> 8; }
INL int compare(int f, uint32_t a, uint32_t b)
{
    switch (f) {
    case GL_NEVER: return 0;       case GL_LESS: return a < b;    case GL_EQUAL: return a == b;
    case GL_LEQUAL: return a <= b; case GL_GREATER: return a > b; case GL_NOTEQUAL: return a != b;
    case GL_GEQUAL: return a >= b;
    }
    return 1;
}
static uint8_t stencil_op(const hv_glctx *c, int op, uint8_t v)
{
    uint8_t n = v;
    switch (op) {
    case GL_ZERO: n = 0; break;
    case GL_REPLACE: n = (uint8_t)c->s.sref; break;
    case GL_INCR: n = v < 255 ? (uint8_t)(v + 1) : 255; break;
    case GL_DECR: n = v ? (uint8_t)(v - 1) : 0; break;
    case GL_INCR_WRAP: n = (uint8_t)(v + 1); break;
    case GL_DECR_WRAP: n = (uint8_t)(v - 1); break;
    case GL_INVERT: n = (uint8_t)~v; break;
    }
    return (uint8_t)((v & ~c->s.swmask) | (n & c->s.swmask));
}
INL uint32_t tex_env(const hv_glctx *c, const tex_t *t, uint32_t tx, i4 col)
{
    uint32_t f = colour(col), r = 0;
    if (c->s.envmode == GL_MODULATE) return modulate(tx, col);
    if (c->s.envmode == GL_REPLACE) return t->alpha ? tx : (tx & 0xFFFFFFu) | (f & 0xFF000000u);
    if (c->s.envmode == GL_DECAL) {
        uint32_t a = tx >> 24;
        return (lerp8(f, tx, a + (a >> 7)) & 0xFFFFFFu) | (f & 0xFF000000u);
    }
    uint32_t env = c->s.envrgba;
    for (int k = 0; k < 4; k++) {
        uint32_t a = f >> (8 * k) & 255, b = tx >> (8 * k) & 255, v;
        if (k == 3) v = div255(a * b);
        else if (c->s.envmode == GL_ADD) { v = a + b; if (v > 255) v = 255; }
        else v = div255(a * (255 - b) + (env >> (8 * k) & 255) * b);        /* GL_BLEND */
        r |= v << (8 * k);
    }
    return r;
}

/* Every question asked for every pixel. */
static uint32_t *shade_any(const hv_glctx *c, const rs_t *r, uint32_t *cb, uint32_t *zb, uint8_t *sb, uint32_t z, uint32_t src)
{
    const state_t *s = &c->s;
    int zok = !r->zt || compare(s->zfunc, z, *zb);
    if ((s->on & ON_ALPHA) && !compare(s->afunc, src >> 24, s->aref)) return cb;
    if (sb) {
        if (!compare(s->sfunc, (uint32_t)s->sref & s->smask, *sb & s->smask)) { *sb = stencil_op(c, s->sfail, *sb); return cb; }
        *sb = stencil_op(c, zok ? s->spass : s->szfail, *sb);
    }
    if (!zok) return cb;
    if (r->zw) *zb = z;
    uint32_t d = *cb, o = src;
    if (s->on & ON_BLEND) {
        o = 0;
        for (int k = 0; k < 3; k++) {
            uint32_t v = div255((src >> (8 * k) & 255) * blend_factor(s->bsrc, k, src, d) + (d >> (8 * k) & 255) * blend_factor(s->bdst, k, src, d));
            o |= (v > 255 ? 255 : v) << (8 * k);
        }
    }
    *cb = ((o & s->cmask) | (d & ~s->cmask)) & 0xFFFFFFu;
    return cb;
}

enum { M_OPAQUE, M_ALPHA, M_BLEND, M_ANY };
enum { T_NONE, T_NEAR, T_LIN, T_ANY };

INL void span_t(const hv_glctx *c, const rs_t *r, int y, int x, int n, const int TEX, const int COL, const int FOG, const int MODE)
{
    uint32_t *cb = r->cb + (intptr_t)y * r->cs + x, *zb = r->zb + (intptr_t)y * r->zs + x;
    uint8_t *sb = MODE == M_ANY && r->sb && (c->s.on & ON_STENCIL) ? r->sb + (intptr_t)y * r->zs + x : 0;
    float px = (float)x + 0.5f - r->ox, py = (float)y + 0.5f - r->oy;
    uint32_t z = (uint32_t)d2ll(r->z0 + px * r->zx + py * r->zy), dz = r->dz;
    const int zt = r->zt, zw = r->zw;
    const uint32_t zk = r->zk;
    i4 col = { r->flat[0], r->flat[1], r->flat[2], r->flat[3] }, dcol = { 0, 0, 0, 0 };
    uint32_t solid = TEX == T_NONE && !COL ? colour(col) : 0;

    if (TEX == T_NONE && !COL && !FOG && MODE == M_OPAQUE) {
        solid &= 0xFFFFFFu;
        for (; n > 0; n--, cb++, zb++, z += dz) {
            if (zt && z >= *zb + zk) continue;
            if (zw) *zb = z;
            *cb = solid;
        }
        return;
    }

    float iw = r->w0 + px * r->wx + py * r->wy, w = 1.0f / iw;
    float a[A_N];
    const int from = TEX ? A_S : COL ? A_B : A_FOG, to = FOG ? A_N : COL ? A_FOG : A_B;
    for (int k = from; k < to; k++) a[k] = r->a0[k] + px * r->ax[k] + py * r->ay[k];
    int32_t f = 0, df = 0;
    float s = 0, t = 0;
    if (TEX) { s = clampf(a[A_S] * w, r->slo, r->shi); t = clampf(a[A_T] * w, r->tlo, r->thi); }
    if (COL) col = colfx(a, w);
    if (FOG) f = fog_at(r, a[A_FOG] * w);

    while (n > 0) {
        int m = n > STEP ? STEP : n, e = n > STEP ? STEP : n - 1;           /* the last piece ends ON its last pixel */
        float fe = (float)e, w1 = w, s1 = s, t1 = t;
        i4 col1 = col;
        int32_t f1 = f;
        if (e) {
            iw += r->wx * fe; w1 = 1.0f / iw;
            for (int k = from; k < to; k++) a[k] += r->ax[k] * fe;
            if (TEX) { s1 = clampf(a[A_S] * w1, r->slo, r->shi); t1 = clampf(a[A_T] * w1, r->tlo, r->thi); }
            if (COL) { col1 = colfx(a, w1); dcol = e == STEP ? (col1 - col) >> 4 : (col1 - col) / e; }
            if (FOG) { f1 = fog_at(r, a[A_FOG] * w1); df = e == STEP ? (f1 - f) >> 4 : (f1 - f) / e; }
        }
        uint32_t u = 0, v = 0, du = 0, dv = 0, um = 0, vm = 0;
        const uint32_t *tp = 0;
        int ts = 0, lin = 0, tw = 0, th = 0;
        if (TEX) {
            int l = 0;
            lin = r->maglin;
            if (!r->sametex) {
                l = level_at(r, w, s, t);
                if (l < 0) l = 0;
                else { lin = r->minlin; if (!r->mips) l = 0; }
                if (l > r->tex->top) l = r->tex->top;
            }
            tp = r->tex->px[l]; tw = r->tex->lw[l]; th = r->tex->lh[l]; ts = r->tex->lws[l];
            um = (uint32_t)tw - 1; vm = (uint32_t)th - 1;
            u = fx(s * (float)tw); v = fx(t * (float)th);
            uint32_t u1 = fx(s1 * (float)tw), v1 = fx(t1 * (float)th);
            if (e == STEP) { du = (uint32_t)((int32_t)(u1 - u) >> 4); dv = (uint32_t)((int32_t)(v1 - v) >> 4); }
            else if (e) { du = (uint32_t)((int32_t)(u1 - u) / e); dv = (uint32_t)((int32_t)(v1 - v) / e); }
            if (lin) { u -= 32768; v -= 32768; }
        }
        const uint32_t fmask = lin ? 255 : 0;
        i4 cc = col;
        int32_t ff = f;
        for (int i = 0; i < m; i++, cb++, zb++, z += dz) {
            uint32_t src;
            if (MODE != M_ANY && zt && z >= *zb + zk) goto next;
            if (TEX == T_NEAR) src = modulate(tp[((v >> 16 & vm) << ts) + (u >> 16 & um)], cc);
            else if (TEX == T_LIN) {
                uint32_t iu = u >> 16 & um, iv = v >> 16 & vm;
                const uint32_t *r0 = tp + (iv << ts), *r1 = tp + (((iv + 1) & vm) << ts);
                uint32_t ju = (iu + 1) & um;
                src = modulate(bilerp(r0[iu], r0[ju], r1[iu], r1[ju], u >> 8 & fmask, v >> 8 & fmask), cc);
            } else if (TEX == T_ANY) {
                int iu = (int32_t)u >> 16, iv = (int32_t)v >> 16, ws = r->tex->ws, wt = r->tex->wt;
                const uint32_t *r0 = tp + wrap(iv, th, wt) * tw;
                uint32_t tx = r0[wrap(iu, tw, ws)];
                if (lin) {
                    const uint32_t *r1 = tp + wrap(iv + 1, th, wt) * tw;
                    int ju = wrap(iu + 1, tw, ws);
                    iu = wrap(iu, tw, ws);
                    tx = bilerp(tx, r0[ju], r1[iu], r1[ju], u >> 8 & 255, v >> 8 & 255);
                }
                src = tex_env(c, r->tex, tx, cc);
            } else src = COL ? colour(cc) : solid;
            if (MODE == M_ALPHA && src >> 24 < r->amin) goto next;
            if (FOG) src = (lerp8(r->fogc, src, (uint32_t)ff >> 16) & 0xFFFFFFu) | (src & 0xFF000000u);
            if (MODE == M_ANY) { shade_any(c, r, cb, zb, sb, z, src); goto next; }
            if (MODE == M_BLEND) {
                if (src >> 24 < r->amin) goto next;
                src = over(src, *cb);
            }
            if (zw) *zb = z;
            *cb = src & 0xFFFFFFu;
        next:
            if (TEX) { u += du; v += dv; }
            if (COL) cc += dcol;
            if (FOG) ff += df;
            if (MODE == M_ANY && sb) sb++;
        }
        n -= m;
        w = w1; s = s1; t = t1; col = col1; f = f1;
    }
}

typedef void (*span_fn)(const hv_glctx *c, const rs_t *r, int y, int x, int n);
#define SPAN(T, C, F, M) \
    static void span_##T##C##F##M(const hv_glctx *c, const rs_t *r, int y, int x, int n) { span_t(c, r, y, x, n, T, C, F, M); }
#define SPANS4(T, M) SPAN(T, 0, 0, M) SPAN(T, 1, 0, M) SPAN(T, 0, 1, M) SPAN(T, 1, 1, M)
#define SPANS(M) SPANS4(0, M) SPANS4(1, M) SPANS4(2, M)
SPANS(0) SPANS(1) SPANS(2)
SPANS4(0, 3) SPANS4(3, 3)
#define ROW(T, M) { { span_##T##0##0##M, span_##T##0##1##M }, { span_##T##1##0##M, span_##T##1##1##M } }
static const span_fn g_span[4][4][2][2] = {                    /* mode, texture, colour, fog */
    { ROW(0, 0), ROW(1, 0), ROW(2, 0) },
    { ROW(0, 1), ROW(1, 1), ROW(2, 1) },
    { ROW(0, 2), ROW(1, 2), ROW(2, 2) },
    { ROW(0, 3), ROW(3, 3), ROW(3, 3), ROW(3, 3) },
};

/* first pixel whose middle is at or past X (1/2^32 pixel) */
INL int first_px(int64_t X) { return (int)((X - ((int64_t)128 << 24) + (((int64_t)1 << 32) - 1)) >> 32); }

/* a, b, c in any order; the side they show was looked at already */
static void raster(hv_glctx *g, const sv_t *a, const sv_t *b, const sv_t *c, double zoff_units, double zoff_factor)
{
    rs_t *r = &g->r;
    const sv_t *t;
#define SWAP(p, q) if (q->y < p->y || (q->y == p->y && q->x < p->x)) { t = p; p = q; q = t; }
    SWAP(a, b) SWAP(b, c) SWAP(a, b)
#undef SWAP
    int64_t x10 = b->x - a->x, y10 = b->y - a->y, x20 = c->x - a->x, y20 = c->y - a->y;
    int64_t area = x10 * y20 - x20 * y10;                      /* > 0: b is right of the long side */
    if (!area) return;
    int ya = (a->y + 127) >> SUB, yb = (b->y + 127) >> SUB, yc = (c->y + 127) >> SUB;      /* first rows whose middle is below */
    if (ya < r->y0) ya = r->y0;
    if (yc > r->y1) yc = r->y1;
    if (ya >= yc) return;
    int xmin = a->x < b->x ? a->x : b->x, xmax = a->x > b->x ? a->x : b->x;
    if (c->x < xmin) xmin = c->x;
    if (c->x > xmax) xmax = c->x;
    if ((xmax + 127) >> SUB <= r->x0 || (xmin + 127) >> SUB >= r->x1) return;

    /* how everything changes, one pixel right and one down */
    double k = 256.0 / (double)area;
    double fx1 = (double)x10 * k, fy1 = (double)y10 * k, fx2 = (double)x20 * k, fy2 = (double)y20 * k;
    double zz0 = a->z, z1 = b->z - a->z, z2 = c->z - a->z;
    r->zx = z1 * fy2 - z2 * fy1; r->zy = z2 * fx1 - z1 * fx2;
    if (r->zx > 1e18 || r->zx < -1e18 || r->zy > 1e18 || r->zy < -1e18) return;            /* a sliver seen from its side */
    if (zoff_units != 0 || zoff_factor != 0) {
        double mx = r->zx < 0 ? -r->zx : r->zx, my = r->zy < 0 ? -r->zy : r->zy;
        zz0 += zoff_units * 64.0 + zoff_factor * (mx > my ? mx : my);
        /* pulled out of range it would wrap: keep all three corners inside */
        double lo = zz0 + (z1 < z2 ? (z1 < 0 ? z1 : 0) : (z2 < 0 ? z2 : 0)), hi = zz0 + (z1 > z2 ? (z1 > 0 ? z1 : 0) : (z2 > 0 ? z2 : 0));
        if (lo < 0) zz0 -= lo; else if (hi > ZBASE * 2 + ZMAX) zz0 -= hi - (ZBASE * 2 + ZMAX);
    }
    r->z0 = zz0;
    r->dz = (uint32_t)d2ll(r->zx);
    r->ox = (float)a->x * (1.0f / 256); r->oy = (float)a->y * (1.0f / 256);
    float f1 = (float)fy2, f2 = (float)fy1, g1 = (float)fx1, g2 = (float)fx2;
#define PLANE(v0, vx, vy, A, B, C) { float d1 = (B) - (A), d2 = (C) - (A); v0 = (A); vx = d1 * f1 - d2 * f2; vy = d2 * g1 - d1 * g2; }
    int tex = g->span_tex, col = g->span_col, fog = r->fog != 0;
    if (tex | col | fog) {
        PLANE(r->w0, r->wx, r->wy, a->iw, b->iw, c->iw)
        if (tex) {
            PLANE(r->a0[A_S], r->ax[A_S], r->ay[A_S], a->a[A_S], b->a[A_S], c->a[A_S])
            PLANE(r->a0[A_T], r->ax[A_T], r->ay[A_T], a->a[A_T], b->a[A_T], c->a[A_T])
            float s0 = a->a[A_S] / a->iw, s1 = b->a[A_S] / b->iw, s2 = c->a[A_S] / c->iw;
            float t0 = a->a[A_T] / a->iw, t1 = b->a[A_T] / b->iw, t2 = c->a[A_T] / c->iw;
            r->slo = s0 < s1 ? s0 : s1; r->shi = s0 > s1 ? s0 : s1;
            if (s2 < r->slo) r->slo = s2;
            if (s2 > r->shi) r->shi = s2;
            r->tlo = t0 < t1 ? t0 : t1; r->thi = t0 > t1 ? t0 : t1;
            if (t2 < r->tlo) r->tlo = t2;
            if (t2 > r->thi) r->thi = t2;
            /* a corner at s = 1 means "up to 1": never the next tile's first texel */
            float es = r->tex->eps, et = r->tex->ept;
            if (r->shi - r->slo > 2 * es) r->shi -= es;
            if (r->thi - r->tlo > 2 * et) r->thi -= et;
        }
        if (col) for (int i = A_B; i <= A_A; i++) PLANE(r->a0[i], r->ax[i], r->ay[i], a->a[i], b->a[i], c->a[i])
        if (fog) PLANE(r->a0[A_FOG], r->ax[A_FOG], r->ay[A_FOG], a->a[A_FOG], b->a[A_FOG], c->a[A_FOG])
    }
#undef PLANE
    span_fn span = g_span[g->span_mode][tex][col][fog];

    /* the long side, and the two short ones */
    int64_t gl = (x20 * ((int64_t)1 << 24)) / y20;
#define AT(v, grad, row) ((int64_t)(v)->x * ((int64_t)1 << 24) + ((int64_t)((row) * 256 + 128) - (v)->y) * (grad))
    int64_t XL = AT(a, gl, ya);
    for (int part = 0; part < 2; part++) {
        const sv_t *p = part ? b : a, *q = part ? c : b;
        int from = part ? (yb > ya ? yb : ya) : ya, to = part ? yc : (yb < yc ? yb : yc);
        if (from >= to || q->y == p->y) continue;
        int64_t gs = ((int64_t)(q->x - p->x) * ((int64_t)1 << 24)) / (q->y - p->y), XS = AT(p, gs, from);
        for (int y = from; y < to; y++, XL += gl * 256, XS += gs * 256) {
            int x0 = first_px(area > 0 ? XL : XS), x1 = first_px(area > 0 ? XS : XL);
            if (x0 < r->x0) x0 = r->x0;
            if (x1 > r->x1) x1 = r->x1;
            if (x0 < x1) span(g, r, y, x0, x1 - x0);
        }
    }
#undef AT
}

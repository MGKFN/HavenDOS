/* shell/glgate.inc -- 3D for the App Library's apps in ring 3: the kernel's
   side. Part of shell/nativeapp.c, through shell/appgate.inc, and of
   tests/test_glgate.c, which feeds it nonsense on a PC.

   The app's side (ring3/glapp.c) writes the app's gl... calls down;
   ring3/glwire.h says how. gl_drain() copies them in and does them, through
   the same table of functions an app in ring 0 has (kernel/gl.c), with the
   renderer's memory, the depth buffer and the textures all in the kernel.
   So other processor cores can draw for it as they do for any app: nothing
   that kernel/gl.c gets to see lies in the app's memory.

   THE RULES HERE, besides appgate.inc's
   - kernel/gl.c trusts who calls it: a pointer is good, an array is as long
     as the corners asked for. So every pointer it gets from here is to a
     copy, and the size of that copy is checked against what it will read.
   - An array outside a buffer is only there during the draw that uses it.
     At all other times its pointer in kernel/gl.c is 0 (pointers()).
   - A number in a buffer is an offset, and kernel/gl.c checks it, but ONLY
     while a buffer is bound. g3_t.bind and .ibind say if one is, and
     when binding failed they are 0 (bind()).
   - kernel/gl.c may put drawing off (late()). It is finished before anyone
     else can look, and before another task has its turn: gl_finish().
   - The picture is the window's own pixels, looked up again at each drain
     because the window may have changed, or a picture of the kernel's that
     gl_show() copies to where the app has its own. */

#include "../ring3/glwire.h"

typedef struct {
    uint32_t    bind, ibind;                     /* the buffers bound, 0: none */
    GLenum      err;                             /* found here and not by kernel/gl.c */
    glw_store_t unpack, pack;
    enum { TO_NONE, TO_WINDOW, TO_APP } to;
    uint32_t   *px;                              /* where kernel/gl.c draws */
    uintptr_t   at;                              /* TO_APP: where the app has its picture, */
    int32_t     w, h, stride, dirty;             /* and it is behind */
    int         late;                            /* the app asks when it wants to see it */
} g3_t;
typedef struct {
    int       on;                                /* the app has its table */
    int       cur;                               /* the context of the next call, from 1 */
    uint32_t *w;                                 /* the calls, copied in */
    uint32_t  t0, turn;                          /* since when it has been at them, and the last look: gl_long() */
    g3_t      c[GLW_CTX];
} gate3_t;

/* One call's words, read one after the other. */
typedef struct { struct uproc *p; const glw_word_t *w, *end; } rd_t;
static uint32_t rd(rd_t *r)
{
    if (r->w == r->end) user_bad(r->p, GLSTATE_AT);          /* no app's side writes that */
    return r->w++->u;
}
static uintptr_t rd_at(rd_t *r) { uint64_t lo = rd(r), hi = rd(r); return (uintptr_t)(lo | hi << 32); }
static const glw_word_t *rd_n(rd_t *r, uint32_t n)
{
    const glw_word_t *w = r->w;
    if ((uint32_t)(r->end - w) < n) user_bad(r->p, GLSTATE_AT);
    r->w += n;
    return w;
}

typedef struct { const uint8_t *p; uint32_t n; void *own; } blob_t;
/* 0: no memory. p is 0 when the app gave no data. */
static int rd_blob(rd_t *r, blob_t *b)
{
    uint32_t kind = rd(r), n = rd(r);
    uintptr_t at = rd_at(r);
    b->p = 0; b->n = n; b->own = 0;
    if (kind == GLW_NULL) { b->n = 0; return 1; }
    if (n > GLW_BLOB) user_bad(r->p, GLSTATE_AT);
    if (kind == GLW_HERE) { b->p = (const uint8_t *)rd_n(r, (n + 3) / 4); return 1; }
    room(r->p, at, n, 0);
    if (!gl_room(n) || !(b->own = a_alloc(n + 1u))) return 0;
    in(r->p, b->own, at, n);
    b->p = (const uint8_t *)b->own;
    return 1;
}

static void wrong(g3_t *k, GLenum e) { if (!k->err) k->err = e; }
static void answer(struct uproc *p, const void *v, uint32_t n) { out(p, GLSTATE_AT + __builtin_offsetof(glw_state_t, ans), v, n); }

/* ── buffers and arrays ───────────────────────────────────────────── */

/* kernel/gl.c makes a buffer when it is first bound, and leaves the old one
   bound when there is no memory. Only the error tells. */
static void bind(const haven_gl_t *G, hv_glctx *c, g3_t *k, uint32_t target, uint32_t id)
{
    if (target != GL_ARRAY_BUFFER && target != GL_ELEMENT_ARRAY_BUFFER) { wrong(k, GL_INVALID_ENUM); return; }
    GLenum e = G->GetError(c);
    if (e) wrong(k, e);
    if (id && !gl_room(0)) { wrong(k, GL_OUT_OF_MEMORY); id = 0; }
    G->BindBuffer(c, target, id);
    if (id && (e = G->GetError(c))) { wrong(k, e); G->BindBuffer(c, target, 0); id = 0; }
    if (target == GL_ARRAY_BUFFER) k->bind = id; else k->ibind = id;
}

typedef struct { int32_t size, stride; uint32_t type, which; const uint8_t *p; } g3arr_t;
static const uint32_t g3_which[4] = { GL_VERTEX_ARRAY, GL_NORMAL_ARRAY, GL_COLOR_ARRAY, GL_TEXTURE_COORD_ARRAY };
static void pointers(const haven_gl_t *G, hv_glctx *c, const g3_t *k, const g3arr_t *a, int n, int there)
{
    if (!n) return;
    if (k->bind) G->BindBuffer(c, GL_ARRAY_BUFFER, 0);
    for (int i = 0; i < n; i++) G->ArrayPointer(c, a[i].which, a[i].size, a[i].type, a[i].stride, there ? a[i].p : 0);
    if (k->bind) G->BindBuffer(c, GL_ARRAY_BUFFER, k->bind);
}
static void g3_draw(const haven_gl_t *G, hv_glctx *c, g3_t *k, rd_t *r)
{
    uint32_t how = rd(r), mode = rd(r);
    int32_t  first = (int32_t)rd(r), n = (int32_t)rd(r);
    uint32_t type = rd(r), off = rd(r), mask = rd(r), lo = rd(r), ng = rd(r), is = (uint32_t)glw_index(type), at[4];
    int elements = how == GLW_ELEMENTS || how == GLW_ELEMENTS_BUF, na = 0, got = 1;
    g3arr_t a[4]; uint32_t group[4];
    blob_t ix = { 0, 0, 0 }, g[4] = { { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } };

    if (how > GLW_ELEMENT || (how == GLW_ELEMENT && n != 1) || n < 0 || n > GLW_COUNT || (!elements && first < 0) || (elements && !is) || mask > 15 || ng > 4 ||
        (how == GLW_ELEMENTS_BUF && mask)) user_bad(r->p, GLSTATE_AT);
    for (uint32_t i = 0; i < 4; i++) {
        if (!(mask >> i & 1)) continue;
        a[na].which = g3_which[i];
        a[na].size = (int32_t)rd(r); a[na].type = rd(r); a[na].stride = (int32_t)rd(r); group[na] = rd(r); at[na] = rd(r);
        if (a[na].size < 1 || a[na].size > 4 || !glw_type(a[na].type) || a[na].stride < 1 || group[na] >= ng) user_bad(r->p, GLSTATE_AT);
        na++;
    }
    if (how == GLW_ELEMENTS) {
        got = rd_blob(r, &ix);
        if (got && (!ix.p || ix.n < (uint32_t)n * is)) user_bad(r->p, GLSTATE_AT);
    }
    for (uint32_t i = 0; got && i < ng; i++) got = rd_blob(r, &g[i]);
    if (!got) wrong(k, GL_OUT_OF_MEMORY);
    else if (how == GLW_ELEMENTS_BUF && !k->ibind) wrong(k, GL_INVALID_OPERATION);
    else {
        /* the entries that are there in all of them: lo to hi */
        int64_t hi = 0x7FFFFFFF;
        int good = 1;
        for (int i = 0; i < na; i++) {
            const blob_t *b = &g[group[i]];
            uint64_t end = (uint64_t)at[i] + (uint32_t)(a[i].size * glw_type(a[i].type));
            if (!b->p || end > b->n) { good = 0; break; }
            int64_t h = (int64_t)lo + (int64_t)((b->n - end) / (uint32_t)a[i].stride);
            if (h < hi) hi = h;
            a[i].p = (const uint8_t *)((uintptr_t)b->p + at[i] - (uintptr_t)lo * (uintptr_t)a[i].stride);
        }
        if (good && na && n) {
            if (!elements) good = (uint32_t)first >= lo && (int64_t)first + n - 1 <= hi;
#define WITHIN(T) { const T *q = (const T *)(const void *)ix.p; for (int32_t i = 0; good && i < n; i++) good = q[i] >= lo && (int64_t)q[i] <= hi; }
            else if (is == 1) WITHIN(uint8_t) else if (is == 2) WITHIN(uint16_t) else WITHIN(uint32_t)
        }
        if (!good) user_bad(r->p, GLSTATE_AT);
        pointers(G, c, k, a, na, 1);
        if (how == GLW_ARRAYS) G->DrawArrays(c, mode, first, n);
        else if (how == GLW_ELEMENT) G->ArrayElement(c, first);
        else if (how == GLW_ELEMENTS_BUF) G->DrawElements(c, mode, n, type, (const void *)(uintptr_t)off);
        else {
            if (k->ibind) G->BindBuffer(c, GL_ELEMENT_ARRAY_BUFFER, 0);
            G->DrawElements(c, mode, n, type, ix.p);
            if (k->ibind) G->BindBuffer(c, GL_ELEMENT_ARRAY_BUFFER, k->ibind);
        }
        pointers(G, c, k, a, na, 0);
    }
    for (uint32_t i = 0; i < ng; i++) a_free(g[i].own);
    a_free(ix.own);
}

/* ── the picture ──────────────────────────────────────────────────── */

static void no_target(const haven_gl_t *G, hv_glctx *c, g3_t *k)
{
    G->target(c, 0, 0, 0, 0);
    if (k->to == TO_APP) a_free(k->px);
    k->to = TO_NONE; k->px = 0; k->dirty = 0;
}
static int32_t g3_target(const haven_gl_t *G, struct uproc *p, hv_glctx *c, g3_t *k, uintptr_t at, int32_t w, int32_t h, int32_t stride)
{
    int32_t cw = 0, ch = 0;
    if (!at || w <= 0 || h <= 0 || w > 4096 || h > 4096 || stride < w || stride > 65536) { no_target(G, c, k); return 0; }
    uint32_t *cv = a_canvas(&cw, &ch);
    if (cv && cw == w && ch == h && stride == w && user_canvas(p, cv, (uint32_t)w * (uint32_t)h * 4u) == at) {
        if (k->to == TO_APP) no_target(G, c, k);
        k->to = TO_WINDOW; k->px = cv;
    } else {
        room(p, at, ((uintptr_t)(h - 1) * (uintptr_t)stride + (uintptr_t)w) * 4u, 1);
        if (k->to != TO_APP || k->w != w || k->h != h || k->at != at || k->stride != stride) {
            no_target(G, c, k);
            if (!gl_room((uint32_t)w * (uint32_t)h * 4u) || !(k->px = (uint32_t *)a_alloc((uint32_t)w * (uint32_t)h * 4u))) return 0;
            k->to = TO_APP; k->at = at; k->stride = stride;
            for (int32_t y = 0; y < h; y++) in(p, k->px + (uintptr_t)y * (uintptr_t)w, at + (uintptr_t)y * (uintptr_t)stride * 4u, (uintptr_t)w * 4u);
        }
    }
    k->w = w; k->h = h;
    if (gl_room((uint32_t)w * (uint32_t)h * 5u) && G->target(c, k->px, w, h, w)) return 1;
    no_target(G, c, k);
    return 0;
}
/* The app's own picture, brought up to date. */
static void g3_copy(struct uproc *p, g3_t *k)
{
    if (k->to != TO_APP || !k->dirty) return;
    k->dirty = 0;
    if (!gl_there(p, k->at, ((uintptr_t)(k->h - 1) * (uintptr_t)k->stride + (uintptr_t)k->w) * 4u)) return;       /* it gave that memory back */
    for (int32_t y = 0; y < k->h; y++)
        out(p, k->at + (uintptr_t)y * (uintptr_t)k->stride * 4u, k->px + (uintptr_t)y * (uintptr_t)k->w, (uintptr_t)k->w * 4u);
}
/* Everything drawn, and where the app can see it. */
static void gl_finish(struct uproc *p, gate3_t *g)
{
    inst_t *m = me();
    for (int i = 0; g->on && i < GLW_CTX; i++) {
        if (!m->gl[i]) continue;
        gl3d_table()->finish(m->gl[i]);
        if (!g->c[i].late) g3_copy(p, &g->c[i]);
    }
}
/* The picture, stretched: to the window, or to where the app says. */
static void g3_show(const haven_gl_t *G, struct uproc *p, hv_glctx *c, g3_t *k, uintptr_t at, int32_t w, int32_t h, int32_t stride)
{
    int32_t cw = 0, ch = 0;
    if (k->to == TO_NONE || !at || w <= 0 || h <= 0 || w > 4096 || h > 4096 || stride < w || stride > 65536) return;
    uint32_t *cv = a_canvas(&cw, &ch);
    if (cv && cw == w && ch == h && stride == w && user_canvas(p, cv, (uint32_t)w * (uint32_t)h * 4u) == at) { G->show(c, cv, w, h, w); return; }
    room(p, at, ((uintptr_t)(h - 1) * (uintptr_t)stride + (uintptr_t)w) * 4u, 1);
    uint32_t *b = gl_room((uint32_t)w * (uint32_t)h * 4u) ? (uint32_t *)a_alloc((uint32_t)w * (uint32_t)h * 4u) : 0;
    if (!b) { wrong(k, GL_OUT_OF_MEMORY); return; }
    G->show(c, b, w, h, w);
    for (int32_t y = 0; y < h; y++) out(p, at + (uintptr_t)y * (uintptr_t)stride * 4u, b + (uintptr_t)y * (uintptr_t)w, (uintptr_t)w * 4u);
    a_free(b);
}
static void g3_read(const haven_gl_t *G, struct uproc *p, hv_glctx *c, g3_t *k, rd_t *r)
{
    const glw_word_t *w = rd_n(r, 6);
    uintptr_t at = rd_at(r);
    int one = w[4].u == GL_DEPTH_COMPONENT && w[5].u == GL_FLOAT ? 4 : w[5].u == GL_UNSIGNED_BYTE ? glw_pixel(w[4].u, w[5].u) : 0;
    if (one < 3) { wrong(k, GL_INVALID_ENUM); return; }
    if (w[2].i < 0 || w[3].i < 0) { wrong(k, GL_INVALID_VALUE); return; }
    if (k->to == TO_NONE) { wrong(k, GL_INVALID_OPERATION); return; }
    uint32_t n = glw_image(&k->pack, w[2].i, w[3].i, one);
    if (!n) return;
    void *b = 0;
    if (n <= GLW_BLOB) { room(p, at, n, 1); if (gl_room(n)) b = a_alloc(n); }
    if (!b) { wrong(k, GL_OUT_OF_MEMORY); return; }
    in(p, b, at, n);                             /* what it leaves alone stays as it was */
    G->ReadPixels(c, w[0].i, w[1].i, w[2].i, w[3].i, w[4].u, w[5].u, b);
    out(p, at, b, n);
    a_free(b);
}

/* ── one call ─────────────────────────────────────────────────────── */

static void g3_call(struct uproc *p, gate3_t *g, uint32_t nr, rd_t *r)
{
    const haven_gl_t *G = gl3d_table();
    inst_t *m = me();
    uint32_t v = 0;
    blob_t b;

    if (nr == GLW_CREATE) {
        for (int i = 0; i < GLW_CTX && !v; i++) {
            if (m->gl[i]) continue;
            if (!gl_room(0) || !(m->gl[i] = G->create())) break;
            memset(&g->c[i], 0, sizeof g->c[i]);
            g->c[i].unpack.align = g->c[i].pack.align = 4;
            G->late(m->gl[i], 1);
            gl3d_watch(m->gl[i], gl_long, p);
            v = (uint32_t)i + 1;
        }
        answer(p, &v, 4);
        return;
    }
    if (nr == GLW_CONTEXT) { g->cur = (int)rd(r); return; }
    if (g->cur < 1 || g->cur > GLW_CTX || !m->gl[g->cur - 1]) user_bad(p, GLSTATE_AT);
    hv_glctx *c = m->gl[g->cur - 1];
    g3_t *k = &g->c[g->cur - 1];
    k->dirty = 1;

    switch (nr) {
#define PLAIN(name, n, params, enc, dec)  case GLW_##name: { const glw_word_t *w = rd_n(r, n); G->name(c, GLW_P dec); break; }
#define PLAIN0(name)                      case GLW_##name: G->name(c); break;
    GLW_PLAIN(PLAIN)
    GLW_PLAIN0(PLAIN0)
#undef PLAIN
#undef PLAIN0
    case GLW_ERR:         wrong(k, rd(r)); break;
    case GLW_LoadMatrixf: G->LoadMatrixf(c, &rd_n(r, 16)->f); break;
    case GLW_MultMatrixf: G->MultMatrixf(c, &rd_n(r, 16)->f); break;
#define PARAMS(name, ...) case GLW_##name: { const glw_word_t *w = rd_n(r, 6); G->name(c, __VA_ARGS__, &w[2].f); break; }
    PARAMS(Lightfv, w[0].u, w[1].u)
    PARAMS(LightModelfv, w[1].u)
    PARAMS(Materialfv, w[0].u, w[1].u)
    PARAMS(Fogfv, w[1].u)
    PARAMS(TexEnvfv, w[0].u, w[1].u)
    PARAMS(TexGenfv, w[0].u, w[1].u)
#undef PARAMS

    case GLW_ArrayPointer: { const glw_word_t *w = rd_n(r, 5); G->ArrayPointer(c, w[0].u, w[1].i, w[2].u, w[3].i, k->bind ? (const void *)(uintptr_t)w[4].u : 0); break; }
    case GLW_ClientState:  { const glw_word_t *w = rd_n(r, 2); if (w[1].u) G->EnableClientState(c, w[0].u); else G->DisableClientState(c, w[0].u); break; }
    case GLW_BindBuffer:   { const glw_word_t *w = rd_n(r, 2); bind(G, c, k, w[0].u, w[1].u); break; }
    case GLW_DeleteBuffers: case GLW_DeleteTextures: {
        uint32_t n = (uint32_t)(r->end - r->w);
        const GLuint *ids = &rd_n(r, n)->u;
        if (nr == GLW_DeleteTextures) { G->DeleteTextures(c, (GLsizei)n, ids); break; }
        G->DeleteBuffers(c, (GLsizei)n, ids);
        for (uint32_t i = 0; i < n; i++) { if (k->bind == ids[i]) k->bind = 0; if (k->ibind == ids[i]) k->ibind = 0; }
        break; }
    case GLW_BufferData: {
        uint32_t target = rd(r), usage = rd(r); int32_t n = (int32_t)rd(r);
        int got = rd_blob(r, &b);
        if (b.p && b.n != (uint32_t)n) user_bad(p, GLSTATE_AT);
        if (!got || n > (int32_t)GLW_BLOB || (n > 0 && !gl_room((uint32_t)n))) wrong(k, GL_OUT_OF_MEMORY);
        else G->BufferData(c, target, n, b.p, usage);
        a_free(b.own);
        break; }
    case GLW_BufferSubData: {
        uint32_t target = rd(r); int32_t at = (int32_t)rd(r);
        if (!rd_blob(r, &b)) wrong(k, GL_OUT_OF_MEMORY);
        else if (b.p) G->BufferSubData(c, target, at, (GLsizeiptr)b.n, b.p);
        a_free(b.own);
        break; }
    case GLW_DRAW: g3_draw(G, c, k, r); break;
    case GLW_LATE: k->late = rd(r) != 0; break;
    case GLW_FINISH: G->finish(c); g3_copy(p, k); break;
    case GLW_SHOW: {
        uintptr_t at = rd_at(r);
        const glw_word_t *w = rd_n(r, 3);
        g3_show(G, p, c, k, at, w[0].i, w[1].i, w[2].i);
        break; }

    case GLW_PixelStorei: { const glw_word_t *w = rd_n(r, 2); glw_store(&k->unpack, &k->pack, w[0].u, w[1].i); G->PixelStorei(c, w[0].u, w[1].i); break; }
    case GLW_TexImage2D: case GLW_TexSubImage2D: {
        const glw_word_t *w = rd_n(r, 8);
        int sub = nr == GLW_TexSubImage2D, got = rd_blob(r, &b);
        int32_t iw = w[sub ? 4 : 3].i, ih = w[sub ? 5 : 4].i;
        int one = glw_pixel(w[6].u, w[7].u);
        uint32_t need = glw_image(&k->unpack, iw, ih, one);
        if (!one) wrong(k, GL_INVALID_ENUM);
        else if (!got || need > GLW_BLOB || (!sub && iw > 0 && ih > 0 && iw <= 4096 && ih <= 4096 && !gl_room((uint32_t)iw * (uint32_t)ih * 4u))) wrong(k, GL_OUT_OF_MEMORY);
        else if (b.p && b.n < need) user_bad(p, GLSTATE_AT);
        else if (sub) G->TexSubImage2D(c, w[0].u, w[1].i, w[2].i, w[3].i, iw, ih, w[6].u, w[7].u, b.p);
        else G->TexImage2D(c, w[0].u, w[1].i, w[2].i, iw, ih, w[5].i, w[6].u, w[7].u, b.p);
        a_free(b.own);
        break; }

    /* with an answer */
    case GLW_DESTROY:
        no_target(G, c, k);
        G->destroy(c); m->gl[g->cur - 1] = 0;
        break;
    case GLW_TARGET: {
        uintptr_t at = rd_at(r);
        const glw_word_t *w = rd_n(r, 3);
        v = (uint32_t)g3_target(G, p, c, k, at, w[0].i, w[1].i, w[2].i);
        answer(p, &v, 4);
        break; }
    case GLW_GetError:  v = G->GetError(c); if (k->err) { v = k->err; k->err = 0; } answer(p, &v, 4); break;
    case GLW_IsEnabled: v = G->IsEnabled(c, rd(r)); answer(p, &v, 4); break;
    case GLW_IsTexture: v = G->IsTexture(c, rd(r)); answer(p, &v, 4); break;
    case GLW_IsList:    v = G->IsList(c, rd(r)); answer(p, &v, 4); break;
    case GLW_GenLists:  v = G->GenLists(c, (GLsizei)rd(r)); answer(p, &v, 4); break;
    case GLW_GenBuffers: case GLW_GenTextures: {
        GLuint ids[GLW_IDS]; uint32_t n = rd(r);
        if (n < 1 || n > GLW_IDS) user_bad(p, GLSTATE_AT);
        if (nr == GLW_GenBuffers) G->GenBuffers(c, (GLsizei)n, ids); else G->GenTextures(c, (GLsizei)n, ids);
        answer(p, ids, 4);                       /* they follow one another */
        break; }
    case GLW_GetFloatv: { float f[16]; memset(f, 0, sizeof f); G->GetFloatv(c, rd(r), f); answer(p, f, sizeof f); break; }
    case GLW_GetString: {
        uint32_t what = rd(r);
        const char *s = (const char *)G->GetString(c, what);
        uint32_t n = (uint32_t)strlen(s) + 1u;
        v = what == GL_VENDOR ? 0 : what == GL_RENDERER ? 1 : what == GL_VERSION ? 2 : 3;
        if (n <= 256) out(p, GLSTATE_AT + __builtin_offsetof(glw_state_t, str) + v * 256u, s, n);
        answer(p, &v, 4);
        break; }
    case GLW_ReadPixels: g3_read(G, p, c, k, r); break;
    default: user_bad(p, GLSTATE_AT);
    }
}

/* The window's pixels may be others by now, or gone. 1: they are. */
static int gl_moved(gate3_t *g)
{
    inst_t *m = me();
    int moved = 0;
    for (int i = 0; i < GLW_CTX; i++) {
        int32_t w = 0, h = 0;
        g3_t *k = &g->c[i];
        if (!m->gl[i] || k->to != TO_WINDOW || (a_canvas(&w, &h) == k->px && w == k->w && h == k->h)) continue;
        no_target(gl3d_table(), m->gl[i], k);
        moved = 1;
    }
    return moved;
}

/* All that the app has written down. */
static void gl_drain(struct uproc *p, gate3_t *g)
{
    uint32_t n = 0, zero = 0;
    if (!g->on) return;
    g->t0 = boot_ms();
    gl_moved(g);
    in(p, &n, GLSTATE_AT + __builtin_offsetof(glw_state_t, n), 4);
    if (!n) return;
    if (n > GLW_WORDS) user_bad(p, GLSTATE_AT);
    in(p, g->w, GLSTATE_AT + __builtin_offsetof(glw_state_t, w), n * 4u);
    out(p, GLSTATE_AT + __builtin_offsetof(glw_state_t, n), &zero, 4);
    for (uint32_t i = 0; i < n;) {
        uint32_t nr = g->w[i] & 0xFFFFu, k = g->w[i] >> 16;
        rd_t r = { p, (const glw_word_t *)(const void *)&g->w[i + 1], 0 };
        if (k > n - i - 1) user_bad(p, GLSTATE_AT);
        r.end = r.w + k;
        g3_call(p, g, nr, &r);
        i += k + 1;
    }
}

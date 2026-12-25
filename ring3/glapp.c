/* ring3/glapp.c -- the app's side of 3D in ring 3.

   This is not part of the kernel. It is a small program of its own, linked
   for GLAPP_AT (ring3/glapp.ld) and carried in the kernel as bytes. An app
   in ring 3 that asks for 3D gets it in its memory, read and run only, and
   its table of 3D functions is this file's. ring3/glwire.h says what it
   does and why.

   It runs with the app's rights and its state lies where the app can write,
   so nothing in the kernel may rely on it: a mistake here, or an app that
   scribbles over it, hurts that app only. */
#include "glwire.h"

#ifdef GL_HOSTED                                 /* tests/test_glgate.c */
extern glw_state_t glw_test_state;
extern void glw_test_flush(void);
#define S (&glw_test_state)
#define hand_over glw_test_flush
#include <string.h>
#else
#define S ((glw_state_t *)GLSTATE_AT)
void hand_over(void);
__asm__(".text\nhand_over:\n   mov $" GLW_SYS_ASM ", %eax\n   int $0x80\n   ret\n");
void *memcpy(void *d, const void *s, size_t n)
{
    void *r = d;
    __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n) :: "memory");
    return r;
}
#define memcpy __builtin_memcpy                  /* a few bytes: without the call */
#endif

typedef hv_glctx C;
#define INLINE static inline __attribute__((always_inline))
#define X(c) (&S->ctx[((uintptr_t)(c) - 1) % GLW_CTX])

/* Room for a call with n words; where they go. */
INLINE uint32_t *put(C *c, uint32_t nr, uint32_t n)
{
    int32_t k = (int32_t)(uintptr_t)c;
    if (__builtin_expect(S->n + n + 3 > GLW_WORDS, 0)) hand_over();
    uint32_t *w = S->w + S->n;
    S->n += n + 1;
    if (__builtin_expect(S->cur != k, 0)) {
        S->cur = k; S->n += 2;
        *w++ = GLW_CONTEXT | 1u << 16; *w++ = (uint32_t)k;
    }
    *w = nr | n << 16;
    return w + 1;
}
#define ASK(c, nr, n) uint32_t *w = put(c, nr, n)

#define PLAIN(name, n, params, enc, dec) \
static void f_##name(C *c, GLW_P params) \
{ \
    const glw_word_t v_[] = { GLW_P enc }; \
    _Static_assert(sizeof v_ == (n) * 4, #name); \
    uint32_t *w_ = put(c, GLW_##name, n); \
    for (int i_ = 0; i_ < (n); i_++) w_[i_] = v_[i_].u; \
}
#define PLAIN0(name) static void f_##name(C *c) { put(c, GLW_##name, 0); }
GLW_PLAIN(PLAIN)
GLW_PLAIN0(PLAIN0)

static void wrong(C *c, GLenum e) { ASK(c, GLW_ERR, 1); w[0] = e; }

/* A blob's four words, and its bytes when they travel along. */
INLINE uint32_t blob_words(uint32_t kind, uint32_t n) { return 4 + (kind == GLW_HERE ? (n + 3) / 4 : 0); }
static uint32_t *blob(uint32_t *w, uint32_t kind, const void *p, uint32_t n)
{
    w[0] = kind; w[1] = n; w[2] = (uint32_t)(uintptr_t)p; w[3] = (uint32_t)((uint64_t)(uintptr_t)p >> 32);
    if (kind == GLW_HERE) memcpy(w + 4, p, n);
    return w + blob_words(kind, n);
}

/* ── numbers behind a pointer ─────────────────────────────────────── */

static void f_LoadMatrixf(C *c, const GLfloat *m) { ASK(c, GLW_LoadMatrixf, 16); memcpy(w, m, 64); }
static void f_MultMatrixf(C *c, const GLfloat *m) { ASK(c, GLW_MultMatrixf, 16); memcpy(w, m, 64); }
static void params(C *c, uint32_t nr, uint32_t a, uint32_t what, const GLfloat *v)
{
    ASK(c, nr, 6);
    const uint32_t *u = (const uint32_t *)(const void *)v;
    int n = glw_params(what);
    w[0] = a; w[1] = what;
    for (int i = 0; i < 4; i++) w[2 + i] = i < n ? u[i] : 0;
}
static void f_Lightfv(C *c, GLenum l, GLenum what, const GLfloat *v)       { params(c, GLW_Lightfv, l, what, v); }
static void f_LightModelfv(C *c, GLenum what, const GLfloat *v)            { params(c, GLW_LightModelfv, 0, what, v); }
static void f_Materialfv(C *c, GLenum face, GLenum what, const GLfloat *v) { params(c, GLW_Materialfv, face, what, v); }
static void f_Fogfv(C *c, GLenum what, const GLfloat *v)                   { params(c, GLW_Fogfv, 0, what, v); }
static void f_TexEnvfv(C *c, GLenum t, GLenum what, const GLfloat *v)      { params(c, GLW_TexEnvfv, t, what, v); }
static void f_TexGenfv(C *c, GLenum k, GLenum what, const GLfloat *v)      { params(c, GLW_TexGenfv, k, what, v); }

/* ── arrays and buffers ───────────────────────────────────────────── */

static void f_BindBuffer(C *c, GLenum target, GLuint id)
{
    ASK(c, GLW_BindBuffer, 2);
    w[0] = target; w[1] = id;
    if (target == GL_ARRAY_BUFFER) X(c)->bind = id;
    else if (target == GL_ELEMENT_ARRAY_BUFFER) X(c)->ibind = id;
}
static void names(C *c, uint32_t nr, GLsizei n, const GLuint *ids)
{
    for (GLsizei i = 0; i < n; i += GLW_IDS) {
        uint32_t k = n - i < GLW_IDS ? (uint32_t)(n - i) : GLW_IDS;
        ASK(c, nr, k);
        for (uint32_t j = 0; j < k; j++) w[j] = ids[i + (GLsizei)j];
    }
}
static void f_DeleteBuffers(C *c, GLsizei n, const GLuint *ids)
{
    glw_ctx_t *x = X(c);
    names(c, GLW_DeleteBuffers, n, ids);
    for (GLsizei i = 0; i < n; i++) {
        if (!ids[i]) continue;
        if (x->bind == ids[i]) x->bind = 0;
        if (x->ibind == ids[i]) x->ibind = 0;
    }
}
static void f_BufferData(C *c, GLenum target, GLsizeiptr n, const GLvoid *data, GLenum usage)
{
    int32_t k = n < 0 ? -1 : n > (GLsizeiptr)GLW_BLOB ? (int32_t)GLW_BLOB + 1 : (int32_t)n;
    uint32_t kind = !data || k < 0 || k > (int32_t)GLW_BLOB ? GLW_NULL : k <= (int32_t)GLW_INLINE ? GLW_HERE : GLW_THERE;
    ASK(c, GLW_BufferData, 3 + blob_words(kind, (uint32_t)k));
    w[0] = target; w[1] = usage; w[2] = (uint32_t)k;
    blob(w + 3, kind, data, kind ? (uint32_t)k : 0);
    if (kind == GLW_THERE) hand_over();
}
static void f_BufferSubData(C *c, GLenum target, GLintptr at, GLsizeiptr n, const GLvoid *data)
{
    if (at < 0 || n < 0 || at > (GLintptr)0x7FFFFFFF || n > (GLsizeiptr)GLW_BLOB) { wrong(c, GL_INVALID_VALUE); return; }
    uint32_t kind = n <= (GLsizeiptr)GLW_INLINE ? GLW_HERE : GLW_THERE;
    ASK(c, GLW_BufferSubData, 2 + blob_words(kind, (uint32_t)n));
    w[0] = target; w[1] = (uint32_t)at;
    blob(w + 2, kind, data, (uint32_t)n);
    if (kind == GLW_THERE) hand_over();
}

/* An array in a buffer is the kernel's: it gets the place in the buffer. One
   in the app's memory stays here until something is drawn from it. */
static void f_ArrayPointer(C *c, GLenum which, GLint size, GLenum type, GLsizei stride, const GLvoid *p)
{
    glw_ctx_t *x = X(c);
    int a = glw_array(which);
    ASK(c, GLW_ArrayPointer, 5);
    w[0] = which; w[1] = (uint32_t)size; w[2] = type; w[3] = (uint32_t)stride;
    w[4] = (uint64_t)(uintptr_t)p > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)(uintptr_t)p;
    if (a < 0 || size < 1 || size > 4 || stride < 0 || !glw_type(type)) return;
    x->arr[a].size = size; x->arr[a].type = type; x->arr[a].stride = stride ? stride : size * glw_type(type);
    x->arr[a].p = (const uint8_t *)p; x->arr[a].buf = x->bind != 0;
}
static void client_state(C *c, GLenum which, uint32_t on)
{
    int a = glw_array(which);
    ASK(c, GLW_ClientState, 2);
    w[0] = which; w[1] = on;
    if (a >= 0) X(c)->arr[a].on = (int)on;
}
static void f_EnableClientState(C *c, GLenum a)  { client_state(c, a, 1); }
static void f_DisableClientState(C *c, GLenum a) { client_state(c, a, 0); }

/* Draw, with whatever arrays lie in the app's memory: only the entries from
   the lowest to the highest that is used go along. Arrays that are mixed
   (place, colour, place, colour ...) go as one piece. */
static void draw(C *c, uint32_t how, GLenum mode, int32_t first, int32_t n, GLenum type, const void *index)
{
    glw_ctx_t *x = X(c);
    struct { const uint8_t *p; uint32_t n; int32_t stride; } g[4];
    uint32_t mask = 0, ng = 0, group[4], all = 0, words = 9, is = (uint32_t)glw_index(type);
    int64_t lo = first, hi = (int64_t)first + n - 1;
    if (how == GLW_ELEMENTS && x->ibind) how = GLW_ELEMENTS_BUF;
    if (how == GLW_ELEMENTS && !index) return;
    if (n < 0 || n > GLW_COUNT || (how != GLW_ELEMENTS && how != GLW_ELEMENTS_BUF && first < 0)) { wrong(c, GL_INVALID_VALUE); return; }
    if (how != GLW_ARRAYS && how != GLW_ELEMENT && !is) { wrong(c, GL_INVALID_ENUM); return; }
    if (n) for (uint32_t a = 0; a < 4; a++) if (x->arr[a].on && !x->arr[a].buf && x->arr[a].p) mask |= 1u << a;
    if (mask && how == GLW_ELEMENTS_BUF) { wrong(c, GL_INVALID_OPERATION); return; }      /* the kernel has the numbers, the app the corners */
    if (mask && how == GLW_ELEMENTS) {
        uint32_t l = 0xFFFFFFFFu, h = 0;
#define SCAN(T) { const T *q = (const T *)index; for (int32_t i = 0; i < n; i++) { uint32_t v = q[i]; if (v < l) l = v; if (v > h) h = v; } }
        if (is == 1) SCAN(uint8_t) else if (is == 2) SCAN(uint16_t) else SCAN(uint32_t)
        lo = l; hi = h;
    }
    for (uint32_t a = 0; a < 4; a++) {
        if (!(mask >> a & 1)) continue;
        const uint8_t *p = x->arr[a].p;
        int32_t st = x->arr[a].stride, one = x->arr[a].size * glw_type(x->arr[a].type);
        uint32_t k;
        for (k = 0; k < ng; k++)
            if (g[k].stride == st && (p >= g[k].p ? (uintptr_t)(p - g[k].p) : (uintptr_t)(g[k].p - p)) < (uintptr_t)st) break;
        if (k == ng) { g[ng].p = p; g[ng].stride = st; g[ng++].n = (uint32_t)one; }
        else {
            const uint8_t *e = g[k].p + g[k].n > p + one ? g[k].p + g[k].n : p + one;
            if (p < g[k].p) g[k].p = p;
            g[k].n = (uint32_t)(e - g[k].p);
        }
        group[a] = k; words += 5;
    }
    for (uint32_t k = 0; k < ng; k++) {
        uint64_t bytes = (uint64_t)(hi - lo) * (uint32_t)g[k].stride + g[k].n;
        if (bytes > GLW_BLOB) { wrong(c, GL_OUT_OF_MEMORY); return; }
        g[k].n = (uint32_t)bytes; all += g[k].n;
        if (all > GLW_BLOB) all = GLW_BLOB;
    }
    uint32_t in = how == GLW_ELEMENTS ? (uint32_t)n * is : 0;
    uint32_t kind = all + in <= GLW_INLINE ? GLW_HERE : GLW_THERE;
    if (how == GLW_ELEMENTS) words += blob_words(kind, in);
    for (uint32_t k = 0; k < ng; k++) words += blob_words(kind, g[k].n);
    ASK(c, GLW_DRAW, words);
    w[0] = how; w[1] = mode; w[2] = (uint32_t)first; w[3] = (uint32_t)n; w[4] = type;
    w[5] = (uint64_t)(uintptr_t)index > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)(uintptr_t)index;
    w[6] = mask; w[7] = (uint32_t)lo; w[8] = ng;
    w += 9;
    for (uint32_t a = 0; a < 4; a++) {
        if (!(mask >> a & 1)) continue;
        w[0] = (uint32_t)x->arr[a].size; w[1] = x->arr[a].type; w[2] = (uint32_t)x->arr[a].stride;
        w[3] = group[a]; w[4] = (uint32_t)(x->arr[a].p - g[group[a]].p);
        w += 5;
    }
    if (how == GLW_ELEMENTS) w = blob(w, kind, index, in);
    for (uint32_t k = 0; k < ng; k++) w = blob(w, kind, g[k].p + (uintptr_t)lo * (uintptr_t)g[k].stride, g[k].n);
    if (kind == GLW_THERE) hand_over();
}
static void f_DrawArrays(C *c, GLenum mode, GLint first, GLsizei n) { draw(c, GLW_ARRAYS, mode, first, n, 0, 0); }
static void f_DrawElements(C *c, GLenum mode, GLsizei n, GLenum type, const GLvoid *index) { draw(c, GLW_ELEMENTS, mode, 0, n, type, index); }
static void f_ArrayElement(C *c, GLint i) { draw(c, GLW_ELEMENT, 0, i, 1, 0, 0); }

/* ── textures ─────────────────────────────────────────────────────── */

static void f_DeleteTextures(C *c, GLsizei n, const GLuint *ids) { names(c, GLW_DeleteTextures, n, ids); }
static void f_PixelStorei(C *c, GLenum what, GLint v)
{
    glw_store_t pack;
    ASK(c, GLW_PixelStorei, 2);
    w[0] = what; w[1] = (uint32_t)v;
    glw_store(&X(c)->unpack, &pack, what, v);
}
static void image(C *c, uint32_t nr, const uint32_t a[8], GLsizei wd, GLsizei h, GLenum f, GLenum t, const void *px)
{
    int one = glw_pixel(f, t);
    if (!one) { wrong(c, GL_INVALID_ENUM); return; }
    uint32_t n = px ? glw_image(&X(c)->unpack, wd, h, one) : 0;
    if (n > GLW_BLOB) { wrong(c, GL_OUT_OF_MEMORY); return; }
    uint32_t kind = !px ? GLW_NULL : n <= GLW_INLINE ? GLW_HERE : GLW_THERE;
    ASK(c, nr, 8 + blob_words(kind, n));
    for (int i = 0; i < 8; i++) w[i] = a[i];
    blob(w + 8, kind, px, n);
    if (kind == GLW_THERE) hand_over();
}
static void f_TexImage2D(C *c, GLenum target, GLint l, GLint in, GLsizei w, GLsizei h, GLint border, GLenum f, GLenum t, const GLvoid *px)
{
    const uint32_t a[8] = { target, (uint32_t)l, (uint32_t)in, (uint32_t)w, (uint32_t)h, (uint32_t)border, f, t };
    image(c, GLW_TexImage2D, a, w, h, f, t, px);
}
static void f_TexSubImage2D(C *c, GLenum target, GLint l, GLint x, GLint y, GLsizei w, GLsizei h, GLenum f, GLenum t, const GLvoid *px)
{
    const uint32_t a[8] = { target, (uint32_t)l, (uint32_t)x, (uint32_t)y, (uint32_t)w, (uint32_t)h, f, t };
    image(c, GLW_TexSubImage2D, a, w, h, f, t, px);
}

/* ── with an answer ───────────────────────────────────────────────── */

static uint32_t ask(C *c, uint32_t nr, uint32_t a) { ASK(c, nr, 1); w[0] = a; S->ans[0] = 0; hand_over(); return S->ans[0]; }
static GLenum    f_GetError(C *c)              { return ask(c, GLW_GetError, 0); }
static GLboolean f_IsEnabled(C *c, GLenum cap) { return (GLboolean)ask(c, GLW_IsEnabled, cap); }
static GLboolean f_IsTexture(C *c, GLuint id)  { return (GLboolean)ask(c, GLW_IsTexture, id); }
static GLboolean f_IsList(C *c, GLuint id)     { return (GLboolean)ask(c, GLW_IsList, id); }
static GLuint    f_GenLists(C *c, GLsizei n)   { return ask(c, GLW_GenLists, (uint32_t)n); }
static void f_GetFloatv(C *c, GLenum what, GLfloat *v)
{
    ask(c, GLW_GetFloatv, what);
    memcpy(v, S->ans, (size_t)glw_gives(what) * 4);
}
static const GLubyte *f_GetString(C *c, GLenum what) { return (const GLubyte *)S->str[ask(c, GLW_GetString, what) & 3]; }
static void gen(C *c, uint32_t nr, GLsizei n, GLuint *ids)
{
    for (GLsizei i = 0; i < n; i += GLW_IDS) {
        uint32_t k = n - i < GLW_IDS ? (uint32_t)(n - i) : GLW_IDS, first = ask(c, nr, k);
        for (uint32_t j = 0; j < k; j++) ids[i + (GLsizei)j] = first ? first + j : 0;
    }
}
static void f_GenBuffers(C *c, GLsizei n, GLuint *ids)  { gen(c, GLW_GenBuffers, n, ids); }
static void f_GenTextures(C *c, GLsizei n, GLuint *ids) { gen(c, GLW_GenTextures, n, ids); }
static void f_ReadPixels(C *c, GLint x, GLint y, GLsizei wd, GLsizei h, GLenum f, GLenum t, GLvoid *px)
{
    ASK(c, GLW_ReadPixels, 8);
    w[0] = (uint32_t)x; w[1] = (uint32_t)y; w[2] = (uint32_t)wd; w[3] = (uint32_t)h; w[4] = f; w[5] = t;
    w[6] = (uint32_t)(uintptr_t)px; w[7] = (uint32_t)((uint64_t)(uintptr_t)px >> 32);
    hand_over();
}

static hv_glctx *f_create(void)
{
    uint32_t k = ask((C *)(uintptr_t)S->cur, GLW_CREATE, 0);
    if (!k || k > GLW_CTX) return 0;
    glw_ctx_t *x = &S->ctx[k - 1];
    uint32_t *z = (uint32_t *)(void *)x;
    for (uint32_t i = 0; i < sizeof *x / 4; i++) z[i] = 0;
    x->unpack.align = 4;
    return (hv_glctx *)(uintptr_t)k;
}
static void f_destroy(hv_glctx *c) { if (c) ask(c, GLW_DESTROY, 0); }
static int32_t f_target(hv_glctx *c, uint32_t *px, int32_t wd, int32_t h, int32_t stride)
{
    ASK(c, GLW_TARGET, 5);
    w[0] = (uint32_t)(uintptr_t)px; w[1] = (uint32_t)((uint64_t)(uintptr_t)px >> 32);
    w[2] = (uint32_t)wd; w[3] = (uint32_t)h; w[4] = (uint32_t)stride;
    S->ans[0] = 0;
    hand_over();
    return (int32_t)S->ans[0];
}

static void f_late(hv_glctx *c, int32_t on) { ASK(c, GLW_LATE, 1); w[0] = on != 0; }
static void f_finish(hv_glctx *c) { ask(c, GLW_FINISH, 0); }
static void f_show(hv_glctx *c, uint32_t *to, int32_t wd, int32_t h, int32_t stride)
{
    ASK(c, GLW_SHOW, 5);
    w[0] = (uint32_t)(uintptr_t)to; w[1] = (uint32_t)((uint64_t)(uintptr_t)to >> 32);
    w[2] = (uint32_t)wd; w[3] = (uint32_t)h; w[4] = (uint32_t)stride;
    hand_over();
}

#define ENTRY(ret, name, params, args) f_##name,
#define ENTRY0(ret, name)              f_##name,
#ifndef GL_HOSTED
__attribute__((section(".table"), used)) static
#endif
const haven_gl_t glapp_table = {
    HV_GL_VERSION, sizeof(haven_gl_t), f_create, f_destroy, f_target,
    HV_GL_LIST(ENTRY, ENTRY0)
    f_late, f_finish, f_show,
};

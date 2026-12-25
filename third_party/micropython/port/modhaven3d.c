/* third_party/micropython/port/modhaven3d.c -- the `haven3d` module
   (v0.9.20.2): 3D for apps in Python, drawn by kernel/gl.c.

       import haven, haven3d as d3
       a = 0
       while haven.frame(False):
           d3.begin(0x203050)                    # the sky; clears the picture
           d3.camera(0, 2, 5,  0, 0, 0)          # from there, looking at that
           d3.light(1, 2, 1)
           d3.turn(a, 0, 1, 0)
           d3.color(0xff9f0a)
           d3.cube()
           d3.end()                              # haven.text() goes on top
           a += 1

   THE SANDBOX holds here too. Python never hands over an address or an
   index: points come as numbers and are counted here, a mesh and a texture
   are ids that are looked up, and before every drawing the window's pixels
   are asked for again, because a window can change size while a menu is
   open. haven.frame() ends the 3D of the frame before. */
#include <stdint.h>
#include <string.h>

#include "py/runtime.h"
#include "py/obj.h"
#include "py/mperrno.h"

#define HV_GL_NO_FUNCTIONS
#include <haven_gl.h>

extern float sqrtf(float), sinf(float), cosf(float);        /* lib/libm */
extern const haven_gl_t *gl3d_table(void);
extern uint32_t *vga_wm_canvas(int *w, int *h);
extern void **haven_gl_slot(int **in3d);            /* modhaven.c: this program's */
extern int    haven_window_open(void);

#define G (gl3d_table())
#define POINTS_MAX 200000

static hv_glctx *ctx(void) { return (hv_glctx *)*haven_gl_slot(0); }

void haven3d_free(void)
{
    void **s = haven_gl_slot(0);
    if (*s) G->destroy((hv_glctx *)*s);
    *s = 0;
}
static hv_glctx *need(void)                         /* inside begin() .. end(), on the window as it is now */
{
    int *in, w, h;
    hv_glctx *c = (hv_glctx *)*haven_gl_slot(&in);
    if (!c || !*in || !haven_window_open()) mp_raise_ValueError(MP_ERROR_TEXT("haven3d: draw between begin() and end()"));
    uint32_t *p = vga_wm_canvas(&w, &h);
    if (!p || !G->target(c, p, w, h, w)) mp_raise_OSError(MP_ENOMEM);
    return c;
}
static hv_glctx *have(void)                         /* a context, for what can be made at any time */
{
    void **s = haven_gl_slot(0);
    if (!*s) {
        if (!(*s = G->create())) mp_raise_OSError(MP_ENOMEM);
        G->late((hv_glctx *)*s, 1);                 /* drawn at end(), with every core */
    }
    return (hv_glctx *)*s;
}
static float num(size_t n, const mp_obj_t *a, size_t i, float d) { return n > i ? (float)mp_obj_get_float(a[i]) : d; }
static void rgb(uint32_t c, float *f) { f[0] = (float)(c >> 16 & 255) / 255; f[1] = (float)(c >> 8 & 255) / 255; f[2] = (float)(c & 255) / 255; f[3] = 1; }

/* ── the frame ───────────────────────────────────────────────────── */

/* begin(sky=0, fov=60, near=0.1, far=500) */
static mp_obj_t h3_begin(size_t n, const mp_obj_t *a)
{
    float k[4], fov = num(n, a, 1, 60), zn = num(n, a, 2, 0.1f), zf = num(n, a, 3, 500), v;
    uint32_t sky = n ? (uint32_t)mp_obj_get_int_truncated(a[0]) : 0;
    if (!(fov > 1 && fov < 179) || !(zn > 0) || !(zf > zn)) mp_raise_ValueError(MP_ERROR_TEXT("begin(sky, fov, near, far)"));
    hv_glctx *c = have();
    int *in, w, h;
    haven_gl_slot(&in); *in = 1;
    c = need();
    vga_wm_canvas(&w, &h);
    rgb(sky, k);
    G->ClearColor(c, k[0], k[1], k[2], 1);
    G->Fogfv(c, GL_FOG_COLOR, k);
    G->Disable(c, GL_FOG); G->Disable(c, GL_LIGHTING); G->Disable(c, GL_BLEND); G->Disable(c, GL_TEXTURE_2D);
    G->Disable(c, GL_ALPHA_TEST); G->DepthMask(c, 1);                        /* or Clear() leaves the last frame's depth */
    G->Enable(c, GL_DEPTH_TEST); G->Enable(c, GL_NORMALIZE);
    G->DepthFunc(c, GL_LEQUAL); G->BlendFunc(c, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    G->Viewport(c, 0, 0, w, h);
    G->Clear(c, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    /* what gluPerspective makes: the half angle's cotangent from the matrix a turn makes */
    float m[16];
    G->MatrixMode(c, GL_PROJECTION); G->LoadIdentity(c); G->Rotatef(c, fov / 2, 0, 0, 1); G->GetFloatv(c, GL_PROJECTION_MATRIX, m);
    float cot = m[0] / m[1];
    memset(m, 0, sizeof m);
    m[0] = cot * (float)h / (float)w; m[5] = cot; m[10] = (zf + zn) / (zn - zf); m[11] = -1; m[14] = 2 * zf * zn / (zn - zf);
    G->LoadMatrixf(c, m);
    G->MatrixMode(c, GL_MODELVIEW);
    for (G->GetFloatv(c, GL_MODELVIEW_STACK_DEPTH, &v); v > 1; v--) G->PopMatrix(c);        /* what the last frame left */
    G->LoadIdentity(c);
    G->Color4f(c, 1, 1, 1, 1);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(h3_begin_obj, 0, 4, h3_begin);

static mp_obj_t h3_end(void) { int *in; void **s = haven_gl_slot(&in); if (*s && *in) G->finish((hv_glctx *)*s); *in = 0; return mp_const_none; }
static MP_DEFINE_CONST_FUN_OBJ_0(h3_end_obj, h3_end);

/* ── where ───────────────────────────────────────────────────────── */

static float unit(float *v)
{
    float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l > 0) { v[0] /= l; v[1] /= l; v[2] /= l; }
    return l;
}
static void cross(const float *a, const float *b, float *o) { o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0]; }

/* camera(ex, ey, ez, x, y, z): from there, looking at that; y is up */
static mp_obj_t h3_camera(size_t n, const mp_obj_t *a)
{
    hv_glctx *c = need();
    float e[3], f[3], s[3], u[3], up[3] = { 0, 1, 0 };
    for (int i = 0; i < 3; i++) { e[i] = num(n, a, (size_t)i, 0); f[i] = num(n, a, (size_t)i + 3, 0) - e[i]; }
    if (unit(f) == 0) f[2] = -1;
    cross(f, up, s);
    if (unit(s) < 1e-4f) { s[0] = 1; s[1] = s[2] = 0; }      /* straight up or down */
    cross(s, f, u);
    float m[16] = { s[0], u[0], -f[0], 0, s[1], u[1], -f[1], 0, s[2], u[2], -f[2], 0, 0, 0, 0, 1 };
    G->LoadMatrixf(c, m);
    G->Translatef(c, -e[0], -e[1], -e[2]);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(h3_camera_obj, 6, 6, h3_camera);

static mp_obj_t h3_push(void) { hv_glctx *c = need(); G->PushMatrix(c); if (G->GetError(c)) mp_raise_ValueError(MP_ERROR_TEXT("push() without pop(): 31 at most")); return mp_const_none; }
static MP_DEFINE_CONST_FUN_OBJ_0(h3_push_obj, h3_push);
static mp_obj_t h3_pop(void) { hv_glctx *c = need(); G->PopMatrix(c); if (G->GetError(c)) mp_raise_ValueError(MP_ERROR_TEXT("pop() without push()")); return mp_const_none; }
static MP_DEFINE_CONST_FUN_OBJ_0(h3_pop_obj, h3_pop);
static mp_obj_t h3_move(mp_obj_t x, mp_obj_t y, mp_obj_t z) { G->Translatef(need(), (float)mp_obj_get_float(x), (float)mp_obj_get_float(y), (float)mp_obj_get_float(z)); return mp_const_none; }
static MP_DEFINE_CONST_FUN_OBJ_3(h3_move_obj, h3_move);
/* turn(degrees, x=0, y=1, z=0): around that line */
static mp_obj_t h3_turn(size_t n, const mp_obj_t *a) { G->Rotatef(need(), num(n, a, 0, 0), num(n, a, 1, 0), num(n, a, 2, n > 1 ? 0 : 1), num(n, a, 3, 0)); return mp_const_none; }
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(h3_turn_obj, 1, 4, h3_turn);
static mp_obj_t h3_scale(size_t n, const mp_obj_t *a) { float x = num(n, a, 0, 1); G->Scalef(need(), x, num(n, a, 1, x), num(n, a, 2, x)); return mp_const_none; }
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(h3_scale_obj, 1, 3, h3_scale);

/* where(x, y, z) -> (x, y, depth) in the window, None behind the eye */
static mp_obj_t h3_where(mp_obj_t x, mp_obj_t y, mp_obj_t z)
{
    hv_glctx *c = need();
    float m[16], p[16], v[4], e[4], q[4] = { (float)mp_obj_get_float(x), (float)mp_obj_get_float(y), (float)mp_obj_get_float(z), 1 };
    int w, h;
    vga_wm_canvas(&w, &h);
    G->GetFloatv(c, GL_MODELVIEW_MATRIX, m); G->GetFloatv(c, GL_PROJECTION_MATRIX, p);
    for (int i = 0; i < 4; i++) e[i] = m[i] * q[0] + m[4 + i] * q[1] + m[8 + i] * q[2] + m[12 + i];
    for (int i = 0; i < 4; i++) v[i] = p[i] * e[0] + p[4 + i] * e[1] + p[8 + i] * e[2] + p[12 + i] * e[3];
    if (!(v[3] > 0)) return mp_const_none;
    mp_obj_t t[3] = { mp_obj_new_float((mp_float_t)((v[0] / v[3] + 1) * (float)w / 2)), mp_obj_new_float((mp_float_t)((1 - v[1] / v[3]) * (float)h / 2)), mp_obj_new_float((mp_float_t)v[3]) };
    return mp_obj_new_tuple(3, t);
}
static MP_DEFINE_CONST_FUN_OBJ_3(h3_where_obj, h3_where);

/* ── how it looks ────────────────────────────────────────────────── */

/* color(0xRRGGBB, alpha=1.0) */
static mp_obj_t h3_color(size_t n, const mp_obj_t *a)
{
    hv_glctx *c = need();
    float k[4], al = num(n, a, 1, 1);
    rgb((uint32_t)mp_obj_get_int_truncated(a[0]), k);
    G->Color4f(c, k[0], k[1], k[2], al);
    if (al < 1) { G->Enable(c, GL_BLEND); G->DepthMask(c, 0); } else { G->Disable(c, GL_BLEND); G->DepthMask(c, 1); }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(h3_color_obj, 1, 2, h3_color);

/* light(x, y, z, ambient=0.3): comes from that side; light() switches it off */
static mp_obj_t h3_light(size_t n, const mp_obj_t *a)
{
    hv_glctx *c = need();
    if (n < 3) { G->Disable(c, GL_LIGHTING); return mp_const_none; }
    float p[4] = { num(n, a, 0, 0), num(n, a, 1, 0), num(n, a, 2, 0), 0 }, k = num(n, a, 3, 0.3f), am[4] = { k, k, k, 1 }, d = 1 - (k < 0 ? 0 : k > 1 ? 1 : k), di[4] = { d, d, d, 1 };
    G->Lightfv(c, GL_LIGHT0, GL_POSITION, p);
    G->Lightfv(c, GL_LIGHT0, GL_DIFFUSE, di);
    G->LightModelfv(c, GL_LIGHT_MODEL_AMBIENT, am);
    k = 1; G->LightModelfv(c, GL_LIGHT_MODEL_TWO_SIDE, &k);
    G->ColorMaterial(c, GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
    G->Enable(c, GL_COLOR_MATERIAL); G->Enable(c, GL_LIGHT0); G->Enable(c, GL_LIGHTING);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(h3_light_obj, 0, 4, h3_light);

/* fog(near, far): into the sky's colour; fog() switches it off */
static mp_obj_t h3_fog(size_t n, const mp_obj_t *a)
{
    hv_glctx *c = need();
    if (n < 2) { G->Disable(c, GL_FOG); return mp_const_none; }
    float m = GL_LINEAR, s = num(n, a, 0, 0), e = num(n, a, 1, 1);
    G->Fogfv(c, GL_FOG_MODE, &m); G->Fogfv(c, GL_FOG_START, &s); G->Fogfv(c, GL_FOG_END, &e);
    G->Enable(c, GL_FOG);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(h3_fog_obj, 0, 2, h3_fog);

/* texture(w, h, pixels, smooth=True) -> an id; pixels as for haven.image() */
static mp_obj_t h3_texture(size_t n, const mp_obj_t *a)
{
    hv_glctx *c = have();
    int w = mp_obj_get_int(a[0]), h = mp_obj_get_int(a[1]), smooth = n < 4 || mp_obj_is_true(a[3]);
    mp_buffer_info_t b; mp_get_buffer_raise(a[2], &b, MP_BUFFER_READ);
    if (w < 1 || h < 1 || w > 2048 || h > 2048 || b.len < (size_t)w * (size_t)h * 4) mp_raise_ValueError(MP_ERROR_TEXT("pixels: w*h*4 bytes"));
    GLuint id;
    G->GetError(c);
    G->GenTextures(c, 1, &id); G->BindTexture(c, GL_TEXTURE_2D, id);
    G->TexParameteri(c, GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, smooth ? GL_LINEAR_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_NEAREST);
    G->TexParameteri(c, GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, smooth ? GL_LINEAR : GL_NEAREST);
    G->TexImage2D(c, GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_BGRA, GL_UNSIGNED_BYTE, b.buf);
    G->GenerateMipmap(c, GL_TEXTURE_2D);
    if (G->GetError(c)) { G->DeleteTextures(c, 1, &id); mp_raise_OSError(MP_ENOMEM); }
    return MP_OBJ_NEW_SMALL_INT(id);
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(h3_texture_obj, 3, 4, h3_texture);

/* use(id) for what is drawn from here; use(None): no texture */
static mp_obj_t h3_use(mp_obj_t t)
{
    hv_glctx *c = need();
    if (t == mp_const_none) { G->Disable(c, GL_TEXTURE_2D); G->Disable(c, GL_ALPHA_TEST); return mp_const_none; }
    GLuint id = (GLuint)mp_obj_get_int(t);
    if (!G->IsTexture(c, id)) mp_raise_ValueError(MP_ERROR_TEXT("no such texture"));
    G->BindTexture(c, GL_TEXTURE_2D, id);
    G->Enable(c, GL_TEXTURE_2D);
    G->AlphaFunc(c, GL_GREATER, 0.02f); G->Enable(c, GL_ALPHA_TEST);        /* see-through is not drawn, nor kept in depth */
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(h3_use_obj, h3_use);

/* ── shapes ──────────────────────────────────────────────────────── */

/* an array('f') as it is, or any list or tuple of numbers: *n of them */
static const float *floats(mp_obj_t o, size_t *n)
{
    mp_buffer_info_t b;
    if (mp_get_buffer(o, &b, MP_BUFFER_READ) && b.typecode == 'f') { *n = b.len / 4; return (const float *)b.buf; }
    size_t k; mp_obj_t *it;
    mp_obj_get_array(o, &k, &it);
    float *f = m_new(float, k ? k : 1);
    for (size_t i = 0; i < k; i++) f[i] = (float)mp_obj_get_float(it[i]);
    *n = k;
    return f;
}
/* points: x, y, z, ... three corners a triangle. colors: one 0xRRGGBB a
   corner; uvs: two numbers a corner; normals: three. Without normals each
   triangle gets its own. Everything is read before anything is drawn. */
static void corners(int list, size_t n, const mp_obj_t *a)
{
    size_t np, nt = 0, nn = 0, nc = 0;
    const float *p = floats(a[0], &np), *t = 0, *m = 0;
    uint32_t *k = 0;
    np /= 3;
    if (np > POINTS_MAX) mp_raise_ValueError(MP_ERROR_TEXT("200000 corners at most"));
    if (n > 1 && a[1] != mp_const_none) {
        mp_obj_t *it;
        mp_obj_get_array(a[1], &nc, &it);
        k = m_new(uint32_t, nc ? nc : 1);
        for (size_t i = 0; i < nc; i++) k[i] = (uint32_t)mp_obj_get_int_truncated(it[i]);
    }
    if (n > 2 && a[2] != mp_const_none) t = floats(a[2], &nt);
    if (n > 3 && a[3] != mp_const_none) m = floats(a[3], &nn);
    if ((k && nc < np) || (t && nt < np * 2) || (m && nn < np * 3)) mp_raise_ValueError(MP_ERROR_TEXT("every corner needs its color, uv and normal"));
    hv_glctx *c = list ? have() : need();
    G->GetError(c);
    if (list) G->NewList(c, (GLuint)list, GL_COMPILE);
    G->Begin(c, GL_TRIANGLES);
    for (size_t i = 0; i + 2 < np; i += 3) {
        const float *q = p + i * 3;
        if (!m) {
            float u[3] = { q[3] - q[0], q[4] - q[1], q[5] - q[2] }, v[3] = { q[6] - q[0], q[7] - q[1], q[8] - q[2] }, o[3];
            cross(u, v, o); unit(o);
            G->Normal3f(c, o[0], o[1], o[2]);
        }
        for (size_t j = i; j < i + 3; j++) {
            if (k) { float f[4]; rgb(k[j], f); G->Color4f(c, f[0], f[1], f[2], 1); }
            if (t) G->TexCoord2f(c, t[2 * j], t[2 * j + 1]);
            if (m) G->Normal3f(c, m[3 * j], m[3 * j + 1], m[3 * j + 2]);
            G->Vertex4f(c, p[3 * j], p[3 * j + 1], p[3 * j + 2], 1);
        }
    }
    G->End(c);
    if (list) G->EndList(c);
}
/* triangles(points, colors=None, uvs=None, normals=None): draws them */
static mp_obj_t h3_triangles(size_t n, const mp_obj_t *a) { corners(0, n, a); return mp_const_none; }
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(h3_triangles_obj, 1, 4, h3_triangles);

/* mesh(the same) -> an id: kept here, so that draw(id) costs Python nothing */
static mp_obj_t h3_mesh(size_t n, const mp_obj_t *a)
{
    hv_glctx *c = have();
    GLuint id = G->GenLists(c, 1);
    corners((int)id, n, a);
    if (G->GetError(c)) { G->DeleteLists(c, id, 1); mp_raise_OSError(MP_ENOMEM); }
    return MP_OBJ_NEW_SMALL_INT(id);
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(h3_mesh_obj, 1, 4, h3_mesh);

static mp_obj_t h3_draw(mp_obj_t id_in)
{
    hv_glctx *c = need();
    GLuint id = (GLuint)mp_obj_get_int(id_in);
    if (!G->IsList(c, id)) mp_raise_ValueError(MP_ERROR_TEXT("no such mesh"));
    float k[4];
    G->GetFloatv(c, GL_CURRENT_COLOR, k);
    G->CallList(c, id);
    G->Color4f(c, k[0], k[1], k[2], k[3]);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(h3_draw_obj, h3_draw);

static mp_obj_t h3_free_mesh(mp_obj_t id) { hv_glctx *c = ctx(); if (c) G->DeleteLists(c, (GLuint)mp_obj_get_int(id), 1); return mp_const_none; }
static MP_DEFINE_CONST_FUN_OBJ_1(h3_free_mesh_obj, h3_free_mesh);
static mp_obj_t h3_free_texture(mp_obj_t id) { hv_glctx *c = ctx(); GLuint t = (GLuint)mp_obj_get_int(id); if (c && t) G->DeleteTextures(c, 1, &t); return mp_const_none; }
static MP_DEFINE_CONST_FUN_OBJ_1(h3_free_texture_obj, h3_free_texture);

/* cube(size=1), its middle at 0, 0, 0; a texture goes on each side once */
static mp_obj_t h3_cube(size_t n, const mp_obj_t *a)
{
    hv_glctx *c = need();
    float s = num(n, a, 0, 1) / 2;
    G->Begin(c, GL_QUADS);
    for (int f = 0; f < 6; f++) {
        float N[3] = { 0, 0, 0 }, u[3] = { 0, 0, 0 }, v[3];
        N[f / 2] = f & 1 ? -1 : 1;
        if (f < 2) u[2] = -N[0]; else u[0] = f < 4 ? 1 : N[2];
        cross(N, u, v);
        G->Normal3f(c, N[0], N[1], N[2]);
        for (int i = 0; i < 4; i++) {
            float x = i == 1 || i == 2 ? 1 : -1, y = i > 1 ? 1 : -1;
            G->TexCoord2f(c, (x + 1) / 2, (1 - y) / 2);
            G->Vertex4f(c, s * (N[0] + u[0] * x + v[0] * y), s * (N[1] + u[1] * x + v[1] * y), s * (N[2] + u[2] * x + v[2] * y), 1);
        }
    }
    G->End(c);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(h3_cube_obj, 0, 1, h3_cube);

/* ball(radius=0.5, parts=16) */
static mp_obj_t h3_ball(size_t n, const mp_obj_t *a)
{
    hv_glctx *c = need();
    float r = num(n, a, 0, 0.5f);
    int k = n > 1 ? mp_obj_get_int(a[1]) : 16;
    if (k < 4) k = 4;
    if (k > 64) k = 64;
    for (int j = 0; j < k / 2; j++) {
        G->Begin(c, GL_TRIANGLE_STRIP);
        for (int i = 0; i <= k; i++)
            for (int e = 0; e < 2; e++) {                    /* seen from outside: the front */
                float t = 3.14159265f * (float)(j + e) / (float)(k / 2), o = 6.2831853f * (float)i / (float)k;
                float y = cosf(t), q = sinf(t);
                float x = q * sinf(o), z = q * cosf(o);
                G->Normal3f(c, x, y, z);
                G->TexCoord2f(c, (float)i / (float)k, (float)(j + e) / (float)(k / 2));
                G->Vertex4f(c, x * r, y * r, z * r, 1);
            }
        G->End(c);
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(h3_ball_obj, 0, 2, h3_ball);

/* plane(size=10, tiles=1): flat at y = 0, a texture on it tiles times */
static mp_obj_t h3_plane(size_t n, const mp_obj_t *a)
{
    hv_glctx *c = need();
    float s = num(n, a, 0, 10) / 2, t = num(n, a, 1, 1);
    G->Begin(c, GL_QUADS);
    G->Normal3f(c, 0, 1, 0);
    G->TexCoord2f(c, 0, t); G->Vertex4f(c, -s, 0, s, 1);
    G->TexCoord2f(c, t, t); G->Vertex4f(c, s, 0, s, 1);
    G->TexCoord2f(c, t, 0); G->Vertex4f(c, s, 0, -s, 1);
    G->TexCoord2f(c, 0, 0); G->Vertex4f(c, -s, 0, -s, 1);
    G->End(c);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(h3_plane_obj, 0, 2, h3_plane);

static const mp_rom_map_elem_t haven3d_globals_table[] = {
    { MP_ROM_QSTR(MP_QSTR___name__), MP_ROM_QSTR(MP_QSTR_haven3d) },
    { MP_ROM_QSTR(MP_QSTR_begin),        MP_ROM_PTR(&h3_begin_obj) },
    { MP_ROM_QSTR(MP_QSTR_end),          MP_ROM_PTR(&h3_end_obj) },
    { MP_ROM_QSTR(MP_QSTR_camera),       MP_ROM_PTR(&h3_camera_obj) },
    { MP_ROM_QSTR(MP_QSTR_push),         MP_ROM_PTR(&h3_push_obj) },
    { MP_ROM_QSTR(MP_QSTR_pop),          MP_ROM_PTR(&h3_pop_obj) },
    { MP_ROM_QSTR(MP_QSTR_move),         MP_ROM_PTR(&h3_move_obj) },
    { MP_ROM_QSTR(MP_QSTR_turn),         MP_ROM_PTR(&h3_turn_obj) },
    { MP_ROM_QSTR(MP_QSTR_scale),        MP_ROM_PTR(&h3_scale_obj) },
    { MP_ROM_QSTR(MP_QSTR_where),        MP_ROM_PTR(&h3_where_obj) },
    { MP_ROM_QSTR(MP_QSTR_color),        MP_ROM_PTR(&h3_color_obj) },
    { MP_ROM_QSTR(MP_QSTR_light),        MP_ROM_PTR(&h3_light_obj) },
    { MP_ROM_QSTR(MP_QSTR_fog),          MP_ROM_PTR(&h3_fog_obj) },
    { MP_ROM_QSTR(MP_QSTR_texture),      MP_ROM_PTR(&h3_texture_obj) },
    { MP_ROM_QSTR(MP_QSTR_use),          MP_ROM_PTR(&h3_use_obj) },
    { MP_ROM_QSTR(MP_QSTR_triangles),    MP_ROM_PTR(&h3_triangles_obj) },
    { MP_ROM_QSTR(MP_QSTR_mesh),         MP_ROM_PTR(&h3_mesh_obj) },
    { MP_ROM_QSTR(MP_QSTR_draw),         MP_ROM_PTR(&h3_draw_obj) },
    { MP_ROM_QSTR(MP_QSTR_free_mesh),    MP_ROM_PTR(&h3_free_mesh_obj) },
    { MP_ROM_QSTR(MP_QSTR_free_texture), MP_ROM_PTR(&h3_free_texture_obj) },
    { MP_ROM_QSTR(MP_QSTR_cube),         MP_ROM_PTR(&h3_cube_obj) },
    { MP_ROM_QSTR(MP_QSTR_ball),         MP_ROM_PTR(&h3_ball_obj) },
    { MP_ROM_QSTR(MP_QSTR_plane),        MP_ROM_PTR(&h3_plane_obj) },
};
static MP_DEFINE_CONST_DICT(haven3d_globals, haven3d_globals_table);

const mp_obj_module_t mp_module_haven3d = {
    .base = { &mp_type_module },
    .globals = (mp_obj_dict_t *)&haven3d_globals,
};
MP_REGISTER_MODULE(MP_QSTR_haven3d, mp_module_haven3d);

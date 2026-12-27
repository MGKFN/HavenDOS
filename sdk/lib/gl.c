/* gl.c -- OpenGL for an app: the gl... functions, passed on to HavenDOS's
   own 3D (sdk/include/haven_gl.h), and the few that are only another way of
   saying the same. Nothing is drawn here. */
#include <haven.h>
#include <haven_gl.h>
#include <stdlib.h>
#include <string.h>

static const haven_gl_t *G;
static hv_glctx *C;
static uint32_t *g_px;                      /* its own picture, when it has its own size */
static int g_w, g_h, g_cap;                 /* its size, and the pixels there is room for */
static uint32_t a_from, a_ms, a_n;          /* hv_gl_auto(): how long the pictures took */

/* Before the first gl call: a context, made once. 0: no memory. */
static int start(void)
{
    HV_NEEDS(2);
    if (C) return 1;
    if (!G) G = (const haven_gl_t *)hv_sys->gl(HV_GL_VERSION);
    if (!G || !(C = G->create())) return 0;
    if (HV_GL_HAS(G, show)) G->late(C, 1);
    return 1;
}
hv_glctx *hv_gl_here(void) { return C; }                    /* for tests */
int hv_gl_begin(void)
{
    int w, h;
    uint32_t *p = hv_canvas(&w, &h);
    if (!p || !start()) return 0;
    a_from = hv_ms();
    if (g_w) {
        if (g_w * g_h > g_cap) {
            free(g_px);
            g_px = malloc((size_t)g_w * (size_t)g_h * 4);
            g_cap = g_px ? g_w * g_h : 0;
        }
        if (g_px) return G->target(C, g_px, g_w, g_h, g_w);
    }
    return G->target(C, p, w, h, w);
}
void hv_gl_resolution(int w, int h)
{
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096) w = h = 0;
    g_w = w; g_h = h;
}
/* The time a picture takes grows with its pixels. Two looks a second; a step
   up only if the larger picture should fit too, so it does not swing. */
void hv_gl_auto(int fps)
{
    static const uint8_t step[] = { 50, 67, 80, 100 };
    static int at = 3, ww, wh;
    static uint32_t since;
    uint32_t now = hv_ms(), room = fps > 0 ? 8000u / (uint32_t)fps : 0;      /* in tenths of a millisecond; a fifth is left for the rest */
    int w = hv_width(), h = hv_height();
    if (w != ww || h != wh) { ww = w; wh = h; a_n = a_ms = 0; since = now; }
    if (now - since >= 500 && a_n >= 4) {
        uint32_t took = a_ms * 10 / a_n;
        if (took > room && at > 0) at--;
        else if (at < 3 && took * step[at + 1] * step[at + 1] / (step[at] * step[at]) < room * 9 / 10) at++;
        a_n = a_ms = 0; since = now;
    }
    if (at == 3) hv_gl_resolution(0, 0);
    else hv_gl_resolution(w * step[at] / 100, h * step[at] / 100);
}
int hv_gl_width(void)  { return g_w ? g_w : hv_width(); }
int hv_gl_height(void) { return g_h ? g_h : hv_height(); }
static void end(void)
{
    int w, h;
    uint32_t *p = hv_canvas(&w, &h);
    int all = C && HV_GL_HAS(G, show);
    if (!g_w || !g_px || !p) { if (all) G->finish(C); return; }
    if (all) { G->show(C, p, w, h, w); return; }
    int last = -1;
    uint32_t step = ((uint32_t)g_w << 16) / (uint32_t)w;
    for (int y = 0; y < h; y++, p += w) {
        int sy = y * g_h / h;
        if (sy == last) { memcpy(p, p - w, (size_t)w * 4); continue; }     /* the same row again */
        const uint32_t *s = g_px + (size_t)sy * (size_t)g_w;
        uint32_t u = step / 2;
        if (w == g_w) memcpy(p, s, (size_t)w * 4);
        else for (int x = 0; x < w; x++, u += step) p[x] = s[u >> 16];
        last = sy;
    }
}
void hv_gl_end(void) { end(); a_ms += hv_ms() - a_from; a_n++; }

/* ── one to one ── */
#define ARGS(...) __VA_ARGS__
#define PASS(ret, name, params, args) ret gl##name params { return G->name(C, ARGS args); }
#define PASS0(ret, name)              ret gl##name(void) { return G->name(C); }
static void glArrayPointer(GLenum array, GLint size, GLenum type, GLsizei stride, const GLvoid *p) __attribute__((unused));    /* only here */
HV_GL_LIST(PASS, PASS0)

/* ── the same in other words ── */
void glVertexPointer(GLint size, GLenum type, GLsizei stride, const GLvoid *p)   { G->ArrayPointer(C, GL_VERTEX_ARRAY, size, type, stride, p); }
void glColorPointer(GLint size, GLenum type, GLsizei stride, const GLvoid *p)    { G->ArrayPointer(C, GL_COLOR_ARRAY, size, type, stride, p); }
void glTexCoordPointer(GLint size, GLenum type, GLsizei stride, const GLvoid *p) { G->ArrayPointer(C, GL_TEXTURE_COORD_ARRAY, size, type, stride, p); }
void glNormalPointer(GLenum type, GLsizei stride, const GLvoid *p)               { G->ArrayPointer(C, GL_NORMAL_ARRAY, 3, type, stride, p); }

static int count(GLenum what)
{
    switch (what) {
    case GL_MODELVIEW_MATRIX: case GL_PROJECTION_MATRIX: case GL_TEXTURE_MATRIX: return 16;
    case GL_VIEWPORT: case GL_SCISSOR_BOX: case GL_COLOR_CLEAR_VALUE: case GL_CURRENT_COLOR: case GL_CURRENT_TEXTURE_COORDS:
    case GL_FOG_COLOR: case GL_LIGHT_MODEL_AMBIENT: case GL_COLOR_WRITEMASK: return 4;
    case GL_CURRENT_NORMAL: return 3;
    case GL_MAX_VIEWPORT_DIMS: case GL_DEPTH_RANGE: case GL_POLYGON_MODE: return 2;
    }
    return 1;
}
void glGetIntegerv(GLenum what, GLint *v)
{
    GLfloat f[16];
    int n = count(what), unit = what == GL_COLOR_CLEAR_VALUE || what == GL_CURRENT_COLOR || what == GL_FOG_COLOR || what == GL_DEPTH_RANGE;
    G->GetFloatv(C, what, f);
    for (int i = 0; i < n; i++) v[i] = unit ? (GLint)(f[i] * 2147483647.0) : (GLint)(f[i] < 0 ? f[i] - 0.5f : f[i] + 0.5f);
}
void glGetDoublev(GLenum what, GLdouble *v)  { GLfloat f[16]; int n = count(what); G->GetFloatv(C, what, f); for (int i = 0; i < n; i++) v[i] = f[i]; }
void glGetBooleanv(GLenum what, GLboolean *v) { GLfloat f[16]; int n = count(what); G->GetFloatv(C, what, f); for (int i = 0; i < n; i++) v[i] = f[i] != 0; }
void glHint(GLenum what, GLenum mode) { (void)what; (void)mode; }
void glFlush(void) {}
void glFinish(void) { if (C && HV_GL_HAS(G, show)) G->finish(C); }

void glLoadMatrixd(const GLdouble *m) { GLfloat f[16]; for (int i = 0; i < 16; i++) f[i] = (GLfloat)m[i]; glLoadMatrixf(f); }
void glMultMatrixd(const GLdouble *m) { GLfloat f[16]; for (int i = 0; i < 16; i++) f[i] = (GLfloat)m[i]; glMultMatrixf(f); }
void glRotated(GLdouble a, GLdouble x, GLdouble y, GLdouble z) { glRotatef((GLfloat)a, (GLfloat)x, (GLfloat)y, (GLfloat)z); }
void glTranslated(GLdouble x, GLdouble y, GLdouble z) { glTranslatef((GLfloat)x, (GLfloat)y, (GLfloat)z); }
void glScaled(GLdouble x, GLdouble y, GLdouble z) { glScalef((GLfloat)x, (GLfloat)y, (GLfloat)z); }
void glOrtho(GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f)
{
    GLdouble m[16] = { 2 / (r - l), 0, 0, 0,  0, 2 / (t - b), 0, 0,  0, 0, -2 / (f - n), 0,
                       -(r + l) / (r - l), -(t + b) / (t - b), -(f + n) / (f - n), 1 };
    glMultMatrixd(m);
}
void glFrustum(GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f)
{
    GLdouble m[16] = { 2 * n / (r - l), 0, 0, 0,  0, 2 * n / (t - b), 0, 0,
                       (r + l) / (r - l), (t + b) / (t - b), -(f + n) / (f - n), -1,  0, 0, -2 * f * n / (f - n), 0 };
    glMultMatrixd(m);
}

void glLightf(GLenum l, GLenum what, GLfloat v)    { GLfloat f[4] = { v, 0, 0, 0 }; glLightfv(l, what, f); }
void glLighti(GLenum l, GLenum what, GLint v)      { glLightf(l, what, (GLfloat)v); }
void glLightModelf(GLenum what, GLfloat v)         { GLfloat f[4] = { v, 0, 0, 0 }; glLightModelfv(what, f); }
void glLightModeli(GLenum what, GLint v)           { glLightModelf(what, (GLfloat)v); }
void glMaterialf(GLenum face, GLenum what, GLfloat v) { GLfloat f[4] = { v, 0, 0, 0 }; glMaterialfv(face, what, f); }
void glMateriali(GLenum face, GLenum what, GLint v) { glMaterialf(face, what, (GLfloat)v); }
void glFogf(GLenum what, GLfloat v)                { GLfloat f[4] = { v, 0, 0, 0 }; glFogfv(what, f); }
void glFogi(GLenum what, GLint v)                  { glFogf(what, (GLfloat)v); }
void glTexParameterf(GLenum t, GLenum what, GLfloat v) { glTexParameteri(t, what, (GLint)v); }
void glTexEnvf(GLenum t, GLenum what, GLfloat v)   { GLfloat f[4] = { v, 0, 0, 0 }; glTexEnvfv(t, what, f); }
void glTexEnvi(GLenum t, GLenum what, GLint v)     { glTexEnvf(t, what, (GLfloat)v); }
void glTexGeni(GLenum k, GLenum what, GLint v)     { GLfloat f[4] = { (GLfloat)v, 0, 0, 0 }; glTexGenfv(k, what, f); }

#define N255(v) ((GLfloat)(v) * (1.0f / 255))
void glVertex2f(GLfloat x, GLfloat y)              { glVertex4f(x, y, 0, 1); }
void glVertex2fv(const GLfloat *v)                 { glVertex4f(v[0], v[1], 0, 1); }
void glVertex2d(GLdouble x, GLdouble y)            { glVertex4f((GLfloat)x, (GLfloat)y, 0, 1); }
void glVertex2i(GLint x, GLint y)                  { glVertex4f((GLfloat)x, (GLfloat)y, 0, 1); }
void glVertex3f(GLfloat x, GLfloat y, GLfloat z)   { glVertex4f(x, y, z, 1); }
void glVertex3fv(const GLfloat *v)                 { glVertex4f(v[0], v[1], v[2], 1); }
void glVertex3d(GLdouble x, GLdouble y, GLdouble z) { glVertex4f((GLfloat)x, (GLfloat)y, (GLfloat)z, 1); }
void glVertex3dv(const GLdouble *v)                { glVertex4f((GLfloat)v[0], (GLfloat)v[1], (GLfloat)v[2], 1); }
void glVertex3i(GLint x, GLint y, GLint z)         { glVertex4f((GLfloat)x, (GLfloat)y, (GLfloat)z, 1); }
void glVertex3s(GLshort x, GLshort y, GLshort z)   { glVertex4f(x, y, z, 1); }
void glVertex3sv(const GLshort *v)                 { glVertex4f(v[0], v[1], v[2], 1); }
void glVertex4fv(const GLfloat *v)                 { glVertex4f(v[0], v[1], v[2], v[3]); }
void glColor3f(GLfloat r, GLfloat g, GLfloat b)    { glColor4f(r, g, b, 1); }
void glColor3fv(const GLfloat *v)                  { glColor4f(v[0], v[1], v[2], 1); }
void glColor3d(GLdouble r, GLdouble g, GLdouble b) { glColor4f((GLfloat)r, (GLfloat)g, (GLfloat)b, 1); }
void glColor3ub(GLubyte r, GLubyte g, GLubyte b)   { glColor4f(N255(r), N255(g), N255(b), 1); }
void glColor3ubv(const GLubyte *v)                 { glColor4f(N255(v[0]), N255(v[1]), N255(v[2]), 1); }
void glColor4fv(const GLfloat *v)                  { glColor4f(v[0], v[1], v[2], v[3]); }
void glColor4d(GLdouble r, GLdouble g, GLdouble b, GLdouble a) { glColor4f((GLfloat)r, (GLfloat)g, (GLfloat)b, (GLfloat)a); }
void glColor4ub(GLubyte r, GLubyte g, GLubyte b, GLubyte a) { glColor4f(N255(r), N255(g), N255(b), N255(a)); }
void glColor4ubv(const GLubyte *v)                 { glColor4f(N255(v[0]), N255(v[1]), N255(v[2]), N255(v[3])); }
void glTexCoord2fv(const GLfloat *v)               { glTexCoord2f(v[0], v[1]); }
void glTexCoord2d(GLdouble s, GLdouble t)          { glTexCoord2f((GLfloat)s, (GLfloat)t); }
void glTexCoord2i(GLint s, GLint t)                { glTexCoord2f((GLfloat)s, (GLfloat)t); }
void glNormal3fv(const GLfloat *v)                 { glNormal3f(v[0], v[1], v[2]); }
void glNormal3d(GLdouble x, GLdouble y, GLdouble z) { glNormal3f((GLfloat)x, (GLfloat)y, (GLfloat)z); }
void glNormal3b(GLbyte x, GLbyte y, GLbyte z)      { glNormal3f((GLfloat)x / 127, (GLfloat)y / 127, (GLfloat)z / 127); }
void glRectf(GLfloat a, GLfloat b, GLfloat c, GLfloat d) { glBegin(GL_QUADS); glVertex2f(a, b); glVertex2f(c, b); glVertex2f(c, d); glVertex2f(a, d); glEnd(); }
void glRecti(GLint a, GLint b, GLint c, GLint d)   { glRectf((GLfloat)a, (GLfloat)b, (GLfloat)c, (GLfloat)d); }

static GLuint g_base;
void glListBase(GLuint base) { g_base = base; }
void glCallLists(GLsizei n, GLenum type, const GLvoid *ids)
{
    for (int i = 0; i < n; i++)
        glCallList(g_base + (type == GL_UNSIGNED_BYTE ? ((const GLubyte *)ids)[i] : type == GL_UNSIGNED_SHORT ? ((const GLushort *)ids)[i] : ((const GLuint *)ids)[i]));
}

/* glu.c -- GL/glu.h: cameras, picking, mipmaps and round shapes. */
#include <GL/glu.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

void gluPerspective(GLdouble fovy, GLdouble aspect, GLdouble n, GLdouble f)
{
    GLdouble t = n * tan(fovy * M_PI / 360), r = t * aspect;
    glFrustum(-r, r, -t, t, n, f);
}
void gluOrtho2D(GLdouble l, GLdouble r, GLdouble b, GLdouble t) { glOrtho(l, r, b, t, -1, 1); }

static void unit(GLdouble *v) { GLdouble l = sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (l > 0) { v[0] /= l; v[1] /= l; v[2] /= l; } }
static void cross(const GLdouble *a, const GLdouble *b, GLdouble *o)
{
    o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0];
}
void gluLookAt(GLdouble ex, GLdouble ey, GLdouble ez, GLdouble x, GLdouble y, GLdouble z, GLdouble ux, GLdouble uy, GLdouble uz)
{
    GLdouble f[3] = { x - ex, y - ey, z - ez }, up[3] = { ux, uy, uz }, s[3], u[3];
    unit(f); cross(f, up, s); unit(s); cross(s, f, u);
    GLdouble m[16] = { s[0], u[0], -f[0], 0,  s[1], u[1], -f[1], 0,  s[2], u[2], -f[2], 0,  0, 0, 0, 1 };
    glMultMatrixd(m);
    glTranslated(-ex, -ey, -ez);
}

static void apply(const GLdouble *m, const GLdouble *v, GLdouble *o) { for (int i = 0; i < 4; i++) o[i] = m[i] * v[0] + m[4 + i] * v[1] + m[8 + i] * v[2] + m[12 + i] * v[3]; }
GLint gluProject(GLdouble x, GLdouble y, GLdouble z, const GLdouble *model, const GLdouble *proj, const GLint *view, GLdouble *wx, GLdouble *wy, GLdouble *wz)
{
    GLdouble a[4] = { x, y, z, 1 }, b[4];
    apply(model, a, b); apply(proj, b, a);
    if (a[3] == 0) return 0;
    *wx = view[0] + (a[0] / a[3] + 1) * view[2] / 2;
    *wy = view[1] + (a[1] / a[3] + 1) * view[3] / 2;
    *wz = (a[2] / a[3] + 1) / 2;
    return 1;
}
static int invert(const GLdouble *m, GLdouble *o)
{
    GLdouble a[4][8];
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { a[i][j] = m[4 * j + i]; a[i][4 + j] = i == j; }
    for (int c = 0; c < 4; c++) {
        int p = c;
        for (int i = c + 1; i < 4; i++) if (fabs(a[i][c]) > fabs(a[p][c])) p = i;
        if (a[p][c] == 0) return 0;
        for (int j = 0; j < 8; j++) { GLdouble t = a[c][j]; a[c][j] = a[p][j]; a[p][j] = t; }
        GLdouble d = a[c][c];
        for (int j = 0; j < 8; j++) a[c][j] /= d;
        for (int i = 0; i < 4; i++) if (i != c) { d = a[i][c]; for (int j = 0; j < 8; j++) a[i][j] -= d * a[c][j]; }
    }
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) o[4 * j + i] = a[i][4 + j];
    return 1;
}
GLint gluUnProject(GLdouble wx, GLdouble wy, GLdouble wz, const GLdouble *model, const GLdouble *proj, const GLint *view, GLdouble *x, GLdouble *y, GLdouble *z)
{
    GLdouble im[16], ip[16], a[4] = { (wx - view[0]) * 2 / view[2] - 1, (wy - view[1]) * 2 / view[3] - 1, wz * 2 - 1, 1 }, b[4];
    if (!invert(model, im) || !invert(proj, ip)) return 0;
    apply(ip, a, b); apply(im, b, a);
    if (a[3] == 0) return 0;
    *x = a[0] / a[3]; *y = a[1] / a[3]; *z = a[2] / a[3];
    return 1;
}

GLint gluBuild2DMipmaps(GLenum target, GLint internal, GLsizei w, GLsizei h, GLenum format, GLenum type, const void *px)
{
    glTexImage2D(target, 0, internal, w, h, 0, format, type, px);
    glGenerateMipmap(target);
    return 0;
}
const GLubyte *gluErrorString(GLenum e)
{
    const char *s = "unknown error";
    switch (e) {
    case GL_NO_ERROR: s = "no error"; break;
    case GL_INVALID_ENUM: s = "invalid enumerant"; break;
    case GL_INVALID_VALUE: s = "invalid value"; break;
    case GL_INVALID_OPERATION: s = "invalid operation"; break;
    case GL_STACK_OVERFLOW: s = "stack overflow"; break;
    case GL_STACK_UNDERFLOW: s = "stack underflow"; break;
    case GL_OUT_OF_MEMORY: s = "out of memory"; break;
    }
    return (const GLubyte *)s;
}

/* ── round shapes ── */
GLUquadric *gluNewQuadric(void)
{
    GLUquadric *q = malloc(sizeof *q);
    if (q) { q->style = GLU_FILL; q->normals = GLU_SMOOTH; q->side = GLU_OUTSIDE; q->tex = 0; }
    return q;
}
void gluDeleteQuadric(GLUquadric *q) { free(q); }
void gluQuadricDrawStyle(GLUquadric *q, GLenum v) { q->style = v; }
void gluQuadricNormals(GLUquadric *q, GLenum v) { q->normals = v; }
void gluQuadricOrientation(GLUquadric *q, GLenum v) { q->side = v; }
void gluQuadricTexture(GLUquadric *q, GLboolean v) { q->tex = v; }

typedef struct { GLfloat p[3], n[3], t[2]; } corner;
static void put(const GLUquadric *q, const corner *c, const GLfloat *n)
{
    GLfloat k = q->side == GLU_INSIDE ? -1.0f : 1.0f;
    if (q->normals != GLU_NONE) glNormal3f(n[0] * k, n[1] * k, n[2] * k);
    if (q->tex) glTexCoord2fv(c->t);
    glVertex3fv(c->p);
}
/* rows of corners (make fills one) to quads; the front is where the normals point */
static void sheet(const GLUquadric *q, int slices, int rows, void (*make)(const GLdouble *k, GLdouble i, GLdouble j, corner *c), const GLdouble *k)
{
    if (slices < 3) slices = 3;
    if (rows < 1) rows = 1;
    int fill = q->style == GLU_FILL;
    if (q->style == GLU_POINT) glBegin(GL_POINTS);
    else if (fill) glBegin(GL_QUADS);
    for (int j = 0; j < rows; j++)
        for (int i = 0; i < slices; i++) {
            corner c[4];
            GLfloat mid[3];
            make(k, (GLdouble)i / slices, (GLdouble)j / rows, &c[0]);
            make(k, (GLdouble)(i + 1) / slices, (GLdouble)j / rows, &c[1]);
            make(k, (GLdouble)(i + 1) / slices, (GLdouble)(j + 1) / rows, &c[2]);
            make(k, (GLdouble)i / slices, (GLdouble)(j + 1) / rows, &c[3]);
            if (q->style == GLU_POINT) { put(q, &c[0], c[0].n); continue; }
            for (int a = 0; a < 3; a++) mid[a] = (c[0].n[a] + c[1].n[a] + c[2].n[a] + c[3].n[a]) / 4;
            if (!fill) glBegin(GL_LINE_LOOP);
            for (int a = 0; a < 4; a++) {
                int b = q->side == GLU_INSIDE ? 3 - a : a;
                put(q, &c[b], q->normals == GLU_FLAT ? mid : c[b].n);
            }
            if (!fill) glEnd();
        }
    if (fill || q->style == GLU_POINT) glEnd();
}
static void ball(const GLdouble *k, GLdouble i, GLdouble j, corner *c)
{
    GLdouble a = i * 2 * M_PI, b = (j - 0.5) * M_PI, r = cos(b);
    c->n[0] = (GLfloat)(-sin(a) * r); c->n[1] = (GLfloat)(cos(a) * r); c->n[2] = (GLfloat)sin(b);
    for (int m = 0; m < 3; m++) c->p[m] = (GLfloat)(c->n[m] * k[0]);
    c->t[0] = (GLfloat)i; c->t[1] = (GLfloat)j;
}
static void tube(const GLdouble *k, GLdouble i, GLdouble j, corner *c)
{
    GLdouble a = i * 2 * M_PI, r = k[0] + (k[1] - k[0]) * j, z = k[2] ? (k[0] - k[1]) / k[2] : 0, l = sqrt(1 + z * z);
    c->n[0] = (GLfloat)(sin(a) / l); c->n[1] = (GLfloat)(cos(a) / l); c->n[2] = (GLfloat)(z / l);
    /* the other way round: seen from outside, corners go to the left */
    c->n[0] = -c->n[0];
    c->p[0] = (GLfloat)(-sin(a) * r); c->p[1] = (GLfloat)(cos(a) * r); c->p[2] = (GLfloat)(k[2] * j);
    c->t[0] = (GLfloat)i; c->t[1] = (GLfloat)j;
}
static void ring(const GLdouble *k, GLdouble i, GLdouble j, corner *c)
{
    GLdouble a = -i * 2 * M_PI, r = k[1] + (k[0] - k[1]) * (1 - j);
    c->n[0] = c->n[1] = 0; c->n[2] = 1;
    c->p[0] = (GLfloat)(sin(a) * r); c->p[1] = (GLfloat)(cos(a) * r); c->p[2] = 0;
    c->t[0] = (GLfloat)(c->p[0] / k[0] / 2 + 0.5); c->t[1] = (GLfloat)(c->p[1] / k[0] / 2 + 0.5);
}
void gluSphere(GLUquadric *q, GLdouble r, GLint slices, GLint stacks) { sheet(q, slices, stacks, ball, &r); }
void gluCylinder(GLUquadric *q, GLdouble b, GLdouble t, GLdouble h, GLint slices, GLint stacks) { GLdouble k[3] = { b, t, h }; sheet(q, slices, stacks, tube, k); }
void gluDisk(GLUquadric *q, GLdouble in, GLdouble out, GLint slices, GLint loops) { GLdouble k[2] = { out, in }; sheet(q, slices, loops, ring, k); }

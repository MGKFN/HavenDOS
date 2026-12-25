/* haven_gl.h -- the 3D part of what HavenDOS and an app agree on (v0.9.20.2).
 *
 * hv_sys->gl(version) gives a table of functions: OpenGL 1.x, drawn by the
 * processor (kernel/gl.c). Every function takes the drawing it belongs to
 * (hv_glctx) first, so several apps can draw 3D at once.
 *
 * RULE, as in haven_abi.h: the table only ever GROWS, at its end.
 *
 * Apps do not use this file. They include <GL/gl.h> and call glEnable() and
 * the rest; sdk/lib/gl.c passes those on. The list below is the only place
 * where the functions are named: the table, the kernel's side of it and the
 * app's side are all made from it. */
#ifndef HAVEN_GL_H
#define HAVEN_GL_H

#include <stddef.h>
#include <stdint.h>
#include "GL/gl.h"

#define HV_GL_VERSION 1

typedef struct hv_glctx hv_glctx;

/* X(what it returns, its name, (its parameters), (their names)); X0: none */
#define HV_GL_LIST(X, X0) \
    X0(GLenum, GetError) \
    X(void, Enable, (GLenum cap), (cap)) \
    X(void, Disable, (GLenum cap), (cap)) \
    X(GLboolean, IsEnabled, (GLenum cap), (cap)) \
    X(void, GetFloatv, (GLenum what, GLfloat *v), (what, v)) \
    X(const GLubyte *, GetString, (GLenum what), (what)) \
    X(void, PushAttrib, (GLbitfield mask), (mask)) \
    X0(void, PopAttrib) \
    /* the picture */ \
    X(void, Clear, (GLbitfield mask), (mask)) \
    X(void, ClearColor, (GLclampf r, GLclampf g, GLclampf b, GLclampf a), (r, g, b, a)) \
    X(void, ClearDepth, (GLclampd d), (d)) \
    X(void, ClearStencil, (GLint s), (s)) \
    X(void, Viewport, (GLint x, GLint y, GLsizei w, GLsizei h), (x, y, w, h)) \
    X(void, Scissor, (GLint x, GLint y, GLsizei w, GLsizei h), (x, y, w, h)) \
    X(void, DepthRange, (GLclampd n, GLclampd f), (n, f)) \
    X(void, DepthFunc, (GLenum f), (f)) \
    X(void, DepthMask, (GLboolean on), (on)) \
    X(void, AlphaFunc, (GLenum f, GLclampf ref), (f, ref)) \
    X(void, BlendFunc, (GLenum s, GLenum d), (s, d)) \
    X(void, ColorMask, (GLboolean r, GLboolean g, GLboolean b, GLboolean a), (r, g, b, a)) \
    X(void, StencilFunc, (GLenum f, GLint ref, GLuint mask), (f, ref, mask)) \
    X(void, StencilOp, (GLenum fail, GLenum zfail, GLenum pass), (fail, zfail, pass)) \
    X(void, StencilMask, (GLuint mask), (mask)) \
    X(void, CullFace, (GLenum face), (face)) \
    X(void, FrontFace, (GLenum dir), (dir)) \
    X(void, ShadeModel, (GLenum mode), (mode)) \
    X(void, PolygonMode, (GLenum face, GLenum mode), (face, mode)) \
    X(void, PolygonOffset, (GLfloat factor, GLfloat units), (factor, units)) \
    X(void, LineWidth, (GLfloat w), (w)) \
    X(void, PointSize, (GLfloat s), (s)) \
    X(void, ReadPixels, (GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, GLvoid *px), (x, y, w, h, format, type, px)) \
    /* matrices */ \
    X(void, MatrixMode, (GLenum mode), (mode)) \
    X0(void, LoadIdentity) \
    X(void, LoadMatrixf, (const GLfloat *m), (m)) \
    X(void, MultMatrixf, (const GLfloat *m), (m)) \
    X0(void, PushMatrix) \
    X0(void, PopMatrix) \
    X(void, Rotatef, (GLfloat angle, GLfloat x, GLfloat y, GLfloat z), (angle, x, y, z)) \
    X(void, Translatef, (GLfloat x, GLfloat y, GLfloat z), (x, y, z)) \
    X(void, Scalef, (GLfloat x, GLfloat y, GLfloat z), (x, y, z)) \
    /* light and fog */ \
    X(void, Lightfv, (GLenum light, GLenum what, const GLfloat *v), (light, what, v)) \
    X(void, LightModelfv, (GLenum what, const GLfloat *v), (what, v)) \
    X(void, Materialfv, (GLenum face, GLenum what, const GLfloat *v), (face, what, v)) \
    X(void, ColorMaterial, (GLenum face, GLenum mode), (face, mode)) \
    X(void, Fogfv, (GLenum what, const GLfloat *v), (what, v)) \
    /* shapes, a corner at a time */ \
    X(void, Begin, (GLenum mode), (mode)) \
    X0(void, End) \
    X(void, Vertex4f, (GLfloat x, GLfloat y, GLfloat z, GLfloat w), (x, y, z, w)) \
    X(void, Color4f, (GLfloat r, GLfloat g, GLfloat b, GLfloat a), (r, g, b, a)) \
    X(void, TexCoord2f, (GLfloat s, GLfloat t), (s, t)) \
    X(void, Normal3f, (GLfloat x, GLfloat y, GLfloat z), (x, y, z)) \
    /* shapes from arrays */ \
    X(void, ArrayPointer, (GLenum array, GLint size, GLenum type, GLsizei stride, const GLvoid *p), (array, size, type, stride, p)) \
    X(void, EnableClientState, (GLenum array), (array)) \
    X(void, DisableClientState, (GLenum array), (array)) \
    X(void, ArrayElement, (GLint i), (i)) \
    X(void, DrawArrays, (GLenum mode, GLint first, GLsizei n), (mode, first, n)) \
    X(void, DrawElements, (GLenum mode, GLsizei n, GLenum type, const GLvoid *index), (mode, n, type, index)) \
    X(void, GenBuffers, (GLsizei n, GLuint *ids), (n, ids)) \
    X(void, DeleteBuffers, (GLsizei n, const GLuint *ids), (n, ids)) \
    X(void, BindBuffer, (GLenum target, GLuint id), (target, id)) \
    X(void, BufferData, (GLenum target, GLsizeiptr size, const GLvoid *data, GLenum usage), (target, size, data, usage)) \
    X(void, BufferSubData, (GLenum target, GLintptr at, GLsizeiptr size, const GLvoid *data), (target, at, size, data)) \
    /* textures */ \
    X(void, GenTextures, (GLsizei n, GLuint *ids), (n, ids)) \
    X(void, DeleteTextures, (GLsizei n, const GLuint *ids), (n, ids)) \
    X(GLboolean, IsTexture, (GLuint id), (id)) \
    X(void, BindTexture, (GLenum target, GLuint id), (target, id)) \
    X(void, TexImage2D, (GLenum target, GLint level, GLint internal, GLsizei w, GLsizei h, GLint border, GLenum format, GLenum type, const GLvoid *px), \
                        (target, level, internal, w, h, border, format, type, px)) \
    X(void, TexSubImage2D, (GLenum target, GLint level, GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, const GLvoid *px), \
                        (target, level, x, y, w, h, format, type, px)) \
    X(void, CopyTexSubImage2D, (GLenum target, GLint level, GLint tx, GLint ty, GLint x, GLint y, GLsizei w, GLsizei h), \
                        (target, level, tx, ty, x, y, w, h)) \
    X(void, GenerateMipmap, (GLenum target), (target)) \
    X(void, TexParameteri, (GLenum target, GLenum what, GLint v), (target, what, v)) \
    X(void, TexEnvfv, (GLenum target, GLenum what, const GLfloat *v), (target, what, v)) \
    X(void, TexGenfv, (GLenum coord, GLenum what, const GLfloat *v), (coord, what, v)) \
    X(void, PixelStorei, (GLenum what, GLint v), (what, v)) \
    /* display lists */ \
    X(GLuint, GenLists, (GLsizei n), (n)) \
    X(void, DeleteLists, (GLuint first, GLsizei n), (first, n)) \
    X(GLboolean, IsList, (GLuint id), (id)) \
    X(void, NewList, (GLuint id, GLenum mode), (id, mode)) \
    X0(void, EndList) \
    X(void, CallList, (GLuint id), (id))

#define HV_GL_ARGS(...) __VA_ARGS__
#define HV_GL_F(ret, name, params, args) ret (*name)(hv_glctx *c, HV_GL_ARGS params);
#define HV_GL_F0(ret, name)              ret (*name)(hv_glctx *c);

typedef struct {
    uint32_t version;                /* HV_GL_VERSION of the system */
    uint32_t size;                   /* sizeof(haven_gl_t) of the system */
    hv_glctx *(*create)(void);       /* 0: no memory */
    void      (*destroy)(hv_glctx *c);
    /* where to draw: 0x00RRGGBB, stride pixels from one row to the next.
       1, or 0 without memory for a depth buffer of that size */
    int32_t   (*target)(hv_glctx *c, uint32_t *px, int32_t w, int32_t h, int32_t stride);
    HV_GL_LIST(HV_GL_F, HV_GL_F0)
    /* From HavenDOS 0.9.21.1 (look at `size`). late(1): the picture need not be
       there before finish(), show() or glReadPixels(), so that shapes can be
       collected and drawn by every core at once. show(): finish, and stretch
       the picture over w * h pixels at `to`. */
    void      (*late)(hv_glctx *c, int32_t on);
    void      (*finish)(hv_glctx *c);
    void      (*show)(hv_glctx *c, uint32_t *to, int32_t w, int32_t h, int32_t stride);
} haven_gl_t;
#define HV_GL_HAS(G, f) ((G)->size >= offsetof(haven_gl_t, f) + sizeof (G)->f)

#endif

/* ring3/glwire.h -- how a 3D app in ring 3 talks to the 3D in the kernel.

   A picture is tens of thousands of gl... calls, far too many for an
   int 0x80 each. So the app's table of 3D functions (ring3/glapp.c, which
   runs in the app's memory with the app's rights) only writes down what was
   called, in glw_state_t.w, and the kernel (shell/glgate.inc) does all of
   it at once: when the app needs an answer, when there is no room left, and
   before any other call where it can matter, such as frame().

   A CALL is one word, its number in the low half and how many words follow
   in the high half, and those words. The kernel copies the words before it
   looks at them and believes none of them. What a call points at comes
   along as a BLOB: 4 words (kind, bytes, address low, address high) and,
   for GLW_HERE, the bytes themselves. GLW_THERE is for what is big: the
   kernel fetches it from the app's memory, and the app's side hands over at
   once, because the app may change it after the call.

   Both sides are built together and never meet another version, so all of
   this can change at any time. An app only sees haven_gl_t. */
#ifndef GLWIRE_H
#define GLWIRE_H
#include <stdint.h>
#define HV_GL_NO_FUNCTIONS
#include "../sdk/include/haven_gl.h"

/* Where the two pieces lie in an app's memory: ring3/glapp.c itself, and
   glw_state_t. In include/vmm.h's window, behind an app's own table
   (include/userland.h). Makefile and Makefile.x64 link glapp.c for GLAPP_AT;
   the kernel checks that they did. */
#ifndef GL_HOSTED
#ifdef __x86_64__
#define GLAPP_AT   0x8004100000ull
#define GLSTATE_AT 0x8004200000ull
#else
#define GLAPP_AT   0x44100000u
#define GLSTATE_AT 0x44200000u
#endif
#endif
#define GLW_SYS     0x200                        /* eax of the int 0x80 that hands over */
#define GLW_SYS_ASM "0x200"

#define GLW_CTX    4                             /* drawings of one app */
#define GLW_WORDS  65536u                        /* 256 KB of calls */
#define GLW_INLINE 16384u                        /* a blob up to here travels along */
#define GLW_BLOB   (64u << 20)                   /* and this is the most of any */
#define GLW_IDS    64                            /* names in one call */
#define GLW_COUNT  (16 << 20)                    /* corners in one draw */

typedef union { float f; int32_t i; uint32_t u; } glw_word_t;

typedef struct {                                 /* glPixelStorei, one direction */
    int32_t row, rows, pixels, align;
} glw_store_t;

typedef struct {                                 /* what the app's side has to know of a context */
    uint32_t bind, ibind;
    glw_store_t unpack;
    struct { int32_t size, stride; uint32_t type; const uint8_t *p; int on, buf; } arr[4];
} glw_ctx_t;

typedef struct {
    uint32_t  n;                                 /* words waiting; the kernel makes it 0 */
    int32_t   cur;                               /* the context they are for */
    uint32_t  ans[16];                           /* the kernel's answers */
    char      str[4][256];                       /* glGetString's */
    glw_ctx_t ctx[GLW_CTX];
    uint32_t  w[GLW_WORDS];
} glw_state_t;

/* The calls that are nothing but numbers: name, words, parameters, how they
   are written down, how they are read. Everything else is by hand. */
#define GLW_I(x) { .i = (int32_t)(x) }
#define GLW_U(x) { .u = (uint32_t)(x) }
#define GLW_F(x) { .f = (float)(x) }
#define GLW_P(...) __VA_ARGS__
#define GLW_PLAIN(X) \
    X(Enable, 1, (GLenum a), (GLW_U(a)), (w[0].u)) \
    X(Disable, 1, (GLenum a), (GLW_U(a)), (w[0].u)) \
    X(PushAttrib, 1, (GLbitfield a), (GLW_U(a)), (w[0].u)) \
    X(Clear, 1, (GLbitfield a), (GLW_U(a)), (w[0].u)) \
    X(ClearColor, 4, (GLclampf r, GLclampf g, GLclampf b, GLclampf a), (GLW_F(r), GLW_F(g), GLW_F(b), GLW_F(a)), (w[0].f, w[1].f, w[2].f, w[3].f)) \
    X(ClearDepth, 1, (GLclampd d), (GLW_F(d)), (w[0].f)) \
    X(ClearStencil, 1, (GLint s), (GLW_I(s)), (w[0].i)) \
    X(Viewport, 4, (GLint x, GLint y, GLsizei v, GLsizei h), (GLW_I(x), GLW_I(y), GLW_I(v), GLW_I(h)), (w[0].i, w[1].i, w[2].i, w[3].i)) \
    X(Scissor, 4, (GLint x, GLint y, GLsizei v, GLsizei h), (GLW_I(x), GLW_I(y), GLW_I(v), GLW_I(h)), (w[0].i, w[1].i, w[2].i, w[3].i)) \
    X(DepthRange, 2, (GLclampd n, GLclampd f), (GLW_F(n), GLW_F(f)), (w[0].f, w[1].f)) \
    X(DepthFunc, 1, (GLenum a), (GLW_U(a)), (w[0].u)) \
    X(DepthMask, 1, (GLboolean a), (GLW_U(a)), ((GLboolean)w[0].u)) \
    X(AlphaFunc, 2, (GLenum a, GLclampf r), (GLW_U(a), GLW_F(r)), (w[0].u, w[1].f)) \
    X(BlendFunc, 2, (GLenum a, GLenum b), (GLW_U(a), GLW_U(b)), (w[0].u, w[1].u)) \
    X(ColorMask, 4, (GLboolean r, GLboolean g, GLboolean b, GLboolean a), (GLW_U(r), GLW_U(g), GLW_U(b), GLW_U(a)), ((GLboolean)w[0].u, (GLboolean)w[1].u, (GLboolean)w[2].u, (GLboolean)w[3].u)) \
    X(StencilFunc, 3, (GLenum a, GLint r, GLuint m), (GLW_U(a), GLW_I(r), GLW_U(m)), (w[0].u, w[1].i, w[2].u)) \
    X(StencilOp, 3, (GLenum a, GLenum b, GLenum d), (GLW_U(a), GLW_U(b), GLW_U(d)), (w[0].u, w[1].u, w[2].u)) \
    X(StencilMask, 1, (GLuint a), (GLW_U(a)), (w[0].u)) \
    X(CullFace, 1, (GLenum a), (GLW_U(a)), (w[0].u)) \
    X(FrontFace, 1, (GLenum a), (GLW_U(a)), (w[0].u)) \
    X(ShadeModel, 1, (GLenum a), (GLW_U(a)), (w[0].u)) \
    X(PolygonMode, 2, (GLenum a, GLenum b), (GLW_U(a), GLW_U(b)), (w[0].u, w[1].u)) \
    X(PolygonOffset, 2, (GLfloat a, GLfloat b), (GLW_F(a), GLW_F(b)), (w[0].f, w[1].f)) \
    X(LineWidth, 1, (GLfloat a), (GLW_F(a)), (w[0].f)) \
    X(PointSize, 1, (GLfloat a), (GLW_F(a)), (w[0].f)) \
    X(MatrixMode, 1, (GLenum a), (GLW_U(a)), (w[0].u)) \
    X(Rotatef, 4, (GLfloat a, GLfloat x, GLfloat y, GLfloat z), (GLW_F(a), GLW_F(x), GLW_F(y), GLW_F(z)), (w[0].f, w[1].f, w[2].f, w[3].f)) \
    X(Translatef, 3, (GLfloat x, GLfloat y, GLfloat z), (GLW_F(x), GLW_F(y), GLW_F(z)), (w[0].f, w[1].f, w[2].f)) \
    X(Scalef, 3, (GLfloat x, GLfloat y, GLfloat z), (GLW_F(x), GLW_F(y), GLW_F(z)), (w[0].f, w[1].f, w[2].f)) \
    X(ColorMaterial, 2, (GLenum a, GLenum b), (GLW_U(a), GLW_U(b)), (w[0].u, w[1].u)) \
    X(Begin, 1, (GLenum a), (GLW_U(a)), (w[0].u)) \
    X(Vertex4f, 4, (GLfloat x, GLfloat y, GLfloat z, GLfloat v), (GLW_F(x), GLW_F(y), GLW_F(z), GLW_F(v)), (w[0].f, w[1].f, w[2].f, w[3].f)) \
    X(Color4f, 4, (GLfloat r, GLfloat g, GLfloat b, GLfloat a), (GLW_F(r), GLW_F(g), GLW_F(b), GLW_F(a)), (w[0].f, w[1].f, w[2].f, w[3].f)) \
    X(TexCoord2f, 2, (GLfloat s, GLfloat t), (GLW_F(s), GLW_F(t)), (w[0].f, w[1].f)) \
    X(Normal3f, 3, (GLfloat x, GLfloat y, GLfloat z), (GLW_F(x), GLW_F(y), GLW_F(z)), (w[0].f, w[1].f, w[2].f)) \
    X(BindTexture, 2, (GLenum t, GLuint i), (GLW_U(t), GLW_U(i)), (w[0].u, w[1].u)) \
    X(CopyTexSubImage2D, 8, (GLenum t, GLint l, GLint a, GLint b, GLint x, GLint y, GLsizei v, GLsizei h), \
        (GLW_U(t), GLW_I(l), GLW_I(a), GLW_I(b), GLW_I(x), GLW_I(y), GLW_I(v), GLW_I(h)), (w[0].u, w[1].i, w[2].i, w[3].i, w[4].i, w[5].i, w[6].i, w[7].i)) \
    X(GenerateMipmap, 1, (GLenum a), (GLW_U(a)), (w[0].u)) \
    X(TexParameteri, 3, (GLenum t, GLenum a, GLint v), (GLW_U(t), GLW_U(a), GLW_I(v)), (w[0].u, w[1].u, w[2].i)) \
    X(DeleteLists, 2, (GLuint a, GLsizei n), (GLW_U(a), GLW_I(n)), (w[0].u, w[1].i)) \
    X(NewList, 2, (GLuint a, GLenum m), (GLW_U(a), GLW_U(m)), (w[0].u, w[1].u)) \
    X(CallList, 1, (GLuint a), (GLW_U(a)), (w[0].u))
#define GLW_PLAIN0(X) X(PopAttrib) X(LoadIdentity) X(PushMatrix) X(PopMatrix) X(End) X(EndList)

#define GLW_ENUM(name, ...) GLW_##name,
enum {
    GLW_NONE,
    GLW_PLAIN(GLW_ENUM) GLW_PLAIN0(GLW_ENUM)
    /* by hand */
    GLW_CONTEXT, GLW_ERR,
    GLW_LoadMatrixf, GLW_MultMatrixf,
    GLW_Lightfv, GLW_LightModelfv, GLW_Materialfv, GLW_Fogfv, GLW_TexEnvfv, GLW_TexGenfv,
    GLW_ArrayPointer, GLW_ClientState, GLW_BindBuffer, GLW_DeleteBuffers, GLW_DeleteTextures,
    GLW_BufferData, GLW_BufferSubData, GLW_TexImage2D, GLW_TexSubImage2D, GLW_PixelStorei, GLW_DRAW, GLW_LATE,
    /* and these have an answer */
    GLW_CREATE, GLW_DESTROY, GLW_TARGET,
    GLW_GetError, GLW_IsEnabled, GLW_GetFloatv, GLW_GetString, GLW_ReadPixels,
    GLW_GenBuffers, GLW_GenTextures, GLW_IsTexture, GLW_GenLists, GLW_IsList,
    GLW_FINISH, GLW_SHOW
};
enum { GLW_NULL, GLW_HERE, GLW_THERE };          /* a blob's kind */
enum { GLW_ARRAYS, GLW_ELEMENTS_BUF, GLW_ELEMENTS, GLW_ELEMENT };          /* a draw's */

/* ── what both sides work out ─────────────────────────────────────── */

static inline int glw_type(uint32_t t)
{
    switch (t) {
    case GL_BYTE: case GL_UNSIGNED_BYTE: return 1;
    case GL_SHORT: case GL_UNSIGNED_SHORT: return 2;
    case GL_INT: case GL_UNSIGNED_INT: case GL_FLOAT: return 4;
    case GL_DOUBLE: return 8;
    }
    return 0;
}
static inline int glw_index(uint32_t t) { return t == GL_UNSIGNED_BYTE ? 1 : t == GL_UNSIGNED_SHORT ? 2 : t == GL_UNSIGNED_INT ? 4 : 0; }
static inline int glw_array(uint32_t a)
{
    return a == GL_VERTEX_ARRAY ? 0 : a == GL_NORMAL_ARRAY ? 1 : a == GL_COLOR_ARRAY ? 2 : a == GL_TEXTURE_COORD_ARRAY ? 3 : -1;
}
/* numbers behind a ...fv() */
static inline int glw_params(uint32_t what)
{
    switch (what) {
    case GL_AMBIENT: case GL_DIFFUSE: case GL_SPECULAR: case GL_POSITION: case GL_EMISSION: case GL_AMBIENT_AND_DIFFUSE:
    case GL_FOG_COLOR: case GL_LIGHT_MODEL_AMBIENT: case GL_TEXTURE_ENV_COLOR: case GL_OBJECT_PLANE: case GL_EYE_PLANE: return 4;
    case GL_SPOT_DIRECTION: return 3;
    }
    return 1;
}
/* numbers glGetFloatv gives */
static inline int glw_gives(uint32_t what)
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
/* bytes of a pixel; 0: there is no such pixel. kernel/gl.c's px_size(). */
static inline int glw_pixel(uint32_t f, uint32_t t)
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
/* Bytes from the pointer an app gives to the end of the last pixel, n bytes
   each. More than GLW_BLOB: too much, and maybe not the exact number. */
static inline uint32_t glw_image(const glw_store_t *s, int32_t w, int32_t h, int n)
{
    if (w <= 0 || h <= 0) return 0;
    uint64_t row = (uint64_t)(uint32_t)(s->row ? s->row : w) * (uint32_t)n, al = (uint32_t)s->align;
    if (row > GLW_BLOB || s->pixels > (int32_t)GLW_BLOB) return GLW_BLOB + 1;
    row = (row + al - 1) & ~(al - 1);
    uint64_t rows = (uint64_t)(uint32_t)s->rows + (uint32_t)h - 1;
    if (rows > GLW_BLOB) return GLW_BLOB + 1;
    uint64_t all = rows * row + (uint64_t)(uint32_t)s->pixels * (uint32_t)n + (uint64_t)(uint32_t)w * (uint32_t)n;
    return all > GLW_BLOB ? GLW_BLOB + 1 : (uint32_t)all;
}
/* glPixelStorei, kept as kernel/gl.c keeps it */
static inline void glw_store(glw_store_t *unpack, glw_store_t *pack, uint32_t what, int32_t v)
{
    if (v < 0) return;
    int ok = v == 1 || v == 2 || v == 4 || v == 8;
    switch (what) {
    case GL_UNPACK_ROW_LENGTH: unpack->row = v; break;
    case GL_UNPACK_SKIP_ROWS: unpack->rows = v; break;
    case GL_UNPACK_SKIP_PIXELS: unpack->pixels = v; break;
    case GL_UNPACK_ALIGNMENT: if (ok) unpack->align = v; break;
    case GL_PACK_ROW_LENGTH: pack->row = v; break;
    case GL_PACK_SKIP_ROWS: pack->rows = v; break;
    case GL_PACK_SKIP_PIXELS: pack->pixels = v; break;
    case GL_PACK_ALIGNMENT: if (ok) pack->align = v; break;
    }
}
#endif

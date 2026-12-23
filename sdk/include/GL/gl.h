/* GL/gl.h -- OpenGL 1.x for HavenDOS apps (SDK, v0.9.20.2).
 *
 *     #include <haven.h>
 *     #include <GL/gl.h>
 *     #include <GL/glu.h>
 *
 *     while (hv_tick(&in)) {
 *         if (!hv_gl_begin()) break;       // 3D goes to the window from here
 *         glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
 *         ...
 *         hv_gl_end();                     // hv_text() and the rest go on top
 *     }
 *
 * HavenDOS draws this with the processor, so it works on every PC. What is
 * there: glBegin and glEnd, vertex arrays and buffers, display lists, the
 * matrix stacks, eight lights, fog, textures of any size with mipmaps,
 * alpha test, blending, depth and stencil. What is not: shaders, more than
 * one texture at a time, 1D and 3D textures, clip planes, feedback and
 * selection, evaluators, glDrawPixels. The numbers and the meaning are the
 * standard's; a call that is not here does not link. */
#ifndef HAVEN_GL_GL_H
#define HAVEN_GL_GL_H

typedef unsigned int   GLenum;
typedef unsigned char  GLboolean;
typedef unsigned int   GLbitfield;
typedef void           GLvoid;
typedef signed char    GLbyte;
typedef short          GLshort;
typedef int            GLint;
typedef unsigned char  GLubyte;
typedef unsigned short GLushort;
typedef unsigned int   GLuint;
typedef int            GLsizei;
typedef float          GLfloat;
typedef float          GLclampf;
typedef double         GLdouble;
typedef double         GLclampd;
typedef __INTPTR_TYPE__ GLintptr;
typedef __INTPTR_TYPE__ GLsizeiptr;
typedef char           GLchar;

#define GL_VERSION_1_1 1
#define GL_FALSE 0
#define GL_TRUE  1
#define GL_NONE  0

/* types */
#define GL_BYTE                         0x1400
#define GL_UNSIGNED_BYTE                0x1401
#define GL_SHORT                        0x1402
#define GL_UNSIGNED_SHORT               0x1403
#define GL_INT                          0x1404
#define GL_UNSIGNED_INT                 0x1405
#define GL_FLOAT                        0x1406
#define GL_DOUBLE                       0x140A
#define GL_UNSIGNED_SHORT_5_6_5         0x8363
#define GL_UNSIGNED_SHORT_4_4_4_4       0x8033
#define GL_UNSIGNED_SHORT_5_5_5_1       0x8034
#define GL_UNSIGNED_SHORT_1_5_5_5_REV   0x8366
#define GL_UNSIGNED_INT_8_8_8_8         0x8035
#define GL_UNSIGNED_INT_8_8_8_8_REV     0x8367
/* errors */
#define GL_NO_ERROR                     0
#define GL_INVALID_ENUM                 0x0500
#define GL_INVALID_VALUE                0x0501
#define GL_INVALID_OPERATION            0x0502
#define GL_STACK_OVERFLOW               0x0503
#define GL_STACK_UNDERFLOW              0x0504
#define GL_OUT_OF_MEMORY                0x0505
/* shapes */
#define GL_POINTS                       0x0000
#define GL_LINES                        0x0001
#define GL_LINE_LOOP                    0x0002
#define GL_LINE_STRIP                   0x0003
#define GL_TRIANGLES                    0x0004
#define GL_TRIANGLE_STRIP               0x0005
#define GL_TRIANGLE_FAN                 0x0006
#define GL_QUADS                        0x0007
#define GL_QUAD_STRIP                   0x0008
#define GL_POLYGON                      0x0009
/* buffers */
#define GL_DEPTH_BUFFER_BIT             0x00000100
#define GL_STENCIL_BUFFER_BIT           0x00000400
#define GL_COLOR_BUFFER_BIT             0x00004000
/* glEnable */
#define GL_ALPHA_TEST                   0x0BC0
#define GL_BLEND                        0x0BE2
#define GL_COLOR_MATERIAL               0x0B57
#define GL_CULL_FACE                    0x0B44
#define GL_DEPTH_TEST                   0x0B71
#define GL_DITHER                       0x0BD0
#define GL_FOG                          0x0B60
#define GL_LIGHTING                     0x0B50
#define GL_LIGHT0                       0x4000
#define GL_LIGHT1                       (GL_LIGHT0 + 1)
#define GL_LIGHT2                       (GL_LIGHT0 + 2)
#define GL_LIGHT3                       (GL_LIGHT0 + 3)
#define GL_LIGHT4                       (GL_LIGHT0 + 4)
#define GL_LIGHT5                       (GL_LIGHT0 + 5)
#define GL_LIGHT6                       (GL_LIGHT0 + 6)
#define GL_LIGHT7                       (GL_LIGHT0 + 7)
#define GL_LINE_SMOOTH                  0x0B20
#define GL_LINE_STIPPLE                 0x0B24
#define GL_MULTISAMPLE                  0x809D
#define GL_NORMALIZE                    0x0BA1
#define GL_RESCALE_NORMAL               0x803A
#define GL_POINT_SMOOTH                 0x0B10
#define GL_POLYGON_OFFSET_FILL          0x8037
#define GL_POLYGON_OFFSET_LINE          0x2A02
#define GL_POLYGON_OFFSET_POINT         0x2A01
#define GL_POLYGON_SMOOTH               0x0B41
#define GL_SCISSOR_TEST                 0x0C11
#define GL_STENCIL_TEST                 0x0B90
#define GL_TEXTURE_1D                   0x0DE0
#define GL_TEXTURE_2D                   0x0DE1
#define GL_TEXTURE_GEN_S                0x0C60
#define GL_TEXTURE_GEN_T                0x0C61
#define GL_TEXTURE_GEN_R                0x0C62
#define GL_TEXTURE_GEN_Q                0x0C63
/* comparing */
#define GL_NEVER                        0x0200
#define GL_LESS                         0x0201
#define GL_EQUAL                        0x0202
#define GL_LEQUAL                       0x0203
#define GL_GREATER                      0x0204
#define GL_NOTEQUAL                     0x0205
#define GL_GEQUAL                       0x0206
#define GL_ALWAYS                       0x0207
/* blending */
#define GL_ZERO                         0
#define GL_ONE                          1
#define GL_SRC_COLOR                    0x0300
#define GL_ONE_MINUS_SRC_COLOR          0x0301
#define GL_SRC_ALPHA                    0x0302
#define GL_ONE_MINUS_SRC_ALPHA          0x0303
#define GL_DST_ALPHA                    0x0304
#define GL_ONE_MINUS_DST_ALPHA          0x0305
#define GL_DST_COLOR                    0x0306
#define GL_ONE_MINUS_DST_COLOR          0x0307
#define GL_SRC_ALPHA_SATURATE           0x0308
/* stencil */
#define GL_KEEP                         0x1E00
#define GL_REPLACE                      0x1E01
#define GL_INCR                         0x1E02
#define GL_DECR                         0x1E03
#define GL_INVERT                       0x150A
#define GL_INCR_WRAP                    0x8507
#define GL_DECR_WRAP                    0x8508
/* faces */
#define GL_FRONT                        0x0404
#define GL_BACK                         0x0405
#define GL_FRONT_AND_BACK               0x0408
#define GL_CW                           0x0900
#define GL_CCW                          0x0901
#define GL_POINT                        0x1B00
#define GL_LINE                         0x1B01
#define GL_FILL                         0x1B02
#define GL_FLAT                         0x1D00
#define GL_SMOOTH                       0x1D01
/* matrices */
#define GL_MODELVIEW                    0x1700
#define GL_PROJECTION                   0x1701
#define GL_TEXTURE                      0x1702
/* light */
#define GL_AMBIENT                      0x1200
#define GL_DIFFUSE                      0x1201
#define GL_SPECULAR                     0x1202
#define GL_POSITION                     0x1203
#define GL_SPOT_DIRECTION               0x1204
#define GL_SPOT_EXPONENT                0x1205
#define GL_SPOT_CUTOFF                  0x1206
#define GL_CONSTANT_ATTENUATION         0x1207
#define GL_LINEAR_ATTENUATION           0x1208
#define GL_QUADRATIC_ATTENUATION        0x1209
#define GL_EMISSION                     0x1600
#define GL_SHININESS                    0x1601
#define GL_AMBIENT_AND_DIFFUSE          0x1602
#define GL_LIGHT_MODEL_AMBIENT          0x0B53
#define GL_LIGHT_MODEL_LOCAL_VIEWER     0x0B51
#define GL_LIGHT_MODEL_TWO_SIDE         0x0B52
/* fog */
#define GL_FOG_MODE                     0x0B65
#define GL_FOG_DENSITY                  0x0B62
#define GL_FOG_START                    0x0B63
#define GL_FOG_END                      0x0B64
#define GL_FOG_COLOR                    0x0B66
#define GL_FOG_INDEX                    0x0B61
#define GL_EXP                          0x0800
#define GL_EXP2                         0x0801
/* pictures */
#define GL_ALPHA                        0x1906
#define GL_RGB                          0x1907
#define GL_RGBA                         0x1908
#define GL_BGR                          0x80E0
#define GL_BGRA                         0x80E1
#define GL_LUMINANCE                    0x1909
#define GL_LUMINANCE_ALPHA              0x190A
#define GL_INTENSITY                    0x8049
#define GL_RED                          0x1903
#define GL_DEPTH_COMPONENT              0x1902
#define GL_ALPHA8                       0x803C
#define GL_LUMINANCE8                   0x8040
#define GL_LUMINANCE8_ALPHA8            0x8045
#define GL_INTENSITY8                   0x804B
#define GL_RGB4                         0x804F
#define GL_RGB5                         0x8050
#define GL_RGB8                         0x8051
#define GL_RGBA2                        0x8055
#define GL_RGBA4                        0x8056
#define GL_RGB5_A1                      0x8057
#define GL_RGBA8                        0x8058
#define GL_UNPACK_ROW_LENGTH            0x0CF2
#define GL_UNPACK_SKIP_ROWS             0x0CF3
#define GL_UNPACK_SKIP_PIXELS           0x0CF4
#define GL_UNPACK_ALIGNMENT             0x0CF5
#define GL_PACK_ROW_LENGTH              0x0D02
#define GL_PACK_SKIP_ROWS               0x0D03
#define GL_PACK_SKIP_PIXELS             0x0D04
#define GL_PACK_ALIGNMENT               0x0D05
/* textures */
#define GL_TEXTURE_MAG_FILTER           0x2800
#define GL_TEXTURE_MIN_FILTER           0x2801
#define GL_TEXTURE_WRAP_S               0x2802
#define GL_TEXTURE_WRAP_T               0x2803
#define GL_GENERATE_MIPMAP              0x8191
#define GL_TEXTURE_BASE_LEVEL           0x813C
#define GL_TEXTURE_MAX_LEVEL            0x813D
#define GL_NEAREST                      0x2600
#define GL_LINEAR                       0x2601
#define GL_NEAREST_MIPMAP_NEAREST       0x2700
#define GL_LINEAR_MIPMAP_NEAREST        0x2701
#define GL_NEAREST_MIPMAP_LINEAR        0x2702
#define GL_LINEAR_MIPMAP_LINEAR         0x2703
#define GL_REPEAT                       0x2901
#define GL_CLAMP                        0x2900
#define GL_CLAMP_TO_EDGE                0x812F
#define GL_MIRRORED_REPEAT              0x8370
#define GL_TEXTURE_ENV                  0x2300
#define GL_TEXTURE_ENV_MODE             0x2200
#define GL_TEXTURE_ENV_COLOR            0x2201
#define GL_MODULATE                     0x2100
#define GL_DECAL                        0x2101
#define GL_ADD                          0x0104
#define GL_S                            0x2000
#define GL_T                            0x2001
#define GL_R                            0x2002
#define GL_Q                            0x2003
#define GL_TEXTURE_GEN_MODE             0x2500
#define GL_OBJECT_PLANE                 0x2501
#define GL_EYE_PLANE                    0x2502
#define GL_OBJECT_LINEAR                0x2401
#define GL_EYE_LINEAR                   0x2400
#define GL_SPHERE_MAP                   0x2402
/* arrays */
#define GL_VERTEX_ARRAY                 0x8074
#define GL_NORMAL_ARRAY                 0x8075
#define GL_COLOR_ARRAY                  0x8076
#define GL_TEXTURE_COORD_ARRAY          0x8078
#define GL_ARRAY_BUFFER                 0x8892
#define GL_ELEMENT_ARRAY_BUFFER         0x8893
#define GL_STREAM_DRAW                  0x88E0
#define GL_STATIC_DRAW                  0x88E4
#define GL_DYNAMIC_DRAW                 0x88E8
/* display lists */
#define GL_COMPILE                      0x1300
#define GL_COMPILE_AND_EXECUTE          0x1301
/* glPushAttrib */
#define GL_CURRENT_BIT                  0x00000001
#define GL_POINT_BIT                    0x00000002
#define GL_LINE_BIT                     0x00000004
#define GL_POLYGON_BIT                  0x00000008
#define GL_LIGHTING_BIT                 0x00000040
#define GL_FOG_BIT                      0x00000080
#define GL_VIEWPORT_BIT                 0x00000800
#define GL_TRANSFORM_BIT                0x00001000
#define GL_ENABLE_BIT                   0x00002000
#define GL_TEXTURE_BIT                  0x00040000
#define GL_SCISSOR_BIT                  0x00080000
#define GL_LIST_BIT                     0x00020000
#define GL_ALL_ATTRIB_BITS              0xFFFFFFFF
/* glGet */
#define GL_VENDOR                       0x1F00
#define GL_RENDERER                     0x1F01
#define GL_VERSION                      0x1F02
#define GL_EXTENSIONS                   0x1F03
#define GL_CURRENT_COLOR                0x0B00
#define GL_CURRENT_NORMAL               0x0B02
#define GL_CURRENT_TEXTURE_COORDS       0x0B03
#define GL_POINT_SIZE                   0x0B11
#define GL_LINE_WIDTH                   0x0B21
#define GL_POLYGON_MODE                 0x0B40
#define GL_CULL_FACE_MODE               0x0B45
#define GL_FRONT_FACE                   0x0B46
#define GL_SHADE_MODEL                  0x0B54
#define GL_DEPTH_RANGE                  0x0B70
#define GL_DEPTH_WRITEMASK              0x0B72
#define GL_DEPTH_CLEAR_VALUE            0x0B73
#define GL_DEPTH_FUNC                   0x0B74
#define GL_MATRIX_MODE                  0x0BA0
#define GL_VIEWPORT                     0x0BA2
#define GL_MODELVIEW_STACK_DEPTH        0x0BA3
#define GL_PROJECTION_STACK_DEPTH       0x0BA4
#define GL_MODELVIEW_MATRIX             0x0BA6
#define GL_PROJECTION_MATRIX            0x0BA7
#define GL_TEXTURE_MATRIX               0x0BA8
#define GL_ALPHA_TEST_FUNC              0x0BC1
#define GL_ALPHA_TEST_REF               0x0BC2
#define GL_BLEND_DST                    0x0BE0
#define GL_BLEND_SRC                    0x0BE1
#define GL_SCISSOR_BOX                  0x0C10
#define GL_COLOR_CLEAR_VALUE            0x0C22
#define GL_COLOR_WRITEMASK              0x0C23
#define GL_MAX_LIGHTS                   0x0D31
#define GL_MAX_TEXTURE_SIZE             0x0D33
#define GL_MAX_MODELVIEW_STACK_DEPTH    0x0D36
#define GL_MAX_PROJECTION_STACK_DEPTH   0x0D38
#define GL_MAX_TEXTURE_STACK_DEPTH      0x0D39
#define GL_MAX_VIEWPORT_DIMS            0x0D3A
#define GL_RED_BITS                     0x0D52
#define GL_GREEN_BITS                   0x0D53
#define GL_BLUE_BITS                    0x0D54
#define GL_ALPHA_BITS                   0x0D55
#define GL_DEPTH_BITS                   0x0D56
#define GL_STENCIL_BITS                 0x0D57
#define GL_TEXTURE_BINDING_2D           0x8069
#define GL_ARRAY_BUFFER_BINDING         0x8894
#define GL_ELEMENT_ARRAY_BUFFER_BINDING 0x8895
#define GL_MAX_TEXTURE_UNITS            0x84E2
#define GL_LIST_INDEX                   0x0B33
/* glHint: taken, and without effect */
#define GL_PERSPECTIVE_CORRECTION_HINT  0x0C50
#define GL_POINT_SMOOTH_HINT            0x0C51
#define GL_LINE_SMOOTH_HINT             0x0C52
#define GL_POLYGON_SMOOTH_HINT          0x0C53
#define GL_FOG_HINT                     0x0C54
#define GL_GENERATE_MIPMAP_HINT         0x8192
#define GL_DONT_CARE                    0x1100
#define GL_FASTEST                      0x1101
#define GL_NICEST                       0x1102

#ifndef HV_GL_NO_FUNCTIONS             /* kernel/gl.c only wants the numbers */
#ifdef __cplusplus
extern "C" {
#endif

GLenum glGetError(void);
void glEnable(GLenum cap);
void glDisable(GLenum cap);
GLboolean glIsEnabled(GLenum cap);
void glGetFloatv(GLenum what, GLfloat *v);
void glGetIntegerv(GLenum what, GLint *v);
void glGetDoublev(GLenum what, GLdouble *v);
void glGetBooleanv(GLenum what, GLboolean *v);
const GLubyte *glGetString(GLenum what);
void glPushAttrib(GLbitfield mask);
void glPopAttrib(void);
void glHint(GLenum what, GLenum mode);
void glFlush(void);
void glFinish(void);

/* the picture */
void glClear(GLbitfield mask);
void glClearColor(GLclampf r, GLclampf g, GLclampf b, GLclampf a);
void glClearDepth(GLclampd d);
void glClearStencil(GLint s);
void glViewport(GLint x, GLint y, GLsizei w, GLsizei h);
void glScissor(GLint x, GLint y, GLsizei w, GLsizei h);
void glDepthRange(GLclampd n, GLclampd f);
void glDepthFunc(GLenum f);
void glDepthMask(GLboolean on);
void glAlphaFunc(GLenum f, GLclampf ref);
void glBlendFunc(GLenum s, GLenum d);
void glColorMask(GLboolean r, GLboolean g, GLboolean b, GLboolean a);
void glStencilFunc(GLenum f, GLint ref, GLuint mask);
void glStencilOp(GLenum fail, GLenum zfail, GLenum pass);
void glStencilMask(GLuint mask);
void glCullFace(GLenum face);
void glFrontFace(GLenum dir);
void glShadeModel(GLenum mode);
void glPolygonMode(GLenum face, GLenum mode);
void glPolygonOffset(GLfloat factor, GLfloat units);
void glLineWidth(GLfloat w);
void glPointSize(GLfloat s);
/* GL_RGB, GL_RGBA, GL_BGR or GL_BGRA in GL_UNSIGNED_BYTE, or GL_DEPTH_COMPONENT in GL_FLOAT */
void glReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, GLvoid *px);

/* matrices */
void glMatrixMode(GLenum mode);
void glLoadIdentity(void);
void glLoadMatrixf(const GLfloat *m);
void glLoadMatrixd(const GLdouble *m);
void glMultMatrixf(const GLfloat *m);
void glMultMatrixd(const GLdouble *m);
void glPushMatrix(void);
void glPopMatrix(void);
void glRotatef(GLfloat angle, GLfloat x, GLfloat y, GLfloat z);
void glRotated(GLdouble angle, GLdouble x, GLdouble y, GLdouble z);
void glTranslatef(GLfloat x, GLfloat y, GLfloat z);
void glTranslated(GLdouble x, GLdouble y, GLdouble z);
void glScalef(GLfloat x, GLfloat y, GLfloat z);
void glScaled(GLdouble x, GLdouble y, GLdouble z);
void glOrtho(GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f);
void glFrustum(GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f);

/* light and fog */
void glLightf(GLenum light, GLenum what, GLfloat v);
void glLightfv(GLenum light, GLenum what, const GLfloat *v);
void glLighti(GLenum light, GLenum what, GLint v);
void glLightModelf(GLenum what, GLfloat v);
void glLightModelfv(GLenum what, const GLfloat *v);
void glLightModeli(GLenum what, GLint v);
void glMaterialf(GLenum face, GLenum what, GLfloat v);
void glMaterialfv(GLenum face, GLenum what, const GLfloat *v);
void glMateriali(GLenum face, GLenum what, GLint v);
void glColorMaterial(GLenum face, GLenum mode);
void glFogf(GLenum what, GLfloat v);
void glFogfv(GLenum what, const GLfloat *v);
void glFogi(GLenum what, GLint v);

/* shapes, a corner at a time */
void glBegin(GLenum mode);
void glEnd(void);
void glVertex2f(GLfloat x, GLfloat y);
void glVertex2fv(const GLfloat *v);
void glVertex2d(GLdouble x, GLdouble y);
void glVertex2i(GLint x, GLint y);
void glVertex3f(GLfloat x, GLfloat y, GLfloat z);
void glVertex3fv(const GLfloat *v);
void glVertex3d(GLdouble x, GLdouble y, GLdouble z);
void glVertex3dv(const GLdouble *v);
void glVertex3i(GLint x, GLint y, GLint z);
void glVertex3s(GLshort x, GLshort y, GLshort z);
void glVertex3sv(const GLshort *v);
void glVertex4f(GLfloat x, GLfloat y, GLfloat z, GLfloat w);
void glVertex4fv(const GLfloat *v);
void glColor3f(GLfloat r, GLfloat g, GLfloat b);
void glColor3fv(const GLfloat *v);
void glColor3d(GLdouble r, GLdouble g, GLdouble b);
void glColor3ub(GLubyte r, GLubyte g, GLubyte b);
void glColor3ubv(const GLubyte *v);
void glColor4f(GLfloat r, GLfloat g, GLfloat b, GLfloat a);
void glColor4fv(const GLfloat *v);
void glColor4d(GLdouble r, GLdouble g, GLdouble b, GLdouble a);
void glColor4ub(GLubyte r, GLubyte g, GLubyte b, GLubyte a);
void glColor4ubv(const GLubyte *v);
void glTexCoord2f(GLfloat s, GLfloat t);
void glTexCoord2fv(const GLfloat *v);
void glTexCoord2d(GLdouble s, GLdouble t);
void glTexCoord2i(GLint s, GLint t);
void glNormal3f(GLfloat x, GLfloat y, GLfloat z);
void glNormal3fv(const GLfloat *v);
void glNormal3d(GLdouble x, GLdouble y, GLdouble z);
void glNormal3b(GLbyte x, GLbyte y, GLbyte z);
void glRectf(GLfloat x1, GLfloat y1, GLfloat x2, GLfloat y2);
void glRecti(GLint x1, GLint y1, GLint x2, GLint y2);

/* shapes from arrays */
void glVertexPointer(GLint size, GLenum type, GLsizei stride, const GLvoid *p);
void glColorPointer(GLint size, GLenum type, GLsizei stride, const GLvoid *p);
void glTexCoordPointer(GLint size, GLenum type, GLsizei stride, const GLvoid *p);
void glNormalPointer(GLenum type, GLsizei stride, const GLvoid *p);
void glEnableClientState(GLenum array);
void glDisableClientState(GLenum array);
void glArrayElement(GLint i);
void glDrawArrays(GLenum mode, GLint first, GLsizei n);
void glDrawElements(GLenum mode, GLsizei n, GLenum type, const GLvoid *index);
void glGenBuffers(GLsizei n, GLuint *ids);
void glDeleteBuffers(GLsizei n, const GLuint *ids);
void glBindBuffer(GLenum target, GLuint id);
void glBufferData(GLenum target, GLsizeiptr size, const GLvoid *data, GLenum usage);
void glBufferSubData(GLenum target, GLintptr at, GLsizeiptr size, const GLvoid *data);

/* textures */
void glGenTextures(GLsizei n, GLuint *ids);
void glDeleteTextures(GLsizei n, const GLuint *ids);
GLboolean glIsTexture(GLuint id);
void glBindTexture(GLenum target, GLuint id);
void glTexImage2D(GLenum target, GLint level, GLint internal, GLsizei w, GLsizei h, GLint border, GLenum format, GLenum type, const GLvoid *px);
void glTexSubImage2D(GLenum target, GLint level, GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, const GLvoid *px);
void glCopyTexSubImage2D(GLenum target, GLint level, GLint tx, GLint ty, GLint x, GLint y, GLsizei w, GLsizei h);
void glGenerateMipmap(GLenum target);
void glTexParameteri(GLenum target, GLenum what, GLint v);
void glTexParameterf(GLenum target, GLenum what, GLfloat v);
void glTexEnvi(GLenum target, GLenum what, GLint v);
void glTexEnvf(GLenum target, GLenum what, GLfloat v);
void glTexEnvfv(GLenum target, GLenum what, const GLfloat *v);
void glTexGeni(GLenum coord, GLenum what, GLint v);
void glTexGenfv(GLenum coord, GLenum what, const GLfloat *v);
void glPixelStorei(GLenum what, GLint v);

/* display lists */
GLuint glGenLists(GLsizei n);
void glDeleteLists(GLuint first, GLsizei n);
GLboolean glIsList(GLuint id);
void glNewList(GLuint id, GLenum mode);
void glEndList(void);
void glCallList(GLuint id);
void glCallLists(GLsizei n, GLenum type, const GLvoid *ids);
void glListBase(GLuint base);

#ifdef __cplusplus
}
#endif
#endif
#endif

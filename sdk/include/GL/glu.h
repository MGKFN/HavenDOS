/* GL/glu.h -- what usually goes with OpenGL (sdk/lib/glu.c). */
#ifndef HAVEN_GL_GLU_H
#define HAVEN_GL_GLU_H
#include <GL/gl.h>
#ifdef __cplusplus
extern "C" {
#endif

/* on the projection matrix: fovy is the height of the view, in degrees */
void gluPerspective(GLdouble fovy, GLdouble aspect, GLdouble znear, GLdouble zfar);
void gluOrtho2D(GLdouble l, GLdouble r, GLdouble b, GLdouble t);
/* on the modelview matrix: from the eye, to a point, and which way is up */
void gluLookAt(GLdouble ex, GLdouble ey, GLdouble ez, GLdouble x, GLdouble y, GLdouble z, GLdouble ux, GLdouble uy, GLdouble uz);
/* a point to the window and back; 0 when it cannot */
GLint gluProject(GLdouble x, GLdouble y, GLdouble z, const GLdouble *model, const GLdouble *proj, const GLint *view, GLdouble *wx, GLdouble *wy, GLdouble *wz);
GLint gluUnProject(GLdouble wx, GLdouble wy, GLdouble wz, const GLdouble *model, const GLdouble *proj, const GLint *view, GLdouble *x, GLdouble *y, GLdouble *z);
/* glTexImage2D and every smaller size of it; 0 when it worked */
GLint gluBuild2DMipmaps(GLenum target, GLint internal, GLsizei w, GLsizei h, GLenum format, GLenum type, const void *px);
const GLubyte *gluErrorString(GLenum error);

/* round shapes, with normals, and texture coordinates when asked for */
#define GLU_SMOOTH     100000
#define GLU_FLAT       100001
#define GLU_NONE       100002
#define GLU_POINT      100010
#define GLU_LINE       100011
#define GLU_FILL       100012
#define GLU_SILHOUETTE 100013
#define GLU_OUTSIDE    100020
#define GLU_INSIDE     100021
typedef struct GLUquadric { GLenum style, normals, side; GLboolean tex; } GLUquadric;
typedef GLUquadric GLUquadricObj;
GLUquadric *gluNewQuadric(void);
void gluDeleteQuadric(GLUquadric *q);
void gluQuadricDrawStyle(GLUquadric *q, GLenum style);
void gluQuadricNormals(GLUquadric *q, GLenum normals);
void gluQuadricOrientation(GLUquadric *q, GLenum side);
void gluQuadricTexture(GLUquadric *q, GLboolean on);
void gluSphere(GLUquadric *q, GLdouble radius, GLint slices, GLint stacks);
void gluCylinder(GLUquadric *q, GLdouble base, GLdouble top, GLdouble height, GLint slices, GLint stacks);
void gluDisk(GLUquadric *q, GLdouble inner, GLdouble outer, GLint slices, GLint loops);

#ifdef __cplusplus
}
#endif
#endif

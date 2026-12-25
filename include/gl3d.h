/* gl3d.h -- 3D drawn by the processor (kernel/gl.c, v0.9.20.2). The one way
   in is this table: OpenGL 1.x, listed in sdk/include/haven_gl.h. */
#ifndef GL3D_H
#define GL3D_H
#include "../sdk/include/haven_gl.h"
const haven_gl_t *gl3d_table(void);
/* For an app that is not trusted: fn(arg) is called every so often in the
   middle of long work, and may choose not to return. Then the only thing to
   do with the context is to destroy it. */
void gl3d_watch(hv_glctx *c, void (*fn)(void *arg), void *arg);
#endif

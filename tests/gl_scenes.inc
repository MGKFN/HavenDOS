/* tests/gl_scenes.inc -- v0.9.20.2: pictures that use every part of the 3D.
   Only gl... and glu... calls, so the same code draws them with HavenDOS's
   own (tests/test_gl.c) and with Mesa's OpenGL (tools/gl_compare.py). */
#include <GL/gl.h>
#include <GL/glu.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define W 480
#define H 360

static GLuint tx_check, tx_leaf, tx_npot;
static void textures(void)
{
    static unsigned char p[64 * 64 * 4];
    for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) {
        unsigned char *q = p + (y * 64 + x) * 4;
        int c = (x >> 3 ^ y >> 3) & 1;
        q[0] = (unsigned char)(c ? 230 : x * 4); q[1] = (unsigned char)(c ? 220 : y * 4); q[2] = (unsigned char)(c ? 200 : 90); q[3] = 255;
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glGenTextures(1, &tx_check); glBindTexture(GL_TEXTURE_2D, tx_check);
    gluBuild2DMipmaps(GL_TEXTURE_2D, GL_RGBA, 64, 64, GL_RGBA, GL_UNSIGNED_BYTE, p);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
        unsigned char *q = p + (y * 16 + x) * 4;
        int r = (x - 8) * (x - 8) + (y - 8) * (y - 8);
        q[0] = 40; q[1] = (unsigned char)(120 + 8 * x); q[2] = 30; q[3] = (unsigned char)(r < 50 && ((x * 7 + y * 5) % 4) ? 255 : 0);
    }
    glGenTextures(1, &tx_leaf); glBindTexture(GL_TEXTURE_2D, tx_leaf);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 16, 16, 0, GL_RGBA, GL_UNSIGNED_BYTE, p);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    for (int y = 0; y < 21; y++) for (int x = 0; x < 37; x++) {
        unsigned char *q = p + (y * 37 + x) * 3;
        q[0] = (unsigned char)(x * 6); q[1] = (unsigned char)(y * 12); q[2] = (unsigned char)((x + y) & 1 ? 250 : 60);
    }
    glGenTextures(1, &tx_npot); glBindTexture(GL_TEXTURE_2D, tx_npot);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, 37, 21, 0, GL_RGB, GL_UNSIGNED_BYTE, p);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}
static void camera(double fov, double n, double f)
{
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); gluPerspective(fov, (double)W / H, n, f);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
}
static void cube(float s)
{
    static const float n[6][3] = { { 0, 0, 1 }, { 0, 0, -1 }, { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 } };
    glBegin(GL_QUADS);
    for (int f = 0; f < 6; f++) {
        const float *a = n[f];
        float u[3] = { a[2] - a[1] * 0 + (a[0] ? 0 : 0) , 0, 0 }, v[3];
        if (a[0]) { u[0] = 0; u[1] = 0; u[2] = -a[0]; } else { u[0] = a[2] ? a[2] : 1; u[1] = 0; u[2] = 0; }
        v[0] = a[1] * u[2] - a[2] * u[1]; v[1] = a[2] * u[0] - a[0] * u[2]; v[2] = a[0] * u[1] - a[1] * u[0];
        static const int k[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
        glNormal3fv(a);
        for (int i = 0; i < 4; i++) {
            glTexCoord2f((k[i][0] + 1) / 2.0f, (k[i][1] + 1) / 2.0f);
            glVertex3f(s * (a[0] + u[0] * k[i][0] + v[0] * k[i][1]), s * (a[1] + u[1] * k[i][0] + v[1] * k[i][1]), s * (a[2] + u[2] * k[i][0] + v[2] * k[i][1]));
        }
    }
    glEnd();
}

static void s_triangle(void)
{
    glBegin(GL_TRIANGLES);
    glColor3f(1, 0, 0); glVertex2f(-0.8f, -0.7f);
    glColor3f(0, 1, 0); glVertex2f(0.8f, -0.6f);
    glColor3f(0, 0, 1); glVertex2f(0.1f, 0.8f);
    glEnd();
}
static void s_cubes(void)                                      /* depth, perspective, textures, culling */
{
    camera(60, 0.5, 100);
    glEnable(GL_DEPTH_TEST); glEnable(GL_CULL_FACE); glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, tx_check);
    for (int i = 0; i < 9; i++) {
        glPushMatrix();
        glTranslatef((float)(i % 3 - 1) * 2.6f, (float)(i / 3 - 1) * 2.4f, -7 - (float)i * 0.3f);
        glRotatef(25.0f * (float)i, 0.3f, 1, 0.2f);
        glColor3f(1, 1 - (float)i * 0.08f, 0.6f + (float)i * 0.04f);
        cube(0.9f);
        glPopMatrix();
    }
}
static void s_floor(void)                                      /* mipmaps, the near plane, the far one, fog */
{
    static const float sky[4] = { 0.6f, 0.75f, 0.9f, 1 };
    camera(70, 0.1, 60);
    glClearColor(sky[0], sky[1], sky[2], 1); glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST); glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, tx_check);
    glEnable(GL_FOG); glFogi(GL_FOG_MODE, GL_EXP2); glFogf(GL_FOG_DENSITY, 0.04f); glFogfv(GL_FOG_COLOR, sky);
    glRotatef(12, 1, 0, 0); glRotatef(30, 0, 1, 0); glTranslatef(0, -1.2f, 0);
    /* in tiles: Mesa's fog is wrong on a shape that reaches behind the eye (it
       takes the distance of the corner behind as if it were in front) */
    glBegin(GL_QUADS);
    for (int j = -25; j < 25; j++) for (int i = -25; i < 25; i++) {
        float x = (float)i * 4, z = (float)j * 4;
        glTexCoord2f(x / 2, z / 2); glVertex3f(x, 0, z); glTexCoord2f(x / 2, z / 2 + 2); glVertex3f(x, 0, z + 4);
        glTexCoord2f(x / 2 + 2, z / 2 + 2); glVertex3f(x + 4, 0, z + 4); glTexCoord2f(x / 2 + 2, z / 2); glVertex3f(x + 4, 0, z);
    }
    glEnd();
    glTranslatef(1, 1, -4); glDisable(GL_TEXTURE_2D); glColor3f(0.9f, 0.3f, 0.2f); cube(0.8f);
    glTranslatef(5, 0, -12); cube(1);
}
static void s_light(void)                                      /* light, a shine, spot, colour material */
{
    static const float pos[4] = { 3, 4, 2, 1 }, dir[4] = { -1, 1, 1, 0 }, spec[4] = { 1, 1, 1, 1 }, blue[4] = { 0.1f, 0.2f, 0.7f, 1 };
    static const float spot[4] = { 0, 3, -5, 1 }, down[3] = { 0, -1, 0 }, red[4] = { 1, 0.3f, 0.1f, 1 };
    GLUquadric *q = gluNewQuadric();
    camera(50, 1, 50);
    glEnable(GL_DEPTH_TEST); glEnable(GL_CULL_FACE); glEnable(GL_LIGHTING); glEnable(GL_LIGHT0); glEnable(GL_LIGHT1); glEnable(GL_LIGHT2);
    glLightfv(GL_LIGHT0, GL_POSITION, pos); glLightf(GL_LIGHT0, GL_LINEAR_ATTENUATION, 0.08f);
    glLightfv(GL_LIGHT1, GL_POSITION, dir); glLightfv(GL_LIGHT1, GL_DIFFUSE, blue);
    glLightfv(GL_LIGHT2, GL_POSITION, spot); glLightfv(GL_LIGHT2, GL_SPOT_DIRECTION, down); glLightfv(GL_LIGHT2, GL_DIFFUSE, red);
    glLightf(GL_LIGHT2, GL_SPOT_CUTOFF, 35); glLightf(GL_LIGHT2, GL_SPOT_EXPONENT, 6);
    glMaterialfv(GL_FRONT, GL_SPECULAR, spec); glMaterialf(GL_FRONT, GL_SHININESS, 40);
    glColorMaterial(GL_FRONT, GL_AMBIENT_AND_DIFFUSE); glEnable(GL_COLOR_MATERIAL);
    glTranslatef(-1.3f, 0.3f, -6); glColor3f(0.9f, 0.7f, 0.2f); gluSphere(q, 1.2, 40, 24);
    glTranslatef(2.8f, -0.4f, 0); glRotatef(-70, 1, 0.2f, 0); glColor3f(0.4f, 0.8f, 0.4f); gluCylinder(q, 0.9, 0.4, 1.6, 30, 6);
    glEnable(GL_NORMALIZE);
    glLoadIdentity(); glTranslatef(0, -1.5f, -6); glScalef(3, 1, 3); glRotatef(-90, 1, 0, 0); glColor3f(0.7f, 0.7f, 0.7f); gluDisk(q, 0.2, 1, 48, 24);
    gluDeleteQuadric(q);
}
static void s_glass(void)                                      /* blending, alpha test, no depth writing */
{
    camera(60, 0.5, 50);
    glEnable(GL_DEPTH_TEST); glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, tx_check);
    glTranslatef(0, 0, -5); glRotatef(35, 1, 1, 0); cube(1.1f);
    glBindTexture(GL_TEXTURE_2D, tx_leaf); glEnable(GL_ALPHA_TEST); glAlphaFunc(GL_GREATER, 0.5f);
    for (int i = 0; i < 5; i++) {
        glLoadIdentity(); glTranslatef(-2.4f + (float)i * 1.2f, -0.8f + 0.3f * (float)i, -3.2f); glRotatef(20.0f * (float)i, 0, 1, 0);
        glBegin(GL_QUADS); glTexCoord2f(0, 0); glVertex2f(-1, -1); glTexCoord2f(1, 0); glVertex2f(1, -1); glTexCoord2f(1, 1); glVertex2f(1, 1); glTexCoord2f(0, 1); glVertex2f(-1, 1); glEnd();
    }
    glDisable(GL_ALPHA_TEST); glDisable(GL_TEXTURE_2D);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
    glLoadIdentity(); glTranslatef(0.8f, 0.4f, -2.5f); glColor4f(0.2f, 0.5f, 1, 0.5f); glRectf(-0.9f, -0.6f, 0.9f, 0.6f);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE); glTranslatef(-1.2f, 0.3f, 0.2f); glColor4f(1, 0.4f, 0, 0.7f); glRectf(-0.6f, -0.6f, 0.6f, 0.6f);
    glBlendFunc(GL_DST_COLOR, GL_ZERO); glTranslatef(0.4f, -0.8f, 0.1f); glColor4f(0.5f, 1, 0.5f, 1); glRectf(-0.6f, -0.3f, 0.6f, 0.3f);
}
static void s_shapes(void)                                     /* every glBegin, wide lines, points, outlines */
{
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); gluOrtho2D(0, W, H, 0); glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    for (int m = 0; m <= GL_POLYGON; m++) {
        float ox = 20 + (float)(m % 5) * 92, oy = 20 + (float)(m / 5) * 100;
        glPointSize(5); glLineWidth(m & 1 ? 1 : 3);
        glBegin((GLenum)m);
        for (int i = 0; i < 8; i++) {
            float a = (float)i * 0.785398f;
            glColor3f(1, (float)i / 8, 0.5f);
            if (m == GL_TRIANGLE_STRIP || m == GL_QUAD_STRIP) glVertex2f(ox + (float)(i / 2) * 22, oy + (i & 1 ? 60 : 5) + (float)i);
            else glVertex2f(ox + 36 + 34 * (float)cos(a), oy + 36 + 34 * (float)sin(a));
        }
        glEnd();
    }
    glLineWidth(2); glPolygonMode(GL_FRONT_AND_BACK, GL_LINE); glColor3f(0.3f, 1, 0.6f);
    glTranslatef(20, 230, 0);
    glBegin(GL_QUADS); glVertex2f(0, 0); glVertex2f(60, 5); glVertex2f(66, 60); glVertex2f(4, 50); glEnd();
    glBegin(GL_TRIANGLES); glVertex2f(90, 0); glVertex2f(150, 20); glVertex2f(100, 60); glEnd();
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL); glShadeModel(GL_FLAT);
    glBegin(GL_TRIANGLE_STRIP);
    for (int i = 0; i < 9; i++) { glColor3f((float)i / 9, 0.6f, 1 - (float)i / 9); glVertex2f(180 + (float)i * 30, i & 1 ? 70 : 10); }
    glEnd();
}
static void s_arrays(void)                                     /* arrays, indices, buffers, a display list, scissor, viewport */
{
    static float v[21 * 21 * 6];
    static unsigned short ix[20 * 20 * 6];
    GLuint b[2];
    int n = 0;
    for (int j = 0; j <= 20; j++) for (int i = 0; i <= 20; i++) {
        float *p = v + (j * 21 + i) * 6, x = (float)i / 10 - 1, z = (float)j / 10 - 1;
        p[0] = x * 3; p[1] = 0.5f * (float)(sin(x * 5) * cos(z * 4)); p[2] = z * 3;
        p[3] = 0.5f + p[1]; p[4] = 0.7f; p[5] = 0.6f - p[1];
    }
    for (int j = 0; j < 20; j++) for (int i = 0; i < 20; i++) {
        int a = j * 21 + i;
        ix[n++] = (unsigned short)a; ix[n++] = (unsigned short)(a + 21); ix[n++] = (unsigned short)(a + 22);
        ix[n++] = (unsigned short)a; ix[n++] = (unsigned short)(a + 22); ix[n++] = (unsigned short)(a + 1);
    }
    glEnable(GL_DEPTH_TEST);
    glGenBuffers(2, b); glBindBuffer(GL_ARRAY_BUFFER, b[0]); glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, b[1]); glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof ix, ix, GL_STATIC_DRAW);
    glEnableClientState(GL_VERTEX_ARRAY); glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(3, GL_FLOAT, 24, 0); glColorPointer(3, GL_FLOAT, 24, (const void *)12);
    glViewport(0, H / 2, W / 2, H / 2); camera(50, 1, 50); gluLookAt(3, 4, 6, 0, 0, 0, 0, 1, 0);
    glDrawElements(GL_TRIANGLES, n, GL_UNSIGNED_SHORT, 0);
    glBindBuffer(GL_ARRAY_BUFFER, 0); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    GLuint l = glGenLists(1);
    glNewList(l, GL_COMPILE);
    glPushMatrix(); glRotatef(40, 0, 1, 0); glVertexPointer(3, GL_FLOAT, 24, v); glColorPointer(3, GL_FLOAT, 24, v + 3);
    glDrawElements(GL_TRIANGLES, n, GL_UNSIGNED_SHORT, ix); glPopMatrix();
    glEndList();
    glDisableClientState(GL_COLOR_ARRAY); glDisableClientState(GL_VERTEX_ARRAY);
    glViewport(W / 2, H / 2, W / 2, H / 2); glCallList(l);
    glViewport(0, 0, W, H / 2); glEnable(GL_SCISSOR_TEST); glScissor(40, 20, 300, 120); glPolygonMode(GL_FRONT_AND_BACK, GL_LINE); glCallList(l);
    glDeleteLists(l, 1); glDeleteBuffers(2, b);
}
static void s_stencil(void)                                    /* a mirror, and polygon offset */
{
    camera(55, 0.5, 40);
    glEnable(GL_DEPTH_TEST); glEnable(GL_STENCIL_TEST); glClearStencil(0); glClear(GL_STENCIL_BUFFER_BIT);
    glTranslatef(0, -0.4f, -6); glRotatef(18, 1, 0, 0);
    glStencilFunc(GL_ALWAYS, 1, 255); glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE); glColorMask(0, 0, 0, 0); glDepthMask(0);
    glBegin(GL_QUADS); glVertex3f(-2, -1, 2); glVertex3f(2, -1, 2); glVertex3f(2, -1, -2); glVertex3f(-2, -1, -2); glEnd();
    glColorMask(1, 1, 1, 1); glDepthMask(1); glStencilFunc(GL_EQUAL, 1, 255); glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, tx_check);
    glPushMatrix(); glTranslatef(0, -2, 0); glScalef(1, -1, 1); glRotatef(30, 0, 1, 0); glColor3f(0.6f, 0.6f, 0.8f); cube(0.8f); glPopMatrix();
    glDisable(GL_STENCIL_TEST);
    glPushMatrix(); glRotatef(30, 0, 1, 0); glColor3f(1, 1, 1); cube(0.8f);
    glDisable(GL_TEXTURE_2D); glColor3f(0, 0, 0); glPolygonMode(GL_FRONT_AND_BACK, GL_LINE); glDepthFunc(GL_LEQUAL); glLineWidth(2);
    glPopMatrix(); glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(-1, -2); glRotatef(30, 0, 1, 0); glColor3f(1, 0.2f, 0.2f);
    glBegin(GL_QUADS); glVertex3f(-0.4f, -0.4f, 0.8f); glVertex3f(0.4f, -0.4f, 0.8f); glVertex3f(0.4f, 0.4f, 0.8f); glVertex3f(-0.4f, 0.4f, 0.8f); glEnd();
}
static void s_env(void)                                        /* odd texture sizes, clamp, the texture environments, sphere map */
{
    static const GLenum mode[5] = { GL_REPLACE, GL_MODULATE, GL_DECAL, GL_BLEND, GL_ADD };
    static const float ec[4] = { 1, 0.5f, 0, 1 };
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0, W, 0, H, -100, 100); glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glEnable(GL_TEXTURE_2D); glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, ec);
    for (int i = 0; i < 10; i++) {
        float x = 8 + (float)(i % 5) * 94, y = i < 5 ? 240.0f : 130.0f;
        glBindTexture(GL_TEXTURE_2D, i < 5 ? tx_npot : tx_leaf); glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, (GLint)mode[i % 5]);
        glColor4f(0.5f, 0.6f, 0.9f, 1);
        glBegin(GL_QUADS); glTexCoord2f(-0.2f, -0.2f); glVertex2f(x, y); glTexCoord2f(1.2f, -0.2f); glVertex2f(x + 88, y);
        glTexCoord2f(1.2f, 1.2f); glVertex2f(x + 88, y + 100); glTexCoord2f(-0.2f, 1.2f); glVertex2f(x, y + 100); glEnd();
    }
    GLUquadric *q = gluNewQuadric();
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE); glColor3f(1, 1, 1); glBindTexture(GL_TEXTURE_2D, tx_check);
    glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP); glTexGeni(GL_T, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP);
    glEnable(GL_TEXTURE_GEN_S); glEnable(GL_TEXTURE_GEN_T); glEnable(GL_CULL_FACE); glEnable(GL_DEPTH_TEST);
    glTranslatef(100, 60, 0); gluSphere(q, 50, 32, 20);
    glDisable(GL_TEXTURE_GEN_S); glDisable(GL_TEXTURE_GEN_T);
    glTranslatef(130, 0, 0); gluQuadricTexture(q, 1); glRotatef(-80, 1, 0, 0); gluSphere(q, 50, 32, 20);
    gluDeleteQuadric(q);
    glMatrixMode(GL_TEXTURE); glLoadIdentity(); glScalef(2, 2, 1); glRotatef(30, 0, 0, 1);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity(); glDisable(GL_CULL_FACE); glDisable(GL_DEPTH_TEST);
    glBegin(GL_QUADS); glTexCoord2f(0, 0); glVertex2f(320, 10); glTexCoord2f(1, 0); glVertex2f(460, 10); glTexCoord2f(1, 1); glVertex2f(460, 110); glTexCoord2f(0, 1); glVertex2f(320, 110); glEnd();
    glMatrixMode(GL_TEXTURE); glLoadIdentity(); glMatrixMode(GL_MODELVIEW);
}
static const struct { const char *name; void (*draw)(void); } scenes[] = {
    { "triangle", s_triangle }, { "cubes", s_cubes }, { "floor", s_floor }, { "light", s_light }, { "glass", s_glass },
    { "shapes", s_shapes }, { "arrays", s_arrays }, { "stencil", s_stencil }, { "env", s_env },
};
#define NSCENES (int)(sizeof scenes / sizeof *scenes)
static void scene(int i)
{
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glClearColor(0.1f, 0.1f, 0.15f, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    scenes[i].draw();
    glPopAttrib();
}

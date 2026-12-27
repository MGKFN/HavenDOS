/* tests/test_gl.c -- v0.9.20.2: HavenDOS's own 3D (kernel/gl.c), with the
   SDK's side of it (sdk/lib/gl.c and glu.c), on a PC.

     test_gl            the checks
     test_gl DIR        also keeps the pictures, for tools/gl_compare.py
     test_gl --speed N  how fast, with N cores
     test_gl --sums     a number for each picture

   With -DGL_RING3 all of it goes the way an app in ring 3 goes
   (ring3/glwire.h), and must come out the same.

   The kernel's memory is malloc here, and counted: a context that is
   thrown away must give back all of it. */
#include <stdio.h>
#include <time.h>
#include "gl_scenes.inc"
#include <haven.h>
#include <haven_gl.h>
#include "smp_host.inc"

static long blocks, pages;
void *kmalloc(size_t n) { blocks++; void *p = malloc(n + 16); memset(p, 0xA5, n + 16); return p; }
void kfree(void *p) { blocks--; free(p); }
void *pmm_alloc_contig(uint32_t n) { pages += n; void *p = malloc((size_t)n * 4096); memset(p, 0xA5, (size_t)n * 4096); return p; }
void pmm_free_contig(void *p, uint32_t n) { pages -= n; free(p); }

extern const haven_gl_t *gl3d_table(void);
extern hv_glctx *hv_gl_here(void);
static uint32_t t_px[1920 * 1080 + 64];
static int cw = W, ch = H;
#ifdef GL_RING3
#include "glgate_host.inc"
/* what every call of the kernel's does first */
static uint32_t *t_sync(void) { h_px = t_px; h_w = cw; h_h = ch; if (glw_test_state.n) glw_test_flush(); gl_finish(&h_proc, &h_gate); return t_px; }
#define TABLE (&glapp_table)
#else
static uint32_t *t_sync(void) { return t_px; }
#define TABLE gl3d_table()
#endif
#define g_px (t_sync())
static uint32_t *t_canvas(int32_t *w, int32_t *h) { if (w) *w = cw; if (h) *h = ch; return g_px; }
static const void *t_gl(uint32_t v) { (void)v; return TABLE; }
static haven_abi_t abi;
static uint32_t t_clock;
static uint32_t t_ms(void) { return t_clock; }
const haven_abi_t *hv_sys = &abi;

static int bad, done;
static void ok(int c, const char *what) { done++; if (!c) { bad++; printf("  FAIL %s\n", what); } }
static uint32_t at(int x, int y) { glFinish(); return g_px[y * cw + x]; }           /* from the top */
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec * 1e-9; }

static void pixels2d(void) { glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0, W, H, 0, -1, 1); glMatrixMode(GL_MODELVIEW); glLoadIdentity(); }

/* Every pixel exactly once: draw a fan and a grid of small triangles by
   adding 1, and look for 0 and 2. */
static void t_seams(void)
{
    pixels2d();
    glClearColor(0, 0, 0, 0); glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE);
    glColor3ub(1, 1, 1);
    srand(5);
    static float gx[25][33], gy[25][33];
    for (int j = 0; j < 25; j++) for (int i = 0; i < 33; i++) {
        gx[j][i] = (float)i * 15 + (i && i < 32 ? (float)(rand() % 1000) / 160 - 3 : 0);
        gy[j][i] = (float)j * 15 + (j && j < 24 ? (float)(rand() % 1000) / 160 - 3 : 0);
    }
    glBegin(GL_TRIANGLES);
    for (int j = 0; j < 24; j++) for (int i = 0; i < 32; i++) {
#define P(b, a) glVertex2f(gx[b][a], gy[b][a])
        P(j, i); P(j, i + 1); P(j + 1, i + 1); P(j, i); P(j + 1, i + 1); P(j + 1, i);
    }
    glEnd();
    glFinish();
    int none = 0, twice = 0;
    for (int i = 0; i < W * H; i++) { if (!g_px[i]) none++; if (g_px[i] > 0x010101) twice++; }
    ok(!none && !twice, "neighbours share a side without a gap or an overlap");
    /* the same through the eye: a floor cut by the near plane, in strips */
    glClear(GL_COLOR_BUFFER_BIT);
    camera(70, 0.1, 1000); glRotatef(90, 1, 0, 0); glRotatef(7, 0, 0, 1); glTranslatef(0.3f, -5, 0.4f);
    glBegin(GL_TRIANGLES);
    for (int j = -20; j < 20; j++) for (int i = -20; i < 20; i++) {
        float x = (float)i * 1.37f, z = (float)j * 1.21f, u = x + 1.37f, w = z + 1.21f;
        x = (float)i * 1.37f; u = (float)(i + 1) * 1.37f; z = (float)j * 1.21f; w = (float)(j + 1) * 1.21f;
        glVertex3f(x, 0, z); glVertex3f(x, 0, w); glVertex3f(u, 0, w); glVertex3f(x, 0, z); glVertex3f(u, 0, w); glVertex3f(u, 0, z);
    }
    glEnd();
    none = twice = 0;
    for (int i = 0; i < W * H; i++) { if (!g_px[i]) none++; if (g_px[i] > 0x010101) twice++; }
    ok(!none && !twice, "the same in perspective");
    glDisable(GL_BLEND); glBlendFunc(GL_ONE, GL_ZERO);
}
static void t_exact(void)
{
    /* a picture drawn at its own size must come out as it is, both filters */
    static uint32_t p[32 * 32];
    GLuint t;
    for (int i = 0; i < 1024; i++) p[i] = 0xFF000000u | (uint32_t)(i * 2654435761u >> 8);
    glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 32, 32, 0, GL_BGRA, GL_UNSIGNED_BYTE, p);
    glEnable(GL_TEXTURE_2D); glColor3f(1, 1, 1);
    for (int k = 0; k < 2; k++) {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, k ? GL_LINEAR : GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, k ? GL_LINEAR : GL_NEAREST);
        pixels2d(); glClear(GL_COLOR_BUFFER_BIT);
        glBegin(GL_QUADS); glTexCoord2f(0, 0); glVertex2f(100, 50); glTexCoord2f(1, 0); glVertex2f(132, 50); glTexCoord2f(1, 1); glVertex2f(132, 82); glTexCoord2f(0, 1); glVertex2f(100, 82); glEnd();
        int wrong = 0;
        for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {
            uint32_t a = at(100 + x, 50 + y), b = p[y * 32 + x] & 0xFFFFFF;
            for (int s = 0; s < 24; s += 8) if (abs((int)(a >> s & 255) - (int)(b >> s & 255)) > (k ? 6 : 0)) { wrong++; break; }
        }
        if (wrong) printf("  %d of 1024 pixels differ\n", wrong);
        ok(!wrong, k ? "a picture at its own size, smooth" : "a picture at its own size, exact");
    }
    glDeleteTextures(1, &t);
    ok(!glIsTexture(t), "a deleted texture is gone");
    glDisable(GL_TEXTURE_2D);
    /* the rows and columns a shape covers */
    glClear(GL_COLOR_BUFFER_BIT); glColor3f(1, 1, 1); glRecti(10, 20, 30, 25);
    int n = 0;
    glFinish(); for (int i = 0; i < W * H; i++) n += g_px[i] == 0xFFFFFF;
    ok(n == 100 && at(10, 20) == 0xFFFFFF && at(29, 24) == 0xFFFFFF && at(30, 24) != 0xFFFFFF && at(9, 20) != 0xFFFFFF, "a rectangle covers its pixels and no more");
    glClear(GL_COLOR_BUFFER_BIT); glLineWidth(1);
    glBegin(GL_LINES); glVertex2f(10.5f, 10.5f); glVertex2f(110.5f, 60.5f); glEnd();
    n = 0;
    glFinish(); for (int i = 0; i < W * H; i++) n += g_px[i] == 0xFFFFFF;
    ok(n == 100, "a line has one pixel for each step");
}
static void t_rest(void)
{
    /* a stencil that was used and is off again asks nothing any more */
    pixels2d(); glClearColor(0, 0, 0, 0); glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glEnable(GL_STENCIL_TEST); glStencilFunc(GL_NEVER, 1, 1); glDisable(GL_STENCIL_TEST);
    glColor3ub(255, 255, 255); glColorMask(1, 0, 0, 0); glRectf(0, 0, W, H); glColorMask(1, 1, 1, 1);
    ok(at(5, 5) == 0xFF0000, "stencil off: no test, whatever else is asked of a pixel");
    glStencilFunc(GL_ALWAYS, 0, ~0u);
    float m[16];
    glMatrixMode(GL_MODELVIEW); glLoadIdentity(); glRotatef(90, 0, 0, 1); glTranslatef(1, 2, 3); glGetFloatv(GL_MODELVIEW_MATRIX, m);
    ok(m[0] == 0 && m[1] == 1 && m[4] == -1 && m[12] == -2 && m[13] == 1 && m[14] == 3, "matrices");
    ok(glGetError() == GL_NO_ERROR, "no error until here");
    glPopMatrix(); ok(glGetError() == GL_STACK_UNDERFLOW, "one pop too many");
    for (int i = 0; i < 40; i++) glPushMatrix();
    ok(glGetError() == GL_STACK_OVERFLOW && glGetError() == GL_NO_ERROR, "too many pushes, said once");
    for (int i = 0; i < 31; i++) glPopMatrix();
    glEnable(0x1234); ok(glGetError() == GL_INVALID_ENUM, "a switch that does not exist");
    glBegin(GL_TRIANGLES); glEnable(GL_FOG); glEnd(); ok(glGetError() == GL_INVALID_OPERATION && !glIsEnabled(GL_FOG), "settings between glBegin and glEnd");
    glEnd(); ok(glGetError() == GL_INVALID_OPERATION, "glEnd without glBegin");
    glPushAttrib(GL_ENABLE_BIT | GL_CURRENT_BIT); glEnable(GL_BLEND); glColor3f(1, 0, 0); glLineWidth(7); glPopAttrib();
    glGetFloatv(GL_LINE_WIDTH, m);
    ok(!glIsEnabled(GL_BLEND) && m[0] == 7, "glPopAttrib brings back only what was asked for");
    glLineWidth(1);
    GLint v[4]; glGetIntegerv(GL_VIEWPORT, v); ok(v[2] == W && v[3] == H, "the viewport is the window");
    /* numbers from outside that make no sense must do no harm */
    float inf = HUGE_VALF, nan = inf - inf;
    pixels2d();
    glEnable(GL_DEPTH_TEST);
    glBegin(GL_TRIANGLES);
    glVertex3f(nan, 0, 0); glVertex3f(10, inf, 0); glVertex3f(0, 10, -inf);
    glVertex3f(1e30f, 1e30f, 0); glVertex3f(-1e30f, 1e30f, 0); glVertex3f(0, -1e30f, 0);
    glVertex4f(0, 0, 0, 0); glVertex4f(1, 0, 0, 0); glVertex4f(0, 1, 0, 0);
    glVertex4f(5, 5, 0, -1); glVertex4f(100, 5, 0, 1e-30f); glVertex4f(5, 100, 0, 1);
    glEnd();
    srand(9);
    glEnable(GL_TEXTURE_2D); glEnable(GL_FOG);
    camera(90, 0.01, 1e6);
    for (int k = 0; k < 20000; k++) {
        union { uint32_t u; float f; } r[5];
        if (k % 3 == 0) glBegin((GLenum)(k / 3 % 10));
        for (int i = 0; i < 5; i++) r[i].u = k & 8 ? ((uint32_t)rand() << 16 ^ (uint32_t)rand()) : 0;
        if (!(k & 8)) for (int i = 0; i < 5; i++) r[i].f = (float)(rand() % 20000 - 10000) / (k & 16 ? 10.0f : 1000.0f);
        glTexCoord2f(r[3].f, r[4].f); glVertex3f(r[0].f, r[1].f, r[2].f);
        if (k % 3 == 2) glEnd();
    }
    glEnd(); (void)glGetError();
    glDisable(GL_TEXTURE_2D); glDisable(GL_FOG); glDisable(GL_DEPTH_TEST);
    for (int i = 0; i < 64; i++) if (g_px[1920 * 1080 + i] != 0x5A5A5A5A) { ok(0, "nothing written past the picture"); return; }
    ok(1, "nothing written past the picture");
    /* a buffer that ends before its indices do */
    GLuint b;
    static const float tri[9] = { 0, 0, 0, 1, 0, 0, 0, 1, 0 };
    static const unsigned int far_[3] = { 0, 1, 4000000000u };
    glGenBuffers(1, &b); glBindBuffer(GL_ARRAY_BUFFER, b); glBufferData(GL_ARRAY_BUFFER, sizeof tri, tri, GL_STATIC_DRAW);
    glEnableClientState(GL_VERTEX_ARRAY); glVertexPointer(3, GL_FLOAT, 0, 0);
    glDrawElements(GL_TRIANGLES, 3, GL_UNSIGNED_INT, far_);
    glBufferSubData(GL_ARRAY_BUFFER, 32, 8, tri); ok(glGetError() == GL_INVALID_VALUE, "past the end of a buffer");
    glDeleteBuffers(1, &b); glDisableClientState(GL_VERTEX_ARRAY);
    /* a list that calls itself */
    glNewList(77, GL_COMPILE); glCallList(77); glColor3f(1, 0, 0); glEndList(); glCallList(77);
    glGetFloatv(GL_CURRENT_COLOR, m); ok(m[0] == 1 && m[1] == 0, "a list that calls itself ends");
    /* the window gets another size, a smaller picture is stretched over it */
    cw = 200; ch = 100; ok(hv_gl_begin(), "another window size"); hv_gl_end();
    glGetIntegerv(GL_VIEWPORT, v); ok(v[2] == 200 && v[3] == 100, "the viewport follows the window");
    hv_gl_resolution(100, 50); hv_gl_begin(); glClearColor(1, 0, 1, 1); glClear(GL_COLOR_BUFFER_BIT); hv_gl_end();
    ok(at(0, 0) == 0xFF00FF && at(199, 99) == 0xFF00FF, "a small picture fills the window");
    /* hv_gl_auto(): a PC that takes 80 ms for the whole picture, and then a fast one */
    for (int slow = 1; slow >= 0; slow--) {
        int swings = 0, was = 0;
        for (int i = 0; i < 400; i++) {
            hv_gl_auto(30); hv_gl_begin();
            t_clock += slow ? 80u * (uint32_t)(hv_gl_width() * hv_gl_height()) / (uint32_t)(cw * ch) + 1 : 3;
            hv_gl_end(); t_clock += 2;
            if (i >= 200 && hv_gl_width() != was) swings++;
            was = hv_gl_width();
        }
        ok(slow ? was < cw : was == cw, slow ? "auto: fewer pixels on a slow PC" : "auto: all of them on a fast one");
        ok(swings <= 1, "auto: and it stays there");
    }
    hv_gl_resolution(0, 0); cw = W; ch = H; hv_gl_begin();
}

static void speed(void)
{
    static uint32_t tex[256 * 256];
    GLuint t;
    cw = 1280; ch = 720;
    hv_gl_begin(); glViewport(0, 0, cw, ch);
    for (int i = 0; i < 65536; i++) tex[i] = 0xFF000000u | (uint32_t)(i * 2654435761u >> 8);
    glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 256, 0, GL_BGRA, GL_UNSIGNED_BYTE, tex);
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); glFrustum(-0.1, 0.1, -0.1, 0.1, 0.1, 100); glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    for (int k = 0; k < 7; k++) {
        static const char *n[7] = { "one colour", "shaded", "textured, nearest", "textured, smooth", "smooth, mipmaps", "smooth, fog", "blended" };
        if (k >= 2) glEnable(GL_TEXTURE_2D);
        glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, k == 2 ? GL_NEAREST : k == 4 ? GL_LINEAR_MIPMAP_NEAREST : GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, k == 2 ? GL_NEAREST : GL_LINEAR);
        if (k == 4) glGenerateMipmap(GL_TEXTURE_2D);
        if (k == 5) glEnable(GL_FOG); else glDisable(GL_FOG);
        if (k == 6) { glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); }
        glClear(GL_DEPTH_BUFFER_BIT);
        double a = now(); int r = 0;
        while (now() - a < 0.4) {
            glBegin(GL_QUADS);
            glColor4f(1, 1, 1, 0.5f); glTexCoord2f(0, 0); glVertex3f(-2, -2, -2); glTexCoord2f(3, 0); glVertex3f(2, -2, -2);
            if (k) glColor4f(1, 0.5f, 0, 0.5f);
            glTexCoord2f(3, 3); glVertex3f(8, 8, -8); glTexCoord2f(0, 3); glVertex3f(-8, 8, -8); glEnd();
            r++;
        }
        glFinish();
        printf("  %-20s %6.2f ns a pixel, %5.0f full 1280x720 pictures a second\n", n[k], (now() - a) / r / (cw * ch) * 1e9, r / (now() - a));
    }
    glDisable(GL_BLEND); glDisable(GL_TEXTURE_2D);
    double a = now(); int r = 0;
    while (now() - a < 0.4) glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT), glFinish(), r++;
    printf("  clear                %6.2f ms\n", (now() - a) / r * 1e3);
    static float v[101 * 101 * 6]; static unsigned short ix[60000]; int n = 0;
    for (int j = 0; j <= 100; j++) for (int i = 0; i <= 100; i++) { float *p = v + (j * 101 + i) * 6; p[0] = (float)i / 50 - 1; p[1] = (float)j / 50 - 1; p[2] = -1.5f; p[3] = p[4] = 0; p[5] = 1; }
    for (int j = 0; j < 100; j++) for (int i = 0; i < 100; i++) { int q = j * 101 + i; int l[6] = { q, q + 1, q + 102, q, q + 102, q + 101 }; for (int k = 0; k < 6; k++) ix[n++] = (unsigned short)l[k]; }
    glEnableClientState(GL_VERTEX_ARRAY); glEnableClientState(GL_NORMAL_ARRAY); glVertexPointer(3, GL_FLOAT, 24, v); glNormalPointer(GL_FLOAT, 24, v + 3);
    for (int k = 0; k < 2; k++) {
        if (k) { glEnable(GL_LIGHTING); glEnable(GL_LIGHT0); }
        a = now(); r = 0;
        while (now() - a < 0.4) glDrawElements(GL_TRIANGLES, n, GL_UNSIGNED_SHORT, ix), r++;
        glFinish();
        printf("  small triangles%s %5.2f million a second\n", k ? ", lit" : "     ", (double)r * n / 3 / (now() - a) / 1e6);
    }
}

/* v0.9.20.4: triangles and squares of floats go a shorter way (quick_draw in
   kernel/gl.c). Doubles still go the long one, so both can draw the same
   block landscape: every pixel has to match. */
static void t_quick(void)
{
    enum { N = 24 };
    static float f[N * N * 4 * 3], tc[N * N * 4 * 2];
    static double d[N * N * 4 * 3];
    static unsigned char col[N * N * 4 * 4];
    static unsigned short ix[N * N * 6];
    static uint32_t keep[W * H];
    int nv = 0, ni = 0;
    for (int z = 0; z < N; z++) for (int x = 0; x < N; x++) {
        float h = (float)((x * 7 + z * 13) % 5) * 0.4f;
        for (int k = 0; k < 4; k++, nv++) {
            f[nv * 3] = (float)(x + (k == 1 || k == 2)) - N / 2; f[nv * 3 + 1] = h; f[nv * 3 + 2] = (float)(z + (k >= 2)) - N / 2;
            for (int i = 0; i < 3; i++) d[nv * 3 + i] = f[nv * 3 + i];
            tc[nv * 2] = (float)(k == 1 || k == 2); tc[nv * 2 + 1] = (float)(k >= 2);
            for (int i = 0; i < 4; i++) col[nv * 4 + i] = (unsigned char)(255 - (x * 9 + z * 5 + k * (x & 1) * 20 + i * 11) % 200);
        }
        static const int q[6] = { 0, 1, 2, 2, 3, 0 };
        for (int k = 0; k < 6; k++) ix[ni++] = (unsigned short)(nv - 4 + q[k]);
    }
    static const char *const names[] = { "plain", "culled", "fog", "indexed", "moved texture, pulled forward", "past the end of a buffer" };
    static uint32_t img[16 * 16];
    for (int i = 0; i < 256; i++) img[i] = 0xFF000000u | (uint32_t)i * 0x10503u;
    GLuint t, b[3];
    glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t); glGenBuffers(3, b);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 16, 16, 0, GL_RGBA, GL_UNSIGNED_BYTE, img);
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glDisable(GL_LIGHTING); glDisable(GL_BLEND); glEnable(GL_TEXTURE_2D); glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glShadeModel(GL_SMOOTH);
    for (int m = 0; m < 6; m++) {
        for (int way = 0; way < 2; way++) {
            glClearColor(0.2f, 0.4f, 0.6f, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            glMatrixMode(GL_PROJECTION); glLoadIdentity(); gluPerspective(75, (double)W / H, 0.1, 60);
            glMatrixMode(GL_MODELVIEW); glLoadIdentity(); glRotatef(25, 1, 0, 0); glRotatef(33, 0, 1, 0); glTranslatef(1, -2.2f, 3);
            if (m == 1) { glEnable(GL_CULL_FACE); glCullFace(GL_FRONT); }
            if (m == 2) { float k[4] = { 0.2f, 0.4f, 0.6f, 1 }; glEnable(GL_FOG); glFogi(GL_FOG_MODE, GL_LINEAR); glFogf(GL_FOG_START, 2); glFogf(GL_FOG_END, 14); glFogfv(GL_FOG_COLOR, k); }
            if (m == 4) { glMatrixMode(GL_TEXTURE); glLoadIdentity(); glTranslatef(0.3f, 0.1f, 0); glMatrixMode(GL_MODELVIEW); glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(-1, -1); }
            glEnableClientState(GL_VERTEX_ARRAY); glEnableClientState(GL_COLOR_ARRAY); glEnableClientState(GL_TEXTURE_COORD_ARRAY); glDisableClientState(GL_NORMAL_ARRAY);
            if (m == 5) {                                      /* half of the corners are in the buffer */
                glBindBuffer(GL_ARRAY_BUFFER, b[0]);
                if (way) glBufferData(GL_ARRAY_BUFFER, nv / 2 * 24, d, GL_STATIC_DRAW); else glBufferData(GL_ARRAY_BUFFER, nv / 2 * 12, f, GL_STATIC_DRAW);
            }
            const char *z = 0;
            if (way) glVertexPointer(3, GL_DOUBLE, 0, m == 5 ? (const void *)z : d); else glVertexPointer(3, GL_FLOAT, 0, m == 5 ? (const void *)z : f);
            glBindBuffer(GL_ARRAY_BUFFER, 0);
            glColorPointer(4, GL_UNSIGNED_BYTE, 0, col); glTexCoordPointer(2, GL_FLOAT, 0, tc);
            if (m >= 3) glDrawElements(GL_TRIANGLES, m == 5 ? ni / 2 : ni, GL_UNSIGNED_SHORT, ix); else glDrawArrays(GL_QUADS, 0, nv);
            if (m == 5 && !way) glDrawElements(GL_TRIANGLES, ni, GL_UNSIGNED_SHORT, ix);       /* the rest: nothing, and no crash */
            glDisable(GL_CULL_FACE); glDisable(GL_FOG); glDisable(GL_POLYGON_OFFSET_FILL);
            glMatrixMode(GL_TEXTURE); glLoadIdentity(); glMatrixMode(GL_MODELVIEW);
            glFinish();
            if (!way) memcpy(keep, g_px, sizeof keep);
        }
        int differ = 0, drawn = 0;
        for (int i = 0; i < W * H; i++) { differ += keep[i] != g_px[i]; drawn += keep[i] != keep[0]; }
        char s[96]; snprintf(s, sizeof s, "the short way draws the same: %s (%d differ, %d drawn)", names[m], differ, drawn);
        ok(!differ && drawn > W * H / 10, s);
    }
    glDisableClientState(GL_VERTEX_ARRAY); glDisableClientState(GL_COLOR_ARRAY); glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glPopAttrib(); glDeleteTextures(1, &t); glDeleteBuffers(3, b);
}

int main(int argc, char **argv)
{
    abi.abi = 2; abi.ms = t_ms; abi.canvas = t_canvas; abi.gl = t_gl;
    for (int i = 0; i < 64; i++) g_px[1920 * 1080 + i] = 0x5A5A5A5A;
    long b0 = blocks, p0 = pages;
    ok(hv_gl_begin(), "a context");
    if (argc > 1 && !strcmp(argv[1], "--speed")) { if (argc > 2) t_cores = atoi(argv[2]); speed(); return 0; }
    static uint32_t one[NSCENES][W * H];
    textures();
    for (int i = 0; i < NSCENES; i++) {
        scene(i); glFinish();
        GLenum e = glGetError();
        char s[80]; snprintf(s, sizeof s, "scene %s without an error (%x)", scenes[i].name, e); ok(!e, s);
        int n = 0;
        for (int k = 1; k < W * H; k++) n += g_px[k] != g_px[0];
        snprintf(s, sizeof s, "scene %s has something in it", scenes[i].name); ok(n > W * H / 20, s);
        if (argc > 1 && !strcmp(argv[1], "--sums")) {
            uint32_t sum = 2166136261u;
            for (int k = 0; k < W * H; k++) sum = (sum ^ g_px[k]) * 16777619u;
            printf("%s %08x\n", scenes[i].name, sum);
        } else if (argc > 1) {
            snprintf(s, sizeof s, "%s/own-%s.ppm", argv[1], scenes[i].name);
            FILE *f = fopen(s, "wb");
            fprintf(f, "P6 %d %d 255\n", W, H);
            for (int k = 0; k < W * H; k++) { fputc((int)(g_px[k] >> 16 & 255), f); fputc((int)(g_px[k] >> 8 & 255), f); fputc((int)(g_px[k] & 255), f); }
            fclose(f);
        }
    }
    t_seams(); t_exact(); t_rest(); t_quick();
    /* The same again, once more with one core and then with four
       (kernel/smp.c), each shape wanted at once and only at the end: to the
       bit the same pictures. */
    for (int way = 0; way < 3; way++) {
        static const char *const how[] = { "one core", "four cores", "four cores, at the end" };
        t_cores = way ? 4 : 1;
        (TABLE)->late(hv_gl_here(), way == 2);
        for (int i = 0; i < NSCENES; i++) {
            scene(i); if (way == 2) glFinish();
            if (!way) { memcpy(one[i], g_px, sizeof one[i]); continue; }
            int d = 0; for (int k = 0; k < W * H; k++) d += one[i][k] != g_px[k];
            char s[96]; snprintf(s, sizeof s, "scene %s with %s (%d differ)", scenes[i].name, how[way], d); ok(!d, s);
        }
        t_seams(); t_exact(); t_rest(); t_quick();
    }
    ok(blocks > b0 && pages > p0, "memory was used");
    const haven_gl_t *G = TABLE;
    hv_glctx *c = G->create();
    long b1 = blocks, p1 = pages;
    G->target(c, g_px, W, H, W); G->Enable(c, GL_STENCIL_TEST);
    G->TexImage2D(c, GL_TEXTURE_2D, 0, GL_RGBA, 128, 128, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0); G->GenerateMipmap(c, GL_TEXTURE_2D);
    G->NewList(c, 5, GL_COMPILE); for (int i = 0; i < 1000; i++) G->Vertex4f(c, 0, 0, 0, 1); G->EndList(c);
    G->PushAttrib(c, 0xFFFFF); G->BindBuffer(c, GL_ARRAY_BUFFER, 3); G->BufferData(c, GL_ARRAY_BUFFER, 100000, 0, GL_STATIC_DRAW);
    (void)g_px;
    ok(blocks + pages > b1 + p1 && !G->GetError(c), "a second context, beside the first");
    G->BufferData(c, GL_ARRAY_BUFFER, 300 << 20, 0, GL_STATIC_DRAW);
    ok(G->GetError(c) == GL_OUT_OF_MEMORY, "one app does not get all of the memory");
    G->destroy(c);
    ok(blocks == b1 - 2 && pages <= p1, "a context that ends gives everything back");
    printf("%d/%d passed\n", done - bad, done);
    return bad != 0;
}

/* shapes.c -- 3D Tour: chrome, glass and a floor that mirrors them. The
   chrome looks up its colour in a picture by the way its side faces (texture
   coordinates made by OpenGL: GL_SPHERE_MAP). */
#include "tour.h"

static GLuint tx_room, tx_floor, li_knot, li_ring, li_cube;
static float  yaw = 25, pitch = 14, away = 10;

static void knot(int n, int m)                 /* a tube along a knot */
{
    for (int i = 0; i < n; i++) {
        glBegin(GL_TRIANGLE_STRIP);
        for (int j = 0; j <= m; j++)
            for (int e = 1; e >= 0; e--) {
                float P[2][3], T[3], A[3], B[3], a = (float)(i + e) * 6.2831853f / (float)n, b = (float)j * 6.2831853f / (float)m;
                for (int q = 0; q < 2; q++) {
                    float t = a + (float)q * 0.01f, r = 1.25f + 0.55f * cosf(3 * t);
                    P[q][0] = r * cosf(2 * t); P[q][1] = r * sinf(2 * t); P[q][2] = -0.62f * sinf(3 * t);
                }
                float l = 0;
                for (int q = 0; q < 3; q++) { T[q] = P[1][q] - P[0][q]; l += T[q] * T[q]; }
                l = sqrtf(l); for (int q = 0; q < 3; q++) T[q] /= l;
                float U[3] = { P[0][0], P[0][1], P[0][2] }, d = U[0] * T[0] + U[1] * T[1] + U[2] * T[2];       /* outwards, across the tube */
                l = 0;
                for (int q = 0; q < 3; q++) { A[q] = U[q] - T[q] * d; l += A[q] * A[q]; }
                l = sqrtf(l); for (int q = 0; q < 3; q++) A[q] /= l;
                B[0] = T[1] * A[2] - T[2] * A[1]; B[1] = T[2] * A[0] - T[0] * A[2]; B[2] = T[0] * A[1] - T[1] * A[0];
                float c = cosf(b), s = sinf(b), N[3];
                for (int q = 0; q < 3; q++) N[q] = A[q] * c + B[q] * s;
                glNormal3fv(N);
                glVertex3f(P[0][0] + N[0] * 0.33f, P[0][1] + N[1] * 0.33f, P[0][2] + N[2] * 0.33f);
            }
        glEnd();
    }
}
static void ring(float R, float r, int n, int m)
{
    for (int i = 0; i < n; i++) {
        glBegin(GL_TRIANGLE_STRIP);
        for (int j = 0; j <= m; j++)
            for (int e = 0; e < 2; e++) {
                float a = (float)(i + e) * 6.2831853f / (float)n, b = (float)j * 6.2831853f / (float)m;
                glNormal3f(cosf(a) * cosf(b), sinf(b), sinf(a) * cosf(b));
                glVertex3f((R + r * cosf(b)) * cosf(a), r * sinf(b), (R + r * cosf(b)) * sinf(a));
            }
        glEnd();
    }
}
static void cube(float s)
{
    static const float n[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
    glBegin(GL_QUADS);
    for (int f = 0; f < 6; f++) {
        const float *a = n[f];
        float u[3] = { a[1] + a[2], 0, -a[0] }, v[3] = { a[1] * u[2] - a[2] * u[1], a[2] * u[0] - a[0] * u[2], a[0] * u[1] - a[1] * u[0] };
        glNormal3fv(a);
        for (int i = 0; i < 4; i++) {
            float x = i == 1 || i == 2 ? s : -s, y = i > 1 ? s : -s;
            glVertex3f(a[0] * s + u[0] * x + v[0] * y, a[1] * s + u[1] * x + v[1] * y, a[2] * s + u[2] * x + v[2] * y);
        }
    }
    glEnd();
}
static void make(void)
{
    static uint32_t p[256 * 256];
    for (int y = 0; y < 256; y++) for (int x = 0; x < 256; x++) {      /* a room at sunset, as a silver ball shows it */
        float u = (float)x / 128 - 1, v = 1 - (float)y / 128, d = u * u + v * v, e;
        if (d > 1) d = 1;
        e = v * 2 * sqrtf(1 - d * 0.98f) + (cloud((float)x * 0.03f, (float)y * 0.03f, 5) - 0.5f) * 0.25f;
        if (e > 0) p[y * 256 + x] = rgb(mixf(1.0f, 0.16f, clampf(e * 1.5f, 0, 1)), mixf(0.80f, 0.30f, clampf(e * 1.3f, 0, 1)), mixf(0.62f, 0.66f, clampf(e * 1.6f, 0, 1)));
        else p[y * 256 + x] = rgb(mixf(0.42f, 0.05f, clampf(-e * 1.6f, 0, 1)), mixf(0.24f, 0.05f, clampf(-e * 1.6f, 0, 1)), mixf(0.30f, 0.09f, clampf(-e * 1.6f, 0, 1)));
        float s = (u + 0.35f) * (u + 0.35f) + (v - 0.42f) * (v - 0.42f);
        if (s < 0.018f) p[y * 256 + x] = 0xffffffff;
    }
    tx_room = texture(256, 256, p, 0);
    for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) p[y * 64 + x] = ((x ^ y) & 32) ? 0xff39435c : 0xff1c2233;
    tx_floor = texture(64, 64, p, 1);
    li_knot = glGenLists(3); li_ring = li_knot + 1; li_cube = li_knot + 2;
    glNewList(li_cube, GL_COMPILE); cube(0.55f); glEndList();
}
static void tune(void)
{
    static const int fine[3][4] = { { 90, 9, 20, 9 }, { 180, 18, 40, 18 }, { 300, 30, 72, 32 } }, *f;
    f = fine[look.detail];
    glNewList(li_knot, GL_COMPILE); knot(f[0], f[1]); glEndList();
    glNewList(li_ring, GL_COMPILE); ring(0.62f, 0.24f, f[2], f[3]); glEndList();
}
static void things(float t)
{
    static const float white[4] = { 1, 1, 1, 1 }, shine = 60;
    glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, tx_room);
    glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP); glTexGeni(GL_T, GL_TEXTURE_GEN_MODE, GL_SPHERE_MAP);
    glEnable(GL_TEXTURE_GEN_S); glEnable(GL_TEXTURE_GEN_T);
    glColor3f(1, 1, 1);
    glPushMatrix(); glTranslatef(0, 2.55f, 0); glRotatef(t * 24, 0, 1, 0); glRotatef(t * 9, 1, 0, 0); glCallList(li_knot); glPopMatrix();
    glDisable(GL_TEXTURE_GEN_S); glDisable(GL_TEXTURE_GEN_T); glDisable(GL_TEXTURE_2D);

    glEnable(GL_LIGHTING); glEnable(GL_LIGHT0);
    glEnable(GL_COLOR_MATERIAL); glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, white); glMaterialfv(GL_FRONT_AND_BACK, GL_SHININESS, &shine);
    static const uint8_t c[6][3] = { { 255, 69, 58 }, { 255, 159, 10 }, { 48, 209, 88 }, { 100, 210, 255 }, { 10, 132, 255 }, { 191, 90, 242 } };
    for (int i = 0; i < 6; i++) {
        float a = (float)i * 1.0471976f + t * 0.25f;
        glPushMatrix();
        glTranslatef(cosf(a) * 3.4f, 1.05f + 0.35f * sinf(t * 1.4f + (float)i), sinf(a) * 3.4f);
        glRotatef(t * 40 + (float)i * 50, 0.4f, 1, 0.3f);
        glColor3ubv(c[i]);
        glCallList(i & 1 ? li_cube : li_ring);
        glPopMatrix();
    }
    glDisable(GL_LIGHTING);
}
static void floor_(float alpha)
{
    glColor4f(1, 1, 1, alpha);
    glBegin(GL_QUADS);
    glTexCoord2f(-4, -4); glVertex3f(-7, 0, -7); glTexCoord2f(-4, 4); glVertex3f(-7, 0, 7);
    glTexCoord2f(4, 4); glVertex3f(7, 0, 7); glTexCoord2f(4, -4); glVertex3f(7, 0, -7);
    glEnd();
}
static void draw(const tick_t *k)
{
    static const float sun[4] = { -0.5f, 1, 0.7f, 0 }, amb[4] = { 0.3f, 0.3f, 0.34f, 1 };
    yaw += k->dx * 0.4f + (float)k->side * 90 * k->dt + (k->dx || k->side ? 0 : k->dt * 5);
    pitch = clampf(pitch + k->dy * 0.3f, 3, 85);
    away = clampf(away - (float)k->wheel * 0.6f - (float)k->fwd * 6 * k->dt, 4, 18);
    if (k->show) { yaw = 25 + k->t * 20; pitch = 14 + k->t * 3; away = 10 - k->t * 0.5f; }
    lens(50, k->aspect, 0.5f, 60);
    sky(0x141a2c, 0x46507a, -0.1f);
    glTranslatef(0, -0.3f, -away); glRotatef(pitch, 1, 0, 0); glRotatef(yaw, 0, 1, 0); glTranslatef(0, -1.4f, 0);
    glLightfv(GL_LIGHT0, GL_POSITION, sun); glLightModelfv(GL_LIGHT_MODEL_AMBIENT, amb);

    /* the mirror: note where the floor is, draw everything upside down there,
       then the floor over it, half see-through */
    if (look.full) {
        glClear(GL_STENCIL_BUFFER_BIT);
        glEnable(GL_STENCIL_TEST); glStencilFunc(GL_ALWAYS, 1, 1); glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
        glColorMask(0, 0, 0, 0); glDepthMask(0); floor_(1); glColorMask(1, 1, 1, 1); glDepthMask(1);
        glStencilFunc(GL_EQUAL, 1, 1); glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
        glPushMatrix(); glScalef(1, -1, 1); glLightfv(GL_LIGHT0, GL_POSITION, sun); things(k->t); glPopMatrix();
        glLightfv(GL_LIGHT0, GL_POSITION, sun);
        glDisable(GL_STENCIL_TEST);
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }
    glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, tx_floor); floor_(0.72f);
    glDisable(GL_TEXTURE_2D); glDisable(GL_BLEND);
    things(k->t);
}
const place_t shapes = { "Shapes", "Drag to turn, wheel to come closer", make, tune, draw };

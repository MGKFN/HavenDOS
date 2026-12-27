/* planets.c -- 3D Tour: a sun with planets. Their pictures are made up from
   noise when the place is first opened. */
#include "tour.h"

enum { SUN, SAND, EARTH, MOON, GAS, RING, NTEX };
static GLuint tx[NTEX], li_ball, li_stars;
static float  yaw = 20, pitch = 18, away = 17;

/* a map that goes around: noise on a cylinder, squeezed at the poles by the ball itself */
static float around(int x, int y, int w, int h, float size, int seed)
{
    float a = (float)x * 6.2831853f / (float)w, t = (float)y / (float)h * 3.1415927f, r = sinf(t) * size;
    return cloud(r * cosf(a) + 31 + cosf(t) * size * 0.7f, r * sinf(a) + 47 - cosf(t) * size * 0.9f, seed);
}
static void make(void)
{
    enum { W = 256, H = 128 };
    static uint32_t p[W * H];
    for (int k = 0; k < RING; k++) {
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            float n = around(x, y, W, H, 3.2f, k * 11), pole = fabsf((float)y / H * 2 - 1);
            uint32_t c = 0;
            if (k == SUN) c = rgb(1.0f, 0.62f + n * 0.5f, 0.10f + n * 0.5f);
            if (k == SAND) c = rgb(0.55f + n * 0.4f, 0.36f + n * 0.32f, 0.24f + n * 0.25f);
            if (k == MOON) c = rgb(0.35f + n * 0.5f, 0.35f + n * 0.5f, 0.37f + n * 0.5f);
            if (k == EARTH) {
                if (n < 0.50f) c = rgb(0.05f, 0.18f + n * 0.3f, 0.42f + n * 0.45f);
                else c = n > 0.66f ? rgb(0.55f, 0.48f, 0.38f) : rgb(0.20f + (n - 0.5f) * 1.6f, 0.45f, 0.18f);
                float cl = clampf((around(x, y, W, H, 5.5f, 77) - 0.52f) * 5, 0, 0.9f), ice = clampf((pole - 0.80f + n * 0.12f) * 9, 0, 1);
                if (ice > cl) cl = ice;
                c = rgb(mixf((float)(c >> 16 & 255) / 255, 1, cl), mixf((float)(c >> 8 & 255) / 255, 1, cl), mixf((float)(c & 255) / 255, 1, cl));
            }
            if (k == GAS) {
                float b = noise((float)y * 0.11f + n * 2.2f, 3, 9);
                c = rgb(0.72f + b * 0.25f, 0.56f + b * 0.30f, 0.38f + b * 0.36f);
            }
            p[y * W + x] = c;
        }
        tx[k] = texture(W, H, p, 1);
    }
    for (int x = 0; x < 128; x++) {
        float n = noise((float)x * 0.22f, 1, 60);
        uint32_t a = x < 3 || x > 124 || (x > 76 && x < 83) ? 10 : (uint32_t)(70 + n * 170);
        p[x] = p[128 + x] = (rgb(0.78f + n * 0.2f, 0.68f + n * 0.2f, 0.52f + n * 0.2f) & 0xffffff) | a << 24;
    }
    tx[RING] = texture(128, 2, p, 0);
    li_ball = glGenLists(2); li_stars = li_ball + 1;
}
static void tune(void)
{
    static const int round[3] = { 8, 16, 32 }, stars[3] = { 400, 1100, 2600 };
    GLUquadric *q = gluNewQuadric();
    gluQuadricTexture(q, GL_TRUE);
    glNewList(li_ball, GL_COMPILE); gluSphere(q, 1, round[look.detail] * 2, round[look.detail] * 5 / 4); glEndList();
    gluDeleteQuadric(q);
    srand(5);
    glNewList(li_stars, GL_COMPILE);
    glBegin(GL_POINTS);
    for (int i = 0; i < stars[look.detail]; i++) {
        float z = (float)(rand() % 20001) / 10000 - 1, a = (float)(rand() % 62832) / 10000, r = sqrtf(1 - z * z), b = 0.25f + (float)(rand() % 100) / 133;
        glColor3f(b, b * (i % 5 ? 1 : 0.85f), b * (i % 7 ? 1 : 0.7f));
        glVertex3f(r * cosf(a) * 80, z * 80, r * sinf(a) * 80);
    }
    glEnd();
    glEndList();
}
static void ball(int k, float r, float spin)
{
    glPushMatrix();
    glRotatef(spin, 0, 1, 0); glRotatef(-90, 1, 0, 0); glScalef(r, r, r);
    glBindTexture(GL_TEXTURE_2D, tx[k]);
    glCallList(li_ball);
    glPopMatrix();
}
static void path(float r)
{
    glDisable(GL_TEXTURE_2D); glDisable(GL_LIGHTING); glColor3f(0.20f, 0.23f, 0.32f);
    glBegin(GL_LINE_LOOP);
    for (int i = 0; i < 96; i++) glVertex3f(cosf((float)i * 0.0654498f) * r, 0, sinf((float)i * 0.0654498f) * r);
    glEnd();
    glColor3f(1, 1, 1); glEnable(GL_TEXTURE_2D); glEnable(GL_LIGHTING);
}
static void draw(const tick_t *k)
{
    static const float here[4] = { 0, 0, 0, 1 }, amb[4] = { 0.10f, 0.10f, 0.13f, 1 }, lit[4] = { 1.15f, 1.12f, 1.05f, 1 };
    yaw += k->dx * 0.3f + (float)k->side * 60 * k->dt + (k->dx || k->side ? 0 : k->dt * 2);
    pitch = clampf(pitch + k->dy * 0.3f, -85, 85);
    away = clampf(away - (float)k->wheel * 1.2f - (float)k->fwd * 10 * k->dt, 5, 45);
    if (k->show) { yaw = 20 + k->t * 15; pitch = 18; away = 17 - k->t; }
    lens(48, k->aspect, 0.5f, 140);
    glClearColor(0.012f, 0.016f, 0.04f, 1); glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glPushMatrix(); glRotatef(pitch, 1, 0, 0); glRotatef(yaw, 0, 1, 0); glCallList(li_stars); glPopMatrix();
    glTranslatef(0, 0, -away); glRotatef(pitch, 1, 0, 0); glRotatef(yaw, 0, 1, 0);
    glLightfv(GL_LIGHT0, GL_POSITION, here); glLightfv(GL_LIGHT0, GL_DIFFUSE, lit); glLightModelfv(GL_LIGHT_MODEL_AMBIENT, amb);
    glEnable(GL_LIGHT0); glEnable(GL_COLOR_MATERIAL); glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
    glEnable(GL_NORMALIZE); glEnable(GL_TEXTURE_2D); glColor3f(1, 1, 1);

    ball(SUN, 1.7f, k->t * 4);                                 /* gives light, gets none */
    path(3.4f); path(6.2f); path(10.5f);
    glPushMatrix(); glRotatef(k->t * 22 + 200, 0, 1, 0); glTranslatef(3.4f, 0, 0); ball(SAND, 0.38f, k->t * 30); glPopMatrix();
    glPushMatrix(); glRotatef(k->t * 11 + 290, 0, 1, 0); glTranslatef(6.2f, 0, 0);
    ball(EARTH, 0.85f, k->t * 25);
    glRotatef(k->t * 50, 0, 1, 0); glTranslatef(1.5f, 0.15f, 0); ball(MOON, 0.22f, 0);
    glPopMatrix();
    glPushMatrix(); glRotatef(k->t * 5 + 230, 0, 1, 0); glTranslatef(10.5f, 0, 0);
    ball(GAS, 1.35f, k->t * 40);
    glRotatef(22, 1, 0, 0.3f);
    glBindTexture(GL_TEXTURE_2D, tx[RING]); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDisable(GL_LIGHTING);
    glBegin(GL_TRIANGLE_STRIP);
    for (int i = 0; i <= 72; i++) {
        float a = (float)i * 0.0872665f, x = cosf(a), z = sinf(a);
        glTexCoord2f(0, 0.5f); glVertex3f(x * 1.75f, 0, z * 1.75f);
        glTexCoord2f(1, 0.5f); glVertex3f(x * 3.0f, 0, z * 3.0f);
    }
    glEnd();
    glPopMatrix();
}
const place_t planets = { "Planets", "Drag to turn, wheel to come closer or go out", make, tune, draw };

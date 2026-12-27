/* island.c -- 3D Tour: an island to walk over. The ground is a height for
   every metre; its light is worked out once and kept in the colours. */
#include "tour.h"

#define N 128                                  /* metres across */
#define PART 16                                /* drawn in parts, only those in view */
static float    H[N + 1][N + 1];
static GLuint   tx_ground, tx_water, li_part, li_tree[2];
static struct { float x, y, z, size, turn; int kind; } tree[520];
static int      ntree;
static float    px = 40, pz = 78, yaw = 120, pitch = 4, eye;       /* the walker */
static int      walking;

static float at(int x, int z) { return x < 0 || z < 0 || x > N || z > N ? -3 : H[z][x]; }
static float ground(float x, float z)
{
    int i = (int)floorf(x), j = (int)floorf(z);
    float u = x - (float)i, v = z - (float)j;
    return mixf(mixf(at(i, j), at(i + 1, j), u), mixf(at(i, j + 1), at(i + 1, j + 1), u), v);
}
static void up(int x, int z, float *n)
{
    n[0] = at(x - 1, z) - at(x + 1, z); n[1] = 2; n[2] = at(x, z - 1) - at(x, z + 1);
    float l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    n[0] /= l; n[1] /= l; n[2] /= l;
}
static void corner(int x, int z)
{
    float n[3], y = at(x, z), k = cloud((float)x * 0.35f, (float)z * 0.35f, 40), r, g, b;
    up(x, z, n);
    float light = 0.42f + 0.75f * clampf(n[0] * 0.55f + n[1] * 0.62f + n[2] * 0.35f, 0, 1);
    float q = y + (k - 0.5f) * 2.4f;
    if (y < 0.55f)      { r = 0.86f; g = 0.78f; b = 0.56f; }                                       /* sand */
    else if (n[1] < 0.72f || q > 11) { r = 0.50f + k * 0.12f; g = 0.47f + k * 0.12f; b = 0.45f + k * 0.12f; }      /* rock */
    else                { r = 0.24f + k * 0.18f; g = 0.50f + k * 0.14f; b = 0.19f + k * 0.06f; }   /* grass */
    if (q > 14.5f && n[1] > 0.6f) r = g = b = 0.95f;                                               /* snow */
    if (y < 0) { float d = clampf(-y / 2.6f, 0, 1) / light; r = mixf(r, 0.18f, d); g = mixf(g, 0.30f, d); b = mixf(b, 0.33f, d); }
    glColor3f(r * light, g * light, b * light);
    glTexCoord2f((float)x * 0.25f, (float)z * 0.25f);
    glVertex3f((float)x, y, (float)z);
}
static void cone(float y0, float y1, float r, float cr, float cg, float cb)
{
    glBegin(GL_TRIANGLE_FAN);
    glColor3f(cr * 1.15f, cg * 1.15f, cb * 1.15f); glVertex3f(0, y1, 0);
    for (int i = 0; i <= 7; i++) {
        float a = (float)i * 6.2831853f / 7, s = 0.62f + 0.38f * cosf(a - 0.6f);
        glColor3f(cr * s, cg * s, cb * s); glVertex3f(sinf(a) * r, y0, cosf(a) * r);
    }
    glEnd();
}
static void make(void)
{
    static uint32_t p[128 * 128];
    for (int j = 0; j <= N; j++) for (int i = 0; i <= N; i++) {
        float x = (float)i / N * 2 - 1, z = (float)j / N * 2 - 1, d = sqrtf(x * x + z * z);
        float hill = cloud((float)i * 0.035f, (float)j * 0.035f, 7), top = clampf(1 - sqrtf((x + 0.15f) * (x + 0.15f) + (z + 0.2f) * (z + 0.2f)) * 1.9f, 0, 1);
        H[j][i] = (hill * 1.5f - 0.1f) * 9 * clampf(1.12f - d * d * 1.35f, -0.4f, 1) + top * top * 16 * (0.55f + hill * 0.6f) - 2.4f;
        if (H[j][i] < -3) H[j][i] = -3;
    }
    for (int y = 0; y < 128; y++) for (int x = 0; x < 128; x++) {      /* wraps: the noise is made of whole periods */
        float v = 0;
        for (int o = 0, f = 8; o < 4; o++, f *= 2) {                   /* blend both ends together */
            float a = (float)x * (float)f / 128, b = (float)y * (float)f / 128, s = (float)x / 128, t = (float)y / 128;
            float n = mixf(mixf(noise(a, b, o), noise(a - (float)f, b, o), s), mixf(noise(a, b - (float)f, o), noise(a - (float)f, b - (float)f, o), s), t);
            v += (n - 0.5f) * 0.42f;
        }
        p[y * 128 + x] = rgb(0.86f + v, 0.86f + v, 0.86f + v);
    }
    tx_ground = texture(128, 128, p, 1);
    for (int i = 0; i < 128 * 128; i++) {
        float v = (float)(p[i] & 255) / 255 - 0.86f;
        p[i] = (rgb(0.17f + v * 0.5f, 0.45f + v * 0.6f, 0.62f + v * 0.6f) & 0xffffff) | 0xc8000000u;
    }
    tx_water = texture(128, 128, p, 1);

    li_part = glGenLists((N / PART) * (N / PART));
    for (int k = 0; k < 2; k++) {
        li_tree[k] = glGenLists(1);
        glNewList(li_tree[k], GL_COMPILE);
        cone(0, 1.6f, 0.16f, 0.40f, 0.27f, 0.17f);
        if (k) { cone(0.6f, 2.3f, 0.95f, 0.17f, 0.42f, 0.22f); cone(1.4f, 3.0f, 0.72f, 0.19f, 0.47f, 0.24f); cone(2.2f, 3.7f, 0.46f, 0.22f, 0.53f, 0.27f); }
        else { cone(0.9f, 2.6f, 1.0f, 0.36f, 0.55f, 0.18f); cone(1.0f, 0.55f, 1.0f, 0.24f, 0.38f, 0.12f); }
        glEndList();
    }
    srand(3);
    for (int i = 0; i < 20000 && ntree < 520; i++) {
        float x = 6 + (float)(rand() % 11600) / 100, z = 6 + (float)(rand() % 11600) / 100, y = ground(x, z), n[3];
        up((int)x, (int)z, n);
        if (y < 0.9f || y > 10 || n[1] < 0.82f || noise(x * 0.09f, z * 0.09f, 90) < 0.45f) continue;
        tree[ntree].x = x; tree[ntree].z = z; tree[ntree].y = y - 0.15f; tree[ntree].turn = (float)(rand() % 360);
        tree[ntree].size = 0.75f + (float)(rand() % 60) / 100; tree[ntree].kind = y > 4 || rand() % 3 == 0;
        ntree++;
    }
}
static void tune(void)
{
    int s = look.detail ? 1 : 2;                                      /* metres between two corners */
    for (int b = 0; b < N / PART; b++) for (int a = 0; a < N / PART; a++) {
        glNewList(li_part + (GLuint)(b * (N / PART) + a), GL_COMPILE);
        for (int z = b * PART; z < (b + 1) * PART; z += s) {
            glBegin(GL_TRIANGLE_STRIP);
            for (int x = a * PART; x <= (a + 1) * PART; x += s) { corner(x, z); corner(x, z + s); }
            glEnd();
        }
        glEndList();
    }
}
static void draw(const tick_t *k)
{
    static const float haze[3][2] = { { 14, 75 }, { 30, 150 }, { 70, 260 } };
    const float end = haze[look.far][1];
    const int   most = look.detail == 2 ? 520 : look.detail ? 260 : 110, trees = most < ntree ? most : ntree, sea = look.far == 2 ? 7 : 3;
    const float fog[4] = { 0.76f, 0.86f, 0.94f, 1 };
    float x, y, z, tx, ty, tz;
    if (k->fwd || k->side || k->dx || k->dy) walking = 1;
    if (walking && !k->show) {
        float a, s = (k->run ? 11.0f : 5.0f) * k->dt;
        yaw += k->dx * 0.25f; pitch = clampf(pitch + k->dy * 0.25f, -80, 80);
        a = yaw * 0.0174533f;
        px = clampf(px + (sinf(a) * (float)k->fwd + cosf(a) * (float)k->side) * s, 2, N - 2);
        pz = clampf(pz + (-cosf(a) * (float)k->fwd + sinf(a) * (float)k->side) * s, 2, N - 2);
        y = fmaxf(ground(px, pz), -0.6f) + 1.7f;
        eye = eye ? mixf(eye, y, clampf(k->dt * 9, 0, 1)) : y;
        x = px; y = eye; z = pz;
        float b = pitch * 0.0174533f;
        tx = x + sinf(a) * cosf(b); ty = y - sinf(b); tz = z - cosf(a) * cosf(b);
    } else {                                                          /* nobody at the keys: fly around it */
        float a = k->t * 0.11f + 2.4f;
        x = 64 + sinf(a) * 58; z = 64 + cosf(a) * 58; y = 13 + 5 * sinf(k->t * 0.17f);
        tx = 60; ty = 4; tz = 58;
    }
    float dir[3] = { tx - x, ty - y, tz - z }, l = sqrtf(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
    lens(62, k->aspect, 0.15f, 260);
    sky(0x3f86d8, 0xc2dbf0, -dir[1] / l * 1.65f);
    glFogi(GL_FOG_MODE, GL_LINEAR); glFogf(GL_FOG_START, haze[look.far][0]); glFogf(GL_FOG_END, end); glFogfv(GL_FOG_COLOR, fog);
    glEnable(GL_FOG); glEnable(GL_DEPTH_TEST);
    gluLookAt(x, y, z, tx, ty, tz, 0, 1, 0);

    glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, tx_ground);
    for (int b = 0; b < N / PART; b++) for (int a = 0; a < N / PART; a++) {
        float cx = (float)(a * PART + PART / 2) - x, cz = (float)(b * PART + PART / 2) - z;
        if (cx * dir[0] + cz * dir[2] < -14 * l) continue;            /* behind */
        if (cx * cx + cz * cz > (end + 12) * (end + 12)) continue;    /* in the haze */
        glCallList(li_part + (GLuint)(b * (N / PART) + a));
    }
    glDisable(GL_TEXTURE_2D);
    for (int i = 0; i < trees; i++) {
        float cx = tree[i].x - x, cz = tree[i].z - z;
        if (cx * dir[0] + cz * dir[2] < -2 * l || cx * cx + cz * cz > end * end) continue;
        glPushMatrix();
        glTranslatef(tree[i].x, tree[i].y, tree[i].z); glRotatef(tree[i].turn, 0, 1, 0);
        glScalef(tree[i].size, tree[i].size * (1 + 0.03f * sinf(k->t * 1.3f + tree[i].x)), tree[i].size);
        glCallList(li_tree[tree[i].kind]);
        glPopMatrix();
    }
    /* the sea, last: what is under it shines through */
    glEnable(GL_TEXTURE_2D); glBindTexture(GL_TEXTURE_2D, tx_water);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor3f(1, 1, 1);
    /* the bottom, out to where the haze begins to hide it */
    glDisable(GL_TEXTURE_2D); glDisable(GL_BLEND); glColor3f(0.18f, 0.30f, 0.33f);
    glBegin(GL_QUADS);
    for (int j = -sea; look.full && j < 4 + sea; j++) for (int i = -sea; i < 4 + sea; i++) {
        float a = (float)i * 32, b = (float)j * 32;
        if (i >= 0 && i < 4 && j >= 0 && j < 4) continue;
        glVertex3f(a, -3, b); glVertex3f(a, -3, b + 32); glVertex3f(a + 32, -3, b + 32); glVertex3f(a + 32, -3, b);
    }
    glEnd();
    glEnable(GL_TEXTURE_2D); glColor3f(1, 1, 1);
    if (look.full) glEnable(GL_BLEND);
    float wave = 0.10f * sinf(k->t * 0.9f), off = k->t * 0.02f;
    glBegin(GL_QUADS);
    for (int j = -sea; j < 4 + sea; j++) for (int i = -sea; i < 4 + sea; i++) {
        float a = (float)i * 32, b = (float)j * 32;
        glTexCoord2f(a / 12 + off, b / 12); glVertex3f(a, wave, b);
        glTexCoord2f(a / 12 + off, (b + 32) / 12); glVertex3f(a, wave, b + 32);
        glTexCoord2f((a + 32) / 12 + off, (b + 32) / 12); glVertex3f(a + 32, wave, b + 32);
        glTexCoord2f((a + 32) / 12 + off, b / 12); glVertex3f(a + 32, wave, b);
    }
    glEnd();
}
const place_t island = { "Island", "W A S D to walk, Shift to run, drag to look", make, tune, draw };

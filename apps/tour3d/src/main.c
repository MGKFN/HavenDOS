/* main.c -- 3D Tour: the window, the keys and the bar at the bottom. The
   three places are in island.c, shapes.c and planets.c.

   It is also the example for 3D and for a benchmark in the SDK (sdk/README.md):
       hv_gl_begin();   gl... calls;   hv_gl_end();   text and buttons */
#include "tour.h"

static uint32_t hash(int x, int y, int s)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)s * 2246822519u;
    h = (h ^ h >> 13) * 1274126177u;
    return h ^ h >> 16;
}
float noise(float x, float y, int seed)
{
    int ix = (int)floorf(x), iy = (int)floorf(y);
    float u = x - (float)ix, v = y - (float)iy;
    u = u * u * (3 - 2 * u); v = v * v * (3 - 2 * v);
#define H(a, b) ((float)(hash(ix + (a), iy + (b), seed) & 0xffff) / 65535.0f)
    return mixf(mixf(H(0, 0), H(1, 0), u), mixf(H(0, 1), H(1, 1), u), v);
#undef H
}
float cloud(float x, float y, int seed)
{
    return noise(x, y, seed) * 0.53f + noise(x * 2, y * 2, seed + 1) * 0.27f + noise(x * 4, y * 4, seed + 2) * 0.13f + noise(x * 8, y * 8, seed + 3) * 0.07f;
}
/* ── the graphics settings (sdk/include/haven.h, hv_setting) ── */
enum { G_SIZE, G_FAR, G_DETAIL, G_SMOOTH, G_FULL, G_FPS, G_N };
static const char *const size_[] = { "Auto", "50 %", "67 %", "100 %" }, *const far_[] = { "Near", "Normal", "Far" },
                  *const detail_[] = { "Low", "Normal", "High" }, *const off_on[] = { "Off", "On" };
static hv_setting gfx[G_N] = {
    { "Resolution", size_, 4, 0, { 1, 2, 3, 3 } },
    { "View distance", far_, 3, 0, { 0, 1, 1, 2 } },
    { "Shapes and trees", detail_, 3, 0, { 0, 1, 1, 2 } },
    { "Smooth textures", off_on, 2, 0, { 0, 1, 1, 1 } },
    { "Clear water and mirrors", off_on, 2, 0, { 0, 1, 1, 1 } },
    { "Show fps", off_on, 2, 1, { -1, -1, -1, -1 } },
};
look_t look;
static GLuint tex[16];
static int    ntex, tuned = 1, tuned_for[3];         /* tuned: how often the settings changed */

static void filter(void)
{
    int s = gfx[G_SMOOTH].now;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, s ? GL_LINEAR_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, s ? GL_LINEAR : GL_NEAREST);
}
static void settings(void)
{
    look.far = gfx[G_FAR].now; look.detail = gfx[G_DETAIL].now; look.full = gfx[G_FULL].now;
    tuned++;
}

GLuint texture(int w, int h, const uint32_t *argb, int repeat)
{
    GLuint id;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    if (ntex < 16) tex[ntex++] = id;
    filter();
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_BGRA, GL_UNSIGNED_BYTE, argb);
    glGenerateMipmap(GL_TEXTURE_2D);
    return id;
}
void lens(float degrees, float aspect, float near, float far)
{
    glMatrixMode(GL_PROJECTION); glLoadIdentity();
    gluPerspective(degrees, aspect, near, far);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
}
static void col(uint32_t c) { glColor3ub((GLubyte)(c >> 16), (GLubyte)(c >> 8), (GLubyte)c); }
void sky(uint32_t top, uint32_t horizon, float middle)
{
    glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadIdentity();
    glMatrixMode(GL_MODELVIEW); glPushMatrix(); glLoadIdentity();
    glDisable(GL_DEPTH_TEST); glDepthMask(GL_FALSE);
    middle = clampf(middle, -1, 1);
    glBegin(GL_QUADS);
    col(horizon); glVertex2f(-1, -1); glVertex2f(1, -1); glVertex2f(1, middle); glVertex2f(-1, middle);
    glVertex2f(-1, middle); glVertex2f(1, middle); col(top); glVertex2f(1, middle + 1.6f); glVertex2f(-1, middle + 1.6f);
    glEnd();
    glDepthMask(GL_TRUE); glEnable(GL_DEPTH_TEST);
    glMatrixMode(GL_PROJECTION); glPopMatrix();
    glMatrixMode(GL_MODELVIEW); glPopMatrix();
}

static const place_t *const place[3] = { &island, &shapes, &planets };
static int made[3];

/* One picture of a place. 0: no memory for it. */
static int picture(int i, const tick_t *k)
{
    static const int percent[] = { 100, 50, 67, 100 };
    int p = percent[gfx[G_SIZE].now];
    if (!gfx[G_SIZE].now && !k->show) hv_gl_auto(60);
    else if (p == 100) hv_gl_resolution(0, 0);
    else hv_gl_resolution(hv_width() * p / 100, hv_height() * p / 100);
    if (!hv_gl_begin()) return 0;
    glPushAttrib(GL_ALL_ATTRIB_BITS);                      /* each place starts from the same state */
    if (!made[i]) { place[i]->make(); made[i] = 1; }
    if (tuned_for[i] != tuned) {
        for (int t = 0; t < ntex; t++) { glBindTexture(GL_TEXTURE_2D, tex[t]); filter(); }
        place[i]->tune(); tuned_for[i] = tuned;
    }
    glClear(GL_DEPTH_BUFFER_BIT);
    place[i]->draw(k);
    glPopAttrib();
    hv_gl_end();
    return 1;
}

/* The benchmark: eight seconds in every place, full screen, with the
   graphics settings as they are ("Auto" is 100 %), along a way that only the
   time decides. 0: the window was closed. */
static int benchmark(void)
{
    static hv_bench b;
    hv_input in;
    int again;
    do {
        hv_bench_begin(&b);
        b.quality = hv_graphics_name(gfx, G_N);
        for (int i = 0; i < 3; i++) {
            tick_t k = { 0 };
            uint32_t start = 0;
            k.show = 1;
            for (int n = 0; ; n++) {
                if (!hv_poll(&in)) return 0;
                if (in.key == HV_KEY_ESC) { hv_bench_stop(&b); return 1; }
                /* the first ones make the place and let the screen settle */
                if (n == 4) { start = hv_ms(); hv_bench_part(&b, place[i]->name); }
                k.t = n < 4 ? 0 : (float)(hv_ms() - start) / 1000;
                if (k.t >= 8) break;
                k.aspect = hv_height() > 0 ? (float)hv_width() / (float)hv_height() : 1;
                if (!picture(i, &k)) { hv_bench_stop(&b); return 1; }
                hv_round(14, 14, 250, 30, 9, 0x16181d);
                hv_textf(26, 20, 15, 1, 0xffffff, 0x16181d, "Benchmark %d of 3, Esc stops it", i + 1);
                hv_bench_frame(&b);
                b.w = hv_gl_width(); b.h = hv_gl_height();     /* what is drawn, not the window */
                hv_sleep(0);
            }
        }
        again = hv_bench_result(&b, "3D Tour");
    } while (again == 1);
    return again == 0;
}

int main(void)
{
    int now = 0, full = 0, mx = 0, my = 0, drag = 0;
    uint8_t held[256] = { 0 };
    uint32_t start = hv_ms(), last = start;
    hv_input in;

    hv_graphics_load(gfx, G_N, HV_HIGH);
    settings();

    while (hv_poll(&in)) {
        int w = hv_width(), h = hv_height(), code, down, bar = 52;
        uint32_t ms = hv_ms();
        tick_t k = { 0 };

        while (hv_key_event(&code, &down)) held[code & 255] = (uint8_t)down;
#define KEY(c) (held[(c) & 255])
        k.fwd  = (KEY(HV_SC_W) || KEY(HV_SC_UP)) - (KEY(HV_SC_S) || KEY(HV_SC_DOWN));
        k.side = (KEY(HV_SC_D) || KEY(HV_SC_RIGHT)) - (KEY(HV_SC_A) || KEY(HV_SC_LEFT));
        k.run  = KEY(HV_SC_LSHIFT) || KEY(HV_SC_RSHIFT);
        if (in.key >= '1' && in.key <= '3') now = in.key - '1';
        if (in.key == 'r' || in.key == 'R') gfx[G_SIZE].now = gfx[G_SIZE].now == 1 ? 3 : 1;
        if (in.key == 'f' || in.key == 'F') { full = !full; hv_fullscreen(full); }

        if (in.pressed && in.my < h - bar) drag = 1;
        else if (drag && in.down) { k.dx = (float)(in.mx - mx); k.dy = (float)(in.my - my); }
        if (!in.down) drag = 0;
        mx = in.mx; my = in.my;
        k.wheel = in.wheel;
        k.t = (float)(ms - start) / 1000;
        k.dt = clampf((float)(ms - last) / 1000, 0, 0.1f);
        last = ms;
        if (h > 0) k.aspect = (float)w / (float)h;

        if (!picture(now, &k)) {
            hv_clear(0x101014);
            hv_text(20, 20, "There is not enough memory for a 3D picture of this size.", 0, 0, 0xffffff, 0x101014);
            hv_sleep(100);
            continue;
        }

        /* what goes on top */
        if (gfx[G_FPS].now) hv_fps(14, 14);
        hv_fill(0, h - bar, w, bar, 0x16181d);
        int x = 12, y = h - bar + 9;
        for (int i = 0; i < 3; i++) {
            if (hv_button(x, y, 88, 34, place[i]->name, i == now)) now = i;
            x += 94;
        }
        if (hv_button(x + 10, y, 100, 34, "Graphics", 0) || in.key == 'g' || in.key == 'G') {
            int r = hv_graphics("3D Tour", gfx, G_N);
            if (r < 0) break;
            if (r) settings();
            memset(held, 0, sizeof held);
            last = hv_ms();
            continue;
        }
        x += 116;
        if (hv_button(x, y, 106, 34, "Benchmark", 0) || in.key == 'b' || in.key == 'B') {
            if (!benchmark()) break;
            memset(held, 0, sizeof held);
            last = hv_ms();
            continue;
        }
        x += 122;
        if (w > x + 60) hv_text_max(x, y + 9, place[now]->hint, 14, 0, 0xa8adb8, 0x16181d, w - x - 12);
        if (hv_ms() - ms < 8) hv_sleep(8 - (hv_ms() - ms));                  /* 120 a second is plenty */
        else hv_sleep(0);                                                    /* no rest, but the others get their turn */
    }
    return 0;
}

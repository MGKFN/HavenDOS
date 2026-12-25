/* ================================================================
   shell/pxsaver.c -- the screensavers in pixels (v0.9.19.5): Matrix,
   Starfield and Pipes. Each draws in any rectangle, a step at a time:
   the whole screen when the PC has been left alone (saver_stage), its
   own window (Matrix, Starfield, Pipes), or the preview in the
   Screensaver app. shell/screensaver.c keeps the text ones for a screen
   without pixels and for the Classic look.
   ================================================================ */
#include "types.h"
#include "string.h"
#include "keys.h"
#include "vga.h"
#include "wm.h"
#include "pxui.h"
#include "pxgx.h"
#include "pxstage.h"
#include "klog.h"
#include "gl3d.h"

extern uint32_t get_ticks(void);
extern uint32_t boot_ms(void);
extern void     kpoll_sleep_ms(uint32_t ms);
extern int      chrome_take_close(void);
extern int      cfg_screensaver_timeout(void);
extern void     cfg_set_screensaver_timeout(int v);
extern void     cfg_save(void);

static uint32_t rs = 0x1234567;
static uint32_t rnd(void){ rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
static int rn(int n){ return n > 0 ? (int)(rnd() % (uint32_t)n) : 0; }
static void fresh(pxui_in_t *in){ memset(in, 0, sizeof *in); in->key = -1; }

/* ── Matrix ── columns of falling characters, the head white, the tail
   fading; only the cells that changed are drawn */
#define MC 200
static struct { int16_t y, len; uint8_t every, on; } m_col[MC];
static char m_ch[MC][120];
static int  m_px, m_n, m_rows;
static void matrix(prect_t r, uint32_t f, int start)
{
    static const char set[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ@#$%&*+-=<>";
    if (start) {
        m_px = r.h > 500 ? 18 : r.h > 240 ? 14 : 9;
        m_n = r.w / px_mono_w(m_px) + 1; if (m_n > MC) m_n = MC;
        m_rows = r.h / px_mono_h(m_px) + 1; if (m_rows > 120) m_rows = 120;
        for (int x = 0; x < m_n; x++) {
            m_col[x].y = (int16_t)-rn(m_rows); m_col[x].len = (int16_t)(6 + rn(m_rows * 2 / 3 + 1));
            m_col[x].every = (uint8_t)(1 + rn(3)); m_col[x].on = 1;
        }
        px_fill(r.x, r.y, r.w, r.h, 0x020604);
    }
    int cw = px_mono_w(m_px), ch = px_mono_h(m_px);
    for (int x = 0; x < m_n; x++) {
        if (f % m_col[x].every) continue;
        int h = ++m_col[x].y, len = m_col[x].len;
        if (h >= 0 && h < m_rows) m_ch[x][h] = set[rn((int)sizeof set - 1)];
        for (int k = 0; k <= len + 1; k++) {
            int y = h - k;
            if (y < 0 || y >= m_rows) continue;
            /* the tail's colour changes slowly: every other cell, by turns */
            if (k > 2 && k <= len && ((k + h) & 1)) continue;
            int px = r.x + x * cw, py = r.y + y * ch;
            px_fill(px, py, cw, ch, 0x020604);
            if (k > len) continue;
            if (k > 1 && !rn(24)) m_ch[x][y] = set[rn((int)sizeof set - 1)];
            uint32_t c = k == 0 ? 0xeafff0 : k == 1 ? 0x9dffb8 : gx_mix(0x3be477, 0x04140a, k * 255 / (len + 1));
            px_mono(px, py, &m_ch[x][y], 1, m_px, c, 0x020604);
        }
        if (h - len > m_rows) { m_col[x].y = (int16_t)-rn(m_rows / 2 + 1); m_col[x].len = (int16_t)(6 + rn(m_rows * 2 / 3 + 1)); m_col[x].every = (uint8_t)(1 + rn(3)); }
    }
}

/* ── Starfield ── towards the viewer */
#define NS 420
static struct { int32_t x, y, z; int16_t sx, sy; uint8_t d; } st[NS];
static void star_new(int i, int any){ st[i].x = rn(40001) - 20000; st[i].y = rn(40001) - 20000; st[i].z = any ? 60 + rn(960) : 900 + rn(120); }
static void stars(prect_t r, uint32_t f, int start)
{
    (void)f;
    int n = r.w > 700 ? NS : NS / 2, cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    if (start) { px_fill(r.x, r.y, r.w, r.h, 0x03040a); for (int i = 0; i < NS; i++) { star_new(i, 1); st[i].d = 0; } }
    for (int i = 0; i < n; i++) {
        if (st[i].d) px_fill(st[i].sx - 1, st[i].sy - 1, st[i].d + 2, st[i].d + 2, 0x03040a);
        st[i].d = 0;
        st[i].z -= 7;
        if (st[i].z < 20) star_new(i, 0);
        int x = cx + st[i].x * (r.w / 8) / (st[i].z * 10), y = cy + st[i].y * (r.w / 8) / (st[i].z * 10);
        int d = st[i].z < 160 ? 4 : st[i].z < 340 ? 3 : st[i].z < 640 ? 2 : 1;
        if (r.w < 500 && d > 1) d--;
        if (x < r.x + 1 || y < r.y + 1 || x + d + 1 >= r.x + r.w || y + d + 1 >= r.y + r.h) { star_new(i, 0); continue; }
        int b = 255 - st[i].z * 210 / 1020;
        uint32_t c = gx_mix(0x03040a, i % 9 == 0 ? 0xffd9a8 : i % 5 == 0 ? 0xa8c8ff : 0xffffff, b);
        if (d > 2) px_round(x, y, d, d, d / 2, c, 0x03040a); else px_fill(x, y, d, d, c);
        st[i].sx = (int16_t)x; st[i].sy = (int16_t)y; st[i].d = (uint8_t)d;
    }
}

/* ── Pipes ── with a light on them; a new set when the screen is full */
#define NP 5
static struct { int x, y, dx, dy; uint32_t c; int life; } pp[NP];
static uint8_t p_used[160][100];
static int p_c, p_w, p_h, p_n;
static void ball(int cx, int cy, int r, uint32_t c, uint32_t bg)
{
    for (int k = r; k > 0; k -= 2) {
        int o = (r - k) / 3, l = (r - k) * 255 / r;
        uint32_t cc = l < 128 ? gx_mix(gx_mix(c, 0, 130), c, l * 2) : gx_mix(c, 0xffffff, (l - 128) * 5 / 4);
        px_round(cx - o - k, cy - o - k, 2 * k, 2 * k, k, cc, k == r ? bg : WM_BG_HERE);
    }
}
static void pipe_new(int i)
{
    static const uint32_t col[7] = { 0x30d158, 0x0a84ff, 0xff9f0a, 0xff453a, 0xbf5af2, 0x64d2ff, 0xffd60a };
    for (int k = 0; k < 40; k++) { pp[i].x = rn(p_w); pp[i].y = rn(p_h); if (!p_used[pp[i].x][pp[i].y]) break; }
    int d = rn(4); pp[i].dx = d == 0 ? 1 : d == 1 ? -1 : 0; pp[i].dy = d == 2 ? 1 : d == 3 ? -1 : 0;
    pp[i].c = col[rn(7)]; pp[i].life = 30 + rn(70);
}
static void pipes(prect_t r, uint32_t f, int start)
{
    const uint32_t bg = 0x05060a;
    if (!start && f % 2) return;
    if (start || p_n > p_w * p_h * 6 / 10) {
        p_c = r.w > 900 ? 34 : r.w > 500 ? 24 : 14;
        p_w = r.w / p_c; p_h = r.h / p_c;
        if (p_w > 160) p_w = 160;
        if (p_h > 100) p_h = 100;
        memset(p_used, 0, sizeof p_used); p_n = 0;
        px_fill(r.x, r.y, r.w, r.h, bg);
        for (int i = 0; i < NP; i++) pipe_new(i);
    }
    int ox = r.x + (r.w - p_w * p_c) / 2 + p_c / 2, oy = r.y + (r.h - p_h * p_c) / 2 + p_c / 2, rr = p_c * 26 / 100;
    for (int i = 0; i < NP; i++) {
        int turn = !rn(6), dx0 = pp[i].dx;
        for (int t = 0; ; t++) {
            int nx = pp[i].x + pp[i].dx, ny = pp[i].y + pp[i].dy;
            int bad = nx < 0 || ny < 0 || nx >= p_w || ny >= p_h || p_used[nx][ny];
            if (!turn && !bad) break;
            if (t == 5) { pp[i].life = 0; break; }
            int s = rn(2) ? 1 : -1;
            if (pp[i].dx) { pp[i].dx = 0; pp[i].dy = s; } else { pp[i].dy = 0; pp[i].dx = s; }
            turn = 0;
        }
        int x = ox + pp[i].x * p_c, y = oy + pp[i].y * p_c;
        if (pp[i].life-- <= 0) { ball(x, y, rr + 3, pp[i].c, WM_BG_HERE); pipe_new(i); continue; }
        int x1 = x + pp[i].dx * p_c, y1 = y + pp[i].dy * p_c;
        for (int k = -rr; k <= rr; k++) {
            int l = 255 - (k + rr / 3) * (k + rr / 3) * 200 / (rr * rr + 1); if (l < 40) l = 40;
            uint32_t c = l > 235 ? gx_mix(pp[i].c, 0xffffff, 70) : gx_mix(0x000000, pp[i].c, l);
            if (pp[i].dx) px_fill(x < x1 ? x : x1, y + k, p_c, 1, c);
            else px_fill(x + k, y < y1 ? y : y1, 1, p_c, c);
        }
        if (!!dx0 != !!pp[i].dx) ball(x, y, rr + 2, pp[i].c, WM_BG_HERE);      /* a joint, at a turn */
        pp[i].x += pp[i].dx; pp[i].y += pp[i].dy;
        if (!p_used[pp[i].x][pp[i].y]) { p_used[pp[i].x][pp[i].y] = 1; p_n++; }
    }
}

/* ── Pipes in 3D (v0.9.20.2) ── kernel/gl.c draws them, with light and
   perspective. The camera stands still, so the picture and its depth stay
   and every frame adds only what grew: a full screen costs as little as a
   small one. The flat ones above are for a PC without the memory. */
#define G3 (gl3d_table())
#define Q_X 26
#define Q_Y 12
#define Q_Z 14
#define Q_GROW 4                       /* frames for one piece */
static hv_glctx *q_gl;
static struct { int8_t x, y, z, d; int16_t life; uint8_t fat; float c[3]; } qp[4];
static uint8_t  q_used[Q_X][Q_Y][Q_Z];
static int      q_x, q_n, q_left, q_wait, q_w, q_h, q_c;
static const int8_t q_d[6][3] = { {1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1} };

static float q_cos(int i)              /* of i / 24 turn */
{
    static const float t[7] = { 1, 0.9659258f, 0.8660254f, 0.7071068f, 0.5f, 0.2588190f, 0 };
    i %= 24; if (i < 0) i += 24;
    if (i > 12) i = 24 - i;
    return i > 6 ? -t[12 - i] : t[i];
}
static void q_ball(hv_glctx *c, const int8_t *at, float r)
{
    for (int j = 0; j < 12; j += 2) {
        G3->Begin(c, GL_TRIANGLE_STRIP);
        for (int i = 0; i <= 24; i += 2)
            for (int e = 2; e >= 0; e -= 2) {
                float y = q_cos(j + e), s = q_cos(j + e - 6), x = s * q_cos(i - 6), z = s * q_cos(i);
                G3->Normal3f(c, x, y, z);
                G3->Vertex4f(c, (float)at[0] + x * r, (float)at[1] + y * r, (float)at[2] + z * r, 1);
            }
        G3->End(c);
    }
}
/* a piece of pipe from `at` towards d, from a to b of a cell; the front closed */
static void q_tube(hv_glctx *c, const int8_t *at, int d, float a, float b, float r)
{
    int ax = d / 2, u = (ax + 1) % 3, v = (ax + 2) % 3;
    float s = d & 1 ? -1.0f : 1.0f;
    for (int cap = 0; cap < 2; cap++) {
        G3->Begin(c, cap ? GL_TRIANGLE_FAN : GL_TRIANGLE_STRIP);
        for (int i = 0; i <= 24; i += 2)
            for (int e = cap; e < 2; e++) {
                float p[3], n[3] = { 0, 0, 0 };
                n[u] = q_cos(i); n[v] = q_cos(i - 6);
                p[ax] = (float)at[ax] + s * (e ? b : a); p[u] = (float)at[u] + n[u] * r; p[v] = (float)at[v] + n[v] * r;
                if (cap) { n[ax] = s; n[u] = n[v] = 0; }
                G3->Normal3f(c, n[0], n[1], n[2]);
                G3->Vertex4f(c, p[0], p[1], p[2], 1);
            }
        G3->End(c);
    }
}
static int q_free(int x, int y, int z) { return x >= 0 && y >= 0 && z >= 0 && x < q_x && y < Q_Y && z < Q_Z && !q_used[x][y][z]; }
static void q_new(int i)
{
    static const uint32_t col[8] = { 0x30d158, 0x0a84ff, 0xff9f0a, 0xff453a, 0xbf5af2, 0x64d2ff, 0xffd60a, 0xe5e5ea };
    qp[i].life = 0;
    if (q_left <= 0) return;
    for (int k = 0; k < 60; k++) {
        int x = rn(q_x), y = rn(Q_Y), z = rn(Q_Z);
        if (!q_free(x, y, z)) continue;
        uint32_t c = col[q_c = (q_c + 1 + rn(3)) % 8];
        qp[i].x = (int8_t)x; qp[i].y = (int8_t)y; qp[i].z = (int8_t)z; qp[i].d = -1;
        qp[i].life = (int16_t)(40 + rn(80)); qp[i].fat = (uint8_t)rn(2);
        qp[i].c[0] = (float)(c >> 16 & 255) / 255; qp[i].c[1] = (float)(c >> 8 & 255) / 255; qp[i].c[2] = (float)(c & 255) / 255;
        q_used[x][y][z] = 1; q_left--;
        return;
    }
}
static void pipes_free(void) { if (q_gl) G3->destroy(q_gl); q_gl = 0; }

/* 0: no memory for the depth of it */
static int pipes3(prect_t r, int start)
{
    int w, h;
    uint32_t *px = vga_wm_canvas(&w, &h);
    if (!px || r.x < 0 || r.y < 0 || r.w < 16 || r.h < 16 || r.x + r.w > w || r.y + r.h > h) return 0;
    if (!q_gl) { if (!(q_gl = G3->create())) return 0; G3->late(q_gl, 1); start = 1; }
    hv_glctx *c = q_gl;
    if (!G3->target(c, px + (size_t)r.y * (size_t)w + r.x, r.w, r.h, w)) { pipes_free(); return 0; }
    if (r.w != q_w || r.h != q_h) start = 1;
    if (!start && q_left <= 0 && q_wait > 0 && !--q_wait) start = 1;           /* full: looked at for a while */
    if (start) {
        static const float sun[4] = { -0.5f, 0.8f, 1.0f, 0 }, amb[4] = { 0.22f, 0.22f, 0.26f, 1 }, white[4] = { 0.75f, 0.75f, 0.75f, 1 }, shine = 48;
        q_w = r.w; q_h = r.h;
        q_x = Q_Y * r.w / r.h + 2; if (q_x > Q_X) q_x = Q_X;
        memset(q_used, 0, sizeof q_used);
        q_left = q_x * Q_Y * Q_Z / 5; q_wait = 90; q_n = 0;
        const float cot = 2.1445f, zn = 1, zf = 80;                            /* 50 degrees high */
        float m[16] = { cot * (float)r.h / (float)r.w, 0, 0, 0,  0, cot, 0, 0,  0, 0, (zf + zn) / (zn - zf), -1,  0, 0, 2 * zf * zn / (zn - zf), 0 };
        G3->Viewport(c, 0, 0, r.w, r.h);
        G3->ClearColor(c, 5 / 255.0f, 6 / 255.0f, 10 / 255.0f, 1);
        G3->Clear(c, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        G3->MatrixMode(c, GL_PROJECTION); G3->LoadMatrixf(c, m);
        G3->MatrixMode(c, GL_MODELVIEW); G3->LoadIdentity(c);
        G3->Lightfv(c, GL_LIGHT0, GL_POSITION, sun); G3->Lightfv(c, GL_LIGHT0, GL_SPECULAR, white);
        G3->LightModelfv(c, GL_LIGHT_MODEL_AMBIENT, amb);
        G3->ColorMaterial(c, GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE); G3->Enable(c, GL_COLOR_MATERIAL);
        G3->Materialfv(c, GL_FRONT_AND_BACK, GL_SPECULAR, white); G3->Materialfv(c, GL_FRONT_AND_BACK, GL_SHININESS, &shine);
        G3->Enable(c, GL_LIGHT0); G3->Enable(c, GL_LIGHTING); G3->Enable(c, GL_DEPTH_TEST);
        G3->Translatef(c, 0, 0, -((float)Q_Y / 2 * cot + (float)Q_Z * 0.42f));
        G3->Rotatef(c, (float)(rn(41) - 20), 0, 1, 0); G3->Rotatef(c, (float)(rn(21) - 6), 1, 0, 0);
        G3->Translatef(c, -(float)(q_x - 1) / 2, -(float)(Q_Y - 1) / 2, -(float)(Q_Z - 1) / 2);
        for (int i = 0; i < 4; i++) q_new(i);
    }
    const float R = 0.24f;
    for (int i = 0; i < 4; i++) {
        if (qp[i].life <= 0 && q_n % Q_GROW == 0) q_new(i);
        if (qp[i].life <= 0) continue;
        int8_t at[3] = { qp[i].x, qp[i].y, qp[i].z };
        G3->Color4f(c, qp[i].c[0], qp[i].c[1], qp[i].c[2], 1);
        if (q_n % Q_GROW == 0) {                                               /* where to now? */
            int d = qp[i].d, from = d;
            if (d < 0 || !rn(4) || !q_free(at[0] + q_d[d][0], at[1] + q_d[d][1], at[2] + q_d[d][2])) {
                int k = rn(6), n = 0;
                for (; n < 6; n++, k = (k + 1) % 6)
                    if (k != d && q_free(at[0] + q_d[k][0], at[1] + q_d[k][1], at[2] + q_d[k][2])) break;
                if (n < 6) d = k;
                else if (d < 0 || !q_free(at[0] + q_d[d][0], at[1] + q_d[d][1], at[2] + q_d[d][2])) d = -1;
            }
            if (d < 0 || --qp[i].life <= 0 || q_left <= 0) { q_ball(c, at, R * 1.5f); qp[i].life = 0; continue; }
            if (from < 0) q_ball(c, at, R * 1.5f);
            else if (from != d) q_ball(c, at, qp[i].fat ? R * 1.4f : R);       /* a joint, or a bend */
            qp[i].d = (int8_t)d;
            q_used[at[0] + q_d[d][0]][at[1] + q_d[d][1]][at[2] + q_d[d][2]] = 1; q_left--;
        }
        int k = q_n % Q_GROW;
        q_tube(c, at, qp[i].d, (float)k / Q_GROW, (float)(k + 1) / Q_GROW, R);
        if (k == Q_GROW - 1) { const int8_t *d = q_d[qp[i].d]; qp[i].x = (int8_t)(at[0] + d[0]); qp[i].y = (int8_t)(at[1] + d[1]); qp[i].z = (int8_t)(at[2] + d[2]); }
    }
    G3->finish(c);
    q_n++;
    return 1;
}

static void step(int kind, prect_t r, uint32_t f, int start)
{
    px_canvas_clip(r.x, r.y, r.x + r.w, r.y + r.h);
    if (kind == 0) matrix(r, f, start); else if (kind == 1) stars(r, f, start); else if (!pipes3(r, start)) pipes(r, f, start || !p_w);
    px_canvas_clip(0, 0, pxui_w(), pxui_h());
}

/* over everything until a key, a click or a move; 0: no pixels */
int saver_stage(int kind)
{
    if (!stage_open()) return 0;
    rs ^= get_ticks() * 2654435761u; if (!rs) rs = 1;
    pxui_in_t in; fresh(&in);
    vga_pointer_block(1);
    int x0 = -1, y0 = 0;
    for (uint32_t f = 0; ; f++) {
        uint32_t t = boot_ms();
        if (!pxui_begin()) break;
        prect_t r = { 0, 0, pxui_w(), pxui_h() };
        step(kind, r, f, f == 0);
        pxui_present(); pxui_end();
        do {
            pxui_poll(&in);
            if (x0 < 0) { x0 = in.mx; y0 = in.my; }
            int dx = in.mx - x0, dy = in.my - y0;
            if (in.key >= 0 || in.pressed || in.right || dx > 8 || dx < -8 || dy > 8 || dy < -8) { vga_pointer_block(0); stage_close(); pipes_free(); return 1; }
            kpoll_sleep_ms(5);
        } while (boot_ms() - t < 33u);
    }
    vga_pointer_block(0);
    stage_close();
    pipes_free();
    return 1;
}

/* one of them in its own window; 0: no window to draw in */
int saver_window(int kind)
{
    if (!pxui_begin()) return 0;
    pxui_end();
    rs ^= get_ticks() * 2654435761u; if (!rs) rs = 1;
    pxui_in_t in; fresh(&in);
    int w = 0, h = 0;
    for (uint32_t f = 0; ; f++) {
        uint32_t t = boot_ms();
        if (!pxui_begin()) break;
        prect_t r = { 0, 0, pxui_w(), pxui_h() };
        int start = r.w != w || r.h != h;
        w = r.w; h = r.h;
        step(kind, r, f, start);
        pxui_present(); pxui_end();
        do {
            pxui_poll(&in);
            if (in.key == 27 || in.key == 'q') { if (in.key == 27) chrome_take_close(); pipes_free(); return 1; }
            if (in.key == KEY_RESIZE) w = 0;
            if (in.dbl) { saver_stage(kind); w = 0; }
            kpoll_sleep_ms(5);
        } while (boot_ms() - t < 33u);
    }
    pipes_free();
    return 1;
}

/* the Screensaver app: which, and after how long */
int saver_app(void)
{
    static const char *const nm[3] = { "Matrix", "Starfield", "Pipes" };
    static const int secs[] = { 0, 60, 120, 300, 600, 1800 };
    static const char *const sn[] = { "Off", "1 min", "2 min", "5 min", "10 min", "30 min" };
    if (!pxui_begin()) return 0;
    pxui_end();
    rs ^= get_ticks() * 2654435761u; if (!rs) rs = 1;
    pxui_in_t in; fresh(&in);
    int cur = 0, was = -1, w = 0, h = 0;
    for (uint32_t f = 0; ; f++) {
        uint32_t t = boot_ms();
        if (!pxui_begin()) break;
        const pxui_theme_t *th = pxui_theme();
        int W = pxui_w(), H = pxui_h(), fp = th->px, bh = pxui_line_h() + 14;
        int lay = W != w || H != h;
        w = W; h = H;
        prect_t pv = { fp, fp * 2 + bh, W - fp * 2, H - bh * 2 - fp * 6 - pxui_line_h() };
        if (lay) px_fill(0, 0, W, H, th->bg);
        px_fill(0, 0, W, pv.y, th->bg);
        px_fill(0, pv.y + pv.h, W, H - pv.y - pv.h, th->bg);
        int x = fp;
        for (int i = 0; i < 3; i++) {
            prect_t b = { x, fp, pxui_text_w(nm[i]) + fp * 3, bh };
            if (pxui_button(b, nm[i], i == cur, 1, &in)) cur = i;
            x += b.w + 8;
        }
        { const char *l = "Show it full screen"; int bw = pxui_text_w(l) + fp * 2;
          prect_t b = { W - fp - bw, fp, bw, bh };
          if (b.x > x && pxui_button(b, l, 0, 1, &in)) { pxui_end(); saver_stage(cur); fresh(&in); w = 0; continue; } }
        step(cur, pv, f, lay || cur != was); was = cur;
        int y = pv.y + pv.h + fp, now = cfg_screensaver_timeout();
        px_text(fp, y, "Start it by itself when nobody touches the PC. They take turns.", fp, 0, th->muted, th->bg, W - fp * 2);
        y += pxui_line_h() + 8;
        x = fp;
        for (int i = 0; i < 6; i++) {
            int on = secs[i] == now;
            prect_t b = { x, y, pxui_text_w(sn[i]) + fp * 2, bh };
            if (pxui_button(b, sn[i], on, 1, &in) && !on) { cfg_set_screensaver_timeout(secs[i]); cfg_save(); }
            x += b.w + 8;
        }
        if (now && now != 60 && now != 120 && now != 300 && now != 600 && now != 1800) {
            char o[40]; klog_snprintf(o, sizeof o, "now: %d seconds", now);
            px_text(x + 4, y + (bh - pxui_line_h()) / 2, o, fp, 0, th->muted, th->bg, 0);
        }
        pxui_present(); pxui_end();
        fresh(&in);
        do {
            pxui_in_t p; pxui_poll(&p);
            if (p.key == 27) { chrome_take_close(); pipes_free(); return 1; }
            if (p.key == KEY_RESIZE) w = 0;
            if (p.key == KEY_RIGHT) cur = (cur + 1) % 3;
            if (p.key == KEY_LEFT) cur = (cur + 2) % 3;
            if (p.pressed || p.released) { in = p; in.key = -1; break; }
            in.mx = p.mx; in.my = p.my; in.in = p.in; in.down = p.down;
            kpoll_sleep_ms(5);
        } while (boot_ms() - t < 33u);
    }
    pipes_free();
    return 1;
}

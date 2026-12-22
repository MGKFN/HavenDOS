/* main.c -- Pinball: what the table looks and sounds like. The table
   itself is in table.c. */
#include <haven.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "table.h"

/* ── shapes with smooth edges, on any picture ── */
typedef struct { uint32_t *px; int w, h; float s, ox, oy; } pic_t;      /* table units * s + ox, oy */

static uint32_t mix(uint32_t a, uint32_t b, int k)                      /* k of 256 parts b */
{
    uint32_t rb = ((a & 0xFF00FF) * (uint32_t)(256 - k) + (b & 0xFF00FF) * (uint32_t)k) >> 8;
    uint32_t g = ((a & 0xFF00) * (uint32_t)(256 - k) + (b & 0xFF00) * (uint32_t)k) >> 8;
    return (rb & 0xFF00FF) | (g & 0xFF00);
}
static uint32_t glow(uint32_t a, uint32_t b, int k)                     /* light on top of what is there */
{
    uint32_t r = (a >> 16 & 255) + ((b >> 16 & 255) * (uint32_t)k >> 8), g = (a >> 8 & 255) + ((b >> 8 & 255) * (uint32_t)k >> 8), l = (a & 255) + ((b & 255) * (uint32_t)k >> 8);
    return (r > 255 ? 255 : r) << 16 | (g > 255 ? 255 : g) << 8 | (l > 255 ? 255 : l);
}
/* a line with round ends, r0 thick at one end and r1 at the other */
static void bar(pic_t *p, float x0, float y0, float r0, float x1, float y1, float r1, uint32_t c, int alpha)
{
    x0 = x0 * p->s + p->ox; y0 = y0 * p->s + p->oy; x1 = x1 * p->s + p->ox; y1 = y1 * p->s + p->oy; r0 *= p->s; r1 *= p->s;
    float big = r0 > r1 ? r0 : r1, ex = x1 - x0, ey = y1 - y0, l2 = ex * ex + ey * ey;
    int xa = (int)((x0 < x1 ? x0 : x1) - big - 1), xb = (int)((x0 > x1 ? x0 : x1) + big + 2);
    int ya = (int)((y0 < y1 ? y0 : y1) - big - 1), yb = (int)((y0 > y1 ? y0 : y1) + big + 2);
    if (xa < 0) xa = 0;
    if (ya < 0) ya = 0;
    if (xb > p->w) xb = p->w;
    if (yb > p->h) yb = p->h;
    for (int y = ya; y < yb; y++) for (int x = xa; x < xb; x++) {
        float px = x + 0.5f - x0, py = y + 0.5f - y0, t = l2 > 0 ? (px * ex + py * ey) / l2 : 0;
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        float dx = px - ex * t, dy = py - ey * t, r = r0 + (r1 - r0) * t + 0.5f, d2 = dx * dx + dy * dy;
        if (r <= 0 || d2 >= r * r) continue;
        uint32_t *q = &p->px[y * p->w + x];
        float in = r > 1 && d2 < (r - 1) * (r - 1) ? 1 : r - sqrtf(d2);
        *q = in >= 1 && alpha >= 256 ? c : mix(*q, c, (int)(in * alpha));
    }
}
static void disc(pic_t *p, float x, float y, float r, uint32_t c, int alpha) { bar(p, x, y, r, x, y, r, c, alpha); }
static void halo(pic_t *p, float x, float y, float r, uint32_t c, float k)
{
    x = x * p->s + p->ox; y = y * p->s + p->oy; r *= p->s;
    if (k <= 0 || r < 1) return;
    for (int j = (int)(y - r); j <= (int)(y + r); j++) for (int i = (int)(x - r); i <= (int)(x + r); i++) {
        if (i < 0 || j < 0 || i >= p->w || j >= p->h) continue;
        float d = 1 - ((i - x) * (i - x) + (j - y) * (j - y)) / (r * r);
        if (d > 0) { uint32_t *q = &p->px[j * p->w + i]; *q = glow(*q, c, (int)(d * d * k * 255)); }
    }
}
static void tri(pic_t *p, float ax, float ay, float bx, float by, float cx, float cy, uint32_t c, int alpha)
{
    float X[3] = { ax * p->s + p->ox, bx * p->s + p->ox, cx * p->s + p->ox }, Y[3] = { ay * p->s + p->oy, by * p->s + p->oy, cy * p->s + p->oy };
    float t = Y[0], b = Y[0];
    for (int i = 1; i < 3; i++) { if (Y[i] < t) t = Y[i]; if (Y[i] > b) b = Y[i]; }
    for (int y = (int)t < 0 ? 0 : (int)t; y <= (int)b && y < p->h; y++) {
        float l = 1e9f, r = -1e9f, yy = y + 0.5f;
        for (int i = 0; i < 3; i++) {
            int k = (i + 1) % 3;
            if ((Y[i] <= yy) == (Y[k] <= yy)) continue;
            float x = X[i] + (X[k] - X[i]) * (yy - Y[i]) / (Y[k] - Y[i]);
            if (x < l) l = x;
            if (x > r) r = x;
        }
        for (int x = (int)l < 0 ? 0 : (int)l; x < r && x < p->w; x++) {
            float in = (x + 1 < r ? x + 1 : r) - (x > l ? x : l);
            if (in > 0) p->px[y * p->w + x] = mix(p->px[y * p->w + x], c, (int)(in * alpha));
        }
    }
}

/* ── what does not move: painted once for each size of the window ── */
static uint32_t *g_back; static int g_bw, g_bh;
static float     g_scale;

static void backdrop(int w, int h)
{
    if (g_back && w == g_bw && h == g_bh) return;
    free(g_back);
    g_back = malloc((size_t)w * (size_t)h * 4); g_bw = w; g_bh = h;
    if (!g_back) return;
    g_scale = (float)h / TH;
    pic_t p = { g_back, w, h, g_scale, 0, 0 };
    float k = g_scale;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        float tx = x / k, ty = y / k, v = ty / TH;
        uint32_t c = v < 0.5f ? mix(0x111A3E, 0x23407A, (int)(v * 512)) : mix(0x0F4C6B, 0x082338, (int)((v - 0.5f) * 512));
        /* outside the rounded top there is no table */
        float dx = tx - 203, dy = ty - 203;
        if ((ty < 203 && dx * dx + dy * dy > 187 * 187) || tx < 16 || tx > 390) c = 0x0A0C14;
        g_back[y * w + x] = c;
    }
    unsigned seed = 7;
    for (int i = 0; i < 90; i++) {                                      /* stars */
        seed = seed * 1103515245u + 12345u; float x = 30 + (seed >> 16) % 330;
        seed = seed * 1103515245u + 12345u; float y = 30 + (seed >> 16) % 300;
        float dx = x - 203, dy = y - 203;
        if (y < 203 && dx * dx + dy * dy > 175 * 175) continue;
        disc(&p, x, y, 0.5f + (i % 3) * 0.35f, 0xDCE6FF, 90 + i % 5 * 30);
    }
    disc(&p, 92, 128, 19, 0xF4EBD0, 256); disc(&p, 99, 123, 16, 0x1A2B58, 256);        /* the moon */
    for (int j = 0; j < 9; j++)                                         /* waves */
        for (int i = 0; i < 13; i++) {
            float x = 24 + i * 28 + (j & 1) * 14, y = 372 + j * 37;
            if (x + 22 > 358) continue;
            bar(&p, x, y, 1.1f, x + 7, y - 4, 1.1f, 0x4C93B8, 70); bar(&p, x + 7, y - 4, 1.1f, x + 14, y, 1.1f, 0x4C93B8, 70);
        }
    /* the lighthouse, and the rock it stands on */
    disc(&p, 316, 366, 30, 0x17202C, 256); disc(&p, 294, 374, 20, 0x17202C, 256); disc(&p, 338, 374, 18, 0x17202C, 256);
    for (int i = 0; i < 5; i++) bar(&p, 316, 292 + i * 11.0f, 7.5f + i * 0.9f, 316, 302 + i * 11.0f, 8.2f + i * 0.9f, i & 1 ? 0xE9E4DA : 0xC8413B, 256);
    bar(&p, 303, 285, 2.4f, 329, 285, 2.4f, 0x2A323E, 256);
    /* arrows and words on the floor */
    for (int i = 0; i < 3; i++) tri(&p, 34, 246 - i * 15.0f, 48, 246 - i * 15.0f, 41, 234 - i * 15.0f, 0xF0B23C, 120);
    tri(&p, 80, 480, 80, 536, 114, 556, 0x7A2E3A, 256); tri(&p, 298, 480, 298, 536, 264, 556, 0x7A2E3A, 256);
    tri(&p, 86, 502, 86, 530, 102, 541, 0xC8505A, 256); tri(&p, 292, 502, 292, 530, 276, 541, 0xC8505A, 256);
    for (int i = 0; i < g_nseg; i++) {                                  /* walls: a shadow, metal, a shine */
        seg_t *s = &g_seg[i];
        if (s->kind == TARGET || s->id == 1) continue;
        bar(&p, s->x0 + 3, s->y0 + 4, s->r, s->x1 + 3, s->y1 + 4, s->r, 0x000000, 70);
    }
    for (int i = 0; i < g_nseg; i++) {
        seg_t *s = &g_seg[i];
        if (s->kind == TARGET || (s->kind == WALL && s->id == 1)) continue;
        int gum = s->kind == RUBBER || s->kind == SLING;
        bar(&p, s->x0, s->y0, s->r, s->x1, s->y1, s->r, gum ? 0xD9503F : s->kind == GATE ? 0x8FD3E8 : 0x8E9BB4, 256);
        bar(&p, s->x0 - 1, s->y0 - 1.2f, s->r * 0.35f, s->x1 - 1, s->y1 - 1.2f, s->r * 0.35f, gum ? 0xFFA08C : 0xDDE6F5, 200);
    }
}

/* ── sound: a few tones that slide and die away ── */
#define RATE 22050
static struct { float ph, f, slide, vol, fade; int wave, wait; } g_v[10];       /* wave: 0 sine, 1 square, 2 noise */
static int g_sound, g_mute;
static void tone(int wave, float f, float to, float ms, float vol, int wait_ms)
{
    int best = 0;
    for (int i = 0; i < 10; i++) if (g_v[i].vol < g_v[best].vol) best = i;
    float n = ms * RATE / 1000;
    g_v[best].wave = wave; g_v[best].ph = 0; g_v[best].f = f / RATE; g_v[best].slide = (to - f) / RATE / n;
    g_v[best].vol = vol; g_v[best].fade = expf(-5.0f / n); g_v[best].wait = wait_ms * RATE / 1000;
}
static void sound(void)
{
    static int16_t out[1024 * 2];
    static unsigned rnd = 1;
    if (!g_sound) return;
    int n = RATE / 12 - hv_audio_queued();                              /* 80 ms ahead */
    if (n > 1024) n = 1024;
    if (n <= 0) return;
    for (int i = 0; i < n; i++) {
        float s = 0;
        for (int k = 0; k < 10; k++) {
            if (g_v[k].vol < 0.002f) { g_v[k].vol = 0; continue; }
            if (g_v[k].wait > 0) { g_v[k].wait--; continue; }
            float ph = g_v[k].ph;
            if (g_v[k].wave == 2) { rnd = rnd * 1103515245u + 12345u; s += ((int)(rnd >> 16 & 0x7FFF) - 16384) / 16384.0f * g_v[k].vol; }
            else if (g_v[k].wave == 1) s += (ph < 0.5f ? 0.6f : -0.6f) * g_v[k].vol;
            else { float t = ph * 2 - 1; s += 4 * t * (1 - fabsf(t)) * g_v[k].vol; }       /* close enough to a sine */
            ph += g_v[k].f; g_v[k].ph = ph >= 1 ? ph - 1 : ph;
            g_v[k].f += g_v[k].slide;
            if (g_v[k].f < 0.001f) g_v[k].f = 0.001f;
            g_v[k].vol *= g_v[k].fade;
        }
        s = s > 1 ? 1 : s < -1 ? -1 : s;
        out[2 * i] = out[2 * i + 1] = (int16_t)(g_mute ? 0 : s * 15000);
    }
    hv_audio_write(out, n);
}
static void hear(int e)
{
    static const float up[] = { 523, 659, 784, 1047 };
    switch (e) {
    case EV_BUMPER: tone(0, 620, 180, 130, 0.8f, 0); tone(1, 1240, 900, 50, 0.2f, 0); break;
    case EV_SLING:  tone(1, 300, 120, 80, 0.4f, 0); tone(2, 0, 0, 30, 0.3f, 0); break;
    case EV_TARGET: tone(0, 880, 860, 200, 0.6f, 0); tone(0, 1760, 1740, 120, 0.25f, 0); break;
    case EV_LANE:   tone(0, 1175, 1175, 120, 0.4f, 0); break;
    case EV_SPIN:   tone(1, 1500, 1300, 18, 0.18f, 0); break;
    case EV_FLIP:   tone(2, 0, 0, 22, 0.35f, 0); tone(0, 150, 90, 45, 0.6f, 0); break;
    case EV_LAUNCH: tone(2, 0, 0, 90, 0.25f, 0); tone(0, 130, 420, 180, 0.4f, 0); break;
    case EV_WALL:   tone(0, 260, 200, 25, 0.25f, 0); break;
    case EV_HOLE:   for (int i = 0; i < 3; i++) tone(0, up[i], up[i], 220, 0.5f, i * 110); break;
    case EV_BANK: case EV_LANES: case EV_EXTRA: for (int i = 0; i < 4; i++) tone(1, up[i], up[i], 160, 0.3f, i * 80); break;
    case EV_STORM:  for (int i = 0; i < 6; i++) tone(1, up[i & 3] * (i > 3 ? 2 : 1), up[i & 3], 200, 0.3f, i * 90); tone(2, 0, 0, 900, 0.3f, 0); break;
    case EV_SAVED:  tone(0, 440, 880, 220, 0.5f, 0); break;
    case EV_LOST:   tone(0, 392, 370, 260, 0.6f, 0); tone(0, 311, 290, 260, 0.6f, 200); tone(0, 233, 150, 500, 0.6f, 400); break;
    case EV_OVER:   for (int i = 0; i < 4; i++) tone(1, up[3 - i] / 2, up[3 - i] / 2, 300, 0.3f, 600 + i * 180); break;
    case EV_TILT:   tone(1, 110, 70, 700, 0.6f, 0); break;
    }
}

/* ── what moves ── */
static void label(pic_t *p, float x, float y, const char *s, int size, uint32_t c, uint32_t bg)
{
    int px = (int)(size * p->s);
    if (px < 9) px = 9;
    hv_text((int)(x * p->s + p->ox) - hv_text_w(s, px, 1) / 2, (int)(y * p->s + p->oy) - hv_text_h(px) / 2, s, px, 1, c, bg);
}
static void draw_table(pic_t *p, uint32_t ms)
{
    char one[2] = { 0, 0 };
    /* the lighthouse's beam: one lamp for each visit, and all of it in a storm */
    float beam = T.storm ? 1 : T.hole_lit > 0 ? T.hole_lit : 0;
    if (beam > 0) {
        float a = ms * 0.004f;
        for (int i = 0; i < 2; i++, a += 3.14159265f) {
            float dx = cosf(a), dy = sinf(a) * 0.45f;
            tri(p, HOLE_X, 276, HOLE_X + dx * 150 - dy * 40, 276 + dy * 150 + 26, HOLE_X + dx * 150 + dy * 40, 276 + dy * 150 - 26, 0xFFE9A0, (int)(beam * 60));
        }
    }
    disc(p, HOLE_X, HOLE_Y, 11.5f, 0x0B0E15, 256);
    disc(p, HOLE_X, 276, 6.5f, T.visits || T.storm ? 0xFFE27A : 0x6E6A55, 256);
    halo(p, HOLE_X, 278, 34, 0xFFC84A, T.storm ? 0.9f : T.visits * 0.32f + T.hole_lit * 0.5f);
    for (int i = 0; i < 3; i++) disc(p, 304 + i * 12.0f, 346, 3.2f, T.storm || i < T.visits ? 0xFFD452 : 0x3B4657, 256);

    for (int i = 0; i < NLANE; i++) {
        float x = (LANE_X[i] + LANE_X[i + 1]) / 2;
        uint32_t bg = T.lane[i] ? 0xFFCE4A : 0x2A3A66;
        halo(p, x, 123, 26, 0xFFB43A, T.lane[i] * 0.45f + T.lane_lit[i] * 0.5f);
        disc(p, x, 123, 11, bg, 256);
        one[0] = "BAY"[i]; label(p, x, 123, one, 15, T.lane[i] ? 0x3A2400 : 0x9FB3E0, bg);
    }
    /* the spinner: a plate that turns about its middle */
    float sp = cosf(T.spin * 6.2831853f);
    bar(p, 22, SPIN_Y, 1.2f, 58, SPIN_Y, 1.2f, 0xB8C4DA, 256);
    bar(p, 29, SPIN_Y, 1 + 7 * fabsf(sp), 51, SPIN_Y, 1 + 7 * fabsf(sp), sp > 0 ? 0xF0B23C : 0xD9503F, 256);

    for (int i = 0; i < g_nseg; i++) {
        seg_t *s = &g_seg[i];
        if (s->kind == TARGET) {                                        /* the boats; sunk ones lie low */
            float y = (s->y0 + s->y1) / 2;
            int down = T.target[s->id];
            if (s->lit > 0) halo(p, 350, y, 30, 0xFFFFFF, s->lit * 0.7f);
            bar(p, 354, s->y0, down ? 1.5f : 4, 354, s->y1, down ? 1.5f : 4, down ? 0x31425A : 0xF2F4F8, 256);
            if (!down) bar(p, 351.5f, s->y0 + 1, 1.5f, 351.5f, s->y1 - 1, 1.5f, 0xD9503F, 256);
            disc(p, 336, y, 4.5f, down ? 0x54E08C : 0x24405A, 256);
        } else if (s->kind == SLING && s->lit > 0) {
            bar(p, s->x0, s->y0, 5, s->x1, s->y1, 5, 0xFFE0A0, (int)(s->lit * 256));
            halo(p, (s->x0 + s->x1) / 2, (s->y0 + s->y1) / 2, 46, 0xFF6A4A, s->lit * 0.8f);
        }
    }
    for (int i = 0; i < 3; i++) {                                       /* the buoys */
        bumper_t *b = &g_bump[i];
        float r = b->r + b->lit * 2;
        uint32_t c = i == 0 ? 0xE5483C : i == 1 ? 0x2FA35C : 0xF0B23C;
        disc(p, b->x + 4, b->y + 6, r, 0, 80);
        disc(p, b->x, b->y, r, 0xE8ECF4, 256); disc(p, b->x, b->y, r - 4, c, 256);
        disc(p, b->x, b->y, r - 10, 0xFFFFFF, 256); disc(p, b->x, b->y, r - 13, mix(c, 0xFFFFFF, (int)(b->lit * 200)), 256);
        disc(p, b->x - 7, b->y - 9, 4, 0xFFFFFF, 120);
        halo(p, b->x, b->y, 58, c, b->lit * 0.9f);
    }
    /* the plunger */
    float pull = T.plunge * 34;
    for (int i = 0; i < 6; i++) bar(p, 369, 668 + pull + i * (52 - pull) / 6, 1.4f, 383, 672 + pull + i * (52 - pull) / 6, 1.4f, 0x9AA6BC, 256);
    bar(p, 370, 660 + pull, 4, 382, 660 + pull, 4, 0xD9503F, 256);

    for (int i = 0; i < 2; i++) {
        flipper_t *f = &g_flip[i];
        float x = f->px + cosf(f->a) * f->len * f->side, y = f->py + sinf(f->a) * f->len;
        bar(p, f->px + 3, f->py + 5, 9, x + 3, y + 5, 5, 0, 80);
        bar(p, f->px, f->py, 9, x, y, 5, 0xF4F1EA, 256);
        bar(p, f->px, f->py, 6, x, y, 2.2f, T.tilt ? 0x6A7080 : 0xE5483C, 256);
        disc(p, f->px, f->py, 3.4f, 0xF4F1EA, 256);
    }
    if (T.save > 0 && T.playing) { disc(p, 189, 672, 6, (ms / 180) & 1 ? 0x54E08C : 0x24603F, 256); if ((ms / 180) & 1) halo(p, 189, 672, 24, 0x54E08C, 0.5f); }
    for (int i = 0; i < BALLS; i++) {
        ball_t *b = &T.ball[i];
        if (!b->on) continue;
        float by = b->x > LANE_IN && b->y > 640 && b->vy >= 0 ? b->y + pull : b->y;
        disc(p, b->x + 3, by + 5, BALL_R, 0, 90);
        disc(p, b->x, by, BALL_R, 0x8C96A8, 256); disc(p, b->x - 1, by - 1, BALL_R - 2, 0xC9D1DE, 256); disc(p, b->x - 2.6f, by - 2.8f, 2.4f, 0xFFFFFF, 256);
    }
}
static void commas(char *o, int cap, long v)
{
    char t[24]; int n = snprintf(t, sizeof t, "%ld", v), k = 0;
    for (int i = 0; i < n && k < cap - 2; i++) { if (i && (n - i) % 3 == 0) o[k++] = ','; o[k++] = t[i]; }
    o[k] = 0;
}

int main(void)
{
    hv_input in;
    int held[2] = { 0, 0 }, paused = 0;
    uint32_t last = hv_ms();
    char *b = hv_load("best.txt", 0);
    if (b) { T.best = atol(b); free(b); }
    srand(hv_random(1 << 30));
    g_sound = hv_audio_open(RATE);
    table_new();
    while (hv_tick(&in)) {
        uint32_t ms = hv_ms();
        float dt = (ms - last) / 1000.0f;
        last = ms;
        for (int c, d; hv_key_event(&c, &d);) {
            if (c == HV_SC_LEFT || c == HV_SC_Z || c == HV_SC_LSHIFT) held[0] = d;
            else if (c == HV_SC_RIGHT || c == HV_SC_M || c == HV_SC_RSHIFT) held[1] = d;
            else if (c == HV_SC_DOWN || c == HV_SC_SPACE || c == HV_SC_ENTER) {
                if (d && !T.playing && T.note_t <= 0) table_new();
                else T.pulling = d && !paused;
            } else if (c == HV_SC_UP && d && !paused) table_nudge();
            else if (c == HV_SC_P && d) paused = !paused;
            else if (c == HV_SC_S && d) g_mute = !g_mute;
        }
        if (!paused) {
            for (int i = 0; i < 2; i++) if (g_flip[i].up != held[i]) table_flip(i, held[i]);
            table_run(dt);
        }
        long best = T.best;
        for (int e; (e = table_event(0, 0)) != EV_NONE;) {
            hear(e);
            if (e == EV_OVER) { char s[24]; int n = snprintf(s, sizeof s, "%ld\n", best); hv_write("best.txt", s, (uint32_t)n); T.note_t = 1.2f; T.note[0] = 0; }
        }
        sound();

        int w, h;
        uint32_t *px = hv_canvas(&w, &h);
        if (!px) continue;
        int tw = h * TW / TH, side = w - tw < 200 ? 200 : w - tw > 340 ? 340 : w - tw, x0 = (w - tw - side) / 2;
        if (x0 < 0) x0 = 0;
        backdrop(tw, h);
        hv_fill(0, 0, x0, h, 0x0A0C14); hv_fill(x0 + tw, 0, w - x0 - tw, h, 0x0A0C14);
        int shake = (int)(T.push * 5 * g_scale);
        if (g_back) for (int y = 0; y < h; y++) {
            int n = x0 + tw > w ? w - x0 : tw, sy = y + shake < h ? y + shake : h - 1;
            memcpy(px + y * w + x0, g_back + sy * tw, (size_t)n * 4);
        }
        pic_t p = { px, w, h, g_scale, (float)x0, (float)-shake };
        draw_table(&p, ms);

        /* ── the score ── */
        const uint32_t bg = 0x0A0C14, panel = 0x151A28, dim = 0x8794B0, lit = 0xF4F1EA;
        int x = x0 + tw + 14, sw = side - 28, y = 18;
        char s[48];
        hv_round(x, y, sw, 92, 12, panel);
        hv_text(x + 14, y + 10, "Score", 14, 0, dim, panel);
        commas(s, sizeof s, T.score); hv_text(x + 14, y + 32, s, hv_text_w(s, 36, 1) > sw - 28 ? 24 : 36, 1, 0xFFCE4A, panel);
        y += 104;
        hv_round(x, y, sw, 62, 12, panel);
        hv_text(x + 14, y + 9, "Best", 14, 0, dim, panel);
        commas(s, sizeof s, T.best > T.score ? T.best : T.score); hv_text(x + 14, y + 29, s, 20, 1, lit, panel);
        y += 74;
        hv_round(x, y, sw, 62, 12, panel);
        hv_text(x + 14, y + 9, "Balls", 14, 0, dim, panel);
        for (int i = 0; i < T.left + T.playing; i++) { hv_circle(x + 22 + i * 20, y + 42, 7, 0xC9D1DE); hv_circle(x + 20 + i * 20, y + 40, 2, 0xFFFFFF); }
        hv_text(x + sw / 2 + 10, y + 9, "Multiplier", 14, 0, dim, panel);
        snprintf(s, sizeof s, "x%d", T.mult); hv_text(x + sw / 2 + 10, y + 29, s, 20, 1, T.mult > 1 ? 0x54E08C : lit, panel);
        y += 78;
        if (!T.playing) {
            hv_text(x, y, "Game over", 24, 1, lit, bg);
            hv_text_max(x, y + 36, "Space for a new game", 0, 0, dim, bg, sw);
        } else if (paused) { hv_text(x, y, "Paused", 24, 1, lit, bg); hv_text_max(x, y + 36, "P to go on", 0, 0, dim, bg, sw); }
        else if (T.note_t > 0 || T.tilt) hv_text_max(x, y, T.tilt ? "Tilt" : T.note, 18, 1, T.tilt ? 0xFF6A5A : 0xFFCE4A, bg, sw);
        else if (T.storm) hv_text_max(x, y, "Storm: the lighthouse pays 10000", 14, 1, 0xFFCE4A, bg, sw);
        static const char *const help[][2] = { { "Left, Right", "flippers" }, { "Down, Space", "plunger" }, { "Up", "nudge" }, { "P", "pause" }, { "S", "sound" } };
        if (h - y > 190) for (int i = 0; i < 5; i++) {
            int ly = h - 128 + i * 22;
            hv_text(x, ly, help[i][0], 14, 1, lit, bg);
            hv_text(x + 96, ly, i == 4 ? (g_sound ? g_mute ? "sound is off" : "sound is on" : "no sound card") : help[i][1], 14, 0, dim, bg);
        }
    }
    return 0;
}

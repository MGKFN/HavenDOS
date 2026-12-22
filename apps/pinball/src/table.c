/* table.c -- see table.h. A thousand small steps a second: a ball never
   moves further than a fifth of its own size, so it cannot jump through a
   wall and every contact is a plain "how far is it from this line". */
#include "table.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

table_t   T;
seg_t     g_seg[80]; int g_nseg;
bumper_t  g_bump[3] = { { 146, 208, 23, 0 }, { 232, 208, 23, 0 }, { 189, 282, 23, 0 } };
flipper_t g_flip[2] = { { 125, 612, 1, 54, 0, 0, 0 }, { 253, 612, -1, 54, 0, 0, 0 } };
const float LANE_X[NLANE + 1] = { 126, 168, 210, 252 };

#define DT      0.001f
#define GRAVITY 640.0f
#define FASTEST 1500.0f
#define REST    0.50f                    /* the flippers' angles, down and up */
#define UP     -0.52f

/* ── what happened ── */
static struct { int what; float x, y; } g_ev[64];
static int g_evn, g_evat;
static void event(int what, float x, float y)
{
    if (g_evn < 64) { g_ev[g_evn].what = what; g_ev[g_evn].x = x; g_ev[g_evn].y = y; g_evn++; }
}
int table_event(float *x, float *y)
{
    if (g_evat >= g_evn) { g_evat = g_evn = 0; return EV_NONE; }
    if (x) *x = g_ev[g_evat].x;
    if (y) *y = g_ev[g_evat].y;
    return g_ev[g_evat++].what;
}
static void note(const char *s) { snprintf(T.note, sizeof T.note, "%s", s); T.note_t = 2.5f; }
static void points(long n)
{
    if (T.tilt || !T.playing) return;
    T.score += n * T.mult;
    if (!T.extra && T.score >= 150000) { T.extra = 1; T.left++; note("Extra ball"); event(EV_EXTRA, 189, 400); }
}

/* ── the table ── */
static void seg(float x0, float y0, float x1, float y1, float r, int kind, int id)
{
    seg_t s = { x0, y0, x1, y1, r, kind, id, 0 };
    g_seg[g_nseg++] = s;
}
static void both(float x0, float y0, float x1, float y1, float r, int kind, int id)   /* and its mirror image */
{
    seg(x0, y0, x1, y1, r, kind, id);
    seg(378 - x1, y1, 378 - x0, y0, r, kind, id);
}
static void build(void)
{
    if (g_nseg) return;
    /* round the outside: up the left, over the top, down the right */
    seg(16, 730, 16, 203, 4, WALL, 0);
    for (int i = 0; i < 20; i++) {
        float a = 3.14159265f * (1.0f + i / 20.0f), b = 3.14159265f * (1.0f + (i + 1) / 20.0f);
        seg(203 + 187 * cosf(a), 203 + 187 * sinf(a), 203 + 187 * cosf(b), 203 + 187 * sinf(b), 4, WALL, 0);
    }
    seg(390, 203, 390, 730, 4, WALL, 0);
    seg(362, 730, 362, 250, 4, WALL, 0);                       /* the plunger's lane */
    seg(362, 660, 390, 660, 4, WALL, 1);                       /* the plunger */
    seg(390, 208, 362, 246, 2, GATE, 0);                       /* out of the lane, never back in */
    seg(94, 54, 113, 78, 3, GATE, 1);                          /* stops a launched ball above the lanes */
    /* the lanes at the top */
    for (int i = 0; i <= NLANE; i++) seg(LANE_X[i], LANE_Y0, LANE_X[i], LANE_Y1, 4, RUBBER, 0);
    /* the spinner's lane on the left */
    seg(64, 262, 64, 330, 4, WALL, 0);
    seg(16, 366, 40, 404, 4, WALL, 0); seg(40, 404, 16, 440, 4, WALL, 0);      /* and out of it into the middle */
    /* the boats, in front of the right wall */
    for (int i = 0; i < NTARGET; i++) seg(354, 372 + 28 * i, 354, 392 + 28 * i, 4, TARGET, i);
    /* a post under the lighthouse, so it is not a free ride */
    seg(300, 326, 334, 318, 4, RUBBER, 0);
    /* the bottom: lanes past the slings, and the slings */
    both(43, 500, 43, 566, 4, WALL, 0);
    both(43, 566, 117, 607, 4, WALL, 0);
    both(80, 480, 80, 536, 4, RUBBER, 0);
    both(80, 536, 114, 556, 4, RUBBER, 0);
    seg(80, 480, 114, 556, 4, SLING, 0);
    seg(378 - 80, 480, 378 - 114, 556, 4, SLING, 1);
}

static void place(ball_t *b)                                   /* on the plunger */
{
    memset(b, 0, sizeof *b);
    b->on = 1; b->x = 376; b->y = 647;
}
static int count(void) { int n = 0; for (int i = 0; i < BALLS; i++) n += T.ball[i].on; return n; }
static void next_ball(void)
{
    memset(T.ball, 0, sizeof T.ball);
    memset(T.lane, 0, sizeof T.lane); memset(T.target, 0, sizeof T.target);
    place(&T.ball[0]);
    T.mult = 1; T.storm = 0; T.feeds = 0; T.tilt = 0; T.nudges = 0; T.plunge = 0; T.pulling = 0; T.save = -1;
}
void table_new(void)
{
    long best = T.best;
    build();
    memset(&T, 0, sizeof T);
    T.best = best; T.left = 2; T.playing = 1;
    for (int i = 0; i < 2; i++) { g_flip[i].a = REST; g_flip[i].w = 0; g_flip[i].up = 0; }
    g_evn = g_evat = 0;
    next_ball();
}

void table_flip(int side, int up)
{
    if (up && !g_flip[side].up && !T.tilt && T.playing) {
        event(EV_FLIP, g_flip[side].px, g_flip[side].py);
        int k = T.lane[side ? NLANE - 1 : 0];                  /* the lit lanes move along */
        if (side) { for (int i = NLANE - 1; i; i--) T.lane[i] = T.lane[i - 1]; T.lane[0] = k; }
        else { for (int i = 0; i < NLANE - 1; i++) T.lane[i] = T.lane[i + 1]; T.lane[NLANE - 1] = k; }
    }
    g_flip[side].up = up && !T.tilt && T.playing;
}
void table_nudge(void)
{
    if (T.tilt || !T.playing) return;
    T.nudges += 1.0f;
    T.push = 1.0f;
    for (int i = 0; i < BALLS; i++)
        if (T.ball[i].on && T.ball[i].x < LANE_IN) { T.ball[i].vx += rand() % 161 - 80; T.ball[i].vy -= 90; }
    if (T.nudges > 3.2f) { T.tilt = 1; T.save = -1; g_flip[0].up = g_flip[1].up = 0; note("Tilt"); event(EV_TILT, 189, 400); }
}

/* ── contacts ── */
/* pushes the ball out of what it touches; how hard it hit, or 0 */
static float bounce(ball_t *b, float cx, float cy, float reach, float spring, float sx, float sy)
{
    float dx = b->x - cx, dy = b->y - cy, d2 = dx * dx + dy * dy;
    if (d2 >= reach * reach) return 0;
    float d = sqrtf(d2);
    if (d < 0.001f) { dx = 0; dy = -1; d = 1; }
    dx /= d; dy /= d;
    b->x = cx + dx * reach; b->y = cy + dy * reach;
    float vn = (b->vx - sx) * dx + (b->vy - sy) * dy;          /* against a surface that moves with sx, sy */
    if (vn >= 0) return 0;
    if (vn > -25) spring = 0;                                  /* it lies on it */
    b->vx -= (1 + spring) * vn * dx; b->vy -= (1 + spring) * vn * dy;
    return -vn;
}
static void near(const ball_t *b, float x0, float y0, float x1, float y1, float *cx, float *cy, float *at)
{
    float ex = x1 - x0, ey = y1 - y0, t = ((b->x - x0) * ex + (b->y - y0) * ey) / (ex * ex + ey * ey);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    *cx = x0 + ex * t; *cy = y0 + ey * t; *at = t;
}
static void all_targets(void)
{
    for (int i = 0; i < NTARGET; i++) if (!T.target[i]) return;
    memset(T.target, 0, sizeof T.target);
    points(5000); note("The whole fleet: 5000"); event(EV_BANK, 354, 424);
    if (T.save >= 0 && T.save < 8) T.save = 8;
}
static void hit_segs(ball_t *b)
{
    for (int i = 0; i < g_nseg; i++) {
        seg_t *s = &g_seg[i];
        float cx, cy, t, reach = BALL_R + s->r;
        if (b->x < (s->x0 < s->x1 ? s->x0 : s->x1) - reach || b->x > (s->x0 > s->x1 ? s->x0 : s->x1) + reach) continue;
        if (b->y < (s->y0 < s->y1 ? s->y0 : s->y1) - reach || b->y > (s->y0 > s->y1 ? s->y0 : s->y1) + reach) continue;
        if (s->kind == TARGET && T.target[s->id]) continue;    /* sunk */
        near(b, s->x0, s->y0, s->x1, s->y1, &cx, &cy, &t);
        if (s->kind == GATE) {                                 /* from below it swings open */
            if (s->id ? b->vx > 0 || b->x < cx : b->vy < 0 || (b->x - cx) + (b->y - cy) > 0) continue;
        }
        float hard = bounce(b, cx, cy, reach, s->kind == RUBBER || s->kind == SLING ? 0.55f : 0.32f, 0, 0);
        if (hard <= 0) continue;
        if (s->kind == SLING && hard > 45 && t > 0.08f && t < 0.92f && !T.tilt) {
            float nx = (b->x - cx) / reach, ny = (b->y - cy) / reach;
            b->vx += nx * 330; b->vy += ny * 330;
            s->lit = 1; points(20); event(EV_SLING, cx, cy);
        } else if (s->kind == TARGET && hard > 30) {
            T.target[s->id] = 1; s->lit = 1; points(500); event(EV_TARGET, cx, cy);
            all_targets();
        } else if (hard > 220) event(EV_WALL, cx, cy);
    }
}
static void hit_flippers(ball_t *b)
{
    for (int i = 0; i < 2; i++) {
        flipper_t *f = &g_flip[i];
        if (b->y < f->py - 60 || b->y > f->py + 60) continue;
        float c = cosf(f->a) * f->side, s = sinf(f->a), cx, cy, t;
        near(b, f->px, f->py, f->px + c * f->len, f->py + s * f->len, &cx, &cy, &t);
        float w = f->w * f->side, rx = cx - f->px, ry = cy - f->py;
        bounce(b, cx, cy, BALL_R + 9.0f - 4.0f * t, 0.28f, -ry * w, rx * w);
    }
}
static void kick_out(ball_t *b) { b->held = 0; b->x = HOLE_X - 10; b->y = HOLE_Y + 2; b->vx = -260 - rand() % 80; b->vy = -60 - rand() % 60; }

static void lost(ball_t *b)
{
    b->on = 0;
    if (T.save > 0 && !T.tilt) {                               /* too soon: it comes back by itself */
        place(b); b->vy = -1150 - rand() % 150;
        note("Ball saved"); event(EV_SAVED, 376, 640);
        return;
    }
    if (count() || T.feeds) {
        if (count() + T.feeds == 1 && T.storm) { T.storm = 0; note("The storm is over"); }
        return;
    }
    event(EV_LOST, b->x, 700);
    if (T.left > 0) { T.left--; next_ball(); return; }
    T.playing = 0; T.storm = 0;
    if (T.score > T.best) T.best = T.score;
    event(EV_OVER, 189, 400);
}
static void move(ball_t *b)
{
    if (b->held > 0) {
        if ((b->held -= DT) <= 0) kick_out(b);
        return;
    }
    float y = b->y;
    b->vy += GRAVITY * DT;
    float v2 = b->vx * b->vx + b->vy * b->vy;
    if (v2 > FASTEST * FASTEST) { float k = FASTEST / sqrtf(v2); b->vx *= k; b->vy *= k; }
    b->x += b->vx * DT; b->y += b->vy * DT;
    hit_segs(b);
    hit_flippers(b);
    for (int i = 0; i < 3; i++) {
        bumper_t *u = &g_bump[i];
        if (bounce(b, u->x, u->y, u->r + BALL_R, 0.5f, 0, 0) > 0 && !T.tilt) {
            float nx = (b->x - u->x) / (u->r + BALL_R), ny = (b->y - u->y) / (u->r + BALL_R);
            b->vx += nx * 290; b->vy += ny * 290;
            u->lit = 1; points(T.storm ? 300 : 100); event(EV_BUMPER, u->x, u->y);
        }
    }
    /* rolled over */
    if ((y < 123) != (b->y < 123))
        for (int i = 0; i < NLANE; i++) if (b->x > LANE_X[i] && b->x < LANE_X[i + 1]) {
            T.lane_lit[i] = 1; points(200);
            if (!T.lane[i]) {
                T.lane[i] = 1;
                if (T.lane[0] && T.lane[1] && T.lane[2]) {
                    memset(T.lane, 0, sizeof T.lane);
                    points(2000);
                    if (T.mult < 6) T.mult++;
                    char s[40]; snprintf(s, sizeof s, "Everything counts x%d", T.mult); note(s);
                    event(EV_LANES, b->x, 123);
                    break;
                }
            }
            event(EV_LANE, b->x, 123);
        }
    if ((y < SPIN_Y) != (b->y < SPIN_Y) && b->x < 62) T.spin_v = -b->vy / 80.0f;
    float hx = b->x - HOLE_X, hy = b->y - HOLE_Y;
    if (hx * hx + hy * hy < 81 && b->vx * b->vx + b->vy * b->vy < 700.0f * 700.0f && !T.tilt && T.playing) {
        b->held = 1.1f; b->x = HOLE_X; b->y = HOLE_Y; b->vx = b->vy = 0; b->still = 0;
        T.hole_lit = 1;
        if (T.storm) { points(10000); note("Jackpot: 10000"); event(EV_STORM, HOLE_X, HOLE_Y); }
        else if (++T.visits == 3) {
            T.visits = 0; T.storm = 1; T.feeds = BALLS - 1; T.feed = 0.9f; T.save = 12;
            points(5000); note("Storm: three balls"); event(EV_STORM, HOLE_X, HOLE_Y);
        } else {
            points(1500); note(T.visits == 1 ? "The lamp is lit: 2 more" : "The wind rises: 1 more"); event(EV_HOLE, HOLE_X, HOLE_Y);
        }
        return;
    }
    /* out of the lane: from now on it counts */
    if (T.save < 0 && b->x < 350 && !T.tilt) T.save = 9;
    /* somewhere it cannot get out of by itself: a small push */
    if (b->vx * b->vx + b->vy * b->vy < 64 && b->x < LANE_IN && !g_flip[0].up && !g_flip[1].up) b->still += DT; else b->still = 0;
    if (b->still > 1.5f) { b->still = 0; b->vx = rand() % 301 - 150; b->vy = -150; }
    if (b->y > TH + 12 || b->x < -20 || b->x > TW + 20 || b->y < -20) lost(b);
}
static void step(void)
{
    for (int i = 0; i < 2; i++) {
        flipper_t *f = &g_flip[i];
        float to = f->up ? UP : REST, a = f->a, sp = (f->up ? 21.0f : 13.0f) * DT;
        f->a = a < to ? (a + sp > to ? to : a + sp) : (a - sp < to ? to : a - sp);
        f->w = (f->a - a) / DT;
    }
    for (int i = 0; i < BALLS; i++) if (T.ball[i].on) move(&T.ball[i]);
    for (int i = 0; i < BALLS; i++) for (int k = i + 1; k < BALLS; k++) {      /* ball against ball */
        ball_t *a = &T.ball[i], *b = &T.ball[k];
        if (!a->on || !b->on || a->held > 0 || b->held > 0) continue;
        float dx = b->x - a->x, dy = b->y - a->y, d2 = dx * dx + dy * dy;
        if (d2 >= 4 * BALL_R * BALL_R || d2 < 0.0001f) continue;
        float d = sqrtf(d2), over = BALL_R - d / 2;
        dx /= d; dy /= d;
        a->x -= dx * over; a->y -= dy * over; b->x += dx * over; b->y += dy * over;
        float v = (b->vx - a->vx) * dx + (b->vy - a->vy) * dy;
        if (v < 0) { v *= 0.95f; a->vx += v * dx; a->vy += v * dy; b->vx -= v * dx; b->vy -= v * dy; }
    }
    if (T.feeds && (T.feed -= DT) <= 0) {                       /* the storm's other balls */
        for (int i = 0; i < BALLS; i++) if (!T.ball[i].on) { place(&T.ball[i]); T.ball[i].vy = -1150 - rand() % 200; event(EV_LAUNCH, 376, 640); break; }
        T.feeds--; T.feed = 1.2f;
    }
}

static void fade(float *v, float by) { *v = *v > by ? *v - by : 0; }
void table_run(float sec)
{
    if (sec > 0.1f) sec = 0.1f;
    static float rest;
    rest += sec;
    if (T.pulling && !T.tilt) { T.plunge += sec / 1.1f; if (T.plunge > 1) T.plunge = 1; }
    else if (T.plunge > 0) {
        for (int i = 0; i < BALLS; i++) {
            ball_t *b = &T.ball[i];
            if (b->on && b->x > LANE_IN && b->y > 636) { b->vy = -(560 + 900 * T.plunge); b->vx = 0; event(EV_LAUNCH, 376, 640); }
        }
        T.plunge = 0;
    }
    for (; rest >= DT; rest -= DT) if (T.playing) step();
    for (int i = 0; i < g_nseg; i++) fade(&g_seg[i].lit, sec * 5);
    for (int i = 0; i < 3; i++) { fade(&g_bump[i].lit, sec * 5); fade(&T.lane_lit[i], sec * 3); }
    fade(&T.hole_lit, sec); fade(&T.note_t, sec); fade(&T.nudges, sec * 0.8f); fade(&T.push, sec * 7);
    if (T.save > 0) { T.save -= sec; if (T.save <= 0) T.save = 0; }
    if (T.spin_v != 0) {                                        /* the spinner turns on for a while */
        float was = T.spin;
        T.spin += T.spin_v * sec;
        T.spin_v -= T.spin_v * sec * 1.5f;
        if ((int)floorf(was * 2) != (int)floorf(T.spin * 2)) { points(T.storm ? 60 : 30); event(EV_SPIN, SPIN_X, SPIN_Y); }
        if (T.spin_v < 0.5f && T.spin_v > -0.5f) { T.spin_v = 0; T.spin = floorf(T.spin + 0.5f); }
    }
}

/* main.c -- the Video Player: the window, the clock and the sound. What is
 * in a film and how it is unpacked: src/movie.c.
 *
 * THE CLOCK. The sound leads: the time is that of the sample that leaves the
 * loudspeaker now, and each picture waits for its moment. A film without
 * sound, or a computer without a sound card, runs by the system's clock.
 *
 * THE SOUND'S LAST SECOND is kept (snd[]), so that a pause can take back
 * what was handed over and not heard yet, and go on exactly there. */
#include <haven.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "movie.h"
#include "view.h"

HV_STACK(1024 * 1024);

#define KEEP  65536u                       /* pairs of samples, a power of two */
#define AHEAD 4096                         /* unpacked beyond what was handed over */
#define TYPES "mp4 m4v mov m4a mpg mpeg gif"

static movie_t *g_m;
static char g_path[HV_PATH_MAX], g_name[HV_PATH_MAX], g_why[160];
static int g_play, g_ended, g_len, g_pos;                 /* g_pos: ms, what is shown */

/* ── the sound ── */
static int16_t snd[KEEP * 2];
static uint32_t s_in, s_out;                              /* pairs unpacked, and handed over, since the last jump */
static int s_rate, s_half, s_open, s_end, s_endms, s_vol = 100, s_mute;
static const int16_t *s_part; static int s_partn;         /* unpacked, and no room for it yet */

static uint32_t heard(void) { uint32_t q = s_open ? (uint32_t)hv_audio_queued() : 0; return q > s_out ? 0 : s_out - q; }
static int sound_ms(void) { return s_endms - (int)((int64_t)(s_in - heard()) * 1000 / s_rate); }
static void sound_stop(void) { if (s_open) { uint32_t h = heard(); hv_audio_close(); s_open = 0; s_out = s_in - h < KEEP ? h : s_in - KEEP; } }
static void sound_start(void) { if (g_m && s_rate && !s_open && !(s_end && s_out == s_in)) s_open = hv_audio_open(s_rate); }
static void sound_reset(void)
{
    if (s_open) hv_audio_close();
    s_open = 0; s_in = s_out = 0; s_end = !g_m || !mv_rate(g_m); s_partn = 0; s_endms = 0;
    s_rate = g_m ? mv_rate(g_m) : 0; s_half = s_rate > 48000; if (s_half) s_rate /= 2;
}
static void sound_feed(void)
{
    if (!s_open) return;
    while (!s_end && s_in - s_out < AHEAD) {
        if (!s_partn) {
            int ms = 0; s_partn = mv_sound(g_m, &s_part, &ms);
            if (s_partn <= 0) { s_partn = 0; s_end = 1; break; }
            s_endms = ms;
        }
        int n = s_half ? s_partn / 2 : s_partn;
        for (int i = 0; i < n; i++) {
            uint32_t q = (s_in++ & (KEEP - 1)) * 2;
            if (s_half) { snd[q] = (int16_t)((s_part[4 * i] + s_part[4 * i + 2]) / 2); snd[q + 1] = (int16_t)((s_part[4 * i + 1] + s_part[4 * i + 3]) / 2); }
            else { snd[q] = s_part[2 * i]; snd[q + 1] = s_part[2 * i + 1]; }
        }
        s_endms += (int)((int64_t)n * 1000 / s_rate); s_partn = 0;
    }
    int vol = s_mute ? 0 : s_vol * s_vol / 100;                                  /* the ear hears steps, not amounts */
    while (s_out != s_in && hv_audio_queued() < s_rate * 3 / 10) {
        int16_t t[512 * 2]; uint32_t n = s_in - s_out; if (n > 512) n = 512;
        for (uint32_t i = 0; i < n; i++) { uint32_t q = ((s_out + i) & (KEEP - 1)) * 2; t[2 * i] = (int16_t)(snd[q] * vol / 100); t[2 * i + 1] = (int16_t)(snd[q + 1] * vol / 100); }
        int took = hv_audio_write(t, (int)n);
        if (took <= 0) break;
        s_out += (uint32_t)took;
    }
}

/* ── the clock ── */
static int c_base; static uint32_t c_from;
static void clock_set(int ms) { c_base = ms; c_from = hv_ms(); }
static int now_ms(void)
{
    if (!g_play) return c_base;
    int t = c_base + (int)(hv_ms() - c_from);
    if (s_open && hv_audio_queued() > 0) {                /* the sound's own count goes in steps: follow it gently */
        int d = sound_ms() - t;
        if (d > 60 || d < -60) { c_base += d; t += d; } else { c_base += d / 8; t += d / 8; }
    }
    return t;
}

/* ── the pictures ── */
static pic_t   g_next; static int g_have, g_pend;         /* the next picture, not shown yet; the pictures are at their end */
static keep_t  g_shown; static uint32_t *g_scr; static int g_sw, g_sh, g_fresh;     /* as the window shows it */
static uint32_t g_drawn;
static int g_jump;                                        /* show the first one that comes, whatever the time */

static void play(int on)
{
    if (!g_m || on == g_play) return;
    if (on) { clock_set(g_pos); g_play = 1; sound_start(); sound_feed(); }
    else { int t = now_ms(); sound_stop(); g_play = 0; clock_set(t); if (g_len && t > g_len) t = g_len; if (t >= 0) g_pos = t; }
}
static void jump(int ms)
{
    if (!g_m) return;
    int was = g_play || g_ended;
    if (g_len && ms > g_len - 200) ms = g_len - 200;
    if (ms < 0) ms = 0;
    if (g_play) sound_stop();
    g_play = 0;
    ms = mv_seek(g_m, ms);
    sound_reset(); g_have = g_pend = g_ended = 0; g_jump = 1; g_pos = ms;
    clock_set(ms);
    if (was) play(1);
}
static void film_close(void)
{
    if (g_play) sound_stop();
    g_play = 0; mv_close(g_m); g_m = 0; sound_reset(); keep_free(&g_shown);
    g_have = g_pend = g_ended = g_len = g_pos = g_jump = 0; g_fresh = 0;
}
static int piece(void *c, uint32_t off, void *to, uint32_t n) { (void)c; int k = hv_path_read_at(g_path, off, to, n); return k < 0 ? 0 : k; }
static void film_open(const char *path)
{
    film_close();
    snprintf(g_path, sizeof g_path, "%s", path);
    const char *n = strrchr(path, '/'); snprintf(g_name, sizeof g_name, "%s", n ? n + 1 : path);
    int size = hv_path_size(g_path); const char *why = "The file would not open";
    src_t f = { piece, 0, size > 0 ? (uint32_t)size : 0 };
    if (size > 0) g_m = mv_open(&f, &why);
    if (!g_m) { snprintf(g_why, sizeof g_why, "%s.", why); hv_title("Video Player"); return; }
    g_why[0] = 0; g_len = mv_length(g_m);
    char t[HV_PATH_MAX + 20]; snprintf(t, sizeof t, "%s - Video Player", g_name); hv_title(t);
    if (mv_note(g_m)[0]) hv_toast(mv_note(g_m));
    sound_reset(); g_jump = 1; g_pos = 0; clock_set(0); play(1);
}
/* one picture further, if there is time for it */
static void fetch(void)
{
    uint32_t t0 = hv_ms(); int none = 0;
    while (g_m && !g_have && !g_pend && mv_has_picture(g_m) && hv_ms() - t0 < 60) {
        int late = g_play && !g_jump && g_shown.w ? now_ms() - g_pos : 0;
        if (late > 1500 && mv_skip(g_m, now_ms())) late = 0;
        int r = mv_picture(g_m, &g_next, late);
        if (r == 1) g_have = 1;
        if (r == 0) { if (mv_loops(g_m) && !none++) continue; g_pend = 1; }
    }
}
static void show_due(void)
{
    if (!g_have) return;
    int t = now_ms();
    if (!g_jump && (!g_play || g_next.pts > t + 3)) return;
    /* far behind: only some of them are drawn, all are unpacked */
    if (!g_jump && t - g_next.pts > 80 && hv_ms() - g_drawn < 200) { g_pos = g_next.pts; g_have = 0; return; }
    if (g_jump) { g_jump = 0; if (!s_rate || s_end) clock_set(g_next.pts); }
    if (keep(&g_shown, &g_next)) g_fresh = 1;
    g_pos = g_next.pts > 0 ? g_next.pts : 0; g_have = 0; g_drawn = hv_ms();
}

/* ── the window ── */
static hv_input I;
static int W, H; static uint32_t *px;
static int over(int x, int y, int w, int h) { return I.inside && I.mx >= x && I.mx < x + w && I.my >= y && I.my < y + h; }
static void mix(int x, int y, uint32_t c, int a)          /* a: 0..256 */
{
    if (x < 0 || y < 0 || x >= W || y >= H) return;
    uint32_t *p = px + (size_t)y * (size_t)W + x, d = *p;
    *p = (((d & 0xFF00FF) * (uint32_t)(256 - a) + (c & 0xFF00FF) * (uint32_t)a) >> 8 & 0xFF00FF) | (((d & 0xFF00) * (uint32_t)(256 - a) + (c & 0xFF00) * (uint32_t)a) >> 8 & 0xFF00);
}
static void pane(int x, int y, int w, int h, uint32_t c, int a) { for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) mix(i, j, c, a); }
/* a shape from what lies left of its edges (corners in 16ths, clockwise), smooth */
static void shape(const int *p, int n, uint32_t c)
{
    int x0 = 1 << 30, y0 = 1 << 30, x1 = 0, y1 = 0;
    for (int i = 0; i < n; i++) { if (p[2 * i] < x0) x0 = p[2 * i]; if (p[2 * i] > x1) x1 = p[2 * i]; if (p[2 * i + 1] < y0) y0 = p[2 * i + 1]; if (p[2 * i + 1] > y1) y1 = p[2 * i + 1]; }
    for (int y = y0 >> 4; y <= y1 >> 4; y++) for (int x = x0 >> 4; x <= x1 >> 4; x++) {
        int in = 0;
        for (int s = 0; s < 16; s++) {
            int qx = x * 16 + (s & 3) * 4 + 2, qy = y * 16 + (s >> 2) * 4 + 2, ok = 1;
            for (int i = 0; i < n && ok; i++) { const int *a = p + 2 * i, *b = p + 2 * ((i + 1) % n); ok = (b[0] - a[0]) * (qy - a[1]) - (b[1] - a[1]) * (qx - a[0]) >= 0; }
            in += ok;
        }
        if (in) mix(x, y, c, in * 16);
    }
}
static void tri(int ax, int ay, int bx, int by, int cx, int cy, uint32_t c) { int p[6] = { ax * 16, ay * 16, bx * 16, by * 16, cx * 16, cy * 16 }; shape(p, 3, c); }
static void block(int x, int y, int w, int h, uint32_t c) { pane(x, y, w, h, c, 256); }
enum { B_PLAY, B_BACK, B_ON, B_SOUND, B_FULL };
/* a round tool on the dark bar; 1 when pressed */
static int tool(int x, int y, int s, int what)
{
    int hot = over(x, y, s, s), m = s / 2, cx = x + m, cy = y + m, u = s / 6; uint32_t c = 0xFFFFFF;
    if (hot) for (int j = 0; j < s; j++) for (int i = 0; i < s; i++) { int dx = 2 * i + 1 - s, dy = 2 * j + 1 - s; if (dx * dx + dy * dy < s * s) mix(x + i, y + j, 0xFFFFFF, 44); }
    if (what == B_PLAY && g_play) { block(cx - u - u / 4, cy - 2 * u + u / 2, u, 3 * u, c); block(cx + u / 4, cy - 2 * u + u / 2, u, 3 * u, c); }
    else if (what == B_PLAY && g_ended) {                                         /* once more: a ring with an arrow */
        int r = 2 * (u + u / 2);
        for (int j = -r; j <= r; j++) for (int i = -r; i <= r; i++) { int d = i * i + j * j, a = r / 2 + 1, b = r / 2 - 2; if (d <= a * a && d >= b * b && !(i > 0 && j < 0)) mix(cx + i, cy + j, c, 256); }
        tri(cx, cy - r / 2 - u / 2 - 1, cx + u, cy - r / 2 + 1, cx, cy - r / 2 + u / 2 + 3, c);
    }
    else if (what == B_PLAY) tri(cx - u, cy - 2 * u + u / 3, cx + 2 * u - u / 3, cy, cx - u, cy + 2 * u - u / 3, c);
    else if (what == B_BACK || what == B_ON) {
        int d = what == B_ON ? 1 : -1;
        for (int k = 0; k < 2; k++) { int o = cx + d * (k * (u + 1) - u); if (d > 0) tri(o, cy - u, o + u + 1, cy, o, cy + u, c); else tri(o, cy - u, o, cy + u, o - u - 1, cy, c); }
    } else if (what == B_SOUND) {
        block(cx - 2 * u + 1, cy - u / 2, u, u, c); int p[8] = { (cx - u) * 16, (cy - u / 2) * 16, (cx + 1) * 16, (cy - u - 1) * 16, (cx + 1) * 16, (cy + u + 1) * 16, (cx - u) * 16, (cy + u / 2) * 16 }; shape(p, 4, c);
        if (s_mute || !s_vol) for (int i = 0; i < u + 1; i++) { block(cx + u / 2 + 2 + i, cy - u / 2 + i, 2, 1, c); block(cx + u / 2 + 2 + i, cy + u / 2 - i, 2, 1, c); }
        else for (int k = 1; k <= (s_vol > 50 ? 2 : 1); k++) { int r = k * u / 2 + u / 2 + 1; for (int j = -r; j <= r; j++) for (int i = r / 2; i <= r; i++) { int q = i * i + j * j; if (q <= r * r && q >= (r - 2) * (r - 2)) mix(cx + 2 + i, cy + j, c, 220); } }
    } else {
        int a = u + u / 2, l = u, in = hv_is_fullscreen();
        for (int k = 0; k < 4; k++) {
            int sx = k & 1 ? 1 : -1, sy = k & 2 ? 1 : -1, X = cx + sx * (in ? u / 2 : a), Y = cy + sy * (in ? u / 2 : a), dx = in ? sx : -sx, dy = in ? sy : -sy;
            for (int i = 0; i < l; i++) { block(X + dx * i, Y, 1, 2, c); block(X, Y + dy * i, 2, 1, c); }
        }
    }
    return hot && I.pressed;
}
static void stamp(char *t, int cap, int ms)
{
    int s = ms / 1000;
    if (s >= 3600) snprintf(t, (size_t)cap, "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60); else snprintf(t, (size_t)cap, "%d:%02d", s / 60, s % 60);
}
/* white on whatever is there: drawn on the canvas with the bar's own colour behind */
static void word(int x, int y, const char *s, int size, uint32_t c, uint32_t bg, int maxw) { hv_text_max(x, y, s, size, 0, c, bg, maxw); }
#define BAR 0x16181D

static int d_seek, d_vol, d_at;                           /* what the pointer holds */
static uint32_t g_moved;                                  /* when the pointer last did something */

static void ask_open(void)
{
    char p[HV_PATH_MAX] = ""; int was = g_play;
    play(0);
    if (hv_pick_open("Open a film", TYPES, p, sizeof p)) film_open(p); else if (was) play(1);
}
static void toggle(void) { if (g_ended) { g_ended = 0; jump(0); play(1); } else play(!g_play); }
static void save_volume(void) { char t[8]; int n = snprintf(t, sizeof t, "%d", s_vol); hv_write("volume", t, (uint32_t)n); }

static void bar(void)
{
    int fs = hv_get_theme().size, h = fs * 4 + 8, y = H - h, s = fs * 2 + 4, ty = y + h - s - 6, x = 10; char a[24], b[24], t[60];
    pane(0, y, W, h, BAR, 256);
    /* where it is */
    int bx = 16, bw = W - 32, by = y + 12, at = d_seek ? d_at : g_pos;
    if (g_len > 0 && bw > 40) {
        int hot = d_seek || over(bx - 8, by - 10, bw + 16, 22), th = hot ? 6 : 4, k = (int)((int64_t)(at > g_len ? g_len : at) * bw / g_len);
        uint32_t ac = hv_get_theme().accent;
        hv_round(bx, by - th / 2, bw, th, th / 2, 0x4A4E57); if (k > 3) hv_round(bx, by - th / 2, k, th, th / 2, ac);
        if (hot) hv_circle(bx + k, by, 7, 0xFFFFFF);
        if (hot && I.pressed) d_seek = 1;
        if (d_seek) { int m = I.mx - bx; if (m < 0) m = 0; if (m > bw) m = bw; d_at = (int)((int64_t)m * g_len / bw); if (!I.down) { d_seek = 0; jump(d_at); } }
    }
    if (tool(x, ty, s, B_PLAY)) toggle();
    x += s + 2;
    if (!mv_loops(g_m)) {
        if (W > 420) { if (tool(x, ty, s, B_BACK)) jump(g_pos - 10000); x += s + 2; if (tool(x, ty, s, B_ON)) jump(g_pos + 10000); x += s + 2; }
        if (s_rate) {
            if (tool(x, ty, s, B_SOUND)) s_mute ^= 1;
            x += s + 2;
            if (W > 520) {
                int vy = ty + s / 2, k = (s_mute ? 0 : s_vol) * 70 / 100;
                hv_round(x, vy - 2, 70, 4, 2, 0x4A4E57); if (k > 3) hv_round(x, vy - 2, k, 4, 2, 0xFFFFFF); hv_circle(x + k, vy, 5, 0xFFFFFF);
                if (I.pressed && over(x - 6, vy - 10, 82, 20)) d_vol = 1;
                if (d_vol) { int v = (I.mx - x) * 100 / 70; s_vol = v < 0 ? 0 : v > 100 ? 100 : v; s_mute = 0; if (!I.down) { d_vol = 0; save_volume(); } }
                x += 84;
            }
        }
        stamp(a, sizeof a, at);
        if (g_len) { stamp(b, sizeof b, g_len); snprintf(t, sizeof t, "%s / %s", a, b); } else snprintf(t, sizeof t, "%s", a);
        word(x + 4, ty + (s - hv_text_h(0)) / 2, t, 0, 0xE4E6EA, BAR, 0); x += hv_text_w(t, 0, 0) + 20;
    }
    int r = W - 10 - s, ow = hv_text_w("Open", 0, 0) + 24;
    if (tool(r, ty, s, B_FULL)) hv_fullscreen(!hv_is_fullscreen());
    r -= ow + 6;
    int hot = over(r, ty, ow, s); hv_round(r, ty + 2, ow, s - 4, 6, hot ? 0x3C414B : 0x2A2E36);
    word(r + 12, ty + (s - hv_text_h(0)) / 2, "Open", 0, 0xFFFFFF, hot ? 0x3C414B : 0x2A2E36, 0);
    if (r - x > 80) word(x, ty + (s - hv_text_h(0)) / 2, g_name, 0, 0x9AA0AB, BAR, r - x - 16);
    if (hot && I.pressed) { I.pressed = 0; ask_open(); }
}
static void welcome(void)
{
    hv_theme t = hv_get_theme(); hv_clear(t.bg);
    int y = H / 2 - 90; if (y < 10) y = 10;
    hv_text_center(0, y, W, g_why[0] ? "It can't be played" : "Video Player", 26, 1, t.text, t.bg);
    y += 46;
    hv_text_center(0, y, W, g_why[0] ? g_why : "Films in MP4 (H.264) and MPEG-1, and animated GIFs.", 0, 0, t.muted, t.bg);
    y += 40;
    if (hv_button(W / 2 - 80, y, 160, 38, "Open a film", 1)) ask_open();
    y += 56;
    hv_text_center(0, y, W, "Space plays and pauses, the arrows go 5 seconds back and on, F is the full screen", 0, 0, t.muted, t.bg);
}
static void keys(int k)
{
    int sh = hv_mods() & HV_MOD_SHIFT;
    if (k == 15 || k == 'o' || k == 'O') { ask_open(); return; }
    if (k == 27) { if (hv_is_fullscreen()) hv_fullscreen(0); return; }
    if (!g_m) return;
    if (k == ' ' || k == 'k') toggle();
    else if (k == 'f' || k == 'F' || k == HV_KEY_ENTER || k == 13) hv_fullscreen(!hv_is_fullscreen());
    else if (k == 'm' || k == 'M') s_mute ^= 1;
    else if (k == HV_KEY_UP || k == HV_KEY_DOWN) { s_vol += k == HV_KEY_UP ? 5 : -5; s_vol = s_vol < 0 ? 0 : s_vol > 100 ? 100 : s_vol; s_mute = 0; save_volume(); }
    else if (mv_loops(g_m)) return;
    else if (k == HV_KEY_LEFT || k == HV_KEY_RIGHT) jump(g_pos + (k == HV_KEY_LEFT ? -1 : 1) * (sh ? 30000 : 5000));
    else if (k == HV_KEY_PGUP || k == HV_KEY_PGDN) jump(g_pos + (k == HV_KEY_PGUP ? -60000 : 60000));
    else if (k == HV_KEY_HOME) jump(0);
    else return;
    g_moved = hv_ms();
}

int main(void)
{
    char p[HV_PATH_MAX], v[8] = ""; int wait = 100, mx = -1, my = -1, n = hv_read("volume", v, 7);
    if (n > 0) { s_vol = atoi(v); if (s_vol < 0 || s_vol > 100) s_vol = 100; }
    while (hv_frame_ms(&I, wait)) {
        if (hv_opened_path(p, sizeof p)) film_open(p);
        px = hv_canvas(&W, &H);
        if (I.mx != mx || I.my != my || I.pressed || I.down) { mx = I.mx; my = I.my; g_moved = hv_ms(); }
        if (I.key >= 0) keys(I.key);
        px = hv_canvas(&W, &H);
        if (!g_m) { hv_pointer(HV_PTR_ARROW); welcome(); wait = 200; continue; }

        if (g_play) sound_feed();
        if (g_jump) fetch();                                                      /* after a jump: at once */
        show_due();
        /* the end */
        if (g_play && g_pend && !g_have && !g_jump && (s_end || !s_open) && (!s_open || hv_audio_queued() < s_rate / 50) && now_ms() >= g_pos + 40) { g_play = 0; if (s_open) hv_audio_close(); s_open = 0; g_ended = 1; if (g_len) g_pos = g_len; g_moved = hv_ms(); }
        if (!mv_has_picture(g_m)) {
            if (g_play) { int t = now_ms(); g_pos = t < 0 ? 0 : t; g_pend = 1; }
            g_jump = 0;
        }

        /* the picture, as big as fits, black around it */
        if (g_shown.w) {
            if (!g_scr || g_sw != W || g_sh != H) { free(g_scr); g_scr = malloc((size_t)W * (size_t)H * 4); g_sw = W; g_sh = H; g_fresh = 1; if (g_scr) memset(g_scr, 0, (size_t)W * (size_t)H * 4); }
            if (g_scr && g_fresh) {
                int w = W, h = (int)((int64_t)W * g_shown.h / g_shown.w);
                if (h > H) { h = H; w = (int)((int64_t)H * g_shown.w / g_shown.h); }
                if (w < 1) w = 1;
                if (h < 1) h = 1;
                static int lw, lh; if (lw != w || lh != h) { memset(g_scr, 0, (size_t)W * (size_t)H * 4); lw = w; lh = h; }
                draw_kept(&g_shown, g_scr + (size_t)((H - h) / 2) * (size_t)W + (W - w) / 2, W, w, h); g_fresh = 0;
            }
            if (g_scr) memcpy(px, g_scr, (size_t)W * (size_t)H * 4);
        } else {
            hv_fill(0, 0, W, H, 0x0B0C0F);
            if (!mv_has_picture(g_m)) { hv_text_center(0, H / 2 - 40, W, g_name, 22, 1, 0xFFFFFF, 0x0B0C0F); hv_text_center(0, H / 2, W, mv_note(g_m)[0] ? mv_note(g_m) : "Only sound", 0, 0, 0x9AA0AB, 0x0B0C0F); }
        }
        int quiet = g_play && mv_has_picture(g_m) && !d_seek && !d_vol && hv_ms() - g_moved > 3000;
        int bh = hv_get_theme().size * 4 + 8;
        if (quiet) hv_pointer(HV_PTR_HIDDEN);
        else { hv_pointer(HV_PTR_ARROW); int inbar = I.my >= H - bh; bar(); if (g_m && I.pressed && !inbar && I.inside) { if (I.dbl) { hv_fullscreen(!hv_is_fullscreen()); toggle(); } else toggle(); } }
        if (!g_m) { wait = 2; continue; }
        hv_sys->present();

        /* then the next one, and wait for its moment */
        fetch();
        wait = 100;
        if (g_jump || (g_play && !g_have && !g_pend)) wait = 2;
        else if (g_play && g_have) { int d = g_next.pts - now_ms(); wait = d < 2 ? 2 : d > 100 ? 100 : d; }
        else if (!g_play) wait = 250;
    }
    film_close();
    return 0;
}

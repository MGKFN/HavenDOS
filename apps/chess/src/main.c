/* main.c -- Chess: the board, the mouse and the panel beside it. The
   rules and the computer's player are in engine.c. */
#include <haven.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "engine.h"

HV_STACK(1024 * 1024);                      /* the search goes 60 moves deep */

#define MAXPLY 800
static board_t  g_pos[MAXPLY + 1];          /* every position of the game */
static uint64_t g_keys[MAXPLY + 1];
static move_t   g_mv[MAXPLY];
static char     g_name[MAXPLY][8];
static int      g_n;                        /* half moves played */
static move_t   g_legal[256];
static int      g_nlegal;
static const char *g_over;                  /* why the game ended, or 0 */

static int g_mode = 1;                      /* 0 two players, 1 you are White, 2 you are Black */
static int g_level = 1, g_flip, g_scroll;
static int g_sel = -1, g_drag, g_cur = -1;  /* the chosen square; carried by the mouse; the keyboard's square */
static int g_thinking, g_abort, g_closed;
static uint32_t g_slide;                    /* when the last move began to slide, or 0 */

static hv_image *g_sheet, *g_art, *g_small;
static int g_sq, g_smallsq;                 /* the sizes those were made for */

static const char *const LEVELS[4] = { "Easy", "Normal", "Hard", "Expert" };
static const int L_DEPTH[4] = { 1, 3, 6, 40 }, L_MS[4] = { 300, 700, 1800, 4000 };

#define NOW (&g_pos[g_n])

/* ── the game ── */
static void judge_end(void)
{
    int same = 0;
    g_nlegal = moves_all(NOW, g_legal);
    g_over = 0;
    for (int i = g_n; i >= 0; i--) same += g_pos[i].key == NOW->key;
    if (!g_nlegal) g_over = !in_check(NOW, NOW->turn) ? "Stalemate: a draw" : NOW->turn > 0 ? "Checkmate: Black wins" : "Checkmate: White wins";
    else if (same >= 3) g_over = "Draw: the same position three times";
    else if (NOW->half >= 100) g_over = "Draw: fifty moves without a capture";
    else if (few_pieces(NOW)) g_over = "Draw: too few pieces to win";
    else if (g_n >= MAXPLY) g_over = "The game is too long to go on";
}
static void reset(void)
{
    g_n = 0; g_sel = -1; g_drag = 0; g_slide = 0; g_scroll = 0;
    board_start(&g_pos[0]);
    judge_end();
}
static void play(move_t m, int slide)
{
    if (g_n >= MAXPLY) return;
    move_name(NOW, m, g_name[g_n]);
    g_mv[g_n] = m;
    g_keys[g_n] = NOW->key;
    g_pos[g_n + 1] = *NOW;
    g_n++;
    move_do(NOW, m);
    g_sel = -1; g_drag = 0; g_scroll = 0;
    g_slide = slide ? hv_ms() | 1 : 0;
    judge_end();
}
static int computers_turn(void) { return !g_over && g_mode && (g_mode == 1) == (NOW->turn < 0); }
static void undo(void)
{
    if (!g_n) return;
    g_n--;
    if (g_mode && computers_turn()) { if (g_n) g_n--; }         /* back to your own move */
    g_sel = -1; g_drag = 0; g_slide = 0;
    judge_end();
}

/* ── kept between runs: the settings, then the moves as e2e4 ── */
static void save(void)
{
    static char b[MAXPLY * 6 + 40];
    int n = snprintf(b, sizeof b, "1 %d %d %d\n", g_mode, g_level, g_flip);
    for (int i = 0; i < g_n; i++) {
        move_t m = g_mv[i];
        n += snprintf(b + n, sizeof b - (size_t)n, "%c%c%c%c%c ", 'a' + (m.from & 7), '1' + (m.from >> 3), 'a' + (m.to & 7), '1' + (m.to >> 3), ".PNBRQK"[(int)m.promo]);
    }
    hv_write("game.sav", b, (uint32_t)n);
}
static void restore(void)
{
    int size, v, mo, l, f;
    char *b = hv_load("game.sav", &size);
    reset();
    if (!b) return;
    if (sscanf(b, "%d %d %d %d", &v, &mo, &l, &f) == 4 && v == 1 && mo >= 0 && mo < 3 && l >= 0 && l < 4) {
        g_mode = mo; g_level = l; g_flip = !!f;
        char *p = strchr(b, '\n');
        for (p = p ? p + 1 : b + size; p + 5 <= b + size && !g_over; p += 6) {
            int from = (p[1] - '1') * 8 + p[0] - 'a', to = (p[3] - '1') * 8 + p[2] - 'a', i;
            for (i = 0; i < g_nlegal; i++)
                if (g_legal[i].from == from && g_legal[i].to == to && ".PNBRQK"[(int)g_legal[i].promo] == p[4]) break;
            if (i == g_nlegal) break;                              /* not a move: the rest cannot follow */
            play(g_legal[i], 0);
        }
    }
    free(b);
}

/* ── drawing ── */
#define LIGHT 0xECDAB9
#define DARK  0xAE7E58
static uint32_t blend(uint32_t a, uint32_t b, int k)                /* k of 256 parts b */
{
    uint32_t rb = ((a & 0xFF00FF) * (uint32_t)(256 - k) + (b & 0xFF00FF) * (uint32_t)k) >> 8;
    uint32_t g = ((a & 0xFF00) * (uint32_t)(256 - k) + (b & 0xFF00) * (uint32_t)k) >> 8;
    return (rb & 0xFF00FF) | (g & 0xFF00);
}
static void art(hv_image **im, int *have, int want)
{
    if (*have == want && *im) return;
    hv_image_free(*im);
    *im = hv_image_scaled(g_sheet, want * 6, want * 2);
    *have = want;
}
/* the sheet runs king queen rook bishop knight pawn, white above black */
static void piece(const hv_image *im, int s, int v, int x, int y)
{
    if (im && v) hv_draw_part(im, (KING - abs(v)) * s, v < 0 ? s : 0, s, s, x, y);
}

static int promote(int x, int y)
{
    static const char *const names[] = { "Queen", "Rook", "Bishop", "Knight" };
    int i = hv_menu(x, y, names, 4);
    return i < 0 ? 0 : QUEEN - i;
}
static void try_move(int to, int slide, int x, int y)
{
    for (int i = 0; i < g_nlegal; i++) {
        if (g_legal[i].from != g_sel || g_legal[i].to != to) continue;
        move_t m = g_legal[i];
        if (m.promo && !(m.promo = (int8_t)promote(x, y))) { g_sel = -1; g_drag = 0; return; }
        play(m, slide);
        save();
        return;
    }
}

static void new_game(int x, int y)
{
    static const char *const how[] = { "You play White", "You play Black", "Two players" };
    int i = hv_menu(x, y, how, 3);
    if (i < 0) return;
    g_mode = i == 2 ? 0 : i + 1;
    g_flip = g_mode == 2;
    g_abort = 1;
    reset();
    save();
}

/* One frame: what was drawn last goes on the screen, then the board and
   the panel are drawn and the mouse and keys are looked at. */
static void frame(void)
{
    hv_input in;
    int moving = g_slide || g_drag;
    if (!(g_thinking ? hv_poll(&in) : moving ? hv_tick(&in) : hv_frame(&in))) { g_closed = g_abort = 1; return; }
    hv_theme t = hv_get_theme();
    int w = hv_width(), h = hv_height(), pad = 16, side = w > 620 ? 236 : 176;
    int s = (h - 2 * pad < w - side - 3 * pad ? h - 2 * pad : w - side - 3 * pad) / 8;
    if (s < 16) s = 16;
    int bs = s * 8, bx = pad, by = (h - bs) / 2, px = bx + bs + 2 * pad, pw = w - px - pad;
    int mine = !g_over && !g_thinking && !computers_turn(), turn = NOW->turn;
    if (pw > 300) { bx = (w - bs - 300 - 2 * pad) / 2; px = bx + bs + 2 * pad; pw = 300; }
    art(&g_art, &g_sq, s);
    art(&g_small, &g_smallsq, 24);
    hv_clear(t.bg);
    hv_round(bx - 6, by - 6, bs + 12, bs + 12, 8, 0x6B4630);

    int over = -1;                                                  /* the square under the pointer */
    if (in.inside && in.mx >= bx && in.my >= by && in.mx < bx + bs && in.my < by + bs) {
        over = (7 - (in.my - by) / s) * 8 + (in.mx - bx) / s;
        if (g_flip) over = 63 - over;
    }
#define SX(q) (bx + (g_flip ? 7 - ((q) & 7) : (q) & 7) * s)
#define SY(q) (by + (g_flip ? (q) >> 3 : 7 - ((q) >> 3)) * s)
    int slide = g_slide ? (int)(hv_ms() - g_slide) : 999, last = g_n ? g_mv[g_n - 1].to : -1;
    if (slide >= 160) g_slide = 0;
    for (int q = 0; q < 64; q++) {
        int x = SX(q), y = SY(q), lit = ((q & 7) + (q >> 3)) & 1;
        uint32_t c = lit ? LIGHT : DARK;
        if (g_n && (q == g_mv[g_n - 1].from || q == last)) c = blend(c, 0xE9C93C, 120);
        if (q == g_sel) c = blend(c, 0x58A65C, 150);
        if (abs(NOW->b[q]) == KING && (NOW->b[q] > 0) == (turn > 0) && in_check(NOW, turn)) c = blend(c, 0xE0352B, 165);
        hv_fill(x, y, s, s, c);
        uint32_t on = lit ? DARK : LIGHT;
        if (s >= 40) {
            char one[2] = { 0, 0 };
            if (x == bx) { one[0] = (char)('1' + (q >> 3)); hv_text(x + 3, y + 1, one, 12, 1, on, c); }
            if (y == by + bs - s) { one[0] = (char)('a' + (q & 7)); hv_text(x + s - 10, y + s - 17, one, 12, 1, on, c); }
        }
        if (q == g_cur) for (int i = 0; i < 3; i++) {
            hv_fill(x, y + i, s, 1, t.accent); hv_fill(x, y + s - 1 - i, s, 1, t.accent);
            hv_fill(x + i, y, 1, s, t.accent); hv_fill(x + s - 1 - i, y, 1, s, t.accent);
        }
        if (!(q == last && g_slide) && !(g_drag && q == g_sel)) piece(g_art, s, NOW->b[q], x, y);
        if (g_sel >= 0) for (int i = 0; i < g_nlegal; i++)
            if (g_legal[i].from == g_sel && g_legal[i].to == q) {
                if (g_legal[i].take) for (int k = 0; k < 4; k++) {          /* a corner in each corner */
                    int l = s / 4;
                    for (int j = 0; j < l; j++) hv_fill(k & 1 ? x + s - l + j : x, k & 2 ? y + s - 1 - j : y + j, l - j, 1, 0x58A65C);
                } else hv_circle(x + s / 2, y + s / 2, s / 7, blend(c, 0x2F6E36, 170));
                break;
            }
    }
    if (g_slide) {
        int a = g_mv[g_n - 1].from, k = slide * 256 / 160;
        k = k * (512 - k) / 256;                                    /* quick, then slowing down */
        piece(g_art, s, NOW->b[last], SX(a) + (SX(last) - SX(a)) * k / 256, SY(a) + (SY(last) - SY(a)) * k / 256);
    }
    if (g_drag && g_sel >= 0) piece(g_art, s, NOW->b[g_sel], in.mx - s / 2, in.my - s / 2);

    /* ── the panel ── */
    char line[64];
    int y = by;
    hv_round(px, y, pw, 62, 10, t.panel);
    hv_circle(px + 24, y + 31, 10, t.muted); hv_circle(px + 24, y + 31, 9, turn > 0 ? 0xFFFFFF : 0x20222A);
    if (g_over) {
        const char *c = strstr(g_over, ": ");
        snprintf(line, sizeof line, "%.*s", c ? (int)(c - g_over) : 40, g_over);
        hv_text_max(px + 44, y + 10, line, 0, 1, t.text, t.panel, pw - 50);
        if (c) { snprintf(line, sizeof line, "%c%s", c[2] & ~32, c + 3); hv_text_max(px + 44, y + 34, line, 14, 0, t.muted, t.panel, pw - 50); }
    } else {
        hv_text_max(px + 44, y + 10, turn > 0 ? "White to move" : "Black to move", 0, 1, t.text, t.panel, pw - 50);
        hv_text_max(px + 44, y + 34, g_thinking ? "The computer is thinking" : in_check(NOW, turn) ? "Check" : g_mode ? "Your move" : "Two players", 14, 0, t.muted, t.panel, pw - 50);
    }
    y += 74;
    for (int c = 0; c < 2; c++, y += 28) {                          /* what each side has taken */
        int x = px, sum = 0;
        static const int worth[7] = { 0, 1, 3, 3, 5, 9, 0 };
        for (int i = 0; i < 64; i++) { int v = NOW->b[i]; sum += v > 0 ? worth[v] : -worth[-v]; }
        if (c) sum = -sum;
        for (int k = QUEEN; k >= PAWN; k--)
            for (int i = c; i < g_n; i += 2)
                if (g_mv[i].take == k && x < px + pw - 40) { piece(g_small, 24, c ? k : -k, x, y); x += k == PAWN ? 11 : 14; }
        if (sum > 0) { snprintf(line, sizeof line, "+%d", sum); hv_text(x + (x > px ? 14 : 0), y + 4, line, 14, 0, t.muted, t.bg); }
    }
    y += 6;
    int foot = by + bs - 3 * 42 + 6, rows = (foot - 10 - y - 12) / 22, all = (g_n + 1) / 2;
    if (rows > 0) {
        hv_round(px, y, pw, rows * 22 + 12, 10, t.panel);
        if (in.wheel && in.mx >= px) g_scroll += in.wheel;
        if (g_scroll > all - rows) g_scroll = all - rows;
        if (g_scroll < 0) g_scroll = 0;
        int top = all > rows ? all - rows - g_scroll : 0;
        for (int i = 0; i < rows && top + i < all; i++) {
            int k = (top + i) * 2, ly = y + 6 + i * 22;
            snprintf(line, sizeof line, "%d.", top + i + 1);
            hv_text(px + 12, ly, line, 14, 0, t.muted, t.panel);
            hv_text(px + 50, ly, g_name[k], 14, k == g_n - 1, t.text, t.panel);
            if (k + 1 < g_n) hv_text(px + 50 + (pw - 60) / 2, ly, g_name[k + 1], 14, k + 1 == g_n - 1, t.text, t.panel);
        }
        if (!g_n) hv_text_max(px + 12, y + 8, "No moves yet", 14, 0, t.muted, t.panel, pw - 20);
    }
    int half = (pw - 8) / 2;
    y = foot;
    if (hv_button(px, y, pw, 34, "New game", g_over != 0) || in.key == 'n') { new_game(px, y); return; }
    y += 42;
    if (g_n && !(g_mode == 2 && g_n < 2)) {
        if (hv_button(px, y, half, 34, "Undo", 0) || in.key == 'u' || in.key == HV_KEY_BACK) { g_abort = 1; undo(); save(); return; }
    } else hv_button_off(px, y, half, 34, "Undo");
    if (hv_button(px + half + 8, y, half, 34, "Turn board", 0) || in.key == 'f') { g_flip ^= 1; save(); return; }
    y += 42;
    snprintf(line, sizeof line, "Level: %s", LEVELS[g_level]);
    if (g_mode) { if (hv_button(px, y, pw, 34, line, 0)) { int i = hv_menu(px, y, LEVELS, 4); if (i >= 0) { g_level = i; save(); } return; } }
    else hv_button_off(px, y, pw, 34, "Two players");

    /* ── your move ── */
    if (!mine) { g_sel = -1; g_drag = 0; return; }
#define OWN(q) ((q) >= 0 && NOW->b[q] * turn > 0)
    if (in.pressed && over >= 0) {
        g_cur = -1;
        if (OWN(over)) { g_sel = over; g_drag = 1; }
        else if (g_sel >= 0) { try_move(over, 1, in.mx, in.my); g_sel = -1; }
    } else if (g_drag && !in.down) {
        g_drag = 0;
        if (over >= 0 && over != g_sel) try_move(over, 0, in.mx, in.my);
    }
    if (in.key == HV_KEY_ESC) g_sel = -1;
    int dx = (in.key == HV_KEY_RIGHT) - (in.key == HV_KEY_LEFT), dy = (in.key == HV_KEY_UP) - (in.key == HV_KEY_DOWN);
    if (dx || dy) {
        if (g_flip) { dx = -dx; dy = -dy; }
        if (g_cur < 0) g_cur = g_sel >= 0 ? g_sel : turn > 0 ? 12 : 52;
        else {
            int f = (g_cur & 7) + dx, r = (g_cur >> 3) + dy;
            if (f >= 0 && f < 8 && r >= 0 && r < 8) g_cur = r * 8 + f;
        }
    }
    if ((in.key == HV_KEY_ENTER || in.key == ' ') && g_cur >= 0) {
        if (OWN(g_cur)) g_sel = g_cur == g_sel ? -1 : g_cur;
        else if (g_sel >= 0) try_move(g_cur, 1, SX(g_cur), SY(g_cur));
    }
}

/* ── the computer ── */
static int breathe(void)
{
    static uint32_t last;
    if (hv_ms() - last >= 40) { frame(); last = hv_ms(); }
    return g_abort;
}
static uint32_t clock_ms(void) { return hv_ms(); }
static int opening(move_t *m)                       /* not always the same game */
{
    static const char *const first[] = { "e4", "d4", "Nf3", "c4", "e4", "d4" };
    static const char *const e4[] = { "e5", "c5", "e6", "c6", "e5", "c5" }, *const d4[] = { "d5", "Nf6", "e6", "d5", "Nf6", "d5" };
    char n[8];
    if (g_n > 1) return 0;
    const char *want = (!g_n ? first : !strcmp(g_name[0], "e4") ? e4 : d4)[hv_random(6)];
    for (int i = 0; i < g_nlegal; i++) { move_name(NOW, g_legal[i], n); if (!strcmp(n, want)) { *m = g_legal[i]; return 1; } }
    return 0;
}
static void computer(void)
{
    move_t m;
    uint32_t t0 = hv_ms();
    g_thinking = 1; g_abort = 0;
    if (!opening(&m)) {
        if (g_level == 0 && hv_random(5) == 0) m = g_legal[hv_random(g_nlegal)];        /* it slips */
        else m = think(NOW, g_keys, g_n, L_MS[g_level], L_DEPTH[g_level], breathe, 0);
    }
    while (!g_abort && hv_ms() - t0 < 450) { frame(); hv_sleep(10); }                    /* not before you see your own move */
    g_thinking = 0;
    if (!g_abort) { play(m, 1); save(); }
    g_abort = 0;
}

int main(void)
{
    engine_ms = clock_ms;
    g_sheet = hv_image_load("pieces.png");
    if (!g_sheet) { hv_message("Chess", "The picture of the pieces is missing. Install Chess again from the App Library."); return 1; }
    restore();
    while (!g_closed) {
        frame();
        if (!g_closed && computers_turn() && !g_slide) computer();
    }
    return 0;
}

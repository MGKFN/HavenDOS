/* ================================================================
   shell/pxgames.c  --  the games in pixels, v0.9.19.2.

   Kyan, 21 Dec: "the games ... still use the old style". The text
   games (shell/games2.c, shell/tetris.c, Snake and Pong in desktop.c)
   drew 80x25 character cells; these draw the same games in the
   window's own pixels, in the look of the 0.9.19 apps: a quiet
   background, rounded cards, the theme's accent, dark or light with
   the Mode.

   Every app_*_px() returns 0 when it has no window (the shell, safe
   mode, no memory for the pixels) and its caller runs the text game
   as before -- nothing is lost on a machine where pixels fail.

   Each game is immediate mode like the rest of pxui: draw the frame
   from the state, take this frame's input, change the state. The
   real-time ones (Tetris, Snake, Breakout, Pong) poll and sleep in
   kpoll_sleep_ms() so the machine stays idle between steps, and only
   present a frame when something changed.

   25 Dec 2026, the first round of regular updates (docs/APP-ROUNDS.md):
   best scores and choices are kept (shell/gamekit.c), 2048 slides, takes
   moves back and keeps the game; Tetris has hold and three pieces to
   come; Snake has speeds, walls or none, a pause and golden apples;
   Breakout has levels and things that fall; Pong and Tic-Tac-Toe have
   levels and a second player; Memory has three sizes.
   ================================================================ */
#include "types.h"
#include "string.h"
#include "keys.h"
#include "pxui.h"
#include "wm.h"
#include "chrome.h"
#include "rtc.h"
#include "kpoll.h"
#include "pxgx.h"
#include "appptr.h"
#include "gamekit.h"

extern uint32_t get_ticks(void);
extern int      keyboard_mods(void);

/* ── shared ──────────────────────────────────────────────────────── */
static uint32_t g_rng;
static void rs(void){
    uint8_t h, m, s; rtc_get_time(&h, &m, &s);
    g_rng ^= get_ticks() * 2654435761u ^ ((uint32_t)h << 16 | (uint32_t)m << 8 | s) ^ 0x9E3779B9u;
    if(!g_rng) g_rng = 1;
}
static uint32_t rn(void){ g_rng ^= g_rng << 13; g_rng ^= g_rng >> 17; g_rng ^= g_rng << 5; return g_rng; }
void gx_u2s(uint32_t v, char *o){
    char t[12]; int n = 0;
    do{ t[n++] = (char)('0' + v % 10); v /= 10; }while(v);
    for(int i = 0; i < n; i++) o[i] = t[n - 1 - i];
    o[n] = 0;
}
uint32_t gx_mix(uint32_t a, uint32_t b, int t){      /* t 0..256 toward b */
    int r = (int)(a >> 16 & 255) + (((int)(b >> 16 & 255) - (int)(a >> 16 & 255)) * t >> 8);
    int g = (int)(a >> 8 & 255)  + (((int)(b >> 8 & 255)  - (int)(a >> 8 & 255))  * t >> 8);
    int l = (int)(a & 255)       + (((int)(b & 255)       - (int)(a & 255))       * t >> 8);
    return (uint32_t)(r << 16 | g << 8 | l);
}



int gx_begin(gx_t *g, const char *title, const char *hint){
    if(!pxui_begin()) return 0;
    const pxui_theme_t *t = pxui_theme();
    g->W = pxui_w(); g->H = pxui_h(); g->fp = t->px;
    int lum = ((int)(t->bg >> 16 & 255) * 3 + (int)(t->bg >> 8 & 255) * 6 + (int)(t->bg & 255)) / 10;
    g->dark  = lum < 128;
    g->bg    = g->dark ? 0x1c1c1e : 0xf2f2f7;
    g->card  = g->dark ? 0x2c2c2e : 0xffffff;
    g->card2 = g->dark ? 0x3a3a3c : 0xe5e5ea;
    g->tx    = g->dark ? 0xffffff : 0x1c1c1e;
    g->mu    = g->dark ? 0x98989f : 0x6e6e73;
    g->acc   = t->accent;
    px_fill(0, 0, g->W, g->H, g->bg);
    px_text(18, 14, title, 20, 1, g->tx, g->bg, g->W / 2);
    int hh = px_text_h(g->fp, 0);
    if(hint) px_text(18, g->H - hh - 10, hint, g->fp, 0, g->mu, g->bg, g->W - 36);
    g->top = 14 + px_text_h(20, 1) + 14;
    g->bot = g->H - hh - 20;
    g->chip_x = g->W - 14;
    return 1;
}
/* a score chip, top right, placed right to left */
void gx_chip(gx_t *g, const char *label, const char *val){
    int lw = px_text_w(label, g->fp - 1, 0), vw = px_text_w(val, g->fp + 2, 1);
    int w = (lw > vw ? lw : vw) + 24, h = 4 + px_text_h(g->fp - 1, 0) + px_text_h(g->fp + 2, 1);   /* v0.9.19.4: both lines fit */
    int x = g->chip_x - w, y = 6;
    if(x < g->W / 2) return;
    px_round(x, y, w, h, 10, g->card, g->bg);
    px_text(x + (w - lw) / 2, y + 3, label, g->fp - 1, 0, g->mu, g->card, w);
    px_text(x + (w - vw) / 2, y + 3 + px_text_h(g->fp - 1, 0) - 2, val, g->fp + 2, 1, g->tx, g->card, w);
    g->chip_x = x - 8;
}
void gx_chipn(gx_t *g, const char *label, uint32_t v){ char b[12]; gx_u2s(v, b); gx_chip(g, label, b); }
void gx_end(void){ pxui_present(); pxui_end(); }
/* a message over the board */
void gx_banner(gx_t *g, const char *big, const char *small){
    int bw = px_text_w(big, 24, 1), sw = small ? px_text_w(small, g->fp, 0) : 0;
    int w = (bw > sw ? bw : sw) + 56, h = 40 + px_text_h(24, 1) + (small ? px_text_h(g->fp, 0) + 8 : 0);
    if(w > g->W - 20) w = g->W - 20;
    int x = (g->W - w) / 2, y = (g->top + g->bot - h) / 2;
    uint32_t sh = gx_mix(g->bg, 0x000000, 60);
    px_round(x + 2, y + 4, w, h, 16, sh, g->bg);
    px_round(x, y, w, h, 16, g->card, g->bg);
    px_text(x + (w - bw) / 2, y + 20, big, 24, 1, g->tx, g->card, w - 20);
    if(small) px_text(x + (w - sw) / 2, y + 28 + px_text_h(24, 1), small, g->fp, 0, g->mu, g->card, w - 20);
}
/* a pill button; 1 when clicked */
int gx_button_w(gx_t *g, const char *label){ return px_text_w(label, g->fp, 1) + 28; }
int gx_button(gx_t *g, int x, int y, const char *label, int primary, const pxui_in_t *in){
    int w = gx_button_w(g, label), h = px_text_h(g->fp, 1) + 14;
    prect_t r = { x, y, w, h };
    int ov = pxui_hit(r, in);
    uint32_t c = primary ? g->acc : g->card2;
    if(ov) c = gx_mix(c, primary ? 0xffffff : g->tx, in->down ? 70 : 30);
    px_round(x, y, w, h, h / 2, c, g->bg);
    px_text(x + 14, y + 7, label, g->fp, 1, primary ? 0xffffff : g->tx, c, w);
    return ov && in->released;
}
/* a segmented control; 1 when the choice changed */
int gx_tabs(gx_t *g, int x, int y, const char *const *names, int n, int *cur, const pxui_in_t *in){
    int h = px_text_h(g->fp, 0) + 12, w = 8, changed = 0;
    for(int i = 0; i < n; i++) w += px_text_w(names[i], g->fp, 1) + 28;
    px_round(x, y, w, h + 8, (h + 8) / 2, g->card2, g->bg);
    int cx = x + 4;
    for(int i = 0; i < n; i++){
        int bw = px_text_w(names[i], g->fp, 1) + 28;
        prect_t r = { cx, y + 4, bw, h };
        if(pxui_hit(r, in) && in->released && *cur != i){ *cur = i; changed = 1; }
        if(i == *cur) px_round(cx, y + 4, bw, h, h / 2, g->card, g->card2);
        px_text(cx + 14, y + 10, names[i], g->fp, i == *cur, i == *cur ? g->tx : g->mu, i == *cur ? g->card : g->card2, bw);
        cx += bw;
    }
    return changed;
}
/* ESC (or the X) and Q leave */
/* Which keys are DOWN: characters repeat only for the key pressed last, so
   two people at one keyboard would stop each other's paddle. The codes are
   those of kbd_raw_put() (drivers/keyboard.c). The window in front has them
   all; behind another one nothing is down. */
extern int  kbd_raw_start(void);
extern void kbd_raw_stop(void);
extern int  kbd_raw_get(int *code, int *down);
extern int  task_is_front(void);
enum { HK_W = 0x11, HK_S = 0x1F, HK_A = 0x1E, HK_D = 0x20, HK_UP = 0xC8, HK_DOWN = 0xD0, HK_LEFT = 0xCB, HK_RIGHT = 0xCD };
typedef struct { uint8_t down[256]; int seen; } held_t;      /* seen 0: a keyboard that only sends characters */
static void held_read(held_t *h){
    int c, d;
    if(!task_is_front()){ memset(h->down, 0, sizeof h->down); return; }
    while(kbd_raw_get(&c, &d)){ h->down[c & 255] = (uint8_t)(d != 0); h->seen = 1; }
}
int gx_quit(int key){
    int quit = key == 0x1B || key == 'q' || key == 'Q';
    if(key == 0x1B) chrome_take_close();
    if(quit) appptr_shape(APPPTR_ARROW);
    return quit;
}
static int gx_dir(int k){
    if(k == KEY_LEFT  || k == 'a' || k == 'A') return 0;
    if(k == KEY_RIGHT || k == 'd' || k == 'D') return 1;
    if(k == KEY_UP    || k == 'w' || k == 'W') return 2;
    if(k == KEY_DOWN  || k == 's' || k == 'S') return 3;
    return -1;
}

/* ================================================================
   2048 -- the rules are gk_2048() (shell/gamekit.c)
   ================================================================ */
static uint32_t t48[16], t48_score;
#define T48_UNDO 20
static struct { uint32_t b[16], score; } t48_u[T48_UNDO];
static int t48_un;
static int t48_spawn(void){                          /* the square it came in, -1: none free */
    int e[16], n = 0;
    for(int i = 0; i < 16; i++) if(!t48[i]) e[n++] = i;
    if(!n) return -1;
    int p = e[rn() % (uint32_t)n];
    t48[p] = rn() % 10 ? 2 : 4;
    return p;
}
static void t48_new(void){
    memset(t48, 0, sizeof t48); t48_score = 0; t48_un = 0; t48_spawn(); t48_spawn();
}
/* the game that was left: a row in each number, a byte a tile (which power of 2) */
static const char *const t48_key[4] = { "2048row1", "2048row2", "2048row3", "2048row4" };
static int t48_load(void){
    int n = 0;
    for(int r = 0; r < 4; r++){
        uint32_t v = gk_get(t48_key[r], 0);
        for(int c = 0; c < 4; c++){
            uint32_t p = v >> (c * 8) & 255;
            t48[r * 4 + c] = p && p < 31 ? 1u << p : 0; n += p != 0;
        }
    }
    t48_score = gk_get("2048score", 0); t48_un = 0;
    return n > 1;
}
static void t48_keep(int over){
    for(int r = 0; r < 4; r++){
        uint32_t v = 0;
        for(int c = 0; c < 4 && !over; c++){ uint32_t p = 0, t = t48[r * 4 + c]; while(t > 1){ t >>= 1; p++; } v |= p << (c * 8); }
        gk_put(t48_key[r], v);
    }
    gk_put("2048score", over ? 0 : t48_score);
    gk_save();
}
static void t48_tile(gx_t *g, int x, int y, int cell, int grow, uint32_t v, uint32_t board){
    static const uint32_t tc[12] = { 0xeef2f8, 0xdbe6fb, 0xbcd4fb, 0x93bcfa, 0x64a2f7, 0x3b82f6,
                                     0x5e5ce6, 0x8e5cf0, 0xbf5af2, 0xff375f, 0xff9f0a, 0xffcc00 };
    int lg = 0; for(uint32_t t = v; t > 2; t >>= 1) lg++;
    uint32_t col = tc[lg > 11 ? 11 : lg];
    if(g->dark && lg < 2) col = gx_mix(col, 0x000000, 70);
    px_round(x - grow, y - grow, cell + grow * 2, cell + grow * 2, 10, col, board);
    if(grow < -cell / 4) return;
    char b[12]; gx_u2s(v, b);
    int fs = 48; while(fs > 13 && px_text_w(b, fs, 1) > cell - 14) fs = fs > 32 ? 32 : fs > 24 ? 24 : fs - 4;
    if(px_text_h(fs, 1) > cell - 6) fs = cell / 2 < 13 ? 13 : cell / 2 > 24 ? 24 : 20;
    uint32_t fg = lg < 3 && !g->dark ? 0x1c1c1e : 0xffffff;
    px_text(x + (cell - px_text_w(b, fs, 1)) / 2, y + (cell - px_text_h(fs, 1)) / 2, b, fs, 1, fg, col, cell);
}
int app_2048_px(void){
    gx_t g; pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    if(!pxui_begin()) return 0;
    pxui_end();
    rs();
    if(!t48_load() || !gk_2048_can(t48)) t48_new();
    int won_seen = 0, show_win = 0, dragx = -1, dragy = -1;
    for(int i = 0; i < 16; i++) if(t48[i] >= 2048) won_seen = 1;
    uint32_t from[16], t0 = 0; uint8_t to[16]; int sliding = 0, pop = -1;     /* the move on its way */
    for(;;){
        if(!gx_begin(&g, "2048", "Arrows or drag slide the tiles   U takes a move back   N new game   Esc quits")) break;
        gx_chipn(&g, "Best", gk_get("2048", 0));
        gx_chipn(&g, "Score", t48_score);
        int over = !gk_2048_can(t48);
        int avail = g.bot - g.top; if(g.W - 36 < avail) avail = g.W - 36;
        int gap = avail / 32 + 6, cell = (avail - gap * 5) / 4;
        int bs = cell * 4 + gap * 5, bx = (g.W - bs) / 2, by = g.top + (g.bot - g.top - bs) / 2;
        uint32_t board = g.dark ? 0x3a3a3c : 0xd8dbe2, empty = g.dark ? 0x48484a : 0xe9ebf0;
        uint32_t age = get_ticks() - t0;                                       /* 90 ms to slide, 70 for the new one */
        if(sliding && age >= 16) sliding = 0;
        #define T48X(i) (bx + gap + (i) % 4 * (cell + gap))
        #define T48Y(i) (by + gap + (i) / 4 * (cell + gap))
        px_round(bx, by, bs, bs, 14, board, g.bg);
        for(int i = 0; i < 16; i++) px_round(T48X(i), T48Y(i), cell, cell, 10, empty, board);
        if(sliding && age < 9){
            int f = (int)age * 256 / 9; f = 512 * f / 256 - f * f / 256;       /* quick at first, then slower */
            for(int i = 0; i < 16; i++) if(from[i]){
                int x = T48X(i), y = T48Y(i);
                t48_tile(&g, x + (T48X(to[i]) - x) * f / 256, y + (T48Y(to[i]) - y) * f / 256, cell, 0, from[i], board);
            }
        } else for(int i = 0; i < 16; i++) if(t48[i])
            t48_tile(&g, T48X(i), T48Y(i), cell, sliding && i == pop ? -(cell / 2) * (16 - (int)age) / 8 : 0, t48[i], board);
        if(!sliding && show_win) gx_banner(&g, "You made 2048!", "Keep going, or N for a new game");
        else if(!sliding && over) gx_banner(&g, "No moves left", t48_un ? "U takes the last move back, N plays again" : "N plays again");
        gx_end();

        if(sliding){ kpoll_sleep_ms(8); pxui_poll(&in); }
        else pxui_wait(&in);
        int k = in.key, d = -1;
        if(k == KEY_RESIZE){ in.key = -1; continue; }
        if(gx_quit(k)) break;
        if(k == 'n' || k == 'N' || k == 'r' || k == 'R'){ t48_new(); won_seen = show_win = sliding = 0; continue; }
        if((k == 'u' || k == 'U' || k == 26 || k == 8) && t48_un){
            t48_un--; memcpy(t48, t48_u[t48_un].b, sizeof t48); t48_score = t48_u[t48_un].score; show_win = sliding = 0; continue;
        }
        if(in.pressed){ dragx = in.mx; dragy = in.my; }
        if(in.released && dragx >= 0){
            int dx = in.mx - dragx, dy = in.my - dragy;
            if(dx * dx + dy * dy > 900) d = (dx * dx > dy * dy) ? (dx < 0 ? 0 : 1) : (dy < 0 ? 2 : 3);
            dragx = -1;
        }
        if(d < 0) d = gx_dir(k);
        if(d < 0 || over) continue;
        show_win = 0;
        uint32_t got = 0;
        memcpy(from, t48, sizeof from);
        if(gk_2048(t48, d, to, &got)){
            if(t48_un == T48_UNDO){ memmove(t48_u, t48_u + 1, sizeof t48_u[0] * (T48_UNDO - 1)); t48_un--; }
            memcpy(t48_u[t48_un].b, from, sizeof from); t48_u[t48_un++].score = t48_score;
            t48_score += got; gk_best("2048", t48_score);
            pop = t48_spawn(); t0 = get_ticks(); sliding = 1;
            for(int i = 0; i < 16; i++) if(t48[i] >= 2048 && !won_seen){ won_seen = show_win = 1; }
            if(!gk_2048_can(t48)) gk_save();
        }
    }
    t48_keep(!gk_2048_can(t48));
    return 1;
}

/* ================================================================
   TETRIS
   ================================================================ */
#define TW 10
#define TH 20
static uint8_t tb[TH][TW];
static const uint32_t tcol[8] = { 0, 0x32ade6, 0xffcc00, 0xaf52de, 0x34c759, 0xff3b30, 0x007aff, 0xff9500 };
/* the seven pieces as 4 cells in a 4x4 box: I O T S Z J L */
static const uint8_t tshape[7][4][2] = {
    {{1,0},{1,1},{1,2},{1,3}}, {{0,1},{0,2},{1,1},{1,2}}, {{0,1},{1,0},{1,1},{1,2}},
    {{0,1},{0,2},{1,0},{1,1}}, {{0,0},{0,1},{1,1},{1,2}}, {{0,0},{1,0},{1,1},{1,2}}, {{0,2},{1,0},{1,1},{1,2}} };
typedef struct { int t, rot, r, c; } tpiece;
static void t_cells(const tpiece *p, int out[4][2]){
    int n = p->t == 0 ? 4 : 3;           /* I turns in 4x4, the others in 3x3 */
    for(int i = 0; i < 4; i++){
        int r = tshape[p->t][i][0], c = tshape[p->t][i][1];
        if(p->t == 1){ out[i][0] = r; out[i][1] = c; continue; }      /* O never turns */
        for(int k = 0; k < (p->rot & 3); k++){ int nr = c, nc = n - 1 - r; r = nr; c = nc; }
        out[i][0] = r; out[i][1] = c;
    }
}
static int t_fits(const tpiece *p){
    int cs[4][2]; t_cells(p, cs);
    for(int i = 0; i < 4; i++){
        int r = p->r + cs[i][0], c = p->c + cs[i][1];
        if(c < 0 || c >= TW || r >= TH) return 0;
        if(r >= 0 && tb[r][c]) return 0;
    }
    return 1;
}
static uint8_t t_bag[7]; static int t_bagn;
static int t_next_type(void){
    if(!t_bagn){ for(int i = 0; i < 7; i++) t_bag[i] = (uint8_t)i;
                 for(int i = 6; i > 0; i--){ int j = (int)(rn() % (uint32_t)(i + 1)); uint8_t x = t_bag[i]; t_bag[i] = t_bag[j]; t_bag[j] = x; }
                 t_bagn = 7; }
    return t_bag[--t_bagn];
}
static void t_block(gx_t *g, int x, int y, int s, uint32_t c, uint32_t bg){
    px_round(x + 1, y + 1, s - 2, s - 2, s / 5, c, bg);
    if(s >= 12) px_fill(x + s / 4, y + 3, s / 2, 2, gx_mix(c, 0xffffff, 90));
    (void)g;
}
int app_tetris_px(void){
    gx_t g; pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    if(!pxui_begin()) return 0;
    pxui_end();
    rs();
    uint32_t best = gk_get("tetris", 0);
newgame:
    memset(tb, 0, sizeof tb); t_bagn = 0;
    uint32_t score = 0; int lines = 0, level = 0, over = 0, paused = 0;
    int next[3] = { t_next_type(), t_next_type(), t_next_type() }, held = -1, swapped = 0;
    uint32_t flash = 0; int frow[4], nf = 0;             /* full rows light up before they go */
    tpiece cur = { t_next_type(), 0, -1, 3 };
    uint32_t last = get_ticks(); int dirty = 1;
    for(;;){
        if(dirty){
            dirty = 0;
            if(!gx_begin(&g, "Tetris", "Left/Right move   Up turns   Down a row   Space drops   C holds   P pause   Esc quits")) break;
            int cell = (g.bot - g.top) / TH; if(cell * TW + 200 > g.W - 36) cell = (g.W - 236) / TW;
            if(cell < 8) cell = 8;
            int bw = cell * TW, bh = cell * TH, side = 150;
            int bx = (g.W - bw - side - 20) / 2, by = g.top + (g.bot - g.top - bh) / 2;
            uint32_t well = g.dark ? 0x111113 : 0xe4e6ec;
            px_round(bx - 6, by - 6, bw + 12, bh + 12, 12, g.card, g.bg);
            px_fill(bx, by, bw, bh, well);
            for(int r = 0; r < TH; r++) for(int c = 0; c < TW; c++)
                if(tb[r][c]) t_block(&g, bx + c * cell, by + r * cell, cell, tcol[tb[r][c]], well);
            for(int i = 0; i < nf; i++) px_fill(bx, by + frow[i] * cell, bw, cell, g.tx);
            if(!over && !nf){
                tpiece gh = cur; while(t_fits(&gh)){ gh.r++; } gh.r--;
                int cs[4][2]; t_cells(&gh, cs);
                for(int i = 0; i < 4; i++){ int r = gh.r + cs[i][0], c = gh.c + cs[i][1];
                    if(r >= 0) px_round(bx + c * cell + 2, by + r * cell + 2, cell - 4, cell - 4, cell / 5, gx_mix(well, tcol[cur.t + 1], 70), well); }
                t_cells(&cur, cs);
                for(int i = 0; i < 4; i++){ int r = cur.r + cs[i][0], c = cur.c + cs[i][1];
                    if(r >= 0) t_block(&g, bx + c * cell, by + r * cell, cell, tcol[cur.t + 1], well); }
            }
            /* the side card */
            int sx = bx + bw + 20, sy = by - 6, sw = side, sh = bh + 12;
            px_round(sx, sy, sw, sh, 12, g.card, g.bg);
            int y = sy + 14;
            int small = sh < 420, u = small ? 11 : 15;
            px_text(sx + 16, y, "Next", g.fp, 0, g.mu, g.card, sw); y += px_text_h(g.fp, 0) + 6;
            for(int j = 0; j < (small ? 2 : 3); j++){
                tpiece p = { next[j], 0, 0, 0 }; int cs[4][2]; t_cells(&p, cs);
                for(int i = 0; i < 4; i++) t_block(&g, sx + 18 + cs[i][1] * u, y + (cs[i][0] - (next[j] == 0)) * u, u, j ? gx_mix(tcol[next[j] + 1], g.card, 90) : tcol[next[j] + 1], g.card);
                y += u * 2 + 8;
            }
            y += 4;
            px_text(sx + 16, y, "Hold", g.fp, 0, g.mu, g.card, sw); y += px_text_h(g.fp, 0) + 6;
            if(held >= 0){ tpiece p = { held, 0, 0, 0 }; int cs[4][2]; t_cells(&p, cs);
              for(int i = 0; i < 4; i++) t_block(&g, sx + 18 + cs[i][1] * u, y + (cs[i][0] - (held == 0)) * u, u, swapped ? g.card2 : tcol[held + 1], g.card); }
            else px_text(sx + 16, y, "press C", g.fp, 0, g.mu, g.card, sw);
            y += u * 2 + 12;
            const char *lab[4] = { "Score", "Lines", "Level", "Best" };
            uint32_t val[4] = { score, (uint32_t)lines, (uint32_t)level + 1, best };
            for(int i = 0; i < 4 && y + 24 < sy + sh; i++){
                char b[12]; gx_u2s(val[i], b);
                px_text(sx + 16, y + 3, lab[i], g.fp, 0, g.mu, g.card, sw);
                px_text(sx + sw - 16 - px_text_w(b, 18, 1), y, b, 18, 1, g.tx, g.card, sw - 20); y += px_text_h(18, 1) + 5;
            }
            if(over) gx_banner(&g, "Game over", score && score >= best ? "Your best score! N plays again" : "N plays again, Esc quits");
            else if(paused) gx_banner(&g, "Paused", "P carries on");
            gx_end();
        }
        appptr_shape(!over && !paused ? APPPTR_HIDDEN : APPPTR_ARROW);      /* v0.9.20.2 */
        pxui_poll(&in);
        int k = in.key;
        if(k == KEY_RESIZE){ dirty = 1; continue; }
        if(gx_quit(k)) break;
        if(k == 'n' || k == 'N' || (over && (k == '\n' || k == ' '))) goto newgame;
        if(k == 'p' || k == 'P'){ paused = !paused; dirty = 1; }
        if(nf){                                      /* the light is out: now they fall */
            if(get_ticks() - flash < 12){ kpoll_sleep_ms(10); continue; }
            for(int i = 0; i < nf; i++){ for(int rr = frow[i]; rr > 0; rr--) memcpy(tb[rr], tb[rr - 1], TW); memset(tb[0], 0, TW); }
            nf = 0; last = get_ticks(); dirty = 1;
            if(!t_fits(&cur)){ over = 1; gk_save(); }
            continue;
        }
        if(!over && !paused && !swapped && (k == 'c' || k == 'C')){
            int t = held; held = cur.t; swapped = 1; dirty = 1;
            if(t < 0){ t = next[0]; next[0] = next[1]; next[1] = next[2]; next[2] = t_next_type(); }
            cur.t = t; cur.rot = 0; cur.r = -1; cur.c = 3; last = get_ticks();
            if(!t_fits(&cur)){ over = 1; gk_save(); }
            continue;
        }
        if(!over && !paused && k >= 0){
            tpiece p = cur;
            if(k == KEY_LEFT || k == 'a'){ p.c--; if(t_fits(&p)) cur = p; }
            else if(k == KEY_RIGHT || k == 'd'){ p.c++; if(t_fits(&p)) cur = p; }
            else if(k == KEY_UP || k == 'w' || k == 'x'){
                p.rot++;
                static const int kick[5] = { 0, -1, 1, -2, 2 };
                for(int i = 0; i < 5; i++){ tpiece q = p; q.c += kick[i]; if(t_fits(&q)){ cur = q; break; } }
            }
            else if(k == KEY_DOWN || k == 's'){ p.r++; if(t_fits(&p)){ cur = p; score++; last = get_ticks(); } }
            else if(k == ' '){ while(t_fits(&p)){ cur = p; p.r++; score += 2; } last = 0; }
            dirty = 1;
        }
        static const uint32_t speed[11] = { 80, 65, 50, 40, 30, 22, 16, 12, 8, 6, 4 };  /* ticks of 10 ms a row */
        if(!over && !paused && get_ticks() - last >= speed[level > 10 ? 10 : level]){
            last = get_ticks();
            tpiece p = cur; p.r++;
            if(t_fits(&p)) cur = p;
            else {
                int cs[4][2]; t_cells(&cur, cs);
                for(int i = 0; i < 4; i++){ int r = cur.r + cs[i][0], c = cur.c + cs[i][1];
                    if(r < 0){ over = 1; continue; } tb[r][c] = (uint8_t)(cur.t + 1); }
                nf = 0;                              /* from the top down, so that each one falls right */
                for(int r = 0; r < TH && nf < 4; r++){ int full = 1; for(int c = 0; c < TW; c++) if(!tb[r][c]) full = 0; if(full) frow[nf++] = r; }
                static const uint32_t pts[5] = { 0, 100, 300, 500, 800 };
                score += pts[nf] * (uint32_t)(level + 1); lines += nf; level = lines / 10; flash = get_ticks();
                cur.t = next[0]; next[0] = next[1]; next[1] = next[2]; next[2] = t_next_type();
                cur.rot = 0; cur.r = -1; cur.c = 3; swapped = 0;
                if(!nf && !t_fits(&cur)) over = 1;
                if(gk_best("tetris", score)) best = score;
                if(over) gk_save();
            }
            dirty = 1;
        }
        if(!dirty) kpoll_sleep_ms(10);
    }
    gk_save();
    return 1;
}

/* ================================================================
   SNAKE
   ================================================================ */
#define SN_MAX 1200
int app_snake_px(void){
    gx_t g; pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    if(!pxui_begin()) return 0;
    pxui_end();
    rs();
    static int16_t sx[SN_MAX], sy[SN_MAX];
    static const char *const sp[3] = { "Slow", "Normal", "Fast" }, *const wl[2] = { "Walls", "No walls" };
    static const char *const key[2][3] = { { "snake-s", "snake", "snake-f" }, { "snake-so", "snake-o", "snake-fo" } };
    int speed = (int)gk_get("snakespeed", 1) % 3, open = (int)gk_get("snakeopen", 0) & 1, lmx = -1, lmy = -1;
newgame:;
    uint32_t best = gk_get(key[open][speed], 0);
    int gx = -1, gy = 0, eaten = 0, paused = 0; uint32_t gold = 0, pt = 0;      /* the golden one stays 6 seconds */
    int cols = 0, rows = 0, len = 3, dir = 1, ndir = 1, fx = 0, fy = 0, over = 0, started = 0;
    uint32_t score = 0, last = get_ticks(); int dirty = 1;
    for(;;){
        if(dirty){
            dirty = 0;
            if(!gx_begin(&g, "Snake", "Arrows steer   P pause   Every fifth apple brings a golden one   N new game   Esc quits")) break;
            int cell = 22;
            int c2 = (g.W - 40) / cell, r2 = (g.bot - g.top - 8) / cell;
            if(c2 > 40) c2 = 40;
            if(r2 > 28) r2 = 28;
            if(c2 < 10) c2 = 10;
            if(r2 < 8) r2 = 8;
            if(!cols){   /* first frame: the field's size, the snake, an apple */
                cols = c2; rows = r2;
                for(int i = 0; i < len; i++){ sx[i] = (int16_t)(cols / 2 - i); sy[i] = (int16_t)(rows / 2); }
                do{ fx = (int)(rn() % (uint32_t)cols); fy = (int)(rn() % (uint32_t)rows); }while(fy == rows / 2);
            }
            gx_chipn(&g, "Best", best);
            gx_chipn(&g, "Score", score);
            int fw = cols * cell, fh = rows * cell;
            int ox = (g.W - fw) / 2, oy = g.top + (g.bot - g.top - fh) / 2;
            uint32_t field = g.dark ? 0x1f2a22 : 0xe3f1e6, f2 = g.dark ? 0x233026 : 0xd9ecdd;
            px_round(ox - 8, oy - 8, fw + 16, fh + 16, 14, g.card, g.bg);
            px_fill(ox, oy, fw, fh, field);
            for(int r = 0; r < rows; r++) for(int c = (r & 1); c < cols; c += 2) px_fill(ox + c * cell, oy + r * cell, cell, cell, f2);
            uint32_t bgc = field;
            px_round(ox + fx * cell + 3, oy + fy * cell + 3, cell - 6, cell - 6, (cell - 6) / 2, 0xff3b30, bgc);
            px_fill(ox + fx * cell + cell / 2, oy + fy * cell + 1, 2, 4, 0x34c759);
            if(gx >= 0){
                px_round(ox + gx * cell + 1, oy + gy * cell + 1, cell - 2, cell - 2, (cell - 2) / 2, 0xffcc00, bgc);
                px_round(ox + gx * cell + 6, oy + gy * cell + 5, 5, 5, 2, 0xfff3c4, 0xffcc00);
            }
            for(int i = len - 1; i >= 0; i--){
                uint32_t c = gx_mix(0x34c759, 0x248a3d, i * 200 / (len + 1));
                int x = ox + sx[i] * cell, y = oy + sy[i] * cell;
                px_round(x + 1, y + 1, cell - 2, cell - 2, i ? 6 : 8, c, bgc);
                if(!i){   /* eyes */
                    int ex = dir == 0 ? 5 : dir == 1 ? cell - 9 : cell / 2 - 5, ey = dir == 2 ? 5 : dir == 3 ? cell - 9 : cell / 2 - 5;
                    int dx = (dir >= 2) ? 8 : 0, dy = (dir < 2) ? 8 : 0;
                    px_round(x + ex, y + ey, 4, 4, 2, 0xffffff, c); px_round(x + ex + dx, y + ey + dy, 4, 4, 2, 0xffffff, c);
                }
            }
            if(over) gx_banner(&g, "Game over", score && score >= best ? "Your best score! N or Enter plays again" : "N or Enter plays again");
            else if(paused) gx_banner(&g, "Paused", "P carries on");
            else if(!started) gx_banner(&g, "Snake", "Press an arrow to start");
            if(!started || over){                    /* the choices, above the field */
                int s0 = speed, o0 = open, tx = 100, tw = 0;
                for(int i = 0; i < 3; i++) tw += px_text_w(sp[i], g.fp, 1) + 28;
                if(tx + tw * 2 + 40 < g.chip_x){
                    int ch = gx_tabs(&g, tx, 6, sp, 3, &speed, &in) | gx_tabs(&g, tx + tw + 20, 6, wl, 2, &open, &in);
                    if(ch && (s0 != speed || o0 != open)){
                        gk_put("snakespeed", (uint32_t)speed); gk_put("snakeopen", (uint32_t)open); gk_save();
                        gx_end(); memset(&in, 0, sizeof in); in.key = -1; goto newgame;
                    }
                }
            }
            gx_end();
        }
        appptr_shape(started && !over && !paused ? APPPTR_HIDDEN : APPPTR_ARROW);      /* v0.9.20.2 */
        pxui_poll(&in);
        int k = in.key;
        if(k == KEY_RESIZE){ dirty = 1; continue; }
        if(gx_quit(k)) break;
        if(k == 'n' || k == 'N' || (over && (k == '\n' || k == ' '))) goto newgame;
        if((k == 'p' || k == 'P' || k == ' ') && started && !over){
            paused = !paused; dirty = 1;
            if(paused) pt = get_ticks(); else { last = get_ticks(); gold += last - pt; }
        }
        if((!started || over) && (in.pressed || in.released || in.mx != lmx || in.my != lmy)){ lmx = in.mx; lmy = in.my; dirty = 1; }      /* the choices light up */
        int d = gx_dir(k);
        if(d >= 0 && !over && !paused){
            if(!((d ^ dir) == 1 && (d >> 1) == (dir >> 1))) ndir = d;   /* not straight back */
            started = 1;
        }
        uint32_t step = (len < 20 ? 12 : len < 40 ? 10 : 8) + (speed == 0 ? 6 : speed == 2 ? (uint32_t)-4 : 0);
        if(started && !over && !paused && get_ticks() - last >= step){
            last = get_ticks(); dir = ndir;
            int nx = sx[0] + (dir == 0 ? -1 : dir == 1 ? 1 : 0), ny = sy[0] + (dir == 2 ? -1 : dir == 3 ? 1 : 0);
            if(open){ nx = (nx + cols) % cols; ny = (ny + rows) % rows; }       /* out here, in there */
            int eat = nx == fx && ny == fy;
            if(gx >= 0 && nx == gx && ny == gy){ gx = -1; score += 50; if(gk_best(key[open][speed], score)) best = score; }
            if(gx >= 0 && get_ticks() - gold > 600) gx = -1;
            if(nx < 0 || ny < 0 || nx >= cols || ny >= rows) over = 1;
            for(int i = 0; i < len - (eat ? 0 : 1) && !over; i++) if(sx[i] == nx && sy[i] == ny) over = 1;
            if(!over){
                if(eat && len < SN_MAX) len++;
                for(int i = len - 1; i > 0; i--){ sx[i] = sx[i - 1]; sy[i] = sy[i - 1]; }
                sx[0] = (int16_t)nx; sy[0] = (int16_t)ny;
                if(eat){
                    score += 10; eaten++; if(gk_best(key[open][speed], score)) best = score;
                    for(int tries = 0; tries < 2000; tries++){
                        fx = (int)(rn() % (uint32_t)cols); fy = (int)(rn() % (uint32_t)rows);
                        int on = 0; for(int i = 0; i < len; i++) if(sx[i] == fx && sy[i] == fy) on = 1;
                        if(!on) break;
                    }
                    if(eaten % 5 == 0) for(int tries = 0; tries < 200; tries++){
                        gx = (int)(rn() % (uint32_t)cols); gy = (int)(rn() % (uint32_t)rows); gold = get_ticks();
                        int on = gx == fx && gy == fy; for(int i = 0; i < len; i++) if(sx[i] == gx && sy[i] == gy) on = 1;
                        if(!on) break;
                        gx = -1;
                    }
                }
            }
            if(over) gk_save();
            dirty = 1;
        }
        if(d >= 0) dirty = 1;
        if(!dirty) kpoll_sleep_ms(10);
    }
    gk_save();
    return 1;
}

/* ================================================================
   MEMORY -- the app icons as cards
   ================================================================ */
int app_memory_px(void){
    static const char *const icn[18] = { "music", "images", "calc", "files", "discord", "clock", "settings", "code", "snake",
                                          "camera", "calendar", "python", "trash", "tetris", "applib", "stopwatch", "mines", "todo" };
    static const char *const szn[3] = { "4 x 4", "6 x 4", "6 x 6" }, *const key[3] = { "memory", "memory64", "memory66" };
    static const int szc[3] = { 4, 6, 6 }, szr[3] = { 4, 4, 6 };
    gx_t g; pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    if(!pxui_begin()) return 0;
    pxui_end();
    rs();
    int size = (int)gk_get("memorysize", 0) % 3;
newgame:;
    int C = szc[size], R = szr[size], N = C * R, pic[18], record = 0;
    uint32_t best = gk_get(key[size], 0);
    int card[36], up[36], done[36];
    for(int i = 0; i < 18; i++) pic[i] = i;                 /* not the same pictures every time */
    for(int i = 17; i > 0; i--){ int j = (int)(rn() % (uint32_t)(i + 1)); int t = pic[i]; pic[i] = pic[j]; pic[j] = t; }
    for(int i = 0; i < N; i++){ card[i] = pic[i / 2]; up[i] = done[i] = 0; }
    for(int i = N - 1; i > 0; i--){ int j = (int)(rn() % (uint32_t)(i + 1)); int t = card[i]; card[i] = card[j]; card[j] = t; }
    int first = -1, second = -1, sel = 0, moves = 0, pairs = 0; uint32_t shown_t = 0;
    for(;;){
        if(!gx_begin(&g, "Memory", "Click two cards to find the pairs   Arrows + Enter work too   N new game   Esc quits")) break;
        gx_chipn(&g, "Best", best);
        gx_chipn(&g, "Moves", (uint32_t)moves);
        { int s0 = size; if(g.chip_x > 420 && gx_tabs(&g, 120, 6, szn, 3, &size, &in) && size != s0){
            gk_put("memorysize", (uint32_t)size); gk_save(); gx_end(); memset(&in, 0, sizeof in); in.key = -1; goto newgame; } }
        int gap = C == 4 ? 12 : 8, cs = (g.bot - g.top - gap * (R - 1)) / R, cw = (g.W - 36 - gap * (C - 1)) / C;
        if(cw < cs) cs = cw;
        int bx = (g.W - (cs * C + gap * (C - 1))) / 2, by = g.top + (g.bot - g.top - (cs * R + gap * (R - 1))) / 2;
        int clicked = -1;
        for(int i = 0; i < N; i++){
            int x = bx + (i % C) * (cs + gap), y = by + (i / C) * (cs + gap);
            prect_t r = { x, y, cs, cs };
            int ov = pxui_hit(r, &in);
            if(ov && in.released) clicked = i;
            if(done[i]){ px_round(x, y, cs, cs, 14, gx_mix(g.card, g.bg, 128), g.bg);
                         int is = px_icon_size(cs * 6 / 10); px_icon(x + (cs - is) / 2, y + (cs - is) / 2, wm_icon_find(icn[card[i]]), is, gx_mix(g.card, g.bg, 128)); continue; }
            if(up[i]){
                px_round(x, y, cs, cs, 14, g.card, g.bg);
                int ic = wm_icon_find(icn[card[i]]);
                int is = px_icon_size(cs * 7 / 10);
                if(ic >= 0) px_icon(x + (cs - is) / 2, y + (cs - is) / 2, ic, is, g.card);
            } else {
                uint32_t c = ov ? gx_mix(g.acc, 0xffffff, 40) : g.acc;
                px_round(x, y, cs, cs, 14, c, g.bg);
                px_round(x + cs / 2 - cs / 8, y + cs / 2 - cs / 8, cs / 4, cs / 4, cs / 8, gx_mix(c, 0xffffff, 70), c);
            }
            if(i == sel && !in.in) px_round(x - 3, y + cs + 2, cs + 6, 3, 1, g.acc, g.bg);
        }
        if(pairs == N / 2){ char b[60]; strcpy(b, "in "); char m[12]; gx_u2s((uint32_t)moves, m); strcat(b, m); strcat(b, record ? " moves, your best! N plays again" : " moves. N plays again");
                        gx_banner(&g, "All pairs found!", b); }
        gx_end();

        if(second >= 0){   /* two shown that don't match: a moment, then turn back */
            if(get_ticks() - shown_t < 70u){ kpoll_sleep_ms(20); pxui_poll(&in); if(gx_quit(in.key)) break; continue; }
            up[first] = up[second] = 0; first = second = -1; in.key = -1; continue;
        }
        pxui_wait(&in);
        int k = in.key;
        if(k == KEY_RESIZE) continue;
        if(gx_quit(k)) break;
        if(k == 'n' || k == 'N') goto newgame;
        int d = gx_dir(k);
        if(d == 0 && sel % C) sel--; else if(d == 1 && sel % C < C - 1) sel++;
        else if(d == 2 && sel >= C) sel -= C; else if(d == 3 && sel < N - C) sel += C;
        if(k == '\n' || k == '\r' || k == ' ') clicked = sel;
        if(clicked >= 0 && !done[clicked] && !up[clicked] && pairs < N / 2){
            sel = clicked; up[clicked] = 1;
            if(first < 0) first = clicked;
            else {
                moves++;
                if(card[first] == card[clicked]){ done[first] = done[clicked] = 1; first = -1; pairs++;
                    if(pairs == N / 2 && gk_least(key[size], (uint32_t)moves)){ best = (uint32_t)moves; record = 1; gk_save(); } }
                else { second = clicked; shown_t = get_ticks(); }
            }
        }
    }
    return 1;
}

/* ================================================================
   TIC-TAC-TOE -- you are X, the computer never loses on Hard;
   who begins changes every game
   ================================================================ */
static int ttt_win(const int b[9]){
    static const int L[8][3] = {{0,1,2},{3,4,5},{6,7,8},{0,3,6},{1,4,7},{2,5,8},{0,4,8},{2,4,6}};
    for(int i = 0; i < 8; i++) if(b[L[i][0]] && b[L[i][0]] == b[L[i][1]] && b[L[i][1]] == b[L[i][2]]) return b[L[i][0]];
    for(int i = 0; i < 9; i++) if(!b[i]) return 0;
    return 3;
}
static int ttt_mm(int b[9], int who, int depth){       /* score for O (2) */
    int w = ttt_win(b);
    if(w == 2) return 10 - depth;
    if(w == 1) return depth - 10;
    if(w == 3) return 0;
    int best = who == 2 ? -100 : 100;
    for(int i = 0; i < 9; i++) if(!b[i]){
        b[i] = who; int s = ttt_mm(b, 3 - who, depth + 1); b[i] = 0;
        if(who == 2 ? s > best : s < best) best = s;
    }
    return best;
}
int app_tictactoe_px(void){
    gx_t g; pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    if(!pxui_begin()) return 0;
    pxui_end();
    rs();
    static const char *const lvn[4] = { "Easy", "Normal", "Hard", "Two players" };
    uint32_t won[2][3] = { { gk_get("ttt-you", 0), gk_get("ttt-pc", 0), gk_get("ttt-draws", 0) }, { 0, 0, 0 } };   /* X, O, draws; two players */
    int lv = (int)gk_get("tttlevel", 1) & 3, start = 1;
newgame:;
    int b[9] = {0}, sel = 4, res = 0, who = start, two = lv == 3;
    uint32_t *w = won[two];
    if(!two && who == 2){ { static const int open[5] = { 0, 2, 4, 6, 8 }; b[open[rn() % 5]] = 2; } who = 1; }
    for(;;){
        if(!gx_begin(&g, "Tic-Tac-Toe", "Click a square, or use the arrows and Enter   N new game   Esc quits")) break;
        gx_chipn(&g, "Draws", w[2]);
        gx_chipn(&g, two ? "O" : "Computer", w[1]);
        gx_chipn(&g, two ? "X" : "You", w[0]);
        int avail = g.bot - g.top - 50; if(g.W - 36 < avail) avail = g.W - 36;
        int cs = avail / 3, bx = (g.W - cs * 3) / 2, by = g.top + 40 + (g.bot - g.top - 40 - cs * 3) / 2;
        { int l0 = lv; if(gx_tabs(&g, 18, g.top - 6, lvn, 4, &lv, &in) && lv != l0){
            gk_put("tttlevel", (uint32_t)lv); start = 1; gx_end(); memset(&in, 0, sizeof in); in.key = -1; goto newgame; } }
        if(two && !res) px_text(18, by, who == 1 ? "X to play" : "O to play", g.fp + 2, 1, who == 1 ? g.acc : 0xff9f0a, g.bg, bx - 30);
        px_round(bx - 8, by - 8, cs * 3 + 16, cs * 3 + 16, 16, g.card, g.bg);
        int clicked = -1;
        for(int i = 0; i < 9; i++){
            int x = bx + (i % 3) * cs, y = by + (i / 3) * cs;
            prect_t r = { x, y, cs, cs };
            int ov = pxui_hit(r, &in);
            if(ov && in.released) clicked = i;
            /* v0.9.19.3: the squares a shade off the board, or no grid shows */
            uint32_t c = (ov && !b[i] && !res) || (i == sel && !in.in && !res) ? gx_mix(g.card2, g.tx, 40) : g.card2;
            px_round(x + 4, y + 4, cs - 8, cs - 8, 12, c, g.card);
            int m = cs / 4;
            if(b[i] == 1){
                px_line(x + m, y + m, x + cs - m, y + cs - m, cs / 14 + 2, g.acc, c);
                px_line(x + cs - m, y + m, x + m, y + cs - m, cs / 14 + 2, g.acc, c);
            } else if(b[i] == 2){
                int t = cs / 14 + 2;
                px_round(x + m, y + m, cs - 2 * m, cs - 2 * m, (cs - 2 * m) / 2, 0xff9f0a, c);
                px_round(x + m + t, y + m + t, cs - 2 * m - 2 * t, cs - 2 * m - 2 * t, (cs - 2 * m - 2 * t) / 2, c, 0xff9f0a);
            }
        }
        if(res) gx_banner(&g, res == 3 ? "A draw" : two ? (res == 1 ? "X wins!" : "O wins!") : res == 1 ? "You win!" : "The computer wins", "N or Enter plays again");
        gx_end();
        pxui_wait(&in);
        int k = in.key;
        if(k == KEY_RESIZE) continue;
        if(gx_quit(k)) break;
        if(k == 'n' || k == 'N' || (res && (k == '\n' || k == ' ' || in.released))){ if(res) start = 3 - start; memset(&in, 0, sizeof in); in.key = -1; goto newgame; }
        int d = gx_dir(k);
        if(d == 0 && sel % 3) sel--; else if(d == 1 && sel % 3 < 2) sel++;
        else if(d == 2 && sel >= 3) sel -= 3; else if(d == 3 && sel < 6) sel += 3;
        if(k == '\n' || k == '\r' || k == ' ') clicked = sel;
        if(res || clicked < 0 || b[clicked]) continue;
        b[clicked] = two ? who : 1; sel = clicked;
        if(two) who = 3 - who;
        res = ttt_win(b);
        if(!res && !two){
            int mv = -1, bs = -100;
            if(lv < 2 && rn() % (lv ? 5 : 2) == 0){ do mv = (int)(rn() % 9); while(b[mv]); }
            else for(int i = 0; i < 9; i++) if(!b[i]){
                b[i] = 2; int s = ttt_mm(b, 1, 0); b[i] = 0;
                if(s > bs || (s == bs && rn() % 2)){ bs = s; mv = i; }
            }
            if(mv >= 0) b[mv] = 2;
            res = ttt_win(b);
        }
        if(res){
            w[res - 1]++;
            if(!two){ gk_put("ttt-you", w[0]); gk_put("ttt-pc", w[1]); gk_put("ttt-draws", w[2]); }
            gk_save();
        }
    }
    gk_save();
    return 1;
}

/* ================================================================
   BREAKOUT and PONG -- a ball in fixed point (1/256 px)
   ================================================================ */
int app_breakout_px(void){
    static const uint32_t rowc[6] = { 0xff3b30, 0xff9500, 0xffcc00, 0x34c759, 0x32ade6, 0x5e5ce6 };
    /* a wall a level, a row in each number, the left brick in bit 9; then they come back, faster */
    static const uint16_t wall[6][6] = {
        { 0x3ff, 0x3ff, 0x3ff, 0x3ff, 0x3ff, 0x3ff }, { 0x030, 0x078, 0x0fc, 0x1fe, 0x3ff, 0x3ff },
        { 0x333, 0x333, 0x0cc, 0x0cc, 0x333, 0x333 }, { 0x3ff, 0x201, 0x2fd, 0x2fd, 0x201, 0x3ff },
        { 0x2aa, 0x155, 0x2aa, 0x155, 0x2aa, 0x155 }, { 0x387, 0x3cf, 0x1fe, 0x1fe, 0x3cf, 0x387 } };
    enum { WIDE, SLOW, MORE, LIFE, KINDS };
    static const uint32_t dropc[KINDS] = { 0x0a84ff, 0x30d158, 0xff9f0a, 0xff375f };
    static const char *const dropn[KINDS] = { "W", "S", "3", "+" };
    gx_t g; pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    if(!pxui_begin()) return 0;
    pxui_end();
    rs();
    held_t hk; memset(&hk, 0, sizeof hk); kbd_raw_start();
    int lmx = -1, fw = 0, fh = 0, px = 0;     /* px: paddle centre, in the field */
newgame:;
    uint32_t best = gk_get("breakout", 0), score = 0;
    int level = 1, lives = 3, over = 0;
nextlevel:;
    uint8_t br[6][10]; int left = 0, serve = 1, paused = 0;
    for(int r = 0; r < 6; r++) for(int c = 0; c < 10; c++){ br[r][c] = wall[(level - 1) % 6][r] >> (9 - c) & 1; left += br[r][c]; }
    struct { int on, x, y, vx, vy; } ball[3]; memset(ball, 0, sizeof ball); ball[0].on = 1;     /* 1/256 px */
    struct { int on, kind, x, y; } drop[4]; memset(drop, 0, sizeof drop);
    uint32_t last = get_ticks(), kt = last, wide = 0, slow = 0;       /* wide, slow: until when; 0 not */
    for(;;){
        if(!gx_begin(&g, "Breakout", "Mouse or Left/Right moves the paddle   Space serves   P pause   N new game   Esc quits")) break;
        gx_chipn(&g, "Best", best);
        gx_chipn(&g, "Lives", (uint32_t)lives);
        gx_chipn(&g, "Level", (uint32_t)level);
        gx_chipn(&g, "Score", score);
        uint32_t now = get_ticks();
        if(paused){ if(wide) wide += now - last; if(slow) slow += now - last; last = now; }      /* time stands still */
        if(wide && (int32_t)(now - wide) >= 0) wide = 0;
        if(slow && (int32_t)(now - slow) >= 0) slow = 0;
        int nfw = g.W - 60; if(nfw > 720) nfw = 720;
        int nfh = g.bot - g.top - 10; if(nfh > 560) nfh = 560;
        if(nfw != fw || nfh != fh){ fw = nfw; fh = nfh; px = fw / 2; serve = 1; }
        int ox = (g.W - fw) / 2, oy = g.top + (g.bot - g.top - fh) / 2;
        int pw = wide ? fw / 5 : fw / 7, ph = 10, py = fh - 28, r = 7;
        int bw = (fw - 20 - 9 * 6) / 10, bh = 18;
        uint32_t field = g.dark ? 0x111113 : 0xe9ebf0;
        px_round(ox - 6, oy - 6, fw + 12, fh + 12, 14, g.card, g.bg);
        px_fill(ox, oy, fw, fh, field);
        for(int rr = 0; rr < 6; rr++) for(int c = 0; c < 10; c++) if(br[rr][c])
            px_round(ox + 10 + c * (bw + 6), oy + 40 + rr * (bh + 6), bw, bh, 5, rowc[rr], field);
        if(serve){
            memset(ball, 0, sizeof ball); ball[0].on = 1; ball[0].x = px << 8; ball[0].y = (py - r - 1) << 8;
        }
        for(int i = 0; i < 4; i++) if(drop[i].on){
            int x = ox + drop[i].x - 13, y = oy + (drop[i].y >> 8) - 9; uint32_t c = dropc[drop[i].kind];
            px_round(x, y, 26, 18, 9, c, field);
            px_text(x + (26 - px_text_w(dropn[drop[i].kind], 13, 1)) / 2, y + (18 - px_text_h(13, 1)) / 2, dropn[drop[i].kind], 13, 1, 0xffffff, c, 26);
        }
        px_round(ox + px - pw / 2, oy + py, pw, ph, 5, g.acc, field);
        for(int i = 0; i < 3; i++) if(ball[i].on) px_round(ox + (ball[i].x >> 8) - r, oy + (ball[i].y >> 8) - r, r * 2, r * 2, r, slow ? 0x30d158 : g.tx, field);
        if(over) gx_banner(&g, "Game over", score && score >= best ? "Your best score! N plays again" : "N plays again");
        else if(paused) gx_banner(&g, "Paused", "P carries on");
        else if(serve){ char t[20] = "Level "; gx_u2s((uint32_t)level, t + 6); gx_banner(&g, t, "Space or a click serves"); }
        gx_end();

        appptr_shape(!over && !paused ? APPPTR_HIDDEN : APPPTR_ARROW);      /* v0.9.20.2 */
        pxui_poll(&in);
        int k = in.key;
        if(k == KEY_RESIZE) continue;
        if(gx_quit(k)) break;
        if(k == 'n' || k == 'N') goto newgame;
        if((k == 'p' || k == 'P') && !over){ paused = !paused; last = get_ticks(); }
        held_read(&hk);
        int kst = (int)(get_ticks() - kt); kt += (uint32_t)kst; if(kst > 5) kst = 5;
        if(paused || over){ kpoll_sleep_ms(30); continue; }
        if(in.in && in.mx >= ox && in.mx < ox + fw && in.mx != lmx){ px = in.mx - ox; lmx = in.mx; }
        if(hk.seen) px += kst * 6 * ((hk.down[HK_RIGHT] | hk.down[HK_D]) - (hk.down[HK_LEFT] | hk.down[HK_A]));
        else if(k == KEY_LEFT || k == 'a') px -= 28;
        else if(k == KEY_RIGHT || k == 'd') px += 28;
        if(px < pw / 2) px = pw / 2;
        if(px > fw - pw / 2) px = fw - pw / 2;
        int sp = 256 + (level - 1) * 14; if(sp > 400) sp = 400;            /* a little faster every level */
        if(serve && (k == ' ' || in.released)){
            serve = 0; ball[0].vx = (rn() % 2 ? 3 : -3) * sp; ball[0].vy = -4 * sp; last = get_ticks();
        }
        if(!serve){
            now = get_ticks(); int steps = (int)(now - last); if(steps > 5) steps = 5;
            last = now;
            for(int s = 0; s < steps * 2 && !serve && left; s++){
                for(int i = 0; i < 4; i++) if(drop[i].on && !(s & 1)){
                    drop[i].y += 640;
                    int y = drop[i].y >> 8;
                    if(y > fh) drop[i].on = 0;
                    else if(y + 9 >= py && y - 9 <= py + ph && drop[i].x >= px - pw / 2 - 13 && drop[i].x <= px + pw / 2 + 13){
                        drop[i].on = 0; score += 50;
                        if(drop[i].kind == WIDE) wide = (now + 1500) | 1;
                        else if(drop[i].kind == SLOW) slow = (now + 1000) | 1;
                        else if(drop[i].kind == LIFE){ if(lives < 9) lives++; }
                        else {
                            int o = 0; while(o < 2 && !ball[o].on) o++;
                            for(int b = 0, d = -1; b < 3; b++) if(!ball[b].on){ ball[b] = ball[o]; ball[b].vx = ball[o].vx + d * 2 * 256; d = 1; if(!ball[b].vx) ball[b].vx = 128; }
                        }
                    }
                }
                int alive = 0;
                for(int b = 0; b < 3; b++) if(ball[b].on){
                    ball[b].x += ball[b].vx / (slow ? 3 : 2); ball[b].y += ball[b].vy / (slow ? 3 : 2);
                    int x = ball[b].x >> 8, y = ball[b].y >> 8;
                    if(x < r){ ball[b].x = r << 8; if(ball[b].vx < 0) ball[b].vx = -ball[b].vx; }
                    if(x > fw - r){ ball[b].x = (fw - r) << 8; if(ball[b].vx > 0) ball[b].vx = -ball[b].vx; }
                    if(y < r){ ball[b].y = r << 8; if(ball[b].vy < 0) ball[b].vy = -ball[b].vy; }
                    if(ball[b].vy > 0 && y + r >= py && y + r <= py + ph + 6 && x >= px - pw / 2 - r && x <= px + pw / 2 + r){
                        ball[b].vx = (x - px) * 256 / (pw / 2 + 1) * 5 * sp / 256;
                        if(ball[b].vx > 5 * sp) ball[b].vx = 5 * sp;
                        if(ball[b].vx < -5 * sp) ball[b].vx = -5 * sp;
                        ball[b].vy = -4 * sp; ball[b].y = (py - r) << 8;
                    }
                    if(y > fh){ ball[b].on = 0; continue; }
                    alive++;
                    for(int rr = 0; rr < 6; rr++) for(int c = 0; c < 10; c++) if(br[rr][c]){
                        int qx = 10 + c * (bw + 6), qy = 40 + rr * (bh + 6);
                        if(x + r > qx && x - r < qx + bw && y + r > qy && y - r < qy + bh){
                            /* from the side it turns sideways, or it would eat its way through a row */
                            int sx = x < qx ? qx - x : x > qx + bw ? x - qx - bw : 0, sy = y < qy ? qy - y : y > qy + bh ? y - qy - bh : 0;
                            if(sx > sy) ball[b].vx = x < qx ? -(ball[b].vx < 0 ? -ball[b].vx : ball[b].vx) : (ball[b].vx < 0 ? -ball[b].vx : ball[b].vx);
                            else ball[b].vy = -ball[b].vy;
                            br[rr][c] = 0; left--; score += (uint32_t)(6 - rr) * 10;
                            if(rn() % 9 == 0) for(int i = 0; i < 4; i++) if(!drop[i].on){
                                drop[i].on = 1; drop[i].x = qx + bw / 2; drop[i].y = (qy + bh) << 8;
                                drop[i].kind = rn() % 7 == 0 ? LIFE : (int)(rn() % 3);
                                break;
                            }
                            rr = 6; break;
                        }
                    }
                }
                if(gk_best("breakout", score)) best = score;
                if(!alive && left){
                    lives--; serve = 1; wide = slow = 0; memset(drop, 0, sizeof drop);
                    if(!lives){ over = 1; gk_save(); }
                }
            }
            if(!left){ level++; score += 100; gk_best("breakout", score); if(score > best) best = score; gk_save(); goto nextlevel; }
        }
        kpoll_sleep_ms(14);
    }
    kbd_raw_stop();
    gk_save();
    return 1;
}

int app_pong_px(void){
    gx_t g; pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    if(!pxui_begin()) return 0;
    pxui_end();
    rs();
    static const char *const lvn[4] = { "Easy", "Normal", "Hard", "Two players" };
    static const char *const key[3] = { "pong-easy", "pong", "pong-hard" };
    held_t hk; memset(&hk, 0, sizeof hk); kbd_raw_start();
    int lv = (int)gk_get("ponglevel", 1) & 3, lmy = -1, counted = 0, paused = 0;
newgame:;
    int two = lv == 3; uint32_t kt = get_ticks(); counted = paused = 0;
    int me = 0, cpu = 0, serve = 1, fw = 0, fh = 0, py = 0, cy = 0;
    int bx = 0, by = 0, vx = 0, vy = 0;
    uint32_t last = get_ticks();
    for(;;){
        if(!gx_begin(&g, "Pong", two ? "Left: W and S   Right: Up and Down   First to 7   Space serves   P pause   Esc quits"
                                  : "Mouse or Up/Down moves your paddle   First to 7   Space serves   P pause   Esc quits")) break;
        if(!two) gx_chipn(&g, "Won", gk_get(key[lv], 0));
        gx_chipn(&g, two ? "Right" : "Computer", (uint32_t)cpu);
        gx_chipn(&g, two ? "Left" : "You", (uint32_t)me);
        int nfw = g.W - 60; if(nfw > 800) nfw = 800;
        int nfh = g.bot - g.top - 10; if(nfh > 520) nfh = 520;
        if(nfw != fw || nfh != fh){ fw = nfw; fh = nfh; py = cy = fh / 2; serve = 1; }
        int ox = (g.W - fw) / 2, oy = g.top + (g.bot - g.top - fh) / 2;
        int ph = fh / 5, pw = 10, r = 7;
        uint32_t field = g.dark ? 0x111113 : 0xe9ebf0;
        px_round(ox - 6, oy - 6, fw + 12, fh + 12, 14, g.card, g.bg);
        px_fill(ox, oy, fw, fh, field);
        for(int y = 8; y < fh - 8; y += 24) px_fill(ox + fw / 2 - 2, oy + y, 4, 12, g.card2);
        { char b[4]; gx_u2s((uint32_t)me, b); px_text(ox + fw / 2 - 60, oy + 16, b, 48, 1, g.card2, field, 60);
          gx_u2s((uint32_t)cpu, b); px_text(ox + fw / 2 + 36, oy + 16, b, 48, 1, g.card2, field, 60); }
        if(serve){ bx = (fw / 2) << 8; by = (fh / 2) << 8; }
        px_round(ox + 16, oy + py - ph / 2, pw, ph, 5, g.acc, field);
        px_round(ox + fw - 16 - pw, oy + cy - ph / 2, pw, ph, 5, 0xff9f0a, field);
        px_round(ox + (bx >> 8) - r, oy + (by >> 8) - r, r * 2, r * 2, r, g.tx, field);
        int over = me >= 7 || cpu >= 7;
        if(over && !counted){ counted = 1; if(!two && me >= 7) gk_put(key[lv], gk_get(key[lv], 0) + 1); gk_save(); }
        if(serve || over || paused){                       /* against whom: above the field */
            int l0 = lv, tw = 8; for(int i = 0; i < 4; i++) tw += px_text_w(lvn[i], g.fp, 1) + 28;
            if(100 + tw < g.chip_x && gx_tabs(&g, 90, 6, lvn, 4, &lv, &in) && lv != l0){
                gk_put("ponglevel", (uint32_t)lv); gk_save(); gx_end(); memset(&in, 0, sizeof in); in.key = -1; goto newgame; }
        }
        if(over) gx_banner(&g, two ? (me >= 7 ? "Left wins!" : "Right wins!") : me >= 7 ? "You win!" : "The computer wins", "N plays again");
        else if(paused) gx_banner(&g, "Paused", "P carries on");
        else if(serve) gx_banner(&g, "Pong", "Space or a click serves");
        gx_end();

        appptr_shape(!over && !serve && !paused ? APPPTR_HIDDEN : APPPTR_ARROW);      /* v0.9.20.2 */
        pxui_poll(&in);
        int k = in.key;
        if(k == KEY_RESIZE) continue;
        if(gx_quit(k)) break;
        if(k == 'n' || k == 'N') goto newgame;
        if((k == 'p' || k == 'P') && !over && !serve){ paused = !paused; last = get_ticks(); }
        held_read(&hk);
        int kst = (int)(get_ticks() - kt); kt += (uint32_t)kst; if(kst > 5) kst = 5;
        if(paused){ kpoll_sleep_ms(30); continue; }
        if(!two && in.in && in.my >= oy && in.my < oy + fh && in.my != lmy){ py = in.my - oy; lmy = in.my; }
        if(hk.seen){
            int l = hk.down[HK_S] - hk.down[HK_W], r2 = hk.down[HK_DOWN] - hk.down[HK_UP];
            if(two){ py += kst * 5 * l; cy += kst * 5 * r2; }
            else if(l || r2) py += kst * 5 * (l ? l : r2);
        } else {
            int m = k == KEY_UP ? -28 : k == KEY_DOWN ? 28 : 0;
            if(k == 'w' || k == 'W') py -= 28;
            if(k == 's' || k == 'S') py += 28;
            if(two) cy += m; else py += m;
        }
        if(py < ph / 2) py = ph / 2;
        if(py > fh - ph / 2) py = fh - ph / 2;
        if(cy < ph / 2) cy = ph / 2;
        if(cy > fh - ph / 2) cy = fh - ph / 2;
        if(!over && serve && (k == ' ' || (in.released && in.my >= oy))){ serve = 0; vx = (rn() % 2 ? 1 : -1) * (4 << 8); vy = ((int)(rn() % 5) - 2) * 256; last = get_ticks(); }
        if(!over && !serve){
            uint32_t now = get_ticks(); int steps = (int)(now - last); if(steps > 5) steps = 5; last = now;
            for(int s = 0; s < steps * 2 && !serve; s++){
                bx += vx / 2; by += vy / 2;
                int x = bx >> 8, y = by >> 8;
                if(y < r){ by = r << 8; vy = -vy; }
                if(y > fh - r){ by = (fh - r) << 8; vy = -vy; }
                /* the computer follows, a little slower than the ball */
                if(s % 2 == 0 && !two){ int t = y - cy, q = lv + 2; if(t > q) cy += q; else if(t < -q) cy -= q; }
                if(vx < 0 && x - r <= 16 + pw && x > 16 && y >= py - ph / 2 - r && y <= py + ph / 2 + r){
                    vx = -vx + (1 << 6); vy = (y - py) * 256 * 5 / (ph / 2 + 1);
                }
                if(vx > 0 && x + r >= fw - 16 - pw && x < fw - 16 && y >= cy - ph / 2 - r && y <= cy + ph / 2 + r){
                    vx = -vx - (1 << 6); vy = (y - cy) * 256 * 5 / (ph / 2 + 1);
                }
                if(vx > (9 << 8)) vx = 9 << 8;
                if(vx < -(9 << 8)) vx = -(9 << 8);
                if(x < 0){ cpu++; serve = 1; }
                if(x > fw){ me++; serve = 1; }
            }
            if(cy < ph / 2) cy = ph / 2;
            if(cy > fh - ph / 2) cy = fh - ph / 2;
        }
        kpoll_sleep_ms(14);
    }
    kbd_raw_stop();
    gk_save();
    return 1;
}

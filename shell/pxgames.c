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
   2048
   ================================================================ */
static uint32_t t48[4][4], t48_score, t48_best;
static void t48_spawn(void){
    int e[16], n = 0;
    for(int i = 0; i < 16; i++) if(!t48[i / 4][i % 4]) e[n++] = i;
    if(!n) return;
    int p = e[rn() % (uint32_t)n];
    t48[p / 4][p % 4] = rn() % 10 ? 2 : 4;
}
static int t48_line(uint32_t *v[4]){
    uint32_t o[4] = {0, 0, 0, 0}; int k = 0, moved = 0;
    for(int i = 0; i < 4; i++){
        if(!*v[i]) continue;
        if(k && o[k - 1] == *v[i] && !(o[k - 1] & 0x80000000u)){ o[k - 1] = (o[k - 1] * 2) | 0x80000000u; t48_score += *v[i] * 2; }
        else o[k++] = *v[i];
    }
    for(int i = 0; i < 4; i++){ uint32_t n = o[i] & 0x7fffffffu; if(*v[i] != n) moved = 1; *v[i] = n; }
    return moved;
}
static int t48_move(int d){
    int moved = 0;
    for(int k = 0; k < 4; k++){
        uint32_t *v[4];
        for(int i = 0; i < 4; i++){
            int j = (d == 1 || d == 3) ? 3 - i : i;
            v[i] = d < 2 ? &t48[k][j] : &t48[j][k];
        }
        moved |= t48_line(v);
    }
    return moved;
}
static int t48_can(void){
    for(int r = 0; r < 4; r++) for(int c = 0; c < 4; c++){
        if(!t48[r][c]) return 1;
        if(c < 3 && t48[r][c] == t48[r][c + 1]) return 1;
        if(r < 3 && t48[r][c] == t48[r + 1][c]) return 1;
    }
    return 0;
}
int app_2048_px(void){
    static const uint32_t tc[12] = { 0xeef2f8, 0xdbe6fb, 0xbcd4fb, 0x93bcfa, 0x64a2f7, 0x3b82f6,
                                     0x5e5ce6, 0x8e5cf0, 0xbf5af2, 0xff375f, 0xff9f0a, 0xffcc00 };
    gx_t g; pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    if(!pxui_begin()) return 0;
    pxui_end();
    rs();
    memset(t48, 0, sizeof t48); t48_score = 0; t48_spawn(); t48_spawn();
    int won_seen = 0, show_win = 0, dragx = -1, dragy = -1;
    uint32_t pop = 0xffffffffu; int pop_at = -1;
    for(;;){
        if(!gx_begin(&g, "2048", "Arrows or drag to slide the tiles   N new game   Esc quits")) break;
        gx_chipn(&g, "Best", t48_best);
        gx_chipn(&g, "Score", t48_score);
        int over = !t48_can();
        int avail = g.bot - g.top; if(g.W - 36 < avail) avail = g.W - 36;
        int gap = avail / 32 + 6, cell = (avail - gap * 5) / 4;
        int bs = cell * 4 + gap * 5, bx = (g.W - bs) / 2, by = g.top + (g.bot - g.top - bs) / 2;
        uint32_t board = g.dark ? 0x3a3a3c : 0xd8dbe2, empty = g.dark ? 0x48484a : 0xe9ebf0;
        px_round(bx, by, bs, bs, 14, board, g.bg);
        for(int r = 0; r < 4; r++) for(int c = 0; c < 4; c++){
            int x = bx + gap + c * (cell + gap), y = by + gap + r * (cell + gap);
            uint32_t v = t48[r][c];
            if(!v){ px_round(x, y, cell, cell, 10, empty, board); continue; }
            int lg = 0; for(uint32_t t = v; t > 2; t >>= 1) lg++;
            uint32_t col = tc[lg > 11 ? 11 : lg];
            if(g.dark && lg < 2) col = gx_mix(col, 0x000000, 70);
            int grow = (pop_at == r * 4 + c && get_ticks() - pop < 8u) ? -cell / 10 : 0;
            px_round(x - grow, y - grow, cell + grow * 2, cell + grow * 2, 10, col, board);
            char b[12]; gx_u2s(v, b);
            int fs = 48; while(fs > 13 && px_text_w(b, fs, 1) > cell - 14) fs = fs > 32 ? 32 : fs > 24 ? 24 : fs - 4;
            if(px_text_h(fs, 1) > cell - 6) fs = cell / 2 < 13 ? 13 : cell / 2 > 24 ? 24 : 20;
            uint32_t fg = (lg < 3 && !g.dark) || (lg < 3 && g.dark) ? (g.dark ? 0xffffff : 0x1c1c1e) : 0xffffff;
            px_text(x + (cell - px_text_w(b, fs, 1)) / 2, y + (cell - px_text_h(fs, 1)) / 2, b, fs, 1, fg, col, cell);
        }
        if(show_win) gx_banner(&g, "You made 2048!", "Keep going, or N for a new game");
        else if(over) gx_banner(&g, "No moves left", "N plays again");
        gx_end();

        pxui_wait(&in);
        int k = in.key, d = -1;
        if(k == KEY_RESIZE){ in.key = -1; continue; }
        if(gx_quit(k)) break;
        if(k == 'n' || k == 'N' || k == 'r' || k == 'R'){
            memset(t48, 0, sizeof t48); t48_score = 0; t48_spawn(); t48_spawn(); won_seen = show_win = 0; continue;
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
        if(t48_move(d)){
            t48_spawn();
            if(t48_score > t48_best) t48_best = t48_score;
            for(int i = 0; i < 16; i++) if(t48[i / 4][i % 4] >= 2048 && !won_seen){ won_seen = show_win = 1; }
            pop = get_ticks(); pop_at = -1;
        }
    }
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
    static uint32_t best;
newgame:
    memset(tb, 0, sizeof tb); t_bagn = 0;
    uint32_t score = 0; int lines = 0, level = 0, over = 0, paused = 0;
    int nexttype = t_next_type();
    tpiece cur = { t_next_type(), 0, -1, 3 };
    uint32_t last = get_ticks(); int dirty = 1;
    for(;;){
        if(dirty){
            dirty = 0;
            if(!gx_begin(&g, "Tetris", "Left/Right move   Up turns   Down drops a row   Space drops   P pause   Esc quits")) break;
            int cell = (g.bot - g.top) / TH; if(cell * TW + 200 > g.W - 36) cell = (g.W - 236) / TW;
            if(cell < 8) cell = 8;
            int bw = cell * TW, bh = cell * TH, side = 150;
            int bx = (g.W - bw - side - 20) / 2, by = g.top + (g.bot - g.top - bh) / 2;
            uint32_t well = g.dark ? 0x111113 : 0xe4e6ec;
            px_round(bx - 6, by - 6, bw + 12, bh + 12, 12, g.card, g.bg);
            px_fill(bx, by, bw, bh, well);
            for(int r = 0; r < TH; r++) for(int c = 0; c < TW; c++)
                if(tb[r][c]) t_block(&g, bx + c * cell, by + r * cell, cell, tcol[tb[r][c]], well);
            if(!over){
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
            px_text(sx + 16, y, "Next", g.fp, 0, g.mu, g.card, sw); y += px_text_h(g.fp, 0) + 8;
            { tpiece p = { nexttype, 0, 0, 0 }; int cs[4][2]; t_cells(&p, cs); int s = 22;
              for(int i = 0; i < 4; i++) t_block(&g, sx + 20 + cs[i][1] * s, y + cs[i][0] * s, s, tcol[nexttype + 1], g.card); }
            y += 22 * 2 + 24;
            const char *lab[4] = { "Score", "Lines", "Level", "Best" };
            uint32_t val[4] = { score, (uint32_t)lines, (uint32_t)level + 1, best };
            for(int i = 0; i < 4 && y + 50 < sy + sh; i++){
                char b[12]; gx_u2s(val[i], b);
                px_text(sx + 16, y, lab[i], g.fp, 0, g.mu, g.card, sw); y += px_text_h(g.fp, 0) + 2;
                px_text(sx + 16, y, b, 24, 1, g.tx, g.card, sw - 20); y += px_text_h(24, 1) + 12;
            }
            if(over) gx_banner(&g, "Game over", "N plays again, Esc quits");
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
                int cl = 0;
                for(int r = TH - 1; r >= 0; r--){
                    int full = 1; for(int c = 0; c < TW; c++) if(!tb[r][c]) full = 0;
                    if(full){ cl++; for(int rr = r; rr > 0; rr--) memcpy(tb[rr], tb[rr - 1], TW); memset(tb[0], 0, TW); r++; }
                }
                static const uint32_t pts[5] = { 0, 100, 300, 500, 800 };
                score += pts[cl] * (uint32_t)(level + 1); lines += cl; level = lines / 10;
                cur.t = nexttype; cur.rot = 0; cur.r = -1; cur.c = 3; nexttype = t_next_type();
                if(!t_fits(&cur)) over = 1;
                if(score > best) best = score;
            }
            dirty = 1;
        }
        if(!dirty) kpoll_sleep_ms(10);
    }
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
    static uint32_t best;
newgame:;
    int cols = 0, rows = 0, len = 3, dir = 1, ndir = 1, fx = 0, fy = 0, over = 0, started = 0;
    uint32_t score = 0, last = get_ticks(); int dirty = 1;
    for(;;){
        if(dirty){
            dirty = 0;
            if(!gx_begin(&g, "Snake", "Arrows steer   Eat the apples, miss the walls and your tail   Esc quits")) break;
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
            if(over) gx_banner(&g, "Game over", "N or Enter plays again");
            else if(!started) gx_banner(&g, "Snake", "Press an arrow to start");
            gx_end();
        }
        appptr_shape(started && !over ? APPPTR_HIDDEN : APPPTR_ARROW);      /* v0.9.20.2 */
        pxui_poll(&in);
        int k = in.key;
        if(k == KEY_RESIZE){ dirty = 1; continue; }
        if(gx_quit(k)) break;
        if(over && (k == 'n' || k == 'N' || k == '\n' || k == ' ')) goto newgame;
        int d = gx_dir(k);
        if(d >= 0 && !over){
            if(!((d ^ dir) == 1 && (d >> 1) == (dir >> 1))) ndir = d;   /* not straight back */
            started = 1;
        }
        uint32_t step = len < 20 ? 12 : len < 40 ? 10 : 8;
        if(started && !over && get_ticks() - last >= step){
            last = get_ticks(); dir = ndir;
            int nx = sx[0] + (dir == 0 ? -1 : dir == 1 ? 1 : 0), ny = sy[0] + (dir == 2 ? -1 : dir == 3 ? 1 : 0);
            int eat = nx == fx && ny == fy;
            if(nx < 0 || ny < 0 || nx >= cols || ny >= rows) over = 1;
            for(int i = 0; i < len - (eat ? 0 : 1) && !over; i++) if(sx[i] == nx && sy[i] == ny) over = 1;
            if(!over){
                if(eat && len < SN_MAX) len++;
                for(int i = len - 1; i > 0; i--){ sx[i] = sx[i - 1]; sy[i] = sy[i - 1]; }
                sx[0] = (int16_t)nx; sy[0] = (int16_t)ny;
                if(eat){
                    score += 10; if(score > best) best = score;
                    for(int tries = 0; tries < 2000; tries++){
                        fx = (int)(rn() % (uint32_t)cols); fy = (int)(rn() % (uint32_t)rows);
                        int on = 0; for(int i = 0; i < len; i++) if(sx[i] == fx && sy[i] == fy) on = 1;
                        if(!on) break;
                    }
                }
            }
            dirty = 1;
        }
        if(d >= 0) dirty = 1;
        if(!dirty) kpoll_sleep_ms(10);
    }
    return 1;
}

/* ================================================================
   MEMORY -- the app icons as cards
   ================================================================ */
int app_memory_px(void){
    static const char *const icn[8] = { "music", "images", "calc", "files", "discord", "clock", "settings", "code" };
    gx_t g; pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    if(!pxui_begin()) return 0;
    pxui_end();
    rs();
    static uint32_t best;
newgame:;
    int card[16], up[16], done[16];
    for(int i = 0; i < 16; i++){ card[i] = i / 2; up[i] = done[i] = 0; }
    for(int i = 15; i > 0; i--){ int j = (int)(rn() % (uint32_t)(i + 1)); int t = card[i]; card[i] = card[j]; card[j] = t; }
    int first = -1, second = -1, sel = 0, moves = 0, pairs = 0; uint32_t shown_t = 0;
    for(;;){
        if(!gx_begin(&g, "Memory", "Click two cards to find the pairs   Arrows + Enter work too   N new game   Esc quits")) break;
        gx_chipn(&g, "Best", best);
        gx_chipn(&g, "Moves", (uint32_t)moves);
        int avail = g.bot - g.top; if(g.W - 36 < avail) avail = g.W - 36;
        int gap = 12, cs = (avail - gap * 3) / 4;
        int bx = (g.W - (cs * 4 + gap * 3)) / 2, by = g.top + (g.bot - g.top - (cs * 4 + gap * 3)) / 2;
        int clicked = -1;
        for(int i = 0; i < 16; i++){
            int x = bx + (i % 4) * (cs + gap), y = by + (i / 4) * (cs + gap);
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
        if(pairs == 8){ char b[40]; strcpy(b, "in "); char m[12]; gx_u2s((uint32_t)moves, m); strcat(b, m); strcat(b, " moves -- N plays again");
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
        if(d == 0 && sel % 4) sel--; else if(d == 1 && sel % 4 < 3) sel++;
        else if(d == 2 && sel >= 4) sel -= 4; else if(d == 3 && sel < 12) sel += 4;
        if(k == '\n' || k == '\r' || k == ' ') clicked = sel;
        if(clicked >= 0 && !done[clicked] && !up[clicked] && pairs < 8){
            sel = clicked; up[clicked] = 1;
            if(first < 0) first = clicked;
            else {
                moves++;
                if(card[first] == card[clicked]){ done[first] = done[clicked] = 1; first = -1; pairs++;
                    if(pairs == 8 && (!best || (uint32_t)moves < best)) best = (uint32_t)moves; }
                else { second = clicked; shown_t = get_ticks(); }
            }
        }
    }
    return 1;
}

/* ================================================================
   TIC-TAC-TOE -- you are X, the computer never loses on Hard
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
    static uint32_t you, cpu, draws; static int hard = 1;
newgame:;
    int b[9] = {0}, sel = 4, res = 0;
    for(;;){
        if(!gx_begin(&g, "Tic-Tac-Toe", "Click a square (or arrows + Enter)   H easy/hard   N new game   Esc quits")) break;
        gx_chipn(&g, "Draws", draws);
        gx_chipn(&g, "Computer", cpu);
        gx_chipn(&g, "You", you);
        int avail = g.bot - g.top - 50; if(g.W - 36 < avail) avail = g.W - 36;
        int cs = avail / 3, bx = (g.W - cs * 3) / 2, by = g.top + 40 + (g.bot - g.top - 40 - cs * 3) / 2;
        px_text(bx, g.top + 4, hard ? "Hard: the computer never loses" : "Easy: the computer makes mistakes", g.fp, 0, g.mu, g.bg, g.W - bx);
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
        if(res) gx_banner(&g, res == 1 ? "You win!" : res == 2 ? "The computer wins" : "A draw", "N or Enter plays again");
        gx_end();
        pxui_wait(&in);
        int k = in.key;
        if(k == KEY_RESIZE) continue;
        if(gx_quit(k)) break;
        if(k == 'n' || k == 'N' || (res && (k == '\n' || k == ' '))) goto newgame;
        if(k == 'h' || k == 'H'){ hard = !hard; continue; }
        int d = gx_dir(k);
        if(d == 0 && sel % 3) sel--; else if(d == 1 && sel % 3 < 2) sel++;
        else if(d == 2 && sel >= 3) sel -= 3; else if(d == 3 && sel < 6) sel += 3;
        if(k == '\n' || k == '\r' || k == ' ') clicked = sel;
        if(res || clicked < 0 || b[clicked]) continue;
        b[clicked] = 1; sel = clicked;
        res = ttt_win(b);
        if(!res){
            int mv = -1, bs = -100;
            if(!hard && rn() % 3 == 0){ do mv = (int)(rn() % 9); while(b[mv]); }
            else for(int i = 0; i < 9; i++) if(!b[i]){
                b[i] = 2; int s = ttt_mm(b, 1, 0); b[i] = 0;
                if(s > bs || (s == bs && rn() % 2)){ bs = s; mv = i; }
            }
            if(mv >= 0) b[mv] = 2;
            res = ttt_win(b);
        }
        if(res == 1) you++; else if(res == 2) cpu++; else if(res == 3) draws++;
    }
    return 1;
}

/* ================================================================
   BREAKOUT and PONG -- a ball in fixed point (1/256 px)
   ================================================================ */
int app_breakout_px(void){
    static const uint32_t rowc[6] = { 0xff3b30, 0xff9500, 0xffcc00, 0x34c759, 0x32ade6, 0x5e5ce6 };
    gx_t g; pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    if(!pxui_begin()) return 0;
    pxui_end();
    rs();
    static uint32_t best;
newgame:;
    uint8_t br[6][10]; memset(br, 1, sizeof br);
    int lives = 3, left = 60, over = 0, serve = 1;
    uint32_t score = 0;
    int fw = 0, fh = 0, ox = 0, oy = 0;
    int px = 0;                               /* paddle centre, px in the field */
    int bx = 0, by = 0, vx = 0, vy = 0;       /* ball, 1/256 px */
    uint32_t last = get_ticks();
    for(;;){
        if(!gx_begin(&g, "Breakout", "Mouse or Left/Right moves the paddle   Space serves   N new game   Esc quits")) break;
        gx_chipn(&g, "Best", best);
        gx_chipn(&g, "Lives", (uint32_t)lives);
        gx_chipn(&g, "Score", score);
        int nfw = g.W - 60; if(nfw > 720) nfw = 720;
        int nfh = g.bot - g.top - 10; if(nfh > 560) nfh = 560;
        if(nfw != fw || nfh != fh){ fw = nfw; fh = nfh; px = fw / 2; serve = 1; }
        ox = (g.W - fw) / 2; oy = g.top + (g.bot - g.top - fh) / 2;
        int pw = fw / 7, ph = 10, py = fh - 28, r = 7;
        int bw = (fw - 20 - 9 * 6) / 10, bh = 18;
        uint32_t field = g.dark ? 0x111113 : 0xe9ebf0;
        px_round(ox - 6, oy - 6, fw + 12, fh + 12, 14, g.card, g.bg);
        px_fill(ox, oy, fw, fh, field);
        for(int rr = 0; rr < 6; rr++) for(int c = 0; c < 10; c++) if(br[rr][c])
            px_round(ox + 10 + c * (bw + 6), oy + 40 + rr * (bh + 6), bw, bh, 5, rowc[rr], field);
        if(serve){ bx = px << 8; by = (py - r - 1) << 8; }
        px_round(ox + px - pw / 2, oy + py, pw, ph, 5, g.acc, field);
        px_round(ox + (bx >> 8) - r, oy + (by >> 8) - r, r * 2, r * 2, r, g.tx, field);
        if(over) gx_banner(&g, left ? "Game over" : "You cleared the wall!", "N plays again");
        else if(serve) gx_banner(&g, lives == 3 && left == 60 ? "Breakout" : "Ready", "Space or a click serves");
        gx_end();

        appptr_shape(!over ? APPPTR_HIDDEN : APPPTR_ARROW);      /* v0.9.20.2 */
        pxui_poll(&in);
        int k = in.key;
        if(k == KEY_RESIZE) continue;
        if(gx_quit(k)) break;
        if(k == 'n' || k == 'N') goto newgame;
        if(in.in && in.mx >= ox && in.mx < ox + fw){ static int lmx = -1; if(in.mx != lmx){ px = in.mx - ox; lmx = in.mx; } }
        if(k == KEY_LEFT || k == 'a') px -= 28;
        if(k == KEY_RIGHT || k == 'd') px += 28;
        if(px < pw / 2) px = pw / 2;
        if(px > fw - pw / 2) px = fw - pw / 2;
        if(!over && serve && (k == ' ' || in.released)){
            serve = 0; vx = ((int)(rn() % 2) ? 1 : -1) * (3 << 8); vy = -(4 << 8); last = get_ticks();
        }
        if(!over && !serve){
            uint32_t now = get_ticks(); int steps = (int)(now - last); if(steps > 5) steps = 5; last = now;
            for(int s = 0; s < steps * 2 && !serve; s++){
                bx += vx / 2; by += vy / 2;
                int x = bx >> 8, y = by >> 8;
                if(x < r){ bx = r << 8; vx = -vx; }
                if(x > fw - r){ bx = (fw - r) << 8; vx = -vx; }
                if(y < r){ by = r << 8; vy = -vy; }
                if(vy > 0 && y + r >= py && y + r <= py + ph + 6 && x >= px - pw / 2 - r && x <= px + pw / 2 + r){
                    int off = (x - px) * 256 / (pw / 2 + 1);           /* -256..256 */
                    vx = off * 5; vy = -vy; by = (py - r) << 8;
                    if(vx > (5 << 8)) vx = 5 << 8;
                    if(vx < -(5 << 8)) vx = -(5 << 8);
                }
                if(y > fh){ lives--; serve = 1; if(!lives) over = 1; break; }
                for(int rr = 0; rr < 6; rr++) for(int c = 0; c < 10; c++) if(br[rr][c]){
                    int qx = 10 + c * (bw + 6), qy = 40 + rr * (bh + 6);
                    if(x + r > qx && x - r < qx + bw && y + r > qy && y - r < qy + bh){
                        br[rr][c] = 0; left--; score += (uint32_t)(6 - rr) * 10; vy = -vy;
                        if(score > best) best = score;
                        if(!left) over = 1;
                        rr = 6; break;
                    }
                }
            }
        }
        kpoll_sleep_ms(14);
    }
    return 1;
}

int app_pong_px(void){
    gx_t g; pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    if(!pxui_begin()) return 0;
    pxui_end();
    rs();
newgame:;
    int me = 0, cpu = 0, serve = 1, fw = 0, fh = 0, py = 0, cy = 0;
    int bx = 0, by = 0, vx = 0, vy = 0;
    uint32_t last = get_ticks();
    for(;;){
        if(!gx_begin(&g, "Pong", "Mouse or Up/Down moves your paddle   First to 7   Space serves   Esc quits")) break;
        gx_chipn(&g, "Computer", (uint32_t)cpu);
        gx_chipn(&g, "You", (uint32_t)me);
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
        if(over) gx_banner(&g, me >= 7 ? "You win!" : "The computer wins", "N plays again");
        else if(serve) gx_banner(&g, "Pong", "Space or a click serves");
        gx_end();

        appptr_shape(!over ? APPPTR_HIDDEN : APPPTR_ARROW);      /* v0.9.20.2 */
        pxui_poll(&in);
        int k = in.key;
        if(k == KEY_RESIZE) continue;
        if(gx_quit(k)) break;
        if(k == 'n' || k == 'N') goto newgame;
        if(in.in && in.my >= oy && in.my < oy + fh){ static int lmy = -1; if(in.my != lmy){ py = in.my - oy; lmy = in.my; } }
        if(k == KEY_UP || k == 'w') py -= 28;
        if(k == KEY_DOWN || k == 's') py += 28;
        if(py < ph / 2) py = ph / 2;
        if(py > fh - ph / 2) py = fh - ph / 2;
        if(!over && serve && (k == ' ' || in.released)){ serve = 0; vx = (rn() % 2 ? 1 : -1) * (4 << 8); vy = ((int)(rn() % 5) - 2) << 8; last = get_ticks(); }
        if(!over && !serve){
            uint32_t now = get_ticks(); int steps = (int)(now - last); if(steps > 5) steps = 5; last = now;
            for(int s = 0; s < steps * 2 && !serve; s++){
                bx += vx / 2; by += vy / 2;
                int x = bx >> 8, y = by >> 8;
                if(y < r){ by = r << 8; vy = -vy; }
                if(y > fh - r){ by = (fh - r) << 8; vy = -vy; }
                /* the computer follows, a little slower than the ball */
                if(s % 2 == 0){ int t = y - cy; if(t > 3) cy += 3; else if(t < -3) cy -= 3; }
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
    return 1;
}

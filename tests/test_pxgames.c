/* tests/test_pxgames.c -- bots play the built-in pixel games
   (shell/pxgames.c, and Minefield in shell/pxmore.c is left to QEMU).

   The games draw and read through px_*, gx_* and pxui_*. Here those note
   what was drawn, and hand the game a bot's mouse and keys: it follows the
   ball, steers to the apple, or just hammers away. With the sanitizers on,
   anything out of bounds stops the test. Time is a counter: a sleep moves
   it on, so an hour of play takes a second. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../include/types.h"

static uint32_t ticks, ms;
static const char *user = "bot";
static char file[4096]; static int flen = -1;
int vfs_read(const char *p, char *b, uint32_t z) { (void)p; if (flen < 0) return -1; int k = flen < (int)z ? flen : (int)z; memcpy(b, file, (size_t)k); return k; }
int vfs_write(const char *p, const char *d, uint32_t z) { (void)p; if (z >= sizeof file) abort(); memcpy(file, d, z); flen = (int)z; return (int)z; }
int vfs_mkdir(const char *p) { (void)p; return 0; }
const char *current_username(void) { return user; }
#include "../shell/gamekit.c"
#undef GK_MAX
#include "../shell/pxgames.c"

static int bad, n;
#define OK(x) do { n++; if (!(x)) { bad++; printf("  FAIL line %d: %s\n", __LINE__, #x); } } while (0)

/* what the game drew this frame */
static int W = 900, H = 560, frames, limit, outside;
static struct { int x, y, w, h, r; uint32_t c; } rr[2000]; static int nr;
static char said[1 << 20]; static size_t ns;                  /* every new banner and label, once */
static int  saw(const char *s) { return strstr(said, s) != 0; }
static char big[8][40]; static int nb;                     /* the titles and banners of the last frame */
static int  sees(const char *s) { for (int i = 0; i < nb; i++) if (!strcmp(big[i], s)) return 1; return 0; }
static void (*bot)(pxui_in_t *);
static uint32_t seed = 7;
static uint32_t rnd(uint32_t m) { seed = seed * 1103515245u + 12345u; return (seed >> 8) % m; }

uint32_t get_ticks(void) { return ticks; }
int  keyboard_mods(void) { return 0; }
void rtc_get_time(uint8_t *h, uint8_t *m, uint8_t *s) { *h = 1; *m = 2; *s = 3; }
int  chrome_take_close(void) { return 0; }
void appptr_shape(int s) { (void)s; }
void kpoll_sleep_ms(uint32_t m) { ms += m; ticks += ms / 10; ms %= 10; }
int  wm_icon_find(const char *s) { return (int)strlen(s); }
int  px_icon_size(int w) { return w; }
static void box(int x, int y, int w, int h) { if (w < 0 || h < 0 || x < 0 || y < 0 || x + w > W || y + h > H) outside++; }
void px_icon(int x, int y, int i, int s, uint32_t bg) { (void)i; (void)bg; box(x, y, s, s); }
int  px_text_w(const char *s, int px, int b) { (void)b; return (int)strlen(s) * px * 6 / 10; }
int  px_text_h(int px, int b) { (void)b; return px * 5 / 4; }
int  px_text(int x, int y, const char *s, int px, int b, uint32_t fg, uint32_t bg, int maxw)
{
    (void)fg; (void)bg; (void)maxw; box(x, y, 1, px_text_h(px, b));
    if (px < 18) return px_text_w(s, px, b);
    if (nb < 8 && s[0] > '9') { strncpy(big[nb], s, 39); nb++; }
    size_t l = strlen(s);
    if (s[0] > '9' && !strstr(said, s) && ns + l + 2 < sizeof said) { memcpy(said + ns, s, l); ns += l; said[ns++] = '\n'; said[ns] = 0; }
    return px_text_w(s, px, b);
}
void px_fill(int x, int y, int w, int h, uint32_t c) { (void)c; box(x, y, w, h); }
void px_line(int a, int b, int c, int d, int t, uint32_t e, uint32_t f) { (void)a; (void)b; (void)c; (void)d; (void)t; (void)e; (void)f; }
void px_round(int x, int y, int w, int h, int r, uint32_t c, uint32_t bg)
{
    (void)bg; if (w > 0 && h > 0) box(x, y, w, h);
    if (nr < 2000) { rr[nr].x = x; rr[nr].y = y; rr[nr].w = w; rr[nr].h = h; rr[nr].r = r; rr[nr++].c = c; }
}
int  pxui_begin(void) { nr = nb = 0; return 1; }
void pxui_end(void) { }
void pxui_present(void) { kpoll_sleep_ms(4); }          /* drawing takes time too */
int  pxui_w(void) { return W; }
int  pxui_h(void) { return H; }
const pxui_theme_t *pxui_theme(void) { static pxui_theme_t t = { .bg = 0x101010, .accent = 0xe0633a, .px = 13, .rad = 8 }; return &t; }
int  pxui_hit(prect_t r, const pxui_in_t *in) { return in->in && in->mx >= r.x && in->mx < r.x + r.w && in->my >= r.y && in->my < r.y + r.h; }
void pxui_poll(pxui_in_t *in)
{
    int mx = in->mx, my = in->my; memset(in, 0, sizeof *in); in->key = -1; in->mx = mx; in->my = my;
    if (++frames > limit) { in->key = 0x1B; return; }
    bot(in);
}
int  pxui_wait(pxui_in_t *in) { kpoll_sleep_ms(30); pxui_poll(in); return 1; }

/* the raw keys: what the bot holds */
static int want[256], told[256];
int  task_is_front(void) { return 1; }
int  kbd_raw_start(void) { memset(told, 0, sizeof told); return 1; }
void kbd_raw_stop(void) { }
int  kbd_raw_get(int *c, int *d) { for (int i = 0; i < 256; i++) if (told[i] != want[i]) { told[i] = want[i]; *c = i; *d = want[i]; return 1; } return 0; }

static void click(pxui_in_t *in, int x, int y) { in->in = 1; in->mx = x; in->my = y; in->released = 1; }
static int find_r(int w, int h, uint32_t c) { for (int i = nr - 1; i >= 0; i--) if (rr[i].w == w && rr[i].h == h && (!c || rr[i].c == c)) return i; return -1; }

/* ── the bots ── */
static void b_2048(pxui_in_t *in)
{
    static const int d[4] = { KEY_LEFT, KEY_DOWN, KEY_RIGHT, KEY_UP };
    uint32_t r = rnd(100);
    in->key = r < 3 ? 'u' : d[r < 45 ? 0 : r < 88 ? 1 : r < 96 ? 2 : 3];
    if (sees("No moves left") && rnd(50) == 0) in->key = 'n';
}
/* two full rows with a pattern above, between and below: what is left must be the patterns, in order */
static int most_balls, off, ends, golds;
static int t_new, t_state, t_checked, t_wrong; static uint8_t t_pat[3][TW];
static void b_tetris(pxui_in_t *in)
{
    if (t_state == 0 && rnd(300) == 0) {
        memset(tb, 0, sizeof tb);
        for (int c = 0; c < TW; c++) { t_pat[0][c] = c % 3 == 0; t_pat[1][c] = (c % 2) * 2; t_pat[2][c] = (c > 4) * 3; }
        memcpy(tb[TH - 1], t_pat[2], TW); memset(tb[TH - 2], 4, TW); memcpy(tb[TH - 3], t_pat[1], TW); memset(tb[TH - 4], 5, TW); memcpy(tb[TH - 5], t_pat[0], TW);
        t_state = 1;
    } else if (t_state == 1) {
        int full = 0; for (int r = 0; r < TH; r++) { int f = 1; for (int c = 0; c < TW; c++) if (!tb[r][c]) f = 0; full += f; }
        if (sees("Game over") || t_new) t_state = 0;
        else if (!full) {                                 /* the piece itself may have landed in the patterns' gaps */
            t_checked++; t_state = 0;
            for (int c = 0; c < TW; c++) if ((t_pat[2][c] && tb[TH - 1][c] != t_pat[2][c]) || (t_pat[1][c] && tb[TH - 2][c] != t_pat[1][c]) || (t_pat[0][c] && tb[TH - 3][c] != t_pat[0][c])) t_wrong++;
        }
    }
    static const int k[9] = { KEY_LEFT, KEY_RIGHT, KEY_UP, KEY_DOWN, ' ', 'c', KEY_LEFT, KEY_RIGHT, 'p' };
    uint32_t r = rnd(60); in->key = r < 8 ? k[r] : r == 8 && rnd(10) == 0 ? 'p' : -1;
    if (sees("Paused") && rnd(20) == 0) in->key = 'p';
    t_new = (rnd(4000) == 0 || (sees("Game over") && rnd(50) == 0)); if (t_new) in->key = 'n';
}
static void b_snake(pxui_in_t *in)
{
    int a = -1, g2 = -1, h = -1;                       /* the apple 16, the golden one 20 in its colour, the head 20 with r 8 */
    for (int i = 0; i < nr; i++) { if (rr[i].c == 0xff3b30) a = i; if (rr[i].c == 0xffcc00 && rr[i].w == 20) g2 = i; if (rr[i].w == 20 && rr[i].r == 8) h = i; }
    if (g2 >= 0) { a = g2; golds++; }
    if (a < 0 || h < 0) { in->key = KEY_RIGHT; return; }
    int dx = rr[a].x + rr[a].w / 2 - rr[h].x - 10, dy = rr[a].y + rr[a].h / 2 - rr[h].y - 10;
    int d = dx < -11 ? 0 : dx > 11 ? 1 : dy < -11 ? 2 : 3;
    static const int dd[4][2] = { { -22, 0 }, { 22, 0 }, { 0, -22 }, { 0, 22 } }, key[4] = { KEY_LEFT, KEY_RIGHT, KEY_UP, KEY_DOWN };
    for (int t = 0; t < 4; t++) {                      /* not into itself, when there is another way */
        int q = (d + t) & 3, hit = 0, x = rr[h].x + dd[q][0], y = rr[h].y + dd[q][1];
        for (int i = 0; i < nr; i++) if (rr[i].w == 20 && rr[i].r == 6 && rr[i].x == x && rr[i].y == y) hit = 1;
        if (!hit && x > 14 && y > 40 && x < W - 34 && y < H - 50) { d = q; break; }
    }
    in->key = key[d];
    uint32_t r = rnd(3000); if (r == 0) in->key = 'p';
    if (sees("Paused")) in->key = r < 60 ? 'p' : -1;
    if (sees("Game over")) in->key = r < 300 ? '\n' : -1;
}
static void b_breakout(pxui_in_t *in)
{
    int low = -1, balls = 0;
    for (int i = 0; i < nr; i++) if (rr[i].w == 14 && rr[i].h == 14 && rr[i].r == 7) { balls++; if (low < 0 || rr[i].y > rr[low].y) low = i; }
    if (balls > most_balls) most_balls = balls;
    if (rnd(30) == 0) off = (int)rnd(70) - 35;
    in->in = 1; in->my = 300; if (low >= 0) in->mx = rr[low].x + 7 + off;
    if (rnd(20) == 0) in->key = ' ';
    if (rnd(sees("Paused") ? 20 : 900) == 0) in->key = 'p';
    if (sees("Game over") && rnd(200) == 0) in->key = 'n';
}
static void b_pong(pxui_in_t *in)
{
    int b = find_r(14, 14, 0), l = -1, r = -1;
    for (int i = 0; i < nr; i++) if (rr[i].w == 10) { if (l < 0) l = i; else r = i; }
    if (b < 0 || r < 0) return;
    static int asleep; if (rnd(400) == 0) asleep = 150;    /* or nobody ever misses */
    int y = rr[b].y + 7; if (asleep) { asleep--; y = 0; }
    int a = rr[l].y + rr[l].h / 2, c = rr[r].y + rr[r].h / 2;
    want[HK_W] = y < a - 25; want[HK_S] = y > a + 25; want[HK_UP] = y < c - 25; want[HK_DOWN] = y > c + 25;     /* both at once */
    if (rnd(30) == 0) in->key = ' ';
    ends += sees("You win!") || sees("The computer wins") || sees("Left wins!") || sees("Right wins!");
    if (rnd(sees("Paused") ? 20 : 3000) == 0) in->key = 'p';
    if (rnd(sees("You win!") || sees("The computer wins") || sees("Left wins!") || sees("Right wins!") ? 100 : 60000) == 0) in->key = 'n';
}
static void b_click(pxui_in_t *in)                     /* Memory, Tic-Tac-Toe: anywhere, and the keys */
{
    static const int k[6] = { KEY_LEFT, KEY_RIGHT, KEY_UP, KEY_DOWN, '\n', 'n' };
    uint32_t r = rnd(100);
    if (r < 70) click(in, (int)rnd((uint32_t)W), rnd(400) ? 60 + (int)rnd((uint32_t)H - 60) : (int)rnd(60)); else if (r < 99) in->key = k[rnd(5)]; else if (rnd(60) == 0) in->key = 'n';
}
static void play(int (*game)(void), void (*b)(pxui_in_t *), int f)
{
    ns = 0; said[0] = 0; bot = b; frames = 0; limit = f; memset(want, 0, sizeof want);
    n++; if (!game()) { bad++; printf("  FAIL a game did not start\n"); }
}
static void forget(void) { user = "nobody"; gk_get("x", 0); user = "bot"; }      /* as after a restart: read the file again */

int main(void)
{
    static const int size[3][2] = { { 900, 560 }, { 1920, 1010 }, { 640, 420 } };
    for (int z = 0; z < 3; z++) {          /* the usual window, maximised, a small one */
        W = size[z][0]; H = size[z][1]; outside = 0;
        play(app_2048_px, b_2048, 30000);
        OK(saw("No moves left")); OK(gk_get("2048", 0) > 500);
        { play(app_2048_px, b_2048, 200); uint32_t a[16], sc = t48_score; memcpy(a, t48, sizeof a); int can = gk_2048_can(t48);
          memset(t48, 0, sizeof t48); forget(); OK(!can || (t48_load() && !memcmp(a, t48, sizeof a) && t48_score == sc)); }
        t_checked = t_wrong = t_state = 0; play(app_tetris_px, b_tetris, 60000);
        OK(t_checked > 20); OK(!t_wrong); OK(saw("Game over")); OK(saw("Paused")); OK(gk_get("tetris", 0) > 1000);
        uint32_t tet = gk_get("tetris", 0); forget(); OK(gk_get("tetris", 0) == tet);
        for (int o = 0; o < 2; o++) for (int s = 0; s < 3; s++) {
            gk_put("snakeopen", (uint32_t)o); gk_put("snakespeed", (uint32_t)s); play(app_snake_px, b_snake, 30000);
        }
        OK(gk_get("snake", 0) + gk_get("snake-o", 0) + gk_get("snake-f", 0) > 200);
        OK(golds > 0); golds = 0;
        most_balls = 0; play(app_breakout_px, b_breakout, 150000);
        OK(saw("Level 3")); OK(most_balls == 3); OK(gk_get("breakout", 0) > 2000);
        for (int l = 0; l < 4; l++) { gk_put("ponglevel", (uint32_t)l); ends = 0; play(app_pong_px, b_pong, 90000);
            OK(l == 3 ? saw("Left wins!") || saw("Right wins!") : saw("You win!") || saw("The computer wins")); if (getenv("V")) printf("  pong %d: %d frames at the end, %s\n", (int)l, ends, said); }
        for (int s = 0; s < 3; s++) { gk_put("memorysize", (uint32_t)s); play(app_memory_px, b_click, 60000); }
        OK(gk_get("memory", 0) >= 8);
        for (int l = 0; l < 4; l++) { gk_put("tttlevel", (uint32_t)l); play(app_tictactoe_px, b_click, 20000); }
        OK(gk_get("ttt-you", 0) + gk_get("ttt-pc", 0) + gk_get("ttt-draws", 0) > 50);
        printf("  %dx%d: 2048 %u, Tetris %u, Snake %u/%u, Breakout %u, Memory %u/%u/%u, Tic-Tac-Toe %u-%u-%u, drawn outside %d\n", W, H,
               gk_get("2048", 0), gk_get("tetris", 0), gk_get("snake", 0), gk_get("snake-o", 0), gk_get("breakout", 0),
               gk_get("memory", 0), gk_get("memory64", 0), gk_get("memory66", 0), gk_get("ttt-you", 0), gk_get("ttt-pc", 0), gk_get("ttt-draws", 0), outside);
    }
    printf("  %d/%d passed\n", n - bad, n);
    return bad != 0;
}

/* ================================================================
   shell/pxmore.c -- the last apps in the 0.9.19 look, v0.9.19.3:
   Minefield and the Hex Viewer (Quiz and Paint are in the App Library
   since v0.9.20).

   Kyan, 22 Dec: "add the rest of the apps to make over". Each one is
   the frame from include/pxgx.h around its own content. The rules stay
   where they were -- Minefield plays shell/mines_model.c -- so the text versions and the tests do
   not change. Each *_px() returns 0 with no window, and the caller runs
   the text version (the Classic look, Shell only).
   ================================================================ */
#include "types.h"
#include "string.h"
#include "keys.h"
#include "vga.h"
#include "pxui.h"
#include "pxgx.h"
#include "wm.h"
#include "mines.h"

extern uint32_t get_ticks(void);
extern uint32_t entropy_u32(void);
extern int  vfs_read(const char *name, char *buf, uint32_t bufsz);
extern int  vfs_write(const char *name, const char *data, uint32_t size);
extern void kpoll_sleep_ms(uint32_t ms);
extern int  chrome_take_close(void);

static void fresh(pxui_in_t *in){ memset(in, 0, sizeof *in); in->key = -1; }
static int  ctr_text(int x, int y, int w, const char *s, int px, int bold, uint32_t fg, uint32_t bg){
    int tw = px_text_w(s, px, bold);
    return px_text(x + (w - tw) / 2, y, s, px, bold, fg, bg, w);
}

/* ---------------------------------------------------------------- */
/* Minefield                                                         */
/* ---------------------------------------------------------------- */
static mines_t M;
static const struct { const char *name; int w, h, n; } mlv[3] = {
    { "Easy", 9, 9, 10 }, { "Medium", 16, 12, 30 }, { "Hard", 24, 14, 64 },
};
static const uint32_t ncol[9] = { 0, 0x0a84ff, 0x30d158, 0xff453a, 0x5e5ce6, 0xff9f0a, 0x64d2ff, 0xbf5af2, 0x8e8e93 };

int app_mines_px(void)
{
    gx_t g; pxui_in_t in; fresh(&in);
    if(!pxui_begin()) return 0;
    pxui_end();
    static int lv = 0;
    mines_begin(&M, mlv[lv].w, mlv[lv].h, mlv[lv].n, entropy_u32());
    uint32_t t0 = 0; int secs = 0, cx = 0, cy = 0;
    static const char *const tabs[3] = { "Easy", "Medium", "Hard" };
    for(;;){
        if(!gx_begin(&g, "Minefield", "Click opens   Right-click flags   Arrows + Space/F   N new game   Esc closes")) break;
        if(M.placed && M.state == MINES_PLAYING) secs = (int)((get_ticks() - t0) / 100);
        gx_chipn(&g, "Time", (uint32_t)secs);
        { int r = mines_remaining(&M); char b[12]; if(r < 0){ b[0] = '-'; gx_u2s((uint32_t)-r, b + 1); } else gx_u2s((uint32_t)r, b); gx_chip(&g, "Mines", b); }
        int nl = lv;
        int tw = gx_tabs(&g, 18, g.top, tabs, 3, &nl, &in);
        int by = g.top + (tw > 0 ? tw : 36) + 12;
        int aw = g.W - 36, ah = g.bot - by;
        int cs = aw / M.w; if(ah / M.h < cs) cs = ah / M.h;
        if(cs > 44) cs = 44;
        if(cs < 12) cs = 12;
        int bw = cs * M.w, bh = cs * M.h, bx = 18 + (aw - bw) / 2, byy = by + (ah - bh) / 2;
        px_round(bx - 8, byy - 8, bw + 16, bh + 16, 12, g.card, g.bg);
        int hx = -1, hy = -1;
        if(in.in && in.mx >= bx && in.my >= byy && in.mx < bx + bw && in.my < byy + bh){ hx = (in.mx - bx) / cs; hy = (in.my - byy) / cs; }
        int fp = cs * 6 / 10; if(fp > g.fp + 4) fp = g.fp + 4; if(fp < 10) fp = 10;
        for(int y = 0; y < M.h; y++) for(int x = 0; x < M.w; x++){
            int px = bx + x * cs + 1, py = byy + y * cs + 1, s = cs - 2;
            uint32_t c;
            if(M.shown[y][x]){
                c = M.mine[y][x] ? (x == M.boom_x && y == M.boom_y ? 0xff453a : g.card2) : g.bg;
                px_round(px, py, s, s, 4, c, g.card);
                if(M.mine[y][x]){
                    int r = s / 4; px_round(px + s / 2 - r, py + s / 2 - r, r * 2, r * 2, r, 0x1c1c1e, c);
                } else {
                    int n = mines_neighbours(&M, x, y);
                    if(n){ char d[2] = { (char)('0' + n), 0 }; ctr_text(px, py + (s - px_text_h(fp, 1)) / 2, s, d, fp, 1, ncol[n], c); }
                }
            } else {
                { uint32_t tile = g.dark ? 0x3a6fb0 : 0x7fb2f0;   /* raised blue tiles, whatever the accent */
                  c = (x == hx && y == hy) || (x == cx && y == cy && in.key >= 0) ? gx_mix(tile, 0xffffff, 25) : tile; }
                if(M.state == MINES_WON) c = 0x30d158;
                px_round(px, py, s, s, 4, c, g.card);
                if(M.flag[y][x]){
                    int fw = s / 3, fh = s / 4;
                    px_fill(px + s / 2 - fw / 2, py + s / 4, 2, s / 2, 0xffffff);
                    px_fill(px + s / 2 - fw / 2 + 2, py + s / 4, fw, fh, 0xff453a);
                }
            }
        }
        if(M.state == MINES_WON) gx_banner(&g, "You cleared it!", "N for a new game");
        if(M.state == MINES_LOST) gx_banner(&g, "Boom.", "N for a new game");
        gx_end();
        if(nl != lv){ lv = nl; mines_begin(&M, mlv[lv].w, mlv[lv].h, mlv[lv].n, entropy_u32()); secs = 0; cx = cy = 0; fresh(&in); continue; }
        if(M.state == MINES_PLAYING && hx >= 0 && (in.released || in.right)){
            if(in.right) mines_toggle_flag(&M, hx, hy);
            else if(!M.flag[hy][hx]){
                int was = M.placed;
                if(mines_reveal(&M, hx, hy) == MINES_LOST) mines_reveal_all(&M);
                if(!was && M.placed) t0 = get_ticks();
            }
            fresh(&in); continue;
        }
        /* the clock ticks while a game runs: wait at most a second */
        if(M.placed && M.state == MINES_PLAYING){
            uint32_t w0 = get_ticks();
            for(;;){
                pxui_poll(&in);
                if(in.key >= 0 || in.pressed || in.released || in.right || in.wheel || in.in) break;
                if(get_ticks() - w0 >= 100) break;
                kpoll_sleep_ms(10);
            }
            if(in.key < 0 && !in.pressed && !in.released && !in.right && in.in) pxui_wait(&in);
        } else pxui_wait(&in);
        int k = in.key;
        if(k == KEY_RESIZE) continue;
        if(gx_quit(k)) break;
        if(k == 'n' || k == 'N'){ mines_begin(&M, mlv[lv].w, mlv[lv].h, mlv[lv].n, entropy_u32()); secs = 0; continue; }
        if(k == KEY_LEFT && cx > 0) cx--;
        if(k == KEY_RIGHT && cx < M.w - 1) cx++;
        if(k == KEY_UP && cy > 0) cy--;
        if(k == KEY_DOWN && cy < M.h - 1) cy++;
        if(M.state == MINES_PLAYING && (k == ' ' || k == '\n')){
            int was = M.placed;
            if(mines_reveal(&M, cx, cy) == MINES_LOST) mines_reveal_all(&M);
            if(!was && M.placed) t0 = get_ticks();
        }
        if(M.state == MINES_PLAYING && (k == 'f' || k == 'F')) mines_toggle_flag(&M, cx, cy);
    }
    return 1;
}


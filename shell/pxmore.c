/* ================================================================
   shell/pxmore.c -- the last apps in the 0.9.19 look, v0.9.19.3:
   Minefield, Quiz, Paint and the Hex Viewer.

   Kyan, 22 Dec: "add the rest of the apps to make over". Each one is
   the frame from include/pxgx.h around its own content. The rules stay
   where they were -- Minefield plays shell/mines_model.c, the Quiz asks
   the bank in shell/packages.c -- so the text versions and the tests do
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

/* ---------------------------------------------------------------- */
/* Quiz                                                              */
/* ---------------------------------------------------------------- */
extern int quiz_get(int i, const char **q, const char *const **a, int *correct);

int app_quiz_px(void)
{
    gx_t g; pxui_in_t in; fresh(&in);
    if(!pxui_begin()) return 0;
    pxui_end();
    const char *q; const char *const *a; int cor;
    int nq = quiz_get(0, &q, &a, &cor); if(nq <= 0) return 0;
    int order[32], total;
again:
    for(int i = 0; i < nq && i < 32; i++) order[i] = i;
    { uint32_t sd = entropy_u32() | 1;
      for(int i = nq - 1; i > 0; i--){ sd ^= sd << 13; sd ^= sd >> 17; sd ^= sd << 5; int j = (int)(sd % (uint32_t)(i + 1)); int t = order[i]; order[i] = order[j]; order[j] = t; } }
    total = nq < 8 ? nq : 8;
    int qi = 0, score = 0, picked = -1;
    for(;;){
        if(!gx_begin(&g, "Quiz", qi < total ? "Click an answer or press 1-4   Enter next   Esc closes" : "Enter or N plays again   Esc closes")) return 1;
        char b[16]; gx_u2s((uint32_t)score, b); gx_chip(&g, "Score", b);
        if(qi >= total){
            char big[40] = "You scored "; char n[8]; gx_u2s((uint32_t)score, n); strcat(big, n); strcat(big, " of "); gx_u2s((uint32_t)total, n); strcat(big, n);
            gx_banner(&g, big, score == total ? "Perfect!" : score >= total / 2 ? "Nicely done." : "Have another go.");
            int pw = gx_button_w(&g, "Play again");
            int again_b = gx_button(&g, (g.W - pw) / 2, g.H / 2 + 70, "Play again", 1, &in);
            gx_end();
            if(again_b){ fresh(&in); goto again; }
            pxui_wait(&in);
            if(in.key == KEY_RESIZE) continue;
            if(gx_quit(in.key)) return 1;
            if(in.key == '\n' || in.key == 'n' || in.key == 'N'){ fresh(&in); goto again; }
            continue;
        }
        quiz_get(order[qi], &q, &a, &cor);
        char prog[32] = "Question "; char n[8]; gx_u2s((uint32_t)(qi + 1), n); strcat(prog, n); strcat(prog, " of "); gx_u2s((uint32_t)total, n); strcat(prog, n);
        int cw = g.W - 36; if(cw > 760) cw = 760;
        int x0 = (g.W - cw) / 2, y = g.top + 6;
        px_fill(x0, y, cw, 6, g.card2);
        px_fill(x0, y, cw * (qi + (picked >= 0)) / total, 6, g.acc);
        y += 20;
        px_text(x0, y, prog, g.fp, 0, g.mu, g.bg, cw);
        y += px_text_h(g.fp, 0) + 8;
        px_text(x0, y, q, g.fp + 8, 1, g.tx, g.bg, cw);
        y += px_text_h(g.fp + 8, 1) + 26;
        int bh = px_text_h(g.fp + 2, 0) + 24, click = -1;
        for(int i = 0; i < 4; i++){
            prect_t r = { x0, y + i * (bh + 12), cw, bh };
            int ov = pxui_hit(r, &in);
            uint32_t c = g.card, fg = g.tx;
            if(picked >= 0){
                if(i == cor){ c = 0x30d158; fg = 0xffffff; }
                else if(i == picked){ c = 0xff453a; fg = 0xffffff; }
            } else if(ov) c = gx_mix(g.card, g.acc, 25);
            px_round(r.x, r.y, r.w, r.h, 12, c, g.bg);
            char lab[3] = { (char)('1' + i), 0, 0 };
            px_round(r.x + 12, r.y + (bh - 28) / 2, 28, 28, 14, picked >= 0 && (i == cor || i == picked) ? gx_mix(c, 0xffffff, 25) : g.card2, c);
            ctr_text(r.x + 12, r.y + (bh - px_text_h(g.fp, 1)) / 2, 28, lab, g.fp, 1, fg, picked >= 0 && (i == cor || i == picked) ? gx_mix(c, 0xffffff, 25) : g.card2);
            px_text(r.x + 54, r.y + (bh - px_text_h(g.fp + 2, 0)) / 2, a[i], g.fp + 2, 0, fg, c, r.w - 70);
            if(ov && in.released && picked < 0) click = i;
        }
        int nx = 0;
        if(picked >= 0){
            const char *lab = qi + 1 < total ? "Next question" : "See my score";
            int nw = gx_button_w(&g, lab);
            nx = gx_button(&g, x0 + cw - nw, y + 4 * (bh + 12) + 6, lab, 1, &in);
            px_text(x0, y + 4 * (bh + 12) + 14, picked == cor ? "Right!" : "Not quite -- the green one is right.", g.fp + 2, 1, picked == cor ? 0x30d158 : 0xff453a, g.bg, cw - nw - 20);
        }
        gx_end();
        if(click >= 0){ picked = click; if(picked == cor) score++; fresh(&in); continue; }
        if(nx){ qi++; picked = -1; fresh(&in); continue; }
        pxui_wait(&in);
        int k = in.key;
        if(k == KEY_RESIZE) continue;
        if(gx_quit(k)) return 1;
        if(picked < 0 && k >= '1' && k <= '4'){ picked = k - '1'; if(picked == cor) score++; }
        else if(picked >= 0 && (k == '\n' || k == ' ')){ qi++; picked = -1; }
    }
}

/* ---------------------------------------------------------------- */
/* Paint                                                             */
/* ---------------------------------------------------------------- */
#define PW 320
#define PH 200
static uint8_t  P[PH][PW];          /* colour index per canvas dot */
static const uint32_t pal[16] = {
    0xffffff, 0x1c1c1e, 0x8e8e93, 0xff453a, 0xff9f0a, 0xffd60a, 0x30d158, 0x64d2ff,
    0x0a84ff, 0x5e5ce6, 0xbf5af2, 0xff375f, 0xac8e68, 0x00c7be, 0xd1d1d6, 0x003366,
};
static void p_dot(int x, int y, int r, uint8_t c){
    for(int dy = -r; dy <= r; dy++) for(int dx = -r; dx <= r; dx++){
        if(dx * dx + dy * dy > r * r + r) continue;
        int xx = x + dx, yy = y + dy;
        if(xx >= 0 && yy >= 0 && xx < PW && yy < PH) P[yy][xx] = c;
    }
}
static void p_line(int x0, int y0, int x1, int y1, int r, uint8_t c){
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y1 - y0 : y0 - y1;
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx - dy;
    for(int n = 0; n < 2000; n++){
        p_dot(x0, y0, r, c);
        if(x0 == x1 && y0 == y1) break;
        int e2 = 2 * e;
        if(e2 > -dy){ e -= dy; x0 += sx; }
        if(e2 < dx){ e += dx; y0 += sy; }
    }
}
static void p_fill(int x, int y, uint8_t c){
    uint8_t from = P[y][x]; if(from == c) return;
    static uint16_t qx[PW * PH / 4], qy[PW * PH / 4];
    int h = 0, t = 0, cap = PW * PH / 4;
    qx[t] = (uint16_t)x; qy[t] = (uint16_t)y; t++; P[y][x] = c;
    while(h != t){
        int cx = qx[h], cy = qy[h]; h = (h + 1) % cap;
        static const int ox[4] = { 1, -1, 0, 0 }, oy[4] = { 0, 0, 1, -1 };
        for(int d = 0; d < 4; d++){
            int nx = cx + ox[d], ny = cy + oy[d];
            if(nx < 0 || ny < 0 || nx >= PW || ny >= PH || P[ny][nx] != from) continue;
            int nt = (t + 1) % cap; if(nt == h) return;
            P[ny][nx] = c; qx[t] = (uint16_t)nx; qy[t] = (uint16_t)ny; t = nt;
        }
    }
}
/* a 24-bit BMP of the canvas, twice its size, for Images and Windows */
static int p_save(const char *name){
    int w = PW * 2, h = PH * 2, row = w * 3, sz = 54 + row * h;
    extern void *kmalloc(uint32_t); extern void kfree(void *);
    uint8_t *b = (uint8_t *)kmalloc((uint32_t)sz);
    if(!b) return 0;
    memset(b, 0, 54);
    b[0] = 'B'; b[1] = 'M';
    b[2] = (uint8_t)sz; b[3] = (uint8_t)(sz >> 8); b[4] = (uint8_t)(sz >> 16); b[5] = (uint8_t)(sz >> 24);
    b[10] = 54; b[14] = 40;
    b[18] = (uint8_t)w; b[19] = (uint8_t)(w >> 8); b[22] = (uint8_t)h; b[23] = (uint8_t)(h >> 8);
    b[26] = 1; b[28] = 24;
    for(int y = 0; y < h; y++){
        uint8_t *o = b + 54 + (h - 1 - y) * row;
        for(int x = 0; x < w; x++){
            uint32_t c = pal[P[y / 2][x / 2] & 15];
            o[x * 3] = (uint8_t)c; o[x * 3 + 1] = (uint8_t)(c >> 8); o[x * 3 + 2] = (uint8_t)(c >> 16);
        }
    }
    int ok = vfs_write(name, (const char *)b, (uint32_t)sz) >= 0;
    kfree(b);
    return ok;
}

int app_paint_px(void)
{
    gx_t g; pxui_in_t in; fresh(&in);
    if(!pxui_begin()) return 0;
    pxui_end();
    static int inited;
    if(!inited){ memset(P, 0, sizeof P); inited = 1; }
    uint8_t col = 1; int size = 1, tool = 0, lx = -1, ly = -1;   /* tool: 0 brush, 1 fill, 2 eraser */
    const char *msg = 0;
    static const char *const tools[3] = { "Brush", "Fill", "Eraser" };
    for(;;){
        if(!gx_begin(&g, "Paint", "Drag to draw   1-4 brush size   C clears   S saves drawing.bmp   Esc closes")) break;
        int tw = gx_tabs(&g, 18, g.top, tools, 3, &tool, &in);
        int ty = g.top + (tw > 0 ? tw : 36) + 12;
        /* the palette and sizes, in a strip on the left */
        int sw = 28, sx = 18, pick = -1, sz = -1;
        for(int i = 0; i < 16; i++){
            int x = sx + (i & 1) * (sw + 6), y = ty + (i / 2) * (sw + 6);
            prect_t r = { x, y, sw, sw };
            if(i == col) px_round(x - 3, y - 3, sw + 6, sw + 6, 9, g.acc, g.bg);
            px_round(x, y, sw, sw, 7, pal[i], i == col ? g.acc : g.bg);
            if(pal[i] == g.bg || (i == 0 && !g.dark)) px_round(x, y, sw, sw, 7, 0xd1d1d6, i == col ? g.acc : g.bg), px_round(x + 1, y + 1, sw - 2, sw - 2, 6, pal[i], 0xd1d1d6);
            if(in.released && pxui_hit(r, &in)) pick = i;
        }
        int yy = ty + 8 * (sw + 6) + 10;
        for(int s = 0; s < 4; s++){
            int x = sx + (s & 1) * (sw + 6), y = yy + (s / 2) * (sw + 6);
            prect_t r = { x, y, sw, sw };
            px_round(x, y, sw, sw, 7, s + 1 == size ? gx_mix(g.card, g.acc, 40) : g.card, g.bg);
            int d = 3 + s * 3; px_round(x + (sw - d) / 2, y + (sw - d) / 2, d, d, d / 2, g.tx, s + 1 == size ? gx_mix(g.card, g.acc, 40) : g.card);
            if(in.released && pxui_hit(r, &in)) sz = s + 1;
        }
        /* the canvas, scaled to fit */
        int ax = sx + 2 * sw + 6 + 18, aw = g.W - ax - 18, ah = g.bot - ty;
        int sc = aw / PW; if(ah / PH < sc) sc = ah / PH;
        int cw, ch, cx0, cy0, scn = 1, scd = 1;
        if(sc >= 1){ scn = sc; cw = PW * sc; ch = PH * sc; }
        else { scn = aw * 100 / PW; if(ah * 100 / PH < scn) scn = ah * 100 / PH; scd = 100; cw = PW * scn / 100; ch = PH * scn / 100; }
        cx0 = ax + (aw - cw) / 2; cy0 = ty + (ah - ch) / 2;
        px_fill(cx0 - 1, cy0 - 1, cw + 2, ch + 2, g.card2);
        int dot = scn / scd; if(dot < 1) dot = 1;
        for(int y = 0; y < ch; y += 1){
            int py = y * scd / scn; if(py >= PH) break;
            /* runs of one colour on a row, one fill each */
            int x = 0;
            while(x < cw){
                int px = x * scd / scn; uint8_t c = P[py][px];
                int x2 = x + 1;
                while(x2 < cw && P[py][x2 * scd / scn] == c) x2++;
                px_fill(cx0 + x, cy0 + y, x2 - x, 1, pal[c]);
                x = x2;
            }
        }
        if(msg) px_text(ax, g.bot - px_text_h(g.fp, 0) + 4, msg, g.fp, 0, g.mu, g.bg, aw);
        gx_end();
        if(pick >= 0){ col = (uint8_t)pick; if(tool == 2) tool = 0; fresh(&in); continue; }
        if(sz > 0){ size = sz; fresh(&in); continue; }
        int over = in.in && in.mx >= cx0 && in.my >= cy0 && in.mx < cx0 + cw && in.my < cy0 + ch;
        if(over && (in.down || in.pressed)){
            int px = (in.mx - cx0) * scd / scn, py = (in.my - cy0) * scd / scn;
            uint8_t c = tool == 2 ? 0 : col;
            if(tool == 1){ if(in.pressed) p_fill(px, py, c); }
            else if(lx >= 0) p_line(lx, ly, px, py, size - 1 + (tool == 2) * 2, c);
            else p_dot(px, py, size - 1 + (tool == 2) * 2, c);
            lx = px; ly = py; msg = 0;
        } else lx = -1;
        if(!in.down) lx = -1;
        pxui_wait(&in);
        int k = in.key;
        if(k == KEY_RESIZE) continue;
        if(gx_quit(k)) break;
        if(k >= '1' && k <= '4') size = k - '0';
        if(k == 'c' || k == 'C'){
            static const char *const b[2] = { "Cancel", "Clear" };
            if(pxui_dialog("Clear the drawing?", "Everything on the canvas goes.", b, 2) == 1) memset(P, 0, sizeof P);
            fresh(&in);
        }
        if(k == 's' || k == 'S'){ msg = p_save("drawing.bmp") ? "Saved as drawing.bmp in your home folder -- Images opens it." : "Could not save -- is this a live session?"; }
    }
    return 1;
}

/* ---------------------------------------------------------------- */
/* Hex Viewer                                                        */
/* ---------------------------------------------------------------- */
#define HX_CAP (64 * 1024)
static char hxb[HX_CAP];

int app_hexviewer_px(const char *first)
{
    gx_t g; pxui_in_t in; fresh(&in);
    if(!pxui_begin()) return 0;
    pxui_end();
    char name[96] = ""; int focus = 1, n = -1, top = 0;
    if(first && first[0]){ strncpy(name, first, sizeof name - 1); focus = 0; n = vfs_read(name, hxb, HX_CAP); }
    pxui_take_wheel(1);
    static const char hx[] = "0123456789ABCDEF";
    for(;;){
        if(!gx_begin(&g, "Hex Viewer", "Type a file name and press Enter   Wheel or arrows scroll   Esc closes")) break;
        if(n >= 0){ char b[12]; gx_u2s((uint32_t)n, b); gx_chip(&g, "Bytes", b); }
        int fh = px_text_h(g.fp, 0) + 16, ow = gx_button_w(&g, "Open");
        prect_t f = { 18, g.top, g.W - 36 - ow - 10, fh };
        int go = pxui_textfield(f, name, 90, &focus, "File name, like readme.txt or /USB/photo.bmp", &in);
        go |= gx_button(&g, g.W - 18 - ow, g.top + (fh - 34) / 2, "Open", 1, &in);
        int y0 = g.top + fh + 14, fp = g.fp - 1 < 12 ? 12 : g.fp - 1;
        int cw = px_text_w("0", fp, 0), lh = px_text_h(fp, 0) + 4;
        px_round(18, y0, g.W - 36, g.bot - y0, 12, g.card, g.bg);
        int rows = (g.bot - y0 - 20) / lh; if(rows < 1) rows = 1;
        int lines = n > 0 ? (n + 15) / 16 : 0;
        if(in.wheel) top -= in.wheel * 3;
        if(top > lines - rows) top = lines - rows;
        if(top < 0) top = 0;
        if(n < 0 && name[0] && !focus) px_text(34, y0 + 12, "That file could not be read.", g.fp, 0, 0xff453a, g.card, g.W - 60);
        else if(n < 0) px_text(34, y0 + 12, "Open a file to see its bytes.", g.fp, 0, g.mu, g.card, g.W - 60);
        else if(n == 0) px_text(34, y0 + 12, "The file is empty.", g.fp, 0, g.mu, g.card, g.W - 60);
        for(int r = 0; r < rows && top + r < lines; r++){
            int base = (top + r) * 16, y = y0 + 10 + r * lh, x = 34;
            char o[2] = { 0, 0 };
            for(int s = 20; s >= 0; s -= 4){ o[0] = hx[(base >> s) & 15]; px_text(x, y, o, fp, 0, g.mu, g.card, cw + 2); x += cw; }
            x += cw * 2;
            for(int i = 0; i < 16; i++){
                if(base + i < n){
                    uint8_t c = (uint8_t)hxb[base + i];
                    uint32_t fg = c == 0 ? g.mu : (c >= 32 && c < 127) ? g.tx : g.acc;
                    o[0] = hx[c >> 4]; px_text(x, y, o, fp, 0, fg, g.card, cw + 2);
                    o[0] = hx[c & 15]; px_text(x + cw, y, o, fp, 0, fg, g.card, cw + 2);
                }
                x += cw * 3 + (i == 7 ? cw : 0);
            }
            x += cw;
            for(int i = 0; i < 16 && base + i < n; i++){
                uint8_t c = (uint8_t)hxb[base + i];
                o[0] = (c >= 32 && c < 127) ? (char)c : '.';
                px_text(x + i * cw, y, o, fp, 0, (c >= 32 && c < 127) ? g.tx : g.mu, g.card, cw + 2);
            }
        }
        if(lines > rows){ prect_t sb = { g.W - 26, y0 + 8, 4, g.bot - y0 - 16 }; pxui_scrollbar(sb, lines, rows, &top, &in); }
        gx_end();
        if(go && name[0]){ n = vfs_read(name, hxb, HX_CAP); top = 0; focus = 0; fresh(&in); continue; }
        pxui_wait(&in);
        int k = in.key;
        if(k == KEY_RESIZE) continue;
        if(k == 0x1B){ chrome_take_close(); break; }
        if(!focus){
            if(k == KEY_DOWN) top++;
            if(k == KEY_UP) top--;
            if(k == KEY_PGDN) top += rows - 1;
            if(k == KEY_PGUP) top -= rows - 1;
            if(k == KEY_HOME) top = 0;
            if(k == KEY_END) top = lines;
        }
    }
    pxui_take_wheel(0);
    return 1;
}

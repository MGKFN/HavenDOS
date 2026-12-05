/* ════════════════════════════════════════════════════════════════════
   kernel/bootsplash.c -- the loading screen and its ring.  v0.8.8.4.

   include/bootsplash.h says why the ring is driven by klog() rather
   than by a timer, and why there is no percentage.

   ── THE RING, WITHOUT FLOATING POINT ────────────────────────────────

   Twelve positions on an ellipse, as a table of integer offsets.
   There is no FPU set up in this kernel and no soft-float linked, so
   cos() and sin() are not available and would not be wanted in the
   boot path if they were.

   IT IS AN ELLIPSE AND NOT A CIRCLE ON PURPOSE. A text cell is about
   twice as tall as it is wide, so a ring with equal offsets in x and
   y draws as a tall oval. The x offsets are twice the y offsets, which
   is what makes it look round on screen. The same correction is the
   whole of what fbc_fit() got wrong in v0.8.8 -- a 2:1 glyph stretch
   that nobody noticed until a screendump was looked at properly.

   ── WHY THE HEAD MOVES ONE STEP PER LINE ────────────────────────────

   One klog line, one position. Twelve positions is a full turn, so
   the ring goes round roughly every twelve things the kernel does.
   A boot emits enough lines for several turns, and a boot that stalls
   leaves it stopped -- which is the signal, not a defect in the
   animation.
   ════════════════════════════════════════════════════════════════════ */
#include "../include/types.h"
#include "../include/vga.h"
#include "../include/klog.h"
#include "../include/bootsplash.h"
#include "version.h"
#include "../include/pit.h"   /* v0.9.13.2: sleep_ms for the studio ident */

extern int  keyboard_haschar(void);
extern int  keyboard_getchar(void);

/* ── the ring ────────────────────────────────────────────────────────
   cos/sin at 22.5 degree steps, scaled to rx=8 ry=4 and rounded.
   Clockwise from the right-hand side, because that is the direction
   every loading ring a person has seen turns. */
#define RING_N 12
static const signed char ring_dx[RING_N] = {
     6,  5,  3,  0, -3, -5, -6, -5, -3,  0,  3,  5
};
static const signed char ring_dy[RING_N] = {
     0,  2,  3,  3,  3,  2,  0, -2, -3, -3, -3, -2
};

/* The comet: the head is brightest and three positions trail off. Any
   more than that and twelve positions read as a solid ring that
   happens to flicker, which is not a direction of travel. */
#define TAIL_N 4
static const vga_color_t tail_col[TAIL_N] = {
    VGA_WHITE, VGA_LIGHT_CYAN, VGA_CYAN, VGA_DARK_GREY
};
static const char tail_ch[TAIL_N] = { 'O', 'o', 'o', '.' };

static int      g_active = 0;
static uint32_t g_begin_ms = 0;
static int      g_head   = 0;
static int      g_lines  = 0;
static char     g_cap[88];
static int      g_cap_lvl = KLOG_OK;

/* ── v0.9.9: THE SPLASH IN PIXELS ─────────────────────────────────────
   Kyan, 25 Nov: a pixel boot screen in 0.9.9 ("whats best" -- the first
   thing anyone sees). On a framebuffer -- every machine this boots on
   since 0.8 -- the same screen, the same ring and the same caption, is
   drawn in pixels: the Studio graphite fading down the screen, the
   wordmark in IBM Plex Sans with the oxide rule under it, a round ring
   of dots with a comet going round it, and the last log line in full.
   The ring still moves one step per log line, for the reason above.
   Real VGA text mode (no framebuffer) keeps the character version. */
#include "../include/wm.h"
#define SP_TOP  0x1e232cu        /* Studio: grad_top, grad_bot, the inks */
#define SP_BOT  0x0c0e12u
#define SP_INK  0xe8e4dau
#define SP_MUTE 0x9aa0aau
#define SP_DIM  0x2e3440u
#define SP_RED  0xe2673fu
#define SP_WARN 0xe0a94bu
#define SP_ERR  0xff6b5bu
static int g_px;                 /* drawing in pixels */
static int g_sw, g_sh, g_rcx, g_rcy, g_rr, g_dot, g_cap_py, g_cap_h;
static int g_mark_x, g_mark_y;   /* a pixel of the oxide rule: still there? */
static int g_foot;                /* v0.9.13.2: room kept at the foot for the studio mark */

static uint32_t sp_bg(int y)
{
    uint32_t c = 0;
    if(y < 0) y = 0;
    for(int sh = 0; sh <= 16; sh += 8){
        int a = (int)((SP_TOP >> sh) & 0xFF), b = (int)((SP_BOT >> sh) & 0xFF);
        int v = a + (b - a) * y / (g_sh > 1 ? g_sh - 1 : 1);
        c |= (uint32_t)v << sh;
    }
    return c;
}
static void sp_band(int y0, int y1, int x0, int x1)
{
    for(int y = y0; y < y1; y++) px_fill(x0, y, x1 - x0, 1, sp_bg(y));
}
static void sp_centre(const char *t, int y, int px, int bold, uint32_t fg)
{
    int w = px_text_w(t, px, bold);
    if(w > g_sw - 16) w = g_sw - 16;
    px_text((g_sw - w) / 2, y, t, px, bold, fg, sp_bg(y + px / 2), g_sw - 16);
}
/* ── v0.9.13.2: THE STUDIO MARK ──────────────────────────────────────
   Kyan, 5 Dec: "the THS logo on startup". The mark is the one on
   techhavenstudios's site (src/components/site-layout.tsx, .brand-mark in
   src/styles.css): "TH" in IBM Plex Mono, semibold, white on an oxide
   square (--oxide-fill #b83d22, 2 px corners at 26 px), and "Tech Haven
   Studios" in Plex Mono beside it. Plex Mono is the console's own font
   (font_aa, a 32x64 master at 4 bits), so it is drawn from that, scaled
   by averaging, the way Haven Code draws code. */
#define TH_FILL 0xb83d22u
extern const unsigned char *vga_font_aa(void);
static void mono_text(int x, int y, const char *t, int h, int bold, uint32_t fg,
                      uint32_t bg_solid, int on_grad, int fade)
{
    const unsigned char *F = vga_font_aa();
    int w = h / 2; if(w < 2) w = 2;
    for(; *t; t++, x += w){
        const unsigned char *g = F + (unsigned char)*t * (32 * 64 / 2);
        if(*t == ' ') continue;
        for(int yy = 0; yy < h; yy++){
            int y0 = yy * 64 / h, y1 = (yy + 1) * 64 / h; if(y1 <= y0) y1 = y0 + 1;
            uint32_t bg = on_grad ? sp_bg(y + yy) : bg_solid;
            for(int xx = 0; xx < w; xx++){
                int best = 0;
                for(int b = 0; b <= bold; b++){
                    int sxx = xx - b; if(sxx < 0) continue;
                    int x0 = sxx * 32 / w, x1 = (sxx + 1) * 32 / w; if(x1 <= x0) x1 = x0 + 1;
                    int sum = 0, n = 0;
                    for(int sy = y0; sy < y1; sy++) for(int sx = x0; sx < x1; sx++){
                        int i = sy * 32 + sx; unsigned char by = g[i / 2];
                        sum += (i & 1) ? (by & 15) : (by >> 4); n++;
                    }
                    int a = n ? sum * 17 / n : 0; a = a * 5 / 4; if(a > 255) a = 255;
                    if(a > best) best = a;
                }
                best = best * fade / 255;
                if(!best) continue;
                uint32_t c = 0;
                for(int sh = 0; sh <= 16; sh += 8){
                    int A = (int)((bg >> sh) & 255), B = (int)((fg >> sh) & 255);
                    c |= (uint32_t)(A + (B - A) * best / 255) << sh;
                }
                px_fill(x + xx, y + yy, 1, 1, c);
            }
        }
    }
}
static uint32_t mixc(uint32_t a, uint32_t b, int t)        /* a..b, t of 255 */
{
    uint32_t c = 0;
    for(int sh = 0; sh <= 16; sh += 8){
        int A = (int)((a >> sh) & 255), B = (int)((b >> sh) & 255);
        c |= (uint32_t)(A + (B - A) * t / 255) << sh;
    }
    return c;
}
/* the mark, square side S, its left edge at x and centre at cy; returns its width */
static int th_mark(int x, int cy, int S, int fade, int draw)
{
    int nh = S * 52 / 100, gap = S * 9 / 26, nw = nh / 2 * 18;
    if(!draw) return S + gap + nw;
    int y = cy - S / 2, r = S / 13 > 1 ? S / 13 : 1;
    /* the square, its corners rounded by r */
    for(int j = 0; j < S; j++){
        int in = 0;
        if(j < r) in = r - j; else if(j >= S - r) in = j - (S - r) + 1;
        uint32_t bg = sp_bg(y + j), c = mixc(bg, TH_FILL, fade);
        px_fill(x + in, y + j, S - 2 * in, 1, c);
    }
    int th = S * 50 / 100;                       /* "TH": 11 px type on 26 px */
    mono_text(x + (S - th) / 2, cy - th / 2 - th / 16, "TH", th, 1, 0xffffffu,
              mixc(sp_bg(cy), TH_FILL, fade), 0, fade);
    mono_text(x + S + gap, cy - nh / 2 - nh / 16, "Tech Haven Studios", nh, 0, SP_INK, 0, 1, fade);
    return S + gap + nw;
}
/* The ident: the mark alone, fading in and out, before HavenDOS's own
   screen. About 1.4 s; any key skips it (and is thrown away, so it is
   not taken as asking for the boot log). */
static void th_ident(void)
{
    int S = g_sh / 9;
    int need = th_mark(0, 0, S, 0, 0);
    if(need > g_sw * 8 / 10){ S = S * (g_sw * 8 / 10) / need; need = th_mark(0, 0, S, 0, 0); }
    if(S < 16) return;
    int x = (g_sw - need) / 2, cy = g_sh / 2;
    int x0 = x - 4, y0 = cy - S / 2 - 4, w = need + 8, h = S + 8;
    sp_band(0, g_sh, 0, g_sw);
    static const unsigned char steps[] = { 40, 90, 150, 210, 255 };
    int skip = 0;
    uint32_t t0 = klog_now_ms();
#define KEY_NOW() (keyboard_haschar() && (klog_now_ms() - t0 >= 300u ? 1 : ((void)keyboard_getchar(), 0)))
    for(int k = 0; k < (int)sizeof steps && !skip; k++){
        sp_band(y0, y0 + h, x0, x0 + w);
        th_mark(x, cy, S, steps[k], 1);
        sleep_ms(45);
        if(KEY_NOW()) skip = 1;
    }
    for(int t = 0; t < 900 && !skip; t += 30){ sleep_ms(30); if(KEY_NOW()) skip = 1; }
    for(int k = (int)sizeof steps - 2; k >= 0 && !skip; k--){
        sp_band(y0, y0 + h, x0, x0 + w);
        th_mark(x, cy, S, steps[k], 1);
        sleep_ms(40);
        if(KEY_NOW()) skip = 1;
    }
    while(keyboard_haschar()) (void)keyboard_getchar();
#undef KEY_NOW
}

static void px_furniture(void)
{
    int big = g_sh >= 700 ? 48 : 32, mid = g_sh >= 700 ? 20 : 16, small = g_sh >= 700 ? 16 : 13;
    int wy = g_sh * 30 / 100;
    sp_band(0, g_sh, 0, g_sw);
    sp_centre(HAVENDOS_NAME, wy, big, 1, SP_INK);
    {
        int ww = px_text_w(HAVENDOS_NAME, big, 1), rw = ww / 3, ry = wy + px_text_h(big, 1) + big / 6;
        px_fill((g_sw - rw) / 2, ry, rw, big / 12 > 2 ? big / 12 : 2, SP_RED);
        g_mark_x = g_sw / 2; g_mark_y = ry;
        sp_centre(HAVENDOS_VER " " HAVENDOS_CHANNEL "   \"" HAVENDOS_CODENAME "\"", ry + big / 3, mid, 0, SP_MUTE);
    }
    g_rr  = g_sh / 18;  if(g_rr < 14) g_rr = 14;
    g_dot = g_rr / 5;   if(g_dot < 3) g_dot = 3;
    g_rcx = g_sw / 2;   g_rcy = g_sh * 58 / 100;
    g_cap_h = px_text_h(small, 0) + 4;
    g_foot  = small + 6 + 16;
    g_cap_py = g_rcy + g_rr + g_dot + g_sh / 14;
#if HAVENDOS_PRERELEASE
    sp_centre(HAVENDOS_EA_LINE1, g_sh - 3 * g_cap_h - g_foot, small, 0, SP_WARN);
#endif
    if(g_lines > 8) sp_centre("press any key for the boot log", g_sh - 2 * g_cap_h - g_foot, small, 0, 0x5c636eu);
    {   /* v0.9.13.2: the studio's mark, small, at the foot */
        int S = small + 6, w = th_mark(0, 0, S, 255, 0);
        th_mark((g_sw - w) / 2, g_sh - S / 2 - 10, S, 255, 1);
    }
}
static void px_frame(void)
{
    int x0 = g_rcx - g_rr - g_dot - 2, x1 = g_rcx + g_rr + g_dot + 2;
    int y0 = g_rcy - g_rr - g_dot - 2, y1 = g_rcy + g_rr + g_dot + 2;
    int small = g_sh >= 700 ? 16 : 13;
    /* something cleared the screen under it (a mode set during init):
       everything again */
    if(vga_px_read(g_mark_x, g_mark_y) != SP_RED) px_furniture();
    sp_band(y0, y1, x0, x1);
    /* the track, then the comet over it, its head last and brightest */
    for(int i = 0; i < RING_N; i++){
        int x = g_rcx + ring_dx[i] * g_rr / 6, y = g_rcy + ring_dy[i] * g_rr / 3;
        px_round(x - g_dot, y - g_dot, 2 * g_dot, 2 * g_dot, g_dot, SP_DIM, sp_bg(y));
    }
    for(int i = TAIL_N - 1; i >= 0; i--){
        int k = ((g_head - i) % RING_N + RING_N) % RING_N;
        int x = g_rcx + ring_dx[k] * g_rr / 6, y = g_rcy + ring_dy[k] * g_rr / 3;
        static const uint32_t ink[TAIL_N] = { 0xe8e4dau, 0xe2673fu, 0x8a4a35u, 0x4a3a36u };
        px_round(x - g_dot, y - g_dot, 2 * g_dot, 2 * g_dot, g_dot, ink[i], sp_bg(y));
    }
    {
        uint32_t fg = g_cap_lvl == KLOG_ERR ? SP_ERR : g_cap_lvl == KLOG_WARN ? SP_WARN : SP_MUTE;
        sp_band(g_cap_py, g_cap_py + g_cap_h, 0, g_sw);
        sp_centre(g_cap, g_cap_py + 2, small, 0, fg);
    }
    if(g_lines == 9) sp_centre("press any key for the boot log", g_sh - 2 * g_cap_h - g_foot, small, 0, 0x5c636eu);
}


static void cls(void)
{
    int x, y;
    for(y = 0; y < vga_rows(); y++)
        for(x = 0; x < vga_cols(); x++)
            vga_putchar_at(' ', x, y, VGA_BLACK, VGA_BLACK);
}

static void centre(const char *s, int y, vga_color_t fg)
{
    int len = 0, x;
    while(s[len]) len++;
    x = (vga_cols() - len) / 2;
    if(x < 0) x = 0;
    vga_puts_at(s, x, y, fg, VGA_BLACK);
}

/* ── one frame ───────────────────────────────────────────────────────
   Everything is positioned from vga_cols()/vga_rows() rather than
   from 80x25. The console can be any grid since v0.8.8 and a splash
   nailed to 80x25 would sit in the top-left corner of a 1920x1080
   panel, which is the exact complaint this release set out to fix. */
/* ── the fixed furniture ─────────────────────────────────────────────
   Drawn once. The ring's box is the only thing that repaints, so the
   wordmark cannot flicker and cannot be painted over by a tail
   position -- which is what happened when the two overlapped. */
static int g_ring_y;      /* ring centre row   */
static int g_cap_y;       /* caption row       */

static void layout(void)
{
    int rows = vga_rows();
    int cy   = rows / 2;

    g_ring_y = cy + 2;
    g_cap_y  = g_ring_y + 5;

    /* On a short grid the caption matters more than the spacing: it is
       the last thing a wedged kernel will have said. */
    if(g_cap_y >= rows){
        g_cap_y  = rows - 1;
        g_ring_y = g_cap_y - 5;
    }
    if(g_ring_y < 4) g_ring_y = 4;
}

static void draw_furniture(void)
{
    int cy = g_ring_y - 2;
    centre(HAVENDOS_NAME,                      cy - 4, VGA_LIGHT_CYAN);
    centre(HAVENDOS_VER " " HAVENDOS_CHANNEL,  cy - 3, VGA_WHITE);
    centre("\"" HAVENDOS_CODENAME "\"",        cy - 2, VGA_DARK_GREY);
#if HAVENDOS_PRERELEASE
    /* v0.8.8.8. On the splash as well as after it, because the splash
       is the one screen that is up for the whole of init and the one
       somebody photographs when something goes wrong. */
    centre(HAVENDOS_EA_LINE1, g_ring_y + 4, VGA_YELLOW);
#endif
}

/* ── one frame ───────────────────────────────────────────────────────
   Everything is positioned from vga_cols()/vga_rows() rather than
   from 80x25. The console can be any grid since v0.8.8 and a splash
   nailed to 80x25 would sit in the top-left corner of a 1920x1080
   panel, which is the exact complaint this release set out to fix. */
static void draw(void)
{
    int cx = vga_cols() / 2;
    int i, x, y;

    if(g_px){ vga_px_direct(1); px_frame(); vga_px_direct(0); return; }   /* v0.9.9 */

    /* Clear the ring's own box and nothing else. */
    for(y = g_ring_y - 3; y <= g_ring_y + 3; y++)
        for(x = cx - 7; x <= cx + 7; x++)
            if(x >= 0 && x < vga_cols() && y >= 0 && y < vga_rows())
                vga_putchar_at(' ', x, y, VGA_BLACK, VGA_BLACK);

    /* ── THE WHOLE RING FIRST, DIM ────────────────────────────────────
       Looked at on a real boot, a four-position comet on its own did
       not read as a circle at all: four dots in the top-right of an
       empty space, with nothing to say they were part of anything.
       The dim ring is the track; the comet is the thing moving along
       it. That is the difference between a loading circle and a few
       characters that happen to change. */
    for(i = 0; i < RING_N; i++){
        x = cx + ring_dx[i];
        y = g_ring_y + ring_dy[i];
        if(x >= 0 && x < vga_cols() && y >= 0 && y < vga_rows())
            vga_putchar_at('.', x, y, VGA_DARK_GREY, VGA_BLACK);
    }

    /* ── then the comet, over the top ─────────────────────────────────
       Drawn head LAST so that where positions round to the same cell
       on a narrow grid, the brightest one wins rather than being
       buried under its own tail. */
    for(i = TAIL_N - 1; i >= 0; i--){
        int k = ((g_head - i) % RING_N + RING_N) % RING_N;
        x = cx + ring_dx[k];
        y = g_ring_y + ring_dy[k];
        if(x >= 0 && x < vga_cols() && y >= 0 && y < vga_rows())
            vga_putchar_at(tail_ch[i], x, y, tail_col[i], VGA_BLACK);
    }

    /* ── THE CAPTION IS THE LAST LOG LINE, IN FULL ────────────────────
       This is the part that keeps klog.h's promise. A kernel that
       wedges during init leaves the name of the step it wedged in on
       the screen. Truncating it to something tidy would throw away
       exactly the detail that matters when it is the last thing a
       machine ever said. */
    {
        vga_color_t fg = (g_cap_lvl == KLOG_ERR)  ? VGA_LIGHT_RED  :
                         (g_cap_lvl == KLOG_WARN) ? VGA_YELLOW     :
                                                    VGA_LIGHT_GREY;
        for(x = 0; x < vga_cols(); x++)
            vga_putchar_at(' ', x, g_cap_y, VGA_BLACK, VGA_BLACK);
        centre(g_cap, g_cap_y, fg);
    }

    /* The way out, said once it is likely to be read rather than on
       the first frame, when it would flash past. */
    if(g_lines > 8){
        y = vga_rows() - 2;
        if(y > g_cap_y)
            centre("press any key for the boot log", y, VGA_DARK_GREY);
    }

    vga_flush();
}

void bootsplash_begin(void)
{
    g_active  = 1;
    g_head    = 0;
    g_lines   = 0;
    g_cap[0]  = 0;
    g_cap_lvl = KLOG_OK;
    klog_set_echo(0);

    /* ── THROW AWAY WHAT GRUB LEFT BEHIND ─────────────────────────────
       FOUND BY BOOTING IT. The ENTER that chose a GRUB entry -- and
       its release code, which arrives a moment later -- are still in
       the 8042's buffer when this runs, because interrupts were only
       enabled a few instructions ago. Without this drain, the first
       log line saw a pending key, concluded the person had asked for
       the boot log, and dropped the splash before anyone had seen it.
       The loading screen appeared to work and then never showed up.

       Same shape as the crash-recovery window being dismissed by the
       dead app's unread ENTER, found in the same release. A keystroke
       that was meant for something else is not an answer to a
       question that had not been asked yet. */
    while(keyboard_haschar()) (void)keyboard_getchar();
    g_begin_ms = klog_now_ms();

    /* Lines come here from now on rather than scrolling. klog.h says
       why this is a pointer it installs rather than a call klog makes
       by name. */
    klog_set_sink(bootsplash_note);

    cls();
    /* v0.9.9: pixels, wherever there is a framebuffer */
    g_px = vga_fb_active() && vga_screen_w() >= 320 && vga_screen_h() >= 200;
    if(g_px){
        g_sw = vga_screen_w(); g_sh = vga_screen_h();
        vga_px_direct(1); th_ident(); px_furniture(); vga_px_direct(0);   /* v0.9.13.2: the studio first */
        /* GRUB's leftover key may arrive during the ident: the grace
           period below counts from here, not from before it */
        g_begin_ms = klog_now_ms();
        draw();
        return;
    }
    layout();
    draw_furniture();
    draw();
}

int bootsplash_active(void){ return g_active; }

void bootsplash_note(int level, const char *text)
{
    int i = 0;

    if(!g_active) return;

    /* ── THE KEY THAT DROPS IT ────────────────────────────────────────
       Checked here because this is the only place that runs
       repeatedly during init -- there is no loop in the boot path to
       put a poll in. One check per log line is plenty: a person
       holding a key down gets the log within a few milliseconds.

       keyboard_haschar() and not keyboard_getchar(), so the key that
       asked for the log is consumed deliberately below rather than
       being left to dismiss whatever comes next -- which is the bug
       the crash-recovery window had, where the dead app's unread
       ENTER closed the notice before it could be read. */
    /* The drain at begin() cannot catch a release code that has not
       arrived yet, so for the first quarter second anything in the
       buffer is still GRUB's and is thrown away rather than acted on.
       A person reaching for a key takes longer than that. */
    if(klog_now_ms() - g_begin_ms < 250u){
        while(keyboard_haschar()) (void)keyboard_getchar();
    } else if(keyboard_haschar()){
        (void)keyboard_getchar();
        bootsplash_end(1);
        return;
    }

    while(text[i] && i < (int)sizeof g_cap - 1){ g_cap[i] = text[i]; i++; }
    g_cap[i]  = 0;
    g_cap_lvl = level;
    g_head    = (g_head + 1) % RING_N;
    g_lines++;
    draw();
}

void bootsplash_end(int replay)
{
    if(!g_active) return;
    g_active = 0;
    klog_set_sink(0);
    cls();
    if(g_px){ g_px = 0; vga_px_direct(2); vga_flush(); }   /* v0.9.9: the cells again, every one */
    vga_set_cursor(0, 0);
    vga_set_color(VGA_LIGHT_GREY, VGA_BLACK);
    if(replay){
        /* Nothing is lost by turning the splash off: the ring buffer
           has every line, including the ones drawn as captions. */
        klog_set_echo(1);
        klog_dump();
    }
}

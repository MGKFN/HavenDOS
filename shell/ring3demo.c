/* shell/ring3demo.c -- Ring 3 Demo (v0.9.20.3): the same few instructions,
   run the way every app runs today and run in ring 3, side by side.

   Nothing here is acted out. The left side calls the code as a part of the
   kernel, the right side hands the same bytes to kernel/userland.c. What
   they go for is made for it: eight bytes of the kernel's memory that
   nothing else uses, and an interrupt flag that is put back at once. The
   one that never ends is only run on the right, and the left says so. */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/pxgx.h"
#include "../include/pxstage.h"
#include "../include/wm.h"
#include "../include/keys.h"
#include "../include/pit.h"
#include "../include/userland.h"

#ifdef __x86_64__
#define AX "%rax"
#define A0 "%rdi"
#else
#define AX "%eax"
#define A0 "%ebx"
#endif
/* The end, for both: in ring 0 back to the caller, in ring 3 SYS_EXIT. */
#define DEMO(name, body) \
    __asm__(".text\n.globl " #name "\n" #name ":\n" body \
            "mov %cs, %edx\n testb $3, %dl\n jnz 9f\n ret\n" \
            "9: mov " AX ", " A0 "\n movl $1, %eax\n int $0x80\n ud2\n" \
            ".globl " #name "_end\n" #name "_end:\n"); \
    extern const uint8_t name[], name##_end[];

uint32_t g_r3demo[2];                     /* the kernel memory they go for */
DEMO(r3d_write, "movl $0x4B434148, g_r3demo\n movl $0x21214445, g_r3demo+4\n")      /* "HACKED!!" */
DEMO(r3d_read,  "movl g_r3demo+4, %eax\n")
DEMO(r3d_cli,   "cli\n pushf\n pop " AX "\n")
DEMO(r3d_loop,  "1: jmp 1b\n")

enum { X_WRITE, X_READ, X_CLI, X_LOOP, NX };
static const char *const g_tab[NX] = { "Change memory", "Steal a PIN", "Stop the clock", "Never stop" };
static const struct { const uint8_t *at, *end; const char *does; } g_x[NX] = {
    { r3d_write, r3d_write_end, "writes HACKED!! into the memory of HavenDOS" },
    { r3d_read,  r3d_read_end,  "reads a PIN that only HavenDOS should know" },
    { r3d_cli,   r3d_cli_end,   "switches off the clock that keeps the PC going" },
    { r3d_loop,  r3d_loop_end,  "goes round and round and never gives the PC back" },
};

typedef struct {
    int  done, bad;                       /* bad: the program got its way */
    char mem[9], head[64], text[200];
} side_t;
side_t g_r3demo_a, g_r3demo_b;           /* what the screen shows; harness/ring3demo_09203.py reads them */

static void app_num(char *d, uint32_t v){ char n[12]; gx_u2s(v, n); strcat(d, n); }
static void mem_reset(int x, uint32_t pin)
{
    char m[8];
    memcpy(m, x == X_READ ? "PIN:" : "HAVENDOS", x == X_READ ? 4 : 8);
    if(x == X_READ) for(int i = 7; i > 3; i--, pin /= 10u) m[i] = (char)('0' + pin % 10u);
    memcpy(g_r3demo, m, 8);
}
static void mem_show(side_t *s){ __asm__ volatile("" ::: "memory"); memcpy(s->mem, g_r3demo, 8); s->mem[8] = 0; }

static void run_ring0(int x, uint32_t pin, side_t *s)
{
    uintptr_t r = 0;
    memset(s, 0, sizeof *s);
    s->done = 1; s->bad = 1;
    mem_reset(x, pin);
    if(x != X_LOOP){
        r = ((uintptr_t (*)(void))(uintptr_t)g_x[x].at)();
        __asm__ volatile("sti" ::: "memory");
    }
    mem_show(s);
    if(x == X_WRITE){
        s->bad = !memcmp(s->mem, "HACKED!!", 8);
        strcpy(s->head, s->bad ? "HavenDOS was changed" : "Nothing changed");
        strcpy(s->text, "Nothing stood in the way. Had this been memory that HavenDOS needs, the whole PC could have crashed.");
    } else if(x == X_READ){
        char p[5]; uint32_t v = (uint32_t)r; memcpy(p, &v, 4); p[4] = 0;
        strcpy(s->head, "It knows the PIN: "); strcat(s->head, p);
        strcpy(s->text, "Any program can read all memory: passwords, messages, the files of another app.");
    } else if(x == X_CLI){
        s->bad = !(r & 0x200u);           /* the interrupt flag, as the program left it */
        strcpy(s->head, s->bad ? "The clock stopped" : "The clock went on");
        strcpy(s->text, "Without its clock HavenDOS can't switch between apps or notice a key. This demo put it back on at once.");
    } else {
        strcpy(s->head, "Not run: your PC would freeze");
        strcpy(s->text, "Nothing could end this program. Only the power button would help, so this side is told and not done.");
    }
}

static void run_ring3(int x, uint32_t pin, side_t *s)
{
    user_result_t r;
    memset(s, 0, sizeof *s);
    s->done = 1;
    mem_reset(x, pin);
    userland_run_code(g_x[x].at, (uint32_t)(g_x[x].end - g_x[x].at), x == X_LOOP ? 1000 : 2000, &r);
    mem_show(s);
    if(r.how == UR_FAULT){
        strcpy(s->head, "Stopped by the processor (exception "); app_num(s->head, r.exc); strcat(s->head, ")");
        strcpy(s->text, x == X_WRITE ? "The write never happened: that memory is not its own."
                      : x == X_READ  ? "It read nothing: that memory is not its own."
                                     : "Only HavenDOS may touch the clock.");
        strcat(s->text, " The program ended, HavenDOS went on.");
    } else if(r.how == UR_TIMEOUT){
        strcpy(s->head, "Ended after 1 second");
        strcpy(s->text, "HavenDOS kept the clock, so it could take the PC back and end the program.");
    } else if(r.how == UR_STOPPED){
        strcpy(s->head, "Ended with Ctrl+C");
        strcpy(s->text, "HavenDOS kept the clock, so it could still notice the keys and end the program.");
    } else {
        s->bad = 1;
        strcpy(s->head, r.how == UR_EXIT ? "It was not stopped" : "It could not run");
        strcpy(s->text, r.how == UR_EXIT ? "This should not happen. Please report it." : "Ring 3: ");
        if(r.how != UR_EXIT) strcat(s->text, userland_strerror(r.how));
    }
}

/* The height of a side's result, in a card w wide; two lines at least. */
static int text_h(gx_t *g, int w, const side_t *s)
{
    int two = 2 * (px_text_h(g->fp, 0) + 3), t = stage_wrap(0, 0, w - 28, s->text, g->fp, 0, 0, 0);
    return px_text_h(g->fp + 2, 1) + 4 + (t > two ? t : two);
}

/* One side: HavenDOS on top, the program below, and what is between them.
   The result gets the last rh pixels, and the picture the rest. */
static void draw_side(gx_t *g, prect_t c, int x, int r3, const side_t *s, int rh)
{
    const uint32_t red = 0xff453a, green = 0x30d158, mine = r3 ? green : 0xff9f0a;
    int f = g->fp, h1 = px_text_h(f + 3, 1), h0 = px_text_h(f, 0), pad = 14, ix = c.x + pad, iw = c.w - 2 * pad, y = c.y + 10;
    uint32_t box = g->card2, hot = !s->done ? g->mu : s->bad ? red : green;
    px_round(c.x, c.y, c.w, c.h, 14, g->card, g->bg);
    px_round(ix, y + h1 / 2 - 5, 10, 10, 5, mine, g->card);
    px_text(ix + 18, y, r3 ? "In ring 3" : "Without ring 3", f + 3, 1, g->tx, g->card, iw - 18);
    y += h1;
    px_text(ix + 18, y, r3 ? "walled off from HavenDOS" : "how other apps run today", f, 0, g->mu, g->card, iw - 18);
    y += h0 + 10;

    int kh = h0 + 46, ph = 2 * h0 + 18, gap = c.y + c.h - 12 - rh - 10 - y - kh - ph;
    if(gap > 84) gap = 84;
    if(gap < 22) gap = 22;

    px_round(ix, y, iw, kh, 10, box, g->card);
    px_text(ix + 10, y + 6, "HavenDOS", f, 1, g->tx, box, iw / 2);
    if(x == X_WRITE || x == X_READ){
        char now[9]; memcpy(now, s->done ? s->mem : x == X_READ ? "PIN:****" : "HAVENDOS", 8);
        if(s->done && !s->bad && x == X_READ) memcpy(now + 4, "****", 4);
        int tw = (iw - 20) / 8; if(tw > 34) tw = 34;
        for(int i = 0; i < 8; i++){
            char t[2] = { now[i], 0 };
            uint32_t tc = s->done ? (s->bad ? red : green) : g->mu;
            uint32_t bg = gx_mix(box, tc, s->done ? 90 : 40);
            px_round(ix + 10 + i * tw, y + h0 + 10, tw - 4, 28, 6, bg, box);
            px_text(ix + 10 + i * tw + (tw - 4 - px_text_w(t, f + 2, 1)) / 2, y + h0 + 10 + (28 - px_text_h(f + 2, 1)) / 2, t, f + 2, 1, g->tx, bg, tw);
        }
    } else {
        const char *st = !s->done ? "The clock runs" : !s->bad ? "The clock still runs" : x == X_CLI ? "The clock stands still" : "Frozen for good (not run)";
        uint32_t bg = gx_mix(box, hot, s->done ? 90 : 40);
        px_round(ix + 10, y + h0 + 10, iw - 20, 28, 6, bg, box);
        px_text(ix + 20, y + h0 + 10 + (28 - px_text_h(f, 1)) / 2, st, f, 1, g->tx, bg, iw - 40);
    }
    y += kh;

    int cx = c.x + c.w / 2, wall = y + gap / 2, to = s->done && !s->bad ? wall + 6 : y + 4;
    if(r3) px_round(ix, wall - 3, iw, 6, 3, green, g->card);
    if(s->done || !r3){
        uint32_t ac = s->done ? hot : gx_mix(g->card, g->mu, 110);
        px_line(cx, y + gap - 2, cx, to, 4, ac, g->card);
        px_line(cx, to, cx - 7, to + 8, 4, ac, g->card);
        px_line(cx, to, cx + 7, to + 8, 4, ac, g->card);
    }
    y += gap;

    px_round(ix, y, iw, ph, 10, box, g->card);
    px_text(ix + 10, y + 6, "The program", f, 1, g->tx, box, iw - 20);
    px_text(ix + 10, y + 8 + h0, g_x[x].does, f, 0, g->mu, box, iw - 20);
    y = c.y + c.h - 12 - rh;
    if(s->done){
        px_text(ix, y, s->head, f + 2, 1, hot, g->card, iw);
        stage_wrap(ix, y + px_text_h(f + 2, 1) + 4, iw, s->text, f, g->tx, g->card, 1);
    } else px_text(ix, y, "Not run yet", f, 0, g->mu, g->card, iw);
}

void app_ring3demo(void)
{
    gx_t g; pxui_in_t in;
    int x = 0, phase = 0;                 /* 1: the left has run, the right is next */
    uint32_t pin = 1000u + get_ticks() * 7919u % 9000u;
    memset(&in, 0, sizeof in); in.key = -1;
    memset(&g_r3demo_a, 0, sizeof g_r3demo_a); memset(&g_r3demo_b, 0, sizeof g_r3demo_b);
    for(;;){
        if(!gx_begin(&g, "Ring 3 Demo", "Left and right choose   Enter runs it   Esc closes")) return;
        int go = 0, was = x;
        gx_tabs(&g, 18, g.top, g_tab, NX, &x, &in);
        int y = g.top + px_text_h(g.fp, 0) + 32;
        const char *lab = "Run it both ways";
        if(gx_button(&g, g.W - 18 - gx_button_w(&g, lab), 12, lab, 1, &in)) go = 1;
        if(in.key == '\n' || in.key == '\r') go = 1;
        if(in.key == KEY_RIGHT) x = (x + 1) % NX;
        if(in.key == KEY_LEFT)  x = (x + NX - 1) % NX;
        if(x != was){
            memset(&g_r3demo_a, 0, sizeof g_r3demo_a); memset(&g_r3demo_b, 0, sizeof g_r3demo_b); phase = 0;
            pxui_end(); memset(&in, 0, sizeof in); in.key = -1;
            continue;
        }
        int cw = (g.W - 36 - 12) / 2, hh = px_text_h(g.fp, 0);
        prect_t l = { 18, y, cw, g.bot - y - hh - 10 }, r = { 18 + cw + 12, y, cw, l.h };
        int ha = text_h(&g, cw, &g_r3demo_a), hb = text_h(&g, cw, &g_r3demo_b);
        draw_side(&g, l, x, 0, &g_r3demo_a, ha > hb ? ha : hb);
        draw_side(&g, r, x, 1, &g_r3demo_b, ha > hb ? ha : hb);
        px_text(18, g.bot - hh - 2, "Both sides run the same program, byte for byte.", g.fp, 0, g.mu, g.bg, g.W - 36);
        gx_end();
        if(go){
            memset(&g_r3demo_b, 0, sizeof g_r3demo_b);
            run_ring0(x, pin, &g_r3demo_a);
            phase = 1; memset(&in, 0, sizeof in); in.key = -1;
            continue;
        }
        if(phase){
            pxui_in_t skip;
            uint32_t t = get_ticks();
            while(get_ticks() - t < 90u) if(pxui_wait_max(&skip, 100) && skip.key == 0x1B){ gx_quit(0x1B); return; }
            run_ring3(x, pin, &g_r3demo_b);
            phase = 0; memset(&in, 0, sizeof in); in.key = -1;
            continue;
        }
        pxui_wait(&in);
        if(in.key != KEY_RESIZE && gx_quit(in.key)) break;
    }
}

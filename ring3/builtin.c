/* ring3/builtin.c -- built-in apps as ring 3 programs.

   A built-in app is part of the kernel and calls what it likes there. For
   ring 3 the same source is built a second time, as one program for all of
   them, with this file in the place of the kernel. shell/ring3apps.c says
   which apps there are and which files each may have, and starts it.

   To add an app: its source in tools/make_ring3.py, its name in APPS below
   and in shell/ring3apps.c. What it calls and is not here yet, the link
   names. Settings and disks do not belong here: a call that can change the
   system needs a check of its own in sys_gate(). */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/pxui.h"
#include "../include/wm.h"
#include "../sdk/include/haven_abi.h"
#include "../sdk/include/haven_gl.h"
#include "syswire.h"
#include "host.inc"

extern int app_2048_px(void), app_tetris_px(void), app_snake_px(void), app_memory_px(void), app_tictactoe_px(void), app_breakout_px(void), app_pong_px(void), app_mines_px(void);
static const struct { const char *id; int (*run)(void); } APPS[] = {
    { "2048", app_2048_px }, { "tetris", app_tetris_px }, { "snake", app_snake_px }, { "memory", app_memory_px },
    { "tictactoe", app_tictactoe_px }, { "breakout", app_breakout_px }, { "pong", app_pong_px }, { "mines", app_mines_px },
};

/* ── the window ──────────────────────────────────────────────────── */

int  pxui_begin(void)   { stale(); return (int)sys(SYW_BEGIN, 0, 0, 0, 0); }
void pxui_end(void)     { }
void pxui_present(void) { S->present(); }
void pxui_poll(pxui_in_t *in)                  { sys(SYW_INPUT, P(in), (uintptr_t)-1, 0, 0); stale(); }
int  pxui_wait(pxui_in_t *in)                  { int r = (int)sys(SYW_INPUT, P(in), 0, 0, 0); stale(); return r; }
int  pxui_wait_max(pxui_in_t *in, uint32_t ms) { int r = (int)sys(SYW_INPUT, P(in), ms ? ms : 1, 0, 0); stale(); return r; }
int  chrome_take_close(void) { return (int)sys(SYW_CLOSE, 0, 0, 0, 0); }
void appptr_shape(int shape) { S->pointer(shape); }
int  pxui_hit(prect_t r, const pxui_in_t *in) { return in && in->in && in->mx >= r.x && in->my >= r.y && in->mx < r.x + r.w && in->my < r.y + r.h; }

/* ── drawing: shapes here, letters and icons in the kernel, which has them ── */

static inline void wm_px(int x, int y, uint32_t c) { if (g_cv && x >= 0 && y >= 0 && x < g_w && y < g_h) g_cv[y * g_w + x] = c; }
static inline uint32_t mix(uint32_t fg, uint32_t bg, uint32_t a)
{
    uint32_t ia = 255u - a;
    return ((((fg >> 16) & 0xFF) * a + ((bg >> 16) & 0xFF) * ia) / 255u) << 16 | ((((fg >> 8) & 0xFF) * a + ((bg >> 8) & 0xFF) * ia) / 255u) << 8 |
           ((fg & 0xFF) * a + (bg & 0xFF) * ia) / 255u;
}
static inline uint32_t bg_at(uint32_t bg, int x, int y) { (void)x; (void)y; return bg; }      /* the wallpaper is not an app's */
#define px_round shape_round
#define px_line  shape_line
#include "../drivers/px_shapes.inc"
#undef px_round
#undef px_line
void px_fill(int x, int y, int w, int h, uint32_t c)                              { prect_t r = { x, y, w, h }; pxui_fill(r, c); }
void px_round(int x, int y, int w, int h, int r, uint32_t c, uint32_t bg)         { vga_wm_canvas(0, 0); shape_round(x, y, w, h, r, c, bg); }
void px_line(int x0, int y0, int x1, int y1, int t, uint32_t c, uint32_t bg)      { vga_wm_canvas(0, 0); shape_line(x0, y0, x1, y1, t, c, bg); }
int  px_text(int x, int y, const char *s, int px, int bold, uint32_t fg, uint32_t bg, int maxw)
{
    syw_text_t a = { x, y, px, bold, maxw, fg, bg };
    return (int)sys(SYW_TEXT, P(s), P(&a), 0, 0);
}
void px_icon(int x, int y, int icon, int size, uint32_t bg) { syw_text_t a = { x, y, size, icon, 0, 0, bg }; sys(SYW_ICON, P(&a), 0, 0, 0); }
int  px_icon_size(int want)         { return (int)sys(SYW_ICON_SIZE, (uintptr_t)want, 0, 0, 0); }
int  wm_icon_find(const char *name) { return (int)sys(SYW_ICON_FIND, P(name), 0, 0, 0); }

/* ── the keyboard, time, chance ──────────────────────────────────── */

int  kbd_raw_get(int *code, int *down) { return S->key_event((int32_t *)code, (int32_t *)down); }
int  kbd_raw_start(void) { int c, d; while (kbd_raw_get(&c, &d)) { } return 1; }       /* the first question turns it on */
void kbd_raw_stop(void)  { }                                                         /* when the app ends */
int  keyboard_mods(void) { return S->mods(); }
int  task_is_front(void) { return (int)sys(SYW_FRONT, 0, 0, 0, 0); }
uint32_t get_ticks(void)   { return S->ms() / 10u; }
uint32_t entropy_u32(void) { return S->entropy(); }

/* ── files: the few it is listed with ────────────────────────────── */

const char *current_username(void)
{
    static char u[40];
    if (!u[0]) sys(SYW_USER, P(u), 0, 0, 0);
    return u;
}
int vfs_read(const char *p, char *b, uint32_t cap)       { return (int)sys(SYW_READ, P(p), P(b), cap, 0); }
int vfs_write(const char *p, const char *b, uint32_t n)  { return (int)sys(SYW_WRITE, P(p), P(b), n, 0); }
int vfs_mkdir(const char *p) { (void)p; return 0; }          /* writing makes the folder */

#ifdef R3TEST
#include "../tests/ring3builtin.inc"
#endif

/* ── the way in ──────────────────────────────────────────────────── */

const struct { char magic[8]; uint32_t bytes; } g_stack __attribute__((used)) = { { 'H', 'V', 'S', 'T', 'A', 'C', 'K', ':' }, 128 * 1024 };

int32_t __attribute__((used, visibility("default"))) hv_start(const haven_abi_t *abi)
{
    char id[16];
    int rc = 0;
    S = abi;
    __asm__ volatile("" : : "r"(&g_stack));               /* keeps it in the file */
    if (sys(SYW_START, P(id), 0, 0, 0) < 0) return 0;
#ifdef R3TEST
    r3test(id);
#endif
    for (unsigned i = 0; i < sizeof APPS / sizeof APPS[0]; i++) if (!strcmp(APPS[i].id, id)) rc = APPS[i].run();
    S->exit(rc ? 0 : SYW_NO_WINDOW);
}

/* shell/chrome.c -- an app's window: title bar and taskbar (v0.9.6.5)
 *
 * Kyan, 16 Nov: "I would like that the taskbar is visible at all times,
 * with the X, full screen and minimize buttons at the window's top bar."
 *
 * Until now an open app owned the whole screen (or an 80x25 box in the
 * middle of it, with a title bar that said "ESC closes"), and the
 * taskbar was the desktop's alone. Now every app opened from the
 * desktop is a window:
 *
 *   row 0 (or the row above a boxed app)  the title bar:
 *       the app's name ....................... [ _ ] [ [] ] [ X ]
 *   in between                             the app, in a viewport
 *   the last row                           the taskbar: Start, a chip
 *                                          for every open app, the clock
 *
 *   _    minimize: the desktop comes forward; the app stays open on the
 *        taskbar (exactly Alt+Tab to the desktop)
 *   []   full screen: no title bar, no taskbar -- the app has the whole
 *        screen; F11 or Alt+Enter brings them back (a boxed 80x25 app
 *        keeps its title bar, centred on the whole screen)
 *   X    ESC, which is how every app here closes -- or, in a sub-screen,
 *        goes back a level. Kyan's choice: nothing unsaved is thrown away
 *   Start  the desktop, with its start menu open
 *   a chip that app, brought forward
 *
 * How it gets the clicks: drivers/mouse.c keeps the pointer on the whole
 * screen since 0.9.6.5, gives an app coordinates inside its own box, and
 * keeps a click made OUTSIDE the box for this file. keyboard_getchar()
 * calls chrome_hook() before the mouse layer (shell/uimouse.c); it draws
 * the pointer while it is outside the box and acts on the click.
 *
 * Per task, like everything an app has: a slot's state is reset when a
 * new task takes it.
 */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/vga.h"
#include "../include/keys.h"
#include "../include/task.h"
#include "../include/chrome.h"
#include "../include/wm.h"

extern void     mouse_get_phys(int *x, int *y);
extern int      mouse_outside(void);
extern int      mouse_is_ready(void);
extern int      mouse_take_clicks(void);
extern void     mouse_clamp_to_grid(void);
extern uint32_t get_ticks(void);
extern void     rtc_get_time(uint8_t *h, uint8_t *m, uint8_t *s);
extern void     keyboard_inject(int c);
extern void     keyboard_set_chrome_hook(int (*fn)(int));
extern void     toast_info(const char *m);
extern void     toast_warning(const char *m) __attribute__((weak));

/* ── the layout, pure ────────────────────────────────────────────────── */
/* v0.9.8: how many rows the title bar and the taskbar take. One, except
   with the window manager on a small cell (8x16), where a 16-pixel bar
   would be too small to hold an icon and a title: two. */
static int ch_tr = 1;
void chrome_layout(int pw, int ph, int boxed, int full, ch_layout_t *L)
{
    int tr = ch_tr;
    memset(L, 0, sizeof *L);
    L->title_y = -1; L->bar_y = -1; L->boxed = boxed; L->full = full;
    if(!boxed){
        if(!full && pw >= 80 && ph - 2 * tr >= 25){
            L->vx = 0; L->vy = tr; L->vw = pw; L->vh = ph - 2 * tr;
            L->title_y = 0; L->title_x0 = 0; L->title_x1 = pw - 1;
            L->bar_y = ph - tr; L->viewport = 1;
        } else {
            L->vx = 0; L->vy = 0; L->vw = pw; L->vh = ph;     /* whole screen */
            L->viewport = 0;
        }
        return;
    }
    /* boxed: an 80x25 box, a title row above it, a frame row below it */
    if(pw < 82 || ph < 25 + tr + 1){                         /* no room for a box */
        L->vx = 0; L->vy = 0; L->vw = pw; L->vh = ph; L->viewport = 0; L->boxed = 0;
        return;
    }
    L->vw = 80; L->vh = 25; L->vx = (pw - 80) / 2; L->viewport = 1;
    if(!full && ph >= 25 + 2 * tr + 1){
        int top = (ph - tr - (25 + tr + 1)) / 2;   /* rows 0 .. ph-1-tr hold it */
        L->title_y = top; L->vy = top + tr; L->bar_y = ph - tr;
    } else {
        L->vy = (ph - 25) / 2;
        if(L->vy < tr) L->vy = tr;
        L->title_y = L->vy - tr;
    }
    L->title_x0 = L->vx - 1; L->title_x1 = L->vx + 80;
}

/* The three buttons, right-aligned on the title row: " _ " "[ ]" " X " */
#define BTN_W 3
static int g_close_req;      /* v0.9.6.6: see chrome_take_close() */
static int btn_x(const ch_layout_t *L, int which)   /* 0 min, 1 max, 2 close */
{
    return L->title_x1 - (3 - which) * (BTN_W + 1) + 1;
}

/* Taskbar: "Start", the pinned apps (v0.9.7, four cells each), then
   chips of CHIP_W, the clock at the right. The pins come from
   shell/desktop.c, the same list the desktop's own bar shows. */
#define PIN_X0  8
#define PIN_W   4
extern int         desktop_tbpin_count(void);
extern const char *desktop_tbpin_icon(int i);
extern void        desktop_tbpin_open(int i);
static int chip_x0(void){ int n = desktop_tbpin_count(); return PIN_X0 + n * PIN_W + (n ? 1 : 0); }
#define CHIP_X0 chip_x0()
#define CHIP_W  14

int chrome_hit(const ch_layout_t *L, int pw, int x, int y, int *chip)
{
    int i;
    if(chip) *chip = -1;
    if(L->title_y >= 0 && y == L->title_y && x >= L->title_x0 && x <= L->title_x1){
        for(i = 0; i < 3; i++)
            if(x >= btn_x(L, i) && x < btn_x(L, i) + BTN_W)
                return i == 0 ? CH_MIN : i == 1 ? CH_FULL : CH_CLOSE;
        return CH_TITLE;
    }
    if(L->bar_y >= 0 && y == L->bar_y){
        if(x < 7) return CH_START;
        if(x >= PIN_X0 && x < PIN_X0 + desktop_tbpin_count() * PIN_W){
            if(chip) *chip = (x - PIN_X0) / PIN_W;
            return CH_PIN;
        }
        if(x >= CHIP_X0 && x < pw - 7){
            if(chip) *chip = (x - CHIP_X0) / CHIP_W;
            return CH_CHIP;
        }
        return CH_BAR;
    }
    return CH_NONE;
}

/* ── per task ────────────────────────────────────────────────────────── */
typedef struct { int16_t x0, y0, x1, y1; } zone_t;   /* v0.9.20.2: thousandths of the space above the taskbar */
typedef struct {
    uint32_t    id;
    int         on, boxed, full;
    const char *name;
    uint32_t    sig;            /* what the chrome showed last          */
    uint32_t    next_check;     /* ticks                                */
    int         grown;          /* v0.9.6.6: full screen at 80x25, filled */
    int         pc, pr;         /* ... and the grid to go back to         */
    int         moved, wx, wy;  /* v0.9.8: where it was dragged to (px)    */
    int         solo;           /* v0.9.8: it has the whole screen         */
    int         maxed;          /* v0.9.8.2: maximised, title bar and taskbar kept */
    /* v0.9.9: a window of any size */
    int         flags;          /* CHF_*                                   */
    int         zoom, gw, gh;   /* the grid a zooming app keeps            */
    int         vx0, vy0;       /* where its viewport sits in its console  */
    int         has_rect, rx, ry, rw, rh;   /* floating: content, px      */
    int         snap;           /* v0.9.20.2: snapped, to the zone z       */
    zone_t      z;
    int         resync;         /* given another place while it was behind */
    int         skip;           /* rows of its own header not shown        */
    int         lw, lh;         /* the size the app last laid out for      */
    int         lpw, lph;       /* v0.9.10: ... in pixels, for a pixel app */
    uint32_t    click_t;        /* a double click on the title bar         */
    int         group;          /* v0.9.21: tabs with the same number share a window */
    uint32_t    tabseq;         /* their order                             */
} ch_task_t;
static ch_task_t g_t[TASK_MAX];
static void (*g_surround)(int vx, int vy, int vw, int vh, const char *name);
static int g_chip_slot[16], g_nchips;

static ch_task_t *me(void)
{
    int s = task_current();
    if(s < 0 || s >= TASK_MAX) return 0;
    if(g_t[s].id != task_id(s)){ memset(&g_t[s], 0, sizeof g_t[s]); g_t[s].id = task_id(s); }
    return &g_t[s];
}

/* ── tabs (v0.9.21) ──────────────────────────────────────────────────
   A tab is a window like any other, with its own task and console, so a
   command in one goes on while another is looked at. Windows with the
   same group number are tabs of one: one of them shows, where and as big
   as the one before it, and the others are hidden. */
static int g_groups, g_tab_from, g_close_slot;     /* g_close_slot: see WMP_CLOSE */
static uint32_t g_tabseq, g_close_t;
static int g_close_group;                          /* the X of a window with tabs: all of them */
static void wm_bring(int slot);
static int wm_managed(void);

static int tabs_of(int group, int *out)
{
    int n = 0;
    for(int s = 1; s < TASK_MAX && group; s++){
        if(!g_t[s].on || g_t[s].group != group || g_t[s].id != task_id(s) || !vga_wm_is_open(s)) continue;
        int j = n++;
        while(j > 0 && g_t[out[j - 1]].tabseq > g_t[s].tabseq){ out[j] = out[j - 1]; j--; }
        out[j] = s;
    }
    return n;
}
/* s takes the place of the tab that shows now; the caller brings it */
static void tab_swap(int s)
{
    int l[TASK_MAX], n = tabs_of(g_t[s].group, l), from = 0;
    for(int i = 0; i < n; i++) if(l[i] != s && !vga_wm_tab_hidden(l[i])) from = l[i];
    if(from){
        ch_task_t *a = &g_t[from], *b = &g_t[s]; int x, y, w, h, W, H;
        b->has_rect = a->has_rect; b->rx = a->rx; b->ry = a->ry; b->rw = a->rw; b->rh = a->rh;
        b->maxed = a->maxed; b->snap = a->snap; b->z = a->z; b->moved = a->moved;
        vga_wm_rect(from, &x, &y, &w, &h);
        vga_wm_rect(s, 0, 0, &W, &H);
        if(w != W || h != H || vga_wm_mode_of(from) != vga_wm_mode_of(s)) b->resync = 1;    /* its own task lays it out again */
        if(!W) return;                                  /* just opened: chrome_begin_ex() comes back when it has a place */
        vga_wm_move(s, x, y);
    }
    for(int i = 0; i < n; i++) vga_wm_set_tabs(l[i], l, n);
    vga_wm_raise(s);
    vga_wm_tab_hide(s, 0);
    for(int i = 0; i < n; i++) if(l[i] != s) vga_wm_tab_hide(l[i], 1);
}
static void tab_show(int s)
{
    if(s <= 0 || s == task_current()) return;
    chrome_leave_front();
    tab_swap(s);
    wm_bring(s);
}
static void tab_step(ch_task_t *t, int by)
{
    int l[TASK_MAX], n = tabs_of(t->group, l), i = 0;
    while(i < n && l[i] != task_current()) i++;
    if(n > 1) tab_show(l[(i + by + n) % n]);
}
void chrome_tab_new(void)
{
    extern int desktop_new_terminal(void) __attribute__((weak));
    ch_task_t *t = me();
    if(!t || !t->on || !t->group || !desktop_new_terminal) return;
    int s = desktop_new_terminal();
    if(s < 0){ if(toast_warning) toast_warning("No more windows or tabs can be open: close one first"); return; }
    chrome_leave_front();
    g_tab_from = task_current();
    if(task_set_front(s) == 0 && task_policy() != TP_RUN) task_wait_front();
}
/* what this tab is doing: the folder at the prompt, or the command */
void chrome_tab_label(const char *what)
{
    ch_task_t *t = me();
    if(t && t->on && t->group && wm_managed()) vga_wm_tab_name(task_current(), what);
}
/* this one closes: the next one shows, not the desktop */
static void tab_leave(ch_task_t *t)
{
    int l[TASK_MAX], n = tabs_of(t->group, l), i = 0, cur = task_current(), g = t->group;
    while(i < n && l[i] != cur) i++;
    if(n < 2 || i == n){ if(g_close_group == g) g_close_group = 0; t->group = 0; return; }
    int s = l[i + 1 < n ? i + 1 : i - 1], hid = vga_wm_tab_hidden(cur);
    for(int k = i; k + 1 < n; k++) l[k] = l[k + 1];
    n--;
    if(!hid) tab_swap(s);
    t->group = 0;
    for(int k = 0; k < n; k++) vga_wm_set_tabs(l[k], l, n);
    if(hid) return;
    if(g_close_group == g){ g_close_slot = s; g_close_t = get_ticks(); }
    if(task_front() == cur) task_set_front(s);
}

void chrome_set_surround(void (*fn)(int, int, int, int, const char *)){ g_surround = fn; }

static void put(int x, int y, const char *s, int fg, int bg, int max)
{
    uint16_t a = (uint16_t)(((bg & 0x0F) << 4 | (fg & 0x0F)) << 8);
    while(*s && max-- > 0) vga_phys_write(x++, y, (uint16_t)(a | (uint8_t)*s++));
}
static void fill(int x0, int x1, int y, int fg, int bg)
{
    uint16_t a = (uint16_t)(((bg & 0x0F) << 4 | (fg & 0x0F)) << 8);
    for(; x0 <= x1; x0++) vga_phys_write(x0, y, (uint16_t)(a | ' '));
}

static void draw_title(const ch_layout_t *L, const char *name)
{
    int y = L->title_y, x0 = L->title_x0 < 0 ? 0 : L->title_x0, x1 = L->title_x1;
    if(y < 0) return;
    if(x1 >= vga_phys_cols()) x1 = vga_phys_cols() - 1;
    fill(x0, x1, y, VGA_BLACK, VGA_CYAN);
    put(x0 + 2, y, name ? name : "App", VGA_BLACK, VGA_CYAN, x1 - x0 - 30);
    /* the old title bar's promise, kept where there is room for it.
       v0.9.6.6: not for the Shell, whose ESC clears the line -- it closes
       with `exit` or the X, and the bar said otherwise on the HP. */
    if(btn_x(L, 0) - 12 > x0 + 4 + (name ? (int)strlen(name) : 3)){
        int shell = name && (!strcmp(name, "Shell") || !strcmp(name, "Terminal"));
        put(btn_x(L, 0) - 12, y, shell ? "exit closes" : "ESC closes", VGA_BLACK, VGA_CYAN, 11);
    }
    put(btn_x(L, 0), y, " _ ", VGA_BLACK, VGA_LIGHT_GREY, 3);
    put(btn_x(L, 1), y, L->full ? "[=]" : "[ ]", VGA_BLACK, VGA_LIGHT_GREY, 3);
    put(btn_x(L, 2), y, " X ", VGA_WHITE, VGA_RED, 3);
}

static uint32_t bar_sig(void)
{
    uint8_t h, m, s; uint32_t sig = 0; int i;
    rtc_get_time(&h, &m, &s);
    sig = (uint32_t)h * 60u + m;
    for(i = 1; i < TASK_MAX; i++)
        if(task_state(i) == TS_READY || task_state(i) == TS_WAIT) sig ^= (task_id(i) * 2654435761u) + (uint32_t)i;
    return sig ^ ((uint32_t)task_current() << 24);
}

static void draw_bar(int y)
{
    int pw = vga_phys_cols(), i, x = CHIP_X0, cur = task_current();
    uint8_t h, m, s; char clk[6];
    if(y < 0) return;
    fill(0, pw - 1, y, VGA_WHITE, VGA_DARK_GREY);
    put(0, y, " Start ", VGA_BLACK, VGA_LIGHT_CYAN, 7);
    for(i = 0; i < desktop_tbpin_count() && PIN_X0 + (i + 1) * PIN_W < pw - 7; i++){
        const char *ic = desktop_tbpin_icon(i);
        int px = PIN_X0 + i * PIN_W;
        put(px, y, " ", VGA_WHITE, VGA_DARK_GREY, 1);
        put(px + 1, y, ic, VGA_BLACK, VGA_LIGHT_GREY, 2);
        put(px + 3, y, " ", VGA_WHITE, VGA_DARK_GREY, 1);
    }
    g_nchips = 0;
    for(i = 1; i < TASK_MAX && x + CHIP_W <= pw - 7 && g_nchips < 16; i++){
        const char *n;
        if(task_state(i) != TS_READY && task_state(i) != TS_WAIT) continue;
        n = task_name(i);
        put(x, y, " ", VGA_WHITE, i == cur ? VGA_BLUE : VGA_DARK_GREY, 1);
        fill(x + 1, x + CHIP_W - 2, y, VGA_WHITE, i == cur ? VGA_BLUE : VGA_DARK_GREY);
        put(x + 1, y, n, VGA_WHITE, i == cur ? VGA_BLUE : VGA_DARK_GREY, CHIP_W - 3);
        g_chip_slot[g_nchips++] = i;
        x += CHIP_W;
    }
    rtc_get_time(&h, &m, &s);
    clk[0] = (char)('0' + h / 10); clk[1] = (char)('0' + h % 10); clk[2] = ':';
    clk[3] = (char)('0' + m / 10); clk[4] = (char)('0' + m % 10); clk[5] = 0;
    put(pw - 6, y, clk, VGA_WHITE, VGA_DARK_GREY, 5);
}

/* v0.9.8.1: a window the window manager draws -- an app in a task of its
   own. An app the desktop runs INLINE, in its own console (safe paths,
   no task free), has the screen to itself (shell/desktop.c makes it solo)
   and its window drawn in cells, as before 0.9.8: otherwise it showed the
   desktop's icons painted over it, and no title bar (Kyan's photos). */
static int wm_managed(void){ return vga_wm_on() && task_current() > 0; }

static void current_layout(ch_task_t *t, ch_layout_t *L)
{
    if(wm_managed()) ch_tr = vga_wm_title_rows();      /* v0.9.8 */
    chrome_layout(vga_phys_cols(), vga_phys_rows(), t->boxed, t->full, L);
}

/* ── v0.9.8: THE WINDOW, IN PIXELS ────────────────────────────────────
   With the window manager on, nothing of the window is drawn into the
   app's console any more: drivers/wm_core.inc draws the title bar, the
   edge and the shadow, and shows the app's viewport wherever the window
   is.

   ── v0.9.9: AND ANY SIZE ─────────────────────────────────────────────
   Kyan, 25 Nov: "i want smth like windows or linux". A window's size is
   no longer the app's: it is a rectangle of pixels the person drags out
   of an edge or a corner, snaps to half the screen, maximises. What the
   app sees follows one of two rules (include/chrome.h):
     reflow  more or fewer cells, the console's own size -- the Terminal
             gets more lines and columns, like any terminal;
     zoom    the same grid (80x25 for every app laid out for it) with
             bigger or smaller cells -- the app fills its window at any
             size, until it is rebuilt to lay itself out (0.9.11-0.9.14).
   80x25 is no longer a box in the middle of anything. */
#define CH_MIN_COLS 40
#define CH_MIN_ROWS 10
/* The space windows have: above the taskbar, and across only as far as
   the pointer reaches (drivers/wm_core.inc vga_wm_reach -- on a grid that
   does not fill the screen's width, a maximised window's buttons in the
   margin could not be clicked). */
static void wm_work(int *x0, int *y0, int *x1, int *y1)
{
    vga_wm_reach(x0, x1);
    *y0 = 0; *y1 = vga_screen_h() - vga_wm_bar_h();
}
/* The rows the app's grid shows (its header hidden). */
static int shown_rows(ch_task_t *t, int vh){ int r = vh - t->skip; return r < 1 ? 1 : r; }

/* Cells for a content rectangle of pw x ph pixels. */
static void wm_cells_for(ch_task_t *t, int pw, int ph, int *vw, int *vh, int *cw, int *ch)
{
    int c0 = vga_cell_w(), r0 = vga_cell_h();
    if(t->zoom){
        int sh = shown_rows(t, t->gh), h = ph / sh, wlim = pw * r0 / (t->gw * c0);
        if(wlim < h) h = wlim;                     /* the console's cell shape, 1:2 */
        if(h < 2) h = 2;
        *ch = h; *cw = h * c0 / r0;
        if(*cw < 1) *cw = 1;
        *vw = t->gw; *vh = t->gh;
        return;
    }
    *cw = c0; *ch = r0;
    *vw = pw / c0; *vh = ph / r0 + t->skip;
    if(*vw > vga_phys_cols() - t->vx0) *vw = vga_phys_cols() - t->vx0;
    if(*vh > vga_phys_rows() - t->vy0) *vh = vga_phys_rows() - t->vy0;
    if(*vw < 1) *vw = 1;
    if(*vh < 1 + t->skip) *vh = 1 + t->skip;
}
/* The smallest content a window may be dragged down to. */
static void wm_min_size(ch_task_t *t, int *mw, int *mh)
{
    if(t->flags & CHF_PIXEL){ *mw = 360; *mh = 240; return; }    /* v0.9.10 */
    if(t->zoom){ *mw = t->gw * 5; *mh = shown_rows(t, t->gh) * 10; }
    else { *mw = CH_MIN_COLS * vga_cell_w(); *mh = CH_MIN_ROWS * vga_cell_h(); }
}
/* The biggest: a frame that fits above the taskbar. */
static void wm_max_size(ch_task_t *t, int *mw, int *mh)
{
    int x0, y0, x1, y1; wm_work(&x0, &y0, &x1, &y1);
    *mw = x1 - x0 - 2; *mh = y1 - y0 - vga_wm_title_h() - 2;
    if(!t->zoom){
        int gw = (vga_phys_cols() - t->vx0) * vga_cell_w(), gh = (vga_phys_rows() - t->vy0 - t->skip) * vga_cell_h();
        if(*mw > gw) *mw = gw;
        if(*mh > gh) *mh = gh;
    }
}

/* Where a window opens: the app's own size, centred, each new one a
   title bar further down and right of the last. */
static int g_cascade;
static void wm_first_rect(ch_task_t *t)
{
    int x0, y0, x1, y1, mw, mh, th = vga_wm_title_h();
    wm_work(&x0, &y0, &x1, &y1);
    wm_max_size(t, &mw, &mh);
    if(t->flags & CHF_PIXEL){
        t->rw = (x1 - x0) * 7 / 10; t->rh = (y1 - y0 - th) * 3 / 4;
        if(t->rw > mw) t->rw = mw;
        if(t->rh > mh) t->rh = mh;
    } else if(t->zoom){
        int sh = shown_rows(t, t->gh);
        t->rw = t->gw * vga_cell_w(); t->rh = sh * vga_cell_h();
        if(t->rw > mw || t->rh > mh){                       /* smaller cells to fit */
            int vw, vh, cw, ch; wm_cells_for(t, mw, mh, &vw, &vh, &cw, &ch);
            t->rw = vw * cw; t->rh = sh * ch;
        }
    } else {
        int cols = vga_phys_cols() * 3 / 4, rows = (vga_phys_rows() - 2 * vga_wm_title_rows()) * 3 / 4;
        if(cols < 80) cols = 80;
        if(rows < 24) rows = 24;
        t->rw = cols * vga_cell_w(); t->rh = rows * vga_cell_h();
        if(t->rw > mw) t->rw = mw / vga_cell_w() * vga_cell_w();
        if(t->rh > mh) t->rh = mh / vga_cell_h() * vga_cell_h();
    }
    int step = (g_cascade++ % 6) * th;
    t->rx = x0 + (x1 - x0 - t->rw) / 2 - 2 * th + step;
    t->ry = y0 + th + (y1 - y0 - th - t->rh) / 2 - 2 * th + step;
    if(t->rx < x0 + 1) t->rx = x0 + 1;
    if(t->ry < y0 + th + 1) t->ry = y0 + th + 1;
    if(t->rx + t->rw > x1 - 1) t->rx = x1 - 1 - t->rw;
    if(t->ry + t->rh > y1 - 1) t->ry = y1 - 1 - t->rh;
    if(t->rx < 0) t->rx = 0;
    if(t->ry < th) t->ry = th;
    {
        /* on the console's grid: its cells land where the grid's own
           would, so a window that has not been dragged reads the same
           as the screen it replaced (and QEMU harnesses read its text) */
        int gx, gy, cw = vga_cell_w(), ch = vga_cell_h();
        vga_mouse_px(0, 0, 0, 0, &gx, &gy);
        t->rx = gx + (t->rx - gx + cw / 2) / cw * cw;
        t->ry = gy + (t->ry - gy + ch / 2) / ch * ch;
        if(t->ry < th) t->ry += ch;
    }
    t->has_rect = 1;
}

/* Tell the window manager -- and the app's console, the one that is loaded --
   what window s is now. What it got: cells vw x vh, pixels pw x ph. */
static void wm_lay(ch_task_t *t, int s, int *ovw, int *ovh, int *opw, int *oph)
{
    int x, y, pw, ph, mode, vw, vh, cw, ch;
    int x0, y0, x1, y1, th = vga_wm_title_h();
    if(!t->has_rect) wm_first_rect(t);
    wm_work(&x0, &y0, &x1, &y1);
    if(t->solo){ x = 0; y = 0; pw = vga_screen_w(); ph = vga_screen_h(); mode = WM_FULL; }
    else if(t->maxed){ x = x0; y = y0 + th; pw = x1 - x0; ph = y1 - y0 - th; mode = WM_MAXED; }
    else if(t->snap){
        int W = x1 - x0, H = y1 - y0;
        x = x0 + W * t->z.x0 / 1000; y = y0 + H * t->z.y0 / 1000 + th;
        pw = x0 + W * t->z.x1 / 1000 - x; ph = y0 + H * t->z.y1 / 1000 - y; mode = WM_TILED;
        vga_wm_tile_edges(s, (t->z.y0 > 0 ? WMT_N : 0) | (t->z.y1 < 1000 ? WMT_S : 0)
                           | (t->z.x0 > 0 ? WMT_W : 0) | (t->z.x1 < 1000 ? WMT_E : 0));
    } else { x = t->rx; y = t->ry; pw = t->rw; ph = t->rh; mode = WM_FLOAT; }
    /* a smaller grid since (Settings > Display): where vga.c's ctx_reflow() put it */
    if(t->zoom && (t->vx0 + t->gw > vga_phys_cols() || t->vy0 + t->gh > vga_phys_rows())
       && vga_phys_cols() >= t->gw && vga_phys_rows() >= t->gh){
        t->vx0 = (vga_phys_cols() - t->gw) / 2; t->vy0 = (vga_phys_rows() - t->gh) / 2;
    }
    wm_cells_for(t, pw, ph, &vw, &vh, &cw, &ch);
    /* the app's console: its viewport is the grid the window shows */
    if(t->zoom) vga_viewport_set(t->vx0, t->vy0, vw, vh);
    else if(!vga_viewport_active() || !vga_viewport_resize(vw, vh)) vga_viewport_set(t->vx0, t->vy0, vw, vh);
    {
        int ax, ay, aw, ah; vga_viewport_get(&ax, &ay, &aw, &ah);
        vw = aw; vh = ah;
    }
    vga_wm_place(s, t->vx0, t->vy0, vw, vh, t->skip, x, y, pw, ph, cw, ch, mode);
    vga_wm_full(s, t->solo);
    *ovw = vw; *ovh = vh; *opw = pw; *oph = ph;
}
static void wm_sync(ch_task_t *t)
{
    int s = task_current(), vw, vh, pw, ph;
    if(!vga_wm_on() || !vga_wm_is_open(s)) return;
    wm_lay(t, s, &vw, &vh, &pw, &ph);
    mouse_clamp_to_grid();
    if(vw != t->lw || vh != t->lh || ((t->flags & CHF_PIXEL) && (pw != t->lpw || ph != t->lph))){
        int first = t->lw == 0;
        t->lw = vw; t->lh = vh; t->lpw = pw; t->lph = ph;
        if(!first && (t->flags & (CHF_RESIZE_KEY | CHF_PIXEL))) keyboard_inject(KEY_RESIZE);
    }
}

/* v0.9.21.4: THE GRID CHANGED (Settings > Display > Size, `resolution`):
   every window gets the new cells now. Until now each did when it next came
   to the front, and one behind Settings was drawn with its old lines cut to
   the new width: a Terminal nobody could read. Called by vga_set_mode(),
   which has blanked the console of the task that asked, before it paints. */
extern void task_each_console(void (*fn)(int s)) __attribute__((weak));
extern void vga_caret_follow(void);
static void grid_one(int s)                      /* with the console of task s loaded */
{
    int a, b, c, d; ch_task_t *t = &g_t[s];
    if(s <= 0 || s >= TASK_MAX || !t->on || t->id != task_id(s) || !vga_wm_is_open(s)) return;
    if(!t->has_rect && !t->maxed && !t->snap) return;             /* it is still opening */
    if(t->ry < vga_wm_title_h()) t->ry = vga_wm_title_h();
    vga_caret_follow();
    wm_lay(t, s, &a, &b, &c, &d);
    t->resync = 1; t->lpw = -1;                  /* it hears about it in front (KEY_RESIZE) */
}
void chrome_grid_changed(void)
{
    ch_task_t *t = me();
    if(!vga_wm_on() || !task_ready()) return;
    if(t && t->on && task_current() > 0){
        vga_viewport_clear();
        if(!(t->flags & CHF_PIXEL)) vga_set_cursor(0, 0);
        wm_sync(t);
    }
    if(task_each_console) task_each_console(grid_one);
}

/* ... and the window is seen going there (drivers/wm_anim.inc) */
static void wm_sync_to(ch_task_t *t){ vga_wm_morph(1); wm_sync(t); vga_wm_morph(0); }

/* Paint everything outside the app's box. With the viewport cleared,
   so the surround's ordinary drawing lands on the screen. */
static void wm_sync(ch_task_t *t);
static void wm_full_leave(ch_task_t *t);
static void paint(ch_task_t *t)
{
    ch_layout_t L; int vx, vy, vw, vh, act = vga_viewport_active();
    if(wm_managed()){ wm_sync(t); t->sig = bar_sig(); return; }   /* v0.9.8: pixels */
    current_layout(t, &L);
    vga_viewport_get(&vx, &vy, &vw, &vh);
    vga_viewport_clear();
    if(L.boxed && g_surround) g_surround(L.vx, L.vy, L.vw, L.vh, t->name);
    draw_title(&L, t->name);
    draw_bar(L.bar_y);
    /* v0.9.7.10: a boxed app is a window: shadow and round corners */
    if(L.boxed && L.title_y >= 0)
        vga_deco_window(0, L.title_x0, L.title_y, L.title_x1, L.vy + L.vh - 1);
    else
        vga_deco_clear(0);
    if(act) vga_viewport_set(vx, vy, vw, vh);
    t->sig = bar_sig();
}

/* Move what the app has drawn from one box to another, so a switch to
   or from full screen shows the app at once instead of a blank box
   until its next key. Row by row, as much as both boxes hold. */
static void move_box(int ox, int oy, int ow, int oh, int nx, int ny, int nw, int nh)
{
    static uint16_t row[VGA_COLS_MAX];
    int y, x, w = ow < nw ? ow : nw, h = oh < nh ? oh : nh;
    int down = ny > oy;
    if(w > VGA_COLS_MAX) w = VGA_COLS_MAX;
    for(int k = 0; k < h; k++){
        y = down ? h - 1 - k : k;                     /* never read a row already written */
        for(x = 0; x < w; x++) row[x] = vga_phys_read(ox + x, oy + y);
        for(x = 0; x < w; x++) vga_phys_write(nx + x, ny + y, row[x]);
    }
}

static void apply_layout(ch_task_t *t, int repaint_from_old)
{
    ch_layout_t L; int ox, oy, ow, oh, had = vga_viewport_active();
    if(wm_managed()){ wm_sync(t); return; }          /* v0.9.9: any size, in pixels */
    vga_viewport_get(&ox, &oy, &ow, &oh);
    if(!had){ ox = 0; oy = 0; ow = vga_phys_cols(); oh = vga_phys_rows(); }
    current_layout(t, &L);
    if(repaint_from_old){
        int x, y, h = oh < L.vh ? oh : L.vh, w = ow < L.vw ? ow : L.vw;
        move_box(ox, oy, ow, oh, L.vx, L.vy, L.vw, L.vh);
        /* what the old box did not cover -- the title bar and taskbar
           going full screen -- is blank until the app's next frame,
           not the chrome it just left behind */
        for(y = 0; y < L.vh; y++)
            for(x = 0; x < L.vw; x++)
                if(y >= h || x >= w) vga_phys_write(L.vx + x, L.vy + y, 0x0720);
    }
    if(L.viewport) vga_viewport_set(L.vx, L.vy, L.vw, L.vh);
    else           vga_viewport_clear();
    mouse_clamp_to_grid();
    if(wm_managed()) wm_sync(t);                     /* v0.9.8: also with no title bar */
    else if(L.title_y >= 0 || L.bar_y >= 0) paint(t);
}

/* ── v0.9.6.6: full screen FILLS for an 80x25 app ─────────────────────
   Kyan chose it on 17 November: an 80x25 app in full screen was the same
   80x25 box, centred, at the size it already had. Now the console itself
   becomes 80x25 with the biggest cell the panel takes
   (vga_set_mode_fill), and the app's 2000 cells move with it. At 80x25
   the chrome has no room for a title bar or taskbar, so neither is drawn,
   exactly as in an any-size app's full screen; F11 or Alt+Enter brings
   them back.

   It is undone whenever the app stops being the one on the screen --
   F11 again, closing it, and before Alt+Tab or a taskbar click hands the
   screen to another app (chrome_leave_front) -- because every other
   app's console is laid out for the grid the person chose. */
static uint16_t g_grow_buf[80 * 25];

static int grow(ch_task_t *t)
{
    ch_layout_t L; int x, y;
    if(!vga_fb_active()) return 0;
    current_layout(t, &L);
    if(!L.boxed || L.vw != 80 || L.vh != 25) return 0;
    for(y = 0; y < 25; y++)
        for(x = 0; x < 80; x++) g_grow_buf[y * 80 + x] = vga_phys_read(L.vx + x, L.vy + y);
    t->pc = vga_phys_cols(); t->pr = vga_phys_rows();
    vga_viewport_clear();
    if(!vga_set_mode_fill(80, 25)){ apply_layout(t, 0); return 0; }
    for(y = 0; y < 25; y++)
        for(x = 0; x < 80; x++) vga_phys_write(x, y, g_grow_buf[y * 80 + x]);
    t->grown = 1; t->full = 1;
    apply_layout(t, 0);
    return 1;
}

static void shrink(ch_task_t *t, int keep)
{
    ch_layout_t L; int x, y;
    if(!t->grown) return;
    if(keep)
        for(y = 0; y < 25; y++)
            for(x = 0; x < 80; x++) g_grow_buf[y * 80 + x] = vga_phys_read(x, y);
    t->grown = 0; t->full = 0;
    vga_viewport_clear();
    vga_set_mode(t->pc, t->pr);
    current_layout(t, &L);
    if(keep && L.vw == 80 && L.vh == 25)
        for(y = 0; y < 25; y++)
            for(x = 0; x < 80; x++) vga_phys_write(L.vx + x, L.vy + y, g_grow_buf[y * 80 + x]);
    apply_layout(t, 0);
}

/* The app in front is about to stop being in front (shell/taskswitch.c,
   and the taskbar below). Nothing to do unless it is grown. */
void chrome_leave_front(void)
{
    ch_task_t *t = me();
    if(t && t->solo){ wm_full_leave(t); return; }     /* v0.9.8 */
    if(t && t->grown) shrink(t, 1);
}

static void wm_full_leave(ch_task_t *t)
{
    if(!t->solo) return;
    t->solo = 0;
    if(t->grown) shrink(t, 1);
    t->full = 0;
    wm_sync(t);
}

static void toggle_full(ch_task_t *t)
{
    /* v0.9.8: full screen is the window having the whole screen */
    if(wm_managed()){
        /* v0.9.9: the window, the size of the screen -- an 80x25 app zooms
           to fill it, a Terminal gets the screen's cells. No mode change. */
        if(t->solo){ wm_full_leave(t); return; }
        t->solo = 1;
        wm_sync(t);
        toast_info("Full screen -- F11 or Alt+Enter brings the window back");
        return;
    }
    if(t->grown){ shrink(t, 1); return; }
    if(!t->full && t->boxed && grow(t)) return;
    t->full = !t->full;
    apply_layout(t, 1);
    if(t->full && !t->boxed) toast_info("Full screen -- F11 or Alt+Enter brings the taskbar back");
}

/* ── for app_run_inline() ────────────────────────────────────────────── */
int chrome_begin(const char *name, int boxed){ return chrome_begin_ex(name, boxed, 0); }

int chrome_begin_ex(const char *name, int boxed, int flags)
{
    ch_task_t *t = me();
    if(!t || !task_ready()) return 0;
    t->on = 1; t->boxed = boxed; t->full = 0; t->name = name;
    t->moved = 0; t->solo = 0; t->maxed = 0;
    t->flags = flags; t->has_rect = 0; t->snap = 0; t->resync = 0; t->skip = 0; t->lw = t->lh = 0;
    t->zoom = 0; t->vx0 = t->vy0 = 0; t->click_t = 0; t->lpw = t->lph = 0;
    if(wm_managed()){                       /* v0.9.8: a window of pixels */
        extern const char *desktop_app_icon_id(const char *name);
        if(boxed){
            /* laid out for 80x25: it keeps 80x25 and zooms */
            t->zoom = 1; t->gw = 80; t->gh = 25;
            if(t->gw > vga_phys_cols()) t->gw = vga_phys_cols();
            if(t->gh > vga_phys_rows()) t->gh = vga_phys_rows();
            t->vx0 = (vga_phys_cols() - t->gw) / 2; t->vy0 = (vga_phys_rows() - t->gh) / 2;
        } else if(flags & CHF_ZOOM){
            /* sized once from vga_cols()/vga_rows(): the grid a window of
               its first size would have, kept, zoomed */
            int vw, vh, cw, ch;
            t->zoom = 0; wm_first_rect(t);
            wm_cells_for(t, t->rw, t->rh, &vw, &vh, &cw, &ch);
            t->zoom = 1; t->gw = vw; t->gh = vh; t->has_rect = 0;
            g_cascade--;
        }
        vga_wm_open(task_current(), name, desktop_app_icon_id(name));
        t->group = 0;
        if((flags & CHF_TABS)){                          /* v0.9.21 */
            int from = g_tab_from, l[TASK_MAX], n;
            t->tabseq = ++g_tabseq;
            if(from > 0 && from < TASK_MAX && g_t[from].on && g_t[from].id == task_id(from) && g_t[from].group){
                t->group = g_t[from].group;
                tab_swap(task_current());
            } else t->group = ++g_groups;
            n = tabs_of(t->group, l);
            for(int i = 0; i < n; i++) vga_wm_set_tabs(l[i], l, n);
        }
    }
    g_tab_from = 0;
    apply_layout(t, 0);
    if(t->group && wm_managed()) tab_swap(task_current());
    return 1;
}

/* v0.9.9: an app drew its own title row at the top -- ui_draw_taskbar(),
   or Settings' and System's own. The window's title bar says the same
   thing, so the row is not shown (Kyan, 24 Nov: "apps show their own
   header too"). The app still has it: nothing moves under its feet. */
void chrome_note_header(void)
{
    ch_task_t *t = me();
    if(!t || !t->on || !wm_managed() || t->skip) return;
    t->skip = 1;
    if(t->has_rect) t->rh -= t->zoom ? t->rh / (t->gh > 1 ? t->gh : 1) : vga_cell_h();   /* one row less */
    wm_sync(t);
}
/* v0.9.21.3: back at the Terminal's prompt after such an app. The first row
   is text again: after `edit` it stayed hidden, and the prompt with it. */
void chrome_no_header(void)
{
    ch_task_t *t = me();
    if(!t || !t->on || !t->skip) return;
    if(t->has_rect) t->rh += t->zoom ? t->rh / (t->gh > 1 ? t->gh - 1 : 1) : vga_cell_h();
    t->skip = 0;
    if(wm_managed()) wm_sync(t);
}

int chrome_on(void){ ch_task_t *t = me(); return t && t->on; }
/* v0.9.19.3: was this window opened for pixels? (the Classic look keeps
   the made-over apps in text: shell/pxui.c asks) */
int chrome_is_pixel(void){ ch_task_t *t = me(); return t && t->on && (t->flags & CHF_PIXEL); }
/* v0.9.15: the title on this task's window bar, or 0 -- ui_kit_panel()
   leaves out a heading that only says it again (Kyan, 7 Dec: "the name
   doesn't need to be embedded") */
const char *chrome_title(void){ ch_task_t *t = me(); return t && t->on && wm_managed() ? t->name : 0; }

/* v0.9.19.7: this window goes on as another app; `name` must stay valid */
void chrome_retitle(const char *name)
{
    ch_task_t *t = me();
    if(!t || !t->on || !name) return;
    t->name = name;
    extern const char *desktop_app_icon_id(const char *name);
    extern void vga_wm_retitle(int slot, const char *title, const char *icon) __attribute__((weak));
    if(vga_wm_retitle) vga_wm_retitle(task_current(), name, desktop_app_icon_id(name));
}

void chrome_end(void)
{
    ch_task_t *t = me();
    vga_deco_clear(0);                     /* v0.9.7.10: the window is gone */
    if(t && t->on && t->group) tab_leave(t);            /* v0.9.21 */
    if(t) t->solo = 0;                                  /* v0.9.8 */
    vga_wm_close(task_current());
    if(t && t->grown) shrink(t, 0);        /* v0.9.6.6: the grid the person chose */
    if(t) t->on = 0;
    vga_viewport_clear();
    mouse_clamp_to_grid();
}

/* ── the pointer outside the box ─────────────────────────────────────── */
static int      p_x = -1, p_y = -1;
static uint16_t p_saved, p_drawn;
static int      p_arrow;              /* v0.9.7.10: this code put the arrow up */
static void ptr_hide(void)
{
    if(wm_managed()) return;                /* v0.9.8: the hook below draws it */
    /* v0.9.7.10: only an arrow THIS code showed. The hook runs for
       every keyboard poll, also where nothing here is tracking the
       mouse (the desktop), and hiding unconditionally took the
       desktop's own arrow away as fast as it was drawn. */
    if(p_arrow){ p_arrow = 0; vga_pointer_hide(); }
    if(p_x < 0) return;
    if(vga_phys_read(p_x, p_y) == p_drawn) vga_phys_write(p_x, p_y, p_saved);
    p_x = p_y = -1;
}
static void ptr_show(int x, int y)
{
    uint16_t c; uint8_t a, inv;
    if(wm_managed()) return;                /* v0.9.8 */
    /* v0.9.7.10: the arrow, on a framebuffer */
    if(vga_pointer_pixels()){
        extern void mouse_get_frac(int*,int*);
        extern int  mouse_pointer_wanted(void);
        int px, py, fx, fy;
        if(p_x >= 0){ if(vga_phys_read(p_x, p_y) == p_drawn) vga_phys_write(p_x, p_y, p_saved); p_x = p_y = -1; }
        if(!mouse_pointer_wanted()){ ptr_hide(); return; }
        mouse_get_phys(&px, &py); mouse_get_frac(&fx, &fy);
        if(vga_pointer_show(px, py, fx, fy, 0)){ p_arrow = 1; return; }
    }
    if(x == p_x && y == p_y && vga_phys_read(x, y) == p_drawn) return;
    ptr_hide();
    c = vga_phys_read(x, y); a = (uint8_t)(c >> 8);
    inv = (uint8_t)(((a & 0x0Fu) << 4) | ((a >> 4) & 0x07u));
    if((a & 0x0Fu) == ((a >> 4) & 0x07u)) inv = 0x7F;
    p_saved = c; p_drawn = (uint16_t)((c & 0xFFu) | ((uint16_t)inv << 8));
    vga_phys_write(x, y, p_drawn);
    p_x = x; p_y = y;
}

/* ── the hook ────────────────────────────────────────────────────────── */
static void bring(int slot)
{
    ptr_hide();
    chrome_leave_front();
    if(task_set_front(slot) == 0 && task_policy() != TP_RUN) task_wait_front();
}

static int wm_hook(ch_task_t *t, int key);
int chrome_hook(int key)
{
    ch_task_t *t = me();
    ch_layout_t L;
    int x, y, clicks, chip, what;

    /* v0.9.21.1: a text app's toast goes away here (shell/toast.c); an app
       in pixels takes its own down in pxui_poll() */
    { extern void toast_tick(void) __attribute__((weak));
      if(toast_tick && t && t->on && task_current() > 0) toast_tick(); }

    /* v0.9.19.7: the Classic look. An app on the stage, and Windows+L,
       which the window manager's hook handles otherwise. */
    { extern int  classic_stage_on(void) __attribute__((weak));
      extern int  classic_stage_poll(void) __attribute__((weak));
      extern void desktop_lock_screen(void) __attribute__((weak));
      if(key == KEY_LOCK && !(vga_wm_on() && !(classic_stage_on && classic_stage_on()))){
          if(desktop_lock_screen) desktop_lock_screen();
          return -1;
      }
      if(classic_stage_on && classic_stage_on()){
          if(key == KEY_CLOSE){ g_close_req = 1; return 27; }
          if(key == KEY_SUPER || key == KEY_FULLSCREEN || KEY_IS_SNAP(key)) return -1;
          if(key != -1){ g_close_req = 0; return key; }
          key = classic_stage_poll();
          if(key == 27) g_close_req = 1;
          return key;
      } }

    if(vga_wm_on() && !(t && t->on && task_current() == 0)) return wm_hook(t, key);   /* v0.9.8 */

    if(KEY_IS_SNAP(key)) return -1;
    if(key == KEY_CLOSE){ if(!t || !t->on) return -1; g_close_req = 1; return 27; }
    if(!t || !t->on){ return key; }
    if(key == KEY_FULLSCREEN){
        ptr_hide();
        toggle_full(t);
        return -1;
    }
    /* a real key: any X left unasked-for by the app it was meant for
       is forgotten, so a later ESC of the keyboard's is never taken
       for a click */
    if(key != -1){ g_close_req = 0; ptr_hide(); return key; }

    current_layout(t, &L);
    /* the clock and the chips, about four times a second at most */
    if((L.title_y >= 0 || L.bar_y >= 0) && (int32_t)(get_ticks() - t->next_check) >= 0){
        t->next_check = get_ticks() + 25;
        if(bar_sig() != t->sig || (L.title_y >= 0 &&
           (vga_phys_read(btn_x(&L, 2) + 1, L.title_y) & 0xFF) != 'X')){
            ptr_hide(); paint(t);
        }
    }
    if(!mouse_is_ready()) return -1;
    if(!mouse_outside()){ ptr_hide(); return -1; }

    mouse_get_phys(&x, &y);
    ptr_show(x, y);
    clicks = mouse_take_clicks();
    if(!(clicks & 1)) return -1;

    what = chrome_hit(&L, vga_phys_cols(), x, y, &chip);
    switch(what){
    case CH_CLOSE: ptr_hide(); g_close_req = 1; return 27;
    case CH_FULL:
        ptr_hide(); toggle_full(t);
        if(t->grown) toast_info("Full screen -- F11 or Alt+Enter brings the taskbar back");
        return -1;
    case CH_MIN:   bring(0); paint(t); return -1;
    case CH_START: keyboard_inject(KEY_SUPER); bring(0); paint(t); return -1;
    case CH_PIN:   ptr_hide(); chrome_leave_front(); desktop_tbpin_open(chip); paint(t); return -1;
    case CH_CHIP:
        if(chip >= 0 && chip < g_nchips && g_chip_slot[chip] != task_current()){
            bring(g_chip_slot[chip]); paint(t);
        }
        return -1;
    default:       return -1;
    }
}


/* ════════════════════════════════════════════════════════════════════
   v0.9.8: THE WINDOW MANAGER'S HOOK

   With the window manager on, this runs for every keyboard poll of
   every task, the desktop included. It draws the pointer, takes the
   clicks the mouse driver gave the window manager (anything that is not
   the content of the app in front -- see drivers/mouse.c), and acts on
   them: a title bar dragged moves its window, its buttons minimise,
   fill the screen or close, another window or the desktop clicked comes
   to the front, the taskbar and the Start menu do their things.
   ════════════════════════════════════════════════════════════════════ */
extern void mouse_get_px(int *x, int *y);
extern int  mouse_buttons_raw(void);
extern int  mouse_take_wm_clicks(int *x, int *y);
extern void mouse_repost_clicks(int edges);
extern int  mouse_pointer_wanted(void);
extern void mouse_get_frac(int *fx, int *fy);
extern void mouse_sync(void);
extern void kpoll_sleep_ms(uint32_t ms);
extern int  taskbar_hit(int x, int y, int *idx);
extern int  taskbar_hover(int x, int y);
extern uint32_t taskbar_sig(void);
extern void startmenu_run(void);
extern void desktop_tbpin_open(int i);

static int g_wm_busy, g_wm_modal;
extern void appptr_letgo(void) __attribute__((weak));     /* v0.9.20.2 */
extern int  appptr_kind(void)  __attribute__((weak));
int  wm_busy_now(void){ return g_wm_modal; }
/* v0.9.21: a panel may come up by itself (an alarm, shell/alarms.c) */
int  wm_idle_ok(void){ return !g_wm_busy && !g_wm_modal && task_current() == task_front(); }
void wm_busy(int on){ if(on && appptr_letgo) appptr_letgo(); g_wm_modal += on ? 1 : -1; if(g_wm_modal < 0) g_wm_modal = 0; }
static int g_hov_slot = -1, g_hov_part, g_hov_done, g_hov_x, g_hov_y, g_hov_rest;
static uint32_t g_hov_t, g_hov_seen;
static uint32_t g_bar_sig, g_bar_next;

void wm_pointer_update(void)
{
    int px, py, fx, fy;
    if(!mouse_is_ready()) return;
    if(!mouse_pointer_wanted()){ vga_pointer_hide(); return; }
    mouse_get_phys(&px, &py); mouse_get_frac(&fx, &fy);
    vga_pointer_show(px, py, fx, fy, mouse_buttons_raw() & 1);
}


/* v0.9.20.4: the task that is left waits here -- unless it is one that runs
   behind another (TP_RUN: Discord, a counting Stopwatch, a command). Those stood still when
   left with the mouse, and went on only when left with Alt+Tab. */
static void wm_bring(int slot)
{
    if(slot == task_current()) return;
    chrome_leave_front();
    if(task_set_front(slot) == 0 && task_policy() != TP_RUN) task_wait_front();
}

/* v0.9.9: the content rectangle a window shows right now, whatever its
   state -- what a drag or a resize starts from. */
static void wm_now_rect(int s, int *x, int *y, int *w, int *h){ vga_wm_rect(s, x, y, w, h); }

/* A maximised or snapped window dragged by its title bar comes off as
   the floating window it was, under the pointer, at the same spot of
   its title bar (as on any desktop). */
static void wm_unstick(ch_task_t *t, int s, int px)
{
    int x, y, w, h;
    if(!t->maxed && !t->snap) return;
    wm_now_rect(s, &x, &y, &w, &h);
    int frac = w > 0 ? (px - x) * 1000 / w : 500;
    t->maxed = 0; t->snap = 0;
    t->rx = px - t->rw * frac / 1000;
    if(t->rx < 0) t->rx = 0;
    t->ry = y;                        /* v0.9.20.2: its title bar stays under the pointer */
    wm_sync(t);
}

/* Resize window s from an edge or a corner until the button comes up.
   The window follows the pointer live; the app lays itself out again
   once, at the end (KEY_RESIZE), the Terminal as it goes. */
static int ptr_for(int part)
{
    switch(part){
    case WMP_RS_W: case WMP_RS_E: return PTR_EW;
    case WMP_RS_N: case WMP_RS_S: return PTR_NS;
    case WMP_RS_NW: case WMP_RS_SE: return PTR_NWSE;
    case WMP_RS_NE: case WMP_RS_SW: return PTR_NESW;
    default: return PTR_ARROW;
    }
}
static void wm_resize(ch_task_t *t, int s, int part, int px0, int py0)
{
    int x, y, mw, mh, Mw, Mh, th = vga_wm_title_h(), lft, sw, bot;
    { int t0, t1; wm_work(&lft, &t0, &sw, &bot); (void)t0; (void)t1; }
    int x0 = t->rx, y0 = t->ry, x1 = t->rx + t->rw, y1 = t->ry + t->rh;
    int L = part == WMP_RS_W || part == WMP_RS_NW || part == WMP_RS_SW;
    int R = part == WMP_RS_E || part == WMP_RS_NE || part == WMP_RS_SE;
    int T = part == WMP_RS_N || part == WMP_RS_NW || part == WMP_RS_NE;
    int B = part == WMP_RS_S || part == WMP_RS_SW || part == WMP_RS_SE;
    uint32_t next = 0;
    wm_min_size(t, &mw, &mh);
    wm_max_size(t, &Mw, &Mh);
    vga_pointer_kind(ptr_for(part));
    while(1){
        int down = mouse_buttons_raw() & 1;
        mouse_get_px(&x, &y);
        int dx = x - px0, dy = y - py0;
        int nx0 = x0, ny0 = y0, nx1 = x1, ny1 = y1;
        if(L) nx0 = x0 + dx;
        if(R) nx1 = x1 + dx;
        if(T) ny0 = y0 + dy;
        if(B) ny1 = y1 + dy;
        /* never smaller than the app can use, never off the screen */
        if(nx1 - nx0 < mw){ if(L) nx0 = nx1 - mw; else nx1 = nx0 + mw; }
        if(ny1 - ny0 < mh){ if(T) ny0 = ny1 - mh; else ny1 = ny0 + mh; }
        if(nx1 - nx0 > Mw){ if(L) nx0 = nx1 - Mw; else nx1 = nx0 + Mw; }
        if(ny1 - ny0 > Mh){ if(T) ny0 = ny1 - Mh; else ny1 = ny0 + Mh; }
        if(nx0 < lft + 1){ if(L) nx0 = lft + 1; }
        if(nx1 > sw - 1){ if(R) nx1 = sw - 1; }
        if(ny0 < th + 1){ if(T) ny0 = th + 1; }
        if(ny1 > bot - 1){ if(B) ny1 = bot - 1; }
        if(!t->zoom && !(t->flags & CHF_PIXEL)){
            /* a Terminal is a whole number of cells */
            int cw = vga_cell_w(), ch = vga_cell_h();
            int w = (nx1 - nx0) / cw * cw, h = (ny1 - ny0) / ch * ch;
            if(L) nx0 = nx1 - w; else nx1 = nx0 + w;
            if(T) ny0 = ny1 - h; else ny1 = ny0 + h;
        }
        int changed = nx0 != t->rx || ny0 != t->ry || nx1 - nx0 != t->rw || ny1 - ny0 != t->rh;
        /* no faster than the window can be drawn: 25 times a second */
        if(changed && ((int32_t)(get_ticks() - next) >= 0 || !down)){
            t->rx = nx0; t->ry = ny0; t->rw = nx1 - nx0; t->rh = ny1 - ny0;
            wm_sync(t);
            next = get_ticks() + 4;
        }
        if(!down) break;
        wm_pointer_update();
        kpoll_sleep_ms(10);
    }
    t->moved = 1;
}

#include "snap.inc"

static void wm_taskbar_click(int x, int y)
{
    int idx = -1, what = taskbar_hit(x, y, &idx);
    { extern int flyout_outside(int *x, int *y) __attribute__((weak)); int a, b; if(flyout_outside) flyout_outside(&a, &b); }   /* an old one */
    if(taskbar_hover(x, y)) vga_wm_repaint_bar();     /* its button stays lit while its panel is open */
    switch(what){
    case 1:                                   /* Start */
        startmenu_run();
        break;
    case 2: {                                 /* a pinned app */
        /* v0.9.15: the pin is the open window's button too -- in front,
           it minimises; minimised or behind, it comes forward; not open,
           it opens (Kyan: no second button for a pinned app) */
        extern int desktop_tbpin_slot(int i) __attribute__((weak));
        int ps = desktop_tbpin_slot ? desktop_tbpin_slot(idx) : -1;
        if(ps > 0){
            if(ps == vga_wm_front_slot() && !vga_wm_is_min(ps)){
                vga_wm_minimize(ps, 1);
                wm_bring(0);
            } else {
                if(vga_wm_is_min(ps)) vga_wm_minimize(ps, 0);
                wm_bring(ps);
            }
            break;
        }
        chrome_leave_front();
        desktop_tbpin_open(idx);
        break; }
    case 3:                                   /* an open window */
        if(idx == vga_wm_front_slot() && !vga_wm_is_min(idx)){
            vga_wm_minimize(idx, 1);
            wm_bring(0);
        } else {
            if(vga_wm_is_min(idx)) vga_wm_minimize(idx, 0);
            wm_bring(idx);
        }
        break;
    /* v0.9.20: the clock opens the notifications and the calendar, and
       the tray icons have a panel each (shell/traypanels.inc) */
    case 5: { extern void clock_flyout_run(void) __attribute__((weak)); if(clock_flyout_run) clock_flyout_run(); break; }
    case 6: { extern void tray_battery_run(void) __attribute__((weak)); if(tray_battery_run) tray_battery_run(); break; }
    case 7: startmenu_run(); break;           /* the search box: Start searches as you type */
    case 8: { extern void tray_bt_run(void) __attribute__((weak)); if(tray_bt_run) tray_bt_run(); break; }
    case 9: { extern void tray_net_run(void) __attribute__((weak)); if(tray_net_run) tray_net_run(); break; }
    case 10: { extern void tray_sound_run(void) __attribute__((weak)); if(tray_sound_run) tray_sound_run(); break; }
    default: break;
    }
    vga_wm_repaint_bar();
    /* the click that closed a panel, on another button: that one opens */
    if(what == 1 || (what >= 5 && what <= 10)){
        extern int flyout_outside(int *x, int *y) __attribute__((weak));
        int nx, ny;
        if(flyout_outside && flyout_outside(&nx, &ny)){
            int i2 = -1, w2 = taskbar_hit(nx, ny, &i2);
            if(w2 && w2 != what && !(what == 1 && w2 == 7) && !(what == 7 && w2 == 1)) wm_taskbar_click(nx, ny);
        }
    }
}

/* v0.9.20.2: the X of this window was taken by a command that is not the
   one that closes it (kernel/bgjob.c): it comes again at the next wait */
void chrome_close_again(void){ g_close_slot = task_current(); g_close_t = get_ticks(); g_close_req = 0; }
static int wm_hook(ch_task_t *t, int key)
{
    int x, y, s, part, c;
    if(g_wm_busy || g_wm_modal) return key;
    /* v0.9.18.8: an X clicked from another task, for this one (WMP_CLOSE) */
    if(g_close_slot > 0 && key == -1){
        if(get_ticks() - g_close_t > 300u) g_close_slot = 0;          /* 3 s: never taken */
        else if(g_close_slot == task_current()){ g_close_slot = 0; g_close_req = 1; return 27; }
    }
    /* v0.9.21: a hidden tab that came to the front some other way shows itself */
    if(t && t->on && t->group && task_current() == task_front() && vga_wm_tab_hidden(task_current())) tab_swap(task_current());
    if(t && t->on && t->group && key > 0 && (keyboard_key_mods() & KMOD_CTRL)){
        int sh = keyboard_key_mods() & KMOD_SHIFT;
        if(key == '\t'){ tab_step(t, sh ? -1 : 1); return -1; }
        if(key == 20 && sh){ chrome_tab_new(); return -1; }                    /* Ctrl+Shift+T */
        if(key == 23 && sh){ g_close_req = 1; return 27; }                     /* Ctrl+Shift+W */
    }
    if(key == KEY_SUPER){ startmenu_run(); return -1; }
    if(key == KEY_LOCK){ extern void desktop_lock_screen(void) __attribute__((weak)); if(desktop_lock_screen) desktop_lock_screen(); return -1; }   /* v0.9.19.2: Windows+L */   /* it guards itself (wm_busy) */
    if(key == KEY_CLOSE){ if(!t || !t->on) return -1; g_close_req = 1; return 27; }      /* v0.9.21.3: Alt+F4 is the X */
    if(key == KEY_FULLSCREEN && t && t->on){ toggle_full(t); return -1; }
    if(KEY_IS_SNAP(key)){ snap_key(t, key); return -1; }                       /* v0.9.20.2: Windows + an arrow */
    if(key != -1){ g_close_req = 0; return key; }
    if((g_after || (t && t->resync)) && task_current() == task_front() && snap_step(t)) return -1;
    if(!mouse_is_ready()) return -1;
    g_wm_busy = 1;
    wm_pointer_update();

    /* the clock and the window list, a few times a second at most */
    if((int32_t)(get_ticks() - g_bar_next) >= 0){
        uint32_t sig = taskbar_sig();
        g_bar_next = get_ticks() + 25;
        if(sig != g_bar_sig){ g_bar_sig = sig; vga_wm_repaint_bar(); }
    }

    mouse_get_px(&x, &y);
    vga_wm_hit(x, y, &s, &part);
    /* v0.9.9: over a window's edge, the pointer says it resizes */
    vga_pointer_kind(WMP_IS_RESIZE(part) ? ptr_for(part)
                     : part == WMP_CONTENT && s == task_front() && appptr_kind ? appptr_kind() : PTR_ARROW);
    /* the title bar's buttons light up under the pointer */
    {
        int hs = (s > 0 && part >= WMP_MIN && part <= WMP_CLOSE) ? s : -1;
        int hp = hs > 0 ? part : 0;
        if(hs != g_hov_slot || hp != g_hov_part){
            if(g_hov_slot > 0 && g_hov_slot != hs) vga_wm_buttons(g_hov_slot, 0, 0);
            if(hs > 0) vga_wm_buttons(hs, hp, 0);
            g_hov_slot = hs; g_hov_part = hp;
            g_hov_t = get_ticks(); g_hov_done = 0;
            /* v0.9.21.1: the window came to the pointer, not the pointer to
               the button: an app opened there got the layouts by itself, and
               they took its keys. It counts from the first move. (On the
               desktop nobody looks here: where the pointer was is old then.) */
            g_hov_rest = (x == g_hov_x && y == g_hov_y) || get_ticks() - g_hov_seen > 20u;
        }
        g_hov_seen = get_ticks();
        if(x != g_hov_x || y != g_hov_y){
            g_hov_x = x; g_hov_y = y;
            if(g_hov_rest){ g_hov_rest = 0; g_hov_t = get_ticks(); }
        }
        /* v0.9.20.2: held over the maximise button, the layouts */
        if(hp == WMP_MAX && !g_hov_done && !g_hov_rest && hs == task_current() && hs == task_front() && t && t->on
           && get_ticks() - g_hov_t > 45u && !(mouse_buttons_raw() & 1)){
            g_hov_done = 1; g_wm_busy = 0;
            layouts_run(t, 1);
            return -1;
        }
    }
    if(part == WMP_BAR) { if(taskbar_hover(x, y)) vga_wm_repaint_bar(); }
    else if(taskbar_hover(-1, -1)) vga_wm_repaint_bar();

    /* only the task in front acts on clicks: one click, one action */
    if(task_current() != task_front()){ g_wm_busy = 0; return -1; }
    c = mouse_take_wm_clicks(&x, &y);
    if(!c){ g_wm_busy = 0; return -1; }
    vga_wm_hit(x, y, &s, &part);
    g_wm_busy = 0;            /* what follows may switch tasks or open an app */
    if(!(c & 1)){
        /* a right or middle click on another window or the desktop still
           brings it forward, and the app gets it */
        if(part == WMP_CONTENT && s != task_current()){ wm_bring(s); mouse_repost_clicks(c); }
        return -1;
    }
    if(WMP_IS_RESIZE(part)){
        /* v0.9.9: an edge or a corner -- of the window in front; another
           window's comes forward first, and the next press resizes it */
        if(s != task_current() && t && t->on && t->snap && !t->maxed && ct(s) && g_t[s].snap){
            /* v0.9.20.2: the line between two snapped windows is both's: the
               one in front is resized from its own side of it */
            const zone_t *a = &t->z, *b = &g_t[s].z;
            if((part == WMP_RS_W && a->x1 == b->x0) || (part == WMP_RS_E && a->x0 == b->x1)) part = part == WMP_RS_W ? WMP_RS_E : WMP_RS_W, s = task_current();
            else if((part == WMP_RS_N && a->y1 == b->y0) || (part == WMP_RS_S && a->y0 == b->y1)) part = part == WMP_RS_N ? WMP_RS_S : WMP_RS_N, s = task_current();
        }
        if(s != task_current()){ wm_bring(s); return -1; }
        if(t && t->on && !t->solo && !t->maxed){
            /* v0.9.20.3: a click there that resized nothing is for what the
               person sees: the band is wider than the outline, and covered
               the bottom of the title bar behind it, which then "did not
               react" */
            extern int vga_wm_owner(int x, int y) __attribute__((weak));
            int rx = t->rx, ry = t->ry, rw = t->rw, rh = t->rh, was = t->moved;
            int under = vga_wm_owner ? vga_wm_owner(x, y) : -1;
            if(t->snap) wm_split_drag(t, s, part, x, y);
            else {
                wm_resize(t, s, part, x, y);
                if(rx == t->rx && ry == t->ry && rw == t->rw && rh == t->rh){
                    t->moved = was;
                    if(under > 0 && under != s){ vga_pointer_kind(PTR_ARROW); wm_bring(under); return -1; }
                }
            }
        }
        vga_pointer_kind(PTR_ARROW);
        return -1;
    }
    switch(part){
    case WMP_TITLE:
    case WMP_EDGE:
        if(s != task_current()){ mouse_repost_clicks(0); wm_bring(s); break; }
        if(part == WMP_TITLE && t && t->on && t->group){         /* v0.9.21 */
            int k = vga_wm_tab_at(s, x);
            if(k == 100){ chrome_tab_new(); break; }
            if(k < 0){
                int o = vga_wm_tab_slot(s, -k);
                if(o == s){ g_close_req = 1; return 27; }
                g_close_slot = o; g_close_t = get_ticks(); tab_show(o); break;
            }
            if(k > 0 && vga_wm_tab_slot(s, k) != s){ tab_show(vga_wm_tab_slot(s, k)); break; }
        }
        if(part == WMP_TITLE && t && t->on && !t->solo){
            /* v0.9.9: a double click maximises, or puts it back */
            uint32_t now = get_ticks();
            if(t->click_t && now - t->click_t < 40u){
                t->click_t = 0;
                t->maxed = !t->maxed;            /* v0.9.20.2: a snapped one too, and back to its place */
                wm_sync_to(t); vga_wm_repaint_bar();
                break;
            }
            t->click_t = now;
            wm_drag(t, s, x, y);
        }
        break;
    case WMP_MIN:
        vga_wm_buttons(s, 0, 0);
        vga_wm_minimize(s, 1);
        wm_bring(0);
        break;
    case WMP_MAX:
        /* v0.9.8.2: maximise, not full screen -- the title bar and the
           taskbar stay. Full screen is F11 or Alt+Enter. */
        if(s != task_current()){ wm_bring(s); break; }
        if(t && t->on){
            /* v0.9.20.2: a snapped one fills the screen, and goes back to
               its place (it became a loose window until now) */
            t->maxed = !t->maxed;
            wm_sync_to(t); vga_wm_repaint_bar();
        }
        break;
    case WMP_CLOSE:
        vga_wm_buttons(s, WMP_CLOSE, WMP_CLOSE);
        { int l[TASK_MAX]; if(s > 0 && s < TASK_MAX && g_t[s].group && tabs_of(g_t[s].group, l) > 1) g_close_group = g_t[s].group; }   /* v0.9.21 */
        if(s != task_current()){
            /* v0.9.18.8: the X of a window that is not the one running
               this -- after a click on the desktop, the desktop is. The
               ESC was injected HERE, after wm_bring(), which waits until
               this task is in front again: so the window did not close,
               and the ESC came back to the desktop, whose ESC opens the
               Start menu (Kyan, 20 Dec: "the X button on windows opens
               start menu"). Now the window's own task takes it, the next
               time it reads a key. */
            g_close_slot = s; g_close_t = get_ticks();
            wm_bring(s);
            break;
        }
        g_close_req = 1;
        return 27;
    case WMP_CONTENT:
        /* another window, or the desktop: it comes forward and gets the click */
        if(s != task_current()){ wm_bring(s); mouse_repost_clicks(c); }
        break;
    case WMP_BAR:
        wm_taskbar_click(x, y);
        break;
    default: break;
    }
    return -1;
}

void chrome_init(void)
{
    /* weak: suites that link this file without the keyboard or shell/screenshot.c */
    extern void keyboard_set_screenshot_hook(int (*fn)(const char *)) __attribute__((weak));
    extern int  screenshot_take(const char *path) __attribute__((weak));
    keyboard_set_chrome_hook(chrome_hook);
    if(keyboard_set_screenshot_hook && screenshot_take)
        keyboard_set_screenshot_hook(screenshot_take);    /* v0.9.10: PrtSc */
}

/* v0.9.7.1: a screen that takes the WHOLE display from inside an app --
   the sign-in screen, from the Shell's `lock` or the Power app's
   Switch user. Left on, the window's taskbar kept repainting its clock
   over the sign-in screen's bottom strip, and a click on it could still
   bring another app forward past the lock. Paused, the hook passes keys
   straight through and draws nothing; resumed, the window and its box
   are put back. */
int chrome_pause(void)
{
    ch_task_t *t = me();
    if(!t || !t->on) return 0;
    ptr_hide();
    if(t->solo){ wm_full_leave(t); }
    if(t->grown) shrink(t, 1);
    t->on = 0;
    vga_wm_solo(1);                        /* v0.9.8: the whole screen is its */
    return 1;
}

void chrome_resume(int was)
{
    ch_task_t *t = me();
    if(!was || !t) return;
    vga_wm_solo(0);                        /* v0.9.8 */
    t->on = 1;
    apply_layout(t, 0);
}

/* v0.9.6.6: X arrives as ESC, which is what most apps here want --
   except one whose ESC means something else. The Shell's ESC clears the
   line, so on the HP its X did nothing; it asks this after an ESC: was it
   the window's X? One answer per click. */
int chrome_take_close(void){ int r = g_close_req; g_close_req = 0; return r; }

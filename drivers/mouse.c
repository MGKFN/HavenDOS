/*
 * mouse.c — PS/2 mouse driver, HavenDOS v0.7.4
 *
 * What's new vs v0.7.4:
 *  - Sample rate bumped from 100 to 200 samples/sec: smoother tracking
 *    on real PCs and QEMU where IRQ12 firing is actually reliable.
 *    (UTM SE polled at ~100 anyway due to TCG speed, so no regression.)
 *  - Adaptive acceleration: slow movement stays precise (DIVISOR=4),
 *    fast flicks (|delta|>6) get a 2× speed boost so you can cross
 *    the 80-column VGA screen without 400 micro-movements.
 *  - Better sync recovery: if the sync byte check fails 8 times in a
 *    row, force mouse_cycle=0 to re-sync rather than silently dropping.
 *  - Click-edge latch unchanged — still works correctly.
 */
#include "../include/io.h"
#include "../include/types.h"
#include "../include/klog.h"
/* v0.8.5.6: the pointer clamp needs the active grid. Declared rather
   than pulling in all of vga.h, which would drag the colour enum into
   a driver that draws nothing. */
extern int vga_cols(void);
extern int vga_rows(void);
extern void vga_cell_px(int *w, int *h);
extern int  vga_phys_cols(void);          /* v0.9.6.5 */
extern int  vga_phys_rows(void);
extern int  vga_viewport_active(void);
extern void vga_viewport_get(int *x, int *y, int *w, int *h);

static int mouse_x=40, mouse_y=12, mouse_btn=0;

/* ── v0.8.8.1: "IS THERE A POINTING DEVICE" IS NOT "DID PS/2 ACK" ─────
 *
 * This was one flag, `mouse_ready`, set in exactly one place: the end
 * of mouse_init(), i.e. the PS/2 reset having been acknowledged.
 *
 * usb/hid.c synthesises PS/2-shaped packets and pushes them through
 * mouse_feed(), so a USB mouse updates mouse_x and mouse_y perfectly
 * well -- and never touched that flag. Every consumer gates on it:
 *
 *     shell/ui.c:317        if(!mouse_is_ready()) return;   <- no cursor
 *     shell/desktop.c:890   if(mouse_is_ready()) ui_draw_cursor();
 *     shell/desktop.c:1474  if(mouse_is_ready()){ ...clicks... }
 *     shell/chat.c:1741     if(mouse_is_ready() && mouse_get_clicks())
 *
 * So on a laptop whose trackpad does not answer the PS/2 reset -- which
 * is the HP, reported 31 October -- a working USB mouse is tracked and
 * INVISIBLE. Both pointers dead, one cause.
 *
 * It is the bus-dispatch mistake this tree has now fixed three times in
 * other layers: one driver's private flag answering a question about
 * the whole subsystem. net/net.c held `nic_type` and three switches on
 * it; four screens each worked out a disk's bus label independently.
 * The rule each time was that the thing which DECIDES has to be one
 * place a grep can see.
 *
 * So there are two sources and one answer. Each source says only what
 * it knows, and mouse_is_ready() is the only function that combines
 * them. A third kind of pointing device adds a source here and changes
 * nothing anywhere else.
 */
static int ps2_ready=0;      /* the PS/2 reset was acknowledged      */
static int usb_pointers=0;   /* USB HID mice currently registered    */
static int i2c_pointers=0;   /* I2C-HID trackpads (v0.8.8.11)        */
static int vmm_on=0;         /* v0.9.15.21: VMware absolute pointer (v86, QEMU) */
static uint8_t mouse_cycle=0;
static int8_t  mouse_bytes[3];

/* ── Click-edge latch ────────────────────────────────────────── */
static int mouse_btn_prev=0;
static int g_wm_edge, g_wm_x, g_wm_y;      /* v0.9.8: the window manager's clicks */
static unsigned g_wm_seq;                   /* v0.9.18.8: one more each such press */
static uint32_t g_vel_t[5]; static int g_vel_n[5];   /* v0.9.8.1: counts per 10 ms tick */
void mouse_get_px(int *x, int *y);
void mouse_get_frac(int *fx, int *fy);
void mouse_sync(void);
static void px_now(int *x, int *y);
static int mouse_btn_edge=0;
/* v0.9.19.6: left presses, counted, and the count of the last one that
   made a double click. Timed HERE, when the mouse says so: the apps timed
   it when they next looked, and a busy one saw the second press too late,
   or both as one -- a folder double-clicked in Files only got selected. */
#define DBL_TICKS 50u           /* 500 ms, as on Windows */
static uint32_t g_press_seq, g_dbl_seq, g_press_t;
static int g_press_x, g_press_y, g_press_armed;

/* ── Accumulator for sub-cell motion ─────────────────────────── */
#define MOUSE_DIVISOR 4   /* base divisor for slow/precise movement */
static int accum_x=0, accum_y=0;
static int sync_fail=0;   /* consecutive sync failures → force resync */

/* ── v0.8.9.6: SPEED IS A FRACTION OF THE SCREEN, NOT A NUMBER OF CELLS ──
 *
 * The pointer moved MOUSE_DIVISOR counts per CELL. On 80x25 that is
 * 320 counts across the screen and felt right. On the high-resolution
 * grids 0.8.8 made possible it is not: 240 columns is 960 counts, so
 * the same hand movement crossed a third as much of the screen. Kyan,
 * on the HP at high resolution: "heel sloom" -- very sluggish. Nothing
 * was wrong with the mouse; the speed was tied to the wrong unit.
 *
 * And the two axes disagreed. A cell is twice as tall as it is wide,
 * so four counts per cell moved the pointer twice as many PIXELS
 * vertically as horizontally -- 80x25 on 1280x800 was 4 px per count
 * across and 8 px per count down.
 *
 * Both are one rule now: MOUSE_SPAN counts cross the whole width, at
 * every grid, and the vertical span is whatever keeps a count the same
 * number of pixels on both axes. At 80 columns the horizontal speed is
 * exactly what it always was -- 320 / 80 is MOUSE_DIVISOR -- so the
 * stock desktop feels the same left-to-right; only the grids that were
 * slow got faster, and the vertical that was twice too fast got
 * honest.
 *
 * The accumulators are in count*cell units, so the arithmetic stays
 * integer and nothing below a cell is lost between reports. */
#define MOUSE_SPAN (80 * MOUSE_DIVISOR)          /* counts per screen width */

/* The per-report acceleration, on the RAW counts: a report bigger than
   six counts is a fast movement and moves twice as far. Applied to the
   magnitude, then the sign restored -- see the v0.7.17 note below for
   what comparing a signed value costs. */
static inline __attribute__((unused)) int accelerate(int raw){
    int mag = raw < 0 ? -raw : raw;
    return mag > 6 ? raw * 2 : raw;
}

/* ── v0.7.17, kept because the rule outlived the function ─────────────
   The acceleration used to be adaptive_delta(), whose test was

       if(raw_accum < 0 ? -raw_accum : raw_accum > 6 * divisor)

   `>` binds tighter than `?:`, so for a NEGATIVE accumulator the
   condition was just `-raw_accum` -- always true -- and every leftward
   and upward movement got the boost regardless of speed. The pointer
   moved twice as far left as right for the same hand motion. The rule
   that fixed it is the one accelerate() follows: take the magnitude
   first, then compare. adaptive_delta() itself went in v0.8.9.6, when
   the acceleration moved onto the raw counts. */

/* ── mouse_apply ──────────────────────────────────────────────────────
   The accumulator, the acceleration, the clamp and the button edge --
   ONE copy, reached by every pointing device there is.

   This was the body of mouse_feed()'s case 2 and was lifted out
   unchanged in v0.8.8.11, when an I2C trackpad became a third source
   of movement. This file's own header says why it must not be copied:
   "a second copy of that arithmetic is a second place for the
   v0.7.17 acceleration-precedence bug to live." A third source would
   have been a third place.

   dx and dy are already in VGA's sense: positive x is right, positive
   y is DOWN. A caller whose hardware disagrees flips the sign on the
   way in, which is what mouse_feed() does for PS/2's inverted Y.
   `new_btn` is a PS/2-style mask: 1 left, 2 right. */
/* How far one count moves on each axis, as a fraction: `num` cells per
   `den` counts. Derived from the grid every time, because a grid can
   change under the pointer -- an app's viewport, a `layout`. */
static __attribute__((unused)) void mouse_ratio(int *num_x, int *den_x, int *num_y, int *den_y)
{
    /* v0.9.6.5: the SCREEN's grid, not the app's box: the pointer now
       lives on the whole screen, so it can reach a window's title bar
       and the taskbar outside the box. */
    int cols = vga_phys_cols(), rows = vga_phys_rows(), cw = 8, ch = 16;
    long pw, ph;
    vga_cell_px(&cw, &ch);
    if (cols < 1) cols = 1;
    if (rows < 1) rows = 1;
    if (cw < 1) cw = 1;
    if (ch < 1) ch = 1;
    pw = (long)cols * cw;                    /* the grid in pixels */
    ph = (long)rows * ch;
    *num_x = cols;  *den_x = MOUSE_SPAN;
    /* Same pixels per count vertically: the height takes
       MOUSE_SPAN * ph / pw counts. Never below one. */
    *num_y = rows;
    *den_y = (int)((MOUSE_SPAN * ph + pw / 2) / pw);
    if (*den_y < 1) *den_y = 1;
}

/* v0.9.7.10: the arrow shows once the mouse is used, and hides again
   when somebody types -- as on any desktop: a pointer parked over the
   text being typed is in the way. Cleared by a real key press
   (drivers/keyboard.c, usb/hid.c), never by a key a click injects. */
static int g_ptr_wanted;
/* one more for every move, press and turn of the wheel: shell/powermgr.c
   sees from it that somebody is there */
static volatile uint32_t g_seen;
uint32_t mouse_seen(void){ return g_seen; }
void mouse_note_typing(void){ g_ptr_wanted = 0; }
/* v0.9.20.2: an app can do without the arrow, or take the mouse to look
   around with (shell/appptr.c). Weak: the host suites link this file alone. */
extern int  appptr_hidden(void) __attribute__((weak));
extern int  appptr_frozen(void) __attribute__((weak));
extern int  appptr_back(void)   __attribute__((weak));      /* v0.9.21.3 */
extern void appptr_press(void)  __attribute__((weak));
int  mouse_pointer_wanted(void){ return (g_ptr_wanted || (appptr_back && appptr_back())) && !(appptr_hidden && appptr_hidden()); }

/* v0.9.20: how far the mouse itself moved since the last call, wherever
   the pointer is -- games turn with it (shell/nativeapp.c) */
static int g_mot_x, g_mot_y;
void mouse_take_motion(int *dx, int *dy)
{
    *dx = g_mot_x; *dy = g_mot_y;
    g_mot_x = g_mot_y = 0;
}

static void mouse_apply(int raw_dx, int raw_dy, int new_btn)
{
    int dx, dy, nx, dnx, ny, dny;
    g_mot_x += raw_dx; g_mot_y += raw_dy;
    if((raw_dx || raw_dy) && appptr_frozen && appptr_frozen()) raw_dx = raw_dy = 0;   /* v0.9.20.2 */

    if(raw_dx || raw_dy || new_btn != mouse_btn_prev){ g_ptr_wanted = 1; g_seen++; }

    /* v0.9.8.1: IN PIXELS. Kyan, 25 Nov, on the HP: the pointer "feels
       tied to the grid ... blocky", not gliding like on Windows. It was:
       MOUSE_SPAN (320) counts crossed the screen, so on 1920 pixels one
       count of the mouse was a 6-pixel jump, however slowly it moved.
       Now a count is a pixel or two (one at 1280 wide, two at 1920) when
       the mouse moves slowly -- precise -- and up to screen-width / 256
       pixels when it moves fast, rising with the size of the report: an
       acceleration curve like any desktop's. The position is kept in
       sixteenths of a pixel: the cell (mouse_x, mouse_y) plus how far
       into it (accum_x, accum_y), so nothing below a pixel is lost. */
    {
        int cw = 8, ch = 16, gw, gh, m, g, base, cap;
        long px, py;
        vga_cell_px(&cw, &ch);
        if(cw < 1) cw = 1;
        if(ch < 1) ch = 1;
        gw = vga_phys_cols() * cw; gh = vga_phys_rows() * ch;
        if(gw < 1) gw = 1;
        if(gh < 1) gh = 1;
        m = raw_dx < 0 ? -raw_dx : raw_dx;
        if((raw_dy < 0 ? -raw_dy : raw_dy) > m) m = raw_dy < 0 ? -raw_dy : raw_dy;
        /* The speed is the counts of the last 50 ms, not the size of one
           report: a mouse that reports every 4 ms and one that reports
           every 10 ms -- or QEMU merging two reports into one -- are the
           same hand movement and get the same acceleration. */
        {
            extern uint32_t get_ticks(void);
            uint32_t now = get_ticks();
            int k = (int)(now % 5u);
            int rep = m, win = 0;
            if(g_vel_t[k] != now){ g_vel_t[k] = now; g_vel_n[k] = 0; }
            g_vel_n[k] += m;
            for(int j = 0; j < 5; j++) if(now - g_vel_t[j] < 5u) win += g_vel_n[j];
            /* ...but reports handled late arrive together, in one tick, and
               look fast: a slow report (4 or less) never counts as more than
               four of itself. Fast is fast by both measures. */
            m = win < 4 * rep ? win : 4 * rep;
        }
        base = 16 * (gw >= 1920 ? 2 : 1);           /* sixteenths of a pixel a count */
        cap = 16 * gw / 256;
        if(cap < base) cap = base;
        /* up to 16 counts in 50 ms (320 a second): a pixel or two a count,
           exact; faster, rising steeply to the cap -- a swipe crosses the
           screen as fast as before 0.9.8.1, a slow push lands on a pixel */
        g = m <= 16 ? base : base + (m - 16) * base / 8;
        if(g > cap) g = cap;
        if(accum_x >= cw * 16) accum_x = cw * 16 - 1;
        if(accum_y >= ch * 16) accum_y = ch * 16 - 1;
        if(accum_x < 0) accum_x = 0;
        if(accum_y < 0) accum_y = 0;
        px = (long)mouse_x * cw * 16 + accum_x + (long)raw_dx * g;
        py = (long)mouse_y * ch * 16 + accum_y + (long)raw_dy * g;
        if(px < 0) px = 0;
        if(py < 0) py = 0;
        if(px > (long)gw * 16 - 1) px = (long)gw * 16 - 1;
        if(py > (long)gh * 16 - 1) py = (long)gh * 16 - 1;
        mouse_x = (int)(px / (cw * 16)); accum_x = (int)(px - (long)mouse_x * cw * 16);
        mouse_y = (int)(py / (ch * 16)); accum_y = (int)(py - (long)mouse_y * ch * 16);
        (void)nx; (void)dnx; (void)ny; (void)dny; (void)dx; (void)dy;
    }

    {
        /* v0.9.8: a press that is not on the content of the app in front
           -- a title bar, the taskbar, another window, the desktop around
           them -- is the window manager's (shell/chrome.c wm_hook). Where
           it went is decided where it was pressed, not where it is read. */
        int press = new_btn & ~mouse_btn_prev;
        if(press){
            extern int vga_wm_on(void);
            extern int vga_wm_click_is_app(int x, int y);
            int px, py;
            px_now(&px, &py);
            if(press & 1){
                extern uint32_t get_ticks(void);
                uint32_t now = get_ticks();
                int dx = px - g_press_x, dy = py - g_press_y;
                g_press_seq++;
                if(g_press_armed && now - g_press_t < DBL_TICKS && dx*dx + dy*dy < 64){
                    g_dbl_seq = g_press_seq; g_press_armed = 0;
                } else g_press_armed = 1;
                g_press_t = now; g_press_x = px; g_press_y = py;
            }
            if(vga_wm_on() && !vga_wm_click_is_app(px, py)){
                g_wm_edge |= press; g_wm_x = px; g_wm_y = py; g_wm_seq++;
                press = 0;
            }
            else if(appptr_press) appptr_press();
        }
        mouse_btn_edge |= press;
    }
    mouse_btn_prev  = new_btn;
    mouse_btn       = new_btn;
}

/* v0.9.8: the pointer on the screen, in pixels */
static void frac_now(int *fx, int *fy);
static void px_now(int *x, int *y)
{
    extern void vga_mouse_px(int col, int row, int fx, int fy, int *x, int *y);
    int fx, fy;
    frac_now(&fx, &fy);
    vga_mouse_px(mouse_x, mouse_y, fx, fy, x, y);
}
void mouse_get_px(int *x, int *y){ mouse_sync(); px_now(x, y); }
/* v0.9.20.2, for shell/appptr.c: where it is without pumping USB (safe in
   an interrupt), and putting it somewhere, in pixels of the screen */
void mouse_now_px(int *x, int *y){ px_now(x, y); }
void mouse_warp_px(int x, int y)
{
    extern void vga_mouse_px(int col, int row, int fx, int fy, int *x, int *y);
    int ox, oy, cw = 8, ch = 16, gw, gh;
    vga_mouse_px(0, 0, 0, 0, &ox, &oy);
    vga_cell_px(&cw, &ch);
    if(cw < 1) cw = 1;
    if(ch < 1) ch = 1;
    gw = vga_phys_cols() * cw; gh = vga_phys_rows() * ch;
    x -= ox; y -= oy;
    if(x >= gw) x = gw - 1;
    if(y >= gh) y = gh - 1;
    if(x < 0) x = 0;
    if(y < 0) y = 0;
    mouse_x = x / cw; accum_x = x % cw * 16;
    mouse_y = y / ch; accum_y = y % ch * 16;
}
int mouse_buttons_raw(void){ mouse_sync(); return mouse_btn; }
int mouse_take_wm_clicks(int *x, int *y)
{
    int e;
    mouse_sync();
    e = g_wm_edge; g_wm_edge = 0;
    if(x) *x = g_wm_x;
    if(y) *y = g_wm_y;
    return e;
}
/* A click that brought a window forward is that window's click too. */
void mouse_repost_clicks(int edges){ mouse_btn_edge |= edges; }
/* v0.9.18.8: a press that closed a menu, handed on to whatever is under
   (x, y) now that the menu is gone -- the window manager's, or the app's
   in front. A right-click elsewhere then opens the menu there, as on
   Windows, instead of only closing it. */
void mouse_repost_at(int edges, int x, int y)
{
    extern int vga_wm_on(void);
    extern int vga_wm_click_is_app(int x, int y);
    if(!edges) return;
    if(vga_wm_on() && !vga_wm_click_is_app(x, y)){
        g_wm_edge |= edges; g_wm_x = x; g_wm_y = y; g_wm_seq++;
    } else mouse_btn_edge |= edges;
}
/* v0.9.18.8: how many presses the window manager has been given, for a
   menu inside an app's window: a press outside the window (the taskbar,
   another window) closes it, and the window manager still acts on it. */
unsigned mouse_wm_click_seq(void){ mouse_sync(); return g_wm_seq; }

/* An I2C-HID trackpad, through the same arithmetic. drivers/i2c_hid.c
   has already turned absolute finger positions into deltas -- that
   part belongs there, because only it knows when the finger was
   lifted -- and what arrives here is movement in VGA's sense. */
void mouse_feed_i2c(int dx, int dy, int buttons)
{
    mouse_apply(dx, dy, buttons & 3);
}

/* ── mouse_feed ──────────────────────────────────────────────── */
/* ── v0.9.7.7: A HALF PACKET EXPIRES ─────────────────────────────────
 * drivers/keyboard.c sends a byte to the mouse whenever the mouse is
 * mid-packet, whatever the controller's AUX bit says -- for UTM, whose
 * external mice lose that bit on packet bytes 2 and 3 (see the note
 * there). But nothing ever ended a packet that did not finish. One
 * stray aux byte with bit 3 set -- an ACK (0xFA), a byte dropped out of
 * a packet -- left mouse_cycle at 1 for good, and the next TWO bytes
 * from the KEYBOARD were eaten as the rest of it: one key press, make
 * and break, gone. Found by 0.9.7.7's harness sweep, as an Enter that
 * Retro PC never received, one run in three; the CPU was idle in
 * keyboard_waitchar() the whole time.
 *
 * A packet's three bytes leave the mouse back to back, a few ms apart,
 * so a packet still unfinished 50 ms after its last byte never will
 * be. It is dropped, and the byte goes where the controller says. */
#define MOUSE_PACKET_TICKS 5u            /* 50 ms; get_ticks() is 10 ms */
extern uint32_t get_ticks(void);
static uint32_t g_mouse_last;

void mouse_feed(uint8_t data){
    g_mouse_last = get_ticks();
    switch(mouse_cycle){
        case 0:
            if(!(data&0x08)){
                /* Bad sync byte — allow a few misses before forcing reset */
                if(++sync_fail >= 8){ sync_fail=0; mouse_cycle=0; }
                break;
            }
            sync_fail=0;
            mouse_bytes[0]=(int8_t)data; mouse_cycle=1; break;
        case 1:
            mouse_bytes[1]=(int8_t)data; mouse_cycle=2; break;
        case 2:
            mouse_bytes[2]=(int8_t)data; mouse_cycle=0;

            /* v0.9.15.21: with the absolute pointer on, PS/2 movement is the
               same hand movement again, relative -- following both makes
               the pointer jitter. The absolute one is the truth. */
            if(vmm_on) break;
            /* Y axis: PS/2 positive = up, VGA = down. */
            mouse_apply(mouse_bytes[1], -mouse_bytes[2],
                        (uint8_t)mouse_bytes[0] & 0x03);
            break;
    }
}

/* ── PS/2 controller helpers ─────────────────────────────────── */
/* v0.8.5.6: i8042_delay() before every status read.
   These two loops were the v0.8.5.3 bug, untouched. That release found
   that two 8042 accesses with no I/O delay between them make an SMM
   emulated controller serve a stale status register -- which doubled
   every keystroke -- and fixed kbc_drain() in drivers/keyboard.c. It
   did not fix keyboard_init(), and it did not fix this file, which
   drives the SAME controller through the SAME two ports.

   For the mouse the stale read costs differently: mr() returning early
   means mouse_rd() reads 0x60 before a byte is there and gets the
   previous one, so a three-byte movement packet is parsed one byte out
   of phase -- which reads as a pointer that jumps. mw() returning early
   means the 0xD4 prefix or the command byte after it is dropped, and a
   mouse that misses its ACK is a mouse this driver gives up on
   (`if(mouse_rd()!=0xFA) return;`).

   The delay goes BEFORE the read, not after -- see include/io.h. */
static void mw(void){
    for(int t=I8042_SPINS; t; t--){ i8042_delay(); if(!(inb(0x64)&0x02)) return; }
}
static void mr(void){
    for(int t=I8042_SPINS; t; t--){ i8042_delay(); if(inb(0x64)&0x01) return; }
}
static void mouse_cmd(uint8_t c){ mw();outb(0x64,0xD4); mw();outb(0x60,c); }
static uint8_t mouse_rd(void){ mr();return inb(0x60); }

void mouse_init(void){
    /* Enable aux device */
    mw(); outb(0x64,0xA8);
    /* Read config byte, clear IRQ12 enable (bit1) and mouse clock
       disable (bit5).  IRQ12 stays off — we poll instead. */
    mw(); outb(0x64,0x20); mr();
    uint8_t cfg = inb(0x60);
    cfg &= ~0x02;   /* disable IRQ12       */
    cfg &= ~0x20;   /* enable mouse clock  */
    mw(); outb(0x64,0x60); mw(); outb(0x60,cfg);

    /* Reset mouse */
    mouse_cmd(0xFF);
    if(mouse_rd()!=0xFA){ return; }   /* no ACK → no mouse */
    mouse_rd(); mouse_rd();           /* BAT result + device ID */

    /* Set 200 samples/sec (vs default 100) for smoother tracking */
    mouse_cmd(0xF3); mouse_rd(); mouse_cmd(200); mouse_rd();
    /* Set resolution: 4 counts/mm (default 4, but re-set explicitly) */
    mouse_cmd(0xE8); mouse_rd(); mouse_cmd(0x03); mouse_rd();
    /* Enable data reporting */
    mouse_cmd(0xF4); mouse_rd();

    ps2_ready = 1;
}

/* ── the USB side's half of the answer ───────────────────────────────
 *
 * usb/hid.c calls these as it rebuilds its table. The pair mirrors
 * usbnet_release()/usbnet_probe() around a rescan, and for the same
 * reason: usb_hid_init() sets its device count back to zero and walks
 * the bus again, so a count kept here and never reset would survive a
 * mouse being unplugged and keep claiming a pointer that is gone.
 *
 * A count rather than a flag, because two mice is a thing people do
 * and unplugging one of them must not take the pointer away. */
void mouse_usb_forget_all(void){ usb_pointers = 0; }
void mouse_usb_attach(void)    { usb_pointers++; }
/* A trackpad does not come and go, so there is no forget for it: an
   I2C device is soldered down and a count that only rises is the
   truth about one. */
void mouse_i2c_attach(void)    { i2c_pointers++; }
int  mouse_i2c_count(void)     { return i2c_pointers; }

/* ── v0.8.8.11: READING THE POINTER PUMPS THE USB MOUSE ───────────────
 *
 * PS/2 pushes: a packet arrives at port 0x60 and mouse_feed() is
 * called from the interrupt path, so the cached position is current
 * whenever anybody looks at it.
 *
 * USB does not. usb_hid_poll() has to go and ask, and it was called
 * from exactly two places -- drivers/keyboard.c's two read paths. So
 * on a machine whose only pointer is a USB mouse, the pointer moved
 * only when something read the KEYBOARD.
 *
 * ── THE HANG THAT MADE THIS URGENT ───────────────────────────────────
 *
 * shell/desktop.c, Notepad's right-click menu:
 *
 *     if(mb&2){                                  // right button down
 *         do { mouse_get(&mx,&my,&mb); } while(mb&2);   // wait for release
 *
 * Nothing in that loop reads the keyboard, so with a USB mouse
 * nothing polled USB, so mouse_btn never changed, so the loop never
 * ended -- and it reads no keys either, so there was no way out of
 * it. A right-click in Notepad froze the machine. mouse_is_ready()
 * returns true for a USB-only pointer (`ps2_ready || usb_pointers`),
 * which is correct and is what made the block reachable.
 *
 * That is also exactly how a working mouse gets reported as a broken
 * one: the mouse was fine, Notepad was not.
 *
 * Fixing the one loop would have left the next one to be written.
 * Draining USB whenever anybody asks where the pointer IS makes the
 * cached position mean the same thing for both buses, which is what
 * every caller already assumed.
 *
 * ── REENTRANCY ───────────────────────────────────────────────────────
 *
 * usb_hid_poll() -> mouse_report() -> mouse_feed() does not call back
 * in here today, and the guard is here so that it cannot start to:
 * a mouse_get() reached from inside a USB transfer would recurse
 * through the host controller, which is the one thing the polled
 * design has no way to survive.
 */
extern void usb_hid_poll(void);
extern void i2c_hid_poll(void);
static int mouse_in_sync = 0;

static void vmm_poll(void);
void mouse_sync(void)
{
    if(vmm_on) vmm_poll();
    /* Both polled buses, for the same reason: neither pushes. */
    if(usb_pointers <= 0 && i2c_pointers <= 0) return;
    if(mouse_in_sync) return;          /* see above */
    mouse_in_sync = 1;
    if(usb_pointers > 0) usb_hid_poll();
    if(i2c_pointers > 0) i2c_hid_poll();
    mouse_in_sync = 0;
}

/* v0.9.6: the buttons belong to the task in front. A task running
   behind it still sees where the pointer is, but never a press -- and
   never CONSUMES one, which matters more: mouse_get_clicks() clears
   the edge it reads. A pointer, set by kernel/task.c, so this file
   still links alone. */
static int (*g_front_check)(void);
void mouse_set_front_check(int (*fn)(void)){ g_front_check = fn; }
static int mouse_mine(void){ return !g_front_check || g_front_check(); }

/* v0.9.6.5: the position is kept on the SCREEN; an app gets it inside
   its own box, held at the box's edge while the pointer is outside it
   -- an app indexing a cell array by it must never see a column it
   does not have. Outside the box the buttons are not the app's either:
   they belong to the window's title bar and the taskbar. */
extern int vga_wm_cur_map(int x, int y, int *cx, int *cy);
static int outside_box(void)
{
    int vx, vy, vw, vh;
    {   /* v0.9.8: a window anywhere on the screen, in pixels */
        int px, py, cx, cy, r;
        mouse_get_px(&px, &py);
        r = vga_wm_cur_map(px, py, &cx, &cy);
        if(r >= 0) return !r;
        if(r == -2) return 1;          /* the desktop, under a window or the bar */
    }
    if(!vga_viewport_active()) return 0;
    vga_viewport_get(&vx, &vy, &vw, &vh);
    return mouse_x < vx || mouse_y < vy || mouse_x >= vx + vw || mouse_y >= vy + vh;
}
int mouse_outside(void){ mouse_sync(); return outside_box(); }

void mouse_get(int *x,int *y,int *btn){
    int vx = 0, vy = 0, vw = 0, vh = 0, lx, ly;
    mouse_sync();
    lx = mouse_x; ly = mouse_y;
    {   /* v0.9.8: inside a window placed by the window manager */
        int px, py, cx, cy;
        mouse_get_px(&px, &py);
        if(vga_wm_cur_map(px, py, &cx, &cy) >= 0){
            *x = cx; *y = cy;
            *btn = (mouse_mine() && !outside_box()) ? mouse_btn : 0;
            return;
        }
    }
    if(vga_viewport_active()){
        vga_viewport_get(&vx, &vy, &vw, &vh);
        lx -= vx; ly -= vy;
        if(lx < 0) lx = 0;
        if(ly < 0) ly = 0;
        if(lx > vw - 1) lx = vw - 1;
        if(ly > vh - 1) ly = vh - 1;
    }
    *x = lx; *y = ly;
    *btn = (mouse_mine() && !outside_box()) ? mouse_btn : 0;
}
void mouse_get_phys(int *x, int *y){ mouse_sync(); *x = mouse_x; *y = mouse_y; }

/* v0.9.7.10: how far INTO its cell the pointer is, in pixels, for the
   arrow -- the movement the cell position has not used up yet. Never
   outside the cell, so the arrow's tip is always over the cell a click
   goes to. */
static void frac_now(int *fx, int *fy);
void mouse_get_frac(int *fx, int *fy)
{
    mouse_sync();
    frac_now(fx, fy);
}
/* v0.9.8: the same without pumping USB -- mouse_apply() needs it, and it
   can run from the PS/2 interrupt */
static void frac_now(int *fx, int *fy)
{
    int cw = 8, ch = 16;
    vga_cell_px(&cw, &ch);
    *fx = (accum_x > 0 ? accum_x : 0) / 16;          /* v0.9.8.1: sixteenths of a pixel */
    *fy = (accum_y > 0 ? accum_y : 0) / 16;
    if (*fx >= cw) *fx = cw - 1;
    if (*fy >= ch) *fy = ch - 1;
}

/* ── pull the pointer back onto the current LOGICAL grid ──────────────
   The clamp in mouse_feed() runs when a packet arrives, so it is the
   right thing in the steady state and does nothing at the moment the
   grid changes under it. v0.8.8.4 made that moment common: entering an
   app sets an 80x25 viewport on a wider panel, and a pointer last seen
   at column 85 then sits outside the app's console until the mouse is
   moved. An app hit-testing against a coordinate outside its own box
   finds the wrong cell or nothing at all.

   Called by whoever changes the grid. Cheap, and idempotent. */
void mouse_clamp_to_grid(void)
{
    int maxx = vga_phys_cols() - 1, maxy = vga_phys_rows() - 1;   /* v0.9.6.5 */
    if(maxx < 0) maxx = 0;
    if(maxy < 0) maxy = 0;
    if(mouse_x > maxx) { mouse_x = maxx; accum_x = 0; }
    if(mouse_y > maxy) { mouse_y = maxy; accum_y = 0; }
    if(mouse_x < 0) { mouse_x = 0; accum_x = 0; }
    if(mouse_y < 0) { mouse_y = 0; accum_y = 0; }
}

/* THE one answer. Nothing else in the tree may ask a driver directly:
   the question is "can the user point at something", and neither
   driver knows that on its own. */
int  mouse_is_ready(void)              { return ps2_ready || vmm_on
                                                || usb_pointers > 0
                                                || i2c_pointers > 0; }

/* And the two halves, named separately -- for the BOOT LOG, which must
   report what actually happened rather than what was attempted. A log
   line that says "mouse polled" on a machine with no mouse is exactly
   what tools/check_boot_log.py exists to refuse, and kernel/main.c
   printed one unconditionally for every release up to and including
   v0.8.8. */
int  mouse_ps2_ready(void)             { return ps2_ready; }
int  mouse_usb_count(void)             { return usb_pointers; }
int  mouse_mid_packet(void){
    if(mouse_cycle > 0 && get_ticks() - g_mouse_last > MOUSE_PACKET_TICKS)
        mouse_cycle = 0;                 /* v0.9.7.7: a half packet expires */
    return mouse_cycle > 0;
}
/* v0.9.21: a byte the controller calls the keyboard's, in the middle of a
   packet: is it the mouse's all the same (see mouse_feed)? In a virtual
   machine with the absolute pointer, PS/2 packets only say "look", with a
   movement of 0 or 1, and every click sends some. A key pressed just then was
   taken for the rest of one: after a click into a text, letters went missing
   or came out small. There, a byte that can't be such a movement is a key. */
int  mouse_takes(uint8_t sc){
    return mouse_mid_packet() && !(vmm_on && sc > 8);
}
/* Pumped for the same reason mouse_get() is: a caller that only ever
   asks "was there a click" is a caller that never reads the keyboard,
   and shell/chat.c is one. */
/* v0.9.6.3: the scroll wheel, in notches, + away from the user. Fed
   by usb/hid.c (a mouse's fourth byte) and drivers/i2c_hid.c (a wheel
   field, or two fingers on the pad); read and cleared by whoever is in
   front, like the clicks. Bounded, so a wheel spun while nothing reads
   it does not scroll a list for a minute afterwards. */
static int mouse_wheel_acc = 0;
void mouse_wheel_add(int n)
{
    g_seen++;
    mouse_wheel_acc += n;
    if(mouse_wheel_acc >  8) mouse_wheel_acc =  8;
    if(mouse_wheel_acc < -8) mouse_wheel_acc = -8;
}
int  mouse_get_wheel(void)
{
    int w;
    mouse_sync();
    if(!mouse_mine()) return 0;
    w = mouse_wheel_acc; mouse_wheel_acc = 0;
    return w;
}

int  mouse_get_clicks(void)            { mouse_sync();
                                         if(!mouse_mine()) return 0;
                                         /* v0.9.6.5: outside the box, the
                                            click is the chrome's: kept */
                                         if(outside_box()) return 0;
                                         { int e=mouse_btn_edge; mouse_btn_edge=0; return e; } }
/* v0.9.6.5: the window chrome's read, wherever the pointer is. */
int  mouse_take_clicks(void)           { mouse_sync();
                                         if(!mouse_mine()) return 0;
                                         { int e=mouse_btn_edge; mouse_btn_edge=0; return e; } }

/* v0.9.19.6: the left button for shell/pxui.c, all of it from one moment:
   is it down, is there a press for this app (taken), which press is the
   last one and which one made a double click. */
void mouse_take_left(int *down, int *edge, uint32_t *seq, uint32_t *dbl)
{
    mouse_sync();
    *down = mouse_btn & 1; *seq = g_press_seq; *dbl = g_dbl_seq;
    *edge = 0;
    if(mouse_mine()){ *edge = mouse_btn_edge & 1; mouse_btn_edge = 0; }
}

/* v0.9.20.3: where the left button last went down, on the screen */
void mouse_press_px(int *x, int *y){ *x = g_press_x; *y = g_press_y; }

/* ── v0.9.15.21: THE VMWARE ABSOLUTE POINTER ─────────────────────────────
 * For the browser demo on techhavenstudios.com: v86 (and QEMU with
 * vmmouse, and VMware) answer the "backdoor" port 0x5658 with the
 * pointer's ABSOLUTE position, 0..65535 on each axis of the screen. A
 * relative PS/2 mouse inside a browser page never lines up with the
 * host's pointer -- the acceleration above is right for a real mouse and
 * wrong for that -- and a finger on a phone is a position, not a
 * movement. Same protocol as Linux's vmmouse driver:
 *   eax = 0x564D5868 ('VMXh'), ecx = command, dx = 0x5658, `in eax, dx`
 *   10 GETVERSION (ebx comes back as the magic)
 *   41 COMMAND: ebx 0x45414552 enable, 0x53424152 request absolute
 *   40 STATUS: eax low 16 bits = words queued, 0xffff0000 = error
 *   39 DATA (ebx = 4): eax buttons (0x20 left, 0x10 right, 0x08 middle),
 *      ebx x, ecx y, edx wheel
 * Probed only under a hypervisor (CPUID.1:ECX bit 31) or with `demo`:
 * on bare metal port 0x5658 belongs to nobody we know. */
static void vmm_call(uint32_t cmd, uint32_t arg, uint32_t r[4])
{
    uint32_t a, b, c, d;
    __asm__ volatile("inl %%dx, %%eax"
                     : "=a"(a), "=b"(b), "=c"(c), "=d"(d)
                     : "a"(0x564D5868u), "b"(arg), "c"(cmd), "d"(0x5658u)
                     : "memory");
    r[0] = a; r[1] = b; r[2] = c; r[3] = d;
}
static int under_hypervisor(void)
{
    uint32_t a = 1, b, c, d;
    __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "=c"(c), "=d"(d));
    return (int)((c >> 31) & 1);
}
static void vmm_poll(void)
{
    uint32_t r[4];
    for(int guard = 0; guard < 64; guard++){
        vmm_call(40, 0, r);
        if((r[0] & 0xffff0000u) == 0xffff0000u){       /* error: start it again */
            vmm_call(41, 0x45414552u, r); vmm_call(41, 0x53424152u, r);
            return;
        }
        if((r[0] & 0xffffu) < 4) return;
        vmm_call(39, 4, r);
        uint32_t st = r[0], ax = r[1] & 0xffffu, ay = r[2] & 0xffffu;
        int btn = ((st & 0x20) ? 1 : 0) | ((st & 0x10) ? 2 : 0) | ((st & 0x08) ? 4 : 0);
        int cw = 8, ch = 16, gw, gh;
        if(r[3]) mouse_wheel_add(-(int)(int8_t)r[3]);      /* v0.9.20.2: + is towards the user here */
        vga_cell_px(&cw, &ch);
        if(cw < 1) cw = 1;
        if(ch < 1) ch = 1;
        gw = vga_phys_cols() * cw; gh = vga_phys_rows() * ch;
        if(gw < 1) gw = 1;
        if(gh < 1) gh = 1;
        long px = (long)((uint64_t)ax * (uint64_t)gw * 16u / 65536u);
        long py = (long)((uint64_t)ay * (uint64_t)gh * 16u / 65536u);
        int nx = (int)(px / (cw * 16)), ny = (int)(py / (ch * 16));
        int fx = (int)(px - (long)nx * cw * 16), fy = (int)(py - (long)ny * ch * 16);
        /* v0.9.20.2: how far it moved, for an app that looks around with
           the mouse; while one does, the pointer itself stays */
        {
            static long lx = -1, ly;
            if(lx >= 0){ g_mot_x += (int)(px / 16 - lx); g_mot_y += (int)(py / 16 - ly); }
            if(lx != px / 16 || ly != py / 16) g_seen++;
            lx = px / 16; ly = py / 16;
        }
        if(!(appptr_frozen && appptr_frozen())){
            if(nx != mouse_x || ny != mouse_y || fx != accum_x || fy != accum_y) g_ptr_wanted = 1;
            mouse_x = nx; mouse_y = ny; accum_x = fx; accum_y = fy;
        }
        mouse_apply(0, 0, btn);                          /* the button edges, where the pointer is now */
    }
}
void mouse_vmm_init(void)
{
    extern int boot_is_demo(void) __attribute__((weak));   /* weak: host suites link this file alone */
    uint32_t r[4];
    if(!(boot_is_demo && boot_is_demo()) && !under_hypervisor()) return;
    vmm_call(10, 0, r);
    if(r[1] != 0x564D5868u) return;                      /* nobody answered */
    vmm_call(41, 0x45414552u, r);                        /* enable */
    vmm_call(40, 0, r);
    if((r[0] & 0xffffu) != 1) return;
    vmm_call(39, 1, r);
    if(r[0] != 0x3442554au) return;                      /* the version word */
    vmm_call(41, 0x53424152u, r);                        /* absolute, please */
    vmm_on = 1;
    klog(KLOG_OK, "mouse: VMware absolute pointer (browser demo / VM)");
}

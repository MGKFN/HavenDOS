/* ============================================================================
   HavenDOS -- the pointer of the app in front (v0.9.20.2)

   Kyan, 23 Dec, on DOOM: "games that use the cursor should remove cursor".
   Two ways an app does without the arrow:

   - it says so: appptr_shape(APPPTR_HIDDEN), for a game played with the keys
     or with something of its own under the mouse. The arrow is gone over
     the app's content and there again on its title bar, on the taskbar and
     while a menu is open.
   - it reads how far the mouse MOVED (hv_mouse_motion): the app takes the
     mouse. The arrow is gone and stays in the middle of the window, so
     turning around never runs into the edge of the screen. Esc or the
     Windows key gives the mouse back; Esc again, any other key or a click
     in the window takes it again.

   v0.9.21.3: Kyan, 27 Dec: "when entering pause menus in games the cursor
   doesn't come back automatically". Esc is a key, and a key hides the arrow
   until the mouse moves (mouse_note_typing). So an app that had no arrow and
   gets it back shows it at once, and keys leave it alone (appptr_back) until
   the app takes it again.

   Everything is by task and only counts while that task runs, so an app that
   crashes or hangs never keeps the arrow.
   ============================================================================ */
#include "../include/types.h"
#include "../include/task.h"
#include "../include/wm.h"
#include "../include/appptr.h"

extern uint32_t get_ticks(void);
extern int  wm_busy_now(void);                 /* Start or a menu has the keys */
extern int  vga_wm_on(void);
extern int  vga_wm_click_is_app(int x, int y);
extern void mouse_get_px(int *x, int *y);
extern void mouse_now_px(int *x, int *y);      /* the same without pumping USB */
extern void mouse_warp_px(int x, int y);

typedef struct { uint32_t id; uint8_t shape, show, held, want, back; uint32_t seen; } ap_t;
static ap_t g_ap[TASK_MAX];

static ap_t *of(int slot)
{
    if (slot < 0 || slot >= TASK_MAX) return 0;
    uint32_t id = task_id(slot);
    if (g_ap[slot].id != id) {
        ap_t z = { id, APPPTR_ARROW, 0, 0, 0, 0, 0 };
        g_ap[slot] = z;
    }
    return &g_ap[slot];
}
static ap_t *front(void) { return task_ready() ? of(task_front()) : 0; }
static int over_content(void)
{
    int x, y;
    mouse_now_px(&x, &y);
    return vga_wm_on() && vga_wm_click_is_app(x, y);
}
/* so long without asking: it does something else now, or it hangs. One
   second was too short for a 3D game on a slow PC (v0.9.20.4). */
#define AP_QUIET 250u
static int captured(const ap_t *a) { return a->held && !a->show && get_ticks() - a->seen < AP_QUIET; }

void appptr_shape(int shape)
{
    ap_t *a = of(task_current());
    if (!a) return;
    int had = a->held || a->shape == APPPTR_HIDDEN;
    a->shape = (uint8_t)(shape >= APPPTR_ARROW && shape <= APPPTR_NESW ? shape : APPPTR_ARROW);
    if (a->shape != APPPTR_ARROW) a->back = 0;
    else if (had) a->back = 1;
    /* v0.9.20.4: an app that wants an arrow is done looking around: a menu
       of its own. The next time it asks how far the mouse moved takes the
       mouse again, as the first time did. */
    if (a->shape != APPPTR_HIDDEN) { a->held = a->want = 0; a->seen = 0; }
}
void appptr_show(int on)
{
    ap_t *a = of(task_current());
    if (a) a->show = (uint8_t)(on ? a->show + 1 : a->show ? a->show - 1 : 0);
}
int appptr_capture(void)
{
    ap_t *a = of(task_current());
    if (!a) return 0;
    uint32_t now = get_ticks();
    if (!a->seen) a->want = 1;           /* the first time; after that a key or a click asks */
    a->seen = now ? now : 1;
    if (!task_is_front()) { a->held = 0; a->want = 0; return 0; }
    if (a->want && !a->held) {
        int x, y, w, h;
        a->want = 0; a->held = 1; a->back = 0;
        if (!over_content()) {
            vga_wm_rect(task_current(), &x, &y, &w, &h);
            mouse_warp_px(x + w / 2, y + h / 2);
        }
    }
    return a->held && over_content();
}

int appptr_hidden(void)
{
    ap_t *a = front();
    if (!a || a->show || (a->shape != APPPTR_HIDDEN && !captured(a))) return 0;
    return over_content();
}
/* the arrow is wanted, whatever was typed: it has just come back, or a
   dialog is open over an app that has none */
int appptr_back(void)
{
    ap_t *a = front();
    return a && (a->back || (a->show && (a->held || a->shape == APPPTR_HIDDEN)));
}
int appptr_frozen(void)
{
    ap_t *a = front();
    return a && captured(a) && over_content();
}
int appptr_kind(void)
{
    static const uint8_t K[7] = { PTR_ARROW, PTR_ARROW, PTR_TEXT, PTR_EW, PTR_NS, PTR_NWSE, PTR_NESW };
    ap_t *a = front();
    return a && !a->show ? K[a->shape] : PTR_ARROW;
}
void appptr_key(int sc, int e0)
{
    ap_t *a = front();
    if (!a || !a->seen || get_ticks() - a->seen > AP_QUIET || wm_busy_now()) return;
    if (sc == 0x38 || (e0 && (sc == 0x5B || sc == 0x5C))) return;       /* Alt and Windows: the desktop's */
    if (sc == 0x01 && a->held) { a->held = 0; a->back = 1; return; }
    if (!a->held) a->want = 1;
}
void appptr_press(void)
{
    ap_t *a = front();
    if (a && a->seen && !a->held && get_ticks() - a->seen <= AP_QUIET) a->want = 1;
}
void appptr_letgo(void)
{
    ap_t *a = front();
    if (!a) return;
    if (a->held) a->back = 1;
    a->held = a->want = 0;
}

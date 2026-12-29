/* third_party/micropython/port/modhaven.c -- the `haven` module (v0.9.19).

   What an App Library app (a MicroPython app, shell/applib.c) is given:
   a window drawn with the pixel controls of shell/pxui.c, files in its own
   folder, the network if its manifest asks for it, and the clipboard.

       import haven
       on = False
       while haven.frame():                 # False once the window is closed
           haven.clear()
           haven.text(16, 16, "Hello", size=28, bold=True)
           if haven.button(16, 60, 120, 36, "Click me", primary=True):
               haven.toast("Hi!")
           on = haven.toggle(16, 110, 200, 32, "Dark", on)
           haven.present()

   THE SANDBOX. This port has no `machine`, no `uctypes`, no open(): Python
   code cannot reach memory or files except through this module. When an
   installed app runs, shell/applib.c calls haven_sandbox() first: imports
   then come from the app's folder only, haven.read()/write() work in its
   DATA folder only, and haven.get() fails unless the app asked for the
   network. `python file.py` from the shell runs with no sandbox: files are
   the current folder's, as they always were. */
#include <stdint.h>
#include <string.h>

#include "py/runtime.h"
#include "py/obj.h"
#include "py/objstr.h"
#include "py/mperrno.h"

/* ── the kernel (the functions of include/pxui.h, written out: this library
      has its own include path. The records are the kernel's own.) ── */
#include "../../../include/pxui_types.h"
#include "../../../include/http_types.h"

extern const pxui_theme_t *pxui_theme(void);
extern void pxui_take_wheel(int on);
extern int  pxui_begin(void);
extern int  pxui_w(void);
extern int  pxui_h(void);
extern void pxui_present(void);
extern void pxui_end(void);
extern void pxui_poll(pxui_in_t *in);
extern int  pxui_wait(pxui_in_t *in);
extern void pxui_fill(prect_t r, uint32_t c);
extern void pxui_panel(prect_t r, uint32_t c);
extern void pxui_text_px(int x, int y, const char *s, int px, int bold, uint32_t fg, uint32_t bg, int maxw);
extern int  px_text_w(const char *s, int px, int bold);
extern int  px_text_h(int px, int bold);
extern int  pxui_button(prect_t r, const char *label, int primary, int enabled, const pxui_in_t *in);
extern int  pxui_toggle(prect_t r, const char *label, int *on, const pxui_in_t *in);
extern int  pxui_checkbox(prect_t r, const char *label, int *on, const pxui_in_t *in);
extern int  pxui_list(prect_t r, const char *const *items, int n, int *sel, int *top, int focused, const pxui_in_t *in);
extern int  pxui_textfield(prect_t r, char *buf, int cap, int *focus, const char *hint, const pxui_in_t *in);
extern void pxui_progress(prect_t r, int pct);
extern int  pxui_menu(int x, int y, const char *const *items, int n);
extern int  pxui_dialog(const char *title, const char *msg, const char *const *buttons, int n);
extern uint32_t *vga_wm_canvas(int *w, int *h);
extern int  chrome_take_close(void) __attribute__((weak));
extern void toast_info(const char *m);
extern void toast_success(const char *m);
extern void toast_warning(const char *m);
extern void toast_error(const char *m);
extern int  clip_set(const char *text, int len);
extern int  clip_get(char *out, int max);
extern int  clip_len(void);
extern void *kmalloc(size_t size);
extern void  kfree(void *p);
extern int   vfs_read(const char *name, char *buf, uint32_t bufsz);
extern int   vfs_write(const char *name, const char *data, uint32_t size);
extern int   vfs_exists(const char *name);
extern int   vfs_is_dir(const char *name);
extern int   vfs_delete(const char *name);
extern int   vfs_mkdir(const char *name);
extern void  vfs_list_dir(const char *dir, void (*cb)(const char*, int, uint32_t));
extern void  make_path(char *dst, const char *name);
extern uint32_t *image_decode_argb(const uint8_t *f, uint32_t n, int *w, int *h);
extern uint32_t boot_ms(void);
extern void  kpoll_sleep_ms(uint32_t ms);

extern int http_get(const char *url, http_resp_t *resp);
extern const char *http_strerror(int err);

/* ── the sandbox ─────────────────────────────────────────────────── */

/* Everything of this module's that belongs to ONE running program.
   v0.9.19: several Python programs can be open at once (one interpreter
   each, havendos_port.c swaps them at every task switch), so this is
   saved and restored with the interpreter's own state. */
typedef struct {
    char     root[48];           /* "APPS/<id>", or "" for no sandbox */
    int      net;
    pxui_in_t in;
    int      open;               /* a canvas has been begun */
    int      again;              /* draw the next frame without waiting */
    uint32_t last_frame;
    void    *gl;                 /* modhaven3d.c: its 3D, made at the first use */
    int      in3d;               /* between haven3d.begin() and end() */
} haven_ctx_t;
static haven_ctx_t g_hv;
#define g_root       g_hv.root
#define g_net        g_hv.net
#define g_in         g_hv.in
#define g_open       g_hv.open
#define g_again      g_hv.again
#define g_last_frame g_hv.last_frame
int  haven_ctx_size(void) { return (int)sizeof g_hv; }
void haven_ctx_save(void *to) { memcpy(to, &g_hv, sizeof g_hv); }
void haven_ctx_load(const void *from) { memcpy(&g_hv, from, sizeof g_hv); }

void **haven_gl_slot(int **in3d) { if (in3d) *in3d = &g_hv.in3d; return &g_hv.gl; }   /* modhaven3d.c */
int  haven_window_open(void) { return g_open; }

/* around every call that can switch tasks (havendos_port.c) */
extern void *py_park(void);
extern void  py_unpark(void *me);

void haven_sandbox(const char *root, int net)
{
    if (!root) root = "";
    strncpy(g_root, root, sizeof g_root - 1); g_root[sizeof g_root - 1] = 0;
    g_net = net;
}
const char *haven_sandbox_root(void) { return g_root; }

/* A name an app may use: letters, digits, . _ - and, for imports, one
   level of '/' (a package). Never "..", never a leading '/' or '.'. */
static int name_ok(const char *s, int slashes)
{
    if (!s || !*s || *s == '.' || *s == '/') return 0;
    if (strstr(s, "..")) return 0;
    int n = 0;
    for (const char *p = s; *p; p++, n++) {
        char c = *p;
        if (c == '/') { if (!slashes) return 0; continue; }
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-'))
            return 0;
    }
    return n < 40;
}

int haven_name_ok(const char *s, int slashes) { return name_ok(s, slashes); }   /* v0.9.20: shell/nativeapp.c */

/* For imports and the main file (havendos_port.c). 0: not allowed. */
int haven_resolve(char *full, const char *name)
{
    if (!g_root[0]) { make_path(full, name); return 1; }
    while (name[0] == '.' && name[1] == '/') name += 2;
    if (!name_ok(name, 1)) { full[0] = 0; return 0; }
    strcpy(full, g_root); strcat(full, "/"); strcat(full, name);
    return 1;
}

/* a data file's path; raises on a bad name */
static void data_path(char *full, mp_obj_t name_in)
{
    const char *name = mp_obj_str_get_str(name_in);
    if (!g_root[0]) { make_path(full, name); return; }
    if (!name_ok(name, 0)) mp_raise_ValueError(MP_ERROR_TEXT("file names: letters, digits, . _ - only"));
    strcpy(full, g_root); strcat(full, "/DATA/"); strcat(full, name);
}
static void data_dir(char *full)
{
    if (!g_root[0]) { full[0] = 0; return; }
    strcpy(full, g_root); strcat(full, "/DATA");
}

/* ── this frame's input ──────────────────────────────────────────── */

static void g_listing_reset(void);

/* a new run of the interpreter (havendos_port.c) */
extern void appptr_shape(int shape);     /* include/appptr.h */
void haven_reset(void) { appptr_shape(0); memset(&g_in, 0, sizeof g_in); g_in.key = -1; g_open = 0; g_again = 1; g_hv.gl = 0; g_hv.in3d = 0; g_listing_reset(); }

static int arg_int(size_t n, const mp_obj_t *a, size_t i, int def) { return i < n && a[i] != mp_const_none ? mp_obj_get_int(a[i]) : def; }
static uint32_t col(mp_obj_t o, uint32_t def) { return o == mp_const_none ? def : (uint32_t)mp_obj_get_int_truncated(o); }
static prect_t rect4(const mp_obj_t *a) { prect_t r = { mp_obj_get_int(a[0]), mp_obj_get_int(a[1]), mp_obj_get_int(a[2]), mp_obj_get_int(a[3]) }; return r; }
static void need_open(void) { if (!g_open) mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("call haven.frame() first")); }

/* frame(wait=True): begin this frame; False when the window was closed
   (or the app was not started from the desktop).
   wait=True: sleeps until a key, a click or the pointer moves -- for apps
   that only change when used. The first frame, and the one after any
   key or click, is drawn at once, so a change shows straight away.
   wait=False: about 60 frames a second, for games and animations. */
static mp_obj_t haven_frame(size_t n, const mp_obj_t *a)
{
    int wait = n > 0 ? mp_obj_is_true(a[0]) : 1;
    if (g_open) { pxui_end(); g_open = 0; }
    g_hv.in3d = 0;
    pxui_in_t in;
    void *me = py_park();
    if (wait && !g_again) pxui_wait(&in);
    else {
        if (!wait) {
            uint32_t el = boot_ms() - g_last_frame;
            if (el < 16) kpoll_sleep_ms(16 - el);
        }
        pxui_poll(&in);
    }
    py_unpark(me);
    g_in = in;
    if (!wait) g_last_frame = boot_ms();
    g_again = g_in.key >= 0 || g_in.pressed || g_in.released || g_in.wheel || g_in.right;
    if (g_in.key == 0x1B && chrome_take_close && chrome_take_close()) return mp_const_false;
    if (!pxui_begin()) return mp_const_false;
    g_open = 1;
    mp_handle_pending(true);
    return mp_const_true;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(haven_frame_obj, 0, 1, haven_frame);

static mp_obj_t haven_present(void) { need_open(); pxui_present(); return mp_const_none; }
static MP_DEFINE_CONST_FUN_OBJ_0(haven_present_obj, haven_present);

static mp_obj_t haven_size(void)
{
    mp_obj_t t[2] = { MP_OBJ_NEW_SMALL_INT(pxui_w()), MP_OBJ_NEW_SMALL_INT(pxui_h()) };
    return mp_obj_new_tuple(2, t);
}
static MP_DEFINE_CONST_FUN_OBJ_0(haven_size_obj, haven_size);

static mp_obj_t haven_key(void) { return MP_OBJ_NEW_SMALL_INT(g_in.key); }
static MP_DEFINE_CONST_FUN_OBJ_0(haven_key_obj, haven_key);

/* mouse() -> (x, y, down, pressed, released, inside, double, right, wheel) */
static mp_obj_t haven_mouse(void)
{
    mp_obj_t t[9] = {
        MP_OBJ_NEW_SMALL_INT(g_in.mx), MP_OBJ_NEW_SMALL_INT(g_in.my),
        mp_obj_new_bool(g_in.down), mp_obj_new_bool(g_in.pressed), mp_obj_new_bool(g_in.released),
        mp_obj_new_bool(g_in.in), mp_obj_new_bool(g_in.dbl), mp_obj_new_bool(g_in.right),
        MP_OBJ_NEW_SMALL_INT(g_in.wheel) };
    return mp_obj_new_tuple(9, t);
}
static MP_DEFINE_CONST_FUN_OBJ_0(haven_mouse_obj, haven_mouse);

static mp_obj_t haven_wheel(mp_obj_t on) { pxui_take_wheel(mp_obj_is_true(on)); return mp_const_none; }
static MP_DEFINE_CONST_FUN_OBJ_1(haven_wheel_obj, haven_wheel);

/* pointer("hidden") -- v0.9.20.2: what the mouse pointer is over the app's
   own content: "arrow", "hidden" (a game played with the keys), "text",
   "ew", "ns", "nwse", "nesw". Title bar, menus and dialogs keep the arrow. */
static mp_obj_t haven_pointer(mp_obj_t kind)
{
    static const char *const K[7] = { "arrow", "hidden", "text", "ew", "ns", "nwse", "nesw" };
    const char *k = mp_obj_str_get_str(kind);
    for (int i = 0; i < 7; i++) if (!strcmp(k, K[i])) { appptr_shape(i); return mp_const_none; }
    mp_raise_ValueError(MP_ERROR_TEXT("pointer: arrow, hidden, text, ew, ns, nwse or nesw"));
}
static MP_DEFINE_CONST_FUN_OBJ_1(haven_pointer_obj, haven_pointer);

static mp_obj_t haven_theme(void)
{
    const pxui_theme_t *t = pxui_theme();
    mp_obj_t d = mp_obj_new_dict(14);
    #define TC(k) mp_obj_dict_store(d, MP_OBJ_NEW_QSTR(MP_QSTR_##k), mp_obj_new_int_from_uint(t->k))
    TC(bg); TC(panel); TC(raised); TC(field); TC(text); TC(muted); TC(border);
    TC(accent); TC(on_accent); TC(sel); TC(sel_text); TC(danger);
    #undef TC
    mp_obj_dict_store(d, MP_OBJ_NEW_QSTR(MP_QSTR_size), MP_OBJ_NEW_SMALL_INT(t->px));
    mp_obj_dict_store(d, MP_OBJ_NEW_QSTR(MP_QSTR_radius), MP_OBJ_NEW_SMALL_INT(t->rad));
    return d;
}
static MP_DEFINE_CONST_FUN_OBJ_0(haven_theme_obj, haven_theme);

/* ── drawing ─────────────────────────────────────────────────────── */

static mp_obj_t haven_clear(size_t n, const mp_obj_t *a)
{
    need_open();
    prect_t r = { 0, 0, pxui_w(), pxui_h() };
    pxui_fill(r, col(n ? a[0] : mp_const_none, pxui_theme()->bg));
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(haven_clear_obj, 0, 1, haven_clear);

static mp_obj_t haven_fill(size_t n, const mp_obj_t *a)
{
    need_open();
    /* cut to the window here: the kernel's own fill walks through all of it,
       and fill(0, 0, 10 ** 9, 10 ** 9, c) stopped the whole computer */
    prect_t r = rect4(a);
    int w = pxui_w(), h = pxui_h();
    if (r.w <= 0 || r.h <= 0 || r.x >= w || r.y >= h) return mp_const_none;
    if (r.x < 0) { r.w += r.x; r.x = 0; }
    if (r.y < 0) { r.h += r.y; r.y = 0; }
    if (r.w > w - r.x) r.w = w - r.x;
    if (r.h > h - r.y) r.h = h - r.y;
    if (r.w > 0 && r.h > 0) pxui_fill(r, col(a[4], 0));
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(haven_fill_obj, 5, 5, haven_fill);

/* A rounded rectangle, its curved edge mixed with whatever is already
   drawn there (4x4 samples a pixel) -- so it sits cleanly on anything. */
static void round_rect(prect_t q, int r, uint32_t c)
{
    int cw, ch; uint32_t *cv = vga_wm_canvas(&cw, &ch);
    if (!cv || q.w <= 0 || q.h <= 0) return;
    if (r * 2 > q.w) r = q.w / 2;
    if (r * 2 > q.h) r = q.h / 2;
    if (r < 0) r = 0;
    c &= 0xFFFFFFu;
    for (int yy = q.y < 0 ? 0 : q.y; yy < q.y + q.h && yy < ch; yy++) {
        for (int xx = q.x < 0 ? 0 : q.x; xx < q.x + q.w && xx < cw; xx++) {
            int cx, cy;
            /* the middle of the corner, which can be below 0: a card scrolled off the top */
            cx = xx < q.x + r ? q.x + r : q.x + q.w - r - 1; cy = yy < q.y + r ? q.y + r : q.y + q.h - r - 1;
            uint32_t *d = &cv[yy * cw + xx];
            if ((xx >= q.x + r && xx < q.x + q.w - r) || (yy >= q.y + r && yy < q.y + q.h - r)) { *d = c; continue; }
            int in = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    int dx = (xx - cx) * 8 + sx * 2 - 3, dy = (yy - cy) * 8 + sy * 2 - 3;
                    if (dx * dx + dy * dy <= (r * 8 + 4) * (r * 8 + 4)) in++;
                }
            if (in == 16) { *d = c; continue; }
            if (!in) continue;
            uint32_t al = (uint32_t)in * 255u / 16u;
            uint32_t rb = ((c & 0xFF00FFu) * al + (*d & 0xFF00FFu) * (255 - al)) >> 8;
            uint32_t g  = ((c & 0x00FF00u) * al + (*d & 0x00FF00u) * (255 - al)) >> 8;
            *d = (rb & 0xFF00FFu) | (g & 0x00FF00u);
        }
    }
}

void haven_round(int x, int y, int w, int h, int r, uint32_t c) { prect_t q = { x, y, w, h }; round_rect(q, r, c); }   /* v0.9.20: shell/nativeapp.c */

/* panel(x, y, w, h, color=None, radius=None): a rounded box, the theme's
   panel colour and corner by default */
static mp_obj_t haven_panel(size_t n, const mp_obj_t *a)
{
    need_open();
    const pxui_theme_t *t = pxui_theme();
    int r = n > 5 && a[5] != mp_const_none ? mp_obj_get_int(a[5]) : t->rad;
    round_rect(rect4(a), r, col(n > 4 ? a[4] : mp_const_none, t->panel));
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(haven_panel_obj, 4, 6, haven_panel);

/* circle(cx, cy, r, color) */
static mp_obj_t haven_circle(size_t n, const mp_obj_t *a)
{
    need_open();
    int cx = mp_obj_get_int(a[0]), cy = mp_obj_get_int(a[1]), r = mp_obj_get_int(a[2]);
    prect_t q = { cx - r, cy - r, 2 * r, 2 * r };
    round_rect(q, r, col(a[3], 0));
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(haven_circle_obj, 4, 4, haven_circle);

/* text(x, y, s, color=None, bg=None, size=0, bold=False, maxw=0) */
static mp_obj_t haven_text(size_t n, const mp_obj_t *pos, mp_map_t *kw)
{
    enum { A_X, A_Y, A_S, A_COLOR, A_BG, A_SIZE, A_BOLD, A_MAXW };
    static const mp_arg_t allowed[] = {
        { MP_QSTR_x, MP_ARG_REQUIRED | MP_ARG_INT, {.u_int = 0} },
        { MP_QSTR_y, MP_ARG_REQUIRED | MP_ARG_INT, {.u_int = 0} },
        { MP_QSTR_s, MP_ARG_REQUIRED | MP_ARG_OBJ, {.u_obj = MP_OBJ_NULL} },
        { MP_QSTR_color, MP_ARG_OBJ, {.u_rom_obj = MP_ROM_NONE} },
        { MP_QSTR_bg, MP_ARG_OBJ, {.u_rom_obj = MP_ROM_NONE} },
        { MP_QSTR_size, MP_ARG_INT, {.u_int = 0} },
        { MP_QSTR_bold, MP_ARG_BOOL, {.u_bool = false} },
        { MP_QSTR_maxw, MP_ARG_INT, {.u_int = 0} },
    };
    mp_arg_val_t v[MP_ARRAY_SIZE(allowed)];
    mp_arg_parse_all(n, pos, kw, MP_ARRAY_SIZE(allowed), allowed, v);
    need_open();
    const pxui_theme_t *t = pxui_theme();
    mp_obj_t so = v[A_S].u_obj;
    if (!mp_obj_is_str(so)) so = mp_call_function_1(MP_OBJ_FROM_PTR(&mp_type_str), so);
    const char *s = mp_obj_str_get_str(so);
    int px = v[A_SIZE].u_int > 0 ? v[A_SIZE].u_int : t->px;
    if (px > 200) px = 200;
    int maxw = v[A_MAXW].u_int > 0 ? v[A_MAXW].u_int : pxui_w() - v[A_X].u_int;
    pxui_text_px(v[A_X].u_int, v[A_Y].u_int, s, px, v[A_BOLD].u_bool, col(v[A_COLOR].u_obj, t->text), col(v[A_BG].u_obj, t->bg), maxw);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_KW(haven_text_obj, 3, haven_text);

static mp_obj_t haven_text_w(size_t n, const mp_obj_t *a)
{
    int px = arg_int(n, a, 1, 0); if (px <= 0) px = pxui_theme()->px; if (px > 200) px = 200;
    return MP_OBJ_NEW_SMALL_INT(px_text_w(mp_obj_str_get_str(a[0]), px, n > 2 && mp_obj_is_true(a[2])));
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(haven_text_w_obj, 1, 3, haven_text_w);

static mp_obj_t haven_line_h(size_t n, const mp_obj_t *a)
{
    int px = arg_int(n, a, 0, 0); if (px <= 0) px = pxui_theme()->px; if (px > 200) px = 200;
    return MP_OBJ_NEW_SMALL_INT(px_text_h(px, 0));
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(haven_line_h_obj, 0, 1, haven_line_h);

/* image(x, y, w, h, pixels): pixels are w*h 32-bit 0xAARRGGBB values,
   little-endian (an array('I') or bytes); alpha 0 is see-through,
   anything else is blended. Clipped to the window. */
static mp_obj_t haven_image(size_t n, const mp_obj_t *a)
{
    need_open();
    prect_t r = rect4(a);
    mp_buffer_info_t bi; mp_get_buffer_raise(a[4], &bi, MP_BUFFER_READ);
    if (r.w <= 0 || r.h <= 0 || bi.len < (size_t)r.w * (size_t)r.h * 4) mp_raise_ValueError(MP_ERROR_TEXT("pixels: w*h*4 bytes"));
    int cw, ch; uint32_t *cv = vga_wm_canvas(&cw, &ch);
    if (!cv) return mp_const_none;
    const uint8_t *p = (const uint8_t *)bi.buf;
    for (int y = 0; y < r.h; y++) {
        int dy = r.y + y; if (dy < 0 || dy >= ch) continue;
        for (int x = 0; x < r.w; x++) {
            int dx = r.x + x; if (dx < 0 || dx >= cw) continue;
            const uint8_t *q = p + ((size_t)y * r.w + x) * 4;
            uint32_t al = q[3];
            uint32_t s = (uint32_t)q[0] | ((uint32_t)q[1] << 8) | ((uint32_t)q[2] << 16);
            uint32_t *d = &cv[dy * cw + dx];
            if (al == 255) *d = s;
            else if (al) {
                uint32_t rb = ((s & 0xFF00FFu) * al + (*d & 0xFF00FFu) * (255 - al)) >> 8;
                uint32_t g  = ((s & 0x00FF00u) * al + (*d & 0x00FF00u) * (255 - al)) >> 8;
                *d = (rb & 0xFF00FFu) | (g & 0x00FF00u);
            }
        }
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(haven_image_obj, 5, 5, haven_image);

/* load_image(name) -> (w, h, pixels) for haven.image(); PNG or BMP from
   the app's folder (its own icons and pictures). */
static mp_obj_t haven_load_image(mp_obj_t name_in)
{
    char full[80];
    if (!haven_resolve(full, mp_obj_str_get_str(name_in))) mp_raise_ValueError(MP_ERROR_TEXT("bad file name"));
    uint32_t cap = 2u * 1024 * 1024;
    uint8_t *f = (uint8_t *)kmalloc(cap);
    if (!f) mp_raise_OSError(MP_ENOMEM);
    int n = vfs_read(full, (char *)f, cap);
    if (n <= 0) { kfree(f); mp_raise_OSError(MP_ENOENT); }
    int w = 0, h = 0;
    uint32_t *px = image_decode_argb(f, (uint32_t)n, &w, &h);
    kfree(f);
    if (!px || w <= 0 || h <= 0 || w > 4096 || h > 4096) { if (px) kfree(px); mp_raise_ValueError(MP_ERROR_TEXT("not a PNG or BMP")); }
    mp_obj_t b = mp_obj_new_bytearray((size_t)w * h * 4, px);
    kfree(px);
    mp_obj_t t[3] = { MP_OBJ_NEW_SMALL_INT(w), MP_OBJ_NEW_SMALL_INT(h), b };
    return mp_obj_new_tuple(3, t);
}
static MP_DEFINE_CONST_FUN_OBJ_1(haven_load_image_obj, haven_load_image);

/* ── controls: each returns what changed this frame ──────────────── */

/* button(x, y, w, h, label, primary=False, enabled=True) -> clicked */
static mp_obj_t haven_button(size_t n, const mp_obj_t *a)
{
    need_open();
    return mp_obj_new_bool(pxui_button(rect4(a), mp_obj_str_get_str(a[4]), n > 5 && mp_obj_is_true(a[5]), n > 6 ? mp_obj_is_true(a[6]) : 1, &g_in));
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(haven_button_obj, 5, 7, haven_button);

/* toggle / checkbox (x, y, w, h, label, on) -> on, after this frame */
static mp_obj_t haven_toggle(size_t n, const mp_obj_t *a)
{
    need_open(); int on = mp_obj_is_true(a[5]);
    pxui_toggle(rect4(a), mp_obj_str_get_str(a[4]), &on, &g_in);
    return mp_obj_new_bool(on);
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(haven_toggle_obj, 6, 6, haven_toggle);
static mp_obj_t haven_checkbox(size_t n, const mp_obj_t *a)
{
    need_open(); int on = mp_obj_is_true(a[5]);
    pxui_checkbox(rect4(a), mp_obj_str_get_str(a[4]), &on, &g_in);
    return mp_obj_new_bool(on);
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(haven_checkbox_obj, 6, 6, haven_checkbox);

/* textfield(x, y, w, h, text, focused, hint="") -> (text, focused, entered)
   A click inside focuses it; keys edit it while focused. */
static mp_obj_t haven_textfield(size_t n, const mp_obj_t *a)
{
    need_open();
    char buf[256];
    size_t l; const char *s = mp_obj_str_get_data(a[4], &l);
    if (l > sizeof buf - 1) l = sizeof buf - 1;
    memcpy(buf, s, l); buf[l] = 0;
    int focus = mp_obj_is_true(a[5]);
    int entered = pxui_textfield(rect4(a), buf, sizeof buf, &focus, n > 6 ? mp_obj_str_get_str(a[6]) : "", &g_in);
    mp_obj_t t[3] = { mp_obj_new_str(buf, strlen(buf)), mp_obj_new_bool(focus), mp_obj_new_bool(entered) };
    return mp_obj_new_tuple(3, t);
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(haven_textfield_obj, 6, 7, haven_textfield);

/* listbox(x, y, w, h, items, sel, top, focused=True) -> (sel, top, opened) */
static mp_obj_t haven_listbox(size_t n, const mp_obj_t *a)
{
    need_open();
    size_t cnt; mp_obj_t *items; mp_obj_get_array(a[4], &cnt, &items);
    if (cnt > 4096) cnt = 4096;
    const char **v = cnt ? (const char **)m_new(const char *, cnt) : 0;
    for (size_t i = 0; i < cnt; i++) v[i] = mp_obj_str_get_str(items[i]);
    int sel = mp_obj_get_int(a[5]), top = mp_obj_get_int(a[6]);
    int opened = pxui_list(rect4(a), v, (int)cnt, &sel, &top, n > 7 ? mp_obj_is_true(a[7]) : 1, &g_in);
    if (v) m_del(const char *, v, cnt);
    mp_obj_t t[3] = { MP_OBJ_NEW_SMALL_INT(sel), MP_OBJ_NEW_SMALL_INT(top), mp_obj_new_bool(opened) };
    return mp_obj_new_tuple(3, t);
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(haven_listbox_obj, 7, 8, haven_listbox);

static mp_obj_t haven_progress(size_t n, const mp_obj_t *a)
{
    need_open(); pxui_progress(rect4(a), mp_obj_get_int(a[4])); return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(haven_progress_obj, 5, 5, haven_progress);

static int str_list(mp_obj_t o, const char **out, int max)
{
    size_t cnt; mp_obj_t *items; mp_obj_get_array(o, &cnt, &items);
    if ((int)cnt > max) cnt = (size_t)max;
    for (size_t i = 0; i < cnt; i++) out[i] = mp_obj_str_get_str(items[i]);
    return (int)cnt;
}

/* menu(x, y, items) -> index or -1 (waits for the choice) */
static mp_obj_t haven_menu(mp_obj_t x, mp_obj_t y, mp_obj_t items)
{
    const char *v[32]; int n = str_list(items, v, 32);
    int xx = mp_obj_get_int(x), yy = mp_obj_get_int(y);
    void *me = py_park();
    int r = pxui_menu(xx, yy, v, n);
    py_unpark(me);
    return MP_OBJ_NEW_SMALL_INT(r);
}
static MP_DEFINE_CONST_FUN_OBJ_3(haven_menu_obj, haven_menu);

/* dialog(title, message, buttons=["OK"]) -> index of the button */
static mp_obj_t haven_dialog(size_t n, const mp_obj_t *a)
{
    const char *v[8]; int k = 1; v[0] = "OK";
    if (n > 2) k = str_list(a[2], v, 8);
    const char *t = mp_obj_str_get_str(a[0]), *m = mp_obj_str_get_str(a[1]);
    void *me = py_park();
    int r = pxui_dialog(t, m, v, k);
    py_unpark(me);
    return MP_OBJ_NEW_SMALL_INT(r);
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(haven_dialog_obj, 2, 3, haven_dialog);

/* toast(message, kind="info"|"success"|"warning"|"error") */
static mp_obj_t haven_toast(size_t n, const mp_obj_t *a)
{
    const char *m = mp_obj_str_get_str(a[0]);
    const char *k = n > 1 ? mp_obj_str_get_str(a[1]) : "info";
    if (!strcmp(k, "success")) toast_success(m);
    else if (!strcmp(k, "warning")) toast_warning(m);
    else if (!strcmp(k, "error")) toast_error(m);
    else toast_info(m);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(haven_toast_obj, 1, 2, haven_toast);

/* ── the clipboard (the same one as every app) ───────────────────── */

static mp_obj_t haven_copy(mp_obj_t s)
{
    size_t l; const char *p = mp_obj_str_get_data(s, &l);
    clip_set(p, (int)l);
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(haven_copy_obj, haven_copy);

static mp_obj_t haven_paste(void)
{
    int n = clip_len();
    if (n <= 0) return mp_obj_new_str("", 0);
    char *b = m_new(char, n + 1);
    int got = clip_get(b, n + 1);
    mp_obj_t r = mp_obj_new_str(b, got > 0 ? (size_t)got : 0);
    m_del(char, b, n + 1);
    return r;
}
static MP_DEFINE_CONST_FUN_OBJ_0(haven_paste_obj, haven_paste);

/* ── files: the app's own DATA folder ────────────────────────────── */

static mp_obj_t haven_read(mp_obj_t name)
{
    char full[80]; data_path(full, name);
    if (!vfs_exists(full) || vfs_is_dir(full)) return mp_const_none;
    uint32_t cap = 64 * 1024;
    for (;;) {
        char *b = (char *)kmalloc(cap);
        if (!b) mp_raise_OSError(MP_ENOMEM);
        int n = vfs_read(full, b, cap);
        if (n < 0) { kfree(b); return mp_const_none; }
        if ((uint32_t)n < cap || cap >= 4u * 1024 * 1024) {
            mp_obj_t r = mp_obj_new_bytes((const byte *)b, (size_t)n);
            kfree(b); return r;
        }
        kfree(b); cap *= 4;
    }
}
static MP_DEFINE_CONST_FUN_OBJ_1(haven_read_obj, haven_read);

/* v0.9.21.6: the ransomware shield stopped this program (shell/defender.c) */
extern int hdef_prog_stopped(void) __attribute__((weak));
static void still_allowed(void)
{
    if (hdef_prog_stopped && hdef_prog_stopped()) mp_raise_msg(&mp_type_OSError, MP_ERROR_TEXT("HavenDefender stopped this program"));
}
static mp_obj_t haven_write(mp_obj_t name, mp_obj_t data)
{
    char full[80]; data_path(full, name);
    char dir[64]; data_dir(dir);
    if (dir[0] && !vfs_is_dir(dir)) vfs_mkdir(dir);
    mp_buffer_info_t bi; mp_get_buffer_raise(data, &bi, MP_BUFFER_READ);
    if (bi.len > 4u * 1024 * 1024) mp_raise_ValueError(MP_ERROR_TEXT("4 MB at most"));
    int ok = vfs_write(full, (const char *)bi.buf, (uint32_t)bi.len) == (int)bi.len;
    still_allowed();
    return mp_obj_new_bool(ok);
}
static MP_DEFINE_CONST_FUN_OBJ_2(haven_write_obj, haven_write);

static mp_obj_t haven_exists(mp_obj_t name) { char full[80]; data_path(full, name); return mp_obj_new_bool(vfs_exists(full)); }
static MP_DEFINE_CONST_FUN_OBJ_1(haven_exists_obj, haven_exists);

static mp_obj_t haven_remove(mp_obj_t name) { char full[80]; data_path(full, name); int ok = vfs_delete(full) == 0; still_allowed(); return mp_obj_new_bool(ok); }
static MP_DEFINE_CONST_FUN_OBJ_1(haven_remove_obj, haven_remove);

static mp_obj_t g_listing;
static void g_listing_reset(void) { g_listing = MP_OBJ_NULL; }
static void list_cb(const char *name, int is_dir, uint32_t size)
{
    (void)size;
    if (is_dir || !name || name[0] == '.') return;
    mp_obj_list_append(g_listing, mp_obj_new_str(name, strlen(name)));
}
static mp_obj_t haven_files(void)
{
    char dir[64]; data_dir(dir);
    /* kept in a local too: the GC scans the stack, not this static */
    volatile mp_obj_t lst = mp_obj_new_list(0, NULL);
    g_listing = lst;
    if (!dir[0] || vfs_is_dir(dir)) vfs_list_dir(dir, list_cb);
    g_listing = MP_OBJ_NULL;
    return lst;
}
static MP_DEFINE_CONST_FUN_OBJ_0(haven_files_obj, haven_files);

/* ── the network: get(url) -> bytes, if the app asked for it ─────── */

static mp_obj_t haven_get(mp_obj_t url_in)
{
    const char *url = mp_obj_str_get_str(url_in);
    if (g_root[0] && !g_net) mp_raise_msg(&mp_type_OSError, MP_ERROR_TEXT("this app did not ask for the network"));
    if (strncmp(url, "https://", 8) && strncmp(url, "http://", 7)) mp_raise_ValueError(MP_ERROR_TEXT("http:// or https:// only"));
    http_resp_t r; memset(&r, 0, sizeof r);
    r.body_max = 512 * 1024;
    r.body = (uint8_t *)kmalloc((uint32_t)r.body_max);
    if (!r.body) mp_raise_OSError(MP_ENOMEM);
    r.follow_redirect = 1;
    int rc = http_get(url, &r);
    if (rc < 0) { kfree(r.body); mp_raise_msg_varg(&mp_type_OSError, MP_ERROR_TEXT("%s"), http_strerror(rc)); }
    if (r.status < 200 || r.status >= 300) { kfree(r.body); mp_raise_msg_varg(&mp_type_OSError, MP_ERROR_TEXT("HTTP %d"), r.status); }
    mp_obj_t b = mp_obj_new_bytes(r.body, (size_t)(r.body_len > 0 ? r.body_len : 0));
    kfree(r.body);
    return b;
}
static MP_DEFINE_CONST_FUN_OBJ_1(haven_get_obj, haven_get);

/* ── the module ──────────────────────────────────────────────────── */

static const mp_rom_map_elem_t haven_globals_table[] = {
    { MP_ROM_QSTR(MP_QSTR___name__), MP_ROM_QSTR(MP_QSTR_haven) },
    { MP_ROM_QSTR(MP_QSTR_frame),      MP_ROM_PTR(&haven_frame_obj) },
    { MP_ROM_QSTR(MP_QSTR_present),    MP_ROM_PTR(&haven_present_obj) },
    { MP_ROM_QSTR(MP_QSTR_size),       MP_ROM_PTR(&haven_size_obj) },
    { MP_ROM_QSTR(MP_QSTR_key),        MP_ROM_PTR(&haven_key_obj) },
    { MP_ROM_QSTR(MP_QSTR_mouse),      MP_ROM_PTR(&haven_mouse_obj) },
    { MP_ROM_QSTR(MP_QSTR_wheel),      MP_ROM_PTR(&haven_wheel_obj) },
    { MP_ROM_QSTR(MP_QSTR_pointer),    MP_ROM_PTR(&haven_pointer_obj) },
    { MP_ROM_QSTR(MP_QSTR_theme),      MP_ROM_PTR(&haven_theme_obj) },
    { MP_ROM_QSTR(MP_QSTR_clear),      MP_ROM_PTR(&haven_clear_obj) },
    { MP_ROM_QSTR(MP_QSTR_fill),       MP_ROM_PTR(&haven_fill_obj) },
    { MP_ROM_QSTR(MP_QSTR_panel),      MP_ROM_PTR(&haven_panel_obj) },
    { MP_ROM_QSTR(MP_QSTR_circle),     MP_ROM_PTR(&haven_circle_obj) },
    { MP_ROM_QSTR(MP_QSTR_text),       MP_ROM_PTR(&haven_text_obj) },
    { MP_ROM_QSTR(MP_QSTR_text_w),     MP_ROM_PTR(&haven_text_w_obj) },
    { MP_ROM_QSTR(MP_QSTR_line_h),     MP_ROM_PTR(&haven_line_h_obj) },
    { MP_ROM_QSTR(MP_QSTR_image),      MP_ROM_PTR(&haven_image_obj) },
    { MP_ROM_QSTR(MP_QSTR_load_image), MP_ROM_PTR(&haven_load_image_obj) },
    { MP_ROM_QSTR(MP_QSTR_button),     MP_ROM_PTR(&haven_button_obj) },
    { MP_ROM_QSTR(MP_QSTR_toggle),     MP_ROM_PTR(&haven_toggle_obj) },
    { MP_ROM_QSTR(MP_QSTR_checkbox),   MP_ROM_PTR(&haven_checkbox_obj) },
    { MP_ROM_QSTR(MP_QSTR_textfield),  MP_ROM_PTR(&haven_textfield_obj) },
    { MP_ROM_QSTR(MP_QSTR_listbox),    MP_ROM_PTR(&haven_listbox_obj) },
    { MP_ROM_QSTR(MP_QSTR_progress),   MP_ROM_PTR(&haven_progress_obj) },
    { MP_ROM_QSTR(MP_QSTR_menu),       MP_ROM_PTR(&haven_menu_obj) },
    { MP_ROM_QSTR(MP_QSTR_dialog),     MP_ROM_PTR(&haven_dialog_obj) },
    { MP_ROM_QSTR(MP_QSTR_toast),      MP_ROM_PTR(&haven_toast_obj) },
    { MP_ROM_QSTR(MP_QSTR_copy),       MP_ROM_PTR(&haven_copy_obj) },
    { MP_ROM_QSTR(MP_QSTR_paste),      MP_ROM_PTR(&haven_paste_obj) },
    { MP_ROM_QSTR(MP_QSTR_read),       MP_ROM_PTR(&haven_read_obj) },
    { MP_ROM_QSTR(MP_QSTR_write),      MP_ROM_PTR(&haven_write_obj) },
    { MP_ROM_QSTR(MP_QSTR_exists),     MP_ROM_PTR(&haven_exists_obj) },
    { MP_ROM_QSTR(MP_QSTR_remove),     MP_ROM_PTR(&haven_remove_obj) },
    { MP_ROM_QSTR(MP_QSTR_files),      MP_ROM_PTR(&haven_files_obj) },
    { MP_ROM_QSTR(MP_QSTR_get),        MP_ROM_PTR(&haven_get_obj) },
    /* keys, as haven.key() gives them */
    { MP_ROM_QSTR(MP_QSTR_KEY_ESC),    MP_ROM_INT(0x1B) },
    { MP_ROM_QSTR(MP_QSTR_KEY_ENTER),  MP_ROM_INT('\n') },
    { MP_ROM_QSTR(MP_QSTR_KEY_BACKSPACE), MP_ROM_INT('\b') },
    { MP_ROM_QSTR(MP_QSTR_KEY_TAB),    MP_ROM_INT('\t') },
    { MP_ROM_QSTR(MP_QSTR_KEY_UP),     MP_ROM_INT(0x148) },
    { MP_ROM_QSTR(MP_QSTR_KEY_DOWN),   MP_ROM_INT(0x150) },
    { MP_ROM_QSTR(MP_QSTR_KEY_LEFT),   MP_ROM_INT(0x14B) },
    { MP_ROM_QSTR(MP_QSTR_KEY_RIGHT),  MP_ROM_INT(0x14D) },
    { MP_ROM_QSTR(MP_QSTR_KEY_HOME),   MP_ROM_INT(0x147) },
    { MP_ROM_QSTR(MP_QSTR_KEY_END),    MP_ROM_INT(0x14F) },
    { MP_ROM_QSTR(MP_QSTR_KEY_DELETE), MP_ROM_INT(0x153) },
};
static MP_DEFINE_CONST_DICT(haven_globals, haven_globals_table);

const mp_obj_module_t mp_module_haven = {
    .base = { &mp_type_module },
    .globals = (mp_obj_dict_t *)&haven_globals,
};
MP_REGISTER_MODULE(MP_QSTR_haven, mp_module_haven);

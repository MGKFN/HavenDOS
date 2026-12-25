/* ring3/pyhost.c -- MicroPython as a ring 3 program, for Python apps.

   The interpreter and the `haven` module (third_party/micropython) are the
   same source as the kernel's own copy, which the Python prompt and Haven
   Code use. Built a second time, for an app, with this file in the place of
   the kernel: every function they call there is here, made of the table of
   functions a native app gets (sdk/include/haven_abi.h) and the few calls of
   ring3/pywire.h. So a new haven.something() needs nothing here, unless it
   calls a kernel function that is new to it; then the link fails and says
   which.

   tools/make_pyhost.py builds it, the kernel carries it as bytes, and
   nativeapp_python() (shell/nativeapp.c) runs it once for each open app. */
#include <stddef.h>
#include <stdint.h>
#include "../sdk/include/haven_abi.h"
#include "../sdk/include/haven_gl.h"
#include "../include/pxui_types.h"
#include "../include/http_types.h"
#include "pywire.h"

extern size_t strlen(const char *s);
extern int    strncmp(const char *a, const char *b, size_t n);
extern char  *strncpy(char *d, const char *s, size_t n);
extern void  *memset(void *d, int c, size_t n);

/* third_party/micropython/port */
extern int  python_main(const char *path);
extern void python_set_output(void (*fn)(const char *s, int n));
extern void haven_sandbox(const char *root, int net);

static const haven_abi_t *S;

static intptr_t sys(uintptr_t nr, uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d)
{
    intptr_t r;
#ifdef __x86_64__
    __asm__ volatile("int $0x80" : "=a"(r) : "a"(nr), "D"(a), "S"(b), "d"(c), "c"(d) : "memory");
#else
    /* the arguments where a C function has them: gate() reads the stack */
    __asm__ volatile("pushl %5\n\tpushl %4\n\tpushl %3\n\tpushl %2\n\tcall 1f\n\tjmp 2f\n1:\tint $0x80\n\tret\n2:\taddl $16, %%esp"
                     : "=a"(r) : "0"(nr), "r"(a), "r"(b), "r"(c), "r"(d) : "memory", "cc");
#endif
    return r;
}
#define P(x) ((uintptr_t)(x))

/* ── the window ──────────────────────────────────────────────────── */

static uint32_t    *g_cv;                /* the window's pixels, as they were when last asked for */
static int32_t      g_w, g_h;
static int          g_asked, g_live, g_shut, g_wheel;
static pxui_theme_t g_theme;
static int          g_themed;

/* after anything that waits: the window can have another size now */
static void stale(void) { g_asked = 0; g_themed = 0; }
uint32_t *vga_wm_canvas(int *w, int *h)
{
    if (!g_asked) { g_cv = S->canvas(&g_w, &g_h); g_asked = 1; }
    if (w) *w = g_w;
    if (h) *h = g_h;
    return g_cv;
}
int  pxui_w(void) { vga_wm_canvas(0, 0); return g_w; }
int  pxui_h(void) { vga_wm_canvas(0, 0); return g_h; }

/* One call of the table does what haven.frame() does in four: it ends the
   last picture, waits, and begins the next. -1: at once. */
static int turn(pxui_in_t *in, int32_t wait)
{
    haven_input_t i;
    g_live = S->frame(&i, wait);
    g_shut = !g_live && i.key == 27;
    stale();
    memset(in, 0, sizeof *in);
    in->key = i.key; in->mx = i.mx; in->my = i.my; in->in = i.inside;
    in->down = i.down; in->pressed = i.pressed; in->released = i.released;
    in->dbl = i.dbl; in->right = i.right; in->wheel = i.wheel;
    return g_live;
}
int  pxui_wait(pxui_in_t *in) { return turn(in, 1); }
void pxui_poll(pxui_in_t *in) { turn(in, -1); }
int  pxui_begin(void)         { return g_live; }
void pxui_end(void)           { }
void pxui_present(void)       { S->present(); }
int  chrome_take_close(void)  { int r = g_shut; g_shut = 0; return r; }
void pxui_take_wheel(int on)  { if (on != g_wheel) sys(PYW_WHEEL, (uintptr_t)(g_wheel = on), 0, 0, 0); }
void appptr_shape(int shape)  { S->pointer(shape); }

const pxui_theme_t *pxui_theme(void)
{
    if (!g_themed) {
        haven_theme_t t;
        S->theme(&t);
        g_theme.bg = t.bg; g_theme.panel = t.panel; g_theme.raised = t.raised; g_theme.field = t.field; g_theme.text = t.text; g_theme.muted = t.muted;
        g_theme.border = t.border; g_theme.accent = t.accent; g_theme.on_accent = t.on_accent; g_theme.sel = t.sel; g_theme.sel_text = t.sel_text; g_theme.danger = t.danger;
        g_theme.px = t.size; g_theme.rad = t.radius;
        g_themed = 1;
    }
    return &g_theme;
}

/* ── drawing and controls ────────────────────────────────────────── */

/* here, without the kernel: a game fills hundreds of these a picture */
void pxui_fill(prect_t r, uint32_t c)
{
    int w, h;
    uint32_t *cv = vga_wm_canvas(&w, &h);
    if (!cv || r.w <= 0 || r.h <= 0 || r.x >= w || r.y >= h) return;
    int x1 = r.w > w - r.x ? w : r.x + r.w, y1 = r.h > h - r.y ? h : r.y + r.h, x0 = r.x < 0 ? 0 : r.x;
    for (int y = r.y < 0 ? 0 : r.y; y < y1; y++) {
        uint32_t *d = cv + (size_t)y * (size_t)w;
        for (int x = x0; x < x1; x++) d[x] = c & 0xFFFFFFu;
    }
}
void pxui_text_px(int x, int y, const char *s, int px, int bold, uint32_t fg, uint32_t bg, int maxw) { if (maxw > 0) S->text(x, y, s, px, bold, fg, bg, maxw); }
/* the table takes 1023 characters at a time */
int  px_text_w(const char *s, int px, int bold)
{
    size_t n = strlen(s);
    int w = 0;
    while (n > 1000) {
        char b[1001];
        size_t k = 1000;
        while (k > 996 && ((unsigned char)s[k] & 0xC0) == 0x80) k--;      /* not in the middle of a character */
        strncpy(b, s, k); b[k] = 0;
        w += S->text_w(b, px, bold);
        s += k; n -= k;
    }
    return w + S->text_w(s, px, bold);
}
int  px_text_h(int px, int bold) { (void)bold; return S->text_h(px); }
int  pxui_button(prect_t r, const char *l, int primary, int enabled, const pxui_in_t *in) { (void)in; return S->button(r.x, r.y, r.w, r.h, l, primary, enabled); }
int  pxui_toggle(prect_t r, const char *l, int *on, const pxui_in_t *in)   { (void)in; return S->toggle(r.x, r.y, r.w, r.h, l, (int32_t *)on); }
int  pxui_checkbox(prect_t r, const char *l, int *on, const pxui_in_t *in) { (void)in; return S->checkbox(r.x, r.y, r.w, r.h, l, (int32_t *)on); }
int  pxui_list(prect_t r, const char *const *items, int n, int *sel, int *top, int focused, const pxui_in_t *in) { (void)in; return S->list(r.x, r.y, r.w, r.h, items, n, (int32_t *)sel, (int32_t *)top, focused); }
int  pxui_textfield(prect_t r, char *buf, int cap, int *focus, const char *hint, const pxui_in_t *in) { (void)in; return S->textfield(r.x, r.y, r.w, r.h, buf, cap, (int32_t *)focus, hint); }
void pxui_progress(prect_t r, int pct) { S->progress(r.x, r.y, r.w, r.h, pct); }
int  pxui_menu(int x, int y, const char *const *items, int n) { int r = S->menu(x, y, items, n); stale(); return r; }
int  pxui_dialog(const char *title, const char *msg, const char *const *buttons, int n) { int r = S->dialog(title, msg, buttons, n); stale(); return r; }
void toast_info(const char *m)    { S->toast(m, 0); }
void toast_success(const char *m) { S->toast(m, 1); }
void toast_warning(const char *m) { S->toast(m, 2); }
void toast_error(const char *m)   { S->toast(m, 3); }
const haven_gl_t *gl3d_table(void)
{
    static const haven_gl_t *t;
    if (!t) t = (const haven_gl_t *)S->gl(HV_GL_VERSION);
    return t;
}

/* ── the clipboard ───────────────────────────────────────────────── */

int clip_set(const char *s, int n) { return S->copy(s, n); }
int clip_get(char *b, int cap)     { return S->paste(b, cap); }
int clip_len(void)                               /* the table has no way to ask: read it */
{
    int cap = 4096, n;
    for (;;) {
        char *b = (char *)S->mem_alloc((uint32_t)cap);
        if (!b) return 0;
        n = S->paste(b, cap);
        S->mem_free(b);
        if (n < cap - 1 || cap >= (1 << 22)) return n;
        cap *= 4;
    }
}

/* ── memory: big blocks only (the heap, files, pictures) ─────────── */

void *kmalloc(size_t n) { return n && n <= 0x40000000u ? S->mem_alloc((uint32_t)n) : 0; }
void  kfree(void *p)    { if (p) S->mem_free(p); }

/* ── time ────────────────────────────────────────────────────────── */

uint32_t boot_ms(void)              { return S->ms(); }
void     kpoll_sleep_ms(uint32_t n) { S->sleep(n); stale(); }
void rtc_get_time(uint8_t *h, uint8_t *m, uint8_t *s)  { haven_date_t d; S->date(&d); *h = (uint8_t)d.hour; *m = (uint8_t)d.minute; *s = (uint8_t)d.second; }
void rtc_get_date(uint8_t *d, uint8_t *m, uint16_t *y) { haven_date_t t; S->date(&t); *d = (uint8_t)t.day; *m = (uint8_t)t.month; *y = (uint16_t)t.year; }

/* ── files ───────────────────────────────────────────────────────── */

/* The app's folder is called "." here: the module puts "./" in front of
   each name (haven_sandbox), and which folder it is only the kernel knows. */
static const char *own(const char *p) { return p[0] == '.' && p[1] == '/' ? p + 2 : p[0] == '.' && !p[1] ? "" : p; }
static const char *data(const char *p) { p = own(p); return !strncmp(p, "DATA/", 5) ? p + 5 : 0; }
int  vfs_exists(const char *p) { return sys(PYW_STAT, P(own(p)), 0, 0, 0) > 0; }
int  vfs_is_dir(const char *p) { return sys(PYW_STAT, P(own(p)), 0, 0, 0) == 2; }
int  vfs_read(const char *p, char *b, uint32_t cap) { return (int)sys(PYW_READ, P(own(p)), P(b), cap, 0); }
int  vfs_write(const char *p, const char *b, uint32_t n) { const char *d = data(p); return d ? S->file_write(d, b, n) : -1; }
int  vfs_delete(const char *p) { const char *d = data(p); return d ? S->file_remove(d) : -1; }
int  vfs_mkdir(const char *p)  { (void)p; return 0; }        /* file_write() makes DATA */
void vfs_list_dir(const char *p, void (*cb)(const char *, int, uint32_t))
{
    char n[128];
    (void)p;                                                 /* only DATA is ever asked for */
    for (int32_t i = 0; S->file_list(i, n, sizeof n); i++) cb(n, 0, 0);
}
void make_path(char *d, const char *s) { strncpy(d, s, 79); d[79] = 0; }      /* never: there is always a sandbox */

/* ── the internet ────────────────────────────────────────────────── */

static pyw_http_t g_http;
int http_get(const char *url, http_resp_t *r)
{
    memset(&g_http, 0, sizeof g_http);
    if (sys(PYW_HTTP, P(url), P(r->body), (uintptr_t)r->body_max, P(&g_http)) < 0) return -1;
    r->status = g_http.status; r->body_len = g_http.len;
    return g_http.rc;
}
const char *http_strerror(int e) { (void)e; return g_http.why[0] ? g_http.why : "the internet did not answer"; }

/* ── a console it does not have ──────────────────────────────────── */

static void out(const char *s, int n) { sys(PYW_OUT, P(s), (uintptr_t)n, 0, 0); }
void vga_putchar(char c) { out(&c, 1); }
void vga_flush(void)     { }
int  keyboard_take_ctrl_c(void) { return 0; }                /* the window's X stops an app that hangs */
int  keyboard_waitchar(void)                                 /* input() */
{
    pxui_in_t in;
    while (turn(&in, 1)) if (in.key >= 0) return in.key;
    g_shut = 1;
    return 27;
}

/* ── the way in ──────────────────────────────────────────────────── */

const struct { char magic[8]; uint32_t bytes; } g_stack __attribute__((used)) = { { 'H', 'V', 'S', 'T', 'A', 'C', 'K', ':' }, 128 * 1024 };

int32_t __attribute__((used, visibility("default"))) hv_start(const haven_abi_t *abi)
{
    pyw_start_t s;
    S = abi;
    __asm__ volatile("" : : "r"(&g_stack));               /* keeps it in the file */
    if (sys(PYW_START, P(&s), 0, 0, 0) < 0) return -1;
    haven_sandbox(".", s.net);
    python_set_output(out);
    int rc = python_main(s.main);
    S->exit(rc);
}

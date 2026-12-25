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

#include "host.inc"

/* ── the window ──────────────────────────────────────────────────── */

static int g_live, g_shut, g_wheel;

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

/* HavenDOS <-> MicroPython glue. Everything MicroPython needs from the
   machine comes through here: the console, the keyboard, the clock, the
   files and the heap. The kernel side calls python_main(). */
#include <stdint.h>
#include <string.h>

#include "py/builtin.h"
#include "py/compile.h"
#include "py/runtime.h"
#include "py/repl.h"
#include "py/gc.h"
#include "py/lexer.h"
#include "py/mperrno.h"
#include "py/stackctrl.h"
#include "py/mphal.h"
#include "shared/runtime/pyexec.h"
#include "shared/runtime/gchelper.h"

/* the kernel */
extern void  vga_putchar(char c);
extern void  vga_flush(void);
extern int   keyboard_getchar(void);
extern int   keyboard_waitchar(void);
extern int   keyboard_take_ctrl_c(void);
extern void *kmalloc(uint32_t size);
extern void  kfree(void *p);
extern int   vfs_read(const char *name, char *buf, uint32_t bufsz);
extern int   vfs_exists(const char *name);
extern int   vfs_is_dir(const char *name);
extern uint32_t boot_ms(void);
extern void  kpoll_sleep_ms(uint32_t ms);
extern void  make_path(char *dst, const char *name);

const char havendos_help_text[] =
    "MicroPython on HavenDOS\n"
    "\n"
    "  print(2 + 2)        prints 4\n"
    "  import math         math.sqrt(2), math.pi ...\n"
    "  import random       random.randint(1, 6)\n"
    "  import time         time.sleep(1), time.ticks_ms()\n"
    "  input('name? ')     reads a line\n"
    "  import mymodule     runs mymodule.py from this folder\n"
    "\n"
    "Ctrl+C stops a running program. Ctrl+D (on an empty line) leaves.\n"
    "Run a file from the shell with:  python file.py\n"
    "Not here (yet): open() and files from Python, threads, sockets.\n";

/* ── the console ───────────────────────────────────────────────── */

/* v0.9.13: Haven Code runs a file with its output in a panel of its own:
   it hands in where the text goes. Raw bytes, escape sequences included. */
static void (*g_out_hook)(const char *s, int n);
/* v0.9.19: for the NEXT python_main() -- the one running now (another
   window's) keeps its own until it ends */
static void (*g_next_hook)(const char *s, int n);
void python_set_output(void (*fn)(const char *s, int n)) { g_next_hook = fn; }
/* v0.9.19.5: the prompt in a pixel window (shell/pxcon.c) reads its own
   keys: it has a pointer, a wheel and a paste besides. Only the one
   prompt window sets it, and only a program with an output hook asks. */
static int (*g_key_hook)(void);
void python_set_keys(int (*fn)(void)) { g_key_hook = fn; }

/* ── v0.9.19: several Python programs at once ─────────────────────
   MicroPython keeps all its state in one global, mp_state_ctx, and a
   program can only be switched out (another task run) at a task switch:
   keyboard_getchar() and kpoll_sleep_ms() (include/task.h). Each running
   program is an instance: its own heap, and a copy of mp_state_ctx and of
   the port's and the haven module's state. py_park() saves them before a
   call that may switch; py_unpark() puts them back after, if another
   program ran in between. Everything else of MicroPython's that is static
   belongs to the REPL (readline, pyexec's mode), and only one Python
   prompt window is ever open. */
#define PY_MAX 4
extern int  haven_ctx_size(void);
extern void haven_ctx_save(void *to);
extern void haven_ctx_load(const void *from);
typedef struct {
    mp_state_ctx_t st;
    void (*out)(const char *s, int n);
    void *heap;
    int   used;
    char  hv[512];
} pyinst_t;
static pyinst_t *g_inst[PY_MAX];
static pyinst_t *g_cur;          /* whose state mp_state_ctx holds */

void *py_park(void)
{
    pyinst_t *me = g_cur;
    if (!me) return 0;
    memcpy(&me->st, &mp_state_ctx, sizeof mp_state_ctx);
    me->out = g_out_hook;
    haven_ctx_save(me->hv);
    return me;
}
void py_unpark(void *p)
{
    pyinst_t *me = (pyinst_t *)p;
    if (!me || g_cur == me) return;
    /* another program ran meanwhile (and parked itself before it let
       this one run): this one's state back in place */
    memcpy(&mp_state_ctx, &me->st, sizeof mp_state_ctx);
    g_out_hook = me->out;
    haven_ctx_load(me->hv);
    g_cur = me;
}

mp_uint_t mp_hal_stdout_tx_strn(const char *str, size_t len) {
    mp_uint_t total = len;
    if (g_out_hook) { g_out_hook(str, (int)len); return total; }
    while (len--) {
        char c = *str++;
        if (c == '\r') continue;          /* the console's newline is \n alone */
        if (c == 27) {                    /* readline's cursor moves: ESC [ n D, ESC [ K ... */
            /* handled by the console as plain motion: \b for left, spaces for erase */
            if (len >= 2 && str[0] == '[') {
                int n = 0; size_t i = 1;
                while (i < len && str[i] >= '0' && str[i] <= '9') { n = n * 10 + (str[i] - '0'); i++; }
                if (i < len) {
                    char f = str[i];
                    if (f == 'D') { if (!n) n = 1; while (n--) vga_putchar('\b'); }
                    else if (f == 'C') { /* right: readline re-prints the chars instead when it can */ }
                    else if (f == 'K') { extern void vga_clear_to_eol(void) __attribute__((weak));
                                         if (vga_clear_to_eol) vga_clear_to_eol(); }
                    str += i + 1; len -= i + 1;
                    continue;
                }
            }
            continue;
        }
        vga_putchar(c);
    }
    return total;
}

/* Keys come back as the terminal codes readline understands */
static char pend[4];
static int npend;

int mp_hal_stdin_rx_chr(void) {
    if (npend) { int c = (unsigned char)pend[0]; memmove(pend, pend + 1, --npend); return c; }
    if (!g_out_hook) vga_flush();
    for (;;) {
        void *me = py_park();
        int c = g_key_hook && me && ((pyinst_t *)me)->out ? g_key_hook() : keyboard_waitchar();
        py_unpark(me);
        const char *seq = 0;
        switch (c) {
            case '\n':   return '\r';
            case 0x148:  seq = "[A"; break;   /* up    -- history */
            case 0x150:  seq = "[B"; break;   /* down */
            case 0x14D:  seq = "[C"; break;   /* right */
            case 0x14B:  seq = "[D"; break;   /* left */
            case 0x147:  seq = "[H"; break;   /* home */
            case 0x14F:  seq = "[F"; break;   /* end */
            case 0x153:  seq = "[3~"; break;  /* delete */
            default: break;
        }
        /* The window's X arrives as ESC with a close request behind it
           (shell/chrome.c). Leave the prompt: Ctrl+C drops the line
           being typed, then Ctrl+D on the empty line leaves. */
        if (c == 27) {
            extern int chrome_take_close(void) __attribute__((weak));
            if (chrome_take_close && chrome_take_close()) { pend[0] = 4; npend = 1; return 3; }
        }
        if (seq) { npend = (int)strlen(seq); memcpy(pend, seq, (size_t)npend); return 27; }
        if (c == '\b') return 8;
        if (c >= 0 && c < 0x100) return c;
        /* any other extended key: ignored */
    }
}

/* Ctrl+C while a program runs: checked every couple of thousand
   bytecodes, without taking any other key out of the queue */
static uint64_t last_poll;
static inline uint64_t tsc(void) { uint32_t lo, hi; __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi)); return ((uint64_t)hi << 32) | lo; }
void havendos_poll(void) {
    uint64_t now = tsc();
    if (now - last_poll < 20000000ull) return;   /* ~10 ms on the HP: the keyboard, not every loop */
    last_poll = now;
    if (keyboard_take_ctrl_c()) mp_sched_keyboard_interrupt();
}

/* ── the clock ─────────────────────────────────────────────────── */

mp_uint_t mp_hal_ticks_ms(void) { return (mp_uint_t)boot_ms(); }
mp_uint_t mp_hal_ticks_us(void) { return (mp_uint_t)boot_ms() * 1000u; }
mp_uint_t mp_hal_ticks_cpu(void) { uint32_t lo, hi; __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi)); return lo; }
void mp_hal_delay_ms(mp_uint_t ms) {
    uint32_t end = mp_hal_ticks_ms() + ms;
    while ((int32_t)(end - mp_hal_ticks_ms()) > 0) {
        mp_handle_pending(true);
        uint32_t left = end - mp_hal_ticks_ms();
        void *me = py_park();
        kpoll_sleep_ms(left > 10 ? 10 : (left ? left : 1));
        py_unpark(me);
    }
}
void mp_hal_delay_us(mp_uint_t us) { mp_hal_delay_ms((us + 999) / 1000); }
uint64_t mp_hal_time_ns(void) {
    extern void rtc_get_time(uint8_t *h, uint8_t *m, uint8_t *s);
    extern void rtc_get_date(uint8_t *d, uint8_t *mo, uint16_t *y);
    uint8_t h, mi, s, d, mo; uint16_t y;
    rtc_get_time(&h, &mi, &s); rtc_get_date(&d, &mo, &y);
    /* days since 1970 */
    static const uint16_t cum[12] = {0,31,59,90,120,151,181,212,243,273,304,334};
    uint32_t days = (uint32_t)(y - 1970) * 365u + (uint32_t)((y - 1969) / 4);
    if (mo >= 1 && mo <= 12) days += cum[mo - 1];
    if (mo > 2 && (y % 4) == 0) days++;
    days += (uint32_t)(d ? d - 1 : 0);
    uint64_t secs = (uint64_t)days * 86400u + h * 3600u + mi * 60u + s;
    return secs * 1000000000ull;
}
uint32_t havendos_random_seed(void) { uint32_t lo, hi; __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi)); return lo ^ hi ^ boot_ms(); }

/* ── files: import and `python file.py` ───────────────────────── */

static char *read_whole(const char *path, uint32_t *len) {
    uint32_t cap = 64 * 1024;
    for (;;) {
        char *buf = (char *)kmalloc(cap + 1);
        if (!buf) return 0;
        int n = vfs_read(path, buf, cap);
        if (n < 0) { kfree(buf); return 0; }
        if ((uint32_t)n < cap || cap >= 4u * 1024 * 1024) { buf[n] = 0; *len = (uint32_t)n; return buf; }
        kfree(buf); cap *= 4;
    }
}

/* v0.9.19: an installed app's imports come from its own folder only
   (modhaven.c, the sandbox) */
extern int  haven_resolve(char *full, const char *name);
extern void haven_reset(void);
extern void haven3d_free(void);     /* modhaven3d.c */

mp_import_stat_t mp_import_stat(const char *path) {
    char full[200];
    if (!haven_resolve(full, path)) return MP_IMPORT_STAT_NO_EXIST;
    if (vfs_is_dir(full)) return MP_IMPORT_STAT_DIR;
    if (vfs_exists(full)) return MP_IMPORT_STAT_FILE;
    return MP_IMPORT_STAT_NO_EXIST;
}

mp_lexer_t *mp_lexer_new_from_file(qstr filename) {
    char full[200];
    if (!haven_resolve(full, qstr_str(filename))) mp_raise_OSError(MP_ENOENT);
    uint32_t n = 0;
    char *src = read_whole(full, &n);
    if (!src) mp_raise_OSError(MP_ENOENT);
    /* the lexer keeps the buffer: copy it onto the GC heap so it is freed with it */
    char *gcsrc = m_new(char, n + 1);
    memcpy(gcsrc, src, n + 1);
    kfree(src);
    return mp_lexer_new_from_str_len(filename, gcsrc, n, n + 1);
}

/* ── the heap and the GC ───────────────────────────────────────── */

void gc_collect(void) {
    gc_collect_start();
    gc_helper_collect_regs_and_stack();
    gc_collect_end();
}

void nlr_jump_fail(void *val) {
    (void)val;
    mp_hal_stdout_tx_strn("python: fatal error (nlr)\n", 26);
    for (;;) { __asm__ volatile("hlt"); }
}

void NORETURN __fatal_error(const char *msg) {
    mp_hal_stdout_tx_strn(msg, strlen(msg));
    for (;;) { __asm__ volatile("hlt"); }
}

#ifndef NDEBUG
void MP_WEAK __assert_func(const char *file, int line, const char *func, const char *expr) {
    (void)file; (void)line; (void)func; (void)expr;
    __fatal_error("python: assertion failed\n");
}
#endif

/* ── the entry point ──────────────────────────────────────────── */

/* path: a .py file to run, or 0 for the REPL. Returns 0 on success. */
/* v0.9.21.6: HavenDefender (shell/defender.c) looks at the program first and
   watches what it does to files. Not there in ring 3, where the app has a
   folder of its own. */
extern int  hdef_open_ok(const char *path) __attribute__((weak));
extern void hdef_prog_begin(const char *path) __attribute__((weak)), hdef_prog_end(void) __attribute__((weak));
/* it may ask the person, and another window can run Python meanwhile */
static int open_ok(const char *full)
{
    if (!hdef_open_ok) return 1;
    void *me = py_park();
    int ok = hdef_open_ok(full);
    py_unpark(me);
    return ok;
}
int python_main(const char *path) {
    int stack_dummy;
    int rc = 0;
    /* v0.9.19: an instance of its own (see py_park above). Whatever
       program ran last parked its state, so mp_state_ctx is free. */
    if (haven_ctx_size() > (int)sizeof g_inst[0]->hv) { mp_hal_stdout_tx_str("python: haven state too big\n"); return -1; }
    pyinst_t *me = 0;
    for (int i = 0; i < PY_MAX && !me; i++) {
        if (!g_inst[i]) { g_inst[i] = (pyinst_t *)kmalloc(sizeof(pyinst_t)); if (g_inst[i]) memset(g_inst[i], 0, sizeof(pyinst_t)); }
        if (g_inst[i] && !g_inst[i]->used) me = g_inst[i];
    }
    if (!me) { mp_hal_stdout_tx_str("Four Python programs are open already: close one first.\n"); return -1; }
    if (!me->heap) me->heap = kmalloc(MICROPY_HEAP_SIZE);
    if (!me->heap) { mp_hal_stdout_tx_str("python: not enough memory\n"); return -1; }
    me->used = 1;
    g_cur = me;
    g_out_hook = g_next_hook; g_next_hook = 0;
    mp_stack_set_top(&stack_dummy);
    mp_stack_set_limit(40 * 1024);   /* of the 96 KB a task has */
    gc_init(me->heap, (char *)me->heap + MICROPY_HEAP_SIZE);
    mp_init();
    haven_reset();
    npend = 0;
    if (path) {
        char full[200];
        if (!haven_resolve(full, path) || !vfs_exists(full)) {
            mp_printf(&mp_plat_print, "python: no such file: %s\n", path);
            rc = -1;
        } else if (!open_ok(full)) {
            mp_printf(&mp_plat_print, "python: HavenDefender did not open %s\n", path);
            rc = -1;
        } else {
            if (hdef_prog_begin) hdef_prog_begin(full);
            int r = pyexec_file(path);
            if (hdef_prog_end) hdef_prog_end();
            rc = (r & PYEXEC_FORCED_EXIT) ? 0 : (r ? 0 : -1);
        }
    } else {
        for (;;) {
            if (pyexec_mode_kind == PYEXEC_MODE_RAW_REPL) {
                if (pyexec_raw_repl() != 0) break;
            } else {
                if (pyexec_friendly_repl() != 0) break;
            }
        }
    }
    if (!path) mp_hal_stdout_tx_strn("\n", 1);   /* Ctrl+D leaves the cursor after ">>> " */
    haven3d_free();
    gc_sweep_all();
    mp_deinit();
    vga_flush();
    me->used = 0;
    g_cur = 0;
    g_out_hook = 0;
    return rc;
}

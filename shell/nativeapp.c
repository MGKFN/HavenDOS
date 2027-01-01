/* shell/nativeapp.c -- v0.9.20: run an app loaded from a file.

   kernel/apploader.c puts it in memory; this file is everything it can
   ask for: the table of sdk/include/haven_abi.h, filled in once and the
   same for every app. What belongs to ONE running app is in inst_t,
   found by the task it runs on, so several can be open.

   An app has its own stack (the size its header asks for): a task's is
   96 KB, and programs written for a PC expect more. The task switch
   saves whatever stack pointer it finds, so nothing else changes.

   IN RING 3 (shell/appgate.inc) an app has memory of its own and cannot
   reach the kernel; in ring 0 it is one more part of the kernel. The same
   file runs either way. Which one: use_ring3().

   Leaving happens three ways, and all three must give the memory back:
     - the entry point returns, or the app calls exit(): straight here. In
       ring 3 also when the CPU stopped it, or its X was clicked while it
       hung
     - it crashes: appguard goes back to app_run_inline(), over our
       heads. The instance stays in the table with a task id that is no
       longer running it; sweep() frees it at the next chance
     - its task is stopped from the Task Manager: the same */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/klog.h"
#include "../include/pxui.h"
#include "../include/wm.h"
#include "../include/task.h"
#include "../include/sound.h"
#include "../include/clipboard.h"
#include "../include/http.h"
#include "../include/bgjob.h"
#include "../include/keys.h"
#include "../include/apploader.h"
#include "../include/appptr.h"
#include "../include/gl3d.h"
#include "../include/filepick.h"
#include "../include/userland.h"
#include "../include/ring3app.h"
extern int  ring3apps_arg(const ring3app_t *a);
extern void ring3apps_wrote(const ring3app_t *a);
extern int  ring3apps_open(const ring3app_t *a, char *path, int32_t *hex);
extern void pxui_hover_none(void);
#include "../sdk/include/haven_abi.h"

extern void *kmalloc(size_t size);
extern void  kfree(void *p);
extern void *pmm_alloc_contig(uint32_t n);
extern void  pmm_free_contig(void *p, uint32_t n);
extern int   vfs_read(const char *name, char *buf, uint32_t bufsz);
extern int   vfs_write(const char *name, const char *data, uint32_t size);
extern int   vfs_exists(const char *name);
extern int   vfs_is_dir(const char *name);
extern int   vfs_delete(const char *name);
extern int   vfs_mkdir(const char *name);
extern int   vfs_file_size(const char *name);
extern void  vfs_list_dir(const char *dir, void (*cb)(const char*, int, uint32_t));
extern uint32_t *vga_wm_canvas(int *w, int *h);
extern void  vga_wm_title(int slot, const char *title);
extern int   vga_phys_cols(void), vga_phys_rows(void);
extern void  vga_cell_px(int *w, int *h);
extern int   chrome_take_close(void) __attribute__((weak));
extern void  keyboard_inject(int c);
extern int   keyboard_getchar(void);
extern int   kbd_raw_start(void);
extern void  kbd_raw_stop(void);
extern int   kbd_raw_get(int *code, int *down);
extern void  mouse_take_motion(int *dx, int *dy);
extern uint32_t boot_ms(void);
extern uint32_t pmm_low_free_blocks(void);
extern void  kpoll_sleep_ms(uint32_t ms);
extern uint32_t entropy_u32(void);
extern void  rtc_get_time(uint8_t *h, uint8_t *m, uint8_t *s);
extern void  rtc_get_date(uint8_t *day, uint8_t *month, uint16_t *year);
extern int   px_text_w(const char *s, int px, int bold);
extern int   px_text_h(int px, int bold);
extern void  toast_info(const char *m);
extern void  toast_success(const char *m);
extern void  toast_warning(const char *m);
extern void  toast_error(const char *m);
extern int   haven_name_ok(const char *s, int slashes);          /* modhaven.c: the same rule as Python apps */
extern void  haven_round(int x, int y, int w, int h, int r, uint32_t c);

#define NINST   7                    /* as many as there can be tasks beside the desktop */
#define NBLK    24
#define NGL     4                    /* 3D drawings of one app; the SDK uses one */
#define PATHCAP 256
#define NPICK   16
#define STACK_MIN (64u * 1024)
#define STACK_MAX (4u * 1024 * 1024)

typedef struct { void *p; uint32_t pages; } blk_t;
typedef struct {
    int       used;
    uint32_t  task;                  /* the task it runs on, by number */
    char      id[12], root[32], opened[PATHCAP];
    char      picked[NPICK][PATHCAP]; /* the files the person let it have */
    int       npick;
    int       net;
    appimg_t  img;
    void     *stack; uint32_t stack_pages;
    blk_t     blk[NBLK];
    pxui_in_t in;
    int       open, again, shown;    /* a canvas is on; draw at once; it was presented */
    uint32_t  last;
    uint8_t   held[32];              /* raw keys it was told are down */
    int       raw, away, audio, told;
    hv_glctx *gl[NGL];
    char      title[64]; int retitle;
    int       kmods;                 /* Shift and so on, as they were when in.key was pressed */
    int       code, ctrl_c;
    const ring3app_t *sys;           /* a built-in app in ring 3 (nativeapp_builtin): what it may do; else 0 */
    const char *pymain;              /* ring 3's Python (nativeapp_python): the .py file it runs, */
    void    (*pyout)(const char *s, int n);                  /* and where its text goes */
    void     *jb[5];
} inst_t;
static inst_t g_i[NINST];

static inst_t *me(void)
{
    uint32_t t = task_id(task_current());
    for (int k = 0; k < NINST; k++) if (g_i[k].used && g_i[k].task == t) return &g_i[k];
    return 0;                        /* cannot happen: only apps call these */
}

/* ── the window ──────────────────────────────────────────────────── */

extern void cpu_speed_games(void);                       /* kernel/cpuidle.c */
/* 3D that waits to be drawn, before the picture is looked at */
static void gl_done(inst_t *m) { for (int i = 0; i < NGL; i++) if (m->gl[i]) gl3d_table()->finish(m->gl[i]); }
static int32_t a_frame(haven_input_t *out, int32_t wait)
{
    inst_t *m = me();
    if (m->open) gl_done(m);
    if (m->open) { if (!m->shown) pxui_present(); pxui_end(); m->open = 0; }   /* what was drawn */
    if (m->retitle) { m->retitle = 0; vga_wm_title(task_current(), m->title); }
    if (wait > 0 && !m->again) { if (wait == 1) pxui_wait(&m->in); else pxui_wait_max(&m->in, (uint32_t)wait); }
    else {
        cpu_speed_games();                               /* one picture after the other */
        if (wait == 0) {                                 /* about 60 a second */
            uint32_t el = boot_ms() - m->last;
            if (el < 16) kpoll_sleep_ms(16 - el);
            m->last = boot_ms();
        }
        pxui_poll(&m->in);
    }
    pxui_in_t *in = &m->in;
    m->kmods = in->key >= 0 ? keyboard_key_mods() : -1;
    m->again = in->key >= 0 || in->pressed || in->released || in->wheel || in->right;
    if (out) {
        out->key = in->key; out->mx = in->mx; out->my = in->my; out->inside = in->in;
        out->down = in->down; out->pressed = in->pressed; out->released = in->released;
        out->dbl = in->dbl; out->right = in->right; out->wheel = in->wheel;
    }
    if (in->key == 0x1B && chrome_take_close && chrome_take_close()) return 0;
    if (!pxui_begin()) return 0;
    m->open = 1; m->shown = 0;
    return 1;
}
static uint32_t *a_canvas(int32_t *w, int32_t *h)
{
    int cw = 0, ch = 0;
    uint32_t *c = me()->open ? vga_wm_canvas(&cw, &ch) : 0;
    if (w) *w = cw;
    if (h) *h = ch;
    return c;
}
static void a_present(void) { inst_t *m = me(); if (m->open) { gl_done(m); pxui_present(); m->shown = 1; } }   /* sooner than the next frame() */
static int32_t a_is_full(void)
{
    int cw, ch, w = 0, h = 0;
    vga_cell_px(&cw, &ch);
    return me()->open && vga_wm_canvas(&w, &h) && w >= vga_phys_cols() * cw && h >= vga_phys_rows() * ch - ch;
}
static void a_fullscreen(int32_t on)
{
    int cw, ch, w = 0, h = 0;
    vga_cell_px(&cw, &ch);
    inst_t *m = me();
    if (!m->open || !vga_wm_canvas(&w, &h)) return;
    int full = w >= vga_phys_cols() * cw && h >= vga_phys_rows() * ch - ch;
    if (full != (on != 0)) keyboard_inject(KEY_FULLSCREEN);
}

/* The keys themselves, down and up. Only while this app is in front; when
   it is not, or stops being, everything it holds is let go. */
static int32_t a_key_event(int32_t *code, int32_t *down)
{
    inst_t *m = me();
    int c, d;
    if (!m->raw) { kbd_raw_start(); m->raw = 1; m->away = 1; }
    if (!task_is_front()) {
        m->away = 1;
        for (c = 0; c < 256; c++)
            if (m->held[c >> 3] & (1 << (c & 7))) {
                m->held[c >> 3] &= (uint8_t)~(1 << (c & 7));
                *code = c; *down = 0; return 1;
            }
        return 0;
    }
    /* what was typed while another window was in front was not for this one,
       and with two games open somebody is always collecting it */
    if (m->away) { while (kbd_raw_get(&c, &d)) { } m->away = 0; }
    if (!kbd_raw_get(&c, &d)) return 0;
    c &= 255;
    if (d) m->held[c >> 3] |= (uint8_t)(1 << (c & 7));
    else   m->held[c >> 3] &= (uint8_t)~(1 << (c & 7));
    *code = c; *down = d;
    return 1;
}
static void a_motion(int32_t *dx, int32_t *dy)
{
    int x, y;
    mouse_take_motion(&x, &y);
    if (!appptr_capture()) x = y = 0;    /* v0.9.20.2: also when Esc gave the arrow back */
    *dx = x; *dy = y;
}

/* ── drawing and controls ────────────────────────────────────────── */

static prect_t R(int x, int y, int w, int h) { prect_t r = { x, y, w, h }; return r; }
static void a_theme(haven_theme_t *o)
{
    const pxui_theme_t *t = pxui_theme();
    o->bg = t->bg; o->panel = t->panel; o->raised = t->raised; o->field = t->field; o->text = t->text; o->muted = t->muted;
    o->border = t->border; o->accent = t->accent; o->on_accent = t->on_accent; o->sel = t->sel; o->sel_text = t->sel_text; o->danger = t->danger;
    o->size = t->px; o->radius = t->rad;
}
static int px_or(int s) { return s <= 0 ? pxui_theme()->px : s > 200 ? 200 : s; }
/* cut to the window here: hv_clear() asks for 32767 * 32767, and pxui_fill
   would walk through all of it (nine seconds in QEMU) */
static void a_fill(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t c)
{
    int cw = pxui_w(), ch = pxui_h();
    if (!me()->open || w <= 0 || h <= 0 || x >= cw || y >= ch) return;
    if (w > cw || x + w > cw) w = cw - x;
    if (h > ch || y + h > ch) h = ch - y;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (w > 0 && h > 0) pxui_fill(R(x, y, w, h), c);
}
static void a_round(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t c) { if (me()->open) haven_round(x, y, w, h, r, c); }
static void a_text(int32_t x, int32_t y, const char *s, int32_t size, int32_t bold, uint32_t fg, uint32_t bg, int32_t maxw)
{
    if (me()->open) pxui_text_px(x, y, s, px_or(size), bold, fg, bg, maxw > 0 ? maxw : pxui_w() - x);
}
static int32_t a_text_w(const char *s, int32_t size, int32_t bold) { return px_text_w(s, px_or(size), bold); }
static int32_t a_text_h(int32_t size) { return px_text_h(px_or(size), 0); }
static int32_t a_button(int32_t x, int32_t y, int32_t w, int32_t h, const char *l, int32_t p, int32_t e) { inst_t *m = me(); return m->open ? pxui_button(R(x, y, w, h), l, p, e, &m->in) : 0; }
static int32_t a_toggle(int32_t x, int32_t y, int32_t w, int32_t h, const char *l, int32_t *on) { inst_t *m = me(); return m->open ? pxui_toggle(R(x, y, w, h), l, (int *)on, &m->in) : 0; }
static int32_t a_checkbox(int32_t x, int32_t y, int32_t w, int32_t h, const char *l, int32_t *on) { inst_t *m = me(); return m->open ? pxui_checkbox(R(x, y, w, h), l, (int *)on, &m->in) : 0; }
static int32_t a_textfield(int32_t x, int32_t y, int32_t w, int32_t h, char *b, int32_t cap, int32_t *f, const char *hint) { inst_t *m = me(); return m->open ? pxui_textfield(R(x, y, w, h), b, cap, (int *)f, hint ? hint : "", &m->in) : 0; }
static int32_t a_list(int32_t x, int32_t y, int32_t w, int32_t h, const char *const *it, int32_t n, int32_t *s, int32_t *t, int32_t f) { inst_t *m = me(); return m->open ? pxui_list(R(x, y, w, h), it, n, (int *)s, (int *)t, f, &m->in) : 0; }
static void a_progress(int32_t x, int32_t y, int32_t w, int32_t h, int32_t p) { if (me()->open) pxui_progress(R(x, y, w, h), p); }
static int32_t a_menu(int32_t x, int32_t y, const char *const *it, int32_t n) { return pxui_menu(x, y, it, n); }
static int32_t a_dialog(const char *t, const char *s, const char *const *b, int32_t n)
{
    static const char *const ok[] = { "OK" };
    return n > 0 ? pxui_dialog(t, s, b, n) : pxui_dialog(t, s, ok, 1);
}
static void a_toast(const char *s, int32_t k) { if (k == 1) toast_success(s); else if (k == 2) toast_warning(s); else if (k == 3) toast_error(s); else toast_info(s); }

/* ── memory and time ─────────────────────────────────────────────── */

static void *a_alloc(uint32_t bytes)
{
    inst_t *m = me();
    if (!bytes || bytes > 512u * 1024 * 1024) return 0;
    uint32_t pages = (bytes + 4095u) / 4096u;
    for (int i = 0; i < NBLK; i++) {
        if (m->blk[i].p) continue;
        void *p = pmm_alloc_contig(pages);
        if (!p) return 0;
        memset(p, 0, pages * 4096u);
        m->blk[i].p = p; m->blk[i].pages = pages;
        return p;
    }
    return 0;
}
static void a_free(void *p)
{
    inst_t *m = me();
    for (int i = 0; p && i < NBLK; i++)
        if (m->blk[i].p == p) { pmm_free_contig(p, m->blk[i].pages); m->blk[i].p = 0; return; }
}
static uint32_t a_ms(void) { return boot_ms(); }
extern void kpoll_turn(void);
/* Other tasks draw in the meantime, and where px_...() draws is one setting
   for all: off while waiting, and on again after. The window's picture may
   be another one then, so 3D that still waits is drawn first. */
static void a_sleep(uint32_t ms)
{
    inst_t *m = me();
    int on = px_canvas_active();
    if (m->open) gl_done(m);
    if (on) pxui_end();
    if (ms) kpoll_sleep_ms(ms); else kpoll_turn();
    if (on && !pxui_begin()) m->open = 0;
}
static void a_date(haven_date_t *d)
{
    uint8_t h, mi, s, day, mon; uint16_t y;
    rtc_get_time(&h, &mi, &s); rtc_get_date(&day, &mon, &y);
    d->year = y; d->month = mon; d->day = day; d->hour = h; d->minute = mi; d->second = s;
}
static uint32_t a_entropy(void) { return entropy_u32(); }

/* ── files ───────────────────────────────────────────────────────── */

static int path_in(char *p, int cap, const char *name, int data)
{
    inst_t *m = me();
    if (!haven_name_ok(name, 0) || (int)strlen(m->root) + (int)strlen(name) + 8 > cap) return 0;
    strcpy(p, m->root); strcat(p, data ? "/DATA/" : "/"); strcat(p, name);
    return 1;
}
/* A file's size comes from its folder's listing: vfs has no call for one */
static char     g_want[128];
static int32_t  g_found;
static char lc(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
static void size_cb(const char *name, int is_dir, uint32_t size)
{
    int i = 0;
    if (is_dir) return;
    while (name[i] && lc(name[i]) == lc(g_want[i])) i++;
    if (!name[i] && !g_want[i]) g_found = (int32_t)size;
}
static int32_t size_of(const char *dir, const char *name)
{
    if (strlen(name) >= sizeof g_want) return -1;
    strcpy(g_want, name); g_found = -1;
    vfs_list_dir(dir, size_cb);
    return g_found;
}
/* the same for a whole path */
static int32_t size_at(const char *path)
{
    char d[PATHCAP]; strcpy(d, path);
    int k = (int)strlen(d); while (k > 0 && d[k] != '/') k--;
    d[k ? k : 1] = 0;
    return size_of(path[0] == '/' || k ? d : ".", path + (k ? k + 1 : path[0] == '/'));
}
static int32_t a_fsize(const char *name)
{
    inst_t *m = me(); char d[48];
    if (!haven_name_ok(name, 0)) return -1;
    strcpy(d, m->root); strcat(d, "/DATA");
    int32_t n = vfs_is_dir(d) ? size_of(d, name) : -1;
    return n >= 0 ? n : size_of(m->root, name);
}
static int32_t a_fread(const char *name, void *buf, uint32_t cap)
{
    char p[96];
    for (int data = 1; data >= 0; data--)
        if (path_in(p, sizeof p, name, data) && vfs_exists(p) && !vfs_is_dir(p)) return vfs_read(p, (char *)buf, cap);
    return -1;
}
static int32_t a_fwrite(const char *name, const void *buf, uint32_t n)
{
    char p[96], d[48];
    if (!path_in(p, sizeof p, name, 1)) return -1;
    strcpy(d, me()->root); strcat(d, "/DATA");
    if (!vfs_is_dir(d)) vfs_mkdir(d);
    return vfs_write(p, (const char *)buf, n);
}
static int32_t a_fremove(const char *name) { char p[96]; return path_in(p, sizeof p, name, 1) && vfs_exists(p) ? vfs_delete(p) : -1; }
static int   g_li, g_lwant, g_lcap;
static char *g_lout;
static void list_cb(const char *name, int is_dir, uint32_t size)
{
    (void)size;
    if (is_dir || name[0] == '.') return;
    if (g_li++ == g_lwant) { strncpy(g_lout, name, (size_t)g_lcap - 1); g_lout[g_lcap - 1] = 0; }
}
static int32_t a_flist(int32_t i, char *name, int32_t cap)
{
    char d[48]; strcpy(d, me()->root); strcat(d, "/DATA");
    if (cap < 2 || i < 0 || !vfs_is_dir(d)) return 0;
    g_li = 0; g_lwant = i; g_lcap = cap; g_lout = name;
    vfs_list_dir(d, list_cb);
    return g_li > i;
}
static int32_t a_oname(char *name, int32_t cap)
{
    inst_t *m = me();
    if (!m->opened[0] || cap < 2) return 0;
    const char *b = m->opened;
    for (const char *p = b; *p; p++) if (*p == '/') b = p + 1;
    strncpy(name, b, (size_t)cap - 1); name[cap - 1] = 0;
    return 1;
}
static int32_t a_oread(void *buf, uint32_t cap)
{
    inst_t *m = me();
    if (!m->opened[0]) return -1;
    if (buf) return vfs_read(m->opened, (char *)buf, cap);
    return size_at(m->opened);
}

/* v0.9.20.2: documents. An app has no way to name a file outside its own
   folder; it asks for a window, the person picks, and that path works in
   the calls below, for this run of this app. What it was opened with does
   too. Everything else is refused. */
static void allow(inst_t *m, const char *path)
{
    for (int i = 0; i < NPICK; i++) if (!strcmp(m->picked[i], path)) return;
    strcpy(m->picked[m->npick++ % NPICK], path);        /* the oldest makes room */
}
static int allowed(const char *path)
{
    inst_t *m = me();
    if (!path || !path[0] || strlen(path) >= PATHCAP) return 0;
    for (int i = 0; i < NPICK; i++) if (!strcmp(m->picked[i], path)) return 1;
    return 0;
}
static int32_t a_pick(int32_t save, const char *title, const char *exts, char *path, int32_t cap)
{
    inst_t *m = me();
    if (!path || cap < 8) return 0;
    if (cap > PATHCAP) cap = PATHCAP;
    path[cap - 1] = 0;
    if (!file_pick(save, title ? title : save ? "Save as" : "Open", exts ? exts : "", path, cap)) return 0;
    allow(m, path);
    return 1;
}
static int32_t a_psize(const char *path) { return allowed(path) ? size_at(path) : -1; }
static int32_t a_pread(const char *path, void *buf, uint32_t cap) { return allowed(path) && vfs_exists(path) && !vfs_is_dir(path) ? vfs_read(path, (char *)buf, cap) : -1; }
static int32_t a_preadat(const char *path, uint32_t off, void *buf, uint32_t n)     /* v0.9.21: a film does not fit in memory */
{
    extern int vfs_read_at(const char *, uint32_t, char *, uint32_t);
    return allowed(path) && !vfs_is_dir(path) ? vfs_read_at(path, off, (char *)buf, n) : -1;
}
static int32_t a_pwrite(const char *path, const void *buf, uint32_t n)
{
    if (!allowed(path) || vfs_is_dir(path)) return -1;
    int r = vfs_write(path, (const char *)buf, n);
    klog(r == (int)n ? KLOG_INFO : KLOG_WARN, "app %s: %s, %u bytes%s", me()->id, path, n, r == (int)n ? "" : ": not written");
    return r == (int)n ? r : -1;
}
/* the document it was started with, or one opened since (Files, with the
   app already running: applib_open_with() leaves it there); each is told
   once */
static int32_t a_opath(char *path, int32_t cap)
{
    inst_t *m = me();
    extern int applib_take_opened(const char *id, char *out, int cap);
    char p[PATHCAP];
    if (!path || cap < 2) return 0;
    if (!m->told && m->opened[0]) strcpy(p, m->opened);
    else if (applib_take_opened(m->id, p, sizeof p)) { strcpy(m->opened, p); allow(m, p); }
    else return 0;
    m->told = 1;
    if ((int)strlen(p) >= cap) return 0;
    strcpy(path, p);
    return 1;
}
static int32_t a_mods(void) { inst_t *m = me(); return !task_is_front() ? 0 : m->kmods >= 0 ? m->kmods : keyboard_mods(); }
static void a_title(const char *s)                      /* shown by the next frame: a title bar can't be painted while a canvas is on */
{
    inst_t *m = me();
    char b[sizeof m->title] = "";
    if (s) { strncpy(b, s, sizeof b - 1); b[sizeof b - 1] = 0; }
    if (!strcmp(b, m->title)) return;
    strcpy(m->title, b);
    m->retitle = 1;
}

/* ── the clipboard, sound, the internet ──────────────────────────── */

static int32_t a_copy(const char *s, int32_t n) { return clip_set(s, n); }
static int32_t a_paste(char *b, int32_t cap) { return clip_get(b, cap); }

/* One app has the sound card at a time (the mixer has one stream; system
   sounds mix over it). The ring is the kernel's, so an app that dies with
   sound on leaves nothing behind that the mixer could still read. */
#define ARING 16384u                 /* frames, a power of two */
static int16_t  *g_ar;
static volatile uint32_t g_aw, g_arp;
static uint32_t  g_atask; static int g_arate;
static int pull(int16_t *out, int frames, void *ctx)
{
    (void)ctx;
    uint32_t have = g_aw - g_arp;
    if (!have) {
        for (int k = 0; k < NINST; k++) if (g_i[k].used && g_i[k].task == g_atask && task_find_id(g_atask) >= 0) return -1;
        return 0;                    /* its owner is gone: the stream ends */
    }
    if ((uint32_t)frames > have) frames = (int)have;
    for (int i = 0; i < frames; i++) {
        uint32_t q = (g_arp + (uint32_t)i) & (ARING - 1);
        out[2 * i] = g_ar[2 * q]; out[2 * i + 1] = g_ar[2 * q + 1];
    }
    g_arp += (uint32_t)frames;
    return frames;
}
static int32_t a_aopen(int32_t rate)
{
    inst_t *m = me();
    if (!snd_ready() || rate < 4000 || rate > 48000) return 0;
    if (!g_ar) g_ar = (int16_t *)kmalloc(ARING * 4);
    if (!g_ar) return 0;
    g_aw = g_arp = 0; g_atask = m->task; g_arate = rate; m->audio = 1;
    snd_stream_start(pull, 0, rate, 2);
    return 1;
}
static int mine(void) { inst_t *m = me(); return m->audio && g_atask == m->task; }
static int32_t a_awrite(const int16_t *lr, int32_t n)
{
    if (!mine() || n <= 0) return 0;
    uint32_t room = ARING - (g_aw - g_arp);
    if ((uint32_t)n > room) n = (int32_t)room;
    for (int i = 0; i < n; i++) {
        uint32_t q = (g_aw + (uint32_t)i) & (ARING - 1);
        g_ar[2 * q] = lr[2 * i]; g_ar[2 * q + 1] = lr[2 * i + 1];
    }
    g_aw += (uint32_t)n;
    return n;
}
static int32_t a_aqueued(void)
{
    if (!mine()) return 0;
    return (int32_t)(g_aw - g_arp + (snd_fifo_ms() + snd_ahead_ms()) * (uint32_t)g_arate / 1000u);
}
static void a_aclose(void) { inst_t *m = me(); if (mine()) snd_stream_stop(); m->audio = 0; }

static int32_t a_http(const char *url, void *buf, uint32_t cap)
{
    if (!me()->net || (strncmp(url, "http://", 7) && strncmp(url, "https://", 8))) return -1;
    http_resp_t r; memset(&r, 0, sizeof r);
    r.body = (uint8_t *)buf; r.body_max = (int)cap; r.follow_redirect = 1;
    int st = http_get(url, &r);
    return st == 200 ? r.body_len : st < 0 ? st : -st;
}
#if HV_HTTP_MAX_BODY != HTTP_BROWSER_MAX_BODY
#error "Browser HTTP cap mismatch"
#endif
/* v0.9.21.9: a page loads behind (BG_WEB). It loaded in the app's own task,
   and a server that took its time held the whole desktop for up to 30 s: no
   pointer, no Start menu. One at a time; what the job writes to is its own, so
   an app that is closed or ended meanwhile leaves nothing it could write over. */
typedef struct {
    char     url[2048];
    haven_http_info_t info;
    uint8_t *body;
    uint32_t cap, pages, owner;                  /* owner: the waiting task's id + 1, or 0 */
    int      r;
} web_t;
static web_t *g_web;
static void web_free(void)
{
    if (g_web) pmm_free_contig(g_web, g_web->pages);
    g_web = 0;
}
static int web_waits(void) { return g_web->owner && task_find_id(g_web->owner - 1u) >= 0; }
static int web_job(void *a)
{
    web_t *w = (web_t *)a;
    int n = 0;
    w->r = http_browser_get(w->url, w->body, w->cap, w->info.content_type, sizeof w->info.content_type,
                            w->info.location, sizeof w->info.location, &n);
    w->info.status = w->r > 0 ? w->r : 0;
    w->info.length = n;
    if (!web_waits()) web_free();                /* its app was closed meanwhile */
    return 0;
}
static int web_taken(void) { return bg_busy(BG_WEB) || (g_web && web_waits()); }
static int32_t a_http_once(const char *url, void *buf, uint32_t cap, haven_http_info_t *info)
{
    inst_t *m = me();
    if (!m->net || !info || !buf || !cap || cap > HV_HTTP_MAX_BODY || strlen(url) >= sizeof g_web->url) return -1;
    memset(info, 0, sizeof *info);
    /* as in a_sleep(): others draw meanwhile */
    int on = px_canvas_active(), left = 0;
    int32_t r = HTTP_ERR_NOMEM;
    if (m->open) gl_done(m);
    if (on) pxui_end();
    bg_follow_t f = { 0, { 0 } };
    while (!left && web_taken()) left = bg_follow(&f);
    if (!left) {
        uint32_t at = (sizeof(web_t) + 15u) & ~15u, pages = (at + cap + 4095u) / 4096u;
        web_free();
        if ((g_web = (web_t *)pmm_alloc_contig(pages)) != 0) {
            memset(g_web, 0, sizeof *g_web);
            strcpy(g_web->url, url);
            g_web->body = (uint8_t *)g_web + at; g_web->cap = cap; g_web->pages = pages;
            g_web->owner = task_id(task_current()) + 1u;
            if (bg_start(BG_WEB, "Loading a page", web_job, g_web)) {
                while (!left && bg_busy(BG_WEB)) left = bg_follow(&f);
                if (!left) {
                    r = g_web->r;
                    *info = g_web->info;
                    if (info->length > 0 && (uint32_t)info->length <= cap) memcpy(buf, g_web->body, (size_t)info->length);
                }
            }
            /* closed: the job ends by itself, and clears up */
            if (left && bg_busy(BG_WEB)) { if (g_web) g_web->owner = 0; } else web_free();
        }
    }
    bg_follow_end(&f);
    if (on && !pxui_begin()) m->open = 0;
    return left ? HTTP_ERR_TIMEOUT : r;
}
static void a_pointer(int32_t shape) { appptr_shape(shape); }
static int32_t a_buttons(void)                          /* the driver's bits are HV_BTN_'s */
{
    extern int mouse_buttons_raw(void);
    return me()->in.in && task_is_front() ? mouse_buttons_raw() & 7 : 0;
}
static void a_log(const char *s) { klog(KLOG_INFO, "app %s: %s", me()->id, s); }

static void __attribute__((noreturn)) a_exit(int32_t code)
{
    inst_t *m = me();
    m->code = code;
    __builtin_longjmp(m->jb, 1);
}

/* 3D (kernel/gl.c): its table, except that what an app makes is written
   down here, so that release() can give it back whatever happens to it */
static hv_glctx *a_glnew(void)
{
    inst_t *m = me();
    for (int i = 0; i < NGL; i++) if (!m->gl[i]) return m->gl[i] = gl3d_table()->create();
    return 0;
}
static void a_glfree(hv_glctx *c)
{
    inst_t *m = me();
    for (int i = 0; c && i < NGL; i++) if (m->gl[i] == c) { gl3d_table()->destroy(c); m->gl[i] = 0; }
}
static const void *a_gl(uint32_t version)
{
    static haven_gl_t t;
    if (version > HV_GL_VERSION) return 0;
    if (!t.version) { t = *gl3d_table(); t.create = a_glnew; t.destroy = a_glfree; }
    return &t;
}

static const haven_abi_t g_abi = {
    HAVEN_ABI, sizeof(haven_abi_t),
    a_frame, a_canvas, a_present, a_fullscreen, a_key_event, a_motion,
    a_theme, a_fill, a_round, a_text, a_text_w, a_text_h,
    a_button, a_toggle, a_checkbox, a_textfield, a_list, a_progress, a_menu, a_dialog, a_toast,
    a_alloc, a_free,
    a_ms, a_sleep, a_date, a_entropy,
    a_fsize, a_fread, a_fwrite, a_fremove, a_flist, a_oname, a_oread,
    a_copy, a_paste,
    a_aopen, a_awrite, a_aqueued, a_aclose,
    a_http, a_log, a_exit,
    a_pointer,
    a_gl,
    a_mods, a_title, a_pick, a_psize, a_pread, a_pwrite, a_opath,
    a_buttons,
    a_preadat, a_is_full,
    a_http_once,
};

#include "appgate.inc"

/* ── running one ─────────────────────────────────────────────────── */

/* What decides, the first that says something: the person's choice for this
   app (`app ring3 <id> on|off`), a file RING in its folder, which the app
   itself cannot write; the switch for all apps in Settings > Security; this
   list, the apps that are in ring 3 with that switch off. */
extern int cfg_ring3_apps(void);
static const char *const ring3_apps[] = { "chess", "havenweb", 0 };
static void ring_file(char *p, const char *root) { strcpy(p, root); strcat(p, "/RING"); }
int nativeapp_ring3(const char *id, const char *root)
{
    char p[48], b[4] = "";
    ring_file(p, root);
    if (vfs_exists(p) && vfs_read(p, b, sizeof b - 1) > 0) return b[0] == '3';
    if (cfg_ring3_apps()) return 1;
    for (int i = 0; ring3_apps[i]; i++) if (!strcmp(ring3_apps[i], id)) return 1;
    return 0;
}
/* on: 1, 0, or -1 for what HavenDOS itself chooses */
int nativeapp_set_ring3(const char *root, int on)
{
    char p[48];
    ring_file(p, root);
    if (on < 0) return vfs_exists(p) ? vfs_delete(p) : 0;
    return vfs_write(p, on ? "3" : "0", 1) == 1 ? 0 : -1;
}

static void release(inst_t *m)
{
    if (m->audio && g_atask == m->task) snd_stream_stop();
    if (m->raw) kbd_raw_stop();
    for (int i = 0; i < NGL; i++) if (m->gl[i]) gl3d_table()->destroy(m->gl[i]);
    for (int i = 0; i < NBLK; i++) if (m->blk[i].p) pmm_free_contig(m->blk[i].p, m->blk[i].pages);
    if (m->stack) pmm_free_contig(m->stack, m->stack_pages);
    appload_free(&m->img);
    memset(m, 0, sizeof *m);
}
/* what crashed or stopped apps left */
void nativeapp_sweep(void)
{
    for (int k = 0; k < NINST; k++)
        if (g_i[k].used && (task_find_id(g_i[k].task) < 0 || g_i[k].task == task_id(task_current()))) {
            klog(KLOG_INFO, "app %s: its memory was given back", g_i[k].id);
            release(&g_i[k]);
        }
}

/* call fn(abi) on the stack that ends at top */
static int32_t __attribute__((noinline)) on_stack(void *fn, const haven_abi_t *abi, void *top)
{
    int32_t rc;
#if defined(__x86_64__)
    __asm__ volatile(
        "movq %%rsp, %%rbx\n\tmovq %[top], %%rsp\n\tcall *%[fn]\n\tmovq %%rbx, %%rsp\n"
        : "=a"(rc) : [fn] "r"(fn), "D"(abi), [top] "r"(top)
        : "rbx", "rcx", "rdx", "rsi", "r8", "r9", "r10", "r11", "memory", "cc");
#else
    __asm__ volatile(
        "movl %%esp, %%ebx\n\tmovl %[top], %%esp\n\tsubl $12, %%esp\n\tpushl %[abi]\n\tcall *%[fn]\n\tmovl %%ebx, %%esp\n"
        : "=a"(rc) : [fn] "S"(fn), [abi] "D"(abi), [top] "c"(top)
        : "ebx", "edx", "memory", "cc");
#endif
    return rc;
}

/* klog has no number longer than 32 bits */
static const char *hex(uintptr_t v, char *b)
{
    int n = 1;
    while (n < (int)sizeof v * 2 && v >> (4 * n)) n++;
    b[0] = '0'; b[1] = 'x'; b[n + 2] = 0;
    for (int i = n + 1; i > 1; i--, v >>= 4) b[i] = "0123456789abcdef"[v & 15u];
    return b;
}
static void run_ring3(inst_t *m, char *why, int cap)
{
    char at[20], ip[20];
    static uint8_t page[4096];                         /* no other task runs before it is copied */
    user_app_t a; user_result_t r;
    memset(&a, 0, sizeof a); memset(page, 0, sizeof page);
    a.img = &m->img; a.start = page; a.stack = m->stack_pages * 4096u;
    a.start_bytes = start_page(page, sizeof page, &m->img, &a.entry);
    a.gate = gate; a.hung = gate_hung;
    memset(G3(m), 0, sizeof *G3(m));
    userland_run_app(&a, &r);
    if (r.how == UR_EXIT) return;
    if (r.how == UR_STOPPED) { klog(KLOG_WARN, "app %s: did not answer, and was closed", m->id); return; }
    const char *s = userland_strerror(r.how);
    if (r.how == UR_FAULT) {
        klog(KLOG_WARN, "app %s: stopped by the CPU: exception %u", m->id, r.exc);
        klog(KLOG_WARN, "app %s: at %s, address %s", m->id, hex(r.ip, ip), hex(r.addr, at));
        s = r.exc == 14 || r.exc == 13 ? "It used memory that is not its own. Nothing else was touched." : "It made a mistake it could not go on from. Nothing else was touched.";
    } else klog(KLOG_WARN, "app %s: ring 3: %s", m->id, s);
    strncpy(why, s, (size_t)cap - 1); why[cap - 1] = 0;
}

/* The Python of ring 3 (ring3/pyhost.c) and the built-in apps (ring3/
   builtin.c): apps like any other but for where they come from. */
#ifdef __x86_64__
#define OURS(name) "build64/" name "64.hx"
#else
#define OURS(name) "ring3/build/" name "32.hx"
#endif
__asm__(".section .rodata\n.balign 16\npyhost_hx:\n.incbin \"" OURS("python") "\"\npyhost_end:\n"
        ".balign 16\nbuiltin_hx:\n.incbin \"" OURS("builtin") "\"\nbuiltin_end:\n.previous\n");
extern const uint8_t pyhost_hx[], pyhost_end[], builtin_hx[], builtin_end[];

/* file: root's app32.hx; with pymain set the Python program that ring 3's
   Python runs; with sys set nothing, id is a built-in app. *code: what it
   ended with. */
static int run_app(const char *id, const char *root, const char *file, const ring3app_t *sys, const char *pymain, void (*pyout)(const char *s, int n), int net, const char *opened, int *code, char *why, int cap)
{
    nativeapp_sweep();
    why[0] = 0;
    inst_t *m = 0;
    for (int k = 0; k < NINST && !m; k++) if (!g_i[k].used) m = &g_i[k];
    if (!m) { strncpy(why, "Six of these apps are open already. Close one first.", (size_t)cap); return -1; }
    memset(m, 0, sizeof *m);

    int ours = pymain || sys;
    /* Web content must never be processed in the kernel's address space. */
    if (!ours && !strcmp(id, "havenweb") &&
        (!userland_ready() || !nativeapp_ring3(id, root))) {
        strncpy(why, "Haven Browser requires Ring 3 isolation.", (size_t)cap - 1);
        why[cap - 1] = 0;
        return -1;
    }
    int32_t n = ours ? 0 : size_of(root, file);
    char p[96]; strcpy(p, root); strcat(p, "/"); strcat(p, file);
    uint32_t fp = n > 0 ? ((uint32_t)n + 4096u + 16u) / 4096u : 0;
    uint8_t *f = fp ? (uint8_t *)pmm_alloc_contig(fp) : 0;
    int rc = APPLOAD_DAMAGED, ring3 = ours || (userland_ready() && nativeapp_ring3(id, root));
    if (pymain) rc = appload_at(pyhost_hx, (uint32_t)(pyhost_end - pyhost_hx), USER_BASE, &m->img);
    else if (sys) rc = appload_at(builtin_hx, (uint32_t)(builtin_end - builtin_hx), USER_BASE, &m->img);
    else if (f && vfs_read(p, (char *)f, (uint32_t)n + 1u) == n) rc = appload_at(f, (uint32_t)n, ring3 ? USER_BASE : 0, &m->img);
    if (f) pmm_free_contig(f, fp);
    if (rc) {
        strncpy(why, n < 0 ? "This app has no version for this HavenDOS." : appload_strerror(rc), (size_t)cap - 1); why[cap - 1] = 0;
        klog(KLOG_WARN, "app %s: %s not loaded (%d): %s", id, file, rc, why);
        return -1;
    }
    uint32_t st = m->img.stack;
    if (st < STACK_MIN) st = STACK_MIN;
    if (st > STACK_MAX) st = STACK_MAX;
    m->stack_pages = (st + 4095u) / 4096u;
    if (!ring3) m->stack = pmm_alloc_contig(m->stack_pages);
    if (!ring3 && !m->stack) { appload_free(&m->img); memset(m, 0, sizeof *m); strncpy(why, appload_strerror(APPLOAD_MEMORY), (size_t)cap); return -1; }

    strncpy(m->id, id, sizeof m->id - 1);
    strncpy(m->root, root, sizeof m->root - 1);
    if (opened) { strncpy(m->opened, opened, sizeof m->opened - 1); if (opened[0]) allow(m, m->opened); }
    m->net = net; m->again = 1; m->in.key = -1; m->sys = sys; m->pymain = pymain; m->pyout = pyout;
    m->task = task_id(task_current());
    m->used = 1;
    klog(KLOG_INFO, "app %s: %s loaded, %u KB, stack %u KB, ring %d", id, file, m->img.pages * 4u, m->stack_pages * 4u, ring3 ? 3 : 0);
    pxui_take_wheel(!ours);              /* these ask for it */
    pxui_hover_none();
    inst_t *volatile vm = m;             /* read after the longjmp of exit() */
    if (ring3) run_ring3(m, why, cap);
    else if (!__builtin_setjmp(m->jb))
        vm->code = on_stack(m->img.entry, &g_abi, (uint8_t *)m->stack + m->stack_pages * 4096u);
    m = vm;
    if (m->open) pxui_end();
    pxui_take_wheel(0);
    *code = m->code;
    klog(KLOG_INFO, "app %s: ended (%d)", m->id, *code);
    appptr_shape(APPPTR_ARROW);
    release(m);
    return why[0] ? 1 : 0;
}

/* Runs root/file. opened: the document it was started with, or 0. Returns
   0, or with why[] set to a sentence for the person: -1, it did not start,
   or 1, it was stopped. */
int nativeapp_run(const char *id, const char *root, const char *file, int net, const char *opened, char *why, int cap)
{
    int code;
    return run_app(id, root, file, 0, 0, 0, net, opened, &code, why, cap);
}
/* The same for a Python app, in ring 3: file is its .py, out gets what it
   prints, *rc is python_main()'s. */
int nativeapp_python(const char *id, const char *root, const char *file, int net, void (*out)(const char *s, int n), int *rc, char *why, int cap)
{
    return run_app(id, root, file, 0, file, out, net, 0, rc, why, cap);
}
/* A built-in app, in ring 3 (shell/ring3apps.c). *rc: SYW_NO_WINDOW, it
   could not draw. */
int nativeapp_builtin(const ring3app_t *a, int *rc, char *why, int cap)
{
    return run_app(a->id, "", a->id, a, 0, 0, 0, 0, rc, why, cap);
}

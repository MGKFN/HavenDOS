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
#include "../include/alarms.h"
#include "../include/reminders.h"
#include "../include/calc.h"
#include "../include/ring3app.h"
#include "../include/task.h"
#include "../sdk/include/haven_abi.h"
#include "../sdk/include/haven_gl.h"
#include "../include/http_types.h"
#include "../include/usbvol.h"
#include "../include/klog.h"
#include "../include/vga.h"
#include "../include/sound.h"
#include "../include/player.h"
#include "../include/radio.h"
#include "syswire.h"
#include "pywire.h"
#include "host.inc"

extern int app_2048_px(void), app_tetris_px(void), app_snake_px(void), app_memory_px(void), app_tictactoe_px(void), app_breakout_px(void), app_pong_px(void), app_mines_px(void);
extern void app_images(void), app_music(void), app_events(void), app_textedit_px(void), app_hcode(void);
extern int python_px(void);
extern int app_clock_px(int tab), app_notes_px(void), app_calendar_px(void), guide_px(void), man_app_px(void), legal_px(void);
static int call(int what, int a, void *p) { return (int)sys(SYW_CALL, (uintptr_t)what, (uintptr_t)a, P(p), 0); }
static int r_calc(void)      { g_calc_conv = call(SYC_ARG, 0, 0); return app_calc_px(); }
static int r_todo(void)      { reminders_load(); return app_todo_px(); }
static int r_calendar(void)  { reminders_load(); return app_calendar_px(); }
static int r_clock(void)     { return app_clock_px(0); }
static int r_stopwatch(void) { return app_clock_px(1); }
static int window(void)      { int r = pxui_begin(); if (r) pxui_end(); return r; }
static int r_images(void)    { if (!window()) return 0; app_images(); return 1; }
static int r_events(void)    { if (!window()) return 0; app_events(); return 1; }
static int r_music(void)     { if (!window()) return 0; app_music(); return 1; }
static int r_edit(void)      { if (!window()) return 0; app_textedit_px(); return 1; }
static int r_code(void)      { if (!window()) return 0; app_hcode(); return 1; }
static const struct { const char *id; int (*run)(void); } APPS[] = {
    { "2048", app_2048_px }, { "tetris", app_tetris_px }, { "snake", app_snake_px }, { "memory", app_memory_px },
    { "tictactoe", app_tictactoe_px }, { "breakout", app_breakout_px }, { "pong", app_pong_px }, { "mines", app_mines_px },
    { "calc", r_calc }, { "todo", r_todo }, { "notes", app_notes_px }, { "calendar", r_calendar }, { "clock", r_clock }, { "stopwatch", r_stopwatch },
    { "guide", guide_px }, { "manual", man_app_px }, { "legal", legal_px },
    { "images", r_images }, { "events", r_events }, { "music", r_music }, { "edit", r_edit }, { "code", r_code }, { "python", python_px },
};

/* ── drawing: shapes here, letters and icons in the kernel, which has them ── */

static int g_clip[4], g_active;
static inline void wm_px(int x, int y, uint32_t c) { if (x >= g_clip[0] && y >= g_clip[1] && x < g_clip[2] && y < g_clip[3]) g_cv[y * g_w + x] = c; }
static inline uint32_t mix(uint32_t fg, uint32_t bg, uint32_t a)
{
    uint32_t ia = 255u - a;
    return ((((fg >> 16) & 0xFF) * a + ((bg >> 16) & 0xFF) * ia) / 255u) << 16 | ((((fg >> 8) & 0xFF) * a + ((bg >> 8) & 0xFF) * ia) / 255u) << 8 |
           ((fg & 0xFF) * a + (bg & 0xFF) * ia) / 255u;
}
static inline uint32_t bg_at(uint32_t bg, int x, int y) { (void)x; (void)y; return bg; }      /* the wallpaper is not an app's */
#include "../drivers/px_shapes.inc"
void px_canvas_clip(int x0, int y0, int x1, int y1)
{
    if (!g_active) return;
    g_clip[0] = x0 < 0 ? 0 : x0; g_clip[1] = y0 < 0 ? 0 : y0; g_clip[2] = x1 > g_w ? g_w : x1; g_clip[3] = y1 > g_h ? g_h : y1;
}
void px_canvas_begin(uint32_t *cv, int w, int h)
{
    (void)cv; (void)w; (void)h;                            /* the window is the only canvas here */
    g_active = g_cv != 0;
    if (!g_active) memset(g_clip, 0, sizeof g_clip);
    px_canvas_clip(0, 0, g_w, g_h);
}
void px_canvas_end(void)    { g_active = 0; memset(g_clip, 0, sizeof g_clip); }
int  px_canvas_active(void) { return g_active; }
void px_fill(int x, int y, int w, int h, uint32_t c)
{
    int x0 = x < g_clip[0] ? g_clip[0] : x, y0 = y < g_clip[1] ? g_clip[1] : y, x1 = w > g_clip[2] - x ? g_clip[2] : x + w, y1 = h > g_clip[3] - y ? g_clip[3] : y + h;
    if (w <= 0 || h <= 0 || x >= g_clip[2] || y >= g_clip[3]) return;
    for (int yy = y0; yy < y1; yy++) { uint32_t *d = g_cv + (size_t)yy * (size_t)g_w; for (int xx = x0; xx < x1; xx++) d[xx] = c; }
}
static syw_text_t place(int x, int y, int px, int bold, uint32_t fg, uint32_t bg, int maxw)
{
    syw_text_t a = { x, y, px, bold, maxw, fg, bg, { g_clip[0], g_clip[1], g_clip[2], g_clip[3] } };
    return a;
}
/* how wide each letter is, asked for once */
static const syw_face_t *face(int px, int bold)
{
    static struct { int px, bold; syw_face_t f; } c[12];
    static int next;
    bold = bold != 0;
    for (int i = 0; i < 12; i++) if (c[i].f.h && c[i].px == px && c[i].bold == bold) return &c[i].f;
    int i = next;
    next = (next + 1) % 12;
    sys(SYW_FACE, P(&c[i].f), (uintptr_t)px, (uintptr_t)bold, 0);
    c[i].px = px; c[i].bold = bold;
    return &c[i].f;
}
int  px_text_h(int px, int bold) { return face(px, bold)->h; }
int  px_text_w(const char *s, int px, int bold)
{
    const syw_face_t *f = face(px, bold);
    int w = 0;
    for (; *s; s++) w += f->adv[(uint8_t)*s];
    return w;
}
int  px_text(int x, int y, const char *s, int px, int bold, uint32_t fg, uint32_t bg, int maxw)
{
    syw_text_t a = place(x, y, px, bold, fg, bg, maxw);
    if (y >= g_clip[3] || x >= g_clip[2] || y + px_text_h(px, bold) + 4 < g_clip[1]) {             /* not in sight: only its width */
        int w = px_text_w(s, px, bold);
        return maxw > 0 && w > maxw ? maxw : w;
    }
    return (int)sys(SYW_TEXT, P(s), P(&a), 0, 0);
}
int  px_mono_w(int px) { int w = (px * 6 + 5) / 10; return w < 5 ? 5 : w > 32 ? 32 : w; }
int  px_mono_h(int px) { return px_mono_w(px) * 2; }
int  px_mono(int x, int y, const char *s, int n, int px, uint32_t fg, uint32_t bg)
{
    char b[512];
    int k = 0;
    if (n < 0) n = (int)strlen(s);
    syw_text_t a = place(x, y, px, 0, fg, bg, 0);
    for (; n > 0; n -= k, s += k) {                      /* the call takes text without a 0 in it */
        for (k = 0; k < n && k < 511; k++) b[k] = s[k] ? s[k] : ' ';
        b[k] = 0; a.maxw = k;
        sys(SYW_MONO, P(b), P(&a), 0, 0);
        a.x += k * px_mono_w(px);
    }
    return a.x - x;
}
void px_icon(int x, int y, int icon, int size, uint32_t bg) { syw_text_t a = place(x, y, size, icon, 0, bg, 0); sys(SYW_ICON, P(&a), 0, 0, 0); }
int  px_icon_size(int want)         { return (int)sys(SYW_ICON_SIZE, (uintptr_t)want, 0, 0, 0); }
int  wm_icon_find(const char *name) { return (int)sys(SYW_ICON_FIND, P(name), 0, 0, 0); }

/* ── the window ──────────────────────────────────────────────────── */

#define g_th g_theme
static struct { int last_mx, last_my; } g_p[1];            /* where the pointer was when a wait ended */
static void hov_end(void);
static int  hover_news(int me, const pxui_in_t *in);

const pxui_theme_t *pxui_theme(void)
{
    if (!g_themed) { sys(SYW_THEME, P(&g_theme), 0, 0, 0); g_themed = 1; }
    return &g_theme;
}
int  pxui_begin(void)
{
    if (!sys(SYW_BEGIN, 0, 0, 0, 0)) return 0;
    if (!vga_wm_canvas(0, 0)) return 0;
    pxui_theme();
    px_canvas_begin(g_cv, g_w, g_h);
    return 1;
}
void pxui_end(void)     { px_canvas_end(); }
void pxui_present(void) { hov_end(); S->present(); }
void pxui_present_rect(prect_t r) { (void)r; pxui_present(); }
/* a wait forgets the size of the window; a canvas that is on stays on */
static int input(pxui_in_t *in, intptr_t ms)
{
    int a = g_active, r = (int)sys(SYW_INPUT, P(in), (uintptr_t)ms, 0, 0);
    stale();
    if (a) { vga_wm_canvas(0, 0); pxui_theme(); px_canvas_begin(g_cv, g_w, g_h); }
    return r;
}
static void went(const pxui_in_t *in) { g_p[0].last_mx = in->mx; g_p[0].last_my = in->my; }
/* only the pointer moved, and nothing here looks different for it. Nothing at
   all: the desktop woke the app, to open a file. */
static int idle(const pxui_in_t *in)
{
    static int mx, my;
    int moved = in->mx != mx || in->my != my;
    mx = in->mx; my = in->my;
    return moved && in->key < 0 && !in->pressed && !in->released && !in->wheel && !in->right && !in->down && !in->bg && !hover_news(0, in);
}
void pxui_poll(pxui_in_t *in) { input(in, -1); }
static int g_more;                                         /* a frame right after each click or key, as wait_core() does */
int  pxui_wait(pxui_in_t *in)
{
    int more = g_more;
    do input(in, 0); while (!more && idle(in));
    went(in);
    g_more = in->key >= 0 || in->pressed || in->released || in->wheel || in->right;
    return in->key;
}
int  pxui_wait_max(pxui_in_t *in, uint32_t ms)
{
    uint32_t t0 = S->ms();
    int r, more = g_more;
    for (;;) {
        uint32_t gone = S->ms() - t0;
        r = input(in, gone < ms ? (intptr_t)(ms - gone) : 1);
        if (!r || more || !idle(in)) break;
        if (S->ms() - t0 >= ms) { r = 0; break; }
    }
    went(in);
    g_more = in->key >= 0 || in->pressed || in->released || in->wheel || in->right;
    return r;
}
void pxui_take_wheel(int on)   { call(SYC_WHEEL, on, 0); }
int  chrome_take_close(void)   { return (int)sys(SYW_CLOSE, 0, 0, 0, 0); }
void appptr_shape(int shape)   { S->pointer(shape); }

/* the controls: the kernel's own, drawn here with the app's own input */
#include "../shell/pxui.c"
void appptr_show(int on)       { call(SYC_POINTER_SHOW, on, 0); }

/* ── the keyboard, time, chance ──────────────────────────────────── */

int  kbd_raw_get(int *code, int *down) { return S->key_event((int32_t *)code, (int32_t *)down); }
int  kbd_raw_start(void) { int c, d; while (kbd_raw_get(&c, &d)) { } return 1; }       /* the first question turns it on */
void kbd_raw_stop(void)  { }                                                         /* when the app ends */
int  keyboard_mods(void) { return S->mods(); }
int  task_is_front(void) { return (int)sys(SYW_FRONT, 0, 0, 0, 0); }
uint32_t get_ticks(void)   { return S->ms() / 10u; }
void rtc_date_str(char *b)                                 /* "25/12/26", as drivers/rtc.c */
{
    uint8_t v[3]; uint16_t y;
    rtc_get_date(&v[0], &v[1], &y);
    v[2] = (uint8_t)(y % 100);
    for (int i = 0; i < 3; i++) { b[i * 3] = (char)('0' + v[i] / 10); b[i * 3 + 1] = (char)('0' + v[i] % 10); b[i * 3 + 2] = i < 2 ? '/' : 0; }
}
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
int vfs_mkdir(const char *p) { return (int)sys(SYW_MKDIR, P(p), 0, 0, 0); }        /* the person's own folder is made when a file is written there */
int vfs_delete(const char *p) { return (int)sys(SYW_DELETE, P(p), 0, 0, 0); }
int vfs_exists(const char *p) { return sys(SYW_STAT, P(p), 0, 0, 0) > 0; }
int vfs_is_dir(const char *p) { return sys(SYW_STAT, P(p), 0, 0, 0) == 2; }
void vfs_list_dir(const char *dir, void (*cb)(const char *, int, uint32_t))
{
    uint32_t cap = 16384;
    for (;;) {
        char *b = kmalloc(cap);
        int32_t n = b ? (int32_t)sys(SYW_LIST, P(dir), P(b), cap, 0) : -1;
        if (n > (int32_t)cap && cap < 1u << 20) { kfree(b); cap = 1u << 20; continue; }
        for (uint32_t at = 0; n > 0 && at + 8u <= (uint32_t)n && at + 8u <= cap; ) {
            syw_entry_t *e = (syw_entry_t *)(void *)(b + at);
            if (at + SYW_ENTRY(e->len) > cap) break;
            cb(e->name, e->dir, e->size);
            at += SYW_ENTRY(e->len);
        }
        kfree(b);
        return;
    }
}
int  vfs_using_fat16(void)  { return call(SYC_FAT16, 0, 0) == 1; }
int  usbv_present(void)     { return call(SYC_USB, 0, 0) > 0; }
int  usbv_writable(void)    { return call(SYC_USB, 0, 0) == 3; }
void screenshot_dir(char *out)                             /* as shell/screenshot.c */
{
    const char *u = current_username();
    if (u[0]) { strcpy(out, "HOME/"); strncat(out, u, 24); strcat(out, "/Pictures"); } else strcpy(out, "Pictures");
}
void make_path(char *d, const char *s)                     /* from the Terminal's folder; the callers have room for 80 */
{
    char full[128] = "";
    sys(SYW_CWD, P(s), P(full), 0, 0);
    full[79] = 0;
    strcpy(d, full);
}

/* ── the desktop ─────────────────────────────────────────────────── */

int  boot_is_classic(void)  { return call(SYC_CLASSIC, 0, 0) == 1; }
int  hcode_take_open(char *path, int *hex)
{
    syw_open_t o;
    if (sys(SYW_OPEN, P(&o), 0, 0, 0) != 1) return 0;
    strcpy(path, o.path); *hex = o.hex;
    return 1;
}
int  desktop_pin_file(const char *p) { return (int)sys(SYW_PIN, P(p), 0, 0, 0); }
static syw_wall_t *wall(void) { static syw_wall_t w; call(SYC_WALL_NOW, 0, &w); return &w; }
int  vga_wm_has_wallpaper(void)  { return wall()->has; }
int  vga_wm_lite(void)           { return wall()->lite; }
const char *cfg_wall_img(void)   { return wall()->path; }
int  images_wall_set(const uint32_t *px, int w, int h, const char *path)
{
    syw_wall_t a = { w, h, 0, 0, "" };
    strncpy(a.path, path, sizeof a.path - 1);
    return (int)sys(SYW_WALL, P(&a), P(px), 0, 0);
}
void images_wall_none(void) { call(SYC_WALL_NONE, 0, 0); }

/* ── the log: a line never changes, so each is asked for once ────── */

static syw_line_t *g_line;
static int g_lines, g_lost = -1, g_room;
int  klog_count(void)
{
    int n = call(SYC_LOG_COUNT, 0, 0), lost = call(SYC_LOG_DROPPED, 0, 0);
    if (lost != g_lost) { g_lines = 0; g_lost = lost; }        /* it is full: every line moved up */
    if (n > g_room) {
        syw_line_t *b = kmalloc((size_t)(n + 256) * sizeof *b);
        if (!b) return g_lines;
        kfree(g_line);
        g_line = b; g_room = n + 256; g_lines = 0;
    }
    if (n > g_lines) { int k = (int)sys(SYW_LOG, (uintptr_t)g_lines, P(g_line + g_lines), (uintptr_t)(n - g_lines), 0); if (k > 0) g_lines += k; }
    return g_lines;
}
static syw_line_t *line(int i)   { static syw_line_t none; return i >= 0 && i < g_lines ? &g_line[i] : &none; }
uint32_t klog_ms(int i)          { return line(i)->ms; }
int  klog_level(int i)           { return line(i)->level; }
const char *klog_text(int i)     { return line(i)->text; }
int  current_user_admin(void)    { return call(SYC_ADMIN, 0, 0) == 1; }
const char *audit_text(void)     { static char b[4096]; if ((int)sys(SYW_SIGNINS, P(b), sizeof b, 0, 0) < 0) b[0] = 0; return b; }

/* ── Music: the kernel plays, so it goes on when the window is closed ── */

static syw_player_t g_pl;
static const syw_player_t *pl(void) { sys(SYW_PLAYER, P(&g_pl), 0, 0, 0); return &g_pl; }
int  player_state(void)         { return pl()->state; }
int  player_index(void)         { return pl()->index; }
int  player_queue_count(void)   { return pl()->count; }
const char *player_queue_path(int i) { return i == pl()->index ? g_pl.path : ""; }      /* only the one that plays is asked for */
int  player_shuffle(void)       { return pl()->shuffle; }
int  player_repeat(void)        { return pl()->repeat; }
int  player_is_radio(void)      { return pl()->radio; }
uint32_t player_changes(void)   { return pl()->changes; }
uint32_t player_pos_ms(void)    { return pl()->pos; }
uint32_t player_len_ms(void)    { return pl()->len; }
const char *player_title(void)  { return pl()->title; }
const char *player_artist(void) { return pl()->artist; }
const char *player_album(void)  { return pl()->album; }
const char *player_format(void) { return pl()->format; }
const char *player_error(void)  { return pl()->error; }
const char *player_radio_station(void) { return pl()->station; }
void player_queue_clear(void)   { call(SYC_CLEAR, 0, 0); }
int  player_queue_add(const char *p)  { return (int)sys(SYW_SONG, P(p), 0, 0, 0); }
int  player_play_file(const char *p)  { return (int)sys(SYW_SONG, P(p), 1, 0, 0); }
int  player_play_index(int i)   { return call(SYC_PLAY, i, 0); }
void player_toggle(void)        { call(SYC_TOGGLE, 0, 0); }
void player_stop(void)          { call(SYC_STOP, 0, 0); }
void player_next(void)          { call(SYC_NEXT, 0, 0); }
void player_prev(void)          { call(SYC_PREV, 0, 0); }
void player_seek_ms(uint32_t t) { call(SYC_SEEK, (int)t, 0); }
void player_set_shuffle(int on) { call(SYC_SHUFFLE, on, 0); }
void player_set_repeat(int k)   { call(SYC_REPEAT, k, 0); }
void snd_set_volume(int v)      { call(SYC_VOLUME, v, 0); }
void snd_set_muted(int on)      { call(SYC_MUTE, on, 0); }
void cfg_save(void)             { call(SYC_KEEP_VOLUME, 0, 0); }                         /* the volume is all it changed */
int  cdv_present(void)          { return pl()->cd; }
int  radio_count(void)          { return call(SYC_RADIO_COUNT, 0, 0); }
const char *radio_error(void)   { return pl()->radio_error; }
int  radio_search(int kind, const char *what)
{
    char w[48] = "";
    strncat(w, what, sizeof w - 1);
    return call(SYC_RADIO_FIND, kind, w);
}
int  radio_play(int i)          { return call(SYC_RADIO_PLAY, i, 0); }
int  radio_fav(int i)           { return call(SYC_RADIO_FAV, i, 0); }
const radio_station_t *radio_get(int i)
{
    static radio_station_t r;
    syw_station_t s;
    memset(&r, 0, sizeof r);
    if (call(SYC_RADIO_GET, i, &s) == 1) { memcpy(r.name, s.name, sizeof r.name); memcpy(r.info, s.info, sizeof r.info); r.kbps = s.kbps; r.fav = s.fav; }
    return &r;
}
int  music_take_open(char *path)
{
    syw_open_t o;
    if (sys(SYW_OPEN, P(&o), 0, 0, 0) != 1) return 0;
    strcpy(path, o.path);
    return 1;
}

/* ── Haven Code and Python ───────────────────────────────────────── */

const unsigned char *vga_font_aa(void)
{
    static unsigned char *f;
    if (!f && (f = kmalloc(SYW_FONT_SIZE))) sys(SYW_FONT, P(f), SYW_FONT_SIZE, 0, 0);
    return f;
}
int  keyboard_take_ctrl_c(void) { return call(SYC_CTRL_C, 0, 0) == 1; }
int  keyboard_getchar(void)
{
    pxui_in_t in;
    pxui_poll(&in);
    return in.key < 0 ? 0 : in.key;
}
int  keyboard_waitchar(void)                               /* input() */
{
    pxui_in_t in;
    do pxui_wait(&in); while (in.key < 0 || in.key == KEY_RESIZE);
    return in.key;
}
void sleep_ms(uint32_t ms)      { kpoll_sleep_ms(ms); }
int  task_current(void)         { return 0; }
uint32_t task_id(int s)         { (void)s; return 1; }
int  task_find_id(uint32_t id)  { (void)id; return 0; }
static pyw_http_t g_http;
int  http_get(const char *url, http_resp_t *r)
{
    memset(&g_http, 0, sizeof g_http);
    if (sys(SYW_HTTP, P(url), P(r->body), (uintptr_t)r->body_max, P(&g_http)) < 0) return -1;
    r->status = g_http.status; r->body_len = g_http.len;
    return g_http.rc;
}
const char *http_strerror(int e) { (void)e; return g_http.why[0] ? g_http.why : "the internet did not answer"; }
/* text on a screen of letters, which a window of pixels does not have */
void vga_putchar(char c)        { (void)c; }
void vga_puts(const char *s)    { (void)s; }
void vga_flush(void)            { }
void appx_bootlog(void)         { }
void vga_clear(void)            { }
void vga_set_color(vga_color_t f, vga_color_t b) { (void)f; (void)b; }
int32_t vfs_file_size(const char *p) { return (int32_t)sys(SYW_SIZE, P(p), 0, 0, 0); }

/* ── alarms and sound ──────────────────────────────── */

void     task_set_policy(int p) { call(SYC_POLICY, p == TP_RUN, 0); }
void     speaker_tone(uint32_t f) { call(SYC_TONE, (int)f, 0); }
void     speaker_off(void)      { call(SYC_TONE, 0, 0); }
int      snd_ready(void)        { return call(SYC_SOUND, 0, 0); }
int      snd_muted(void)        { return call(SYC_SOUND, 1, 0); }
int      snd_volume(void)       { return call(SYC_SOUND, 2, 0); }
void     timer_begin(uint32_t cs) { call(SYC_TIMER_BEGIN, (int)cs, 0); }
void     timer_end(void)        { call(SYC_TIMER_END, 0, 0); }
int      timer_running(void)    { return call(SYC_TIMER_ON, 0, 0); }
uint32_t timer_left(void)       { return (uint32_t)call(SYC_TIMER_LEFT, 0, 0); }
int      alarms_count(void)     { return call(SYC_ALARMS, 0, 0); }
alarm_t *alarms_get(int i)
{
    static alarm_t a[ALARMS_MAX];
    return i >= 0 && i < ALARMS_MAX && call(SYC_ALARM_GET, i, &a[i]) == 1 ? &a[i] : 0;
}
int      alarms_put(int i, const alarm_t *a) { alarm_t b = *a; return call(SYC_ALARM_PUT, i, &b); }
int      alarms_remove(int i)   { return call(SYC_ALARM_REMOVE, i, 0); }
void     alarm_days_text(const alarm_t *a, char *out)
{
    struct { alarm_t a; char t[40]; } b;
    b.a = *a; b.t[0] = 0;
    call(SYC_ALARM_DAYS, 0, &b);
    memcpy(out, b.t, 40);
}
int      alarms_next(char *out) { return call(SYC_ALARM_NEXT, 0, out); }
void     alarms_silence(int m)  { call(SYC_ALARM_SILENCE, m, 0); }
/* the desktop warns, not the app */
void     notif_push(const char *s) { (void)s; }

#ifdef R3TEST
#include "../tests/ring3builtin.inc"
#endif

/* ── the way in ──────────────────────────────────────────────────── */

const struct { char magic[8]; uint32_t bytes; } g_stack __attribute__((used)) = { { 'H', 'V', 'S', 'T', 'A', 'C', 'K', ':' }, 128 * 1024 };

extern char __start_keep[] __attribute__((visibility("hidden"))), __stop_keep[] __attribute__((visibility("hidden")));      /* the KEEP variables */

int32_t __attribute__((used, visibility("default"))) hv_start(const haven_abi_t *abi)
{
    char id[16];
    int rc = 0;
    S = abi;
    __asm__ volatile("" : : "r"(&g_stack));               /* keeps it in the file */
    if (sys(SYW_START, P(id), 0, 0, 0) < 0) return 0;
    sys(SYW_KEEP, P(__start_keep), P(__stop_keep) - P(__start_keep), 0, 0);
#ifdef R3TEST
    r3test(id);
#endif
    for (unsigned i = 0; i < sizeof APPS / sizeof APPS[0]; i++) if (!strcmp(APPS[i].id, id)) rc = APPS[i].run();
    sys(SYW_KEEP, P(__start_keep), P(__stop_keep) - P(__start_keep), 1, 0);
    S->exit(rc ? 0 : SYW_NO_WINDOW);
}

/* haven.h -- everything a HavenDOS app can do (SDK, v0.9.20).
 *
 *     #include <haven.h>
 *
 *     int main(void)
 *     {
 *         hv_input in;
 *         int n = 0;
 *         while (hv_frame(&in)) {                 // 0 once the window is closed
 *             hv_theme t = hv_get_theme();
 *             hv_clear(t.bg);
 *             hv_text(20, 20, "Hello", 28, 1, t.text, t.bg);
 *             if (hv_button(20, 70, 140, 36, "Click me", 1)) n++;
 *             hv_textf(20, 120, 0, 0, t.muted, t.bg, "%d clicks", n);
 *         }                                        // the next hv_frame shows it
 *         return 0;
 *     }
 *
 * Every frame draws the whole window again, from top to bottom. A control
 * (hv_button ...) draws itself and says at once whether it was used.
 * Colours are 0xRRGGBB. A text size of 0 is the system's own size.
 *
 * The C library that comes with it (sdk/include/c) has the usual string.h,
 * stdlib.h, stdio.h and math.h; fopen() works on the app's own files. */
#ifndef HAVEN_H
#define HAVEN_H

#include <haven_abi.h>
#include <stdarg.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef haven_input_t hv_input;
typedef haven_theme_t hv_theme;
typedef haven_date_t  hv_date;

extern const haven_abi_t *hv_sys;           /* the system's own table */

/* Ask for a bigger stack than 256 KB: HV_STACK(1024 * 1024); in one file */
typedef struct { char magic[8]; uint32_t bytes; } hv_stack_t;
extern const hv_stack_t hv_stack_note;
#define HV_STACK(n) const hv_stack_t hv_stack_note = { { 'H', 'V', 'S', 'T', 'A', 'C', 'K', ':' }, (n) }

/* v0.9.20.2: newer functions. An app is stamped with the oldest HavenDOS
   table it can do with, so it keeps running on older systems until it uses
   something new. A wrapper that cannot do without table n starts with
   HV_NEEDS(n): sdk/hvbuild.py finds the mark if the app uses the wrapper.
   One that can (hv_pointer) asks hv_has(n) instead. */
#define HV_NEEDS(n) do { static const char hv_need_[] = "HVNEED:" #n; __asm__ volatile("" : : "r"(hv_need_)); } while (0)
static inline int  hv_has(int n)            { return hv_sys->abi >= (uint32_t)n; }

/* ── the window ── */
/* Shows what was drawn, waits for something to happen (a key, the mouse,
   or about half a second), and starts a new frame. */
static inline int  hv_frame(hv_input *in)   { return hv_sys->frame(in, 1); }
/* The same, but goes on after ms even if nothing happened: a caret that
   blinks, a clock. From 0.9.20.2. */
static inline int  hv_frame_ms(hv_input *in, int ms) { HV_NEEDS(2); return hv_sys->frame(in, ms < 2 ? 2 : ms); }
/* The same without waiting, 60 times a second: for games. */
static inline int  hv_tick(hv_input *in)    { return hv_sys->frame(in, 0); }
/* The same without any pause, for a program that keeps its own time. */
static inline int  hv_poll(hv_input *in)    { return hv_sys->frame(in, -1); }
/* The pixels: w * h of 0x00RRGGBB, good until the next frame */
static inline uint32_t *hv_canvas(int *w, int *h) { return hv_sys->canvas((int32_t *)w, (int32_t *)h); }
static inline int  hv_width(void)           { int32_t w, h; hv_sys->canvas(&w, &h); return w; }
static inline int  hv_height(void)          { int32_t w, h; hv_sys->canvas(&w, &h); return h; }
static inline void hv_fullscreen(int on)    { hv_sys->fullscreen(on); }
/* 1 while it is, also when the person pressed F11. From 0.9.21. */
static inline int  hv_is_fullscreen(void)   { HV_NEEDS(4); return hv_sys->is_fullscreen(); }
/* The keys themselves, going down and up: HV_SC_... Call until it says 0. */
static inline int  hv_key_event(int *code, int *down) { return hv_sys->key_event((int32_t *)code, (int32_t *)down); }
/* The arrow over the app's own content: HV_PTR_HIDDEN for a game that is
   played with the keys, HV_PTR_TEXT over text ... Before 0.9.20.2 it stays
   an arrow. From 0.9.20.4 HV_PTR_ARROW also gives back the mouse that
   hv_mouse_motion() took, until that is called again: a game's menu. */
static inline void hv_pointer(int shape)              { if (hv_has(2)) hv_sys->pointer(shape); }
/* How far the mouse moved since the last call, even at the screen's edge.
   From 0.9.20.2 an app that calls this takes the mouse: the arrow is gone
   and Esc or the Windows key gives it back; a click or a key takes it again. */
static inline void hv_mouse_motion(int *dx, int *dy)  { hv_sys->mouse_motion((int32_t *)dx, (int32_t *)dy); }

/* The mouse buttons that are down now, HV_BTN_... added up: for a game that
   goes on while the right or the middle one is held. From 0.9.20.4. */
static inline int  hv_buttons(void)                   { HV_NEEDS(3); return hv_sys->buttons(); }

/* ── drawing ── */
static inline hv_theme hv_get_theme(void)   { hv_theme t; hv_sys->theme(&t); return t; }
static inline void hv_fill(int x, int y, int w, int h, uint32_t c) { hv_sys->fill(x, y, w, h, c); }
static inline void hv_clear(uint32_t c)     { hv_sys->fill(0, 0, 32767, 32767, c); }
static inline void hv_round(int x, int y, int w, int h, int r, uint32_t c) { hv_sys->round(x, y, w, h, r, c); }
/* fg on bg: say what colour is behind the text, so its edges are smooth */
static inline void hv_text(int x, int y, const char *s, int size, int bold, uint32_t fg, uint32_t bg) { hv_sys->text(x, y, s, size, bold, fg, bg, 0); }
/* cut off with ... when wider than maxw */
static inline void hv_text_max(int x, int y, const char *s, int size, int bold, uint32_t fg, uint32_t bg, int maxw) { hv_sys->text(x, y, s, size, bold, fg, bg, maxw); }
void hv_textf(int x, int y, int size, int bold, uint32_t fg, uint32_t bg, const char *fmt, ...) __attribute__((format(printf, 7, 8)));
void hv_text_center(int x, int y, int w, const char *s, int size, int bold, uint32_t fg, uint32_t bg);
static inline int  hv_text_w(const char *s, int size, int bold) { return hv_sys->text_w(s, size, bold); }
static inline int  hv_text_h(int size)      { return hv_sys->text_h(size); }
void hv_line(int x0, int y0, int x1, int y1, uint32_t c);
void hv_circle(int cx, int cy, int r, uint32_t c);      /* filled, smooth edge */

/* A picture: a PNG among the app's files, or pixels of your own
   (0xAARRGGBB, w * h). hv_image_load gives 0 if it cannot. */
typedef struct { int w, h; uint32_t *px; } hv_image;
hv_image *hv_image_load(const char *file);
void hv_image_free(hv_image *im);
/* the same picture in another size, smooth; keep it, making one takes time */
hv_image *hv_image_scaled(const hv_image *im, int w, int h);
void hv_draw(const hv_image *im, int x, int y);
void hv_draw_part(const hv_image *im, int sx, int sy, int sw, int sh, int x, int y);
void hv_draw_scaled(const hv_image *im, int x, int y, int w, int h);

/* ── 3D: <GL/gl.h> and <GL/glu.h>, drawn by the processor. Between these two
      every gl... call works on this frame's window; what hv_text() and the
      others draw after hv_gl_end() goes on top. HavenDOS 0.9.20.2. ── */
int  hv_gl_begin(void);                                 /* 0: no memory for it */
void hv_gl_end(void);
/* Draw at this size and stretch it over the window: faster, and coarser.
   0, 0 is the window's own size. Takes effect at the next hv_gl_begin(). */
void hv_gl_resolution(int w, int h);
int  hv_gl_width(void);                                 /* of the 3D picture */
int  hv_gl_height(void);
/* Instead of hv_gl_resolution(), before every hv_gl_begin(): the most detail
   that still leaves time for fps pictures a second, but never less than half
   the window's width and height. */
void hv_gl_auto(int fps);

/* ── controls: 1 when used this frame ── */
static inline int  hv_button(int x, int y, int w, int h, const char *label, int primary) { return hv_sys->button(x, y, w, h, label, primary, 1); }
static inline int  hv_button_off(int x, int y, int w, int h, const char *label) { return hv_sys->button(x, y, w, h, label, 0, 0); }
static inline int  hv_toggle(int x, int y, int w, int h, const char *label, int *on) { return hv_sys->toggle(x, y, w, h, label, (int32_t *)on); }
static inline int  hv_checkbox(int x, int y, int w, int h, const char *label, int *on) { return hv_sys->checkbox(x, y, w, h, label, (int32_t *)on); }
static inline int  hv_textfield(int x, int y, int w, int h, char *buf, int cap, int *focus, const char *hint) { return hv_sys->textfield(x, y, w, h, buf, cap, (int32_t *)focus, hint); }
static inline int  hv_list(int x, int y, int w, int h, const char *const *items, int n, int *sel, int *top) { return hv_sys->list(x, y, w, h, items, n, (int32_t *)sel, (int32_t *)top, 1); }
static inline void hv_progress(int x, int y, int w, int h, int percent) { hv_sys->progress(x, y, w, h, percent); }
/* These two wait for an answer: call them, then start a new frame. */
static inline int  hv_menu(int x, int y, const char *const *items, int n) { return hv_sys->menu(x, y, items, n); }   /* the item, or -1 */
static inline int  hv_dialog(const char *title, const char *msg, const char *const *buttons, int n) { return hv_sys->dialog(title, msg, buttons, n); }
static inline void hv_message(const char *title, const char *msg) { hv_sys->dialog(title, msg, 0, 0); }
static inline void hv_toast(const char *msg) { hv_sys->toast(msg, 0); }

/* ── time and chance ── */
static inline uint32_t hv_ms(void)          { return hv_sys->ms(); }
static inline void hv_sleep(uint32_t ms)    { hv_sys->sleep(ms); }
static inline hv_date hv_now(void)          { hv_date d; hv_sys->date(&d); return d; }
static inline int  hv_random(int n)         { return n > 0 ? (int)(hv_sys->entropy() % (uint32_t)n) : 0; }   /* 0 .. n-1 */

/* ── files: names like "save.dat", no folders. What the app was installed
      with can be read; what it writes goes to its own DATA folder. ── */
static inline int  hv_file_size(const char *name) { return hv_sys->file_size(name); }                         /* -1: no such file */
static inline int  hv_read(const char *name, void *buf, uint32_t cap) { return hv_sys->file_read(name, buf, cap); }   /* bytes, or -1 */
static inline int  hv_write(const char *name, const void *buf, uint32_t n) { return hv_sys->file_write(name, buf, n); }
static inline int  hv_delete(const char *name) { return hv_sys->file_remove(name); }
void *hv_load(const char *name, int *size);         /* the whole file, malloc()ed, with a 0 after it */
/* the document the app was opened with ("opens" in app.json) */
static inline int  hv_opened(char *name, int cap) { return hv_sys->opened_name(name, cap); }
static inline int  hv_opened_size(void)     { return hv_sys->opened_read(0, 0); }
static inline int  hv_opened_read(void *buf, uint32_t cap) { return hv_sys->opened_read(buf, cap); }

/* ── the person's documents, from 0.9.20.2 ("min_havendos": "0.9.20.2") ──
      hv_pick_open and hv_pick_save show HavenDOS's own window, with Home,
      this computer and the USB stick. exts: "txt md"; hv_pick_save adds
      the first of them to a name without one, and asks before it replaces
      a file. path: where to begin ("" for the last folder; a name alone is
      the one to suggest), and the answer. Only a path picked there, or the
      document the app was opened with, can be read and written, for as
      long as this run of the app lasts. ── */
#define HV_PATH_MAX 256
static inline int  hv_pick_open(const char *title, const char *exts, char *path, int cap) { HV_NEEDS(2); return hv_sys->pick_file(0, title, exts, path, cap); }
static inline int  hv_pick_save(const char *title, const char *exts, char *path, int cap) { HV_NEEDS(2); return hv_sys->pick_file(1, title, exts, path, cap); }
static inline int  hv_path_size(const char *path) { HV_NEEDS(2); return hv_sys->path_size(path); }                       /* -1: none, or not picked */
static inline int  hv_path_read(const char *path, void *buf, uint32_t cap) { HV_NEEDS(2); return hv_sys->path_read(path, buf, cap); }
/* n bytes from off on: for a file too big to hold in memory. From 0.9.21. */
static inline int  hv_path_read_at(const char *path, uint32_t off, void *buf, uint32_t n) { HV_NEEDS(4); return hv_sys->path_read_at(path, off, buf, n); }
static inline int  hv_path_write(const char *path, const void *buf, uint32_t n) { HV_NEEDS(2); return hv_sys->path_write(path, buf, n); }   /* n, or -1 */
/* 1 with the path of the document the app was opened with; and again when
   another one is opened from Files while the app runs: ask every frame. */
static inline int  hv_opened_path(char *path, int cap) { HV_NEEDS(2); return hv_sys->opened_path(path, cap); }
/* Shift, Ctrl and Alt: HV_MOD_... In a frame with a key, those held when it
   was pressed; otherwise those held now. And the window's title */
static inline int  hv_mods(void)            { HV_NEEDS(2); return hv_sys->mods(); }
static inline void hv_title(const char *s)  { HV_NEEDS(2); hv_sys->title(s); }

/* ── a benchmark: the same run every time, so that two PCs or two versions
      of HavenDOS can be compared. The way through it must come from the time
      and not from the keys.
          hv_bench b;
          do {
              hv_bench_begin(&b);                  full screen
              hv_bench_part(&b, "Forest");         once, or for every scene
              ... draw for ten seconds, after each picture hv_bench_frame(&b)
          } while (hv_bench_result(&b, "My Game") == 1);
      Use hv_poll() for it, which does not hold the pictures back. The result
      (fps, the slowest hundredth, last time's) stays until the person closes
      it. Works on every HavenDOS that runs the app. ── */
#define HV_BENCH_PARTS   8
#define HV_BENCH_SLOWEST 1000
typedef struct {
    int parts, running, w, h;
    uint32_t last;
    struct { const char *name; uint32_t frames, ms; } part[HV_BENCH_PARTS];
    uint32_t took[HV_BENCH_SLOWEST];               /* how many pictures took 0 ms, 1 ms ... */
    const char *quality;                           /* set it after hv_bench_begin(): "High", shown with the result */
} hv_bench;
void hv_bench_begin(hv_bench *b);
void hv_bench_part(hv_bench *b, const char *name); /* what comes now; the time before its first picture does not count */
void hv_bench_frame(hv_bench *b);                  /* notes the window's size; a game that draws smaller sets b.w and b.h after it */
void hv_bench_stop(hv_bench *b);                   /* the person had enough: no result */
int  hv_bench_result(hv_bench *b, const char *game);                                     /* 1: run it again, 0: done, -1: the window was closed */
int  hv_bench_fps10(const hv_bench *b);            /* the numbers themselves: 598 is 59.8 fps */
int  hv_bench_low10(const hv_bench *b);

/* ── graphics settings: a panel with Low, Medium, High and Ultra, and a row
      for each setting under it.
          static const char *const off_on[] = { "Off", "On" }, *const far[] = { "Near", "Normal", "Far" };
          static hv_setting gfx[] = {
              { "View distance", far, 3, 0, { 0, 1, 2, 2 } },          what each level makes of it
              { "Shadows", off_on, 2, 0, { 0, 0, 1, 1 } },
              { "Show fps", off_on, 2, 0, { -1, -1, -1, -1 } },        not part of the levels
          };
          hv_graphics_load(gfx, 3, HV_MEDIUM);         at the start: what was chosen last time
          if (hv_graphics("My Game", gfx, 3) == 1) ... gfx[0].now, gfx[1].now ...
      Add new settings at the end, so that what people chose stays right.
      Works on every HavenDOS that runs the app. ── */
enum { HV_LOW, HV_MEDIUM, HV_HIGH, HV_ULTRA, HV_LEVELS };
typedef struct {
    const char *name;
    const char *const *choice;
    int n, now;                                    /* how many choices, and which one */
    signed char level[HV_LEVELS];
} hv_setting;
void hv_graphics_load(hv_setting *s, int n, int level);       /* level: when nothing was chosen yet */
int  hv_graphics(const char *game, hv_setting *s, int n);     /* waits. 1: something changed, 0: nothing did, -1: the window was closed */
int  hv_graphics_level(const hv_setting *s, int n);           /* HV_LOW ... or -1: a mixture */
const char *hv_graphics_name(const hv_setting *s, int n);     /* "Low" ... or "Custom" */
void hv_fps(int x, int y);                         /* the pictures a second, drawn there: call it with every picture */

/* ── the rest ── */
static inline int  hv_copy(const char *s, int n)  { return hv_sys->copy(s, n); }
static inline int  hv_paste(char *buf, int cap)   { return hv_sys->paste(buf, cap); }
/* Sound: 16-bit stereo pairs. Write a little more than plays until the
   next frame; hv_audio_queued says how many frames still wait. */
static inline int  hv_audio_open(int rate)  { return hv_sys->audio_open(rate); }
static inline int  hv_audio_write(const int16_t *lr, int frames) { return hv_sys->audio_write(lr, frames); }
static inline int  hv_audio_queued(void)    { return hv_sys->audio_queued(); }
static inline void hv_audio_close(void)     { hv_sys->audio_close(); }
/* The body's length, or < 0. Needs "permissions": ["net"] in app.json. */
static inline int  hv_http_get(const char *url, void *buf, uint32_t cap) { return hv_sys->http_get(url, buf, cap); }
/* One bounded GET. Redirect locations are returned for the app to validate. */
static inline int hv_http_once(const char *url, void *buf, uint32_t cap, haven_http_info_t *info) {
    HV_NEEDS(5); return hv_sys->http_once(url, buf, cap, info);
}
void hv_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));    /* to dmesg */

#ifdef __cplusplus
}
#endif
#endif

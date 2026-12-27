/* tests/test_smallapps.c -- Calculator, Reminders, Notes, Calendar,
   Stopwatch and Timer (v0.9.21.2): their sums, dates and files, and then a
   bot that clicks and types at random in each of them, in windows of
   several sizes. With the sanitizers on, anything out of bounds stops it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define two rem_two
#include "../shell/reminders.c"
#undef two
#include "../shell/calc.c"
#include "../shell/apps2.c"
#include "../include/sound.h"

void utoa(uint32_t v, char *o, int b) { (void)b; sprintf(o, "%u", v); }
void itoa(int v, char *o, int b) { (void)b; sprintf(o, "%d", v); }
static int bad, n;
#define OK(x) do { n++; if (!(x)) { bad++; printf("  FAIL line %d: %s\n", __LINE__, #x); } } while (0)

/* ── the clock, and files in memory ── */
static uint32_t ticks, ms;
static int now_y = 2026, now_mo = 12, now_d = 27, now_h = 12, now_mi = 30;
void rtc_get_time(uint8_t *h, uint8_t *m, uint8_t *s) { *h = (uint8_t)now_h; *m = (uint8_t)now_mi; *s = (uint8_t)(ticks / 100 % 60); }
void rtc_get_date(uint8_t *d, uint8_t *m, uint16_t *y) { *d = (uint8_t)now_d; *m = (uint8_t)now_mo; *y = (uint16_t)now_y; }
void rtc_date_str(char *b) { strcpy(b, "2026-12-27"); }
uint32_t get_ticks(void) { return ticks; }
void kpoll_sleep_ms(uint32_t m) { ms += m; ticks += ms / 10; ms %= 10; }
static struct { char name[64], *b; int n; } fs[8];
static int slot(const char *p) { int i = 0; while (fs[i].name[0] && strcmp(fs[i].name, p)) i++; if (i > 7) abort(); strcpy(fs[i].name, p); return i; }
int vfs_read(const char *p, char *b, uint32_t z) { int i = slot(p), k = fs[i].n < (int)z ? fs[i].n : (int)z; if (!fs[i].b) return -1; memcpy(b, fs[i].b, (size_t)k); return k; }
int vfs_write(const char *p, const char *d, uint32_t z) { int i = slot(p); fs[i].b = realloc(fs[i].b, z + 1); memcpy(fs[i].b, d, z); fs[i].b[z] = 0; fs[i].n = (int)z; return (int)z; }
int32_t vfs_file_size(const char *p) { return fs[slot(p)].n; }
int vfs_mkdir(const char *p) { (void)p; return 0; }
int vfs_is_dir(const char *p) { (void)p; return 1; }
const char *current_username(void) { return "bot"; }

/* ── what the kernel does for them ── */
static char clip[8192]; static int clips, toasts;
int  clip_set(const char *s, int k) { if (k >= (int)sizeof clip) abort(); memcpy(clip, s, (size_t)k); clip[k] = 0; clips++; return k; }
int  clip_get(char *o, int max) { int k = (int)strlen(clip); if (k > max - 1) k = max - 1; memcpy(o, clip, (size_t)k); o[k] = 0; return k; }
void toast_info(const char *s) { (void)s; toasts++; } void toast_success(const char *s) { (void)s; toasts++; }
void toast_warning(const char *s) { (void)s; toasts++; } void toast_error(const char *s) { (void)s; toasts++; }
void notif_push(const char *s) { (void)s; }
int  vga_wm_on(void) { return 1; } int wm_idle_ok(void) { return 1; }
int  keyboard_mods(void) { return 0; }
int  keyboard_getchar(void) { return 27; } int keyboard_waitchar(void) { return 27; }
void speaker_beep(uint32_t a, uint32_t b) { (void)a; (void)b; } void speaker_tone(uint32_t a) { (void)a; } void speaker_off(void) { }
void sleep_ms(uint32_t m) { kpoll_sleep_ms(m); }
void task_set_policy(int p) { (void)p; }
void appptr_shape(int s) { (void)s; }
int  task_is_front(void) { return 1; } int kbd_raw_start(void) { return 1; } void kbd_raw_stop(void) { } int kbd_raw_get(int *a, int *b) { (void)a; (void)b; return 0; }
int  snd_ready(void) { return 0; } int snd_muted(void) { return 0; } int snd_volume(void) { return 5; }
static alarm_t al[ALARMS_MAX]; static int nal; static uint32_t t_end, t_on;
int  alarms_count(void) { return nal; } alarm_t *alarms_get(int i) { return i >= 0 && i < nal ? &al[i] : 0; }
int  alarms_put(int i, const alarm_t *a) { if (i < 0) { if (nal >= ALARMS_MAX) return 0; i = nal++; } al[i] = *a; return 1; }
int  alarms_remove(int i) { for (; i < nal - 1; i++) al[i] = al[i + 1]; nal--; return 1; }
int  alarms_next(char *o) { strcpy(o, "Mon 07:00"); return nal; } void alarm_days_text(const alarm_t *a, char *o) { (void)a; strcpy(o, "Once"); }
void alarms_silence(int s) { (void)s; }
int  timer_running(void) { if (t_on && ticks >= t_end) t_on = 0; return (int)t_on; } uint32_t timer_left(void) { return t_on ? t_end - ticks : 0; }
void timer_begin(uint32_t c) { t_on = 1; t_end = ticks + c; } void timer_end(void) { t_on = 0; }
void convert_frame(int x, int y, int w, int h, pxui_in_t *in, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e) { (void)x; (void)y; (void)w; (void)h; (void)in; (void)a; (void)b; (void)c; (void)d; (void)e; }
/* the text versions, for a console without a window */
int  vga_cols(void) { return 80; } int vga_rows(void) { return 25; }
void vga_putchar_at(char c, int x, int y, vga_color_t f, vga_color_t b) { (void)c; (void)f; (void)b; if (x < 0 || x > 79 || y < 0 || y > 24) bad++; }
void vga_begin_frame(void) { } void vga_end_frame(void) { } void vga_flush(void) { }
theme_t *ui_theme(void) { static theme_t t; return &t; } void ui_sel_colors(vga_color_t *f, vga_color_t *b) { *f = 0; *b = 3; }
void ui_kit_begin(const char *t, const char *k) { (void)t; (void)k; } void ui_kit_footer(const char *k) { (void)k; }
void ui_kit_row(int x, int y, int w, int s, const char *t) { (void)x; (void)w; (void)s; (void)t; if (y > 22) bad++; }
void ui_kit_panel(int x, int y, int w, int h, const char *t) { (void)x; (void)y; (void)w; (void)h; (void)t; } void ui_kit_heading(int x, int y, const char *s) { (void)x; (void)y; (void)s; }
void um_set_mode(int m) { (void)m; }

/* ── the window ── */
static int W, H, outside, frames, limit; static const char *title = "";
static struct { int x, y; char s[64]; } lab[600]; static int nl;            /* what is written where, this frame */
static const char *script; static uint32_t seed = 7; static int closing, typed_n;
static const char *answers[8]; static int na;
static uint32_t rnd(uint32_t m) { seed = seed * 1103515245u + 12345u; return (seed >> 8) % m; }
static void box(int x, int y, int w, int h) { if (w < 0 || h < 0 || x < 0 || y < 0 || x + w > W || y + h > H) outside++; }
int  px_text_w(const char *s, int px, int b) { (void)b; return (int)strlen(s) * px * 6 / 10; }
int  px_text_h(int px, int b) { (void)b; return px * 5 / 4; }
int  px_text(int x, int y, const char *s, int px, int b, uint32_t f, uint32_t g, int m)
{ (void)f; (void)g; int w = px_text_w(s, px, b); if (m > 0 && w > m) w = m; if (nl < 600) { lab[nl].x = x; lab[nl].y = y; strncpy(lab[nl].s, s, 63); lab[nl++].s[63] = 0; } return w; }
void px_fill(int x, int y, int w, int h, uint32_t c) { (void)c; box(x, y, w, h); }
void px_line(int a, int b, int c, int d, int t, uint32_t e, uint32_t f) { (void)a; (void)b; (void)c; (void)d; (void)t; (void)e; (void)f; }
void px_round(int x, int y, int w, int h, int r, uint32_t c, uint32_t bg) { (void)r; (void)c; (void)bg; box(x, y, w, h); }
void px_icon(int x, int y, int i, int s, uint32_t bg) { (void)x; (void)y; (void)i; (void)s; (void)bg; } int px_icon_size(int w) { return w; } int wm_icon_find(const char *s) { (void)s; return 1; }
int  chrome_take_close(void) { return closing; }
static int depth;
int  pxui_begin(void) { if (!depth++) nl = 0; return 1; } void pxui_end(void) { if (--depth < 0) abort(); } void pxui_present(void) { kpoll_sleep_ms(4); }
int  pxui_w(void) { return W; } int pxui_h(void) { return H; } void pxui_take_wheel(int o) { (void)o; } void pxui_hover_hits(void) { } int pxui_hover_news(const pxui_in_t *i) { (void)i; return 0; }
const pxui_theme_t *pxui_theme(void) { static pxui_theme_t t = { .bg = 0x101010, .accent = 0xe0633a, .px = 13, .rad = 8 }; return &t; }
int  pxui_hit(prect_t r, const pxui_in_t *in) { return in->in && in->mx >= r.x && in->mx < r.x + r.w && in->my >= r.y && in->my < r.y + r.h; }
void pxui_scrollbar(prect_t r, int total, int shown, int *top, const pxui_in_t *in) { (void)in; box(r.x, r.y, r.w, r.h); if (shown < 1 || total < shown){ if (!bad++) printf("  FAIL scrollbar %d of %d\n", shown, total); } (void)top; }
int  pxui_textfield(prect_t r, char *b, int cap, int *f, const char *h, const pxui_in_t *in)
{
    (void)h; box(r.x, r.y, r.w, r.h); if (in->pressed) *f = pxui_hit(r, in);
    int l = (int)strlen(b); if (l >= cap) abort();
    if (*f && in->key == '\n') return 1;
    if (*f && in->key == '\b' && l) b[l - 1] = 0;
    if (*f && in->key >= 32 && in->key < 127 && l < cap - 1) { b[l] = (char)in->key; b[l + 1] = 0; }
    return 0;
}
int  pxui_dialog(const char *t, const char *m, const char *const *b, int k) { (void)t; (void)m; (void)b; (void)k; return 0; }
static const char *asked[16]; static int nasked;
int  pxui_prompt_any(const char *t, const char *m, char *b, int cap, int s)
{
    static const char *const say[] = { "tomorrow 9:30", "every day 8:00", "", "in 20 min", "31 jan every month", "14:30", "nonsense", "fri", "milk", "a very long answer that goes on and on for as long as there is room for it, and then a little longer than that, to be sure" };
    (void)m; (void)s; if (nasked < 16) asked[nasked++] = t;
    const char *a = na > 0 ? answers[0] : script ? 0 : rnd(5) ? say[rnd(10)] : 0;
    if (na > 0) { memmove(answers, answers + 1, sizeof answers - sizeof answers[0]); na--; }
    if (!a) return 0;
    strncpy(b, a, (size_t)cap - 1); b[cap - 1] = 0;
    return 1;
}
int  pxui_prompt(const char *t, const char *m, char *b, int cap, int s) { return pxui_prompt_any(t, m, b, cap, s) && b[0]; }

static int sees(const char *s) { for (int i = 0; i < nl; i++) if (!strcmp(lab[i].s, s)) return i + 1; return 0; }
static char wanted[64]; static int phase, seen_all;                            /* a click on a word: "[word]" in the script */
static const char *looks[12]; static int nlooks, found[12];
void pxui_poll(pxui_in_t *in)
{
    int mx = in->mx, my = in->my; memset(in, 0, sizeof *in); in->key = -1; in->mx = mx; in->my = my; in->in = 1;
    for (int i = 0; i < nlooks; i++) for (int k = 0; k < nl; k++) if (strstr(lab[k].s, looks[i])) found[i] = 1;
    if (++frames > limit) { closing = 1; in->key = 0x1B; return; }
    if (script) {                                                             /* a letter is a key, <U> an arrow, [word] a click */
        if (phase) { phase = 0; in->released = 1; return; }
        if (!*script) { closing = 1; in->key = 0x1B; return; }
        char c = *script++;
        if (c == '[') { int k = 0; while (*script != ']') wanted[k++] = *script++; script++; wanted[k] = 0; int at = sees(wanted);
                        if (!at) { bad++; printf("  FAIL no \"%s\" to click\n", wanted); return; } in->mx = lab[at - 1].x + 2; in->my = lab[at - 1].y + 2; in->pressed = 1; phase = 1; }
        else if (c == '<') { char k = *script; script += 2; in->key = k == 'U' ? KEY_UP : k == 'D' ? KEY_DOWN : k == 'L' ? KEY_LEFT : k == 'R' ? KEY_RIGHT : k == 'X' ? KEY_DEL : k == 'F' ? 6 : k == 'B' ? '\b' : 0x1B; }
        else in->key = c;
        return;
    }
    static const int ks[] = { KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_DEL, '\n', '\b', '\t', ' ', 6, 3, 0x16, 'l', 'r', 't', 'n', KEY_RESIZE };
    uint32_t r = rnd(100);
    if (phase) { phase = 0; in->released = 1; return; }
    if (r < 45) { in->mx = (int)rnd((uint32_t)W); in->my = (int)rnd((uint32_t)H); in->pressed = 1; in->dbl = rnd(4) == 0; phase = 1; }
    else if (r < 55) in->wheel = (int)rnd(5) - 2;
    else if (r < 75) in->key = ks[rnd(sizeof ks / sizeof ks[0])];
    else if (r < 97) in->key = 32 + (int)rnd(95);
    else { in->mx = (int)rnd((uint32_t)W); in->my = (int)rnd((uint32_t)H); }
    kpoll_sleep_ms(rnd(400));
}
int  pxui_wait(pxui_in_t *in) { kpoll_sleep_ms(30); pxui_poll(in); return 1; }
int  pxui_wait_max(pxui_in_t *in, uint32_t m) { (void)m; return pxui_wait(in); }

static int play(int (*app)(void), const char *keys)
{
    script = keys; closing = phase = frames = nasked = 0; limit = 4000; W = 900; H = 560; depth = 0;
    memset(found, 0, sizeof found);
    int r = app(); script = 0; na = 0;
    return r;
}
static int watch(void) { return app_clock_px(1); }
static int timer(void) { return app_clock_px(2); }

/* ── the sums ── */
static const char *sum(const char *e) { static char o[48]; long long v; if (!cx_eval(e, &v)) return cx_why(); cx_fmt(v, o, 0); return o; }
static void sums(void)
{
    static const struct { const char *e, *r; } T[] = {
        { "1+2*3", "7" }, { "(1+2)*3", "9" }, { "2^10", "1024" }, { "-3^2", "-9" }, { "(-3)^2", "9" }, { "2^3^2", "512" }, { "2^-2", "0.25" }, { "9^0.5", "3" }, { "2^1.5", "2.82843" },
        { "10/3", "3.33333" }, { "1/0", "Error" }, { "50%", "0.5" }, { "10%3", "1" }, { "0.1+0.2", "0.3" }, { "1.5*1.5", "2.25" }, { "-2*-3", "6" }, { "(1+2", "3" }, { "1+", "Error" }, { "", "Error" },
        { "999999999999*999999999999", "Too big" }, { "2^43", "8796093022208" }, { "2^44", "Too big" }, { "12345678901234567", "Too big" }, { "9000000000000+9000000000000", "Too big" }, { "1000000000000/0.000001", "Too big" },
        { "999999999999/1000000000000", "1" }, { "500000000000/1000000000000", "0.5" }, { "0^0", "1" }, { "0^5", "0" }, { "0^-1", "Error" }, { "(-1)^3", "-1" }, { "1^999999", "1" }, { "(-4)^0.5", "Error" }, { "2^0.3", "Error" }, { "7-10", "-3" }, { "8.000000/2", "4" } };
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++) { n++; if (strcmp(sum(T[i].e), T[i].r)) { bad++; printf("  FAIL %s is %s, not %s\n", T[i].e, sum(T[i].e), T[i].r); } }
    for (long long i = 0; i < 3000; i++) if (cx_sqrt(i * i * CX_S) != i * CX_S) { bad++; printf("  FAIL root of %lld\n", i * i); break; }
    n++; OK(cx_sqrt(2 * CX_S) == 1414213); OK(cx_sqrt(CX_MAX) == 3037000499976LL);
    for (int i = 0; i < 200000; i++) {                                         /* against the C library, with 128 bits */
        long long a = (long long)((uint64_t)rnd(1u << 24) << rnd(38)) - (long long)rnd(1000), b = (long long)((uint64_t)rnd(1u << 24) << rnd(30)) - (long long)rnd(1000);
        __int128 m = (__int128)a * b / CX_S; g_cx_err = 0; long long r = cx_mul(a, b);
        if (g_cx_err ? (m < 0 ? -m : m) < CX_MAX / 2 : r - m > 1 || m - r > 1) { bad++; printf("  FAIL %lld * %lld\n", a, b); break; }
        if (!b) continue;
        __int128 q = (__int128)a * CX_S / b; g_cx_err = 0; r = cx_div(a, b);
        __int128 off = r > q ? r - q : q - r;
        if (g_cx_err ? (q < 0 ? -q : q) < CX_MAX / 20 : off > 1) { bad++; printf("  FAIL %lld / %lld: %lld\n", a, b, r); break; }
    }
    n += 2;
}
static const char *last(void) { return calc_hist_count ? calc_hist[calc_hist_count - 1] : ""; }
static void keys(void)
{
#define SUM(k, want) do { play(app_calc_px, k "\n"); n++; if (strcmp(last(), want)) { bad++; printf("  FAIL typed %s: %s\n", k, last()); } } while (0)
    SUM("2+3", "2+3 = 5"); SUM("9r+1", "3+1 = 4"); SUM("(9+16)r+0", "5+0 = 5"); SUM("2(3+4)", "2*(3+4) = 14"); SUM("(1+1)3", "(1+1)*3 = 6"); SUM("2^8", "2^8 = 256");
    SUM("2p", "3.141593 = 3.14159"); SUM("2*p", "2*3.141593 = 6.28319"); SUM("[x\xB2]7[x\xB2]+1", "49+1 = 50"); SUM("5[+/-][x\xB2]+0", "25+0 = 25"); SUM("5-3[x\xB2]", "5-9 = -4"); SUM("1.5.5+1", "1.55+1 = 2.55");
    SUM("3)", "3 = 3"); SUM("2+*3", "2*3 = 6");
    play(app_calc_px, "4[+/-]r7+1\n"); OK(!strcmp(last(), "7+1 = 8"));   /* no root of -4: it starts again */
    play(app_calc_px, "[Clear]"); OK(!calc_hist_count);
}

/* ── the dates ── */
static const char *when(const char *s)
{
    static char o[64]; reminder_t r; memset(&r, 0, sizeof r);
    if (!reminders_parse(s, &r)) return "?";
    sprintf(o, "%d-%02d-%02d %02d:%02d %d", r.due_y, r.due_mo, r.due_d, r.due_h, r.due_min, r.rep);
    return o;
}
static void dates(void)
{
    static const struct { const char *s, *r; } T[] = {                         /* it is Sunday 27 December 2026, 12:30 */
        { "tomorrow 9:30", "2026-12-28 09:30 0" }, { "Tomorrow", "2026-12-28 00:00 0" }, { "today 18:00", "2026-12-27 18:00 0" }, { "18:00", "2026-12-27 18:00 0" }, { "8:00", "2026-12-28 08:00 0" }, { "at 9pm", "2026-12-27 21:00 0" },
        { "12am", "2026-12-28 00:00 0" }, { "12:45pm", "2026-12-27 12:45 0" }, { "fri 14:00", "2027-01-01 14:00 0" }, { "sunday", "2027-01-03 00:00 0" }, { "sun 13:00", "2026-12-27 13:00 0" }, { "sun 12:00", "2027-01-03 12:00 0" },
        { "in 20 min", "2026-12-27 12:50 0" }, { "in 2 hours", "2026-12-27 14:30 0" }, { "in 12h", "2026-12-28 00:30 0" }, { "in 3 days", "2026-12-30 00:00 0" }, { "in 1 week 9:00", "2027-01-03 09:00 0" }, { "in 3 days at 8:15", "2026-12-30 08:15 0" },
        { "every day 8:00", "2026-12-28 08:00 1" }, { "every day 20:00", "2026-12-27 20:00 1" }, { "daily", "2026-12-28 00:00 1" }, { "every mon 9:00", "2026-12-28 09:00 2" }, { "every week", "2027-01-03 00:00 2" }, { "every month", "2027-01-27 00:00 3" },
        { "15 jan every year", "2027-01-15 00:00 4" }, { "30 dec", "2026-12-30 00:00 0" }, { "15 january 2028 10:00", "2028-01-15 10:00 0" }, { "29 feb", "2028-02-29 00:00 0" }, { "2027-01-15 09:30", "2027-01-15 09:30 0" }, { "2027-01-15", "2027-01-15 00:00 0" },
        { "15-1", "2027-01-15 00:00 0" }, { "28/12", "2026-12-28 00:00 0" }, { "15-1-2028", "2028-01-15 00:00 0" }, { "27-12", "2026-12-27 00:00 0" }, { "", "0-00-00 00:00 0" },
        { "soon", "?" }, { "31 feb", "?" }, { "2027-02-30", "?" }, { "25:00", "?" }, { "9:5", "?" }, { "in", "?" }, { "every", "?" }, { "15", "?" }, { "mon tue", "?" }, { "9:00 10:00", "?" }, { "in 99999 days", "?" }, { "0 jan", "?" }, { "13pm", "?" } };
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++) { n++; if (strcmp(when(T[i].s), T[i].r)) { bad++; printf("  FAIL \"%s\" is %s, not %s\n", T[i].s, when(T[i].s), T[i].r); } }
    OK(cal_week(2026, 12, 27) == 52); OK(cal_week(2026, 12, 28) == 53); OK(cal_week(2027, 1, 3) == 53); OK(cal_week(2027, 1, 4) == 1); OK(cal_week(2024, 12, 30) == 1); OK(cal_week(2021, 1, 1) == 53); OK(cal_week(2025, 1, 1) == 1); OK(cal_week(2028, 12, 31) == 52);

    /* the 31st, every month */
    rem_count = 1; memset(reminders, 0, sizeof reminders); strcpy(reminders[0].text, "Rent"); reminders_parse("31 jan 9:00 every month", &reminders[0]);
    now_y = 2027; now_mo = 1; now_d = 31; now_h = 10;
    OK(reminders_tick(0) && reminders[0].due_mo == 2 && reminders[0].due_d == 28 && !reminders[0].done);
    OK(reminders_on(&reminders[0], 2027, 3, 31) && !reminders_on(&reminders[0], 2027, 3, 28) && reminders_on(&reminders[0], 2027, 4, 30));
    reminders_save(); OK(strstr(fs[slot(".reminders")].b, "|Rent|monthly 31\n") != 0);
    memset(reminders, 0, sizeof reminders); reminders_load(); OK(rem_count == 1 && reminders[0].rep == REP_MONTH && reminders[0].rep_d == 31 && !strcmp(reminders[0].text, "Rent"));
    now_mo = 3; now_d = 1; reminders_tick(0); OK(reminders[0].due_mo == 3 && reminders[0].due_d == 31);
    now_y = 2026; now_mo = 12; now_d = 27; now_h = 12;
    /* one from before 0.9.21.2, a | of the person's own, and a repeat without a day */
    const char *old = "0|2026-12-28 09:30|Dentist\n1|0000-00-00 00:00|Buy a|b\n0|0000-00-00 00:00|Odd|daily\n0|2026-12-27 08:00|Pills|daily\n";
    vfs_write(".reminders", old, (uint32_t)strlen(old)); reminders_load();
    OK(rem_count == 4 && !reminders[0].rep && reminders[1].done && !strcmp(reminders[1].text, "Buy a|b") && !strcmp(reminders[2].text, "Odd|daily") && !strcmp(reminders[3].text, "Pills") && reminders[3].rep == REP_DAY);
    char b[48]; reminders_when(&reminders[0], b); OK(!strcmp(b, "Tomorrow 09:30")); reminders_when(&reminders[3], b); OK(!strcmp(b, "27 Dec 08:00, every day") || !strcmp(b, "Today 08:00, every day"));
    reminders_save(); OK(!strcmp(fs[slot(".reminders")].b, old));
    int t = toasts; ticks += 200; reminders_service(); OK(toasts == t + 1); reminders_check(); OK(toasts == t + 1);
    reminders_tick(3); OK(reminders[3].due_d == 28); now_d = 28; reminders_check(); OK(toasts == t + 3); now_d = 27;      /* it warns again the next day */
    /* the longest there is, forty times */
    for (rem_count = 0; rem_count < REM_MAX; rem_count++) { reminder_t *r = &reminders[rem_count]; memset(r, 0, sizeof *r); memset(r->text, 'x', REM_TEXT - 1); reminders_parse("31-12-2030 23:59 every month", r); }
    reminders_save(); reminders_load(); OK(rem_count == REM_MAX && reminders[REM_MAX - 1].rep_d == 31 && strlen(reminders[REM_MAX - 1].text) == REM_TEXT - 1);
}

/* ── a person at work ── */
static void work(void)
{
    vfs_write(".reminders", "", 0); rem_count = 0;
    answers[0] = "tomorrow 9:30"; na = 1; play(app_todo_px, "Dentist\n"); OK(rem_count == 1 && reminders[0].due_d == 28);
    answers[0] = "what"; answers[1] = "every day 8:00"; na = 2; play(app_todo_px, "Pills\n"); OK(rem_count == 2 && nasked == 2 && !strcmp(reminders[0].text, "Pills") && !strcmp(reminders[1].text, "Dentist"));   /* what is next is on top */
    answers[0] = ""; na = 1; play(app_todo_px, "Milk\n"); OK(rem_count == 3 && !reminders[2].due_y);
    answers[0] = 0; na = 1; play(app_todo_px, "No\n"); OK(rem_count == 3);                         /* Cancel */
    play(app_todo_px, "[Pills] "); OK(rem_count == 3 && !strcmp(reminders[1].text, "Pills") && reminders[1].due_d == 29);
    play(app_todo_px, "[Milk] "); OK(reminders[2].done); play(app_todo_px, "[Clear done]"); OK(rem_count == 2);
    answers[0] = "Dentist, up"; answers[1] = "2026-12-30 11:00"; na = 2; play(app_todo_px, "[Dentist]\n"); OK(!strcmp(reminders[1].text, "Dentist, up") && reminders[1].due_h == 11);
    looks[0] = "Dentist, up"; looks[1] = "11:00"; looks[2] = "53"; nlooks = 3; play(app_calendar_px, "[30]"); OK(found[0] && found[1] && found[2]);
    answers[0] = "Party"; answers[1] = "20:00"; na = 2; play(app_calendar_px, "[31]n"); OK(rem_count == 3 && reminders[2].due_d == 31 && reminders[2].due_h == 20 && reminders[2].due_mo == 12);
    answers[0] = "Hols"; answers[1] = "never"; answers[2] = ""; na = 3; play(app_calendar_px, "[>][15][New reminder]"); OK(rem_count == 4 && reminders[3].due_y == 2027 && reminders[3].due_mo == 1 && reminders[3].due_d == 15 && !reminders[3].due_h);
    play(app_todo_px, "[Hols]<X>"); OK(rem_count == 3); nlooks = 0;

    char *f; const char *old = "First note\r\nSecond, about cheese\nThird\n"; vfs_write("HOME/bot/NOTES.TXT", old, (uint32_t)strlen(old));
#define F (f = fs[slot("HOME/bot/NOTES.TXT")].b)
    play(app_notes_px, "Fourth\n"); OK(!strcmp(F, "First note\nSecond, about cheese\nThird\nFourth\n"));
    play(app_notes_px, "[Third][To the top]"); OK(!strncmp(F, "Third\nFirst", 11));
    play(app_notes_px, "<F>CHEESE<D><X>"); OK(!strstr(F, "cheese") && strstr(F, "Fourth"));
    play(app_notes_px, "[First note][Copy]"); OK(!strcmp(clip, "First note"));
    answers[0] = "Changed"; na = 1; play(app_notes_px, "[First note]\n"); OK(strstr(F, "\nChanged\n") != 0);
    play(app_notes_px, "[Changed][Delete]"); OK(!strstr(F, "Changed") && nnotes == 2);
    char *many = malloc(30000); many[0] = 0; for (int i = 0; i < 120; i++) sprintf(many + strlen(many), "%d %.*s\n", i, 10 + i * 2, "words of some length that go on over more than one line, so that the cards are of several heights, as they are for a person who writes a lot of things down in one note, up to where it ends, and past that, to see what is cut off there.");
    vfs_write("HOME/bot/NOTES.TXT", many, (uint32_t)strlen(many)); free(many);
    play(app_notes_px, "<D><D><D><D><D><D><D><D><D><D><D><D><D><D><D><D><D><D><D><D>"); OK(nnotes == NOTES_MAX);
    notes_save(); notes_load(); OK(nnotes == NOTES_MAX && strlen(notes[99]) == NOTE_LEN - 1);
    app_notes();

    play(watch, " "); for (int i = 0; i < 70; i++) { ticks += 100 + (uint32_t)(i * 37 % 50); play(watch, "l"); }
    looks[0] = "fastest"; looks[1] = "Lap 60"; nlooks = 2; play(watch, " "); OK(found[1]); play(watch, "[Copy laps]"); OK(!strncmp(clip, "Lap 1\t00:", 9) && strstr(clip, "\nLap 60\t")); nlooks = 0; play(watch, "r");
    looks[0] = "Stop"; nlooks = 1; play(watch, "[Start]"); OK(found[0] && frames < 20); play(watch, "[Stop][Reset]"); OK(frames < 20); nlooks = 0;
    looks[0] = "Set to 25 min"; looks[1] = "Set to 25 min 10 s"; nlooks = 2; play(timer, "[25 min]<R>"); OK(found[0] && found[1]);
    play(timer, " "); OK(t_on && t_end - ticks <= 25 * 6000 + 1000 && t_end - ticks > 24 * 6000); play(timer, "r"); nlooks = 0;
}

int main(void)
{
    setvbuf(stdout, 0, _IOLBF, 0);
    sums(); keys(); dates(); work();
    static const struct { const char *name; int (*run)(void); } A[] = { { "calc", app_calc_px }, { "todo", app_todo_px }, { "notes", app_notes_px }, { "calendar", app_calendar_px }, { "stopwatch", watch }, { "timer", timer } };
    static const int size[5][2] = { { 900, 560 }, { 1280, 720 }, { 1900, 1000 }, { 640, 420 }, { 480, 360 } };
    for (int a = 0; a < 6; a++) for (int s = 0; s < 5; s++) {
        W = size[s][0]; H = size[s][1]; outside = 0; limit = 12000; frames = closing = phase = depth = 0; script = 0;
        while (frames <= limit) { depth = 0; A[a].run(); }                     /* closed by its own Esc: opened again */
        n++; if (outside) printf("  note: %s at %d x %d drew outside %d times\n", A[a].name, W, H, outside);
        if (outside && s < 3) bad++;
        OK(depth == 0 && rem_count >= 0 && rem_count <= REM_MAX && nnotes >= 0 && nnotes <= NOTES_MAX);
    }
    printf("test_smallapps: %d checks, %d failed\n", n, bad);
    return bad != 0;
}

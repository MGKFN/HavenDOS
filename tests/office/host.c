/* host.c -- runs a native app on a PC, without a window, for tests: the
   steps in the file $STEPS are what the person does, one a frame.

     key K [scA]        a character or a number; s c A: with Shift, Ctrl, Alt
     type TEXT          letter by letter
     click X Y [scA] | dbl X Y | right X Y | move X Y | drag X Y X2 Y2 | wheel N
     pick PATH          the answer of the next Open or Save As window
     menu N, answer N   what is chosen in the next menu or question
     wait N             N quiet frames
     shot FILE          the window as a picture (.ppm)
     open PATH          a document opened from Files

   Built by tests/office/run.py. */
#include <haven.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "../../include/font_ui.h"

const haven_abi_t *hv_sys;
static uint32_t *g_px;
static int g_w = 1100, g_h = 720, g_mods, g_mx = -1, g_my = -1, g_down;
static FILE *g_steps;
static char g_type[4000], *g_tp, g_open[300], g_clip[1 << 20], g_pick[20][300];
static int g_wait, g_npick, g_nmenu, g_menu[50], g_nans, g_ans[50], g_drag[5], g_clipn;
static uint32_t g_ms;
static haven_input_t g_in;

static int take(int *q, int *n) { if (!*n) return -1; int v = q[0]; memmove(q, q + 1, sizeof(int) * (size_t)--*n); return v; }
static int mods_of(const char *s) { int m = 0; for (; *s; s++) m |= *s == 's' ? 1 : *s == 'c' ? 2 : *s == 'A' ? 4 : 0; return m; }
static void shot(const char *f)
{
    FILE *o = fopen(f, "wb");
    if (!o) { printf("cannot write %s\n", f); exit(2); }
    fprintf(o, "P6 %d %d 255\n", g_w, g_h);
    for (int i = 0; i < g_w * g_h; i++) { fputc(g_px[i] >> 16, o); fputc(g_px[i] >> 8, o); fputc((int)g_px[i], o); }
    fclose(o);
}
static int32_t f_frame(haven_input_t *in, int32_t wait)
{
    char l[4100], a[4000], m[20];
    int x, y, x2, y2, n;
    g_ms += wait > 1 ? (uint32_t)wait : 16;
    memset(&g_in, 0, sizeof g_in);
    g_in.key = -1;
    if (g_drag[0]) {                                   /* down, four moves, up */
        int k = 6 - g_drag[0]--;
        if (k <= 4) { g_mx = g_drag[1] + (g_drag[3] - g_drag[1]) * k / 4; g_my = g_drag[2] + (g_drag[4] - g_drag[2]) * k / 4; g_in.down = 1; g_down = 1; g_in.pressed = k == 0; if (!g_drag[0]) g_drag[0] = 0; }
        if (k == 5) { g_in.released = 1; g_down = 0; }
    } else if (g_down) { g_in.released = 1; g_down = 0; }
    else if (g_tp && *g_tp) { g_in.key = (unsigned char)*g_tp++; }
    else if (g_wait > 0) g_wait--;
    else {
        g_mods = 0;
        for (;;) {
            if (!fgets(l, sizeof l, g_steps)) { static int end; if (end++ > 2) { puts("it does not stop"); exit(3); } return 0; }
            l[strcspn(l, "\r\n")] = 0;
            a[0] = m[0] = 0;
            if (!l[0] || l[0] == '#') continue;
            if (sscanf(l, "key %19s %19s", a, m) >= 1) { g_in.key = a[1] ? (int)strtol(a, 0, 0) : a[0]; g_mods = mods_of(m); if ((g_mods & 2) && a[1] == 0 && a[0] >= 'a' && a[0] <= 'z') g_in.key &= 31; break; }
            if (!strncmp(l, "type ", 5)) { strcpy(g_type, l + 5); g_tp = g_type; g_in.key = (unsigned char)*g_tp++; break; }
            if (sscanf(l, "click %d %d %19s", &x, &y, m) >= 2) { g_mx = x; g_my = y; g_in.pressed = g_in.down = g_down = 1; g_mods = mods_of(m); break; }
            if (sscanf(l, "dbl %d %d", &x, &y) == 2) { g_mx = x; g_my = y; g_in.pressed = g_in.down = g_in.dbl = g_down = 1; break; }
            if (sscanf(l, "right %d %d", &x, &y) == 2) { g_mx = x; g_my = y; g_in.right = 1; break; }
            if (sscanf(l, "move %d %d", &x, &y) == 2) { g_mx = x; g_my = y; break; }
            if (sscanf(l, "drag %d %d %d %d", &x, &y, &x2, &y2) == 4) { g_drag[0] = 6; g_drag[1] = x; g_drag[2] = y; g_drag[3] = x2; g_drag[4] = y2; g_mx = x; g_my = y; break; }
            if (sscanf(l, "wheel %d", &n) == 1) { g_in.wheel = n; break; }
            if (!strncmp(l, "pick ", 5)) { strcpy(g_pick[g_npick++], l + 5); continue; }
            if (sscanf(l, "menu %d", &n) == 1) { g_menu[g_nmenu++] = n; continue; }
            if (sscanf(l, "answer %d", &n) == 1) { g_ans[g_nans++] = n; continue; }
            if (sscanf(l, "wait %d", &g_wait) == 1) break;
            if (!strncmp(l, "shot ", 5)) { shot(l + 5); continue; }
            if (!strncmp(l, "open ", 5)) { strcpy(g_open, l + 5); break; }
            if (!strncmp(l, "size ", 5) && sscanf(l, "size %d %d", &x, &y) == 2) { free(g_px); g_w = x; g_h = y; g_px = calloc((size_t)(x * y), 4); g_in.key = 0x1F2; break; }
            printf("what is \"%s\"?\n", l); exit(2);
        }
    }
    g_in.mx = g_mx; g_in.my = g_my; g_in.inside = g_mx >= 0;
    *in = g_in;
    return 1;
}
static uint32_t *f_canvas(int32_t *w, int32_t *h) { if (w) *w = g_w; if (h) *h = g_h; return g_px; }
static void f_none(void) { }
static void f_int(int32_t a) { (void)a; }
static int32_t f_kev(int32_t *a, int32_t *b) { (void)a; (void)b; return 0; }
static void f_motion(int32_t *a, int32_t *b) { *a = *b = 0; }
static void f_theme(haven_theme_t *t)
{
    if (getenv("DARK")) { haven_theme_t d = { 0x15171C, 0x1D2027, 0x2A2E37, 0x101216, 0xE8EAEE, 0x9AA1AD, 0x363B46, 0x4C8DFF, 0xFFFFFF, 0x274060, 0xFFFFFF, 0xE5534B, 14, 8 }; *t = d; return; }
    haven_theme_t d = { 0xF4F6FA, 0xFFFFFF, 0xEEF1F6, 0xFFFFFF, 0x1B2230, 0x6B7486, 0xD5DAE3, 0x2F6FE4, 0xFFFFFF, 0xD6E4FC, 0x10203C, 0xC93A3A, 14, 8 };
    *t = d;
}
static void f_fill(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t c) { for (int j = y < 0 ? 0 : y; j < y + h && j < g_h; j++) for (int i = x < 0 ? 0 : x; i < x + w && i < g_w; i++) g_px[j * g_w + i] = c; }
static void f_round(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t c)
{
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) {
        int dx = i < r ? r - i : i >= w - r ? i - (w - r - 1) : 0, dy = j < r ? r - j : j >= h - r ? j - (h - r - 1) : 0;
        if (dx * dx + dy * dy <= r * r && x + i >= 0 && y + j >= 0 && x + i < g_w && y + j < g_h) g_px[(y + j) * g_w + x + i] = c;
    }
}
static const fui_face_t *ff(int size, int bold)
{
    const fui_face_t *b = 0;
    if (size <= 0) size = 14;
    for (int i = 0; i < FUI_NFACES; i++) if (fui_faces[i].bold == !!bold && (!b || abs(fui_faces[i].px - size) < abs(b->px - size))) b = &fui_faces[i];
    return b;
}
static int32_t f_text_w(const char *s, int32_t z, int32_t b) { const fui_face_t *f = ff(z, b); int w = 0; for (; *s; s++) if ((uint8_t)*s >= 32) w += f->g[(uint8_t)*s - 32].adv; return w; }
static int32_t f_text_h(int32_t z) { return ff(z, 0)->height; }
static void f_text(int32_t x, int32_t y, const char *s, int32_t z, int32_t b, uint32_t fg, uint32_t bg, int32_t maxw)
{
    const fui_face_t *f = ff(z, b);
    int x0 = x;
    for (; *s; s++) {
        if ((uint8_t)*s < 32) continue;
        const fui_glyph_t *g = &f->g[(uint8_t)*s - 32];
        if (maxw > 0 && x + g->adv > x0 + maxw) break;
        for (int j = 0; j < g->h; j++) for (int i = 0; i < g->w; i++) {
            int a = f->data[g->off + (uint32_t)(j * g->w + i)], X = x + g->bx + i, Y = y + g->by + j, v = 0;
            if (!a || X < 0 || Y < 0 || X >= g_w || Y >= g_h) continue;
            for (int k = 0; k < 24; k += 8) v |= ((int)(fg >> k & 255) * a + (int)(bg >> k & 255) * (255 - a)) / 255 << k;
            g_px[Y * g_w + X] = (uint32_t)v;
        }
        x += g->adv;
    }
}
static int hit(int x, int y, int w, int h) { return g_in.pressed && g_mx >= x && g_my >= y && g_mx < x + w && g_my < y + h; }
static int32_t f_button(int32_t x, int32_t y, int32_t w, int32_t h, const char *l, int32_t p, int32_t e)
{
    haven_theme_t t; f_theme(&t);
    f_round(x, y, w, h, 6, p ? t.accent : t.raised);
    f_text(x + (w - f_text_w(l, 0, 0)) / 2, y + (h - 19) / 2, l, 0, 0, !e ? t.muted : p ? t.on_accent : t.text, p ? t.accent : t.raised, w);
    return e && hit(x, y, w, h);
}
static int32_t f_toggle(int32_t x, int32_t y, int32_t w, int32_t h, const char *l, int32_t *on) { haven_theme_t t; f_theme(&t); f_text(x + 24, y, l, 0, 0, t.text, t.bg, w); f_round(x, y, 18, 18, 4, *on ? t.accent : t.border); if (hit(x, y, w, h)) { *on = !*on; return 1; } return 0; }
static int32_t f_field(int32_t x, int32_t y, int32_t w, int32_t h, char *b, int32_t cap, int32_t *f, const char *hint)
{
    haven_theme_t t; f_theme(&t);
    f_round(x, y, w, h, 6, t.border); f_round(x + 1, y + 1, w - 2, h - 2, 5, t.field);
    f_text(x + 8, y + (h - 19) / 2, *b ? b : hint, 0, 0, *b ? t.text : t.muted, t.field, w - 16);
    if (g_in.pressed) *f = hit(x, y, w, h);
    int n = (int)strlen(b), k = g_in.key;
    if (*f) f_fill(x + 9 + f_text_w(b, 0, 0), y + 6, 1, h - 12, t.text);
    if (!*f || k < 0) return 0;
    if (k == 8 && n) { b[n - 1] = 0; return 1; }
    if (k >= 32 && k < 256 && k != 127 && n + 1 < cap) { b[n] = (char)k; b[n + 1] = 0; return 1; }
    return k == 10 ? 2 : 0;
}
static int32_t f_list(int32_t x, int32_t y, int32_t w, int32_t h, const char *const *it, int32_t n, int32_t *s, int32_t *top, int32_t fo)
{
    haven_theme_t t; f_theme(&t); (void)fo;
    for (int i = *top; i < n && (i - *top + 1) * 26 <= h; i++) { int Y = y + (i - *top) * 26; uint32_t c = i == *s ? t.sel : t.panel; f_fill(x, Y, w, 26, c); f_text(x + 8, Y + 4, it[i], 0, 0, t.text, c, w - 10); if (hit(x, Y, w, 26)) { *s = i; return 1; } }
    return 0;
}
static void f_progress(int32_t x, int32_t y, int32_t w, int32_t h, int32_t p) { f_fill(x, y, w * p / 100, h, 0x2F6FE4); }
static int32_t f_menu(int32_t x, int32_t y, const char *const *it, int32_t n) { int r = take(g_menu, &g_nmenu); printf("menu at %d %d:", x, y); for (int i = 0; i < n; i++) printf(" [%s%s]", i == r ? "* " : "", it[i]); puts(""); return r < n ? r : -1; }
static int32_t f_dialog(const char *t, const char *s, const char *const *b, int32_t n) { int r = take(g_ans, &g_nans); printf("dialog \"%s\": %s", t, s); for (int i = 0; i < n; i++) printf(" [%s%s]", i == r ? "* " : "", b[i]); puts(""); return r; }
static void f_toast(const char *s, int32_t k) { printf("toast %d: %s\n", k, s); }
static void *f_alloc(uint32_t n) { return calloc(1, n); }
static uint32_t f_ms(void) { return g_ms; }
static void f_sleep(uint32_t n) { g_ms += n; }
static void f_date(haven_date_t *d) { haven_date_t v = { 2026, 12, 23, 12, 30, 0 }; *d = v; }
static uint32_t f_ent(void) { return (uint32_t)rand(); }
static const char *in_app(const char *n, int data) { static char p[600]; snprintf(p, sizeof p, "%s/%s", getenv(data ? "APPDATA" : "APPDIR") ? getenv(data ? "APPDATA" : "APPDIR") : ".", n); return p; }
static int32_t psize(const char *p) { FILE *f = fopen(p, "rb"); if (!f) return -1; fseek(f, 0, SEEK_END); int32_t n = (int32_t)ftell(f); fclose(f); return n; }
static int32_t pread_(const char *p, void *b, uint32_t c) { FILE *f = fopen(p, "rb"); if (!f) return -1; int32_t n = (int32_t)fread(b, 1, c, f); fclose(f); return n; }
static int32_t pwrite_(const char *p, const void *b, uint32_t n) { if (getenv("FULL")) return -1; FILE *f = fopen(p, "wb"); if (!f) return -1; int32_t k = (int32_t)fwrite(b, 1, n, f); fclose(f); return k; }
static int32_t f_fs(const char *n) { int32_t r = psize(in_app(n, 1)); return r >= 0 ? r : psize(in_app(n, 0)); }
static int32_t f_fr(const char *n, void *b, uint32_t c) { int32_t r = pread_(in_app(n, 1), b, c); return r >= 0 ? r : pread_(in_app(n, 0), b, c); }
static int32_t f_fw(const char *n, const void *b, uint32_t c) { return pwrite_(in_app(n, 1), b, c); }
static int32_t f_rm(const char *n) { return remove(in_app(n, 1)); }
static int32_t f_ls(int32_t i, char *n, int32_t c) { (void)i; (void)n; (void)c; return 0; }
static int32_t f_on(char *n, int32_t c) { (void)n; (void)c; return 0; }
static int32_t f_or(void *n, uint32_t c) { (void)n; (void)c; return 0; }
static int32_t f_copy(const char *s, int32_t n) { memcpy(g_clip, s, (size_t)n); g_clipn = n; g_clip[n] = 0; return 1; }
static int32_t f_paste(char *b, int32_t c) { int n = g_clipn < c - 1 ? g_clipn : c - 1; memcpy(b, g_clip, (size_t)n); b[n] = 0; return n; }
static void f_log(const char *s) { printf("log: %s\n", s); }
static void __attribute__((noreturn)) f_exit(int32_t c) { exit(c); }
static int32_t f_mods(void) { return g_mods; }
static void f_title(const char *s) { static char was[200]; if (strcmp(was, s)) { strncpy(was, s, 199); printf("title: %s\n", s); } }
static int32_t f_pick(int32_t save, const char *t, const char *e, char *p, int32_t cap)
{
    printf("pick %s \"%s\" (%s) from \"%s\"", save ? "save" : "open", t, e, p);
    if (!g_npick) { puts(": cancelled"); return 0; }
    snprintf(p, (size_t)cap, "%s", g_pick[0]);
    memmove(g_pick[0], g_pick[1], sizeof g_pick[0] * (size_t)--g_npick);
    printf(": %s\n", p);
    return p[0] != 0;
}
static int32_t f_op(char *p, int32_t cap) { if (!g_open[0]) return 0; snprintf(p, (size_t)cap, "%s", g_open); g_open[0] = 0; return 1; }

/* a sound card that only counts: what was handed over plays as the clock goes on */
static int g_rate; static int64_t g_wrote; static uint32_t g_since; static FILE *g_wav;
static int64_t played(void) { int64_t p = (int64_t)(g_ms - g_since) * g_rate / 1000; if (p > g_wrote) { g_since += (uint32_t)((p - g_wrote) * 1000 / g_rate); p = g_wrote; } return p; }
static int32_t f_aopen(int32_t r) { if (getenv("NOSOUND")) return 0; g_rate = r; g_wrote = 0; g_since = g_ms; if (!g_wav && getenv("SOUND")) g_wav = fopen(getenv("SOUND"), "wb"); return 1; }
static int32_t f_aq(void) { return g_rate ? (int32_t)(g_wrote - played()) : 0; }
static int32_t f_awrite(const int16_t *b, int32_t n) { if (!g_rate) return 0; int room = 16384 - f_aq(); if (n > room) n = room; if (g_wav) fwrite(b, 4, (size_t)n, g_wav); g_wrote += n; return n; }
static void f_aclose(void) { if (g_wav && g_rate) fseek(g_wav, -4L * f_aq(), SEEK_CUR); g_rate = 0; }
static int32_t f_preadat(const char *p, uint32_t off, void *b, uint32_t c) { FILE *f = fopen(p, "rb"); if (!f) return -1; fseek(f, (long)off, SEEK_SET); int32_t n = (int32_t)fread(b, 1, c, f); fclose(f); return n; }
static int g_full, g_ww, g_wh;
static int32_t f_isfull(void) { return g_full; }
static void f_fullscreen(int32_t on)
{
    if (!getenv("SCREEN") || !!on == g_full) return;
    if (on) { g_ww = g_w; g_wh = g_h; sscanf(getenv("SCREEN"), "%dx%d", &g_w, &g_h); } else { g_w = g_ww; g_h = g_wh; }
    g_full = !!on; free(g_px); g_px = calloc((size_t)(g_w * g_h), 4);
}

static haven_abi_t g_abi = {
    .abi = HAVEN_ABI, .size = sizeof(haven_abi_t), .frame = f_frame, .canvas = f_canvas, .present = f_none, .fullscreen = f_fullscreen, .key_event = f_kev, .mouse_motion = f_motion,
    .theme = f_theme, .fill = f_fill, .round = f_round, .text = f_text, .text_w = f_text_w, .text_h = f_text_h, .button = f_button, .toggle = f_toggle, .checkbox = f_toggle,
    .textfield = f_field, .list = f_list, .progress = f_progress, .menu = f_menu, .dialog = f_dialog, .toast = f_toast, .mem_alloc = f_alloc, .mem_free = free,
    .ms = f_ms, .sleep = f_sleep, .date = f_date, .entropy = f_ent, .file_size = f_fs, .file_read = f_fr, .file_write = f_fw, .file_remove = f_rm, .file_list = f_ls,
    .opened_name = f_on, .opened_read = f_or, .copy = f_copy, .paste = f_paste, .log = f_log, .exit = f_exit,
    .pointer = f_int, .mods = f_mods, .title = f_title, .pick_file = f_pick, .path_size = psize, .path_read = pread_, .path_write = pwrite_, .opened_path = f_op,
    .audio_open = f_aopen, .audio_write = f_awrite, .audio_queued = f_aq, .audio_close = f_aclose, .path_read_at = f_preadat, .is_fullscreen = f_isfull };
void *hv_load(const char *n, int *size) { int k = f_fs(n); char *b = k < 0 ? 0 : malloc((size_t)k + 1); if (b) { f_fr(n, b, (uint32_t)k); b[k] = 0; if (size) *size = k; } return b; }
void hv_textf(int x, int y, int z, int b, uint32_t fg, uint32_t bg, const char *f, ...) { char t[500]; va_list ap; va_start(ap, f); vsnprintf(t, sizeof t, f, ap); va_end(ap); hv_text(x, y, t, z, b, fg, bg); }
void hv_text_center(int x, int y, int w, const char *t, int z, int b, uint32_t fg, uint32_t bg) { hv_text(x + (w - hv_text_w(t, z, b)) / 2, y, t, z, b, fg, bg); }
#ifndef OWN_CIRCLE
void hv_circle(int x, int y, int r, uint32_t c) { f_round(x - r, y - r, 2 * r, 2 * r, r, c); }
#endif
#ifndef TOOL
int app_main(void);
int main(void)
{
    hv_sys = &g_abi;
    if (getenv("SIZE")) sscanf(getenv("SIZE"), "%dx%d", &g_w, &g_h);
    g_px = calloc((size_t)(g_w * g_h), 4);
    g_steps = fopen(getenv("STEPS") ? getenv("STEPS") : "/dev/stdin", "r");
    return g_steps ? app_main() : 2;
}
#else
void host_init(void) { hv_sys = &g_abi; g_steps = stdin; }
#endif

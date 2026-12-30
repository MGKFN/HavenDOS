/* Retro PC for HavenDOS: old operating systems, on emulated PCs.
 *
 * Until 0.9.21.6 this was a part of the system (shell/retro.c). Kyan wanted
 * it as a package, so that it can be improved without a new HavenDOS.
 *
 * The PCs are github.com/MGKFN/RetroPC's, copied here by tools/sync_emu.py:
 * cpu86.c and pcbios.c, an 8086 to 386 in real mode with a BIOS, which boots
 * floppies; cpu386.c and pc386.c, a 386 that starts a 32-bit kernel the way
 * GRUB did; vgacard.c, the VGA in both. This file is the rest: the shelf,
 * the screen, the keys, the mouse, saving.
 *
 * They never see a real disk. A floppy is a file in memory, the hard disk
 * is a file in the app's DATA folder.
 *
 * Files. With the app: NAME.img, a floppy; NAME.elf and NAME.cfg, a kernel
 * and its boot menu; NAME.png, its picture on the shelf. In DATA: NAME.img,
 * a floppy that was written to (it is found before the one that came with
 * the app) or that the person added, then with NAME.nam, its name; and
 * NAME.hdd, the pretend hard disk. */
#include <haven.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pcbios.h"
#include "pc386.h"

static unsigned char g_font[256 * 16], g_font8[256 * 8];

#define FD_MAX   2949120u                  /* a 2.88 MB floppy, the biggest there is */
#define ISO_MAX  (48 * 1024 * 1024)
#define MEM386   (16u * 1024 * 1024)
#define SLICE_MS 11                        /* of the 16 one picture has */

/* ── the shelf ───────────────────────────────────────────────────── */

typedef struct { char base[9], title[40]; const char *what, *about; int kernel, own; hv_image *pic; } os_t;
static const struct { const char *base, *title, *what, *about; int kernel; } BUILTIN[] = {
    { "freedos",  "FreeDOS",         "DOS, with five games",            "A DOS that is still made today. Type INVADERS, BLKDROP, SUDOKU86, SENET or ZMIY to play.", 0 },
    { "elks",     "ELKS 0.9.2",      "Linux for the 8086",              "Log in as nxstart for the desktop, or as root for a shell; paint is in there.", 0 },
    { "mikeos",   "MikeOS 4.7",      "Written in assembly",             "A small system to learn from, with an editor, BASIC and games.", 0 },
    { "kdos11b",  "K-DOS Beta 1.1b", "Tech Haven, 2022",                "Where HavenDOS began: the first build that survived. Log in as admin, password 1234.", 0 },
    { "bootos31", "BOOT OS 0.3.1",   "Tech Haven, 32-bit",              "The line that became HavenDOS. Log in as bootos, password 1234. Choose Mode13h for its graphics desktop; its letters are mirrored there.", 1 },
    { "bootos50", "BOOT OS 0.5.0",   "Tech Haven, 32-bit",              "Its banner still says v0.3.0. Log in as bootos, password 1234.", 1 },
    { "bootos52", "BOOT OS 0.5.2",   "Tech Haven, 32-bit",              "Hashed passwords, the last before the new name. Log in as bootos, password 1234.", 1 },
};
#define NBUILTIN ((int)(sizeof BUILTIN / sizeof BUILTIN[0]))
#define MAXOS 64
static os_t g_os[MAXOS];
static int g_n;

static char *file_of(const char *base, const char *ext)
{
    static char f[2][16];
    static int k;
    k ^= 1;
    snprintf(f[k], sizeof f[k], "%s.%s", base, ext);
    return f[k];
}
static int by_title(const void *a, const void *b) { return strcasecmp(((const os_t *)a)->title, ((const os_t *)b)->title); }
static int find(const char *base) { for (int i = 0; i < g_n; i++) if (!strcmp(g_os[i].base, base)) return i; return -1; }
/* A .nam file: the title on the shelf, and on two more lines which file it
   came from: its name and a sum of what was in it. The sum is 0 for one
   that came along from the old Retro PC. */
static uint32_t sum_of(const uint8_t *p, uint32_t n)
{
    uint32_t h = 2166136261u ^ n;
    for (uint32_t i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u;
    return h ? h : 1;
}
static void nam_read(const char *base, char *title, char *from, uint32_t *sum)      /* 40 characters each */
{
    char b[120], *l[3] = { b, "", "" };
    int n = hv_read(file_of(base, "nam"), b, sizeof b - 1), k = 1;
    b[n > 0 ? n : 0] = 0;
    for (char *p = b; *p && k < 3; p++) if (*p == '\n') { *p = 0; l[k++] = p + 1; }
    snprintf(title, 40, "%s", l[0]);
    if (from) snprintf(from, 40, "%s", k > 1 ? l[1] : l[0]);
    if (sum) *sum = k > 2 ? (uint32_t)strtoul(l[2], 0, 16) : 0;
}
static int nam_write(const char *base, const char *title, const char *from, uint32_t sum)
{
    char b[120];
    int n = snprintf(b, sizeof b, "%s\n%s\n%08x", title, from, (unsigned)sum);
    return hv_write(file_of(base, "nam"), b, (uint32_t)n) == n;
}
static void shelf(void)
{
    if (!g_n) for (int i = 0; i < NBUILTIN; i++) {
        os_t *o = &g_os[g_n++];
        strcpy(o->base, BUILTIN[i].base); strcpy(o->title, BUILTIN[i].title);
        o->what = BUILTIN[i].what; o->about = BUILTIN[i].about; o->kernel = BUILTIN[i].kernel;
        o->pic = hv_image_load(file_of(o->base, "png"));
    }
    g_n = NBUILTIN;
    char f[48];
    for (int i = 0; g_n < MAXOS && hv_sys->file_list(i, f, sizeof f); i++) {
        int k = (int)strlen(f);
        if (k < 5 || k > 12 || strcasecmp(f + k - 4, ".nam")) continue;
        os_t *o = &g_os[g_n];
        memset(o, 0, sizeof *o);
        for (int j = 0; j < k - 4; j++) o->base[j] = f[j] >= 'A' && f[j] <= 'Z' ? (char)(f[j] + 32) : f[j];
        if (find(o->base) >= 0) continue;
        nam_read(o->base, o->title, 0, 0);
        if (!o->title[0]) strcpy(o->title, o->base);
        o->what = "Added by you"; o->about = "A floppy you added. What it writes stays on this copy of it.";
        o->own = 1; g_n++;
    }
    qsort(g_os + NBUILTIN, (size_t)(g_n - NBUILTIN), sizeof g_os[0], by_title);
}
static int changed(const os_t *o)                  /* is there anything to start over from */
{
    char f[48], a[16], b[16];
    snprintf(a, sizeof a, "%s", file_of(o->base, "img")); snprintf(b, sizeof b, "%s", file_of(o->base, "hdd"));
    for (int i = 0; hv_sys->file_list(i, f, sizeof f); i++)
        if (!strcasecmp(f, b) || (!o->own && !strcasecmp(f, a))) return 1;
    return 0;
}

/* ── the screen ──────────────────────────────────────────────────── */

/* The old PC's picture, w x h, and that picture in the window's size. Only
   the lines that changed are scaled again. */
static uint32_t g_pic[VGA_MAX_W * VGA_MAX_H], g_was[VGA_MAX_W * VGA_MAX_H];
static uint8_t  g_px[VGA_MAX_W * VGA_MAX_H], g_new[VGA_MAX_H];
static int      g_w = 640, g_h = 400;
static uint32_t *g_out;
static int      g_ow, g_oh, g_sw, g_sh, g_outcap;
static uint16_t g_cx[4096], g_cf[4096];
static int      g_x0, g_y0;                /* where it is in the window */

/* how far between two of the old pixels the window's pixel i is: sharp, with
   an edge no wider than one of the window's own */
static int at(int i, int to, int from, int *part)
{
    int64_t p = ((int64_t)(2 * i + 1) * from * 256 / to - 256) / 2;
    if (p < 0) p = 0;
    int k = (int)(p >> 8), f = (int)(p & 255);
    if (to > from) { f = (f - 128) * to / from + 128; f = f < 0 ? 0 : f > 256 ? 256 : f; }
    if (k >= from - 1) { k = from - 1; f = 0; }
    *part = f;
    return k;
}
static inline uint32_t mix(uint32_t a, uint32_t b, uint32_t f)
{
    if (!f || a == b) return a;
    uint32_t rb = ((a & 0xff00ff) * (256 - f) + (b & 0xff00ff) * f) >> 8 & 0xff00ff;
    uint32_t g = ((a & 0x00ff00) * (256 - f) + (b & 0x00ff00) * f) >> 8 & 0x00ff00;
    return rb | g;
}
static void show(void)
{
    int cw, ch;
    uint32_t *cv = hv_canvas(&cw, &ch);
    if (!cv || cw < 32 || ch < 32) return;
    int bw = 640, bh = g_h > 400 || g_h == 240 ? 480 : 400, ow = cw, oh = cw * bh / bw;
    if (oh > ch) { oh = ch; ow = ch * bw / bh; }
    if (ow > 4096) { ow = 4096; oh = ow * bh / bw; }
    if (ow * oh > g_outcap) { free(g_out); g_outcap = ow * oh; g_out = malloc((size_t)g_outcap * 4); g_ow = 0; if (!g_out) { g_outcap = 0; return; } }
    int all = ow != g_ow || oh != g_oh || g_w != g_sw || g_h != g_sh;
    if (all) {
        g_ow = ow; g_oh = oh; g_sw = g_w; g_sh = g_h;
        for (int x = 0; x < ow; x++) { int f; g_cx[x] = (uint16_t)at(x, ow, g_w, &f); g_cf[x] = (uint16_t)f; }
    }
    for (int y = 0; y < g_h; y++) {
        g_new[y] = all || memcmp(g_pic + y * g_w, g_was + y * g_w, (size_t)g_w * 4);
        if (g_new[y]) memcpy(g_was + y * g_w, g_pic + y * g_w, (size_t)g_w * 4);
    }
    int last = -1;                          /* the line of g_out made from last with nothing mixed in */
    for (int y = 0; y < oh; y++) {
        int f, sy = at(y, oh, g_h, &f), sy2 = f ? sy + 1 : sy;
        uint32_t *d = g_out + y * ow;
        if (g_new[sy] || g_new[sy2]) {
            const uint32_t *a = g_pic + sy * g_w, *b = g_pic + sy2 * g_w;
            if (!f && last == sy) memcpy(d, d - ow, (size_t)ow * 4);
            else for (int x = 0; x < ow; x++) {
                int k = g_cx[x], k2 = g_cf[x] ? k + 1 : k;
                uint32_t p = mix(a[k], a[k2], g_cf[x]);
                d[x] = f ? mix(p, mix(b[k], b[k2], g_cf[x]), (uint32_t)f) : p;
            }
        }
        last = f ? -1 : sy;
    }
    g_x0 = (cw - ow) / 2; g_y0 = (ch - oh) / 2;
    hv_fill(0, 0, cw, g_y0, 0); hv_fill(0, g_y0 + oh, cw, ch - g_y0 - oh, 0);
    hv_fill(0, g_y0, g_x0, oh, 0); hv_fill(g_x0 + ow, g_y0, cw - g_x0 - ow, oh, 0);
    for (int y = 0; y < oh; y++) memcpy(cv + (g_y0 + y) * cw + g_x0, g_out + y * ow, (size_t)ow * 4);
}

static uint32_t dac(const vga_t *v, int i)          /* text colour i, by the card's own palette */
{
    const uint8_t *c = v->dac + (v->attr[i & 15] & 0x3F) * 3;
    return (uint32_t)(c[0] * 255 / 63) << 16 | (uint32_t)(c[1] * 255 / 63) << 8 | (uint32_t)(c[2] * 255 / 63);
}
static void text(const vga_t *v, const uint8_t *cells, int cols, int rows, int H, int cx, int cy, int cursor)
{
    uint32_t ms = hv_ms(), pal[16];
    int blink = v->attr[0x10] & 8, dbl = cols == 40 ? 2 : 1;
    for (int i = 0; i < 16; i++) pal[i] = dac(v, i);
    g_w = 640; g_h = 400;
    memset(g_pic + 400 / H * H * 640, 0, (size_t)(400 % H) * 640 * 4);
    for (int y = 0; y < 400 / H; y++) for (int x = 0; x < 80; x++) {
        int c = 0, a = 7;
        if (y < rows && x / dbl < cols) { const uint8_t *p = cells + (y * cols + x / dbl) * 2; c = p[0]; a = p[1]; }
        uint32_t fg = pal[a & 15], bg = pal[blink ? a >> 4 & 7 : a >> 4];
        if (blink && (a & 0x80) && ms / 533 & 1) fg = bg;
        const unsigned char *g = H == 8 ? g_font8 + c * 8 : g_font + c * 16 + (H == 14);
        int on = cursor && x / dbl == cx && y == cy && !(ms / 266 & 1);
        for (int r = 0; r < H; r++) {
            uint32_t *d = g_pic + (y * H + r) * 640 + x * 8;
            unsigned b = on && r >= H - 3 && r < H - 1 ? 255 : g[r];
            if (dbl == 2 && b) { unsigned h = x & 1 ? b & 15 : b >> 4, w = 0; for (int i = 0; i < 4; i++) if (h & 8 >> i) w |= 0xC0u >> i * 2; b = w; }
            for (int i = 0; i < 8; i++) d[i] = b & 0x80 >> i ? fg : bg;
        }
    }
}
static void graphics(const vga_t *v, const uint8_t *b8000)
{
    uint32_t pal[256];
    vga_size(v, &g_w, &g_h);
    vga_draw(v, b8000, g_px, pal);
    for (int i = 0; i < g_w * g_h; i++) g_pic[i] = pal[g_px[i]];
}

/* ── the two PCs, one way to use them ────────────────────────────── */

static pc_t     g_pc;                      /* the 8086 with a BIOS */
static pc386_t  g_386;
static int      g_is386;
static uint8_t *g_mem, *g_fd, *g_hd;

static uint32_t t_ms(void *c) { (void)c; return hv_ms(); }
static void t_rtc(void *c, int *y, int *mo, int *d, int *h, int *mi, int *s)
{
    hv_date t = hv_now();
    (void)c;
    *y = t.year; *mo = t.month; *d = t.day; *h = t.hour; *mi = t.minute; *s = t.second;
}
static const pc_host_t    H86  = { t_ms, t_rtc };
static const pc386_host_t H386 = { t_ms, t_rtc };

static void pc_picture(void)
{
    if (g_is386) {
        pc386_screen_t s;
        pc386_screen(&g_386, &s);
        if (s.graphics) graphics(&g_386.vga, g_386.mem + 0xB8000);
        else text(&g_386.vga, s.cells, s.cols, s.rows, 16, s.cx, s.cy, s.cursor_on);
    } else {
        pc_screen_t s;
        pc_screen(&g_pc, &s);
        if (!s.text) graphics(&g_pc.vga, g_pc.mem + 0xB8000);
        else text(&g_pc.vga, s.cells, s.cols, s.rows, s.charh, s.cx, s.cy, s.cursor_on);
    }
}
static void scan(int code, int down) { if (g_is386) pc386_scan(&g_386, code, down); else pc_scan(&g_pc, code, down); }

/* The keys. Those that are the same on every keyboard go in as they are,
   down and up, so that a game sees them held; a character goes in as the
   character, so that it is the one on this PC's own keyboard. With Ctrl or
   Alt the key itself again. 1: F4, leave. */
static int g_held;                         /* Ctrl 2, Alt 4 */
static int same_everywhere(int c) { return c >= 0x80 || c <= 1 || c == HV_SC_BACK || c == HV_SC_TAB || c == HV_SC_ENTER || c == HV_SC_SPACE || c == HV_SC_LCTRL || c == HV_SC_LSHIFT || c == HV_SC_RSHIFT || c == HV_SC_LALT || (c >= HV_SC_F1 && c <= HV_SC_F1 + 9) || (c >= 0x47 && c <= 0x53); }
static uint8_t g_sent[256];                /* went in going down: it comes up too, whatever is held by then */
static int keys(const hv_input *in)
{
    for (int c, d; hv_key_event(&c, &d);) {
        if (c == HV_SC_RALT || c == HV_SC_F11 || c == HV_SC_F12 || (c & 0x7F) >= 0x59) continue;   /* AltGr is for the character it makes */
        if (c == HV_SC_F1 + 3) { if (d) return 1; continue; }
        if (c == HV_SC_LCTRL || c == HV_SC_RCTRL) g_held = d ? g_held | 2 : g_held & ~2;
        if (c == HV_SC_LALT) g_held = d ? g_held | 4 : g_held & ~4;
        c &= 255;
        if (d ? same_everywhere(c) || g_held : g_sent[c]) { scan(c, d); g_sent[c] = (uint8_t)d; }
    }
    if (in->key > 32 && in->key < 127 && !g_held) { if (g_is386) pc386_key(&g_386, in->key); else pc_key(&g_pc, in->key); }
    return in->key == HV_KEY_F1 + 3;
}

/* The mouse. The old PC only hears how far it moved, so its arrow and ours
   drift apart; at an edge of the picture it gets a push into its own edge,
   and they are together again. */
static void mouse(const hv_input *in, int fresh)
{
    static int lx, ly, rx, ry;
    int on = g_is386 ? pc386_mouse_on(&g_386) : pc_mouse_on(&g_pc), b = in->down ? 1 : 0;
    if (hv_has(3)) b = hv_sys->buttons() & 7;
    if (!in->inside) b = 0;
    int x = in->mx - g_x0, y = in->my - g_y0, over = in->inside && x >= 0 && y >= 0 && x < g_ow && y < g_oh;
    hv_pointer(on && over ? HV_PTR_HIDDEN : HV_PTR_ARROW);
    if (!g_ow || !g_oh) return;
    x = x < 0 ? 0 : x >= g_ow ? g_ow - 1 : x; y = y < 0 ? 0 : y >= g_oh ? g_oh - 1 : y;
    if (fresh || !on) { lx = x; ly = y; rx = ry = 0; }
    rx += (x - lx) * g_w; ry += (y - ly) * g_h;
    int dx = rx / g_ow, dy = ry / g_oh;
    rx -= dx * g_ow; ry -= dy * g_oh;
    if (x != lx) { if (x == 0) dx -= g_w; if (x == g_ow - 1) dx += g_w; }
    if (y != ly) { if (y == 0) dy -= g_h; if (y == g_oh - 1) dy += g_h; }
    lx = x; ly = y;
    if (!on) return;
    if (g_is386) pc386_mouse(&g_386, dx, dy, b); else pc_mouse(&g_pc, dx, dy, b);
}

/* A panel over the old PC once it has stopped. 1 start again, 2 leave */
static int stopped_panel(const hv_input *in, const char *l1, const char *l2)
{
    hv_theme t = hv_get_theme();
    int w = hv_width(), lh = hv_text_h(0), pw = 460, ph = 4 * lh + 96, x, y;
    if (pw > w - 20) pw = w - 20;
    x = (w - pw) / 2; y = (hv_height() - ph) / 2;
    hv_round(x - 1, y - 1, pw + 2, ph + 2, t.radius + 7, t.border);
    hv_round(x, y, pw, ph, t.radius + 6, t.panel);
    hv_text(x + 20, y + 18, "The old PC has stopped", 0, 1, t.text, t.panel);
    hv_text_max(x + 20, y + 24 + lh, l1, 0, 0, t.text, t.panel, pw - 40);
    hv_text_max(x + 20, y + 28 + 2 * lh, l2, 0, 0, t.muted, t.panel, pw - 40);
    int by = y + ph - lh - 34;
    if (hv_button(x + pw - 140, by, 120, lh + 14, "Start again", 1) || in->key == 'r' || in->key == 'R' || in->key == HV_KEY_ENTER) return 1;
    if (hv_button(x + pw - 270, by, 120, lh + 14, "Back", 0) || in->key == HV_KEY_ESC || in->key == HV_KEY_F1 + 3) return 2;
    return 0;
}

/* Runs what was booted. 0 it was left, 1 start it again, -1 the window closed */
static int run_pc(void)
{
    hv_input in;
    int stopped = 0, fresh = 1;
    char why[100] = "", what[100] = "";
    for (int c, d; hv_key_event(&c, &d);) ;             /* the Enter that started it */
    g_held = 0; g_sw = 0; memset(g_sent, 0, sizeof g_sent);
    while (hv_tick(&in)) {
        if (!stopped) {
            if (keys(&in)) { hv_pointer(HV_PTR_ARROW); return 0; }
            mouse(&in, fresh); fresh = 0;
            int r;
            uint32_t t0 = hv_ms();
            do r = g_is386 ? pc386_run(&g_386, 200000) : pc_run(&g_pc, 100000);
            while (r == (g_is386 ? X86_BUDGET : EMU_BUDGET) && hv_ms() - t0 < SLICE_MS);
            if (g_is386) {
                if (r == X86_FAULT || r == X86_HALT || r == PC386_STOPPED) {
                    stopped = 1;
                    snprintf(why, sizeof why, "%s", r == X86_FAULT ? g_386.notice : r == X86_HALT ? "It halted the processor: it has finished." : g_386.stop == 1 ? "It restarted the PC." : "It switched the PC off.");
                    if (r == X86_FAULT) snprintf(what, sizeof what, "At %08x.", (unsigned)g_386.cpu.fault_eip);
                }
            } else if (r == EMU_FAULT || r == EMU_HALT || r == PC_STOPPED) {
                stopped = 1;
                snprintf(why, sizeof why, "%s", r == EMU_FAULT ? g_pc.cpu.fault_why : r == EMU_HALT ? "It halted the processor: it has finished." : g_pc.notice);
                if (r == EMU_FAULT) snprintf(what, sizeof what, "At %04X:%04X, bytes %02X %02X %02X.", g_pc.cpu.fault_cs, g_pc.cpu.fault_ip, g_pc.cpu.fault_op[0], g_pc.cpu.fault_op[1], g_pc.cpu.fault_op[2]);
            }
            pc_picture();
            if (stopped) hv_log("Retro PC: stopped: %s %s", why, what);
        }
        show();
        if (stopped) {
            hv_pointer(HV_PTR_ARROW);
            int a = stopped_panel(&in, why, what);
            if (a) return a == 1;
            hv_sleep(20);
        }
    }
    return -1;
}

/* ── a floppy ────────────────────────────────────────────────────── */

/* 0 back to the shelf, -1 the window was closed. keep: the name its changes
   are saved under, or 0. The image is freed. */
static int run_floppy(const char *title, const char *keep, uint8_t *img, uint32_t n)
{
    int r = 0;
    uint32_t cap = n > PC_FD_BYTES ? FD_MAX : PC_FD_BYTES;
    if (n > FD_MAX) { free(img); hv_message(title, "This image is bigger than a 2.88 MB floppy."); return 0; }
    g_is386 = 0;
    g_mem = malloc(EMU86_MEM); g_fd = calloc(1, cap); g_hd = calloc(1, PC_HD_BYTES);
    if (!g_mem || !g_fd || !g_hd) hv_message(title, "Not enough memory.");
    else {
        memcpy(g_fd, img, n);
        if (keep && hv_file_size(file_of(keep, "hdd")) == (int)PC_HD_BYTES) hv_read(file_of(keep, "hdd"), g_hd, PC_HD_BYTES);
        pc_init(&g_pc, g_mem, &H86, 0, g_fd, cap, n, g_hd, PC_HD_BYTES);
        hv_title(title);
        do {
            if (pc_boot(&g_pc)) { hv_message(title, g_pc.notice[0] ? g_pc.notice : "This image does not boot."); r = 0; break; }
            r = run_pc();
        } while (r == 1);
        if (keep) {
            static const char *const again[2] = { "Try again", "Don't save" };
            int fd = memcmp(g_fd, img, n) != 0, hd = g_pc.hd_dirty;
            for (;;) {
                if (fd && hv_write(file_of(keep, "img"), g_fd, n) == (int)n) fd = 0;
                if (hd && hv_write(file_of(keep, "hdd"), g_hd, PC_HD_BYTES) == (int)PC_HD_BYTES) hd = 0;
                if (!fd && !hd) break;
                if (hv_dialog("Its disk could not be saved", "Is this PC's disk full? Make some room, then try again. What was written this time is lost otherwise.", again, 2) != 0) break;
            }
        }
        hv_title("Retro PC");
    }
    free(g_mem); free(g_fd); free(g_hd); free(img);
    g_mem = g_fd = g_hd = 0;
    return r;
}

/* ── a 32-bit kernel, or a CD with one ───────────────────────────── */

/* GRUB's menu. The entry, -1 back, -2 the window was closed */
static int pick_entry(const char *title, const pc386_entry_t *e, int n)
{
    static const char *item[PC386_ENTRY_MAX];
    static char line[PC386_ENTRY_MAX][96];
    hv_input in;
    int sel = 0, top = 0, again = 1;
    for (int i = 0; i < n; i++) {
        int gfx = strstr(e[i].args, "gfx=mode13") || strstr(e[i].args, "gfx=vesa");
        snprintf(line[i], sizeof line[i], "%s%s", e[i].title[0] ? e[i].title : e[i].path, e[i].mb2 ? "   (64-bit)" : gfx && !strstr(e[i].title, "ode13") ? "   (graphics)" : "");
        item[i] = line[i];
    }
    for (int i = 0; i < n; i++) if (!e[i].mb2 && strstr(e[i].args, "gfx=text") && !strstr(e[i].args, "mode=safe")) { sel = i; break; }
    while (again ? hv_poll(&in) : hv_frame(&in)) {
        again = 0;
        hv_theme t = hv_get_theme();
        int w = hv_width(), h = hv_height(), lh = hv_text_h(0), pad = 20, y = pad + hv_text_h(28) + lh + 22, by = h - lh - 34;
        hv_clear(t.bg);
        hv_text_max(pad, pad, title, 28, 1, t.text, t.bg, w - 2 * pad);
        hv_text_max(pad, pad + hv_text_h(28) + 4, "Its own boot menu, as GRUB showed it", 0, 0, t.muted, t.bg, w - 2 * pad);
        int go = hv_list(pad, y, w - 2 * pad, by - y - 14, item, n, &sel, &top);
        if (hv_button(w - pad - 120, by, 120, lh + 14, "Start", 1) || in.key == HV_KEY_ENTER) go = 1;
        if (hv_button(w - pad - 250, by, 120, lh + 14, "Back", 0) || in.key == HV_KEY_ESC) return -1;
        hv_text_max(pad, by + 7, "F4 leaves a running PC", 0, 0, t.muted, t.bg, w - 2 * pad - 270);
        if (go && sel >= 0 && sel < n) {
            if (!e[sel].mb2) return sel;
            hv_message(title, "That is a 64-bit kernel. Retro PC's 386 can't run it yet.");
            again = 1;
        }
    }
    return -2;
}
/* kernel and cfg, or iso */
static int run_kernel(const char *title, const uint8_t *k, int kn, const char *cfg, int cn, const uint8_t *iso, uint32_t in)
{
    static pc386_entry_t e[PC386_ENTRY_MAX];
    const char *why = "It has no boot menu.";
    int n = iso ? pc386_iso_menu(iso, in, e, PC386_ENTRY_MAX, &why) : pc386_cfg_menu(cfg, cn, e, PC386_ENTRY_MAX, &why), r = 0;
    if (n <= 0) { hv_message(title, why); return 0; }
    int i = pick_entry(title, e, n);
    if (i < 0) return i == -2 ? -1 : 0;
    g_is386 = 1;
    g_mem = malloc(MEM386);
    if (!g_mem) { hv_message(title, "Not enough memory: this PC needs 16 MB for itself."); return 0; }
    hv_title(title);
    do {
        memset(g_mem, 0, MEM386);
        pc386_init(&g_386, g_mem, MEM386, &H386, 0);
        if (iso ? pc386_boot(&g_386, iso, in, &e[i]) : pc386_boot_kernel(&g_386, k, kn, &e[i])) { hv_message(title, g_386.notice); r = 0; break; }
        r = run_pc();
    } while (r == 1);
    hv_title("Retro PC");
    free(g_mem); g_mem = 0;
    return r;
}

static int start(const os_t *o)
{
    int n = 0, cn = 0, r = 0;
    uint8_t *f = hv_load(file_of(o->base, o->kernel ? "elf" : "img"), &n);
    if (!f || n <= 0) { free(f); hv_message(o->title, "Its file could not be read."); return 0; }
    hv_log("Retro PC: starting %s", o->base);
    if (!o->kernel) return run_floppy(o->title, o->base, f, (uint32_t)n);
    char *cfg = hv_load(file_of(o->base, "cfg"), &cn);
    if (cfg) r = run_kernel(o->title, f, n, cfg, cn, 0, 0);
    free(cfg); free(f);
    return r;
}

/* ── the person's own ────────────────────────────────────────────── */

static int titled(const char *t) { for (int i = 0; i < g_n; i++) if (!strcasecmp(g_os[i].title, t)) return 1; return 0; }

/* The old Retro PC kept a hard disk for an image on a stick too, without the
   image. HavenDOS 0.9.21.7 brings it along as x.old: the disk, and behind it
   the image's name (shell/applib.c). It belongs to the first one opened. */
static void old_disk(const char *old, const char *base, const char *from)
{
    int n = 0, k = (int)strlen(from);
    if (hv_file_size(old) != (int)PC_HD_BYTES + k) return;
    uint8_t *d = hv_load(old, &n);
    if (d && n == (int)PC_HD_BYTES + k && !strncasecmp((char *)d + PC_HD_BYTES, from, (size_t)k) &&
        hv_write(file_of(base, "hdd"), d, PC_HD_BYTES) == (int)PC_HD_BYTES) hv_delete(old);
    free(d);
}

/* A file they opened. A floppy goes on the shelf and starts; a CD starts
   from where it is. Like start(). */
static int open_path(const char *path)
{
    const char *name = strrchr(path, '/');
    name = name ? name + 1 : path;
    int n = hv_path_size(path), k = (int)strlen(name), iso = k > 4 && !strcasecmp(name + k - 4, ".iso");
    if (n <= 0) { hv_message("Retro PC", "That file could not be read."); return 0; }
    if (n > (iso ? ISO_MAX : (int)FD_MAX)) { hv_message(name, iso ? "This CD is over 48 MB. Retro PC keeps a whole CD in memory." : "This image is bigger than a 2.88 MB floppy. Hard disk images don't work yet."); return 0; }
    uint8_t *f = malloc((size_t)n);
    if (!f || hv_path_read(path, f, (uint32_t)n) != n) { free(f); hv_message(name, f ? "That file could not be read." : "Not enough memory for it."); return 0; }
    if (iso) { int r = run_kernel(name, 0, 0, 0, 0, f, (uint32_t)n); free(f); return r; }
    if (n < 512 || f[510] != 0x55 || f[511] != 0xAA) { free(f); hv_message(name, "This is not a boot floppy: its first sector has no boot mark."); return 0; }
    char base[9] = "";
    k = 0;
    for (int i = 0; name[i] && name[i] != '.' && k < 8; i++) {
        char c = name[i] >= 'A' && name[i] <= 'Z' ? (char)(name[i] + 32) : name[i];
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) base[k++] = c;
    }
    base[k] = 0;
    if (!k) strcpy(base, "floppy");
    char title[40];
    snprintf(title, sizeof title, "%s", name);
    char *dot = strrchr(title, '.');
    if (dot && dot != title) *dot = 0;
    /* the same file opened again: it goes on with what it wrote. Another file
       may have the same name. */
    char from[40], t2[40], name2[40];
    uint32_t sum = sum_of(f, (uint32_t)n), s2;
    snprintf(from, sizeof from, "%s", title);
    for (int i = NBUILTIN; i < g_n; i++) {
        nam_read(g_os[i].base, t2, name2, &s2);
        if (strcasecmp(name2, from)) continue;
        int same = s2 == sum;
        if (!s2) {
            static const char *const which[3] = { "Start that one", "Add this one", "Cancel" };
            int a = hv_dialog(title, "One of that name is on the shelf, from the old Retro PC. Start that one, or add this file as another?", which, 3);
            if (a != 0 && a != 1) { free(f); return 0; }
            same = a == 0;
        }
        if (same) { if (!s2) nam_write(g_os[i].base, t2, name2, sum); free(f); return start(&g_os[i]); }      /* asked once */
    }
    for (int t = 2; titled(title) && t < 100; t++) snprintf(title, sizeof title, "%.32s (%d)", from, t);
    char old[16];
    snprintf(old, sizeof old, "%s", file_of(base, "old"));
    for (int t = 2; find(base) >= 0 && t < 100; t++) {
        k = (int)strlen(base);
        if (t > 2) k -= t > 10 ? 2 : 1;
        if (k > 6) k = 6;
        snprintf(base + k, sizeof base - (size_t)k, "%d", t);
    }
    int kept = g_n < MAXOS && hv_write(file_of(base, "img"), f, (uint32_t)n) == n && nam_write(base, title, from, sum);
    if (!kept) { hv_delete(file_of(base, "img")); hv_toast("No room to keep it: it runs this once"); return run_floppy(title, 0, f, (uint32_t)n); }
    old_disk(old, base, from);
    shelf();
    return run_floppy(title, base, f, (uint32_t)n);
}
static void start_over(const os_t *o)
{
    static const char *const yes[2] = { "Start over", "Cancel" }, *const rem[2] = { "Remove", "Cancel" };
    char m[140];
    snprintf(m, sizeof m, o->own ? "Take %s off the shelf, with everything saved on its disks?" : "Put %s back as it was at first? What was saved on its disks goes.", o->title);
    if (hv_dialog(o->own ? "Remove from the shelf" : "Start over", m, o->own ? rem : yes, 2) != 0) return;
    static const char *const E[3] = { "img", "hdd", "nam" };
    for (int i = 0; i < 3; i++) hv_delete(file_of(o->base, E[i]));      /* only what is in DATA */
    shelf();
}

/* ── the shelf on the screen ─────────────────────────────────────── */

#define PW 200
#define PH 125
static void draw_card(const os_t *o, int x, int y, int w, int h, int on, int hot, const hv_theme *t)
{
    uint32_t bg = hot ? t->raised : t->panel;
    if (on) hv_round(x - 3, y - 3, w + 6, h + 6, t->radius + 9, t->accent);
    hv_round(x, y, w, h, t->radius + 6, bg);
    int px = x + (w - PW) / 2, py = y + 12, lh = hv_text_h(0);
    if (o->pic) hv_draw(o->pic, px, py);
    else {
        hv_fill(px, py, PW, PH, 0x101820);
        hv_text_center(px, py + (PH - hv_text_h(28)) / 2, PW, "A:\\>_", 28, 1, 0x9fe0a0, 0x101820);
    }
    hv_text_max(x + 12, py + PH + 10, o->title, 0, 1, t->text, bg, w - 24);
    hv_text_max(x + 12, py + PH + 12 + lh, o->what, 0, 0, t->muted, bg, w - 24);
}

int main(void)
{
    static const char ENDS[] = "img iso";
    hv_input in;
    char path[HV_PATH_MAX] = "";
    int sel = 0, scroll = 0, again = 1;
    rp_font_build(g_font); rp_font8_build(g_font8, g_font);
    shelf();
    while (again ? hv_poll(&in) : hv_frame(&in)) {
        again = 0;
        int w, h;
        if (hv_opened_path(path, sizeof path)) { if (open_path(path) < 0) break; again = 1; continue; }
        if (!hv_canvas(&w, &h)) continue;
        hv_theme t = hv_get_theme();
        int lh = hv_text_h(0), pad = 20, top = pad + hv_text_h(28) + lh + 24, gap = 16, cw = PW + 24, ch = PH + 2 * lh + 36;
        int cols = (w - 2 * pad + gap) / (cw + gap), foot = 2 * lh + 36;
        if (cols < 1) cols = 1;
        cw = (w - 2 * pad - (cols - 1) * gap) / cols;
        if (cw > 280) cw = 280;
        int rows = (g_n + cols - 1) / cols, all = rows * (ch + gap) + 6, vis = h - top - foot, go = -1, was = sel;
        if (in.key == HV_KEY_RIGHT) sel++;
        if (in.key == HV_KEY_LEFT) sel--;
        if (in.key == HV_KEY_DOWN) sel += cols;
        if (in.key == HV_KEY_UP) sel -= cols;
        if (in.key == HV_KEY_HOME) sel = 0;
        if (in.key == HV_KEY_END) sel = g_n - 1;
        if (sel >= g_n) sel = g_n - 1;
        if (sel < 0) sel = 0;
        if (sel != was) {
            int y = sel / cols * (ch + gap);
            if (y < scroll) scroll = y;
            if (y + ch + 8 > scroll + vis) scroll = y + ch + 8 - vis;
        }
        scroll -= in.wheel * 60;
        if (scroll > all - vis) scroll = all - vis;
        if (scroll < 0) scroll = 0;
        if (in.key == HV_KEY_ENTER) go = sel;
        hv_clear(t.bg);
        for (int i = 0; i < g_n; i++) {
            int x = pad + i % cols * (cw + gap), y = top + i / cols * (ch + gap) - scroll;
            if (y + ch < top || y >= h) continue;
            int hot = in.inside && in.my >= top && in.my < top + vis && in.mx >= x && in.mx < x + cw && in.my >= y && in.my < y + ch;
            draw_card(&g_os[i], x, y, cw, ch, i == sel, hot, &t);
            if (hot && in.pressed) { if (sel != i) again = 1; sel = i; if (in.dbl) go = i; }
        }
        /* over what scrolled under it: the title, and what is chosen */
        hv_fill(0, 0, w, top - 6, t.bg);
        hv_text(pad, pad, "Retro PC", 28, 1, t.text, t.bg);
        hv_text_max(pad, pad + hv_text_h(28) + 4, "Old systems, on emulated PCs. They never touch this PC's own disks.", 0, 0, t.muted, t.bg, w - 2 * pad - 170);
        int add = hv_button(w - pad - 150, pad + 2, 150, lh + 14, "Open an image...", 0);
        const os_t *o = &g_os[sel];
        int fy = h - foot, bx = w - pad - 110, can = o->own || changed(o);
        hv_fill(0, fy, w, foot, t.panel); hv_fill(0, fy, w, 1, t.border);
        if (hv_button(bx, fy + (foot - lh - 14) / 2, 110, lh + 14, "Start", 1)) go = sel;
        int over = 0;
        if (can) { bx -= 122; over = hv_button(bx, fy + (foot - lh - 14) / 2, 112, lh + 14, o->own ? "Remove" : "Start over", 0); }
        hv_text_max(pad, fy + 14, o->about, 0, 0, t.text, t.panel, bx - pad - 16);
        hv_text_max(pad, fy + 18 + lh, o->own ? "F4 leaves it   Delete removes it" : "F4 leaves it again. Your own: .img floppies and .iso CDs.", 0, 0, t.muted, t.panel, bx - pad - 16);
        if (over || (in.key == HV_KEY_DEL && can)) { start_over(o); again = 1; continue; }
        if (add || in.key == 'o' || in.key == 'O') {
            path[0] = 0;
            if (hv_pick_open("Open a floppy or CD image", ENDS, path, sizeof path) && open_path(path) < 0) break;
            again = 1; continue;
        }
        if (in.key == HV_KEY_ESC) break;
        if (go >= 0) { os_t one = g_os[go]; if (start(&one) < 0) break; again = 1; }
    }
    return 0;
}

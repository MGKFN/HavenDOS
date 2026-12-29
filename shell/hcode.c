/* shell/hcode.c -- v0.9.13: Haven Code, the code editor.

   Kyan asked for "VS Code on 0.9.13". VS Code itself is Electron -- the
   Chromium browser engine and Node.js -- and cannot run here; this is a
   native editor that works the way it does, drawn in pixels into its own
   window (shell/pxui.c):

     - a folder tree on the left (Ctrl+B), tabs along the top (Ctrl+W
       closes, Ctrl+Tab moves on), line numbers, a minimap on the right
     - syntax colours: C, Python, assembly, JSON, Markdown, Makefile
     - undo and redo (Ctrl+Z, Ctrl+Y), the clipboard, find and replace
       (Ctrl+F, Ctrl+H, F3), go to line (Ctrl+G), comment (Ctrl+/)
     - Ctrl+Shift+P the command palette, Ctrl+P a file by name
     - F5 runs a Python (.py) or H (.boot, .h) file, its output in a panel
       at the bottom (Ctrl+J); Ctrl+C stops it
     - Dark, Light and High Contrast themes; Ctrl+= and Ctrl+- the size

   The code is drawn from the console's own Plex Mono master (font_aa,
   32x64 at 4 bits), scaled once to the cell size and kept. One file of a
   few thousand lines is the intended size; every edit keeps its lines
   in kmalloc'd strings. */
#include "../include/pxui.h"
#include "../include/wm.h"
#include "../include/vga.h"
#include "../include/keys.h"
#include "../include/string.h"
#include "../include/toast.h"
#include "../include/ring3app.h"

extern void *kmalloc(uint32_t size);
extern void  kfree(void *p);
extern int   vfs_read(const char *name, char *buf, uint32_t bufsz);
extern int   vfs_write(const char *name, const char *data, uint32_t size);
extern int   vfs_exists(const char *name);
extern int   vfs_is_dir(const char *name);
extern void  vfs_list_dir(const char *dir, void (*cb)(const char*, int, uint32_t));
extern const unsigned char *vga_font_aa(void);
extern int   clip_set(const char *text, int len);
extern int   clip_get(char *out, int max);
extern int   clip_len(void);
extern int   chrome_take_close(void) __attribute__((weak));
extern const char *current_username(void) __attribute__((weak));
extern int   python_main(const char *path) __attribute__((weak));
extern int   boot_run_source(const char *src);         /* the H language, shell/boot_lang.c */
extern int   boot_busy(void);
extern void  boot_set_io(void (*out)(const char *, int), int (*in)(char *, int), int (*stop)(void));
extern int   keyboard_getchar(void);
extern int   keyboard_take_ctrl_c(void);
extern void  python_set_output(void (*fn)(const char *s, int n)) __attribute__((weak));
extern int   mouse_get_wheel(void);

/* ═══ the code font ═════════════════════════════════════════════════ */

KEEP static int g_cw = 9, g_ch = 18;      /* the cell */
static uint8_t *g_glyph;                  /* 256 glyphs of cw*ch alpha */
static int      g_gw, g_gh;               /* the size g_glyph was made for */

static void font_make(void)
{
    if (g_glyph && g_gw == g_cw && g_gh == g_ch) return;
    if (g_glyph) kfree(g_glyph);
    g_glyph = (uint8_t *)kmalloc((uint32_t)(256 * g_cw * g_ch));
    if (!g_glyph) return;
    g_gw = g_cw; g_gh = g_ch;
    const unsigned char *F = vga_font_aa();
    for (int g = 0; g < 256; g++) {
        const unsigned char *src = F + g * (32 * 64 / 2);
        uint8_t *dst = g_glyph + g * g_cw * g_ch;
        for (int y = 0; y < g_ch; y++) {
            int y0 = y * 64 / g_ch, y1 = (y + 1) * 64 / g_ch;
            if (y1 <= y0) y1 = y0 + 1;
            for (int x = 0; x < g_cw; x++) {
                int x0 = x * 32 / g_cw, x1 = (x + 1) * 32 / g_cw, sum = 0, n = 0;
                if (x1 <= x0) x1 = x0 + 1;
                for (int sy = y0; sy < y1; sy++)
                    for (int sx = x0; sx < x1; sx++) {
                        int i = sy * 32 + sx;
                        uint8_t b = src[i / 2];
                        sum += (i & 1) ? (b & 15) : (b >> 4);
                        n++;
                    }
                int a = n ? sum * 17 / n : 0;
                /* a touch of contrast: small text from a big master is soft */
                a = a * 5 / 4; if (a > 255) a = 255;
                dst[y * g_cw + x] = (uint8_t)a;
            }
        }
    }
}

/* ═══ the canvas ═══════════════════════════════════════════════════ */

static uint32_t *g_cv;
static int       g_W, g_H;

static inline uint32_t mix(uint32_t bg, uint32_t fg, int a)
{
    int r = (int)((bg >> 16) & 255), g = (int)((bg >> 8) & 255), b = (int)(bg & 255);
    r += (((int)((fg >> 16) & 255) - r) * a) / 255;
    g += (((int)((fg >> 8) & 255) - g) * a) / 255;
    b += (((int)(fg & 255) - b) * a) / 255;
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

static void fill(int x, int y, int w, int h, uint32_t c)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > g_W) w = g_W - x;
    if (y + h > g_H) h = g_H - y;
    if (w <= 0 || h <= 0) return;
    for (int j = 0; j < h; j++) {
        uint32_t *p = g_cv + (size_t)(y + j) * g_W + x;
        for (int i = 0; i < w; i++) p[i] = c;
    }
}

/* one character of code, on the background bg already filled */
static void glyph(int x, int y, unsigned char c, uint32_t fg, int clipx1)
{
    if (!g_glyph || c == ' ') return;
    const uint8_t *a = g_glyph + c * g_cw * g_ch;
    for (int j = 0; j < g_ch; j++) {
        int yy = y + j;
        if (yy < 0 || yy >= g_H) continue;
        uint32_t *p = g_cv + (size_t)yy * g_W;
        for (int i = 0; i < g_cw; i++) {
            int xx = x + i;
            if (xx < 0 || xx >= g_W || xx >= clipx1) continue;
            int al = a[j * g_cw + i];
            if (al) p[xx] = mix(p[xx], fg, al);
        }
    }
}

/* ═══ themes ═══════════════════════════════════════════════════════ */

#include "../include/fmpath.h"
typedef struct {
    const char *name;
    uint32_t bg, gutter, gutter_fg, cur_line, sel, side, side_fg, tab, tab_on, tab_fg,
             status, status_fg, panel, border, caret, find_hit,
             t_text, t_kw, t_type, t_str, t_num, t_com, t_pre, t_fn, t_punct, accent;
} hc_theme_t;

static const hc_theme_t THEMES[3] = {
    { "Dark",
      0x1B1D23, 0x1B1D23, 0x5E6370, 0x23262E, 0x2D4A6E, 0x16181D, 0xB8BCC6, 0x16181D, 0x1B1D23, 0xA0A4AE,
      0x2C5A8C, 0xF0F2F5, 0x14161A, 0x2A2D35, 0xE8E8E8, 0x5C4A1A,
      0xD4D7DD, 0xC792EA, 0x5FD7C8, 0xE0B76E, 0xF29E74, 0x6B7385, 0xE07A8E, 0x7EB6F2, 0xA9AEB8, 0xF09A52 },
    { "Light",
      0xFAFAF7, 0xF2F2EE, 0x9A9DA5, 0xF0F0EA, 0xC6DCF5, 0xEDEDE8, 0x33363D, 0xE8E8E2, 0xFAFAF7, 0x55585F,
      0x2C5A8C, 0xFFFFFF, 0xF2F2EE, 0xD8D8D2, 0x1A1A1A, 0xF3D98A,
      0x23262B, 0x8E3BB8, 0x167A6B, 0xA35A10, 0xB0441A, 0x8A8F99, 0xB02A4A, 0x2457A8, 0x55585F, 0xA8321C },
    { "High Contrast",
      0x000000, 0x000000, 0xC0C0C0, 0x1A1A1A, 0x0050A0, 0x000000, 0xFFFFFF, 0x000000, 0x000000, 0xFFFFFF,
      0x000000, 0xFFFFFF, 0x000000, 0xFFFFFF, 0xFFFF00, 0x806000,
      0xFFFFFF, 0x6CC4FF, 0x4EF0C8, 0xFFD24A, 0xFFB070, 0x8CE08C, 0xFF8AB0, 0xA0D8FF, 0xFFFFFF, 0xFFD24A },
};
KEEP static int g_theme;
#define T (&THEMES[g_theme])

/* ═══ documents ════════════════════════════════════════════════════ */

typedef struct { char *s; int n, cap; } line_t;
typedef struct { int ins; int r, c; char *txt; int len; int group; } undo_t;

#define HC_MAXDOC 8
#define LANG_TEXT 0
#define LANG_C    1
#define LANG_PY   2
#define LANG_ASM  3
#define LANG_JSON 4
#define LANG_MD   5
#define LANG_MAKE 6
#define LANG_H    7         /* TechHaven's H language: .boot, and a .h that is not a C header */
static const char *LANG_NAME[] = { "Plain Text", "C", "Python", "Assembly", "JSON", "Markdown", "Makefile", "H" };

typedef struct {
    char    path[FM_PATH];
    char    name[48];
    int     lang;
    line_t *L; int nl, capl;
    int     cr, cc, ar, ac;      /* caret, anchor (selection when they differ) */
    int     want;                /* the column up/down aim for */
    int     top, left;
    int     tsub;                /* v0.9.21.4: with word wrap, the row of line `top` that is first */
    int     dirty;
    undo_t *U; int nu, capu, upos, group;
    uint8_t *st; int stn;        /* per-line highlighter state at line start */
    int     st_ok;
    uint8_t *hex; int hexn;      /* v0.9.20: shown as bytes, not text (read only) */
} doc_t;

static doc_t g_doc[HC_MAXDOC];
static int   g_nd, g_cur = -1;

static void *grow(void *old, int oldbytes, int newbytes)
{
    void *p = kmalloc((uint32_t)newbytes);
    if (!p) return 0;
    if (old) { memcpy(p, old, (size_t)oldbytes); kfree(old); }
    return p;
}

static int line_reserve(line_t *l, int need)
{
    if (need + 1 <= l->cap) return 1;
    int cap = l->cap ? l->cap : 16;
    while (cap < need + 1) cap *= 2;
    char *s = (char *)grow(l->s, l->cap, cap);
    if (!s) return 0;
    l->s = s; l->cap = cap;
    return 1;
}

static int lines_reserve(doc_t *d, int need)
{
    if (need <= d->capl) return 1;
    int cap = d->capl ? d->capl : 64;
    while (cap < need) cap *= 2;
    line_t *L = (line_t *)grow(d->L, d->capl * (int)sizeof(line_t), cap * (int)sizeof(line_t));
    if (!L) return 0;
    memset(L + d->capl, 0, (size_t)(cap - d->capl) * sizeof(line_t));
    d->L = L; d->capl = cap;
    return 1;
}

static void doc_free(doc_t *d)
{
    for (int i = 0; i < d->capl; i++) if (d->L[i].s) kfree(d->L[i].s);
    if (d->L) kfree(d->L);
    for (int i = 0; i < d->nu; i++) if (d->U[i].txt) kfree(d->U[i].txt);
    if (d->U) kfree(d->U);
    if (d->st) kfree(d->st);
    if (d->hex) kfree(d->hex);
    memset(d, 0, sizeof *d);
}

static int lang_of(const char *name)
{
    const char *dot = 0;
    for (const char *p = name; *p; p++) if (*p == '.') dot = p;
    const char *base = name;
    for (const char *p = name; *p; p++) if (*p == '/') base = p + 1;
    if (!strcmp(base, "Makefile") || !strcmp(base, "makefile") || (dot && !strcmp(dot, ".mk"))) return LANG_MAKE;
    if (!dot) return LANG_TEXT;
    char e[8]; int k = 0;
    for (const char *p = dot + 1; *p && k < 7; p++) e[k++] = (*p >= 'A' && *p <= 'Z') ? (char)(*p + 32) : *p;
    e[k] = 0;
    if (!strcmp(e, "c") || !strcmp(e, "h") || !strcmp(e, "inc") || !strcmp(e, "cpp")) return LANG_C;
    if (!strcmp(e, "boot")) return LANG_H;
    if (!strcmp(e, "py")) return LANG_PY;
    if (!strcmp(e, "asm") || !strcmp(e, "s") || !strcmp(e, "nasm")) return LANG_ASM;
    if (!strcmp(e, "json")) return LANG_JSON;
    if (!strcmp(e, "md")) return LANG_MD;
    return LANG_TEXT;
}

/* a .h is a C header or an H program: C has a # line, a brace or a ; */
static int is_dot_h(const char *name)
{
    int n = (int)strlen(name);
    return n > 2 && name[n - 2] == '.' && (name[n - 1] == 'h' || name[n - 1] == 'H');
}
static int h_or_c(const doc_t *d)
{
    for (int r = 0; r < d->nl; r++) {
        const line_t *l = &d->L[r];
        int k = 0, q = 0;
        while (k < l->n && (l->s[k] == ' ' || l->s[k] == '\t')) k++;
        if (k < l->n && l->s[k] == '#') return LANG_C;
        if (k + 1 < l->n && l->s[k] == '/' && (l->s[k + 1] == '/' || l->s[k + 1] == '*')) return LANG_C;
        if (k + 3 <= l->n && !strncmp(l->s + k, "rem", 3)) continue;
        for (; k < l->n; k++) {
            if (l->s[k] == '"') q = !q;
            else if (!q && (l->s[k] == ';' || l->s[k] == '{')) return LANG_C;
        }
    }
    return LANG_H;
}

/* raw edits, no undo record */
static void raw_insert(doc_t *d, int r, int c, const char *t, int n, int *er, int *ec)
{
    for (int i = 0; i < n; i++) {
        line_t *l = &d->L[r];
        if (t[i] == '\r') continue;
        if (t[i] == '\n') {
            if (!lines_reserve(d, d->nl + 1)) break;
            l = &d->L[r];
            memmove(&d->L[r + 2], &d->L[r + 1], (size_t)(d->nl - r - 1) * sizeof(line_t));
            line_t nl = { 0, 0, 0 };
            int rest = l->n - c;
            line_reserve(&nl, rest);
            if (rest > 0) memcpy(nl.s, l->s + c, (size_t)rest);
            nl.n = rest; nl.s[rest] = 0;
            l->n = c; l->s[c] = 0;
            d->L[r + 1] = nl;
            d->nl++;
            r++; c = 0;
            continue;
        }
        if (!line_reserve(l, l->n + 1)) break;
        memmove(l->s + c + 1, l->s + c, (size_t)(l->n - c));
        l->s[c] = (t[i] == '\t') ? ' ' : t[i];
        l->n++; l->s[l->n] = 0;
        c++;
    }
    *er = r; *ec = c;
    d->st_ok = 0;
}

/* the text from (r1,c1) to (r2,c2), kmalloc'd; *n its length */
static char *raw_text(doc_t *d, int r1, int c1, int r2, int c2, int *n)
{
    int len = 0;
    for (int r = r1; r <= r2; r++) {
        int a = r == r1 ? c1 : 0, b = r == r2 ? c2 : d->L[r].n;
        len += b - a + (r < r2);
    }
    char *s = (char *)kmalloc((uint32_t)len + 1);
    if (!s) { *n = 0; return 0; }
    int k = 0;
    for (int r = r1; r <= r2; r++) {
        int a = r == r1 ? c1 : 0, b = r == r2 ? c2 : d->L[r].n;
        memcpy(s + k, d->L[r].s + a, (size_t)(b - a)); k += b - a;
        if (r < r2) s[k++] = '\n';
    }
    s[k] = 0; *n = k;
    return s;
}

static void raw_delete(doc_t *d, int r1, int c1, int r2, int c2)
{
    line_t *a = &d->L[r1];
    if (r1 == r2) {
        memmove(a->s + c1, a->s + c2, (size_t)(a->n - c2));
        a->n -= c2 - c1; a->s[a->n] = 0;
    } else {
        line_t *b = &d->L[r2];
        int tail = b->n - c2;
        line_reserve(a, c1 + tail);
        memcpy(a->s + c1, b->s + c2, (size_t)tail);
        a->n = c1 + tail; a->s[a->n] = 0;
        for (int r = r1 + 1; r <= r2; r++) if (d->L[r].s) kfree(d->L[r].s);
        memmove(&d->L[r1 + 1], &d->L[r2 + 1], (size_t)(d->nl - r2 - 1) * sizeof(line_t));
        d->nl -= r2 - r1;
        memset(&d->L[d->nl], 0, (size_t)(r2 - r1) * sizeof(line_t));
    }
    d->st_ok = 0;
}

static void undo_push(doc_t *d, int ins, int r, int c, char *txt, int len)
{
    /* a new edit forgets what was undone after it */
    for (int i = d->upos; i < d->nu; i++) if (d->U[i].txt) kfree(d->U[i].txt);
    d->nu = d->upos;
    /* typing a run of characters is ONE undo step */
    if (ins && len == 1 && txt[0] != '\n' && d->nu > 0) {
        undo_t *p = &d->U[d->nu - 1];
        if (p->ins && p->group == d->group && p->r == r && p->c + p->len == c && p->len < 200) {
            char *m = (char *)kmalloc((uint32_t)p->len + 2);
            if (m) {
                memcpy(m, p->txt, (size_t)p->len); m[p->len] = txt[0]; m[p->len + 1] = 0;
                kfree(p->txt); p->txt = m; p->len++;
                kfree(txt);
                return;
            }
        }
    }
    if (d->nu == d->capu) {
        int cap = d->capu ? d->capu * 2 : 64;
        undo_t *U = (undo_t *)grow(d->U, d->capu * (int)sizeof(undo_t), cap * (int)sizeof(undo_t));
        if (!U) { kfree(txt); return; }
        d->U = U; d->capu = cap;
    }
    undo_t *u = &d->U[d->nu++];
    u->ins = ins; u->r = r; u->c = c; u->txt = txt; u->len = len; u->group = d->group;
    d->upos = d->nu;
}

static void ed_insert(doc_t *d, const char *t, int n)
{
    int er, ec;
    char *copy = (char *)kmalloc((uint32_t)n + 1);
    if (!copy) return;
    memcpy(copy, t, (size_t)n); copy[n] = 0;
    int r = d->cr, c = d->cc;
    raw_insert(d, r, c, t, n, &er, &ec);
    undo_push(d, 1, r, c, copy, n);
    d->cr = d->ar = er; d->cc = d->ac = ec; d->want = ec;
    d->dirty = 1;
}

static int has_sel(doc_t *d) { return d->cr != d->ar || d->cc != d->ac; }
static void sel_order(doc_t *d, int *r1, int *c1, int *r2, int *c2)
{
    if (d->ar < d->cr || (d->ar == d->cr && d->ac < d->cc)) { *r1 = d->ar; *c1 = d->ac; *r2 = d->cr; *c2 = d->cc; }
    else { *r1 = d->cr; *c1 = d->cc; *r2 = d->ar; *c2 = d->ac; }
}

static void ed_delete_range(doc_t *d, int r1, int c1, int r2, int c2)
{
    int n;
    if (r1 == r2 && c1 == c2) return;
    char *t = raw_text(d, r1, c1, r2, c2, &n);
    raw_delete(d, r1, c1, r2, c2);
    if (t) undo_push(d, 0, r1, c1, t, n);
    d->cr = d->ar = r1; d->cc = d->ac = c1; d->want = c1;
    d->dirty = 1;
}

static void ed_delete_sel(doc_t *d)
{
    int r1, c1, r2, c2;
    if (!has_sel(d)) return;
    sel_order(d, &r1, &c1, &r2, &c2);
    d->group++;
    ed_delete_range(d, r1, c1, r2, c2);
}

static void ed_undo(doc_t *d, int redo)
{
    if (!redo && d->upos == 0) return;
    if (redo && d->upos == d->nu) return;
    int g = redo ? d->U[d->upos].group : d->U[d->upos - 1].group;
    for (;;) {
        if (!redo && (d->upos == 0 || d->U[d->upos - 1].group != g)) break;
        if (redo && (d->upos == d->nu || d->U[d->upos].group != g)) break;
        undo_t *u = redo ? &d->U[d->upos] : &d->U[d->upos - 1];
        int er, ec;
        int doins = redo ? u->ins : !u->ins;
        if (doins) {
            raw_insert(d, u->r, u->c, u->txt, u->len, &er, &ec);
            d->cr = d->ar = er; d->cc = d->ac = ec;
        } else {
            raw_insert(d, u->r, u->c, "", 0, &er, &ec);   /* (no-op: keeps st_ok handling one way) */
            /* where the inserted text ends */
            int r = u->r, c = u->c;
            for (int i = 0; i < u->len; i++) { if (u->txt[i] == '\n') { r++; c = 0; } else c++; }
            raw_delete(d, u->r, u->c, r, c);
            d->cr = d->ar = u->r; d->cc = d->ac = u->c;
        }
        d->upos += redo ? 1 : -1;
    }
    d->want = d->cc;
    d->dirty = 1;
    d->group++;
}

/* v0.9.20: 1 opens the next file as bytes (the Hex Viewer's job until
   then); a file with a zero byte near its start opens that way anyway --
   as text it showed as rubbish, and saving it would have broken it. */
static int g_open_hex;
static int looks_binary(const char *b, int n)
{
    if (n > 1024) n = 1024;
    for (int i = 0; i < n; i++) if (!b[i]) return 1;
    return 0;
}

static int doc_load(doc_t *d, const char *path)
{
    int hex = g_open_hex; g_open_hex = 0;
    memset(d, 0, sizeof *d);
    strncpy(d->path, path, sizeof d->path - 1);
    const char *base = path;
    for (const char *p = path; *p; p++) if (*p == '/') base = p + 1;
    strncpy(d->name, base, sizeof d->name - 1);
    d->lang = lang_of(path);
    if (!lines_reserve(d, 64)) return 0;
    d->nl = 1; line_reserve(&d->L[0], 0); d->L[0].s[0] = 0;
    if (vfs_exists(path)) {
        uint32_t cap = 64 * 1024;
        char *buf = 0; int n = -1;
        for (;;) {
            buf = (char *)kmalloc(cap + 1);
            if (!buf) return 0;
            n = vfs_read(path, buf, cap);
            if (n < 0 || (uint32_t)n < cap || cap >= 4u * 1024 * 1024) break;
            kfree(buf); cap *= 4;
        }
        if (n >= 0 && (hex || looks_binary(buf, n))) { d->hex = (uint8_t *)buf; d->hexn = n; d->lang = LANG_TEXT; return 1; }
        if (n > 0) { int er, ec; raw_insert(d, 0, 0, buf, n, &er, &ec); }
        kfree(buf);
    }
    if (is_dot_h(path)) d->lang = h_or_c(d);
    d->dirty = 0;
    return 1;
}

/* v0.9.19.6: the Text Editor starts on an empty page and asks for a name
   when it is saved. `path` is empty until then. */
static int g_untitled;
static int doc_blank(doc_t *d)
{
    memset(d, 0, sizeof *d);
    strcpy(d->name, "Untitled");
    if (++g_untitled > 1) { char n[12]; utoa((uint32_t)g_untitled, n, 10); strcat(d->name, " "); strcat(d->name, n); }
    if (!lines_reserve(d, 64)) return 0;
    d->nl = 1; line_reserve(&d->L[0], 0); d->L[0].s[0] = 0;
    return 1;
}
static void home_dir(char *out);
static void toast_msg(const char *s);
/* 1 it has a path now, 0 cancelled or refused */
static int doc_name_it(doc_t *d, const char *was)
{
    char nm[48] = "", p[FM_PATH];
    if (was) strncpy(nm, was, sizeof nm - 1);
    for (;;) {
        if (!pxui_prompt("Save", "A name for this page, in your home folder", nm, sizeof nm, 0)) return 0;
        if (!nm[0]) return 0;
        if (nm[0] == '/') { strncpy(p, nm, sizeof p - 1); p[sizeof p - 1] = 0; }
        else { home_dir(p); if (p[0]) strcat(p, "/"); strncat(p, nm, sizeof p - strlen(p) - 1); }
        const char *base = p; for (const char *c = p; *c; c++) if (*c == '/') base = c + 1;
        if (!base[0]) continue;
        if (!strchr(base, '.') && strlen(p) < sizeof p - 5) strcat(p, ".TXT");
        if (vfs_is_dir(p)) { toast_msg("Text Editor: that is a folder"); continue; }
        int open = 0;
        for (int i = 0; i < g_nd; i++) if (&g_doc[i] != d && !strcmp(g_doc[i].path, p)) open = 1;
        if (open) { toast_msg("That file is open in another tab"); continue; }
        if (vfs_exists(p)) {
            static const char *const b[] = { "Replace", "Another name", "Cancel" };
            int r = pxui_dialog("Text Editor", "There is a file with that name. Replace it?", b, 3);
            if (r == 1) continue;
            if (r != 0) return 0;
        }
        strcpy(d->path, p);
        base = d->path; for (const char *c = d->path; *c; c++) if (*c == '/') base = c + 1;
        strncpy(d->name, base, sizeof d->name - 1); d->name[sizeof d->name - 1] = 0;
        d->lang = lang_of(d->path); d->st_ok = 0;
        return 1;
    }
}

/* 1 saved, 0 it failed, -1 no name was given */
static int doc_save(doc_t *d)
{
    if (d->hex) return 1;                    /* looked at, never changed */
    int n, fresh = !d->path[0];
    if (fresh && !doc_name_it(d, 0)) return -1;
    char *t = raw_text(d, 0, 0, d->nl - 1, d->L[d->nl - 1].n, &n);
    if (!t) return 0;
    int r = vfs_write(d->path, t, (uint32_t)n);
    kfree(t);
    if (r < 0) { if (fresh) d->path[0] = 0; return 0; }
    d->dirty = 0;
    return 1;
}

/* v0.9.21.4: under another name; the file it came from stays as it is */
static int doc_save_as(doc_t *d)
{
    char path[FM_PATH], name[48]; int lang = d->lang, r, n;
    if (d->hex) return -1;
    strcpy(path, d->path); strcpy(name, d->name);
    if (!doc_name_it(d, path[0] ? name : 0)) return -1;
    char *t = raw_text(d, 0, 0, d->nl - 1, d->L[d->nl - 1].n, &n);
    r = t ? vfs_write(d->path, t, (uint32_t)n) : -1;
    if (t) kfree(t);
    if (r < 0) { strcpy(d->path, path); strcpy(d->name, name); d->lang = lang; d->st_ok = 0; return 0; }
    d->dirty = 0;
    return 1;
}

/* ═══ the highlighter ══════════════════════════════════════════════ */

#define ST_NONE 0
#define ST_BLOCKC 1         /* inside a C comment */
#define ST_TRIPLE 2         /* inside a Python """ string */
#define ST_TRIPLE1 3        /* inside a Python ''' string */
#define ST_FENCE 4          /* inside a Markdown ``` block */

static const char *const KW_C[] = { "if","else","for","while","do","return","switch","case","default","break",
    "continue","goto","sizeof","typedef","struct","union","enum","static","extern","const","volatile",
    "inline","register","auto","restrict","__asm__","asm", 0 };
static const char *const TY_C[] = { "int","char","void","short","long","float","double","unsigned","signed",
    "uint8_t","uint16_t","uint32_t","uint64_t","int8_t","int16_t","int32_t","int64_t","size_t","bool",
    "NULL","true","false", 0 };
static const char *const KW_PY[] = { "def","class","return","if","elif","else","for","while","in","not","and",
    "or","is","import","from","as","with","try","except","finally","raise","pass","break","continue",
    "lambda","yield","global","nonlocal","assert","del","async","await", 0 };
static const char *const TY_PY[] = { "None","True","False","self","print","len","range","int","str","float",
    "list","dict","set","tuple","input","open", 0 };
static const char *const KW_H[] = { "var","if","then","else","end","while","do","stop","and","or","not", 0 };
static const char *const TY_H[] = { "print","println","input","clear","wait","abs","len","str","readfile","writefile","exists", 0 };
static const char *const KW_ASM[] = { "mov","add","sub","mul","imul","div","idiv","inc","dec","and","or","xor",
    "not","neg","shl","shr","sar","rol","ror","cmp","test","jmp","je","jne","jz","jnz","jg","jge","jl","jle",
    "ja","jae","jb","jbe","call","ret","push","pop","lea","int","iret","cli","sti","hlt","nop","in","out",
    "movzx","movsx","rep","stosb","stosd","movsb","movsd","lodsb","loop", 0 };
static const char *const TY_ASM[] = { "eax","ebx","ecx","edx","esi","edi","esp","ebp","ax","bx","cx","dx",
    "al","ah","bl","bh","cl","ch","dl","dh","si","di","sp","bp","cs","ds","es","fs","gs","ss",
    "rax","rbx","rcx","rdx","rsi","rdi","rsp","rbp","byte","word","dword","qword", 0 };

static int word_in(const char *s, int n, const char *const *list)
{
    for (int i = 0; list[i]; i++) {
        int k = 0;
        while (k < n && list[i][k] && list[i][k] == s[k]) k++;
        if (k == n && !list[i][k]) return 1;
    }
    return 0;
}
static int is_id(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }

/* one colour per character of line r; returns the state at its end */
static int hl_line(doc_t *d, int r, int state, uint32_t *col)
{
    line_t *l = &d->L[r];
    const char *s = l->s ? l->s : "";
    int n = l->n, i = 0;
    for (int k = 0; k < n; k++) col[k] = T->t_text;
    if (d->lang == LANG_TEXT) return ST_NONE;
    if (d->lang == LANG_MD) {
        int fence = n >= 3 && s[0] == '`' && s[1] == '`' && s[2] == '`';
        if (state == ST_FENCE || fence) {
            for (int k = 0; k < n; k++) col[k] = T->t_str;
            return fence ? (state == ST_FENCE ? ST_NONE : ST_FENCE) : state;
        }
        if (n && s[0] == '#') { for (int k = 0; k < n; k++) col[k] = T->t_kw; return ST_NONE; }
        if (n && (s[0] == '-' || s[0] == '*' || s[0] == '>')) col[0] = T->accent;
        for (int k = 0; k < n; k++) if (s[k] == '`') {
            int e = k + 1; while (e < n && s[e] != '`') e++;
            for (int q = k; q <= e && q < n; q++) col[q] = T->t_str;
            k = e;
        }
        return ST_NONE;
    }
    while (i < n) {
        char c = s[i];
        /* inside a block comment or a triple-quoted string */
        if (state == ST_BLOCKC) {
            while (i < n && !(s[i] == '*' && i + 1 < n && s[i + 1] == '/')) col[i++] = T->t_com;
            if (i < n) { col[i++] = T->t_com; col[i++] = T->t_com; state = ST_NONE; }
            continue;
        }
        if (state == ST_TRIPLE || state == ST_TRIPLE1) {
            char q = state == ST_TRIPLE ? '"' : '\'';
            while (i < n && !(s[i] == q && i + 2 < n && s[i + 1] == q && s[i + 2] == q)) col[i++] = T->t_str;
            if (i < n) { col[i] = col[i + 1] = col[i + 2] = T->t_str; i += 3; state = ST_NONE; }
            continue;
        }
        /* comments */
        if ((d->lang == LANG_C && c == '/' && i + 1 < n && s[i + 1] == '/') ||
            ((d->lang == LANG_PY || d->lang == LANG_MAKE) && c == '#') ||
            (d->lang == LANG_ASM && (c == ';' || (c == '#' && i == 0)))) {
            while (i < n) col[i++] = T->t_com;
            break;
        }
        if (d->lang == LANG_C && c == '/' && i + 1 < n && s[i + 1] == '*') {
            col[i++] = T->t_com; col[i++] = T->t_com; state = ST_BLOCKC; continue;
        }
        if (d->lang == LANG_C && c == '#' ) {
            int j = i; while (j > 0 && (s[j - 1] == ' ')) j--;
            if (j == 0) {
                int e = i + 1; while (e < n && is_id(s[e])) e++;
                for (int k = i; k < e; k++) col[k] = T->t_pre;
                /* #include <x> */
                int k = e; while (k < n && s[k] == ' ') k++;
                if (k < n && s[k] == '<') { while (k < n && s[k] != '>') col[k++] = T->t_str; if (k < n) col[k++] = T->t_str; }
                i = e; continue;
            }
        }
        if (d->lang == LANG_H && (i == 0 || !is_id(s[i - 1])) && n - i >= 3 && !strncmp(s + i, "rem", 3) && (n - i == 3 || !is_id(s[i + 3]))) {
            while (i < n) col[i++] = T->t_com;
            break;
        }
        /* strings */
        if (c == '"' || c == '\'' || (d->lang == LANG_PY && c == 'f' && i + 1 < n && (s[i + 1] == '"' || s[i + 1] == '\''))) {
            int st = i;
            if (c == 'f') { col[i++] = T->t_kw; c = s[i]; st = i; }
            if (d->lang == LANG_PY && i + 2 < n && s[i + 1] == c && s[i + 2] == c) {
                col[i] = col[i + 1] = col[i + 2] = T->t_str; i += 3;
                state = c == '"' ? ST_TRIPLE : ST_TRIPLE1;
                continue;
            }
            i++;
            while (i < n && s[i] != c) { if (s[i] == '\\') i++; i++; }
            if (i < n) i++;
            for (int k = st; k < i && k < n; k++) col[k] = T->t_str;
            continue;
        }
        /* numbers */
        if ((c >= '0' && c <= '9') && (i == 0 || !is_id(s[i - 1]))) {
            int st = i;
            while (i < n && (is_id(s[i]) || s[i] == '.')) i++;
            for (int k = st; k < i; k++) col[k] = T->t_num;
            continue;
        }
        /* words */
        if (is_id(c)) {
            int st = i;
            while (i < n && is_id(s[i])) i++;
            int len = i - st;
            const char *const *kw = 0, *const *ty = 0;
            if (d->lang == LANG_C) { kw = KW_C; ty = TY_C; }
            if (d->lang == LANG_PY) { kw = KW_PY; ty = TY_PY; }
            if (d->lang == LANG_H) { kw = KW_H; ty = TY_H; }
            if (d->lang == LANG_ASM) { kw = KW_ASM; ty = TY_ASM; }
            uint32_t cc = T->t_text;
            if (d->lang == LANG_JSON) {
                if (word_in(s + st, len, (const char *const[]){ "true", "false", "null", 0 })) cc = T->t_kw;
            } else if (d->lang == LANG_MAKE) {
                if (i < n && s[i] == ':' && st == 0) cc = T->t_fn;
            } else {
                if (kw && word_in(s + st, len, kw)) cc = T->t_kw;
                else if (ty && word_in(s + st, len, ty)) cc = T->t_type;
                else {
                    int k = i; while (k < n && s[k] == ' ') k++;
                    if (k < n && s[k] == '(') cc = T->t_fn;
                    if (d->lang == LANG_ASM && k < n && s[k] == ':') cc = T->t_fn;
                }
            }
            for (int k = st; k < i; k++) col[k] = cc;
            continue;
        }
        if (c == '$' && d->lang == LANG_MAKE && i + 1 < n && s[i + 1] == '(') {
            int st = i; while (i < n && s[i] != ')') i++; if (i < n) i++;
            for (int k = st; k < i; k++) col[k] = T->t_type;
            continue;
        }
        if (strchr("{}[]()<>=+-*/%!&|^~?:;,.", c)) col[i] = T->t_punct;
        i++;
    }
    return state;
}

static void hl_states(doc_t *d)
{
    if (d->st_ok && d->stn >= d->nl + 1) return;
    if (d->stn < d->nl + 1) {
        if (d->st) kfree(d->st);
        d->stn = d->nl + 256;
        d->st = (uint8_t *)kmalloc((uint32_t)d->stn);
        if (!d->st) { d->stn = 0; return; }
    }
    static uint32_t tmp[4096];
    int s = ST_NONE;
    for (int r = 0; r < d->nl; r++) {
        d->st[r] = (uint8_t)s;
        if (d->L[r].n < 4096) s = hl_line(d, r, s, tmp);
    }
    d->st_ok = 1;
}

/* ═══ the folder tree ══════════════════════════════════════════════ */

typedef struct { char path[160]; char name[48]; uint8_t depth, dir, open; } node_t;
#define MAXNODE 600
static node_t g_node[MAXNODE];
static int    g_nn, g_tree_top;
KEEP static char g_root[96];
KEEP static int g_side = 1, g_mini = 1;
static int    g_notepad;           /* v0.9.19: running as the Text Editor */
static const char *app_name(void) { return g_notepad ? "Text Editor" : "Haven Code"; }
static void say(const char *what)
{
    char m[80]; strcpy(m, app_name()); strcat(m, ": "); strncat(m, what, 50);
    toast_msg(m);
}

static node_t g_kids[200]; static int g_nk; static const char *g_kdir; static int g_kdepth;
static void kid_cb(const char *name, int isdir, uint32_t sz)
{
    (void)sz;
    if (g_nk >= 200 || !name || !name[0] || name[0] == '.') return;
    node_t *k = &g_kids[g_nk++];
    memset(k, 0, sizeof *k);
    strncpy(k->name, name, sizeof k->name - 1);
    strcpy(k->path, g_kdir);
    if (k->path[0] && k->path[strlen(k->path) - 1] != '/') strcat(k->path, "/");
    strncat(k->path, name, sizeof k->path - strlen(k->path) - 1);
    k->dir = (uint8_t)(isdir ? 1 : 0);
    k->depth = (uint8_t)g_kdepth;
}
static int name_lt(const node_t *a, const node_t *b)
{
    if (a->dir != b->dir) return a->dir > b->dir;      /* folders first */
    for (int i = 0;; i++) {
        char x = a->name[i], y = b->name[i];
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return x < y;
        if (!x) return 0;
    }
}
static int list_kids(const char *dir, int depth)
{
    g_nk = 0; g_kdir = dir; g_kdepth = depth;
    vfs_list_dir(dir, kid_cb);
    for (int i = 1; i < g_nk; i++)
        for (int j = i; j > 0 && name_lt(&g_kids[j], &g_kids[j - 1]); j--) {
            node_t t = g_kids[j]; g_kids[j] = g_kids[j - 1]; g_kids[j - 1] = t;
        }
    return g_nk;
}
static void tree_open_at(int at)
{
    node_t *n = &g_node[at];
    if (!n->dir || n->open) return;
    int k = list_kids(n->path, n->depth + 1);
    if (g_nn + k > MAXNODE) k = MAXNODE - g_nn;
    memmove(&g_node[at + 1 + k], &g_node[at + 1], (size_t)(g_nn - at - 1) * sizeof(node_t));
    memcpy(&g_node[at + 1], g_kids, (size_t)k * sizeof(node_t));
    g_nn += k;
    g_node[at].open = 1;
}
static void tree_close_at(int at)
{
    int e = at + 1;
    while (e < g_nn && g_node[e].depth > g_node[at].depth) e++;
    memmove(&g_node[at + 1], &g_node[e], (size_t)(g_nn - e) * sizeof(node_t));
    g_nn -= e - at - 1;
    g_node[at].open = 0;
}
static void tree_root(const char *dir)
{
    strncpy(g_root, dir, sizeof g_root - 1);
    g_nn = 0; g_tree_top = 0;
    int k = list_kids(dir, 0);
    memcpy(g_node, g_kids, (size_t)k * sizeof(node_t));
    g_nn = k;
}

/* ═══ the output panel ═════════════════════════════════════════════ */

#define PL_N 300
#define PL_W 160
static char g_pl[PL_N][PL_W];
static uint8_t g_plc[PL_N];
static int  g_npl, g_running;
KEEP static int g_panel;
static int  g_panel_h = 200;

static void panel_newline(void)
{
    if (g_npl == PL_N) { memmove(g_pl[0], g_pl[1], sizeof g_pl - sizeof g_pl[0]); memmove(g_plc, g_plc + 1, PL_N - 1); g_npl--; }
    g_pl[g_npl][0] = 0; g_plc[g_npl] = 0; g_npl++;
}
static void panel_put(const char *s, int n, int kind)
{
    if (!g_npl) panel_newline();
    for (int i = 0; i < n; i++) {
        char c = s[i];
        if (c == 27) {                     /* an escape sequence: ESC [ digits letter */
            i++; if (i < n && s[i] == '[') { i++; while (i < n && ((s[i] >= '0' && s[i] <= '9') || s[i] == ';')) i++; }
            continue;
        }
        if (c == '\r') continue;
        if (c == '\f') { g_npl = 0; panel_newline(); continue; }     /* an H program's clear */
        if (c == '\n') { panel_newline(); continue; }
        char *l = g_pl[g_npl - 1];
        int k = (int)strlen(l);
        if (c == '\b') { if (k) l[k - 1] = 0; continue; }
        if (k == 0) g_plc[g_npl - 1] = (uint8_t)kind;
        if (k < PL_W - 1) { l[k] = c; l[k + 1] = 0; }
    }
}

/* ═══ the palette, find bar and prompts ════════════════════════════ */

#define MODE_EDIT    0
#define MODE_PALETTE 1      /* commands */
#define MODE_FILES   2      /* a file by name */
#define MODE_FIND    3
#define MODE_GOTO    4
#define MODE_NEWFILE 5
static int  g_mode;
static char g_q[96];        /* the palette / prompt text */
static char g_find[96], g_repl[96];
static int  g_find_field;   /* 0 find, 1 replace */
static int  g_replace_on;
static int  g_psel;

static const char *const CMDS[] = {
    "File: New File...", "File: Save", "File: Close Tab", "Go to Line...", "Run: Run File (F5)",
    "View: Toggle Sidebar", "View: Toggle Panel", "View: Toggle Minimap",
    "Theme: Dark", "Theme: Light", "Theme: High Contrast", "View: Zoom In", "View: Zoom Out",
    "Edit: Find", "Edit: Replace", "Edit: Select All", "Edit: Undo", "Edit: Redo",
    "Edit: Toggle Line Comment", "Folder: Home", "Folder: USB stick", "Folder: Root",
    "File: Pin to Desktop", "View: Hex or Text", "View: Word Wrap", "File: Save As...", 0 };

static int fuzzy_ok(const char *hay, const char *q)
{
    const char *h = hay;
    for (const char *p = q; *p; p++) {
        char c = *p >= 'A' && *p <= 'Z' ? (char)(*p + 32) : *p;
        if (c == ' ') continue;
        for (;;) {
            if (!*h) return 0;
            char x = *h >= 'A' && *h <= 'Z' ? (char)(*h + 32) : *h;
            h++;
            if (x == c) break;
        }
    }
    return 1;
}

/* every file under the root, for Ctrl+P */
#define MAXFILES 500
static char g_files[MAXFILES][160];
static int  g_nf;
static void collect(const char *dir, int depth)
{
    if (depth > 4 || g_nf >= MAXFILES) return;
    node_t kids[64]; int k;
    g_nk = 0; g_kdir = dir; g_kdepth = depth;
    vfs_list_dir(dir, kid_cb);
    k = g_nk > 64 ? 64 : g_nk;
    memcpy(kids, g_kids, (size_t)k * sizeof(node_t));
    for (int i = 0; i < k && g_nf < MAXFILES; i++) {
        if (kids[i].dir) collect(kids[i].path, depth + 1);
        else strncpy(g_files[g_nf++], kids[i].path, 159);
    }
}

/* Ctrl+P's list, best first: a name that starts with what was typed (same
   case first), then one that contains it, then any path whose letters
   come in order. The drawing and Enter both use this. */
static int lower_eq(char a, char b) { if (a >= 'A' && a <= 'Z') a += 32; if (b >= 'A' && b <= 'Z') b += 32; return a == b; }
static int file_score(const char *path, const char *q)
{
    if (!q[0]) return 1;
    if (!fuzzy_ok(path, q)) return 0;
    const char *b = path; for (const char *p = path; *p; p++) if (*p == '/') b = p + 1;
    int n = (int)strlen(q), exact = !strncmp(b, q, (size_t)n), pre = 1;
    for (int i = 0; i < n; i++) if (!b[i] || !lower_eq(b[i], q[i])) { pre = 0; break; }
    if (exact) return 5;
    if (pre) return 4;
    for (const char *p = b; *p; p++) { int i = 0; while (i < n && p[i] && lower_eq(p[i], q[i])) i++; if (i == n) return 3; }
    return 2;
}
static int files_ranked(int *out, int max)
{
    int n = 0;
    for (int sc = 5; sc >= 1 && n < max; sc--)
        for (int i = 0; i < g_nf && n < max; i++) if (file_score(g_files[i], g_q) == sc) out[n++] = i;
    return n;
}

/* ═══ layout ═══════════════════════════════════════════════════════ */

static int L_side, L_tabh, L_stat, L_ed_x, L_ed_y, L_ed_w, L_ed_h, L_gut, L_mini, L_panel_y;
static prect_t tab_r[HC_MAXDOC], tabx_r[HC_MAXDOC];

static void layout(void)
{
    int lh = pxui_line_h();
    L_side = g_side ? (g_W > 900 ? 240 : 180) : 0;
    L_tabh = lh + 14;
    L_stat = lh + 6;
    int bottom = g_H - L_stat;
    L_panel_y = bottom;
    if (g_panel) { L_panel_y = bottom - g_panel_h; if (L_panel_y < L_tabh + 80) L_panel_y = L_tabh + 80; }
    L_ed_x = L_side; L_ed_y = L_tabh;
    L_ed_w = g_W - L_side; L_ed_h = L_panel_y - L_tabh;
    L_mini = g_mini && L_ed_w > 500 ? 90 : 0;
    int digits = 3;
    if (g_cur >= 0) { int n = g_doc[g_cur].nl; digits = n >= 10000 ? 5 : n >= 1000 ? 4 : 3; }
    L_gut = digits * g_cw + 26;
}

static int rows_vis(void) { return L_ed_h / g_ch; }
static int cols_vis(void) { return (L_ed_w - L_gut - L_mini - 8) / g_cw; }

/* v0.9.21.4: word wrap, on in the Text Editor and off in Haven Code */
#include "hcwrap.inc"
KEEP static int g_wrap[2] = { 0, 1 };
#define WRAP (g_wrap[g_notepad ? 1 : 0])
static int g_vx = -1;            /* where in a row Up and Down aim for; -1: ask the caret */
/* the page n rows on */
static void view_scroll(doc_t *d, int n)
{
    if (WRAP) wr_step(d->L, d->nl, &d->top, &d->tsub, n, cols_vis());
    else { d->top += n; if (d->top > d->nl - 1) d->top = d->nl - 1; if (d->top < 0) d->top = 0; }
}
static void scroll_to_caret(doc_t *d)
{
    int rv = rows_vis(), cv = cols_vis();
    if (WRAP) {
        int r = d->top, k = d->tsub, ck = wr_row(&d->L[d->cr], d->cc, cv, 0), i = 0;
        d->left = 0;
        if (d->cr < r || (d->cr == r && ck < k)) { d->top = d->cr; d->tsub = ck; return; }
        if (rv < 1) rv = 1;
        while (i < rv && (r != d->cr || k != ck)) { if (!wr_step(d->L, d->nl, &r, &k, 1, cv)) break; i++; }
        if (i >= rv) { d->top = d->cr; d->tsub = ck; wr_step(d->L, d->nl, &d->top, &d->tsub, 1 - rv, cv); }
        return;
    }
    if (d->cr < d->top) d->top = d->cr;
    if (d->cr >= d->top + rv) d->top = d->cr - rv + 1;
    if (d->top < 0) d->top = 0;
    if (d->cc < d->left) d->left = d->cc;
    if (cv > 4 && d->cc >= d->left + cv) d->left = d->cc - cv + 1;
}

/* ═══ drawing ══════════════════════════════════════════════════════ */

static void text(int x, int y, const char *s, uint32_t fg, uint32_t bg, int maxw)
{
    pxui_text(x, y, s, fg, bg, maxw);
}

static void draw_tree(void)
{
    int lh = pxui_line_h(), y = 0;
    fill(0, 0, L_side, g_H - L_stat, T->side);
    char head[112]; strcpy(head, "EXPLORER  "); strncat(head, g_root[0] ? g_root : "/", 60);
    text(12, 10, head, T->gutter_fg, T->side, L_side - 20);
    y = 10 + lh + 8;
    int rowh = lh + 6;
    int vis = (g_H - L_stat - y) / rowh;
    if (g_tree_top > g_nn - vis) g_tree_top = g_nn - vis;
    if (g_tree_top < 0) g_tree_top = 0;
    for (int i = g_tree_top; i < g_nn && i < g_tree_top + vis; i++) {
        node_t *n = &g_node[i];
        int x = 12 + n->depth * 14;
        int open_here = 0;
        if (g_cur >= 0 && !strcmp(g_doc[g_cur].path, n->path)) open_here = 1;
        if (open_here) fill(0, y - 2, L_side, rowh, T->cur_line);
        char nm[64];
        strcpy(nm, n->dir ? (n->open ? "v " : "> ") : "  ");
        strncat(nm, n->name, 50);
        text(x, y, nm, n->dir ? T->side_fg : (open_here ? T->t_text : T->side_fg),
             open_here ? T->cur_line : T->side, L_side - x - 6);
        y += rowh;
    }
    fill(L_side - 1, 0, 1, g_H - L_stat, T->border);
}

static void draw_tabs(void)
{
    int lh = pxui_line_h();
    fill(L_side, 0, g_W - L_side, L_tabh, T->tab);
    int x = L_side;
    for (int i = 0; i < g_nd; i++) {
        char nm[64]; strcpy(nm, g_doc[i].name);
        if (g_doc[i].dirty) strcat(nm, " *");
        int w = pxui_text_w(nm) + 44;
        if (w < 110) w = 110;
        int on = i == g_cur;
        fill(x, 0, w, L_tabh, on ? T->tab_on : T->tab);
        if (on) fill(x, 0, w, 2, T->accent);
        text(x + 14, (L_tabh - lh) / 2, nm, on ? T->t_text : T->tab_fg, on ? T->tab_on : T->tab, w - 36);
        tab_r[i].x = x; tab_r[i].y = 0; tab_r[i].w = w; tab_r[i].h = L_tabh;
        tabx_r[i].x = x + w - 24; tabx_r[i].y = (L_tabh - lh) / 2 - 2; tabx_r[i].w = 18; tabx_r[i].h = lh + 4;
        text(x + w - 20, (L_tabh - lh) / 2, "x", T->tab_fg, on ? T->tab_on : T->tab, 14);
        fill(x + w - 1, 6, 1, L_tabh - 12, T->border);
        x += w;
    }
    fill(L_side, L_tabh - 1, g_W - L_side, 1, T->border);
}

static void draw_hex(doc_t *d);
static void draw_editor(void)
{
    static uint32_t col[4096];
    fill(L_ed_x, L_ed_y, L_ed_w, L_ed_h, T->bg);
    if (g_cur < 0) {
        int lh = pxui_line_h();
        int cx = L_ed_x + L_ed_w / 2 - 170, cy = L_ed_y + L_ed_h / 2 - 3 * lh;
        pxui_text_px(cx, cy, app_name(), 24, 1, T->t_text, T->bg, 400);
        if (g_notepad) {                    /* v0.9.19.6: its own page, not Haven Code's */
            text(cx, cy + 40, "Ctrl+N   a new page", T->gutter_fg, T->bg, 400);
            text(cx, cy + 40 + lh + 4, "Ctrl+P   open a file by name", T->gutter_fg, T->bg, 400);
            text(cx, cy + 40 + 2 * (lh + 4), "File Manager opens a text here too: double-click it", T->gutter_fg, T->bg, 400);
            return;
        }
        text(cx, cy + 40, "Ctrl+P         open a file by name", T->gutter_fg, T->bg, 400);
        text(cx, cy + 40 + lh + 4, "Ctrl+Shift+P   every command", T->gutter_fg, T->bg, 400);
        text(cx, cy + 40 + 2 * (lh + 4), "Ctrl+N         a new file", T->gutter_fg, T->bg, 400);
        text(cx, cy + 40 + 3 * (lh + 4), "Click a file in the tree to open it", T->gutter_fg, T->bg, 400);
        return;
    }
    doc_t *d = &g_doc[g_cur];
    if (d->hex) { draw_hex(d); return; }
    hl_states(d);
    int rv = rows_vis() + 1;
    int tx = L_ed_x + L_gut, x1 = L_ed_x + L_ed_w - L_mini;
    int r1, c1, r2, c2, sel = has_sel(d);
    sel_order(d, &r1, &c1, &r2, &c2);
    fill(L_ed_x, L_ed_y, L_gut - 8, L_ed_h, T->gutter);
    int wrap = WRAP, cap = cols_vis(), vr = d->top, vk = wrap ? d->tsub : 0, hl = -1, carx = -1, cary = 0;
    for (int i = 0; i < rv; i++) {
        /* this row shows columns c0 up to c9 of line r */
        int r = wrap ? vr : d->top + i;
        if (r >= d->nl) break;
        int y = L_ed_y + i * g_ch;
        line_t *l = &d->L[r];
        int c0 = wrap ? wr_from(l, vk, cap) : d->left, c9 = wrap ? c0 + wr_len(l, c0, cap) : l->n, last = c9 >= l->n;
        if (r == d->cr && d->cc >= c0 && (last || d->cc < c9)) { carx = tx + (d->cc - c0) * g_cw; cary = y; }
        if (r == d->cr && !sel) fill(tx - 4, y, x1 - tx + 4, g_ch, T->cur_line);
        /* the selection */
        if (sel && r >= r1 && r <= r2) {
            int a = r == r1 ? c1 : 0, b = r == r2 ? c2 : l->n + 1;
            if (!last && b > c9) b = c9;
            a -= c0; b -= c0;
            if (a < 0) a = 0;
            if (b > a) fill(tx + a * g_cw, y, (b - a) * g_cw, g_ch, T->sel);
        }
        /* find hits */
        if (g_find[0] && g_mode == MODE_FIND) {
            int fl = (int)strlen(g_find);
            for (int k = 0; k + fl <= l->n; k++)
                if (!memcmp(l->s + k, g_find, (size_t)fl) && (wrap ? k + fl > c0 && k < c9 : k >= c0)) {
                    int a = k > c0 ? k : c0, b = k + fl;           /* a hit can go on in the next row */
                    if (wrap && b > c9) b = c9;
                    fill(tx + (a - c0) * g_cw, y, (b - a) * g_cw, g_ch, T->find_hit);
                }
        }
        /* the line number */
        if (!wrap || !vk) {
            char num[12]; int v = r + 1, k = 0; char t[12];
            do { t[k++] = (char)('0' + v % 10); v /= 10; } while (v);
            int j = 0; while (k) num[j++] = t[--k]; num[j] = 0;
            int nx = L_ed_x + L_gut - 14 - j * g_cw;
            for (int q = 0; q < j; q++) glyph(nx + q * g_cw, y, (unsigned char)num[q], r == d->cr ? T->t_text : T->gutter_fg, L_ed_x + L_gut);
        }
        {   /* a line too long for the colours has none; until now it was not there at all */
            if (l->n < 4096 && hl != r) { hl_line(d, r, d->st ? d->st[r] : 0, col); hl = r; }
            int maxc = (x1 - tx) / g_cw + 1;
            for (int k = c0; k < c9 && k - c0 < maxc; k++)
                glyph(tx + (k - c0) * g_cw, y, (unsigned char)l->s[k], l->n < 4096 ? col[k] : T->t_text, x1);
        }
        if (wrap && !wr_step(d->L, d->nl, &vr, &vk, 1, cap)) break;
    }
    /* the caret */
    if (carx >= 0 && carx < x1) fill(carx, cary + 1, 2, g_ch - 2, T->caret);
    /* the minimap: a pixel row per line, a block per word */
    if (L_mini) {
        int mx = L_ed_x + L_ed_w - L_mini;
        fill(mx, L_ed_y, L_mini, L_ed_h, T->gutter);
        fill(mx, L_ed_y, 1, L_ed_h, T->border);
        int per = 2;
        int first = 0, cap = L_ed_h / per;
        if (d->nl > cap) {
            first = d->top - (cap - rows_vis()) / 2;
            if (first > d->nl - cap) first = d->nl - cap;
            if (first < 0) first = 0;
        }
        /* the visible part */
        int vy = L_ed_y + (d->top - first) * per;
        fill(mx + 1, vy, L_mini - 1, rows_vis() * per, T->cur_line);
        for (int i = 0; i < cap && first + i < d->nl; i++) {
            int r = first + i;
            line_t *l = &d->L[r];
            if (l->n >= 4096 || !l->n) continue;
            hl_line(d, r, d->st ? d->st[r] : 0, col);
            for (int k = 0; k < l->n && k < (L_mini - 10); k++) {
                if (l->s[k] == ' ') continue;
                uint32_t *p = g_cv + (size_t)(L_ed_y + i * per) * g_W + mx + 6 + k;
                if (L_ed_y + i * per >= g_H) break;
                *p = mix(*p, col[k], 150);
            }
        }
    }
    /* the scrollbar position, along the right edge */
    int all = d->nl, at = d->top;
    if (wrap) { all = 0; for (int r = 0; r < d->nl; r++) { if (r == d->top) at = all + d->tsub; all += wr_rows(&d->L[r], cap); } }
    if (all > rows_vis()) {
        int bh = L_ed_h * rows_vis() / all; if (bh < 20) bh = 20;
        int by = L_ed_y + (int)((long long)(L_ed_h - bh) * at / (all - rows_vis() > 0 ? all - rows_vis() : 1));
        if (by > L_ed_y + L_ed_h - bh) by = L_ed_y + L_ed_h - bh;
        fill(L_ed_x + L_ed_w - 5, by, 4, bh, T->gutter_fg);
    }
}

/* v0.9.20: the bytes: where, sixteen of them (eight in a narrow window),
   and the characters they are */
static int hex_per(void) { return (L_ed_w - 20) / g_cw >= 78 ? 16 : 8; }
static void draw_hex(doc_t *d)
{
    static const char hx[] = "0123456789ABCDEF";
    int per = hex_per(), rows = rows_vis(), all = (d->hexn + per - 1) / per, x0 = L_ed_x + 14, end = L_ed_x + L_ed_w - 8;
    if (d->top > all - rows) d->top = all - rows;
    if (d->top < 0) d->top = 0;
    if (!d->hexn) { text(x0, L_ed_y + 10, "This file is empty.", T->gutter_fg, T->bg, 300); return; }
    for (int r = 0; r < rows && d->top + r < all; r++) {
        int at = (d->top + r) * per, y = L_ed_y + r * g_ch, x = x0;
        for (int s = 24; s >= 0; s -= 4, x += g_cw) glyph(x, y, (unsigned char)hx[(at >> s) & 15], T->gutter_fg, end);
        x += 2 * g_cw;
        for (int i = 0; i < per; i++, x += 3 * g_cw + (i == 8 ? g_cw : 0)) {
            if (at + i >= d->hexn) continue;
            uint8_t c = d->hex[at + i];
            uint32_t fg = !c ? T->gutter_fg : c >= 32 && c < 127 ? T->t_text : T->t_num;
            glyph(x, y, (unsigned char)hx[c >> 4], fg, end); glyph(x + g_cw, y, (unsigned char)hx[c & 15], fg, end);
        }
        x = x0 + (7 + 2 + per * 3 + (per > 8 ? 1 : 0) + 1) * g_cw;
        for (int i = 0; i < per && at + i < d->hexn; i++) {
            uint8_t c = d->hex[at + i]; int ok = c >= 32 && c < 127;
            glyph(x + i * g_cw, y, (unsigned char)(ok ? c : '.'), ok ? T->t_str : T->gutter_fg, end);
        }
    }
    if (all > rows) {
        int bh = L_ed_h * rows / all; if (bh < 20) bh = 20;
        fill(L_ed_x + L_ed_w - 5, L_ed_y + (L_ed_h - bh) * d->top / (all - rows), 4, bh, T->gutter_fg);
    }
}
static void hex_key(doc_t *d, int key)
{
    int rows = rows_vis();
    switch (key) {
    case KEY_UP: d->top--; break;
    case KEY_DOWN: d->top++; break;
    case KEY_PGUP: d->top -= rows - 1; break;
    case KEY_PGDN: d->top += rows - 1; break;
    case KEY_HOME: d->top = 0; break;
    case KEY_END: d->top = d->hexn / hex_per(); break;
    }
    if (d->top < 0) d->top = 0;              /* draw_hex keeps the other end */
}

static void draw_panel(void)
{
    if (!g_panel) return;
    int lh = pxui_line_h();
    int y = L_panel_y, h = g_H - L_stat - y;
    fill(L_side, y, g_W - L_side, h, T->panel);
    fill(L_side, y, g_W - L_side, 1, T->border);
    text(L_side + 14, y + 6, g_running ? "OUTPUT  -  running (Ctrl+C stops)" : "OUTPUT", T->gutter_fg, T->panel, 360);
    int rows = (h - lh - 16) / g_ch;
    int first = g_npl - rows; if (first < 0) first = 0;
    for (int i = first, yy = y + lh + 12; i < g_npl; i++, yy += g_ch) {
        uint32_t c = g_plc[i] == 1 ? T->t_pre : g_plc[i] == 2 ? T->gutter_fg : T->t_text;
        for (int k = 0; g_pl[i][k]; k++)
            glyph(L_side + 14 + k * g_cw, yy, (unsigned char)g_pl[i][k], c, g_W - 8);
    }
}

/* the words of the page, and in *insel those of the selection */
static int words(doc_t *d, int *insel)
{
    int r1, c1, r2, c2, all = 0; sel_order(d, &r1, &c1, &r2, &c2);
    for (int r = 0; r < d->nl; r++) {
        const line_t *l = &d->L[r]; int in = 0, ins = 0;
        for (int k = 0; k < l->n; k++) {
            int w = l->s[k] != ' ' && l->s[k] != '\t', s = w && (r > r1 || (r == r1 && k >= c1)) && (r < r2 || (r == r2 && k < c2));
            if (w && !in) all++;
            if (s && !ins) ++*insel;
            in = w; ins = s;
        }
    }
    return all;
}
static void draw_status(void)
{
    int lh = pxui_line_h(), y = g_H - L_stat;
    fill(0, y, g_W, L_stat, T->status);
    char s[160];
    strcpy(s, "  "); strcat(s, app_name());
    if (g_cur >= 0) {
        doc_t *d = &g_doc[g_cur];
        char n[12];
        if (d->hex) {
            strcat(s, "      "); utoa((uint32_t)d->hexn, n, 10); strcat(s, n); strcat(s, " bytes      Hex, read only");
        } else {
        strcat(s, "      Ln "); utoa((uint32_t)d->cr + 1, n, 10); strcat(s, n);
        strcat(s, ", Col "); utoa((uint32_t)d->cc + 1, n, 10); strcat(s, n);
        if (g_notepad) {                    /* v0.9.21.4 */
            int a = 0, b = words(d, &a);
            strcat(s, "      ");
            if (has_sel(d)) { utoa((uint32_t)a, n, 10); strcat(s, n); strcat(s, " of "); }
            utoa((uint32_t)b, n, 10); strcat(s, n); strcat(s, b == 1 ? " word" : " words");
            if (!WRAP) strcat(s, "      No wrap");
        } else {
            strcat(s, "      Spaces: 4      UTF-8      "); strcat(s, LANG_NAME[d->lang]);
            if (WRAP) strcat(s, "      Wrap");
        }
        }
    }
    text(4, y + (L_stat - lh) / 2, s, T->status_fg, T->status, g_W - 200);
    const char *hint = g_notepad ? "Ctrl+S save   Ctrl+F find   Right-click: more" : "Ctrl+Shift+P  commands";
    text(g_W - pxui_text_w(hint) - 12, y + (L_stat - lh) / 2, hint, T->status_fg, T->status, pxui_text_w(hint) + 8);
}

static void draw_overlay(void)
{
    int lh = pxui_line_h();
    if (g_mode == MODE_FIND) {
        int w = 420, x = L_ed_x + L_ed_w - w - L_mini - 16, y = L_ed_y + 6;
        int h = g_replace_on ? 2 * (lh + 12) + 12 : lh + 24;
        fill(x - 1, y - 1, w + 2, h + 2, T->border);
        fill(x, y, w, h, T->side);
        fill(x + 10, y + 8, w - 100, lh + 8, g_find_field == 0 ? T->bg : T->gutter);
        text(x + 16, y + 12, g_find[0] ? g_find : "Find", g_find[0] ? T->t_text : T->gutter_fg, g_find_field == 0 ? T->bg : T->gutter, w - 120);
        text(x + w - 84, y + 12, "Enter  Esc", T->gutter_fg, T->side, 80);
        if (g_replace_on) {
            int y2 = y + lh + 20;
            fill(x + 10, y2, w - 100, lh + 8, g_find_field == 1 ? T->bg : T->gutter);
            text(x + 16, y2 + 4, g_repl[0] ? g_repl : "Replace", g_repl[0] ? T->t_text : T->gutter_fg, g_find_field == 1 ? T->bg : T->gutter, w - 120);
            text(x + w - 84, y2 + 4, "Ctrl+Enter all", T->gutter_fg, T->side, 84);
        }
        return;
    }
    if (g_mode == MODE_EDIT) return;
    int w = g_W * 2 / 5; if (w < 420) w = 420; if (w > g_W - 40) w = g_W - 40;
    int x = (g_W - w) / 2, y = L_tabh + 4;
    const char *hint = g_mode == MODE_PALETTE ? "Type a command" : g_mode == MODE_FILES ? "Search files by name" :
                       g_mode == MODE_GOTO ? "Line number, then Enter" : "New file name, then Enter";
    int rows = 0;
    const char *items[12]; int idx[12];
    if (g_mode == MODE_PALETTE) {
        for (int i = 0; CMDS[i] && rows < 12; i++) if (fuzzy_ok(CMDS[i], g_q)) { items[rows] = CMDS[i]; idx[rows] = i; rows++; }
    } else if (g_mode == MODE_FILES) {
        rows = files_ranked(idx, 12);
        for (int i = 0; i < rows; i++) items[i] = g_files[idx[i]];
    }
    if (g_psel >= rows) g_psel = rows ? rows - 1 : 0;
    int h = lh + 26 + rows * (lh + 8) + (rows ? 8 : 0);
    fill(x - 1, y - 1, w + 2, h + 2, T->border);
    fill(x, y, w, h, T->side);
    fill(x + 10, y + 8, w - 20, lh + 10, T->bg);
    char shown[110];
    strcpy(shown, g_mode == MODE_PALETTE ? "> " : "");
    strncat(shown, g_q, 90);
    text(x + 16, y + 13, g_q[0] || g_mode == MODE_PALETTE ? shown : hint, g_q[0] ? T->t_text : T->gutter_fg, T->bg, w - 40);
    for (int i = 0; i < rows; i++) {
        int yy = y + lh + 26 + i * (lh + 8);
        if (i == g_psel) fill(x + 4, yy - 3, w - 8, lh + 8, T->sel);
        text(x + 16, yy, items[i], T->t_text, i == g_psel ? T->sel : T->side, w - 32);
    }
    (void)idx;
}

static void render(void)
{
    if (!pxui_begin()) return;
    int w, h;
    g_cv = vga_wm_canvas(&w, &h);
    g_W = w; g_H = h;
    font_make();
    layout();
    if (g_cur >= 0) {
        doc_t *d = &g_doc[g_cur];
        if (!d->hex && d->top > d->nl - 1) d->top = d->nl - 1;
        if (d->top < 0) d->top = 0;
        if (!WRAP || d->hex) d->tsub = 0;
        else { int n = wr_rows(&d->L[d->top], cols_vis()); if (d->tsub >= n) d->tsub = n - 1; d->left = 0; }
    }
    if (g_side) draw_tree();
    draw_tabs();
    draw_editor();
    draw_panel();
    draw_status();
    draw_overlay();
    pxui_present();
    pxui_end();
}

/* ═══ commands ═════════════════════════════════════════════════════ */

static void toast_msg(const char *s) { toast_info(s); }

static int open_doc(const char *path)
{
    for (int i = 0; i < g_nd; i++) if (!strcmp(g_doc[i].path, path)) { g_cur = i; return 1; }
    /* an untouched empty page makes room for the file */
    if (g_nd == 1 && !g_doc[0].path[0] && !g_doc[0].dirty) { doc_free(&g_doc[0]); g_nd = 0; g_cur = -1; }
    if (g_nd == HC_MAXDOC) { say("close a tab first (8 at most)"); return 0; }
    if (!doc_load(&g_doc[g_nd], path)) { say("could not open that file"); return 0; }
    g_cur = g_nd++;
    return 1;
}

static void new_page(void)
{
    if (g_nd == HC_MAXDOC) { say("close a tab first (8 at most)"); return; }
    if (doc_blank(&g_doc[g_nd])) g_cur = g_nd++;
}

static int ask_save(doc_t *d)
{
    static const char *const b[] = { "Save", "Don't save", "Cancel" };
    char q[96]; strcpy(q, "Save the changes to "); strncat(q, d->name, 40); strcat(q, "?");
    int r = pxui_dialog(app_name(), q, b, 3);
    if (r == 0) return doc_save(d) == 1;
    return r == 1;      /* 1 go on, 0 cancel */
}

static void close_doc(int i)
{
    if (i < 0 || i >= g_nd) return;
    if (g_doc[i].dirty && !ask_save(&g_doc[i])) return;
    doc_free(&g_doc[i]);
    memmove(&g_doc[i], &g_doc[i + 1], (size_t)(g_nd - i - 1) * sizeof(doc_t));
    memset(&g_doc[g_nd - 1], 0, sizeof(doc_t));
    g_nd--;
    if (g_cur >= g_nd) g_cur = g_nd - 1;
}

/* A program that prints in a tight loop must not spend its time drawing
   the window: at most 25 frames a second, and one more at the end. */
extern uint32_t boot_ms(void);
static void out_hook(const char *s, int n)
{
    static uint32_t last;
    panel_put(s, n, 0);
    uint32_t now = boot_ms();
    if (now - last >= 40) { render(); last = boot_ms(); }
}

/* what an H program reads: a box over the window, the answer kept in the
   output like in a terminal. Cancel or Esc ends the program. */
static int h_in(char *buf, int cap)
{
    const char *q = g_npl ? g_pl[g_npl - 1] : "";
    char msg[PL_W];
    strcpy(msg, q[0] ? q : "The program asks for a value");
    render();
    buf[0] = 0;
    if (!pxui_prompt_any("Program input", msg, buf, cap, 0)) return 0;
    panel_put(buf, (int)strlen(buf), 0); panel_put("\n", 1, 0);
    render();
    return 1;
}
static int g_h_ended;
static int h_stop(void)
{
    static uint32_t last;
    uint32_t now = boot_ms();
    if (now - last < 20) return 0;
    last = now;
    render();
    int k = keyboard_getchar();          /* also lets the other windows run */
    if (k == 27 || keyboard_take_ctrl_c()) { g_h_ended = 1; return 1; }
    return 0;
}

static void run_current(void)
{
    if (g_cur < 0) return;
    doc_t *d = &g_doc[g_cur];
    if (d->hex) { say("a file shown as bytes does not run"); return; }
    if (is_dot_h(d->name)) { int l = h_or_c(d); if (l != d->lang) { d->lang = l; d->st_ok = 0; } }
    if (d->lang != LANG_PY && d->lang != LANG_H) {
        const char *a = "F5 runs Python (.py) and H (.boot, .h) programs.\n";
        const char *b = "Programs in C are built on a PC, with the HavenDOS SDK.\n";
        g_panel = 1; g_npl = 0;
        panel_put(a, (int)strlen(a), 2);
        panel_put(b, (int)strlen(b), 2);
        return;
    }
    if (d->lang == LANG_PY && (!python_main || !python_set_output)) return;
    if (d->dirty) doc_save(d);
    g_panel = 1; g_npl = 0; g_running = 1;
    char hdr[200]; strcpy(hdr, d->lang == LANG_H ? "> h " : "> python "); strncat(hdr, d->path, 150); strcat(hdr, "\n");
    panel_put(hdr, (int)strlen(hdr), 1);
    render();
    if (d->lang == LANG_H) {
        int n; char *src = raw_text(d, 0, 0, d->nl - 1, d->L[d->nl - 1].n, &n);
        int r = 1;
        g_h_ended = 0;
        if (boot_busy()) {
            const char *b = "Another window is running an H program. End that one first.\n";
            panel_put(b, (int)strlen(b), 2); r = 0;
        } else if (src) {
            boot_set_io(out_hook, h_in, h_stop);
            r = boot_run_source(src);
            boot_set_io(0, 0, 0);
        }
        if (src) kfree(src);
        g_running = 0;
        const char *m = g_h_ended ? "\n[stopped]\n" : r ? "\n[done]\n" : "\n[ended with an error]\n";
        panel_put(m, (int)strlen(m), 2);
        return;
    }
    python_set_output(out_hook);
    {   /* from the top of the disk: Python resolves a bare path against the
           Terminal's folder (make_path), and "/" means the top */
        char abs[FM_PATH + 4]; abs[0] = 0;
        if (d->path[0] != '/') strcpy(abs, "/");
        strncat(abs, d->path, sizeof abs - 2);
        python_main(abs);
    }
    python_set_output(0);
    g_running = 0;
    panel_put("\n[done]\n", 8, 2);
}

static void toggle_comment(doc_t *d)
{
    const char *mark = d->lang == LANG_PY || d->lang == LANG_MAKE ? "# " : d->lang == LANG_ASM ? "; " : d->lang == LANG_H ? "rem " : "// ";
    int ml = (int)strlen(mark);
    int r1, c1, r2, c2;
    sel_order(d, &r1, &c1, &r2, &c2);
    if (!has_sel(d)) { r1 = r2 = d->cr; }
    int all = 1;
    for (int r = r1; r <= r2; r++) {
        line_t *l = &d->L[r]; int k = 0; while (k < l->n && l->s[k] == ' ') k++;
        if (k < l->n && strncmp(l->s + k, mark, (size_t)(ml - 1)) != 0) all = 0;
    }
    d->group++;
    for (int r = r1; r <= r2; r++) {
        line_t *l = &d->L[r]; int k = 0; while (k < l->n && l->s[k] == ' ') k++;
        if (k == l->n) continue;
        if (all) {
            int cut = (k + ml <= l->n && !strncmp(l->s + k, mark, (size_t)ml)) ? ml : ml - 1;
            ed_delete_range(d, r, k, r, k + cut);
        } else {
            d->cr = r; d->cc = k; d->ar = r; d->ac = k;
            ed_insert(d, mark, ml);
        }
    }
    d->group++;
}

static void find_next(doc_t *d, int from_r, int from_c)
{
    int fl = (int)strlen(g_find);
    if (!fl) return;
    for (int pass = 0; pass < 2; pass++)
        for (int r = pass ? 0 : from_r; r < d->nl; r++) {
            line_t *l = &d->L[r];
            for (int k = (r == from_r && !pass) ? from_c : 0; k + fl <= l->n; k++)
                if (!memcmp(l->s + k, g_find, (size_t)fl)) {
                    d->ar = r; d->ac = k; d->cr = r; d->cc = k + fl; d->want = d->cc;
                    return;
                }
        }
    say("not found");
}

static void replace_one(doc_t *d)
{
    int fl = (int)strlen(g_find);
    int r1, c1, r2, c2; sel_order(d, &r1, &c1, &r2, &c2);
    if (has_sel(d) && r1 == r2 && c2 - c1 == fl && !memcmp(d->L[r1].s + c1, g_find, (size_t)fl)) {
        d->group++;
        ed_delete_sel(d);
        ed_insert(d, g_repl, (int)strlen(g_repl));
        d->group++;
    }
    find_next(d, d->cr, d->cc);
}

static void replace_all(doc_t *d)
{
    int fl = (int)strlen(g_find), n = 0;
    if (!fl) return;
    d->group++;
    for (int r = 0; r < d->nl; r++)
        for (int k = 0; k + fl <= d->L[r].n; k++)
            if (!memcmp(d->L[r].s + k, g_find, (size_t)fl)) {
                int g = d->group;
                ed_delete_range(d, r, k, r, k + fl);
                d->group = g;
                d->cr = r; d->cc = k;
                ed_insert(d, g_repl, (int)strlen(g_repl));
                k += (int)strlen(g_repl) - 1; n++;
            }
    d->group++;
    char m[48]; strcpy(m, "Replaced "); char t[12]; utoa((uint32_t)n, t, 10); strcat(m, t); toast_msg(m);
}

static void home_dir(char *out)
{
    const char *u = current_username ? current_username() : 0;
    if (u && u[0]) { strcpy(out, "HOME/"); strncat(out, u, 40); }
    else strcpy(out, "");
    if (out[0] && !vfs_is_dir(out)) out[0] = 0;      /* no home folder: the top of the disk */
}

/* v0.9.20: the same file as bytes, and back */
static void hex_toggle(doc_t *d)
{
    char p[FM_PATH];
    if (!d->path[0] || d->dirty) { say("save it first: the bytes are the file's"); return; }
    strcpy(p, d->path);
    int hex = !d->hex;
    if (!hex && looks_binary((const char *)d->hex, d->hexn)) { say("this file is not text"); return; }
    doc_free(d);
    g_open_hex = hex;
    if (!doc_load(d, p)) { doc_blank(d); say("could not open that file"); }
}

static void run_command(int i)
{
    doc_t *d = g_cur >= 0 ? &g_doc[g_cur] : 0;
    g_mode = MODE_EDIT;
    /* bytes have no lines to go to, find in or change */
    if (d && d->hex && (i == 3 || (i >= 13 && i <= 18))) { say("this file is shown as bytes"); return; }
    switch (i) {
    case 23: if (d) hex_toggle(d); break;
    case 24: WRAP = !WRAP; if (d) { d->tsub = 0; scroll_to_caret(d); } break;
    case 25:
        if (d && d->hex) say("this file is shown as bytes");
        else if (d) { int r = doc_save_as(d); if (r == 1) { toast_msg("Saved"); if (g_side) { char h[96]; strcpy(h, g_root); tree_root(h); } } else if (!r) say("could not save"); }
        break;
    case 0:
        if (g_notepad) { new_page(); break; }
        g_mode = MODE_NEWFILE; g_q[0] = 0; break;
    case 1: if (d) { int r = doc_save(d); if (r == 1) toast_msg("Saved"); else if (!r) say("could not save"); } break;
    case 2: close_doc(g_cur); break;
    case 3: if (d) { g_mode = MODE_GOTO; g_q[0] = 0; } break;
    case 4: run_current(); break;
    case 5: g_side = !g_side; break;
    case 6: g_panel = !g_panel; break;
    case 7: g_mini = !g_mini; break;
    case 8: case 9: case 10: g_theme = i - 8; if (d) d->st_ok = 0; break;
    case 11: if (g_ch < 32) { g_ch += 2; g_cw = g_ch / 2; } break;
    case 12: if (g_ch > 12) { g_ch -= 2; g_cw = g_ch / 2; } break;
    case 13: if (d) { g_mode = MODE_FIND; g_replace_on = 0; g_find_field = 0; } break;
    case 14: if (d) { g_mode = MODE_FIND; g_replace_on = 1; g_find_field = 0; } break;
    case 15: if (d) { d->ar = 0; d->ac = 0; d->cr = d->nl - 1; d->cc = d->L[d->nl - 1].n; } break;
    case 16: if (d) ed_undo(d, 0); break;
    case 17: if (d) ed_undo(d, 1); break;
    case 18: if (d) toggle_comment(d); break;
    case 19: { char h[96]; home_dir(h); tree_root(h); } break;
    case 20: tree_root("/usb"); break;
    case 21: tree_root(""); break;
    case 22:
        if (d) {
            extern int desktop_pin_file(const char *path) __attribute__((weak));
            int r = desktop_pin_file && d->path[0] ? desktop_pin_file(d->path) : -1;
            toast_msg(r > 0 ? "On the desktop now" : r == 0 ? "It is already on the desktop" : "The desktop is full");
        }
        break;
    }
}

/* ═══ keys ═════════════════════════════════════════════════════════ */

static void move_caret(doc_t *d, int key, int mods)
{
    int shift = mods & KMOD_SHIFT, ctrl = mods & KMOD_CTRL;
    if (!shift && has_sel(d) && (key == KEY_LEFT || key == KEY_RIGHT)) {
        int r1, c1, r2, c2; sel_order(d, &r1, &c1, &r2, &c2);
        if (key == KEY_LEFT) { d->cr = r1; d->cc = c1; } else { d->cr = r2; d->cc = c2; }
        d->ar = d->cr; d->ac = d->cc; d->want = d->cc;
        return;
    }
    line_t *l = &d->L[d->cr];
    if (WRAP && !ctrl && (key == KEY_UP || key == KEY_DOWN || key == KEY_PGUP || key == KEY_PGDN)) {
        /* by the rows on the screen, not by the lines of the file */
        int cap = cols_vis(), from, k = wr_row(l, d->cc, cap, &from), page = rows_vis() - 1, by = key == KEY_UP ? -1 : key == KEY_DOWN ? 1 : key == KEY_PGUP ? -page : page;
        if (g_vx < 0) g_vx = d->cc - from;
        wr_step(d->L, d->nl, &d->cr, &k, by, cap);
        d->cc = d->want = wr_col(&d->L[d->cr], k, g_vx, cap);
        if (by != 1 && by != -1) view_scroll(d, by);
        if (!shift) { d->ar = d->cr; d->ac = d->cc; }
        d->group++;
        return;
    }
    switch (key) {
    case KEY_LEFT:
        if (ctrl) {
            if (d->cc == 0 && d->cr > 0) { d->cr--; d->cc = d->L[d->cr].n; break; }
            while (d->cc > 0 && l->s[d->cc - 1] == ' ') d->cc--;
            while (d->cc > 0 && is_id(l->s[d->cc - 1])) d->cc--;
        } else if (d->cc > 0) d->cc--;
        else if (d->cr > 0) { d->cr--; d->cc = d->L[d->cr].n; }
        d->want = d->cc; break;
    case KEY_RIGHT:
        if (ctrl) {
            if (d->cc == l->n && d->cr < d->nl - 1) { d->cr++; d->cc = 0; break; }
            while (d->cc < l->n && is_id(l->s[d->cc])) d->cc++;
            while (d->cc < l->n && l->s[d->cc] == ' ') d->cc++;
            if (d->cc < l->n && !is_id(l->s[d->cc])) d->cc++;
        } else if (d->cc < l->n) d->cc++;
        else if (d->cr < d->nl - 1) { d->cr++; d->cc = 0; }
        d->want = d->cc; break;
    case KEY_UP:   if (ctrl) { view_scroll(d, -1); return; }
                   if (d->cr > 0) d->cr--;
                   d->cc = d->want; break;
    case KEY_DOWN: if (ctrl) { view_scroll(d, 1); return; }
                   if (d->cr < d->nl - 1) d->cr++;
                   d->cc = d->want; break;
    case KEY_PGUP: d->cr -= rows_vis() - 1; if (d->cr < 0) d->cr = 0; d->top -= rows_vis() - 1; d->cc = d->want; break;
    case KEY_PGDN: d->cr += rows_vis() - 1; if (d->cr > d->nl - 1) d->cr = d->nl - 1; d->top += rows_vis() - 1; d->cc = d->want; break;
    case KEY_HOME:
        if (ctrl) { d->cr = 0; d->cc = 0; }
        else { int k = 0; while (k < l->n && l->s[k] == ' ') k++; d->cc = d->cc == k ? 0 : k; }
        d->want = d->cc; break;
    case KEY_END:
        if (ctrl) { d->cr = d->nl - 1; }
        d->cc = d->L[d->cr].n; d->want = d->cc; break;
    }
    if (d->cc > d->L[d->cr].n) d->cc = d->L[d->cr].n;
    if (!shift) { d->ar = d->cr; d->ac = d->cc; }
    d->group++;
}

static void type_key(doc_t *d, int key)
{
    if (key == '\n') {
        line_t *l = &d->L[d->cr];
        int ind = 0; while (ind < l->n && ind < d->cc && l->s[ind] == ' ') ind++;
        char last = 0;
        for (int k = d->cc - 1; k >= 0; k--) if (l->s[k] != ' ') { last = l->s[k]; break; }
        if (last == '{' || (last == ':' && d->lang == LANG_PY)) ind += 4;
        char buf[130]; int n = 0;
        buf[n++] = '\n';
        for (int i = 0; i < ind && n < 128; i++) buf[n++] = ' ';
        d->group++;
        ed_delete_sel(d);
        ed_insert(d, buf, n);
        d->group++;
        return;
    }
    if (key == '\t') {
        int sp = 4 - (d->cc % 4);
        d->group++;
        ed_delete_sel(d);
        ed_insert(d, "    ", sp);
        d->group++;
        return;
    }
    char c = (char)key;
    if (has_sel(d)) ed_delete_sel(d);
    /* a closing bracket that is already there is stepped over */
    line_t *l = &d->L[d->cr];
    if ((c == ')' || c == ']' || c == '}') && d->cc < l->n && l->s[d->cc] == c) {
        d->cc++; d->ar = d->cr; d->ac = d->cc; return;
    }
    if (c == ' ' || c == '(' || c == '.') d->group++;
    ed_insert(d, &c, 1);
    /* and pairs: ( [ { " ' get their closing half */
    char close = c == '(' ? ')' : c == '[' ? ']' : c == '{' ? '}' : 0;
    if (close) {
        int er, ec, r = d->cr, cc = d->cc;
        char *cp = (char *)kmalloc(2); if (cp) { cp[0] = close; cp[1] = 0; }
        raw_insert(d, r, cc, &close, 1, &er, &ec);
        if (cp) undo_push(d, 1, r, cc, cp, 1);
    }
}

static void backspace(doc_t *d, int del)
{
    if (has_sel(d)) { ed_delete_sel(d); return; }
    d->group++;
    if (del) {
        if (d->cc < d->L[d->cr].n) ed_delete_range(d, d->cr, d->cc, d->cr, d->cc + 1);
        else if (d->cr < d->nl - 1) ed_delete_range(d, d->cr, d->cc, d->cr + 1, 0);
        return;
    }
    if (d->cc > 0) {
        line_t *l = &d->L[d->cr];
        /* four spaces of indent go at once */
        int k = 0; while (k < d->cc && l->s[k] == ' ') k++;
        if (k == d->cc && d->cc >= 4) { ed_delete_range(d, d->cr, d->cc - (d->cc % 4 ? d->cc % 4 : 4), d->cr, d->cc); return; }
        /* deleting an opening bracket takes an empty closing one with it */
        char a = l->s[d->cc - 1], b = d->cc < l->n ? l->s[d->cc] : 0;
        if ((a == '(' && b == ')') || (a == '[' && b == ']') || (a == '{' && b == '}'))
            ed_delete_range(d, d->cr, d->cc - 1, d->cr, d->cc + 1);
        else ed_delete_range(d, d->cr, d->cc - 1, d->cr, d->cc);
    } else if (d->cr > 0) {
        int pr = d->cr - 1, pc = d->L[pr].n;
        ed_delete_range(d, pr, pc, d->cr, 0);
    }
}

static void copy_sel(doc_t *d, int cut)
{
    int r1, c1, r2, c2, n;
    if (!has_sel(d)) {                     /* no selection: the whole line, as VS Code does */
        r1 = d->cr; c1 = 0; r2 = d->cr; c2 = d->L[d->cr].n;
        char *t = raw_text(d, r1, c1, r2, c2, &n);
        if (t) {
            char *t2 = (char *)kmalloc((uint32_t)n + 2);
            if (t2) { memcpy(t2, t, (size_t)n); t2[n] = '\n'; clip_set(t2, n + 1); kfree(t2); }
            kfree(t);
        }
        if (cut) {
            d->group++;
            if (d->cr < d->nl - 1) ed_delete_range(d, d->cr, 0, d->cr + 1, 0);
            else ed_delete_range(d, d->cr, 0, d->cr, d->L[d->cr].n);
        }
        return;
    }
    sel_order(d, &r1, &c1, &r2, &c2);
    char *t = raw_text(d, r1, c1, r2, c2, &n);
    if (t) { clip_set(t, n); kfree(t); }
    if (cut) ed_delete_sel(d);
}

static void paste(doc_t *d)
{
    int n = clip_len();
    if (n <= 0) return;
    char *t = (char *)kmalloc((uint32_t)n + 1);
    if (!t) return;
    n = clip_get(t, n + 1);
    d->group++;
    ed_delete_sel(d);
    ed_insert(d, t, n);
    d->group++;
    kfree(t);
}

/* a text field key for the overlays; 1 if it changed */
static int field_key(char *buf, int cap, int key)
{
    int n = (int)strlen(buf);
    if (key == '\b') { if (n) buf[n - 1] = 0; return 1; }
    if (key >= 32 && key < 127 && n < cap - 1) { buf[n] = (char)key; buf[n + 1] = 0; return 1; }
    return 0;
}

static int overlay_key(int key, int mods)
{
    doc_t *d = g_cur >= 0 ? &g_doc[g_cur] : 0;
    if (g_mode == MODE_EDIT) return 0;
    if (key == 0x1B) { g_mode = MODE_EDIT; return 1; }
    if (g_mode == MODE_FIND) {
        if (key == '\t' && g_replace_on) { g_find_field ^= 1; return 1; }
        if (key == '\n') {
            if (!d) return 1;
            if (g_find_field == 1) { if (mods & KMOD_CTRL) replace_all(d); else replace_one(d); }
            else find_next(d, d->cr, d->cc);
            scroll_to_caret(d);
            return 1;
        }
        if (key == KEY_EXT(0x3D)) { if (d) { find_next(d, d->cr, d->cc); scroll_to_caret(d); } return 1; }
        if (field_key(g_find_field ? g_repl : g_find, 96, key)) {
            if (!g_find_field && d && g_find[0]) {
                int r1, c1, r2, c2; sel_order(d, &r1, &c1, &r2, &c2);
                find_next(d, r1, c1); scroll_to_caret(d);
            }
            return 1;
        }
        return 0;     /* other keys reach the editor */
    }
    if (key == KEY_UP) { if (g_psel > 0) g_psel--; return 1; }
    if (key == KEY_DOWN) { g_psel++; return 1; }
    if (key == '\n') {
        if (g_mode == MODE_PALETTE) {
            int rows = 0;
            for (int i = 0; CMDS[i]; i++) if (fuzzy_ok(CMDS[i], g_q)) { if (rows == g_psel) { run_command(i); return 1; } rows++; }
            g_mode = MODE_EDIT;
        } else if (g_mode == MODE_FILES) {
            int idx[12], rows = files_ranked(idx, 12);
            if (g_psel < rows) open_doc(g_files[idx[g_psel]]);
            g_mode = MODE_EDIT;
        } else if (g_mode == MODE_GOTO && d) {
            int n = 0; for (const char *p = g_q; *p >= '0' && *p <= '9'; p++) n = n * 10 + (*p - '0');
            if (n >= 1) { d->cr = n - 1 < d->nl ? n - 1 : d->nl - 1; d->cc = 0; d->ar = d->cr; d->ac = 0; d->top = d->cr - rows_vis() / 2; if (d->top < 0) d->top = 0; d->tsub = 0; if (WRAP) scroll_to_caret(d); }
            g_mode = MODE_EDIT;
        } else if (g_mode == MODE_NEWFILE) {
            if (g_q[0]) {
                char p[FM_PATH]; strcpy(p, g_root);
                if (p[0] && p[strlen(p) - 1] != '/') strcat(p, "/");
                strncat(p, g_q, 100);
                if (!vfs_exists(p)) vfs_write(p, "", 0);
                if (open_doc(p)) tree_root(g_root);
            }
            g_mode = MODE_EDIT;
        }
        return 1;
    }
    if (field_key(g_q, sizeof g_q, key)) { g_psel = 0; return 1; }
    return 1;
}

static void editor_key(int key, int mods)
{
    int ctrl = mods & KMOD_CTRL, shift = mods & KMOD_SHIFT;
    doc_t *d = g_cur >= 0 ? &g_doc[g_cur] : 0;
    if (key != KEY_UP && key != KEY_DOWN && key != KEY_PGUP && key != KEY_PGDN) g_vx = -1;
    if ((mods & KMOD_ALT) && (key == 'z' || key == 'Z')) { run_command(24); return; }     /* Alt+Z */
    if (ctrl && ((key >= 'a' && key <= 'z') || (key >= 'A' && key <= 'Z'))) key &= 0x1F;
    /* Ctrl+letter arrives as 1..26; Ctrl+H and Ctrl+I and Ctrl+J share
       codes with Backspace, Tab and Enter, so Ctrl is asked */
    if (key == 16 && ctrl) {                       /* Ctrl+P, Ctrl+Shift+P */
        g_q[0] = 0; g_psel = 0;
        if (shift) g_mode = MODE_PALETTE;
        else { g_nf = 0; collect(g_root, 0); g_mode = MODE_FILES; }
        return;
    }
    if (key == 14 && ctrl) { run_command(0); return; }                 /* Ctrl+N */
    if (key == 19 && ctrl) { run_command(shift ? 25 : 1); return; }    /* Ctrl+S, Ctrl+Shift+S */
    if (key == 23 && ctrl) { run_command(2); return; }                 /* Ctrl+W */
    if (key == 7 && ctrl)  { run_command(3); return; }                 /* Ctrl+G */
    if (key == 2 && ctrl)  { g_side = !g_side; return; }               /* Ctrl+B */
    if (key == '\n' && ctrl && !d) { g_panel = !g_panel; return; }
    if (key == 10 && ctrl) { g_panel = !g_panel; return; }             /* Ctrl+J */
    if (key == KEY_EXT(0x3F) || (key == 18 && ctrl)) { run_command(4); return; }   /* F5, Ctrl+R */
    if (key == '\t' && ctrl) { if (g_nd) g_cur = (g_cur + (shift ? g_nd - 1 : 1)) % g_nd; return; }
    if ((key == '=' || key == '+') && ctrl) { run_command(11); return; }
    if (key == '-' && ctrl) { run_command(12); return; }
    if (!d) return;
    if (d->hex) { hex_key(d, key); return; }
    if (key == 6 && ctrl)  { run_command(13); return; }                /* Ctrl+F */
    if (key == 8 && ctrl)  { run_command(14); return; }                /* Ctrl+H */
    if (key == KEY_EXT(0x3D)) { find_next(d, d->cr, d->cc); scroll_to_caret(d); return; }   /* F3 */
    if (key == 1 && ctrl)  { run_command(15); return; }                /* Ctrl+A */
    if (key == 3 && ctrl)  { copy_sel(d, 0); return; }                 /* Ctrl+C */
    if (key == 24 && ctrl) { copy_sel(d, 1); scroll_to_caret(d); return; }
    if (key == 22 && ctrl) { paste(d); scroll_to_caret(d); return; }
    if (key == 26 && ctrl) { if (shift) ed_undo(d, 1); else ed_undo(d, 0); scroll_to_caret(d); return; }
    if (key == 25 && ctrl) { ed_undo(d, 1); scroll_to_caret(d); return; }
    if (key == '/' && ctrl) { toggle_comment(d); return; }
    if (key == '\t' && shift) {                    /* unindent the line(s) */
        int r1, c1, r2, c2; sel_order(d, &r1, &c1, &r2, &c2);
        if (!has_sel(d)) r1 = r2 = d->cr;
        d->group++;
        for (int r = r1; r <= r2; r++) {
            int k = 0; while (k < 4 && k < d->L[r].n && d->L[r].s[k] == ' ') k++;
            if (k) { int g = d->group; ed_delete_range(d, r, 0, r, k); d->group = g; }
        }
        d->group++;
        return;
    }
    if (key == '\t' && has_sel(d) && d->cr != d->ar) {   /* indent the lines */
        int r1, c1, r2, c2; sel_order(d, &r1, &c1, &r2, &c2);
        d->group++;
        for (int r = r1; r <= r2; r++) { int g = d->group; d->cr = d->ar = r; d->cc = d->ac = 0; ed_insert(d, "    ", 4); d->group = g; }
        d->ar = r1; d->ac = 0; d->cr = r2; d->cc = d->L[r2].n;
        d->group++;
        return;
    }
    switch (key) {
    case KEY_LEFT: case KEY_RIGHT: case KEY_UP: case KEY_DOWN:
    case KEY_PGUP: case KEY_PGDN: case KEY_HOME: case KEY_END:
        move_caret(d, key, mods);
        if (!(key == KEY_UP && ctrl) && !(key == KEY_DOWN && ctrl)) scroll_to_caret(d);
        return;
    case '\b':    backspace(d, 0); scroll_to_caret(d); return;
    case KEY_DEL: backspace(d, 1); scroll_to_caret(d); return;
    }
    if (key == '\n' || key == '\t' || (key >= 32 && key < 127)) { type_key(d, key); scroll_to_caret(d); }
}

/* ═══ the mouse ════════════════════════════════════════════════════ */

static int g_drag, g_drag_mini;

static void caret_at(doc_t *d, int mx, int my, int *r, int *c)
{
    if (WRAP) {
        int k = d->tsub, x = mx - L_ed_x - L_gut + g_cw / 2;
        *r = d->top;
        wr_step(d->L, d->nl, r, &k, (my - L_ed_y) / g_ch, cols_vis());
        *c = wr_col(&d->L[*r], k, x < 0 ? 0 : x / g_cw, cols_vis());
        return;
    }
    *r = d->top + (my - L_ed_y) / g_ch;
    if (*r < 0) *r = 0;
    if (*r > d->nl - 1) *r = d->nl - 1;
    *c = d->left + (mx - L_ed_x - L_gut + g_cw / 2) / g_cw;
    if (*c < 0) *c = 0;
    if (*c > d->L[*r].n) *c = d->L[*r].n;
}

/* v0.9.21.4: a right-click in the text. Outside the selection it moves the caret there first. */
static void edit_menu(doc_t *d, int mx, int my)
{
    static const char *const it[] = { "Cut", "Copy", "Paste", "Select all", "Undo", "Find", "Save", "Save As...", "Word wrap: on", "Word wrap: off" };
    const char *m[9]; int r, c, r1, c1, r2, c2;
    caret_at(d, mx, my, &r, &c);
    sel_order(d, &r1, &c1, &r2, &c2);
    if (!has_sel(d) || r < r1 || r > r2 || (r == r1 && c < c1) || (r == r2 && c > c2)) { d->cr = d->ar = r; d->cc = d->ac = d->want = c; d->group++; }
    for (int i = 0; i < 9; i++) m[i] = it[i];
    m[8] = it[WRAP ? 9 : 8];                  /* what a click does */
    g_drag = 0; g_vx = -1;
    render();
    switch (pxui_menu(mx, my, m, 9)) {
    case 0: copy_sel(d, 1); scroll_to_caret(d); break;
    case 1: copy_sel(d, 0); break;
    case 2: paste(d); scroll_to_caret(d); break;
    case 3: run_command(15); break;
    case 4: run_command(16); scroll_to_caret(d); break;
    case 5: run_command(13); break;
    case 6: run_command(1); break;
    case 7: run_command(25); break;
    case 8: run_command(24); break;
    }
}

static void mouse(const pxui_in_t *in, int mods)
{
    int mx = in->mx, my = in->my;
    doc_t *d = g_cur >= 0 ? &g_doc[g_cur] : 0;
    if (in->wheel) {
        if (g_side && mx < L_side) g_tree_top -= in->wheel * 3;
        else if (d && d->hex) { d->top -= in->wheel * 3; if (d->top < 0) d->top = 0; }
        else if (d) view_scroll(d, -in->wheel * 3);
    }
    if (in->right && d && !d->hex && g_mode == MODE_EDIT && mx >= L_ed_x && my >= L_ed_y && my < L_ed_y + L_ed_h) { edit_menu(d, mx, my); return; }
    if (!in->pressed && !(in->down && g_drag) && !in->released) return;
    if (in->released) { g_drag = 0; g_drag_mini = 0; return; }
    if (in->pressed && g_mode != MODE_EDIT && g_mode != MODE_FIND) g_mode = MODE_EDIT;
    /* the tree */
    if (in->pressed && g_side && mx < L_side && my < g_H - L_stat) {
        int lh = pxui_line_h(), rowh = lh + 6, y0 = 10 + lh + 8;
        int i = g_tree_top + (my - y0 + 2) / rowh;
        if (my >= y0 - 2 && i >= 0 && i < g_nn) {
            if (g_node[i].dir) { if (g_node[i].open) tree_close_at(i); else tree_open_at(i); }
            else open_doc(g_node[i].path);
        }
        return;
    }
    /* the tabs */
    if (in->pressed && my < L_tabh) {
        for (int i = 0; i < g_nd; i++) {
            if (pxui_hit(tabx_r[i], in)) { close_doc(i); return; }
            if (pxui_hit(tab_r[i], in)) { g_cur = i; return; }
        }
        return;
    }
    if (!d || d->hex) return;
    /* the minimap */
    if (L_mini && mx >= L_ed_x + L_ed_w - L_mini && my >= L_ed_y && my < L_ed_y + L_ed_h) {
        if (in->pressed) g_drag_mini = 1;
        if (g_drag_mini || in->pressed) {
            int cap = L_ed_h / 2, first = 0;
            if (d->nl > cap) { first = d->top - (cap - rows_vis()) / 2; if (first > d->nl - cap) first = d->nl - cap; if (first < 0) first = 0; }
            d->top = first + (my - L_ed_y) / 2 - rows_vis() / 2;
            if (d->top < 0) d->top = 0;
            if (d->top > d->nl - 1) d->top = d->nl - 1;
            d->tsub = 0;
        }
        return;
    }
    /* the text */
    if (my >= L_ed_y && my < L_ed_y + L_ed_h && mx >= L_ed_x) {
        int r, c;
        caret_at(d, mx, my, &r, &c);
        if (in->pressed) {
            d->cr = r; d->cc = c; d->want = c; g_vx = -1;
            if (!(mods & KMOD_SHIFT)) { d->ar = r; d->ac = c; }
            if (in->dbl) {                 /* a word */
                line_t *l = &d->L[r]; int a = c, b = c;
                while (a > 0 && is_id(l->s[a - 1])) a--;
                while (b < l->n && is_id(l->s[b])) b++;
                d->ar = r; d->ac = a; d->cc = b;
            }
            g_drag = 1;
            d->group++;
        } else if (g_drag && in->down) {
            d->cr = r; d->cc = c; d->want = c;
            if (my > L_ed_y + L_ed_h - g_ch) view_scroll(d, 1);
            if (my < L_ed_y + g_ch) view_scroll(d, -1);
        }
    }
}

/* ═══ the app ══════════════════════════════════════════════════════ */

static char g_open_arg[FM_PATH];
void hcode_open_hex(void) { g_open_hex = 1; }        /* the next file, as bytes */
#ifdef RING3_APP
extern int hcode_take_open(char *path, int *hex);
#else
/* for the one in ring 3: the file it is asked to open */
int  hcode_take_open(char *path, int *hex)
{
    int r = g_open_arg[0] != 0;
    strcpy(path, g_open_arg); *hex = g_open_hex;
    if (r) g_open_arg[0] = 0, g_open_hex = 0;
    return r;
}
#endif
void hcode_set_open(const char *path) { strncpy(g_open_arg, path ? path : "", sizeof g_open_arg - 1); }

/* v0.9.19: the Text Editor is this editor, plainer: no folder tree, no
   minimap, the light theme, and the window's name in the status bar.
   Kyan: "some apps still use the old style" -- the old editor was a grid
   of characters. `edit <file>` in the Terminal still opens that one. */
void app_hcode(void);
static int g_hc_running;
/* v0.9.19.7: Haven Code was opened with the Text Editor open. They share
   the open files, so that window becomes Haven Code, files and all. */
static struct { int side, mini, theme, panel, set, become; } g_te;
int  hcode_become_code(void) { if (g_notepad && g_hc_running) g_te.become = 1; return g_te.become; }      /* 0: the Text Editor is not here, but in ring 3 */
static void te_restore(void)
{
    if (!g_te.set) return;
    g_notepad = 0; g_side = g_te.side; g_mini = g_te.mini; g_theme = g_te.theme; g_panel = g_te.panel;
    g_te.set = g_te.become = 0;
}
void app_textedit_px(void)
{
    /* one editor's state at a time: with Haven Code open, the file goes there */
    if (g_hc_running) {
        extern int desktop_open_app(const char *id) __attribute__((weak));
        if (desktop_open_app) desktop_open_app("code");
        return;
    }
    g_te.side = g_side; g_te.mini = g_mini; g_te.theme = g_theme; g_te.panel = g_panel;
    g_te.set = 1; g_te.become = 0;
    g_panel = 0;               /* v0.9.19.7: Haven Code's last run showed under the text */
    /* v0.9.19.6: light or dark as the desktop is; it was always light */
    uint32_t bg = pxui_theme()->bg;
    int light = ((bg >> 16 & 255) * 3 + (bg >> 8 & 255) * 6 + (bg & 255)) / 10 >= 128;
    g_notepad = 1; g_side = 0; g_mini = 0; g_theme = pxui_theme()->hc ? 2 : light ? 1 : 0;
    g_untitled = 0;
#ifdef RING3_APP
    hcode_take_open(g_open_arg, &g_open_hex);
#endif
    if (!g_open_arg[0] && g_nd == 0) new_page();
    app_hcode();
    te_restore();
}
void app_hcode(void)
{
    pxui_in_t in; memset(&in, 0, sizeof in);
    if (!pxui_begin()) {
        vga_clear();
        vga_puts("Haven Code draws in pixels: open it from the desktop. Press a key.");
        { extern int keyboard_waitchar(void); keyboard_waitchar(); }
        return;
    }
    pxui_end();
    pxui_take_wheel(1);
    g_hc_running = 1;
    if (!g_root[0]) { char h[96]; home_dir(h); tree_root(h); }
#ifdef RING3_APP
    else { char h[96]; strcpy(h, g_root); tree_root(h); }      /* it knows which folder, not what was in it */
#endif
    for (;;) {
        if (g_te.become) {
            extern void task_set_name(const char *name) __attribute__((weak));
            te_restore();
            extern void chrome_retitle(const char *name) __attribute__((weak));
            if (task_set_name) task_set_name("Haven Code");
            if (chrome_retitle) chrome_retitle("Haven Code");
        }
#ifdef RING3_APP
        if (!g_open_arg[0]) hcode_take_open(g_open_arg, &g_open_hex);
#endif
        if (g_open_arg[0]) { open_doc(g_open_arg); g_open_arg[0] = 0; }   /* also when asked for while open */
        render();
        int key = pxui_wait(&in);
        int mods = keyboard_mods();
        if (key == 0x1B && chrome_take_close && chrome_take_close()) {
            /* the window's X: unsaved work is asked about, tab by tab */
            int i;
            for (i = 0; i < g_nd; i++) if (g_doc[i].dirty) { g_cur = i; render(); if (!ask_save(&g_doc[i])) break; }
            if (i < g_nd) continue;
            break;
        }
        if (key >= 0 && !overlay_key(key, mods)) editor_key(key, mods);
        mouse(&in, mods);
    }
    for (int i = 0; i < g_nd; i++) doc_free(&g_doc[i]);
    g_nd = 0; g_cur = -1;
    g_mode = MODE_EDIT;
    pxui_take_wheel(0);
    g_hc_running = 0;
}

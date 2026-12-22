/* ================================================================
   shell/pxcon.c -- a console in pixels (v0.9.19.5), and the Python
   prompt in one. See include/pxcon.h.

   The lines are kept whole and wrapped only when they are drawn, so the
   window can change size, and MicroPython's line editor, which knows
   nothing of a width, can move its cursor in a line of any length.
   ================================================================ */
#include "types.h"
#include "string.h"
extern void *kmalloc(size_t n);
extern void  kfree(void *p);
#include "keys.h"
#include "wm.h"
#include "pxui.h"
#include "pxgx.h"
#include "pxcon.h"

extern int      chrome_take_close(void);
extern uint32_t boot_ms(void);

#define LINES 800
#define LLEN  256
struct con { int n, col; int esc, arg; char l[LINES][LLEN]; };       /* n: lines used, the last is the current one */

con_t *con_new(void)
{
    con_t *c = (con_t *)kmalloc(sizeof *c);
    if (c) con_clear(c);
    return c;
}
void con_free(con_t *c){ if (c) kfree(c); }
void con_clear(con_t *c){ c->n = 1; c->col = 0; c->esc = 0; c->arg = 0; c->l[0][0] = 0; }

static void newline(con_t *c)
{
    if (c->n == LINES) { memmove(c->l[0], c->l[LINES / 8], (size_t)(LINES - LINES / 8) * LLEN); c->n -= LINES / 8; }
    c->l[c->n++][0] = 0; c->col = 0;
}
static void pad(char *l, int col)
{
    int k = (int)strlen(l);
    while (k < col && k < LLEN - 1) l[k++] = ' ';
    if (k <= LLEN - 1 && k == col) l[k] = 0;
}
void con_put(con_t *c, const char *s, int n)
{
    while (n-- > 0) {
        char ch = *s++;
        char *l = c->l[c->n - 1];
        if (c->esc == 1) { c->esc = ch == '[' ? 2 : 0; c->arg = 0; continue; }
        if (c->esc == 2) {
            if (ch >= '0' && ch <= '9') { if (c->arg < 1000) c->arg = c->arg * 10 + (ch - '0'); continue; }
            int a = c->arg ? c->arg : 1, len = (int)strlen(l);
            if (ch == 'D') c->col = c->col > a ? c->col - a : 0;
            else if (ch == 'C') c->col = c->col + a < len ? c->col + a : len;
            else if (ch == 'K' && c->col < len) l[c->col] = 0;
            c->esc = 0;
            continue;
        }
        if (ch == 27) { c->esc = 1; continue; }
        if (ch == '\r') continue;
        if (ch == '\n') { newline(c); continue; }
        if (ch == '\b') { if (c->col) c->col--; continue; }
        if (ch == '\f') { con_clear(c); continue; }
        if (ch == '\t') { int k = 4 - (c->col & 3); while (k--) con_put(c, " ", 1); continue; }
        if ((unsigned char)ch < 32) continue;
        if (c->col >= LLEN - 1) { newline(c); l = c->l[c->n - 1]; }
        pad(l, c->col);
        if (!l[c->col]) l[c->col + 1] = 0;
        l[c->col++] = ch;
    }
}

int con_draw(con_t *c, prect_t r, int up, int cursor, uint32_t bg, uint32_t (*col)(const char *, int *))
{
    const pxui_theme_t *t = pxui_theme();
    int px = t->px + 2, cw = px_mono_w(px), lh = px_mono_h(px) + 1;
    int cols = r.w / cw, rows = r.h / lh, total = 0;
    if (cols < 10) cols = 10;
    if (rows < 1) rows = 1;
    px_fill(r.x, r.y, r.w, r.h, bg);
    for (int i = 0; i < c->n; i++) {
        int len = (int)strlen(c->l[i]);
        if (i == c->n - 1 && c->col >= len) len = c->col + 1;
        total += len ? (len + cols - 1) / cols : 1;
    }
    int max = total > rows ? total - rows : 0;
    if (up > max) up = max;
    int first = max - up, at = 0;                  /* the first row shown */
    for (int i = 0; i < c->n && at < first + rows; i++) {
        const char *l = c->l[i];
        int len = (int)strlen(l), last = i == c->n - 1, cl = last && c->col >= len ? c->col + 1 : len;
        int k = cl ? (cl + cols - 1) / cols : 1, pr = 0;
        if (at + k > first) {
            uint32_t fg = col ? col(l, &pr) : 0;
            if (!fg) fg = t->text;
            for (int j = 0; j < k; j++) {
                int y = at + j - first, o = j * cols, m = len - o;
                if (y < 0 || y >= rows) continue;
                if (m > cols) m = cols;
                if (m > 0) {
                    int p = pr > o ? pr - o : 0; if (p > m) p = m;
                    if (p) px_mono(r.x, r.y + y * lh, l + o, p, px, t->accent, bg);
                    if (m > p) px_mono(r.x + p * cw, r.y + y * lh, l + o + p, m - p, px, fg, bg);
                }
                if (last && cursor && c->col >= o && c->col < o + cols) {
                    int x = r.x + (c->col - o) * cw;
                    px_fill(x, r.y + y * lh, 2, lh - 1, t->accent);
                }
            }
        }
        at += k;
    }
    if (max) {
        int th = r.h * rows / total; if (th < 24) th = 24;
        px_round(r.x + r.w + 4, r.y + (r.h - th) * first / max, 5, th, 2, t->border, bg);
    }
    return max;
}

int con_text(con_t *c, char *out, int cap)
{
    int o = 0;
    for (int i = 0; i < c->n; i++) {
        for (const char *p = c->l[i]; *p && o < cap - 2; p++) out[o++] = *p;
        if (i < c->n - 1 && o < cap - 2) out[o++] = '\n';
    }
    out[o] = 0;
    return o;
}

/* ── the screen of another machine ── */
void px_vga_cells(prect_t r, const uint8_t *cells, int cols, int rows, int cx, int cy)
{
    static const uint32_t pal[16] = { 0x000000, 0x0000aa, 0x00aa00, 0x00aaaa, 0xaa0000, 0xaa00aa, 0xaa5500, 0xaaaaaa,
                                      0x555555, 0x5555ff, 0x55ff55, 0x55ffff, 0xff5555, 0xff55ff, 0xffff55, 0xffffff };
    int px = 8;
    while (px < 54 && px_mono_w(px + 1) * cols <= r.w && px_mono_h(px + 1) * rows <= r.h) px++;
    int cw = px_mono_w(px), ch = px_mono_h(px), x0 = r.x + (r.w - cw * cols) / 2, y0 = r.y + (r.h - ch * rows) / 2;
    for (int y = 0; y < rows; y++) for (int x = 0; x < cols; ) {
        uint8_t a = cells[(y * cols + x) * 2 + 1];
        char s[132]; int n = 0, x1 = x, ink = 0;
        while (x1 < cols && n < 131 && cells[(y * cols + x1) * 2 + 1] == a) {
            uint8_t g = cells[(y * cols + x1) * 2];
            if (g && g != ' ') ink = 1;
            s[n++] = g ? (char)g : ' '; x1++;
        }
        uint32_t bg = pal[(a >> 4) & 7];
        px_fill(x0 + x * cw, y0 + y * ch, n * cw, ch, bg);
        if (ink) px_mono(x0 + x * cw, y0 + y * ch, s, n, px, pal[a & 15], bg);
        x = x1;
    }
    if (cx >= 0 && cx < cols && cy >= 0 && cy < rows)
        px_fill(x0 + cx * cw, y0 + cy * ch + ch - 3, cw, 2, pal[cells[(cy * cols + cx) * 2 + 1] & 15]);
}

/* ── Python ── */
extern int  python_main(const char *path) __attribute__((weak));
extern void python_set_output(void (*fn)(const char *s, int n)) __attribute__((weak));
extern void python_set_keys(int (*fn)(void)) __attribute__((weak));
extern int  clip_get(char *out, int max);
extern int  clip_set(const char *text, int len);

static con_t *g_py;
static int g_up, g_waiting;
static uint32_t g_last;
static char g_paste[1024]; static int g_pn, g_pi;

static uint32_t py_col(const char *l, int *prompt)
{
    const pxui_theme_t *t = pxui_theme();
    if (!strncmp(l, ">>>", 3) || !strncmp(l, "...", 3)) { *prompt = 3; return 0; }
    if (!strncmp(l, "Traceback", 9) || !strncmp(l, "  File ", 7)) return t->hc ? 0 : 0xff6961u;
    const char *c = l;
    while ((*c >= 'A' && *c <= 'Z') || (*c >= 'a' && *c <= 'z')) c++;
    if (c - l > 5 && !strncmp(c - 5, "Error", 5) && (*c == ':' || !*c)) return t->hc ? 0 : 0xff6961u;
    return 0;
}
/* what the toolbar was asked: 1 clear, 2 copy, 3 help */
static int py_draw(const pxui_in_t *in)
{
    if (!g_py || !pxui_begin()) return 0;
    const pxui_theme_t *t = pxui_theme();
    int W = pxui_w(), H = pxui_h(), fp = t->px, bh = pxui_line_h() + 12, r = 0;
    px_fill(0, 0, W, bh + 12, t->bg);
    px_text(fp, 6 + (bh - px_text_h(fp, 1)) / 2, "Python 3, by MicroPython", fp, 1, t->text, t->bg, 0);
    static const char *const nm[3] = { "Help", "Copy all", "Clear" };
    int x = W - fp;
    for (int i = 2; i >= 0; i--) {
        int w = pxui_text_w(nm[i]) + fp * 2;
        prect_t b = { x - w, 6, w, bh };
        if (pxui_button(b, nm[i], 0, 1, in)) r = 3 - i;
        x -= w + 8;
    }
    px_fill(0, bh + 12, W, H - bh - 12, t->field);
    prect_t c = { fp, bh + 12 + fp / 2, W - fp * 2, H - bh - 12 - fp };
    int max = con_draw(g_py, c, g_up, g_waiting, t->field, py_col);
    if (g_up > max) g_up = max;
    pxui_present(); pxui_end();
    g_last = boot_ms();
    return r;
}
static void py_out(const char *s, int n)
{
    if (!g_py) return;
    con_put(g_py, s, n);
    if (boot_ms() - g_last >= 40u) py_draw(0);
}
/* the next key for the line editor; the window is kept up meanwhile */
static int py_key(void)
{
    pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    if (g_pi < g_pn) return g_paste[g_pi++];
    g_waiting = 1;
    int k = -1;
    for (;;) {
        int b = py_draw(&in);
        if (b == 1) { con_clear(g_py); g_up = 0; k = 3; break; }        /* Ctrl+C: a new prompt */
        if (b == 2) {
            char *t = (char *)kmalloc(LINES * 80);
            if (t) { int n = con_text(g_py, t, LINES * 80); clip_set(t, n); kfree(t); }
        }
        if (b == 3) {
            static const char h[] = "help()\n";
            memcpy(g_paste, h, sizeof h); g_pn = (int)sizeof h - 1; g_pi = 0; g_up = 0; k = g_paste[g_pi++]; break;
        }
        pxui_wait(&in);
        k = in.key;
        if (in.wheel) { g_up += in.wheel * 3; if (g_up < 0) g_up = 0; continue; }
        if (k == KEY_PGUP) { g_up += 10; continue; }
        if (k == KEY_PGDN) { g_up = g_up > 10 ? g_up - 10 : 0; continue; }
        if (k == 0x16) {
            g_pn = clip_get(g_paste, sizeof g_paste); g_pi = 0;
            if (g_pn > 0) { k = g_paste[g_pi++]; break; }
            continue;
        }
        if (k < 0 || k == KEY_RESIZE) continue;
        break;
    }
    g_up = 0;
    g_waiting = 0;
    return k;
}
int python_px(void)
{
    if (!python_main || !python_set_output || !python_set_keys || g_py) return 0;
    if (!pxui_begin()) return 0;
    pxui_end();
    g_py = con_new();
    if (!g_py) return 0;
    g_up = g_pn = g_pi = 0;
    pxui_take_wheel(1);
    python_set_output(py_out);
    python_set_keys(py_key);
    python_main(0);
    python_set_output(0);
    python_set_keys(0);
    pxui_take_wheel(0);
    con_free(g_py); g_py = 0;
    return 1;
}

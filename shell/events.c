/* ================================================================
   shell/events.c -- the Event Log.  v0.9.20.

   Kyan, 22 Dec: "login audit log could be combined in some sort of event
   viewer with boot log". One window with what this computer did: every
   line of the kernel's log since it started (what `dmesg` prints), only
   the problems in it, and who signed in and when. Typing searches; Save
   writes what is shown to a text file, on the USB stick when there is one.
   v0.9.21.3: Copy puts the chosen line on the clipboard, or, with none
   chosen, the last lines of what is shown.

   With the Classic look, Boot Log and Login Audit Log stay as they were.
   ================================================================ */
#include "types.h"
#include "string.h"
#include "keys.h"
#include "klog.h"
#include "pxui.h"
#include "pxgx.h"
#include "wm.h"
#include "usbvol.h"
#include "clipboard.h"

extern const char *audit_text(void);               /* shell/login.c */
extern int         current_user_admin(void);
extern int         vfs_write(const char *p, const char *d, uint32_t n);
extern void       *kmalloc(uint32_t n);
extern void        kfree(void *p);

#define EV_MAX  2048
#define EV_SAVE (96 * 1024)
enum { EV_ALL, EV_BAD, EV_SIGN, EV_TABS };
typedef struct { int n; int16_t idx[EV_MAX]; } ev_t;

static char lc(char c){ return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
static int found(const char *s, int n, const char *q)
{
    if (!q[0]) return 1;
    for (int i = 0; i < n; i++) {
        int k = 0;
        while (q[k] && i + k < n && lc(s[i + k]) == lc(q[k])) k++;
        if (!q[k]) return 1;
    }
    return 0;
}
/* the i-th line of the sign-ins; its length, or -1 past the last */
static int sign_line(int i, const char **s)
{
    const char *p = audit_text();
    while (*p) {
        const char *e = p; while (*e && *e != '\n') e++;
        if (i-- == 0) { *s = p; return (int)(e - p); }
        p = *e ? e + 1 : e;
    }
    return -1;
}
/* line i of a tab: its text, its time as text, its colour */
static int line_of(int tab, int i, char *when, char *text, int max, uint32_t *col, const gx_t *g)
{
    if (tab == EV_SIGN) {
        const char *s; int n = sign_line(i, &s);
        if (n < 0) return 0;
        /* "2026-12-22 14:05  kyan  logged in"; older lines have no date */
        int d = n > 18 && s[4] == '-' && s[13] == ':' ? 16 : 0;
        memcpy(when, s, (size_t)d); when[d] = 0;
        s += d; n -= d; while (n && *s == ' ') { s++; n--; }
        if (n > max - 1) n = max - 1;
        memcpy(text, s, (size_t)n); text[n] = 0;
        *col = found(text, n, "wrong") || found(text, n, "fail") || found(text, n, "denied") ? 0xff453a : 0x30d158;
        return 1;
    }
    if (i >= klog_count()) return 0;
    uint32_t ms = klog_ms(i); int lv = klog_level(i);
    klog_snprintf(when, 24, "%u.%u%u%u s", ms / 1000u, ms / 100u % 10u, ms / 10u % 10u, ms % 10u);
    const char *s = klog_text(i); int k = 0;
    for (; s && s[k] && k < max - 1; k++) text[k] = s[k];
    text[k] = 0;
    *col = lv == KLOG_ERR ? 0xff453a : lv == KLOG_WARN ? 0xff9f0a : lv == KLOG_OK ? 0x30d158 : g->mu;
    return 1;
}
static void collect(ev_t *e, int tab, const char *q, const gx_t *g)
{
    static char t[256]; char w[24]; uint32_t c;
    e->n = 0;
    for (int i = 0; e->n < EV_MAX; i++) {
        if (tab != EV_SIGN) {
            if (i >= klog_count()) break;
            if (tab == EV_BAD && klog_level(i) != KLOG_WARN && klog_level(i) != KLOG_ERR) continue;
        }
        if (!line_of(tab, i, w, t, sizeof t, &c, g)) break;
        if (found(t, (int)strlen(t), q) || found(w, (int)strlen(w), q)) e->idx[e->n++] = (int16_t)i;
    }
}
/* row i as a line of text, at most 319 characters; its length, 0 past the end */
static int as_text(const ev_t *e, int i, int tab, const gx_t *g, char *b)
{
    static char t[256]; char w[24]; uint32_t c;
    if (i < 0 || i >= e->n || !line_of(tab, e->idx[i], w, t, sizeof t, &c, g)) return 0;
    const char *lv = tab == EV_SIGN ? "" : c == 0xff453a ? "ERROR " : c == 0xff9f0a ? "WARN  " : "      ";
    klog_snprintf(b, 320, "%s  %s%s\n", w, lv, t);
    return (int)strlen(b);
}
/* the chosen line, or as many of the last ones as the clipboard takes; how many */
static int copy(const ev_t *e, int sel, int tab, const gx_t *g)
{
    static char b[CLIP_MAX]; char l[320];
    int at = CLIP_MAX, lines = 0;
    for (int i = sel >= 0 ? sel : e->n - 1; i >= 0; i--) {
        int n = as_text(e, i, tab, g, l);
        if (!n || n > at) break;
        at -= n; memcpy(b + at, l, (size_t)n); lines++;
        if (sel >= 0) break;
    }
    return lines && clip_set(b + at, CLIP_MAX - at) > 0 ? lines : 0;
}
/* what the window shows, in a file. The path, or 0 */
static const char *save(const ev_t *e, int tab, const gx_t *g)
{
    static char path[32];
    char *b = kmalloc(EV_SAVE); int n = 0;
    if (!b) return 0;
    for (int i = 0; i < e->n && n < EV_SAVE - 320; i++) {
        int k = as_text(e, i, tab, g, b + n);
        if (!k) break;
        n += k;
    }
    strcpy(path, usbv_present() && usbv_writable() ? "/USB/EVENTS.TXT" : "EVENTS.TXT");
    int r = vfs_write(path, b, (uint32_t)n);
    kfree(b);
    return r >= 0 ? path : 0;
}

/* the text at (x, y), broken at spaces to w; how many lines it took */
static int wrapped(int x, int y, const char *s, int w, int lines, int fp, uint32_t fg, uint32_t bg)
{
    int lh = px_text_h(fp, 0) + 3, n = 0;
    while (*s && n < lines) {
        char l[200]; int k = 0, cut = 0;
        while (s[k] && k < 199) {
            l[k] = s[k]; l[k + 1] = 0;
            if (px_text_w(l, fp, 0) > w) break;
            k++;
            if (s[k] == ' ' || !s[k]) cut = k;
        }
        if (!s[k]) cut = k;
        if (!cut) cut = k ? k : 1;
        l[cut] = 0;
        px_text(x, y + n * lh, l, fp, 0, fg, bg, w);
        s += cut; while (*s == ' ') s++;
        n++;
    }
    return n;
}

void app_events(void)
{
    extern void appx_bootlog(void);
    static const char *const names[EV_TABS] = { "Everything", "Problems", "Sign-ins" };
    gx_t g; pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    if (!pxui_begin()) { appx_bootlog(); return; }
    pxui_end();
    ev_t *e = kmalloc(sizeof *e);
    if (!e) return;
    char q[40] = ""; int focus = 1, tab = EV_ALL, sel = -1, top = 1 << 20, was = -1;
    char msg[64] = "";
    static char t[256]; char w[24]; uint32_t c;
    pxui_take_wheel(1);
    for (;;) {
        if (!gx_begin(&g, "Event Log", "Type to search   Up/Down picks a line   Ctrl+C copies it   Tab the next list   Esc closes")) break;
        pxui_hover_hits();
        int ot = tab;
        gx_tabs(&g, 18, g.top - 4, names, EV_TABS, &tab, &in);
        if (in.key == '\t') { tab = (tab + 1) % EV_TABS; in.key = -1; }
        if (tab != ot) { sel = -1; top = 1 << 20; msg[0] = 0; }
        int lh = px_text_h(g.fp, 0), fh = lh + 14;
        int y = g.top + lh + 26, dh = lh * 3 + 30;
        /* the search, Copy and Save */
        int sw = gx_button_w(&g, "Save"), cw = gx_button_w(&g, "Copy");
        prect_t f = { 18, y, g.W - 36 - sw - cw - 20, fh };
        int cp = in.key == 3 && sel >= 0;
        if (cp) in.key = -1;                              /* the line, not what is in the search */
        int ql = (int)strlen(q);
        pxui_textfield(f, q, sizeof q, &focus, tab == EV_SIGN ? "Search the sign-ins" : "Search, like wifi or usb", &in);
        if ((int)strlen(q) != ql) { sel = -1; top = 1 << 20; }
        cp |= gx_button(&g, 18 + f.w + 10, y, "Copy", 0, &in);
        int want = gx_button(&g, 18 + f.w + cw + 20, y, "Save", 0, &in);
        y += fh + 10;
        int locked = tab == EV_SIGN && !current_user_admin();
        if (locked) e->n = 0; else collect(e, tab, q, &g);
        { char n[12]; gx_u2s((uint32_t)e->n, n); gx_chip(&g, tab == EV_BAD ? "Problems" : "Lines", n); }
        /* the lines */
        int rh = lh + 8, h = g.bot - y - dh - 10, rows = h / rh; if (rows < 1) rows = 1;
        px_round(18, y, g.W - 36, h, 12, g.card, g.bg);
        if (in.wheel) top -= in.wheel * 3;
        if (in.key == KEY_UP) { sel = sel < 0 ? e->n - 1 : sel > 0 ? sel - 1 : 0; }
        if (in.key == KEY_DOWN) { sel = sel < 0 ? e->n - 1 : sel < e->n - 1 ? sel + 1 : sel; }
        if (in.key == KEY_PGUP) { if (sel < 0) sel = e->n - 1; sel -= rows - 1; if (sel < 0) sel = 0; }
        if (in.key == KEY_PGDN) { sel += rows - 1; }
        if (sel >= e->n) sel = e->n - 1;
        if (sel >= 0 && (in.key == KEY_UP || in.key == KEY_DOWN || in.key == KEY_PGUP || in.key == KEY_PGDN)) {
            if (sel < top) top = sel;
            if (sel >= top + rows) top = sel - rows + 1;
        }
        if (was >= 0 && e->n > was && top >= was - rows) top = 1 << 20;       /* at the end: stay there as lines come */
        was = e->n;
        if (top > e->n - rows) top = e->n - rows;
        if (top < 0) top = 0;
        int tw = px_text_w(tab == EV_SIGN ? "2026-12-22 00:00 00" : "00000.000 s ", g.fp - 1, 0);
        for (int r = 0; r < rows && top + r < e->n; r++) {
            int i = top + r, ry = y + r * rh + (h - rows * rh) / 2;
            if (!line_of(tab, e->idx[i], w, t, sizeof t, &c, &g)) break;
            prect_t rr = { 22, ry, g.W - 36 - 18, rh };
            int ov = pxui_hit(rr, &in);
            uint32_t b = i == sel ? gx_mix(g.card, g.acc, 70) : ov ? gx_mix(g.card, g.tx, 14) : g.card;
            if (b != g.card) px_round(rr.x, rr.y, rr.w, rr.h, 6, b, g.card);
            px_round(32, ry + rh / 2 - 4, 8, 8, 4, c, b);
            px_text(50, ry + 4, w, g.fp - 1, 0, g.mu, b, tw);
            px_text(50 + tw, ry + 4, t, g.fp, 0, g.tx, b, g.W - 36 - tw - 60);
            if (ov && in.pressed) { sel = i; msg[0] = 0; }
        }
        if (!e->n) px_text(34, y + 14, locked ? "Sign in as an administrator to see who signed in." :
                           q[0] ? "Nothing matches that." : tab == EV_BAD ? "No problems since this computer started." : "Nothing here yet.",
                           g.fp, 0, g.mu, g.card, g.W - 72);
        if (e->n > rows) { prect_t sb = { g.W - 26, y + 8, 4, h - 16 }; pxui_scrollbar(sb, e->n, rows, &top, &in); }
        /* the chosen one, whole */
        y += h + 10;
        px_round(18, y, g.W - 36, dh, 12, g.card, g.bg);
        if (msg[0]) px_text(34, y + 12, msg, g.fp, 1, g.tx, g.card, g.W - 72);
        else if (sel >= 0 && line_of(tab, e->idx[sel], w, t, sizeof t, &c, &g)) wrapped(34, y + 12, t, g.W - 72, 3, g.fp, g.tx, g.card);
        else px_text(34, y + 12, "Pick a line to read all of it.", g.fp, 0, g.mu, g.card, g.W - 72);
        gx_end();
        if (cp) {
            int k = locked ? 0 : copy(e, sel, tab, &g);
            if (!k) strcpy(msg, "There is nothing to copy.");
            else if (sel >= 0) strcpy(msg, "Copied this line. Ctrl+V pastes it.");
            else klog_snprintf(msg, sizeof msg, k < e->n ? "Copied the last %d lines. Ctrl+V pastes them." : "Copied, %d in all. Ctrl+V pastes them.", k);
            memset(&in, 0, sizeof in); in.key = -1; continue;
        }
        if (want) {
            const char *p = locked ? 0 : save(e, tab, &g);
            if (p) klog_snprintf(msg, sizeof msg, "Saved as %s", p); else strcpy(msg, "Could not save it.");
            memset(&in, 0, sizeof in); in.key = -1; continue;
        }
        pxui_wait(&in);
        if (in.key == KEY_RESIZE) continue;
        if (in.key == 27) { extern int chrome_take_close(void); if (chrome_take_close() || !q[0]) break; q[0] = 0; in.key = -1; }
        focus = 1;
    }
    pxui_take_wheel(0);
    kfree(e);
}

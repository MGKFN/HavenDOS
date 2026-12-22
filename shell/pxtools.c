/* ================================================================
   shell/pxtools.c -- the last windows in the 0.9.19 look (v0.9.19.5):
   Package Manager, ASCII Art, Hacker Mode, and the note Install
   HavenDOS shows where it cannot install. Each returns 0 with no window
   for pixels, and the caller runs its text version.
   ================================================================ */
#include "types.h"
#include "string.h"
extern void *kmalloc(size_t n);
extern void  kfree(void *p);
#include "keys.h"
#include "wm.h"
#include "pxui.h"
#include "pxgx.h"
#include "pxstage.h"
#include "pxdoc.h"
#include "pxcon.h"
#include "klog.h"

extern uint32_t    boot_ms(void);
extern void        kpoll_sleep_ms(uint32_t ms);
extern int         chrome_take_close(void);
extern void        toast_info(const char *);
extern int         clip_set(const char *text, int len);
extern int         clip_get(char *out, int max);
extern int         bpkg_registry_count(void);
extern const char *bpkg_pkg_id(int);
extern const char *bpkg_pkg_name(int);
extern const char *bpkg_pkg_version(int);
extern const char *bpkg_pkg_desc(int);
extern int         bpkg_pkg_size(int);
extern int         bpkg_is_installed(const char *);
extern int         bpkg_is_builtin(const char *);
extern int         bpkg_install(const char *);
extern int         bpkg_install_builtin(const char *);
extern int         bpkg_remove(const char *);
extern const char *bpkg_install_msg(const char *);
extern const char *ascii_art_row(char c, int row);
extern const char *const hacker_lines[];
extern const int   hacker_nlines;

static void fresh(pxui_in_t *in){ memset(in, 0, sizeof *in); in->key = -1; }

/* the icon an app of this package has in the Start menu */
static const char *pk_icon(const char *id)
{
    static const char *const m[][2] = { { "ascii-art", "asciiart" }, { "themes-extra", "themes" }, { "h-lang", "code" } };
    for (unsigned i = 0; i < sizeof m / sizeof m[0]; i++) if (!strcmp(m[i][0], id)) return m[i][1];
    return id;
}

int bpkg_px(void)
{
    gx_t g; pxui_in_t in; fresh(&in);
    int sel = 0, top = 0, only = 0;
    if (!pxui_begin()) return 0;
    pxui_end();
    pxui_take_wheel(1);
    for (;;) {
        if (!gx_begin(&g, "Package Manager", "Up and Down choose   Enter installs or removes   Esc closes")) break;
        const pxui_theme_t *t = pxui_theme();
        int fp = g.fp, n = bpkg_registry_count(), list[24], nl = 0, inst = 0, act = -1;
        if (n > 24) n = 24;
        for (int i = 0; i < n; i++) {
            int is = bpkg_is_installed(bpkg_pkg_id(i));
            inst += is;
            if (!only || is) list[nl++] = i;
        }
        static const char *const tabs[2] = { "All", "Installed" };
        int was = only;
        gx_tabs(&g, 18, g.top, tabs, 2, &only, &in);
        if (was != only) { sel = top = 0; pxui_end(); fresh(&in); continue; }
        gx_chipn(&g, "Installed", (uint32_t)inst);
        int bh = pxui_line_h() + 12, y0 = g.top + bh + fp, rh = fp * 4 + 4, gap = 8;
        int rows = (g.bot - y0 + gap) / (rh + gap); if (rows < 1) rows = 1;
        if (in.wheel) top -= in.wheel;
        if (sel >= nl) sel = nl ? nl - 1 : 0;
        if (in.key == KEY_UP || in.key == KEY_DOWN) { if (sel < top) top = sel; if (sel >= top + rows) top = sel - rows + 1; }
        if (top > nl - rows) top = nl - rows;
        if (top < 0) top = 0;
        for (int r = 0; r < rows && top + r < nl; r++) {
            int i = list[top + r], y = y0 + r * (rh + gap), is = bpkg_is_installed(bpkg_pkg_id(i));
            prect_t c = { 18, y, g.W - 36, rh };
            int hot = pxui_hit(c, &in), on = top + r == sel;
            uint32_t bg = hot ? g.card2 : g.card;
            if (on) px_round(c.x - 2, c.y - 2, c.w + 4, c.h + 4, 14, t->accent, g.bg);
            px_round(c.x, c.y, c.w, c.h, 12, bg, on ? t->accent : g.bg);
            int k = wm_icon_find(pk_icon(bpkg_pkg_id(i))), s = px_icon_size(rh - 16), x = c.x + 12;
            if (k < 0) k = wm_icon_find("bpkg");
            if (k >= 0) { px_icon(x, y + (rh - s) / 2, k, s, bg); x += s + 14; }
            char d[120];
            klog_snprintf(d, sizeof d, "%s  (version %s, %d KB)", bpkg_pkg_desc(i), bpkg_pkg_version(i), bpkg_pkg_size(i));
            const char *bl = is ? "Remove" : "Install";
            int bw = pxui_text_w("Remove") + fp * 3, ty = y + (rh - px_text_h(fp + 1, 1) - px_text_h(fp, 0)) / 2, mw = c.x + c.w - bw - 24 - x;
            px_text(x, ty, bpkg_pkg_name(i), fp + 1, 1, g.tx, bg, mw);
            px_text(x, ty + px_text_h(fp + 1, 1), d, fp, 0, g.mu, bg, mw);
            prect_t b = { c.x + c.w - bw - 12, y + (rh - bh) / 2, bw, bh };
            if (pxui_button(b, bl, !is, 1, &in)) { act = i; sel = top + r; }
            else if (hot && in.pressed) sel = top + r;
        }
        if (!nl) px_text(18, y0 + fp, "Nothing is installed yet. Choose All to see what there is.", fp + 1, 0, g.mu, g.bg, g.W - 36);
        gx_end();
        if ((in.key == '\n' || in.key == '\r') && nl) act = list[sel];
        if (act >= 0) {
            const char *id = bpkg_pkg_id(act);
            if (bpkg_is_installed(id)) { bpkg_remove(id); toast_info("Package removed"); }
            else {
                /* what is part of the kernel needs no download */
                int rc = bpkg_is_builtin(id) ? bpkg_install_builtin(id) : (toast_info("Downloading the package"), bpkg_install(id));
                toast_info(rc == -3 ? "No room for more packages: remove one first" : bpkg_install_msg(id));
            }
            fresh(&in);
            continue;
        }
        pxui_wait(&in);
        if (gx_quit(in.key)) break;
        if (in.key == '\t' || in.key == KEY_LEFT || in.key == KEY_RIGHT) { only = !only; sel = top = 0; }
        if (in.key == KEY_UP && sel) sel--;
        if (in.key == KEY_DOWN) sel++;
    }
    pxui_take_wheel(0);
    return 1;
}

/* ── ASCII Art ── big letters out of characters, to paste anywhere */
int ascii_art_px(void)
{
    static const char *const st[4] = { "#", "@", "*", "Blocks" };
    static char text[25] = "HAVENDOS";
    static int style;
    gx_t g; pxui_in_t in; fresh(&in);
    if (!pxui_begin()) return 0;
    pxui_end();
    int copied = 0;
    for (;;) {
        if (!gx_begin(&g, "ASCII Art", "Type your text   Ctrl+C copies the letters   Esc closes")) break;
        const pxui_theme_t *t = pxui_theme();
        int fp = g.fp, bh = pxui_line_h() + 14, n = (int)strlen(text);
        int bw = pxui_text_w("Copied") + fp * 3;
        prect_t f = { 18, g.top, g.W - 36 - bw - 10, bh }, cp = { g.W - 18 - bw, g.top, bw, bh };
        px_round(f.x - 1, f.y - 1, f.w + 2, f.h + 2, 10, t->accent, g.bg);
        px_round(f.x, f.y, f.w, f.h, 9, g.card, t->accent);
        int tw = px_text(f.x + 12, f.y + (bh - px_text_h(fp + 1, 0)) / 2, n ? text : "Your text", fp + 1, 0, n ? g.tx : g.mu, g.card, f.w - 24);
        px_fill(f.x + 13 + (n ? tw : 0), f.y + 7, 2, bh - 14, t->accent);
        int copy = pxui_button(cp, copied ? "Copied" : "Copy", 1, n > 0, &in) || in.key == 3;
        gx_tabs(&g, 18, g.top + bh + fp, st, 4, &style, &in);
        /* the letters, as many lines as they need */
        prect_t b = { 18, g.top + 2 * bh + fp * 3, g.W - 36, 0 };
        b.h = g.bot - b.y;
        px_round(b.x, b.y, b.w, b.h, 12, g.dark ? 0x101012 : 0xffffff, g.bg);
        uint32_t bb = g.dark ? 0x101012 : 0xffffff;
        static const uint32_t col[6] = { 0x64d2ff, 0x30d158, 0xff9f0a, 0xff453a, 0xbf5af2, 0xffd60a };
        int px = 8, per = n > 12 ? 12 : n ? n : 1, lines = n > 12 ? 2 : 1;
        while (px < 40 && px_mono_w(px + 1) * (per * 6 + 2) <= b.w && px_mono_h(px + 1) * (lines * 6 + 1) <= b.h) px++;
        int cw = px_mono_w(px), ch = px_mono_h(px);
        for (int l = 0; l < lines; l++) {
            int a = l * per, m = n - a; if (m > per) m = per;
            int x0 = b.x + (b.w - (m * 6 - 1) * cw) / 2, y0 = b.y + (b.h - (lines * 6 - 1) * ch) / 2 + l * 6 * ch;
            for (int i = 0; i < m; i++) for (int r = 0; r < 5; r++) {
                const char *s = ascii_art_row(text[a + i], r);
                uint32_t c = g.dark ? col[(a + i) % 6] : gx_mix(col[(a + i) % 6], 0, 90);
                for (int k = 0; s[k]; k++) if (s[k] != ' ') {
                    int x = x0 + (i * 6 + k) * cw, y = y0 + r * ch;
                    if (style == 3) px_fill(x, y, cw, ch, c); else px_mono(x, y, st[style], 1, px, c, bb);
                }
            }
        }
        gx_end();
        if (copy && n) {
            char o[1024]; int k = 0;
            for (int l = 0; l < lines; l++) for (int r = 0; r < 5; r++) {
                int a = l * per, m = n - a; if (m > per) m = per;
                for (int i = 0; i < m && k < 1000; i++) {
                    const char *s = ascii_art_row(text[a + i], r);
                    for (int j = 0; j < 5 && s[j]; j++) o[k++] = s[j] == ' ' ? ' ' : style == 3 ? '#' : st[style][0];
                    o[k++] = ' ';
                }
                while (k && o[k - 1] == ' ') k--;
                o[k++] = '\n';
                if (r == 4 && l < lines - 1) o[k++] = '\n';
            }
            clip_set(o, k);
            copied = 1; fresh(&in);
            continue;
        }
        pxui_wait(&in);
        int k = in.key;
        if (k == 27) { chrome_take_close(); break; }
        if (k == '\b' && n) { text[n - 1] = 0; copied = 0; }
        if (k == 0x16) {
            char c[32]; int m = clip_get(c, sizeof c);
            for (int i = 0; i < m && n < 24; i++) if (c[i] >= 32 && c[i] < 127) { text[n++] = c[i]; text[n] = 0; }
            copied = 0;
        }
        if (k >= 32 && k < 127 && n < 24) { text[n] = (char)k; text[n + 1] = 0; copied = 0; }
        if (in.released) copied = 0;
    }
    return 1;
}

/* ── Hacker Mode ── a film prop that types itself */
static uint32_t hk_col(const char *l, int *prompt)
{
    (void)prompt;
    if (strstr(l, "FAKE") || strstr(l, "Relax")) return 0xff6961;
    if (strstr(l, "[OK]")) return 0x7dffa0;
    if (strstr(l, "NOT FOUND") || strstr(l, "ENCRYPTED")) return 0xffd479;
    return 0x34c759;
}
int hacker_px(void)
{
    if (!pxui_begin()) return 0;
    pxui_end();
    con_t *c = con_new();
    if (!c) return 0;
    pxui_in_t in; fresh(&in);
    int i = 0, k = 0, run = 1;
    con_put(c, "haven@techhaven:~$ ./mainframe --please\n\n", 41);
    while (run) {
        int done = i >= hacker_nlines - 1;                        /* the last one is "Press any key" */
        for (int b = 0; b < 3 && !done; b++) {
            const char *l = hacker_lines[i];
            if (l[k]) con_put(c, &l[k++], 1);
            else { con_put(c, "\n", 1); i++; k = 0; break; }
        }
        if (!pxui_begin()) break;
        int W = pxui_w(), H = pxui_h(), fp = pxui_theme()->px;
        const uint32_t bg = 0x040a06;
        px_fill(0, 0, W, H, bg);
        prect_t r = { fp + 4, fp, W - fp * 2 - 12, H - fp * 2 };
        con_draw(c, r, 0, 1, bg, hk_col);
        if (done) {
            const char *a = "Again"; int bw = pxui_text_w(a) + fp * 3, bh = pxui_line_h() + 14;
            prect_t b = { W - bw - fp, H - bh - fp, bw, bh };
            if (pxui_button(b, a, 1, 1, &in) || in.key == '\n') { con_clear(c); i = k = 0; }
        }
        pxui_present(); pxui_end();
        if (done) pxui_wait(&in);
        else { kpoll_sleep_ms(k ? 16 : 140); pxui_poll(&in); }
        if (gx_quit(in.key)) run = 0;
    }
    con_free(c);
    return 1;
}

/* ── a note in a window, with one button ── */
int px_notice(const char *icon, const char *title, const char *text, const char *button)
{
    if (!pxui_begin()) return 0;
    pxui_end();
    pxui_in_t in; fresh(&in);
    for (;;) {
        if (!pxui_begin()) break;
        const pxui_theme_t *t = pxui_theme();
        int W = pxui_w(), H = pxui_h(), fp = t->px, w = fp * 46, bh = pxui_line_h() + 16;
        if (w > W - fp * 4) w = W - fp * 4;
        px_fill(0, 0, W, H, t->bg);
        int s = px_icon_size(fp * 5), k = wm_icon_find(icon), x = (W - w) / 2;
        int h = md_draw(text, 0, 0, w, fp + 1, t->bg, 0), y = (H - (s + fp * 5 + h + bh + fp * 2)) / 2;
        if (y < fp) y = fp;
        if (k >= 0) px_icon((W - s) / 2, y, k, s, t->bg);
        y += s + fp;
        stage_ctext(W / 2, y, title, 24, 1, t->text, t->bg, W - fp * 2); y += px_text_h(24, 1) + fp;
        md_draw(text, x, y, w, fp + 1, t->bg, 1); y += h + fp * 2;
        int bw = pxui_text_w(button) + fp * 4;
        prect_t b = { (W - bw) / 2, y + bh > H - 6 ? H - 6 - bh : y, bw, bh };
        int go = pxui_button(b, button, 1, 1, &in);
        pxui_present(); pxui_end();
        if (go) break;
        pxui_wait(&in);
        if (in.key == '\n' || in.key == '\r' || in.key == 27) { if (in.key == 27) chrome_take_close(); break; }
    }
    return 1;
}

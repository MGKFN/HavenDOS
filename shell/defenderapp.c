/* shell/defenderapp.c -- HavenDefender's window and the `defender` command,
 * v0.9.21.6. What they show and start is shell/defender.c's.
 *
 * Five pages: is this PC safe, the scans, the quarantine, the switches (and
 * what HavenDefender can't do: said where the promises are), and what happened. */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/defender.h"
#include "../include/bgjob.h"
#include "../include/klog.h"
#include "../include/keys.h"
#include "../include/pxui.h"
#include "../include/pxgx.h"
#include "../include/wm.h"
#include "../include/vga.h"
#include "../include/filepick.h"

extern int  current_user_admin(void), vfs_exists(const char *), vfs_is_dir(const char *);
extern void make_path(char *dst, const char *name);
extern int  chrome_take_close(void);
extern int  desktop_open_app(const char *);

enum { PG_HOME, PG_SCAN, PG_QUAR, PG_PROT, PG_HIST, PG_N };
static int g_page = -1;                                  /* the page to open on */
#define GREEN 0x30b85au
#define AMBER 0xe08a00u
#define RED   0xe5443au

/* words over lines; how high it is */
static int wrap(int x, int y, const char *s, int w, int lines, int px, int bold, uint32_t c, uint32_t bg)
{
    int lh = px_text_h(px, bold), y0 = y;
    while (*s && lines-- > 0) {
        char l[200]; int n = 0, cut = 0;
        while (s[n] && n < 199) {
            l[n] = s[n]; l[n + 1] = 0; n++;
            if (px_text_w(l, px, bold) > w) { n--; break; }
            if (!s[n] || s[n] == ' ') cut = n;
        }
        if (!cut || !lines) cut = lines ? n : (int)strlen(s) < 199 ? (int)strlen(s) : 199;
        if (!cut) cut = 1;
        memcpy(l, s, (size_t)cut); l[cut] = 0;
        px_text(x, y, l, px, bold, c, bg, w);
        y += lh + 2; s += cut;
        while (*s == ' ') s++;
    }
    return y - y0;
}
static void defs_date(char *o)                           /* "29 Dec 2026" */
{
    static const char *const M[] = { "?", "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    uint32_t s = hd_serial(), m = s / 10000u % 100u;
    klog_snprintf(o, 24, "%u %s %u", s / 100u % 100u, M[m <= 12 ? m : 0], s / 1000000u);
}
static const char *leaf(const char *p) { const char *b = p; for (; *p; p++) if (*p == '/') b = p + 1; return b; }
static int open_hits(void)                               /* found, and nothing done about it yet */
{
    int n = 0;
    for (int i = 0; i < hdef_hits(); i++) n += hdef_hit(i)->state == HDF_OPEN || hdef_hit(i)->state == HDF_STUCK;
    return n;
}
static int press(gx_t *g, prect_t r, const pxui_in_t *in, uint32_t *c)
{
    int ov = pxui_hit(r, in);
    if (ov) *c = gx_mix(*c, g->tx, in->down ? 40 : 18);
    return ov && in->released;
}
static int refused(void)
{
    static const char *const ok[] = { "OK" };
    pxui_dialog("Only an administrator can", "Sign in as an administrator to do this.", ok, 1);
    return 0;
}

/* ── the pages ───────────────────────────────────────────────────────── */

static void page_home(gx_t *g, const pxui_in_t *in, int y, int *page)
{
    const hdef_scan_t *s = hdef_last();
    int fp = g->fp, lh = px_text_h(fp, 0), W = g->W - 36, busy = s->running && s->kind != HDK_UPDATE, left = open_hits();
    int all = hdef_on(HDS_LIVE) && hdef_on(HDS_SHIELD) && hdef_on(HDS_USB);
    uint32_t col = left && s->threats ? RED : all && !left ? GREEN : AMBER;
    const char *big = left ? "Look at what was found" : !hdef_on(HDS_LIVE) ? "Live protection is off" : all ? "Your PC is protected" : "Part of the protection is off";
    char b[120], d[24];
    int hh = lh * 7 + 8, isz = px_icon_size(hh - 40);
    uint32_t card = gx_mix(g->card, col, 26);
    px_round(18, y, W, hh, 16, card, g->bg);
    px_icon(18 + 20, y + (hh - isz) / 2, wm_icon_find("defender"), isz, card);
    int tx = 18 + 20 + isz + 20, tw = W - isz - 60, ty = y + (hh - px_text_h(fp + 10, 1) - lh * 3 - 14) / 2;
    px_text(tx, ty, big, fp + 10, 1, g->tx, card, tw); ty += px_text_h(fp + 10, 1) + 6;
    if (busy) strcpy(b, "A scan is going on.");
    else if (left) klog_snprintf(b, sizeof b, "%d file%s from the last scan wait%s for you on the Scan page.", left, left == 1 ? "" : "s", left == 1 ? "s" : "");
    else if (s->ended) klog_snprintf(b, sizeof b, "Last scan %s: %u files, %u threat%s.", s->when, s->files, s->threats, s->threats == 1 ? "" : "s");
    else strcpy(b, "No scan yet since this PC started.");
    px_text(tx, ty, b, fp, 0, g->tx, card, tw); ty += lh + 4;
    defs_date(d);
    klog_snprintf(b, sizeof b, "Knows %u malware files and %u kinds of behaviour, as of %s.", hd_known(), hd_rules(), d);
    px_text(tx, ty, b, fp, 0, g->mu, card, tw);
    y += hh + 12;

    int x = 18;
    if (gx_button(g, x, y, busy ? "Show the scan" : left ? "Look at them" : "Quick scan", 1, in)) { if (!busy && !left) hdef_scan(HDK_QUICK, 0); *page = PG_SCAN; }
    x += gx_button_w(g, busy ? "Show the scan" : left ? "Look at them" : "Quick scan") + 10;
    if (gx_button(g, x, y, "Update definitions", 0, in)) hdef_update();
    x += gx_button_w(g, "Update definitions") + 14;
    px_text(x, y + 7, bg_busy(BG_DEFENDER) && s->kind == HDK_UPDATE ? "Looking for newer ones..." : hdef_update_said(), fp, 0, g->mu, g->bg, g->W - x - 18);
    y += lh + 14 + 16;

    /* four tiles, two by two */
    static const struct { int w; const char *name, *on, *off; } T[4] = {
        { HDS_LIVE,   "Live protection",   "Files are checked as they are saved and opened", "Nothing checks files as they are saved and opened" },
        { HDS_SHIELD, "Ransomware shield", "Stops programs that scramble your files", "Programs can scramble your files" },
        { HDS_USB,    "Memory sticks",     "Checked as soon as they go in", "Not checked when they go in" },
        { 0,          "Quarantine",        0, 0 } };
    int cw = (W - 10) / 2, ch = lh * 3 + 16;
    if (y + 2 * ch + 10 > g->bot) ch = (g->bot - y - 10) / 2;
    for (int i = 0; i < 4; i++) {
        prect_t r = { 18 + (i & 1) * (cw + 10), y + (i >> 1) * (ch + 10), cw, ch };
        int on = T[i].w ? hdef_on(T[i].w) : 1;
        uint32_t c = g->card;
        if (press(g, r, in, &c)) *page = T[i].w ? PG_PROT : PG_QUAR;
        px_round(r.x, r.y, r.w, r.h, 12, c, g->bg);
        px_round(r.x + 14, r.y + 12 + lh / 2 - 5, 10, 10, 5, on ? GREEN : AMBER, c);
        px_text(r.x + 34, r.y + 12, T[i].name, fp, 1, g->tx, c, r.w - 90);
        if (T[i].w) strcpy(b, on ? T[i].on : T[i].off);
        else if (!hdef_qn()) strcpy(b, "Empty: nothing was caught so far");
        else klog_snprintf(b, sizeof b, "%d file%s that can't do anything any more", hdef_qn(), hdef_qn() == 1 ? "" : "s");
        if (r.h > lh * 2 + 14) wrap(r.x + 34, r.y + 14 + lh, b, r.w - 46, r.h > lh * 3 + 14 ? 2 : 1, fp, 0, g->mu, c);
    }
}

static const char *state_text(const hdef_hit_t *h)
{
    switch (h->state) {
    case HDF_QUARANTINED: return "In quarantine";
    case HDF_ALLOWED:     return "Allowed";
    case HDF_STUCK:       return "Still there";
    }
    return "Suspicious";
}
static int g_sel, g_top;
static void page_scan(gx_t *g, pxui_in_t *in, int y)
{
    static const struct { int kind; const char *name, *what; } S[3] = {
        { HDK_QUICK, "Quick scan", "Your files, your apps and the USB stick" },
        { HDK_FULL,  "Full scan",  "Every file on the HavenDOS disk" },
        { HDK_PATH,  "One file",   "Pick one. For a folder: right-click it in File Manager" } };
    const hdef_scan_t *s = hdef_last();
    int fp = g->fp, lh = px_text_h(fp, 0), W = g->W - 36, busy = s->running && s->kind != HDK_UPDATE;
    char b[160];
    if (busy) {
        int hh = lh * 4 + 44, pct = bg_pct(BG_DEFENDER);
        px_round(18, y, W, hh, 14, g->card, g->bg);
        px_text(36, y + 14, s->kind == HDK_FULL ? "Full scan" : s->kind == HDK_USB ? "Checking the USB stick" : s->kind == HDK_PATH ? "Scanning" : "Quick scan", fp + 4, 1, g->tx, g->card, W - 160);
        if (gx_button(g, 18 + W - gx_button_w(g, "Stop") - 16, y + 12, "Stop", 0, in)) hdef_scan_stop();
        int py = y + 14 + px_text_h(fp + 4, 1) + 12, pw = W - 36;
        px_round(36, py, pw, 10, 5, g->card2, g->card);
        if (pct > 0) px_round(36, py, pw * pct / 100 < 10 ? 10 : pw * pct / 100, 10, 5, g->acc, g->card2);
        klog_snprintf(b, sizeof b, "%u of %u files, %u found", s->files, s->total, s->threats + s->suspects);
        px_text(36, py + 18, b, fp, 0, g->tx, g->card, pw);
        px_text(36, py + 20 + lh, s->what[0] ? s->what : "Counting the files...", fp, 0, g->mu, g->card, pw);
        y += hh + 12;
    } else {
        int cw = (W - 20) / 3, ch = lh * 4 + 20;
        for (int i = 0; i < 3; i++) {
            prect_t r = { 18 + i * (cw + 10), y, cw, ch };
            uint32_t c = g->card;
            int go = press(g, r, in, &c);
            px_round(r.x, r.y, r.w, r.h, 12, c, g->bg);
            px_text(r.x + 16, r.y + 12, S[i].name, fp + 2, 1, g->acc, c, r.w - 32);
            wrap(r.x + 16, r.y + 16 + px_text_h(fp + 2, 1), S[i].what, r.w - 32, 2, fp, 0, g->mu, c);
            if (go && S[i].kind != HDK_PATH) { hdef_scan(S[i].kind, 0); g_sel = g_top = 0; }
            if (go && S[i].kind == HDK_PATH) {
                char p[FM_PATH] = "";
                memset(in, 0, sizeof *in); in->key = -1;
                pxui_end();
                if (file_pick(0, "Scan a file", "", p, sizeof p)) { hdef_scan(HDK_PATH, p); g_sel = g_top = 0; }
                return;
            }
        }
        y += ch + 12;
        if (s->ended) {
            klog_snprintf(b, sizeof b, "%s %u file%s (%u MB) in %u s: %u threat%s, %u suspicious.", s->stopped ? "Stopped after" : "Checked", s->files, s->files == 1 ? "" : "s", s->kb / 1024u, s->secs, s->threats, s->threats == 1 ? "" : "s", s->suspects);
            px_text(22, y, b, fp, 1, s->threats ? RED : s->suspects ? AMBER : GREEN, g->bg, W); y += lh + 6;
            if (s->skipped || s->locked) {
                klog_snprintf(b, sizeof b, "Not looked at: %u file%s too big or not readable, %u in zips with a password.", s->skipped, s->skipped == 1 ? "" : "s", s->locked);
                px_text(22, y, b, fp, 0, g->mu, g->bg, W); y += lh + 6;
            }
        }
    }
    int n = hdef_hits(), rh = lh * 2 + 14, h = g->bot - y;
    if (!n) { if (!busy && s->ended && !s->threats && !s->suspects) px_text(22, y + 4, "Nothing found. That means nothing HavenDefender knows: see Protection for what it can't see.", fp, 0, g->mu, g->bg, W); return; }
    int rows = h / rh; if (rows < 1) rows = 1;
    if (in->wheel) g_top -= in->wheel;
    if (in->key == KEY_UP && g_sel > 0) g_sel--;
    if (in->key == KEY_DOWN && g_sel < n - 1) g_sel++;
    if (in->key == KEY_UP || in->key == KEY_DOWN) { if (g_sel < g_top) g_top = g_sel; if (g_sel >= g_top + rows) g_top = g_sel - rows + 1; }
    if (g_top > n - rows) g_top = n - rows;
    if (g_top < 0) g_top = 0;
    for (int r = 0; r < rows && g_top + r < n; r++) {
        int i = g_top + r, ry = y + r * rh;
        const hdef_hit_t *t = hdef_hit(i);
        uint32_t c = i == g_sel ? gx_mix(g->card, g->acc, 30) : g->card, sc = t->state == HDF_STUCK ? RED : t->state == HDF_OPEN ? AMBER : GREEN;
        prect_t rr = { 18, ry, W, rh - 6 };
        if (pxui_hit(rr, in) && in->pressed) g_sel = i;
        px_round(rr.x, rr.y, rr.w, rr.h, 10, c, g->bg);
        px_round(32, ry + rh / 2 - 8, 10, 10, 5, sc, c);
        int bx = 18 + W - 14;
        if (t->state == HDF_OPEN) {
            int bh = (rr.h - px_text_h(fp, 1) - 14) / 2;
            bx -= gx_button_w(g, "Allow");
            if (gx_button(g, bx, ry + bh, "Allow", 0, in)) { if (!hdef_hit_allow(i)) refused(); }
            bx -= gx_button_w(g, "Quarantine") + 8;
            if (gx_button(g, bx, ry + bh, "Quarantine", 1, in)) {
                const char *why; static const char *const ok[] = { "OK" };
                if (!hdef_hit_quarantine(i, &why)) { klog_snprintf(b, sizeof b, "%s was not moved: %s.", leaf(t->path), why); pxui_dialog("Not moved", b, ok, 1); }
            }
        } else { bx -= px_text_w(state_text(t), fp, 1); px_text(bx, ry + (rr.h - lh) / 2, state_text(t), fp, 1, sc, c, 0); }
        klog_snprintf(b, sizeof b, "%s%s%s", t->name, t->inner[0] ? "  in " : "", t->inner);
        px_text(54, ry + 4, b, fp, 1, g->tx, c, bx - 64);
        px_text(54, ry + 5 + lh, i == g_sel ? hdef_hit_text(t) : t->path, fp, 0, g->mu, c, bx - 64);
    }
    if (n > rows) { prect_t sb = { g->W - 12, y, 4, rows * rh }; pxui_scrollbar(sb, n, rows, &g_top, in); }
}

static int g_qsel, g_qtop;
/* where that file is now: a scan can change the list while a question waits */
static int still(const hdef_q_t *was)
{
    for (int i = 0; i < hdef_qn(); i++) if (!memcmp(hdef_q(i), was, sizeof *was)) return i;
    return -1;
}
static void page_quar(gx_t *g, const pxui_in_t *in, int y)
{
    int fp = g->fp, lh = px_text_h(fp, 0), W = g->W - 36, n = hdef_qn();
    char b[200];
    static const char *const ok[] = { "OK" };
    y += wrap(22, y, "Files in here are changed so that nothing can open or run them. Put one back only when you are sure: from then on it is allowed.", W - 8, 2, fp, 0, g->mu, g->bg) + 8;
    if (!n) {
        int hh = lh * 6;
        px_round(18, y, W, hh, 14, g->card, g->bg);
        px_text((g->W - px_text_w("Nothing was caught so far", fp + 4, 1)) / 2, y + (hh - px_text_h(fp + 4, 1)) / 2, "Nothing was caught so far", fp + 4, 1, g->mu, g->card, W);
        return;
    }
    int bh = lh + 14, rh = lh * 2 + 14, rows = (g->bot - y - bh - 12) / rh; if (rows < 1) rows = 1;
    if (in->wheel) g_qtop -= in->wheel;
    if (in->key == KEY_UP) g_qsel--;
    if (in->key == KEY_DOWN) g_qsel++;
    if (g_qsel >= n) g_qsel = n - 1;
    if (g_qsel < 0) g_qsel = 0;
    if (in->key == KEY_UP || in->key == KEY_DOWN) { if (g_qsel < g_qtop) g_qtop = g_qsel; if (g_qsel >= g_qtop + rows) g_qtop = g_qsel - rows + 1; }
    if (g_qtop > n - rows) g_qtop = n - rows;
    if (g_qtop < 0) g_qtop = 0;
    for (int r = 0; r < rows && g_qtop + r < n; r++) {
        int i = g_qtop + r, ry = y + r * rh;
        const hdef_q_t *q = hdef_q(i);
        uint32_t c = i == g_qsel ? gx_mix(g->card, g->acc, 40) : g->card;
        prect_t rr = { 18, ry, W, rh - 6 };
        if (pxui_hit(rr, in) && in->pressed) g_qsel = i;
        px_round(rr.x, rr.y, rr.w, rr.h, 10, c, g->bg);
        int ww = px_text_w(q->when, fp, 0);
        px_text(34, ry + 4, q->name, fp, 1, g->tx, c, W - ww - 50);
        px_text(18 + W - ww - 14, ry + 4, q->when, fp, 0, g->mu, c, 0);
        klog_snprintf(b, sizeof b, "%s   (%u %s)", q->path, q->size < 10240u ? q->size : q->size / 1024u, q->size < 10240u ? "bytes" : "KB");
        px_text(34, ry + 5 + lh, b, fp, 0, g->mu, c, W - 40);
    }
    if (n > rows) { prect_t sb = { g->W - 12, y, 4, rows * rh }; pxui_scrollbar(sb, n, rows, &g_qtop, in); }
    y = g->bot - bh;
    const hdef_q_t was = *hdef_q(g_qsel), *q = &was;
    if (gx_button(g, 18, y, "Delete for good", 1, in)) {
        static const char *const no[] = { "Delete", "Cancel" };
        klog_snprintf(b, sizeof b, "%s is removed for good. This can't be undone.", leaf(q->path));
        if (pxui_dialog("Delete this file?", b, no, 2) == 0 && !hdef_erase(still(q))) pxui_dialog("Not deleted", "The file system refused it.", ok, 1);
    } else if (gx_button(g, 18 + gx_button_w(g, "Delete for good") + 10, y, "Put back", 0, in)) {
        static const char *const no[] = { "Cancel", "Put back and allow" };
        const char *why = "";
        if (!current_user_admin()) { refused(); return; }
        klog_snprintf(b, sizeof b, "HavenDefender found %s in %s. If you put it back, it is allowed from now on. Do this only when you know the file.", q->name, leaf(q->path));
        if (pxui_dialog("Are you sure?", b, no, 2) == 1 && !hdef_restore(still(q), &why)) { klog_snprintf(b, sizeof b, "It was not put back: %s.", why); pxui_dialog("Not put back", b, ok, 1); }
    }
}

static void page_prot(gx_t *g, const pxui_in_t *in, int y)
{
    static const struct { int w; const char *name, *what; } P[4] = {
        { HDS_LIVE,   "Live protection",       "Checks files when they are saved, opened or run." },
        { HDS_SHIELD, "Ransomware shield",     "Stops a Python or H program that scrambles your files, and puts them back." },
        { HDS_USB,    "Check USB sticks",      "Scans a stick as soon as it goes in, and its boot sector." },
        { HDS_UPDATE, "Update by itself",      "Gets new definitions once a day. Off, only when you ask." } };
    int fp = g->fp, lh = px_text_h(fp, 0), W = g->W - 36, sh = lh + 4, sw = sh * 2, rh = lh * 3 + 14;
    int room = g->bot - y - lh * 5 - 30;
    if (rh * 4 > room) rh = room / 4 < lh * 2 + 12 ? lh * 2 + 12 : room / 4;
    for (int i = 0; i < 4; i++, y += rh) {
        prect_t r = { 18, y, W, rh - 6 };
        uint32_t c = g->card; int on = hdef_on(P[i].w);
        if (press(g, r, in, &c) && !hdef_switch(P[i].w, !on)) { refused(); return; }
        on = hdef_on(P[i].w);
        px_round(r.x, r.y, r.w, r.h, 12, c, g->bg);
        px_text(34, y + 6, P[i].name, fp, 1, g->tx, c, W - sw - 60);
        wrap(34, y + 8 + lh, P[i].what, W - sw - 60, rh > lh * 3 + 8 ? 2 : 1, fp, 0, g->mu, c);
        int sx = 18 + W - sw - 16, sy = y + (r.h - sh) / 2;
        px_round(sx, sy, sw, sh, sh / 2, on ? GREEN : g->card2, c);
        px_round(on ? sx + sw - sh + 3 : sx + 3, sy + 3, sh - 6, sh - 6, (sh - 6) / 2, 0xffffffu, on ? GREEN : g->card2);
    }
    y += 6;
    px_text(22, y, "What HavenDefender can't do", fp, 1, g->tx, g->bg, W); y += lh + 4;
    wrap(22, y, "It finds malware that is on its list or that acts like malware. Something brand new can get past it, as with every scanner. "
                "It does not look inside zips with a password, and an app from the App Library without ring 3 could go around it. "
                "Keep a copy of files you can't miss on a stick that is not in this PC.", W - 8, 4, fp, 0, g->mu, g->bg);
}

static int g_htop;
static void page_hist(gx_t *g, const pxui_in_t *in, int y)
{
    int fp = g->fp, lh = px_text_h(fp, 0), rh = lh + 10, n = hdef_hn(), h = g->bot - y, rows = (h - 12) / rh, W = g->W - 36;
    if (rows < 1) rows = 1;
    if (in->wheel) g_htop -= in->wheel * 2;
    if (in->key == KEY_UP) g_htop--;
    if (in->key == KEY_DOWN) g_htop++;
    if (g_htop > n - rows) g_htop = n - rows;
    if (g_htop < 0) g_htop = 0;
    px_round(18, y, W, h, 14, g->card, g->bg);
    if (!n) { px_text(36, y + 14, "Nothing happened yet.", fp, 0, g->mu, g->card, W); return; }
    int tw = px_text_w("2026-12-29 00:00  ", fp, 0);
    for (int r = 0; r < rows && g_htop + r < n; r++) {
        const char *l = hdef_h(n - 1 - g_htop - r); char t[20]; int ry = y + 8 + r * rh;
        int k = (int)strlen(l) > 18 ? 16 : 0;
        memcpy(t, l, (size_t)k); t[k] = 0;
        px_text(36, ry + 4, t, fp, 0, g->mu, g->card, tw);
        px_text(36 + tw, ry + 4, l + (k ? 18 : 0), fp, 0, g->tx, g->card, W - tw - 50);
    }
    if (n > rows) { prect_t sb = { g->W - 28, y + 10, 4, h - 20 }; pxui_scrollbar(sb, n, rows, &g_htop, in); }
}

void defender_show(int page) { g_page = page; desktop_open_app("defender"); }
void app_defender(void)
{
    static const char *const names[PG_N] = { "Overview", "Scan", "Quarantine", "Protection", "History" };
    gx_t g; pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    int page = g_page >= 0 ? g_page : open_hits() ? PG_SCAN : PG_HOME;
    g_page = -1;
    if (!pxui_begin()) {
        extern void cmd_defender(const char *); extern int keyboard_waitchar(void);
        vga_clear(); cmd_defender(""); vga_puts("\nPress a key."); keyboard_waitchar();
        return;
    }
    pxui_end();
    hdef_ready();
    pxui_take_wheel(1);
    pxui_watch_jobs(1);
    for (;;) {
        uint32_t seq = hdef_seq();
        if (!gx_begin(&g, "HavenDefender", "Tab the next page   Esc closes")) break;
        pxui_hover_hits();
        if (in.key == '\t') { page = (page + 1) % PG_N; in.key = -1; }
        int was = page;
        gx_tabs(&g, 18, g.top - 4, names, PG_N, &page, &in);
        if (was != page) in.released = 0;
        int y = g.top + px_text_h(g.fp, 0) + 30, next = page;
        switch (page) {
        case PG_HOME: page_home(&g, &in, y, &next); break;
        case PG_SCAN: page_scan(&g, &in, y); break;
        case PG_QUAR: page_quar(&g, &in, y); break;
        case PG_PROT: page_prot(&g, &in, y); break;
        case PG_HIST: page_hist(&g, &in, y); break;
        }
        gx_end();
        int again = next != page || was != page || hdef_seq() != seq || in.released;
        page = next;
        memset(&in, 0, sizeof in); in.key = -1;
        if (again) continue;
        pxui_wait(&in);
        if (in.key == KEY_RESIZE) in.key = -1;
        if (in.key == 27) { chrome_take_close(); break; }
        if (g_page >= 0) { page = g_page; g_page = -1; }
    }
    pxui_watch_jobs(0);
    pxui_take_wheel(0);
}

/* ── the Terminal ────────────────────────────────────────────────────── */

static void out(uint8_t c, const char *s) { vga_set_color(c, VGA_BLACK); vga_puts(s); vga_set_color(VGA_WHITE, VGA_BLACK); }
static void follow(void)
{
    extern void kpoll_sleep_ms(uint32_t);
    bg_follow_t f; memset(&f, 0, sizeof f);
    int shown = -1; char b[40];
    while (bg_busy(BG_DEFENDER)) {
        int p = bg_pct(BG_DEFENDER);
        if (p >= 0 && p != shown && hdef_last()->kind != HDK_UPDATE) { klog_snprintf(b, sizeof b, "\r  %d%%  %u files ", p, hdef_last()->files); vga_puts(b); shown = p; }
        if (bg_follow(&f)) { vga_puts("\nThe scan goes on in the background: `defender` says how it went.\n"); return; }
    }
    bg_follow_end(&f);
    if (shown >= 0) vga_puts("\r");
}
static void said(void)
{
    const hdef_scan_t *s = hdef_last(); char b[320];
    for (int i = 0; i < hdef_hits(); i++) {
        const hdef_hit_t *h = hdef_hit(i);
        out(h->level == HD_MALWARE ? VGA_LIGHT_RED : VGA_YELLOW, h->name);
        klog_snprintf(b, sizeof b, "  %s%s%s\n  %s %s\n", h->path, h->inner[0] ? " > " : "", h->inner, hdef_hit_text(h),
                      h->state == HDF_QUARANTINED ? "It is in quarantine now." : h->state == HDF_STUCK ? "It could not be moved: don't open it." : "It was left where it is.");
        vga_puts(b);
    }
    klog_snprintf(b, sizeof b, "%s %u file%s: %u threat%s, %u suspicious.\n", s->stopped ? "Stopped after" : "Checked", s->files, s->files == 1 ? "" : "s", s->threats, s->threats == 1 ? "" : "s", s->suspects);
    out(s->threats ? VGA_LIGHT_RED : s->suspects ? VGA_YELLOW : VGA_LIGHT_GREEN, b);
    if (s->skipped || s->locked) { klog_snprintf(b, sizeof b, "Not looked at: %u too big or not readable, %u in zips with a password.\n", s->skipped, s->locked); vga_puts(b); }
}
static int number(const char *s) { int n = 0; while (*s >= '0' && *s <= '9' && n < 1000) n = n * 10 + *s++ - '0'; return *s ? 0 : n; }
void cmd_defender(const char *args)
{
    char v[16] = "", b[320], d[24]; int n = 0; const char *a = args ? args : "", *why = "";
    while (*a == ' ') a++;
    while (*a && *a != ' ' && n < 15) v[n++] = *a++;
    v[n] = 0;
    while (*a == ' ') a++;
    hdef_ready();
    if (!v[0]) {
        static const struct { int w; const char *t; } S[4] = { { HDS_LIVE, "Live protection    " }, { HDS_SHIELD, "Ransomware shield  " }, { HDS_USB, "Check USB sticks   " }, { HDS_UPDATE, "Update by itself   " } };
        for (int i = 0; i < 4; i++) { vga_puts(S[i].t); out(hdef_on(S[i].w) ? VGA_LIGHT_GREEN : VGA_YELLOW, hdef_on(S[i].w) ? "on\n" : "off\n"); }
        defs_date(d);
        klog_snprintf(b, sizeof b, "Definitions        %s: %u malware files, %u rules\nQuarantine         %d file%s\n", d, hd_known(), hd_rules(), hdef_qn(), hdef_qn() == 1 ? "" : "s");
        vga_puts(b);
        const hdef_scan_t *s = hdef_last();
        if (s->running) vga_puts("A scan is going on.\n");
        else if (s->ended) { klog_snprintf(b, sizeof b, "Last scan          %s: %u files, %u threats, %u suspicious\n", s->when, s->files, s->threats, s->suspects); vga_puts(b); }
        vga_puts("`help defender` lists what it can do.\n");
        return;
    }
    if (!strcmp(v, "scan")) {
        int kind = !a[0] ? HDK_QUICK : !strcmp(a, "full") ? HDK_FULL : !strcmp(a, "usb") ? HDK_USB : HDK_PATH;
        char p[FM_PATH] = "";
        if (kind == HDK_PATH) {
            char q[96]; strncpy(q, a, sizeof q - 1); q[sizeof q - 1] = 0;
            make_path(p, q);
            if (!vfs_exists(p) && !vfs_is_dir(p)) { vga_puts("There is no file or folder with that name.\n"); return; }
        }
        if (!hdef_scan(kind, p)) { vga_puts("A scan is going on already.\n"); return; }
        follow();
        if (!bg_busy(BG_DEFENDER)) said();
    } else if (!strcmp(v, "stop")) {
        hdef_scan_stop();
    } else if (!strcmp(v, "update")) {
        if (!hdef_update()) { vga_puts("Wait until the scan is done.\n"); return; }
        follow();
        vga_puts(hdef_update_said()); vga_puts("\n");
    } else if (!strcmp(v, "quarantine")) {
        if (!hdef_qn()) { vga_puts("The quarantine is empty.\n"); return; }
        for (int i = 0; i < hdef_qn(); i++) {
            const hdef_q_t *q = hdef_q(i);
            klog_snprintf(b, sizeof b, "%d  %s  %s  %s\n", i + 1, q->when, q->name, q->path); vga_puts(b);
        }
        vga_puts("defender restore <n> puts one back, defender delete <n> removes it for good.\n");
    } else if (!strcmp(v, "restore") || !strcmp(v, "delete")) {
        n = number(a);
        if (n < 1 || n > hdef_qn()) { vga_puts("Which one? `defender quarantine` lists them with a number.\n"); return; }
        if (v[0] == 'd') { vga_puts(hdef_erase(n - 1) ? "Deleted for good.\n" : "It would not go.\n"); return; }
        if (hdef_restore(n - 1, &why)) vga_puts("Put back, and allowed from now on.\n");
        else { vga_puts("Not put back: "); vga_puts(why); vga_puts(".\n"); }
    } else if (!strcmp(v, "history")) {
        for (int i = 0; i < hdef_hn(); i++) { vga_puts(hdef_h(i)); vga_puts("\n"); }
        if (!hdef_hn()) vga_puts("Nothing happened yet.\n");
    } else if (!strcmp(v, "on") || !strcmp(v, "off")) {
        int on = v[1] == 'n';
        if (!hdef_switch(HDS_ALL, on)) vga_puts("Only an administrator can turn the protection off.\n");
        else vga_puts(on ? "All of the protection is on.\n" : "The protection is OFF. `defender on` turns it on again.\n");
    } else vga_puts("`help defender` lists what it can do.\n");
}

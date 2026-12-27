/* shell/taskbar.c -- the taskbar, in pixels (v0.9.8; reworked v0.9.15, v0.9.20)
 *
 *   [TH] [Search   ] [pins ...] [open windows ...]  [bt] [wifi] [sound] [80] [12:34]
 *                                                                      [07-12-2026]
 *
 * v0.9.20, Kyan's list of 22 Dec: a search box beside Start; the clock
 * opens the notifications (over the calendar) and wears their count, so the
 * bell is gone; quick settings made way for Bluetooth, Wi-Fi and sound, each
 * with its own panel (shell/traypanels.inc); and a better battery. The tray's
 * pictures are drawn here, one colour, like the clock: glyph().
 *
 * v0.9.15, Kyan's list of 7 Dec:
 *   - "the name doesn't need to be embedded": an open window is its icon,
 *     no title beside it;
 *   - opening a pinned app no longer adds a second button: the pin itself
 *     shows it is open (a short line under it; a long oxide one when it is
 *     in front), and only windows with no pin get buttons of their own;
 *   - the Start button is the studio's mark, the TH square (as at boot);
 *   - the clock is the time over the date, no version beside it; clicking
 *     it opens a calendar (shell/startmenu.c, clock_flyout_run);
 *   - "RAM free / up" left the desktop: the quick panel button (sliders)
 *     opens memory, processor, uptime, storage and brightness.
 * The bar itself grew in drivers/wm_core.inc (vga_wm_bar_h).
 *
 * Painting goes through drivers/wm_core.inc's primitives, which paint only
 * what the taskbar layer owns. Hit-testing uses the same layout function
 * as painting, so the two cannot disagree.
 */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/vga.h"
#include "../include/wm.h"
#include "../include/task.h"

extern int         desktop_tbpin_count(void);
extern const char *desktop_tbpin_id(int i);
extern int         desktop_tbpin_slot(int i);
extern int         notif_get_unread(void);
extern void        rtc_get_time(uint8_t *h, uint8_t *m, uint8_t *s);
extern void        rtc_get_date(uint8_t *d, uint8_t *mo, uint16_t *yr);

#define TB_MAXI 32
enum { TI_NONE, TI_START, TI_PIN, TI_WIN, TI_CLOCK, TI_BATT, TI_SEARCH, TI_BT, TI_NET, TI_SND };
/* v0.9.18: the battery (kernel/power.c), drawn rather than an icon */
extern int power_battery_percent(void);
extern int power_charging(void);
extern int power_on_ac(void);
extern int  wlan_present(void), wlan_connected(void), wlan_signal(void);
extern int  wifimgr_is_off(void);
extern int  netdev_active(void), netdev_link_up(int i), wlan_netdev(void);
extern int  snd_ready(void), snd_volume(void), snd_muted(void);
extern int  bt_seen(void), bt_up(void);
typedef struct { int kind, idx, x0, x1; } tb_item_t;
static tb_item_t g_it[TB_MAXI];
static int       g_nit;
static int       g_hover = -1;

static uint32_t mixc(uint32_t a, uint32_t b, int k)      /* k/255 of a */
{
    uint32_t r = (((a >> 16) & 0xFF) * (uint32_t)k + ((b >> 16) & 0xFF) * (uint32_t)(255 - k)) / 255u;
    uint32_t g = (((a >> 8) & 0xFF) * (uint32_t)k + ((b >> 8) & 0xFF) * (uint32_t)(255 - k)) / 255u;
    uint32_t bl = ((a & 0xFF) * (uint32_t)k + (b & 0xFF) * (uint32_t)(255 - k)) / 255u;
    return (r << 16) | (g << 8) | bl;
}
static uint32_t bar_bg(void){ return mixc(0xffffffu, wm_rgb(WMC_PANEL), 14); }

static void two(char *b, int v){ b[0] = (char)('0' + v / 10 % 10); b[1] = (char)('0' + v % 10); }
static void clock_text(char *t, char *d)
{
    uint8_t h, m, s, dd, mo; uint16_t yr;
    rtc_get_time(&h, &m, &s);
    two(t, h); t[2] = ':'; two(t + 3, m); t[5] = 0;
    rtc_get_date(&dd, &mo, &yr);
    two(d, dd); d[2] = '-'; two(d + 3, mo); d[5] = '-';
    d[6] = (char)('0' + yr / 1000 % 10); d[7] = (char)('0' + yr / 100 % 10);
    two(d + 8, yr % 100); d[10] = 0;
}

/* the window an open slot's pin stands for: -1 if it has none */
static int pin_of_slot(int s)
{
    for (int i = 0; i < desktop_tbpin_count(); i++)
        if (desktop_tbpin_slot(i) == s) return i;
    return -1;
}

/* v0.9.15.1: the icon size, and the cell around it -- the gaps follow
   the icon, not the bar (0.9.15's cell was 9/8 of the bar round an icon
   snapped down to 32 px: wide gaps on the HP, Kyan's photo of 7 Dec) */
static int tb_isz(void){ return px_icon_size(vga_wm_bar_h() * 3 / 4); }
static int isz_tray(void){ int s = vga_wm_bar_h() * 9 / 20; return s < 14 ? 14 : s; }
static int tb_cell(void){ int s = tb_isz(); return s + s / 2; }

/* ── the tray's pictures ──────────────────────────────────────────────
   Shapes on a 24 x 24 grid in 1/16 steps, tried at 4 x 4 points in every
   pixel, so they are smooth at any size. A shape answers 0 (nothing),
   1 (drawn) or 2 (drawn faintly: a Wi-Fi arc that is not reached). */
enum { G_WIFI, G_WIFI_OFF, G_CABLE, G_SOUND, G_MUTE, G_BT, G_SEARCH, G_BOLT };
#define U 16
static int seg(int x, int y, int x0, int y0, int x1, int y1, int hw)   /* within hw of a line */
{
    int dx = x1 - x0, dy = y1 - y0, l2 = dx * dx + dy * dy, t = (x - x0) * dx + (y - y0) * dy;
    if (t < 0) t = 0;
    if (t > l2) t = l2;
    int ex = (x - x0) - (l2 ? dx * t / l2 : 0), ey = (y - y0) - (l2 ? dy * t / l2 : 0);
    return ex * ex + ey * ey <= hw * hw;
}
static int ring(int dx, int dy, int r0, int r1){ int d = dx * dx + dy * dy; return d >= r0 * r0 && d <= r1 * r1; }
static int shape(int g, int x, int y, int lv)
{
    switch (g) {
    case G_WIFI: case G_WIFI_OFF: {
        int dx = x - 12 * U, dy = y - 19 * U, r = 0;
        if (g == G_WIFI_OFF) {
            if (seg(x, y, 4 * U, 3 * U, 20 * U, 21 * U, 15)) return 1;
            if (seg(x, y, 4 * U, 3 * U, 20 * U, 21 * U, 40)) return 0;
        }
        if (ring(dx, dy, 0, 2 * U)) r = 1;
        else if (dy < 0 && (dx < 0 ? -dx : dx) <= -dy + U) {
            if (ring(dx, dy, 5 * U, 7 * U + 4)) r = lv >= 2 ? 1 : 2;
            else if (ring(dx, dy, 9 * U + 8, 11 * U + 12)) r = lv >= 3 ? 1 : 2;
            else if (ring(dx, dy, 14 * U, 16 * U + 4)) r = lv >= 4 ? 1 : 2;
        }
        return r && g == G_WIFI_OFF ? 2 : r; }
    case G_CABLE:                       /* a screen on a stand, and its cable */
        if (x >= 3 * U && x <= 21 * U && y >= 4 * U && y <= 16 * U)
            return !(x >= 5 * U && x <= 19 * U && y >= 6 * U && y <= 14 * U);
        if (y > 16 * U && y < 19 * U) return x >= 11 * U && x <= 13 * U;
        return y >= 19 * U && y <= 21 * U && x >= 7 * U && x <= 17 * U;
    case G_SOUND: case G_MUTE: {
        if (x >= 2 * U && x <= 6 * U && y >= 9 * U && y <= 15 * U) return 1;
        if (x > 6 * U && x <= 11 * U) { int k = (x - 6 * U); return y >= 9 * U - k && y <= 15 * U + k; }
        if (g == G_MUTE) return seg(x, y, 15 * U, 9 * U, 21 * U, 15 * U, 15) || seg(x, y, 21 * U, 9 * U, 15 * U, 15 * U, 15);
        int dx = x - 11 * U, dy = y - 12 * U;
        if (dx > U && (dy < 0 ? -dy : dy) <= dx + U) {
            if (ring(dx, dy, 3 * U + 8, 5 * U + 6)) return lv >= 1 ? 1 : 2;
            if (ring(dx, dy, 8 * U, 9 * U + 14)) return lv >= 2 ? 1 : 2;
        }
        return 0; }
    case G_BT:
        return seg(x, y, 12 * U, 3 * U, 12 * U, 21 * U, 15) ||
               seg(x, y, 12 * U, 3 * U, 17 * U, 7 * U + 8, 15) || seg(x, y, 17 * U, 7 * U + 8, 7 * U, 16 * U + 8, 15) ||
               seg(x, y, 12 * U, 21 * U, 17 * U, 16 * U + 8, 15) || seg(x, y, 17 * U, 16 * U + 8, 7 * U, 7 * U + 8, 15);
    case G_SEARCH:
        return ring(x - 10 * U, y - 10 * U, 5 * U, 7 * U) || seg(x, y, 15 * U + 4, 15 * U + 4, 20 * U, 20 * U, 17);
    case G_BOLT:
        /* two triangles that share the middle */
        if (y >= 3 * U && y <= 13 * U) return x >= 15 * U - (y - 3 * U) * 9 / 10 - U && x <= 15 * U - (y - 3 * U) / 5 && x >= 6 * U;
        if (y > 13 * U && y <= 21 * U) return x <= 18 * U - (y - 11 * U) * 9 / 10 + U / 2 && x >= 12 * U - (y - 11 * U) / 4;
        return 0;
    }
    return 0;
}
void tray_glyph(int g, int px, int py, int s, int lv, uint32_t c, uint32_t bg)
{
    if (s < 8) return;
    for (int j = 0; j < s; j++) for (int i = 0; i < s; i++) {
        int on = 0;
        for (int b = 0; b < 4; b++) for (int a = 0; a < 4; a++) {
            int r = shape(g, (8 * i + 2 * a + 1) * 24 * U / (8 * s), (8 * j + 2 * b + 1) * 24 * U / (8 * s), lv);
            on += r == 1 ? 3 : r == 2 ? 1 : 0;
        }
        if (on) px_fill(px + i, py + j, 1, 1, mixc(c, bg, on * 255 / 48));
    }
}
/* what the network icon shows: which picture, and how many arcs */
static int net_glyph(int *lv)
{
    int a = netdev_active();
    *lv = 0;
    if (wlan_connected()) {
        int r = wlan_signal();
        *lv = r >= -55 ? 4 : r >= -67 ? 3 : r >= -78 ? 2 : 1;
        return G_WIFI;
    }
    if (a >= 0 && a != wlan_netdev() && netdev_link_up(a)) return G_CABLE;
    return wlan_present() && !wifimgr_is_off() ? G_WIFI : G_WIFI_OFF;
}

static void layout(void)
{
    int rx0, rx1, bh = vga_wm_bar_h(), fp = vga_wm_font_px();
    vga_wm_reach(&rx0, &rx1);           /* where the pointer can go */
    int W = rx1, x = rx0 + bh / 4, i, cell = tb_cell();
    char t[8], d[12];
    g_nit = 0;
    g_it[g_nit++] = (tb_item_t){ TI_START, 0, x, x + cell };
    x += cell;
    {   /* the search box, or only its glass when the screen is narrow */
        int sw = W - rx0 >= bh * 20 ? fp * 13 : cell;
        g_it[g_nit++] = (tb_item_t){ TI_SEARCH, 0, x, x + sw };
        x += sw + tb_isz() / 4;
    }
    for (i = 0; i < desktop_tbpin_count() && g_nit < TB_MAXI - 8; i++) {
        g_it[g_nit++] = (tb_item_t){ TI_PIN, i, x, x + cell };
        x += cell;
    }
    /* the right side first, so the windows know how much room they have */
    clock_text(t, d);
    int sf = fp * 4 / 5;
    int cw = px_text_w(d, sf, 0); if (px_text_w(t, fp, 0) > cw) cw = px_text_w(t, fp, 0);
    cw += bh / 2;
    if (notif_get_unread() > 0) cw += fp * 2;
    int kx1 = W - bh / 6, kx0 = kx1 - cw, tc = isz_tray() + bh / 3;
    int bpct = power_battery_percent();
    int bx1 = kx0, bx0 = bx1 - (bpct >= 0 ? isz_tray() * 7 / 4 + bh / 3 : 0);
    int sx0 = bx0 - tc, wx0 = sx0 - tc, qx0 = wx0 - (bt_seen() ? tc : 0);
    for (i = 1; i < TASK_MAX && g_nit < TB_MAXI - 5; i++) {
        if (!vga_wm_is_open(i) || vga_wm_tab_hidden(i) || pin_of_slot(i) >= 0) continue;
        if (x + cell > qx0 - bh / 3) break;
        g_it[g_nit++] = (tb_item_t){ TI_WIN, i, x, x + cell };
        x += cell;
    }
    if (qx0 < wx0) g_it[g_nit++] = (tb_item_t){ TI_BT, 0, qx0, wx0 };
    g_it[g_nit++] = (tb_item_t){ TI_NET, 0, wx0, sx0 };
    g_it[g_nit++] = (tb_item_t){ TI_SND, 0, sx0, bx0 };
    if (bpct >= 0) g_it[g_nit++] = (tb_item_t){ TI_BATT, 0, bx0, bx1 };
    g_it[g_nit++] = (tb_item_t){ TI_CLOCK, 0, kx0, kx1 };
}

/* the studio's mark as the Start button (kernel/bootsplash.c draws it at boot) */
static void th_button(int x, int y, int s, uint32_t under, int hov)
{
    uint32_t fill = hov ? 0xcc4a2cu : 0xb83d22u;
    int r = s / 7 > 2 ? s / 7 : 2, tp = s * 46 / 100;
    px_round(x, y, s, s, r, fill, under);
    int tw = px_text_w("TH", tp, 1);
    px_text(x + (s - tw) / 2, y + (s - px_text_h(tp, 1)) / 2, "TH", tp, 1, 0xffffffu, fill, 0);
}

/* under an app's icon: a dot when it is open, an oxide line when in front */
static void open_mark(int x0, int x1, int y, int bh, int slot, uint32_t ib)
{
    int w = x1 - x0;
    if (slot < 0) return;
    if (slot == vga_wm_front_slot() && !vga_wm_is_min(slot))
        px_round(x0 + w / 2 - bh / 5, y + bh - 5, bh * 2 / 5, 3, 1, wm_rgb(WMC_ACCENT), ib);
    else
        px_round(x0 + w / 2 - 3, y + bh - 5, 6, 3, 1, wm_rgb(WMC_TEXT_OFF), ib);
}

static void tray_battery(int x, int y, int bh, int gs, int pct, int chg, uint32_t fg, uint32_t bg)
{
    int h = gs * 13 / 16, w = gs * 3 / 2, r = h * 3 / 10, by = y + (bh - h) / 2, fp = h * 4 / 5;
    uint32_t track = mixc(fg, bg, 105);
    uint32_t fill = chg ? 0x34c759u : pct <= 10 ? 0xff453au : pct <= 20 ? 0xff9f0au : fg;
    int fw = w * pct / 100;
    px_round(x, by, w, h, r, track, bg);
    px_round(x + w + 1, by + h / 3, gs / 9 < 2 ? 2 : gs / 9, h - 2 * (h / 3), 1, pct >= 100 ? fill : track, bg);
    if (fw >= 2 * r) {
        px_round(x, by, fw, h, r, fill, track);
        if (fw < w - r) px_fill(x + fw - r, by, r, h, fill);      /* a straight edge inside */
        /* the corners again, against the bar and not the track */
        if (fw >= w - r) px_round(x, by, w, h, r, fill, bg);
    } else if (fw > 0) px_fill(x + 1, by + r, fw, h - 2 * r, fill);
    char t[5]; int k = 0;
    if (pct >= 100) t[k++] = '1';
    if (pct >= 10) t[k++] = (char)('0' + pct / 10 % 10);
    t[k++] = (char)('0' + pct % 10); t[k] = 0;
    int tw = px_text_w(t, fp, 1), bw = chg ? h * 3 / 5 : 0, tx = x + (w - tw - bw) / 2;
    uint32_t ink = chg || pct <= 20 ? 0xffffffu : bg, on = tx + tw / 2 < x + fw ? fill : track;
    px_text(tx, by + (h - px_text_h(fp, 1)) / 2, t, fp, 1, ink, on, 0);
    if (chg) tray_glyph(G_BOLT, tx + tw - 1, by + h / 8, h * 3 / 4, 0, ink, on);
}

void taskbar_paint(int x0, int y0, int x1, int y1)
{
    int bh = vga_wm_bar_h(), fp = vga_wm_font_px(), H = vga_screen_h(), y = H - bh;
    uint32_t bg = bar_bg(), fg = wm_rgb(WMC_TEXT), dim = wm_rgb(WMC_TEXT_OFF);
    (void)x0; (void)y0; (void)y1;
    layout();
    px_fill(0, y, x1, bh, bg);
    px_fill(0, y, x1, 1, mixc(0xffffffu, bg, 30));          /* a hairline on top */
    int isz = tb_isz(), r = bh / 5;
    for (int k = 0; k < g_nit; k++) {
        tb_item_t *it = &g_it[k];
        int w = it->x1 - it->x0, hov = k == g_hover;
        int slot = it->kind == TI_WIN ? it->idx : it->kind == TI_PIN ? desktop_tbpin_slot(it->idx) : -1;
        int front = slot > 0 && slot == vga_wm_front_slot() && !vga_wm_is_min(slot);
        uint32_t ib = bg;
        if (it->kind == TI_START || (it->kind == TI_SEARCH && w > tb_cell())) ib = bg;
        else if (front) ib = mixc(0xffffffu, bg, 30);
        else if (hov)   ib = mixc(0xffffffu, bg, 20);
        if (ib != bg) px_round(it->x0 + 2, y + 4, w - 4, bh - 8, r, ib, bg);
        switch (it->kind) {
        case TI_START: {
            int s = isz;                    /* v0.9.15.1: the size of the icons */
            th_button(it->x0 + (w - s) / 2, y + (bh - s) / 2, s, bg, hov);
            break; }
        case TI_PIN: {
            const char *id = desktop_tbpin_id(it->idx);
            int ic = wm_icon_find(id);
            px_icon(it->x0 + (w - isz) / 2, y + (bh - isz) / 2 - 1, ic < 0 ? wm_icon_find("_app") : ic, isz, ib);
            open_mark(it->x0, it->x1, y, bh, slot, ib);
            break; }
        case TI_WIN:
            px_icon(it->x0 + (w - isz) / 2, y + (bh - isz) / 2 - 1, vga_wm_icon_of(it->idx), isz, ib);
            open_mark(it->x0, it->x1, y, bh, slot, ib);
            break;
        case TI_SEARCH: {
            int gs = isz_tray() * 4 / 5, m = bh / 6;
            if (w <= tb_cell()) { tray_glyph(G_SEARCH, it->x0 + (w - gs) / 2, y + (bh - gs) / 2, gs, 0, fg, ib); break; }
            /* white on a light bar was no box at all */
            int light = ((bg >> 16 & 255) + (bg >> 8 & 255) + (bg & 255)) > 450;
            uint32_t ink = light ? 0x000000u : 0xffffffu;
            uint32_t edge = mixc(ink, bg, 45), in = light ? mixc(0xffffffu, bg, hov ? 230 : 160) : mixc(ink, bg, hov ? 30 : 16);
            px_round(it->x0, y + m, w, bh - 2 * m, (bh - 2 * m) / 2, edge, bg);
            px_round(it->x0 + 1, y + m + 1, w - 2, bh - 2 * m - 2, (bh - 2 * m) / 2 - 1, in, edge);
            tray_glyph(G_SEARCH, it->x0 + bh / 4, y + (bh - gs) / 2, gs, 0, dim, in);
            px_text(it->x0 + bh / 4 + gs + bh / 6, y + (bh - px_text_h(fp, 0)) / 2, "Search", fp, 0, dim, in, 0);
            break; }
        case TI_BT: {
            int gs = isz_tray(), up = bt_up();
            tray_glyph(G_BT, it->x0 + (w - gs) / 2, y + (bh - gs) / 2, gs, 0, up ? fg : mixc(fg, ib, 110), ib);
            break; }
        case TI_NET: {
            int gs = isz_tray(), lv, g = net_glyph(&lv);
            tray_glyph(g, it->x0 + (w - gs) / 2, y + (bh - gs) / 2, gs, lv, fg, ib);
            break; }
        case TI_SND: {
            int gs = isz_tray(), ok = snd_ready(), v = snd_volume();
            if (!ok || snd_muted() || !v) tray_glyph(G_MUTE, it->x0 + (w - gs) / 2, y + (bh - gs) / 2, gs, 0, ok ? fg : mixc(fg, ib, 110), ib);
            else tray_glyph(G_SOUND, it->x0 + (w - gs) / 2, y + (bh - gs) / 2, gs, v > 50 ? 2 : 1, fg, ib);
            break; }
        case TI_BATT: {
            /* v0.9.20: a rounded battery filled to its level, the number in
               it; green while charging, orange under 20 %, red under 10 % */
            int pct = power_battery_percent(), chg = power_charging() || power_on_ac() == 1;
            if (pct < 0) break;
            if (pct > 100) pct = 100;
            tray_battery(it->x0 + bh / 6, y, bh, isz_tray(), pct, chg, fg, ib);
            break; }
        case TI_CLOCK: {
            char t[8], d[12]; clock_text(t, d);
            int sf = fp * 4 / 5, th = px_text_h(fp, 0), dh = px_text_h(sf, 0);
            int ty = y + (bh - th - dh - 2) / 2;
            px_text(it->x1 - bh / 4 - px_text_w(t, fp, 0), ty, t, fp, 0, fg, ib, 0);
            px_text(it->x1 - bh / 4 - px_text_w(d, sf, 0), ty + th + 2, d, sf, 0, dim, ib, 0);
            int n = notif_get_unread();
            if (n > 0) {                    /* v0.9.20: the bell's count, here */
                char b[4]; int bs = fp * 5 / 4, bp = fp * 3 / 4;
                if (n > 9) { b[0] = '9'; b[1] = '+'; b[2] = 0; }
                else { b[0] = (char)('0' + n); b[1] = 0; }
                int bw = px_text_w(b, bp, 1) + bs / 2; if (bw < bs) bw = bs;
                int bx = it->x0 + bh / 8, by = y + (bh - bs) / 2;
                px_round(bx, by, bw, bs, bs / 2, wm_rgb(WMC_ACCENT), ib);
                px_text(bx + (bw - px_text_w(b, bp, 1)) / 2, by + (bs - px_text_h(bp, 1)) / 2, b, bp, 1, 0xffffffu, wm_rgb(WMC_ACCENT), 0);
            }
            break; }
        }
    }
}

/* 1 Start, 2 a pin (*idx which), 3 a window (*idx its slot), 5 the clock,
   6 the battery, 7 search, 8 Bluetooth, 9 the network, 10 sound, 0 nothing */
int taskbar_hit(int x, int y, int *idx)
{
    if (y < vga_screen_h() - vga_wm_bar_h()) return 0;
    layout();
    for (int k = 0; k < g_nit; k++)
        if (x >= g_it[k].x0 && x < g_it[k].x1) {
            if (idx) *idx = g_it[k].idx;
            switch (g_it[k].kind) {
            case TI_START: return 1;
            case TI_PIN:   return 2;
            case TI_WIN:   return 3;
            case TI_CLOCK: return 5;
            case TI_BATT:  return 6;
            case TI_SEARCH:return 7;
            case TI_BT:    return 8;
            case TI_NET:   return 9;
            case TI_SND:   return 10;
            }
        }
    return 0;
}

/* where window `slot` has its button; 0 if it has none (drivers/wm_anim.inc) */
int taskbar_slot_x(int slot, int *x0, int *x1)
{
    layout();
    for (int k = 0; k < g_nit; k++)
        if ((g_it[k].kind == TI_WIN && g_it[k].idx == slot) || (g_it[k].kind == TI_PIN && desktop_tbpin_slot(g_it[k].idx) == slot)) {
            *x0 = g_it[k].x0; *x1 = g_it[k].x1;
            return 1;
        }
    return 0;
}

/* The item under (x,y) lights; 1 if that changed. (-1,-1): none. */
int taskbar_hover(int x, int y)
{
    int h = -1;
    if (x >= 0 && y >= vga_screen_h() - vga_wm_bar_h()) {
        layout();
        for (int k = 0; k < g_nit; k++)
            if (x >= g_it[k].x0 && x < g_it[k].x1) { h = k; break; }
    }
    if (h == g_hover) return 0;
    g_hover = h;
    return 1;
}

/* Changes when anything the taskbar shows does. */
uint32_t taskbar_sig(void)
{
    uint8_t h, m, s, d, mo; uint16_t yr;
    uint32_t sig;
    rtc_get_time(&h, &m, &s);
    rtc_get_date(&d, &mo, &yr);
    sig = (uint32_t)h * 60u + m;
    sig = sig * 31u + d;
    sig = sig * 31u + (uint32_t)vga_wm_front_slot();
    sig = sig * 31u + (uint32_t)notif_get_unread();
    sig = sig * 31u + (uint32_t)desktop_tbpin_count();
    sig = sig * 31u + (uint32_t)(power_battery_percent() + 2) * 4u + (uint32_t)power_charging() * 2u
                    + (uint32_t)(power_on_ac() == 1);
    for (int i = 1; i < TASK_MAX; i++)
        sig = sig * 31u + (uint32_t)(vga_wm_is_open(i) * 2 + vga_wm_is_min(i) + vga_wm_icon_of(i) * 4 + vga_wm_tab_hidden(i) * 4096);
    int lv = 0, g = net_glyph(&lv), v = snd_volume();
    sig = sig * 31u + (uint32_t)(g * 8 + lv);
    sig = sig * 31u + (uint32_t)(snd_ready() * 8 + snd_muted() * 4 + (v > 50 ? 2 : v > 0));
    sig = sig * 31u + (uint32_t)(bt_seen() * 2 + bt_up());
    for (int i = 0; i < desktop_tbpin_count(); i++)
        sig = sig * 31u + (uint32_t)(desktop_tbpin_slot(i) + 1);
    return sig;
}

/* shell/taskbar.c -- the taskbar, in pixels (v0.9.8; reworked v0.9.15)
 *
 *   [TH] [pins ...] [other open windows ...]      [quick] [bell] [12:34]
 *                                                                [07-12-2026]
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
enum { TI_NONE, TI_START, TI_PIN, TI_WIN, TI_NOTIF, TI_CLOCK, TI_QUICK, TI_BATT };
/* v0.9.18: the battery (kernel/power.c), drawn rather than an icon */
extern int power_battery_percent(void);
extern int power_charging(void);
extern int power_on_ac(void);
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
static int tb_cell(void){ int s = tb_isz(); return s + s / 2; }

static void layout(void)
{
    int rx0, rx1, bh = vga_wm_bar_h(), fp = vga_wm_font_px();
    vga_wm_reach(&rx0, &rx1);           /* where the pointer can go */
    int W = rx1, x = rx0 + bh / 4, i, cell = tb_cell();
    char t[8], d[12];
    g_nit = 0;
    g_it[g_nit++] = (tb_item_t){ TI_START, 0, x, x + cell };
    x += cell + tb_isz() / 4;
    for (i = 0; i < desktop_tbpin_count() && g_nit < TB_MAXI - 6; i++) {
        g_it[g_nit++] = (tb_item_t){ TI_PIN, i, x, x + cell };
        x += cell;
    }
    /* the right side first, so the windows know how much room they have */
    clock_text(t, d);
    int sf = fp * 4 / 5;
    int cw = px_text_w(d, sf, 0); if (px_text_w(t, fp, 0) > cw) cw = px_text_w(t, fp, 0);
    cw += bh / 2;
    int kx1 = W - bh / 6, kx0 = kx1 - cw;
    int nx1 = kx0, nx0 = nx1 - cell;
    int bx1 = nx0, bx0 = bx1;
    int bpct = power_battery_percent();
    if (bpct >= 0) bx0 = bx1 - (px_text_w("100%", fp * 4 / 5, 0) + tb_isz());
    int qx1 = bx0, qx0 = qx1 - cell;
    for (i = 1; i < TASK_MAX && g_nit < TB_MAXI - 3; i++) {
        if (!vga_wm_is_open(i) || pin_of_slot(i) >= 0) continue;
        if (x + cell > qx0 - bh / 3) break;
        g_it[g_nit++] = (tb_item_t){ TI_WIN, i, x, x + cell };
        x += cell;
    }
    g_it[g_nit++] = (tb_item_t){ TI_QUICK, 0, qx0, qx1 };
    if (bpct >= 0) g_it[g_nit++] = (tb_item_t){ TI_BATT, 0, bx0, bx1 };
    g_it[g_nit++] = (tb_item_t){ TI_NOTIF, 0, nx0, nx1 };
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
    if (slot == task_front() && !vga_wm_is_min(slot))
        px_round(x0 + w / 2 - bh / 5, y + bh - 5, bh * 2 / 5, 3, 1, wm_rgb(WMC_ACCENT), ib);
    else
        px_round(x0 + w / 2 - 3, y + bh - 5, 6, 3, 1, wm_rgb(WMC_TEXT_OFF), ib);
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
        int front = slot > 0 && slot == task_front() && !vga_wm_is_min(slot);
        uint32_t ib = bg;
        if (it->kind == TI_START) ib = bg;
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
        case TI_QUICK:
            px_icon(it->x0 + (w - isz) / 2, y + (bh - isz) / 2, wm_icon_find("_quick"), isz, ib);
            break;
        case TI_NOTIF: {
            int n = notif_get_unread();
            px_icon(it->x0 + (w - isz) / 2, y + (bh - isz) / 2, wm_icon_find("_bell"), isz, ib);
            if (n > 0) {
                char b[4]; int bs = fp * 9 / 10;
                if (n > 9) { b[0] = '9'; b[1] = '+'; b[2] = 0; }
                else { b[0] = (char)('0' + n); b[1] = 0; }
                int bx = it->x0 + w / 2 + isz / 6, by = y + bh / 8;
                int bw = px_text_w(b, bs * 3 / 4, 1) + bs / 2;
                if (bw < bs) bw = bs;
                px_round(bx, by, bw, bs, bs / 2, wm_rgb(WMC_ACCENT), ib);
                px_text(bx + (bw - px_text_w(b, bs * 3 / 4, 1)) / 2, by + (bs - px_text_h(bs * 3 / 4, 1)) / 2,
                        b, bs * 3 / 4, 1, 0xffffffu, wm_rgb(WMC_ACCENT), 0);
            }
            break; }
        case TI_BATT: {
            /* a battery outline filled to its level, a dot when charging,
               and the percentage beside it */
            int pct = power_battery_percent();
            if (pct < 0) break;
            int bw = isz * 7 / 10, bhh = isz * 2 / 5, sf = fp * 4 / 5;
            int bx = it->x0 + bh / 8, by = y + (bh - bhh) / 2;
            uint32_t low = pct <= 10 && !power_charging() ? 0xd04030u : fg;
            px_fill(bx, by, bw, 1, fg); px_fill(bx, by + bhh - 1, bw, 1, fg);
            px_fill(bx, by, 1, bhh, fg); px_fill(bx + bw - 1, by, 1, bhh, fg);
            px_fill(bx + bw, by + bhh / 3, 2, bhh - 2 * (bhh / 3), fg);
            int inner = (bw - 4) * pct / 100;
            if (inner > 0) px_fill(bx + 2, by + 2, inner, bhh - 4, low);
            if (power_charging() || power_on_ac() == 1)
                px_fill(bx + bw / 2 - 1, by - 3, 3, 2, wm_rgb(WMC_ACCENT));
            char pb[6]; int k = 0;
            if (pct >= 100) pb[k++] = '1';
            if (pct >= 10) pb[k++] = (char)('0' + (pct / 10) % 10);
            pb[k++] = (char)('0' + pct % 10); pb[k++] = '%'; pb[k] = 0;
            px_text(bx + bw + 5, y + (bh - px_text_h(sf, 0)) / 2, pb, sf, 0, low, ib, 0);
            break; }
        case TI_CLOCK: {
            char t[8], d[12]; clock_text(t, d);
            int sf = fp * 4 / 5, th = px_text_h(fp, 0), dh = px_text_h(sf, 0);
            int ty = y + (bh - th - dh - 2) / 2;
            px_text(it->x1 - bh / 4 - px_text_w(t, fp, 0), ty, t, fp, 0, fg, ib, 0);
            px_text(it->x1 - bh / 4 - px_text_w(d, sf, 0), ty + th + 2, d, sf, 0, dim, ib, 0);
            break; }
        }
    }
}

/* 1 Start, 2 a pin (*idx which), 3 a window (*idx its slot), 4 the bell,
   5 the clock, 6 the quick panel (v0.9.15), 0 nothing */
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
            case TI_NOTIF: return 4;
            case TI_CLOCK: return 5;
            case TI_QUICK: return 6;
            case TI_BATT:  return 6;        /* the quick panel says more */
            }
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
    sig = sig * 31u + (uint32_t)task_front();
    sig = sig * 31u + (uint32_t)notif_get_unread();
    sig = sig * 31u + (uint32_t)desktop_tbpin_count();
    sig = sig * 31u + (uint32_t)(power_battery_percent() + 2) * 4u + (uint32_t)power_charging() * 2u
                    + (uint32_t)(power_on_ac() == 1);
    for (int i = 1; i < TASK_MAX; i++)
        sig = sig * 31u + (uint32_t)(vga_wm_is_open(i) * 2 + vga_wm_is_min(i) + vga_wm_icon_of(i) * 4);
    for (int i = 0; i < desktop_tbpin_count(); i++)
        sig = sig * 31u + (uint32_t)(desktop_tbpin_slot(i) + 1);
    return sig;
}

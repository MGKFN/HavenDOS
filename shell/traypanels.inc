/* shell/traypanels.inc -- v0.9.20: the taskbar's Bluetooth, network, sound
 * and battery panels. Part of shell/startmenu.c (it shares the flyouts'
 * frame and place).
 *
 * Kyan, 22 Dec: "the quick menu can go in my opinion and replace with Bt
 * icon wifi like windows and sound level". One icon, one panel. Memory,
 * processor and storage from the old panel are in the System app.
 *
 * A panel is a list of items that tp_fill() writes out again whenever
 * something changed; painting, clicks and keys all read that list.
 * Joining a network, scanning and switching Bluetooth on are background
 * jobs (v0.9.20.2, shell/netjobs.c): the panel shows what they say.
 */
#include "../include/wlan.h"
#include "../include/sound.h"
#include "../include/power.h"
extern int  wifimgr_count(void);
extern const char *wifimgr_name(int i);
extern int  wifimgr_find(const char *ssid);
#include "../include/bgjob.h"
#include "../include/netjobs.h"
extern int  wifimgr_is_off(void);
extern int  bt_up(void), bt_seen(void), bt_found_count(void);
#include "../include/bthost.h"
extern int  bt_found_text(int i, char *name, int cap, const char **kind, int *rssi);
extern int  netdev_active(void), netdev_link_up(int i);
extern const char *netdev_bus_name(int i);
extern void tray_glyph(int g, int px, int py, int s, int lv, uint32_t c, uint32_t bg);
extern int  klog_snprintf(char *b, uint32_t n, const char *f, ...);
enum { TG_WIFI, TG_WIFI_OFF, TG_CABLE, TG_SOUND, TG_MUTE, TG_BT, TG_SEARCH, TG_BOLT };   /* taskbar.c's glyph() */

enum { TP_BATT, TP_BT, TP_NET, TP_SND };
enum { W_HEAD, W_SLIDE, W_ROW, W_LINK, W_NOTE, W_INPUT };
enum { A_NONE, A_TOGGLE, A_SCAN, A_NET, A_SAVED, A_SETTINGS, A_VOL, A_BRI, A_OUT, A_JOIN, A_FOUND, A_PAIRED };
typedef struct { int type, act, arg, val, glyph, lv, y, h; char a[72], b[40]; } tpi_t;
#define TP_MAX 20
static tpi_t T_it[TP_MAX];
static int   T_n, T_which, T_sel, T_hov, T_bx, T_bw, T_h, T_open, T_scanned;
static char  T_msg[180], T_ssid[33], T_pw[64];
static int   T_ask, T_pn;

static tpi_t *tp_add(int type, int act, int arg, const char *a, const char *b)
{
    tpi_t *t = &T_it[T_n < TP_MAX ? T_n++ : TP_MAX - 1];
    memset(t, 0, sizeof *t);
    t->type = type; t->act = act; t->arg = arg; t->glyph = -1; t->val = -1;
    strncpy(t->a, a, sizeof t->a - 1);
    if (b) strncpy(t->b, b, sizeof t->b - 1);
    t->h = type == W_HEAD ? fp * 3 : type == W_NOTE ? fp * 2 : type == W_SLIDE ? fp * 5 / 2 : fp * 5 / 2;
    return t;
}
/* a note over as many lines as it needs */
static void tp_note(const char *s)
{
    int sm = fp * 9 / 10, w = fp * 20;
    while (*s) {
        char l[72]; int n = 0, cut = 0;
        while (s[n] && n < (int)sizeof l - 1) {
            l[n] = s[n]; l[n + 1] = 0;
            if (px_text_w(l, sm, 0) > w) break;
            n++;
            if (s[n] == ' ' || !s[n]) cut = n;
        }
        if (!cut) cut = n ? n : 1;
        memcpy(l, s, (size_t)cut); l[cut] = 0;
        tpi_t *t = tp_add(W_NOTE, A_NONE, 0, l, 0);
        t->h = px_text_h(sm, 0) + fp / 4;
        s += cut; while (*s == ' ') s++;
    }
    if (T_n) T_it[T_n - 1].h += fp / 2;
}
static int bars_of(int rssi){ return rssi >= -55 ? 4 : rssi >= -67 ? 3 : rssi >= -78 ? 2 : 1; }

static void fill_net(void)
{
    int a = netdev_active(), have = wlan_present();
    tpi_t *t = tp_add(W_HEAD, have ? A_TOGGLE : A_NONE, 0, have ? "Wi-Fi" : "Network", 0);
    if (have) t->val = wlan_connected() || !wifimgr_is_off();
    if (a >= 0 && !wlan_connected() && netdev_link_up(a)) {
        t = tp_add(W_ROW, A_NONE, 0, "Connected by cable", netdev_bus_name(a)); t->glyph = TG_CABLE;
    }
    if (!have) {
        if (a < 0 || !netdev_link_up(a)) tp_note("No network. This PC has no Wi-Fi card that HavenDOS knows; a cable or a phone on USB works.");
        tp_add(W_LINK, A_SETTINGS, 0, "Network settings", 0);
        return;
    }
    if (T_ask) {
        t = tp_add(W_ROW, A_NONE, 0, T_ssid, "Password:"); t->glyph = TG_WIFI; t->lv = 4;
        tp_add(W_INPUT, A_NONE, 0, "", 0);
        tp_add(W_LINK, A_JOIN, 0, "Connect", 0);
        if (T_msg[0]) tp_note(T_msg);
        return;
    }
    if (wlan_connected()) {
        t = tp_add(W_ROW, A_NONE, 0, wlan_ssid(), "Connected"); t->glyph = TG_WIFI; t->lv = bars_of(wlan_signal()); t->val = 1;
    }
    int shown = 0;
    if (T_scanned) for (int i = 0; i < wlan_scan_count() && shown < 6; i++) {
        char nm[33]; int r = 0, lock = 0, ok = 0;
        wlan_scan_entry(i, nm, &r, &lock, &ok);
        if (!nm[0] || (wlan_connected() && !strcmp(nm, wlan_ssid()))) continue;
        t = tp_add(W_ROW, ok ? A_NET : A_NONE, i, nm, !ok ? "Not supported" : wifimgr_find(nm) >= 0 ? "Saved" : lock ? "Password" : "Open");
        t->glyph = TG_WIFI; t->lv = bars_of(r); shown++;
    } else for (int i = 0; i < wifimgr_count() && shown < 4; i++) {
        const char *nm = wifimgr_name(i);
        if (wlan_connected() && !strcmp(nm, wlan_ssid())) continue;
        t = tp_add(W_ROW, A_SAVED, i, nm, "Saved"); t->glyph = TG_WIFI; t->lv = 0; shown++;
    }
    if (T_msg[0]) tp_note(T_msg);
    else if (T_scanned && !shown && !wlan_connected()) tp_note("No networks heard.");
    if (!bg_busy(BG_WIFI)) tp_add(W_LINK, A_SCAN, 0, T_scanned ? "Search again" : "Search for networks", 0);
    tp_add(W_LINK, A_SETTINGS, 0, "Wi-Fi settings", 0);
}
static void fill_bt(void)
{
    int up = bt_up();
    tp_add(W_HEAD, A_NONE, 0, "Bluetooth", up ? "On" : "Off");
    /* the paired ones (a click connects or disconnects), then what the last
       search found (a click pairs) */
    int shown = 0, busy = bg_busy(BG_BT);
    if (up) for (int i = 0; i < bthost_count() && shown < 5; i++, shown++) {
        char nm[40]; int kind = 0, conn = 0, le = 0; const uint8_t *a = 0;
        bthost_device(i, nm, sizeof nm, &kind, &conn, &a, &le);
        tpi_t *t = tp_add(W_ROW, busy ? A_NONE : A_PAIRED, i, nm, conn ? "Connected" : "Paired"); t->glyph = TG_BT; t->val = conn;
    }
    if (up) for (int i = 0; i < bt_found_count() && shown < 8; i++) {
        char nm[40]; const char *k = ""; int r = 0;
        if (!bt_found_text(i, nm, sizeof nm, &k, &r)) break;
        if (bthost_find(bt_found_at_addr(i)) >= 0) continue;
        tpi_t *t = tp_add(W_ROW, busy ? A_NONE : A_FOUND, i, nm, k[0] ? k : "Pair"); t->glyph = TG_BT; shown++;
    }
    if (T_msg[0]) tp_note(T_msg);
    else if (up && !shown) tp_note("Put the mouse or keyboard in pairing mode, then search.");
    if (!busy) {
        if (!up) tp_add(W_LINK, A_TOGGLE, 0, "Turn on", 0);
        else tp_add(W_LINK, A_SCAN, 0, "Search for devices", 0);
    }
    tp_add(W_LINK, A_SETTINGS, 0, "Bluetooth settings", 0);
}
static void fill_snd(void)
{
    int ok = snd_ready();
    tpi_t *t = tp_add(W_HEAD, ok ? A_TOGGLE : A_NONE, 0, "Sound", 0);
    if (ok) t->val = !snd_muted();
    if (!ok) tp_note("No sound card that HavenDOS knows.");
    else {
        t = tp_add(W_SLIDE, A_VOL, 0, "Volume", 0);
        t->val = snd_volume(); t->glyph = snd_muted() || !snd_volume() ? TG_MUTE : TG_SOUND; t->lv = snd_volume() > 50 ? 2 : 1;
        for (int i = 0; i < snd_output_count() && i < 5; i++) {
            t = tp_add(W_ROW, A_OUT, i, snd_output_name(i), i == snd_output_current() ? "In use" : "");
            t->glyph = TG_SOUND; t->lv = 2; t->val = i == snd_output_current();
        }
    }
    tp_add(W_LINK, A_SETTINGS, 0, "Sound settings", 0);
}
static void fill_batt(void)
{
    char v[40]; int p = power_battery_percent(), m = power_minutes_left();
    klog_snprintf(v, sizeof v, "%d%%", p < 0 ? 0 : p);
    tp_add(W_HEAD, A_NONE, 0, "Battery", v);
    if (power_charging()) strcpy(v, "Charging");
    else if (power_on_ac() == 1) strcpy(v, "Plugged in, not charging");
    else if (m > 0) klog_snprintf(v, sizeof v, "About %d h %d min left", m / 60, m % 60);
    else strcpy(v, "On battery");
    tp_note(v);
    int b = backlight_get();
    if (b >= 0) { tpi_t *t = tp_add(W_SLIDE, A_BRI, 0, "Brightness", 0); t->val = b; }
}
static void tp_fill(void)
{
    T_n = 0;
    if (T_which == TP_NET) fill_net();
    else if (T_which == TP_BT) fill_bt();
    else if (T_which == TP_SND) fill_snd();
    else fill_batt();
    int h = pad / 2;
    for (int i = 0; i < T_n; i++) h += T_it[i].h;
    T_h = h + pad / 2;
}

static void tp_paint(int x0, int y0, int x1, int y1)
{
    uint32_t bg, fg = wm_rgb(WMC_TEXT), dim = wm_rgb(WMC_TEXT_OFF), acc = wm_rgb(WMC_ACCENT);
    (void)x0; (void)y0; (void)x1; (void)y1;
    fly_frame(&bg);
    int y = F_y + pad / 2, th = px_text_h(fp, 0), gs = fp * 5 / 4, right = F_x + F_w - pad;
    for (int i = 0; i < T_n; i++) {
        tpi_t *t = &T_it[i];
        int mid = y + t->h / 2, tx = F_x + pad;
        uint32_t ib = bg;
        t->y = y;
        if (y + t->h > F_y + F_h) break;
        if (t->act && (t->type == W_ROW || t->type == W_LINK) && (i == T_hov || i == T_sel)) {
            ib = mixc(0xffffffu, bg, 24);
            px_round(F_x + pad / 2, y + 1, F_w - pad, t->h - 2, fp / 3, ib, bg);
        }
        if (t->glyph >= 0) { tray_glyph(t->glyph, tx, mid - gs / 2, gs, t->lv, t->type == W_ROW && t->val == 1 ? acc : fg, ib); tx += gs + fp * 2 / 3; }
        switch (t->type) {
        case W_HEAD:
            px_text(tx, mid - px_text_h(fp + 2, 1) / 2, t->a, fp + 2, 1, fg, bg, F_w / 2);
            if (t->b[0]) px_text(right - px_text_w(t->b, fp, 0), mid - th / 2, t->b, fp, 0, dim, bg, 0);
            if (t->act && t->val >= 0) {                      /* a switch */
                int sw = fp * 5 / 2, sh = fp * 4 / 3, sx = right - sw, sy = mid - sh / 2, k = sh - 6;
                uint32_t tr = t->val ? acc : mixc(0xffffffu, bg, 60);
                px_round(sx, sy, sw, sh, sh / 2, tr, bg);
                px_round(t->val ? sx + sw - k - 3 : sx + 3, sy + 3, k, k, k / 2, 0xffffffu, tr);
                if (i == T_sel) px_round(sx, sy + sh + 3, sw, 2, 1, acc, bg);
            }
            break;
        case W_SLIDE: {
            char v[8];
            if (t->glyph < 0) { int is = px_icon_size(gs); px_icon(tx, mid - is / 2, wm_icon_find("_bright"), is, bg); tx += gs + fp * 2 / 3; }
            klog_snprintf(v, sizeof v, "%d%%", t->val);
            T_bx = tx; T_bw = right - px_text_w("100%", fp, 0) - fp / 2 - tx;
            q_meter(T_bx, mid - fp / 4, T_bw, fp / 2, t->val, bg);
            { int k = fp, kx = T_bx + (T_bw - k) * (t->val > 100 ? 100 : t->val) / 100;
              px_round(kx, mid - k / 2, k, k, k / 2, 0xffffffu, bg); }
            px_text(right - px_text_w(v, fp, 0), mid - th / 2, v, fp, 0, dim, bg, 0);
            break; }
        case W_ROW: {
            int bw = t->b[0] ? px_text_w(t->b, fp * 9 / 10, 0) : 0;
            px_text(tx, mid - th / 2, t->a, fp, 0, fg, ib, right - tx - bw - fp / 2);
            if (bw) px_text(right - bw, mid - px_text_h(fp * 9 / 10, 0) / 2, t->b, fp * 9 / 10, 0, t->val == 1 ? acc : dim, ib, 0);
            break; }
        case W_LINK:
            px_text(tx, mid - th / 2, t->a, fp, 0, acc, ib, F_w - 2 * pad);
            break;
        case W_NOTE:
            px_text(tx, y, t->a, fp * 9 / 10, 0, dim, bg, F_w - 2 * pad);
            break;
        case W_INPUT: {
            char st[65]; int n = T_pn > 30 ? 30 : T_pn;
            for (int k = 0; k < n; k++) st[k] = '*';
            st[n] = 0;
            uint32_t in = mixc(0xffffffu, bg, 14);
            px_round(tx, y + 2, right - tx, t->h - 6, fp / 3, acc, bg);
            px_round(tx + 1, y + 3, right - tx - 2, t->h - 8, fp / 3 - 1, in, acc);
            px_text(tx + fp / 2, mid - 2 - th / 2, st, fp, 0, fg, in, right - tx - fp);
            px_fill(tx + fp / 2 + px_text_w(st, fp, 0) + 1, mid - 2 - th / 2, 2, th, acc);
            break; }
        }
        y += t->h;
    }
}
/* the list again, and the panel at the height it now needs */
static void tp_show(void)
{
    int was = T_h;
    tp_fill();
    if (T_open && was == T_h) { vga_wm_repaint_popup(F_x, F_y, F_x + F_w, F_y + F_h); return; }
    if (T_open) vga_wm_set_popup(0, 0, 0, 0, 0);
    fly_place(fp * 22, T_h);
    vga_wm_set_popup(F_x, F_y, F_w, F_h, tp_paint);
    T_open = 1;
}
/* v0.9.20.2: what the panel starts runs in the background
   (shell/netjobs.c), so the panel can be closed and everything else goes
   on. Open, it shows the job's own words, and at the end how it went. */
static int T_mine;                    /* this panel asked for the job */
static int tp_kind(void) { return T_which == TP_NET ? BG_WIFI : T_which == TP_BT ? BG_BT : -1; }
static void tp_news(void)
{
    int k = tp_kind();
    if (k < 0) return;
    if (bg_busy(k)) {
        const char *l = bg_status(k);
        strncpy(T_msg, l[0] ? l : "Working ...", sizeof T_msg - 1); T_msg[sizeof T_msg - 1] = 0;
        T_mine = 1;
        return;
    }
    if (!T_mine) return;
    T_mine = 0;
    int r = bg_result(k);
    T_msg[0] = 0;
    if (k == BG_BT) { strncpy(T_msg, bt_job_text(), sizeof T_msg - 1); return; }
    if (wlan_scan_count() > 0) T_scanned = 1;
    if (r != 0) strncpy(T_msg, wifi_job_text(), sizeof T_msg - 1);
    else if (wifi_job_what() == WJ_OFF) T_scanned = 0;
    else if (wifi_job_what() == WJ_SCAN) T_scanned = 1;
    if (r == 0 && wlan_connected()) { T_ask = 0; T_pn = 0; memset(T_pw, 0, sizeof T_pw); }
}
/* 1: close the panel and open Settings */
static int tp_act(int i)
{
    if (i < 0 || i >= T_n) return 0;
    tpi_t t = T_it[i];
    if (t.act == A_SETTINGS) return 1;
    if (tp_kind() >= 0 && bg_busy(tp_kind())) return 0;       /* one thing at a time; it says what */
    if (T_which == TP_NET) {
        if (t.act == A_TOGGLE) {
            T_ask = 0;
            if (t.val) wifi_job(WJ_OFF, 0, 0);
            else if (wifimgr_count()) wifi_job(WJ_ON, 0, 0);
            else t.act = A_SCAN;
        }
        if (t.act == A_SCAN) wifi_job(WJ_SCAN, 0, 0);
        else if (t.act == A_SAVED) wifi_job(WJ_SAVED, t.a, 0);
        else if (t.act == A_NET) {
            int r = 0, lock = 0, ok = 0;
            wlan_scan_entry(t.arg, T_ssid, &r, &lock, &ok);
            T_msg[0] = 0;
            if (lock && wifimgr_find(T_ssid) < 0) { T_ask = 1; T_pn = 0; T_pw[0] = 0; }
            else wifi_job(lock ? WJ_SAVED : WJ_JOIN, T_ssid, "");
        } else if (t.act == A_JOIN && T_pn) wifi_job(WJ_JOIN, T_ssid, T_pw);
    } else if (T_which == TP_BT) {
        if (t.act == A_TOGGLE) bt_job(BJ_ON, 0);
        else if (t.act == A_SCAN) bt_job(BJ_SCAN, 10);
        else if (t.act == A_FOUND) bt_job(BJ_PAIR, t.arg);
        else if (t.act == A_PAIRED) {
            if (t.val == 1) { bthost_disconnect(t.arg); strcpy(T_msg, "Disconnecting."); }
            else { bthost_connect(t.arg); strncpy(T_msg, bthost_message(0), sizeof T_msg - 1); }
        }
    } else if (T_which == TP_SND) {
        if (t.act == A_TOGGLE) snd_set_muted(!snd_muted());
        else if (t.act == A_OUT) snd_output_select(t.arg);
    }
    tp_news();
    tp_show();
    return 0;
}
static int tp_at(int mx, int my)
{
    if (mx < F_x || mx >= F_x + F_w) return -1;
    for (int i = 0; i < T_n; i++) if (my >= T_it[i].y && my < T_it[i].y + T_it[i].h) return i;
    return -1;
}
static void tp_slide(int act, int v)
{
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    if (act == A_VOL) { snd_set_volume(v); if (snd_muted()) snd_set_muted(0); }
    else if (act == A_BRI) backlight_set(v);
    tp_show();
}
static void tp_run(int which)
{
    int done = 0, sett = 0, drag = -1, lx = -2, ly = -2, dirty_cfg = 0;
    uint32_t next = get_ticks() + 100, seq = bg_seq();
    if (!vga_wm_on()) return;
    wm_busy(1);
    fp = vga_wm_font_px(); pad = fp;
    T_which = which; T_open = 0; T_h = 0; T_sel = T_hov = -1; T_msg[0] = 0; T_ask = 0; T_pn = 0;
    T_scanned = which == TP_NET && wlan_present() && wlan_scan_count() > 0;
    T_mine = 0;
    tp_news();
    mouse_take_wm_clicks(0, 0);
    tp_show();
    while (!done) {
        int k = keyboard_getchar(), cx, cy, mx, my;
        wm_pointer_update();
        if ((int32_t)(get_ticks() - next) >= 0 || (bg_seq() != seq && (int32_t)(next - get_ticks()) < 85)) {
            next = get_ticks() + 100; seq = bg_seq();
            tp_news(); tp_show();
        }
        mouse_get_px(&mx, &my);
        if (mx != lx || my != ly) {
            int h = tp_at(mx, my);
            lx = mx; ly = my;
            if (h != T_hov) { T_hov = h; vga_wm_repaint_popup(F_x, F_y, F_x + F_w, F_y + F_h); }
        }
        int c = mouse_take_wm_clicks(&cx, &cy), down = mouse_buttons_raw() & 1;
        if (!down) drag = -1;
        else if (drag < 0) { int i = tp_at(mx, my); if (i >= 0 && T_it[i].type == W_SLIDE && mx >= T_bx - fp) drag = i; }
        if (drag >= 0) {
            int v = (mx - T_bx) * 100 / (T_bw ? T_bw : 1);
            if (v < 0) v = 0;
            if (v > 100) v = 100;
            if (v != T_it[drag].val) { tp_slide(T_it[drag].act, v); dirty_cfg = 1; }
        } else if (c) {
            if (cx < F_x || cx >= F_x + F_w || cy < F_y || cy >= F_y + F_h) { g_out_x = cx; g_out_y = cy; done = 1; }
            else if (c & 1) {
                int i = tp_at(cx, cy);
                if (i >= 0 && T_it[i].act && T_it[i].type != W_SLIDE) { if (which == TP_SND) dirty_cfg = 1; if (tp_act(i)) { done = 1; sett = 1; } }
            }
        }
        if (k == 27) { if (T_ask) { T_ask = 0; T_msg[0] = 0; T_pn = 0; memset(T_pw, 0, sizeof T_pw); tp_show(); } else done = 1; }
        else if (k == KEY_SUPER) done = 1;
        else if (T_ask && k >= 32 && k < 127) { if (T_pn < 63) { T_pw[T_pn++] = (char)k; T_pw[T_pn] = 0; } T_msg[0] = 0; tp_show(); }
        else if (T_ask && (k == 8 || k == 127)) { if (T_pn) T_pw[--T_pn] = 0; tp_show(); }
        else if (T_ask && (k == '\n' || k == '\r')) { for (int i = 0; i < T_n; i++) if (T_it[i].act == A_JOIN) { tp_act(i); break; } }
        else if (k == KEY_UP || k == KEY_DOWN || k == '\t') {
            int st = k == KEY_UP ? -1 : 1, i = T_sel;
            for (int n = 0; n < T_n; n++) { i += st; if (i < 0) i = T_n - 1; if (i >= T_n) i = 0; if (T_it[i].act) { T_sel = i; break; } }
            tp_show();
        }
        else if (k == KEY_LEFT || k == KEY_RIGHT) {
            for (int i = 0; i < T_n; i++) if (T_it[i].type == W_SLIDE) { tp_slide(T_it[i].act, T_it[i].val + (k == KEY_RIGHT ? 5 : -5)); dirty_cfg = 1; break; }
        }
        else if (k == '\n' || k == '\r' || k == ' ') { if (T_sel >= 0) { if (which == TP_SND) dirty_cfg = 1; if (tp_act(T_sel)) { done = 1; sett = 1; } } }
        if (k == -1 && !c) kpoll_sleep_ms(15);
    }
    memset(T_pw, 0, sizeof T_pw); T_pn = 0; T_ask = 0;
    T_open = 0;
    vga_wm_set_popup(0, 0, 0, 0, 0);
    wm_busy(0);
    vga_wm_repaint_bar();
    if (dirty_cfg) { extern void cfg_save(void); cfg_save(); }
    if (sett) {
        settings_next(which == TP_SND ? "sound" : which == TP_BT ? "bluetooth" : wlan_present() ? "wifi" : "network");
        chrome_leave_front(); desktop_open_app("settings");
    }
}
void tray_battery_run(void) { tp_run(TP_BATT); }
void tray_bt_run(void)      { tp_run(TP_BT); }
void tray_net_run(void)     { tp_run(TP_NET); }
void tray_sound_run(void)   { tp_run(TP_SND); }

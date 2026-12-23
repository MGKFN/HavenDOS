/* ════════════════════════════════════════════════════════════════════
   shell/netjobs.c -- Wi-Fi, Bluetooth and DHCP in the background.
   v0.9.20.2.

   Kyan, 23 Dec: "when ... using the wifi scan bt scan start stuff i cant
   do smth else at the same time". The drivers wait as they always did;
   run as a job, those waits are everyone else's turn. include/netjobs.h
   says how the pages use this.
   ════════════════════════════════════════════════════════════════════ */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/klog.h"
#include "../include/wlan.h"
#include "../include/bgjob.h"
#include "../include/netjobs.h"

typedef void (*line_fn)(const char *s);
extern void vga_puts(const char *s);

/* ── Wi-Fi ───────────────────────────────────────────────────────────── */
extern int  wifimgr_disconnect(line_fn line);
extern int  wifimgr_connect_saved(line_fn line);
extern int  wifimgr_join_saved(const char *ssid, line_fn line);
extern void wifimgr_remember(void);

static struct { int what; char ssid[40], pass[64]; } g_w;
static char g_wtext[96];
const char *wifi_job_text(void) { return g_wtext; }
int wifi_job_what(void) { return g_w.what; }

static int wifi_fn(void *arg)
{
    (void)arg;
    int r = -1;
    g_wtext[0] = 0;
    switch (g_w.what) {
    case WJ_FIRMWARE: r = wlan_fetch(bg_say); break;
    case WJ_START:    r = wlan_start(bg_say); break;
    case WJ_SCAN:     r = wlan_scan(bg_say); break;
    case WJ_ON:       r = wifimgr_connect_saved(bg_say); break;
    case WJ_OFF:      r = wifimgr_disconnect(bg_say); break;
    case WJ_SECURITY: r = wlan_net_security(g_w.ssid, bg_say); break;
    case WJ_SAVED:    r = wifimgr_join_saved(g_w.ssid, bg_say); break;
    case WJ_JOIN:
        r = wlan_join(g_w.ssid, g_w.pass, bg_say);
        if (r == 0 && wlan_connected()) wifimgr_remember();
        break;
    }
    memset(g_w.pass, 0, sizeof g_w.pass);

    int joining = g_w.what == WJ_ON || g_w.what == WJ_SAVED || g_w.what == WJ_JOIN;
    if (g_w.what == WJ_OFF)       strcpy(g_wtext, "Wi-Fi is off.");
    else if (g_w.what == WJ_SCAN && r == 0)
        strcpy(g_wtext, wlan_scan_count() ? "Done. Choose a network." : "No networks heard.");
    else if (joining && r == 0 && wlan_connected())
        klog_snprintf(g_wtext, sizeof g_wtext, "Connected to %s.", wlan_ssid());
    else if (joining && r == -2)  strcpy(g_wtext, "That password isn't right. Capitals count.");
    else if (r < 0) {                       /* the driver's own last words */
        strncpy(g_wtext, bg_status(BG_WIFI), sizeof g_wtext - 1);
        if (!g_wtext[0]) strcpy(g_wtext, "That did not work.");
    }
    return r;
}
static void wifi_set(int what, const char *ssid, const char *pass)
{
    g_w.what = what;
    strncpy(g_w.ssid, ssid ? ssid : "", sizeof g_w.ssid - 1); g_w.ssid[sizeof g_w.ssid - 1] = 0;
    strncpy(g_w.pass, pass ? pass : "", sizeof g_w.pass - 1); g_w.pass[sizeof g_w.pass - 1] = 0;
}
int wifi_job(int what, const char *ssid, const char *pass)
{
    if (bg_busy(BG_WIFI)) return 0;
    wifi_set(what, ssid, pass);
    return bg_start(BG_WIFI, "Wi-Fi", wifi_fn, 0);
}
int wifi_job_run(int what, const char *ssid, const char *pass, line_fn line)
{
    if (!bg_busy(BG_WIFI)) wifi_set(what, ssid, pass);
    return bg_run(BG_WIFI, "Wi-Fi", wifi_fn, 0, line);
}

/* ── Bluetooth: the card is usb/btusb.c's ────────────────────────────── */
extern int  bt_turn_on(line_fn line);
extern int  bt_scan(int secs, line_fn line);
extern void bt_cmd(const char *a1, const char *a2);

static struct { int what, secs; char a1[24], a2[24]; } g_b;
static char g_btext[96];
const char *bt_job_text(void) { return g_btext; }

static int bt_fn(void *arg)
{
    (void)arg;
    int r;
    g_btext[0] = 0;
    if (g_b.what == BJ_ON) {
        r = bt_turn_on(bg_say);
        if (r != 0) {
            strncpy(g_btext, bg_status(BG_BT), sizeof g_btext - 1);
            if (!g_btext[0]) strcpy(g_btext, "Bluetooth did not start.");
        }
    } else {
        r = bt_scan(g_b.secs, bg_say);
        if (r < 0) strncpy(g_btext, bg_status(BG_BT), sizeof g_btext - 1);
        else if (r == 0) strcpy(g_btext, "Nothing found. Is the device in pairing mode, and close by?");
    }
    return r;
}
int bt_job(int what, int secs)
{
    if (bg_busy(BG_BT)) return 0;
    g_b.what = what; g_b.secs = secs;
    return bg_start(BG_BT, "Bluetooth", bt_fn, 0);
}

static int bt_cmd_fn(void *arg) { (void)arg; bt_cmd(g_b.a1, g_b.a2); return 0; }
static void puts_line(const char *s) { vga_puts(s); vga_puts("\n"); }
void bt_command(const char *a1, const char *a2)
{
    if (bg_busy(BG_BT)) { puts_line("Bluetooth is busy. Try again in a moment."); return; }
    strncpy(g_b.a1, a1, sizeof g_b.a1 - 1); strncpy(g_b.a2, a2, sizeof g_b.a2 - 1);
    bg_run(BG_BT, "Bluetooth", bt_cmd_fn, 0, puts_line);
}

/* ── an address from DHCP ────────────────────────────────────────────── */
extern int dhcp_request(void);
static int dhcp_fn(void *arg) { (void)arg; bg_say("Asking the network for an address..."); return dhcp_request(); }
int dhcp_job_start(void) { return bg_start(BG_NET, "Network address", dhcp_fn, 0); }
int dhcp_job_run(void)   { return bg_run(BG_NET, "Network address", dhcp_fn, 0, 0) == 1; }

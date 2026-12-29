/* wlan.c -- v0.9.18.7: which Wi-Fi driver answers the shell.
 *
 * Kyan: "its my friends card i want support for it" -- a Realtek 8821CU
 * USB stick in a desktop with no Wi-Fi of its own. Until now every caller
 * named mt7902_* directly, so a second card needed one place that chooses.
 *
 * The choice, in order:
 *   1. a driver that is already running keeps the job (never switch a
 *      connected card out from under the user);
 *   2. a Realtek adapter on USB, also in its "driver CD" mode, because it
 *      was plugged in on purpose and USB comes and goes;
 *   3. the MediaTek MT7902 on PCI, or the Qualcomm QCA9377 (v0.9.21.5,
 *      JSplashh's laptop);
 *   4. none of them: say so plainly.
 * The PCI answer is kept (cards do not appear on PCI later); the USB one
 * is asked every time, because a stick can be plugged in at any moment.
 */
#include <stdint.h>
#include "../include/wlan.h"
#include "../include/pci.h"
extern int vfs_exists(const char *name);

/* v0.9.20.2: a scan or a join in the background (include/bgjob.h) lets
   other tasks run while the card works, and a driver waits on one set
   of rings. So whoever makes the card do something has it to itself:
   another job waits, and a caller that cannot wait is told so. */
extern int  bg_lock(int l) __attribute__((weak));
extern void bg_unlock(int l) __attribute__((weak));
extern int  bg_lock_other(int l) __attribute__((weak));
#define BGL_WLAN 1                       /* include/bgjob.h */
static int take(wlan_line_fn line)
{
    if (!bg_lock || bg_lock(BGL_WLAN)) return 1;
    if (line) line("Wi-Fi is busy. Try again in a moment.");
    return 0;
}
static int give(int rc) { if (bg_unlock) bg_unlock(BGL_WLAN); return rc; }

typedef wlan_line_fn line_fn;

/* drivers/mt7902.c */
extern int  mt7902_probe(int do_reset, line_fn line);
extern int  mt7902_start(line_fn line);
extern int  mt7902_fetch(line_fn line);
extern int  mt7902_sizes(line_fn line);
extern int  mt7902_status(line_fn line);
extern int  mt7902_scan(line_fn line);
extern int  mt7902_join(const char *ssid, const char *pass, line_fn line);
extern int  mt7902_join_pmk(const char *ssid, const uint8_t pmk[32], line_fn line);
extern int  mt7902_net_security(const char *want, line_fn line);
extern int  mt7902_disconnect(line_fn line);
extern int  mt7902_service(uint16_t *reason);
extern int  mt7902_running(void);
extern int  mt7902_connected(void);
extern const char *mt7902_ssid(void);
extern int  mt7902_signal(void);
extern int  mt7902_link_fast(void);
extern int  mt7902_netdev(void);
extern int  mt7902_current_pmk(uint8_t out[32]);
extern int  mt7902_scan_count(void);
extern int  mt7902_scan_entry(int i, char name[33], int *rssi, int *locked, int *joinable);
extern void mt7902_set_fast(int on);
extern int  mt7902_fast(void);
extern void mt7902_set_rate_auto(int on);
extern int  mt7902_rate_auto(void);

/* drivers/rtw8821cu.c */
extern int  rtwu_present(void);
extern void rtwu_list_usb(line_fn line);
extern int  rtwu_probe(line_fn line);
extern int  rtwu_start(line_fn line);
extern int  rtwu_status(line_fn line);
extern int  rtwu_scan(line_fn line);
extern int  rtwu_join(const char *ssid, const char *pass, line_fn line);
extern int  rtwu_join_pmk(const char *ssid, const uint8_t pmk[32], line_fn line);
extern int  rtwu_net_security(const char *want, line_fn line);
extern int  rtwu_disconnect(line_fn line);
extern int  rtwu_service(uint16_t *reason);
extern int  rtwu_running(void);
extern int  rtwu_connected(void);
extern const char *rtwu_ssid(void);
extern int  rtwu_signal(void);
extern int  rtwu_netdev(void);
extern int  rtwu_current_pmk(uint8_t out[32]);
extern int  rtwu_scan_count(void);
extern int  rtwu_scan_entry(int i, char name[33], int *rssi, int *locked, int *joinable);
extern void rtwu_set_rate_auto(int on);
extern int  rtwu_rate_auto(void);

/* drivers/qca9377.c (v0.9.21.5) */
extern int  qca_present(void);
extern int  qca_probe(line_fn line);
extern int  qca_start(line_fn line);
extern int  qca_status(line_fn line);
extern int  qca_scan(line_fn line);
extern int  qca_join(const char *ssid, const char *pass, line_fn line);
extern int  qca_join_pmk(const char *ssid, const uint8_t pmk[32], line_fn line);
extern int  qca_net_security(const char *want, line_fn line);
extern int  qca_disconnect(line_fn line);
extern int  qca_service(uint16_t *reason);
extern int  qca_running(void);
extern int  qca_connected(void);
extern const char *qca_ssid(void);
extern int  qca_signal(void);
extern int  qca_netdev(void);
extern int  qca_current_pmk(uint8_t out[32]);
extern int  qca_scan_count(void);
extern int  qca_scan_entry(int i, char name[33], int *rssi, int *locked, int *joinable);
extern void qca_set_rate_auto(int on);
extern int  qca_rate_auto(void);

enum { W_NONE, W_MT, W_RTW, W_QCA };

static int g_mt_pci = -1;
static int mt_on_pci(void)
{
    if (g_mt_pci < 0) g_mt_pci = pci_find_id(0x14C3, 0x7902) != 0;
    return g_mt_pci;
}

static int which(void)
{
    if (mt7902_running()) return W_MT;
    if (rtwu_running()) return W_RTW;
    if (qca_running()) return W_QCA;
    if (rtwu_present()) return W_RTW;
    if (mt_on_pci()) return W_MT;
    if (qca_present()) return W_QCA;
    return W_NONE;
}

static void none(line_fn line)
{
    if (line) { line("No supported Wi-Fi card (HavenDOS knows MT7902, QCA9377 and Realtek RTL8821CU USB)."); rtwu_list_usb(line); }
}

int wlan_present(void) { return which() != W_NONE; }
int wlan_firmware_ready(void)
{
    switch (which()) {
    case W_RTW: case W_QCA: return 1;      /* built into the kernel */
    case W_MT:  return vfs_exists("/FIRMWARE/MT7902PA.BIN");
    default:    return 0;
    }
}
const char *wlan_card_name(void)
{
    switch (which()) {
    case W_RTW: return "Realtek RTL8821CU (USB)";
    case W_MT:  return "MediaTek MT7902";
    case W_QCA: return "Qualcomm Atheros QCA9377";
    default:    return "none";
    }
}

static int do_probe(int do_reset, line_fn line)
{
    int w = which();
    if (w == W_RTW) return rtwu_probe(line);
    if (w == W_MT) return mt7902_probe(do_reset, line);
    if (w == W_QCA) return qca_probe(line);
    mt7902_probe(do_reset, line);           /* each says its own "not found" line */
    qca_probe(line);
    rtwu_probe(line);
    return -1;
}
int wlan_probe(int do_reset, line_fn line)
{ return take(line) ? give(do_probe(do_reset, line)) : -1; }
static int do_start(line_fn line)
{
    switch (which()) {
    case W_RTW: return rtwu_start(line);
    case W_MT:  return mt7902_start(line);
    case W_QCA: return qca_start(line);
    default:    none(line); return -1;
    }
}
int wlan_start(line_fn line)
{ return take(line) ? give(do_start(line)) : -1; }
static int do_fetch(line_fn line)
{
    if (which() == W_RTW) {
        if (line) line("The Realtek adapter's firmware is built into HavenDOS: nothing to download. Next: wifi start");
        return 0;
    }
    if (which() == W_QCA) {
        if (line) line("The Qualcomm card's firmware is built into HavenDOS: nothing to download. Next: wifi start");
        return 0;
    }
    return mt7902_fetch(line);
}
int wlan_fetch(line_fn line)
{ return take(line) ? give(do_fetch(line)) : -1; }
static int do_sizes(line_fn line)
{
    if (which() == W_RTW) { if (line) line("wifi sizes is a MediaTek MT7902 check; the Realtek adapter has nothing to size."); return 0; }
    if (which() == W_QCA) { if (line) line("wifi sizes is a MediaTek MT7902 check; the Qualcomm card has nothing to size."); return 0; }
    return mt7902_sizes(line);
}
int wlan_sizes(line_fn line)
{ return take(line) ? give(do_sizes(line)) : -1; }
static int do_status(line_fn line)
{
    switch (which()) {
    case W_RTW: return rtwu_status(line);
    case W_MT:  return mt7902_status(line);
    case W_QCA: return qca_status(line);
    default:    return -1;
    }
}
int wlan_status(line_fn line)
{ return take(line) ? give(do_status(line)) : -1; }
static int do_scan(line_fn line)
{
    switch (which()) {
    case W_RTW: return rtwu_scan(line);
    case W_MT:  return mt7902_scan(line);
    case W_QCA: return qca_scan(line);
    default:    none(line); return -1;
    }
}
int wlan_scan(line_fn line)
{ return take(line) ? give(do_scan(line)) : -1; }
/* v0.9.19: only these channels (auto-join's first try); a full scan
   where the card cannot */
extern int mt7902_scan_quick(const uint8_t *ch, int n, line_fn line);
extern int mt7902_bss_channel(const char *ssid);
static int do_scan_quick(const uint8_t *ch, int n, line_fn line)
{
    switch (which()) {
    case W_RTW: return rtwu_scan(line);
    case W_MT:  return mt7902_scan_quick(ch, n, line);
    case W_QCA: return qca_scan(line);
    default:    none(line); return -1;
    }
}
int wlan_scan_quick(const uint8_t *ch, int n, line_fn line)
{ return take(line) ? give(do_scan_quick(ch, n, line)) : -1; }
int wlan_bss_channel(const char *ssid)
{
    return which() == W_MT ? mt7902_bss_channel(ssid) : 0;
}
static int do_join(const char *ssid, const char *pass, line_fn line)
{
    switch (which()) {
    case W_RTW: return rtwu_join(ssid, pass, line);
    case W_MT:  return mt7902_join(ssid, pass, line);
    case W_QCA: return qca_join(ssid, pass, line);
    default:    none(line); return -1;
    }
}
int wlan_join(const char *ssid, const char *pass, line_fn line)
{ return take(line) ? give(do_join(ssid, pass, line)) : -1; }
static int do_join_pmk(const char *ssid, const uint8_t pmk[32], line_fn line)
{
    switch (which()) {
    case W_RTW: return rtwu_join_pmk(ssid, pmk, line);
    case W_MT:  return mt7902_join_pmk(ssid, pmk, line);
    case W_QCA: return qca_join_pmk(ssid, pmk, line);
    default:    none(line); return -1;
    }
}
int wlan_join_pmk(const char *ssid, const uint8_t pmk[32], line_fn line)
{ return take(line) ? give(do_join_pmk(ssid, pmk, line)) : -1; }
static int do_net_security(const char *want, line_fn line)
{
    switch (which()) {
    case W_RTW: return rtwu_net_security(want, line);
    case W_MT:  return mt7902_net_security(want, line);
    case W_QCA: return qca_net_security(want, line);
    default:    none(line); return -1;
    }
}
int wlan_net_security(const char *want, line_fn line)
{ return take(line) ? give(do_net_security(want, line)) : -1; }
static int do_disconnect(line_fn line)
{
    switch (which()) {
    case W_RTW: return rtwu_disconnect(line);
    case W_MT:  return mt7902_disconnect(line);
    case W_QCA: return qca_disconnect(line);
    default:    return -1;
    }
}
int wlan_disconnect(line_fn line)
{ return take(line) ? give(do_disconnect(line)) : -1; }
int wlan_service(uint16_t *reason)
{
    if (bg_lock_other && bg_lock_other(BGL_WLAN)) return 0;      /* a job has the card */
    if (mt7902_connected()) return mt7902_service(reason);
    if (rtwu_connected()) return rtwu_service(reason);
    if (qca_connected()) return qca_service(reason);
    return 0;
}

int wlan_running(void)   { return mt7902_running() || rtwu_running() || qca_running(); }
int wlan_connected(void) { return mt7902_connected() || rtwu_connected() || qca_connected(); }
const char *wlan_ssid(void)
{
    if (mt7902_connected()) return mt7902_ssid();
    if (rtwu_connected()) return rtwu_ssid();
    if (qca_connected()) return qca_ssid();
    return "";
}
int wlan_signal(void)
{
    if (mt7902_connected()) return mt7902_signal();
    if (rtwu_connected()) return rtwu_signal();
    if (qca_connected()) return qca_signal();
    return 0;
}
int wlan_link_fast(void) { return mt7902_connected() && mt7902_link_fast(); }   /* the Realtek driver is 802.11g rates */
int wlan_netdev(void)
{
    int w = which();
    if (w == W_RTW) return rtwu_netdev();
    if (w == W_QCA) return qca_netdev();
    return mt7902_netdev();
}
int wlan_current_pmk(uint8_t out[32])
{
    if (mt7902_connected()) return mt7902_current_pmk(out);
    if (rtwu_connected()) return rtwu_current_pmk(out);
    if (qca_connected()) return qca_current_pmk(out);
    return 0;
}
int wlan_scan_count(void)
{
    int w = which();
    return w == W_RTW ? rtwu_scan_count() : w == W_QCA ? qca_scan_count() : mt7902_scan_count();
}
int wlan_scan_entry(int i, char name[33], int *rssi, int *locked, int *joinable)
{
    int w = which();
    if (w == W_RTW) return rtwu_scan_entry(i, name, rssi, locked, joinable);
    if (w == W_QCA) return qca_scan_entry(i, name, rssi, locked, joinable);
    return mt7902_scan_entry(i, name, rssi, locked, joinable);
}

/* preferences, kept by the drivers so a switch of card keeps them */
void wlan_set_fast(int on) { mt7902_set_fast(on); }
int  wlan_fast(void) { return mt7902_fast(); }
void wlan_set_rate_auto(int on) { mt7902_set_rate_auto(on); rtwu_set_rate_auto(on); qca_set_rate_auto(on); }
int  wlan_rate_auto(void) { int w = which(); return w == W_RTW ? rtwu_rate_auto() : w == W_QCA ? qca_rate_auto() : mt7902_rate_auto(); }

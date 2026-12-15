/* ================================================================
   shell/wifimgr.c -- v0.9.16 "Wi-Fi for everyone"

   Until 0.9.16 Wi-Fi was four commands typed after every boot
   (`wifi start`, `wifi scan`, `wifi join <name>`, the password), and
   when the router went away -- or changed its keys, which the HP showed
   on 13 Dec after ten minutes -- it stayed gone until the commands were
   typed again. Kyan: "the wifi setting page and auto reconnect".

   This is the part that needs no person:

     SAVED NETWORKS   every network joined with a password is remembered
                      (up to 8, the newest first) in .wifinets on the
                      install. What is kept is the PMK -- the key the
                      password turns into for that one network name --
                      never the password itself, and it is never printed
                      or logged. A live session keeps them in memory only.

     JOINING BY ITSELF  a kpoll client. A few seconds after boot, and
                      again whenever there is no connection, it starts the
                      card, scans and joins the strongest saved network it
                      hears. Not while another network already works
                      (tethering, a cable), not after a person said
                      `wifi disconnect` or switched Wi-Fi off, and not
                      while a person is using `wifi` or Settings' Wi-Fi
                      page. Failures back off: 5 s, 15 s, 30 s, 1, 2, 5 min.

     COMING BACK      while connected the same client lets the driver look
                      at its rings once a second (new keys from the router
                      are answered there) and asks whether the connection
                      was lost: thrown off by the router, its beacons
                      gone, nothing acknowledged, or nothing coming back.
                      Then it joins again, as above.

   What a person needs to know goes to the notification list; the rest to
   the log (`dmesg | grep wifi`). `wifi auto` prints the state.
   ================================================================ */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/klog.h"
#include "../include/kpoll.h"
#include "../include/net.h"
#include "../include/netdev.h"
#include "../include/pci.h"

extern void notif_push(const char *msg);
extern void net_dhcp_retry_reset(void);
extern int  vfs_read(const char *name, char *buf, uint32_t bufsz);
extern int  vfs_write(const char *name, const char *data, uint32_t size);
extern int  vfs_exists(const char *name);
extern int  vfs_using_disk(void);

extern int  mt7902_start(void (*line)(const char *s));
extern int  mt7902_scan(void (*line)(const char *s));
extern int  mt7902_join_pmk(const char *ssid, const uint8_t pmk[32], void (*line)(const char *s));
extern int  mt7902_running(void);
extern int  mt7902_connected(void);
extern const char *mt7902_ssid(void);
extern int  mt7902_netdev(void);
extern int  mt7902_current_pmk(uint8_t out[32]);
extern int  mt7902_scan_count(void);
extern int  mt7902_scan_entry(int i, char name[33], int *rssi, int *locked, int *joinable);
extern int  mt7902_service(uint16_t *reason);
extern int  mt7902_disconnect(void (*line)(const char *s));
extern void mt7902_set_fast(int on);
extern int  mt7902_fast(void);

#define WIFI_STORE  ".wifinets"
#define WM_MAX      8

typedef struct { char ssid[33]; uint8_t pmk[32]; } wnet_t;

static wnet_t   g_net[WM_MAX];
static int      g_nnet, g_loaded;
static int      g_auto = 1;          /* join saved networks by itself          */
static int      g_busy;              /* a person is using Wi-Fi: hands off     */
static int      g_off;               /* `wifi disconnect` / switched off       */
static int      g_present = -1;      /* the card is in this machine            */
static uint32_t g_next;              /* kpoll ticks: not before this           */
static int      g_fails, g_said_fail, g_was_active;
static uint32_t g_joins, g_lost_n;
static char     g_last[72] = "nothing yet";
static char     g_lost_ssid[33];

static void note(int lvl, const char *msg)
{
    int i = 0;
    while (msg[i] && i < (int)sizeof g_last - 1) { g_last[i] = msg[i]; i++; }
    g_last[i] = 0;
    klog(lvl, "wifi: %s", msg);
}
/* the driver's lines while nobody is watching: the last one is kept for
   `wifi auto`; the driver's own SAY() lines are in the log already */
static void quiet(const char *s)
{
    int i = 0;
    while (s[i] && i < (int)sizeof g_last - 1) { g_last[i] = s[i]; i++; }
    g_last[i] = 0;
}

/* ── the store ───────────────────────────────────────────────────────
   Text, one item a line:
       auto=1
       fast=1
       net=<ssid as hex>:<pmk as hex>
   Hex so that a network name with any characters in it reads back the
   same, and so the file is plainly not something to read for fun. */
static int hexv(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
static int unhex(const char *p, uint8_t *out, int max, char stop)
{
    int n = 0;
    while (*p && *p != stop && *p != '\n' && *p != '\r') {
        int a = hexv(p[0]), b = p[1] ? hexv(p[1]) : -1;
        if (a < 0 || b < 0 || n >= max) return -1;
        out[n++] = (uint8_t)(a << 4 | b);
        p += 2;
    }
    return n;
}
static char *puthex(char *o, const uint8_t *d, int n)
{
    for (int i = 0; i < n; i++) { *o++ = "0123456789abcdef"[d[i] >> 4]; *o++ = "0123456789abcdef"[d[i] & 15]; }
    return o;
}

static char g_text[WM_MAX * 140 + 64];

void wifimgr_load(void)
{
    if (g_loaded) return;
    g_loaded = 1;
    if (!vfs_using_disk() || !vfs_exists(WIFI_STORE)) return;
    int n = vfs_read(WIFI_STORE, g_text, sizeof g_text - 1);
    if (n <= 0) return;
    g_text[n] = 0;
    g_nnet = 0;
    for (char *l = g_text; *l; ) {
        char *e = l; while (*e && *e != '\n') e++;
        if (!strncmp(l, "auto=", 5)) g_auto = l[5] == '1';
        else if (!strncmp(l, "fast=", 5)) mt7902_set_fast(l[5] == '1');
        else if (!strncmp(l, "net=", 4) && g_nnet < WM_MAX) {
            wnet_t *w = &g_net[g_nnet];
            char *c = l + 4; while (c < e && *c != ':') c++;
            int sl = unhex(l + 4, (uint8_t *)w->ssid, 32, ':');
            if (sl > 0 && *c == ':' && unhex(c + 1, w->pmk, 32, '\n') == 32) { w->ssid[sl] = 0; g_nnet++; }
        }
        l = *e ? e + 1 : e;
    }
    memset(g_text, 0, sizeof g_text);
}

static void save(void)
{
    if (!vfs_using_disk()) return;                 /* a live session: memory only */
    char *o = g_text;
    memcpy(o, "auto=", 5); o += 5; *o++ = g_auto ? '1' : '0'; *o++ = '\n';
    memcpy(o, "fast=", 5); o += 5; *o++ = mt7902_fast() ? '1' : '0'; *o++ = '\n';
    for (int i = 0; i < g_nnet; i++) {
        memcpy(o, "net=", 4); o += 4;
        o = puthex(o, (const uint8_t *)g_net[i].ssid, (int)strlen(g_net[i].ssid));
        *o++ = ':';
        o = puthex(o, g_net[i].pmk, 32);
        *o++ = '\n';
    }
    if (vfs_write(WIFI_STORE, g_text, (uint32_t)(o - g_text)) < 0) note(KLOG_WARN, "the saved networks would not save");
    memset(g_text, 0, sizeof g_text);
}

int         wifimgr_count(void)     { wifimgr_load(); return g_nnet; }
const char *wifimgr_name(int i)     { wifimgr_load(); return i >= 0 && i < g_nnet ? g_net[i].ssid : ""; }
int wifimgr_find(const char *ssid)
{
    wifimgr_load();
    for (int i = 0; i < g_nnet; i++) if (!strcmp(g_net[i].ssid, ssid)) return i;
    return -1;
}
int wifimgr_auto(void)              { wifimgr_load(); return g_auto; }
void wifimgr_set_auto(int on)       { wifimgr_load(); g_auto = on ? 1 : 0; if (on) { g_off = 0; g_next = 0; g_fails = 0; } save(); }
void wifimgr_set_fast(int on)       { wifimgr_load(); mt7902_set_fast(on); save(); }
void wifimgr_busy(int on)           { g_busy = on; }
int  wifimgr_is_off(void)           { return g_off; }

/* after a join a person asked for: remember it, newest first */
void wifimgr_remember(void)
{
    uint8_t pmk[32];
    wifimgr_load();
    if (!mt7902_connected() || !mt7902_current_pmk(pmk)) return;   /* open networks: nothing to keep */
    const char *s = mt7902_ssid();
    int i = wifimgr_find(s);
    if (i < 0) i = g_nnet < WM_MAX ? g_nnet++ : WM_MAX - 1;
    for (; i > 0; i--) g_net[i] = g_net[i - 1];
    memset(&g_net[0], 0, sizeof g_net[0]);
    strncpy(g_net[0].ssid, s, 32);
    memcpy(g_net[0].pmk, pmk, 32);
    memset(pmk, 0, sizeof pmk);
    g_off = 0; g_fails = 0;
    save();
}

int wifimgr_forget(const char *ssid)
{
    int i = wifimgr_find(ssid);
    if (i < 0) return -1;
    for (; i < g_nnet - 1; i++) g_net[i] = g_net[i + 1];
    g_nnet--;
    memset(&g_net[g_nnet], 0, sizeof g_net[0]);
    save();
    return 0;
}

/* a person said off (`wifi disconnect`, the switch in Settings) */
/* v0.9.18: sleep (shell/powermgr.c). The network is left, but not
   switched off: on waking the saved network is joined again at once. */
static int g_slept;
void wifimgr_sleep(void)
{
    g_busy = 1;
    if (mt7902_connected()) { g_slept = 1; mt7902_disconnect(quiet); }
}
void wifimgr_wake(void)
{
    g_busy = 0;
    if (g_slept) { g_slept = 0; g_next = 0; g_fails = 0; g_said_fail = 0; }
}

int wifimgr_disconnect(void (*line)(const char *s))
{
    g_off = 1;
    return mt7902_disconnect(line);
}

/* Start the card if it is not, scan, and join the strongest saved
   network in range. 0 on a connection. */
int wifimgr_connect_saved(void (*line)(const char *s))
{
    wifimgr_load();
    if (!g_nnet) { line("No saved networks yet: join one with a password first."); return -1; }
    if (!mt7902_running() && mt7902_start(line) < 0) return -1;
    if (mt7902_scan(line) < 0) return -1;
    int n = mt7902_scan_count();
    for (int i = 0; i < n; i++) {                  /* strongest first */
        char name[33]; int joinable = 0;
        if (!mt7902_scan_entry(i, name, 0, 0, &joinable) || !joinable || !name[0]) continue;
        int k = wifimgr_find(name);
        if (k < 0) continue;
        if (mt7902_join_pmk(name, g_net[k].pmk, line) == 0) {
            g_off = 0;
            /* the newest-used first */
            if (k > 0) { wnet_t t = g_net[k]; for (; k > 0; k--) g_net[k] = g_net[k - 1]; g_net[0] = t; save(); }
            return 0;
        }
    }
    line("None of the saved networks could be joined.");
    return -1;
}

/* one saved network by name (Settings): start, find it, join it */
int wifimgr_join_saved(const char *ssid, void (*line)(const char *s))
{
    int k = wifimgr_find(ssid);
    if (k < 0) { line("That network is not saved."); return -1; }
    if (!mt7902_running() && mt7902_start(line) < 0) return -1;
    int seen = 0;
    for (int pass = 0; pass < 2 && !seen; pass++) {     /* the last scan, else a new one */
        if (pass && mt7902_scan(line) < 0) return -1;
        for (int i = 0; i < mt7902_scan_count(); i++) {
            char name[33];
            if (mt7902_scan_entry(i, name, 0, 0, 0) && !strcmp(name, ssid)) { seen = 1; break; }
        }
    }
    if (!seen) { line("That network is not in range."); return -1; }
    int r = mt7902_join_pmk(ssid, g_net[k].pmk, line);
    if (r == 0) g_off = 0;
    return r;
}

/* Another NIC already has the network (tethering, a cable): Wi-Fi waits */
static int other_network_up(void)
{
    int a = netdev_active();
    if (a < 0 || a == mt7902_netdev()) return 0;
    return netdev_link_up(a) && net_config_source() != NET_CFG_FALLBACK;
}

static const uint32_t BACKOFF[] = { 500, 1500, 3000, 6000, 12000, 30000 };   /* kpoll ticks: 5 s .. 5 min */

static void wifi_work(void)
{
    uint32_t now = kpoll_ticks();
    if (g_busy) return;
    if (g_present < 0) g_present = pci_find_id(0x14C3, 0x7902) != 0;
    if (!g_present) return;

    if (mt7902_connected()) {
        uint16_t why = 0;
        if (mt7902_service(&why)) {
            g_lost_n++;
            strncpy(g_lost_ssid, mt7902_ssid()[0] ? mt7902_ssid() : g_net[0].ssid, 32);
            note(KLOG_WARN, why == 0xffff ? "the router's beacons stopped" :
                            why == 0xfffe ? "the router stopped acknowledging" :
                            why == 0xfffd ? "nothing came back from the router" : "the router sent us away");
            notif_push("Wi-Fi connection lost: reconnecting");
            g_fails = 0; g_said_fail = 0;
            g_next = now + 200u;                   /* 2 s, then join again */
            g_was_active = 0;
            return;
        }
        /* Wi-Fi became the network again (a phone was unplugged): the
           address it holds may be the other NIC's */
        int act = netdev_active() == mt7902_netdev();
        if (act && !g_was_active && net_config_source() == NET_CFG_FALLBACK) net_dhcp_retry_reset();
        g_was_active = act;
        return;
    }
    g_was_active = 0;
    wifimgr_load();
    if (!g_auto || g_off || !g_nnet) return;
    if ((int32_t)(now - g_next) < 0) return;
    if (other_network_up()) { g_next = now + 1000u; return; }
    if (!vfs_exists("/FIRMWARE/MT7902PA.BIN")) { g_next = now + 6000u; return; }   /* `wifi firmware` has not run */

    note(KLOG_INFO, "joining a saved network by itself");
    if (wifimgr_connect_saved(quiet) == 0) {
        static char m[72];
        g_joins++; g_fails = 0; g_said_fail = 0;
        klog_snprintf(m, sizeof m, "Wi-Fi connected to %s", mt7902_ssid());
        notif_push(m);
        note(KLOG_OK, m);
        g_was_active = netdev_active() == mt7902_netdev();
        return;
    }
    if (!g_said_fail) { g_said_fail = 1; notif_push("Wi-Fi: no saved network answered; trying again"); }
    g_next = now + BACKOFF[g_fails < 5 ? g_fails : 5];
    if (g_fails < 5) g_fails++;
}

void wifimgr_register(void)
{
    g_next = kpoll_ticks() + 300u;                 /* 3 s: let the desktop come up first */
    kpoll_register("wifi", 1000, wifi_work);   /* kpoll-site-ok: saved networks and reconnecting, once at boot; wifimgr_busy keeps it off `wifi` and Settings */
}

/* `wifi auto` with no argument */
void wifimgr_describe(void (*line)(const char *s))
{
    static char b[96];
    wifimgr_load();
    klog_snprintf(b, sizeof b, "  joining saved networks by itself: %s%s", g_auto ? "on" : "off",
                  g_off ? " (paused: Wi-Fi was switched off; `wifi connect` resumes)" : "");
    line(b);
    klog_snprintf(b, sizeof b, "  saved networks: %d%s", g_nnet, vfs_using_disk() ? "" : " (live session: kept until shutdown)");
    line(b);
    for (int i = 0; i < g_nnet; i++) { klog_snprintf(b, sizeof b, "    %d. %s", i + 1, g_net[i].ssid); line(b); }
    klog_snprintf(b, sizeof b, "  joined by itself %u times, lost the connection %u times", g_joins, g_lost_n);
    line(b);
    klog_snprintf(b, sizeof b, "  last: %s", g_last);
    line(b);
}

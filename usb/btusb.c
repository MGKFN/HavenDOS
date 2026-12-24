/* usb/btusb.c -- v0.9.18: Bluetooth, step 1 of 4.

   The HP's MediaTek MT7902 card is Wi-Fi on PCIe (drivers/mt7902.c) and
   Bluetooth on USB: device 0E8D:1EDE behind the laptop's xHCI, a plain
   "Bluetooth HCI over USB" interface (class E0/01/01):

       commands   control transfers (class request 0) on endpoint 0
       events     the interrupt IN endpoint (0x81), a packet split across
                  as many USB transfers as it needs
       data       bulk 0x82 in, 0x02 out (ACL: step 2 onwards)

   Before it is a Bluetooth controller at all, the chip needs MediaTek's
   firmware (BT_RAM_CODE_MT7902_1_1_hdr.bin, linux-firmware), sent with
   MediaTek's own "WMT" commands -- HCI vendor command FC6F carrying a
   small header, answered not on the interrupt endpoint but by a vendor
   control IN request (C0/01, value 0x30) that is asked again every half
   millisecond until it has something. This is how Linux does it
   (drivers/bluetooth/btmtk.c, ISC licence, the MT7902 case of
   btmtk_usb_setup and btmtk_setup_firmware_79xx):

     1. read the chip id (0x70010200) and firmware version (0x80021004)
     2. for each section of the file: ask (WMT 01, flag 0, the section's
        52-byte descriptor); "undone" means send it, "done" means it is
        already there (a warm reboot from Windows), then the section in
        250-byte blocks flagged start/continue/end
     3. 100 ms, then endpoint reset option (0x74011890 = 0x00010001)
     4. WMT 06 "function on", parameter 1
     5. from here it is a standard controller: HCI Reset, Read BD_ADDR,
        Read Local Version

   STEPS
     1 (this)  `bt firmware`, `bt start`, `bt scan`: the card comes up and
               lists what is in range -- classic (inquiry, with names)
               and Bluetooth LE (advertising, with names)
     2         pairing (Secure Simple Pairing, LE Secure Connections) and
               keeping the keys
     3         mice and keyboards: HID over L2CAP, and HID over GATT
     4         headphones: A2DP, an SBC encoder, AVDTP streaming

   Nothing here runs in interrupt context. Until 0.9.20.2 every transfer
   was made from the command that asked for it; since then, once the
   radio is on, a kpoll client ("bt", bt_pump below) also reads what the
   controller sends by itself -- a mouse moving, a keyboard asking to
   reconnect -- and hands it to usb/bthost.c. It never waits, and while a
   command here is waiting for its answer (g_busy) it leaves the event
   endpoint to that command. */
#include <stdint.h>
#include "../include/bthost.h"
#include "../include/usb.h"
#include "../include/klog.h"
#include "../include/string.h"

extern void sleep_ms(uint32_t ms);
extern void udelay(uint32_t us);
extern uint32_t get_ticks(void);
extern void *kmalloc(uint32_t size);
extern void  kfree(void *p);

typedef void (*bt_line_fn)(const char *s);

#define BT_VID       0x0E8Du
#define BT_PID_7902  0x1EDEu

/* the firmware file's layout (btmtk.c) */
#define FW_HDR       32
#define FW_GD        64
#define FW_SEC       64
#define FW_SEC_COMMON 12
#define FW_SEC_SEND  52

#define WMT_PATCH    0x01
#define WMT_FUNC     0x06
#define WMT_ST_UNDONE   1
#define WMT_ST_PROGRESS 2
#define WMT_ST_DONE     3
#define WMT_ON_UNDONE   4
#define WMT_ON_DONE     5
#define WMT_ON_PROGRESS 6

#define BT_MAXDEV    32

typedef struct {
    uint8_t  addr[6];      /* as on the air: little-endian */
    uint8_t  le;           /* 1: seen advertising (LE), 0: inquiry */
    uint8_t  addr_type;    /* LE: 0 public, 1 random */
    uint32_t cod;          /* classic: class of device */
    uint16_t appearance;   /* LE: GAP appearance, 0 unknown */
    int8_t   rssi;
    char     name[40];
} bt_found_t;

static int        g_idx = -1;          /* device table index */
static uint32_t   g_gen;
static uint8_t    g_iep, g_bin, g_bout;
static uint16_t   g_imps = 16;
static int        g_up;                /* 1: firmware on, HCI reset done */
static uint32_t   g_chip, g_fwver;
static uint8_t    g_bdaddr[6];
static uint8_t    g_hci_ver;
static uint16_t   g_mfr;
static bt_found_t g_found[BT_MAXDEV];
static int        g_nfound;
static int        g_inquiry_done;
static char       g_say[160];
static uint16_t   g_bmps = 64;
/* v0.9.20.2: >0 while a command here is reading events itself (a
   counter: they nest, and the background thread's tasks can call in) */
static volatile int g_busy;

/* usb/bthost.c, the host above this driver. Weak, so the driver's own
   tests (tests/test_bt.c) build without it. */
extern void bthost_up(void)                         __attribute__((weak));
extern void bthost_down(void)                       __attribute__((weak));
extern void bthost_event(const uint8_t *e, int n)   __attribute__((weak));
extern void bthost_acl(const uint8_t *p, int n)     __attribute__((weak));
extern void bthost_tick(void)                       __attribute__((weak));
extern int  bthost_le_initiating(void)              __attribute__((weak));
static void cq_answered(const uint8_t *e, int n);

#define SAY(...) do { klog_snprintf(g_say, sizeof g_say, __VA_ARGS__); line(g_say); } while (0)

static void le16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

const char *bt_addr_str(const uint8_t *a)
{
    static char b[18];
    static const char hx[] = "0123456789ABCDEF";
    for (int i = 0; i < 6; i++) {
        b[i * 3] = hx[a[5 - i] >> 4]; b[i * 3 + 1] = hx[a[5 - i] & 15];
        b[i * 3 + 2] = i < 5 ? ':' : 0;
    }
    return b;
}

/* ── what a device is, from what it said about itself ─────────────── */
const char *bt_kind(uint32_t cod, uint16_t appearance)
{
    if (appearance) {
        uint16_t cat = (uint16_t)(appearance >> 6);
        if (appearance == 0x03C1) return "keyboard";
        if (appearance == 0x03C2) return "mouse";
        if (appearance == 0x03C4 || appearance == 0x03C3) return "game controller";
        if (cat == 0x0F) return "input device";
        if (cat == 0x25 || cat == 0x21 || appearance == 0x0941) return "headphones";
        if (cat == 0x01) return "phone";
        if (cat == 0x02) return "computer";
        if (cat == 0x03) return "watch";
    }
    if (cod) {
        uint32_t major = (cod >> 8) & 0x1F, minor = (cod >> 2) & 0x3F;
        if (major == 0x05) {
            uint32_t km = (minor >> 4) & 3;
            return km == 1 ? "keyboard" : km == 2 ? "mouse" : km == 3 ? "keyboard + mouse" : "input device";
        }
        if (major == 0x04) {
            if (minor == 0x01 || minor == 0x02) return "headset";
            if (minor == 0x06) return "headphones";
            if (minor == 0x05) return "speaker";
            return "audio";
        }
        if (major == 0x02) return "phone";
        if (major == 0x01) return "computer";
        if (major == 0x07) return "watch";
    }
    return "";
}

/* EIR and advertising data are the same shape: length, type, data. The
   name is type 09 (complete) or 08 (shortened); appearance is type 19. */
void bt_parse_ad(const uint8_t *p, int n, char *name, int namecap, uint16_t *appearance)
{
    int i = 0;
    while (i + 1 < n) {
        int len = p[i];
        if (len == 0 || i + 1 + len > n) break;
        uint8_t t = p[i + 1];
        const uint8_t *d = p + i + 2;
        int dl = len - 1;
        if ((t == 0x09 || (t == 0x08 && !name[0])) && namecap > 1) {
            int k = dl < namecap - 1 ? dl : namecap - 1;
            for (int j = 0; j < k; j++) name[j] = (d[j] >= 0x20 && d[j] < 0x7F) ? (char)d[j] : '?';
            name[k] = 0;
        }
        if (t == 0x19 && dl >= 2 && appearance) *appearance = rd16(d);
        i += 1 + len;
    }
}

static bt_found_t *found(const uint8_t *addr, int le)
{
    for (int i = 0; i < g_nfound; i++)
        if (!memcmp(g_found[i].addr, addr, 6)) return &g_found[i];
    if (g_nfound >= BT_MAXDEV) return 0;
    bt_found_t *f = &g_found[g_nfound++];
    memset(f, 0, sizeof *f);
    memcpy(f->addr, addr, 6);
    f->le = (uint8_t)le;
    f->rssi = -127;
    return f;
}

/* One complete HCI event: [code, length, parameters...]. Results of a
   scan go into the table; the caller looks at command answers itself. */
static void bt_event_(const uint8_t *e, int n);
void bt_event(const uint8_t *e, int n)
{
    if (n < 2) return;
    bt_event_(e, n);
    if (bthost_event) bthost_event(e, n);
    cq_answered(e, n);
}
static void bt_event_(const uint8_t *e, int n)
{
    uint8_t code = e[0];
    const uint8_t *p = e + 2;
    int pl = e[1];
    if (pl > n - 2) pl = n - 2;
    if (code == 0x01) { g_inquiry_done = 1; return; }               /* Inquiry Complete */
    if ((code == 0x02 || code == 0x22) && pl >= 1) {                  /* Inquiry Result (with RSSI) */
        /* 14 bytes each: address, page scan fields, class of device at
           9 (or at 8 in the RSSI form, which drops a reserved byte),
           clock offset, and the RSSI last */
        int num = p[0], c = code == 0x02 ? 9 : 8;
        for (int i = 0; i < num && 1 + (i + 1) * 14 <= pl; i++) {
            const uint8_t *r = p + 1 + i * 14;
            bt_found_t *f = found(r, 0);
            if (!f) return;
            f->cod = (uint32_t)r[c] | ((uint32_t)r[c + 1] << 8) | ((uint32_t)r[c + 2] << 16);
            if (code == 0x22) f->rssi = (int8_t)r[13];
        }
        return;
    }
    if (code == 0x2F && pl >= 15) {                                    /* Extended Inquiry Result */
        bt_found_t *f = found(p + 1, 0);
        if (!f) return;
        f->cod = (uint32_t)p[9] | ((uint32_t)p[10] << 8) | ((uint32_t)p[11] << 16);
        f->rssi = (int8_t)p[14];
        if (pl > 15) bt_parse_ad(p + 15, pl - 15, f->name, sizeof f->name, &f->appearance);
        return;
    }
    if (code == 0x07 && pl >= 7 && p[0] == 0) {                        /* Remote Name Request Complete */
        bt_found_t *f = found(p + 1, 0);
        if (!f) return;
        int k = 0;
        while (k < (int)sizeof f->name - 1 && 7 + k < pl && p[7 + k]) {
            uint8_t c = p[7 + k];
            f->name[k++] = (c >= 0x20 && c < 0x7F) ? (char)c : '?';
        }
        f->name[k] = 0;
        return;
    }
    if (code == 0x3E && pl >= 2 && p[0] == 0x02) {                     /* LE Advertising Report */
        int num = p[1], o = 2;
        for (int i = 0; i < num && o + 9 <= pl; i++) {
            /* event type, address type, address, data length, data, RSSI */
            uint8_t atype = p[o + 1];
            const uint8_t *addr = p + o + 2;
            int dl = p[o + 8];
            if (o + 9 + dl + 1 > pl) break;
            bt_found_t *f = found(addr, 1);
            if (!f) return;
            f->addr_type = atype;
            char nm[40]; nm[0] = 0;
            uint16_t ap = 0;
            bt_parse_ad(p + o + 9, dl, nm, sizeof nm, &ap);
            if (nm[0]) memcpy(f->name, nm, sizeof f->name);
            if (ap) f->appearance = ap;
            f->rssi = (int8_t)p[o + 9 + dl];
            o += 9 + dl + 1;
        }
        return;
    }
}

int bt_found_count(void) { return g_nfound; }
const uint8_t *bt_found_at_addr(int i) { return (i >= 0 && i < g_nfound) ? g_found[i].addr : 0; }
const bt_found_t *bt_found_at(int i) { return (i >= 0 && i < g_nfound) ? &g_found[i] : 0; }
void bt_found_clear(void) { g_nfound = 0; }

/* ── the device ─────────────────────────────────────────────────────── */
static const usb_dev_t *dev(void)
{
    const usb_dev_t *d = g_idx >= 0 ? usb_device(g_idx) : 0;
    if (!d || !d->valid || d->gen != g_gen) return 0;
    return d;
}

static int is_bt(const usb_dev_t *d)
{
    if (!d || !d->valid) return 0;
    if (d->vendor == BT_VID && d->product == BT_PID_7902) return 1;
    return 0;
}

static int find_card(void)
{
    if (dev()) return 1;
    g_idx = -1; g_up = 0;
    for (int i = 0; i < usb_device_count(); i++) {
        const usb_dev_t *d = usb_device(i);
        if (!is_bt(d)) continue;
        usb_dev_t *w = (usb_dev_t *)d;
        if (usb_claim_interface(w, d->cfgidx, 0, 0) < 0) {
            klog(KLOG_WARN, "bt: %4x:%4x would not give up its HCI interface", d->vendor, d->product);
            continue;
        }
        const usb_ep_t *ie = usb_find_ep_if(d, 0, USB_EP_INTR, 1);
        const usb_ep_t *bi = usb_find_ep_if(d, 0, USB_EP_BULK, 1);
        const usb_ep_t *bo = usb_find_ep_if(d, 0, USB_EP_BULK, 0);
        if (!ie) { klog(KLOG_WARN, "bt: no event endpoint"); continue; }
        g_iep = ie->addr; g_imps = ie->mps ? ie->mps : 16;
        g_bin = bi ? bi->addr : 0; g_bout = bo ? bo->addr : 0;
        g_bmps = bi && bi->mps ? bi->mps : 64;
        g_idx = i; g_gen = d->gen;
        klog(KLOG_INFO, "bt: MediaTek Bluetooth %4x:%4x, events on %2x, data %2x/%2x",
             d->vendor, d->product, g_iep, g_bin, g_bout);
        return 1;
    }
    return 0;
}

/* vendor register access (btmtk_usb_reg_read / uhw_reg_*) */
static int reg_read(uint32_t reg, uint32_t *v)
{
    uint8_t b[4];
    int r = usb_control(dev(), 0xC0, 0x63, (uint16_t)(reg >> 16), (uint16_t)reg, b, 4);
    if (r < 4) return -1;
    *v = rd32(b);
    return 0;
}
static int uhw_write(uint32_t reg, uint32_t v)
{
    uint8_t b[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) };
    return usb_control(dev(), 0x5E, 0x02, (uint16_t)(reg >> 16), (uint16_t)reg, b, 4) < 0 ? -1 : 0;
}

/* ── events: the interrupt endpoint, reassembled ───────────────────── */
static uint8_t g_ev[260];
static int     g_evn;

/* One whole event into `out` (>0 its length), 0 if none came in `ms`. */
static int ev_read(uint8_t *out, int cap, uint32_t ms)
{
    uint32_t waited = 0;
    for (;;) {
        if (g_evn >= 2 && g_evn >= 2 + g_ev[1]) {
            int n = 2 + g_ev[1];
            if (n > cap) n = cap;
            memcpy(out, g_ev, (uint32_t)n);
            int rest = g_evn - (2 + g_ev[1]);
            if (rest > 0) memmove(g_ev, g_ev + 2 + g_ev[1], (uint32_t)rest);
            g_evn = rest;
            return n;
        }
        uint8_t chunk[64];
        int want = g_imps < (int)sizeof chunk ? g_imps : (int)sizeof chunk;
        int r = usb_intr_poll(dev(), g_iep, 1, chunk, want, g_imps);
        if (r > 0) {
            if (g_evn + r > (int)sizeof g_ev) g_evn = 0;   /* lost the thread: start again */
            memcpy(g_ev + g_evn, chunk, (uint32_t)r);
            g_evn += r;
            continue;
        }
        if (r < 0 && r != USB_ETIMEOUT) return r;
        if (waited >= ms) return 0;
        sleep_ms(1);
        waited++;
    }
}

static int hci_send(uint16_t op, const uint8_t *par, int plen)
{
    uint8_t b[3 + 255];
    if (plen > 255) return -1;
    le16(b, op); b[2] = (uint8_t)plen;
    if (plen) memcpy(b + 3, par, (uint32_t)plen);
    int r = usb_control(dev(), USB_TYPE_CLASS, 0, 0, 0, b, (uint16_t)(3 + plen));
    return r < 0 ? r : 0;
}

/* Send a command and wait for its Command Complete (the return
   parameters, status first, into `ret`) or Command Status. Any other
   event that arrives meanwhile is handled as usual. Returns the status
   byte (0 good), or -1 for no answer. */
static int hci_cmd_(uint16_t op, const uint8_t *par, int plen, uint8_t *ret, int retcap, uint32_t ms);
static int hci_cmd(uint16_t op, const uint8_t *par, int plen, uint8_t *ret, int retcap, uint32_t ms)
{
    g_busy++;
    int r = hci_cmd_(op, par, plen, ret, retcap, ms);
    g_busy--;
    return r;
}
static int hci_cmd_(uint16_t op, const uint8_t *par, int plen, uint8_t *ret, int retcap, uint32_t ms)
{
    if (hci_send(op, par, plen) < 0) return -1;
    uint8_t e[260];
    uint32_t t0 = get_ticks();
    for (;;) {
        int n = ev_read(e, sizeof e, 50);
        if (n > 0) {
            if (e[0] == 0x0E && n >= 6 && rd16(e + 3) == op) {
                if (ret) { int k = n - 5 < retcap ? n - 5 : retcap; memcpy(ret, e + 5, (uint32_t)k); }
                return e[5];
            }
            if (e[0] == 0x0F && n >= 6 && rd16(e + 4) == op) return e[2];
            bt_event(e, n);
            continue;
        }
        if (n < 0) return -1;
        if ((get_ticks() - t0) * 10u >= ms) return -1;
    }
}

/* ── WMT: MediaTek's commands, answered on the control pipe ─────────── */
/* v0.9.18.1: the HP's card answered ONE BEHIND -- every `bt start`
   read the answer to the previous question (wrong op, or "already in
   the card" for a section it was never asked about). Something was
   already waiting on the control pipe before the first command, most
   likely an event the chip sends by itself when it powers up. So:
   anything waiting is read and dropped before a command goes out, and
   an answer for another op is logged and skipped, not taken. */
/* v0.9.18.6: on the HP the card answers this read with 64 zero bytes
   when it has nothing to say -- not a stall, not a short read. 0.9.18.5
   took those for answers: 47 "dropped" zero reads and then a zero
   "answer" for FUNC_CTRL. Only a WMT event (0xE4) counts. */
static uint32_t g_wmt_empty;
static int wmt_read(uint8_t *e, int cap)
{
    int n = usb_control(dev(), 0xC0, 0x01, 0x30, 0, e, (uint16_t)cap);
    if (n > 0 && e[0] != 0xE4) { g_wmt_empty++; return 0; }
    return n;
}
static void wmt_log(const char *what, const uint8_t *e, int n)
{
    klog(KLOG_INFO, "bt: wmt %s: %d bytes %2x %2x %2x %2x %2x %2x %2x %2x %2x", what, n,
         n > 0 ? e[0] : 0, n > 1 ? e[1] : 0, n > 2 ? e[2] : 0, n > 3 ? e[3] : 0, n > 4 ? e[4] : 0,
         n > 5 ? e[5] : 0, n > 6 ? e[6] : 0, n > 7 ? e[7] : 0, n > 8 ? e[8] : 0);
}
static uint32_t g_wmt_stale;
static void wmt_drain(void)
{
    uint8_t e[64];
    for (int i = 0; i < 16; i++) {
        int n = wmt_read(e, sizeof e);
        if (n <= 0) break;
        g_wmt_stale++;
        wmt_log("dropped (nobody asked)", e, n);
    }
}

static int wmt(uint8_t op, uint8_t flag, const uint8_t *data, int dlen, int *status)
{
    uint8_t c[5 + 250];
    if (dlen > 250) return -1;
    wmt_drain();
    c[0] = 1; c[1] = op; le16(c + 2, (uint16_t)(dlen + 1)); c[4] = flag;
    if (dlen) memcpy(c + 5, data, (uint32_t)dlen);
    if (hci_send(0xFC6F, c, 5 + dlen) < 0) return -2;
    uint8_t e[64];
    int n = 0;
    for (int tries = 0; tries < 6000; tries++) {          /* ~3 s at 0.5 ms */
        n = wmt_read(e, sizeof e);
        if (n >= 4 && e[0] == 0xE4 && e[3] != op) {       /* someone else's answer */
            g_wmt_stale++;
            wmt_log("skipped (another op)", e, n);
            n = 0;
        }
        if (n > 0) break;
        if (n < 0 && n != USB_ETIMEOUT && n != USB_ESTALL) return -3;
        udelay(500);
    }
    if (n <= 0) { klog(KLOG_WARN, "bt: wmt op %2x flag %2x: no answer", op, flag); return -4; }
    if (op != WMT_PATCH || flag == 0) wmt_log("answer", e, n);
    if (n < 7) return -4;
    /* [E4, len] [dir, op, dlen(2), flag] [status (2, big-endian)] */
    if (e[3] != op) return -5;
    int st = 0;
    if (op == WMT_PATCH) st = e[6] == 2 ? WMT_ST_DONE : e[6] == 1 ? WMT_ST_PROGRESS : WMT_ST_UNDONE;
    else if (op == WMT_FUNC) {
        if (n < 9) st = e[6] ? WMT_ON_UNDONE : WMT_ON_DONE;
        else {
            uint16_t s = (uint16_t)((e[7] << 8) | e[8]);
            st = s == 0x404 ? WMT_ON_DONE : s == 0x420 ? WMT_ON_PROGRESS : WMT_ON_UNDONE;
        }
    }
    if (status) *status = st;
    /* the interrupt endpoint may carry an echo of the vendor command:
       drop whatever is there before the next one */
    { uint8_t x[260]; while (ev_read(x, sizeof x, 0) > 0) ; }
    return 0;
}

/* Check the firmware file is the shape btmtk.c expects. Returns the
   number of sections, or -1. */
int bt_fw_sections(const uint8_t *fw, uint32_t len)
{
    if (len < FW_HDR + FW_GD) return -1;
    uint32_t n = rd32(fw + FW_HDR + 12);
    if (n == 0 || n > 64) return -1;
    if (len < FW_HDR + FW_GD + FW_SEC * n) return -1;
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t *s = fw + FW_HDR + FW_GD + FW_SEC * i;
        uint32_t off = rd32(s + 4), dl = rd32(s + 16);
        if (dl && (off > len || dl > len - off)) return -1;
    }
    return (int)n;
}

static int fw_download(const uint8_t *fw, uint32_t len, bt_line_fn line)
{
    int ns = bt_fw_sections(fw, len);
    if (ns < 0) { line("The Bluetooth firmware file is not in MediaTek's format."); return -1; }
    char built[17];
    for (int i = 0; i < 16; i++) built[i] = (fw[i] >= 0x20 && fw[i] < 0x7F) ? (char)fw[i] : ' ';
    built[16] = 0;
    SAY("Firmware: %d section(s), built %s", ns, built);
    for (int i = 0; i < ns; i++) {
        const uint8_t *s = fw + FW_HDR + FW_GD + FW_SEC * i;
        uint32_t off = rd32(s + 4), dl = rd32(s + 16);
        if (!dl) continue;
        int st = 0, retry = 20;
        uint8_t q[1 + FW_SEC_SEND];
        q[0] = 0;
        memcpy(q + 1, s + FW_SEC_COMMON, FW_SEC_SEND);
        while (retry > 0) {
            int r = wmt(WMT_PATCH, 0, q, sizeof q, &st);
            if (r < 0) { SAY("Section %d: the card did not answer (%d). `dmesg | grep bt` has its answers.", i + 1, r); return -1; }
            if (st == WMT_ST_UNDONE) break;
            if (st == WMT_ST_DONE) break;
            sleep_ms(100); retry--;
        }
        if (!retry) { SAY("Section %d: the card stayed busy.", i + 1); return -1; }
        if (st == WMT_ST_DONE) { SAY("Section %d: already in the card.", i + 1); continue; }
        const uint8_t *p = fw + off;
        uint32_t left = dl;
        int first = 1;
        while (left) {
            int n = left > 250 ? 250 : (int)left;
            uint8_t flag = first ? 1 : (left - (uint32_t)n == 0 ? 3 : 2);
            first = 0;
            int r = wmt(WMT_PATCH, flag, p, n, &st);
            if (r < 0 || st == WMT_ST_PROGRESS) {
                SAY("Section %d: a block was refused (%d) with %u bytes to go.", i + 1, r, left);
                return -1;
            }
            p += n; left -= (uint32_t)n;
        }
        SAY("Section %d: %u bytes sent.", i + 1, dl);
    }
    sleep_ms(110);
    return 0;
}

int bt_present(void) { return find_card(); }
int bt_up(void) { return g_up && dev() != 0; }
const uint8_t *bt_local_addr(void) { return g_bdaddr; }

/* ── v0.9.20.2: the host's way out, and the pump ────────────────────
   usb/bthost.c never waits for an answer: a command it sends goes in
   this queue and out when the controller has room (one at a time, the
   next when the last one's Command Complete or Command Status came, or
   after 2 s without either); an ACL packet goes straight out. */
#define CQ 16
static struct { uint16_t op; uint8_t n; uint8_t p[32]; } g_cq[CQ];
static int      g_cqh, g_cqt;
static uint16_t g_cq_wait;
static uint32_t g_cq_t0;

int bt_hci_queue(uint16_t op, const uint8_t *par, int plen)
{
    if (plen < 0 || plen > (int)sizeof g_cq[0].p) return -1;
    if ((g_cqt + 1) % CQ == g_cqh) { klog(KLOG_WARN, "bt: command queue full, %4x dropped", op); return -1; }
    g_cq[g_cqt].op = op; g_cq[g_cqt].n = (uint8_t)plen;
    if (plen) memcpy(g_cq[g_cqt].p, par, (uint32_t)plen);
    g_cqt = (g_cqt + 1) % CQ;
    return 0;
}
static void cq_answered(const uint8_t *e, int n)
{
    if (!g_cq_wait) return;
    if ((e[0] == 0x0E && n >= 5 && rd16(e + 3) == g_cq_wait) ||
        (e[0] == 0x0F && n >= 6 && rd16(e + 4) == g_cq_wait)) g_cq_wait = 0;
}
static void cq_kick(void)
{
    if (g_busy || g_cqh == g_cqt) return;
    if (g_cq_wait && (get_ticks() - g_cq_t0) < 200u) return;
    if (g_cq_wait) klog(KLOG_WARN, "bt: no answer to %4x: going on", g_cq_wait);
    g_cq_wait = 0;
    uint16_t op = g_cq[g_cqh].op;
    int r = hci_send(op, g_cq[g_cqh].p, g_cq[g_cqh].n);
    g_cqh = (g_cqh + 1) % CQ;
    if (r < 0) { klog(KLOG_WARN, "bt: command %4x not sent (%d)", op, r); return; }
    g_cq_wait = op; g_cq_t0 = get_ticks();
}

int bt_acl_send(const uint8_t *p, int n)
{
    const usb_dev_t *d = dev();
    if (!d || !g_bout || !g_up) return -1;
    int r = usb_bulk(d, g_bout, 0, (void *)p, n, 64);
    return r < 0 ? r : 0;
}

/* ACL comes in on bulk IN, a packet over one or more transfers:
   reassembled here by the ACL header's length */
static uint8_t g_acl[1100];
static int     g_acln;
static void acl_in(const uint8_t *b, int n)
{
    if (g_acln + n > (int)sizeof g_acl) g_acln = 0;
    memcpy(g_acl + g_acln, b, (uint32_t)n);
    g_acln += n;
    while (g_acln >= 4) {
        int len = 4 + rd16(g_acl + 2);
        if (len > (int)sizeof g_acl) { g_acln = 0; return; }
        if (g_acln < len) return;
        if (bthost_acl) bthost_acl(g_acl, len);
        memmove(g_acl, g_acl + len, (uint32_t)(g_acln - len));
        g_acln -= len;
    }
}

static uint32_t g_pumps;
void bt_pump(void)
{
    if (!g_up) return;
    if (!dev()) {                                   /* the card went away (or was reset) */
        g_up = 0;
        if (bthost_down) bthost_down();
        return;
    }
    g_pumps++;
    /* data first: mouse and keyboard reports. Bulk IN is never read by a
       command here, so it is drained even while one is waiting. */
    if (g_bin) for (int k = 0; k < 8; k++) {
        uint8_t b[512];
        int r = usb_bulk_poll(dev(), g_bin, 1, b, sizeof b, g_bmps);
        if (r <= 0) break;
        acl_in(b, r);
    }
    if (!g_busy) for (int k = 0; k < 8; k++) {
        uint8_t e[260];
        int n = ev_read(e, sizeof e, 0);
        if (n <= 0) break;
        bt_event(e, n);
    }
    cq_kick();
    if (bthost_tick) bthost_tick();
}

#ifndef BT_HOST_TEST
#include "../include/kpoll.h"
static void bt_kpoll_on(void)
{
    static int on;
    if (on) return;
    if (kpoll_register("bt", 5, bt_pump) >= 0) on = 1;   /* kpoll-site-ok: once, when Bluetooth first comes on */
}
#else
static void bt_kpoll_on(void) { }
#endif
/* v0.9.20: is the card on the bus? For the taskbar, many times a second:
   looks only, claims nothing. */
int bt_seen(void)
{
    if (dev()) return 1;
    for (int i = 0; i < usb_device_count(); i++) if (is_bt(usb_device(i))) return 1;
    return 0;
}

/* Firmware in hand (from /FIRMWARE): bring the controller up. */
static int bt_start_with_(const uint8_t *fw, uint32_t len, bt_line_fn line);
static void bt_kpoll_on(void);
int bt_start_with(const uint8_t *fw, uint32_t len, bt_line_fn line)
{
    g_busy++;
    if (g_up && bthost_down) bthost_down();
    g_cqh = g_cqt = 0; g_cq_wait = 0; g_acln = 0;
    int r = bt_start_with_(fw, len, line);
    g_busy--;
    if (r == 0) {
        if (bthost_up) bthost_up();     /* queues its set-up commands: page scan, pairing mode */
        bt_kpoll_on();
    }
    return r;
}
static int bt_start_with_(const uint8_t *fw, uint32_t len, bt_line_fn line)
{
    if (!find_card()) { line("No MediaTek Bluetooth (0E8D:1EDE) on USB."); return -1; }
    g_up = 0; g_evn = 0;
    if (reg_read(0x70010200, &g_chip) < 0) { line("The card did not say what chip it is."); return -1; }
    reg_read(0x80021004, &g_fwver);
    SAY("Chip %4x, ROM version %x.", g_chip & 0xFFFF, g_fwver);
    if ((g_chip & 0xFFFF) != 0x7902) SAY("(Not a 7902: trying anyway.)");
    if (fw_download(fw, len, line) < 0) return -1;
    if (uhw_write(0x74011890, 0x00010001) < 0) { line("The endpoint reset was refused."); return -1; }
    int st = 0;
    uint8_t one = 1;
    int fr = wmt(WMT_FUNC, 0, &one, 1, &st);
    if (fr < 0) { SAY("The card did not answer \"Bluetooth on\" (%d). `dmesg | grep bt` has its answers.", fr); return -1; }
    /* v0.9.18.12: Linux (btmtk_usb_setup, 79xx) sends this with no status
       to check -- the 7902 answers it with a status that is not 0x404 and
       turns Bluetooth on all the same (Kyan's HP, 21 Dec: "not done", then
       HCI came up fine). So the answer goes to the log, not the screen. */
    klog(KLOG_INFO, "bt: FUNC_CTRL on: status %d (4 undone, 5 done, 6 in progress)", st);
    line("Bluetooth switched on.");
    if (st == WMT_ON_PROGRESS) sleep_ms(200);
    line("Firmware running. Resetting the controller ...");
    sleep_ms(50);
    uint8_t r[64];
    if (hci_cmd(0x0C03, 0, 0, r, sizeof r, 3000) != 0) { line("HCI Reset got no answer."); return -1; }
    if (hci_cmd(0x1009, 0, 0, r, sizeof r, 1000) == 0) memcpy(g_bdaddr, r + 1, 6);
    if (hci_cmd(0x1001, 0, 0, r, sizeof r, 1000) == 0) { g_hci_ver = r[1]; g_mfr = rd16(r + 5); }
    /* what to be told about: everything Linux asks for, LE included */
    static const uint8_t mask[8] = { 0xFF, 0xFF, 0xFB, 0xFF, 0x07, 0xF8, 0xBF, 0x3D };
    hci_cmd(0x0C01, mask, 8, r, sizeof r, 1000);
    static const uint8_t lemask[8] = { 0x1F, 0, 0, 0, 0, 0, 0, 0 };
    hci_cmd(0x2001, lemask, 8, r, sizeof r, 1000);
    uint8_t mode = 2;                                   /* inquiry results with RSSI and EIR */
    hci_cmd(0x0C45, &mode, 1, r, sizeof r, 1000);
    uint8_t nm[248]; memset(nm, 0, sizeof nm); memcpy(nm, "HavenDOS", 8);
    hci_cmd(0x0C13, nm, sizeof nm, r, sizeof r, 1000);   /* local name */
    uint8_t cod[3] = { 0x0C, 0x01, 0x1C };              /* computer, laptop */
    hci_cmd(0x0C24, cod, 3, r, sizeof r, 1000);
    g_up = 1;
    SAY("Bluetooth is on: address %s, Bluetooth %s.", bt_addr_str(g_bdaddr),
        g_hci_ver >= 13 ? "5.4" : g_hci_ver == 12 ? "5.3" : g_hci_ver == 11 ? "5.2" :
        g_hci_ver == 10 ? "5.1" : g_hci_ver == 9 ? "5.0" : g_hci_ver == 8 ? "4.2" : "4.x or older");
    klog(KLOG_OK, "bt: up, %s, HCI version %u, manufacturer %u", bt_addr_str(g_bdaddr), g_hci_ver, g_mfr);
    return 0;
}

/* Classic inquiry and an LE scan together for `secs` seconds, then the
   names of the classic devices that did not send one. */
static int bt_scan_(int secs, bt_line_fn line);
int bt_scan(int secs, bt_line_fn line)
{
    g_busy++;
    int r = bt_scan_(secs, line);
    g_busy--;
    return r;
}
static int bt_scan_(int secs, bt_line_fn line)
{
    if (!bt_up()) { line("Bluetooth is not on: `bt start` first."); return -1; }
    uint8_t r[64];
    g_nfound = 0; g_inquiry_done = 0;
    /* v0.9.20.2: the controller may be listening for paired LE devices
       (LE Create Connection with its accept list): stopped for the scan,
       usb/bthost.c starts it again when the cancel's answer comes */
    if (bthost_le_initiating && bthost_le_initiating()) hci_cmd(0x200E, 0, 0, r, sizeof r, 1000);
    uint8_t sp[7] = { 0x01, 0x60, 0x00, 0x30, 0x00, 0x00, 0x00 };   /* active, 60 ms / 30 ms */
    hci_cmd(0x200B, sp, 7, r, sizeof r, 1000);
    uint8_t on[2] = { 1, 0 };                    /* every report: the RSSI and names change */
    int le = hci_cmd(0x200C, on, 2, r, sizeof r, 1000) == 0;
    uint8_t len = (uint8_t)((secs * 100 + 127) / 128);         /* units of 1.28 s */
    if (len < 1) len = 1;
    if (len > 0x30) len = 0x30;
    uint8_t iq[5] = { 0x33, 0x8B, 0x9E, len, 0 };
    int cl = hci_cmd(0x0401, iq, 5, r, sizeof r, 2000) == 0;
    if (!cl && !le) { line("The controller refused to scan."); return -1; }
    SAY("Scanning for %d s (classic%s) ...", secs, le ? " and LE" : " only");
    uint32_t t0 = get_ticks();
    uint8_t e[260];
    while ((get_ticks() - t0) < (uint32_t)secs * 100u + 300u) {
        int n = ev_read(e, sizeof e, 50);
        if (n > 0) bt_event(e, n);
        if (cl && g_inquiry_done && (get_ticks() - t0) >= (uint32_t)secs * 100u) break;
    }
    if (le) { uint8_t off[2] = { 0, 0 }; hci_cmd(0x200C, off, 2, r, sizeof r, 1000); }
    if (cl && !g_inquiry_done) hci_cmd(0x0402, 0, 0, r, sizeof r, 1000);   /* Inquiry Cancel */
    /* names: Remote Name Request, one at a time, a few seconds each */
    int asked = 0;
    for (int i = 0; i < g_nfound && asked < 6; i++) {
        bt_found_t *f = &g_found[i];
        if (f->le || f->name[0]) continue;
        uint8_t rn[10];
        memcpy(rn, f->addr, 6); rn[6] = 0x02; rn[7] = 0; rn[8] = 0; rn[9] = 0;
        if (hci_cmd(0x0419, rn, 10, r, sizeof r, 1000) != 0) continue;
        asked++;
        uint32_t t1 = get_ticks();
        while ((get_ticks() - t1) < 600u) {
            int n = ev_read(e, sizeof e, 50);
            if (n <= 0) continue;
            bt_event(e, n);
            if (e[0] == 0x07) break;
        }
    }
    return g_nfound;
}

void bt_list(bt_line_fn line)
{
    if (!g_nfound) { line("Nothing found. Is the device in pairing mode, and close by?"); return; }
    for (int i = 0; i < g_nfound; i++) {
        const bt_found_t *f = &g_found[i];
        const char *k = bt_kind(f->cod, f->appearance);
        char kind[18];
        int j = 0;
        for (const char *q = k[0] ? k : "-"; *q && j < 16; q++) kind[j++] = *q;
        while (j < 16) kind[j++] = ' ';
        kind[16] = 0;
        SAY("%s%d  %s  %s  %d dBm  %s %s", i + 1 < 10 ? " " : "", i + 1, bt_addr_str(f->addr),
            f->le ? "LE     " : "classic", (int)f->rssi, kind, f->name[0] ? f->name : "(no name)");
    }
}

void bt_status(bt_line_fn line)
{
    if (!find_card()) { line("No MediaTek Bluetooth (0E8D:1EDE) found on USB."); return; }
    const usb_dev_t *d = dev();
    SAY("Bluetooth     MediaTek %4x:%4x, events on endpoint %2x", d->vendor, d->product, g_iep);
    if (!g_up) { line("state         off (`bt firmware`, then `bt start`)"); return; }
    SAY("state         on, address %s, chip %4x, HCI version %u", bt_addr_str(g_bdaddr), g_chip & 0xFFFF, g_hci_ver);
    SAY("found         %d device(s) in the last scan", g_nfound);
    SAY("pump          %u runs, commands waiting %d", g_pumps, (g_cqt - g_cqh + CQ) % CQ);
}

#ifndef BT_HOST_TEST
/* ── the firmware file, and the `bt` command ───────────────────────── */
#include "../include/http.h"
#include "../include/version.h"
#include "../include/vga.h"
#include "../third_party/bearssl/inc/bearssl_hash.h"
extern int vfs_read(const char *name, char *buf, uint32_t bufsz);
extern int vfs_write(const char *name, const char *data, uint32_t size);
extern int vfs_mkdir(const char *name);

#define BT_FW_PATH "/FIRMWARE/MT7902BT.BIN"
#define BT_FW_NAME "BT_RAM_CODE_MT7902_1_1_hdr.bin"
#define BT_FW_MAX  (1024u * 1024u)            /* MediaTek's file is 509320 bytes */
static const char BT_FW_SHA[] = "4f53b5e02fbd933172e18caf952bda410a877eaad00561781528cb4aff58dc38";

static int fw_ok(const uint8_t *b, uint32_t n)
{
    uint8_t h[32]; char hex[65];
    if (!n || n >= BT_FW_MAX) return 0;
    br_sha256_context c; br_sha256_init(&c); br_sha256_update(&c, b, n); br_sha256_out(&c, h);
    for (int i = 0; i < 32; i++) { hex[2 * i] = "0123456789abcdef"[h[i] >> 4]; hex[2 * i + 1] = "0123456789abcdef"[h[i] & 15]; }
    hex[64] = 0;
    /* or a newer one, from a signed package of the App Library (v0.9.20) */
    extern int applib_firmware_ok(const char *path, const uint8_t *data, uint32_t n);
    return !strcmp(hex, BT_FW_SHA) || applib_firmware_ok(BT_FW_PATH, b, n);
}

static int fw_load(uint8_t **out, bt_line_fn line)
{
    uint8_t *b = (uint8_t *)kmalloc(BT_FW_MAX);
    if (!b) { line("Not enough memory for the firmware."); return -1; }
    int n = vfs_read(BT_FW_PATH, (char *)b, BT_FW_MAX);
    if (n < 0 || !fw_ok(b, (uint32_t)n)) { kfree(b); return 0; }
    *out = b;
    return n;
}

static int bt_fetch(bt_line_fn line)
{
    uint8_t *b = 0;
    int have = fw_load(&b, line);
    if (have < 0) return -1;
    if (have > 0) { line(BT_FW_PATH ": already here, checked."); kfree(b); return 0; }
    b = (uint8_t *)kmalloc(BT_FW_MAX);
    if (!b) { line("Not enough memory."); return -1; }
    vfs_mkdir("/FIRMWARE");
    static char url[200];
    klog_snprintf(url, sizeof url, "https://github.com/MGKFN/HavenDOS/releases/download/v%s%s/%s", HAVENDOS_VER_NUM, HAVENDOS_CHANNEL_ID < 50 ? "%2Bbeta" : "", BT_FW_NAME);
    SAY("Downloading %s ...", BT_FW_NAME);
    http_resp_t r; memset(&r, 0, sizeof r);
    r.body = b; r.body_max = BT_FW_MAX; r.follow_redirect = 1;
    int st = http_get(url, &r);
    int rc = -1;
    if (st < 0 || r.status != 200)
        SAY("Download failed: %s (HTTP %d). Is the network up (ifconfig)?", st < 0 ? http_strerror(st) : "server said no", r.status);
    else if (!fw_ok(b, (uint32_t)r.body_len))
        SAY("Got %d bytes, but they are not MediaTek's file (SHA-256 differs). Not saved.", r.body_len);
    else if (vfs_write(BT_FW_PATH, (const char *)b, (uint32_t)r.body_len) != r.body_len)
        line("Could not save " BT_FW_PATH ".");
    else { SAY("Saved " BT_FW_PATH " (%d bytes, SHA-256 checked). Now: bt start", r.body_len); rc = 0; }
    kfree(b);
    return rc;
}

extern int  bg_in_job(void);
extern void bg_say(const char *s);
static void out(const char *s) { if (bg_in_job()) bg_say(s); else { vga_puts(s); vga_puts("\n"); } }   /* v0.9.20.2 */

/* v0.9.20.2: what pairing should expect of a device in the last scan */
int bt_found_pair_kind(int i)
{
    const bt_found_t *f = bt_found_at(i);
    if (!f) return -1;
    const char *k = bt_kind(f->cod, f->appearance);
    if (!strncmp(k, "keyboard", 8)) return BTK_KEYBOARD;
    if (!strcmp(k, "mouse")) return BTK_MOUSE;
    if (!strcmp(k, "headphones") || !strcmp(k, "headset") || !strcmp(k, "speaker") || !strcmp(k, "audio")) return BTK_AUDIO;
    return BTK_OTHER;
}

/* Start pairing with device i of the last scan (0-based). Returns at
   once; bthost_pair_state() and bthost_message() follow it. */
int bt_pair_found(int i)
{
    const bt_found_t *f = bt_found_at(i);
    if (!f || !bt_up()) return -1;
    /* v0.9.20.4: headphones play over classic Bluetooth (A2DP). Audio
       that is only on LE (LE Audio) is not there yet: -4 */
    if (bt_found_pair_kind(i) == BTK_AUDIO && f->le) return -4;
    return bthost_pair(f->addr, f->le, f->addr_type, bt_found_pair_kind(i), f->name);
}


/* v0.9.20: the taskbar's Bluetooth panel. Fetches the firmware the first
   time; 0 when the radio is on. */
int bt_turn_on(bt_line_fn line)
{
    uint8_t *b = 0;
    if (bt_up()) return 0;
    int n = fw_load(&b, line);
    if (n == 0) { if (bt_fetch(line) != 0) return -1; n = fw_load(&b, line); }
    if (n <= 0) return -1;
    int r = bt_start_with(b, (uint32_t)n, line);
    kfree(b);
    return r < 0 ? r : bt_up() ? 0 : -1;
}
/* one device of the last scan: its name (or address) and what it is */
int bt_found_text(int i, char *name, int cap, const char **kind, int *rssi)
{
    const bt_found_t *f = bt_found_at(i);
    if (!f) return 0;
    strncpy(name, f->name[0] ? f->name : bt_addr_str(f->addr), (size_t)cap - 1); name[cap - 1] = 0;
    *kind = bt_kind(f->cod, f->appearance); *rssi = f->rssi;
    return 1;
}

static int num(const char *a)
{
    int n = 0;
    if (!a || !a[0]) return -1;
    for (; *a >= '0' && *a <= '9'; a++) n = n * 10 + (*a - '0');
    return *a ? -1 : n;
}

/* Print what the host says, pumping by hand (a shell command holds the
   machine: the kpoll client does not run meanwhile), until `ms` pass or,
   with pairing set, the pairing ends. */
static void follow(uint32_t ms, int pairing)
{
    uint32_t seq0; bthost_message(&seq0);
    uint32_t t0 = get_ticks();
    while ((get_ticks() - t0) * 10u < ms) {
        bt_pump();
        uint32_t seq; const char *m = bthost_message(&seq);
        if (seq != seq0) { out(m); seq0 = seq; }
        if (pairing && bthost_pair_state() != 0) break;
        sleep_ms(5);
    }
}

static void bt_pair_cmd(const char *a2)
{
    if (!bt_up()) { out("Bluetooth is not on: `bt start` first."); return; }
    int n = num(a2);
    if (n < 1 || n > bt_found_count()) {
        out("Which one? `bt scan` first, put the device in pairing mode, then `bt pair <number>`.");
        return;
    }
    int r = bt_pair_found(n - 1);
    if (r == -4) { out("This one only offers LE Audio, which HavenDOS can't play to yet. Most headphones also offer classic Bluetooth: try pairing it from its own pairing mode again."); return; }
    if (r == -2) { out("Another pairing is still going."); return; }
    if (r == -3) { uint32_t s; out(bthost_message(&s)); return; }
    if (r < 0) { out("Could not start pairing."); return; }
    { uint32_t s; out(bthost_message(&s)); }
    follow(50000, 1);
    if (bthost_pair_state() == 1) out("Done. It connects by itself from now on when it is switched on (`bt devices`).");
}

static void bt_devices(void)
{
    bt_line_fn line = out;
    int n = bthost_count();
    if (!n) { out("Nothing paired yet. `bt scan`, then `bt pair <number>`."); return; }
    for (int i = 0; i < n; i++) {
        char nm[40]; int kind = 0, conn = 0, le = 0; const uint8_t *a = 0;
        bthost_device(i, nm, sizeof nm, &kind, &conn, &a, &le);
        SAY("%d  %s  %s  %s  %s", i + 1, bt_addr_str(a),
            kind == BTK_KEYBOARD ? "keyboard" : kind == BTK_MOUSE ? "mouse   " : kind == BTK_AUDIO ? "audio   " : "device  ",
            conn ? "connected" : "-        ", nm);
    }
}

void bt_cmd(const char *a1, const char *a2)
{
    if (!strcmp(a1, "firmware")) { bt_fetch(out); return; }
    if (!strcmp(a1, "start")) {
        uint8_t *b = 0;
        int n = fw_load(&b, out);
        if (n < 0) return;
        if (n == 0) { out(BT_FW_PATH " is missing or not the right file. Run `bt firmware` first."); return; }
        bt_start_with(b, (uint32_t)n, out);
        kfree(b);
        return;
    }
    if (!strcmp(a1, "scan")) {
        int secs = 10;
        if (a2 && a2[0]) { secs = 0; for (const char *p = a2; *p >= '0' && *p <= '9'; p++) secs = secs * 10 + (*p - '0'); }
        if (secs < 2) secs = 2;
        if (secs > 30) secs = 30;
        if (bt_scan(secs, out) >= 0) bt_list(out);
        return;
    }
    if (!strcmp(a1, "list")) { bt_list(out); return; }
    if (!strcmp(a1, "pair")) { bt_pair_cmd(a2); return; }
    if (!strcmp(a1, "devices") || !strcmp(a1, "paired")) { bt_devices(); return; }
    if (!strcmp(a1, "forget") || !strcmp(a1, "connect") || !strcmp(a1, "disconnect")) {
        int n = num(a2);
        if (n < 1 || n > bthost_count()) { out("Which one? The number from `bt devices`."); return; }
        if (a1[0] == 'f') bthost_forget(n - 1);
        else if (!bt_up()) { out("Bluetooth is not on: `bt start` first."); return; }
        else if (a1[0] == 'c') { if (bthost_connect(n - 1) < 0) out("Could not call it."); else follow(10000, 0); }
        else if (bthost_disconnect(n - 1) < 0) out("It is not connected.");
        else follow(3000, 0);
        uint32_t seq; const char *m = bthost_message(&seq);
        if (a1[0] == 'f' && m[0]) out(m);
        return;
    }
    bt_status(out);
    if (!a1[0]) {
        out("bt firmware | bt start | bt scan [seconds] | bt list");
        out("bt pair <number from the list> | bt devices | bt connect|disconnect|forget <number>");
    }
}
#endif

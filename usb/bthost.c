/* usb/bthost.c -- v0.9.20.2: Bluetooth steps 2 and 3, keyboards and mice.

   usb/btusb.c brings the HP's MediaTek controller up and moves bytes.
   This file is the host above it, for keyboards and mice:

     pairing    Secure Simple Pairing (Bluetooth 2.1 and later): the two
                sides swap what they can show and type (IO capabilities)
                and the controller does the cryptography. A mouse can do
                neither, so it is "Just Works" and confirmed here without
                a question. A keyboard can type, so the controller hands
                us a six-digit passkey to show and the person types it on
                the keyboard. Devices older than 2.1 ask for a PIN: 0000
                for a mouse, four random digits typed on a keyboard.
     keys       the link key that pairing produced is saved (.btdevs), so
                the next time the device connects -- a mouse does that by
                itself as soon as it is switched on -- the controller is
                given the key and nothing is asked.
     L2CAP      the channels on top of the link: HID uses two, control
                (PSM 0x11) and interrupt (PSM 0x13).
     HID        the device is put in BOOT protocol (one fixed layout:
                report 1 is a keyboard, report 2 a mouse), and its input
                reports go to usb/hid.c, the same code a USB keyboard or
                mouse goes through.

   Bluetooth LE devices (HID over GATT) come next; the record format
   below already has room for their keys.

   Nothing here waits. Events and data are handed in by the pump in
   btusb.c (a kpoll client, and every wait inside a Bluetooth command);
   what this file sends goes out through bt_hci_queue() and
   bt_acl_send(), which never wait either.

   References: Bluetooth Core 5.3 vol 4 part E (HCI: 7.1.5 Create
   Connection, 7.7.x the events) and vol 3 part A (L2CAP signalling);
   the HID Profile 1.1 (HIDP transaction headers, boot protocol); Linux
   net/bluetooth (hci_event.c, l2cap_core.c, hidp/core.c) for what real
   devices expect. */
#include <stdint.h>
#include "../include/klog.h"
#include "../include/string.h"
#include "../include/bthost.h"

extern const char *bt_addr_str(const uint8_t *a);
extern void hid_feed_keyboard(int slot, const uint8_t r[8]);
extern void hid_feed_keyboard_reset(int slot);
extern void hid_feed_mouse(const uint8_t *r, int len);
extern void hid_feed_mouse_attach(void);
extern uint32_t boot_ms(void);
extern int vfs_read(const char *name, char *buf, uint32_t bufsz);
extern int vfs_write(const char *name, const char *data, uint32_t size);

static void w16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static uint16_t r16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t r32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

/* ── HCI opcodes and events used here ────────────────────────────── */
#define OP_CREATE_CONN       0x0405
#define OP_DISCONNECT        0x0406
#define OP_ACCEPT_CONN       0x0409
#define OP_REJECT_CONN       0x040A
#define OP_LINK_KEY_REPLY    0x040B
#define OP_LINK_KEY_NEG      0x040C
#define OP_PIN_REPLY         0x040D
#define OP_AUTH_REQ          0x0411
#define OP_SET_ENCRYPT       0x0413
#define OP_IO_CAP_REPLY      0x042B
#define OP_USER_CONFIRM      0x042C
#define OP_PASSKEY_NEG       0x042F
#define OP_IO_CAP_NEG        0x0434
#define OP_SET_EVENT_MASK2   0x0C63
#define OP_SCAN_ENABLE       0x0C1A
#define OP_SSP_MODE          0x0C56
#define OP_READ_BUFFER       0x1005

#define IO_DISPLAY_YESNO     0x01
#define IO_KEYBOARD_ONLY     0x02
#define IO_NONE              0x03

#define PSM_HID_CTRL  0x11
#define PSM_HID_INTR  0x13
#define PSM_AVDTP_    0x19

/* ── what is kept: the paired devices ─────────────────────────────── */
typedef struct {
    uint8_t  used, le, addr_type, kind;
    uint8_t  addr[6];
    uint8_t  key_type, have_key;
    uint8_t  key[16];        /* classic: the link key; LE: the LTK */
    uint8_t  ediv[2], rand[8];
    uint8_t  irk[16];
    char     name[40];
} bdev_t;
#define REC 96               /* bytes per device in .btdevs */
#define STORE ".btdevs"

static bdev_t g_dev[BTH_MAXDEV];

/* ── what lives while connected ───────────────────────────────────── */
typedef struct {
    uint16_t psm, lcid, rcid;
    uint8_t  st;             /* 0 none, 1 asked, 2 configuring, 3 open */
    uint8_t  cfg_in, cfg_out;
    uint16_t rmtu;           /* what the other side can take, 0 = not said (672) */
} l2ch_t;
enum { CH_NONE, CH_ASKED, CH_CONFIG, CH_OPEN };

/* LE: what GATT discovery found (bthost_le.inc) */
#define GCH 24
typedef struct {
    uint8_t  st;
    uint16_t s, e, cur;                  /* the HID service; where the search is */
    struct { uint16_t decl, val, uuid, cccd; } ch[GCH];
    int      nch, ci;
} gatt_t;

#define MAXCONN 4
typedef struct {
    uint8_t  used, le, addr_type, encrypted, ours, auth_asked;
    /* LE pairing (Security Manager) and HID over GATT */
    uint8_t  sm, keys;
    uint8_t  preq[7], pres[7], tk[16], mrand[16], sconfirm[16];
    uint8_t  ltk[16], ediv[2], rnd[8];
    gatt_t   g;
    uint16_t handle;
    uint8_t  addr[6];
    int      dev;            /* index into g_dev, -1 while not paired */
    uint8_t  ident;
    l2ch_t   ctrl, intr;
    /* headphones (bta2dp.inc): AVDTP signalling and media channels */
    l2ch_t   avs, avm;
    uint8_t  av, av_label, av_rseid, av_mode, av_bitpool;
    uint8_t  hid_up, proto_sent;
    uint8_t  leds;           /* v0.9.21.1: the lights this keyboard was told */
    int      kslot;
    uint8_t  rx[1024];
    int      rxn, rxlen;
    uint32_t up_ms;
} conn_t;
static conn_t g_conn[MAXCONN];
static void av_end(conn_t *c);
static uint16_t g_next_cid = 0x0040;

/* ── the pairing that is going on ─────────────────────────────────── */
enum { PJ_IDLE, PJ_CONNECTING, PJ_SECURING, PJ_CHANNELS, PJ_DONE };
static struct {
    int      stage, result;          /* result: 0 running, 1 done, <0 failed */
    uint8_t  addr[6], le, addr_type, kind, remote_io;
    char     name[40];
    uint32_t t0;
    uint8_t  key[16], key_type, have_key;
} g_pj;

static char     g_msg[160];
static uint32_t g_msg_seq;
static int      g_up;

/* ACL buffers in the controller (Read Buffer Size), and a few packets
   waiting for one to come free */
static int      g_acl_free = 1, g_acl_len = 27;
#define TXQ 8
static uint8_t  g_txq[TXQ][80];
static int      g_txn[TXQ], g_txh, g_txt;

/* what the person is told: the `bt` command and the panel show the latest */
#define say(...) do { klog_snprintf(g_msg, sizeof g_msg, __VA_ARGS__); g_msg_seq++; \
                      klog(KLOG_INFO, "bt: %s", g_msg); } while (0)

const char *bthost_message(uint32_t *seq) { if (seq) *seq = g_msg_seq; return g_msg; }

/* ── the saved devices ────────────────────────────────────────────── */
static void store_save(void)
{
    static uint8_t b[8 + BTH_MAXDEV * REC];
    int n = 0;
    memcpy(b, "HBT1", 4);
    for (int i = 0; i < BTH_MAXDEV; i++) {
        const bdev_t *d = &g_dev[i];
        if (!d->used) continue;
        uint8_t *r = b + 8 + n * REC;
        memset(r, 0, REC);
        r[0] = 1; r[1] = d->le; r[2] = d->addr_type; r[3] = d->kind;
        memcpy(r + 4, d->addr, 6);
        r[10] = d->key_type; r[11] = d->have_key;
        memcpy(r + 12, d->key, 16); memcpy(r + 28, d->ediv, 2); memcpy(r + 30, d->rand, 8);
        memcpy(r + 40, d->name, 40);
        n++;
    }
    w16(b + 4, (uint16_t)n); b[6] = b[7] = 0;
    vfs_write(STORE, (const char *)b, (uint32_t)(8 + n * REC));
}

static void store_load(void)
{
    static uint8_t b[8 + BTH_MAXDEV * REC];
    memset(g_dev, 0, sizeof g_dev);
    int got = vfs_read(STORE, (char *)b, sizeof b);
    if (got < 8 || memcmp(b, "HBT1", 4)) return;
    int n = r16(b + 4);
    for (int i = 0; i < n && i < BTH_MAXDEV && 8 + (i + 1) * REC <= got; i++) {
        const uint8_t *r = b + 8 + i * REC;
        bdev_t *d = &g_dev[i];
        d->used = 1; d->le = r[1]; d->addr_type = r[2]; d->kind = r[3];
        memcpy(d->addr, r + 4, 6);
        d->key_type = r[10]; d->have_key = r[11];
        memcpy(d->key, r + 12, 16); memcpy(d->ediv, r + 28, 2); memcpy(d->rand, r + 30, 8);
        memcpy(d->name, r + 40, 40); d->name[39] = 0;
    }
}

int bthost_find(const uint8_t addr[6])
{
    for (int i = 0; i < BTH_MAXDEV; i++)
        if (g_dev[i].used && !memcmp(g_dev[i].addr, addr, 6)) return i;
    return -1;
}

static int dev_add(const uint8_t addr[6], int le, int atype, int kind, const char *name)
{
    int i = bthost_find(addr);
    if (i < 0) for (i = 0; i < BTH_MAXDEV && g_dev[i].used; i++) ;
    if (i >= BTH_MAXDEV) i = BTH_MAXDEV - 1;            /* full: the last one makes room */
    bdev_t *d = &g_dev[i];
    memset(d, 0, sizeof *d);
    d->used = 1; d->le = (uint8_t)le; d->addr_type = (uint8_t)atype; d->kind = (uint8_t)kind;
    memcpy(d->addr, addr, 6);
    if (name && name[0]) { strncpy(d->name, name, sizeof d->name - 1); d->name[sizeof d->name - 1] = 0; }
    return i;
}

static const char *dev_name(int i, const uint8_t *addr)
{
    if (i >= 0 && g_dev[i].used && g_dev[i].name[0]) return g_dev[i].name;
    if (g_pj.stage != PJ_IDLE && addr && !memcmp(addr, g_pj.addr, 6) && g_pj.name[0]) return g_pj.name;
    return bt_addr_str(addr);
}

/* ── connections ──────────────────────────────────────────────────── */
static conn_t *by_handle(uint16_t h)
{
    for (int i = 0; i < MAXCONN; i++) if (g_conn[i].used && g_conn[i].handle == h) return &g_conn[i];
    return 0;
}
static conn_t *by_addr(const uint8_t *a)
{
    for (int i = 0; i < MAXCONN; i++) if (g_conn[i].used && !memcmp(g_conn[i].addr, a, 6)) return &g_conn[i];
    return 0;
}
static conn_t *conn_new(uint16_t h, const uint8_t *a, int le)
{
    for (int i = 0; i < MAXCONN; i++) {
        conn_t *c = &g_conn[i];
        if (c->used) continue;
        memset(c, 0, sizeof *c);
        c->used = 1; c->handle = h; c->le = (uint8_t)le;
        memcpy(c->addr, a, 6);
        c->dev = bthost_find(a);
        c->kslot = i;
        c->up_ms = boot_ms();
        return c;
    }
    return 0;
}
static void conn_free(conn_t *c)
{
    av_end(c);
    if (c->hid_up && c->av == 0) hid_feed_keyboard_reset(c->kslot);
    c->used = 0;
}

/* six digits, leading zeros kept: what the device shows or expects */
static const char *six(uint32_t v)
{
    static char b[7];
    v %= 1000000u;
    for (int i = 5; i >= 0; i--) { b[i] = (char)('0' + v % 10); v /= 10; }
    b[6] = 0;
    return b;
}

static int pairing_this(const uint8_t *a) { return g_pj.stage != PJ_IDLE && g_pj.stage != PJ_DONE && !memcmp(a, g_pj.addr, 6); }

static void le_pj_failed(void);
static void pj_fail(const char *why)
{
    if (g_pj.stage == PJ_IDLE || g_pj.stage == PJ_DONE) return;
    g_pj.stage = PJ_DONE; g_pj.result = -1;
    say("Pairing with %s failed: %s", g_pj.name[0] ? g_pj.name : bt_addr_str(g_pj.addr), why);
    if (g_pj.le) le_pj_failed();
    conn_t *c = by_addr(g_pj.addr);
    if (c && c->handle == 0xFFFF) {                      /* still calling: stop that */
        bt_hci_queue(0x0408, g_pj.addr, 6);              /* Create Connection Cancel */
        c->used = 0;
    } else if (c) { uint8_t p[3]; w16(p, c->handle); p[2] = 0x13; bt_hci_queue(OP_DISCONNECT, p, 3); }
}

/* ── ACL out ──────────────────────────────────────────────────────── */
static void media_flush(void);
static void acl_flush(void)
{
    while (g_txh != g_txt && g_acl_free > 0) {
        if (bt_acl_send(g_txq[g_txh], g_txn[g_txh]) < 0) break;
        g_acl_free--;
        g_txh = (g_txh + 1) % TXQ;
    }
    media_flush();
}
static void l2_send(conn_t *c, uint16_t cid, const uint8_t *d, int n)
{
    uint8_t b[80];
    if (n + 8 > (int)sizeof b) return;
    /* packet boundary: "first, flushable" on a classic link, "first,
       not flushable" on LE -- what Linux sends */
    w16(b, (uint16_t)(c->handle | ((c->le ? 0x0 : 0x2) << 12)));
    w16(b + 2, (uint16_t)(n + 4));
    w16(b + 4, (uint16_t)n); w16(b + 6, cid);
    memcpy(b + 8, d, (uint32_t)n);
    if ((g_txt + 1) % TXQ == g_txh) { klog(KLOG_WARN, "bt: send queue full, a packet dropped"); return; }
    memcpy(g_txq[g_txt], b, (uint32_t)(n + 8)); g_txn[g_txt] = n + 8;
    g_txt = (g_txt + 1) % TXQ;
    acl_flush();
}

/* ── L2CAP signalling (CID 1) ─────────────────────────────────────── */
static void sig(conn_t *c, uint8_t code, uint8_t ident, const uint8_t *d, int n)
{
    uint8_t b[40];
    b[0] = code; b[1] = ident; w16(b + 2, (uint16_t)n);
    memcpy(b + 4, d, (uint32_t)n);
    l2_send(c, 0x0001, b, 4 + n);
}
static uint8_t next_ident(conn_t *c) { if (++c->ident == 0) c->ident = 1; return c->ident; }

static void ch_config(conn_t *c, l2ch_t *ch)
{
    uint8_t d[8];
    w16(d, ch->rcid); w16(d + 2, 0);
    d[4] = 0x01; d[5] = 2; w16(d + 6, 672);              /* MTU option: 672, the default */
    sig(c, 0x04, next_ident(c), d, 8);
    ch->st = CH_CONFIG;
}
static void ch_open(conn_t *c, l2ch_t *ch, uint16_t psm)
{
    uint8_t d[4];
    memset(ch, 0, sizeof *ch);
    ch->psm = psm; ch->lcid = g_next_cid++;
    if (g_next_cid < 0x0040 || g_next_cid > 0x00FF) g_next_cid = 0x0040;
    ch->st = CH_ASKED;
    w16(d, psm); w16(d + 2, ch->lcid);
    sig(c, 0x02, next_ident(c), d, 4);
}
static l2ch_t *ch_by_lcid(conn_t *c, uint16_t cid)
{
    if (c->ctrl.st && c->ctrl.lcid == cid) return &c->ctrl;
    if (c->intr.st && c->intr.lcid == cid) return &c->intr;
    if (c->avs.st && c->avs.lcid == cid) return &c->avs;
    if (c->avm.st && c->avm.lcid == cid) return &c->avm;
    return 0;
}

static void hid_ready(conn_t *c);
static void le_frame(conn_t *c, uint16_t cid, const uint8_t *d, int len);
static void le_encrypted(conn_t *c);
static void le_meta(const uint8_t *p, int pl);
static void le_rearm(void);
static int  le_pair_begin(void);
static int  g_li, g_li_cancelling;
static void av_begin(conn_t *c);
static void av_media_open(conn_t *c);
static void av_signal(conn_t *c, const uint8_t *d, int n);
static void av_end(conn_t *c);
static void av_tick(void);
static void ch_maybe_open(conn_t *c, l2ch_t *ch)
{
    if (ch->st != CH_CONFIG || !ch->cfg_in || !ch->cfg_out) return;
    ch->st = CH_OPEN;
    klog(KLOG_INFO, "bt: %s: L2CAP PSM %2x open (ours %4x, theirs %4x)", bt_addr_str(c->addr), ch->psm, ch->lcid, ch->rcid);
    if (ch == &c->avs) { if (c->ours) av_begin(c); return; }
    if (ch == &c->avm) { av_media_open(c); return; }
    /* HID: control first, then interrupt (HID 1.1, 5.2.2) */
    if (ch == &c->ctrl && c->ours && c->intr.st == CH_NONE) ch_open(c, &c->intr, PSM_HID_INTR);
    if (c->ctrl.st == CH_OPEN && c->intr.st == CH_OPEN) hid_ready(c);
}

static void l2_signal(conn_t *c, const uint8_t *p, int n)
{
    while (n >= 4) {
        uint8_t code = p[0], id = p[1];
        int len = r16(p + 2);
        if (4 + len > n) return;
        const uint8_t *d = p + 4;
        switch (code) {
        case 0x02: {                                     /* Connection Request */
            if (len < 4) break;
            uint16_t psm = r16(d), scid = r16(d + 2);
            uint8_t rsp[8];
            l2ch_t *ch = psm == PSM_HID_CTRL ? &c->ctrl : psm == PSM_HID_INTR ? &c->intr
                       : psm == PSM_AVDTP_ ? (c->avs.st == CH_NONE ? &c->avs : &c->avm) : 0;
            int ok = ch && (c->dev >= 0 || pairing_this(c->addr));
            w16(rsp + 2, scid); w16(rsp + 6, 0);
            if (!ok) {
                w16(rsp, 0); w16(rsp + 4, ch ? 0x0003 : 0x0002);   /* security block / PSM not supported */
                sig(c, 0x03, id, rsp, 8);
                break;
            }
            memset(ch, 0, sizeof *ch);
            ch->psm = psm; ch->lcid = g_next_cid++; ch->rcid = scid;
            if (g_next_cid > 0x00FF) g_next_cid = 0x0040;
            w16(rsp, ch->lcid); w16(rsp + 4, 0);
            sig(c, 0x03, id, rsp, 8);
            ch_config(c, ch);
            break;
        }
        case 0x03: {                                     /* Connection Response */
            if (len < 8) break;
            uint16_t dcid = r16(d), scid = r16(d + 2), res = r16(d + 4);
            l2ch_t *ch = ch_by_lcid(c, scid);
            if (!ch || ch->st != CH_ASKED) break;
            if (res == 1) break;                         /* pending: another answer follows */
            if (res != 0) {
                ch->st = CH_NONE;
                klog(KLOG_WARN, "bt: %s refused L2CAP PSM %2x: %u", bt_addr_str(c->addr), ch->psm, res);
                if (pairing_this(c->addr)) pj_fail(ch->psm == PSM_AVDTP_ ? "it refused the sound connection." : "it refused the HID connection.");
                break;
            }
            ch->rcid = dcid;
            ch_config(c, ch);
            break;
        }
        case 0x04: {                                     /* Configuration Request */
            if (len < 4) break;
            uint16_t dcid = r16(d);
            l2ch_t *ch = ch_by_lcid(c, dcid);
            uint8_t rsp[6];
            w16(rsp, ch ? ch->rcid : 0); w16(rsp + 2, 0); w16(rsp + 4, ch ? 0 : 0x0002);
            sig(c, 0x05, id, rsp, 6);
            for (int o = 4; ch && o + 2 <= len; ) {      /* options: the MTU is the one we use */
                int t = d[o] & 0x7F, ol = d[o + 1];
                if (o + 2 + ol > len) break;
                if (t == 0x01 && ol >= 2) ch->rmtu = r16(d + o + 2);
                o += 2 + ol;
            }
            if (ch && !(r16(d + 2) & 1)) { ch->cfg_in = 1; ch_maybe_open(c, ch); }
            break;
        }
        case 0x05: {                                     /* Configuration Response */
            if (len < 6) break;
            l2ch_t *ch = ch_by_lcid(c, r16(d));
            if (!ch) break;
            if (r16(d + 4) != 0) klog(KLOG_WARN, "bt: L2CAP configuration answered %u: going on", r16(d + 4));
            ch->cfg_out = 1; ch_maybe_open(c, ch);
            break;
        }
        case 0x06: {                                     /* Disconnection Request */
            if (len < 4) break;
            l2ch_t *ch = ch_by_lcid(c, r16(d));
            sig(c, 0x07, id, d, 4);
            if (ch == &c->avs || ch == &c->avm) {
                ch->st = CH_NONE;
                av_end(c); c->av = 0;
            } else if (ch) {
                ch->st = CH_NONE;
                if (c->hid_up) { c->hid_up = 0; hid_feed_keyboard_reset(c->kslot); }
            }
            break;
        }
        case 0x07: break;                                /* Disconnection Response */
        case 0x08: sig(c, 0x09, id, d, len); break;      /* Echo */
        case 0x0A: {                                     /* Information Request */
            if (len < 2) break;
            uint16_t t = r16(d);
            uint8_t rsp[12];
            w16(rsp, t);
            if (t == 2) { w16(rsp + 2, 0); memset(rsp + 4, 0, 4); sig(c, 0x0B, id, rsp, 8); }        /* no extended features */
            else if (t == 3) { w16(rsp + 2, 0); memset(rsp + 4, 0, 8); rsp[4] = 0x02; sig(c, 0x0B, id, rsp, 12); } /* signalling only */
            else { w16(rsp + 2, 1); sig(c, 0x0B, id, rsp, 4); }
            break;
        }
        case 0x0B: break;                                /* Information Response */
        case 0x01: break;                                /* Command Reject */
        default: {
            uint8_t rej[2] = { 0, 0 };                   /* command not understood */
            sig(c, 0x01, id, rej, 2);
        }
        }
        p += 4 + len; n -= 4 + len;
    }
}

/* ── HID ─────────────────────────────────────────────────────────── */
static void hid_ready(conn_t *c)
{
    if (c->hid_up) return;
    c->hid_up = 1;
    if (!c->proto_sent) {
        uint8_t sp = 0x70;                               /* SET_PROTOCOL: boot */
        l2_send(c, c->ctrl.rcid, &sp, 1);
        c->proto_sent = 1;
    }
    int kind = c->dev >= 0 ? g_dev[c->dev].kind : g_pj.kind;
    if (kind != BTK_KEYBOARD) hid_feed_mouse_attach();
    if (pairing_this(c->addr)) {
        int i = dev_add(c->addr, 0, 0, g_pj.kind, g_pj.name);
        if (g_pj.have_key) { memcpy(g_dev[i].key, g_pj.key, 16); g_dev[i].key_type = g_pj.key_type; g_dev[i].have_key = 1; }
        store_save();
        c->dev = i;
        g_pj.stage = PJ_DONE; g_pj.result = 1;
        say("Paired and connected: %s.", dev_name(i, c->addr));
    } else say("Connected: %s.", dev_name(c->dev, c->addr));
}

static void hid_data(conn_t *c, const uint8_t *p, int n)
{
    if (n < 2) return;
    if (p[0] != 0xA1) return;                            /* DATA, input */
    uint8_t id = p[1];
    const uint8_t *r = p + 2;
    int rl = n - 2;
    int kind = c->dev >= 0 ? g_dev[c->dev].kind : g_pj.kind;
    /* boot protocol: report 1 a keyboard, 2 a mouse. A mouse that stayed
       in its own protocol often sends its reports as id 1 or 2 in the
       same first bytes (buttons, x, y, wheel), so for something paired
       as a mouse any short report is taken as one. */
    if (id == 1 && rl >= 8 && kind != BTK_MOUSE) hid_feed_keyboard(c->kslot, r);
    else if (id == 2 && rl >= 3) { hid_feed_mouse_attach(); hid_feed_mouse(r, rl); }
    else if (kind == BTK_MOUSE && rl >= 3 && rl < 8) { hid_feed_mouse_attach(); hid_feed_mouse(r, rl); }
}

/* ── L2CAP in ────────────────────────────────────────────────────── */
static void l2_frame(conn_t *c, const uint8_t *f, int n)
{
    if (n < 4) return;
    int len = r16(f);
    uint16_t cid = r16(f + 2);
    if (len > n - 4) return;
    const uint8_t *d = f + 4;
    if (c->le) { le_frame(c, cid, d, len); return; }
    if (cid == 0x0001) { l2_signal(c, d, len); return; }
    if (c->intr.st == CH_OPEN && cid == c->intr.lcid) { hid_data(c, d, len); return; }
    if (c->avs.st == CH_OPEN && cid == c->avs.lcid) { av_signal(c, d, len); return; }
    if (c->avm.st == CH_OPEN && cid == c->avm.lcid) return;    /* sinks send nothing there */
    if (c->ctrl.st == CH_OPEN && cid == c->ctrl.lcid) {
        if (len >= 1 && (d[0] >> 4) == 0) {             /* HANDSHAKE */
            if (d[0] & 0x0F) klog(KLOG_INFO, "bt: %s answered SET_PROTOCOL with %u: staying as it is", bt_addr_str(c->addr), d[0] & 0x0F);
        } else if (len >= 1 && d[0] == 0x15) {           /* HID_CONTROL: virtual cable unplug */
            say("%s unpaired itself.", dev_name(c->dev, c->addr));
        }
        return;
    }
}

void bthost_acl(const uint8_t *p, int n)
{
    if (n < 4) return;
    uint16_t hf = r16(p);
    int len = r16(p + 2);
    if (len > n - 4) len = n - 4;
    conn_t *c = by_handle(hf & 0x0FFF);
    if (!c) return;
    int pb = (hf >> 12) & 3;
    if (pb != 1) {                                       /* the start of an L2CAP frame */
        c->rxn = 0;
        c->rxlen = len >= 2 ? r16(p + 4) + 4 : 0;
    }
    if (c->rxn + len > (int)sizeof c->rx) { c->rxn = 0; c->rxlen = 0; return; }
    memcpy(c->rx + c->rxn, p + 4, (uint32_t)len);
    c->rxn += len;
    if (c->rxlen && c->rxn >= c->rxlen) {
        l2_frame(c, c->rx, c->rxn);
        c->rxn = 0; c->rxlen = 0;
    }
}

/* ── HCI events ───────────────────────────────────────────────────── */
static void reply_addr(uint16_t op, const uint8_t *a) { bt_hci_queue(op, a, 6); }

static void secure(conn_t *c)
{
    uint8_t p[2];
    if (c->auth_asked) return;
    c->auth_asked = 1;
    w16(p, c->handle);
    bt_hci_queue(OP_AUTH_REQ, p, 2);
}

static void link_up(conn_t *c)
{
    c->encrypted = 1;
    if (pairing_this(c->addr)) g_pj.stage = PJ_CHANNELS;
    /* we called: we open the channels; it called: it opens them */
    int kind = c->dev >= 0 ? g_dev[c->dev].kind : pairing_this(c->addr) ? g_pj.kind : BTK_OTHER;
    if (kind == BTK_AUDIO) { if (c->ours && c->avs.st == CH_NONE) ch_open(c, &c->avs, PSM_AVDTP_); return; }
    if (c->ours && c->ctrl.st == CH_NONE) ch_open(c, &c->ctrl, PSM_HID_CTRL);
}

void bthost_event(const uint8_t *e, int n)
{
    if (n < 2) return;
    uint8_t code = e[0];
    const uint8_t *p = e + 2;
    int pl = e[1];
    if (pl > n - 2) pl = n - 2;
    switch (code) {
    case 0x0E:                                           /* Command Complete */
        if (pl >= 3 && r16(p + 1) == OP_READ_BUFFER && pl >= 4 + 7 && p[3] == 0) {
            g_acl_len = r16(p + 4);
            g_acl_free = r16(p + 7);
            if (g_acl_free < 1) g_acl_free = 1;
            if (g_acl_free > 8) g_acl_free = 8;
        }
        break;
    case 0x0F:                                           /* Command Status */
        if (pl >= 4 && p[0] != 0 && r16(p + 2) == OP_CREATE_CONN) {
            for (int i = 0; i < MAXCONN; i++) if (g_conn[i].used && g_conn[i].handle == 0xFFFF) g_conn[i].used = 0;
            if (g_pj.stage == PJ_CONNECTING) { g_pj.stage = PJ_DONE; g_pj.result = -1; say("Pairing failed: the controller would not call it (%2x).", p[0]); }
        }
        break;
    case 0x03: {                                         /* Connection Complete */
        if (pl < 11) break;
        const uint8_t *a = p + 3;
        if (p[9] != 1) break;                            /* not ACL */
        if (p[0] != 0) {
            conn_t *w = by_addr(a);
            if (w && w->handle == 0xFFFF) w->used = 0;   /* our call that did not get through */
            if (pairing_this(a))
                pj_fail(p[0] == 0x04 ? "it did not answer. Is it switched on, in pairing mode, and close by?"
                                     : "the connection failed.");
            klog(KLOG_INFO, "bt: connection to %s failed: %2x", bt_addr_str(a), p[0]);
            break;
        }
        conn_t *c = by_addr(a);
        int ours = c && c->handle == 0xFFFF;             /* a placeholder from bthost_pair/connect */
        if (c) { c->handle = r16(p + 1); c->dev = bthost_find(a); }
        else c = conn_new(r16(p + 1), a, 0);
        if (!c) break;
        c->ours = (uint8_t)ours;
        if (p[10]) c->encrypted = 1;
        klog(KLOG_INFO, "bt: connected to %s, handle %3x (%s called)", bt_addr_str(a), c->handle, ours ? "we" : "it");
        if (pairing_this(a)) g_pj.stage = PJ_SECURING;
        secure(c);
        break;
    }
    case 0x04: {                                         /* Connection Request */
        if (pl < 10) break;
        const uint8_t *a = p;
        if (p[9] == 1 && (bthost_find(a) >= 0 || pairing_this(a))) {
            uint8_t q[7]; memcpy(q, a, 6); q[6] = 0x01;  /* stay peripheral: no role switch to wait for */
            bt_hci_queue(OP_ACCEPT_CONN, q, 7);
        } else {
            uint8_t q[7]; memcpy(q, a, 6); q[6] = 0x0F;  /* unacceptable address */
            bt_hci_queue(OP_REJECT_CONN, q, 7);
        }
        break;
    }
    case 0x05: {                                         /* Disconnection Complete */
        if (pl < 4) break;
        conn_t *c = by_handle(r16(p + 1));
        if (!c) break;
        klog(KLOG_INFO, "bt: %s disconnected (reason %2x)", bt_addr_str(c->addr), p[3]);
        if (pairing_this(c->addr)) pj_fail("it disconnected.");
        else if (c->hid_up) say("Disconnected: %s.", dev_name(c->dev, c->addr));
        int was_le = c->le;
        conn_free(c);
        if (was_le) le_rearm();                          /* listen for it coming back */
        break;
    }
    case 0x06: {                                         /* Authentication Complete */
        if (pl < 3) break;
        conn_t *c = by_handle(r16(p + 1));
        if (!c) break;
        if (p[0] != 0) {
            if (pairing_this(c->addr)) { pj_fail(p[0] == 0x05 || p[0] == 0x06 ? "the passkey or PIN was not accepted." : "authentication failed."); break; }
            if ((p[0] == 0x05 || p[0] == 0x06) && c->dev >= 0) {
                g_dev[c->dev].have_key = 0; store_save();
                say("%s does not know this laptop any more. Pair it again.", dev_name(c->dev, c->addr));
            }
            uint8_t q[3]; w16(q, c->handle); q[2] = 0x05;
            bt_hci_queue(OP_DISCONNECT, q, 3);
            break;
        }
        uint8_t q[3]; w16(q, c->handle); q[2] = 1;
        bt_hci_queue(OP_SET_ENCRYPT, q, 3);
        break;
    }
    case 0x08: {                                         /* Encryption Change */
        if (pl < 4) break;
        conn_t *c = by_handle(r16(p + 1));
        if (!c) break;
        if (p[0] != 0 || !p[3]) {
            if (pairing_this(c->addr)) { pj_fail("encryption could not be switched on."); break; }
            if (c->le && c->dev >= 0 && p[0] == 0x06) {   /* it lost our key */
                g_dev[c->dev].have_key = 0; store_save();
                say("%s does not know this laptop any more. Pair it again.", dev_name(c->dev, c->addr));
                uint8_t q[3]; w16(q, c->handle); q[2] = 0x05; bt_hci_queue(OP_DISCONNECT, q, 3);
            }
            break;
        }
        if (c->le) le_encrypted(c); else link_up(c);
        break;
    }
    case 0x30: {                                         /* Encryption Key Refresh Complete */
        if (pl < 3 || p[0] != 0) break;
        conn_t *c = by_handle(r16(p + 1));
        if (c && c->le && !c->encrypted) le_encrypted(c);
        break;
    }
    case 0x3E:                                           /* LE meta event */
        le_meta(p, pl);
        break;
    case 0x13: {                                         /* Number Of Completed Packets */
        if (pl < 1) break;
        for (int i = 0; i < p[0] && 1 + i * 4 + 4 <= pl; i++) g_acl_free += r16(p + 1 + i * 4 + 2);
        if (g_acl_free > 8) g_acl_free = 8;
        acl_flush();
        break;
    }
    case 0x16: {                                         /* PIN Code Request: a device from before 2.1 */
        if (pl < 6) break;
        const uint8_t *a = p;
        if (!pairing_this(a)) { reply_addr(0x040E, a); break; }      /* PIN negative reply */
        uint8_t q[23]; memset(q, 0, sizeof q); memcpy(q, a, 6);
        if (g_pj.kind == BTK_KEYBOARD) {
            uint32_t pin = 1000 + (boot_ms() * 7919u) % 9000u;
            q[6] = 4; q[7] = (uint8_t)('0' + pin / 1000); q[8] = (uint8_t)('0' + pin / 100 % 10);
            q[9] = (uint8_t)('0' + pin / 10 % 10); q[10] = (uint8_t)('0' + pin % 10);
            say("Type %u on the keyboard, then press Enter.", pin);
        } else { q[6] = 4; memcpy(q + 7, "0000", 4); }
        bt_hci_queue(OP_PIN_REPLY, q, 23);
        break;
    }
    case 0x17: {                                         /* Link Key Request */
        if (pl < 6) break;
        const uint8_t *a = p;
        int i = bthost_find(a);
        if (!pairing_this(a) && i >= 0 && g_dev[i].have_key) {
            uint8_t q[22]; memcpy(q, a, 6); memcpy(q + 6, g_dev[i].key, 16);
            bt_hci_queue(OP_LINK_KEY_REPLY, q, 22);
        } else reply_addr(OP_LINK_KEY_NEG, a);          /* pairing: a new key */
        break;
    }
    case 0x18: {                                         /* Link Key Notification */
        if (pl < 23) break;
        const uint8_t *a = p;
        if (pairing_this(a)) { memcpy(g_pj.key, p + 6, 16); g_pj.key_type = p[22]; g_pj.have_key = 1; }
        int i = bthost_find(a);
        if (i >= 0) { memcpy(g_dev[i].key, p + 6, 16); g_dev[i].key_type = p[22]; g_dev[i].have_key = 1; store_save(); }
        break;
    }
    case 0x31: {                                         /* IO Capability Request */
        if (pl < 6) break;
        const uint8_t *a = p;
        if (!pairing_this(a) && bthost_find(a) < 0) {
            uint8_t q[7]; memcpy(q, a, 6); q[6] = 0x18;  /* pairing not allowed */
            bt_hci_queue(OP_IO_CAP_NEG, q, 7);
            break;
        }
        /* we can show a number and say yes: a keyboard then gets a
           passkey to type, a mouse "Just Works". Bonding, and
           protection against a listener (MITM) where the device can. */
        uint8_t q[9]; memcpy(q, a, 6);
        q[6] = IO_DISPLAY_YESNO; q[7] = 0; q[8] = g_pj.kind == BTK_KEYBOARD ? 0x05 : 0x04;
        bt_hci_queue(OP_IO_CAP_REPLY, q, 9);
        break;
    }
    case 0x32:                                           /* IO Capability Response: theirs */
        if (pl >= 9 && pairing_this(p)) g_pj.remote_io = p[6];
        break;
    case 0x33: {                                         /* User Confirmation Request */
        if (pl < 10) break;
        if (!pairing_this(p)) { reply_addr(0x042D, p); break; }      /* negative */
        if (g_pj.remote_io == IO_DISPLAY_YESNO) say("Check that %s shows %s.", dev_name(-1, p), six(r32(p + 6)));
        reply_addr(OP_USER_CONFIRM, p);
        break;
    }
    case 0x34:                                           /* User Passkey Request: we have no keypad here */
        if (pl >= 6) reply_addr(OP_PASSKEY_NEG, p);
        break;
    case 0x3B:                                           /* User Passkey Notification */
        if (pl >= 10 && pairing_this(p)) say("Type %s on the keyboard, then press Enter.", six(r32(p + 6)));
        break;
    case 0x36:                                           /* Simple Pairing Complete */
        if (pl >= 7 && p[0] != 0 && pairing_this(p + 1)) pj_fail("the device turned the pairing down.");
        break;
    default: break;
    }
}

/* ── the controller came up, went away ────────────────────────────── */
void bthost_up(void)
{
    static const uint8_t one = 1, page = 0x02;
    static const uint8_t mask2[8] = { 0 };
    store_load();
    memset(g_conn, 0, sizeof g_conn);
    g_acl_free = 1; g_txh = g_txt = 0;
    g_up = 1;
    bt_hci_queue(OP_READ_BUFFER, 0, 0);
    bt_hci_queue(OP_SSP_MODE, &one, 1);                  /* Secure Simple Pairing on */
    bt_hci_queue(OP_SCAN_ENABLE, &page, 1);              /* paired devices may call us; we are not discoverable */
    (void)mask2;
    g_li = 0;
    le_rearm();                                          /* paired LE devices: listen for them */
}

void bthost_down(void)
{
    for (int i = 0; i < MAXCONN; i++) if (g_conn[i].used) conn_free(&g_conn[i]);
    g_up = 0;
    g_li = 0;
    if (g_pj.stage != PJ_IDLE && g_pj.stage != PJ_DONE) { g_pj.stage = PJ_DONE; g_pj.result = -1; say("Bluetooth went off."); }
}

static void leds_tick(void);     /* at the end: it speaks LE too */
void bthost_tick(void)
{
    if (g_pj.stage != PJ_IDLE && g_pj.stage != PJ_DONE && boot_ms() - g_pj.t0 > 45000u)
        pj_fail("it took too long. Is it in pairing mode?");
    leds_tick();
    acl_flush();
    av_tick();
}

/* ── what the `bt` command and the panels ask ─────────────────────── */
static int call(const uint8_t addr[6])
{
    conn_t *c = conn_new(0xFFFF, addr, 0);               /* handle filled in by Connection Complete */
    if (!c) return -1;
    c->ours = 1;
    uint8_t q[13];
    memcpy(q, addr, 6);
    w16(q + 6, 0xCC18);                                  /* DM1/DH1/DM3/DH3/DM5/DH5 */
    q[8] = 0x01; q[9] = 0;                               /* page scan repetition R1 */
    w16(q + 10, 0);                                      /* clock offset unknown */
    q[12] = 0x01;                                        /* role switch allowed */
    return bt_hci_queue(OP_CREATE_CONN, q, 13);
}

int bthost_pair(const uint8_t addr[6], int le, int addr_type, int kind, const char *name)
{
    if (!g_up) return -1;
    if (g_pj.stage != PJ_IDLE && g_pj.stage != PJ_DONE) return -2;
    memset(&g_pj, 0, sizeof g_pj);
    memcpy(g_pj.addr, addr, 6);
    g_pj.le = (uint8_t)le; g_pj.addr_type = (uint8_t)addr_type; g_pj.kind = (uint8_t)kind;
    if (name) { strncpy(g_pj.name, name, sizeof g_pj.name - 1); g_pj.name[sizeof g_pj.name - 1] = 0; }
    g_pj.t0 = boot_ms();
    g_pj.stage = PJ_CONNECTING;
    say("Connecting to %s ...", g_pj.name[0] ? g_pj.name : bt_addr_str(addr));
    if (le) {
        conn_t *c = by_addr(addr);
        if (c) { uint8_t q[3]; w16(q, c->handle); q[2] = 0x13; bt_hci_queue(OP_DISCONNECT, q, 3); }   /* pair afresh */
        if (le_pair_begin() < 0) { pj_fail("another LE connection is being made."); return -2; }
        return 0;
    }
    conn_t *c = by_addr(addr);
    if (c && c->handle != 0xFFFF) {                     /* already linked: pair on it */
        g_pj.stage = PJ_SECURING; c->ours = 1; c->auth_asked = 0;
        secure(c);
        return 0;
    }
    if (call(addr) < 0) { pj_fail("no room for another connection."); return -1; }
    return 0;
}

int bthost_pair_state(void) { return g_pj.stage == PJ_DONE ? g_pj.result : g_pj.stage == PJ_IDLE ? -1 : 0; }
void bthost_pair_cancel(void) { pj_fail("cancelled."); }

int bthost_count(void)
{
    int n = 0;
    for (int i = 0; i < BTH_MAXDEV; i++) if (g_dev[i].used) n++;
    return n;
}
static int nth(int k)
{
    for (int i = 0; i < BTH_MAXDEV; i++) if (g_dev[i].used && k-- == 0) return i;
    return -1;
}
int bthost_device(int k, char *name, int cap, int *kind, int *connected, const uint8_t **addr, int *le)
{
    int i = nth(k);
    if (i < 0) return 0;
    const bdev_t *d = &g_dev[i];
    if (name) { strncpy(name, d->name[0] ? d->name : bt_addr_str(d->addr), (size_t)cap - 1); name[cap - 1] = 0; }
    if (kind) *kind = d->kind;
    if (le) *le = d->le;
    if (addr) *addr = d->addr;
    if (connected) { conn_t *c = by_addr(d->addr); *connected = c && c->hid_up; }
    return 1;
}
int bthost_connect(int k)
{
    int i = nth(k);
    if (i < 0 || !g_up) return -1;
    if (by_addr(g_dev[i].addr)) return 0;
    if (g_dev[i].le) {                                   /* LE devices are not called: they are listened for */
        le_rearm();
        say("Move %s or press a key on it: it connects when it wakes up.", dev_name(i, g_dev[i].addr));
        return 0;
    }
    say("Calling %s ...", dev_name(i, g_dev[i].addr));
    return call(g_dev[i].addr);
}
int bthost_disconnect(int k)
{
    int i = nth(k);
    if (i < 0) return -1;
    conn_t *c = by_addr(g_dev[i].addr);
    if (!c || c->handle == 0xFFFF) return -1;
    uint8_t q[3]; w16(q, c->handle); q[2] = 0x13;
    return bt_hci_queue(OP_DISCONNECT, q, 3);
}
int bthost_forget(int k)
{
    int i = nth(k);
    if (i < 0) return -1;
    conn_t *c = by_addr(g_dev[i].addr);
    if (c && c->handle != 0xFFFF) {
        if (c->intr.st == CH_OPEN) { uint8_t u = 0x15; l2_send(c, c->ctrl.rcid, &u, 1); }   /* virtual cable unplug */
        uint8_t q[3]; w16(q, c->handle); q[2] = 0x13;
        bt_hci_queue(OP_DISCONNECT, q, 3);
    }
    say("Forgot %s.", dev_name(i, g_dev[i].addr));
    int was_le = g_dev[i].le;
    memset(&g_dev[i], 0, sizeof g_dev[i]);
    store_save();
    if (was_le && g_li == 2) { g_li_cancelling = 1; bt_hci_queue(0x200E, 0, 0); }   /* listen again without it */
    return 0;
}
int bthost_connected_count(void)
{
    int n = 0;
    for (int i = 0; i < MAXCONN; i++) if (g_conn[i].used && g_conn[i].hid_up) n++;
    return n;
}

#include "bthost_le.inc"
#include "bta2dp.inc"

/* a failed LE pairing that was still connecting: stop the controller trying */
static void le_pj_failed(void)
{
    if (g_li == LI_DIRECT && !g_li_cancelling) { g_li_cancelling = 1; g_li_want_direct = 0; bt_hci_queue(OP_LE_CREATE_CANCEL, 0, 0); }
}

/* v0.9.21.1: the Caps Lock light of a Bluetooth keyboard: the boot protocol's
   output report, one byte with Caps Lock in bit 1. Classic: DATA, output
   (A2) on the interrupt channel with report id 1. LE: the characteristic
   Boot Keyboard Output Report (2A32), written without an answer. */
static void leds_tick(void)
{
    extern int kbd_caps(void), kbd_num(void);
    uint8_t want = (uint8_t)((kbd_caps() ? 0x02 : 0x00) | (kbd_num() ? 0x01 : 0x00));
    for (int i = 0; i < MAXCONN; i++) {
        conn_t *c = &g_conn[i];
        if (!c->used || !c->hid_up || c->leds == want) continue;
        c->leds = want;
        if ((c->dev >= 0 ? g_dev[c->dev].kind : g_pj.kind) == BTK_MOUSE) continue;
        if (c->le) {
            int k = ch_find(c, 0x2A32);
            if (k < 0) continue;
            uint8_t q[4]; q[0] = 0x52; w16(q + 1, c->g.ch[k].val); q[3] = want;
            att_send(c, q, 4);
        } else if (c->intr.st == CH_OPEN) {
            uint8_t q[3] = { 0xA2, 0x01, want };
            l2_send(c, c->intr.rcid, q, 3);
        }
    }
}

/* usb/bthost_le.inc -- v0.9.20.2: Bluetooth LE mice and keyboards.
   Included by usb/bthost.c (it shares the connections, the saved
   devices and the messages).

   Many mice and keyboards made since about 2018 (Logitech MX, most
   "Bluetooth 5" ones) are Bluetooth LE only. For them:

     connect   LE Create Connection to the address the scan saw. Later,
               a paired LE device does not call us -- it advertises when
               it wakes up -- so while one is paired and away, the
               controller is left "initiating" with its filter accept
               list: it connects the moment one of them is heard.
     pairing   the Security Manager (L2CAP CID 6), LE legacy pairing:
               Just Works for a mouse, a six-digit passkey shown here
               and typed on a keyboard. The confirm and key functions
               (c1, s1) are AES-128 (BearSSL). The device then hands
               over its long-term key, which is saved, so the next
               connection is encrypted with no questions.
     HID       over GATT (the Attribute Protocol on CID 4): find the HID
               service (1812), its characteristics, put it in BOOT
               protocol, and switch notifications on for the boot mouse
               (2A33) or boot keyboard (2A22) input. Every notification
               is a boot report, which goes to usb/hid.c as before.

   Not here yet: LE Secure Connections (a device that insists on it says
   so and pairing fails with that message), devices that change their
   address for privacy (resolvable private addresses), and the report
   protocol (a device without the boot layout). */
#include "../third_party/bearssl/inc/bearssl_block.h"
extern uint32_t entropy_u32(void);
extern const uint8_t *bt_local_addr(void);

#define OP_LE_CREATE_CONN    0x200D
#define OP_LE_CREATE_CANCEL  0x200E
#define OP_LE_CLEAR_ACCEPT   0x2010
#define OP_LE_ADD_ACCEPT     0x2011
#define OP_LE_CONN_UPDATE    0x2013
#define OP_LE_START_ENC      0x2019
#define OP_LE_LTK_NEG        0x201B

/* the controller's one LE "initiating" slot */
enum { LI_NONE, LI_DIRECT, LI_BACKGROUND };
static int      g_li;                /* what it is doing now          */
static int      g_li_cancelling;     /* a cancel is on its way        */
static int      g_li_want_direct;    /* after the cancel: call g_pj   */

/* ── AES-128 as the Security Manager wants it: keys and data most
   significant byte FIRST, while everything on the air is least
   significant first (Core 5.3 vol 3 part H 2.2.1) ───────────────── */
static void swap16(uint8_t *d, const uint8_t *s) { for (int i = 0; i < 16; i++) d[i] = s[15 - i]; }
static void smp_e(const uint8_t k[16], uint8_t r[16])
{
    uint8_t kk[16], d[16], iv[16];
    br_aes_ct_cbcenc_keys c;
    swap16(kk, k); swap16(d, r);
    memset(iv, 0, 16);
    br_aes_ct_cbcenc_init(&c, kk, 16);
    br_aes_ct_cbcenc_run(&c, iv, d, 16);      /* one block, zero IV: plain AES */
    swap16(r, d);
}
/* c1: the confirm value (2.2.3) */
static void smp_c1(const uint8_t k[16], const uint8_t r[16], const uint8_t preq[7], const uint8_t pres[7],
                   uint8_t iat, const uint8_t ia[6], uint8_t rat, const uint8_t ra[6], uint8_t out[16])
{
    uint8_t p1[16], p2[16];
    p1[0] = iat; p1[1] = rat; memcpy(p1 + 2, preq, 7); memcpy(p1 + 9, pres, 7);
    memcpy(p2, ra, 6); memcpy(p2 + 6, ia, 6); memset(p2 + 12, 0, 4);
    for (int i = 0; i < 16; i++) out[i] = r[i] ^ p1[i];
    smp_e(k, out);
    for (int i = 0; i < 16; i++) out[i] ^= p2[i];
    smp_e(k, out);
}
/* s1: the short-term key (2.2.4): the low halves of the two randoms */
static void smp_s1(const uint8_t k[16], const uint8_t r1[16], const uint8_t r2[16], uint8_t out[16])
{
    memcpy(out, r2, 8); memcpy(out + 8, r1, 8);
    smp_e(k, out);
}

/* ── sending ───────────────────────────────────────────────────────── */
static void smp_send(conn_t *c, const uint8_t *d, int n) { l2_send(c, 0x0006, d, n); }
static void att_send(conn_t *c, const uint8_t *d, int n) { l2_send(c, 0x0004, d, n); }

static void le_create(const uint8_t *addr, int atype, int accept_list)
{
    uint8_t q[25];
    w16(q, 0x0060); w16(q + 2, 0x0030);                 /* scan 60 ms, window 30 ms */
    q[4] = accept_list ? 1 : 0;
    q[5] = (uint8_t)atype;
    if (addr) memcpy(q + 6, addr, 6); else memset(q + 6, 0, 6);
    q[12] = 0;                                          /* our public address */
    w16(q + 13, 0x0006); w16(q + 15, 0x000C);           /* 7.5 to 15 ms: a mouse wants it quick */
    w16(q + 17, 0);                                     /* no latency */
    w16(q + 19, 0x00C8);                                /* gone after 2 s silent */
    w16(q + 21, 0); w16(q + 23, 0);
    bt_hci_queue(OP_LE_CREATE_CONN, q, 25);
    g_li = accept_list ? LI_BACKGROUND : LI_DIRECT;
}

static int le_wanted(void)
{
    for (int i = 0; i < BTH_MAXDEV; i++)
        if (g_dev[i].used && g_dev[i].le && g_dev[i].have_key && !by_addr(g_dev[i].addr)) return 1;
    return 0;
}

/* leave the controller listening for the paired LE devices that are
   away, if there are any and nothing else needs the slot */
static void le_rearm(void)
{
    if (!g_up || g_li != LI_NONE || g_li_cancelling) return;
    if (g_pj.stage != PJ_IDLE && g_pj.stage != PJ_DONE && g_pj.le) return;
    if (!le_wanted()) return;
    bt_hci_queue(OP_LE_CLEAR_ACCEPT, 0, 0);
    for (int i = 0; i < BTH_MAXDEV; i++) {
        bdev_t *d = &g_dev[i];
        if (!d->used || !d->le || !d->have_key || by_addr(d->addr)) continue;
        uint8_t q[7]; q[0] = d->addr_type; memcpy(q + 1, d->addr, 6);
        bt_hci_queue(OP_LE_ADD_ACCEPT, q, 7);
    }
    le_create(0, 0, 1);
    klog(KLOG_INFO, "bt: listening for paired LE devices");
}

/* `bt scan` and the controller's initiating state do not mix on every
   controller: btusb.c stops it (with its own command) and asks again after */
int bthost_le_initiating(void) { return g_li != LI_NONE && !g_li_cancelling; }
void bthost_le_stopped(void) { g_li = LI_NONE; g_li_cancelling = 0; }
void bthost_le_rearm(void) { le_rearm(); }

/* ── pairing: the Security Manager, as the initiator ──────────────── */
enum { SM_NONE, SM_REQ, SM_CONFIRM, SM_RANDOM, SM_ENCRYPTING, SM_KEYS, SM_DONE };

static void smp_fail(conn_t *c, uint8_t reason, const char *why)
{
    uint8_t f[2] = { 0x05, reason };
    smp_send(c, f, 2);
    c->sm = SM_NONE;
    if (pairing_this(c->addr)) pj_fail(why);
}

static void smp_start(conn_t *c)
{
    uint8_t *q = c->preq;
    q[0] = 0x01;
    q[1] = IO_DISPLAY_YESNO;
    q[2] = 0;                                           /* no out-of-band data */
    q[3] = g_pj.kind == BTK_KEYBOARD ? 0x05 : 0x01;     /* bonding (+ MITM for a keyboard) */
    q[4] = 16;
    q[5] = 0x00;                                        /* we hand over nothing */
    q[6] = 0x01;                                        /* it hands over its LTK */
    smp_send(c, q, 7);
    c->sm = SM_REQ;
}

static void smp_send_confirm(conn_t *c)
{
    uint8_t m[17];
    for (int i = 0; i < 16; i += 4) { uint32_t v = entropy_u32(); memcpy(c->mrand + i, &v, 4); }
    m[0] = 0x03;
    smp_c1(c->tk, c->mrand, c->preq, c->pres, 0, bt_local_addr(), c->addr_type, c->addr, m + 1);
    smp_send(c, m, 17);
    c->sm = SM_CONFIRM;
}

static void le_save(conn_t *c)
{
    int i = dev_add(c->addr, 1, c->addr_type, g_pj.kind, g_pj.name);
    memcpy(g_dev[i].key, c->ltk, 16); memcpy(g_dev[i].ediv, c->ediv, 2); memcpy(g_dev[i].rand, c->rnd, 8);
    g_dev[i].have_key = c->keys == 3;
    store_save();
    c->dev = i;
}

static void gatt_start(conn_t *c);

static void smp_in(conn_t *c, const uint8_t *d, int n)
{
    if (n < 1) return;
    switch (d[0]) {
    case 0x02:                                          /* Pairing Response */
        if (c->sm != SM_REQ || n < 7) break;
        memcpy(c->pres, d, 7);
        memset(c->tk, 0, 16);
        /* passkey: it can type and one side wants protection: we show it */
        if ((d[3] & 0x04 || c->preq[3] & 0x04) && (d[1] == 0x02 || d[1] == 0x04)) {
            uint32_t pk = entropy_u32() % 1000000u;
            c->tk[0] = (uint8_t)pk; c->tk[1] = (uint8_t)(pk >> 8); c->tk[2] = (uint8_t)(pk >> 16);
            say("Type %s on the keyboard, then press Enter.", six(pk));
        }
        if (d[4] < 7) { smp_fail(c, 0x06, "its key would be too short."); break; }
        smp_send_confirm(c);
        break;
    case 0x03:                                          /* Pairing Confirm: theirs */
        if (c->sm != SM_CONFIRM || n < 17) break;
        memcpy(c->sconfirm, d + 1, 16);
        { uint8_t m[17]; m[0] = 0x04; memcpy(m + 1, c->mrand, 16); smp_send(c, m, 17); }
        c->sm = SM_RANDOM;
        break;
    case 0x04: {                                        /* Pairing Random: theirs */
        if (c->sm != SM_RANDOM || n < 17) break;
        uint8_t chk[16], stk[16];
        smp_c1(c->tk, d + 1, c->preq, c->pres, 0, bt_local_addr(), c->addr_type, c->addr, chk);
        if (memcmp(chk, c->sconfirm, 16)) { smp_fail(c, 0x04, "the passkey was not right."); break; }
        smp_s1(c->tk, d + 1, c->mrand, stk);
        uint8_t q[28]; w16(q, c->handle); memset(q + 2, 0, 10); memcpy(q + 12, stk, 16);
        bt_hci_queue(OP_LE_START_ENC, q, 28);
        c->sm = SM_ENCRYPTING;
        break;
    }
    case 0x05:                                          /* Pairing Failed */
        c->sm = SM_NONE;
        if (pairing_this(c->addr))
            pj_fail(n >= 2 && (d[1] == 0x03 || d[1] == 0x0C) ?
                    "it insists on LE Secure Connections, which comes in the next update." :
                    n >= 2 && d[1] == 0x04 ? "the passkey was not right." :
                    n >= 2 && d[1] == 0x05 ? "it does not allow pairing now. Put it in pairing mode." :
                    "it turned the pairing down.");
        break;
    case 0x06:                                          /* Encryption Information: its LTK */
        if (n >= 17) { memcpy(c->ltk, d + 1, 16); c->keys |= 1; }
        break;
    case 0x07:                                          /* Central Identification */
        if (n >= 11) {
            memcpy(c->ediv, d + 1, 2); memcpy(c->rnd, d + 3, 8); c->keys |= 2;
            if (c->keys == 3 && pairing_this(c->addr)) le_save(c);
        }
        break;
    case 0x0B:                                          /* Security Request: it wants encryption */
        if (c->sm != SM_NONE || c->encrypted) break;
        if (c->dev >= 0 && g_dev[c->dev].have_key && !pairing_this(c->addr)) {
            uint8_t q[28]; w16(q, c->handle);
            memcpy(q + 2, g_dev[c->dev].rand, 8); memcpy(q + 10, g_dev[c->dev].ediv, 2); memcpy(q + 12, g_dev[c->dev].key, 16);
            bt_hci_queue(OP_LE_START_ENC, q, 28);
            c->sm = SM_ENCRYPTING;
        } else if (pairing_this(c->addr)) smp_start(c);
        else { uint8_t f[2] = { 0x05, 0x05 }; smp_send(c, f, 2); }
        break;
    default: {
        uint8_t f[2] = { 0x05, 0x07 };                  /* command not supported */
        smp_send(c, f, 2);
    }
    }
}

/* encryption is on (event 0x08 or a key refresh) */
static void le_encrypted(conn_t *c)
{
    c->encrypted = 1;
    if (pairing_this(c->addr)) {
        g_pj.stage = PJ_CHANNELS;
        c->sm = SM_KEYS;                                /* the keys follow by themselves */
    } else c->sm = SM_DONE;
    gatt_start(c);
}

/* ── HID over GATT ─────────────────────────────────────────────────── */
enum { G_NONE, G_SVC, G_CHR, G_DSC, G_SUB, G_UP };

static void att_find_svc(conn_t *c)
{
    uint8_t q[9] = { 0x06, 0x01, 0x00, 0xFF, 0xFF, 0x00, 0x28, 0x12, 0x18 };   /* primary service 1812 */
    att_send(c, q, 9);
    c->g.st = G_SVC;
}
static void att_read_chars(conn_t *c)
{
    uint8_t q[7]; q[0] = 0x08; w16(q + 1, c->g.cur); w16(q + 3, c->g.e); w16(q + 5, 0x2803);
    att_send(c, q, 7);
    c->g.st = G_CHR;
}
static int ch_find(conn_t *c, uint16_t uuid)
{
    for (int i = 0; i < c->g.nch; i++) if (c->g.ch[i].uuid == uuid) return i;
    return -1;
}
static uint16_t ch_end(conn_t *c, int i) { return i + 1 < c->g.nch ? (uint16_t)(c->g.ch[i + 1].decl - 1) : c->g.e; }

/* the next characteristic to subscribe to, from index `from` */
static int want_next(conn_t *c, int from)
{
    int kind = c->dev >= 0 ? g_dev[c->dev].kind : g_pj.kind;
    for (int i = from; i < c->g.nch; i++) {
        uint16_t u = c->g.ch[i].uuid;
        if (u == 0x2A33 && kind != BTK_KEYBOARD) return i;
        if (u == 0x2A22 && kind != BTK_MOUSE) return i;
    }
    return -1;
}
static void att_find_cccd(conn_t *c)
{
    int i = c->g.ci;
    uint8_t q[5]; q[0] = 0x04; w16(q + 1, (uint16_t)(c->g.ch[i].val + 1)); w16(q + 3, ch_end(c, i));
    att_send(c, q, 5);
    c->g.st = G_DSC;
}
static void le_hid_up(conn_t *c)
{
    c->g.st = G_UP;
    c->hid_up = 1;
    int kind = c->dev >= 0 ? g_dev[c->dev].kind : g_pj.kind;
    if (kind != BTK_KEYBOARD) hid_feed_mouse_attach();
    if (pairing_this(c->addr)) {
        if (c->dev < 0) le_save(c);
        if (c->keys != 3) {                             /* no LTK came: it can't reconnect */
            klog(KLOG_WARN, "bt: %s gave no long-term key (%u)", bt_addr_str(c->addr), c->keys);
            say("Connected to %s, but it gave no key to reconnect with: pair it again next time.", dev_name(c->dev, c->addr));
        } else say("Paired and connected: %s.", dev_name(c->dev, c->addr));
        g_pj.stage = PJ_DONE; g_pj.result = 1;
    } else say("Connected: %s.", dev_name(c->dev, c->addr));
    le_rearm();
}
static void att_subscribe(conn_t *c)
{
    int i = c->g.ci;
    if (!c->g.ch[i].cccd) {                             /* nothing to switch on: skip it */
        int nx = want_next(c, i + 1);
        if (nx < 0) { le_hid_up(c); return; }
        c->g.ci = nx; att_find_cccd(c); return;
    }
    uint8_t q[5]; q[0] = 0x12; w16(q + 1, c->g.ch[i].cccd); q[3] = 0x01; q[4] = 0x00;   /* notifications on */
    att_send(c, q, 5);
    c->g.st = G_SUB;
}
static void gatt_fail(conn_t *c, const char *why)
{
    c->g.st = G_NONE;
    if (pairing_this(c->addr)) pj_fail(why);
    else say("%s connected but %s", dev_name(c->dev, c->addr), why);
}
static void gatt_chars_done(conn_t *c)
{
    int i = want_next(c, 0);
    if (i < 0) { gatt_fail(c, "it does not offer the standard mouse or keyboard layout (boot protocol)."); return; }
    int pm = ch_find(c, 0x2A4E);
    if (pm >= 0) { uint8_t q[4]; q[0] = 0x52; w16(q + 1, c->g.ch[pm].val); q[3] = 0x00; att_send(c, q, 4); }  /* boot protocol */
    c->g.ci = i;
    att_find_cccd(c);
}
static void gatt_start(conn_t *c)
{
    if (c->g.st != G_NONE) return;
    memset(&c->g, 0, sizeof c->g);
    att_find_svc(c);
}

static void att_error_rsp(conn_t *c, uint8_t op, uint16_t h, uint8_t err)
{
    uint8_t q[5]; q[0] = 0x01; q[1] = op; w16(q + 2, h); q[4] = err;
    att_send(c, q, 5);
}

static void att_in(conn_t *c, const uint8_t *d, int n)
{
    if (n < 1) return;
    uint8_t op = d[0];
    switch (op) {
    case 0x1B: case 0x1D: {                             /* notification, indication */
        if (op == 0x1D) { uint8_t cf = 0x1E; att_send(c, &cf, 1); }
        if (n < 3 || c->g.st != G_UP) break;
        uint16_t h = r16(d + 1);
        const uint8_t *v = d + 3; int vl = n - 3;
        int i;
        for (i = 0; i < c->g.nch && c->g.ch[i].val != h; i++) ;
        if (i >= c->g.nch) break;
        if (c->g.ch[i].uuid == 0x2A33 && vl >= 3) hid_feed_mouse(v, vl);
        else if (c->g.ch[i].uuid == 0x2A22 && vl >= 8) hid_feed_keyboard(c->kslot, v);
        break;
    }
    case 0x01: {                                        /* Error Response */
        if (n < 5) break;
        uint8_t rop = d[1], err = d[4];
        if (rop == 0x06 && c->g.st == G_SVC) { gatt_fail(c, "it is not a mouse or keyboard (no HID service)."); break; }
        if (rop == 0x08 && c->g.st == G_CHR) { gatt_chars_done(c); break; }      /* attribute not found: the end */
        if (rop == 0x04 && c->g.st == G_DSC) { att_subscribe(c); break; }        /* no descriptors: skip */
        if (rop == 0x12 && c->g.st == G_SUB) {
            if (err == 0x05 || err == 0x0F) { klog(KLOG_WARN, "bt: CCCD write needs encryption (%2x)", err); }
            int nx = want_next(c, c->g.ci + 1);
            if (nx < 0) le_hid_up(c); else { c->g.ci = nx; att_find_cccd(c); }
            break;
        }
        break;
    }
    case 0x07:                                          /* Find By Type Value Response */
        if (c->g.st != G_SVC || n < 5) break;
        c->g.s = r16(d + 1); c->g.e = r16(d + 3);
        c->g.cur = c->g.s; c->g.nch = 0;
        att_read_chars(c);
        break;
    case 0x09: {                                        /* Read By Type Response: characteristics */
        if (c->g.st != G_CHR || n < 2) break;
        int len = d[1];
        uint16_t last = c->g.cur;
        if (len < 7) { gatt_chars_done(c); break; }
        for (int o = 2; o + len <= n; o += len) {
            uint16_t decl = r16(d + o), val = r16(d + o + 3);
            uint16_t uuid = len == 7 ? r16(d + o + 5) : 0;   /* 128-bit ones are not ours */
            last = decl;
            if (c->g.nch < GCH) {
                c->g.ch[c->g.nch].decl = decl; c->g.ch[c->g.nch].val = val;
                c->g.ch[c->g.nch].uuid = uuid; c->g.ch[c->g.nch].cccd = 0;
                c->g.nch++;
            }
        }
        if (last >= c->g.e || last == 0xFFFF) { gatt_chars_done(c); break; }
        c->g.cur = (uint16_t)(last + 1);
        att_read_chars(c);
        break;
    }
    case 0x05: {                                        /* Find Information Response */
        if (c->g.st != G_DSC || n < 2) break;
        if (d[1] == 1)                                  /* 16-bit uuids */
            for (int o = 2; o + 4 <= n; o += 4)
                if (r16(d + o + 2) == 0x2902) { c->g.ch[c->g.ci].cccd = r16(d + o); break; }
        att_subscribe(c);
        break;
    }
    case 0x13: {                                        /* Write Response */
        if (c->g.st != G_SUB) break;
        int nx = want_next(c, c->g.ci + 1);
        if (nx < 0) le_hid_up(c); else { c->g.ci = nx; att_find_cccd(c); }
        break;
    }
    /* what the device asks of us: we serve nothing */
    case 0x02: { uint8_t q[3] = { 0x03, 23, 0 }; att_send(c, q, 3); break; }   /* MTU: the default */
    case 0x04: case 0x06: case 0x08: case 0x0A: case 0x0C: case 0x10:
        att_error_rsp(c, op, n >= 3 ? r16(d + 1) : 0, 0x0A);                  /* attribute not found */
        break;
    case 0x12: case 0x16: case 0x18: att_error_rsp(c, op, n >= 3 ? r16(d + 1) : 0, 0x06); break;
    default: break;
    }
}

/* the LE signalling channel: a device asking for other connection
   timings is told yes, and the controller asked to use them */
static void le_signal(conn_t *c, const uint8_t *p, int n)
{
    if (n < 4) return;
    uint8_t code = p[0], id = p[1];
    int len = r16(p + 2);
    if (4 + len > n) return;
    const uint8_t *d = p + 4;
    if (code == 0x12 && len >= 8) {
        uint8_t r[2] = { 0, 0 };
        uint8_t b[6] = { 0x13, id, 2, 0, r[0], r[1] };
        l2_send(c, 0x0005, b, 6);
        uint8_t q[14]; w16(q, c->handle); memcpy(q + 2, d, 8); w16(q + 10, 0); w16(q + 12, 0);
        bt_hci_queue(OP_LE_CONN_UPDATE, q, 14);
    } else if (code != 0x01 && code != 0x13) {
        uint8_t b[6] = { 0x01, id, 2, 0, 0, 0 };        /* command not understood */
        l2_send(c, 0x0005, b, 6);
    }
}

static void le_frame(conn_t *c, uint16_t cid, const uint8_t *d, int len)
{
    if (cid == 0x0004) att_in(c, d, len);
    else if (cid == 0x0005) le_signal(c, d, len);
    else if (cid == 0x0006) smp_in(c, d, len);
}

/* ── LE events ─────────────────────────────────────────────────────── */
static void le_conn_complete(const uint8_t *p, int pl)
{
    if (pl < 19) return;
    uint8_t st = p[1];
    uint16_t h = r16(p + 2);
    uint8_t atype = p[5];
    const uint8_t *a = p + 6;
    int was = g_li;
    g_li = LI_NONE; g_li_cancelling = 0;
    if (st != 0) {
        if (st == 0x02 && g_li_want_direct) {           /* our cancel: now the one being paired */
            g_li_want_direct = 0;
            le_create(g_pj.addr, g_pj.addr_type, 0);
            return;
        }
        if (was == LI_DIRECT && g_pj.stage == PJ_CONNECTING && g_pj.le)
            pj_fail(st == 0x3E || st == 0x08 ? "it did not answer. Is it switched on, in pairing mode, and close by?"
                                             : "the connection failed.");
        klog(KLOG_INFO, "bt: LE connection ended before it began: %2x", st);
        le_rearm();
        return;
    }
    if (p[4] != 0) klog(KLOG_WARN, "bt: LE connection with us as peripheral");
    conn_t *c = conn_new(h, a, 1);
    if (!c) { uint8_t q[3]; w16(q, h); q[2] = 0x13; bt_hci_queue(OP_DISCONNECT, q, 3); return; }
    c->addr_type = atype; c->ours = 1;
    klog(KLOG_INFO, "bt: LE connected to %s, handle %3x", bt_addr_str(a), h);
    if (pairing_this(a)) { g_pj.stage = PJ_SECURING; smp_start(c); }
    else if (c->dev >= 0 && g_dev[c->dev].have_key) {
        uint8_t q[28]; w16(q, h);
        memcpy(q + 2, g_dev[c->dev].rand, 8); memcpy(q + 10, g_dev[c->dev].ediv, 2); memcpy(q + 12, g_dev[c->dev].key, 16);
        bt_hci_queue(OP_LE_START_ENC, q, 28);
        c->sm = SM_ENCRYPTING;
    }
    le_rearm();                                         /* others may still be away */
}

static void le_meta(const uint8_t *p, int pl)
{
    if (pl < 1) return;
    if (p[0] == 0x01) le_conn_complete(p, pl);
    else if (p[0] == 0x05 && pl >= 3) {                 /* LTK Request: only for a peripheral, which we are not */
        uint8_t q[2]; w16(q, r16(p + 1));
        bt_hci_queue(OP_LE_LTK_NEG, q, 2);
    }
}

/* pairing an LE device: called from bthost_pair */
static int le_pair_begin(void)
{
    if (g_li == LI_DIRECT) return -2;
    if (g_li == LI_BACKGROUND) {
        g_li_want_direct = 1; g_li_cancelling = 1;
        bt_hci_queue(OP_LE_CREATE_CANCEL, 0, 0);
        return 0;
    }
    le_create(g_pj.addr, g_pj.addr_type, 0);
    return 0;
}

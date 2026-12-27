/* tests/test_bthost.c -- v0.9.20.2: usb/bthost.c, Bluetooth steps 2 and 3,
 * against a pretend controller with a mouse and a keyboard in range.
 *
 * QEMU has no Bluetooth, so this is where pairing runs before the HP:
 *
 *   - a mouse, Secure Simple Pairing "Just Works": we call, ask for
 *     authentication, have no key, say what we can do (show a number,
 *     say yes), confirm, keep the link key it makes, switch encryption
 *     on, open HID control and interrupt with L2CAP (configuration both
 *     ways), put it in boot protocol -- and its reports move the pointer
 *   - the key is saved (.btdevs); after a restart the mouse calls us,
 *     we accept, give the saved key without asking anything, and it
 *     opens the channels itself
 *   - a stranger calling is turned away
 *   - a keyboard: the controller hands us a passkey, which is shown to
 *     be typed; its key reports arrive as keys
 *   - a device from before Bluetooth 2.1: PIN 0000 for a mouse
 *   - a device that does not answer: a clear failure, not a hang
 *   - an L2CAP frame split over two ACL packets, echo and information
 *     requests, forgetting a device */
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>

static int pass, fail;
#define CHECK(c, ...) do { if (c) pass++; else { fail++; printf("  FAIL %s:%d  ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ── kernel bits ── */
static uint32_t g_ms = 1000;
uint32_t boot_ms(void) { return g_ms; }
#include "../include/klog.h"
void klog(int level, const char *fmt, ...) { (void)level; (void)fmt; }
int klog_snprintf(char *b, int n, const char *fmt, ...)
{ va_list a; va_start(a, fmt); int r = vsnprintf(b, n, fmt, a); va_end(a); return r; }
const char *bt_addr_str(const uint8_t *a)
{
    static char s[4][18]; static int k; k = (k + 1) & 3;
    snprintf(s[k], 18, "%02X:%02X:%02X:%02X:%02X:%02X", a[5], a[4], a[3], a[2], a[1], a[0]);
    return s[k];
}

/* the file system: one file */
static char store[2048]; static int storen = -1, store_writes;
int vfs_read(const char *name, char *buf, uint32_t cap)
{ if (strcmp(name, ".btdevs") || storen < 0) return -1; int n = storen < (int)cap ? storen : (int)cap; memcpy(buf, store, n); return n; }
int vfs_write(const char *name, const char *d, uint32_t n)
{ if (strcmp(name, ".btdevs") || n > sizeof store) return -1; memcpy(store, d, n); storen = (int)n; store_writes++; return (int)n; }

/* input */
static uint8_t kbd_last[8]; static int kbd_reports, kbd_resets;
static uint8_t mouse_last[4]; static int mouse_reports, mouse_attached;
void hid_feed_keyboard(int slot, const uint8_t r[8]) { (void)slot; memcpy(kbd_last, r, 8); kbd_reports++; }
static int g_caps, g_num; int kbd_num(void) { return g_num; } int kbd_caps(void) { return g_caps; }          /* v0.9.21.1 */
void hid_feed_keyboard_reset(int slot) { (void)slot; kbd_resets++; }
void hid_feed_mouse(const uint8_t *r, int len) { memset(mouse_last, 0, 4); memcpy(mouse_last, r, len > 4 ? 4 : len); mouse_reports++; }
void hid_feed_mouse_attach(void) { mouse_attached = 1; }

/* ── the transport: what the host sends ── */
typedef struct { uint16_t op; uint8_t n; uint8_t p[40]; } cmd_t;
static cmd_t cmds[256]; static int ncmd, cmd_seen;
int bt_hci_queue(uint16_t op, const uint8_t *par, int plen)
{
    if (ncmd < 256) { cmds[ncmd].op = op; cmds[ncmd].n = (uint8_t)plen; if (plen) memcpy(cmds[ncmd].p, par, plen); ncmd++; }
    return 0;
}
static uint8_t acl_out[512][1100]; static int acl_outn[512], nacl, acl_seen;
int bt_acl_send(const uint8_t *p, int n)
{
    if (nacl < 512 && n <= 1100) { memcpy(acl_out[nacl], p, n); acl_outn[nacl] = n; nacl++; }
    return 0;
}

/* the mixer (kernel/sound.c): v0.9.20.4 headphones register as an output */
#include "../include/sound.h"
static const snd_out_t *snd_cur; static int snd_regs, snd_unregs;
int snd_register(const snd_out_t *o) { snd_cur = o; snd_regs++; if (o->start) o->start(); return 1; }
void snd_unregister(const snd_out_t *o) { if (snd_cur == o) { if (o->stop) o->stop(); snd_cur = 0; } snd_unregs++; }
#include "../usb/sbc.c"

static uint32_t ent = 0x12345678;
uint32_t entropy_u32(void) { ent = ent * 1103515245u + 12345u; return ent; }
static const uint8_t LOCAL[6] = { 0x89, 0x02, 0x66, 0x89, 0x2E, 0x28 };
const uint8_t *bt_local_addr(void) { return LOCAL; }

#include "../usb/bthost.c"

/* ── helpers to play the controller and the device ── */
static void ev(uint8_t code, const uint8_t *p, int n)
{
    uint8_t e[260]; e[0] = code; e[1] = (uint8_t)n; memcpy(e + 2, p, n);
    bthost_event(e, n + 2);
}
static void ev_addr(uint8_t code, const uint8_t *a) { ev(code, a, 6); }

/* the next command the host queued since the last look, of this op */
static const cmd_t *sent(uint16_t op)
{
    for (int i = cmd_seen; i < ncmd; i++) if (cmds[i].op == op) { cmd_seen = i + 1; return &cmds[i]; }
    return 0;
}
static int sent_any(uint16_t op) { for (int i = 0; i < ncmd; i++) if (cmds[i].op == op) return 1; return 0; }

/* the controller sent what it had: Number Of Completed Packets */
static int acl_done;
static void nocp(void)
{
    int k = nacl - acl_done;
    if (k <= 0) return;
    uint8_t p[5] = { 1, 0x0B, 0, (uint8_t)k, 0 };
    acl_done = nacl;
    uint8_t e[7] = { 0x13, 5 }; memcpy(e + 2, p, 5);
    bthost_event(e, 7);
}
/* the next L2CAP frame the host sent: cid, payload */
static const uint8_t *l2_next(uint16_t *cid, int *len, uint16_t *handle)
{
    if (acl_seen >= nacl) nocp();
    if (acl_seen >= nacl) return 0;
    const uint8_t *a = acl_out[acl_seen++];
    if (handle) *handle = (uint16_t)((a[0] | (a[1] << 8)) & 0x0FFF);
    *len = a[4] | (a[5] << 8);
    *cid = (uint16_t)(a[6] | (a[7] << 8));
    return a + 8;
}
/* the next signalling command of this code */
static const uint8_t *sig_next(uint8_t code, uint8_t *ident)
{
    uint16_t cid; int len;
    const uint8_t *d;
    while ((d = l2_next(&cid, &len, 0))) {
        if (cid == 1 && d[0] == code) { if (ident) *ident = d[1]; return d + 4; }
    }
    return 0;
}
/* the device sends an L2CAP frame */
static void dev_l2(uint16_t handle, uint16_t cid, const uint8_t *d, int n)
{
    uint8_t a[300];
    a[0] = (uint8_t)handle; a[1] = (uint8_t)(0x20 | (handle >> 8));
    a[2] = (uint8_t)(n + 4); a[3] = (uint8_t)((n + 4) >> 8);
    a[4] = (uint8_t)n; a[5] = (uint8_t)(n >> 8); a[6] = (uint8_t)cid; a[7] = (uint8_t)(cid >> 8);
    memcpy(a + 8, d, n);
    bthost_acl(a, n + 8);
}
static void dev_sig(uint16_t handle, uint8_t code, uint8_t ident, const uint8_t *d, int n)
{
    uint8_t b[64]; b[0] = code; b[1] = ident; b[2] = (uint8_t)n; b[3] = 0; memcpy(b + 4, d, n);
    dev_l2(handle, 1, b, n + 4);
}
static uint16_t g16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

static const uint8_t MOUSE[6] = { 0x21, 0x22, 0x23, 0x24, 0x25, 0x26 };
static const uint8_t KBD[6]   = { 0x31, 0x32, 0x33, 0x34, 0x35, 0x36 };
static const uint8_t OLD[6]   = { 0x41, 0x42, 0x43, 0x44, 0x45, 0x46 };
static const uint8_t STRANGER[6] = { 0x51, 0x52, 0x53, 0x54, 0x55, 0x56 };
static const uint8_t KEY[16] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };

static void conn_complete(const uint8_t *a, uint16_t h, uint8_t status)
{
    uint8_t p[11]; p[0] = status; p[1] = (uint8_t)h; p[2] = (uint8_t)(h >> 8);
    memcpy(p + 3, a, 6); p[9] = 1; p[10] = 0;
    ev(0x03, p, 11);
}
static void handle_ev(uint8_t code, uint16_t h, uint8_t status, int extra)
{
    uint8_t p[4] = { status, (uint8_t)h, (uint8_t)(h >> 8), (uint8_t)extra };
    ev(code, p, extra >= 0 ? 4 : 3);
}

/* L2CAP as the device does it when the HOST opens a channel: answer the
   connection request, then configure both ways. Returns the host's cid. */
static uint16_t dev_accept_channel(uint16_t h, uint16_t psm, uint16_t my_cid)
{
    uint8_t id;
    const uint8_t *d = sig_next(0x02, &id);
    if (!d || g16(d) != psm) { printf("    (no connection request for PSM %x)\n", psm); return 0; }
    uint16_t host_cid = g16(d + 2);
    uint8_t rsp[8] = { (uint8_t)my_cid, 0, (uint8_t)host_cid, (uint8_t)(host_cid >> 8), 0, 0, 0, 0 };
    dev_sig(h, 0x03, id, rsp, 8);
    /* the host configures our end */
    d = sig_next(0x04, &id);
    if (!d || g16(d) != my_cid) { printf("    (no configuration request)\n"); return 0; }
    uint8_t crsp[6] = { (uint8_t)host_cid, (uint8_t)(host_cid >> 8), 0, 0, 0, 0 };
    dev_sig(h, 0x05, id, crsp, 6);
    /* we configure the host's end */
    uint8_t creq[4] = { (uint8_t)host_cid, (uint8_t)(host_cid >> 8), 0, 0 };
    dev_sig(h, 0x04, 0x77, creq, 4);
    d = sig_next(0x05, &id);
    if (!d || id != 0x77 || g16(d + 4) != 0) { printf("    (configuration not answered)\n"); return 0; }
    return host_cid;
}
/* ... and when the DEVICE opens it */
static uint16_t dev_open_channel(uint16_t h, uint16_t psm, uint16_t my_cid)
{
    uint8_t id;
    uint8_t req[4] = { (uint8_t)psm, 0, (uint8_t)my_cid, 0 };
    dev_sig(h, 0x02, 0x40 + (uint8_t)psm, req, 4);
    const uint8_t *d = sig_next(0x03, &id);
    if (!d || g16(d + 4) != 0 || g16(d + 2) != my_cid) { printf("    (connection refused)\n"); return 0; }
    uint16_t host_cid = g16(d);
    d = sig_next(0x04, &id);
    if (!d) return 0;
    uint8_t crsp[6] = { (uint8_t)host_cid, (uint8_t)(host_cid >> 8), 0, 0, 0, 0 };
    dev_sig(h, 0x05, id, crsp, 6);
    uint8_t creq[4] = { (uint8_t)host_cid, (uint8_t)(host_cid >> 8), 0, 0 };
    dev_sig(h, 0x04, 0x66, creq, 4);
    if (!sig_next(0x05, &id)) return 0;
    return host_cid;
}

static int msg_has(const char *needle) { uint32_t s; return strstr(bthost_message(&s), needle) != 0; }


/* ── Bluetooth LE ── */
static const uint8_t LEMOUSE[6] = { 0x61, 0x62, 0x63, 0x64, 0x65, 0xC6 };   /* random static */
static const uint8_t LEKBD[6]   = { 0x71, 0x72, 0x73, 0x74, 0x75, 0xD7 };
static void le_conn(const uint8_t *a, uint8_t atype, uint16_t h, uint8_t st)
{
    uint8_t p[19]; memset(p, 0, sizeof p);
    p[0] = 0x01; p[1] = st; p[2] = (uint8_t)h; p[3] = (uint8_t)(h >> 8); p[4] = 0; p[5] = atype;
    if (a) memcpy(p + 6, a, 6);
    p[12] = 0x0C; p[16] = 0xC8;
    ev(0x3E, p, 19);
}
/* the next frame on an LE channel */
static const uint8_t *le_next(uint16_t want, int *len)
{
    uint16_t cid; const uint8_t *d;
    while ((d = l2_next(&cid, len, 0))) if (cid == want) return d;
    return 0;
}
static void dev_le(uint16_t h, uint16_t cid, const uint8_t *d, int n) { dev_l2(h, cid, d, n); }

/* play the LE device's side of legacy pairing; returns the STK the host must use */
static int le_device_pairs(uint16_t h, const uint8_t *addr, uint8_t io, uint8_t auth, uint32_t passkey, uint8_t stk[16])
{
    int n; const uint8_t *d = le_next(6, &n);
    if (!d || n != 7 || d[0] != 0x01) { printf("    (no pairing request)\n"); return 0; }
    uint8_t preq[7]; memcpy(preq, d, 7);
    uint8_t pres[7] = { 0x02, io, 0, auth, 16, 0x00, 0x01 };
    dev_le(h, 6, pres, 7);
    uint8_t tk[16]; memset(tk, 0, 16); tk[0] = (uint8_t)passkey; tk[1] = (uint8_t)(passkey >> 8); tk[2] = (uint8_t)(passkey >> 16);
    d = le_next(6, &n);
    if (!d || n != 17 || d[0] != 0x03) { printf("    (no confirm)\n"); return 0; }
    uint8_t mconf[16]; memcpy(mconf, d + 1, 16);
    uint8_t srand[16]; for (int i = 0; i < 16; i++) srand[i] = (uint8_t)(0xA0 + i);
    uint8_t sc[17]; sc[0] = 0x03; smp_c1(tk, srand, preq, pres, 0, LOCAL, 1, addr, sc + 1);
    dev_le(h, 6, sc, 17);
    d = le_next(6, &n);
    if (!d || n != 17 || d[0] != 0x04) { printf("    (no random)\n"); return 0; }
    uint8_t mrand[16]; memcpy(mrand, d + 1, 16);
    uint8_t chk[16]; smp_c1(tk, mrand, preq, pres, 0, LOCAL, 1, addr, chk);
    if (memcmp(chk, mconf, 16)) { printf("    (the host's confirm does not match its random)\n"); return 0; }
    uint8_t sr[17]; sr[0] = 0x04; memcpy(sr + 1, srand, 16);
    dev_le(h, 6, sr, 17);
    smp_s1(tk, srand, mrand, stk);
    return 1;
}
static const uint8_t LTK[16] = { 0x10, 0x20, 0x30, 0x40, 0x50, 0x60, 0x70, 0x80, 0x90, 0xA0, 0xB0, 0xC0, 0xD0, 0xE0, 0xF0, 0x01 };
static void le_device_keys(uint16_t h)
{
    uint8_t e[17]; e[0] = 0x06; memcpy(e + 1, LTK, 16); dev_le(h, 6, e, 17);
    uint8_t m[11] = { 0x07, 0x34, 0x12, 1, 2, 3, 4, 5, 6, 7, 8 }; dev_le(h, 6, m, 11);
}
/* the device's GATT server: HID service 0x10-0x30, protocol mode at 0x12,
   boot mouse input at 0x14 (its CCCD 0x15), boot keyboard input at 0x19 (CCCD 0x1A) */
static int le_device_gatt(uint16_t h, int keyboard)
{
    int n; const uint8_t *d = le_next(4, &n);
    if (!d || d[0] != 0x06 || g16(d + 5) != 0x2800 || g16(d + 7) != 0x1812) { printf("    (no HID service search)\n"); return 0; }
    uint8_t r[5] = { 0x07, 0x10, 0x00, 0x30, 0x00 }; dev_le(h, 4, r, 5);
    d = le_next(4, &n);
    if (!d || d[0] != 0x08 || g16(d + 1) != 0x10 || g16(d + 5) != 0x2803) { printf("    (no characteristic search)\n"); return 0; }
    uint8_t c[2 + 5 * 7]; int o = 2; c[0] = 0x09; c[1] = 7;
    #define CH(decl, val, uuid) do { c[o] = decl; c[o+1] = 0; c[o+2] = 0x12; c[o+3] = val; c[o+4] = 0; c[o+5] = (uint8_t)(uuid); c[o+6] = (uint8_t)((uuid) >> 8); o += 7; } while (0)
    CH(0x11, 0x12, 0x2A4E); CH(0x13, 0x14, 0x2A33); CH(0x16, 0x17, 0x2A4B); CH(0x18, 0x19, 0x2A22); CH(0x1B, 0x1C, 0x2A32);
    dev_le(h, 4, c, o);
    d = le_next(4, &n);
    if (!d || d[0] != 0x08 || g16(d + 1) != 0x1C) { printf("    (search not continued after 0x1B)\n"); return 0; }
    uint8_t er[5] = { 0x01, 0x08, 0x1C, 0x00, 0x0A }; dev_le(h, 4, er, 5);
    d = le_next(4, &n);
    if (!d || d[0] != 0x52 || g16(d + 1) != 0x12 || d[3] != 0) { printf("    (protocol mode not set to boot)\n"); return 0; }
    uint16_t val = keyboard ? 0x19 : 0x14, cccd = keyboard ? 0x1A : 0x15;
    d = le_next(4, &n);
    if (!d || d[0] != 0x04 || g16(d + 1) != val + 1) { printf("    (no descriptor search after %x)\n", val); return 0; }
    uint8_t fi[6] = { 0x05, 0x01, (uint8_t)cccd, 0x00, 0x02, 0x29 }; dev_le(h, 4, fi, 6);
    d = le_next(4, &n);
    if (!d || d[0] != 0x12 || g16(d + 1) != cccd || d[3] != 1 || d[4] != 0) { printf("    (notifications not switched on)\n"); return 0; }
    uint8_t wr = 0x13; dev_le(h, 4, &wr, 1);
    return 1;
}

static void le_tests(void)
{
    /* known answers from the Core specification (vol 3 part H, 2.2.3 and 2.2.4) */
    {
        uint8_t k[16] = { 0 };
        uint8_t r[16] = { 0xE0,0x2E,0x70,0xC6,0x4E,0x27,0x88,0x63,0x0E,0x6F,0xAD,0x56,0x21,0xD5,0x83,0x57 };
        uint8_t preq[7] = { 0x01,0x01,0x00,0x00,0x10,0x07,0x07 }, pres[7] = { 0x02,0x03,0x00,0x00,0x08,0x00,0x05 };
        uint8_t ia[6] = { 0xA6,0xA5,0xA4,0xA3,0xA2,0xA1 }, ra[6] = { 0xB6,0xB5,0xB4,0xB3,0xB2,0xB1 };
        uint8_t want[16] = { 0x86,0x3B,0xF1,0xBE,0xC5,0x4D,0xA7,0xD2,0xEA,0x88,0x89,0x87,0xEF,0x3F,0x1E,0x1E };
        uint8_t out[16]; smp_c1(k, r, preq, pres, 1, ia, 0, ra, out);
        CHECK(!memcmp(out, want, 16), "c1 gives the specification's answer");
        uint8_t r1[16] = { 0x88,0x77,0x66,0x55,0x44,0x33,0x22,0x11,0x09,0x0A,0x0B,0x0C,0x0D,0x0E,0x0F,0x00 };
        uint8_t r2[16] = { 0x00,0xFF,0xEE,0xDD,0xCC,0xBB,0xAA,0x99,0x08,0x07,0x06,0x05,0x04,0x03,0x02,0x01 };
        uint8_t ws[16] = { 0x62,0xA0,0x6D,0x79,0xAE,0x16,0x42,0x5B,0x9B,0xF4,0xB0,0xE8,0xF0,0xE1,0x1F,0x9A };
        smp_s1(k, r1, r2, out);
        CHECK(!memcmp(out, ws, 16), "s1 gives the specification's answer");
    }

    memset(g_dev, 0, sizeof g_dev); storen = -1;
    memset(g_conn, 0, sizeof g_conn);
    ncmd = cmd_seen = 0; nacl = acl_seen = acl_done = 0;
    bthost_up();
    CHECK(!sent_any(OP_LE_CREATE_CONN), "nothing LE paired: the controller is not left listening");

    /* ── an LE mouse ── */
    CHECK(bthost_pair(LEMOUSE, 1, 1, BTK_MOUSE, "MX Master 3S") == 0, "LE pairing starts");
    const cmd_t *c = sent(OP_LE_CREATE_CONN);
    CHECK(c && c->p[4] == 0 && c->p[5] == 1 && !memcmp(c->p + 6, LEMOUSE, 6), "LE Create Connection to its random address");
    uint16_t H = 0x0040;
    le_conn(LEMOUSE, 1, H, 0);
    { int n; const uint8_t *d = le_next(6, &n); acl_seen--;
      CHECK(d && n == 7 && d[1] == IO_DISPLAY_YESNO && d[3] == 0x01 && d[4] == 16 && d[6] == 0x01, "Pairing Request: display + yes/no, bonding, its LTK asked for"); }
    uint8_t stk[16];
    CHECK(le_device_pairs(H, LEMOUSE, 0x03, 0x01, 0, stk), "legacy Just Works: confirm and random check out both ways");
    c = sent(OP_LE_START_ENC);
    CHECK(c && g16(c->p) == H && !memcmp(c->p + 12, stk, 16), "encryption started with the short-term key");
    le_device_keys(H);
    handle_ev(0x08, H, 0, 1);
    CHECK(le_device_gatt(H, 0), "HID over GATT: service, characteristics, boot protocol, notifications");
    CHECK(bthost_pair_state() == 1 && msg_has("Paired and connected: MX Master 3S"), "paired and connected (%d)", bthost_pair_state());
    { int i = bthost_find(LEMOUSE);
      CHECK(i >= 0 && g_dev[i].le && g_dev[i].addr_type == 1 && g_dev[i].have_key && !memcmp(g_dev[i].key, LTK, 16) &&
            g_dev[i].ediv[0] == 0x34 && g_dev[i].rand[7] == 8, "its long-term key, EDIV and Rand saved"); }
    int m0 = mouse_reports;
    { uint8_t nt[6] = { 0x1B, 0x14, 0x00, 0x01, 0x0A, 0xF6 }; dev_le(H, 4, nt, 6); }
    CHECK(mouse_reports == m0 + 1 && mouse_last[0] == 1 && (int8_t)mouse_last[1] == 10 && (int8_t)mouse_last[2] == -10, "a notification moves the pointer");
    /* it asks for other timings */
    { uint8_t u[12] = { 0x12, 0x05, 8, 0, 0x06, 0, 0x09, 0, 0x00, 0, 0x2C, 0x01 }; dev_le(H, 5, u, 12);
      int n; const uint8_t *d = le_next(5, &n);
      CHECK(d && d[0] == 0x13 && d[1] == 0x05 && d[4] == 0, "connection timings: said yes");
      c = sent(OP_LE_CONN_UPDATE);
      CHECK(c && g16(c->p) == H && g16(c->p + 2) == 6 && g16(c->p + 4) == 9 && g16(c->p + 8) == 0x12C, "... and the controller asked to use them"); }
    /* it asks what we serve */
    { uint8_t q[7] = { 0x10, 0x01, 0x00, 0xFF, 0xFF, 0x00, 0x28 }; dev_le(H, 4, q, 7);
      int n; const uint8_t *d = le_next(4, &n);
      CHECK(d && d[0] == 0x01 && d[1] == 0x10 && d[4] == 0x0A, "its question about our services: attribute not found"); }
    /* it sleeps */
    handle_ev(0x05, H, 0, 0x08);
    CHECK(sent(OP_LE_CLEAR_ACCEPT) && (c = sent(OP_LE_ADD_ACCEPT)) && c->p[0] == 1 && !memcmp(c->p + 1, LEMOUSE, 6),
          "gone: put on the controller's accept list");
    c = sent(OP_LE_CREATE_CONN);
    CHECK(c && c->p[4] == 1, "... and the controller left listening for it");
    CHECK(bthost_le_initiating(), "listening");

    /* ── after a restart it wakes up ── */
    memset(g_dev, 0, sizeof g_dev);
    ncmd = cmd_seen = 0; nacl = acl_seen = acl_done = 0;
    bthost_up();
    c = sent(OP_LE_CREATE_CONN);
    CHECK(c && c->p[4] == 1, "after a restart: listening for the paired LE mouse straight away");
    H = 0x0041;
    le_conn(LEMOUSE, 1, H, 0);
    c = sent(OP_LE_START_ENC);
    CHECK(c && g16(c->p) == H && c->p[2] == 1 && c->p[9] == 8 && c->p[10] == 0x34 && c->p[11] == 0x12 && !memcmp(c->p + 12, LTK, 16),
          "it connected: encrypted with the saved key (Rand, EDIV, LTK), nothing asked");
    { int n; CHECK(!le_next(6, &n), "no pairing messages on a reconnect"); acl_seen = 0; }
    handle_ev(0x08, H, 0, 1);
    CHECK(le_device_gatt(H, 0), "GATT set up again");
    CHECK(msg_has("Connected: MX Master 3S"), "connected, by name");

    /* ── pairing while the controller listens: it is stopped first ── */
    handle_ev(0x05, H, 0, 0x08);
    CHECK(bthost_le_initiating(), "listening again");
    cmd_seen = ncmd;
    CHECK(bthost_pair(LEKBD, 1, 1, BTK_KEYBOARD, "K380s") == 0, "LE keyboard pairing starts");
    CHECK(sent(OP_LE_CREATE_CANCEL) != 0, "the listening stopped first");
    le_conn(0, 0, 0, 0x02);
    c = sent(OP_LE_CREATE_CONN);
    CHECK(c && c->p[4] == 0 && !memcmp(c->p + 6, LEKBD, 6), "then the keyboard called directly");
    uint16_t K = 0x0042;
    le_conn(LEKBD, 1, K, 0);
    { int n; const uint8_t *d = le_next(6, &n); acl_seen--;
      CHECK(d && d[3] == 0x05, "keyboard: bonding with protection against a listener (MITM)"); }
    /* the passkey the host shows is what the device must use */
    {
        int n; const uint8_t *d = le_next(6, &n);
        uint8_t preq[7]; memcpy(preq, d, 7);
        uint8_t pres[7] = { 0x02, 0x02, 0, 0x05, 16, 0x00, 0x01 };
        dev_le(K, 6, pres, 7);
        uint32_t sq; const char *m = bthost_message(&sq);
        const char *t = strstr(m, "Type ");
        uint32_t pk = t ? (uint32_t)atoi(t + 5) : 0xFFFFFFFF;
        CHECK(t && strlen(t) > 11, "a passkey shown: %s", m);
        uint8_t tk[16]; memset(tk, 0, 16); tk[0] = (uint8_t)pk; tk[1] = (uint8_t)(pk >> 8); tk[2] = (uint8_t)(pk >> 16);
        d = le_next(6, &n);
        uint8_t mconf[16]; memcpy(mconf, d + 1, 16);
        uint8_t srand[16]; for (int i = 0; i < 16; i++) srand[i] = (uint8_t)(0x30 + i);
        uint8_t sc[17]; sc[0] = 0x03; smp_c1(tk, srand, preq, pres, 0, LOCAL, 1, LEKBD, sc + 1);
        dev_le(K, 6, sc, 17);
        d = le_next(6, &n);
        uint8_t chk[16]; smp_c1(tk, d + 1, preq, pres, 0, LOCAL, 1, LEKBD, chk);
        CHECK(!memcmp(chk, mconf, 16), "the host's confirm used the passkey it showed");
        uint8_t sr[17]; sr[0] = 0x04; memcpy(sr + 1, srand, 16); dev_le(K, 6, sr, 17);
        CHECK(sent(OP_LE_START_ENC) != 0, "passkey right: encryption started");
    }
    le_device_keys(K);
    handle_ev(0x08, K, 0, 1);
    CHECK(le_device_gatt(K, 1), "keyboard: boot keyboard input switched on");
    CHECK(bthost_pair_state() == 1, "LE keyboard paired");
    int k0 = kbd_reports;
    { uint8_t nt[11] = { 0x1B, 0x19, 0x00, 0x00, 0x00, 0x0B, 0, 0, 0, 0, 0 }; dev_le(K, 4, nt, 11); }
    CHECK(kbd_reports == k0 + 1 && kbd_last[2] == 0x0B, "a key notification: H");
    { int n; const uint8_t *d;
      bthost_tick(); CHECK(!le_next(4, &n), "no word about its lights while Caps Lock is off");
      g_caps = 1; bthost_tick(); d = le_next(4, &n);
      CHECK(d && n == 4 && d[0] == 0x52 && g16(d + 1) == 0x1C && d[3] == 2, "Caps Lock: its light on (boot keyboard output, 2A32)");
      bthost_tick(); CHECK(!le_next(4, &n), "... said once");
      g_caps = 0; bthost_tick(); d = le_next(4, &n);
      CHECK(d && n == 4 && d[3] == 0, "... and off again"); }

    /* ── a wrong passkey ── */
    handle_ev(0x05, K, 0, 0x13);
    cmd_seen = ncmd;
    CHECK(bthost_pair(LEKBD, 1, 1, BTK_KEYBOARD, "K380s") == 0, "pairing again");
    if (sent(OP_LE_CREATE_CANCEL)) le_conn(0, 0, 0, 0x02);
    K = 0x0043; le_conn(LEKBD, 1, K, 0);
    { int n; le_next(6, &n);
      uint8_t pres[7] = { 0x02, 0x02, 0, 0x05, 16, 0x00, 0x01 }; dev_le(K, 6, pres, 7);
      le_next(6, &n);
      uint8_t sc[17]; memset(sc, 0x55, 17); sc[0] = 0x03; dev_le(K, 6, sc, 17);
      le_next(6, &n);
      uint8_t sr[17]; memset(sr, 0x66, 17); sr[0] = 0x04; dev_le(K, 6, sr, 17); }
    CHECK(bthost_pair_state() < 0 && msg_has("passkey was not right"), "a confirm that does not match: fails, says the passkey was wrong");
    { int n; const uint8_t *d = le_next(6, &n); CHECK(d && d[0] == 0x05 && d[1] == 0x04, "... and tells the device (confirm value failed)"); }
    handle_ev(0x05, K, 0, 0x13);

    /* ── a device that insists on LE Secure Connections ── */
    cmd_seen = ncmd;
    CHECK(bthost_pair(LEKBD, 1, 1, BTK_KEYBOARD, "K380s") == 0, "pairing a Secure-Connections-only keyboard");
    if (sent(OP_LE_CREATE_CANCEL)) le_conn(0, 0, 0, 0x02);
    K = 0x0044; le_conn(LEKBD, 1, K, 0);
    { int n; le_next(6, &n); uint8_t f[2] = { 0x05, 0x03 }; dev_le(K, 6, f, 2); }
    CHECK(bthost_pair_state() < 0 && msg_has("Secure Connections"), "it says what is missing");

    /* ── nobody answers ── */
    handle_ev(0x05, K, 0, 0x13);
    cmd_seen = ncmd;
    CHECK(bthost_pair(LEKBD, 1, 1, BTK_KEYBOARD, "K380s") == 0, "pairing a keyboard that is off");
    if (sent(OP_LE_CREATE_CANCEL)) le_conn(0, 0, 0, 0x02);
    g_ms += 50000; bthost_tick();
    CHECK(bthost_pair_state() < 0 && sent(OP_LE_CREATE_CANCEL), "too long: fails and stops the controller calling");
    le_conn(0, 0, 0, 0x02);
    CHECK(bthost_le_initiating(), "then back to listening for the paired ones");

    /* ── a device without HID ── */
    {
        cmd_seen = ncmd;
        CHECK(bthost_pair(LEMOUSE, 1, 1, BTK_MOUSE, "Watch") == 0, "pairing something that is not HID");
        if (sent(OP_LE_CREATE_CANCEL)) le_conn(0, 0, 0, 0x02);
        H = 0x0045; le_conn(LEMOUSE, 1, H, 0);
        uint8_t s2[16]; le_device_pairs(H, LEMOUSE, 0x03, 0x01, 0, s2); le_device_keys(H);
        handle_ev(0x08, H, 0, 1);
        int n; le_next(4, &n);
        uint8_t er[5] = { 0x01, 0x06, 0x01, 0x00, 0x0A }; dev_le(H, 4, er, 5);
        CHECK(bthost_pair_state() < 0 && msg_has("no HID service"), "no HID service: fails, says so");
    }
}

/* ── v0.9.20.4: headphones (A2DP) ── */
static const uint8_t PODS[6] = { 0x81, 0x82, 0x83, 0x84, 0x85, 0x86 };
static const uint8_t *av_next(uint16_t want, int *len)
{
    uint16_t cid; const uint8_t *d;
    while ((d = l2_next(&cid, len, 0))) if (cid == want) return d;
    return 0;
}
static void dev_av(uint16_t h, uint16_t cid, uint8_t hdr, uint8_t sigid, const uint8_t *d, int n)
{
    uint8_t b[64]; b[0] = hdr; b[1] = sigid; if (n) memcpy(b + 2, d, n);
    dev_l2(h, cid, b, n + 2);
}
/* the headphones' side of a pairing we started, up to encryption */
static void classic_pair_up(const uint8_t *a, uint16_t h)
{
    conn_complete(a, h, 0);
    ev_addr(0x17, a);
    ev_addr(0x31, a);
    { uint8_t p[9]; memcpy(p, a, 6); p[6] = IO_NONE; p[7] = 0; p[8] = 0x04; ev(0x32, p, 9); }
    { uint8_t p[10]; memcpy(p, a, 6); memset(p + 6, 0, 4); ev(0x33, p, 10); }
    { uint8_t p[7]; p[0] = 0; memcpy(p + 1, a, 6); ev(0x36, p, 7); }
    { uint8_t p[23]; memcpy(p, a, 6); memcpy(p + 6, KEY, 16); p[22] = 4; ev(0x18, p, 23); }
    handle_ev(0x06, h, 0, -1);
    handle_ev(0x08, h, 0, 1);
}
/* stream for `ms` of clock; returns packets seen on cid, checks each */
static int stream_for(uint16_t h, uint16_t cid, int ms, int *bad, int *frames, int *maxlen, uint16_t *seq0)
{
    int pk = 0;
    (void)h;
    for (int t = 0; t < ms; t += 10) {
        g_ms += 10;
        bthost_tick();
        uint16_t c; int len; const uint8_t *d;
        while ((d = l2_next(&c, &len, 0))) {
            if (c != cid) continue;
            int fl = 4 + 8 + (16 * 53 + 8 + 7) / 8;
            int nf = d[12];
            uint16_t seq = (uint16_t)((d[2] << 8) | d[3]);
            if (pk == 0 && seq0) *seq0 = seq;
            if (d[0] != 0x80 || (d[1] & 0x7F) != 96 || len != 13 + nf * fl) (*bad)++;
            for (int f = 0; f < nf; f++) if (d[13 + f * fl] != 0x9C) (*bad)++;
            if (len > *maxlen) *maxlen = len;
            *frames += nf;
            pk++;
        }
    }
    return pk;
}
static void a2dp_tests(void)
{
    memset(g_dev, 0, sizeof g_dev); storen = -1;
    memset(g_conn, 0, sizeof g_conn);
    ncmd = cmd_seen = 0; nacl = acl_seen = acl_done = 0;
    bthost_up();
    { uint8_t r[11] = { 1, 0x05, 0x10, 0, 0xFD, 0x03, 0x40, 8, 0, 0, 0 }; ev(0x0E, r, 11); }

    /* ── pairing headphones: we call ── */
    CHECK(bthost_pair(PODS, 0, 0, BTK_AUDIO, "AirPods") == 0, "headphones: pairing starts");
    CHECK(sent(OP_CREATE_CONN) != 0, "Create Connection to the headphones");
    uint16_t H = 0x000D;
    classic_pair_up(PODS, H);
    CHECK(sent(OP_USER_CONFIRM) != 0, "Just Works for headphones");
    uint16_t sigc = dev_accept_channel(H, 0x19, 0x0060);
    CHECK(sigc >= 0x40, "AVDTP signalling (PSM 19) opened, not HID");
    int n; const uint8_t *d = av_next(0x0060, &n);
    CHECK(d && n == 2 && (d[0] & 0x0F) == 0 && d[1] == 0x01, "DISCOVER asked");
    uint8_t lab = d ? d[0] >> 4 : 0;
    { uint8_t r[4] = { (2 << 2) | 2, 0x00, (3 << 2), 0x08 };     /* seid 2: an audio SOURCE in use; seid 3: a free sink */
      dev_av(H, sigc, (uint8_t)((lab << 4) | 2), 0x01, r, 4); }
    d = av_next(0x0060, &n);
    CHECK(d && n == 3 && d[1] == 0x02 && d[2] == (3 << 2), "GET_CAPABILITIES of the sink, seid 3");
    lab = d ? d[0] >> 4 : 0;
    { uint8_t r[12] = { 0x01, 0, 0x07, 6, 0x00, 0x00, 0x3F, 0xFF, 2, 35, 0x04, 0 };   /* max bitpool 35 */
      dev_av(H, sigc, (uint8_t)((lab << 4) | 2), 0x02, r, 10); }
    d = av_next(0x0060, &n);
    CHECK(d && n == 14 && d[1] == 0x03 && d[2] == (3 << 2) && d[3] == (1 << 2) && d[4] == 1 && d[6] == 7 &&
          d[10] == 0x11 && d[11] == 0x15 && d[12] == 2 && d[13] == 35,
          "SET_CONFIGURATION: SBC 48 kHz joint stereo, 16 blocks, 8 subbands, loudness, bitpool 35 (its max)");
    lab = d ? d[0] >> 4 : 0;
    dev_av(H, sigc, (uint8_t)((lab << 4) | 2), 0x03, 0, 0);
    d = av_next(0x0060, &n);
    CHECK(d && n == 3 && d[1] == 0x06, "OPEN");
    lab = d ? d[0] >> 4 : 0;
    dev_av(H, sigc, (uint8_t)((lab << 4) | 2), 0x06, 0, 0);
    uint16_t medc = dev_accept_channel(H, 0x19, 0x0061);
    CHECK(medc >= 0x40 && medc != sigc, "the media channel opened (a second PSM 19 channel)");
    d = av_next(0x0060, &n);
    CHECK(d && n == 3 && d[1] == 0x07, "START");
    lab = d ? d[0] >> 4 : 0;
    CHECK(snd_cur == 0, "no sound output before START is accepted");
    dev_av(H, sigc, (uint8_t)((lab << 4) | 2), 0x07, 0, 0);
    CHECK(bthost_pair_state() == 1 && msg_has("Paired and connected: AirPods") && msg_has("Sound plays there"), "paired, and says sound plays there");
    CHECK(snd_cur && !strcmp(snd_cur->name, "Bluetooth: AirPods"), "the mixer has a \"Bluetooth: AirPods\" output (%s)", snd_cur ? snd_cur->name : "none");
    { int i = bthost_find(PODS); CHECK(i >= 0 && g_dev[i].kind == BTK_AUDIO && g_dev[i].have_key, "saved as headphones, with its key"); }

    /* ── the sound: the bitpool is 35 here, so frames are 4+8+ceil((560+8)/8) = 83 bytes ── */
    {
        /* a tone in the mixer's ring */
        int16_t *r = (int16_t *)g_av_ring;
        for (int i = 0; i < (int)(sizeof g_av_ring / 4); i++) { int v = (i % 48) < 24 ? 8000 : -8000; r[2 * i] = (int16_t)v; r[2 * i + 1] = (int16_t)v; }
        int pk = 0, bad = 0, frames = 0, maxlen = 0, first = 1; uint16_t s0 = 0, s1 = 0, ts_prev = 0;
        for (int t = 0; t < 1000; t += 10) {
            g_ms += 10;
            bthost_tick();
            uint16_t c; int len;
            while ((d = l2_next(&c, &len, 0))) {
                if (c != 0x0061) continue;
                int nf = d[12];
                uint16_t seq = (uint16_t)((d[2] << 8) | d[3]);
                uint32_t ts = ((uint32_t)d[4] << 24) | ((uint32_t)d[5] << 16) | ((uint32_t)d[6] << 8) | d[7];
                if (first) { s0 = seq; first = 0; } else if (seq != (uint16_t)(s1 + 1) || ts != (uint32_t)ts_prev) bad++;
                s1 = seq; ts_prev = (uint16_t)0; ts_prev = (uint16_t)(ts + (uint32_t)nf * 128u);
                if (d[0] != 0x80 || d[1] != 96 || len != 13 + nf * 83) bad++;
                for (int f = 0; f < nf; f++) if (d[13 + f * 83] != 0x9C || d[14 + f * 83] != 0xFD || d[15 + f * 83] != 35) bad++;
                if (len > maxlen) maxlen = len;
                frames += nf; pk++;
            }
        }
        (void)s0;
        CHECK(bad == 0, "every media packet: RTP 2, type 96, seq and timestamp in step, SBC frames with the right header (%d bad)", bad);
        CHECK(frames >= 375 && frames <= 375 + 70, "a second of sound sent in a second, plus at most 40 ms ahead (%d frames of 128)", frames);
        CHECK(maxlen <= 672 && pk >= 40, "packets fit the default MTU of 672 (largest %d, %d packets)", maxlen, pk);
        CHECK(g_av_drops == 0, "nothing dropped while the controller keeps up (%u)", g_av_drops);
        CHECK(g_av_rd != 0, "the mixer's read position moved on (%u)", g_av_rd);
    }

    /* ── the headphones pause and resume ── */
    { uint8_t q = 1 << 2; dev_av(H, sigc, 0x30, 0x09, &q, 1); }
    d = av_next(0x0060, &n);
    CHECK(d && (d[0] & 3) == 2 && d[1] == 0x09, "SUSPEND accepted");
    CHECK(snd_cur == 0, "... and the speakers play again");
    { uint8_t q = 1 << 2; dev_av(H, sigc, 0x40, 0x07, &q, 1); }
    d = av_next(0x0060, &n);
    CHECK(d && (d[0] & 3) == 2 && d[1] == 0x07 && snd_cur != 0, "their START: streaming again");
    /* an unknown command: rejected, not ignored */
    dev_av(H, sigc, 0x50, 0x0B, 0, 0);
    d = av_next(0x0060, &n);
    CHECK(d && (d[0] & 3) == 3 && d[1] == 0x0B, "an AVDTP command we do not know is rejected");

    /* ── switched off ── */
    { uint8_t p[4] = { 0, (uint8_t)H, (uint8_t)(H >> 8), 0x13 }; ev(0x05, p, 4); }
    CHECK(snd_cur == 0 && msg_has("Disconnected: AirPods"), "headphones gone: back to the speakers, and says so");

    /* ── they come back: they call, and open everything themselves ── */
    nacl = acl_seen = acl_done = 0;
    { uint8_t p[10]; memcpy(p, PODS, 6); p[6] = 0x18; p[7] = 0x04; p[8] = 0x24; p[9] = 1; ev(0x04, p, 10); }
    const cmd_t *c = sent(OP_ACCEPT_CONN);
    CHECK(c && !memcmp(c->p, PODS, 6), "paired headphones calling: accepted");
    uint16_t H2 = 0x000E;
    { uint8_t p[11]; p[0] = 0; p[1] = (uint8_t)H2; p[2] = 0; memcpy(p + 3, PODS, 6); p[9] = 1; p[10] = 0; ev(0x03, p, 11); }
    ev_addr(0x17, PODS);
    c = sent(OP_LINK_KEY_REPLY);
    CHECK(c && !memcmp(c->p + 6, KEY, 16), "the saved key given");
    handle_ev(0x06, H2, 0, -1);
    handle_ev(0x08, H2, 0, 1);
    uint16_t s2 = dev_open_channel(H2, 0x19, 0x0070);
    CHECK(s2 >= 0x40, "they open AVDTP signalling: accepted");
    dev_av(H2, s2, 0x10, 0x01, 0, 0);
    d = av_next(0x0070, &n);
    CHECK(d && n == 4 && d[0] == 0x12 && d[1] == 0x01 && d[2] == (1 << 2) && d[3] == 0x00, "DISCOVER answered: seid 1, audio source, free");
    { uint8_t q = 1 << 2; dev_av(H2, s2, 0x20, 0x0C, &q, 1); }
    d = av_next(0x0070, &n);
    CHECK(d && n == 12 && d[1] == 0x0C && d[4] == 0x07 && d[8] == 0x13 && d[9] == 0x15 && d[11] == 53, "GET_ALL_CAPABILITIES: SBC, 48 kHz, stereo + joint, bitpool up to 53");
    { uint8_t q[12] = { 1 << 2, 9 << 2, 0x01, 0, 0x07, 6, 0x00, 0x00, 0x11, 0x15, 2, 53 }; dev_av(H2, s2, 0x30, 0x03, q, 12); }
    d = av_next(0x0070, &n);
    CHECK(d && n == 2 && d[0] == 0x32 && d[1] == 0x03, "their SET_CONFIGURATION accepted");
    { uint8_t q[12] = { 1 << 2, 9 << 2, 0x01, 0, 0x07, 6, 0x00, 0x00, 0x21, 0x15, 2, 53 }; dev_av(H2, s2, 0x31, 0x03, q, 12); }
    { uint8_t q = 1 << 2; dev_av(H2, s2, 0x40, 0x06, &q, 1); }
    int opened = 0; while ((d = av_next(0x0070, &n))) if (d[1] == 0x06 && (d[0] & 3) == 2) opened = 1;
    CHECK(opened, "OPEN accepted");
    /* the media channel, with an MTU of 895 */
    {
        uint8_t req[4] = { 0x19, 0, 0x71, 0 }, id;
        dev_sig(H2, 0x02, 0x55, req, 4);
        const uint8_t *r = sig_next(0x03, &id);
        uint16_t hc = r ? g16(r) : 0;
        sig_next(0x04, &id);
        uint8_t crsp[6] = { (uint8_t)hc, (uint8_t)(hc >> 8), 0, 0, 0, 0 }; dev_sig(H2, 0x05, id, crsp, 6);
        uint8_t creq[8] = { (uint8_t)hc, (uint8_t)(hc >> 8), 0, 0, 0x01, 2, 0x7F, 0x03 }; dev_sig(H2, 0x04, 0x56, creq, 8);
        CHECK(hc >= 0x40, "their media channel accepted");
    }
    { uint8_t q = 1 << 2; dev_av(H2, s2, 0x50, 0x07, &q, 1); }
    CHECK(snd_cur != 0 && msg_has("Connected: AirPods"), "their START: streaming, \"Connected: AirPods\"");
    {
        int bad = 0, frames = 0, maxlen = 0;
        int pk = stream_for(H2, 0x0071, 500, &bad, &frames, &maxlen, 0);
        CHECK(pk > 0 && bad == 0, "bitpool 53 frames (119 bytes) in packets (%d packets, %d bad)", pk, bad);
        CHECK(maxlen <= 895 && maxlen > 672, "packets use their bigger MTU of 895 (largest %d)", maxlen);
    }
    { uint8_t p[4] = { 0, (uint8_t)H2, 0, 0x13 }; ev(0x05, p, 4); }
    CHECK(snd_cur == 0, "gone again: speakers");

    /* ── headphones that call but wait for us ── */
    nacl = acl_seen = acl_done = 0;
    { uint8_t p[10]; memcpy(p, PODS, 6); p[6] = 0x18; p[7] = 0x04; p[8] = 0x24; p[9] = 1; ev(0x04, p, 10); }
    uint16_t H3 = 0x000F;
    { uint8_t p[11]; p[0] = 0; p[1] = (uint8_t)H3; p[2] = 0; memcpy(p + 3, PODS, 6); p[9] = 1; p[10] = 0; ev(0x03, p, 11); }
    ev_addr(0x17, PODS);
    handle_ev(0x06, H3, 0, -1);
    handle_ev(0x08, H3, 0, 1);
    g_ms += 1000; bthost_tick();
    { uint16_t cid; int len; int asked = 0; while ((d = l2_next(&cid, &len, 0))) if (cid == 1 && d[0] == 0x02) asked = 1;
      CHECK(!asked, "1 s after they called: we leave the channels to them"); }
    g_ms += 3000; bthost_tick();
    acl_seen = 0;
    CHECK(dev_accept_channel(H3, 0x19, 0x0080) >= 0x40, "3 s and nothing: we open AVDTP ourselves");
    d = av_next(0x0080, &n);
    CHECK(d && d[1] == 0x01, "... and DISCOVER");

    /* ── a sink that cannot take 48 kHz ── */
    lab = d ? d[0] >> 4 : 0;
    {
        conn_t *k = by_handle(H3);
        uint16_t sc = k ? k->avs.lcid : 0;
        uint8_t r[2] = { (4 << 2), 0x08 }; dev_av(H3, sc, (uint8_t)((lab << 4) | 2), 0x01, r, 2);
        d = av_next(0x0080, &n); lab = d ? d[0] >> 4 : 0;
        uint8_t cp[10] = { 0x01, 0, 0x07, 6, 0x00, 0x00, 0x2F, 0xFF, 2, 53 };   /* 44.1 kHz only */
        dev_av(H3, sc, (uint8_t)((lab << 4) | 2), 0x02, cp, 10);
        CHECK(msg_has("48 kHz") && snd_cur == 0, "a sink with only 44.1 kHz: a clear message, the speakers stay");
    }
}

int main(void)
{
    printf("test_bthost: pairing, keys, L2CAP and HID against a pretend controller\n");

    /* ── up ── */
    bthost_up();
    CHECK(sent(OP_READ_BUFFER) && sent(OP_SSP_MODE) && sent(OP_SCAN_ENABLE), "up: buffer size asked, Secure Simple Pairing on, page scan on");
    CHECK(cmds[1].p[0] == 1 && cmds[2].p[0] == 2, "SSP mode 1; scan enable 2 (connectable, not discoverable)");
    { uint8_t r[11] = { 1, 0x05, 0x10, 0, 0xFD, 0x03, 0x40, 8, 0, 0, 0 };   /* ACL 1021 bytes, 8 buffers */
      ev(0x0E, r, 11); }
    CHECK(g_acl_free == 8, "8 ACL buffers taken from Read Buffer Size (%d)", g_acl_free);
    CHECK(bthost_count() == 0, "nothing paired at first");

    /* ── a mouse: Just Works ── */
    CHECK(bthost_pair(MOUSE, 0, 0, BTK_MOUSE, "MX Anywhere") == 0, "pairing starts");
    CHECK(bthost_pair_state() == 0, "... and is running");
    const cmd_t *c = sent(OP_CREATE_CONN);
    CHECK(c && !memcmp(c->p, MOUSE, 6) && c->p[12] == 1, "Create Connection to the mouse, role switch allowed");
    uint16_t H = 0x000B;
    conn_complete(MOUSE, H, 0);
    c = sent(OP_AUTH_REQ);
    CHECK(c && g16(c->p) == H, "connected: authentication asked for on handle %x", H);
    ev_addr(0x17, MOUSE);
    CHECK(sent(OP_LINK_KEY_NEG) != 0, "no key yet: link key negative reply");
    ev_addr(0x31, MOUSE);
    c = sent(OP_IO_CAP_REPLY);
    CHECK(c && c->p[6] == IO_DISPLAY_YESNO && c->p[8] == 0x04, "IO capability: display + yes/no, bonding");
    { uint8_t p[9]; memcpy(p, MOUSE, 6); p[6] = IO_NONE; p[7] = 0; p[8] = 0x04; ev(0x32, p, 9); }
    { uint8_t p[10]; memcpy(p, MOUSE, 6); p[6] = 0x40; p[7] = 0xE2; p[8] = 0x01; p[9] = 0; ev(0x33, p, 10); }
    CHECK(sent(OP_USER_CONFIRM) != 0, "Just Works: confirmed without a question");
    CHECK(!msg_has("123456"), "nothing to compare is shown for a mouse");
    { uint8_t p[7]; p[0] = 0; memcpy(p + 1, MOUSE, 6); ev(0x36, p, 7); }
    { uint8_t p[23]; memcpy(p, MOUSE, 6); memcpy(p + 6, KEY, 16); p[22] = 4; ev(0x18, p, 23); }
    handle_ev(0x06, H, 0, -1);
    c = sent(OP_SET_ENCRYPT);
    CHECK(c && g16(c->p) == H && c->p[2] == 1, "authenticated: encryption switched on");
    handle_ev(0x08, H, 0, 1);
    uint16_t ctrl = dev_accept_channel(H, PSM_HID_CTRL, 0x0050);
    CHECK(ctrl >= 0x40, "HID control (PSM 11) opened and configured both ways");
    uint16_t intr = dev_accept_channel(H, PSM_HID_INTR, 0x0051);
    CHECK(intr >= 0x40 && intr != ctrl, "HID interrupt (PSM 13) opened after it");
    {
        uint16_t cid; int len; const uint8_t *d = l2_next(&cid, &len, 0);
        CHECK(d && cid == 0x0050 && len == 1 && d[0] == 0x70, "SET_PROTOCOL boot sent on control");
    }
    CHECK(bthost_pair_state() == 1, "paired (%d)", bthost_pair_state());
    CHECK(msg_has("Paired and connected: MX Anywhere"), "says so by name");
    CHECK(bthost_count() == 1 && bthost_connected_count() == 1, "one device, connected");
    CHECK(storen > 8 && !memcmp(store, "HBT1", 4), "saved to .btdevs");
    CHECK(mouse_attached, "the pointer knows a mouse is there");
    { uint8_t r[6] = { 0xA1, 0x02, 0x01, 0x05, 0xFB, 0x01 };
      dev_l2(H, intr, r, 6); }
    CHECK(mouse_reports == 1 && mouse_last[0] == 1 && (int8_t)mouse_last[1] == 5 && (int8_t)mouse_last[2] == -5 && mouse_last[3] == 1,
          "a mouse report: left button, x +5, y -5, wheel 1");
    /* a mouse that stayed in its own protocol and sends report 1 */
    { uint8_t r[6] = { 0xA1, 0x01, 0x00, 0x03, 0x00, 0x00 };
      dev_l2(H, intr, r, 6); }
    CHECK(mouse_reports == 2 && kbd_reports == 0, "a short report 1 from a mouse moves the pointer, types nothing");
    /* split over two ACL packets */
    {
        uint8_t a[16]; uint8_t r[6] = { 0xA1, 0x02, 0x00, 0x07, 0x02, 0x00 };
        a[0] = (uint8_t)H; a[1] = (uint8_t)(0x20 | (H >> 8)); a[2] = 6; a[3] = 0;
        a[4] = 6; a[5] = 0; a[6] = (uint8_t)intr; a[7] = (uint8_t)(intr >> 8); memcpy(a + 8, r, 2);
        bthost_acl(a, 10);
        CHECK(mouse_reports == 2, "half a frame: nothing yet");
        uint8_t b[8]; b[0] = (uint8_t)H; b[1] = (uint8_t)(0x10 | (H >> 8)); b[2] = 4; b[3] = 0; memcpy(b + 4, r + 2, 4);
        bthost_acl(b, 8);
        CHECK(mouse_reports == 3 && (int8_t)mouse_last[1] == 7, "continuation joined: the report arrives whole");
    }
    /* echo and information requests */
    {
        uint8_t e[3] = { 'h', 'i', '!' };
        dev_sig(H, 0x08, 0x21, e, 3);
        uint8_t id; const uint8_t *d = sig_next(0x09, &id);
        CHECK(d && id == 0x21 && !memcmp(d, "hi!", 3), "echo answered with the same data");
        uint8_t q[2] = { 2, 0 };
        dev_sig(H, 0x0A, 0x22, q, 2);
        d = sig_next(0x0B, &id);
        CHECK(d && id == 0x22 && g16(d) == 2 && g16(d + 2) == 0, "information request (features) answered");
    }
    /* it goes away */
    handle_ev(0x05, H, 0, 0x13);
    CHECK(bthost_connected_count() == 0 && msg_has("Disconnected: MX Anywhere"), "disconnected, and said");
    CHECK(bthost_count() == 1, "... still paired");

    /* ── after a restart: the mouse calls us ── */
    memset(g_dev, 0, sizeof g_dev);
    ncmd = cmd_seen = 0; nacl = acl_seen = acl_done = 0;
    bthost_up();
    CHECK(bthost_count() == 1, "the paired mouse read back from .btdevs");
    { char nm[40]; int kind = 0, conn = 1, le = 1; const uint8_t *a = 0;
      bthost_device(0, nm, sizeof nm, &kind, &conn, &a, &le);
      CHECK(!strcmp(nm, "MX Anywhere") && kind == BTK_MOUSE && !conn && !le && a && !memcmp(a, MOUSE, 6), "... with its name, kind and address"); }
    { uint8_t p[10]; memcpy(p, MOUSE, 6); p[6] = 0x80; p[7] = 0x25; p[8] = 0; p[9] = 1; ev(0x04, p, 10); }
    c = sent(OP_ACCEPT_CONN);
    CHECK(c && !memcmp(c->p, MOUSE, 6) && c->p[6] == 1, "a paired device calling: accepted (staying peripheral)");
    H = 0x000C;
    conn_complete(MOUSE, H, 0);
    CHECK(sent(OP_AUTH_REQ) != 0, "authentication asked for");
    ev_addr(0x17, MOUSE);
    c = sent(OP_LINK_KEY_REPLY);
    CHECK(c && !memcmp(c->p, MOUSE, 6) && !memcmp(c->p + 6, KEY, 16), "the saved key given, nothing asked");
    CHECK(!sent_any(OP_IO_CAP_REPLY), "no pairing questions on a reconnect");
    handle_ev(0x06, H, 0, -1);
    CHECK(sent(OP_SET_ENCRYPT) != 0, "encryption switched on");
    handle_ev(0x08, H, 0, 1);
    { uint16_t cid; int len; CHECK(!l2_next(&cid, &len, 0), "it called: the host waits for the device to open the channels"); }
    nocp(); acl_seen = nacl;
    ctrl = dev_open_channel(H, PSM_HID_CTRL, 0x0060);
    CHECK(ctrl >= 0x40, "the mouse opened HID control");
    intr = dev_open_channel(H, PSM_HID_INTR, 0x0061);
    CHECK(intr >= 0x40, "... and HID interrupt");
    CHECK(bthost_connected_count() == 1 && msg_has("Connected: MX Anywhere"), "connected again, said by name");
    { uint8_t r[5] = { 0xA1, 0x02, 0x02, 0x00, 0x00 }; dev_l2(H, intr, r, 5); }
    CHECK(mouse_reports == 4 && mouse_last[0] == 2, "right button");

    /* a stranger calling */
    { uint8_t p[10]; memcpy(p, STRANGER, 6); p[6] = 0; p[7] = 0; p[8] = 0; p[9] = 1; ev(0x04, p, 10); }
    c = sent(OP_REJECT_CONN);
    CHECK(c && !memcmp(c->p, STRANGER, 6), "a device that is not paired is turned away");
    ev_addr(0x31, STRANGER);
    c = sent(OP_IO_CAP_NEG);
    CHECK(c && c->p[6] == 0x18, "... and may not start pairing either");

    /* ── a keyboard: a passkey to type ── */
    CHECK(bthost_pair(KBD, 0, 0, BTK_KEYBOARD, "K380") == 0, "keyboard pairing starts");
    CHECK(sent(OP_CREATE_CONN) != 0, "called");
    uint16_t K = 0x000D;
    conn_complete(KBD, K, 0);
    ev_addr(0x17, KBD);
    CHECK(sent(OP_LINK_KEY_NEG) != 0, "no key: negative reply");
    ev_addr(0x31, KBD);
    c = sent(OP_IO_CAP_REPLY);
    CHECK(c && c->p[8] == 0x05, "keyboard: bonding with protection against a listener (MITM)");
    { uint8_t p[9]; memcpy(p, KBD, 6); p[6] = IO_KEYBOARD_ONLY; p[7] = 0; p[8] = 0x05; ev(0x32, p, 9); }
    { uint8_t p[10]; memcpy(p, KBD, 6); uint32_t pk = 42; memcpy(p + 6, &pk, 4); ev(0x3B, p, 10); }
    CHECK(msg_has("Type 000042 on the keyboard"), "the passkey shown with its leading zeros");
    { uint8_t p[23]; memcpy(p, KBD, 6); memset(p + 6, 0x5A, 16); p[22] = 5; ev(0x18, p, 23); }
    handle_ev(0x06, K, 0, -1);
    handle_ev(0x08, K, 0, 1);
    dev_accept_channel(K, PSM_HID_CTRL, 0x0070);
    uint16_t kintr = dev_accept_channel(K, PSM_HID_INTR, 0x0071);
    CHECK(bthost_pair_state() == 1 && bthost_count() == 2, "keyboard paired; two devices now");
    { uint8_t r[10] = { 0xA1, 0x01, 0x02, 0x00, 0x04, 0, 0, 0, 0, 0 }; dev_l2(K, kintr, r, 10); }
    CHECK(kbd_reports == 1 && kbd_last[0] == 2 && kbd_last[2] == 4, "a key report: Shift + A");
    { uint16_t cid = 0; int n = 0; const uint8_t *d, *last = 0;
      g_caps = 1; bthost_tick(); while ((d = l2_next(&cid, &n, 0))) if (cid == 0x0071) { last = d; break; }
      CHECK(last && n == 3 && last[0] == 0xA2 && last[1] == 1 && last[2] == 2, "Caps Lock: its light on, over the interrupt channel");
      g_caps = 0; g_num = 1; bthost_tick(); last = 0; while ((d = l2_next(&cid, &n, 0))) if (cid == 0x0071) { last = d; break; }
      CHECK(last && n == 3 && last[2] == 1, "Num Lock's: bit 0");
      g_num = 0; bthost_tick(); }
    handle_ev(0x05, K, 0, 0x13);
    CHECK(kbd_resets >= 1, "keyboard gone: every key let go");

    /* ── wrong passkey ── */
    CHECK(bthost_pair(KBD, 0, 0, BTK_KEYBOARD, "K380") == 0, "pairing again");
    K = 0x000E;
    conn_complete(KBD, K, 0);
    handle_ev(0x06, K, 0x05, -1);
    CHECK(bthost_pair_state() < 0 && msg_has("not accepted"), "authentication failure: pairing fails, says why");
    CHECK(sent(OP_DISCONNECT) != 0, "... and hangs up");
    handle_ev(0x05, K, 0, 0x16);

    /* ── a device from before 2.1: PIN 0000 ── */
    CHECK(bthost_pair(OLD, 0, 0, BTK_MOUSE, "Old mouse") == 0, "old mouse pairing starts");
    conn_complete(OLD, 0x0F, 0);
    ev_addr(0x17, OLD);
    ev_addr(0x16, OLD);
    c = sent(OP_PIN_REPLY);
    CHECK(c && c->p[6] == 4 && !memcmp(c->p + 7, "0000", 4), "PIN request: 0000 for a mouse");
    handle_ev(0x05, 0x0F, 0, 0x13);
    CHECK(bthost_pair_state() < 0, "it went away during pairing: failed");

    /* ── nobody answers ── */
    CHECK(bthost_pair(OLD, 0, 0, BTK_MOUSE, "Old mouse") == 0, "pairing a mouse that is off");
    conn_complete(OLD, 0, 0x04);
    CHECK(bthost_pair_state() < 0 && msg_has("did not answer"), "page timeout: fails, asks if it is on and in pairing mode");

    /* ── too slow ── */
    CHECK(bthost_pair(OLD, 0, 0, BTK_MOUSE, "Old mouse") == 0, "pairing again");
    g_ms += 50000;
    bthost_tick();
    CHECK(bthost_pair_state() < 0 && msg_has("too long"), "no progress for 45 s: gives up");
    CHECK(sent(0x0408) != 0, "... and cancels the call");
    { int used = 0; for (int i = 0; i < MAXCONN; i++) used += g_conn[i].used;
      CHECK(used == 1, "no connection slots left behind by the failed calls (%d in use, the mouse)", used); }


    /* ── forget ── */
    int before = store_writes;
    CHECK(bthost_forget(1) == 0 && bthost_count() == 1, "forgot the keyboard");
    CHECK(store_writes > before, "... and saved that");
    CHECK(bthost_forget(0) == 0 && bthost_count() == 0, "forgot the mouse (connected: hung up first)");
    memset(g_dev, 0, sizeof g_dev);
    store_load();
    CHECK(bthost_count() == 0, "nothing comes back after a restart");

    le_tests();
    a2dp_tests();

    printf("%d/%d passed\n", pass, pass + fail);
    return fail ? 1 : 0;
}

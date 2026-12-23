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
static uint8_t acl_out[64][128]; static int acl_outn[64], nacl, acl_seen;
int bt_acl_send(const uint8_t *p, int n)
{
    if (nacl < 64 && n <= 128) { memcpy(acl_out[nacl], p, n); acl_outn[nacl] = n; nacl++; }
    return 0;
}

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

    /* ── LE not yet ── */
    CHECK(bthost_pair(MOUSE, 1, 1, BTK_MOUSE, "LE mouse") < 0 && msg_has("next update"), "an LE device: says it comes in the next update");

    /* ── forget ── */
    int before = store_writes;
    CHECK(bthost_forget(1) == 0 && bthost_count() == 1, "forgot the keyboard");
    CHECK(store_writes > before, "... and saved that");
    CHECK(bthost_forget(0) == 0 && bthost_count() == 0, "forgot the mouse (connected: hung up first)");
    memset(g_dev, 0, sizeof g_dev);
    store_load();
    CHECK(bthost_count() == 0, "nothing comes back after a restart");

    printf("%d/%d passed\n", pass, pass + fail);
    return fail ? 1 : 0;
}

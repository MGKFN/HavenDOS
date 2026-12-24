/* tests/test_cdcnet.c -- usb/cdcnet.c against simulated USB adapters.

   QEMU's usb-net speaks ECM and RNDIS and is tried in
   harness/ethernet_09204.py. Here: the descriptors of a Realtek RTL8153
   (its own protocol first, ECM second), CDC-NCM, which QEMU does not have,
   an Android phone's RNDIS, and blocks that are damaged on purpose. */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int total, fails;
static const char *what_dev = "";
static void ck(const char *what, int ok)
{
    total++;
    if (!ok) fails++;
    printf("    %s %s: %s\n", ok ? "ok  " : "FAIL", what_dev, what);
}

#include "../include/types.h"
#include "../include/usb.h"
#include "../include/netdev.h"

#define IF(n, alt, ep, c, s, p) 9, 4, n, alt, ep, c, s, p, 0
#define BULK(a)                 7, 5, a, 2, 0x00, 0x02, 0
#define NOTE(a)                 7, 5, a, 3, 16, 0, 8
#define UNION(c, d)             5, 0x24, 6, c, d
#define ETHER(mac)              13, 0x24, 0x0F, mac, 0, 0, 0, 0, 0xEA, 0x05, 0, 0, 0
#define HEAD(len, nif, val)     9, 2, len, 0, nif, val, 0, 0x80, 50

static const uint8_t RTL_VENDOR[] = { HEAD(39, 1, 1), IF(0, 0, 3, 0xFF, 0xFF, 0), BULK(0x81), BULK(0x02), NOTE(0x83) };
static const uint8_t RTL_ECM[] = { HEAD(80, 2, 2), IF(0, 0, 1, 2, 6, 0), UNION(0, 1), ETHER(3), NOTE(0x83),
                                   IF(1, 0, 0, 10, 0, 0), IF(1, 1, 2, 10, 0, 0), BULK(0x81), BULK(0x02) };
static const uint8_t NCM_CFG[] = { HEAD(80, 2, 1), IF(0, 0, 1, 2, 0x0D, 0), UNION(0, 1), ETHER(3), NOTE(0x83),
                                   IF(1, 0, 0, 10, 0, 1), IF(1, 1, 2, 10, 0, 1), BULK(0x81), BULK(0x02) };
/* storage beside it, as a phone has; the data interface is not the next one */
static const uint8_t PHONE[] = { HEAD(80, 3, 1), IF(0, 0, 1, 0xE0, 1, 3), UNION(0, 2), NOTE(0x83),
                                 IF(1, 0, 2, 8, 6, 0x50), BULK(0x84), BULK(0x05), IF(2, 0, 2, 10, 0, 0), BULK(0x81), BULK(0x02) };
static const uint8_t MOUSE[] = { HEAD(25, 1, 1), IF(0, 0, 1, 3, 1, 2), NOTE(0x81) };

/* ── the device ────────────────────────────────────────────────────── */

static struct {
    const uint8_t *cfg[3]; int len[3];
    int      claimed[4], alts[4], cfg_used;
    uint8_t  out[2048]; int out_len, outs;
    uint8_t  in[2048];  int in_len;
    uint8_t  note[16];  int note_len;
    uint8_t  ans[1024]; int ans_len, ans_late;
    int      ntb_set, filter, rndis_state, stall, cleared, blocking;
    uint16_t divisor, remainder, align;
} D;
static usb_dev_t g_dev;
static usb_hc_t  g_hc;
static uint8_t   MAC[6] = { 0x00, 0xE0, 0x4C, 0x36, 0x0A, 0xBF };

static uint32_t get32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static void     put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static void     put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

static void rndis_hears(const uint8_t *m, int len)
{
    uint32_t t = get32(m), id = get32(m + 8);
    if (get32(m + 4) != (uint32_t)len) return;
    memset(D.ans, 0, sizeof D.ans);
    put32(D.ans, t | 0x80000000u); put32(D.ans + 8, id);
    D.ans_len = 16; D.ans_late = 2;
    if (t == 2) { D.rndis_state = 1; D.ans_len = 52; put32(D.ans + 36, 1580); }
    if (t == 4 && D.rndis_state && get32(m + 12) == 0x01010101u) {
        D.ans_len = 30; put32(D.ans + 16, 6); put32(D.ans + 20, 16); memcpy(D.ans + 24, MAC, 6);
    }
    if (t == 5 && D.rndis_state && get32(m + 12) == 0x0001010Eu && (get32(m + 28) & 9) == 9) D.filter = 1;
    if (t == 0x80000008u) { D.ans_len = 0; D.rndis_state = 8; }
    put32(D.ans + 4, (uint32_t)D.ans_len);
}

int usb_control(const usb_dev_t *d, uint8_t rt, uint8_t req, uint16_t val, uint16_t idx, void *buf, uint16_t len)
{
    (void)d;
    if (rt == 0x80 && req == 6 && val >> 8 == 2) {
        int i = val & 255, n;
        if (i >= g_dev.nconfigs) return USB_ESTALL;
        n = D.len[i] < len ? D.len[i] : len;
        memcpy(buf, D.cfg[i], (size_t)n);
        return n;
    }
    if (rt == 0x80 && req == 6 && val == 0x0303) {
        uint8_t s[26] = { 26, 3 };
        for (int i = 0; i < 12; i++) s[2 + i * 2] = (uint8_t)"00E04C360abf"[i];
        memcpy(buf, s, 26);
        return 26;
    }
    if (idx != 0) return USB_ESTALL;                    /* the control interface is 0 in all of them */
    if (rt == 0xA1 && req == 0x80) {
        uint8_t p[28] = { 28, 0, 1, 0 };
        put32(p + 4, 16384); put32(p + 16, 16384);
        put16(p + 20, D.divisor); put16(p + 22, D.remainder); put16(p + 24, D.align);
        memcpy(buf, p, 28);
        return 28;
    }
    if (rt == 0x21 && req == 0x86 && !D.claimed[1]) { D.ntb_set = (int)get32(buf); return 0; }
    if (rt == 0x21 && req == 0x43) { D.filter = val; return 0; }
    if (rt == 0x21 && req == 0x00) { rndis_hears(buf, len); return len; }
    if (rt == 0xA1 && req == 0x01) {
        int n = D.ans_len;
        if (!n) return USB_ESTALL;
        if (D.ans_late-- > 0) { memset(buf, 0, 1); return 1; }
        memcpy(buf, D.ans, (size_t)n);
        D.ans_len = 0;
        return n;
    }
    return USB_ESTALL;
}

int usb_claim_interface(usb_dev_t *d, uint8_t cfg, uint8_t n, uint8_t alt)
{
    (void)d;
    D.cfg_used = cfg; D.claimed[n]++; D.alts[n] = alt;
    return USB_OK;
}
const usb_ep_t *usb_find_ep_if(const usb_dev_t *d, int ifn, int attr, int in)
{
    static usb_ep_t eps[16];
    const uint8_t *b = D.cfg[D.cfg_used];
    int cur = -1, alt = -1;
    (void)d;
    for (int i = 0; i < D.len[D.cfg_used]; i += b[i]) {
        if (b[i + 1] == 4) { cur = b[i + 2]; alt = b[i + 3]; }
        if (b[i + 1] == 5 && cur == ifn && alt == D.alts[ifn] && D.claimed[ifn] && b[i + 3] == attr && b[i + 2] >> 7 == in) {
            usb_ep_t e;
            memset(&e, 0, sizeof e);
            e.addr = b[i + 2]; e.attr = b[i + 3]; e.mps = (uint16_t)(b[i + 4] | b[i + 5] << 8);
            eps[b[i + 2] & 15] = e;
            return &eps[b[i + 2] & 15];
        }
    }
    return 0;
}
int usb_bulk(const usb_dev_t *d, uint8_t ep, int in, void *data, int len, int mps)
{
    (void)d; (void)mps;
    if (in) { D.blocking++; return USB_ETIMEOUT; }
    if (D.stall) { D.stall = 0; return USB_ESTALL; }
    if (ep != 2 || len > 2048) return USB_ENODEV;
    memcpy(D.out, data, (size_t)len); D.out_len = len; D.outs++;
    return len;
}
int usb_bulk_poll(const usb_dev_t *d, uint8_t ep, int in, void *data, int len, int mps)
{
    int n = D.in_len;
    (void)d; (void)mps; (void)in;
    if (ep != 0x81 || len > 2048) return USB_EPARAM;
    if (n > len) n = len;
    memcpy(data, D.in, (size_t)n);
    D.in_len = 0;
    return n;
}
int usb_intr_poll(const usb_dev_t *d, uint8_t ep, int in, void *data, int len, int mps)
{
    int n = D.note_len < len ? D.note_len : len;
    (void)d; (void)ep; (void)in; (void)mps;
    memcpy(data, D.note, (size_t)n);
    D.note_len = 0;
    return n;
}
int usb_clear_halt(const usb_dev_t *d, uint8_t ep, int in) { (void)d; (void)ep; (void)in; D.cleared++; return 0; }
int usb_device_count(void) { return 1; }
const usb_dev_t *usb_device(int i) { return i == 0 ? &g_dev : 0; }
const usb_hc_t *usb_hc(int i) { (void)i; return &g_hc; }
void klog(int l, const char *f, ...) { (void)l; (void)f; }
void sleep_ms(uint32_t ms) { (void)ms; }

static const netdev_ops_t *ops;
static int g_unit;
int netdev_register_usb(const netdev_ops_t *o, int unit) { ops = o; g_unit = unit; return 0; }

#include "../usb/cdcnet.c"

/* ── the checks ────────────────────────────────────────────────────── */

static void plug(const uint8_t *a, int la, const uint8_t *b, int lb)
{
    cdcnet_release();
    memset(&D, 0, sizeof D); memset(&g_dev, 0, sizeof g_dev);
    g_hc.kind = USB_HC_XHCI;
    g_dev.valid = 1; g_dev.vendor = 0x0BDA; g_dev.nconfigs = b ? 2 : 1;
    D.cfg[0] = a; D.len[0] = la; D.cfg[1] = b; D.len[1] = lb;
    D.divisor = 4; D.align = 4;
    ops = 0;
}
#define PLUG1(a)    plug(a, sizeof a, 0, 0)
#define PLUG2(a, b) plug(a, sizeof a, b, sizeof b)

static uint8_t A[2048], B[2048];
static void fill(uint8_t *f, int len, int seed) { for (int i = 0; i < len; i++) f[i] = (uint8_t)(i * 5 + seed); }
static int  get(void) { memset(B, 0, sizeof B); return ops->recv(g_unit, B, 2048); }

static void everyone(int kind)
{
    uint8_t mac[6] = { 0 };
    ck("is taken", ops != 0 && g_cdc[0].kind == kind);
    if (!ops) return;
    ops->get_mac(g_unit, mac);
    ck("with the address it gives", !memcmp(mac, MAC, 6));
    ck("and told what to let through", D.filter != 0);
    ck("a second look does not take it twice", cdcnet_probe() == 0 && cdcnet_count() == 1);
    ck("nothing waiting is 0", get() == 0);
    ck("receiving never blocks", D.blocking == 0);
    ck("up until told otherwise", ops->link_up(g_unit) == 1);
    D.stall = 1;
    ck("a stall is cleared", ops->send(g_unit, A, 100) < 0 && D.cleared == 1 && ops->send(g_unit, A, 100) == 0);
    ck("a frame that is too long is refused", ops->send(g_unit, A, 1515) < 0);
    ck("it is known by the place it is plugged in", cdcnet_uses_any(1) && !cdcnet_uses_any(2));
}

/* a block of k frames of `len` bytes for NCM, with `late` as the table's place */
static int block(int k, int len, int late)
{
    int at = 12, ndp, tl = 8 + 4 * (k + 1);
    memset(D.in, 0, sizeof D.in);
    memcpy(D.in, "NCMH", 4); put16(D.in + 4, 12);
    ndp = late ? 12 + k * ((len + 3) & ~3) : 12;
    if (!late) at = (12 + tl + 3) & ~3;
    memcpy(D.in + ndp, "NCM0", 4); put16(D.in + ndp + 4, (uint32_t)tl);
    for (int i = 0; i < k; i++) {
        fill(D.in + at, len, i);
        put16(D.in + ndp + 8 + i * 4, (uint32_t)at); put16(D.in + ndp + 10 + i * 4, (uint32_t)len);
        at += (len + 3) & ~3;
    }
    if (late) at += tl;
    put16(D.in + 8, (uint32_t)at); put16(D.in + 10, (uint32_t)ndp);
    return D.in_len = at;
}

static int whole(int k, int len)
{
    for (int i = 0; i < k; i++) { fill(A, len, i); if (get() != len || memcmp(A, B, (size_t)len)) return 0; }
    return get() == 0;
}

int main(void)
{
    int ok, i;

    what_dev = "Realtek RTL8153";
    PLUG2(RTL_VENDOR, RTL_ECM); cdcnet_probe();
    everyone(ECM);
    ck("in its second configuration, data on setting 1", D.cfg_used == 1 && D.alts[1] == 1);
    for (ok = 1, i = 60; i <= 1514; i += 7) {
        fill(A, i, i); ops->send(g_unit, A, (uint16_t)i);
        ok &= D.out_len % 512 != 0 && D.out_len - i <= 1 && !memcmp(D.out, A, (size_t)i);
        memcpy(D.in, A, (size_t)i); D.in_len = i;
        ok &= get() == i && !memcmp(A, B, (size_t)i);
    }
    ck("frames of every size go both ways", ok);
    fill(A, 1024, 1); ops->send(g_unit, A, 1024);
    ck("one that fills its packets exactly gets a byte more, so it ends", D.out_len == 1025);
    memcpy(D.note, "\xA1\x00\x00\x00\x00\x00\x00\x00", 8); D.note_len = 8;
    ck("the cable goes out", ops->link_up(g_unit) == 0);
    memcpy(D.note, "\xA1\x2A\x00\x00\x00\x00\x08\x00", 8); D.note_len = 8;
    ck("news about the speed changes nothing", ops->link_up(g_unit) == 0);
    memcpy(D.note, "\xA1\x00\x01\x00\x00\x00\x00\x00", 8); D.note_len = 8;
    ck("and comes back", ops->link_up(g_unit) == 1);

    what_dev = "an NCM adapter";
    PLUG1(NCM_CFG); cdcnet_probe();
    everyone(NCM);
    ck("asked for blocks that fit, before its pipes opened", D.ntb_set == 2048);
    fill(A, 1514, 3); ops->send(g_unit, A, 1514);
    i = D.out[10] | D.out[11] << 8;
    ok = !memcmp(D.out, "NCMH", 4) && !memcmp(D.out + i, "NCM0", 4) && (D.out[8] | D.out[9] << 8) == D.out_len;
    ck("a frame leaves in a block with a head and a table", ok);
    ok = (D.out[i + 8] | D.out[i + 9] << 8);
    ck("that point at it", (D.out[i + 10] | D.out[i + 11] << 8) == 1514 && !memcmp(D.out + ok, A, 1514));
    block(1, 1514, 0); ck("a block with one frame", whole(1, 1514));
    block(5, 300, 0);  ck("a block with five", whole(5, 300));
    block(5, 301, 1);  ck("the table may come last", whole(5, 301));
    block(3, 300, 0); put16(D.in + 12 + 8 + 4, 5000);
    ck("an entry that points outside is not followed", get() == 300 && get() == 0 && get() == 0);
    block(1, 300, 0); D.in[0] = 'X'; ck("a block without its mark is dropped", get() == 0);
    block(1, 300, 0); put16(D.in + 10, 2040); ck("nor a table outside it", get() == 0);
    block(1, 300, 0); put16(D.in + 12 + 6, 12); ck("a table that points at itself ends", get() == 300 && get() == 0);
    block(2, 300, 0); ck("and the next good block arrives", whole(2, 300));
    PLUG1(NCM_CFG); D.divisor = 32; D.remainder = 14; D.align = 16; cdcnet_probe();
    fill(A, 200, 9); ops->send(g_unit, A, 200);
    i = D.out[10] | D.out[11] << 8; ok = D.out[i + 8] | D.out[i + 9] << 8;
    ck("an adapter with wishes about places gets them", i % 16 == 0 && ok % 32 == 14 && !memcmp(D.out + ok, A, 200));

    what_dev = "an Android phone";
    PLUG1(PHONE); cdcnet_probe();
    everyone(RNDIS);
    ck("data on the interface it names, storage left alone", D.claimed[2] == 1 && !D.claimed[1]);
    fill(A, 1514, 7); ops->send(g_unit, A, 1514);
    ck("a frame leaves behind its 44 bytes", get32(D.out) == 1 && get32(D.out + 8) == 36 && get32(D.out + 12) == 1514 && !memcmp(D.out + 44, A, 1514));
    for (i = 0; i < 3; i++) {
        uint8_t *p = D.in + i * 344;
        memset(p, 0, 44); put32(p, 1); put32(p + 4, 344); put32(p + 8, 36); put32(p + 12, 300); fill(p + 44, 300, i);
    }
    D.in_len = 3 * 344;
    ck("three frames in one transfer", whole(3, 300));
    memset(D.in, 0, 44); put32(D.in, 1); put32(D.in + 4, 344); put32(D.in + 8, 0xFFFFFFF0u); put32(D.in + 12, 300); D.in_len = 344;
    ck("a length that makes no sense is dropped", get() == 0 && get() == 0);
    put32(D.ans, 7); put32(D.ans + 4, 20); put32(D.ans + 8, 0x4001000Cu); D.ans_len = 20; D.ans_late = 0;
    memcpy(D.note, "\x01\x00\x00\x00\x00\x00\x00\x00", 8); D.note_len = 8;
    ck("sharing goes off", ops->link_up(g_unit) == 0);
    put32(D.ans, 8); put32(D.ans + 4, 12); put32(D.ans + 8, 77); D.ans_len = 12; D.ans_late = 0; D.note_len = 8;
    ops->link_up(g_unit);
    ck("\"are you there\" is answered", D.rndis_state == 8);

    what_dev = "others";
    PLUG1(MOUSE); ck("a mouse is not an adapter", cdcnet_probe() == 0 && !D.claimed[0]);
    PLUG1(NCM_CFG); g_dev.vendor = 0x05AC; ck("an iPhone has its own driver", cdcnet_probe() == 0 && !D.claimed[0]);
    PLUG1(NCM_CFG); g_hc.kind = USB_HC_UHCI; ck("on a UHCI port it is not touched", cdcnet_probe() == 0 && !D.claimed[0]);
    {
        uint8_t cut[sizeof RTL_ECM];
        for (ok = 1, i = 9; i < (int)sizeof cut; i++) { memcpy(cut, RTL_ECM, sizeof cut); plug(cut, i, 0, 0); ok &= cdcnet_probe() == 0; }
        ck("a descriptor cut short anywhere is no adapter", ok);
        for (ok = 1, i = 9; i < (int)sizeof cut; i++) { memcpy(cut, RTL_ECM, sizeof cut); cut[i] = 0; plug(cut, sizeof cut, 0, 0); cdcnet_probe(); }
        ck("nor does a zero in it hang the walk", ok);
    }

    printf("\n  %d/%d passed\n", total - fails, total);
    return fails ? 1 : 0;
}

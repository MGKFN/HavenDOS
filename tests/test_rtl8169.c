/* tests/test_rtl8169.c -- drivers/rtl8169.c against a simulated chip.

   QEMU has one Realtek card, the RTL8139C+. The chips people have, the
   RTL8168, 8111 and 8125, are simulated here: not their insides, but the
   conditions under which a real one does nothing at all. Each comes from
   what Realtek's register descriptions and Linux's r8169 agree on:

     - the gate in front of the receiver (8168G and later) is shut at first
     - the management may own the receiver (MCU bit 7)
     - a doorbell in the wrong place is not heard
     - the 8125 reads its rings in another format until told otherwise
     - the registers inside answer only through their mailbox, and only
       after a while

   So a frame arrives or leaves only when the driver did all of it. */
#define _GNU_SOURCE
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

static int total, fails;
static const char *chip = "";
static void ck(const char *what, int ok)
{
    total++;
    if (!ok) fails++;
    printf("    %s %s: %s\n", ok ? "ok  " : "FAIL", chip, what);
}

/* ── the chip ──────────────────────────────────────────────────────── */

enum { OLD_BELL, NEW_BELL };
static struct {
    uint8_t  reg[4096];
    uint32_t xid;
    int      modern, g25;           /* 8168G and later; 8125 */
    int      reset_left, resets;
    uint16_t phy[32];
    int      phy_writes;
    int      ocp_wait;
    uint32_t eri_dc, ocp_eb58, ocp_e8de;
    int      hung;                  /* never comes out of a reset */
    int      link;
    uint32_t rxi, txi;
    uint8_t  wire[64][2048];
    int      wire_len[64], wired;
    int      wrong_bell;
} S;

static uint32_t g32(uint32_t a)             { uint32_t v; memcpy(&v, S.reg + a, 4); return v; }
static void     p32(uint32_t a, uint32_t v) { memcpy(S.reg + a, &v, 4); }

static uint32_t *ring(uint32_t reg) { return (uint32_t *)(uintptr_t)g32(reg); }

static void transmit(void)
{
    uint32_t *r = ring(0x20);
    if (!(S.reg[0x37] & 0x04) || !r || !S.link) return;
    if (S.g25 && (S.ocp_eb58 & 1)) return;
    for (int k = 0; k < 64; k++) {
        uint32_t *d = r + S.txi * 4;
        if (!(d[0] & 0x80000000u)) return;
        if ((d[0] & 0x30000000u) == 0x30000000u && S.wired < 64) {
            S.wire_len[S.wired] = (int)(d[0] & 0xFFFF);
            memcpy(S.wire[S.wired++], (void *)(uintptr_t)d[2], d[0] & 0xFFFF);
        }
        S.txi = (d[0] & 0x40000000u) ? 0 : S.txi + 1;
        d[0] &= ~0x80000000u;
    }
}

/* a frame arrives; 1 when the chip took it in */
static int arrive(const uint8_t *f, uint32_t len, uint32_t flags)
{
    uint32_t *r = ring(0xE4), *d, crc = 0xDEADBEEF, max = S.reg[0xDA] | S.reg[0xDB] << 8;
    static const uint8_t all[6] = { 255, 255, 255, 255, 255, 255 };
    uint32_t want = memcmp(f, all, 6) ? 0x02 : 0x08;

    if (!(S.reg[0x37] & 0x08) || !r) return 0;
    if (!(g32(0x44) & want)) return 0;
    if (S.modern && ((g32(0xF0) & (1u << 19)) || (S.reg[0xD3] & 0x80))) return 0;
    if (S.g25 && (S.ocp_eb58 & 1)) return 0;
    if (len + 4 > max) return 0;
    d = r + S.rxi * 4;
    if (!(d[0] & 0x80000000u) || (d[0] & 0x3FFF) < len + 4) return 0;
    memcpy((void *)(uintptr_t)d[2], f, len);
    memcpy((uint8_t *)(uintptr_t)d[2] + len, &crc, 4);
    S.rxi = (d[0] & 0x40000000u) ? 0 : S.rxi + 1;
    d[0] = (d[0] & 0x40000000u) | 0x30000000u | flags | (len + 4);
    return 1;
}

static void did_write(uint32_t a, uint32_t n)
{
    uint32_t v;
    #define HIT(r) (a <= (r) && (r) < a + n)
    if (HIT(0x37) && (S.reg[0x37] & 0x10)) {
        S.resets++;
        S.reset_left = 3;
        S.rxi = S.txi = 0;
    }
    if (HIT(0x38) && !S.g25 && (S.reg[0x38] & 0x40)) transmit();
    if (HIT(0x90)) { if (S.g25 && (S.reg[0x90] & 1)) transmit(); else S.wrong_bell++; }
    if (HIT(0x40)) p32(0x40, (g32(0x40) & ~0x7CF00000u) | S.xid << 20);
    if (HIT(0x60) && !S.modern) {
        v = g32(0x60);
        if (v & 0x80000000u) { S.phy[(v >> 16) & 31] = (uint16_t)v; S.phy_writes++; }
        S.ocp_wait = 2;
    }
    if (HIT(0xB8) && S.modern) {
        v = g32(0xB8);
        if (v & 0x80000000u) {
            uint32_t r = (v >> 15) & 0xFFFF;
            if (r >= 0xA400 && r < 0xA440) S.phy[(r - 0xA400) / 2] = (uint16_t)v;
            S.phy_writes++;
        }
        S.ocp_wait = 2;
    }
    if (HIT(0xB0) && S.modern) {
        uint32_t r;
        v = g32(0xB0); r = (v >> 15) & 0xFFFF;
        if (v & 0x80000000u) {
            if (r == 0xEB58) S.ocp_eb58 = v & 0xFFFF;
            if (r == 0xE8DE) S.ocp_e8de = v & 0xFFFF;
        } else p32(0xB0, r == 0xEB58 ? S.ocp_eb58 : r == 0xE8DE ? S.ocp_e8de : 0);
    }
    if (HIT(0x74)) {
        v = g32(0x74);
        if (v & 0x80000000u) { if ((v & 0xFFF) == 0xDC) S.eri_dc = g32(0x70); }
        else p32(0x70, (v & 0xFFF) == 0xDC ? S.eri_dc : 0);
        S.ocp_wait = 2;
    }
}

static void will_read(uint32_t a)
{
    if (a == 0x37 && (S.reg[0x37] & 0x10) && !S.hung && S.reset_left-- <= 0) S.reg[0x37] = 0;
    if (a == 0x6C) S.reg[0x6C] = S.link ? 0x13 : 0;
    if (a == 0x58) S.reg[0x58] = S.link ? 0 : 0x04;
    if (a == 0xD3) S.reg[0xD3] |= 0x32;
    /* the mailboxes: the flag turns after a couple of looks */
    if ((a == 0x60 && !S.modern) || (a == 0xB8 && S.modern) || a == 0x74) {
        uint32_t v = g32(a);
        if (S.ocp_wait > 0 && --S.ocp_wait == 0) {
            if (a == 0x60 && !(v & 0x80000000u)) v = (v & 0xFFFF0000u) | S.phy[(v >> 16) & 31];
            if (a == 0xB8 && !(v & 0x80000000u)) {
                uint32_t r = (v >> 15) & 0xFFFF;
                v = r >= 0xA400 && r < 0xA440 ? S.phy[(r - 0xA400) / 2] : 0;
            }
            p32(a, v ^ 0x80000000u);
        }
    }
}

/* ── the seams ─────────────────────────────────────────────────────── */

#define MMIO_H
#define IO_H
#include "../include/types.h"
static uint8_t  mmio_read8 (uint32_t b, uint32_t a) { (void)b; will_read(a); return S.reg[a]; }
static uint16_t mmio_read16(uint32_t b, uint32_t a) { (void)b; will_read(a); return (uint16_t)(S.reg[a] | S.reg[a + 1] << 8); }
static uint32_t mmio_read32(uint32_t b, uint32_t a) { (void)b; will_read(a); return g32(a); }
static void     mmio_write8 (uint32_t b, uint32_t a, uint8_t v)  { (void)b; S.reg[a] = v; did_write(a, 1); }
static void     mmio_write16(uint32_t b, uint32_t a, uint16_t v) { (void)b; memcpy(S.reg + a, &v, 2); did_write(a, 2); }
static void     mmio_write32(uint32_t b, uint32_t a, uint32_t v) { (void)b; p32(a, v); did_write(a, 4); }
static void     io_wait(void) { }

#include "../include/nic.h"
static uint8_t *g_low;
static uint32_t g_low_at;
void *pmm_alloc_contig(uint32_t n) { void *p = g_low + g_low_at; g_low_at += n * 4096; return p; }
void sleep_ms(uint32_t ms) { (void)ms; }
void klog(int l, const char *f, ...) { (void)l; (void)f; }
int  highfb_map_io(uint32_t hi, uint32_t lo, uint32_t n, uint32_t *v) { (void)hi; (void)lo; (void)n; (void)v; return 0; }
uint32_t pci_bar_mem64(const pci_dev_t *d, int n, uint32_t *hi) { *hi = 0; return d->bar[n] & ~15u; }
int  pci_bar_is_64(const pci_dev_t *d, int n) { (void)d; (void)n; return 0; }
void pci_enable(const pci_dev_t *d, int m) { (void)d; (void)m; }
int  pci_set_d0(const pci_dev_t *d, void (*f)(uint32_t)) { (void)d; (void)f; return 0; }
uint32_t pci_cfg_read32(uint8_t b, uint8_t d, uint8_t f, uint8_t r) { (void)b; (void)d; (void)f; return r == 8 ? 0x15 : 0; }
uint16_t pci_cfg_read16(uint8_t b, uint8_t d, uint8_t f, uint8_t r) { (void)b; (void)d; (void)f; (void)r; return 0; }
void pci_cfg_write16(uint8_t b, uint8_t d, uint8_t f, uint8_t r, uint16_t v) { (void)b; (void)d; (void)f; (void)r; (void)v; }

#include "../drivers/nic.c"
#include "../drivers/rtl8169.c"

/* ── the checks ────────────────────────────────────────────────────── */

static const uint8_t MAC[6] = { 0x00, 0xE0, 0x4C, 0x68, 0x01, 0x02 };

static void chip_new(uint32_t xid, int modern, int g25)
{
    memset(&S, 0, sizeof S);
    S.xid = xid; S.modern = modern; S.g25 = g25; S.link = 1;
    p32(0x40, xid << 20);
    memcpy(S.reg, MAC, 6);
    S.phy[0] = 0x1140; S.phy[1] = 0x796D; S.phy[2] = 0x001C; S.phy[4] = 0x01E1; S.phy[9] = 0x0200;
    S.ocp_eb58 = 1; S.eri_dc = 1;
    if (modern) { S.reg[0xD3] = 0x80; p32(0xF0, 1u << 19); }
    g_nu = 0;
    g_low_at = 0;
}

static pci_dev_t dev_of(uint16_t id)
{
    pci_dev_t d;
    memset(&d, 0, sizeof d);
    d.vendor = 0x10EC; d.device = id; d.class = 2; d.bar[2] = 0xF0000000u;
    return d;
}

static void frame(uint8_t *f, uint32_t len, int seed, int broadcast)
{
    for (uint32_t i = 0; i < len; i++) f[i] = (uint8_t)(i * 7 + seed);
    if (broadcast) memset(f, 0xFF, 6); else memcpy(f, MAC, 6);
}

static void one(const char *name, uint16_t id, uint32_t xid, int modern, int g25)
{
    pci_dev_t d = dev_of(id);
    nic_found_t f = { 0, 0, 0 };
    uint8_t a[2048], b[2048], mac[6] = { 0 };
    int ok, i;

    chip = name;
    chip_new(xid, modern, g25);
    ck("is taken", realtek_probe(&d, &f) == NIC_OK && f.ops != 0);
    if (!f.ops) return;
    ck("under its own name", !strcmp(f.ops->name, name));
    ck("after one reset", S.resets == 1);
    f.ops->get_mac(f.unit, mac);
    ck("with its own address", !memcmp(mac, MAC, 6));
    ck("the PHY is left alone when it is as it should be", !(S.phy[0] & 0x0200));

    ck("nothing waiting is 0", f.ops->recv(f.unit, b, 2048) == 0);
    for (ok = 1, i = 0; i < 200; i++) {                 /* three times round the ring */
        uint32_t len = i % 3 == 0 ? 1514 : i % 3 == 1 ? 60 : 61 + (uint32_t)i;
        frame(a, len, i, i & 1);
        if (!arrive(a, len, 0)) ok = 0;
        memset(b, 0, sizeof b);
        if (f.ops->recv(f.unit, b, 2048) != len || memcmp(a, b, len)) ok = 0;
    }
    ck("200 frames come in whole", ok);
    for (ok = 1, i = 0; i < 64; i++) { frame(a, 300, i, 0); ok &= arrive(a, 300, 0); }
    frame(a, 300, 99, 0);
    ck("a full ring takes 64 and no more", ok && !arrive(a, 300, 0));
    for (ok = 1, i = 0; i < 64; i++) { frame(a, 300, i, 0); ok &= f.ops->recv(f.unit, b, 2048) == 300 && !memcmp(a, b, 300); }
    ck("and gives them back in order", ok);
    frame(a, 100, 1, 0); arrive(a, 100, 1u << 21);
    frame(a, 100, 2, 0); arrive(a, 100, 0);
    ck("a damaged frame is skipped, the next one is not", f.ops->recv(f.unit, b, 2048) == 100 && !memcmp(a, b, 100));
    frame(a, 1000, 3, 0); arrive(a, 1000, 0);
    memset(b, 0xEE, sizeof b);
    ck("a small buffer is not run over", f.ops->recv(f.unit, b, 500) == 500 && b[500] == 0xEE);

    for (ok = 1, i = 0; i < 50; i++) {
        uint32_t len = i % 2 ? 1514 : 90 + (uint32_t)i;
        frame(a, len, i, 0);
        S.wired = 0;
        if (f.ops->send(f.unit, a, (uint16_t)len) || S.wired != 1 || S.wire_len[0] != (int)len || memcmp(S.wire[0], a, len)) ok = 0;
    }
    ck("50 frames go out whole", ok);
    S.wired = 0; frame(a, 42, 5, 1);
    f.ops->send(f.unit, a, 42);
    ck("a short one is filled up to 60 with zeroes", S.wired == 1 && S.wire_len[0] == 60 && !memcmp(S.wire[0], a, 42) && !S.wire[0][42] && !S.wire[0][59]);
    ck("one that is too long is refused", f.ops->send(f.unit, a, 1515) < 0);
    ck("no doorbell was rung in the wrong place", S.wrong_bell == 0);

    ck("the link is up", f.ops->link_up(f.unit) == 1);
    S.link = 0;
    ck("and down without a cable", f.ops->link_up(f.unit) == 0);
    for (ok = 0, i = 0; i < 40; i++) ok = f.ops->send(f.unit, a, 100);
    ck("sending without one gives up instead of waiting", ok < 0);
}

int main(void)
{
    pci_dev_t d;
    nic_found_t f;

    g_low = mmap(0, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (g_low == MAP_FAILED) { printf("no low memory\n"); return 2; }

    one("Realtek RTL8168H",    0x8168, 0x541, 1, 0);
    one("Realtek RTL8168G",    0x8168, 0x4C0, 1, 0);
    one("Realtek RTL8168EP",   0x8168, 0x502, 1, 0);
    one("Realtek RTL8125B",    0x8125, 0x641, 1, 1);
    one("Realtek RTL8125A",    0x8125, 0x609, 1, 1);
    one("Realtek RTL8168E-VL", 0x8168, 0x2C8, 0, 0);
    one("Realtek RTL8168F",    0x8168, 0x480, 0, 0);
    one("Realtek RTL8168E",    0x8168, 0x2C1, 0, 0);
    one("Realtek RTL8168D",    0x8168, 0x281, 0, 0);
    one("Realtek RTL8168C",    0x8168, 0x3C0, 0, 0);
    one("Realtek RTL8106E",    0x8136, 0x449, 0, 0);
    one("Realtek RTL8110S",    0x8169, 0x040, 0, 0);

    chip = "a chip newer than the list";
    chip_new(0x7C7, 1, 0); d = dev_of(0x8168);
    ck("is treated as the newest", realtek_probe(&d, &f) == NIC_OK && g_u[0].gen == G);

    chip = "a sleeping PHY";
    chip_new(0x541, 1, 0); S.phy[0] = 0x1840; S.phy[4] = 0x0061; d = dev_of(0x8168);
    ck("is woken", realtek_probe(&d, &f) == NIC_OK && !(S.phy[0] & 0x0800) && (S.phy[0] & 0x1200) == 0x1200);
    ck("and offers every speed again", (S.phy[4] & 0x1E0) == 0x1E0);

    chip = "a chip that stays in its reset";
    chip_new(0x541, 1, 0); S.hung = 1; d = dev_of(0x8168);
    ck("is refused", realtek_probe(&d, &f) == NIC_FAILED && g_nu == 0);

    chip = "a chip without an address";
    chip_new(0x541, 1, 0); memset(S.reg, 0, 6); d = dev_of(0x8168);
    ck("is refused", realtek_probe(&d, &f) == NIC_FAILED);

    chip = "another make";
    d = dev_of(0x8168); d.vendor = 0x14E4;
    ck("is not touched", realtek_probe(&d, &f) == NIC_NOT_MINE);
    d = dev_of(0x8139);
    ck("nor a plain RTL8139, which has its own driver", realtek_probe(&d, &f) == NIC_NOT_MINE);

    printf("\n  %d/%d passed\n", total - fails, total);
    return fails ? 1 : 0;
}

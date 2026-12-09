/* drivers/mt7902.c -- the HP's Wi-Fi, a MediaTek MT7902 (14C3:7902), step 1
 * (v0.9.15.5).
 *
 * Kyan, 9 Dec 2026: "maybe some starting on MT7902 wifi". Linux supports
 * it since 7.1, inside the mt7921 driver (drivers/net/wireless/mediatek/
 * mt76, BSD-3-Clause-Clear) -- that is the reference this follows. The
 * whole road, one step per release, each needing the HP because QEMU has
 * no such card:
 *   1. THIS: find it, map its registers, take it from the firmware
 *      ("driver own"), read the chip id and revision, reset the Wi-Fi
 *      subsystem. Nothing sent over the air, nothing written to disk.
 *   2. the DMA rings and the firmware download (patch + RAM code, files
 *      from linux-firmware: WIFI_MT7902_patch_mcu_1_1_hdr.bin and
 *      WIFI_RAM_CODE_MT7902_1.bin), then the firmware's version string
 *   3. scan: the networks in range
 *   4. join an open network, then WPA2 (the 4-way handshake in HavenDOS,
 *      the encryption in the chip)
 *   5. frames in and out through the network stack: DHCP, the web, updates
 *
 * Registers. BAR0 is 1 MB. Chip addresses are translated the way
 * mt7921/pci.c does: a fixed table for the common blocks, and an "L1
 * remap" window (0xfe24c selects which 64 KB of the chip appears at
 * 0x40000) for the rest, which is where the chip id lives. */
#include <stdint.h>
#include "../include/pci.h"
#include "../include/klog.h"
#include "../include/highfb.h"
#include "../include/string.h"

extern void sleep_ms(uint32_t ms);

#define MT_VENDOR        0x14C3
#define MT_BAR_BYTES     0x100000u

/* chip addresses (mt792x_regs.h) and where BAR0 shows them */
#define CONN_ON_LPCTL    0xe0010u     /* 0x7c060010 */
#define  LPCR_SET_OWN    (1u << 0)    /* hand it to the firmware */
#define  LPCR_CLR_OWN    (1u << 1)    /* take it for the driver */
#define  LPCR_OWN_SYNC   (1u << 2)    /* 1 while the firmware owns it */
#define CONN_ON_MISC     0xe00f0u     /* 0x7c0600f0: bits 1:0 firmware on/ready */
#define HIF_REMAP_L1     0xfe24cu
#define REMAP_WINDOW     0x40000u
#define HW_CHIPID        0x70010200u
#define HW_REV           0x70010204u
#define HW_BOUND         0x70010020u
#define WFSYS_RST        0x18000140u  /* connac2 */
#define  WFSYS_SW_RST_B  (1u << 0)
#define  WFSYS_INIT_DONE (1u << 4)

static volatile uint8_t *g_bar;

#ifndef MT7902_TEST       /* tests/test_mt7902.c plays the chip instead */
static uint32_t rr(uint32_t off) { return *(volatile uint32_t *)(g_bar + off); }
static void     wr(uint32_t off, uint32_t v) { *(volatile uint32_t *)(g_bar + off) = v; }
#else
static uint32_t rr(uint32_t off);
static void     wr(uint32_t off, uint32_t v);
#endif

/* a chip address outside the fixed table: point the L1 window at it */
static uint32_t l1(uint32_t addr)
{
    wr(HIF_REMAP_L1, (rr(HIF_REMAP_L1) & ~0xffffu) | (addr >> 16));
    (void)rr(HIF_REMAP_L1);                   /* the read pushes the write */
    return REMAP_WINDOW + (addr & 0xffffu);
}
static uint32_t l1_rr(uint32_t addr)             { return rr(l1(addr)); }
static void     l1_wr(uint32_t addr, uint32_t v) { wr(l1(addr), v); }

/* wait up to ms for (reg & mask) == want; 1 when it got there */
static int poll(uint32_t off, uint32_t mask, uint32_t want, uint32_t ms)
{
    for (uint32_t t = 0; t <= ms; t++) {
        if ((rr(off) & mask) == want) return 1;
        sleep_ms(1);
    }
    return 0;
}

typedef void (*line_fn)(const char *s);
static char g_l[160];
#define SAY(...) do { klog_snprintf(g_l, sizeof g_l, __VA_ARGS__); line(g_l); klog(KLOG_INFO, "wifi: %s", g_l); } while (0)

/* `wifi` / `wifi reset`. Returns 0 when everything asked for worked. */
int mt7902_probe(int do_reset, line_fn line)
{
    const pci_dev_t *p = pci_find_id(MT_VENDOR, 0x7902);
    if (!p) {
        int any = 0;
        for (int i = 0; i < pci_count(); i++) {
            const pci_dev_t *d = pci_get(i);
            if (d->vendor != MT_VENDOR) continue;
            SAY("MediaTek device %x:%x at %x:%x.%u -- not an MT7902", d->vendor, d->device, d->bus, d->dev, d->fn);
            any = 1;
        }
        if (!any) line("No MediaTek MT7902 (14C3:7902) on this machine.");
        return -1;
    }
    SAY("MT7902 found at %x:%x.%u, class %x/%x", p->bus, p->dev, p->fn, p->class, p->subclass);

    uint32_t hi = 0, lo = pci_bar_mem64(p, 0, &hi);
    SAY("BAR0 %x%s%x, %s", hi, hi ? ":" : "", lo, pci_bar_is_64(p, 0) ? "64-bit" : "32-bit");
    if (!lo && !hi) { line("BAR0 is not assigned: the firmware gave the card no address."); return -2; }

    if (pci_set_d0(p, sleep_ms) < 0) line("Could not wake the card to D0 (carrying on).");
    pci_enable(p, 1);

    uint32_t v;
    if (hi) {
        if (!highfb_map_io(hi, lo, MT_BAR_BYTES, &v)) { line("BAR0 is above 4 GB and could not be mapped."); return -3; }
        line("BAR0 is above 4 GB: paged in.");
    } else v = lo;
    g_bar = (volatile uint8_t *)(uintptr_t)v;

    uint32_t lp = rr(CONN_ON_LPCTL);
    SAY("LPCTL %x (owner: %s)", lp, lp == 0xffffffffu ? "no answer" : (lp & LPCR_OWN_SYNC) ? "firmware" : "driver");
    if (lp == 0xffffffffu) {
        line("The card does not answer register reads (all ones).");
        line("It may be powered down: try a cold boot, or turn Wi-Fi on in Windows first.");
        return -4;
    }

    /* as mt7921_pci_probe(): give it to the firmware, then take it back */
    int ok = 0;
    for (int i = 0; i < 10 && !ok; i++) { wr(CONN_ON_LPCTL, LPCR_SET_OWN); ok = poll(CONN_ON_LPCTL, LPCR_OWN_SYNC, LPCR_OWN_SYNC, 50); }
    SAY("firmware own: %s", ok ? "ok" : "timed out");
    ok = 0;
    int tries = 0;
    for (; tries < 10 && !ok; tries++) { wr(CONN_ON_LPCTL, LPCR_CLR_OWN); ok = poll(CONN_ON_LPCTL, LPCR_OWN_SYNC, 0, 50); }
    SAY("driver own: %s (%u tries)", ok ? "ok" : "TIMED OUT", tries);
    if (!ok) {
        line("The chip would not hand itself over. Linux reports this as");
        line("\"Timeout for driver own\" on some MT7902s; a photo of this helps.");
        return -5;
    }

    uint32_t chip = l1_rr(HW_CHIPID), rev = l1_rr(HW_REV), bound = l1_rr(HW_BOUND);
    SAY("chip id %x, revision %x, bound %x", chip, rev & 0xff, bound);
    SAY("ASIC revision %x%s", (chip << 16) | (rev & 0xff), (chip & 0xffff) == 0x7902 ? " -- an MT7902, as expected" : " -- NOT 7902?");
    uint32_t misc = rr(CONN_ON_MISC);
    SAY("firmware state %x (%s)", misc, (misc & 3) == 3 ? "running" : (misc & 1) ? "powered, not ready" : "not loaded");

    if (do_reset) {
        /* mt792x_wfsys_reset_default(): what Linux does before loading firmware */
        uint32_t a = l1(WFSYS_RST);
        wr(a, rr(a) & ~WFSYS_SW_RST_B);
        sleep_ms(50);
        a = l1(WFSYS_RST);
        wr(a, rr(a) | WFSYS_SW_RST_B);
        int done = poll(a, WFSYS_INIT_DONE, WFSYS_INIT_DONE, 500);
        SAY("Wi-Fi subsystem reset: %s (%x)", done ? "ok" : "TIMED OUT", rr(l1(WFSYS_RST)));
        if (!done) return -6;
        misc = rr(CONN_ON_MISC);
        SAY("firmware state after reset %x", misc);
    }
    (void)l1_wr;
    line("Step 1 of 5 done. Next: DMA rings and the firmware download.");
    return 0;
}

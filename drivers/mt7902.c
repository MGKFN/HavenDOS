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
 * v0.9.15.6 -- STEP 2 (`wifi firmware`, `wifi start`): the HP answered step
 * 1 on 9 Dec (chip 7902, revision 0, BAR0 above 4 GB, driver own on the
 * first try, firmware state 1). This adds the DMA rings, the firmware
 * download, and the first command to the running firmware (its MAC
 * address). The firmware is MediaTek's, from linux-firmware ("MediaTek Inc.
 * grants permission to use and redistribute aforementioned firmware files
 * for the use with devices containing MediaTek chipsets"): attached to
 * each GitHub release, fetched by `wifi firmware`, checked against the
 * SHA-256 below and kept in /FIRMWARE.
 *
 * Registers. BAR0 is 1 MB. Chip addresses are translated the way
 * mt7921/pci.c does: a fixed table for the common blocks, and an "L1
 * remap" window (0xfe24c selects which 64 KB of the chip appears at
 * 0x40000) for the rest, which is where the chip id lives. */
#include "../include/msi.h"
#include <stdint.h>
#include "../include/pci.h"
#include "../include/klog.h"
#include "../include/highfb.h"
#include "../include/string.h"
#include "../include/netdev.h"

extern void *kmalloc(uint32_t size);
extern void  kfree(void *p);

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

static const pci_dev_t *g_wpci;          /* v0.9.18: for MSI */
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
    g_wpci = p;

    uint32_t hi = 0, lo = pci_bar_mem64(p, 0, &hi);
    SAY("BAR0 %x%s%x, %s", hi, hi ? ":" : "", lo, pci_bar_is_64(p, 0) ? "64-bit" : "32-bit");
    if (!lo && !hi) { line("BAR0 is not assigned: the firmware gave the card no address."); return -2; }

    if (pci_set_d0(p, sleep_ms) < 0) line("Could not wake the card to D0 (carrying on).");
    pci_enable(p, 1);

    uint32_t v;
    /* v0.9.16: once per boot. Every `wifi`, `wifi status` before joining
       and `wifi start` mapped BAR0 again, each taking a window of its own;
       on the HP the third one failed ("could not be mapped", 13 Dec) */
    static uint32_t mapped_hi, mapped_lo, mapped_v;
    if (hi && mapped_v && mapped_hi == hi && mapped_lo == lo) v = mapped_v;
    else if (hi) {
        if (!highfb_map_io(hi, lo, MT_BAR_BYTES, &v)) { line("BAR0 is above 4 GB and could not be mapped."); return -3; }
        line("BAR0 is above 4 GB: paged in.");
        mapped_hi = hi; mapped_lo = lo; mapped_v = v;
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
    line("Step 1 of 5 done. Next: `wifi firmware`, then `wifi start`.");
    return 0;
}

/* ── step 2: DMA rings ─────────────────────────────────────────────────
 * WFDMA0 sits at BAR 0xd4000. Ring n's four registers (base, size, CPU
 * index, DMA index) are at 0x300 + 16n for TX and 0x500 + 16n for RX.
 * The MT7902 takes commands on TX ring 15 (not the MT7921's 17), firmware
 * on TX ring 16, and answers everything on RX ring 0 (mt7921_dma_init's
 * MT7902 case). Descriptors and buffers are static: below 4 GB, and the
 * kernel's paging is identity there, so the address is the bus address. */
#define WFDMA0            0xd4000u
#define TXR(n)            (WFDMA0 + 0x300u + (n) * 0x10u)
#define RXR(n)            (WFDMA0 + 0x500u + (n) * 0x10u)
#define Q_BASE 0x0
#define Q_SIZE 0x4
#define Q_CPU  0x8
#define Q_DMA  0xc
#define WFDMA0_RST        (WFDMA0 + 0x100u)
#define WFDMA0_INT_ENA    (WFDMA0 + 0x204u)
#define WFDMA0_GLO_CFG    (WFDMA0 + 0x208u)
#define WFDMA0_RST_DTX    (WFDMA0 + 0x20cu)
#define WFDMA0_GLO_EXT0   (WFDMA0 + 0x2b0u)
#define WFDMA0_DLY_INT    (WFDMA0 + 0x2f0u)
#define TX_EXT(n)         (WFDMA0 + 0x600u + (n) * 4u)
#define RX_EXT(n)         (WFDMA0 + 0x680u + (n) * 4u)
#define DMASHDL_SW_CTRL   0xd6004u          /* 0x7c026004 */
#define WFDMA_DUMMY_CR    0x2120u           /* 0x54000120 */
#define SWDEF_MODE        0x9f23cu          /* 0x0041f23c */
#define PCIE_MAC_PM       0x10194u
#define TOP_LPCR_HOST     0x18060010u       /* through L1 */
#define GLO_TX_EN   (1u << 0)
#define GLO_TX_BUSY (1u << 1)
#define GLO_RX_EN   (1u << 2)
#define GLO_RX_BUSY (1u << 3)
#define GLO_SETUP   ((1u << 6) | (1u << 12) | (1u << 30) | (1u << 28) | (3u << 4) | (1u << 11) | \
                     (1u << 13) | (1u << 15) | (1u << 21))
#define GLO_OFF     (GLO_TX_EN | GLO_RX_EN | (1u << 15) | (1u << 28) | (1u << 27) | (1u << 21))
#define DMA_DONE    (1u << 31)
#define LAST_SEC0   (1u << 30)
#define SD_LEN0(n)  (((uint32_t)(n) & 0x3fffu) << 16)

#define RING_WM    15
#define RING_FWDL  16
#define N_TX       16
#define N_RX       64
#define RX_BUF     2048
#define TX_BUF     (4096 + 64)
#define CHUNK      4096

typedef struct { uint32_t buf0, ctrl, buf1, info; } mtdesc_t;
static mtdesc_t g_wm[N_TX]   __attribute__((aligned(64)));
static mtdesc_t g_fwdl[N_TX] __attribute__((aligned(64)));
static mtdesc_t g_rx[N_RX]   __attribute__((aligned(64)));
static uint8_t  g_rxbuf[N_RX][RX_BUF] __attribute__((aligned(64)));
/* v0.9.15.7: RX ring 2 -- frames from the air (MT_RX_DATA_RING_BASE) */
static mtdesc_t g_rxd[N_RX]  __attribute__((aligned(64)));
static uint8_t  g_rxdbuf[N_RX][RX_BUF] __attribute__((aligned(64)));
static int      g_rxd_tail, g_rxd_cpu;
static uint8_t  g_txbuf_wm[TX_BUF]    __attribute__((aligned(64)));
static uint8_t  g_txbuf_fw[TX_BUF]    __attribute__((aligned(64)));
static int      g_wm_head, g_fw_head, g_rx_tail, g_rx_cpu;
#define RING_DATA  0                        /* v0.9.15.11: MT7921_TXQ_BAND0 */
#define WCID_BSS  19                        /* v0.9.15.16: MT792x_WTBL_RESERVED - vif 0, the interface's own entry */
static mtdesc_t g_tx0[N_TX] __attribute__((aligned(64)));
static int      g_tx0_head;
static void (*g_ev_hook)(const uint8_t *b, uint32_t len);   /* events nobody asked for */
static uint8_t  g_seq;
static int      g_events_other;          /* events that were not answers */
static int g_ev0[8]; static uint8_t g_ev0id[8]; static int g_nev0;   /* answers-ring events by id */


static uint32_t phys(const void *p) { return (uint32_t)(uintptr_t)p; }

static void ring_reset_tx(uint32_t q, mtdesc_t *d, int n)
{
    for (int i = 0; i < n; i++) { d[i].buf0 = d[i].buf1 = d[i].info = 0; d[i].ctrl = DMA_DONE; }
    wr(q + Q_BASE, phys(d)); wr(q + Q_SIZE, (uint32_t)n);
    wr(q + Q_CPU, 0); wr(q + Q_DMA, 0);
}
static void ring_reset_rx(void)
{
    for (int i = 0; i < N_RX; i++) {
        g_rx[i].buf0 = phys(g_rxbuf[i]); g_rx[i].buf1 = g_rx[i].info = 0;
        g_rx[i].ctrl = SD_LEN0(RX_BUF);
    }
    g_rx_tail = 0; g_rx_cpu = N_RX - 1;          /* all but one given to the card */
    wr(RXR(0) + Q_BASE, phys(g_rx)); wr(RXR(0) + Q_SIZE, N_RX);
    wr(RXR(0) + Q_CPU, (uint32_t)g_rx_cpu); wr(RXR(0) + Q_DMA, 0);
    for (int i = 0; i < N_RX; i++) {
        g_rxd[i].buf0 = phys(g_rxdbuf[i]); g_rxd[i].buf1 = g_rxd[i].info = 0;
        g_rxd[i].ctrl = SD_LEN0(RX_BUF);
    }
    g_rxd_tail = 0; g_rxd_cpu = N_RX - 1;
    wr(RXR(2) + Q_BASE, phys(g_rxd)); wr(RXR(2) + Q_SIZE, N_RX);
    wr(RXR(2) + Q_CPU, (uint32_t)g_rxd_cpu); wr(RXR(2) + Q_DMA, 0);
}
/* a frame from the air, or 0.
   v0.9.15.22: a frame longer than MAX_RX_LEN (1536, set in mac_init as
   Linux does) comes in PIECES: several descriptors, only the last with
   LAST_SEC0 (mt76_dma_rx_process joins them: q->rx_head + frags). We
   took every piece for a whole frame, so every full-size packet -- a
   1500-byte TCP segment, i.e. any real download, a TLS certificate --
   arrived cut short and the next piece as garbage. Ping and DHCP are
   small: they worked. Pieces are joined here now. */
static uint8_t  g_rxjoin[4 * RX_BUF];
static int      g_rxd_pieces = 1;                   /* descriptors the frame in hand took */
static uint32_t g_rx_joined, g_rx_biggest;           /* for wifi status */
/* v0.9.15.23: frames off the air by size, as the ring hands them over
   (descriptor included): <256, <512, <768, <1024, <1600, bigger */
static uint32_t g_rx_size[6];
static void rx_size_note(uint32_t n)
{
    g_rx_size[n < 256 ? 0 : n < 512 ? 1 : n < 768 ? 2 : n < 1024 ? 3 : n < 1600 ? 4 : 5]++;
}
static uint8_t *rxd_next(uint32_t *len)
{
    mtdesc_t *e = &g_rxd[g_rxd_tail];
    if (!(e->ctrl & DMA_DONE)) return 0;
    *len = (e->ctrl >> 16) & 0x3fffu;
    g_rxd_pieces = 1;
    if (e->ctrl & LAST_SEC0) {
        if (*len > g_rx_biggest) g_rx_biggest = *len;
        rx_size_note(*len);
        return g_rxdbuf[g_rxd_tail];
    }
    /* the first piece of a longer frame: wait until all of it is here */
    uint32_t tot = 0;
    for (int k = 0; k < 4; k++) {
        int i = (g_rxd_tail + k) % N_RX;
        if (i == g_rxd_cpu) return 0;                    /* past what the card owns */
        mtdesc_t *d = &g_rxd[i];
        if (!(d->ctrl & DMA_DONE)) return 0;            /* the rest isn't here yet */
        uint32_t l = (d->ctrl >> 16) & 0x3fffu;
        if (tot + l > sizeof g_rxjoin) l = sizeof g_rxjoin - tot;
        memcpy(g_rxjoin + tot, g_rxdbuf[i], l); tot += l;
        if (d->ctrl & LAST_SEC0) {
            g_rxd_pieces = k + 1; *len = tot; g_rx_joined++;
            if (tot > g_rx_biggest) g_rx_biggest = tot;
            rx_size_note(tot);
            return g_rxjoin;
        }
    }
    /* four pieces and no end: drop the first so the ring keeps moving */
    *len = 0; g_rxd_pieces = 1;
    return g_rxjoin;
}
static void rxd_done(void)
{
    for (int k = 0; k < g_rxd_pieces; k++) {
        g_rxd_tail = (g_rxd_tail + 1) % N_RX;
        g_rxd[g_rxd_cpu].ctrl = SD_LEN0(RX_BUF);
        g_rxd_cpu = (g_rxd_cpu + 1) % N_RX;
    }
    g_rxd_pieces = 1;
    wr(RXR(2) + Q_CPU, (uint32_t)g_rxd_cpu);
}
static void (*g_frame_sink)(const uint8_t *b, uint32_t len);   /* set while scanning */
static int g_wake_rx;                   /* "wake RX" signals from the card, acknowledged */
static void rxd_drain(void)
{
    uint32_t len; uint8_t *b;
    /* MT_MCU_CMD (WFDMA0 + 0x1f0): the card's software interrupt to the
       host; mt792x_irq_tasklet acknowledges it by writing it back, and
       bit 0 (WAKE_RX_PCIE) means "there is data for you". Polled here. */
    uint32_t sw = rr(WFDMA0 + 0x1f0u);
    if (sw && sw != 0xffffffffu) { wr(WFDMA0 + 0x1f0u, sw); if (sw & 1) g_wake_rx++; }
    while ((b = rxd_next(&len))) { if (g_frame_sink) g_frame_sink(b, len); rxd_done(); }
}

/* ── v0.9.18: the card's interrupt, as MSI ─────────────────────────────
   WFDMA0 HOST_INT_STA (+0x200, write 1 to clear) and HOST_INT_ENA (+0x204);
   the PCIe MAC passes them on once MT_PCIE_MAC_INT_ENABLE (0x10188) is
   set, as mt7921e_probe() does. Enabled: RX done on rings 0..2 and the
   MCU's software interrupt (bit 29). The handler (interrupt context)
   only clears the status; frames are still taken by the poll, which an
   interrupt now wakes from its idle halt. `irq` shows the count. */
static int g_wmsi = -1;
#define WFDMA0_INT_STA    (WFDMA0 + 0x200u)
#define WIFI_INT_BITS     (0x7u | (1u << 29))
static void wifi_msi_ack(void *arg)
{
    (void)arg;
    uint32_t st = *(volatile uint32_t *)(g_bar + WFDMA0_INT_STA);
    if (st && st != 0xffffffffu) *(volatile uint32_t *)(g_bar + WFDMA0_INT_STA) = st;
}
static void wifi_irq_on(void)
{
    if (!g_wpci) return;
    if (g_wmsi < 0) g_wmsi = msi_enable(g_wpci, "Wi-Fi", wifi_msi_ack, 0);
    if (g_wmsi < 0) return;
    wr(0x10188u, 0xffu);
    wr(WFDMA0_INT_STA, 0xffffffffu);
    wr(WFDMA0_INT_ENA, WIFI_INT_BITS);
}
int mt7902_msi_slot(void){ return g_wmsi; }

/* mt792x_dma_disable(force) then the queues, then mt792x_dma_enable() */
static int dma_setup(line_fn line)
{
    wr(WFDMA0_INT_ENA, 0);                       /* no interrupts: HavenDOS polls */
    wr(WFDMA0_GLO_CFG, rr(WFDMA0_GLO_CFG) & ~GLO_OFF);
    if (!poll(WFDMA0_GLO_CFG, GLO_TX_BUSY | GLO_RX_BUSY, 0, 100)) { line("DMA would not stop."); return -1; }
    wr(WFDMA0_GLO_EXT0, rr(WFDMA0_GLO_EXT0) & ~(1u << 6));
    wr(DMASHDL_SW_CTRL, rr(DMASHDL_SW_CTRL) | (1u << 28));
    wr(WFDMA0_RST, rr(WFDMA0_RST) & ~((1u << 4) | (1u << 5)));
    wr(WFDMA0_RST, rr(WFDMA0_RST) | (1u << 4) | (1u << 5));

    ring_reset_tx(TXR(RING_DATA), g_tx0, N_TX); g_tx0_head = 0;   /* v0.9.15.11: frames to the air */
    ring_reset_tx(TXR(RING_WM), g_wm, N_TX);   g_wm_head = 0;
    ring_reset_tx(TXR(RING_FWDL), g_fwdl, N_TX); g_fw_head = 0;
    ring_reset_rx();

    /* mt792x_dma_prefetch(), the MT7902 table */
    static const uint32_t rxp[4] = { 0x0000, 0x0040, 0x0080, 0x00c0 };
    for (int i = 0; i < 4; i++) wr(RX_EXT(i), rxp[i] << 16 | 4);
    for (int i = 0; i < 7; i++) wr(TX_EXT(i), (0x0100u + 0x40u * (uint32_t)i) << 16 | 4);
    wr(TX_EXT(15), 0x02c0u << 16 | 4);
    wr(TX_EXT(16), 0x0300u << 16 | 4);

    wr(WFDMA0_RST_DTX, ~0u);
    wr(WFDMA0_DLY_INT, 0);
    wr(WFDMA0_GLO_CFG, rr(WFDMA0_GLO_CFG) | GLO_SETUP);
    wr(WFDMA0_GLO_CFG, rr(WFDMA0_GLO_CFG) | GLO_TX_EN | GLO_RX_EN);
    wr(WFDMA_DUMMY_CR, rr(WFDMA_DUMMY_CR) | (1u << 1));
    SAY("DMA on: commands ring %u, firmware ring %u, answers ring 0, air ring 2 (%u buffers each)", RING_WM, RING_FWDL, N_RX);
    return 0;
}

/* one buffer down a TX ring, waiting until the card has taken it */
static int tx_one(uint32_t q, mtdesc_t *d, int *head, uint8_t *bounce, const void *data, uint32_t len)
{
    memcpy(bounce, data, len);
    mtdesc_t *e = &d[*head];
    e->buf0 = phys(bounce); e->buf1 = 0; e->info = 0;
    e->ctrl = SD_LEN0(len) | LAST_SEC0;
    __asm__ volatile("" ::: "memory");
    *head = (*head + 1) % N_TX;
    wr(q + Q_CPU, (uint32_t)*head);
    for (uint32_t t = 0; t < 1000; t++) {
        if ((rr(q + Q_DMA) & 0xfffu) == (uint32_t)*head) return 0;   /* what mt76's tx cleanup reads */
        sleep_ms(1);
    }
    return -1;
}

/* the next thing the card sent, or 0; *len its length */
static uint8_t *rx_next(uint32_t *len)
{
    mtdesc_t *e = &g_rx[g_rx_tail];
    if (!(e->ctrl & DMA_DONE)) return 0;
    *len = (e->ctrl >> 16) & 0x3fffu;
    return g_rxbuf[g_rx_tail];
}
static void rx_done(void)
{
    g_rx_tail = (g_rx_tail + 1) % N_RX;
    g_rx[g_rx_cpu].ctrl = SD_LEN0(RX_BUF);     /* the spare one goes back */
    g_rx_cpu = (g_rx_cpu + 1) % N_RX;
    wr(RXR(0) + Q_CPU, (uint32_t)g_rx_cpu);
}

/* An MCU command (mt76_connac2_mcu_fill_message): a 64-byte header -- a
   hardware TXD (8 words), then len, pq_id, cid, pkt_type 0xa0, set_query,
   seq, ext_cid, s2d_index, ext_cid_ack -- then the payload. With want,
   wait for the answer with the same seq (RX packet type 7 or 8) and copy
   what follows its 36-byte header. Returns the answer's length, or < 0. */
#define MCU_CE   0x100
#define MCU_UNI  0x200            /* v0.9.15.7: a "unified" command, 48-byte header */
#define MCU_EXT(x) (0xed | ((x) << 16))   /* MCU_EXT_CMD: cid 0xed, ext_cid x */
static uint8_t g_ans[RX_BUF];
static int mcu(int cid, const void *pl, uint32_t plen, int want)
{
    static uint8_t m[TX_BUF];
    uint32_t hl = (cid & MCU_UNI) ? 48 : 64;
    if (plen > TX_BUF - hl) return -9;
    memset(m, 0, hl);
    g_seq = (uint8_t)((g_seq + 1) & 0xf); if (!g_seq) g_seq = 1;
    uint32_t total = hl + plen;
    uint32_t *txd = (uint32_t *)m;
    txd[0] = (total & 0xffffu) | (2u << 23) | (0x20u << 25);   /* bytes, CMD, MCU port RX Q0 */
    txd[1] = (1u << 31) | (1u << 16);                           /* long format, CMD header */
    m[32] = (uint8_t)(total - 32); m[33] = (uint8_t)((total - 32) >> 8);
    if (cid & MCU_UNI) {
        /* mt76_connac2_mcu_uni_txd: len, cid (16 bit), rsv, pkt_type,
           frag_n, seq, checksum, s2d_index, option = ACK|UNI|SET */
        m[34] = (uint8_t)(cid & 0xff); m[35] = 0;
        m[37] = 0xa0; m[39] = g_seq; m[43] = 7;
    } else {
        uint8_t ext = (uint8_t)((cid >> 16) & 0xff);
        m[34] = 0x00; m[35] = 0x80;                             /* pq_id: MCU port, RX Q0 */
        m[36] = (uint8_t)(cid & 0xff);
        m[37] = 0xa0;
        m[38] = (ext || (cid & MCU_CE)) ? 1 : 3;                /* MCU_Q_SET / MCU_Q_NA */
        m[39] = g_seq;
        m[41] = ext; m[43] = ext ? 1 : 0;                       /* ext_cid, ext_cid_ack */
    }
    if (plen) memcpy(m + hl, pl, plen);
    if (tx_one(TXR(RING_WM), g_wm, &g_wm_head, g_txbuf_wm, m, total) < 0) return -2;
    if (!want) return 0;
    uint8_t seq = g_seq;
    for (uint32_t t = 0; t < 3000; t++) {
        uint32_t len; uint8_t *b;
        while ((b = rx_next(&len))) {
            uint32_t type = (b[3] >> 3) & 0x1f;
            int mine = (type == 7 || type == 8) && len >= 36 && b[29] == seq;
            int n = 0;
            if (mine) { n = (int)len - 36; if (n > (int)sizeof g_ans - 36) n = (int)sizeof g_ans - 36; memcpy(g_ans, b, (uint32_t)n + 36); }
            else { g_events_other++; if (g_ev_hook) g_ev_hook(b, len); }
            rx_done();
            if (mine) return n;
        }
        rxd_drain();                       /* frames from the air must not back up the card */
        sleep_ms(1);
    }
    return -3;
}
static int scatter(const uint8_t *data, uint32_t len)
{
    for (uint32_t off = 0; off < len; off += CHUNK) {
        uint32_t n = len - off < CHUNK ? len - off : CHUNK;
        g_seq = (uint8_t)((g_seq + 1) & 0xf); if (!g_seq) g_seq = 1;   /* as fill_message */
        if (tx_one(TXR(RING_FWDL), g_fwdl, &g_fw_head, g_txbuf_fw, data + off, n) < 0) return -1;
    }
    return 0;
}

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[3] << 24 | (uint32_t)p[2] << 16 | (uint32_t)p[1] << 8 | p[0]; }

static int init_download(uint32_t addr, uint32_t len, uint32_t mode)
{
    uint32_t req[3] = { addr, len, mode };
    int cid = addr == 0x900000u || addr == 0x200000u ? 0x05 : 0x01;   /* PATCH_START / TARGET_ADDRESS_LEN */
    return mcu(cid, req, sizeof req, 1) < 0 ? -1 : 0;
}

/* mt76_connac2_load_patch() */
static int load_patch(const uint8_t *f, uint32_t sz, line_fn line)
{
    if (sz < 96) { line("The patch file is too short."); return -1; }
    uint32_t sem = 1;
    if (mcu(0x10, &sem, 4, 1) < 0) { line("Patch semaphore: no answer."); return -1; }
    int st = g_ans[32];
    if (st == 1) { line("Patch: already in the chip."); return 0; }
    if (st != 2) { SAY("Patch semaphore refused (%u).", st); return -1; }
    char date[17]; memcpy(date, f, 16); date[16] = 0;
    for (int k = 0; k < 16; k++) if (date[k] < ' ' || date[k] > '~') { date[k] = 0; break; }
    SAY("Patch %x, built %s", be32(f + 20), date);
    uint32_t n = be32(f + 32 + 12);
    int rc = 0;
    for (uint32_t i = 0; i < n && !rc; i++) {
        const uint8_t *sec = f + 96 + i * 64;
        if ((uint32_t)(sec - f) + 64 > sz || (be32(sec) & 0xffffu) != 2) { line("Patch section not understood."); rc = -1; break; }
        uint32_t offs = be32(sec + 4), addr = be32(sec + 12), len = be32(sec + 16), key = be32(sec + 20);
        if (offs + len > sz) { line("Patch section runs past the file."); rc = -1; break; }
        uint32_t mode = 1u << 31;
        if (key != 0xffffffffu) {
            uint32_t enc = key >> 24;
            if (enc == 1) mode |= 1u | ((key & 3u) << 1) | (1u << 3);
            else if (enc == 2) mode |= 1u | (1u << 6) | (1u << 3);
        }
        if (init_download(addr, len, mode) < 0) { SAY("Patch download request refused (section %u).", i); rc = -1; break; }
        if (scatter(f + offs, len) < 0) { line("Sending the patch stalled."); rc = -1; break; }
        SAY("Patch section %u: %u bytes to %x", i, len, addr);
    }
    if (!rc) {
        uint32_t fin = 0;
        if (mcu(0x07, &fin, 4, 1) < 0 || g_ans[32]) { SAY("Patch did not start (%u).", g_ans[32]); rc = -1; }
    }
    sem = 0;
    if (mcu(0x10, &sem, 4, 1) < 0 || g_ans[32] != 3) { if (!rc) line("Patch semaphore was not released."); rc = -1; }
    return rc;
}

/* mt76_connac2_load_ram() / send_ram_firmware() */
static int load_ram(const uint8_t *f, uint32_t sz, line_fn line)
{
    if (sz < 36) { line("The RAM code file is too short."); return -1; }
    const uint8_t *tr = f + sz - 36;
    uint32_t nreg = tr[2];
    char ver[11], date[16];
    memcpy(ver, tr + 7, 10); ver[10] = 0; memcpy(date, tr + 17, 15); date[15] = 0;
    SAY("RAM code %s, built %s, %u regions", ver, date, nreg);
    if (36 + nreg * 40 > sz) { line("RAM code trailer not understood."); return -1; }
    uint32_t off = 0, override = 0;
    for (uint32_t i = 0; i < nreg; i++) {
        const uint8_t *rg = tr - (nreg - i) * 40;
        uint32_t addr = le32(rg + 16), len = le32(rg + 20);
        uint8_t fs = rg[24];
        if (off + len > sz) { line("RAM region runs past the file."); return -1; }
        if (!(fs & 0x40)) {                              /* FW_FEATURE_NON_DL */
            if (fs & 0x20) override = addr;
            uint32_t mode = (1u << 31) | ((fs & 1) ? (1u | (1u << 3)) : 0) | ((fs & 0x10) ? (1u << 6) : 0) | (((fs >> 1) & 3u) << 1);
            if (init_download(addr, len, mode) < 0) { SAY("RAM download request refused (region %u).", i); return -1; }
            if (scatter(f + off, len) < 0) { line("Sending the RAM code stalled."); return -1; }
            SAY("RAM region %u: %u bytes to %x", i, len, addr);
        }
        off += len;
    }
    uint32_t start[2] = { override ? 1u : 0u, override };
    if (mcu(0x02, start, sizeof start, 1) < 0) { line("The firmware start command got no answer."); return -1; }
    return 0;
}

/* the firmware files: where they live, and what they must hash to */
#define FW_DIR    "/FIRMWARE"
#define FW_PATCH  "/FIRMWARE/MT7902PA.BIN"
#define FW_RAM    "/FIRMWARE/MT7902RA.BIN"
static const char *const FW_NAME[2] = { "WIFI_MT7902_patch_mcu_1_1_hdr.bin", "WIFI_RAM_CODE_MT7902_1.bin" };
static const char *const FW_PATH[2] = { FW_PATCH, FW_RAM };
static const char *const FW_SHA[2]  = {
    "d73ba9e982f781221a2b9f10c42031f20a9dce046929fc0d55c791a417efe30a",
    "b5958ac72c71fb8405e080f52d378d02b484812b9f1010c8843727056bbfc998" };
static const uint32_t FW_SIZE[2] = { 119328, 716944 };
/* v0.9.20: a newer pair can come from the App Library (its package is
   signed, applib_firmware_ok() knows it), so a file may be another size */
static const uint32_t FW_MAX[2]  = { 512 * 1024, 2048 * 1024 };

int  mt7902_fw_hash_ok(int which, const uint8_t *data, uint32_t len);   /* below, or the test's */
static uint8_t g_mac[6], g_nss = 1;
static int     g_fw_up, g_scan_ready;
static const char *mac_str(const uint8_t *m)
{
    static char b[18];
    for (int i = 0; i < 6; i++) { b[i * 3] = "0123456789ABCDEF"[m[i] >> 4]; b[i * 3 + 1] = "0123456789ABCDEF"[m[i] & 15]; b[i * 3 + 2] = i < 5 ? ':' : 0; }
    return b;
}
int  mt7902_fw_read(const char *path, uint8_t *buf, uint32_t cap);

/* `wifi start`: steps 1 and 2 */
int mt7902_start(line_fn line)
{
    g_fw_up = 0; g_scan_ready = 0;
    if (mt7902_probe(1, line) < 0) return -1;

    uint8_t *fw[2] = { 0, 0 }; int n[2] = { 0, 0 }, rc = -1;
    for (int i = 0; i < 2; i++) {
        fw[i] = (uint8_t *)kmalloc(FW_MAX[i]);
        if (!fw[i]) { line("Not enough memory for the firmware."); goto out; }
        n[i] = mt7902_fw_read(FW_PATH[i], fw[i], FW_MAX[i]);
        if (n[i] <= 0 || n[i] >= (int)FW_MAX[i] || !mt7902_fw_hash_ok(i, fw[i], (uint32_t)n[i])) {
            SAY("%s is missing or not the right file. Run `wifi firmware` first.", FW_PATH[i]);
            goto out;
        }
    }

    if (dma_setup(line) < 0) goto out;
    wifi_irq_on();                                           /* v0.9.18 */
    wr(SWDEF_MODE, 0);                                       /* normal mode, before the download */
    {   /* mt7921e_driver_own(): the other own bit, then L0s off */
        uint32_t a = l1(TOP_LPCR_HOST);
        wr(a, 1u << 1);
        int ok = poll(a, 1u, 0, 500);
        SAY("host own: %s", ok ? "ok" : "TIMED OUT");
        if (!ok) goto out;
        wr(PCIE_MAC_PM, rr(PCIE_MAC_PM) | (1u << 8));
    }
    {   uint32_t pw = 1;
        mcu(0x04, &pw, 4, 0);                                /* NIC_POWER_CTRL, no answer */
        int ok = poll(CONN_ON_MISC, 7, 1, 1000);
        SAY("ready for firmware: %s (state %x)", ok ? "yes" : "not said, trying anyway", rr(CONN_ON_MISC));
    }
    if (load_patch(fw[0], (uint32_t)n[0], line) < 0) goto out;
    if (load_ram(fw[1], (uint32_t)n[1], line) < 0) goto out;
    {
        int ok = poll(CONN_ON_MISC, 3, 3, 1500);
        SAY("firmware running: %s (state %x)", ok ? "YES" : "NO", rr(CONN_ON_MISC));
        if (!ok) goto out;
    }
    {   /* MCU_CE_CMD(GET_NIC_CAPAB): TLVs; type 7 is the MAC address */
        int len = mcu(0x8a | MCU_CE, 0, 0, 1);
        if (len < 4) { SAY("The firmware did not answer a question (%d).", len); goto out; }
        const uint8_t *p = g_ans + 36, *end = p + len;
        uint32_t ne = (uint32_t)p[0] | (uint32_t)p[1] << 8;
        p += 4;
        int got = 0;
        for (uint32_t i = 0; i < ne && p + 8 <= end; i++) {
            uint32_t t = le32(p), l = le32(p + 4);
            p += 8;
            if (p + l > end) break;
            if (t == 7 && l >= 6) {
                memcpy(g_mac, p, 6);
                SAY("MAC address %s", mac_str(p));
                got = 1;
            }
            if (t == 8 && l >= 5) g_nss = p[4] ? p[4] : 1;     /* MT_NIC_CAP_PHY: nss */
            p += l;
        }
        if (!got) SAY("The firmware answered (%u items) but sent no MAC address.", ne);
    }
    if (g_events_other) SAY("(%u other messages from the card along the way)", g_events_other);
    line("Step 2 of 5 done: the firmware runs. Next: wifi scan");
    g_fw_up = 1;
    rc = 0;
out:
    for (int i = 0; i < 2; i++) if (fw[i]) kfree(fw[i]);
    return rc;
}

/* ── step 3: the scan (v0.9.15.7) ───────────────────────────────────────
 * What Linux does between the firmware running and a scan
 * (mt7921_init_hardware, __mt7921_start, mt7921_add_interface,
 * mt7921_configure_filter, mt76_connac_mcu_hw_scan), less what only
 * matters for transmitting: no power tables, no country power limits.
 * The scan is PASSIVE -- the card only listens for beacons -- so nothing
 * is sent over the air yet. */
#define MDP_DCR0        0x0f000u          /* 0x820cd000 */
#define MDP_DCR1        0x0f004u
static const uint32_t TMAC[2]  = { 0x21000u, 0xa1000u };   /* 0x820e4000, 0x820f4000 */
static const uint32_t RMAC[2]  = { 0x21400u, 0xa1400u };   /* 0x820e5000, 0x820f5000 */
static const uint32_t WFDMA[2] = { 0x21e00u, 0xa1e00u };   /* 0x820e7000, 0x820f7000 */
static const uint32_t WTBLO[2] = { 0x23400u, 0xa3400u };   /* 0x820e9000, 0x820f9000 */
static const uint32_t MIB[2]   = { 0x24800u, 0xa4800u };   /* 0x820ed000, 0x820fd000 */

static void rmw(uint32_t off, uint32_t mask, uint32_t val) { wr(off, (rr(off) & ~mask) | (val & mask)); }

static void mac_init(void)
{   /* mt7921_mac_init() + mt792x_mac_init_band() */
    rmw(MDP_DCR1, 0xfff8u, 1536u << 3);
    wr(MDP_DCR0, rr(MDP_DCR0) | (1u << 15) | (1u << 19));
    for (int b = 0; b < 2; b++) {
        rmw(TMAC[b] + 0xf4, 0x3fu, 0x3f);
        wr(TMAC[b] + 0xf4, rr(TMAC[b] + 0xf4) | (1u << 17) | (1u << 18));
        wr(RMAC[b] + 0x3c4, rr(RMAC[b] + 0x3c4) | (1u << 30));
        wr(RMAC[b] + 0x380, rr(RMAC[b] + 0x380) | (1u << 30));
        wr(MIB[b] + 4, rr(MIB[b] + 4) | (1u << 8) | (1u << 9));
        rmw(WFDMA[b], 0xfff8u, 1536u << 3);
        wr(WFDMA[b], rr(WFDMA[b]) & ~(1u << 23));
        rmw(WTBLO[b] + 8, 0xc3000000u, 3u << 24);
    }
}

/* what a scan found */
typedef struct {
    uint8_t bssid[6]; char ssid[33]; int ch, rssi, sec, seen;
    /* v0.9.15.11, for joining: what the beacon said */
    uint8_t rates[16], nrates;          /* Supported + Extended Supported Rates, as sent */
    uint16_t bint, cap;                 /* beacon interval (TU), capability */
    uint8_t group, psk, dtim;           /* RSN group cipher suite type, AKM PSK offered, DTIM period */
    /* v0.9.16: 802.11n, for the faster rates */
    uint8_t ht, wmm, ht_ampdu, ht_mcs[2];   /* HT Capabilities seen, WMM seen, A-MPDU params, RX MCS 0-7 / 8-15 */
    uint16_t ht_cap;                    /* the router's HT capability info */
} bss_t;
#define MAX_BSS 32
static bss_t g_bss[MAX_BSS]; static int g_nbss;
static int g_frames, g_scan_done;
enum { SEC_OPEN, SEC_WEP, SEC_WPA, SEC_WPA2, SEC_WPA3 };
static const char *const SEC_NAME[] = { "open", "WEP", "WPA", "WPA2", "WPA3" };

/* one frame from ring 2: the RXD (mt7921_mac_fill_rx), then 802.11 */
/* 0.9.15.9: what the frames were. On the HP four came in on ring 2 during
   a scan in which the card counted 16 beacons, and none parsed as one. */
static void (*g_join_sink)(const uint8_t *f, uint32_t len, int rssi);   /* v0.9.15.11: while joining */
static uint32_t g_last_d1;
static uint32_t g_last_d4;   /* v0.9.15.20: RXD4 bits 1:0 = A-MSDU piece (3 first, 2 middle, 1 last) */                         /* v0.9.15.15: the RXD word with the security state */
static uint8_t  g_txs_pid, g_txs_st[128];          /* v0.9.15.14, per PID: 0xff waiting, 0 ACKed, else error bits | 0x80 */
static int      g_txs_n;
static uint8_t  g_txs_data[128];                   /* v0.9.15.23: PIDs that went out on data frames */
static uint32_t g_wtx_ack, g_wtx_noack;            /* and what the router said about them */
/* v0.9.16: data frames at the rate the card's own rate control picks (it
   was the lowest basic rate, 6 Mb/s on the HP's 5 GHz router, for every
   frame). If the router stops acknowledging them, back to the fixed rate;
   if it stops acknowledging that too, the connection is gone. */
static int      g_rate_fixed, g_rate_fell_back, g_noack_run;
#define NOACK_FALLBACK 16
#define NOACK_LOST     48
static int      g_lost;                            /* the router went away: deauth, disassoc, beacons stopped */
static uint16_t g_lost_reason;
/* v0.9.16.1: the HP, 13 Dec: the firmware's beacon-loss event came ~30 s
   after every join with the router at -39 dBm. It is a hint, not proof:
   ask the router (ARP for it, over Wi-Fi) and give up only if 8 asks a
   second apart bring nothing back. */
static int      g_bcn_check, g_bcn_false;
static uint32_t g_my_ip, g_my_gw;
static int g_ftype[16];                 /* frames by PKT_TYPE */
static int g_fdrop[6];                  /* 0 short, 1 type, 2 FCS/band, 3 802.3, 4 too short after header, 5 not beacon */
static char g_fsum[6][72]; static int g_nfsum;

static void (*g_hdrtrans_sink)(const uint8_t *e, uint32_t len, uint32_t d1);   /* v0.9.15.23 */
static void on_frame_(const uint8_t *b, uint32_t len, int ring)
{
    g_frames++;
    if (len < 24) { g_fdrop[0]++; return; }
    uint32_t d0 = le32(b), d1 = le32(b + 4), d2 = le32(b + 8), d3 = le32(b + 12);
    uint32_t type = (d0 >> 27) & 0x1f, flag = (d0 >> 16) & 0xf;
    g_ftype[type & 15]++;
    if (g_nfsum < 6) {
        const uint8_t *h = b + 24;
        if (d1 & (1u << 14)) h += 16;
        if (d1 & (1u << 11)) h += 16;
        if (d1 & (1u << 12)) h += 8;
        if (d1 & (1u << 13)) h += (d1 & (1u << 15)) ? 80 : 8;
        h += 2 * ((d2 >> 14) & 3);
        klog_snprintf(g_fsum[g_nfsum++], 72, "r%d t%u f%u len %u/%u grp %x ofs %u fc %02x %02x",
                      ring, type, flag, d0 & 0xffffu, len, (d1 >> 11) & 0x1f, (unsigned)(h - b),
                      h + 1 < b + len ? h[0] : 0, h + 1 < b + len ? h[1] : 0);
    }
    /* mt7921_queue_rx_skb: NORMAL, NORMAL_MCU (8), and RX_EVENT with flag 1
       (which it renames NORMAL_MCU) all go to mt7921_mac_fill_rx */
    if (type == 0) {                                        /* PKT_TYPE_TXS: 8-dword entries after 2 dwords */
        for (const uint8_t *x = b + 8; x + 32 <= b + len; x += 32) {
            uint32_t s0 = le32(x), s3 = le32(x + 12);
            uint8_t pid = (uint8_t)(s3 >> 24);
            if (pid < 128) g_txs_st[pid] = (s0 & (7u << 16)) ? (uint8_t)(0x80 | ((s0 >> 16) & 7)) : 0;
            if (pid < 128 && g_txs_data[pid]) {             /* v0.9.15.23: a data frame of ours */
                g_txs_data[pid] = 0;
                if (s0 & (7u << 16)) {
                    g_wtx_noack++; g_noack_run++;
                    if (!g_rate_fixed && g_noack_run >= NOACK_FALLBACK) {
                        g_rate_fixed = 1; g_rate_fell_back = 1; g_noack_run = 0;
                        klog(KLOG_WARN, "wifi: %d data frames in a row not acknowledged at the card's rates; back to the fixed rate", NOACK_FALLBACK);
                    } else if (g_noack_run >= NOACK_LOST && !g_lost) { g_lost = 1; g_lost_reason = 0xfffe; }
                } else { g_wtx_ack++; g_noack_run = 0; }
            }
            g_txs_n++;
        }
        return;
    }
    if (type != 2 && type != 8 && !(type == 7 && flag == 1)) { g_fdrop[1]++; return; }
    if (d1 & ((1u << 27) | (1u << 28))) { g_fdrop[2]++; return; }   /* FCS error / band 1 */
    uint32_t total = d0 & 0xffffu;
    if (total && total < len) len = total;
    if (d2 & (1u << 13)) {                                  /* turned into 802.3 by the card */
        /* v0.9.15.23: these were thrown away -- right while scanning (a
           data frame is not a beacon), wrong once connected: with
           RX_HDR_TRANS_EN set (mac_init, as Linux does) the card may hand
           a data frame over as DA, SA, EtherType, payload, and Linux's
           mt7921_mac_fill_rx takes those as they are. */
        g_fdrop[3]++;
        if (g_hdrtrans_sink) {
            const uint8_t *q = b + 24;
            if (d1 & (1u << 14)) q += 16;
            if (d1 & (1u << 11)) q += 16;
            if (d1 & (1u << 12)) q += 8;
            if (d1 & (1u << 13)) { q += 8; if (d1 & (1u << 15)) q += 72; }
            q += 2 * ((d2 >> 14) & 3);
            if (q + 14 <= b + len) g_hdrtrans_sink(q, (uint32_t)(b + len - q), d1);
        }
        return;
    }
    const uint8_t *p = b + 24;                              /* 6 words */
    int rssi = 0;
    if (d1 & (1u << 14)) p += 16;                           /* group 4 */
    if (d1 & (1u << 11)) p += 16;                           /* group 1 */
    if (d1 & (1u << 12)) p += 8;                            /* group 2 */
    if (d1 & (1u << 13)) {                                  /* group 3: P-RXV */
        uint32_t v1 = le32(p + 4);
        p += 8;
        if (d1 & (1u << 15)) { p += 24; v1 = le32(p); p += 48; }   /* group 5 */
        rssi = ((int)(v1 & 0xff) - 220) / 2;
    }
    p += 2 * ((d2 >> 14) & 3);                              /* header padding */
    g_last_d1 = d1; g_last_d4 = le32(b + 16);
    if (g_join_sink && p + 24 <= b + len) { g_join_sink(p, (uint32_t)(b + len - p), rssi); return; }
    if (p + 36 > b + len) { g_fdrop[4]++; return; }
    const uint8_t *end = b + len;
    uint8_t fc = p[0];
    if (fc != 0x80 && fc != 0x50) { g_fdrop[5]++; return; } /* beacon / probe response */
    const uint8_t *bssid = p + 16;
    uint16_t cap = (uint16_t)(p[34] | p[35] << 8);
    int ch = (int)((d3 >> 8) & 0xff), sec = (cap & 0x10) ? SEC_WEP : SEC_OPEN;
    char ssid[33] = "";
    uint8_t rates[16], nrates = 0, group = 0, psk = 0, dtim = 1;
    uint8_t ht = 0, wmm = 0, ht_ampdu = 0, ht_mcs0 = 0, ht_mcs1 = 0; uint16_t ht_cap = 0;   /* v0.9.16 */
    for (const uint8_t *ie = p + 36; ie + 2 <= end && ie + 2 + ie[1] <= end; ie += 2 + ie[1]) {
        uint8_t id = ie[0], l = ie[1];
        const uint8_t *v = ie + 2;
        if ((id == 1 || id == 50) && l) for (int k = 0; k < l && nrates < 16; k++) rates[nrates++] = v[k];
        if (id == 5 && l >= 2 && v[1]) dtim = v[1];
        if (id == 45 && l >= 26) { ht = 1; ht_cap = (uint16_t)(v[0] | v[1] << 8); ht_ampdu = v[2]; ht_mcs0 = v[3]; ht_mcs1 = v[4]; }
        if (id == 221 && l >= 5 && v[0] == 0x00 && v[1] == 0x50 && v[2] == 0xf2 && v[3] == 2) wmm = 1;
        if (id == 48 && l >= 8) {
            group = v[5];
            uint32_t npw2 = (uint32_t)(v[6] | v[7] << 8);
            const uint8_t *a2 = v + 8 + 4 * npw2;
            if (a2 + 2 <= v + l)
                for (uint32_t k = 0, na = (uint32_t)(a2[0] | a2[1] << 8); k < na && a2 + 6 + 4 * k <= v + l; k++)
                    if (a2[2 + 4 * k] == 0x00 && a2[3 + 4 * k] == 0x0f && a2[4 + 4 * k] == 0xac && a2[5 + 4 * k] == 2) psk = 1;
        }
        if (id == 0 && l <= 32) { int k = 0; for (; k < l; k++) ssid[k] = (v[k] >= 32 && v[k] < 127) ? (char)v[k] : '?'; ssid[k] = 0; }
        else if (id == 3 && l >= 1) ch = v[0];
        else if (id == 48 && l >= 8) {                       /* RSN: WPA2, or WPA3 when SAE */
            sec = sec < SEC_WPA2 ? SEC_WPA2 : sec;
            /* version (2), group suite (4), pairwise count (2) + suites, AKM count (2) + suites */
            uint32_t npw = (uint32_t)(v[6] | v[7] << 8);
            const uint8_t *a = v + 8 + 4 * npw;
            if (a + 2 <= v + l) {
                uint32_t nak = (uint32_t)(a[0] | a[1] << 8);
                for (uint32_t k = 0; k < nak && a + 2 + 4 * k + 4 <= v + l; k++) {
                    const uint8_t *s4 = a + 2 + 4 * k;
                    if (s4[0] == 0x00 && s4[1] == 0x0f && s4[2] == 0xac && (s4[3] == 8 || s4[3] == 24)) sec = SEC_WPA3;
                }
            }
        }
        else if (id == 221 && l >= 4 && v[0] == 0x00 && v[1] == 0x50 && v[2] == 0xf2 && v[3] == 1 && sec < SEC_WPA) sec = SEC_WPA;
    }
    for (int i = 0; i < g_nbss; i++)
        if (!memcmp(g_bss[i].bssid, bssid, 6)) {
            if (rssi && (rssi > g_bss[i].rssi || !g_bss[i].rssi)) g_bss[i].rssi = rssi;
            if (!g_bss[i].ssid[0] && ssid[0]) memcpy(g_bss[i].ssid, ssid, sizeof ssid);
            g_bss[i].seen++;
            return;
        }
    if (g_nbss >= MAX_BSS) return;
    bss_t *n = &g_bss[g_nbss++];
    memcpy(n->bssid, bssid, 6); memcpy(n->ssid, ssid, sizeof ssid);
    n->ch = ch; n->rssi = rssi; n->sec = sec; n->seen = 1;
    memcpy(n->rates, rates, nrates); n->nrates = nrates;
    n->bint = (uint16_t)(p[32] | p[33] << 8); n->cap = cap;
    n->group = group; n->psk = psk; n->dtim = dtim;
    n->ht = ht; n->wmm = wmm; n->ht_cap = ht_cap; n->ht_ampdu = ht_ampdu; n->ht_mcs[0] = ht_mcs0; n->ht_mcs[1] = ht_mcs1;
}

static void on_frame(const uint8_t *b, uint32_t len) { on_frame_(b, len, 2); }

/* everything before a scan, once per `wifi start` */
static int scan_prepare(line_fn line)
{
    {   /* EFUSE_BUFFER_MODE: calibration from the chip's own efuse */
        uint8_t r[4] = { 0, 1, 0, 0 };
        if (mcu(MCU_EXT(0x21), r, 4, 1) < 0) { line("The firmware did not take the calibration mode."); return -1; }
    }
    mac_init();
    {   /* MAC_INIT_CTRL: enable band 0 */
        uint8_t r[4] = { 1, 0, 0, 0 };
        if (mcu(MCU_EXT(0x46), r, 4, 1) < 0) { line("MAC enable: no answer."); return -1; }
    }
    {   /* SET_CHAN_DOMAIN: the Netherlands' channels; DFS ones listen-only */
        static uint8_t r[12 + 40 * 8];
        static const uint8_t c5[] = { 36, 40, 44, 48, 52, 56, 60, 64, 100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140 };
        memset(r, 0, sizeof r);
        r[0] = 'N'; r[1] = 'L'; r[5] = 3; r[6] = 3;
        int n = 0;
        for (int ch = 1; ch <= 13; ch++, n++) { r[12 + n * 8] = (uint8_t)ch; }
        for (unsigned k = 0; k < sizeof c5; k++, n++) {
            r[12 + n * 8] = c5[k];
            if (c5[k] >= 52) r[12 + n * 8 + 4] = 0x0a;      /* NO_IR | RADAR */
        }
        r[8] = 13; r[9] = (uint8_t)sizeof c5;
        mcu(0x0f | MCU_CE, r, 12 + (uint32_t)n * 8, 0);
    }
    {   /* SET_RX_PATH (mt7921_mcu_set_chan_info): channel 1, 20 MHz */
        static uint8_t r[76];
        memset(r, 0, sizeof r);
        r[0] = 1; r[1] = 1; r[2] = 0;
        r[3] = g_nss; r[4] = (uint8_t)((1u << g_nss) - 1);
        if (mcu(MCU_EXT(0x4e), r, sizeof r, 1) < 0) { line("Receive path: no answer."); return -1; }
    }
    {   /* SET_RX_FILTER: on, and frames for other networks too */
        static uint8_t r[68];
        memset(r, 0, sizeof r);
        r[4] = 1;
        uint32_t fif = (1u << 31) | (1u << 6);
        memcpy(r + 8, &fif, 4);
        mcu(0x0a | MCU_CE, r, sizeof r, 0);
    }
    {   /* uni_add_dev: a station interface, own MAC, index 0 */
        uint8_t dev[16];
        memset(dev, 0, sizeof dev);
        dev[4] = 0; dev[6] = 12; dev[8] = 1;                 /* tag DEV_INFO_ACTIVE, len 12, active */
        memcpy(dev + 10, g_mac, 6);
        int n = mcu(0x01 | MCU_UNI, dev, sizeof dev, 1);
        if (n < 0 || (n >= 8 && le32(g_ans + 36 + 4))) { SAY("Adding the interface: %s.", n < 0 ? "no answer" : "refused"); return -1; }
        uint8_t bss[4 + 32];
        memset(bss, 0, sizeof bss);
        bss[4] = 0; bss[6] = 32;                             /* tag BASIC, len 32 */
        bss[8] = 1;                                          /* active */
        uint32_t ct = 0x10001;                               /* CONNECTION_INFRA_STA */
        memcpy(bss + 12, &ct, 4);
        bss[16] = 1;                                         /* conn_state */
        bss[24] = WCID_BSS; bss[30] = WCID_BSS;              /* v0.9.15.16: bmc_tx_wlan_idx, sta_idx -- Linux's 19 */
        n = mcu(0x02 | MCU_UNI, bss, sizeof bss, 1);
        if (n < 0 || (n >= 8 && le32(g_ans + 36 + 4))) { SAY("Adding the network slot: %s.", n < 0 ? "no answer" : "refused"); return -1; }
    }
    line("Radio set up: calibration, MAC on, channels for NL, receive path, interface 0.");
    g_scan_ready = 1;
    return 0;
}

/* v0.9.18.8: what earlier scans heard, for 2 minutes. At Kyan's grandma's
   three scans in a row missed the router that the first one heard at
   -46 dBm; a passive scan listens to each channel only briefly. */
extern uint32_t boot_ms(void) __attribute__((weak));
#define MAX_SEEN 32
#define SEEN_MS 120000u
static bss_t g_seen[MAX_SEEN]; static uint32_t g_seen_ms[MAX_SEEN]; static int g_nseen;
static int remember_scan(line_fn line)
{
    if (!boot_ms) return 0;
    uint32_t now = boot_ms();
    for (int i = 0; i < g_nbss; i++) {
        int k = 0;
        while (k < g_nseen && memcmp(g_seen[k].bssid, g_bss[i].bssid, 6)) k++;
        if (k == g_nseen) {
            if (g_nseen < MAX_SEEN) g_nseen++;
            else { k = 0; for (int j = 1; j < MAX_SEEN; j++) if (now - g_seen_ms[j] > now - g_seen_ms[k]) k = j; }
        }
        g_seen[k] = g_bss[i]; g_seen_ms[k] = now;
    }
    int added = 0;
    for (int k = 0; k < g_nseen && g_nbss < MAX_BSS; k++) {
        uint32_t age = now - g_seen_ms[k];
        if (age > SEEN_MS) continue;
        int i = 0;
        while (i < g_nbss && memcmp(g_bss[i].bssid, g_seen[k].bssid, 6)) i++;
        if (i < g_nbss) continue;
        g_bss[g_nbss++] = g_seen[k];                         /* after the ones heard now: the numbers above stay */
        bss_t *n = &g_bss[g_nbss - 1];
        SAY("%2u. %s  ch %u  %d dBm  %s  %s  (heard %u s ago)", (uint32_t)g_nbss, mac_str(n->bssid), n->ch, n->rssi, SEC_NAME[n->sec],
            n->ssid[0] ? n->ssid : "(hidden)", age / 1000);
        added++;
    }
    return added;
}

static void sort_bss(void)
{
    for (int i = 1; i < g_nbss; i++)
        for (int j = i; j > 0 && g_bss[j].rssi > g_bss[j - 1].rssi; j--) { bss_t t = g_bss[j]; g_bss[j] = g_bss[j - 1]; g_bss[j - 1] = t; }
}

/* v0.9.19: Kyan -- "wifi keeps on [needing] about 30 sec to 1-2 min".
   A scan listened on all 32 channels before anything could be joined.
   Auto-join now first listens only on the channels the saved networks
   were last found on (shell/wifimgr.c keeps them), which takes a moment,
   and does the full scan only when none of them answered there. */
static const uint8_t *g_quick_ch; static int g_quick_n;
static int scan_list(line_fn line);
int mt7902_scan(line_fn line);
int mt7902_scan_quick(const uint8_t *ch, int n, line_fn line)
{
    if (n <= 0) return mt7902_scan(line);
    g_quick_ch = ch; g_quick_n = n > 32 ? 32 : n;
    int r = scan_list(line);
    g_quick_ch = 0; g_quick_n = 0;
    return r;
}
/* the channel of the strongest router by that name in the last scan, 0 none */
int mt7902_bss_channel(const char *ssid)
{
    int best = -1;
    for (int i = 0; i < g_nbss; i++)
        if (!strcmp(g_bss[i].ssid, ssid) && (best < 0 || g_bss[i].rssi > g_bss[best].rssi)) best = i;
    return best < 0 ? 0 : g_bss[best].ch;
}

/* `wifi scan` */
int mt7902_scan(line_fn line){ g_quick_ch = 0; g_quick_n = 0; return scan_list(line); }
static int scan_list(line_fn line)
{
    if (!g_fw_up) { line("Starting the card first (wifi start)..."); if (mt7902_start(line) < 0) return -1; }
    if (!g_scan_ready && scan_prepare(line) < 0) return -1;

    /* mt76_connac_hw_scan_req: passive, every channel, split scan */
    static uint8_t r[1186];
    memset(r, 0, sizeof r);
    static uint8_t scan_seq;
    scan_seq = (uint8_t)((scan_seq + 1) & 0x7f);
    r[0] = scan_seq; r[1] = 0; r[2] = 0; r[3] = 1;          /* seq, bss 0, passive, wildcard SSID */
    r[6] = 1u << 5;                                          /* SCAN_FUNC_SPLIT_SCAN */
    r[7] = 1;                                                /* version */
    /* v0.9.15.8: the channels listed (channel_type 4), not "all": on the
       HP, "all" finished in 844 ms with nothing heard. 13 at 2.4 GHz and
       19 at 5 GHz is exactly the 32 the request holds. */
    {
        static const uint8_t c5[] = { 36, 40, 44, 48, 52, 56, 60, 64, 100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140 };
        int n = 0;
        if (g_quick_n) for (int k = 0; k < g_quick_n; k++, n++) { r[160 + 2 * n] = g_quick_ch[k] > 14 ? 2 : 1; r[161 + 2 * n] = g_quick_ch[k]; }
        else {
        for (int ch = 1; ch <= 13; ch++, n++) { r[160 + 2 * n] = 1; r[161 + 2 * n] = (uint8_t)ch; }
        for (unsigned k = 0; k < sizeof c5 && n < 32; k++, n++) { r[160 + 2 * n] = 2; r[161 + 2 * n] = c5[k]; }
        }
        r[158] = 4; r[159] = (uint8_t)n;
    }
    memset(r + 1110, 0xff, 6);                               /* bssid: any */
    g_nbss = 0; g_frames = 0; g_scan_done = 0; g_wake_rx = 0;
    memset(g_ftype, 0, sizeof g_ftype); memset(g_fdrop, 0, sizeof g_fdrop); g_nfsum = 0; g_nev0 = 0;
    uint32_t dma2_before = rr(RXR(2) + Q_DMA), sta_before = rr(WFDMA0 + 0x200u);
    static uint8_t done[476]; uint32_t done_len = 0;
    void (*keep_sink)(const uint8_t *, uint32_t, int) = g_join_sink;   /* v0.9.15.15: connected? beacons are not data */
    g_join_sink = 0;
    g_frame_sink = on_frame;
    if (g_quick_n) SAY("Listening on %d channel%s where saved networks were last found...", g_quick_n, g_quick_n == 1 ? "" : "s");
    else line("Listening on every channel (passive scan, about 5-10 s)...");
    if (mcu(0x03 | MCU_CE, r, sizeof r, 0) < 0) { g_frame_sink = 0; g_join_sink = keep_sink; line("The scan command did not go out."); return -1; }

    uint32_t t = 0;
    for (; t < 15000 && !g_scan_done; t++) {
        uint32_t len; uint8_t *b;
        while ((b = rx_next(&len))) {
            if (len >= 36 && b[28] == 0x0d) {                 /* MCU_EVENT_SCAN_DONE */
                g_scan_done = 1;
                done_len = len - 36 > sizeof done ? sizeof done : len - 36;
                memcpy(done, b + 36, done_len);
            }
            else {
                g_events_other++;
                uint32_t ty = len >= 4 ? (le32(b) >> 27) & 0x1f : 0, fl = len >= 4 ? (le32(b) >> 16) & 0xf : 0;
                if (ty == 8 || (ty == 7 && fl == 1)) on_frame_(b, len, 0);   /* a frame, by way of the firmware */
                else if (len >= 36) {
                    int i = 0;
                    while (i < g_nev0 && g_ev0id[i] != b[28]) i++;
                    if (i < 8) { if (i == g_nev0) { g_ev0id[i] = b[28]; g_nev0++; } g_ev0[i]++; }
                }
            }
            rx_done();
        }
        rxd_drain();
        sleep_ms(1);
    }
    rxd_drain();
    g_frame_sink = keep_sink ? on_frame : 0;                 /* connected: data keeps arriving */
    SAY("%s after %u ms: %u frames heard, %u networks.", g_scan_done ? "Scan done" : "No 'scan done' from the card", t, g_frames, g_nbss);
    /* v0.9.16.2: the card's own numbers go to the screen, and to the log
       only when nothing was found -- every auto-join scan put 15 lines of
       them into dmesg. */
    const int logd = !g_nbss;
#define SAYD(...) do { klog_snprintf(g_l, sizeof g_l, __VA_ARGS__); line(g_l); if (logd) klog(KLOG_INFO, "wifi: %s", g_l); } while (0)
    /* what the card itself says it did (mt76_connac_hw_scan_done) */
    if (done_len >= 348) {
        uint32_t nch = done[4] > 64 ? 64 : done[4];
        SAYD("Card's report: %u channels done, %u beacons (%u at 2.4 GHz, %u at 5 GHz), state %u, country %c%c",
            nch, le32(done + 8), le32(done + 340), le32(done + 344), done[5],
            done[17] >= 32 ? done[17] : '-', done[18] >= 32 ? done[18] : '-');
        static char cl[150]; int k = 0;
        for (uint32_t i = 0; i < nch && k < 140; i++) {
            klog_snprintf(cl + k, (int)sizeof cl - k, "%u:%u ", done[20 + i], done[212 + i]);
            while (cl[k]) k++;
        }
        cl[k] = 0;
        if (nch) SAYD("channel:beacons  %s", cl);
    } else if (g_scan_done) SAYD("Card's report: %u bytes, too short to read.", done_len);
    SAYD("air ring index %u -> %u, interrupt status %x -> %x, wake-RX signals %u",
        dma2_before, rr(RXR(2) + Q_DMA), sta_before, rr(WFDMA0 + 0x200u), g_wake_rx);
    if (g_frames) {
        static char tl[120]; int k = 0;
        for (int i = 0; i < 16 && k < 110; i++)
            if (g_ftype[i]) { klog_snprintf(tl + k, (int)sizeof tl - k, "type %d: %d  ", i, g_ftype[i]); while (tl[k]) k++; }
        tl[k] = 0;
        SAYD("frames by kind: %s", tl);
        SAYD("left out: %d short, %d not a frame, %d bad FCS/band, %d data, %d cut short, %d not a beacon",
            g_fdrop[0], g_fdrop[1], g_fdrop[2], g_fdrop[3], g_fdrop[4], g_fdrop[5]);
        for (int i = 0; i < g_nfsum; i++) SAYD("  %s", g_fsum[i]);
    }
    if (g_nev0) {
        static char el[100]; int k = 0;
        for (int i = 0; i < g_nev0 && k < 90; i++) { klog_snprintf(el + k, (int)sizeof el - k, "%02x x%d  ", g_ev0id[i], g_ev0[i]); while (el[k]) k++; }
        el[k] = 0;
        SAYD("other answers from the card: %s", el);
    }
#undef SAYD
    g_join_sink = keep_sink;
    sort_bss();
    for (int i = 0; i < g_nbss; i++) {
        bss_t *n = &g_bss[i];
        SAY("%2u. %s  ch %u  %d dBm  %s  %s", (uint32_t)(i + 1), mac_str(n->bssid), n->ch, n->rssi, SEC_NAME[n->sec], n->ssid[0] ? n->ssid : "(hidden)");
    }
    const int heard = g_nbss;
    remember_scan(line);
    if (!heard) line(g_frames ? "Frames came in, but none was a beacon." : "Nothing heard. A photo of this helps.");
    if (g_nbss) line("Step 3 of 5 done: the networks around you. Next: wifi join <name> (or its number in this list).");
    return g_nbss ? 0 : -1;
}

/* ── v0.9.15.11: step 4a, joining a network ───────────────────────────
   What mac80211 + mt7921 do for a station, in the same order:
     sta_add (STA_REC_UPDATE, state NONE) -> mgd_prepare_tx (ROC, JOIN)
     -> authentication -> association -> uni_add_bss + STA_REC (ASSOC)
   and then the router starts the WPA2 handshake with EAPOL message 1.
   Frames go out on TX ring 0 the way mt7921e_tx_prepare_skb() sends
   them: a 64-byte TXWI (32-byte TXD, then a hardware TXP pointing at the
   frame) on the ring, the frame in its own buffer. Legacy rates only for
   now (no HT/VHT capabilities in the association request). */
#define WCID_AP   1
static uint8_t  g_txw[N_TX][64]   __attribute__((aligned(64)));
static uint8_t  g_txf[N_TX][1600] __attribute__((aligned(64)));
static uint16_t g_token = 1, g_sn;

static const bss_t *g_jb;              /* the network being joined */
static int g_roc_held, g_roc_granted, g_auth_st = -1, g_assoc_st = -1, g_aid, g_eapol, g_got_auth, g_got_assoc;
static uint8_t g_eapol_buf[256]; static uint32_t g_eapol_len;
static int g_jrx;                      /* frames from the router seen while joining */
/* v0.9.16: 802.11n. g_fast is the setting (`wifi fast`); g_ht_try is this
   attempt asking for it; g_ht is what the router agreed to (its HT
   Capabilities in the association response). */
static int g_fast = 1, g_ht_try, g_ht, g_assoc_ht;

/* mt76_rates hw_value of the lowest rate the router calls basic */
static uint16_t mgmt_rate(const bss_t *b)
{
    static const uint8_t ofdm_hw[8] = { 11, 15, 10, 14, 9, 13, 8, 12 };
    static const uint8_t ofdm_r[8]  = { 12, 18, 24, 36, 48, 72, 96, 108 };   /* 500 kb/s units */
    static const uint8_t cck_r[4]   = { 2, 4, 11, 22 };
    int best = 255, hw = -1;
    for (int i = 0; i < b->nrates; i++) {
        uint8_t r = b->rates[i] & 0x7f;
        if (!(b->rates[i] & 0x80) || r >= best) continue;
        for (int k = 0; k < 4; k++) if (cck_r[k] == r && b->ch <= 14) { best = r; hw = k; }
        for (int k = 0; k < 8; k++) if (ofdm_r[k] == r) { best = r; hw = 0x40 | ofdm_hw[k]; }
    }
    if (hw < 0) hw = b->ch <= 14 ? 0 : (0x40 | 11);          /* 1 Mb/s, or 6 Mb/s at 5 GHz */
    return (uint16_t)hw;
}

/* one 802.11 frame out (mt76_connac2_mac_write_txwi + write_hw_txp) */
static int tx_frame(const uint8_t *f, uint32_t len, int wcid, int fixed_rate)
{
    if (len > sizeof g_txf[0]) return -1;
    int h = g_tx0_head;
    uint8_t *w = g_txw[h], *fb = g_txf[h];
    memcpy(fb, f, len);
    memset(w, 0, 64);
    uint32_t *t = (uint32_t *)w;
    uint8_t type = (f[0] >> 2) & 3, sub = (f[0] >> 4) & 15;
    uint32_t hl = (type == 2 && (sub & 8)) ? 26 : 24;
    uint32_t q = (type == 0) ? 0x10 : 1;                     /* ALTX0 for management, else AC_BE */
    t[0] = ((len + 32) & 0xffffu) | (q << 25);               /* TX_BYTES, PKT_FMT CT, Q_IDX */
    t[1] = (1u << 31) | (2u << 16) | ((hl / 2) << 11) | ((uint32_t)wcid & 0x3ff);
    t[2] = ((uint32_t)type << 4) | sub;
    t[7] = ((uint32_t)type << 20) | ((uint32_t)sub << 16);   /* v0.9.15.19: TXD7 TYPE/SUB_TYPE -- Linux sets them
                                                                 on PCIe (mt76_is_mmio); without them a data
                                                                 frame reads as management to the card */
    t[3] = 15u << 11;                                        /* REM_TX_COUNT */
    if (f[1] & 0x40) t[3] |= 1u << 1;                        /* v0.9.15.15: PROTECT_FRAME -- the card adds CCMP */
    if (fixed_rate) {
        t[2] |= (1u << 31) | (1u << 13);                     /* FIX_RATE, HTC_VLD */
        t[3] |= 1u << 28;                                    /* BA_DISABLE */
        t[6] = (1u << 2) | ((uint32_t)mgmt_rate(g_jb) << 16);   /* FIXED_BW, TX_RATE */
    }
    /* v0.9.15.14: ask for a TX status (TXD5 PID + TX_STATUS_HOST): the card
       reports whether the router acknowledged the frame */
    g_txs_pid = (uint8_t)(g_txs_pid >= 127 ? 8 : g_txs_pid < 8 ? 8 : g_txs_pid + 1);
    t[5] = g_txs_pid | (1u << 10);
    g_txs_st[g_txs_pid] = 0xff;                              /* asked, no answer yet */
    uint16_t id = g_token++ | 0x8000u; if (g_token >= 0x1000) g_token = 1;
    memcpy(w + 32, &id, 2);                                  /* msdu_id[0] | VALID */
    uint32_t a = phys(fb); uint16_t l0 = (uint16_t)((len & 0xfff) | 0x8000u);   /* LEN_LAST */
    memcpy(w + 40, &a, 4); memcpy(w + 44, &l0, 2);
    mtdesc_t *e = &g_tx0[h];
    e->buf0 = phys(w); e->buf1 = 0; e->info = 0;
    e->ctrl = SD_LEN0(64) | LAST_SEC0;
    __asm__ volatile("" ::: "memory");
    g_tx0_head = (h + 1) % N_TX;
    wr(TXR(RING_DATA) + Q_CPU, (uint32_t)g_tx0_head);
    for (uint32_t i = 0; i < 500; i++) {
        if ((rr(TXR(RING_DATA) + Q_DMA) & 0xfffu) == (uint32_t)g_tx0_head) return 0;
        sleep_ms(1);
    }
    return -1;
}

static const char *txs_str(uint8_t pid)
{
    uint8_t v = g_txs_st[pid];
    if (v == 0xff) return "no TX status from the card";
    if (v == 0) return "the router ACKed it";
    if (v & 1) return "no ACK from the router";
    if (v & 2) return "RTS timed out";
    return "queue timeout (never sent)";
}
static void mgmt_hdr(uint8_t *f, uint8_t fc0, const uint8_t *bssid)
{
    memset(f, 0, 24);
    f[0] = fc0;
    memcpy(f + 4, bssid, 6); memcpy(f + 10, g_mac, 6); memcpy(f + 16, bssid, 6);
    g_sn = (uint16_t)((g_sn + 1) & 0xfff);
    f[22] = (uint8_t)(g_sn << 4); f[23] = (uint8_t)(g_sn >> 4);
}

/* everything from the router while joining */
static void on_join_frame(const uint8_t *f, uint32_t len, int rssi)
{
    (void)rssi;
    if (!g_jb || len < 24) return;
    if (memcmp(f + 4, g_mac, 6) || memcmp(f + 10, g_jb->bssid, 6)) return;   /* to us, from it */
    g_jrx++;
    uint8_t fc0 = f[0];
    if (fc0 == 0xb0 && len >= 30) { g_auth_st = f[28] | f[29] << 8; g_got_auth = 1; }   /* authentication */
    else if ((fc0 == 0x10 || fc0 == 0x30) && len >= 30) {                    /* (re)association response */
        g_assoc_st = f[26] | f[27] << 8; g_aid = (f[28] | f[29] << 8) & 0x3fff; g_got_assoc = 1;
        g_assoc_ht = 0;
        for (const uint8_t *ie = f + 30; ie + 2 <= f + len && ie + 2 + ie[1] <= f + len; ie += 2 + ie[1])
            if (ie[0] == 45 && ie[1] >= 26) g_assoc_ht = 1;
    }
    else if ((fc0 & 0x0c) == 0x08) {                                         /* data */
        uint32_t hl = (fc0 & 0x80) ? 26 : 24;
        if (f[1] & 0x40) return;                                             /* protected: not yet */
        const uint8_t *llc = f + hl;
        if (len >= hl + 8 && llc[0] == 0xaa && llc[1] == 0xaa && llc[6] == 0x88 && llc[7] == 0x8e) {
            g_eapol_len = len - hl - 8; if (g_eapol_len > sizeof g_eapol_buf) g_eapol_len = sizeof g_eapol_buf;
            memcpy(g_eapol_buf, llc + 8, g_eapol_len);
            g_eapol++;
        }
    }
}
static void on_join_event(const uint8_t *b, uint32_t len)
{
    if (len >= 36 && b[28] == 0x27 && (b[30] & 2)) g_roc_granted = 1;   /* MCU_UNI_EVENT_ROC, unsolicited: granted */
    else {
        uint32_t ty = len >= 4 ? (le32(b) >> 27) & 0x1f : 0, fl = len >= 4 ? (le32(b) >> 16) & 0xf : 0;
        if (ty == 8 || (ty == 7 && fl == 1) || ty == 0) on_frame_(b, len, 0);   /* frames, and TX status (0) */
    }
}
/* listen for ms, both rings, until *flag (if given) is set */
static void pump(uint32_t ms, volatile int *flag)
{
    for (uint32_t t = 0; t < ms && !(flag && *flag); t++) {
        uint32_t len; uint8_t *b;
        while ((b = rx_next(&len))) { on_join_event(b, len); rx_done(); }
        rxd_drain();
        sleep_ms(1);
    }
}

/* mt76_connac_mcu_sta_cmd for the router: BASIC, PHY, RA, STATE, WTBL */
static int sta_rec(int state, int aid)
{
    static uint8_t r[160];
    const bss_t *b = g_jb;
    memset(r, 0, sizeof r);
    int o = 8;
    r[0] = 0; r[1] = WCID_AP; r[4] = 1; r[5] = 0;            /* bss 0, wlan idx, tlv append, muar 0 */
    /* STA_REC_BASIC: conn_type INFRA_AP, PORT_SECURE, peer, extra VER|NEW */
    r[o] = 0; r[o + 2] = 20;
    uint32_t ct = 0x10002; memcpy(r + o + 4, &ct, 4);
    r[o + 8] = 2; r[o + 10] = (uint8_t)aid; r[o + 11] = (uint8_t)(aid >> 8);
    memcpy(r + o + 12, b->bssid, 6);
    r[o + 18] = state ? 1 : 3;
    o += 20;
    /* the rate bitmaps, mac80211's numbering: 2.4 GHz 1,2,5.5,11,6..54; 5 GHz 6..54 */
    static const uint8_t rt[12] = { 2, 4, 11, 22, 12, 18, 24, 36, 48, 72, 96, 108 };
    uint16_t supp = 0, basic = 0; int g24 = b->ch <= 14;
    for (int i = 0; i < b->nrates; i++)
        for (int k = g24 ? 0 : 4; k < 12; k++)
            if ((b->rates[i] & 0x7f) == rt[k]) {
                int bit = g24 ? k : k - 4;
                supp |= (uint16_t)(1u << bit);
                if (b->rates[i] & 0x80) basic |= (uint16_t)(1u << bit);
            }
    /* STA_REC_PHY */
    r[o] = 0x15; r[o + 2] = 12;
    r[o + 4] = (uint8_t)basic; r[o + 5] = (uint8_t)(basic >> 8);
    r[o + 6] = g24 ? 0x03 : 0x08;                            /* HR_DSSS|ERP, or OFDM */
    r[o + 9] = (uint8_t)(2 * (b->rssi + 110));               /* rcpi */
    o += 12;
    /* STA_REC_RA: legacy rates, CCK in bits 3:0, OFDM in 13:6 */
    r[o] = 1; r[o + 2] = 16;
    uint16_t leg = g24 ? (uint16_t)(((supp >> 4) & 0xff) << 6 | (supp & 0xf)) : (uint16_t)((supp & 0xff) << 6);
    r[o + 4] = (uint8_t)leg; r[o + 5] = (uint8_t)(leg >> 8);
    o += 16;
    /* STA_REC_STATE */
    r[o] = 7; r[o + 2] = 12; r[o + 8] = (uint8_t)state;
    o += 12;
    /* v0.9.16: 802.11n, once the router said yes to it (mt76_connac_mcu_sta_tlv:
       STA_REC_HT with the router's HT capabilities; the RA's MCS bitmap and the
       PHY's HT bit; WTBL_HT with its A-MPDU factor and density) */
    int ht = state == 2 && g_ht;
    if (ht) {
        r[o - 12 - 16 + 6] = b->ht_mcs[0];                   /* STA_REC_RA rx_mcs_bitmask: MCS 0-7 */
        r[o - 12 - 16 + 7] = g_nss > 1 ? b->ht_mcs[1] : 0;   /* 8-15 with two streams */
        r[o - 12 - 16 - 12 + 6] |= 0x10;                     /* STA_REC_PHY phy_type |= HT */
        r[o - 12 - 16 - 12 + 7] = (uint8_t)((b->ht_ampdu & 3) | ((b->ht_ampdu >> 2) & 7) << 2);   /* ampdu: factor, density */
        r[o] = 0x09; r[o + 2] = 8;                           /* STA_REC_HT */
        uint16_t hc = (uint16_t)(b->ht_cap & 0x016c);        /* SMPS, short GI 20, RX STBC: what both sides do */
        r[o + 4] = (uint8_t)hc; r[o + 5] = (uint8_t)(hc >> 8);
        o += 8;
    }
    /* STA_REC_WTBL: header, GENERIC, RX, HDR_TRANS */
    int w = o;
    r[o] = 13; o += 4;
    r[o] = WCID_AP; r[o + 1] = 1; r[o + 2] = (uint8_t)(ht ? 4 : 3); o += 8;   /* wlan idx, RESET_AND_SET, TLVs */
    r[o] = 0; r[o + 2] = 20; memcpy(r + o + 4, b->bssid, 6);
    r[o + 16] = (uint8_t)aid; r[o + 17] = (uint8_t)(aid >> 8);         /* partial_aid */
    o += 20;
    r[o] = 1; r[o + 2] = 12; r[o + 5] = 1; r[o + 6] = 1; r[o + 7] = 1;   /* rca1, rca2, rv */
    o += 12;
    r[o] = 6; r[o + 2] = 8; r[o + 4] = 1; r[o + 6] = 1;       /* to_ds, no_rx_trans */
    o += 8;
    if (ht) {                                                /* WTBL_HT: ht, ldpc, af, mm */
        r[o] = 2; r[o + 2] = 8; r[o + 4] = 1; r[o + 6] = (uint8_t)(b->ht_ampdu & 3); r[o + 7] = (uint8_t)((b->ht_ampdu >> 2) & 7);
        o += 8;
    }
    r[w + 2] = (uint8_t)(o - w);
    r[2] = (uint8_t)(ht ? 6 : 5);                            /* tlv_num */
    int n = mcu(0x03 | MCU_UNI, r, (uint32_t)o, 1);
    return n < 0 ? n : (n >= 8 && le32(g_ans + 36 + 4)) ? -5 : 0;
}

/* v0.9.15.14: mt7921_bss_info_changed(BSS_CHANGED_ASSOC) -> mt7921_mcu_sta_update(NULL, ASSOC):
   the network's own entry (wcid 0, broadcast/multicast): offload_fw and no sta,
   so no BASIC -- just the WTBL with the router's address, muar 0x0e */
static int sta_rec_bss(void)
{
    static uint8_t r[64];
    memset(r, 0, sizeof r);
    r[0] = 0; r[1] = WCID_BSS; r[4] = 1; r[5] = 0x0e;
    int o = 8, w = o;
    r[o] = 13; o += 4;
    r[o] = WCID_BSS; r[o + 1] = 1; r[o + 2] = 3; o += 8;
    r[o] = 0; r[o + 2] = 20; memcpy(r + o + 4, g_jb->bssid, 6); r[o + 10] = 0x0e; o += 20;
    r[o] = 1; r[o + 2] = 12; r[o + 5] = 1; r[o + 6] = 1; r[o + 7] = 1; o += 12;
    r[o] = 6; r[o + 2] = 8; r[o + 4] = 1; r[o + 6] = 1; o += 8;
    r[w + 2] = (uint8_t)(o - w);
    r[2] = 1;
    int n = mcu(0x03 | MCU_UNI, r, (uint32_t)o, 1);
    return n < 0 ? n : 0;
}

/* mt76_connac_mcu_uni_add_bss (BASIC + QBSS) and uni_set_chctx (RLM) */
static int bss_join_(int active)
{
    const bss_t *b = g_jb;
    uint8_t r[4 + 32 + 8];
    memset(r, 0, sizeof r);
    r[4] = 0; r[6] = 32;
    r[8] = (uint8_t)active;                                  /* active (v0.9.16: 0 to leave) */
    uint32_t ct = 0x10001; memcpy(r + 12, &ct, 4);           /* CONNECTION_INFRA_STA */
    r[16] = 0;                                               /* conn_state: connected */
    memcpy(r + 18, b->bssid, 6);
    r[24] = WCID_BSS; r[30] = WCID_BSS;                      /* bmc_tx_wlan_idx, sta_idx (v0.9.15.16: 19, not 0) */
    r[26] = (uint8_t)b->bint; r[27] = (uint8_t)(b->bint >> 8);
    r[28] = b->dtim;
    r[29] = b->ch <= 14 ? 0x06 : 0x01;                       /* phymode: B|G, or A */
    if (g_ht) r[29] |= b->ch <= 14 ? 0x08 : 0x10;            /* v0.9.16: + GN, or + AN */
    r[32] = b->ch <= 14 ? 0x03 : 0x08;                       /* nonht_basic_phy */
    r[36] = 15; r[38] = 8;                                   /* QBSS, qos 0 */
    int n = mcu(0x02 | MCU_UNI, r, sizeof r, 1);
    if (n < 0 || !active) return n < 0 ? n : 0;
    uint8_t c[4 + 16];
    memset(c, 0, sizeof c);
    c[4] = 2; c[6] = 16;                                     /* RLM */
    c[8] = (uint8_t)b->ch; c[9] = (uint8_t)b->ch;            /* control, centre: 20 MHz */
    c[12] = g_nss; c[13] = (uint8_t)((1u << g_nss) - 1);
    c[14] = 1;                                               /* short slot */
    c[17] = b->ch <= 14 ? 0 : 1;                             /* nl80211 band */
    n = mcu(0x02 | MCU_UNI, c, sizeof c, 1);
    return n < 0 ? n : 0;
}

static int bss_join(void) { return bss_join_(1); }

/* v0.9.16: mt7921_mac_sta_remove for the router -- the network record off
   (uni_add_bss, not active), then the station record with only BASIC,
   conn_state DISCONNECT and extra_info VER (mt76_connac_mcu_sta_basic_tlv
   with enable false) */
static int sta_rec_remove(void)
{
    uint8_t r[8 + 20];
    memset(r, 0, sizeof r);
    r[0] = 0; r[1] = WCID_AP; r[2] = 1; r[4] = 1;
    r[8] = 0; r[10] = 20;
    uint32_t ct = 0x10002; memcpy(r + 12, &ct, 4);
    r[16] = 0;                                               /* CONN_STATE_DISCONNECT */
    memcpy(r + 20, g_jb->bssid, 6);
    r[26] = 1;                                               /* EXTRA_INFO_VER, not NEW */
    int n = mcu(0x03 | MCU_UNI, r, sizeof r, 1);
    return n < 0 ? n : 0;
}

/* mt7921_mcu_set_roc(JOIN): the card goes to the router's channel and stays */
static int roc_join(uint32_t ms)
{
    const bss_t *b = g_jb;
    uint8_t r[4 + 24];
    memset(r, 0, sizeof r);
    r[4] = 0; r[6] = 24;                                     /* UNI_ROC_ACQUIRE */
    r[8] = 0; r[9] = 1;                                      /* bss 0, token */
    r[10] = (uint8_t)b->ch; r[12] = b->ch <= 14 ? 1 : 2;     /* channel, band */
    r[14] = (uint8_t)b->ch; r[17] = (uint8_t)b->ch;          /* centre, centre from AP */
    r[19] = 0;                                               /* MT7921_ROC_REQ_JOIN */
    memcpy(r + 20, &ms, 4);
    r[24] = 0xff;                                            /* dbdc band: auto */
    g_roc_granted = 0;
    if (mcu(0x27 | MCU_UNI, r, sizeof r, 0) < 0) return -1;
    pump(1000, &g_roc_granted);
    if (g_roc_granted) g_roc_held = 1;
    return g_roc_granted ? 0 : -1;
}

/* v0.9.18.8: mt7921_mcu_abort_roc. The card keeps a granted JOIN slot until
   it is given back -- Linux gives it back after the association (and its own
   timer does when the time is up). HavenDOS never did: after a join with no
   answer at Kyan's grandma's, every scan took 6.8 s and heard only channels
   10 and 11, the router's. */
static int roc_abort(void)
{
    if (!g_roc_held) return 0;
    uint8_t r[4 + 12];
    memset(r, 0, sizeof r);
    r[4] = 1; r[6] = 12;                                     /* UNI_ROC_ABORT */
    r[8] = 0; r[9] = 1;                                      /* bss 0, token */
    r[10] = 0xff;                                            /* dbdc band: auto */
    g_roc_held = 0;
    int n = mcu(0x27 | MCU_UNI, r, sizeof r, 0);
    pump(20, 0);
    return n < 0 ? n : 0;
}

static int pick(const char *want);

/* ── v0.9.15.13: step 4b, the WPA2 four-way handshake (802.11-2020 12.7.6)
   PMK = PBKDF2-HMAC-SHA1(passphrase, SSID, 4096, 32)
   PTK = PRF-384(PMK, "Pairwise key expansion", min/max(AA,SPA) || min/max(ANonce,SNonce))
         = KCK (16) || KEK (16) || TK (16), for CCMP
   Message 2 carries the SNonce and our RSN element, MIC'd with the KCK;
   message 3's MIC is checked, its key data unwrapped with the KEK (RFC 3394)
   for the group key; message 4 answers it. Then the TK goes to the card as
   the router's pairwise key and the GTK as the network's group key
   (STA_REC_KEY_V2, mt76_connac_mcu_sta_key_tlv). */
#include "../third_party/bearssl/inc/bearssl_hash.h"
#include "../third_party/bearssl/inc/bearssl_hmac.h"
#include "../third_party/bearssl/inc/bearssl_block.h"
extern uint32_t entropy_u32(void);

static void hmac_sha1(const uint8_t *k, uint32_t kl, const uint8_t *d, uint32_t dl, uint8_t out[20])
{
    br_hmac_key_context kc; br_hmac_context c;
    br_hmac_key_init(&kc, &br_sha1_vtable, k, kl);
    br_hmac_init(&c, &kc, 0); br_hmac_update(&c, d, dl); br_hmac_out(&c, out);
}
void wpa_pmk(const char *pass, const uint8_t *ssid, uint32_t sl, uint8_t pmk[32])
{
    br_hmac_key_context kc; br_hmac_context c;
    br_hmac_key_init(&kc, &br_sha1_vtable, pass, strlen(pass));
    for (uint32_t blk = 1; blk <= 2; blk++) {
        uint8_t u[20], t[20], s[36];
        memcpy(s, ssid, sl); s[sl] = 0; s[sl + 1] = 0; s[sl + 2] = 0; s[sl + 3] = (uint8_t)blk;
        br_hmac_init(&c, &kc, 0); br_hmac_update(&c, s, sl + 4); br_hmac_out(&c, u);
        memcpy(t, u, 20);
        for (int i = 1; i < 4096; i++) {
            br_hmac_init(&c, &kc, 0); br_hmac_update(&c, u, 20); br_hmac_out(&c, u);
            for (int k = 0; k < 20; k++) t[k] ^= u[k];
        }
        memcpy(pmk + (blk - 1) * 20, t, blk == 1 ? 20 : 12);
    }
}
static void wpa_ptk(const uint8_t pmk[32], const uint8_t *aa, const uint8_t *spa,
                    const uint8_t *an, const uint8_t *sn, uint8_t ptk[48])
{
    static const char lab[] = "Pairwise key expansion";
    uint8_t d[sizeof lab + 6 + 6 + 32 + 32 + 1], h[20];
    uint32_t o = 0;
    memcpy(d, lab, sizeof lab); o = sizeof lab;               /* label and its 0 */
    int ma = memcmp(aa, spa, 6) < 0, mn = memcmp(an, sn, 32) < 0;
    memcpy(d + o, ma ? aa : spa, 6); o += 6; memcpy(d + o, ma ? spa : aa, 6); o += 6;
    memcpy(d + o, mn ? an : sn, 32); o += 32; memcpy(d + o, mn ? sn : an, 32); o += 32;
    for (int i = 0; i * 20 < 48; i++) {
        d[o] = (uint8_t)i;
        hmac_sha1(pmk, 32, d, o + 1, h);
        memcpy(ptk + i * 20, h, (48 - i * 20) < 20 ? (uint32_t)(48 - i * 20) : 20);
    }
}
/* RFC 3394 key unwrap; n 64-bit blocks of plain text. 0 if the check fails. */
int wpa_unwrap(const uint8_t kek[16], const uint8_t *c, uint32_t n, uint8_t *p)
{
    br_aes_ct_cbcdec_keys k; uint8_t a[8], b[16], iv[16];
    br_aes_ct_cbcdec_init(&k, kek, 16);
    memcpy(a, c, 8); memcpy(p, c + 8, n * 8);
    for (int j = 5; j >= 0; j--)
        for (uint32_t i = n; i >= 1; i--) {
            uint64_t t = (uint64_t)n * (uint64_t)j + i;
            memcpy(b, a, 8);
            for (int q = 0; q < 8; q++) b[7 - q] ^= (uint8_t)(t >> (8 * q));
            memcpy(b + 8, p + (i - 1) * 8, 8);
            memset(iv, 0, 16);
            br_aes_ct_cbcdec_run(&k, iv, b, 16);
            memcpy(a, b, 8); memcpy(p + (i - 1) * 8, b + 8, 8);
        }
    for (int q = 0; q < 8; q++) if (a[q] != 0xa6) return 0;
    return 1;
}

static uint8_t g_rsn_ie[22]; static uint32_t g_rsn_len;     /* exactly what the association sent */
static uint8_t g_ptk[48], g_gtk[32], g_gtk_len, g_gtk_id;
static uint8_t g_snonce[32], g_replay[8], g_pmk_keep[32];
/* v0.9.16: kept while connected, for a new pairwise key (a 4-way handshake
   the router starts again) and for `wifi` to save the network. Zeroed on
   disconnect. Never printed, never logged. */
static uint8_t g_pmk[32]; static int g_have_pmk;
static const uint8_t *g_kck = g_ptk;                        /* the KCK the next MIC is made with */
static int g_eapol_protect;                                 /* 1: EAPOL goes out encrypted (connected) */

static void key_mic(uint8_t *e, uint32_t len)
{
    uint8_t h[20];
    memset(e + 81, 0, 16);
    hmac_sha1(g_kck, 16, e, len, h);
    memcpy(e + 81, h, 16);
}
static int send_eapol(uint8_t ver, uint16_t info, const uint8_t *nonce, const uint8_t *kd, uint32_t kdl)
{
    static uint8_t f[24 + 8 + 99 + 64];
    const bss_t *b = g_jb;
    memset(f, 0, sizeof f);
    f[0] = 0x08; f[1] = g_eapol_protect ? 0x41 : 0x01;       /* data, to the router (v0.9.16: encrypted once keys are in) */
    memcpy(f + 4, b->bssid, 6); memcpy(f + 10, g_mac, 6); memcpy(f + 16, b->bssid, 6);
    g_sn = (uint16_t)((g_sn + 1) & 0xfff);
    f[22] = (uint8_t)(g_sn << 4); f[23] = (uint8_t)(g_sn >> 4);
    static const uint8_t llc[8] = { 0xaa, 0xaa, 3, 0, 0, 0, 0x88, 0x8e };
    memcpy(f + 24, llc, 8);
    uint8_t *e = f + 32;
    uint32_t len = 99 + kdl;
    e[0] = ver; e[1] = 3; e[2] = (uint8_t)((len - 4) >> 8); e[3] = (uint8_t)(len - 4);
    e[4] = 2;                                                /* RSN key descriptor */
    e[5] = (uint8_t)(info >> 8); e[6] = (uint8_t)info;
    memcpy(e + 9, g_replay, 8);
    if (nonce) memcpy(e + 17, nonce, 32);
    e[97] = (uint8_t)(kdl >> 8); e[98] = (uint8_t)kdl;
    if (kdl) memcpy(e + 99, kd, kdl);
    key_mic(e, len);
    return tx_frame(f, 32 + len, WCID_AP, 1);
}
/* STA_REC_KEY_V2 for one CCMP key */
static int install_key(int wcid, int pairwise, uint8_t id, const uint8_t *key)
{
    uint8_t r[8 + 44];
    memset(r, 0, sizeof r);
    r[0] = 0; r[1] = (uint8_t)wcid; r[2] = 1; r[4] = 1;
    r[5] = pairwise ? 0 : 0x0e;                              /* muar: the router's, or "no station" */
    r[8] = 17; r[10] = 44;                                   /* STA_REC_KEY_V2 */
    r[12] = 0; r[13] = 1;   /* v0.9.15.18: add = mac80211 SET_KEY, which is 0 (1 is DISABLE_KEY!); one cipher */
    r[16] = 5; r[17] = 36; r[18] = id; r[19] = 16;           /* AES-CCMP, key id, 16 bytes */
    memcpy(r + 20, key, 16);
    int n = mcu(0x03 | MCU_UNI, r, sizeof r, 1);
    return n < 0 ? n : (n >= 8 && le32(g_ans + 36 + 4)) ? -5 : 0;
}

/* the handshake, from message 1 (already in g_eapol_buf) to message 4 */
static uint8_t g_eapol_buf_m1[256];
/* the GTK KDE out of unwrapped key data */
static void take_gtk(const uint8_t *kd, uint32_t n)
{
    for (uint32_t o = 0; o + 2 <= n && kd[o] != 0; o += 2u + kd[o + 1])
        if (kd[o] == 0xdd && kd[o + 1] >= 6 + 16 && o + 2u + kd[o + 1] <= n &&
            kd[o + 2] == 0x00 && kd[o + 3] == 0x0f && kd[o + 4] == 0xac && kd[o + 5] == 1) {
            g_gtk_id = kd[o + 6] & 3;
            g_gtk_len = (uint8_t)(kd[o + 1] - 6); if (g_gtk_len > 32) g_gtk_len = 32;
            memcpy(g_gtk, kd + o + 8, g_gtk_len);
        }
}

static int handshake(const uint8_t *pmk_in, line_fn line)
{
    const bss_t *b = g_jb;
    uint8_t pmk[32];
    memcpy(g_eapol_buf_m1, g_eapol_buf, sizeof g_eapol_buf_m1);
    memcpy(pmk, pmk_in, 32);
    g_kck = g_ptk; g_eapol_protect = 0;
    /* v0.9.15.16: the router may have sent message 1 again while that ran, each
       time with a higher replay counter -- answer the newest, not the first */
    g_eapol = 0;
    pump(30, 0);
    if (g_eapol && !((g_eapol_buf[5] << 8 | g_eapol_buf[6]) & 0x0100)) {
        SAY("  (message 1 came again meanwhile; answering the newest)");
        memcpy(g_eapol_buf_m1, g_eapol_buf, sizeof g_eapol_buf_m1);
    } else memcpy(g_eapol_buf, g_eapol_buf_m1, sizeof g_eapol_buf_m1);
    {   /* SNonce: the kernel's entropy, our MAC and the ANonce, through SHA-1 */
        br_sha1_context c; uint8_t h[20]; uint32_t r[8];
        for (int i = 0; i < 8; i++) r[i] = entropy_u32();
        br_sha1_init(&c); br_sha1_update(&c, r, sizeof r); br_sha1_update(&c, g_mac, 6);
        br_sha1_update(&c, g_eapol_buf + 17, 32); br_sha1_out(&c, h);
        memcpy(g_snonce, h, 20);
        for (int i = 0; i < 8; i++) r[i] = entropy_u32();
        br_sha1_init(&c); br_sha1_update(&c, r, sizeof r); br_sha1_update(&c, h, 20); br_sha1_out(&c, h);
        memcpy(g_snonce + 20, h, 12);
    }
    uint8_t anonce[32], ver = g_eapol_buf[0];
    memcpy(anonce, g_eapol_buf + 17, 32);
    memcpy(g_replay, g_eapol_buf + 9, 8);
    wpa_ptk(pmk, b->bssid, g_mac, anonce, g_snonce, g_ptk);
    memcpy(g_pmk_keep, pmk, 32);

    int repeats = 0;
    for (int tries = 0; tries < 3; tries++) {
        g_eapol = 0;
        if (send_eapol(ver, 0x010a, g_snonce, g_rsn_ie, g_rsn_len) < 0) { line("Message 2 did not leave the ring."); return -1; }
        uint8_t pid = g_txs_pid;
        if (!tries) line("Sent message 2 of 4. Waiting for message 3...");
        pump(1500, &g_eapol);
        if (g_eapol) pump(20, 0);                            /* anything right behind it: keep the newest */
        SAY("  message 2 (try %d): %s.", tries + 1, txs_str(pid));
        if (!g_eapol) continue;
        uint8_t *e = g_eapol_buf;
        uint16_t info = (uint16_t)(e[5] << 8 | e[6]);
        if (!(info & 0x0100)) {                               /* no MIC: message 1 again */
            memcpy(g_replay, e + 9, 8);
            repeats++;
            if (memcmp(e + 17, anonce, 32)) {                   /* a new ANonce: start over with it */
                memcpy(anonce, e + 17, 32);
                memcpy(pmk, g_pmk_keep, 32);
                wpa_ptk(pmk, b->bssid, g_mac, anonce, g_snonce, g_ptk);
            }
            continue;
        }
        uint32_t len = 4u + (uint32_t)(e[2] << 8 | e[3]);
        if (len > g_eapol_len || len < 99) { line("Message 3 is cut short."); return -1; }
        uint8_t mic[16], h[20];
        memcpy(mic, e + 81, 16); memset(e + 81, 0, 16);
        hmac_sha1(g_ptk, 16, e, len, h);
        if (memcmp(mic, h, 16)) {
            line("Message 3's check (MIC) does not match: the password is wrong.");
            return -2;
        }
        if (memcmp(e + 17, anonce, 32)) { line("Message 3 has a different ANonce than message 1."); return -1; }
        memcpy(g_replay, e + 9, 8);
        uint32_t kdl = (uint32_t)(e[97] << 8 | e[98]);
        g_gtk_len = 0;
        if ((info & 0x1000) && kdl >= 24 && kdl % 8 == 0 && 99 + kdl <= len) {   /* encrypted key data */
            static uint8_t kd[256];
            if (kdl - 8 > sizeof kd || !wpa_unwrap(g_ptk + 16, e + 99, (kdl - 8) / 8, kd)) { line("The group key did not unwrap."); return -1; }
            take_gtk(kd, kdl - 8);
        }
        SAY("Message 3 of 4 checks out (MIC good)%s.", g_gtk_len ? ", group key received" : "");
        if (send_eapol(ver, 0x030a, 0, 0, 0) < 0) { line("Message 4 did not leave the ring."); return -1; }
        line("Sent message 4 of 4.");
        /* v0.9.15.16 on the HP: group frames came in "sec 0, CM, key id 1" -- the
           entry the card matched them to had no key 1. Linux gives the GTK to the
           interface's entry (19); the router's entry (1) gets it too now, under
           its own key id, and the pairwise key last so key 0 stays the TX key. */
        if (g_gtk_len && install_key(WCID_BSS, 0, g_gtk_id, g_gtk) < 0) line("(the card did not confirm the group key)");
        if (g_gtk_len && install_key(WCID_AP, 1, g_gtk_id, g_gtk) < 0) line("(the card did not take the group key on the router's entry)");
        if (install_key(WCID_AP, 1, 0, g_ptk + 32) < 0) line("(the card did not confirm the pairwise key)");
        memcpy(g_pmk, g_pmk_keep, 32); g_have_pmk = 1;      /* v0.9.16: for a rekey, and to save the network */
        memset(g_pmk_keep, 0, 32);
        return 0;
    }
    SAY("No message 3 came; the router sent message 1 again %d times.", repeats);
    if (repeats && g_txs_st[g_txs_pid] == 0)
        line("The router heard message 2 and did not accept it: most likely the password (capitals count). A photo of this helps.");
    else line("A photo of this helps.");
    memset(g_pmk_keep, 0, 32);
    return -1;
}


/* ── v0.9.15.15: step 5, the data path ─────────────────────────────────
   The network stack (net/) speaks Ethernet. Out: an Ethernet frame
   becomes an 802.11 data frame to the router (ToDS, Protected -- the
   card inserts the CCMP header and MIC, as with mac80211 and no IV flags
   in mt7921_set_key), LLC/SNAP in front of the EtherType. In: a data
   frame from the router (FromDS), decrypted by the card -- mt7921_mac_
   fill_rx: SEC_MODE set and neither CM nor CLM means decrypted, IV and
   MIC stripped -- turned back into DA, SA, EtherType, payload. */
#define WQ_N 64   /* v0.9.15.20: a TLS answer is many frames at once */
static uint8_t  g_wq[WQ_N][1536]; static uint16_t g_wql[WQ_N];
static int      g_wqh, g_wqt, g_connected, g_netdev = -1;
static uint32_t g_wrx, g_wtx, g_wdrop_enc;
static char     g_wdrop_sum[4][64]; static int g_nwdrop;
static uint32_t g_w_us, g_w_group, g_w_arp, g_w_ip, g_w_dhcp;   /* v0.9.15.19: what came back */
static uint32_t g_w_amsdu;                                        /* v0.9.15.20: A-MSDU pieces taken */

static void on_data_frame(const uint8_t *f, uint32_t len, int rssi)
{
    (void)rssi;
    if (!g_jb || len < 24) return;
    uint8_t fc0 = f[0], fc1 = f[1];
    /* v0.9.16: the router sending us away (deauthentication, disassociation) */
    if ((fc0 == 0xc0 || fc0 == 0xa0) && !memcmp(f + 10, g_jb->bssid, 6) && (!memcmp(f + 4, g_mac, 6) || (f[4] & 1))) {
        if (!g_lost) { g_lost = 1; g_lost_reason = len >= 26 ? (uint16_t)(f[24] | f[25] << 8) : 0; }
        return;
    }
    if ((fc0 & 0x0c) != 0x08 || (fc1 & 3) != 2) return;          /* data, FromDS only */
    if (memcmp(f + 10, g_jb->bssid, 6)) return;                   /* from our router */
    if (!(f[4] & 1) && memcmp(f + 4, g_mac, 6)) return;           /* to us, or group */
    uint32_t hl = 24;
    if (fc0 & 0x80) hl += 2;                                      /* QoS */
    if ((fc0 & 0x80) && (fc1 & 0x80)) hl += 4;                    /* HT control */
    if (fc1 & 0x40) {                                             /* protected: must be decrypted */
        uint32_t sm = (g_last_d1 >> 16) & 0x1f;
        if (!sm || (g_last_d1 & ((1u << 23) | (1u << 24) | (1u << 25)))) {
            if (g_nwdrop < 4)       /* what the card said about it, and the key id in its CCMP header */
                klog_snprintf(g_wdrop_sum[g_nwdrop++], 64, "%s, sec %u%s%s%s, key id %u",
                              (f[4] & 1) ? "group" : "to us", sm, (g_last_d1 & (1u << 23)) ? " CM" : "",
                              (g_last_d1 & (1u << 24)) ? " CLM" : "", (g_last_d1 & (1u << 25)) ? " ICV" : "",
                              len >= hl + 4 ? (uint32_t)(f[hl + 3] >> 6) : 9u);
            g_wdrop_enc++; return;
        }
    }
    if ((fc0 & 0x40) || len < hl + 8) return;                     /* null data */
    const uint8_t *l = f + hl;
    if (l[0] == 0xaa && l[1] == 0xaa && l[6] == 0x88 && l[7] == 0x8e) {   /* EAPOL (rekey; v0.9.16: decrypted ones too) */
        g_eapol_len = len - hl - 8; if (g_eapol_len > sizeof g_eapol_buf) g_eapol_len = sizeof g_eapol_buf;
        memcpy(g_eapol_buf, l + 8, g_eapol_len); g_eapol++;
        return;
    }
    const uint8_t *da = f + 4, *sa = f + 16;                      /* DA = A1, SA = A3 */
    uint32_t pl = len - hl - 8;
    /* v0.9.15.20: A-MSDU. Big downloads (TLS certificates, web pages) come as
       A-MSDUs; the card splits them (MDP_DCR0 DAMSDU_EN) into one frame per
       piece: header, 2 bytes of padding (mt7921_mac_fill_rx pulls them),
       then the piece's own DA, SA, length, LLC/SNAP. Without this every big
       answer was dropped: ping and DHCP worked, HTTPS failed. */
    if ((fc0 & 0x80) && ((f[24] & 0x80) || (g_last_d4 & 3))) {
        const uint8_t *q = 0;
        for (uint32_t off = 0; off <= 2 && !q; off += 2) {           /* with or without the padding */
            const uint8_t *c = f + hl + off;
            if (c + 14 + 8 <= f + len && c[14] == 0xaa && c[15] == 0xaa && c[16] == 3) q = c;
        }
        if (!q) {   /* no piece header: plain LLC right after the padding */
            if (len >= hl + 10 && f[hl + 2] == 0xaa && f[hl + 3] == 0xaa && f[hl + 4] == 3) { l = f + hl + 2; pl = len - hl - 10; }
            else return;
        } else {
            uint32_t sl = (uint32_t)(q[12] << 8 | q[13]);
            da = q; sa = q + 6; l = q + 14;
            if (sl < 8 || q + 14 + sl > f + len) sl = (uint32_t)(f + len - (q + 14));
            pl = sl - 8;
        }
        g_w_amsdu++;
    }
    if (l[0] != 0xaa || l[1] != 0xaa || l[2] != 3) return;       /* only LLC/SNAP */
    if (pl + 14 > 1536) return;
    int nx = (g_wqh + 1) % WQ_N;
    if (nx == g_wqt) return;                                      /* full: dropped */
    uint8_t *e = g_wq[g_wqh];
    memcpy(e, da, 6);
    memcpy(e + 6, sa, 6);
    memcpy(e + 12, l + 6, 2 + pl);                                /* EtherType + payload */
    g_wql[g_wqh] = (uint16_t)(14 + pl);
    g_wqh = nx; g_wrx++;
    if (f[4] & 1) g_w_group++; else g_w_us++;
    if (l[6] == 0x08 && l[7] == 0x06) g_w_arp++;
    if (l[6] == 0x08 && l[7] == 0x00) {
        g_w_ip++;
        if (pl >= 28 && l[8 + 9] == 17 && l[8 + 20] == 0 && l[8 + 21] == 67) g_w_dhcp++;   /* UDP from port 67 */
    }
}
/* v0.9.15.23: a data frame the card already turned into Ethernet */
static uint32_t g_w_hdrtrans;
static void on_data_hdrtrans(const uint8_t *e, uint32_t len, uint32_t d1)
{
    if (!g_jb || len < 14 || len - 14 + 14 > 1536) return;
    if (d1 & ((1u << 23) | (1u << 24) | (1u << 25))) { g_wdrop_enc++; return; }   /* CM / CLM / ICV */
    if (memcmp(e + 6, g_mac, 6) == 0) return;                     /* our own, reflected */
    if (e[12] == 0x88 && e[13] == 0x8e) {                         /* EAPOL (rekey) */
        g_eapol_len = len - 14; if (g_eapol_len > sizeof g_eapol_buf) g_eapol_len = sizeof g_eapol_buf;
        memcpy(g_eapol_buf, e + 14, g_eapol_len); g_eapol++;
        return;
    }
    int nx = (g_wqh + 1) % WQ_N;
    if (nx == g_wqt) return;
    memcpy(g_wq[g_wqh], e, len);
    g_wql[g_wqh] = (uint16_t)len;
    g_wqh = nx; g_wrx++; g_w_hdrtrans++;
    if (e[0] & 1) g_w_group++; else g_w_us++;
    if (e[12] == 0x08 && e[13] == 0x06) g_w_arp++;
    if (e[12] == 0x08 && e[13] == 0x00) g_w_ip++;
}
static void on_conn_event(const uint8_t *b, uint32_t len)
{   /* v0.9.16: MCU_EVENT_BSS_BEACON_LOSS (eid 0x13, not a UNI event): the
       firmware stopped hearing the router -- mt7921_mcu_connection_loss_event */
    if (len >= 36 && ((le32(b) >> 27) & 0x1f) == 7 && ((le32(b) >> 16) & 0xf) != 1 && b[28] == 0x13 && !(b[30] & 2)) {
        if (!g_lost && !g_bcn_check) {
            g_bcn_check = 1;
            klog(KLOG_INFO, "wifi: the card says the router's beacons stopped; asking the router");
        }
        return;
    }
    on_join_event(b, len);
}

/* ── v0.9.16: new keys while connected ─────────────────────────────────
   The router changes keys on a timer (hostapd: the group key every hour
   by default, some routers every few minutes), and a station that does
   not answer is thrown off -- with 0.9.15 the HP would drop off Wi-Fi
   about an hour in. Two kinds (802.11-2020 12.7.6, 12.7.7):
     group key handshake  message 1/2: MIC'd with the KCK, the new GTK
                          wrapped with the KEK -> install it, answer 2/2
     a new 4-way          message 1 again, pairwise: a new PTK from the
                          PMK we kept, message 2; message 3 -> message 4,
                          then the new keys go to the card
   Both answers go out encrypted with the key in use, as Linux sends them.
   Run from the receive path and from mt7902_service(), never inside
   itself (install_key() talks to the card, which delivers more frames). */
static uint8_t  g_ptk_new[48], g_anonce_new[32];
static int      g_ptk_rekey, g_in_eapol;
static uint32_t g_rekey_group, g_rekey_ptk, g_rekey_bad;
static void eapol_connected(void)
{
    if (!g_eapol || g_in_eapol || !g_connected || !g_jb) return;
    g_in_eapol = 1;
    g_eapol = 0;
    static uint8_t e[256]; uint32_t n = g_eapol_len;
    memcpy(e, g_eapol_buf, n);
    uint16_t info; uint8_t ver; uint32_t len;
    if (n < 99 || e[1] != 3) goto out;
    info = (uint16_t)(e[5] << 8 | e[6]); ver = (uint8_t)(info & 7);
    len = 4u + (uint32_t)(e[2] << 8 | e[3]);
    if (len > n || len < 99) goto out;
    if (memcmp(e + 9, g_replay, 8) <= 0) { g_rekey_bad++; goto out; }   /* replayed (the counter is big-endian) */
    if (info & 0x0008) {                                          /* pairwise: a new 4-way */
        if (!(info & 0x0100)) {                                   /* message 1 */
            if (!g_have_pmk) goto out;
            {   br_sha1_context c; uint8_t h[20]; uint32_t r[8];
                for (int i = 0; i < 8; i++) r[i] = entropy_u32();
                br_sha1_init(&c); br_sha1_update(&c, r, sizeof r); br_sha1_update(&c, e + 17, 32); br_sha1_out(&c, h);
                memcpy(g_snonce, h, 20);
                for (int i = 0; i < 8; i++) r[i] = entropy_u32();
                br_sha1_init(&c); br_sha1_update(&c, r, sizeof r); br_sha1_update(&c, h, 20); br_sha1_out(&c, h);
                memcpy(g_snonce + 20, h, 12); }
            memcpy(g_anonce_new, e + 17, 32);
            memcpy(g_replay, e + 9, 8);
            wpa_ptk(g_pmk, g_jb->bssid, g_mac, g_anonce_new, g_snonce, g_ptk_new);
            g_kck = g_ptk_new; g_eapol_protect = 1;
            send_eapol(e[0], (uint16_t)(0x0108 | ver), g_snonce, g_rsn_ie, g_rsn_len);
            g_kck = g_ptk;
            g_ptk_rekey = 1;
            klog(KLOG_INFO, "wifi: the router started a new pairwise key");
        } else if (g_ptk_rekey) {                                 /* message 3 */
            uint8_t mic[16], h[20];
            memcpy(mic, e + 81, 16); memset(e + 81, 0, 16);
            hmac_sha1(g_ptk_new, 16, e, len, h);
            if (memcmp(mic, h, 16) || memcmp(e + 17, g_anonce_new, 32)) { g_rekey_bad++; goto out; }
            memcpy(g_replay, e + 9, 8);
            uint32_t kdl = (uint32_t)(e[97] << 8 | e[98]);
            g_gtk_len = 0;
            if ((info & 0x1000) && kdl >= 24 && kdl % 8 == 0 && 99 + kdl <= len) {
                static uint8_t kd[256];
                if (kdl - 8 <= sizeof kd && wpa_unwrap(g_ptk_new + 16, e + 99, (kdl - 8) / 8, kd)) take_gtk(kd, kdl - 8);
            }
            g_kck = g_ptk_new; g_eapol_protect = 1;
            send_eapol(e[0], (uint16_t)(0x0308 | ver), 0, 0, 0);
            memcpy(g_ptk, g_ptk_new, 48);
            g_kck = g_ptk;
            memset(g_ptk_new, 0, sizeof g_ptk_new);
            g_ptk_rekey = 0;
            if (g_gtk_len) { install_key(WCID_BSS, 0, g_gtk_id, g_gtk); install_key(WCID_AP, 1, g_gtk_id, g_gtk); }
            install_key(WCID_AP, 1, 0, g_ptk + 32);
            g_rekey_ptk++;
            klog(KLOG_OK, "wifi: new pairwise key installed");
        }
    } else if ((info & 0x0100) && (info & 0x0080)) {               /* group message 1/2: MIC, Ack */
        uint8_t mic[16], h[20];
        memcpy(mic, e + 81, 16); memset(e + 81, 0, 16);
        hmac_sha1(g_ptk, 16, e, len, h);
        if (memcmp(mic, h, 16)) { g_rekey_bad++; goto out; }
        uint32_t kdl = (uint32_t)(e[97] << 8 | e[98]);
        if (!(info & 0x1000) || kdl < 24 || kdl % 8 || 99 + kdl > len) { g_rekey_bad++; goto out; }
        static uint8_t kd[256];
        if (kdl - 8 > sizeof kd || !wpa_unwrap(g_ptk + 16, e + 99, (kdl - 8) / 8, kd)) { g_rekey_bad++; goto out; }
        g_gtk_len = 0;
        take_gtk(kd, kdl - 8);
        memset(kd, 0, sizeof kd);
        if (!g_gtk_len) { g_rekey_bad++; goto out; }
        memcpy(g_replay, e + 9, 8);
        g_kck = g_ptk; g_eapol_protect = 1;
        send_eapol(e[0], (uint16_t)(0x0300 | ver), 0, 0, 0);    /* 2/2: MIC, Secure */
        install_key(WCID_BSS, 0, g_gtk_id, g_gtk);
        install_key(WCID_AP, 1, g_gtk_id, g_gtk);
        g_rekey_group++;
        klog(KLOG_OK, "wifi: new group key (id %u) installed", (uint32_t)g_gtk_id);
    }
out:
    g_in_eapol = 0;
}

static int wifi_send(int unit, const void *data, uint16_t len)
{
    (void)unit;
    const uint8_t *e = (const uint8_t *)data;
    if (!g_connected || len < 14 || len > 1514) return -1;
    static uint8_t f[24 + 8 + 1500];
    memset(f, 0, 24);
    f[0] = 0x08; f[1] = g_jb->sec == SEC_OPEN ? 0x01 : 0x41;      /* data, ToDS, Protected unless open */
    memcpy(f + 4, g_jb->bssid, 6); memcpy(f + 10, g_mac, 6); memcpy(f + 16, e, 6);   /* BSSID, SA, DA */
    g_sn = (uint16_t)((g_sn + 1) & 0xfff);
    f[22] = (uint8_t)(g_sn << 4); f[23] = (uint8_t)(g_sn >> 4);
    static const uint8_t snap[6] = { 0xaa, 0xaa, 3, 0, 0, 0 };
    memcpy(f + 24, snap, 6);
    memcpy(f + 30, e + 12, (uint32_t)len - 12);                   /* EtherType + payload */
    g_wtx++;
    if (tx_frame(f, 30u + len - 12u, WCID_AP, g_rate_fixed) < 0) return -1;   /* v0.9.16: the card's rate control */
    g_txs_data[g_txs_pid] = 1;                                    /* v0.9.15.23: count the router's ACKs */
    return 0;   /* v0.9.15.24: 0 on success, as every other NIC here; it was the length, and TCP read that as failure */
}
static uint16_t wifi_recv(int unit, void *buf, uint16_t max)
{
    (void)unit;
    if (!g_connected) return 0;
    if (g_wqt == g_wqh) {                                         /* nothing queued: look at the rings */
        uint32_t len; uint8_t *b;
        while ((b = rx_next(&len))) { on_conn_event(b, len); rx_done(); }
        rxd_drain();
    }
    if (g_eapol) eapol_connected();                              /* v0.9.16: a rekey */
    if (g_wqt == g_wqh) return 0;
    uint16_t n = g_wql[g_wqt] < max ? g_wql[g_wqt] : max;
    memcpy(buf, g_wq[g_wqt], n);
    g_wqt = (g_wqt + 1) % WQ_N;
    return n;
}
static void wifi_mac(int unit, uint8_t mac[6]) { (void)unit; memcpy(mac, g_mac, 6); }
static int  wifi_link(int unit) { (void)unit; return g_connected; }
static const netdev_ops_t WIFI_OPS = { "Wi-Fi", wifi_send, wifi_recv, wifi_mac, wifi_link };

extern int  netdev_register(const netdev_ops_t *ops, uint8_t kind, int unit);
extern int  netdev_set_active(int i);
extern int  dhcp_request(void);
extern void dhcp_set_broadcast_flag(int on);
extern void net_set_ip(uint32_t ip, uint32_t mask, uint32_t gw);
extern uint32_t net_get_ip(void);
extern uint32_t net_get_gw(void);

/* after the handshake: the stack gets a NIC, and asks for an address */
static int go_online(line_fn line)
{
    g_connected = 1; g_eapol = 0; g_bcn_check = 0; g_wqh = g_wqt = 0; g_wrx = g_wtx = g_wdrop_enc = 0; g_nwdrop = 0;
    g_w_us = g_w_group = g_w_arp = g_w_ip = g_w_dhcp = g_w_amsdu = 0;
    g_join_sink = on_data_frame; g_frame_sink = on_frame; g_ev_hook = on_conn_event; g_hdrtrans_sink = on_data_hdrtrans;
    if (g_netdev < 0) g_netdev = netdev_register(&WIFI_OPS, NET_BUS_WIFI, 0);
    if (g_netdev < 0) { line("The network stack has no room for another NIC."); return -1; }
    netdev_set_active(g_netdev);
    line("Wi-Fi is now the network. Asking the router for an address (DHCP)...");
    net_set_ip(0, 0, 0);                                  /* v0.9.15.18: forget the last NIC's address (the HP kept the iPhone's) */
    dhcp_set_broadcast_flag(0);                           /* v0.9.15.17: the answer to us, pairwise-encrypted */
    int got = dhcp_request();
    if (!got) got = dhcp_request();                       /* v0.9.16: once more, a router can be slow the first time */
    dhcp_set_broadcast_flag(1);
    if (got) {
        uint32_t ip = net_get_ip(), gw = net_get_gw();
        g_my_ip = ip; g_my_gw = gw;
        SAY("Address %u.%u.%u.%u, router %u.%u.%u.%u. Step 5 of 5 done: try ping 1.1.1.1 or wget.",
            ip & 255, (ip >> 8) & 255, (ip >> 16) & 255, ip >> 24, gw & 255, (gw >> 8) & 255, (gw >> 16) & 255, gw >> 24);
    } else {
        SAY("No address from the router (sent %u frames, got %u back, %u not decrypted). A photo of this helps.", g_wtx, g_wrx, g_wdrop_enc);
        for (int i = 0; i < g_nwdrop; i++) SAY("  not decrypted: %s", g_wdrop_sum[i]);
        SAY("  came back: %u to us, %u to everyone; %u ARP, %u IPv4, %u from a DHCP server", g_w_us, g_w_group, g_w_arp, g_w_ip, g_w_dhcp);
        SAY("  last frame out: %s", txs_str(g_txs_pid));
        SAY("  keys given: pairwise on entry %u, group key id %u on entries %u and %u", (uint32_t)WCID_AP, (uint32_t)g_gtk_id, (uint32_t)WCID_BSS, (uint32_t)WCID_AP);
    }
    return got ? 0 : -1;
}

int mt7902_net_security(const char *want, line_fn line)
{
    if (!g_nbss) { line("Scanning first..."); if (mt7902_scan(line) < 0) return -1; }
    int i = pick(want);
    return i < 0 ? -1 : g_bss[i].sec;
}

static int pick(const char *want)
{
    int best = -1, num = 0;
    for (const char *q = want; *q; q++) { if (*q < '0' || *q > '9') { num = -1; break; } num = num * 10 + (*q - '0'); }
    if (num > 0 && num <= g_nbss) return num - 1;
    for (int i = 0; i < g_nbss; i++)
        if (!strcmp(g_bss[i].ssid, want) && (best < 0 || g_bss[i].rssi > g_bss[best].rssi)) best = i;
    return best;
}

/* v0.9.15.20: `wifi status` -- the connection, not a fresh probe of a card
   that is in use (probing it again could knock the connection over). */
int mt7902_status(line_fn line)
{
    if (!g_connected || !g_jb) return -1;
    uint32_t ip = net_get_ip(), gw = net_get_gw();
    SAY("Connected to %s (%02x:%02x:%02x:%02x:%02x:%02x), channel %d, WPA2.", g_jb->ssid,
        g_jb->bssid[0], g_jb->bssid[1], g_jb->bssid[2], g_jb->bssid[3], g_jb->bssid[4], g_jb->bssid[5], g_jb->ch);
    SAY("Address %u.%u.%u.%u, router %u.%u.%u.%u.", ip & 255, (ip >> 8) & 255, (ip >> 16) & 255, ip >> 24,
        gw & 255, (gw >> 8) & 255, (gw >> 16) & 255, gw >> 24);
    SAY("Frames: %u sent, %u received (%u in A-MSDU pieces), %u not decrypted.", g_wtx, g_wrx, g_w_amsdu, g_wdrop_enc);
    SAY("Big frames joined from pieces: %u; biggest frame %u bytes.", g_rx_joined, g_rx_biggest);
    /* v0.9.15.23 */
    SAY("Sent data frames the router ACKed: %u, not ACKed: %u. Came in as Ethernet: %u.",
        g_wtx_ack, g_wtx_noack, g_w_hdrtrans);
    SAY("Frames in by size: <256: %u, <512: %u, <768: %u, <1024: %u, <1600: %u, more: %u.",
        g_rx_size[0], g_rx_size[1], g_rx_size[2], g_rx_size[3], g_rx_size[4], g_rx_size[5]);
    SAY("Card: %u frames with a bad checksum (FCS) since the last look.",
        rr(MIB[0] + 0x698u) >> 16);
    /* v0.9.16 */
    SAY("Rates: %s, %s.%s", g_ht ? "802.11n (MCS)" : "802.11a/g (legacy)",
        g_rate_fixed ? "fixed at the lowest basic rate" : "chosen by the card",
        g_rate_fell_back ? " (fell back: the router stopped ACKing the card's choice)" : "");
    SAY("New keys from the router: %u group, %u pairwise (%u refused).", g_rekey_group, g_rekey_ptk, g_rekey_bad);
    if (g_bcn_false) SAY("The card said the router's beacons stopped %u time(s), but the router still answered.", (uint32_t)g_bcn_false);
    return 0;
}

/* ── v0.9.15.23: `wifi sizes` ─────────────────────────────────────────
   On the HP, 0.9.15.22: small frames get through both ways (DHCP, DNS,
   ping, the TCP handshake), and no frame over 575 bytes ever came in --
   so HTTP's answer and HTTPS's certificates never arrived. This finds
   the size where it stops, with the router itself on the other end:
   one echo per size, and for each whether it came back. */
extern int icmp_ping_size(uint32_t dest_ip, uint16_t seq, uint16_t size);
int mt7902_sizes(line_fn line)
{
    static const uint16_t sz[] = { 64, 200, 300, 400, 500, 600, 700, 900, 1200, 1400 };
    uint32_t gw = net_get_gw();
    if (!g_connected || !g_jb || !gw) { line("Not connected: wifi join first."); return -1; }
    uint32_t big0 = g_rx_biggest, ack0 = g_wtx_ack, nack0 = g_wtx_noack;
    rr(MIB[0] + 0x698u);                                       /* start the FCS count from here */
    SAY("Pinging the router (%u.%u.%u.%u) with growing sizes:", gw & 255, (gw >> 8) & 255, (gw >> 16) & 255, gw >> 24);
    for (uint32_t i = 0; i < sizeof sz / sizeof sz[0]; i++) {
        int ok = -1;
        for (int t = 0; t < 2 && ok < 0; t++) ok = icmp_ping_size(gw, (uint16_t)(0x5100 + i * 2 + t), sz[i]);
        SAY("  %4u bytes: %s", (uint32_t)sz[i], ok >= 0 ? "came back" : ok == -2 ? "could not be sent" : "LOST");
    }
    SAY("Our frames the router ACKed: %u, not ACKed: %u. Biggest frame in: %u bytes (was %u).",
        g_wtx_ack - ack0, g_wtx_noack - nack0, g_rx_biggest, big0);
    SAY("Bad-checksum frames the card saw meanwhile: %u.", rr(MIB[0] + 0x698u) >> 16);
    line("Send a photo of this screen.");
    return 0;
}

/* v0.9.16: off the network, here and in the card. send_deauth: we are
   leaving (`wifi disconnect`); not when the router already sent us away. */
extern void net_config_source_set(int s);
extern void netdev_unpin(void);
static void leave(int send_deauth)
{
    if (!g_jb) return;
    int was = g_connected;
    g_connected = 0;                                         /* wifi_link() says down from here */
    g_ev_hook = on_join_event; g_join_sink = 0; g_hdrtrans_sink = 0;   /* the card's answers, nothing else */
    if (send_deauth) {
        uint8_t f[26];
        mgmt_hdr(f, 0xc0, g_jb->bssid);
        f[24] = 3; f[25] = 0;                                /* WLAN_REASON_DEAUTH_LEAVING */
        tx_frame(f, sizeof f, WCID_AP, 1);
        pump(20, 0);
    }
    roc_abort();
    bss_join_(0);
    sta_rec_remove();
    g_ev_hook = 0; g_frame_sink = 0;
    memset(g_ptk, 0, sizeof g_ptk); memset(g_gtk, 0, sizeof g_gtk); memset(g_ptk_new, 0, sizeof g_ptk_new);
    memset(g_pmk, 0, sizeof g_pmk); g_have_pmk = 0; g_ptk_rekey = 0;
    g_eapol_protect = 0; g_kck = g_ptk;
    if (was && g_netdev >= 0) {                              /* the stack: no address from a network we left */
        net_set_ip(0, 0, 0);
        net_config_source_set(0);                            /* NET_CFG_FALLBACK: DHCP may ask on the next NIC */
        netdev_unpin();
    }
}

/* the parts of a join that a retry repeats; the PMK is already made */
static int join_once(const bss_t *b, const uint8_t *pmk, int want_hs, line_fn line)
{
    g_auth_st = g_assoc_st = -1; g_aid = 0; g_eapol = 0; g_jrx = 0; g_got_auth = g_got_assoc = 0;
    g_connected = 0; g_lost = 0; g_noack_run = 0; g_ht = 0; g_assoc_ht = 0;
    g_ev_hook = on_join_event; g_join_sink = on_join_frame; g_frame_sink = on_frame;
    g_eapol_protect = 0; g_kck = g_ptk;
    int rc = -1, sta_on = 0, bss_on = 0;
    if (sta_rec(0, 0) < 0) { line("The card did not take the router's station record."); goto out; }
    sta_on = 1;
    if (roc_join(3000) < 0) { line("The card did not move to the router's channel (no ROC grant)."); rc = -5; goto out; }
    SAY("On channel %u. Authenticating...", b->ch);

    for (int tries = 0; tries < 3 && !g_got_auth; tries++) {
        uint8_t f[30];
        mgmt_hdr(f, 0xb0, b->bssid);
        f[24] = 0; f[25] = 0; f[26] = 1; f[27] = 0; f[28] = 0; f[29] = 0;   /* open system, seq 1 */
        if (tx_frame(f, sizeof f, WCID_AP, 1) < 0) { line("The authentication frame did not leave the ring."); goto out; }
        pump(300, &g_got_auth);
    }
    if (g_auth_st < 0) { SAY("No answer to authentication (%d frames from the router heard; %s).", g_jrx, txs_str(g_txs_pid)); rc = -5; goto out; }
    if (g_auth_st) { SAY("The router refused authentication: status %d.", g_auth_st); goto out; }
    line("Authenticated. Associating...");

    for (int tries = 0; tries < 3 && !g_got_assoc; tries++) {
        static uint8_t f[220];
        mgmt_hdr(f, 0x00, b->bssid);
        int o = 24;
        uint16_t cap = 0x0001 | (b->cap & 0x0420) | (b->sec != SEC_OPEN ? 0x0010 : 0);  /* ESS, short preamble/slot as the router, privacy */
        f[o++] = (uint8_t)cap; f[o++] = (uint8_t)(cap >> 8);
        f[o++] = 10; f[o++] = 0;                             /* listen interval */
        int sl = (int)strlen(b->ssid);
        f[o++] = 0; f[o++] = (uint8_t)sl; memcpy(f + o, b->ssid, (uint32_t)sl); o += sl;
        int n1 = b->nrates > 8 ? 8 : b->nrates;
        f[o++] = 1; f[o++] = (uint8_t)n1; memcpy(f + o, b->rates, (uint32_t)n1); o += n1;
        if (b->nrates > 8) { f[o++] = 50; f[o++] = (uint8_t)(b->nrates - 8); memcpy(f + o, b->rates + 8, (uint32_t)(b->nrates - 8)); o += b->nrates - 8; }
        if (b->sec == SEC_WPA2) {                            /* RSN: group as the router, CCMP, PSK */
            static const uint8_t rsn[] = { 48, 20, 1, 0, 0x00, 0x0f, 0xac, 4, 1, 0, 0x00, 0x0f, 0xac, 4, 1, 0, 0x00, 0x0f, 0xac, 2, 0, 0 };
            memcpy(f + o, rsn, sizeof rsn);
            if (b->group) f[o + 7] = b->group;
            memcpy(g_rsn_ie, f + o, sizeof rsn); g_rsn_len = sizeof rsn;   /* message 2 repeats it exactly */
            o += (int)sizeof rsn;
        }
        if (g_ht_try) {
            /* v0.9.16: HT Capabilities -- 20 MHz, SM power save off, short GI,
               A-MPDU up to 64 KB, MCS 0-7 (0-15 with two streams) -- and the
               WMM element, without which hostapd and most routers treat a
               station as 802.11g whatever else it says */
            uint8_t *h = f + o;
            memset(h, 0, 28);
            h[0] = 45; h[1] = 26;
            h[2] = 0x2c; h[3] = 0x01;                        /* SMPS disabled, SGI 20, RX STBC 1 */
            h[4] = 0x03;                                     /* max A-MPDU 64 KB, no spacing */
            h[5] = 0xff; h[6] = g_nss > 1 ? 0xff : 0x00;      /* RX MCS bitmask */
            o += 28;
            static const uint8_t wmm[9] = { 221, 7, 0x00, 0x50, 0xf2, 2, 0, 1, 0 };
            memcpy(f + o, wmm, sizeof wmm); o += (int)sizeof wmm;
        }
        if (tx_frame(f, (uint32_t)o, WCID_AP, 1) < 0) { line("The association frame did not leave the ring."); goto out; }
        pump(400, &g_got_assoc);
    }
    if (g_assoc_st < 0) { line("No answer to the association request."); rc = -4; goto out; }
    if (g_assoc_st) { SAY("The router refused the association: status %d.", g_assoc_st); rc = -4; goto out; }
    g_ht = g_ht_try && g_assoc_ht;
    SAY("Associated, AID %d%s.", g_aid, g_ht ? ", 802.11n" : "");
    bss_on = 1;
    if (bss_join() < 0) line("(the card did not confirm the network record)");
    if (sta_rec(2, g_aid) < 0) line("(the card did not confirm the station record)");
    if (sta_rec_bss() < 0) line("(the card did not confirm the network's own record)");

    if (b->sec == SEC_OPEN) {
        line("Joined an open network. Step 4 of 5 done.");
        roc_abort();                                         /* on the network's channel now */
        return go_online(line) < 0 ? -3 : 0;
    }
    line("Waiting for the router's first handshake message (EAPOL 1 of 4)...");
    pump(3000, &g_eapol);
    if (!g_eapol) { line("No handshake message came. A photo of this helps."); goto out; }
    {
        const uint8_t *e = g_eapol_buf;     /* 802.1X: ver, type 3, len; key: desc, info, keylen, replay, nonce */
        if (g_eapol_len >= 4 + 1 + 2 + 2 + 8 + 32 && e[1] == 3) {
            uint16_t info = (uint16_t)(e[5] << 8 | e[6]);
            SAY("Handshake message 1 of 4: key info %04x, ANonce %02x%02x%02x%02x%02x%02x%02x%02x...",
                info, e[17], e[18], e[19], e[20], e[21], e[22], e[23], e[24]);
            if (!want_hs) {
                line("Step 4a done: authenticated, associated, and the router started the WPA2 handshake.");
                line("(No password given, so it stops here.)");
                rc = 0;
            } else if ((rc = handshake(pmk, line)) == 0) {
                SAY("Connected to %s with WPA2. Step 4 of 5 done.", b->ssid);
                roc_abort();                                 /* on the network's channel now */
                return go_online(line) < 0 ? -3 : 0;          /* keep listening: the sinks stay */
            }
        } else SAY("An EAPOL frame came, %u bytes, but not a key message.", g_eapol_len);
    }
out:
    if (rc != 0) {
        /* v0.9.18.8: undo the half-made join, or the card stays on the
           router's channel and the next scan hears nothing else */
        g_ev_hook = on_join_event; g_join_sink = 0; g_hdrtrans_sink = 0;
        roc_abort();
        if (bss_on) bss_join_(0);
        if (sta_on) sta_rec_remove();
    }
    g_ev_hook = 0; g_join_sink = 0; g_frame_sink = 0; g_hdrtrans_sink = 0;
    return rc;
}

/* v0.9.16: the HT fallback is remembered per router for this boot */
static uint8_t g_noht_bssid[4][6]; static int g_nnoht;
static int noht(const uint8_t *bssid)
{
    for (int i = 0; i < g_nnoht && i < 4; i++) if (!memcmp(g_noht_bssid[i], bssid, 6)) return 1;
    return 0;
}

/* pass (a password, turned into the PMK here) or pmk (a saved network's) */
static int join_common(const char *ssid, const char *pass, const uint8_t *pmk_in, line_fn line)
{
    static char want[40];
    int k = 0;
    while (*ssid == ' ' || *ssid == '"') ssid++;
    for (; ssid[k] && k < 39; k++) want[k] = ssid[k];
    while (k && (want[k - 1] == ' ' || want[k - 1] == '"')) k--;
    want[k] = 0;
    if (!want[0]) { line("Which network? wifi join <name>, or wifi join <number> from the list."); return -1; }
    if (!g_nbss) { line("Scanning first..."); if (mt7902_scan(line) < 0) return -1; }
    int i = pick(want);
    if (i < 0) { SAY("\"%s\" was not in the last scan. Check the name (capitals count), or scan again.", want); return -1; }
    /* v0.9.18.8: every router with this name, best first -- 5 GHz when its
       signal is -70 dBm or better, then the strongest. A router that does not
       answer is not the end: Ziggo's box answered nobody at 2.4 GHz while its
       5 GHz side was right there. A number from the list means that one. */
    int cand[3], nc = 0, by_num = 1;
    for (const char *q = want; *q; q++) if (*q < '0' || *q > '9') by_num = 0;
    if (by_num) cand[nc++] = i;
    else {
        for (int j = 0; j < g_nbss; j++) {
            if (strcmp(g_bss[j].ssid, want)) continue;
            int sc = g_bss[j].rssi + (g_bss[j].ch > 14 && g_bss[j].rssi >= -70 ? 100 : 0), at = nc;
            while (at > 0) {
                const bss_t *o = &g_bss[cand[at - 1]];
                if (o->rssi + (o->ch > 14 && o->rssi >= -70 ? 100 : 0) >= sc) break;
                at--;
            }
            if (at >= 3) continue;
            for (int m = (nc < 3 ? nc : 2); m > at; m--) cand[m] = cand[m - 1];
            cand[at] = j;
            if (nc < 3) nc++;
        }
    }
    if (g_connected) { SAY("Leaving %s first.", g_jb->ssid); leave(1); }
    static bss_t cur;                    /* v0.9.16: a copy -- a scan while connected re-sorts g_bss under it */
    static bss_t cands[3];
    for (int c = 0; c < nc; c++) cands[c] = g_bss[cand[c]];
    cur = cands[0];
    g_jb = &cur;
    const bss_t *b = g_jb;
    if (b->sec == SEC_WEP || b->sec == SEC_WPA || b->sec == SEC_WPA3) { SAY("%s networks are not supported yet: open and WPA2 first.", SEC_NAME[b->sec]); return -1; }
    if (b->sec == SEC_WPA2 && !b->psk) { line("This WPA2 network does not offer a password login (PSK): not supported."); return -1; }

    uint8_t pmk[32]; int want_hs = 0;
    memset(pmk, 0, sizeof pmk);
    if (b->sec == SEC_WPA2) {
        if (pmk_in) { memcpy(pmk, pmk_in, 32); want_hs = 1; }
        else if (pass && pass[0]) {
            if (strlen(pass) < 8 || strlen(pass) > 63) { line("A WPA2 password is 8 to 63 characters."); return -1; }
            line("Turning the password into the key (PBKDF2, 4096 rounds)...");
            uint32_t t0 = boot_ms ? boot_ms() : 0;
            wpa_pmk(pass, (const uint8_t *)b->ssid, (uint32_t)strlen(b->ssid), pmk);
            if (boot_ms) SAY("  (%u characters, key in %u ms)", (uint32_t)strlen(pass), boot_ms() - t0);
            want_hs = 1;
        }
    }
    const int sec0 = b->sec;
    int rc = -1;
    for (int c = 0; c < nc; c++) {
        if (cands[c].sec != sec0) continue;
        cur = cands[c];
        if (c) SAY("No answer there. Trying the other %s router: %s, channel %u, %d dBm.", cur.ssid, mac_str(cur.bssid), cur.ch, cur.rssi);
        else SAY("Joining %s: %s, channel %u, %d dBm, %s%s.", b->ssid[0] ? b->ssid : "(hidden)", mac_str(b->bssid), b->ch, b->rssi, SEC_NAME[b->sec],
                 nc > 1 ? " (best of the routers with this name)" : "");
        memcpy(g_pmk_keep, pmk, 32);
        g_ht_try = g_fast && b->ht && b->wmm && !noht(b->bssid);
        rc = join_once(b, pmk, want_hs, line);
        /* the faster rates are new: if the router would not associate with
           them (-4), or nothing came back once connected (-3: no address),
           once more without them. A failed handshake is not that -- the
           handshake goes at the fixed legacy rate either way, and a wrong
           password must not cost a network its 802.11n for the boot. */
        if ((rc == -4 || rc == -3) && g_ht_try) {
            line("Trying again without the 802.11n rates...");
            if (g_connected || rc == -3) leave(0);
            if (g_nnoht < 4) memcpy(g_noht_bssid[g_nnoht++], b->bssid, 6);
            g_ht_try = 0;
            memcpy(g_pmk_keep, pmk, 32);
            rc = join_once(b, pmk, want_hs, line);
        }
        if (rc != -5 && rc != -4) break;                     /* only "no answer" moves on */
    }
    memset(pmk, 0, sizeof pmk); memset(g_pmk_keep, 0, 32);
    return rc == -3 || rc == -4 || rc == -5 ? -1 : rc;
}

int mt7902_join(const char *ssid, const char *pass, line_fn line) { return join_common(ssid, pass, 0, line); }
int mt7902_join_pmk(const char *ssid, const uint8_t pmk[32], line_fn line) { return join_common(ssid, 0, pmk, line); }

/* ── v0.9.16: what the rest of HavenDOS asks of the Wi-Fi ───────────── */
int mt7902_disconnect(line_fn line)
{
    if (!g_connected || !g_jb) { line("Wi-Fi is not connected."); return -1; }
    SAY("Disconnected from %s.", g_jb->ssid);
    leave(1);
    return 0;
}
int  mt7902_running(void)   { return g_fw_up; }
int  mt7902_connected(void) { return g_connected && g_jb; }
const char *mt7902_ssid(void) { return g_connected && g_jb ? g_jb->ssid : ""; }
int  mt7902_signal(void)    { return g_connected && g_jb ? g_jb->rssi : 0; }
int  mt7902_link_fast(void) { return g_connected && g_ht; }
int  mt7902_netdev(void)    { return g_netdev; }
/* the PMK of the network we are on, to save it (never the password) */
int mt7902_current_pmk(uint8_t out[32])
{
    if (!g_connected || !g_have_pmk) return 0;
    memcpy(out, g_pmk, 32);
    return 1;
}
int mt7902_scan_count(void) { return g_nbss; }
/* entry i of the last scan, strongest first: name, signal, 1 if it asks for a password, 1 if we can join it */
int mt7902_scan_entry(int i, char name[33], int *rssi, int *locked, int *joinable)
{
    if (i < 0 || i >= g_nbss) return 0;
    const bss_t *b = &g_bss[i];
    memcpy(name, b->ssid, 33);
    if (rssi) *rssi = b->rssi;
    if (locked) *locked = b->sec != SEC_OPEN;
    if (joinable) *joinable = b->sec == SEC_OPEN || (b->sec == SEC_WPA2 && b->psk);
    return 1;
}
void mt7902_set_fast(int on) { g_fast = on ? 1 : 0; g_nnoht = 0; }
int  mt7902_fast(void) { return g_fast; }
void mt7902_set_rate_auto(int on) { g_rate_fixed = on ? 0 : 1; g_rate_fell_back = 0; g_noack_run = 0; }
int  mt7902_rate_auto(void) { return !g_rate_fixed; }
/* From a kpoll client: frames, rekeys, and whether the router went away.
   Returns 1 once when the connection was lost (and leaves it), else 0. */
int mt7902_service(uint16_t *reason)
{
    if (!g_connected || !g_jb) return 0;
    if (!g_in_eapol) {
        uint32_t len; uint8_t *b;
        while ((b = rx_next(&len))) { on_conn_event(b, len); rx_done(); }
        rxd_drain();
        if (g_eapol) eapol_connected();
    }
    /* v0.9.16: the HP on 0.9.15.24, 13 Dec, ten minutes in: 5379 frames out
       and every one ACKed, and nothing back -- the router had moved to new
       keys. Whatever the cause, sending with nothing coming back for
       20 looks (this runs once a second) is a connection to make again. */
    if (g_bcn_check) {
        static uint32_t brx0;
        if (g_bcn_check == 1) brx0 = g_wrx;
        else if (g_wrx != brx0) {
            g_bcn_check = 0; g_bcn_false++;
            klog(KLOG_INFO, "wifi: the router still answers; staying connected");
        }
        if (g_bcn_check && g_bcn_check > 8) { g_bcn_check = 0; if (!g_lost) { g_lost = 1; g_lost_reason = 0xffff; } }
        else if (g_bcn_check) {
            uint8_t a[42];                                    /* ARP who-has router, tell us */
            memset(a, 0xff, 6); memcpy(a + 6, g_mac, 6); a[12] = 8; a[13] = 6;
            a[14] = 0; a[15] = 1; a[16] = 8; a[17] = 0; a[18] = 6; a[19] = 4; a[20] = 0; a[21] = 1;
            memcpy(a + 22, g_mac, 6); memcpy(a + 28, &g_my_ip, 4); memset(a + 32, 0, 6); memcpy(a + 38, &g_my_gw, 4);
            wifi_send(0, a, sizeof a);
            g_bcn_check++;
        }
    }
    {
        static uint32_t rx0, tx0; static int quiet;
        if (g_wrx != rx0) { rx0 = g_wrx; tx0 = g_wtx; quiet = 0; }
        else if (g_wtx - tx0 >= 8 && ++quiet >= 20 && !g_lost) { g_lost = 1; g_lost_reason = 0xfffd; quiet = 0; }
    }
    if (!g_lost) return 0;
    if (reason) *reason = g_lost_reason;
    klog(KLOG_WARN, "wifi: lost %s (%s %u)", g_jb->ssid,
         g_lost_reason == 0xffff ? "beacons stopped" : g_lost_reason == 0xfffe ? "no ACKs" :
         g_lost_reason == 0xfffd ? "nothing came back" : "reason", (uint32_t)g_lost_reason);
    leave(0);
    g_lost = 0;
    return 1;
}

#ifndef MT7902_TEST
#include "../include/http.h"
#include "../include/version.h"
#include "../third_party/bearssl/inc/bearssl_hash.h"
extern int vfs_read(const char *name, char *buf, uint32_t bufsz);
extern int vfs_write(const char *name, const char *data, uint32_t size);
extern int vfs_mkdir(const char *name);

int mt7902_fw_read(const char *path, uint8_t *buf, uint32_t cap) { return vfs_read(path, (char *)buf, cap); }
int mt7902_fw_hash_ok(int which, const uint8_t *data, uint32_t len)
{
    uint8_t h[32]; char hex[65];
    br_sha256_context c; br_sha256_init(&c); br_sha256_update(&c, data, len); br_sha256_out(&c, h);
    for (int i = 0; i < 32; i++) { hex[2 * i] = "0123456789abcdef"[h[i] >> 4]; hex[2 * i + 1] = "0123456789abcdef"[h[i] & 15]; }
    hex[64] = 0;
    extern int applib_firmware_ok(const char *path, const uint8_t *data, uint32_t n);      /* shell/applib.c */
    return !strcmp(hex, FW_SHA[which]) || applib_firmware_ok(FW_PATH[which], data, len);
}

/* `wifi firmware`: from this release on GitHub, like an online update */
int mt7902_fetch(line_fn line)
{
    vfs_mkdir(FW_DIR);
    int rc = 0;
    for (int i = 0; i < 2; i++) {
        uint8_t *b = (uint8_t *)kmalloc(FW_MAX[i]);
        if (!b) { line("Not enough memory."); return -1; }
        int have = mt7902_fw_read(FW_PATH[i], b, FW_MAX[i]);
        if (have > 0 && have < (int)FW_MAX[i] && mt7902_fw_hash_ok(i, b, (uint32_t)have)) {
            SAY("%s: already here, checked.", FW_PATH[i]);
            kfree(b); continue;
        }
        static char url[200];
        klog_snprintf(url, sizeof url, "https://github.com/MGKFN/HavenDOS/releases/download/v%s%s/%s", HAVENDOS_VER_NUM, HAVENDOS_CHANNEL_ID < 50 ? "%2Bbeta" : "", FW_NAME[i]);
        SAY("Downloading %s ...", FW_NAME[i]);
        http_resp_t r; memset(&r, 0, sizeof r);
        r.body = b; r.body_max = FW_MAX[i]; r.follow_redirect = 1;
        int st = http_get(url, &r);
        if (st < 0 || r.status != 200) {
            SAY("Download failed: %s (HTTP %d). Is the network up (ifconfig)?", st < 0 ? http_strerror(st) : "server said no", r.status);
            kfree(b); rc = -1; continue;
        }
        if (r.body_len != (int)FW_SIZE[i] || !mt7902_fw_hash_ok(i, b, (uint32_t)r.body_len)) {
            SAY("Got %d bytes, but they are not MediaTek's file (SHA-256 differs). Not saved.", r.body_len);
            kfree(b); rc = -1; continue;
        }
        if (vfs_write(FW_PATH[i], (const char *)b, (uint32_t)r.body_len) != r.body_len) {
            SAY("Could not save %s.", FW_PATH[i]);
            kfree(b); rc = -1; continue;
        }
        SAY("Saved %s (%d bytes, SHA-256 checked).", FW_PATH[i], r.body_len);
        kfree(b);
    }
    if (!rc) line("Firmware ready. Now: wifi start");
    return rc;
}
#endif

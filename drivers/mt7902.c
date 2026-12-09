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
#include <stdint.h>
#include "../include/pci.h"
#include "../include/klog.h"
#include "../include/highfb.h"
#include "../include/string.h"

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
static uint8_t  g_txbuf_wm[TX_BUF]    __attribute__((aligned(64)));
static uint8_t  g_txbuf_fw[TX_BUF]    __attribute__((aligned(64)));
static int      g_wm_head, g_fw_head, g_rx_tail, g_rx_cpu;
static uint8_t  g_seq;
static int      g_events_other;          /* events that were not answers */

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
}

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
    SAY("DMA on: commands ring %u, firmware ring %u, answers ring 0 (%u buffers)", RING_WM, RING_FWDL, N_RX);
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
static uint8_t g_ans[RX_BUF];
static int mcu(int cid, const void *pl, uint32_t plen, int want)
{
    static uint8_t m[TX_BUF];
    if (plen > TX_BUF - 64) return -9;
    memset(m, 0, 64);
    g_seq = (uint8_t)((g_seq + 1) & 0xf); if (!g_seq) g_seq = 1;
    uint32_t total = 64 + plen;
    uint32_t *txd = (uint32_t *)m;
    txd[0] = (total & 0xffffu) | (2u << 23) | (0x20u << 25);   /* bytes, CMD, MCU port RX Q0 */
    txd[1] = (1u << 31) | (1u << 16);                           /* long format, CMD header */
    m[32] = (uint8_t)(total - 32); m[33] = (uint8_t)((total - 32) >> 8);
    m[34] = 0x00; m[35] = 0x80;                                 /* pq_id: MCU port, RX Q0 */
    m[36] = (uint8_t)(cid & 0xff);
    m[37] = 0xa0;
    m[38] = (cid & MCU_CE) ? 1 : 3;                             /* MCU_Q_SET / MCU_Q_NA */
    m[39] = g_seq;
    if (plen) memcpy(m + 64, pl, plen);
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
            else g_events_other++;
            rx_done();
            if (mine) return n;
        }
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

int  mt7902_fw_hash_ok(int which, const uint8_t *data, uint32_t len);   /* below, or the test's */
int  mt7902_fw_read(const char *path, uint8_t *buf, uint32_t cap);

/* `wifi start`: steps 1 and 2 */
int mt7902_start(line_fn line)
{
    if (mt7902_probe(1, line) < 0) return -1;

    uint8_t *fw[2] = { 0, 0 }; int n[2] = { 0, 0 }, rc = -1;
    for (int i = 0; i < 2; i++) {
        fw[i] = (uint8_t *)kmalloc(FW_SIZE[i] + 16);
        if (!fw[i]) { line("Not enough memory for the firmware."); goto out; }
        n[i] = mt7902_fw_read(FW_PATH[i], fw[i], FW_SIZE[i] + 16);
        if (n[i] != (int)FW_SIZE[i] || !mt7902_fw_hash_ok(i, fw[i], (uint32_t)n[i])) {
            SAY("%s is missing or not the right file. Run `wifi firmware` first.", FW_PATH[i]);
            goto out;
        }
    }

    if (dma_setup(line) < 0) goto out;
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
                SAY("MAC address %x:%x:%x:%x:%x:%x", p[0], p[1], p[2], p[3], p[4], p[5]);
                got = 1;
            }
            p += l;
        }
        if (!got) SAY("The firmware answered (%u items) but sent no MAC address.", ne);
    }
    if (g_events_other) SAY("(%u other messages from the card along the way)", g_events_other);
    line("Step 2 of 5 done: the firmware runs. Next: scanning for networks.");
    rc = 0;
out:
    for (int i = 0; i < 2; i++) if (fw[i]) kfree(fw[i]);
    return rc;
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
    return !strcmp(hex, FW_SHA[which]);
}

/* `wifi firmware`: from this release on GitHub, like an online update */
int mt7902_fetch(line_fn line)
{
    vfs_mkdir(FW_DIR);
    int rc = 0;
    for (int i = 0; i < 2; i++) {
        uint8_t *b = (uint8_t *)kmalloc(FW_SIZE[i] + 4096);
        if (!b) { line("Not enough memory."); return -1; }
        int have = mt7902_fw_read(FW_PATH[i], b, FW_SIZE[i] + 16);
        if (have == (int)FW_SIZE[i] && mt7902_fw_hash_ok(i, b, (uint32_t)have)) {
            SAY("%s: already here, checked.", FW_PATH[i]);
            kfree(b); continue;
        }
        static char url[200];
        klog_snprintf(url, sizeof url, "https://github.com/MGKFN/HavenDOS/releases/download/v%s/%s", HAVENDOS_VER_NUM, FW_NAME[i]);
        SAY("Downloading %s ...", FW_NAME[i]);
        http_resp_t r; memset(&r, 0, sizeof r);
        r.body = b; r.body_max = FW_SIZE[i] + 4096; r.follow_redirect = 1;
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

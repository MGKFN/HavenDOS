/* drivers/rtl8169.c -- Realtek wired network chips, polled (0.9.20.4).

   The most common network port there is on motherboards and in laptops:
   RTL8168/8111 (gigabit), RTL8101 to 8106 (100 Mb/s), RTL8125 (2.5 Gb/s),
   the older RTL8169/8110 PCI cards, and the RTL8139C+. All of them work
   with the same rings of 16-byte descriptors and nearly the same
   registers. The plain RTL8139 has no rings and keeps drivers/rtl8139.c.

   The chip says which one it is in the top of TxConfig (the "XID"). Five
   groups need something of their own here:

     CP     RTL8139C+: another doorbell, and the rings must be switched on
     PCI    RTL8169, 8110
     E      RTL8168B to F, RTL8101 to 8106, RTL8402
     G      RTL8168G and later: the receiver starts behind a gate
     G25    RTL8125: G, with interrupt registers and doorbell moved

   Realtek's own driver also loads patches into the PHY. They tune it for
   poor cables and power; a link comes up without them.

   QEMU only has the RTL8139C+, which tests the rings, the reset and the
   sending and receiving. What the other groups need is checked against a
   simulated chip in tests/test_rtl8169.c, and still has to be seen on a
   real machine. */
#include "../include/types.h"
#include "../include/nic.h"
#include "../include/mmio.h"
#include "../include/pit.h"
#include "../include/klog.h"
#include "../include/string.h"

enum { CP, PCI, E, G, G25 };

#define IDR0       0x00
#define TXD_LO     0x20
#define TXD_HI     0x24
#define CMD        0x37
#define POLL       0x38
#define IMR        0x3C
#define ISR        0x3E
#define IMR25      0x38
#define ISR25      0x3C
#define TXCFG      0x40
#define RXCFG      0x44
#define CFG9346    0x50
#define CONFIG2    0x53
#define CONFIG3    0x54
#define CONFIG5    0x56
#define MSR_CP     0x58
#define PHYAR      0x60
#define PHYSTAT    0x6C
#define PMCH       0x6F
#define ERIDR      0x70
#define ERIAR      0x74
#define POLL25     0x90
#define MACOCP     0xB0
#define PHYOCP     0xB8
#define MCU        0xD3
#define POLL_CP    0xD9
#define RXMAX      0xDA
#define CPCMD      0xE0
#define MITIGATE   0xE2
#define RXD_LO     0xE4
#define RXD_HI     0xE8
#define TXMAX      0xEC
#define MISC       0xF0
#define IBCR0      0xF8
#define IBCR2      0xF9
#define IBISR0     0xFB

#define CMD_RESET  0x10
#define CMD_RX     0x08
#define CMD_TX     0x04

/* the first dword of a descriptor */
#define OWN        0x80000000u     /* the chip's */
#define LAST       0x40000000u     /* of the ring */
#define FIRST_LAST 0x30000000u     /* a whole frame */

#define NRX   64
#define NTX   16
#define UNITS 4

typedef struct { volatile uint32_t w[4]; } desc_t;

typedef struct {
    uint32_t     io;
    uint8_t      gen;
    uint8_t      evl;              /* RTL8168E-VL and later: the tables behind ERI */
    uint8_t      speed_tables;     /* 1: 8168E-VL, 8411; 2: 8168F. Set by the link's speed */
    uint8_t      was_up;
    uint16_t     xid;
    uint8_t      mac[6];
    desc_t      *rx, *tx;
    uint8_t     *rxbuf, *txbuf;
    uint32_t     rxi, txi;
    netdev_ops_t ops;
} rtl_t;

static rtl_t g_u[UNITS];
static int   g_nu;

static uint8_t  R8 (const rtl_t *n, uint32_t r)              { return mmio_read8(n->io, r); }
static uint16_t R16(const rtl_t *n, uint32_t r)              { return mmio_read16(n->io, r); }
static uint32_t R32(const rtl_t *n, uint32_t r)              { return mmio_read32(n->io, r); }
static void     W8 (const rtl_t *n, uint32_t r, uint8_t v)   { mmio_write8(n->io, r, v); }
static void     W16(const rtl_t *n, uint32_t r, uint16_t v)  { mmio_write16(n->io, r, v); }
static void     W32(const rtl_t *n, uint32_t r, uint32_t v)  { mmio_write32(n->io, r, v); }

/* ── the ways into the chip's insides ──────────────────────────────── */

/* bit 31 of `reg` becomes `want` within `tries` waits of 25 us */
static int flag(const rtl_t *n, uint32_t reg, int want, int tries)
{
    while (tries--) {
        nic_us(25);
        if ((int)(R32(n, reg) >> 31) == want) return 1;
    }
    return 0;
}

static uint32_t eri_read(rtl_t *n, uint32_t a)
{
    W32(n, ERIAR, 0xF000u | a);
    return flag(n, ERIAR, 1, 400) ? R32(n, ERIDR) : 0xFFFFFFFFu;
}
static void eri_write(rtl_t *n, uint32_t a, uint32_t v)
{
    W32(n, ERIDR, v);
    W32(n, ERIAR, 0x8000F000u | a);
    flag(n, ERIAR, 0, 400);
}
/* the packet filter starts again with what is set now */
static void filter_reset(rtl_t *n)
{
    uint32_t v = eri_read(n, 0xDC);
    if (v == 0xFFFFFFFFu) return;
    eri_write(n, 0xDC, v & ~1u);
    eri_write(n, 0xDC, v | 1u);
}

static uint16_t ocp_read(rtl_t *n, uint32_t a)              { W32(n, MACOCP, a << 15); return (uint16_t)R32(n, MACOCP); }
static void     ocp_write(rtl_t *n, uint32_t a, uint32_t v) { W32(n, MACOCP, 0x80000000u | (a << 15) | (v & 0xFFFFu)); }

static int phy_rd(void *c, int reg)
{
    rtl_t *n = (rtl_t *)c;
    int v = -1;
    if (n->gen >= G) {
        W32(n, PHYOCP, (0xA400u + (uint32_t)reg * 2) << 15);
        if (flag(n, PHYOCP, 1, 20)) v = (int)(R32(n, PHYOCP) & 0xFFFFu);
    } else {
        W32(n, PHYAR, (uint32_t)reg << 16);
        if (flag(n, PHYAR, 1, 40)) v = (int)(R32(n, PHYAR) & 0xFFFFu);
        nic_us(20);
    }
    return v;
}
static void phy_wr(void *c, int reg, int val)
{
    rtl_t *n = (rtl_t *)c;
    if (n->gen >= G) {
        W32(n, PHYOCP, 0x80000000u | (0xA400u + (uint32_t)reg * 2) << 15 | ((uint32_t)val & 0xFFFFu));
        flag(n, PHYOCP, 0, 20);
    } else {
        W32(n, PHYAR, 0x80000000u | (uint32_t)reg << 16 | ((uint32_t)val & 0xFFFFu));
        flag(n, PHYAR, 0, 40);
        nic_us(20);
    }
}

/* ── which chip ────────────────────────────────────────────────────── */

static const struct { uint16_t mask, val; uint8_t gen, evl, tables; const char *name; } XIDS[] = {
    { 0x7CF, 0x641, G25, 0, 0, "Realtek RTL8125B" },
    { 0x7CF, 0x609, G25, 0, 0, "Realtek RTL8125A" },
    { 0x7C8, 0x548, G,   1, 0, "Realtek RTL8117" },
    { 0x7C8, 0x500, G,   1, 0, "Realtek RTL8168EP" },
    { 0x7C8, 0x540, G,   1, 0, "Realtek RTL8168H" },
    { 0x7C8, 0x6C0, G,   1, 0, "Realtek RTL8168M" },
    { 0x7C8, 0x5C8, G,   1, 0, "Realtek RTL8411B" },
    { 0x7C8, 0x508, G,   1, 0, "Realtek RTL8168GU" },
    { 0x7C8, 0x4C0, G,   1, 0, "Realtek RTL8168G" },
    { 0x7C8, 0x488, E,   1, 1, "Realtek RTL8411" },
    { 0x7C8, 0x480, E,   1, 2, "Realtek RTL8168F" },
    { 0x7C8, 0x2C8, E,   1, 1, "Realtek RTL8168E-VL" },
    { 0x7C8, 0x2C0, E,   0, 0, "Realtek RTL8168E" },
    { 0x7C8, 0x280, E,   0, 0, "Realtek RTL8168D" },
    { 0x7C8, 0x288, E,   0, 0, "Realtek RTL8168DP" },
    { 0x7C8, 0x3C8, E,   0, 0, "Realtek RTL8168CP" },
    { 0x7C8, 0x3C0, E,   0, 0, "Realtek RTL8168C" },
    { 0x7C8, 0x380, E,   0, 0, "Realtek RTL8168B" },
    { 0x7C8, 0x300, E,   0, 0, "Realtek RTL8168B" },
    { 0x7C8, 0x448, E,   0, 0, "Realtek RTL8106E" },
    { 0x7C8, 0x440, E,   1, 0, "Realtek RTL8402" },
    { 0x7C8, 0x408, E,   0, 0, "Realtek RTL8105E" },
    { 0x7C8, 0x348, E,   0, 0, "Realtek RTL8102E" },
    { 0x7C8, 0x340, E,   0, 0, "Realtek RTL8101E" },
    { 0x7C8, 0x248, E,   0, 0, "Realtek RTL8102E" },
    { 0x7C8, 0x240, E,   0, 0, "Realtek RTL8401" },
    { 0xFC8, 0x980, PCI, 0, 0, "Realtek RTL8169SC" },
    { 0xFC8, 0x180, PCI, 0, 0, "Realtek RTL8169SC" },
    { 0xFC8, 0x100, PCI, 0, 0, "Realtek RTL8169SB" },
    { 0xFC8, 0x040, PCI, 0, 0, "Realtek RTL8110S" },
    { 0xFC8, 0x008, PCI, 0, 0, "Realtek RTL8169S" },
};

static void identify(rtl_t *n, const pci_dev_t *d)
{
    n->xid = (uint16_t)((R32(n, TXCFG) >> 20) & 0xFCFu);
    if (d->vendor == 0x10EC && d->device == 0x8139) {
        n->gen = CP; n->ops.name = "Realtek RTL8139C+";
        return;
    }
    for (unsigned i = 0; i < sizeof XIDS / sizeof XIDS[0]; i++) {
        if ((n->xid & XIDS[i].mask) != XIDS[i].val) continue;
        n->gen = XIDS[i].gen; n->evl = XIDS[i].evl; n->speed_tables = XIDS[i].tables;
        n->ops.name = XIDS[i].name;
        return;
    }
    /* a chip newer than this list: most like the newest of its kind */
    n->gen = (d->device == 0x8125 || d->device == 0x3000) ? G25 : G;
    n->evl = n->gen == G;
    n->ops.name = n->gen == G25 ? "Realtek RTL8125" : "Realtek RTL8168";
}

/* ── the start ─────────────────────────────────────────────────────── */

static void wait_mcu(rtl_t *n, uint8_t bits)
{
    for (int i = 0; i < 42 && (R8(n, MCU) & bits) != bits; i++) nic_us(100);
}

/* G and later: while no system runs the receiver belongs to the chip's
   own management (wake on LAN). Take it over. */
static void take_over(rtl_t *n)
{
    if ((n->xid & 0x7C8) == 0x500 || (n->xid & 0x7C8) == 0x548) {       /* RTL8168EP, 8117 */
        W8(n, IBCR2, R8(n, IBCR2) & 0xFE);
        for (int i = 0; i < 100 && !(R8(n, IBISR0) & 0x20); i++) sleep_ms(1);
        W8(n, IBISR0, R8(n, IBISR0) | 0x20);
        W8(n, IBCR0, R8(n, IBCR0) & 0xFE);
    }
    W32(n, MISC, R32(n, MISC) | (1u << 19));            /* close the gate, let the FIFOs run dry */
    sleep_ms(2);
    wait_mcu(n, 0x30);
    W8(n, CMD, R8(n, CMD) & (uint8_t)~(CMD_RX | CMD_TX));
    sleep_ms(1);
    W8(n, MCU, R8(n, MCU) & 0x7F);                      /* not the management's any more */
    ocp_write(n, 0xE8DE, ocp_read(n, 0xE8DE) & ~0x4000u);
    wait_mcu(n, 0x02);
    if (n->gen == G) {
        ocp_write(n, 0xE8DE, ocp_read(n, 0xE8DE) | 0x8000u);
    } else {
        ocp_write(n, 0xC0AA, 0x07D0);
        ocp_write(n, 0xC0A6, 0x0150);
        ocp_write(n, 0xC01E, 0x5555);
    }
    wait_mcu(n, 0x02);
}

static int reset(rtl_t *n)
{
    if (n->gen == G25) { W32(n, IMR25, 0); W32(n, ISR25, 0xFFFFFFFFu); }
    else               { W16(n, IMR, 0);   W16(n, ISR, 0xFFFF); }
    W32(n, RXCFG, R32(n, RXCFG) & ~0x3Fu);              /* accept nothing */
    if (n->gen >= G) take_over(n);
    W8(n, CMD, CMD_RESET);
    for (int i = 0; i < 100; i++) {
        nic_us(100);
        if (!(R8(n, CMD) & CMD_RESET)) return 1;
    }
    return 0;
}

static void get_mac(const rtl_t *n, uint8_t m[6])
{
    uint32_t lo = R32(n, IDR0), hi = R32(n, IDR0 + 4);
    for (int i = 0; i < 4; i++) m[i] = (uint8_t)(lo >> (8 * i));
    m[4] = (uint8_t)hi; m[5] = (uint8_t)(hi >> 8);
}

static uint32_t rx_config(const rtl_t *n)
{
    uint32_t dma = 7u << 8;                             /* bursts as long as the bus allows */
    if (n->gen == G25) return dma | (8u << 27) | ((n->xid & 0x7CF) == 0x609 ? 0 : 1u << 11);
    if (n->gen == G)   return dma | (1u << 15) | (1u << 14) | (1u << 11);
    if (n->gen != E)   return dma | (7u << 13);
    switch (n->xid & 0x7C8) {
    case 0x300: case 0x380: case 0x240: case 0x340:            return dma | (7u << 13);
    case 0x3C0: case 0x3C8: case 0x2C8: case 0x480: case 0x488: return dma | (1u << 15) | (1u << 14);
    default:                                                   return dma | (1u << 15);
    }
}

static void rx_give(rtl_t *n, uint32_t i)
{
    n->rx[i].w[1] = 0;
    n->rx[i].w[2] = (uint32_t)(uintptr_t)(n->rxbuf + i * NIC_BUF);
    n->rx[i].w[3] = 0;
    nic_barrier();
    n->rx[i].w[0] = OWN | (i == NRX - 1 ? LAST : 0) | NIC_BUF;
}

static void start(rtl_t *n)
{
    for (uint32_t i = 0; i < NRX; i++) rx_give(n, i);
    for (uint32_t i = 0; i < NTX; i++) {
        n->tx[i].w[1] = n->tx[i].w[2] = n->tx[i].w[3] = 0;
        n->tx[i].w[0] = i == NTX - 1 ? LAST : 0;
    }
    n->rxi = n->txi = 0;
    nic_barrier();

    W8(n, CFG9346, 0xC0);                               /* the settings can be written */
    if (n->evl || n->gen == G25) {
        /* the chip's own share of link power saving */
        W8(n, CONFIG2, R8(n, CONFIG2) & 0x7F);
        W8(n, CONFIG5, R8(n, CONFIG5) & 0xFE);
        W8(n, CONFIG3, R8(n, CONFIG3) & 0xFD);          /* nor the deepest link state */
    }
    switch (n->gen) {
    case CP:
        W16(n, CPCMD, 0x000B);                          /* both rings on, long bursts */
        break;
    case PCI:
        W16(n, CPCMD, (uint16_t)((R16(n, CPCMD) & 0x2003u) | 0x0008u));
        W8(n, TXMAX, 0x3F);
        W16(n, MITIGATE, 0);
        break;
    case E: case G:
        W16(n, CPCMD, R16(n, CPCMD) & 0x2003u);         /* no VLAN or checksum work */
        W8(n, TXMAX, n->evl ? 0x27 : 0x3F);
        W16(n, MITIGATE, 0);
        break;
    default:
        W16(n, CPCMD, R16(n, CPCMD) & 0x2003u);
        for (uint32_t r = 0xA00; r < 0xB00; r += 4) W32(n, r, 0);       /* no waiting to report */
        ocp_write(n, 0xEB58, ocp_read(n, 0xEB58) & ~1u);                /* the 16-byte descriptors */
        break;
    }
    if (n->evl) {
        W8(n, MCU, R8(n, MCU) & 0x7F);
        filter_reset(n);
    }
    if (n->gen >= G) W32(n, MISC, R32(n, MISC) & ~(1u << 19));          /* open the gate */

    if (n->gen != CP) W16(n, RXMAX, NIC_BUF);
    W32(n, TXD_HI, 0); W32(n, TXD_LO, (uint32_t)(uintptr_t)n->tx);
    W32(n, RXD_HI, 0); W32(n, RXD_LO, (uint32_t)(uintptr_t)n->rx);
    W8(n, CFG9346, 0);
    R8(n, CMD);

    W8(n, CMD, CMD_RX | CMD_TX);
    W32(n, TXCFG, (3u << 24) | (7u << 8) | (n->evl ? 1u << 7 : 0));
    W32(n, 0x08, 0); W32(n, 0x0C, 0);                   /* no multicast */
    W32(n, RXCFG, rx_config(n) | 0x0A);                 /* ours, and broadcasts */
}

/* ── the ops ───────────────────────────────────────────────────────── */

static int r_link(int u)
{
    rtl_t *n = &g_u[u];
    uint8_t s;
    int up;

    if (n->gen == CP) return !(R8(n, MSR_CP) & 0x04);
    s = R8(n, PHYSTAT);
    up = (s & 0x02) != 0;
    if (up && !n->was_up && n->speed_tables) {
        /* the 8168E-VL and F keep two waits that depend on the speed */
        int gig = (s & 0x10) != 0, ten = (s & 0x04) != 0;
        eri_write(n, 0x1BC, gig ? 0x11 : 0x1F);
        eri_write(n, 0x1DC, gig || (n->speed_tables == 1 && !ten) ? 0x05 : 0x3F);
        if (n->speed_tables == 1) filter_reset(n);
    }
    n->was_up = (uint8_t)up;
    return up;
}

static int r_send(int u, const void *data, uint16_t len)
{
    rtl_t   *n = &g_u[u];
    desc_t  *d = &n->tx[n->txi];
    uint8_t *b = n->txbuf + n->txi * NIC_BUF;

    if (len > NIC_MAX_TX) return -1;
    if (n->speed_tables && !n->was_up) r_link(u);
    for (int t = 0; d->w[0] & OWN; t++) {
        if (t == 5000 || !r_link(u)) return -1;
        nic_us(1);
    }
    memcpy(b, data, len);
    if (len < NIC_MIN_TX) { memset(b + len, 0, (uint32_t)(NIC_MIN_TX - len)); len = NIC_MIN_TX; }
    d->w[1] = 0;
    d->w[2] = (uint32_t)(uintptr_t)b;
    d->w[3] = 0;
    nic_barrier();
    d->w[0] = OWN | FIRST_LAST | (n->txi == NTX - 1 ? LAST : 0) | len;
    nic_barrier();
    n->txi = (n->txi + 1) % NTX;
    if (n->gen == G25)     W16(n, POLL25, 1);
    else if (n->gen == CP) W8(n, POLL_CP, 0x40);
    else                   W8(n, POLL, 0x40);
    return 0;
}

static uint16_t r_recv(int u, void *buf, uint16_t max)
{
    rtl_t *n = &g_u[u];

    for (int k = 0; k < NRX; k++) {
        uint32_t i = n->rxi, st = n->rx[i].w[0], len;
        int good;

        if (st & OWN) return 0;
        nic_barrier();
        len = st & (n->gen == CP ? 0x1FFFu : 0x3FFFu);
        good = !(st & (n->gen == CP ? 1u << 20 : 1u << 21)) && (st & FIRST_LAST) == FIRST_LAST && len > 4;
        if (good) {
            len -= 4;                                   /* the CRC comes with it */
            if (len > max) len = max;
            memcpy(buf, n->rxbuf + i * NIC_BUF, len);
        }
        rx_give(n, i);
        n->rxi = (i + 1) % NRX;
        if (good) return (uint16_t)len;
    }
    return 0;
}

static void r_mac(int u, uint8_t mac[6]) { memcpy(mac, g_u[u].mac, 6); }

static int is_mine(const pci_dev_t *d)
{
    static const struct { uint16_t v, d; } IDS[] = {
        { 0x10EC, 0x8168 }, { 0x10EC, 0x8136 }, { 0x10EC, 0x8125 }, { 0x10EC, 0x8169 },
        { 0x10EC, 0x8167 }, { 0x10EC, 0x8161 }, { 0x10EC, 0x8162 }, { 0x10EC, 0x3000 },
        { 0x10EC, 0x2502 }, { 0x10EC, 0x2600 },
        { 0x1186, 0x4300 }, { 0x1186, 0x4302 }, { 0x1259, 0xC107 }, { 0x16EC, 0x0116 },   /* D-Link, Allied, USR */
    };
    for (unsigned i = 0; i < sizeof IDS / sizeof IDS[0]; i++)
        if (d->vendor == IDS[i].v && d->device == IDS[i].d) return 1;
    /* an RTL8139 of revision 20h or later is a C+ */
    return d->vendor == 0x10EC && d->device == 0x8139 &&
           (pci_cfg_read32(d->bus, d->dev, d->fn, 0x08) & 0xFFu) >= 0x20u;
}

int realtek_probe(const pci_dev_t *d, nic_found_t *f)
{
    rtl_t   *n;
    uint8_t *mem, before[6];

    if (!is_mine(d)) return NIC_NOT_MINE;
    if (g_nu >= UNITS) return NIC_FAILED;
    n = &g_u[g_nu];
    memset(n, 0, sizeof *n);
    n->ops.name = "Realtek";
    n->ops.send = r_send; n->ops.recv = r_recv; n->ops.get_mac = r_mac; n->ops.link_up = r_link;

    n->io = nic_map(d, nic_first_mem_bar(d), 0x1000);
    if (!n->io) return NIC_FAILED;
    if (R32(n, TXCFG) == 0xFFFFFFFFu) { klog(KLOG_WARN, "NIC: the Realtek card does not answer"); return NIC_FAILED; }
    nic_no_aspm(d);
    identify(n, d);
    klog(KLOG_INFO, "NIC: %s, chip version %3x", n->ops.name, (uint32_t)n->xid);

    mem = nic_dma(4096 + (NRX + NTX) * NIC_BUF);
    if (!mem) { klog(KLOG_WARN, "NIC: no memory for %s", n->ops.name); return NIC_FAILED; }
    n->rx = (desc_t *)mem;
    n->tx = (desc_t *)(mem + 2048);
    n->rxbuf = mem + 4096;
    n->txbuf = n->rxbuf + NRX * NIC_BUF;

    get_mac(n, before);
    if (!reset(n)) { klog(KLOG_WARN, "NIC: %s did not come out of its reset", n->ops.name); return NIC_FAILED; }
    get_mac(n, n->mac);
    if (!nic_mac_ok(n->mac) && nic_mac_ok(before)) {
        memcpy(n->mac, before, 6);
        W8(n, CFG9346, 0xC0);
        W32(n, IDR0 + 4, (uint32_t)before[4] | (uint32_t)before[5] << 8);
        W32(n, IDR0, (uint32_t)before[0] | (uint32_t)before[1] << 8 | (uint32_t)before[2] << 16 | (uint32_t)before[3] << 24);
        W8(n, CFG9346, 0);
    }
    if (!nic_mac_ok(n->mac)) { klog(KLOG_WARN, "NIC: %s has no address of its own", n->ops.name); return NIC_FAILED; }
    start(n);

    if (n->gen != CP && (n->xid & 0x7C8) != 0x288) {
        nic_mii_t m = { phy_rd, phy_wr, n };
        if (n->gen >= E) W8(n, PMCH, R8(n, PMCH) | 0xC0);       /* the PHY's clock stays on */
        if (n->gen < G) phy_wr(n, 31, 0);                       /* its first page */
        if (nic_phy_wake(&m))
            klog(KLOG_INFO, "NIC: %s: the cable side was asleep or held slow; woken", n->ops.name);
    }
    f->ops = &n->ops; f->kind = NET_BUS_PCI; f->unit = g_nu++;
    return NIC_OK;
}

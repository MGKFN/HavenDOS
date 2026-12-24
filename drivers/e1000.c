/* drivers/e1000.c -- Intel wired network cards, polled, no interrupts.

   Until 0.9.20.3 this file knew one generation, the 8254x of 2000-2005,
   which QEMU and VMware imitate. Intel kept the same register layout ever
   since, so 0.9.20.4 drives the rest of the line here too:

     OLD   8254x, PCI
     PCIE  82571-82574 and 82583; the "e1000e" card of VMware and QEMU
     ICH   inside the chipset, ICH8 to ICH10 (2006-2009)
     PCH   82577 to I218: Core i laptops and desktops of 2010-2014
     SPT   I219: everything with an Intel port since 2015
     IGB   82575/6, 82580, I350, I210, I211: servers and better boards
     IGC   I225 and I226, 2.5 Gb/s

   What differs is the reset, what must be told to the management engine,
   and from IGB on the descriptor format and a switch per queue.

   Tested in QEMU with 82540EM, 82544GC, 82545EM, 82574L and 82576. The
   chipset ports (ICH, PCH, SPT), I210/I350 and IGC cannot be emulated:
   those follow Intel's datasheets and the known errata, and still have to
   be seen on a real machine. */
#include "../include/types.h"
#include "../include/nic.h"
#include "../include/mmio.h"
#include "../include/pit.h"
#include "../include/klog.h"
#include "../include/string.h"

enum { OLD, PCIE, ICH, PCH, SPT, IGB, IGC };

static const struct { uint16_t id; uint8_t gen; const char *name; } CHIPS[] = {
    { 0x1004, OLD, "Intel 82543GC" },  { 0x1008, OLD, "Intel 82544EI" },
    { 0x100C, OLD, "Intel 82544GC" },  { 0x100D, OLD, "Intel 82544GC" },
    { 0x100E, OLD, "Intel 82540EM" },  { 0x1015, OLD, "Intel 82540EM" },
    { 0x1016, OLD, "Intel 82540EP" },  { 0x1017, OLD, "Intel 82540EP" },
    { 0x101E, OLD, "Intel 82540EP" },  { 0x100F, OLD, "Intel 82545EM" },
    { 0x1026, OLD, "Intel 82545GM" },  { 0x1010, OLD, "Intel 82546EB" },
    { 0x101D, OLD, "Intel 82546EB" },  { 0x1079, OLD, "Intel 82546GB" },
    { 0x1099, OLD, "Intel 82546GB" },  { 0x10B5, OLD, "Intel 82546GB" },
    { 0x1013, OLD, "Intel 82541EI" },  { 0x1018, OLD, "Intel 82541EI" },
    { 0x1014, OLD, "Intel 82541ER" },  { 0x1078, OLD, "Intel 82541ER" },
    { 0x1076, OLD, "Intel 82541GI" },  { 0x1077, OLD, "Intel 82541GI" },
    { 0x107C, OLD, "Intel 82541PI" },  { 0x1019, OLD, "Intel 82547EI" },
    { 0x101A, OLD, "Intel 82547EI" },  { 0x1075, OLD, "Intel 82547GI" },

    { 0x105E, PCIE, "Intel 82571EB" }, { 0x10A4, PCIE, "Intel 82571EB" },
    { 0x10BC, PCIE, "Intel 82571EB" }, { 0x10D5, PCIE, "Intel 82571PT" },
    { 0x107D, PCIE, "Intel 82572EI" }, { 0x10B9, PCIE, "Intel 82572EI" },
    { 0x108B, PCIE, "Intel 82573E" },  { 0x108C, PCIE, "Intel 82573E" },
    { 0x109A, PCIE, "Intel 82573L" },  { 0x10D3, PCIE, "Intel 82574L" },
    { 0x10F6, PCIE, "Intel 82574LA" }, { 0x150C, PCIE, "Intel 82583V" },

    { 0x1049, ICH, "Intel 82566MM" },  { 0x104A, ICH, "Intel 82566DM" },
    { 0x104B, ICH, "Intel 82566DC" },  { 0x104C, ICH, "Intel 82562V" },
    { 0x104D, ICH, "Intel 82566MC" },  { 0x10C4, ICH, "Intel 82562GT" },
    { 0x10C5, ICH, "Intel 82562G" },   { 0x1501, ICH, "Intel 82567V-3" },
    { 0x10BD, ICH, "Intel 82566DM-2" },{ 0x294C, ICH, "Intel 82566DC-2" },
    { 0x10C0, ICH, "Intel 82562V-2" }, { 0x10C2, ICH, "Intel 82562G-2" },
    { 0x10C3, ICH, "Intel 82562GT-2" },{ 0x10BF, ICH, "Intel 82567LF" },
    { 0x10CB, ICH, "Intel 82567V" },   { 0x10E5, ICH, "Intel 82567LM-4" },
    { 0x10F5, ICH, "Intel 82567LM" },  { 0x10CC, ICH, "Intel 82567LM-2" },
    { 0x10CD, ICH, "Intel 82567LF-2" },{ 0x10CE, ICH, "Intel 82567V-2" },
    { 0x10DE, ICH, "Intel 82567LM-3" },{ 0x10DF, ICH, "Intel 82567LF-3" },
    { 0x1525, ICH, "Intel 82567V-4" },

    { 0x10EA, PCH, "Intel 82577LM" },  { 0x10EB, PCH, "Intel 82577LC" },
    { 0x10EF, PCH, "Intel 82578DM" },  { 0x10F0, PCH, "Intel 82578DC" },
    { 0x1502, PCH, "Intel 82579LM" },  { 0x1503, PCH, "Intel 82579V" },
    { 0x153A, PCH, "Intel I217-LM" },  { 0x153B, PCH, "Intel I217-V" },
    { 0x155A, PCH, "Intel I218-LM" },  { 0x1559, PCH, "Intel I218-V" },
    { 0x15A0, PCH, "Intel I218-LM" },  { 0x15A1, PCH, "Intel I218-V" },
    { 0x15A2, PCH, "Intel I218-LM" },  { 0x15A3, PCH, "Intel I218-V" },

    { 0x156F, SPT, "Intel I219-LM" },  { 0x1570, SPT, "Intel I219-V" },
    { 0x15B7, SPT, "Intel I219-LM" },  { 0x15B8, SPT, "Intel I219-V" },
    { 0x15B9, SPT, "Intel I219-LM" },  { 0x15D7, SPT, "Intel I219-LM" },
    { 0x15D8, SPT, "Intel I219-V" },   { 0x15E3, SPT, "Intel I219-LM" },
    { 0x15D6, SPT, "Intel I219-V" },   { 0x15BD, SPT, "Intel I219-LM" },
    { 0x15BE, SPT, "Intel I219-V" },   { 0x15BB, SPT, "Intel I219-LM" },
    { 0x15BC, SPT, "Intel I219-V" },   { 0x15DF, SPT, "Intel I219-LM" },
    { 0x15E0, SPT, "Intel I219-V" },   { 0x15E1, SPT, "Intel I219-LM" },
    { 0x15E2, SPT, "Intel I219-V" },   { 0x0D4E, SPT, "Intel I219-LM" },
    { 0x0D4F, SPT, "Intel I219-V" },   { 0x0D4C, SPT, "Intel I219-LM" },
    { 0x0D4D, SPT, "Intel I219-V" },   { 0x0D53, SPT, "Intel I219-LM" },
    { 0x0D55, SPT, "Intel I219-V" },   { 0x15FB, SPT, "Intel I219-LM" },
    { 0x15FC, SPT, "Intel I219-V" },   { 0x15F9, SPT, "Intel I219-LM" },
    { 0x15FA, SPT, "Intel I219-V" },   { 0x15F4, SPT, "Intel I219-LM" },
    { 0x15F5, SPT, "Intel I219-V" },   { 0x0DC5, SPT, "Intel I219-LM" },
    { 0x0DC6, SPT, "Intel I219-V" },   { 0x0DC7, SPT, "Intel I219-LM" },
    { 0x0DC8, SPT, "Intel I219-V" },   { 0x1A1E, SPT, "Intel I219-LM" },
    { 0x1A1F, SPT, "Intel I219-V" },   { 0x1A1C, SPT, "Intel I219-LM" },
    { 0x1A1D, SPT, "Intel I219-V" },   { 0x550A, SPT, "Intel I219-LM" },
    { 0x550B, SPT, "Intel I219-V" },   { 0x550C, SPT, "Intel I219-LM" },
    { 0x550D, SPT, "Intel I219-V" },   { 0x550E, SPT, "Intel I219-LM" },
    { 0x550F, SPT, "Intel I219-V" },   { 0x5510, SPT, "Intel I219-LM" },
    { 0x5511, SPT, "Intel I219-V" },   { 0x57A0, SPT, "Intel I219-LM" },
    { 0x57A1, SPT, "Intel I219-V" },   { 0x57B3, SPT, "Intel I219-LM" },
    { 0x57B4, SPT, "Intel I219-V" },   { 0x57B5, SPT, "Intel I219-LM" },
    { 0x57B6, SPT, "Intel I219-V" },   { 0x57B7, SPT, "Intel I219-LM" },
    { 0x57B8, SPT, "Intel I219-V" },   { 0x57B9, SPT, "Intel I219-LM" },
    { 0x57BA, SPT, "Intel I219-V" },

    { 0x10A7, IGB, "Intel 82575EB" },  { 0x10D6, IGB, "Intel 82575GB" },
    { 0x10C9, IGB, "Intel 82576" },    { 0x150A, IGB, "Intel 82576NS" },
    { 0x10E8, IGB, "Intel 82576" },    { 0x1526, IGB, "Intel 82576" },
    { 0x150E, IGB, "Intel 82580" },    { 0x1516, IGB, "Intel 82580" },
    { 0x1521, IGB, "Intel I350" },     { 0x1533, IGB, "Intel I210" },
    { 0x157B, IGB, "Intel I210" },     { 0x1539, IGB, "Intel I211" },

    { 0x15F2, IGC, "Intel I225-LM" },  { 0x15F3, IGC, "Intel I225-V" },
    { 0x15F8, IGC, "Intel I225-I" },   { 0x15F7, IGC, "Intel I220-V" },
    { 0x3100, IGC, "Intel I225-K" },   { 0x3101, IGC, "Intel I225-K2" },
    { 0x3102, IGC, "Intel I226-K" },   { 0x5502, IGC, "Intel I225-LMvP" },
    { 0x5503, IGC, "Intel I226-LMvP" },{ 0x0D9F, IGC, "Intel I225-IT" },
    { 0x125B, IGC, "Intel I226-LM" },  { 0x125C, IGC, "Intel I226-V" },
    { 0x125D, IGC, "Intel I226-IT" },  { 0x125E, IGC, "Intel I221-V" },
};

/* ── registers ─────────────────────────────────────────────────────── */
#define CTRL       0x0000
#define STATUS     0x0008
#define EERD       0x0014
#define CTRL_EXT   0x0018
#define MDIC       0x0020
#define ICR        0x00C0
#define IMC        0x00D8
#define RCTL       0x0100
#define TCTL       0x0400
#define TIPG       0x0410
#define EXTCNF     0x0F00
#define IOSFPC     0x0F28
#define TARC0      0x3840
#define RFCTL      0x5008
#define MTA        0x5200
#define RAL0       0x5400
#define RAH0       0x5404
#define MRQC       0x5818
#define MANC       0x5820
#define H2ME       0x5B50
#define FWSM       0x5B54
#define FEXTNVM11  0x5BBC

/* the rings; IGC has them elsewhere, in the same order */
#define RX_OLD     0x2800
#define TX_OLD     0x3800
#define RX_IGC     0xC000
#define TX_IGC     0xE000
#define Q_BAL      0x00
#define Q_BAH      0x04
#define Q_LEN      0x08
#define Q_SRR      0x0C            /* IGB, IGC, receive only */
#define Q_H        0x10
#define Q_T        0x18
#define Q_DCTL     0x28

#define CTRL_LRST      (1u << 3)
#define CTRL_NOMASTER  (1u << 2)
#define CTRL_ASDE      (1u << 5)
#define CTRL_SLU       (1u << 6)
#define CTRL_ILOS      (1u << 7)
#define CTRL_FRCSPD    (1u << 11)
#define CTRL_FRCDPX    (1u << 12)
#define CTRL_RST       (1u << 26)
#define CTRL_RFCE      (1u << 27)
#define CTRL_TFCE      (1u << 28)
#define CTRL_VME       (1u << 30)
#define CTRL_PHY_RST   (1u << 31)
#define STATUS_LU      (1u << 1)
#define STATUS_MASTER  (1u << 19)
#define EXT_DRV_LOAD   (1u << 28)

#define RCTL_EN        (1u << 1)
#define RCTL_BAM       (1u << 15)
#define RCTL_SECRC     (1u << 26)
#define TCTL_EN        (1u << 1)
#define TCTL_PSP       (1u << 3)
#define TCTL_RTLC      (1u << 24)
#define DCTL_ENABLE    (1u << 25)

/* descriptors, as four dwords: the two formats differ in 2 and 3 */
#define TXD_LEGACY     0x0B000000u         /* report, add the CRC, end of packet */
#define TXD_ADVANCED   0x2B300000u         /* the same, in the new format */
#define DD             1u

#define NRX   64
#define NTX   16
#define UNITS 4

typedef struct { volatile uint32_t w[4]; } desc_t;

typedef struct {
    uint32_t     io, rxq, txq;
    uint8_t      gen, ok;
    uint8_t      mac[6];
    desc_t      *rx, *tx;
    uint8_t     *rxbuf, *txbuf;
    uint32_t     rxi, txi;
    const pci_dev_t *pci;
    uint8_t      phy;
    netdev_ops_t ops;
} intel_t;

static intel_t g_u[UNITS];
static int     g_nu;

static uint32_t R(const intel_t *n, uint32_t reg)             { return mmio_read32(n->io, reg); }
static void     W(const intel_t *n, uint32_t reg, uint32_t v) { mmio_write32(n->io, reg, v); }

/* ── the PHY ───────────────────────────────────────────────────────── */

static int mdic(intel_t *n, uint32_t cmd)
{
    W(n, MDIC, cmd | ((uint32_t)n->phy << 21));
    for (int i = 0; i < 2000; i++) {
        uint32_t v;
        nic_us(5);
        v = R(n, MDIC);
        if (v & (1u << 28)) return (v & (1u << 30)) ? -1 : (int)(v & 0xFFFFu);
    }
    return -1;
}
static int  phy_rd(void *c, int reg)        { return mdic(c, (2u << 26) | ((uint32_t)reg << 16)); }
static void phy_wr(void *c, int reg, int v) { mdic(c, (1u << 26) | ((uint32_t)reg << 16) | ((uint32_t)v & 0xFFFFu)); }

static void phy_wake(intel_t *n)
{
    nic_mii_t m = { phy_rd, phy_wr, n };
    int chipset = n->gen == ICH || n->gen == PCH || n->gen == SPT;

    /* the chipset's management engine uses the same wires; ask for them */
    if (chipset) {
        int i;
        W(n, EXTCNF, R(n, EXTCNF) | (1u << 5));
        for (i = 0; i < 100 && !(R(n, EXTCNF) & (1u << 5)); i++) sleep_ms(1);
        if (i == 100) { W(n, EXTCNF, R(n, EXTCNF) & ~(1u << 5)); return; }
    }
    /* at address 1, or 2 on the chipset ports; IGC has no address field */
    n->phy = (n->gen == PCH || n->gen == SPT) ? 2 : n->gen == IGC ? 0 : 1;
    {
        int id = phy_rd(n, 2);
        if (n->gen == ICH && (id <= 0 || id == 0xFFFF)) n->phy = 2;
    }
    if (nic_phy_wake(&m))
        klog(KLOG_INFO, "NIC: %s: the cable side was asleep or held slow; woken", n->ops.name);
    else if ((n->gen == IGB || n->gen == IGC) && !(R(n, STATUS) & STATUS_LU)) {
        /* these want to be told to look for a partner after a reset; with
           no link yet, there is none to lose by it */
        int v = phy_rd(n, 0);
        if (v >= 0) phy_wr(n, 0, v | 0x1200);
    }
    if (chipset) W(n, EXTCNF, R(n, EXTCNF) & ~(1u << 5));
}

/* ── the reset ─────────────────────────────────────────────────────── */

static uint16_t eeprom(intel_t *n, uint32_t word)
{
    uint32_t v = 0;
    W(n, EERD, (word << 8) | 1u);
    for (int t = 0; t < 10000 && !((v = R(n, EERD)) & (1u << 4)); t++) nic_us(1);
    return (uint16_t)(v >> 16);
}

/* I219: descriptors the firmware left in the rings hang the chip at the
   next reset, until the power goes. Bit 8 of config word E4h says so;
   sending one empty descriptor and running the receiver once clears it. */
static void spt_flush(intel_t *n, desc_t *spare)
{
    uint32_t v;
    #define HANG() (pci_cfg_read16(n->pci->bus, n->pci->dev, n->pci->fn, 0xE4) & 0x100u)
    W(n, FEXTNVM11, R(n, FEXTNVM11) | 0x2000u);
    if (!HANG() || !R(n, TX_OLD + Q_LEN)) return;
    {
        /* a ring of our own: what the firmware's points at may be gone */
        W(n, TCTL, R(n, TCTL) & ~TCTL_EN);
        W(n, TX_OLD + Q_BAL, (uint32_t)(uintptr_t)spare);
        W(n, TX_OLD + Q_BAH, 0);
        W(n, TX_OLD + Q_LEN, NTX * 16);
        W(n, TX_OLD + Q_H, 0); W(n, TX_OLD + Q_T, 0);
        spare[0].w[0] = (uint32_t)(uintptr_t)spare; spare[0].w[1] = 0;
        spare[0].w[2] = (2u << 24) | 512u;          /* add the CRC; no end, so nothing is sent */
        spare[0].w[3] = 0;
        nic_barrier();
        W(n, TCTL, R(n, TCTL) | TCTL_EN);
        W(n, TX_OLD + Q_T, 1);
        nic_us(250);
    }
    if (!HANG()) return;
    v = R(n, RCTL);
    W(n, RCTL, v & ~RCTL_EN); R(n, STATUS); nic_us(150);
    W(n, RX_OLD + Q_DCTL, (R(n, RX_OLD + Q_DCTL) & 0xFFFFC000u) | 0x1Fu | (1u << 8) | (1u << 24));
    W(n, RCTL, v | RCTL_EN); R(n, STATUS); nic_us(150);
    W(n, RCTL, v & ~RCTL_EN);
    #undef HANG
}

/* I218 and I219: the management engine may keep the PHY in its deepest
   sleep (ULP) while no system is running. Ask for it back. */
static void ulp_off(intel_t *n)
{
    uint16_t id = n->pci->device;
    if (n->gen != SPT && id != 0x155A && id != 0x1559 && id != 0x15A2 && id != 0x15A3) return;
    if (!(R(n, FWSM) & 0x8000u)) return;             /* no engine */
    W(n, H2ME, (R(n, H2ME) & ~0x800u) | 0x1000u);
    for (int i = 0; i < 100 && (R(n, FWSM) & 0x400u); i++) sleep_ms(10);
    W(n, H2ME, R(n, H2ME) & ~0x1000u);
}

static int reset(intel_t *n)
{
    uint32_t ctrl;

    W(n, IMC, 0xFFFFFFFFu);
    if (n->gen == SPT) spt_flush(n, n->tx);
    W(n, RCTL, 0);
    W(n, TCTL, TCTL_PSP);
    R(n, STATUS);
    sleep_ms(10);

    ctrl = R(n, CTRL);
    if (n->gen != OLD) {
        /* nothing of its own on the bus while it resets */
        W(n, CTRL, ctrl | CTRL_NOMASTER);
        for (int i = 0; i < 80 && (R(n, STATUS) & STATUS_MASTER); i++) sleep_ms(1);
    }
    /* the PHY is not reset with it: that costs the link for seconds, and
       on the chipset ports it can leave the port at 10 Mb/s */
    W(n, CTRL, (ctrl & ~(CTRL_PHY_RST | CTRL_NOMASTER)) | CTRL_RST);
    sleep_ms(20);
    if (R(n, STATUS) == 0xFFFFFFFFu) return 0;
    W(n, IMC, 0xFFFFFFFFu);
    R(n, ICR);

    ctrl = R(n, CTRL);
    ctrl &= ~(CTRL_NOMASTER | CTRL_LRST | CTRL_ILOS | CTRL_FRCSPD | CTRL_FRCDPX | CTRL_RST |
              CTRL_RFCE | CTRL_TFCE | CTRL_VME | CTRL_PHY_RST | CTRL_ASDE);
    ctrl |= CTRL_SLU;
    if (n->gen == OLD) ctrl |= CTRL_ASDE;
    W(n, CTRL, ctrl);

    if (n->gen == OLD) {
        if (n->pci->device >= 0x100E) W(n, MANC, R(n, MANC) & ~(1u << 13));     /* ARP is ours to answer */
    } else {
        W(n, CTRL_EXT, R(n, CTRL_EXT) | EXT_DRV_LOAD);      /* a system is running */
    }
    if (n->gen == PCH || n->gen == SPT) ulp_off(n);
    return 1;
}

static void read_mac(intel_t *n)
{
    uint32_t lo = R(n, RAL0), hi = R(n, RAH0);

    /* the chip loads its address itself; the oldest may leave that to us */
    for (int i = 0; i < 4; i++) n->mac[i] = (uint8_t)(lo >> (8 * i));
    n->mac[4] = (uint8_t)hi; n->mac[5] = (uint8_t)(hi >> 8);
    if (nic_mac_ok(n->mac)) return;
    if (n->gen != OLD && n->gen != PCIE) return;
    for (uint32_t i = 0; i < 3; i++) {
        uint16_t w = eeprom(n, i);
        n->mac[2 * i] = (uint8_t)w; n->mac[2 * i + 1] = (uint8_t)(w >> 8);
    }
    W(n, RAL0, (uint32_t)n->mac[0] | (uint32_t)n->mac[1] << 8 | (uint32_t)n->mac[2] << 16 | (uint32_t)n->mac[3] << 24);
    W(n, RAH0, (uint32_t)n->mac[4] | (uint32_t)n->mac[5] << 8 | (1u << 31));
}

/* ── the rings ─────────────────────────────────────────────────────── */

static int is_new(const intel_t *n) { return n->gen == IGB || n->gen == IGC; }

static void rx_give(intel_t *n, uint32_t i)
{
    n->rx[i].w[0] = (uint32_t)(uintptr_t)(n->rxbuf + i * NIC_BUF);
    n->rx[i].w[1] = 0;
    n->rx[i].w[2] = 0;
    n->rx[i].w[3] = 0;
}

static int queue_on(intel_t *n, uint32_t q, uint32_t thresholds)
{
    W(n, q + Q_DCTL, thresholds | DCTL_ENABLE);
    for (int i = 0; i < 20; i++) {
        if (R(n, q + Q_DCTL) & DCTL_ENABLE) return 1;
        sleep_ms(1);
    }
    return 0;
}

static int rings(intel_t *n)
{
    int small = n->gen == ICH || n->gen == PCH || n->gen == SPT;

    for (uint32_t i = 0; i < (small ? 32u : 128u); i++) W(n, MTA + i * 4, 0);

    for (uint32_t i = 0; i < NRX; i++) rx_give(n, i);
    for (uint32_t i = 0; i < NTX; i++) {
        n->tx[i].w[0] = (uint32_t)(uintptr_t)(n->txbuf + i * NIC_BUF);
        n->tx[i].w[1] = n->tx[i].w[2] = 0;
        n->tx[i].w[3] = DD;                          /* free */
    }
    n->rxi = n->txi = 0;
    nic_barrier();

    W(n, n->txq + Q_BAL, (uint32_t)(uintptr_t)n->tx);
    W(n, n->txq + Q_BAH, 0);
    W(n, n->txq + Q_LEN, NTX * 16);
    W(n, n->txq + Q_H, 0);
    W(n, n->txq + Q_T, 0);
    if (n->gen == SPT) {
        /* I219 overruns its own buffer with three reads under way */
        W(n, IOSFPC, R(n, IOSFPC) | 0x10000u);
        W(n, TARC0, (R(n, TARC0) & ~0x30000000u) | 0x20000000u);
    }
    if (is_new(n) && !queue_on(n, n->txq, 8u | (1u << 8))) return 0;
    if (n->gen == OLD || n->gen == PCIE) W(n, TIPG, 0x00602008u);
    W(n, TCTL, TCTL_EN | TCTL_PSP | (15u << 4) | (63u << 12) | (n->gen == OLD ? 0 : TCTL_RTLC));

    W(n, n->rxq + Q_BAL, (uint32_t)(uintptr_t)n->rx);
    W(n, n->rxq + Q_BAH, 0);
    W(n, n->rxq + Q_LEN, NRX * 16);
    if (is_new(n)) {
        W(n, MRQC, 0);                                                  /* everything to queue 0 */
        W(n, n->rxq + Q_SRR, (NIC_BUF >> 10) | (1u << 25));            /* one buffer a frame */
        if (!queue_on(n, n->rxq, 8u | (8u << 8))) return 0;
    } else if (n->gen != OLD) {
        W(n, RFCTL, R(n, RFCTL) & ~(1u << 15));                         /* the short descriptors */
    }
    W(n, n->rxq + Q_H, 0);
    W(n, RCTL, RCTL_EN | RCTL_BAM | RCTL_SECRC);                        /* 2 KB buffers */
    W(n, n->rxq + Q_T, NRX - 1);
    return 1;
}

/* ── the ops ───────────────────────────────────────────────────────── */

static int in_link(int u)
{
    return (R(&g_u[u], STATUS) & STATUS_LU) != 0;
}

static int in_send(int u, const void *data, uint16_t len)
{
    intel_t *n = &g_u[u];
    desc_t  *d = &n->tx[n->txi];
    uint8_t *b = n->txbuf + n->txi * NIC_BUF;

    if (len > NIC_MAX_TX) return -1;
    /* the ring is full only with the cable out, or for microseconds */
    for (int t = 0; !(d->w[3] & DD); t++) {
        if (t == 5000 || !in_link(u)) return -1;
        nic_us(1);
    }
    memcpy(b, data, len);
    if (len < NIC_MIN_TX) { memset(b + len, 0, (uint32_t)(NIC_MIN_TX - len)); len = NIC_MIN_TX; }
    d->w[0] = (uint32_t)(uintptr_t)b;
    d->w[1] = 0;
    d->w[2] = (is_new(n) ? TXD_ADVANCED : TXD_LEGACY) | len;
    d->w[3] = is_new(n) ? (uint32_t)len << 14 : 0;
    nic_barrier();
    n->txi = (n->txi + 1) % NTX;
    W(n, n->txq + Q_T, n->txi);
    return 0;
}

static uint16_t in_recv(int u, void *buf, uint16_t max)
{
    intel_t *n = &g_u[u];

    for (int k = 0; k < NRX; k++) {
        uint32_t i = n->rxi, len, st;
        desc_t *d = &n->rx[i];
        int good;

        if (is_new(n)) {
            st = d->w[2];
            if (!(st & DD)) return 0;
            nic_barrier();
            len = d->w[3] & 0xFFFFu;
            good = !(st & 0x80000000u) && (st & 2u);
        } else {
            st = d->w[3];
            if (!(st & DD)) return 0;
            nic_barrier();
            len = d->w[2] & 0xFFFFu;
            good = !(st & 0x9700u) && (st & 2u);     /* damaged on the wire, or a piece of one */
        }
        if (len > max) len = max;
        if (good) memcpy(buf, n->rxbuf + i * NIC_BUF, len);
        rx_give(n, i);
        nic_barrier();
        n->rxi = (i + 1) % NRX;
        W(n, n->rxq + Q_T, i);
        if (good && len) return (uint16_t)len;
    }
    return 0;
}

static void in_mac(int u, uint8_t mac[6]) { memcpy(mac, g_u[u].mac, 6); }

int intel_probe(const pci_dev_t *d, nic_found_t *f)
{
    unsigned k;
    intel_t *n;
    uint8_t *mem;

    if (d->vendor != 0x8086) return NIC_NOT_MINE;
    for (k = 0; k < sizeof CHIPS / sizeof CHIPS[0]; k++) if (CHIPS[k].id == d->device) break;
    if (k == sizeof CHIPS / sizeof CHIPS[0]) return NIC_NOT_MINE;
    if (g_nu >= UNITS) return NIC_FAILED;

    n = &g_u[g_nu];
    memset(n, 0, sizeof *n);
    n->pci = d;
    n->gen = CHIPS[k].gen;
    n->ops.name = CHIPS[k].name;
    n->ops.send = in_send; n->ops.recv = in_recv; n->ops.get_mac = in_mac; n->ops.link_up = in_link;
    n->rxq = n->gen == IGC ? RX_IGC : RX_OLD;
    n->txq = n->gen == IGC ? TX_IGC : TX_OLD;

    n->io = nic_map(d, nic_first_mem_bar(d), 0x20000);
    if (!n->io) return NIC_FAILED;
    if (n->gen == PCIE) nic_no_aspm(d);

    mem = nic_dma(4096 + (NRX + NTX) * NIC_BUF);
    if (!mem) { klog(KLOG_WARN, "NIC: no memory for %s", n->ops.name); return NIC_FAILED; }
    n->rx = (desc_t *)mem;                       /* 1024 bytes */
    n->tx = (desc_t *)(mem + 2048);              /*  256 bytes */
    n->rxbuf = mem + 4096;
    n->txbuf = n->rxbuf + NRX * NIC_BUF;

    if (!reset(n)) { klog(KLOG_WARN, "NIC: %s did not come out of its reset", n->ops.name); return NIC_FAILED; }
    read_mac(n);
    if (!nic_mac_ok(n->mac)) { klog(KLOG_WARN, "NIC: %s has no address of its own", n->ops.name); return NIC_FAILED; }
    if (!rings(n)) { klog(KLOG_WARN, "NIC: %s did not start its queues", n->ops.name); return NIC_FAILED; }
    phy_wake(n);

    n->ok = 1;
    f->ops = &n->ops; f->kind = NET_BUS_E1000; f->unit = g_nu++;
    return NIC_OK;
}

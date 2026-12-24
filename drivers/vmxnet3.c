/* drivers/vmxnet3.c -- the network card VMware made up (0.9.20.4).

   VMware offers it as "VMXNET 3"; ESXi picks it by default for newer
   systems, and QEMU imitates it. The driver fills one shared page that
   says where the rings are, and the device reads it on a command.

   Every descriptor has a "gen" bit instead of an owner: a descriptor
   belongs to the reader when its bit equals the reader's, and each side
   flips its own when it passes the end of the ring. */
#include "../include/types.h"
#include "../include/nic.h"
#include "../include/mmio.h"
#include "../include/pit.h"
#include "../include/klog.h"
#include "../include/string.h"

/* window 0: the doorbells */
#define PT_IMR       0x000
#define PT_TXPROD    0x600
#define PT_RXPROD    0x800
#define PT_RXPROD2   0xA00
/* window 1: the rest */
#define VD_VRRS      0x00
#define VD_UVRS      0x08
#define VD_DSAL      0x10
#define VD_DSAH      0x18
#define VD_CMD       0x20
#define VD_MACL      0x28
#define VD_MACH      0x30

#define CMD_ACTIVATE 0xCAFE0000u
#define CMD_QUIESCE  0xCAFE0001u
#define CMD_RESET    0xCAFE0002u
#define CMD_RXMODE   0xCAFE0003u
#define CMD_LINK     0xF00D0002u

#define MAGIC        3133079265u        /* 0xBABEFEE1 */

#define NRX   64                        /* multiples of 32 */
#define NTX   32
#define UNITS 4

/* The shared page. The device reads it at fixed places, so every field is
   spelled out and a 64-bit one is two halves: the 32-bit kernel aligns a
   uint64_t to 4 bytes and the 64-bit one to 8. */
typedef struct {
    uint32_t magic, size;
    /* misc */
    uint32_t drv_version, guest, rev_support, upt_support;
    uint32_t upt_features[2], drv_data[2], queues[2];
    uint32_t drv_data_len, queues_len, mtu;
    uint16_t max_rx_sg;
    uint8_t  ntxq, nrxq;
    uint32_t reserved0[4];
    /* interrupts */
    uint8_t  automask, nintr, event_intr, mod[25];
    uint32_t intr_ctrl, reserved1[2];
    /* the receive filter */
    uint32_t rx_mode;
    uint16_t mc_len, pad;
    uint32_t mc_table[2];
    uint32_t vlan[128];
    uint32_t rss[4], pm[4], plugin[4];
    uint32_t event, reserved2[5];
} __attribute__((packed)) shared_t;

typedef struct {
    uint32_t deferred, threshold, reserved0[2];
    uint32_t ring[2], data[2], comp[2], drv[2], reserved1[2];
    uint32_t ring_n, data_n, comp_n, drv_len;
    uint8_t  intr, pad[7];
    uint8_t  stopped, pad1[3];
    uint32_t error;
    uint8_t  stats[80 + 88];
} __attribute__((packed)) txq_t;

typedef struct {
    uint8_t  update_prod, pad[15];
    uint32_t ring[2], ring2[2], comp[2], drv[2], data[2];
    uint32_t ring_n, ring2_n, comp_n, drv_len;
    uint8_t  intr, pad1[7];
    uint8_t  stopped, pad2[3];
    uint32_t error;
    uint8_t  stats[80 + 88];
} __attribute__((packed)) rxq_t;

_Static_assert(__builtin_offsetof(shared_t, drv_version) == 8,   "vmxnet3 misc");
_Static_assert(__builtin_offsetof(shared_t, automask)    == 80,  "vmxnet3 interrupts");
_Static_assert(__builtin_offsetof(shared_t, rx_mode)     == 120, "vmxnet3 filter");
_Static_assert(__builtin_offsetof(shared_t, rss)         == 648, "vmxnet3 rss");
_Static_assert(__builtin_offsetof(shared_t, event)       == 696, "vmxnet3 events");
_Static_assert(sizeof(txq_t) == 256 && sizeof(rxq_t) == 256,      "vmxnet3 queues");

typedef struct { volatile uint32_t w[4]; } desc_t;
#define GEN     0x80000000u             /* in a receive or completion descriptor */
#define TX_GEN  (1u << 14)
#define TX_EOP  (1u << 12)
#define TX_CQ   (1u << 13)

typedef struct {
    uint32_t     pt, vd;
    uint8_t      mac[6];
    shared_t    *sh;
    desc_t      *tx, *txc, *rx, *rxc;
    uint8_t     *rxbuf, *txbuf;
    uint32_t     txi, tx_gen, tx_busy;      /* next to fill, its gen, how many are out */
    uint32_t     txci, txc_gen;             /* next completion */
    uint32_t     rxi, rx_gen;               /* next to hand to the device */
    uint32_t     rxci, rxc_gen;
    int          up;
    uint32_t     up_ms;
    netdev_ops_t ops;
} vmx_t;

static vmx_t g_u[UNITS];
static int   g_nu;

static uint32_t command(vmx_t *n, uint32_t c) { mmio_write32(n->vd, VD_CMD, c); return mmio_read32(n->vd, VD_CMD); }
static uint32_t phys(const volatile void *p)  { return (uint32_t)(uintptr_t)p; }

/* one receive buffer to the device: slot k always has buffer k */
static void rx_give(vmx_t *n)
{
    desc_t *d = &n->rx[n->rxi];
    d->w[0] = phys(n->rxbuf + n->rxi * NIC_BUF);
    d->w[1] = 0;
    d->w[3] = 0;
    nic_barrier();
    d->w[2] = NIC_BUF | (n->rx_gen ? GEN : 0);
    if (++n->rxi == NRX) { n->rxi = 0; n->rx_gen ^= 1; }
}

static int v_link(int u)
{
    vmx_t   *n = &g_u[u];
    uint32_t now = boot_ms();
    /* a command leaves the virtual machine; twice a second is plenty */
    if (!n->up_ms || now - n->up_ms > 500) {
        n->up = (int)(command(n, CMD_LINK) & 1u);
        n->up_ms = now ? now : 1;
    }
    return n->up;
}

static void tx_done(vmx_t *n)
{
    while (n->tx_busy) {
        uint32_t v = n->txc[n->txci].w[3];
        if ((v >> 31) != n->txc_gen) return;
        n->tx_busy--;
        if (++n->txci == NTX) { n->txci = 0; n->txc_gen ^= 1; }
    }
}

static int v_send(int u, const void *data, uint16_t len)
{
    vmx_t   *n = &g_u[u];
    desc_t  *d;
    uint8_t *b;

    if (len > NIC_MAX_TX) return -1;
    tx_done(n);
    for (int t = 0; n->tx_busy >= NTX - 1; t++) {
        if (t == 20000) return -1;
        nic_us(1);
        tx_done(n);
    }
    d = &n->tx[n->txi];
    b = n->txbuf + n->txi * NIC_BUF;
    memcpy(b, data, len);
    if (len < NIC_MIN_TX) { memset(b + len, 0, (uint32_t)(NIC_MIN_TX - len)); len = NIC_MIN_TX; }
    d->w[0] = phys(b);
    d->w[1] = 0;
    d->w[3] = TX_EOP | TX_CQ;
    nic_barrier();
    d->w[2] = len | (n->tx_gen ? TX_GEN : 0);
    nic_barrier();
    if (++n->txi == NTX) { n->txi = 0; n->tx_gen ^= 1; }
    n->tx_busy++;
    mmio_write32(n->pt, PT_TXPROD, n->txi);
    return 0;
}

static uint16_t v_recv(int u, void *buf, uint16_t max)
{
    vmx_t *n = &g_u[u];

    for (int k = 0; k < NRX; k++) {
        desc_t  *c = &n->rxc[n->rxci];
        uint32_t v = c->w[3], idx, len;
        int good;

        if ((v >> 31) != n->rxc_gen) return 0;
        nic_barrier();
        idx = c->w[0] & 0xFFFu;
        len = c->w[2] & 0x3FFFu;
        /* a whole frame, in the first ring, with nothing wrong */
        good = (c->w[0] & 0xC000u) == 0xC000u && !(c->w[2] & 0x4000u) && idx < NRX && len;
        if (len > NIC_BUF) len = NIC_BUF;
        if (len > max) len = max;
        if (good) memcpy(buf, n->rxbuf + idx * NIC_BUF, len);
        if (++n->rxci == 2 * NRX) { n->rxci = 0; n->rxc_gen ^= 1; }
        rx_give(n);
        nic_barrier();
        mmio_write32(n->pt, PT_RXPROD, n->rxi);
        if (good) return (uint16_t)len;
    }
    return 0;
}

static void v_mac(int u, uint8_t mac[6]) { memcpy(mac, g_u[u].mac, 6); }

int vmxnet3_probe(const pci_dev_t *d, nic_found_t *f)
{
    vmx_t   *n;
    uint8_t *mem;
    txq_t   *tq;
    rxq_t   *rq;
    uint32_t lo, hi;

    if (d->vendor != 0x15AD || d->device != 0x07B0) return NIC_NOT_MINE;
    if (g_nu >= UNITS) return NIC_FAILED;
    n = &g_u[g_nu];
    memset(n, 0, sizeof *n);
    n->ops.name = "VMware VMXNET3";
    n->ops.send = v_send; n->ops.recv = v_recv; n->ops.get_mac = v_mac; n->ops.link_up = v_link;

    n->pt = nic_map(d, 0, 0x1000);
    n->vd = nic_map(d, pci_bar_is_64(d, 0) ? 2 : 1, 0x1000);
    if (!n->pt || !n->vd) return NIC_FAILED;
    if (!(mmio_read32(n->vd, VD_VRRS) & 1u) || !(mmio_read32(n->vd, VD_UVRS) & 1u)) {
        klog(KLOG_WARN, "NIC: this VMXNET3 has no version 1");
        return NIC_FAILED;
    }
    command(n, CMD_QUIESCE);
    command(n, CMD_RESET);
    mmio_write32(n->vd, VD_VRRS, 1);
    mmio_write32(n->vd, VD_UVRS, 1);

    /* page 0: the shared page, the queues at 2048.
       page 1: the rings, each on a multiple of 512 */
    mem = nic_dma(3 * 4096 + (NRX + NTX) * NIC_BUF);
    if (!mem) { klog(KLOG_WARN, "NIC: no memory for %s", n->ops.name); return NIC_FAILED; }
    n->sh  = (shared_t *)mem;
    tq     = (txq_t *)(mem + 2048);
    rq     = (rxq_t *)(mem + 2048 + 256);
    n->tx  = (desc_t *)(mem + 4096);                    /*  512 bytes */
    n->txc = (desc_t *)(mem + 4096 + 512);              /*  512 */
    n->rx  = (desc_t *)(mem + 4096 + 1024);             /* 1024 */
    n->rxc = (desc_t *)(mem + 4096 + 2048);             /* 2048: twice the ring */
    n->rxbuf = mem + 3 * 4096;
    n->txbuf = n->rxbuf + NRX * NIC_BUF;
    n->tx_gen = n->txc_gen = n->rx_gen = n->rxc_gen = 1;

    lo = mmio_read32(n->vd, VD_MACL); hi = mmio_read32(n->vd, VD_MACH);
    for (int i = 0; i < 4; i++) n->mac[i] = (uint8_t)(lo >> (8 * i));
    n->mac[4] = (uint8_t)hi; n->mac[5] = (uint8_t)(hi >> 8);
    if (!nic_mac_ok(n->mac)) { klog(KLOG_WARN, "NIC: %s has no address of its own", n->ops.name); return NIC_FAILED; }

    n->sh->magic = MAGIC;
    n->sh->size = sizeof(shared_t);
    n->sh->drv_version = 0x00010000u;
    n->sh->guest = (sizeof(void *) == 8 ? 2u : 1u) | (1u << 2);     /* 32 or 64 bits, "Linux" */
    n->sh->rev_support = n->sh->upt_support = 1;
    n->sh->queues[0] = phys(tq);
    n->sh->queues_len = sizeof(txq_t) + sizeof(rxq_t);
    n->sh->drv_data[0] = phys(mem); n->sh->drv_data_len = 0;
    n->sh->mtu = 1500;
    n->sh->max_rx_sg = 1;
    n->sh->ntxq = n->sh->nrxq = 1;
    n->sh->nintr = 1;
    n->sh->intr_ctrl = 1;                               /* no interrupts */
    n->sh->rx_mode = 0x01 | 0x04;                       /* ours, and broadcasts */
    tq->ring[0] = phys(n->tx);  tq->comp[0] = phys(n->txc);
    tq->ring_n = NTX; tq->comp_n = NTX;
    rq->ring[0] = phys(n->rx);  rq->comp[0] = phys(n->rxc);
    rq->ring_n = NRX; rq->comp_n = 2 * NRX;

    /* one slot stays empty, with the wrong gen, so the device stops there */
    for (int i = 0; i < NRX - 1; i++) rx_give(n);
    nic_barrier();
    mmio_write32(n->vd, VD_DSAL, phys(n->sh));
    mmio_write32(n->vd, VD_DSAH, 0);
    lo = command(n, CMD_ACTIVATE);
    if (lo) { klog(KLOG_WARN, "NIC: %s refused to start (%x)", n->ops.name, lo); return NIC_FAILED; }
    mmio_write32(n->pt, PT_IMR, 1);
    mmio_write32(n->pt, PT_RXPROD, n->rxi);
    command(n, CMD_RXMODE);

    f->ops = &n->ops; f->kind = NET_BUS_PCI; f->unit = g_nu++;
    return NIC_OK;
}

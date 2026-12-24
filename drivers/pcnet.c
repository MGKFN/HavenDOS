/* drivers/pcnet.c -- AMD PCnet, the older virtual card (0.9.20.4).

   What VMware gives an older or unknown guest ("Flexible"), what
   VirtualBox has as PCnet-PCI II and PCnet-FAST III (its default for
   years), and on cards and boards of the 1990s. Used in its 32-bit mode
   with 16-byte descriptors. */
#include "../include/types.h"
#include "../include/nic.h"
#include "../include/io.h"
#include "../include/pit.h"
#include "../include/klog.h"
#include "../include/string.h"

/* from the I/O base, in 32-bit mode */
#define RDP     0x10
#define RAP     0x14
#define RESET   0x18
#define BDP     0x1C
#define RESET16 0x14

#define CSR0_INIT  0x0001
#define CSR0_STRT  0x0002
#define CSR0_STOP  0x0004
#define CSR0_TDMD  0x0008
#define CSR0_IDON  0x0100

/* the status half of a descriptor's second dword */
#define OWN   0x80000000u
#define ERR   0x40000000u
#define STP   0x02000000u
#define ENP   0x01000000u

#define LOG_RX 6
#define LOG_TX 4
#define NRX   (1 << LOG_RX)
#define NTX   (1 << LOG_TX)
#define UNITS 4

typedef struct { volatile uint32_t w[4]; } desc_t;

typedef struct {
    uint16_t     io;
    uint8_t      mac[6];
    desc_t      *rx, *tx;
    uint8_t     *rxbuf, *txbuf;
    uint32_t     rxi, txi;
    netdev_ops_t ops;
} pcn_t;

static pcn_t g_u[UNITS];
static int   g_nu;

static uint32_t csr_rd(pcn_t *n, uint32_t r)             { outl((uint16_t)(n->io + RAP), r); return inl((uint16_t)(n->io + RDP)) & 0xFFFFu; }
static void     csr_wr(pcn_t *n, uint32_t r, uint32_t v) { outl((uint16_t)(n->io + RAP), r); outl((uint16_t)(n->io + RDP), v); }
static uint32_t bcr_rd(pcn_t *n, uint32_t r)             { outl((uint16_t)(n->io + RAP), r); return inl((uint16_t)(n->io + BDP)) & 0xFFFFu; }
static void     bcr_wr(pcn_t *n, uint32_t r, uint32_t v) { outl((uint16_t)(n->io + RAP), r); outl((uint16_t)(n->io + BDP), v); }

static uint32_t minus(uint32_t len) { return (0u - len) & 0xFFFFu; }        /* lengths are negative here */

static void rx_give(pcn_t *n, uint32_t i)
{
    n->rx[i].w[0] = (uint32_t)(uintptr_t)(n->rxbuf + i * NIC_BUF);
    n->rx[i].w[2] = 0;
    nic_barrier();
    n->rx[i].w[1] = OWN | minus(NIC_BUF);
}

/* the link lamp's register: only its set-up bits while the lamp is out */
static int p_link(int u) { return bcr_rd(&g_u[u], 4) != 0x00C0u; }

static int p_send(int u, const void *data, uint16_t len)
{
    pcn_t   *n = &g_u[u];
    desc_t  *d = &n->tx[n->txi];
    uint8_t *b = n->txbuf + n->txi * NIC_BUF;

    if (len > NIC_MAX_TX) return -1;
    for (int t = 0; d->w[1] & OWN; t++) {
        if (t == 5000) return -1;
        nic_us(1);
    }
    memcpy(b, data, len);
    if (len < NIC_MIN_TX) { memset(b + len, 0, (uint32_t)(NIC_MIN_TX - len)); len = NIC_MIN_TX; }
    d->w[0] = (uint32_t)(uintptr_t)b;
    d->w[2] = 0;
    nic_barrier();
    d->w[1] = OWN | STP | ENP | minus(len);
    nic_barrier();
    n->txi = (n->txi + 1) % NTX;
    csr_wr(n, 0, CSR0_TDMD);
    return 0;
}

static uint16_t p_recv(int u, void *buf, uint16_t max)
{
    pcn_t *n = &g_u[u];

    for (int k = 0; k < NRX; k++) {
        uint32_t i = n->rxi, st = n->rx[i].w[1], len;
        int good;

        if (st & OWN) return 0;
        nic_barrier();
        len = n->rx[i].w[2] & 0xFFFu;
        good = !(st & ERR) && (st & (STP | ENP)) == (STP | ENP) && len > 4;
        if (good) {
            len -= 4;                                       /* the CRC */
            if (len > max) len = max;
            memcpy(buf, n->rxbuf + i * NIC_BUF, len);
        }
        rx_give(n, i);
        n->rxi = (i + 1) % NRX;
        if (good) return (uint16_t)len;
    }
    return 0;
}

static void p_mac(int u, uint8_t mac[6]) { memcpy(mac, g_u[u].mac, 6); }

int pcnet_probe(const pci_dev_t *d, nic_found_t *f)
{
    pcn_t    *n;
    uint8_t  *mem;
    uint32_t *ib, id, i;

    if (d->vendor != 0x1022 || (d->device != 0x2000 && d->device != 0x2001)) return NIC_NOT_MINE;
    if (g_nu >= UNITS) return NIC_FAILED;
    n = &g_u[g_nu];
    memset(n, 0, sizeof *n);
    n->ops.name = "AMD PCnet";
    n->ops.send = p_send; n->ops.recv = p_recv; n->ops.get_mac = p_mac; n->ops.link_up = p_link;
    pci_set_d0(d, sleep_ms);
    pci_enable(d, 1);
    n->io = pci_bar_io(d, 0);
    if (!n->io) return NIC_FAILED;

    /* a reset is a read, in either mode; the first 32-bit write to RDP
       chooses 32-bit mode until the next one */
    inl((uint16_t)(n->io + RESET));
    inw((uint16_t)(n->io + RESET16));
    sleep_ms(2);
    outl((uint16_t)(n->io + RDP), 0);
    csr_wr(n, 0, CSR0_STOP);
    id = csr_rd(n, 88) | csr_rd(n, 89) << 16;
    if ((id & 0xFFFu) != 0x003u) { klog(KLOG_WARN, "NIC: this AMD card does not answer as a PCnet (%x)", id); return NIC_FAILED; }

    id = inl(n->io);
    for (i = 0; i < 4; i++) n->mac[i] = (uint8_t)(id >> (8 * i));
    id = inl((uint16_t)(n->io + 4));
    n->mac[4] = (uint8_t)id; n->mac[5] = (uint8_t)(id >> 8);
    if (!nic_mac_ok(n->mac)) { klog(KLOG_WARN, "NIC: %s has no address of its own", n->ops.name); return NIC_FAILED; }

    mem = nic_dma(4096 + (NRX + NTX) * NIC_BUF);
    if (!mem) { klog(KLOG_WARN, "NIC: no memory for %s", n->ops.name); return NIC_FAILED; }
    n->rx = (desc_t *)mem;                                  /* 1024 bytes */
    n->tx = (desc_t *)(mem + 1024);                         /*  256 */
    ib = (uint32_t *)(mem + 2048);
    n->rxbuf = mem + 4096;
    n->txbuf = n->rxbuf + NRX * NIC_BUF;
    for (i = 0; i < NRX; i++) rx_give(n, i);

    bcr_wr(n, 20, 2);                                       /* 16-byte descriptors, 32-bit addresses */
    bcr_wr(n, 2, bcr_rd(n, 2) | 2);                         /* it picks the socket itself */
    bcr_wr(n, 4, 0x00C0);                                   /* the lamp shows the link */
    csr_wr(n, 3, 0x5F00);                                   /* no interrupts */
    csr_wr(n, 4, 0x0915);                                   /* pads short frames, no counters */
    csr_wr(n, 5, 0);

    ib[0] = (uint32_t)LOG_TX << 28 | (uint32_t)LOG_RX << 20;        /* mode 0: ours, and broadcasts */
    ib[1] = (uint32_t)n->mac[0] | (uint32_t)n->mac[1] << 8 | (uint32_t)n->mac[2] << 16 | (uint32_t)n->mac[3] << 24;
    ib[2] = (uint32_t)n->mac[4] | (uint32_t)n->mac[5] << 8;
    ib[3] = ib[4] = 0;                                      /* no multicast */
    ib[5] = (uint32_t)(uintptr_t)n->rx;
    ib[6] = (uint32_t)(uintptr_t)n->tx;
    nic_barrier();
    csr_wr(n, 1, (uint32_t)(uintptr_t)ib & 0xFFFFu);
    csr_wr(n, 2, (uint32_t)(uintptr_t)ib >> 16);
    csr_wr(n, 0, CSR0_INIT);
    for (i = 0; i < 100 && !(csr_rd(n, 0) & CSR0_IDON); i++) sleep_ms(1);
    if (i == 100) { klog(KLOG_WARN, "NIC: %s did not start", n->ops.name); return NIC_FAILED; }
    csr_wr(n, 0, CSR0_IDON | CSR0_STRT);

    f->ops = &n->ops; f->kind = NET_BUS_PCI; f->unit = g_nu++;
    return NIC_OK;
}

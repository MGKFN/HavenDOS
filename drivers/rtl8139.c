/* drivers/rtl8139.c -- the plain RTL8139, 100 Mb/s (rewritten 0.9.20.4).

   The card of cheap PCI boards and of UTM's and older QEMU's machines.
   Received frames land one after another in one 8 KB ring, each behind a
   4-byte header; four registers send. The later 8139C+ has real rings
   and belongs to drivers/rtl8169.c.

   Until 0.9.20.4 the frame that crossed the end of the ring was read as if
   it continued at the start, while the card had been told (RCR_WRAP) to
   write on past the end. About one frame in six came out damaged and was
   sent again by TCP. */
#include "../include/types.h"
#include "../include/io.h"
#include "../include/nic.h"
#include "../include/pit.h"
#include "../include/klog.h"
#include "../include/string.h"

#define IDR0     0x00
#define TSD0     0x10           /* four: status and length */
#define TSAD0    0x20           /* four: address */
#define RBSTART  0x30
#define CR       0x37
#define CAPR     0x38           /* where we have read to, minus 16 */
#define IMR      0x3C
#define ISR      0x3E
#define TCR      0x40
#define RCR      0x44
#define CFG9346  0x50
#define CONFIG1  0x52
#define MSR      0x58

#define CR_RST   0x10
#define CR_RE    0x08
#define CR_TE    0x04
#define CR_BUFE  0x01           /* nothing waiting */
#define TSD_OWN  0x2000         /* the card is done with it */
#define MSR_LINKB 0x04          /* no link */
/* ours and broadcasts, a frame never split at the end, any burst, 8 KB */
#define RCR_USE  ((1u << 1) | (1u << 3) | (1u << 7) | (7u << 8))

#define RING     8192u
#define RXBYTES  (RING + 16 + 2048)
#define NTX      4
#define UNITS    2

typedef struct {
    uint16_t     io;
    uint8_t      mac[6];
    uint8_t     *rx, *tx;
    uint32_t     rxp, txi;
    netdev_ops_t ops;
} rtl_t;

static rtl_t g_u[UNITS];
static int   g_nu;

static int start(rtl_t *n)
{
    outb((uint16_t)(n->io + CR), CR_RST);
    for (int i = 0; inb((uint16_t)(n->io + CR)) & CR_RST; i++) {
        if (i == 100) return 0;
        sleep_ms(1);
    }
    outl((uint16_t)(n->io + RBSTART), (uint32_t)(uintptr_t)n->rx);
    outw((uint16_t)(n->io + IMR), 0);
    outw((uint16_t)(n->io + ISR), 0xFFFF);
    for (int i = 0; i < NTX; i++)
        outl((uint16_t)(n->io + TSAD0 + i * 4), (uint32_t)(uintptr_t)(n->tx + i * NIC_BUF));
    outb((uint16_t)(n->io + CR), CR_RE | CR_TE);
    outl((uint16_t)(n->io + TCR), 0x03000700);          /* the normal gap, any burst */
    outl((uint16_t)(n->io + RCR), RCR_USE);
    n->rxp = n->txi = 0;
    return 1;
}

static int r_link(int u) { return !(inb((uint16_t)(g_u[u].io + MSR)) & MSR_LINKB); }

static int r_send(int u, const void *data, uint16_t len)
{
    rtl_t   *n = &g_u[u];
    uint16_t reg = (uint16_t)(n->io + TSD0 + n->txi * 4);
    uint8_t *b = n->tx + n->txi * NIC_BUF;

    if (len > NIC_MAX_TX) return -1;
    for (int t = 0; !(inl(reg) & TSD_OWN); t++) {
        if (t == 2000) return -1;
        nic_us(1);
    }
    memcpy(b, data, len);
    if (len < NIC_MIN_TX) { memset(b + len, 0, (uint32_t)(NIC_MIN_TX - len)); len = NIC_MIN_TX; }
    nic_barrier();
    outl(reg, len);
    n->txi = (n->txi + 1) % NTX;
    return 0;
}

static uint16_t r_recv(int u, void *buf, uint16_t max)
{
    rtl_t *n = &g_u[u];
    uint32_t h, len, got;

    if (inb((uint16_t)(n->io + CR)) & CR_BUFE) return 0;
    nic_barrier();
    h = *(volatile uint32_t *)(n->rx + n->rxp);
    len = h >> 16;                                      /* with the CRC */
    if (len == 0xFFF0) return 0;                        /* still being written */
    if (!(h & 1u) || len < 8 || len > 1522) {
        /* the ring makes no sense any more: begin again */
        start(n);
        return 0;
    }
    got = len - 4;
    if (got > max) got = max;
    memcpy(buf, n->rx + n->rxp + 4, got);
    n->rxp = ((n->rxp + len + 4 + 3) & ~3u) % RING;
    outw((uint16_t)(n->io + CAPR), (uint16_t)(n->rxp - 16));
    outw((uint16_t)(n->io + ISR), 0x0051);              /* received, overflowed */
    return (uint16_t)got;
}

static void r_mac(int u, uint8_t mac[6]) { memcpy(mac, g_u[u].mac, 6); }

int rtl8139_probe(const pci_dev_t *d, nic_found_t *f)
{
    /* the same chip under the names of others */
    static const uint32_t ids[] = { 0x10EC8139, 0x10EC8138, 0x11131211, 0x11861300, 0x11861340, 0x13D1AB06, 0x018A0106 };
    uint32_t id = (uint32_t)d->vendor << 16 | d->device;
    unsigned k;
    rtl_t *n;

    for (k = 0; k < sizeof ids / sizeof ids[0] && ids[k] != id; k++) ;
    if (k == sizeof ids / sizeof ids[0]) return NIC_NOT_MINE;
    if (g_nu >= UNITS) return NIC_FAILED;
    n = &g_u[g_nu];
    memset(n, 0, sizeof *n);
    n->ops.name = "Realtek RTL8139";
    n->ops.send = r_send; n->ops.recv = r_recv; n->ops.get_mac = r_mac; n->ops.link_up = r_link;
    pci_set_d0(d, sleep_ms);
    pci_enable(d, 1);
    n->io = pci_bar_io(d, 0);
    if (!n->io) return NIC_FAILED;

    outb((uint16_t)(n->io + CFG9346), 0xC0);            /* awake */
    outb((uint16_t)(n->io + CONFIG1), (uint8_t)(inb((uint16_t)(n->io + CONFIG1)) & ~0x03u));
    outb((uint16_t)(n->io + CFG9346), 0);
    n->rx = nic_dma(RXBYTES + NTX * NIC_BUF);
    if (!n->rx) { klog(KLOG_WARN, "NIC: no memory for %s", n->ops.name); return NIC_FAILED; }
    n->tx = n->rx + RXBYTES;
    if (!start(n)) { klog(KLOG_WARN, "NIC: %s does not come out of its reset", n->ops.name); return NIC_FAILED; }
    for (int i = 0; i < 6; i++) n->mac[i] = inb((uint16_t)(n->io + IDR0 + i));
    if (!nic_mac_ok(n->mac)) { klog(KLOG_WARN, "NIC: %s has no address of its own", n->ops.name); return NIC_FAILED; }

    f->ops = &n->ops; f->kind = NET_BUS_RTL8139; f->unit = g_nu++;
    return NIC_OK;
}

/* drivers/virtionet.c -- virtio-net, the card of KVM (0.9.20.4).

   Proxmox, virt-manager, GNOME Boxes, UTM and most cloud machines offer
   it, and VirtualBox can. There are two ways in: the old one through I/O
   ports (device 1000h) and the "modern" one through memory windows that
   capabilities point at (1041h, and 1000h too). The rings are the same.
   Each frame has a small header of the device's in front, here in a
   descriptor of its own. */
#include "../include/types.h"
#include "../include/nic.h"
#include "../include/io.h"
#include "../include/mmio.h"
#include "../include/pit.h"
#include "../include/klog.h"
#include "../include/string.h"

/* the old way, from the I/O base */
#define L_DEVFEAT  0x00
#define L_DRVFEAT  0x04
#define L_QPFN     0x08
#define L_QSIZE    0x0C
#define L_QSEL     0x0E
#define L_QNOTIFY  0x10
#define L_STATUS   0x12
#define L_CONFIG   0x14
/* the modern way, in the common window */
#define M_DFSEL    0x00
#define M_DEVFEAT  0x04
#define M_GFSEL    0x08
#define M_DRVFEAT  0x0C
#define M_STATUS   0x14
#define M_QSEL     0x16
#define M_QSIZE    0x18
#define M_QMSIX    0x1A
#define M_QENABLE  0x1C
#define M_QNOFF    0x1E
#define M_QDESC    0x20
#define M_QAVAIL   0x28
#define M_QUSED    0x30

#define ST_ACK        1
#define ST_DRIVER     2
#define ST_DRIVER_OK  4
#define ST_FEATURES   8
#define ST_FAILED   128

#define F_MAC      (1u << 5)
#define F_STATUS   (1u << 16)
#define F_VERSION1 (1u << 0)            /* bit 32 */

#define NRX   64                        /* frames; each takes two descriptors */
#define NTX   16
#define QMAX  1024
#define HDR   12
#define UNITS 4

typedef struct { volatile uint32_t addr, addr_hi, len; volatile uint16_t flags, next; } vdesc_t;
#define VD_NEXT  1
#define VD_WRITE 2

typedef struct {
    uint32_t           size;            /* the device's; a power of two */
    vdesc_t           *desc;
    volatile uint16_t *avail;           /* flags, idx, ring[size] */
    volatile uint8_t  *used;            /* flags16, idx16, { id32, len32 }[size] */
    uint16_t           aidx, uidx;
    uint32_t           bell;            /* modern: where to ring */
} vq_t;

typedef struct {
    uint16_t     port;                  /* the old way, or 0 */
    uint32_t     common, notify, config;
    uint32_t     notify_mul;
    uint8_t      hdr;                   /* 10 or 12 bytes */
    uint8_t      has_status;
    uint8_t      mac[6];
    vq_t         rx, tx;
    uint8_t     *rxbuf, *txbuf, *hdrs;
    uint32_t     tx_free;               /* one bit for each of the NTX frames */
    netdev_ops_t ops;
} vnet_t;

static vnet_t g_u[UNITS];
static int    g_nu;

static uint32_t phys(const volatile void *p) { return (uint32_t)(uintptr_t)p; }

static void    status_set(vnet_t *n, uint8_t v) { if (n->port) outb((uint16_t)(n->port + L_STATUS), v); else mmio_write8(n->common, M_STATUS, v); }
static uint8_t status_get(vnet_t *n)            { return n->port ? inb((uint16_t)(n->port + L_STATUS)) : mmio_read8(n->common, M_STATUS); }

static uint16_t used_idx(vq_t *q)               { return *(volatile uint16_t *)(q->used + 2); }
static uint32_t used_id(vq_t *q)                { return *(volatile uint32_t *)(q->used + 4 + (q->uidx & (q->size - 1)) * 8); }
static uint32_t used_len(vq_t *q)               { return *(volatile uint32_t *)(q->used + 8 + (q->uidx & (q->size - 1)) * 8); }

static void push(vq_t *q, uint16_t head)
{
    q->avail[2 + (q->aidx & (q->size - 1))] = head;
    nic_barrier();
    q->avail[1] = ++q->aidx;
    /* the device's "I am asleep" flag is not looked at: always ring */
    __asm__ volatile("lock; addl $0, (%0)" :: "r"(q->desc) : "memory", "cc");
}

static void ring(vnet_t *n, uint16_t which)
{
    if (n->port) outw((uint16_t)(n->port + L_QNOTIFY), which);
    else         mmio_write16((which ? n->tx.bell : n->rx.bell), 0, which);
}

/* queue `which`, in the layout the old way prescribes; the modern way
   takes any, so it gets the same */
static int queue(vnet_t *n, vq_t *q, uint16_t which)
{
    uint32_t bytes, used_at;
    uint8_t *mem;

    if (n->port) {
        outw((uint16_t)(n->port + L_QSEL), which);
        q->size = inw((uint16_t)(n->port + L_QSIZE));
    } else {
        mmio_write16(n->common, M_QSEL, which);
        q->size = mmio_read16(n->common, M_QSIZE);
        if (q->size > 256) { q->size = 256; mmio_write16(n->common, M_QSIZE, 256); }
    }
    if (q->size < 2 * NTX || q->size > QMAX || (q->size & (q->size - 1))) return 0;

    used_at = (q->size * 16 + 6 + q->size * 2 + 4095u) & ~4095u;
    bytes = used_at + 6 + q->size * 8;
    mem = nic_dma(bytes);
    if (!mem) return 0;
    q->desc  = (vdesc_t *)mem;
    q->avail = (volatile uint16_t *)(mem + q->size * 16);
    q->used  = mem + used_at;
    q->avail[0] = 1;                                /* no interrupts */

    if (n->port) {
        outl((uint16_t)(n->port + L_QPFN), phys(mem) >> 12);
    } else {
        mmio_write16(n->common, M_QMSIX, 0xFFFF);
        mmio_write64(n->common, M_QDESC,  phys(q->desc));
        mmio_write64(n->common, M_QAVAIL, phys(q->avail));
        mmio_write64(n->common, M_QUSED,  phys(q->used));
        q->bell = n->notify + mmio_read16(n->common, M_QNOFF) * n->notify_mul;
        mmio_write16(n->common, M_QENABLE, 1);
    }
    return 1;
}

/* the modern way: capabilities of kind 9 say where each window is */
static int windows(vnet_t *n, const pci_dev_t *d)
{
    uint32_t base[6] = { 0 };
    for (uint8_t c = nic_cap(d, 9, 0); c; c = nic_cap(d, 9, c)) {
        uint32_t w0 = pci_cfg_read32(d->bus, d->dev, d->fn, c);
        uint32_t bar = pci_cfg_read32(d->bus, d->dev, d->fn, (uint8_t)(c + 4)) & 0xFFu;
        uint32_t off = pci_cfg_read32(d->bus, d->dev, d->fn, (uint8_t)(c + 8));
        uint32_t len = pci_cfg_read32(d->bus, d->dev, d->fn, (uint8_t)(c + 12));
        uint32_t kind = w0 >> 24;
        if (kind != 1 && kind != 2 && kind != 4) continue;
        if (bar > 5 || (d->bar[bar] & 1u)) continue;
        if (!base[bar]) base[bar] = nic_map(d, (int)bar, 0x10000);
        if (!base[bar]) continue;
        if (kind == 1 && !n->common) n->common = base[bar] + off;
        if (kind == 4 && !n->config) n->config = base[bar] + off;
        if (kind == 2 && !n->notify) {
            n->notify = base[bar] + off;
            n->notify_mul = pci_cfg_read32(d->bus, d->dev, d->fn, (uint8_t)(c + 16));
        }
        (void)len;
    }
    return n->common && n->notify && n->config;
}

static int features(vnet_t *n)
{
    if (n->port) {
        uint32_t f = inl((uint16_t)(n->port + L_DEVFEAT)) & (F_MAC | F_STATUS);
        outl((uint16_t)(n->port + L_DRVFEAT), f);
        n->has_status = (f & F_STATUS) != 0;
        n->hdr = 10;
        return (f & F_MAC) != 0;
    } else {
        uint32_t f, f1;
        mmio_write32(n->common, M_DFSEL, 0); f  = mmio_read32(n->common, M_DEVFEAT) & (F_MAC | F_STATUS);
        mmio_write32(n->common, M_DFSEL, 1); f1 = mmio_read32(n->common, M_DEVFEAT) & F_VERSION1;
        if (!f1) return 0;
        mmio_write32(n->common, M_GFSEL, 0); mmio_write32(n->common, M_DRVFEAT, f);
        mmio_write32(n->common, M_GFSEL, 1); mmio_write32(n->common, M_DRVFEAT, f1);
        status_set(n, ST_ACK | ST_DRIVER | ST_FEATURES);
        if (!(status_get(n) & ST_FEATURES)) return 0;
        n->has_status = (f & F_STATUS) != 0;
        n->hdr = 12;
        return (f & F_MAC) != 0;
    }
}

static uint8_t conf8(vnet_t *n, uint32_t at)
{
    return n->port ? inb((uint16_t)(n->port + L_CONFIG + at)) : mmio_read8(n->config, at);
}

static int n_link(int u)
{
    vnet_t *n = &g_u[u];
    return n->has_status ? (conf8(n, 6) & 1) : 1;
}

static int n_send(int u, const void *data, uint16_t len)
{
    vnet_t  *n = &g_u[u];
    uint32_t k;
    uint8_t *b;

    if (len > NIC_MAX_TX) return -1;
    for (int t = 0; ; t++) {
        while (n->tx.uidx != used_idx(&n->tx)) {
            nic_barrier();
            n->tx_free |= 1u << ((used_id(&n->tx) / 2) % NTX);
            n->tx.uidx++;
        }
        if (n->tx_free) break;
        if (t == 20000) return -1;
        nic_us(1);
    }
    for (k = 0; !(n->tx_free & (1u << k)); k++) ;
    n->tx_free &= ~(1u << k);
    b = n->txbuf + k * NIC_BUF;
    memcpy(b, data, len);
    if (len < NIC_MIN_TX) { memset(b + len, 0, (uint32_t)(NIC_MIN_TX - len)); len = NIC_MIN_TX; }
    n->tx.desc[2 * k + 1].len = len;
    push(&n->tx, (uint16_t)(2 * k));
    ring(n, 1);
    return 0;
}

static uint16_t n_recv(int u, void *buf, uint16_t max)
{
    vnet_t *n = &g_u[u];

    while (n->rx.uidx != used_idx(&n->rx)) {
        uint32_t id, len;
        nic_barrier();
        id = used_id(&n->rx); len = used_len(&n->rx);
        n->rx.uidx++;
        if (id >= n->rx.size) continue;
        len = len > n->hdr ? len - n->hdr : 0;
        if (len > NIC_BUF) len = NIC_BUF;
        if (len > max) len = max;
        if (len) memcpy(buf, n->rxbuf + (id / 2) * NIC_BUF, len);
        push(&n->rx, (uint16_t)(id & ~1u));
        ring(n, 0);
        if (len) return (uint16_t)len;
    }
    return 0;
}

static void n_mac(int u, uint8_t mac[6]) { memcpy(mac, g_u[u].mac, 6); }

static void pair(vnet_t *n, vq_t *q, uint32_t k, uint8_t *hdr, uint8_t *buf, uint16_t dir)
{
    vdesc_t *a = &q->desc[2 * k], *b = a + 1;
    a->addr = phys(hdr); a->addr_hi = 0; a->len = n->hdr; a->flags = (uint16_t)(VD_NEXT | dir); a->next = (uint16_t)(2 * k + 1);
    b->addr = phys(buf); b->addr_hi = 0; b->len = NIC_BUF; b->flags = dir; b->next = 0;
}

int virtio_net_probe(const pci_dev_t *d, nic_found_t *f)
{
    vnet_t  *n;
    uint32_t nrx;
    const char *why = 0;

    if (d->vendor != 0x1AF4 || (d->device != 0x1000 && d->device != 0x1041)) return NIC_NOT_MINE;
    if (g_nu >= UNITS) return NIC_FAILED;
    n = &g_u[g_nu];
    memset(n, 0, sizeof *n);
    n->ops.name = "VirtIO Ethernet";
    n->ops.send = n_send; n->ops.recv = n_recv; n->ops.get_mac = n_mac; n->ops.link_up = n_link;

    pci_set_d0(d, sleep_ms);
    pci_enable(d, 1);
    if (d->device == 0x1000) n->port = pci_bar_io(d, 0);
    if (!n->port && !windows(n, d)) { klog(KLOG_WARN, "NIC: this VirtIO card has no window to talk through"); return NIC_FAILED; }

    status_set(n, 0);
    for (int i = 0; i < 100 && status_get(n); i++) sleep_ms(1);
    status_set(n, ST_ACK);
    status_set(n, ST_ACK | ST_DRIVER);

    if (!features(n))                    why = "offers no address or not version 1";
    else if (!queue(n, &n->rx, 0) ||
             !queue(n, &n->tx, 1))       why = "has no usable queues";
    nrx = n->rx.size / 2 < NRX ? n->rx.size / 2 : NRX;
    if (!why) {
        uint8_t *mem = nic_dma((NRX + NTX) * NIC_BUF + 4096);
        if (!mem) why = "found no memory";
        else { n->rxbuf = mem; n->txbuf = mem + NRX * NIC_BUF; n->hdrs = n->txbuf + NTX * NIC_BUF; }
    }
    if (!why) {
        for (int i = 0; i < 6; i++) n->mac[i] = conf8(n, (uint32_t)i);
        if (!nic_mac_ok(n->mac)) why = "has no address of its own";
    }
    if (why) {
        status_set(n, ST_FAILED);
        klog(KLOG_WARN, "NIC: this VirtIO card %s", why);
        return NIC_FAILED;
    }

    for (uint32_t k = 0; k < nrx; k++) pair(n, &n->rx, k, n->hdrs + 256 + k * HDR, n->rxbuf + k * NIC_BUF, VD_WRITE);
    for (uint32_t k = 0; k < NTX; k++) pair(n, &n->tx, k, n->hdrs + k * HDR, n->txbuf + k * NIC_BUF, 0);
    n->tx_free = (1u << NTX) - 1;

    status_set(n, (uint8_t)(ST_ACK | ST_DRIVER | ST_DRIVER_OK | (n->port ? 0 : ST_FEATURES)));
    for (uint32_t k = 0; k < nrx; k++) push(&n->rx, (uint16_t)(2 * k));
    ring(n, 0);

    f->ops = &n->ops; f->kind = NET_BUS_PCI; f->unit = g_nu++;
    return NIC_OK;
}

/* drivers/nic.c -- what the wired network drivers share. See include/nic.h. */
#include "../include/types.h"
#include "../include/io.h"
#include "../include/nic.h"
#include "../include/pit.h"
#include "../include/klog.h"
#include "../include/string.h"
#include "../include/highfb.h"

extern void *pmm_alloc_contig(uint32_t nblocks);

int nic_first_mem_bar(const pci_dev_t *d)
{
    for (int i = 0; i < 6; i++) {
        uint32_t hi = 0, lo = pci_bar_mem64(d, i, &hi);
        if (lo || hi) return i;
        if (pci_bar_is_64(d, i)) i++;
    }
    return -1;
}

uint32_t nic_map(const pci_dev_t *d, int bar, uint32_t bytes)
{
    uint32_t hi = 0, lo, v = 0;
    pci_set_d0(d, sleep_ms);
    pci_enable(d, 1);
    if (bar < 0) return 0;
    lo = pci_bar_mem64(d, bar, &hi);
    if (!hi) return lo;
    if (!highfb_map_io(hi, lo, bytes, &v)) {
        klog(KLOG_WARN, "NIC: %4x:%4x has its registers above 4 GB and they could not be mapped",
             (uint32_t)d->vendor, (uint32_t)d->device);
        return 0;
    }
    return v;
}

void *nic_dma(uint32_t bytes)
{
    uint32_t n = (bytes + 4095u) / 4096u;
    void *p = pmm_alloc_contig(n);
    if (p) memset(p, 0, n * 4096u);
    return p;
}

void nic_us(uint32_t us)
{
    /* a write to port 80h goes out to the slow bus and takes about 1 us */
    while (us--) io_wait();
}

int nic_mac_ok(const uint8_t m[6])
{
    if (m[0] & 1) return 0;                     /* multicast, and FF:FF:... */
    return (m[0] | m[1] | m[2] | m[3] | m[4] | m[5]) != 0;
}

/* the capability `id` after `after` (0: the first one), or 0 */
uint8_t nic_cap(const pci_dev_t *d, uint8_t id, uint8_t after)
{
    uint8_t p;
    if (!(pci_cfg_read16(d->bus, d->dev, d->fn, 0x06) & 0x10u)) return 0;
    if (after) p = (uint8_t)(pci_cfg_read16(d->bus, d->dev, d->fn, after) >> 8);
    else       p = (uint8_t)pci_cfg_read16(d->bus, d->dev, d->fn, 0x34);
    for (int guard = 48; (p &= 0xFCu) && guard; guard--) {
        uint16_t h = pci_cfg_read16(d->bus, d->dev, d->fn, p);
        if ((h & 0xFFu) == id) return p;
        p = (uint8_t)(h >> 8);
    }
    return 0;
}

void nic_no_aspm(const pci_dev_t *d)
{
    uint8_t c = nic_cap(d, 0x10, 0);
    uint16_t v;
    if (!c) return;                             /* not PCI Express */
    v = pci_cfg_read16(d->bus, d->dev, d->fn, (uint8_t)(c + 0x10));
    /* bits 0-1: L0s and L1; bit 8: the clock may stop */
    if (v & 0x0103u)
        pci_cfg_write16(d->bus, d->dev, d->fn, (uint8_t)(c + 0x10), (uint16_t)(v & ~0x0103u));
}

#define BMCR_PDOWN    0x0800
#define BMCR_ISOLATE  0x0400
#define BMCR_ANEN     0x1000
#define BMCR_ANSTART  0x0200
#define BMSR_EXT      0x0100        /* it has gigabit registers */
#define ADV_10_100    0x01E0        /* 10 and 100 Mb/s, half and full */
#define ADV_1000FD    0x0200

int nic_phy_wake(const nic_mii_t *m)
{
    int bmcr = m->rd(m->ctx, 0), bmsr = m->rd(m->ctx, 1), adv, gig, work = 0;

    if (bmcr < 0 || bmcr == 0xFFFF || bmsr <= 0 || bmsr == 0xFFFF) return 0;    /* nobody there */
    if (bmcr & (BMCR_PDOWN | BMCR_ISOLATE)) {
        bmcr &= ~(BMCR_PDOWN | BMCR_ISOLATE);
        m->wr(m->ctx, 0, bmcr);
        sleep_ms(10);
        work = 1;
    }
    adv = m->rd(m->ctx, 4);
    if (adv >= 0 && (adv & ADV_10_100) != ADV_10_100) {
        m->wr(m->ctx, 4, adv | ADV_10_100 | 1);
        work = 1;
    }
    if (bmsr & BMSR_EXT) {
        gig = m->rd(m->ctx, 9);
        if (gig >= 0 && !(gig & ADV_1000FD)) {
            m->wr(m->ctx, 9, gig | ADV_1000FD);
            work = 1;
        }
    }
    if (!(bmcr & BMCR_ANEN)) work = 1;
    if (work) m->wr(m->ctx, 0, (bmcr | BMCR_ANEN | BMCR_ANSTART) & ~(BMCR_PDOWN | BMCR_ISOLATE));
    return work;
}

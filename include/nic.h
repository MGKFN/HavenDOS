/* include/nic.h -- what the wired network drivers share (0.9.20.4).

   One driver file per family of chips. Each looks at a PCI device, brings
   it up when it is one of its own, and hands an ops table to net/netdev.c
   through nic_found_t. Nothing outside net/netdev.c sees which driver a
   frame goes through. docs/ETHERNET.md lists the chips. */
#ifndef NIC_H
#define NIC_H
#include "types.h"
#include "pci.h"
#include "netdev.h"

typedef struct {
    const netdev_ops_t *ops;
    uint8_t kind;               /* NET_BUS_* */
    int     unit;
} nic_found_t;

enum { NIC_NOT_MINE = 0, NIC_OK = 1, NIC_FAILED = -1 };

int intel_probe     (const pci_dev_t *d, nic_found_t *f);   /* drivers/e1000.c     */
int realtek_probe   (const pci_dev_t *d, nic_found_t *f);   /* drivers/rtl8169.c   */
int rtl8139_probe   (const pci_dev_t *d, nic_found_t *f);   /* drivers/rtl8139.c   */
int vmxnet3_probe   (const pci_dev_t *d, nic_found_t *f);   /* drivers/vmxnet3.c   */
int virtio_net_probe(const pci_dev_t *d, nic_found_t *f);   /* drivers/virtionet.c */
int pcnet_probe     (const pci_dev_t *d, nic_found_t *f);   /* drivers/pcnet.c     */

/* ── drivers/nic.c ─────────────────────────────────────────────────── */

#define NIC_BUF     2048        /* one frame's buffer */
#define NIC_MAX_TX  1514        /* the longest frame without its CRC */
#define NIC_MIN_TX  60          /* the shortest: a card may not pad */

/* Wakes the device, lets it reach memory, and maps memory BAR `bar`,
   above 4 GB too. 0 when it cannot. */
uint32_t nic_map(const pci_dev_t *d, int bar, uint32_t bytes);
int      nic_first_mem_bar(const pci_dev_t *d);

/* Page-aligned zeroed memory below 4 GB a card can use, 0 when there is
   none. Kept for good: a card found once stays. */
void    *nic_dma(uint32_t bytes);

void     nic_us(uint32_t us);   /* a short wait, never less than asked */

/* PCI Express power saving of the link (ASPM) off for this card: several
   Intel and Realtek chips hang or lose frames with it on. */
void     nic_no_aspm(const pci_dev_t *d);
uint8_t  nic_cap(const pci_dev_t *d, uint8_t id, uint8_t after);

int      nic_mac_ok(const uint8_t mac[6]);

/* Another system can leave the cable side asleep, or offering only a low
   speed to save power. This wakes it, and makes it offer everything it
   can. A PHY that is as it should be is left alone, since touching it
   costs the link for seconds. Returns 1 when it had to. */
typedef struct {
    int  (*rd)(void *ctx, int reg);             /* -1 when it fails */
    void (*wr)(void *ctx, int reg, int val);
    void *ctx;
} nic_mii_t;
int      nic_phy_wake(const nic_mii_t *m);

/* so the compiler keeps the order in which a card sees memory change;
   x86 itself keeps the order of writes */
#define nic_barrier() __asm__ volatile("" ::: "memory")

#endif

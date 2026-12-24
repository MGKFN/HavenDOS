/* ════════════════════════════════════════════════════════════════════
   net/netdev.c -- the one place that knows a NIC is on a bus.

   include/netdev.h carries the argument for why this file exists: three
   switches on one `static int nic_type` in net/net.c, plus a probe
   order decided in a fourth place, found by applying 0.8.6's own
   closing instruction to net/.

   What is here: the table, the dispatch, the per-NIC refusal, the bus
   word, the registration order, the active-NIC preference and the
   cached MAC. Nothing above a frame: no Ethernet header, no IP, no ARP.

   This file is compiled natively by tests/test_netdev.c, which is why
   the PCI probes are the only part that touches hardware and they sit
   behind NET_NO_HW.
   ════════════════════════════════════════════════════════════════════ */

#include "netdev.h"
#include "string.h"

/* ── NOT g_dev AND NOT g_ndev, and this is not style, v0.8.7 ──────────
 *
 * usb/core.c has a `static usb_dev_t g_dev[]` and a `static int g_ndev`
 * of its own. In the kernel they are separate translation units and
 * there is no problem. In a suite that INCLUDES both -- which
 * tests/test_usbnet.c does, because the Apple Ethernet driver's job is
 * three requests through the REAL core against a simulated phone --
 * something much worse than a clash happens.
 *
 * The array clashes loudly: two incompatible types, a hard error.
 *
 * THE COUNTER DOES NOT. `static int g_ndev;` with no initialiser is a
 * TENTATIVE definition, and C permits any number of tentative
 * definitions of the same object with the same type in one translation
 * unit -- so the two MERGE INTO ONE VARIABLE, silently, with no
 * warning at any level. usb_enumerate() then set it to the number of
 * USB devices and netdev_count() read it as the number of NICs, so the
 * NIC layer dispatched through a table slot whose ops pointer was
 * null.
 *
 * It was found by a segmentation fault and it took a sanitiser to
 * place. A build that merges two modules' private state without a
 * diagnostic is not something to leave resting on both files happening
 * to choose different names, so tools/check_statics.py now refuses it.
 */
static netdev_t g_nic[NETDEV_MAX];
static int      g_nnic;
static int      g_active = -1;

/* Was the active NIC chosen by a person, or by the preference? A manual
   choice survives a NIC being added; it does not survive that NIC being
   unplugged, because then there is nothing to honour. */
static int      g_pinned;

/* ════════════════════════════════════════════════════════════════════
   The table
   ════════════════════════════════════════════════════════════════════ */

void netdev_reset(void)
{
    memset(g_nic, 0, sizeof g_nic);
    g_nnic   = 0;
    g_active = -1;
    g_pinned = 0;
}

int netdev_register(const netdev_ops_t *ops, uint8_t kind, int unit)
{
    int i;

    if (!ops)                  return -1;
    if (!ops->send && !ops->recv) return -1;   /* neither way: not a NIC */
    if (!ops->name)            return -1;      /* the bus word lives here */
    if (g_nnic >= NETDEV_MAX)  return -1;

    i = g_nnic;
    g_nic[i].ops  = ops;
    g_nic[i].kind = kind;
    g_nic[i].unit = unit;

    /* ONCE, here. See the header: on a USB NIC this is a control
       transfer and net/arp.c asks twice per reply. A NIC that cannot
       answer leaves the address zero, which is what net_get_mac()
       returned for an unknown nic_type and is at least the same lie in
       one place instead of three. */
    memset(g_nic[i].mac, 0, 6);
    if (ops->get_mac) ops->get_mac(unit, g_nic[i].mac);

    g_nnic++;

    /* A NIC arriving does not take the network off a NIC a person
       chose. It does fill an empty choice, so the first NIC registered
       on a machine with no others is active without anybody asking. */
    if (!g_pinned) g_active = netdev_preferred();
    return i;
}

int netdev_unregister(int i)
{
    int k;
    if (i < 0 || i >= g_nnic) return -1;

    for (k = i; k < g_nnic - 1; k++) g_nic[k] = g_nic[k + 1];
    memset(&g_nic[g_nnic - 1], 0, sizeof g_nic[0]);
    g_nnic--;

    /* The pin is an INDEX and the indices just moved. Honouring it
       after a compaction is how a person who chose NIC 1 ends up
       sending through NIC 2 without being told. */
    if (g_pinned) {
        if (g_active == i)     g_pinned = 0;       /* theirs is gone */
        else if (g_active > i) g_active--;         /* theirs moved down */
    }
    if (!g_pinned) g_active = netdev_preferred();
    else if (g_active >= g_nnic) { g_pinned = 0; g_active = netdev_preferred(); }
    return 0;
}

int             netdev_count(void) { return g_nnic; }
const netdev_t *netdev_dev(int i)
{
    return (i >= 0 && i < g_nnic) ? &g_nic[i] : 0;
}
uint8_t netdev_kind(int i)
{
    return (i >= 0 && i < g_nnic) ? g_nic[i].kind : (uint8_t)NET_BUS_NONE;
}
int netdev_unit(int i)
{
    return (i >= 0 && i < g_nnic) ? g_nic[i].unit : -1;
}

const char *netdev_bus_name(int i)
{
    if (i < 0 || i >= g_nnic) return "none";
    return g_nic[i].ops->name;
}

/* ════════════════════════════════════════════════════════════════════
   Dispatch
   ════════════════════════════════════════════════════════════════════ */

/* v0.9.20.2: a background job is scanning or joining with this card
   (include/bgjob.h). Its driver waits on the card's own rings, so nobody
   else may touch them: a frame sent now is lost and none is handed out,
   which is what bad air does too, and TCP sends it again. The job itself
   is not held: it asks for an address over the card it just joined. */
extern int bg_lock_other(int l) __attribute__((weak));
#define BGL_WLAN 1                       /* include/bgjob.h */
int netdev_held(int i)
{
    return i >= 0 && i < g_nnic && g_nic[i].kind == NET_BUS_WIFI && bg_lock_other && bg_lock_other(BGL_WLAN);
}

int netdev_send(int i, const void *data, uint16_t len)
{
    if (i < 0 || i >= g_nnic || !data) return -1;
    if (!g_nic[i].ops->send)           return -1;   /* receive-only */
    if (len == 0)                      return -1;
    if (netdev_held(i))                return len;  /* lost on the air */
    return g_nic[i].ops->send(g_nic[i].unit, data, len);
}

uint16_t netdev_recv(int i, void *buf, uint16_t maxlen)
{
    if (i < 0 || i >= g_nnic || !buf || maxlen == 0) return 0;
    if (netdev_held(i))                              return 0;
    if (!g_nic[i].ops->recv)                         return 0;
    return g_nic[i].ops->recv(g_nic[i].unit, buf, maxlen);
}

void netdev_mac(int i, uint8_t mac[6])
{
    int k;
    if (!mac) return;
    if (i < 0 || i >= g_nnic) { for (k = 0; k < 6; k++) mac[k] = 0; return; }
    for (k = 0; k < 6; k++) mac[k] = g_nic[i].mac[k];
}

/* A NIC that cannot report link state is up. See the header: every NIC
   in this tree before 0.8.7 was treated that way and taking the network
   off them to be tidy would be a regression dressed as rigour. */
int netdev_link_up(int i)
{
    if (i < 0 || i >= g_nnic)   return 0;
    if (!g_nic[i].ops->link_up) return 1;
    return g_nic[i].ops->link_up(g_nic[i].unit) ? 1 : 0;
}

/* ════════════════════════════════════════════════════════════════════
   Which NIC the stack uses
   ════════════════════════════════════════════════════════════════════ */

int netdev_preferred(void)
{
    static const uint8_t pref[] = {
        NET_BUS_E1000, NET_BUS_RTL8139, NET_BUS_PCI, NET_BUS_USBNET, NET_BUS_WIFI
    };
    unsigned p;
    int i, any = -1;
    /* v0.9.20.4: the best one with a cable in it; without any cable, the
       best one. A desktop with an empty socket and a phone on USB used to
       wait on the socket for ever, since no card could tell. */
    for (p = 0; p < sizeof pref / sizeof pref[0]; p++)
        for (i = 0; i < g_nnic; i++) {
            if (g_nic[i].kind != pref[p]) continue;
            if (netdev_link_up(i)) return i;
            if (any < 0) any = i;
        }
    if (any >= 0) return any;
    /* A kind not in the list is still a NIC. Falling through to the
       first registered one means a driver added without touching this
       array works, rather than working on every machine except the one
       where it is the only NIC. */
    return g_nnic > 0 ? 0 : -1;
}

int netdev_active(void)
{
    if (g_active < 0 || g_active >= g_nnic) return netdev_preferred();
    return g_active;
}

int netdev_set_active(int i)
{
    if (i < 0 || i >= g_nnic) return -1;
    g_active = i;
    g_pinned = 1;
    return 0;
}

/* v0.9.16: back to the preferred NIC -- a NIC that was chosen and has
   since gone down (Wi-Fi disconnected) should not keep the network */
void netdev_unpin(void)
{
    g_pinned = 0;
    g_active = netdev_preferred();
}

/* v0.9.20.4: the card in use has lost its cable, or never had one, and
   another has one: move over. Says whether it moved. A card a person chose
   is kept, and so is one that works: a better card getting its cable is no
   reason to break what is going on over this one. */
int netdev_reconsider(void)
{
    int a = netdev_active(), p;
    if (g_pinned || g_nnic < 2 || netdev_link_up(a)) return 0;
    p = netdev_preferred();
    if (p < 0 || p == a || !netdev_link_up(p)) return 0;
    g_active = p;
    return 1;
}

/* ════════════════════════════════════════════════════════════════════
   The back-ends
   ════════════════════════════════════════════════════════════════════

   One ops table per NIC kind, with the bus word in it. NET_NO_HW is
   defined by the suites, which link this file for the table, the
   dispatch and the words and have no drivers to call.
   ════════════════════════════════════════════════════════════════════ */

/* The USB side is NOT behind NET_NO_HW: a USB NIC registers through the
   ops table its own driver supplies, so there is nothing to call here
   and nothing for a suite to stub. usb/ethernet.c owns that table. */
int netdev_register_usb(const netdev_ops_t *ops, int unit)
{
    return netdev_register(ops, NET_BUS_USBNET, unit);
}

#ifndef NET_NO_HW

#include "nic.h"
#include "klog.h"

/* v0.9.20.4: every network device in the machine is shown to every driver
   (include/nic.h), and the first that knows it keeps it. Each driver brings
   its own ops table, named after the chip it found.

   Registration order is the order on the bus, and that is identity: it is
   what `net nic` prints and what `net nic <n>` takes. The preference above
   is a separate question with a separate function, which is the thing the
   block layer had to be taught twice.

   At most NETDEV_WIRED of them, so a server full of sockets leaves room
   for the USB adapter and the Wi-Fi. */
#define NETDEV_WIRED (NETDEV_MAX - 3)

int netdev_scan(void)
{
    static int (*const probe[])(const pci_dev_t *, nic_found_t *) = {
        intel_probe, realtek_probe, rtl8139_probe, vmxnet3_probe, virtio_net_probe, pcnet_probe
    };
    int wired = 0;

    for (int i = 0; i < pci_count(); i++) {
        const pci_dev_t *d = pci_get(i);
        int r = NIC_NOT_MINE;

        if (!d || d->class != PCI_CLASS_NETWORK) continue;
        for (unsigned k = 0; k < sizeof probe / sizeof probe[0] && r == NIC_NOT_MINE && wired < NETDEV_WIRED; k++) {
            nic_found_t f = { 0, 0, 0 };
            r = probe[k](d, &f);
            if (r == NIC_OK && netdev_register(f.ops, f.kind, f.unit) >= 0) {
                const uint8_t *m = g_nic[g_nnic - 1].mac;
                wired++;
                klog(KLOG_OK, "NIC: %s (%4x:%4x), %2x:%2x:%2x:%2x:%2x:%2x, link %s", f.ops->name,
                     (uint32_t)d->vendor, (uint32_t)d->device, (uint32_t)m[0], (uint32_t)m[1],
                     (uint32_t)m[2], (uint32_t)m[3], (uint32_t)m[4], (uint32_t)m[5],
                     netdev_link_up(g_nnic - 1) ? "up" : "down");
            }
        }
        /* 02/00 is Ethernet; Wi-Fi is 02/80 and has its own drivers */
        if (r == NIC_NOT_MINE && d->subclass == 0x00)
            klog(KLOG_WARN, wired < NETDEV_WIRED ? "NIC: no driver for the network card %4x:%4x"
                                                 : "NIC: %4x:%4x left alone, enough cards already",
                 (uint32_t)d->vendor, (uint32_t)d->device);
    }
    return g_nnic;
}

#else  /* NET_NO_HW */

int netdev_scan(void) { return g_nnic; }

#endif /* NET_NO_HW */

/* usb/cdcnet.c -- network adapters on USB that follow a standard (0.9.20.4).

   Three ways of putting Ethernet frames on two bulk pipes:

     CDC-ECM   one transfer, one frame. What Realtek's RTL8152, 8153 and
               8156 adapters offer in their second configuration (their
               first is Realtek's own), and many small ones.
     CDC-NCM   several frames in one block with a table. Newer adapters
               and phones.
     RNDIS     Microsoft's, with a conversation on the control pipe first.
               Android phones sharing their connection.

   A device can offer more than one; the simplest is taken. iPhones have
   their own driver, usb/ethernet.c, which also owns usbnet_probe() and its
   companions and calls the ones here.

   An adapter needs an xHCI (USB 3) controller: the driver for the older
   UHCI cannot look whether something arrived without waiting for it. */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/usb.h"
#include "../include/netdev.h"
#include "../include/klog.h"
#include "../include/pit.h"

#define CDC_RX_BUF   2048       /* what the xHCI driver reads at once at most */
#define CDC_TX_BUF   2048
#define CDC_CTL_BUF  1024
#define CDC_CFG_BUF  512
#define CDC_MAX      2

enum { ECM = 1, NCM, RNDIS };

typedef struct {
    int      used, dev, kind;
    uint8_t  comm_if, data_if, data_alt, imac, cfg;
    uint8_t  ep_in, ep_out, ep_note;
    uint16_t mps_in, mps_out, mps_note;
    uint8_t  mac[6];
    int      link;
    /* NCM: how the device wants its blocks */
    uint16_t divisor, remainder, align, seq;
    uint32_t reqid;             /* RNDIS */
    /* a received transfer that still has frames in it */
    uint8_t  rx[CDC_RX_BUF];
    uint32_t rx_len, rx_at, rx_ndp;
    uint32_t in, out, bad, refused;
} cdc_t;

static cdc_t   g_cdc[CDC_MAX];
static uint8_t g_cdc_tx[CDC_TX_BUF];
static uint8_t g_cdc_ctl[CDC_CTL_BUF];
static uint8_t g_cdc_cfg[CDC_CFG_BUF];

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t rd32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void wr32(uint8_t *p, uint32_t v) { wr16(p, v); wr16(p + 2, v >> 16); }

/* class requests to the control interface */
static int ask(const usb_dev_t *d, uint8_t ifn, uint8_t req, uint16_t val, void *buf, uint16_t len)
{ return usb_control(d, USB_DIR_IN | USB_TYPE_CLASS | USB_RECIP_INTERFACE, req, val, ifn, buf, len); }
static int tell(const usb_dev_t *d, uint8_t ifn, uint8_t req, uint16_t val, void *buf, uint16_t len)
{ return usb_control(d, USB_DIR_OUT | USB_TYPE_CLASS | USB_RECIP_INTERFACE, req, val, ifn, buf, len); }

/* ── finding one ─────────────────────────────────────────────────────── */

static int kind_of(uint8_t c, uint8_t s, uint8_t p)
{
    if (c == 0x02 && s == 0x06) return ECM;
    if (c == 0x02 && s == 0x0D) return NCM;
    if (c == 0x02 && s == 0x02 && p == 0xFF) return RNDIS;
    if (c == 0xE0 && s == 0x01 && p == 0x03) return RNDIS;     /* Android */
    if (c == 0xEF && s == 0x04 && p == 0x01) return RNDIS;
    return 0;
}

/* Reads one configuration descriptor and fills `best` when it holds an
   adapter simpler than what `best` has. */
static void look(const uint8_t *b, uint32_t len, uint8_t cfg, cdc_t *best)
{
    for (uint32_t i = 0; i + 2 <= len && b[i] >= 2 && i + b[i] <= len; i += b[i]) {
        cdc_t c;
        uint32_t j;
        int cur = -1, alt = 0, bulk = 0, have = 0;

        if (b[i + 1] != USB_DESC_INTERFACE || b[i] < 9) continue;
        memset(&c, 0, sizeof c);
        c.kind = kind_of(b[i + 5], b[i + 6], b[i + 7]);
        if (!c.kind || (best->kind && best->kind <= c.kind)) continue;
        c.cfg = cfg;
        c.comm_if = b[i + 2];
        c.data_if = (uint8_t)(c.comm_if + 1);
        /* its functional descriptors, up to the next interface */
        for (j = i + b[i]; j + 2 <= len && b[j] >= 2 && j + b[j] <= len && b[j + 1] != USB_DESC_INTERFACE; j += b[j]) {
            if (b[j + 1] != 0x24 || b[j] < 5) continue;
            if (b[j + 2] == 0x06) c.data_if = b[j + 4];         /* union */
            if (b[j + 2] == 0x0F) c.imac = b[j + 3];            /* Ethernet */
        }
        /* the setting of the data interface that has the two pipes */
        for (j = 0; j + 2 <= len && b[j] >= 2 && j + b[j] <= len && !have; j += b[j]) {
            if (b[j + 1] == USB_DESC_INTERFACE && b[j] >= 9) { cur = b[j + 2]; alt = b[j + 3]; bulk = 0; }
            if (b[j + 1] == USB_DESC_ENDPOINT && b[j] >= 7 && cur == c.data_if && (b[j + 3] & 3) == USB_EP_BULK && ++bulk == 2) {
                c.data_alt = (uint8_t)alt;
                have = 1;
            }
        }
        if (have && (c.kind == RNDIS || c.imac)) *best = c;
    }
}

static int survey(const usb_dev_t *d, cdc_t *best)
{
    best->kind = 0;
    for (int i = 0; i < d->nconfigs; i++) {
        int r = usb_control(d, USB_DIR_IN, USB_REQ_GET_DESCRIPTOR, (uint16_t)(USB_DESC_CONFIG << 8 | i), 0, g_cdc_cfg, 9);
        uint32_t len;
        if (r < 9) continue;
        len = rd16(g_cdc_cfg + 2);
        if (len > sizeof g_cdc_cfg) len = sizeof g_cdc_cfg;
        r = usb_control(d, USB_DIR_IN, USB_REQ_GET_DESCRIPTOR, (uint16_t)(USB_DESC_CONFIG << 8 | i), 0, g_cdc_cfg, (uint16_t)len);
        if (r > 9) look(g_cdc_cfg, (uint32_t)r, (uint8_t)i, best);
    }
    return best->kind;
}

/* ECM and NCM: the address is a string of twelve hex digits */
static int mac_from_string(const usb_dev_t *d, cdc_t *n)
{
    int r = usb_control(d, USB_DIR_IN, USB_REQ_GET_DESCRIPTOR, (uint16_t)(USB_DESC_STRING << 8 | n->imac), 0x0409, g_cdc_ctl, 64);
    if (r < 26 || g_cdc_ctl[0] < 26) return 0;
    memset(n->mac, 0, 6);
    for (int i = 0; i < 12; i++) {
        uint8_t c = g_cdc_ctl[2 + i * 2], v;
        if (c >= '0' && c <= '9')      v = (uint8_t)(c - '0');
        else if (c >= 'A' && c <= 'F') v = (uint8_t)(c - 'A' + 10);
        else if (c >= 'a' && c <= 'f') v = (uint8_t)(c - 'a' + 10);
        else return 0;
        n->mac[i / 2] = (uint8_t)(n->mac[i / 2] << 4 | v);
    }
    return 1;
}

/* ── RNDIS's conversation ────────────────────────────────────────────── */

#define R_INIT   0x02u
#define R_QUERY  0x04u
#define R_SET    0x05u
#define R_NEWS   0x07u
#define R_ALIVE  0x08u
#define R_DONE   0x80000000u

static void rndis_news(const usb_dev_t *d, cdc_t *n, uint32_t got)
{
    uint32_t t = rd32(g_cdc_ctl);
    if (t == R_NEWS && got >= 12) {
        uint32_t s = rd32(g_cdc_ctl + 8);
        if (s == 0x4001000Bu) n->link = 1;
        if (s == 0x4001000Cu) n->link = 0;
    } else if (t == R_ALIVE && got >= 12) {
        wr32(g_cdc_ctl, R_ALIVE | R_DONE); wr32(g_cdc_ctl + 4, 16); wr32(g_cdc_ctl + 12, 0);
        tell(d, n->comm_if, 0x00, 0, g_cdc_ctl, 16);
    }
}

/* Sends the message in g_cdc_ctl and leaves the answer there. */
static int rndis_say(const usb_dev_t *d, cdc_t *n, uint32_t type, uint32_t len)
{
    uint32_t id = ++n->reqid;
    wr32(g_cdc_ctl, type); wr32(g_cdc_ctl + 4, len); wr32(g_cdc_ctl + 8, id);
    if (tell(d, n->comm_if, 0x00, 0, g_cdc_ctl, (uint16_t)len) < 0) return 0;
    for (int i = 0; i < 25; i++) {
        int r;
        uint8_t note[16];
        /* some want their "there is an answer" collected first */
        if (n->ep_note) usb_intr_poll(d, n->ep_note, 1, note, 8, n->mps_note);
        sleep_ms(i < 5 ? 5 : 40);
        r = ask(d, n->comm_if, 0x01, 0, g_cdc_ctl, CDC_CTL_BUF);
        if (r < 12) continue;
        if (rd32(g_cdc_ctl) == (type | R_DONE) && rd32(g_cdc_ctl + 8) == id)
            return r >= 16 && rd32(g_cdc_ctl + 12) == 0 ? r : 0;
        rndis_news(d, n, (uint32_t)r);
    }
    return 0;
}

static int rndis_start(const usb_dev_t *d, cdc_t *n)
{
    int r;
    uint32_t at, len;

    memset(g_cdc_ctl, 0, 24);
    wr32(g_cdc_ctl + 12, 1);                            /* version 1.0 */
    wr32(g_cdc_ctl + 20, CDC_RX_BUF);                   /* the most it may send at once */
    if (!rndis_say(d, n, R_INIT, 24)) return 0;

    memset(g_cdc_ctl, 0, 76);                           /* room for the answer: some look at it */
    wr32(g_cdc_ctl + 12, 0x01010101u);                  /* the address */
    wr32(g_cdc_ctl + 16, 48); wr32(g_cdc_ctl + 20, 20);
    r = rndis_say(d, n, R_QUERY, 76);
    if (r < 24) return 0;
    len = rd32(g_cdc_ctl + 16); at = rd32(g_cdc_ctl + 20);
    if (len < 6 || at > CDC_CTL_BUF - 14u || at + 8 + 6 > (uint32_t)r) return 0;
    memcpy(n->mac, g_cdc_ctl + 8 + at, 6);

    memset(g_cdc_ctl, 0, 32);
    wr32(g_cdc_ctl + 12, 0x0001010Eu);                  /* which frames: ours, and broadcasts */
    wr32(g_cdc_ctl + 16, 4); wr32(g_cdc_ctl + 20, 20);
    wr32(g_cdc_ctl + 28, 0x0Du);
    return rndis_say(d, n, R_SET, 32) != 0;
}

/* ── NCM's ───────────────────────────────────────────────────────────── */

static int ncm_start(const usb_dev_t *d, cdc_t *n)
{
    int r = ask(d, n->comm_if, 0x80, 0, g_cdc_ctl, 28);
    if (r < 28) return 0;
    n->divisor = rd16(g_cdc_ctl + 20); n->remainder = rd16(g_cdc_ctl + 22); n->align = rd16(g_cdc_ctl + 24);
    if (n->align < 4 || n->align > 256 || (n->align & (n->align - 1))) n->align = 4;
    if (n->divisor < 1 || n->divisor > 256) n->divisor = 4;
    if (n->remainder >= n->divisor) n->remainder = 0;
    if (rd16(g_cdc_ctl + 2) & 2) tell(d, n->comm_if, 0x84, 0, 0, 0);    /* the 16-bit tables */
    if (rd32(g_cdc_ctl + 4) > CDC_RX_BUF) {
        /* 2048 is the least the standard lets it accept */
        wr32(g_cdc_ctl, CDC_RX_BUF); wr32(g_cdc_ctl + 4, 0);
        if (tell(d, n->comm_if, 0x86, 0, g_cdc_ctl, 4) < 0) {
            klog(KLOG_WARN, "usbnet: the adapter only sends blocks larger than %u bytes", (uint32_t)CDC_RX_BUF);
            return 0;
        }
    }
    return 1;
}

/* ── frames ──────────────────────────────────────────────────────────── */

/* Wraps a frame in g_cdc_tx; the length to send, or 0. */
static uint32_t wrap(cdc_t *n, const void *data, uint16_t len)
{
    uint32_t at = 0, total;

    if (n->kind == RNDIS) {
        at = 44;
        memset(g_cdc_tx, 0, at);
        wr32(g_cdc_tx, 1); wr32(g_cdc_tx + 4, at + len);
        wr32(g_cdc_tx + 8, 36); wr32(g_cdc_tx + 12, len);
    } else if (n->kind == NCM) {
        uint32_t ndp = (12u + n->align - 1) & ~(uint32_t)(n->align - 1);
        at = ndp + 16;
        while (at % n->divisor != n->remainder) at++;
        if (at + len + 1 > sizeof g_cdc_tx) return 0;
        memset(g_cdc_tx, 0, at);
        memcpy(g_cdc_tx, "NCMH", 4); wr16(g_cdc_tx + 4, 12); wr16(g_cdc_tx + 6, n->seq++);
        wr16(g_cdc_tx + 10, ndp);
        memcpy(g_cdc_tx + ndp, "NCM0", 4); wr16(g_cdc_tx + ndp + 4, 16);
        wr16(g_cdc_tx + ndp + 8, at); wr16(g_cdc_tx + ndp + 10, len);
    }
    if (at + len + 1 > sizeof g_cdc_tx) return 0;
    memcpy(g_cdc_tx + at, data, len);
    total = at + len;
    /* a transfer ends with a short packet; one byte more makes it short,
       and every kind has its own length to go by */
    if (n->mps_out && total % n->mps_out == 0) g_cdc_tx[total++] = 0;
    if (n->kind == NCM) wr16(g_cdc_tx + 8, total);
    return total;
}

/* The next frame in the transfer that is being taken apart, or 0. */
static const uint8_t *unwrap(cdc_t *n, uint32_t *len)
{
    const uint8_t *b = n->rx;
    uint32_t have = n->rx_len;

    if (!have) return 0;
    if (n->kind == ECM) {
        n->rx_len = 0;
        *len = have;
        return b;
    }
    if (n->kind == RNDIS) {
        uint32_t at = n->rx_at, mlen, off, dl;
        if (at + 44 > have || rd32(b + at) != 1) { n->rx_len = 0; return 0; }
        mlen = rd32(b + at + 4); off = rd32(b + at + 8); dl = rd32(b + at + 12);
        if (mlen < 44 || mlen > have - at || off > mlen - 8 || dl > mlen - 8 - off) { n->bad++; n->rx_len = 0; return 0; }
        n->rx_at = at + mlen;
        *len = dl;
        return b + at + 8 + off;
    }
    /* NCM: rx_ndp is the table, rx_at the entry in it */
    if (!n->rx_ndp) {
        if (have < 12 || memcmp(b, "NCMH", 4)) { n->bad++; n->rx_len = 0; return 0; }
        n->rx_ndp = rd16(b + 10); n->rx_at = 0;
    }
    for (int guard = 0; guard < 8; guard++) {
        uint32_t p = n->rx_ndp, e = p + 8 + n->rx_at * 4, off, dl;
        if (p < 12 || p + 16 > have || memcmp(b + p, "NCM", 3)) break;
        if (e + 4 <= p + rd16(b + p + 4) && e + 4 <= have) {
            off = rd16(b + e); dl = rd16(b + e + 2);
            if (off && dl) {
                n->rx_at++;
                if (off + dl > have) { n->bad++; break; }
                *len = dl;
                return b + off;
            }
        }
        n->rx_ndp = rd16(b + p + 6);                    /* another table? */
        n->rx_at = 0;
        if (n->rx_ndp <= p) break;
    }
    n->rx_len = 0;
    return 0;
}

static cdc_t *unit(int u) { return u >= 0 && u < CDC_MAX && g_cdc[u].used ? &g_cdc[u] : 0; }

static int c_send(int u, const void *data, uint16_t len)
{
    cdc_t *n = unit(u);
    const usb_dev_t *d = n ? usb_device(n->dev) : 0;
    uint32_t total;
    int r;

    if (!d || !d->valid || len > 1514) return -1;
    total = wrap(n, data, len);
    if (!total) return -1;
    r = usb_bulk(d, n->ep_out, 0, g_cdc_tx, (int)total, n->mps_out);
    if (r < 0) {
        if (n->refused++ < 3) klog(KLOG_WARN, "usbnet: the adapter did not take a frame (%d)", r);
        if (r == USB_ESTALL) usb_clear_halt(d, n->ep_out, 0);
        return -1;
    }
    n->out++;
    return 0;
}

static uint16_t c_recv(int u, void *buf, uint16_t max)
{
    cdc_t *n = unit(u);
    const usb_dev_t *d = n ? usb_device(n->dev) : 0;

    if (!d || !d->valid) return 0;
    for (int k = 0; k < 2; k++) {
        const uint8_t *f;
        uint32_t len = 0;
        int r;

        while ((f = unwrap(n, &len)) != 0) {
            if (len < 14) continue;
            if (len > max) len = max;
            memcpy(buf, f, len);
            n->in++;
            return (uint16_t)len;
        }
        r = usb_bulk_poll(d, n->ep_in, 1, n->rx, CDC_RX_BUF, n->mps_in);
        if (r == USB_ESTALL) usb_clear_halt(d, n->ep_in, 1);
        if (r <= 0) return 0;
        n->rx_len = (uint32_t)r; n->rx_at = n->rx_ndp = 0;
    }
    return 0;
}

static void c_mac(int u, uint8_t mac[6])
{
    cdc_t *n = unit(u);
    if (n) memcpy(mac, n->mac, 6);
}

/* Up until the adapter says otherwise: some never say anything. */
static int c_link(int u)
{
    cdc_t *n = unit(u);
    const usb_dev_t *d = n ? usb_device(n->dev) : 0;
    uint8_t note[16];
    int r;

    if (!d || !d->valid) return 0;
    if (!n->ep_note) return n->link;
    for (int k = 0; k < 4; k++) {
        r = usb_intr_poll(d, n->ep_note, 1, note, sizeof note, n->mps_note);
        if (r == USB_ESTALL) usb_clear_halt(d, n->ep_note, 1);
        if (r < 8) break;
        if (n->kind == RNDIS) {
            r = ask(d, n->comm_if, 0x01, 0, g_cdc_ctl, CDC_CTL_BUF);
            if (r >= 12) rndis_news(d, n, (uint32_t)r);
        } else if (note[0] == 0xA1 && note[1] == 0x00) {
            n->link = note[2] & 1;
        }
    }
    return n->link;
}

static const netdev_ops_t CDC_OPS = { "Ethernet over USB", c_send, c_recv, c_mac, c_link };

/* ── coming and going ────────────────────────────────────────────────── */

static int start(int dev, cdc_t *n)
{
    static const char *const names[] = { "", "ECM", "NCM", "RNDIS" };
    usb_dev_t *d = (usb_dev_t *)usb_device(dev);
    const usb_ep_t *in, *out, *note;
    const char *why = 0;
    int r;

    n->dev = dev;
    n->link = 1;
    klog(KLOG_INFO, "usbnet: %4x:%4x is a network adapter (%s, configuration %d)", (uint32_t)d->vendor,
         (uint32_t)d->product, names[n->kind], (uint32_t)n->cfg);
    r = usb_claim_interface(d, n->cfg, n->comm_if, 0);
    if (r < 0) { klog(KLOG_WARN, "usbnet: its control interface was refused (%d)", r); return 0; }
    note = usb_find_ep_if(d, n->comm_if, USB_EP_INTR, 1);
    if (note) { n->ep_note = note->addr; n->mps_note = note->mps; }

    /* both conversations belong before the pipes open */
    if (n->kind == NCM && !ncm_start(d, n)) why = "did not say how it wants its blocks";
    if (!why && n->kind != RNDIS && !mac_from_string(d, n)) why = "has no address";
    if (!why) {
        r = usb_claim_interface(d, n->cfg, n->data_if, n->data_alt);
        if (r < 0) why = "refused its data interface";
    }
    if (!why && n->kind == RNDIS && !rndis_start(d, n)) why = "did not answer the RNDIS questions";
    in  = usb_find_ep_if(d, n->data_if, USB_EP_BULK, 1);
    out = usb_find_ep_if(d, n->data_if, USB_EP_BULK, 0);
    if (!why && (!in || !out)) why = "has no pipes";
    if (why) { klog(KLOG_WARN, "usbnet: the adapter %s", why); return 0; }
    n->ep_in = in->addr; n->mps_in = in->mps;
    n->ep_out = out->addr; n->mps_out = out->mps;
    /* ours, and broadcasts. Many refuse the question and do it anyway. */
    if (n->kind != RNDIS) tell(d, n->comm_if, 0x43, 0x000C, 0, 0);
    return 1;
}

int cdcnet_probe(void)
{
    static uint32_t said;                               /* the plug-in the UHCI line was about */
    int found = 0;

    for (int i = 0; i < usb_device_count(); i++) {
        const usb_dev_t *d = usb_device(i);
        int k, slot = -1;

        if (!d || !d->valid || d->vendor == 0x05AC || d->dev_class == 0x09) continue;
        for (k = 0; k < CDC_MAX; k++) {
            if (g_cdc[k].used && g_cdc[k].dev == i) break;
            if (!g_cdc[k].used && slot < 0) slot = k;
        }
        if (k < CDC_MAX || slot < 0) continue;
        if (!survey(d, &g_cdc[slot])) continue;
        if (usb_hc(d->hc) && (usb_hc(d->hc)->kind == USB_HC_UHCI || usb_hc(d->hc)->kind == USB_HC_OHCI)) {
            if (said != d->gen + 1) klog(KLOG_WARN, "usbnet: %4x:%4x is a network adapter, and those need a USB 2 or USB 3 port here",
                                         (uint32_t)d->vendor, (uint32_t)d->product);
            said = d->gen + 1;
            memset(&g_cdc[slot], 0, sizeof g_cdc[slot]);
            continue;
        }
        g_cdc[slot].used = start(i, &g_cdc[slot]);
        if (g_cdc[slot].used && netdev_register_usb(&CDC_OPS, slot) >= 0) { found++; continue; }
        memset(&g_cdc[slot], 0, sizeof g_cdc[slot]);
    }
    return found;
}

/* usbnet_release() has taken every USB card out of the NIC table already */
void cdcnet_release(void) { memset(g_cdc, 0, sizeof g_cdc); }

int cdcnet_count(void)
{
    int c = 0;
    for (int k = 0; k < CDC_MAX; k++) c += g_cdc[k].used != 0;
    return c;
}

int cdcnet_uses_any(uint32_t mask)
{
    for (int k = 0; k < CDC_MAX; k++)
        if (g_cdc[k].used && g_cdc[k].dev < 32 && ((mask >> g_cdc[k].dev) & 1u)) return 1;
    return 0;
}

int cdcnet_dump(void)
{
    int shown = 0;
    for (int k = 0; k < CDC_MAX; k++) {
        const cdc_t *n = &g_cdc[k];
        const usb_dev_t *d = n->used ? usb_device(n->dev) : 0;
        if (!d) continue;
        shown++;
        klog(KLOG_INFO, "usb net %d  %4x:%4x  %s, link %s", (uint32_t)k, (uint32_t)d->vendor, (uint32_t)d->product,
             n->kind == ECM ? "ECM" : n->kind == NCM ? "NCM" : "RNDIS", n->link ? "up" : "down");
        klog(KLOG_INFO, "      mac %2x:%2x:%2x:%2x:%2x:%2x  received %u, sent %u, damaged %u, refused %u",
             (uint32_t)n->mac[0], (uint32_t)n->mac[1], (uint32_t)n->mac[2], (uint32_t)n->mac[3], (uint32_t)n->mac[4],
             (uint32_t)n->mac[5], n->in, n->out, n->bad, n->refused);
    }
    return shown;
}

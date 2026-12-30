/*
 * usb/ohci_hc.c -- OHCI, the other USB 1.1 controller, behind the core's
 * host-controller interface (include/usb.h). v0.9.21.9.
 *
 * On a PC of 2002 to 2012 with an AMD, NVIDIA, SiS or VIA chipset the USB
 * sockets belong to an EHCI and one or more of these: the EHCI takes what
 * is fast, and hands a mouse or a keyboard over to the OHCI beside it
 * (usb/ehci_hc.c, e_give_away()). Intel boards have UHCIs in that place
 * (drivers/uhci.c), or a hub.
 *
 * Unlike a UHCI it is given ENDPOINTS, not packets. An endpoint descriptor
 * (ED) says who and how; a list of transfer descriptors (TD) hangs from it,
 * and the controller cuts them into packets and keeps the data toggle. An
 * ED's list is empty when its head is its tail, so work is added by filling
 * in the TD the tail points at and then moving the tail: the one write the
 * controller has to see, and it comes last.
 *
 *   control list   one ED, used again for each transfer
 *   bulk list      one ED like it, and those of polled bulk endpoints
 *   periodic       32 list heads, one per millisecond, into a tree of EDs
 *                  that are skipped, as in usb/ehci_hc.c
 *
 * An ED the controller may be reading is changed only after it was marked
 * "skip" and a new frame has begun.
 *
 * Not here: isochronous transfers and interrupts; everything is polled.
 *
 * Written from the OpenHCI specification 1.0a; register layout and start-up
 * order were compared with Linux.
 */

#include "../include/types.h"
#include "../include/string.h"
#include "../include/usb.h"
#include "../include/pci.h"
#include "../include/klog.h"
#include "../include/mmio.h"

extern void     sleep_ms(uint32_t ms);
extern uint32_t get_ticks(void);
extern uint32_t kpoll_clock_us(void) __attribute__((weak));      /* kernel/pit.c */

#define R_REVISION   0x00
#define R_CONTROL    0x04
#define R_CMD        0x08
#define R_INTSTAT    0x0C
#define R_INTENA     0x10
#define R_INTDIS     0x14
#define R_HCCA       0x18
#define R_CTLHEAD    0x20
#define R_CTLCUR     0x24
#define R_BULKHEAD   0x28
#define R_BULKCUR    0x2C
#define R_FMINTERVAL 0x34
#define R_FMNUMBER   0x3C
#define R_PERSTART   0x40
#define R_RHA        0x48
#define R_RHB        0x4C
#define R_RHSTATUS   0x50
#define R_PORT(p)    (0x54u + 4u * (uint32_t)(p))

#define CTL_CBSR     3u                 /* 4 control EDs to 1 bulk ED     */
#define CTL_PLE      (1u << 2)
#define CTL_CLE      (1u << 4)
#define CTL_BLE      (1u << 5)
#define CTL_OPER     (2u << 6)
#define CTL_IR       (1u << 8)          /* the BIOS has it                */
#define CTL_RWC      (1u << 9)

#define CMD_HCR      (1u << 0)
#define CMD_CLF      (1u << 1)
#define CMD_BLF      (1u << 2)
#define CMD_OCR      (1u << 3)          /* "give it to me"                */

#define PS_CCS       (1u << 0)
#define PS_PES       (1u << 1)
#define PS_PRS       (1u << 4)
#define PS_PPS       (1u << 8)
#define PS_LSDA      (1u << 9)
#define PS_CSC       (1u << 16)
#define PS_CHANGES   (0x1Fu << 16)      /* written as 1 to clear          */

#define ED_IN        (2u << 11)
#define ED_OUT       (1u << 11)
#define ED_LOW       (1u << 13)
#define ED_SKIP      (1u << 14)
#define ED_HALT      1u                 /* in head: stopped by an error   */
#define ED_CARRY     2u                 /* in head: the data toggle       */

#define TD_ROUND     (1u << 18)         /* a short packet is not an error */
#define TD_SETUP     (0u << 19)
#define TD_OUT       (1u << 19)
#define TD_IN        (2u << 19)
#define TD_NOINT     (7u << 21)
#define TD_DATA0     (2u << 24)
#define TD_DATA1     (3u << 24)
#define TD_CC(t)     (((t) >> 28) & 15u)
#define TD_NEW       (15u << 28)        /* not looked at yet              */

typedef struct { volatile uint32_t info, tail, head, next; } ed_t;
typedef struct { volatile uint32_t info, cbp, next, be; } td_t;

#define OHCI_MAX_HC   6
#define OHCI_MAX_PORT 15
#define OHCI_BOUNCE   4096
#define OHCI_ABUF_SZ  2048
#define OHCI_PIPES    16
#define SKEL_N        15

typedef struct {
    uint8_t  valid, nports, bios;
    uint32_t base, ctl;
    uint32_t skip_at[2];                 /* the frame each work ED was put to rest in */
} ohci_t;
static ohci_t   g_o[OHCI_MAX_HC];
static int      g_no;

static uint8_t  g_hcca[OHCI_MAX_HC][256]           __attribute__((aligned(256)));
static ed_t     g_work[OHCI_MAX_HC][2]             __attribute__((aligned(16)));   /* 0 control, 1 bulk */
static ed_t     g_skel[OHCI_MAX_HC][SKEL_N]        __attribute__((aligned(16)));
static td_t     g_td[OHCI_MAX_HC][4]               __attribute__((aligned(16)));
static uint8_t  g_setup[OHCI_MAX_HC][8]            __attribute__((aligned(16)));
static uint8_t  g_bounce[OHCI_MAX_HC][OHCI_BOUNCE] __attribute__((aligned(4096)));

typedef struct {
    uint8_t  used, hc, addr, ep, periodic, cur, armed, errs, level, phase;
    uint32_t retry_at;
    int      want;
} pipe_t;
static pipe_t   g_pipe[OHCI_PIPES];
static ed_t     g_ped[OHCI_PIPES]                  __attribute__((aligned(16)));
static td_t     g_ptd[OHCI_PIPES][2]               __attribute__((aligned(16)));
static uint8_t  g_pbuf[OHCI_PIPES][OHCI_ABUF_SZ]   __attribute__((aligned(2048)));

static uint8_t  g_tog[OHCI_MAX_HC][128 * 32 / 8];

static uint32_t pa(const volatile void *p) { return (uint32_t)(uintptr_t)p; }
#define barrier() __asm__ volatile("" ::: "memory")

static int  tog_get(int hc, uint8_t a, uint8_t ep, int in)
{ int i = (a & 127) * 32 + (ep & 15) * 2 + (in ? 1 : 0); return (g_tog[hc][i >> 3] >> (i & 7)) & 1; }
static void tog_set(int hc, uint8_t a, uint8_t ep, int in, int v)
{
    int i = (a & 127) * 32 + (ep & 15) * 2 + (in ? 1 : 0);
    if (v) g_tog[hc][i >> 3] |=  (uint8_t)(1u << (i & 7));
    else   g_tog[hc][i >> 3] &= (uint8_t)~(1u << (i & 7));
}

static uint32_t rd(const ohci_t *x, uint32_t r)             { return mmio_read32(x->base, r); }
static void     wr(const ohci_t *x, uint32_t r, uint32_t v) { mmio_write32(x->base, r, v); }
static ohci_t *ohci_of(const usb_hc_t *h)
{ return (h->index >= 0 && h->index < g_no && g_o[h->index].valid) ? &g_o[h->index] : 0; }
static int after(uint32_t a, uint32_t b) { return (int32_t)(a - b) >= 0; }

static uint32_t frame(const ohci_t *x) { return rd(x, R_FMNUMBER) & 0xFFFFu; }
/* until a frame later than `f` has begun: two at most, and never for ever */
static void next_frame(const ohci_t *x, uint32_t f)
{
    for (int i = 0; i < 5 && frame(x) == f; i++) sleep_ms(1);
}

static uint32_t ed_info(const usb_dev_t *d, uint8_t ep, int mps)
{
    return (uint32_t)(d->addr & 127) | ((uint32_t)(ep & 15) << 7) | ((uint32_t)(mps & 0x7FF) << 16) |
           (d->speed == USB_SPEED_LOW ? ED_LOW : 0);
}
static void td_set(td_t *t, uint32_t info, void *buf, int len)
{
    t->cbp = len ? pa(buf) : 0;
    t->be  = len ? pa(buf) + (uint32_t)len - 1u : 0;
    t->info = info | TD_NOINT | TD_NEW;
}
/* cbp is where the next byte would have gone, or 0 when none is missing */
static int td_got(const td_t *t, const void *buf, int len)
{
    int n = t->cbp ? (int)(t->cbp - pa(buf)) : len;
    return n < 0 || n > len ? 0 : n;
}
static int cc_err(uint32_t cc)
{
    if (cc == 0) return USB_OK;
    return cc == 4 ? USB_ESTALL : USB_EXFER;
}

/* ── a transfer somebody waits for ─────────────────────────────────── */
static int run(ohci_t *x, int hc, int list, uint32_t info, int toggle, int n, uint32_t ms, uint32_t *head)
{
    ed_t *e = &g_work[hc][list];
    td_t *t = g_td[hc];
    uint32_t t0, slept = 0;
    int i, r = USB_ETIMEOUT;

    next_frame(x, x->skip_at[list]);                  /* it is not being read any more */
    for (i = 0; i < n; i++) t[i].next = pa(&t[i + 1]);
    e->info = info | ED_SKIP;
    e->head = pa(&t[0]) | (toggle ? ED_CARRY : 0);
    e->tail = pa(&t[n]);
    barrier();
    e->info = info;
    barrier();
    wr(x, R_CMD, list ? CMD_BLF : CMD_CLF);

    t0 = kpoll_clock_us ? kpoll_clock_us() : 0;
    for (;;) {
        for (i = 0; i < n; i++) {
            uint32_t cc = TD_CC(t[i].info);
            if (cc >= 14) break;
            if (cc) { r = cc_err(cc); goto out; }
        }
        /* the ED is written after the TD, and it has the toggle */
        if (i == n && (e->head & ~15u) == e->tail) { r = USB_OK; break; }
        if (kpoll_clock_us && kpoll_clock_us() - t0 < 300u) { __asm__ volatile("pause"); continue; }
        if (slept++ >= ms) break;
        sleep_ms(1);
        if (kpoll_clock_us) t0 = kpoll_clock_us() - 250u;
    }
out:
    e->info = info | ED_SKIP;
    barrier();
    x->skip_at[list] = frame(x);
    if (r != USB_OK) next_frame(x, x->skip_at[list]);
    if (r == USB_ETIMEOUT) {
        for (i = 0; i < n && TD_CC(t[i].info) < 14; i++) {
            r = cc_err(TD_CC(t[i].info));
            if (r != USB_OK) break;
        }
        if (i < n && r == USB_OK) r = USB_ETIMEOUT;
    }
    if (head) *head = e->head;
    e->head = e->tail;
    return r;
}

static int o_control(usb_hc_t *h, const usb_dev_t *d, uint8_t rtype, uint8_t req,
                     uint16_t value, uint16_t index, void *data, uint16_t len)
{
    ohci_t *x = ohci_of(h);
    int hc = h->index, in = (rtype & USB_DIR_IN) != 0, n = 0, r, got = 0;
    uint8_t *s;
    td_t *t;

    if (!x || hc < 0) return USB_ENODEV;
    if ((len && !data) || len > OHCI_BOUNCE) return USB_EPARAM;
    s = g_setup[hc]; t = g_td[hc];
    s[0] = rtype;             s[1] = req;
    s[2] = (uint8_t)value;    s[3] = (uint8_t)(value >> 8);
    s[4] = (uint8_t)index;    s[5] = (uint8_t)(index >> 8);
    s[6] = (uint8_t)len;      s[7] = (uint8_t)(len >> 8);
    if (len && !in) memcpy(g_bounce[hc], data, len);

    td_set(&t[n++], TD_SETUP | TD_DATA0, s, 8);
    if (len) td_set(&t[n++], (in ? TD_IN : TD_OUT) | TD_ROUND | TD_DATA1, g_bounce[hc], len);
    td_set(&t[n++], (in && len ? TD_OUT : TD_IN) | TD_DATA1, 0, 0);
    r = run(x, hc, 0, ed_info(d, 0, d->maxpacket0 ? d->maxpacket0 : 8), 0, n, 1000, 0);
    if (r != USB_OK) return r;
    if (len) {
        got = td_got(&t[1], g_bounce[hc], len);
        if (in && got) memcpy(data, g_bounce[hc], (uint32_t)got);
    }
    return got;
}

static void pipe_close(int i);
static int  pipe_find(int hc, uint8_t addr, uint8_t ep)
{
    for (int i = 0; i < OHCI_PIPES; i++)
        if (g_pipe[i].used && g_pipe[i].hc == hc && g_pipe[i].addr == addr && g_pipe[i].ep == (ep & 15)) return i;
    return -1;
}

static int o_bulk(usb_hc_t *h, const usb_dev_t *d, uint8_t ep, int in, void *data, int len, int mps)
{
    ohci_t *x = ohci_of(h);
    int hc = h->index, moved = 0, pi;
    uint8_t *p = (uint8_t *)data;

    if (!x) return USB_ENODEV;
    if (len < 0 || (len && !data)) return USB_EPARAM;
    if (mps <= 0 || mps > 64) mps = 64;
    if (in && (pi = pipe_find(hc, d->addr, ep)) >= 0) pipe_close(pi);
    do {
        int n = len - moved, got, r;
        uint32_t head = 0;
        if (n > OHCI_BOUNCE) n = OHCI_BOUNCE;
        if (in && n == 0) break;
        if (!in && n) memcpy(g_bounce[hc], p + moved, (uint32_t)n);
        td_set(&g_td[hc][0], (in ? TD_IN : TD_OUT) | TD_ROUND, g_bounce[hc], n);
        r = run(x, hc, 1, ed_info(d, ep, mps) | (in ? ED_IN : ED_OUT), tog_get(hc, d->addr, ep, in), 1, 2000, &head);
        tog_set(hc, d->addr, ep, in, (head & ED_CARRY) != 0);
        got = td_got(&g_td[hc][0], g_bounce[hc], n);
        if (in && got) memcpy(p + moved, g_bounce[hc], (uint32_t)got);
        if (r != USB_OK) return (r == USB_ETIMEOUT && moved + got) ? moved + got : r;
        moved += got;
        if (got < n) break;
    } while (moved < len);
    return moved;
}

/* ── pipes: endpoints that are polled ──────────────────────────────── */
static int skel_at(int level, int phase)
{
    static const uint8_t base[4] = { 14, 12, 8, 0 };
    return base[level] + phase;
}
static void skel_build(int hc)
{
    volatile uint32_t *table = (volatile uint32_t *)(void *)g_hcca[hc];
    memset(g_hcca[hc], 0, sizeof g_hcca[hc]);
    for (int l = 3; l >= 0; l--)
        for (int p = 0; p < (1 << l); p++) {
            ed_t *e = &g_skel[hc][skel_at(l, p)];
            e->info = ED_SKIP; e->head = e->tail = 0;
            e->next = l ? pa(&g_skel[hc][skel_at(l - 1, p & ((1 << (l - 1)) - 1))]) : 0;
        }
    for (int f = 0; f < 32; f++) table[f] = pa(&g_skel[hc][skel_at(3, f & 7)]);
}

static int pipe_open(ohci_t *x, int hc, const usb_dev_t *d, uint8_t ep, int mps)
{
    int i, attr = USB_EP_BULK, interval = 1, best = 1 << 30;
    pipe_t *p;
    ed_t   *e;

    for (i = 0; i < d->nep; i++)
        if (d->ep[i].addr == (uint8_t)((ep & 15) | 0x80)) { attr = d->ep[i].attr; interval = d->ep[i].interval; if (!mps) mps = d->ep[i].mps; }
    for (i = 0; i < OHCI_PIPES && g_pipe[i].used; i++) ;
    if (i == OHCI_PIPES) return USB_ENOMEM;
    p = &g_pipe[i]; e = &g_ped[i];
    memset(p, 0, sizeof *p);
    p->used = 1; p->hc = (uint8_t)hc; p->addr = d->addr; p->ep = ep & 15;
    p->periodic = attr == USB_EP_INTR;
    e->info = ed_info(d, ep, mps) | ED_IN;
    e->tail = pa(&g_ptd[i][0]);
    e->head = pa(&g_ptd[i][0]) | (tog_get(hc, d->addr, ep, 1) ? ED_CARRY : 0);

    if (p->periodic) {
        ed_t *s;
        while (p->level < 3 && (2 << p->level) <= interval) p->level++;
        for (int ph = 0; ph < (1 << p->level); ph++) {            /* the emptiest milliseconds */
            int load = 0;
            for (int f = ph; f < 8; f += 1 << p->level)
                for (int k = 0; k < OHCI_PIPES; k++)
                    if (k != i && g_pipe[k].used && g_pipe[k].periodic && g_pipe[k].hc == hc &&
                        (f & ((1 << g_pipe[k].level) - 1)) == g_pipe[k].phase) load++;
            if (load < best) { best = load; p->phase = (uint8_t)ph; }
        }
        s = &g_skel[hc][skel_at(p->level, p->phase)];
        e->next = s->next;
        barrier();
        s->next = pa(e);
    } else {
        e->next = g_work[hc][1].next;
        barrier();
        g_work[hc][1].next = pa(e);
    }
    (void)x;
    return i;
}

static void pipe_close(int i)
{
    pipe_t *p = &g_pipe[i];
    ed_t   *e = &g_ped[i], *q;
    ohci_t *x = &g_o[p->hc];

    if (!p->used) return;
    e->info |= ED_SKIP;
    if (!p->periodic) wr(x, R_CONTROL, x->ctl & ~CTL_BLE);
    barrier();
    next_frame(x, frame(x));
    q = p->periodic ? &g_skel[p->hc][skel_at(p->level, p->phase)] : &g_work[p->hc][1];
    for (int guard = 0; q && guard < OHCI_PIPES + SKEL_N; guard++) {
        if (q->next == pa(e)) { q->next = e->next; break; }
        q = (ed_t *)(uintptr_t)q->next;
    }
    barrier();
    if (!p->periodic) { wr(x, R_BULKCUR, 0); wr(x, R_CONTROL, x->ctl); wr(x, R_CMD, CMD_BLF); }
    else next_frame(x, frame(x));
    tog_set(p->hc, p->addr, p->ep, 1, (e->head & ED_CARRY) != 0);
    p->used = 0;
}
static void pipes_close(int hc, int addr)
{
    for (int i = 0; i < OHCI_PIPES; i++)
        if (g_pipe[i].used && g_pipe[i].hc == hc && (addr < 0 || g_pipe[i].addr == addr)) pipe_close(i);
}

static void pipe_arm(ohci_t *x, int i, int len)
{
    pipe_t *p = &g_pipe[i];
    td_t *t = &g_ptd[i][p->cur], *o = &g_ptd[i][p->cur ^ 1];

    td_set(t, TD_IN | TD_ROUND, g_pbuf[i], len);
    t->next = pa(o);
    p->want = len; p->armed = 1;
    barrier();
    g_ped[i].tail = pa(o);
    barrier();
    if (!p->periodic) wr(x, R_CMD, CMD_BLF);
}

static int o_intr_poll(usb_hc_t *h, const usb_dev_t *d, uint8_t ep, int in, void *data, int len, int mps)
{
    ohci_t *x = ohci_of(h);
    int hc = h->index, i, r, got;
    pipe_t *p;
    uint32_t cc;

    if (!x) return USB_ENODEV;
    if (!in || len <= 0 || len > OHCI_ABUF_SZ) return USB_EPARAM;
    i = pipe_find(hc, d->addr, ep);
    if (i < 0) {
        i = pipe_open(x, hc, d, ep, mps);
        if (i < 0) return i;
    }
    p = &g_pipe[i];
    if (!p->armed) {
        if (p->errs && !after(get_ticks(), p->retry_at)) return 0;
        pipe_arm(x, i, len);
        return 0;
    }
    cc = TD_CC(g_ptd[i][p->cur].info);
    if (cc >= 14) return 0;                          /* nothing yet */
    barrier();
    if (cc) {
        uint8_t errs = p->errs < 5 ? (uint8_t)(p->errs + 1) : 5;
        r = cc_err(cc);
        pipe_close(i);
        i = pipe_open(x, hc, d, ep, mps);
        if (i >= 0) { g_pipe[i].errs = errs; g_pipe[i].retry_at = get_ticks() + (1u << errs); }
        if (errs == 1) klog(KLOG_WARN, "OHCI hc%u addr %u ep %2x: transfer failed (%d)", (uint32_t)hc, (uint32_t)d->addr, (uint32_t)(ep & 15) | 0x80u, r);
        return r;
    }
    got = td_got(&g_ptd[i][p->cur], g_pbuf[i], p->want);
    if (got > len) got = len;
    if (data && got) memcpy(data, g_pbuf[i], (uint32_t)got);
    p->errs = 0;
    p->cur ^= 1;
    pipe_arm(x, i, len);
    return got;
}

static int o_intr(usb_hc_t *h, const usb_dev_t *d, uint8_t ep, int in, void *data, int len, int mps)
{
    if (!in) return o_bulk(h, d, ep, 0, data, len, mps);
    for (int ms = 0; ms < 1000; ms++) {
        int r = o_intr_poll(h, d, ep, 1, data, len, mps);
        if (r) return r;
        sleep_ms(1);
    }
    return USB_ETIMEOUT;
}

static void o_reset_toggle(usb_hc_t *h, const usb_dev_t *d, uint8_t ep, int in)
{
    int i;
    if (!ohci_of(h)) return;
    if (in && (i = pipe_find(h->index, d->addr, ep)) >= 0) pipe_close(i);
    tog_set(h->index, d->addr, ep, in, 0);
}
static int o_configure(usb_hc_t *h, usb_dev_t *d)
{
    for (int i = 0; i < d->nep; i++)
        if (!d->ep[i].keep) o_reset_toggle(h, d, d->ep[i].addr & 15, d->ep[i].addr & 0x80);
    return USB_OK;
}
static void o_detach(usb_hc_t *h, const usb_dev_t *d)
{
    if (!ohci_of(h)) return;
    pipes_close(h->index, d->addr);
    memset(&g_tog[h->index][(d->addr & 127) * 4], 0, 4);
}
static void o_release_all(usb_hc_t *h)
{
    if (!ohci_of(h)) return;
    pipes_close(h->index, -1);
    memset(g_tog[h->index], 0, sizeof g_tog[h->index]);
}

/* ── ports ─────────────────────────────────────────────────────────── */
static int o_port_count(usb_hc_t *h) { ohci_t *x = ohci_of(h); return x ? x->nports : 0; }
static uint32_t port(usb_hc_t *h, int p)
{
    ohci_t *x = ohci_of(h);
    return x && p >= 0 && p < x->nports ? rd(x, R_PORT(p)) : 0;
}
static int  o_port_connected(usb_hc_t *h, int p) { return (port(h, p) & PS_CCS) != 0; }
static int  o_port_changed(usb_hc_t *h, int p)   { return (port(h, p) & PS_CSC) != 0; }
static void o_port_ack(usb_hc_t *h, int p)       { if (port(h, p) & PS_CSC) wr(ohci_of(h), R_PORT(p), PS_CSC); }

static int o_attach(usb_hc_t *h, int p, usb_dev_t *out)
{
    ohci_t *x = ohci_of(h);
    uint32_t v;

    if (!(port(h, p) & PS_CCS)) return USB_ENODEV;
    /* One reset of this controller is 10 ms and a device wants 50. */
    for (int k = 0; k < 5; k++) {
        int i;
        wr(x, R_PORT(p), PS_PRS);
        for (i = 0; i < 100; i++) { sleep_ms(1); if (!(rd(x, R_PORT(p)) & PS_PRS)) break; }
        if (i == 100) return USB_ETIMEOUT;
        wr(x, R_PORT(p), 1u << 20);
    }
    sleep_ms(12);
    v = rd(x, R_PORT(p));
    wr(x, R_PORT(p), PS_CHANGES);
    if (!(v & PS_CCS)) return USB_ENODEV;
    if (!(v & PS_PES)) { wr(x, R_PORT(p), PS_PES); sleep_ms(2); }
    return usb_first_contact(h, v & PS_LSDA ? USB_SPEED_LOW : USB_SPEED_FULL, 0, 0, out);
}
static int o_attach_path(usb_hc_t *h, int rootport, uint32_t route, uint8_t speed,
                         uint32_t tt_slot, uint8_t tt_port, usb_dev_t *out)
{
    (void)rootport; (void)route; (void)tt_slot; (void)tt_port;
    return ohci_of(h) ? usb_first_contact(h, speed, 0, 0, out) : USB_ENODEV;
}

static const usb_hc_ops_t OHCI_OPS = {
    .name           = "OHCI",
    .port_count     = o_port_count,
    .port_connected = o_port_connected,
    .port_changed   = o_port_changed,
    .port_ack_change= o_port_ack,
    .release_all    = o_release_all,
    .attach         = o_attach,
    .attach_path    = o_attach_path,
    .detach         = o_detach,
    .control        = o_control,
    .bulk           = o_bulk,
    .intr           = o_intr,
    .reset_toggle   = o_reset_toggle,
    .intr_poll      = o_intr_poll,
    .configure      = o_configure,
};

/* ── bringing one up ───────────────────────────────────────────────── */
static const char *start(ohci_t *x, int hc)
{
    uint32_t c, fi, a;
    int i;

    if ((rd(x, R_REVISION) & 0xFFu) != 0x10u && (rd(x, R_REVISION) & 0xFFu) != 0x11u) return "no OHCI answers there";

    c = rd(x, R_CONTROL);
    if (c & CTL_IR) {                                 /* the BIOS's keyboard driver has it */
        wr(x, R_INTENA, 1u << 30);
        wr(x, R_CMD, CMD_OCR);
        for (i = 0; i < 100 && (rd(x, R_CONTROL) & CTL_IR); i++) sleep_ms(10);
        x->bios = rd(x, R_CONTROL) & CTL_IR ? 2 : 1;
    }
    wr(x, R_INTDIS, 0xFFFFFFFFu);

    fi = rd(x, R_FMINTERVAL) & 0x3FFFu;
    if (fi < 0x2000u) fi = 0x2EDFu;                   /* 12000 bit times, less one */
    c &= CTL_RWC;
    wr(x, R_CONTROL, c);                              /* reset, on the wire as well */
    (void)rd(x, R_CONTROL);
    sleep_ms(50);
    wr(x, R_CMD, CMD_HCR);
    for (i = 0; i < 1000 && (rd(x, R_CMD) & CMD_HCR); i++) ;
    if (rd(x, R_CMD) & CMD_HCR) return "it did not come out of reset";

    /* Two milliseconds from here to "operational", or it goes to sleep. */
    skel_build(hc);
    for (i = 0; i < 2; i++) {
        g_work[hc][i].info = ED_SKIP;
        g_work[hc][i].head = g_work[hc][i].tail = pa(&g_td[hc][0]);
        g_work[hc][i].next = 0;
    }
    barrier();
    wr(x, R_HCCA, pa(g_hcca[hc]));
    wr(x, R_CTLHEAD, pa(&g_work[hc][0])); wr(x, R_CTLCUR, 0);
    wr(x, R_BULKHEAD, pa(&g_work[hc][1])); wr(x, R_BULKCUR, 0);
    x->ctl = c | CTL_CBSR | CTL_PLE | CTL_CLE | CTL_BLE | CTL_OPER;
    wr(x, R_CONTROL, x->ctl);
    wr(x, R_FMINTERVAL, fi | (((6u * (fi - 210u)) / 7u) << 16) | ((rd(x, R_FMINTERVAL) & (1u << 31)) ^ (1u << 31)));
    wr(x, R_PERSTART, fi * 9u / 10u);
    wr(x, R_INTSTAT, 0xFFFFFFFFu);

    a = rd(x, R_RHA);
    x->nports = (uint8_t)(a & 0xFFu);
    if (!x->nports) return "it reports no ports";
    if (x->nports > OHCI_MAX_PORT) x->nports = OHCI_MAX_PORT;
    wr(x, R_RHSTATUS, 1u << 16);                      /* power to all ports */
    for (i = 0; i < x->nports; i++) wr(x, R_PORT(i), PS_PPS);
    i = (int)((a >> 24) & 0xFFu) * 2;
    sleep_ms((uint32_t)(i < 20 ? 20 : i > 200 ? 200 : i));

    c = frame(x);
    sleep_ms(3);
    return frame(x) == c ? "its frames do not advance" : 0;
}

int ohci_hc_register(void)
{
    int reg = 0;

    memset(g_o, 0, sizeof g_o); memset(g_pipe, 0, sizeof g_pipe); memset(g_tog, 0, sizeof g_tog);
    g_no = 0;
    for (int n = 0; g_no < OHCI_MAX_HC; n++) {
        const pci_dev_t *p = pci_find_class(PCI_CLASS_SERIAL, PCI_SUB_USB, PCI_PROGIF_OHCI, n);
        ohci_t *x = &g_o[g_no];
        const char *why;
        uint32_t bar;
        if (!p) break;
        bar = pci_bar_mem(p, 0);
        if (!bar) continue;
        if (p->vendor == 0x10B9 && p->device == 0x5237) continue;     /* ULi's stops the PC when its frame register is read */
        pci_set_d0(p, sleep_ms);
        pci_enable(p, 1);
        memset(x, 0, sizeof *x);
        x->base = bar;
        x->skip_at[0] = x->skip_at[1] = 0xFFFFFFFFu;
        why = start(x, g_no);
        if (why) {
            klog(KLOG_WARN, "OHCI %2x:%2x.%u at %8x: %s", (uint32_t)p->bus, (uint32_t)p->dev, (uint32_t)p->fn, bar, why);
            continue;
        }
        x->valid = 1;
        klog(x->bios == 2 ? KLOG_WARN : KLOG_OK, "OHCI %2x:%2x.%u at %8x, %u ports%s", (uint32_t)p->bus, (uint32_t)p->dev, (uint32_t)p->fn,
             bar, (uint32_t)x->nports, x->bios == 1 ? ", taken from the BIOS" : x->bios == 2 ? ", the BIOS did not let go" : "");
        if (usb_register_hc(&OHCI_OPS, g_no, bar, USB_HC_OHCI) >= 0) reg++;
        g_no++;
    }
    if (reg) sleep_ms(100);
    return reg;
}

uint32_t ohci_portsc_raw(int idx, int p)
{
    if (idx < 0 || idx >= g_no || !g_o[idx].valid || p < 0 || p >= g_o[idx].nports) return 0;
    return rd(&g_o[idx], R_PORT(p));
}

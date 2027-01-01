/*
 * usb/ehci_hc.c -- EHCI, the USB 2.0 controller, behind the core's
 * host-controller interface (include/usb.h). v0.9.21.9.
 *
 * ── WHY ──────────────────────────────────────────────────────────────
 *
 * Between about 2002 and 2012 a PC's USB sockets hang off an EHCI, and
 * HavenDOS drove only what came before it (UHCI) and after it (xHCI).
 * Code_viberzz, a friend of Kyan's, started 0.9.21.3 on such a PC: the
 * keyboard worked, because the BIOS was still pretending it was a PS/2
 * one, and the mouse did nothing, because no BIOS does that for a mouse
 * that anybody then listens to.
 *
 * ── AN EHCI SPEAKS HIGH SPEED AND NOTHING ELSE ───────────────────────
 *
 * A mouse is a low or full speed device. How one is reached depends on
 * who made the board, and all three are here:
 *
 *   Intel, 5 series and later   Both EHCIs have ONE thing on their root
 *   (2009..2012)                ports: a high speed hub inside the
 *                               chipset, with the sockets behind it. The
 *                               hub talks 1.5 or 12 Mbit to the mouse and
 *                               480 to us. For that the controller sends
 *                               SPLIT TRANSACTIONS: "start this", and a
 *                               little later "what came of it". The queue
 *                               head names the hub and its port.
 *   Intel up to ICH10           Two or more UHCI "companions" share the
 *                               sockets. A port with a slow device on it
 *                               is handed to them (PORTSC.PortOwner), and
 *                               drivers/uhci.c takes it from there.
 *   AMD, NVIDIA, SiS, VIA       The same with OHCI companions:
 *                               usb/ohci_hc.c.
 *
 * ── THE TWO SCHEDULES ────────────────────────────────────────────────
 *
 *   asynchronous   a ring of queue heads for control and bulk, walked
 *                  whenever there is time over. One queue head here is
 *                  reused for every transfer somebody waits for.
 *   periodic       1024 list entries, one per millisecond, for interrupt
 *                  endpoints: the mouse. Each entry points into a tree of
 *                  idle queue heads (g_skel), so an endpoint asked for
 *                  every 8 ms is met in every eighth entry only.
 *
 * An endpoint that is POLLED (a mouse, or the receive side of a network
 * adapter) has a queue head of its own that stays in its schedule, with
 * one transfer always waiting: a "pipe" below. Asking whether it is done
 * reads memory and never waits; see usb_hc_ops_t::intr_poll for what
 * happened when it did.
 *
 * ── WHAT IS NOT HERE ─────────────────────────────────────────────────
 *
 * Isochronous transfers: a webcam or a USB headset on an EHCI is listed
 * and does not stream. No interrupts either: everything is polled.
 *
 * Written from the EHCI specification 1.0; the field layouts and the
 * chipset faults (AMD SB600/SB700) were compared with Linux.
 */

#include "../include/types.h"
#include "../include/string.h"
#include "../include/usb.h"
#include "../include/pci.h"
#include "../include/klog.h"
#include "../include/mmio.h"

extern void     sleep_ms(uint32_t ms);
extern uint32_t get_ticks(void);                                 /* 10 ms units */
extern uint32_t kpoll_clock_us(void) __attribute__((weak));      /* kernel/pit.c */

/* ── registers ─────────────────────────────────────────────────────── */
#define CAP_LENGTH      0x00
#define CAP_HCSPARAMS   0x04
#define CAP_HCCPARAMS   0x08

#define OP_CMD          0x00
#define OP_STS          0x04
#define OP_INTR         0x08
#define OP_FRINDEX      0x0C
#define OP_SEGMENT      0x10
#define OP_PERIODIC     0x14
#define OP_ASYNC        0x18
#define OP_CONFIGFLAG   0x40
#define OP_PORTSC(p)    (0x44u + 4u * (uint32_t)(p))

#define CMD_RS          (1u << 0)
#define CMD_HCRESET     (1u << 1)
#define CMD_PSE         (1u << 4)       /* periodic schedule on           */
#define CMD_ASE         (1u << 5)       /* asynchronous schedule on       */
#define CMD_IAAD        (1u << 6)       /* tell me when you let go        */
#define CMD_ITC_1MS     (8u << 16)

#define STS_IAA         (1u << 5)
#define STS_HALTED      (1u << 12)
#define STS_PSS         (1u << 14)
#define STS_ASS         (1u << 15)
#define STS_W1C         0x3Fu

#define PORT_CCS        (1u << 0)
#define PORT_CSC        (1u << 1)
#define PORT_PED        (1u << 2)
#define PORT_PEDC       (1u << 3)
#define PORT_OCC        (1u << 5)
#define PORT_RESET      (1u << 8)
#define PORT_LINE(v)    (((v) >> 10) & 3u)
#define PORT_PP         (1u << 12)
#define PORT_OWNER      (1u << 13)      /* 1: a companion has this port   */
#define PORT_W1C        (PORT_CSC | PORT_PEDC | PORT_OCC)

/* PCI config space: "who has it", in the extended capability list */
#define LEG_BIOS        (1u << 16)
#define LEG_OS          (1u << 24)

/* ── what the controller reads ─────────────────────────────────────── */
#define L_T             1u              /* nothing follows                */
#define L_QH            2u              /* what follows is a queue head   */

#define TOK_ACTIVE      0x80u
#define TOK_HALTED      0x40u
#define TOK_DBUF        0x20u
#define TOK_BABBLE      0x10u
#define TOK_XACT        0x08u
#define TOK_MMF         0x04u           /* a complete-split came too late */
#define TOK_PID_OUT     (0u << 8)
#define TOK_PID_IN      (1u << 8)
#define TOK_PID_SETUP   (2u << 8)
#define TOK_CERR        (3u << 10)      /* three tries                    */
#define TOK_LEN(n)      ((uint32_t)(n) << 16)
#define TOK_LEFT(t)     ((int)(((t) >> 16) & 0x7FFFu))
#define TOK_DT          (1u << 31)

/* Both carry the five high words of a 64-bit controller, always zero:
   one that has them reads them whether or not anybody meant it to. */
typedef struct {
    volatile uint32_t next, alt, token, buf[5], bufhi[5];
    uint32_t pad[3];
} qtd_t;                                                        /*  64 bytes */
typedef struct {
    volatile uint32_t hlink, info1, info2, cur, next, alt, token, buf[5], bufhi[5];
    uint32_t pad[15];
} qh_t;                                                         /* 128 bytes */

#define EHCI_MAX_HC   4
#define EHCI_MAX_PORT 15
#define EHCI_BOUNCE   32768
#define EHCI_CHUNK    16384              /* one qTD: 5 pages, less if not aligned */
#define EHCI_ABUF_SZ  2048               /* the same bound as the xHCI's */
#define EHCI_PIPES    20                 /* shared by all controllers    */
#define SKEL_N        15                 /* 8 + 4 + 2 + 1                */

typedef struct {
    uint8_t  valid, nports, ncc, bios;   /* ncc: companions; bios: see hand[] */
    uint8_t  async_on, periodic_on;
    uint8_t  doorbell_bad;
    uint32_t op;
} ehci_t;

static ehci_t   g_e[EHCI_MAX_HC];
static int      g_ne;

static uint32_t g_frames[EHCI_MAX_HC][1024]        __attribute__((aligned(4096)));
static uint8_t  g_bounce[EHCI_MAX_HC][EHCI_BOUNCE] __attribute__((aligned(4096)));
static qh_t     g_head[EHCI_MAX_HC]                __attribute__((aligned(128)));
static qh_t     g_work[EHCI_MAX_HC]                __attribute__((aligned(128)));
static qh_t     g_skel[EHCI_MAX_HC][SKEL_N]        __attribute__((aligned(128)));
static qtd_t    g_td[EHCI_MAX_HC][3]               __attribute__((aligned(64)));
static uint8_t  g_setup[EHCI_MAX_HC][8]            __attribute__((aligned(16)));

typedef struct {
    uint8_t  used, hc, addr, ep, periodic, cur, armed, errs;
    uint8_t  level, phase, uframe, split;     /* where it is in the tree */
    uint32_t retry_at;
    int      want;
} pipe_t;
static pipe_t   g_pipe[EHCI_PIPES];
static qh_t     g_pqh[EHCI_PIPES]                  __attribute__((aligned(128)));
static qtd_t    g_ptd[EHCI_PIPES][2]               __attribute__((aligned(64)));
static uint8_t  g_pbuf[EHCI_PIPES][EHCI_ABUF_SZ]   __attribute__((aligned(4096)));

/* The data toggle belongs to the endpoint and outlives a transfer. */
static uint8_t  g_tog[EHCI_MAX_HC][128 * 32 / 8];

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

static uint32_t rd(const ehci_t *x, uint32_t r)             { return mmio_read32(x->op, r); }
static void     wr(const ehci_t *x, uint32_t r, uint32_t v) { mmio_write32(x->op, r, v); }

static ehci_t *ehci_of(const usb_hc_t *h)
{ return (h->index >= 0 && h->index < g_ne && g_e[h->index].valid) ? &g_e[h->index] : 0; }

/* Wait until (register & mask) == want: at most ms milliseconds. */
static int wait_reg(const ehci_t *x, uint32_t r, uint32_t mask, uint32_t want, int ms)
{
    for (int i = 0; ; i++) {
        for (int n = 0; n < 64; n++) if ((rd(x, r) & mask) == want) return 1;
        if (i >= ms) return 0;
        sleep_ms(1);
    }
}

static int after(uint32_t a, uint32_t b) { return (int32_t)(a - b) >= 0; }

/* ── queue heads ───────────────────────────────────────────────────── */

static uint32_t mk_info1(const usb_dev_t *d, uint8_t ep, int mps, int control, int async)
{
    uint32_t v = (uint32_t)(d->addr & 127) | ((uint32_t)(ep & 15) << 8) | ((uint32_t)(mps & 0x7FF) << 16);
    if (d->speed == USB_SPEED_HIGH) {
        v |= 2u << 12;
        if (async) v |= 4u << 28;                 /* NAKed 4 times: wait a round */
    } else {
        v |= (d->speed == USB_SPEED_LOW ? 1u : 0u) << 12;
        if (control) v |= 1u << 27;               /* the hub must know           */
    }
    if (control) v |= 1u << 14;                   /* the toggle is in the qTDs   */
    return v;
}
/* The hub that translates, and its port: usb_attach_behind() in the core
   found out which, and tt_slot is its parent's `slot`. That is the hub's
   USB ADDRESS here, because attach() below puts the address there. */
static uint32_t mk_info2(const usb_dev_t *d, int mult)
{
    uint32_t v = (uint32_t)(mult & 3) << 30;
    if (d->speed != USB_SPEED_HIGH)
        v |= ((d->tt_slot & 127u) << 16) | ((uint32_t)(d->tt_port & 127) << 23);
    return v;
}

static void qtd_set(qtd_t *t, uint32_t token, void *buf, int len)
{
    uint32_t a = buf ? pa(buf) : 0;
    t->next = L_T; t->alt = L_T;
    t->buf[0] = a;
    for (int i = 1; i < 5; i++) t->buf[i] = buf ? (a & ~4095u) + 4096u * (uint32_t)i : 0;
    for (int i = 0; i < 5; i++) t->bufhi[i] = 0;
    barrier();
    t->token = token | TOK_LEN(len);
}

static void qh_load(qh_t *q, uint32_t info1, uint32_t info2, const qtd_t *first, int toggle)
{
    q->info1 = info1; q->info2 = info2; q->cur = 0;
    q->alt = L_T;
    for (int i = 0; i < 5; i++) { q->buf[i] = 0; q->bufhi[i] = 0; }
    q->token = toggle ? TOK_DT : 0;
    barrier();
    q->next = pa(first);
}

/* What a stopped qTD says. A STALL is the device refusing: it halts at
   once, with tries left over. Three failed tries leave none. */
static int tok_err(uint32_t t)
{
    if (!(t & TOK_HALTED)) return USB_OK;
    if (t & (TOK_BABBLE | TOK_DBUF)) return USB_EXFER;
    if ((t & TOK_MMF) && (t & (3u << 8)) == TOK_PID_IN) return USB_EXFER;
    return (t & TOK_CERR) ? USB_ESTALL : USB_EXFER;
}

static void async_on(ehci_t *x)
{
    if (x->async_on) return;
    wr(x, OP_CMD, rd(x, OP_CMD) | CMD_ASE);
    wait_reg(x, OP_STS, STS_ASS, STS_ASS, 20);
    x->async_on = 1;
}
static void async_link(ehci_t *x, int hc, qh_t *q)
{
    q->hlink = g_head[hc].hlink;
    barrier();
    g_head[hc].hlink = pa(q) | L_QH;
    barrier();
    async_on(x);
}
/* Out of the ring, and then WAIT until the controller says it no longer
   holds it: it may be reading the queue head at this moment, and the next
   transfer writes over it. */
static void async_unlink(ehci_t *x, int hc, qh_t *q)
{
    volatile uint32_t *link = &g_head[hc].hlink;
    for (int guard = 0; guard < EHCI_PIPES + 2; guard++) {
        qh_t *n = (qh_t *)(uintptr_t)(*link & ~31u);
        if (n == q) { *link = q->hlink; break; }
        if (n == &g_head[hc]) return;                     /* it was not in it */
        link = &n->hlink;
    }
    barrier();
    wr(x, OP_STS, STS_IAA);
    wr(x, OP_CMD, rd(x, OP_CMD) | CMD_IAAD);
    if (!wait_reg(x, OP_STS, STS_IAA, STS_IAA, 10) && !x->doorbell_bad) {
        x->doorbell_bad = 1;
        klog(KLOG_WARN, "EHCI hc%u: no answer to the doorbell", (uint32_t)hc);
    }
    wr(x, OP_STS, STS_IAA);
}

/* ── a transfer somebody waits for ─────────────────────────────────── */

/* The hub in between keeps a buffer per transaction. After a split that
   failed half way it can hold on to it, and then nothing slow behind that
   hub works any more: tell it to forget (USB 2.0, 11.24.2.3). */
static void clear_tt(usb_hc_t *h, const usb_dev_t *d, uint8_t ep, int in, int bulk);

static int run(usb_hc_t *h, ehci_t *x, const usb_dev_t *d, uint32_t info1, uint32_t info2,
               int toggle, int n, uint32_t ms, uint32_t *overlay)
{
    int    hc = h->index, i, r = USB_ETIMEOUT;
    qh_t  *q = &g_work[hc];
    qtd_t *t = g_td[hc];
    uint32_t t0, slept = 0;
    (void)d;

    for (i = 0; i < n - 1; i++) t[i].next = pa(&t[i + 1]);
    qh_load(q, info1, info2, t, toggle);
    async_link(x, hc, q);

    t0 = kpoll_clock_us ? kpoll_clock_us() : 0;
    for (;;) {
        for (i = 0; i < n; i++) {
            uint32_t k = t[i].token;
            if (k & TOK_ACTIVE) break;
            if (k & TOK_HALTED) { r = tok_err(k); goto out; }
        }
        if (i == n) { r = USB_OK; break; }
        /* Most are over in a tenth of a millisecond: look for a moment
           before sleeping, as usb/xhci_hc.c does and for its reason. */
        if (kpoll_clock_us && kpoll_clock_us() - t0 < 600u) { __asm__ volatile("pause"); continue; }
        if (slept++ >= ms) break;
        sleep_ms(1);
        if (kpoll_clock_us) t0 = kpoll_clock_us() - 500u;
    }
out:
    async_unlink(x, hc, q);
    if (r == USB_ETIMEOUT)                 /* it may have ended just now */
        for (i = 0; i < n && !(t[i].token & TOK_ACTIVE); i++)
            if (i == n - 1) r = tok_err(t[i].token);
    if (overlay) *overlay = q->token;
    return r;
}

static int e_control(usb_hc_t *h, const usb_dev_t *d, uint8_t rtype, uint8_t req,
                     uint16_t value, uint16_t index, void *data, uint16_t len)
{
    ehci_t *x = ehci_of(h);
    int hc = h->index, in = (rtype & USB_DIR_IN) != 0, n = 0, r, got = 0;
    int mps = d->maxpacket0 ? d->maxpacket0 : (d->speed == USB_SPEED_HIGH ? 64 : 8);
    qtd_t *t;
    uint8_t *s;

    if (!x || hc < 0) return USB_ENODEV;
    if ((len && !data) || len > EHCI_CHUNK) return USB_EPARAM;
    t = g_td[hc]; s = g_setup[hc];

    s[0] = rtype;             s[1] = req;
    s[2] = (uint8_t)value;    s[3] = (uint8_t)(value >> 8);
    s[4] = (uint8_t)index;    s[5] = (uint8_t)(index >> 8);
    s[6] = (uint8_t)len;      s[7] = (uint8_t)(len >> 8);
    if (len && !in) memcpy(g_bounce[hc], data, len);

    /* SETUP is DATA0, the data starts at DATA1, the status is DATA1. An
       answer shorter than asked goes on to the status stage by itself. */
    qtd_set(&t[n++], TOK_ACTIVE | TOK_CERR | TOK_PID_SETUP, s, 8);
    if (len) qtd_set(&t[n++], TOK_ACTIVE | TOK_CERR | TOK_DT | (in ? TOK_PID_IN : TOK_PID_OUT), g_bounce[hc], len);
    qtd_set(&t[n++], TOK_ACTIVE | TOK_CERR | TOK_DT | (in && len ? TOK_PID_OUT : TOK_PID_IN), 0, 0);

    r = run(h, x, d, mk_info1(d, 0, mps, 1, 1), mk_info2(d, 1), 0, n, 1000, 0);
    if (r != USB_OK) {
        if (r != USB_ESTALL) clear_tt(h, d, 0, 0, 0);
        return r;
    }
    if (len) {
        got = (int)len - TOK_LEFT(t[1].token);
        if (got < 0) got = 0;
        if (in && got) memcpy(data, g_bounce[hc], (uint32_t)got);
    }
    return got;
}

static void clear_tt(usb_hc_t *h, const usb_dev_t *d, uint8_t ep, int in, int bulk)
{
    usb_dev_t hub;
    if (d->speed == USB_SPEED_HIGH || !d->tt_slot) return;
    memset(&hub, 0, sizeof hub);
    hub.valid = 1; hub.hc = d->hc; hub.addr = (uint8_t)d->tt_slot;
    hub.speed = USB_SPEED_HIGH; hub.maxpacket0 = 64;
    /* 1 in wIndex: hubs are used with one translator for all their ports */
    e_control(h, &hub, 0x23, 8, (uint16_t)((ep & 15) | ((d->addr & 127) << 4) | ((bulk ? 2 : 0) << 11) | (in ? 0x8000 : 0)),
              1, 0, 0);
}

static void pipe_close(int i);
static int  pipe_find(int hc, uint8_t addr, uint8_t ep)
{
    for (int i = 0; i < EHCI_PIPES; i++)
        if (g_pipe[i].used && g_pipe[i].hc == hc && g_pipe[i].addr == addr && g_pipe[i].ep == (ep & 15)) return i;
    return -1;
}

static int e_bulk(usb_hc_t *h, const usb_dev_t *d, uint8_t ep, int in, void *data, int len, int mps)
{
    ehci_t *x = ehci_of(h);
    int hc = h->index, moved = 0, pi;
    uint8_t *p = (uint8_t *)data;

    if (!x) return USB_ENODEV;
    if (len < 0 || (len && !data)) return USB_EPARAM;
    mps &= 0x7FF;
    if (mps <= 0) mps = d->speed == USB_SPEED_HIGH ? 512 : 64;
    if (in && (pi = pipe_find(hc, d->addr, ep)) >= 0) pipe_close(pi);     /* one at a time per endpoint */

    do {                                             /* once for a zero-length OUT too */
        int n = len - moved, got, r;
        uint32_t ov = 0;
        if (n > EHCI_CHUNK) n = EHCI_CHUNK;
        if (in && n == 0) break;
        if (!in && n) memcpy(g_bounce[hc], p + moved, (uint32_t)n);
        qtd_set(&g_td[hc][0], TOK_ACTIVE | TOK_CERR | (in ? TOK_PID_IN : TOK_PID_OUT), g_bounce[hc], n);
        r = run(h, x, d, mk_info1(d, ep, mps, 0, 1), mk_info2(d, 1), tog_get(hc, d->addr, ep, in), 1, 2000, &ov);
        tog_set(hc, d->addr, ep, in, (ov & TOK_DT) != 0);
        got = n - TOK_LEFT(r == USB_OK ? g_td[hc][0].token : ov);
        if (got < 0 || got > n) got = 0;
        if (in && got) memcpy(p + moved, g_bounce[hc], (uint32_t)got);
        if (r != USB_OK) {
            if (r != USB_ESTALL) clear_tt(h, d, ep, in, 1);
            return (r == USB_ETIMEOUT && moved + got) ? moved + got : r;
        }
        moved += got;
        if (got < n) break;                          /* a short packet is the end */
    } while (moved < len);
    return moved;
}

/* ── pipes: endpoints that are polled ──────────────────────────────── */

/* The tree: frame f starts at the idle queue head for f mod 8, that one
   leads to f mod 4, f mod 2, and the one that is in every frame. */
static int skel_at(int level, int phase)            /* level 3: every 8 ms ... 0: every ms */
{
    static const uint8_t base[4] = { 14, 12, 8, 0 };
    return base[level] + phase;
}
static void skel_build(int hc)
{
    for (int l = 3; l >= 0; l--)
        for (int p = 0; p < (1 << l); p++) {
            qh_t *q = &g_skel[hc][skel_at(l, p)];
            memset((void *)q, 0, sizeof *q);
            q->hlink = l ? (pa(&g_skel[hc][skel_at(l - 1, p & ((1 << (l - 1)) - 1))]) | L_QH) : L_T;
            q->info1 = (2u << 12) | (64u << 16);
            q->info2 = (1u << 30) | 1u;             /* a mask of 0 is not allowed in this list */
            q->next = q->alt = L_T;
            q->token = TOK_HALTED;                  /* never does anything */
        }
    for (int f = 0; f < 1024; f++) g_frames[hc][f] = pa(&g_skel[hc][skel_at(3, f & 7)]) | L_QH;
}

/* A place in the tree where the fewest others are: the mouse and the
   keyboard behind one hub should not ask it for the same microframe. A
   split starts in microframe 0..3, because its answer is collected two to
   four later and must fit in the same frame. */
static void pipe_place(pipe_t *p)
{
    int best = 1 << 30;
    int per = 1 << p->level, lo = p->split ? 0 : 4;
    for (int ph = 0; ph < per; ph++)
        for (int u = lo; u < lo + 4; u++) {
            int worst = 0, all = 0;
            for (int f = ph; f < 8; f += per) {
                int here = 0;
                for (int i = 0; i < EHCI_PIPES; i++) {
                    const pipe_t *o = &g_pipe[i];
                    if (!o->used || o == p || !o->periodic || o->hc != p->hc) continue;
                    if ((f & ((1 << o->level) - 1)) != o->phase) continue;
                    all++;
                    if (o->uframe == u) here++;
                }
                if (here > worst) worst = here;
            }
            if (worst * 100 + all < best) { best = worst * 100 + all; p->phase = (uint8_t)ph; p->uframe = (uint8_t)u; }
        }
}

static int pipe_open(ehci_t *x, int hc, const usb_dev_t *d, uint8_t ep, int mps)
{
    int i, attr = USB_EP_BULK, interval = 1;
    pipe_t *p;
    qh_t   *q;

    for (i = 0; i < d->nep; i++)
        if (d->ep[i].addr == (uint8_t)((ep & 15) | 0x80)) { attr = d->ep[i].attr; interval = d->ep[i].interval; if (!mps) mps = d->ep[i].mps; }
    for (i = 0; i < EHCI_PIPES && g_pipe[i].used; i++) ;
    if (i == EHCI_PIPES) return USB_ENOMEM;
    p = &g_pipe[i]; q = &g_pqh[i];
    memset(p, 0, sizeof *p);
    p->used = 1; p->hc = (uint8_t)hc; p->addr = d->addr; p->ep = ep & 15;
    p->periodic = attr == USB_EP_INTR;
    p->split = d->speed != USB_SPEED_HIGH;

    memset(g_ptd[i], 0, sizeof g_ptd[i]);
    g_ptd[i][0].next = g_ptd[i][0].alt = g_ptd[i][1].next = g_ptd[i][1].alt = L_T;

    if (p->periodic) {
        uint32_t info2 = mk_info2(d, 1 + ((mps >> 11) & 3));
        int ms = p->split ? interval : (interval > 4 ? 1 << ((interval > 7 ? 7 : interval) - 4) : 1);
        while (p->level < 3 && (2 << p->level) <= ms) p->level++;
        pipe_place(p);
        info2 |= 1u << p->uframe;
        if (p->split) info2 |= (0x1Cu << p->uframe) << 8;
        qh_load(q, mk_info1(d, ep, mps, 0, 0), info2, &g_ptd[i][0], tog_get(hc, d->addr, ep, 1));
        {
            qh_t *s = &g_skel[hc][skel_at(p->level, p->phase)];
            q->hlink = s->hlink;
            barrier();
            s->hlink = pa(q) | L_QH;
            barrier();
        }
        if (!x->periodic_on) {
            wr(x, OP_CMD, rd(x, OP_CMD) | CMD_PSE);
            wait_reg(x, OP_STS, STS_PSS, STS_PSS, 20);
            x->periodic_on = 1;
        }
    } else {
        qh_load(q, mk_info1(d, ep, mps, 0, 1), mk_info2(d, 1), &g_ptd[i][0], tog_get(hc, d->addr, ep, 1));
        async_link(x, hc, q);
    }
    return i;
}

static void pipe_close(int i)
{
    pipe_t *p = &g_pipe[i];
    qh_t   *q = &g_pqh[i];
    ehci_t *x = &g_e[p->hc];

    if (!p->used) return;
    if (p->periodic) {
        volatile uint32_t *link = &g_skel[p->hc][skel_at(p->level, p->phase)].hlink;
        for (int guard = 0; guard < EHCI_PIPES + SKEL_N && !(*link & L_T); guard++) {
            qh_t *n = (qh_t *)(uintptr_t)(*link & ~31u);
            if (n == q) { *link = q->hlink; break; }
            link = &n->hlink;
        }
        barrier();
        /* It is let go of when the frame it was seen in is over. */
        {
            uint32_t f = rd(x, OP_FRINDEX) >> 3;
            for (int n = 0; n < 5 && (((rd(x, OP_FRINDEX) >> 3) - f) & 0x7FFu) < 2u; n++) sleep_ms(1);
        }
    } else {
        async_unlink(x, p->hc, q);
    }
    tog_set(p->hc, p->addr, p->ep, 1, (q->token & TOK_DT) != 0);
    p->used = 0;
}

static void pipes_close(int hc, int addr)            /* addr -1: all of them */
{
    for (int i = 0; i < EHCI_PIPES; i++)
        if (g_pipe[i].used && g_pipe[i].hc == hc && (addr < 0 || g_pipe[i].addr == addr)) pipe_close(i);
}

/* One transfer waiting, always. The queue head rests on a qTD that is not
   active; that one is filled in, with the other as the next to rest on,
   and made active LAST. The queue head itself, which the controller may
   be writing to, is not touched. */
static void pipe_arm(int i, int len)
{
    pipe_t *p = &g_pipe[i];
    qtd_t *t = &g_ptd[i][p->cur], *o = &g_ptd[i][p->cur ^ 1];
    uint32_t a = pa(g_pbuf[i]);

    o->token = 0; o->next = o->alt = L_T;
    t->alt = L_T;
    for (int k = 0; k < 5; k++) { t->buf[k] = k ? (a & ~4095u) + 4096u * (uint32_t)k : a; t->bufhi[k] = 0; }
    t->next = pa(o);
    barrier();
    t->token = TOK_ACTIVE | TOK_CERR | TOK_PID_IN | TOK_LEN(len);
    p->want = len;
    p->armed = 1;
}

static int e_intr_poll(usb_hc_t *h, const usb_dev_t *d, uint8_t ep, int in, void *data, int len, int mps)
{
    ehci_t *x = ehci_of(h);
    int hc = h->index, i, r, got;
    pipe_t *p;
    uint32_t k;

    if (!x) return USB_ENODEV;
    if (!in || len <= 0 || len > EHCI_ABUF_SZ) return USB_EPARAM;
    i = pipe_find(hc, d->addr, ep);
    if (i < 0) {
        i = pipe_open(x, hc, d, ep, mps);
        if (i < 0) return i;
    }
    p = &g_pipe[i];
    if (!p->armed) {
        if (p->errs && !after(get_ticks(), p->retry_at)) return 0;
        pipe_arm(i, len);
        return 0;
    }
    k = g_ptd[i][p->cur].token;
    if (k & TOK_ACTIVE) return 0;                    /* nothing yet: the usual answer */
    barrier();

    if (k & TOK_HALTED) {
        /* The queue head stopped with it. Take it out, and start again a
           little later: a device that was just pulled out fails like this
           until the port is looked at. */
        uint8_t errs = p->errs < 5 ? (uint8_t)(p->errs + 1) : 5;
        r = tok_err(k);
        pipe_close(i);
        if (r != USB_ESTALL && !p->periodic) clear_tt(h, d, ep, 1, 1);
        i = pipe_open(x, hc, d, ep, mps);
        if (i >= 0) { g_pipe[i].errs = errs; g_pipe[i].retry_at = get_ticks() + (1u << errs); }
        if (errs == 1) klog(KLOG_WARN, "EHCI hc%u addr %u ep %2x: transfer failed (%d)", (uint32_t)hc, (uint32_t)d->addr, (uint32_t)(ep & 15) | 0x80u, r);
        return r;
    }
    got = p->want - TOK_LEFT(k);
    if (got < 0) got = 0;
    if (got > len) got = len;
    if (data && got) memcpy(data, g_pbuf[i], (uint32_t)got);
    p->errs = 0;
    p->cur ^= 1;
    pipe_arm(i, len);
    return got;
}

/* The one that waits. Interrupt IN goes through the periodic list, since
   that is where a hub expects it; OUT, which next to nothing uses, is sent
   like bulk. */
static int e_intr(usb_hc_t *h, const usb_dev_t *d, uint8_t ep, int in, void *data, int len, int mps)
{
    if (!in) return e_bulk(h, d, ep, 0, data, len, mps);
    for (int ms = 0; ms < 1000; ms++) {
        int r = e_intr_poll(h, d, ep, 1, data, len, mps);
        if (r) return r;
        sleep_ms(1);
    }
    return USB_ETIMEOUT;
}

static void e_reset_toggle(usb_hc_t *h, const usb_dev_t *d, uint8_t ep, int in)
{
    int i;
    if (!ehci_of(h)) return;
    if (in && (i = pipe_find(h->index, d->addr, ep)) >= 0) pipe_close(i);
    tog_set(h->index, d->addr, ep, in, 0);
}

/* A new configuration or setting: its endpoints start at DATA0. The ones
   marked keep are another driver's and run on. */
static int e_configure(usb_hc_t *h, usb_dev_t *d)
{
    for (int i = 0; i < d->nep; i++)
        if (!d->ep[i].keep) e_reset_toggle(h, d, d->ep[i].addr & 15, d->ep[i].addr & 0x80);
    return USB_OK;
}

static void e_detach(usb_hc_t *h, const usb_dev_t *d)
{
    if (!ehci_of(h)) return;
    pipes_close(h->index, d->addr);
    memset(&g_tog[h->index][(d->addr & 127) * 4], 0, 4);
}
static void e_release_all(usb_hc_t *h)
{
    if (!ehci_of(h)) return;
    pipes_close(h->index, -1);
    memset(g_tog[h->index], 0, sizeof g_tog[h->index]);
}

/* ── ports ─────────────────────────────────────────────────────────── */

/* Three of PORTSC's bits are cleared by writing a 1, so what was read is
   never written back as it is. */
static void portsc_write(const ehci_t *x, int p, uint32_t clear, uint32_t set)
{
    wr(x, OP_PORTSC(p), (rd(x, OP_PORTSC(p)) & ~(PORT_W1C | clear)) | set);
}
static int e_port_count(usb_hc_t *h) { ehci_t *x = ehci_of(h); return x ? x->nports : 0; }
/* A port that a companion has is empty here. */
static int e_port_connected(usb_hc_t *h, int p)
{
    ehci_t *x = ehci_of(h);
    if (!x || p < 0 || p >= x->nports) return 0;
    return (rd(x, OP_PORTSC(p)) & (PORT_CCS | PORT_OWNER)) == PORT_CCS;
}
static int e_port_changed(usb_hc_t *h, int p)
{
    ehci_t *x = ehci_of(h);
    if (!x || p < 0 || p >= x->nports) return 0;
    return (rd(x, OP_PORTSC(p)) & PORT_CSC) != 0;
}
static void e_port_ack(usb_hc_t *h, int p)
{
    ehci_t *x = ehci_of(h);
    if (x && p >= 0 && p < x->nports && (rd(x, OP_PORTSC(p)) & PORT_CSC)) portsc_write(x, p, 0, PORT_CSC);
}

/* Hand a port to the slower controller beside this one. It comes back by
   itself when the device is unplugged. */
static int e_give_away(usb_hc_t *h, int p)
{
    ehci_t *x = ehci_of(h);
    if (!x || p < 0 || p >= x->nports || !x->ncc) return 0;
    portsc_write(x, p, PORT_PED, PORT_OWNER);
    return 1;
}
static int slow_device(usb_hc_t *h, int p, const char *what)
{
    if (e_give_away(h, p)) {
        klog(KLOG_INFO, "EHCI hc%u port %u: a %s device, for the USB 1 controller beside it", (uint32_t)h->index, (uint32_t)p, what);
        return USB_EMOVED;
    }
    klog(KLOG_WARN, "EHCI hc%u port %u: a %s device, and no USB 1 controller to take it", (uint32_t)h->index, (uint32_t)p, what);
    return USB_ENODEV;
}

static int e_attach(usb_hc_t *h, int p, usb_dev_t *out)
{
    ehci_t *x = ehci_of(h);
    uint32_t v;
    int r;

    if (!x || !e_port_connected(h, p)) return USB_ENODEV;
    v = rd(x, OP_PORTSC(p));
    /* D- high before the reset is a low speed device: the only thing that
       can be said without one. */
    if (!(v & PORT_PED) && PORT_LINE(v) == 1) return slow_device(h, p, "low speed");

    portsc_write(x, p, PORT_PED, PORT_RESET);
    sleep_ms(50);
    portsc_write(x, p, PORT_RESET, 0);
    if (!wait_reg(x, OP_PORTSC(p), PORT_RESET, 0, 10)) return USB_ETIMEOUT;
    sleep_ms(2);
    v = rd(x, OP_PORTSC(p));
    portsc_write(x, p, 0, PORT_CSC | PORT_PEDC);
    if (!(v & PORT_CCS)) return USB_ENODEV;
    /* The controller enables the port only when the device answered the
       reset in high speed. */
    if (!(v & PORT_PED)) return slow_device(h, p, "full speed");
    sleep_ms(20);

    r = usb_first_contact(h, USB_SPEED_HIGH, 0, 0, out);
    if (r == USB_OK) out->slot = out->addr;           /* see mk_info2() */
    return r;
}

static int e_attach_path(usb_hc_t *h, int rootport, uint32_t route, uint8_t speed,
                         uint32_t tt_slot, uint8_t tt_port, usb_dev_t *out)
{
    int r;
    (void)rootport; (void)route;
    if (!ehci_of(h)) return USB_ENODEV;
    if (speed != USB_SPEED_HIGH && !tt_slot) return USB_EPARAM;
    r = usb_first_contact(h, speed, tt_slot, tt_port, out);
    if (r == USB_OK) out->slot = out->addr;
    return r;
}

static const usb_hc_ops_t EHCI_OPS = {
    .name           = "EHCI",
    .port_count     = e_port_count,
    .port_connected = e_port_connected,
    .port_changed   = e_port_changed,
    .port_ack_change= e_port_ack,
    .give_away      = e_give_away,
    .release_all    = e_release_all,
    .attach         = e_attach,
    .attach_path    = e_attach_path,
    .detach         = e_detach,
    .control        = e_control,
    .bulk           = e_bulk,
    .intr           = e_intr,
    .reset_toggle   = e_reset_toggle,
    .intr_poll      = e_intr_poll,
    .configure      = e_configure,
};

/* ── bringing one up ───────────────────────────────────────────────── */

/* The BIOS has the controller, for its own keyboard driver. Ask for it,
   give it a second, and take it if there is no answer; then switch off
   the interrupts it would still answer. After this its pretend PS/2
   keyboard is gone, and usb/hid.c has to drive the real one: that is why
   this file is not used at all with `nousbkbd` (see usb_init()). */
static int take_from_bios(const pci_dev_t *p, uint32_t hcc)
{
    uint8_t off = (uint8_t)(hcc >> 8);
    int how = 0;
    for (int guard = 0; off >= 0x40 && guard < 16; guard++) {
        uint32_t cap = pci_cfg_read32(p->bus, p->dev, p->fn, off);
        if ((cap & 0xFF) == 1) {
            how = 1;
            if (cap & LEG_BIOS) {
                pci_cfg_write32(p->bus, p->dev, p->fn, off, cap | LEG_OS);
                for (int i = 0; i < 100 && (cap & LEG_BIOS); i++) {
                    sleep_ms(10);
                    cap = pci_cfg_read32(p->bus, p->dev, p->fn, off);
                }
                how = 2;
                if (cap & LEG_BIOS) {
                    pci_cfg_write32(p->bus, p->dev, p->fn, off, (cap & ~LEG_BIOS) | LEG_OS);
                    how = 3;
                }
            }
            pci_cfg_write32(p->bus, p->dev, p->fn, (uint8_t)(off + 4), 0xE0000000u);   /* no SMIs, the old ones answered */
        }
        off = (uint8_t)(cap >> 8);
    }
    return how;
}

/* AMD's SB600 and the first SB700s lose devices without this bit. The
   chipset's age is the revision of its SMBus device. */
static void amd_fix(const pci_dev_t *p)
{
    const pci_dev_t *smb;
    uint8_t rev;
    if (p->vendor != 0x1002 || (p->device != 0x4386 && p->device != 0x4396)) return;
    smb = pci_find_id(0x1002, 0x4385);
    if (!smb) return;
    rev = (uint8_t)pci_cfg_read32(smb->bus, smb->dev, smb->fn, 0x08);
    if (!((rev >= 0x10 && rev <= 0x1F) || rev == 0x3A || rev == 0x3B)) return;
    pci_cfg_write32(p->bus, p->dev, p->fn, 0x50, pci_cfg_read32(p->bus, p->dev, p->fn, 0x50) | (1u << 27));   /* 0x53, bit 3 */
    klog(KLOG_INFO, "EHCI: AMD SB600/SB700 workaround on");
}

static const char *start(ehci_t *x, int hc, const pci_dev_t *p, uint32_t bar)
{
    uint32_t caplen = mmio_read8(bar, CAP_LENGTH), hcs, hcc;

    if (caplen < 0x0C || caplen > 0x80) return "CAPLENGTH makes no sense; not an EHCI at this address";
    hcs = mmio_read32(bar, CAP_HCSPARAMS);
    hcc = mmio_read32(bar, CAP_HCCPARAMS);
    x->op = bar + caplen;
    x->nports = (uint8_t)(hcs & 15u);
    x->ncc = (uint8_t)((hcs >> 12) & 15u);
    if (!x->nports) return "it reports no ports";

    x->bios = (uint8_t)take_from_bios(p, hcc);
    amd_fix(p);

    wr(x, OP_INTR, 0);
    wr(x, OP_CMD, rd(x, OP_CMD) & ~(CMD_RS | CMD_ASE | CMD_PSE | CMD_IAAD));
    wait_reg(x, OP_STS, STS_HALTED, STS_HALTED, 50);
    wr(x, OP_CMD, CMD_HCRESET);
    if (!wait_reg(x, OP_CMD, CMD_HCRESET, 0, 250)) return "it did not come out of reset";

    memset((void *)&g_head[hc], 0, sizeof g_head[hc]);
    g_head[hc].hlink = pa(&g_head[hc]) | L_QH;
    g_head[hc].info1 = (1u << 15) | (2u << 12) | (64u << 16);   /* H: the ring starts here */
    g_head[hc].info2 = 1u << 30;
    g_head[hc].next = g_head[hc].alt = L_T;
    g_head[hc].token = TOK_HALTED;
    skel_build(hc);
    barrier();

    if (hcc & 1u) wr(x, OP_SEGMENT, 0);              /* everything is below 4 GB */
    wr(x, OP_INTR, 0);
    wr(x, OP_PERIODIC, pa(g_frames[hc]));
    wr(x, OP_ASYNC, pa(&g_head[hc]));
    wr(x, OP_STS, STS_W1C);
    wr(x, OP_CMD, CMD_ITC_1MS | CMD_RS);
    if (!wait_reg(x, OP_STS, STS_HALTED, 0, 50)) return "it did not start running";
    wr(x, OP_CONFIGFLAG, 1);                         /* the ports are ours first */
    (void)rd(x, OP_CONFIGFLAG);
    if (hcs & (1u << 4)) for (int i = 0; i < x->nports; i++) portsc_write(x, i, 0, PORT_PP);
    return 0;
}

int ehci_hc_register(void)
{
    static const char *const hand[4] = { "no BIOS to take it from", "the BIOS was not using it",
                                         "taken from the BIOS", "the BIOS did not let go, taken anyway" };
    int reg = 0;

    memset(g_e, 0, sizeof g_e); memset(g_pipe, 0, sizeof g_pipe); memset(g_tog, 0, sizeof g_tog);
    g_ne = 0;
    for (int n = 0; g_ne < EHCI_MAX_HC; n++) {
        const pci_dev_t *p = pci_find_class(PCI_CLASS_SERIAL, PCI_SUB_USB, PCI_PROGIF_EHCI, n);
        uint32_t bar, hi = 0;
        const char *why;
        ehci_t *x = &g_e[g_ne];
        if (!p) break;
        bar = pci_bar_mem64(p, 0, &hi);
        if (!bar || hi) {
            klog(KLOG_WARN, "EHCI %2x:%2x.%u: no registers that can be reached", (uint32_t)p->bus, (uint32_t)p->dev, (uint32_t)p->fn);
            continue;
        }
        pci_set_d0(p, sleep_ms);
        pci_enable(p, 1);
        memset(x, 0, sizeof *x);
        why = start(x, g_ne, p, bar);
        if (why) {
            klog(KLOG_WARN, "EHCI %2x:%2x.%u at %8x: %s", (uint32_t)p->bus, (uint32_t)p->dev, (uint32_t)p->fn, bar, why);
            continue;
        }
        x->valid = 1;
        klog(KLOG_OK, "EHCI %2x:%2x.%u at %8x, %u ports, %u companion(s)", (uint32_t)p->bus, (uint32_t)p->dev, (uint32_t)p->fn,
             bar, (uint32_t)x->nports, (uint32_t)x->ncc);
        klog(x->bios == 3 ? KLOG_WARN : KLOG_INFO, "EHCI hc%u: %s", (uint32_t)g_ne, hand[x->bios]);
        if (usb_register_hc(&EHCI_OPS, g_ne, bar, USB_HC_EHCI) >= 0) reg++;
        g_ne++;
    }
    /* A device has to be seen on its port again after the reset, and that
       takes the 100 ms the USB specification gives it. */
    if (reg) sleep_ms(120);
    return reg;
}

/* drivers/uhci.c: with this driver running, the ports are not its to take */
int ehci_active(void) { return g_ne > 0; }

/* For `usb -v` */
uint32_t ehci_portsc_raw(int idx, int port)
{
    if (idx < 0 || idx >= g_ne || !g_e[idx].valid || port < 0 || port >= g_e[idx].nports) return 0;
    return rd(&g_e[idx], OP_PORTSC(port));
}

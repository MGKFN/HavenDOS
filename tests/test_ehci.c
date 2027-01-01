/* test_ehci.c -- usb/ehci_hc.c against an EHCI that walks its schedules.
 * v0.9.21.9.
 *
 * QEMU has an EHCI, and harness/ehci_09219.py uses it. What QEMU does not
 * have is a HIGH SPEED HUB, so it can't show the PC this driver was written
 * for: on Intel boards from 2009 to 2013 every socket is behind one, and a
 * mouse is reached with split transactions or not at all.
 *
 * So the controller below reads the queue heads the driver built and does
 * with them what the EHCI specification says: a periodic list that is met
 * by the microframe, a start-split in the S-mask's microframe and the
 * complete-splits in the C-mask's, a queue head overlay that keeps the data
 * toggle, a ring that is let go of only at the doorbell. The devices check
 * what a device would: the toggle of every packet, its length, its address,
 * and whether a slow one was spoken to through the right hub and port.
 *
 * It was written by the author of the driver, from the same specification.
 * A misreading would be in both; what it finds is the rest.
 *
 * usb/core.c and usb/hub.c are the real ones.
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdlib.h>

static int total, fails;
static void head(const char *s){ printf("\n  %s\n", s); }
static void ck(const char *what, int ok, long got){
    total++;
    if(ok) printf("    ok   %s\n", what);
    else { fails++; printf("    FAIL %-60s got %ld\n", what, got); }
}

#define MMIO_H
#include "../include/types.h"
static uint32_t mmio_read32(uint32_t base, uint32_t off);
static uint8_t  mmio_read8(uint32_t base, uint32_t off);
static void     mmio_write32(uint32_t base, uint32_t off, uint32_t v);

#include "../include/usb.h"
#include "../include/pci.h"

static char g_log[64][160]; static int g_nlog;
void klog(int lvl, const char *fmt, ...)
{
    /* the kernel's %2x is two digits with the zero; only words are looked for */
    va_list ap; (void)lvl;
    va_start(ap, fmt); vsnprintf(g_log[g_nlog++ % 64], 160, fmt, ap); va_end(ap);
}
static int said(const char *w){ for(int i = 0; i < 64; i++) if(strstr(g_log[i], w)) return 1; return 0; }

int uhci_hc_register(void){ return 0; }
int xhci_hc_register(void){ return 0; }
const char *xhci_attach_why(void){ return ""; }
static int want_ehci = 1;
int usb_ehci_wanted(void){ return want_ehci; }
#include "kpollguard.inc"

/* ── PCI ─────────────────────────────────────────────────────────────── */
#define BAR  0xF0000000u
static uint32_t cfg[64];
static int bios_stubborn, bios_smi_on;
static const pci_dev_t PCI_EHCI = { 0, 0x1D, 0, 0x8086, 0x1C26, 0x0C, 0x03, 0x20, 11, { BAR } };
const pci_dev_t *pci_find_class(uint8_t c, uint8_t s, uint8_t p, int n){ (void)c; (void)s; return p == 0x20 && n == 0 ? &PCI_EHCI : 0; }
const pci_dev_t *pci_find_id(uint16_t v, uint16_t d){ (void)v; (void)d; return 0; }
uint32_t pci_bar_mem64(const pci_dev_t *d, int n, uint32_t *hi){ (void)n; if(hi) *hi = 0; return d->bar[0]; }
void pci_enable(const pci_dev_t *d, int m){ (void)d; (void)m; }
int  pci_set_d0(const pci_dev_t *d, void (*f)(uint32_t)){ (void)d; (void)f; return 0; }
uint32_t pci_cfg_read32(uint8_t b, uint8_t d, uint8_t f, uint8_t r){ (void)b; (void)d; (void)f; return cfg[r / 4]; }
void pci_cfg_write32(uint8_t b, uint8_t d, uint8_t f, uint8_t r, uint32_t v)
{
    (void)b; (void)d; (void)f;
    if(r == 0x68 && (v & (1u << 24)) && !bios_stubborn) v &= ~(1u << 16);     /* asked, and it lets go */
    cfg[r / 4] = v;
    if(r == 0x6C) bios_smi_on = (v & 0x1F) != 0;
}

/* ── devices ─────────────────────────────────────────────────────────── */
enum { NONE, HUB, MOUSE, STICK };
typedef struct {
    int      kind, speed, at, port;      /* at: 0 = the controller, else 1 + index of the hub */
    int      addr, newaddr, conf;
    uint8_t  setup[8]; int have, done; const uint8_t *ans; int anslen;
    int      tog[16][2];
    int      dead, stall_bulk;
    /* a hub */
    uint16_t pst[4], pch[4];
    /* a mouse */
    uint8_t  rep[4]; int fresh;
    /* a stick: what is written comes back */
    uint8_t  data[70000]; int in, out;
    int      ssplit, sframe, suf;
} sdev_t;
static sdev_t D[6];
static int   bad_tog, bad_split, bad_len, seen_split_ctl, seen_split_int, hs_direct, tt_stuck, tt_cleared;
static int   int_uframe[6];

static const uint8_t DD[4][18] = { {0},
    { 18,1, 0,2, 9,0,1, 64, 0x87,0x80, 0x24,0x00, 0,0, 0,0,0, 1 },            /* 8087:0024, Intel's rate matching hub */
    { 18,1, 0,2, 0,0,0, 8,  0x11,0x11, 0x22,0x22, 0,1, 0,0,0, 1 },
    { 18,1, 0,2, 0,0,0, 64, 0x81,0x07, 0x67,0x55, 0,1, 0,0,0, 1 } };
static const uint8_t CD_HUB[]   = { 9,2,25,0,1,1,0,0xE0,0, 9,4,0,0,1,9,0,0,0, 7,5,0x81,3,1,0,12 };
static const uint8_t CD_MOUSE[] = { 9,2,34,0,1,1,0,0xA0,50, 9,4,0,0,1,3,1,2,0, 9,0x21,0x11,1,0,1,0x22,52,0, 7,5,0x81,3,4,0,10 };
static const uint8_t CD_STICK[] = { 9,2,32,0,1,1,0,0x80,50, 9,4,0,0,2,0xFF,0,0,0, 7,5,0x01,2,0,2,0, 7,5,0x82,2,0,2,0 };
static const uint8_t HD[] = { 9, 0x29, 4, 0x09, 0, 50, 0, 0, 0xFF };

static uint32_t portsc[2];
static uint32_t r_cmd, r_sts, r_intr, r_frindex, r_periodic, r_async, r_config, hcs;
static int stuck_reset, companions;

static void plug(int i, int kind, int speed, int at, int port)
{
    memset(&D[i], 0, sizeof D[i]);
    D[i].kind = kind; D[i].speed = speed; D[i].at = at; D[i].port = port;
    if(at) { D[at - 1].pst[port] |= 1; D[at - 1].pch[port] |= 1; if(speed == USB_SPEED_LOW) D[at - 1].pst[port] |= 0x200; if(speed == USB_SPEED_HIGH) D[at - 1].pst[port] |= 0x400; }
    else portsc[port] = 0x1000 | 3 | (speed == USB_SPEED_LOW ? 1u << 10 : 2u << 10);
}
static void unplug(int i)
{
    if(D[i].at) { D[D[i].at - 1].pst[D[i].port] &= 0x100; D[D[i].at - 1].pch[D[i].port] |= 1; }
    else portsc[D[i].port] = 0x1000 | 2;
    D[i].kind = NONE;
}
static int reachable(const sdev_t *d)
{
    if(d->kind == NONE || d->dead) return 0;
    if(!d->at) return (portsc[d->port] & 0x2004) == 4;            /* enabled, and not the companion's */
    return (D[d->at - 1].pst[d->port] & 2) && reachable(&D[d->at - 1]);
}

/* one packet to a device. >= 0: bytes; else */
#define NAK   (-1)
#define STALL (-2)
#define QUIET (-3)
static int ctl_in(sdev_t *d)
{
    uint8_t *s = d->setup; int v = s[2] | s[3] << 8, w = s[4] | s[5] << 8;
    static uint8_t st[4];
    d->ans = 0; d->anslen = 0;
    if(s[0] == 0x80 && s[1] == 6 && s[3] == 1) { d->ans = DD[d->kind]; d->anslen = 18; return 0; }
    if(s[0] == 0x80 && s[1] == 6 && s[3] == 2) {
        d->ans = d->kind == HUB ? CD_HUB : d->kind == MOUSE ? CD_MOUSE : CD_STICK;
        d->anslen = d->kind == HUB ? sizeof CD_HUB : d->kind == MOUSE ? sizeof CD_MOUSE : sizeof CD_STICK;
        return 0;
    }
    if(d->kind == HUB && s[0] == 0xA0 && s[1] == 6 && s[3] == 0x29) { d->ans = HD; d->anslen = sizeof HD; return 0; }
    if(d->kind == HUB && s[0] == 0xA3 && s[1] == 0 && w >= 1 && w <= 4) {
        st[0] = (uint8_t)d->pst[w-1]; st[1] = (uint8_t)(d->pst[w-1] >> 8); st[2] = (uint8_t)d->pch[w-1]; st[3] = 0;
        d->ans = st; d->anslen = 4; return 0;
    }
    (void)v; return STALL;
}
static int ctl_out(sdev_t *d)
{
    uint8_t *s = d->setup; int v = s[2] | s[3] << 8, w = s[4] | s[5] << 8;
    if(s[0] == 0 && s[1] == 5) { d->newaddr = v; return 0; }
    if(s[0] == 0 && s[1] == 9) { d->conf = v; for(int e = 1; e < 16; e++) d->tog[e][0] = d->tog[e][1] = 0; return 0; }
    if(s[0] == 2 && s[1] == 1) { d->tog[w & 15][w >> 7] = 0; d->stall_bulk = 0; return 0; }
    if(d->kind == HUB && s[0] == 0x23 && s[1] == 8) { tt_stuck = 0; tt_cleared++; return 0; }
    if(d->kind == HUB && s[0] == 0x23 && s[1] == 3 && w >= 1 && w <= 4) {
        if(v == 8) d->pst[w-1] |= 0x100;
        if(v == 4 && (d->pst[w-1] & 1)) {
            d->pst[w-1] |= 2; d->pch[w-1] |= 0x10;
            for(int i = 0; i < 6; i++) if(D[i].kind && D[i].at && &D[D[i].at-1] == d && D[i].port == w-1) { D[i].addr = 0; D[i].conf = 0; memset(D[i].tog, 0, sizeof D[i].tog); }
        }
        return 0;
    }
    if(d->kind == HUB && s[0] == 0x23 && s[1] == 1 && w >= 1 && w <= 4) { if(v >= 16) d->pch[w-1] &= (uint16_t)~(1u << (v - 16)); return 0; }
    if(s[0] == 0x21) return 0;                                      /* SET_IDLE and the like */
    return STALL;
}
static int packet(sdev_t *d, int ep, int pid, uint8_t *b, int n, int tog)
{
    if(ep == 0) {
        if(pid == 2) {
            if(n != 8 || tog) bad_tog++;
            memcpy(d->setup, b, 8); d->have = 1; d->done = 0; d->tog[0][0] = d->tog[0][1] = 1;
            return (d->setup[0] & 0x80) ? (ctl_in(d) == STALL ? (d->have = 2, 8) : 8) : (d->have = 1, 8);
        }
        if(!d->have) return STALL;
        if(d->have == 2) return STALL;
        int in = d->setup[0] & 0x80, wl = d->setup[6] | d->setup[7] << 8;
        if((pid == 1) == !!in && wl) {                              /* the data */
            if(tog != d->tog[0][pid]) bad_tog++;
            d->tog[0][pid] ^= 1;
            int left = (d->anslen < wl ? d->anslen : wl) - d->done;
            if(!in) { d->done += n; return n; }
            if(left > n) left = n;
            if(left < 0) left = 0;
            memcpy(b, d->ans + d->done, (size_t)left); d->done += left;
            return left;
        }
        if(tog != 1 || n) bad_tog++;                                /* the status, always DATA1 and empty */
        if(!in && ctl_out(d) == STALL) return STALL;
        d->have = 0;
        if(d->newaddr) { d->addr = d->newaddr; d->newaddr = 0; }
        return 0;
    }
    if(!d->conf) return STALL;
    if(d->kind == HUB && ep == 1 && pid == 1) {
        uint8_t m = 0; for(int i = 0; i < 4; i++) if(d->pch[i]) m |= (uint8_t)(2 << i);
        if(!m) return NAK;
        if(tog != d->tog[1][1]) bad_tog++;
        d->tog[1][1] ^= 1; b[0] = m; return 1;
    }
    if(d->kind == MOUSE && ep == 1 && pid == 1) {
        if(!d->fresh) return NAK;
        if(tog != d->tog[1][1]) bad_tog++;
        d->tog[1][1] ^= 1; d->fresh = 0; memcpy(b, d->rep, 4); return 4;
    }
    if(d->kind == STICK && (ep == 1 || ep == 2)) {
        if(d->stall_bulk) return STALL;
        if(pid == 1 && d->out == d->in) return NAK;
        if(tog != d->tog[ep][pid]) bad_tog++;
        d->tog[ep][pid] ^= 1;
        if(pid == 0) { memcpy(d->data + d->in, b, (size_t)n); d->in += n; return n; }
        int k = d->in - d->out; if(k > n) k = n;
        memcpy(b, d->data + d->out, (size_t)k); d->out += k; return k;
    }
    return STALL;
}

/* ── the controller ──────────────────────────────────────────────────── */
static volatile uint32_t *W(uint32_t a){ return (volatile uint32_t *)(uintptr_t)a; }
/* word numbers in a queue head: 0 link 1 info1 2 info2 3 cur 4 next 5 alt 6 token 7.. buffers */
static uint32_t bufaddr(volatile uint32_t *q, int off)
{
    uint32_t a = (q[7] & 4095u) + (uint32_t)off;
    return (q[7 + (a >> 12)] & ~4095u) + (a & 4095u);
}
static void done_td(volatile uint32_t *q, uint32_t tok){ q[6] = tok; W(q[3])[2] = tok; }

/* the overlay takes the next transfer; 0 when there is nothing to do */
static int advance(volatile uint32_t *q)
{
    if(q[6] & 0x80) return 1;
    if(q[6] & 0x40) return 0;
    uint32_t n = q[4];
    if((q[6] >> 16 & 0x7FFF) && !(q[5] & 1)) n = q[5];               /* it ended short */
    if(n & 1) return 0;
    volatile uint32_t *t = W(n & ~31u);
    if(!(t[2] & 0x80)) return 0;
    uint32_t dt = q[6] & (1u << 31);
    q[3] = n & ~31u; q[4] = t[0]; q[5] = t[1]; q[6] = t[2];
    for(int i = 0; i < 5; i++) q[7 + i] = t[3 + i];
    if(!(q[1] & (1u << 14))) q[6] = (q[6] & ~(1u << 31)) | dt;
    return 1;
}

/* One transaction of this queue head. uf < 0: the asynchronous ring. */
static void transact(volatile uint32_t *q, int uf)
{
    uint32_t i1 = q[1], i2 = q[2];
    int addr = i1 & 127, ep = i1 >> 8 & 15, eps = i1 >> 12 & 3, mps = i1 >> 16 & 0x7FF;
    sdev_t *d = 0;
    if(!advance(q)) return;
    uint32_t tok = q[6];
    int pid = tok >> 8 & 3, left = tok >> 16 & 0x7FFF, tog = tok >> 31, n = left < mps ? left : mps, r;
    uint8_t b[1024];

    for(int i = 0; i < 6; i++) if(reachable(&D[i]) && D[i].addr == addr) d = &D[i];
    if(eps == 2) { if(d && d->speed != USB_SPEED_HIGH) { bad_split++; d = 0; } else hs_direct++; }
    else {
        sdev_t *h = d && d->at ? &D[d->at - 1] : 0;
        if(d && (!h || (int)(i2 >> 16 & 127) != h->addr || (int)(i2 >> 23 & 127) != d->port + 1 ||
                 eps != (d->speed == USB_SPEED_LOW ? 1 : 0) || (ep == 0) != !!(i1 & (1u << 27)) || mps > 64)) { bad_split++; d = 0; }
        if(tt_stuck && ep == 0) d = 0;
        if(uf >= 0 && d) {
            /* start in the S-mask's microframe, answer two or more later in the same frame */
            if(i2 >> uf & 1) { d->ssplit = 1; d->sframe = (int)(r_frindex >> 3); d->suf = uf; int_uframe[d - D] = uf; seen_split_int++; return; }
            if(!(i2 >> (8 + uf) & 1) || !d->ssplit) return;
            if(d->sframe != (int)(r_frindex >> 3) || uf < d->suf + 2) { bad_split++; return; }
            d->ssplit = 0;
        } else if(uf < 0) seen_split_ctl++;
    }
    if(mps <= 0 || (d && ep == 0 && mps != DD[d->kind][7] && !(mps == 64 && d->speed == USB_SPEED_HIGH) && mps != 8)) bad_len++;
    if(pid != 1) for(int i = 0; i < n; i++) b[i] = *(uint8_t *)(uintptr_t)bufaddr(q, i);
    r = d ? packet(d, ep, pid, b, n, tog) : QUIET;
    if(r == NAK) return;
    if(r == QUIET) {
        int c = tok >> 10 & 3;
        if(eps != 2 && uf < 0) tt_stuck = 1;          /* a hub's buffers for interrupt traffic are others */
        tok = (tok & ~(3u << 10)) | 8;
        if(c > 1) { q[6] = tok | (uint32_t)(c - 1) << 10; return; }
        done_td(q, (tok & ~0x80u) | 0x40); return;
    }
    if(r == STALL) { done_td(q, (tok & ~0x80u) | 0x40); return; }
    if(pid == 1) for(int i = 0; i < r; i++) *(uint8_t *)(uintptr_t)bufaddr(q, i) = b[i];
    left -= r;
    tok = (tok & 0xFFFFu) | (uint32_t)left << 16 | (uint32_t)(tog ^ 1) << 31;
    { uint32_t a = (q[7] & 4095u) + (uint32_t)r; int k = (int)(a >> 12);         /* the pages move up */
      uint32_t p[5]; for(int i = 0; i < 5; i++) p[i] = i + k < 5 ? q[7 + i + k] : 0;
      for(int i = 0; i < 5; i++) q[7 + i] = p[i]; q[7] = (q[7] & ~4095u) | (a & 4095u); }
    if(left == 0 || (pid == 1 && r < mps)) { done_td(q, tok & ~0x80u); return; }
    q[6] = tok;
}

static int ring_long, uframes;
static void microframe(void)
{
    uframes++;
    if(!(r_cmd & 1)) return;
    r_frindex = (r_frindex + 1) & 0x3FFF;
    int uf = r_frindex & 7;
    if(r_cmd & 0x10) {
        uint32_t l = W(r_periodic)[r_frindex >> 3 & 1023];
        for(int g = 0; !(l & 1) && g < 40; g++) {
            volatile uint32_t *q = W(l & ~31u);
            uint32_t i2 = q[2];
            if(!(i2 & 0xFF)) bad_split++;                            /* not allowed in this list */
            if((i2 >> uf & 1) || ((q[1] >> 12 & 3) != 2 && (i2 >> (8 + uf) & 1))) transact(q, uf);
            l = q[0];
        }
    }
    if((r_cmd & 0x20) && r_async) {
        uint32_t l = r_async; int g = 0;
        do {
            volatile uint32_t *q = W(l & ~31u);
            for(int k = 0; k < 8; k++) transact(q, -1);
            l = q[0];
        } while((l & ~31u) != (r_async & ~31u) && ++g < 64);
        if(g >= 64) ring_long++;
    }
    if(r_cmd & 0x40) { r_cmd &= ~0x40u; r_sts |= 0x20; }
}
static uint32_t now_ms;
uint32_t get_ticks(void){ return now_ms / 10; }
void sleep_ms(uint32_t ms){ for(uint32_t i = 0; i < ms; i++) { now_ms++; for(int u = 0; u < 8; u++) microframe(); } }

static uint8_t mmio_read8(uint32_t b, uint32_t o){ (void)b; return o == 0 ? 0x20 : 0; }
static uint32_t mmio_read32(uint32_t b, uint32_t o)
{
    o += b - BAR;
    if(o == 4) return hcs;
    if(o == 8) return 0x6800;
    switch(o - 0x20) {
    case 0x00: return r_cmd;
    case 0x04: return (r_sts & 0x3F) | (r_cmd & 1 ? 0 : 0x1000) | (r_cmd & 0x10 ? 0x4000 : 0) | (r_cmd & 0x20 ? 0x8000 : 0);
    case 0x08: return r_intr;
    case 0x0C: return r_frindex;
    case 0x14: return r_periodic;
    case 0x18: return r_async;
    case 0x40: return r_config;
    case 0x44: return portsc[0];
    case 0x48: return portsc[1];
    }
    return 0;
}
static int touched;
static void mmio_write32(uint32_t b, uint32_t o, uint32_t v)
{
    o += b - BAR; touched++;
    switch(o - 0x20) {
    case 0x00: if(v & 2) { r_cmd = stuck_reset ? 2 : 0x80000; r_config = 0; } else r_cmd = v; return;
    case 0x04: r_sts &= ~(v & 0x3F); return;
    case 0x08: r_intr = v; return;
    case 0x14: r_periodic = v; return;
    case 0x18: r_async = v; return;
    case 0x40: r_config = v; return;
    case 0x44: case 0x48: {
        int p = (o - 0x64) / 4; uint32_t *q = &portsc[p], was = *q;
        *q = (was & ~(v & 0x2A)) & ~(0x3100u); *q |= v & 0x3100;
        if(!(v & 4)) *q &= ~4u;
        if(v & 0x100) { *q &= ~4u; }
        if((was & 0x100) && !(v & 0x100))
            for(int i = 0; i < 6; i++) if(D[i].kind && !D[i].at && D[i].port == p) {
                D[i].addr = 0; D[i].conf = 0; memset(D[i].tog, 0, sizeof D[i].tog);
                if(D[i].speed == USB_SPEED_HIGH) *q |= 4;
            }
        return; }
    }
}

#include "../usb/core.c"
#include "../usb/hub.c"
#undef PORT_RESET                       /* the hub's; the controller has one too */
#include "../usb/ehci_hc.c"

static void power_on(int ncc)
{
    memset(D, 0, sizeof D); portsc[0] = portsc[1] = 0x1000;
    r_cmd = 0x80000; r_sts = r_intr = r_frindex = r_periodic = r_async = r_config = 0;
    hcs = 2u | 1u << 4 | (uint32_t)ncc << 12; companions = ncc;
    memset(cfg, 0, sizeof cfg); cfg[0x68 / 4] = 0x00010001; cfg[0x6C / 4] = 0x1F; bios_smi_on = 1; bios_stubborn = 0;
    bad_tog = bad_split = bad_len = seen_split_ctl = seen_split_int = hs_direct = tt_stuck = tt_cleared = ring_long = 0;
    memset(g_log, 0, sizeof g_log); g_nlog = 0; stuck_reset = 0; touched = 0; want_ehci = 1;
}
static const usb_dev_t *find(uint16_t vendor, uint16_t product)
{
    for(int i = 0; i < usb_device_count(); i++) { const usb_dev_t *d = usb_device(i); if(d && d->valid && d->vendor == vendor && d->product == product) return d; }
    return 0;
}
static void moves(sdev_t *m, int n){ m->rep[0] = 0; m->rep[1] = (uint8_t)n; m->rep[2] = 7; m->rep[3] = 0; m->fresh = 1; }
static int clean(void){ return !bad_tog && !bad_split && !bad_len && !ring_long; }

int main(void)
{
    uint8_t rep[8];
    printf("test_ehci -- a USB 2 controller, and what is slow behind it\n");
    if((uintptr_t)&g_frames > 0xFFFFFFFFu) { printf("build this with -no-pie\n"); return 1; }

    head("an Intel board of 2011: the sockets are behind a hub in the chipset");
    power_on(0);
    plug(0, HUB, USB_SPEED_HIGH, 0, 0);
    plug(1, MOUSE, USB_SPEED_LOW, 1, 2);
    plug(2, MOUSE, USB_SPEED_LOW, 1, 3);
    int n = usb_init();
    ck("the hub and both mice are found", n == 3, n);
    ck("the BIOS was asked for the controller", (cfg[0x68/4] & (1u << 24)) && !(cfg[0x68/4] & (1u << 16)), cfg[0x68/4]);
    ck("and its interrupts are off", !bios_smi_on, 0);
    ck("the ports were taken from the companions' side", r_config == 1, r_config);
    const usb_dev_t *hub = find(0x8087, 0x0024), *m = find(0x1111, 0x2222);
    ck("the hub is a hub, at high speed", hub && hub->if_class == 9 && hub->speed == USB_SPEED_HIGH, 0);
    ck("the mouse is a mouse, at low speed", m && m->if_class == 3 && m->speed == USB_SPEED_LOW && m->nep == 1, 0);
    ck("its setup went out as split transactions", seen_split_ctl > 10, seen_split_ctl);
    ck("no packet was wrong: toggle, length, hub, port", clean(), bad_tog * 100 + bad_split * 10 + bad_len);
    if(!m || !hub) { printf("\n%d/%d passed\n", total - fails, total); return 1; }
    {
        uint32_t t0 = now_ms; int r = 0;
        const usb_dev_t *m2 = m + 1;
        usb_intr_poll(m, 0x81, 1, rep, 4, 4); usb_intr_poll(m2, 0x81, 1, rep, 4, 4);
        t0 = now_ms;
        for(int i = 0; i < 500; i++) r |= usb_intr_poll(m, 0x81, 1, rep, 4, 4);
        ck("500 looks at a mouse that lies still take no time", r == 0 && now_ms == t0, (long)(now_ms - t0));
        int good = 0, twice = 0;
        for(int i = 1; i <= 40; i++) {
            moves(&D[1], i); if(i & 1) moves(&D[2], i + 100);
            sleep_ms(10);
            memset(rep, 0, sizeof rep);
            if(usb_intr_poll(m, 0x81, 1, rep, 4, 4) == 4 && rep[1] == i && rep[2] == 7) good++;
            if(usb_intr_poll(m, 0x81, 1, rep, 4, 4)) twice++;
            r = usb_intr_poll(m2, 0x81, 1, rep, 4, 4);
            if((i & 1) ? (r != 4 || rep[1] != (uint8_t)(i + 100)) : r != 0) twice++;
        }
        ck("40 movements arrive, each within 10 ms", good == 40, good);
        ck("once, and from the mouse that moved", twice == 0, twice);
        ck("through start- and complete-splits in one frame", seen_split_int > 40 && !bad_split, bad_split);
        ck("with the right toggle every time", !bad_tog, bad_tog);
        ck("two mice don't ask the hub in the same microframe", g_pipe[0].phase != g_pipe[1].phase || int_uframe[1] != int_uframe[2], int_uframe[1]);
    }

    head("unplugged, and plugged in again, behind that hub");
    {
        uint32_t ports = 0, gone = 0;
        int h = usb_hub_changed(&ports);
        sleep_ms(300);
        while((h = usb_hub_changed(&ports)) >= 0) { usb_hub_rescan(h, ports, &gone); sleep_ms(300); }
        ck("nothing is reported when nothing happens", !gone && usb_device_live() == 3, (long)gone);
        unplug(1); sleep_ms(300);
        h = usb_hub_changed(&ports);
        ck("a mouse that is pulled out is noticed", h == 0 && ports == 1u << 2, (long)ports);
        int r = usb_hub_rescan(h, ports, &gone);
        ck("and only that one goes", r == 0 && gone == 2 && usb_device_live() == 2 && usb_device(2) && usb_device(2)->valid, (long)gone);
        int left = 0; for(int i = 0; i < EHCI_PIPES; i++) if(g_pipe[i].used && g_pipe[i].addr == m->addr) left++;
        ck("nothing stays queued for its address", !left, left);
        sleep_ms(300); usb_hub_changed(&ports);
        plug(3, STICK, USB_SPEED_HIGH, 1, 0); plug(1, MOUSE, USB_SPEED_LOW, 1, 2); sleep_ms(300);
        h = usb_hub_changed(&ports);
        ck("two arrive at once", h == 0 && ports == 5, (long)ports);
        r = usb_hub_rescan(h, ports, &gone);
        ck("and both come up", r == 2 && gone == 0 && usb_device_live() == 4, r);
        m = 0; for(int i = 0; i < usb_device_count(); i++) if(usb_device(i)->valid && usb_device(i)->parent_port == 2 && usb_device(i)->parent == 0) m = usb_device(i);
        ck("with an address nobody else has", m && m->addr != (m + 1)->addr && m->addr != hub->addr, 0);
        usb_intr_poll(m, 0x81, 1, rep, 4, 4); moves(&D[1], 9); sleep_ms(10);
        ck("the mouse works again", usb_intr_poll(m, 0x81, 1, rep, 4, 4) == 4 && rep[1] == 9, rep[1]);
        moves(&D[2], 33); sleep_ms(10);
        const usb_dev_t *o = usb_device(2);
        ck("and the other one never stopped", usb_intr_poll(o, 0x81, 1, rep, 4, 4) == 4 && rep[1] == 33, rep[1]);
        ck("still no packet wrong", clean(), bad_tog * 100 + bad_split * 10 + bad_len);

        /* the hub itself fails: an error, not "nothing changed" */
        D[0].dead = 1; gone = 0;
        r = usb_hub_rescan(h, 2, &gone);
        ck("a hub that can't be asked is an error", r < 0 && !gone, r);
        D[0].dead = 0;
        ck("the hub is counted once, and what is behind it", usb_hub_count() == 1 && usb_hub_devices() == 3, usb_hub_count() * 10 + usb_hub_devices());

        head("a device that stops answering");
        D[1].dead = 1;
        uint32_t t0 = now_ms;
        r = usb_control(m, 0x80, 6, 0x100, 0, rep, 8);
        ck("a request to it ends in an error, soon", r < 0 && now_ms - t0 < 1200, (long)(now_ms - t0));
        ck("and the hub is told to forget it", tt_cleared >= 1 && !tt_stuck, tt_cleared);
        ck("so that the mouse beside it can still be asked", usb_control(o, 0x80, 6, 0x100, 0, rep, 8) == 8, 0);
        D[1].dead = 0;
        moves(&D[1], 5); sleep_ms(2000); usb_intr_poll(m, 0x81, 1, rep, 4, 4); sleep_ms(500);
        for(int i = 0; i < 40 && rep[1] != 5; i++) { usb_intr_poll(m, 0x81, 1, rep, 4, 4); sleep_ms(20); }
        ck("and it works again when it is back", rep[1] == 5, rep[1]);
    }

    head("a stick at 480 Mbit");
    {
        const usb_dev_t *s = find(0x0781, 0x5567);
        static uint8_t a[65536] __attribute__((aligned(16))), b[65536];
        ck("it is there", s && s->speed == USB_SPEED_HIGH && s->nep == 2, 0);
        if(s) {
            static const int size[] = { 31, 512, 13, 4096, 1025, 40001, 5000 };
            int bad = 0;
            for(unsigned k = 0; k < sizeof size / sizeof *size; k++) {
                int len = size[k];
                for(int i = 0; i < len; i++) a[3 + i] = (uint8_t)(i * 7 + (i >> 8) + k);
                D[3].in = D[3].out = 0;
                memset(b, 0xEE, sizeof b);
                if(usb_bulk(s, 1, 0, a + 3, len, 512) != len) bad++;
                if(usb_bulk(s, 0x82, 1, b + 1, len, 512) != len) bad++;
                if(memcmp(a + 3, b + 1, (size_t)len) || b[0] != 0xEE || b[1 + len] != 0xEE) bad++;
            }
            ck("31 bytes to 40 KB go out and come back the same", !bad, bad);
            ck("across all of them the toggle is right", !bad_tog, bad_tog);
            D[3].in = D[3].out = 0;
            usb_bulk(s, 1, 0, a, 100, 512);
            ck("an answer shorter than asked ends the transfer", usb_bulk(s, 0x82, 1, b, 512, 512) == 100, 0);
            D[3].stall_bulk = 1;
            ck("a refusal is reported as one", usb_bulk(s, 0x82, 1, b, 13, 512) == USB_ESTALL, 0);
            usb_clear_halt(s, 0x82, 1);
            D[3].in = D[3].out = 0; bad_tog = 0;
            usb_bulk(s, 1, 0, a, 600, 512);
            ck("and after clearing it the stick goes on", usb_bulk(s, 0x82, 1, b, 600, 512) == 600 && !memcmp(a, b, 600), 0);
            ck("from DATA0 on the side that was cleared", bad_tog == 0, bad_tog);
            D[3].in = D[3].out = 0;
            int r = usb_bulk_poll(s, 0x82, 1, b, 2048, 512);
            usb_bulk(s, 1, 0, a, 700, 512); sleep_ms(2);
            ck("a receive that waits is no wait (a network adapter)", r == 0 && usb_bulk_poll(s, 0x82, 1, b, 2048, 512) == 700, r);
        }
    }

    head("the whole bus walked again");
    n = usb_enumerate();
    ck("finds the same four", n == 4, n);
    bad_tog = 0;
    { int used = 0; for(int i = 0; i < EHCI_PIPES; i++) used += g_pipe[i].used; ck("with nothing left over from before", used == 0, used); }

    head("an older board: USB 1 controllers share the sockets");
    power_on(2);
    plug(0, MOUSE, USB_SPEED_LOW, 0, 0);
    plug(3, STICK, USB_SPEED_HIGH, 0, 1);
    n = usb_init();
    ck("the mouse is handed to the one beside it", portsc[0] & 0x2000, (long)portsc[0]);
    ck("and is not a device of this one", n == 1 && usb_ports_moved() > 0, n);
    ck("the stick stays", find(0x0781, 0x5567) != 0 && !(portsc[1] & 0x2000), 0);
    { uint32_t mv = usb_ports_moved();
      power_on(2); plug(0, MOUSE, USB_SPEED_FULL, 0, 0); n = usb_init();
      ck("a full speed one too, once the reset has shown it", (portsc[0] & 0x2000) && n == 0 && usb_ports_moved() == mv + 1, n); }
    power_on(2); plug(3, STICK, USB_SPEED_HIGH, 0, 0); D[3].dead = 1; D[3].kind = STICK;
    n = usb_init();
    ck("one that never answers in high speed gets its chance in full speed", (portsc[0] & 0x2000) && n == 0, (long)portsc[0]);

    head("nobody to hand it to");
    power_on(0); plug(0, MOUSE, USB_SPEED_LOW, 0, 0); n = usb_init();
    ck("then it stays, and the log says why", !(portsc[0] & 0x2000) && n == 0 && said("no USB 1 controller"), n);

    head("BIOSes");
    power_on(0); bios_stubborn = 1; plug(0, HUB, USB_SPEED_HIGH, 0, 0);
    n = usb_init();
    ck("one that does not let go is overruled", n == 1 && !(cfg[0x68/4] & (1u << 16)) && said("did not let go"), n);
    power_on(0); want_ehci = 0; plug(0, HUB, USB_SPEED_HIGH, 0, 0);
    n = usb_init();
    ck("with \"firmware keyboard\" not one register is written", n == 0 && !touched && (cfg[0x68/4] & (1u << 16)) && bios_smi_on, touched);
    power_on(0); stuck_reset = 1; n = usb_init();
    ck("a controller that does not come out of reset is left alone", n == 0 && said("out of reset"), n);

    printf("\n%d/%d passed\n", total - fails, total);
    return fails ? 1 : 0;
}

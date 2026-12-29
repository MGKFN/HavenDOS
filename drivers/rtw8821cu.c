/* drivers/rtw8821cu.c -- Realtek RTL8821CU USB Wi-Fi (v0.9.18.7).
 *
 * Kyan, 16 Dec 2026, with a photo of Windows' Device Manager showing
 * "Realtek 8821CU Wireless LAN 802.11ac USB NIC": "its my friends card i
 * want support for it". The friend's PC is a desktop with no Wi-Fi of its
 * own, so this is the whole road at once: the chip brought up over USB,
 * scan, join, WPA2, and frames to and from the network stack.
 *
 * The reference is Linux's rtw88 driver (rtw8821c.c, rtw8821cu.c, usb.c,
 * mac.c, fw.c, phy.c, efuse.c, coex.c -- GPL-2.0 OR BSD-3-Clause,
 * Copyright 2018-2019 Realtek Corporation; used under BSD-3-Clause). Each
 * step below names the Linux function it follows. Where this driver does
 * less than Linux it says so: one antenna path, 20 MHz, legacy rates
 * (802.11a/b/g, up to 54 Mb/s) at a rate picked from the signal, no power
 * saving, and the encryption (CCMP) done here rather than in the chip.
 *
 * What is the same as the MT7902 (drivers/mt7902.c): the 802.11 frames
 * (authentication, association, the WPA2 4-way handshake and rekeys), the
 * scan list, and the API shell/wifimgr.c drives through drivers/wlan.c.
 *
 * The firmware is Realtek's rtw88/rtw8821c_fw.bin from linux-firmware
 * (redistributable, firmware/realtek/LICENCE.rtlwifi_firmware.txt), built
 * into the kernel unmodified: the friend's PC has no other network to
 * fetch it with.
 *
 * Untested on hardware when written -- QEMU has no such card. The friend's
 * `save dmesg` after `wifi start` is the first real look. */
#include <stdint.h>
#include "../include/usb.h"
#include "../include/msc.h"         /* v0.9.18.8: eject the driver CD */
#include "../include/klog.h"
#include "../include/string.h"
#include "../include/netdev.h"
#include "../include/rtw8821c_table.h"
#include "../third_party/bearssl/inc/bearssl_hash.h"
#include "../third_party/bearssl/inc/bearssl_hmac.h"
#include "../third_party/bearssl/inc/bearssl_block.h"
#include "../third_party/bearssl/inc/bearssl_aead.h"

extern void sleep_ms(uint32_t ms);
extern void udelay(uint32_t us);
extern uint32_t entropy_u32(void);
extern uint32_t boot_ms(void);
extern void wpa_pmk(const char *pass, const uint8_t *ssid, uint32_t sl, uint8_t pmk[32]);   /* drivers/mt7902.c */
extern int  wpa_unwrap(const uint8_t kek[16], const uint8_t *c, uint32_t n, uint8_t *p);

typedef void (*line_fn)(const char *s);
static char g_l[160];
static line_fn g_line;
static void quiet_line(const char *s) { (void)s; }
#define SAY(...) do { klog_snprintf(g_l, sizeof g_l, __VA_ARGS__); if (g_line) g_line(g_l); klog(KLOG_INFO, "rtw: %s", g_l); } while (0)

/* ── the firmware, built in ───────────────────────────────────────────── */
#ifndef RTWU_TEST
__asm__(".section .rodata\n"
        ".balign 16\n"
        ".global rtwu_fw_start\n"
        "rtwu_fw_start:\n"
        ".incbin \"firmware/realtek/rtw8821c_fw.bin\"\n"
        ".global rtwu_fw_end\n"
        "rtwu_fw_end:\n"
        ".previous\n");
extern const uint8_t rtwu_fw_start[], rtwu_fw_end[];
#define FW_DATA rtwu_fw_start
#define FW_SIZE ((uint32_t)(rtwu_fw_end - rtwu_fw_start))
#else
extern const uint8_t *rtwu_test_fw; extern uint32_t rtwu_test_fw_size;
#define FW_DATA rtwu_test_fw
#define FW_SIZE rtwu_test_fw_size
#endif
#define RTWU_FW_BYTES 139472u   /* rtw8821c_fw.bin, linux-firmware 2ef409bc...f3f0 */

/* ── which adapters (rtw8821cu.c: rtw_8821cu_id_table) ────────────────── */
static const uint16_t RTW_IDS[][2] = {
    { 0x0bda, 0x2006 }, { 0x0bda, 0x8731 }, { 0x0bda, 0x8811 }, { 0x0bda, 0xb820 },
    { 0x0bda, 0xb82b }, { 0x0bda, 0xc80c }, { 0x0bda, 0xc811 }, { 0x0bda, 0xc820 },
    { 0x0bda, 0xc821 }, { 0x0bda, 0xc82a }, { 0x0bda, 0xc82b }, { 0x2001, 0x331d },
    { 0x2c4e, 0x0105 }, { 0x7392, 0xc811 }, { 0x7392, 0xd811 },
};
/* Most of these dongles first show up as a CD drive holding the Windows
   driver (0bda:1a2b, "Realtek DISK"); told to eject it, they come back as
   the Wi-Fi adapter (usb_modeswitch's StandardEject). */
#define RTW_CD_VID 0x0bda
#define RTW_CD_PID 0x1a2b

static int g_idx = -1; static uint32_t g_gen;
static uint8_t  g_ep_in, g_ep_out[4]; static uint16_t g_mps_in, g_mps_out[4]; static int g_nout;
static uint8_t  g_qsel_ep[20];        /* TX queue select -> index into g_ep_out */
static uint32_t g_io_err;             /* USB transfers that failed since the last start */

int rtwu_is_id(uint16_t vid, uint16_t pid)
{
    for (unsigned i = 0; i < sizeof RTW_IDS / sizeof RTW_IDS[0]; i++)
        if (RTW_IDS[i][0] == vid && RTW_IDS[i][1] == pid) return 1;
    return 0;
}

#ifndef RTWU_TEST
static const usb_dev_t *dev(void)
{
    const usb_dev_t *d = g_idx >= 0 ? usb_device(g_idx) : 0;
    if (!d || !d->valid || d->gen != g_gen) return 0;
    return d;
}
/* vendor request 0x05: wValue is the register (rtw_usb_read/rtw_usb_write) */
static int u_in(uint16_t a, uint8_t *b, uint16_t n)       { const usb_dev_t *d = dev(); return d ? usb_control(d, 0xC0, 0x05, a, 0, b, n) : -1; }
static int u_out(uint16_t a, const uint8_t *b, uint16_t n){ const usb_dev_t *d = dev(); return d ? usb_control(d, 0x40, 0x05, a, 0, (void *)b, n) : -1; }
static int u_bulk_out(int i, const void *b, int n)
{
    const usb_dev_t *d = dev();
    if (!d) return -1;
    int r = usb_bulk(d, g_ep_out[i], 0, (void *)b, n, g_mps_out[i]);
    /* URB_ZERO_PACKET, as rtw_usb_write_port asks for it */
    if (r >= 0 && g_mps_out[i] && n % g_mps_out[i] == 0) usb_bulk(d, g_ep_out[i], 0, (void *)b, 0, g_mps_out[i]);
    return r;
}
static int u_bulk_in(void *b, int n) { const usb_dev_t *d = dev(); return d ? usb_bulk_poll(d, g_ep_in, 1, b, n, g_mps_in) : -1; }
#else
int u_in(uint16_t a, uint8_t *b, uint16_t n);
int u_out(uint16_t a, const uint8_t *b, uint16_t n);
int u_bulk_out(int i, const void *b, int n);
int u_bulk_in(void *b, int n);
#endif

/* ── registers ────────────────────────────────────────────────────────── */
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

/* rtw_usb_reg_sec: on the 8821C, every access to the always-on section
   (0x00-0xff, 0x1000-0x10ff) is followed by a one-byte write to 0x4e0 */
static void reg_sec(uint32_t a, uint8_t b0)
{
    if (a <= 0xff || (a >= 0x1000 && a <= 0x10ff)) u_out(0x4e0, &b0, 1);
}
static uint32_t rd(uint32_t a, int n)
{
    uint8_t b[4] = { 0, 0, 0, 0 };
    if (u_in((uint16_t)a, b, (uint16_t)n) < n) g_io_err++;
    reg_sec(a, b[0]);
    return le32(b);
}
static void wrn(uint32_t a, uint32_t v, int n)
{
    uint8_t b[4]; put32(b, v);
    if (u_out((uint16_t)a, b, (uint16_t)n) < 0) g_io_err++;
    reg_sec(a, b[0]);
}
static uint8_t  r8(uint32_t a)  { return (uint8_t)rd(a, 1); }
static uint16_t r16(uint32_t a) { return (uint16_t)rd(a, 2); }
static uint32_t r32(uint32_t a) { return rd(a, 4); }
static void w8(uint32_t a, uint8_t v)   { wrn(a, v, 1); }
static void w16(uint32_t a, uint16_t v) { wrn(a, v, 2); }
static void w32(uint32_t a, uint32_t v) { wrn(a, v, 4); }
static void w8_set(uint32_t a, uint8_t m)   { w8(a, (uint8_t)(r8(a) | m)); }
static void w8_clr(uint32_t a, uint8_t m)   { w8(a, (uint8_t)(r8(a) & ~m)); }
static void w32_set(uint32_t a, uint32_t m) { w32(a, r32(a) | m); }
static void w32_clr(uint32_t a, uint32_t m) { w32(a, r32(a) & ~m); }
static int  sh(uint32_t m) { int s = 0; if (!m) return 0; while (!(m & 1)) { m >>= 1; s++; } return s; }
static void w32_mask(uint32_t a, uint32_t m, uint32_t v) { w32(a, (r32(a) & ~m) | ((v << sh(m)) & m)); }
static void w8_mask(uint32_t a, uint8_t m, uint8_t v)    { w8(a, (uint8_t)((r8(a) & ~m) | ((v << sh(m)) & m))); }
static uint32_t r32_mask(uint32_t a, uint32_t m)         { return (r32(a) & m) >> sh(m); }

/* check_hw_ready: (reg & mask) >> shift == want, 1000 looks */
static int ready(uint32_t a, uint32_t m, uint32_t want)
{
    for (int i = 0; i < 1000; i++) {
        if (r32_mask(a, m) == want) return 1;
        if (g_io_err > 50) return 0;
        udelay(10);
    }
    return 0;
}

/* ── radio registers (rtw_phy_read_rf / rtw_phy_write_rf_reg_sipi) ────── */
#define RFMASK 0xfffffu
static uint32_t rf_rd(uint32_t addr, uint32_t mask) { return r32_mask(0x2800 + ((addr & 0xff) << 2), mask & RFMASK); }
static void rf_wr(uint32_t addr, uint32_t mask, uint32_t data)
{
    addr &= 0xff; mask &= RFMASK;
    if (mask != RFMASK) data = (rf_rd(addr, RFMASK) & ~mask) | ((data << sh(mask)) & mask);
    w32(0xc90, ((addr << 20) | (data & 0xfffff)) & 0x0fffffff);
    udelay(13);
}

/* ── the chip's numbers (rtw8821c_hw_spec) ────────────────────────────── */
#define TX_DESC_SZ   48
#define RX_DESC_SZ   24
#define TXFF_PAGES   512          /* 65536 / 128 */
#define RXFF_SIZE    16384
#define RSVD_PAGES   (8 + 24 + 8 + 8 + 0 + 4)
#define RSVD_BOUNDARY (TXFF_PAGES - RSVD_PAGES)      /* 460 */
#define FW_TXBUF_ADDR (TXFF_PAGES - 4)               /* 508 */
#define H2CQ_ADDR     (FW_TXBUF_ADDR - 0 - 8)        /* 500 */
enum { QSEL_TID0 = 0, QSEL_BEACON = 16, QSEL_HIGH = 17, QSEL_MGMT = 18, QSEL_H2C = 19 };
#define MAP_HIGH 3   /* RTW_DMA_MAPPING_HIGH */

static uint16_t g_boundary;       /* rsvd_boundary: 0 until mac_init */
static uint8_t  g_cut, g_rfe_full, g_rfe, g_pkg, g_rfe_btg, g_xtal, g_swing2g, g_swing5g, g_thermal;
static uint8_t  g_txpwr[42];      /* efuse: path A's txpwr_idx_table entry */
static uint8_t  g_txpwr2g_b[18];  /* path B's 2.4 GHz part, for rfe 2 and 4 */
static uint8_t  g_mac[6];
static uint32_t g_ch_param[3];
static int      g_fw_up, g_cur_ch, g_h2c_seq;
static uint16_t g_fw_ver;

/* ── USB TX: the 48-byte descriptor (rtw_tx_fill_tx_desc) ─────────────── */
#define RTWU_TX_BUF (TX_DESC_SZ + 4096 + 64)   /* sent with usb_bulk() */
static uint8_t g_tx[RTWU_TX_BUF] __attribute__((aligned(64)));

static void desc_checksum(uint8_t *d)
{   /* fill_txdesc_checksum_common(desc, 16): XOR of the first 16 16-bit words */
    uint16_t c = 0;
    d[28] = 0; d[29] = 0;
    for (int i = 0; i < 32; i += 2) c ^= (uint16_t)(d[i] | d[i + 1] << 8);
    d[28] = (uint8_t)c; d[29] = (uint8_t)(c >> 8);
}
typedef struct {
    uint32_t size, offset, qsel, macid, rate_id, rate, seq;
    uint8_t  ls, bmc, dis_qselseq, use_rate, dis_fb, en_hwseq, nav_hdr, more;
} txinfo_t;
void rtwu_fill_desc(uint8_t *d, const txinfo_t *t)
{
    memset(d, 0, TX_DESC_SZ);
    put32(d + 0, (t->size & 0xffff) | (t->offset & 0xff) << 16 | (uint32_t)t->bmc << 24 |
                 (uint32_t)t->ls << 26 | (uint32_t)t->dis_qselseq << 31);
    put32(d + 4, (t->macid & 0xff) | (t->qsel & 0x1f) << 8 | (t->rate_id & 0x1f) << 16 | (uint32_t)t->more << 29);
    put32(d + 12, (uint32_t)t->use_rate << 8 | (uint32_t)t->dis_fb << 10 | (uint32_t)t->nav_hdr << 15);
    put32(d + 16, t->rate & 0x7f);
    put32(d + 32, (uint32_t)t->en_hwseq << 15);
    put32(d + 36, (t->seq & 0xfff) << 12);
    desc_checksum(d);
}
static int tx_raw(const txinfo_t *t, const void *body, uint32_t len)
{
    if (len > sizeof g_tx - TX_DESC_SZ) return -1;
    rtwu_fill_desc(g_tx, t);
    memcpy(g_tx + TX_DESC_SZ, body, len);
    int ep = t->qsel < 20 ? g_qsel_ep[t->qsel] : 0;
    if (ep >= g_nout) ep = 0;
    return u_bulk_out(ep, g_tx, (int)(TX_DESC_SZ + len)) < 0 ? -1 : 0;
}

/* ── power (rtw_mac_power_on and the 8821C power sequences) ───────────── */
typedef struct { uint16_t addr; uint8_t cmd, mask, val; } pwr_t;
enum { PW_WRITE = 1, PW_POLL = 2, PW_DELAY = 3, PW_END = 4 };
static const pwr_t PWR_ON[] = {      /* carddis_to_cardemu + cardemu_to_act, USB entries */
    { 0x004A, PW_WRITE, 0x01, 0x00 }, { 0x0005, PW_WRITE, 0x98, 0x00 },
    { 0x0020, PW_WRITE, 0x01, 0x01 }, { 0x0001, PW_DELAY, 1, 0 },
    { 0x0000, PW_WRITE, 0x20, 0x00 }, { 0x0005, PW_WRITE, 0x1c, 0x00 },
    { 0x0006, PW_POLL,  0x02, 0x02 }, { 0x0006, PW_WRITE, 0x01, 0x01 },
    { 0x0005, PW_WRITE, 0x80, 0x00 }, { 0x0005, PW_WRITE, 0x18, 0x00 },
    { 0x10C3, PW_WRITE, 0x01, 0x01 }, { 0x0005, PW_WRITE, 0x01, 0x01 },
    { 0x0005, PW_POLL,  0x01, 0x00 }, { 0x0020, PW_WRITE, 0x08, 0x08 },
    { 0x007C, PW_WRITE, 0x02, 0x00 }, { 0, PW_END, 0, 0 } };
static const pwr_t PWR_OFF[] = {     /* act_to_cardemu + cardemu_to_carddis */
    { 0x0093, PW_WRITE, 0x08, 0x00 }, { 0x001F, PW_WRITE, 0xff, 0x00 },
    { 0x0049, PW_WRITE, 0x02, 0x00 }, { 0x0006, PW_WRITE, 0x01, 0x01 },
    { 0x0002, PW_WRITE, 0x02, 0x00 }, { 0x10C3, PW_WRITE, 0x01, 0x00 },
    { 0x0005, PW_WRITE, 0x02, 0x02 }, { 0x0005, PW_POLL,  0x02, 0x00 },
    { 0x0020, PW_WRITE, 0x08, 0x00 }, { 0x0000, PW_WRITE, 0x20, 0x20 },
    { 0x0007, PW_WRITE, 0xff, 0x20 }, { 0x0067, PW_WRITE, 0x20, 0x00 },
    { 0x004A, PW_WRITE, 0x01, 0x00 }, { 0x0081, PW_WRITE, 0xc0, 0x00 },
    { 0x0005, PW_WRITE, 0x18, 0x08 }, { 0x0090, PW_WRITE, 0x02, 0x00 },
    { 0, PW_END, 0, 0 } };

static int pwr_seq(const pwr_t *s)
{
    for (; s->cmd != PW_END; s++) {
        if (s->cmd == PW_WRITE) w8(s->addr, (uint8_t)((r8(s->addr) & ~s->mask) | (s->val & s->mask)));
        else if (s->cmd == PW_DELAY) sleep_ms(s->addr ? s->addr : 1);
        else if (s->cmd == PW_POLL) {
            int ok = 0;
            for (int i = 0; i < 2000 && !ok; i++) {
                if ((r8(s->addr) & s->mask) == (s->val & s->mask)) ok = 1;
                else { if (g_io_err > 50) break; udelay(50); }
            }
            if (!ok) { klog(KLOG_WARN, "rtw: power step %x/%x never came", (uint32_t)s->addr, (uint32_t)s->mask); return -1; }
        }
    }
    return 0;
}
static void pre_system_cfg(void)
{
    w8(0x1C, 0);                                          /* REG_RSV_CTRL */
    w32(0x64, r32(0x64) | (1u << 29) | (1u << 28));       /* PAD_CTRL1: PAPE/LNAON to WL+BT */
    w32(0x4C, r32(0x4C) & ~((1u << 25) | (1u << 26)));    /* LED_CFG */
    w32(0x40, r32(0x40) | (1u << 2));                     /* GPIO_MUXCFG: WLRFE 4/5 */
    w8(0x02, (uint8_t)(r8(0x02) & ~3));                   /* BB off */
    w8(0x1F, (uint8_t)(r8(0x1F) & ~7));                   /* RF off */
    w32(0xEC, r32(0xEC) & ~(7u << 24));                   /* WLRF1 */
}
/* 1: was already in that state */
static int power_switch(int on)
{
    uint8_t rpwm = r8(0xfe58);
    if (r16(0x80) == 0xC078) { rpwm = (uint8_t)((rpwm ^ 0x80) & 0x80); w8(0xfe58, rpwm); }
    int cur = !(r8(0x100) == 0xea || (r8(0xF5) & 1));
    if (cur == on) return 1;
    int rc = pwr_seq(on ? PWR_ON : PWR_OFF);
    if (on) w8_clr(0xF5, 1);
    return rc;
}
static int mac_power_on(void)
{
    pre_system_cfg();
    int r = power_switch(1);
    if (r == 1) { power_switch(0); pre_system_cfg(); r = power_switch(1); }
    if (r) return -1;
    w32(0x1080, r32(0x1080) | (1u << 16) | (1u << 8));    /* CPU_DMEM_CON: platform reset off, DDMA on */
    w8_set(0x03, 0xD8);                                   /* SYS_FUNC_EN+1 */
    w8(0x1103, (uint8_t)((r8(0x1103) & 0xF0) | 0x0C));    /* CR_EXT+3 */
    uint32_t t = r32(0x80);
    if (t & (1u << 20)) { w32(0x80, t & ~(1u << 20)); w32(0x40, r32(0x40) & ~(1u << 19)); }
    return 0;
}

/* ── efuse (rtw_dump_physical_efuse_map, rtw_dump_logical_efuse_map) ──── */
static uint8_t g_log[512];
void rtwu_efuse_logical(const uint8_t *phy, uint32_t phy_usable, uint8_t *log, uint32_t log_size)
{
    memset(log, 0xff, log_size);
    for (uint32_t p = 0; p + 1 < phy_usable;) {
        uint8_t h1 = phy[p], h2 = phy[p + 1], blk, we;
        if (h1 == 0xff || ((h1 & 0x1f) == 0xf && h2 == 0xff)) break;
        if ((h1 & 0x1f) == 0xf) { blk = (uint8_t)(((h2 & 0xf0) >> 1) | ((h1 >> 5) & 7)); we = h2 & 0xf; p += 2; }
        else { blk = (uint8_t)((h1 & 0xf0) >> 4); we = h1 & 0xf; p += 1; }
        for (int i = 0; i < 4; i++) {
            if (we & (1u << i)) continue;
            uint32_t l = ((uint32_t)blk << 3) + ((uint32_t)i << 1);
            if (p + 1 > phy_usable || l + 1 > log_size) return;
            log[l] = phy[p]; log[l + 1] = phy[p + 1];
            p += 2;
        }
    }
}
static int read_efuse(void)
{
    static uint8_t phy[512];
    w32_mask(0x34, (1u << 8) | (1u << 9), 0);             /* bank: Wi-Fi */
    w8(0x37, (uint8_t)(r8(0x37) & ~0x80));                /* 2.5 V LDO off (cfg_ldo25) */
    uint32_t c = r32(0x30);
    for (uint32_t a = 0; a < sizeof phy; a++) {
        c &= ~(0xffu | (0x3ffu << 8));
        c |= (a & 0x3ff) << 8;
        w32(0x30, c & ~(1u << 31));
        int n = 0;
        do { c = r32(0x30); if (++n > 1000 || g_io_err > 50) return -1; } while (!(c & (1u << 31)));
        phy[a] = (uint8_t)c;
    }
    rtwu_efuse_logical(phy, 512 - 96, g_log, sizeof g_log);
    /* rtw8821c_read_efuse */
    g_rfe_full = g_log[0xca]; g_rfe = g_rfe_full & 0x1f; g_pkg = (g_rfe_full & 0x20) ? 1 : 0;
    g_xtal = g_log[0xb9] == 0xff ? 0 : g_log[0xb9];
    g_thermal = g_log[0xba];
    g_swing2g = g_log[0xc6] == 0xff ? 0 : g_log[0xc6];
    g_swing5g = g_log[0xc7] == 0xff ? 0 : g_log[0xc7];
    memcpy(g_txpwr, g_log + 0x10, 42);
    memcpy(g_txpwr2g_b, g_log + 0x10 + 42, 18);
    if (g_rfe == 2 || g_rfe == 4) memcpy(g_txpwr, g_txpwr2g_b, 18);
    g_rfe_btg = g_rfe == 2 || g_rfe == 4 || g_rfe == 7 || g_rfe == 0xa || g_rfe == 0xc || g_rfe == 0xf;
    memcpy(g_mac, g_log + 0x107, 6);                      /* rtw8821cu_efuse_parsing */
    if ((g_mac[0] & 1) || !(g_mac[0] | g_mac[1] | g_mac[2] | g_mac[3] | g_mac[4] | g_mac[5]) ||
        (g_mac[0] & g_mac[1] & g_mac[2] & g_mac[3] & g_mac[4] & g_mac[5]) == 0xff) {
        /* an empty efuse: a made-up, locally administered address */
        uint32_t e = entropy_u32();
        g_mac[0] = 0x02; g_mac[1] = 0xe0; g_mac[2] = 0x4c;
        g_mac[3] = (uint8_t)e; g_mac[4] = (uint8_t)(e >> 8); g_mac[5] = (uint8_t)(e >> 16);
    }
    return 0;
}

/* ── firmware download (mac.c: __rtw_download_firmware) ───────────────── */
static int lte_rd(uint16_t off, uint32_t *v)
{
    if (!ready(0x1700, 1u << 29, 1)) return -1;
    w32(0x1700, 0x800F0000u | off);
    *v = r32(0x1708);
    return 0;
}
static int lte_wr(uint16_t off, uint32_t v)
{
    if (!ready(0x1700, 1u << 29, 1)) return -1;
    w32(0x1704, v);
    w32(0x1700, 0xC00F0000u | off);
    return 0;
}
/* rtw_fw_write_data_rsvd_page: a chunk into the reserved TX pages */
static int rsvd_page(uint16_t pg, const uint8_t *data, uint32_t size)
{
    uint8_t bcn = r8(0x550);
    w16(0x204, (uint16_t)((pg & 0xfff) | 0x8000));
    uint8_t cr1 = r8(0x101);
    w8(0x101, (uint8_t)(cr1 | 0x01));                     /* ENSWBCN */
    w8(0x550, (uint8_t)((bcn & ~0x08) | 0x10));
    txinfo_t t; memset(&t, 0, sizeof t);
    /* send_firmware_pkt: on USB a packet that would end on a 512-byte
       boundary gets one byte more */
    uint32_t sz = size;
    if (!((sz + TX_DESC_SZ) & 511)) sz++;
    t.size = sz; t.offset = TX_DESC_SZ; t.qsel = QSEL_BEACON; t.ls = 1;
    int rc = 0;
    if (sz > sizeof g_tx - TX_DESC_SZ) rc = -1;
    else {
        rtwu_fill_desc(g_tx, &t);
        memcpy(g_tx + TX_DESC_SZ, data, size);
        if (sz > size) g_tx[TX_DESC_SZ + size] = 0;
        int ep = g_qsel_ep[QSEL_BEACON];
        if (u_bulk_out(ep, g_tx, (int)(TX_DESC_SZ + sz)) < 0) rc = -1;
        else if (!ready(0x204, 1u << 15, 1)) rc = -2;
    }
    w16(0x204, (uint16_t)(g_boundary | 0x8000));
    w8(0x550, bcn);
    w8(0x101, cr1);
    return rc;
}
static int fw_to_mem(const uint8_t *data, uint32_t dst, uint32_t size)
{
    w32(0x1208, r32(0x1208) | (1u << 25));                /* DDMA_CH0CTRL: reset checksum status */
    uint32_t off = 0; int first = 1;
    while (off < size) {
        uint32_t n = size - off > 0x1000 ? 0x1000 : size - off;
        int r = rsvd_page(0, data + off, n);
        if (r) { klog(KLOG_WARN, "rtw: firmware chunk at %u: %s", off, r == -2 ? "no BCN_VALID" : "USB write failed"); return -1; }
        if (!ready(0x1208, 1u << 31, 0)) return -1;
        w32(0x1200, 0x18780000u + 0 + TX_DESC_SZ);       /* OCPBASE_TXBUF + src + desc */
        w32(0x1204, dst + off);
        w32(0x1208, (1u << 29) | (1u << 31) | (n & 0x3ffff) | (first ? 0 : (1u << 24)));
        if (!ready(0x1208, 1u << 31, 0)) { klog(KLOG_WARN, "rtw: DDMA never finished at %u", off); return -1; }
        first = 0; off += n;
    }
    /* check_fw_checksum */
    uint8_t fc = r8(0x80);
    int bad = (r32(0x1208) & (1u << 27)) != 0;
    if (dst < 0x200000) fc = (uint8_t)(bad ? ((fc | 0x08) & ~0x10) : (fc | 0x18));
    else                fc = (uint8_t)(bad ? ((fc | 0x20) & ~0x40) : (fc | 0x60));
    w8(0x80, fc);
    if (bad) { klog(KLOG_WARN, "rtw: firmware checksum wrong for %x", dst); return -1; }
    return 0;
}
static uint32_t fwle(const uint8_t *f, uint32_t o) { return le32(f + o); }
int rtwu_fw_size_ok(const uint8_t *f, uint32_t size)
{
    if (size < 64) return 0;
    uint32_t d = fwle(f, 0x24) + 8, i = fwle(f, 0x30) + 8, e = (f[0x18] & 0x10) ? fwle(f, 0x34) : 0;
    if (e) e += 8;
    return 64 + d + i + e == size;
}
static int download_fw(void)
{
    const uint8_t *f = FW_DATA; uint32_t size = FW_SIZE;
    if (!rtwu_fw_size_ok(f, size)) { SAY("The built-in firmware is damaged (%u bytes).", size); return -1; }
    g_fw_ver = (uint16_t)(f[4] | f[5] << 8);
    uint32_t lte = 0;
    if (lte_rd(0x38, &lte) < 0) { SAY("The chip's coexistence register did not answer."); return -1; }
    w8_clr(0x03, 0x04);                                   /* wlan_cpu_enable(false) */
    w8_clr(0x1D, 0x01);
    /* download_firmware_reg_backup */
    uint8_t  b_pq1 = r8(0x10D), b_cr = r8(0x100), b_bcn;
    uint16_t b_fifo1 = r16(0x230);
    uint32_t b_rqpn = r32(0x22C) | (1u << 31);
    w8(0x10D, MAP_HIGH << 6);
    w8(0x100, 0x05);                                      /* HCI_TXDMA_EN | TXDMA_EN */
    w32(0x1330, 1u << 31);
    w16(0x230, 0x200);
    w32(0x22C, b_rqpn);
    b_bcn = r8(0x550);
    w8(0x550, (uint8_t)((b_bcn & ~0x08) | 0x10));
    /* download_firmware_reset_platform */
    w8_clr(0x1082, 0x01); w8_clr(0x09, 0x40); w8_set(0x1082, 0x01); w8_set(0x09, 0x40);
    /* start_download_firmware */
    w16(0x80, (uint16_t)((r16(0x80) & 0x3800) | 1));
    uint32_t dsz = fwle(f, 0x24) + 8, isz = fwle(f, 0x30) + 8, esz = (f[0x18] & 0x10) ? fwle(f, 0x34) + 8 : 0;
    int rc = fw_to_mem(f + 64, fwle(f, 0x20) & ~(1u << 31), dsz);
    if (!rc) rc = fw_to_mem(f + 64 + dsz, fwle(f, 0x3C) & ~(1u << 31), isz);
    if (!rc && esz) rc = fw_to_mem(f + 64 + dsz + isz, fwle(f, 0x38) & ~(1u << 31), esz);
    if (rc) goto fail;
    /* restore */
    w8(0x10D, b_pq1); w8(0x100, b_cr); w32(0x1330, 1u << 31); w16(0x230, b_fifo1); w32(0x22C, b_rqpn); w8(0x550, b_bcn);
    /* download_firmware_end_flow */
    w32(0x210, 1u << 2);
    {
        uint16_t c = r16(0x80);
        if ((c & 0x50) == 0x50) w16(0x80, (uint16_t)((c | (1u << 14)) & ~1u));
    }
    w8_set(0x1D, 0x01); w8_set(0x03, 0x04);              /* wlan_cpu_enable(true) */
    if (lte_wr(0x38, lte) < 0) { rc = -1; goto fail; }
    /* download_firmware_validate: FW_READY under FW_READY_MASK */
    if (!ready(0x80, 0xffffu & ~0x3000u, 0xC078)) {
        uint32_t key = r32(0x10FC) & 0xffffff00u;
        SAY("The firmware did not start (state %04x%s).", (uint32_t)r16(0x80), key == 0xFAAAAA00u ? ", bad key" : "");
        rc = -1; goto fail;
    }
    g_h2c_seq = 0;
    return 0;
fail:
    w8_clr(0x80, 0x01);
    w8_set(0x03, 0x04);
    return -1;
}

/* ── MAC (rtw_mac_init + rtw8821c_mac_init) ───────────────────────────── */
/* rqpn_table_8821c / page_table_8821c, by number of bulk OUT endpoints;
   rqpn fields vo, vi, be, bk, mg, hi, in the register's numbering
   (enum rtw_dma_mapping: EXTRA 0, LOW 1, NORMAL 2, HIGH 3); the bulk OUT
   endpoint for a mapping is the other way round (dma_mapping_to_ep:
   HIGH the first, NORMAL the second, LOW the third, EXTRA the fourth) */
static const uint8_t RQPN[5][6] = {
    { 2, 2, 1, 1, 0, 3 }, { 2, 2, 1, 1, 0, 3 }, { 2, 2, 2, 3, 3, 3 }, { 2, 2, 1, 1, 3, 3 }, { 2, 2, 1, 1, 0, 3 } };
#define EP_OF(m) ((uint8_t)(3 - (m)))
static const uint16_t PAGES[5][5] = {   /* hq, nq, lq, exq, gapq */
    { 16, 16, 16, 14, 1 }, { 16, 16, 16, 14, 1 }, { 16, 16, 0, 0, 1 }, { 16, 16, 16, 0, 1 }, { 16, 16, 16, 14, 1 } };

void rtwu_map_queues(int nout)
{
    const uint8_t *q = RQPN[nout >= 2 && nout <= 4 ? nout : 2];
    for (int i = 0; i < 20; i++) g_qsel_ep[i] = EP_OF(q[2]);
    g_qsel_ep[0] = EP_OF(q[2]); g_qsel_ep[3] = EP_OF(q[2]);   /* TID0/3: BE */
    g_qsel_ep[1] = EP_OF(q[3]); g_qsel_ep[2] = EP_OF(q[3]);   /* TID1/2: BK */
    g_qsel_ep[4] = EP_OF(q[1]); g_qsel_ep[5] = EP_OF(q[1]);   /* TID4/5: VI */
    g_qsel_ep[6] = EP_OF(q[0]); g_qsel_ep[7] = EP_OF(q[0]);   /* TID6/7: VO */
    g_qsel_ep[QSEL_BEACON] = EP_OF(q[5]); g_qsel_ep[QSEL_HIGH] = EP_OF(q[5]); g_qsel_ep[QSEL_H2C] = EP_OF(q[5]);
    g_qsel_ep[QSEL_MGMT] = EP_OF(q[4]);
}

static int mac_init(void)
{
    const uint8_t *q = RQPN[g_nout];
    const uint16_t *pg = PAGES[g_nout];
    /* txdma_queue_mapping */
    w16(0x10C, (uint16_t)(q[5] << 14 | q[4] << 12 | q[3] << 10 | q[2] << 8 | q[1] << 6 | q[0] << 4));
    w8(0x100, 0);
    w8(0x100, 0xFF);                                      /* MAC_TRX_ENABLE */
    w32(0x1330, 1u << 31);
    w8_set(0x10C, 0x01);                                  /* RXDMA_ARBBW_EN */
    /* priority_queue_cfg */
    g_boundary = RSVD_BOUNDARY;
    uint16_t pub = (uint16_t)(RSVD_BOUNDARY - pg[0] - pg[2] - pg[1] - pg[3] - pg[4]);
    w16(0x230, pg[0]); w16(0x234, pg[2]); w16(0x238, pg[1]); w16(0x23C, pg[3]); w16(0x240, pub);
    w32_set(0x22C, 1u << 31);
    w16(0x204, g_boundary);
    w8_set(0x422, 0x10);                                  /* FWHW_TXQ_CTRL+2: EN_WR_FREE_TAIL */
    w16(0x424, g_boundary);
    w16(0x206, g_boundary);
    w16(0x456, g_boundary);
    w32(0x11C, RXFF_SIZE - 256 - 1);
    w8_mask(0x208, 0xF0, 3);                              /* usb_tx_agg_desc_num */
    w8(0x20B, 3);
    w8_set(0x20D, 0x02);
    w8_set(0x208, 0x01);                                  /* AUTO_INIT_LLT */
    if (!ready(0x208, 1, 0)) { SAY("The chip's buffer list (LLT) did not set up."); return -1; }
    w8(0x103, 0);
    /* init_h2c */
    uint32_t ha = (uint32_t)H2CQ_ADDR << 7, hs = 8u << 7;
    w32(0x244, (r32(0x244) & 0xFFFC0000u) | ha);
    w32(0x24C, (r32(0x24C) & 0xFFFC0000u) | ha);
    w32(0x248, (r32(0x248) & 0xFFFC0000u) | (ha + hs));
    w8(0x254, (uint8_t)((r8(0x254) & 0xFC) | 0x01));
    w8(0x254, (uint8_t)((r8(0x254) & 0xFB) | 0x04));
    w8(0x20D, (uint8_t)((r8(0x20D) & 0x7f) | 0x80));
    {
        uint32_t wp = r32(0x10D4) & 0x3FFFF, rp = r32(0x10D0) & 0x3FFFF;
        uint32_t fr = wp >= rp ? hs - (wp - rp) : rp - wp;
        if (fr != hs) klog(KLOG_WARN, "rtw: H2C queue not empty (%u of %u free)", fr, hs);
    }
    /* rtw8821c_mac_init */
    w8(0x455, 0x70);
    w8_set(0x45E, 0x04);
    w8(0x4E5, (uint8_t)((0x1E4 | (1u << 11)) & 0xff));
    w8(0x4E6, (uint8_t)((0x1E4 | (1u << 11)) >> 8));
    w32(0x4C8, 0xFF | 0x08 << 8 | 0x20 << 16 | 0x20u << 24);
    w16(0x4CE, 0x01 | 0x08 << 8);
    w8(0x1448, 6); w8(0x144A, 6); w8(0x144C, 6); w8(0x144E, 6);
    w8_set(0x480, 0x20);
    w8_clr(0x5B4, 0x70);
    w16(0x522, 0);
    w8(0x51B, 0x09);
    w8(0x512, 0x19);
    w32(0x514, 0x0A | 0x0E << 8 | 0x10 << 16 | 0x10u << 24);
    w16(0x502, 0x186);
    w16(0x506, 0x3BC);
    w32(0x544, 0x05 | 0x1B << 16);
    w16(0x55E, 0x30 | 0x30 << 8);
    w8_set(0x550, 0x08);
    w32(0x540, 0x04 | 0x064 << 8);
    w8(0x558, 0x04);
    w8(0x559, 0x02);
    w8_clr(0x521, 0x10);
    w16(0x6A0, 0xFFFF); w16(0x6A2, 0x0FFF); w16(0x6A4, 0xFFFF);
    w32(0x608, 0xE400220E);
    w8(0x60C, 12288 >> 9);
    w8(0x606, 0x30); w8(0x605, 0x30);
    w8(0x639, 0x40);
    w8_set(0x66C, 0x02);
    w8_set(0x718, 0x40);
    w32(0x7D8, 0xb0810041);
    w8(0x7D4, 0x98);
    /* rtw_drv_info_cfg */
    w8(0x60F, 4);
    w8(0x115, (uint8_t)((r8(0x115) & 0xF0) | 0x0F));
    w32_set(0x608, 1u << 28);
    w32_clr(0x7D4, (1u << 8) | (1u << 9));
    /* rtw_usb_interface_cfg: DMA burst by bus speed */
    {
        const usb_dev_t *d = 0;
#ifndef RTWU_TEST
        d = dev();
#endif
        uint8_t burst = d && d->speed == USB_SPEED_SUPER ? 0 : d && d->speed == USB_SPEED_HIGH ? 1 : 2;
        w8(0x290, (uint8_t)(0x02 | (3 << 2) | (burst << 4)));
        w16(0x20C, (uint16_t)(r16(0x20C) | (1u << 9)));   /* DROP_DATA_EN */
    }
    /* rtw_usb_dynamic_rx_agg_v1(false): aggregation as good as off */
    w8_set(0x10C, 0x04);
    w8_clr(0x283, 0x80);
    w16(0x280, 0x00 | 0x01 << 8);
    return 0;
}

/* ── radio tables (rtw_parse_tbl_phy_cond) ────────────────────────────── */
static uint32_t g_cond;   /* the driver's own condition word (rtw_phy_setup_phy_cond) */
static int cond_ok(uint32_t c)
{
    uint32_t cut = (c >> 24) & 0xf, pkg = (c >> 12) & 0xf, intf = (c >> 8) & 0xf, rfe = c & 0xff;
    if (cut && cut != ((g_cond >> 24) & 0xf)) return 0;
    if (pkg && pkg != ((g_cond >> 12) & 0xf)) return 0;
    if (intf && intf != ((g_cond >> 8) & 0xf)) return 0;
    return rfe == (g_cond & 0xff);
}
void rtwu_set_cond(uint8_t cut, uint8_t pkg, uint8_t rfe_full)
{
    g_cond = (uint32_t)(cut ? cut : 15) << 24 | (uint32_t)(pkg ? pkg : 15) << 12 | 0x04u << 16 |
             2u << 8 /* INTF_USB */ | (uint32_t)(rfe_full >> 3);
}
typedef void (*cfg_fn)(uint32_t a, uint32_t v);
void rtwu_parse_tbl(const uint32_t *t, uint32_t n, cfg_fn cfg)
{
    uint32_t pos = 0; int matched = 1, skipped = 0;
    for (uint32_t i = 0; i + 1 < n; i += 2) {
        uint32_t a = t[i], v = t[i + 1];
        if (a & (1u << 31)) {
            uint32_t br = (a >> 28) & 3;
            if (br == 3) { matched = 1; skipped = 0; }
            else if (br == 2) matched = skipped ? 0 : 1;
            else pos = a;
        } else if (a & (1u << 30)) {
            if (!skipped) { if (cond_ok(pos)) { matched = 1; skipped = 1; } else { matched = 0; skipped = 0; } }
            else matched = 0;
        } else if (matched) cfg(a, v);
        (void)v;
    }
}
static void cfg_mac(uint32_t a, uint32_t v) { w8(a, (uint8_t)v); }
static void cfg_agc(uint32_t a, uint32_t v) { w32(a, v); }
static void cfg_bb(uint32_t a, uint32_t v)
{
    if (a == 0xfe) sleep_ms(50);
    else if (a == 0xfd) sleep_ms(5);
    else if (a == 0xfc) sleep_ms(1);
    else if (a == 0xfb) udelay(50);
    else if (a == 0xfa) udelay(5);
    else if (a == 0xf9) udelay(1);
    else w32(a, v);
}
static void cfg_rf(uint32_t a, uint32_t v)
{
    if (a == 0xffe) sleep_ms(50);
    else if (a == 0xfe) udelay(100);
    else { rf_wr(a, RFMASK, v); udelay(1); }
}
#define N(x) (uint32_t)(sizeof(x) / sizeof((x)[0]))
static void phy_set_param(void)
{
    uint8_t v = (uint8_t)(r8(0x02) | 0x40);               /* rtw8821c_phy_set_param */
    w8(0x02, v);
    v |= 3; w8(0x02, v); v &= (uint8_t)~3; w8(0x02, v); v |= 3; w8(0x02, v);
    w8(0x1F, 7); udelay(10);
    w8(0xEF, 7); udelay(10);                              /* WLRF1+3 */
    w32_clr(0x808, (1u << 28) | (1u << 29));
    /* rtw_phy_load_tables */
    rtwu_parse_tbl(rtw8821c_mac, N(rtw8821c_mac), cfg_mac);
    rtwu_parse_tbl(rtw8821c_bb, N(rtw8821c_bb), cfg_bb);
    rtwu_parse_tbl(rtw8821c_agc, N(rtw8821c_agc), cfg_agc);
    if (g_rfe == 2 || g_rfe == 4) rtwu_parse_tbl(rtw8821c_agc_btg_type2, N(rtw8821c_agc_btg_type2), cfg_agc);
    if (g_rfe_full >= 0x28 && g_rfe_full <= 0x2f) w32(0xcb4, 0x00000073);
    else if (g_rfe_full == 4) w32(0xcb4, 0x20000077);
    else w32(0xcb4, 0x10000077);
    rtwu_parse_tbl(rtw8821c_rf_a, N(rtw8821c_rf_a), cfg_rf);
    /* crystal */
    w32_mask(0x24, 0x7e000000, g_xtal & 0x3f);
    w32_mask(0x28, 0x7e, g_xtal & 0x3f);
    w32_mask(0xa2c, (1u << 18) | (1u << 22), 0);
    w32_set(0x808, (1u << 28) | (1u << 29));
    g_ch_param[0] = r32(0xa24); g_ch_param[1] = r32(0xa28); g_ch_param[2] = r32(0xaac);
    w32(0x1C94, 0xAFFFAFFF);                              /* rtw8821c_phy_bf_init's grouping bitmap */
}

/* ── H2C packets (rtw_fw_send_h2c_packet over USB) ────────────────────── */
static int h2c_pkt(uint16_t sub, uint16_t total, const uint8_t *body, uint32_t blen)
{
    uint8_t p[32];
    memset(p, 0, sizeof p);
    put32(p, 0x01 | 0xFFu << 8 | (uint32_t)sub << 16);
    put32(p + 4, total | (uint32_t)(g_h2c_seq++ & 0xffff) << 16);
    if (blen > 24) blen = 24;
    memcpy(p + 8, body, blen);
    txinfo_t t; memset(&t, 0, sizeof t);
    t.size = 32; t.qsel = QSEL_H2C;                      /* rtw_usb_write_data_h2c: offset 0 */
    return tx_raw(&t, p, 32);
}
static void send_general_info(void)
{
    uint8_t b[4] = { 0, 0, (uint8_t)(FW_TXBUF_ADDR - RSVD_BOUNDARY), 0 };
    h2c_pkt(0x0D, 8 + 4, b, 4);
}
static void send_phydm_info(void)
{
    uint8_t b[4] = { g_rfe, 4 /* FW_RF_1T1R */, g_cut, 1 | 1 << 4 };
    h2c_pkt(0x11, 8 + 8, b, 4);
}
/* rtw8821c_do_iqk: the firmware calibrates the transmitter */
static int g_assoc;
static int do_iqk(void)
{
    uint8_t b[4] = { (uint8_t)(g_assoc ? 2 : 0), 0, 0, 0 };
    h2c_pkt(0x0E, 8 + 1, b, 4);
    int n = 0;
    for (; n < 300; n++) {
        if (rf_rd(0x08, RFMASK) == 0xabcde) break;
        sleep_ms(20);
        if (g_io_err > 50) break;
    }
    rf_wr(0x08, RFMASK, 0);
    return n < 300;
}

/* ── coexistence: Wi-Fi only (rtw_coex_*, COEX_SET_ANT_WONLY) ─────────── */
static void lte_mask(uint16_t off, uint32_t mask, uint32_t val)
{
    uint32_t v = 0;
    if (lte_rd(off, &v) < 0) return;
    lte_wr(off, (v & ~mask) | ((val << sh(mask)) & mask));
}
static void coex_wifi_only(void)
{
    w8_set(0x02, 3);                                      /* BB on, so 0x948 takes writes */
    /* rtw8821c_coex_cfg_init */
    w8_set(0x550, 0x08);
    w8_mask(0x790, 0x3f, 5);
    w8(0x778, 1);
    w32_set(0x40, 1u << 5); w32_set(0x40, 1u << 9);
    w8_set(0x4C6, 0x10); w8_clr(0x4C6, 0x20);
    w16(0x762, (uint16_t)(r16(0x762) | (1u << 12)));
    w8_mask(0x6CF, 0x08, 1);
    /* GNT_BT software low, GNT_WL software high, the path is Wi-Fi's */
    lte_mask(0x38, 0xc000, 1); lte_mask(0x38, 0x0c00, 1);
    lte_mask(0x38, 0x3000, 3); lte_mask(0x38, 0x0300, 3);
    w8_set(0x73, 0x04);                                   /* SYS_SDIO_CTRL+3: LTE_MUX_CTRL_PATH */
    /* rtw8821c_coex_cfg_ant_switch(BBSW, WLG), with rtw8821c_coex_cfg_rfe_type */
    int exist = !(g_rfe == 5 || g_rfe == 13 || g_rfe == 6 || g_rfe == 14);
    int pol = g_rfe == 3 || g_rfe == 11 || g_rfe == 4 || g_rfe == 12;
    int wlg_at_btg = g_rfe == 2 || g_rfe == 10 || g_rfe == 7 || g_rfe == 15 || g_rfe == 4 || g_rfe == 12;
    if (exist) {
        uint32_t regval;
        if (wlg_at_btg) {
            if (pol) regval = 1;                          /* WLA position */
            else regval = (g_rfe != 4 && g_rfe != 2) ? 3 : 2;   /* WLG_BT */
        } else regval = pol ? 1 : 2;                      /* WLG */
        w32_clr(0x4C, 1u << 23); w32_set(0x4C, 1u << 24);
        w8(0xcb4, 0x77);
        w32_mask(0xcb4, 0xF0000000u, regval);
        w8_set(0x67, 0x30);
    }
    w8(0xff1a, 0);                                        /* the "red x" fix */
    /* rtw8821c_coex_cfg_gnt_debug */
    w32_clr(0x64, 1u << 20); w32_clr(0x64, 1u << 24); w32_clr(0x40, 1u << 19);
    w32_clr(0x64, 1u << 15); w32_clr(0x70, 1u << 18); w32_clr(0x70, 1u << 27);
}

/* ── channels (rtw8821c_set_channel) ──────────────────────────────────── */
static void switch_rf_set(int set)   /* 0 BTG, 1 WLG, 2 WLA */
{
    w32_set(0x1080, 1u << 16);
    w32_set(0x0000, 1u << 26);
    uint32_t r = r32(0xcb8);
    if (set == 0) { r |= 1u << 16; r &= ~((1u << 18) | (5u << 20) | (1u << 21) | (1u << 23)); w32_mask(0xa84, 0x00ff0000, 0x0e); w32_mask(0xa80, 0xffff, 0xfc84); }
    else if (set == 1) { r |= (5u << 20) | (1u << 21); r &= ~((1u << 16) | (1u << 18) | (1u << 23)); w32_mask(0xa84, 0x00ff0000, 0x12); w32_mask(0xa80, 0xffff, 0x7532); }
    else { r |= (5u << 20) | (1u << 23); r &= ~((1u << 16) | (1u << 18) | (1u << 21)); }
    w32(0xcb8, r);
}
static void set_channel(int ch)
{
    /* set_channel_bb */
    if (ch <= 14) {
        w32_mask(0x808, 1u << 28, 1); w32_mask(0x454, 1u << 7, 0); w32_mask(0xa80, 1u << 18, 0);
        w32_mask(0x814, 0x0000FC00, 15); w32_mask(0xc1c, 0xf00, 0); w32_mask(0x860, 0x1ffe0000, 0x96a);
        if (ch == 14) { w32(0xa24, 0x0000b81c); w32_mask(0xa28, 0xffff, 0); w32(0xaac, 0x00003667); }
        else { w32(0xa24, g_ch_param[0]); w32_mask(0xa28, 0xffff, g_ch_param[1] & 0xffff); w32(0xaac, g_ch_param[2]); }
    } else {
        w32_mask(0xa80, 1u << 18, 1); w32_mask(0x454, 1u << 7, 1); w32_mask(0x808, 1u << 28, 0);
        w32_mask(0x814, 0x0000FC00, 15);
        w32_mask(0xc1c, 0xf00, ch <= 64 ? 1 : ch <= 144 ? 2 : 3);
        w32_mask(0x860, 0x1ffe0000, ch <= 48 ? 0x494 : ch <= 64 ? 0x453 : ch <= 116 ? 0x452 : 0x412);
    }
    w32(0x8ac, (r32(0x8ac) & 0xffcffc00u) | 0x10010000u); /* 20 MHz */
    w32_mask(0x8c4, 1u << 30, 1);
    /* set_channel_bb_swing */
    {
        static const uint32_t sw[4] = { 0x200, 0x16a, 0x101, 0x0b6 };
        uint8_t s = ch <= 14 ? g_swing2g : g_swing5g;
        if (s > 9) s = 0;
        w32_mask(0xc1c, 0xFFE00000u, sw[s / 3]);
    }
    /* rtw_set_channel_mac */
    w8(0x483, 0);
    w32(0x668, r32(0x668) & ~0x180u);
    w32(0x24, (r32(0x24) & ~(3u << 20)) | (0u << 20));
    w8(0x55C, 80); w8(0x638, 80);
    {
        uint8_t c = (uint8_t)(r8(0x454) & ~0x80);
        if (ch > 14) c |= 0x80;
        w8(0x454, c);
    }
    /* set_channel_rf */
    uint32_t r18 = rf_rd(0x18, RFMASK);
    r18 &= ~((1u << 16) | (1u << 9) | (1u << 8) | 0xffu | (1u << 18) | (1u << 17) | (1u << 11) | (1u << 10));
    if (ch > 14) r18 |= (1u << 16) | (1u << 8);
    r18 |= (uint32_t)ch & 0xff;
    if (ch >= 100 && ch <= 140) r18 |= 1u << 17; else if (ch > 140) r18 |= 1u << 18;
    r18 |= (1u << 11) | (1u << 10);
    if (ch <= 14) { switch_rf_set(g_rfe_btg ? 0 : 1); rf_wr(0xdf, 1u << 6, 1); rf_wr(0x64, 0xf, 0xf); }
    else { switch_rf_set(2); rf_wr(0xdf, 1u << 6, 0); }
    rf_wr(0x18, RFMASK, r18);
    rf_wr(0xb8, 1u << 19, 0); rf_wr(0xb8, 1u << 19, 1);
    /* set_channel_rxdfir, 20 MHz */
    w32_mask(0x948, (1u << 29) | (1u << 28), 2); w32_mask(0x94c, (1u << 29) | (1u << 28), 2);
    w32_mask(0xc20, 1u << 31, 1); w32_mask(0x8f0, 1u << 31, 0);
    g_cur_ch = ch;
}

/* ── transmit power (rtw_phy_get_tx_power_index, base only) ───────────── */
static int grp(int ch, int cck)
{
    if (ch <= 14) return ch <= 2 ? 0 : ch <= 5 ? 1 : ch <= 8 ? 2 : ch <= 11 ? 3 : ch <= 13 ? 4 : (cck ? 5 : 4);
    static const uint8_t top5[13] = { 42, 50, 58, 64, 106, 114, 122, 130, 138, 144, 155, 161, 171 };
    for (int g = 0; g < 13; g++)
        if (ch <= top5[g]) return g;
    return 13;
}
static int s4(uint8_t n) { return (n & 8) ? (int)n - 16 : (int)n; }
uint8_t rtwu_power_index(const uint8_t *tbl, int ch, int rate)
{   /* rate: 0-3 CCK, 4-11 OFDM, 12-19 MCS0-7; the efuse's base, the
       by-rate table not applied (a little less power than Linux at the
       low rates, never more) */
    int p;
    if (ch <= 14) {
        if (rate <= 3) p = tbl[grp(ch, 1)];
        else p = tbl[6 + grp(ch, 0)];
        if (rate >= 4 && rate <= 11) p += s4(tbl[11] & 0xf);
        if (rate >= 12) p += s4(tbl[11] >> 4);
        if ((rate <= 3 ? tbl[grp(ch, 1)] : tbl[6 + grp(ch, 0)]) == 0xff) p = 0x20;
    } else {
        const uint8_t *t5 = tbl + 18;
        p = t5[grp(ch, 0)];
        if (rate < 12) p += s4(t5[14] & 0xf); else p += s4(t5[14] >> 4);
        if (t5[grp(ch, 0)] == 0xff) p = 0x20;
    }
    if (p < 0) p = 0;
    if (p > 0x3f) p = 0x3f;
    return (uint8_t)p;
}
static void set_tx_power(int ch)
{
    for (int base = (ch <= 14 ? 0 : 4); base < 20; base += 4) {
        uint32_t v = 0;
        for (int k = 0; k < 4; k++) v |= (uint32_t)rtwu_power_index(g_txpwr, ch, base + k) << (8 * k);
        w32(0x1d00 + (uint32_t)base, v);
    }
}
static void tune(int ch) { set_channel(ch); set_tx_power(ch); }

/* ── the receive path (rtw_usb_rx_handler, rtw_rx_query_rx_desc) ──────── */
#define RTWU_RX_BUF 2048   /* read with usb_bulk_poll() */
static uint8_t g_rx[RTWU_RX_BUF] __attribute__((aligned(64)));
static uint32_t g_rx_frames, g_rx_c2h, g_rx_bad;
static void (*g_sink)(const uint8_t *f, uint32_t len, int rssi);
static int phy_rssi(const uint8_t *ps)
{
    if ((ps[0] & 0xf) == 0) {      /* CCK: LNA and VGA indexes (get_cck_rx_pwr) */
        static const int8_t t0[8] = { 22, 8, -6, -22, -31, -40, -46, -52 };
        static const int8_t t1[16] = { 10, 6, 2, -2, -6, -10, -14, -17, -20, -24, -28, -31, -34, -37, -40, -44 };
        uint32_t w3 = le32(ps + 12);
        int vga = (int)((w3 >> 8) & 0x1f), lna = (int)(((w3 >> 23) & 1) << 3 | ((w3 >> 13) & 7));
        if (g_rfe == 0) return lna < 8 ? t0[lna] - 2 * vga : -120;
        return t1[lna & 15] - 2 * vga;
    }
    return (int)ps[1] - 110;       /* OFDM: PWDB */
}
/* every packet in one USB transfer */
void rtwu_rx_buffer(const uint8_t *b, uint32_t n)
{
    uint32_t o = 0;
    while (o + RX_DESC_SZ <= n) {
        const uint8_t *d = b + o;
        uint32_t w0 = le32(d), w2 = le32(d + 8);
        uint32_t plen = w0 & 0x3fff, drv = ((w0 >> 16) & 0xf) * 8, shift = (w0 >> 24) & 3;
        uint32_t start = RX_DESC_SZ + drv + shift, total = start + plen;
        if (!plen || o + total > n) { if (plen) g_rx_bad++; break; }
        if (w2 & (1u << 28)) g_rx_c2h++;
        else if (!(w0 & (1u << 14))) {                 /* not a CRC error */
            int rssi = (drv >= 32 && (w0 & (1u << 26))) ? phy_rssi(d + RX_DESC_SZ) : 0;
            uint32_t fl = plen >= 4 ? plen - 4 : 0;   /* RCR appends the FCS */
            g_rx_frames++;
            if (g_sink && fl >= 10) g_sink(d + start, fl, rssi);
        }
        o += (total + 7) & ~7u;
    }
}
/* everything waiting, up to `max` transfers; >0 if anything came */
static int rx_pump(int max)
{
    int got = 0;
    for (int i = 0; i < max; i++) {
        int r = u_bulk_in(g_rx, sizeof g_rx);
        if (r <= 0) break;
        rtwu_rx_buffer(g_rx, (uint32_t)r);
        got++;
    }
    return got;
}
static void pump(uint32_t ms, volatile int *flag)
{
    uint32_t t0 = boot_ms();
    for (;;) {
        if (!rx_pump(16)) sleep_ms(1);
        if (flag && *flag) return;
        if (boot_ms() - t0 >= ms) return;
    }
}

/* ── which interface is the Wi-Fi (the combo sticks carry Bluetooth too) ── */
typedef struct { uint8_t num, alt, nep, cls; } rtwu_if_t;
static rtwu_if_t g_ifs[16]; static int g_nifs;
/* the first alternate-0 interface that is vendor-specific (class FF) with
   room for 1 IN + 2 OUT; else a lone interface; else -1 */
int rtwu_pick_iface(const rtwu_if_t *v, int n)
{
    int alt0 = 0, only = -1;
    for (int i = 0; i < n; i++) {
        if (v[i].alt) continue;
        alt0++; only = v[i].num;
        if (v[i].cls == 0xff && v[i].nep >= 3) return v[i].num;
    }
    return alt0 == 1 ? only : -1;
}
static void if_seen(void *ctx, uint8_t num, uint8_t alt, uint8_t nep, uint8_t cls, uint8_t sub, uint8_t proto)
{
    (void)ctx; (void)sub; (void)proto;
    if (g_nifs >= 16) return;
    g_ifs[g_nifs].num = num; g_ifs[g_nifs].alt = alt; g_ifs[g_nifs].nep = nep; g_ifs[g_nifs].cls = cls;
    g_nifs++;
}

/* ── finding the adapter, and the CD-drive mode ───────────────────────── */
#ifndef RTWU_TEST
/* v0.9.18.11: WHICH INTERFACE. The friend's stick, 0bda:c820, is the
   Wi-Fi + Bluetooth combo: interface 0 (and 1) are Bluetooth, class E0,
   and the Wi-Fi is a vendor-specific interface (class FF) further on --
   Linux binds rtw8821cu to exactly that (USB_DEVICE_AND_INTERFACE_INFO
   ..., 0xff, 0xff, 0xff). 0.9.18.7 claimed interface 0 and found the
   Bluetooth endpoints: one bulk OUT, so "not an adapter". */
static int find_card(void)
{
    if (dev()) return 1;
    g_idx = -1;
    for (int i = 0; i < usb_device_count(); i++) {
        const usb_dev_t *d = usb_device(i);
        if (!d || !d->valid || !rtwu_is_id(d->vendor, d->product)) continue;
        usb_dev_t *w = (usb_dev_t *)d;
        g_nifs = 0;
        int wif = 0;
        if (usb_survey_config(w, d->cfgidx, if_seen, 0) >= 0) {
            int p = rtwu_pick_iface(g_ifs, g_nifs);
            if (p >= 0) wif = p;
        }
        int rc = usb_claim_interface(w, d->cfgidx, (uint8_t)wif, 0);
        if (rc < 0 && d->config) {
            /* beside the Bluetooth endpoints it did not fit: select the
               configuration again with only the Wi-Fi interface in it */
            w->config = 0;
            rc = usb_claim_interface(w, d->cfgidx, (uint8_t)wif, 0);
        }
        if (rc < 0) { klog(KLOG_WARN, "rtw: %4x:%4x would not give its interface %d (%d)", d->vendor, d->product, wif, rc); continue; }
        g_ep_in = 0; g_nout = 0;
        for (int k = 0; k < d->nep; k++) {
            const usb_ep_t *e = &d->ep[k];
            if (e->iface != wif || (e->attr & 3) != USB_EP_BULK) continue;
            if (e->addr & 0x80) { if (!g_ep_in) { g_ep_in = e->addr; g_mps_in = e->mps ? e->mps : 512; } }
            else if (g_nout < 4) { g_ep_out[g_nout] = e->addr; g_mps_out[g_nout] = e->mps ? e->mps : 512; g_nout++; }
        }
        if (!g_ep_in || g_nout < 2) {
            klog(KLOG_WARN, "rtw: %4x:%4x interface %d: %d send endpoints, %s receive one", d->vendor, d->product, wif, g_nout, g_ep_in ? "a" : "no");
            continue;
        }
        klog(KLOG_INFO, "rtw: %4x:%4x Wi-Fi on interface %d (of %d), in %2x, %d out", d->vendor, d->product, wif, g_nifs, g_ep_in, g_nout);
        g_idx = i; g_gen = d->gen;
        rtwu_map_queues(g_nout);
        return 1;
    }
    return 0;
}
static const usb_dev_t *cd_mode(void)
{
    for (int i = 0; i < usb_device_count(); i++) {
        const usb_dev_t *d = usb_device(i);
        if (d && d->valid && d->vendor == RTW_CD_VID && d->product == RTW_CD_PID) return d;
    }
    return 0;
}
extern void usb_rescan_all(void);
/* usb_modeswitch's StandardEject: PREVENT/ALLOW MEDIUM REMOVAL, then START
   STOP UNIT with LoEj -- the "CD" goes away and the Wi-Fi adapter arrives */
static int eject_cd(void)
{
    const usb_dev_t *d = cd_mode();
    if (!d) return -1;
    SAY("The adapter is in its \"driver CD\" mode (%04x:%04x); switching it to Wi-Fi...", d->vendor, d->product);
    /* v0.9.18.8: through the USB storage driver first -- it already owns
       the CD's interface, and two drivers sending commands on one bulk pipe
       is how an eject gets lost */
    if (msc_eject_usb(d->vendor, d->product) == 0) goto wait;
    usb_dev_t *w = (usb_dev_t *)d;
    usb_claim_interface(w, d->cfgidx, 0, 0);
    const usb_ep_t *bo = usb_find_ep_if(d, 0, USB_EP_BULK, 0), *bi = usb_find_ep_if(d, 0, USB_EP_BULK, 1);
    if (bo) {
        static const uint8_t cbw[2][31] = {
            { 0x55, 0x53, 0x42, 0x43, 0x12, 0x34, 0x56, 0x78, 0, 0, 0, 0, 0, 0, 6, 0x1e },
            { 0x55, 0x53, 0x42, 0x43, 0x12, 0x34, 0x56, 0x79, 0, 0, 0, 0, 0, 0, 6, 0x1b, 0, 0, 0, 2 } };
        for (int k = 0; k < 2; k++) {
            uint8_t c[31]; memcpy(c, cbw[k], 31);
            usb_bulk(d, bo->addr, 0, c, 31, bo->mps ? bo->mps : 512);
            if (bi) for (int t = 0; t < 50; t++) { uint8_t csw[64]; if (usb_bulk_poll(d, bi->addr, 1, csw, 13, bi->mps ? bi->mps : 512) != 0) break; sleep_ms(10); }
        }
    }
wait:
    for (int t = 0; t < 6; t++) {                            /* v0.9.18.8: 9 s, not 6 */
        sleep_ms(1500);
        usb_rescan_all();
        if (find_card()) { SAY("It came back as the Wi-Fi adapter."); return 0; }
    }
    SAY("It did not come back as a Wi-Fi adapter. Unplug it, wait 5 s, plug it in again, then: wifi start");
    return -1;
}
/* v0.9.18.8: no adapter found -- what IS on USB, so a photo or `save`
   names the stick. Realtek's own (0bda) and the known brands are marked. */
void rtwu_list_usb(line_fn line)
{
    g_line = line ? line : quiet_line;
    int n = 0;
    for (int i = 0; i < usb_device_count(); i++) {
        const usb_dev_t *d = usb_device(i);
        if (!d || !d->valid) continue;
        if (!n++) SAY("USB devices HavenDOS sees:");
        const char *what = rtwu_is_id(d->vendor, d->product) ? "  <- Realtek RTL8821CU"
                         : d->vendor == RTW_CD_VID && d->product == RTW_CD_PID ? "  <- Realtek Wi-Fi in \"driver CD\" mode"
                         : d->vendor == 0x0bda && d->if_class == 0xff ? "  <- a Realtek chip HavenDOS does not know yet"
                         : d->if_class == 0x08 ? "  (storage)" : d->if_class == 0x03 ? "  (keyboard/mouse)" : d->if_class == 0x09 ? "  (hub)" : "";
        SAY("  %04x:%04x  class %02x, %u endpoints%s", d->vendor, d->product, d->if_class, d->nep, what);
    }
    if (!n) SAY("HavenDOS sees no USB devices at all. Try another USB port (on the back of a desktop), then: usb rescan");
    else SAY("Plugged in after boot? Run usb rescan, then wifi start. To send this: save usb -vv");
}
int rtwu_present(void)
{
    if (dev()) return 1;
    for (int i = 0; i < usb_device_count(); i++) {
        const usb_dev_t *d = usb_device(i);
        if (d && d->valid && (rtwu_is_id(d->vendor, d->product) || (d->vendor == RTW_CD_VID && d->product == RTW_CD_PID))) return 1;
    }
    return 0;
}
#else
int rtwu_test_find(void);
static int find_card(void) { return rtwu_test_find(); }
static int eject_cd(void) { return -1; }
void rtwu_list_usb(line_fn line) { (void)line; }
int rtwu_present(void) { return 1; }
#endif

/* ── bring-up (rtw_chip_efuse_info_setup, rtw_power_on, rtw_core_start) ── */
#define RCR_BASE  0xF410400Eu   /* rtwdev->hal.rcr: APP_FCS|MIC|ICV|PHYSTS, PKTCTL_DLEN, HTC_LOC, AB, AM, APM, VHT_DACK */
#define RCR_CBSSID ((1u << 6) | (1u << 7))
static const char *mac_str(const uint8_t *m)
{
    static char s[18];
    klog_snprintf(s, sizeof s, "%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
    return s;
}
static void write_mac(uint32_t a, const uint8_t *m) { for (int i = 0; i < 6; i++) w8(a + (uint32_t)i, m[i]); }
static int io_dead(const char *what)
{
    if (g_io_err <= 50) return 0;
    SAY("The adapter stopped answering over USB during %s (%u failed transfers). Unplug it and plug it in again.", what, g_io_err);
    return 1;
}
int rtwu_start(line_fn line)
{
    g_line = line ? line : quiet_line;
    if (g_fw_up && find_card()) return 0;
    g_fw_up = 0;
    if (!find_card()) {
        if (eject_cd() < 0) { SAY("No Realtek RTL8821CU adapter found on USB."); rtwu_list_usb(line); return -1; }
    }
    g_io_err = 0; g_boundary = 0;
    {
#ifndef RTWU_TEST
        const usb_dev_t *d = dev();
        SAY("Realtek RTL8821CU %04x:%04x on %s USB; %d send endpoints. Starting it (about 10 s)...", d->vendor, d->product,
            d->speed == USB_SPEED_SUPER ? "5 Gb/s" : d->speed == USB_SPEED_HIGH ? "480 Mb/s" : "slow (12 Mb/s)", g_nout);
#endif
    }
    uint32_t t0 = boot_ms();
    if (mac_power_on() < 0 || io_dead("power on")) { SAY("The chip did not power on."); return -1; }
    {   /* rtw_chip_parameter_setup */
        uint32_t c = r32(0xF0);
        g_cut = (uint8_t)((c >> 12) & 0xf);
    }
    if (read_efuse() < 0 || io_dead("the efuse")) { SAY("Reading the chip's settings (efuse) failed."); return -1; }
    rtwu_set_cond(g_cut, g_pkg, g_rfe_full);
    if (!(g_rfe == 0 || g_rfe == 2 || g_rfe == 4 || g_rfe == 6))
        SAY("(antenna layout %u is not one Linux lists for this chip; trying anyway)", (uint32_t)g_rfe);
    power_switch(0);                                      /* rtw_chip_efuse_disable */
    if (mac_power_on() < 0 || io_dead("power on")) { SAY("The chip did not power on the second time."); return -1; }
    if (download_fw() < 0 || io_dead("the firmware")) { SAY("The firmware did not load."); return -1; }
    if (mac_init() < 0 || io_dead("the MAC setup")) { SAY("The MAC setup failed."); return -1; }
    phy_set_param();
    if (io_dead("the radio tables")) return -1;
    send_general_info();
    send_phydm_info();
    coex_wifi_only();
    w32(0x608, RCR_BASE);
    write_mac(0x610, g_mac);                              /* port 0 MAC address */
    w32_mask(0x100, 0x30000, 0);                          /* net type: no link */
    w8(0x550, 0x08);                                      /* BCN_CTRL: EN_BCN_FUNCTION */
    tune(1);
    if (io_dead("the first channel")) return -1;
    g_fw_up = 1;
    SAY("Ready: firmware %u.%u, MAC %s, chip cut %u, antenna layout %u (%u ms).", (uint32_t)g_fw_ver, (uint32_t)FW_DATA[6],
        mac_str(g_mac), (uint32_t)g_cut, (uint32_t)g_rfe, boot_ms() - t0);
    return 0;
}

/* ── what a scan found (as drivers/mt7902.c) ──────────────────────────── */
typedef struct {
    uint8_t bssid[6]; char ssid[33]; int ch, rssi, sec, seen;
    uint8_t rates[16], nrates; uint16_t bint, cap; uint8_t group, psk;
} bss_t;
#define MAX_BSS 32
static bss_t g_bss[MAX_BSS]; static int g_nbss;
enum { SEC_OPEN, SEC_WEP, SEC_WPA, SEC_WPA2, SEC_WPA3 };
static const char *const SEC_NAME[] = { "open", "WEP", "WPA", "WPA2", "WPA3" };
static bss_t g_cur; static const bss_t *g_jb;
static int g_scanning;
static uint32_t g_last_bcn;

void rtwu_parse_beacon(const uint8_t *p, uint32_t len, int rssi, int cur_ch)
{
    if (len < 36) return;
    const uint8_t *end = p + len, *bssid = p + 16;
    uint16_t cap = (uint16_t)(p[34] | p[35] << 8);
    int ch = cur_ch, sec = (cap & 0x10) ? SEC_WEP : SEC_OPEN;
    char ssid[33] = "";
    uint8_t rates[16], nrates = 0, group = 0, psk = 0;
    for (const uint8_t *ie = p + 36; ie + 2 <= end && ie + 2 + ie[1] <= end; ie += 2 + ie[1]) {
        uint8_t id = ie[0], l = ie[1];
        const uint8_t *v = ie + 2;
        if ((id == 1 || id == 50) && l) for (int k = 0; k < l && nrates < 16; k++) rates[nrates++] = v[k];
        if (id == 0 && l <= 32) { int k = 0; for (; k < l; k++) ssid[k] = (v[k] >= 32 && v[k] < 127) ? (char)v[k] : '?'; ssid[k] = 0; }
        else if (id == 3 && l >= 1) ch = v[0];
        else if (id == 61 && l >= 1 && cur_ch > 14) ch = v[0];
        else if (id == 48 && l >= 8) {
            if (sec < SEC_WPA2) sec = SEC_WPA2;
            group = v[5];
            uint32_t npw = (uint32_t)(v[6] | v[7] << 8);
            const uint8_t *a = v + 8 + 4 * npw;
            if (a + 2 <= v + l) {
                uint32_t nak = (uint32_t)(a[0] | a[1] << 8);
                for (uint32_t k = 0; k < nak && a + 2 + 4 * k + 4 <= v + l; k++) {
                    const uint8_t *s4 = a + 2 + 4 * k;
                    if (s4[0] == 0x00 && s4[1] == 0x0f && s4[2] == 0xac) {
                        if (s4[3] == 2) psk = 1;
                        if (s4[3] == 8 || s4[3] == 24) sec = SEC_WPA3;
                    }
                }
            }
        }
        else if (id == 221 && l >= 4 && v[0] == 0x00 && v[1] == 0x50 && v[2] == 0xf2 && v[3] == 1 && sec < SEC_WPA) sec = SEC_WPA;
    }
    if (sec == SEC_WPA3 && psk) sec = SEC_WPA2;          /* WPA2/WPA3 transition: PSK works */
    if (ch != cur_ch && cur_ch) return;                  /* heard from the next channel over */
    for (int i = 0; i < g_nbss; i++)
        if (!memcmp(g_bss[i].bssid, bssid, 6)) {
            if (rssi && (rssi > g_bss[i].rssi || !g_bss[i].rssi)) g_bss[i].rssi = rssi;
            if (!g_bss[i].ssid[0] && ssid[0]) memcpy(g_bss[i].ssid, ssid, sizeof ssid);
            g_bss[i].seen++;
            return;
        }
    if (g_nbss >= MAX_BSS) return;
    bss_t *n = &g_bss[g_nbss++];
    memset(n, 0, sizeof *n);
    memcpy(n->bssid, bssid, 6); memcpy(n->ssid, ssid, sizeof ssid);
    n->ch = ch; n->rssi = rssi; n->sec = sec; n->seen = 1;
    memcpy(n->rates, rates, nrates); n->nrates = nrates;
    n->bint = (uint16_t)(p[32] | p[33] << 8); n->cap = cap; n->group = group; n->psk = psk;
}
int rtwu_scan_count_test(void) { return g_nbss; }

/* ── frames out ───────────────────────────────────────────────────────── */
static uint16_t g_sn;
static int g_rate_fixed;
static int has_rate(const bss_t *b, uint8_t r500k)
{
    for (int i = 0; b && i < b->nrates; i++) if ((b->rates[i] & 0x7f) == r500k) return 1;
    return 0;
}
static uint8_t basic_rate(void)
{
    if (g_cur_ch > 14) return 0x04;                       /* 6 Mb/s */
    if (g_jb && !has_rate(g_jb, 2) && has_rate(g_jb, 12)) return 0x04;   /* a g-only network */
    return 0x00;                                          /* 1 Mb/s */
}
/* data rate from the signal: no TX reports here, so chosen with margin */
uint8_t rtwu_data_rate(int rssi, int ch, int ofdm_ok, int fixed)
{
    if (fixed) return ch > 14 || ofdm_ok == 2 ? 0x04 : 0x00;
    if (!ofdm_ok) return 0x03;                            /* 802.11b only: 11 Mb/s */
    if (!rssi) return 0x08;                               /* unknown: 24 Mb/s */
    if (rssi >= -60) return 0x0b;                         /* 54 */
    if (rssi >= -67) return 0x09;                         /* 36 */
    if (rssi >= -74) return 0x08;                         /* 24 */
    if (rssi >= -80) return 0x06;                         /* 12 */
    return 0x04;                                          /* 6 */
}
static int tx_frame(const uint8_t *f, uint32_t len, int mgmt, uint8_t rate)
{
    txinfo_t t; memset(&t, 0, sizeof t);
    t.size = len; t.offset = TX_DESC_SZ; t.ls = 1; t.use_rate = 1; t.dis_fb = 1; t.rate = rate;
    t.bmc = (f[4] & 1) ? 1 : 0;
    if (mgmt) { t.qsel = QSEL_MGMT; t.dis_qselseq = 1; t.en_hwseq = 1; }
    else { t.qsel = QSEL_TID0; t.rate_id = g_cur_ch > 14 ? 7 : 6; t.seq = (uint32_t)(f[22] >> 4 | f[23] << 4); }
    return tx_raw(&t, f, len);
}
static void mgmt_hdr(uint8_t *f, uint8_t fc0, const uint8_t *a1, const uint8_t *a3)
{
    memset(f, 0, 24);
    f[0] = fc0;
    memcpy(f + 4, a1, 6); memcpy(f + 10, g_mac, 6); memcpy(f + 16, a3, 6);
}
static void probe_req(void)
{
    static const uint8_t bc[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
    uint8_t f[64]; int o = 24;
    mgmt_hdr(f, 0x40, bc, bc);
    f[o++] = 0; f[o++] = 0;                               /* any network */
    if (g_cur_ch <= 14) {
        static const uint8_t r[] = { 1, 8, 0x82, 0x84, 0x8b, 0x96, 0x0c, 0x12, 0x18, 0x24, 50, 4, 0x30, 0x48, 0x60, 0x6c };
        memcpy(f + o, r, sizeof r); o += (int)sizeof r;
    } else {
        static const uint8_t r[] = { 1, 8, 0x8c, 0x12, 0x98, 0x24, 0xb0, 0x48, 0x60, 0x6c };
        memcpy(f + o, r, sizeof r); o += (int)sizeof r;
    }
    tx_frame(f, (uint32_t)o, 1, g_cur_ch > 14 ? 0x04 : 0x00);
}

/* ── CCMP, here instead of in the chip (802.11-2020 12.5.3) ──────────── */
void rtwu_ccmp_blocks(const uint8_t *h, const uint8_t pn[6], uint8_t nonce[13], uint8_t *aad, uint32_t *alen)
{
    uint8_t fc0 = h[0], fc1 = h[1];
    int data = (fc0 & 0x0c) == 0x08, qos = data && (fc0 & 0x80), a4 = (fc1 & 3) == 3;
    uint32_t n = 22;
    aad[0] = data ? (uint8_t)(fc0 & 0x8f) : fc0;
    aad[1] = (uint8_t)((fc1 & ~(0x08 | 0x10 | 0x20)) | 0x40);
    if (qos) aad[1] &= (uint8_t)~0x80;
    memcpy(aad + 2, h + 4, 18);
    aad[20] = h[22] & 0x0f; aad[21] = 0;
    if (a4) { memcpy(aad + 22, h + 24, 6); n = 28; }
    uint8_t tid = 0;
    if (qos) { tid = h[a4 ? 30 : 24] & 0x0f; aad[n] = tid; aad[n + 1] = 0; n += 2; }
    nonce[0] = tid;
    memcpy(nonce + 1, h + 10, 6);
    for (int i = 0; i < 6; i++) nonce[7 + i] = pn[5 - i];
    *alen = n;
}
/* in place; returns 0, or -1 when decrypting and the MIC is wrong */
int rtwu_ccmp(int enc, const uint8_t key[16], const uint8_t *hdr, const uint8_t pn[6], uint8_t *data, uint32_t dlen, uint8_t mic[8])
{
    br_aes_big_ctrcbc_keys k; br_ccm_context c;
    uint8_t nonce[13], aad[32], tag[16]; uint32_t alen;
    rtwu_ccmp_blocks(hdr, pn, nonce, aad, &alen);
    br_aes_big_ctrcbc_init(&k, key, 16);
    br_ccm_init(&c, &k.vtable);
    if (!br_ccm_reset(&c, nonce, 13, alen, dlen, 8)) return -1;
    br_ccm_aad_inject(&c, aad, alen);
    br_ccm_flip(&c);
    br_ccm_run(&c, enc, data, dlen);
    br_ccm_get_tag(&c, tag);
    if (enc) { memcpy(mic, tag, 8); return 0; }
    uint8_t d = 0;
    for (int i = 0; i < 8; i++) d |= (uint8_t)(tag[i] ^ mic[i]);
    return d ? -1 : 0;
}

/* ── keys and the handshake (as drivers/mt7902.c) ─────────────────────── */
static uint8_t g_ptk[48], g_gtk[32], g_gtk_len, g_gtk_id, g_have_tk, g_have_gtk;
static uint8_t g_snonce[32], g_replay[8], g_pmk_keep[32], g_pmk[32]; static int g_have_pmk;
static uint8_t g_rsn_ie[22]; static uint32_t g_rsn_len;
static uint64_t g_pn;
static const uint8_t *g_kck = g_ptk;
static int g_eapol_protect;
static uint8_t g_eapol_buf[256]; static uint32_t g_eapol_len; static volatile int g_eapol;
static uint32_t g_rx_mic_bad, g_rx_nokey, g_group_tkip_drop;

static void hmac_sha1(const uint8_t *k, uint32_t kl, const uint8_t *d, uint32_t dl, uint8_t out[20])
{
    br_hmac_key_context kc; br_hmac_context c;
    br_hmac_key_init(&kc, &br_sha1_vtable, k, kl);
    br_hmac_init(&c, &kc, 0); br_hmac_update(&c, d, dl); br_hmac_out(&c, out);
}
static void make_ptk(const uint8_t pmk[32], const uint8_t *aa, const uint8_t *spa, const uint8_t *an, const uint8_t *sn, uint8_t ptk[48])
{
    static const char lab[] = "Pairwise key expansion";
    uint8_t d[sizeof lab + 6 + 6 + 32 + 32 + 1], h[20];
    uint32_t o = sizeof lab;
    memcpy(d, lab, sizeof lab);
    int ma = memcmp(aa, spa, 6) < 0, mn = memcmp(an, sn, 32) < 0;
    memcpy(d + o, ma ? aa : spa, 6); o += 6; memcpy(d + o, ma ? spa : aa, 6); o += 6;
    memcpy(d + o, mn ? an : sn, 32); o += 32; memcpy(d + o, mn ? sn : an, 32); o += 32;
    for (int i = 0; i * 20 < 48; i++) {
        d[o] = (uint8_t)i;
        hmac_sha1(pmk, 32, d, o + 1, h);
        memcpy(ptk + i * 20, h, (48 - i * 20) < 20 ? (uint32_t)(48 - i * 20) : 20);
    }
}
static void new_snonce(const uint8_t *anonce)
{
    br_sha1_context c; uint8_t h[20]; uint32_t r[8];
    for (int i = 0; i < 8; i++) r[i] = entropy_u32();
    br_sha1_init(&c); br_sha1_update(&c, r, sizeof r); br_sha1_update(&c, g_mac, 6); br_sha1_update(&c, anonce, 32); br_sha1_out(&c, h);
    memcpy(g_snonce, h, 20);
    for (int i = 0; i < 8; i++) r[i] = entropy_u32();
    br_sha1_init(&c); br_sha1_update(&c, r, sizeof r); br_sha1_update(&c, h, 20); br_sha1_out(&c, h);
    memcpy(g_snonce + 20, h, 12);
}

/* a data frame to the router: LLC/SNAP + payload in `l`, encrypted when keys are in */
static uint32_t g_wtx, g_wrx;
static int send_data(const uint8_t *da, const uint8_t *l, uint32_t ll, int protect, int low)
{
    static uint8_t f[24 + 8 + 1600 + 8];
    if (!g_jb || ll > 1600) return -1;
    memset(f, 0, 24);
    f[0] = 0x08; f[1] = (uint8_t)(0x01 | (protect ? 0x40 : 0));
    memcpy(f + 4, g_jb->bssid, 6); memcpy(f + 10, g_mac, 6); memcpy(f + 16, da, 6);
    g_sn = (uint16_t)((g_sn + 1) & 0xfff);
    f[22] = (uint8_t)(g_sn << 4); f[23] = (uint8_t)(g_sn >> 4);
    uint32_t o = 24;
    if (protect) {
        uint8_t pn[6];
        g_pn++;
        for (int i = 0; i < 6; i++) pn[i] = (uint8_t)(g_pn >> (8 * i));
        f[24] = pn[0]; f[25] = pn[1]; f[26] = 0; f[27] = 0x20; f[28] = pn[2]; f[29] = pn[3]; f[30] = pn[4]; f[31] = pn[5];
        o = 32;
        memcpy(f + o, l, ll);
        rtwu_ccmp(1, g_ptk + 32, f, pn, f + o, ll, f + o + ll);
        o += ll + 8;
    } else { memcpy(f + o, l, ll); o += ll; }
    int ofdm = has_rate(g_jb, 12) ? (has_rate(g_jb, 2) ? 1 : 2) : 0;
    if (g_cur_ch > 14) ofdm = 2;
    uint8_t rate = low ? basic_rate() : rtwu_data_rate(g_jb->rssi, g_cur_ch, ofdm, g_rate_fixed);
    g_wtx++;
    return tx_frame(f, o, 0, rate);
}
static int send_eapol(uint8_t ver, uint16_t info, const uint8_t *nonce, const uint8_t *kd, uint32_t kdl)
{
    static uint8_t b[8 + 99 + 64];
    static const uint8_t llc[8] = { 0xaa, 0xaa, 3, 0, 0, 0, 0x88, 0x8e };
    memset(b, 0, sizeof b);
    memcpy(b, llc, 8);
    uint8_t *e = b + 8;
    uint32_t len = 99 + kdl;
    e[0] = ver; e[1] = 3; e[2] = (uint8_t)((len - 4) >> 8); e[3] = (uint8_t)(len - 4);
    e[4] = 2;
    e[5] = (uint8_t)(info >> 8); e[6] = (uint8_t)info;
    memcpy(e + 9, g_replay, 8);
    if (nonce) memcpy(e + 17, nonce, 32);
    e[97] = (uint8_t)(kdl >> 8); e[98] = (uint8_t)kdl;
    if (kdl) memcpy(e + 99, kd, kdl);
    { uint8_t h[20]; memset(e + 81, 0, 16); hmac_sha1(g_kck, 16, e, len, h); memcpy(e + 81, h, 16); }
    return send_data(g_jb->bssid, b, 8 + len, g_eapol_protect && g_have_tk, 1);
}
static void take_gtk(const uint8_t *kd, uint32_t n)
{
    for (uint32_t o = 0; o + 2 <= n && kd[o] != 0; o += 2u + kd[o + 1])
        if (kd[o] == 0xdd && kd[o + 1] >= 6 + 16 && o + 2u + kd[o + 1] <= n &&
            kd[o + 2] == 0x00 && kd[o + 3] == 0x0f && kd[o + 4] == 0xac && kd[o + 5] == 1) {
            g_gtk_id = kd[o + 6] & 3;
            g_gtk_len = (uint8_t)(kd[o + 1] - 6); if (g_gtk_len > 32) g_gtk_len = 32;
            memcpy(g_gtk, kd + o + 8, g_gtk_len);
        }
}
static int handshake(const uint8_t *pmk_in)
{
    const bss_t *b = g_jb;
    uint8_t pmk[32], anonce[32];
    memcpy(pmk, pmk_in, 32);
    g_kck = g_ptk; g_eapol_protect = 0;
    static uint8_t m1[256];
    memcpy(m1, g_eapol_buf, sizeof m1);
    g_eapol = 0;
    pump(30, 0);                                          /* message 1 again meanwhile? answer the newest */
    if (g_eapol && !((g_eapol_buf[5] << 8 | g_eapol_buf[6]) & 0x0100)) memcpy(m1, g_eapol_buf, sizeof m1);
    else memcpy(g_eapol_buf, m1, sizeof m1);
    uint8_t ver = g_eapol_buf[0];
    memcpy(anonce, g_eapol_buf + 17, 32);
    memcpy(g_replay, g_eapol_buf + 9, 8);
    new_snonce(anonce);
    make_ptk(pmk, b->bssid, g_mac, anonce, g_snonce, g_ptk);
    int repeats = 0;
    for (int tries = 0; tries < 3; tries++) {
        g_eapol = 0;
        if (send_eapol(ver, 0x010a, g_snonce, g_rsn_ie, g_rsn_len) < 0) { SAY("Message 2 did not go out over USB."); return -1; }
        if (!tries) SAY("Sent message 2 of 4. Waiting for message 3...");
        pump(1500, &g_eapol);
        if (g_eapol) pump(20, 0);
        if (!g_eapol) continue;
        uint8_t *e = g_eapol_buf;
        uint16_t info = (uint16_t)(e[5] << 8 | e[6]);
        if (!(info & 0x0100)) {                           /* message 1 again */
            memcpy(g_replay, e + 9, 8); repeats++;
            if (memcmp(e + 17, anonce, 32)) { memcpy(anonce, e + 17, 32); make_ptk(pmk, b->bssid, g_mac, anonce, g_snonce, g_ptk); }
            continue;
        }
        uint32_t len = 4u + (uint32_t)(e[2] << 8 | e[3]);
        if (len > g_eapol_len || len < 99) { SAY("Message 3 is cut short."); return -1; }
        uint8_t mic[16], h[20];
        memcpy(mic, e + 81, 16); memset(e + 81, 0, 16);
        hmac_sha1(g_ptk, 16, e, len, h);
        if (memcmp(mic, h, 16)) { SAY("Message 3's check (MIC) does not match: the password is wrong."); return -2; }
        if (memcmp(e + 17, anonce, 32)) { SAY("Message 3 has a different ANonce than message 1."); return -1; }
        memcpy(g_replay, e + 9, 8);
        uint32_t kdl = (uint32_t)(e[97] << 8 | e[98]);
        g_gtk_len = 0;
        if ((info & 0x1000) && kdl >= 24 && kdl % 8 == 0 && 99 + kdl <= len) {
            static uint8_t kd[256];
            if (kdl - 8 > sizeof kd || !wpa_unwrap(g_ptk + 16, e + 99, (kdl - 8) / 8, kd)) { SAY("The group key did not unwrap."); return -1; }
            take_gtk(kd, kdl - 8);
        }
        SAY("Message 3 of 4 checks out (MIC good)%s.", g_gtk_len ? ", group key received" : "");
        if (send_eapol(ver, 0x030a, 0, 0, 0) < 0) { SAY("Message 4 did not go out over USB."); return -1; }
        SAY("Sent message 4 of 4.");
        g_have_tk = 1; g_pn = 0;
        g_have_gtk = g_gtk_len >= 16;
        if (b->group != 4 && b->group) SAY("(this router's group cipher is %s: broadcasts from it will not be readable)", b->group == 2 ? "TKIP" : "not CCMP");
        memcpy(g_pmk, pmk, 32); g_have_pmk = 1;
        memset(pmk, 0, 32);
        return 0;
    }
    SAY("No message 3 came; the router sent message 1 again %d times.%s", repeats,
        repeats ? " Most likely the password (capitals count)." : "");
    return -1;
}

/* rekeys while connected: group key handshake, or a new 4-way */
static uint8_t g_ptk_new[48], g_anonce_new[32];
static int g_ptk_rekey, g_in_eapol, g_connected;
static uint32_t g_rekey_group, g_rekey_ptk, g_rekey_bad;
static void eapol_connected(void)
{
    if (!g_eapol || g_in_eapol || !g_connected || !g_jb) return;
    g_in_eapol = 1; g_eapol = 0;
    static uint8_t e[256]; uint32_t n = g_eapol_len;
    memcpy(e, g_eapol_buf, n);
    uint16_t info; uint8_t ver; uint32_t len;
    if (n < 99 || e[1] != 3) goto out;
    info = (uint16_t)(e[5] << 8 | e[6]); ver = (uint8_t)(info & 7);
    len = 4u + (uint32_t)(e[2] << 8 | e[3]);
    if (len > n || len < 99) goto out;
    if (memcmp(e + 9, g_replay, 8) <= 0) { g_rekey_bad++; goto out; }
    if (info & 0x0008) {
        if (!(info & 0x0100)) {                           /* message 1 of a new 4-way */
            if (!g_have_pmk) goto out;
            new_snonce(e + 17);
            memcpy(g_anonce_new, e + 17, 32);
            memcpy(g_replay, e + 9, 8);
            make_ptk(g_pmk, g_jb->bssid, g_mac, g_anonce_new, g_snonce, g_ptk_new);
            g_kck = g_ptk_new; g_eapol_protect = 1;
            send_eapol(e[0], (uint16_t)(0x0108 | ver), g_snonce, g_rsn_ie, g_rsn_len);
            g_kck = g_ptk; g_ptk_rekey = 1;
            klog(KLOG_INFO, "rtw: the router started a new pairwise key");
        } else if (g_ptk_rekey) {                         /* message 3 */
            uint8_t mic[16], h[20];
            memcpy(mic, e + 81, 16); memset(e + 81, 0, 16);
            hmac_sha1(g_ptk_new, 16, e, len, h);
            if (memcmp(mic, h, 16) || memcmp(e + 17, g_anonce_new, 32)) { g_rekey_bad++; goto out; }
            memcpy(g_replay, e + 9, 8);
            uint32_t kdl = (uint32_t)(e[97] << 8 | e[98]);
            g_gtk_len = 0;
            if ((info & 0x1000) && kdl >= 24 && kdl % 8 == 0 && 99 + kdl <= len) {
                static uint8_t kd[256];
                if (kdl - 8 <= sizeof kd && wpa_unwrap(g_ptk_new + 16, e + 99, (kdl - 8) / 8, kd)) take_gtk(kd, kdl - 8);
            }
            g_kck = g_ptk_new; g_eapol_protect = 1;
            send_eapol(e[0], (uint16_t)(0x0308 | ver), 0, 0, 0);   /* still under the old key */
            memcpy(g_ptk, g_ptk_new, 48); g_pn = 0;
            g_kck = g_ptk;
            memset(g_ptk_new, 0, sizeof g_ptk_new);
            g_ptk_rekey = 0;
            if (g_gtk_len >= 16) g_have_gtk = 1;
            g_rekey_ptk++;
            klog(KLOG_OK, "rtw: new pairwise key in use");
        }
    } else if ((info & 0x0100) && (info & 0x0080)) {      /* group 1/2 */
        uint8_t mic[16], h[20];
        memcpy(mic, e + 81, 16); memset(e + 81, 0, 16);
        hmac_sha1(g_ptk, 16, e, len, h);
        if (memcmp(mic, h, 16)) { g_rekey_bad++; goto out; }
        uint32_t kdl = (uint32_t)(e[97] << 8 | e[98]);
        if (!(info & 0x1000) || kdl < 24 || kdl % 8 || 99 + kdl > len) { g_rekey_bad++; goto out; }
        static uint8_t kd[256];
        if (kdl - 8 > sizeof kd || !wpa_unwrap(g_ptk + 16, e + 99, (kdl - 8) / 8, kd)) { g_rekey_bad++; goto out; }
        g_gtk_len = 0;
        take_gtk(kd, kdl - 8);
        memset(kd, 0, sizeof kd);
        if (g_gtk_len < 16) { g_rekey_bad++; goto out; }
        memcpy(g_replay, e + 9, 8);
        g_kck = g_ptk; g_eapol_protect = 1;
        send_eapol(e[0], (uint16_t)(0x0300 | ver), 0, 0, 0);
        g_have_gtk = 1;
        g_rekey_group++;
        klog(KLOG_OK, "rtw: new group key (id %u)", (uint32_t)g_gtk_id);
    }
out:
    g_in_eapol = 0;
}

/* ── frames in ────────────────────────────────────────────────────────── */
#define WQ_N 64
static uint8_t  g_wq[WQ_N][1536]; static uint16_t g_wql[WQ_N];
static int      g_wqh, g_wqt, g_netdev = -1;
static int      g_auth_st = -1, g_assoc_st = -1, g_aid; static volatile int g_got_auth, g_got_assoc;
static int      g_lost; static uint16_t g_lost_reason;
static uint32_t g_jrx;

static void on_data(const uint8_t *fin, uint32_t len)
{
    static uint8_t f[2400];
    if (len > sizeof f || len < 24) return;
    uint8_t fc0 = fin[0], fc1 = fin[1];
    if ((fc1 & 3) != 2) return;                           /* FromDS only */
    if (memcmp(fin + 10, g_jb->bssid, 6)) return;
    if (!(fin[4] & 1) && memcmp(fin + 4, g_mac, 6)) return;
    if (!memcmp(fin + 16, g_mac, 6)) return;              /* our own broadcast, coming back */
    uint32_t hl = 24;
    if (fc0 & 0x80) hl += 2;
    if ((fc0 & 0x80) && (fc1 & 0x80)) hl += 4;
    memcpy(f, fin, len);
    if (fc1 & 0x40) {
        if (len < hl + 16) return;
        uint8_t *c = f + hl;
        if (!(c[3] & 0x20)) return;
        const uint8_t *key = 0;
        if (f[4] & 1) {
            if (g_jb->group == 2) { g_group_tkip_drop++; return; }
            if (g_have_gtk && (c[3] >> 6) == g_gtk_id) key = g_gtk;
        } else if (g_have_tk) key = g_ptk + 32;
        if (!key) { g_rx_nokey++; return; }
        uint8_t pn[6] = { c[0], c[1], c[4], c[5], c[6], c[7] };
        uint32_t dl = len - hl - 16;
        if (rtwu_ccmp(0, key, f, pn, c + 8, dl, c + 8 + dl) < 0) { g_rx_mic_bad++; return; }
        memmove(c, c + 8, dl);
        len = hl + dl;
    }
    if ((fc0 & 0x40) || len < hl + 8) return;             /* null data */
    const uint8_t *l = f + hl;
    if (l[0] != 0xaa || l[1] != 0xaa || l[2] != 3) return;
    if (l[6] == 0x88 && l[7] == 0x8e) {                   /* EAPOL */
        g_eapol_len = len - hl - 8; if (g_eapol_len > sizeof g_eapol_buf) g_eapol_len = sizeof g_eapol_buf;
        memcpy(g_eapol_buf, l + 8, g_eapol_len); g_eapol++;
        return;
    }
    if (!g_connected) return;
    uint32_t pl = len - hl - 8;
    if (pl + 14 > 1536) return;
    int nx = (g_wqh + 1) % WQ_N;
    if (nx == g_wqt) return;
    uint8_t *e = g_wq[g_wqh];
    memcpy(e, f + 4, 6); memcpy(e + 6, f + 16, 6);        /* DA = A1, SA = A3 */
    memcpy(e + 12, l + 6, 2 + pl);
    g_wql[g_wqh] = (uint16_t)(14 + pl);
    g_wqh = nx; g_wrx++;
}
static void on_frame(const uint8_t *f, uint32_t len, int rssi)
{
    uint8_t fc0 = f[0];
    uint32_t type = (fc0 >> 2) & 3;
    if (type == 0 && len >= 24) {
        uint8_t st = fc0 >> 4;
        if ((st == 8 || st == 5) && g_scanning) { rtwu_parse_beacon(f, len, rssi, g_cur_ch); return; }
        if (!g_jb || memcmp(f + 16, g_jb->bssid, 6)) return;
        g_jrx++;
        if (st == 8) { g_last_bcn = boot_ms(); if (rssi) g_cur.rssi = (g_cur.rssi * 3 + rssi) / 4; return; }
        if (memcmp(f + 4, g_mac, 6) && !(f[4] & 1)) return;
        if (st == 11 && len >= 30) { g_auth_st = f[28] | f[29] << 8; g_got_auth = 1; }
        else if ((st == 1 || st == 3) && len >= 30) { g_assoc_st = f[26] | f[27] << 8; g_aid = (f[28] | f[29] << 8) & 0x3fff; g_got_assoc = 1; }
        else if ((st == 12 || st == 10) && g_connected && !g_lost) { g_lost = 1; g_lost_reason = len >= 26 ? (uint16_t)(f[24] | f[25] << 8) : 0; }
        return;
    }
    if (type == 2 && g_jb) { g_jrx++; on_data(f, len); }
}

/* ── scan ─────────────────────────────────────────────────────────────── */
/* klog_snprintf() has no widths, so the columns are filled by hand */
#define NAME_OF(i) (g_bss[i].ssid[0] ? g_bss[i].ssid : "(hidden)")
static const char *blanks(int n) { static const char s[] = "                                "; return s + sizeof s - 1 - (n < 0 ? 0 : n > 32 ? 32 : n); }
static void sort_bss(void)
{
    for (int i = 1; i < g_nbss; i++)
        for (int j = i; j > 0 && g_bss[j].rssi > g_bss[j - 1].rssi; j--) { bss_t t = g_bss[j]; g_bss[j] = g_bss[j - 1]; g_bss[j - 1] = t; }
}
static const uint8_t SCAN_CH[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13,
    36, 40, 44, 48, 52, 56, 60, 64, 100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140, 149, 153, 157, 161, 165 };
int rtwu_scan(line_fn line)
{
    g_line = line ? line : quiet_line;
    if (!g_fw_up || !find_card()) { SAY("Starting the adapter first..."); g_fw_up = 0; if (rtwu_start(line) < 0) return -1; }
    SAY("Listening on every channel (about 6 s)...");
    g_nbss = 0; g_scanning = 1;
    g_sink = on_frame;
    w32(0x608, RCR_BASE);                                 /* beacons from every network */
    uint32_t f0 = g_rx_frames;
    for (unsigned i = 0; i < sizeof SCAN_CH; i++) {
        int ch = SCAN_CH[i];
        tune(ch);
        int passive = ch >= 52 && ch <= 144;              /* radar channels: listen only */
        if (!passive) probe_req();
        pump(passive ? 130 : 100, 0);
        if (!passive) { probe_req(); pump(30, 0); }
        if (io_dead("the scan")) { g_scanning = 0; g_fw_up = 0; return -1; }
    }
    g_scanning = 0;
    if (g_connected && g_jb) { tune(g_jb->ch); w32(0x608, RCR_BASE | RCR_CBSSID); }
    else g_sink = 0;
    sort_bss();
    SAY("Found %d networks (%u frames heard):", g_nbss, g_rx_frames - f0);
    for (int i = 0; i < g_nbss; i++)
        SAY("%d. %s%s ch %d%s %d dBm  %s", i + 1, NAME_OF(i), blanks(24 - (int)strlen(NAME_OF(i)) + (i < 9)), g_bss[i].ch,
            blanks(g_bss[i].ch < 10 ? 2 : g_bss[i].ch < 100), g_bss[i].rssi, SEC_NAME[g_bss[i].sec]);
    return 0;
}

/* ── the network stack's NIC ──────────────────────────────────────────── */
static int nic_send(int unit, const void *data, uint16_t len)
{
    (void)unit;
    const uint8_t *e = (const uint8_t *)data;
    static uint8_t l[8 + 1500];
    if (!g_connected || len < 14 || len > 1514) return -1;
    static const uint8_t snap[6] = { 0xaa, 0xaa, 3, 0, 0, 0 };
    memcpy(l, snap, 6);
    memcpy(l + 6, e + 12, (uint32_t)len - 12);
    return send_data(e, l, 6u + len - 12u, g_jb->sec != SEC_OPEN, 0) < 0 ? -1 : 0;
}
static uint16_t nic_recv(int unit, void *buf, uint16_t max)
{
    (void)unit;
    if (!g_connected) return 0;
    if (g_wqt == g_wqh && !g_in_eapol) rx_pump(8);
    if (g_eapol) eapol_connected();
    if (g_wqt == g_wqh) return 0;
    uint16_t n = g_wql[g_wqt] < max ? g_wql[g_wqt] : max;
    memcpy(buf, g_wq[g_wqt], n);
    g_wqt = (g_wqt + 1) % WQ_N;
    return n;
}
static void nic_mac(int unit, uint8_t mac[6]) { (void)unit; memcpy(mac, g_mac, 6); }
static int  nic_link(int unit) { (void)unit; return g_connected; }
static const netdev_ops_t RTW_OPS = { "Wi-Fi (USB)", nic_send, nic_recv, nic_mac, nic_link };

extern int  netdev_register(const netdev_ops_t *ops, uint8_t kind, int unit);
extern int  netdev_set_active(int i);
extern int  dhcp_request(void);
extern void dhcp_set_broadcast_flag(int on);
extern void net_set_ip(uint32_t ip, uint32_t mask, uint32_t gw);
extern uint32_t net_get_ip(void);
extern uint32_t net_get_gw(void);
extern void net_config_source_set(int s);
extern void netdev_unpin(void);

static int go_online(void)
{
    g_connected = 1; g_eapol = 0; g_wqh = g_wqt = 0; g_wrx = g_wtx = 0; g_last_bcn = boot_ms();
    if (g_netdev < 0) g_netdev = netdev_register(&RTW_OPS, NET_BUS_WIFI, 1);
    if (g_netdev < 0) { SAY("The network stack has no room for another NIC."); return -1; }
    netdev_set_active(g_netdev);
    SAY("Wi-Fi is now the network. Asking the router for an address (DHCP)...");
    net_set_ip(0, 0, 0);
    dhcp_set_broadcast_flag(0);
    int got = dhcp_request();
    if (!got) got = dhcp_request();
    dhcp_set_broadcast_flag(1);
    if (got) {
        uint32_t ip = net_get_ip(), gw = net_get_gw();
        SAY("Address %u.%u.%u.%u, router %u.%u.%u.%u. Try: ping 1.1.1.1", ip & 255, (ip >> 8) & 255, (ip >> 16) & 255, ip >> 24,
            gw & 255, (gw >> 8) & 255, (gw >> 16) & 255, gw >> 24);
    } else
        SAY("No address from the router (sent %u frames, got %u back; %u failed the check, %u had no key). save dmesg helps.",
            g_wtx, g_wrx, g_rx_mic_bad, g_rx_nokey);
    return got ? 0 : -1;
}

/* ── join / leave ─────────────────────────────────────────────────────── */
static void leave(int send_deauth)
{
    if (!g_jb) return;
    int was = g_connected;
    g_connected = 0;
    if (send_deauth) {
        uint8_t f[26];
        mgmt_hdr(f, 0xc0, g_jb->bssid, g_jb->bssid);
        f[24] = 3; f[25] = 0;
        tx_frame(f, sizeof f, 1, basic_rate());
    }
    if (g_fw_up) {
        w32(0x608, RCR_BASE);
        w32_mask(0x100, 0x30000, 0);
        w32_mask(0x6a8, 0x7ff, 0);
        { static const uint8_t z[6]; write_mac(0x618, z); }
    }
    g_assoc = 0; g_sink = 0;
    memset(g_ptk, 0, sizeof g_ptk); memset(g_gtk, 0, sizeof g_gtk); memset(g_ptk_new, 0, sizeof g_ptk_new);
    memset(g_pmk, 0, sizeof g_pmk); g_have_pmk = 0; g_have_tk = 0; g_have_gtk = 0; g_ptk_rekey = 0;
    g_eapol_protect = 0; g_kck = g_ptk;
    if (was && g_netdev >= 0) { net_set_ip(0, 0, 0); net_config_source_set(0); netdev_unpin(); }
}
static int join_once(const bss_t *b, const uint8_t *pmk, int want_hs)
{
    g_auth_st = g_assoc_st = -1; g_aid = 0; g_eapol = 0; g_jrx = 0; g_got_auth = g_got_assoc = 0;
    g_connected = 0; g_lost = 0; g_assoc = 0; g_have_tk = g_have_gtk = 0;
    g_eapol_protect = 0; g_kck = g_ptk;
    int rc = -1;
    tune(b->ch);
    write_mac(0x618, b->bssid);
    w32(0x608, RCR_BASE);
    g_sink = on_frame;
    if (!do_iqk()) SAY("(the transmitter calibration did not report back; going on)");
    SAY("On channel %d. Authenticating...", b->ch);
    for (int t = 0; t < 3 && !g_got_auth; t++) {
        uint8_t f[30];
        mgmt_hdr(f, 0xb0, b->bssid, b->bssid);
        f[24] = 0; f[25] = 0; f[26] = 1; f[27] = 0; f[28] = 0; f[29] = 0;
        if (tx_frame(f, sizeof f, 1, basic_rate()) < 0) { SAY("The authentication frame did not go out over USB."); goto out; }
        pump(300, &g_got_auth);
    }
    if (g_auth_st < 0) { SAY("No answer to authentication (%u frames from the router heard).", g_jrx); goto out; }
    if (g_auth_st) { SAY("The router refused authentication: status %d.", g_auth_st); goto out; }
    SAY("Authenticated. Associating...");
    for (int t = 0; t < 3 && !g_got_assoc; t++) {
        static uint8_t f[200];
        mgmt_hdr(f, 0x00, b->bssid, b->bssid);
        int o = 24;
        uint16_t cap = (uint16_t)(0x0001 | (b->cap & 0x0420) | (b->sec != SEC_OPEN ? 0x0010 : 0));
        f[o++] = (uint8_t)cap; f[o++] = (uint8_t)(cap >> 8);
        f[o++] = 10; f[o++] = 0;
        int sl = (int)strlen(b->ssid);
        f[o++] = 0; f[o++] = (uint8_t)sl; memcpy(f + o, b->ssid, (uint32_t)sl); o += sl;
        int n1 = b->nrates > 8 ? 8 : b->nrates;
        f[o++] = 1; f[o++] = (uint8_t)n1; memcpy(f + o, b->rates, (uint32_t)n1); o += n1;
        if (b->nrates > 8) { f[o++] = 50; f[o++] = (uint8_t)(b->nrates - 8); memcpy(f + o, b->rates + 8, (uint32_t)(b->nrates - 8)); o += b->nrates - 8; }
        if (b->sec == SEC_WPA2) {
            static const uint8_t rsn[] = { 48, 20, 1, 0, 0x00, 0x0f, 0xac, 4, 1, 0, 0x00, 0x0f, 0xac, 4, 1, 0, 0x00, 0x0f, 0xac, 2, 0, 0 };
            memcpy(f + o, rsn, sizeof rsn);
            if (b->group) f[o + 7] = b->group;
            memcpy(g_rsn_ie, f + o, sizeof rsn); g_rsn_len = sizeof rsn;
            o += (int)sizeof rsn;
        }
        if (tx_frame(f, (uint32_t)o, 1, basic_rate()) < 0) { SAY("The association frame did not go out over USB."); goto out; }
        pump(400, &g_got_assoc);
    }
    if (g_assoc_st < 0) { SAY("No answer to the association request."); goto out; }
    if (g_assoc_st) { SAY("The router refused the association: status %d.", g_assoc_st); goto out; }
    SAY("Associated, AID %d.", g_aid);
    g_assoc = 1;
    /* rtw_vif_assoc_changed: linked, our AID, and only our network's frames */
    w32_mask(0x100, 0x30000, 2);
    w32_mask(0x6a8, 0x7ff, (uint32_t)g_aid);
    w32(0x608, RCR_BASE | RCR_CBSSID);
    if (b->sec == SEC_OPEN) { SAY("Joined the open network."); return go_online() < 0 ? -3 : 0; }
    SAY("Waiting for the router's first handshake message (EAPOL 1 of 4)...");
    pump(3000, &g_eapol);
    if (!g_eapol) { SAY("No handshake message came."); goto out; }
    if (!want_hs) { SAY("The router started the WPA2 handshake (no password given, so it stops here)."); rc = 0; goto out; }
    if ((rc = handshake(pmk)) == 0) {
        SAY("Connected to %s with WPA2.", b->ssid);
        return go_online() < 0 ? -3 : 0;
    }
out:
    g_sink = 0; g_assoc = 0;
    w32(0x608, RCR_BASE);
    w32_mask(0x100, 0x30000, 0);
    return rc;
}
static int pick(const char *want)
{
    int best = -1, num = 0;
    for (const char *q = want; *q; q++) { if (*q < '0' || *q > '9') { num = -1; break; } num = num * 10 + (*q - '0'); }
    if (num > 0 && num <= g_nbss) return num - 1;
    for (int i = 0; i < g_nbss; i++)
        if (!strcmp(g_bss[i].ssid, want) && (best < 0 || g_bss[i].rssi > g_bss[best].rssi)) best = i;
    return best;
}
static int join_common(const char *ssid, const char *pass, const uint8_t *pmk_in, line_fn line)
{
    g_line = line ? line : quiet_line;
    static char want[40];
    int k = 0;
    while (*ssid == ' ' || *ssid == '"') ssid++;
    for (; ssid[k] && k < 39; k++) want[k] = ssid[k];
    while (k && (want[k - 1] == ' ' || want[k - 1] == '"')) k--;
    want[k] = 0;
    if (!want[0]) { SAY("Which network? wifi connect <name>, or a number from wifi scan."); return -1; }
    if (!g_nbss || pick(want) < 0) { if (rtwu_scan(line) < 0) return -1; g_line = line ? line : quiet_line; }
    int i = pick(want);
    if (i < 0) { SAY("\"%s\" was not in the scan. Check the name (capitals count), or move closer.", want); return -1; }
    if (g_connected) { SAY("Leaving %s first.", g_jb->ssid); leave(1); }
    g_cur = g_bss[i]; g_jb = &g_cur;
    const bss_t *b = g_jb;
    SAY("Joining %s: %s, channel %d, %d dBm, %s.", b->ssid[0] ? b->ssid : "(hidden)", mac_str(b->bssid), b->ch, b->rssi, SEC_NAME[b->sec]);
    if (b->sec == SEC_WEP || b->sec == SEC_WPA || b->sec == SEC_WPA3) { SAY("%s networks are not supported yet: open and WPA2 only.", SEC_NAME[b->sec]); return -1; }
    if (b->sec == SEC_WPA2 && !b->psk) { SAY("This WPA2 network does not offer a password login (PSK): not supported."); return -1; }
    uint8_t pmk[32]; int want_hs = 0;
    memset(pmk, 0, sizeof pmk);
    if (b->sec == SEC_WPA2) {
        if (pmk_in) { memcpy(pmk, pmk_in, 32); want_hs = 1; }
        else if (pass && pass[0]) {
            if (strlen(pass) < 8 || strlen(pass) > 63) { SAY("A WPA2 password is 8 to 63 characters."); return -1; }
            SAY("Turning the password into the key (PBKDF2, 4096 rounds)...");
            wpa_pmk(pass, (const uint8_t *)b->ssid, (uint32_t)strlen(b->ssid), pmk);
            want_hs = 1;
        }
    }
    int rc = join_once(b, pmk, want_hs);
    memset(pmk, 0, sizeof pmk); memset(g_pmk_keep, 0, 32);
    return rc == -3 ? -1 : rc;
}
int rtwu_join(const char *ssid, const char *pass, line_fn line) { return join_common(ssid, pass, 0, line); }
int rtwu_join_pmk(const char *ssid, const uint8_t pmk[32], line_fn line) { return join_common(ssid, 0, pmk, line); }

/* ── what the rest of HavenDOS asks (drivers/wlan.c) ──────────────────── */
int rtwu_disconnect(line_fn line)
{
    g_line = line ? line : quiet_line;
    if (!g_connected || !g_jb) { SAY("Wi-Fi is not connected."); return -1; }
    SAY("Disconnected from %s.", g_jb->ssid);
    leave(1);
    return 0;
}
int  rtwu_running(void)   { return g_fw_up; }
int  rtwu_connected(void) { return g_connected && g_jb; }
const char *rtwu_ssid(void) { return g_connected && g_jb ? g_jb->ssid : ""; }
int  rtwu_signal(void)    { return g_connected && g_jb ? g_jb->rssi : 0; }
int  rtwu_netdev(void)    { return g_netdev; }
int  rtwu_current_pmk(uint8_t out[32]) { if (!g_connected || !g_have_pmk) return 0; memcpy(out, g_pmk, 32); return 1; }
int  rtwu_scan_count(void) { return g_nbss; }
int  rtwu_scan_entry(int i, char name[33], int *rssi, int *locked, int *joinable)
{
    if (i < 0 || i >= g_nbss) return 0;
    const bss_t *b = &g_bss[i];
    memcpy(name, b->ssid, 33);
    if (rssi) *rssi = b->rssi;
    if (locked) *locked = b->sec != SEC_OPEN;
    if (joinable) *joinable = b->sec == SEC_OPEN || (b->sec == SEC_WPA2 && b->psk);
    return 1;
}
int rtwu_net_security(const char *want, line_fn line)
{
    if (!g_nbss && rtwu_scan(line) < 0) return -1;
    int i = pick(want);
    return i < 0 ? -1 : g_bss[i].sec;
}
void rtwu_set_rate_auto(int on) { g_rate_fixed = on ? 0 : 1; }
int  rtwu_rate_auto(void) { return !g_rate_fixed; }
/* from a kpoll client, about once a second: frames, rekeys, and whether
   the router went away. 1 once when the connection was lost (and left). */
int rtwu_service(uint16_t *reason)
{
    if (!g_connected || !g_jb) return 0;
    if (!g_in_eapol) { rx_pump(16); if (g_eapol) eapol_connected(); }
    if (g_io_err > 50 && !g_lost) { g_lost = 1; g_lost_reason = 0xfffc; g_fw_up = 0; }
    if (!g_lost && boot_ms() - g_last_bcn > 12000) { g_lost = 1; g_lost_reason = 0xffff; }
    if (!g_lost) return 0;
    if (reason) *reason = g_lost_reason;
    klog(KLOG_WARN, "rtw: lost %s (%s %u)", g_jb->ssid, g_lost_reason == 0xffff ? "no beacons for 12 s" :
         g_lost_reason == 0xfffc ? "adapter stopped answering" : "reason", (uint32_t)g_lost_reason);
    leave(0);
    g_lost = 0;
    return 1;
}
int rtwu_status(line_fn line)
{
    g_line = line ? line : quiet_line;
    if (!g_connected || !g_jb) return -1;
    uint32_t ip = net_get_ip(), gw = net_get_gw();
    SAY("Connected to %s (%s), channel %d, %s, %d dBm. Realtek RTL8821CU on USB.", g_jb->ssid, mac_str(g_jb->bssid), g_jb->ch,
        SEC_NAME[g_jb->sec], g_jb->rssi);
    SAY("Address %u.%u.%u.%u, router %u.%u.%u.%u.", ip & 255, (ip >> 8) & 255, (ip >> 16) & 255, ip >> 24, gw & 255, (gw >> 8) & 255, (gw >> 16) & 255, gw >> 24);
    SAY("Frames: %u sent, %u received; %u failed the CCMP check, %u had no key, %u TKIP broadcasts skipped.", g_wtx, g_wrx, g_rx_mic_bad, g_rx_nokey, g_group_tkip_drop);
    SAY("USB: %u transfers in, %u notes from the firmware, %u cut short, %u failed transfers.", g_rx_frames, g_rx_c2h, g_rx_bad, g_io_err);
    SAY("Rates: %s. New keys from the router: %u group, %u pairwise (%u refused).",
        g_rate_fixed ? "fixed at the lowest" : "from the signal (54 Mb/s at most)", g_rekey_group, g_rekey_ptk, g_rekey_bad);
    return 0;
}
/* `wifi probe`/`wifi`: what is plugged in, without starting it */
int rtwu_probe(line_fn line)
{
    g_line = line ? line : quiet_line;
#ifndef RTWU_TEST
    if (!find_card()) {
        if (cd_mode()) { SAY("A Realtek adapter is plugged in, in its \"driver CD\" mode. wifi start switches it over."); return 0; }
        SAY("No Realtek RTL8821CU on USB.");
        rtwu_list_usb(line);
        return -1;
    }
    const usb_dev_t *d = dev();
    SAY("Realtek RTL8821CU %04x:%04x, %s USB. Receive endpoint %02x, send endpoints %d (%02x %02x %02x %02x).", d->vendor, d->product,
        d->speed == USB_SPEED_SUPER ? "5 Gb/s" : d->speed == USB_SPEED_HIGH ? "480 Mb/s" : "slow", g_ep_in, g_nout,
        g_ep_out[0], g_ep_out[1], g_nout > 2 ? g_ep_out[2] : 0, g_nout > 3 ? g_ep_out[3] : 0);
    SAY("%s. Firmware built in (%u bytes).", g_fw_up ? "Running" : "Not started (wifi start)", FW_SIZE);
#endif
    return 0;
}

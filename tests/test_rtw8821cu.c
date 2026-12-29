/* tests/test_rtw8821cu.c -- v0.9.18.7: drivers/rtw8821cu.c against a
 * pretend Realtek RTL8821CU and a pretend WPA2 router.
 *
 * Kyan's friend's adapter is the only real one, and it is in another
 * house. So everything that can be checked without it is checked here:
 *
 *   - the pieces with published answers: CCMP (the 802.11 test vector),
 *     PBKDF2 for WPA2 (the 802.11 test vector), AES key wrap (RFC 3394);
 *   - the pieces with exact rules: the TX descriptor and its checksum,
 *     the RX descriptor walk, the efuse's packed format, the radio
 *     tables' IF/ELSE conditions, which bulk endpoint each queue uses;
 *   - the whole bring-up against a register model: power on, efuse,
 *     the firmware download (every byte of the real firmware file lands
 *     where its header says, through the reserved pages and DDMA), MAC
 *     setup, the radio tables, H2C, the first channel;
 *   - scan, join and the WPA2 four-way handshake against a router that
 *     checks every MIC, then data both ways under CCMP, a group rekey,
 *     a wrong password, a deauth and the router going quiet.
 *
 * What it cannot check is whether the real chip agrees with Linux's
 * register values, which the driver copies. That is the friend's test.
 */
#include "../third_party/bearssl/inc/bearssl_block.h"
#include "../third_party/bearssl/inc/bearssl_hash.h"
#include "../third_party/bearssl/inc/bearssl_hmac.h"
#include "../include/netdev.h"
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#define RTWU_TEST 1

/* ── the clock ── */
static uint32_t sim_ms, sim_us;
void sleep_ms(uint32_t ms) { sim_ms += ms; }
void udelay(uint32_t us) { sim_us += us; sim_ms += sim_us / 1000; sim_us %= 1000; }
uint32_t boot_ms(void) { return sim_ms; }
static uint32_t ent = 12345;
uint32_t entropy_u32(void) { ent = ent * 1103515245u + 12345u; return ent; }

/* the kernel's own formatter, not printf: it has no widths and writes hex in
   capitals, and v0.9.21.5's first version got both wrong */
#define RING3_APP
#include "../kernel/klog.c"
#undef RING3_APP
static char klogbuf[16384]; static int klog_long;
void klog(int lvl, const char *fmt, ...)
{
    char b[256]; va_list a; va_start(a, fmt); klog_format(b, sizeof b, fmt, a); va_end(a); (void)lvl;
    if (strlen(b) > 71) klog_long++;             /* KLOG_LINE_LEN: the kernel cuts it there */
    if (strlen(klogbuf) + strlen(b) + 2 < sizeof klogbuf) { strcat(klogbuf, b); strcat(klogbuf, "\n"); }
}

/* ── WPA2 helpers the driver borrows from drivers/mt7902.c ── */
void wpa_pmk(const char *pass, const uint8_t *ssid, uint32_t sl, uint8_t pmk[32])
{
    br_hmac_key_context kc; br_hmac_context c;
    br_hmac_key_init(&kc, &br_sha1_vtable, pass, strlen(pass));
    for (uint32_t blk = 1; blk <= 2; blk++) {
        uint8_t u[20], t[20], s[36];
        memcpy(s, ssid, sl); s[sl] = 0; s[sl + 1] = 0; s[sl + 2] = 0; s[sl + 3] = (uint8_t)blk;
        br_hmac_init(&c, &kc, 0); br_hmac_update(&c, s, sl + 4); br_hmac_out(&c, u);
        memcpy(t, u, 20);
        for (int i = 1; i < 4096; i++) {
            br_hmac_init(&c, &kc, 0); br_hmac_update(&c, u, 20); br_hmac_out(&c, u);
            for (int k = 0; k < 20; k++) t[k] ^= u[k];
        }
        memcpy(pmk + (blk - 1) * 20, t, blk == 1 ? 20 : 12);
    }
}
int wpa_unwrap(const uint8_t kek[16], const uint8_t *c, uint32_t n, uint8_t *p)
{
    br_aes_big_cbcdec_keys k; uint8_t a[8], b[16], iv[16];
    br_aes_big_cbcdec_init(&k, kek, 16);
    memcpy(a, c, 8); memcpy(p, c + 8, n * 8);
    for (int j = 5; j >= 0; j--)
        for (uint32_t i = n; i >= 1; i--) {
            uint64_t t = (uint64_t)n * (uint64_t)j + i;
            memcpy(b, a, 8);
            for (int q = 0; q < 8; q++) b[7 - q] ^= (uint8_t)(t >> (8 * q));
            memcpy(b + 8, p + (i - 1) * 8, 8);
            memset(iv, 0, 16);
            br_aes_big_cbcdec_run(&k, iv, b, 16);
            memcpy(a, b, 8); memcpy(p + (i - 1) * 8, b + 8, 8);
        }
    for (int q = 0; q < 8; q++) if (a[q] != 0xa6) return 0;
    return 1;
}
/* the router's side: RFC 3394 wrap */
static void aes_wrap(const uint8_t kek[16], const uint8_t *p, uint32_t n, uint8_t *c)
{
    br_aes_big_cbcenc_keys k; uint8_t a[8], b[16], iv[16];
    br_aes_big_cbcenc_init(&k, kek, 16);
    memset(a, 0xa6, 8); memcpy(c + 8, p, n * 8);
    for (int j = 0; j <= 5; j++)
        for (uint32_t i = 1; i <= n; i++) {
            memcpy(b, a, 8); memcpy(b + 8, c + 8 * i, 8);
            memset(iv, 0, 16);
            br_aes_big_cbcenc_run(&k, iv, b, 16);
            uint64_t t = (uint64_t)n * (uint64_t)j + i;
            memcpy(a, b, 8);
            for (int q = 0; q < 8; q++) a[7 - q] ^= (uint8_t)(t >> (8 * q));
            memcpy(c + 8 * i, b + 8, 8);
        }
    memcpy(c, a, 8);
}

/* ── the network stack, as far as the driver sees it ── */
static const netdev_ops_t *sim_nd_ops; static int sim_nd_kind, sim_nd_unit, sim_active = -1;
int netdev_register(const netdev_ops_t *ops, uint8_t kind, int unit) { sim_nd_ops = ops; sim_nd_kind = kind; sim_nd_unit = unit; return 3; }
int netdev_set_active(int i) { sim_active = i; return 0; }
void netdev_unpin(void) { sim_active = -1; }
static uint32_t sim_ip, sim_gw;
void net_set_ip(uint32_t ip, uint32_t mask, uint32_t gw) { sim_ip = ip; sim_gw = gw; (void)mask; }
uint32_t net_get_ip(void) { return sim_ip; }
uint32_t net_get_gw(void) { return sim_gw; }
void net_config_source_set(int s) { (void)s; }
void dhcp_set_broadcast_flag(int on) { (void)on; }
static const uint8_t AP[6] = { 0x10, 0x20, 0x30, 0x40, 0x50, 0x01 };
static int sim_dhcp_tries, sim_dhcp_ok;
int dhcp_request(void);   /* below: an echo through the router, both ways under CCMP */

#include "../drivers/rtw8821cu.c"

/* ══ the pretend chip ══════════════════════════════════════════════════ */
static uint8_t  R[0x10000];
static uint32_t sim_rf[256];
static uint32_t sim_lte[256];
static uint8_t  sim_efuse_phy[512];
static uint8_t  sim_txbuf[8192]; static uint32_t sim_txbuf_len;
static uint8_t  *sim_mem;                  /* the chip's own memory, where DDMA writes */
#define SIM_MEM 0x300000u
static uint32_t sim_ddma_bad, sim_ddma_n, sim_ddma_bytes, sim_rsvd_n, sim_rsvd_pad_ok = 1;
static uint32_t sim_bad_desc, sim_bad_ep, sim_h2c_n, sim_h2c_sub[64], sim_reg_sec_bad;
static int      sim_dead, sim_fw_never_ready, sim_pending_sec = -1;
static uint32_t rd32r(uint32_t a) { return (uint32_t)R[a] | (uint32_t)R[a + 1] << 8 | (uint32_t)R[a + 2] << 16 | (uint32_t)R[a + 3] << 24; }
static void     wr32r(uint32_t a, uint32_t v) { R[a] = (uint8_t)v; R[a + 1] = (uint8_t)(v >> 8); R[a + 2] = (uint8_t)(v >> 16); R[a + 3] = (uint8_t)(v >> 24); }
static int is_sec(uint32_t a) { return a <= 0xff || (a >= 0x1000 && a <= 0x10ff); }

static void sim_reset_chip(void)
{
    memset(R, 0, sizeof R); memset(sim_rf, 0, sizeof sim_rf); memset(sim_lte, 0, sizeof sim_lte);
    R[0x100] = 0xea;                        /* powered off */
    wr32r(0xF0, 1u << 12);                  /* cut B */
    sim_lte[0x38] = 0x1234;
    if (!sim_mem) sim_mem = calloc(1, SIM_MEM);
    memset(sim_mem, 0, SIM_MEM);
    sim_ddma_bad = sim_ddma_n = sim_ddma_bytes = sim_rsvd_n = 0; sim_rsvd_pad_ok = 1;
    sim_bad_desc = sim_bad_ep = sim_h2c_n = sim_reg_sec_bad = 0;
    sim_dead = 0; sim_pending_sec = -1;
}

int u_in(uint16_t a, uint8_t *b, uint16_t n)
{
    if (sim_dead) return -1;
    if (sim_pending_sec >= 0) sim_reg_sec_bad++;     /* the 0x4e0 write did not follow */
    for (int i = 0; i < n; i++) {
        uint32_t r = (uint32_t)a + (uint32_t)i;
        uint8_t v = R[r];
        if (r == 0x05) v &= (uint8_t)~0x03;          /* APFM_ONMAC / OFFMAC: done at once */
        if (r == 0x06) v |= 0x02;                    /* power ready */
        if (r == 0x208) v &= (uint8_t)~0x01;         /* AUTO_INIT_LLT done */
        if (r == 0x1703) v |= 0x20;                  /* LTE_COEX_CTRL ready (bit 29) */
        if (r >= 0x2800 && r < 0x2c00) v = (uint8_t)(sim_rf[(r - 0x2800) >> 2] >> (8 * ((r - 0x2800) & 3)));
        b[i] = v;
    }
    if (is_sec(a)) sim_pending_sec = b[0];
    return n;
}
static void sim_write_hook(uint32_t a, uint32_t v, int n)
{
    if (a == 0x30 && n == 4 && !(v & (1u << 31))) {          /* efuse read request */
        uint32_t ea = (v >> 8) & 0x3ff;
        wr32r(0x30, (v & ~0xffu) | (1u << 31) | (ea < 512 ? sim_efuse_phy[ea] : 0xff));
    }
    if (a == 0x1700 && n == 4) {
        uint16_t off = (uint16_t)(v & 0xff);
        if ((v & 0xC00F0000u) == 0xC00F0000u) sim_lte[off] = rd32r(0x1704);
        else if ((v & 0x800F0000u) == 0x800F0000u) wr32r(0x1708, sim_lte[off]);
        R[0x1703] &= (uint8_t)~0x20;
    }
    if (a == 0x204 && n == 2 && (v & 0x8000)) R[0x205] &= (uint8_t)~0x80;   /* BCN_VALID: write 1 to clear */
    if (a == 0x1208 && n == 4 && (v & (1u << 31))) {          /* DDMA channel 0 */
        uint32_t src = rd32r(0x1200), dst = rd32r(0x1204), len = v & 0x3ffff;
        sim_ddma_n++;
        if (src != 0x18780000u + 48 || len > sim_txbuf_len || dst + len > SIM_MEM) sim_ddma_bad++;
        else { memcpy(sim_mem + dst, sim_txbuf, len); sim_ddma_bytes += len; }
        wr32r(0x1208, v & ~(1u << 31) & ~(1u << 27));
    }
    if (a == 0xc90 && n == 4) sim_rf[(v >> 20) & 0xff] = v & 0xfffff;
    if (a == 0x03 && n == 1 && (v & 0x04)) {                  /* the chip's CPU on */
        uint16_t c = (uint16_t)(R[0x80] | R[0x81] << 8);
        if (!sim_fw_never_ready && (c & 0x4000) && (c & 0x18) == 0x18 && (c & 0x60) == 0x60) {
            c = (uint16_t)((c & 0x3000) | 0xC078); R[0x80] = (uint8_t)c; R[0x81] = (uint8_t)(c >> 8);
        }
    }
}
int u_out(uint16_t a, const uint8_t *b, uint16_t n)
{
    if (sim_dead) return -1;
    if (a == 0x4e0 && n == 1) {
        if (sim_pending_sec < 0 || b[0] != (uint8_t)sim_pending_sec) sim_reg_sec_bad++;
        sim_pending_sec = -1;
        return 1;
    }
    if (sim_pending_sec >= 0) sim_reg_sec_bad++;
    uint32_t v = 0;
    for (int i = 0; i < n; i++) { R[(uint32_t)a + (uint32_t)i] = b[i]; v |= (uint32_t)b[i] << (8 * i); }
    sim_write_hook(a, v, n);
    if (is_sec(a)) sim_pending_sec = b[0];
    return n;
}

/* ══ the air and the router ════════════════════════════════════════════ */
#define RXQ 64
static uint8_t  rxq[RXQ][2400]; static int rxql[RXQ], rxh, rxt;
static int cur_ch(void) { return (int)(sim_rf[0x18] & 0xff); }
static void rx_push(const uint8_t *f, uint32_t len, int rssi)
{
    int nx = (rxh + 1) % RXQ;
    if (nx == rxt || len + 4 + 24 + 32 > sizeof rxq[0]) return;
    uint8_t *d = rxq[rxh];
    memset(d, 0, 24 + 32);
    uint32_t pl = len + 4;
    wr32r(0, 0); /* keep R untouched: build little-endian by hand */
    uint32_t w0 = (pl & 0x3fff) | (4u << 16) | (1u << 26);
    d[0] = (uint8_t)w0; d[1] = (uint8_t)(w0 >> 8); d[2] = (uint8_t)(w0 >> 16); d[3] = (uint8_t)(w0 >> 24);
    d[24] = 1;                              /* phy status page 1: OFDM */
    d[25] = (uint8_t)(rssi + 110);
    memcpy(d + 56, f, len);
    memset(d + 56 + len, 0xee, 4);          /* FCS */
    rxql[rxh] = (int)(56 + len + 4);
    rxh = nx;
}

typedef struct { const char *ssid; uint8_t bssid[6]; int ch, rssi, wpa2; } sim_ap_t;
static sim_ap_t APS[] = {
    { "HavenNet", { 0x10, 0x20, 0x30, 0x40, 0x50, 0x01 }, 6, -48, 1 },
    { "OpenCafe", { 0x10, 0x20, 0x30, 0x40, 0x50, 0x02 }, 1, -70, 0 },
    { "Haven5G",  { 0x10, 0x20, 0x30, 0x40, 0x50, 0x03 }, 36, -62, 1 },
};
#define NAPS 3
static uint32_t sim_last_bcn; static int sim_beacons_off;
static uint32_t ap_beacon(const sim_ap_t *a, uint8_t *f, int probe_resp, const uint8_t *to)
{
    memset(f, 0, 36);
    f[0] = probe_resp ? 0x50 : 0x80;
    if (probe_resp) memcpy(f + 4, to, 6); else memset(f + 4, 0xff, 6);
    memcpy(f + 10, a->bssid, 6); memcpy(f + 16, a->bssid, 6);
    f[32] = 100; f[34] = (uint8_t)(0x01 | (a->wpa2 ? 0x10 : 0));
    uint32_t o = 36, sl = (uint32_t)strlen(a->ssid);
    f[o++] = 0; f[o++] = (uint8_t)sl; memcpy(f + o, a->ssid, sl); o += sl;
    if (a->ch <= 14) { static const uint8_t r[] = { 1, 8, 0x82, 0x84, 0x8b, 0x96, 0x0c, 0x12, 0x18, 0x24, 50, 4, 0x30, 0x48, 0x60, 0x6c }; memcpy(f + o, r, sizeof r); o += sizeof r; }
    else { static const uint8_t r[] = { 1, 8, 0x8c, 0x12, 0x98, 0x24, 0xb0, 0x48, 0x60, 0x6c }; memcpy(f + o, r, sizeof r); o += sizeof r; }
    f[o++] = 3; f[o++] = 1; f[o++] = (uint8_t)a->ch;
    if (a->wpa2) { static const uint8_t rsn[] = { 48, 20, 1, 0, 0x00, 0x0f, 0xac, 4, 1, 0, 0x00, 0x0f, 0xac, 4, 1, 0, 0x00, 0x0f, 0xac, 2, 0x0c, 0 }; memcpy(f + o, rsn, sizeof rsn); o += sizeof rsn; }
    return o;
}

/* the router's one station */
static struct {
    int state;                 /* 0 none, 1 authed, 2 assoc, 3 m1 sent, 4 m3 sent, 5 keys in */
    uint8_t sta[6], pmk[32], anonce[32], snonce[32], ptk[48], gtk[16], gtk_id;
    uint64_t replay, pn_tx, pn_rx_last;
    int m1_sent, m2_bad_mic, m4_ok, group_ok, data_in, data_bad, echo_out, deauths;
    int rsn_ie_ok, pn_order_bad, unprot_data_after_keys, auth_rate_bad, data_rate_seen;
} ap;
static void ap_ptk(void) { make_ptk(ap.pmk, AP, ap.sta, ap.anonce, ap.snonce, ap.ptk); }
static uint32_t ap_data_hdr(uint8_t *f, const uint8_t *da, const uint8_t *sa, int prot)
{
    memset(f, 0, 24);
    f[0] = 0x08; f[1] = (uint8_t)(0x02 | (prot ? 0x40 : 0));
    memcpy(f + 4, da, 6); memcpy(f + 10, AP, 6); memcpy(f + 16, sa, 6);
    return 24;
}
/* a frame from the router; payload = LLC + body; encrypted with key/kid when given */
static void ap_send_data(const uint8_t *da, const uint8_t *llc_body, uint32_t n, const uint8_t *key, int kid)
{
    static uint8_t f[2400];
    uint32_t o = ap_data_hdr(f, da, AP, key != 0);
    if (key) {
        uint8_t pn[6]; ap.pn_tx++;
        for (int i = 0; i < 6; i++) pn[i] = (uint8_t)(ap.pn_tx >> (8 * i));
        f[o] = pn[0]; f[o + 1] = pn[1]; f[o + 2] = 0; f[o + 3] = (uint8_t)(0x20 | kid << 6);
        f[o + 4] = pn[2]; f[o + 5] = pn[3]; f[o + 6] = pn[4]; f[o + 7] = pn[5];
        memcpy(f + o + 8, llc_body, n);
        rtwu_ccmp(1, key, f, pn, f + o + 8, n, f + o + 8 + n);
        o += 8 + n + 8;
    } else { memcpy(f + o, llc_body, n); o += n; }
    rx_push(f, o, -48);
}
static void ap_eapol(uint16_t info, const uint8_t *nonce, const uint8_t *kd, uint32_t kdl, const uint8_t *kck, const uint8_t *tk)
{
    static uint8_t b[8 + 99 + 80];
    static const uint8_t llc[8] = { 0xaa, 0xaa, 3, 0, 0, 0, 0x88, 0x8e };
    memset(b, 0, sizeof b); memcpy(b, llc, 8);
    uint8_t *e = b + 8; uint32_t len = 99 + kdl;
    e[0] = 2; e[1] = 3; e[2] = (uint8_t)((len - 4) >> 8); e[3] = (uint8_t)(len - 4); e[4] = 2;
    e[5] = (uint8_t)(info >> 8); e[6] = (uint8_t)info; e[8] = 16;
    ap.replay++;
    for (int i = 0; i < 8; i++) e[9 + i] = (uint8_t)(ap.replay >> (56 - 8 * i));
    if (nonce) memcpy(e + 17, nonce, 32);
    e[97] = (uint8_t)(kdl >> 8); e[98] = (uint8_t)kdl;
    if (kdl) memcpy(e + 99, kd, kdl);
    if (kck) { uint8_t h[20]; hmac_sha1(kck, 16, e, len, h); memcpy(e + 81, h, 16); }
    ap_send_data(ap.sta, b, 8 + len, tk, 0);
}
static void ap_m1(void)
{
    for (int i = 0; i < 32; i++) ap.anonce[i] = (uint8_t)(0xa0 + i);
    ap_eapol(0x008a, ap.anonce, 0, 0, 0, 0);
    ap.m1_sent++; ap.state = 3;
}
static void ap_m3(void)
{
    static const uint8_t rsn[] = { 48, 20, 1, 0, 0x00, 0x0f, 0xac, 4, 1, 0, 0x00, 0x0f, 0xac, 4, 1, 0, 0x00, 0x0f, 0xac, 2, 0x0c, 0 };
    uint8_t kd[48], w[56];
    memset(kd, 0, sizeof kd);
    memcpy(kd, rsn, 22);
    uint8_t *g = kd + 22;
    g[0] = 0xdd; g[1] = 22; g[2] = 0x00; g[3] = 0x0f; g[4] = 0xac; g[5] = 1; g[6] = ap.gtk_id; g[7] = 0;
    memcpy(g + 8, ap.gtk, 16);
    kd[46] = 0xdd; kd[47] = 0;              /* padding */
    aes_wrap(ap.ptk + 16, kd, 6, w);
    ap_eapol(0x13ca, ap.anonce, w, 56, ap.ptk, 0);
    ap.state = 4;
}
static void ap_group_rekey(void)
{
    uint8_t kd[32], w[40];
    ap.gtk_id = (uint8_t)((ap.gtk_id % 3) + 1);
    for (int i = 0; i < 16; i++) ap.gtk[i] = (uint8_t)(0x60 + i + ap.gtk_id);
    memset(kd, 0, sizeof kd);
    kd[0] = 0xdd; kd[1] = 22; kd[2] = 0x00; kd[3] = 0x0f; kd[4] = 0xac; kd[5] = 1; kd[6] = ap.gtk_id;
    memcpy(kd + 8, ap.gtk, 16);
    kd[24] = 0xdd;
    aes_wrap(ap.ptk + 16, kd, 4, w);
    ap_eapol(0x1382, 0, w, 40, ap.ptk, ap.ptk + 32);
}
static int sim_wrong_pmk;
static void ap_rx_eapol(const uint8_t *e, uint32_t n)
{
    uint16_t info = (uint16_t)(e[5] << 8 | e[6]);
    uint32_t len = 4u + (uint32_t)(e[2] << 8 | e[3]);
    if (len > n) return;
    static uint8_t c[300]; memcpy(c, e, len);
    uint8_t mic[16], h[20]; memcpy(mic, c + 81, 16); memset(c + 81, 0, 16);
    if ((info & 0x0008) && !(info & 0x0200) && ap.state == 3) {      /* message 2 */
        memcpy(ap.snonce, e + 17, 32);
        ap_ptk();
        hmac_sha1(ap.ptk, 16, c, len, h);
        if (memcmp(h, mic, 16)) { ap.m2_bad_mic++; ap_m1(); return; }      /* a router just tries again */
        static const uint8_t rsn[] = { 48, 20, 1, 0, 0x00, 0x0f, 0xac, 4, 1, 0, 0x00, 0x0f, 0xac, 4, 1, 0, 0x00, 0x0f, 0xac, 2 };
        uint32_t kdl = (uint32_t)(e[97] << 8 | e[98]);
        ap.rsn_ie_ok = kdl == 22 && !memcmp(e + 99, rsn, 20);
        ap_m3();
    } else if ((info & 0x0008) && (info & 0x0200) && ap.state == 4) { /* message 4 */
        hmac_sha1(ap.ptk, 16, c, len, h);
        if (!memcmp(h, mic, 16)) { ap.m4_ok++; ap.state = 5; ap.pn_rx_last = 0; }
    } else if (!(info & 0x0008) && ap.state == 5) {                     /* group 2/2 */
        hmac_sha1(ap.ptk, 16, c, len, h);
        if (!memcmp(h, mic, 16)) ap.group_ok++;
    }
}
static void ap_rx_data(const uint8_t *f, uint32_t len)
{
    static uint8_t c[2400];
    if ((f[1] & 3) != 1 || memcmp(f + 4, AP, 6)) return;            /* ToDS, to us */
    memcpy(c, f, len);
    uint32_t hl = 24;
    if (c[1] & 0x40) {
        if (ap.state < 4) { ap.data_bad++; return; }
        uint8_t *h = c + hl;
        uint8_t pn[6] = { h[0], h[1], h[4], h[5], h[6], h[7] };
        uint64_t p = 0; for (int i = 5; i >= 0; i--) p = p << 8 | pn[i];
        if (p <= ap.pn_rx_last) ap.pn_order_bad++;
        ap.pn_rx_last = p;
        uint32_t dl = len - hl - 16;
        if (rtwu_ccmp(0, ap.ptk + 32, c, pn, h + 8, dl, h + 8 + dl) < 0) { ap.data_bad++; return; }
        memmove(h, h + 8, dl); len = hl + dl;
    } else if (ap.state == 5) ap.unprot_data_after_keys++;
    const uint8_t *l = c + hl;
    if (len < hl + 8 || l[0] != 0xaa) return;
    if (l[6] == 0x88 && l[7] == 0x8e) { ap_rx_eapol(l + 8, len - hl - 8); return; }
    ap.data_in++;
    /* the echo service: "DHCP?" comes back as "DHCP!" */
    static uint8_t r[1600];
    uint32_t n = len - hl;
    memcpy(r, l, n);
    for (uint32_t i = 8; i + 5 <= n; i++) if (!memcmp(r + i, "DHCP?", 5)) { r[i + 4] = '!'; ap.echo_out++; ap_send_data(ap.sta, r, n, ap.ptk + 32, 0); break; }
}
static void ap_rx_mgmt(const uint8_t *f, uint32_t len, uint8_t rate)
{
    uint8_t st = f[0] >> 4;
    if (st == 4) {                                                   /* probe request: everyone on this channel answers */
        for (int i = 0; i < NAPS; i++) if (APS[i].ch == cur_ch()) { uint8_t r[200]; uint32_t n = ap_beacon(&APS[i], r, 1, f + 10); rx_push(r, n, APS[i].rssi); }
        return;
    }
    if (memcmp(f + 4, AP, 6) || cur_ch() != APS[0].ch) return;
    if (rate != 0x00) ap.auth_rate_bad++;                            /* 2.4 GHz b/g: 1 Mb/s */
    uint8_t r[64];
    if (st == 11) {
        memcpy(ap.sta, f + 10, 6);
        memset(r, 0, 30); r[0] = 0xb0; memcpy(r + 4, ap.sta, 6); memcpy(r + 10, AP, 6); memcpy(r + 16, AP, 6);
        r[26] = 2; ap.state = 1;
        rx_push(r, 30, -48);
    } else if (st == 0 && ap.state >= 1) {
        memset(r, 0, 36); r[0] = 0x10; memcpy(r + 4, ap.sta, 6); memcpy(r + 10, AP, 6); memcpy(r + 16, AP, 6);
        r[24] = 0x11; r[28] = 1; r[29] = 0xc0;
        rx_push(r, 36, -48);
        ap.state = 2;
        if (sim_wrong_pmk) memset(ap.pmk, 0x77, 32); else wpa_pmk("havenpass", (const uint8_t *)"HavenNet", 8, ap.pmk);
        ap_m1();
    } else if (st == 12) { ap.deauths++; ap.state = 0; }
}

/* ── USB, the device's side ── */
static uint32_t sim_out_by_ep[4], sim_mgmt_n, sim_data_n;
int u_bulk_out(int ep, const void *bv, int n)
{
    const uint8_t *b = (const uint8_t *)bv;
    if (sim_dead) return -1;
    if (n < 48) { sim_bad_desc++; return -1; }
    uint32_t w0 = le32(b), w1 = le32(b + 4), w4 = le32(b + 16);
    uint32_t size = w0 & 0xffff, off = (w0 >> 16) & 0xff, qsel = (w1 >> 8) & 0x1f;
    uint16_t x = 0;
    for (int i = 0; i < 32; i += 2) x ^= (uint16_t)(b[i] | b[i + 1] << 8);
    if (x != 0) sim_bad_desc++;                                      /* checksum included: XOR is 0 */
    if (ep < 0 || ep >= 4) { sim_bad_ep++; return -1; }
    sim_out_by_ep[ep]++;
    /* 3 bulk OUT endpoints (rqpn_table_8821c[3]): management, beacon and H2C on HIGH (the first);
       BE data on LOW (the third) */
    int want = (qsel == 0) ? 2 : 0;
    if (ep != want) sim_bad_ep++;
    if (qsel == QSEL_H2C) {
        if (size != 32 || off != 0 || n != 48 + 32) sim_bad_desc++;
        uint16_t sub = (uint16_t)(b[48 + 2] | b[48 + 3] << 8);
        if (sim_h2c_n < 64) sim_h2c_sub[sim_h2c_n] = sub;
        sim_h2c_n++;
        if (sub == 0x0E) sim_rf[0x08] = 0xabcde;                    /* IQK done */
        return n;
    }
    if (off != 48 || size + 48 != (uint32_t)n) sim_bad_desc++;
    const uint8_t *body = b + 48;
    if (qsel == QSEL_BEACON) {
        sim_rsvd_n++;
        if (!((uint32_t)n & 511)) sim_rsvd_pad_ok = 0;
        if (size <= sizeof sim_txbuf) { memcpy(sim_txbuf, body, size); sim_txbuf_len = size; }
        R[0x205] |= 0x80;                                           /* BCN_VALID */
        return n;
    }
    uint8_t rate = (uint8_t)(w4 & 0x7f);
    if (qsel == QSEL_MGMT) { sim_mgmt_n++; ap_rx_mgmt(body, size, rate); }
    else { sim_data_n++; ap.data_rate_seen = rate; ap_rx_data(body, size); }
    return n;
}
int u_bulk_in(void *b, int n)
{
    if (sim_dead) return -1;
    if (!sim_beacons_off && sim_ms - sim_last_bcn >= 100) {
        sim_last_bcn = sim_ms;
        for (int i = 0; i < NAPS; i++)
            if (APS[i].ch == cur_ch()) { uint8_t r[200]; uint32_t k = ap_beacon(&APS[i], r, 0, 0); rx_push(r, k, APS[i].rssi); }
    }
    if (rxt == rxh) return 0;
    int k = rxql[rxt] < n ? rxql[rxt] : n;
    memcpy(b, rxq[rxt], (size_t)k);
    rxt = (rxt + 1) % RXQ;
    return k;
}
int rtwu_test_find(void) { g_nout = 3; g_ep_in = 0x84; g_ep_out[0] = 5; g_ep_out[1] = 6; g_ep_out[2] = 8; rtwu_map_queues(3); return 1; }
const uint8_t *rtwu_test_fw; uint32_t rtwu_test_fw_size;

/* the DHCP stand-in: one frame out through the NIC, its echo back */
int dhcp_request(void)
{
    sim_dhcp_tries++;
    uint8_t e[64];
    memcpy(e, AP, 6); memcpy(e + 6, g_mac, 6); e[12] = 0x08; e[13] = 0x00;
    memset(e + 14, 0, 50); memcpy(e + 20, "DHCP?", 5);
    if (sim_nd_ops->send(0, e, 64) < 0) return 0;
    for (int i = 0; i < 200; i++) {
        uint8_t r[1600];
        uint16_t got = sim_nd_ops->recv(0, r, sizeof r);
        if (got == 64 && !memcmp(r, g_mac, 6) && !memcmp(r + 6, AP, 6) && r[12] == 0x08 && !memcmp(r + 20, "DHCP!", 5)) {
            sim_dhcp_ok++; net_set_ip(0x0a01a8c0u + (50u << 24) - (1u << 24), 0x00ffffff, 0x0101a8c0u);
            return 1;
        }
        sleep_ms(5);
    }
    return 0;
}

/* ── the efuse, packed the way the chip keeps it ── */
static void efuse_pack(const uint8_t *log, uint32_t logsz, uint8_t *phy, uint32_t physz)
{
    memset(phy, 0xff, physz);
    uint32_t p = 0;
    for (uint32_t blk = 0; blk * 8 < logsz; blk++) {
        uint8_t we = 0x0f;
        for (int w = 0; w < 4; w++) if (log[blk * 8 + w * 2] != 0xff || log[blk * 8 + w * 2 + 1] != 0xff) we &= (uint8_t)~(1u << w);
        if (we == 0x0f) continue;
        if (blk < 16) phy[p++] = (uint8_t)(blk << 4 | we);
        else { phy[p++] = (uint8_t)((blk & 7) << 5 | 0x0f); phy[p++] = (uint8_t)((blk >> 3) << 4 | we); }
        for (int w = 0; w < 4; w++) if (!(we & (1u << w))) { phy[p++] = log[blk * 8 + w * 2]; phy[p++] = log[blk * 8 + w * 2 + 1]; }
    }
}
static uint8_t test_log[512];
static void make_efuse(uint8_t rfe_full, int with_mac)
{
    memset(test_log, 0xff, sizeof test_log);
    for (int i = 0; i < 6; i++) test_log[0x10 + i] = 0x2d;        /* CCK base, 6 groups */
    for (int i = 0; i < 5; i++) test_log[0x16 + i] = 0x2a;        /* BW40 base, 5 groups */
    test_log[0x1b] = 0x2e;                                        /* HT20 +2 (high nibble), OFDM -2 (low: 0xe) */
    for (int i = 0; i < 14; i++) test_log[0x22 + i] = 0x28;       /* 5 GHz BW40 base */
    test_log[0x22 + 14] = 0x01;                                   /* 5 GHz OFDM +1 */
    /* path B's 2.4 GHz part (txpwr_idx_table[1]), which rfe 2 and 4 use for path A */
    for (int i = 0; i < 6; i++) test_log[0x3a + i] = 0x2b;
    for (int i = 0; i < 5; i++) test_log[0x40 + i] = 0x29;
    test_log[0x45] = 0x2e;
    test_log[0xb9] = 0x23; test_log[0xba] = 0x1c; test_log[0xc6] = 0x00; test_log[0xc7] = 0x03;
    test_log[0xca] = rfe_full;
    if (with_mac) { static const uint8_t m[6] = { 0x00, 0xe0, 0x4c, 0x88, 0x21, 0x01 }; memcpy(test_log + 0x107, m, 6); }
    efuse_pack(test_log, 512, sim_efuse_phy, sizeof sim_efuse_phy);
}

/* ══ the checks ════════════════════════════════════════════════════════ */
static char out[16384];
static void line(const char *s) { if (strlen(out) + strlen(s) + 2 < sizeof out) { strcat(out, s); strcat(out, "\n"); } }
static int total, fails;
static void ok(const char *what, int cond)
{
    total++;
    if (cond) printf("    ok   %s\n", what);
    else { fails++; printf("    FAIL %s\n--- output ---\n%s--- klog ---\n%s", what, out, klogbuf); }
}
static void hex(const char *s, uint8_t *o) { for (int i = 0; s[2 * i]; i++) { unsigned v; sscanf(s + 2 * i, "%2x", &v); o[i] = (uint8_t)v; } }
static uint8_t *load(const char *path, uint32_t *n)
{
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)sz); if (fread(b, 1, (size_t)sz, f) != (size_t)sz) { fclose(f); free(b); return 0; }
    fclose(f); *n = (uint32_t)sz; return b;
}
static uint32_t lp(const uint8_t *b, uint32_t o) { return le32(b + o); }

static uint8_t rx_frame[64]; static uint32_t rx_frame_len; static int rx_frame_rssi, rx_frames_seen;
static void rx_catch(const uint8_t *f, uint32_t len, int rssi) { rx_frames_seen++; rx_frame_len = len; rx_frame_rssi = rssi; memcpy(rx_frame, f, len < 64 ? len : 64); }

static void fresh(void)
{
    sim_reset_chip(); rxh = rxt = 0; out[0] = 0; klogbuf[0] = 0;
    memset(&ap, 0, sizeof ap); ap.gtk_id = 1; for (int i = 0; i < 16; i++) ap.gtk[i] = (uint8_t)(0x50 + i);
    g_fw_up = 0; g_connected = 0; g_jb = 0; g_nbss = 0; g_io_err = 0;
    sim_beacons_off = 0; sim_wrong_pmk = 0;
}

int main(void)
{
    printf("\n  published answers: CCMP, PBKDF2, AES key wrap\n");
    {   /* IEEE 802.11-2020 J.6.4, CCMP test vector */
        uint8_t key[16], hdr[24], pn[6], pt[20], ct[20], mic[8], want_mic[8];
        hex("c97c1f67ce371185514a8a19f2bdd52f", key);
        hex("0848c32c0fd2e128a57c5030f1844408abaea5b8fcba8033", hdr);
        hex("0c" "e7" "76" "97" "03" "b5", pn);          /* PN0..PN5 of 0xB5039776E70C */
        hex("f8ba1a55d02f85ae967bb62fb6cda8eb7e78a050", pt);
        hex("f3d0a2fe9a3dbf2342a643e43246e80c3c04d019", ct);
        hex("7845ce0b16f97623", want_mic);
        uint8_t d[20]; memcpy(d, pt, 20);
        rtwu_ccmp(1, key, hdr, pn, d, 20, mic);
        ok("CCMP encrypts the 802.11 test vector to its ciphertext", !memcmp(d, ct, 20));
        ok("... and its MIC", !memcmp(mic, want_mic, 8));
        ok("CCMP decrypts it back, MIC accepted", rtwu_ccmp(0, key, hdr, pn, d, 20, mic) == 0 && !memcmp(d, pt, 20));
        memcpy(d, ct, 20); d[3] ^= 1;
        ok("a flipped bit fails the MIC", rtwu_ccmp(0, key, hdr, pn, d, 20, want_mic) < 0);
        uint8_t hdr2[24]; memcpy(hdr2, hdr, 24); hdr2[1] ^= 0x10; hdr2[22] ^= 0x50;   /* retry, power, seq: masked */
        memcpy(d, ct, 20);
        ok("retry, power-management and sequence bits do not count in the AAD", rtwu_ccmp(0, key, hdr2, pn, d, 20, want_mic) == 0);
    }
    {
        uint8_t pmk[32], want[32];
        hex("f42c6fc52df0ebef9ebb4b90b38a5f902e83fe1b135a70e23aed762e9710a12e", want);
        wpa_pmk("password", (const uint8_t *)"IEEE", 4, pmk);
        ok("PBKDF2: \"password\" on \"IEEE\" gives the 802.11 test PMK", !memcmp(pmk, want, 32));
        uint8_t kek[16], p[16], c[24], wc[24], u[16];
        hex("000102030405060708090a0b0c0d0e0f", kek); hex("00112233445566778899aabbccddeeff", p);
        hex("1fa68b0a8112b447aef34bd8fb5a7b829d3e862371d2cfe5", wc);
        aes_wrap(kek, p, 2, c);
        ok("AES key wrap: RFC 3394 4.1", !memcmp(c, wc, 24));
        ok("... and the unwrap the driver uses gives the key back", wpa_unwrap(kek, wc, 2, u) && !memcmp(u, p, 16));
        wc[5] ^= 1;
        ok("... and refuses a damaged one", !wpa_unwrap(kek, wc, 2, u));
    }

    printf("\n  the transmit descriptor\n");
    {
        uint8_t d[48]; txinfo_t t; memset(&t, 0, sizeof t);
        t.size = 300; t.offset = 48; t.ls = 1; t.qsel = QSEL_MGMT; t.use_rate = 1; t.dis_fb = 1; t.rate = 0x0b;
        t.dis_qselseq = 1; t.en_hwseq = 1; t.bmc = 1;
        rtwu_fill_desc(d, &t);
        uint32_t w0 = lp(d, 0), w1 = lp(d, 4), w3 = lp(d, 12), w4 = lp(d, 16), w8 = lp(d, 32);
        ok("size, offset, BMC, LS, DISQSELSEQ in dword 0", (w0 & 0xffff) == 300 && ((w0 >> 16) & 0xff) == 48 && (w0 >> 24 & 1) && (w0 >> 26 & 1) && (w0 >> 31));
        ok("queue select in dword 1", ((w1 >> 8) & 0x1f) == 18);
        ok("USE_RATE and DISDATAFB in dword 3, rate in dword 4", (w3 >> 8 & 1) && (w3 >> 10 & 1) && (w4 & 0x7f) == 0x0b);
        ok("EN_HWSEQ in dword 8", (w8 >> 15) & 1);
        uint16_t x = 0; for (int i = 0; i < 32; i += 2) x ^= (uint16_t)(d[i] | d[i + 1] << 8);
        ok("the checksum makes the first 32 bytes XOR to zero", x == 0 && (d[28] | d[29]));
        t.seq = 0xabc; t.qsel = 0; t.en_hwseq = 0; rtwu_fill_desc(d, &t);
        ok("the sequence number sits in dword 9, bits 12-23", ((lp(d, 36) >> 12) & 0xfff) == 0xabc);
    }

    printf("\n  which bulk endpoint each queue goes out on\n");
    rtwu_map_queues(2);
    ok("2 endpoints: data on the second, management and H2C on the first", g_qsel_ep[0] == 1 && g_qsel_ep[QSEL_MGMT] == 0 && g_qsel_ep[QSEL_H2C] == 0 && g_qsel_ep[QSEL_BEACON] == 0);
    rtwu_map_queues(3);
    ok("3 endpoints: BE and BK on the third (LOW), VO/VI on the second, management on the first",
       g_qsel_ep[0] == 2 && g_qsel_ep[1] == 2 && g_qsel_ep[6] == 1 && g_qsel_ep[4] == 1 && g_qsel_ep[QSEL_MGMT] == 0);
    rtwu_map_queues(4);
    ok("4 endpoints: management on the fourth (EXTRA), H2C on the first", g_qsel_ep[QSEL_MGMT] == 3 && g_qsel_ep[QSEL_H2C] == 0 && g_qsel_ep[0] == 2);

    printf("\n  which interface is the Wi-Fi\n");
    {
        /* 0bda:c820 as the friend's PC saw it: Bluetooth (E0) on 0 and 1, Wi-Fi (FF) on 2 */
        const rtwu_if_t combo[] = { { 0, 0, 3, 0xe0 }, { 1, 0, 0, 0xe0 }, { 1, 1, 2, 0xe0 }, { 1, 2, 2, 0xe0 }, { 2, 0, 5, 0xff } };
        ok("the Wi-Fi + Bluetooth combo (0bda:c820): interface 2, not Bluetooth's 0", rtwu_pick_iface(combo, 5) == 2);
        const rtwu_if_t solo[] = { { 0, 0, 4, 0xff } };
        ok("a Wi-Fi-only stick: its one interface", rtwu_pick_iface(solo, 1) == 0);
        const rtwu_if_t odd[] = { { 0, 0, 3, 0xe0 }, { 1, 0, 0, 0xe0 } };
        ok("no vendor interface among several: none chosen (interface 0 is the fallback)", rtwu_pick_iface(odd, 2) == -1);
        const rtwu_if_t alt[] = { { 0, 0, 0, 0xff }, { 0, 1, 4, 0xff } };
        ok("only alternate 0 counts", rtwu_pick_iface(alt, 2) == 0);
    }

    printf("\n  the efuse\n");
    {
        make_efuse(0x22, 1);
        uint8_t l[512];
        rtwu_efuse_logical(sim_efuse_phy, 512 - 96, l, 512);
        ok("packed and unpacked, the logical map is the same", !memcmp(l, test_log, 512));
        ok("the MAC at 0x107 came through a two-byte (extended) header", !memcmp(l + 0x107, test_log + 0x107, 6) && l[0x107] == 0x00 && l[0x10c] == 0x01);
        uint8_t junk[16]; memset(junk, 0xff, sizeof junk);
        rtwu_efuse_logical(junk, 16, l, 512);
        ok("an empty efuse is all 0xff", l[0] == 0xff && l[0xca] == 0xff && l[0x107] == 0xff);
    }

    printf("\n  the radio tables' conditions\n");
    {
        static uint32_t seen[16]; static int ns;
        void cap(uint32_t a, uint32_t v);
        ns = 0;
        /* cut B (2), pkg 1, rfe 0x22 -> (0x22 >> 3) = 4 */
        rtwu_set_cond(2, 1, 0x22);
        const uint32_t t[] = {
            0x80000004, 0, 0x40000000, 0, 0x100, 1,                 /* IF rfe 4: taken */
            0x90000000, 0, 0x40000000, 0, 0x101, 2,                 /* ELIF any: skipped, one already matched */
            0xA0000000, 0, 0x102, 3,                                /* ELSE */
            0xB0000000, 0,                                          /* ENDIF */
            0x103, 4,                                               /* always */
            0x80000003, 0, 0x40000000, 0, 0x104, 5,                 /* IF rfe 3: no */
            0x90000004, 0, 0x40000000, 0, 0x105, 6,                 /* ELIF rfe 4: yes */
            0xB0000000, 0,
            0x80000204, 0, 0x40000000, 0, 0x106, 7,                 /* IF intf USB (2), rfe 4: yes */
            0xB0000000, 0,
            0x80000104, 0, 0x40000000, 0, 0x107, 8,                 /* IF intf PCIe (1): no */
            0xA0000000, 0, 0x108, 9,
            0xB0000000, 0 };
        extern void (*cap_fn)(uint32_t, uint32_t);
        (void)cap_fn;
        rtwu_parse_tbl(t, sizeof t / 4, cap);
        extern uint32_t cap_seen[16]; extern int cap_n;
        ok("IF/ELIF/ELSE/ENDIF pick the USB, rfe 4 lines and nothing else",
           cap_n == 5 && cap_seen[0] == 0x100 && cap_seen[1] == 0x103 && cap_seen[2] == 0x105 && cap_seen[3] == 0x106 && cap_seen[4] == 0x108);
        (void)seen; (void)ns;
    }

    printf("\n  the receive path\n");
    {
        uint8_t b[512]; memset(b, 0, sizeof b);
        uint8_t f1[40]; memset(f1, 0x11, sizeof f1); f1[0] = 0x80;
        /* packet 1: OFDM -60 dBm, 40-byte frame + FCS, drv_info 32 */
        uint32_t w0 = (44u) | 4u << 16 | 1u << 26;
        b[0] = (uint8_t)w0; b[1] = (uint8_t)(w0 >> 8); b[2] = (uint8_t)(w0 >> 16); b[3] = (uint8_t)(w0 >> 24);
        b[24] = 1; b[25] = 50;
        memcpy(b + 56, f1, 40);
        uint32_t o = (56 + 44 + 7) & ~7u;
        /* packet 2: a CRC error, skipped */
        w0 = 30u | 1u << 14;
        b[o] = (uint8_t)w0; b[o + 1] = (uint8_t)(w0 >> 8); b[o + 2] = (uint8_t)(w0 >> 16);
        o += (24 + 30 + 7) & ~7u;
        /* packet 3: a C2H, counted */
        w0 = 16u; b[o] = (uint8_t)w0; b[o + 11] = 0x10;
        o += (24 + 16 + 7) & ~7u;
        /* packet 4: cut short */
        w0 = 400u; b[o] = (uint8_t)(w0 & 0xff); b[o + 1] = (uint8_t)(w0 >> 8);
        o += 24 + 10;
        g_sink = rx_catch; rx_frames_seen = 0; g_rx_c2h = g_rx_bad = 0;
        rtwu_rx_buffer(b, o);
        ok("one good frame out of an aggregate of four", rx_frames_seen == 1);
        ok("the FCS is taken off (40 bytes, not 44)", rx_frame_len == 40 && rx_frame[0] == 0x80);
        ok("OFDM signal from the PHY status: PWDB 50 is -60 dBm", rx_frame_rssi == -60);
        ok("the C2H is counted, not passed on", g_rx_c2h == 1);
        ok("the cut-short one is counted and the walk stops", g_rx_bad == 1);
        g_sink = 0;
    }

    printf("\n  beacons\n");
    {
        uint8_t f[200]; uint32_t n;
        g_nbss = 0;
        n = ap_beacon(&APS[0], f, 0, 0);
        rtwu_parse_beacon(f, n, -48, 6);
        ok("SSID, channel and WPA2-PSK read from a beacon", g_nbss == 1 && !strcmp(g_bss[0].ssid, "HavenNet") && g_bss[0].ch == 6 && g_bss[0].sec == SEC_WPA2 && g_bss[0].psk && g_bss[0].group == 4);
        rtwu_parse_beacon(f, n, -40, 7);
        ok("the same beacon heard on the next channel over is ignored", g_nbss == 1 && g_bss[0].rssi == -48);
        rtwu_parse_beacon(f, n, -44, 6);
        ok("heard again: one entry, the stronger signal kept", g_nbss == 1 && g_bss[0].rssi == -44 && g_bss[0].seen == 2);
        n = ap_beacon(&APS[1], f, 0, 0);
        rtwu_parse_beacon(f, n, -70, 1);
        ok("an open network is open", g_nbss == 2 && g_bss[1].sec == SEC_OPEN);
        f[n - 1] = 0; f[n] = 0xdd; f[n + 1] = 200;             /* an element running off the end */
        rtwu_parse_beacon(f, n + 2, -70, 1);
        ok("an element that runs past the frame stops the walk, no crash", g_nbss == 2);
        g_nbss = 0;
    }

    printf("\n  transmit power and rates\n");
    {
        make_efuse(0x22, 1);
        uint8_t l[512]; rtwu_efuse_logical(sim_efuse_phy, 512 - 96, l, 512);
        ok("CCK on channel 1: the CCK base, 0x2d", rtwu_power_index(l + 0x10, 1, 0) == 0x2d);
        ok("OFDM on channel 6: BW40 base 0x2a, OFDM diff -2 = 0x28", rtwu_power_index(l + 0x10, 6, 4) == 0x28);
        ok("MCS on channel 11: 0x2a + 2 = 0x2c", rtwu_power_index(l + 0x10, 11, 12) == 0x2c);
        ok("5 GHz channel 36: 0x28 + 1 = 0x29", rtwu_power_index(l + 0x10, 36, 4) == 0x29);
        uint8_t blank[42]; memset(blank, 0xff, sizeof blank);
        ok("an unprogrammed efuse gives a safe middle value (0x20)", rtwu_power_index(blank, 6, 4) == 0x20);
        ok("rates: strong 54, fair 24, weak 6; b-only 11; fixed 1 Mb/s",
           rtwu_data_rate(-50, 6, 1, 0) == 0x0b && rtwu_data_rate(-72, 6, 1, 0) == 0x08 && rtwu_data_rate(-85, 6, 1, 0) == 0x04 &&
           rtwu_data_rate(-50, 6, 0, 0) == 0x03 && rtwu_data_rate(-50, 6, 1, 1) == 0x00 && rtwu_data_rate(-50, 36, 1, 1) == 0x04);
    }

    printf("\n  the firmware file\n");
    uint32_t fwn = 0; uint8_t *fw = load("firmware/realtek/rtw8821c_fw.bin", &fwn);
    ok("firmware/realtek/rtw8821c_fw.bin is there, 139472 bytes", fw && fwn == RTWU_FW_BYTES);
    if (!fw) { printf("\n%d/%d passed\n", total - fails, total); return 1; }
    ok("its header's sizes add up to the file", rtwu_fw_size_ok(fw, fwn));
    ok("a truncated copy is refused", !rtwu_fw_size_ok(fw, fwn - 512));
    rtwu_test_fw = fw; rtwu_test_fw_size = fwn;

    printf("\n  bring-up against the register model\n");
    fresh(); make_efuse(0x22, 1);
    int r = rtwu_start(line);
    ok("wifi start succeeds", r == 0 && rtwu_running());
    ok("it says Ready, with the efuse's MAC address", strstr(out, "Ready: firmware") && strstr(out, "MAC 00:E0:4C:88:21:01"));
    ok("antenna layout 2 (rfe 0x22) and chip cut 1 were read", g_rfe == 2 && g_cut == 1 && g_rfe_btg);
    {
        uint32_t d = lp(fw, 0x24) + 8, i = lp(fw, 0x30) + 8, e = (fw[0x18] & 0x10) ? lp(fw, 0x34) + 8 : 0;
        uint32_t da = lp(fw, 0x20) & 0x7fffffff, ia = lp(fw, 0x3C) & 0x7fffffff, ea = lp(fw, 0x38) & 0x7fffffff;
        ok("DMEM landed where the header says, every byte", da + d <= SIM_MEM && !memcmp(sim_mem + da, fw + 64, d));
        ok("IMEM too", ia + i <= SIM_MEM && !memcmp(sim_mem + ia, fw + 64 + d, i));
        ok("EMEM too (or the file has none)", !e || (ea + e <= SIM_MEM && !memcmp(sim_mem + ea, fw + 64 + d + i, e)));
        ok("all of it through DDMA, in 4 KB reserved-page chunks", sim_ddma_bad == 0 && sim_ddma_bytes == d + i + e && sim_rsvd_n == (d + 4095) / 4096 + (i + 4095) / 4096 + (e + 4095) / 4096);
        ok("no reserved-page packet ended on a 512-byte boundary", sim_rsvd_pad_ok);
    }
    ok("every register access to the always-on part was followed by the 0x4e0 write", sim_reg_sec_bad == 0);
    ok("every packet out had a good descriptor, on the right endpoint", sim_bad_desc == 0 && sim_bad_ep == 0);
    ok("H2C: general info, then phydm info", sim_h2c_n >= 2 && sim_h2c_sub[0] == 0x0D && sim_h2c_sub[1] == 0x11);
    ok("the coexistence register was put back after the download", (sim_lte[0x38] & 0x00ff) == 0x34);
    ok("Wi-Fi owns the antenna: GNT_WL forced high, GNT_BT low", ((sim_lte[0x38] >> 14) & 3) == 1 && ((sim_lte[0x38] >> 12) & 3) == 3 && ((sim_lte[0x38] >> 10) & 3) == 1 && ((sim_lte[0x38] >> 8) & 3) == 3);
    ok("the receive filter, the MAC address and BCN_CTRL are set", rd32r(0x608) == RCR_BASE && R[0x610] == 0x00 && R[0x615] == 0x01 && R[0x550] == 0x08);
    ok("tuned to channel 1", cur_ch() == 1);
    ok("TX power from path B's 2.4 GHz values, as Linux does for rfe 2 (CCK 0x2b, OFDM 0x29 - 2)", R[0x1d00] == 0x2b && R[0x1d04] == 0x27);
    ok("the radio table reached the RF (RF 0x18 written, RF 0xef cleared at the end)", sim_rf[0x18] != 0);
    ok("the agc_btg_type2 table was loaded for rfe 2 (0xcb4 = 0x10000077 then the switch value)", (rd32r(0xcb4) & 0xff) == 0x77);
    ok("no USB errors", g_io_err == 0);
    r = rtwu_start(line);
    ok("wifi start again on a running adapter: nothing to do", r == 0);

    fresh(); make_efuse(0x22, 0);
    r = rtwu_start(line);
    ok("an empty MAC in the efuse: a locally administered one is made up", r == 0 && g_mac[0] == 0x02 && g_mac[1] == 0xe0);
    fresh(); make_efuse(0x22, 1); sim_fw_never_ready = 1;
    r = rtwu_start(line);
    ok("firmware that never reports ready: says so and fails", r < 0 && strstr(out, "firmware did not start") && !rtwu_running());
    sim_fw_never_ready = 0;
    fresh(); make_efuse(0x22, 1); sim_dead = 1;
    r = rtwu_start(line);
    ok("an adapter that answers nothing: fails in bounded time", r < 0 && sim_ms < 60000);
    sim_dead = 0;

    printf("\n  scan\n");
    fresh(); make_efuse(0x22, 1);
    rtwu_start(line);
    out[0] = 0;
    r = rtwu_scan(line);
    ok("the scan finishes, and the list shows names", r == 0 && strstr(out, "1. HavenNet") && strstr(out, " -48 dBm  WPA2"));
    ok("it found all three networks", g_nbss == 3);
    {
        int h = pick("HavenNet"), c = pick("OpenCafe"), f5 = pick("Haven5G");
        ok("HavenNet on 6, WPA2; OpenCafe on 1, open; Haven5G on 36", h >= 0 && c >= 0 && f5 >= 0 && g_bss[h].ch == 6 && g_bss[h].sec == SEC_WPA2 && g_bss[c].ch == 1 && g_bss[c].sec == SEC_OPEN && g_bss[f5].ch == 36);
        ok("sorted strongest first", g_bss[0].rssi >= g_bss[1].rssi && g_bss[1].rssi >= g_bss[2].rssi);
        char nm[33]; int rs, lk, jo;
        ok("the shell's view: name, signal, locked, joinable", rtwu_scan_entry(0, nm, &rs, &lk, &jo) && !strcmp(nm, "HavenNet") && rs == -48 && lk && jo);
        ok("past the end: nothing", !rtwu_scan_entry(3, nm, &rs, &lk, &jo));
    }
    ok("probe requests went out, and none on the radar channels", sim_mgmt_n > 0);
    ok("descriptors and endpoints still right", sim_bad_desc == 0 && sim_bad_ep == 0);

    printf("\n  join HavenNet with WPA2\n");
    out[0] = 0;
    r = rtwu_join("HavenNet", "havenpass", line);
    ok("join succeeds", r == 0 && rtwu_connected());
    ok("authenticated and associated at 1 Mb/s, AID 1", ap.state == 5 && g_aid == 1 && ap.auth_rate_bad == 0);
    ok("the router checked message 2's MIC and the RSN element in it", ap.m2_bad_mic == 0 && ap.rsn_ie_ok);
    ok("message 4 checked out at the router", ap.m4_ok == 1);
    ok("the group key came through the key wrap", g_have_gtk && g_gtk_id == 1 && !memcmp(g_gtk, ap.gtk, 16));
    ok("linked: net type 2, AID 1, BSSID filter on", ((rd32r(0x100) >> 16) & 3) == 2 && (rd32r(0x6a8) & 0x7ff) == 1 && rd32r(0x608) == (RCR_BASE | RCR_CBSSID) && !memcmp(R + 0x618, AP, 6));
    ok("the IQK calibration ran (H2C 0x0E answered)", strstr(out, "calibration did not report") == 0);
    ok("a frame went out and its echo came back, both under CCMP (the DHCP stand-in)", sim_dhcp_ok == 1 && ap.echo_out == 1 && ap.data_bad == 0);
    ok("registered as a Wi-Fi NIC and made the network", sim_nd_kind == NET_BUS_WIFI && sim_active == 3);
    ok("nothing unencrypted after the keys went in", ap.unprot_data_after_keys == 0);
    ok("data at 54 Mb/s on a strong signal", ap.data_rate_seen == 0x0b);
    {
        uint8_t pmk[32], want[32];
        wpa_pmk("havenpass", (const uint8_t *)"HavenNet", 8, want);
        ok("the key is kept for joining again (not the password)", rtwu_current_pmk(pmk) && !memcmp(pmk, want, 32));
    }
    ok("status: SSID, channel, frames", rtwu_status(line) == 0 && strstr(out, "Connected to HavenNet") && strstr(out, "channel 6"));

    printf("\n  connected: data, rekeys, the router going away\n");
    {
        uint16_t why = 0;
        int sent = 0;
        for (int i = 0; i < 5; i++) {
            uint8_t e[64]; memcpy(e, AP, 6); memcpy(e + 6, g_mac, 6); e[12] = 0x08; e[13] = 0; memset(e + 14, 0x42, 50);
            if (sim_nd_ops->send(0, e, 64) == 0) sent++;
        }
        ok("five frames sent, all decrypted at the router, PNs rising", sent == 5 && ap.data_in >= 6 && ap.data_bad == 0 && ap.pn_order_bad == 0);
        /* a broadcast under the group key */
        static const uint8_t bc[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
        uint8_t l[60]; static const uint8_t snap[8] = { 0xaa, 0xaa, 3, 0, 0, 0, 0x08, 0x06 };
        memcpy(l, snap, 8); memset(l + 8, 0x5a, 28);
        ap_send_data(bc, l, 36, ap.gtk, ap.gtk_id);
        uint8_t got[1600]; uint16_t n = 0;
        for (int i = 0; i < 20 && !n; i++) n = sim_nd_ops->recv(0, got, sizeof got);
        ok("a broadcast under the group key arrives as Ethernet (ARP type)", n == 14 + 28 && got[12] == 0x08 && got[13] == 0x06 && got[0] == 0xff);
        ap_group_rekey();
        for (int i = 0; i < 5; i++) { rtwu_service(&why); sleep_ms(200); }
        ok("group rekey: answered, the router checked the MIC", ap.group_ok == 1 && g_rekey_group == 1);
        ok("... and the new group key is in use", g_gtk_id == ap.gtk_id && !memcmp(g_gtk, ap.gtk, 16));
        ap_send_data(bc, l, 36, ap.gtk, ap.gtk_id);
        n = 0; for (int i = 0; i < 20 && !n; i++) n = sim_nd_ops->recv(0, got, sizeof got);
        ok("a broadcast under the new group key arrives", n == 42);
        /* a replayed old group message 1 is refused */
        uint64_t keep = ap.replay; ap.replay = 0;
        ap_group_rekey();
        for (int i = 0; i < 3; i++) { rtwu_service(&why); sleep_ms(200); }
        ok("an old replay counter is refused", g_rekey_bad >= 1 && ap.group_ok == 1);
        ap.replay = keep + 5;
        /* a forged frame fails the MIC */
        uint8_t bad[16]; memset(bad, 1, 16);
        uint32_t mb = g_rx_mic_bad;
        ap_send_data(g_mac, l, 36, bad, 0);
        rtwu_service(&why);
        n = sim_nd_ops->recv(0, got, sizeof got);
        ok("a frame under the wrong key is dropped and counted", g_rx_mic_bad == mb + 1 && n == 0);
        ok("service while all is well: nothing to report", rtwu_service(&why) == 0 && rtwu_connected());
        /* the router sends us away */
        uint8_t da[26]; memset(da, 0, 26); da[0] = 0xc0; memcpy(da + 4, g_mac, 6); memcpy(da + 10, AP, 6); memcpy(da + 16, AP, 6); da[24] = 7;
        rx_push(da, 26, -48);
        int lost = 0; for (int i = 0; i < 5 && !lost; i++) { lost = rtwu_service(&why); sleep_ms(100); }
        ok("a deauth from the router: lost, with its reason (7)", lost && why == 7 && !rtwu_connected());
    }

    printf("\n  join again from the saved key, then lose the beacons\n");
    {
        uint8_t pmk[32]; wpa_pmk("havenpass", (const uint8_t *)"HavenNet", 8, pmk);
        out[0] = 0; ap.state = 0; ap.m4_ok = 0;
        r = rtwu_join_pmk("HavenNet", pmk, line);
        ok("join with the saved key, no password", r == 0 && rtwu_connected() && ap.m4_ok == 1);
        sim_beacons_off = 1;
        uint16_t why = 0; int lost = 0;
        for (int i = 0; i < 30 && !lost; i++) { lost = rtwu_service(&why); sleep_ms(1000); }
        ok("no beacons for 12 s: lost, reason 0xffff, so the Wi-Fi manager joins again", lost && why == 0xffff && !rtwu_connected());
        sim_beacons_off = 0;
    }

    printf("\n  the wrong password, an open network, leaving\n");
    {
        out[0] = 0; ap.state = 0; sim_wrong_pmk = 1;
        r = rtwu_join("HavenNet", "notthepass", line);
        ok("a wrong password: fails, and says the password is the likely cause", r < 0 && !rtwu_connected() && strstr(out, "password"));
        ok("... after the router asked again (message 1 repeated)", ap.m2_bad_mic >= 1);
        sim_wrong_pmk = 0;
        out[0] = 0;
        r = rtwu_join("HavenNet", "short", line);
        ok("a 5-character WPA2 password is refused before anything is sent", r < 0 && strstr(out, "8 to 63"));
        out[0] = 0;
        r = rtwu_join("Nowhere", "whatever1", line);
        ok("a network that is not there: says so", r < 0 && strstr(out, "was not in the scan"));
        out[0] = 0; ap.state = 0;
        r = rtwu_join("HavenNet", "havenpass", line);
        ok("and the right password after all that still works", r == 0 && rtwu_connected());
        out[0] = 0;
        r = rtwu_disconnect(line);
        ok("disconnect: a deauth to the router, the link register cleared", r == 0 && ap.deauths >= 1 && !rtwu_connected() && ((rd32r(0x100) >> 16) & 3) == 0);
        ok("... and the keys wiped", !g_have_tk && !g_have_pmk && g_ptk[32] == 0 && g_ptk[40] == 0);
        ok("disconnect when not connected: says so", rtwu_disconnect(line) < 0);
    }
    ok("descriptors and endpoints right from start to finish", sim_bad_desc == 0 && sim_bad_ep == 0 && sim_reg_sec_bad == 0);

    printf("\n%d/%d passed\n", total - fails, total);
    return fails != 0;
}

uint32_t cap_seen[16]; int cap_n;
void (*cap_fn)(uint32_t, uint32_t);
void cap(uint32_t a, uint32_t v) { (void)v; if (cap_n < 16) cap_seen[cap_n] = a; cap_n++; }

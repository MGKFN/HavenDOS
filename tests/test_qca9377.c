/* tests/test_qca9377.c -- v0.9.21.5: drivers/qca9377.c against a pretend
 * Qualcomm QCA9377 and a pretend WPA2 router.
 *
 * The only real card is in JSplashh's laptop. So everything that can be
 * checked without it is checked here. The pretend card has:
 *
 *   - a boot ROM that takes board data, the setup program and firmware, by
 *     the slow way (chip 1.0) and through the memory window (chip 1.1), and
 *     compares every byte with the real firmware file;
 *   - copy engines that only move what the driver's rings say;
 *   - HTC with the few credits the real one has, WMI commands checked for
 *     their record types and lengths, HTT data in both directions;
 *   - keys: a frame is only sent encrypted, or handed over decrypted, when
 *     the driver installed the same key the router uses.
 *
 * What it cannot check is whether the real card agrees with Linux's
 * ath10k, which the driver follows. That is JSplashh's test.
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
#define QCA_TEST 1

/* ── the clock ── */
static uint32_t sim_ms = 1000, sim_us; static void sim_tick(void);
void sleep_ms(uint32_t ms) { sim_ms += ms; sim_tick(); }
void udelay(uint32_t us) { sim_us += us; sim_ms += sim_us / 1000; sim_us %= 1000; }
uint32_t boot_ms(void) { return sim_ms; }
static uint32_t ent = 12345;
uint32_t entropy_u32(void) { ent = ent * 1103515245u + 12345u; return ent; }

/* the kernel's own formatter, not printf: it has no widths and writes hex in
   capitals, and v0.9.21.5's first version got both wrong */
#define RING3_APP
#include "../kernel/klog.c"
#undef RING3_APP
static char klogbuf[65536]; static int klog_long;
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
static int sim_allocs; static uint32_t sim_alloc_bytes; static int sim_no_mem;
void *kmalloc(size_t n) { if (sim_no_mem) return 0; sim_allocs++; sim_alloc_bytes += (uint32_t)n; return malloc(n); }
void kfree(void *p) { sim_allocs--; free(p); }
uint32_t qca_test_sub;
const uint8_t *qca_test_fw, *qca_test_bd2, *qca_test_bd; uint32_t qca_test_fw_size, qca_test_bd2_size, qca_test_bd_size;
static const uint8_t AP[6] = { 0x10, 0x20, 0x30, 0x40, 0x50, 0x01 };
static int sim_dhcp_tries, sim_dhcp_ok;
int dhcp_request(void);   /* below: an echo through the router */

#include "../drivers/qca9377.c"

/* ══ the pretend card ══════════════════════════════════════════════════ */
static uint32_t R[0x100000 / 4];
#define REG(a) R[(a) / 4]
static uint8_t *TM;                       /* 16 MB: the card's own address space */
static int sim_hw11 = 1, sim_gone, sim_asleep, sim_bad, sim_mode;     /* mode: 0 off, 1 boot ROM, 2 firmware */
static int sim_mgmt_path;                 /* 0 WMI, 1 HTT 3.x TX_FRM, 2 HTT 2.x MGMT_TX */
static int sim_reorder = 1, sim_diag_broken, sim_never_ready, sim_start_status, sim_mute_scan, sim_silent;
static uint32_t sim_resets, sim_warm, sim_ce_rst, sim_bmi_n, sim_lz_to, sim_lz_len, sim_exec, sim_start_addr, sim_pll_ok;
static uint8_t *sim_lz; static uint8_t *sim_otp; static uint32_t sim_otp_len, sim_board_off;
static char sim_why[256];
#define BAD(...) do { if (!sim_bad++) snprintf(sim_why, sizeof sim_why, __VA_ARGS__); } while (0)
static uint32_t t32(uint32_t a) { return le32(TM + (a & 0xffffff)); }
static void     t32w(uint32_t a, uint32_t v) { put32(TM + (a & 0xffffff), v); }

#define PCIE_ST 0x412000u
#define PIPE_AT 0x412100u
#define SVC_AT  0x412300u
#define BOARD_AT 0x410000u          /* clear of where the firmware goes */
static void rom_boot(void)
{
    memset(TM + 0x400800, 0, 0x200);
    t32w(HI(HI_INTERCONN), PCIE_ST); t32w(PCIE_ST, PIPE_AT); t32w(PCIE_ST + 4, SVC_AT); t32w(PCIE_ST + 0x20, 3);
    t32w(HI(HI_BOARD), BOARD_AT); t32w(HI(HI_OPTION), 0);
    REG(R_FW_IND) = sim_never_ready ? 0 : 2; sim_mode = 1;
    REG(R_CORE_CTRL) = (REG(R_CORE_CTRL) & ~0x27ffu) | 2;    /* the window starts at 4 MB */
    REG(R_CPU_ADDR_MSB) = 4;
}
static void ce_regs_clear(void) { for (int i = 0; i < 8; i++) memset(&REG(CE_BASE(i)), 0, 0x60); }

/* ── copy engines ── */
#define OQ 600
static struct { uint8_t b[2048]; uint32_t n; } *oq[3]; static uint32_t oqh[3], oqt[3];
static int ce_deliver(int i, const uint8_t *b, uint32_t n)           /* into the host's next posted buffer */
{
    uint32_t base = CE_BASE(i), sz = REG(base + CE_DR_SIZE), rd = REG(base + CE_DR_RIDX), w = REG(base + CE_DR_WIDX);
    if (!sz || rd == w) return 0;
    volatile ced_t *d = (volatile ced_t *)(uintptr_t)REG(base + CE_DR_BASE) + rd;
    if (d->len) BAD("CE %d: a posted buffer's length was not 0", i);
    memcpy((void *)(uintptr_t)d->addr, b, n);
    d->len = (uint16_t)n;
    REG(base + CE_DR_RIDX) = (rd + 1) & (sz - 1);
    return 1;
}
static void ce_flush(int i) { while (oqt[i] != oqh[i] && ce_deliver(i, oq[i][oqt[i]].b, oq[i][oqt[i]].n)) oqt[i] = (oqt[i] + 1) % OQ; }
static void ce_out(int i, const uint8_t *b, uint32_t n)
{
    if (n > 2048) { BAD("the pretend card made a message of %u", n); return; }
    uint32_t nx = (oqh[i] + 1) % OQ;
    if (nx == oqt[i]) return;
    memcpy(oq[i][oqh[i]].b, b, n); oq[i][oqh[i]].n = n; oqh[i] = nx;
    ce_flush(i);
}
static uint8_t *tgt(uint32_t ce)          /* what a CE address means in the card's memory */
{
    uint32_t off = ce & 0xfffff;
    if ((ce >> 21) != (REG(R_CORE_CTRL) & 0x7ff)) BAD("memory window address %x has the wrong top", ce);
    return TM + (((ce & 0x100000) ? (REG(R_CPU_ADDR_MSB) & 0xf) << 20 : 0) | off);
}
static void diag_go(uint32_t s, uint32_t n)
{
    uint32_t b = CE_BASE(7), rd = REG(b + CE_DR_RIDX), sz = REG(b + CE_DR_SIZE);
    if (rd == REG(b + CE_DR_WIDX)) { BAD("memory window: no destination posted"); return; }
    volatile ced_t *d = (volatile ced_t *)(uintptr_t)REG(b + CE_DR_BASE) + rd;
    if (sim_diag_broken && s > 0x1000000 && n > 256 && sim_mode == 1 && t32(HI(HI_BOARD_INIT))) return;   /* the quick way fails, only while loading */
    if (s < 0x1000000) memcpy((void *)(uintptr_t)d->addr, tgt(s), n);
    else memcpy(tgt(d->addr), (void *)(uintptr_t)s, n);
    d->len = (uint16_t)n;
    REG(b + CE_DR_RIDX) = (rd + 1) & (sz - 1);
}
static void rom_cmd(const uint8_t *m, uint32_t n);
static void htc_from_host(int ce, const uint8_t *m, uint32_t n);
static uint8_t gat[4096]; static uint32_t gatn, gat_parts;
static void src_go(int i)
{
    uint32_t b = CE_BASE(i), sz = REG(b + CE_SR_SIZE);
    if (!sz) { BAD("CE %d: sent before the ring was set", i); return; }
    while (REG(b + CE_SR_RIDX) != REG(b + CE_SR_WIDX)) {
        volatile ced_t *d = (volatile ced_t *)(uintptr_t)REG(b + CE_SR_BASE) + REG(b + CE_SR_RIDX);
        uint32_t a = d->addr, n = d->len, max = REG(b + CE_CTRL1) & 0xffff;
        REG(b + CE_SR_RIDX) = (REG(b + CE_SR_RIDX) + 1) & (sz - 1);
        if (!n || n > max) { BAD("CE %d: %u bytes, at most %u", i, n, max); continue; }
        if (i == 7) { diag_go(a, n); continue; }
        if (gatn + n > sizeof gat) { BAD("CE %d: gathered too much", i); gatn = 0; continue; }
        memcpy(gat + gatn, (void *)(uintptr_t)a, n); gatn += n; gat_parts++;
        if (d->flags & CE_GATHER) continue;
        if (gatn > max) BAD("CE %d: %u bytes gathered, at most %u", i, gatn, max);
        n = gatn; gatn = 0;
        if (sim_mode == 1) { if (i == 0) rom_cmd(gat, n); else BAD("CE %d used while the boot ROM runs", i); }
        else if (sim_mode == 2) htc_from_host(i, gat, n);
        gat_parts = 0;
    }
}
uint32_t qca_test_rr(uint32_t a)
{
    if (sim_gone) return 0xffffffffu;
    if (a >= 0x100000 || (a & 3)) { BAD("register %x read", a); return 0; }
    if (sim_asleep && a < PCIE_LOCAL) { BAD("register %x read while the card sleeps", a); return 0xdeadbeef; }
    if (a == R_RTC_STATE) return sim_asleep ? 5 : 3;
    return REG(a);
}
void qca_test_wr(uint32_t a, uint32_t v)
{
    if (sim_gone) return;
    if (a >= 0x100000 || (a & 3)) { BAD("register %x written", a); return; }
    if (sim_asleep && a < PCIE_LOCAL) { BAD("register %x written while the card sleeps", a); return; }
    if (a == R_SOC_WAKE) { sim_asleep = !(v & 1); return; }
    if (a == R_GLOBAL_RESET) {
        if ((REG(a) & 1) && !(v & 1)) { sim_resets++; ce_regs_clear(); REG(R_CORE_CTRL) = 0; rom_boot(); sim_asleep = 1; }
        REG(a) = v; return;
    }
    if (a == R_RESET_CTRL) {
        if (v & 0x40) { sim_warm++; rom_boot(); v &= ~0x40u; }
        if ((REG(a) & 1) && !(v & 1)) { ce_regs_clear(); sim_ce_rst++; }
        REG(a) = v; return;
    }
    REG(a) = v;
    for (int i = 0; i < 8; i++) {
        if (a == CE_BASE(i) + CE_SR_WIDX) src_go(i);
        if (a == CE_BASE(i) + CE_DR_WIDX && (i == 1 || i == 2) && sim_mode == 2) ce_flush(i);
    }
}

/* ── the boot ROM ── */
static void fw_boot(void);
static uint32_t sim_info_fail;
static void rom_cmd(const uint8_t *m, uint32_t n)
{
    uint8_t r[256]; uint32_t c = le32(m), a = n >= 8 ? le32(m + 4) : 0, rn = 0;
    sim_bmi_n++;
    if (!(REG(R_CORE_CTRL) & 0x2000)) BAD("the card's processor was not woken before the boot ROM was used");
    if (!(t32(HI(HI_OPTION2)) & 0x10)) BAD("the pipe setup was not declared done");
    switch (c) {
    case 1: if (n != 4) BAD("DONE length %u", n); fw_boot(); return;
    case 2: rn = le32(m + 8); if (n != 12 || rn > 256) { BAD("READ_MEMORY %u %u", n, rn); return; } memcpy(r, TM + (a & 0xffffff), rn); break;
    case 3: if (n != 12 + le32(m + 8) || (n & 3) || n > 256) BAD("WRITE_MEMORY %u for %u", n, le32(m + 8)); memcpy(TM + (a & 0xffffff), m + 12, n - 12); return;
    case 4: sim_exec++; if (a != 0x1234 || le32(m + 8)) BAD("EXECUTE %x", a);
        sim_otp = sim_lz; sim_otp_len = sim_lz_len; sim_lz = 0; sim_lz_len = 0;
        put32(r, 0); rn = 4; break;
    case 5: sim_start_addr = a; return;
    case 6: rn = 4; put32(r, a == RTC_SOC + 0x32c ? 3u << 8 : a < 0x100000 ? REG(a) : 0); break;
    case 7: if (a >= 0x100000) { BAD("WRITE_SOC %x", a); return; } REG(a) = le32(m + 8); if (a == RTC_WMAC + 0x14 && !(REG(a) & 0x50000)) sim_pll_ok = REG(a); return;
    case 8: put32(r, 12); put32(r + 4, sim_info_fail ? 0x1234 : sim_hw11 ? 0x05020001 : 0x05020000); put32(r + 8, 0x11); rn = 12; break;
    case 13: if (!a) return; sim_lz_to = a; free(sim_lz); sim_lz = malloc(1 << 20); sim_lz_len = 0; return;
    case 14: if (!sim_lz || n != 8 + a || (a & 3)) { BAD("LZ_DATA %u for %u", n, a); return; } memcpy(sim_lz + sim_lz_len, m + 8, a); sim_lz_len += a; return;
    default: BAD("boot ROM command %u", c); return;
    }
    if (!ce_deliver(1, r, rn)) BAD("no buffer for the boot ROM's answer");
}
/* every segment of the firmware file, in the card's memory */
static uint32_t fw_wrong(void)
{
    uint32_t n, w = 0; const uint8_t *p = fw_part(3, &n);
    for (p += 8; ; ) {
        uint32_t a = le32(p), l = le32(p + 4); p += 8;
        if (l == 0xffffffffu) break;
        if (l == 0xfffffffdu) { if (a != sim_start_addr) w++; continue; }
        if (memcmp(TM + (a & 0xffffff), p, l)) w++;
        p += l;
    }
    return w;
}

/* ── HTC, WMI ── */
#define CRED_N 2
#define CRED_SZ 1792u
#define E_HTT 1
#define E_WMI 2
static int fw_credits, fw_setup, fw_inited, fw_vdev, fw_started, fw_peer, fw_up_, fw_auth, fw_ps = 1, fw_qos, fw_ht_peer;
static uint32_t fw_cmds, fw_vdev_n, fw_scans, fw_chan_mhz, fw_chan_flags, fw_rx_ring, fw_rx_idx, fw_rx_rd, fw_rx_len, fw_assoc_flags, fw_assoc_caps, fw_nchan, fw_regd;
static uint8_t fw_tk[16], fw_gtk[32], fw_bssid[6]; static int fw_have_tk, fw_have_gtk, fw_gtk_id, fw_gtk_cipher; static uint32_t fw_chunk_bytes, fw_wmm_set;
static const uint8_t STA[6] = { 0x02, 0x9c, 0x77, 0x11, 0x22, 0x33 };
static FILE *dump;
static void htc_out(int ce, int eid, const uint8_t *p, uint32_t n, int credits)
{
    uint8_t b[2048]; uint32_t tl = credits ? 8 : 0;
    htc_hdr(b, (uint8_t)eid, credits ? 2 : 0, n + tl, 0);
    b[4] = (uint8_t)tl;
    memcpy(b + 8, p, n);
    if (credits) { uint8_t *t = b + 8 + n; t[0] = 1; t[1] = 4; t[2] = t[3] = 0; t[4] = E_WMI; t[5] = (uint8_t)credits; t[6] = t[7] = 0; }
    ce_out(ce, b, 8 + n + tl);
}
static void fw_boot(void)
{
    if (!(REG(PCIE_LOCAL + 4) | 1)) return;
    sim_mode = 2; fw_credits = CRED_N; fw_setup = fw_inited = fw_vdev = fw_started = fw_peer = fw_up_ = fw_auth = fw_have_tk = fw_have_gtk = 0; fw_rx_ring = 0; fw_rx_rd = 0; fw_wmm_set = 0;
    for (int i = 0; i < 3; i++) oqh[i] = oqt[i] = 0;
    static const uint8_t rdy[8] = { 1, 0, CRED_N, 0, CRED_SZ & 255, CRED_SZ >> 8, 8, 0 };
    if (!sim_never_ready) htc_out(1, 0, rdy, 8, 0);
}
static uint8_t evb[2048]; static uint32_t evn;
static void ev(uint32_t id) { memset(evb, 0, sizeof evb); put32(evb, id); evn = 4; }
static uint8_t *evt(uint16_t tag, uint32_t n) { uint8_t *p = evb + evn; put16(p, (uint16_t)n); put16(p + 2, tag); evn += 4 + n; return p + 4; }
static void ev_go(void) { htc_out(2, E_WMI, evb, evn, 0); }
static void send_svc_ready(void)
{
    ev(1);
    uint8_t *p = evt(32, 76 + 20);
    static const uint32_t abi[6] = { 1u << 24, 53, 0x5F414351, 0x4C4D, 0, 0 };
    put32(p, 0x20021);
    for (int i = 0; i < 6; i++) put32(p + 4 + 4 * i, abi[i]);
    put32(p + 40, 0x100b | 0x60); put32(p + 72, 3);
    put32(evt(33, 36), 0x6c);
    uint8_t *b = evt(16, 32 * 4);                /* four services a word */
    static const int on[] = { 0, 1, 29, 37, 92 };
    for (unsigned i = 0; i < sizeof on / sizeof on[0]; i++) b[on[i] / 4 * 4] |= (uint8_t)(1 << (on[i] % 4));
    if (sim_reorder) b[65 / 4 * 4] |= 1 << (65 % 4);
    if (sim_mgmt_path == 0) b[76 / 4 * 4] |= 1 << (76 % 4);
    p = evt(18, 3 * 20);
    static const uint32_t rq[3][4] = { { 1, 700, 4, 0 }, { 2, 1021, 1, 0 }, { 3, 4096, 0, 3 } };
    for (int i = 0; i < 3; i++, p += 20) { put16(p, 16); put16(p + 2, 34); for (int k = 0; k < 4; k++) put32(p + 4 + 4 * k, rq[i][k]); }
    ev_go();
}
static void air_tx_mgmt(const uint8_t *f, uint32_t n);
static void air_scan(int passive_ok);
static void fw_scan_done(void);
static const uint8_t *want(const uint8_t *p, uint32_t n, uint16_t tag, int nth, uint32_t len, const char *what)
{
    uint32_t l = 0; const uint8_t *q = ev_tlv(p, n, tag, nth, &l);
    if (!q || (len != ~0u && l != len)) { BAD("%s: record %u is %s (%u bytes)", what, tag, q ? "the wrong length" : "missing", l); return 0; }
    return q;
}
static void mg_done(uint32_t id, int okk) { ev(0x7006); uint8_t *p = evt(423, 20); put32(p, id); put32(p + 4, okk ? 0 : 1); ev_go(); }
static int sim_mgmt_ack = 1;
static void on_cmd(const uint8_t *p, uint32_t n)
{
    uint32_t id = le32(p); const uint8_t *q;
    fw_cmds++;
    if (dump) { fwrite(&n, 4, 1, dump); fwrite(p, 1, n, dump); }
    p += 4; n -= 4;
    { uint32_t o = 0; while (o + 4 <= n) { if (le16(p + o) & 3) BAD("command %x: a record of %u bytes", id, le16(p + o)); o += 4u + le16(p + o); } if (o != n) BAD("command %x: records end at %u of %u", id, o, n); }
    if (!fw_inited && id != 1) { BAD("command %x before INIT", id); return; }
    switch (id) {
    case 0x1: {
        uint32_t cl = 0; const uint8_t *c;
        if (!(q = want(p, n, 74, 0, 28, "INIT")) || !want(p, n, 75, 0, 176, "INIT") || !(c = ev_tlv(p, n, 18, 0, &cl))) return;
        if (le32(q) != 1u << 24 || le32(q + 8) != 0x5F414351 || le32(q + 24) * 20 != cl) BAD("INIT: version or chunk count");
        const uint8_t *rc = ev_tlv(p, n, 75, 0, &cl);
        if (le32(rc + 8) != (sim_reorder ? 4u : 0u) || le32(rc + 52) != 1 || le32(rc + 112) != 1056) BAD("INIT: resources");
        fw_chunk_bytes = 0;
        for (uint32_t i = 0; i < le32(q + 24); i++, c += 20) { if (le16(c + 2) != 76 || (le32(c + 8) & 0xfff)) BAD("INIT: chunk"); memset((void *)(uintptr_t)le32(c + 8), 0xa5, le32(c + 12)); fw_chunk_bytes += le32(c + 12); }
        fw_inited = 1;
        ev(2); q = evt(35, 36); memcpy((uint8_t *)(uintptr_t)q + 24, STA, 6); ev_go();
        break; }
    case 0x1d001: if ((q = want(p, n, 149, 0, 4, "ECHO"))) { ev(0x1d001); put32(evt(54, 4), le32(q)); ev_go(); } break;
    case 0x5001: if ((q = want(p, n, 86, 0, 20, "VDEV_CREATE"))) { if (fw_vdev || le32(q + 4) != 2 || memcmp(q + 12, STA, 6)) BAD("VDEV_CREATE"); fw_vdev = 1; fw_vdev_n++; } break;
    case 0x5002: want(p, n, 87, 0, 4, "VDEV_DELETE"); if (!fw_vdev) BAD("VDEV_DELETE without one"); fw_vdev = 0; ev(0x5006); evt(230, 4); ev_go(); break;
    case 0x4003: want(p, n, 82, 0, 12, "PDEV_SET_PARAM"); break;
    case 0x5008: want(p, n, 95, 0, 12, "VDEV_SET_PARAM"); if (!fw_vdev) BAD("VDEV_SET_PARAM without a device"); break;
    case 0x500d: if ((q = want(p, n, 199, 0, 116, "VDEV_SET_WMM")) && le32(q + 8) == 15 && le32(q + 12) == 1023 && le32(q + 16) == 3 && le32(q + 4 + 84 + 4) == 3) fw_wmm_set = 1; break;
    case 0x9002: want(p, n, 109, 0, 12, "STA_PS_PARAM"); break;
    case 0x9001: if ((q = want(p, n, 108, 0, 8, "STA_PS_MODE"))) fw_ps = (int)le32(q + 4); break;
    case 0x1c005: if ((q = want(p, n, 127, 0, 16, "KEEPALIVE")) && le32(q + 12)) BAD("KEEPALIVE on"); want(p, n, 128, 0, 16, "KEEPALIVE"); break;
    case 0x3003: {
        uint32_t l; if (!(q = want(p, n, 79, 0, 4, "SCAN_CHAN_LIST"))) return;
        fw_nchan = le32(q); q = ev_tlv(p, n, 18, 0, &l);
        if (!q || l != fw_nchan * 28) { BAD("SCAN_CHAN_LIST: %u channels", fw_nchan); return; }
        for (uint32_t i = 0; i < fw_nchan; i++, q += 28) { uint32_t f = le32(q + 4), fl = le32(q + 16); if (le16(q) != 24 || le16(q + 2) != 80 || f != le32(q + 8) || (f > 2462) != !!(fl & 0x80) || (f < 3000 ? 1u : 0u) != (fl & 0x3f)) BAD("channel %u flags %x", f, fl); }
        break; }
    case 0x4001: if ((q = want(p, n, 81, 0, 24, "REGDOMAIN"))) fw_regd = le32(q + 4); break;
    case 0x3001: {
        uint32_t l; if (!(q = want(p, n, 77, 0, 100, "START_SCAN"))) return;
        if (!fw_vdev || le32(q) != 0xA001 || le32(q + 64) != fw_nchan || le32(q + 68) != 1 || le32(q + 72) != 1) BAD("START_SCAN fields");
        if (!want(p, n, 16, 0, 4 * fw_nchan, "START_SCAN") || !want(p, n, 19, 0, 36, "START_SCAN") || !want(p, n, 19, 1, 8, "START_SCAN") || !ev_tlv(p, n, 17, 0, &l) || l != ((le32(q + 76) + 3) & ~3u)) BAD("START_SCAN lists");
        fw_scans++;
        ev(0x3001); put32(evt(36, 24), 1); ev_go();
        if (sim_silent) return;
        air_scan(1);
        if (!sim_mute_scan) fw_scan_done();
        break; }
    case 0x3002: want(p, n, 78, 0, 16, "STOP_SCAN"); fw_scan_done(); break;
    case 0x5003: {
        const uint8_t *c; if (!(q = want(p, n, 88, 0, 72, "VDEV_START")) || !(c = want(p, n, 80, 0, 24, "VDEV_START"))) return;
        want(p, n, 18, 0, 0, "VDEV_START");
        if (!fw_vdev || fw_started) BAD("VDEV_START twice");
        fw_chan_mhz = le32(c); fw_chan_flags = le32(c + 12); fw_started = !sim_start_status;
        ev(0x5001); put32(evt(40, 32) + 12, (uint32_t)sim_start_status); ev_go();
        break; }
    case 0x5006: want(p, n, 93, 0, 4, "VDEV_STOP"); if (!fw_started || fw_peer) BAD("VDEV_STOP out of order"); fw_started = 0; ev(0x5002); evt(41, 4); ev_go(); break;
    case 0x5007: want(p, n, 94, 0, 4, "VDEV_DOWN"); fw_up_ = 0; break;
    case 0x5005: if ((q = want(p, n, 92, 0, 16, "VDEV_UP"))) { if (!fw_started || !le32(q + 4) || memcmp(q + 8, fw_bssid, 6)) BAD("VDEV_UP"); fw_up_ = 1; } break;
    case 0x6001: if ((q = want(p, n, 97, 0, 16, "PEER_CREATE"))) {
        if (!fw_started || fw_peer) BAD("PEER_CREATE out of order");
        fw_peer = 1; memcpy(fw_bssid, q + 4, 6);
        uint8_t m[12] = { 3, 0, 9, 0 }; memcpy(m + 4, fw_bssid, 6); htc_out(1, E_HTT, m, 12, 0);
        break; } break;
    case 0x6002: want(p, n, 98, 0, 12, "PEER_DELETE"); if (!fw_peer) BAD("PEER_DELETE without one"); fw_peer = fw_auth = fw_have_tk = fw_have_gtk = 0; { static const uint8_t m[4] = { 4, 0, 9, 0 }; htc_out(1, E_HTT, m, 4, 0); } break;
    case 0x6003: want(p, n, 99, 0, 16, "PEER_FLUSH"); break;
    case 0x6004: if ((q = want(p, n, 100, 0, 20, "PEER_SET_PARAM"))) { if (!fw_peer || memcmp(q + 4, fw_bssid, 6)) BAD("PEER_SET_PARAM"); if (le32(q + 12) == 3) fw_auth = (int)le32(q + 16); } break;
    case 0x6005: {
        uint32_t l1, l2; if (!(q = want(p, n, 101, 0, 76, "PEER_ASSOC")) || !want(p, n, 102, 0, 16, "PEER_ASSOC")) return;
        fw_assoc_flags = le32(q + 20); fw_assoc_caps = le32(q + 32);
        fw_ht_peer = !!(fw_assoc_flags & 0x1000); fw_qos = !!(fw_assoc_flags & 2);
        if (!ev_tlv(p, n, 17, 0, &l1) || !ev_tlv(p, n, 17, 1, &l2) || l1 != ((le32(q + 68) + 3) & ~3u) || l2 != le32(q + 72) || !l1) BAD("PEER_ASSOC rates");
        if (fw_ht_peer && l2 < 1) BAD("PEER_ASSOC: 802.11n without rates makes the firmware stop");
        break; }
    case 0x5009: {
        const uint8_t *k; if (!(q = want(p, n, 96, 0, 92, "INSTALL_KEY"))) return;
        uint32_t len = le32(q + 80);
        if (!(k = want(p, n, 17, 0, (len + 3) & ~3u, "INSTALL_KEY")) || memcmp(q + 4, fw_bssid, 6)) return;
        if (le32(q + 16) == 0) { if (le32(q + 20) != 4 || len != 16 || le32(q + 12)) BAD("INSTALL_KEY pairwise"); memcpy(fw_tk, k, 16); fw_have_tk = 1; }
        else { fw_gtk_id = (int)le32(q + 12); fw_gtk_cipher = (int)le32(q + 20); if (len != (fw_gtk_cipher == 2 ? 32u : 16u) || le32(q + 84) != (fw_gtk_cipher == 2 ? 8u : 0u)) BAD("INSTALL_KEY group"); memcpy(fw_gtk, k, len); fw_have_gtk = 1; }
        uint8_t m[28] = { 0xb }; htc_out(1, E_HTT, m, 28, 0);
        break; }
    case 0x7008: {
        uint32_t l; const uint8_t *f; if (!(q = want(p, n, 422, 0, 28, "MGMT_TX")) || !(f = ev_tlv(p, n, 17, 0, &l))) { BAD("MGMT_TX"); return; }
        uint32_t len = le32(q + 20); const uint8_t *fr = (const uint8_t *)(uintptr_t)le32(q + 12);
        if (l != le32(q + 24) || l > 64 || memcmp(f, fr, l < len ? l : len) || le32(q + 16)) BAD("MGMT_TX body");
        if (!fw_started || !fw_peer) BAD("MGMT_TX with no channel");
        mg_done(le32(q + 4), sim_mgmt_ack);
        air_tx_mgmt(fr, len);
        break; }
    default: BAD("command %x is not known to the pretend card", id);
    }
}

/* ── HTT ── */
static uint32_t fw_tx_n, fw_tx_nokey, fw_tx_wrong_tid, sim_hold_tx, held[256], held_n;
static int sim_tx_status;
static void air_tx_data(const uint8_t *f, uint32_t n, int enc);
static void tx_compl(uint32_t id) { uint8_t m[8] = { 7, (uint8_t)sim_tx_status, 1, 0 }; put16(m + 4, (uint16_t)id); htc_out(1, E_HTT, m, 8, 0); }
static void on_htt(const uint8_t *m, uint32_t n)
{
    switch (m[0]) {
    case 0: { if (n != 4) BAD("VERSION_REQ %u", n); uint8_t r[4] = { 0, 40, sim_mgmt_path == 2 ? 2 : 3, 0 }; htc_out(1, E_HTT, r, 4, 0); break; }
    case 2: {
        static const uint16_t off[10] = { 59, 75, 21, 31, 3, 20, 6, 10, 1, 2 };
        if (n != 40 || m[1] != 1 || le16(m + 14) != 2048) BAD("RX_RING_CFG %u", n);
        for (int i = 0; i < 10; i++) if (le16(m + 20 + 2 * i) != off[i]) BAD("RX_RING_CFG offset %d", i);
        fw_rx_idx = le32(m + 4); fw_rx_ring = le32(m + 8); fw_rx_len = le16(m + 12); fw_rx_rd = 0;
        if (fw_rx_ring & 0xfff) BAD("RX ring alignment");
        break; }
    case 5: if (n != 3 || m[1] != 64 || m[2] != 3) BAD("AGGR_CFG"); break;
    case 7: { if (n != 56) BAD("MGMT_TX %u", n); const uint8_t *f = (const uint8_t *)(uintptr_t)le32(m + 4);
        uint8_t r[20] = { 0xe }; memcpy(r + 4, m + 8, 4); put32(r + 8, sim_mgmt_ack ? 0 : 1); htc_out(1, E_HTT, r, 20, 0);
        if (memcmp(f, m + 20, 26)) BAD("MGMT_TX header copy");
        air_tx_mgmt(f, le32(m + 12)); break; }
    case 1: {
        uint32_t type = m[1] >> 5, len = le16(m + 4), id = le16(m + 6), fr = le32(m + 8), tid = (le16(m + 2) >> 6) & 31;
        uint32_t pre = ((len < 50 ? len : 50) + 3) & ~3u;
        if (gat_parts != 2 || n != 16 + pre || !(m[1] & 1) || !(le16(m + 2) & 0x800) || le32(m + 12) != 0xffff) BAD("TX_FRM: %u bytes in %u parts for a frame of %u", n, gat_parts, len);
        if (type == 3) { if (tid != 17 || memcmp((void *)(uintptr_t)fr, m + 16, len < pre ? len : pre)) BAD("TX_FRM management"); tx_compl(id); air_tx_mgmt((const uint8_t *)(uintptr_t)fr, len); break; }
        if (type != 1) { BAD("TX_FRM type %u", type); return; }
        const uint8_t *g = (const uint8_t *)(uintptr_t)fr;
        if (le32(g + 4) != len || le32(g + 8) || memcmp((void *)(uintptr_t)le32(g), m + 16, len < pre ? len : pre)) BAD("TX_FRM pieces");
        fw_tx_n++;
        if ((tid == 16) != !fw_qos) fw_tx_wrong_tid++;
        if (sim_hold_tx) { if (held_n < 256) held[held_n++] = id; break; }
        int enc = !(m[1] & 4); const uint8_t *f = (const uint8_t *)(uintptr_t)le32(g);
        if (enc != !!(f[1] & 0x40)) BAD("TX_FRM: encryption asked for in one place only");
        tx_compl(id);
        if (enc && !fw_have_tk) { fw_tx_nokey++; break; }
        air_tx_data(f, len, enc);
        break; }
    default: BAD("HTT message %u", m[0]);
    }
}
static void htc_from_host(int ce, const uint8_t *m, uint32_t n)
{
    uint32_t len = le16(m + 2);
    if (n != 8 + len) { BAD("HTC length %u in %u bytes on CE %d", len, n, ce); return; }
    if (m[0] == 0 && ce == 0) {
        uint32_t id = le16(m + 8);
        if (id == 2 && len == 8) {
            uint32_t s = le16(m + 10), fl = le16(m + 12); uint8_t r[8] = { 3, 0 };
            put16(r + 2, (uint16_t)s); r[4] = 0; r[5] = s == 0x300 ? E_HTT : E_WMI; put16(r + 6, 2040);
            if ((s == 0x300 && fl != 8) || (s == 0x100 && fl != CRED_N << 8) || (s != 0x300 && s != 0x100)) BAD("CONNECT %x flags %x", s, fl);
            htc_out(1, 0, r, 8, 0);
        } else if (id == 5 && len == 12) { fw_setup = 1; send_svc_ready(); }
        else BAD("HTC control %u", id);
        return;
    }
    if (!fw_setup) { BAD("data before HTC was set up"); return; }
    if (m[0] == E_WMI && ce == 3) {
        int need = (int)((n + CRED_SZ - 1) / CRED_SZ);
        if ((fw_credits -= need) < 0) BAD("more WMI commands than credits");
        if (!(m[1] & 1)) BAD("no credit report asked for");
        on_cmd(m + 8, len);
        fw_credits += need;
        htc_out(1, 0, 0, 0, need);
    } else if (m[0] == E_HTT && ce == 4) on_htt(m + 8, len);
    else BAD("endpoint %u on CE %d", m[0], ce);
}
/* a data frame up to the host: into the receive ring, as the MAC would */
static int sim_rx_att; static uint32_t fw_rx_none;
static void rx_up(const uint8_t *f, uint32_t n, int prot, int has_key)
{
    uint32_t fill = *(volatile uint32_t *)(uintptr_t)fw_rx_idx;
    if (!fw_rx_ring || fw_rx_rd == fill) { fw_rx_none++; return; }
    uint32_t pa = le32((const uint8_t *)(uintptr_t)(fw_rx_ring + 4 * fw_rx_rd)); fw_rx_rd = (fw_rx_rd + 1) & (fw_rx_len - 1);
    uint8_t *b = (uint8_t *)(uintptr_t)pa;
    if (le32(b + 4)) BAD("a receive buffer came back with its done word set");
    memset(b, 0, 300);
    put32(b + 4, 0x80000003u | (uint32_t)sim_rx_att);
    put32(b + 12, prot ? (has_key ? 6u : 7u) << 28 : 7u << 28);
    put32(b + 24, n); put32(b + 32, 1u << 8);
    put32(b + 56, 0xC000);
    b[100] = 47;
    b[236] = 0x88; b[237] = (uint8_t)(f[1] | (prot ? 0x40 : 0));
    memcpy(b + 300, f, n);
    if (sim_reorder) {
        uint8_t m[16] = { 0x12, 0, 9, 0, 0, 0, 1, 0 }; put32(m + 8, pa); put16(m + 12, (uint16_t)n);
        htc_out(1, E_HTT, m, 16, 0);
    } else {
        uint8_t m[56]; memset(m, 0, sizeof m); m[0] = 1; put32(m + 4, 1u << 24); put16(m + 44, 1); m[52] = 1; m[53] = 1;
        htc_out(1, E_HTT, m, 56, 0);
    }
}
static void mgmt_up(const uint8_t *f, uint32_t n, int rssi, int ch)
{
    ev(0x7001); uint8_t *p = evt(44, 40); put32(p, (uint32_t)ch); put32(p + 4, (uint32_t)(rssi + 95)); put32(p + 16, n);
    memcpy(evt(17, (n + 3) & ~3u), f, n); ev_go();
}
static void fw_scan_done(void) { ev(0x3001); put32(evt(36, 24), 2); ev_go(); }

/* ══ the air and the router ════════════════════════════════════════════ */
typedef struct { const char *ssid; uint8_t bssid[6]; int ch, rssi, wpa2, n, tkip; } sim_ap_t;
static sim_ap_t APS[] = {
    { "HavenNet", { 0x10, 0x20, 0x30, 0x40, 0x50, 0x01 }, 6, -48, 1, 1, 0 },
    { "OpenCafe", { 0x10, 0x20, 0x30, 0x40, 0x50, 0x02 }, 1, -70, 0, 0, 0 },
    { "Haven5G",  { 0x10, 0x20, 0x30, 0x40, 0x50, 0x03 }, 36, -62, 1, 1, 0 },
    { "OldTkip",  { 0x10, 0x20, 0x30, 0x40, 0x50, 0x04 }, 11, -75, 1, 0, 1 },
};
#define NAPS 4
static uint32_t ap_beacon(const sim_ap_t *a, uint8_t *f, int probe_resp, const uint8_t *to)
{
    memset(f, 0, 36);
    f[0] = probe_resp ? 0x50 : 0x80;
    if (probe_resp) memcpy(f + 4, to, 6); else memset(f + 4, 0xff, 6);
    memcpy(f + 10, a->bssid, 6); memcpy(f + 16, a->bssid, 6);
    f[32] = 100; f[34] = (uint8_t)(0x21 | (a->wpa2 ? 0x10 : 0)); f[35] = 4;
    uint32_t o = 36, sl = (uint32_t)strlen(a->ssid);
    f[o++] = 0; f[o++] = (uint8_t)sl; memcpy(f + o, a->ssid, sl); o += sl;
    if (a->ch <= 14) { static const uint8_t r[] = { 1, 8, 0x82, 0x84, 0x8b, 0x96, 0x0c, 0x12, 0x18, 0x24, 50, 4, 0x30, 0x48, 0x60, 0x6c }; memcpy(f + o, r, sizeof r); o += sizeof r; }
    else { static const uint8_t r[] = { 1, 8, 0x8c, 0x12, 0x98, 0x24, 0xb0, 0x48, 0x60, 0x6c }; memcpy(f + o, r, sizeof r); o += sizeof r; }
    f[o++] = 3; f[o++] = 1; f[o++] = (uint8_t)a->ch;
    if (a->wpa2) { uint8_t rsn[] = { 48, 20, 1, 0, 0x00, 0x0f, 0xac, 4, 1, 0, 0x00, 0x0f, 0xac, 4, 1, 0, 0x00, 0x0f, 0xac, 2, 0x0c, 0 }; if (a->tkip) rsn[7] = 2; if (a->tkip == 2) rsn[13] = 2; memcpy(f + o, rsn, sizeof rsn); o += sizeof rsn; }
    if (a->n) {
        f[o] = 45; f[o + 1] = 26; memset(f + o + 2, 0, 26); f[o + 2] = 0x2d; f[o + 3] = 0x01; f[o + 4] = 0x17; f[o + 5] = 0xff; f[o + 6] = 0xff; o += 28;
        static const uint8_t w[] = { 221, 24, 0x00, 0x50, 0xf2, 2, 1, 1, 0, 0, 3, 0xa4, 0, 0, 0x27, 0xa4, 0, 0, 0x42, 0x43, 0x5e, 0, 0x62, 0x32, 0x2f, 0 };
        memcpy(f + o, w, sizeof w); o += sizeof w;
    }
    return o;
}
static void air_scan(int passive_ok)
{
    static uint8_t f[512]; (void)passive_ok;
    for (int i = 0; i < NAPS; i++) for (int k = 0; k < 2; k++) mgmt_up(f, ap_beacon(&APS[i], f, k && APS[i].ch < 12, STA), APS[i].rssi, APS[i].ch);
}
static struct {
    int state;                 /* 0 none, 1 authed, 2 assoc, 3 m1 sent, 4 m3 sent, 5 keys in */
    uint8_t sta[6], pmk[32], anonce[32], snonce[32], ptk[48], cur_tk[16], gtk[32], gtk_id;
    uint64_t replay;
    int m1_sent, m2_bad_mic, m4_ok, group_ok, data_in, data_bad, deauths, probes, wrong_tk, key_before_m4, ht_ie, wmm_ie, tkip;
    int rsn_ie_ok, unprot_data_after_keys, no_auth, refuse, rekeying; const sim_ap_t *a;
} ap;
static int sim_wrong_pmk, sim_ap_gone;
static void ap_ptk(void) { make_ptk(ap.pmk, ap.a->bssid, ap.sta, ap.anonce, ap.snonce, ap.ptk); }
/* from the router; `prot` 1 pairwise, 2 group: only readable when the chip holds that key */
static void ap_send(const uint8_t *da, const uint8_t *sa, const uint8_t *llc_body, uint32_t n, int prot)
{
    static uint8_t f[2400];
    memset(f, 0, 24);
    f[0] = 0x08; f[1] = (uint8_t)(0x02 | (prot ? 0x40 : 0));
    memcpy(f + 4, da, 6); memcpy(f + 10, ap.a->bssid, 6); memcpy(f + 16, sa, 6);
    memcpy(f + 24, llc_body, n);
    int key = !prot || (prot == 1 ? fw_have_tk && !memcmp(fw_tk, ap.cur_tk, 16) : fw_have_gtk && fw_gtk_id == ap.gtk_id && !memcmp(fw_gtk, ap.gtk, 16));
    rx_up(f, 24 + n, prot, key);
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
    ap_send(ap.sta, ap.a->bssid, b, 8 + len, tk ? 1 : 0);
}
static void ap_m1(void)
{
    for (int i = 0; i < 32; i++) ap.anonce[i] = (uint8_t)(0xa0 + i + ap.rekeying);
    ap_eapol(0x008a, ap.anonce, 0, 0, 0, ap.rekeying ? ap.ptk : 0);
    ap.m1_sent++; ap.state = 3;
}
static void ap_m3(void)
{
    static const uint8_t rsn[] = { 48, 20, 1, 0, 0x00, 0x0f, 0xac, 4, 1, 0, 0x00, 0x0f, 0xac, 4, 1, 0, 0x00, 0x0f, 0xac, 2, 0x0c, 0 };
    uint8_t kd[64], w[72]; uint32_t gl = ap.tkip ? 32 : 16;
    memset(kd, 0, sizeof kd);
    memcpy(kd, rsn, 22);
    uint8_t *g = kd + 22;
    g[0] = 0xdd; g[1] = (uint8_t)(6 + gl); g[2] = 0x00; g[3] = 0x0f; g[4] = 0xac; g[5] = 1; g[6] = ap.gtk_id; g[7] = 0;
    memcpy(g + 8, ap.gtk, gl);
    kd[30 + gl] = 0xdd;                      /* padding */
    aes_wrap(ap.ptk + 16, kd, ap.tkip ? 8 : 6, w);
    ap_eapol(0x13ca, ap.anonce, w, ap.tkip ? 72 : 56, ap.ptk, ap.rekeying ? ap.ptk : 0);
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

static void ap_rx_eapol(const uint8_t *e, uint32_t n)
{
    uint16_t info = (uint16_t)(e[5] << 8 | e[6]);
    uint32_t len = 4u + (uint32_t)(e[2] << 8 | e[3]);
    if (len > n || len < 99 || len > 300) { BAD("EAPOL length"); return; }
    static uint8_t c[300]; memcpy(c, e, len);
    uint8_t mic[16], h[20]; memcpy(mic, c + 81, 16); memset(c + 81, 0, 16);
    if ((info & 0x0008) && !(info & 0x0200) && ap.state == 3) {      /* message 2 */
        memcpy(ap.snonce, e + 17, 32);
        ap_ptk();
        hmac_sha1(ap.ptk, 16, c, len, h);
        if (memcmp(h, mic, 16)) { ap.m2_bad_mic++; ap_m1(); return; }      /* a router just tries again */
        uint8_t rsn[] = { 48, 20, 1, 0, 0x00, 0x0f, 0xac, 4, 1, 0, 0x00, 0x0f, 0xac, 4, 1, 0, 0x00, 0x0f, 0xac, 2 };
        if (ap.tkip) rsn[7] = 2;
        ap.rsn_ie_ok = (e[97] << 8 | e[98]) == 22 && !memcmp(e + 99, rsn, 20);
        ap_m3();
    } else if ((info & 0x0008) && (info & 0x0200) && ap.state == 4) { /* message 4 */
        hmac_sha1(ap.ptk, 16, c, len, h);
        if (!memcmp(h, mic, 16)) { ap.m4_ok++; ap.state = 5; if (fw_have_tk && !memcmp(fw_tk, ap.ptk + 32, 16)) ap.key_before_m4++; memcpy(ap.cur_tk, ap.ptk + 32, 16); }
    } else if (!(info & 0x0008) && ap.state == 5) {                     /* group 2/2 */
        hmac_sha1(ap.ptk, 16, c, len, h);
        if (!memcmp(h, mic, 16)) ap.group_ok++;
    }
}
static int sim_echo_plain;
static uint32_t sim_tx_bytes;
static void air_tx_data(const uint8_t *f, uint32_t len, int enc)
{
    if (sim_ap_gone || !ap.a || (f[1] & 3) != 1 || memcmp(f + 4, ap.a->bssid, 6)) return;
    if (enc && memcmp(fw_tk, ap.cur_tk, 16)) { ap.wrong_tk++; return; }
    if (!enc && ap.state == 5 && ap.a->wpa2) ap.unprot_data_after_keys++;
    const uint8_t *l = f + 24;
    if (len < 32 || l[0] != 0xaa) { BAD("a data frame without LLC"); return; }
    if (l[6] == 0x88 && l[7] == 0x8e) { ap_rx_eapol(l + 8, len - 32); return; }
    if (ap.a->wpa2 && !fw_auth) ap.no_auth++;
    ap.data_in++; sim_tx_bytes += len;
    /* the echo service: "DHCP?" comes back as "DHCP!" */
    static uint8_t r[1700];
    uint32_t n = len - 24;
    memcpy(r, l, n);
    for (uint32_t i = 8; i + 5 <= n; i++) if (!memcmp(r + i, "DHCP?", 5)) { r[i + 4] = '!'; ap_send(ap.sta, ap.a->bssid, r, n, ap.a->wpa2 && !sim_echo_plain); break; }
}
static const uint8_t *find_ie(const uint8_t *p, uint32_t n, uint8_t id) { for (uint32_t o = 0; o + 2 <= n && o + 2 + p[o + 1] <= n; o += 2u + p[o + 1]) if (p[o] == id) return p + o; return 0; }
static void air_tx_mgmt(const uint8_t *f, uint32_t len)
{
    uint8_t st = f[0] >> 4, r[512];
    if (memcmp(f + 10, STA, 6)) BAD("a management frame from another address");
    if (sim_ap_gone) return;
    const sim_ap_t *a = 0;
    for (int i = 0; i < NAPS; i++) if (!memcmp(f + 4, APS[i].bssid, 6)) a = &APS[i];
    if (!a || fw_chan_mhz != (uint32_t)(a->ch < 14 ? 2407 : 5000) + 5u * (uint32_t)a->ch) return;
    if (st == 4) { ap.probes++; mgmt_up(r, ap_beacon(a, r, 1, f + 10), a->rssi, a->ch); return; }
    memset(r, 0, sizeof r); memcpy(r + 4, f + 10, 6); memcpy(r + 10, a->bssid, 6); memcpy(r + 16, a->bssid, 6);
    if (st == 11) {
        if (len != 30 || f[26] != 1) BAD("authentication frame");
        memcpy(ap.sta, f + 10, 6); ap.a = a; ap.state = 1; ap.rekeying = 0; ap.tkip = a->tkip; ap.gtk_id = 1;
        for (int i = 0; i < 32; i++) ap.gtk[i] = (uint8_t)(0x40 + i);
        r[0] = 0xb0; r[26] = 2; r[28] = (uint8_t)(ap.refuse == 1 ? 17 : 0);
        mgmt_up(r, 30, a->rssi, a->ch);
    } else if (st == 0 && ap.state >= 1) {
        const uint8_t *q = f + 28; uint32_t n = len - 28;
        const uint8_t *ss = find_ie(q, n, 0), *rs = find_ie(q, n, 48);
        ap.ht_ie = find_ie(q, n, 45) != 0; ap.wmm_ie = find_ie(q, n, 221) != 0;
        if (!ss || ss[1] != strlen(a->ssid) || memcmp(ss + 2, a->ssid, ss[1]) || !find_ie(q, n, 1) || !!rs != !!a->wpa2) BAD("association request");
        r[0] = 0x10; r[24] = 0x11; r[26] = (uint8_t)(ap.refuse == 2 ? 17 : 0); r[28] = 1; r[29] = 0xc0;
        ap.state = 2;
        mgmt_up(r, 36, a->rssi, a->ch);
        if (!a->wpa2 || ap.refuse) return;
        if (sim_wrong_pmk) memset(ap.pmk, 0x77, 32); else wpa_pmk("havenpass", (const uint8_t *)a->ssid, (uint32_t)strlen(a->ssid), ap.pmk);
        ap_m1();
    } else if (st == 12) { ap.deauths++; ap.state = 0; }
}
static void ap_deauth(int reason)
{
    uint8_t r[26] = { 0xc0 }; memcpy(r + 4, STA, 6); memcpy(r + 10, ap.a->bssid, 6); memcpy(r + 16, ap.a->bssid, 6); r[24] = (uint8_t)reason;
    mgmt_up(r, 26, -50, ap.a->ch); ap.state = 0;
}
static void sim_tick(void) { }
int dhcp_request(void)
{
    sim_dhcp_tries++;
    uint8_t e[64];
    memcpy(e, ap.a->bssid, 6); memcpy(e + 6, g_mac, 6); e[12] = 0x08; e[13] = 0x00;
    memset(e + 14, 0, 50); memcpy(e + 20, "DHCP?", 5);
    if (sim_nd_ops->send(0, e, 64) < 0) return 0;
    for (int i = 0; i < 200; i++) {
        uint8_t r[1600];
        uint16_t got = sim_nd_ops->recv(0, r, sizeof r);
        if (got == 64 && !memcmp(r, g_mac, 6) && !memcmp(r + 6, ap.a->bssid, 6) && r[12] == 0x08 && !memcmp(r + 20, "DHCP!", 5)) {
            sim_dhcp_ok++; net_set_ip(0x3201a8c0u, 0x00ffffff, 0x0101a8c0u);
            return 1;
        }
        sleep_ms(5);
    }
    return 0;
}

/* ══ the checks ═══════════════════════════════════════════════════════ */
static char out[32768];
static void line(const char *s) { if (strlen(out) + strlen(s) + 2 < sizeof out) { strcat(out, s); strcat(out, "\n"); } }
static int total, fails;
static void ok(const char *what, int cond)
{
    total++;
    if (cond) printf("    ok   %s\n", what);
    else { fails++; printf("    FAIL %s\n--- output ---\n%s--- klog ---\n%s--- card: %d complaints, first: %s\n", what, out, klogbuf, sim_bad, sim_why); }
}
/* everything the pretend card had to say about what the driver did */
static void clean(const char *what) { char b[200]; snprintf(b, sizeof b, "%s: the card had no complaints", what); ok(b, sim_bad == 0); sim_bad = 0; sim_why[0] = 0; }
static uint8_t *load(const char *path, uint32_t *n)
{
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)sz); if (fread(b, 1, (size_t)sz, f) != (size_t)sz) { fclose(f); free(b); return 0; }
    fclose(f); *n = (uint32_t)sz; return b;
}
static void fresh(void) { out[0] = klogbuf[0] = 0; sim_bad = 0; sim_why[0] = 0; }
/* the PC was turned off and on */
static void power_cycle(void)
{
    fresh();
    memset(R, 0, sizeof R); memset(TM, 0, 0x1000000);
    sim_gone = 0; sim_asleep = 1; sim_mode = 0; sim_resets = sim_warm = sim_ce_rst = sim_bmi_n = sim_exec = 0; sim_start_addr = 0; sim_pll_ok = 0;
    sim_ap_gone = sim_wrong_pmk = sim_silent = sim_mute_scan = sim_start_status = sim_never_ready = sim_diag_broken = sim_echo_plain = sim_hold_tx = 0;
    sim_mgmt_ack = 1; sim_tx_status = 0; sim_rx_att = 0; held_n = 0; sim_info_fail = 0;
    memset(&ap, 0, sizeof ap); fw_scans = fw_tx_n = fw_tx_nokey = fw_tx_wrong_tid = fw_rx_none = 0;
    if (g_connected) forget_link();
    g_up = g_dead = 0; g_nbss = 0; g_jb = 0; g_lost = 0; sim_ip = 0;
}
static const char *has(const char *s) { return strstr(out, s); }
/* the calibration table for `sub`, found by searching the file, not by the driver's parser */
static const uint8_t *board_for(uint32_t sub)
{
    char w[100]; int n = snprintf(w, sizeof w, "subsystem-vendor=%04x,subsystem-device=%04x", sub & 0xffff, sub >> 16);
    for (uint32_t i = 0; i + (uint32_t)n < qca_test_bd2_size; i++) if (!memcmp(qca_test_bd2 + i, w, (size_t)n))
        for (uint32_t k = i; k + 8 < qca_test_bd2_size; k++) if (le32(qca_test_bd2 + k) == 1 && le32(qca_test_bd2 + k + 4) == 8124) return qca_test_bd2 + k + 8;
    return 0;
}
static int echo_n(int n, uint32_t size)     /* n frames of `size` through the router and back; how many came back whole */
{
    int good = 0; static uint8_t e[1514], r[1600];
    for (int i = 0; i < n; i++) {
        memcpy(e, ap.a->bssid, 6); memcpy(e + 6, g_mac, 6); e[12] = 8; e[13] = 0;
        for (uint32_t k = 14; k < size; k++) e[k] = (uint8_t)(k * 7 + (uint32_t)i);
        memcpy(e + 20, "DHCP?", 5);
        if (sim_nd_ops->send(0, e, (uint16_t)size) < 0) continue;
        e[24] = '!'; memcpy(e, g_mac, 6); memcpy(e + 6, ap.a->bssid, 6);
        for (int t = 0; t < 5; t++) { uint16_t g = sim_nd_ops->recv(0, r, sizeof r); if (g == size && !memcmp(r, e, size)) { good++; break; } sleep_ms(1); }
    }
    return good;
}
static int service_for(uint32_t ms, uint16_t *why) { for (uint32_t t = 0; t < ms; t += 1000) { sleep_ms(1000); if (qca_service(why)) return 1; } return 0; }
static int join(const char *n, const char *p) { out[0] = 0; return qca_join(n, p, line); }

static uint32_t rnd(uint32_t *x) { *x = *x * 1664525u + 1013904223u; return *x >> 8; }

int main(void)
{
    setvbuf(stdout, 0, _IOLBF, 0);
    TM = calloc(1, 0x1000000 + 4096); for (int i = 0; i < 3; i++) oq[i] = calloc(OQ, sizeof *oq[i]);
    qca_test_fw = load("firmware/qualcomm/qca9377_firmware-6.bin", &qca_test_fw_size);
    qca_test_bd2 = load("firmware/qualcomm/qca9377_board-2.bin", &qca_test_bd2_size);
    qca_test_bd = load("firmware/qualcomm/qca9377_board.bin", &qca_test_bd_size);
    if (!TM || !qca_test_fw || !qca_test_bd2 || !qca_test_bd) { printf("run from the top of the tree\n"); return 1; }
    uint16_t why = 0; int r; uint32_t n;

    printf("  starting chip 1.1\n");
    power_cycle(); qca_test_sub = 0x0901u << 16 | 0x17aa;
    r = qca_start(line);
    ok("the card starts", r == 0 && qca_running() && has("Ready: MAC 02:9C:77:11:22:33"));
    clean("start");
    ok("one cold reset, two warm ones, copy engines reset", sim_resets == 1 && sim_warm == 2 && sim_ce_rst == 1);
    ok("the setup program arrived byte for byte and ran once", sim_exec == 1 && sim_otp_len >= (fw_part(4, &n), n) && !memcmp(sim_otp, fw_part(4, &n), n));
    ok("every part of the firmware is where it belongs, by the memory window", fw_wrong() == 0 && strstr(klogbuf, "memory window") && !sim_lz_len);
    ok("the calibration table is this maker's own", board_for(qca_test_sub) && !memcmp(TM + BOARD_AT, board_for(qca_test_sub), 8124) && memcmp(TM + BOARD_AT, qca_test_bd, 8124));
    ok("the pipe and service tables are Linux's", !memcmp(TM + PIPE_AT, PIPES, sizeof PIPES) && !memcmp(TM + SVC_AT, SVC_MAP, sizeof SVC_MAP) && t32(PCIE_ST + 0x20) == 2);
    ok("the early settings", (t32(HI(HI_EARLY)) & 0x6d8a0009) == 0x6d8a0009 && t32(HI(HI_APP_HOST)) == 2 && t32(HI(HI_UART_PWR)) == 0x42 && (t32(HI(HI_OPTION)) & 0x2208) == 0x2208);
    ok("the fast clock was set up", sim_pll_ok && t32(0x404020) == 1 && t32(0x404024) == 176000000);
    ok("the firmware got its memory (3 chunks)", fw_chunk_bytes == 34 * 700 + 5 * 1024 + 3 * 4096 && g_nchunk == 3);
    ok("38 channels, world rules, resting, WMM set", fw_nchan == 38 && fw_regd >= 0x60 && fw_ps == 1 && fw_wmm_set && fw_vdev == 1 && fw_vdev_n == 2);
    ok("starting it again does nothing", qca_start(line) == 0 && sim_resets == 1);

    printf("  scan\n");
    out[0] = 0; r = qca_scan(line);
    ok("the scan ends and finds four networks", r == 0 && qca_scan_count() == 4 && has("Found 4 networks"));
    { char nm[33]; int rs, lk, jn; qca_scan_entry(0, nm, &rs, &lk, &jn); ok("the strongest first, with its signal", !strcmp(nm, "HavenNet") && rs == -48 && lk && jn);
      qca_scan_entry(2, nm, &rs, &lk, &jn); ok("the open one is open", !strcmp(nm, "OpenCafe") && !lk && jn); }
    ok("5 GHz is there too, and names lead to their security", has("Haven5G") && has("ch 36 ") && qca_net_security("OpenCafe", line) == SEC_OPEN && qca_net_security("HavenNet", line) == SEC_WPA2);
    clean("scan");

    printf("  WPA2, 802.11n, 2.4 GHz\n");
    r = join("HavenNet", "havenpass");
    ok("joined, with an address", r == 0 && qca_connected() && has("Connected to HavenNet with WPA2") && has("Address 192.168.1.50") && sim_active == 3);
    clean("join");
    ok("both checks of the handshake passed, once", ap.m4_ok == 1 && ap.m2_bad_mic == 0 && ap.rsn_ie_ok);
    ok("message 4 left before the key went in", ap.key_before_m4 == 0 && ap.wrong_tk == 0 && fw_tx_nokey == 0);
    ok("the chip has the router's keys", fw_have_tk && !memcmp(fw_tk, ap.ptk + 32, 16) && fw_have_gtk && !memcmp(fw_gtk, ap.gtk, 16) && fw_gtk_id == 1);
    ok("802.11n: offered, told to the chip, channel mode", ap.ht_ie && ap.wmm_ie && fw_ht_peer && fw_qos && (fw_chan_flags & 0x3f) == 5 && fw_chan_mhz == 2437);
    ok("authorised before data", fw_auth == 1 && ap.no_auth == 0 && fw_up_ && fw_ps == 0);
    ok("200 small frames there and back", echo_n(200, 64) == 200);
    ok("400 full-size frames there and back", echo_n(400, 1514) == 400);
    ok("every length from 60 to 160", ({ int g = 0; for (uint32_t k = 60; k < 160; k++) g += echo_n(1, k); g == 100; }));
    ok("nothing left unencrypted, right queue", ap.unprot_data_after_keys == 0 && fw_tx_wrong_tid == 0 && fw_rx_none == 0);
    ok("more frames than receive buffers: the ring is refilled", ({ int g = echo_n(1500, 90); g == 1500; }) && g_rx_lost == 0);
    clean("traffic");
    { uint8_t b[60]; memset(b, 0, 60); memcpy(b, "\xaa\xaa\x03\0\0\0\x08\0", 8); uint8_t bc[6]; memset(bc, 255, 6); uint8_t rb[1600];
      while (nic_recv(0, rb, 1600)) ;
      ap_send(bc, ap.a->bssid, b, 60, 2); ok("a broadcast under the group key arrives", nic_recv(0, rb, 1600) == 66 && rb[0] == 255);
      uint32_t p0 = g_rx_plain; ap_send(STA, ap.a->bssid, b, 60, 0); ok("an unencrypted frame is not believed", nic_recv(0, rb, 1600) == 0 && g_rx_plain == p0 + 1);
      memcpy(ap.cur_tk, "0123456789abcdef", 16); ap_send(STA, ap.a->bssid, b, 60, 1); ok("a frame under another key is not believed", nic_recv(0, rb, 1600) == 0 && g_rx_nokey >= 1);
      memcpy(ap.cur_tk, ap.ptk + 32, 16);
      sim_rx_att = 0x20000000; ap_send(STA, ap.a->bssid, b, 60, 1); ok("nor one with a bad check sum", nic_recv(0, rb, 1600) == 0 && g_rx_decrypt >= 1); sim_rx_att = 0; }
    out[0] = 0; ok("wifi status", qca_status(line) == 0 && has("channel 6") && has("802.11n") && qca_signal() < -30 && !strcmp(qca_ssid(), "HavenNet"));

    printf("  new keys from the router\n");
    ap_group_rekey(); qca_service(&why);
    ok("a new group key", ap.group_ok == 1 && fw_gtk_id == ap.gtk_id && !memcmp(fw_gtk, ap.gtk, 16) && g_rekey_group == 1);
    { uint8_t old[16]; memcpy(old, fw_tk, 16); ap.rekeying = 1; ap_m1(); for (int i = 0; i < 5; i++) { qca_service(&why); sleep_ms(10); }
      ok("a new pairwise key", ap.m4_ok == 2 && g_rekey_ptk == 1 && memcmp(old, fw_tk, 16) && !memcmp(fw_tk, ap.ptk + 32, 16)); }
    ok("traffic goes on under it", echo_n(50, 500) == 50 && ap.wrong_tk == 0 && ap.unprot_data_after_keys == 0);
    { uint64_t rp = ap.replay; ap.replay = 0; int b0 = (int)g_rekey_bad; ap_group_rekey(); qca_service(&why); ok("a replayed key message is refused", (int)g_rekey_bad == b0 + 1 && ap.group_ok == 1); ap.replay = rp; }
    clean("rekeying");

    printf("  a full send queue\n");
    sim_hold_tx = 1; { int g = 0, b = 0; uint8_t e[64] = { 0 }; for (int i = 0; i < 200; i++) if (nic_send(0, e, 64) == 0) g++; else b++; ok("128 wait, the rest are refused", g == 128 && b == 72); }
    sim_hold_tx = 0; for (uint32_t i = 0; i < held_n; i++) tx_compl(held[i]); poll();
    ok("and it runs again once they are done", g_tx_pend == 0 && echo_n(50, 300) == 50);
    clean("full queue");

    printf("  leaving and losing the network\n");
    out[0] = 0; ok("wifi disconnect says goodbye", qca_disconnect(line) == 0 && ap.deauths == 1 && !qca_connected() && !fw_peer && !fw_started && fw_ps == 1 && sim_active == -1);
    ok("the keys are gone from memory", ({ int z = 1; for (int i = 0; i < 48; i++) z &= !g_ptk[i]; for (int i = 0; i < 32; i++) z &= !g_pmk[i] && !g_gtk[i]; z; }));
    r = join("HavenNet", "havenpass"); ok("joined again", r == 0);
    ap_deauth(6); ok("the router throws us out: noticed, with its reason", service_for(3000, &why) && why == 6 && !qca_connected() && !fw_peer && !fw_started);
    clean("deauth");
    r = join("HavenNet", "havenpass");
    { int p0 = ap.probes; ok("a quiet but living router is asked, and kept", r == 0 && !service_for(60000, &why) && ap.probes - p0 >= 5 && qca_connected()); }
    sim_ap_gone = 1; sim_mgmt_ack = 0; ok("a router that is gone is noticed", service_for(30000, &why) && why == 0xffff && !qca_connected());
    sim_ap_gone = 0; sim_mgmt_ack = 1; clean("silence");
    r = join("HavenNet", "havenpass");
    ev(0x6001); memcpy(evt(47, 8), ap.a->bssid, 6); ev_go();
    ok("the chip gives up on the router", r == 0 && service_for(3000, &why) && why == 0xfffe);

    printf("  other networks\n");
    r = join("Haven5G", "havenpass"); ok("5 GHz, 802.11n", r == 0 && fw_chan_mhz == 5180 && (fw_chan_flags & 0x3f) == 4 && echo_n(50, 1000) == 50 && !(fw_assoc_caps & ~0x2du)); clean("5 GHz");
    r = join("OpenCafe", 0); ok("open, without 802.11n or WMM (and the old one left first)", r == 0 && !strcmp(qca_ssid(), "OpenCafe") && !fw_ht_peer && !fw_qos && !fw_have_tk && echo_n(50, 1000) == 50 && fw_tx_wrong_tid == 0); clean("open");
    r = join("OldTkip", "havenpass"); ok("WPA2 with a TKIP group key", r == 0 && fw_gtk_cipher == 2 && !memcmp(fw_gtk, ap.gtk, 16) && !memcmp(fw_gtk + 16, ap.gtk + 24, 8) && !memcmp(fw_gtk + 24, ap.gtk + 16, 8) && echo_n(20, 200) == 20); clean("TKIP group");
    qca_disconnect(line);
    APS[3].tkip = 2; qca_scan(line); r = join("OldTkip", "havenpass"); ok("TKIP only: said, not tried", r < 0 && has("TKIP only")); APS[3].tkip = 1; qca_scan(line);
    { uint8_t pmk[32], got[32]; wpa_pmk("havenpass", (const uint8_t *)"HavenNet", 8, pmk); ok("a saved key joins without the password", qca_join_pmk("HavenNet", pmk, line) == 0 && qca_current_pmk(got) && !memcmp(got, pmk, 32)); qca_disconnect(line); }

    printf("  what goes wrong for people\n");
    r = join("HavenNet", "wrongpass"); ok("a wrong password is named", r < 0 && has("password") && !qca_connected() && !fw_peer && !fw_started && ap.m2_bad_mic > 0); clean("wrong password");
    r = join("HavenNet", "short"); ok("a short password", r < 0 && has("8 to 63"));
    r = join("Nowhere", "havenpass"); ok("a network that is not there", r < 0 && has("not in the scan"));
    ap.refuse = 1; r = join("HavenNet", "havenpass"); ok("a refusal at the first step", r < 0 && has("refused authentication: status 17"));
    ap.refuse = 2; r = join("HavenNet", "havenpass"); ok("a refusal at the second", r < 0 && has("refused the association: status 17")); ap.refuse = 0;
    sim_ap_gone = 1; r = join("HavenNet", "havenpass"); ok("a router out of reach", r < 0 && has("No answer to authentication")); sim_ap_gone = 0;
    sim_start_status = 3; r = join("HavenNet", "havenpass"); ok("a channel the chip refuses", r < 0 && has("refused channel 6")); sim_start_status = 0;
    clean("failures");
    r = join("HavenNet", "havenpass"); ok("and after all that it still joins", r == 0 && echo_n(20, 100) == 20);
    sim_mute_scan = 1; out[0] = 0; r = qca_scan(line); ok("a scan that never ends is stopped", r == 0 && qca_scan_count() == 4); sim_mute_scan = 0;

    printf("  the firmware crashes\n");
    r = join("HavenNet", "havenpass");
    t32w(HI(HI_FAILURE), 0x414000); for (uint32_t i = 0; i < 60; i++) t32w(0x414000 + 4 * i, 0xc0de0000 + i);
    klogbuf[0] = 0; REG(R_FW_IND) = 1; sim_mode = 0;
    ok("noticed, with its crash record in the log", service_for(3000, &why) && why == 0xfffc && !qca_connected() && !qca_running() && strstr(klogbuf, "C0DE0001"));
    sim_mode = 1; n = sim_resets; r = join("HavenNet", "havenpass"); ok("the next join starts it afresh", r == 0 && sim_resets == n + 1 && echo_n(20, 100) == 20); clean("after a crash");
    sim_gone = 1; ok("the card disappears from the bus", service_for(3000, &why) && why == 0xfffc && !qca_running());
    out[0] = 0; ok("starting it then fails in words, and soon", ({ uint32_t t = sim_ms; qca_start(line) < 0 && sim_ms - t < 10000 && has("Shut the PC down"); }));

    printf("  other cards of the same kind\n");
    power_cycle(); sim_hw11 = 0; qca_test_sub = 0x12341234; r = qca_start(line);
    ok("chip 1.0: the slow way, no fast clock, the general calibration", r == 0 && sim_pll_ok == 0 && sim_lz_len >= (fw_part(3, &n), n) && !memcmp(sim_lz, fw_part(3, &n), n) && !memcmp(TM + BOARD_AT, qca_test_bd, 8124)); clean("chip 1.0");
    r = join("HavenNet", "havenpass"); ok("it joins too", r == 0 && echo_n(20, 1000) == 20);
    power_cycle(); sim_hw11 = 1; sim_diag_broken = 1; r = qca_start(line);
    ok("chip 1.1 when the window fails: the slow way instead", r == 0 && strstr(klogbuf, "using the slow one") && sim_lz_len >= (fw_part(3, &n), n));
    for (sim_mgmt_path = 1; sim_mgmt_path <= 2; sim_mgmt_path++) {
        power_cycle(); r = join("HavenNet", "havenpass"); ok(sim_mgmt_path == 1 ? "management frames by the data path" : "management frames the old way", r == 0 && echo_n(50, 700) == 50 && !service_for(20000, &why)); clean("that path");
    }
    sim_mgmt_path = 0; sim_reorder = 0; power_cycle(); r = join("HavenNet", "havenpass"); ok("a chip that leaves the order to us", r == 0 && echo_n(1200, 700) == 1200); clean("that order"); sim_reorder = 1;

    printf("  nonsense from the card\n");
    power_cycle(); r = join("HavenNet", "havenpass");
    { uint32_t x = 1; int lost = 0;
      #define RND() rnd(&x)
      static const uint32_t EV[] = { 1, 2, 0x1d001, 0x3001, 0x5001, 0x5002, 0x5006, 0x6001, 0x7001, 0x7006, 0x9001 };
      static const uint8_t HT[] = { 0, 1, 3, 4, 7, 0xa, 0xb, 0xe, 0x12 };
      static const uint16_t TG[] = { 16, 17, 18, 19, 32, 33, 35, 36, 40, 41, 44, 47, 54, 230, 423 };
      for (int i = 0; i < 150000; i++) {
          uint32_t len = RND() % 400, kind = i % 4; uint8_t *m = malloc(len + 8), *p = m + 8;
          for (uint32_t k = 0; k < len; k++) p[k] = RND() & 3 ? (uint8_t)RND() : 0;
          m[0] = (uint8_t)(kind == 3 ? RND() : kind == 0 ? E_HTT : E_WMI); m[1] = (uint8_t)(RND() & 3); put16(m + 2, (uint16_t)(RND() % 9 ? len : RND())); m[4] = (uint8_t)RND(); m[5] = m[6] = m[7] = 0;
          if (kind == 0 && len) p[0] = HT[RND() % sizeof HT];
          if (kind == 0 && len >= 16 && p[0] == 0x12) { put16(p + 6, 1); put32(p + 8, g_rxb_pa + RXB_SZ * (RND() % (RXB_N + 1)) + (RND() % 50 ? 0 : RND())); }
          if (kind == 1 && len >= 12) { put32(p, EV[RND() % 11]); for (uint32_t o = 4; o + 4 <= len; ) { uint32_t l = RND() % 120 & ~3u; if (RND() % 20 == 0) l = RND(); put16(p + o, (uint16_t)l); put16(p + o + 2, TG[RND() % 15]); o += 4 + l; } }
          if (kind == 2 && len >= 100) {      /* a beacon with odd contents */
              put32(p, 0x7001); put16(p + 4, 40); put16(p + 6, 44); put32(p + 8, RND() % 15); put32(p + 24, len - 52); put16(p + 48, (uint16_t)((len - 52) & ~3u)); put16(p + 50, 17);
              p[52] = RND() & 1 ? 0x80 : (uint8_t)(RND() & 0xf0); static const uint8_t I[] = { 0, 1, 3, 45, 48, 50, 61, 221 };
              for (uint32_t o = 88; o + 2 < len; ) { uint32_t l = RND() % 40; p[o] = I[RND() % 8]; p[o + 1] = (uint8_t)l; if (p[o] == 48 && l > 8 && o + 12 < len) memcpy(p + o + 2, "\1\0\0\x0f\xac\4\1\0", 8); o += 2 + l; }
              if (RND() & 1) memcpy(p + 52 + 16, ap.a->bssid, 6);
          }
          g_scanning = RND() & 1; g_credits = 0;
          htc_rx(m, RND() % 5 ? len + 8 : RND() % (len + 9)); free(m);
          uint8_t rb[1600]; if (i % 16 == 0) { while (nic_recv(0, rb, sizeof rb)) lost++; g_eapol = 0; }
          if (g_nbss > MAX_BSS || g_nmem > 16 || g_wqh >= WQ_N) { ok("150000 odd messages", 0); break; }
      }
      ok("150000 odd messages do no harm", r == 0); }
    ok("no line of the log is longer than the log keeps", klog_long == 0);

    printf("  starts that fail\n");
    power_cycle(); sim_never_ready = 1; r = qca_start(line); ok("a card that never comes up", r < 0 && has("did not come up") && has("save dmesg"));
    power_cycle(); sim_info_fail = 1; r = qca_start(line); ok("another chip", r < 0 && has("not a QCA9377 this driver knows"));
    power_cycle(); { uint32_t s = qca_test_fw_size; qca_test_fw_size = 5000; r = qca_start(line); ok("damaged firmware", r < 0 && has("damaged")); qca_test_fw_size = s; }
    power_cycle(); r = qca_start(line); ok("and then a good start", r == 0);
    ok("the memory it takes is kept, not taken again at every start", sim_allocs == 5);
    printf("%d/%d passed\n", total - fails, total);
    return fails != 0;
}

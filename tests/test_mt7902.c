/* tests/test_mt7902.c -- v0.9.15.5: drivers/mt7902.c against a pretend
 * MT7902. QEMU has no such card, so this is the only place the step-1
 * logic runs before the HP: the ownership handshake on LPCTL, the L1
 * remap window (0xfe24c picks which 64 KB of the chip shows at 0x40000),
 * the chip id read through it, and the Wi-Fi subsystem reset. Plus the
 * ways the real thing can go wrong: no card, a card that answers all
 * ones, a card that never hands itself over, a reset that never ends. */
#include "../third_party/bearssl/inc/bearssl_block.h"
#include "../include/netdev.h"
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>
#define MT7902_TEST 1
/* 32-bit, like the kernel: the card's DMA addresses are 32-bit and the
   driver hands it pointers (identity-mapped below 4 GB). The Makefile
   builds this with -m32. */
typedef char mt7902_test_needs_m32[sizeof(void *) == 4 ? 1 : -1];
#include "../include/pci.h"

/* ── the pretend chip ── */
static uint32_t sim_reg[0x100000 / 4];      /* everything not modelled: a plain store */
static void sim_txq(uint32_t q, uint32_t cpu);
static uint32_t sim_misc;
static int  sim_present = 1, sim_dead, sim_stuck_fw, sim_reset_hangs;
static uint32_t sim_lpctl_sync, sim_remap, sim_wfsys = 0x11, sim_writes_remap;
static uint32_t sim_bad_reads;   /* window reads with a remap the driver did not set */
static uint32_t rr(uint32_t off)
{
    if (sim_dead) return 0xffffffffu;
    if (off == 0xe0010u) return sim_lpctl_sync ? 4u : 0u;
    if (off == 0xe00f0u) return sim_misc;
    if (off == 0xfe24cu) return sim_remap;
    if (off >= 0x40000u && off < 0x50000u) {
        uint32_t a = (sim_remap & 0xffffu) << 16 | (off - 0x40000u);
        if (a == 0x70010200u) return 0x7902;
        if (a == 0x70010204u) return 0x8a10000u | 0x00;
        if (a == 0x70010020u) return 0;
        if (a == 0x18000140u) return sim_wfsys;
        if (a == 0x18060010u) return sim_reg[(off) / 4] & ~1u;      /* host own: granted at once */
        sim_bad_reads++;
        return 0xdeadbeefu;
    }
    return sim_reg[off / 4];
}
static void wr(uint32_t off, uint32_t v)
{
    if (sim_dead) return;
    if (off == 0xe0010u) {
        if (v & 1) sim_lpctl_sync = 1;                         /* set own: firmware */
        if (v & 2) sim_lpctl_sync = sim_stuck_fw ? 1 : 0;      /* clear own: driver */
    } else if (off == 0xfe24cu) { sim_remap = v; sim_writes_remap++; }
    else if (off >= 0x40000u && off < 0x50000u &&
             ((sim_remap & 0xffffu) << 16 | (off - 0x40000u)) == 0x18000140u) {
        int was = sim_wfsys & 1;
        sim_wfsys = v & ~0x10u;
        if (!was && (v & 1) && !sim_reset_hangs) sim_wfsys |= 0x10;   /* out of reset: init done */
    }
    else {
        sim_reg[off / 4] = v;
        if (off == 0xd4300u + 15 * 16 + 8 || off == 0xd4300u + 16 * 16 + 8 || off == 0xd4300u + 8) sim_txq(off - 8, v);
        if (off == 0xd420cu && v == ~0u) { sim_reg[(0xd4300u + 15 * 16 + 12) / 4] = 0; sim_reg[(0xd4300u + 16 * 16 + 12) / 4] = 0; sim_reg[(0xd4300u + 12) / 4] = 0; }
    }
}

/* ── the pretend MCU ── */
typedef struct { uint32_t buf0, ctrl, buf1, info; } sdesc_t;
static uint32_t sim_txcpu[17];
static int sim_rx_dma;                       /* next RX descriptor the card fills */
static uint32_t sim_dl_addr, sim_dl_left, sim_dl_mode, sim_dl_count, sim_scatter_bytes;
static uint32_t sim_dl_addrs[8], sim_dl_lens[8], sim_dl_modes[8], sim_dl_cids[8];
static uint8_t  sim_fw_image[1 << 20]; static uint32_t sim_fw_len;
static int sim_sem_state, sim_cmds[256], sim_noise = 1, sim_drop_answer = -1, sim_started;
static uint32_t sim_start_opt, sim_start_addr, sim_bad_hdr;
static void sim_event(int type, uint8_t seq, const uint8_t *body, uint32_t blen)
{
    uint32_t base = sim_reg[(0xd4500u) / 4], n = sim_reg[(0xd4504u) / 4], cpu = sim_reg[(0xd4508u) / 4];
    if (!base || (uint32_t)sim_rx_dma == cpu) return;               /* no buffer given: dropped */
    sdesc_t *d = (sdesc_t *)(uintptr_t)base + sim_rx_dma;
    uint8_t *b = (uint8_t *)(uintptr_t)d->buf0;
    uint32_t len = 36 + blen;
    memset(b, 0, 36);
    b[0] = (uint8_t)len; b[1] = (uint8_t)(len >> 8); b[3] = (uint8_t)(type << 3);
    b[29] = seq;
    memcpy(b + 36, body, blen);
    d->ctrl = 0x80000000u | (len << 16) | 0x40000000u;
    sim_rx_dma = (sim_rx_dma + 1) % (int)n;
}
static int sim_starec_n, sim_starec_tlvs, sim_starec_state = -1, sim_starec_peer_ok, sim_starec_aid, sim_bss_join_ok;
static int sim_roc_ch, sim_roc_type = -1, sim_no_grant, sim_auth_status = 0, sim_no_eapol, sim_tx_frames, sim_txd_ok = 1;
static int sim_assoc_rsn, sim_assoc_ssid_ok;
static int sim_data_fixed, sim_data_auto;   /* v0.9.16 */
static int sim_ht_beacon, sim_refuse_ht, sim_assoc_ht, sim_assoc_wmm, sim_deauth_seen = -1, sim_starec_removed, sim_bss_active = -1, sim_bss_phymode;
static int sim_bss_starec, sim_last_key_id_ap = -1;
static int sim_keys, sim_gtk_id, sim_msg2_ok, sim_msg4_ok, sim_bad_mic;
static uint8_t sim_ptk_key[16], sim_gtk_key[16];
static const char *sim_pass = "havenpass";

/* v0.9.15.15: the network stack, as far as the Wi-Fi driver touches it */
static const netdev_ops_t *sim_nd_ops; static int sim_nd_kind, sim_nd_active = -1, sim_dhcp_ok, sim_data_prot;
static uint8_t sim_eth_rx[1600]; static uint16_t sim_eth_rx_len; static int sim_amsdu_ok, sim_big_ok;
int netdev_register(const netdev_ops_t *ops, uint8_t kind, int unit) { (void)unit; sim_nd_ops = ops; sim_nd_kind = kind; return 0; }
int netdev_set_active(int i) { sim_nd_active = i; return 0; }
static int sim_unpinned, sim_cfg_src = -1;
static int sim_router_gone;
static int sim_roc_aborts;     /* v0.9.18.8: UNI_ROC_ABORT seen */
static uint32_t sim_now_ms;
uint32_t boot_ms(void) { return sim_now_ms; }   /* v0.9.16.1: the router hears nothing */
void netdev_unpin(void) { sim_unpinned++; }
void net_config_source_set(int s) { sim_cfg_src = s; }
static int sim_bcast_flag = 1;
void dhcp_set_broadcast_flag(int on) { sim_bcast_flag = on; }
void net_set_ip(uint32_t ip, uint32_t mask, uint32_t gw) { (void)ip; (void)mask; (void)gw; }
uint32_t net_get_ip(void) { return sim_dhcp_ok ? 0x2a00a8c0u : 0; }     /* 192.168.0.42 */
uint32_t net_get_gw(void) { return sim_dhcp_ok ? 0x0100a8c0u : 0; }
int icmp_ping_size(uint32_t d, uint16_t s, uint16_t n) { (void)d; (void)s; (void)n; return 0; }   /* v0.9.15.23: wifi sizes */
static int sim_send_rc = -99;   /* v0.9.15.24: what the DHCP frame's send returned */
int dhcp_request(void)
{   /* a broadcast out through the NIC, the router's answer back */
    static const uint8_t disc[14 + 8] = { 0xff,0xff,0xff,0xff,0xff,0xff, 0,0x0c,0x43,0x79,0x02,0x9a, 0x08,0x00, 'D','I','S','C','O','V','E','R' };
    if (!sim_nd_ops || (sim_send_rc = sim_nd_ops->send(0, disc, sizeof disc)) < 0) return 0;
    for (int i = 0; i < 50 && !sim_eth_rx_len; i++) sim_eth_rx_len = sim_nd_ops->recv(0, sim_eth_rx, sizeof sim_eth_rx);
    sim_dhcp_ok = sim_eth_rx_len == 14 + 5 && !memcmp(sim_eth_rx + 12, "\x08\x00OFFER", 7) && sim_bcast_flag == 0;
    {   uint8_t b2[1600]; int n2 = 0;
        for (int i = 0; i < 50 && n2 <= 0; i++) n2 = sim_nd_ops->recv(0, b2, sizeof b2);
sim_amsdu_ok = n2 == 14 + 5 && !memcmp(b2 + 6, "\x66\x55\x44\x33\x22\x11", 6) && !memcmp(b2 + 12, "\x08\x00" "AMSDU", 7);
        static uint8_t b3[1600]; n2 = 0;
        for (int i = 0; i < 50 && n2 <= 0; i++) n2 = sim_nd_ops->recv(0, b3, sizeof b3);
        sim_big_ok = n2 == 14 + 1500 && b3[14] == 'B' && b3[14 + 1499] == 'B'; }
    return sim_dhcp_ok;
}
uint32_t entropy_u32(void) { static uint32_t x = 12345; x = x * 1103515245u + 12345u; return x; }
static int sim_uni[4], sim_ext[256], sim_scan_passive = -1, sim_scan_bssid_ff, sim_scan_len, sim_no_scan_done;
static uint8_t sim_dev_mac[6];
static int sim_scan_chtype = -1, sim_scan_nch, sim_scan_ch0, sim_scan_ch13;
static uint32_t sim_d4;   /* RXD4 for the next frame (A-MSDU piece bits) */
static uint32_t sim_split;   /* > 0: deliver the next frame in pieces of this many bytes */
static void sim_air(const uint8_t *f, uint32_t flen, int ch, int rssi, uint32_t d1x, uint32_t d2x)
{   /* one frame on RX ring 2, behind an RXD with group 3 (RCPI) */
    uint32_t base = sim_reg[(0xd4520u) / 4], n = sim_reg[(0xd4524u) / 4], cpu = sim_reg[(0xd4528u) / 4];
    static int dma2;
    static uint8_t t[8192];
    if (!base) { dma2 = 0; return; }
    uint32_t len = 24 + 8 + flen;
    memset(t, 0, 32);
    uint32_t d0 = len | (2u << 27), d1 = (1u << 13) | d1x, d2 = d2x, d3 = (uint32_t)ch << 8;
    memcpy(t, &d0, 4); memcpy(t + 4, &d1, 4); memcpy(t + 8, &d2, 4); memcpy(t + 12, &d3, 4);
    memcpy(t + 16, &sim_d4, 4); sim_d4 = 0;
    uint32_t v1 = (uint32_t)(220 + 2 * rssi);
    memcpy(t + 28, &v1, 4);
    memcpy(t + 32, f, flen);
    uint32_t piece = sim_split ? sim_split : len; sim_split = 0;
    for (uint32_t off = 0; off < len; off += piece) {   /* like the card past MAX_RX_LEN: pieces, LAST_SEC0 on the last */
        if ((uint32_t)dma2 == cpu) return;
        sdesc_t *d = (sdesc_t *)(uintptr_t)base + dma2;
        uint32_t l = len - off < piece ? len - off : piece;
        memcpy((uint8_t *)(uintptr_t)d->buf0, t + off, l);
        d->ctrl = 0x80000000u | (l << 16) | (off + l >= len ? 0x40000000u : 0);
        dma2 = (dma2 + 1) % (int)n;
    }
    sim_reg[(0xd452cu) / 4] = (uint32_t)dma2;           /* the card's DMA index on ring 2 */
}
/* 0.9.15.9: a frame the firmware forwards on the answers ring (ring 0) as
   an RX_EVENT with flag 1 -- mt7921_queue_rx_skb() reads it as a frame */
static void sim_fwd(const uint8_t *f, uint32_t flen, int ch, int rssi)
{
    uint32_t base = sim_reg[(0xd4500u) / 4], n = sim_reg[(0xd4504u) / 4], cpu = sim_reg[(0xd4508u) / 4];
    if (!base || (uint32_t)sim_rx_dma == cpu) return;
    sdesc_t *d = (sdesc_t *)(uintptr_t)base + sim_rx_dma;
    uint8_t *b = (uint8_t *)(uintptr_t)d->buf0;
    uint32_t len = 24 + 8 + flen;
    memset(b, 0, 32);
    uint32_t d0 = len | (7u << 27) | (1u << 16), d1 = 1u << 13, d2 = 0, d3 = (uint32_t)ch << 8;
    memcpy(b, &d0, 4); memcpy(b + 4, &d1, 4); memcpy(b + 8, &d2, 4); memcpy(b + 12, &d3, 4);
    uint32_t v1 = (uint32_t)(220 + 2 * rssi);
    memcpy(b + 28, &v1, 4);
    memcpy(b + 32, f, flen);
    d->ctrl = 0x80000000u | (len << 16) | 0x40000000u;
    sim_rx_dma = (sim_rx_dma + 1) % (int)n;
}
static uint32_t beacon(uint8_t *f, int bss_last, const char *ssid, int ch, int sec)
{
    uint32_t n = 0;
    f[n++] = 0x80; f[n++] = 0; f[n++] = 0; f[n++] = 0;
    memset(f + n, 0xff, 6); n += 6;
    uint8_t b[6] = { 0x10, 0x20, 0x30, 0x40, 0x50, (uint8_t)bss_last };
    memcpy(f + n, b, 6); n += 6; memcpy(f + n, b, 6); n += 6;
    f[n++] = 0; f[n++] = 0;                         /* seq */
    memset(f + n, 0, 8); n += 8;                    /* timestamp */
    f[n++] = 100; f[n++] = 0;                       /* interval */
    f[n++] = sec ? 0x11 : 0x01; f[n++] = 0;         /* ESS, privacy */
    f[n++] = 0; f[n++] = (uint8_t)strlen(ssid); memcpy(f + n, ssid, strlen(ssid)); n += (uint32_t)strlen(ssid);
    f[n++] = 3; f[n++] = 1; f[n++] = (uint8_t)ch;
    { static const uint8_t rt[] = { 1, 8, 0x82, 0x84, 0x8b, 0x96, 0x0c, 0x12, 0x18, 0x24, 50, 4, 0x30, 0x48, 0x60, 0x6c };
      memcpy(f + n, rt, sizeof rt); n += sizeof rt; }
    if (sec) {
        static const uint8_t rsn[] = { 1, 0, 0x00, 0x0f, 0xac, 4, 1, 0, 0x00, 0x0f, 0xac, 4, 1, 0, 0x00, 0x0f, 0xac, 2, 0, 0 };
        f[n++] = 48; f[n++] = sizeof rsn; memcpy(f + n, rsn, sizeof rsn);
        if (sec == 3) f[n + 17] = 8;                /* AKM SAE: WPA3 */
        n += sizeof rsn;
    }
    if (sim_ht_beacon && bss_last == 1) {           /* v0.9.16: HT Capabilities + WMM */
        f[n++] = 45; f[n++] = 26; memset(f + n, 0, 26);
        f[n] = 0x6e; f[n + 1] = 0x01; f[n + 2] = 0x17; f[n + 3] = 0xff; f[n + 4] = 0xff; n += 26;
        static const uint8_t wmm[9] = { 221, 7, 0x00, 0x50, 0xf2, 2, 0, 1, 0x80 };
        memcpy(f + n, wmm, 9); n += 9;
    }
    return n;
}
static void sim_cmd(const uint8_t *m, uint32_t len)
{
    uint32_t t0 = *(const uint32_t *)m, t1 = *(const uint32_t *)(m + 4);
    if (m[43] == 7) {                                /* a UNI command, 48-byte header */
        if ((t0 & 0xffff) != len || (m[32] | m[33] << 8) != len - 32 || m[37] != 0xa0 || len < 48) sim_bad_hdr++;
        int ucid = m[34] | m[35] << 8;
        if (ucid < 4) sim_uni[ucid]++;
        if (ucid == 1) memcpy(sim_dev_mac, m + 48 + 10, 6);
        if (ucid == 3 && m[48 + 8] == 17) {           /* STA_REC_KEY_V2 */
            if (m[48 + 1] == 1) { memcpy(sim_ptk_key, m + 48 + 20, 16); sim_keys |= m[48 + 18] ? 4 : 1; sim_last_key_id_ap = m[48 + 18]; }
            if (m[48 + 1] == 19) { memcpy(sim_gtk_key, m + 48 + 20, 16); sim_keys |= 2; sim_gtk_id = m[48 + 18]; }
            if (m[48 + 16] != 5 || m[48 + 19] != 16 || m[48 + 12] != 0) sim_keys |= 0x80;   /* add: SET_KEY = 0 */
        }
        else if (ucid == 3 && m[48 + 1] == 19) sim_bss_starec = m[48 + 5] == 0x0e && !memcmp(m + 48 + 8 + 12 + 4, "\x10\x20\x30\x40\x50\x01", 6);
        else if (ucid == 3 && m[48 + 2] == 1 && m[48 + 8] == 0 && m[48 + 16] == 0 && m[48 + 26] == 1) sim_starec_removed++;
        else if (ucid == 3) { sim_starec_n++; sim_starec_tlvs = m[48 + 2]; sim_starec_state = m[48 + 8 + 20 + 12 + 16 + 8];
                         sim_starec_peer_ok = !memcmp(m + 48 + 8 + 12, "\x10\x20\x30\x40\x50\x01", 6);
                         sim_starec_aid = m[48 + 8 + 10]; }
        if (ucid == 2 && len >= 48 + 24 && m[48 + 4] == 0) { sim_bss_active = m[48 + 8]; sim_bss_phymode = m[48 + 29]; }
        if (ucid == 2 && len >= 48 + 24 && m[48 + 4] == 0 && m[48 + 8]) { sim_bss_join_ok = !memcmp(m + 48 + 18, "\x10\x20\x30\x40\x50\x01", 6) && m[48 + 16] == 0; }
        uint8_t body[8] = { (uint8_t)ucid, 0, 0, 0, 0, 0, 0, 0 };
        sim_event(7, m[39], body, 8);
        if (ucid == 0x27 && m[48 + 4] == 1) { if (m[48 + 6] == 12 && m[48 + 9] == 1 && m[48 + 10] == 0xff) sim_roc_aborts++; }
        else if (ucid == 0x27) {                      /* ROC: then the grant, unsolicited */
            sim_roc_ch = m[48 + 10]; sim_roc_type = m[48 + 19];
            if (!sim_no_grant) { uint8_t g[16] = { 0 }; sim_event(7, 0, g, 16);
                uint32_t nn = sim_reg[(0xd4504u) / 4]; int idx = (sim_rx_dma + (int)nn - 1) % (int)nn;
                uint8_t *gb = (uint8_t *)(uintptr_t)((sdesc_t *)(uintptr_t)sim_reg[(0xd4500u) / 4] + idx)->buf0; gb[28] = 0x27; gb[30] = 2; }
        }
        return;
    }
    if ((t0 & 0xffff) != len || ((t0 >> 23) & 3) != 2 || ((t0 >> 25) & 0x7f) != 0x20 ||
        !(t1 >> 31) || ((t1 >> 16) & 3) != 1 || (m[32] | m[33] << 8) != len - 32 ||
        (m[34] | m[35] << 8) != 0x8000 || m[37] != 0xa0) sim_bad_hdr++;
    uint8_t cid = m[36], seq = m[39];
    const uint8_t *pl = m + 64;
    sim_cmds[cid]++;
    if (cid == 0xed) { sim_ext[m[41]]++; if (m[43] != 1 || m[38] != 1) sim_bad_hdr++; }
    if (cid == 0x03) {                               /* START_HW_SCAN: the air, then done */
        sim_scan_passive = pl[2] == 0; sim_scan_len = (int)len - 64;
        sim_scan_bssid_ff = pl[1110] == 0xff && pl[1115] == 0xff;
        static uint8_t f[256]; uint32_t n;
        n = beacon(f, 1, "HavenNet", 6, 2);  sim_air(f, n, 6, -61, 0, 0);
        n = beacon(f, 2, "Neighbour 5G", 36, 3); sim_air(f, n, 36, -77, 0, 0);
        n = beacon(f, 3, "", 11, 0);         sim_air(f, n, 11, -85, 0, 0);
        n = beacon(f, 1, "HavenNet", 6, 2);  sim_air(f, n, 6, -48, 0, 0);       /* again, stronger */
        n = beacon(f, 9, "NotABeacon", 1, 0); f[0] = 0x08; sim_air(f, n, 1, -40, 0, 0);    /* a data frame */
        n = beacon(f, 8, "Translated", 1, 0); sim_air(f, n, 1, -40, 0, 1u << 13);   /* 802.3: skipped */
        n = beacon(f, 4, "ViaFirmware", 1, 0); sim_fwd(f, n, 1, -70);              /* through ring 0 */
        sim_scan_chtype = pl[158]; sim_scan_nch = pl[159]; sim_scan_ch0 = pl[161]; sim_scan_ch13 = pl[160 + 26] << 8 | pl[161 + 26];
        if (!sim_no_scan_done) { static uint8_t z[476]; memset(z, 0, sizeof z);
            z[4] = 3; z[8] = 4; z[17] = 'N'; z[18] = 'L';
            z[20] = 1; z[21] = 6; z[22] = 36; z[212 + 1] = 3; z[212 + 2] = 1; z[340] = 3; z[344] = 1;
            sim_event(7, 0, z, sizeof z);
            uint32_t nn = sim_reg[(0xd4504u) / 4]; int idx = (sim_rx_dma + (int)nn - 1) % (int)nn;
            sdesc_t *d = (sdesc_t *)(uintptr_t)sim_reg[(0xd4500u) / 4] + idx; ((uint8_t *)(uintptr_t)d->buf0)[28] = 0x0d; }
        return;
    }
    if (cid == 0x0f || cid == 0x0a) return;          /* channel domain, rx filter: no answer */
    for (int k = 0; k < sim_noise; k++) { uint8_t junk[8] = { 0 }; sim_event(6, 0, junk, 8); }    /* TX-free notices first */
    uint8_t ans[64]; memset(ans, 0, sizeof ans);
    uint32_t alen = 4;
    switch (cid) {
    case 0x10: ans[32 - 36 + 36 - 36] = 0;                                   /* body unused */
        sim_sem_state = *(const uint32_t *)pl ? 2 : 3; break;
    case 0x05: case 0x01:
        sim_dl_addr = *(const uint32_t *)pl; sim_dl_left = *(const uint32_t *)(pl + 4); sim_dl_mode = *(const uint32_t *)(pl + 8);
        if (sim_dl_count < 8) { sim_dl_addrs[sim_dl_count] = sim_dl_addr; sim_dl_lens[sim_dl_count] = sim_dl_left; sim_dl_modes[sim_dl_count] = sim_dl_mode; sim_dl_cids[sim_dl_count] = cid; }
        sim_dl_count++; break;
    case 0x07: break;
    case 0x02: sim_start_opt = *(const uint32_t *)pl; sim_start_addr = *(const uint32_t *)(pl + 4); sim_started = 1; sim_misc = 3; break;
    case 0x04: sim_misc = 1; return;                                          /* no answer */
    case 0x8a: {
        uint8_t b[64]; memset(b, 0, sizeof b);
        b[0] = 2;                                                             /* two TLVs */
        b[4] = 5; b[8] = 4; memcpy(b + 12, "\x01\x02\x03\x04", 4);            /* HW_VER */
        b[16] = 7; b[20] = 6; memcpy(b + 24, "\x00\x0c\x43\x79\x02\x9a", 6);  /* MAC */
        if (sim_drop_answer != cid) sim_event(7, seq, b, 30);
        return; }
    }
    if (sim_drop_answer == cid) return;
    /* the status byte Linux reads at offset 32 of the event = rxd byte 32 */
    uint8_t body[4] = { 0, 0, 0, 0 };
    sim_event(7, seq, body, 4);
    {   /* write the status into rxd byte 32 (ext_eid), where Linux reads it */
        uint32_t n = sim_reg[(0xd4504u) / 4];
        int idx = (sim_rx_dma + (int)n - 1) % (int)n;
        sdesc_t *d = (sdesc_t *)(uintptr_t)sim_reg[(0xd4500u) / 4] + idx;
        ((uint8_t *)(uintptr_t)d->buf0)[32] = cid == 0x10 ? (uint8_t)sim_sem_state : 0;
    }
    sdesc_t *last = 0; (void)last; (void)alen; (void)ans;
}
static void sim_router(const uint8_t *w, const uint8_t *f, uint32_t flen);
static void hmac_sha1(const uint8_t *k, uint32_t kl, const uint8_t *d, uint32_t dl, uint8_t out[20]);
static void wpa_ptk(const uint8_t pmk[32], const uint8_t *aa, const uint8_t *spa, const uint8_t *an, const uint8_t *sn, uint8_t ptk[48]);
void wpa_pmk(const char *pass, const uint8_t *ssid, uint32_t sl, uint8_t pmk[32]);

static uint8_t sim_ptk[48];             /* the router's copy of the PTK (v0.9.16: shared with the rekey tests) */
static int sim_m3_r, sim_g2_ok, sim_g2_prot, sim_m2_prot, sim_m4_prot, sim_m4_n;
static void sim_wrap(const uint8_t *kek, const uint8_t *in, int n8, uint8_t *out)
{   /* RFC 3394 key wrap, n8 64-bit blocks in, n8+1 out */
    uint8_t a[8], rr[256]; memset(a, 0xa6, 8); memcpy(rr, in, (size_t)n8 * 8);
    br_aes_ct_cbcenc_keys k; br_aes_ct_cbcenc_init(&k, kek, 16);
    for (int j = 0; j <= 5; j++) for (int i = 1; i <= n8; i++) {
        uint8_t b[16], iv[16]; memset(iv, 0, 16);
        memcpy(b, a, 8); memcpy(b + 8, rr + (i - 1) * 8, 8);
        br_aes_ct_cbcenc_run(&k, iv, b, 16);
        uint64_t t = (uint64_t)n8 * (uint64_t)j + (uint64_t)i;
        memcpy(a, b, 8); for (int q = 0; q < 8; q++) a[7 - q] ^= (uint8_t)(t >> (8 * q));
        memcpy(rr + (i - 1) * 8, b + 8, 8);
    }
    memcpy(out, a, 8); memcpy(out + 8, rr, (size_t)n8 * 8);
}
static void sim_eapol_from_sta(const uint8_t *f, uint32_t flen)
{
    (void)flen;
    static const uint8_t ap[6] = { 0x10, 0x20, 0x30, 0x40, 0x50, 0x01 };
    static uint8_t r[200];
        const uint8_t *e = f + 32;
        uint32_t len = 4u + (uint32_t)(e[2] << 8 | e[3]);
        uint16_t info = (uint16_t)(e[5] << 8 | e[6]);
        static uint8_t anonce[32], snonce[32]; uint8_t *ptk = sim_ptk;
        for (int i = 0; i < 32; i++) anonce[i] = (uint8_t)(0xa0 + i);
        uint8_t ee[200], h[20];
        memcpy(ee, e, len); memset(ee + 81, 0, 16);
        if (info == 0x010a) {                                     /* message 2 */
            uint8_t pmk[32];
            memcpy(snonce, e + 17, 32);
            wpa_pmk(sim_pass, (const uint8_t *)"HavenNet", 8, pmk);
            wpa_ptk(pmk, ap, f + 10, anonce, snonce, ptk);
            hmac_sha1(ptk, 16, ee, len, h);
            if (memcmp(h, e + 81, 16)) { sim_bad_mic++; return; }   /* wrong password: silence, like a router */
            sim_msg2_ok = (e[97] << 8 | e[98]) == 22 && e[99] == 48;
            sim_m2_prot = (f[1] & 0x40) != 0;
            sim_m3_r = e[16] + 1;
            /* message 3: RSN element + GTK KDE, wrapped with the KEK */
            uint8_t kd[48]; memset(kd, 0, sizeof kd);
            memcpy(kd, e + 99, 22);
            static const uint8_t kde[8] = { 0xdd, 22, 0x00, 0x0f, 0xac, 1, 2, 0 };
            memcpy(kd + 22, kde, 8);
            for (int i = 0; i < 16; i++) kd[30 + i] = (uint8_t)(0x60 + i);
            kd[46] = 0xdd;                                         /* padding: dd 00 */
            uint8_t a[8], wrapped[56]; memset(a, 0xa6, 8);
            uint8_t rr[48]; memcpy(rr, kd, 48);
            br_aes_ct_cbcenc_keys k; br_aes_ct_cbcenc_init(&k, ptk + 16, 16);
            for (int j = 0; j <= 5; j++) for (int i = 1; i <= 6; i++) {
                uint8_t b[16], iv[16]; memset(iv, 0, 16);
                memcpy(b, a, 8); memcpy(b + 8, rr + (i - 1) * 8, 8);
                br_aes_ct_cbcenc_run(&k, iv, b, 16);
                uint64_t t = 6u * (uint64_t)j + (uint64_t)i;
                memcpy(a, b, 8); for (int q = 0; q < 8; q++) a[7 - q] ^= (uint8_t)(t >> (8 * q));
                memcpy(rr + (i - 1) * 8, b + 8, 8);
            }
            memcpy(wrapped, a, 8); memcpy(wrapped + 8, rr, 48);
            memset(r, 0, sizeof r);
            r[0] = 0x08; r[1] = 0x02;
            memcpy(r + 4, f + 10, 6); memcpy(r + 10, ap, 6); memcpy(r + 16, ap, 6);
            static const uint8_t llc[8] = { 0xaa, 0xaa, 3, 0, 0, 0, 0x88, 0x8e };
            memcpy(r + 24, llc, 8);
            uint8_t *m3 = r + 32; uint32_t l3 = 99 + 56;
            m3[0] = 2; m3[1] = 3; m3[2] = (uint8_t)((l3 - 4) >> 8); m3[3] = (uint8_t)(l3 - 4);
            m3[4] = 2; m3[5] = 0x13; m3[6] = 0xca; m3[8] = 16; m3[16] = (uint8_t)sim_m3_r;   /* replay: message 2's + 1 */
            memcpy(m3 + 17, anonce, 32);
            m3[97] = 0; m3[98] = 56; memcpy(m3 + 99, wrapped, 56);
            hmac_sha1(ptk, 16, m3, l3, h); memcpy(m3 + 81, h, 16);
            sim_air(r, 32 + l3, 6, -48, 0, 0);
        } else if (info == 0x030a) {                               /* message 4 */
            hmac_sha1(ptk, 16, ee, len, h);
            sim_msg4_ok = !memcmp(h, e + 81, 16) && e[16] == sim_m3_r;
            sim_m4_prot = (f[1] & 0x40) != 0; sim_m4_n++;
        } else if (info == 0x0302) {                               /* v0.9.16: group key 2/2 */
            hmac_sha1(ptk, 16, ee, len, h);
            sim_g2_ok = !memcmp(h, e + 81, 16) ? e[16] : -1;
            sim_g2_prot = (f[1] & 0x40) != 0;
        }
}
/* the router at 10:20:30:40:50:01 ("HavenNet", channel 6) answering */
static void sim_router(const uint8_t *w, const uint8_t *f, uint32_t flen)
{
    uint32_t t0, t1, t2; memcpy(&t0, w, 4); memcpy(&t1, w + 4, 4); memcpy(&t2, w + 8, 4);
    if (sim_router_gone) return;
    sim_tx_frames++;
    if ((t0 & 0xffff) != flen + 32 || ((t0 >> 25) & 0x7f) != (f[0] == 0x08 ? 1u : 0x10u) || !(t1 >> 31) || ((t1 >> 16) & 3) != 2 ||
        ((t1 >> 11) & 31) != 12 || (t1 & 0x3ff) != 1 || (t2 & 15) != ((f[0] >> 4) & 15)) sim_txd_ok = 0;
    /* v0.9.16: a fixed rate on everything but encrypted data, which goes at the card's own rates */
    if (f[0] == 0x08 && (f[1] & 0x40) && !(f[30] == 0x88 && f[31] == 0x8e)) { if (t2 >> 31) sim_data_fixed++; else sim_data_auto++; }
    else if (!(t2 >> 31)) sim_txd_ok = 0;
    { uint32_t t7; memcpy(&t7, w + 28, 4);                 /* TXD7 TYPE/SUB_TYPE, as Linux on PCIe */
      if (((t7 >> 20) & 3) != ((f[0] >> 2) & 3u) || ((t7 >> 16) & 15) != ((f[0] >> 4) & 15u)) sim_txd_ok = 0; }
    static const uint8_t ap[6] = { 0x10, 0x20, 0x30, 0x40, 0x50, 0x01 };
    static uint8_t r[200];
    memset(r, 0, sizeof r);
    memcpy(r + 4, f + 10, 6); memcpy(r + 10, ap, 6); memcpy(r + 16, ap, 6);
    if (f[0] == 0xb0) {                                           /* authentication */
        r[0] = 0xb0; r[26] = 2; r[28] = (uint8_t)sim_auth_status;
        sim_air(r, 30, 6, -48, 0, 0);
    } else if (f[0] == 0x08 && flen >= 32 + 99 && f[30] == 0x88 && f[31] == 0x8e) {   /* EAPOL from the station */
        sim_eapol_from_sta(f, flen);
    } else if (f[0] == 0x08 && f[1] == 0x41 && flen >= 30 + 2) {   /* encrypted data from the station */
        uint32_t t3; memcpy(&t3, w + 12, 4);
        sim_data_prot = (t3 & 2) && !memcmp(f + 4, ap, 6) && f[16] == 0xff && f[24] == 0xaa && f[30] == 0x08;
        memset(r, 0, sizeof r);
        r[0] = 0x08; r[1] = 0x42;                                  /* FromDS, Protected */
        memcpy(r + 4, f + 10, 6); memcpy(r + 10, ap, 6); memcpy(r + 16, ap, 6);
        static const uint8_t pl[13] = { 0xaa, 0xaa, 3, 0, 0, 0, 0x08, 0x00, 'O', 'F', 'F', 'E', 'R' };
        memcpy(r + 24, pl, sizeof pl);
        sim_air(r, 24 + 13, 6, -48, 1u << 23 | 4u << 16, 0);      /* cipher mismatch: must be dropped */
        sim_air(r, 24 + 13, 6, -48, 4u << 16, 0);                 /* decrypted (SEC_MODE CCMP) */
        {   /* an A-MSDU piece, as the card splits them: QoS header, 2 pad bytes, DA SA len, LLC */
            uint8_t a[24 + 2 + 2 + 14 + 13]; memset(a, 0, sizeof a);
            a[0] = 0x88; a[1] = 0x42; memcpy(a + 4, f + 10, 6); memcpy(a + 10, ap, 6); memcpy(a + 16, ap, 6);
            a[24] = 0x80;                                          /* A-MSDU present */
            uint8_t *q = a + 28;
            memcpy(q, f + 10, 6); memcpy(q + 6, "\x66\x55\x44\x33\x22\x11", 6); q[12] = 0; q[13] = 13;
            static const uint8_t pa[13] = { 0xaa, 0xaa, 3, 0, 0, 0, 0x08, 0x00, 'A', 'M', 'S', 'D', 'U' };
            memcpy(q + 14, pa, 13);
            sim_d4 = 3; sim_air(a, sizeof a, 6, -48, 4u << 16, 0);
        }
        {   /* a full-size frame in three pieces, as the card sends one longer than MAX_RX_LEN */
            static uint8_t g[24 + 8 + 1500];
            memset(g, 'B', sizeof g);
            g[0] = 0x08; g[1] = 0x42; memcpy(g + 4, f + 10, 6); memcpy(g + 10, ap, 6); memcpy(g + 16, ap, 6);
            static const uint8_t ll[8] = { 0xaa, 0xaa, 3, 0, 0, 0, 0x08, 0x00 };
            memcpy(g + 24, ll, 8);
            sim_split = 600; sim_air(g, sizeof g, 6, -48, 4u << 16, 0);
        }
    } else if (f[0] == 0xc0) {                                    /* v0.9.16: deauthentication from the station */
        sim_deauth_seen = f[24] | f[25] << 8;
    } else if (f[0] == 0x00) {                                    /* association request */
        sim_assoc_ssid_ok = f[28] == 0 && f[29] == 8 && !memcmp(f + 30, "HavenNet", 8);
        sim_assoc_ht = sim_assoc_wmm = 0;
        for (uint32_t o = 28; o + 2 <= flen; o += 2u + f[o + 1]) {
            if (f[o] == 48) sim_assoc_rsn = f[o + 1] == 20 && f[o + 13] == 4 && f[o + 19] == 2;
            if (f[o] == 45 && f[o + 1] == 26 && f[o + 5] == 0xff) sim_assoc_ht = 1;
            if (f[o] == 221 && f[o + 1] == 7 && f[o + 5] == 2) sim_assoc_wmm = 1;
        }
        r[0] = 0x10; r[28] = 3; r[29] = 0xc0;                     /* status 0, AID 3 */
        uint32_t rl = 30;
        if (sim_assoc_ht && sim_refuse_ht) r[26] = 1;             /* a router that will not have it */
        else if (sim_assoc_ht) { r[30] = 45; r[31] = 26; r[32] = 0x6e; r[34] = 0x17; r[35] = 0xff; rl = 30 + 28; }
        sim_fwd(r, rl, 6, -48);                                   /* this one through the firmware */
        if (r[26]) return;
        if (!sim_no_eapol) {                                      /* EAPOL 1 of 4 */
            memset(r, 0, sizeof r);
            r[0] = 0x08; r[1] = 0x02;
            memcpy(r + 4, f + 10, 6); memcpy(r + 10, ap, 6); memcpy(r + 16, ap, 6);
            static const uint8_t llc[8] = { 0xaa, 0xaa, 3, 0, 0, 0, 0x88, 0x8e };
            memcpy(r + 24, llc, 8);
            uint8_t *e = r + 32;
            e[0] = 2; e[1] = 3; e[2] = 0; e[3] = 95; e[4] = 2; e[5] = 0x00; e[6] = 0x8a; e[8] = 16;
            for (int i = 0; i < 32; i++) e[17 + i] = (uint8_t)(0xa0 + i);
            sim_air(r, 32 + 99, 6, -48, 0, 0);
        }
    }
}
static void sim_txq(uint32_t q, uint32_t cpu)
{
    int ring = (int)((q - 0xd4300u) / 16);
    sdesc_t *d = (sdesc_t *)(uintptr_t)sim_reg[q / 4];
    uint32_t n = sim_reg[(q + 4) / 4];
    while (sim_txcpu[ring] != cpu) {
        sdesc_t *e = &d[sim_txcpu[ring]];
        uint32_t len = (e->ctrl >> 16) & 0x3fff;
        const uint8_t *b = (const uint8_t *)(uintptr_t)e->buf0;
        if (ring == 15) sim_cmd(b, len);
        else if (ring == 0) {                                     /* TXWI: TXD + TXP, the frame elsewhere */
            uint32_t fa; uint16_t fl; memcpy(&fa, b + 40, 4); memcpy(&fl, b + 44, 2);
            if (len != 64 || !(fl & 0x8000) || !(b[33] & 0x80)) sim_txd_ok = 0;
            sim_router(b, (const uint8_t *)(uintptr_t)fa, fl & 0xfffu);
        }
        else {                                                    /* firmware bytes, raw */
            if (len > sim_dl_left) sim_bad_hdr++;
            memcpy(sim_fw_image + sim_fw_len, b, len); sim_fw_len += len;
            sim_dl_left -= len; sim_scatter_bytes += len;
        }
        e->ctrl |= 0x80000000u;
        sim_txcpu[ring] = (sim_txcpu[ring] + 1) % n;
    }
    sim_reg[(q + 12) / 4] = cpu;                                   /* DMA index caught up */
}

/* ── the kernel it links against ── */
static pci_dev_t dev = { 2, 0, 0, 0x14C3, 0x7902, 0x02, 0x80, 0, 0xff, { 0xd0000004u, 0 } };
static pci_dev_t other = { 1, 0, 0, 0x8086, 0x1234, 0x01, 0x08, 0, 0xff, { 0 } };
const pci_dev_t *pci_find_id(uint16_t v, uint16_t d) { return sim_present && v == 0x14C3 && d == 0x7902 ? &dev : 0; }
int pci_count(void) { return 1; }
const pci_dev_t *pci_get(int i) { (void)i; return &other; }
uint32_t pci_bar_mem64(const pci_dev_t *d, int n, uint32_t *hi) { (void)d; (void)n; *hi = 0; return 0xd0000000u; }
int pci_bar_is_64(const pci_dev_t *d, int n) { (void)d; (void)n; return 1; }
int pci_set_d0(const pci_dev_t *d, void (*f)(uint32_t)) { (void)d; (void)f; return 0; }
void pci_enable(const pci_dev_t *d, int bm) { (void)d; (void)bm; }
int highfb_map_io(uint32_t h, uint32_t l, uint32_t b, uint32_t *v) { (void)h; (void)b; *v = l; return 1; }
static uint32_t slept;
void sleep_ms(uint32_t ms) { slept += ms; }
void klog(int lvl, const char *fmt, ...) { (void)lvl; (void)fmt; }
/* v0.9.18: no local APIC in this suite, so the card stays polled. */
int msi_enable(const pci_dev_t *p, const char *n, void (*a)(void *), void *g) { (void)p; (void)n; (void)a; (void)g; return -1; }
int klog_snprintf(char *b, int cap, const char *fmt, ...)
{ va_list a; va_start(a, fmt); int n = vsnprintf(b, (size_t)cap, fmt, a); va_end(a); return n; }

#include <stdlib.h>
void *kmalloc(uint32_t n) { return malloc(n); }
void  kfree(void *p) { free(p); }
#include "../drivers/mt7902.c"

static int sim_no_files;
int mt7902_fw_read(const char *path, uint8_t *buf, uint32_t cap)
{
    if (sim_no_files) return -1;
    const char *f = strstr(path, "PA.BIN") ? "firmware/mediatek/WIFI_MT7902_patch_mcu_1_1_hdr.bin"
                                           : "firmware/mediatek/WIFI_RAM_CODE_MT7902_1.bin";
    FILE *fp = fopen(f, "rb"); if (!fp) return -1;
    int n = (int)fread(buf, 1, cap, fp); fclose(fp); return n;
}
int mt7902_fw_hash_ok(int which, const uint8_t *data, uint32_t len)
{
    /* the constants in the driver against sha256sum of the files in the repo */
    char cmd[200], out[100] = "";
    snprintf(cmd, sizeof cmd, "sha256sum firmware/mediatek/%s", which ? "WIFI_RAM_CODE_MT7902_1.bin" : "WIFI_MT7902_patch_mcu_1_1_hdr.bin");
    FILE *p = popen(cmd, "r"); if (p) { if (!fgets(out, sizeof out, p)) out[0] = 0; pclose(p); }
    (void)data; (void)len;
    return out[0] && !strncmp(out, FW_SHA[which], 64);
}


static char out[4096];
static void line(const char *s) { strncat(out, s, sizeof out - strlen(out) - 2); strcat(out, "\n"); }
static int total, fails;
static void ok(const char *what, int cond)
{
    total++;
    if (cond) printf("    ok   %s\n", what);
    else { fails++; printf("    FAIL %s\n%s", what, out); }
}
static void reset_sim(void)
{
    sim_present = 1; sim_dead = sim_stuck_fw = sim_reset_hangs = 0;
    sim_lpctl_sync = 1; sim_remap = 0; sim_wfsys = 0x11; sim_writes_remap = sim_bad_reads = 0;
    out[0] = 0; slept = 0;
}


/* ── v0.9.16: the router doing things on its own ── */
static const uint8_t AP[6] = { 0x10, 0x20, 0x30, 0x40, 0x50, 0x01 };
static uint32_t eapol_frame(uint8_t *r, int prot)
{   /* a data frame from the router to us with LLC/SNAP for EAPOL; the key frame at r + 32 */
    memset(r, 0, 300);
    r[0] = 0x08; r[1] = prot ? 0x42 : 0x02;
    memcpy(r + 4, sim_dev_mac, 6); memcpy(r + 10, AP, 6); memcpy(r + 16, AP, 6);
    static const uint8_t llc[8] = { 0xaa, 0xaa, 3, 0, 0, 0, 0x88, 0x8e };
    memcpy(r + 24, llc, 8);
    return 32;
}
static void sim_group1(uint8_t id, uint8_t replay, int bad_mic)
{   /* group key handshake message 1/2, encrypted on the air (the card decrypted it) */
    static uint8_t r[300]; uint8_t kd[32], wrapped[40], h[20];
    eapol_frame(r, 1);
    memset(kd, 0, sizeof kd);
    kd[0] = 0xdd; kd[1] = 22; kd[2] = 0x00; kd[3] = 0x0f; kd[4] = 0xac; kd[5] = 1; kd[6] = id;
    for (int i = 0; i < 16; i++) kd[8 + i] = (uint8_t)(0x70 + i);
    kd[24] = 0xdd;
    sim_wrap(sim_ptk + 16, kd, 4, wrapped);
    uint8_t *e = r + 32; uint32_t l = 99 + 40;
    e[0] = 2; e[1] = 3; e[2] = (uint8_t)((l - 4) >> 8); e[3] = (uint8_t)(l - 4);
    e[4] = 2; e[5] = 0x13; e[6] = 0x82; e[16] = replay;     /* Encrypted | Secure | MIC | Ack | ver 2 */
    e[97] = 0; e[98] = 40; memcpy(e + 99, wrapped, 40);
    hmac_sha1(sim_ptk, 16, e, l, h); memcpy(e + 81, h, 16);
    if (bad_mic) e[81] ^= 1;
    sim_air(r, 32 + l, 6, -48, 4u << 16, 0);
}
static void sim_ptk1(uint8_t replay)
{   /* the router starting a new 4-way: message 1, pairwise, encrypted with the key in use */
    static uint8_t r[300];
    eapol_frame(r, 1);
    uint8_t *e = r + 32;
    e[0] = 2; e[1] = 3; e[2] = 0; e[3] = 95; e[4] = 2; e[5] = 0x00; e[6] = 0x8a; e[8] = 16; e[16] = replay;
    for (int i = 0; i < 32; i++) e[17 + i] = (uint8_t)(0xa0 + i);
    sim_air(r, 32 + 99, 6, -48, 4u << 16, 0);
}
static void sim_deauth(uint16_t reason)
{
    uint8_t r[26]; memset(r, 0, sizeof r);
    r[0] = 0xc0; memcpy(r + 4, sim_dev_mac, 6); memcpy(r + 10, AP, 6); memcpy(r + 16, AP, 6);
    r[24] = (uint8_t)reason; r[25] = (uint8_t)(reason >> 8);
    sim_air(r, 26, 6, -48, 0, 0);
}
static void sim_beacon_loss(void)
{
    uint8_t g[8] = { 0 };
    sim_event(7, 0, g, 8);
    uint32_t nn = sim_reg[(0xd4504u) / 4]; int idx = (sim_rx_dma + (int)nn - 1) % (int)nn;
    uint8_t *gb = (uint8_t *)(uintptr_t)((sdesc_t *)(uintptr_t)sim_reg[(0xd4500u) / 4] + idx)->buf0; gb[28] = 0x13;
}
static void sim_txs(uint8_t pid, int acked)
{   /* a TX status for one frame: the card's PKT_TYPE_TXS, the entry after the first */
    uint8_t b[36]; memset(b, 0, sizeof b);
    uint32_t s0 = acked ? 0 : (1u << 16), s3 = (uint32_t)pid << 24;
    memcpy(b + 4, &s0, 4); memcpy(b + 16, &s3, 4);
    sim_event(0, 0, b, 36);
}
static int send_one(void)
{
    static const uint8_t fr[14 + 8] = { 0x10,0x20,0x30,0x40,0x50,0x01, 0,0x0c,0x43,0x79,0x02,0x9a, 0x08,0x00, 'P','I','N','G','P','I','N','G' };
    return sim_nd_ops->send(0, fr, sizeof fr);
}
int main(void)
{
    printf("\n  a healthy MT7902\n");
    reset_sim();
    int r = mt7902_probe(0, line);
    ok("probe succeeds", r == 0);
    ok("the driver owns it afterwards (OWN_SYNC clear)", sim_lpctl_sync == 0);
    ok("the chip id is read through the L1 window", strstr(out, "chip id 7902") != 0);
    ok("the ASIC revision is chip<<16 | rev", strstr(out, "ASIC revision 79020000") != 0);
    ok("every window read had the window set for it", sim_bad_reads == 0);
    ok("without `reset`, no reset", strstr(out, "subsystem reset") == 0 && sim_wfsys == 0x11);
    ok("the remap keeps the register's upper half", (sim_remap & 0xffff0000u) == 0);

    printf("\n  wifi reset\n");
    reset_sim();
    r = mt7902_probe(1, line);
    ok("probe with reset succeeds", r == 0);
    ok("the reset bit went low and came back", (sim_wfsys & 1) == 1 && (sim_wfsys & 0x10));
    ok("it held reset ~50 ms, as Linux does", slept >= 50);
    ok("reported as ok", strstr(out, "Wi-Fi subsystem reset: ok") != 0);

    printf("\n  what can go wrong\n");
    reset_sim(); sim_present = 0;
    ok("no card: says so, fails", mt7902_probe(0, line) < 0 && strstr(out, "No MediaTek MT7902") != 0);
    reset_sim(); sim_dead = 1;
    ok("all ones: says the card does not answer, stops before writing", mt7902_probe(0, line) == -4 && strstr(out, "does not answer") != 0);
    reset_sim(); sim_stuck_fw = 1;
    r = mt7902_probe(0, line);
    ok("never hands over: driver own TIMED OUT, stops", r == -5 && strstr(out, "driver own: TIMED OUT (10 tries)") != 0);
    ok("... and the chip id is not read from a chip it does not own", strstr(out, "chip id") == 0);
    ok("... after a bounded wait (10 x 50 ms + the firmware-own step)", slept <= 1200);
    reset_sim(); sim_reset_hangs = 1;
    ok("a reset that never finishes: TIMED OUT, fails", mt7902_probe(1, line) == -6 && strstr(out, "reset: TIMED OUT") != 0);

    printf("\n  step 2: wifi start against a pretend MCU\n");
    reset_sim(); memset(sim_reg, 0, sizeof sim_reg); memset(sim_txcpu, 0, sizeof sim_txcpu); sim_rx_dma = 0;
    sim_fw_len = sim_dl_count = sim_scatter_bytes = sim_bad_hdr = 0; sim_started = 0; memset(sim_cmds, 0, sizeof sim_cmds);
    r = mt7902_start(line);
    ok("wifi start succeeds", r == 0);
    ok("every command carried a well-formed 64-byte header", sim_bad_hdr == 0);
    ok("DMA was switched on (TX and RX enable)", (sim_reg[0xd4208u / 4] & 5) == 5);
    ok("NIC power control was sent once, before the download", sim_cmds[0x04] == 1);
    ok("patch semaphore taken and released", sim_cmds[0x10] == 2);
    ok("patch: PATCH_START_REQ to 0x900000, 119168 bytes", sim_dl_cids[0] == 0x05 && sim_dl_addrs[0] == 0x900000 && sim_dl_lens[0] == 119168);
    ok("patch mode: needs answer + AES key 0 + reset IV", sim_dl_modes[0] == (0x80000000u | 1u | 8u));
    ok("PATCH_FINISH sent", sim_cmds[0x07] == 1);
    ok("RAM: three regions downloaded, the NON_DL one skipped", sim_dl_count == 4);
    ok("RAM region 0: 0x918400, 414608 bytes, encrypted", sim_dl_cids[1] == 0x01 && sim_dl_addrs[1] == 0x918400 && sim_dl_lens[1] == 414608 && (sim_dl_modes[1] & 1));
    ok("RAM regions 1 and 2 to 0x2015c00 and 0x404400", sim_dl_addrs[2] == 0x2015c00 && sim_dl_addrs[3] == 0x404400);
    ok("every byte asked for arrived (patch + 3 regions)", sim_scatter_bytes == 119168 + 414608 + 287696 + 10768);
    {
        /* the bytes the card got are the files' bytes, in order */
        FILE *fp = fopen("firmware/mediatek/WIFI_MT7902_patch_mcu_1_1_hdr.bin", "rb"); static uint8_t pf[200000]; size_t pn = fread(pf, 1, sizeof pf, fp); fclose(fp);
        fp = fopen("firmware/mediatek/WIFI_RAM_CODE_MT7902_1.bin", "rb"); static uint8_t rf[800000]; size_t rn = fread(rf, 1, sizeof rf, fp); fclose(fp);
        (void)pn; (void)rn;
        ok("the patch bytes are the file's, from offset 160", !memcmp(sim_fw_image, pf + 160, 119168));
        ok("the RAM bytes are the file's regions, back to back", !memcmp(sim_fw_image + 119168, rf, 414608 + 287696 + 10768));
    }
    ok("FW_START with OVERRIDE and the override address 0x918400", sim_started && sim_start_opt == 1 && sim_start_addr == 0x918400);
    ok("the MAC address was read from the firmware's answer, two digits a byte", strstr(out, "MAC address 00:0C:43:79:02:9A") != 0);
    ok("TX-free notices on the answer ring were stepped over", g_events_other > 0);

    printf("\n  step 2: what can go wrong\n");
    reset_sim(); memset(sim_reg, 0, sizeof sim_reg); memset(sim_txcpu, 0, sizeof sim_txcpu); sim_rx_dma = 0; sim_no_files = 1;
    ok("no firmware on disk: says run `wifi firmware`, touches no DMA", mt7902_start(line) < 0 && strstr(out, "wifi firmware") && !(sim_reg[0xd4208u / 4] & 5));
    sim_no_files = 0;
    reset_sim(); memset(sim_reg, 0, sizeof sim_reg); memset(sim_txcpu, 0, sizeof sim_txcpu); sim_rx_dma = 0; sim_drop_answer = 0x10;
    slept = 0;
    ok("no answer to the semaphore: fails within ~3 s, says so", mt7902_start(line) < 0 && strstr(out, "semaphore: no answer") && slept < 6000);
    sim_drop_answer = -1;

    reset_sim(); memset(sim_reg, 0, sizeof sim_reg); memset(sim_txcpu, 0, sizeof sim_txcpu); sim_rx_dma = 0;
    sim_fw_len = sim_scatter_bytes = 0; sim_noise = 6;
    ok("a busy answer ring (6 notices per answer, wrapping it 2x) still works", mt7902_start(line) == 0 && strstr(out, "MAC address"));
    sim_noise = 1;

    printf("\n  step 3: wifi scan\n");
    reset_sim(); memset(sim_reg, 0, sizeof sim_reg); memset(sim_txcpu, 0, sizeof sim_txcpu); sim_rx_dma = 0;
    sim_air(0, 0, 0, 0, 0, 0);                       /* reset the air ring cursor */
    sim_fw_len = sim_scatter_bytes = sim_bad_hdr = 0; memset(sim_ext, 0, sizeof sim_ext); memset(sim_uni, 0, sizeof sim_uni);
    r = mt7902_start(line);
    out[0] = 0;
    r = mt7902_scan(line);
    ok("wifi scan succeeds", r == 0);
    ok("calibration (EFUSE_BUFFER_MODE), MAC on, RX path: each once, as EXT commands", sim_ext[0x21] == 1 && sim_ext[0x46] == 1 && sim_ext[0x4e] == 1);
    ok("an interface and its network slot were added (UNI DEV_INFO, BSS_INFO)", sim_uni[1] == 1 && sim_uni[2] == 1);
    ok("... with the card's own MAC", !memcmp(sim_dev_mac, "\x00\x0c\x43\x79\x02\x9a", 6));
    ok("every header well-formed (64-byte, EXT and 48-byte UNI)", sim_bad_hdr == 0);
    ok("the scan request: passive, 1186 bytes, any BSSID", sim_scan_passive == 1 && sim_scan_len == 1186 && sim_scan_bssid_ff);
    ok("four networks found (a repeat, a data frame and an 802.3 frame not counted)", g_nbss == 4);
    ok("a beacon the firmware forwarded on the answers ring is read as one", strstr(out, "-70 dBm  open  ViaFirmware") != 0);
    ok("frames listed by kind, and why each left-out one was", strstr(out, "frames by kind: type 2: 6  type 7: 1") && strstr(out, "1 data, 0 cut short, 1 not a beacon"));
    ok("channels listed: type 4, 32 of them, 1 first, 36 at 5 GHz after 13", sim_scan_chtype == 4 && sim_scan_nch == 32 && sim_scan_ch0 == 1 && sim_scan_ch13 == (2 << 8 | 36));
    ok("the card's own report printed: channels, beacons, country", strstr(out, "Card's report: 3 channels done, 4 beacons (3 at 2.4 GHz, 1 at 5 GHz)") && strstr(out, "country NL"));
    ok("... per channel", strstr(out, "channel:beacons  1:0 6:3 36:1") != 0);
    ok("the air ring's movement printed", strstr(out, "air ring index 0 -> 6") != 0);
    ok("strongest first: HavenNet, at its best signal -48 dBm, channel 6, WPA2", strstr(out, "10:20:30:40:50:01  ch 6  -48 dBm  WPA2  HavenNet") != 0);
    ok("WPA3 recognised by its SAE suite (channel 36)", strstr(out, "ch 36  -77 dBm  WPA3  Neighbour 5G") != 0);
    ok("a network with no name shows as (hidden), open", strstr(out, "-85 dBm  open  (hidden)") != 0);
    r = mt7902_scan(line);
    ok("a second scan does not redo the setup", r == 0 && sim_ext[0x46] == 1);
    sim_no_scan_done = 1; slept = 0;
    r = mt7902_scan(line);
    ok("no 'scan done' from the card: gives up after ~15 s, still lists what it heard", strstr(out, "No 'scan done'") != 0 && slept <= 16000);
    sim_no_scan_done = 0;

    /* ── 0.9.15.11: step 4a, joining ── */
    r = mt7902_scan(line);
    out[0] = 0;
    r = mt7902_join("HavenNet", "", line);
    ok("join: station record for the router, BASIC/PHY/RA/STATE/WTBL, state NONE first", sim_starec_n >= 1 && sim_starec_tlvs == 5 && sim_starec_peer_ok);
    ok("join: ROC on the router's channel, type JOIN, and the grant heard", sim_roc_ch == 6 && sim_roc_type == 0 && strstr(out, "On channel 6.") != 0);
    ok("join: frames leave on ring 0 with a TXD+TXP the card can read (fixed rate, wlan 1)", sim_tx_frames >= 2 && sim_txd_ok);
    ok("join: association request carries the SSID and an RSN (CCMP, PSK)", sim_assoc_ssid_ok && sim_assoc_rsn);
    ok("join: authenticated, associated with AID 3 (answer came through the firmware)", strstr(out, "Associated, AID 3.") != 0);
    ok("join: network record with the BSSID, connected; station record ASSOC with the AID", sim_bss_join_ok && sim_starec_state == 2 && sim_starec_aid == 3);
    ok("join: the network's own record (entry 19 as Linux, muar 0x0e, WTBL with the router's address), as Linux on association", sim_bss_starec);
    ok("join: EAPOL 1 of 4 read, ANonce printed with two hex digits a byte", r == 0 && strstr(out, "key info 008a, ANonce a0a1a2a3a4a5a6a7") != 0);
    sim_auth_status = 17; out[0] = 0;
    r = mt7902_join("1", "", line);
    ok("join by number; a refused authentication is reported with its status", r < 0 && strstr(out, "refused authentication: status 17") != 0);
    sim_auth_status = 0; sim_no_grant = 1; out[0] = 0;
    r = mt7902_join("HavenNet", "", line);
    ok("join: no ROC grant is reported, nothing sent", r < 0 && strstr(out, "no ROC grant") != 0);
    sim_no_grant = 0; out[0] = 0;
    r = mt7902_join("Nope", "", line);
    ok("join: a name not in the scan says so", r < 0 && strstr(out, "was not in the last scan") != 0);

    /* ── 0.9.15.13: step 4b, the handshake ── */
    {   uint8_t pmk[32];      /* IEEE 802.11-2020 J.4.2: "password", "IEEE" */
        static const uint8_t want[32] = { 0xf4,0x2c,0x6f,0xc5,0x2d,0xf0,0xeb,0xef,0x9e,0xbb,0x4b,0x90,0xb3,0x8a,0x5f,0x90,
                                          0x2e,0x83,0xfe,0x1b,0x13,0x5a,0x70,0xe2,0x3a,0xed,0x76,0x2e,0x97,0x10,0xa1,0x2e };
        wpa_pmk("password", (const uint8_t *)"IEEE", 4, pmk);
        ok("PBKDF2: the standard's test vector (\"password\", \"IEEE\")", !memcmp(pmk, want, 32)); }
    {   /* RFC 3394 4.1: 128-bit key data, 128-bit KEK */
        static const uint8_t kek[16] = { 0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15 };
        static const uint8_t c[24] = { 0x1F,0xA6,0x8B,0x0A,0x81,0x12,0xB4,0x47,0xAE,0xF3,0x4B,0xD8,0xFB,0x5A,0x7B,0x82,0x9D,0x3E,0x86,0x23,0x71,0xD2,0xCF,0xE5 };
        static const uint8_t p[16] = { 0x00,0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88,0x99,0xAA,0xBB,0xCC,0xDD,0xEE,0xFF };
        uint8_t o[16];
        ok("AES key unwrap: RFC 3394's test vector", wpa_unwrap(kek, c, 2, o) && !memcmp(o, p, 16)); }
    {   /* the PTK against Python's hmac/hashlib, independent of this driver */
        uint8_t pmk[32], ptk[48], an[32], sn[32];
        static const uint8_t spa[6] = { 0, 0x0c, 0x43, 0x79, 0x02, 0x9a };
        static const uint8_t want[16] = { 0xa9,0xaa,0x1c,0xb6,0xff,0x62,0xaf,0x70,0x6c,0x58,0x54,0xa0,0xbd,0xe1,0xd9,0x96 };
        static const uint8_t want_tk[4] = { 0xb2,0x5c,0xf2,0x41 };
        for (int i = 0; i < 32; i++) { an[i] = (uint8_t)(0xa0 + i); sn[i] = (uint8_t)(0x10 + i); }
        wpa_pmk("havenpass", (const uint8_t *)"HavenNet", 8, pmk);
        wpa_ptk(pmk, (const uint8_t *)"\x10\x20\x30\x40\x50\x01", spa, an, sn, ptk);
        ok("PTK: matches a reference computed with Python's hmac (KCK and TK)", !memcmp(ptk, want, 16) && !memcmp(ptk + 32, want_tk, 4)); }
    out[0] = 0; sim_keys = 0;
    r = mt7902_join("HavenNet", "havenpass", line);
    ok("4b: message 2's MIC verified by the router, carrying our RSN element", sim_msg2_ok && !sim_bad_mic);
    ok("4b: message 3's MIC checked and its group key unwrapped", strstr(out, "Message 3 of 4 checks out (MIC good), group key received") != 0);
    ok("4b: message 4 sent with a MIC the router accepts and message 3's replay counter", sim_msg4_ok);
    {   uint8_t pmk[32], ptk[48], an[32];
        for (int i = 0; i < 32; i++) an[i] = (uint8_t)(0xa0 + i);
        wpa_pmk("havenpass", (const uint8_t *)"HavenNet", 8, pmk);
        wpa_ptk(pmk, (const uint8_t *)"\x10\x20\x30\x40\x50\x01", sim_dev_mac, an, g_snonce, ptk);
        ok("4b: the card is given the TK as the router's key and the GTK (id 2) as the group key",
           (sim_keys & 3) == 3 && !(sim_keys & 0x80) && !memcmp(sim_ptk_key, ptk + 32, 16) && sim_gtk_key[0] == 0x60 && sim_gtk_id == 2); }
    ok("4b: the group key also on the router's entry, and the pairwise key given last (key 0 stays the TX key)", (sim_keys & 4) && sim_last_key_id_ap == 0);
    ok("4b: connected", r == 0 && strstr(out, "Connected to HavenNet with WPA2.") != 0);
    ok("5: Wi-Fi registered as a NIC of its own kind and made the active one", sim_nd_ops && sim_nd_kind == NET_BUS_WIFI && sim_nd_active == 0);
    /* v0.9.15.24: include/netdev.h -- 0 on success. It returned the length, and
       net/tcp.c read every data segment as a failed send ("send failed" on the HP). */
    ok("5: a frame sent over Wi-Fi returns 0, as every NIC does", sim_send_rc == 0);
    ok("5: an Ethernet broadcast goes out as a protected ToDS data frame (LLC/SNAP, PROTECT_FRAME)", sim_data_prot);
    ok("5: the router's decrypted answer comes back as Ethernet; the undecryptable copy is dropped",
       sim_dhcp_ok && !memcmp(sim_eth_rx, "\x00\x0c\x43\x79\x02\x9a", 6) && !memcmp(sim_eth_rx + 6, "\x10\x20\x30\x40\x50\x01", 6));
    ok("5: a 1500-byte packet the card sends in three pieces comes back whole", sim_big_ok);
    ok("5: an A-MSDU piece (QoS bit 7, 2 pad bytes, its own DA/SA/length) comes back as Ethernet", sim_amsdu_ok);
    {   char so[4096]; strcpy(so, out); out[0] = 0;
        ok("5: wifi status shows the connection instead of probing the card again",
           mt7902_status(line) == 0 && strstr(out, "Connected to HavenNet") && strstr(out, "1 in A-MSDU pieces"));
        strcpy(out, so); }
    ok("5: the address is printed", strstr(out, "Address 192.168.0.42, router 192.168.0.1. Step 5 of 5 done") != 0);
    out[0] = 0; sim_bad_mic = 0;
    r = mt7902_join("HavenNet", "wrongpass1", line);
    ok("4b: a wrong password: the router stays silent, said so after three tries", r < 0 && sim_bad_mic == 3 && strstr(out, "No message 3 came") != 0);
    ok("4b: each message 2's TX status is shown", strstr(out, "message 2 (try 1): ") != 0);
    out[0] = 0;
    r = mt7902_join("HavenNet", "short", line);
    ok("4b: a password under 8 characters is refused before anything is sent", r < 0 && strstr(out, "8 to 63 characters") != 0);


    /* ── v0.9.16: Wi-Fi for everyone ── */
    printf("\n  0.9.16: faster rates, new keys, leaving, losing the router\n");
    out[0] = 0; sim_data_fixed = sim_data_auto = 0; sim_txd_ok = 1;
    r = mt7902_join("HavenNet", "havenpass", line);
    ok("join again: connected", r == 0 && mt7902_connected() && !strcmp(mt7902_ssid(), "HavenNet"));
    ok("data goes at the card's own rates (no FIX_RATE); management and the handshake stay fixed",
       sim_data_auto > 0 && sim_data_fixed == 0 && sim_txd_ok);
    {   uint8_t pmk[32], want[32];
        wpa_pmk("havenpass", (const uint8_t *)"HavenNet", 8, want);
        ok("the network's PMK can be saved (the password itself is not kept)", mt7902_current_pmk(pmk) && !memcmp(pmk, want, 32)); }

    sim_g2_ok = -2; sim_keys = 0;
    sim_group1(1, 7, 0);
    mt7902_service(0);
    ok("group rekey: the new GTK (id 1) goes to the card on both entries", sim_gtk_id == 1 && sim_gtk_key[0] == 0x70 && (sim_keys & 6) == 6);
    ok("group rekey: 2/2 answered with a good MIC and the router's replay counter", sim_g2_ok == 7);
    ok("group rekey: the answer is encrypted (PROTECT_FRAME)", sim_g2_prot);
    sim_g2_ok = -2;
    sim_group1(2, 7, 0); mt7902_service(0);
    ok("group rekey: a replayed message 1/2 (same counter) is refused, no answer", sim_g2_ok == -2 && sim_gtk_id == 1);
    sim_group1(2, 8, 1); mt7902_service(0);
    ok("group rekey: a bad MIC is refused, no answer", sim_g2_ok == -2 && sim_gtk_id == 1);

    {   uint8_t old_tk[16]; memcpy(old_tk, sim_ptk_key, 16);
        sim_msg4_ok = 0; sim_m4_n = 0; sim_m2_prot = 0; sim_keys = 0;
        sim_ptk1(10);
        mt7902_service(0);              /* message 2 goes out, message 3 comes in */
        mt7902_service(0);              /* message 4, the new keys */
        ok("pairwise rekey: message 2 from the kept PMK, encrypted", sim_m2_prot && sim_msg2_ok);
        ok("pairwise rekey: message 4 with message 3's counter, encrypted", sim_msg4_ok && sim_m4_prot && sim_m4_n == 1);
        ok("pairwise rekey: the new TK goes to the card, and it is a new one",
           !memcmp(sim_ptk_key, sim_ptk + 32, 16) && memcmp(sim_ptk_key, old_tk, 16) && sim_last_key_id_ap == 0);
        ok("pairwise rekey: still connected", mt7902_connected()); }
    {   char so[4096]; strcpy(so, out); out[0] = 0;
        mt7902_status(line);
        ok("wifi status counts the new keys and says how the rate is chosen",
           strstr(out, "New keys from the router: 1 group, 1 pairwise (2 refused).") && strstr(out, "chosen by the card"));
        strcpy(out, so); }

    {   int n = 0; uint16_t why = 0;
        for (int i = 0; i < NOACK_FALLBACK; i++) { send_one(); sim_txs(g_txs_pid, 0); mt7902_service(0); }
        ok("16 data frames in a row not ACKed: back to the fixed rate", !mt7902_rate_auto() && g_rate_fell_back);
        sim_data_fixed = 0; send_one();
        ok("... and the next data frame goes at the fixed rate", sim_data_fixed == 1);
        for (int i = 0; i < NOACK_LOST; i++) { send_one(); sim_txs(g_txs_pid, 0); if (i % 8 == 7) n = mt7902_service(&why); if (n) break; }
        ok("48 more not ACKed: the connection is reported lost (no ACKs)", n == 1 && why == 0xfffe && !mt7902_connected());
        mt7902_set_rate_auto(1); }

    out[0] = 0; sim_unpinned = 0; sim_cfg_src = -1; sim_starec_removed = 0;
    r = mt7902_join("HavenNet", "havenpass", line);
    {   uint16_t why = 0;
        sim_deauth(7);
        int n = mt7902_service(&why);
        ok("deauthenticated by the router: lost, with its reason (7)", r == 0 && n == 1 && why == 7 && !mt7902_connected());
        ok("... the card's records for the router are taken down, nothing sent back", sim_starec_removed == 1 && sim_bss_active == 0);
        ok("... and the network stack lets go (address source back to fallback, NIC unpinned)", sim_cfg_src == 0 && sim_unpinned == 1);
        ok("... a send after that fails", send_one() < 0);
        ok("... and a second look reports nothing new", mt7902_service(&why) == 0); }

    r = mt7902_join("HavenNet", "havenpass", line);
    {   uint16_t why = 0;
        sim_beacon_loss();
        int n = mt7902_service(&why);
        ok("the firmware's beacon-loss event alone does not drop the connection", r == 0 && n == 0 && mt7902_connected());
        g_wrx++;                                     /* the router answered the ARP */
        for (int i = 0; i < 12 && !n; i++) n = mt7902_service(&why);
        ok("... and when the router still answers, it stays connected", n == 0 && mt7902_connected() && g_bcn_false == 1);
        for (int i = 0; i < 3; i++) mt7902_service(&why);   /* what was still on the way in */
        sim_beacon_loss(); sim_router_gone = 1;
        for (int i = 0; i < 12 && !n; i++) n = mt7902_service(&why);
        sim_router_gone = 0;
        ok("... but if nothing comes back for 8 asks: lost (beacons stopped)", n == 1 && why == 0xffff && !mt7902_connected()); }

    r = mt7902_join("HavenNet", "havenpass", line);
    {   /* v0.9.16: the HP at ten minutes -- everything ACKed, nothing back */
        uint16_t why = 0; int n = 0, i;
        for (i = 0; i < 40 && !n; i++) { g_wtx++; n = mt7902_service(&why); }
        ok("sending with nothing coming back for 20 s: lost (nothing came back)", r == 0 && n == 1 && why == 0xfffd && i >= 20); }

    r = mt7902_join("HavenNet", "havenpass", line);
    out[0] = 0; sim_deauth_seen = -1; sim_starec_removed = 0;
    ok("wifi disconnect: says so", r == 0 && mt7902_disconnect(line) == 0 && strstr(out, "Disconnected from HavenNet."));
    ok("wifi disconnect: deauthentication sent (reason 3, leaving), records taken down", sim_deauth_seen == 3 && sim_starec_removed == 1 && sim_bss_active == 0);
    out[0] = 0;
    ok("wifi disconnect when not connected: says so, fails", mt7902_disconnect(line) < 0 && strstr(out, "not connected"));

    {   uint8_t pmk[32];
        wpa_pmk("havenpass", (const uint8_t *)"HavenNet", 8, pmk);
        out[0] = 0;
        r = mt7902_join_pmk("HavenNet", pmk, line);
        ok("a saved network joins from its PMK, no PBKDF2", r == 0 && mt7902_connected() && !strstr(out, "PBKDF2"));
        out[0] = 0;
        r = mt7902_join("HavenNet", "havenpass", line);
        ok("joining while connected leaves first", r == 0 && strstr(out, "Leaving HavenNet first.")); }

    printf("\n  0.9.16: 802.11n\n");
    sim_ht_beacon = 1;
    mt7902_scan(line);
    out[0] = 0;
    r = mt7902_join("HavenNet", "havenpass", line);
    ok("a router with HT and WMM: the association asks for both", sim_assoc_ht && sim_assoc_wmm);
    ok("... it agrees: associated as 802.11n, connected", r == 0 && strstr(out, "Associated, AID 3, 802.11n.") && mt7902_link_fast());
    ok("... the station record carries STA_REC_HT (6 TLVs) and the network record GN", sim_starec_tlvs == 6 && (sim_bss_phymode & 0x08));
    sim_refuse_ht = 1; out[0] = 0;
    r = mt7902_join("HavenNet", "havenpass", line);
    ok("a router that refuses HT: tried again without it, connected as 802.11g",
       r == 0 && strstr(out, "Trying again without the 802.11n rates") && mt7902_connected() && !mt7902_link_fast());
    out[0] = 0;
    r = mt7902_join("HavenNet", "havenpass", line);
    ok("... and that router is not asked for HT again this boot", r == 0 && !sim_assoc_ht && !strstr(out, "Trying again"));
    mt7902_set_fast(0); sim_refuse_ht = 0;
    r = mt7902_join("HavenNet", "havenpass", line);
    ok("wifi fast off: no HT asked for", r == 0 && !sim_assoc_ht);
    mt7902_set_fast(1); sim_ht_beacon = 0;
    out[0] = 0; sim_bad_mic = 0;
    r = mt7902_join("HavenNet", "wrongpass1", line);
    ok("a wrong password is still a wrong password (no 802.11n retry)", r < 0 && !strstr(out, "Trying again"));

    /* ── 0.9.18.8: a router that does not answer gives the channel back,
       and the other router of the same name is tried ── */
    printf("\n  0.9.18.8: no answer, other routers, scan memory\n");
    mt7902_disconnect(line);
    r = mt7902_scan(line);
    {   int a0 = sim_roc_aborts, rm0 = sim_starec_removed;
        sim_router_gone = 1; out[0] = 0;
        r = mt7902_join("HavenNet", "havenpass", line);
        ok("no answer to authentication: fails, says so", r < 0 && strstr(out, "No answer to authentication"));
        ok("... the channel (ROC) is given back: UNI_ROC_ABORT, token 1", sim_roc_aborts == a0 + 1);
        ok("... and the station record is removed", sim_starec_removed > rm0);
        sim_router_gone = 0; }
    {   int a0 = sim_roc_aborts;
        sim_no_grant = 1; out[0] = 0;
        r = mt7902_join("HavenNet", "havenpass", line);
        ok("no ROC grant: nothing to give back", r < 0 && sim_roc_aborts == a0);
        sim_no_grant = 0; }
    {   /* a 5 GHz side of HavenNet at -60 dBm that never answers (the sim's router is only ...:01) */
        int n = g_nbss, a0 = sim_roc_aborts;
        g_bss[n] = g_bss[0]; g_bss[n].bssid[5] = 0x02; g_bss[n].ch = 36; g_bss[n].rssi = -60; g_nbss = n + 1;
        out[0] = 0;
        r = mt7902_join("HavenNet", "havenpass", line);
        ok("two routers named HavenNet: the 5 GHz one first (-60 dBm beats -48 at 2.4 GHz)", strstr(out, "10:20:30:40:50:02, channel 36") != 0);
        ok("... no answer there: the other one is tried and joined", r == 0 && strstr(out, "Trying the other HavenNet router: 10:20:30:40:50:01, channel 6") && mt7902_connected());
        ok("... the first router's channel was given back", sim_roc_aborts >= a0 + 1);
        mt7902_disconnect(line);
        g_bss[n].rssi = -75; out[0] = 0;
        r = mt7902_join("HavenNet", "havenpass", line);
        ok("a weak 5 GHz side (-75 dBm) comes after the strong 2.4 GHz one", r == 0 && strstr(out, "10:20:30:40:50:01, channel 6") && !strstr(out, "Trying the other"));
        mt7902_disconnect(line);
        g_nbss = n; }
    {   /* a router that refuses is an answer: no other router is tried */
        int n = g_nbss;
        g_bss[n] = g_bss[0]; g_bss[n].bssid[5] = 0x03; g_bss[n].rssi = -90; g_nbss = n + 1;
        sim_auth_status = 17; out[0] = 0;
        r = mt7902_join("HavenNet", "havenpass", line);
        ok("a refusal does not move on to the next router", r < 0 && strstr(out, "refused authentication") && !strstr(out, "Trying the other"));
        sim_auth_status = 0; g_nbss = n; }
    {   /* the scan memory */
        sim_now_ms = 1000000;
        r = mt7902_scan(line);
        int all = g_nbss;
        g_nbss = 1; out[0] = 0;
        int added = remember_scan(line);
        ok("networks heard by an earlier scan stay in the list for 2 minutes", added == all - 1 && g_nbss == all && strstr(out, "(heard 0 s ago)"));
        sim_now_ms += 121000; g_nbss = 1;
        added = remember_scan(line);
        ok("... and not after that", added == 0 && g_nbss == 1);
        r = mt7902_scan(line); }

    printf("\n%d/%d passed\n", total - fails, total);
    return fails != 0;
}

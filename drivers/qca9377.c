/* drivers/qca9377.c -- Qualcomm Atheros QCA9377 PCI Wi-Fi (v0.9.21.5).
 *
 * Kyan, 29 Dec 2026, with photos of JSplashh's Device Manager ("Qualcomm
 * Atheros QCA9377 Wireless Network Adapter"): "Pls support his wifi".
 *
 * The reference is Linux's ath10k driver (pci.c, ce.c, bmi.c, htc.c,
 * htt*.c, wmi-tlv.c, mac.c, core.c, hw.c, v6.12; ISC licence, copyright
 * Atheros, Qualcomm Atheros, The Linux Foundation and Qualcomm Innovation
 * Center: firmware/qualcomm/NOTICE.ath10k.txt). Each step below names the
 * Linux function it follows.
 *
 * This card is a computer of its own. In layers, from the wire up:
 *   CE    eight "copy engines": DMA rings between our memory and the card's
 *   BMI   the card's boot ROM, which takes board data and firmware
 *   HTC   once the firmware runs: message pipes with credits
 *   WMI   control messages (scan, join, keys), in little tagged records
 *   HTT   data frames, both ways
 *
 * What the chip does by itself: channel hopping during a scan, encryption
 * (CCMP and TKIP), retries, rates, putting frames back in order. What is
 * done here: the 802.11 authentication and association, the WPA2
 * handshake and rekeys (as drivers/mt7902.c and rtw8821cu.c do), and the
 * API that drivers/wlan.c chooses from.
 *
 * Less than Linux: 20 MHz channels, 802.11a/b/g/n (72 Mb/s at most), no
 * power saving, and the rings are polled instead of using interrupts.
 *
 * The firmware is linux-firmware's ath10k/QCA9377/hw1.0, unmodified, built
 * into the kernel: the laptop has no other network to fetch it with.
 *
 * Untested on hardware when written -- QEMU has no such card, and VMware
 * does not pass one through. JSplashh's `save dmesg` after `wifi start`
 * is the first real look, so every step says what it did. */
#include <stdint.h>
#include "../include/pci.h"
#include "../include/highfb.h"
#include "../include/klog.h"
#include "../include/string.h"
#include "../include/netdev.h"
#include "../third_party/bearssl/inc/bearssl_hash.h"
#include "../third_party/bearssl/inc/bearssl_hmac.h"

extern void sleep_ms(uint32_t ms);
extern void udelay(uint32_t us);
extern uint32_t entropy_u32(void);
extern uint32_t boot_ms(void);
extern void *kmalloc(size_t n);
extern void kfree(void *p);
extern void wpa_pmk(const char *pass, const uint8_t *ssid, uint32_t sl, uint8_t pmk[32]);   /* drivers/mt7902.c */
extern int  wpa_unwrap(const uint8_t kek[16], const uint8_t *c, uint32_t n, uint8_t *p);

typedef void (*line_fn)(const char *s);
static char g_l[200];
static line_fn g_line;
static void quiet_line(const char *s) { (void)s; }
/* a line of the boot log holds 71 characters: longer ones go on in the next */
static void to_log(int level, const char *s)
{
    char p[65]; int n;
    do {
        for (n = 0; n < 64 && s[n]; n++) { }
        if (s[n]) { int k = n; while (k > 30 && s[k] != ' ') k--; if (k > 30) n = k; }
        memcpy(p, s, (uint32_t)n); p[n] = 0;
        klog(level, "qca: %s", p);
        s += n;
    } while (*s);
}
static char g_ll[200];
#define SAY(...) do { klog_snprintf(g_l, sizeof g_l, __VA_ARGS__); if (g_line) g_line(g_l); to_log(KLOG_INFO, g_l); } while (0)
#define LOG(...) do { klog_snprintf(g_ll, sizeof g_ll, __VA_ARGS__); to_log(KLOG_INFO, g_ll); } while (0)
#define WARN(...) do { klog_snprintf(g_ll, sizeof g_ll, __VA_ARGS__); to_log(KLOG_WARN, g_ll); } while (0)

/* ── the firmware, built in ───────────────────────────────────────────── */
#ifndef QCA_TEST
__asm__(".section .rodata\n"
        ".balign 16\n.global qca_fw_start\nqca_fw_start:\n.incbin \"firmware/qualcomm/qca9377_firmware-6.bin\"\n.global qca_fw_end\nqca_fw_end:\n"
        ".balign 16\n.global qca_bd2_start\nqca_bd2_start:\n.incbin \"firmware/qualcomm/qca9377_board-2.bin\"\n.global qca_bd2_end\nqca_bd2_end:\n"
        ".balign 16\n.global qca_bd_start\nqca_bd_start:\n.incbin \"firmware/qualcomm/qca9377_board.bin\"\n.global qca_bd_end\nqca_bd_end:\n"
        ".previous\n");
extern const uint8_t qca_fw_start[], qca_fw_end[], qca_bd2_start[], qca_bd2_end[], qca_bd_start[], qca_bd_end[];
#define FW_DATA  qca_fw_start
#define FW_SIZE  ((uint32_t)(qca_fw_end - qca_fw_start))
#define BD2_DATA qca_bd2_start
#define BD2_SIZE ((uint32_t)(qca_bd2_end - qca_bd2_start))
#define BD_DATA  qca_bd_start
#define BD_SIZE  ((uint32_t)(qca_bd_end - qca_bd_start))
#else
extern const uint8_t *qca_test_fw, *qca_test_bd2, *qca_test_bd;
extern uint32_t qca_test_fw_size, qca_test_bd2_size, qca_test_bd_size;
#define FW_DATA  qca_test_fw
#define FW_SIZE  qca_test_fw_size
#define BD2_DATA qca_test_bd2
#define BD2_SIZE qca_test_bd2_size
#define BD_DATA  qca_test_bd
#define BD_SIZE  qca_test_bd_size
#endif
#define BOARD_SZ 8124u                    /* QCA9377_BOARD_DATA_SZ */

/* ── registers (hw.c: qca6174_regs, which the QCA9377 shares) ─────────── */
#define QCA_VID 0x168c
#define QCA_PID 0x0042
#define QCA_BAR_BYTES 0x200000u
#define RTC_SOC     0x00800u
#define RTC_WMAC    0x01000u
#define SOC_CORE    0x3a000u
#define PCIE_LOCAL  0x80000u
#define CE_BASE(i)  (0x34400u + 0x400u * (uint32_t)(i))
#define R_CHIP_ID       0x008f0u
#define R_FW_IND        0x3a028u          /* 1 crashed, 2 initialised */
#define R_RTC_STATE     (PCIE_LOCAL + 0x0)
#define R_SOC_WAKE      (PCIE_LOCAL + 0x4)
#define R_GLOBAL_RESET  (PCIE_LOCAL + 0x8)
#define R_CORE_CTRL     (SOC_CORE + 0x0)
#define R_INTR_ENABLE   (SOC_CORE + 0x8)
#define R_INTR_CLR      (SOC_CORE + 0x14)
#define R_CPU_ADDR_MSB  (SOC_CORE + 0x18)
#define R_RESET_CTRL    (RTC_SOC + 0x0)
#define R_LF_TIMER      (RTC_SOC + 0x50)
/* a copy engine's own registers */
#define CE_SR_BASE 0x00
#define CE_SR_SIZE 0x04
#define CE_DR_BASE 0x08
#define CE_DR_SIZE 0x0c
#define CE_CTRL1   0x10
#define CE_HOST_IE 0x2c
#define CE_MISC_IE 0x34
#define CE_SR_WIDX 0x3c
#define CE_DR_WIDX 0x40
#define CE_SR_RIDX 0x44
#define CE_DR_RIDX 0x48
#define CE_SR_WM   0x4c
#define CE_DR_WM   0x50

#ifndef QCA_TEST
static volatile uint8_t *g_bar;
static uint32_t rr(uint32_t a)             { return *(volatile uint32_t *)(g_bar + a); }
static void     wr(uint32_t a, uint32_t v) { *(volatile uint32_t *)(g_bar + a) = v; }
#else
uint32_t qca_test_rr(uint32_t a);
void     qca_test_wr(uint32_t a, uint32_t v);
#define rr qca_test_rr
#define wr qca_test_wr
#endif
#define MB() __asm__ volatile("" ::: "memory")
static uint32_t phys(const volatile void *p) { return (uint32_t)(uintptr_t)p; }

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, (uint16_t)v); put16(p + 2, (uint16_t)(v >> 16)); }

static int g_up, g_dead, g_have_card;
static uint16_t g_sub_v, g_sub_d; static uint32_t g_tgt_ver, g_chip_id;
static uint8_t g_mac[6];
static const char *mac_str(const uint8_t *m)
{
    static char s[4][18]; static int k;
    char *o = s[k = (k + 1) & 3];
    klog_snprintf(o, 18, "%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
    return o;
}
/* what the shell shows is what to do next, not only what broke */
static void crash_report(void);
static int alive(void)
{
    if (g_dead) return 0;
    uint32_t v = rr(R_FW_IND);
    if (v == 0xffffffffu) { g_dead = 1; WARN("the card no longer answers register reads"); }
    else if (v & 1) { g_dead = 2; WARN("the card's firmware crashed (indicator %x)", v); crash_report(); }
    return !g_dead;
}

/* ── copy engines (ce.c) ──────────────────────────────────────────────── */
typedef struct __attribute__((packed, aligned(4))) { uint32_t addr; uint16_t len, flags; } ced_t;
#define CE_GATHER 1
typedef struct { volatile ced_t *d; uint32_t n, wr, sw; } ring_t;
#define N_CE 8
static ring_t g_src[N_CE], g_dst[N_CE];
/* host side of pci_host_ce_config_wlan; the ring sizes are ours to choose */
#define CE1_N 256
#define CE2_N 128
#define CE3_N 32
#define CE4_N 512
static volatile ced_t r_s0[16] __attribute__((aligned(4096))), r_d1[CE1_N] __attribute__((aligned(4096))), r_d2[CE2_N] __attribute__((aligned(4096))),
    r_s3[CE3_N] __attribute__((aligned(4096))), r_s4[CE4_N] __attribute__((aligned(4096))), r_s7[2] __attribute__((aligned(64))), r_d7[2] __attribute__((aligned(64)));
static const struct { volatile ced_t *s; uint16_t sn; uint16_t smax; volatile ced_t *d; uint16_t dn; } CE_CFG[N_CE] = {
    { r_s0, 16, 256, 0, 0 },              /* 0: to the card, HTC control and BMI */
    { 0, 0, 2048, r_d1, CE1_N },          /* 1: from the card, HTC control and HTT */
    { 0, 0, 2048, r_d2, CE2_N },          /* 2: from the card, WMI */
    { r_s3, CE3_N, 2048, 0, 0 },          /* 3: to the card, WMI */
    { r_s4, CE4_N, 256, 0, 0 },           /* 4: to the card, HTT */
    { 0, 0, 0, 0, 0 }, { 0, 0, 0, 0, 0 },
    { r_s7, 2, 2048, r_d7, 2 },           /* 7: the window into the card's memory */
};
static void ce_init(void)                 /* ath10k_pci_init_pipes, with every interrupt off */
{
    for (int i = 0; i < N_CE; i++) {
        uint32_t b = CE_BASE(i);
        wr(b + CE_HOST_IE, rr(b + CE_HOST_IE) & ~0x1fu);
        wr(b + CE_MISC_IE, rr(b + CE_MISC_IE) & ~0x7e0u);
        if (CE_CFG[i].sn) {
            ring_t *r = &g_src[i];
            r->d = CE_CFG[i].s; r->n = CE_CFG[i].sn;
            for (uint32_t k = 0; k < r->n; k++) { r->d[k].addr = 0; r->d[k].len = 0; r->d[k].flags = 0; }
            r->sw = rr(b + CE_SR_RIDX) & (r->n - 1);
            r->wr = rr(b + CE_SR_WIDX) & (r->n - 1);
            wr(b + CE_SR_BASE, phys(r->d)); wr(b + CE_SR_SIZE, r->n);
            wr(b + CE_CTRL1, (rr(b + CE_CTRL1) & ~0x1ffffu) | CE_CFG[i].smax);   /* longest message, no byte swap */
            wr(b + CE_SR_WM, r->n);
        }
        if (CE_CFG[i].dn) {
            ring_t *r = &g_dst[i];
            r->d = CE_CFG[i].d; r->n = CE_CFG[i].dn;
            for (uint32_t k = 0; k < r->n; k++) { r->d[k].addr = 0; r->d[k].len = 0; r->d[k].flags = 0; }
            r->sw = rr(b + CE_DR_RIDX) & (r->n - 1);
            r->wr = rr(b + CE_DR_WIDX) & (r->n - 1);
            wr(b + CE_DR_BASE, phys(r->d)); wr(b + CE_DR_SIZE, r->n);
            wr(b + CE_CTRL1, rr(b + CE_CTRL1) & ~0x20000u);
            wr(b + CE_DR_WM, r->n);
        }
    }
}
static int ce_room(int i) { ring_t *r = &g_src[i]; return (int)((r->sw - r->wr - 1) & (r->n - 1)); }
static void ce_send(int i, uint32_t addr, uint32_t len, uint16_t meta, int gather)
{
    ring_t *r = &g_src[i];
    r->d[r->wr].addr = addr; r->d[r->wr].len = (uint16_t)len;
    r->d[r->wr].flags = (uint16_t)((meta << 2) | (gather ? CE_GATHER : 0));
    r->wr = (r->wr + 1) & (r->n - 1);
    MB();
    if (!gather) wr(CE_BASE(i) + CE_SR_WIDX, r->wr);
}
static void ce_reap(int i)                /* what the card has finished reading */
{
    uint32_t v = rr(CE_BASE(i) + CE_SR_RIDX);
    if (v != 0xffffffffu) g_src[i].sw = v & (g_src[i].n - 1);
}
static int ce_sent_all(int i) { ce_reap(i); return g_src[i].sw == g_src[i].wr; }
static void ce_post(int i, uint32_t addr)
{
    ring_t *r = &g_dst[i];
    r->d[r->wr].addr = addr; r->d[r->wr].len = 0; r->d[r->wr].flags = 0;
    r->wr = (r->wr + 1) & (r->n - 1);
    MB();
    wr(CE_BASE(i) + CE_DR_WIDX, r->wr);
}
static int ce_recv(int i, uint32_t *addr, uint32_t *len)
{
    ring_t *r = &g_dst[i];
    if (r->sw == r->wr) return 0;
    volatile ced_t *d = &r->d[r->sw];
    uint32_t n = d->len;
    if (!n) return 0;
    MB();
    *addr = d->addr; *len = n;
    d->len = 0;
    r->sw = (r->sw + 1) & (r->n - 1);
    return 1;
}

/* ── the card's memory, through CE 7 (ath10k_pci_diag_*) ──────────────── */
static uint8_t g_diag[2048] __attribute__((aligned(4096)));
static uint32_t ce_addr(uint32_t a)       /* ath10k_pci_qca6174_targ_cpu_to_ce_addr */
{
    return ((rr(R_CORE_CTRL) & 0x7ff) << 21) | (a >= 0x100000 ? 0x100000 : 0) | (a & 0xfffff);
}
static int diag_wait(int recv, uint32_t want, uint32_t len)
{
    for (int i = 0; i < 1000; i++) {
        if (!recv) { if (ce_sent_all(7)) return 0; }
        else {
            uint32_t a, n;
            if (ce_recv(7, &a, &n)) return a == want && n == len ? 0 : -1;
        }
        udelay(i < 200 ? 5 : 50);
    }
    return -1;
}
static int diag(uint32_t addr, void *buf, uint32_t n, int write)
{
    uint32_t a = ce_addr(addr); uint8_t *p = (uint8_t *)buf;
    while (n) {
        uint32_t k = n > sizeof g_diag ? (uint32_t)sizeof g_diag : n, dst = write ? a : phys(g_diag);
        if (write) memcpy(g_diag, p, k);
        ce_post(7, dst);
        ce_send(7, write ? phys(g_diag) : a, k, 0, 0);
        if (diag_wait(0, 0, 0) || diag_wait(1, dst, k)) { WARN("the memory window failed at %x (%s)", addr, write ? "write" : "read"); return -1; }
        if (!write) memcpy(p, g_diag, k);
        a += k; p += k; n -= k;
    }
    return 0;
}
static int diag_r32(uint32_t a, uint32_t *v) { uint8_t b[4]; if (diag(a, b, 4, 0)) return -1; *v = le32(b); return 0; }
static int diag_w32(uint32_t a, uint32_t v)  { uint8_t b[4]; put32(b, v); return diag(a, b, 4, 1); }

/* the "host interest" block at a fixed address: how ROM and driver meet */
#define HI(o) (0x400800u + (o))
#define HI_APP_HOST   0x00
#define HI_FAILURE    0x04
#define HI_OPTION     0x10
#define HI_SERIAL     0x14
#define HI_BE         0x44
#define HI_BOARD      0x54
#define HI_BOARD_INIT 0x58
#define HI_BOARD_EXT  0xac
#define HI_BOARD_EXTC 0xb0
#define HI_UART_PWR   0xbc
#define HI_OPTION2    0xcc
#define HI_INTERCONN  0xf8
#define HI_EARLY      0x100
#define HI_FW_SWAP    0x104

static void crash_report(void)            /* ath10k_pci_dump_registers */
{
    static uint8_t b[240]; uint32_t at;
    if (diag_r32(HI(HI_FAILURE), &at) || !at || diag(at, b, sizeof b, 0)) { WARN("no crash record could be read"); return; }
    for (int i = 0; i < 60; i += 4)
        WARN("crash [%02d] %08x %08x %08x %08x", i, le32(b + 4 * i), le32(b + 4 * i + 4), le32(b + 4 * i + 8), le32(b + 4 * i + 12));
}

/* ── power and reset (ath10k_pci_qca6174_chip_reset) ──────────────────── */
static int wake(void)
{
    wr(R_SOC_WAKE, 1);                    /* and it stays: no power saving here */
    for (int i = 0; i < 1000; i++) { if ((rr(R_RTC_STATE) & 7) == 3) return 0; udelay(50); }
    return -1;
}
static int wait_init(const char *when)
{
    uint32_t v = 0, t0 = boot_ms();
    do {
        v = rr(R_FW_IND);
        if (v != 0xffffffffu && (v & 3)) break;
        sleep_ms(10);
    } while (boot_ms() - t0 < 3000);
    wr(R_INTR_ENABLE, 0); wr(R_INTR_CLR, 0x400 | 0x7f800);
    wr(R_CORE_CTRL, rr(R_CORE_CTRL) & ~0x800u);
    if (v == 0xffffffffu) { SAY("The card stopped answering %s.", when); return -1; }
    if (v & 1) { SAY("The card reported a crash %s (indicator %x).", when, v); return -1; }
    if (!(v & 2)) { SAY("The card did not come up %s (indicator %x after 3 s).", when, v); return -1; }
    LOG("card ready %s (%u ms)", when, boot_ms() - t0);
    return 0;
}
static void cpu_warm_reset(void)
{
    wr(R_FW_IND, 0);
    wr(R_RESET_CTRL, rr(R_RESET_CTRL) | 0x40);
}
static int chip_reset(void)
{
    uint32_t v = rr(R_GLOBAL_RESET);
    wr(R_GLOBAL_RESET, v | 1); sleep_ms(20);
    wr(R_GLOBAL_RESET, v & ~1u); sleep_ms(20);
    if (wake()) { SAY("The card did not wake up after its reset (state %x).", rr(R_RTC_STATE)); return -1; }
    if (wait_init("after the cold reset")) return -1;
    /* ath10k_pci_warm_reset. The serial-port reset in it has an empty mask on this chip. */
    sleep_ms(20);
    cpu_warm_reset(); ce_init();
    wait_init("after the first warm reset");              /* Linux does not mind this one failing */
    wr(R_LF_TIMER, rr(R_LF_TIMER) & ~4u);
    v = rr(R_RESET_CTRL);
    wr(R_RESET_CTRL, v | 1); sleep_ms(10); wr(R_RESET_CTRL, v & ~1u);
    cpu_warm_reset(); ce_init();
    return wait_init("after the second warm reset");
}

/* which engine carries what: pci_target_ce_config_wlan and
   pci_target_service_to_ce_map_wlan, with HTT answers moved to CE 1
   (ath10k_pci_override_ce_config) */
static const uint32_t PIPES[7][6] = {
    { 0, 2, 32, 256, 0, 0 }, { 1, 1, 32, 2048, 0, 0 }, { 2, 1, 64, 2048, 0, 0 }, { 3, 2, 32, 2048, 0, 0 },
    { 4, 2, 256, 256, 0, 0 }, { 5, 2, 32, 2048, 0, 0 }, { 6, 3, 32, 4096, 0, 0 },
};
static const uint32_t SVC_MAP[17][3] = {
    { 0x104, 2, 3 }, { 0x104, 1, 2 }, { 0x102, 2, 3 }, { 0x102, 1, 2 }, { 0x101, 2, 3 }, { 0x101, 1, 2 }, { 0x103, 2, 3 }, { 0x103, 1, 2 },
    { 0x100, 2, 3 }, { 0x100, 1, 2 }, { 0x001, 2, 0 }, { 0x001, 1, 1 }, { 0xfe00, 2, 0 }, { 0xfe00, 1, 1 }, { 0x300, 2, 4 }, { 0x300, 1, 1 }, { 0, 0, 0 },
};
static int init_config(void)              /* ath10k_pci_init_config */
{
    uint32_t st, a, v;
    if (diag_r32(HI(HI_INTERCONN), &st) || !st) { SAY("The card's memory window does not work (no PCIe state address)."); return -1; }
    if (diag_r32(st, &a) || !a || diag(a, (void *)(uintptr_t)PIPES, sizeof PIPES, 1)) goto bad;
    if (diag_r32(st + 4, &a) || !a || diag(a, (void *)(uintptr_t)SVC_MAP, sizeof SVC_MAP, 1)) goto bad;
    if (diag_r32(st + 0x20, &v) || diag_w32(st + 0x20, v & ~1u)) goto bad;              /* no L1 */
    if (diag_r32(HI(HI_EARLY), &v) || diag_w32(HI(HI_EARLY), v | 0x6d8a0000u | 9)) goto bad;
    if (diag_r32(HI(HI_OPTION2), &v) || diag_w32(HI(HI_OPTION2), v | 0x10)) goto bad;   /* early config done */
    return 0;
bad:
    SAY("The card did not take its pipe configuration.");
    return -1;
}

/* ── BMI: the boot ROM (bmi.c) ────────────────────────────────────────── */
static uint8_t g_btx[256] __attribute__((aligned(64))), g_brx[256 + 64] __attribute__((aligned(64)));
static int g_bmi_done;
static int bmi(uint32_t n, uint8_t *resp, uint32_t rn)
{
    uint32_t a = 0, got = 0, t0 = boot_ms(); int sent = 0, spins = 0;
    if (g_bmi_done) return -1;
    if (rn) { memset(g_brx, 0, sizeof g_brx); ce_post(1, phys(g_brx)); }
    ce_send(0, phys(g_btx), n, 0x3fff, 0);
    for (;;) {
        if (!sent) sent = ce_sent_all(0);
        if (rn && !got && !ce_recv(1, &a, &got)) got = 0;
        if (sent && (!rn || got)) break;
        if (boot_ms() - t0 > 3000) { WARN("boot ROM: command %u got no answer", le32(g_btx)); return -1; }
        if (++spins < 2000) udelay(2); else sleep_ms(1);
    }
    if (rn) { if (got < rn) { WARN("boot ROM: short answer, %u of %u bytes", got, rn); return -1; } memcpy(resp, g_brx, rn); }
    return 0;
}
static int bmi1(uint32_t cmd, uint32_t a)             { put32(g_btx, cmd); put32(g_btx + 4, a); return bmi(8, 0, 0); }
static int bmi_r32(uint32_t cmd, uint32_t a, uint32_t *v)
{
    uint8_t b[4];
    put32(g_btx, cmd); put32(g_btx + 4, a);
    if (cmd == 2) put32(g_btx + 8, 4);
    if (bmi(cmd == 2 ? 12 : 8, b, 4)) return -1;
    *v = le32(b); return 0;
}
static int bmi_write(uint32_t a, const uint8_t *p, uint32_t n)
{
    while (n) {
        uint32_t k = n > 244 ? 244 : n, up = (k + 3) & ~3u;
        put32(g_btx, 3); put32(g_btx + 4, a); put32(g_btx + 8, up);
        memset(g_btx + 12, 0, up); memcpy(g_btx + 12, p, k);
        if (bmi(12 + up, 0, 0)) return -1;
        a += k; p += k; n -= k;
    }
    return 0;
}
static int bmi_w32(uint32_t a, uint32_t v)            { uint8_t b[4]; put32(b, v); return bmi_write(a, b, 4); }
static int soc_r(uint32_t a, uint32_t *v)             { return bmi_r32(6, a, v); }
static int soc_w(uint32_t a, uint32_t v)              { put32(g_btx, 7); put32(g_btx + 4, a); put32(g_btx + 8, v); return bmi(12, 0, 0); }
static int bmi_fast(uint32_t a, const uint8_t *p, uint32_t n)   /* ath10k_bmi_fast_download */
{
    if (bmi1(13, a)) return -1;
    while (n) {
        uint32_t k = n > 248 ? 248 : n, up = (k + 3) & ~3u;
        put32(g_btx, 14); put32(g_btx + 4, up);
        memset(g_btx + 8, 0, up); memcpy(g_btx + 8, p, k);
        if (bmi(8 + up, 0, 0)) return -1;
        p += k; n -= k;
    }
    return bmi1(13, 0);                   /* flushes the card's caches */
}

/* ath10k_hw_qca6174_enable_pll_clock: "do not refactor". The order is Linux's. */
static const struct { uint32_t div, rnfrac, settle, refdiv, outdiv; } CLK[8] = {
    { 0xe, 0x2aaa8, 2400, 0, 1 }, { 0x24, 0x2aaa8, 960, 0, 1 }, { 0x1d, 0x15551, 1200, 0, 1 }, { 0x1b, 0x4ec4, 1300, 0, 1 },
    { 0x12, 0x34b49, 1870, 0, 1 }, { 0x12, 0x15551, 1920, 0, 1 }, { 0x12, 0x26665, 2000, 0, 1 }, { 0x1b, 0x4ec4, 2600, 0, 1 },
};
static int pll_settled(void)
{
    uint32_t v;
    for (int i = 0; i < 20000; i++) { if (soc_r(RTC_WMAC + 0x244, &v)) return -1; if (!(v & 0x20)) return 0; udelay(10); }
    return -1;
}
static int enable_pll(void)
{
    uint32_t v; int k;
    if (soc_r(RTC_SOC + 0x32c, &v)) return -1;
    k = (int)((v >> 8) & 7);
    LOG("reference clock %d of 0-7", k);
    if (soc_r(RTC_SOC + 0x2f4, &v) || soc_w(RTC_SOC + 0x2f4, (v & ~0x1fffffu) | CLK[k].rnfrac | CLK[k].outdiv << 18)) return -1;
    if (soc_r(RTC_WMAC + 0x18, &v) || soc_w(RTC_WMAC + 0x18, (v & ~0x7ffu) | (CLK[k].settle & 0x7ff))) return -1;
    if (soc_r(RTC_SOC + 0x114, &v) || soc_w(RTC_SOC + 0x114, (v & ~7u) | 1)) return -1;
    if (bmi_w32(0x404028, 1)) return -1;
    if (soc_r(RTC_WMAC + 0x14, &v) || soc_w(RTC_WMAC + 0x14, v | CLK[k].refdiv << 10 | CLK[k].div | 1u << 18)) return -1;
    if (pll_settled()) return -1;
    if (soc_r(RTC_WMAC + 0x14, &v) || soc_w(RTC_WMAC + 0x14, v & ~0x10000u)) return -1;
    if (pll_settled()) return -1;
    if (soc_r(RTC_SOC + 0x20, &v) || soc_w(RTC_SOC + 0x20, (v & ~3u) | 1)) return -1;
    if (soc_r(RTC_WMAC + 0x14, &v) || soc_w(RTC_WMAC + 0x14, v & ~0x40000u)) return -1;
    return bmi_w32(0x404020, 1) || bmi_w32(0x404024, 176000000) ? -1 : 0;
}

/* ── the firmware files (ath10k_core_fetch_firmware_api_n) ────────────── */
static const uint8_t *fw_part(uint32_t want, uint32_t *len)
{
    static const char magic[] = "QCA-ATH10K";
    const uint8_t *p = FW_DATA, *e = p + FW_SIZE;
    if (FW_SIZE < 20 || memcmp(p, magic, sizeof magic)) return 0;
    for (p += 12; p + 8 <= e; ) {
        uint32_t id = le32(p), n = le32(p + 4);
        p += 8;
        if (n > (uint32_t)(e - p)) return 0;
        if (id == want) { *len = n; return p; }
        p += (n + 3) & ~3u;
    }
    return 0;
}
/* board-2.bin: one calibration table per laptop maker, found by the card's
   PCI subsystem numbers; board.bin when this one is not listed */
static const uint8_t *board_part(const char **how)
{
    static const char magic[] = "QCA-ATH10K-BOARD";
    static char want[96];
    const uint8_t *p = BD2_DATA, *e = p + BD2_SIZE;
    klog_snprintf(want, sizeof want, "bus=pci,vendor=168c,device=0042,subsystem-vendor=%04x,subsystem-device=%04x", (uint32_t)g_sub_v, (uint32_t)g_sub_d);
    uint32_t wl = (uint32_t)strlen(want);
    for (char *c = want; *c; c++) if (*c >= 'A' && *c <= 'F') *c = (char)(*c + 32);      /* klog_snprintf() writes hex in capitals, the file has none */
    if (BD2_SIZE > 28 && !memcmp(p, magic, sizeof magic))
        for (p += 20; p + 8 <= e; ) {
            uint32_t id = le32(p), n = le32(p + 4); int hit = 0;
            p += 8;
            if (n > (uint32_t)(e - p)) break;
            const uint8_t *q = p, *qe = p + n;
            while (id == 0 && q + 8 <= qe) {
                uint32_t sid = le32(q), sn = le32(q + 4);
                q += 8;
                if (sn > (uint32_t)(qe - q)) break;
                if (sid == 0 && sn == wl && !memcmp(q, want, wl)) hit = 1;
                if (sid == 1 && hit && sn == BOARD_SZ) { *how = "its own"; return q; }
                q += (sn + 3) & ~3u;
            }
            p += (n + 3) & ~3u;
        }
    *how = "the general";
    return BD_SIZE == BOARD_SZ ? BD_DATA : 0;
}
#define SGMT 0x544d4753u
static int fw_by_diag(const uint8_t *p, uint32_t n)      /* ath10k_hw_diag_fast_download */
{
    if (n < 8 || le32(p) != SGMT || le32(p + 4)) return -1;
    p += 8; n -= 8;
    while (n >= 8) {
        uint32_t a = le32(p), l = le32(p + 4);
        p += 8; n -= 8;
        if (l == 0xffffffffu) return 0;
        if (l == 0xfffffffdu) { if (bmi1(5, a)) return -1; continue; }      /* where to begin */
        if (l > n) return -1;
        for (uint32_t o = 0; o < l; ) {
            /* the window shows 1 MB at a time; above the first DRAM MB it is moved */
            uint32_t at = a + o, k = l - o, left = 0x100000 - (at & 0xfffff);
            if (k > left) k = left;
            if (at >= 0x500000) { wr(R_CPU_ADDR_MSB, (at >> 20) & 0xf); (void)rr(R_CPU_ADDR_MSB); }
            int rc = diag(at, (void *)(uintptr_t)(p + o), k, 1);
            if (at >= 0x500000) { wr(R_CPU_ADDR_MSB, 4); (void)rr(R_CPU_ADDR_MSB); }
            if (rc) return -1;
            o += k;
        }
        p += l; n -= l;
    }
    return -1;
}
static int load_firmware(void)
{
    uint8_t ti[12]; uint32_t v, otp_n = 0, fw_n = 0; const char *how;
    const uint8_t *otp = fw_part(4, &otp_n), *fw = fw_part(3, &fw_n), *bd = board_part(&how);
    if (!otp || !fw || !bd) { SAY("The built-in firmware is damaged."); return -1; }
    g_bmi_done = 0;
    put32(g_btx, 8);
    if (bmi(4, ti, 12)) { SAY("The card's boot ROM does not answer."); return -1; }
    g_tgt_ver = le32(ti + 4);
    LOG("target version %08x type %x, chip id %08x", g_tgt_ver, le32(ti + 8), g_chip_id);
    if (g_tgt_ver != 0x05020000 && g_tgt_ver != 0x05020001) { SAY("This card reports version %08x, which is not a QCA9377 this driver knows.", g_tgt_ver); return -1; }
    int v11 = g_tgt_ver == 0x05020001;
    if (v11 && enable_pll()) { WARN("the fast clock did not start (carrying on, as Linux does)"); }
    /* ath10k_init_configure_target */
    if (bmi_w32(HI(HI_APP_HOST), 2) || bmi_r32(2, HI(HI_OPTION), &v) || bmi_w32(HI(HI_OPTION), v | 1u << 9 | 2u << 12 | 1u << 3) ||
        bmi_w32(HI(HI_BE), 0) || bmi_w32(HI(HI_FW_SWAP), 0) || bmi_w32(HI(HI_UART_PWR), QCA_PID)) { SAY("The boot ROM refused its settings."); return -1; }
    /* ath10k_download_board_data */
    if (bmi_r32(2, HI(HI_BOARD_EXT), &v)) return -1;
    if (v && bmi_w32(HI(HI_BOARD_EXTC), 1)) return -1;
    if (bmi_r32(2, HI(HI_BOARD), &v) || !v || bmi_write(v, bd, BOARD_SZ) || bmi_w32(HI(HI_BOARD_INIT), 1)) { SAY("The calibration table did not load."); return -1; }
    LOG("calibration table for %04x:%04x: %s", (uint32_t)g_sub_v, (uint32_t)g_sub_d, how);
    /* ath10k_download_and_run_otp: a small program that reads the card's fuses */
    if (bmi_fast(0x1234, otp, otp_n)) { SAY("The setup program did not load."); return -1; }
    put32(g_btx, 4); put32(g_btx + 4, 0x1234); put32(g_btx + 8, 0);
    if (bmi(12, ti, 4)) { SAY("The setup program did not finish."); return -1; }
    LOG("setup program result %x", le32(ti));
    uint32_t t0 = boot_ms(); int fast = v11 && !fw_by_diag(fw, fw_n);
    if (!fast) {
        if (v11) WARN("the quick way to load firmware failed; using the slow one");
        if (bmi_fast(0x1234, fw, fw_n)) { SAY("The firmware did not load."); return -1; }
    }
    LOG("firmware loaded, %u bytes in %u ms (%s)", fw_n, boot_ms() - t0, fast ? "memory window" : "boot ROM");
    if (bmi_w32(HI(HI_SERIAL), 0)) return -1;
    return 0;
}

/* ── buffers ──────────────────────────────────────────────────────────── */
/* taken once, the first time the card starts, and kept: a card whose start
   failed half way may still be writing into them */
#define RXR_N    1024u                    /* entries in the data receive ring */
#define RXB_N    511u                     /* buffers in it: always under half (htt_rx.c) */
#define RXB_SZ   2048u
#define TXD_N    128u
#define CEB_SZ   2048u
#define WQ_N     256
static uint8_t *g_mem1, *g_mem2, *g_rxb, *g_cmd3; static uint32_t g_rxb_pa;
static uint32_t *g_rxr;                   /* the ring: physical addresses */
static volatile uint32_t *g_rx_alloc;     /* where we have filled it to; the card reads this */
static uint8_t *g_txf, *g_txb;            /* data frames out, and their descriptors */
static uint8_t *g_mgf;                    /* management frames out */
static uint8_t (*g_wq)[1536]; static uint16_t g_wql[WQ_N];
static uint8_t *align_up(uint8_t *p, uint32_t a) { return (uint8_t *)(((uintptr_t)p + a - 1) & ~(uintptr_t)(a - 1)); }
#define MGF_N 8u
#define MG_ID 512u                        /* management frames' numbers, apart from data's */
static int buffers(void)
{
    if (g_mem1 && g_mem2) return 0;
    uint32_t ceb = (CE1_N + CE2_N) * CEB_SZ;
    uint32_t n1 = RXB_N * RXB_SZ + ceb + 4096;
    uint32_t n2 = CE3_N * CEB_SZ + RXR_N * 4 + 4096 + TXD_N * (2048 + 128) + MGF_N * 512 + WQ_N * 1536 + 64 + 8192;
    if (!g_mem1) g_mem1 = (uint8_t *)kmalloc(n1);
    if (!g_mem2) g_mem2 = (uint8_t *)kmalloc(n2);
    if (!g_mem1 || !g_mem2 || (uint64_t)(uintptr_t)g_mem1 + n1 > 0xffffffffull || (uint64_t)(uintptr_t)g_mem2 + n2 > 0xffffffffull) {
        SAY("Not enough memory for the Wi-Fi card's buffers (%u KB).", (n1 + n2) / 1024);
        if (g_mem1) kfree(g_mem1);
        if (g_mem2) kfree(g_mem2);
        g_mem1 = g_mem2 = 0;
        return -1;
    }
    memset(g_mem1, 0, n1); memset(g_mem2, 0, n2);
    uint8_t *p = align_up(g_mem1, 2048);
    g_rxb = p; g_rxb_pa = phys(p);
    p = align_up(g_mem2, 4096);
    g_rxr = (uint32_t *)(void *)p; p += RXR_N * 4;
    g_rx_alloc = (volatile uint32_t *)(void *)p; p += 64;
    p = align_up(p, 2048);
    g_cmd3 = p; p += CE3_N * CEB_SZ;
    g_txf = p; p += TXD_N * 2048;
    g_txb = p; p += TXD_N * 128;
    g_mgf = p; p += MGF_N * 512;
    g_wq = (uint8_t (*)[1536])(void *)p;
    return 0;
}
static uint8_t *ceb(int i, uint32_t k) { return g_rxb + (RXB_N + (i == 2 ? CE1_N : 0) + k) * RXB_SZ; }

/* ── HTC (htc.c) ──────────────────────────────────────────────────────── */
static int g_htc_ready, g_conn_done, g_conn_status; static uint32_t g_credit_n, g_credit_sz, g_credits;
static uint8_t g_conn_eid, g_ep_wmi, g_ep_htt, g_seq[16];
static uint32_t g_wmi_ev, g_htt_ev, g_odd;
static void poll(void);
static int wait_for(volatile int *flag, uint32_t ms)
{
    uint32_t t0 = boot_ms(), n = 0;
    for (;;) {
        poll();
        if (*flag) return 0;
        if (g_dead || boot_ms() - t0 >= ms) return -1;
        if (!(++n & 63) && !alive()) return -1;
        sleep_ms(1);
    }
}
static void pump(uint32_t ms) { volatile int never = 0; wait_for(&never, ms); }
static void htc_hdr(uint8_t *h, uint8_t eid, uint8_t flags, uint32_t len, uint8_t seq)
{
    h[0] = eid; h[1] = flags; put16(h + 2, (uint16_t)len); h[4] = 0; h[5] = seq; h[6] = h[7] = 0;
}
static uint8_t g_ctl[8][64] __attribute__((aligned(64))); static uint32_t g_ctl_k;
static int htc_ctl(const uint8_t *m, uint32_t n)          /* endpoint 0, on CE 0 */
{
    uint8_t *b = g_ctl[g_ctl_k++ & 7];
    htc_hdr(b, 0, 0, n, g_seq[0]++);
    memcpy(b + 8, m, n);
    ce_reap(0);
    if (ce_room(0) < 1) return -1;
    ce_send(0, phys(b), 8 + n, 0, 0);
    return 0;
}
static int htc_connect(uint16_t svc, uint16_t flags, uint8_t *eid)      /* ath10k_htc_connect_service */
{
    uint8_t m[8];
    put16(m, 2); put16(m + 2, svc); put16(m + 4, flags); m[6] = m[7] = 0;
    g_conn_done = 0;
    if (htc_ctl(m, 8) || wait_for(&g_conn_done, 2000)) { SAY("The firmware did not answer when asked for service %x.", (uint32_t)svc); return -1; }
    if (g_conn_status) { SAY("The firmware refused service %x (status %d).", (uint32_t)svc, g_conn_status); return -1; }
    *eid = g_conn_eid;
    return 0;
}
static void htt_rx(const uint8_t *p, uint32_t n);
static void wmi_rx(const uint8_t *p, uint32_t n);
static void htc_rx(const uint8_t *b, uint32_t n)
{
    if (n < 8) { g_odd++; return; }
    uint32_t eid = b[0], len = le16(b + 2), tl = (b[1] & 2) ? b[4] : 0;
    const uint8_t *p = b + 8;
    if (len > n - 8 || tl > len) { g_odd++; return; }
    for (const uint8_t *t = p + len - tl, *e = p + len; t + 4 <= e; ) {       /* records at the end: credits given back */
        uint32_t id = t[0], l = t[1];
        t += 4;
        if (l > (uint32_t)(e - t)) break;
        if (id == 1) for (uint32_t k = 0; k + 4 <= l; k += 4) if (t[k] == g_ep_wmi) g_credits += t[k + 1];
        t += l;
    }
    len -= tl;
    if (!len) return;
    if (eid == 0) {
        uint32_t id = len >= 2 ? le16(p) : 0;
        if (id == 1 && len >= 7) { g_credit_n = le16(p + 2); g_credit_sz = le16(p + 4); g_htc_ready = 1; }
        else if (id == 3 && len >= 8) { g_conn_status = p[4]; g_conn_eid = p[5]; g_conn_done = 1; }
        return;
    }
    if (eid == g_ep_wmi) { g_wmi_ev++; wmi_rx(p, len); }
    else if (eid == g_ep_htt) { g_htt_ev++; htt_rx(p, len); }
    else g_odd++;
}
static int g_polling;
static void rx_flush(void);
static void poll(void)                    /* everything the card has for us */
{
    uint32_t a, n;
    if (g_polling || !g_mem1) return;     /* another task is already at it */
    g_polling = 1;
    for (int i = 1; i <= 2; i++)
        for (int k = 0; k < 256 && ce_recv(i, &a, &n); k++) {
            htc_rx((const uint8_t *)(uintptr_t)a, n);
            ce_post(i, a);
        }
    rx_flush();
    g_polling = 0;
}

/* ── WMI: commands and events in tagged records (wmi-tlv.c) ───────────── */
static uint8_t g_wb[2000]; static uint32_t g_wo;
static void cmd(uint32_t id) { memset(g_wb, 0, sizeof g_wb); put32(g_wb, id); g_wo = 4; }
static uint8_t *tlv(uint16_t tag, uint32_t len)
{
    uint8_t *p = g_wb + g_wo;
    if (g_wo + 4 + len > sizeof g_wb) { g_wo = sizeof g_wb + 1; return g_wb + 4; }
    put16(p, (uint16_t)len); put16(p + 2, tag);
    g_wo += 4 + len;
    return p + 4;
}
static int cmd_send(void)
{
    uint32_t need = (8 + g_wo + g_credit_sz - 1) / g_credit_sz, t0 = boot_ms();
    if (g_wo > sizeof g_wb) { WARN("command %x is too long", le32(g_wb)); return -1; }
    for (;;) {
        ce_reap(3);
        if (g_credits >= need && ce_room(3) > 1) break;
        poll();
        if (g_dead || boot_ms() - t0 > 3000 || !alive()) { WARN("command %x could not be sent (%u credits, %u needed)", le32(g_wb), g_credits, need); return -1; }
        sleep_ms(1);
    }
    g_credits -= need;
    uint8_t *b = g_cmd3 + g_src[3].wr * CEB_SZ;
    htc_hdr(b, g_ep_wmi, 1, g_wo, g_seq[g_ep_wmi & 15]++);        /* 1: tell us about credits */
    memcpy(b + 8, g_wb, g_wo);
    ce_send(3, phys(b), 8 + g_wo, g_ep_wmi, 0);
    return 0;
}
/* the common shape: one record of 32-bit words */
static int cmd_words(uint32_t id, uint16_t tag, const uint32_t *w, uint32_t n)
{
    cmd(id);
    uint8_t *p = tlv(tag, 4 * n);
    for (uint32_t i = 0; i < n; i++) put32(p + 4 * i, w[i]);
    return cmd_send();
}
#define WORDS(id, tag, ...) cmd_words(id, tag, (const uint32_t[]){ __VA_ARGS__ }, sizeof((const uint32_t[]){ __VA_ARGS__ }) / 4)
static uint32_t mac_lo(const uint8_t *m) { return le32(m); }
static uint32_t mac_hi(const uint8_t *m) { return le16(m + 4); }
static int pdev_param(uint32_t id, uint32_t v) { return WORDS(0x4003, 82, 0, id, v); }
static int vdev_param(uint32_t id, uint32_t v) { return WORDS(0x5008, 95, 0, id, v); }

static const uint8_t *ev_tlv(const uint8_t *p, uint32_t n, uint16_t tag, int nth, uint32_t *len)
{
    for (uint32_t o = 0; o + 4 <= n; ) {
        uint32_t l = le16(p + o), t = le16(p + o + 2);
        o += 4;
        if (l > n - o) return 0;
        if (t == tag && nth-- == 0) { *len = l; return p + o; }
        o += l;
    }
    return 0;
}
static uint32_t g_svc[8]; static int g_svc_ready, g_wmi_ready, g_wmi_status, g_echo;
static uint32_t g_ht_cap, g_eeprom_rd, g_abi[6], g_fw_build; static uint32_t g_nmem; static struct { uint32_t id, unit, info, n; } g_mreq[8];
static struct { uint8_t *raw; uint32_t pa, size, id; } g_chunk[8]; static uint32_t g_nchunk;
static int g_scan_done, g_scan_ev, g_vstart, g_vstart_st, g_vstop, g_vdel, g_pdel;
static int g_lost; static uint16_t g_lost_reason; static uint32_t g_bmiss, g_kick, g_dbg_ev;
static void mgmt_done(uint32_t id, int ok);
static void on_mgmt(const uint8_t *f, uint32_t len, int rssi, int ch);
static int svc(int b) { return (g_svc[b / 32] >> (b % 32)) & 1; }

static void svc_ready(const uint8_t *p, uint32_t n)       /* ath10k_wmi_tlv_op_pull_svc_rdy_ev */
{
    uint32_t el, rl = 0, bl, ml; const uint8_t *ev = ev_tlv(p, n, 32, 0, &el), *rg = ev_tlv(p, n, 33, 0, &rl), *bm = ev_tlv(p, n, 16, 0, &bl), *mr = ev_tlv(p, n, 18, 0, &ml);
    if (!ev || el < 76 || !bm) { WARN("service list is incomplete"); return; }
    g_fw_build = le32(ev);
    for (int i = 0; i < 6; i++) g_abi[i] = le32(ev + 4 + 4 * i);
    g_ht_cap = le32(ev + 40);
    g_eeprom_rd = rg && rl >= 4 ? le32(rg) : 0;
    memset(g_svc, 0, sizeof g_svc);
    /* four services in each word's low bits (WMI_SERVICE_IS_ENABLED in wmi-tlv.h) */
    for (uint32_t s = 0; s < 256 && s / 4 * 4 + 4 <= bl; s++)
        if (s < bl && (le32(bm + s / 4 * 4) >> (s % 4)) & 1) g_svc[s / 32] |= 1u << (s % 32);
    g_nmem = 0;
    if (mr) for (uint32_t o = 0; o + 20 <= ml && g_nmem < 8; ) {
        uint32_t l = le16(mr + o); const uint8_t *q = mr + o + 4;
        if (l < 16 || l > ml - o - 4) break;
        g_mreq[g_nmem].id = le32(q); g_mreq[g_nmem].unit = le32(q + 4); g_mreq[g_nmem].info = le32(q + 8); g_mreq[g_nmem].n = le32(q + 12); g_nmem++;
        o += 4 + l;
    }
    g_svc_ready = 1;
}
static void wmi_rx(const uint8_t *p, uint32_t n)
{
    uint32_t l; const uint8_t *e;
    if (n < 4) return;
    uint32_t id = le32(p) & 0xffffff;
    p += 4; n -= 4;
    switch (id) {
    case 0x1: svc_ready(p, n); break;
    case 0x2:
        if ((e = ev_tlv(p, n, 35, 0, &l)) && l >= 36) { memcpy(g_mac, e + 24, 6); g_wmi_status = (int)le32(e + 32); g_wmi_ready = 1; }
        break;
    case 0x3001:
        if ((e = ev_tlv(p, n, 36, 0, &l)) && l >= 24) {
            g_scan_ev = (int)le32(e);
            if (g_scan_ev & (0x2 | 0x10 | 0x40)) g_scan_done = 1;
        }
        break;
    case 0x5001: if ((e = ev_tlv(p, n, 40, 0, &l)) && l >= 16) { g_vstart_st = (int)le32(e + 12); g_vstart = 1; } break;
    case 0x5002: g_vstop = 1; break;
    case 0x5006: g_vdel = 1; break;
    case 0x6007: g_pdel = 1; break;
    case 0x6001: g_kick++; if (!g_lost) { g_lost = 1; g_lost_reason = 0xfffe; } break;
    case 0xb001: if ((e = ev_tlv(p, n, 48, 0, &l)) && l >= 8 && le32(e + 4) == 2) g_bmiss++; break;
    case 0x7001: {
        uint32_t fl; const uint8_t *f = ev_tlv(p, n, 17, 0, &fl);
        if (!(e = ev_tlv(p, n, 44, 0, &l)) || l < 24 || !f) break;
        uint32_t len = le32(e + 16), st = le32(e + 20);
        if (len > fl || len < 24 || (st & (1 | 8 | 0x20))) break;      /* CRC, decrypt, no key */
        on_mgmt(f, len, (int)le32(e + 4) - 95, (int)le32(e));
        break; }
    case 0x7006: if ((e = ev_tlv(p, n, 423, 0, &l)) && l >= 8) mgmt_done(le32(e), !le32(e + 4)); break;
    case 0x7007: {
        uint32_t sl; const uint8_t *s;
        if (!(e = ev_tlv(p, n, 16, 0, &l)) || !(s = ev_tlv(p, n, 16, 1, &sl))) break;
        for (uint32_t i = 0; i + 4 <= l && i + 4 <= sl; i += 4) mgmt_done(le32(e + i), !le32(s + i));
        break; }
    case 0x1d001: g_echo = 1; break;
    default: g_dbg_ev++; break;
    }
}

/* ── HTT: data (htt.c, htt_tx.c, htt_rx.c) ────────────────────────────── */
static int g_htt_ver_ok; static uint32_t g_htt_major, g_htt_minor;
static uint32_t g_rx_fill, g_rx_rd;       /* ring positions, not wrapped */
static uint16_t g_rx_slot[RXR_N];         /* which buffer sits in which entry (for the ring-order path) */
static uint8_t  g_rx_own[RXB_N];          /* 1: the card has it */
static int g_peer_map, g_sec_ind; static uint16_t g_peer_id; static uint8_t g_peer_want[6];
static uint32_t g_rx_msdu, g_rx_bad, g_rx_decrypt, g_rx_nokey, g_rx_plain, g_rx_lost, g_rx_offl, g_rx_decap;
static uint8_t g_tx_busy[TXD_N]; static uint32_t g_tx_ok, g_tx_noack, g_tx_drop, g_tx_full;
static uint32_t g_tx_pend;
static void on_data(const uint8_t *f, uint32_t len, int was_enc);

static int htt_send(const uint8_t *m, uint32_t n)         /* a short message, all in one piece */
{
    static uint8_t b[16][128] __attribute__((aligned(64))); static uint32_t k;
    uint8_t *q = b[k++ & 15];
    htc_hdr(q, g_ep_htt, 0, n, 0);
    memcpy(q + 8, m, n);
    ce_reap(4);
    if (ce_room(4) < 2) return -1;
    ce_send(4, phys(q), 8 + n, g_ep_htt, 0);
    return 0;
}
static void rx_give(uint32_t b)           /* __ath10k_htt_rx_ring_fill_n, one buffer */
{
    uint8_t *p = g_rxb + b * RXB_SZ;
    memset(p, 0, 16);                     /* the "done" word */
    g_rx_own[b] = 1;
    g_rx_slot[g_rx_fill & (RXR_N - 1)] = (uint16_t)b;
    g_rxr[g_rx_fill & (RXR_N - 1)] = g_rxb_pa + b * RXB_SZ;
    g_rx_fill++;
}
static void rx_flush(void) { if (g_rx_alloc) { MB(); *g_rx_alloc = g_rx_fill & (RXR_N - 1); } }
/* receive descriptor, "qca988x" layout (rx_desc.h): attention at 4, frag_info 8,
   mpdu_start 12, msdu_start 24, msdu_end 40, ppdu_start 84, header copy 236, frame 300 */
#define RXD_FRAME 300u
static int g_first_enc, g_first_enctype; static int g_rssi_data;
static void rx_frame(const uint8_t *b, uint32_t len)
{
    uint32_t att = le32(b + 4), end = le32(b + 56), dec = (le32(b + 32) >> 8) & 3;
    g_rx_msdu++;
    if (!(att & 0x80000000u)) { g_rx_bad++; return; }
    if (end & 0x4000) {                   /* first of its frame: the original header is copied here */
        g_first_enc = (b[236 + 1] & 0x40) != 0;
        g_first_enctype = (int)(le32(b + 12) >> 28);
    }
    if ((att & 1) && b[100] && b[100] != 0x80) g_rssi_data = (int)b[100] - 95;
    if (att & (0x40000000u | 0x08000000u)) { g_rx_bad++; return; }
    if (att & (0x20000000u | 0x10000000u)) { g_rx_decrypt++; return; }
    if (att & 0x180) return;              /* null data, and management (which came by WMI) */
    if (g_first_enc && g_first_enctype == 7) { g_rx_nokey++; return; }
    if (len > RXB_SZ - RXD_FRAME || len < 24) { g_rx_bad++; return; }
    if (dec != 1) { g_rx_decap++; return; }
    on_data(b + RXD_FRAME, len, g_first_enc);
}
static void rx_in_order(const uint8_t *p, uint32_t n)     /* ath10k_htt_rx_in_ord_ind */
{
    uint32_t cnt = n >= 8 ? le16(p + 6) : 0; int offl = p[1] & 0x20;
    if (n < 8 || 8 + 8 * cnt > n) { g_odd++; return; }
    for (uint32_t i = 0; i < cnt; i++) {
        uint32_t pa = le32(p + 8 + 8 * i), len = le16(p + 12 + 8 * i), k = (pa - g_rxb_pa) / RXB_SZ;
        if (pa < g_rxb_pa || (pa - g_rxb_pa) % RXB_SZ || k >= RXB_N || !g_rx_own[k]) { g_rx_lost++; continue; }
        g_rx_own[k] = 0;
        MB();
        if (offl) g_rx_offl++; else rx_frame(g_rxb + k * RXB_SZ, len);
        rx_give(k);
    }
}
/* firmware without RX_FULL_REORDER: frames are taken in ring order
   (ath10k_htt_rx_proc_rx_ind_ll + ath10k_htt_rx_amsdu_pop) */
static void rx_ring_order(uint32_t mpdus)
{
    while (mpdus--)
        for (int guard = 0; guard < 64; guard++) {
            if (g_rx_rd == g_rx_fill) return;
            uint32_t k = g_rx_slot[g_rx_rd++ & (RXR_N - 1)]; const uint8_t *b = g_rxb + k * RXB_SZ;
            uint32_t att = le32(b + 4), more = b[8 + 3], len = le32(b + 24) & 0x3fff; int last = (le32(b + 56) >> 15) & 1;
            g_rx_own[k] = 0;
            if (!(att & 0x80000000u)) { g_rx_bad++; rx_give(k); return; }
            if (more || (att & 0x20000)) g_rx_bad++; else rx_frame(b, len);
            rx_give(k);
            while (more-- && g_rx_rd != g_rx_fill) { k = g_rx_slot[g_rx_rd++ & (RXR_N - 1)]; g_rx_own[k] = 0; rx_give(k); }
            if (last) break;
        }
}
static void htt_rx(const uint8_t *p, uint32_t n)          /* ath10k_htt_t2h_msg_handler */
{
    if (!n) return;
    switch (p[0]) {
    case 0x0: if (n >= 3) { g_htt_minor = p[1]; g_htt_major = p[2]; g_htt_ver_ok = 1; } break;
    case 0x1: if (n >= 48) {
        uint32_t nr = le32(p + 4) >> 24, o = 48 + ((le16(p + 44) + 3u) & ~3u), m = 0;
        for (; nr-- && o + 4 <= n; o += 4) m += p[o];
        rx_ring_order(m);
        break; } break;
    case 0xa: rx_ring_order(1); break;    /* a fragment */
    case 0x3: if (n >= 10 && !memcmp(p + 4, g_peer_want, 6)) { g_peer_id = le16(p + 2); g_peer_map = 1; } break;
    case 0x4: if (n >= 4 && g_peer_map && le16(p + 2) == g_peer_id) g_peer_map = 0; break;
    case 0x7: if (n >= 4) {
        int st = p[1] & 7;
        for (uint32_t i = 0; i < p[2] && 6 + 2 * i <= n; i++) {
            uint32_t id = le16(p + 4 + 2 * i);
            if (id >= MG_ID) { mgmt_done(id, st == 0); continue; }
            if (id >= TXD_N || !g_tx_busy[id]) continue;
            g_tx_busy[id] = 0; g_tx_pend--;
            if (st == 0) g_tx_ok++; else if (st == 2) g_tx_noack++; else g_tx_drop++;
        }
        break; } break;
    case 0xb: g_sec_ind++; break;
    case 0xe: if (n >= 12) mgmt_done(le32(p + 4), !le32(p + 8)); break;
    case 0x12: rx_in_order(p, n); break;
    default: break;
    }
}
/* one frame, header first, already in a DMA buffer: TX_FRM (ath10k_htt_tx_32) */
static int tx_frm(uint32_t pa, uint32_t len, uint32_t id, uint8_t *tb, uint32_t type, uint32_t tid, int encrypt)
{
    uint32_t pre = len < 50 ? len : 50;
    pre = (pre + 3) & ~3u;
    ce_reap(4);
    if (ce_room(4) < 3) return -1;
    memset(tb, 0, 48);
    put32(tb, pa); put32(tb + 4, len);    /* where the frame is */
    uint8_t *h = tb + 16;
    htc_hdr(h, g_ep_htt, 0, 16 + pre, 0);
    h[8] = 1;                             /* TX_FRM */
    h[9] = (uint8_t)(1 | (encrypt ? 0 : 4) | type << 5);
    put16(h + 10, (uint16_t)(0 | tid << 6 | 1u << 11));
    put16(h + 12, (uint16_t)len); put16(h + 14, (uint16_t)id);
    put32(h + 16, type == 3 ? pa : phys(tb));
    put32(h + 20, 0xffff);
    ce_send(4, phys(h), 24, 0, 1);
    ce_send(4, pa, pre, 0, 0);
    return 0;
}

/* ── management frames out (ath10k_mac_tx, three ways) ────────────────── */
static struct { volatile int state; } g_mg[MGF_N];        /* 1 on its way, 2 acknowledged, 3 not */
static uint8_t g_mg_tb[MGF_N][64] __attribute__((aligned(64))); static uint32_t g_mg_k;
static void mgmt_done(uint32_t id, int ok)
{
    if (id >= MG_ID && id < MG_ID + MGF_N && g_mg[id - MG_ID].state == 1) g_mg[id - MG_ID].state = ok ? 2 : 3;
}
static int mgmt_tx(const uint8_t *f, uint32_t len)
{
    uint32_t k = g_mg_k++ % MGF_N, id = MG_ID + k;
    uint8_t *b = g_mgf + k * 512;
    if (len > 500) return -1;
    memset(b, 0, 512); memcpy(b, f, len);
    g_mg[k].state = 1;
    if (svc(76)) {                        /* WMI_TLV_MGMT_TX_SEND */
        uint32_t cp = len > 64 ? 64 : (len + 3) & ~3u;
        cmd(0x7008);
        uint8_t *p = tlv(422, 28);
        put32(p, 0); put32(p + 4, id); put32(p + 12, phys(b)); put32(p + 20, len); put32(p + 24, cp);
        memcpy(tlv(17, cp), b, cp);
        return cmd_send();
    }
    if (g_htt_major >= 3) {               /* TX_FRM with a management frame; reported like data */
        return tx_frm(phys(b), len, id, g_mg_tb[k], 3, 17, 0);
    }
    uint8_t m[56]; memset(m, 0, sizeof m);
    m[0] = 7;
    put32(m + 4, phys(b)); put32(m + 8, id); put32(m + 12, len);
    memcpy(m + 20, b, len > 32 ? 32 : len);
    return htt_send(m, sizeof m);
}

/* ── starting it (ath10k_core_start) ──────────────────────────────────── */
static int barrier(void)                  /* ath10k_wmi_barrier: an echo comes back after everything before it */
{
    g_echo = 0;
    if (WORDS(0x1d001, 149, 0x0ba991e9)) return -1;
    return wait_for((volatile int *)&g_echo, 3000);
}
static uint32_t unit_count(uint32_t info, uint32_t n)
{
    if (info & 4) return 33 + 1;          /* per active peer */
    if (info & 2) return 33 + 1;          /* per peer */
    if (info & 1) return 4 + 1;           /* per virtual device */
    return n;
}
static int wmi_init(void)                 /* ath10k_wmi_tlv_op_gen_init */
{
    for (uint32_t i = 0; i < g_nchunk; i++) if (g_chunk[i].raw) kfree(g_chunk[i].raw);
    memset(g_chunk, 0, sizeof g_chunk); g_nchunk = 0;
    for (uint32_t i = 0; i < g_nmem; i++) {
        uint32_t cnt = unit_count(g_mreq[i].info, g_mreq[i].n), unit = (g_mreq[i].unit + 3) & ~3u;
        if (!cnt || !unit) continue;
        if (unit > 0x400000u / cnt) { SAY("The firmware asks for too much memory (%u x %u).", cnt, unit); return -1; }
        uint32_t sz = cnt * unit; uint8_t *raw = (uint8_t *)kmalloc(sz + 4096);
        if (!raw || (uint64_t)(uintptr_t)raw + sz + 4096 > 0xffffffffull) { if (raw) kfree(raw); SAY("No memory for the firmware (%u KB).", sz / 1024); return -1; }
        memset(raw, 0, sz + 4096);
        g_chunk[g_nchunk].raw = raw; g_chunk[g_nchunk].pa = phys(align_up(raw, 4096)); g_chunk[g_nchunk].size = sz; g_chunk[g_nchunk].id = g_mreq[i].id; g_nchunk++;
    }
    cmd(0x1);
    uint8_t *p = tlv(74, 28);
    static const uint32_t abi[6] = { 1u << 24, 53, 0x5F414351, 0x00004C4D, 0, 0 };
    for (int i = 0; i < 6; i++) put32(p + 4 * i, abi[i]);
    put32(p + 24, g_nchunk);
    uint32_t off = svc(65) ? 4 : 0;       /* RX_FULL_REORDER */
    const uint32_t rc[] = { 4, 33, off, off, 2, 66, 0x10, 7, 7, 0x64, 0x64, 0x64, 0x28, 1, 4, 4, 4, 8, 0, 0, 0, 0x400, 0x20, 0, 0, 0, 0,
                            2, 1056, 2, 1, 0x20, 2, 5, 22, 6, 0, 1, 1, 0, 0, 0, 0, 1u << 9 };
    p = tlv(75, sizeof rc);
    for (uint32_t i = 0; i < sizeof rc / 4; i++) put32(p + 4 * i, rc[i]);
    p = tlv(18, g_nchunk * 20);
    for (uint32_t i = 0; i < g_nchunk; i++, p += 20) {
        put16(p, 16); put16(p + 2, 76);
        put32(p + 4, g_chunk[i].id); put32(p + 8, g_chunk[i].pa); put32(p + 12, g_chunk[i].size);
    }
    return cmd_send();
}
static int htt_setup(void)                /* ath10k_htt_setup */
{
    static const uint16_t off[10] = { 236 / 4, 300 / 4, 84 / 4, 124 / 4, 12 / 4, 80 / 4, 24 / 4, 40 / 4, 4 / 4, 8 / 4 };
    uint8_t m[40];
    memset(m, 0, 4);
    g_htt_ver_ok = 0;
    if (htt_send(m, 4) || wait_for((volatile int *)&g_htt_ver_ok, 3000)) { SAY("The firmware's data side does not answer."); return -1; }
    LOG("HTT %u.%u", g_htt_major, g_htt_minor);
    if (g_htt_major != 2 && g_htt_major != 3) { SAY("The firmware speaks data protocol %u, which this driver does not know.", g_htt_major); return -1; }
    memset(m, 0, sizeof m);
    m[0] = 2; m[1] = 1;
    put32(m + 4, phys(g_rx_alloc)); put32(m + 8, phys(g_rxr));
    put16(m + 12, RXR_N); put16(m + 14, RXB_SZ); put16(m + 16, 0xffff); put16(m + 18, (uint16_t)*g_rx_alloc);
    for (int i = 0; i < 10; i++) put16(m + 20 + 2 * i, off[i]);
    if (htt_send(m, sizeof m)) return -1;
    m[0] = 5; m[1] = 64; m[2] = 3;        /* frames in one aggregate, and in one A-MSDU */
    return htt_send(m, 3);
}
/* channels. The laptop's own country is unknown, so these are the "world"
   rules Linux uses for such cards (ath/regd.c): send on 1-11 only, listen
   on the rest, and send there only once a router has been heard. */
static const uint8_t CHANS[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13,
    36, 40, 44, 48, 52, 56, 60, 64, 100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140, 144, 149, 153, 157, 161, 165 };
#define NCH ((uint32_t)sizeof CHANS)
static uint32_t mhz(int ch) { return ch <= 13 ? 2407u + 5u * (uint32_t)ch : 5000u + 5u * (uint32_t)ch; }
static int is_dfs(int ch) { return ch >= 52 && ch <= 144; }
static void put_channel(uint8_t *p, int ch, uint32_t mode, int passive)      /* ath10k_wmi_put_wmi_channel */
{
    put32(p, mhz(ch)); put32(p + 4, mhz(ch));
    put32(p + 12, mode | (passive ? 1u << 7 : 0) | (is_dfs(ch) ? 1u << 10 : 0) | 1u << 11);
    p[17] = 40; p[18] = 40;               /* 20 dBm, in half dBm */
    p[21] = 40;
}
static int set_channels(void)             /* ath10k_regd_update */
{
    cmd(0x3003);
    put32(tlv(79, 4), NCH);
    uint8_t *p = tlv(18, NCH * 28);
    for (uint32_t i = 0; i < NCH; i++, p += 28) {
        put16(p, 24); put16(p + 2, 80);
        put_channel(p + 4, CHANS[i], CHANS[i] <= 14 ? 1 : 0, CHANS[i] > 11);
        p[4 + 13] |= 1u << 4;             /* ALLOW_VHT, as Linux always sets */
    }
    if (cmd_send()) return -1;
    uint32_t rd = g_eeprom_rd & 0x3fff;   /* a card for the whole world says so; any other gets the plain world rules */
    if ((g_eeprom_rd & 0x8000) || rd < 0x60 || rd > 0x6f) rd = 0x60;
    LOG("regulatory: the card says %x, using %x", g_eeprom_rd, rd);
    return WORDS(0x4001, 81, 0, rd, rd, rd, 0xff, 0xff);
}
static int vdev_create(void) { return WORDS(0x5001, 86, 0, 2, 0, mac_lo(g_mac), mac_hi(g_mac)); }
static int ps_param(uint32_t id, uint32_t v) { return WORDS(0x9002, 109, 0, id, v); }
static int vdev_setup(void)               /* ath10k_add_interface */
{
    if (vdev_create()) return -1;
    vdev_param(48, 1);                    /* frames come to it with 802.11 headers */
    vdev_param(34, 1);                    /* one antenna stream */
    ps_param(0, 0); ps_param(1, 1); ps_param(2, 0);
    vdev_param(1, 2347);                  /* no RTS */
    if (svc(29)) {                        /* the firmware's own keep-alive frames: off (ath10k_mac_vif_disable_keepalive) */
        cmd(0x1c005);
        uint8_t *p = tlv(127, 16); put32(p + 4, 1); put32(p + 8, 1);
        tlv(128, 16);
        cmd_send();
    }
    pdev_param(3, 40); pdev_param(4, 40);
    /* wireless multimedia: how eagerly each class of frame goes out */
    static const uint32_t ac[4][4] = { { 15, 1023, 3, 0 }, { 15, 1023, 7, 0 }, { 7, 15, 2, 94 * 32 }, { 3, 7, 2, 47 * 32 } };
    cmd(0x500d);
    uint8_t *w = tlv(199, 4 + 4 * 28);    /* vdev 0, then the four classes, each after an unused word */
    for (int i = 0; i < 4; i++) for (int k = 0; k < 4; k++) put32(w + 4 + 28 * i + 4 + 4 * k, ac[i][k]);
    cmd_send();
    return WORDS(0x9001, 108, 0, 1);      /* resting while not in a network (ath10k_mac_vif_setup_ps) */
}
static int fw_start(void)                 /* everything after the boot ROM */
{
    g_htc_ready = g_svc_ready = g_wmi_ready = 0; g_credits = 0; g_credit_sz = 0; g_ep_wmi = g_ep_htt = 0xff; g_nmem = 0;
    memset(g_seq, 0, sizeof g_seq); memset(g_svc, 0, sizeof g_svc); memset(g_tx_busy, 0, sizeof g_tx_busy); g_tx_pend = 0;
    for (uint32_t i = 0; i < MGF_N; i++) g_mg[i].state = 0;
    g_rx_fill = g_rx_rd = 0; *g_rx_alloc = 0; g_polling = 0;
    put32(g_btx, 1);
    if (bmi(4, 0, 0)) { SAY("The boot ROM did not start the firmware."); return -1; }
    g_bmi_done = 1;
    for (uint32_t k = 0; k < CE1_N - 1; k++) ce_post(1, phys(ceb(1, k)));
    for (uint32_t k = 0; k < CE2_N - 1; k++) ce_post(2, phys(ceb(2, k)));
    if (wait_for((volatile int *)&g_htc_ready, 3000)) { SAY("The firmware did not start."); return -1; }
    LOG("firmware is up: %u credits of %u bytes", g_credit_n, g_credit_sz);
    if (!g_credit_n || !g_credit_sz) { SAY("The firmware gives no room for commands."); return -1; }
    if (htc_connect(0x0300, 1 << 3, &g_ep_htt)) return -1;
    if (htc_connect(0x0100, (uint16_t)((g_credit_n > 255 ? 255 : g_credit_n) << 8), &g_ep_wmi)) return -1;
    g_credits = g_credit_n;
    uint8_t sc[12]; memset(sc, 0, sizeof sc); put16(sc, 5);
    if (htc_ctl(sc, sizeof sc) || wait_for((volatile int *)&g_svc_ready, 5000)) { SAY("The firmware did not list its services."); return -1; }
    LOG("firmware build %x, WMI %x.%u, HT %x, reorder %d, management by %s", g_fw_build, g_abi[0], g_abi[1], g_ht_cap, svc(65), svc(76) ? "WMI" : "HTT");
    if (g_abi[0] != 1u << 24 || g_abi[2] != 0x5F414351 || g_abi[3] != 0x4C4D) { SAY("The firmware speaks another command language (%x).", g_abi[0]); return -1; }
    if (wmi_init() || wait_for((volatile int *)&g_wmi_ready, 5000)) { SAY("The firmware did not accept its settings."); return -1; }
    LOG("MAC %s, status %d", mac_str(g_mac), g_wmi_status);
    /* ath10k_core_reset_rx_filter: a throw-away device sets the receive filter right */
    g_vdel = 0;
    if (vdev_create() || WORDS(0x5002, 87, 0) || barrier()) { SAY("The firmware stopped during its settings."); return -1; }
    for (uint32_t b = 0; b < RXB_N; b++) rx_give(b);
    rx_flush();
    if (htt_setup()) return -1;
    /* ath10k_start */
    pdev_param(34, 1); pdev_param(10, 1);
    if (svc(37)) pdev_param(48, 0);
    pdev_param(44, 1); pdev_param(1, 1); pdev_param(2, 1); pdev_param(35, 0); pdev_param(37, 1);
    if (set_channels() || vdev_setup() || barrier()) { SAY("The firmware stopped during its settings."); return -1; }
    return 0;
}

static int g_connected, g_scanning, g_started, g_have_peer;
static void forget_link(void);
#ifndef QCA_TEST
static const pci_dev_t *g_pci;
int qca_present(void)
{
    if (!g_have_card) { g_pci = pci_find_id(QCA_VID, QCA_PID); g_have_card = g_pci ? 1 : -1; }
    return g_have_card > 0;
}
static int attach(void)
{
    const pci_dev_t *p;
    if (!qca_present()) { SAY("No Qualcomm QCA9377 on PCI."); return -1; }
    p = g_pci;
    uint32_t hi = 0, lo = pci_bar_mem64(p, 0, &hi), v = pci_cfg_read32(p->bus, p->dev, p->fn, 0x2c);
    g_sub_v = (uint16_t)v; g_sub_d = (uint16_t)(v >> 16);
    SAY("Qualcomm QCA9377 at %02x:%02x.%x, maker %04x:%04x, registers at %s%08x.", (uint32_t)p->bus, (uint32_t)p->dev, (uint32_t)p->fn,
        (uint32_t)g_sub_v, (uint32_t)g_sub_d, hi ? "above 4 GB, " : "", lo);
    if (!lo && !hi) { SAY("The PC's firmware gave the card no address."); return -1; }
    if (pci_set_d0(p, sleep_ms) < 0) LOG("could not wake the card to D0 (carrying on)");
    pci_enable(p, 1);
    v = pci_cfg_read32(p->bus, p->dev, p->fn, 0x40);      /* ath10k_pci_claim: no RETRY_TIMEOUT */
    if (v & 0xff00) pci_cfg_write32(p->bus, p->dev, p->fn, 0x40, v & 0xffff00ffu);
    /* ath10k_pci_hif_power_up: the PCIe link must not doze while the card starts */
    if (pci_cfg_read16(p->bus, p->dev, p->fn, 6) & 0x10) {
        uint32_t c = pci_cfg_read32(p->bus, p->dev, p->fn, 0x34) & 0xfc;
        for (int k = 0; c >= 0x40 && k < 48; k++) {
            uint32_t h = pci_cfg_read32(p->bus, p->dev, p->fn, (uint8_t)c);
            if ((h & 0xff) == 0x10) {
                uint16_t lc = pci_cfg_read16(p->bus, p->dev, p->fn, (uint8_t)(c + 0x10));
                if (lc & 3) { pci_cfg_write16(p->bus, p->dev, p->fn, (uint8_t)(c + 0x10), (uint16_t)(lc & ~3)); LOG("PCIe link saving (ASPM %u) off", (uint32_t)(lc & 3)); }
                break;
            }
            c = (h >> 8) & 0xfc;
        }
    }
    static uint32_t m_hi, m_lo, m_v;      /* one window per boot, as mt7902.c */
    if (!hi) v = lo;
    else if (m_v && m_hi == hi && m_lo == lo) v = m_v;
    else {
        if (!highfb_map_io(hi, lo, QCA_BAR_BYTES, &v)) { SAY("The card's registers are above 4 GB and could not be reached."); return -1; }
        m_hi = hi; m_lo = lo; m_v = v;
    }
    g_bar = (volatile uint8_t *)(uintptr_t)v;
    return 0;
}
#else
int qca_present(void) { return 1; }
static int attach(void) { extern uint32_t qca_test_sub; g_sub_v = (uint16_t)qca_test_sub; g_sub_d = (uint16_t)(qca_test_sub >> 16); return 0; }
#endif
static int g_starting;
int qca_start(line_fn line)
{
    g_line = line ? line : quiet_line;
    if (g_up && alive()) { SAY("The Qualcomm card is running (MAC %s).", mac_str(g_mac)); return 0; }
    if (g_starting) { SAY("The card is already being started."); return -1; }
    g_starting = 1; g_up = 0;
    int rc = -1; uint32_t t0 = boot_ms();
    if (g_connected) forget_link();
    g_connected = g_scanning = g_started = g_have_peer = 0;
    if (attach() || buffers()) goto out;
    g_dead = 0;
    if (wake()) { SAY("The card does not wake up (state %x). Shut the PC down fully, then try again.", rr(R_RTC_STATE)); goto out; }
    g_chip_id = rr(R_CHIP_ID);
    if (g_chip_id == 0xffffffffu) { SAY("The card does not answer. Shut the PC down fully, then try again."); goto out; }
    SAY("Starting it (about 3 s)...");
    if (chip_reset()) goto out;
    ce_init();
    if (init_config()) goto out;
    wr(R_CORE_CTRL, rr(R_CORE_CTRL) | 0x2000);            /* ath10k_pci_wake_target_cpu */
    if (load_firmware()) goto out;
    if (fw_start()) goto out;
    g_up = 1; rc = 0;
    SAY("Ready: MAC %s, chip %x, firmware %x (%u ms).", mac_str(g_mac), g_tgt_ver, g_fw_build, boot_ms() - t0);
out:
    if (rc) { alive(); SAY("Wi-Fi did not start. The file from `save dmesg` shows how far it got."); }
    g_starting = 0;
    return rc;
}

/* ── what a scan found (as drivers/rtw8821cu.c) ───────────────────────── */
typedef struct {
    uint8_t bssid[6]; char ssid[33]; int ch, rssi, sec, seen;
    uint8_t rates[16], nrates; uint16_t bint, cap; uint8_t group, psk, ccmp;
    uint8_t wmm, ht, ht_ampdu, ht_mcs0; uint16_t ht_cap;
} bss_t;
#define MAX_BSS 40
static bss_t g_bss[MAX_BSS]; static int g_nbss;
enum { SEC_OPEN, SEC_WEP, SEC_WPA, SEC_WPA2, SEC_WPA3 };
static const char *const SEC_NAME[] = { "open", "WEP", "WPA", "WPA2", "WPA3" };
static bss_t g_cur; static const bss_t *g_jb;
static uint32_t g_last_heard, g_last_probe;

void qca_parse_beacon(const uint8_t *p, uint32_t len, int rssi, int cur_ch)
{
    if (len < 36) return;
    const uint8_t *end = p + len, *bssid = p + 16;
    uint16_t cap = (uint16_t)(p[34] | p[35] << 8);
    int ch = cur_ch, sec = (cap & 0x10) ? SEC_WEP : SEC_OPEN;
    char ssid[33] = "";
    uint8_t rates[16], nrates = 0, group = 0, psk = 0, ccmp = 0;
    bss_t x; memset(&x, 0, sizeof x);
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
            for (uint32_t k = 0; k < npw && 8 + 4 * k + 4 <= l; k++) if (v[8 + 4 * k + 3] == 4 && v[8 + 4 * k + 2] == 0xac) ccmp = 1;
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
        else if (id == 45 && l >= 26) { x.ht = 1; x.ht_cap = le16(v); x.ht_ampdu = v[2]; x.ht_mcs0 = v[3]; }
        else if (id == 221 && l >= 5 && v[0] == 0x00 && v[1] == 0x50 && v[2] == 0xf2 && v[3] == 2 && v[4] <= 1) x.wmm = 1;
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
    *n = x;
    memcpy(n->bssid, bssid, 6); memcpy(n->ssid, ssid, sizeof ssid);
    n->ch = ch; n->rssi = rssi; n->sec = sec; n->seen = 1;
    memcpy(n->rates, rates, nrates); n->nrates = nrates;
    n->bint = (uint16_t)(p[32] | p[33] << 8); n->cap = cap; n->group = group; n->psk = psk; n->ccmp = ccmp;
}

/* ── 802.11 management (as drivers/rtw8821cu.c) ───────────────────────── */
static int has_rate(const bss_t *b, uint8_t r500k)
{
    for (int i = 0; b && i < b->nrates; i++) if ((b->rates[i] & 0x7f) == r500k) return 1;
    return 0;
}
static void mgmt_hdr(uint8_t *f, uint8_t fc0, const uint8_t *a1, const uint8_t *a3)
{
    memset(f, 0, 24);
    f[0] = fc0;
    memcpy(f + 4, a1, 6); memcpy(f + 10, g_mac, 6); memcpy(f + 16, a3, 6);
}

/* ── keys and the handshake (as drivers/mt7902.c) ─────────────────────── */
static uint8_t g_ptk[48], g_gtk[32], g_gtk_len, g_gtk_id, g_have_tk, g_have_gtk;
static uint8_t g_snonce[32], g_replay[8], g_pmk[32]; static int g_have_pmk;
static uint8_t g_rsn_ie[22]; static uint32_t g_rsn_len;
static const uint8_t *g_kck = g_ptk;
static int g_eapol_protect;
static uint8_t g_eapol_buf[256]; static uint32_t g_eapol_len; static volatile int g_eapol;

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

/* a data frame to the router: LLC/SNAP + payload in `l`. The chip adds the
   QoS header, the encryption and the retries. */
static uint32_t g_wtx, g_wrx;
static int g_ht;                          /* joined with 802.11n */
static int send_data(const uint8_t *da, const uint8_t *l, uint32_t ll, int protect, int tid)
{
    static uint32_t next;
    if (!g_jb || ll > 1600 || g_dead) return -1;
    if (g_tx_pend >= TXD_N) { poll(); if (g_tx_pend >= TXD_N) { g_tx_full++; return -1; } }
    while (g_tx_busy[next % TXD_N]) next++;
    uint32_t k = next++ % TXD_N;
    uint8_t *f = g_txf + k * 2048;
    memset(f, 0, 24);
    f[0] = 0x08; f[1] = (uint8_t)(0x01 | (protect ? 0x40 : 0));
    memcpy(f + 4, g_jb->bssid, 6); memcpy(f + 10, g_mac, 6); memcpy(f + 16, da, 6);
    memcpy(f + 24, l, ll);
    memset(f + 24 + ll, 0, 32);           /* the first 50 bytes are sent ahead, whatever the length */
    g_tx_busy[k] = 1; g_tx_pend++;
    if (tx_frm(phys(f), 24 + ll, k, g_txb + k * 128, 1, g_jb->wmm ? (uint32_t)tid : 16, protect) < 0) { g_tx_busy[k] = 0; g_tx_pend--; g_tx_full++; return -1; }
    g_wtx++;
    return 0;
}
static void tx_drain(uint32_t ms) { uint32_t t0 = boot_ms(); while (g_tx_pend && !g_dead && boot_ms() - t0 < ms) { poll(); sleep_ms(1); } }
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
    return send_data(g_jb->bssid, b, 8 + len, g_eapol_protect && g_have_tk, 7);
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
/* a key into the chip (ath10k_install_key), which confirms with a "security" message */
static int put_key(int group, uint32_t idx, const uint8_t *key, uint32_t len)
{
    uint8_t k[32]; int tkip = group && len == 32;
    memset(k, 0, sizeof k); memcpy(k, key, len > 32 ? 32 : len);
    if (tkip) { memcpy(k + 16, key + 24, 8); memcpy(k + 24, key + 16, 8); }       /* the router's send half is our receive half */
    cmd(0x5009);
    uint8_t *p = tlv(96, 92);
    put32(p, 0); memcpy(p + 4, g_jb->bssid, 6); put32(p + 12, idx); put32(p + 16, group ? 1 : 0); put32(p + 20, tkip ? 2 : 4);
    put32(p + 80, len); put32(p + 84, tkip ? 8 : 0); put32(p + 88, tkip ? 8 : 0);
    memcpy(tlv(17, (len + 3) & ~3u), k, len);
    memset(k, 0, sizeof k);
    g_sec_ind = 0;
    int rc = cmd_send();
    memset(g_wb, 0, sizeof g_wb);
    if (rc) return -1;
    if (wait_for((volatile int *)&g_sec_ind, 2000)) { WARN("the chip did not confirm the %s key", group ? "group" : "pairwise"); return -1; }
    return 0;
}
static int peer_param(uint32_t id, uint32_t v) { return WORDS(0x6004, 100, 0, mac_lo(g_jb->bssid), mac_hi(g_jb->bssid), id, v); }
static int put_gtk(void)
{
    if (g_gtk_len < 16) return 0;
    uint32_t n = g_jb->group == 2 ? 32 : 16;
    if (g_gtk_len < n || (g_jb->group && g_jb->group != 2 && g_jb->group != 4)) return 0;
    return put_key(1, g_gtk_id, g_gtk, n);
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
    pump(30);                                             /* message 1 again meanwhile? answer the newest */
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
        if (send_eapol(ver, 0x010a, g_snonce, g_rsn_ie, g_rsn_len) < 0) { SAY("Message 2 did not go out."); return -1; }
        if (!tries) SAY("Sent message 2 of 4. Waiting for message 3...");
        wait_for(&g_eapol, 1500);
        if (g_eapol) pump(20);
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
        if (send_eapol(ver, 0x030a, 0, 0, 0) < 0) { SAY("Message 4 did not go out."); return -1; }
        SAY("Sent message 4 of 4.");
        tx_drain(300);                                    /* message 4 leaves before the key goes in */
        if (put_key(0, 0, g_ptk + 32, 16)) { SAY("The card did not take the network's key."); return -1; }
        g_have_tk = 1;
        if (put_gtk()) SAY("(the card did not take the group key: broadcasts will not be readable)");
        else g_have_gtk = g_gtk_len >= 16;
        if (b->group && b->group != 4 && b->group != 2) SAY("(this router's group cipher is not one this driver knows: broadcasts will not be readable)");
        peer_param(3, 1);                                 /* authorised: data may flow */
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
static int g_ptk_rekey, g_in_eapol;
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
            klog(KLOG_INFO, "qca: the router started a new pairwise key");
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
            tx_drain(300);
            memcpy(g_ptk, g_ptk_new, 48);
            if (put_key(0, 0, g_ptk + 32, 16)) g_rekey_bad++;
            g_kck = g_ptk;
            memset(g_ptk_new, 0, sizeof g_ptk_new);
            g_ptk_rekey = 0;
            if (g_gtk_len >= 16 && !put_gtk()) g_have_gtk = 1;
            g_rekey_ptk++;
            klog(KLOG_OK, "qca: new pairwise key in use");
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
        tx_drain(300);
        if (put_gtk()) { g_rekey_bad++; goto out; }
        g_have_gtk = 1;
        g_rekey_group++;
        klog(KLOG_OK, "qca: new group key (id %u)", (uint32_t)g_gtk_id);
    }
out:
    g_in_eapol = 0;
}

/* ── frames in ────────────────────────────────────────────────────────── */
static int      g_wqh, g_wqt, g_netdev = -1;
static int      g_auth_st = -1, g_assoc_st = -1, g_aid; static volatile int g_got_auth, g_got_assoc;
static uint32_t g_jrx, g_wq_full;

static void on_data(const uint8_t *f, uint32_t len, int was_enc)
{
    uint8_t fc0 = f[0], fc1 = f[1];
    if (!g_jb || (fc0 & 0x0c) != 0x08 || (fc1 & 3) != 2) return;          /* data, from the router */
    if (!(f[4] & 1) && memcmp(f + 4, g_mac, 6)) return;
    if (!memcmp(f + 16, g_mac, 6)) return;                /* our own broadcast, coming back */
    uint32_t hl = (24u + ((fc0 & 0x80) ? 2u : 0) + 3) & ~3u;              /* ath10k_htt_rx_nwifi_hdrlen */
    if (len < hl + 8) return;
    const uint8_t *l = f + hl;
    g_jrx++; g_last_heard = boot_ms();
    if (g_rssi_data) { g_cur.rssi = (g_cur.rssi * 7 + g_rssi_data) / 8; g_rssi_data = 0; }
    if (l[0] != 0xaa || l[1] != 0xaa || l[2] != 3) return;
    if (l[6] == 0x88 && l[7] == 0x8e) {                   /* EAPOL */
        g_eapol_len = len - hl - 8; if (g_eapol_len > sizeof g_eapol_buf) g_eapol_len = sizeof g_eapol_buf;
        memcpy(g_eapol_buf, l + 8, g_eapol_len); g_eapol++;
        return;
    }
    if (!g_connected) return;
    if (g_jb->sec != SEC_OPEN && !was_enc) { g_rx_plain++; return; }      /* not encrypted on an encrypted network: not the router's */
    uint32_t pl = len - hl - 8;
    if (pl + 14 > 1536) return;
    int nx = (g_wqh + 1) % WQ_N;
    if (nx == g_wqt) { g_wq_full++; return; }
    uint8_t *e = g_wq[g_wqh];
    memcpy(e, f + 4, 6); memcpy(e + 6, f + 16, 6);        /* DA = A1, SA = A3 */
    memcpy(e + 12, l + 6, 2 + pl);
    g_wql[g_wqh] = (uint16_t)(14 + pl);
    g_wqh = nx; g_wrx++;
}
static void on_mgmt(const uint8_t *f, uint32_t len, int rssi, int ch)
{
    uint8_t st = f[0] >> 4;
    if ((f[0] & 0x0c) != 0) return;
    if (rssi < -110 || rssi > 0) rssi = -95;
    if ((st == 8 || st == 5) && g_scanning) qca_parse_beacon(f, len, rssi, ch);
    if (!g_jb || memcmp(f + 16, g_jb->bssid, 6)) return;
    g_jrx++; g_last_heard = boot_ms();
    if (st == 8 || st == 5) { if (rssi) g_cur.rssi = (g_cur.rssi * 3 + rssi) / 4; return; }
    if (memcmp(f + 4, g_mac, 6) && !(f[4] & 1)) return;
    if (st == 11 && len >= 30) { g_auth_st = f[28] | f[29] << 8; g_got_auth = 1; }
    else if ((st == 1 || st == 3) && len >= 30) { g_assoc_st = f[26] | f[27] << 8; g_aid = (f[28] | f[29] << 8) & 0x3fff; g_got_assoc = 1; }
    else if ((st == 12 || st == 10) && g_connected && !g_lost) { g_lost = 1; g_lost_reason = len >= 26 ? le16(f + 24) : 0; }
}

/* ── scan (ath10k_hw_scan) ────────────────────────────────────────────── */
/* klog_snprintf() has no widths, so the columns are filled by hand */
#define NAME_OF(i) (g_bss[i].ssid[0] ? g_bss[i].ssid : "(hidden)")
static const char *blanks(int n) { static const char s[] = "                                "; return s + sizeof s - 1 - (n < 0 ? 0 : n > 32 ? 32 : n); }
static void sort_bss(void)
{
    for (int i = 1; i < g_nbss; i++)
        for (int j = i; j > 0 && g_bss[j].rssi > g_bss[j - 1].rssi; j--) { bss_t t = g_bss[j]; g_bss[j] = g_bss[j - 1]; g_bss[j - 1] = t; }
}
int qca_scan(line_fn line)
{
    g_line = line ? line : quiet_line;
    if (!g_up || !alive()) {
        SAY("Starting the card first...");
        if (g_connected) forget_link();
        g_up = 0;
        if (qca_start(line) < 0) return -1;
    }
    SAY("Listening on every channel (about 6 s)...");
    g_nbss = 0; g_scanning = 1; g_scan_done = 0; g_scan_ev = 0;
    static const uint8_t ie[] = { 1, 8, 0x82, 0x84, 0x8b, 0x96, 0x0c, 0x12, 0x18, 0x24, 50, 4, 0x30, 0x48, 0x60, 0x6c };
    const uint32_t w[] = { 0xA001, 0xA001, 0, 1, 0x11f, 50, 150, 50, 500, 0, 0, 0, 20000, 5, 0x10 ^ 0x20,
                           0, NCH, 1, 1, sizeof ie, 3, 0, 0, 0, 0 };
    cmd(0x3001);
    uint8_t *p = tlv(77, sizeof w);
    for (uint32_t i = 0; i < sizeof w / 4; i++) put32(p + 4 * i, w[i]);
    p = tlv(16, 4 * NCH);
    for (uint32_t i = 0; i < NCH; i++) put32(p + 4 * i, mhz(CHANS[i]));
    tlv(19, 36);                          /* one name, empty: any network may answer */
    memset(tlv(19, 8), 0xff, 6);          /* and from any router */
    memcpy(tlv(17, sizeof ie), ie, sizeof ie);
    int rc = cmd_send();
    if (!rc) rc = wait_for((volatile int *)&g_scan_done, 20500);
    if (rc && !g_dead) { WORDS(0x3002, 78, 0xA001, 0xA001, 0, 0); pump(200); }     /* ath10k_scan_stop */
    g_scanning = 0;
    if (g_dead) { SAY("The card stopped answering during the scan. `wifi start` starts it again."); g_up = 0; return -1; }
    if (g_scan_ev & 0x40) SAY("(the card refused to scan)");
    else if (rc) SAY("(the scan did not finish by itself; showing what was heard)");
    sort_bss();
    SAY("Found %d networks:", g_nbss);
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
    if (g_wqt == g_wqh) poll();
    if (g_eapol) eapol_connected();
    if (g_wqt == g_wqh) return 0;
    uint16_t n = g_wql[g_wqt] < max ? g_wql[g_wqt] : max;
    memcpy(buf, g_wq[g_wqt], n);
    g_wqt = (g_wqt + 1) % WQ_N;
    return n;
}
static void nic_mac(int unit, uint8_t mac[6]) { (void)unit; memcpy(mac, g_mac, 6); }
static int  nic_link(int unit) { (void)unit; return g_connected; }
static const netdev_ops_t QCA_OPS = { "Wi-Fi", nic_send, nic_recv, nic_mac, nic_link };

extern int  dhcp_request(void);
extern void dhcp_set_broadcast_flag(int on);
extern void net_set_ip(uint32_t ip, uint32_t mask, uint32_t gw);
extern uint32_t net_get_ip(void);
extern uint32_t net_get_gw(void);
extern void net_config_source_set(int s);
extern void netdev_unpin(void);

static int go_online(void)
{
    g_connected = 1; g_eapol = 0; g_wqh = g_wqt = 0; g_wrx = g_wtx = 0; g_last_heard = g_last_probe = boot_ms();
    if (g_netdev < 0) g_netdev = netdev_register(&QCA_OPS, NET_BUS_WIFI, 2);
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
        SAY("No address from the router (sent %u frames: %u acknowledged, %u not, %u dropped; got %u back, %u undecryptable). save dmesg helps.",
            g_wtx, g_tx_ok, g_tx_noack, g_tx_drop, g_wrx, g_rx_decrypt + g_rx_nokey);
    return got ? 0 : -1;
}

/* ── join / leave ─────────────────────────────────────────────────────── */
static void link_down(void)               /* ath10k_bss_disassoc, sta removal, vdev stop */
{
    if (g_up && !g_dead && g_jb) {
        if (g_have_peer) {
            WORDS(0x5007, 94, 0);         /* vdev down */
            WORDS(0x6003, 99, 0, mac_lo(g_jb->bssid), mac_hi(g_jb->bssid), 0xffffffffu);
            WORDS(0x6002, 98, 0, mac_lo(g_jb->bssid), mac_hi(g_jb->bssid));
        }
        if (g_started) {
            g_vstop = 0;
            if (!WORDS(0x5006, 93, 0) && wait_for((volatile int *)&g_vstop, 3000)) WARN("the card did not confirm leaving the channel");
            WORDS(0x9001, 108, 0, 1);
        }
    }
    g_have_peer = g_started = 0;
}
static void forget_link(void)
{
    int was = g_connected;
    g_connected = 0;
    memset(g_ptk, 0, sizeof g_ptk); memset(g_gtk, 0, sizeof g_gtk); memset(g_ptk_new, 0, sizeof g_ptk_new);
    memset(g_pmk, 0, sizeof g_pmk); g_have_pmk = 0; g_have_tk = 0; g_have_gtk = 0; g_ptk_rekey = 0;
    g_eapol_protect = 0; g_kck = g_ptk;
    if (was && g_netdev >= 0) { net_set_ip(0, 0, 0); net_config_source_set(0); netdev_unpin(); }
}
static void leave(int send_deauth)
{
    if (!g_jb) return;
    g_connected = 0;
    if (send_deauth && g_up && !g_dead) {
        uint8_t f[26];
        mgmt_hdr(f, 0xc0, g_jb->bssid, g_jb->bssid);
        f[24] = 3; f[25] = 0;
        mgmt_tx(f, sizeof f);
        pump(60);
    }
    link_down();
    g_connected = 1; forget_link();
}
static uint16_t our_ht_cap(void)          /* ath10k_get_ht_cap, one stream, 20 MHz */
{
    uint16_t c = 0x000c;                  /* no spatial multiplexing power save */
    if (g_ht_cap & 0x02) c |= 0x0020;     /* short guard interval */
    if (g_ht_cap & 0x40) c |= 0x0001;     /* LDPC */
    if (g_ht_cap & 0x30) c |= 0x0100;     /* STBC, one stream in */
    return c;
}
static int peer_assoc(const bss_t *b)     /* ath10k_peer_assoc_prepare */
{
    uint8_t lr[16]; uint32_t nl = 0, flags = 1, rc = 0, caps = 0, mpdu = 0, dens = 0, mode;
    static const uint8_t known[] = { 2, 4, 11, 22, 12, 18, 24, 36, 48, 72, 96, 108 };
    for (uint32_t i = 0; i < sizeof known; i++) if (has_rate(b, known[i])) lr[nl++] = (uint8_t)(known[i] | (i < 4 ? 0x80 : 0));
    if (b->wmm) flags |= 2;
    if (b->sec != SEC_OPEN) flags |= 4;   /* wait for the 4-way handshake */
    mode = b->ch > 14 ? 0 : has_rate(b, 12) ? 1 : 2;
    if (g_ht) {
        static const uint8_t DENS[8] = { 0, 1, 1, 1, 2, 4, 8, 16 };       /* ath10k_parse_mpdudensity */
        uint16_t both = b->ht_cap & our_ht_cap();
        flags |= 0x1000; rc = 8; mode = b->ch > 14 ? 4 : 5;
        caps = (b->ht_cap & 0x000c) | (both & 0x0021);
        if (both & 0x0001) flags |= 0x10000;
        if (both & 0x0020) rc |= 4;
        mpdu = (1u << (13 + (b->ht_ampdu & 3))) - 1; dens = DENS[(b->ht_ampdu >> 2) & 7];
    }
    cmd(0x6005);
    uint8_t *p = tlv(101, 76);
    const uint32_t w[] = { 0, 1, (uint32_t)g_aid, flags, b->cap, 1, caps, mpdu, dens, rc, 1, 0, mode, 0, 0, nl, g_ht ? 8u : 0u };
    memcpy(p, b->bssid, 6);
    for (uint32_t i = 0; i < sizeof w / 4; i++) put32(p + 8 + 4 * i, w[i]);
    memcpy(tlv(17, (nl + 3) & ~3u), lr, nl);
    p = tlv(17, g_ht ? 8 : 0);
    if (g_ht) for (uint8_t i = 0; i < 8; i++) p[i] = i;
    tlv(102, 16);                         /* no 802.11ac rates */
    return cmd_send();
}
static int join_once(const bss_t *b, const uint8_t *pmk, int want_hs)
{
    g_auth_st = g_assoc_st = -1; g_aid = 0; g_eapol = 0; g_jrx = 0; g_got_auth = g_got_assoc = 0;
    g_connected = 0; g_lost = 0; g_have_tk = g_have_gtk = 0; g_bmiss = 0;
    g_eapol_protect = 0; g_kck = g_ptk;
    int rc = -1;
    g_ht = b->ht && b->wmm;               /* 802.11n needs WMM; with WPA2 it needs CCMP, which is all we join with */
    /* ath10k_vdev_start: onto the router's channel */
    g_vstart = 0; g_vstart_st = -1;
    cmd(0x5003);
    uint8_t *p = tlv(88, 72);
    put32(p + 8, b->bint ? b->bint : 100); put32(p + 12, 1);
    put_channel(tlv(80, 24), b->ch, g_ht ? (b->ch > 14 ? 4 : 5) : b->ch > 14 ? 0 : has_rate(b, 12) ? 1 : 2, 0);
    tlv(18, 0);
    if (cmd_send() || wait_for((volatile int *)&g_vstart, 3000)) { SAY("The card did not tune to channel %d.", b->ch); goto out; }
    if (g_vstart_st) { SAY("The card refused channel %d (status %d).", b->ch, g_vstart_st); goto out; }
    g_started = 1;
    WORDS(0x9001, 108, 0, 0);             /* stay awake */
    vdev_param(3, b->bint ? b->bint : 100);
    vdev_param(7, b->ch > 14 || (b->cap & 0x0400) ? 2 : 1);               /* slot time */
    vdev_param(8, (b->cap & 0x0020) ? 2 : 1);                             /* preamble */
    /* ath10k_peer_create */
    g_peer_map = 0; memcpy(g_peer_want, b->bssid, 6);
    if (WORDS(0x6001, 97, 0, mac_lo(b->bssid), mac_hi(b->bssid), 0) || wait_for((volatile int *)&g_peer_map, 3000)) { SAY("The card did not note the router's address."); g_have_peer = 1; goto out; }
    g_have_peer = 1;
    SAY("On channel %d. Authenticating...", b->ch);
    for (int t = 0; t < 3 && !g_got_auth; t++) {
        uint8_t f[30];
        mgmt_hdr(f, 0xb0, b->bssid, b->bssid);
        f[24] = 0; f[25] = 0; f[26] = 1; f[27] = 0; f[28] = 0; f[29] = 0;
        if (mgmt_tx(f, sizeof f) < 0) { SAY("The authentication frame did not go out."); goto out; }
        wait_for(&g_got_auth, 300);
    }
    if (g_auth_st < 0) {
        uint32_t ok = 0, bad = 0;
        for (uint32_t i = 0; i < MGF_N; i++) { ok += g_mg[i].state == 2; bad += g_mg[i].state == 3; }
        SAY("No answer to authentication (%u frames from the router heard; ours: %u acknowledged, %u not).", g_jrx, ok, bad);
        goto out;
    }
    if (g_auth_st) { SAY("The router refused authentication: status %d.", g_auth_st); goto out; }
    SAY("Authenticated. Associating...");
    for (int t = 0; t < 3 && !g_got_assoc; t++) {
        static uint8_t f[256];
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
        if (g_ht) {
            uint16_t hc = our_ht_cap();
            f[o] = 45; f[o + 1] = 26; memset(f + o + 2, 0, 26);
            put16(f + o + 2, hc); f[o + 4] = 0x1f; f[o + 5] = 0xff;       /* 64 KB aggregates, 8 us apart; MCS 0-7 */
            o += 28;
        }
        if (b->wmm) {
            static const uint8_t wmm[] = { 221, 7, 0x00, 0x50, 0xf2, 2, 0, 1, 0 };
            memcpy(f + o, wmm, sizeof wmm); o += (int)sizeof wmm;
        }
        if (mgmt_tx(f, (uint32_t)o) < 0) { SAY("The association frame did not go out."); goto out; }
        wait_for(&g_got_assoc, 400);
    }
    if (g_assoc_st < 0) { SAY("No answer to the association request."); goto out; }
    if (g_assoc_st) { SAY("The router refused the association: status %d.", g_assoc_st); goto out; }
    SAY("Associated, AID %d%s.", g_aid, g_ht ? ", 802.11n" : "");
    /* ath10k_bss_assoc */
    if (peer_assoc(b) || WORDS(0x5005, 92, 0, (uint32_t)g_aid, mac_lo(b->bssid), mac_hi(b->bssid)) || !g_jb || peer_param(0xff, 1)) { SAY("The card did not take the connection's settings."); goto out; }
    if (b->sec == SEC_OPEN) { peer_param(3, 1); SAY("Joined the open network."); return go_online() < 0 ? -3 : 0; }
    SAY("Waiting for the router's first handshake message (EAPOL 1 of 4)...");
    wait_for(&g_eapol, 3000);
    if (!g_eapol) { SAY("No handshake message came."); goto out; }
    if (!want_hs) { SAY("The router started the WPA2 handshake (no password given, so it stops here)."); rc = 0; goto out; }
    if ((rc = handshake(pmk)) == 0) {
        SAY("Connected to %s with WPA2.", b->ssid);
        return go_online() < 0 ? -3 : 0;
    }
out:
    if (g_dead) { SAY("The card stopped answering. `wifi start` starts it again."); g_up = 0; }
    link_down();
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
    if (!g_nbss || pick(want) < 0) { if (qca_scan(line) < 0) return -1; g_line = line ? line : quiet_line; }
    int i = pick(want);
    if (i < 0) { SAY("\"%s\" was not in the scan. Check the name (capitals count), or move closer.", want); return -1; }
    if (g_connected) { SAY("Leaving %s first.", g_jb->ssid); leave(1); }
    if (!g_up || !alive()) { if (qca_start(line) < 0) return -1; g_line = line ? line : quiet_line; }
    g_cur = g_bss[i]; g_jb = &g_cur;
    const bss_t *b = g_jb;
    SAY("Joining %s: %s, channel %d, %d dBm, %s.", b->ssid[0] ? b->ssid : "(hidden)", mac_str(b->bssid), b->ch, b->rssi, SEC_NAME[b->sec]);
    if (b->sec == SEC_WEP || b->sec == SEC_WPA || b->sec == SEC_WPA3) { SAY("%s networks are not supported yet: open and WPA2 only.", SEC_NAME[b->sec]); return -1; }
    if (b->sec == SEC_WPA2 && !b->psk) { SAY("This WPA2 network does not offer a password login (PSK): not supported."); return -1; }
    if (b->sec == SEC_WPA2 && !b->ccmp) { SAY("This network encrypts with TKIP only, which is not supported. Set the router to WPA2 with AES."); return -1; }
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
    memset(pmk, 0, sizeof pmk); 
    return rc == -3 ? -1 : rc;
}
int qca_join(const char *ssid, const char *pass, line_fn line) { return join_common(ssid, pass, 0, line); }
int qca_join_pmk(const char *ssid, const uint8_t pmk[32], line_fn line) { return join_common(ssid, 0, pmk, line); }

/* ── what the rest of HavenDOS asks (drivers/wlan.c) ──────────────────── */
int qca_disconnect(line_fn line)
{
    g_line = line ? line : quiet_line;
    if (!g_connected || !g_jb) { SAY("Wi-Fi is not connected."); return -1; }
    SAY("Disconnected from %s.", g_jb->ssid);
    leave(1);
    return 0;
}
int  qca_running(void)   { return (g_up && !g_dead); }
int  qca_connected(void) { return g_connected && g_jb; }
const char *qca_ssid(void) { return g_connected && g_jb ? g_jb->ssid : ""; }
int  qca_signal(void)    { return g_connected && g_jb ? g_jb->rssi : 0; }
int  qca_netdev(void)    { return g_netdev; }
int  qca_current_pmk(uint8_t out[32]) { if (!g_connected || !g_have_pmk) return 0; memcpy(out, g_pmk, 32); return 1; }
int  qca_scan_count(void) { return g_nbss; }
int  qca_scan_entry(int i, char name[33], int *rssi, int *locked, int *joinable)
{
    if (i < 0 || i >= g_nbss) return 0;
    const bss_t *b = &g_bss[i];
    memcpy(name, b->ssid, 33);
    if (rssi) *rssi = b->rssi;
    if (locked) *locked = b->sec != SEC_OPEN;
    if (joinable) *joinable = b->sec == SEC_OPEN || (b->sec == SEC_WPA2 && b->psk && b->ccmp);
    return 1;
}
int qca_net_security(const char *want, line_fn line)
{
    if (!g_nbss && qca_scan(line) < 0) return -1;
    int i = pick(want);
    return i < 0 ? -1 : g_bss[i].sec;
}
/* the chip picks its rates itself; there is nothing to hold it to */
void qca_set_rate_auto(int on) { (void)on; }
int  qca_rate_auto(void) { return 1; }
/* from a kpoll client, about once a second: frames, rekeys, and whether
   the router went away. 1 once when the connection was lost (and left). */
int qca_service(uint16_t *reason)
{
    if (!g_connected || !g_jb) return 0;
    if (!g_in_eapol) { poll(); if (g_eapol) eapol_connected(); }
    if (!alive() && !g_lost) { g_lost = 1; g_lost_reason = 0xfffc; g_up = 0; }
    /* The firmware need not pass beacons on once connected, so silence alone
       proves nothing: after 5 s ask the router directly, every 2 s. */
    uint32_t now = boot_ms(), quiet = now - g_last_heard;
    if (!g_lost && quiet > 5000 && now - g_last_probe > 2000) {
        uint8_t f[64]; int o = 24, sl = (int)strlen(g_jb->ssid), n1 = g_jb->nrates > 8 ? 8 : g_jb->nrates;
        mgmt_hdr(f, 0x40, g_jb->bssid, g_jb->bssid);
        f[o++] = 0; f[o++] = (uint8_t)(sl > 28 ? 0 : sl); if (sl <= 28) { memcpy(f + o, g_jb->ssid, (uint32_t)sl); o += sl; }
        f[o++] = 1; f[o++] = (uint8_t)n1; memcpy(f + o, g_jb->rates, (uint32_t)n1); o += n1;
        g_last_probe = now;
        mgmt_tx(f, (uint32_t)o);
    }
    if (!g_lost && quiet > 15000) { g_lost = 1; g_lost_reason = 0xffff; }
    if (!g_lost) return 0;
    if (reason) *reason = g_lost_reason;
    klog(KLOG_WARN, "qca: lost %s (%s %u)", g_jb->ssid, g_lost_reason == 0xffff ? "nothing heard for 15 s" :
         g_lost_reason == 0xfffc ? "the card stopped answering" : g_lost_reason == 0xfffe ? "the router no longer acknowledges" : "reason", (uint32_t)g_lost_reason);
    leave(0);
    g_lost = 0;
    return 1;
}
int qca_status(line_fn line)
{
    g_line = line ? line : quiet_line;
    if (!g_connected || !g_jb) return -1;
    uint32_t ip = net_get_ip(), gw = net_get_gw();
    SAY("Connected to %s (%s), channel %d, %s, %d dBm. Qualcomm QCA9377.", g_jb->ssid, mac_str(g_jb->bssid), g_jb->ch,
        SEC_NAME[g_jb->sec], g_jb->rssi);
    SAY("Address %u.%u.%u.%u, router %u.%u.%u.%u.", ip & 255, (ip >> 8) & 255, (ip >> 16) & 255, ip >> 24, gw & 255, (gw >> 8) & 255, (gw >> 16) & 255, gw >> 24);
    SAY("Sent %u frames: %u acknowledged, %u not, %u dropped by the card, %u refused (queue full).", g_wtx, g_tx_ok, g_tx_noack, g_tx_drop, g_tx_full);
    SAY("Received %u of %u: %u bad, %u failed decryption, %u without a key, %u unencrypted, %u offloaded, %u other format, %u unknown buffers, %u queue full.",
        g_wrx, g_rx_msdu, g_rx_bad, g_rx_decrypt, g_rx_nokey, g_rx_plain, g_rx_offl, g_rx_decap, g_rx_lost, g_wq_full);
    SAY("Rates: the card's choice, %s. New keys from the router: %u group, %u pairwise (%u refused). Beacon losses %u, card events %u/%u.",
        g_ht ? "802.11n, 72 Mb/s at most" : "54 Mb/s at most", g_rekey_group, g_rekey_ptk, g_rekey_bad, g_bmiss, g_wmi_ev, g_htt_ev);
    return 0;
}
/* `wifi probe`/`wifi`: what is there, without starting it */
int qca_probe(line_fn line)
{
    g_line = line ? line : quiet_line;
#ifndef QCA_TEST
    if (!qca_present()) {
        SAY("No Qualcomm QCA9377 (168C:0042) on this machine.");
        for (int i = 0; i < pci_count(); i++) {
            const pci_dev_t *d = pci_get(i);
            if (d && d->vendor == QCA_VID) SAY("Qualcomm device %04x:%04x at %02x:%02x.%x: another chip, which has no driver yet.", (uint32_t)d->vendor, (uint32_t)d->device, (uint32_t)d->bus, (uint32_t)d->dev, (uint32_t)d->fn);
        }
        return -1;
    }
    uint32_t v = pci_cfg_read32(g_pci->bus, g_pci->dev, g_pci->fn, 0x2c);
    SAY("Qualcomm QCA9377 at %02x:%02x.%x, maker %04x:%04x. %s. Firmware built in (%u bytes).", (uint32_t)g_pci->bus, (uint32_t)g_pci->dev, (uint32_t)g_pci->fn,
        v & 0xffff, v >> 16, g_up ? "Running" : "Not started (wifi start)", FW_SIZE);
#endif
    return 0;
}

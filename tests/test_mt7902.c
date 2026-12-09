/* tests/test_mt7902.c -- v0.9.15.5: drivers/mt7902.c against a pretend
 * MT7902. QEMU has no such card, so this is the only place the step-1
 * logic runs before the HP: the ownership handshake on LPCTL, the L1
 * remap window (0xfe24c picks which 64 KB of the chip shows at 0x40000),
 * the chip id read through it, and the Wi-Fi subsystem reset. Plus the
 * ways the real thing can go wrong: no card, a card that answers all
 * ones, a card that never hands itself over, a reset that never ends. */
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
        if (off == 0xd4300u + 15 * 16 + 8 || off == 0xd4300u + 16 * 16 + 8) sim_txq(off - 8, v);
        if (off == 0xd420cu && v == ~0u) { sim_reg[(0xd4300u + 15 * 16 + 12) / 4] = 0; sim_reg[(0xd4300u + 16 * 16 + 12) / 4] = 0; }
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
static void sim_cmd(const uint8_t *m, uint32_t len)
{
    uint32_t t0 = *(const uint32_t *)m, t1 = *(const uint32_t *)(m + 4);
    if ((t0 & 0xffff) != len || ((t0 >> 23) & 3) != 2 || ((t0 >> 25) & 0x7f) != 0x20 ||
        !(t1 >> 31) || ((t1 >> 16) & 3) != 1 || (m[32] | m[33] << 8) != len - 32 ||
        (m[34] | m[35] << 8) != 0x8000 || m[37] != 0xa0) sim_bad_hdr++;
    uint8_t cid = m[36], seq = m[39];
    const uint8_t *pl = m + 64;
    sim_cmds[cid]++;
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
    ok("the MAC address was read from the firmware's answer", strstr(out, "MAC address 0:c:43:79:2:9a") != 0);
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

    printf("\n%d/%d passed\n", total - fails, total);
    return fails != 0;
}

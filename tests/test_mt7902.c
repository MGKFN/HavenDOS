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
#include "../include/pci.h"

/* ── the pretend chip ── */
static int  sim_present = 1, sim_dead, sim_stuck_fw, sim_reset_hangs;
static uint32_t sim_lpctl_sync, sim_remap, sim_wfsys = 0x11, sim_writes_remap;
static uint32_t sim_bad_reads;   /* window reads with a remap the driver did not set */
static uint32_t rr(uint32_t off)
{
    if (sim_dead) return 0xffffffffu;
    if (off == 0xe0010u) return sim_lpctl_sync ? 4u : 0u;
    if (off == 0xe00f0u) return 0;
    if (off == 0xfe24cu) return sim_remap;
    if (off >= 0x40000u && off < 0x50000u) {
        uint32_t a = (sim_remap & 0xffffu) << 16 | (off - 0x40000u);
        if (a == 0x70010200u) return 0x7902;
        if (a == 0x70010204u) return 0x8a10000u | 0x00;
        if (a == 0x70010020u) return 0;
        if (a == 0x18000140u) return sim_wfsys;
        sim_bad_reads++;
        return 0xdeadbeefu;
    }
    return 0;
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

#include "../drivers/mt7902.c"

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

    printf("\n%d/%d passed\n", total - fails, total);
    return fails != 0;
}

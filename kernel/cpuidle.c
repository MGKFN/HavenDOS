/* kernel/cpuidle.c -- v0.9.18.4: how the processor rests, and how fast it runs.

   Kyan's HP sat at "45-55% busy" with its fans on all the time, with or
   without ACPI. HavenDOS rested only with `hlt`, which is C1: the lightest
   rest an Intel core has. Windows and Linux (intel_idle) ask for deeper
   ones with MWAIT -- C6, C8, C10 -- where the core turns its clocks and
   then its power off, and the package follows when every core does.

   MWAIT's hint picks the state: CPUID leaf 5 lists, per C-state, how many
   sub-states the processor has (EDX, a nibble each; nibble 1 is C1 and
   hint 0x00, nibble 2 hint 0x10, nibble 3 hint 0x20 (C6), ... nibble 7
   hint 0x60 (C10)). The deepest one listed is used. A state the firmware
   does not allow is demoted by the processor itself, so asking for too
   deep is safe.

   One thing is not: in deep C-states an old local APIC timer STOPS. Since
   0.9.18.1 that timer is the tick on the HP, so deep states are used only
   when CPUID says the APIC timer always runs (ARAT, leaf 6 EAX bit 2).
   Without ARAT HavenDOS stays at C1.

   Speed: the processor also never lowered its clock. Intel's "Speed
   Shift" (HWP) lets it choose its own speed; HavenDOS turns it on and
   asks for "balanced" (energy-performance preference 0x80).

   `nomwait` and `nohwp` on the boot line leave either alone. */
#include "../include/types.h"
#include "../include/klog.h"

static int      g_mwait;           /* 1: rest with MWAIT */
static uint32_t g_hint;            /* MWAIT hint (EAX) */
static int      g_cstate;          /* the C-state that hint names */
static int      g_hwp;             /* 1: Speed Shift on (by us or the firmware) */
static uint32_t g_epp = 0xFFFFFFFFu;
int g_no_mwait, g_no_hwp;          /* boot options */

static void cpuidl(uint32_t leaf, uint32_t *a, uint32_t *b, uint32_t *c, uint32_t *d)
{
    __asm__ volatile("cpuid" : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d) : "a"(leaf), "c"(0));
}
static uint64_t rdmsr_(uint32_t m)
{
    uint32_t lo, hi;
    __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(m));
    return ((uint64_t)hi << 32) | lo;
}
static void wrmsr_(uint32_t m, uint64_t v)
{
    __asm__ volatile("wrmsr" :: "c"(m), "a"((uint32_t)v), "d"((uint32_t)(v >> 32)));
}

static int is_intel(void)
{
    uint32_t a, b, c, d;
    cpuidl(0, &a, &b, &c, &d);
    return b == 0x756E6547u && d == 0x49656E69u && c == 0x6C65746Eu;   /* GenuineIntel */
}

static uint64_t g_req;                                  /* what hwp_init() asked for */
static void hwp_init(uint32_t max_leaf)
{
    uint32_t a, b, c, d;
    if (g_no_hwp || max_leaf < 6) return;
    cpuidl(6, &a, &b, &c, &d);
    if (!(a & (1u << 7))) return;                       /* no HWP */
    int has_epp = (a >> 10) & 1;
    if (!(rdmsr_(0x770) & 1)) wrmsr_(0x770, 1);         /* IA32_PM_ENABLE */
    uint64_t cap = rdmsr_(0x771);                       /* IA32_HWP_CAPABILITIES */
    uint32_t highest = (uint32_t)(cap & 0xFF), lowest = (uint32_t)((cap >> 24) & 0xFF);
    if (!highest) return;
    uint64_t req = (uint64_t)lowest | ((uint64_t)highest << 8);   /* desired 0: the CPU picks */
    if (has_epp) { req |= (uint64_t)0x80 << 24; g_epp = 0x80; }
    wrmsr_(0x774, req);                                 /* IA32_HWP_REQUEST */
    g_req = req;
    g_hwp = 1;
    klog(KLOG_OK, "cpu: Speed Shift on (ratio %u..%u, preference %s)",
         lowest, highest, has_epp ? "balanced" : "none");
}

/* ── speed while a game draws ────────────────────────────────────────
   "Balanced" lets the processor slow down in the pause between two frames,
   and it is still slow when the next one starts. While an app draws picture
   after picture (cpu_speed_games(), from its frame) the preference is close
   to "performance"; half a second after the last one it is balanced again,
   and so is the fan. Each core has its own setting: the others look here
   when they are woken. */
#define EPP_REST  0x80u
#define EPP_GAMES 0x20u
static volatile uint32_t g_want = EPP_REST;
static uint32_t g_games_us;
static int g_asked;
extern uint32_t kpoll_clock_us(void);
void cpu_speed_here(void)
{
    if (!g_epp) return;
    uint64_t want = (g_req & ~((uint64_t)0xFF << 24)) | (uint64_t)g_want << 24;
    if (rdmsr_(0x774) != want) wrmsr_(0x774, want);
}
void cpu_speed_games(void)
{
    if (!g_epp) return;
    g_games_us = kpoll_clock_us(); g_asked = 1;
    if (g_want != EPP_GAMES) { g_want = EPP_GAMES; cpu_speed_here(); }
}
static void speed_rest(void)
{
    if (!g_asked || kpoll_clock_us() - g_games_us < 500000u) return;
    g_asked = 0; g_want = EPP_REST; cpu_speed_here();
}

static void mwait_init(uint32_t max_leaf)
{
    uint32_t a, b, c, d;
    if (g_no_mwait || max_leaf < 5) return;
    cpuidl(1, &a, &b, &c, &d);
    if (!(c & (1u << 3))) return;                       /* no MONITOR/MWAIT */
    cpuidl(5, &a, &b, &c, &d);
    if (!(c & 1)) return;                               /* sub-states not listed */
    int arat = 0;
    if (max_leaf >= 6) { uint32_t a6, b6, c6, d6; cpuidl(6, &a6, &b6, &c6, &d6); arat = (a6 >> 2) & 1; }
    extern int lapic_timer_active(void);
    int deepest = 1;
    for (int k = 7; k >= 1; k--)
        if ((d >> (4 * k)) & 0xF) { deepest = k; break; }
    if (lapic_timer_active() && !arat) deepest = 1;     /* the tick would stop */
    uint32_t subs = (d >> (4 * deepest)) & 0xF;
    g_hint = ((uint32_t)(deepest - 1) << 4) | (subs ? subs - 1 : 0);
    static const int cnames[8] = { 0, 1, 3, 6, 7, 8, 9, 10 };   /* Intel's usual names */
    g_cstate = cnames[deepest];
    g_mwait = 1;
    klog(KLOG_OK, "cpu: rests in C%d (MWAIT hint %x)%s", g_cstate, g_hint,
         arat ? "" : ", no always-running APIC timer");
}

void cpu_idle_init(void)
{
    uint32_t a, b, c, d;
    cpuidl(0, &a, &b, &c, &d);
    uint32_t max_leaf = a;
    if (!is_intel()) return;
    mwait_init(max_leaf);
    hwp_init(max_leaf);
}

/* One rest, until the next interrupt. Interrupts are on (the caller
   checked), so MWAIT wakes on one just as hlt does; ECX stays 0, because
   QEMU refuses MWAIT's extensions with #GP even where CPUID offers them. */
static volatile uint32_t g_monitor_line[16] __attribute__((aligned(64)));
void cpu_rest(void)
{
    { extern void smp_idle(void) __attribute__((weak)); if (smp_idle) smp_idle(); }
    speed_rest();
    if (!g_mwait) { __asm__ volatile("hlt"); return; }
    __asm__ volatile(".byte 0x0f, 0x01, 0xc8"              /* monitor */
                     :: "a"(g_monitor_line), "c"(0), "d"(0));
    __asm__ volatile(".byte 0x0f, 0x01, 0xc9"              /* mwait */
                     :: "a"(g_hint), "c"(0) : "memory");
}

/* for `irq` */
int cpu_rest_cstate(void) { return g_mwait ? g_cstate : 1; }
int cpu_rest_mwait(void) { return g_mwait; }
uint32_t cpu_rest_hint(void) { return g_hint; }
int cpu_speed_shift(void) { return g_hwp; }
uint32_t cpu_speed_epp(void) { return g_epp; }

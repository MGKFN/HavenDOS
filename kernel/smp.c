/* kernel/smp.c -- the other processor cores.

   HavenDOS ran on one core of however many the PC has. It still does: the
   kernel, its drivers and every app keep to the core that booted, and know
   nothing of the others. The others do one thing, smp_run() (include/smp.h):
   the same piece of calculation many times over, each core taking the next
   one that is left. 3D (kernel/gl.c) is drawn that way, and big pictures are
   copied that way. Nobody gets a fixed share: in a processor with fast and
   efficient cores the fast ones simply take more pieces. The two threads of a
   core with hyper-threading are two cores here.

   STARTING ONE. A core wakes in 16-bit mode at an address below 1 MB, so a
   page there is borrowed for as long as it takes. The ap_t0 code goes from
   there to the mode the main core is in, with its page tables, and calls
   ap_main(). Which cores there are is in ACPI's MADT.

   WAITING. A core with nothing to do sleeps: MWAIT on the word that a new
   job changes, where cpuidle.c uses it too, else hlt and an interrupt to
   wake it. For 100 ms after the last job they sleep lightly, to be there
   for the next frame; then as deeply as the main core does.

   IF SOMETHING GOES WRONG. When a core faults, the main core does that
   piece once more: if that faults too, it is a fault in the app like any
   other. A core that does not answer for seconds is not used again. `nosmp` on the boot line leaves them all off. */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/klog.h"
#include "../include/smp.h"

#define MAXCPU     32                      /* the main core included */
#define AP_STACK   32768u
#define VEC_WAKE   0xF0
#define CLOSED     0xFFFFu
#define KIND_FAST  0x40u                   /* CPUID 1Ah, where a processor has two kinds of core */
#define KIND_EFFI  0x20u

typedef struct {
    uint32_t apic;
    volatile uint32_t up, asleep, dead;
    volatile int      item, lost;          /* the piece it is at, and one it faulted in; -1 for none */
    uint32_t          faults;
    volatile uint32_t did;
    uintptr_t         fault_ip, fault_at;
    uint8_t          *stack;
    uint32_t          kind;                /* KIND_... */
    uint64_t          a0, m0, a1, m1;      /* the clock counters around its part of the self-test */
} __attribute__((aligned(64))) cpu_t;

int g_no_smp;
static cpu_t g_cpu[MAXCPU];                /* [0]: the main core */
static int   g_n = 1, g_found = 1, g_live = 1;
static const char *g_why = "not started";

/* the job. g_next: its number << 16 | the next piece. Pieces are taken with
   cmpxchg on the whole word, so a core that was late for one job can never
   take a piece of the next; CLOSED while a job is being written down. */
static volatile uint32_t g_next __attribute__((aligned(64))) = CLOSED;
static volatile uint32_t g_done __attribute__((aligned(64)));
static volatile uint32_t g_wake __attribute__((aligned(64)));   /* changes when there is something to look at */
static struct { void (*volatile fn)(void *, int); void *volatile arg; volatile uint32_t n; volatile uintptr_t cr3; } g_job __attribute__((aligned(64)));
static int g_busy, g_hot;
static uint32_t g_last_us, g_jobs, g_mwait_on, g_hint;

extern uint32_t kpoll_clock_us(void);
extern uint32_t tsc_khz(void);
extern void     udelay(uint32_t us);
extern void    *pmm_alloc_contig(uint32_t nblocks);
extern int      lapic_init(void);
extern uint32_t acpi_table(const char *sig);
extern int      cpu_rest_mwait(void);
extern uint32_t cpu_rest_hint(void);
extern void     cpu_speed_here(void);
extern void    *vmm_kernel_space(void);                      /* include/vmm.h */

static inline void pause_(void) { __asm__ volatile("pause"); }
static inline void fence(void)
{
#ifdef __x86_64__
    __asm__ volatile("lock; orl $0, (%%rsp)" ::: "memory", "cc");
#else
    __asm__ volatile("lock; orl $0, (%%esp)" ::: "memory", "cc");
#endif
}
static inline uint32_t cas(volatile uint32_t *p, uint32_t old, uint32_t new_)
{
    uint32_t was;
    __asm__ volatile("lock; cmpxchgl %2, %1" : "=a"(was), "+m"(*p) : "r"(new_), "0"(old) : "memory", "cc");
    return was;
}
static inline void inc(volatile uint32_t *p) { __asm__ volatile("lock; incl %0" : "+m"(*p) :: "memory", "cc"); }
static inline uint64_t tsc(void) { uint32_t a, d; __asm__ volatile("rdtsc" : "=a"(a), "=d"(d)); return (uint64_t)d << 32 | a; }
static uint64_t rdmsr_(uint32_t m) { uint32_t a, d; __asm__ volatile("rdmsr" : "=a"(a), "=d"(d) : "c"(m)); return (uint64_t)d << 32 | a; }
static void wrmsr_(uint32_t m, uint64_t v) { __asm__ volatile("wrmsr" :: "c"(m), "a"((uint32_t)v), "d"((uint32_t)(v >> 32))); }
#define RD(reg) ({ uintptr_t v_; __asm__ volatile("mov %%" reg ", %0" : "=r"(v_)); v_; })

/* ── the local APIC: every core sees its own at the same address ─────── */
static volatile uint32_t *g_apic;
#define AP_ID   (0x020 / 4)
#define AP_TPR  (0x080 / 4)
#define AP_EOI  (0x0B0 / 4)
#define AP_SVR  (0x0F0 / 4)
#define AP_ICR  (0x300 / 4)
#define AP_ICRH (0x310 / 4)
#define AP_LVT0 (0x350 / 4)
static void send(uint32_t apic, uint32_t what)
{
    uintptr_t fl;
    __asm__ volatile("pushf; pop %0; cli" : "=r"(fl) :: "memory");
    for (int i = 0; i < 100000 && (g_apic[AP_ICR] & 0x1000u); i++) pause_();
    g_apic[AP_ICRH] = apic << 24;
    g_apic[AP_ICR] = what;
    if (fl & 0x200) __asm__ volatile("sti");
}

/* ── from power-up to C ──────────────────────────────────────────────── */
__asm__(
".text\n.balign 16\n"
".code16\n"
"ap_t0:\n"
"  cli\n  cld\n"
"  movw %cs, %ax\n  movw %ax, %ds\n"
"  xorl %ebx, %ebx\n  movw %ax, %bx\n  shll $4, %ebx\n"       /* where this page is */
"  lgdtl (ap_tgdtr - ap_t0)\n"
"  movl %cr0, %eax\n  andl $0x9FFFFFFF, %eax\n  orl $1, %eax\n  movl %eax, %cr0\n"   /* caches on, protected mode */
"  ljmpl *(ap_tfar - ap_t0)\n"
".code32\n"
"ap_t32:\n"
"  movw $0x10, %ax\n  movw %ax, %ds\n  movw %ax, %es\n  movw %ax, %ss\n  movw %ax, %fs\n  movw %ax, %gs\n"
"  movl (ap_tcr4 - ap_t0)(%ebx), %eax\n  movl %eax, %cr4\n"
"  movl (ap_tcr3 - ap_t0)(%ebx), %eax\n  movl %eax, %cr3\n"
#ifdef __x86_64__
"  movl $0xC0000080, %ecx\n  movl (ap_tefer - ap_t0)(%ebx), %eax\n  xorl %edx, %edx\n  wrmsr\n"
"  movl (ap_tcr0 - ap_t0)(%ebx), %eax\n  movl %eax, %cr0\n"
"  ljmpl *(ap_tfar2 - ap_t0)(%ebx)\n"
".code64\n"
"ap_t64:\n"
"  movl %ebx, %ebx\n"
"  movq (ap_tstack - ap_t0)(%rbx), %rsp\n"
"  lgdt (ap_tkgdt - ap_t0)(%rbx)\n"
"  movw $0x10, %ax\n  movw %ax, %ds\n  movw %ax, %es\n  movw %ax, %ss\n"
"  movl (ap_tidx - ap_t0)(%rbx), %edi\n"
"  movq (ap_tentry - ap_t0)(%rbx), %rax\n"
"  xorl %ebp, %ebp\n"
"  pushq $0\n  pushq $0x08\n  pushq %rax\n  lretq\n"           /* into ap_main, as if called */
#else
"  movl (ap_tcr0 - ap_t0)(%ebx), %eax\n  movl %eax, %cr0\n"
"  movl (ap_tstack - ap_t0)(%ebx), %esp\n"
"  lgdtl (ap_tkgdt - ap_t0)(%ebx)\n"
"  movw $0x10, %ax\n  movw %ax, %ds\n  movw %ax, %es\n  movw %ax, %ss\n  movw %ax, %fs\n  movw %ax, %gs\n"
"  xorl %ebp, %ebp\n"
"  subl $8, %esp\n"
"  pushl (ap_tidx - ap_t0)(%ebx)\n  pushl $0\n"
"  pushl $0x08\n  pushl (ap_tentry - ap_t0)(%ebx)\n  lret\n"
".code32\n"
#endif
".balign 16\n"
"ap_tgdt:   .quad 0, 0x00CF9A000000FFFF, 0x00CF92000000FFFF, 0x00AF9A000000FFFF\n"
"ap_tgdtr:  .word 31\n  .long 0\n"
"ap_tfar:   .long 0\n  .word 0x08\n"
"ap_tfar2:  .long 0\n  .word 0x18\n"
".balign 16\n"
"ap_tstack: .quad 0\n"
"ap_tentry: .quad 0\n"
"ap_tcr0:   .long 0\n"
"ap_tcr3:   .long 0\n"
"ap_tcr4:   .long 0\n"
"ap_tefer:  .long 0\n"
"ap_tidx:   .long 0\n"
".balign 16\n"
"ap_tkgdt:  .skip 16\n"
"ap_t1:\n"
);
#ifndef __x86_64__
__asm__(".text\nap_t64:\n");                /* named, never reached */
#endif
extern uint8_t ap_t0[], ap_t1[], ap_t32[], ap_t64[], ap_tgdt[], ap_tgdtr[], ap_tfar[], ap_tfar2[], ap_tstack[], ap_tentry[],
               ap_tcr0[], ap_tcr3[], ap_tcr4[], ap_tefer[], ap_tidx[], ap_tkgdt[];

/* ── what can interrupt one: the wake-up, and its own faults ─────────── */
volatile uint32_t *smp_eoi_reg __attribute__((used));
__asm__(
".text\n"
#ifdef __x86_64__
"ap_i_ign:   iretq\n"
"ap_i_wake:  pushq %rax\n  movq smp_eoi_reg(%rip), %rax\n  movl $0, (%rax)\n  popq %rax\n  iretq\n"
"ap_i_err:   addq $8, %rsp\n"
"ap_i_flt:   movq (%rsp), %rdi\n  andq $-16, %rsp\n  cld\n  call smp_ap_fault\n"
#else
"ap_i_ign:   iret\n"
"ap_i_wake:  pushl %eax\n  movl smp_eoi_reg, %eax\n  movl $0, (%eax)\n  popl %eax\n  iret\n"
"ap_i_err:   addl $4, %esp\n"
"ap_i_flt:   movl (%esp), %eax\n  andl $-16, %esp\n  cld\n  subl $12, %esp\n  pushl %eax\n  call smp_ap_fault\n"
#endif
);
extern uint8_t ap_i_ign[], ap_i_wake[], ap_i_err[], ap_i_flt[];
static uint32_t g_idt[256 * sizeof(uintptr_t) / 2] __attribute__((aligned(16)));
static struct { uint16_t limit; uintptr_t base; } __attribute__((packed)) g_idtr;
static void gate(int v, const uint8_t *to)
{
    uintptr_t a = (uintptr_t)to;
    uint32_t *e = g_idt + (unsigned)v * (sizeof(uintptr_t) / 2);
    e[0] = 0x00080000u | (uint32_t)(a & 0xFFFF);
    e[1] = ((uint32_t)a & 0xFFFF0000u) | 0x8E00u;
#ifdef __x86_64__
    e[2] = (uint32_t)(a >> 32); e[3] = 0;
#endif
}

static cpu_t *here(void)
{
    uint32_t id = g_apic[AP_ID] >> 24;
    for (int i = 1; i < g_n; i++) if (g_cpu[i].apic == id) return &g_cpu[i];
    return 0;
}
/* A piece that faulted: the main core does it again after the others are
   done, and this one starts over, with an empty stack, at the next job. */
static void ap_loop(cpu_t *c) __attribute__((noreturn, used));
void smp_ap_fault(uintptr_t ip) __attribute__((used, noreturn));
void smp_ap_fault(uintptr_t ip)
{
    cpu_t *c = here();
    if (!c) for (;;) __asm__ volatile("cli; hlt");
    c->fault_ip = ip; c->fault_at = RD("cr2"); c->faults++;
    if (c->item >= 0) {
        c->lost = c->item; c->item = -1;
        fence();
        inc(&g_done);
    }
#ifdef __x86_64__
    __asm__ volatile("movq %0, %%rsp\n xorl %%ebp, %%ebp\n call ap_loop" :: "r"(c->stack + AP_STACK), "D"(c));
#else
    __asm__ volatile("movl %0, %%esp\n xorl %%ebp, %%ebp\n subl $12, %%esp\n pushl %1\n call ap_loop" :: "r"(c->stack + AP_STACK), "r"(c));
#endif
    __builtin_unreachable();
}

/* ── pieces ──────────────────────────────────────────────────────────── */

static void work(cpu_t *c, uint32_t job)
{
    for (;;) {
        uint32_t v = g_next;
        void (*fn)(void *, int) = g_job.fn;
        void *arg = g_job.arg;
        uint32_t n = g_job.n;
        if (v >> 16 != job || (v & 0xFFFFu) == CLOSED || (v & 0xFFFFu) >= n) return;
        if (cas(&g_next, v, v + 1) != v) { pause_(); continue; }
        c->item = (int)(v & 0xFFFFu);
        fn(arg, (int)(v & 0xFFFFu));
        c->item = -1;
        c->did++;
        inc(&g_done);
    }
}

/* until g_wake is no longer `seen`, or something else woke it */
static void rest(cpu_t *c, uint32_t seen)
{
    if (g_mwait_on) {
        __asm__ volatile(".byte 0x0f, 0x01, 0xc8" :: "a"(&g_wake), "c"(0), "d"(0));     /* monitor */
        if (g_wake != seen) return;
        __asm__ volatile(".byte 0x0f, 0x01, 0xc9" :: "a"(g_hot ? 0u : g_hint), "c"(0) : "memory");   /* mwait */
        return;
    }
    c->asleep = 1;
    fence();
    if (g_wake == seen) __asm__ volatile("sti; hlt; cli" ::: "memory");
    c->asleep = 0;
}

static void cpuid_(uint32_t l, uint32_t *r)
{
    __asm__ volatile("cpuid" : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]) : "a"(l), "c"(0));
}
/* of the core this runs on; 0 when they are all alike */
static uint32_t kind_here(void)
{
    uint32_t r[4], most;
    cpuid_(0, r); most = r[0];
    if (most < 0x1Au) return 0;
    cpuid_(7, r);
    if (!(r[3] & (1u << 15))) return 0;
    cpuid_(0x1A, r);
    return r[0] >> 24;
}

static uint32_t g_fcw_mx[2];
static uint64_t g_pat;
static void ap_main(int k) __attribute__((used, noreturn));
static void ap_main(int k)
{
    cpu_t *c = &g_cpu[k];
    __asm__ volatile("lidt %0" :: "m"(g_idtr));
    if (g_pat) wrmsr_(0x277, g_pat);                         /* write-combining is entry 4 on the main core */
    __asm__ volatile("mov %0, %%cr3" :: "r"(RD("cr3")) : "memory");
    g_apic[AP_SVR] = 0x1FFu;
    g_apic[AP_LVT0] = 0x10000u;                              /* the old interrupt controller is the main core's */
    g_apic[AP_TPR] = 0;
    c->item = c->lost = -1;
    c->kind = kind_here();
    ap_loop(c);
}
static void ap_loop(cpu_t *c)
{
    __asm__ volatile("fninit; fldcw %0" :: "m"(g_fcw_mx[0]));
#ifdef __SSE2__
    __asm__ volatile("ldmxcsr %0" :: "m"(g_fcw_mx[1]));
#endif
    uint32_t seen = g_wake;
    fence();
    c->up = 1;
    uint64_t spin = tsc_khz() / 40u;                         /* 25 us: the next job is often right behind */
    for (;;) {
        uint64_t t = tsc();
        while (g_wake == seen && tsc() - t < spin) pause_();
        while (g_wake == seen) rest(c, seen);
        seen = g_wake;
        cpu_speed_here();
        uint32_t v = g_next;
        if ((v & 0xFFFFu) == CLOSED || (v & 0xFFFFu) >= g_job.n) { spin = 0; continue; }
        /* the main core may have changed the kernel's page tables since the last job */
        __asm__ volatile("mov %0, %%cr3" :: "r"(g_job.cr3) : "memory");
        work(c, v >> 16);
        spin = tsc_khz() / 40u;
    }
}

static void wake_all(void)
{
    g_wake++;
    fence();
    if (g_mwait_on) return;                                  /* the write was the wake-up */
    for (int i = 1; i < g_n; i++)
        if (g_cpu[i].asleep && !g_cpu[i].dead) send(g_cpu[i].apic, 0x4000u | VEC_WAKE);
}

int smp_cores(void) { return g_live; }

static void close_job(void) { g_next = (g_next & 0xFFFF0000u) | CLOSED; fence(); }

void smp_run(void (*fn)(void *arg, int i), void *arg, int n)
{
    if (n <= 0) return;
    if (g_live < 2 || n == 1 || n >= (int)CLOSED || g_busy) { for (int i = 0; i < n; i++) fn(arg, i); return; }
    g_busy = 1;
    uint32_t job = ((g_next >> 16) + 1) & 0xFFFFu;
    close_job();
    g_job.fn = fn; g_job.arg = arg; g_job.n = (uint32_t)n;
    /* The kernel's own address space, whoever asks. A program in ring 3 has
       another, and that one is gone when the program ends, while these cores
       would still be asleep in it. */
    void *ks = vmm_kernel_space();
    g_job.cr3 = ks ? (uintptr_t)ks : RD("cr3");
    g_done = 0;
    fence();
    g_next = job << 16;
    g_hot = 1; g_jobs++;
    wake_all();
    g_cpu[0].item = -1;
    work(&g_cpu[0], job);
    if (g_done != (uint32_t)n) {
        uint32_t t0 = kpoll_clock_us();
        while (g_done != (uint32_t)n) {
            pause_();
            if (kpoll_clock_us() - t0 > 3000000u) {                  /* a piece takes milliseconds: a core is gone */
                g_live = 1; g_why = "a core stopped answering; the main core works alone";
                break;
            }
        }
    }
    close_job();
    for (int i = 1; i < g_n; i++) {
        cpu_t *c = &g_cpu[i];
        int k = c->lost;
        if (g_live < 2 && c->item >= 0) { k = c->item; c->dead = 1; }        /* it never came back */
        else if (k >= 0)
            klog(KLOG_WARN, "smp: core %d faulted at %8x (address %8x); the main core does that piece",
                 i, (uint32_t)c->fault_ip, (uint32_t)c->fault_at);
        c->lost = -1;
        if (k >= 0) fn(arg, k);                              /* a fault here is the app's, as it always was */
    }
    g_last_us = kpoll_clock_us();
    g_busy = 0;
}

void smp_abandon(void)
{
    if (!g_busy) return;
    uint32_t v = g_next, taken = v & 0xFFFFu;
    while (cas(&g_next, v, v | CLOSED) != v) { v = g_next; taken = v & 0xFFFFu; }
    if (taken != CLOSED) {
        if (taken > g_job.n) taken = g_job.n;
        /* all that were taken, but the one that faulted here */
        for (uint32_t t0 = kpoll_clock_us(); g_done + 1 < taken && kpoll_clock_us() - t0 < 1000000u; ) pause_();
    }
    for (int i = 1; i < g_n; i++) g_cpu[i].lost = -1;
    g_busy = 0;
}

void smp_idle(void)
{
    if (!g_hot || g_n < 2 || kpoll_clock_us() - g_last_us < 100000u) return;
    g_hot = 0;
    if (g_mwait_on) wake_all();                              /* to lie down again, deeper */
}

/* ── starting them ───────────────────────────────────────────────────── */

static uint32_t g_page;                                      /* below 1 MB, and ordinary memory */
void smp_note_region(uint64_t base, uint64_t len, uint32_t type)
{
    if (type != 1 || base >= 0x9F000u) return;
    uint32_t a = ((uint32_t)base + 4095u) & ~4095u, e = base + len > 0x9F000u ? 0x9F000u : (uint32_t)(base + len);
    if (a < 0x1000u) a = 0x1000u;
    if (a + 4096u > e) return;
    g_page = a <= 0x8000u && e >= 0x9000u ? 0x8000u : (e & ~4095u) - 4096u;
}

static uint32_t rd32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void find(uint32_t me)
{
    const uint8_t *m = (const uint8_t *)(uintptr_t)acpi_table("APIC");
    if (!m) { g_why = "no list of cores in ACPI"; return; }
    uint32_t len = rd32(m + 4);
    for (uint32_t i = 44; i + 2 <= len && m[i + 1] >= 2 && i + m[i + 1] <= len; i += m[i + 1]) {
        uint32_t id, fl;
        if (m[i] == 0 && m[i + 1] >= 8) { id = m[i + 3]; fl = rd32(m + i + 4); }
        else if (m[i] == 9 && m[i + 1] >= 16) { id = rd32(m + i + 4); fl = rd32(m + i + 8); }
        else continue;
        if (!(fl & 1) || id == me || id >= 255) continue;
        int dup = 0;
        for (int k = 1; k < g_n; k++) if (g_cpu[k].apic == id) dup = 1;
        if (dup) continue;
        g_found++;
        if (g_n < MAXCPU) g_cpu[g_n++].apic = id;
    }
}

#define AT(sym) (g_page + (uint32_t)((sym) - ap_t0))
#define PUT(type, sym, v) (*(volatile type *)(uintptr_t)AT(sym) = (type)(v))
void smp_init(void)
{
    static uint8_t keep[1024];
    if (g_no_smp) { g_why = "switched off (nosmp)"; return; }
    if (lapic_init() != 1) { g_why = "no local APIC"; return; }
    uint64_t base = rdmsr_(0x1B);
    if (base & 0x400u) { g_why = "the APIC is in x2APIC mode"; return; }
    if (!g_page) { g_why = "no free page below 1 MB"; return; }
    if (!tsc_khz()) { g_why = "no steady clock"; return; }
    uint32_t size = (uint32_t)(ap_t1 - ap_t0);
    if (size > sizeof keep) return;
    g_apic = (volatile uint32_t *)(uintptr_t)((uint32_t)base & 0xFFFFF000u);
    smp_eoi_reg = &g_apic[AP_EOI];
    g_cpu[0].apic = g_apic[AP_ID] >> 24;
    g_cpu[0].kind = kind_here();
    find(g_cpu[0].apic);
    if (g_n < 2) { if (g_found < 2 && !strcmp(g_why, "not started")) g_why = "this PC has one"; return; }

    for (int v = 0; v < 256; v++)
        gate(v, v == VEC_WAKE ? ap_i_wake : v >= 32 || v == 2 ? ap_i_ign
              : v == 8 || (v >= 10 && v <= 14) || v == 17 || v == 21 ? ap_i_err : ap_i_flt);
    g_idtr.limit = sizeof g_idt - 1; g_idtr.base = (uintptr_t)g_idt;
    uint32_t a, b, c, d;
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(1), "c"(0));
    if (d & (1u << 16)) g_pat = rdmsr_(0x277);
    uint16_t cw; __asm__ volatile("fnstcw %0" : "=m"(cw)); g_fcw_mx[0] = cw;
#ifdef __SSE2__
    __asm__ volatile("stmxcsr %0" : "=m"(g_fcw_mx[1]));
    g_fcw_mx[1] &= ~0x3Fu;
#endif
    g_mwait_on = (uint32_t)cpu_rest_mwait(); g_hint = cpu_rest_hint();

    memcpy(keep, (void *)(uintptr_t)g_page, size);
    memcpy((void *)(uintptr_t)g_page, ap_t0, size);
    PUT(uint32_t, ap_tgdtr + 2, AT(ap_tgdt));
    PUT(uint32_t, ap_tfar, AT(ap_t32));
#ifdef __x86_64__
    PUT(uint32_t, ap_tfar2, AT(ap_t64));
    PUT(uint32_t, ap_tefer, (uint32_t)rdmsr_(0xC0000080u) & ~0x400u);
#endif
    PUT(uint32_t, ap_tcr0, RD("cr0") & ~(uintptr_t)0x6000000Cu);    /* caches on, no FPU trap */
    PUT(uint32_t, ap_tcr3, RD("cr3"));
    PUT(uint32_t, ap_tcr4, RD("cr4"));
    PUT(uintptr_t, ap_tentry, (uintptr_t)ap_main);
#ifdef __x86_64__
    __asm__ volatile("sgdt (%0)" :: "r"((uintptr_t)AT(ap_tkgdt)) : "memory");
#else
    __asm__ volatile("sgdtl (%0)" :: "r"((uintptr_t)AT(ap_tkgdt)) : "memory");
#endif

    for (int i = 1; i < g_n; i++) send(g_cpu[i].apic, 0x4500u);     /* INIT */
    udelay(10000);
    for (int i = 1; i < g_n; i++) {
        cpu_t *p = &g_cpu[i];
        p->stack = (uint8_t *)pmm_alloc_contig(AP_STACK / 4096u);
        if (!p->stack) break;
        PUT(uintptr_t, ap_tstack, (uintptr_t)p->stack + AP_STACK);
        PUT(uint32_t, ap_tidx, i);
        fence();
        for (int go = 0; go < 2 && !p->up; go++) {
            send(p->apic, 0x4600u | g_page >> 12);                  /* start, there */
            for (int w = 0; w < (go ? 1000 : 20) && !p->up; w++) udelay(100);
        }
        if (p->up) { g_live++; continue; }
        /* It may still come, later, and would find another core's stack
           here: keep it asleep. */
        send(p->apic, 0x4500u);
        udelay(1000);
        p->dead = 1;
    }
    memcpy((void *)(uintptr_t)g_page, keep, size);
    g_why = "";
    klog(g_live > 1 ? KLOG_OK : KLOG_WARN, "smp: %d of %d cores work together (wake by %s)", g_live, g_found,
         g_mwait_on ? "MWAIT" : "interrupt");
}

/* `perf cores`: the same sum with one core and with all, every piece done
   exactly once, and a core that faults on purpose. */
static struct { uint32_t hits[1000], sum[1000]; int trap, clock; } g_t;
static uint32_t mhz(const cpu_t *c)
{
    uint64_t a = c->a1 - c->a0, m = c->m1 - c->m0;
    if (!c->m0 || !m) return 0;
    while (m >> 18) { a >>= 1; m >>= 1; }
    return (uint32_t)a * (tsc_khz() / 1000u) / (uint32_t)m;
}
static void t_clock(void)
{
    uint32_t id = g_apic[AP_ID] >> 24;
    for (int i = 0; i < g_n; i++) {
        cpu_t *c = &g_cpu[i];
        if (c->apic != id) continue;
        c->m1 = rdmsr_(0xE7); c->a1 = rdmsr_(0xE8);          /* MPERF: steady, APERF: as fast as it really ran */
        if (!c->m0) { c->m0 = c->m1; c->a0 = c->a1; }
        return;
    }
}
static void t_none(void *arg, int i) { (void)arg; (void)i; }
static void t_piece(void *arg, int i)
{
    (void)arg;
    uint32_t h = (uint32_t)i * 2654435761u + 1;
    if (g_t.clock) t_clock();
    for (int k = 0; k < 20000; k++) h = (h ^ h >> 15) * 2246822519u + (uint32_t)k;
    if (g_t.trap && g_apic[AP_ID] >> 24 != g_cpu[0].apic) __asm__ volatile("ud2");
    g_t.sum[i] = h; g_t.hits[i]++;
}
static void smp_test(void (*line)(const char *s))
{
    static char b[128];
    static uint32_t one[1000];
    uint32_t r[4];
    int clock = 0;
    cpuid_(0, r);
    if (r[0] >= 6) { cpuid_(6, r); clock = r[2] & 1; }
    for (int i = 0; i < g_n; i++) g_cpu[i].m0 = 0;
    uint32_t t0 = kpoll_clock_us();
    for (int i = 0; i < 1000; i++) t_piece(0, i);
    uint32_t t1 = kpoll_clock_us();
    memcpy(one, g_t.sum, sizeof one); memset(&g_t, 0, sizeof g_t);
    g_t.clock = clock;
    smp_run(t_piece, 0, 1000);
    uint32_t t2 = kpoll_clock_us();
    int bad = 0, trapped = 0;
    for (int i = 0; i < 1000; i++) bad += g_t.hits[i] != 1 || g_t.sum[i] != one[i];
    memset(&g_t, 0, sizeof g_t); g_t.trap = 1;
    smp_run(t_piece, 0, 1000);
    for (int i = 0; i < 1000; i++) bad += g_t.hits[i] != 1 || g_t.sum[i] != one[i];
    g_t.trap = 0;
    for (int i = 1; i < g_n; i++) trapped += (int)g_cpu[i].faults;
    uint32_t t3 = kpoll_clock_us();
    for (int i = 0; i < 1000; i++) smp_run(t_none, 0, g_live);
    uint32_t t4 = kpoll_clock_us();
    klog_snprintf(b, (int)sizeof b, "  the same sum  %u us with one core, %u us with all; to hand out a job: %u ns", t1 - t0, t2 - t1, t4 - t3);
    line(b);
    klog_snprintf(b, (int)sizeof b, "  self-test     %s (%d faults made and recovered)", bad ? "FAILED" : "passed", trapped);
    line(b);
    klog(bad ? KLOG_WARN : KLOG_OK, "smp: self-test %s, %u us with one core, %u with %d", bad ? "FAILED" : "passed", t1 - t0, t2 - t1, g_live);
}

void smp_describe(void (*line)(const char *s))
{
    static char b[128];
    int fast = 0, effi = 0;
    for (int i = 0; i < g_n; i++) { fast += g_cpu[i].kind == KIND_FAST; effi += g_cpu[i].kind == KIND_EFFI; }
    klog_snprintf(b, (int)sizeof b, "cores         %d of %d%s%s, %u jobs", g_live, g_found, *g_why ? ": " : "", g_why, g_jobs);
    line(b);
    if (fast && effi) { klog_snprintf(b, (int)sizeof b, "              %d fast (hyper-threads count too), %d efficient", fast, effi); line(b); }
    if (g_live > 1) smp_test(line);
    for (int i = 0; i < g_n && g_live > 1; i++) {
        uint32_t f = mhz(&g_cpu[i]), k = g_cpu[i].kind;
        static char s[24];
        s[0] = 0;
        if (f) klog_snprintf(s, (int)sizeof s, ", %u MHz", f);
        klog_snprintf(b, (int)sizeof b, "  core %d      APIC %u%s%s, %u pieces%s", i, g_cpu[i].apic,
                      k == KIND_FAST ? ", fast" : k == KIND_EFFI ? ", efficient" : "", s, g_cpu[i].did,
                      g_cpu[i].dead ? ", not used any more" : "");
        line(b);
    }
}

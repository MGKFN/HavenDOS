#include "../include/io.h"
#include "../include/types.h"

/* ================================================================
   PIT - Programmable Interval Timer
   BOOT OS uses two timing sources:
   1. IRQ0-based ticks (when interrupts work)
   2. Direct PIT counter polling (always works, even on UTM TCG)
   ================================================================ */

static uint16_t last_pit_val = 0;

/* PIT runs at 1193182 Hz always */
#define PIT_BASE_HZ  1193182UL
/* v0.9.15: 1000 Hz, was 100. The processor now rests (hlt) while it waits,
   and an interrupt is what wakes it: at 100 Hz a 2 ms wait would have
   become 10. kpoll still runs at 100 Hz -- kernel/idt.c calls it on every
   tenth tick -- and the clock no longer depends on the tick at all (the
   TSC, below). */
#define PIT_HZ       1000
#define PIT_DIVISOR  (PIT_BASE_HZ / PIT_HZ)  /* ~11932 */

/* v0.7.5: pit_us() below reconstructs elapsed time from the counter's
   wrap point, so it MUST know the divisor that was actually programmed.
   It previously hardcoded PIT_DIVISOR while pit_init() accepted any hz —
   any call other than pit_init(100) silently corrupted every timing
   calculation in the OS. */
static uint32_t g_pit_divisor = PIT_DIVISOR;

static void tsc_calibrate(void);
void pit_init(uint32_t hz){
    uint32_t div = PIT_BASE_HZ / hz;
    if(div == 0 || div > 65535) div = 65536;   /* 0 means full 16-bit range */
    g_pit_divisor = div;
    outb(0x43, 0x36);           /* channel 0, lo/hi, mode 3, binary */
    outb(0x40, (uint8_t)(div & 0xFF));
    outb(0x40, (uint8_t)((div >> 8) & 0xFF));
    last_pit_val = (uint16_t)(div & 0xFFFF);
    tsc_calibrate();                         /* v0.9.15 */
}

/* v0.9.18: the tick rate alone, for sleep (shell/powermgr.c): the TSC
   clock is not re-measured, so time runs on unbroken. */
void pit_set_rate(uint32_t hz){
    /* v0.9.18.1: when the APIC timer has taken over the tick (see
       lapic_timer_takeover in kernel/msi.c), it is the one to slow down */
    { extern int lapic_timer_set_rate(uint32_t hz); if(lapic_timer_set_rate(hz)) return; }
    uint32_t div = PIT_BASE_HZ / hz;
    if(div == 0 || div > 65535) div = 65536;
    uintptr_t fl; __asm__ volatile("pushf; pop %0; cli" : "=r"(fl));
    g_pit_divisor = div;
    outb(0x43, 0x36);
    outb(0x40, (uint8_t)(div & 0xFF));
    outb(0x40, (uint8_t)((div >> 8) & 0xFF));
    last_pit_val = (uint16_t)(div & 0xFFFF);
    __asm__ volatile("push %0; popf" :: "r"(fl));
}

/* ----------------------------------------------------------------
   Read current PIT channel 0 counter (counts DOWN from divisor)
   Returns a value 0..PIT_DIVISOR
   ---------------------------------------------------------------- */
static uint16_t pit_read_counter(void){
    outb(0x43, 0x00);           /* latch channel 0 */
    uint16_t lo = inb(0x40);
    uint16_t hi = inb(0x40);
    return (hi << 8) | lo;
}

/* ----------------------------------------------------------------
   Monotonic microsecond counter using PIT polling
   Works even when IRQ0 never fires (UTM TCG mode)
   ---------------------------------------------------------------- */
static volatile uint32_t pit_overflows = 0;  /* incremented by IRQ0 */
static uint32_t us_accumulator = 0;
static uint32_t us_frac        = 0;   /* 16.16 carry — see pit_us() */

/* Called by IRQ0 when it fires (bonus accuracy if IRQs work) */
void pit_tick(void){ pit_overflows++; }
uint32_t pit_irq_count(void){ return pit_overflows; }

/* Get microseconds elapsed since boot - pure polling, no IRQ needed */
static uint32_t pit_us_polled(void);

/* ── v0.9.15: THE CLOCK IS THE TSC ─────────────────────────────────────
   pit_us() below follows the PIT's counter, which wraps every half period
   and so must be read more often than that, by a processor that never
   rests. The CPU's own cycle counter (rdtsc) does not wrap, and runs at a
   constant rate on every CPU HavenDOS targets (an "invariant TSC"), so the
   clock is the TSC once it has been measured against the PIT at boot:
   50 ms of the old polled clock, and the cycles that passed. If the TSC
   looks wrong (no rate, or an absurd one), the polled clock stays. */
static int      g_tsc_ok;
static uint64_t g_tsc_base;
static uint32_t g_tsc_base_us;
static uint32_t g_tsc_khz;                 /* cycles per millisecond */
static inline uint64_t rdtsc64(void){ uint32_t lo, hi; __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi)); return ((uint64_t)hi << 32) | lo; }
static void tsc_calibrate(void){
    uint32_t t0 = pit_us_polled(), t;
    uint64_t c0 = rdtsc64();
    while((t = pit_us_polled()) - t0 < 50000u) __asm__ volatile("pause");
    uint64_t c1 = rdtsc64();
    uint64_t khz = (c1 - c0) * 1000u / (uint64_t)(t - t0);
    if(khz < 100000u || khz > 20000000u) return;      /* 100 MHz .. 20 GHz */
    g_tsc_khz = (uint32_t)khz;
    g_tsc_base = c1;
    g_tsc_base_us = t;
    g_tsc_ok = 1;
}
uint32_t tsc_khz(void){ return g_tsc_ok ? g_tsc_khz : 0; }
/* v0.9.18: for the ACPI interpreter's Timer opcode and timeouts */
uint32_t boot_ms(void);
uint64_t pit_ns_since_boot(void){
    if(g_tsc_ok)
        return (uint64_t)g_tsc_base_us * 1000u + (rdtsc64() - g_tsc_base) * 1000000u / g_tsc_khz;
    return (uint64_t)boot_ms() * 1000000u;
}

static uint32_t pit_us(void){
    if(g_tsc_ok)
        return g_tsc_base_us + (uint32_t)((rdtsc64() - g_tsc_base) * 1000u / g_tsc_khz);
    return pit_us_polled();
}

static uint32_t pit_us_polled(void){
    uint16_t cur = pit_read_counter();
    /* PIT counts down - if cur > last, it wrapped */
    uint16_t elapsed;
    if(cur <= last_pit_val){
        elapsed = last_pit_val - cur;
    } else {
        elapsed = (uint16_t)((g_pit_divisor - cur) + last_pit_val);
    }
    last_pit_val = cur;

    /* v0.7.12 FIX — the old line was:
     *     us_accumulator += (uint32_t)elapsed * 1000000UL / PIT_BASE_HZ;
     *
     * Two separate defects.
     *
     * 1. TRUNCATION THAT DESTROYED TIME.  One PIT tick is 0.838 us, so for
     *    elapsed == 1 the expression evaluates to 1000000/1193182 == 0.  The
     *    tick was consumed (last_pit_val had already advanced) but contributed
     *    nothing.  pit_read_counter() costs three port accesses, which is on
     *    the order of one to four PIT ticks, so in the tight sleep_ms() poll
     *    loop this threw away a large fraction of every interval.  sleep_ms()
     *    therefore slept LONGER than asked — unboundedly so on a fast host —
     *    and get_ticks() ran slow, which drags every network timeout, the TCP
     *    retransmission timer and the DNS cache with it.
     *
     * 2. OVERFLOW.  elapsed can be as large as g_pit_divisor (11932 at 100 Hz)
     *    after a wrap, and 11932 * 1000000 is 1.19e10 — it does not fit in the
     *    uint32_t the multiplication is performed in.
     *
     * Both are fixed by carrying the remainder in 16.16 fixed point.
     * 1000000/1193182 * 65536 = 54927 (relative error ~1e-6), and the largest
     * possible product 65536 * 54927 = 3.60e9 still fits in a uint32_t. */
    /* ── v0.8.8.8: MODE 3 DECREMENTS THE COUNTER BY TWO ─────────────
     *
     * The constant above was 54927 = 1000000/1193182 * 65536: the
     * microseconds in ONE INPUT CLOCK. That is the right number for a
     * counter that decrements by one per clock, and channel 0 is
     * programmed `outb(0x43, 0x36)` -- mode 3, square wave -- where
     * the 8254 decrements by TWO on every clock so that the output
     * spends half the period high and half low.
     *
     * So a counter delta of N spans N/2 input clocks, not N, and this
     * function has been reporting twice the elapsed time since it was
     * written. Everything downstream inherited it:
     *
     *   sleep_ms(100)  slept about 52 ms
     *   get_ticks()    ran at twice real time
     *   boot_ms()      takes the MAX of the IRQ count and this one,
     *                  so the polled value always won and every
     *                  timestamp in `dmesg` is roughly doubled
     *
     * and with them every network timeout, every retransmission
     * timer, every animation delay and the screensaver countdown --
     * all of them half the duration their call site asks for.
     *
     * FOUND BY MEASURING A SCREEN. v0.8.8.8's early-access notice
     * waits fifty slices of sleep_ms(100) and should hold the screen
     * for five seconds; screenshotting the boot with wall-clock
     * timestamps showed it up for 2.6, and the notice's own slice
     * counter read s49, so the loop was completing all fifty. Fifty
     * hundred-millisecond sleeps in 2.6 seconds is the whole finding.
     *
     * 27464 is the same constant halved: 0.5 / 1193182 * 65536 =
     * 27463.6, so the rounding error is about 2e-5. Mode 3 is left
     * alone rather than switched to mode 2, because the mode decides
     * the IRQ0 waveform and this is arithmetic, not hardware. */
    {
        uint32_t acc = (uint32_t)elapsed * 27464u + us_frac;
        us_accumulator += acc >> 16;
        us_frac         = acc & 0xFFFFu;
    }
    return us_accumulator;
}

/* ----------------------------------------------------------------
   get_ticks() - returns 10ms ticks (100Hz equivalent)
   Uses PIT polling so it works regardless of IRQ state
   ---------------------------------------------------------------- */
uint32_t get_ticks(void){
    return pit_us() / 10000;   /* 10000 us = 10ms = one 100Hz tick */
}

/* ----------------------------------------------------------------
   boot_ms() - milliseconds since boot, for the kernel log

   Neither clock here is trustworthy on its own:

     - pit_us() is polled, and the PIT counter wraps every 10 ms at 100 Hz.
       Two calls more than one wrap apart lose whole wraps, so it UNDERCOUNTS
       whenever nothing is polling -- which during init is most of the time,
       because a driver probing hardware is not calling the clock.

     - pit_overflows is incremented by IRQ0, which does not depend on anyone
       polling, but IRQs are unreliable under UTM SE's TCG, so it UNDERCOUNTS
       whenever interrupts are being dropped.

   Both are therefore lower bounds on the elapsed time, and the larger of two
   lower bounds is the better one.  Taking the max also means the log's
   timestamps can never run backwards, whichever clock is misbehaving.

   This is not a precise clock and it is not presented as one; it is good to
   about 10 ms, which is the resolution at which "what is slow during boot"
   is an interesting question.
   ---------------------------------------------------------------- */
uint32_t pit_divisor_actual(void){ return g_pit_divisor; }
uint32_t pit_hz_actual(void){
    return g_pit_divisor ? (PIT_BASE_HZ / g_pit_divisor) : 0;
}

uint32_t boot_ms(void){
    uint32_t irq_ms    = pit_overflows * (1000u / PIT_HZ);
    uint32_t polled_ms = pit_us() / 1000u;
    return irq_ms > polled_ms ? irq_ms : polled_ms;
}

/* ----------------------------------------------------------------
   sleep_ms() - accurate busy-wait using PIT polling
   ---------------------------------------------------------------- */
/* Pushing the shadow buffer to the screen before a wait is what makes a frame
   atomic, and keyboard_waitchar() has always done it.  But a program that
   polls instead of blocking never goes through there: app_clock() and every
   other draw-poll-sleep loop - the dashboard, the monitor, the games, the
   screensavers - reach only this function.  vga_clear() is deliberately
   shadow-only, so without a flush here the cells such a program does not draw
   kept showing whatever was on screen before it started, which is the desktop
   it was launched from.  The flush is a comparison pass over the cells and
   writes only the ones that differ, so a sleep in a driver costs nothing. */
extern void vga_present(void);

/* v0.9.15: time spent waiting here is time the processor had nothing to
   do -- the quick panel's "processor busy" is what is left. */
static uint32_t g_idle_us;
uint32_t cpu_idle_us(void){ return g_idle_us; }
uint32_t kpoll_clock_us(void){ return pit_us(); }   /* v0.9.18.4: kernel/kpoll.c */

extern void cpu_rest(void);
/* v0.9.20.2: in a background job a wait is the other tasks' turn
   (include/bgjob.h). Everywhere else, and wherever a switch is not safe,
   it is the wait below, as before. */
extern int bg_sleep(uint32_t ms) __attribute__((weak));
void sleep_ms_here(uint32_t ms);
void sleep_ms(uint32_t ms){
    if(ms && bg_sleep && bg_sleep(ms)) return;
    sleep_ms_here(ms);
}
void sleep_ms_here(uint32_t ms){
    vga_present();
    if(ms == 0) return;
    uint32_t start = pit_us();
    uint32_t target = ms * 1000;   /* convert to microseconds */
    /* v0.9.15: REST, DON'T SPIN. With the TSC as the clock and interrupts
       on, the processor halts until the next interrupt -- the 1 ms timer
       tick at the latest, a key or the mouse sooner -- instead of looping
       at full power. Without them it spins as before. */
    uintptr_t fl; __asm__ volatile("pushf; pop %0" : "=r"(fl));
    int rest = g_tsc_ok && (fl & 0x200);
    while((pit_us() - start) < target){
        if(rest) cpu_rest();      /* v0.9.18.4: hlt, or a deeper C-state (kernel/cpuidle.c) */
        else     __asm__ volatile("pause");
    }
    g_idle_us += pit_us() - start;
}

/* v0.9.18: a short busy wait, in microseconds (ACPI's Stall) */
void udelay(uint32_t us){
    uint32_t t0 = pit_us();
    while((pit_us() - t0) < us) __asm__ volatile("pause");
}

/* busy percent since the last call (a few hundred ms apart is best) */
int cpu_busy_pct(void){
    static uint32_t last_t, last_i;
    uint32_t t = pit_us(), i = g_idle_us;
    uint32_t dt = t - last_t, di = i - last_i;
    last_t = t; last_i = i;
    if(!dt || dt > 60000000u) return -1;
    if(di > dt) di = dt;
    return (int)(100u - (di / (dt / 100u + 1u)));
}

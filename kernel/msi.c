/* kernel/msi.c -- v0.9.18: devices that raise their hand.

   Roadmap 0.9.18, "Interrupts for USB and network": xHCI and the network
   cards signal by interrupt (MSI) instead of being polled.

   HavenDOS keeps the 8259 PIC for the timer, keyboard and mouse. MSI does
   not go through the PIC at all: a device writes a 32-bit value to
   0xFEE0xxxx and the CPU's local APIC turns that write into an interrupt
   on the vector in the value. So all this needs is
     1. the local APIC switched on, without disturbing the PIC's path
        (LINT0 stays "ExtINT", which is how 8259 interrupts reach the CPU
        once the APIC is enabled -- the "virtual wire" mode firmware
        leaves behind);
     2. a vector per device (0x50..0x57, see kernel/idt.c);
     3. the device's MSI capability pointed at this CPU and that vector.

   WHAT THE INTERRUPT DOES. Nothing that touches a shared buffer: the
   same rule as IRQ0 (include/kpoll.h). The handler calls the driver's
   `ack` (an MMIO write or two that clears the device's pending bit),
   counts, and sets a flag. The work stays where it was -- the poll --
   but a poll can now ask "did anything happen?" and skip the bus when
   the answer is no, and an idle CPU halted in sleep_ms() is woken by the
   device rather than by the next timer tick.

   No MSI-X: the devices that matter here (Intel xHCI, the MT7902,
   QEMU's xHCI) all offer plain MSI. */
#include "../include/types.h"
#include "../include/io.h"
#include "../include/pci.h"
#include "../include/klog.h"
#include "../include/msi.h"

#define LAPIC_ID     0x020
#define LAPIC_VER    0x030
#define LAPIC_TPR    0x080
#define LAPIC_EOI    0x0B0
#define LAPIC_SVR    0x0F0
#define LAPIC_LINT0  0x350
#define LAPIC_LINT1  0x360

static volatile uint32_t *g_lapic;
static int      g_lapic_ok = -1;     /* -1 not tried, 0 no, 1 yes */
static uint8_t  g_apic_id;
static int      g_was_enabled;

typedef struct {
    const char *name;
    void      (*ack)(void *);
    void       *arg;
    volatile uint32_t count;
    volatile uint8_t  pending;
    uint8_t     bus, dev, fn, cap;
    uint8_t     msix;                 /* 1: MSI-X, table entry 0 at `tab` */
    volatile uint32_t *tab;
} msi_slot_t;
static msi_slot_t g_slot[MSI_SLOTS];
static int g_nslot;

static uint32_t lr(uint32_t off){ return g_lapic[off / 4]; }
static void     lw(uint32_t off, uint32_t v){ g_lapic[off / 4] = v; (void)g_lapic[LAPIC_ID / 4]; }

static void cpuid(uint32_t leaf, uint32_t *a, uint32_t *b, uint32_t *c, uint32_t *d)
{
    __asm__ volatile("cpuid" : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d) : "a"(leaf), "c"(0));
}
static uint64_t rdmsr(uint32_t m)
{
    uint32_t lo, hi;
    __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(m));
    return ((uint64_t)hi << 32) | lo;
}
static void wrmsr(uint32_t m, uint64_t v)
{
    __asm__ volatile("wrmsr" :: "c"(m), "a"((uint32_t)v), "d"((uint32_t)(v >> 32)));
}

int lapic_init(void)
{
    uint32_t a, b, c, d;
    if(g_lapic_ok >= 0) return g_lapic_ok;
    g_lapic_ok = 0;
    cpuid(1, &a, &b, &c, &d);
    if(!(d & (1u << 9))){ klog(KLOG_INFO, "msi: no local APIC; devices stay polled"); return 0; }

    uint64_t base = rdmsr(0x1B);
    uint32_t phys = (uint32_t)(base & 0xFFFFF000u);
    if((base >> 32) != 0 || phys < 0xF0000000u){
        klog(KLOG_WARN, "msi: local APIC at an unexpected address; devices stay polled");
        return 0;
    }
    g_was_enabled = (base >> 11) & 1;
    if(!g_was_enabled){
        /* Globally off: the PIC drives INTR directly. Turning the APIC
           on takes that path away unless LINT0 is set to ExtINT, which
           is done before interrupts can arrive (they are off here). */
        uintptr_t fl; __asm__ volatile("pushf; pop %0; cli" : "=r"(fl));
        wrmsr(0x1B, base | (1u << 11));
        g_lapic = (volatile uint32_t *)(uintptr_t)phys;
        lw(LAPIC_LINT0, 0x00000700u);      /* ExtINT, unmasked */
        lw(LAPIC_LINT1, 0x00000400u);      /* NMI */
        __asm__ volatile("push %0; popf" :: "r"(fl));
    }
    g_lapic = (volatile uint32_t *)(uintptr_t)phys;
    g_apic_id = (uint8_t)(lr(LAPIC_ID) >> 24);

    uint32_t svr = lr(LAPIC_SVR);
    if(!(svr & 0x100u)){
        /* Software-disabled: every LVT entry is masked. Enabling it must
           leave LINT0 as ExtINT, or the PIC's interrupts stop. */
        uintptr_t fl; __asm__ volatile("pushf; pop %0; cli" : "=r"(fl));
        lw(LAPIC_SVR, 0x1FFu);             /* enabled, spurious vector 0xFF */
        lw(LAPIC_LINT0, 0x00000700u);
        lw(LAPIC_LINT1, 0x00000400u);
        __asm__ volatile("push %0; popf" :: "r"(fl));
    } else if((svr & 0xFFu) != 0xFFu){
        lw(LAPIC_SVR, (svr & ~0xFFu) | 0xFFu);
    }
    lw(LAPIC_TPR, 0);
    g_lapic_ok = 1;
    klog(KLOG_OK, "msi: local APIC %u at %8x (version %2x)%s", (uint32_t)g_apic_id,
         phys, lr(LAPIC_VER) & 0xFFu, g_was_enabled ? "" : ", switched on");
    return 1;
}

void lapic_eoi(void){ if(g_lapic) lw(LAPIC_EOI, 0); }

static uint8_t find_cap(const pci_dev_t *p, uint8_t want)
{
    uint16_t st = pci_cfg_read16(p->bus, p->dev, p->fn, 0x06);
    if(!(st & (1u << 4))) return 0;
    uint8_t ptr = (uint8_t)(pci_cfg_read32(p->bus, p->dev, p->fn, 0x34) & 0xFCu);
    for(int guard = 0; ptr && guard < 48; guard++){
        uint32_t v = pci_cfg_read32(p->bus, p->dev, p->fn, ptr);
        if((v & 0xFFu) == want) return ptr;
        ptr = (uint8_t)((v >> 8) & 0xFCu);
    }
    return 0;
}

int msi_capable(const pci_dev_t *p){ return p && find_cap(p, 0x05) != 0; }

extern int highfb_map_io(uint32_t hi, uint32_t lo, uint32_t bytes, uint32_t *out);
static void msix_program(msi_slot_t *m, int s)
{
    uint32_t addr = 0xFEE00000u | ((uint32_t)g_apic_id << 12);
    uint16_t ctl = pci_cfg_read16(m->bus, m->dev, m->fn, (uint8_t)(m->cap + 2));
    /* enabled, every vector masked while entry 0 is written */
    pci_cfg_write16(m->bus, m->dev, m->fn, (uint8_t)(m->cap + 2), (uint16_t)(ctl | 0xC000u));
    m->tab[3] = 1;
    m->tab[0] = addr;
    m->tab[1] = 0;
    m->tab[2] = (uint32_t)(MSI_VEC_BASE + s);
    m->tab[3] = 0;
    ctl = pci_cfg_read16(m->bus, m->dev, m->fn, (uint8_t)(m->cap + 2));
    pci_cfg_write16(m->bus, m->dev, m->fn, (uint8_t)(m->cap + 2), (uint16_t)((ctl | 0x8000u) & ~0x4000u));
}
static int msix_enable(const pci_dev_t *p, uint8_t cap, const char *name, void (*ack)(void *), void *arg)
{
    uint32_t t = pci_cfg_read32(p->bus, p->dev, p->fn, (uint8_t)(cap + 4));
    int bir = (int)(t & 7u);
    uint32_t off = t & ~7u;
    if(bir > 5) return -1;
    uint32_t hi = 0, lo = pci_bar_mem64(p, bir, &hi);
    if(!lo && !hi) return -1;
    uintptr_t va;
    if(hi){
        uint32_t page = (lo + off) & ~0xFFFu, v = 0;
        if(!highfb_map_io(hi, page, 4096, &v)){
            klog(KLOG_WARN, "msi: %s's MSI-X table is above 4 GB and could not be mapped", name);
            return -1;
        }
        va = (uintptr_t)v + ((lo + off) & 0xFFFu);
    } else {
        va = (uintptr_t)(lo + off);
    }
    int s = g_nslot++;
    msi_slot_t *m = &g_slot[s];
    m->name = name; m->ack = ack; m->arg = arg;
    m->count = 0; m->pending = 0;
    m->bus = p->bus; m->dev = p->dev; m->fn = p->fn; m->cap = cap;
    m->msix = 1; m->tab = (volatile uint32_t *)va;
    msix_program(m, s);
    uint16_t cmd = pci_cfg_read16(p->bus, p->dev, p->fn, 0x04);
    pci_cfg_write16(p->bus, p->dev, p->fn, 0x04, (uint16_t)(cmd | (1u << 10)));
    klog(KLOG_OK, "msi: %s (%2x:%2x.%u) on vector %2x (MSI-X)", name,
         (uint32_t)p->bus, (uint32_t)p->dev, (uint32_t)p->fn, (uint32_t)(MSI_VEC_BASE + s));
    return s;
}

int msi_enable(const pci_dev_t *p, const char *name, void (*ack)(void *), void *arg)
{
    if(!p || g_nslot >= MSI_SLOTS - 1) return -1;   /* the last vector is the APIC timer's */
    if(lapic_init() != 1) return -1;
    uint8_t cap = find_cap(p, 0x05);
    if(!cap){
        /* v0.9.18: MSI-X only (QEMU's xHCI, many newer cards): entry 0 of
           the table the capability points into, in one of the BARs. */
        uint8_t xc = find_cap(p, 0x11);
        if(xc) return msix_enable(p, xc, name, ack, arg);
        klog(KLOG_INFO, "msi: %s (%2x:%2x.%u) has no MSI capability; it stays polled", name,
             (uint32_t)p->bus, (uint32_t)p->dev, (uint32_t)p->fn);
        return -1;
    }

    int s = g_nslot++;
    msi_slot_t *m = &g_slot[s];
    m->name = name; m->ack = ack; m->arg = arg;
    m->count = 0; m->pending = 0;
    m->bus = p->bus; m->dev = p->dev; m->fn = p->fn; m->cap = cap;
    m->msix = 0; m->tab = 0;

    uint16_t ctl = pci_cfg_read16(p->bus, p->dev, p->fn, (uint8_t)(cap + 2));
    int is64 = (ctl >> 7) & 1;
    uint32_t addr = 0xFEE00000u | ((uint32_t)g_apic_id << 12);
    uint16_t data = (uint16_t)(MSI_VEC_BASE + s);      /* fixed, edge */

    pci_cfg_write16(p->bus, p->dev, p->fn, (uint8_t)(cap + 2), (uint16_t)(ctl & ~1u));
    pci_cfg_write32(p->bus, p->dev, p->fn, (uint8_t)(cap + 4), addr);
    if(is64){
        pci_cfg_write32(p->bus, p->dev, p->fn, (uint8_t)(cap + 8), 0);
        pci_cfg_write16(p->bus, p->dev, p->fn, (uint8_t)(cap + 12), data);
    } else {
        pci_cfg_write16(p->bus, p->dev, p->fn, (uint8_t)(cap + 8), data);
    }
    /* one vector (MME = 0), enabled; the old pin interrupt off */
    ctl = (uint16_t)((ctl & ~(7u << 4)) | 1u);
    pci_cfg_write16(p->bus, p->dev, p->fn, (uint8_t)(cap + 2), ctl);
    uint16_t cmd = pci_cfg_read16(p->bus, p->dev, p->fn, 0x04);
    pci_cfg_write16(p->bus, p->dev, p->fn, 0x04, (uint16_t)(cmd | (1u << 10)));

    klog(KLOG_OK, "msi: %s (%2x:%2x.%u) on vector %2x", name,
         (uint32_t)p->bus, (uint32_t)p->dev, (uint32_t)p->fn, (uint32_t)data);
    return s;
}

void msi_disable(int s)
{
    if(s < 0 || s >= g_nslot) return;
    msi_slot_t *m = &g_slot[s];
    uint16_t ctl = pci_cfg_read16(m->bus, m->dev, m->fn, (uint8_t)(m->cap + 2));
    pci_cfg_write16(m->bus, m->dev, m->fn, (uint8_t)(m->cap + 2),
                    (uint16_t)(m->msix ? (ctl & ~0x8000u) : (ctl & ~1u)));
    m->ack = 0;
}

/* Re-point every enabled device at its vector: after sleep the devices
   have lost their configuration space. */
void msi_restore_all(void)
{
    for(int s = 0; s < g_nslot; s++){
        msi_slot_t *m = &g_slot[s];
        if(!m->ack) continue;
        if(m->msix){ msix_program(m, s); continue; }
        pci_dev_t p; p.bus = m->bus; p.dev = m->dev; p.fn = m->fn;
        uint16_t ctl = pci_cfg_read16(m->bus, m->dev, m->fn, (uint8_t)(m->cap + 2));
        int is64 = (ctl >> 7) & 1;
        uint32_t addr = 0xFEE00000u | ((uint32_t)g_apic_id << 12);
        pci_cfg_write32(m->bus, m->dev, m->fn, (uint8_t)(m->cap + 4), addr);
        if(is64){
            pci_cfg_write32(m->bus, m->dev, m->fn, (uint8_t)(m->cap + 8), 0);
            pci_cfg_write16(m->bus, m->dev, m->fn, (uint8_t)(m->cap + 12), (uint16_t)(MSI_VEC_BASE + s));
        } else {
            pci_cfg_write16(m->bus, m->dev, m->fn, (uint8_t)(m->cap + 8), (uint16_t)(MSI_VEC_BASE + s));
        }
        pci_cfg_write16(m->bus, m->dev, m->fn, (uint8_t)(m->cap + 2),
                        (uint16_t)((ctl & ~(7u << 4)) | 1u));
        (void)p;
    }
}

/* INTERRUPT CONTEXT: kernel/idt.c, vectors 0x50..0x57 */
void msi_dispatch(int s)
{
    if(s >= 0 && s < g_nslot){
        msi_slot_t *m = &g_slot[s];
        m->count++;
        m->pending = 1;
        if(m->ack) m->ack(m->arg);
    }
    lapic_eoi();
}

int msi_take(int s)
{
    if(s < 0 || s >= g_nslot) return 1;     /* no MSI: always "maybe" */
    if(!g_slot[s].pending) return 0;
    g_slot[s].pending = 0;
    return 1;
}
uint32_t    msi_count(int s){ return (s >= 0 && s < g_nslot) ? g_slot[s].count : 0; }
int         msi_slots(void){ return g_nslot; }
const char *msi_name(int s){ return (s >= 0 && s < g_nslot) ? g_slot[s].name : ""; }
int         lapic_ok(void){ return g_lapic_ok == 1; }

/* ── v0.9.18.1: the APIC timer, when the PIT stops ───────────────────
   On the HP the 1 ms tick stopped the moment ACPI was switched on
   (0.9.18): Intel's firmware gates the 8254 timer's clock when an OS
   enters ACPI mode, because Windows and Linux do not use it. Nothing
   woke the halted processor but a key, so everything crawled.

   The local APIC has its own timer. It is measured against the TSC
   (10 ms), then runs periodically on vector 0x57 -- the last MSI vector,
   kept for it -- and kernel/idt.c treats that vector as IRQ0. The PIC's
   IRQ0 is masked, so a PIT that comes back cannot tick twice. */
#define LAPIC_LVT_TIMER 0x320
#define LAPIC_TICR      0x380
#define LAPIC_TCCR      0x390
#define LAPIC_TDCR      0x3E0
#define LAPIC_TIMER_VEC 0x57
static uint32_t g_lt_per_ms;          /* APIC timer counts per millisecond (divide 16) */
static int      g_lt_on;
extern uint32_t tsc_khz(void);
extern void     udelay(uint32_t us);

int lapic_timer_active(void){ return g_lt_on; }
uint32_t lapic_timer_per_ms(void){ return g_lt_per_ms; }

int lapic_timer_set_rate(uint32_t hz)
{
    if(!g_lt_on || !hz) return 0;
    uint32_t n = g_lt_per_ms * 1000u / hz;
    if(n < 16) n = 16;
    lw(LAPIC_TICR, n);
    return 1;
}

int lapic_timer_start(uint32_t hz)
{
    if(lapic_init() != 1 || !tsc_khz() || !hz) return 0;
    uintptr_t fl; __asm__ volatile("pushf; pop %0" : "=r"(fl));
    lw(LAPIC_TDCR, 0x3);                          /* divide by 16 */
    lw(LAPIC_LVT_TIMER, 0x10000u | LAPIC_TIMER_VEC);   /* masked, one-shot */
    lw(LAPIC_TICR, 0xFFFFFFFFu);
    udelay(10000);
    uint32_t used = 0xFFFFFFFFu - lr(LAPIC_TCCR);
    lw(LAPIC_TICR, 0);
    if(used < 1000u){
        klog(KLOG_WARN, "timer: the APIC timer did not count (%u in 10 ms)", used);
        return 0;
    }
    g_lt_per_ms = used / 10u;
    __asm__ volatile("cli");
    outb(0x21, (uint8_t)(inb(0x21) | 0x01));      /* the PIT's IRQ0 off */
    lw(LAPIC_LVT_TIMER, 0x20000u | LAPIC_TIMER_VEC);   /* periodic, unmasked */
    g_lt_on = 1;
    lapic_timer_set_rate(hz);
    if(fl & 0x200) __asm__ volatile("sti");
    klog(KLOG_OK, "timer: the APIC timer gives the %u Hz tick now (%u counts/ms)", hz, g_lt_per_ms);
    return 1;
}

/* Is the PIT still ticking? 30 ms by the TSC with interrupts on; take
   over with the APIC timer if not one tick arrived. */
int g_test_pit_stop;   /* `pitstop` on the boot line: act out the HP (QEMU tests) */
int lapic_timer_takeover(const char *when)
{
    extern uint32_t pit_irq_count(void);
    if(g_lt_on || !tsc_khz()) return 0;
    if(g_test_pit_stop) outb(0x21, (uint8_t)(inb(0x21) | 0x01));
    uintptr_t fl; __asm__ volatile("pushf; pop %0" : "=r"(fl));
    if(!(fl & 0x200)) return 0;                   /* cannot tell with interrupts off */
    uint32_t a = pit_irq_count();
    udelay(30000);
    uint32_t b = pit_irq_count();
    if(b - a >= 5) return 0;
    klog(KLOG_WARN, "timer: the PIT stopped ticking %s (%u ticks in 30 ms)", when, b - a);
    return lapic_timer_start(1000);
}

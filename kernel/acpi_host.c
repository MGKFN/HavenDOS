/* kernel/acpi_host.c -- v0.9.18: what uACPI needs from HavenDOS.

   uACPI (third_party/uacpi, MIT) is the AML interpreter: it reads the
   firmware's DSDT and SSDTs and runs their methods -- _BST for the
   battery, _LID for the lid, _PSR for the charger, _Qxx for the embedded
   controller's events, _PTS/_WAK around sleep. Everything machine-facing
   it asks of the kernel is here.

   HavenDOS is single-threaded with cooperative tasks that never run
   inside uACPI (a task switch happens only at the idle wait), and it
   polls: so a lock is a counter that is never contended, a "work item"
   is a queue drained by the ACPI kpoll client, and the SCI handler is
   called from that client rather than from IRQ 9 (kernel/power.c). That
   keeps every line of AML out of interrupt context -- the same rule as
   include/kpoll.h. */
#include "../include/types.h"
#include "../include/io.h"
#include "../include/pci.h"
#include "../include/klog.h"
#include "../include/highfb.h"
#include <uacpi/kernel_api.h>
#include <uacpi/status.h>

extern void    *kmalloc(size_t size);
extern void     kfree(void *p);
extern void     sleep_ms(uint32_t ms);
extern uint64_t pit_ns_since_boot(void);
extern void     udelay(uint32_t us);
extern uint32_t acpi_rsdp(void);

uacpi_status uacpi_kernel_get_rsdp(uacpi_phys_addr *out)
{
    uint32_t r = acpi_rsdp();
    if (!r) return UACPI_STATUS_NOT_FOUND;
    *out = r;
    return UACPI_STATUS_OK;
}

/* Below 4 GB the kernel's view is the identity (paging off, or the
   identity map highfb/boot64 build). Above it, one of highfb's windows. */
void *uacpi_kernel_map(uacpi_phys_addr addr, uacpi_size len)
{
    if ((uint64_t)addr + len <= 0x100000000ULL)
        return (void *)(uintptr_t)addr;
    {
        uint32_t v = 0;
        uint32_t hi = (uint32_t)((uint64_t)addr >> 32), lo = (uint32_t)addr;
        uint32_t off = lo & 0xFFFu;
        if (highfb_map_io(hi, lo & ~0xFFFu, (uint32_t)len + off, &v))
            return (void *)(uintptr_t)(v + off);
    }
    klog(KLOG_WARN, "acpi: cannot reach memory above 4 GB");
    return UACPI_MAP_FAILED;
}
void uacpi_kernel_unmap(void *addr, uacpi_size len) { (void)addr; (void)len; }

static int g_acpi_log_level = UACPI_LOG_WARN;
void acpi_host_set_log(int verbose) { g_acpi_log_level = verbose ? UACPI_LOG_INFO : UACPI_LOG_WARN; }

void uacpi_kernel_log(uacpi_log_level lvl, const uacpi_char *msg)
{
    static char buf[200];
    if ((int)lvl > g_acpi_log_level) return;
    int n = 0;
    while (msg[n] && n < (int)sizeof buf - 1) { buf[n] = msg[n]; n++; }
    buf[n] = 0;
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) buf[--n] = 0;
    klog(lvl <= UACPI_LOG_ERROR ? KLOG_ERR : lvl == UACPI_LOG_WARN ? KLOG_WARN : KLOG_INFO,
         "acpi: %s", buf);
}

/* ── PCI configuration space: segment 0 only ───────────────────────── */
typedef struct { uint8_t bus, dev, fn; } pci_h_t;
uacpi_status uacpi_kernel_pci_device_open(uacpi_pci_address a, uacpi_handle *out)
{
    if (a.segment != 0) return UACPI_STATUS_NOT_FOUND;
    pci_h_t *h = (pci_h_t *)kmalloc(sizeof *h);
    if (!h) return UACPI_STATUS_OUT_OF_MEMORY;
    h->bus = a.bus; h->dev = a.device; h->fn = a.function;
    *out = h;
    return UACPI_STATUS_OK;
}
void uacpi_kernel_pci_device_close(uacpi_handle h) { kfree(h); }
#define PH ((pci_h_t *)d)
uacpi_status uacpi_kernel_pci_read8(uacpi_handle d, uacpi_size off, uacpi_u8 *v)
{ uint32_t x = pci_cfg_read32(PH->bus, PH->dev, PH->fn, (uint8_t)(off & ~3u)); *v = (uint8_t)(x >> ((off & 3) * 8)); return UACPI_STATUS_OK; }
uacpi_status uacpi_kernel_pci_read16(uacpi_handle d, uacpi_size off, uacpi_u16 *v)
{ *v = pci_cfg_read16(PH->bus, PH->dev, PH->fn, (uint8_t)off); return UACPI_STATUS_OK; }
uacpi_status uacpi_kernel_pci_read32(uacpi_handle d, uacpi_size off, uacpi_u32 *v)
{ *v = pci_cfg_read32(PH->bus, PH->dev, PH->fn, (uint8_t)off); return UACPI_STATUS_OK; }
uacpi_status uacpi_kernel_pci_write8(uacpi_handle d, uacpi_size off, uacpi_u8 v)
{
    uint8_t al = (uint8_t)(off & ~3u); int sh = (int)(off & 3) * 8;
    uint32_t x = pci_cfg_read32(PH->bus, PH->dev, PH->fn, al);
    x = (x & ~(0xFFu << sh)) | ((uint32_t)v << sh);
    pci_cfg_write32(PH->bus, PH->dev, PH->fn, al, x);
    return UACPI_STATUS_OK;
}
uacpi_status uacpi_kernel_pci_write16(uacpi_handle d, uacpi_size off, uacpi_u16 v)
{ pci_cfg_write16(PH->bus, PH->dev, PH->fn, (uint8_t)off, v); return UACPI_STATUS_OK; }
uacpi_status uacpi_kernel_pci_write32(uacpi_handle d, uacpi_size off, uacpi_u32 v)
{ pci_cfg_write32(PH->bus, PH->dev, PH->fn, (uint8_t)off, v); return UACPI_STATUS_OK; }
#undef PH

/* ── port I/O: the handle is the base port ─────────────────────────── */
uacpi_status uacpi_kernel_io_map(uacpi_io_addr base, uacpi_size len, uacpi_handle *out)
{
    (void)len;
    if (base > 0xFFFFu) return UACPI_STATUS_INVALID_ARGUMENT;
    *out = (uacpi_handle)(uintptr_t)(base + 1);    /* never NULL */
    return UACPI_STATUS_OK;
}
void uacpi_kernel_io_unmap(uacpi_handle h) { (void)h; }
#define PORT(h, off) ((uint16_t)((uintptr_t)(h) - 1 + (off)))
uacpi_status uacpi_kernel_io_read8 (uacpi_handle h, uacpi_size o, uacpi_u8  *v){ *v = inb(PORT(h, o)); return UACPI_STATUS_OK; }
uacpi_status uacpi_kernel_io_read16(uacpi_handle h, uacpi_size o, uacpi_u16 *v){ *v = inw(PORT(h, o)); return UACPI_STATUS_OK; }
uacpi_status uacpi_kernel_io_read32(uacpi_handle h, uacpi_size o, uacpi_u32 *v){ *v = inl(PORT(h, o)); return UACPI_STATUS_OK; }
uacpi_status uacpi_kernel_io_write8 (uacpi_handle h, uacpi_size o, uacpi_u8  v){ outb(PORT(h, o), v); return UACPI_STATUS_OK; }
uacpi_status uacpi_kernel_io_write16(uacpi_handle h, uacpi_size o, uacpi_u16 v){ outw(PORT(h, o), v); return UACPI_STATUS_OK; }
uacpi_status uacpi_kernel_io_write32(uacpi_handle h, uacpi_size o, uacpi_u32 v){ outl(PORT(h, o), v); return UACPI_STATUS_OK; }
#undef PORT

/* ── memory, time ─────────────────────────────────────────────────── */
void *uacpi_kernel_alloc(uacpi_size size) { return kmalloc(size ? size : 1); }
void  uacpi_kernel_free(void *mem) { if (mem) kfree(mem); }
uacpi_u64 uacpi_kernel_get_nanoseconds_since_boot(void) { return pit_ns_since_boot(); }
void uacpi_kernel_stall(uacpi_u8 usec) { udelay(usec); }
void uacpi_kernel_sleep(uacpi_u64 msec) { sleep_ms((uint32_t)(msec > 60000 ? 60000 : msec)); }

/* ── locks: one thread, so they are counters ──────────────────────── */
typedef struct { uint32_t units; } sem_t_;
uacpi_handle uacpi_kernel_create_semaphore(uacpi_u32 initial)
{
    sem_t_ *s = (sem_t_ *)kmalloc(sizeof *s);
    if (s) s->units = initial;
    return s;
}
void uacpi_kernel_free_semaphore(uacpi_handle h) { kfree(h); }
uacpi_status uacpi_kernel_wait_for_semaphore(uacpi_handle h, uacpi_u16 timeout)
{
    sem_t_ *s = (sem_t_ *)h;
    if (s->units) { s->units--; return UACPI_STATUS_OK; }
    if (timeout == 0) return UACPI_STATUS_TIMEOUT;
    /* Nobody else can give a unit back while we wait: there is no other
       thread inside uACPI. A finite wait times out as asked; an infinite
       one would hang the machine, so it is refused the same way. */
    if (timeout != 0xFFFF) sleep_ms(timeout > 50 ? 50 : timeout);
    return UACPI_STATUS_TIMEOUT;
}
void uacpi_kernel_signal_semaphore(uacpi_handle h) { ((sem_t_ *)h)->units++; }
uacpi_thread_id uacpi_kernel_get_thread_id(void) { return (uacpi_thread_id)1; }

uacpi_interrupt_state uacpi_kernel_disable_interrupts(void)
{
    uintptr_t fl;
    __asm__ volatile("pushf; pop %0; cli" : "=r"(fl) :: "memory");
    return (uacpi_interrupt_state)fl;
}
void uacpi_kernel_restore_interrupts(uacpi_interrupt_state st)
{
    if (st & 0x200) __asm__ volatile("sti" ::: "memory");
}
uacpi_handle uacpi_kernel_create_spinlock(void) { return (uacpi_handle)(uintptr_t)1; }
void uacpi_kernel_free_spinlock(uacpi_handle h) { (void)h; }
uacpi_cpu_flags uacpi_kernel_lock_spinlock(uacpi_handle h) { (void)h; return (uacpi_cpu_flags)uacpi_kernel_disable_interrupts(); }
void uacpi_kernel_unlock_spinlock(uacpi_handle h, uacpi_cpu_flags f) { (void)h; uacpi_kernel_restore_interrupts((uacpi_interrupt_state)f); }

uacpi_status uacpi_kernel_handle_firmware_request(uacpi_firmware_request *r)
{
    if (r->type == UACPI_FIRMWARE_REQUEST_TYPE_FATAL)
        klog(KLOG_ERR, "acpi: the firmware reported a fatal error (%x)", (uint32_t)r->fatal.code);
    return UACPI_STATUS_OK;
}

/* ── the SCI: kept, and called by the poll (kernel/power.c) ───────── */
static uacpi_interrupt_handler g_sci;
static uacpi_handle            g_sci_ctx;
static uacpi_u32               g_sci_irq;
uacpi_status uacpi_kernel_install_interrupt_handler(uacpi_u32 irq, uacpi_interrupt_handler h,
                                                    uacpi_handle ctx, uacpi_handle *out)
{
    g_sci = h; g_sci_ctx = ctx; g_sci_irq = irq;
    *out = (uacpi_handle)(uintptr_t)(irq + 1);
    return UACPI_STATUS_OK;
}
uacpi_status uacpi_kernel_uninstall_interrupt_handler(uacpi_interrupt_handler h, uacpi_handle out)
{
    (void)h; (void)out; g_sci = 0;
    return UACPI_STATUS_OK;
}
uint32_t acpi_host_sci_irq(void) { return g_sci_irq; }

/* ── deferred work: a small queue, drained by the poll ─────────────── */
#define WQ 32
static struct { uacpi_work_handler fn; uacpi_handle ctx; } g_wq[WQ];
static int g_wq_head, g_wq_tail;
static uint32_t g_wq_dropped;
uacpi_handle uacpi_kernel_create_work_item(void) { return (uacpi_handle)(uintptr_t)1; }
void uacpi_kernel_free_work_item(uacpi_handle h) { (void)h; }
void uacpi_kernel_schedule_work(uacpi_work_type t, uacpi_handle item,
                                uacpi_work_handler fn, uacpi_handle ctx)
{
    (void)t; (void)item;
    int n = (g_wq_tail + 1) % WQ;
    if (n == g_wq_head) { g_wq_dropped++; return; }
    g_wq[g_wq_tail].fn = fn; g_wq[g_wq_tail].ctx = ctx;
    g_wq_tail = n;
}
static int g_in_work;
void acpi_host_run_work(void)
{
    if (g_in_work) return;
    g_in_work = 1;
    for (int guard = 0; g_wq_head != g_wq_tail && guard < 256; guard++) {
        uacpi_work_handler fn = g_wq[g_wq_head].fn;
        uacpi_handle ctx = g_wq[g_wq_head].ctx;
        g_wq_head = (g_wq_head + 1) % WQ;
        fn(ctx);
    }
    g_in_work = 0;
}
uacpi_status uacpi_kernel_wait_for_work_completion(void) { acpi_host_run_work(); return UACPI_STATUS_OK; }

/* The poll's stand-in for IRQ 9. */
void acpi_host_poll_sci(void)
{
    if (g_sci) g_sci(g_sci_ctx);
    acpi_host_run_work();
}
uint32_t acpi_host_work_dropped(void) { return g_wq_dropped; }

#include "../include/types.h"
#include "../include/io.h"
#include "../include/vga.h"
#include "../include/appguard.h"
#include "../include/highfb.h"
#include "../include/klog.h"
#include "../include/userland.h"

#ifdef __x86_64__
/* The 64-bit beta: a long-mode gate is 16 bytes, with the upper half of
   the handler address and an IST field the kernel leaves at 0. */
typedef struct {
    uint16_t low;
    uint16_t sel;
    uint8_t  ist;
    uint8_t  flags;
    uint16_t mid;
    uint32_t high;
    uint32_t zero;
} __attribute__((packed)) idt_entry_t;

typedef struct {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed)) idt_ptr_t;

static idt_entry_t idt[256];
static idt_ptr_t   idt_ptr;

static void idt_set(int n, uintptr_t handler) {
    idt[n].low   = handler & 0xFFFF;
    idt[n].sel   = 0x08;
    idt[n].ist   = 0;
    idt[n].flags = 0x8E;   /* present, ring 0, 64-bit interrupt gate */
    idt[n].mid   = (handler >> 16) & 0xFFFF;
    idt[n].high  = (uint32_t)(handler >> 32);
    idt[n].zero  = 0;
}

static void idt_set_user(int n, uintptr_t handler) {
    idt_set(n, handler);
    idt[n].flags = 0xEE;   /* present, open to ring 3 */
}
#else
typedef struct {
    uint16_t low;
    uint16_t sel;
    uint8_t  zero;
    uint8_t  flags;
    uint16_t high;
} __attribute__((packed)) idt_entry_t;

typedef struct {
    uint16_t limit;
    uint32_t base;
} __attribute__((packed)) idt_ptr_t;

static idt_entry_t idt[256];
static idt_ptr_t   idt_ptr;

static void idt_set(int n, uint32_t handler) {
    idt[n].low   = handler & 0xFFFF;
    idt[n].sel   = 0x08;
    idt[n].zero  = 0;
    idt[n].flags = 0x8E;   /* present, ring 0, 32-bit interrupt gate */
    idt[n].high  = (handler >> 16) & 0xFFFF;
}

static void idt_set_user(int n, uint32_t handler) {
    idt_set(n, handler);
    idt[n].flags = 0xEE;   /* present, open to ring 3 */
}

#endif

/* ---- ISR/IRQ stubs ---- */
#ifdef __x86_64__
/* The 64-bit beta's stubs. Same shape as the 32-bit ones below -- error
   code (or 0) and vector pushed, then a common path -- with two
   differences the 64-bit ABI forces:

   - no pusha: fifteen pushes, then the frame pointer goes in %rdi;
   - the SSE state is saved around the C handler. The x86-64 compiler
     uses SSE registers for ordinary copies and for every float, so an
     IRQ handler can clobber the XMM registers of whatever it
     interrupted (the 32-bit kernel never used SSE at all, so it never
     had to). fxsave needs 512 bytes, 16-byte aligned, which also leaves
     the stack aligned for the call. */
__asm__(
".text\n"
".macro ISR_NOERR num\n"
".global isr\\num\n"
"isr\\num:\n"
"  pushq $0\n"
"  pushq $\\num\n"
"  jmp isr_common_stub\n"
".endm\n"

".macro ISR_ERR num\n"
".global isr\\num\n"
"isr\\num:\n"
"  pushq $\\num\n"
"  jmp isr_common_stub\n"
".endm\n"

".macro IRQ entry vec\n"
".global irq\\entry\n"
"irq\\entry:\n"
"  pushq $0\n"
"  pushq $\\vec\n"
"  jmp irq_common_stub\n"
".endm\n"

"ISR_NOERR 0\n"  "ISR_NOERR 1\n"  "ISR_NOERR 2\n"  "ISR_NOERR 3\n"
"ISR_NOERR 4\n"  "ISR_NOERR 5\n"  "ISR_NOERR 6\n"  "ISR_NOERR 7\n"
"ISR_ERR   8\n"  "ISR_NOERR 9\n"  "ISR_ERR   10\n" "ISR_ERR   11\n"
"ISR_ERR   12\n" "ISR_ERR   13\n" "ISR_ERR   14\n" "ISR_NOERR 15\n"

"IRQ  0  32\n"  "IRQ  1  33\n"  "IRQ  2  34\n"  "IRQ  3  35\n"
"IRQ  4  36\n"  "IRQ  5  37\n"  "IRQ  6  38\n"  "IRQ  7  39\n"
"IRQ  8  40\n"  "IRQ  9  41\n"  "IRQ 10  42\n"  "IRQ 11  43\n"
"IRQ 12  44\n"  "IRQ 13  45\n"  "IRQ 14  46\n"  "IRQ 15  47\n"
/* v0.9.18: MSI vectors 0x50-0x57 (kernel/msi.c) and the APIC's spurious 0xFF */
"IRQ 16  80\n"  "IRQ 17  81\n"  "IRQ 18  82\n"  "IRQ 19  83\n"
"IRQ 20  84\n"  "IRQ 21  85\n"  "IRQ 22  86\n"  "IRQ 23  87\n"
"IRQ 24 255\n"
"ISR_NOERR 128\n"

".macro SAVE_ALL\n"
"  pushq %rax\n  pushq %rbx\n  pushq %rcx\n  pushq %rdx\n"
"  pushq %rsi\n  pushq %rdi\n  pushq %rbp\n"
"  pushq %r8\n   pushq %r9\n   pushq %r10\n  pushq %r11\n"
"  pushq %r12\n  pushq %r13\n  pushq %r14\n  pushq %r15\n"
"  movq  %rsp, %rbx\n"
"  subq  $512, %rsp\n"
"  andq  $-16, %rsp\n"
"  fxsave (%rsp)\n"
"  cld\n"
"  movq  %rbx, %rdi\n"
".endm\n"
".macro RESTORE_ALL\n"
"  fxrstor (%rsp)\n"
"  movq  %rbx, %rsp\n"
"  popq %r15\n  popq %r14\n  popq %r13\n  popq %r12\n"
"  popq %r11\n  popq %r10\n  popq %r9\n   popq %r8\n"
"  popq %rbp\n  popq %rdi\n  popq %rsi\n"
"  popq %rdx\n  popq %rcx\n  popq %rbx\n  popq %rax\n"
"  addq  $16, %rsp\n"
"  iretq\n"
".endm\n"

"isr_common_stub:\n"
"  SAVE_ALL\n"
"  call isr_handler\n"
"  RESTORE_ALL\n"

"irq_common_stub:\n"
"  SAVE_ALL\n"
"  call irq_handler\n"
"  RESTORE_ALL\n"
);

/* ---- Registers struct (matches the 64-bit stub's frame) ---- */
typedef struct {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rbp, rdi, rsi, rdx, rcx, rbx, rax;
    uint64_t int_no, err_code;
    uint64_t rip, cs, rflags, rsp, ss;
} regs_t;
#else
/* ---- ISR/IRQ stubs ---- */
/* Note: NO 'sti' before iret - iret restores eflags which re-enables IF */
__asm__(
".macro ISR_NOERR num\n"
".global isr\\num\n"
"isr\\num:\n"
"  push $0\n"
"  push $\\num\n"
"  jmp isr_common_stub\n"
".endm\n"

".macro ISR_ERR num\n"
".global isr\\num\n"
"isr\\num:\n"
"  push $\\num\n"
"  jmp isr_common_stub\n"
".endm\n"

".macro IRQ entry vec\n"
".global irq\\entry\n"
"irq\\entry:\n"
"  push $0\n"
"  push $\\vec\n"
"  jmp irq_common_stub\n"
".endm\n"

"ISR_NOERR 0\n"  "ISR_NOERR 1\n"  "ISR_NOERR 2\n"  "ISR_NOERR 3\n"
"ISR_NOERR 4\n"  "ISR_NOERR 5\n"  "ISR_NOERR 6\n"  "ISR_NOERR 7\n"
"ISR_ERR   8\n"  "ISR_NOERR 9\n"  "ISR_ERR   10\n" "ISR_ERR   11\n"
"ISR_ERR   12\n" "ISR_ERR   13\n" "ISR_ERR   14\n" "ISR_NOERR 15\n"

"IRQ  0  32\n"  "IRQ  1  33\n"  "IRQ  2  34\n"  "IRQ  3  35\n"
"IRQ  4  36\n"  "IRQ  5  37\n"  "IRQ  6  38\n"  "IRQ  7  39\n"
"IRQ  8  40\n"  "IRQ  9  41\n"  "IRQ 10  42\n"  "IRQ 11  43\n"
"IRQ 12  44\n"  "IRQ 13  45\n"  "IRQ 14  46\n"  "IRQ 15  47\n"
/* v0.9.18: MSI vectors 0x50-0x57 (kernel/msi.c) and the APIC's spurious 0xFF */
"IRQ 16  80\n"  "IRQ 17  81\n"  "IRQ 18  82\n"  "IRQ 19  83\n"
"IRQ 20  84\n"  "IRQ 21  85\n"  "IRQ 22  86\n"  "IRQ 23  87\n"
"IRQ 24 255\n"
"ISR_NOERR 128\n"

"isr_common_stub:\n"
"  pusha\n"
"  cld\n"               /* ring 3 may have set it */
"  mov  %ds, %ax\n"
"  push %eax\n"
"  mov  $0x10, %ax\n"
"  mov  %ax, %ds\n"
"  mov  %ax, %es\n"
"  mov  %ax, %fs\n"
"  mov  %ax, %gs\n"
/* The frame pointer isr_handler takes as its argument. Without this the
   call passed no argument at all, so `r` was whatever sat above the
   return address -- the saved DS selector, 0x10 -- and every field the
   panic screen printed was read from low memory instead of the fault.
   The exception NAME comes from r->int_no, so the screen did not even
   report which exception had happened: a panic on real hardware showed
   "Divide By Zero", EIP 0x0, and registers holding fragments of GRUB's
   GCC version string. Nothing in the kernel noticed, because HavenDOS
   polls its devices and nothing depends on this path until something
   faults. */
"  push %esp\n"
"  call isr_handler\n"
"  add  $4, %esp\n"
"  pop  %eax\n"
"  mov  %ax, %ds\n"
"  mov  %ax, %es\n"
"  mov  %ax, %fs\n"
"  mov  %ax, %gs\n"
"  popa\n"
"  add  $8, %esp\n"
"  iret\n"         /* iret restores EFLAGS.IF automatically */

"irq_common_stub:\n"
"  pusha\n"
"  cld\n"               /* ring 3 may have set it */
"  mov  %ds, %ax\n"
"  push %eax\n"
"  mov  $0x10, %ax\n"
"  mov  %ax, %ds\n"
"  mov  %ax, %es\n"
"  mov  %ax, %fs\n"
"  mov  %ax, %gs\n"
/* The same missing argument as isr_common_stub, and this one ran a
   hundred times a second rather than only on a fault.

   irq_handler() reads r->int_no to decide which IRQ fired and then calls
   irq_handlers[irq]() -- so with `r` pointing at the saved DS selector
   instead of the frame, the index came out of low memory and the kernel
   was picking a function pointer out of an array by lottery, on every
   timer tick. It also meant IRQ0 almost never reached pit_tick(), so
   pit_overflows -- which boot_ms() reads as one of its two clocks --
   stayed near zero and the polled clock carried everything alone.

   Nothing depended on IRQs working, so nothing reported them broken. */
"  push %esp\n"
"  call irq_handler\n"
"  add  $4, %esp\n"
"  pop  %eax\n"
"  mov  %ax, %ds\n"
"  mov  %ax, %es\n"
"  mov  %ax, %fs\n"
"  mov  %ax, %gs\n"
"  popa\n"
"  add  $8, %esp\n"
"  iret\n"
);

/* ---- Registers struct (matches stub stack frame) ---- */
typedef struct {
    uint32_t ds;
    uint32_t edi, esi, ebp, esp_dummy, ebx, edx, ecx, eax;
    uint32_t int_no, err_code;
    uint32_t eip, cs, eflags, useresp, ss;
} regs_t;
#endif

/* ---- IRQ handler table ---- */
typedef void (*irq_cb_t)(void);
static irq_cb_t irq_handlers[16];

void irq_register(int n, irq_cb_t h) { if(n>=0&&n<16) irq_handlers[n]=h; }

extern void pit_tick(void);   /* in pit.c */
extern uint32_t get_ticks(void);  /* in pit.c */
extern void lag_tick(uintptr_t ip) __attribute__((weak));   /* kernel/lag.c: a number put in a list */
extern void kpoll_tick(void); /* in kpoll.c -- counts and flags, no work */
/* v0.9.18.8: the one piece of work the tick does. kernel/sound.c's feed
   copies ready sound into the card's ring: integer only, its own state,
   no allocation, no driver buffer -- and the only way music survives a
   main path that is busy for longer than a quarter of a second. Weak, so
   a build or test without the mixer links. */
extern void snd_irq(void) __attribute__((weak));
static inline void snd_irq_call(void){ if(snd_irq) snd_irq(); }

/* ── v0.8.8 "Helios": WHAT IRQ0 DOES, AND WHAT IT MUST NOT ───────────
 *
 * Two counters and a handful of compares.  pit_tick() increments
 * pit_overflows, which boot_ms() reads as one of its two clocks;
 * kpoll_tick() increments its own tick count and sets the due flags
 * kernel_poll() reads.  Neither does any work, and that is the whole
 * design -- include/kpoll.h has the argument, and it comes down to
 * every layer in this tree sharing module-level buffers that are not
 * reentrant.
 *
 * NOTHING CALLED FROM HERE MAY READ THE POLLED CLOCK.  get_ticks() goes
 * through pit_us(), which mutates last_pit_val and us_frac and is
 * itself non-reentrant: an IRQ0 that read the clock would corrupt the
 * clock.  It is declared above and deliberately not called; v0.7.12's
 * two pit_us() defects are what that function's header is about, and
 * the second one -- an overflow after a wrap -- is reachable precisely
 * when two readers interleave.
 *
 * kpoll_tick() is called unconditionally for IRQ0, before the
 * registered handler rather than after, so a handler that spends time
 * cannot delay the flags.  tools/check_kpoll_sites.py refuses a call
 * to kernel_poll() from this file. */
#ifdef __x86_64__
#define TICK_IP(r) ((uintptr_t)(r)->rip)
#else
#define TICK_IP(r) ((uintptr_t)(r)->eip)
#endif
static void irq_dispatch(regs_t *r) {
    /* v0.9.18: MSI goes to the local APIC, never to the PIC -- so its EOI
       goes there too, and the PIC's must not be sent. 0xFF is the APIC's
       spurious vector, which takes no EOI at all. */
    if(r->int_no == 0x57){
        /* v0.9.18.1: the APIC timer standing in for the PIT (kernel/msi.c) */
        extern int lapic_timer_active(void);
        extern void lapic_eoi(void);
        if(lapic_timer_active()){
            static uint32_t m; pit_tick(); if(lag_tick) lag_tick(TICK_IP(r)); if(++m % 10u == 0){ kpoll_tick(); snd_irq_call(); }
            if(irq_handlers[0]) irq_handlers[0]();
            lapic_eoi();
            return;
        }
    }
    if(r->int_no >= 0x50 && r->int_no < 0x58){
        extern void msi_dispatch(int slot);
        msi_dispatch((int)r->int_no - 0x50);
        return;
    }
    if(r->int_no == 0xFF) return;
    int irq = (int)r->int_no - 32;
    /* v0.9.15: the PIT runs at 1000 Hz now; kpoll keeps its 100 */
    if(irq == 0){ static uint32_t n; pit_tick(); if(lag_tick) lag_tick(TICK_IP(r)); if(++n % 10u == 0){ kpoll_tick(); snd_irq_call(); } }
    if(irq >= 0 && irq < 16 && irq_handlers[irq])
        irq_handlers[irq]();
    /* Send EOI */
    if(irq >= 8) outb(0xA0, 0x20);
    outb(0x20, 0x20);
}

void irq_handler(regs_t *r) {
    extern int lapic_timer_active(void);
    if((r->cs & 3) != 3){ irq_dispatch(r); return; }
    /* It came in ring 3: the kernel's page tables for the work, and after a
       timer tick (sent off already) a turn for the rest of the system. */
    struct uproc *p = user_from_ring3();
    irq_dispatch(r);
    if(r->int_no == 32 || (r->int_no == 0x57 && lapic_timer_active())) user_tick(p);
    user_back_to_ring3(p);
}

/* ---- Exception handler ---- */
static const char *exc_names[] = {
    "Divide By Zero",        "Debug",              "NMI",
    "Breakpoint",            "Overflow",           "Bound Range",
    "Invalid Opcode",        "Device Not Available","Double Fault",
    "Coprocessor Overrun",   "Invalid TSS",        "Segment Not Present",
    "Stack Fault",           "General Protection", "Page Fault",
    "Reserved"
};

#ifdef __x86_64__
#define REG_IP(r) ((r)->rip)
#else
#define REG_IP(r) ((r)->eip)
#endif
void isr_handler(regs_t *r) {
    /* From ring 3: a call, or a program that did what it may not. Only the
       program ends. An NMI and a double fault are not its doing. */
    if((r->cs & 3) == 3){
        struct uproc *p = user_from_ring3();
        if(r->int_no == 0x80){
            user_syscall(p, r);
            user_back_to_ring3(p);
            return;
        }
        if(r->int_no != 2 && r->int_no != 8)
            user_fault(p, (uint32_t)r->int_no, (uintptr_t)REG_IP(r));   /* does not return */
    }
    /* Disable interrupts and show panic screen */
    __asm__ volatile("cli");

    /* ── AN APP'S FAULT IS NOT THE SYSTEM'S, v0.8.8.4 ─────────────────
       If the desktop armed a guard around an app, hand the fault to
       kernel/appguard.c, which restores the desktop's stack and
       returns there instead of halting. include/appguard.h has the
       limits -- the short version is that this catches the fault and
       not the damage, because there is no memory protection here.

       #DF IS EXCLUDED ON PURPOSE. A double fault means the CPU could
       not deliver an earlier exception, usually because the stack is
       gone, and a recovery that needs a working stack cannot be the
       answer to not having one. That one still panics. */
    /* v0.9.19.7: page 0 is read-only while apps run (highfb_null_guard).
       A write there by an app ends the app, below. By the system itself,
       outside any app, it is logged and goes through, as it always did:
       a panic would be worse than the bug. */
    if(r->int_no == 14 && (r->err_code & 3) == 3 && !appguard_armed()){
        uintptr_t at; __asm__ volatile("mov %%cr2, %0" : "=r"(at));
        if(at < 4096u){
            highfb_null_guard(0);
            klog(KLOG_WARN, "null pointer: the system wrote to address 0x%x, from 0x%x",
                 (uint32_t)at, (uint32_t)REG_IP(r));
            return;
        }
    }
    if(r->int_no != 8 && appguard_armed())
        appguard_fault((uint32_t)r->int_no, (uint32_t)REG_IP(r));   /* does not return */

    { extern void vga_panic_takeover(void) __attribute__((weak));   /* v0.9.19.4: off the windows, onto the screen */
      if(vga_panic_takeover) vga_panic_takeover(); }
    vga_set_color(VGA_WHITE, VGA_RED);
    /* ── v0.8.8: THE WHOLE GRID, not 80x25 ────────────────────────────
       This painted a fixed 80x25 rectangle.  Correct while that was the
       largest grid there was; on a 1080p framebuffer console at 240x135
       it is a small red box in the top-left sixth of a screen still
       showing whatever was on it, with the register dump inside the box
       and the rest of the panel holding the desktop.
       Found by tools/check_console_grid.py's sibling rule while that
       check was being written, and it is the one screen in the system
       that absolutely must not be half-drawn. */
    for(int y=0;y<vga_rows();y++) for(int x=0;x<vga_cols();x++)
        vga_putchar_at(' ',x,y,VGA_WHITE,VGA_RED);
    /* v0.9.15.10: the rules and title were 80 characters wide; on a 160x50
       console the rule stopped halfway and the title wrapped off-centre */
    {
        int w = vga_cols();
        const char *t = "*** KERNEL PANIC ***";
        for(int x=0;x<w;x++){ vga_putchar_at('=',x,0,VGA_WHITE,VGA_RED); vga_putchar_at('=',x,2,VGA_WHITE,VGA_RED); }
        int tx = (w - 20) / 2;
        for(int i=0;t[i];i++) vga_putchar_at(t[i],tx+i,1,VGA_WHITE,VGA_RED);
    }
#ifdef __x86_64__
    vga_set_cursor(2,4);
    if(r->int_no < 16)
        vga_printf("Exception: %s  (#%u)", exc_names[r->int_no], (uint32_t)r->int_no);
    else
        vga_printf("Exception #%u", (uint32_t)r->int_no);
    vga_set_cursor(2,6);
    vga_printf("Error Code : 0x%x", (uint32_t)r->err_code);
    vga_set_cursor(2,7);
    /* 0x and all sixteen digits only when the top half says something: the
       kernel runs below 4 GB, and "0x0  22fa25" read as two numbers */
    if(r->rip >> 32) vga_printf("RIP        : 0x%x%08x", (uint32_t)(r->rip >> 32), (uint32_t)r->rip);
    else             vga_printf("RIP        : 0x%x", (uint32_t)r->rip);
    vga_set_cursor(2,8);
    vga_printf("CS         : 0x%x  RFLAGS: 0x%x  RSP: 0x%x", (uint32_t)r->cs,
               (uint32_t)r->rflags, (uint32_t)r->rsp);
    vga_set_cursor(2,10);
    vga_printf("RAX=0x%x  RBX=0x%x  RCX=0x%x  RDX=0x%x",
               (uint32_t)r->rax, (uint32_t)r->rbx, (uint32_t)r->rcx, (uint32_t)r->rdx);
    vga_set_cursor(2,11);
    vga_printf("RSI=0x%x  RDI=0x%x  RBP=0x%x  (low 32 bits)",
               (uint32_t)r->rsi, (uint32_t)r->rdi, (uint32_t)r->rbp);
    if(r->int_no == 14){
        uintptr_t cr2; __asm__ volatile("mov %%cr2, %0" : "=r"(cr2));
        vga_set_cursor(2,12);
        if((uint64_t)cr2 >> 32) vga_printf("CR2        : 0x%x%08x", (uint32_t)((uint64_t)cr2 >> 32), (uint32_t)cr2);
        else                    vga_printf("CR2        : 0x%x", (uint32_t)cr2);
    }
#else
    vga_set_cursor(2,4);
    if(r->int_no < 16)
        vga_printf("Exception: %s  (#%u)", exc_names[r->int_no], r->int_no);
    else
        vga_printf("Exception #%u", r->int_no);
    vga_set_cursor(2,6);
    vga_printf("Error Code : 0x%x", r->err_code);
    vga_set_cursor(2,7);
    vga_printf("EIP        : 0x%x", r->eip);
    vga_set_cursor(2,8);
    vga_printf("CS         : 0x%x  EFLAGS: 0x%x", r->cs, r->eflags);
    vga_set_cursor(2,10);
    vga_printf("EAX=0x%x  EBX=0x%x  ECX=0x%x  EDX=0x%x",
               r->eax, r->ebx, r->ecx, r->edx);
    vga_set_cursor(2,11);
    vga_printf("ESI=0x%x  EDI=0x%x  EBP=0x%x",
               r->esi, r->edi, r->ebp);
#endif
    vga_set_cursor(2,14);
    vga_puts("System halted. Hold the power button to turn off, then start again.");
    vga_flush();
    for(;;) __asm__ volatile("hlt");
}

/* ---- Forward decls ---- */
extern void isr0(void);  extern void isr1(void);  extern void isr2(void);
extern void isr3(void);  extern void isr4(void);  extern void isr5(void);
extern void isr6(void);  extern void isr7(void);  extern void isr8(void);
extern void isr9(void);  extern void isr10(void); extern void isr11(void);
extern void isr12(void); extern void isr13(void); extern void isr14(void);
extern void isr15(void);
extern void irq0(void);  extern void irq1(void);  extern void irq2(void);
extern void irq3(void);  extern void irq4(void);  extern void irq5(void);
extern void irq6(void);  extern void irq7(void);  extern void irq8(void);
extern void irq9(void);  extern void irq10(void); extern void irq11(void);
extern void irq12(void); extern void irq13(void); extern void irq14(void);
extern void irq15(void);
extern void irq16(void); extern void irq17(void); extern void irq18(void);
extern void irq19(void); extern void irq20(void); extern void irq21(void);
extern void irq22(void); extern void irq23(void); extern void irq24(void);
extern void isr128(void);

void idt_init(void) {
    /* Zero IDT */
    for(int i=0;i<256;i++) {
        idt[i].low=0; idt[i].sel=0x08;
        idt[i].zero=0; idt[i].flags=0; idt[i].high=0;
    }

    /* Exceptions */
    idt_set(0,(uintptr_t)isr0);   idt_set(1,(uintptr_t)isr1);
    idt_set(2,(uintptr_t)isr2);   idt_set(3,(uintptr_t)isr3);
    idt_set(4,(uintptr_t)isr4);   idt_set(5,(uintptr_t)isr5);
    idt_set(6,(uintptr_t)isr6);   idt_set(7,(uintptr_t)isr7);
    idt_set(8,(uintptr_t)isr8);   idt_set(9,(uintptr_t)isr9);
    idt_set(10,(uintptr_t)isr10); idt_set(11,(uintptr_t)isr11);
    idt_set(12,(uintptr_t)isr12); idt_set(13,(uintptr_t)isr13);
    idt_set(14,(uintptr_t)isr14); idt_set(15,(uintptr_t)isr15);

    /* IRQs (remapped to 0x20-0x2F) */
    idt_set(32,(uintptr_t)irq0);  idt_set(33,(uintptr_t)irq1);
    idt_set(34,(uintptr_t)irq2);  idt_set(35,(uintptr_t)irq3);
    idt_set(36,(uintptr_t)irq4);  idt_set(37,(uintptr_t)irq5);
    idt_set(38,(uintptr_t)irq6);  idt_set(39,(uintptr_t)irq7);
    idt_set(40,(uintptr_t)irq8);  idt_set(41,(uintptr_t)irq9);
    idt_set(42,(uintptr_t)irq10); idt_set(43,(uintptr_t)irq11);
    idt_set(44,(uintptr_t)irq12); idt_set(45,(uintptr_t)irq13);
    idt_set(46,(uintptr_t)irq14); idt_set(47,(uintptr_t)irq15);
    /* v0.9.18: MSI (kernel/msi.c) */
    idt_set(0x50,(uintptr_t)irq16); idt_set(0x51,(uintptr_t)irq17);
    idt_set(0x52,(uintptr_t)irq18); idt_set(0x53,(uintptr_t)irq19);
    idt_set(0x54,(uintptr_t)irq20); idt_set(0x55,(uintptr_t)irq21);
    idt_set(0x56,(uintptr_t)irq22); idt_set(0x57,(uintptr_t)irq23);
    idt_set(0xFF,(uintptr_t)irq24);
    idt_set_user(0x80,(uintptr_t)isr128);

    /* Load IDT */
    idt_ptr.limit = sizeof(idt) - 1;
    idt_ptr.base  = (uintptr_t)&idt;
    __asm__ volatile("lidt (%0)" :: "r"(&idt_ptr) : "memory");

    /* Remap PIC: IRQ0-7 -> INT 0x20-0x27, IRQ8-15 -> INT 0x28-0x2F */
    outb(0x20,0x11); io_wait();
    outb(0xA0,0x11); io_wait();
    outb(0x21,0x20); io_wait();
    outb(0xA1,0x28); io_wait();
    outb(0x21,0x04); io_wait();
    outb(0xA1,0x02); io_wait();
    outb(0x21,0x01); io_wait();
    outb(0xA1,0x01); io_wait();

    /* Mask ALL IRQs initially - unmask only what we need */
    outb(0x21,0xFF);
    outb(0xA1,0xFF);

    /* Interrupts stay OFF until caller does sti */
}

/* Call after IDT is loaded to enable just timer + keyboard */
void irq_enable_basic(void) {
    outb(0x21, 0xFC);   /* unmask IRQ0 (timer) + IRQ1 (keyboard) */
    outb(0xA1, 0xFF);   /* keep slave masked */
    __asm__ volatile("sti");
}

/* ── Enable mouse (IRQ12 via slave PIC) ──────────────────────────────
 *
 * v0.8.8, AND IT IS NOT WHAT THE BOOT LOG SAID.  The line
 *
 *     ok  PS/2: keyboard on IRQ1, mouse on IRQ12
 *
 * was wrong, and the reason it was wrong is NOT the reason that was
 * written down.  The note it came from said the slave PIC stays masked
 * and so IRQ12 cannot fire.  That is false: this function unmasks
 * IRQ12 and the cascade on IRQ2, and kernel/main.c calls it on the
 * line immediately before printing that log entry.
 *
 * THREE layers decide whether an IRQ12 reaches a handler, and the PIC
 * is only the middle one:
 *
 *   1. the 8042 controller must GENERATE it.  drivers/mouse.c's
 *      mouse_init() clears bit 1 of the config byte -- "IRQ12 stays
 *      off, we poll instead" -- so it never does.
 *   2. the PIC must not mask it.  This function unmasks it.
 *   3. something must be REGISTERED for it.  Nothing is:
 *      drivers/keyboard.c is the only caller of irq_register() in the
 *      tree and it registers IRQ1.
 *
 * So the mouse is polled, the log line was fiction, and a note that
 * blamed layer 2 would have sent somebody to edit the one layer that
 * was innocent.  A recorded gap is a hypothesis, not a finding --
 * v0.8.7.6 wrote down that it could not tell tx_seq from rx_seq and
 * was right that the check was impossible and wrong about why.
 *
 * The unmask STAYS, and that is a deliberate choice rather than
 * neglect.  It costs nothing, a spurious IRQ12 is already handled
 * correctly (no handler, EOI to both PICs, return), and removing it
 * would be a third edit in a release whose subject is that this area
 * had one claim too many.  tools/check_boot_log.py now refuses a boot
 * log line that claims an IRQ without BOTH an unmask and an
 * irq_register(), so the claim cannot come back while layer 3 is
 * missing. */
void irq_enable_mouse(void) {
    outb(0xA1, inb(0xA1) & ~(1<<4));  /* unmask IRQ12 */
    outb(0x21, inb(0x21) & ~(1<<2));  /* unmask IRQ2 (cascade) */
}

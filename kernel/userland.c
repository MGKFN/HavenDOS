#include "../include/userland.h"
#include "../include/klog.h"
#include "../include/vga.h"
#include "../include/pit.h"

extern int   keyboard_getchar(void);
extern void *kmalloc(size_t size);
extern void  kfree(void *p);
extern int   vfs_read(const char *name, char *buf, uint32_t bufsz);
extern int   vfs_write(const char *name, const char *data, uint32_t size);
extern int   vfs_exists(const char *name);

extern uint8_t boot_stack_top[];
extern void    enter_usermode(uintptr_t entry, uintptr_t user_stack);

static uint8_t g_user_stack[8192] __attribute__((aligned(16)));
static uint8_t g_tss_rsp0_stack[16384] __attribute__((aligned(16)));

static volatile uintptr_t g_ret_sp = 0;
static volatile uintptr_t g_ret_ip = 0;
static volatile int       g_user_ping_ok = 0;

#ifdef __x86_64__

/* Matches the 64-bit interrupt stack frame pushed in kernel/idt.c */
typedef struct {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rbp, rdi, rsi, rdx, rcx, rbx, rax;
    uint64_t int_no, err_code;
    uint64_t rip, cs, rflags, rsp, ss;
} userland_regs_t;

typedef struct {
    uint32_t reserved0;
    uint64_t rsp0;
    uint64_t rsp1;
    uint64_t rsp2;
    uint64_t reserved1;
    uint64_t ist[7];
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t iopb_offset;
} __attribute__((packed, aligned(16))) tss64_t;

extern uint64_t tss64_desc[2];
extern uint64_t boot_pml4[];
extern uint64_t boot_pdpt[];
extern uint64_t boot_pd[];

static tss64_t g_tss64;

__attribute__((naked)) static void userland_ring3_probe(void) {
    __asm__ volatile(
        "movq $0, %rax\n"      /* SYS_PING */
        "int  $0x80\n"
        "movq %rax, %rdi\n"
        "movq $1, %rax\n"      /* SYS_EXIT */
        "int  $0x80\n"
        "1: jmp 1b\n"
    );
}

__attribute__((noinline)) static void userland_run_probe(uintptr_t entry, uintptr_t ustack) {
    __asm__ volatile(
        "pushq %%rbx\n"
        "pushq %%rbp\n"
        "pushq %%r12\n"
        "pushq %%r13\n"
        "pushq %%r14\n"
        "pushq %%r15\n"
        "movq  %%rsp, %0\n"
        "leaq  1f(%%rip), %%rax\n"
        "movq  %%rax, %1\n"
        "movq  %2, %%rdi\n"
        "movq  %3, %%rsi\n"
        "call  enter_usermode\n"
        "1:\n"
        "popq  %%r15\n"
        "popq  %%r14\n"
        "popq  %%r13\n"
        "popq  %%r12\n"
        "popq  %%rbp\n"
        "popq  %%rbx\n"
        : "=m"(g_ret_sp), "=m"(g_ret_ip)
        : "r"((uint64_t)entry), "r"((uint64_t)ustack)
        : "rax", "rcx", "rdx", "rsi", "rdi", "r8", "r9", "r10", "r11", "memory"
    );
}

static void userland_setup_tss(void) {
    uint64_t base  = (uint64_t)(uintptr_t)&g_tss64;
    uint32_t limit = (uint32_t)(sizeof(g_tss64) - 1);

    for (uint32_t i = 0; i < sizeof(g_tss64); i++) {
        ((uint8_t *)&g_tss64)[i] = 0;
    }
    g_tss64.rsp0 = (uint64_t)(uintptr_t)(g_tss_rsp0_stack + sizeof(g_tss_rsp0_stack));
    g_tss64.iopb_offset = (uint16_t)sizeof(g_tss64);

    tss64_desc[0] = ((uint64_t)(limit & 0xFFFFu))
                  | ((base & 0xFFFFFFull) << 16)
                  | (0x89ull << 40)
                  | (((uint64_t)(limit >> 16) & 0xFull) << 48)
                  | (((base >> 24) & 0xFFull) << 56);
    tss64_desc[1] = (base >> 32) & 0xFFFFFFFFull;

    __asm__ volatile("ltr %w0" :: "r"((uint16_t)0x28) : "memory");
}

static void userland_allow_page(uintptr_t addr) {
    uint64_t pdpt_idx = ((uint64_t)addr >> 30) & 0x3ull;
    uint64_t pd_idx   = ((uint64_t)addr >> 21) & 0x7FFull;

    boot_pml4[0]        |= 0x04ull;
    boot_pdpt[pdpt_idx] |= 0x04ull;
    boot_pd[pd_idx]     |= 0x04ull;
}

static void userland_flush_tlb(void) {
    uint64_t cr3;
    __asm__ volatile("movq %%cr3, %0" : "=r"(cr3));
    __asm__ volatile("movq %0, %%cr3" :: "r"(cr3) : "memory");
}

static void userland_mark_user_range(uintptr_t start, size_t sz) {
    uintptr_t end = start + sz - 1u;
    for (uintptr_t a = start & ~(uintptr_t)0x1FFFFFull; a <= end; a += 0x200000ull) {
        userland_allow_page(a);
    }
    userland_flush_tlb();
}

#else /* 32-bit x86 */

/* Matches the 32-bit interrupt stack frame pushed in kernel/idt.c */
typedef struct {
    uint32_t ds;
    uint32_t edi, esi, ebp, esp_dummy, ebx, edx, ecx, eax;
    uint32_t int_no, err_code;
    uint32_t eip, cs, eflags, useresp, ss;
} userland_regs_t;

typedef struct {
    uint32_t prev_tss;
    uint32_t esp0, ss0;
    uint32_t esp1, ss1;
    uint32_t esp2, ss2;
    uint32_t cr3, eip, eflags;
    uint32_t eax, ecx, edx, ebx;
    uint32_t esp, ebp, esi, edi;
    uint32_t es, cs, ss, ds, fs, gs;
    uint32_t ldt;
    uint16_t trap;
    uint16_t iomap_base;
} __attribute__((packed, aligned(16))) tss32_t;

extern uint64_t tss32_desc;
static tss32_t  g_tss32;

__attribute__((naked)) static void userland_ring3_probe(void) {
    __asm__ volatile(
        "movl $0, %eax\n"      /* SYS_PING */
        "int  $0x80\n"
        "movl %eax, %ebx\n"
        "movl $1, %eax\n"      /* SYS_EXIT */
        "int  $0x80\n"
        "1: jmp 1b\n"
    );
}

__attribute__((noinline)) static void userland_run_probe(uintptr_t entry, uintptr_t ustack) {
    __asm__ volatile(
        "pushl %%ebx\n"
        "pushl %%ebp\n"
        "pushl %%esi\n"
        "pushl %%edi\n"
        "movl  %%esp, %0\n"
        "movl  $1f, %1\n"
        "pushl %3\n"
        "pushl %2\n"
        "call  enter_usermode\n"
        "addl  $8, %%esp\n"
        "1:\n"
        "popl  %%edi\n"
        "popl  %%esi\n"
        "popl  %%ebp\n"
        "popl  %%ebx\n"
        : "=m"(g_ret_sp), "=m"(g_ret_ip)
        : "r"((uint32_t)entry), "r"((uint32_t)ustack)
        : "eax", "ecx", "edx", "memory"
    );
}

static void userland_setup_tss(void) {
    uint32_t base  = (uint32_t)(uintptr_t)&g_tss32;
    uint32_t limit = (uint32_t)(sizeof(g_tss32) - 1);

    for (uint32_t i = 0; i < sizeof(g_tss32); i++) {
        ((uint8_t *)&g_tss32)[i] = 0;
    }
    g_tss32.ss0        = 0x10;
    g_tss32.esp0       = (uint32_t)(uintptr_t)(g_tss_rsp0_stack + sizeof(g_tss_rsp0_stack));
    g_tss32.iomap_base = (uint16_t)sizeof(g_tss32);

    tss32_desc = ((uint64_t)(limit & 0xFFFFu))
               | (((uint64_t)base & 0xFFFFFFull) << 16)
               | (0x89ull << 40)
               | (((uint64_t)(limit >> 16) & 0xFull) << 48)
               | (((uint64_t)(base >> 24) & 0xFFull) << 56);

    __asm__ volatile("ltr %w0" :: "r"((uint16_t)0x28) : "memory");
}

static void userland_mark_user_range(uintptr_t start, size_t sz) {
    (void)start;
    (void)sz;
}

#endif

static uintptr_t userland_dispatch_syscall(uintptr_t nr, uintptr_t a0, uintptr_t a1, uintptr_t a2, int *do_exit) {
    *do_exit = 0;

    switch (nr) {
        case SYS_PING:
            g_user_ping_ok = 1;
            return (uintptr_t)0x4841564Eul; /* "HAVN" */
        case SYS_EXIT:
            *do_exit = 1;
            return 0;
        case SYS_LOG:
            klog(KLOG_INFO, "userland: syscall log arg=0x%x", (uint32_t)a0);
            return 0;
        case SYS_WRITE: {
            const char *buf = (const char *)a0;
            uint32_t len = (uint32_t)a1;
            if (!buf) return (uintptr_t)-1;
            if (len > 4096u) len = 4096u;
            for (uint32_t i = 0; i < len; i++) {
                vga_putchar(buf[i]);
            }
            return (uintptr_t)len;
        }
        case SYS_PUTCHAR:
            vga_putchar((char)a0);
            return 0;
        case SYS_CLEAR:
            vga_clear();
            return 0;
        case SYS_GETCHAR: {
            int ch;
            __asm__ volatile("sti");
            ch = keyboard_getchar();
            __asm__ volatile("cli");
            return (uintptr_t)ch;
        }
        case SYS_GET_TICKS:
            return (uintptr_t)get_ticks();
        case SYS_BOOT_MS:
            return (uintptr_t)boot_ms();
        case SYS_SLEEP_MS: {
            uint32_t ms = (uint32_t)a0;
            if (ms > 60000u) ms = 60000u;
            __asm__ volatile("sti");
            sleep_ms(ms);
            __asm__ volatile("cli");
            return 0;
        }
        case SYS_ALLOC: {
            size_t sz = (size_t)a0;
            if (sz == 0 || sz > (16u * 1024u * 1024u)) return 0;
            void *p = kmalloc(sz);
            if (p) userland_mark_user_range((uintptr_t)p, sz);
            return (uintptr_t)p;
        }
        case SYS_FREE:
            kfree((void *)a0);
            return 0;
        case SYS_FS_READ: {
            const char *name = (const char *)a0;
            char *buf = (char *)a1;
            uint32_t bufsz = (uint32_t)a2;
            if (!name || !buf) return (uintptr_t)-1;
            return (uintptr_t)vfs_read(name, buf, bufsz);
        }
        case SYS_FS_WRITE: {
            const char *name = (const char *)a0;
            const char *data = (const char *)a1;
            uint32_t len = (uint32_t)a2;
            if (!name || !data) return (uintptr_t)-1;
            return (uintptr_t)vfs_write(name, data, len);
        }
        case SYS_FS_EXISTS: {
            const char *name = (const char *)a0;
            if (!name) return (uintptr_t)-1;
            return (uintptr_t)vfs_exists(name);
        }
        default:
            return (uintptr_t)-1;
    }
}

void userland_syscall(void *regs_ptr) {
    userland_regs_t *r = (userland_regs_t *)regs_ptr;
    int do_exit = 0;

#ifdef __x86_64__
    r->rax = (uint64_t)userland_dispatch_syscall(
        (uintptr_t)r->rax, (uintptr_t)r->rdi, (uintptr_t)r->rsi, (uintptr_t)r->rdx, &do_exit);
    if (do_exit && g_ret_ip != 0) {
        r->rip    = (uint64_t)g_ret_ip;
        r->cs     = 0x08;
        r->ss     = 0x10;
        r->rsp    = (uint64_t)g_ret_sp;
        r->rflags = 0x202;
    }
#else
    r->eax = (uint32_t)userland_dispatch_syscall(
        (uintptr_t)r->eax, (uintptr_t)r->ebx, (uintptr_t)r->ecx, (uintptr_t)r->edx, &do_exit);
    if (do_exit && g_ret_ip != 0) {
        r->eip     = (uint32_t)g_ret_ip;
        r->cs      = 0x08;
        r->ds      = 0x10;
        r->ss      = 0x10;
        r->useresp = (uint32_t)g_ret_sp;
        r->eflags  = 0x202;
    }
#endif
}

void userland_init(void) {
    userland_setup_tss();
    userland_mark_user_range((uintptr_t)userland_ring3_probe, 64u);
    userland_mark_user_range((uintptr_t)g_user_stack, sizeof(g_user_stack));

    g_user_ping_ok = 0;
    userland_run_probe((uintptr_t)userland_ring3_probe,
                       (uintptr_t)(g_user_stack + sizeof(g_user_stack)));
    g_ret_ip = 0;
    g_ret_sp = 0;

    klog(g_user_ping_ok ? KLOG_OK : KLOG_WARN,
         "userland: ring-3 TSS + int 0x80 %s",
         g_user_ping_ok ? "ok" : "no ping");
}

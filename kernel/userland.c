/* kernel/userland.c -- ring 3: programs that cannot reach the kernel.

   Begun by JSplashh (PR #70): the ring 3 segments, the TSS, int 0x80 and
   its calls. This version gives every program an address space and a
   kernel stack of its own, and checks what it hands over.

   THE WAY IN AND OUT
     userland_run() builds a space, and user_go() leaves for ring 3 in it.
     Whatever happens there -- int 0x80, a fault, an interrupt -- comes in
     through kernel/idt.c on the program's kernel stack (the TSS names it).
     idt.c first calls user_from_ring3(), which loads the kernel's page
     tables; from then on the kernel is itself again, and interrupts may
     come. user_back_to_ring3() is the reverse, with interrupts off.
     A program ends by user_leave(): back on the stack userland_run() was
     called on, as if user_go() returned.

   SEVERAL AT ONCE
     A program runs inside the task that started it. While it sleeps in a
     call, or on a timer tick, other tasks get their turn, and one of them
     may run a program too. That works because everything about a program
     is in its uproc_t, and g_run and the TSS are set on each way back.

   A PROGRAM'S MEMORY, from USER_BASE
     0       the program itself, USER_IMAGE_MAX at most
     64 MB   an app's table of functions, one page (USER_START)
     65 MB   its table of 3D functions, with their code (ring3/glapp.c)
     66 MB   the 3D calls it has written down (ring3/glwire.h)
     128 MB  an app's window: the very pixels the window manager shows
     256 MB  what SYS_ALLOC gives, with an empty page after each piece
     1 GB    the top of its stack

   A pointer from a program is never used as one: include/vmm.h has the
   copying. */
#include "../include/userland.h"
#include "../include/klog.h"
#include "../include/string.h"
#include "../include/vga.h"
#include "../include/pit.h"
#include "../include/task.h"
#include "../include/kpoll.h"

extern int   keyboard_getchar(void);
extern int   keyboard_take_ctrl_c(void);
extern void *kmalloc(size_t size);
extern void  kfree(void *p);
extern int   vfs_read(const char *name, char *buf, uint32_t bufsz);
extern int   vfs_write(const char *name, const char *data, uint32_t size);
extern int   vfs_exists(const char *name);
extern int   vfs_is_dir(const char *name);
extern int   vfs_mkdir(const char *name);
extern uint32_t pmm_low_free_blocks(void);
extern void *pmm_alloc(void);
extern void  pmm_free(void *p);
extern int   haven_name_ok(const char *s, int slashes);   /* the rule for apps' file names */

#define SEG_KDATA   0x10
#define SEG_TSS     0x28
#ifdef __x86_64__
#define SEG_UDATA   (0x18 | 3)
#define SEG_UCODE   (0x20 | 3)
#else
#define SEG_UCODE   (0x18 | 3)
#define SEG_UDATA   (0x20 | 3)
#endif

#define PROCS       8                     /* programs at once: seven apps, and one more */
#define KSTACK      (96u * 1024)          /* what a call may use: as a task has */
#define KCANARY     0x52494E47u
#define USTACK      (256u * 1024)
#define USTACK_MAX  (4u << 20)            /* an app may ask for this       */
#define CANVAS_AT   (USER_BASE + (128u << 20))
#define CANVAS_MAX  (128u * 256)          /* pages: 128 MB                 */
#define HEAP_AT     (USER_BASE + (256u << 20))
#define STACK_TOP   (USER_END - VMM_PAGE_SIZE)
#define HEAP_AREA   (STACK_TOP - USTACK_MAX - VMM_PAGE_SIZE - HEAP_AT)
#define ALLOC_MAX   (16u << 20)           /* one piece                     */
#define HEAP_PAGES  (64u * 256)           /* all of them: 64 MB            */
#define APP_PAGES   (512u * 256)          /* an app, in one piece or more  */
#define APP_LEAVES  (8u * 256)            /* and what it leaves the system */
#define HUNG_MS     3000u
#define PIECES      64
#define FILE_MAX    (4u << 20)
#define USER_DIR    "RING3"               /* the files programs may touch  */

typedef struct uproc {
    int            used;
    uint32_t       owner;                 /* the id of the task it runs in */
    pte_t         *space;
    uintptr_t      ksp;                   /* where user_go() left          */
    uint8_t       *kstack;
    uint32_t       limit, start;          /* ms; 0: no limit               */
    uint32_t       ticks, heap_pages;
    struct { uintptr_t at; uint32_t pages; } piece[PIECES];
    uintptr_t    (*gate)(struct uproc *p, uint32_t nr);        /* an app's; see user_app_t */
    int          (*hung)(struct uproc *p);
    void          *regs;                  /* the call it is in             */
    uint32_t       seen;                  /* ms                            */
    uintptr_t      cv_at;                 /* the pixels lent to it: where, */
    uint32_t       cv_pages;              /* and what is mapped for them   */
    void          *cv_scrap;              /* there when they are gone      */
    user_result_t  res;
} uproc_t;

static uproc_t  g_proc[PROCS];
/* In the kernel's image, not the heap: on 32-bit, ring 3's page tables have
   no more of the kernel than that at the moment an interrupt comes in. */
static uint8_t  g_kstack[PROCS][KSTACK] __attribute__((aligned(16)));
static uproc_t *g_run;                    /* in ring 3 now; NULL in ring 0 */
static int      g_ready;

/* ── the two machines ────────────────────────────────────────────── */
#ifdef __x86_64__

typedef struct {                          /* the frame of kernel/idt.c */
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rbp, rdi, rsi, rdx, rcx, rbx, rax;
    uint64_t int_no, err_code;
    uint64_t rip, cs, rflags, rsp, ss;
} user_regs_t;
#define R_NR(r)  ((r)->rax)
#define R_A0(r)  ((r)->rdi)
#define R_A1(r)  ((r)->rsi)
#define R_A2(r)  ((r)->rdx)
#define R_IP(r)  ((r)->rip)

typedef struct {
    uint32_t reserved0;
    uint64_t sp0, rsp1, rsp2, reserved1, ist[7], reserved2;
    uint16_t reserved3, iopb;
} __attribute__((packed)) tss_t;
extern uint64_t tss64_desc[2];
#define TSS_DESC tss64_desc

/* What fxrstor makes of a program's first look at the FPU: all empty, and
   every exception masked. The kernel gets the same on each way in. */
uint8_t user_fx0[512] __attribute__((aligned(16)));
static void fpu_init(void){ user_fx0[0] = 0x7F; user_fx0[1] = 0x03; user_fx0[24] = 0x80; user_fx0[25] = 0x1F; }
static void fpu_mine(void)
{
    static const uint32_t mx = 0x1F80u;
    __asm__ volatile("fninit; ldmxcsr %0" :: "m"(mx));     /* idt.c's stub saved the program's */
}

/* user_go(ksp, kstack top, entry, user sp, tables): returns by user_leave() */
__asm__(
".text\n"
".globl user_go\n"
"user_go:\n"
"   pushq %rbp\n   pushq %rbx\n   pushq %r12\n"
"   pushq %r13\n   pushq %r14\n   pushq %r15\n"
"   movq  %rsp, (%rdi)\n"
"   movq  %rsi, %rsp\n"
"   pushq $0x1B\n"                 /* SEG_UDATA */
"   pushq %rcx\n"
"   pushq $0x202\n"                /* interrupts on, nothing else */
"   pushq $0x23\n"                 /* SEG_UCODE */
"   pushq %rdx\n"
"   fxrstor user_fx0(%rip)\n"
"   movl  $0x1B, %eax\n"
"   movw  %ax, %ds\n   movw  %ax, %es\n"
"   xorl  %eax, %eax\n"
"   movw  %ax, %fs\n   movw  %ax, %gs\n"
"   movq  %r8, %cr3\n"
"   xorl  %ebx, %ebx\n   xorl  %ecx, %ecx\n   xorl  %edx, %edx\n"
"   xorl  %esi, %esi\n   xorl  %edi, %edi\n   xorl  %ebp, %ebp\n"
"   xorl  %r8d, %r8d\n   xorl  %r9d, %r9d\n   xorl  %r10d, %r10d\n"
"   xorl  %r11d, %r11d\n xorl  %r12d, %r12d\n xorl  %r13d, %r13d\n"
"   xorl  %r14d, %r14d\n xorl  %r15d, %r15d\n"
"   iretq\n"
".globl user_leave\n"
"user_leave:\n"
"   movl  $0x10, %eax\n"
"   movw  %ax, %ds\n   movw  %ax, %es\n   movw  %ax, %fs\n"
"   movw  %ax, %gs\n   movw  %ax, %ss\n"
"   movq  %rdi, %rsp\n"
"   popq  %r15\n   popq  %r14\n   popq  %r13\n"
"   popq  %r12\n   popq  %rbx\n   popq  %rbp\n"
"   ret\n"
);

#else

typedef struct {
    uint32_t ds;
    uint32_t edi, esi, ebp, esp_dummy, ebx, edx, ecx, eax;
    uint32_t int_no, err_code;
    uint32_t eip, cs, eflags, useresp, ss;
} user_regs_t;
#define R_NR(r)  ((r)->eax)
#define R_A0(r)  ((r)->ebx)
#define R_A1(r)  ((r)->ecx)
#define R_A2(r)  ((r)->edx)
#define R_IP(r)  ((r)->eip)

typedef struct {
    uint32_t prev, sp0, ss0, esp1, ss1, esp2, ss2, cr3, eip, eflags;
    uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi;
    uint32_t es, cs, ss, ds, fs, gs, ldt;
    uint16_t trap, iopb;
} __attribute__((packed)) tss_t;
extern uint64_t tss32_desc[1];
#define TSS_DESC tss32_desc

static void fpu_init(void){ }

/* The program's stack is loaded by the iret, because it goes to ring 3.
   The way back is NOT an iret: one that stays in ring 0 leaves esp alone. */
__asm__(
".text\n"
".globl user_go\n"
"user_go:\n"
"   movl  4(%esp), %eax\n"         /* ksp        */
"   movl  8(%esp), %ecx\n"         /* kstack top */
"   movl  12(%esp), %edx\n"        /* entry      */
"   pushl %ebp\n   pushl %ebx\n   pushl %esi\n   pushl %edi\n"
"   movl  32(%esp), %esi\n"        /* user sp    */
"   movl  36(%esp), %edi\n"        /* tables     */
"   movl  %esp, (%eax)\n"
"   movl  %ecx, %esp\n"
"   pushl $0x23\n"                 /* SEG_UDATA  */
"   pushl %esi\n"
"   pushl $0x202\n"                /* interrupts on, nothing else */
"   pushl $0x1B\n"                 /* SEG_UCODE  */
"   pushl %edx\n"
"   fninit\n"
"   movl  $0x23, %eax\n"
"   movw  %ax, %ds\n   movw  %ax, %es\n   movw  %ax, %fs\n   movw  %ax, %gs\n"
"   movl  %edi, %cr3\n"
"   xorl  %eax, %eax\n   xorl  %ebx, %ebx\n   xorl  %ecx, %ecx\n   xorl  %edx, %edx\n"
"   xorl  %esi, %esi\n   xorl  %edi, %edi\n   xorl  %ebp, %ebp\n"
"   iret\n"
".globl user_leave\n"
"user_leave:\n"
"   movl  4(%esp), %esp\n"
"   popl  %edi\n   popl  %esi\n   popl  %ebx\n   popl  %ebp\n"
"   ret\n"
);
#endif

extern void user_go(uintptr_t *ksp, uintptr_t kstack_top, uintptr_t entry, uintptr_t sp, uintptr_t tables);
extern void user_leave(uintptr_t ksp) __attribute__((noreturn));

static tss_t g_tss __attribute__((aligned(16)));

static void tss_init(void)
{
    uintptr_t base = (uintptr_t)&g_tss;
    uint32_t  limit = sizeof g_tss - 1u;
    memset(&g_tss, 0, sizeof g_tss);
    g_tss.iopb = sizeof g_tss;            /* no port is open to ring 3 */
#ifndef __x86_64__
    g_tss.ss0 = SEG_KDATA;
#endif
    TSS_DESC[0] = (uint64_t)(limit & 0xFFFFu) | ((uint64_t)(base & 0xFFFFFFu) << 16) |
                  (0x89ull << 40) | ((uint64_t)((base >> 24) & 0xFFu) << 56);
#ifdef __x86_64__
    TSS_DESC[1] = base >> 32;
#endif
    __asm__ volatile("ltr %w0" :: "r"(SEG_TSS) : "memory");
}

/* ── in and out of ring 3, for kernel/idt.c ──────────────────────── */

struct uproc *user_from_ring3(void)
{
    uproc_t *p = g_run;
    vmm_switch_address_space(NULL);
    g_run = NULL;
#ifdef __x86_64__
    fpu_mine();
#endif
    return p;
}

/* The next entry from ring 3 is this program's. Interrupts off from here. */
static void arm(uproc_t *p)
{
    __asm__ volatile("cli");
    g_tss.sp0 = (uintptr_t)p->kstack + KSTACK;
    g_run = p;
}

/* On p's kernel stack, always: another one may lie where, on 32-bit, the
   program's own memory is once its tables are loaded. */
void user_back_to_ring3(struct uproc *p)
{
    arm(p);
    vmm_switch_address_space(p->space);
}

/* The program is over. Runs on its kernel stack, which is not used again. */
static void __attribute__((noreturn)) finish(uproc_t *p, int how)
{
    p->res.how = how;
    user_leave(p->ksp);
}

void user_fault(struct uproc *p, uint32_t exc, uintptr_t ip)
{
    uintptr_t at = 0;
    if(exc == 14) __asm__ volatile("mov %%cr2, %0" : "=r"(at));
    p->res.exc = exc; p->res.ip = ip; p->res.addr = at;
    finish(p, UR_FAULT);
}

/* The kernel saves the FPU of a program around work of its own that may use
   it. On 64-bit the stub in idt.c has done that already. */
#ifdef __x86_64__
#define FPU_SAVE()
#define FPU_BACK()
#else
#define FPU_SAVE() uint8_t fpu_[108]; __asm__ volatile("fnsave %0" : "=m"(fpu_))
#define FPU_BACK() __asm__ volatile("frstor %0" :: "m"(fpu_))
#endif

static void time_check(uproc_t *p)
{
    if(p->limit && boot_ms() - p->start >= p->limit) finish(p, UR_TIMEOUT);
}

/* The timer went off in ring 3: a program that never calls the kernel. So
   nothing of the kernel is half done, and this is as good a place as the
   keyboard's wait to let the rest of the system have its turn, a hundred
   times a second. */
void user_tick(struct uproc *p)
{
    if(++p->ticks % 10u) return;
    FPU_SAVE();
    __asm__ volatile("sti");
    kpoll_sleep_ms(0);
    task_yield();
    time_check(p);
    if(p->gate) user_check(p);            /* Ctrl+C is Copy there */
    else if(task_is_front() && keyboard_take_ctrl_c()) finish(p, UR_STOPPED);
    __asm__ volatile("cli");
    FPU_BACK();
}

/* ── the calls ───────────────────────────────────────────────────── */

#define NO ((uintptr_t)-1)

static uintptr_t sys_write(uproc_t *p, uintptr_t at, uintptr_t n)
{
    char b[256];
    if(n > 4096u) n = 4096u;
    if(!vmm_user_ok(p->space, at, n, 0)) return NO;
    for(uintptr_t done = 0; done < n; ){
        uintptr_t part = n - done > sizeof b ? sizeof b : n - done;
        vmm_copy_in(p->space, b, at + done, part);
        for(uintptr_t i = 0; i < part; i++) vga_putchar(b[i]);
        done += part;
    }
    return n;
}

static uintptr_t sys_sleep(uproc_t *p, uint32_t ms)
{
    if(ms > 60000u) ms = 60000u;
    uint32_t t0 = boot_ms(), gone;
    while((gone = boot_ms() - t0) < ms){
        time_check(p);
        if(task_is_front() && keyboard_take_ctrl_c()) finish(p, UR_STOPPED);
        kpoll_sleep_ms(ms - gone > 50u ? 50u : ms - gone);
    }
    return 0;
}

static uintptr_t sys_alloc(uproc_t *p, uintptr_t bytes)
{
    uint32_t most = p->gate ? APP_PAGES : HEAP_PAGES;
    if(!bytes || bytes > (p->gate ? (uintptr_t)APP_PAGES * VMM_PAGE_SIZE : ALLOC_MAX)) return 0;
    uint32_t pages = (uint32_t)((bytes + VMM_PAGE_SIZE - 1u) / VMM_PAGE_SIZE);
    if(p->gate && pmm_low_free_blocks() < pages + APP_LEAVES) return 0;
    int slot = -1;
    for(int i = 0; i < PIECES; i++) if(!p->piece[i].pages){ slot = i; break; }
    if(slot < 0 || p->heap_pages + pages > most) return 0;
    /* the lowest place where it fits with an empty page behind it */
    uintptr_t at = HEAP_AT;
    for(int i = 0; i < PIECES; i++){
        uintptr_t a = p->piece[i].at, e = a + ((uintptr_t)p->piece[i].pages + 1u) * VMM_PAGE_SIZE;
        if(p->piece[i].pages && at < e && a < at + ((uintptr_t)pages + 1u) * VMM_PAGE_SIZE){ at = e; i = -1; }
    }
    if(at - HEAP_AT > HEAP_AREA - ((uintptr_t)pages + 1u) * VMM_PAGE_SIZE) return 0;
    if(vmm_user_alloc(p->space, at, pages, VMM_WRITE | VMM_NX) != 0) return 0;
    p->piece[slot].at = at; p->piece[slot].pages = pages;
    p->heap_pages += pages;
    return at;
}

static uintptr_t sys_free(uproc_t *p, uintptr_t at)
{
    for(int i = 0; i < PIECES; i++)
        if(p->piece[i].pages && p->piece[i].at == at){
            vmm_user_free(p->space, at, p->piece[i].pages);
            p->heap_pages -= p->piece[i].pages;
            p->piece[i].pages = 0;
            return 0;
        }
    return NO;
}

/* A program names files, not places: they are all in one folder. */
static int file_path(uproc_t *p, uintptr_t name, char *path)
{
    char s[41];
    if(vmm_copy_str(p->space, s, name, sizeof s) <= 0 || !haven_name_ok(s, 0)) return 0;
    strcpy(path, USER_DIR "/"); strcat(path, s);
    return 1;
}

static uintptr_t sys_read_file(uproc_t *p, uintptr_t name, uintptr_t buf, uintptr_t n)
{
    char path[64];
    if(n > FILE_MAX) n = FILE_MAX;
    if(!n || !file_path(p, name, path) || !vmm_user_ok(p->space, buf, n, 1)) return NO;
    if(!vfs_exists(path) || vfs_is_dir(path)) return NO;
    char *k = (char *)kmalloc(n + 1u);
    if(!k) return NO;
    int got = vfs_read(path, k, (uint32_t)n + 1u);          /* vfs_read() ends it with a 0 */
    if(got > (int)n) got = (int)n;
    if(got > 0 && vmm_copy_out(p->space, buf, k, (uintptr_t)got) != 0) got = -1;
    kfree(k);
    return got < 0 ? NO : (uintptr_t)got;
}

static uintptr_t sys_write_file(uproc_t *p, uintptr_t name, uintptr_t data, uintptr_t n)
{
    char path[64];
    if(n > FILE_MAX || !file_path(p, name, path) || !vmm_user_ok(p->space, data, n, 0)) return NO;
    char *k = (char *)kmalloc(n + 1u);
    if(!k) return NO;
    int r = vmm_copy_in(p->space, k, data, n);
    k[n] = 0;
    if(r == 0){
        if(!vfs_is_dir(USER_DIR)) vfs_mkdir(USER_DIR);
        r = vfs_write(path, k, (uint32_t)n);
    }
    kfree(k);
    return r < 0 ? NO : (uintptr_t)r;
}

static uintptr_t call(uproc_t *p, uintptr_t nr, uintptr_t a0, uintptr_t a1, uintptr_t a2)
{
    char path[64];
    int c;
    switch(nr){
    case SYS_PING:      return 0x4841564Eu;                 /* "HAVN" */
    case SYS_EXIT:      p->res.code = (int)a0; finish(p, UR_EXIT);
    case SYS_LOG:       klog(KLOG_INFO, "ring 3: a program logs 0x%x", (uint32_t)a0); return 0;
    case SYS_WRITE:     return sys_write(p, a0, a1);
    case SYS_PUTCHAR:   vga_putchar((char)a0); return 0;
    case SYS_CLEAR:     vga_clear(); return 0;
    case SYS_GETCHAR:
        c = keyboard_getchar();
        if(c == 3) finish(p, UR_STOPPED);                   /* Ctrl+C */
        return (uintptr_t)(intptr_t)c;
    case SYS_GET_TICKS: return get_ticks();
    case SYS_BOOT_MS:   return boot_ms();
    case SYS_SLEEP_MS:  return sys_sleep(p, (uint32_t)a0);
    case SYS_ALLOC:     return sys_alloc(p, a0);
    case SYS_FREE:      return sys_free(p, a0);
    case SYS_FS_READ:   return sys_read_file(p, a0, a1, a2);
    case SYS_FS_WRITE:  return sys_write_file(p, a0, a1, a2);
    case SYS_FS_EXISTS: return file_path(p, a0, path) ? (uintptr_t)(vfs_exists(path) != 0) : NO;
    }
    return NO;
}

void user_syscall(struct uproc *p, void *regs)
{
    user_regs_t *r = (user_regs_t *)regs;
    FPU_SAVE();
    __asm__ volatile("sti");
    time_check(p);
    if(!p->gate) R_NR(r) = call(p, R_NR(r), R_A0(r), R_A1(r), R_A2(r));
    else {
        uint32_t t = boot_ms(), nr = (uint32_t)R_NR(r) - SYS_APP;
        p->regs = r;
        R_NR(r) = p->gate(p, nr);
        p->seen += boot_ms() - t;         /* the time the kernel took is not the app's */
    }
    __asm__ volatile("cli");
    FPU_BACK();
}

/* ── what an app's gate uses ─────────────────────────────────────── */

uintptr_t user_arg(struct uproc *p, int i)
{
    user_regs_t *r = (user_regs_t *)p->regs;
    uintptr_t v = 0, at;
#ifdef __x86_64__
    switch(i){
    case 0: return r->rdi;
    case 1: return r->rsi;
    case 2: return r->rdx;
    case 3: return r->rcx;
    case 4: return r->r8;
    case 5: return r->r9;
    }
    at = r->rsp + 8u * (uintptr_t)(i - 5);        /* past the return address */
#else
    at = r->useresp + 4u * (uintptr_t)(i + 1);
#endif
    if(vmm_copy_in(p->space, &v, at, sizeof v) != 0) user_bad(p, at);
    return v;
}
pte_t *user_space(struct uproc *p){ return p->space; }
void user_bad(struct uproc *p, uintptr_t at)
{
    p->res.exc = 14; p->res.ip = R_IP((user_regs_t *)p->regs); p->res.addr = at;
    finish(p, UR_FAULT);
}
void user_end(struct uproc *p, int code){ p->res.code = code; finish(p, UR_EXIT); }
void user_stop(struct uproc *p){ finish(p, UR_STOPPED); }
void user_seen(struct uproc *p){ p->seen = boot_ms(); }
int user_put(struct uproc *p, uintptr_t at, const void *data, uint32_t n)
{
    if(vmm_user_alloc(p->space, at, (n + VMM_PAGE_SIZE - 1u) / VMM_PAGE_SIZE, data ? 0 : VMM_WRITE | VMM_NX) != 0) return -1;
    return data ? vmm_poke(p->space, at, data, n) : 0;
}
void user_check(struct uproc *p)
{
    if(p->hung && (int32_t)(boot_ms() - p->seen) > (int32_t)HUNG_MS && p->hung(p)) finish(p, UR_STOPPED);
}
uintptr_t user_mem_alloc(struct uproc *p, uintptr_t bytes){ return sys_alloc(p, bytes); }
void user_mem_free(struct uproc *p, uintptr_t at){ if(at) sys_free(p, at); }

uintptr_t user_canvas(struct uproc *p, uint32_t *px, uint32_t bytes)
{
    uintptr_t at = (uintptr_t)px & ~(uintptr_t)(VMM_PAGE_SIZE - 1u), off = (uintptr_t)px - at;
    uint32_t  pages = (uint32_t)((off + bytes + VMM_PAGE_SIZE - 1u) / VMM_PAGE_SIZE);
    if(!bytes || pages > CANVAS_MAX) return 0;
    if(p->cv_at == at && p->cv_pages == pages) return CANVAS_AT + off;
    if(!p->cv_scrap && !(p->cv_scrap = pmm_alloc())) return 0;
    /* what an earlier owner left behind the last pixel */
    if((off + bytes) % VMM_PAGE_SIZE) memset((uint8_t *)px + bytes, 0, VMM_PAGE_SIZE - (off + bytes) % VMM_PAGE_SIZE);
    p->cv_at = at;
    for(uint32_t i = 0; i < pages || i < p->cv_pages; i++){
        uintptr_t v = CANVAS_AT + (uintptr_t)i * VMM_PAGE_SIZE;
        if(i >= pages) vmm_unmap_page(p->space, v);
        else if(vmm_map_page(p->space, v, at + (uintptr_t)i * VMM_PAGE_SIZE, VMM_USER | VMM_WRITE | VMM_NX | VMM_KEEP) != 0){
            if(p->cv_pages < i) p->cv_pages = i;
            user_unshare((void *)at, pages);
            return 0;
        }
    }
    p->cv_pages = pages;
    return CANVAS_AT + off;
}

void user_unshare(const void *px, uint32_t pages)
{
    uintptr_t a = (uintptr_t)px, e = a + (uintptr_t)pages * VMM_PAGE_SIZE;
    for(int k = 0; k < PROCS; k++){
        uproc_t *p = &g_proc[k];
        if(!p->used || !p->cv_at || p->cv_at >= e || p->cv_at + (uintptr_t)p->cv_pages * VMM_PAGE_SIZE <= a) continue;
        memset(p->cv_scrap, 0, VMM_PAGE_SIZE);
        for(uint32_t i = 0; i < p->cv_pages; i++)
            vmm_map_page(p->space, CANVAS_AT + (uintptr_t)i * VMM_PAGE_SIZE, (uintptr_t)p->cv_scrap, VMM_USER | VMM_WRITE | VMM_NX | VMM_KEEP);
        p->cv_at = 0;
    }
}

/* ── running one ─────────────────────────────────────────────────── */

static void release(uproc_t *p)
{
    if(*(uint32_t *)p->kstack != KCANARY)
        klog(KLOG_ERR, "ring 3: a call overran its %d KB kernel stack -- memory below it may be damaged", (int)(KSTACK / 1024u));
    vmm_destroy_address_space(p->space);
    if(p->cv_scrap) pmm_free(p->cv_scrap);
    p->cv_scrap = NULL; p->cv_at = 0;
    p->space = NULL;
    p->used = 0;
}

static uproc_t *new_proc(void)
{
    uint32_t me = task_id(task_current());
    uproc_t *p = NULL;
    for(int i = 0; i < PROCS; i++){
        uproc_t *q = &g_proc[i];
        /* Its task was ended from outside, or came back here because the
           kernel's own part of a call crashed: nobody waits for it. */
        if(q->used && (q->owner == me || task_find_id(q->owner) < 0)) release(q);
        if(!q->used && !p) p = q;
    }
    if(!p) return NULL;
    memset(p, 0, sizeof *p);
    p->kstack = g_kstack[p - g_proc];
    *(uint32_t *)p->kstack = KCANARY;
    p->owner = me;
    p->used = 1;
    return p;
}

/* An app's memory, as appload_at() made it, becomes the program's: each page
   with the rights of the parts that lie in it. */
static int give_image(pte_t *space, appimg_t *g)
{
    uint8_t *mem = (uint8_t *)g->mem;
    for(uint32_t i = 0; i < g->pages; i++){
        pte_t f = VMM_USER | VMM_NX;
        for(int k = 0; k < g->nseg; k++){
            if(!g->seg[k].bytes || g->seg[k].at / VMM_PAGE_SIZE > i || (g->seg[k].at + g->seg[k].bytes - 1u) / VMM_PAGE_SIZE < i) continue;
            if(g->seg[k].write) f |= VMM_WRITE;
            if(g->seg[k].run)   f &= ~VMM_NX;
        }
        if(vmm_map_page(space, USER_BASE + (uintptr_t)i * VMM_PAGE_SIZE, (uintptr_t)mem + (uintptr_t)i * VMM_PAGE_SIZE, f) != 0){
            for(; i < g->pages; i++) pmm_free(mem + (uintptr_t)i * VMM_PAGE_SIZE);
            g->mem = NULL;
            return UR_NO_MEMORY;
        }
    }
    g->mem = NULL;                        /* freed with the space from here on */
    return 0;
}

static void run(const uint8_t *img, uint32_t n, int bare, uint32_t limit, const user_app_t *app, user_result_t *out)
{
    uintptr_t entry = USER_BASE;
    uint32_t  stack = USTACK;
    memset(out, 0, sizeof *out);
    if(!vmm_ready() || !g_ready){ out->how = UR_NO_PAGING; return; }
    uproc_t *p = new_proc();
    if(!p){ out->how = UR_BUSY; return; }

    int bad = UR_NO_MEMORY;
    p->space = vmm_create_address_space();
    if(p->space){
        if(app){
            stack = (app->stack + VMM_PAGE_SIZE - 1u) & ~(VMM_PAGE_SIZE - 1u);
            if(stack > USTACK_MAX) stack = USTACK_MAX;
            p->gate = app->gate; p->hung = app->hung; p->seen = boot_ms();
            entry = USER_START + app->entry;
            bad = give_image(p->space, app->img);
            if(!bad && (vmm_user_alloc(p->space, USER_START, 1, 0) != 0 || vmm_poke(p->space, USER_START, app->start, app->start_bytes) != 0)) bad = UR_NO_MEMORY;
        }
        else if(bare) bad = vmm_user_alloc(p->space, entry, n / VMM_PAGE_SIZE + 1u, 0) || vmm_poke(p->space, entry, img, n) ? UR_NO_MEMORY : 0;
        else     bad = userelf_load(p->space, img, n, &entry);
        if(!bad && vmm_user_alloc(p->space, STACK_TOP - stack, stack / VMM_PAGE_SIZE, VMM_WRITE | VMM_NX) != 0) bad = UR_NO_MEMORY;
    }
    if(bad){ p->res.how = bad; }
    else {
        p->limit = limit; p->start = boot_ms();
        arm(p);                                   /* user_go() loads the tables, last */
        /* the stack as it is just after a call, which C counts on */
        user_go(&p->ksp, (uintptr_t)p->kstack + KSTACK, entry, STACK_TOP - 5u * sizeof(uintptr_t), (uintptr_t)p->space);
        __asm__ volatile("sti");
    }
    *out = p->res;
    release(p);
}

void userland_run(const uint8_t *elf, uint32_t n, uint32_t limit_ms, user_result_t *out){ run(elf, n, 0, limit_ms, NULL, out); }
void userland_run_code(const void *code, uint32_t n, uint32_t limit_ms, user_result_t *out){ run((const uint8_t *)code, n, 1, limit_ms, NULL, out); }
void userland_run_app(const user_app_t *a, user_result_t *out){ run(NULL, 0, 0, 0, a, out); }
int  userland_ready(void){ return vmm_ready() && g_ready; }

const char *userland_strerror(int how)
{
    switch(how){
    case UR_EXIT:       return "ended";
    case UR_FAULT:      return "stopped by the CPU";
    case UR_STOPPED:    return "stopped with Ctrl+C";
    case UR_TIMEOUT:    return "took too long";
    case UR_NO_PAGING:  return "this PC runs without page tables, which ring 3 needs";
    case UR_BUSY:       return "too many ring 3 programs are running";
    case UR_NO_MEMORY:  return "not enough memory";
    case UR_NOT_ELF:    return "not a ring 3 program (docs/RING3.md says how to make one)";
    case UR_WRONG_ARCH: return sizeof(void *) == 8 ? "made for 32-bit HavenDOS" : "made for 64-bit HavenDOS";
    case UR_DAMAGED:    return "the file is damaged, or not linked for ring 3";
    }
    return "unknown";
}

void userland_init(void)
{
    extern const uint8_t ut_ping[], ut_ping_end[];
    user_result_t r;
    fpu_init();
    tss_init();
    if(!vmm_ready()){ klog(KLOG_INFO, "ring 3: off (no page tables)"); return; }
    g_ready = 1;
    userland_run_code(ut_ping, (uint32_t)(ut_ping_end - ut_ping), 2000, &r);
    if(r.how == UR_EXIT && r.code == 0x4841564E){ klog(KLOG_OK, "ring 3: ready"); return; }
    g_ready = 0;
    klog(KLOG_WARN, "ring 3: off, its test program %s (exception %d, code 0x%x)", userland_strerror(r.how), (int)r.exc, (uint32_t)r.code);
}

#ifndef USERLAND_H
#define USERLAND_H

/* kernel/userland.c -- programs in ring 3. docs/RING3.md is the guide.

   A program is an ELF file linked for USER_BASE (include/vmm.h). It runs in
   its own address space, can reach nothing else, and asks the kernel for
   everything through int 0x80:

              number  arguments        answer
     32-bit   eax     ebx, ecx, edx    eax
     64-bit   rax     rdi, rsi, rdx    rax     all other registers are kept

   -1 is "no": a bad number, a bad address, a file that is not there. */

#include "types.h"
#include "vmm.h"
#include "apploader.h"

#define SYS_PING      0     /* () -> 0x4841564E, "HAVN"                     */
#define SYS_EXIT      1     /* (code)                                       */
#define SYS_LOG       2     /* (number): a line in dmesg                    */
#define SYS_WRITE     3     /* (text, bytes) -> bytes                       */
#define SYS_PUTCHAR   4     /* (character)                                  */
#define SYS_CLEAR     5     /* ()                                           */
#define SYS_GETCHAR   6     /* () -> a key, or -1 when none waits           */
#define SYS_GET_TICKS 7     /* () -> 10 ms units since the start            */
#define SYS_BOOT_MS   8     /* () -> ms since the start                     */
#define SYS_SLEEP_MS  9     /* (ms), 60000 at most                          */
#define SYS_ALLOC     10    /* (bytes) -> address, or 0                     */
#define SYS_FREE      11    /* (address from SYS_ALLOC) -> 0                */
#define SYS_FS_READ   12    /* (name, buffer, bytes) -> bytes read          */
#define SYS_FS_WRITE  13    /* (name, data, bytes) -> 0 or more             */
#define SYS_FS_EXISTS 14    /* (name) -> 1 or 0                             */

/* What became of a program. */
enum {
    UR_EXIT = 0,            /* it ended by itself: `code`                   */
    UR_FAULT,               /* the CPU stopped it: `exc`, `ip`, `addr`      */
    UR_STOPPED,             /* Ctrl+C                                       */
    UR_TIMEOUT,             /* the limit userland_run() was given           */
    UR_NOT_RUN = 16,        /* it never started, from here on:              */
    UR_NO_PAGING, UR_BUSY, UR_NO_MEMORY, UR_NOT_ELF, UR_WRONG_ARCH, UR_DAMAGED
};
typedef struct {
    int       how;
    int       code;
    uint32_t  exc;
    uintptr_t ip, addr;
} user_result_t;

/* The TSS, and one tiny program to see that it all works. */
void userland_init(void);

/* Run a program and wait for its end. limit_ms 0: no limit. */
void userland_run(const uint8_t *elf, uint32_t n, uint32_t limit_ms, user_result_t *out);
/* The same for bare code, copied to USER_BASE (the self-test). */
void userland_run_code(const void *code, uint32_t n, uint32_t limit_ms, user_result_t *out);
const char *userland_strerror(int how);

/* ── apps (shell/nativeapp.c) ────────────────────────────────────────
   An app of the App Library in ring 3. It has no numbered calls of its own:
   what it calls is a table of functions, as in ring 0, that lies in its
   memory (`start`), and each of those is an int 0x80 with SYS_APP + the
   place in the table. The kernel's side of that is `gate`. */
#define SYS_APP       0x100
#define USER_START    (USER_BASE + (64u << 20))   /* one page: read and run only */
/* 3D for apps (ring3/glwire.h) lies 1 and 2 MB further. */
struct uproc;
typedef struct {
    appimg_t   *img;                      /* appload_at(.., USER_BASE, ..): its memory becomes the program's */
    const void *start;                    /* at most a page of code and data for USER_START */
    uint32_t    start_bytes, entry;       /* where in it to begin */
    uint32_t    stack;                    /* bytes */
    uintptr_t (*gate)(struct uproc *p, uint32_t nr);
    /* It has not said user_seen() for three seconds. 1: end it. */
    int       (*hung)(struct uproc *p);
} user_app_t;
int  userland_ready(void);
void userland_run_app(const user_app_t *a, user_result_t *out);

/* For the gate. user_arg(): the call's i-th argument, by the C convention.
   user_bad() is for an address the program may not use: it ends there, as
   it would have if it had used the address itself. */
uintptr_t user_arg(struct uproc *p, int i);
pte_t    *user_space(struct uproc *p);
void      user_bad(struct uproc *p, uintptr_t at) __attribute__((noreturn));
void      user_end(struct uproc *p, int code) __attribute__((noreturn));
void      user_check(struct uproc *p);    /* in a long wait: ends it if it is hung and closed */
void      user_stop(struct uproc *p) __attribute__((noreturn));   /* as if it was closed while it hung */
void      user_seen(struct uproc *p);
/* n bytes for it at a fixed place: with data, to read and run; without, empty
   and to write. 0: there. */
int       user_put(struct uproc *p, uintptr_t at, const void *data, uint32_t n);
uintptr_t user_mem_alloc(struct uproc *p, uintptr_t bytes);
void      user_mem_free(struct uproc *p, uintptr_t at);
/* Pixels of the kernel's that the program may draw in: their address for
   the program, the same until other pixels are lent; 0 without memory. */
uintptr_t user_canvas(struct uproc *p, uint32_t *px, uint32_t bytes);
/* Whoever frees such pixels says so first (drivers/wm_core.inc). A program
   that still draws there then draws in a page nobody looks at. */
void      user_unshare(const void *px, uint32_t pages);

/* kernel/usertest.c: `ring3 test`. How many failed; -1 without ring 3. */
int  userland_selftest(void);

/* kernel/idt.c only. from_ring3() loads the kernel's tables and says which
   program was running; back_to_ring3() is the way back. In between,
   interrupts may be on. */
struct uproc *user_from_ring3(void);
void user_back_to_ring3(struct uproc *p);
void user_syscall(struct uproc *p, void *regs);
void user_fault(struct uproc *p, uint32_t exc, uintptr_t ip) __attribute__((noreturn));
void user_tick(struct uproc *p);

/* kernel/userelf.c: put an ELF file in a space. 0, or a UR_ code. The parts
   of it lie in the first USER_IMAGE_MAX bytes of the window. */
#define USER_IMAGE_MAX (64u << 20)
int  userelf_load(pte_t *space, const uint8_t *file, uint32_t n, uintptr_t *entry);

#endif

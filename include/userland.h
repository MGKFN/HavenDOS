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

/* kernel/usertest.c: `ring3 test`. How many failed; -1 without ring 3. */
int  userland_selftest(void);

/* kernel/idt.c only. from_ring3() loads the kernel's tables and says which
   program was running; back_to_ring3() is the way back. In between,
   interrupts may be on. */
struct uproc;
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

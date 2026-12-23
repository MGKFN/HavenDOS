#ifndef USERLAND_H
#define USERLAND_H

#include "types.h"

/* Ring-3 syscall numbers (int 0x80, %rax = nr, %rdi/%rsi/%rdx = args) */
#define SYS_PING      0
#define SYS_EXIT      1
#define SYS_LOG       2
#define SYS_WRITE     3
#define SYS_PUTCHAR   4
#define SYS_CLEAR     5
#define SYS_GETCHAR   6
#define SYS_GET_TICKS 7
#define SYS_BOOT_MS   8
#define SYS_SLEEP_MS  9
#define SYS_ALLOC     10
#define SYS_FREE      11
#define SYS_FS_READ   12
#define SYS_FS_WRITE  13
#define SYS_FS_EXISTS 14

/* Initialize ring-3 userland support (64-bit TSS, user pages, int 0x80 probe). */
void userland_init(void);

/* Dispatch int 0x80 from isr_handler(). */
void userland_syscall(void *regs);

#endif

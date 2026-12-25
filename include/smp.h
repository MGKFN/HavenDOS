/* smp.h -- the other processor cores, for plain calculation (kernel/smp.c). */
#ifndef SMP_H
#define SMP_H
#include "types.h"

/* Call fn(arg, 0) .. fn(arg, n - 1), each once, on every core there is, in
   any order, and return when all are done. With one core, or from inside
   another smp_run(), it is an ordinary loop.

   What fn may do: calculate, and read and write memory that no other call
   writes. What it must NOT do: anything of the kernel's. No kmalloc, klog,
   sleep, file, device, console, and no static variable shared with another
   call. It runs in the kernel's own address space: memory of a program in
   ring 3 is not there, copy it first. The kernel has no locks: it was
   written for one core, and still runs on one.

   Handing out costs a few microseconds: worth it from about 50 up. */
void smp_run(void (*fn)(void *arg, int i), void *arg, int n);
int  smp_cores(void);              /* that work: 1 without the others */

void smp_init(void);               /* start them; once, late in the boot */
void smp_note_region(uint64_t base, uint64_t len, uint32_t type);   /* the loader's memory map */
void smp_idle(void);               /* from the idle loop: let them sleep deeper */
void smp_abandon(void);            /* fn faulted on the main core and will not return */
void smp_describe(void (*line)(const char *s));
extern int g_no_smp;               /* `nosmp` on the boot line */
#endif

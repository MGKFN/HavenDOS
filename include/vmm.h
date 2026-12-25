#ifndef VMM_H
#define VMM_H

/* kernel/vmm.c -- page tables: the kernel's own, and one set per ring 3
   program.

   The kernel stays where it always was: physical == virtual for the low
   4 GB, and none of it open to ring 3. A program gets a window of its own,
   USER_BASE to USER_END, in 4 KB pages that only its address space has.

     64-bit  USER_BASE is 512 GB, the second PML4 entry. The first one, the
             kernel, is shared by every space and never gets the user bit.
     32-bit  USER_BASE is 1 GB. The kernel uses those addresses itself (RAM,
             on a PC with more than 1 GB), so its own tables are loaded
             whenever it runs: kernel/userland.c switches on every entry
             from ring 3, and does the same on 64-bit.

   A 32-bit PC without PSE paging (a text-mode screen, `nohighfb`) has no
   page tables, and so no ring 3: vmm_ready() says which. */

#include "types.h"

#define VMM_PAGE_SIZE 4096u

#ifdef __x86_64__
typedef uint64_t pte_t;
#define USER_BASE   0x0000008000000000ull
#define VMM_NX      (1ull << 63)          /* dropped where the CPU has none */
#else
typedef uint32_t pte_t;
#define USER_BASE   0x40000000u
#define VMM_NX      0u                    /* 32-bit tables have no such bit */
#endif
#define USER_SIZE   0x40000000u           /* 1 GB */
#define USER_END    (USER_BASE + USER_SIZE)

#define VMM_PRESENT ((pte_t)1 << 0)
#define VMM_WRITE   ((pte_t)1 << 1)
#define VMM_USER    ((pte_t)1 << 2)
#define VMM_PWT     ((pte_t)1 << 3)
#define VMM_PCD     ((pte_t)1 << 4)
#define VMM_PS      ((pte_t)1 << 7)
#define VMM_KEEP    ((pte_t)1 << 9)       /* the CPU ignores it: a page that is only lent to the
                                             program (its window's pixels), never freed with it */

void vmm_init(void);
int  vmm_ready(void);

/* The kernel's own root table (NULL when paging is off). */
pte_t *vmm_kernel_space(void);

/* A new space with the kernel in it and an empty user window; and its end,
   which frees its tables and every page in the window. */
pte_t *vmm_create_address_space(void);
void   vmm_destroy_address_space(pte_t *space);

/* Load a space's tables. NULL: the kernel's. */
void vmm_switch_address_space(pte_t *space);

/* Map, unmap and look up one 4 KB page. 0, or -1.
   VMM_USER is only taken inside the user window of a space that is not the
   kernel's; and nothing else is taken there. space == NULL is the kernel:
   64-bit only, and not the first 2 MB, which belong to the null pointer
   guard (kernel/highfb.c). */
int      vmm_map_page(pte_t *space, uintptr_t virt, uintptr_t phys, pte_t flags);
int      vmm_map_range(pte_t *space, uintptr_t virt, uintptr_t phys, uintptr_t size, pte_t flags);
int      vmm_unmap_page(pte_t *space, uintptr_t virt);
int      vmm_virt_to_phys(pte_t *space, uintptr_t virt, uintptr_t *phys);

/* Fresh zeroed pages in a program's window, and giving them back.
   flags: VMM_WRITE and VMM_NX. A page that is already there only gains
   rights (two parts of a program can share one). */
int  vmm_user_alloc(pte_t *space, uintptr_t virt, uint32_t pages, pte_t flags);
void vmm_user_free(pte_t *space, uintptr_t virt, uint32_t pages);

/* The ONLY way the kernel touches a program's memory. Every page is looked
   up in the program's own tables first, so an address it made up -- the
   kernel's, or nothing's -- gives -1 and not a fault or a leak.
   user_ok(): is [virt, virt+n) all there, and writable if asked? */
int vmm_user_ok(pte_t *space, uintptr_t virt, uintptr_t n, int write);
int vmm_copy_in(pte_t *space, void *dst, uintptr_t virt, uintptr_t n);
int vmm_copy_out(pte_t *space, uintptr_t virt, const void *src, uintptr_t n);
/* For the loader, which fills pages the program itself may not write. */
int vmm_poke(pte_t *space, uintptr_t virt, const void *src, uintptr_t n);
/* A string of at most cap-1 characters. Its length, or -1. */
int vmm_copy_str(pte_t *space, char *dst, uintptr_t virt, int cap);

#endif

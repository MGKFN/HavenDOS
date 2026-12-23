#ifndef VMM_H
#define VMM_H

#include "types.h"

#define VMM_PAGE_SIZE 4096ull

#define VMM_PRESENT   (1ull << 0)
#define VMM_WRITE     (1ull << 1)
#define VMM_USER      (1ull << 2)
#define VMM_PWT       (1ull << 3)
#define VMM_PCD       (1ull << 4)
#define VMM_PS        (1ull << 7)
#define VMM_NX        (1ull << 63)

/* Initialize the Virtual Memory Manager on top of the active paging tables. */
void vmm_init(void);

/* Return the kernel's root PML4 table (NULL on 32-bit builds). */
uint64_t *vmm_kernel_pml4(void);

/* Allocate a new PML4 address space sharing the kernel's low-4GB mapping. */
uint64_t *vmm_create_address_space(void);

/* Switch CR3 to the given PML4 table. */
void vmm_switch_address_space(uint64_t *pml4);

/* Map one 4 KB virtual page to phys with flags (splits 2 MB pages if needed). */
int vmm_map_page(uint64_t *pml4, uint64_t virt, uint64_t phys, uint64_t flags);

/* Map a contiguous range [virt, virt+size) to [phys, phys+size) in 4 KB pages. */
int vmm_map_range(uint64_t *pml4, uint64_t virt, uint64_t phys, uint64_t size, uint64_t flags);

/* Unmap one 4 KB virtual page. */
int vmm_unmap_page(uint64_t *pml4, uint64_t virt);

/* Translate virt -> phys in pml4 (returns 0 if unmapped). */
uint64_t vmm_virt_to_phys(uint64_t *pml4, uint64_t virt);

#endif

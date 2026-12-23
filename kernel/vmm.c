#include "../include/vmm.h"
#include "../include/klog.h"
#include "../include/string.h"

extern void *pmm_alloc(void);

#ifdef __x86_64__

extern uint64_t boot_pml4[512];

#define VMM_ADDR_MASK 0x000FFFFFFFFFF000ull

static uint64_t *vmm_alloc_table(void) {
    uint64_t *tbl = (uint64_t *)pmm_alloc();
    if (tbl) {
        memset(tbl, 0, VMM_PAGE_SIZE);
    }
    return tbl;
}

static uint64_t vmm_read_cr3(void) {
    uint64_t cr3;
    __asm__ volatile("movq %%cr3, %0" : "=r"(cr3));
    return cr3;
}

static void vmm_invlpg(uint64_t virt) {
    __asm__ volatile("invlpg (%0)" :: "r"(virt) : "memory");
}

static uint64_t *vmm_ensure_table(uint64_t *parent, uint64_t idx, uint64_t extra_flags) {
    uint64_t entry = parent[idx];
    if (entry & VMM_PRESENT) {
        if ((extra_flags & VMM_USER) && !(entry & VMM_USER)) {
            parent[idx] = entry | VMM_USER;
        }
        return (uint64_t *)(uintptr_t)(entry & VMM_ADDR_MASK);
    }
    uint64_t *child = vmm_alloc_table();
    if (!child) return NULL;
    parent[idx] = ((uint64_t)(uintptr_t)child) | VMM_PRESENT | VMM_WRITE | (extra_flags & VMM_USER);
    return child;
}

static int vmm_split_2mb_page(uint64_t *pd, uint64_t pd_idx, uint64_t extra_flags) {
    uint64_t pde = pd[pd_idx];
    if (!(pde & VMM_PRESENT) || !(pde & VMM_PS)) return 0;

    uint64_t *pt = vmm_alloc_table();
    if (!pt) return -1;

    uint64_t base_phys = pde & 0x000FFFFFFFE00000ull;
    uint64_t leaf_flags = pde & (VMM_PRESENT | VMM_WRITE | VMM_USER | VMM_PWT | VMM_PCD | VMM_NX);
    for (uint64_t i = 0; i < 512; i++) {
        pt[i] = (base_phys + (i * VMM_PAGE_SIZE)) | leaf_flags;
    }

    uint64_t dir_flags = VMM_PRESENT | VMM_WRITE | ((pde | extra_flags) & VMM_USER);
    pd[pd_idx] = ((uint64_t)(uintptr_t)pt) | dir_flags;
    return 0;
}

uint64_t *vmm_kernel_pml4(void) {
    return boot_pml4;
}

uint64_t *vmm_create_address_space(void) {
    uint64_t *pml4 = vmm_alloc_table();
    if (!pml4) return NULL;
    /* Share the kernel's low-4GB identity map slot so kernel code/data stay mapped. */
    pml4[0] = boot_pml4[0];
    return pml4;
}

void vmm_switch_address_space(uint64_t *pml4) {
    if (!pml4) return;
    __asm__ volatile("movq %0, %%cr3" :: "r"((uint64_t)(uintptr_t)pml4) : "memory");
}

int vmm_map_page(uint64_t *pml4, uint64_t virt, uint64_t phys, uint64_t flags) {
    if (!pml4) pml4 = boot_pml4;

    uint64_t pml4_idx = (virt >> 39) & 0x1FFull;
    uint64_t pdpt_idx = (virt >> 30) & 0x1FFull;
    uint64_t pd_idx   = (virt >> 21) & 0x1FFull;
    uint64_t pt_idx   = (virt >> 12) & 0x1FFull;

    uint64_t *pdpt = vmm_ensure_table(pml4, pml4_idx, flags);
    if (!pdpt) return -1;

    uint64_t *pd = vmm_ensure_table(pdpt, pdpt_idx, flags);
    if (!pd) return -1;

    if ((pd[pd_idx] & VMM_PRESENT) && (pd[pd_idx] & VMM_PS)) {
        if (vmm_split_2mb_page(pd, pd_idx, flags) != 0) return -1;
    }

    uint64_t *pt = vmm_ensure_table(pd, pd_idx, flags);
    if (!pt) return -1;

    pt[pt_idx] = (phys & VMM_ADDR_MASK) | (flags | VMM_PRESENT);

    if ((vmm_read_cr3() & VMM_ADDR_MASK) == ((uint64_t)(uintptr_t)pml4 & VMM_ADDR_MASK)) {
        vmm_invlpg(virt);
    }
    return 0;
}

int vmm_map_range(uint64_t *pml4, uint64_t virt, uint64_t phys, uint64_t size, uint64_t flags) {
    uint64_t v = virt & ~(VMM_PAGE_SIZE - 1ull);
    uint64_t p = phys & ~(VMM_PAGE_SIZE - 1ull);
    uint64_t end = (virt + size + VMM_PAGE_SIZE - 1ull) & ~(VMM_PAGE_SIZE - 1ull);

    while (v < end) {
        if (vmm_map_page(pml4, v, p, flags) != 0) return -1;
        v += VMM_PAGE_SIZE;
        p += VMM_PAGE_SIZE;
    }
    return 0;
}

int vmm_unmap_page(uint64_t *pml4, uint64_t virt) {
    if (!pml4) pml4 = boot_pml4;

    uint64_t pml4_idx = (virt >> 39) & 0x1FFull;
    uint64_t pdpt_idx = (virt >> 30) & 0x1FFull;
    uint64_t pd_idx   = (virt >> 21) & 0x1FFull;
    uint64_t pt_idx   = (virt >> 12) & 0x1FFull;

    if (!(pml4[pml4_idx] & VMM_PRESENT)) return -1;
    uint64_t *pdpt = (uint64_t *)(uintptr_t)(pml4[pml4_idx] & VMM_ADDR_MASK);

    if (!(pdpt[pdpt_idx] & VMM_PRESENT)) return -1;
    uint64_t *pd = (uint64_t *)(uintptr_t)(pdpt[pdpt_idx] & VMM_ADDR_MASK);

    if (!(pd[pd_idx] & VMM_PRESENT)) return -1;
    if (pd[pd_idx] & VMM_PS) {
        if (vmm_split_2mb_page(pd, pd_idx, 0) != 0) return -1;
    }
    uint64_t *pt = (uint64_t *)(uintptr_t)(pd[pd_idx] & VMM_ADDR_MASK);

    pt[pt_idx] = 0;
    if ((vmm_read_cr3() & VMM_ADDR_MASK) == ((uint64_t)(uintptr_t)pml4 & VMM_ADDR_MASK)) {
        vmm_invlpg(virt);
    }
    return 0;
}

uint64_t vmm_virt_to_phys(uint64_t *pml4, uint64_t virt) {
    if (!pml4) pml4 = boot_pml4;

    uint64_t pml4_idx = (virt >> 39) & 0x1FFull;
    uint64_t pdpt_idx = (virt >> 30) & 0x1FFull;
    uint64_t pd_idx   = (virt >> 21) & 0x1FFull;
    uint64_t pt_idx   = (virt >> 12) & 0x1FFull;

    if (!(pml4[pml4_idx] & VMM_PRESENT)) return 0;
    uint64_t *pdpt = (uint64_t *)(uintptr_t)(pml4[pml4_idx] & VMM_ADDR_MASK);

    if (!(pdpt[pdpt_idx] & VMM_PRESENT)) return 0;
    uint64_t *pd = (uint64_t *)(uintptr_t)(pdpt[pdpt_idx] & VMM_ADDR_MASK);

    if (!(pd[pd_idx] & VMM_PRESENT)) return 0;
    if (pd[pd_idx] & VMM_PS) {
        return (pd[pd_idx] & 0x000FFFFFFFE00000ull) | (virt & 0x1FFFFFull);
    }

    uint64_t *pt = (uint64_t *)(uintptr_t)(pd[pd_idx] & VMM_ADDR_MASK);
    if (!(pt[pt_idx] & VMM_PRESENT)) return 0;
    return (pt[pt_idx] & VMM_ADDR_MASK) | (virt & 0xFFFull);
}

void vmm_init(void) {
    uint64_t cr3 = vmm_read_cr3();
    klog(KLOG_OK, "VMM: 4-level paging ready (CR3=0x%x)", (uint32_t)cr3);
}

#else

void vmm_init(void) {
    klog(KLOG_INFO, "VMM: 4-level paging skipped (32-bit build)");
}

uint64_t *vmm_kernel_pml4(void) { return NULL; }
uint64_t *vmm_create_address_space(void) { return NULL; }
void vmm_switch_address_space(uint64_t *pml4) { (void)pml4; }
int vmm_map_page(uint64_t *pml4, uint64_t virt, uint64_t phys, uint64_t flags) {
    (void)pml4; (void)virt; (void)phys; (void)flags; return -1;
}
int vmm_map_range(uint64_t *pml4, uint64_t virt, uint64_t phys, uint64_t size, uint64_t flags) {
    (void)pml4; (void)virt; (void)phys; (void)size; (void)flags; return -1;
}
int vmm_unmap_page(uint64_t *pml4, uint64_t virt) {
    (void)pml4; (void)virt; return -1;
}
uint64_t vmm_virt_to_phys(uint64_t *pml4, uint64_t virt) {
    (void)pml4; (void)virt; return 0;
}

#endif

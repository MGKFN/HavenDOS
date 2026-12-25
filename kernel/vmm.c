/* kernel/vmm.c -- page tables. include/vmm.h has the layout and the rules.

   Every table and every user page comes from the PMM, below 4 GB, where
   physical == virtual under the kernel's own tables. So a table is walked
   by following the addresses in it, and a program's memory is copied
   through its physical address -- with the kernel's tables loaded, which
   is how everything here is called.

   tests/test_vmm.c includes this file with VMM_TEST, which only takes out
   the control registers. */
#include "../include/vmm.h"
#include "../include/klog.h"
#include "../include/string.h"

extern void *pmm_alloc(void);
extern void  pmm_free(void *p);
extern void *pmm_alloc_contig(uint32_t n);

#ifdef __x86_64__
#define ENTRIES    512u
#define ADDR_MASK  0x000FFFFFFFFFF000ull
#define BIG_MASK   0x000FFFFFFFE00000ull
#define BIG_SIZE   0x200000u
#define BIG_PAT    0x1000u
extern pte_t boot_pml4[512];
static pte_t g_nx;                       /* VMM_NX once EFER.NXE is on */
#else
#define ENTRIES    1024u
#define ADDR_MASK  0xFFFFF000u
extern uint32_t *highfb_pse_dir(void);
#define g_nx       0u
#endif

/* ── control registers ───────────────────────────────────────────── */
#ifdef VMM_TEST
static uintptr_t g_test_cr3;
static uintptr_t cr3_read(void){ return g_test_cr3; }
static void cr3_write(uintptr_t v){ g_test_cr3 = v; }
static void nx_on(void){ g_nx = VMM_NX; }
#else
static uintptr_t cr3_read(void){ uintptr_t v; __asm__ volatile("mov %%cr3, %0" : "=r"(v)); return v; }
static void cr3_write(uintptr_t v){ __asm__ volatile("mov %0, %%cr3" :: "r"(v) : "memory"); }
#ifdef __x86_64__
/* The no-execute bit is a reserved bit, and so a fault, until EFER.NXE. */
static void nx_on(void)
{
    uint32_t a = 0x80000001u, b, c = 0, d, lo, hi;
    __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
    if(!(d & (1u << 20))) return;
    __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(0xC0000080u));
    __asm__ volatile("wrmsr" :: "c"(0xC0000080u), "a"(lo | 0x800u), "d"(hi));
    g_nx = VMM_NX;
}
#endif
#endif

static pte_t *table_at(pte_t e){ return (pte_t *)(uintptr_t)(e & ADDR_MASK); }

static pte_t *table_new(void)
{
    pte_t *t = (pte_t *)pmm_alloc();
    if(t) memset(t, 0, VMM_PAGE_SIZE);
    return t;
}

static int in_window(uintptr_t v){ return v >= USER_BASE && v - USER_BASE < USER_SIZE; }

/* n bytes at v lie inside the window; no sum that can wrap */
static int span_ok(uintptr_t v, uintptr_t n)
{
    return in_window(v) && n <= USER_SIZE - (v - USER_BASE);
}

pte_t *vmm_kernel_space(void)
{
#ifdef __x86_64__
    return boot_pml4;
#else
    return highfb_pse_dir();
#endif
}

int vmm_ready(void){ return vmm_kernel_space() != NULL; }

/* ── the walk ────────────────────────────────────────────────────── */

/* Step into the table entry *e names, making it if asked. */
static pte_t *step(pte_t *e, int make, pte_t user)
{
    if(!(*e & VMM_PRESENT)){
        if(!make) return NULL;
        pte_t *t = table_new();
        if(!t) return NULL;
        *e = (pte_t)(uintptr_t)t | VMM_PRESENT | VMM_WRITE | user;
    }
    return table_at(*e);
}

/* The entry for a page of a program's window. NULL: no table for it. */
static pte_t *user_pte(pte_t *space, uintptr_t v, int make)
{
    if(!space || space == vmm_kernel_space() || !in_window(v)) return NULL;
#ifdef __x86_64__
    pte_t *t = step(&space[(v >> 39) & 511u], make, VMM_USER);
    if(t) t = step(&t[(v >> 30) & 511u], make, VMM_USER);
    if(t) t = step(&t[(v >> 21) & 511u], make, VMM_USER);
    return t ? &t[(v >> 12) & 511u] : NULL;
#else
    pte_t *t = step(&space[v >> 22], make, VMM_USER);
    return t ? &t[(v >> 12) & 1023u] : NULL;
#endif
}

#ifdef __x86_64__
/* A 2 MB page becomes 512 of 4 KB that say the same. */
static int split_big(pte_t *pde)
{
    pte_t old = *pde, *pt = table_new();
    if(!pt) return -1;
    pte_t keep = old & (VMM_PRESENT | VMM_WRITE | VMM_PWT | VMM_PCD | VMM_NX);
    if(old & BIG_PAT) keep |= 1u << 7;          /* PAT sits in bit 7 of a small entry */
    for(uint32_t i = 0; i < 512u; i++) pt[i] = ((old & BIG_MASK) + (pte_t)i * VMM_PAGE_SIZE) | keep;
    *pde = (pte_t)(uintptr_t)pt | VMM_PRESENT | VMM_WRITE;
    return 0;
}

/* The entry for a page of the kernel's own space. */
static pte_t *kernel_pte(uintptr_t v, int make)
{
    if(v < BIG_SIZE || in_window(v) || (v >> 47)) return NULL;
    pte_t *t = step(&boot_pml4[(v >> 39) & 511u], make, 0);
    if(t) t = step(&t[(v >> 30) & 511u], make, 0);
    if(!t) return NULL;
    pte_t *pde = &t[(v >> 21) & 511u];
    if((*pde & VMM_PRESENT) && (*pde & VMM_PS) && split_big(pde) != 0) return NULL;
    t = step(pde, make, 0);
    return t ? &t[(v >> 12) & 511u] : NULL;
}
#else
static pte_t *kernel_pte(uintptr_t v, int make){ (void)v; (void)make; return NULL; }
#endif

static int is_kernel(pte_t *space){ return !space || space == vmm_kernel_space(); }

static void flush(pte_t *space)
{
    uintptr_t now = cr3_read();
    if((now & ~(uintptr_t)4095u) == (uintptr_t)(space ? space : vmm_kernel_space())) cr3_write(now);
}

/* ── one page ────────────────────────────────────────────────────── */

int vmm_map_page(pte_t *space, uintptr_t virt, uintptr_t phys, pte_t flags)
{
    int user = (flags & VMM_USER) != 0;
    if(!vmm_ready() || user == is_kernel(space)) return -1;
    pte_t *e = user ? user_pte(space, virt, 1) : kernel_pte(virt, 1);
    if(!e) return -1;
    if(flags & VMM_NX) flags = (flags & ~VMM_NX) | g_nx;
    *e = ((pte_t)phys & ADDR_MASK) | (flags & ~ADDR_MASK & ~VMM_PS) | VMM_PRESENT;
    flush(space);
    return 0;
}

int vmm_map_range(pte_t *space, uintptr_t virt, uintptr_t phys, uintptr_t size, pte_t flags)
{
    uintptr_t off = virt & (VMM_PAGE_SIZE - 1u);
    if(!size || size + off < size || (phys & (VMM_PAGE_SIZE - 1u)) != off) return -1;
    uintptr_t pages = (size + off + VMM_PAGE_SIZE - 1u) / VMM_PAGE_SIZE;
    for(uintptr_t i = 0; i < pages; i++)
        if(vmm_map_page(space, virt - off + i * VMM_PAGE_SIZE, phys - off + i * VMM_PAGE_SIZE, flags) != 0) return -1;
    return 0;
}

int vmm_unmap_page(pte_t *space, uintptr_t virt)
{
    if(!vmm_ready()) return -1;
    pte_t *e = is_kernel(space) ? kernel_pte(virt, 0) : user_pte(space, virt, 0);
    if(!e || !(*e & VMM_PRESENT)) return -1;
    *e = 0;
    flush(space);
    return 0;
}

int vmm_virt_to_phys(pte_t *space, uintptr_t virt, uintptr_t *phys)
{
    if(!vmm_ready()) return -1;
    if(!space) space = vmm_kernel_space();
#ifdef __x86_64__
    if(virt >> 47) return -1;
    pte_t e = space[(virt >> 39) & 511u];
    if(!(e & VMM_PRESENT)) return -1;
    e = table_at(e)[(virt >> 30) & 511u];
    if(!(e & VMM_PRESENT)) return -1;
    e = table_at(e)[(virt >> 21) & 511u];
    if(!(e & VMM_PRESENT)) return -1;
    if(e & VMM_PS){ *phys = (uintptr_t)((e & BIG_MASK) | (virt & (BIG_SIZE - 1u))); return 0; }
    e = table_at(e)[(virt >> 12) & 511u];
#else
    pte_t e = space[virt >> 22];
    if(!(e & VMM_PRESENT)) return -1;
    if(e & VMM_PS){
        if(e & 0x1FE000u) return -1;             /* PSE-36: above 4 GB, no such pointer here */
        *phys = (e & 0xFFC00000u) | (virt & 0x3FFFFFu);
        return 0;
    }
    e = table_at(e)[(virt >> 12) & 1023u];
#endif
    if(!(e & VMM_PRESENT)) return -1;
    *phys = (uintptr_t)(e & ADDR_MASK) | (virt & (VMM_PAGE_SIZE - 1u));
    return 0;
}

/* ── a space ─────────────────────────────────────────────────────── */

pte_t *vmm_create_address_space(void)
{
    pte_t *k = vmm_kernel_space(), *s;
    if(!k || !(s = table_new())) return NULL;
#ifdef __x86_64__
    s[0] = k[0] & ~VMM_USER;
#else
    /* The kernel's part is only there for the few instructions between
       ring 3 and the switch to its own tables: the image, with the stack,
       the GDT, the TSS and the IDT in it. */
    for(uint32_t i = 0; i < ENTRIES; i++)
        if(!in_window((uintptr_t)i << 22)) s[i] = k[i] & ~VMM_USER;
#endif
    return s;
}

static void free_tables(pte_t *t, int below)
{
    for(uint32_t i = 0; i < ENTRIES; i++){
        if(!(t[i] & VMM_PRESENT)) continue;
        if(below) free_tables(table_at(t[i]), below - 1);
        else if(!(t[i] & VMM_KEEP)) pmm_free((void *)table_at(t[i]));
    }
    pmm_free(t);
}

void vmm_destroy_address_space(pte_t *space)
{
    if(is_kernel(space)) return;
    if((cr3_read() & ~(uintptr_t)4095u) == (uintptr_t)space) vmm_switch_address_space(NULL);
#ifdef __x86_64__
    pte_t *e = &space[(USER_BASE >> 39) & 511u];
    if(*e & VMM_PRESENT) free_tables(table_at(*e), 2);
#else
    for(uint32_t i = USER_BASE >> 22; i < USER_END >> 22; i++)
        if(space[i] & VMM_PRESENT) free_tables(table_at(space[i]), 0);
#endif
    pmm_free(space);
}

void vmm_switch_address_space(pte_t *space)
{
    if(!space) space = vmm_kernel_space();
    if(space) cr3_write((uintptr_t)space);
}

/* ── a program's memory ──────────────────────────────────────────── */

void vmm_user_free(pte_t *space, uintptr_t virt, uint32_t pages)
{
    for(uint32_t i = 0; i < pages; i++){
        uintptr_t v = virt + (uintptr_t)i * VMM_PAGE_SIZE;
        pte_t *e = user_pte(space, v, 0);
        if(!e || !(*e & VMM_PRESENT)) continue;
        if(!(*e & VMM_KEEP)) pmm_free((void *)table_at(*e));
        *e = 0;
    }
    if(pages) flush(space);
}

int vmm_user_alloc(pte_t *space, uintptr_t virt, uint32_t pages, pte_t flags)
{
    if((virt & (VMM_PAGE_SIZE - 1u)) || !pages || pages > USER_SIZE / VMM_PAGE_SIZE ||
       !span_ok(virt, (uintptr_t)pages * VMM_PAGE_SIZE)) return -1;
    if(flags & VMM_NX) flags = (flags & ~VMM_NX) | g_nx;
    flags = (flags & (VMM_WRITE | VMM_NX)) | VMM_USER | VMM_PRESENT;
    /* one search of the PMM's map for all of it, when it is a new run */
    uint8_t *run = pages > 1 ? (uint8_t *)pmm_alloc_contig(pages) : NULL;
    uint32_t i;
    int fresh = 1;
    for(i = 0; i < pages; i++){
        pte_t *e = user_pte(space, virt + (uintptr_t)i * VMM_PAGE_SIZE, 1);
        if(!e) break;
        if(*e & VMM_PRESENT){                     /* shared by two parts of a program */
            fresh = 0;
            *e |= flags & VMM_WRITE;
            if(!(flags & VMM_NX)) *e &= ~VMM_NX;
            if(run) pmm_free(run + (uintptr_t)i * VMM_PAGE_SIZE);
            continue;
        }
        void *p = run ? (void *)(run + (uintptr_t)i * VMM_PAGE_SIZE) : pmm_alloc();
        if(!p) break;
        memset(p, 0, VMM_PAGE_SIZE);
        *e = (pte_t)(uintptr_t)p | flags;
    }
    flush(space);
    if(i == pages) return 0;
    if(run) for(uint32_t k = i; k < pages; k++) pmm_free(run + (uintptr_t)k * VMM_PAGE_SIZE);
    if(fresh) vmm_user_free(space, virt, i);      /* else: the caller drops the whole space */
    return -1;
}

/* The page's memory as the kernel sees it, if the program may use it so. */
static uint8_t *page_for(pte_t *space, uintptr_t v, int write)
{
    pte_t *e = user_pte(space, v, 0);
    if(!e || !(*e & VMM_PRESENT) || !(*e & VMM_USER) || (write && !(*e & VMM_WRITE))) return NULL;
    return (uint8_t *)table_at(*e) + (v & (VMM_PAGE_SIZE - 1u));
}

int vmm_user_ok(pte_t *space, uintptr_t virt, uintptr_t n, int write)
{
    if(!span_ok(virt, n)) return 0;
    while(n){
        uintptr_t part = VMM_PAGE_SIZE - (virt & (VMM_PAGE_SIZE - 1u));
        if(part > n) part = n;
        if(!page_for(space, virt, write)) return 0;
        virt += part; n -= part;
    }
    return 1;
}

/* dir 0: from the program, 1: to it, 2: to it, whatever its rights */
static int copy(pte_t *space, uintptr_t virt, uint8_t *k, uintptr_t n, int dir)
{
    if(!vmm_user_ok(space, virt, n, dir == 1)) return -1;      /* all of it, or none */
    while(n){
        uintptr_t part = VMM_PAGE_SIZE - (virt & (VMM_PAGE_SIZE - 1u));
        if(part > n) part = n;
        uint8_t *u = page_for(space, virt, dir == 1);
        if(dir) memcpy(u, k, (uint32_t)part); else memcpy(k, u, (uint32_t)part);
        virt += part; k += part; n -= part;
    }
    return 0;
}

int vmm_copy_in(pte_t *s, void *dst, uintptr_t v, uintptr_t n){ return copy(s, v, (uint8_t *)dst, n, 0); }
int vmm_copy_out(pte_t *s, uintptr_t v, const void *src, uintptr_t n){ return copy(s, v, (uint8_t *)(uintptr_t)src, n, 1); }
int vmm_poke(pte_t *s, uintptr_t v, const void *src, uintptr_t n){ return copy(s, v, (uint8_t *)(uintptr_t)src, n, 2); }

int vmm_copy_str(pte_t *space, char *dst, uintptr_t virt, int cap)
{
    for(int i = 0; i < cap; i++){
        uint8_t *u = page_for(space, virt + (uintptr_t)i, 0);
        if(!u) break;
        dst[i] = (char)*u;
        if(!dst[i]) return i;
    }
    if(cap > 0) dst[0] = 0;
    return -1;
}

/* ── start ───────────────────────────────────────────────────────── */

void vmm_init(void)
{
#ifdef __x86_64__
    nx_on();
#endif
    if(!vmm_ready()){
        klog(KLOG_INFO, "VMM: no page tables on this PC, so no ring 3 programs");
        return;
    }
    klog(KLOG_OK, "VMM: ready, ring 3 programs get %d MB at %s%s", (int)(USER_SIZE >> 20),
         sizeof(pte_t) == 8 ? "512 GB" : "1 GB", g_nx ? ", no-execute on" : "");
}

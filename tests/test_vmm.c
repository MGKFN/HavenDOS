/* tests/test_vmm.c -- the page tables and the ring 3 loader, on a PC.

   Includes the real kernel/vmm.c and kernel/userelf.c, built as the 64-bit
   kernel has them; VMM_TEST only takes out the control registers. Pages
   come from this process, and a table is walked by following its entries,
   as in the kernel. `ring3 test` in QEMU does the rest, on both kernels. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define VMM_TEST 1
#include "../kernel/vmm.c"
#include "../kernel/userelf.c"

void klog(int level, const char *fmt, ...){ (void)level; (void)fmt; }

/* ── a PMM that counts, and can run out ── */
#define POOL 4096
static uint8_t pool[POOL * 4096] __attribute__((aligned(4096)));
static uint8_t taken[POOL]; static int live, left = POOL;
void *pmm_alloc(void)
{
    if(left <= 0) return NULL;
    for(int i = 0; i < POOL; i++) if(!taken[i]){ taken[i] = 1; live++; left--; memset(pool + i * 4096, 0xAA, 4096); return pool + i * 4096; }
    return NULL;
}
void pmm_free(void *p)
{
    long i = ((uint8_t *)p - pool) / 4096;
    if(i < 0 || i >= POOL || !taken[i]){ printf("    FAIL a page freed twice, or never given\n"); exit(1); }
    taken[i] = 0; live--; left++;
}
void *pmm_alloc_contig(uint32_t n)
{
    if((int)n > left) return NULL;
    for(int i = 0, run = 0; i < POOL; i++){
        run = taken[i] ? 0 : run + 1;
        if(run == (int)n){ for(uint32_t k = 0; k < n; k++) taken[i - k] = 1; live += (int)n; left -= (int)n; return pool + (i - n + 1) * 4096; }
    }
    return NULL;
}

pte_t boot_pml4[512] __attribute__((aligned(4096)));
static pte_t k_pdpt[512] __attribute__((aligned(4096))), k_pd[512] __attribute__((aligned(4096)));

static int total, fails;
static void ck(const char *w, int ok){ total++; if(!ok){ fails++; printf("    FAIL %s\n", w); } }

/* does any entry on the kernel's side carry the user bit? */
static int kernel_has_user(pte_t *t, int depth)
{
    for(int i = 0; i < 512; i++){
        if(!(t[i] & VMM_PRESENT)) continue;
        if(t[i] & VMM_USER) return 1;
        if(depth && !(t[i] & VMM_PS) && kernel_has_user(table_at(t[i]), depth - 1)) return 1;
    }
    return 0;
}

static uint8_t elf[20000];
static eh_t *E = (eh_t *)elf;
static ph_t *H = (ph_t *)(elf + sizeof(eh_t));
static void good_elf(void)
{
    memset(elf, 0, sizeof elf);
    memcpy(E->id, "\177ELF\2\1\1", 7);
    E->type = 2; E->mach = 62; E->entry = USER_BASE + 0x1010; E->phoff = sizeof(eh_t); E->phentsize = sizeof(ph_t); E->phnum = 2;
    H[0] = (ph_t){ 1, PF_X | 4, 0x1000, USER_BASE + 0x1000, 0, 0x1800, 0x1800, 4096 };
    H[1] = (ph_t){ 1, PF_W | 4, 0x2800, USER_BASE + 0x3800, 0, 0x100, 0x3000, 4096 };
    memset(elf + 0x1000, 0x11, 0x1800); memset(elf + 0x2800, 0x22, 0x100);
}
static int load(uint32_t n)
{
    uintptr_t e; int was = live;
    pte_t *s = vmm_create_address_space();
    int r = userelf_load(s, elf, n, &e);
    vmm_destroy_address_space(s);
    ck("a load, good or bad, leaves nothing behind", live == was);
    return r;
}

int main(void)
{
    uintptr_t ph; uint8_t b[9000]; char s[8];
    boot_pml4[0] = (uintptr_t)k_pdpt | 3; k_pdpt[0] = (uintptr_t)k_pd | 3;
    for(int i = 0; i < 512; i++) k_pd[i] = ((pte_t)i << 21) | 0x83;
    cr3_write((uintptr_t)boot_pml4);
    vmm_init();
    ck("ready, with no-execute", vmm_ready() && g_nx == VMM_NX);

    /* the kernel's own space */
    ck("a big page is looked up", vmm_virt_to_phys(NULL, 0x612345, &ph) == 0 && ph == 0x612345);
    ck("a kernel page can be mapped", vmm_map_page(NULL, 0x601000, 0x9000, VMM_WRITE) == 0);
    ck("it is there", vmm_virt_to_phys(NULL, 0x601234, &ph) == 0 && ph == 0x9234);
    ck("its neighbours stay", vmm_virt_to_phys(NULL, 0x602234, &ph) == 0 && ph == 0x602234);
    ck("and it goes", vmm_unmap_page(NULL, 0x601000) == 0 && vmm_virt_to_phys(NULL, 0x601000, &ph) == -1);
    ck("not twice", vmm_unmap_page(NULL, 0x601000) == -1);
    ck("not in the null pointer guard's 2 MB", vmm_map_page(NULL, 0x5000, 0x9000, VMM_WRITE) == -1);
    ck("no user page in the kernel", vmm_map_page(NULL, 0x700000, 0x9000, VMM_USER) == -1);
    ck("nor in the window of the kernel's space", vmm_map_page(NULL, USER_BASE, 0x9000, VMM_USER) == -1);
    ck("nor a kernel page there", vmm_map_page(NULL, USER_BASE, 0x9000, 0) == -1);
    ck("an address that is none", vmm_virt_to_phys(NULL, (uintptr_t)1 << 60, &ph) == -1);
    int base = live;

    /* two programs */
    pte_t *a = vmm_create_address_space(), *c = vmm_create_address_space();
    ck("user pages", vmm_user_alloc(a, USER_BASE, 3, VMM_WRITE | VMM_NX) == 0 && vmm_user_alloc(c, USER_BASE, 1, VMM_WRITE) == 0);
    ck("new pages are zero", vmm_copy_in(a, b, USER_BASE, 9000) == 0 && !b[0] && !b[8999]);
    memset(b, 7, sizeof b);
    ck("a copy over page borders", vmm_copy_out(a, USER_BASE + 100, b, 9000) == 0);
    memset(b, 0, sizeof b);
    ck("comes back", vmm_copy_in(a, b, USER_BASE + 100, 9000) == 0 && b[0] == 7 && b[8999] == 7);
    ck("the other program does not see it", vmm_copy_in(c, b, USER_BASE + 100, 1) == 0 && b[0] == 0);
    ck("nor has its other pages", vmm_copy_in(c, b, USER_BASE + 4096, 1) == -1);
    ck("nor does the kernel's space", vmm_virt_to_phys(NULL, USER_BASE, &ph) == -1);
    ck("nothing of the kernel is open to them", !kernel_has_user(boot_pml4, 2) && !(a[0] & VMM_USER));
    ck("no kernel page in a program's space", vmm_map_page(a, 0x700000, 0x9000, VMM_USER) == -1 && vmm_map_page(a, 0x700000, 0x9000, 0) == -1);
    ck("no-execute is kept", (*user_pte(a, USER_BASE, 0) & VMM_NX) && !(*user_pte(c, USER_BASE, 0) & VMM_NX));

    /* what a program may hand over */
    ck("ok: its own", vmm_user_ok(a, USER_BASE, 3 * 4096, 1));
    ck("ok: nothing at all", vmm_user_ok(a, USER_BASE, 0, 1));
    ck("no: one byte too many", !vmm_user_ok(a, USER_BASE, 3 * 4096 + 1, 0));
    ck("no: the kernel", !vmm_user_ok(a, 0x100000, 1, 0) && vmm_copy_in(a, b, 0x100000, 1) == -1);
    ck("no: just below the window", !vmm_user_ok(a, USER_BASE - 1, 1, 0));
    ck("no: from below into it", !vmm_user_ok(a, USER_BASE - 1, 4, 0));
    ck("no: past its end", !vmm_user_ok(a, USER_END, 1, 0) && !vmm_user_ok(a, USER_END - 1, 2, 0));
    ck("no: a length that wraps", !vmm_user_ok(a, USER_BASE, (uintptr_t)-1, 0) && !vmm_user_ok(a, USER_BASE + 4096, (uintptr_t)0 - USER_BASE, 0));
    ck("no: address 0", !vmm_user_ok(a, 0, 1, 0));
    memset(b, 9, sizeof b);
    ck("a copy that cannot be whole", vmm_copy_out(a, USER_BASE + 2 * 4096, b, 5000) == -1);
    ck("is not begun", vmm_copy_in(a, b, USER_BASE + 2 * 4096, 1) == 0 && b[0] == 7);
    ck("read-only pages", vmm_user_alloc(a, USER_BASE + 0x100000, 1, 0) == 0 && vmm_user_ok(a, USER_BASE + 0x100000, 9, 0) && !vmm_user_ok(a, USER_BASE + 0x100000, 9, 1));
    ck("only the loader writes", vmm_copy_out(a, USER_BASE + 0x100000, "abc", 4) == -1 && vmm_poke(a, USER_BASE + 0x100000, "abc", 4) == 0);
    ck("a string", vmm_copy_str(a, s, USER_BASE + 0x100000, 8) == 3 && !strcmp(s, "abc"));
    ck("a string that does not end in time", vmm_copy_str(a, s, USER_BASE + 200, 8) == -1 && !s[0]);
    ck("a string that runs off its page", vmm_poke(a, USER_BASE + 0x100FFE, "zz", 2) == 0 && vmm_copy_str(a, s, USER_BASE + 0x100FFE, 8) == -1);
    ck("a string of the kernel's", vmm_copy_str(a, s, 0x100000, 8) == -1);

    /* giving back, and running out */
    vmm_user_free(a, USER_BASE + 4096, 1);
    ck("a page given back is gone", !vmm_user_ok(a, USER_BASE + 4096, 1, 0) && vmm_user_ok(a, USER_BASE + 8192, 1, 0));
    int was = live;
    left = 5;
    ck("too much at once", vmm_user_alloc(a, USER_BASE + 0x1000000, 50, VMM_WRITE) == -1);
    ck("leaves no pages", live <= was + 2 && !vmm_user_ok(a, USER_BASE + 0x1000000, 1, 0));
    left = POOL - live;
    ck("outside the window", vmm_user_alloc(a, USER_END - 4096, 2, 0) == -1 && vmm_user_alloc(a, 0x200000, 1, 0) == -1 && vmm_user_alloc(NULL, USER_BASE, 1, 0) == -1);

    /* pages that are only lent (an app's window) */
    uint8_t *lent = (uint8_t *)pmm_alloc_contig(3), *scrap = (uint8_t *)pmm_alloc();
    lent[0] = 0xAA;
    pte_t how = VMM_USER | VMM_WRITE | VMM_NX | VMM_KEEP;
    ck("pages can be lent", vmm_map_range(a, USER_BASE + 0x8000000, (uintptr_t)lent, 3 * 4096, how) == 0);
    ck("a program writes in them", vmm_copy_out(a, USER_BASE + 0x8000000 + 4090, "0123456789", 10) == 0 && !memcmp(lent + 4090, "0123456789", 10));
    ck("and cannot run them", (*user_pte(a, USER_BASE + 0x8000000, 0) & VMM_NX) != 0);
    was = live;
    ck("other pages in their place", vmm_map_page(a, USER_BASE + 0x8000000, (uintptr_t)scrap, how) == 0 && vmm_copy_out(a, USER_BASE + 0x8000000, "x", 1) == 0 && lent[0] == 0xAA && scrap[0] == 'x');
    vmm_user_free(a, USER_BASE + 0x8000000, 1);
    ck("given back is not freed", live == was && !vmm_user_ok(a, USER_BASE + 0x8000000, 1, 0));

    vmm_switch_address_space(a);
    vmm_destroy_address_space(a);
    ck("a space that is loaded is left first", cr3_read() == (uintptr_t)boot_pml4);
    vmm_destroy_address_space(c);
    vmm_destroy_address_space(NULL);
    ck("lent pages outlive the program", live == base + 4 && lent[4096] == '6');
    for(int i = 0; i < 3; i++) pmm_free(lent + i * 4096);
    pmm_free(scrap);
    ck("every page came back", live == base);

    /* the loader */
    uintptr_t e = 0;
    good_elf();
    a = vmm_create_address_space();
    ck("a program loads", userelf_load(a, elf, sizeof elf, &e) == 0 && e == USER_BASE + 0x1010);
    ck("its code", vmm_copy_in(a, b, e, 2) == 0 && b[0] == 0x11 && !vmm_user_ok(a, e, 1, 1) && !(*user_pte(a, e, 0) & VMM_NX));
    ck("its data", vmm_copy_in(a, b, USER_BASE + 0x3800, 0x200) == 0 && b[0xFF] == 0x22 && b[0x100] == 0);
    ck("the rest of it is zero and writable", vmm_user_ok(a, USER_BASE + 0x3800, 0x3000, 1) && (*user_pte(a, USER_BASE + 0x3800, 0) & VMM_NX));
    vmm_destroy_address_space(a);
    ck("a short file", load(10) == UR_NOT_ELF);
    ck("cut off", load(0x2000) == UR_DAMAGED);
    good_elf(); E->mach = 3;                   ck("another machine", load(sizeof elf) == UR_WRONG_ARCH);
    good_elf(); E->type = 3;                   ck("not linked to a place", load(sizeof elf) == UR_NOT_ELF);
    good_elf(); E->phoff = ~0ull;              ck("headers nowhere", load(sizeof elf) == UR_DAMAGED);
    good_elf(); E->phnum = 17;                 ck("too many parts", load(sizeof elf) == UR_NOT_ELF);
    good_elf(); H[0].vaddr = 0x100000;         ck("a part over the kernel", load(sizeof elf) == UR_DAMAGED);
    good_elf(); H[0].vaddr = USER_BASE - 4096; ck("a part before the window", load(sizeof elf) == UR_DAMAGED);
    good_elf(); H[1].memsz = ~0ull;            ck("a part without end", load(sizeof elf) == UR_DAMAGED);
    good_elf(); H[1].vaddr = USER_BASE + USER_IMAGE_MAX; ck("a part too far", load(sizeof elf) == UR_DAMAGED);
    good_elf(); H[1].off = ~0ull - 10;         ck("a part not in the file", load(sizeof elf) == UR_DAMAGED);
    good_elf(); H[1].filesz = 0x4000;          ck("more in the file than in memory", load(sizeof elf) == UR_DAMAGED);
    good_elf(); E->entry = 0x100000;           ck("a start in the kernel", load(sizeof elf) == UR_DAMAGED);
    good_elf(); E->entry = USER_BASE + 0x3900; ck("a start in the data", load(sizeof elf) == UR_DAMAGED);
    good_elf(); H[0].type = H[1].type = 0;     ck("nothing to load", load(sizeof elf) == UR_DAMAGED);
    srand(1);
    for(int i = 0; i < 20000; i++){             /* headers with a few bytes changed: any answer, no crash, no leak */
        good_elf();
        for(int k = rand() % 4; k >= 0; k--) elf[rand() % (sizeof(eh_t) + 2 * sizeof(ph_t))] = (uint8_t)rand();
        a = vmm_create_address_space(); userelf_load(a, elf, sizeof elf, &e); vmm_destroy_address_space(a);
        if(live != base) break;
    }
    ck("20000 damaged files", live == base);

    printf("%d/%d passed\n", total - fails, total);
    return fails != 0;
}

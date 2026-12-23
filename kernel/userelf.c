/* kernel/userelf.c -- an ELF file into a program's address space.

   Fixed addresses only (ET_EXEC, linked for USER_BASE by sdk/ring3): each
   program has the window to itself, so nothing has to move. Each part gets
   the rights the file asks for, and no more: code cannot be written, data
   cannot be run (where the CPU has no-execute).

   Every number in the file is checked before it is used. tests/test_vmm.c
   feeds this damaged ones. */
#include "../include/userland.h"
#include "../include/string.h"

#define PT_LOAD   1
#define PT_INTERP 3
#define PF_X      1u
#define PF_W      2u
#define MAX_PH    16

#ifdef __x86_64__
#define WANT_CLASS 2
#define WANT_MACH  62
typedef struct { uint8_t id[16]; uint16_t type, mach; uint32_t ver; uint64_t entry, phoff, shoff; uint32_t flags; uint16_t ehsize, phentsize, phnum, a, b, c; } eh_t;
typedef struct { uint32_t type, flags; uint64_t off, vaddr, paddr, filesz, memsz, align; } ph_t;
#else
#define WANT_CLASS 1
#define WANT_MACH  3
typedef struct { uint8_t id[16]; uint16_t type, mach; uint32_t ver, entry, phoff, shoff, flags; uint16_t ehsize, phentsize, phnum, a, b, c; } eh_t;
typedef struct { uint32_t type, off, vaddr, paddr, filesz, memsz, flags, align; } ph_t;
#endif

/* off .. off+len lies inside 0 .. size */
static int within(uint64_t off, uint64_t len, uint64_t size){ return off <= size && len <= size - off; }

int userelf_load(pte_t *space, const uint8_t *file, uint32_t n, uintptr_t *entry)
{
    eh_t eh;
    ph_t ph[MAX_PH];
    int loaded = 0, entry_ok = 0;

    if(n < sizeof eh) return UR_NOT_ELF;
    memcpy(&eh, file, sizeof eh);
    if(memcmp(eh.id, "\177ELF", 4) || eh.id[5] != 1) return UR_NOT_ELF;
    if(eh.id[4] != WANT_CLASS || eh.mach != WANT_MACH) return UR_WRONG_ARCH;
    if(eh.type != 2 || eh.phentsize != sizeof(ph_t) || !eh.phnum || eh.phnum > MAX_PH) return UR_NOT_ELF;
    if(!within(eh.phoff, (uint64_t)eh.phnum * sizeof(ph_t), n)) return UR_DAMAGED;
    memcpy(ph, file + (uint32_t)eh.phoff, eh.phnum * sizeof(ph_t));

    for(int i = 0; i < eh.phnum; i++){
        if(ph[i].type == PT_INTERP) return UR_NOT_ELF;      /* wants shared libraries */
        if(ph[i].type != PT_LOAD || !ph[i].memsz) continue;
        if(ph[i].filesz > ph[i].memsz || !within(ph[i].off, ph[i].filesz, n) ||
           ph[i].vaddr < USER_BASE || !within(ph[i].vaddr - USER_BASE, ph[i].memsz, USER_IMAGE_MAX)) return UR_DAMAGED;
        uintptr_t va = (uintptr_t)ph[i].vaddr, first = va & ~(uintptr_t)(VMM_PAGE_SIZE - 1u);
        uint32_t pages = (uint32_t)((va - first + (uintptr_t)ph[i].memsz + VMM_PAGE_SIZE - 1u) / VMM_PAGE_SIZE);
        pte_t fl = ((ph[i].flags & PF_W) ? VMM_WRITE : 0) | ((ph[i].flags & PF_X) ? 0 : VMM_NX);
        if(vmm_user_alloc(space, first, pages, fl) != 0) return UR_NO_MEMORY;
        if(ph[i].filesz && vmm_poke(space, va, file + (uint32_t)ph[i].off, (uintptr_t)ph[i].filesz) != 0) return UR_DAMAGED;
        if((ph[i].flags & PF_X) && eh.entry >= ph[i].vaddr && eh.entry - ph[i].vaddr < ph[i].memsz) entry_ok = 1;
        loaded++;
    }
    if(!loaded || !entry_ok) return UR_DAMAGED;
    *entry = (uintptr_t)eh.entry;
    return 0;
}

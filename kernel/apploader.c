/* kernel/apploader.c -- v0.9.20: load an app from a file.

   THE FILE  (.hx, made by sdk/hvbuild.py)
     16 bytes  haven_note_t: "HVAP", the table the app was built for
               (HAVEN_ABI), the stack it wants, 0
     the rest  an ELF, position independent (ET_DYN), linked with nothing
               left open: no imports, no libraries. Its relocations are
               all of one kind, "add where I was loaded" (RELATIVE).

   So loading is: find how much address space the PT_LOAD segments span,
   take that many pages, copy, and add the load address in the places the
   relocation table lists. There is no symbol lookup, because the only
   thing an app gets from the system is the pointer its entry point is
   called with.

   EVERY number in the file is checked before it is used. The App Library
   only installs signed packages, but a file can also be damaged on the
   disk, and `run` takes one from a USB stick.

   WHAT THIS IS NOT: protection. That depends on where the app runs
   (shell/nativeapp.c): in ring 3 it has memory of its own; otherwise it is
   in the kernel's address space, where a crash is caught by appguard and
   closes the app, but a stray write is not. That is why native apps come
   only from the signed catalogue. */
#include "../include/apploader.h"
#include "../include/string.h"
#include "../sdk/include/haven_abi.h"

extern void *pmm_alloc_contig(uint32_t n);
extern void  pmm_free_contig(void *p, uint32_t n);

#define SPAN_MAX  (64u * 1024 * 1024)
#define PT_LOAD    1
#define PT_DYNAMIC 2
#define PT_INTERP  3

#if defined(__x86_64__)
typedef uint64_t word_t;
#define WANT_CLASS 2
#define WANT_MACH  62
#define R_RELATIVE 8
typedef struct { uint8_t id[16]; uint16_t type, mach; uint32_t ver; uint64_t entry, phoff, shoff; uint32_t flags; uint16_t ehsize, phentsize, phnum, a, b, c; } eh_t;
typedef struct { uint32_t type, flags; uint64_t off, vaddr, paddr, filesz, memsz, align; } ph_t;
#define R_TYPE(i) ((uint32_t)(i))
#else
typedef uint32_t word_t;
#define WANT_CLASS 1
#define WANT_MACH  3
#define R_RELATIVE 8
typedef struct { uint8_t id[16]; uint16_t type, mach; uint32_t ver, entry, phoff, shoff, flags; uint16_t ehsize, phentsize, phnum, a, b, c; } eh_t;
typedef struct { uint32_t type, off, vaddr, paddr, filesz, memsz, flags, align; } ph_t;
#define R_TYPE(i) ((i) & 0xFFu)
#endif
typedef struct { word_t tag, val; } dyn_t;

/* off .. off+len lies inside 0 .. size */
static int within(uint64_t off, uint64_t len, uint64_t size) { return off <= size && len <= size - off; }

int appload(const uint8_t *file, uint32_t n, appimg_t *out) { return appload_at(file, n, 0, out); }
int appload_at(const uint8_t *file, uint32_t n, uintptr_t base, appimg_t *out)
{
    haven_note_t note;
    eh_t eh;
    memset(out, 0, sizeof *out);
    if (n < sizeof note + sizeof eh) return APPLOAD_NOT_APP;
    memcpy(&note, file, sizeof note);
    if (memcmp(note.magic, "HVAP", 4)) return APPLOAD_NOT_APP;
    if (note.abi > HAVEN_ABI) return APPLOAD_NEWER;
    file += sizeof note; n -= sizeof note;
    memcpy(&eh, file, sizeof eh);
    if (memcmp(eh.id, "\177ELF", 4) || eh.id[5] != 1) return APPLOAD_NOT_APP;
    if (eh.id[4] != WANT_CLASS || eh.mach != WANT_MACH) return APPLOAD_ARCH;
    if (eh.type != 3 || eh.phentsize != sizeof(ph_t) || !eh.phnum || eh.phnum > 16) return APPLOAD_NOT_APP;
    if (!within(eh.phoff, (uint64_t)eh.phnum * sizeof(ph_t), n)) return APPLOAD_DAMAGED;

    ph_t ph[16];
    memcpy(ph, file + eh.phoff, eh.phnum * sizeof(ph_t));
    uint64_t span = 0;
    for (int i = 0; i < eh.phnum; i++) {
        if (ph[i].type == PT_INTERP) return APPLOAD_IMPORTS;
        if (ph[i].type != PT_LOAD) continue;
        if (ph[i].filesz > ph[i].memsz || !within(ph[i].off, ph[i].filesz, n) || !within(ph[i].vaddr, ph[i].memsz, SPAN_MAX))
            return APPLOAD_DAMAGED;
        if ((uint64_t)ph[i].vaddr + ph[i].memsz > span) span = (uint64_t)ph[i].vaddr + ph[i].memsz;
    }
    if (!span || eh.entry >= span) return APPLOAD_DAMAGED;

    uint32_t pages = (uint32_t)((span + 4095u) / 4096u);
    uint8_t *mem = (uint8_t *)pmm_alloc_contig(pages);
    if (!mem) return APPLOAD_MEMORY;
    memset(mem, 0, pages * 4096u);
    if (!base) base = (uintptr_t)mem;
    int rc = APPLOAD_DAMAGED;
    uint64_t rel = 0, relsz = 0, rela = 0, relasz = 0, pltsz = 0;
    for (int i = 0; i < eh.phnum; i++)
        if (ph[i].type == PT_LOAD) {
            memcpy(mem + ph[i].vaddr, file + ph[i].off, (size_t)ph[i].filesz);
            out->seg[out->nseg].at = (uint32_t)ph[i].vaddr; out->seg[out->nseg].bytes = (uint32_t)ph[i].memsz;
            out->seg[out->nseg].write = (ph[i].flags & 2u) != 0; out->seg[out->nseg++].run = (ph[i].flags & 1u) != 0;
        }
    for (int i = 0; i < eh.phnum; i++) {
        if (ph[i].type != PT_DYNAMIC) continue;
        if (!within(ph[i].vaddr, ph[i].memsz, span)) goto bad;
        for (uint64_t o = 0; o + sizeof(dyn_t) <= ph[i].memsz; o += sizeof(dyn_t)) {
            dyn_t d;
            memcpy(&d, mem + ph[i].vaddr + o, sizeof d);
            if (!d.tag) break;
            if (d.tag == 1) { rc = APPLOAD_IMPORTS; goto bad; }       /* DT_NEEDED */
            if (d.tag == 2) pltsz = d.val;
            if (d.tag == 17) rel = d.val;
            if (d.tag == 18) relsz = d.val;
            if (d.tag == 7) rela = d.val;
            if (d.tag == 8) relasz = d.val;
        }
    }
    if (pltsz) { rc = APPLOAD_IMPORTS; goto bad; }
    if (!within(rel, relsz, span) || !within(rela, relasz, span)) goto bad;
    for (int kind = 0; kind < 2; kind++) {
        uint64_t at = kind ? rela : rel, sz = kind ? relasz : relsz;
        uint32_t ent = (uint32_t)sizeof(word_t) * (kind ? 3u : 2u);
        for (uint64_t o = 0; o + ent <= sz; o += ent) {
            word_t r[3] = { 0, 0, 0 }, v;
            memcpy(r, mem + at + o, ent);
            if (R_TYPE(r[1]) == 0) continue;
            if (R_TYPE(r[1]) != R_RELATIVE) { rc = APPLOAD_IMPORTS; goto bad; }
            if (!within(r[0], sizeof v, span)) goto bad;
            if (kind) v = r[2];
            else memcpy(&v, mem + r[0], sizeof v);
            v += (word_t)base;
            memcpy(mem + r[0], &v, sizeof v);
        }
    }
    out->mem = mem; out->pages = pages;
    out->entry = (void *)(base + (uintptr_t)eh.entry);
    out->abi = note.abi;
    out->stack = note.stack;
    return APPLOAD_OK;
bad:
    pmm_free_contig(mem, pages);
    return rc;
}

void appload_free(appimg_t *img)
{
    if (img->mem) pmm_free_contig(img->mem, img->pages);
    img->mem = 0; img->pages = 0; img->entry = 0;
}

const char *appload_strerror(int e)
{
    switch (e) {
    case APPLOAD_OK:      return "ok";
    case APPLOAD_NOT_APP: return "This is not a HavenDOS app.";
    case APPLOAD_ARCH:    return sizeof(void *) == 8 ? "This app is only for 32-bit HavenDOS." : "This app is only for 64-bit HavenDOS.";
    case APPLOAD_NEWER:   return "This app needs a newer HavenDOS. Update first.";
    case APPLOAD_MEMORY:  return "Not enough memory for this app.";
    case APPLOAD_IMPORTS: return "This app was not linked with the HavenDOS SDK.";
    default:              return "This app's file is damaged. Install it again.";
    }
}

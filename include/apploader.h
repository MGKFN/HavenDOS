/* include/apploader.h -- apps that are files, not part of the kernel
   (v0.9.20). kernel/apploader.c reads one into memory; shell/nativeapp.c
   runs it with the table of sdk/include/haven_abi.h. */
#pragma once
#include "types.h"

typedef struct {
    void    *mem;            /* the app's memory: code, data and bss */
    uint32_t pages;
    void    *entry;
    uint32_t abi, stack;     /* what the app asked for in its header */
    int      nseg;           /* its parts, and what each may do: for ring 3 */
    struct { uint32_t at, bytes; int write, run; } seg[16];
} appimg_t;

#define APPLOAD_OK        0
#define APPLOAD_NOT_APP  -1  /* no HVAP header, or not an ELF of ours */
#define APPLOAD_ARCH     -2  /* for the other processor mode */
#define APPLOAD_NEWER    -3  /* built for a newer table than HAVEN_ABI */
#define APPLOAD_DAMAGED  -4  /* a size or an address that does not fit */
#define APPLOAD_MEMORY   -5
#define APPLOAD_IMPORTS  -6  /* wants something from outside itself */

int         appload(const uint8_t *file, uint32_t n, appimg_t *out);
/* The same, for a program that will see its memory at `base` and not where
   it lies now (kernel/userland.c). entry is then an address there too. */
int         appload_at(const uint8_t *file, uint32_t n, uintptr_t base, appimg_t *out);
void        appload_free(appimg_t *img);
const char *appload_strerror(int e);

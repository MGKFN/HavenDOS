/* include/hmem.h -- memory above 4 GB (64-bit kernel). See kernel/hmem.c. */
#ifndef HMEM_H
#define HMEM_H
#include "types.h"

void     hmem_note_region(uint64_t base, uint64_t len);  /* from the memory map */
int      hmem_init(void);                 /* maps it; returns 64 KB chunks */
void    *hmem_alloc(uint64_t bytes);      /* 0 when none */
void     hmem_free(void *p, uint64_t bytes);
uint32_t hmem_total_blocks(void);         /* 4 KB blocks */
uint32_t hmem_free_blocks(void);
uint32_t hmem_seen_mb(void);              /* RAM the loader reported above 4 GB */
int      hmem_is_high(const void *p);

/* CPU-only buffers (never handed to a device): above 4 GB when there is
   any, else the ordinary contiguous allocator. */
void    *pmm_alloc_big(uint32_t nblocks);
void     pmm_free_big(void *p, uint32_t nblocks);

#endif

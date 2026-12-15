/* kernel/hmem.c -- memory above 4 GB, for the 64-bit kernel.  v0.9.17.2 beta.
 *
 * Kyan's HP has 16 GB. The 32-bit kernel sees what lies below 4 GB and
 * nothing more -- about 1.8 GB there, because the PCI hole takes the rest
 * of the low 4 GB. The 64-bit beta inherited that ceiling on purpose:
 * every driver, DMA buffer and MMIO pointer in this tree assumes physical
 * == virtual below 4 GB, and much of it stores addresses in 32 bits.
 *
 * So high memory is a separate pool, and it is handed out only to callers
 * that never give an address to a device:
 *
 *   pmm_alloc_big(n) / pmm_free_big(p, n)
 *       n 4 KB blocks, contiguous. On the 64-bit kernel they come from
 *       above 4 GB when there is any, else from the ordinary allocator.
 *       On the 32-bit kernel they ARE the ordinary allocator.
 *
 * The window manager's pixel surfaces, glyph tables and wallpaper use it
 * -- pure CPU memory, and the biggest buffers the desktop has.
 * Anything that may reach a disk or a network card stays on
 * pmm_alloc_contig() and below 4 GB.
 *
 * ── HOW IT IS REACHED ────────────────────────────────────────────────
 * boot/boot64.S identity-maps 0-4 GB with 2 MB pages (PDPT entries 0-3).
 * hmem_init() adds PDPT entries 4-63 for the RAM regions the loader's
 * memory map reports above 4 GB, again identity-mapped with 2 MB pages,
 * so a high pointer is its own physical address like everything else.
 * 64 GB is the ceiling: 60 page directories, 240 KB of bss.
 *
 * ── HOW IT IS HANDED OUT ─────────────────────────────────────────────
 * In 64 KB chunks, first fit, one bit each. Surfaces are hundreds of KB
 * to a few MB, allocated when a window opens or resizes, so a bitmap
 * walk is plenty -- 60 GB is under a million bits.
 */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/hmem.h"

extern void *pmm_alloc_contig(uint32_t nblocks);
extern void  pmm_free_contig(void *p, uint32_t nblocks);

#ifdef HAVENDOS_X64

#define GB            (1ULL << 30)
#define FOUR_GB       (4ULL * GB)
#define HMEM_TOP      (64ULL * GB)
#define CHUNK         (64u * 1024u)
#define MAX_REGIONS   16
#define MAX_CHUNKS    ((uint32_t)((HMEM_TOP - FOUR_GB) / CHUNK))   /* 983040 */
#define PAGE_2M       (2ULL << 20)

typedef struct { uint64_t base, len; } hregion_t;

static hregion_t g_note[MAX_REGIONS];       /* as the loader reported them */
static int       g_nnote = 0;
static uint64_t  g_seen_above = 0;          /* bytes above 4 GB, any ceiling */

typedef struct { uint64_t base; uint32_t first, n; } hpool_t;   /* chunk range */
static hpool_t   g_pool[MAX_REGIONS];
static int       g_npool = 0;
static uint8_t   g_bits[MAX_CHUNKS / 8];
static uint32_t  g_total = 0, g_free = 0;   /* chunks */
static int       g_ready = 0;

extern uint64_t boot_pdpt[512];
static uint64_t hi_pd[60][512] __attribute__((aligned(4096)));

void hmem_note_region(uint64_t base, uint64_t len)
{
    uint64_t top = base + len;
    if (top <= FOUR_GB || len == 0) return;
    if (base < FOUR_GB) base = FOUR_GB;
    g_seen_above += top - base;
    if (top > HMEM_TOP) top = HMEM_TOP;
    if (base >= top) return;
    /* the loader may report a region twice (MB1 and MB2 both parsed) */
    for (int i = 0; i < g_nnote; i++)
        if (g_note[i].base == base && g_note[i].len == top - base) return;
    if (g_nnote < MAX_REGIONS) {
        g_note[g_nnote].base = base;
        g_note[g_nnote].len  = top - base;
        g_nnote++;
    }
}

static int tst(uint32_t c){ return g_bits[c >> 3] & (1u << (c & 7)); }
static void set(uint32_t c){ g_bits[c >> 3] |=  (uint8_t)(1u << (c & 7)); }
static void clr(uint32_t c){ g_bits[c >> 3] &= (uint8_t)~(1u << (c & 7)); }

static void map_range(uint64_t base, uint64_t top)
{
    for (uint64_t a = base & ~(PAGE_2M - 1); a < top; a += PAGE_2M) {
        uint32_t gi = (uint32_t)(a >> 30);          /* 4..63 */
        uint32_t di = (uint32_t)((a >> 21) & 511u);
        if (gi < 4 || gi >= 64) continue;
        uint64_t *pd = hi_pd[gi - 4];
        if (!(boot_pdpt[gi] & 1))
            boot_pdpt[gi] = (uint64_t)(uintptr_t)pd | 0x03;   /* P | RW */
        pd[di] = a | 0x83;                                     /* P | RW | PS */
    }
}

int hmem_init(void)
{
    uint32_t next = 0;
    if (g_ready) return (int)g_total;
    for (int i = 0; i < g_nnote && g_npool < MAX_REGIONS; i++) {
        uint64_t b = (g_note[i].base + CHUNK - 1) & ~(uint64_t)(CHUNK - 1);
        uint64_t t = (g_note[i].base + g_note[i].len) & ~(uint64_t)(CHUNK - 1);
        if (t <= b) continue;
        uint32_t n = (uint32_t)((t - b) / CHUNK);
        if (next + n > MAX_CHUNKS) n = MAX_CHUNKS - next;
        if (!n) break;
        map_range(b, b + (uint64_t)n * CHUNK);
        g_pool[g_npool].base  = b;
        g_pool[g_npool].first = next;
        g_pool[g_npool].n     = n;
        g_npool++;
        next += n;
    }
    __asm__ volatile("mov %%cr3, %%rax\n\tmov %%rax, %%cr3" ::: "rax", "memory");
    g_total = g_free = next;
    g_ready = 1;
    return (int)g_total;
}

void *hmem_alloc(uint64_t bytes)
{
    if (!g_ready || !bytes) return 0;
    uint32_t want = (uint32_t)((bytes + CHUNK - 1) / CHUNK);
    if (want > g_free) return 0;
    for (int r = 0; r < g_npool; r++) {
        uint32_t run = 0;
        for (uint32_t k = 0; k < g_pool[r].n; k++) {
            if (tst(g_pool[r].first + k)) { run = 0; continue; }
            if (++run == want) {
                uint32_t s = k + 1 - want;
                for (uint32_t j = 0; j < want; j++) set(g_pool[r].first + s + j);
                g_free -= want;
                return (void *)(uintptr_t)(g_pool[r].base + (uint64_t)s * CHUNK);
            }
        }
    }
    return 0;
}

void hmem_free(void *p, uint64_t bytes)
{
    uint64_t a = (uint64_t)(uintptr_t)p;
    if (!p || !bytes) return;
    uint32_t n = (uint32_t)((bytes + CHUNK - 1) / CHUNK);
    for (int r = 0; r < g_npool; r++) {
        uint64_t top = g_pool[r].base + (uint64_t)g_pool[r].n * CHUNK;
        if (a < g_pool[r].base || a >= top) continue;
        uint32_t s = (uint32_t)((a - g_pool[r].base) / CHUNK);
        for (uint32_t j = 0; j < n && s + j < g_pool[r].n; j++)
            if (tst(g_pool[r].first + s + j)) { clr(g_pool[r].first + s + j); g_free++; }
        return;
    }
}

uint32_t hmem_total_blocks(void){ return g_total * (CHUNK / 4096u); }
uint32_t hmem_free_blocks(void) { return g_free  * (CHUNK / 4096u); }
uint32_t hmem_seen_mb(void)     { return (uint32_t)(g_seen_above >> 20); }
int      hmem_is_high(const void *p){ return (uint64_t)(uintptr_t)p >= FOUR_GB; }

void *pmm_alloc_big(uint32_t nblocks)
{
    void *p = hmem_alloc((uint64_t)nblocks * 4096u);
    return p ? p : pmm_alloc_contig(nblocks);
}

void pmm_free_big(void *p, uint32_t nblocks)
{
    if (!p) return;
    if (hmem_is_high(p)) hmem_free(p, (uint64_t)nblocks * 4096u);
    else                 pmm_free_contig(p, nblocks);
}

#else  /* the 32-bit kernel: nothing above 4 GB is reachable */

static uint64_t g_seen_above = 0;
void hmem_note_region(uint64_t base, uint64_t len)
{
    uint64_t top = base + len;
    if (top <= 0x100000000ULL || len == 0) return;
    if (base < 0x100000000ULL) base = 0x100000000ULL;
    g_seen_above += top - base;
}
int      hmem_init(void)               { return 0; }
void    *hmem_alloc(uint64_t bytes)    { (void)bytes; return 0; }
void     hmem_free(void *p, uint64_t b){ (void)p; (void)b; }
uint32_t hmem_total_blocks(void)       { return 0; }
uint32_t hmem_free_blocks(void)        { return 0; }
uint32_t hmem_seen_mb(void)            { return (uint32_t)(g_seen_above >> 20); }
int      hmem_is_high(const void *p)   { (void)p; return 0; }
void    *pmm_alloc_big(uint32_t n)     { return pmm_alloc_contig(n); }
void     pmm_free_big(void *p, uint32_t n){ pmm_free_contig(p, n); }

#endif

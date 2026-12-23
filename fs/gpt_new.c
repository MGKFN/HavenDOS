/* ================================================================
   fs/gpt_new.c -- a partition table for a disk that has nothing on it
   ================================================================
   See include/gpt_new.h for why this is not in fs/gpt_write.c and what it
   refuses.
   ================================================================ */
#include "types.h"
#include "string.h"
#include "gpt_new.h"

/* 21686148-6449-6E6F-744E-656564454649, "Hah!IdontNeedEFI": what GRUB,
   parted and sgdisk (EF02) all call a BIOS boot partition. */
const uint8_t GPT_TYPE_BIOSBOOT[16] = {
    'H','a','h','!','I','d','o','n','t','N','e','e','d','E','F','I'
};

static void gn_st32(uint8_t *p, uint32_t v){ for(int i=0;i<4;i++) p[i] = (uint8_t)(v >> (8*i)); }
static void gn_st64(uint8_t *p, uint64_t v){ for(int i=0;i<8;i++) p[i] = (uint8_t)(v >> (8*i)); }

static int all_zero(const uint8_t *b, int from, int to)
{
    for(int i = from; i < to; i++) if(b[i]) return 0;
    return 1;
}

int gpt_disk_blank(gpt_rd_fn rd, void *ctx, uint64_t n)
{
    uint8_t s[512];
    if(!rd || n < 4ull * GPT_BLANK_SECTORS) return 0;

    if(rd(ctx, 0, s) != 0) return 0;
    if(!all_zero(s, 0, 440)) return 0;             /* boot code, or a boot sector */
    if(!all_zero(s, 446, 510)) return 0;           /* a partition                 */
    if(!(s[510] == 0x55 && s[511] == 0xAA) && !all_zero(s, 440, 512)) return 0;

    for(uint64_t i = 1; i < GPT_BLANK_SECTORS; i++)
        if(rd(ctx, i, s) != 0 || !all_zero(s, 0, 512)) return 0;
    for(uint64_t i = n - GPT_BLANK_SECTORS; i < n; i++)
        if(rd(ctx, i, s) != 0 || !all_zero(s, 0, 512)) return 0;
    return 1;
}

int gpt_create_blank(gpt_rd_fn rd, gpt_wr_fn wr, void *ctx,
                     uint64_t n, const uint8_t guid[16])
{
    static const uint8_t zero[512];
    uint8_t h[512];
    uint32_t ecrc = 0xFFFFFFFFu;

    if(!wr || !guid) return GPTW_E_PARAM;
    if(!gpt_disk_blank(rd, ctx, n)) return GPTW_E_PARAM;

    /* gpt_crc32() takes one buffer, and 16 KB of zeros is not worth having
       for this; the CRC of the 128 empty entries is computed here. */
    for(uint32_t i = 0; i < 128u * 128u; i++)
        for(int k = 0; k < 8; k++)
            ecrc = (ecrc & 1u) ? (ecrc >> 1) ^ 0xEDB88320u : ecrc >> 1;
    ecrc = ~ecrc;

    memcpy(h, zero, 512);
    memcpy(h, "EFI PART", 8);
    gn_st32(h + 8, 0x00010000u);
    gn_st32(h + 12, 92);
    gn_st64(h + 40, GPT_FIRST_USABLE);
    gn_st64(h + 48, n - 34);
    memcpy(h + 56, guid, 16);
    h[56 + 7] = (uint8_t)((h[56 + 7] & 0x0F) | 0x40);      /* version 4 */
    h[56 + 8] = (uint8_t)((h[56 + 8] & 0x3F) | 0x80);
    gn_st32(h + 80, 128);
    gn_st32(h + 84, 128);
    gn_st32(h + 88, ecrc);

    /* the backup first and what the firmware looks at last, as in
       fs/gpt_write.c */
    gn_st64(h + 24, n - 1); gn_st64(h + 32, 1); gn_st64(h + 72, n - 33);
    gn_st32(h + 16, 0);     gn_st32(h + 16, gpt_crc32(h, 92));
    if(wr(ctx, n - 1, h) != 0) return GPTW_E_WRITE;

    gn_st64(h + 24, 1); gn_st64(h + 32, n - 1); gn_st64(h + 72, 2);
    gn_st32(h + 16, 0); gn_st32(h + 16, gpt_crc32(h, 92));
    if(wr(ctx, 1, h) != 0) return GPTW_E_WRITE;

    memcpy(h, zero, 512);
    h[446 + 2] = 0x02;                                      /* CHS 0/0/2 */
    h[446 + 4] = 0xEE;
    h[446 + 5] = h[446 + 6] = h[446 + 7] = 0xFF;
    gn_st32(h + 446 + 8, 1);
    gn_st32(h + 446 + 12, n - 1 > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)(n - 1));
    h[510] = 0x55; h[511] = 0xAA;
    if(wr(ctx, 0, h) != 0) return GPTW_E_WRITE;
    return GPTW_OK;
}

int gpt_unmake_blank(gpt_wr_fn wr, void *ctx, uint64_t n)
{
    static const uint8_t zero[512];
    int ok = 1;
    if(!wr || n < 4ull * GPT_BLANK_SECTORS) return GPTW_E_PARAM;
    for(uint64_t i = 0; i < GPT_BLANK_SECTORS; i++) if(wr(ctx, i, zero) != 0) ok = 0;
    for(uint64_t i = n - 33; i < n; i++)            if(wr(ctx, i, zero) != 0) ok = 0;
    return ok ? GPTW_OK : GPTW_E_WRITE;
}

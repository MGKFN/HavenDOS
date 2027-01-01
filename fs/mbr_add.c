/* ================================================================
   fs/mbr_add.c -- one more partition on an old-style (MBR) disk
   ================================================================
   See include/mbr_add.h for what is written and why there. No screen and
   no driver in here: tests/test_mbradd.c runs it against disks in memory.
   ================================================================ */
#include "types.h"
#include "string.h"
#include "mbr_add.h"
#include "gpt.h"

#define CODE_LEN  440                   /* up to the Windows disk signature */
#define TABLE     446

static const char MARK[17] = "HAVENDOS-BESIDE1";
/* the note in sector 2047 */
#define N_CORE    16                    /* sectors of GRUB                  */
#define N_BOOTCRC 20                    /* of our start code                */
#define N_FIRST   24                    /* the partition                    */
#define N_COUNT   28
#define N_CRC     32                    /* of the 32 bytes before           */

static uint32_t ma_ld32(const uint8_t *p){
    return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static void ma_st32(uint8_t *p, uint32_t v){ for(int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }

static int note_ok(const uint8_t *s){
    return memcmp(s, MARK, 16) == 0 && ma_ld32(s + N_CRC) == gpt_crc32(s, N_CRC);
}
static int has(const uint8_t *s, int n, const char *w){
    int l = (int)strlen(w);
    for(int i = 0; i + l <= n; i++) if(memcmp(s + i, w, (uint32_t)l) == 0) return 1;
    return 0;
}

int mbra_scan(gpt_rd_fn rd, void *ctx, uint64_t disk, mbra_t *t)
{
    uint8_t s[512];
    int i, k;
    if(!rd || !t) return MBRA_E_PARAM;
    memset(t, 0, sizeof *t);
    t->free_slot = t->active = t->ours_slot = -1;
    if(rd(ctx, 0, t->s0) != 0) return MBRA_E_READ;
    if(t->s0[510] != 0x55 || t->s0[511] != 0xAA) return MBRA_E_NOTMBR;
    /* a stick that is one volume from its first sector on: what is where
       the table would be is program code */
    if(memcmp(t->s0 + 3, "NTFS", 4) == 0 || memcmp(t->s0 + 3, "EXFAT", 5) == 0
       || memcmp(t->s0 + 54, "FAT", 3) == 0 || memcmp(t->s0 + 82, "FAT32", 5) == 0)
        return MBRA_E_NOTMBR;
    if(gpt_present(rd, ctx)) return MBRA_E_ODD;

    for(i = 0; i < 4; i++){
        const uint8_t *e = t->s0 + TABLE + i * 16;
        mbra_part_t *p = &t->p[i];
        if(!e[4]){ if(t->free_slot < 0) t->free_slot = i; continue; }
        p->type = e[4]; p->active = e[0] == 0x80;
        p->first = ma_ld32(e + 8); p->count = ma_ld32(e + 12);
        t->n++;
        if(e[0] != 0 && e[0] != 0x80)                     return MBRA_E_ODD;
        if(e[4] == 0xEE)                                  return MBRA_E_ODD;
        if(!p->first || !p->count)                        return MBRA_E_ODD;
        if((uint64_t)p->first + p->count > disk)          return MBRA_E_ODD;
        if(p->active){ if(t->active >= 0) return MBRA_E_ODD; t->active = i; }
        for(k = 0; k < i; k++){
            const mbra_part_t *q = &t->p[k];
            if(q->type && p->first < (uint64_t)q->first + q->count
               && q->first < (uint64_t)p->first + p->count) return MBRA_E_ODD;
        }
    }
    if(!t->n) return MBRA_E_NOTMBR;
    for(i = 0; i < 4; i++) if(t->p[i].type == 0x42) return MBRA_E_DYNAMIC;

    /* ours? The note says which partition, sector 0 whether it is in use */
    if(rd(ctx, MBRA_MARK_LBA, s) != 0) return MBRA_E_READ;
    if(note_ok(s)){
        t->left = 1;
        t->ours = gpt_crc32(t->s0, CODE_LEN) == ma_ld32(s + N_BOOTCRC);
        for(i = 0; i < 4; i++)
            if(t->p[i].type == MBRA_TYPE && t->p[i].first == ma_ld32(s + N_FIRST)
               && t->p[i].count == ma_ld32(s + N_COUNT)) t->ours_slot = i;
    }

    /* what starts from this disk without us */
    {
        const uint8_t *code = t->s0;
        if(t->ours){
            if(rd(ctx, MBRA_SAVED_LBA, s) != 0) return MBRA_E_READ;
            code = s;
        }
        for(i = 0; i < CODE_LEN; i++) if(code[i]) t->starts = 1;
        if(has(code, CODE_LEN, "Missing operating system") && has(code, CODE_LEN, "Invalid partition table"))
            t->windows = t->active >= 0;
        /* Windows' MBR in another language, or another MBR in front of it */
        if(!t->windows && t->starts && t->active >= 0){
            uint8_t b[512];
            if(rd(ctx, t->p[t->active].first, b) != 0) return MBRA_E_READ;
            t->windows = memcmp(b + 3, "NTFS", 4) == 0 && (has(b, 512, "BOOTMGR") || has(b, 512, "NTLDR"));
        }
        if(t->active < 0 && !has(code, CODE_LEN, "GRUB")) t->starts = 0;
    }
    return MBRA_OK;
}

int mbra_gaps(const mbra_t *t, uint64_t disk, gpt_gap_t *out, int max)
{
    uint64_t at = MBRA_FIRST_PART, end;
    int n = 0;
    if(!t || !out || disk < 2ull * MBRA_FIRST_PART) return 0;
    end = disk - 2048u;
    if(end > 0xFFFFFFFFull) end = 0xFFFFFFFFull;      /* 32 bits in the table */
    for(;;){
        /* the partition that starts first from here on */
        uint64_t to = end, next = end;
        int i, found = 0;
        for(i = 0; i < 4; i++){
            const mbra_part_t *p = &t->p[i];
            if(!p->type || (uint64_t)p->first + p->count <= at) continue;
            if(!found || p->first < to){ to = p->first; next = (uint64_t)p->first + p->count; found = 1; }
        }
        if(to > end) to = end;
        at = (at + 2047u) / 2048u * 2048u;
        if(to > at && n < max && (to - at) / 2048u){
            out[n].first_lba = at;
            out[n].sectors   = (to - at) / 2048u * 2048u;
            out[n].last_lba  = at + out[n].sectors - 1;
            n++;
        }
        if(!found || next >= end) return n;
        at = next;
    }
}

int mbra_check(gpt_rd_fn rd, void *ctx, const mbra_t *t)
{
    uint8_t s[512];
    int i, k, ours;
    if(!rd || !t) return MBRA_E_PARAM;
    if(t->free_slot < 0) return MBRA_E_NOSLOT;
    for(i = 0; i < 4; i++){
        if(!t->p[i].type) continue;
        if(t->p[i].first < MBRA_FIRST_PART) return MBRA_E_BOOTAREA;
        if(rd(ctx, t->p[i].first, s) != 0)  return MBRA_E_READ;
        if(memcmp(s + 3, "-FVE-FS-", 8) == 0) return MBRA_E_BITLOCKER;
    }
    if(rd(ctx, MBRA_MARK_LBA, s) != 0) return MBRA_E_READ;
    ours = note_ok(s);
    for(uint32_t l = MBRA_CORE_LBA; !ours && l <= MBRA_MARK_LBA; l++){
        if(rd(ctx, l, s) != 0) return MBRA_E_READ;
        for(k = 0; k < 512; k++) if(s[k]) return MBRA_E_BOOTAREA;
    }
    return MBRA_OK;
}

/* written, and read back the same */
static int put(gpt_rd_fn rd, gpt_wr_fn wr, void *ctx, uint32_t lba, const uint8_t *s)
{
    uint8_t v[512];
    return wr(ctx, lba, s) == 0 && rd(ctx, lba, v) == 0 && memcmp(v, s, 512) == 0;
}
static int put_s0(gpt_rd_fn rd, gpt_wr_fn wr, void *ctx, const uint8_t *now, const uint8_t *old)
{
    if(put(rd, wr, ctx, 0, now)) return MBRA_OK;
    for(int i = 0; i < 3; i++) if(put(rd, wr, ctx, 0, old)) return MBRA_E_WRITE;
    return MBRA_E_BROKEN;
}

int mbra_commit(gpt_rd_fn rd, gpt_wr_fn wr, void *ctx, const mbra_t *t,
                uint32_t first, uint32_t count,
                const uint8_t *boot, const uint8_t *core, uint32_t core_len)
{
    uint8_t s[512], s0[512];
    uint32_t i, n = (core_len + 511u) / 512u;
    int r;
    if(!rd || !wr || !t || !boot || !core || core_len <= 512 || n > MBRA_CORE_MAX) return MBRA_E_PARAM;
    if(first < MBRA_FIRST_PART || !count || first + count < first) return MBRA_E_PARAM;
    for(i = 0; i < 4; i++)
        if(t->p[i].type && first < (uint64_t)t->p[i].first + t->p[i].count
           && t->p[i].first < (uint64_t)first + count) return MBRA_E_PARAM;
    r = mbra_check(rd, ctx, t);
    if(r != MBRA_OK) return r;
    /* the disk this was planned for, still */
    if(rd(ctx, 0, s) != 0) return MBRA_E_READ;
    if(memcmp(s, t->s0, 512) != 0) return MBRA_E_CHANGED;

    /* the new sector 0 */
    memcpy(s0, t->s0, 512);
    memcpy(s0, boot, CODE_LEN);
    memset(s0 + 0x5C, 0, 8);
    ma_st32(s0 + 0x5C, MBRA_CORE_LBA);
    /* as grub-install does for a fixed disk: some BIOSes hand over a wrong
       drive number, and these two bytes skip the check that repairs it */
    if(s0[0x66] == 0xEB) s0[0x66] = s0[0x67] = 0x90;
    {
        uint8_t *e = s0 + TABLE + t->free_slot * 16;
        e[0] = 0;
        e[1] = e[5] = 0xFE; e[2] = e[3] = e[6] = e[7] = 0xFF;   /* "use the LBA" */
        e[4] = MBRA_TYPE;
        ma_st32(e + 8, first); ma_st32(e + 12, count);
    }

    /* the old one. If ours is in it (HavenDOS was here and its partition was
       deleted), the start code to keep is the one saved back then. */
    memcpy(s, t->s0, 512);
    if(t->ours){
        uint8_t o[512];
        if(rd(ctx, MBRA_SAVED_LBA, o) != 0) return MBRA_E_READ;
        memcpy(s, o, CODE_LEN);
    }
    if(t->ours){
        /* our start code is in use while its GRUB is replaced: the old
           start goes back first, so there is no moment without one */
        if(!put(rd, wr, ctx, MBRA_SAVED_LBA, s)) return MBRA_E_WRITE;
        r = put_s0(rd, wr, ctx, s, t->s0);
        if(r != MBRA_OK) return r;
    }

    /* The note goes before everything else that is new, so that an install
       that stops halfway leaves a boot area we know as ours and not one that
       looks like somebody else's. */
    {
        uint8_t m[512];
        memset(m, 0, 512);
        memcpy(m, MARK, 16);
        ma_st32(m + N_CORE, n);
        ma_st32(m + N_BOOTCRC, gpt_crc32(s0, CODE_LEN));
        ma_st32(m + N_FIRST, first); ma_st32(m + N_COUNT, count);
        ma_st32(m + N_CRC, gpt_crc32(m, N_CRC));
        if(!put(rd, wr, ctx, MBRA_MARK_LBA, m)) return MBRA_E_WRITE;
    }
    if(!t->ours && !put(rd, wr, ctx, MBRA_SAVED_LBA, s)) return MBRA_E_WRITE;

    for(i = 0; i < n; i++){
        uint32_t k = core_len - i * 512u;
        memset(s, 0, 512);
        memcpy(s, core + i * 512u, k > 512 ? 512 : k);
        if(i == 0){                       /* where the rest of it is */
            memset(s + 0x1F4, 0, 8);
            ma_st32(s + 0x1F4, MBRA_CORE_LBA + 1);
        }
        if(!put(rd, wr, ctx, MBRA_CORE_LBA + i, s)) return MBRA_E_WRITE;
    }

    /* and now it counts */
    if(rd(ctx, 0, s) != 0) return MBRA_E_READ;
    return put_s0(rd, wr, ctx, s0, s);
}

int mbra_undo(gpt_rd_fn rd, gpt_wr_fn wr, void *ctx, uint64_t disk)
{
    static const uint8_t ma_zero[512];
    mbra_t t;
    uint8_t s[512], s0[512];
    int r = mbra_scan(rd, ctx, disk, &t);
    if(r != MBRA_OK) return r;
    if(!t.ours && t.ours_slot < 0 && !t.left) return MBRA_E_PARAM;
    /* a start code that isn't the one we wrote, but still loads our GRUB */
    if(!t.ours && has(t.s0, CODE_LEN, "GRUB") && ma_ld32(t.s0 + 0x5C) == MBRA_CORE_LBA) return MBRA_E_ODD;

    memcpy(s0, t.s0, 512);
    if(t.ours){
        if(rd(ctx, MBRA_SAVED_LBA, s) != 0) return MBRA_E_READ;
        if(s[510] != 0x55 || s[511] != 0xAA) return MBRA_E_ODD;
        memcpy(s0, s, CODE_LEN);
    }
    if(t.ours_slot >= 0) memset(s0 + TABLE + t.ours_slot * 16, 0, 16);
    if(!wr) return MBRA_OK;
    if(memcmp(s0, t.s0, 512) != 0){
        r = put_s0(rd, wr, ctx, s0, t.s0);
        if(r != MBRA_OK) return r;
    }
    /* Nothing points here any more. The note goes last, and only when the
       rest is really empty: it is how the next try knows this is ours. */
    for(uint32_t l = MBRA_CORE_LBA; l <= MBRA_MARK_LBA; l++)
        if(!put(rd, wr, ctx, l, ma_zero)) return MBRA_E_CLEAN;
    return MBRA_OK;
}

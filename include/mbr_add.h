#pragma once
#include "types.h"
#include "gpt_write.h"      /* gpt_rd_fn, gpt_wr_fn, gpt_gap_t */

/* HavenDOS beside another system on an old-style (MBR) disk (0.9.21.8).
 *
 * Code_viberzz's PC: Windows on an MBR disk with 32 GB made free for
 * HavenDOS. Until now every disk without a GPT was offered one thing only,
 * to be erased.
 *
 * ── WHAT IS WRITTEN OUTSIDE THE NEW PARTITION ─────────────────────────
 *
 *     sectors 1024..      GRUB, at most 1022 sectors
 *     sector  2046        the old sector 0, byte for byte
 *     sector  2047        our note: what is ours, and where
 *     sector  0           GRUB's start code and ONE table entry, LAST
 *
 * 1 to 2047 is the unused megabyte before the first partition. Everything
 * HavenDOS wants there must be zero (or ours from an earlier install), and
 * the first partition must start at 2048 or later; otherwise it is refused.
 * The high half is used because what else lives in that megabyte (other
 * boot loaders, licence keys of old programs) starts from the low end.
 *
 * Sector 0 is ONE write: before it the disk starts as it always did, after
 * it with our menu. The Windows disk signature (bytes 440 to 445), the other
 * three entries and the active flag stay as they were.
 *
 * ── HOW THE OLD SYSTEM STARTS AFTERWARDS ─────────────────────────────
 *
 * The menu hands over to sector 2046, the very start code that ran before.
 * GRUB's core does that by itself when the HavenDOS partition is gone, so
 * somebody who deletes it in Disk Management still has a Windows that starts.
 */
#define MBRA_CORE_LBA    1024u
#define MBRA_SAVED_LBA   2046u
#define MBRA_MARK_LBA    2047u
#define MBRA_CORE_MAX    (MBRA_SAVED_LBA - MBRA_CORE_LBA)
#define MBRA_FIRST_PART  2048u

/* FAT32, LBA, hidden. Windows gives such a partition no drive letter and
   does not mount it. That matters: with Fast Startup, Windows keeps what it
   knows about a mounted volume across a shutdown, and HavenDOS would have
   changed it in between. */
#define MBRA_TYPE        0x1C

#define MBRA_OK            0
#define MBRA_E_READ      (-1)
#define MBRA_E_NOTMBR    (-2)   /* no partition table at sector 0          */
#define MBRA_E_ODD       (-3)   /* a table we do not understand: hands off */
#define MBRA_E_DYNAMIC   (-4)   /* a Windows "dynamic disk"                */
#define MBRA_E_NOSLOT    (-5)   /* all four entries are in use             */
#define MBRA_E_BOOTAREA  (-6)   /* no room, or something else, before 2048 */
#define MBRA_E_BITLOCKER (-7)   /* a changed start asks for the recovery key */
#define MBRA_E_PARAM     (-8)
#define MBRA_E_WRITE     (-9)   /* and sector 0 is as it was               */
#define MBRA_E_CHANGED  (-10)   /* the disk is not what was planned for    */
#define MBRA_E_BROKEN   (-11)   /* sector 0 would not go back either       */
#define MBRA_E_CLEAN    (-12)   /* undo: the old start is back, but the boot
                                   area isn't empty yet. Undo again.       */

typedef struct { uint8_t type, active; uint32_t first, count; } mbra_part_t;
typedef struct {
    mbra_part_t p[4];           /* by slot; type 0 is a free one           */
    int      n, free_slot, active;      /* -1 when there is none           */
    int      windows;           /* Windows is what starts from it          */
    int      starts;            /* something starts from it at all         */
    int      ours;              /* our start code is in sector 0 now       */
    int      ours_slot;         /* the partition we made, -1               */
    int      left;              /* our note is there, whatever else is     */
    uint8_t  s0[512];           /* sector 0 as it was read                 */
} mbra_t;

/* Read and judge the table; nothing is written. MBRA_OK says the table makes
   sense, not that there is room. */
int mbra_scan(gpt_rd_fn rd, void *ctx, uint64_t disk_sectors, mbra_t *t);

/* The free spaces outside every partition, from sector 2048, on whole
   megabytes, in disk order. The last megabyte of the disk stays free. */
int mbra_gaps(const mbra_t *t, uint64_t disk_sectors, gpt_gap_t *out, int max);

/* May HavenDOS be added? Reads the boot area and every partition's first
   sector. */
int mbra_check(gpt_rd_fn rd, void *ctx, const mbra_t *t);

/* Put GRUB in the boot area and then the entry and the start code in sector
   0. `core` goes in with its block list set, `boot` is GRUB's boot.img.
   When anything fails, sector 0 is what it was (or MBRA_E_BROKEN), or, when
   GRUB was still there from an install whose partition is gone, the start
   code from before that one: the old system starts either way. */
int mbra_commit(gpt_rd_fn rd, gpt_wr_fn wr, void *ctx, const mbra_t *t,
                uint32_t first, uint32_t count,
                const uint8_t *boot, const uint8_t *core, uint32_t core_len);

/* The way back: the old start code in sector 0, our entry out of it, then
   the boot area zeroed. Also finishes an undo or an install that stopped
   halfway (`left` alone). MBRA_E_PARAM when there is nothing of ours. wr NULL
   checks only. The data in the partition stays. */
int mbra_undo(gpt_rd_fn rd, gpt_wr_fn wr, void *ctx, uint64_t disk_sectors);

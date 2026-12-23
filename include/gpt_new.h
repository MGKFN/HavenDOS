#pragma once
#include "types.h"
#include "gpt.h"
#include "gpt_write.h"

/* A GPT on a disk that has NOTHING on it (0.9.20.3).
 *
 * include/gpt_write.h says there is no gpt_write_table() and never should
 * be: rewriting a table wholesale is how somebody's disk gets lost. That
 * still holds. This is the one case where there is no table to lose, and it
 * proves that itself, at the lowest level, right before it writes:
 * gpt_create_blank() refuses any disk gpt_disk_blank() does not call blank,
 * whatever its caller believes.
 *
 * Why it exists: the whole-disk installer wrote an MBR and a BIOS GRUB on
 * every disk without a GPT. On the empty disk of a new virtual machine that
 * is an install UEFI cannot start ("No compatible bootloader found").
 */

/* How much of each end has to be zero: the first and the last megabyte.
   Every partition table, and the superblock or boot sector of every
   filesystem, RAID and volume manager we know of, has something there. */
#define GPT_BLANK_SECTORS  2048u

/* The BIOS boot partition: from the first usable sector to the first
   megabyte. GRUB's core.img goes in it, because on a GPT disk there is no
   free space behind the MBR. */
#define GPT_FIRST_USABLE   34u
#define GPT_BIOSBOOT_LAST  2047u
extern const uint8_t GPT_TYPE_BIOSBOOT[16];

/* 1 when both ends read back as zeros; an MBR with a disk signature and an
   EMPTY table still counts. 0 for anything else, a read error included:
   "could not look" is not "nothing there". */
int gpt_disk_blank(gpt_rd_fn rd, void *ctx, uint64_t disk_sectors);

/* An empty 128-entry GPT: the backup header, the primary header, then the
   protective MBR. The entry arrays are zero already -- that was just
   checked. GPTW_OK, GPTW_E_PARAM when the disk is not blank, or
   GPTW_E_WRITE. */
int gpt_create_blank(gpt_rd_fn rd, gpt_wr_fn wr, void *ctx,
                     uint64_t disk_sectors, const uint8_t disk_guid[16]);

/* Take back an install that failed on such a disk: zero both ends, so the
   disk is blank again and the next try starts from the beginning. ONLY for
   a disk gpt_create_blank() was called on in this same install. */
int gpt_unmake_blank(gpt_wr_fn wr, void *ctx, uint64_t disk_sectors);

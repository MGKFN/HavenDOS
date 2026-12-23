/* fs/instsize.c -- how big, and which FAT. See include/install_add.h.
   v0.9.3 "Gaia". No I/O and no state: two answers that both installers,
   both installer screens and tests/test_wholedisk_size.c must agree on,
   so there is one copy of each. */
#include "../include/types.h"
#include "../include/install_add.h"
#include "../include/espmake.h"

#define WHOLE_PART_START 2048ull   /* fs/install.c's PART_START_SECT */

int instadd_fs_for(uint64_t sectors)
{
    /* v0.9.7.8: FAT32 from 64 MB, not from 2048 MB. */
    return sectors >= INSTADD_FAT32_MIN_SECTORS ? 32 : 16;
}

uint32_t havendos_wholedisk_sectors(uint64_t disk_sectors)
{
    uint64_t n;
    if(disk_sectors <= WHOLE_PART_START) return 0;
    n = disk_sectors - WHOLE_PART_START;
    if(n > INSTADD_MAX_SECTORS) n = INSTADD_MAX_SECTORS;
    return (uint32_t)(n / INSTADD_ALIGN * INSTADD_ALIGN);
}

uint32_t havendos_blankdisk_sectors(uint64_t disk_sectors)
{
    /* the first megabyte (table, GRUB for a BIOS), the EFI partition, and
       the 33 sectors of the backup table at the end */
    uint64_t from = WHOLE_PART_START + (uint64_t)ESPMK_WANT_MB * 2048ull, n;
    if(disk_sectors < INSTADD_BLANK_MIN) return 0;
    n = disk_sectors - 33ull - from;
    if(n > INSTADD_MAX_SECTORS) n = INSTADD_MAX_SECTORS;
    return (uint32_t)(n / INSTADD_ALIGN * INSTADD_ALIGN);
}

/* ================================================================
   include/install_add.h -- installing WITHOUT replacing anything
   ================================================================
   havendos_install_to_drive() takes a whole disk. Its first act is to
   zero LBA 0..63 and the last 33 sectors, which on a GPT disk is the
   primary header, the entry array and the backup header -- the entire
   partition table, both copies. That is why it refuses a GPT disk
   outright (-14): on a dual-boot machine those sectors are somebody
   else's operating system.

   This is the other installer. It adds a partition to a table that
   already exists and writes nothing else outside it. The guarantee it
   is built to make, and the one worth stating in exactly these terms:

       OUTSIDE the new partition, FOUR SECTORS are written. Their
       absolute LBAs are in the report below, before anything is
       written, and they are the two GPT headers and the one sector of
       each entry array that holds the new entry. No other sector
       outside the new partition is read-modify-written, zeroed, or
       touched in any way.

       INSIDE the new partition, everything is written -- it is free
       space, which is the point.

       ON THE EFI SYSTEM PARTITION, files are added beside the ones
       already there. Nothing is deleted. Nothing is overwritten
       without a copy being taken first. See include/esp.h.

   A dry run performs every check, fills in the whole report, and
   cannot write: the write function handed to fs/gpt_write.c is NULL
   and every other write is gated at one place. The preview and the
   real thing are the same code path, which is the only way the
   preview is worth reading.
   ================================================================ */
#ifndef INSTALL_ADD_H
#define INSTALL_ADD_H
#include "types.h"
#include "fat16fmt.h"
#include "fat32fmt.h"
#include "esp.h"
#include "gpt_write.h"   /* gpt_gap_t, v0.9.7.9 */

/* Partitions are aligned to this, in sectors: 1 MB, which is what every
   partitioning tool made since about 2010 uses. An unaligned partition
   works and is slower on every SSD, and looks wrong in Windows' own disk
   manager, which is its own kind of alarming. */
#define INSTADD_ALIGN   2048u

/* The largest FAT16 volume, in sectors. FAT16 with 32 KB clusters tops
   out just under 2 GB; see include/fat16fmt.h for why 64 KB clusters are
   not used to reach further. Until v0.9.3 this was also the largest
   volume either installer would make.

   v0.9.3 "Gaia": it is now the BOUNDARY. A partition up to this size is
   FAT16, exactly as before; a larger one is FAT32. See instadd_fs_for(). */
#define INSTADD_FAT16_MAX_SECTORS  4192256u      /* 2047 MB */

/* v0.9.7.8: the smallest partition that is made FAT32. Kyan, 24 Nov: a
   2000 MiB partition should be FAT32, not FAT16. Every new install from
   64 MB up is FAT32 now; FAT16 is only for the 16-63 MB a tiny disk or
   gap leaves. 64 MB, not FAT32's bare minimum of about 33 MB, so the
   volume is never within a few clusters of the 65,525 FAT32 needs --
   at 64 MB with 512-byte clusters it has about 130,000. FAT16 volumes
   already installed keep working; `migrate` moves one to FAT32. */
#define INSTADD_FAT32_MIN_SECTORS  131072u       /* 64 MB */

/* The largest volume either installer makes, in sectors: 32 GB.

   Why there is a cap at all, now that FAT32 could go to 2 TB:
     - 32 GB is the largest FAT32 volume Windows' own format will make, so
       it is the size every tool on a dual-boot machine expects to see;
     - the formatter writes both FATs a sector at a time. At 32 GB that is
       32 thousand writes; at 512 GB it would be half a million, and an
       installer that sits for minutes on "Formatting" is one people pull
       the power on;
     - and the free space is the user's. A gap larger than this is not
       refused -- this much is taken from the start of it and the rest is
       left free, for Linux or for later. */
#define INSTADD_MAX_SECTORS  67108864u     /* 32 GB */

/* And the smallest. FAT16 needs 4085 clusters to be FAT16 at all, and the
   kernel is well over a megabyte. */
#define INSTADD_MIN_SECTORS  32768u        /* 16 MB */

typedef struct {
    int      plan_ok;          /* a complete plan was formed             */
    int      disk;

    /* the partition that would be created */
    uint64_t part_first;       /* absolute LBA, aligned                  */
    uint64_t part_last;        /* absolute LBA, inclusive                */
    uint64_t part_sectors;
    int      gpt_entry;        /* which entry slot it would claim        */

    /* the gap it was taken from, which may be larger */
    uint64_t gap_first, gap_last, gap_sectors;

    /* the volume inside it. fs_type says which geometry is the real
       one; the other is zero. Bytes are 64-bit since v0.9.3, because a
       32 GB volume's free space does not fit in 32. */
    int          fs_type;      /* 16 or 32                               */
    fat16_geom_t geom;         /* when fs_type == 16                     */
    fat32_geom_t geom32;       /* when fs_type == 32                     */
    uint32_t vol_cluster_bytes;
    uint64_t vol_free_bytes;   /* what the volume would hold             */
    uint64_t vol_need_bytes;   /* what we would put in it                */

    /* THE SECTORS OUTSIDE THE NEW PARTITION THAT WOULD BE WRITTEN.
       Four, always, in the order fs/gpt_write.c writes them: backup
       entries, backup header, primary entries, primary header. */
    uint64_t outside[4];
    int      n_outside;

    /* the EFI System Partition */
    int          esp_rc;       /* ESP_OK, or why not                     */
    esp_report_t esp;

    /* ── v0.8.8.8: WE MAY HAVE TO MAKE THE ESP OURSELVES ──────────
       Until now the install required an EFI System Partition that
       already existed, which in practice meant it required Windows.
       On a disk with none, esp_find() returned ESP_E_NOESP and the
       install stopped.

       When there is no ESP, one is carved off the FRONT of the same
       gap HavenDOS is going into and the HavenDOS partition starts
       after it. These fields say whether that happened and where, so
       the preview can show it before anything is written -- a person
       about to have their partition table changed should see both
       partitions, not one. */
    int          esp_created;      /* we made it, it was not there    */
    uint64_t     esp_new_first;    /* ...here                          */
    uint64_t     esp_new_sectors;
    int          esp_new_entry;    /* its GPT entry index              */
    int          espmk_rc;         /* ESPMK_OK, or why not             */

    /* What else lives on this disk, from espmk_survey(). Reported so
       the installer can say "this disk has Windows on it" out loud
       rather than the person finding out afterwards. */
    int          disk_has_windows;
    int          disk_has_linux;
    int          disk_n_unused;    /* unknown, empty partitions seen   */

    uint32_t kernel_bytes;
    int      image_from_system;   /* v0.9.4: copied from /boot, not embedded */

    /* v0.9.21.8: an old-style (MBR) disk, see include/mbr_add.h. There is
       no EFI partition in this, so everything about one stays 0. `outside`
       is sector 0; the boot area is in area_first and area_last. */
    int      mbr;
    int      mbr_slot;            /* 0 to 3                               */
    int      mbr_windows;         /* Windows starts from this disk        */
    int      mbr_starts;          /* something does                       */
    int      mbr_others;          /* partitions that are not HavenDOS's   */
    uint32_t area_first, area_last;
} inst_add_t;

#define INSTADD_OK            0
#define INSTADD_E_DISK      (-1)   /* no such disk                        */
#define INSTADD_E_NOGPT     (-2)   /* no GPT -- use the whole-disk path   */
#define INSTADD_E_NOSPACE   (-3)   /* no unallocated gap big enough       */
#define INSTADD_E_TOOSMALL  (-4)   /* the gap is under INSTADD_MIN_SECTORS*/
#define INSTADD_E_GEOM      (-5)   /* no FAT16 geometry fits it           */
#define INSTADD_E_ENTRY     (-6)   /* every GPT entry slot is in use      */
#define INSTADD_E_GPTWRITE  (-7)   /* the table write failed              */
#define INSTADD_E_FORMAT    (-8)   /* the format failed                   */
#define INSTADD_E_FILES     (-9)   /* a file write failed                 */
#define INSTADD_E_ESP      (-10)   /* the ESP step failed; see esp_rc     */
#define INSTADD_E_NOIMAGE  (-11)   /* this kernel carries no kernel image */
#define INSTADD_E_READONLY (-12)   /* no write path to this disk (NVMe)   */
#define INSTADD_E_LIVE     (-13)   /* a live session may preview, not write */
#define INSTADD_E_VERIFY   (-14)   /* written, read back, did not match   */
#define INSTADD_E_VOLSPACE (-15)   /* the volume cannot hold the kernel   */
/* A HavenDOS partition is already on this disk.
   
   This used to come out as INSTADD_E_NOSPACE, because after a successful
   install the gap really is gone -- and "no free space on this disk --
   shrink a partition in Windows first" is a true sentence that reads like
   the disk has been damaged. It sent someone looking for a fault in a
   machine that had just worked. The specific answer is the useful one. */
#define INSTADD_E_ALREADY  (-16)

/* v0.8.8.8. The disk has no EFI System Partition and one could not
   be made -- distinct from INSTADD_E_ESP, which means an ESP exists
   and the install into it was refused. Two different problems with
   two different answers, so two codes. */
#define INSTADD_E_ESPMAKE  (-17)
/* v0.9.4: an installed system is installing, and this is its own disk. */
#define INSTADD_E_SELF     (-18)
/* v0.9.21.8: an MBR disk HavenDOS can't be added to, and why */
#define INSTADD_E_MBR_ODD       (-19)   /* a table we don't understand     */
#define INSTADD_E_MBR_SLOTS     (-20)   /* four partitions already         */
#define INSTADD_E_MBR_AREA      (-21)   /* no room before the first one    */
#define INSTADD_E_MBR_DYNAMIC   (-22)   /* a Windows dynamic disk          */
#define INSTADD_E_MBR_BITLOCKER (-23)
#define INSTADD_E_MBR_WRITE     (-24)   /* failed; sector 0 is as it was   */
#define INSTADD_E_MBR_BROKEN    (-25)   /* failed; sector 0 may not be     */

/* v0.9.4 "Prometheus": where the kernel an install writes comes from.
   EMBEDDED is the image the ISO's kernel carries; SYSTEM is the running
   system's own /boot/havendos.elf, read through fs/sysvol.c. See
   fs/install.c. */
#define HAVENDOS_IMG_NONE      0
#define HAVENDOS_IMG_EMBEDDED  1
#define HAVENDOS_IMG_SYSTEM    2
int  havendos_install_image_source(void);
int  havendos_install_image_available(void);
void havendos_install_image_release(void);   /* the SYSTEM copy's memory */
int  havendos_install_target_is_self(int disk);

/* dry_run != 0: every check, the whole report, not one byte written.
   rep may not be NULL -- the report is the deliverable, not a courtesy. */
/* Is a HavenDOS partition already on this disk? Returns its entry index,
   or -1. Used by the installer and by the drive picker, which shows it as
   information rather than as a refusal. */
int havendos_find_existing(int disk);

/* v0.9.3: 16 or 32 -- the filesystem a partition of this many sectors
   gets. The one place the boundary is decided; both installers and the
   preview ask it. */
int      instadd_fs_for(uint64_t sectors);

/* v0.9.3: the size of the partition the WHOLE-DISK installer makes on a
   disk of this many sectors -- everything after the first megabyte, up to
   INSTADD_MAX_SECTORS, in whole megabytes. 0 if the disk is too small to
   hold a partition at all. Exposed so tests/test_wholedisk_size.c tests
   the function the installer calls instead of a copy of it. */
uint32_t havendos_wholedisk_sectors(uint64_t disk_sectors);

/* v0.9.20.3: a disk with NOTHING on it gets a GPT instead: a BIOS boot
   partition, an EFI partition and HavenDOS, so it starts both ways
   (fs/install.c, install_blank()). This is the size HavenDOS gets there,
   and 0 for a disk under INSTADD_BLANK_MIN, which is installed the old way.
   Any disk with something on it is installed exactly as before. */
#define INSTADD_BLANK_MIN  (512ull * 2048ull)
uint32_t havendos_blankdisk_sectors(uint64_t disk_sectors);
/* 1 when havendos_install_to_drive() would do that. Reads the first and the
   last megabyte, so ask once, not on every redraw. */
int      havendos_install_blank(int disk);

/* v0.9.21.8: also takes a disk with an MBR and partitions on it, and says so
   in rep->mbr. INSTADD_E_NOGPT is left for a disk with no table at all. */
int havendos_install_additive(int disk, int dry_run, inst_add_t *rep,
                              void (*cb)(int,int,const char*));

/* v0.9.7.9: which free space. With none set (0) the install takes the
   SMALLEST free space that fits -- it used to take the first one on the
   disk, which on Kyan's laptop was 34 GB meant for macOS. The wizard lists
   them (havendos_install_gaps, disk order, those big enough to hold an
   install) and asks whenever there is more than one. */
void     havendos_install_set_gap(uint64_t first_lba);
uint64_t havendos_install_get_gap(void);
int      havendos_install_gaps(int disk, gpt_gap_t *out, int max);

const char *havendos_install_add_strerror(int code);

/* The same codes, at most 30 characters, for the Notes column of the drive
   picker -- which begins at column 42 of an 80-column screen. The long
   forms run to 72 characters and would be written off the edge, so there
   are two sets rather than one set that happens to fit the narrower place.
   tools/check_screen_width.py is what noticed. */
#define INSTADD_SHORT_MAX 30
const char *havendos_install_add_shortstr(int code);
/* v0.9.21.8: and what the person can do about it, in one or two sentences */
const char *havendos_install_add_todo(int code);

/* v0.9.6, for fs/migrate.c: the serial an install at `first` gets, and a
   FAT32 HavenDOS volume (kernel, menu, marker) formatted at a range that
   is ALREADY a partition. Touches neither the table nor the ESP. */
uint32_t havendos_vol_serial(uint64_t first);
int      havendos_install_volume32(int disk, uint64_t first, uint64_t sectors,
                                   uint32_t serial, const char *part_cfg);

#endif /* INSTALL_ADD_H */

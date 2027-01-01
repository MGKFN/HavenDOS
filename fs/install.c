/*
 * install.c — HavenDOS v0.7.4 installer backend (revised)
 *
 * Bug fixes in this revision:
 *
 * BUG 1 — "One boot" black screen:
 *   core.img's diskboot.img (first 512 bytes) has a blocklist that
 *   says "load my remaining sectors starting from LBA 0, count 296".
 *   We write core.img to sectors 1..297 of the target disk, but the
 *   blocklist still says LBA 0 — so on the second boot GRUB loads the
 *   MBR instead of core.img and produces a black screen.  The first
 *   boot worked because GRUB was still running from the ISO.
 *   FIX: Patch core.img bytes [0x1F8..0x1FB] to 0x01,0x00,0x00,0x00
 *   (LBA = 1) before writing to disk.
 *
 * BUG 2 — USB drive targeted instead of SATA:
 *   ATA probe hits Pri Master first.  On a PC booted from USB, the USB
 *   device appears as Pri Master.  The 128GB SATA SSD appears as Sec
 *   Master or on a different controller.  The picker now shows ALL
 *   drives with their sector counts and never auto-selects; the user
 *   must always confirm.  Drives under 64MB are labelled "TOO SMALL".
 *
 * BUG 3 — EFI partition mistaken for whole disk:
 *   On a GPT-formatted disk the MBR has a protective entry (type 0xEE)
 *   and GPT partition 1 is typically a 1GB EFI partition.  Our installer
 *   was reading the existing partition table entry sizes instead of using
 *   the full disk sector count from IDENTIFY.  FIX: always overwrite the
 *   entire first 2048 sectors (pre-partition area) including the GPT
 *   header at LBA 1, and write a fresh MBR with our own partition table.
 *   The partition size is always computed from the full disk sector count.
 *
 * BUG 4 — verify false positive:
 *   Old verify read back the MBR we just wrote and checked the type byte
 *   we set ourselves — always passed.  New verify reads sector 1 (core.img
 *   start), checks the patched LBA bytes, and reads the FAT BPB signature
 *   at PART_START_SECT to confirm the partition is actually readable.
 */

#include "../include/types.h"
#include "version.h"
#include "../include/string.h"
#include "../include/vga.h"

/* ── Unified disk API (provided by iso_installer.c) ─────────────── */
extern int      inst_disk_count(void);
extern int      inst_disk_read(int idx, uint64_t lba, uint8_t *buf);
extern int      inst_disk_write(int idx, uint64_t lba, const uint8_t *buf);
extern uint64_t inst_disk_sectors(int idx);

/* ── Partition constants ─────────────────────────────────────────── */
#define PART_START_SECT  2048ULL
#define BYTES_PER_SECT   512

/* The FAT16 geometry used to live here as five fixed macros, of which
   BPB_SECTS_FAT 128 was simply wrong for any partition over about 64 MB:
   the BPB was given the partition's real sector count while the FAT stayed
   65536 bytes, so a 1 GB partition claimed 524,215 clusters in a table
   that addresses 32,766. fsck.vfat refuses such a volume outright --
   "Too many clusters (524215) for FAT16 filesystem" -- and Windows offers
   to reformat it. It went unnoticed because a fresh install touches a few
   hundred clusters at the very start, so nothing ever reaches the part of
   the FAT that is not there.
   
   include/fat16fmt.h computes it instead, from the partition size, and
   tests/test_fat16fmt.c has fsck.vfat confirm the result at sixteen
   sizes. Both install paths use the same computation, so neither can be
   fixed without the other. */
#include "fat16fmt.h"
#include "gpt_write.h"
#include "gpt_new.h"
#include "mbr_add.h"
#include "esp.h"
#include "espmake.h"
#include "install_add.h"
#include "fat32fmt.h"
#include "fat32.h"

#define FAT_EOF          0xFFF8
#define ATTR_DIRECTORY   0x10
#define ATTR_ARCHIVE     0x20

/* ── GRUB disk-boot embedding ────────────────────────────────────────
   grub_disk_embed.h is built with grub-mkimage --format=i386-pc with
   modules: biosdisk part_msdos fat multiboot search search_fs_file
   search_label normal echo.
   This is DIFFERENT from grub_embed.h which is the CD-boot version
   produced by grub-mkrescue. The CD version has its prefix baked in
   as (cd) and lacks biosdisk — it cannot boot from a hard disk.      */
#ifdef HAVE_GRUB_EMBED
#include "../include/grub_disk_embed.h"
/* v0.9.20.3: the same for a GPT disk, prefix (,gpt3) -- see install_blank() */
#include "../include/grub_gpt_embed.h"
/* v0.9.21.8: and for an MBR disk shared with another system */
#include "../include/grub_beside_embed.h"
#define GRUB_AVAILABLE 1
#else
static const uint8_t  grub_gpt_core_img[]    = {0};
static const uint32_t grub_gpt_core_img_size = 0;
static const uint8_t  grub_beside_core_img[]    = {0};
static const uint32_t grub_beside_core_img_size = 0;
#define GRUB_AVAILABLE 0
static const uint8_t  grub_boot_img[]    = {0};
static const uint32_t grub_boot_img_size = 0;
static const uint8_t  grub_core_img[]    = {0};
static const uint32_t grub_core_img_size = 0;
#endif

/* ── Kernel ELF embedding ────────────────────────────────────────── */
/* INSTALL_KERNEL_PROVIDED lets a test supply its own image instead of the
   real 1.3 MB one, the same seam fs/esp.c has for the UEFI loader
   (ESP_LOADER_PROVIDED). Without it tests/test_installadd.c would have to
   either build a GRUB image or accept INSTADD_E_NOIMAGE and test nothing,
   and a suite that cannot reach the code is the suite that reported
   74/74 while eight of sixteen injected ESP bugs walked through it. */
#ifdef INSTALL_KERNEL_PROVIDED
#define KERNEL_ELF_AVAILABLE 1
#elif defined(HAVE_KERNEL_ELF) && defined(__x86_64__)
/* the 64-bit beta installs its own pass-1 kernel (Makefile.x64) */
#include "../build64/kernel_elf.h"
#define KERNEL_ELF_AVAILABLE 1
#elif defined(HAVE_KERNEL_ELF)
#include "../include/kernel_elf.h"
#define KERNEL_ELF_AVAILABLE 1
#else
#define KERNEL_ELF_AVAILABLE 0
static const __attribute__((unused)) uint8_t  kernel_elf_data[] = {0};
static const __attribute__((unused)) uint32_t kernel_elf_size   = 0;
#endif

/* ── Per-install state ───────────────────────────────────────────── */
static int      s_disk;
static uint16_t s_next_cluster;

/* Where the partition begins on the disk, and the geometry of the volume
   inside it. Both were compile-time constants until the additive installer
   arrived: a whole-disk install always starts at sector 2048, but a
   partition placed in a GPT gap starts wherever the gap is. Everything
   below addresses the volume relative to s_part_lba, so there is exactly
   one place that knows the absolute number. */
static uint64_t     s_part_lba = PART_START_SECT;
static fat16_geom_t s_geom;
static uint32_t     s_whole_sectors;  /* whole-disk partition, capped */

/* ── v0.9.3 "Gaia": THE VOLUME IS FAT16 OR FAT32 ─────────────────────
   Every install before this one made FAT16, and FAT16 ends at 65524
   clusters of 32 KB: 2047 MB. A 512 GB laptop got a 2 GB HavenDOS and
   510 GB nobody could use from it.

   Up to 2047 MB nothing changes -- FAT16, the same bytes as before, so
   every small-disk test and every machine already installed is exactly
   what it was. Above it the volume is FAT32, made by fs/fat32fmt.c (the
   formatter that has been making ESPs since 0.8.8.8) and FILLED BY
   fs/fat32.c, the driver the system then mounts it with. The installer
   does not get a third FAT writer of its own: the FAT16 path's hand-rolled
   uint16_t cluster writer is why that path needed its own tests, and the
   FAT32 path is the same code that will read the files back.

   s_fs32 is decided once per install, by instadd_fs_for(), from the size
   of the partition -- the ONLY input, so the preview, the whole-disk path
   and the additive path cannot disagree about it. */
static int          s_fs32;
static fat32_geom_t s_geom32;
static uint64_t     s_vol_sectors;    /* the volume's size, for the bound */

/* instadd_fs_for() and havendos_wholedisk_sectors() are in fs/instsize.c:
   pure arithmetic, so tests/test_wholedisk_size.c links the functions
   this file calls rather than a copy of them -- which is what it did
   until 0.9.3, and why the copy and the installer could have drifted. */

/* Geometry for a volume of `sectors`, of whichever type that size gets. */
static int vol_plan(uint32_t sectors)
{
    memset(&s_geom,   0, sizeof s_geom);
    memset(&s_geom32, 0, sizeof s_geom32);
    s_vol_sectors = sectors;
    s_fs32 = (instadd_fs_for(sectors) == 32);
    return s_fs32 ? fat32_geom(sectors, &s_geom32)
                  : fat16_geom(sectors, &s_geom);
}
static uint64_t vol_cluster_bytes(void)
{
    return (uint64_t)(s_fs32 ? s_geom32.sects_per_clust
                             : s_geom.sects_per_clust) * 512u;
}
static uint64_t vol_data_clusters(void)
{
    return s_fs32 ? s_geom32.clusters : s_geom.clusters;
}

/* The serial number. Derived from where the volume is, not from a clock:
   the same install onto the same gap produces the same bytes, which is what
   lets the suites compare against fixtures. XOR'd so it is not the ESP's,
   which fs/espmake.c derives from ITS start with the same multiplier. */
/* What step 8 reads back: the filesystem-type string where the type
   that was made puts it, and the label the GRUB menu searches for. */
static int vol_bpb_ok(const uint8_t *b)
{
    if(b[510]!=0x55 || b[511]!=0xAA) return 0;
    if(s_fs32)
        return memcmp(b+82,"FAT32   ",8)==0 && memcmp(b+71,"HAVENDOS   ",11)==0;
    return b[54]=='F' && b[55]=='A' && b[56]=='T';
}

static uint32_t vol_serial(uint64_t first)
{
    return (uint32_t)(first * 2654435761ull) ^ 0x48415645u;   /* "HAVE" */
}

/* Progress callback for long writes (set before write_file, cleared after) */
static void   (*s_progress_cb)(int,int,const char*) = 0;
static int      s_progress_step  = 0;
static int      s_progress_total = 0;
static const char *s_progress_label = "";

/* ── I/O helpers ─────────────────────────────────────────────────── */
static int inst_rd(uint32_t part_lba, uint8_t *buf){
    return inst_disk_read(s_disk, s_part_lba + part_lba, buf);
}
static int inst_wr(uint32_t part_lba, const uint8_t *buf){
    return inst_disk_write(s_disk, s_part_lba + part_lba, buf);
}
/* fat16_format() writes through the same two functions, so the formatter
   cannot reach a sector the rest of the installer cannot. */
static int inst_fmt_wr(void *ctx, uint32_t part_lba, const uint8_t *buf){
    (void)ctx; return inst_wr(part_lba, buf);
}
static uint32_t clust_lba(uint16_t c){
    return s_geom.data_start
         + ((uint32_t)(c - 2) * (uint32_t)s_geom.sects_per_clust);
}

/* ── FAT manipulation ────────────────────────────────────────────── */
/* inst_fat_set, not fat_set: fs/fat32.c has a fat_set of its own and
   tests/test_installadd.c compiles both into one translation unit. */
static int inst_fat_set(uint16_t cluster, uint16_t val){
    uint32_t byte_off  = (uint32_t)cluster * 2;
    uint32_t sect_off  = byte_off / BYTES_PER_SECT;
    uint32_t byte_in_s = byte_off % BYTES_PER_SECT;
    uint8_t buf[512];
    if(cluster > s_geom.clusters + 1u) return 0;   /* off the end of the FAT */
    if(!inst_rd(s_geom.fat1_start + sect_off, buf)) return 0;
    buf[byte_in_s]   = val & 0xFF;
    buf[byte_in_s+1] = (val >> 8) & 0xFF;
    if(!inst_wr(s_geom.fat1_start + sect_off, buf)) return 0;
    if(!inst_rd(s_geom.fat2_start + sect_off, buf)) return 0;
    buf[byte_in_s]   = val & 0xFF;
    buf[byte_in_s+1] = (val >> 8) & 0xFF;
    if(!inst_wr(s_geom.fat2_start + sect_off, buf)) return 0;
    return 1;
}
static uint16_t alloc_cluster(void){
    uint16_t c = s_next_cluster++;
    if(!inst_fat_set(c, FAT_EOF)) return 0;
    return c;
}
static int chain_cluster(uint16_t prev, uint16_t next){
    return inst_fat_set(prev, next);
}

/* ── Directory entry writer ──────────────────────────────────────── */
static int write_dirent(uint16_t dir_cluster,
                         const char *name8, const char *ext3,
                         uint8_t attr, uint16_t first_cluster,
                         uint32_t file_size)
{
    uint8_t buf[512];
    if(dir_cluster == 0){
        for(uint32_t s = 0; s < s_geom.root_sects; s++){
            if(!inst_rd(s_geom.root_start + s, buf)) return 0;
            for(int i = 0; i < 512; i += 32){
                if(buf[i] == 0x00 || (uint8_t)buf[i] == 0xE5){
                    memset(buf+i,0,32);
                    memcpy(buf+i,    name8,8);
                    memcpy(buf+i+8,  ext3, 3);
                    buf[i+11]=attr;
                    buf[i+26]=(uint8_t)(first_cluster&0xFF);
                    buf[i+27]=(uint8_t)((first_cluster>>8)&0xFF);
                    buf[i+28]=(uint8_t)(file_size&0xFF);
                    buf[i+29]=(uint8_t)((file_size>>8)&0xFF);
                    buf[i+30]=(uint8_t)((file_size>>16)&0xFF);
                    buf[i+31]=(uint8_t)((file_size>>24)&0xFF);
                    return inst_wr(s_geom.root_start+s,buf);
                }
            }
        }
        return 0;
    } else {
        uint32_t lba=clust_lba(dir_cluster);
        for(int sp=0;sp<(int)s_geom.sects_per_clust;sp++){
            if(!inst_rd(lba+sp,buf)) return 0;
            for(int i=0;i<512;i+=32){
                if(buf[i]==0x00||(uint8_t)buf[i]==0xE5){
                    memset(buf+i,0,32);
                    memcpy(buf+i,   name8,8);
                    memcpy(buf+i+8, ext3, 3);
                    buf[i+11]=attr;
                    buf[i+26]=(uint8_t)(first_cluster&0xFF);
                    buf[i+27]=(uint8_t)((first_cluster>>8)&0xFF);
                    buf[i+28]=(uint8_t)(file_size&0xFF);
                    buf[i+29]=(uint8_t)((file_size>>8)&0xFF);
                    buf[i+30]=(uint8_t)((file_size>>16)&0xFF);
                    buf[i+31]=(uint8_t)((file_size>>24)&0xFF);
                    return inst_wr(lba+sp,buf);
                }
            }
        }
        return 0;
    }
}

/* ── Create subdirectory ─────────────────────────────────────────── */
static uint16_t make_dir(uint16_t parent_cluster,
                          const char *name8, uint16_t parent_first)
{
    uint16_t c=alloc_cluster(); if(!c) return 0;
    uint8_t zeros[512]; memset(zeros,0,512);
    uint32_t lba=clust_lba(c);
    for(int sp=0;sp<(int)s_geom.sects_per_clust;sp++)
        if(!inst_wr(lba+sp,zeros)) return 0;
    if(!write_dirent(c,".       ","   ",ATTR_DIRECTORY,c,0)) return 0;
    if(!write_dirent(c,"..      ","   ",ATTR_DIRECTORY,parent_first,0)) return 0;
    if(!write_dirent(parent_cluster,name8,"   ",ATTR_DIRECTORY,c,0)) return 0;
    return c;
}

/* ── Write file into directory ───────────────────────────────────── */
static int write_file(uint16_t dir_cluster,
                       const char *name8, const char *ext3,
                       const uint8_t *data, uint32_t size)
{
    if(size==0) return 0;
    uint32_t remaining=size, offset=0;
    uint16_t first_c=0, prev_c=0;
    uint32_t cbytes=(uint32_t)s_geom.sects_per_clust*512u;
    uint32_t total_clusters=(size+cbytes-1)/cbytes;
    uint32_t done_clusters=0;
    while(remaining>0){
        uint16_t c=alloc_cluster(); if(!c) return 0;
        if(first_c==0) first_c=c;
        if(prev_c!=0) if(!chain_cluster(prev_c,c)) return 0;
        uint32_t lba=clust_lba(c);
        for(int sp=0;sp<(int)s_geom.sects_per_clust&&remaining>0;sp++){
            uint8_t sect[512];
            uint32_t chunk=remaining>512?512:remaining;
            memset(sect,0,512);
            memcpy(sect,data+offset,chunk);
            if(!inst_wr(lba+sp,sect)) return 0;
            offset+=chunk; remaining-=chunk;
        }
        prev_c=c;
        done_clusters++;
        /* Fire progress callback every 16 clusters (~32KB) so the
           UI doesn't appear frozen during the ~540KB kernel copy. */
        if(s_progress_cb && (done_clusters&15)==0){
            int pct=(int)(done_clusters*100/total_clusters);
            /* Reuse step/total from caller; synthesise a sub-percent msg */
            s_progress_cb(s_progress_step*100+pct,
                          s_progress_total*100,
                          s_progress_label);
        }
    }
    return write_dirent(dir_cluster,name8,ext3,ATTR_ARCHIVE,first_c,size);
}

/* ── filling a FAT32 volume, through fs/fat32.c (v0.9.3) ─────────────
   Disk-absolute callbacks, because that is what fat32_mount_dev() hands
   its I/O. The write one carries the bound the FAT16 path gets from
   addressing everything relative to s_part_lba: a sector outside the
   volume being installed is refused here, below the driver, so no bug in
   the driver's allocator can reach the partition table, the ESP or
   anybody else's partition. Not expected to fire; there so that if it
   ever must, it is a failed install and not a damaged disk. */
static int v32_rd(void *ctx, uint64_t lba, uint8_t *buf)
{
    (void)ctx; return inst_disk_read(s_disk, lba, buf);
}
static int v32_wr(void *ctx, uint64_t lba, const uint8_t *buf)
{
    (void)ctx;
    if(lba < s_part_lba || lba >= s_part_lba + s_vol_sectors) return 0;
    return inst_disk_write(s_disk, lba, buf);
}
/* Mounting the new volume parks a FAT32 system volume, if this is an
   installed HavenDOS installing again, and closing brings it back -- see
   "THE SYSTEM VOLUME IS PARKED" in fs/fat32.c. */
static int  v32_open(void)  { return fat32_mount_dev(v32_rd, v32_wr, 0, s_part_lba); }
static void v32_close(void) { fat32_unmount(); }

/* fat32_write() returns 1, not a byte count; fat16's returns the count.
   One spelling of "did it work" for this file. */
static int v32_put(const char *path, const void *data, uint32_t len)
{
    return fat32_write(path, (const char *)data, len) == 1
        && fat32_file_size(path) == len;
}

/* ── MBR partition entry ─────────────────────────────────────────── */
static void build_part_entry(uint8_t *e, uint8_t status, uint8_t type,
                              uint32_t lba_start, uint32_t lba_count)
{
    e[0]=status;
    e[1]=0xFE; e[2]=0xFF; e[3]=0xFF;   /* CHS start — max (LBA mode) */
    e[4]=type;                           /* 0x0E FAT16 LBA, 0x0C FAT32 LBA */
    e[5]=0xFE; e[6]=0xFF; e[7]=0xFF;   /* CHS end   — max (LBA mode) */
    e[8] =(uint8_t)(lba_start        &0xFF);
    e[9] =(uint8_t)((lba_start>> 8)  &0xFF);
    e[10]=(uint8_t)((lba_start>>16)  &0xFF);
    e[11]=(uint8_t)((lba_start>>24)  &0xFF);
    e[12]=(uint8_t)(lba_count        &0xFF);
    e[13]=(uint8_t)((lba_count>> 8)  &0xFF);
    e[14]=(uint8_t)((lba_count>>16)  &0xFF);
    e[15]=(uint8_t)((lba_count>>24)  &0xFF);
}

/* ── WHERE THE KERNEL TO INSTALL COMES FROM (v0.9.4 "Prometheus") ──────
 *
 * Until 0.9.4 only the ISO's kernel could install. The build is two-pass:
 * pass 1 produces a kernel with no embedded image, pass 2 embeds that
 * pass-1 kernel and is what ships on the ISO -- so the kernel an installed
 * system runs carries no image of its own, and a second embedding would
 * have to contain the first. Running `install` on an installed system
 * once destroyed it and reported "code -8"; since then it refused.
 *
 * But an installed system HAS a kernel it can install: the one it booted
 * from, /boot/havendos.elf on its own volume. RM-1003 asked for "a system
 * that can install itself", and that file is the answer -- it is exactly
 * what the ISO's installer would have written there, or what `update`
 * wrote since. So there are two sources now, in this order:
 *
 *   IMG_EMBEDDED  the image this kernel carries (the ISO's kernel)
 *   IMG_SYSTEM    /boot/havendos.elf, read off the system volume through
 *                 fs/sysvol.c -- FAT16 or FAT32, and the system volume
 *                 even while the installer has the ESP mounted
 *
 * The system copy is read ONCE into memory from the physical allocator,
 * the way fs/update.c stages a kernel, checked for the ELF magic, and kept
 * until havendos_install_image_release() -- the installer screens plan
 * every disk with a dry run and each would otherwise read it again. */
#include "sysvol.h"
#define IMG_PATH     "/boot/havendos.elf"
/* v0.9.11: 32 MB, as fs/update.c -- the buffer is as big as memory
   allows (32, 16, then 8 MB), and s_img_cap says which */
#define IMG_MAX      (32u * 1024u * 1024u)
#define IMG_MIN      (8u * 1024u * 1024u)

extern void *pmm_alloc_contig(uint32_t nblocks);
extern void  pmm_free_contig(void *p, uint32_t nblocks);

static const uint8_t *s_img      = 0;
static uint32_t       s_img_size = 0;
static uint32_t       s_img_cap  = 0;
static uint8_t *img_alloc(void){
    for(uint32_t cap = IMG_MAX; cap >= IMG_MIN; cap /= 2){
        uint8_t *p = (uint8_t *)pmm_alloc_contig(cap / 4096u);
        if(p){ s_img_cap = cap; return p; }
    }
    return 0;
}
static uint8_t       *s_img_heap = 0;      /* ours to free, when IMG_SYSTEM */

static int elf_magic(const uint8_t *d, uint32_t n){
    return n >= 52 && d[0] == 0x7F && d[1] == 'E' && d[2] == 'L' && d[3] == 'F';
}

/* v0.9.10: the embedded kernel is zlib-compressed (KERNEL_ELF_Z, from
   tools/make_kernel_embed.py) -- it was a raw copy of the whole pass-1
   kernel, so every byte of the kernel was in the final one twice, and the
   final one has to fit the 8 MB an update can carry. It is inflated into
   the same buffer a system-volume image is read into. A test that
   provides its own (raw) image keeps the raw path. */
#if KERNEL_ELF_AVAILABLE && defined(KERNEL_ELF_Z)
#include "../include/png.h"
#define EMBED_Z 1
#else
#define EMBED_Z 0
#endif

static int embedded_ok(void){
#if KERNEL_ELF_AVAILABLE
#if EMBED_Z
    /* a zlib stream (CMF 0x78, deflate, 32K window) of an image that fits */
    return kernel_elf_zsize > 6 && kernel_elf_data[0] == 0x78 &&
           kernel_elf_size >= 52 && kernel_elf_size < IMG_MAX;
#else
    return elf_magic(kernel_elf_data, kernel_elf_size);
#endif
#else
    return 0;
#endif
}

void havendos_install_image_release(void){
    if(s_img_heap) pmm_free_contig(s_img_heap, s_img_cap / 4096u);
    s_img_heap = 0; s_img = 0; s_img_size = 0;
}

/* Fill s_img/s_img_size. 1 if there is an image to install. */
static int image_acquire(void){
    int n;
    if(embedded_ok()){
#if KERNEL_ELF_AVAILABLE
#if EMBED_Z
        if(s_img_heap && s_img) return 1;      /* already inflated this session */
        havendos_install_image_release();
        s_img_heap = img_alloc();
        if(!s_img_heap) return 0;
        n = png_inflate_zlib(kernel_elf_data, kernel_elf_zsize, s_img_heap, s_img_cap);
        if(n != (int)kernel_elf_size || !elf_magic(s_img_heap, (uint32_t)n)){
            havendos_install_image_release();
            return 0;
        }
        s_img = s_img_heap; s_img_size = (uint32_t)n;
        return 1;
#else
        havendos_install_image_release();
        s_img = kernel_elf_data; s_img_size = kernel_elf_size;
        return 1;
#endif
#endif
    }
    if(s_img_heap && s_img) return 1;          /* already read this session */
    if(sysvol_kind() == SYSVOL_NONE) return 0;
    if(!sysvol_exists(IMG_PATH)) return 0;
    s_img_heap = img_alloc();
    if(!s_img_heap) return 0;
    n = sysvol_read(IMG_PATH, (char *)s_img_heap, s_img_cap);
    /* == the buffer could be a truncation: refused rather than installed. */
    if(n <= 0 || (uint32_t)n >= s_img_cap || !elf_magic(s_img_heap, (uint32_t)n)){
        havendos_install_image_release();
        return 0;
    }
    s_img = s_img_heap; s_img_size = (uint32_t)n;
    return 1;
}

int havendos_install_image_source(void){
    if(embedded_ok()) return HAVENDOS_IMG_EMBEDDED;
    if(image_acquire()) return HAVENDOS_IMG_SYSTEM;
    return HAVENDOS_IMG_NONE;
}

/* Kept for its callers: "is there anything to install?" */
int havendos_install_image_available(void){
    return havendos_install_image_source() != HAVENDOS_IMG_NONE;
}

/* ── NOT ONTO THE DISK THE SYSTEM IS RUNNING FROM ──────────────────────
   An installed system can install now, and the disk it is most likely to
   be pointed at is the one in front of it. A whole-disk install there
   wipes the volume the running kernel reads its settings from, mid-run;
   an additive one on a GPT disk is already refused as INSTADD_E_ALREADY,
   but an MBR system disk would reach the whole-disk path. So both refuse,
   by asking fs/blkdev.c which disk the system volume was mounted from --
   the same question fat16_init() and fat32_init() ask. */
int havendos_install_target_is_self(int disk){
    extern int inst_disk_is_boot(int);
    extern int boot_is_live(void);
    if(boot_is_live()) return 0;
    if(sysvol_kind() == SYSVOL_NONE) return 0;
    return inst_disk_is_boot(disk);
}

/* The whole-disk install's grub.cfg, shared by the FAT16 and FAT32 paths.
   core.img was built with prefix=(hd0,msdos1)/boot/grub so GRUB already
   knows where to find modules -- no insmod needed here. GRUB's fat module
   reads FAT12, FAT16 and FAT32 alike, and `search --label` finds the
   volume label either formatter writes. */
static const char s_wd_cfg[]=
    "set timeout=5\n"
    "set default=0\n"
    /* v0.9.19.3: graphite and red like the USB menu -- colours need no
       module, so this BIOS GRUB (no gfxterm in its core) shows them too */
    "set menu_color_normal=light-gray/black\n"
    "set menu_color_highlight=white/red\n"
    "set color_normal=light-gray/black\n"
    "\n"
    "menuentry \"HavenDOS " HAVENDOS_VER "\" {\n"
    "    search --no-floppy --set=root --label HAVENDOS\n"
    "    multiboot /boot/havendos.elf mode=desktop gfx=text\n"
    "    boot\n"
    "}\n"
    "\n"
    "menuentry \"HavenDOS " HAVENDOS_VER "  (Classic look)\" {\n"
    "    search --no-floppy --set=root --label HAVENDOS\n"
    "    multiboot /boot/havendos.elf mode=desktop gfx=text style=classic\n"
    "    boot\n"
    "}\n"
    "\n"
    "menuentry \"HavenDOS " HAVENDOS_VER "  (shell mode)\" {\n"
    "    search --no-floppy --set=root --label HAVENDOS\n"
    "    multiboot /boot/havendos.elf mode=shell gfx=text\n"
    "    boot\n"
    "}\n"
    "\n"
    "menuentry \"HavenDOS " HAVENDOS_VER "  (explicit hd0,msdos1)\" {\n"
    "    set root=(hd0,msdos1)\n"
    "    multiboot (hd0,msdos1)/boot/havendos.elf mode=desktop gfx=text\n"
    "    boot\n"
    "}\n"
    "\n"
    "menuentry \"HavenDOS " HAVENDOS_VER "  (reinstall)\" {\n"
    "    search --no-floppy --set=root --label HAVENDOS\n"
    "    multiboot /boot/havendos.elf mode=desktop gfx=text install=1\n"
    "    boot\n"
    "}\n";

/* ── v0.9.20.3: A DISK WITH NOTHING ON IT ────────────────────────────────
   Everything below this used to put an MBR and a BIOS GRUB on it. In a new
   virtual machine set to UEFI that installs, restarts, and is answered with
   "No compatible bootloader found".

   So an empty disk gets a GPT, and then the additive installer -- which has
   made its own EFI partition on a GPT disk without one since 0.8.8.8 --
   does the rest. GRUB for a BIOS goes in a BIOS boot partition, so the same
   disk starts both ways:

       1  BIOS boot   sectors 34 to 2047, core.img
       2  EFI         100 MB, the UEFI loaders
       3  HavenDOS    the rest, up to 32 GB

   ONLY an empty disk. gpt_disk_blank() decides, and gpt_create_blank() asks
   it again right before it writes. A disk with a partition, a filesystem or
   a table of any kind goes down the path it always went down. */
static int blank_rd(void *ctx, uint64_t lba, void *buf){
    return inst_disk_read((int)(long)ctx, lba, (uint8_t *)buf) ? 0 : -1;
}
static int blank_wr(void *ctx, uint64_t lba, const void *buf){
    return inst_disk_write((int)(long)ctx, lba, (const uint8_t *)buf) ? 0 : -1;
}

int havendos_install_blank(int disk)
{
    uint64_t n;
    if(disk < 0 || disk >= inst_disk_count()) return 0;
    if(!GRUB_AVAILABLE || grub_boot_img_size != 512
       || grub_gpt_core_img_size <= 512
       || grub_gpt_core_img_size > (GPT_BIOSBOOT_LAST + 1 - GPT_FIRST_USABLE) * 512u)
        return 0;
    n = inst_disk_sectors(disk);
    if(!havendos_blankdisk_sectors(n)) return 0;
    return gpt_disk_blank(blank_rd, (void *)(long)disk, n);
}

/* The menu a BIOS shows on such a disk; UEFI has its own on the EFI
   partition. The first entry has the safe-update logic of fs/esp.c. There
   is no "reinstall": the installer never installs over itself on a GPT. */
static const char s_gpt_cfg[] =
    "set timeout=5\n"
    "set default=0\n"
    "set menu_color_normal=light-gray/black\n"
    "set menu_color_highlight=white/red\n"
    "set color_normal=light-gray/black\n"
    "\n"
    "menuentry \"HavenDOS\" {\n"
    "    search --no-floppy --set=root --label HAVENDOS\n"
    "    if [ -f /boot/try3 -a -f /boot/havendos.bak ]; then\n"
    "        multiboot /boot/havendos.bak mode=desktop gfx=text rollback=auto\n"
    "    else\n"
    "        multiboot /boot/havendos.elf mode=desktop gfx=text\n"
    "    fi\n"
    "    boot\n"
    "}\n"
    "\n"
    "menuentry \"HavenDOS (previous version)\" {\n"
    "    search --no-floppy --set=root --label HAVENDOS\n"
    "    multiboot /boot/havendos.bak mode=desktop gfx=text\n"
    "    boot\n"
    "}\n"
    "\n"
    "menuentry \"HavenDOS (Classic look)\" {\n"
    "    search --no-floppy --set=root --label HAVENDOS\n"
    "    multiboot /boot/havendos.elf mode=desktop gfx=text style=classic\n"
    "    boot\n"
    "}\n"
    "\n"
    "menuentry \"HavenDOS (Shell only)\" {\n"
    "    search --no-floppy --set=root --label HAVENDOS\n"
    "    multiboot /boot/havendos.elf mode=shell gfx=text\n"
    "    boot\n"
    "}\n";
static int s_blank;       /* the additive install runs for install_blank() */

/* boot.img in the MBR and core.img in the BIOS boot partition. The two
   places GRUB has to be told where the rest of it is are explained at
   steps 2 and 3 below; here core.img starts at GPT_FIRST_USABLE. */
static int blank_bios_grub(int disk)
{
    uint8_t s[512];
    uint32_t off;
    for(off = 0; off < grub_gpt_core_img_size; off += 512){
        uint32_t n = grub_gpt_core_img_size - off;
        memset(s, 0, 512);
        memcpy(s, grub_gpt_core_img + off, n > 512 ? 512 : n);
        if(off == 0){
            memset(s + 0x1F4, 0, 8);
            s[0x1F4] = GPT_FIRST_USABLE + 1;
        }
        if(!inst_disk_write(disk, GPT_FIRST_USABLE + off / 512u, s)) return 0;
    }
    /* the table part of sector 0 is the protective MBR just written */
    if(!inst_disk_read(disk, 0, s) || s[446 + 4] != 0xEE) return 0;
    memcpy(s, grub_boot_img, 440);
    memset(s + 0x5C, 0, 8);
    s[0x5C] = GPT_FIRST_USABLE;
    return inst_disk_write(disk, 0, s);
}

static int install_blank(int disk, void (*cb)(int,int,const char*))
{
    extern uint32_t entropy_u32(void);
    uint64_t n = inst_disk_sectors(disk);
    uint8_t  guid[16];
    inst_add_t rep;
    int r;

    if(cb) cb(0, 8, "Making the partition table...");
    for(int i = 0; i < 4; i++){ uint32_t v = entropy_u32(); memcpy(guid + i * 4, &v, 4); }
    r = gpt_create_blank(blank_rd, blank_wr, (void *)(long)disk, n, guid);
    if(r == GPTW_E_PARAM) return -17;          /* not blank after all: nothing written */
    if(r == GPTW_OK)
        r = gpt_add_partition(blank_rd, blank_wr, (void *)(long)disk,
                              GPT_FIRST_USABLE, GPT_BIOSBOOT_LAST,
                              GPT_TYPE_BIOSBOOT, "BIOS boot", 0, 0, 0);
    if(r == GPTW_OK && !blank_bios_grub(disk)) r = GPTW_E_WRITE;
    if(r != GPTW_OK){
        gpt_unmake_blank(blank_wr, (void *)(long)disk, n);
        return -17;
    }

    havendos_install_set_gap(0);
    s_blank = 1;
    r = havendos_install_additive(disk, 0, &rep, cb);
    s_blank = 0;
    if(r != INSTADD_OK){
        gpt_unmake_blank(blank_wr, (void *)(long)disk, n);
        return -18;
    }
    return 0;
}

/* ── Public install entry ────────────────────────────────────────── */
int havendos_install_to_drive(int disk_idx,
                               void (*cb)(int,int,const char*))
{
    int total=9, step=0;

    if(disk_idx<0||disk_idx>=inst_disk_count()) return -1;
    /* Before the disk is touched, not after it has been formatted. */
    if(!image_acquire()) return -11;
    /* v0.9.4: an installed system may install -- not over itself. */
    if(havendos_install_target_is_self(disk_idx)) return -16;
    /* A live session repartitions nothing, and this is the lowest point it
       can be stopped -- below every UI, so a new caller cannot reach the
       destructive path by forgetting to ask.  The ISO's ordinary entries
       boot live precisely so that a machine with another operating system
       on it is safe by default; installing is the one thing that has to be
       chosen deliberately, from the "Install to Disk" entry. */
    { extern int boot_is_live(void);
      if(boot_is_live()) return -12; }
    /* Two more refusals, both below every UI so a future caller cannot
       reach step 1 by forgetting to check.
       -13: an NVMe namespace.  There is no write path to one (see
            include/nvme.h) and there must not be until the installer adds a
            partition rather than replacing the table.
       -14: a disk carrying a GUID Partition Table.  Step 1 below zeroes
            LBA 0..63 and the last 33 sectors -- that is the GPT header, the
            entry array and the backup header.  On a UEFI machine that is
            the entire partition table; on a dual-boot machine it is
            somebody's other operating system, both copies, unrecoverably. */
    { extern int inst_disk_is_readonly(int);
      if(inst_disk_is_readonly(disk_idx)) return -13; }
    { extern int inst_disk_has_gpt(int);
      if(inst_disk_has_gpt(disk_idx)) return -14; }
    uint64_t dsects=inst_disk_sectors(disk_idx);
    if(dsects<30720) return -2;   /* < 15 MB */
    /* v0.9.20.3: nothing on it at all -- a layout UEFI starts too. */
    if(havendos_install_blank(disk_idx)) return install_blank(disk_idx,cb);


    s_disk=disk_idx;
    s_next_cluster=2;
    /* Set, not inherited. Both of these are module state shared with the
       additive installer, and a whole-disk install that ran after one of
       those would otherwise address the volume from the GPT gap the other
       one found. The static initialiser is correct only for the first
       install in a session. */
    s_part_lba=PART_START_SECT;
    memset(&s_geom,0,sizeof s_geom);

    /* How big the partition will be, decided ONCE, here, before a single
       sector is written.

       It used to be computed twice -- once for the MBR entry and once for
       the format -- as the whole disk minus the first megabyte, with no
       upper bound. FAT16 tops out at 65524 clusters of 64 sectors, which
       is 2047 MB, so on any disk larger than that fat16_geom() refused and
       the install died at step 4 of 9 with E15. By then the partition
       table and GRUB had already been written, so the disk was left
       unbootable, and the error on screen said to check the disk was
       "large enough". Every disk over 2 GB did this -- on every bus. The
       additive installer has had INSTADD_MAX_SECTORS since 0.8.3; this is
       the same bound, which is why that path never had the bug.

       A 16 GB disk therefore gets a 2047 MB HavenDOS partition and 14 GB
       of free space after it, rather than a refusal. */
    s_whole_sectors = havendos_wholedisk_sectors(dsects);

    /* Validated here, not at step 4. A geometry this function cannot
       express is a reason to refuse the disk, not a reason to abandon one
       half-written.

       This has to come AFTER the s_geom reset above, not before it. The
       first version of this fix computed the geometry at the top of the
       function, where the reset then zeroed it, and fat16_format() refused
       a geometry with no cluster size -- turning E15 into E5 and moving
       the failure one step later. */
    /* v0.9.3: FAT16 up to 2047 MB, FAT32 above -- see vol_plan(). The
       2047 MB cap described above is now the FAT16/FAT32 boundary, and
       the cap is INSTADD_MAX_SECTORS, 32 GB. */
    if(!vol_plan(s_whole_sectors)) return -15;

    /* ── 1: Wipe pre-partition area ──────────────────────────────
       Completely zero sectors 0..2047 (the 1MB before our partition).
       This destroys any existing GPT header (LBA 1), GPT backup, EFI
       partition table entries, and any previous MBR — prevents old
       partition data from confusing BIOS or GRUB on next boot.      */
    if(cb) cb(step,total,"Wiping pre-partition area (GPT/EFI clean)...");
    {
        uint8_t zero[512]; memset(zero,0,512);
        /* Wipe first 64 sectors — covers MBR, GPT header, GPT entries */
        for(uint64_t lba=0;lba<64;lba++)
            inst_disk_write(disk_idx,lba,zero);
        /* Also wipe the last 33 sectors (GPT backup header) if disk big enough */
        if(dsects>34){
            for(uint64_t lba=dsects-33;lba<dsects;lba++)
                inst_disk_write(disk_idx,lba,zero);
        }
    }
    step++;

    /* ── 2: MBR ─────────────────────────────────────────────────
       Write a fresh MBR with boot.img code (first 446 bytes only —
       preserve the partition table area we build ourselves).
       BUG FIX: We now set boot.img's core.img LBA field (bytes 0x5C)
       to 1 so it loads core.img from sector 1 on every boot, not
       just the first.                                               */
    if(cb) cb(step,total,"Writing MBR bootloader...");
    {
        uint8_t mbr[512]; memset(mbr,0,512);

        if(GRUB_AVAILABLE && grub_boot_img_size==512){
            memcpy(mbr,grub_boot_img,446);
            /* Patch core.img start LBA into boot.img at offset 0x5C.
               boot.img reads 8 bytes here as the 64-bit LBA of the
               first core.img sector.  Must be 1 (sector immediately
               after MBR) regardless of what grub-mkrescue set it to. */
            mbr[0x5C]=0x01; mbr[0x5D]=0x00; mbr[0x5E]=0x00; mbr[0x5F]=0x00;
            mbr[0x60]=0x00; mbr[0x61]=0x00; mbr[0x62]=0x00; mbr[0x63]=0x00;
            /* DO NOT patch mbr[0x40]. GRUB's boot.img saves the BIOS DL
               register (actual boot drive number) into offset 0x40 at
               runtime. If we pre-set it to 0x80 here and the BIOS assigns
               0x80 to the CD-ROM (with the HDD at 0x81 or higher), boot.img
               will read core.img from the CD instead of the HDD: read error.
               Leave it as 0x00 so GRUB overwrites it correctly at boot.    */
        }

        build_part_entry(mbr+446,0x80,(uint8_t)(s_fs32?0x0C:0x0E),
                         (uint32_t)PART_START_SECT,s_whole_sectors);
        mbr[510]=0x55; mbr[511]=0xAA;
        if(!inst_disk_write(disk_idx,0,mbr)) return -3;
    }
    step++;

    /* ── 3: core.img (sectors 1 .. N) ───────────────────────────
       BUG FIX: patch core.img diskboot blocklist at offset 0x1F8
       to say LBA=1 (not LBA=0) so GRUB loads the right sectors.   */
    if(cb) cb(step,total,"Writing GRUB core.img...");
    if(GRUB_AVAILABLE && grub_core_img_size>0){
        /* Copy into mutable buffer so we can patch it */
        static uint8_t core_buf[512];
        const uint8_t *src=grub_core_img;
        uint32_t rem=grub_core_img_size;
        uint64_t lba=1;

        /* Patch the first sector (diskboot.img) before writing */
        uint32_t first_chunk=rem>512?512:rem;
        memcpy(core_buf,src,first_chunk);

        /* ── GRUB i386-pc blocklist patch ────────────────────────
           The blocklist lives in the LAST 12 BYTES of diskboot.img
           (the first sector of core.img) and has this layout, matching
           struct grub_boot_blocklist:

             0x1F4 .. 0x1FB : 64-bit start LBA  (little endian)
             0x1FC .. 0x1FD : 16-bit sector count
             0x1FE .. 0x1FF : 16-bit load segment

           There is only ONE entry.  grub-mkimage fills in the count
           (0x1FC/0x1FD) and the segment (0x0820); the start LBA is left
           at its stock placeholder value of 2, to be written by whoever
           installs the image -- normally grub-bios-setup, here us.

           PREVIOUS BUG: the code treated the start LBA as a 32-bit field
           at 0x1F8 and wrote 1 there.  0x1F8 is actually bytes 4..7 of the
           64-bit start field, i.e. the HIGH dword, so the resulting start
           LBA was 0x0000000100000002 = 4294967298.  INT 13h failed on that
           sector every time and GRUB printed "Read Error" before the menu
           could ever appear.  A follow-up "fix" also patched 0x1F0..0x1F7
           as though it were a second entry; there is no second entry, and
           those writes corrupted the low dword of the start field.

           We write core.img starting at LBA 1, so start = 1.             */
        core_buf[0x1F4]=0x02; core_buf[0x1F5]=0x00;
        core_buf[0x1F6]=0x00; core_buf[0x1F7]=0x00;
        core_buf[0x1F8]=0x00; core_buf[0x1F9]=0x00;
        core_buf[0x1FA]=0x00; core_buf[0x1FB]=0x00;
        /* 0x1FC..0x1FD (count) and 0x1FE..0x1FF (segment) are set
           correctly by grub-mkimage -- do not touch them. */

        if(!inst_disk_write(disk_idx,lba,core_buf)) return -4;
        src+=first_chunk; rem-=first_chunk; lba++;

        /* Write remaining core.img sectors unchanged */
        while(rem>0&&lba<PART_START_SECT){
            uint32_t chunk=rem>512?512:rem;
            memset(core_buf,0,512);
            memcpy(core_buf,src,chunk);
            if(!inst_disk_write(disk_idx,lba,core_buf)) return -4;
            src+=chunk; rem-=chunk; lba++;
        }
    }
    step++;

    /* ── 4: format ───────────────────────────────────────────────
       The boot sector, both FATs and the root directory, with the geometry
       computed from the partition size rather than assumed. This was 60
       lines of hand-written BPB with a 128-sector FAT nailed into it; see
       the note beside the include at the top of this file for what that
       produced on anything larger than 64 MB. */
    if(cb) cb(step,total,s_fs32 ? "Formatting FAT32 partition..."
                                : "Formatting FAT16 partition...");
    /* The geometry was computed and validated before step 1; nothing
       between then and here changes the partition size. */
    if(s_fs32){
        if(!fat32_format(inst_fmt_wr,0,&s_geom32,(uint32_t)PART_START_SECT,
                         vol_serial(PART_START_SECT),"HAVENDOS"))  return -5;
    } else {
        if(!fat16_format(inst_fmt_wr,0,&s_geom,
                         (uint32_t)PART_START_SECT,"HAVENDOS"))     return -5;
    }
    if(s_fs32){
        /* ── 5-7 on FAT32: one mount, three steps ─────────────────── */
        if(cb) cb(step,total,"Creating /boot/grub...");
        if(!v32_open()) return -5;
        if(!fat32_mkdir("/BOOT") || !fat32_mkdir("/BOOT/GRUB")){
            v32_close(); return -6;
        }
        step++;
        if(cb) cb(step,total,"Writing /boot/grub/grub.cfg...");
        if(!v32_put("/BOOT/GRUB/GRUB.CFG",s_wd_cfg,
                    (uint32_t)strlen(s_wd_cfg))){ v32_close(); return -7; }
        step++;
        if(cb) cb(step,total,"Copying HavenDOS kernel (please wait)...");
        if(!elf_magic(s_img,s_img_size)
           ||!v32_put("/BOOT/HAVENDOS.ELF",s_img,s_img_size)){
            v32_close(); return -8;
        }
        v32_close();     /* flushes the FAT and FSInfo before step 8 reads */
        step++;
    } else {
        /* ── 5: Directories ──────────────────────────────────────────── */
        if(cb) cb(step,total,"Creating /boot/grub...");
        /* v0.7.19: these were lower case.  FAT16 short names are UPPER case by
           specification -- a lower-case entry is out of spec, is not what
           name_to_83() produces, and was only ever found because some of the
           lookups happened to fold case.  Written correctly now; the lookups
           still fold case so disks installed before this keep working. */
        uint16_t boot_clust=make_dir(0,"BOOT    ",0);
        if(!boot_clust) return -6;
        uint16_t grub_clust=make_dir(boot_clust,"GRUB    ",boot_clust);
        if(!grub_clust) return -6;
        step++;

        /* ── 6: grub.cfg ─────────────────────────────────────────────── */
        if(cb) cb(step,total,"Writing /boot/grub/grub.cfg...");
        {
            /* grub.cfg written to installed disk.
               core.img was built with prefix=(hd0,msdos1)/boot/grub so GRUB
               already knows where to find modules — no insmod needed here.
               Two entries: search-based (robust) and explicit (fallback).   */
            const char *cfg=s_wd_cfg;
            if(!write_file(grub_clust,"GRUB    ","CFG",
                            (const uint8_t*)cfg,(uint32_t)strlen(cfg))) return -7;
        }
        step++;

        /* ── 7: havendos.elf ─────────────────────────────────────────── */
        if(cb) cb(step,total,"Copying HavenDOS kernel (please wait)...");
        {
            const uint8_t *kdata=s_img;
            uint32_t ksize=s_img_size;
            if(ksize<52||kdata[0]!=0x7F||kdata[1]!='E'||
               kdata[2]!='L'||kdata[3]!='F') return -8;
            /* Enable sub-step progress so the screen updates during the
               ~540KB write instead of appearing frozen for several seconds. */
            s_progress_cb    = cb;
            s_progress_step  = step;
            s_progress_total = total;
            s_progress_label = "Copying HavenDOS kernel...";
            int wok=write_file(boot_clust,"HAVENDOS","ELF",kdata,ksize);
            s_progress_cb = 0;
            if(!wok) return -8;

        }
        step++;
    }

    /* ── 8: Verify ───────────────────────────────────────────────── */
    if(cb) cb(step,total,"Verifying install...");
    {
        /* Read back MBR and check our signature */
        uint8_t vmbr[512];
        if(!inst_disk_read(disk_idx,0,vmbr)) return -9;
        if(vmbr[510]!=0x55||vmbr[511]!=0xAA) return -9;
        if(vmbr[446+4]!=(s_fs32?0x0C:0x0E)) return -9;  /* our partition type */

        /* Read back core.img sector 1 and verify LBA patch took */
        uint8_t vcore[512];
        if(!inst_disk_read(disk_idx,1,vcore)) return -9;
        /* The blocklist start LBA is the 64-bit field at 0x1F4..0x1FB.
           Low dword must be 1, high dword must be 0.                   */
        uint32_t blk_lba_lo=(uint32_t)vcore[0x1F4]
                           |((uint32_t)vcore[0x1F5]<<8)
                           |((uint32_t)vcore[0x1F6]<<16)
                           |((uint32_t)vcore[0x1F7]<<24);
        uint32_t blk_lba_hi=(uint32_t)vcore[0x1F8]
                           |((uint32_t)vcore[0x1F9]<<8)
                           |((uint32_t)vcore[0x1FA]<<16)
                           |((uint32_t)vcore[0x1FB]<<24);
        if(blk_lba_lo!=2||blk_lba_hi!=0) return -10; /* patch didn't persist */

        /* Read back FAT BPB and verify our volume label */
        uint8_t vbpb[512];
        if(!inst_rd(0,vbpb)) return -9;
        if(vbpb[510]!=0x55||vbpb[511]!=0xAA) return -9;
        if(!vol_bpb_ok(vbpb)) return -9;
    }
    step++;

    /* ── 9: Marker ───────────────────────────────────────────────── */
    if(cb) cb(step,total,"Finalising...");
    {
        const char *m="HavenDOS " HAVENDOS_VER " installed OK\n";
        if(s_fs32){
            if(v32_open()){ v32_put("/HAVENDOS.TXT",m,(uint32_t)strlen(m));
                            v32_close(); }
        } else
            write_file(0,"HAVENDOS","TXT",(const uint8_t*)m,(uint32_t)strlen(m));
    }
    step++;

    if(cb) cb(step,total,"Install complete!");
    return 0;
}

int havendos_check_install(void){
    extern int vfs_exists(const char*);
    return vfs_exists("havendos.txt");
}
const char *havendos_install_version_str(void){ return HAVENDOS_VER_NUM; }

/* ================================================================
   The additive installer -- see include/install_add.h
   ================================================================ */

/* The one gate. Every write the additive path makes goes through
   inst_wr() or gpt_add_partition(); this flag turns the first into a
   counter and the second is given a NULL write function, which
   fs/gpt_write.c already treats as a dry run.

   A separate "pretend" code path that reported what it thought the real
   one would do would be worth nothing: the preview would be a second
   implementation, and the second implementation is the one that is
   wrong. */
static int      s_add_dry   = 0;
static uint32_t s_add_wrote = 0;

static int add_wr(void *ctx, uint32_t part_lba, const uint8_t *buf)
{
    (void)ctx;
    s_add_wrote++;
    if(s_add_dry) return 1;
    return inst_wr(part_lba, buf);
}

/* Disk-absolute, for fs/gpt_write.c.

   THE RETURN CONVENTIONS ARE OPPOSITE and that is the whole reason these
   two functions exist. gpt_rd_fn and gpt_wr_fn return 0 for SUCCESS
   (include/gpt.h:27, and fs/gpt.c tests `!= 0` for failure);
   inst_disk_read and inst_disk_write return 1 for success. Returning one
   straight through the other makes every read look like a failure, which
   is how the first version of this was written and what
   tests/test_installadd.c caught on its first run: gpt_present() said the
   512 GB Windows disk had no GPT. shell/iso_installer.c's gpt_rd() has
   converted correctly since 0.8, with the same `? 0 : -1`. */
static int add_disk_rd(void *ctx, uint64_t lba, void *buf)
{
    return inst_disk_read((int)(long)ctx, lba, (uint8_t *)buf) ? 0 : -1;
}
static int add_disk_wr(void *ctx, uint64_t lba, const void *buf)
{
    return inst_disk_write((int)(long)ctx, lba, (const uint8_t *)buf) ? 0 : -1;
}

/* ASCII "HAVENDOS-PART-01", deliberately not Microsoft Basic Data:
   Windows enumerates basic-data partitions and would offer to format
   this one. An unrecognised type GUID is left alone. */
static const uint8_t ADD_TYPE_GUID[16] = {
    'H','A','V','E','N','D','O','S','-','P','A','R','T','-','0','1'
};

const char *havendos_install_add_strerror(int code)
{
    switch(code){
    case INSTADD_OK:         return "ok";
    case INSTADD_E_DISK:     return "no such disk";
    case INSTADD_E_NOGPT:    return "this disk has no GPT partition table";
    case INSTADD_E_NOSPACE:  return "no unallocated space on this disk -- "
                                    "shrink a partition in Windows first";
    case INSTADD_E_TOOSMALL: return "the free space is smaller than 16 MB";
    case INSTADD_E_GEOM:     return "no FAT16 layout fits that size";
    case INSTADD_E_ENTRY:    return "every GPT entry slot is in use";
    case INSTADD_E_GPTWRITE: return "the partition table write failed";
    case INSTADD_E_FORMAT:   return "formatting the new partition failed";
    case INSTADD_E_FILES:    return "writing into the new partition failed";
    case INSTADD_E_ESP:      return "the EFI System Partition step failed";
    case INSTADD_E_NOIMAGE:  return "this kernel carries no installable image";
    case INSTADD_E_READONLY: return "there is no write path to this disk yet";
    case INSTADD_E_LIVE:     return "a live session can preview but not write "
                                    "-- boot the \"Install to Disk\" entry";
    case INSTADD_E_VERIFY:   return "written, read back, and did not match";
    case INSTADD_E_VOLSPACE: return "the new partition cannot hold the kernel";
    case INSTADD_E_ALREADY:  return "HavenDOS is already installed on this "
                                    "disk -- boot it instead, or use "
                                    "`update` to upgrade it";
    case INSTADD_E_SELF:     return "this is the disk HavenDOS is running "
                                    "from -- install onto another disk";
    case INSTADD_E_MBR_ODD:  return "this disk's old-style (MBR) partition table "
                                    "is unusual, so it is left alone";
    case INSTADD_E_MBR_SLOTS: return "this old-style (MBR) disk has four "
                                    "partitions, and more do not fit";
    case INSTADD_E_MBR_AREA: return "the space before the first partition is "
                                    "too small or in use";
    case INSTADD_E_MBR_DYNAMIC: return "this is a Windows dynamic disk";
    case INSTADD_E_MBR_BITLOCKER: return "BitLocker is on: Windows would ask "
                                    "for its recovery key";
    case INSTADD_E_MBR_WRITE: return "the disk refused a write; it starts as "
                                    "it did before";
    case INSTADD_E_MBR_BROKEN: return "the disk refused a write in its first "
                                    "sector";
    default:                 return "unknown error";
    }
}

/* At most INSTADD_SHORT_MAX characters each -- the Notes column of the
   drive picker starts at column 42 and the screen is 80 wide. */
const char *havendos_install_add_shortstr(int code)
{
    switch(code){
    case INSTADD_OK:         return "ready";
    case INSTADD_E_DISK:     return "no such disk";
    case INSTADD_E_NOGPT:    return "no partition table";
    case INSTADD_E_NOSPACE:  return "no free space - shrink first";
    case INSTADD_E_TOOSMALL: return "free space under 16MB";
    case INSTADD_E_GEOM:     return "no layout fits that size";
    case INSTADD_E_ENTRY:    return "no free table entry";
    case INSTADD_E_GPTWRITE: return "table write failed";
    case INSTADD_E_FORMAT:   return "format failed";
    case INSTADD_E_FILES:    return "file write failed";
    case INSTADD_E_ESP:      return "EFI partition unusable";
    case INSTADD_E_NOIMAGE:  return "no installable image";
    case INSTADD_E_READONLY: return "no write path yet";
    case INSTADD_E_LIVE:     return "live session - preview only";
    case INSTADD_E_VERIFY:   return "read back wrong";
    case INSTADD_E_VOLSPACE: return "too small for the kernel";
    case INSTADD_E_ALREADY:  return "HavenDOS already installed";
    case INSTADD_E_SELF:     return "running from this disk";
    case INSTADD_E_MBR_ODD:  return "unusual partition table";
    case INSTADD_E_MBR_SLOTS: return "all 4 partitions are in use";
    case INSTADD_E_MBR_AREA: return "no room for the boot loader";
    case INSTADD_E_MBR_DYNAMIC: return "Windows dynamic disk";
    case INSTADD_E_MBR_BITLOCKER: return "BitLocker is on";
    case INSTADD_E_MBR_WRITE: return "write failed, disk unchanged";
    case INSTADD_E_MBR_BROKEN: return "write to sector 0 failed";
    default:                 return "unknown error";
    }
}

const char *havendos_install_add_todo(int code)
{
    switch(code){
    case INSTADD_E_NOSPACE:
    case INSTADD_E_TOOSMALL:
    case INSTADD_E_VOLSPACE:
        return "In Windows, open Disk Management, right-click a big partition and choose "
               "Shrink Volume. 1 GB or more is a good size. Leave the new space unallocated "
               "and come back.";
    case INSTADD_E_MBR_SLOTS:
        return "An old-style disk holds four partitions at most. Only if one of them is "
               "yours and you don't need it any more: delete it in Windows' Disk Management "
               "and come back. Don't delete System Reserved, C: or Recovery. Or use another disk.";
    case INSTADD_E_MBR_AREA:
        return "HavenDOS's boot loader needs the first megabyte of the disk, and something "
               "else is there or a partition starts too early. Use another disk.";
    case INSTADD_E_MBR_DYNAMIC:
        return "HavenDOS can't add a partition to a dynamic disk without risking what is on "
               "it. Use another disk.";
    case INSTADD_E_MBR_BITLOCKER:
        return "Turn BitLocker off in Windows, wait until it has decrypted the drive, and "
               "come back. Or use another disk.";
    case INSTADD_E_MBR_ODD:
        return "HavenDOS doesn't change a partition table it doesn't fully understand. Use "
               "another disk.";
    case INSTADD_E_SELF:
        return "Choose another disk, or start from the install stick to install on this one.";
    case INSTADD_E_READONLY:
        return "Use another disk.";
    default:
        return "Use another disk, or start the live desktop and read the Boot Log for the "
               "details.";
    }
}

int havendos_find_existing(int disk)
{
    gpt_part_t p[GPT_MAX_PARTS];
    int n, i, k;
    extern int inst_disk_gpt_parts(int, gpt_part_t *, int);
    extern int inst_disk_has_gpt(int);

    if(disk < 0 || disk >= inst_disk_count()) return -1;
    if(!inst_disk_has_gpt(disk)) return -1;
    n = inst_disk_gpt_parts(disk, p, GPT_MAX_PARTS);
    for(i = 0; i < (n < 0 ? 0 : n); i++){
        int same = 1;
        for(k = 0; k < 16; k++)
            if(p[i].type_guid[k] != ADD_TYPE_GUID[k]){ same = 0; break; }
        if(same) return i;
    }
    return -1;
}

/* The menu on the HavenDOS partition. The UEFI loader on the ESP has its
   own, which is the one the firmware reads; this one is here so a BIOS
   chainload or a manual `configfile` finds a menu where it expects one, and
   so the partition is self-describing if someone goes looking with another
   tool. */
static const char s_add_cfg[] =
    "set timeout=5\n"
    "set default=0\n"
    "\n"
    "menuentry \"HavenDOS " HAVENDOS_VER "\" {\n"
    "    search --no-floppy --set=root --label HAVENDOS\n"
    "    multiboot /boot/havendos.elf mode=desktop gfx=text\n"
    "    boot\n"
    "}\n";
static const char s_add_marker[] = "HavenDOS " HAVENDOS_VER " installed OK\n";

/* ── v0.9.7.9: WHICH FREE SPACE ────────────────────────────────────────
   Kyan, 24 Nov: his disk had two free spaces, 34 GB he was keeping for
   macOS and the 2 GB he made for HavenDOS. This took gpt_find_free()'s
   answer -- the FIRST gap on the disk big enough -- which was the 34 GB
   one, and made a 32 GB partition in it. Nothing was asked, and the one
   screen that showed the size said it in a column he had no reason to
   doubt.

   Two changes. The installer can now be told which free space to use
   (havendos_install_set_gap(), by the gap's first sector; the wizard asks
   whenever there is more than one), and with no choice made it takes the
   SMALLEST free space that fits rather than the first -- the one least
   likely to be somebody's plan for something else. */
static uint64_t s_want_gap;              /* first LBA of the chosen gap, 0 = choose */
void havendos_install_set_gap(uint64_t first_lba){ s_want_gap = first_lba; }
uint64_t havendos_install_get_gap(void){ return s_want_gap; }

/* v0.9.21.8: the same on an MBR disk. 64 MB at least: always FAT32. */
static int mbr_gaps_fit(int disk, gpt_gap_t *out, int max)
{
    mbra_t t; gpt_gap_t all[8];
    int n, i, k = 0;
    if(mbra_scan(add_disk_rd, (void *)(long)disk, inst_disk_sectors(disk), &t) != MBRA_OK) return 0;
    n = mbra_gaps(&t, inst_disk_sectors(disk), all, 8);
    for(i = 0; i < n && k < max; i++)
        if(all[i].sectors >= INSTADD_FAT32_MIN_SECTORS) out[k++] = all[i];
    return k;
}

/* The free spaces on `disk` an install could use, in disk order. */
int havendos_install_gaps(int disk, gpt_gap_t *out, int max)
{
    gpt_gap_t all[16];
    int n, i, k = 0;
    if(!out || max <= 0) return 0;
    { extern int inst_disk_has_gpt(int);
      if(!inst_disk_has_gpt(disk)) return mbr_gaps_fit(disk, out, max); }
    n = gpt_find_gaps(add_disk_rd, (void *)(long)disk, all, 16);
    if(n < 0) return n;
    for(i = 0; i < n && k < max; i++)
        if(all[i].sectors >= INSTADD_MIN_SECTORS + INSTADD_ALIGN) out[k++] = all[i];
    return k;
}

/* The gap to install into: the chosen one if it is still there and big
   enough, else the smallest that is. */
static int pick_gap(int disk, uint64_t need, gpt_gap_t *out)
{
    gpt_gap_t g[16];
    int n = gpt_find_gaps(add_disk_rd, (void *)(long)disk, g, 16), i, best = -1;
    if(n < 0) return GPTW_E_NOTGPT;
    if(s_want_gap){
        for(i = 0; i < n; i++)
            if(g[i].first_lba == s_want_gap){
                if(g[i].sectors < need) return GPTW_E_NOSPACE;
                *out = g[i]; return GPTW_OK;
            }
        /* the chosen space is gone (the table changed): choose again */
    }
    for(i = 0; i < n; i++)
        if(g[i].sectors >= need && (best < 0 || g[i].sectors < g[best].sectors)) best = i;
    if(best < 0) return GPTW_E_NOSPACE;
    *out = g[best];
    return GPTW_OK;
}

/* ── v0.9.21.8: BESIDE ANOTHER SYSTEM ON AN MBR DISK ─────────────────────
   include/mbr_add.h says what is written outside the new partition. The
   order is the additive installer's: the partition is formatted and filled
   first, in space that no table names yet, and only then does the disk learn
   that it exists, in one write. Whatever goes wrong before that write, the
   disk starts what it started before.

   @ is the volume's serial number: the kernel mounts that volume and no
   other as its own (`vol=`). The Windows entry is taken out where nothing
   else starts from the disk. $disk and $hav come from boot/beside/grub.cfg. */
static const char s_mbr_cfg1[] =
    "set timeout=8\n"
    "set default=0\n"
    "set menu_color_normal=light-gray/black\n"
    "set menu_color_highlight=white/red\n"
    "set color_normal=light-gray/black\n"
    "if [ -z \"$hav\" ]; then search --no-floppy --set=hav --label HAVENDOS; export hav; fi\n"
    "\n"
    "menuentry \"HavenDOS\" {\n"
    "    set root=$hav\n"
    "    if [ -f /boot/try3 -a -f /boot/havendos.bak ]; then\n"
    "        multiboot /boot/havendos.bak mode=desktop gfx=text vol=@ rollback=auto\n"
    "    else\n"
    "        multiboot /boot/havendos.elf mode=desktop gfx=text vol=@\n"
    "    fi\n"
    "    boot\n"
    "}\n"
    "\n";
/* Entry 1. With Windows on the disk it is what starts by itself after eight
   seconds, as in the menu for UEFI. */
static const char s_mbr_cfg_win[] =
    "set default=1\n"
    "menuentry \"Windows\" {\n"
    "    set root=$disk\n"
    "    chainloader ($disk)2046+1\n"
    "    boot\n"
    "}\n"
    "\n";
static const char s_mbr_cfg_old[] =
    "menuentry \"The system that was here before\" {\n"
    "    set root=$disk\n"
    "    chainloader ($disk)2046+1\n"
    "    boot\n"
    "}\n"
    "\n";
static const char s_mbr_cfg2[] =
    "menuentry \"HavenDOS (previous version)\" {\n"
    "    set root=$hav\n"
    "    multiboot /boot/havendos.bak mode=desktop gfx=text vol=@\n"
    "    boot\n"
    "}\n"
    "\n"
    "menuentry \"HavenDOS (Classic look)\" {\n"
    "    set root=$hav\n"
    "    multiboot /boot/havendos.elf mode=desktop gfx=text style=classic vol=@\n"
    "    boot\n"
    "}\n"
    "\n"
    "menuentry \"HavenDOS (Shell only)\" {\n"
    "    set root=$hav\n"
    "    multiboot /boot/havendos.elf mode=shell gfx=text vol=@\n"
    "    boot\n"
    "}\n";

static int mbr_code(int r)
{
    switch(r){
    case MBRA_OK:          return INSTADD_OK;
    case MBRA_E_READ:      return INSTADD_E_DISK;
    case MBRA_E_NOTMBR:    return INSTADD_E_NOGPT;
    case MBRA_E_NOSLOT:    return INSTADD_E_MBR_SLOTS;
    case MBRA_E_BOOTAREA:  return INSTADD_E_MBR_AREA;
    case MBRA_E_DYNAMIC:   return INSTADD_E_MBR_DYNAMIC;
    case MBRA_E_BITLOCKER: return INSTADD_E_MBR_BITLOCKER;
    case MBRA_E_WRITE:
    case MBRA_E_CHANGED:   return INSTADD_E_MBR_WRITE;
    case MBRA_E_BROKEN:    return INSTADD_E_MBR_BROKEN;
    default:               return INSTADD_E_MBR_ODD;
    }
}

/* A HavenDOS partition of any kind on an MBR disk: its slot, or -1. */
static int mbr_find_ours(int disk, const mbra_t *t)
{
    uint8_t s[512];
    for(int i = 0; i < 4; i++){
        if(!t->p[i].type) continue;
        if(i == t->ours_slot) return i;
        if(!inst_disk_read(disk, t->p[i].first, s)) continue;
        if(s[510] == 0x55 && s[511] == 0xAA
           && (memcmp(s + 71, "HAVENDOS   ", 11) == 0 || memcmp(s + 43, "HAVENDOS   ", 11) == 0
               || memcmp(s + 3, "HAVEN", 5) == 0)) return i;
    }
    return -1;
}

extern uint32_t entropy_u32(void);           /* kernel/entropy.c */
static int mbr_cfg_add(char *o, int n, const char *t, uint32_t serial)
{
    static const char hx[] = "0123456789ABCDEF";
    for(; *t; t++){
        if(*t != '@'){ o[n++] = *t; continue; }
        for(int i = 0; i < 8; i++){
            if(i == 4) o[n++] = '-';
            o[n++] = hx[(serial >> (28 - 4 * i)) & 15u];
        }
    }
    o[n] = 0;
    return n;
}

static int beside_mbr(int disk, int dry_run, inst_add_t *rep,
                      void (*cb)(int,int,const char*))
{
    static char cfg[sizeof s_mbr_cfg1 + sizeof s_mbr_cfg_old + sizeof s_mbr_cfg_win + sizeof s_mbr_cfg2 + 64];
    void    *ctx = (void *)(long)disk;
    uint64_t dsects = inst_disk_sectors(disk), want;
    gpt_gap_t g[8];
    mbra_t   t;
    uint32_t serial;
    int      r, n, i, best = -1;

    r = mbra_scan(add_disk_rd, ctx, dsects, &t);
    if(r == MBRA_E_NOTMBR)                      return INSTADD_E_NOGPT;
    /* the guard of a GPT whose own sectors are gone: not an MBR disk */
    for(i = 0; i < 4; i++) if(t.s0[446 + i * 16 + 4] == 0xEE) return INSTADD_E_NOGPT;
    rep->mbr = 1;
    if(r != MBRA_OK)                            return mbr_code(r);
    i = mbr_find_ours(disk, &t);
    rep->mbr_others = t.n - (i >= 0);
    if(i >= 0)                                  return INSTADD_E_ALREADY;
    if(!GRUB_AVAILABLE || grub_boot_img_size != 512 || grub_beside_core_img_size <= 512
       || (grub_beside_core_img_size + 511u) / 512u > MBRA_CORE_MAX)
                                                return INSTADD_E_NOIMAGE;
    rep->mbr_slot    = t.free_slot;
    rep->mbr_windows = rep->disk_has_windows = t.windows;
    rep->mbr_starts  = t.starts;
    rep->area_first  = MBRA_CORE_LBA;
    rep->area_last   = MBRA_MARK_LBA;
    r = mbra_check(add_disk_rd, ctx, &t);
    if(r != MBRA_OK)                            return mbr_code(r);

    /* which free space: the chosen one, else the smallest that fits */
    n = mbr_gaps_fit(disk, g, 8);
    for(i = 0; i < n; i++) if(s_want_gap && g[i].first_lba == s_want_gap) best = i;
    if(best < 0)
        for(i = 0; i < n; i++) if(best < 0 || g[i].sectors < g[best].sectors) best = i;
    if(best < 0)                                return INSTADD_E_NOSPACE;
    want = g[best].sectors;
    if(want > INSTADD_MAX_SECTORS) want = INSTADD_MAX_SECTORS;
    rep->gap_first    = g[best].first_lba;
    rep->gap_last     = g[best].last_lba;
    rep->gap_sectors  = g[best].sectors;
    rep->part_first   = g[best].first_lba;
    rep->part_sectors = want;
    rep->part_last    = rep->part_first + want - 1;
    if(!vol_plan((uint32_t)want) || !s_fs32)    return INSTADD_E_GEOM;
    rep->fs_type = 32;
    rep->geom32  = s_geom32;
    rep->vol_cluster_bytes = (uint32_t)vol_cluster_bytes();
    rep->vol_free_bytes    = (vol_data_clusters() - 1u) * vol_cluster_bytes();
    rep->vol_need_bytes    = (uint64_t)rep->kernel_bytes + 6ull * rep->vol_cluster_bytes;
    if(rep->vol_need_bytes > rep->vol_free_bytes) return INSTADD_E_VOLSPACE;
    rep->outside[0] = 0;
    rep->n_outside  = 1;
    rep->plan_ok    = 1;
    if(dry_run){
        if(cb) cb(7, 7, "Preview complete -- nothing was written.");
        return INSTADD_OK;
    }

    /* never the same twice: two disks can have the same free space, and the
       menu of one must not find the volume of the other */
    serial = vol_serial(rep->part_first) ^ entropy_u32();
    n = mbr_cfg_add(cfg, 0, s_mbr_cfg1, serial);
    if(t.starts) n = mbr_cfg_add(cfg, n, t.windows ? s_mbr_cfg_win : s_mbr_cfg_old, serial);
    mbr_cfg_add(cfg, n, s_mbr_cfg2, serial);

    if(cb) cb(1, 7, "Formatting and filling the new partition...");
    r = havendos_install_volume32(disk, rep->part_first, want, serial, cfg);
    if(r != INSTADD_OK)                         return r;
    /* the old sector 0 in a file too, for somebody with a rescue disk */
    if(!v32_open())                             return INSTADD_E_FILES;
    r = v32_put("/BOOT/OLDMBR.BIN", t.s0, 512);
    v32_close();
    if(!r)                                      return INSTADD_E_FILES;

    if(cb) cb(6, 7, "Adding HavenDOS to the start of the disk...");
    r = mbra_commit(add_disk_rd, add_disk_wr, ctx, &t, (uint32_t)rep->part_first, (uint32_t)want,
                    grub_boot_img, grub_beside_core_img, grub_beside_core_img_size);
    if(r != MBRA_OK)                            return mbr_code(r);
    if(cb) cb(7, 7, "Install complete.");
    return INSTADD_OK;
}

int havendos_install_additive(int disk, int dry_run, inst_add_t *rep,
                              void (*cb)(int,int,const char*))
{
    int      total = 7, step = 0;
    gpt_gap_t gap;
    uint64_t  esp_first = 0, esp_sects = 0, esp_reserve = 0;
    int       need_esp = 0;
    uint64_t first, last, want;
    int      r, entry = -1, nw = 0;
    uint64_t written[8];
    uint64_t need_bytes;
    const char *part_cfg = s_blank ? s_gpt_cfg : s_add_cfg;

    if(!rep) return INSTADD_E_DISK;
    memset(rep, 0, sizeof *rep);
    rep->disk = disk;

    if(disk < 0 || disk >= inst_disk_count())  return INSTADD_E_DISK;
    if(!image_acquire())                       return INSTADD_E_NOIMAGE;
    rep->kernel_bytes = s_img_size;
    rep->image_from_system = (s_img_heap != 0);
    if(havendos_install_target_is_self(disk))  return INSTADD_E_SELF;

    /* A live session may look. It may not write -- same rule as the
       whole-disk path, and placed the same way: below every UI, so a new
       caller cannot reach the writes by forgetting to ask. The preview is
       allowed precisely because looking first is the safe thing to do and
       should not require rebooting into a different menu entry. */
    if(!dry_run){
        extern int boot_is_live(void);
        if(boot_is_live())                      return INSTADD_E_LIVE;
        extern int inst_disk_is_readonly(int);
        if(inst_disk_is_readonly(disk))         return INSTADD_E_READONLY;
    }

    /* ── 1: the table, and a gap in it ──────────────────────────── */
    if(cb) cb(step, total, "Reading the partition table...");
    {
        extern int inst_disk_has_gpt(int);
        if(!inst_disk_has_gpt(disk))            return beside_mbr(disk, dry_run, rep, cb);
    }
    /* Before looking for a gap, because after a successful install there is
       no gap -- and "no free space" is then a true answer to the wrong
       question. The disk is not full and it is not broken; it already has
       what the user is trying to put on it. */
    if(havendos_find_existing(disk) >= 0)       return INSTADD_E_ALREADY;

    /* ── v0.8.8.8: IS THERE A BOOT PARTITION AT ALL? ─────────────
       Asked BEFORE the gap is chosen, because the answer changes how
       much of it HavenDOS may have. Until this release the install
       required an EFI System Partition that already existed, which
       on a real machine meant it required Windows. */
    {
        espmk_survey_t sv;
        int sr = espmk_survey(disk, &sv);
        if(sr == ESPMK_OK){
            rep->disk_has_windows = sv.has_windows;
            rep->disk_has_linux   = sv.has_linux;
            rep->disk_n_unused    = sv.n_unused;
            need_esp              = (sv.esp_index < 0);
        } else {
            /* A survey that will not run is not a licence to guess.
               esp_find() further down is the authority either way;
               this only decides whether to RESERVE space. */
            rep->espmk_rc = sr;
            need_esp = 0;
        }
    }
    esp_reserve = need_esp ? (uint64_t)ESPMK_WANT_MB * 2048ull : 0ull;

    r = pick_gap(disk, INSTADD_MIN_SECTORS + esp_reserve, &gap);
    if(r == GPTW_E_NOSPACE && esp_reserve){
        /* Not enough for the ESP we would like. Try the floor before
           refusing the machine outright -- a 48 MB boot partition is
           a working one, and the alternative is no install at all. */
        esp_reserve = (uint64_t)ESPMK_MIN_MB * 2048ull;
        r = pick_gap(disk, INSTADD_MIN_SECTORS + esp_reserve, &gap);
    }
    if(r == GPTW_E_NOSPACE)                     return INSTADD_E_NOSPACE;
    if(r != GPTW_OK)                            return INSTADD_E_NOGPT;

    rep->gap_first   = gap.first_lba;
    rep->gap_last    = gap.last_lba;
    rep->gap_sectors = gap.sectors;
    step++;

    /* ── 2: where exactly the partition goes ────────────────────── */
    /* Aligned up to 1 MB. The gap's own start is wherever the previous
       partition happened to end, and an unaligned partition is slower on
       every SSD and looks wrong in Windows' disk manager, which on a
       machine you have just installed a second operating system onto is
       its own kind of alarming. */
    first = (gap.first_lba + (INSTADD_ALIGN - 1)) / INSTADD_ALIGN
            * INSTADD_ALIGN;
    if(first > gap.last_lba)                    return INSTADD_E_TOOSMALL;

    /* The ESP goes at the FRONT of the gap and HavenDOS after it.
       Front rather than back because the back of a gap is where the
       next partition begins, and a boot partition that has to move
       if the gap is ever extended is a boot partition that will one
       day be moved by somebody who does not know what it is. */
    if(need_esp){
        esp_first = first;
        esp_sects = esp_reserve;
        if(esp_first + esp_sects > gap.last_lba) return INSTADD_E_TOOSMALL;
        first = (esp_first + esp_sects + (INSTADD_ALIGN - 1))
                / INSTADD_ALIGN * INSTADD_ALIGN;
        if(first > gap.last_lba)                 return INSTADD_E_TOOSMALL;
        rep->esp_new_first   = esp_first;
        rep->esp_new_sectors = esp_sects;
    }

    want = gap.last_lba - first + 1;
    if(want > INSTADD_MAX_SECTORS) want = INSTADD_MAX_SECTORS;
    /* A whole number of megabytes, so the last partial megabyte of a gap
       is left free rather than half-claimed. */
    want = want / INSTADD_ALIGN * INSTADD_ALIGN;
    if(want < INSTADD_MIN_SECTORS)              return INSTADD_E_TOOSMALL;
    last = first + want - 1;

    rep->part_first   = first;
    rep->part_last    = last;
    rep->part_sectors = want;

    /* FAT16 to 2047 MB, FAT32 above it -- the same rule, the same
       function, as the whole-disk path. The report carries both the type
       and the geometry of that type, so the preview says which. */
    if(!vol_plan((uint32_t)want))               return INSTADD_E_GEOM;
    rep->fs_type = s_fs32 ? 32 : 16;
    rep->geom    = s_geom;
    rep->geom32  = s_geom32;
    rep->vol_cluster_bytes = (uint32_t)vol_cluster_bytes();
    /* FAT32's root directory is a cluster of the data area; FAT16's is
       not. One cluster is therefore already spent on FAT32. */
    rep->vol_free_bytes = (vol_data_clusters() - (s_fs32 ? 1u : 0u))
                        * vol_cluster_bytes();

    /* What goes in it: the kernel, the menu, two directories, and the
       marker file -- each rounded up to a whole cluster, because that is
       how a filesystem spends space. */
    {
        /* 32-bit arithmetic on purpose: a cluster is at most 32 KB and the
           kernel a few MB, and a 64-bit divide by a variable is a libgcc
           call (__udivdi3) this freestanding kernel does not link. */
        uint32_t cb_bytes = (uint32_t)vol_cluster_bytes();
        uint32_t rnd;
        need_bytes = 0;
        rnd = (rep->kernel_bytes + cb_bytes - 1) / cb_bytes * cb_bytes;
        need_bytes += rnd;
        need_bytes += (uint64_t)cb_bytes * 4u;  /* grub.cfg, /boot, /boot/grub, marker */
        rep->vol_need_bytes = need_bytes;
        if(need_bytes > rep->vol_free_bytes)    return INSTADD_E_VOLSPACE;
    }
    step++;

    /* ── 3: the four sectors outside it ─────────────────────────── */
    /* Asked, not told: gpt_add_partition() with a NULL write function
       does every check and reports exactly which sectors it WOULD write,
       without writing them. The report carries those LBAs whether this is
       a dry run or not, so the numbers shown in the preview are the
       numbers the write then uses. */
    if(cb) cb(step, total, "Planning the partition table change...");
    r = gpt_add_partition(add_disk_rd, 0, (void *)(long)disk,
                          first, last, ADD_TYPE_GUID, "HavenDOS",
                          &entry, written, &nw);
    if(r == GPTW_E_NOSLOT)                      return INSTADD_E_ENTRY;
    if(r != GPTW_OK)                            return INSTADD_E_GPTWRITE;
    rep->gpt_entry  = entry;
    rep->n_outside  = nw > 4 ? 4 : nw;
    for(r = 0; r < rep->n_outside; r++) rep->outside[r] = written[r];
    step++;

    /* ── 4: the EFI System Partition, surveyed ──────────────────── */
    if(cb) cb(step, total, "Checking the EFI System Partition...");
    /* esp_find() mounts it read-only and surveys; then the same install
       that will run for real is run as a dry run, so the preview reports
       the refusal the write would hit rather than merely that an ESP
       exists. */
    if(need_esp){
        /* Dry run, so a preview says whether the ESP could be made
           rather than discovering it at write time -- by which point
           HavenDOS's own partition is already in the table. */
        rep->espmk_rc = espmk_create_at(disk, esp_first, esp_sects, 1,
                                        &rep->esp_new_entry);
        if(rep->espmk_rc != ESPMK_OK)           return INSTADD_E_ESPMAKE;
        /* esp_find() cannot survey a partition that does not exist
           yet, so the ESP checks below are skipped in the plan and
           done for real after it is created. */
        rep->esp_rc = ESP_OK;
    } else {
        rep->esp_rc = esp_find(disk, &rep->esp);
        if(rep->esp_rc != ESP_OK)               return INSTADD_E_ESP;
        rep->esp_rc = esp_install(disk, &rep->esp, entry, 1 /* dry run */);
        if(rep->esp_rc != ESP_OK)               return INSTADD_E_ESP;
    }
    step++;

    /* Everything above is a question. Nothing has been written.
       A dry run stops here with a complete answer. */
    rep->plan_ok = 1;
    if(dry_run){
        if(cb) cb(total, total, "Preview complete -- nothing was written.");
        return INSTADD_OK;
    }

    /* ── 5: the boot partition first, if we are making one ──────── */
    /* Before HavenDOS's own partition, so that if the ESP cannot be
       made the table still has nothing of ours in it. The reverse
       order would leave a HavenDOS partition on somebody's disk that
       nothing can boot. */
    if(need_esp){
        if(cb) cb(step, total, "Creating an EFI System Partition...");
        rep->espmk_rc = espmk_create_at(disk, esp_first, esp_sects, 0,
                                        &rep->esp_new_entry);
        if(rep->espmk_rc != ESPMK_OK)           return INSTADD_E_ESPMAKE;
        rep->esp_created = 1;
    }

    /* ── 5b: add the partition ──────────────────────────────────── */
    if(cb) cb(step, total, "Adding the partition to the table...");
    nw = 0;
    r = gpt_add_partition(add_disk_rd, add_disk_wr, (void *)(long)disk,
                          first, last, ADD_TYPE_GUID, "HavenDOS",
                          &entry, written, &nw);
    if(r != GPTW_OK)                            return INSTADD_E_GPTWRITE;
    step++;

    /* From here the volume is addressed relative to its own start. */
    s_disk         = disk;
    s_part_lba     = first;
    s_next_cluster = 2;
    s_add_dry      = 0;
    s_add_wrote    = 0;
    /* Re-planned rather than copied out of the report: esp_find() and
       espmk above share nothing with this file's state, but the plan is a
       pure function of `want` and recomputing it is the one way the type
       and geometry used to write cannot differ from the ones previewed. */
    if(!vol_plan((uint32_t)want))               return INSTADD_E_GEOM;

    /* ── 6: format and fill ─────────────────────────────────────── */
    if(cb) cb(step, total, s_fs32 ? "Formatting the new partition (FAT32)..."
                                  : "Formatting the new partition (FAT16)...");
    if(s_fs32){
        if(!fat32_format(add_wr, 0, &s_geom32, (uint32_t)first,
                         vol_serial(first), "HAVENDOS"))
            return INSTADD_E_FORMAT;
        if(!v32_open())                         return INSTADD_E_FILES;
        if(!fat32_mkdir("/BOOT") || !fat32_mkdir("/BOOT/GRUB")
           || !v32_put("/BOOT/GRUB/GRUB.CFG", part_cfg,
                       (uint32_t)strlen(part_cfg))){
            v32_close();                        return INSTADD_E_FILES;
        }
        if(cb) cb(step, total, "Copying HavenDOS kernel (please wait)...");
        if(!v32_put("/BOOT/HAVENDOS.ELF", s_img, s_img_size)
           || !v32_put("/HAVENDOS.TXT", s_add_marker,
                       (uint32_t)strlen(s_add_marker))){
            v32_close();                        return INSTADD_E_FILES;
        }
        v32_close();
    } else {
        uint16_t boot_clust, grub_clust;
        if(!fat16_format(add_wr, 0, &s_geom, (uint32_t)first, "HAVENDOS"))
            return INSTADD_E_FORMAT;
        boot_clust = make_dir(0, "BOOT    ", 0);
        if(!boot_clust)                         return INSTADD_E_FILES;
        grub_clust = make_dir(boot_clust, "GRUB    ", boot_clust);
        if(!grub_clust)                         return INSTADD_E_FILES;

        /* The menu on the HavenDOS partition. The UEFI loader on the ESP
           has its own, which is the one the firmware reads; this one is
           here so a BIOS chainload or a manual `configfile` finds a menu
           where it expects one, and so the partition is self-describing
           if someone goes looking with another tool. */
        if(!write_file(grub_clust, "GRUB    ", "CFG",
                       (const uint8_t *)part_cfg, (uint32_t)strlen(part_cfg)))
            return INSTADD_E_FILES;

        if(cb) cb(step, total, "Copying HavenDOS kernel (please wait)...");
        s_progress_cb    = cb;
        s_progress_step  = step;
        s_progress_total = total;
        s_progress_label = "Copying HavenDOS kernel...";
        r = write_file(boot_clust, "HAVENDOS", "ELF", s_img, s_img_size);
        s_progress_cb = 0;
        if(!r)                                  return INSTADD_E_FILES;

        if(!write_file(0, "HAVENDOS", "TXT", (const uint8_t *)s_add_marker,
                       (uint32_t)strlen(s_add_marker)))
            return INSTADD_E_FILES;
    }
    step++;

    /* ── 7: the boot files on the ESP ───────────────────────────── */
    /* Last, deliberately. Until this runs the machine boots exactly as it
       did before -- there is a new partition with an operating system in
       it that nothing points at yet. If any step above failed, nothing
       has been added to the boot path, and the disk still boots Windows
       the way it always did. */
    if(cb) cb(step, total, "Installing boot files on the EFI partition...");
    /* v0.9.20.3: on a disk that had nothing on it, a loader for 32-bit
       UEFI as well. On every other disk: what it always wrote. */
    esp_set_ia32(s_blank);
    rep->esp_rc = esp_install(disk, &rep->esp, entry, 0);
    esp_set_ia32(0);
    if(rep->esp_rc != ESP_OK)                   return INSTADD_E_ESP;

    /* ── read it back ───────────────────────────────────────────── */
    {
        uint8_t v[512];
        if(!inst_rd(0, v))                      return INSTADD_E_VERIFY;
        if(!vol_bpb_ok(v))                      return INSTADD_E_VERIFY;
        /* and that the table really says what we asked it to */
        if(!inst_disk_read(disk, 1, v))         return INSTADD_E_VERIFY;
        if(v[0] != 'E' || v[1] != 'F' || v[2] != 'I' || v[3] != ' ')
                                                return INSTADD_E_VERIFY;
    }

    if(cb) cb(total, total, "Install complete.");
    return INSTADD_OK;
}

/* ── v0.9.6: A FAT32 HAVENDOS VOLUME AT A GIVEN RANGE, FOR `migrate` ───
   fs/migrate.c has already put the partition in the table (or retyped an
   empty one) and knows exactly where it is; this formats it FAT32 --
   always FAT32, whatever its size, because moving off FAT16 is the point
   -- with the serial the boot menu will search for, and writes what an
   install writes: the kernel this system booted, its menu, the marker.

   The same writers as the additive path: add_wr() through inst_wr(),
   v32_wr()'s bound for everything the FAT32 driver writes. Nothing here
   touches the partition table or the ESP. */
uint32_t havendos_vol_serial(uint64_t first){ return vol_serial(first); }

int havendos_install_volume32(int disk, uint64_t first, uint64_t sectors,
                              uint32_t serial, const char *part_cfg)
{
    uint8_t v[512];
    if(disk < 0 || !first || !part_cfg)               return INSTADD_E_DISK;
    if(sectors > 0xFFFFFFFFull)                       return INSTADD_E_GEOM;
    { extern int inst_disk_is_readonly(int);
      if(inst_disk_is_readonly(disk))                 return INSTADD_E_READONLY; }
    if(!image_acquire())                              return INSTADD_E_NOIMAGE;

    s_disk = disk; s_part_lba = first; s_next_cluster = 2;
    s_add_dry = 0; s_add_wrote = 0;
    memset(&s_geom, 0, sizeof s_geom);
    s_fs32 = 1; s_vol_sectors = sectors;
    if(!fat32_geom((uint32_t)sectors, &s_geom32))     return INSTADD_E_GEOM;
    if((uint64_t)s_img_size + 4u * 65536u >
       (uint64_t)s_geom32.clusters * s_geom32.sects_per_clust * 512u)
                                                      return INSTADD_E_VOLSPACE;

    if(!fat32_format(add_wr, 0, &s_geom32, (uint32_t)first, serial, "HAVENDOS"))
        return INSTADD_E_FORMAT;
    if(!v32_open())                                   return INSTADD_E_FILES;
    if(!fat32_mkdir("/BOOT") || !fat32_mkdir("/BOOT/GRUB")
       || !v32_put("/BOOT/GRUB/GRUB.CFG", part_cfg, (uint32_t)strlen(part_cfg))
       || !v32_put("/BOOT/HAVENDOS.ELF", s_img, s_img_size)
       || !v32_put("/HAVENDOS.TXT", s_add_marker, (uint32_t)strlen(s_add_marker))){
        v32_close();                                  return INSTADD_E_FILES;
    }
    v32_close();

    if(!inst_rd(0, v) || !vol_bpb_ok(v))             return INSTADD_E_VERIFY;
    if((v[67] | ((uint32_t)v[68]<<8) | ((uint32_t)v[69]<<16)
        | ((uint32_t)v[70]<<24)) != serial)           return INSTADD_E_VERIFY;
    return INSTADD_OK;
}


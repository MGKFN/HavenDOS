/*
 * iso_installer.c — HavenDOS v0.7.4 ISO Install Wizard
 *
 * v0.7.4 changes:
 *  - Unified disk abstraction: probes VirtIO first, then ATA/SATA.
 *    On real PC hardware with a SATA SSD (Lenovo X140e etc.) the
 *    installer now correctly detects and installs to the ATA drive.
 *  - All version strings updated to v0.7.4.
 *  - Welcome screen no longer says "attach a VirtIO disk" on ATA systems.
 *  - Drive picker shows bus type (VirtIO / ATA) and actual disk size.
 *
 * Flow:
 *   Screen 1: Welcome
 *   Screen 2: Drive picker
 *   Screen 3b: Terms of Service
 *   Screen 3: Partition layout preview + YES confirm
 *   Screen 4: Progress bar
 *   Screen 5: Done → countdown → reboot
 */

#include "../include/vga.h"
#include "../include/instdisk.h"
#include "../include/blkdev.h"
#include "../include/machine.h"
#include "version.h"
#include "../include/string.h"
#include "../include/types.h"
#include "../include/install_add.h"
#include "../include/esp.h"
#include "../include/mbr_add.h"
#include "../include/stordiag.h"

extern int      keyboard_waitchar(void);
extern void     sleep_ms(uint32_t);
extern void     utoa(uint32_t, char*, int);

/* ── No driver is named here any more, v0.8.6 ───────────────────
   Fifteen extern declarations stood here -- every VirtIO and ATA entry
   point this file used to dispatch to directly. fs/blkdev.c owns the
   dispatch now, so the installer names no driver at all and
   tools/check_blk_dispatch.py keeps it that way.

   They were already dead when that check first ran and it found them,
   which is the small version of the thing it exists for: a declaration
   of a function nobody calls is an invitation to call it. */

/* ── Install API (install.c) ────────────────────────────────────── */
extern int havendos_install_to_drive(int, void(*)(int,int,const char*));

/* ── The disk table moved to fs/blkdev.c in v0.8.6 ───────────────
 *
 * It used to be here: a disk_entry_t table, a four-way disk_is_readonly(),
 * a disk_scan() that probed four buses and a disk_read/disk_write pair
 * that switched on the bus for every sector.
 *
 * When 0.8.6 came to add USB mass storage, a grep for "every place that
 * chooses a bus" found THREE such switches -- this one, fs/fat16.c's and
 * fs/fat32.c's -- holding four, four and TWO buses. fs/fat32.c could not
 * see an NVMe or an AHCI disk at all, two releases after "the installer
 * had one block layer and the filesystem had another" was declared
 * fixed. The two SCAN orders disagreed as well, so on a machine where
 * both the NVMe and the legacy ATA ports answered, this file called the
 * NVMe disk 0 and the filesystem bound itself to the ATA one.
 *
 * include/blkdev.h carries the whole argument. What is left here is the
 * installer: screens, partition planning, and the GPT questions that
 * live above a sector. The three names below are kept as one-line
 * aliases rather than renamed at 30 call sites, so this release's diff
 * is the block layer and not a rename.
 */
static int      disk_scan(void)        { return blk_scan(); }
static int      disk_read (int i, uint64_t lba, uint8_t *b)       { return blk_read(i, lba, b); }
static int      disk_write(int i, uint64_t lba, const uint8_t *b) { return blk_write(i, lba, b); }
static uint64_t disk_sectors(int i)    { return blk_sectors(i); }
static int      disk_is_readonly(int i){ return blk_readonly(i); }

/* ── What can be done with each disk ─────────────────────────────────
   Until 0.8.2 this was one question with one answer: a GPT disk was
   refused, because the only installer there was begins by zeroing the
   first 64 sectors and the last 33. There are two installers now, and
   which one applies -- or whether neither does -- depends on the disk.

   The answer is worked out ONCE, after the scan, and cached. The picker
   below redraws on every keypress, and re-reading a partition table
   sixty times a second to decide what colour to paint a row is a way to
   make a disk sound unhealthy.

   havendos_install_additive() with dry_run is what answers it: the same
   code path the install itself takes, so a row that says there is room
   is a row the install agrees with. */
#define DMODE_WIPE     0   /* no GPT: the whole-disk installer, destructive */
#define DMODE_ADD      1   /* usable free space: install beside what is there */
#define DMODE_PREVIEW  2   /* ...but no write path to this bus yet          */
#define DMODE_NOROOM   3   /* GPT, and nowhere to put a partition           */
#define DMODE_SMALL    4   /* too small for either                          */
#define DMODE_DONE     5   /* HavenDOS is already on it -- not an error     */
#define DMODE_SELF     6   /* v0.9.4: the disk this installed system runs on */

/* v0.9.4 "Prometheus": this wizard runs from an installed system as well as
   from the ISO -- `install`, or the desktop's Install icon. Then it copies
   the system's own /boot/havendos.elf, refuses the disk it is running from,
   and returns instead of rebooting. */
#include "../include/sysvol.h"
static int from_system(void){
    extern int boot_is_live(void);
    return !boot_is_live() && sysvol_kind() != SYSVOL_NONE;
}

/* Sized from the registry, not from a local constant. The old table held
   8 and these three held 8; fs/blkdev.c holds 16, because a hub of sticks
   fits now. Three arrays indexed by a disk number that can reach 15 while
   they hold 8 is a stack overwrite on the screen that asks a person to
   confirm an irreversible write, so the bound is taken from the one place
   that decides it. */
static int        g_dmode[BLK_MAX_DEV];
static inst_add_t g_dplan[BLK_MAX_DEV];
static int        g_dplan_rc[BLK_MAX_DEV];

/* defined below, beside the other GPT helpers */
int inst_disk_has_gpt(int i);

/* v0.9.19.3: an MBR disk -- a memory stick with an ordinary FAT32
   partition -- was labelled "no partition table". It has one; it is not
   GPT, and the whole-disk installer still wipes it. Say which. */
static int g_dmbr[BLK_MAX_DEV];
static int g_dblank[BLK_MAX_DEV];   /* v0.9.20.3: nothing on it: GPT, UEFI and BIOS */
static int disk_has_mbr_parts(int i){
    static uint8_t s0[512];
    if(!blk_read(i, 0, s0) || s0[510] != 0x55 || s0[511] != 0xAA) return 0;
    for(int k = 0; k < 4; k++){
        uint8_t t = s0[446 + k * 16 + 4];
        if(t && t != 0xEE) return 1;              /* 0xEE is GPT's guard */
    }
    return 0;
}

static void plan_disks(void)
{
    for(int i = 0; i < blk_count(); i++){
        uint32_t mb = (uint32_t)(blk_sectors(i) / 2048);
        g_dplan_rc[i] = INSTADD_E_DISK;
        memset(&g_dplan[i], 0, sizeof g_dplan[i]);

        if(havendos_install_target_is_self(i)){
            g_dmode[i] = DMODE_SELF;
            continue;
        }
        if(!inst_disk_has_gpt(i)){
            g_dmode[i] = (mb < 15) ? DMODE_SMALL : DMODE_WIPE;
            g_dmbr[i] = disk_has_mbr_parts(i);
            g_dblank[i] = g_dmode[i] == DMODE_WIPE && !g_dmbr[i] && havendos_install_blank(i);
            /* v0.9.21.8: a disk with old-style partitions is not only for
               erasing. DMODE_WIPE with g_dmbr set means "only erasing is
               possible", and g_dplan_rc says why. */
            if(g_dmode[i] == DMODE_WIPE && g_dmbr[i]){
                havendos_install_set_gap(0);
                g_dplan_rc[i] = havendos_install_additive(i, 1, &g_dplan[i], 0);
                if(g_dplan_rc[i] == INSTADD_OK)
                    g_dmode[i] = disk_is_readonly(i) ? DMODE_PREVIEW : DMODE_ADD;
                else if(g_dplan_rc[i] == INSTADD_E_ALREADY && g_dplan[i].mbr_others)
                    g_dmode[i] = DMODE_DONE;
            }
            continue;
        }
        /* A GPT disk. Ask the additive installer what it would do. */
        havendos_install_set_gap(0);     /* v0.9.7.9: each disk planned on its own */
        g_dplan_rc[i] = havendos_install_additive(i, 1, &g_dplan[i], 0);
        if(g_dplan_rc[i] == INSTADD_E_ALREADY)
            g_dmode[i] = DMODE_DONE;
        else if(g_dplan_rc[i] == INSTADD_OK)
            g_dmode[i] = disk_is_readonly(i) ? DMODE_PREVIEW : DMODE_ADD;
        else if(g_dplan_rc[i] == INSTADD_E_READONLY)
            g_dmode[i] = DMODE_PREVIEW;
        else
            g_dmode[i] = DMODE_NOROOM;
    }
}

/* LBAs on a 512 GB disk run past 1,000,000,000 and utoa() takes a
   uint32_t, which covers up to 2 TB. Past that the number printed would be
   wrong rather than missing, so it is clamped and marked instead: a wrong
   sector number on the screen that promises which sectors get written is
   worse than no number. */
/* ── The bus label ────────────────────────────────────────────────
   fs/blkdev.c owns the words themselves now -- one string per bus, in
   that bus's ops table, which is a shape tools/check_bus_label.py can
   guard. The two functions that used to be here were the "in one place"
   of v0.8.3.1 and v0.8.5.4, and the place was a static function inside
   this file, behind a wall of VGA and keyboard code: fs/fat16.c could
   not call it and did not, and tests/test_diskname.c had to carry a COPY
   kept in step by a build check. Neither is true any more. */
const char *inst_disk_bus_name(int i){ return blk_bus_name(i); }

void inst_disk_bus_counts(int *ide, int *sata, int *nvme, int *virtio){
    blk_bus_counts(ide, sata, nvme, virtio, 0);
}
static vga_color_t bus_col(int drive){
    switch(blk_kind(drive)){
        case BLK_BUS_AHCI:
        case BLK_BUS_ATA:  return VGA_LIGHT_GREEN;
        case BLK_BUS_NVME: return VGA_YELLOW;
        /* A removable disk gets its own colour, because the one screen
           that matters here asks a person to confirm which disk is about
           to be written and "the stick" versus "the laptop's drive" is
           the distinction they actually care about. */
        case BLK_BUS_USB:  return VGA_LIGHT_MAGENTA;
        default:           return VGA_LIGHT_CYAN;
    }
}
/* "(NVMe)" into a caller buffer of at least 10 bytes. */
static void bus_paren(int drive, char *out){
    const char *n = blk_bus_name(drive); int i = 0;
    out[i++] = '(';
    while(*n) out[i++] = *n++;
    out[i++] = ')'; out[i] = 0;
}

static void lba_str(uint64_t v, char *buf)
{
    if(v > 0xFFFFFFFFull){ buf[0]='>'; buf[1]='4'; buf[2]='G'; buf[3]=0; return; }
    utoa((uint32_t)v, buf, 10);
}

/* Expose to install.c via extern symbols */
int      inst_disk_count(void)               { return blk_count(); }
/* ...and to the desktop installer, which used to run its own VirtIO-only scan
   and hand havendos_install_to_drive() a VirtIO index.  That index only ever
   matched a unified one while VirtIO was the only bus, so on an IDE machine
   the desktop app reported "No VirtIO drives found" next to a perfectly good
   disk the ISO installer could see. */
int      inst_disk_scan(void)                { return disk_scan(); }
int      inst_disk_is_ata(int i)             { return blk_kind(i) == BLK_BUS_ATA; }
int      inst_disk_is_nvme(int i)            { return blk_kind(i) == BLK_BUS_NVME; }
int      inst_disk_is_readonly(int i)        { return disk_is_readonly(i); }
/* v0.9.4: the disk the system volume was mounted from -- the one an
   installed system must not install over. blk_boot_dev() is the question
   fat16_init() and fat32_init() asked, so the answers cannot differ. */
int      inst_disk_is_boot(int i)            { return i == blk_boot_dev(); }

/* Does this disk carry a GUID Partition Table?  Checked by reading LBA 1,
   so it works on any bus the scan found. */
#include "gpt.h"
static int gpt_rd(void *ctx, uint64_t lba, void *buf){
    int i = (int)(long)ctx;
    return disk_read(i, lba, (uint8_t*)buf) ? 0 : -1;
}
int inst_disk_has_gpt(int i){
    if(i < 0 || i >= blk_count()) return 0;
    return gpt_present(gpt_rd, (void*)(long)i);
}
int inst_disk_gpt_parts(int i, gpt_part_t *out, int max){
    if(i < 0 || i >= blk_count()) return 0;
    return gpt_scan(gpt_rd, (void*)(long)i, out, max);
}
uint8_t  inst_disk_bus(int i)                { return blk_pci_bus(i); }
uint8_t  inst_disk_dev(int i)                { return blk_pci_dev(i); }
int      inst_disk_read(int i, uint64_t lba, uint8_t *b)        { return disk_read(i,lba,b); }
int      inst_disk_write(int i, uint64_t lba, const uint8_t *b) { return disk_write(i,lba,b); }
uint64_t inst_disk_sectors(int i)            { return disk_sectors(i); }

/* ── Palette ─────────────────────────────────────────────────────── */
#define HDR_BG   VGA_BLUE
#define HDR_FG   VGA_WHITE
#define BODY_BG  VGA_BLACK
#define BODY_FG  VGA_LIGHT_GREY
#define ACC      VGA_LIGHT_CYAN
#define WARN     VGA_LIGHT_RED
#define OK_COL   VGA_LIGHT_GREEN
#define SEL_BG   VGA_CYAN
#define SEL_FG   VGA_BLACK

/* v0.9.19.4: why the highlighted disk cannot be used, and what would
   change that -- which is only sometimes making room. */
static void noroom_reason(int i, int row)
{
    int rc = g_dplan_rc[i];
    vga_puts_at(havendos_install_add_strerror(rc),6,row,WARN,BODY_BG);
    if(rc == INSTADD_E_NOSPACE || rc == INSTADD_E_TOOSMALL || rc == INSTADD_E_VOLSPACE){
        vga_puts_at("Shrink a partition in Windows' Disk Management "
                    "to make room, then retry.",6,row+1,VGA_LIGHT_GREY,BODY_BG);
    } else if(rc == INSTADD_E_ESP){
        vga_puts_at(esp_strerror(g_dplan[i].esp_rc),6,row+1,BODY_FG,BODY_BG);
        vga_puts_at("Nothing was written to this disk.",6,row+2,VGA_LIGHT_GREY,BODY_BG);
    } else {
        vga_puts_at("Nothing was written to this disk.",6,row+1,VGA_LIGHT_GREY,BODY_BG);
    }
}

/* ── Helpers ─────────────────────────────────────────────────────── */
static void cls(void){
    for(int y=0;y<25;y++)
        for(int x=0;x<80;x++)
            vga_putchar_at(' ',x,y,BODY_FG,BODY_BG);
}

static void hdr(const char *title, int step, int total){
    for(int x=0;x<80;x++) vga_putchar_at(' ',x,0,HDR_FG,HDR_BG);
    vga_puts_at(" HavenDOS " HAVENDOS_VER " Installer",0,0,HDR_FG,HDR_BG);
    char sb[20]; int si=0;
    sb[si++]='S';sb[si++]='t';sb[si++]='e';sb[si++]='p';sb[si++]=' ';
    sb[si++]='0'+step; sb[si++]='/'; sb[si++]='0'+total; sb[si]=0;
    vga_puts_at(sb,72,0,VGA_LIGHT_CYAN,HDR_BG);
    for(int x=0;x<80;x++) vga_putchar_at(' ',x,1,VGA_DARK_GREY,BODY_BG);
    vga_puts_at(title,2,1,ACC,BODY_BG);
}

static void footer(const char *hint){
    for(int x=0;x<80;x++) vga_putchar_at(' ',x,24,HDR_FG,HDR_BG);
    vga_puts_at(hint,2,24,VGA_LIGHT_CYAN,HDR_BG);
}

/* 0.9.5.1: a panel edge -- a solid band across the top, nothing else --
   instead of a dashed rectangle. */
static void box(int x,int y,int w,int h){
    for(int i=x;i<x+w;i++){
        vga_putchar_at(' ',i,y,VGA_BLACK,VGA_CYAN);
        vga_putchar_at(' ',i,y+h-1,VGA_DARK_GREY,BODY_BG);
    }
    for(int j=y+1;j<y+h-1;j++){
        vga_putchar_at(' ',x,j,VGA_DARK_GREY,BODY_BG);
        vga_putchar_at(' ',x+w-1,j,VGA_DARK_GREY,BODY_BG);
    }
}

/* Words wrapped to w columns; the row after the last one. */
static int text_wrap(const char *s, int x, int y, int w, vga_color_t fg){
    char l[80];
    while(*s && y < 24){
        int n = 0, cut = 0;
        while(*s == ' ') s++;
        while(s[n] && n < w && n < 79){ if(s[n] == ' ') cut = n; n++; }
        if(!s[n]) cut = n;                     /* the rest fits */
        if(!cut) cut = n;
        memcpy(l, s, (uint32_t)cut); l[cut] = 0;
        vga_puts_at(l, x, y++, fg, BODY_BG);
        s += cut;
    }
    return y;
}

static void puts_center(const char *s, int row, vga_color_t fg, vga_color_t bg){
    int len=(int)strlen(s);
    int x=(80-len)/2; if(x<0)x=0;
    vga_puts_at(s,x,row,fg,bg);
}

/* ── Progress callback ───────────────────────────────────────────── */
static int g_prog_row=0;
static void prog_cb(int step, int total, const char *msg){
    int bar_w=60;
    int filled=(step*bar_w)/total;
    for(int x=0;x<bar_w;x++)
        vga_putchar_at(x<filled?' ':'.',10+x,g_prog_row,
                       VGA_DARK_GREY,x<filled?VGA_GREEN:BODY_BG);
    char pct[8]; utoa((uint32_t)(step*100/total),pct,10);
    int pl=(int)strlen(pct);
    vga_puts_at("   ",71,g_prog_row,BODY_FG,BODY_BG);
    vga_puts_at(pct,71,g_prog_row,ACC,BODY_BG);
    vga_putchar_at('%',71+pl,g_prog_row,ACC,BODY_BG);
    char padmsg[72]; int ml=(int)strlen(msg);
    for(int i=0;i<71;i++) padmsg[i]=(i<ml)?msg[i]:' ';
    padmsg[71]=0;
    vga_puts_at(padmsg,4,g_prog_row+1,BODY_FG,BODY_BG);
}

/* ── Screen 1: Welcome ───────────────────────────────────────────── */
static void screen_welcome(void){
    cls(); hdr("Welcome",1,6);
    footer(from_system() ? "Press ENTER to continue  |  ESC to go back"
                         : "Press ENTER to continue  |  ESC to reboot");

    box(10,3,60,7);
    puts_center("HavenDOS " HAVENDOS_VER,5,ACC,BODY_BG);
    puts_center("TechHaven Studios",6,VGA_DARK_GREY,BODY_BG);

    if(from_system()){
        vga_puts_at("You are running HavenDOS from this computer's disk.",6,12,BODY_FG,BODY_BG);
        vga_puts_at("It can install itself onto ANOTHER disk.",6,13,BODY_FG,BODY_BG);
        vga_puts_at("The installer will:",6,15,BODY_FG,BODY_BG);
        vga_puts_at(". Partition and format a disk of your choice",8,16,VGA_LIGHT_GREY,BODY_BG);
        vga_puts_at(". Copy this system's own kernel, /boot/havendos.elf",8,17,VGA_LIGHT_GREY,BODY_BG);
        vga_puts_at(". Leave the disk it is running from alone",8,18,VGA_LIGHT_GREY,BODY_BG);
    } else {
        vga_puts_at("You have booted from the HavenDOS install ISO.",6,12,BODY_FG,BODY_BG);
        /* v0.9.15: this said the live desktop was not available -- the ISO's
           first boot entry has been a live session since 0.8.x */
        vga_puts_at("To try it first without installing, choose the first entry",6,13,VGA_DARK_GREY,BODY_BG);
        vga_puts_at("in the boot menu: a live session that touches no disk.",6,14,VGA_DARK_GREY,BODY_BG);
        vga_puts_at("The installer will:",6,15,BODY_FG,BODY_BG);
        vga_puts_at(". Partition and format a disk of your choice",8,16,VGA_LIGHT_GREY,BODY_BG);
        vga_puts_at(". Write the HavenDOS bootloader and kernel",8,17,VGA_LIGHT_GREY,BODY_BG);
        vga_puts_at(". Reboot into the installed system automatically",8,18,VGA_LIGHT_GREY,BODY_BG);
    }

    /* v0.8.5.4 -- what was actually found, named by the one function
       that knows every bus.

       This used to test two booleans, has_virtio and has_ata, and fall
       through to "WARNING: No disks found" for anything else. On a
       laptop whose only disk is NVMe -- which is most laptops now --
       that printed a red warning directly above a green line saying a
       disk had been found and would be auto-selected. Both lines were
       generated from the same scan. */
    {
        int n = inst_disk_count();
        if(n <= 0){
            vga_puts_at("WARNING: No disks found. Attach a disk and reboot.",
                        6,20,WARN,BODY_BG);
        } else {
            char line[64];
            int p = 0, k;
            const char *w;
            /* "Found: 1 NVMe disk." / "Found: 2 disks (NVMe, SATA)." */
            w = "Found: "; for(k=0;w[k];k++) line[p++]=w[k];
            { char nb[12]; utoa((uint32_t)n,nb,10);
              for(k=0;nb[k];k++) line[p++]=nb[k]; }
            line[p++]=' ';
            if(n == 1){
                w = inst_disk_bus_name(0);
                for(k=0;w[k];k++) line[p++]=w[k];
                w = " disk."; for(k=0;w[k];k++) line[p++]=w[k];
            } else {
                w = "disks."; for(k=0;w[k];k++) line[p++]=w[k];
            }
            line[p] = 0;
            vga_puts_at(line,6,20,OK_COL,BODY_BG);
        }
    }
}

/* ── Screen 2: Drive picker ─────────────────────────────────────── */
/* ── This disk already has HavenDOS on it ───────────────────────────
   Its own screen rather than a line of red text that disappears after
   three seconds. The first version reported this case as "no free space
   on this disk -- shrink a partition in Windows first", which is true
   (the gap became the HavenDOS partition) and reads as though the disk
   has been damaged. Someone went looking for a fault in a machine that
   had just worked. */
static void screen_already_installed(int drive)
{
    char b[12];
    cls(); hdr("Already Installed", 2, 6);
    footer("Press any key to go back");

    vga_puts_at("HavenDOS is already installed on disk",6,4,BODY_FG,BODY_BG);
    utoa((uint32_t)drive,b,10);
    vga_puts_at(b,43,4,ACC,BODY_BG);
    vga_putchar_at('.',44,4,BODY_FG,BODY_BG);

    vga_puts_at("Nothing is wrong with it. The free space this installer "
                "would have used",6,6,OK_COL,BODY_BG);
    vga_puts_at("is now the HavenDOS partition, which is why there is none "
                "left.",6,7,OK_COL,BODY_BG);

    box(10,9,60,8);
    vga_puts_at("To use it:      shut down, remove the install media,",
                12,10,BODY_FG,BODY_BG);
    vga_puts_at("                and boot the disk.",12,11,BODY_FG,BODY_BG);
    vga_puts_at("To upgrade it:  boot it and run `update`.",
                12,13,BODY_FG,BODY_BG);
    vga_puts_at("To start over:  delete the HavenDOS partition from the",
                12,15,BODY_FG,BODY_BG);
    vga_puts_at("                other operating system, then come back.",
                12,16,BODY_FG,BODY_BG);

    vga_puts_at("Installing a second copy is refused on purpose: two "
                "partitions",6,19,VGA_LIGHT_GREY,BODY_BG);
    vga_puts_at("labelled HAVENDOS would make the boot menu's "
                "`search --label` pick",6,20,VGA_LIGHT_GREY,BODY_BG);
    vga_puts_at("whichever it found first.",6,21,VGA_LIGHT_GREY,BODY_BG);
    keyboard_waitchar();
}

/* v0.9.21.8: the same for an MBR disk that HavenDOS shares. Its partition is
   hidden from Windows, so "delete HAVENDOS there" would not be findable. */
static const char S_ALREADY_MBR[] =
    "HavenDOS is already on this disk, beside what else is on it.\n\n"
    "# What you can do\n"
    "- To use it: take the install stick out, start from the disk and choose HavenDOS in the menu.\n"
    "- To upgrade it: start it and run Updates.\n"
    "- To remove it: start it, open the Terminal and type uninstall. The computer then starts as it did before HavenDOS.\n";
static void screen_already_beside(int drive)
{
    (void)drive;
    cls(); hdr("Already Installed", 2, 6);
    footer("Press any key to go back");
    int y = text_wrap("HavenDOS is already on this disk, beside what else is on it.",6,4,68,OK_COL) + 1;
    y = text_wrap("To use it: take the install stick out, start from the disk and choose HavenDOS in the menu.",6,y,68,BODY_FG) + 1;
    y = text_wrap("To upgrade it: start it and run `update`.",6,y,68,BODY_FG) + 1;
    text_wrap("To remove it: start it and run `uninstall`. The computer then starts as it did before HavenDOS.",6,y,68,BODY_FG);
    keyboard_waitchar();
}

/* ── How many rows this screen has ────────────────────────────────
   The list is drawn from row 8 and the two hint lines go under it, so ten
   rows is what fits in 25. That was never a constraint before: the disk
   table held 8, so every disk the scan could find was a disk this screen
   could draw, and `i < 10` was slack.

   fs/blkdev.c holds 16 -- a hub of sticks fits now -- and the slack is
   gone. The draw loop stopped at 10 while the DOWN key stopped at
   ndisks-1, so on a machine with eleven disks the selection could move
   onto a row that was never painted: an installer whose cursor is
   somewhere the user cannot see, on the screen before the one that asks
   them to type YES. Raising a bound in one file made a screen in another
   lie, which is the shape of bug this tree keeps paying for.

   One constant, used by the draw loop AND the key handler, so they cannot
   disagree again. */
#define PICK_MAX_ROWS 10

/* ── v0.9.7.9: WHICH FREE SPACE ────────────────────────────────────────
   Kyan's laptop had two: 34 GB kept for macOS and 2 GB made for HavenDOS.
   The installer took the first on the disk, the 34 GB one, and made a
   32 GB partition in it without asking. Now, when a disk has more than one
   free space an install fits in, this screen lists them -- size, where on
   the disk, what is either side -- and the person picks. The bar starts on
   the SMALLEST, which is also what an install does with no choice made.
   Returns 1 with the choice set (and the plan redone), 0 for ESC. */
static void mb_or_gb(uint64_t sectors, char *out){
    uint64_t mb = sectors / 2048ull;
    if(mb >= 1024){
        uint32_t g = (uint32_t)(mb / 1024), f = (uint32_t)((mb % 1024) * 10 / 1024);
        utoa(g, out, 10); int l = (int)strlen(out);
        out[l++] = '.'; utoa(f, out + l, 10); strcat(out, " GB");
    } else { utoa((uint32_t)mb, out, 10); strcat(out, " MB"); }
}
static const char *part_beside(const gpt_part_t *p, int n, uint64_t lba, int before){
    for(int i = 0; i < n; i++){
        if(before  && p[i].last_lba + 1 <= lba && lba - p[i].last_lba <= 4096) return p[i].name[0] ? p[i].name : "a partition";
        if(!before && p[i].first_lba >= lba && p[i].first_lba - lba <= 4096) return p[i].name[0] ? p[i].name : "a partition";
    }
    return before ? "the start of the disk" : "the end of the disk";
}
/* The partitions of a disk, whichever table it has. An MBR has no names, so
   these get one: "partition 2 (NTFS, 433.1 GB)". */
static int disk_parts(int drive, gpt_part_t *out, int max){
    mbra_t t; uint8_t s[512]; char sz[16];
    int n = 0;
    if(inst_disk_has_gpt(drive)) return inst_disk_gpt_parts(drive, out, max);
    if(mbra_scan(gpt_rd, (void*)(long)drive, disk_sectors(drive), &t) != MBRA_OK) return 0;
    for(int i = 0; i < 4 && n < max; i++){
        const char *k;
        if(!t.p[i].type) continue;
        memset(&out[n], 0, sizeof out[n]);
        out[n].first_lba = t.p[i].first;
        out[n].last_lba  = (uint64_t)t.p[i].first + t.p[i].count - 1;
        out[n].slot = i;
        switch(t.p[i].type){
        case 0x05: case 0x0F: k = "extended"; break;
        case 0x27:            k = "recovery"; break;
        case 0x82:            k = "Linux swap"; break;
        case 0x83:            k = "Linux"; break;
        default:
            k = "other";
            if(disk_read(drive, t.p[i].first, s)){
                if(!memcmp(s + 3, "NTFS", 4)) k = "NTFS";
                else if(!memcmp(s + 3, "EXFAT", 5)) k = "exFAT";
                else if(!memcmp(s + 82, "FAT32", 5)) k = "FAT32";
                else if(!memcmp(s + 54, "FAT", 3)) k = "FAT";
            }
        }
        strcpy(out[n].name, "partition ");
        utoa((uint32_t)i + 1, out[n].name + 10, 10);
        strcat(out[n].name, " ("); strcat(out[n].name, k); strcat(out[n].name, ", ");
        mb_or_gb(t.p[i].count, sz); strcat(out[n].name, sz); strcat(out[n].name, ")");
        n++;
    }
    return n;
}
static int screen_gap_picker(int drive){
    gpt_gap_t g[8];
    static gpt_part_t parts[GPT_MAX_PARTS];
    int n = havendos_install_gaps(drive, g, 8), sel = 0, np;
    if(n <= 1) return 1;                      /* one choice is no choice */
    np = disk_parts(drive, parts, GPT_MAX_PARTS);
    if(np < 0) np = 0;
    for(int i = 1; i < n; i++) if(g[i].sectors < g[sel].sectors) sel = i;
    for(;;){
        cls(); hdr("Choose the Free Space",2,6);
        footer("Up/Down=select  ENTER=use this one  ESC=back to the disks");
        vga_puts_at("This disk has more than one free space. HavenDOS goes in ONE of them",6,3,BODY_FG,BODY_BG);
        vga_puts_at("and uses up to 32 GB of it; the rest stays free. Pick the one you",6,4,BODY_FG,BODY_BG);
        vga_puts_at("made for HavenDOS -- another may be meant for something else.",6,5,VGA_YELLOW,BODY_BG);
        vga_puts_at("  Size        Where on the disk     Between",6,7,ACC,BODY_BG);
        for(int i = 0; i < n; i++){
            char sz[16], at[24], pos[16];
            int y = 9 + i * 2, on = (i == sel);
            vga_color_t fg = on ? VGA_WHITE : BODY_FG, bg = on ? VGA_BLUE : BODY_BG;
            for(int x = 6; x < 76; x++){ vga_putchar_at(' ',x,y,fg,bg); vga_putchar_at(' ',x,y+1,fg,bg); }
            mb_or_gb(g[i].sectors, sz);
            strcpy(at, "at "); mb_or_gb(g[i].first_lba, pos); strcat(at, pos);
            vga_puts_at(on ? ">" : " ", 6, y, ACC, bg);
            vga_puts_at(sz, 8, y, on ? VGA_YELLOW : fg, bg);
            vga_puts_at(at, 20, y, fg, bg);
            vga_puts_at(part_beside(parts, np, g[i].first_lba, 1), 42, y, fg, bg);
            vga_puts_at("and", 38, y + 1, VGA_DARK_GREY, bg);
            vga_puts_at(part_beside(parts, np, g[i].last_lba + 1, 0), 42, y + 1, fg, bg);
        }
        {
            char sz[16], line[72];
            uint64_t use = g[sel].sectors; if(use > INSTADD_MAX_SECTORS) use = INSTADD_MAX_SECTORS;
            mb_or_gb(use, sz);
            strcpy(line, "HavenDOS would use about "); strcat(line, sz); strcat(line, " of the highlighted space.");
            vga_puts_at(line, 6, 10 + n * 2, OK_COL, BODY_BG);
        }
        int c = keyboard_waitchar();
        if(c == 27) return 0;
        if(c == 0x148 && sel > 0) sel--;
        if(c == 0x150 && sel < n - 1) sel++;
        if(c == '\n' || c == '\r'){
            havendos_install_set_gap(g[sel].first_lba);
            g_dplan_rc[drive] = havendos_install_additive(drive, 1, &g_dplan[drive], 0);
            return 1;
        }
    }
}

static int screen_drive_picker(int ndisks){
    int sel=0;
    int nshow = ndisks < PICK_MAX_ROWS ? ndisks : PICK_MAX_ROWS;

    while(1){
        cls(); hdr("Select Target Disk",2,6);
        footer("Up/Down=select  ENTER=confirm  ESC=cancel");

        vga_puts_at("Choose the disk to install HavenDOS on.",6,3,BODY_FG,BODY_BG);
        /* This used to say the selected disk would be COMPLETELY WIPED, for
           every disk, because that was the only thing the installer could
           do. It is now true of some disks and false of others, and a
           warning that is false half the time is worse than none: it is
           the Notes column, per row, that says which. */
        vga_puts_at("A disk with a partition table keeps it - HavenDOS goes "
                    "in the free space.",6,4,BODY_FG,BODY_BG);
        vga_puts_at("A disk with no partition table is WIPED. Read the Notes "
                    "column.",6,5,VGA_YELLOW,BODY_BG);

        vga_puts_at("  #  Size       Type     Bus  Dev  Notes",6,6,ACC,BODY_BG);
        for(int x=6;x<74;x++) vga_putchar_at(' ',x,7,VGA_DARK_GREY,BODY_BG);

        for(int i=0;i<nshow;i++){
            uint64_t sects=disk_sectors(i);
            uint32_t mb=(uint32_t)(sects/2048);
            uint32_t gb_int=mb/1024, gb_frac=(mb%1024)*10/1024;

            int is_sel=(i==sel);
            vga_color_t fg=is_sel?SEL_FG:BODY_FG;
            vga_color_t bg=is_sel?SEL_BG:BODY_BG;

            for(int x=6;x<74;x++) vga_putchar_at(' ',x,8+i,fg,bg);
            vga_putchar_at(is_sel?'>':' ',6,8+i,is_sel?OK_COL:BODY_FG,bg);

            char ns[4]; utoa((uint32_t)i,ns,10);
            vga_puts_at(ns,8,8+i,fg,bg);

            /* Size */
            char szs[12];
            if(gb_int>0){
                utoa(gb_int,szs,10);
                int sl=(int)strlen(szs); szs[sl]='.'; sl++;
                utoa(gb_frac,szs+sl,10); sl++;
                szs[sl]='G'; szs[sl+1]='B'; szs[sl+2]=0;
            } else {
                utoa(mb,szs,10);
                int sl=(int)strlen(szs); szs[sl]='M'; szs[sl+1]='B'; szs[sl+2]=0;
            }
            int sl=(int)strlen(szs);
            while(sl<10){ szs[sl++]=' '; szs[sl]=0; }
            vga_puts_at(szs,12,8+i,fg,bg);

            /* Bus type label.  NVMe used to fall through to "VirtIO",
               which is not a cosmetic slip: it showed somebody's Windows
               drive under the wrong name on a screen whose next step erases
               it. */
            { char bn[10]; const char *nm = blk_bus_name(i); int k = 0;
              while(nm[k]){ bn[k] = nm[k]; k++; }
              while(k < 8) bn[k++] = ' ';
              bn[k] = 0;
              vga_puts_at(bn,23,8+i,is_sel?SEL_FG:bus_col(i),bg); }

            /* Bus / dev numbers */
            char bs[4]; utoa(blk_pci_bus(i),bs,10);
            vga_puts_at(bs,32,8+i,fg,bg);
            char ds[4]; utoa(blk_pci_dev(i),ds,10);
            vga_puts_at(ds,37,8+i,fg,bg);

            /* Notes.  The two refusals are stated HERE, on the row, rather
               than after the user has picked the disk and typed YES.  An
               installer that walks someone all the way to the confirmation
               prompt and only then says no has taught them nothing except
               that it wastes their time -- and the 0.8 Beta changelog
               already records what "discovered at step 7 of 9" cost once. */
            switch(g_dmode[i]){
            case DMODE_ADD: {
                /* The size of the partition that would be created, from the
                   cached dry run -- not the size of the gap, and not a
                   guess: the number the install itself would use. */
                char fb[12];
                utoa((uint32_t)(g_dplan[i].part_sectors/2048), fb, 10);
                {   /* v0.9.7.9: several free spaces -- the next screen asks */
                    gpt_gap_t gg[8];
                    if(havendos_install_gaps(i, gg, 8) > 1){
                        vga_puts_at("keeps disk - space chosen next",42,8+i,OK_COL,bg);
                        break;
                    }
                }
                vga_puts_at("keeps this disk, uses",42,8+i,OK_COL,bg);
                vga_puts_at(fb,64,8+i,ACC,bg);
                vga_puts_at("MB",64+(int)strlen(fb)+1,8+i,OK_COL,bg);
                break; }
            case DMODE_PREVIEW:
                vga_puts_at("preview only - no write path",42,8+i,
                            VGA_YELLOW,bg);
                break;
            case DMODE_DONE:
                /* Not WARN. This disk is in the state the user was trying
                   to reach, and painting it the same red as a refusal is
                   what made a working install look like a broken disk. */
                vga_puts_at("HavenDOS already installed",42,8+i,OK_COL,bg);
                break;
            case DMODE_SELF:
                vga_puts_at("running from this disk",42,8+i,OK_COL,bg);
                break;
            case DMODE_NOROOM:
                /* Why, not just no. "Refused" taught the user nothing; the
                   reason tells them whether shrinking a partition in
                   Windows would change the answer. */
                vga_puts_at(havendos_install_add_shortstr(g_dplan_rc[i]),
                            42,8+i,is_sel?SEL_FG:WARN,bg);
                break;
            case DMODE_SMALL:
                vga_puts_at("TOO SMALL (min 15MB)",42,8+i,WARN,bg);
                break;
            default:
                vga_puts_at(g_dmbr[i] ? "can only be WIPED: see why" : "no partition table - WIPES disk",42,8+i,
                            VGA_YELLOW,bg);
                break;
            }
        }

        int hint_row=8+nshow+1;
        if(hint_row>21) hint_row=21;
        /* Say it rather than silently show ten of sixteen. A list that is
           quietly truncated is how a person installs to the wrong disk. */
        if(nshow < ndisks){
            char nb[4]; utoa((uint32_t)(ndisks-nshow),nb,10);
            vga_puts_at(nb,6,hint_row,VGA_YELLOW,BODY_BG);
            vga_puts_at(" more disk(s) than fit here - unplug the rest.",
                        8,hint_row,VGA_YELLOW,BODY_BG);
            hint_row++;
            if(hint_row>21) hint_row=21;
        }
        vga_puts_at("HavenDOS requires at least 15MB, or 16MB of free space "
                    "beside another OS.",6,hint_row,VGA_DARK_GREY,BODY_BG);
        vga_puts_at("Picking a disk shows exactly what would be written "
                    "before anything is.",
                    6,hint_row+1,VGA_DARK_GREY,BODY_BG);

        /* v0.9.19.4: the reason stays up while the disk is highlighted. It
           used to show for three seconds after Enter, and it always ended
           in "shrink a partition", also when space was not the problem. */
        if(g_dmode[sel]==DMODE_NOROOM) noroom_reason(sel, hint_row+2);

        int c=keyboard_waitchar();
        if(c==27) return -1;
        if(c==0x148&&sel>0) sel--;
        if(c==0x150&&sel<nshow-1) sel++;   /* nshow, not ndisks: see PICK_MAX_ROWS */
        if(c=='\n'||c=='\r'){
            switch(g_dmode[sel]){
            case DMODE_ADD:
            case DMODE_PREVIEW:
            case DMODE_WIPE:
                return sel;
            case DMODE_DONE:
                if(g_dplan[sel].mbr) screen_already_beside(sel);
                else screen_already_installed(sel);
                break;
            case DMODE_SELF:
                vga_puts_at(havendos_install_add_strerror(INSTADD_E_SELF),
                            6,hint_row+2,WARN,BODY_BG);
                sleep_ms(2500);
                break;
            case DMODE_NOROOM:
                break;              /* the reason is on the screen already */
            default:
                vga_puts_at("Drive too small - minimum 15MB required.",
                            6,hint_row+2,WARN,BODY_BG);
                sleep_ms(1600);
                break;
            }
        }
    }
}

/* ── Screen 3a: the additive preview ────────────────────────────────
   The screen this whole release is for.

   The old confirmation screen described a fixed layout -- sector 0, the
   MBR, sectors 1..2047, the partition at 2048 -- because the layout was
   fixed. An additive install has no fixed layout: where the partition
   goes depends on where the free space is, and what gets written outside
   it is four sectors whose numbers depend on the table already there.

   So this screen does not describe the install in general terms. It
   prints the actual numbers, out of a dry run of the same function that
   will do the work, and it prints them BEFORE anything is written. If
   what appears here is wrong, nothing has happened yet. */
static int screen_additive_preview(int drive, int writable)
{
    const inst_add_t *pl = &g_dplan[drive];
    char b1[12], b2[12], b3[12];
    int row;

    cls(); hdr(writable ? "What will be written" : "What WOULD be written",
               3, 6);
    footer(writable ? "ENTER=continue  ESC=go back"
                    : "ESC=go back  (this disk cannot be written yet)");

    row = 3;
    vga_puts_at("Disk",6,row,BODY_FG,BODY_BG);
    utoa((uint32_t)drive,b1,10);
    vga_puts_at(b1,11,row,ACC,BODY_BG);
    { char bp[10]; bus_paren(drive,bp);
      vga_puts_at(bp,14,row,bus_col(drive),BODY_BG); }
    vga_puts_at("keeps its partition table and every partition on it.",
                26,row,OK_COL,BODY_BG);
    row += 2;

    /* 1 -- the new partition */
    vga_puts_at("A new partition, in free space that is already free:",
                6,row,ACC,BODY_BG); row++;
    lba_str(pl->part_first,b1); lba_str(pl->part_last,b2);
    utoa((uint32_t)(pl->part_sectors/2048),b3,10);
    vga_puts_at("sectors",8,row,VGA_LIGHT_GREY,BODY_BG);
    vga_puts_at(b1,16,row,BODY_FG,BODY_BG);
    vga_puts_at("to",17+(int)strlen(b1),row,VGA_LIGHT_GREY,BODY_BG);
    vga_puts_at(b2,20+(int)strlen(b1),row,BODY_FG,BODY_BG);
    vga_puts_at("(",21+(int)strlen(b1)+(int)strlen(b2),row,VGA_LIGHT_GREY,BODY_BG);
    vga_puts_at(b3,22+(int)strlen(b1)+(int)strlen(b2),row,ACC,BODY_BG);
    vga_puts_at("MB)",22+(int)strlen(b1)+(int)strlen(b2)+(int)strlen(b3),
                row,VGA_LIGHT_GREY,BODY_BG);
    row++;
    /* v0.9.3: the type the install will actually make, from the plan --
       FAT32 from 64 MB since 0.9.7.8. A preview that said FAT16 over a FAT32 plan
       would be the one sentence on this screen that is not true. */
    vga_puts_at(pl->fs_type == 32
                ? "formatted FAT32, labelled HAVENDOS, holding the kernel"
                : "formatted FAT16, labelled HAVENDOS, holding the kernel",
                8,row,VGA_LIGHT_GREY,BODY_BG); row += 2;

    /* 2 -- THE FOUR SECTORS. The reason this screen exists. */
    vga_puts_at("Outside that partition, FOUR sectors are written:",
                6,row,ACC,BODY_BG); row++;
    {
        int col = 8;
        for(int i = 0; i < pl->n_outside && i < 4; i++){
            lba_str(pl->outside[i],b1);
            vga_puts_at(b1,col,row,BODY_FG,BODY_BG);
            col += (int)strlen(b1);
            if(i + 1 < pl->n_outside && i < 3){
                vga_puts_at(",",col,row,VGA_LIGHT_GREY,BODY_BG);
                col += 2;
            }
        }
    }
    row++;
    vga_puts_at("the two partition-table headers and one sector of each "
                "entry list.",8,row,VGA_LIGHT_GREY,BODY_BG); row++;
    vga_puts_at("No other sector outside the new partition is touched.",
                8,row,OK_COL,BODY_BG); row += 2;

    /* 3 -- the ESP */
    /* v0.8.8.8: it may not exist yet, in which case this is the part
       of the plan that changes the partition table a SECOND time. A
       person approving a disk change should see both partitions,
       not be told about one and find the other afterwards. */
    if(pl->esp_new_sectors){
        char nb[24];
        vga_puts_at("This disk has NO EFI System Partition, so one is "
                    "CREATED:",6,row,VGA_YELLOW,BODY_BG); row++;
        lba_str(pl->esp_new_sectors / 2048ull, nb);
        vga_puts_at(nb,8,row,ACC,BODY_BG);
        vga_puts_at("MB, FAT32, at the start of the free space -- "
                    "HavenDOS",12,row,VGA_LIGHT_GREY,BODY_BG); row++;
        vga_puts_at("goes after it. This is what lets the machine boot "
                    "without",8,row,VGA_LIGHT_GREY,BODY_BG); row++;
        vga_puts_at("another operating system's loader.",
                    8,row,VGA_LIGHT_GREY,BODY_BG); row++;
        if(pl->disk_has_linux){
            vga_puts_at("Linux is on this disk. Its partitions are not "
                        "touched.",8,row,OK_COL,BODY_BG); row++;
        }
        row++;
    }
    vga_puts_at("On the EFI System Partition, files are ADDED:",
                6,row,ACC,BODY_BG); row++;
    vga_puts_at("/EFI/HAVENDOS/grubx64.efi and grub.cfg, and "
                "/EFI/BOOT/BOOTX64.EFI",8,row,VGA_LIGHT_GREY,BODY_BG); row++;
    if(pl->esp.has_fallback && pl->esp.fallback_is_ours){
        vga_puts_at("the BOOTX64.EFI already there is HavenDOS's own, and is "
                    "replaced.",8,row,VGA_LIGHT_GREY,BODY_BG);
        row++;
    } else if(pl->esp.already_saved){
        vga_puts_at("the BOOTX64.EFI already there is saved as",
                    8,row,VGA_LIGHT_GREY,BODY_BG);
        vga_puts_at(pl->esp.backup_name,51,row,ACC,BODY_BG);
        row++;
    } else if(pl->esp.has_fallback){
        vga_puts_at("the BOOTX64.EFI already there is COPIED to",
                    8,row,VGA_YELLOW,BODY_BG);
        vga_puts_at(pl->esp.backup_name,51,row,ACC,BODY_BG);
        row++;
        vga_puts_at("first, and never overwritten before that copy is "
                    "verified.",8,row,VGA_LIGHT_GREY,BODY_BG);
        row++;
    }
    if(pl->esp.has_microsoft){
        vga_puts_at("Windows' own bootloader is there and is not written "
                    "to at all.",8,row,OK_COL,BODY_BG);
        row++;
        vga_puts_at("The boot menu will offer Windows as well as HavenDOS.",
                    8,row,OK_COL,BODY_BG);
        row++;
    }

    row = 21;
    if(!writable){
        vga_puts_at("THIS IS A PREVIEW ONLY. HavenDOS cannot write to this "
                    "disk yet, so",6,row,VGA_YELLOW,BODY_BG);
        vga_puts_at("nothing above will happen. Nothing has been written.",
                    6,row+1,VGA_YELLOW,BODY_BG);
        while(1){
            int k = keyboard_waitchar();
            if(k == 27 || k == '\n' || k == '\r') return 0;
        }
    }

    vga_puts_at("Nothing has been written yet. ENTER goes on to the "
                "confirmation.",6,row,VGA_LIGHT_GREY,BODY_BG);
    while(1){
        int k = keyboard_waitchar();
        if(k == 27) return 0;
        if(k == '\n' || k == '\r') return 1;
    }
}

/* ── v0.9.21.8: a disk with old-style (MBR) partitions ──────────────────
   Two things can be done with it, and one of them loses everything on it, so
   the person says which. 1 beside, 2 erase, 0 back. The bar never starts on
   erasing. */
static int screen_how(int drive)
{
    int can = g_dmode[drive] == DMODE_ADD, sel = 0, told = 0;
    for(;;){
        cls(); hdr("How to Install",2,6);
        footer("Up/Down=select  ENTER=continue  ESC=back to the disks");
        vga_puts_at("There are partitions on this disk.",6,3,BODY_FG,BODY_BG);
        vga_puts_at(sel == 0 ? ">" : " ",6,6,ACC,BODY_BG);
        vga_puts_at("Keep everything, install in the free space",8,6,sel == 0 ? VGA_WHITE : BODY_FG,BODY_BG);
        int y = 7;
        if(can) y = text_wrap("Every partition stays. HavenDOS gets one of its own.",10,y,62,OK_COL);
        else {
            y = text_wrap("Not possible here:",10,y,62,VGA_YELLOW);
            y = text_wrap(havendos_install_add_strerror(g_dplan_rc[drive]),10,y,62,VGA_YELLOW);
        }
        y++;
        vga_puts_at(sel == 1 ? ">" : " ",6,y,ACC,BODY_BG);
        vga_puts_at("Erase the whole disk",8,y,sel == 1 ? VGA_WHITE : BODY_FG,BODY_BG);
        y = text_wrap(g_dplan[drive].mbr_windows ? "Windows and every file on this disk are lost for good."
                                                 : "Every partition and every file on it are lost for good.",10,y+1,62,WARN);
        if(told) text_wrap(havendos_install_add_todo(g_dplan_rc[drive]),6,y+2,68,VGA_YELLOW);
        int c = keyboard_waitchar();
        if(c == 27) return 0;
        if(c == 0x148) sel = 0;
        if(c == 0x150) sel = 1;
        if(c == '\n' || c == '\r'){
            if(sel == 1) return 2;
            if(can) return 1;
            told = 1;
        }
    }
}

static int screen_mbr_preview(int drive, int writable)
{
    const inst_add_t *pl = &g_dplan[drive];
    static gpt_part_t parts[4];
    char l[80], b[16];
    int n = disk_parts(drive, parts, 4), row = 3;
    cls(); hdr(writable ? "What will be written" : "What WOULD be written",3,6);
    footer(writable ? "ENTER=continue  ESC=go back" : "ESC=go back  (this disk cannot be written yet)");
    vga_puts_at("These partitions stay exactly as they are:",6,row++,ACC,BODY_BG);
    for(int i = 0; i < n; i++) vga_puts_at(parts[i].name,8,row++,OK_COL,BODY_BG);
    row++;
    vga_puts_at("A new partition, in free space:",6,row++,ACC,BODY_BG);
    mb_or_gb(pl->part_sectors, b); strcpy(l, b);
    strcat(l, ", FAT32, sectors "); lba_str(pl->part_first, b); strcat(l, b);
    strcat(l, " to "); lba_str(pl->part_last, b); strcat(l, b);
    vga_puts_at(l,8,row++,BODY_FG,BODY_BG);
    vga_puts_at("It is hidden from Windows, which gives it no drive letter.",8,row++,VGA_LIGHT_GREY,BODY_BG);
    row++;
    vga_puts_at("Outside of it:",6,row++,ACC,BODY_BG);
    vga_puts_at("sector 0: the start code and one entry in the partition table",8,row++,BODY_FG,BODY_BG);
    vga_puts_at("sectors 1024 to 2047: the boot loader, in unused space",8,row++,BODY_FG,BODY_BG);
    row++;
    if(pl->mbr_starts){
        row = text_wrap(pl->mbr_windows ? "The way Windows starts now is saved, and it stays in the start menu."
                                        : "The way the disk starts now is saved, and it stays in the start menu.",6,row,68,OK_COL);
    } else
        row = text_wrap("This disk will start in the BIOS's Legacy (CSM) mode only.",6,row,68,VGA_YELLOW);
    if(pl->mbr_windows)
        row = text_wrap("Did you use Shut Down in Windows? Start it once more and choose Restart, or it may not have saved everything to the disk.",6,row,68,VGA_YELLOW);
    vga_puts_at(writable ? "Nothing has been written yet. ENTER goes on to the confirmation."
                         : "THIS IS A PREVIEW ONLY. Nothing has been written.",6,22,VGA_LIGHT_GREY,BODY_BG);
    for(;;){
        int k = keyboard_waitchar();
        if(k == 27) return 0;
        if(k == '\n' || k == '\r') return writable;
    }
}

/* ── Screen 3b: the additive confirmation ───────────────────────────── */
static int screen_additive_confirm(int drive)
{
    const inst_add_t *pl = &g_dplan[drive];
    char b1[12];

    cls(); hdr("Confirm", 3, 6);
    footer("Type YES and press ENTER to confirm  |  ESC to go back");

    vga_puts_at("HavenDOS will be installed BESIDE what is already on disk",
                6,4,BODY_FG,BODY_BG);
    utoa((uint32_t)drive,b1,10);
    vga_puts_at(b1,63,4,ACC,BODY_BG);
    vga_putchar_at('.',64,4,BODY_FG,BODY_BG);

    box(10,6,60,9);
    vga_puts_at("Nothing is deleted.",12,7,OK_COL,BODY_BG);
    vga_puts_at("No existing partition is moved, resized or reformatted.",
                12,8,OK_COL,BODY_BG);
    if(pl->mbr){
        vga_puts_at("The way the disk starts now is saved first.",12,9,OK_COL,BODY_BG);
    } else {
    vga_puts_at("No file on the EFI partition is overwritten without a",
                12,9,OK_COL,BODY_BG);
    vga_puts_at("verified copy being taken first.",12,10,OK_COL,BODY_BG);
    }
    for(int x=11;x<69;x++) vga_putchar_at(' ',x,11,VGA_DARK_GREY,BODY_BG);
    if(pl->mbr){
        vga_puts_at("What is written: one new partition in free space, and",12,12,BODY_FG,BODY_BG);
        vga_puts_at("the start of the disk. The previous screen listed it.",12,13,BODY_FG,BODY_BG);
    } else {
    vga_puts_at("What is written: one new partition in free space, four",
                12,12,BODY_FG,BODY_BG);
    vga_puts_at("sectors of the partition table, and new files on the",
                12,13,BODY_FG,BODY_BG);
    vga_puts_at("EFI partition. The previous screen listed them.",
                12,14,BODY_FG,BODY_BG);
    }

    /* Honest, and placed where the old screen put its all-caps warning. A
       confirmation screen that promises safety and nothing else invites
       the one thing nobody should do here, which is not keep a backup. */
    vga_puts_at("This is still a write to a disk with your data on it.",
                6,17,VGA_YELLOW,BODY_BG);
    vga_puts_at("Back up anything you cannot lose before continuing.",
                6,18,VGA_YELLOW,BODY_BG);
    if(pl->esp.has_microsoft || pl->mbr_windows)
        vga_puts_at("Windows was found on this disk and is expected to keep "
                    "booting.",6,19,VGA_LIGHT_GREY,BODY_BG);

    vga_puts_at("Type YES to confirm: ",6,22,VGA_WHITE,BODY_BG);
    {
        char conf[8]=""; int ci=0;
        for(int x=27;x<34;x++) vga_putchar_at('_',x,22,VGA_DARK_GREY,BODY_BG);
        vga_set_cursor(27,22);
        while(1){
            int k=keyboard_waitchar();
            if(k==27) return 0;
            if(k=='\n'||k=='\r') break;
            if((k=='\b'||k==127)&&ci>0){
                ci--; conf[ci]=0;
                vga_putchar_at('_',27+ci,22,VGA_DARK_GREY,BODY_BG);
                vga_set_cursor(27+ci,22);
            } else if(ci<7){
                char uc=(k>='a'&&k<='z')?(char)(k-32):(char)k;
                if(uc>='A'&&uc<='Z'){
                    conf[ci++]=uc; conf[ci]=0;
                    vga_putchar_at(uc,26+ci,22,ACC,BODY_BG);
                    vga_set_cursor(27+ci,22);
                }
            }
        }
        return strcmp(conf,"YES")==0;
    }
}

/* ── ToS screen ─────────────────────────────────────────────────── */
/* ── Screen 3: Layout preview + confirm ─────────────────────────── */
static int screen_confirm(int drive, uint32_t mb){
    cls(); hdr("Partition Layout Preview",3,6);
    footer("Type YES and press ENTER to confirm  |  ESC to go back");

    char mbs[12];
    utoa(mb,mbs,10);

    vga_puts_at("The following will be written to Drive",6,3,BODY_FG,BODY_BG);
    char drv[4]; utoa((uint32_t)drive,drv,10);
    vga_puts_at(drv,45,3,ACC,BODY_BG);
    vga_putchar_at(':',46,3,BODY_FG,BODY_BG);

    { char bp[10]; bus_paren(drive,bp);
      vga_puts_at(bp,48,3,bus_col(drive),BODY_BG); }

    box(10,5,60,13);
    if(g_dblank[drive]){     /* v0.9.20.3 */
        char n[12];
        vga_puts_at("Partition table   GPT, starts with UEFI and BIOS",12,6,BODY_FG,BODY_BG);
        vga_puts_at("Partitions 1, 2   GRUB for BIOS; EFI, 100 MB",12,7,BODY_FG,BODY_BG);
        vga_puts_at("Partition 3       FAT32,",12,8,BODY_FG,BODY_BG);
        utoa(havendos_blankdisk_sectors(inst_disk_sectors(drive)) / 2048u, n, 10);
        vga_puts_at(n,37,8,BODY_FG,BODY_BG); vga_puts_at("MB",38+(int)strlen(n),8,BODY_FG,BODY_BG);
    } else
    {   /* v0.9.3: what the installer will make on THIS disk, asked of
           the same two functions it calls -- not a line of text that was
           true of every install until this release. */
        vga_puts_at("Sector 0          MBR + GRUB bootloader",12,6,BODY_FG,BODY_BG);
        vga_puts_at("Sectors 1-2047    GRUB core image",12,7,BODY_FG,BODY_BG);
        uint32_t ps = havendos_wholedisk_sectors(inst_disk_sectors(drive));
        char line[64], n[12];
        strcpy(line, instadd_fs_for(ps) == 32
                     ? "Sector 2048+      FAT32 (type 0x0C), "
                     : "Sector 2048+      FAT16 (type 0x0E), ");
        utoa(ps / 2048u, n, 10);
        strcat(line, n); strcat(line, " MB");
        vga_puts_at(line,12,8,BODY_FG,BODY_BG);
    }
    for(int x=11;x<69;x++) vga_putchar_at(' ',x,9,VGA_DARK_GREY,BODY_BG);
    vga_puts_at("  /boot/grub/grub.cfg  GRUB config",12,10,VGA_LIGHT_GREY,BODY_BG);
    vga_puts_at("  /boot/havendos.elf   HavenDOS kernel",12,11,VGA_LIGHT_GREY,BODY_BG);
    vga_puts_at("  /havendos.txt        Version marker",12,12,VGA_DARK_GREY,BODY_BG);

    vga_puts_at("Total disk size: ",6,19,BODY_FG,BODY_BG);
    vga_puts_at(mbs,23,19,ACC,BODY_BG); vga_puts_at("MB",23+(int)strlen(mbs)+1,19,BODY_FG,BODY_BG);

    vga_puts_at("ALL DATA ON THIS DISK WILL BE PERMANENTLY ERASED.",15,21,WARN,BODY_BG);
    vga_puts_at("Type YES to confirm: ",6,22,VGA_WHITE,BODY_BG);

    char conf[8]=""; int ci=0;
    vga_set_cursor(27,22);
    for(int x=27;x<34;x++) vga_putchar_at('_',x,22,VGA_DARK_GREY,BODY_BG);
    vga_set_cursor(27,22);

    while(1){
        int k=keyboard_waitchar();
        if(k==27){ return 0; }
        if(k=='\n'||k=='\r') break;
        if((k=='\b'||k==127)&&ci>0){
            ci--; conf[ci]=0;
            /* the field starts at column 27, so the blank goes back where the
               character was, not one column to its left */
            vga_putchar_at('_',27+ci,22,VGA_DARK_GREY,BODY_BG);
            vga_set_cursor(27+ci,22);
        } else if(ci<7){
            char uc=(k>='a'&&k<='z')?(char)(k-32):(char)k;
            if(uc>='A'&&uc<='Z'){
                conf[ci++]=uc; conf[ci]=0;
                vga_putchar_at(uc,26+ci,22,ACC,BODY_BG);
                vga_set_cursor(27+ci,22);
            }
        }
    }
    return strcmp(conf,"YES")==0;
}

/* ── Screen 4: Progress ─────────────────────────────────────────── */
static void screen_progress(int drive){
    cls(); hdr("Installing...",4,6);
    footer("Do not power off the machine.");

    vga_puts_at("Installing HavenDOS " HAVENDOS_VER "...",25,3,BODY_FG,BODY_BG);
    char drv[4]; utoa((uint32_t)drive,drv,10);
    vga_puts_at("Target: Drive",6,4,VGA_DARK_GREY,BODY_BG);
    vga_puts_at(drv,20,4,ACC,BODY_BG);
    { char bp[10]; bus_paren(drive,bp);
      vga_puts_at(bp,22,4,bus_col(drive),BODY_BG); }

    g_prog_row=7;
    prog_cb(0,8,"Preparing...");
}

/* ── Screen 5: Done ─────────────────────────────────────────────── */
static void screen_done(void){
    cls(); hdr("Installation Complete",5,6);
    if(from_system()){
        box(15,4,50,9);
        puts_center("HavenDOS " HAVENDOS_VER " installed successfully!",7,OK_COL,BODY_BG);
        puts_center("The new disk boots on its own; this system",9,BODY_FG,BODY_BG);
        puts_center("keeps running from the one it was on.",10,BODY_FG,BODY_BG);
        footer("Press any key to return");
        keyboard_waitchar();
        return;
    }

    box(15,4,50,9);
    puts_center("HavenDOS " HAVENDOS_VER " installed successfully!",7,OK_COL,BODY_BG);
    puts_center("The system will reboot automatically.",9,BODY_FG,BODY_BG);
    puts_center("Remove the install ISO before rebooting.",11,VGA_YELLOW,BODY_BG);

    for(int x=0;x<80;x++) vga_putchar_at(' ',x,24,HDR_FG,HDR_BG);
    vga_puts_at("Rebooting in...",32,24,HDR_FG,HDR_BG);

    for(int t=5;t>=1;t--){
        char ts[4]; utoa((uint32_t)t,ts,10);
        vga_puts_at(ts,48,24,VGA_LIGHT_CYAN,HDR_BG);
        sleep_ms(1000);
    }
    machine_reset();
}

/* ── Screen: no drives found ─────────────────────────────────────── */
/* v0.9.21.8: says which controller the PC has. It ended in `cli; hlt`, so the
   only way on was the power button. */
static void screen_no_drives(void){
    const char *nm; int k = stor_diag(&nm);
    char l[80];
    cls(); hdr("No Disks Found",0,6);
    footer(from_system() ? "Press any key to go back" : "Press any key to restart");
    vga_puts_at("HavenDOS found no disk it can install on.",6,4,WARN,BODY_BG);
    strcpy(l, "Disk controller: "); strcat(l, k ? nm : "none");
    vga_puts_at(l,6,6,ACC,BODY_BG);
    int y = text_wrap(stor_diag_what(k),6,8,68,BODY_FG) + 1;
    y = text_wrap(stor_diag_todo(k),6,y,68,k == STOR_RAID ? VGA_YELLOW : BODY_FG) + 1;
    if(!from_system())
        text_wrap("To use HavenDOS without installing it, choose the first entry of the boot menu.",6,y,68,BODY_FG);
    keyboard_waitchar();
    if(from_system()){ havendos_install_image_release(); return; }
    machine_reset();
}

/* ── Screen: install error ───────────────────────────────────────── */
static const char *install_why(int code){
    const char *why;
    switch(code){
        case -2:  why = "Disk is smaller than the 15MB minimum."; break;
        case -3:
        case -4:  why = "The disk refused a write. It may be read-only."; break;
        case -5:  why = "Formatting the partition failed."; break;
        case -8:  why = "This build carries no installable image."; break;
        case -13: why = "The disk reports itself as read-only."; break;
        case -14: why = "Disk has a GPT -- use the additive install.";  break;
        case -15: why = "No FAT geometry fits this partition size."; break;
        case -16: why = "This is the disk HavenDOS is running from."; break;
        case -17: why = "The partition table could not be written."; break;
        case -18: why = "The disk refused a write. It is empty again."; break;
        case -11: why = "No kernel to install: no image, no /boot/havendos.elf."; break;
        default:  why = "See the code above; dmesg has the detail.";    break;
    }
    return why;
}
/* what a failed install beside another system means for that system */
static const char *beside_failed(int code){
    return code == INSTADD_E_MBR_BROKEN
        ? "Your files are unchanged, but the computer may not start from this disk now. "
          "A Windows install stick can repair that: Repair your computer, then Command Prompt, "
          "then bootrec /fixmbr. Check the disk's cable too."
        : "Windows and every partition that was there are unchanged.";
}
static void screen_error(int code){
    cls(); hdr("Install Failed",0,6);
    puts_center("Installation failed.",10,WARN,BODY_BG);
    char cs[8]; cs[0]='E'; utoa((uint32_t)(-code),cs+1,10);
    puts_center(cs,12,BODY_FG,BODY_BG);

    /* One line per code. This used to print "Check disk is writable and
       large enough (min 15MB)" for every failure there is, which on the
       most common one -- a disk too LARGE for FAT16 -- told the reader to
       go and check the opposite of the actual problem. */
    const char *why = install_why(code);
    puts_center(why,14,BODY_FG,BODY_BG);
    footer("Press any key to return to drive selection.");
    keyboard_waitchar();
}

/* ── Public entry point ──────────────────────────────────────────── */
/* v0.9.19: Kyan -- "when installing the screen [should not] stick to the
   left up". Every screen here is laid out for 80x25; on a big panel it
   sat in the top-left corner of a black screen. Now the whole panel takes
   the installer's colour and the 80x25 box is centred in it. */
static void wizard_body(void);
#include "iso_installer_px.inc"
void iso_install_wizard(void){
    if(wizard_px()) return;
    int boxed = 0;
    if(!vga_viewport_active() && (vga_cols() > 80 || vga_rows() > 25)){
        for(int y = 0; y < vga_rows(); y++) for(int x = 0; x < vga_cols(); x++) vga_putchar_at(' ', x, y, BODY_FG, BODY_BG);
        boxed = vga_viewport_centre(80, 25);
    }
    wizard_body();
    if(boxed) vga_viewport_clear();
}
static void wizard_body(void){
    int ndisks = disk_scan();
    /* Once, here, rather than inside the picker's redraw loop: the picker
       repaints on every keypress and this reads partition tables. */
    plan_disks();

    if(ndisks==0){ screen_no_drives(); return; }

    while(1){
        screen_welcome();
        /* Show disk count hint on welcome screen */
        if(ndisks==1){
            /* v0.8.5.4: this said "ATA/SATA" for one type and "VirtIO"
               for everything else, so an NVMe or AHCI disk was announced
               as VirtIO. The bus is named once, above, by the function
               that knows all four. */
            vga_puts_at("It will be auto-selected.",6,22,
                        VGA_LIGHT_GREEN,BODY_BG);
        } else {
            char nbuf[4]; utoa((uint32_t)ndisks,nbuf,10);
            vga_puts_at(nbuf,6,22,VGA_LIGHT_CYAN,BODY_BG);
            vga_puts_at(" disks found - you will choose one.",8,22,BODY_FG,BODY_BG);
        }
        int c=keyboard_waitchar();
        if(c==27){
            if(from_system()){ havendos_install_image_release(); return; }
            machine_reset();
        }

        /* Always show the drive picker — never auto-select.
           Auto-select caused USB sticks to be targeted instead of SATA.
           The user must always identify their disk from the list.     */
        int drive=screen_drive_picker(ndisks);
        if(drive<0) continue;

        /* Two installers, and which one runs is decided by what is on the
           disk. A GPT disk gets the additive path and a disk with no table the
           one that wipes. v0.9.21.8: with old-style partitions on it the
           person chooses, on a screen that never starts on erasing. */
        if(g_dmode[drive]==DMODE_PREVIEW){
            if(g_dplan[drive].mbr) screen_mbr_preview(drive, 0);
            else screen_additive_preview(drive, 0);
            continue;
        }

        int how = g_dmode[drive] == DMODE_ADD ? 1 : 2;
        if(g_dmbr[drive] && !(how = screen_how(drive))) continue;

        if(how == 1){
            inst_add_t rep;
            int ret;

            /* v0.9.7.9: more than one free space -- ask which. The plan
               behind the picker row was made with none chosen. */
            havendos_install_set_gap(0);
            g_dplan_rc[drive] = havendos_install_additive(drive, 1, &g_dplan[drive], 0);
            if(!screen_gap_picker(drive))          continue;
            if(g_dplan_rc[drive] != INSTADD_OK)    continue;
            if(!(g_dplan[drive].mbr ? screen_mbr_preview(drive, 1)
                                    : screen_additive_preview(drive, 1))) continue;
            if(!screen_additive_confirm(drive))    continue;

            screen_progress(drive);
            ret = havendos_install_additive(drive, 0, &rep, prog_cb);
            if(ret != INSTADD_OK){
                /* The additive codes are their own numbering and their own
                   messages; screen_error() speaks the whole-disk
                   installer's. Sharing one screen between them would mean
                   one of the two showing the wrong text for its code. */
                cls(); hdr("Installation Failed",5,6);
                footer("Press any key to return to the disk list");
                vga_puts_at("Nothing further was written.",6,4,BODY_FG,BODY_BG);
                vga_puts_at(havendos_install_add_strerror(ret),6,6,WARN,BODY_BG);
                if(ret==INSTADD_E_ESP)
                    vga_puts_at(esp_strerror(rep.esp_rc),6,8,WARN,BODY_BG);
                text_wrap(beside_failed(ret),6,10,68,VGA_LIGHT_GREY);
                keyboard_waitchar();
                /* The disk has changed, so the cached plans have not. */
                plan_disks();
                continue;
            }
            plan_disks();
            screen_done();
            continue;
        }

        /* DMODE_WIPE: no partition table at all, or erasing was chosen. */
        uint32_t mb=(uint32_t)(disk_sectors(drive)/2048);

        if(!screen_confirm(drive,mb)) continue;

        screen_progress(drive);
        int ret=havendos_install_to_drive(drive, prog_cb);

        if(ret!=0){
            screen_error(ret);
            continue;
        }

        screen_done();
    }
}

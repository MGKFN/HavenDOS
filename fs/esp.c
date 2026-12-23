/* ================================================================
   fs/esp.c -- putting HavenDOS's boot files on Windows' ESP
   ================================================================
   See include/esp.h for the rules. They are stricter than anywhere
   else in the tree because this is the one place where a quiet bug
   does not announce itself: the partition table stays perfect, every
   partition stays where it was, and the machine simply stops booting
   Windows.

   There is no unlink in this file. There is no overwrite without a
   copy. Nothing is written until the free space has been counted, and
   nothing is believed written until it has been read back.
   ================================================================ */

#include "types.h"
#include "string.h"
#include "fat32.h"
#include "esp.h"
#include "version.h"

/* memset and memcpy come from include/string.h above; declaring them again
   here with a uint32_t length collides with that declaration. */

/* The loader, built at image time by grub-mkimage -O x86_64-efi.
   ESP_LOADER_PROVIDED lets a test supply its own image instead of the
   real 811 KB one, so the suite does not depend on a GRUB build being
   available wherever `make test` runs. */
#ifndef ESP_LOADER_PROVIDED
# ifdef HAVE_GRUB_EFI_EMBED
#  include "grub_efi_embed.h"
#  include "grub_efi32_embed.h"
# else
static const uint8_t  grub_efi_img[] = { 0 };
static const uint32_t grub_efi_img_size = 0;
static const uint8_t  grub_efi32_img[] = { 0 };
static const uint32_t grub_efi32_img_size = 0;
# endif
#endif

#define P_DIR_EFI       "/EFI"
#define P_DIR_HAVENDOS  "/EFI/HAVENDOS"
#define P_DIR_BOOT      "/EFI/BOOT"
#define P_LOADER        "/EFI/HAVENDOS/grubx64.efi"
#define P_CFG           "/EFI/HAVENDOS/grub.cfg"
/* v0.9.7.8: the boot menu's theme, built in by tools/make_grub_theme.py and
   written to /EFI/HAVENDOS/ beside grub.cfg ($prefix to GRUB). */
#include "../include/grub_theme_embed.h"
#define P_THEME_DIR     "/EFI/HAVENDOS/"
#define P_FALLBACK      "/EFI/BOOT/BOOTX64.EFI"
#define P_FALLBACK_BAK  "/EFI/BOOT/BOOTX64.HDB"
#define P_FALLBACK32    "/EFI/BOOT/BOOTIA32.EFI"
#define P_WINDOWS       "/EFI/Microsoft/Boot/bootmgfw.efi"

/* ── the menu ───────────────────────────────────────────────────────
   Written with the version pulled from include/version.h, never typed:
   tools/make_version.py --check fails the build on a version literal
   anywhere else, and a boot menu that lies about which release it loads
   is exactly the drift that check exists to stop.

   The Windows entry matters as much as ours. An installer that adds
   itself to the boot path and does not offer the operating system that
   was already there has not produced a dual boot, it has produced a
   machine whose owner has to go into the firmware menu to get their work
   back. `search --file` finds the ESP wherever it is rather than assuming
   a disk number. */
/* v0.9.19.4: the menu's own number. esp_refresh_menu() rewrites a menu
   without this line, so change it whenever the entries change. */
#define MENU_MARK "# menu 3"
static const char *CFG_TEXT =
    "# Written by HavenDOS " HAVENDOS_VER " at install time.\n"
    MENU_MARK "\n"
    "# Both entries are here on purpose: the second one is how you get\n"
    "# Windows back, and it is first in the list for a reason.\n"
    "set timeout=8\n"
    /* v0.9.20.3: Windows only where there is one. This was a plain
       `set default=1`, so on a disk without Windows the menu picked an entry
       that cannot start and stayed there. */
    "set default=0\n"
    "if search --no-floppy --set=hdwin --file /EFI/Microsoft/Boot/bootmgfw.efi; then\n"
    "    set default=1\n"
    "fi\n"
    "\n"
    /* v0.9.7.8: the THS theme, written beside this file (see below). Every
       line of it is conditional: a loader without gfxmenu, or a font that
       does not load, leaves the plain text menu, which still works. The
       colours are set first so even that one is graphite and red. */
    "set menu_color_normal=light-gray/black\n"
    "set menu_color_highlight=white/red\n"
    "insmod all_video\n"
    "insmod gfxterm\n"
    "insmod png\n"
    "insmod gfxmenu\n"
    "set gfxmode=1920x1080,1600x900,1440x900,1366x768,1280x800,1024x768,auto\n"
    "set gfxpayload=keep\n"
    "if loadfont $prefix/" GRUB_THEME_FONT_DVM20 " ; then\n"
    "    loadfont $prefix/" GRUB_THEME_FONT_DVMB20 "\n"
    "    loadfont $prefix/" GRUB_THEME_FONT_DVM16 "\n"
    "    set theme=$prefix/theme.txt\n"
    "    terminal_output gfxterm\n"
    "fi\n"
    "\n"
    /* The kernel command line is not optional and leaving it off is not a
       cosmetic difference. With no arguments the kernel comes up in
       INSTALLER mode and announces "You have booted from the HavenDOS
       install ISO" -- on a machine booting from its own disk, with no ISO
       anywhere. harness/uefi_dualboot.py found this: every native suite
       was green, the partition was correct, the loader ran, GRUB ran, the
       kernel ran, and what the owner got was the installer.

       These are the same arguments fs/install.c writes into the grub.cfg
       on the HavenDOS partition, and tests/test_esp.c now asserts the two
       agree. */
    /* v0.9.18: safe updates (fs/safeboot.c). /boot/try3 means the kernel
       `update` wrote has failed to reach the desktop twice: boot the one
       it replaced, which puts itself back and says so. */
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
    "menuentry \"Windows Boot Manager\" {\n"
    "    search --no-floppy --set=root --file /EFI/Microsoft/Boot/bootmgfw.efi\n"
    "    chainloader /EFI/Microsoft/Boot/bootmgfw.efi\n"
    "}\n"
    "\n"
    "menuentry \"HavenDOS (previous version)\" {\n"
    "    search --no-floppy --set=root --label HAVENDOS\n"
    "    multiboot /boot/havendos.bak mode=desktop gfx=text\n"
    "    boot\n"
    "}\n"
    "\n"
    /* v0.9.19.3: Kyan -- the old text style, and the shell on its own.
       v0.9.19.4: AFTER Windows and the previous version. `set default=1`
       above counts entries, and in 0.9.19.3 these two sat second and third,
       so a new install started the Classic look by itself instead of
       Windows. tests/test_esp.c checks what entry 1 is. */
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
    "}\n"
    "\n"
    "menuentry \"Firmware setup\" {\n"
    "    fwsetup\n"
    "}\n";

/* v0.9.6: a menu other than CFG_TEXT, for `migrate` -- which has two
   HavenDOS volumes on one disk and must name each by its serial rather
   than search for the label they share. NULL is CFG_TEXT. */
static const char *g_menu;
void esp_set_menu(const char *text){ g_menu = text; }

static int g_ia32;
void esp_set_ia32(int on){ g_ia32 = on; }

static uint32_t cstrlen(const char *s){
    uint32_t n = 0; while(s && s[n]) n++; return n;
}

/* ── verify: read it back and compare, in sector-sized bites ──────────
   "the write returned success" is not the same statement as "the bytes
   are there", and on this partition the difference is somebody's Windows
   install. Nothing here trusts a return code. */
static int verify_file(const char *path, const uint8_t *want, uint32_t len)
{
    static char chunk[512];
    uint32_t off = 0;
    if(fat32_file_size(path) != len) return 0;
    while(off < len){
        uint32_t n = len - off;
        if(n > sizeof chunk) n = sizeof chunk;
        int got = fat32_read_at(path, off, chunk, n);
        if(got != (int)n) return 0;
        for(uint32_t i = 0; i < n; i++)
            if((uint8_t)chunk[i] != want[off + i]) return 0;
        off += n;
    }
    return 1;
}

/* Write, then immediately read back and compare. */
static int write_verified(const char *path, const uint8_t *data, uint32_t len)
{
    if(!fat32_write(path, (const char *)data, len)) return ESP_E_WRITE;
    if(!verify_file(path, data, len))               return ESP_E_VERIFY;
    return ESP_OK;
}

/* ── the survey, which writes nothing ───────────────────────────────── */
/* --- is the embedded loader actually a loader? ----------------------
   The build generates include/grub_efi_embed.h from grub-mkimage output.
   If that rule does not run, or runs against the wrong image, this file
   still compiles -- the #else branch below supplies a one-byte stub -- and
   the install then writes a zero-byte \EFI\BOOT\BOOTX64.EFI over the one
   the machine was using, takes a backup of it, and reports success. The
   partition table is perfect, every file is "verified" (zero bytes read
   back as zero bytes), and the machine does not boot what was installed.

   So the bytes are checked for being a PE32+ image for x86_64 before the
   disk is touched at all, and the check lives in survey() so that a dry
   run reports it too: finding out from the preview is the entire point of
   having a preview.

   Multi-byte fields are composed a byte at a time. Casting a buffer to a
   header struct faults on a strict-alignment host, and the same rule is
   already written into fs/fat32.c and fs/gpt_write.c. */
#define ESP_LOADER_MIN  (64u * 1024u)   /* a real x86_64-efi GRUB is ~811 KB */

static int loader_is_pe(const uint8_t *img, uint32_t len, uint32_t machine)
{
    uint32_t e_lfanew;

    if(len < ESP_LOADER_MIN)            return 0;
    if(img[0] != 'M' || img[1] != 'Z')  return 0;

    e_lfanew  = (uint32_t)img[0x3C];
    e_lfanew |= (uint32_t)img[0x3D] << 8;
    e_lfanew |= (uint32_t)img[0x3E] << 16;
    e_lfanew |= (uint32_t)img[0x3F] << 24;

    /* The size floor above is not only a plausibility check: it is what
       makes this subtraction safe. At len 0 or 1, len - 6u wraps to near
       4 G, every offset is "in bounds", and a one-byte stub whose
       neighbouring memory happens to spell PE passes. */
    if(e_lfanew > len - 6u)             return 0;
    if(img[e_lfanew + 0] != 'P' || img[e_lfanew + 1] != 'E'
       || img[e_lfanew + 2] != 0 || img[e_lfanew + 3] != 0) return 0;

    /* Machine type, little-endian: 0x8664 is x86_64. 0x014C is i386, which
       is what include/grub_embed.h and grub_disk_embed.h are built as, and
       what a Makefile rule pointed at the wrong file would hand us. No
       64-bit firmware will execute that. */
    if(((uint32_t)img[e_lfanew + 4] | (uint32_t)img[e_lfanew + 5] << 8) != machine) return 0;

    return 1;
}
static int loader_is_pe32plus(const uint8_t *img, uint32_t len)
{
    return loader_is_pe(img, len, 0x8664);
}
/* The 32-bit loader is an extra: without a good one the install goes on, and
   the disk starts on everything but a 32-bit UEFI. */
static int want_ia32(void)
{
    return g_ia32 && loader_is_pe(grub_efi32_img, grub_efi32_img_size, 0x014C)
        && !fat32_exists(P_FALLBACK32);
}

/* ── is the thing at the fallback path already ours? ─────────────────
 *
 * v0.8.4.  A second install into the same gap used to stop with
 * ESP_E_BACKUP, and the reason was a rule that is right once and wrong
 * every time after that.
 *
 * The rule: \EFI\BOOT\BOOTX64.EFI is replaced only after a copy is made,
 * and if the copy's name is taken we refuse rather than decide which of
 * two previous backups matters.  On a FIRST install that is exactly
 * right -- BOOTX64.HDB holds whatever the machine booted before HavenDOS
 * existed, and on the test laptop that is Windows' own fallback loader.
 *
 * On a SECOND install the same rule does the opposite of what it is for.
 * BOOTX64.EFI is now OUR loader, because we wrote it last time.  Backing
 * it up would write our loader over BOOTX64.HDB and destroy the only copy
 * of the one that matters.  Refusing was the safe half of a choice that
 * should not have been a choice: there is nothing there worth saving.
 *
 * So the question asked here is not "is a backup name taken" but "is the
 * file at the fallback path one we put there".  Two ways it can be:
 *
 *   - it is byte-for-byte the loader THIS kernel carries, or
 *   - it is byte-for-byte \EFI\HAVENDOS\grubx64.efi, which is where a
 *     previous HavenDOS put its own copy -- and that covers the upgrade
 *     case, where the loader embedded in the new release differs from
 *     the one embedded in the old one.
 *
 * Anything else at that path belongs to somebody else and is copied aside
 * before it is replaced.
 *
 * v0.9.19.4: and if BOOTX64.HDB is taken by then, the copy gets the next
 * name (include/esp.h) instead of the install being refused. Found on
 * Kyan's laptop: HavenDOS was installed, Ubuntu put its shim at the
 * fallback path, HavenDOS was removed by hand and then would not install
 * again. Both files matter, so both are kept.
 *
 * Both comparisons read through fs/fat32.c in 512-byte pieces rather than
 * staging whole files in memory: survey() runs on the preview screen,
 * before the user has agreed to anything, and a preview that needs a
 * megabyte of contiguous physical memory to draw is a preview that can
 * fail for reasons the user cannot act on.
 */
static uint8_t g_cmp_a[512];
static uint8_t g_cmp_b[512];

static int file_eq_mem(const char *path, const uint8_t *mem, uint32_t len)
{
    uint32_t off = 0;
    if(len == 0) return 0;
    if(fat32_file_size(path) != len) return 0;
    while(off < len){
        uint32_t n = len - off, i;
        if(n > sizeof g_cmp_a) n = sizeof g_cmp_a;
        if(fat32_read_at(path, off, (char *)g_cmp_a, n) != (int)n) return 0;
        for(i = 0; i < n; i++)
            if(g_cmp_a[i] != mem[off + i]) return 0;
        off += n;
    }
    return 1;
}

static int file_eq_file(const char *a, const char *b)
{
    uint32_t sa = fat32_file_size(a);
    uint32_t off = 0;
    if(sa == 0) return 0;
    if(fat32_file_size(b) != sa) return 0;
    while(off < sa){
        uint32_t n = sa - off, i;
        if(n > sizeof g_cmp_a) n = sizeof g_cmp_a;
        if(fat32_read_at(a, off, (char *)g_cmp_a, n) != (int)n) return 0;
        if(fat32_read_at(b, off, (char *)g_cmp_b, n) != (int)n) return 0;
        for(i = 0; i < n; i++)
            if(g_cmp_a[i] != g_cmp_b[i]) return 0;
        off += n;
    }
    return 1;
}

/* The one function that decides what happens to the existing fallback.
   survey() asks it and esp_install_mounted() acts on what survey() wrote,
   so the preview screen and the write cannot disagree about it -- which
   is the same discipline the bus label got in 0.8.3.1 after four screens
   worked it out separately and one of them was wrong. */
static int fallback_is_ours(void)
{
    if(file_eq_mem(P_FALLBACK, grub_efi_img, grub_efi_img_size)) return 1;
    if(fat32_exists(P_LOADER) && file_eq_file(P_FALLBACK, P_LOADER)) return 1;
    return 0;
}

/* The newest backup on the mounted ESP, or -1. */
int esp_newest_backup(void)
{
    for(int i = ESP_BACKUPS - 1; i >= 0; i--)
        if(fat32_exists(esp_backup_path(i))) return i;
    return -1;
}

static int survey(esp_report_t *rep)
{
    uint32_t cl;
    uint32_t free_cl;

    /* Before the disk is read, never mind written. */
    if(!loader_is_pe32plus(grub_efi_img, grub_efi_img_size))
        return ESP_E_LOADER;

    cl = fat32_cluster_bytes();
    free_cl = fat32_free_clusters();

    rep->has_microsoft = fat32_exists(P_WINDOWS)
                      || fat32_is_dir("/EFI/Microsoft");
    rep->has_fallback  = fat32_exists(P_FALLBACK);
    rep->would_back_up = 0;
    rep->backup_name[0] = 0;

    rep->fallback_is_ours = 0;
    rep->already_saved = 0;

    if(rep->has_fallback && fallback_is_ours()){
        /* v0.8.4 -- the reinstall case. What is at the fallback path is a
           loader we wrote, so there is nothing there worth preserving and
           BOOTX64.HDB, if it exists, already holds the one that matters.
           Leave it alone. */
        rep->fallback_is_ours = 1;
    } else if(rep->has_fallback){
        /* Something that is not ours is at the fallback path. It is
           replaced only after a copy is made, under the first name after
           the newest backup there is, so no earlier backup is written
           over. If the newest backup IS this file, it is saved already. */
        int newest = esp_newest_backup();
        const char *to;
        if(newest >= 0 && file_eq_file(P_FALLBACK, esp_backup_path(newest))){
            rep->already_saved = 1;
            to = esp_backup_path(newest);
        } else {
            if(newest + 1 >= ESP_BACKUPS) return ESP_E_BACKUP;
            to = esp_backup_path(newest + 1);
            rep->would_back_up = 1;
        }
        {
            const char *s = to; int i = 0;
            while(s[i] && i < (int)sizeof rep->backup_name - 1){
                rep->backup_name[i] = s[i]; i++;
            }
            rep->backup_name[i] = 0;
        }
    }

    /* What it needs: the loader twice (ours and the fallback), the
       config, and a cluster of slack per file for the directory entries.
       Rounded up to whole clusters, because that is how a filesystem
       spends space. */
    {
        uint32_t need = 0;
        uint32_t lsz = grub_efi_img_size;
        uint32_t csz = cstrlen(CFG_TEXT);
        if(!cl) cl = 512;
        need += ((lsz + cl - 1) / cl) * cl;          /* /EFI/HAVENDOS/grubx64.efi */
        need += ((csz + cl - 1) / cl) * cl;          /* its grub.cfg              */
        need += ((lsz + cl - 1) / cl) * cl;          /* the fallback copy         */
        if(rep->would_back_up){
            uint32_t ex = fat32_file_size(P_FALLBACK);
            need += ((ex + cl - 1) / cl) * cl;       /* and a copy of what is there */
        }
        for(int i = 0; i < GRUB_THEME_NFILES; i++)  /* v0.9.7.8: the theme     */
            need += ((grub_theme_size[i] + cl - 1) / cl) * cl;
        if(want_ia32())
            need += ((grub_efi32_img_size + cl - 1) / cl) * cl;
        need += cl * 8;                              /* directories and slack     */
        rep->need_kb = need / 1024u;
    }

    if(free_cl == 0xFFFFFFFFu){
        /* FSInfo does not know. Rather than guess, treat it as unknown and
           let the caller decide; the install itself will still fail safely
           if it runs out, because every write is verified. */
        rep->free_kb = 0xFFFFFFFFu;
    } else {
        rep->free_kb = (uint32_t)(((uint64_t)free_cl * cl) / 1024u);
        if(rep->free_kb < rep->need_kb) return ESP_E_SPACE;
    }
    return ESP_OK;
}

/* ── the install ────────────────────────────────────────────────────── */
/* Takes an already-mounted ESP. The kernel wrapper below mounts it; the
   test calls this directly against an image file, which is why the mount
   and the work are separate functions. */
int esp_install_mounted(esp_report_t *rep, int havendos_part, int dry_run)
{
    int r;
    (void)havendos_part;        /* the menu finds the partition by label */

    if(!rep) return ESP_E_PARAM;
    r = survey(rep);
    if(r != ESP_OK) return r;

    if(dry_run) return ESP_OK;

    /* Directories first. mkdir on something that already exists succeeds
       quietly, so Windows' own /EFI is never disturbed. */
    if(!fat32_mkdir(P_DIR_EFI))       return ESP_E_WRITE;
    if(!fat32_mkdir(P_DIR_HAVENDOS))  return ESP_E_WRITE;
    if(!fat32_mkdir(P_DIR_BOOT))      return ESP_E_WRITE;

    /* If something that is NOT ours is at the fallback path, copy it aside
       BEFORE writing anything over it, and verify the copy before trusting
       it.  survey() ran at the top of this function and set would_back_up,
       so this acts on the same decision the preview screen showed rather
       than working it out a second time. */
    if(rep->would_back_up){
        extern void *pmm_alloc_contig(uint32_t nblocks);
        extern void  pmm_free_contig(void *p, uint32_t nblocks);
        uint32_t sz = fat32_file_size(P_FALLBACK);
        if(sz == 0 || sz > 16u*1024u*1024u) return ESP_E_BACKUP;
        uint32_t blocks = (sz + 4095u) / 4096u;
        uint8_t *buf = (uint8_t *)pmm_alloc_contig(blocks);
        if(!buf) return ESP_E_BACKUP;
        int ok = (fat32_read_at(P_FALLBACK, 0, (char *)buf, sz) == (int)sz);
        if(ok) ok = (write_verified(rep->backup_name, buf, sz) == ESP_OK);
        pmm_free_contig(buf, blocks);
        if(!ok) return ESP_E_BACKUP;
        rep->would_back_up = 1;
    }

    r = write_verified(P_LOADER, grub_efi_img, grub_efi_img_size);
    if(r != ESP_OK) return r;

    {
        const char *cfg = g_menu ? g_menu : CFG_TEXT;
        r = write_verified(P_CFG, (const uint8_t *)cfg, cstrlen(cfg));
    }
    if(r != ESP_OK) return r;

    /* v0.9.7.8: the theme the menu above asks for. Written and verified
       like everything else here; a failure stops the install like any
       other write, rather than leaving a menu that points at nothing. */
    for(int i = 0; i < GRUB_THEME_NFILES; i++){
        char path[48];
        uint32_t k = 0, j = 0;
        while(P_THEME_DIR[k] && k < sizeof path - 1){ path[k] = P_THEME_DIR[k]; k++; }
        while(grub_theme_names[i][j] && k < sizeof path - 1) path[k++] = grub_theme_names[i][j++];
        path[k] = 0;
        r = write_verified(path, grub_theme_data[i], grub_theme_size[i]);
        if(r != ESP_OK) return r;
    }

    r = write_verified(P_FALLBACK, grub_efi_img, grub_efi_img_size);
    if(r != ESP_OK) return r;

    if(want_ia32()){
        r = write_verified(P_FALLBACK32, grub_efi32_img, grub_efi32_img_size);
        if(r != ESP_OK) return r;
    }

    if(!fat32_flush()) return ESP_E_WRITE;

    /* Last: confirm Windows' loader is still readable at the size it was.
       Not a proof of correctness, but the single cheapest check that the
       thing we were most afraid of breaking is still there. */
    if(rep->has_microsoft && fat32_exists(P_WINDOWS)){
        if(fat32_file_size(P_WINDOWS) == 0) return ESP_E_VERIFY;
    }
    return ESP_OK;
}

const char *esp_strerror(int code)
{
    switch(code){
    case ESP_OK:           return "ok";
    case ESP_E_LOADER:     return "the built-in UEFI loader is missing or not a\n                                   PE32+ x86_64 image -- this kernel was built\n                                   without include/grub_efi_embed.h";
    case ESP_E_NOGPT:      return "this disk has no GPT";
    case ESP_E_NOESP:      return "no EFI System Partition on this disk";
    case ESP_E_MOUNT:      return "the EFI System Partition would not mount";
    case ESP_E_SPACE:      return "not enough free space on the EFI partition";
    case ESP_E_BACKUP:     return "the boot file already there could not be backed up";
    case ESP_E_WRITE:      return "a write to the EFI partition failed";
    case ESP_E_VERIFY:     return "a file read back wrong after writing";
    case ESP_E_READONLY:   return "that disk cannot be written to";
    case ESP_E_PARAM:      return "bad parameters";
    default:               return "unknown error";
    }
}

/* ── the kernel entry points ────────────────────────────────────────── */
/* Separated from the work above so the suite can drive the work against an
   image file without a disk table, a GPT or an installer behind it. */
#ifndef ESP_NO_KERNEL_GLUE

#include "gpt.h"

extern int      inst_disk_read (int i, uint64_t lba, uint8_t *b);
extern int      inst_disk_write(int i, uint64_t lba, const uint8_t *b);
extern int      inst_disk_is_readonly(int i);
extern int      inst_disk_gpt_parts(int i, gpt_part_t *out, int max);
extern int      inst_disk_has_gpt(int i);

static int g_disk;

static int esp_rd(void *ctx, uint64_t lba, uint8_t *buf){
    (void)ctx; return inst_disk_read(g_disk, lba, buf);
}
static int esp_wr(void *ctx, uint64_t lba, const uint8_t *buf){
    (void)ctx; return inst_disk_write(g_disk, lba, buf);
}

static int mount_esp(int disk, esp_report_t *rep, int want_write)
{
    gpt_part_t p[GPT_MAX_PARTS];
    if(!rep) return ESP_E_PARAM;
    memset(rep, 0, sizeof *rep);
    rep->disk = disk;
    g_disk = disk;

    if(!inst_disk_has_gpt(disk)) return ESP_E_NOGPT;
    int n = inst_disk_gpt_parts(disk, p, GPT_MAX_PARTS);
    if(n <= 0) return ESP_E_NOGPT;

    for(int i = 0; i < n; i++){
        if(!p[i].is_esp) continue;
        if(!fat32_mount_dev(esp_rd, want_write ? esp_wr : 0, 0, p[i].first_lba))
            return ESP_E_MOUNT;
        rep->found   = 1;
        rep->lba     = p[i].first_lba;
        rep->sectors = p[i].last_lba - p[i].first_lba + 1;
        return ESP_OK;
    }
    return ESP_E_NOESP;
}

int esp_find(int disk, esp_report_t *rep)
{
    /* Read-only: mounted with no write function, so nothing reachable from
       here can put a byte on somebody's boot partition. */
    int r = mount_esp(disk, rep, 0);
    if(r != ESP_OK) return r;
    r = survey(rep);
    fat32_unmount();
    return r;
}

int esp_install(int disk, esp_report_t *rep, int havendos_part, int dry_run)
{
    int r;
    if(!rep) return ESP_E_PARAM;
    if(!dry_run && inst_disk_is_readonly(disk)) return ESP_E_READONLY;
    r = mount_esp(disk, rep, dry_run ? 0 : 1);
    if(r != ESP_OK) return r;
    r = esp_install_mounted(rep, havendos_part, dry_run);
    fat32_unmount();
    return r;
}

/* v0.9.18: an installed system brings its ESP menu up to date once, so
   the safe-update logic (fs/safeboot.c) reaches installs made before it
   existed. Only a menu HavenDOS wrote (first line), never one `migrate`
   wrote (it names volumes by serial), and only one without the logic.
   The old menu is copied to grub.old first and the new one read back. */
static int has_sub(const char *h, uint32_t n, const char *needle)
{
    uint32_t m = cstrlen(needle);
    for(uint32_t i = 0; i + m <= n; i++)
        if(memcmp(h + i, needle, m) == 0) return 1;
    return 0;
}

/* v0.9.19.4: why the last refresh did nothing -- 0.9.19.3 on Kyan's HP
   kept the old menu (no Classic look, no Shell only) and nothing said why.
   The boot log and `bootmenu` say it now. */
static const char *g_refresh_why = "not run yet";
const char *esp_refresh_why(void){ return g_refresh_why; }

/* force: rewrite a HavenDOS-written menu even when it looks current */
int esp_refresh_menu_ex(int force)
{
    extern int boot_is_live(void);
    extern int inst_disk_count(void);
    extern int inst_disk_is_boot(int i);
    static char cur[8192];
    if(boot_is_live()){ g_refresh_why = "this is a live session"; return 0; }
    int seen = 0;
    for(int d = 0; d < inst_disk_count(); d++){
        if(!inst_disk_is_boot(d)) continue;
        seen = 1;
        if(!inst_disk_has_gpt(d)){ g_refresh_why = "the boot disk has no GPT (a BIOS install: its menu is on the HavenDOS partition)"; continue; }
        if(inst_disk_is_readonly(d)){ g_refresh_why = "the boot disk is read-only"; return 0; }
        esp_report_t rep;
        int mr = mount_esp(d, &rep, 1);
        if(mr != ESP_OK){ g_refresh_why = "the EFI partition could not be mounted"; return 0; }
        int r = 0;
        uint32_t sz = fat32_exists(P_CFG) ? fat32_file_size(P_CFG) : 0;
        if(!sz) g_refresh_why = "the EFI partition has no /EFI/HAVENDOS/grub.cfg";
        else if(sz >= sizeof cur) g_refresh_why = "grub.cfg is bigger than 8 KB";
        else if(fat32_read(P_CFG, cur, sz) != (int)sz) g_refresh_why = "grub.cfg could not be read";
        else if(sz <= 21 || memcmp(cur, "# Written by HavenDOS", 21) != 0) g_refresh_why = "grub.cfg was not written by HavenDOS -- left alone";
        else if(has_sub(cur, sz, "vol=")) g_refresh_why = "grub.cfg is a two-system menu from `migrate` -- left alone";
        else if(!force && has_sub(cur, sz, MENU_MARK)) g_refresh_why = "the menu is current";
        else {
            if(write_verified("/EFI/HAVENDOS/grub.old", (const uint8_t *)cur, sz) == ESP_OK &&
               write_verified(P_CFG, (const uint8_t *)CFG_TEXT, cstrlen(CFG_TEXT)) == ESP_OK &&
               fat32_flush()){ r = 1; g_refresh_why = "rewritten (the old one is grub.old)"; }
            else { r = -1; g_refresh_why = "writing grub.cfg failed (grub.old kept)"; }
        }
        fat32_unmount();
        return r;
    }
    if(!seen) g_refresh_why = "the boot disk was not found among the disks";
    return 0;
}
int esp_refresh_menu(void){ return esp_refresh_menu_ex(0); }

#endif /* ESP_NO_KERNEL_GLUE */

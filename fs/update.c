/*
 * update.c — HavenDOS ISO-based in-place upgrade with rollback
 *
 * How it works:
 *   1. Detect ATAPI CD-ROM drive (polling, no IRQs)
 *   2. Mount ISO 9660 filesystem on the CD
 *   3. Read /version.txt from the ISO — compare to running version
 *   4. If newer: ask user to confirm
 *   5. Backup /boot/havendos.elf → /boot/havendos.bak on FAT16
 *   6. Stream /boot/havendos.elf from ISO → FAT16
 *   7. Verify ELF magic on written file
 *   8. On verify failure: auto-restore from .bak
 *   9. Prompt reboot
 *
 * The backup at /boot/havendos.bak is the rollback point.
 * GRUB config already boots havendos.elf; a future recovery menu
 * entry will boot havendos.bak as fallback.
 *
 * Requires: a HavenDOS partition mounted -- FAT16, or FAT32 since 0.9.3
 * (see include/sysvol.h) -- and an update source (include/update_src.h).
 */

#include "../include/types.h"
#include "../include/string.h"
#include "../include/vga.h"
#include "../include/atapi.h"
#include "../include/iso9660.h"
#include "../include/fat16.h"
#include "../include/io.h"
#include "../include/update_src.h"
#include "../include/upd_sig.h"
#include "../include/sysvol.h"
extern uint32_t upd_image_crc(const uint8_t *buf, uint32_t len);
extern int fat16_detected(void);  /* v0.7.5: was implicit */

/* v0.7.19 FIX — the second reason 'update' never worked.
   Everything here lives in /boot, which is a SUBDIRECTORY.  fat16_exists(),
   fat16_read(), fat16_write() and fat16_delete() only ever look in the root:
   they hand the whole string to name_to_83() and search the root directory,
   so "/boot/havendos.elf" became a single 8.3 name that does not exist there.
   fat16_exists() therefore reported no current kernel (so no backup was
   taken), and fat16_write() then failed outright — which is exactly what the
   update manager printed: "No existing kernel found" followed by "FAT16 write
   failed", followed by a rollback that had no backup to roll back to.
   The _path variants walk the directory chain and are what this file needs. */
/* v0.8.6.3: these four are in include/fat16.h now, which fs/fat16.c
   also includes -- so the compiler compares the declaration with the
   definition instead of trusting four lines typed out here. */

/* ── Current version string ─────────────────────────────────────
   v0.7.18 FIX — this was frozen at "0.5.9.14" while the OS shipped 0.7.17.   (version-literal-ok: historical note, not a live version)
   ver_cmp() below compares the update ISO against it, so "same version
   already installed" could never fire and any ISO from 0.5.9.15 onward —
   INCLUDING a downgrade — compared as newer and was applied without a
   warning.  It now tracks the real version from include/version.h. */
#include "../include/version.h"
#define HAVENDOS_VERSION HAVENDOS_VER_NUM

/* ── Buffer sizes ───────────────────────────────────────────── */
/* The staging buffer for one kernel image.

   v0.8.4 — this was 2 MB and described as "plenty of room". The kernel is
   2.80 MB. It outgrew the cap some releases ago and nothing noticed,
   because nothing had successfully run `update` since: an update from a
   CD would have stopped at "Kernel too large for update buffer", which
   reads like a corrupt ISO rather than like a kernel that got bigger.

   Note the two sizes involved, because they are not the same file:

     havendos_pass1.elf   1.32 MB   what the INSTALLER writes, embedded
                                    in the final kernel as kernel_elf_data[]
     havendos.elf         2.80 MB   what is on the ISO and what `update`
                                    copies -- it carries the above inside it

   8 MB is chosen to outlast several releases of growth rather than to fit
   today, and it costs nothing at boot: the buffer comes from the physical
   allocator only while `update` or `rollback` is running.
   tools/check_update_size.py fails the build if the kernel ever passes it
   again. */
#define MAX_ELF_SIZE   (32 * 1024 * 1024)
/* v0.9.11: 32 MB (was 8). Kernels up to 0.9.10 still refuse anything over
   8 MB -- that is their own copy of this line -- so 0.9.11 is the bridge:
   a system on 0.9.10 or older takes 0.9.11 (which is under 8 MB) first, and
   from then on a kernel of up to 32 MB arrives. tools/check_update_size.py
   says when a kernel grows past what the old updaters take. The buffer is
   only as big as memory allows: 32, then 16, then 8 MB (g_elf_cap). */
#define BRIDGE_ELF_SIZE (8 * 1024 * 1024)

/* v0.7.18 — this was `static uint8_t g_elf_buf[MAX_ELF_SIZE]`: two megabytes
   of BSS reserved at every boot for a buffer only the update and rollback
   commands ever touch.  It is now taken from the physical allocator when one
   of those commands runs and handed straight back afterwards, so an ordinary
   boot never pays for it.  The wrappers at the bottom of this file own the
   lifetime, which is what keeps the many early returns in cmd_update() from
   each needing their own release. */
extern void *pmm_alloc_contig(uint32_t nblocks);
extern void  pmm_free_contig(void *p, uint32_t nblocks);
static uint8_t *g_elf_buf = 0;
static uint32_t g_elf_cap = 0;     /* bytes g_elf_buf holds */

/* Version string buffer */
static char g_iso_version[64];

/* ── External dependencies ──────────────────────────────────── */
extern int  keyboard_getchar(void);
extern void sleep_ms(uint32_t ms);

/* ── v0.9.11: where the words go ─────────────────────────────────
   The `update` command writes to the console. The Updates app (shell/
   updates.c) runs the SAME steps -- one updater, two faces -- and hands
   in its own text, colour, question and progress functions. Everything
   below writes through these. */
#include "../include/upd_ui.h"
static const upd_ui_t *g_ui = 0;
/* v0.9.20.2: include/bgjob.h. Critical: no restart in the middle of this. */
extern void bg_critical(int on) __attribute__((weak));
extern void bg_breathe(void) __attribute__((weak));
static void critical(int on) { if (bg_critical) bg_critical(on); }
static int g_last_ok = 0;            /* the last run ended in "complete" */

static void u_puts(const char *s) {
    if (g_ui && g_ui->text) g_ui->text(s); else vga_puts(s);
}
#define vga_puts(s) u_puts(s)

/* ── Internal helpers ───────────────────────────────────────── */

static void update_color(uint8_t fg, uint8_t bg) {
    if (g_ui && g_ui->color) { g_ui->color(fg); return; }
    vga_set_color((vga_color_t)fg, (vga_color_t)bg);
}

#define UC_HEADER  update_color(VGA_LIGHT_CYAN,  VGA_BLACK)
#define UC_OK      update_color(VGA_LIGHT_GREEN, VGA_BLACK)
#define UC_WARN    update_color(VGA_YELLOW,       VGA_BLACK)
#define UC_ERR     update_color(VGA_LIGHT_RED,    VGA_BLACK)
#define UC_NORM    update_color(VGA_WHITE,        VGA_BLACK)
#define UC_DIM     update_color(VGA_DARK_GREY,    VGA_BLACK)

static void step(const char *msg) {
    UC_DIM; vga_puts("  >> "); UC_NORM; vga_puts(msg); vga_puts("\n");
}
static void ok(const char *msg) {
    UC_OK;  vga_puts("  OK   "); UC_NORM; vga_puts(msg); vga_puts("\n");
}
static void warn(const char *msg) {
    UC_WARN; vga_puts("  WARN "); UC_NORM; vga_puts(msg); vga_puts("\n");
}
static void err(const char *msg) {
    UC_ERR;  vga_puts("  ERR  "); UC_NORM; vga_puts(msg); vga_puts("\n");
}

/* Wait for Y/N key, return 1 for Y, 0 for N */
static int confirm(const char *prompt) {
    if (g_ui && g_ui->confirm) {
        int r = g_ui->confirm(prompt);
        vga_puts(prompt); vga_puts(r ? ": yes\n" : ": no\n");
        return r;
    }
    UC_WARN; vga_puts(prompt); vga_puts(" [Y/N]: "); UC_NORM;
    for (;;) {
        int c = keyboard_getchar();
        if (c == 'y' || c == 'Y') { vga_puts("Y\n"); return 1; }
        if (c == 'n' || c == 'N') { vga_puts("N\n"); return 0; }
        if (c == 27 || c == 'q') { vga_puts("N\n"); return 0; } /* ESC = no */
        sleep_ms(10);
    }
}

/* Very simple version compare: "0.5.9.13" vs "0.5.9.14"   version-literal-ok
   Returns:  1 if a > b
             0 if a == b
            -1 if a < b  */
/* Parse up to 4 numeric components out of a version string.
   Returns how many were found.

   v0.7.19 FIX — this is why 'update' never worked.

   The ISO carries its version in /version.txt, which make_version.py writes in
   DISPLAY form, with a leading v, while the running system compares against
   HAVENDOS_VER_NUM, which is bare.  The old parser started
   at the first character and only consumed digits, so for a v-prefixed string
   the inner loop matched nothing, n stayed 0, and `if (*p == '.')` was false
   because *p
   was still the 'v' — so p never advanced.  The outer loop then ran four times
   on the same character and produced all zeroes.

   A genuinely NEWER ISO therefore compared as OLDER, and the update manager
   asked "Downgrade to older version?" for every upgrade.  Answering no — the
   sensible answer to that question — cancelled it.

   The lead-in is skipped, and a component that consumes no digits now breaks
   out instead of spinning. */
static int ver_parse(const char *s, int out[4]) {
    for (int j = 0; j < 4; j++) out[j] = 0;
    if (!s) return 0;
    const char *p = s;
    /* Skip 'v', 'V' or any other non-digit lead-in. */
    while (*p && (*p < '0' || *p > '9')) p++;
    int i = 0;
    while (*p && i < 4) {
        int n = 0, any = 0;
        while (*p >= '0' && *p <= '9') { n = n*10 + (*p++ - '0'); any = 1; }
        if (!any) break;              /* never spin on a non-digit */
        out[i++] = n;
        if (*p == '.') p++;
        else break;                   /* trailing text ends the version */
    }
    return i;
}

int ver_cmp(const char *a, const char *b) {
    int av[4], bv[4];
    int na = ver_parse(a, av);
    int nb = ver_parse(b, bv);
    /* A string with no digits at all is not a version. Treat it as equal to
       nothing rather than as 0.0.0.0, which would make every real version
       look newer than it. */
    if (!na && !nb) return 0;
    if (!na) return -1;
    if (!nb) return  1;
    for (int j = 0; j < 4; j++) {
        if (av[j] > bv[j]) return  1;
        if (av[j] < bv[j]) return -1;
    }
    return 0;
}

/* Strip trailing whitespace/newlines from a string */
static void strip_nl(char *s) {
    int n = strlen(s);
    while (n > 0 && (s[n-1] == '\n' || s[n-1] == '\r' ||
                     s[n-1] == ' '  || s[n-1] == '\t'))
        s[--n] = 0;
}

/* Progress bar: filled / total, width 40 */
static void draw_progress(uint32_t done, uint32_t total) {
    if (bg_breathe) bg_breathe();
    if (g_ui && g_ui->progress) { g_ui->progress(done, total); return; }
    int w = 38;
    int fill = 0;
    if (total > 0) {
        uint32_t tw = total / (uint32_t)w;
        fill = (tw > 0) ? (int)(done / tw) : w;
        if (fill > w) fill = w;
    }
    vga_puts("\r  [");
    update_color(VGA_LIGHT_GREEN, VGA_BLACK);
    for (int i = 0; i < fill; i++) vga_puts("=");
    UC_DIM;
    for (int i = fill; i < w; i++) vga_puts("-");
    UC_NORM;
    vga_puts("] ");
    /* percentage */
    /* avoid 64-bit division — scale down both sides first */
    uint32_t pct = 0;
    if (total > 0) {
        /* done/total * 100: divide total by 100 first to keep 32-bit */
        uint32_t t100 = total / 100;
        pct = (t100 > 0) ? (done / t100) : ((done >= total) ? 100 : 0);
        if (pct > 100) pct = 100;
    }
    char pbuf[8]; 
    utoa(pct, pbuf, 10);
    vga_puts(pbuf); vga_puts("%  ");
}

/* ── Restore from backup ─────────────────────────────────────── */
static int do_restore(void) {
    step("Restoring /boot/havendos.bak to /boot/havendos.elf ...");

    /* Read backup into our buffer */
    int bak_sz = sysvol_read("/boot/havendos.bak", (char *)g_elf_buf, g_elf_cap);
    if (bak_sz < 4) {
        err("Backup read failed or too small.");
        return 0;
    }
    /* Verify backup is ELF */
    if (g_elf_buf[0] != 0x7F || g_elf_buf[1] != 'E' ||
        g_elf_buf[2] != 'L'  || g_elf_buf[3] != 'F') {
        err("Backup is not a valid ELF. Cannot restore.");
        return 0;
    }
    /* Write back.  See the note on return conventions at the first write. */
    if (sysvol_write("/boot/havendos.elf", (const char *)g_elf_buf,
                    (uint32_t)bak_sz) <= 0) {
        err("Failed to write restored ELF to disk.");
        return 0;
    }
    ok("Restored successfully from backup.");
    return 1;
}

/* ── Main update entry point ────────────────────────────────── */
/* v0.8.4 — this used to be four steps bound to an ATAPI CD-ROM: detect the
   drive, mount ISO 9660, read /version.txt, stream /boot/havendos.elf.  The
   laptop HavenDOS is aimed at has no optical drive, no USB mass storage in
   this kernel and no supported NIC, so `update` could not run on it at all
   and every release reached it by re-running the additive installer beside
   a live Windows partition.

   Those four steps now live behind the interface in include/update_src.h,
   with an EFI System Partition implementation beside the CD-ROM one, and
   ONE function choosing between them.  See that header for why there are
   two implementations from the first day rather than one. */
static void cmd_update_inner(void) {
    const upd_source_t *src = 0;
    upd_manifest_t      man;
    int                 mc;
    int                 wrote_kernel = 0;   /* has anything been overwritten yet */

    vga_puts("\n");
    UC_HEADER;
    vga_puts("  +------------------------------------------+\n");
    vga_puts("  |       HavenDOS Update Manager           |\n");
    vga_puts("  +------------------------------------------+\n");
    UC_NORM;
    vga_puts("\n");

    /* ── Prerequisite: must be running from disk install ── */
    /* v0.9.3: FAT16 or FAT32 -- an install above 2047 MB is FAT32, and
       this line used to tell a disk install it was not one. */
    if (sysvol_kind() == SYSVOL_NONE) {
        err("No HavenDOS partition is mounted (no FAT16, no FAT32).");
        UC_DIM;
        vga_puts("  You must be running from a disk install to use 'update'.\n");
        vga_puts("  Boot the new ISO and use 'install' instead.\n\n");
        UC_NORM;
        return;
    }

    /* ── Step 1: find an update source ──
       upd_source_select() is the only place in the tree that decides
       this, and upd_source_label() is the only place that names it. */
    step("Looking for an update...");
    src = upd_source_select();
    if (!src) {
        err("No update found.");
        UC_DIM;
        vga_puts("  Put the new kernel and update.inf in\n");
        vga_puts("    " UPD_ESP_DIR "\n");
        vga_puts("  on the EFI System Partition, or attach an update ISO\n");
        vga_puts("  as a CD drive, then run 'update' again.\n\n");
        UC_NORM;
        return;
    }
    UC_NORM; vga_puts("  Source  : ");
    update_color(VGA_LIGHT_CYAN, VGA_BLACK);
    vga_puts(upd_source_label(src)); vga_puts("\n"); UC_NORM;

    /* ── WHY NOT THE STICK, v0.8.6.5 ──────────────────────────────
       A stick is probed before the ESP, so reaching any other source
       means the USB probe said no -- and "it only found the ESP" is
       four different failures wearing one face. The probe counted what
       it saw; this prints it, once, in the one place somebody is
       already looking. */
    if (src->kind != UPD_SRC_USB) {
        upd_usb_why_t w;
        upd_usb_why(&w);
        UC_DIM;
        vga_puts("            no update staged on a USB stick -- ");
        if (w.removable == 0) {
            vga_puts("no removable disk\n");
            vga_puts("            on the bus. Try 'usb rescan', then "
                     "'disk'.\n");
        } else if (w.volumes == 0 && w.xvolumes == 0) {
            vga_puts("a stick is there with\n");
            vga_puts("            no FAT32 and no exFAT volume on it. "
                     "'fat32'\n");
            vga_puts("            says what it actually is; FAT16 is "
                     "not read here.\n");
        } else if (w.mounted == 0 && w.xmounted == 0) {
            /* Which TYPE would not mount, because they are different
               bugs with different fixes -- 'fat32' and 'exfat' both
               name their refusal, and saying which command to run is
               the difference between a report and a round trip. */
            if (w.volumes) {
                vga_puts("its FAT32 volume\n");
                vga_puts("            would not mount. 'fat32' names "
                         "the refusal.\n");
            } else {
                vga_puts("its exFAT volume\n");
                vga_puts("            would not mount. 'exfat' names "
                         "the refusal.\n");
            }
        } else {
            vga_puts("no manifest on it at\n");
            vga_puts("            " UPD_ESP_MANIFEST "\n");
        }
        UC_NORM;
    }

    /* From here on every exit goes through done: so the source is always
       released.  The ESP source holds fs/fat32.c's single mount slot while
       it is open, which is the system's own, so leaking it would leave the
       machine unable to read its own FAT32 volumes until a reboot. */

    /* ── Step 2: read the manifest ── */
    step("Reading update manifest...");
    mc = src->manifest(&man);
    if (mc != UPDM_OK) {
        extern int upd_net_last_error(void) __attribute__((weak));
        if (src->kind == UPD_SRC_NET && upd_net_last_error && upd_net_last_error() == 0)
            err("GitHub has no release for this system yet.");
        else
        err(upd_manifest_strerror(mc));
        UC_DIM;
        if (src->kind == UPD_SRC_ESP) {
            vga_puts("  Expected a manifest at\n");
            vga_puts("    " UPD_ESP_MANIFEST "\n");
        }
        vga_puts("\n");
        UC_NORM;
        goto done;
    }

    /* ── v0.9.12: a local update that is not newer does not block the
       internet. Kyan's ESP still holds the last update he staged, and the
       ISO's CD carries its own version: either would otherwise be "the
       source" forever, and GitHub would never be asked. */
    {
        char v[64];
        strncpy(v, man.version, 63); v[63] = 0; strip_nl(v);
        extern const upd_source_t UPD_SRC_NET_DESC __attribute__((weak));
        /* 0.9.20: the same release for the other architecture IS newer
           here -- it is what `update arch` asked for */
        int other_arch = (man.arch == 64) != (HAVENDOS_ARCH_BITS == 64);
        if (src->kind != UPD_SRC_NET && !other_arch && ver_cmp(v, HAVENDOS_VERSION) <= 0 &&
            &UPD_SRC_NET_DESC && UPD_SRC_NET_DESC.probe()) {
            UC_DIM;
            vga_puts("  That one is not newer -- asking GitHub instead.\n");
            UC_NORM;
            if (src->release) src->release();
            src = &UPD_SRC_NET_DESC;
            UC_NORM; vga_puts("  Source  : ");
            update_color(VGA_LIGHT_CYAN, VGA_BLACK);
            vga_puts(upd_source_label(src)); vga_puts("\n"); UC_NORM;
            mc = src->manifest(&man);
            if (mc != UPDM_OK) {
                extern const char *http_strerror(int);
                int e = upd_net_last_error();
                if (e == 0) { err("GitHub has no release for this system yet."); vga_puts("\n"); goto done; }
                err("GitHub could not be reached:");
                UC_DIM; vga_puts("  ");
                if (e < 0) vga_puts(http_strerror(e));
                else { char b[12]; utoa((uint32_t)e, b, 10); vga_puts("HTTP "); vga_puts(b); }
                vga_puts("\n\n"); UC_NORM;
                goto done;
            }
        }
    }

    strncpy(g_iso_version, man.version, 63);
    g_iso_version[63] = 0;
    strip_nl(g_iso_version);

    UC_NORM; vga_puts("  Running : "); update_color(VGA_LIGHT_GREEN, VGA_BLACK);
    vga_puts(HAVENDOS_VERSION); vga_puts("\n");
    UC_NORM; vga_puts("  Offered : ");
    update_color(VGA_LIGHT_CYAN, VGA_BLACK);
    vga_puts(g_iso_version); vga_puts("\n");
    UC_NORM; vga_puts("  Size    : ");
    { char szb[16]; utoa(man.size / 1024u, szb, 10);
      vga_puts(szb); vga_puts(" KB"); }
    if (man.have_crc) {
        UC_DIM; vga_puts("   (checksummed)"); UC_NORM;
    } else {
        UC_DIM; vga_puts("   (no checksum here)"); UC_NORM;
    }
    vga_puts("\n\n");

    /* ── v0.9.7: the channel (THS-RM-1004) ──
       A system follows a channel; an update on a LESS stable one is
       refused before anything is written, and the refusal names both
       and the command that changes it. A manifest from before 0.9.7
       names no channel and is taken as it always was. */
    {
        extern int ver_subscription(void), ver_channel_accepts(int, int);
        extern const char *ver_channel_name(int);
        int sub = ver_subscription();
        if (man.channel >= 0) {
            UC_NORM; vga_puts("  Channel : ");
            update_color(VGA_LIGHT_CYAN, VGA_BLACK);
            vga_puts(ver_channel_name(man.channel));
            UC_DIM; vga_puts("   (this system follows ");
            vga_puts(ver_channel_name(sub)); vga_puts(")\n\n"); UC_NORM;
        }
        if (!ver_channel_accepts(sub, man.channel)) {
            update_color(VGA_LIGHT_RED, VGA_BLACK);
            vga_puts("  This update is on the "); vga_puts(ver_channel_name(man.channel));
            vga_puts(" channel. This system follows ");
            vga_puts(ver_channel_name(sub)); vga_puts(",\n");
            vga_puts("  and takes only updates at least that stable. Nothing was written.\n");
            UC_NORM;
            vga_puts("  To take it anyway:  update channel ");
            vga_puts(man.channel == 20 ? "beta" : man.channel == 30 ? "public-beta" :
                     man.channel == 40 ? "preview" : "beta");
            vga_puts("\n\n");
            goto done;
        }
    }

    /* ── 15 Dec 2026: the 64-bit beta ──
       arch=x86_64 is a kernel that only starts in long mode. On a
       processor without it the machine would not boot again, so it is
       refused here, before anything is written. */
    {
        extern int ver_arch_ok(int);
        if (man.arch == 64) {
            UC_NORM; vga_puts("  Kernel  : ");
            update_color(VGA_LIGHT_CYAN, VGA_BLACK);
            vga_puts("64-bit (x86-64)\n\n"); UC_NORM;
        }
        if (!ver_arch_ok(man.arch)) {
            update_color(VGA_LIGHT_RED, VGA_BLACK);
            vga_puts("  This update is the 64-bit kernel, and this processor cannot\n");
            vga_puts("  run 64-bit code. Nothing was written.\n\n");
            UC_NORM;
            goto done;
        }
    }

    /* ── Version check ── */
    if ((man.arch == 64) != (HAVENDOS_ARCH_BITS == 64)) {
        /* v0.9.17.2: 32-bit <-> 64-bit, whatever the numbers -- often the
           same release built twice. 0.9.20: both are Stable; `update arch`
           chooses (/boot/arch.inf). */
        UC_WARN;
        vga_puts(man.arch == 64
                 ? "  This switches the system to the 64-bit kernel. Your files\n"
                   "  and apps stay. `rollback` or `update arch 32` goes back.\n\n"
                 : "  This switches the system back to the 32-bit kernel.\n"
                   "  `update arch 64` goes back to 64-bit.\n\n");
        UC_NORM;
        if (!confirm("  Switch kernels")) {
            vga_puts("  Update cancelled.\n\n");
            goto done;
        }
    } else if (strcmp(g_iso_version, "unknown") != 0) {
        int cmp = ver_cmp(g_iso_version, HAVENDOS_VERSION);
        /* a Beta's own number, now released on a more stable channel */
        if (cmp == 0 && man.channel > HAVENDOS_CHANNEL_ID) cmp = 1;
        if (cmp == 0) {
            UC_WARN;
            vga_puts("  Same version already installed.\n\n");
            UC_NORM;
            if (!confirm("  Apply same version anyway")) {
                vga_puts("  Update cancelled.\n\n");
                goto done;
            }
        } else if (cmp < 0) {
            UC_WARN;
            vga_puts("  Offered version is OLDER than installed.\n\n");
            UC_NORM;
            if (!confirm("  Downgrade to older version")) {
                vga_puts("  Update cancelled.\n\n");
                goto done;
            }
        } else {
            if (!confirm("  Install this update")) {
                vga_puts("  Update cancelled.\n\n");
                goto done;
            }
        }
    } else {
        if (!confirm("  Apply update of unknown version")) {
            vga_puts("  Update cancelled.\n\n");
            goto done;
        }
    }

    vga_puts("\n");

    if (man.size > g_elf_cap) {
        /* Say both numbers. The 0.8.3.1 lesson: a refusal that names a
           limit without naming what was measured against it sends the
           reader to check the wrong thing. */
        err("Kernel too large for the update buffer.");
        UC_DIM;
        vga_puts("  offered ");
        { char b[16]; utoa(man.size / 1024u, b, 10); vga_puts(b); }
        vga_puts(" KB, buffer holds ");
        { char b[16]; utoa(g_elf_cap / 1024u, b, 10); vga_puts(b); }
        vga_puts(" KB\n\n");
        UC_NORM;
        goto done;
    }

    /* ── Step 3: Backup current kernel ──
       Before the new image is read, because both use the same staging
       buffer, and before anything is written, because that is the point
       of a backup. */
    step("Backing up current kernel to /boot/havendos.bak ...");

    if (sysvol_exists("/boot/havendos.elf")) {
        int cur_sz = sysvol_read("/boot/havendos.elf", (char *)g_elf_buf, g_elf_cap);
        if (cur_sz < 4) {
            warn("Could not read current kernel for backup - continuing anyway.");
        } else {
            if (sysvol_exists("/boot/havendos.bak"))
                sysvol_delete("/boot/havendos.bak");

            /* v0.7.19 FIX — the third reason 'update' never worked.

               Both fat16_write() and fat16_write_path() -- and so sysvol_write() -- return the NUMBER OF BYTES
               WRITTEN on success and a negative value on failure.  Every call here tested
               `!= 0`, so a successful write of a 1.2 MB kernel returned 1230708 and was
               read as a failure.  The update manager printed "FAT16 write failed" and
               rolled back a write that had in fact just succeeded.

               Failure is < 0.  A zero return means zero bytes written, which for a kernel
               is also not success, so both are treated as failure below. */
            if (sysvol_write("/boot/havendos.bak", (const char *)g_elf_buf,
                            (uint32_t)cur_sz) <= 0) {
                warn("Backup write failed. Continuing without backup.");
            } else {
                char bkbuf[16]; utoa((uint32_t)cur_sz / 1024, bkbuf, 10);
                UC_NORM; vga_puts("  Backed up "); vga_puts(bkbuf);
                vga_puts(" KB -> /boot/havendos.bak\n");
            }
        }
    } else {
        warn("No existing kernel found - first install path.");
    }

    /* ── Step 4: Read the new kernel into the staging buffer ── */
    step("Reading new kernel...");
    vga_puts("\n");

    for (uint32_t i = 0; i < man.size; i += 262144u) {
        memset(g_elf_buf + i, 0, man.size - i < 262144u ? man.size - i : 262144u);
        if (bg_breathe) bg_breathe();
    }

    if (!src->read_image(&man, g_elf_buf, g_elf_cap, draw_progress)) {
        vga_puts("\n");
        err("Read error while fetching the new kernel.");
        if (src->kind == UPD_SRC_NET) {
            /* v0.9.12.2: say what the download got */
            char d[96];
            upd_net_describe(d, sizeof d, man.size);
            UC_DIM; vga_puts("  "); vga_puts(d); vga_puts("\n"); UC_NORM;
            /* v0.9.14: and how the USB link was doing (a phone's hotspot) */
            {   extern int usbnet_summary(char *out, int cap) __attribute__((weak));
                char u[120];
                if (usbnet_summary && usbnet_summary(u, sizeof u)) {
                    UC_DIM; vga_puts("  "); vga_puts(u); vga_puts("\n"); UC_NORM;
                } }
        }
        UC_DIM;
        vga_puts("  Nothing has been written. The running kernel is untouched.\n\n");
        UC_NORM;
        goto done;
    }

    vga_puts("\n\n");
    ok("Kernel read complete.");

    /* ── Step 5: Verify ELF magic in the buffer ── */
    step("Verifying ELF integrity...");
    if (g_elf_buf[0] != 0x7F || g_elf_buf[1] != 'E' ||
        g_elf_buf[2] != 'L'  || g_elf_buf[3] != 'F') {
        err("ELF magic check FAILED. The image is not a kernel.");
        UC_DIM;
        vga_puts("  Nothing has been written. The running kernel is untouched.\n\n");
        UC_NORM;
        goto done;
    }
    ok("ELF magic valid (7F 45 4C 46).");

    /* ── Step 6: Verify the checksum, BEFORE the first byte is written ──
       The ATAPI path checked four bytes of ELF magic and trusted the rest,
       because an ISO is a single object that was either read or not.  A
       file copied onto an EFI System Partition by hand from Windows is
       not that: it can be truncated by a full volume, half-written by a
       stick pulled out early, or simply the wrong file.  A kernel that is
       a valid ELF and the wrong bytes passes every check this command had
       before 0.8.4, and does not boot. */
    if (man.have_crc) {
        step("Verifying checksum...");
        if (upd_image_crc(g_elf_buf, man.size) != man.crc) {
            err("Checksum MISMATCH - the image is damaged, or is not the");
            err("one the manifest describes.");
            UC_DIM;
            vga_puts("  Nothing has been written. The running kernel is untouched.\n\n");
            UC_NORM;
            goto done;
        }
        ok("Checksum matches the manifest.");
    } else {
        warn("This source carries no checksum - ELF magic only.");
    }

    /* ── Step 6b (v0.9.11): the signature ──
       The checksum says the bytes are the ones the manifest describes; the
       signature says Tech Haven Studios made the manifest. A bad signature
       is refused outright. No signature at all is a build that did not go
       through the release workflow -- Kyan's own, or the bundle zip -- so
       it is allowed, but only after a question that says what it means. */
    {
        int sv = upd_sig_check(g_elf_buf, man.size, man.version, man.have_sig, man.sig);
        step("Checking the signature...");
        if (sv == UPD_SIG_GOOD) {
            UC_OK; vga_puts("  OK   "); UC_NORM;
            vga_puts("Signed by Tech Haven Studios (key ");
            vga_puts(upd_sig_key_id()); vga_puts(").\n");
        } else if (sv == UPD_SIG_BAD) {
            err("The signature does NOT match. This update was changed after");
            err("it was signed, or was not signed by Tech Haven Studios.");
            UC_DIM;
            vga_puts("  Nothing has been written. The running kernel is untouched.\n\n");
            UC_NORM;
            goto done;
        } else {
            warn("This update is not signed. Builds from GitHub releases are;");
            warn("one you built yourself, or got from someone else, is not.");
            if (!confirm("  Install it anyway")) {
                vga_puts("  Update cancelled. Nothing has been written.\n\n");
                goto done;
            }
        }
    }

    /* ── Step 7: Write the new kernel to the system volume ── */
    step("Writing new kernel to disk...");

    critical(1);
    /* v0.9.20.2: on FAT32 the old kernel stays whole until the new one is
       (fat32_sys_write_file); only FAT16 clears it away first */
    if (sysvol_kind() != SYSVOL_FAT32 && sysvol_exists("/boot/havendos.elf"))
        sysvol_delete("/boot/havendos.elf");

    wrote_kernel = 1;
    if (sysvol_write("/boot/havendos.elf", (const char *)g_elf_buf,
                         man.size) <= 0) {
        err(sysvol_kind() == SYSVOL_FAT32 ? "FAT32 write failed."
                                          : "FAT16 write failed.");
        goto rollback;
    }

    /* ── Step 8: Verify the written file by reading it back ── */
    step("Verifying disk write...");
    {
        uint8_t check[4] = {0,0,0,0};
        int chk = sysvol_read("/boot/havendos.elf", (char *)check, 4);
        if (chk < 4 || check[0] != 0x7F || check[1] != 'E' ||
            check[2] != 'L' || check[3] != 'F') {
            err("Disk verify FAILED. Written file is corrupt.");
            goto rollback;
        }
    }
    ok("Disk write verified.");
    /* v0.9.18: safe update. The new kernel is on trial until it reaches
       the desktop; two failed starts and GRUB boots the backup, which
       puts itself back (fs/safeboot.c). */
    {
        extern int safeboot_mark_pending(const char *newver);
        if (safeboot_mark_pending(man.version[0] ? man.version : g_iso_version))
            ok("Safe update on: two failed starts bring this version back.");
    }

    /* ── Done ── */
    vga_puts("\n");
    UC_HEADER;
    vga_puts("  +------------------------------------------+\n");
    if (strcmp(g_iso_version, "unknown") != 0) {
        vga_puts("  |     Update complete! HavenDOS ");
        vga_puts(g_iso_version);
        vga_puts("      |\n");
    } else {
        vga_puts("  |         Update complete!                |\n");
    }
    vga_puts("  |  Reboot to run the new version.         |\n");
    vga_puts("  +------------------------------------------+\n");
    UC_NORM;
    vga_puts("\n");
    UC_DIM;
    vga_puts("  Backup kept at /boot/havendos.bak for rollback.\n");
    vga_puts("  Run 'reboot' when ready.\n\n");
    UC_NORM;
    g_last_ok = 1;
    goto done;

rollback:
    /* Only reached once something has actually been overwritten.  Before
       0.8.4 a failed download also ran this, which wrote the backup back
       over a kernel nothing had touched -- a pointless write to the boot
       partition on the one path where the machine was already fine. */
    if (!wrote_kernel) goto done;
    vga_puts("\n");
    UC_WARN; vga_puts("  Attempting automatic rollback...\n"); UC_NORM;
    if (do_restore()) {
        UC_OK; vga_puts("  System restored from backup. Reboot to continue.\n\n"); UC_NORM;
    } else {
        UC_ERR;
        vga_puts("  CRITICAL: Rollback failed.\n");
        vga_puts("  Boot from ISO and run 'install' to recover.\n\n");
        UC_NORM;
    }

done:
    critical(0);
    if (src && src->release) src->release();
}


/* ── Rollback command: restore from backup manually ─────────── */
static void cmd_rollback_inner(void) {
    vga_puts("\n");
    UC_WARN;
    vga_puts("  HavenDOS Rollback\n");
    UC_NORM;
    vga_puts("\n");

    if (sysvol_kind() == SYSVOL_NONE) {
        err("No HavenDOS partition mounted. Must be on a disk install.");
        vga_puts("\n");
        return;
    }

    if (!sysvol_exists("/boot/havendos.bak")) {
        err("No backup found at /boot/havendos.bak.");
        UC_DIM; vga_puts("  Run 'update' first to create a backup.\n\n"); UC_NORM;
        return;
    }

    vga_puts("  This will restore the previous kernel from /boot/havendos.bak.\n\n");
    if (!confirm("  Restore previous version")) {
        vga_puts("  Rollback cancelled.\n\n");
        return;
    }

    vga_puts("\n");
    critical(1);
    if (do_restore()) {
        vga_puts("\n");
        { extern void safeboot_clear(void); safeboot_clear(); }
        UC_OK; vga_puts("  Rollback complete. Run 'reboot' to boot previous version.\n\n");
        UC_NORM;
        g_last_ok = 1;
    } else {
        vga_puts("\n");
        UC_ERR;
        vga_puts("  Rollback failed. Boot from ISO and run 'install' to recover.\n\n");
        UC_NORM;
    }
}


/* ── buffer lifetime ─────────────────────────────────────────────────
   Acquire once on entry, release on exit, so every early return inside the
   command bodies is covered without threading cleanup through all of them. */
static int elf_buf_acquire(void) {
    if (g_elf_buf) return 1;
    for (uint32_t cap = MAX_ELF_SIZE; cap >= BRIDGE_ELF_SIZE; cap /= 2) {
        g_elf_buf = (uint8_t *)pmm_alloc_contig(cap / 4096u);
        if (g_elf_buf) { g_elf_cap = cap; return 1; }
    }
    return 0;
}
static void elf_buf_release(void) {
    if (!g_elf_buf) return;
    pmm_free_contig(g_elf_buf, g_elf_cap / 4096u);
    g_elf_buf = 0; g_elf_cap = 0;
}

/* cmd_update() and cmd_rollback() are in shell/updates.c since v0.9.20.2:
   they run the updater below as a background job. */

/* ── v0.9.11: for the Updates app (include/upd_ui.h) ──────────────── */

int upd_run_ui(const upd_ui_t *ui, int rollback)
{
    g_ui = ui; g_last_ok = 0;
    if (!elf_buf_acquire()) {
        err("Not enough free memory to stage a kernel image.");
        g_ui = 0;
        return 0;
    }
    if (rollback) cmd_rollback_inner(); else cmd_update_inner();
    critical(0);
    elf_buf_release();
    g_ui = 0;
    return g_last_ok;
}

int upd_have_backup(void)
{
    return sysvol_kind() != SYSVOL_NONE && sysvol_exists("/boot/havendos.bak");
}

/* Looks, writes nothing: where an update would come from, what it is. */
int upd_check(upd_check_t *out)
{
    upd_manifest_t man;
    const upd_source_t *src;
    memset(out, 0, sizeof *out);
    if (sysvol_kind() == SYSVOL_NONE) { out->state = UPDC_NOT_INSTALLED; return out->state; }
    src = upd_source_select();
    if (!src) { out->state = UPDC_NONE; return out->state; }
    strncpy(out->source, upd_source_label(src), sizeof out->source - 1);
    int mc = src->manifest(&man);
    if (mc != UPDM_OK) {
        strncpy(out->why, upd_manifest_strerror(mc), sizeof out->why - 1);
        if (src->kind == UPD_SRC_NET) {
            /* v0.9.12: say what the internet said */
            extern const char *http_strerror(int);
            int e = upd_net_last_error();
            strcpy(out->why, "GitHub could not be reached: ");
            if (e == 0) strcpy(out->why, "GitHub has no release for this system yet.");
            else if (e < 0) strncat(out->why, http_strerror(e), sizeof out->why - 32);
            else { char b[12]; utoa((uint32_t)e, b, 10); strcat(out->why, "HTTP "); strcat(out->why, b); }
        }
        out->state = UPDC_BAD;
    } else {
        extern int ver_subscription(void), ver_channel_accepts(int, int);
        /* v0.9.12: as in the update itself -- not newer here, ask GitHub */
        {
            char v[32]; strncpy(v, man.version, 31); v[31] = 0; strip_nl(v);
            extern const upd_source_t UPD_SRC_NET_DESC __attribute__((weak));
            int other_arch = (man.arch == 64) != (HAVENDOS_ARCH_BITS == 64);
            if (src->kind != UPD_SRC_NET && !other_arch && ver_cmp(v, HAVENDOS_VERSION) <= 0 &&
                &UPD_SRC_NET_DESC && UPD_SRC_NET_DESC.probe()) {
                upd_manifest_t nm;
                if (src->release) src->release();
                src = &UPD_SRC_NET_DESC;
                strncpy(out->source, upd_source_label(src), sizeof out->source - 1);
                if (src->manifest(&nm) == UPDM_OK) man = nm;
                else {
                    extern const char *http_strerror(int);
                    int e = upd_net_last_error();
                    strcpy(out->why, "GitHub could not be reached: ");
                    if (e == 0) strcpy(out->why, "GitHub has no release for this system yet.");
                    else if (e < 0) strncat(out->why, http_strerror(e), sizeof out->why - 32);
                    else { char b[12]; utoa((uint32_t)e, b, 10); strcat(out->why, "HTTP "); strcat(out->why, b); }
                    out->state = UPDC_BAD;
                    return out->state;
                }
            }
        }
        strncpy(out->version, man.version, sizeof out->version - 1);
        strip_nl(out->version);
        strncpy(out->codename, man.codename, sizeof out->codename - 1);
        out->size = man.size;
        out->signed_ = man.have_sig;
        out->arch = man.arch;
        out->cmp = ver_cmp(out->version, HAVENDOS_VERSION);
        /* v0.9.17.2: the same number built for the other architecture
           (32-bit <-> 64-bit) is a change worth taking, not "up to date"
           -- it is how `update arch` switches. */
        if (out->cmp == 0 && (man.arch == 64) != (HAVENDOS_ARCH_BITS == 64))
            out->cmp = 1;
        /* 24 Dec 2026: so is a Beta's own number on a more stable channel */
        if (out->cmp == 0 && man.channel > HAVENDOS_CHANNEL_ID)
            out->cmp = 1;
        out->channel_ok = ver_channel_accepts(ver_subscription(), man.channel);
        {
            extern int ver_arch_ok(int);
            if (!ver_arch_ok(man.arch)) { out->state = UPDC_ARCH; goto checked; }
        }
        out->state = !out->channel_ok ? UPDC_CHANNEL : out->cmp > 0 ? UPDC_NEWER
                   : out->cmp == 0 ? UPDC_SAME : UPDC_OLDER;
    }
checked:
    if (src->release) src->release();
    return out->state;
}

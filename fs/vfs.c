/*
 * vfs.c — Virtual Filesystem Switch for BOOT OS
 *
 * Routes all filesystem calls to FAT12 (if disk detected)
 * or RAM filesystem (fallback). Transparent to all callers.
 *
 * Boot sequence:
 *   1. ata_init()    → detect disk
 *   2. fat12_init()  → format/mount if disk present
 *   3. vfs_init()    → sets routing
 *
 * All shell/desktop code calls vfs_* functions only.
 */

#include "../include/types.h"
#include "../include/string.h"
#include "../include/fat16.h"
#include "../include/blkdev.h"   /* v0.9.6: vol= */
#include "../include/klog.h"
#include "../include/usbvol.h"   /* v0.9.7.3: /USB */
#include "../include/cdvol.h"    /* v0.9.17: /CD, read only */

extern int  ramfs_read_at(const char *name, uint32_t off, char *buf, uint32_t len), ramfs_size(const char *name);

/* FAT12 API */
extern int  fat12_init(void);
extern int  fat12_detected(void);
extern int  fat12_write(const char*, const char*, uint32_t);
extern int  fat12_read(const char*, char*, uint32_t);
extern int  fat12_delete(const char*);
extern void fat12_list(void(*)(const char*,int,uint32_t));
extern int  fat12_exists(const char*);
extern int  fat12_rename(const char*, const char*);

/* FAT16 API (VirtIO-backed, v0.5.9.12) */
extern int  fat16_init(void);
extern int  fat16_detected(void);
extern int  fat16_write(const char*, const char*, uint32_t);
extern int  fat16_read(const char*, char*, uint32_t);
extern int  fat16_delete(const char*);
/* include/fat16.h declares this correctly now (v0.8.6.1); the local
   extern that used to be here was a workaround for a header that said
   something else, and a workaround nobody could see. */
extern int  fat16_exists(const char*);
extern int  fat16_rename(const char*, const char*);
extern int  fat16_mkdir(const char*);
/* v0.7.12: path-aware variants — see the routing note above vfs_write() */
extern int  fat16_write_path (const char*, const char*, uint32_t);
extern int  fat16_read_path  (const char*, char*, uint32_t);
extern int  fat16_exists_path(const char*);
extern int  fat16_delete_path(const char*);

/* FAT32 API (Phase A).  Every entry point is path-aware, so there is no
   flat/_path pair here — that pair is what let vfs_write() hand
   "boot/grub.cfg" to name_to_83() and create a root-directory file with a
   slash in its name. */
extern int  fat32_init(void);
extern uint32_t fat32_file_size(const char *path);
extern int  fat32_read_at(const char *path, uint32_t off, char *buf, uint32_t len);
extern int  fat32_detected(void);
extern int  fat32_sys_write_file(const char*, const char*, uint32_t);
extern int  fat32_sys_read_file(const char*, char*, uint32_t);
extern int  fat32_delete(const char*);
extern void fat32_list(void(*)(const char*,int,uint32_t));
extern void fat32_list_dir(const char*, void(*)(const char*,int,uint32_t));
extern int  fat32_exists(const char*);
extern int  fat32_is_dir(const char*);
extern int  fat32_mkdir(const char*);
extern int  fat32_rename(const char*, const char*);
extern int  fat32_rmdir(const char*);
extern int  fat32_exists(const char*);
extern int  fat32_sys_begin(void);
extern void fat32_sys_end(void);

/* ── v0.9.3: EVERY FAT32 ROUTE REACHES THE SYSTEM VOLUME ─────────────
   fs/fat32.c holds one volume at a time, and the ESP update source, the
   `fat32` command, the installer and the uninstaller all borrow it. Until
   this release a vfs_read() made while one of them held it read THEIR
   volume -- a settings file looked up on somebody's stick. The system
   volume is parked rather than dropped now, and each route below takes its
   turn in the slot for exactly one call. With nothing borrowed, begin and
   end do nothing at all.

   A route refuses (-1) if there is no system volume to take a turn with,
   which is the same answer fs_borrowed() gives FAT16. */
/* ── v0.9.4.1: PARENTS ARE MADE, AS ON FAT16 ───────────────────────
   fat16_write_path() creates missing intermediate directories -- "the
   shell hands us HOME/<user>/<file> for a home directory that may not
   exist yet". fat32_write() does not, and nothing else creates HOME/<user>
   on disk (kernel/main.c's setup_user_home() writes to the RAM disk). So
   on every FAT32 install -- every install over 2047 MB since 0.9.3 --
   `write notes.txt ...`, `mkdir projects` and the editor's save all
   failed, because HOME/kyan did not exist. Found taking the 1.0 promo
   screenshots: `ls` in a home directory where three files had just been
   written showed nothing. Called with the system volume's turn held. */
static void f32_make_parents(const char *path)
{
    char buf[256];
    int i;
    for (i = 0; path[i] && i < (int)sizeof buf - 1; i++) {
        buf[i] = path[i];
        if (path[i] == '/' && i > 0) {
            buf[i] = 0;
            if (!fat32_exists(buf)) fat32_mkdir(buf);
            buf[i] = '/';
        }
    }
}

#define F32_SYS(call) do {                     \
        int r_;                                \
        if (!fat32_sys_begin()) return -1;     \
        r_ = (call);                           \
        fat32_sys_end();                       \
        return r_;                             \
    } while (0)
/* The same, for the two yes/no questions: "no system volume" is "no", not
   -1, which every caller of vfs_exists() would read as "yes". */
#define F32_SYS_Q(call) do {                   \
        int r_;                                \
        if (!fat32_sys_begin()) return 0;      \
        r_ = (call);                           \
        fat32_sys_end();                       \
        return r_;                             \
    } while (0)

/* Does this name carry a directory component? */
static int has_dir(const char *n){
    if(!n) return 0;
    if(*n=='/') n++;              /* a leading slash alone is still flat */
    for(; *n; n++) if(*n=='/') return 1;
    return 0;
}

/* RAM filesystem API */
extern void ramfs_init(void);
extern int  ramfs_write(const char*, const char*, uint32_t);
extern int  ramfs_read(const char*, char*, uint32_t);
extern int  ramfs_delete(const char*);
extern void ramfs_list(void(*)(const char*,int,uint32_t));
extern int  ramfs_exists(const char*);
extern int  ramfs_rename(const char*, const char*);
extern int  ramfs_mkdir(const char*);

static int using_fat16 = 0;

/* ── while `fat16` is looking at somebody else's volume ──────────────
 * v0.8.6.1. fat16_borrow() points fs/fat16.c at a volume on another
 * disk -- a USB stick -- and fat16_return() puts the system's own back.
 * `using_fat16` is a flag cached by vfs_init(), not re-evaluated per
 * read, so for the length of a borrow every route below would reach the
 * STICK while its caller believed it was reading the system volume.
 *
 * Nothing can get there today: the shell is single-threaded, and
 * listing or reading a borrowed volume does no VFS I/O of its own. But
 * "unreachable by construction" is what the three bus-dispatch switches
 * v0.8.6 deleted were also true by, and reading the wrong disk is not a
 * failure that announces itself.
 *
 * So the routes refuse while a borrow is held. Refusing is honest; the
 * alternative is a read that succeeds against the wrong device. */
static int fs_borrowed(void){ return fat16_borrowed(); }
static int using_fat12 = 0;
static int using_fat32 = 0;

void vfs_init(void) {
    /* Live media mounts nothing at all.
       Not "mounts read-only" -- mounts NOTHING: using_fat16, using_fat12 and
       using_fat32 all stay zero, so every vfs_write/_delete/_rename in the
       system routes to the RAM filesystem and no code path anywhere can
       reach a real partition.  That is the point: a machine booted from the
       ISO is not allowed to touch whatever else is installed on it, and
       relying on "the kernel has no NVMe driver yet" is relying on an
       accident.

       ADDING FAT32 MAKES THIS MORE IMPORTANT, NOT LESS.  Section 13b of the
       handoff names the exact danger: an EFI System Partition is FAT, sits
       first on the disk, and is what a careless probe lands on.  Until this
       release HavenDOS could not read one even if it tried.  It can now, so
       the only thing keeping a live boot off a UEFI machine's ESP is this
       early return -- which is why fat32_init() is below it and not above,
       and why no caller anywhere else in the tree calls fat32_init(). */
    extern int boot_is_live(void);
    if (boot_is_live()) {
        using_fat16 = 0;
        using_fat12 = 0;
        using_fat32 = 0;
        return;
    }

    /* fat16_init() now probes VirtIO then ATA internally.
       On QEMU/UTM SE: VirtIO path taken.
       On real PC with HavenDOS installed on SATA: ATA path taken.
       fat16_detected() returns 1 in both cases if a valid partition
       was found, so the boot decision in main.c works identically
       on both platforms — no VirtIO assumption anywhere.            */
    fat16_init();
    {
        /* v0.9.6: the boot line named a volume (`vol=`) and neither driver
           found it. Mounting nothing would send this machine to the
           installer; mounting "the first HavenDOS partition" is what every
           release before did. That, loudly, is the safer of the two. */
        uint32_t want;
        if (!fat16_detected() && blk_sysvol_serial(&want)) {
            int own = blk_boot_dev();
            fat32_init();
            /* v0.9.21.8: installed on another disk than the first one */
            if (fat32_detected() && blk_boot_dev() != own)
                klog(KLOG_INFO, "vfs: the system is on disk %d, not on disk %d", blk_boot_dev(), own);
            if (!fat32_detected()) {
                klog(KLOG_WARN, "vfs: the boot line names volume %4x-%4x and "
                     "no HavenDOS partition has it -- using the first one",
                     (uint32_t)(want >> 16), (uint32_t)(want & 0xFFFF));
                blk_clear_sysvol_serial();
                fat16_init();
            }
        }
    }
    if (fat16_detected()) {
        using_fat16 = 1;
        using_fat12 = 0;
        using_fat32 = 0;
        return;
    }
    /* FAT32 comes AFTER FAT16 and that order is deliberate.  An installed
       HavenDOS keeps .accounts, DESKTOP.CFG, the theme and the shell history
       on its own FAT16 partition; a machine that has both that and a FAT32
       partition must mount the FAT16 one or every setting the user has ever
       saved disappears.  Putting FAT32 second also means this release cannot
       change the behaviour of any disk that works today: on every one of
       them fat16_detected() is true and we have already returned. */
    fat32_init();
    if (fat32_detected()) {
        using_fat16 = 0;
        using_fat12 = 0;
        using_fat32 = 1;
        return;
    }
    /* Fallback: FAT12 on ATA (legacy path, kept for compatibility) */
    fat12_init();
    if (fat12_detected()) {
        using_fat16 = 0;
        using_fat12 = 1;
        using_fat32 = 0;
        return;
    }
    using_fat16 = 0;
    using_fat12 = 0;
    using_fat32 = 0;
}

int vfs_using_disk(void) { return using_fat16 || using_fat12 || using_fat32; }
int vfs_using_fat16(void) { return using_fat16; }
int vfs_using_fat32(void) { return using_fat32; }

/* Re-mount the FAT32 volume this VFS is using.
 *
 * fs/fat32.c holds ONE mounted volume, so anything that mounts another one
 * — `fat32 ls` inspecting somebody's ESP, say — displaces it, and every
 * later vfs_read() would be talking to a volume that is no longer there.
 * Whoever borrows the driver calls this when they are done.
 *
 * It does nothing unless the VFS was already routing to FAT32, so it cannot
 * mount a disk on a system that had deliberately mounted nothing: a live
 * boot leaves using_fat32 at zero and this stays a no-op, which keeps the
 * guarantee in vfs_init() true for this path too. */
void vfs_refresh_fat32(void) {
    if (!using_fat32) return;
    fat32_init();
    using_fat32 = fat32_detected() ? 1 : 0;
}

/* v0.7.12 FIX — the VFS never routed to the path-aware FAT16 entry points.
 * fat16_write_path/read_path/exists_path/delete_path have existed since
 * v0.5.9, but every vfs_* call went to the flat root-directory version, which
 * hands the whole string to name_to_83().  "boot/grub.cfg" therefore became
 * the 8.3 name "BOOT/GRU" in the ROOT directory — a file that is not the one
 * anybody meant, with a slash in its name, which no other FAT implementation
 * will ever find.  Anything that produced a path rather than a bare filename
 * hit this: `cd boot` followed by any write, wget/curl with a subdirectory
 * target, bpkg installing into /apps.  It looked like a write that "worked"
 * and a read that came back empty. */
/* ── v0.9.7.3: /USB, AND A MOVE BETWEEN TWO VOLUMES ─────────────────
   Every route below starts by asking whether the path is under /USB, and
   if it is, the stick answers (fs/usbvol.c). A rename from one volume to
   the other cannot be a directory-entry move, so it is a copy and a
   delete, for files; folders between volumes are refused. */
extern void *kmalloc(size_t);
extern void  kfree(void *);
int vfs_is_dir(const char *name);
int vfs_read(const char *name, char *buf, uint32_t bufsz);
int vfs_write(const char *name, const char *data, uint32_t size);
int vfs_delete(const char *name);
int vfs_exists(const char *name);
void vfs_list_dir_sys(const char *dir, void (*cb)(const char*, int, uint32_t));
static int x_copy_delete(const char *from, const char *to){
    uint32_t cap = 65536;
    char *b = 0; int n = -1;
    if (vfs_is_dir(from)) return -1;
    for (;;) {
        b = (char *)kmalloc(cap);
        if (!b) return -1;
        n = vfs_read(from, b, cap);
        if (n < 0 || (uint32_t)n < cap || cap >= 16u * 1024u * 1024u) break;
        kfree(b); cap *= 2;
    }
    if (n < 0 || (uint32_t)n >= cap) { kfree(b); return -1; }
    int there = vfs_exists(to);                          /* v0.9.21.6: a write that is refused leaves it alone */
    if (vfs_write(to, b, (uint32_t)n) != n) { kfree(b); if (!there) vfs_delete(to); return -1; }
    kfree(b);
    return vfs_delete(from) == 0 || !vfs_exists(from) ? 0 : -1;
}

/* v0.9.21.6: HavenDefender (shell/defender.c) sees what is written before it
   is on the disk, and what a program deletes. Weak: the tests build this file
   without it. */
extern int hdef_pre_write(const char *path, const char *data, uint32_t n) __attribute__((weak));
extern int hdef_pre_delete(const char *path) __attribute__((weak));

int vfs_write(const char *name, const char *data, uint32_t size) {
    if (hdef_pre_write && hdef_pre_write(name, data, size)) return -1;
    { const char *c_; if (cdv_path(name, &c_) && cdv_present()) return -1; }
    { const char *r; if (usbv_path(name, &r)) return usbv_write(r, data, size); }
    /* v0.9.4.1: the byte count on success, -1 on failure -- fs/fat16.c's
       convention, which every caller of vfs_write() is written against.
       fat32_write() returns 1 or 0, and this route passed that through:
       on a FAT32 system a FAILED write returned 0, which the editor and
       bpkg test as `>= 0` and so reported as saved, and `selftest` failed
       "write returns byte count". Found by the 1.0 promo screenshots. */
    if (using_fat32) {
        int ok_;
        if (!fat32_sys_begin()) return -1;
        f32_make_parents(name);
        fat32_sys_end();
        ok_ = fat32_sys_write_file(name, data, size);     /* v0.9.20.2: in pieces, in a background job */
        return ok_ ? (int)size : -1;
    }
    if (using_fat16 && fs_borrowed()) return -1;
    if (using_fat16) return has_dir(name) ? fat16_write_path(name, data, size)
                                          : fat16_write(name, data, size);
    if (using_fat12) return fat12_write(name, data, size);
    return ramfs_write(name, data, size);
}

int vfs_read(const char *name, char *buf, uint32_t bufsz) {
    { const char *c_; if (cdv_path(name, &c_) && cdv_present()) return cdv_read(c_, buf, bufsz); }
    { const char *r; if (usbv_path(name, &r)) return usbv_read(r, buf, bufsz); }
    if (using_fat32) return fat32_sys_read_file(name, buf, bufsz);
    if (using_fat16 && fs_borrowed()) return -1;
    if (using_fat16) return has_dir(name) ? fat16_read_path(name, buf, bufsz)
                                          : fat16_read(name, buf, bufsz);
    if (using_fat12) return fat12_read(name, buf, bufsz);
    return ramfs_read(name, buf, bufsz);
}

/* v0.9.21: how long a file is (-1: there is none), and a piece of it --
   for a film, which does not fit in memory. The old FAT12 and FAT16
   systems read a file whole or not at all: there the piece is cut out of
   the whole, which is right but slow. */
static const char *g_sz_name; static int g_sz;
static void size_cb(const char *n, int dir, uint32_t size) {
    const char *a = n, *b = g_sz_name;
    while (*a && (*a | 32) == (*b | 32)) { a++; b++; }
    if (!*a && !*b && !dir) g_sz = (int)size;
}
int vfs_file_size(const char *name) {
    { const char *c_; if (cdv_path(name, &c_) && cdv_present()) return cdv_size(c_); }
    { const char *r; if (usbv_path(name, &r)) return usbv_size(r); }
    if (using_fat32) { F32_SYS(fat32_exists(name) && !fat32_is_dir(name) ? (int)fat32_file_size(name) : -1); }
    if (!using_fat16 && !using_fat12) return ramfs_size(name);
    char dir[128]; int cut = -1;
    for (int i = 0; name[i] && i < 127; i++) if (name[i] == '/') cut = i;
    memcpy(dir, name, (size_t)(cut < 0 ? 0 : cut)); dir[cut < 0 ? 0 : cut] = 0;
    g_sz_name = name + cut + 1; g_sz = -1;
    vfs_list_dir_sys(dir, size_cb);
    return g_sz;
}
int vfs_read_at(const char *name, uint32_t off, char *buf, uint32_t len) {
    { const char *c_; if (cdv_path(name, &c_) && cdv_present()) return cdv_read_at(c_, off, buf, len); }
    { const char *r; if (usbv_path(name, &r)) return usbv_read_at(r, off, buf, len); }
    if (using_fat32) { F32_SYS(fat32_read_at(name, off, buf, len)); }
    if (!using_fat16 && !using_fat12) return ramfs_read_at(name, off, buf, len);
    extern void *kmalloc(size_t); extern void kfree(void *);
    int n = vfs_file_size(name);
    if (n < 0 || off >= (uint32_t)n) return n < 0 ? -1 : 0;
    char *t = (char *)kmalloc((size_t)n);
    if (!t) return -1;
    int got = vfs_read(name, t, (uint32_t)n);
    if (got > (int)off) { if (len > (uint32_t)got - off) len = (uint32_t)got - off; memcpy(buf, t + off, len); } else len = 0;
    kfree(t);
    return got < 0 ? -1 : (int)len;
}

int vfs_delete(const char *name) {
    if (hdef_pre_delete && hdef_pre_delete(name)) return -1;
    { const char *c_; if (cdv_path(name, &c_) && cdv_present()) return -1; }
    { const char *r; if (usbv_path(name, &r)) return usbv_delete(r); }
    /* v0.9.7.3: 0 or -1, as on FAT16 -- fat32_delete() says 1 or 0, and
       Files read a failed delete (0) as success */
    if (using_fat32) { F32_SYS((fat32_is_dir(name) ? fat32_rmdir(name) : fat32_delete(name)) == 1 ? 0 : -1); }
    if (using_fat16 && fs_borrowed()) return -1;
    /* v0.9.7.3: any depth, empty files and empty folders too */
    if (using_fat16) return fat16_remove_path(name);
    if (using_fat12) return fat12_delete(name);
    return ramfs_delete(name);
}

void vfs_list(void (*cb)(const char*, int, uint32_t)) {
    if (using_fat32)      { if (fat32_sys_begin()) { fat32_list(cb); fat32_sys_end(); } }
    else if (using_fat16 && fs_borrowed()) { /* see fs_borrowed() */ }
    else if (using_fat16) fat16_list(cb);
    else if (using_fat12) fat12_list(cb);
    else                  ramfs_list(cb);
}

int vfs_exists(const char *name) {
    { const char *c_; if (cdv_path(name, &c_) && cdv_present()) return cdv_exists(c_); }
    { const char *r; if (usbv_path(name, &r)) return usbv_exists(r); }
    if (using_fat32) { F32_SYS_Q(fat32_exists(name)); }
    if (using_fat16 && fs_borrowed()) return 0;
    if (using_fat16) return has_dir(name) ? fat16_exists_path(name)
                                          : fat16_exists(name);
    if (using_fat12) return fat12_exists(name);
    return ramfs_exists(name);
}

int vfs_rename(const char *old, const char *newname) {
    { const char *c_; if ((cdv_path(old, &c_) || cdv_path(newname, &c_)) && cdv_present()) return -1; }
    {
        const char *r1, *r2;
        int u1 = usbv_path(old, &r1), u2 = usbv_path(newname, &r2);
        if (u1 && u2) return usbv_rename(r1, r2);
        if (u1 || u2) return x_copy_delete(old, newname);
    }
    /* v0.9.3: FAT32 renames now -- fat32_rename() moves the directory
       entry. Until this it returned 0 here, which was harmless while FAT32
       was only ever somebody else's volume and is a lost file the day it is
       the system's own. */
    if (using_fat32) { F32_SYS(fat32_rename(old, newname) == 1 ? 0 : -1); }   /* v0.9.7.3: 0 or -1 */
    if (using_fat16 && fs_borrowed()) return -1;
    if (using_fat16) return fat16_rename_path(old, newname);   /* v0.9.7.3: any depth, and moves */
    if (using_fat12) return fat12_rename(old, newname);
    return ramfs_rename(old, newname);
}

int vfs_mkdir(const char *name) {
    { const char *c_; if (cdv_path(name, &c_) && cdv_present()) return -1; }
    { const char *r; if (usbv_path(name, &r)) return usbv_mkdir(r); }
    if (using_fat32) {
        int r_;
        if (!fat32_sys_begin()) return -1;
        f32_make_parents(name);
        r_ = fat32_mkdir(name) == 1 ? 0 : -1;               /* v0.9.7.3: 0 or -1 */
        fat32_sys_end();
        return r_;
    }
    if (using_fat16 && fs_borrowed()) return -1;
    if (using_fat16) return fat16_mkdir_path(name);            /* v0.9.7.3: any depth */
    if (using_fat12) return 0; /* FAT12 mkdir not implemented */
    return ramfs_mkdir(name);
}

/* v0.5.2 permission extensions */
extern int         ramfs_chmod(const char*, int);
extern int         ramfs_chown(const char*, const char*);
extern const char *ramfs_get_owner(const char*);
extern int         ramfs_get_admin_only(const char*);

int vfs_chmod(const char *name, int admin_only) {
    /* FAT12 permissions not implemented yet */
    return ramfs_chmod(name, admin_only);
}
int vfs_chown(const char *name, const char *owner) {
    return ramfs_chown(name, owner);
}

/* Directory helpers */
extern int  ramfs_is_dir(const char*);
extern void ramfs_list_dir(const char*, void(*)(const char*,int,uint32_t));

int vfs_is_dir(const char *name) {
    { const char *c_; if (cdv_path(name, &c_) && cdv_present()) return cdv_is_dir(c_); }
    { const char *r; if (usbv_path(name, &r)) return usbv_is_dir(r); }
    if (using_fat32) { F32_SYS_Q(fat32_is_dir(name)); }
    if (using_fat16 && !fs_borrowed()) return fat16_is_dir_path(name);  /* v0.9.7.3 */
    return ramfs_is_dir(name);
}

static int is_root(const char *d){ while (d && *d == '/') d++; return !d || !*d; }
static int g_root_has_usb;
static void (*g_root_cb)(const char*, int, uint32_t);
static void root_cb(const char *n, int d, uint32_t sz){
    if ((n[0]=='U'||n[0]=='u') && (n[1]=='S'||n[1]=='s') && (n[2]=='B'||n[2]=='b') && !n[3]) g_root_has_usb = 1;
    g_root_cb(n, d, sz);
}

void vfs_list_dir(const char *dir, void (*cb)(const char*, int, uint32_t)) {
    { const char *c_; if (cdv_path(dir, &c_) && cdv_present()) { cdv_list_dir(c_, cb); return; } }
    { const char *r; if (usbv_path(dir, &r)) { usbv_list_dir(r, cb); return; } }
    /* the root gets a USB folder while a stick is in, unless a real one
       of that name is already there (it would be unreachable anyway) */
    if (is_root(dir)) {
        g_root_has_usb = 0; g_root_cb = cb;
        vfs_list_dir_sys(dir, root_cb);
        /* bus-label-ok: the folder's NAME is /USB, a path, not a label
           put on a disk -- the same word `cd /USB` is typed with */
        if (!g_root_has_usb && usbv_present()) cb("USB", 1, 0);
        /* v0.9.17: and a CD folder while a disc is in a drive */
        if (cdv_present()) cb("CD", 1, 0);
        return;
    }
    vfs_list_dir_sys(dir, cb);
}

void vfs_list_dir_sys(const char *dir, void (*cb)(const char*, int, uint32_t)) {
    /* Route through same priority as vfs_list so File Manager
       sees the same files as Notepad writes to.
       FAT32 is the only one of the three that can actually list a
       subdirectory; FAT16 and FAT12 ignore `dir` and list their root, which
       is the behaviour this release leaves exactly as it found it. */
    if (using_fat32)      { if (fat32_sys_begin()) { fat32_list_dir(dir, cb); fat32_sys_end(); } }
    else if (using_fat16 && fs_borrowed()) { /* see fs_borrowed() */ }
    else if (using_fat16) fat16_list_path(dir, cb);   /* v0.9.7.3: the folder asked for */
    else if (using_fat12) fat12_list(cb);
    else                  ramfs_list_dir(dir, cb);
}

/* Called by login.c after successful login */
void vfs_set_user(const char *name, int is_admin) {
    extern void ramfs_set_user(const char*, int);
    ramfs_set_user(name, is_admin);
}

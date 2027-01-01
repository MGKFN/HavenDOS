/* shell/sysreset.c -- putting HavenDOS back to how it was: only the
   settings, or everything but your files, or everything.

   WHEN  At the next start, before any setting is read. With the desktop
   running, twenty places hold their settings in memory and would write
   them back, and open apps have files open.

   POWER CUT  /boot/reset.inf says what to do. It is removed last, so a
   reset that was cut off goes on at the next start. One that was asked for
   but never begun is forgotten after a day: somebody who chose another
   entry in the boot menu went on using the PC.

   WHAT IS NEVER TOUCHED  /BOOT and /EFI (HavenDOS itself, the version kept
   beside it, 32 or 64-bit, which updates), /FIRMWARE with its records in
   APPS (without it Wi-Fi could not come back to fetch it), HAVENDOS.TXT,
   and anything on another disk: names go to the system volume only, and
   USB and CD are left out by name because those paths mean a stick.

   Deleting is not erasing: until something else is written there, a
   recovery program can find parts of the files. Settings says so. */
#include "types.h"
#include "string.h"
#include "klog.h"
#include "rtc.h"
#include "bgjob.h"
#include "sysreset.h"

extern void *kmalloc(uint32_t n);
extern void  kfree(void *p);
extern int   vfs_read(const char *name, char *buf, uint32_t cap);
extern int   vfs_write(const char *name, const char *data, uint32_t n);
extern int   vfs_delete(const char *name);
extern int   vfs_exists(const char *name);
extern int   vfs_is_dir(const char *name);
extern int   vfs_using_disk(void);
extern void  vfs_list_dir_sys(const char *dir, void (*cb)(const char *, int, uint32_t));
extern int   current_user_admin(void);
extern int   boot_is_live(void);

#define RESET_FILE "/boot/reset.inf"
#define PATHMAX    400
#define DEEP       24

/* the look, the desktop, sound, power, the Terminal */
static const char *const f_settings[] = {
    ".havendos_config", ".theme", ".font", ".power", ".desktop", "CLASSIC.CFG",
    "DESKTOP.CFG", "FAVORITE.CFG", "TASKBAR.CFG", "DSKCLASS.CFG", "FAVCLASS.CFG", "DESK0913.CFG", "DESKFILE.CFG",
    "ETC/ALIASES.TXT", 0 };
/* what this PC remembers of networks, devices, services and use */
static const char *const f_memory[] = {
    ".wifinets", ".wifichan", ".btdevs", ".pairrec", "DISCORD.CFG", "DISCORD.TXT", "APPS/SOURCE", "hosts.txt",
    ".shell_history", ".calc_history", 0 };

static int  g_gone, g_left;
static char g_note[120];

static int same_ci(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        char x = *a >= 'a' && *a <= 'z' ? (char)(*a - 32) : *a, y = *b >= 'a' && *b <= 'z' ? (char)(*b - 32) : *b;
        if (x != y) return 0;
    }
    return *a == *b;
}

static void del(const char *p)
{
    if (vfs_delete(p) == 0 || !vfs_exists(p)) g_gone++;
    else { g_left++; klog(KLOG_WARN, "reset: %s could not be removed", p); }
}
static void del_list(const char *const *l) { for (; *l; l++) if (vfs_exists(*l)) del(*l); }

/* ── a folder's names, a lot at a time ───────────────────────────── */
#define LIST_CAP 8192
static char *g_l; static int g_ln;
static void list_cb(const char *name, int dir, uint32_t size)
{
    (void)size;
    int n = (int)strlen(name);
    if (!n || !strcmp(name, ".") || !strcmp(name, "..") || g_ln + n + 3 > LIST_CAP) return;
    g_l[g_ln++] = dir ? 'd' : 'f';
    memcpy(g_l + g_ln, name, (size_t)n + 1); g_ln += n + 1;
    g_l[g_ln] = 0;
}
static int list(const char *dir, char *buf)
{
    g_l = buf; g_ln = 0; buf[0] = 0;
    vfs_list_dir_sys(dir, list_cb);
    return g_ln;
}

typedef int (*keep_fn)(const char *path, const char *name);
/* everything in `path` (a buffer of PATHMAX), not the folder itself.
   Listed again until a round removes nothing: a list can be cut short. */
static void empty_dir(char *path, int depth, keep_fn keep)
{
    char *buf = (char *)kmalloc(LIST_CAP);
    int at = (int)strlen(path);
    if (!buf || depth > DEEP) { if (buf) kfree(buf); g_left++; return; }
    for (;;) {
        int left = g_left, gone = g_gone;
        if (!list(path, buf)) break;
        for (char *p = buf; *p; p += strlen(p) + 1) {
            const char *name = p + 1;
            if (keep && keep(path, name)) continue;
            if (at + (int)strlen(name) + 2 > PATHMAX) { g_left++; continue; }
            if (at) { path[at] = '/'; strcpy(path + at + 1, name); } else strcpy(path, name);
            if (*p == 'd') empty_dir(path, depth + 1, 0);
            del(path);
            path[at] = 0;
        }
        if (g_gone == gone) break;                /* nothing went: done, or it will not go */
        g_left = left;                            /* what stayed is tried and counted again */
    }
    kfree(buf);
}

/* ── the apps ────────────────────────────────────────────────────── */
static int is_firmware(const char *app)
{
    char p[PATHMAX], b[1024];
    if (strlen(app) > PATHMAX - 20) return 0;
    strcpy(p, app); strcat(p, "/APP.INF");
    int n = vfs_read(p, b, sizeof b - 1);
    if (n <= 0) return 0;
    b[n] = 0;
    return strstr(b, "kind=firmware") != 0;
}
static int keep_data(const char *path, const char *name) { (void)path; return same_ci(name, "DATA"); }
/* SERIAL: the newest catalogue seen, so an old one cannot be passed off as new */
static void apps(int with_data)
{
    static char buf[LIST_CAP], p[PATHMAX];
    if (!vfs_is_dir("APPS") || !list("APPS", buf)) return;
    for (char *q = buf; *q; q += strlen(q) + 1) {
        const char *name = q + 1;
        if (strlen(name) > PATHMAX - 40) continue;
        strcpy(p, "APPS/"); strcat(p, name);
        /* BUNDLED: without it the browser comes back, as on a new HavenDOS (shell/applib.c) */
        if (*q != 'd') { if (same_ci(name, "BUNDLED") || (with_data && !same_ci(name, "SERIAL"))) del(p); continue; }
        if (is_firmware(p)) continue;
        int n = (int)strlen(p);
        empty_dir(p, 1, with_data ? 0 : keep_data);
        strcat(p, "/DATA");
        int data = vfs_is_dir(p);
        p[n] = 0;
        if (!data) del(p);
    }
}

static int keep_root(const char *path, const char *name)
{
    /* bus-label-ok: USB and CD are the names of folders here, not of a disk */
    static const char *const k[] = { "BOOT", "EFI", "FIRMWARE", "APPS", "HAVENDOS.TXT", "USB", "CD", 0 };
    (void)path;
    for (int i = 0; k[i]; i++) if (same_ci(name, k[i])) return 1;
    return 0;
}

/* ── the note on the disk ────────────────────────────────────────── */
static uint32_t minutes_now(void)
{
    static const uint16_t cum[12] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    uint8_t h = 0, m = 0, s = 0, d = 1, mo = 1; uint16_t y = 2026;
    rtc_get_time(&h, &m, &s); rtc_get_date(&d, &mo, &y);
    if (y < 2020 || mo < 1 || mo > 12 || d < 1) return 0;
    uint32_t yy = (uint32_t)y - 2020u, days = yy * 365u + (yy + 3u) / 4u + cum[mo - 1] + d - 1u;
    if (mo > 2 && y % 4 == 0) days++;
    return days * 1440u + h * 60u + m;
}
static int put(int kind, uint32_t asked)           /* asked 0: begun */
{
    char b[64], r[64];
    klog_snprintf(b, sizeof b, "HavenDOS reset kind=%d asked=%u\n", kind, asked);
    int n = (int)strlen(b);
    if (vfs_write(RESET_FILE, b, (uint32_t)n) != n) return 0;
    int g = vfs_read(RESET_FILE, r, sizeof r - 1);
    return g == n && !memcmp(b, r, (size_t)n);
}
static int get(uint32_t *asked)
{
    static const char head[] = "HavenDOS reset kind=";
    char b[64];
    if (!vfs_exists(RESET_FILE)) return 0;
    int n = vfs_read(RESET_FILE, b, sizeof b - 1), h = (int)sizeof head - 1;
    if (n < h + 9) return -1;
    b[n] = 0;
    if (memcmp(b, head, (size_t)h) || b[h] < '1' || b[h] > '3' || memcmp(b + h + 1, " asked=", 7) || b[n - 1] != '\n') return -1;
    uint32_t v = 0;
    for (const char *p = b + h + 8; *p >= '0' && *p <= '9'; p++) v = v * 10u + (uint32_t)(*p - '0');
    *asked = v;
    return b[h] - '0';
}

const char *sysreset_refuse(void)
{
    if (boot_is_live() || !vfs_using_disk()) return "HavenDOS runs from the USB stick or CD now: there is nothing to reset.";
    if (!current_user_admin()) return "Only an administrator can reset HavenDOS.";
    if (bg_any()) return "Something is still being downloaded or installed. Try again when that is done.";
    return 0;
}

const char *sysreset_request(int kind)
{
    const char *no = kind < RESET_SETTINGS || kind > RESET_ALL ? "There is no such reset." : sysreset_refuse();
    if (no) return no;
    uint32_t t = minutes_now();
    if (!put(kind, t ? t : 1u)) { vfs_delete(RESET_FILE); return "That could not be written to the disk. Nothing was changed."; }
    klog(KLOG_INFO, "reset: asked for (%d), at the next start", kind);
    return 0;
}

void sysreset_boot(void)
{
    uint32_t asked = 0, now = minutes_now();
    if (boot_is_live() || !vfs_using_disk()) return;
    int kind = get(&asked);
    if (!kind) return;
    /* asked == 0: it had begun, so it goes on whatever the clock says */
    if (kind < 0 || (asked > 1u && (now < asked || now - asked > 1440u))) {
        klog(KLOG_WARN, "reset: the note in /boot is damaged or older than a day; nothing is reset");
        vfs_delete(RESET_FILE);
        return;
    }
    /* If "begun" cannot be written, neither could the end be: do not start */
    if (!put(kind, 0)) { klog(KLOG_WARN, "reset: the disk cannot be written; nothing is reset"); return; }
    static char path[PATHMAX];
    klog(KLOG_INFO, "Reset: putting the settings back");
    del_list(f_settings);
    if (kind >= RESET_KEEP) {
        klog(KLOG_INFO, "Reset: removing apps");
        del_list(f_memory);
        apps(kind == RESET_ALL);
    }
    if (kind == RESET_ALL) {
        klog(KLOG_INFO, "Reset: removing accounts and files");
        path[0] = 0;
        empty_dir(path, 0, keep_root);
    } else {
        /* setup has been done; everything else is what a new PC has */
        static const char done[] = "setup_done=1\n";
        vfs_write(".havendos_config", done, sizeof done - 1);
    }
    vfs_delete(RESET_FILE);
    if (vfs_exists(RESET_FILE)) vfs_write(RESET_FILE, "done\n", 5);       /* never twice */
    klog(g_left ? KLOG_WARN : KLOG_OK, "Reset: done, %d removed, %d could not be", g_gone, g_left);
    if (g_left) klog_snprintf(g_note, sizeof g_note, "HavenDOS was reset, but %d file(s) could not be removed. See the Event Log.", g_left);
    else if (kind == RESET_SETTINGS) strcpy(g_note, "The settings are back to the first day.");
    else if (kind == RESET_KEEP) strcpy(g_note, "Reset done. Your files and accounts are kept.");
}

const char *sysreset_notice(void)
{
    static char out[120];
    if (!g_note[0]) return 0;
    strcpy(out, g_note); g_note[0] = 0;
    return out;
}

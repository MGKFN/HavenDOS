/* tests/test_sysreset.c -- Settings > Reset (shell/sysreset.c) on a disk in
   memory: what goes, what stays, and a power cut after every single write. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdarg.h>
#include <setjmp.h>
#include <strings.h>

#define MAXN 600
static struct { char p[120]; int dir; char d[200]; int n; } N[MAXN];
static int nn, live, disk = 1, admin = 1, busy, nowrite, stuck, warns;
static long cut = -1; static jmp_buf off;            /* the power goes at the cut-th write */
static uint16_t Y = 2026; static uint8_t Mo = 12, D = 25, Hh = 17, Mi = 30;

static const char *nrm(const char *p){ static char b[8][130]; static int k; char *o = b[k = (k + 1) & 7]; while(*p == '/') p++; strcpy(o, p); return o; }
static int at(const char *p){ p = nrm(p); for(int i = 0; i < nn; i++) if(!strcasecmp(N[i].p, p)) return i; return -1; }
static void tick(void){ if(cut >= 0 && cut-- == 0) longjmp(off, 1); }
static void mk(const char *p, int dir, const char *d){ int i = at(p); if(i < 0) i = nn++; strcpy(N[i].p, nrm(p)); N[i].dir = dir; strcpy(N[i].d, d); N[i].n = (int)strlen(d); }
int vfs_read(const char *p, char *b, uint32_t cap){ int i = at(p); if(i < 0) return -1; int n = N[i].n < (int)cap ? N[i].n : (int)cap; memcpy(b, N[i].d, (size_t)n); return n; }
int vfs_write(const char *p, const char *d, uint32_t n){ if(nowrite) return -1; tick(); mk(p, 0, ""); int i = at(p); memcpy(N[i].d, d, n); N[i].d[n] = 0; N[i].n = (int)n; return (int)n; }
int vfs_exists(const char *p){ return at(p) >= 0; }
int vfs_is_dir(const char *p){ int i = at(p); return i >= 0 && N[i].dir; }
int vfs_using_disk(void){ return disk; }
int vfs_delete(const char *p)
{
    int i = at(p);
    if(i < 0 || nowrite) return -1;
    if(stuck && strstr(N[i].p, "STUCK")) return -1;
    if(N[i].dir) for(int k = 0; k < nn; k++) if(!strncasecmp(N[k].p, N[i].p, strlen(N[i].p)) && N[k].p[strlen(N[i].p)] == '/') return -1;   /* not empty */
    tick();
    N[i] = N[--nn];
    return 0;
}
void vfs_list_dir_sys(const char *dir, void (*cb)(const char *, int, uint32_t))
{
    dir = nrm(dir); size_t l = strlen(dir);
    if(l) cb(".", 1, 0), cb("..", 1, 0);
    for(int i = 0; i < nn; i++){
        const char *p = N[i].p;
        if(l){ if(strncasecmp(p, dir, l) || p[l] != '/') continue; p += l + 1; }
        if(!strchr(p, '/')) cb(p, N[i].dir, (uint32_t)N[i].n);
    }
}
int current_user_admin(void){ return admin; }
int boot_is_live(void){ return live; }
int bg_any(void){ return busy; }
void rtc_get_time(uint8_t *h, uint8_t *m, uint8_t *s){ *h = Hh; *m = Mi; *s = 0; }
void rtc_get_date(uint8_t *d, uint8_t *m, uint16_t *y){ *d = D; *m = Mo; *y = Y; }
void *kmalloc(uint32_t n){ return malloc(n); }
void kfree(void *p){ free(p); }
void klog(int l, const char *f, ...){ (void)f; if(l == 1) warns++; }
int klog_snprintf(char *b, int n, const char *f, ...){ va_list a; va_start(a, f); int r = vsnprintf(b, (size_t)n, f, a); va_end(a); return r; }
#include "../shell/sysreset.c"

static int fails, total;
static void ck(const char *w, int ok){ total++; if(!ok) fails++; printf("  %s %s\n", ok ? "ok   " : "FAIL ", w); }

static void fresh(void)
{
    static const char *const dirs[] = { "BOOT", "BOOT/GRUB", "EFI", "FIRMWARE", "HOME", "HOME/kyan", "HOME/kyan/SCHOOL", "HOME/kyan/SCHOOL/A", "TRASH", "ETC", "GAMES",
        "APPS", "APPS/doom", "APPS/doom/DATA", "APPS/doom/DATA/SAVES", "APPS/doom/RES", "APPS/paint", "APPS/mt7902", "USB", "USB/PHOTOS", "CD", 0 };
    static const char *const files[] = { "BOOT/HAVENDOS.ELF", "BOOT/HAVENDOS.BAK", "BOOT/ARCH.INF", "BOOT/GRUB/GRUB.CFG", "EFI/X.EFI", "FIRMWARE/WIFI.BIN", "HAVENDOS.TXT",
        ".accounts", ".passwd", ".passwd2", ".theme", ".font", ".power", ".desktop", ".havendos_config", "DESKTOP.CFG", "TASKBAR.CFG", "FAVORITE.CFG", "CLASSIC.CFG", "ETC/ALIASES.TXT",
        ".wifinets", ".wifichan", ".btdevs", ".shell_history", ".calc_history", ".reminders", "DISCORD.CFG", "loginlog.txt", "NOTES.TXT", "GAMES/HI.SCO",
        "HOME/kyan/essay.docx", "HOME/kyan/SCHOOL/A/deep.txt", "TRASH/old.txt", "APPS/SERIAL", "APPS/SOURCE", "APPS/BUNDLED", "APPS/doom/APP.ELF", "APPS/doom/RES/x", "APPS/doom/DATA/SAVES/1.sav",
        "APPS/paint/APP.ELF", "APPS/mt7902/FW.BIN", "USB/PHOTOS/me.jpg", "USB/.accounts", "CD/track1", 0 };
    nn = 0; cut = -1; nowrite = stuck = warns = live = busy = 0; disk = admin = 1; g_gone = g_left = 0; g_note[0] = 0;
    for(int i = 0; dirs[i]; i++) mk(dirs[i], 1, "");
    for(int i = 0; files[i]; i++) mk(files[i], 0, "x");
    mk("APPS/doom/APP.INF", 0, "id=doom\nkind=game\n"); mk("APPS/paint/APP.INF", 0, "id=paint\n"); mk("APPS/mt7902/APP.INF", 0, "id=mt7902\nkind=firmware\n");
    Y = 2026; Mo = 12; D = 25; Hh = 17; Mi = 30;
}
static int all(const char *const *l, int there){ int ok = 1; for(; *l; l++) if((at(*l) >= 0) != there){ printf("        %s is %s\n", *l, there ? "gone" : "still there"); ok = 0; } return ok; }
#define ALL(there, ...) all((const char *const[]){ __VA_ARGS__, 0 }, there)

/* what is right after each kind, whatever happened on the way */
static int sys_ok(void){ return ALL(1, "BOOT/HAVENDOS.ELF", "BOOT/HAVENDOS.BAK", "BOOT/ARCH.INF", "BOOT/GRUB/GRUB.CFG", "EFI/X.EFI", "FIRMWARE/WIFI.BIN", "HAVENDOS.TXT",
    "APPS/mt7902/FW.BIN", "APPS/mt7902/APP.INF", "APPS/SERIAL", "USB/PHOTOS/me.jpg", "USB/.accounts", "CD/track1") & ALL(0, "BOOT/RESET.INF", ".theme", ".power", "DESKTOP.CFG", "TASKBAR.CFG", "CLASSIC.CFG", "ETC/ALIASES.TXT"); }
static int cfg_new(void){ char b[64]; int n = vfs_read(".havendos_config", b, 63); return n == 13 && !memcmp(b, "setup_done=1\n", 13); }
static int right(int kind)
{
    if(!sys_ok()) return 0;
    if(kind == 1) return cfg_new() && ALL(1, ".accounts", ".passwd", ".wifinets", ".btdevs", "DISCORD.CFG", "APPS/doom/APP.ELF", "APPS/SOURCE", "APPS/BUNDLED", "HOME/kyan/essay.docx", "TRASH/old.txt", "NOTES.TXT", ".shell_history");
    if(kind == 2) return cfg_new() && ALL(1, ".accounts", ".passwd", ".passwd2", ".reminders", "HOME/kyan/essay.docx", "HOME/kyan/SCHOOL/A/deep.txt", "TRASH/old.txt", "NOTES.TXT", "GAMES/HI.SCO", "APPS/doom/DATA/SAVES/1.sav")
        && ALL(0, ".wifinets", ".btdevs", ".wifichan", "DISCORD.CFG", ".shell_history", "APPS/SOURCE", "APPS/BUNDLED", "APPS/doom/APP.ELF", "APPS/doom/APP.INF", "APPS/doom/RES", "APPS/paint");
    return ALL(0, ".havendos_config", ".accounts", ".passwd", ".passwd2", "HOME", "HOME/kyan", "TRASH", "ETC", "GAMES", "NOTES.TXT", ".reminders", "loginlog.txt", "APPS/doom", "APPS/paint", "APPS/SOURCE", "APPS/BUNDLED", ".wifinets");
}

int main(void)
{
    static const char *const kn[] = { "", "only the settings", "keep my files", "remove everything" };
    char w[120];
    fresh(); { int n = nn; sysreset_boot(); ck("nothing was asked: nothing happens", nn == n && !sysreset_notice()); }
    for(int k = 1; k <= 3; k++){
        fresh();
        int n = nn;
        ck("it can be asked for", !sysreset_request(k) && nn == n + 1);
        sysreset_boot();
        snprintf(w, sizeof w, "%s: what should go is gone, the rest is there", kn[k]); ck(w, right(k) && !warns);
        const char *t = sysreset_notice(); ck(k == 3 ? "...first-time setup says enough" : "...and the desktop says so, once", (k == 3) == !t && !sysreset_notice());
        n = nn; sysreset_boot(); ck("...and it happens once", nn == n);

        /* the power goes after every write there is, once or twice */
        int runs = 0, bad = 0, done = 0;
        for(long c = 0; !done && c < 400; c++) for(int again = 0; again < 2; again++){
            fresh(); if(sysreset_request(k)) bad++;
            cut = c;
            int went = 0;
            if(!setjmp(off)) sysreset_boot(); else went = 1;
            if(!went){ done = 1; break; }
            if(again){ cut = c / 2; if(!setjmp(off)) sysreset_boot(); }
            D = 28; cut = -1;                                    /* three days later it still goes on */
            if(c > 0 || again) { sysreset_boot(); if(at("BOOT/RESET.INF") >= 0) bad++; if(c > 0 && !right(k)) bad++; }
            runs++;
        }
        snprintf(w, sizeof w, "%s: right after a power cut at any of %d moments", kn[k], runs / 2); ck(w, done && runs > 20 && !bad);
    }
    printf("\n");
    fresh(); sysreset_request(3); { int n = nn; D = 27; sysreset_boot(); ck("asked for two days ago and never begun: forgotten", nn == n - 1 && ALL(1, "HOME/kyan/essay.docx", ".theme")); }
    fresh(); Mo = 12; D = 31; Hh = 23; sysreset_request(1); Y = 2027; Mo = 1; D = 1; Hh = 0; sysreset_boot(); ck("over New Year's night it is not two days", right(1));
    fresh(); Y = 2028; Mo = 2; D = 28; Hh = 23; sysreset_request(1); D = 29; Hh = 1; sysreset_boot(); ck("nor on 29 February", right(1));
    fresh(); sysreset_request(1); D = 24; sysreset_boot(); ck("a clock that went back: not done", at(".theme") >= 0 && at("BOOT/RESET.INF") < 0);
    static const char *const junk[] = { "", "\n", "HavenDOS reset kind=3", "HavenDOS reset kind=9 asked=0\n", "HavenDOS reset kind=3 asked=0", "HavenDOS reset kind=3 zzzzz=0\n", "done\n", 0 };
    int ok = 1; for(int i = 0; junk[i]; i++){ fresh(); int n = nn; mk("BOOT/RESET.INF", 0, junk[i]); sysreset_boot(); if(nn != n || at("HOME/kyan/essay.docx") < 0) ok = 0; }
    ck("a damaged note resets nothing, and goes", ok);
    fresh(); sysreset_request(3); { int n = nn; nowrite = 1; sysreset_boot(); ck("a disk that cannot be written: nothing is reset", nn == n); }
    fresh(); sysreset_request(3); { int n = nn; live = 1; sysreset_boot(); ck("a live session does not touch the disk", nn == n); }
    fresh(); mk("HOME/STUCK.TXT", 0, "x"); stuck = 1; sysreset_request(3); sysreset_boot();
    { const char *t = sysreset_notice(); ck("one file that will not go does not stop the rest, and is told", at("HOME/kyan") < 0 && at(".accounts") < 0 && at("BOOT/RESET.INF") < 0 && t && strstr(t, "could not be removed")); }
    fresh(); for(int i = 0; i < 400; i++){ snprintf(w, sizeof w, "HOME/a rather long name for a file number %03d.txt", i); mk(w, 0, "x"); }
    sysreset_request(3); sysreset_boot(); ck("a folder with more files than one list holds", right(3));
    printf("\n");
    fresh(); live = 1; ck("not in a live session", sysreset_request(1) && at("BOOT/RESET.INF") < 0);
    fresh(); disk = 0; ck("not without a disk", sysreset_request(1) != 0);
    fresh(); admin = 0; ck("not for a standard user", sysreset_request(1) && at("BOOT/RESET.INF") < 0);
    fresh(); busy = 1; ck("not in the middle of a download", sysreset_request(1) != 0);
    fresh(); nowrite = 1; ck("not when it cannot be written down", sysreset_request(1) != 0);
    fresh(); ck("no fourth kind", sysreset_request(4) && sysreset_request(0));
    printf("\n%d/%d passed\n", total - fails, total);
    return fails != 0;
}

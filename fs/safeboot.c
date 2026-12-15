/* fs/safeboot.c -- v0.9.18: an update that does not start is undone.

   Roadmap 0.9.18, "Safe updates": keep the previous kernel; if a new one
   doesn't reach the desktop twice, the next boot goes back to the old one
   and says so.

   THE PIECES
     `update` already keeps the running kernel as /boot/havendos.bak.
     After it has written and verified the new /boot/havendos.elf it now
     also writes /boot/try1, holding the new version number.

     The new kernel, early in its boot (once the system volume is up):
         try1 and no try2  -> writes try2    (first try)
         try2 and no try3  -> writes try3    (second try)
     When it reaches the desktop or the shell prompt it deletes all three:
     the update is confirmed.

     GRUB's menu entry (fs/esp.c CFG_TEXT) boots /boot/havendos.bak with
     `rollback=auto` when /boot/try3 exists, and /boot/havendos.elf
     otherwise. So a kernel that dies twice before the desktop gets one
     boot of the old kernel, which:
         copies havendos.bak back over havendos.elf,
         deletes the try files,
         keeps the bad version number in /boot/updbad,
         and the desktop says what happened.

   WHAT IT DOES NOT CATCH
     A kernel that dies before the system volume is mounted never writes
     try2, so GRUB keeps choosing it. The menu has "previous version" for
     that. GRUB counting by itself needs its loadenv module in the loader,
     which installed loaders do not have.

     The BIOS whole-disk loader has no `test` module, so there the try
     files are written and cleared but GRUB never acts on them: the
     behaviour is what it was before.

   Everything here is a few small files on the system volume; nothing is
   written on a live boot. */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/sysvol.h"
#include "../include/klog.h"
#include "../include/version.h"
#include "../include/safeboot.h"

#define T1   "/boot/try1"
#define T2   "/boot/try2"
#define T3   "/boot/try3"
#define TBAD "/boot/updbad"
#define KERN "/boot/havendos.elf"
#define BAK  "/boot/havendos.bak"

extern void *pmm_alloc_contig(uint32_t nblocks);
extern void  pmm_free_contig(void *p, uint32_t nblocks);

static int  g_rollback_boot;          /* GRUB passed rollback=auto        */
static int  g_trial;                  /* 0, or which try this boot is     */
static int  g_done;                   /* safeboot_reached() has run        */
static char g_newver[24];             /* the version being tried          */
static char g_notice[160];

void safeboot_set_rollback_boot(void){ g_rollback_boot = 1; }
int  safeboot_trial(void){ return g_trial; }
const char *safeboot_notice(void){ return g_notice[0] ? g_notice : 0; }
void safeboot_notice_shown(void){ g_notice[0] = 0; }

static void read_ver(const char *path, char *out, int max)
{
    int n = sysvol_read(path, out, (uint32_t)(max - 1));
    if(n < 0) n = 0;
    out[n] = 0;
    for(int i = 0; i < n; i++)
        if(out[i] == '\n' || out[i] == '\r' || out[i] == ' '){ out[i] = 0; break; }
}

static void put(char *dst, int max, const char *a, const char *b,
                const char *c, const char *d, const char *e)
{
    const char *parts[5] = { a, b, c, d, e };
    int k = 0;
    for(int i = 0; i < 5; i++){
        const char *s = parts[i];
        while(s && *s && k < max - 1) dst[k++] = *s++;
    }
    dst[k] = 0;
}

void safeboot_clear(void)
{
    if(sysvol_kind() == SYSVOL_NONE) return;
    if(sysvol_exists(T1)) sysvol_delete(T1);
    if(sysvol_exists(T2)) sysvol_delete(T2);
    if(sysvol_exists(T3)) sysvol_delete(T3);
}

int safeboot_mark_pending(const char *newver)
{
    if(sysvol_kind() == SYSVOL_NONE) return 0;
    safeboot_clear();
    if(sysvol_exists(TBAD)) sysvol_delete(TBAD);
    uint32_t n = 0; while(newver && newver[n]) n++;
    if(n == 0){ newver = "?"; n = 1; }
    return sysvol_write(T1, newver, n) > 0;
}

/* The old kernel, started by GRUB because the new one failed twice: put
   ourselves back as havendos.elf. */
static int restore_self(void)
{
    int ok = 0;
    uint32_t cap = 32u * 1024u * 1024u;
    uint8_t *buf = 0;
    for(; cap >= 8u * 1024u * 1024u; cap /= 2){
        buf = (uint8_t *)pmm_alloc_contig(cap / 4096u);
        if(buf) break;
    }
    if(!buf) return 0;
    int n = sysvol_read(BAK, (char *)buf, cap);
    if(n > 4 && buf[0] == 0x7F && buf[1] == 'E' && buf[2] == 'L' && buf[3] == 'F'){
        if(sysvol_exists(KERN)) sysvol_delete(KERN);
        if(sysvol_write(KERN, (const char *)buf, (uint32_t)n) > 0){
            uint8_t chk[4] = {0,0,0,0};
            ok = sysvol_read(KERN, (char *)chk, 4) == 4 && chk[0] == 0x7F &&
                 chk[1] == 'E' && chk[2] == 'L' && chk[3] == 'F';
        }
    }
    pmm_free_contig(buf, cap / 4096u);
    return ok;
}

void safeboot_boot(void)
{
    if(sysvol_kind() == SYSVOL_NONE) return;     /* live, or no install */

    if(g_rollback_boot){
        g_newver[0] = 0;
        if(sysvol_exists(T1)) read_ver(T1, g_newver, sizeof g_newver);
        if(!g_newver[0]) { g_newver[0] = '?'; g_newver[1] = 0; }
        klog(KLOG_WARN, "safe update: HavenDOS %s did not reach the desktop twice; "
             "going back to " HAVENDOS_VER_NUM, g_newver);
        int ok = restore_self();
        if(ok){
            safeboot_clear();
            sysvol_write(TBAD, g_newver, (uint32_t)strlen(g_newver));
            put(g_notice, sizeof g_notice, "HavenDOS ", g_newver,
                " did not start twice, so this PC went back to "
                HAVENDOS_VER ".", 0, 0);
            klog(KLOG_OK, "safe update: " HAVENDOS_VER_NUM " is the system kernel again");
        } else {
            put(g_notice, sizeof g_notice, "HavenDOS ", g_newver,
                " did not start twice. Running " HAVENDOS_VER
                " from the backup; type 'rollback' to keep it.", 0, 0);
            klog(KLOG_ERR, "safe update: could not copy the backup back");
        }
        return;
    }

    if(!sysvol_exists(T1)) return;               /* nothing being tried */
    read_ver(T1, g_newver, sizeof g_newver);
    if(sysvol_exists(T3)){
        /* GRUB without `test` booted us a third time: count no further. */
        g_trial = 3;
    } else if(sysvol_exists(T2)){
        g_trial = 2;
        sysvol_write(T3, "2", 1);
    } else {
        g_trial = 1;
        sysvol_write(T2, "1", 1);
    }
    klog(KLOG_INFO, "safe update: trying %s, start %d of 2 (the old kernel "
         "comes back if this one does not reach the desktop)", g_newver, g_trial);
}

void safeboot_reached(void)
{
    if(g_done) return;
    g_done = 1;
    if(g_rollback_boot || !g_trial) return;
    safeboot_clear();
    klog(KLOG_OK, "safe update: " HAVENDOS_VER_NUM " reached the desktop; update kept");
}

/* `update` asks: did this version already fail here? */
int safeboot_failed_version(char *out, int max)
{
    if(sysvol_kind() == SYSVOL_NONE || !sysvol_exists(TBAD)) return 0;
    read_ver(TBAD, out, max);
    return out[0] != 0;
}

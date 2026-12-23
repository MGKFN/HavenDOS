#pragma once
#include "types.h"

/* v0.9.11 -- the updater without the console. fs/update.c runs the same
   steps for the `update` command and for the Updates app; the app hands in
   these four functions and the words, questions and progress come to it. */
typedef struct {
    void (*text)(const char *s);              /* a piece of a line; '\n' ends one */
    void (*color)(uint8_t vga_fg);            /* the colour of what follows (VGA_*) */
    int  (*confirm)(const char *question);    /* 1 = yes */
    void (*progress)(uint32_t done, uint32_t total);
} upd_ui_t;

/* rollback 0: update, 1: restore /boot/havendos.bak. 1 when it completed. */
int upd_run_ui(const upd_ui_t *ui, int rollback);
int upd_have_backup(void);

#define UPDC_NOT_INSTALLED 0   /* running live: nothing to update */
#define UPDC_NONE          1   /* no update on a stick, the ESP or a CD */
#define UPDC_BAD           2   /* one is there, its manifest is not readable (why) */
#define UPDC_NEWER         3
#define UPDC_SAME          4
#define UPDC_OLDER         5
#define UPDC_CHANNEL       6   /* on a less stable channel than this system follows */
#define UPDC_ARCH          7   /* a 64-bit kernel, on a processor that cannot run it */

typedef struct {
    int      state;
    char     source[48];
    char     version[32];
    char     codename[24];
    char     why[80];
    uint32_t size;
    int      cmp, channel_ok;
    int      signed_;          /* the manifest's have_sig: 1, 0, -1 */
    int      arch;             /* 0.9.19.8: the manifest's arch, 0 (32-bit) or 64 */
} upd_check_t;
int upd_check(upd_check_t *out);

/* v0.9.20: Settings > Updates (shell/settings.c draws it, shell/updates.c
   does it) */
typedef struct {
    int checked, busy, done;              /* done: installed, a restart runs it */
    int pct;                              /* -1: nothing to show */
    int can_install, can_back;
    const char *status, *detail, *version;
    int nlog;
} updpage_t;
void updpage_get(updpage_t *p);
const char *updpage_log(int i, uint8_t *vga_col);
/* v0.9.20.2: both start a background job (BG_UPDATE); 0: one is going */
int  updpage_check(void);
int  updpage_run(int rollback);
/* 0.9.20: a 32-bit system on a 64-bit processor is offered the 64-bit
   kernel (never forced): saves /boot/arch.inf and checks again */
int  updpage_can_offer_64(void);
int  updpage_switch_64(void);          /* 1 checking, 0 could not save, -1 busy */

/* include/defender.h -- HavenDefender (shell/defender.c), v0.9.21.6: the
   scans, the protection while HavenDOS runs, and the quarantine. The scanner
   itself is include/hdengine.h, the app shell/defenderapp.c. */
#ifndef DEFENDER_H
#define DEFENDER_H
#include "types.h"
#include "fmpath.h"
#include "hdengine.h"

/* ── the switches (Settings, .havendos_config "defender=") ──
   All on but HDS_UPDATE: the Privacy Policy (shell/legal.c) promises that
   HavenDOS uses the network only when somebody asks. */
enum { HDS_LIVE = 1, HDS_USB = 2, HDS_SHIELD = 4, HDS_UPDATE = 8, HDS_ALL = 7 /* what `defender on` means */ };
int  hdef_on(int which);
int  hdef_switch(int which, int on);                 /* 0: only an administrator may turn one off */

void hdef_start(void);                               /* once, when the disk is there */
void hdef_service(void);                             /* from the idle waits */
void hdef_ready(void);                               /* the definitions are loaded (it is quick the second time) */
int  hdef_defs_downloaded(void);                     /* 1: newer ones than HavenDOS came with */

/* ── what the rest of HavenDOS asks ──
   All of them say yes when the protection is off. */
int  hdef_pre_write(const char *path, const char *data, uint32_t n);   /* fs/vfs.c: 0 go on, -1 refused */
int  hdef_pre_delete(const char *path);
int  hdef_open_ok(const char *path);                 /* before a file is opened or run: 0 no. It may ask the person */
int  hdef_bytes_ok(const char *name, const uint8_t *d, uint32_t n);      /* the same for bytes in memory */
void hdef_prog_begin(const char *path);              /* a Python or H program starts in this task */
void hdef_prog_end(void);
int  hdef_prog_stopped(void);                        /* it was stopped by the ransomware shield */

/* ── scans: one at a time, behind (BG_DEFENDER) ── */
enum { HDK_QUICK, HDK_FULL, HDK_USB, HDK_PATH, HDK_UPDATE };
int  hdef_scan(int kind, const char *path);          /* 0: one is going already */
void hdef_scan_stop(void);
/* a found file: what became of it */
enum { HDF_OPEN, HDF_QUARANTINED, HDF_STUCK, HDF_ALLOWED };
typedef struct { char path[FM_PATH], name[48], inner[64]; uint8_t level, how, state; uint8_t sha[32]; } hdef_hit_t;
typedef struct {
    int      kind, running, stopped, ended;          /* ended: there is a result to show */
    uint32_t files, total, kb, threats, suspects, skipped, locked, secs, dirs;
    char     when[20], what[FM_PATH];
} hdef_scan_t;
const hdef_scan_t *hdef_last(void);
int               hdef_hits(void);                   /* of that scan */
const hdef_hit_t *hdef_hit(int i);
int  hdef_hit_quarantine(int i, const char **why);
int  hdef_hit_allow(int i);
int  hdef_update(void);                              /* newer definitions, behind */
const char *hdef_update_said(void);

/* ── quarantine ── */
typedef struct { char file[16], name[48], when[20], path[FM_PATH]; uint32_t size; uint8_t raw, sha[32]; } hdef_q_t;
int             hdef_qn(void);
const hdef_q_t *hdef_q(int i);
int  hdef_restore(int i, const char **why);          /* back in its place, and allowed from now on */
int  hdef_erase(int i);
uint32_t hdef_seq(void);                             /* another number after every change */

/* ── history: the newest last ── */
int         hdef_hn(void);
const char *hdef_h(int i);                           /* "2026-12-29 21:30  text" */
int         hdef_blocked(void);                      /* files stopped since HavenDOS started */

const char *hd_how_text(const hd_found_t *f);        /* why, in a sentence */
const char *hdef_how_text(int how, int level);
const char *hdef_hit_text(const hdef_hit_t *h);
#endif

/* include/hdengine.h -- HavenDefender's scanner (shell/hdengine.c), v0.9.21.6.
 *
 * Is this file malware? No windows, no disk, no settings: bytes in, an answer
 * out, so tests/test_hdengine.c runs it on a PC. What it knows is
 * defender/defs.bin (tools/defender/build_defs.py), or a newer one from the
 * internet: fingerprints of real malware, and words to look for. */
#ifndef HDENGINE_H
#define HDENGINE_H
#include "types.h"

enum { HD_CLEAN, HD_SUSPECT, HD_MALWARE };
/* how it was found */
enum { HDW_NONE, HDW_HASH, HDW_RULE, HDW_DISGUISE, HDW_BOMB };

typedef struct {
    int  level, how;
    char name[48];           /* "Win32/Emotet.DG" */
    char inner[96];          /* the file in the zip, or "" */
    int  locked;             /* files in a zip with a password: nobody looked */
    int  missed;             /* and those that are too big, damaged, or for which there was no memory */
    uint8_t sha[32];         /* SHA-256 of the whole file */
} hd_found_t;

/* Take definitions; d must stay where it is. 0: damaged, or a scan is going
   on, and what was there before stays. */
int      hd_load(const uint8_t *d, uint32_t n);
int      hd_check(const uint8_t *d, uint32_t n);      /* the same, without taking them */
uint32_t hd_serial(void);                             /* 2026122901, 0: none loaded */
uint32_t hd_serial_of(const uint8_t *d);
uint32_t hd_known(void);                              /* how many malware files */
uint32_t hd_rules(void);

/* a file in pieces. The context is big: kmalloc(hd_ctx_size()) */
typedef struct hd_ctx hd_ctx_t;
uint32_t hd_ctx_size(void);
void     hd_begin(hd_ctx_t *c, const char *name);     /* its name decides too (.py, invoice.pdf.exe) */
void     hd_feed(hd_ctx_t *c, const uint8_t *d, uint32_t n);
void     hd_end(hd_ctx_t *c, hd_found_t *f);
void     hd_drop(hd_ctx_t *c);                        /* instead of hd_end: it would not read */

/* a file in memory, and what is in it when it is a zip. 0: there was no
   memory to look at it */
int      hd_scan(const char *name, const uint8_t *d, uint32_t n, hd_found_t *f);
int      hd_is_zip(const uint8_t *d, uint32_t n);

/* for the ransomware shield: does this look like something a person made (a
   text, a picture, a document), or like noise? */
int      hd_readable(const uint8_t *d, uint32_t n);
#endif

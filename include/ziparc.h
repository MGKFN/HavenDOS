/* include/ziparc.h -- .zip files (shell/ziparc.c), v0.9.21 */
#pragma once
#include "types.h"

typedef struct {
    uint32_t name, data;          /* where they are in the file */
    uint32_t csize, size, crc;
    uint16_t nlen;
    uint8_t  method, dir, utf8, locked;
} zipent_t;

/* the list at the end of a zip; *e is kmalloc()ed. 0: *why says what is wrong */
int  zip_scan(const uint8_t *f, uint32_t n, zipent_t **e, int *count, const char **why);
/* an entry's name as a path below the folder it is extracted to; 0 when it
   would leave that folder ("../x", "/x", "C:\x") or is empty */
int  zip_path(const uint8_t *f, const zipent_t *e, char *out, int cap);
/* the contents, into out (e->size bytes); 0: *why */
int  zip_data(const uint8_t *f, const zipent_t *e, uint8_t *out, const char **why);

typedef struct { uint8_t *b, *dir; uint32_t n, cap, nd, dcap, stamp; int count; } zipw_t;
uint32_t zip_room(uint32_t size, int nlen);                  /* the most one entry takes in b */
int      zip_add(zipw_t *z, const char *name, const uint8_t *d, uint32_t n, int dir);   /* name: Latin-1 */
uint32_t zip_finish(zipw_t *z);                              /* the length, 0: no room */

/* the work, behind (a BG_FILES job); 0: another one is still going */
int  zip_start_extract(const char *zip, const char *folder, int only);   /* only: -1 everything */
int  zip_start_make(const char *path, const char *zip);
/* the same from a command: 1 done, the lines go to `line` */
int  zip_command(int make, const char *from, const char *to, void (*line)(const char *s));
/* a name that is free: "Photos", "Photos 2", ... in dir */
void zip_free_name(char *out, int cap, const char *dir, const char *base, const char *ext);
/* File Manager's page for one; it returns when the person goes back */
void zip_view(const char *path);

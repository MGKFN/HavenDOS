/* zip.h -- .docx and .xlsx are zip files: reading one, and writing it again
   with some parts changed. Parts nobody touched are copied as they are. */
#ifndef ZIP_H
#define ZIP_H
#include "buf.h"

typedef struct {
    char     *name;
    const uint8_t *data; uint32_t csize, size, crc; int method;      /* in the file as it was read */
    char     *fresh; uint32_t nfresh;                                 /* the new contents, if there are any */
    int       gone;
} zent_t;
typedef struct { uint8_t *file; size_t nfile; zent_t *e; int n, cap; } zip_t;

int   zip_open(zip_t *z, uint8_t *file, size_t n);        /* takes the malloc()ed file; 0 if it is no zip */
int   zip_find(const zip_t *z, const char *name);         /* -1: not there */
char *zip_get(const zip_t *z, const char *name, size_t *n);  /* malloc()ed, a 0 after it; 0 if missing or damaged */
int   zip_put(zip_t *z, const char *name, const void *data, size_t n);
void  zip_del(zip_t *z, const char *name);
int   zip_write(zip_t *z, sb_t *out);
void  zip_close(zip_t *z);

uint32_t crc32(uint32_t crc, const void *p, size_t n);
int   inflate_mem(const uint8_t *in, size_t n, uint8_t *out, size_t cap);   /* bytes made, or -1 */
void  deflate_mem(const uint8_t *in, size_t n, sb_t *out);
void  zlib_mem(const uint8_t *in, size_t n, sb_t *out);                     /* with zlib's header, for PDF */
#endif

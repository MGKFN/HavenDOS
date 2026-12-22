#ifndef _HV_STDLIB_H
#define _HV_STDLIB_H
#include <stddef.h>
#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1
#define RAND_MAX 0x7FFFFFFF
void  *malloc(size_t n);
void  *calloc(size_t n, size_t each);
void  *realloc(void *p, size_t n);
void   free(void *p);
void   exit(int code) __attribute__((noreturn));
void   abort(void) __attribute__((noreturn));
int    atexit(void (*fn)(void));
int    atoi(const char *s);
long   atol(const char *s);
double atof(const char *s);
long   strtol(const char *s, char **end, int base);
unsigned long strtoul(const char *s, char **end, int base);
long long strtoll(const char *s, char **end, int base);
unsigned long long strtoull(const char *s, char **end, int base);
double strtod(const char *s, char **end);
float  strtof(const char *s, char **end);
static inline int  abs(int v)   { return v < 0 ? -v : v; }
static inline long labs(long v) { return v < 0 ? -v : v; }
int    rand(void);
void   srand(unsigned seed);
void   qsort(void *base, size_t n, size_t each, int (*cmp)(const void *, const void *));
void  *bsearch(const void *key, const void *base, size_t n, size_t each, int (*cmp)(const void *, const void *));
char  *getenv(const char *name);              /* there is no environment: always 0 */
int    system(const char *cmd);               /* nor a shell: always -1 */
#endif

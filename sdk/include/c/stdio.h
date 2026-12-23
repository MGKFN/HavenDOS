/* Files are the app's own (haven.h, "files"). fopen reads the whole file
   into memory; what was written goes to the disk at fflush or fclose.
   printf and stderr go to the system log (dmesg), a line at a time. */
#ifndef _HV_STDIO_H
#define _HV_STDIO_H
#include <stddef.h>
#include <stdarg.h>
#define EOF (-1)
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#define BUFSIZ 1024
#define FILENAME_MAX 64
typedef struct hv_file FILE;
extern FILE *const hv_stdin, *const hv_stdout, *const hv_stderr;
#define stdin  hv_stdin
#define stdout hv_stdout
#define stderr hv_stderr
FILE  *fopen(const char *name, const char *mode);
int    fclose(FILE *f);
size_t fread(void *p, size_t each, size_t n, FILE *f);
size_t fwrite(const void *p, size_t each, size_t n, FILE *f);
int    fseek(FILE *f, long off, int whence);
long   ftell(FILE *f);
void   rewind(FILE *f);
int    fileno(FILE *f);                      /* 0, 1, 2, or -1 */
int    feof(FILE *f);
int    ferror(FILE *f);
void   clearerr(FILE *f);
int    fflush(FILE *f);
int    fgetc(FILE *f);
int    ungetc(int c, FILE *f);
char  *fgets(char *s, int n, FILE *f);
int    fputc(int c, FILE *f);
int    fputs(const char *s, FILE *f);
#define getc fgetc
#define putc fputc
int    putchar(int c);
int    puts(const char *s);
int    printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int    fprintf(FILE *f, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
int    vprintf(const char *fmt, va_list ap);
int    vfprintf(FILE *f, const char *fmt, va_list ap);
int    sprintf(char *s, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
int    snprintf(char *s, size_t n, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
int    vsprintf(char *s, const char *fmt, va_list ap);
int    vsnprintf(char *s, size_t n, const char *fmt, va_list ap);
int    sscanf(const char *s, const char *fmt, ...) __attribute__((format(scanf, 2, 3)));
int    vsscanf(const char *s, const char *fmt, va_list ap);
int    remove(const char *name);
int    rename(const char *from, const char *to);
void   perror(const char *s);
#endif

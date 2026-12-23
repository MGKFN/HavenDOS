/* The few POSIX calls that ports of older programs expect. */
#ifndef _HV_UNISTD_H
#define _HV_UNISTD_H
#include <stddef.h>
#include <sys/types.h>
#define F_OK 0
#define R_OK 4
#define W_OK 2
int      access(const char *name, int mode);   /* 0: the file is there */
int      unlink(const char *name);
int      usleep(unsigned us);
unsigned sleep(unsigned s);
ssize_t  read(int fd, void *buf, size_t n);
ssize_t  write(int fd, const void *buf, size_t n);
off_t    lseek(int fd, off_t to, int whence);  /* SEEK_SET, SEEK_CUR, SEEK_END */
int      close(int fd);
#ifndef SEEK_SET
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#endif
static inline int isatty(int fd) { (void)fd; return 0; }
#endif

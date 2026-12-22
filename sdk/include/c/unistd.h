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
static inline int isatty(int fd) { (void)fd; return 0; }
#endif

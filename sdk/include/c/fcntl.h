/* open() on the app's own files. Like fopen, it reads the whole file at once. */
#ifndef _HV_FCNTL_H
#define _HV_FCNTL_H
#include <sys/types.h>
#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR   2
#define O_CREAT  0x40
#define O_TRUNC  0x200
#define O_APPEND 0x400
#define O_BINARY 0
int open(const char *name, int flags, ...);
#endif

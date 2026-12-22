#ifndef _HV_SYS_STAT_H
#define _HV_SYS_STAT_H
#include <sys/types.h>
struct stat { off_t st_size; mode_t st_mode; };
#define S_IFREG 0100000
#define S_ISDIR(m) 0
#define S_ISREG(m) 1
int stat(const char *name, struct stat *st);
int mkdir(const char *name, mode_t mode);      /* an app has one folder: does nothing, says yes */
#endif

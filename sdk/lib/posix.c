/* posix.c -- unistd.h, sys/stat.h, sys/time.h: what ports ask for. */
#include <haven.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/time.h>

extern const char *hv_base(const char *path);
int access(const char *name, int mode) { (void)mode; if (hv_file_size(hv_base(name)) >= 0) return 0; errno = ENOENT; return -1; }
int unlink(const char *name) { return remove(name); }
int usleep(unsigned us) { hv_sleep((us + 999) / 1000); return 0; }
unsigned sleep(unsigned s) { hv_sleep(s * 1000); return 0; }
int mkdir(const char *name, mode_t mode) { (void)name; (void)mode; return 0; }
int stat(const char *name, struct stat *st)
{
    int n = hv_file_size(hv_base(name));
    if (n < 0) { errno = ENOENT; return -1; }
    st->st_size = n; st->st_mode = S_IFREG;
    return 0;
}
int gettimeofday(struct timeval *tv, void *tz)
{
    static time_t t0; static uint32_t m0;
    (void)tz;
    if (!t0) { t0 = time(0); m0 = hv_ms(); }
    uint32_t ms = hv_ms() - m0;
    tv->tv_sec = t0 + ms / 1000; tv->tv_usec = (long)(ms % 1000) * 1000;
    return 0;
}

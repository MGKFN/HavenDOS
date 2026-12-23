/* posix.c -- unistd.h, sys/stat.h, sys/time.h: what ports ask for. */
#include <haven.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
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

/* open() and the rest, on top of stdio: 0, 1 and 2 are the log */
#define FDS 16
static FILE *g_fd[FDS];
static FILE *fd_file(int fd)
{
    if (fd == 1 || fd == 2) return stdout;
    if (fd < 3 || fd >= FDS || !g_fd[fd]) { errno = EBADF; return 0; }
    return g_fd[fd];
}
int open(const char *name, int flags, ...)
{
    const char *mode = flags & O_APPEND ? "ab" : !(flags & 3) ? "rb" : flags & O_TRUNC ? "wb+" : access(name, F_OK) ? "wb+" : "rb+";
    for (int i = 3; i < FDS; i++)
        if (!g_fd[i]) return (g_fd[i] = fopen(name, mode)) ? i : -1;
    errno = EMFILE;
    return -1;
}
ssize_t read(int fd, void *buf, size_t n)        { FILE *f = fd_file(fd); return f ? (ssize_t)fread(buf, 1, n, f) : -1; }
ssize_t write(int fd, const void *buf, size_t n) { FILE *f = fd_file(fd); return f ? (ssize_t)fwrite(buf, 1, n, f) : -1; }
off_t lseek(int fd, off_t to, int whence)        { FILE *f = fd_file(fd); return !f || fseek(f, to, whence) ? -1 : (off_t)ftell(f); }
int close(int fd)
{
    FILE *f = fd_file(fd);
    if (!f) return -1;
    if (fd > 2) g_fd[fd] = 0;
    return fd > 2 ? fclose(f) : 0;
}

/* ring3.h -- everything a ring 3 program needs. docs/RING3.md is the guide.
   The numbers are those of include/userland.h in HavenDOS. */
#ifndef RING3_H
#define RING3_H

typedef unsigned int  u32;
typedef unsigned long uptr;              /* as wide as a pointer, on both */

static inline long r3_call(long nr, long a, long b, long c)
{
    long r;
#ifdef __x86_64__
    __asm__ volatile("int $0x80" : "=a"(r) : "a"(nr), "D"(a), "S"(b), "d"(c) : "memory");
#else
    __asm__ volatile("int $0x80" : "=a"(r) : "a"(nr), "b"(a), "c"(b), "d"(c) : "memory");
#endif
    return r;
}

static inline void r3_exit(int code){ r3_call(1, code, 0, 0); for(;;); }
static inline long r3_write(const void *text, uptr n){ return r3_call(3, (long)text, (long)n, 0); }   /* 4096 bytes at most */
static inline void r3_putchar(char c){ r3_call(4, c, 0, 0); }
static inline void r3_clear(void){ r3_call(5, 0, 0, 0); }
static inline int  r3_getchar(void){ return (int)r3_call(6, 0, 0, 0); }                               /* -1: no key */
static inline u32  r3_ms(void){ return (u32)r3_call(8, 0, 0, 0); }
static inline void r3_sleep(u32 ms){ r3_call(9, (long)ms, 0, 0); }
static inline void *r3_alloc(uptr n){ return (void *)r3_call(10, (long)n, 0, 0); }                    /* 16 MB at most; 0: no */
static inline int  r3_free(void *p){ return (int)r3_call(11, (long)p, 0, 0); }
/* files, by name, in the folder RING3 on the system disk; 4 MB at most */
static inline long r3_read_file(const char *name, void *buf, uptr n){ return r3_call(12, (long)name, (long)buf, (long)n); }
static inline long r3_write_file(const char *name, const void *data, uptr n){ return r3_call(13, (long)name, (long)data, (long)n); }
static inline int  r3_exists(const char *name){ return (int)r3_call(14, (long)name, 0, 0); }

static inline uptr r3_strlen(const char *s){ uptr n = 0; while(s[n]) n++; return n; }
static inline void r3_print(const char *s){ r3_write(s, r3_strlen(s)); }
static inline void r3_print_num(long v)
{
    char b[24]; int i = 24; unsigned long u = v < 0 ? 0ul - (unsigned long)v : (unsigned long)v;
    do { b[--i] = (char)('0' + u % 10); u /= 10; } while(u);
    if(v < 0) b[--i] = '-';
    r3_write(b + i, (uptr)(24 - i));
}

int main(void);
#ifndef RING3_NO_START                   /* for a second .c file */
void _start(void){ r3_exit(main()); }
#endif

#endif

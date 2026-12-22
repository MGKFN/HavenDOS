/* string.c -- string.h. Compiled with -fno-builtin, so that the loop in
   memset() is not turned into a call to memset(). */
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <errno.h>
#include <stdint.h>

int errno;

void *memcpy(void *restrict d, const void *restrict s, size_t n)
{
    void *r = d;
#ifdef __x86_64__
    __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n) : : "memory");
#else
    size_t w = n >> 2;
    n &= 3;
    __asm__ volatile("rep movsl" : "+D"(d), "+S"(s), "+c"(w) : : "memory");
    __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n) : : "memory");
#endif
    return r;
}
/* a word at any address, whatever is there */
typedef size_t __attribute__((aligned(1), may_alias)) word_t;
void *memmove(void *d, const void *s, size_t n)
{
    unsigned char *a = d; const unsigned char *b = s;
    if (a <= b || a >= b + n) return memcpy(d, s, n);
    while (n >= sizeof(word_t)) { n -= sizeof(word_t); *(word_t *)(a + n) = *(const word_t *)(b + n); }
    while (n--) a[n] = b[n];
    return d;
}
void *memset(void *d, int c, size_t n)
{
    void *r = d;
    size_t w = n >> 2;
    uint32_t v = (uint32_t)(unsigned char)c * 0x01010101u;
    n &= 3;
    __asm__ volatile("rep stosl" : "+D"(d), "+c"(w) : "a"(v) : "memory");
    __asm__ volatile("rep stosb" : "+D"(d), "+c"(n) : "a"(v) : "memory");
    return r;
}
int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *x = a, *y = b;
    for (; n; n--, x++, y++) if (*x != *y) return *x - *y;
    return 0;
}
void *memchr(const void *s, int c, size_t n)
{
    const unsigned char *p = s;
    for (; n; n--, p++) if (*p == (unsigned char)c) return (void *)p;
    return 0;
}
size_t strlen(const char *s) { const char *p = s; while (*p) p++; return (size_t)(p - s); }
size_t strnlen(const char *s, size_t n) { size_t i = 0; while (i < n && s[i]) i++; return i; }
int strcmp(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return (unsigned char)*a - (unsigned char)*b; }
int strncmp(const char *a, const char *b, size_t n)
{
    for (; n && *a && *a == *b; n--) a++, b++;
    return n ? (unsigned char)*a - (unsigned char)*b : 0;
}
int strcasecmp(const char *a, const char *b)
{
    while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b)) a++, b++;
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}
int strncasecmp(const char *a, const char *b, size_t n)
{
    for (; n && *a && tolower((unsigned char)*a) == tolower((unsigned char)*b); n--) a++, b++;
    return n ? tolower((unsigned char)*a) - tolower((unsigned char)*b) : 0;
}
char *strcpy(char *restrict d, const char *restrict s) { memcpy(d, s, strlen(s) + 1); return d; }
char *strncpy(char *restrict d, const char *restrict s, size_t n)
{
    size_t i = 0;
    for (; i < n && s[i]; i++) d[i] = s[i];
    for (; i < n; i++) d[i] = 0;
    return d;
}
char *strcat(char *restrict d, const char *restrict s) { strcpy(d + strlen(d), s); return d; }
char *strncat(char *restrict d, const char *restrict s, size_t n)
{
    size_t l = strlen(d), k = strnlen(s, n);
    memcpy(d + l, s, k); d[l + k] = 0;
    return d;
}
size_t strlcpy(char *restrict d, const char *restrict s, size_t n)
{
    size_t l = strlen(s);
    if (n) { size_t k = l < n ? l : n - 1; memcpy(d, s, k); d[k] = 0; }
    return l;
}
size_t strlcat(char *restrict d, const char *restrict s, size_t n)
{
    size_t l = strnlen(d, n);
    return l == n ? n + strlen(s) : l + strlcpy(d + l, s, n - l);
}
char *strchr(const char *s, int c)
{
    for (;; s++) { if (*s == (char)c) return (char *)s; if (!*s) return 0; }
}
char *strrchr(const char *s, int c)
{
    const char *r = 0;
    for (;; s++) { if (*s == (char)c) r = s; if (!*s) return (char *)r; }
}
char *strstr(const char *h, const char *n)
{
    size_t l = strlen(n);
    if (!l) return (char *)h;
    for (; (h = strchr(h, *n)); h++) if (!strncmp(h, n, l)) return (char *)h;
    return 0;
}
size_t strspn(const char *s, const char *set) { size_t i = 0; while (s[i] && strchr(set, s[i])) i++; return i; }
size_t strcspn(const char *s, const char *set) { size_t i = 0; while (s[i] && !strchr(set, s[i])) i++; return i; }
char *strpbrk(const char *s, const char *set) { s += strcspn(s, set); return *s ? (char *)s : 0; }
char *strtok(char *restrict s, const char *restrict sep)
{
    static char *next;
    if (!s) s = next;
    if (!s) return 0;
    s += strspn(s, sep);
    if (!*s) { next = 0; return 0; }
    char *e = s + strcspn(s, sep);
    if (*e) { *e = 0; next = e + 1; } else next = 0;
    return s;
}
char *strndup(const char *s, size_t n)
{
    size_t l = strnlen(s, n);
    char *d = malloc(l + 1);
    if (d) { memcpy(d, s, l); d[l] = 0; }
    return d;
}
char *strdup(const char *s) { return strndup(s, (size_t)-1); }
char *strerror(int e)
{
    switch (e) {
    case 0:      return "no error";
    case ENOENT: return "no such file";
    case ENOMEM: return "not enough memory";
    case EACCES: return "not allowed";
    case EINVAL: return "not a valid value";
    default:     return "input or output error";
    }
}

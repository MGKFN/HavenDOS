/* stdlib.c -- memory, numbers, sorting, leaving. */
#include <haven.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <time.h>
#include <assert.h>
#include <stdio.h>

/* ── malloc ─────────────────────────────────────────────────────────
   The system gives whole blocks (24 of them at most), so this takes big
   ones, each twice the last, and shares them out: a list of pieces in
   address order, first fit from where the last search ended, neighbours
   joined when freed. Every piece is 16-byte aligned. */
typedef struct piece { size_t size; struct piece *prev; size_t used; size_t last; } piece_t;
#define HDR ((sizeof(piece_t) + 15) & ~(size_t)15)
typedef struct arena { struct arena *next; piece_t *first; size_t biggest, size; } arena_t;
static arena_t *g_arenas;
static size_t   g_grow = 512 * 1024;

static piece_t *after(piece_t *p) { return p->last ? 0 : (piece_t *)((char *)p + HDR + p->size); }
static int grow(size_t need)
{
    size_t want = need + HDR + 64;
    if (want < g_grow) want = g_grow;
    want = (want + 4095) & ~(size_t)4095;
    if (want > 0x40000000u) return 0;
    char *m = hv_sys->mem_alloc((uint32_t)want);
    if (!m && want > need + HDR + 64) { want = (need + HDR + 64 + 4095) & ~(size_t)4095; m = hv_sys->mem_alloc((uint32_t)want); }
    if (!m) return 0;
    if (g_grow < 32u * 1024 * 1024) g_grow *= 2;
    arena_t *a = (arena_t *)m;
    piece_t *p = (piece_t *)(m + 32);
    p->size = want - 32 - HDR; p->prev = 0; p->used = 0; p->last = 1;
    a->first = p; a->biggest = p->size; a->size = want; a->next = g_arenas;
    g_arenas = a;
    return 1;
}
void *malloc(size_t n)
{
    if (n > 0x40000000u) { errno = ENOMEM; return 0; }
    n = n ? (n + 15) & ~(size_t)15 : 16;
    for (int again = 0; again < 2; again++) {
        for (arena_t *a = g_arenas; a; a = a->next) {
            if (a->biggest < n) continue;
            size_t big = 0;
            for (piece_t *p = a->first; p; p = after(p)) {
                if (p->used) continue;
                if (p->size < n) { if (p->size > big) big = p->size; continue; }
                if (p->size >= n + HDR + 32) {
                    piece_t *q = (piece_t *)((char *)p + HDR + n), *f = after(p);
                    q->size = p->size - n - HDR; q->prev = p; q->used = 0; q->last = p->last;
                    if (f) f->prev = q;
                    p->size = n; p->last = 0;
                }
                p->used = 1;
                return (char *)p + HDR;
            }
            a->biggest = big;                 /* seen every piece: this is the most it has */
        }
        if (!grow(n)) break;
    }
    errno = ENOMEM;
    return 0;
}
void free(void *v)
{
    if (!v) return;
    piece_t *p = (piece_t *)((char *)v - HDR), *q;
    p->used = 0;
    if ((q = after(p)) && !q->used) {
        p->size += HDR + q->size; p->last = q->last;
        if ((q = after(p))) q->prev = p;
    }
    if ((q = p->prev) && !q->used) {
        q->size += HDR + p->size; q->last = p->last; p = q;
        if ((q = after(p))) q->prev = p;
    }
    for (arena_t *a = g_arenas; a; a = a->next)
        if ((char *)p > (char *)a && (char *)p < (char *)a + a->size) { if (p->size > a->biggest) a->biggest = p->size; break; }
}
void *calloc(size_t n, size_t each)
{
    if (each && n > (size_t)-1 / each) return 0;
    void *p = malloc(n * each);
    if (p) memset(p, 0, n * each);
    return p;
}
void *realloc(void *v, size_t n)
{
    if (!v) return malloc(n);
    if (!n) { free(v); return 0; }
    piece_t *p = (piece_t *)((char *)v - HDR);
    if (p->size >= n) return v;
    void *w = malloc(n);
    if (w) { memcpy(w, v, p->size); free(v); }
    return w;
}

/* ── leaving ── */
static void (*g_exit[16])(void);
static int g_nexit;
extern void hv_stdio_end(void);
int  atexit(void (*fn)(void)) { if (g_nexit == 16) return -1; g_exit[g_nexit++] = fn; return 0; }
void exit(int code)
{
    while (g_nexit) g_exit[--g_nexit]();
    hv_stdio_end();
    hv_sys->exit(code);
}
void abort(void) { hv_log("abort()"); hv_sys->exit(134); }
void hv_assert_fail(const char *what, const char *file, int line)
{
    char m[200];
    snprintf(m, sizeof m, "%s:%d: %s", file, line, what);
    hv_log("assert failed: %s", m);
    hv_message("This app stopped", m);
    hv_sys->exit(134);
}
char *getenv(const char *name) { (void)name; return 0; }
int   system(const char *cmd) { (void)cmd; return -1; }

/* ── numbers ── */
unsigned long long strtoull(const char *s, char **end, int base)
{
    const char *p = s, *start;
    int neg = 0;
    unsigned long long v = 0;
    while (isspace((unsigned char)*p)) p++;
    if (*p == '+' || *p == '-') neg = *p++ == '-';
    if ((base == 0 || base == 16) && p[0] == '0' && (p[1] | 32) == 'x' && isxdigit((unsigned char)p[2])) { p += 2; base = 16; }
    else if (base == 0) base = *p == '0' ? 8 : 10;
    for (start = p;; p++) {
        int c = (unsigned char)*p, d = isdigit(c) ? c - '0' : isalpha(c) ? (c | 32) - 'a' + 10 : 99;
        if (d >= base) break;
        v = v * (unsigned)base + (unsigned)d;
    }
    if (end) *end = (char *)(p == start ? s : p);
    return neg ? 0 - v : v;
}
long long     strtoll(const char *s, char **end, int base) { return (long long)strtoull(s, end, base); }
unsigned long strtoul(const char *s, char **end, int base) { return (unsigned long)strtoull(s, end, base); }
long          strtol(const char *s, char **end, int base)  { return (long)strtoull(s, end, base); }
int  atoi(const char *s) { return (int)strtol(s, 0, 10); }
long atol(const char *s) { return strtol(s, 0, 10); }
/* m * 10^e, rounded once and right, for the numbers people write: -27 <= e
   <= 27. Done in whole numbers: the 32-bit processor rounds twice. sticky:
   there was more after m. */
static double scaled(unsigned long long m, int e, int sticky)
{
    unsigned long long five = 1, q = 0, rem = 0;
    int x = e, k = e < 0 ? -e : e;                         /* the value is q * 2^x */
    union { unsigned long long u; double d; } r;
    if (!m) return 0;
    while (k--) five *= 5;
    if (e < 0) {
        for (int i = 63; i >= 0 && !(m >> 63); i--) { m <<= 1; x--; }
        q = m / five; rem = m % five;
        while (!(q >> 63)) { rem <<= 1; q <<= 1; if (rem >= five) { rem -= five; q |= 1; } x--; }
        if (rem) sticky = 1;
    } else {
        unsigned long long a = m >> 32, b = m & 0xFFFFFFFFu, c = five >> 32, d = five & 0xFFFFFFFFu;
        unsigned long long lo = b * d, mid = a * d + (lo >> 32), mid2 = b * c + (mid & 0xFFFFFFFFu);
        q = a * c + (mid >> 32) + (mid2 >> 32); lo = mid2 << 32 | (lo & 0xFFFFFFFFu); x += 64;
        if (!q) { q = lo; lo = 0; x -= 64; }
        while (!(q >> 63)) { q = q << 1 | lo >> 63; lo <<= 1; x--; }
        if (lo) sticky = 1;
    }
    unsigned long long low = q & 0x7FF;
    q >>= 11; x += 11;
    if (low > 0x400 || (low == 0x400 && (sticky || (q & 1)))) if (++q >> 53) { q >>= 1; x++; }
    r.u = (unsigned long long)(x + 52 + 1023) << 52 | (q & 0xFFFFFFFFFFFFFull);
    return r.d;
}
double strtod(const char *s, char **end)
{
    const char *p = s;
    int neg = 0, any = 0, e = 0, more = 0;
    unsigned long long m = 0;
    volatile double v;                                     /* volatile: no more digits than a double has */
    while (isspace((unsigned char)*p)) p++;
    if (*p == '+' || *p == '-') neg = *p++ == '-';
    for (int dot = 0; isdigit((unsigned char)*p) || (*p == '.' && !dot); p++) {
        if (*p == '.') { dot = 1; continue; }
        any = 1;
        if (m < 1000000000000000000ull) { m = m * 10 + (unsigned)(*p - '0'); if (dot) e--; }
        else { if (*p != '0') more = 1; if (!dot) e++; }
    }
    if (any && (*p | 32) == 'e') {
        char *q;
        long x = strtol(p + 1, &q, 10);
        if (q != p + 1) { e += x > 9999 ? 9999 : x < -9999 ? -9999 : (int)x; p = q; }
    }
    if (end) *end = (char *)(any ? p : s);
    if (!m) return neg ? -0.0 : 0.0;
    if (e >= -27 && e <= 27) v = scaled(m, e, more);
    else {
        long double w = m, t = 10;
        int k = e < 0 ? -e : e, down = 0;
        if (k > 340 && e < 0) { down = k - 340 > 40 ? 40 : k - 340; k = 340; }
        if (k > 400) k = 400;
        long double f = 1;
        if (sizeof f > 8) { for (; k; k >>= 1, t *= t) if (k & 1) f *= t; w = e < 0 ? w / f : w * f; }
        else while (k--) w = e < 0 ? w / 10 : w * 10;
        while (down--) w /= 10;
        v = (double)w;
    }
    return neg ? -v : v;
}
float  strtof(const char *s, char **end) { return (float)strtod(s, end); }
double atof(const char *s) { return strtod(s, 0); }

static unsigned long long g_seed = 88172645463325252ull;
void srand(unsigned seed) { g_seed = seed * 6364136223846793005ull + 1442695040888963407ull; if (!g_seed) g_seed = 1; }
int  rand(void) { g_seed ^= g_seed << 13; g_seed ^= g_seed >> 7; g_seed ^= g_seed << 17; return (int)((g_seed >> 16) & RAND_MAX); }

/* heapsort: no recursion, no memory, never slow */
static void swap(char *a, char *b, size_t n) { while (n--) { char t = *a; *a++ = *b; *b++ = t; } }
void qsort(void *base, size_t n, size_t each, int (*cmp)(const void *, const void *))
{
    char *b = base;
    if (n < 2) return;
    for (size_t s = n / 2, e = n; e > 1;) {
        size_t r;
        if (s) r = --s; else { e--; swap(b, b + e * each, each); r = 0; }
        for (size_t c; (c = 2 * r + 1) < e; r = c) {
            if (c + 1 < e && cmp(b + c * each, b + (c + 1) * each) < 0) c++;
            if (cmp(b + r * each, b + c * each) >= 0) break;
            swap(b + r * each, b + c * each, each);
        }
    }
}
void *bsearch(const void *key, const void *base, size_t n, size_t each, int (*cmp)(const void *, const void *))
{
    const char *b = base;
    while (n) {
        const char *m = b + n / 2 * each;
        int c = cmp(key, m);
        if (!c) return (void *)m;
        if (c > 0) { b = m + each; n -= n / 2 + 1; } else n /= 2;
    }
    return 0;
}

/* ── time ── */
static long long days(int y, int m, int d)          /* since 1 January 1970 */
{
    y -= m <= 2;
    long long era = y / 400;
    int yoe = (int)(y - era * 400), doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}
time_t time(time_t *t)
{
    hv_date d = hv_now();
    time_t v = days(d.year, d.month, d.day) * 86400 + d.hour * 3600 + d.minute * 60 + d.second;
    if (t) *t = v;
    return v;
}
clock_t clock(void) { return (clock_t)hv_ms(); }
struct tm *localtime(const time_t *t)
{
    static struct tm r;
    long long d = *t / 86400, z = d + 719468, era = z / 146097;
    int s = (int)(*t % 86400), doe = (int)(z - era * 146097);
    int yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    int day = doy - (153 * mp + 2) / 5 + 1, mon = mp < 10 ? mp + 3 : mp - 9, y = (int)(yoe + era * 400) + (mon <= 2);
    r.tm_sec = s % 60; r.tm_min = s / 60 % 60; r.tm_hour = s / 3600;
    r.tm_mday = day; r.tm_mon = mon - 1; r.tm_year = y - 1900;
    r.tm_wday = (int)((d + 4) % 7); r.tm_yday = (int)(d - days(y, 1, 1)); r.tm_isdst = 0;
    return &r;
}

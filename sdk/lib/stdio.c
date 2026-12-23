/* stdio.c -- stdio.h over the app's own files. A file is read whole when
   it is opened and written whole when it is closed or flushed: they live
   in one folder and are small, and the system's calls work that way. */
#include <haven.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <stdint.h>

struct hv_file {
    char  *buf;
    size_t len, cap, pos;
    int    write, append, dirty, err, eof, unget;
    int    log;                      /* stdout, stderr: lines to dmesg */
    char   name[48];
    struct hv_file *next;
};
static FILE g_in = { .unget = -1 }, g_out = { .log = 1, .unget = -1 }, g_err = { .log = 1, .unget = -1 };
FILE *const hv_stdin = &g_in, *const hv_stdout = &g_out, *const hv_stderr = &g_err;
static FILE *g_open;

static int room(FILE *f, size_t n)
{
    if (n <= f->cap) return 1;
    size_t c = f->cap ? f->cap * 2 : 256;
    if (c < n) c = n;
    char *b = realloc(f->buf, c);
    if (!b) { f->err = 1; return 0; }
    f->buf = b; f->cap = c;
    return 1;
}
/* An app has one folder. A program from elsewhere may put folders in front
   of its names: only the last part counts. */
const char *hv_base(const char *path)
{
    const char *b = path;
    for (; *path; path++) if (*path == '/' || *path == '\\') b = path + 1;
    return b;
}
FILE *fopen(const char *name, const char *mode)
{
    int plus = strchr(mode, '+') != 0;
    name = hv_base(name);
    int n = hv_file_size(name);
    if (n < 0 && mode[0] == 'r') { errno = ENOENT; return 0; }
    FILE *f = calloc(1, sizeof *f);
    if (!f) return 0;
    f->unget = -1;
    f->write = mode[0] != 'r' || plus;
    f->append = mode[0] == 'a';
    strlcpy(f->name, name, sizeof f->name);
    if (mode[0] != 'w' && n > 0) {
        if (!room(f, (size_t)n + 1) || hv_read(name, f->buf, (uint32_t)n + 1) != n) { free(f->buf); free(f); errno = EIO; return 0; }
        f->len = (size_t)n;
    }
    if (mode[0] == 'w') f->dirty = 1;                  /* an empty file, too */
    f->next = g_open; g_open = f;
    return f;
}
static void log_out(FILE *f, int all)
{
    size_t from = 0;
    for (size_t i = 0; i < f->len; i++)
        if (f->buf[i] == '\n') { f->buf[i] = 0; if (i > from) hv_sys->log(f->buf + from); from = i + 1; }
    if (all && from < f->len && room(f, f->len + 1)) { f->buf[f->len] = 0; hv_sys->log(f->buf + from); from = f->len; }
    memmove(f->buf, f->buf + from, f->len - from);
    f->len -= from; f->pos = f->len;
}
int fflush(FILE *f)
{
    if (!f) { for (f = g_open; f; f = f->next) fflush(f); return 0; }
    if (f->log) { if (f->len) log_out(f, 1); return 0; }
    if (f->write && f->dirty) {
        if (hv_write(f->name, f->buf ? f->buf : "", (uint32_t)f->len) != (int)f->len) { f->err = 1; errno = EIO; return EOF; }
        f->dirty = 0;
    }
    return 0;
}
int fclose(FILE *f)
{
    if (!f || f == stdin) return EOF;
    int r = fflush(f);
    if (f->log) return r;
    for (FILE **p = &g_open; *p; p = &(*p)->next) if (*p == f) { *p = f->next; break; }
    free(f->buf); free(f);
    return r;
}
void hv_stdio_end(void) { while (g_open) fclose(g_open); fflush(stdout); fflush(stderr); }

size_t fread(void *p, size_t each, size_t n, FILE *f)
{
    size_t want = each * n, got = 0;
    char *d = p;
    if (!want) return 0;
    if (f->unget >= 0) { *d++ = (char)f->unget; f->unget = -1; got = 1; }
    size_t have = f->pos < f->len ? f->len - f->pos : 0;
    size_t k = want - got < have ? want - got : have;
    memcpy(d, f->buf + f->pos, k);
    f->pos += k; got += k;
    if (got < want) f->eof = 1;
    return got / each;
}
size_t fwrite(const void *p, size_t each, size_t n, FILE *f)
{
    size_t k = each * n;
    if (!k) return 0;
    if (!f->write && !f->log) { f->err = 1; return 0; }
    if (f->append || f->log) f->pos = f->len;
    if (!room(f, f->pos + k + 1)) return 0;
    if (f->pos > f->len) memset(f->buf + f->len, 0, f->pos - f->len);
    memcpy(f->buf + f->pos, p, k);
    f->pos += k;
    if (f->pos > f->len) f->len = f->pos;
    f->dirty = 1;
    if (f->log && memchr(p, '\n', k)) log_out(f, 0);
    return n;
}
int fseek(FILE *f, long off, int whence)
{
    long at = off + (whence == SEEK_CUR ? (long)f->pos - (f->unget >= 0) : whence == SEEK_END ? (long)f->len : 0);
    if (at < 0) { errno = EINVAL; return -1; }
    f->pos = (size_t)at; f->eof = 0; f->unget = -1;
    return 0;
}
long ftell(FILE *f) { return (long)f->pos - (f->unget >= 0); }
void rewind(FILE *f) { fseek(f, 0, SEEK_SET); f->err = 0; }
int  fileno(FILE *f) { return f == stdin ? 0 : f == stdout ? 1 : f == stderr ? 2 : -1; }
int  feof(FILE *f) { return f->eof; }
int  ferror(FILE *f) { return f->err; }
void clearerr(FILE *f) { f->err = f->eof = 0; }
int  fgetc(FILE *f) { unsigned char c; return fread(&c, 1, 1, f) == 1 ? c : EOF; }
int  ungetc(int c, FILE *f) { if (c != EOF) { f->unget = (unsigned char)c; f->eof = 0; } return c; }
char *fgets(char *s, int n, FILE *f)
{
    int i = 0, c = 0;
    while (i < n - 1 && (c = fgetc(f)) != EOF) { s[i++] = (char)c; if (c == '\n') break; }
    if (n > 0) s[i] = 0;
    return i ? s : 0;
}
int fputc(int c, FILE *f) { char b = (char)c; return fwrite(&b, 1, 1, f) == 1 ? (unsigned char)c : EOF; }
int fputs(const char *s, FILE *f) { size_t n = strlen(s); return fwrite(s, 1, n, f) == n ? 0 : EOF; }
int putchar(int c) { return fputc(c, stdout); }
int puts(const char *s) { fputs(s, stdout); return fputc('\n', stdout); }
int remove(const char *name) { return hv_delete(hv_base(name)) < 0 ? -1 : 0; }
int rename(const char *from, const char *to)
{
    int n;
    void *b = hv_load(hv_base(from), &n);
    int bad = !b || hv_write(hv_base(to), b, (uint32_t)n) != n;
    free(b);
    return bad ? -1 : remove(from);
}
void perror(const char *s) { fprintf(stderr, "%s: %s\n", s, strerror(errno)); }
void *hv_load(const char *name, int *size)
{
    int n = hv_file_size(name);
    if (size) *size = n;
    if (n < 0) return 0;
    char *b = malloc((size_t)n + 1);
    if (!b) return 0;
    if (n && hv_read(name, b, (uint32_t)n + 1) != n) { free(b); return 0; }
    b[n] = 0;
    return b;
}

/* ── printf ───────────────────────────────────────────────────────── */
typedef struct { char *s; size_t n, at; } out_t;
static void put(out_t *o, char c) { if (o->at + 1 < o->n) o->s[o->at] = c; o->at++; }
static void field(out_t *o, const char *pre, int npre, const char *b, int nb, int zeros, int width, int left, int zpad)
{
    int pad = width - npre - zeros - nb;
    if (zpad && !left) { zeros += pad > 0 ? pad : 0; pad = 0; }
    if (!left) for (; pad > 0; pad--) put(o, ' ');
    for (int i = 0; i < npre; i++) put(o, pre[i]);
    for (; zeros > 0; zeros--) put(o, '0');
    for (int i = 0; i < nb; i++) put(o, b[i]);
    for (; pad > 0; pad--) put(o, ' ');
}
/* digits of v with prec places after the point, into b; its length */
static int fixed(char *b, double v, int prec)
{
    double r = 0.5;
    int n = 0, e = 0;
    if (prec > 40) prec = 40;
    for (int i = 0; i < prec; i++) r /= 10;
    v += r;
    double p = 1;
    while (v / p >= 10 && e < 300) { p *= 10; e++; }
    for (; e >= 0; e--, p /= 10) {
        int d = (int)(v / p);
        if (d > 9) d = 9;
        v -= d * p;
        if (n < 330) b[n++] = (char)('0' + d);
    }
    if (prec) {
        b[n++] = '.';
        for (int i = 0; i < prec; i++) { v *= 10; int d = (int)v; if (d > 9) d = 9; if (d < 0) d = 0; v -= d; b[n++] = (char)('0' + d); }
    }
    return n;
}
static int expo(char *b, double v, int prec, char ch, int *ex)
{
    int e = 0;
    if (v != 0) { while (v >= 10) { v /= 10; e++; } while (v < 1) { v *= 10; e--; } }
    double r = 0.5;
    for (int i = 0; i < prec; i++) r /= 10;
    if (v + r >= 10) { v /= 10; e++; }
    *ex = e;
    int n = fixed(b, v, prec), a = e < 0 ? -e : e;
    b[n++] = ch; b[n++] = e < 0 ? '-' : '+';
    if (a >= 100) b[n++] = (char)('0' + a / 100);
    b[n++] = (char)('0' + a / 10 % 10); b[n++] = (char)('0' + a % 10);
    return n;
}
int vsnprintf(char *s, size_t size, const char *fmt, va_list ap)
{
    out_t o = { s, size, 0 };
    char b[400];
    for (; *fmt; fmt++) {
        if (*fmt != '%') { put(&o, *fmt); continue; }
        int left = 0, zero = 0, plus = 0, space = 0, alt = 0, width = 0, prec = -1, lng = 0;
        for (fmt++;; fmt++) {
            if (*fmt == '-') left = 1; else if (*fmt == '0') zero = 1; else if (*fmt == '+') plus = 1;
            else if (*fmt == ' ') space = 1; else if (*fmt == '#') alt = 1; else break;
        }
        if (*fmt == '*') { width = va_arg(ap, int); if (width < 0) { left = 1; width = -width; } fmt++; }
        else while (isdigit((unsigned char)*fmt)) width = width * 10 + (*fmt++ - '0');
        if (*fmt == '.') {
            fmt++; prec = 0;
            if (*fmt == '*') { prec = va_arg(ap, int); fmt++; }
            else while (isdigit((unsigned char)*fmt)) prec = prec * 10 + (*fmt++ - '0');
        }
        for (;; fmt++) {
            if (*fmt == 'l') lng++;
            else if (*fmt == 'z' || *fmt == 't') lng = sizeof(size_t) == 8 ? 2 : 0;
            else if (*fmt == 'j') lng = 2;
            else if (*fmt == 'h') lng--;
            else break;
        }
        if (lng == 1) lng = sizeof(long) == 8 ? 2 : 0;
        char c = *fmt, pre[3]; int npre = 0;
        if (!c) break;
        switch (c) {
        case 'd': case 'i': case 'u': case 'x': case 'X': case 'o': case 'p': {
            unsigned long long v;
            unsigned base = c == 'x' || c == 'X' || c == 'p' ? 16 : c == 'o' ? 8 : 10;
            if (c == 'p') { v = (uintptr_t)va_arg(ap, void *); alt = 1; }
            else if (c == 'd' || c == 'i') {
                long long x = lng >= 2 ? va_arg(ap, long long) : va_arg(ap, int);
                if (lng == -1) x = (short)x;
                if (lng == -2) x = (signed char)x;
                if (x < 0) pre[npre++] = '-'; else if (plus) pre[npre++] = '+'; else if (space) pre[npre++] = ' ';
                v = x < 0 ? 0 - (unsigned long long)x : (unsigned long long)x;
            } else {
                v = lng >= 2 ? va_arg(ap, unsigned long long) : va_arg(ap, unsigned);
                if (lng == -1) v = (unsigned short)v;
                if (lng == -2) v = (unsigned char)v;
            }
            if (alt && base == 16 && v) { pre[npre++] = '0'; pre[npre++] = c == 'X' ? 'X' : 'x'; }
            if (alt && base == 8) pre[npre++] = '0';
            int n = 0; char t[24];
            while (v) { t[n++] = (c == 'X' ? "0123456789ABCDEF" : "0123456789abcdef")[v % base]; v /= base; }
            if (!n && prec != 0) t[n++] = '0';
            for (int i = 0; i < n; i++) b[i] = t[n - 1 - i];
            field(&o, pre, npre, b, n, prec > n ? prec - n : 0, width, left, zero && prec < 0);
            break;
        }
        case 'c': b[0] = (char)va_arg(ap, int); field(&o, 0, 0, b, 1, 0, width, left, 0); break;
        case 's': {
            const char *p = va_arg(ap, const char *);
            if (!p) p = "(null)";
            field(&o, 0, 0, p, (int)(prec >= 0 ? strnlen(p, (size_t)prec) : strlen(p)), 0, width, left, 0);
            break;
        }
        case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': {
            double v = va_arg(ap, double);
            int n, ex;
            if (v < 0 || (v == 0 && __builtin_signbit(v))) { pre[npre++] = '-'; v = -v; } else if (plus) pre[npre++] = '+'; else if (space) pre[npre++] = ' ';
            if (__builtin_isnan(v) || __builtin_isinf(v)) { field(&o, pre, npre, __builtin_isnan(v) ? "nan" : "inf", 3, 0, width, left, 0); break; }
            if (prec < 0) prec = 6;
            if (prec > 40) prec = 40;
            if ((c | 32) == 'f') n = fixed(b, v, prec);
            else if ((c | 32) == 'e') n = expo(b, v, prec, c, &ex);
            else {
                if (!prec) prec = 1;
                expo(b, v, prec - 1, 'e', &ex);
                int e = ex < -4 || ex >= prec;
                n = e ? expo(b, v, prec - 1, (char)(c - 2), &ex) : fixed(b, v, prec - 1 - ex);
                if (!alt) {                               /* the zeros at the end go */
                    int stop = e ? (int)((char *)memchr(b, c - 2, (size_t)n) - b) : n, k = stop;
                    if (memchr(b, '.', (size_t)stop)) { while (k && b[k - 1] == '0') k--; if (k && b[k - 1] == '.') k--; }
                    memmove(b + k, b + stop, (size_t)(n - stop));
                    n -= stop - k;
                }
            }
            field(&o, pre, npre, b, n, 0, width, left, zero);
            break;
        }
        case 'n': break;
        default: put(&o, c); break;                      /* %% too */
        }
    }
    if (size) s[o.at < size ? o.at : size - 1] = 0;
    return (int)o.at;
}
int vsprintf(char *s, const char *fmt, va_list ap) { return vsnprintf(s, 0x7FFFFFFF, fmt, ap); }
int snprintf(char *s, size_t n, const char *fmt, ...) { va_list ap; va_start(ap, fmt); int r = vsnprintf(s, n, fmt, ap); va_end(ap); return r; }
int sprintf(char *s, const char *fmt, ...) { va_list ap; va_start(ap, fmt); int r = vsprintf(s, fmt, ap); va_end(ap); return r; }
int vfprintf(FILE *f, const char *fmt, va_list ap)
{
    char small[256], *b = small;
    va_list again;
    va_copy(again, ap);
    int n = vsnprintf(small, sizeof small, fmt, ap);
    if (n >= (int)sizeof small && (b = malloc((size_t)n + 1))) vsnprintf(b, (size_t)n + 1, fmt, again);
    va_end(again);
    if (!b) return -1;
    fwrite(b, 1, (size_t)n, f);
    if (b != small) free(b);
    return n;
}
int vprintf(const char *fmt, va_list ap) { return vfprintf(stdout, fmt, ap); }
int fprintf(FILE *f, const char *fmt, ...) { va_list ap; va_start(ap, fmt); int r = vfprintf(f, fmt, ap); va_end(ap); return r; }
int printf(const char *fmt, ...) { va_list ap; va_start(ap, fmt); int r = vfprintf(stdout, fmt, ap); va_end(ap); return r; }
void hv_log(const char *fmt, ...)
{
    char b[200];
    va_list ap;
    va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    hv_sys->log(b);
}
void hv_textf(int x, int y, int size, int bold, uint32_t fg, uint32_t bg, const char *fmt, ...)
{
    char b[300];
    va_list ap;
    va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    hv_text(x, y, b, size, bold, fg, bg);
}

/* ── sscanf: %d %i %u %x %o %c %s %[..] %f %n, widths, * and l h ── */
int vsscanf(const char *s, const char *fmt, va_list ap)
{
    const char *start = s;
    int got = 0;
    for (; *fmt; fmt++) {
        if (isspace((unsigned char)*fmt)) { while (isspace((unsigned char)*s)) s++; continue; }
        if (*fmt != '%') { if (*s != *fmt) return got ? got : *s ? 0 : EOF; s++; continue; }
        int skip = 0, width = 0, lng = 0;
        if (*++fmt == '*') { skip = 1; fmt++; }
        while (isdigit((unsigned char)*fmt)) width = width * 10 + (*fmt++ - '0');
        for (;; fmt++) { if (*fmt == 'l') lng++; else if (*fmt == 'h') lng--; else if (*fmt == 'z') lng = sizeof(size_t) == 8 ? 2 : 0; else break; }
        if (*fmt == '%') { if (*s++ != '%') return got; continue; }
        if (*fmt == 'n') { if (!skip) *va_arg(ap, int *) = (int)(s - start); continue; }
        if (*fmt != 'c' && *fmt != '[') while (isspace((unsigned char)*s)) s++;
        if (!*s) return got ? got : EOF;
        if (*fmt == 'c') {
            if (!width) width = 1;
            char *d = skip ? 0 : va_arg(ap, char *);
            for (int i = 0; i < width; i++) { if (!*s) return got; if (d) d[i] = *s; s++; }
            got += !skip;
        } else if (*fmt == 's' || *fmt == '[') {
            char set[256]; int not = 0;
            memset(set, 0, sizeof set);
            if (*fmt == '[') {
                fmt++;
                if (*fmt == '^') { not = 1; fmt++; }
                for (int first = 1; *fmt && (first || *fmt != ']'); first = 0, fmt++) {
                    if (fmt[1] == '-' && fmt[2] && fmt[2] != ']') { for (int c = (unsigned char)*fmt; c <= (unsigned char)fmt[2]; c++) set[c] = 1; fmt += 2; }
                    else set[(unsigned char)*fmt] = 1;
                }
                if (!*fmt) return got;
            } else for (int c = 1; c < 256; c++) set[c] = !isspace(c);
            char *d = skip ? 0 : va_arg(ap, char *);
            int n = 0;
            for (; *s && (!width || n < width) && (set[(unsigned char)*s] != 0) != not; n++, s++) if (d) d[n] = *s;
            if (!n) return got;
            if (d) d[n] = 0;
            got += !skip;
        } else {
            char tmp[64]; int n = 0;
            if (!width || width > 63) width = 63;
            while (n < width && s[n]) { tmp[n] = s[n]; n++; }
            tmp[n] = 0;
            char *e;
            if (strchr("fegFEG", *fmt)) {
                double v = strtod(tmp, &e);
                if (e == tmp) return got;
                if (!skip) { if (lng > 0) *va_arg(ap, double *) = v; else *va_arg(ap, float *) = (float)v; }
            } else {
                int base = *fmt == 'x' || *fmt == 'X' || *fmt == 'p' ? 16 : *fmt == 'o' ? 8 : *fmt == 'i' ? 0 : 10;
                unsigned long long v = strtoull(tmp, &e, base);
                if (e == tmp) return got;
                if (!skip) {
                    if (lng >= 2) *va_arg(ap, long long *) = (long long)v;
                    else if (lng == 1) *va_arg(ap, long *) = (long)v;
                    else if (lng == -1) *va_arg(ap, short *) = (short)v;
                    else if (lng == -2) *va_arg(ap, char *) = (char)v;
                    else *va_arg(ap, int *) = (int)v;
                }
            }
            s += e - tmp;
            got += !skip;
        }
    }
    return got;
}
int sscanf(const char *s, const char *fmt, ...) { va_list ap; va_start(ap, fmt); int r = vsscanf(s, fmt, ap); va_end(ap); return r; }

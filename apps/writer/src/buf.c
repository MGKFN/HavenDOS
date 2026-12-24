/* buf.c -- see buf.h */
#include "buf.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

void sb_add(sb_t *b, const void *s, size_t n)
{
    if (b->bad) return;
    if (b->n + n + 1 > b->cap) {
        size_t c = b->cap ? b->cap * 2 : 256;
        while (c < b->n + n + 1) c *= 2;
        char *q = realloc(b->p, c);
        if (!q) { b->bad = 1; return; }
        b->p = q; b->cap = c;
    }
    if (n) memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
}
void sb_puts(sb_t *b, const char *s) { sb_add(b, s, strlen(s)); }
void sb_putc(sb_t *b, int c) { char x = (char)c; sb_add(b, &x, 1); }
void sb_printf(sb_t *b, const char *fmt, ...)
{
    char t[600];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(t, sizeof t, fmt, ap);
    va_end(ap);
    if (n > (int)sizeof t - 1) n = (int)sizeof t - 1;
    if (n > 0) sb_add(b, t, (size_t)n);
}
void sb_utf8(sb_t *b, uint32_t c)
{
    char o[4]; int n = 0;
    if (c < 0x80) o[n++] = (char)c;
    else if (c < 0x800) { o[n++] = (char)(0xC0 | c >> 6); o[n++] = (char)(0x80 | (c & 63)); }
    else if (c < 0x10000) { o[n++] = (char)(0xE0 | c >> 12); o[n++] = (char)(0x80 | (c >> 6 & 63)); o[n++] = (char)(0x80 | (c & 63)); }
    else { o[n++] = (char)(0xF0 | (c >> 18 & 7)); o[n++] = (char)(0x80 | (c >> 12 & 63)); o[n++] = (char)(0x80 | (c >> 6 & 63)); o[n++] = (char)(0x80 | (c & 63)); }
    sb_add(b, o, (size_t)n);
}
void sb_xml(sb_t *b, uint32_t c)
{
    if (c == '&') sb_puts(b, "&amp;");
    else if (c == '<') sb_puts(b, "&lt;");
    else if (c == '>') sb_puts(b, "&gt;");
    else if (c == '"') sb_puts(b, "&quot;");
    else if (c < 32 && c != '\t' && c != '\n') ;             /* XML has no way to say these */
    else sb_utf8(b, c);
}
void sb_xmls(sb_t *b, const char *s)
{
    const char *e = s + strlen(s);
    while (s < e) sb_xml(b, utf8_next(&s, e));
}
void sb_num(sb_t *b, double v, int dec)
{
    char t[40];
    int n = 0;
    if (v < 0) { sb_putc(b, '-'); v = -v; }
    double m = 1;
    for (int i = 0; i < dec; i++) m *= 10;
    unsigned long long u = (unsigned long long)(v * m + 0.5), f = u % (unsigned long long)m;
    sb_printf(b, "%llu", u / (unsigned long long)m);
    if (!f) return;
    for (int i = dec - 1; i >= 0; i--) { t[i] = (char)('0' + f % 10); f /= 10; }
    for (n = dec; n > 0 && t[n - 1] == '0'; n--) ;
    sb_putc(b, '.');
    sb_add(b, t, (size_t)n);
}
void sb_free(sb_t *b) { free(b->p); memset(b, 0, sizeof *b); }

uint32_t utf8_next(const char **pp, const char *end)
{
    const unsigned char *p = (const unsigned char *)*pp;
    long left = end - *pp;
    uint32_t c = p[0];
    int n = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
    if (n == 1) { ++*pp; return c; }
    if (!n || left < n) { ++*pp; return 0xFFFD; }
    c &= 0x7Fu >> n;
    for (int i = 1; i < n; i++) {
        if ((p[i] & 0xC0) != 0x80) { ++*pp; return 0xFFFD; }
        c = c << 6 | (p[i] & 63);
    }
    *pp += n;
    return c;
}
char latin1(uint32_t c)
{
    if (c < 256) return (char)c;
    if (c == 0x2018 || c == 0x2019) return '\'';
    if (c == 0x201C || c == 0x201D || c == 0x201E) return '"';
    if (c == 0x2013 || c == 0x2014 || c == 0x2011 || c == 0x2212) return '-';
    if (c == 0x2022) return (char)0xB7;
    return '?';
}
uint32_t to_upper(uint32_t c)
{
    if (c < 128) return c >= 'a' && c <= 'z' ? c - 32 : c;
    if ((c >= 0xE0 && c <= 0xFE && c != 0xF7) || (c >= 0x3B1 && c <= 0x3C9 && c != 0x3C2) || (c >= 0x430 && c <= 0x44F)) return c - 32;
    if (c == 0xFF) return 0x178;
    if (c >= 0x100 && c <= 0x17F && c != 0x131 && c != 0x138 && c != 0x149 && c != 0x17F)
        return (c >= 0x139 && c <= 0x148) || c >= 0x179 ? (c & 1 ? c : c - 1) : c & ~1u;
    if (c >= 0x450 && c <= 0x45F) return c - 80;
    return c;
}
uint32_t to_lower(uint32_t c)
{
    if (c < 128) return c >= 'A' && c <= 'Z' ? c + 32 : c;
    if ((c >= 0xC0 && c <= 0xDE && c != 0xD7) || (c >= 0x391 && c <= 0x3A9) || (c >= 0x410 && c <= 0x42F)) return c + 32;
    if (c >= 0x400 && c <= 0x40F) return c + 80;
    if (c >= 0x100 && c <= 0x17F && c != 0x130 && c != 0x138 && c != 0x149 && c != 0x178 && c != 0x17F)
        return (c >= 0x139 && c <= 0x148) || c >= 0x179 ? (c & 1 ? c + 1 : c) : c | 1u;
    return c;
}
int is_letter(uint32_t c)
{
    if (c < 128) return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
    return c >= 0xC0 && c != 0xD7 && c != 0xF7 && !(c >= 0x2000 && c < 0x2C00) && c != 0xFFFC && c != 0xFFFD;
}

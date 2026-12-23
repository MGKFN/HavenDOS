/* buf.h -- text and bytes that grow, and UTF-8. Shared by Writer and Sheets. */
#ifndef BUF_H
#define BUF_H
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>

typedef struct { char *p; size_t n, cap; int bad; } sb_t;       /* bad: memory ran out */
void sb_add(sb_t *b, const void *s, size_t n);
void sb_puts(sb_t *b, const char *s);
void sb_putc(sb_t *b, int c);
void sb_printf(sb_t *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void sb_utf8(sb_t *b, uint32_t c);
void sb_xml(sb_t *b, uint32_t c);                 /* one character, escaped for XML */
void sb_xmls(sb_t *b, const char *utf8);          /* a string, escaped */
void sb_num(sb_t *b, double v, int decimals);     /* no exponent, no zeros at the end */
void sb_free(sb_t *b);

/* the next character of p (before end), *p moves on; 0xFFFD for a bad byte */
uint32_t utf8_next(const char **p, const char *end);
/* a character as the system's one-byte text (Latin-1), '?' if it has none */
char latin1(uint32_t c);
uint32_t to_upper(uint32_t c), to_lower(uint32_t c);
int  is_letter(uint32_t c);                       /* letters and digits */
#endif

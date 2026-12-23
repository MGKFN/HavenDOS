/* xml.h -- a small XML reader. Every element knows where it stands in the
   text, so what Writer and Sheets do not understand is kept, letter for
   letter, and written back when the document is saved. */
#ifndef XML_H
#define XML_H
#include "buf.h"

typedef struct xn {
    const char *name; int nname;            /* 0: text */
    const char *s, *e;                      /* the whole element, <a ...>...</a>, or the text */
    const char *open_end;                   /* just after the start tag's > */
    struct xn *kid, *next, *up;
} xn_t;
typedef struct { xn_t *root; struct xblk *mem; const char *text; } xdoc_t;

int   xml_parse(xdoc_t *d, const char *text, size_t n);    /* text must stay; 0 if it is not XML */
void  xml_free(xdoc_t *d);
int   xml_is(const xn_t *x, const char *name);
xn_t *xml_kid(const xn_t *x, const char *name);            /* the first child called name (x may be 0) */
xn_t *xml_next(const xn_t *x, const char *name);           /* the next one after x */
/* an attribute: into out, without &...; 0 if there is none */
int   xml_attr(const xn_t *x, const char *name, char *out, int cap);
long  xml_int(const xn_t *x, const char *name, long none);
int   xml_has(const xn_t *x, const char *name);
/* on/off elements: <w:b/> and <w:b w:val="1"/> are on, "0" and "false" off */
int   xml_on(const xn_t *x);
/* the next character of element text, with &amp; and the like undone */
uint32_t xml_char(const char **p, const char *e);
void  xml_text(const xn_t *x, sb_t *out);                  /* all the text inside, UTF-8 */
void  xml_raw(const xn_t *x, sb_t *out);
#endif

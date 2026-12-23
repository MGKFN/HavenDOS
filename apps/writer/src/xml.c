/* xml.c -- see xml.h */
#include "xml.h"
#include <stdlib.h>
#include <string.h>

struct xblk { struct xblk *next; int n; xn_t x[256]; };
static xn_t *node(xdoc_t *d)
{
    if (!d->mem || d->mem->n == 256) {
        struct xblk *b = malloc(sizeof *b);
        if (!b) return 0;
        b->next = d->mem; b->n = 0; d->mem = b;
    }
    xn_t *x = &d->mem->x[d->mem->n++];
    memset(x, 0, sizeof *x);
    return x;
}
static int sp(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }
static const char *find(const char *p, const char *e, const char *what)
{
    size_t n = strlen(what);
    for (; p + n <= e; p++) if (*p == *what && !memcmp(p, what, n)) return p + n;
    return 0;
}
int xml_parse(xdoc_t *d, const char *t, size_t n)
{
    const char *p = t, *e = t + n;
    xn_t *up = 0, *last = 0;                 /* the open element, and its last child so far */
    int depth = 0;
    memset(d, 0, sizeof *d);
    d->text = t;
    while (p < e) {
        if (*p != '<') {
            const char *s = p;
            while (p < e && *p != '<') p++;
            if (!up) continue;
            xn_t *x = node(d);
            if (!x) goto bad;
            x->s = s; x->e = p; x->up = up;
            if (last) last->next = x; else up->kid = x;
            last = x;
            continue;
        }
        if (e - p > 3 && !memcmp(p, "<!--", 4)) { if (!(p = find(p, e, "-->"))) goto bad; continue; }
        if (e - p > 1 && p[1] == '?') { if (!(p = find(p, e, "?>"))) goto bad; continue; }
        if (e - p > 8 && !memcmp(p, "<![CDATA[", 9)) { if (!(p = find(p, e, "]]>"))) goto bad; continue; }
        if (e - p > 1 && p[1] == '!') { if (!(p = find(p, e, ">"))) goto bad; continue; }
        if (e - p > 1 && p[1] == '/') {
            const char *q = p + 2;
            if (!up || e - q <= up->nname || memcmp(q, up->name, (size_t)up->nname)) goto bad;
            while (q < e && *q != '>') q++;
            if (q == e) goto bad;
            p = q + 1;
            up->e = p;
            last = up; up = up->up; depth--;
            if (!up) return 1;               /* the root is closed: what follows does not matter */
            continue;
        }
        xn_t *x = node(d);
        if (!x || (!up && d->root)) goto bad;
        x->s = p; x->up = up;
        const char *q = p + 1;
        x->name = q;
        while (q < e && !sp(*q) && *q != '>' && *q != '/') q++;
        x->nname = (int)(q - x->name);
        if (!x->nname) goto bad;
        for (char quote = 0; q < e && (quote || *q != '>'); q++) if (quote) { if (*q == quote) quote = 0; } else if (*q == '"' || *q == '\'') quote = *q;
        if (q == e) goto bad;
        p = x->open_end = q + 1;
        if (!up) d->root = x;
        else if (last) last->next = x;
        else up->kid = x;
        if (q[-1] == '/') { x->e = p; last = x; if (!up) return 1; }
        else { if (++depth > 400) goto bad; up = x; last = 0; }
    }
bad:
    xml_free(d);
    return 0;
}
void xml_free(xdoc_t *d) { while (d->mem) { struct xblk *b = d->mem; d->mem = b->next; free(b); } memset(d, 0, sizeof *d); }
int xml_is(const xn_t *x, const char *name) { return x && x->nname && !strncmp(x->name, name, (size_t)x->nname) && !name[x->nname]; }
xn_t *xml_next(const xn_t *x, const char *name) { xn_t *k = x ? x->next : 0; while (k && !xml_is(k, name)) k = k->next; return k; }
xn_t *xml_kid(const xn_t *x, const char *name) { xn_t *k = x ? x->kid : 0; while (k && !xml_is(k, name)) k = k->next; return k; }

static const char *attr(const xn_t *x, const char *name, const char **end)
{
    if (!x || !x->nname) return 0;
    const char *p = x->name + x->nname, *e = x->open_end;
    size_t n = strlen(name);
    while (p < e) {
        while (p < e && sp(*p)) p++;
        const char *a = p;
        while (p < e && *p != '=' && *p != '>') p++;
        const char *ae = p;
        while (ae > a && sp(ae[-1])) ae--;
        while (p < e && *p != '"' && *p != '\'') { if (*p == '>') return 0; p++; }
        if (p >= e) return 0;
        char q = *p++;
        const char *v = p;
        while (p < e && *p != q) p++;
        if ((size_t)(ae - a) == n && !memcmp(a, name, n)) { *end = p; return v; }
        p++;
    }
    return 0;
}
uint32_t xml_char(const char **pp, const char *e)
{
    const char *p = *pp;
    if (*p != '&') return utf8_next(pp, e);
    static const struct { const char *s; char c; } ent[] = { { "&amp;", '&' }, { "&lt;", '<' }, { "&gt;", '>' }, { "&quot;", '"' }, { "&apos;", '\'' } };
    for (int i = 0; i < 5; i++) { size_t n = strlen(ent[i].s); if ((size_t)(e - p) >= n && !memcmp(p, ent[i].s, n)) { *pp = p + n; return (uint32_t)ent[i].c; } }
    if (e - p > 3 && p[1] == '#') {
        char *q;
        uint32_t c = (uint32_t)(p[2] == 'x' ? strtoul(p + 3, &q, 16) : strtoul(p + 2, &q, 10));
        if (q < e && *q == ';' && c && c < 0x110000) { *pp = q + 1; return c; }
    }
    ++*pp;
    return '&';
}
int xml_attr(const xn_t *x, const char *name, char *out, int cap)
{
    const char *e = 0, *v = attr(x, name, &e);
    sb_t b = { 0 };
    out[0] = 0;
    if (!v) return 0;
    while (v < e) sb_utf8(&b, xml_char(&v, e));
    if (b.p) strlcpy(out, b.p, (size_t)cap);
    sb_free(&b);
    return 1;
}
int xml_has(const xn_t *x, const char *name) { const char *e; return attr(x, name, &e) != 0; }
long xml_int(const xn_t *x, const char *name, long none)
{
    const char *e, *v = attr(x, name, &e);
    char *q;
    if (!v) return none;
    double d = strtod(v, &q);                    /* some programs write "240.0" */
    if (q == v || d != d) return none;
    /* no size in a real file comes near this; past it, sums of sizes overflow */
    return d > 5e7 ? 50000000 : d < -5e7 ? -50000000 : (long)d;
}
int xml_on(const xn_t *x)
{
    char v[8];
    if (!x) return 0;
    if (!xml_attr(x, "w:val", v, sizeof v) && !xml_attr(x, "val", v, sizeof v)) return 1;
    return strcmp(v, "0") && strcmp(v, "false") && strcmp(v, "off") && strcmp(v, "none");
}
void xml_text(const xn_t *x, sb_t *o)
{
    if (!x) return;
    if (!x->nname) { const char *p = x->s; while (p < x->e) sb_utf8(o, xml_char(&p, x->e)); return; }
    for (xn_t *k = x->kid; k; k = k->next) xml_text(k, o);
}
void xml_raw(const xn_t *x, sb_t *o) { sb_add(o, x->s, (size_t)(x->e - x->s)); }

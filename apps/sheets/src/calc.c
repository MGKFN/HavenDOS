/* calc.c -- formulas: reading them, and working them out.

   A formula is kept as text, in English with commas, as Excel's files have
   it; its tree is made when it is first needed and again after rows, sheets
   or names changed. Working one out asks for the cells it uses, which works
   those out first. That goes only so many deep: then what was going on is
   dropped, and the cell that was needed is done first (form_val). */
#include "book.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <haven.h>

#define DEEP 100
enum { N_NUM, N_STR, N_BOOL, N_ERR, N_REF, N_FN, N_BIN, N_NEG, N_PCT, N_MISS, N_ARR };
typedef struct node {
    uint8_t op, n; int16_t fn;                             /* fn: also the sign of N_BIN */
    int16_t rows, cols;                                    /* N_ARR */
    union { double num; const char *s; val_t v; };
    struct node *k[];
} node_t;
typedef struct { int sh, r, c, arr; } ctx_t;

static uint32_t g_epoch = 1, g_gen = 1;
static int g_depth, g_abort;
typedef struct { form_t *f; int sh, r, c; } job_t;
static job_t g_need;
enum { S_NEW, S_BUSY, S_WAIT, S_DONE };

const char *err_text(int e) { static const char *const t[] = { "", "#NULL!", "#DIV/0!", "#VALUE!", "#REF!", "#NAME?", "#NUM!", "#N/A", "#LOOP!" }; return t[e < 1 || e > 8 ? 0 : e]; }

/* ── memory: one for trees, one for what lasts a formula ── */
typedef struct chunk { struct chunk *next; size_t cap, n; double d[]; } chunk_t;
static chunk_t *g_tree, *g_tmp;
static void *take(chunk_t **c, size_t n)
{
    n = (n + 7) & ~(size_t)7;
    if (!*c || (*c)->n + n > (*c)->cap) {
        size_t cap = n > 65536 - 64 ? n : 65536 - 64;
        chunk_t *k = malloc(sizeof *k + cap);
        if (!k) { g_nomem = 1; return 0; }
        k->next = *c; k->cap = cap; k->n = 0; *c = k;
    }
    void *p = (char *)(*c)->d + (*c)->n;
    (*c)->n += n;
    memset(p, 0, n);
    return p;
}
typedef struct { chunk_t *c; size_t n; } mark_t;
static mark_t mark(void) { mark_t m = { g_tmp, g_tmp ? g_tmp->n : 0 }; return m; }
static void release(mark_t m) { while (g_tmp && g_tmp != m.c && g_tmp->next) { chunk_t *k = g_tmp->next; free(g_tmp); g_tmp = k; } if (g_tmp) g_tmp->n = g_tmp == m.c ? m.n : 0; }
static const char *tstr(const char *s, size_t n) { char *p = take(&g_tmp, n + 1); if (!p) return ""; memcpy(p, s, n); return p; }
void calc_dirty(void) { g_epoch++; }
void calc_regen(void) { g_epoch++; g_gen++; while (g_tree) { chunk_t *k = g_tree->next; free(g_tree); g_tree = k; } }

/* ── the functions: name, how many arguments, kind, what it takes ── */
#define NEW 1      /* _xlfn. in the file */
#define SC  2      /* takes single values */
#define LZ  4      /* works its arguments out itself */
#define TB  8      /* its arguments are tables */
#define FUNCS \
F(SUM, 1, 99, 0, "number, ...") F(AVERAGE, 1, 99, 0, "number, ...") F(COUNT, 1, 99, 0, "value, ...") F(COUNTA, 1, 99, 0, "value, ...") F(MIN, 1, 99, 0, "number, ...") F(MAX, 1, 99, 0, "number, ...") \
F(IF, 2, 3, LZ, "test, then, otherwise") F(IFERROR, 2, 2, LZ, "value, if_error") F(IFNA, 2, 2, LZ | NEW, "value, if_na") F(IFS, 2, 99, LZ | NEW, "test, then, ...") F(SWITCH, 3, 99, LZ | NEW, "value, case, then, ..., otherwise") F(CHOOSE, 2, 99, LZ, "number, first, second, ...") \
F(AND, 1, 99, 0, "test, ...") F(OR, 1, 99, 0, "test, ...") F(XOR, 1, 99, NEW, "test, ...") F(NOT, 1, 1, SC, "test") F(TRUE, 0, 0, SC, "") F(FALSE, 0, 0, SC, "") \
F(SUMIF, 2, 3, 0, "where, what, numbers") F(COUNTIF, 2, 2, 0, "where, what") F(AVERAGEIF, 2, 3, 0, "where, what, numbers") F(SUMIFS, 3, 99, 0, "numbers, where, what, ...") F(COUNTIFS, 2, 99, 0, "where, what, ...") F(AVERAGEIFS, 3, 99, 0, "numbers, where, what, ...") F(MINIFS, 3, 99, NEW, "numbers, where, what, ...") F(MAXIFS, 3, 99, NEW, "numbers, where, what, ...") \
F(PRODUCT, 1, 99, 0, "number, ...") F(SUMPRODUCT, 1, 99, TB, "table, ...") F(SUMSQ, 1, 99, 0, "number, ...") F(COUNTBLANK, 1, 1, 0, "where") F(SUBTOTAL, 2, 99, 0, "kind, where") F(AVERAGEA, 1, 99, 0, "value, ...") \
F(MEDIAN, 1, 99, 0, "number, ...") F(MODE, 1, 99, 0, "number, ...") F(LARGE, 2, 2, 0, "numbers, k") F(SMALL, 2, 2, 0, "numbers, k") F(RANK, 2, 3, 0, "number, numbers, up") F(STDEV, 1, 99, 0, "number, ...") F(STDEVP, 1, 99, 0, "number, ...") F(VAR, 1, 99, 0, "number, ...") F(VARP, 1, 99, 0, "number, ...") \
F(PERCENTILE, 2, 2, 0, "numbers, part") F(QUARTILE, 2, 2, 0, "numbers, quarter") F(CORREL, 2, 2, 0, "y, x") F(SLOPE, 2, 2, 0, "y, x") F(INTERCEPT, 2, 2, 0, "y, x") F(GEOMEAN, 1, 99, 0, "number, ...") F(FREQUENCY, 9, 9, 0, "") \
F(ABS, 1, 1, SC, "number") F(SIGN, 1, 1, SC, "number") F(SQRT, 1, 1, SC, "number") F(POWER, 2, 2, SC, "number, power") F(EXP, 1, 1, SC, "number") F(LN, 1, 1, SC, "number") F(LOG, 1, 2, SC, "number, base") F(LOG10, 1, 1, SC, "number") F(MOD, 2, 2, SC, "number, by") F(QUOTIENT, 2, 2, SC, "number, by") \
F(INT, 1, 1, SC, "number") F(TRUNC, 1, 2, SC, "number, decimals") F(ROUND, 2, 2, SC, "number, decimals") F(ROUNDUP, 2, 2, SC, "number, decimals") F(ROUNDDOWN, 2, 2, SC, "number, decimals") F(MROUND, 2, 2, SC, "number, to") F(CEILING, 1, 2, SC, "number, to") F(FLOOR, 1, 2, SC, "number, to") F(EVEN, 1, 1, SC, "number") F(ODD, 1, 1, SC, "number") \
F(PI, 0, 0, SC, "") F(RAND, 0, 0, SC, "") F(RANDBETWEEN, 2, 2, SC, "lowest, highest") F(SIN, 1, 1, SC, "angle") F(COS, 1, 1, SC, "angle") F(TAN, 1, 1, SC, "angle") F(ASIN, 1, 1, SC, "number") F(ACOS, 1, 1, SC, "number") F(ATAN, 1, 1, SC, "number") F(ATAN2, 2, 2, SC, "x, y") F(SINH, 1, 1, SC, "number") F(COSH, 1, 1, SC, "number") F(TANH, 1, 1, SC, "number") F(DEGREES, 1, 1, SC, "angle") F(RADIANS, 1, 1, SC, "degrees") \
F(FACT, 1, 1, SC, "number") F(COMBIN, 2, 2, SC, "from, take") F(PERMUT, 2, 2, SC, "from, take") F(GCD, 1, 99, 0, "number, ...") F(LCM, 1, 99, 0, "number, ...") \
F(VLOOKUP, 3, 4, 0, "what, table, column, about") F(HLOOKUP, 3, 4, 0, "what, table, row, about") F(LOOKUP, 2, 3, 0, "what, where, results") F(XLOOKUP, 3, 6, NEW, "what, where, results, if_none") F(MATCH, 2, 3, 0, "what, where, kind") F(INDEX, 2, 3, 0, "table, row, column") F(OFFSET, 3, 5, 0, "cell, down, right, height, width") F(INDIRECT, 1, 2, 0, "text") \
F(ROW, 0, 1, 0, "cell") F(COLUMN, 0, 1, 0, "cell") F(ROWS, 1, 1, 0, "table") F(COLUMNS, 1, 1, 0, "table") F(ADDRESS, 2, 5, SC, "row, column, kind") F(TRANSPOSE, 1, 1, TB, "table") \
F(LEN, 1, 1, SC, "text") F(LEFT, 1, 2, SC, "text, letters") F(RIGHT, 1, 2, SC, "text, letters") F(MID, 3, 3, SC, "text, from, letters") F(UPPER, 1, 1, SC, "text") F(LOWER, 1, 1, SC, "text") F(PROPER, 1, 1, SC, "text") F(TRIM, 1, 1, SC, "text") F(CLEAN, 1, 1, SC, "text") F(CONCATENATE, 1, 99, SC, "text, ...") F(CONCAT, 1, 99, NEW, "text, ...") F(TEXTJOIN, 3, 99, NEW, "between, skip_empty, text, ...") \
F(FIND, 2, 3, SC, "what, text, from") F(SEARCH, 2, 3, SC, "what, text, from") F(SUBSTITUTE, 3, 4, SC, "text, what, by, which") F(REPLACE, 4, 4, SC, "text, from, letters, by") F(REPT, 2, 2, SC, "text, times") F(TEXT, 2, 2, SC, "value, format") F(VALUE, 1, 1, SC, "text") F(EXACT, 2, 2, SC, "text, text") F(CHAR, 1, 1, SC, "number") F(CODE, 1, 1, SC, "text") F(T, 1, 1, SC, "value") F(N, 1, 1, SC, "value") F(FIXED, 1, 3, SC, "number, decimals") \
F(TODAY, 0, 0, SC, "") F(NOW, 0, 0, SC, "") F(DATE, 3, 3, SC, "year, month, day") F(TIME, 3, 3, SC, "hour, minute, second") F(YEAR, 1, 1, SC, "date") F(MONTH, 1, 1, SC, "date") F(DAY, 1, 1, SC, "date") F(HOUR, 1, 1, SC, "time") F(MINUTE, 1, 1, SC, "time") F(SECOND, 1, 1, SC, "time") F(WEEKDAY, 1, 2, SC, "date, kind") F(WEEKNUM, 1, 2, SC, "date, kind") F(ISOWEEKNUM, 1, 1, SC | NEW, "date") \
F(EDATE, 2, 2, SC, "date, months") F(EOMONTH, 2, 2, SC, "date, months") F(DATEDIF, 3, 3, SC, "from, to, \"y\"") F(DAYS, 2, 2, SC | NEW, "to, from") F(DATEVALUE, 1, 1, SC, "text") F(TIMEVALUE, 1, 1, SC, "text") F(NETWORKDAYS, 2, 3, 0, "from, to, holidays") F(WORKDAY, 2, 3, 0, "from, days, holidays") \
F(ISBLANK, 1, 1, SC, "value") F(ISNUMBER, 1, 1, SC, "value") F(ISTEXT, 1, 1, SC, "value") F(ISNONTEXT, 1, 1, SC, "value") F(ISERROR, 1, 1, SC, "value") F(ISERR, 1, 1, SC, "value") F(ISNA, 1, 1, SC, "value") F(ISLOGICAL, 1, 1, SC, "value") F(ISEVEN, 1, 1, SC, "number") F(ISODD, 1, 1, SC, "number") F(ISFORMULA, 1, 1, NEW, "cell") F(NA, 0, 0, SC, "") \
F(PMT, 3, 5, SC, "rate, times, now, later, begin") F(PV, 3, 5, SC, "rate, times, payment, later, begin") F(FV, 3, 5, SC, "rate, times, payment, now, begin") F(NPER, 3, 5, SC, "rate, payment, now, later, begin") F(NPV, 2, 99, 0, "rate, number, ...")
#define F(n, a, b, f, h) FN_##n,
enum { FUNCS FN_COUNT_ };
#undef F
#define F(n, a, b, f, h) { #n, a, b, f, h },
static const struct { const char *name; uint8_t lo, hi, fl; const char *help; } FN[] = { FUNCS };
#undef F
/* other names for the same: the newer ones with a point, and Dutch, for typing only (fl 0) */
static const struct { const char *name; int16_t fn; uint8_t file; } ALSO[] = {
    { "STDEV.S", FN_STDEV, 1 }, { "STDEV.P", FN_STDEVP, 1 }, { "VAR.S", FN_VAR, 1 }, { "VAR.P", FN_VARP, 1 }, { "RANK.EQ", FN_RANK, 1 }, { "MODE.SNGL", FN_MODE, 1 }, { "PERCENTILE.INC", FN_PERCENTILE, 1 }, { "QUARTILE.INC", FN_QUARTILE, 1 },
    { "CEILING.MATH", FN_CEILING, 1 }, { "FLOOR.MATH", FN_FLOOR, 1 },
    { "SOM", FN_SUM, 0 }, { "GEMIDDELDE", FN_AVERAGE, 0 }, { "ALS", FN_IF, 0 }, { "AANTAL", FN_COUNT, 0 }, { "AANTALARG", FN_COUNTA, 0 }, { "AANTAL.ALS", FN_COUNTIF, 0 }, { "SOM.ALS", FN_SUMIF, 0 }, { "GEMIDDELDE.ALS", FN_AVERAGEIF, 0 },
    { "SOMMEN.ALS", FN_SUMIFS, 0 }, { "AANTALLEN.ALS", FN_COUNTIFS, 0 }, { "VERT.ZOEKEN", FN_VLOOKUP, 0 }, { "HORIZ.ZOEKEN", FN_HLOOKUP, 0 }, { "X.ZOEKEN", FN_XLOOKUP, 0 }, { "ZOEKEN", FN_LOOKUP, 0 }, { "VERGELIJKEN", FN_MATCH, 0 }, { "ALS.FOUT", FN_IFERROR, 0 }, { "AFRONDEN", FN_ROUND, 0 },
    { "AFRONDEN.BOVEN", FN_CEILING, 0 }, { "AFRONDEN.BENEDEN", FN_FLOOR, 0 }, { "EN", FN_AND, 0 }, { "OF", FN_OR, 0 }, { "NIET", FN_NOT, 0 }, { "WAAR", FN_TRUE, 0 }, { "ONWAAR", FN_FALSE, 0 }, { "VANDAAG", FN_TODAY, 0 }, { "NU", FN_NOW, 0 }, { "DATUM", FN_DATE, 0 }, { "JAAR", FN_YEAR, 0 }, { "MAAND", FN_MONTH, 0 },
    { "DAG", FN_DAY, 0 }, { "UUR", FN_HOUR, 0 }, { "MINUUT", FN_MINUTE, 0 }, { "WEEKDAG", FN_WEEKDAY, 0 }, { "WORTEL", FN_SQRT, 0 }, { "MACHT", FN_POWER, 0 }, { "REST", FN_MOD, 0 }, { "INTEGER", FN_INT, 0 }, { "GEHEEL", FN_TRUNC, 0 }, { "GROOTSTE", FN_LARGE, 0 }, { "KLEINSTE", FN_SMALL, 0 }, { "RANG", FN_RANK, 0 },
    { "MEDIAAN", FN_MEDIAN, 0 }, { "MODUS", FN_MODE, 0 }, { "STDEV.W", FN_STDEV, 0 }, { "LINKS", FN_LEFT, 0 }, { "RECHTS", FN_RIGHT, 0 }, { "DEEL", FN_MID, 0 }, { "LENGTE", FN_LEN, 0 }, { "HOOFDLETTERS", FN_UPPER, 0 }, { "KLEINE.LETTERS", FN_LOWER, 0 }, { "BEGINLETTERS", FN_PROPER, 0 }, { "SPATIES.WISSEN", FN_TRIM, 0 },
    { "TEKST.SAMENVOEGEN", FN_CONCATENATE, 0 }, { "TEKST", FN_TEXT, 0 }, { "WAARDE", FN_VALUE, 0 }, { "ASELECT", FN_RAND, 0 }, { "ASELECTTUSSEN", FN_RANDBETWEEN, 0 }, { "SOMPRODUCT", FN_SUMPRODUCT, 0 }, { "SUBTOTAAL", FN_SUBTOTAL, 0 }, { "KIEZEN", FN_CHOOSE, 0 }, { "RIJ", FN_ROW, 0 }, { "KOLOM", FN_COLUMN, 0 }, { "ZELFDE.DAG", FN_EDATE, 0 },
    { "LAATSTE.DAG", FN_EOMONTH, 0 }, { "DATUMVERSCHIL", FN_DATEDIF, 0 }, { "BET", FN_PMT, 0 }, { "HW", FN_PV, 0 }, { "TW", FN_FV, 0 }, { "GRADEN", FN_DEGREES, 0 }, { "RADIALEN", FN_RADIANS, 0 }, { "FACULTEIT", FN_FACT, 0 }, { "ISLEEG", FN_ISBLANK, 0 }, { "ISGETAL", FN_ISNUMBER, 0 }, { "ISTEKST", FN_ISTEXT, 0 }, { "ISFOUT", FN_ISERROR, 0 } };
static int same(const char *a, const char *b, size_t n) { return strlen(a) == n && !strncasecmp(a, b, n); }
static int fn_find(const char *s, size_t n, const char **name, int *isnew)
{
    if (n > 6 && !strncasecmp(s, "_xlfn.", 6)) { s += 6; n -= 6; }
    for (int i = 0; i < FN_COUNT_; i++) if (FN[i].lo < 9 && same(FN[i].name, s, n)) { *name = FN[i].name; *isnew = FN[i].fl & NEW; return i; }
    for (unsigned i = 0; i < sizeof ALSO / sizeof *ALSO; i++) if (same(ALSO[i].name, s, n)) { *name = ALSO[i].file ? ALSO[i].name : FN[ALSO[i].fn].name; *isnew = ALSO[i].file ? 1 : FN[ALSO[i].fn].fl & NEW; return ALSO[i].fn; }
    return -1;
}
const char *fn_help(const char *s, size_t n)
{
    static char b[120];
    const char *nm; int w, f = fn_find(s, n, &nm, &w);
    if (f < 0) return 0;
    snprintf(b, sizeof b, "%s(%s)", nm, FN[f].help);
    return b;
}
const char *fn_begins(const char *s, size_t n, int k)
{
    for (int i = 0; i < FN_COUNT_; i++) if (FN[i].lo < 9 && strlen(FN[i].name) > n && !strncasecmp(FN[i].name, s, n) && !k--) return FN[i].name;
    return 0;
}

/* ── the pieces of a formula ── */
void ref_name(sb_t *o, int r, int c)
{
    char b[8]; int n = 0;
    if (c >= 0) { for (int k = c + 1; k; k = (k - 1) / 26) b[n++] = (char)('A' + (k - 1) % 26); while (n) sb_putc(o, b[--n]); }
    if (r >= 0) sb_printf(o, "%d", r + 1);
}
static int col_read(const char *s, int *c) { int n = 0, v = 0; while (n < 4 && (s[n] | 32) >= 'a' && (s[n] | 32) <= 'z') { v = v * 26 + (s[n] | 32) - 'a' + 1; n++; } if (n > 3 || !n || v > MAXC) return 0; *c = v - 1; return n; }
static int row_read(const char *s, int *r) { int n = 0; long v = 0; while (n < 8 && s[n] >= '0' && s[n] <= '9') v = v * 10 + s[n++] - '0'; if (!n || n > 7 || v < 1 || v > MAXR) return 0; *r = (int)v - 1; return n; }
int ref_read(const char *s, int *r, int *c) { int a = col_read(s, c), b = a ? row_read(s + a, r) : 0; return b ? a + b : 0; }

enum { T_END, T_NUM, T_STR, T_OP, T_REF, T_NAME, T_ERR, T_BAD };
typedef struct {
    int t; const char *a, *b;
    int op; double num;                                     /* op: < is '<', <= 'l', >= 'g', <> 'n' */
    const char *sa, *sb;                                    /* the sheet's name with its ! ; 0 without */
    int r0, c0, r1, c1, kind;                               /* kind 0 a cell, 1 A1:B2, 2 A:B, 3 1:2 */
    uint8_t abs;                                            /* the $: 1 c0, 2 r0, 4 c1, 8 r1 */
} tok_t;
static int idch(int c) { c &= 255; return (c >= '0' && c <= '9') || ((c | 32) >= 'a' && (c | 32) <= 'z') || c == '_' || c == '.' || c >= 0x80; }
static int cellref(const char *p, int *r, int *c, int *abs) { const char *s = p; int n; *abs = 0; if (*s == '$') { s++; *abs = 1; } if (!(n = col_read(s, c))) return 0; s += n; if (*s == '$') { s++; *abs |= 2; } if (!(n = row_read(s, r))) return 0; s += n; return (int)(s - p); }
static void lex(const char **pp, tok_t *t)
{
    const char *p = *pp;
    memset(t, 0, sizeof *t);
    while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t') p++;
    t->a = p;
    if (!*p) { t->t = T_END; t->b = p; *pp = p; return; }
    if (*p == '"') { p++; while (*p && (*p != '"' || p[1] == '"')) p += *p == '"' ? 2 : 1; t->t = *p ? T_STR : T_BAD; if (*p) p++; goto out; }
    if (*p == '#') { static const char *const e[] = { "#NULL!", "#DIV/0!", "#VALUE!", "#REF!", "#NAME?", "#NUM!", "#N/A" }; for (int i = 0; i < 7; i++) if (!strncasecmp(p, e[i], strlen(e[i]))) { t->t = T_ERR; t->num = i + 1; p += strlen(e[i]); goto out; } t->t = T_BAD; p++; goto out; }
    const char *q = p;
    if (*p == '\'') { q++; while (*q && (*q != '\'' || q[1] == '\'')) q += *q == '\'' ? 2 : 1; if (*q != '\'' || q[1] != '!') { t->t = T_BAD; p = *q ? q + 1 : q; goto out; } q++; }
    else while (idch(*q)) q++;
    if (*q == '!' && q > p) { t->sa = p; t->sb = q + 1; p = q + 1; if (!strncmp(p, "#REF!", 5)) { t->t = T_ERR; t->num = E_REF; p += 5; goto out; } }
    {
        int a, a2 = 0, n = cellref(p, &t->r0, &t->c0, &a), m;
        if (n && !idch(p[n]) && p[n] != '(' && p[n] != '!') {
            t->t = T_REF; t->kind = 0; t->r1 = t->r0; t->c1 = t->c0; t->abs = (uint8_t)a;
            p += n;
            if (*p == ':' && (m = cellref(p + 1, &t->r1, &t->c1, &a2)) && !idch(p[1 + m]) && p[1 + m] != '(') { t->kind = 1; t->abs |= (uint8_t)(a2 << 2); p += 1 + m; }
            goto out;
        }
        const char *s = p;
        if (*s == '$') { s++; t->abs = 1; }
        if ((n = col_read(s, &t->c0))) {
            s += n;
            if (*s == ':') { s++; if (*s == '$') { s++; t->abs |= 4; } if ((n = col_read(s, &t->c1)) && !idch(s[n]) && s[n] != '(') { t->t = T_REF; t->kind = 2; t->r0 = 0; t->r1 = MAXR - 1; p = s + n; goto out; } }
        }
        s = p; t->abs = 0;
        if (*s == '$') { s++; t->abs = 2; }
        if ((n = row_read(s, &t->r0))) {
            s += n;
            if (*s == ':') { s++; if (*s == '$') { s++; t->abs |= 8; } if ((n = row_read(s, &t->r1)) && !idch(s[n])) { t->t = T_REF; t->kind = 3; t->c0 = 0; t->c1 = MAXC - 1; p = s + n; goto out; } }
        }
        t->abs = 0;
    }
    if (t->sa) { if (idch(*p) || *p == '\\') { while (idch(*p)) p++; t->t = T_NAME; } else t->t = T_BAD; goto out; }
    if ((*p >= '0' && *p <= '9') || (*p == '.' && p[1] >= '0' && p[1] <= '9')) { char *e; t->num = strtod(p, &e); p = e; t->t = idch(*p) ? T_BAD : T_NUM; goto out; }
    if (idch(*p) || *p == '\\') { while (idch(*p) || *p == '\\' || *p == '?') p++; t->t = T_NAME; goto out; }
    t->t = T_OP; t->op = *p;
    if (*p == '<' && p[1] == '=') { t->op = 'l'; p++; } else if (*p == '>' && p[1] == '=') { t->op = 'g'; p++; } else if (*p == '<' && p[1] == '>') { t->op = 'n'; p++; }
    else if (!strchr("+-*/^&=<>%(),;{}:", *p)) t->t = T_BAD;
    p++;
out:
    t->b = p; *pp = p;
}
static int sheet_of(const tok_t *t, int own)
{
    char b[200]; int n = 0;
    if (!t->sa) return own;
    const char *s = t->sa, *e = t->sb - 1;
    if (*s == '\'') { s++; e--; }
    while (s < e && n < 199) { b[n++] = *s; s += *s == '\'' ? 2 : 1; }
    return sheet_find(B, b, (size_t)n);
}
static void ref_out(const tok_t *t, sb_t *o)
{
    if (t->sa) sb_add(o, t->sa, (size_t)(t->sb - t->sa));
    for (int i = 0; i < (t->kind ? 2 : 1); i++) {
        if (i) sb_putc(o, ':');
        int a = t->abs >> (2 * i), r = i ? t->r1 : t->r0, c = i ? t->c1 : t->c0;
        if (t->kind != 3) { if (a & 1) sb_putc(o, '$'); ref_name(o, -1, c); }
        if (t->kind != 2) { if (a & 2) sb_putc(o, '$'); ref_name(o, r, -1); }
    }
}

/* ── the tree ── */
typedef struct { const char *p; tok_t t; int own, bad, foreign, deep; } ps_t;
static node_t *expr(ps_t *s, int level);
static node_t *mk(int op, int n) { node_t *x = take(&g_tree, sizeof *x + sizeof(node_t *) * (size_t)n); if (x) { x->op = (uint8_t)op; x->n = (uint8_t)n; } return x; }
static void next(ps_t *s) { lex(&s->p, &s->t); if (s->t.t == T_BAD) s->bad = 1; }
static node_t *name_node(ps_t *s, const char *a, size_t n, int sh)
{
    int best = -1;
    for (int i = 0; i < B->nnm; i++) if (same(B->nm[i].name, a, n) && (B->nm[i].sheet == sh || (B->nm[i].sheet < 0 && best < 0))) { best = i; if (B->nm[i].sheet == sh) break; }
    if (best < 0) { node_t *x = mk(N_ERR, 0); if (x) x->num = E_NAME; s->foreign = 1; return x; }
    if (s->deep > 20) { s->bad = 1; return 0; }
    ps_t in = { B->nm[best].src, { 0 }, s->own, 0, 0, s->deep + 10 };
    next(&in);
    node_t *x = expr(&in, 0);
    if (in.bad || in.t.t != T_END) { s->foreign = 1; if ((x = mk(N_ERR, 0))) x->num = E_NAME; }
    s->foreign |= in.foreign;
    return x;
}
static node_t *primary(ps_t *s)
{
    tok_t t = s->t;
    node_t *x = 0;
    if (s->bad || s->deep > 60) { s->bad = 1; return 0; }
    switch (t.t) {
    case T_NUM: x = mk(N_NUM, 0); if (x) x->num = t.num; next(s); return x;
    case T_ERR: x = mk(N_ERR, 0); if (x) x->num = t.num; next(s); return x;
    case T_STR: {
        sb_t b = { 0 };
        for (const char *p = t.a + 1; p < t.b - 1; p++) { sb_putc(&b, *p); if (*p == '"') p++; }
        x = mk(N_STR, 0); if (x) x->s = keep_n(b.p ? b.p : "", b.n);
        sb_free(&b); next(s);
        return x; }
    case T_REF: {
        int sh = sheet_of(&t, s->own);
        next(s);
        if (s->t.t == T_OP && s->t.op == ':') { s->bad = 1; return 0; }
        if (sh < 0) { x = mk(N_ERR, 0); if (x) x->num = E_REF; if (memchr(t.sa, '[', (size_t)(t.sb - t.sa))) s->foreign = 1; return x; }
        x = mk(N_REF, 0);
        if (x) { x->v.t = V_REF; x->v.a.r0 = t.r0 < t.r1 ? t.r0 : t.r1; x->v.a.r1 = t.r0 < t.r1 ? t.r1 : t.r0; x->v.a.c0 = (int16_t)(t.c0 < t.c1 ? t.c0 : t.c1); x->v.a.c1 = (int16_t)(t.c0 < t.c1 ? t.c1 : t.c0); x->v.a.sh = (int16_t)sh; }
        return x; }
    case T_NAME: {
        next(s);
        if (s->t.t != T_OP || s->t.op != '(') {
            if (!t.sa && same("TRUE", t.a, (size_t)(t.b - t.a))) { x = mk(N_BOOL, 0); if (x) x->num = 1; return x; }
            if (!t.sa && same("FALSE", t.a, (size_t)(t.b - t.a))) return mk(N_BOOL, 0);
            const char *a = t.sa ? t.sb : t.a;
            return name_node(s, a, (size_t)(t.b - a), sheet_of(&t, s->own));
        }
        const char *nm; int w, f = fn_find(t.a, (size_t)(t.b - t.a), &nm, &w), n = 0;
        node_t *k[100];
        next(s);
        s->deep++;
        if (!(s->t.t == T_OP && s->t.op == ')')) for (;;) {
            if (n == 99) { s->bad = 1; return 0; }
            if (s->t.t == T_OP && (s->t.op == ',' || s->t.op == ')')) k[n++] = mk(N_MISS, 0); else k[n++] = expr(s, 0);
            if (s->bad) return 0;
            if (s->t.t == T_OP && s->t.op == ',') { next(s); continue; }
            break;
        }
        s->deep--;
        if (s->t.t != T_OP || s->t.op != ')') { s->bad = 1; return 0; }
        next(s);
        if (f < 0) { s->foreign = 1; x = mk(N_ERR, 0); if (x) x->num = E_NAME; return x; }
        if (n < FN[f].lo || n > FN[f].hi) { s->bad = 2; return 0; }
        x = mk(N_FN, n);
        if (x) { x->fn = (int16_t)f; memcpy(x->k, k, sizeof *k * (size_t)n); }
        return x; }
    case T_OP:
        if (t.op == '(') {
            next(s); s->deep++;
            x = expr(s, 0);
            s->deep--;
            if (s->t.t != T_OP || s->t.op != ')') { s->bad = 1; return 0; }
            next(s);
            return x;
        }
        if (t.op == '{') {                                  /* {1,2;3,4} */
            val_t v[256]; int n = 0, cols = 0, rows = 1;
            for (;;) {
                next(s);
                int neg = 0;
                if (s->t.t == T_OP && s->t.op == '-') { neg = 1; next(s); }
                if (n == 256) { s->bad = 1; return 0; }
                memset(&v[n], 0, sizeof *v);
                if (s->t.t == T_NUM) { v[n].t = C_NUM; v[n].n = neg ? -s->t.num : s->t.num; }
                else if (s->t.t == T_STR) { v[n].t = C_STR; v[n].s = keep_n(s->t.a + 1, (size_t)(s->t.b - s->t.a - 2)); }
                else if (s->t.t == T_NAME) { v[n].t = C_BOOL; v[n].n = (*s->t.a | 32) == 't'; }
                else if (s->t.t == T_ERR) { v[n].t = C_ERR; v[n].n = s->t.num; }
                else { s->bad = 1; return 0; }
                n++;
                next(s);
                if (s->t.t != T_OP) { s->bad = 1; return 0; }
                if (rows == 1) cols = n;
                if (s->t.op == ';') { rows++; continue; }
                if (s->t.op == ',') continue;
                break;
            }
            if (s->t.op != '}' || n != rows * cols) { s->bad = 1; return 0; }
            next(s);
            x = mk(N_ARR, 0);
            val_t *m = take(&g_tree, sizeof *m * (size_t)n);
            if (x && m) { memcpy(m, v, sizeof *m * (size_t)n); x->v.t = V_ARR; x->v.m.v = m; x->v.m.rows = rows; x->v.m.cols = cols; }
            return x;
        }
    }
    s->bad = 1;
    return 0;
}
static node_t *unary(ps_t *s)
{
    if (s->t.t == T_OP && (s->t.op == '-' || s->t.op == '+')) {
        int neg = s->t.op == '-';
        next(s);
        if (++s->deep > 60) s->bad = 1;
        node_t *k = unary(s), *x;
        s->deep--;
        if (!neg || !k) return k;
        x = mk(N_NEG, 1); if (x) x->k[0] = k;
        return x;
    }
    node_t *x = primary(s);
    while (!s->bad && s->t.t == T_OP && s->t.op == '%') { node_t *y = mk(N_PCT, 1); if (y) y->k[0] = x; x = y; next(s); }
    return x;
}
static node_t *expr(ps_t *s, int level)
{
    static const char *const ops[] = { "=<>lgn", "&", "+-", "*/", "^" };
    if (level == 5) return unary(s);
    node_t *a = expr(s, level + 1);
    while (!s->bad && s->t.t == T_OP && strchr(ops[level], s->t.op)) {
        int op = s->t.op;
        next(s);
        node_t *b = expr(s, level + 1), *x = mk(N_BIN, 2);
        if (!x) { s->bad = 1; return 0; }
        x->fn = (int16_t)op; x->k[0] = a; x->k[1] = b; a = x;
    }
    return a;
}
/* 0: no formula at all */
static node_t *parse(const char *src, int own, int *foreign, int *bad)
{
    ps_t s = { src, { 0 }, own, 0, 0, 0 };
    next(&s);
    node_t *x = expr(&s, 0);
    if (s.t.t != T_END && !s.bad) s.bad = 1;
    if (foreign) *foreign = s.foreign;
    if (bad) *bad = s.bad;
    return s.bad ? 0 : x;
}

/* ── values ── */
static val_t num(double n) { val_t v; memset(&v, 0, sizeof v); v.t = C_NUM; v.n = n; if (n - n != 0) { v.t = C_ERR; v.n = E_NUM; } return v; }
static val_t boolean(int n) { val_t v = num(n != 0); v.t = C_BOOL; return v; }
static val_t err(int e) { val_t v = num(e); v.t = C_ERR; return v; }
static val_t text(const char *s) { val_t v = num(0); v.t = C_STR; v.s = s; return v; }
static val_t eval(const node_t *x, const ctx_t *c);

static int rows_of(const val_t *v) { return v->t == V_REF ? v->a.r1 - v->a.r0 + 1 : v->t == V_ARR ? v->m.rows : 1; }
static int cols_of(const val_t *v) { return v->t == V_REF ? v->a.c1 - v->a.c0 + 1 : v->t == V_ARR ? v->m.cols : 1; }
/* as many as there is something in */
static int rows_in(const val_t *v) { if (v->t != V_REF) return rows_of(v); int n = B->s[v->a.sh]->nr - v->a.r0, m = rows_of(v); return n < 0 ? 0 : n < m ? n : m; }
static int cols_in(const val_t *v) { if (v->t != V_REF) return cols_of(v); int r, c; if (v->a.c1 - v->a.c0 < 500) return cols_of(v); used(B->s[v->a.sh], &r, &c); int n = c - v->a.c0, m = cols_of(v); return n < 0 ? 0 : n < m ? n : m; }
static val_t at(const val_t *v, int r, int c)
{
    if (v->t == V_REF) return cell_val(v->a.sh, v->a.r0 + r, v->a.c0 + c);
    if (v->t == V_ARR) { if (v->m.rows == 1) r = 0; if (v->m.cols == 1) c = 0; return r < v->m.rows && c < v->m.cols ? v->m.v[r * v->m.cols + c] : err(E_NA); }
    return *v;
}
/* one value out of a range: the one in this row or column */
static val_t one(val_t v, const ctx_t *c)
{
    if (v.t == V_ARR) return at(&v, 0, 0);
    if (v.t != V_REF) return v;
    if (v.a.r0 == v.a.r1 && v.a.c0 == v.a.c1) return at(&v, 0, 0);
    if (v.a.c0 == v.a.c1 && c->r >= v.a.r0 && c->r <= v.a.r1) return at(&v, c->r - v.a.r0, 0);
    if (v.a.r0 == v.a.r1 && c->c >= v.a.c0 && c->c <= v.a.c1) return at(&v, 0, c->c - v.a.c0);
    return c->arr ? at(&v, 0, 0) : err(E_VALUE);
}
static int to_num(const val_t *v, double *n)               /* 0, or an error */
{
    const char *f;
    switch (v->t) {
    case C_NONE: *n = 0; return 0;
    case C_NUM: case C_BOOL: *n = v->n; return 0;
    case C_ERR: return (int)v->n;
    case C_STR: return parse_input(v->s, n, &f) ? 0 : E_VALUE;
    }
    return E_VALUE;
}
static int to_bool(const val_t *v, int *b)
{
    double n;
    if (v->t == C_STR) { if (!strcasecmp(v->s, "TRUE")) { *b = 1; return 0; } if (!strcasecmp(v->s, "FALSE")) { *b = 0; return 0; } return E_VALUE; }
    int e = to_num(v, &n);
    *b = n != 0;
    return e;
}
static const char *to_text(const val_t *v)
{
    if (v->t == C_STR) return v->s;
    if (v->t == C_BOOL) return v->n ? "TRUE" : "FALSE";
    if (v->t == C_ERR) return err_text((int)v->n);
    if (v->t != C_NUM) return "";
    sb_t o = { 0 };
    num_text(v->n, &o);
    const char *s = tstr(o.p ? o.p : "", o.n);
    sb_free(&o);
    return s;
}
static int ucmp(const char *a, const char *b)
{
    const char *ea = a + strlen(a), *eb = b + strlen(b);
    while (a < ea && b < eb) { uint32_t x = to_lower(utf8_next(&a, ea)), y = to_lower(utf8_next(&b, eb)); if (x != y) return x < y ? -1 : 1; }
    return a < ea ? 1 : b < eb ? -1 : 0;
}
static int near(double a, double b) { double d = fabs(a - b), m = fabs(a) > fabs(b) ? fabs(a) : fabs(b); return d <= m * 1e-15; }
static int cmp(val_t a, val_t b)                           /* numbers, then text, then TRUE and FALSE */
{
    if (a.t == C_NONE) { a = b.t == C_STR ? text("") : b.t == C_BOOL ? boolean(0) : num(0); }
    if (b.t == C_NONE) { b = a.t == C_STR ? text("") : a.t == C_BOOL ? boolean(0) : num(0); }
    if (a.t != b.t) return a.t < b.t ? -1 : 1;              /* C_NUM < C_STR < C_BOOL */
    if (a.t == C_STR) return ucmp(a.s, b.s);
    return near(a.n, b.n) ? 0 : a.n < b.n ? -1 : 1;
}
static val_t binary(int op, val_t a, val_t b)
{
    double x, y; int e;
    if (a.t == C_ERR) return a;
    if (b.t == C_ERR) return b;
    if (op == '&') { const char *s = to_text(&a), *t = to_text(&b); size_t n = strlen(s), m = strlen(t); char *o = take(&g_tmp, n + m + 1); if (!o) return err(E_VALUE); memcpy(o, s, n); memcpy(o + n, t, m); return text(o); }
    if (strchr("=<>lgn", op)) { int c = cmp(a, b); return boolean(op == '=' ? !c : op == 'n' ? c != 0 : op == '<' ? c < 0 : op == '>' ? c > 0 : op == 'l' ? c <= 0 : c >= 0); }
    if ((e = to_num(&a, &x)) || (e = to_num(&b, &y))) return err(e);
    switch (op) {
    case '+': { double r = x + y; return num(r != 0 && fabs(r) < fabs(x) * 1e-15 ? 0 : r); }
    case '-': { double r = x - y; return num(r != 0 && fabs(r) < fabs(x) * 1e-15 ? 0 : r); }
    case '*': return num(x * y);
    case '/': return y == 0 ? err(E_DIV) : num(x / y);
    case '^': return x == 0 && y < 0 ? err(E_DIV) : x == 0 && y == 0 ? err(E_NUM) : x < 0 && y != floor(y) ? err(E_NUM) : num(pow(x, y));
    }
    return err(E_VALUE);
}
static val_t table(int rows, int cols)
{
    val_t v; memset(&v, 0, sizeof v);
    if ((double)rows * cols > 2000000) return err(E_VALUE);
    v.t = V_ARR; v.m.rows = rows; v.m.cols = cols; v.m.v = take(&g_tmp, sizeof(val_t) * (size_t)rows * (size_t)cols);
    return v.m.v ? v : err(E_VALUE);
}
static int many(const val_t *v) { return v->t == V_ARR || (v->t == V_REF && (v->a.r0 != v->a.r1 || v->a.c0 != v->a.c1)); }

/* ── ranges ── */
typedef struct { const val_t *v; int r, c, rows, cols; } walk_t;
static void walk(walk_t *w, const val_t *v) { w->v = v; w->r = 0; w->c = 0; w->rows = rows_in(v); w->cols = cols_in(v); }
static int step(walk_t *w, val_t *o)                       /* the next one with something in it */
{
    for (; w->r < w->rows && !g_abort; w->r++, w->c = 0) {
        if (w->v->t == V_REF) {
            const sheet_t *s = B->s[w->v->a.sh];
            const row_t *q = s->r[w->v->a.r0 + w->r];
            if (!q) continue;
            int end = q->n - w->v->a.c0;
            if (end > w->cols) end = w->cols;
            while (w->c < end) { int c = w->c++; if (q->c[w->v->a.c0 + c].t == C_NONE) continue; *o = cell_val(w->v->a.sh, w->v->a.r0 + w->r, w->v->a.c0 + c); return 1; }
        } else if (w->c < w->cols) { *o = at(w->v, w->r, w->c++); return 1; }
    }
    return 0;
}
/* the numbers in all arguments: f for each; 0 or an error. all: text and TRUE in ranges count too (AVERAGEA) */
static int numbers(const val_t *a, int n, int all, void (*f)(double, void *), void *u)
{
    for (int i = 0; i < n; i++) {
        if (a[i].t == V_REF || a[i].t == V_ARR) {
            walk_t w; val_t v;
            walk(&w, &a[i]);
            while (step(&w, &v)) { if (v.t == C_ERR) return (int)v.n; if (v.t == C_NUM) f(v.n, u); else if (all && v.t == C_BOOL) f(v.n, u); else if (all && v.t == C_STR) f(0, u); }
        } else if (a[i].t != C_NONE) { double x; int e = to_num(&a[i], &x); if (e) return e; f(x, u); }
    }
    return 0;
}
typedef struct { double n, sum, sq, lo, hi, prod, ln; double *v; int cap; } agg_t;
static void add(double x, void *u)
{
    agg_t *g = u;
    if (!g->n || x < g->lo) g->lo = x;
    if (!g->n || x > g->hi) g->hi = x;
    g->n++; g->sum += x; g->sq += x * x; g->prod *= x;
}
static void add_list(double x, void *u)
{
    agg_t *g = u;
    if ((int)g->n == g->cap) { int c = g->cap ? g->cap * 2 : 64; double *v = take(&g_tmp, sizeof *v * (size_t)c); if (!v) return; if (g->cap) memcpy(v, g->v, sizeof *v * (size_t)g->cap); g->v = v; g->cap = c; }
    g->v[(int)g->n] = x;
    add(x, u);
}
static int dcmp(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }

/* what COUNTIF and its like look for */
typedef struct { int op, isnum, wild; double n; const char *s; } want_t;
static want_t want(val_t v)
{
    want_t w = { '=', 0, 0, 0, "" };
    const char *f;
    if (v.t == C_NONE) { w.isnum = 1; return w; }
    if (v.t == C_NUM) { w.isnum = 1; w.n = v.n; return w; }
    if (v.t != C_STR) { w.isnum = 2; w.n = v.n + (v.t == C_ERR ? 100 : 0); return w; }
    const char *s = v.s;
    if (s[0] == '>' && s[1] == '=') { w.op = 'g'; s += 2; } else if (s[0] == '<' && s[1] == '=') { w.op = 'l'; s += 2; } else if (s[0] == '<' && s[1] == '>') { w.op = 'n'; s += 2; } else if (*s == '<' || *s == '>' || *s == '=') w.op = *s++;
    if (*s && parse_input(s, &w.n, &f)) w.isnum = 1;
    else if (!strcasecmp(s, "TRUE") || !strcasecmp(s, "FALSE")) { w.isnum = 2; w.n = (*s | 32) == 't'; }
    w.s = s;
    w.wild = strpbrk(s, "*?~") != 0;
    return w;
}
static int like(const char *s, const char *es, const char *p, const char *ep)      /* * ? and ~ */
{
    while (p < ep) {
        if (*p == '*') { p++; if (p == ep) return 1; for (;; ) { if (like(s, es, p, ep)) return 1; if (s >= es) return 0; utf8_next(&s, es); } }
        if (s >= es) return 0;
        if (*p == '?') { p++; utf8_next(&s, es); continue; }
        if (*p == '~' && p + 1 < ep) p++;
        if (to_lower(utf8_next(&p, ep)) != to_lower(utf8_next(&s, es))) return 0;
    }
    return s >= es;
}
static int wanted(const want_t *w, val_t v)
{
    if (w->isnum == 2) { int eq = (v.t == C_BOOL && v.n == w->n) || (v.t == C_ERR && v.n + 100 == w->n); return w->op == 'n' ? !eq : eq; }
    if (w->isnum) {
        double x; const char *f;
        if (v.t == C_NUM) x = v.n; else if (v.t == C_STR && (w->op == '=' || w->op == 'n') && parse_input(v.s, &x, &f)) ; else return w->op == 'n';
        int c = near(x, w->n) ? 0 : x < w->n ? -1 : 1;
        return w->op == '=' ? !c : w->op == 'n' ? c != 0 : w->op == '<' ? c < 0 : w->op == '>' ? c > 0 : w->op == 'l' ? c <= 0 : c >= 0;
    }
    if (!*w->s) return w->op == 'n' ? v.t != C_NONE : v.t == C_NONE || (v.t == C_STR && !*v.s);
    if (v.t != C_STR) return w->op == 'n';
    if (w->op == '=' || w->op == 'n') { int eq = w->wild ? like(v.s, v.s + strlen(v.s), w->s, w->s + strlen(w->s)) : !ucmp(v.s, w->s); return w->op == 'n' ? !eq : eq; }
    int c = ucmp(v.s, w->s);
    return w->op == '<' ? c < 0 : w->op == '>' ? c > 0 : w->op == 'l' ? c <= 0 : c >= 0;
}
/* SUMIFS and the rest: numbers in v, pairs of where and what in a */
static val_t with_ifs(int fn, const val_t *v, const val_t *a, int n)
{
    agg_t g; memset(&g, 0, sizeof g);
    want_t w[50];
    if (n % 2) return err(E_VALUE);
    for (int i = 0; i < n; i += 2) { if (a[i].t != V_REF && a[i].t != V_ARR) return err(E_VALUE); if (rows_of(&a[i]) != rows_of(&a[0]) || cols_of(&a[i]) != cols_of(&a[0])) return err(E_VALUE); w[i / 2] = want(a[i + 1]); }
    int rows = 0, cols = 0;
    for (int i = 0; i < n; i += 2) { int r = rows_in(&a[i]), c = cols_in(&a[i]); if (r > rows) rows = r; if (c > cols) cols = c; }
    double cnt = 0;
    for (int r = 0; r < rows && !g_abort; r++) for (int c = 0; c < cols; c++) {
        int ok = 1;
        for (int i = 0; i < n && ok; i += 2) ok = wanted(&w[i / 2], at(&a[i], r, c));
        if (!ok) continue;
        cnt++;
        if (v) { val_t x = at(v, r, c); if (x.t == C_ERR) return x; if (x.t == C_NUM) add(x.n, &g); }
    }
    if (fn == FN_COUNTIFS) {
        int blank = 1;                                      /* what lies below the last row counts for "nothing" */
        for (int i = 0; i < n && blank; i += 2) { val_t none = num(0); none.t = C_NONE; blank = wanted(&w[i / 2], none); }
        return num(cnt + (blank ? (double)rows_of(&a[0]) * cols_of(&a[0]) - (double)rows * cols : 0));
    }
    return fn == FN_SUMIFS ? num(g.sum) : fn == FN_MINIFS ? num(g.lo) : fn == FN_MAXIFS ? num(g.hi) : g.n ? num(g.sum / g.n) : err(E_DIV);
}
/* where x stands in a row or column: kind 0 exactly, 1 the last that is not more, -1 the last that is not less; -1 for none */
static int find_in(const val_t *t, val_t x, int kind)
{
    int down = rows_of(t) > 1, n = down ? rows_in(t) : cols_in(t), best = -1, wild = kind == 0 && x.t == C_STR && strpbrk(x.s, "*?~") != 0;
    if (x.t == C_NONE) x = num(0);
    for (int i = 0; i < n && !g_abort; i++) {
        val_t v = down ? at(t, i, 0) : at(t, 0, i);
        if (v.t != x.t) continue;
        if (kind == 0) { if (wild ? like(v.s, v.s + strlen(v.s), x.s, x.s + strlen(x.s)) : !cmp(v, x)) return i; continue; }
        int c = cmp(v, x) * kind;
        if (c <= 0) best = i; else break;
    }
    return best;
}
static val_t part(const val_t *t, int r0, int c0, int rows, int cols)         /* a piece of a table; still a range if it was */
{
    val_t v = *t;
    if (t->t == V_REF) { v.a.r0 = t->a.r0 + r0; v.a.r1 = v.a.r0 + rows - 1; v.a.c0 = (int16_t)(t->a.c0 + c0); v.a.c1 = (int16_t)(v.a.c0 + cols - 1); return v; }
    if (rows == 1 && cols == 1) return at(t, r0, c0);
    v = table(rows, cols);
    if (v.t == V_ARR) for (int i = 0; i < rows; i++) for (int j = 0; j < cols; j++) v.m.v[i * cols + j] = at(t, r0 + i, c0 + j);
    return v;
}
static int workday(long d, const val_t *hol)
{
    int w = (int)((d + 6) % 7);                             /* 0 Sunday */
    walk_t k; val_t v;
    if (B->date1904) w = (int)((d + 1462 + 6) % 7);
    if (w == 0 || w == 6) return 0;
    if (hol) { walk(&k, hol); while (step(&k, &v)) if (v.t == C_NUM && (long)v.n == d) return 0; }
    return 1;
}
static double gcd(double a, double b) { while (b >= 1) { double t = fmod(a, b); a = b; b = t; } return a; }
static void f_gcd(double x, void *u) { double *g = u; x = floor(fabs(x)); *g = *g ? gcd(*g, x) : x; }
static void f_lcm(double x, void *u) { double *g = u; x = floor(fabs(x)); *g = x ? *g / gcd(*g, x) * x : 0; }

#define ARGN(i, d) (n > (i) && a[i].t != C_NONE ? (e = to_num(&a[i], &t_), e) ? 0 : t_ : (d))
static val_t subtotal(int k, const val_t *a, int n)
{
    agg_t g; memset(&g, 0, sizeof g); g.prod = 1;
    double cnta = 0;
    int hid = k > 100;
    if (hid) k -= 100;
    if (k < 1 || k > 11) return err(E_VALUE);
    for (int i = 0; i < n; i++) {
        if (a[i].t != V_REF) return err(E_VALUE);
        const sheet_t *s = B->s[a[i].a.sh];
        for (int r = a[i].a.r0; r <= a[i].a.r1 && r < s->nr && !g_abort; r++) {
            const row_t *q = s->r[r];
            if (!q || (hid && q->hidden)) continue;
            for (int c = a[i].a.c0; c <= a[i].a.c1 && c < q->n; c++) {
                if (q->c[c].t == C_NONE) continue;
                if (q->c[c].t == C_FORM && !strncasecmp(q->c[c].f->src, "SUBTOTAL(", 9)) continue;
                val_t v = cell_val(a[i].a.sh, r, c);
                if (v.t == C_ERR && k != 3 && k != 2) return v;
                cnta++;
                if (v.t == C_NUM) add(v.n, &g);
            }
        }
    }
    double var = g.n ? g.sq - g.sum * g.sum / g.n : 0;
    if (var < 0) var = 0;
    switch (k) {
    case 1: return g.n ? num(g.sum / g.n) : err(E_DIV);
    case 2: return num(g.n);
    case 3: return num(cnta);
    case 4: return num(g.hi);
    case 5: return num(g.lo);
    case 6: return num(g.n ? g.prod : 0);
    case 7: return g.n > 1 ? num(sqrt(var / (g.n - 1))) : err(E_DIV);
    case 8: return g.n ? num(sqrt(var / g.n)) : err(E_DIV);
    case 9: return num(g.sum);
    case 10: return g.n > 1 ? num(var / (g.n - 1)) : err(E_DIV);
    default: return g.n ? num(var / g.n) : err(E_DIV);
    }
}
/* functions of ranges */
static val_t call_range(int fn, const val_t *a, int n, const ctx_t *x)
{
    agg_t g; memset(&g, 0, sizeof g); g.prod = 1;
    int e = 0; double p, q;
    walk_t w; val_t v, k;
    switch (fn) {
    case FN_SUM: case FN_AVERAGE: case FN_MIN: case FN_MAX: case FN_PRODUCT: case FN_SUMSQ: case FN_AVERAGEA:
        if ((e = numbers(a, n, fn == FN_AVERAGEA, add, &g))) return err(e);
        return fn == FN_SUM ? num(g.sum) : fn == FN_MIN ? num(g.lo) : fn == FN_MAX ? num(g.hi) : fn == FN_PRODUCT ? num(g.n ? g.prod : 0) : fn == FN_SUMSQ ? num(g.sq) : g.n ? num(g.sum / g.n) : err(E_DIV);
    case FN_COUNT: case FN_COUNTA: {
        double c = 0;
        for (int i = 0; i < n; i++) {
            if (a[i].t == V_REF || a[i].t == V_ARR) { walk(&w, &a[i]); while (step(&w, &v)) if (fn == FN_COUNTA ? v.t != C_NONE : v.t == C_NUM) c++; }
            else if (fn == FN_COUNTA ? 1 : a[i].t != C_ERR && !to_num(&a[i], &p)) c++;
        }
        return num(c); }
    case FN_COUNTBLANK: {
        double c = 0;
        walk(&w, &a[0]);
        while (step(&w, &v)) if (v.t != C_NONE && !(v.t == C_STR && !*v.s)) c++;
        return num((double)rows_of(&a[0]) * cols_of(&a[0]) - c); }
    case FN_AND: case FN_OR: case FN_XOR: {
        int c = 0, t = 0;
        for (int i = 0; i < n; i++) {
            if (a[i].t == V_REF || a[i].t == V_ARR) { walk(&w, &a[i]); while (step(&w, &v)) { if (v.t == C_ERR) return v; if (v.t == C_NUM || v.t == C_BOOL) { c++; t += v.n != 0; } } }
            else { int b; if (a[i].t == C_NONE) continue; if ((e = to_bool(&a[i], &b))) return err(e); c++; t += b; }
        }
        return !c ? err(E_VALUE) : boolean(fn == FN_AND ? t == c : fn == FN_OR ? t > 0 : t & 1); }
    case FN_SUMIF: case FN_AVERAGEIF: {
        val_t s = n > 2 && (a[2].t == V_REF || a[2].t == V_ARR) ? a[2] : a[0], wh[2] = { a[0], one(a[1], x) };
        if (s.t == V_REF) { s.a.r1 = s.a.r0 + rows_of(&a[0]) - 1; s.a.c1 = (int16_t)(s.a.c0 + cols_of(&a[0]) - 1); }
        return with_ifs(fn == FN_SUMIF ? FN_SUMIFS : FN_AVERAGEIFS, &s, wh, 2); }
    case FN_COUNTIF: { val_t wh[2] = { a[0], one(a[1], x) }; return with_ifs(FN_COUNTIFS, 0, wh, 2); }
    case FN_COUNTIFS: case FN_SUMIFS: case FN_AVERAGEIFS: case FN_MINIFS: case FN_MAXIFS: {
        val_t b[100]; int o = fn != FN_COUNTIFS;
        for (int i = o; i < n; i++) b[i - o] = (i - o) & 1 ? one(a[i], x) : a[i];
        if (o && n > 1 && (rows_of(&a[0]) != rows_of(&a[1]) || cols_of(&a[0]) != cols_of(&a[1]))) return err(E_VALUE);
        return with_ifs(fn, o ? &a[0] : 0, b, n - o); }
    case FN_SUBTOTAL: v = one(a[0], x); if ((e = to_num(&v, &p))) return err(e); return subtotal((int)p, a + 1, n - 1);
    case FN_MEDIAN: case FN_MODE: case FN_GEOMEAN: case FN_STDEV: case FN_STDEVP: case FN_VAR: case FN_VARP: {
        if ((e = numbers(a, n, 0, add_list, &g))) return err(e);
        int c = (int)g.n;
        if (!c) return err(fn == FN_MODE ? E_NA : fn == FN_MEDIAN || fn == FN_GEOMEAN ? E_NUM : E_DIV);
        if (fn == FN_MEDIAN) { qsort(g.v, (size_t)c, sizeof *g.v, dcmp); return num(c & 1 ? g.v[c / 2] : (g.v[c / 2 - 1] + g.v[c / 2]) / 2); }
        if (fn == FN_MODE) { int best = 1, bi = -1; double *s = take(&g_tmp, sizeof *s * (size_t)c); if (!s) return err(E_NUM); memcpy(s, g.v, sizeof *s * (size_t)c); qsort(s, (size_t)c, sizeof *s, dcmp);
            for (int i = 0; i < c; i++) { int lo = 0, hi = c, m = 0; while (lo < hi) { int z = (lo + hi) / 2; if (s[z] < g.v[i]) lo = z + 1; else hi = z; } while (lo + m < c && s[lo + m] == g.v[i]) m++; if (m > best) { best = m; bi = i; } }
            return bi < 0 ? err(E_NA) : num(g.v[bi]); }
        if (fn == FN_GEOMEAN) { double l = 0; for (int i = 0; i < c; i++) { if (g.v[i] <= 0) return err(E_NUM); l += log(g.v[i]); } return num(exp(l / c)); }
        int s = fn == FN_STDEV || fn == FN_VAR;
        if (c - s < 1) return err(E_DIV);
        double m = g.sum / c, d = 0;
        for (int i = 0; i < c; i++) d += (g.v[i] - m) * (g.v[i] - m);
        d /= c - s;
        return num(fn == FN_STDEV || fn == FN_STDEVP ? sqrt(d) : d); }
    case FN_LARGE: case FN_SMALL: case FN_PERCENTILE: case FN_QUARTILE: {
        if ((e = numbers(a, 1, 0, add_list, &g))) return err(e);
        v = one(a[1], x);
        if ((e = to_num(&v, &p))) return err(e);
        int c = (int)g.n;
        if (!c) return err(E_NUM);
        qsort(g.v, (size_t)c, sizeof *g.v, dcmp);
        if (fn == FN_LARGE || fn == FN_SMALL) { p = ceil(p); if (p < 1 || p > c) return err(E_NUM); return num(g.v[fn == FN_SMALL ? (int)p - 1 : c - (int)p]); }
        if (fn == FN_QUARTILE) p = floor(p) / 4;
        if (p < 0 || p > 1) return err(E_NUM);
        q = p * (c - 1);
        int i = (int)q;
        return num(i + 1 < c ? g.v[i] + (q - i) * (g.v[i + 1] - g.v[i]) : g.v[c - 1]); }
    case FN_RANK: {
        v = one(a[0], x);
        if ((e = to_num(&v, &p))) return err(e);
        k = n > 2 ? one(a[2], x) : num(0);
        if ((e = to_num(&k, &q))) return err(e);
        int found = 0; double c = 1;
        walk(&w, &a[1]);
        while (step(&w, &v)) { if (v.t == C_ERR) return v; if (v.t != C_NUM) continue; if (v.n == p) found = 1; else if (q != 0 ? v.n < p : v.n > p) c++; }
        return found ? num(c) : err(E_NA); }
    case FN_CORREL: case FN_SLOPE: case FN_INTERCEPT: {
        int rn = rows_in(&a[0]), cn = cols_in(&a[0]); double c = 0, sx = 0, sy = 0, xx = 0, yy = 0, xy = 0;
        if (rows_of(&a[0]) != rows_of(&a[1]) || cols_of(&a[0]) != cols_of(&a[1])) return err(E_NA);
        for (int i = 0; i < rn; i++) for (int j = 0; j < cn; j++) { val_t Y = at(&a[0], i, j), X = at(&a[1], i, j); if (Y.t == C_ERR) return Y; if (X.t == C_ERR) return X; if (Y.t != C_NUM || X.t != C_NUM) continue; c++; sx += X.n; sy += Y.n; xx += X.n * X.n; yy += Y.n * Y.n; xy += X.n * Y.n; }
        if (c < 1) return err(E_DIV);
        double vx = xx - sx * sx / c, vy = yy - sy * sy / c, co = xy - sx * sy / c;
        if (fn == FN_CORREL) return vx <= 0 || vy <= 0 ? err(E_DIV) : num(co / sqrt(vx * vy));
        if (vx <= 0) return err(E_DIV);
        return num(fn == FN_SLOPE ? co / vx : sy / c - co / vx * sx / c); }
    case FN_GCD: p = 0; e = numbers(a, n, 0, f_gcd, &p); return e ? err(e) : num(p);
    case FN_LCM: p = 1; e = numbers(a, n, 0, f_lcm, &p); return e ? err(e) : num(p);
    case FN_NPV: {
        v = one(a[0], x);
        if ((e = to_num(&v, &p))) return err(e);
        if ((e = numbers(a + 1, n - 1, 0, add_list, &g))) return err(e);
        q = 0; double f = 1;
        for (int i = 0; i < (int)g.n; i++) { f *= 1 + p; q += g.v[i] / f; }
        return num(q); }
    case FN_SUMPRODUCT: {
        int R = rows_of(&a[0]), C = cols_of(&a[0]), r = 0, c = 0;
        for (int i = 0; i < n; i++) { if (a[i].t == C_ERR) return a[i]; if (rows_of(&a[i]) != R || cols_of(&a[i]) != C) return err(E_VALUE); int m = rows_in(&a[i]); if (m > r) r = m; m = cols_in(&a[i]); if (m > c) c = m; }
        p = 0;
        for (int i = 0; i < r && !g_abort; i++) for (int j = 0; j < c; j++) { q = 1; for (int m = 0; m < n; m++) { v = at(&a[m], i, j); if (v.t == C_ERR) return v; q *= v.t == C_NUM ? v.n : 0; } p += q; }
        return num(p); }
    case FN_TRANSPOSE: { int r = rows_in(&a[0]), c = cols_in(&a[0]); v = table(c ? c : 1, r ? r : 1); if (v.t == V_ARR) for (int i = 0; i < r; i++) for (int j = 0; j < c; j++) v.m.v[j * r + i] = at(&a[0], i, j); return v; }
    case FN_VLOOKUP: case FN_HLOOKUP: {
        int down = fn == FN_VLOOKUP, about = 1;
        k = one(a[0], x); v = one(a[2], x);
        if (k.t == C_ERR) return k;
        if ((e = to_num(&v, &p))) return err(e);
        if (n > 3 && a[3].t != C_NONE) { v = one(a[3], x); if ((e = to_bool(&v, &about))) return err(e); } else if (n > 3) about = 0;
        if (p < 1) return err(E_VALUE);
        if (p > (down ? cols_of(&a[1]) : rows_of(&a[1]))) return err(E_REF);
        val_t col = down ? part(&a[1], 0, 0, rows_of(&a[1]), 1) : part(&a[1], 0, 0, 1, cols_of(&a[1]));
        int i = (col.t == V_REF || col.t == V_ARR) ? find_in(&col, k, about) : !cmp(col, k) ? 0 : -1;
        if (i < 0) return err(E_NA);
        v = down ? at(&a[1], i, (int)p - 1) : at(&a[1], (int)p - 1, i);
        return v.t == C_NONE ? num(0) : v; }
    case FN_LOOKUP: {
        k = one(a[0], x);
        val_t t = a[1], res = n > 2 ? a[2] : a[1];
        if (n == 2 && rows_of(&t) > 1 && cols_of(&t) > 1) { int wide = cols_of(&t) > rows_of(&t); res = wide ? part(&t, rows_of(&t) - 1, 0, 1, cols_of(&t)) : part(&t, 0, cols_of(&t) - 1, rows_of(&t), 1); t = wide ? part(&t, 0, 0, 1, cols_of(&t)) : part(&t, 0, 0, rows_of(&t), 1); }
        int i = find_in(&t, k, 1);
        return i < 0 ? err(E_NA) : rows_of(&res) > 1 ? at(&res, i, 0) : at(&res, 0, i); }
    case FN_XLOOKUP: {
        k = one(a[0], x);
        if (k.t == C_ERR) return k;
        int kind = 0;
        if (n > 4) { v = one(a[4], x); if ((e = to_num(&v, &p))) return err(e); kind = (int)p; }
        int i = -1, down = rows_of(&a[1]) > 1, m = down ? rows_in(&a[1]) : cols_in(&a[1]);
        if (n > 5) { v = one(a[5], x); if ((e = to_num(&v, &p))) return err(e); } else p = 1;
        if (kind == 2) i = find_in(&a[1], k, 0);
        else for (int j = 0; j < m && !g_abort; j++) {      /* exactly; else the next smaller (-1) or larger (1) */
            int q2 = p < 0 ? m - 1 - j : j;
            v = down ? at(&a[1], q2, 0) : at(&a[1], 0, q2);
            if (v.t != k.t) continue;
            int c = cmp(v, k);
            if (!c) { i = q2; break; }
            if (kind && (c < 0) == (kind < 0)) { val_t b; if (i >= 0) b = down ? at(&a[1], i, 0) : at(&a[1], 0, i); if (i < 0 || cmp(v, b) * kind < 0) i = q2; }
        }
        if (i < 0) return n > 3 && a[3].t != C_NONE ? a[3] : err(E_NA);
        return down ? part(&a[2], i, 0, 1, cols_of(&a[2])) : part(&a[2], 0, i, rows_of(&a[2]), 1); }
    case FN_MATCH: {
        k = one(a[0], x); v = n > 2 ? one(a[2], x) : num(1);
        if (k.t == C_ERR) return k;
        if ((e = to_num(&v, &p))) return err(e);
        if (rows_of(&a[1]) > 1 && cols_of(&a[1]) > 1) return err(E_NA);
        int i = find_in(&a[1], k, p > 0 ? 1 : p < 0 ? -1 : 0);
        return i < 0 ? err(E_NA) : num(i + 1); }
    case FN_INDEX: {
        v = one(a[1], x);
        if ((e = to_num(&v, &p))) return err(e);
        k = n > 2 ? one(a[2], x) : num(0);
        if ((e = to_num(&k, &q))) return err(e);
        int R = rows_of(&a[0]), C = cols_of(&a[0]), r = (int)p, c = (int)q;
        if (a[0].t == C_ERR) return a[0];
        if (n < 3) { if (R == 1) { c = r; r = 1; } else c = C == 1 ? 1 : 0; }
        if (r < 0 || c < 0) return err(E_VALUE);
        if (r > R || c > C) return err(E_REF);
        return part(&a[0], r ? r - 1 : 0, c ? c - 1 : 0, r ? 1 : R, c ? 1 : C); }
    case FN_OFFSET: {
        double d[4] = { 0, 0, rows_of(&a[0]), cols_of(&a[0]) };
        if (a[0].t != V_REF) return err(E_VALUE);
        for (int i = 1; i < n; i++) { v = one(a[i], x); if (v.t == C_NONE) continue; if ((e = to_num(&v, &d[i - 1]))) return err(e); }
        double r = a[0].a.r0 + floor(d[0]), c = a[0].a.c0 + floor(d[1]);
        if (d[2] < 1 || d[3] < 1 || r < 0 || c < 0 || r + d[2] > MAXR || c + d[3] > MAXC) return err(E_REF);
        v = a[0]; v.a.r0 = (int)r; v.a.r1 = (int)(r + floor(d[2]) - 1); v.a.c0 = (int16_t)c; v.a.c1 = (int16_t)(c + floor(d[3]) - 1);
        return v; }
    case FN_INDIRECT: {
        v = one(a[0], x);
        if (v.t == C_ERR) return v;
        const char *s = to_text(&v); tok_t t;
        lex(&s, &t);
        if (t.t != T_REF || *s) return err(E_REF);
        int sh = sheet_of(&t, x->sh);
        if (sh < 0) return err(E_REF);
        memset(&v, 0, sizeof v); v.t = V_REF; v.a.r0 = t.r0; v.a.r1 = t.r1; v.a.c0 = (int16_t)t.c0; v.a.c1 = (int16_t)t.c1; v.a.sh = (int16_t)sh;
        return v; }
    case FN_ROW: case FN_COLUMN: {
        if (!n) return num(fn == FN_ROW ? x->r + 1 : x->c + 1);
        if (a[0].t != V_REF) return err(E_VALUE);
        if (x->arr && many(&a[0])) { int d = fn == FN_ROW, m = d ? rows_of(&a[0]) : cols_of(&a[0]); v = table(d ? m : 1, d ? 1 : m); if (v.t == V_ARR) for (int i = 0; i < m; i++) v.m.v[i] = num((d ? a[0].a.r0 : a[0].a.c0) + i + 1); return v; }
        return num(fn == FN_ROW ? a[0].a.r0 + 1 : a[0].a.c0 + 1); }
    case FN_ROWS: return num(rows_of(&a[0]));
    case FN_COLUMNS: return num(cols_of(&a[0]));
    case FN_ISFORMULA: { if (a[0].t != V_REF) return err(E_VALUE); const cell_t *c = cell_at(B->s[a[0].a.sh], a[0].a.r0, a[0].a.c0); return boolean(c && c->t == C_FORM); }
    case FN_CONCAT: case FN_TEXTJOIN: {
        sb_t o = { 0 }; int skip = 0, first = 1, i = 0; const char *sep = "";
        if (fn == FN_TEXTJOIN) { v = one(a[0], x); sep = to_text(&v); v = one(a[1], x); if ((e = to_bool(&v, &skip))) return err(e); i = 2; }
        for (; i < n; i++) {
            int r = rows_in(&a[i]), c = cols_in(&a[i]);
            for (int y = 0; y < r; y++) for (int z = 0; z < c; z++) { v = at(&a[i], y, z); if (v.t == C_ERR) { sb_free(&o); return v; } const char *s = to_text(&v); if (skip && !*s) continue; if (!first) sb_puts(&o, sep); first = 0; sb_puts(&o, s); }
        }
        v = text(tstr(o.p ? o.p : "", o.n)); sb_free(&o);
        return v; }
    case FN_NETWORKDAYS: case FN_WORKDAY: {
        v = one(a[0], x); k = one(a[1], x);
        if ((e = to_num(&v, &p)) || (e = to_num(&k, &q))) return err(e);
        long d = (long)floor(p), t = (long)q, c = 0; const val_t *h = n > 2 ? &a[2] : 0;
        if (fn == FN_NETWORKDAYS) { int neg = t < d; if (neg) { long z = d; d = t; t = z; } if (t - d > 200000) return err(E_NUM); for (; d <= t; d++) c += workday(d, h); return num(neg ? -c : c); }
        if (labs(t) > 100000) return err(E_NUM);
        for (; t && d > 0; ) { d += t > 0 ? 1 : -1; if (workday(d, h)) t += t > 0 ? -1 : 1; }
        return num(d); }
    }
    return err(E_NAME);
}
/* ── functions of single values ── */
static int ulen(const char *s) { int n = 0; for (; *s; s++) if ((*s & 0xC0) != 0x80) n++; return n; }
static const char *uat(const char *s, double n) { const char *e = s + strlen(s); while (n-- > 0 && s < e) utf8_next(&s, e); return s; }
static double round_at(double x, double d, int how)         /* how: 0 near, 1 up, -1 down */
{
    if (d > 15) return x;
    double p = 1, v = fabs(x), t;
    int k = (int)fabs(floor(d));
    if (k > 300) return 0;
    while (k--) p *= 10;
    t = d >= 0 ? v * p : v / p;
    double eps = t * 4e-16, f = how == 0 ? floor(t + .5 + eps) : how > 0 ? ceil(t - eps) : floor(t + eps);
    t = d >= 0 ? f / p : f * p;
    return x < 0 ? -t : t;
}
static int weeknum(double d, int kind)
{
    int y, m, dd;
    date_of(d, &y, &m, &dd);
    if (kind == 21) { int w = (int)(((long)floor(d) + (B->date1904 ? 1462 : 0) + 5) % 7); double th = floor(d) - w + 3; date_of(th, &y, &m, &dd); return (int)((th - date_num(y, 1, 1)) / 7) + 1; }
    double j = date_num(y, 1, 1);
    int start = kind == 2 || kind == 11 ? 1 : kind >= 12 && kind <= 17 ? (kind - 10) % 7 : 0, w = (int)(((long)j + (B->date1904 ? 1462 : 0) + 6 - start + 7) % 7);
    return (int)((floor(d) - j + w) / 7) + 1;
}
static val_t call_date(int fn, const val_t *a, int n)
{
    int e = 0, y, m, d; double t_, p, q;
    p = ARGN(0, 0); if (e) return err(e);
    if (fn == FN_DATEVALUE || fn == FN_TIMEVALUE) { double v; const char *f; if (a[0].t != C_STR || !parse_input(a[0].s, &v, &f) || !f) return err(E_VALUE); return num(fn == FN_DATEVALUE ? floor(v) : v - floor(v)); }
    if (fn == FN_DATE) { q = ARGN(1, 0); if (e) return err(e); double r = ARGN(2, 0); if (e) return err(e); if (p < 1900) p += 1900; q = date_num((int)p, (int)floor(q), 1) + floor(r) - 1; return q < 0 || p > 9999 ? err(E_NUM) : num(q); }
    if (fn == FN_TIME) { q = ARGN(1, 0); if (e) return err(e); double r = ARGN(2, 0); if (e) return err(e); q = (floor(p) * 3600 + floor(q) * 60 + floor(r)) / 86400; return q < 0 ? err(E_NUM) : num(q - floor(q)); }
    if (p < 0 || p > 2958466) return err(E_NUM);
    date_of(p, &y, &m, &d);
    long s = (long)floor((p - floor(p)) * 86400 + .5);
    switch (fn) {
    case FN_YEAR: return num(y);
    case FN_MONTH: return num(m);
    case FN_DAY: return num(d);
    case FN_HOUR: return num(s / 3600 % 24);
    case FN_MINUTE: return num(s / 60 % 60);
    case FN_SECOND: return num(s % 60);
    case FN_WEEKDAY: { q = ARGN(1, 1); if (e) return err(e); int w = (int)(((long)floor(p) + (B->date1904 ? 1462 : 0) + 6) % 7); return q == 1 || q == 17 ? num(w + 1) : q == 2 || q == 11 ? num((w + 6) % 7 + 1) : q == 3 ? num((w + 6) % 7) : q > 11 && q < 17 ? num((w + 17 - (int)q) % 7 + 1) : err(E_NUM); }
    case FN_WEEKNUM: q = ARGN(1, 1); return e ? err(e) : num(weeknum(p, (int)q));
    case FN_ISOWEEKNUM: return num(weeknum(p, 21));
    case FN_EDATE: case FN_EOMONTH: {
        q = ARGN(1, 0); if (e) return err(e);
        double first = date_num(y, m + (int)trunc(q), 1), next = date_num(y, m + (int)trunc(q) + 1, 1);
        return num(fn == FN_EOMONTH ? next - 1 : first + d - 1 < next ? first + d - 1 : next - 1); }
    case FN_DATEDIF: {
        q = ARGN(1, 0); if (e) return err(e);
        const char *u = to_text(&a[2]); int y2, m2, d2;
        if (q < p) return err(E_NUM);
        date_of(q, &y2, &m2, &d2);
        int mon = (y2 - y) * 12 + m2 - m - (d2 < d);
        if (!strcasecmp(u, "y")) return num(mon / 12);
        if (!strcasecmp(u, "m")) return num(mon);
        if (!strcasecmp(u, "d")) return num(floor(q) - floor(p));
        if (!strcasecmp(u, "ym")) return num(mon % 12);
        if (!strcasecmp(u, "md")) return num(d2 >= d ? d2 - d : floor(q) - date_num(y2, m2 - 1, d));
        if (!strcasecmp(u, "yd")) { double z = date_num(y2, m, d); if (z > q) z = date_num(y2 - 1, m, d); return num(floor(q) - z); }
        return err(E_NUM); }
    case FN_DAYS: q = ARGN(1, 0); return e ? err(e) : num(floor(p) - floor(q));
    }
    return err(E_NAME);
}
static val_t call_text(int fn, const val_t *a, int n)
{
    int e = 0; double t_, p, q;
    const char *s = n ? to_text(&a[0]) : "", *u, *en = s + strlen(s);
    char *o;
    sb_t b = { 0 };
    val_t v;
    switch (fn) {
    case FN_LEN: return num(ulen(s));
    case FN_LEFT: p = ARGN(1, 1); if (e || p < 0) return err(e ? e : E_VALUE); u = uat(s, floor(p)); return text(tstr(s, (size_t)(u - s)));
    case FN_RIGHT: p = ARGN(1, 1); if (e || p < 0) return err(e ? e : E_VALUE); return text(uat(s, ulen(s) - floor(p)));
    case FN_MID: p = ARGN(1, 1); if (e) return err(e); q = ARGN(2, 0); if (e || p < 1 || q < 0) return err(e ? e : E_VALUE); s = uat(s, floor(p) - 1); u = uat(s, floor(q)); return text(tstr(s, (size_t)(u - s)));
    case FN_UPPER: case FN_LOWER: case FN_PROPER: { int in = 0; while (s < en) { uint32_t c = utf8_next(&s, en); int l = is_letter(c); sb_utf8(&b, fn == FN_UPPER || (fn == FN_PROPER && !in) ? to_upper(c) : to_lower(c)); in = l && !(c >= '0' && c <= '9'); } break; }
    case FN_TRIM: { int sp = 1; for (; *s; s++) { if (*s == ' ') { if (!sp) sb_putc(&b, ' '); sp = 1; } else { sb_putc(&b, *s); sp = 0; } } while (b.n && b.p[b.n - 1] == ' ') b.n--; break; }
    case FN_CLEAN: for (; *s; s++) if ((unsigned char)*s >= 32) sb_putc(&b, *s); break;
    case FN_CONCATENATE: for (int i = 0; i < n; i++) sb_puts(&b, to_text(&a[i])); break;
    case FN_FIND: case FN_SEARCH: {
        const char *t = to_text(&a[1]), *et = t + strlen(t); size_t l = strlen(s);
        p = ARGN(2, 1); if (e || p < 1) return err(e ? e : E_VALUE);
        int i = (int)p;
        for (t = uat(t, p - 1); ; i++) {
            if (fn == FN_FIND) { if (!strncmp(t, s, l)) return num(i); }
            else { char *w = take(&g_tmp, l + 2); if (!w) return err(E_VALUE); memcpy(w, s, l); w[l] = '*'; if (like(t, et, w, w + l + 1)) return num(i); }
            if (t >= et) return err(E_VALUE);
            utf8_next(&t, et);
        } }
    case FN_SUBSTITUTE: {
        const char *f = to_text(&a[1]), *t = to_text(&a[2]); size_t l = strlen(f); int k = 0;
        p = ARGN(3, 0); if (e) return err(e);
        if (!l) return text(s);
        while (*s) { if (!strncmp(s, f, l) && (++k == (int)p || !p)) { sb_puts(&b, t); s += l; } else if (!strncmp(s, f, l)) { sb_add(&b, s, l); s += l; } else sb_putc(&b, *s++); }
        break; }
    case FN_REPLACE: p = ARGN(1, 1); if (e) return err(e); q = ARGN(2, 0); if (e || p < 1 || q < 0) return err(e ? e : E_VALUE); u = uat(s, floor(p) - 1); sb_add(&b, s, (size_t)(u - s)); sb_puts(&b, to_text(&a[3])); sb_puts(&b, uat(u, floor(q))); break;
    case FN_REPT: p = ARGN(1, 0); if (e || p < 0 || p * strlen(s) > 32767) return err(e ? e : E_VALUE); for (int i = 0; i < (int)p; i++) sb_puts(&b, s); break;
    case FN_TEXT: if (a[0].t == C_STR && to_num(&a[0], &p)) { fmt_text(to_text(&a[1]), s, &b); break; } if ((e = to_num(&a[0], &p))) return err(e); if (!*to_text(&a[1])) return text(""); fmt_num(to_text(&a[1]), p, 0, &b, 0); break;
    case FN_FIXED: { char f[40] = "#,##0"; int k = 0; p = ARGN(0, 0); if (e) return err(e); q = ARGN(1, 2); if (e) return err(e); if (n > 2) to_bool(&a[2], &k); if (k) strcpy(f, "0"); if (q > 0) { strcat(f, "."); for (int i = 0; i < q && i < 20; i++) strcat(f, "0"); } fmt_num(f, round_at(p, q, 0), 0, &b, 0); break; }
    case FN_VALUE: e = to_num(&a[0], &p); return e ? err(e) : num(p);
    case FN_EXACT: return boolean(!strcmp(s, to_text(&a[1])));
    case FN_CHAR: p = ARGN(0, 0); if (e || p < 1 || p > 255) return err(e ? e : E_VALUE); sb_utf8(&b, p == 128 ? 0x20AC : (uint32_t)p); break;
    case FN_CODE: if (!*s) return err(E_VALUE); { uint32_t c = utf8_next(&s, en); return num(c == 0x20AC ? 128 : c < 256 ? c : 63); }
    case FN_T: return a[0].t == C_STR ? a[0] : text("");
    case FN_ADDRESS: {
        p = ARGN(0, 1); if (e) return err(e); q = ARGN(1, 1); if (e) return err(e); double k = ARGN(2, 1);
        if (e || p < 1 || q < 1 || p > MAXR || q > MAXC) return err(e ? e : E_VALUE);
        if (n > 4 && a[4].t != C_NONE) { sb_puts(&b, to_text(&a[4])); sb_putc(&b, '!'); }
        if (k == 1 || k == 3) sb_putc(&b, '$');
        ref_name(&b, -1, (int)q - 1);
        if (k == 1 || k == 2) sb_putc(&b, '$');
        ref_name(&b, (int)p - 1, -1);
        break; }
    default: return err(E_NAME);
    }
    o = take(&g_tmp, b.n + 1);
    if (o && b.n) memcpy(o, b.p, b.n);
    v = text(o ? o : "");
    sb_free(&b);
    return v;
}
static val_t call_money(int fn, const val_t *a, int n)
{
    int e = 0; double t_, r = ARGN(0, 0); if (e) return err(e);
    double b = ARGN(1, 0); if (e) return err(e);
    double c = ARGN(2, 0); if (e) return err(e);
    double d = ARGN(3, 0); if (e) return err(e);
    double t = ARGN(4, 0); if (e) return err(e);
    t = t != 0;
    if (fn == FN_NPER) { if (r == 0) return b == 0 ? err(E_DIV) : num(-(c + d) / b); double k = b * (1 + r * t) / r, z = (k - d) / (c + k); return z <= 0 ? err(E_NUM) : num(log(z) / log(1 + r)); }
    double g = pow(1 + r, b), an = r == 0 ? b : (g - 1) / r * (1 + r * t);
    if (fn == FN_PMT) return an == 0 ? err(E_NUM) : num(-(c * g + d) / an);
    if (fn == FN_PV) return num(-(d + c * an) / g);
    return num(-(d * g + c * an));                           /* FV: c payment, d now */
}
static val_t call_one(int fn, const val_t *a, int n)
{
    int e = 0, b; double t_, p, q;
    switch (fn) {                                           /* these look at errors themselves */
    case FN_ISBLANK: return boolean(a[0].t == C_NONE);
    case FN_ISNUMBER: return boolean(a[0].t == C_NUM);
    case FN_ISTEXT: return boolean(a[0].t == C_STR);
    case FN_ISNONTEXT: return boolean(a[0].t != C_STR);
    case FN_ISLOGICAL: return boolean(a[0].t == C_BOOL);
    case FN_ISERROR: return boolean(a[0].t == C_ERR);
    case FN_ISERR: return boolean(a[0].t == C_ERR && a[0].n != E_NA);
    case FN_ISNA: return boolean(a[0].t == C_ERR && a[0].n == E_NA);
    }
    for (int i = 0; i < n; i++) if (a[i].t == C_ERR) return a[i];
    if (fn >= FN_LEN && fn <= FN_FIXED && fn != FN_N) return call_text(fn, a, n);
    if (fn == FN_ADDRESS) return call_text(fn, a, n);
    if (fn >= FN_DATE && fn <= FN_TIMEVALUE) return call_date(fn, a, n);
    if (fn >= FN_PMT && fn <= FN_NPER) return call_money(fn, a, n);
    switch (fn) {
    case FN_TRUE: return boolean(1);
    case FN_FALSE: return boolean(0);
    case FN_NA: return err(E_NA);
    case FN_PI: return num(3.14159265358979323846);
    case FN_RAND: return num(((uint32_t)hv_random(1 << 30) + hv_random(1 << 20) / 1048576.0) / 1073741824.0);
    case FN_TODAY: return num(floor(now_num()));
    case FN_NOW: return num(now_num());
    case FN_NOT: return (e = to_bool(&a[0], &b)) ? err(e) : boolean(!b);
    case FN_N: return a[0].t == C_NUM || a[0].t == C_BOOL ? num(a[0].n) : num(0);
    }
    p = ARGN(0, 0); if (e) return err(e);
    q = ARGN(1, 0); if (e) return err(e);
    switch (fn) {
    case FN_ABS: return num(fabs(p));
    case FN_SIGN: return num(p > 0 ? 1 : p < 0 ? -1 : 0);
    case FN_SQRT: return p < 0 ? err(E_NUM) : num(sqrt(p));
    case FN_POWER: return binary('^', num(p), num(q));
    case FN_EXP: return num(exp(p));
    case FN_LN: return p <= 0 ? err(E_NUM) : num(log(p));
    case FN_LOG: if (n < 2) q = 10; if (p <= 0 || q <= 0) return err(E_NUM); if (q == 1) return err(E_DIV); return num(q == 10 ? log10(p) : log(p) / log(q));
    case FN_LOG10: return p <= 0 ? err(E_NUM) : num(log10(p));
    case FN_MOD: { if (q == 0) return err(E_DIV); double r = p - q * floor(p / q); if (fabs(r) < fabs(q) * 1e-14 || fabs(r - q) < fabs(q) * 1e-14) r = 0; return num(r); }
    case FN_QUOTIENT: return q == 0 ? err(E_DIV) : num(trunc(p / q));
    case FN_INT: return num(floor(p + fabs(p) * 2e-16));
    case FN_TRUNC: case FN_ROUNDDOWN: return num(round_at(p, q, -1));
    case FN_ROUND: return num(round_at(p, q, 0));
    case FN_ROUNDUP: return num(round_at(p, q, 1));
    case FN_MROUND: return q == 0 ? num(0) : p * q < 0 ? err(E_NUM) : num(floor(p / q + .5 + 1e-12) * q);
    case FN_CEILING: case FN_FLOOR: { if (n < 2) q = 1; if (q == 0) return fn == FN_CEILING ? num(0) : err(E_DIV); if (p > 0 && q < 0) return err(E_NUM); double k = p / q; k = round_at(k, 0, 0) != 0 && fabs(k - floor(k + .5)) < 1e-12 * fabs(k) ? floor(k + .5) : q < 0 || fn == FN_FLOOR ? floor(k) : ceil(k); if (q < 0) k = fn == FN_CEILING ? ceil(p / q) : floor(p / q); return num(k * q); }
    case FN_EVEN: case FN_ODD: { double s = p < 0 ? -1 : 1, k = ceil(fabs(p)); if (fn == FN_EVEN ? fmod(k, 2) != 0 : fmod(k, 2) == 0) k++; return num(s * k); }
    case FN_RANDBETWEEN: p = ceil(p); q = floor(q); return q < p ? err(E_NUM) : q - p < 1 << 30 ? num(p + hv_random((int)(q - p) + 1)) : num(p + floor(hv_random(1 << 30) / 1073741824.0 * (q - p + 1)));
    case FN_SIN: return num(sin(p));
    case FN_COS: return num(cos(p));
    case FN_TAN: return num(tan(p));
    case FN_ASIN: return fabs(p) > 1 ? err(E_NUM) : num(asin(p));
    case FN_ACOS: return fabs(p) > 1 ? err(E_NUM) : num(acos(p));
    case FN_ATAN: return num(atan(p));
    case FN_ATAN2: return p == 0 && q == 0 ? err(E_DIV) : num(atan2(q, p));
    case FN_SINH: return num(sinh(p));
    case FN_COSH: return num(cosh(p));
    case FN_TANH: return num(tanh(p));
    case FN_DEGREES: return num(p * 180 / 3.14159265358979323846);
    case FN_RADIANS: return num(p * 3.14159265358979323846 / 180);
    case FN_FACT: { double r = 1; if (p < 0 || p > 170) return err(E_NUM); for (int i = 2; i <= (int)p; i++) r *= i; return num(r); }
    case FN_COMBIN: case FN_PERMUT: { double r = 1; p = floor(p); q = floor(q); if (p < 0 || q < 0 || q > p || q > 100000) return err(E_NUM); if (fn == FN_COMBIN && q > p - q) q = p - q; for (int i = 0; i < (int)q; i++) { r *= p - i; if (fn == FN_COMBIN) r = floor(r / (i + 1) + .5 * (r < 1e15)); } return num(r); }
    case FN_ISEVEN: return boolean(fmod(floor(fabs(p)), 2) == 0);
    case FN_ISODD: return boolean(fmod(floor(fabs(p)), 2) != 0);
    }
    return err(E_NAME);
}
/* f(a, b, ...) for every place of the largest of them */
static val_t spread(int fn, val_t *a, int n)
{
    int r = 1, c = 1; val_t b[20];
    if (n > 20) return err(E_VALUE);
    for (int i = 0; i < n; i++) { int y = many(&a[i]) ? rows_in(&a[i]) : 1, x = many(&a[i]) ? cols_in(&a[i]) : 1; if (y > r) r = y; if (x > c) c = x; }
    val_t t = table(r, c);
    if (t.t != V_ARR) return t;
    for (int y = 0; y < r && !g_abort; y++) for (int x = 0; x < c; x++) {
        for (int i = 0; i < n; i++) b[i] = at(&a[i], rows_of(&a[i]) == 1 ? 0 : y, cols_of(&a[i]) == 1 ? 0 : x);
        t.m.v[y * c + x] = fn < 0 ? binary(-fn, b[0], b[1]) : call_one(fn, b, n);
    }
    return t;
}
static val_t lazy(const node_t *x, const ctx_t *c)
{
    val_t v, w; int e, b; double p;
    switch (x->fn) {
    case FN_IF: {
        v = eval(x->k[0], c);
        if (c->arr && many(&v)) {
            val_t y = eval(x->k[1], c), z = x->n > 2 ? eval(x->k[2], c) : boolean(0);
            int r = rows_in(&v), k = cols_in(&v);
            val_t t = table(r ? r : 1, k ? k : 1);
            if (t.t == V_ARR) for (int i = 0; i < r; i++) for (int j = 0; j < k; j++) { w = at(&v, i, j); val_t *o = &t.m.v[i * k + j]; if ((e = to_bool(&w, &b))) *o = err(e); else { const val_t *q = b ? &y : &z; *o = at(q, rows_of(q) == 1 ? 0 : i, cols_of(q) == 1 ? 0 : j); } }
            return t;
        }
        v = one(v, c);
        if ((e = to_bool(&v, &b))) return err(e);
        if (!b && x->n < 3) return boolean(0);
        v = eval(x->k[b ? 1 : 2], c);
        return v; }
    case FN_IFERROR: case FN_IFNA:
        v = eval(x->k[0], c);
        w = one(v, c);
        if (w.t == C_ERR && (x->fn == FN_IFERROR || w.n == E_NA)) return g_abort ? w : eval(x->k[1], c);
        return v;
    case FN_IFS:
        for (int i = 0; i + 1 < x->n; i += 2) { v = one(eval(x->k[i], c), c); if ((e = to_bool(&v, &b))) return err(e); if (b) return eval(x->k[i + 1], c); }
        return err(E_NA);
    case FN_SWITCH:
        v = one(eval(x->k[0], c), c);
        if (v.t == C_ERR) return v;
        for (int i = 1; i + 1 < x->n; i += 2) { w = one(eval(x->k[i], c), c); if (w.t == C_ERR) return w; if (!cmp(v, w)) return eval(x->k[i + 1], c); }
        return x->n % 2 == 0 ? eval(x->k[x->n - 1], c) : err(E_NA);
    case FN_CHOOSE:
        v = one(eval(x->k[0], c), c);
        if ((e = to_num(&v, &p))) return err(e);
        return p < 1 || p >= x->n ? err(E_VALUE) : eval(x->k[(int)p], c);
    }
    return err(E_NAME);
}
static __attribute__((noinline)) val_t call(const node_t *x, const ctx_t *c)
{
    ctx_t in = *c;
    int f = FN[x->fn].fl, big = 0;
    if (f & TB) in.arr = 1;
    val_t few[6], *a = x->n <= 6 ? few : take(&g_tmp, sizeof *a * x->n);
    if (!a) return err(E_VALUE);
    for (int i = 0; i < x->n; i++) { a[i] = eval(x->k[i], &in); if (g_abort) return err(E_LOOP); }
    if (!(f & SC)) return call_range(x->fn, a, x->n, &in);
    for (int i = 0; i < x->n; i++) { if (in.arr && many(&a[i])) big = 1; else a[i] = one(a[i], &in); }
    return big ? spread(x->fn, a, x->n) : call_one(x->fn, a, x->n);
}
static val_t eval(const node_t *x, const ctx_t *c)
{
    val_t v;
    if (g_abort || !x) return err(E_VALUE);
    switch (x->op) {
    case N_NUM: return num(x->num);
    case N_BOOL: return boolean(x->num != 0);
    case N_ERR: return err((int)x->num);
    case N_STR: return text(x->s);
    case N_REF: case N_ARR: return x->v;
    case N_MISS: v = num(0); v.t = C_NONE; return v;
    case N_NEG: case N_PCT: {
        v = eval(x->k[0], c);
        if (c->arr && many(&v)) { val_t a[2] = { v, num(x->op == N_NEG ? -1 : 100) }; return spread(x->op == N_NEG ? -'*' : -'/', a, 2); }
        v = one(v, c);
        double n; int e = to_num(&v, &n);
        return e ? err(e) : num(x->op == N_NEG ? -n : n / 100); }
    case N_BIN: {
        val_t a[2];
        a[0] = eval(x->k[0], c); a[1] = eval(x->k[1], c);
        if ((c->arr && (many(&a[0]) || many(&a[1]))) || a[0].t == V_ARR || a[1].t == V_ARR) return spread(-x->fn, a, 2);
        a[0] = one(a[0], c); a[1] = one(a[1], c);
        return binary(x->fn, a[0], a[1]); }
    case N_FN: return FN[x->fn].fl & LZ ? lazy(x, c) : call(x, c);
    }
    return err(E_VALUE);
}

/* ── a cell's formula ── */
static val_t work(form_t *f, int sh, int r, int c)
{
    if (f->epoch != g_epoch) { f->epoch = g_epoch; f->state = S_NEW; }
    if (f->state == S_DONE) return f->val;
    if (f->keep == 1) { f->state = S_DONE; return f->val; }
    if (f->state != S_NEW) return err(E_LOOP);
    if (g_depth >= DEEP) { g_abort = 1; g_need = (job_t){ f, sh, r, c }; return err(E_LOOP); }
    if (f->gen != g_gen || !f->code) {
        int foreign, bad;
        f->code = parse(f->src, sh, &foreign, &bad);
        f->gen = g_gen;
        if ((foreign || bad) && f->keep) { f->keep = 1; f->state = S_DONE; return f->val; }
    }
    if (f->arr > 1 && f->keep) { f->keep = 1; f->state = S_DONE; return f->val; }        /* one formula in many cells: as it came */
    ctx_t x = { sh, r, c, f->arr };
    mark_t m = mark();
    f->state = S_BUSY;
    g_depth++;
    val_t v = f->code ? one(eval(f->code, &x), &x) : err(E_NAME);
    g_depth--;
    if (g_abort) { f->state = S_NEW; release(m); return err(E_LOOP); }
    if (v.t == C_NONE) v = num(0);
    if (v.t == C_STR) v.s = keep(v.s);
    release(m);
    f->val = v;
    f->state = S_DONE;
    return v;
}
val_t form_val(form_t *f, int sh, int r, int c)
{
    if (g_depth || (f->epoch == g_epoch && f->state == S_DONE)) return work(f, sh, r, c);
    static job_t *q; static int cap;
    int n = 1;
    if (!cap) { cap = 256; q = malloc(sizeof *q * (size_t)cap); if (!q) { cap = 0; return err(E_NUM); } }
    q[0] = (job_t){ f, sh, r, c };
    val_t v = err(E_LOOP);
    while (n) {
        job_t j = q[n - 1];
        if (j.f->epoch == g_epoch && j.f->state == S_WAIT) j.f->state = S_NEW;
        v = work(j.f, j.sh, j.r, j.c);
        if (!g_abort) { n--; continue; }
        g_abort = 0;
        j.f->state = S_WAIT;
        if (n == cap) { job_t *t = realloc(q, sizeof *q * (size_t)cap * 2); if (!t) return err(E_NUM); q = t; cap *= 2; }
        q[n++] = g_need;
    }
    return v;
}
void calc_all(void)
{
    for (int s = 0; s < B->n; s++) for (int r = 0; r < B->s[s]->nr; r++) { const row_t *w = B->s[s]->r[r]; if (w) for (int c = 0; c < w->n; c++) if (w->c[c].t == C_FORM) form_val(w->c[c].f, s, r, c); }
}
form_t *form_new(const char *src)
{
    form_t *f = hold(sizeof *f);
    if (f) f->src = keep(src);
    return f;
}

/* ── formulas as text ── */
/* fix: 0 as it was, 1 changed in t, 2 it is gone */
static int rewrite(const char *src, int (*fix)(tok_t *t, void *u), void *u, sb_t *o)
{
    const char *p = src, *was = src;
    int ch = 0;
    for (;;) {
        tok_t t;
        lex(&p, &t);
        sb_add(o, was, (size_t)(t.a - was));
        was = t.b;
        if (t.t == T_END) break;
        int r = t.t == T_REF ? fix(&t, u) : 0;
        if (!r) sb_add(o, t.a, (size_t)(t.b - t.a)); else { ch = 1; if (r == 1) ref_out(&t, o); else { if (t.sa) sb_add(o, t.sa, (size_t)(t.sb - t.sa)); sb_puts(o, "#REF!"); } }
    }
    return ch;
}
typedef struct { int dr, dc; } shift_t;
static int fix_shift(tok_t *t, void *u)
{
    shift_t *s = u;
    if (t->kind != 3) { if (!(t->abs & 1)) t->c0 += s->dc; if (!(t->abs & (t->kind ? 4 : 1))) t->c1 += s->dc; }
    if (t->kind != 2) { if (!(t->abs & 2)) t->r0 += s->dr; if (!(t->abs & (t->kind ? 8 : 2))) t->r1 += s->dr; }
    return t->r0 < 0 || t->r1 < 0 || t->c0 < 0 || t->c1 < 0 || t->r0 >= MAXR || t->r1 >= MAXR || t->c0 >= MAXC || t->c1 >= MAXC ? 2 : 1;
}
void form_shift(const char *src, int dr, int dc, sb_t *o) { shift_t s = { dr, dc }; rewrite(src, fix_shift, &s, o); }
typedef struct { int own, sh, rows, at, n; } move_t;
static int fix_move(tok_t *t, void *u)
{
    move_t *m = u;
    if (sheet_of(t, m->own) != m->sh || t->kind == (m->rows ? 2 : 3)) return 0;
    int *a = m->rows ? &t->r0 : &t->c0, *b = m->rows ? &t->r1 : &t->c1, k = -m->n, a0 = *a, b0 = *b, lim = m->rows ? MAXR : MAXC;
    if (m->n > 0) { if (*a >= m->at) *a += m->n; if (*b >= m->at) *b += m->n; if (*a >= lim) return 2; if (*b >= lim) *b = lim - 1; }
    else {
        int ain = *a >= m->at && *a < m->at + k, bin = *b >= m->at && *b < m->at + k;
        if (ain && bin) return 2;
        *a = ain ? m->at : *a >= m->at + k ? *a - k : *a;
        *b = bin ? m->at - 1 : *b >= m->at + k ? *b - k : *b;
    }
    return *a != a0 || *b != b0;
}
int form_move(const char *src, int own, const char *sheet, int rows, int at, int n, sb_t *o)
{
    move_t m = { own, sheet_find(B, sheet, strlen(sheet)), rows, at, n };
    return rewrite(src, fix_move, &m, o);
}
int form_rename(const char *src, const char *was, const char *now, sb_t *o)
{
    const char *p = src, *q = src;
    int ch = 0, sh = sheet_find(B, was, strlen(was));
    for (;;) {
        tok_t t;
        lex(&p, &t);
        sb_add(o, q, (size_t)(t.a - q));
        q = t.b;
        if (t.t == T_END) break;
        if (!t.sa || sheet_of(&t, -1) != sh) { sb_add(o, t.a, (size_t)(t.b - t.a)); continue; }
        ch = 1;
        if (!now) { sb_puts(o, "#REF!"); continue; }
        sb_putc(o, '\'');
        for (const char *s = now; *s; s++) { sb_putc(o, *s); if (*s == '\'') sb_putc(o, '\''); }
        sb_puts(o, "'!");
        sb_add(o, t.sb, (size_t)(t.b - t.sb));
    }
    return ch;
}
int form_refs(const char *src, int sh, fref_t *o, int max)
{
    const char *p = src;
    int n = 0;
    while (n < max) {
        tok_t t;
        lex(&p, &t);
        if (t.t == T_END) break;
        if (t.t != T_REF) continue;
        o[n].a = (int)(t.a - src); o[n].b = (int)(t.b - src); o[n].sh = sheet_of(&t, sh);
        o[n].r = (rng_t){ t.r0 < t.r1 ? t.r0 : t.r1, t.r0 < t.r1 ? t.r1 : t.r0, (int16_t)(t.c0 < t.c1 ? t.c0 : t.c1), (int16_t)(t.c0 < t.c1 ? t.c1 : t.c0) };
        n++;
    }
    return n;
}
void form_out(const char *src, sb_t *o)
{
    const char *p = src, *was = src, *nm;
    int w;
    for (;;) {
        tok_t t;
        lex(&p, &t);
        sb_add(o, was, (size_t)(t.a - was));
        was = t.b;
        if (t.t == T_END) break;
        if (t.t == T_NAME && *p == '(' && fn_find(t.a, (size_t)(t.b - t.a), &nm, &w) >= 0 && w && strncasecmp(t.a, "_xlfn.", 6)) sb_puts(o, "_xlfn.");
        sb_add(o, t.a, (size_t)(t.b - t.a));
    }
}
int form_in(const char *typed, sb_t *o, char *why, int cap)
{
    const char *p = typed, *was = typed, *nm;
    int w, open = 0, quote = 0, curly = 0;
    why[0] = 0;
    for (const char *s = typed; *s; s++) if (*s == '"') quote ^= 1;
    if (quote) { snprintf(why, (size_t)cap, "A \" is missing."); return 0; }
    for (;;) {
        tok_t t;
        lex(&p, &t);
        sb_add(o, was, (size_t)(t.a - was));
        was = t.b;
        if (t.t == T_END) break;
        size_t n = (size_t)(t.b - t.a);
        if (t.t == T_REF) {
            if (t.sa) { int sh = sheet_of(&t, -1); if (sh < 0) { snprintf(why, (size_t)cap, "There is no sheet %.*s.", (int)(t.sb - t.sa - 1), t.sa); return 0; } }
            ref_out(&t, o);
        } else if (t.t == T_NAME && *p == '(') {
            if (fn_find(t.a, n, &nm, &w) < 0) { snprintf(why, (size_t)cap, "Sheets doesn't know %.*s.", n > 40 ? 40 : (int)n, t.a); return 0; }
            sb_puts(o, nm);
        } else if (t.t == T_NAME && !t.sa && (same("true", t.a, n) || same("false", t.a, n) || same("waar", t.a, n) || same("onwaar", t.a, n))) sb_puts(o, n == 4 ? "TRUE" : "FALSE");
        else if (t.t == T_OP && t.op == ';' && !curly) sb_putc(o, ',');
        else if (t.t == T_OP && t.op == ',' && !open && o->n && o->p[o->n - 1] >= '0' && o->p[o->n - 1] <= '9' && *p >= '0' && *p <= '9') sb_putc(o, '.');     /* 1,5 */
        else sb_add(o, t.a, n);
        if (t.t == T_OP && (t.op == '{' || t.op == '}')) curly = t.op == '{';
        if (t.t == T_OP && t.op == '(') open++;
        if (t.t == T_OP && t.op == ')') open--;
    }
    while (open-- > 0) sb_putc(o, ')');
    sb_putc(o, 0); o->n--;
    ps_t s = { o->p, { 0 }, B->act, 0, 0, 0 };
    next(&s);
    expr(&s, 0);
    if (s.bad == 2) snprintf(why, (size_t)cap, "A function has too few or too many parts between its brackets.");
    else if (s.bad || s.t.t != T_END) snprintf(why, (size_t)cap, "This formula isn't complete, or a sign is missing in it.");
    return !why[0];
}
/* the look of a result in a cell that has none: that of what it is made of */
static const char *look_of(const node_t *x, int sh)
{
    if (!x) return 0;
    if (x->op == N_REF) { const char *f = B->st[cell_st(B->s[x->v.a.sh], x->v.a.r0, x->v.a.c0)].fmt; return strcmp(f, "General") && strcmp(f, "@") ? f : 0; }
    if (x->op == N_NEG) return look_of(x->k[0], sh);
    if (x->op == N_BIN) {
        const char *a = look_of(x->k[0], sh), *b = look_of(x->k[1], sh);
        int da = a && fmt_isdate(a), db = b && fmt_isdate(b);
        if (x->fn == '-' && da && db) return strchr(a, 'd') ? 0 : a;
        if (x->fn == '+' || x->fn == '-') return a ? a : b;
        if ((x->fn == '*' || x->fn == '/') && !da && !db) { if (a && b) return x->fn == '*' ? (strchr(a, '%') ? b : a) : 0; return a && strchr(a, '%') ? 0 : a ? a : b && strchr(b, '%') ? 0 : x->fn == '*' ? b : 0; }
        return 0;
    }
    if (x->op != N_FN) return 0;
    switch (x->fn) {
    case FN_TODAY: case FN_DATE: case FN_EDATE: case FN_EOMONTH: case FN_WORKDAY: case FN_DATEVALUE: return "dd-mm-yyyy";
    case FN_NOW: return "dd-mm-yyyy h:mm";
    case FN_TIME: case FN_TIMEVALUE: return "h:mm";
    case FN_SUM: case FN_AVERAGE: case FN_MIN: case FN_MAX: case FN_MEDIAN: case FN_ROUND: case FN_ABS: case FN_LARGE: case FN_SMALL: case FN_SUMIFS: case FN_IFERROR: return look_of(x->k[0], sh);
    case FN_IF: return look_of(x->k[1], sh);
    case FN_SUMIF: return look_of(x->k[x->n - 1], sh);
    }
    return 0;
}
const char *form_look(form_t *f, int sh) { return f->code && f->gen == g_gen ? look_of(f->code, sh) : 0; }

/* book.h -- a workbook: sheets of cells, their looks and formulas.

   A sheet is a list of rows, a row its cells from column A on. Sheets and
   rows are counted (ref) and shared: a step of undo keeps the sheets as
   they were, and only what is changed after that is copied (sheet_w,
   cell_w). Text and formulas are kept until the workbook closes. */
#ifndef BOOK_H
#define BOOK_H
#include "../../writer/src/buf.h"
#include "../../writer/src/zip.h"
#include "../../writer/src/xml.h"

#define MAXR 1048576
#define MAXC 16384

enum { C_NONE, C_NUM, C_STR, C_BOOL, C_ERR, C_FORM };
enum { E_NULL = 1, E_DIV, E_VALUE, E_REF, E_NAME, E_NUM, E_NA, E_LOOP };

typedef struct str { struct str *next; uint32_t hash; int si, len; char s[]; } str_t;     /* si: its place in the file's list of texts, or -1 */
#define STR(p) ((str_t *)(void *)((char *)(uintptr_t)(p) - offsetof(str_t, s)))

/* a value: of a cell, or while a formula is worked out */
enum { V_REF = 6, V_ARR = 7 };
typedef struct val {
    uint8_t t;                                      /* C_... or V_... */
    union {
        double n;                                   /* also C_BOOL and C_ERR */
        const char *s;
        struct { int32_t r0, r1; int16_t c0, c1, sh; } a;
        struct { struct val *v; int32_t rows, cols; } m;
    };
} val_t;

typedef struct form {
    const char *src;                                /* without the =, functions in English, commas */
    struct node *code; uint32_t gen;                /* made when needed; see calc.c */
    uint32_t epoch; uint8_t state;                  /* when val was worked out */
    uint8_t arr;                                    /* {=...}: every range in it is a table */
    uint8_t keep;                                   /* something in it is not known here: the value of the file stays */
    uint8_t kind;                                   /* a hint for the look of the result: FK_... */
    const char *aref;                               /* arr: the cells it fills */
    val_t val;
} form_t;

typedef struct { uint8_t t; uint16_t st; union { double n; const char *s; form_t *f; }; } cell_t;
typedef struct { int ref; int n, cap; uint16_t st, h; uint8_t hasst, hidden, ownh; cell_t c[]; } row_t;      /* h: 1/20 point, 0 the normal height */
typedef struct { int32_t w; uint16_t st; uint8_t hidden, own; } col_t;                            /* w: 1/256 of a digit */
typedef struct { int32_t r0, r1; int16_t c0, c1; } rng_t;

typedef struct sheet {
    int      ref;
    const char *name;
    row_t  **r; int nr, cr;
    col_t   *c; int nc;
    rng_t   *m; int nm;                             /* merged */
    int      defh; int32_t defw;
    int      fr, fc;                                /* rows and columns that stay in view */
    uint8_t  hidden, nogrid, across;                /* across: printed sideways */
    int      zoom;
    int32_t  cr0; int16_t cc0;                      /* the cell it was saved at */
    const char *part, *rid;                         /* where it is in the file; 0 for a new one */
    int      id;
} sheet_t;

typedef struct { uint8_t on; uint32_t c; } line_t;                /* on: 0 none, 1 thin, 2 medium, 3 thick, 4 dashed, 5 dotted, 6 double, 7 hair */
#define NOCOL 0xFF000000u
typedef struct {
    const char *font; int16_t size;                 /* 1/20 point... in half points */
    uint8_t bold, italic, under, strike;
    uint32_t color, fill;                           /* NOCOL: the usual one */
    line_t l[4];                                    /* left right top bottom */
    uint8_t ha, va, wrap, indent;                   /* ha: 0 by kind 1 left 2 centre 3 right 4 across; va: 0 bottom 1 centre 2 top */
    const char *fmt;                                /* the number format */
    int32_t base;                                   /* the file's xf it was read from or made out of */
    uint8_t own;                                    /* not exactly that one any more */
} style_t;
typedef struct { const char *name, *src; int sheet; const char *attr; form_t *f; } name_t;      /* sheet: -1 for all */

typedef struct { sheet_t **s; int n, act; name_t *nm; int nnm; rng_t sel; int32_t r; int16_t c; } snap_t;
typedef struct {
    sheet_t **s; int n, act;
    rng_t    sel; int32_t r; int16_t c;             /* what is selected, and the cell of it that is typed in */
    name_t  *nm; int nnm;
    style_t *st; int nst, cst;
    zip_t    z; int has;                            /* the file it came from */
    char    *sst; size_t nsst; int nsi;             /* sharedStrings.xml of it */
    int      date1904;
    snap_t   un[100]; int nun, at;                  /* undo: at of nun; what comes after can be done again */
    uint32_t edits; int changed; int nextid;
    char     sep;                                   /* .csv */
} book_t;
extern book_t *B;

/* keeping text */
const char *keep_n(const char *s, size_t n);
const char *keep(const char *s);
const char *keep_si(const char *s, size_t n, int si);          /* one with looks inside: not shared with plain text */
void *hold(size_t n);                               /* zeroed, until the workbook closes */
extern int g_nomem;

book_t *book_new(void);
void    book_base(book_t *b);                       /* an empty sheet, the usual styles */
void    book_free(book_t *b);
sheet_t *sheet_new(book_t *b, const char *name);
int     sheet_add(book_t *b, int at, sheet_t *s);
sheet_t *sheet_w(book_t *b, int i);                 /* to change it */
row_t  *row_w(sheet_t *s, int r);
const cell_t *cell_at(const sheet_t *s, int r, int c);         /* 0: empty and plain */
cell_t *cell_w(sheet_t *s, int r, int c);
val_t   cell_val(int sh, int r, int c);             /* its value now; C_NONE for empty */
int     cell_st(const sheet_t *s, int r, int c);    /* with the row's and the column's look */
int     col_w256(const sheet_t *s, int c);
col_t  *col_get(sheet_t *s, int c);                 /* to change it */
int     row_h20(const sheet_t *s, int r);
void    used(const sheet_t *s, int *rows, int *cols);
int     style_id(book_t *b, const style_t *s);
int     sheet_find(const book_t *b, const char *name, size_t n);

/* a step of undo: begin before the change, with everything it needs */
void edit(book_t *b);
extern int g_group;
void edit_undo(book_t *b), edit_redo(book_t *b);

/* editing (edit() is done here) */
void set_text(int r, int c, const char *text);      /* what was typed */
void put_cell(sheet_t *s, int r, int c, const char *text);     /* the same, without undo */
void clear_range(rng_t a, int looks);
void rows_ins(int at, int n), rows_del(int at, int n), cols_ins(int at, int n), cols_del(int at, int n);
void set_looks(rng_t a, void (*f)(style_t *s, int v), int v);
void set_lines(rng_t a, int kind, uint32_t color);
void merge(rng_t a), unmerge(rng_t a);
const rng_t *merged(const sheet_t *s, int r, int c);
void sort_range(rng_t a, int col, int down);
void fill_range(rng_t from, rng_t to);
void paste_cells(const sheet_t *from, rng_t a, int r, int c, int cut, int what);       /* what: 0 all, 1 values, 2 looks */
void sheet_rename(int i, const char *name), sheet_del(int i), sheet_copy_of(int i), sheet_move(int i, int to);
void cell_edit_text(const sheet_t *s, int r, int c, sb_t *o);  /* as it is typed */

/* calc.c */
void    calc_dirty(void);                           /* values changed */
void    calc_regen(void);                           /* rows, sheets or names changed: formulas are read again */
void    calc_all(void);
form_t *form_new(const char *src);                  /* from a file, or from form_in */
int     form_in(const char *typed, sb_t *out, char *why, int cap);       /* what a person typed after the =; 0 and why */
void    form_out(const char *src, sb_t *o);         /* for the file: _xlfn. */
val_t   form_val(form_t *f, int sh, int r, int c);
void    form_shift(const char *src, int dr, int dc, sb_t *o);  /* copied dr rows down, dc right */
/* rows or columns put in (n > 0) or taken out at at, in sheet sh; own: the formula's sheet. 1 if it changed */
int     form_move(const char *src, int own, const char *sheet, int rows, int at, int n, sb_t *o);
int     form_rename(const char *src, const char *was, const char *now, sb_t *o);       /* now 0: the sheet is gone */
const char *fn_help(const char *name, size_t n);    /* "SUM(number, ...)" */
const char *fn_begins(const char *s, size_t n, int k);         /* the k'th function whose name begins so */
typedef struct { int a, b; rng_t r; int sh; } fref_t;          /* a..b: where in the text */
int     form_refs(const char *src, int sh, fref_t *o, int max);
const char *form_look(form_t *f, int sh);           /* the number format its parts have, or 0 */
const char *err_text(int e);
void    ref_name(sb_t *o, int r, int c);
int     ref_read(const char *s, int *r, int *c);    /* "B12"; how long, or 0 */

/* numfmt.c */
#define FMT_COLOR(x) ((x) >> 8)
void    fmt_num(const char *fmt, double v, int chars, sb_t *o, uint32_t *color);     /* chars: room, for General; 0: all of it */
int     fmt_text(const char *fmt, const char *s, sb_t *o);     /* the @ part */
void    fmt_val(const style_t *s, const val_t *v, int chars, sb_t *o, uint32_t *color);
int     fmt_isdate(const char *fmt);
const char *fmt_builtin(int id);
int     fmt_builtin_id(const char *fmt);            /* -1 */
void    num_text(double v, sb_t *o);                /* every digit there is */
int     parse_input(const char *s, double *v, const char **fmt);         /* a number, a date, 5%, EUR 3; 0: text */
void    date_of(double v, int *y, int *m, int *d);
double  date_num(int y, int m, int d);
double  now_num(void);

/* files */
book_t *xlsx_read(uint8_t *file, size_t n, char *why, int cap);
int     xlsx_write(book_t *b, sb_t *out);
book_t *csv_read(const char *s, size_t n);
void    csv_write(book_t *b, sb_t *o);
#endif

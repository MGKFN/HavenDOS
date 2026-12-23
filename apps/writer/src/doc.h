/* doc.h -- a document in memory.

   It is a list of paragraphs. A paragraph is a list of characters, each
   with the number of its format; a picture, or something Writer cannot
   show, is one character (OBJ) with the number of an object. Tables are
   not nested in the list: a paragraph says in which table, row and cell it
   stands, and the paragraphs of a cell follow each other.

   What a .docx says that Writer does not understand is kept as it was
   ("extra", "raw") and written back when the document is saved.

   Measures are twips (1/20 point) in the document, as in Word, and
   1/160 point (8 to a twip) in the layout. */
#ifndef DOC_H
#define DOC_H
#include <haven.h>
#include "buf.h"
#include "zip.h"
#include "xml.h"
#include "font.h"

#define OBJ   0xFFFCu
#define BRK_L 0x0Bu                  /* a new line in the same paragraph */
#define BRK_P 0x0Cu                  /* a new page */
#define AUTO  0xFF000000u            /* the text colour "automatic" */
#define LU    8                      /* layout units in a twip */

typedef struct { uint32_t c; uint16_t f, o; } ch_t;

typedef struct {                     /* a character's format */
    uint8_t  bold, italic, under, strike, vert, caps, hidden, pad;   /* vert: 1 raised, 2 lowered; under: 1 a line, 2.. other kinds */
    uint32_t color, mark;            /* mark: the colour behind it, 0 for none, else 0x01RRGGBB */
    int16_t  font, size;             /* a name in the pool; half points */
    int16_t  rstyle, wrap, extra;    /* a character style's id, <w:hyperlink ..> and the like around it, properties kept as they were */
    int16_t  pad2;
} cf_t;
typedef struct {                     /* a paragraph's */
    int16_t  style, num, extra, tabs;
    uint8_t  align, lvl, lrule, keepnext, pagebefore, tight, pad; int16_t bdr, pad2;  /* bdr: <w:pBdr>, lines around it; align: 0 left 1 centre 2 right 3 both; lrule: 0 times, 1 exactly, 2 at least */
    int32_t  left, right, first, before, after, line;                 /* line: 240 is single */
    uint32_t shade;                  /* like mark */
} pf_t;
typedef struct { int a, b, x, w, h, asc, gap, page, y; uint8_t first, last, hard; } line_t;   /* a..b of the paragraph; gap: 1/256 units more on every space */
typedef struct {
    ch_t   *t; int n, cap;
    pf_t    pf;
    uint16_t endf;                   /* the format of the paragraph mark: what is typed in an empty one */
    int16_t raw;                     /* a block that is only kept: its XML */
    int     tbl, row, cell;          /* tbl 0: in no table */
    /* the layout */
    line_t *ln; int nln, cln, wide;  /* wide: the width it was laid out for, 0: do it again */
    int     px, label;               /* where its cell begins; its number in a list, as shown */
    char    ltext[24];
} para_t;

typedef struct { int16_t pr; int span, vm, w; uint32_t shade; } cell_t;  /* vm: 1 begins a cell over several rows, 2 goes on in it */
typedef struct { int16_t pr; int head, n; cell_t *c; int p0, y0, p1, y1; } row_t;   /* p, y: where it stands */
typedef struct { int16_t pr; int lines, ncol, *col, nrow; row_t *r; int x; } table_t;
enum { O_IMG, O_CHIP, O_HIDE, O_PAGE, O_PAGES, O_NOTE };
typedef struct { uint8_t kind, outer; int w, h, img; int raw; char label[20]; } obj_t;  /* outer: stands beside the runs, not in one; w h in twips */
typedef struct { char part[64], rid[16]; uint8_t *data; size_t n; hv_image *im, *small; int bad, isnew; } img_t;

typedef struct { char id[40], name[40]; int based, kind, done, dflt; pf_t pf; cf_t cf; const xn_t *x; } style_t;   /* kind: 0 paragraph, 1 character */
typedef struct { char fmt[14], text[24]; int start, left, first; int bullet; int font; } lvl_t;
typedef struct { int id; lvl_t l[9]; } absnum_t;
typedef struct { int id, abs, start[9]; int isnew; } num_t;           /* start: -1, or where this list begins */
typedef struct { int pos; uint8_t kind, dots; } tab_t;                /* kind: 0 left 1 centre 2 right */
typedef struct { int n; tab_t t[16]; } tabs_t;

typedef struct { int p, i; } pos_t;
typedef struct { int at, nold, nnew; para_t **old; pos_t c, a; int typing; } undo_t;

typedef struct {
    para_t **p; int n, cap;
    cf_t   *cf; int ncf, ccf;
    char  **s; int ns, cs;           /* the pool of names and kept XML; 0 is "" */
    style_t *st; int nst, cst;
    obj_t  *ob; int nob, cob;
    img_t  *im; int nim, cim;
    table_t *tb; int ntb, ctb;       /* never changed once used: a changed table is a new one, so undo works */
    absnum_t *ab; int nab;
    num_t  *nu; int nnu;
    tabs_t *ts; int nts;
    int     pw, ph, ml, mr, mt, mb, mhead, mfoot, titlepg, deftab;    /* the paper, twips */
    int     sumgap;                  /* the space between paragraphs: both added (old documents), not the larger */
    para_t **hf[4]; int nhf[4]; char hfpart[4][64];                   /* header, footer, and those of the first page */
    int     hfnew[4];                /* made here: written when saving */
    zip_t   z; int haszip;
    char    docpart[64], *pre, *sect;                                 /* the root's start tag with what is before it; <w:sectPr> */
    char    major[40], minor[40];
    int     lost;                    /* things in it that are kept but not shown */
    /* the layout */
    int     npages, hfh[4];          /* how high the headers and footers are */
    int     laid;
    void   *looks; int nlooks;       /* layout.c: formats, worked out */
    /* editing */
    undo_t  un[300]; int nun, cun;   /* done: 0..cun, undone: cun..nun */
    pos_t   c, a;                    /* the caret, and where the selection began */
    int     changed;
    uint32_t edits;
} doc_t;

/* doc.c */
doc_t *doc_new(void);
void   doc_free(doc_t *d);
int    d_str(doc_t *d, const char *s, size_t n);
int    d_cf(doc_t *d, const cf_t *f);
int    d_style(doc_t *d, const char *id);              /* by id, -1 */
int    d_style_named(doc_t *d, const char *name);      /* by Word's own English name, in any letters */
int    d_obj(doc_t *d, const obj_t *o);
int    d_tabs(doc_t *d, const tabs_t *t);
int    d_table(doc_t *d, const table_t *t);            /* a copy; its number */
para_t *para_new(doc_t *d, int style);
para_t *para_copy(const para_t *p);
void   para_free(para_t *p);
int    para_ins(para_t *p, int at, const ch_t *t, int n);
void   para_del(para_t *p, int at, int n);
int    list_ins(para_t ***l, int *n, int *cap, int at, para_t *p);
void   doc_base(doc_t *d);                             /* the styles a new document has */
int    d_newnum(doc_t *d, int bullet);                 /* a list that starts now */

/* editing: everything goes through edit_begin (these paragraphs change)
   and edit_end (and are this many now), so it can be undone */
void   edit_begin(doc_t *d, int at, int n);
void   edit_end(doc_t *d, int nnew, int typing);
int    edit_undo(doc_t *d);
int    edit_redo(doc_t *d);
int    pos_cmp(pos_t a, pos_t b);
void   sel_get(doc_t *d, pos_t *a, pos_t *b);
int    has_sel(const doc_t *d);
void   sel_delete(doc_t *d);
void   type_text(doc_t *d, const ch_t *t, int n, int typing);        /* '\n' in it: a new paragraph */
void   type_paras(doc_t *d, para_t **l, int n);                       /* copied text, with its looks */
void   key_enter(doc_t *d);
void   key_back(doc_t *d);
void   key_del(doc_t *d);
uint16_t cur_fmt(doc_t *d);                                           /* what is typed now looks like this */
extern int g_next_fmt;                                                /* set by Bold and the like without a selection; -1 */
typedef void (*cfn_t)(doc_t *d, cf_t *f, int v);
void   set_chars(doc_t *d, cfn_t fn, int v);
typedef void (*pfn_t)(doc_t *d, para_t *p, int v);
void   set_paras(doc_t *d, pfn_t fn, int v);
void   set_style(doc_t *d, int style);
void   to_style(doc_t *d, para_t *p, int style);
void   tbl_insert(doc_t *d, int rows, int cols);
enum { T_ROW_ABOVE, T_ROW_BELOW, T_COL_LEFT, T_COL_RIGHT, T_DEL_ROW, T_DEL_COL, T_DEL };
void   tbl_op(doc_t *d, int op);
int    find_next(doc_t *d, const uint32_t *what, int n, int any_case, int back);
int    doc_words(doc_t *d, int *chars);
void   sel_text(doc_t *d, sb_t *utf8);

/* docxin.c, docxout.c */
doc_t *docx_read(uint8_t *file, size_t n, char *why, int cap);        /* takes the file */
doc_t *text_read(const char *t, size_t n);
int    docx_write(doc_t *d, sb_t *out);
void   text_write(doc_t *d, sb_t *out);
int    add_image(doc_t *d, uint8_t *data, size_t n);                  /* takes it; an object's number, or -1 */
hv_image *img_get(doc_t *d, int k);                                   /* its pixels; 0 if they cannot be read */

/* layout.c */
void   layout(doc_t *d);
typedef struct { doc_t *d; view_t v; double z; int ox, oy, focus, caret; uint32_t sel; } draw_t;   /* z: pixels a layout unit; ox oy: page 0's corner */
int    page_y(const draw_t *g, int page);                             /* in pixels */
void   draw_pages(draw_t *g);
void   doc_pdf(doc_t *d, sb_t *out, const char *title);
pos_t  pos_at(draw_t *g, int x, int y);
int    caret_at(doc_t *d, pos_t c, int *page, int *x, int *y, int *h);   /* layout units on the page */
int    obj_rect(draw_t *g, pos_t c, int *x, int *y, int *w, int *h);     /* the picture at c, in the window; 0: no picture */
int    line_of(const para_t *p, int i);
int    char_x(doc_t *d, const para_t *p, const line_t *l, int i);
int    pos_on_line(doc_t *d, const para_t *p, int ln, int x);
#endif

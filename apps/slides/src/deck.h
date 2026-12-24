/* deck.h -- a presentation in memory.

   A slide is a list of shapes, back to front; a shape may hold text, a
   picture, a table or other shapes (a group). Where a shape stands and how
   its text looks may come from the layout it belongs to, from the master
   behind that, and from the theme: what a shape says itself is marked in
   "set", and look() adds up the rest.

   What a .pptx says that Slides does not understand is kept as XML (raw_t)
   and written back; a slide nobody changed is written back as it was.

   Undo is a list of whole presentations: a slide is never changed in place
   (slide_edit() gives a copy), so keeping an old one costs a pointer.

   Measures are EMU, as in PowerPoint: 12700 to a point. */
#ifndef DECK_H
#define DECK_H
#include <haven.h>
#include "../../writer/src/buf.h"
#include "../../writer/src/zip.h"
#include "../../writer/src/xml.h"
#include "../../writer/src/font.h"
#include "../../writer/src/pdf.h"

#define PT     12700
#define BRK    0x0Bu                 /* a new line in the same paragraph */
#define FLDNUM 0xFFFCu               /* the slide's number */
#define FLDTXT 0xFFFDu               /* another field (a date): its text follows as ordinary characters */

typedef struct { const char *s; int n; } raw_t;              /* a piece of XML; its text lives as long as the deck */

/* a colour: 0 not said, 1 rgb, 2 one of the theme's (idx) */
enum { C_DK1, C_LT1, C_DK2, C_LT2, C_AC1, C_AC2, C_AC3, C_AC4, C_AC5, C_AC6, C_HLINK, C_FHLINK, C_BG1, C_TX1, C_BG2, C_TX2, C_PH };
enum { M_LUMMOD, M_LUMOFF, M_TINT, M_SHADE, M_ALPHA, M_SATMOD, M_SATOFF };
typedef struct { uint8_t kind, idx, nmod, op[5]; uint32_t rgb; int v[5]; } col_t;

/* a fill: 0 not said, 1 none, 2 a colour, 3 from one colour to another, 4 a picture */
typedef struct { uint8_t kind, nstop, path, tile; int ang; col_t c[6]; int pos[6]; int img; } fill_t;
typedef struct { fill_t f; int w; uint8_t set, dash, head, tail; } pen_t;   /* set: 1 the width, 2 the dashes, 4 8 the ends */

/* characters */
enum { F_B = 1, F_I = 2, F_U = 4, F_S = 8, F_SIZE = 16, F_COL = 32, F_FONT = 64, F_VERT = 128, F_CAPS = 256 };
typedef struct { uint16_t set; uint8_t bold, italic, under, strike, caps, link; int vert, size; col_t col; const char *font; raw_t pre, mid, post; } cf_t;   /* size: 1/100 pt; font: a name, or +mj-lt +mn-lt */
typedef struct { uint32_t c; uint16_t f; } ch_t;
/* paragraphs */
enum { P_ALIGN = 1, P_LEFT = 2, P_IND = 4, P_LINE = 8, P_BEF = 16, P_AFT = 32, P_BU = 64, P_BUCOL = 128, P_BUSZ = 256, P_BUFONT = 512 };
typedef struct { uint16_t set; uint8_t align, lvl, bu, num; int left, ind, line, bef, aft, busz, start; uint32_t buch; const char *bufont; col_t bucol; raw_t post; } pf_t;
   /* bu: 1 none, 2 a sign (buch), 3 numbers (num); line, bef, aft: 1/1000 %, or below 0 1/100 pt */
typedef struct { ch_t *t; int n, cap; pf_t pf; uint16_t endf; } para_t;
typedef struct { pf_t pf; cf_t cf; } lvl_t;

enum { B_ANCHOR = 1, B_WRAP = 2, B_FIT = 4, B_INSL = 8, B_INST = 16, B_INSR = 32, B_INSB = 64, B_VERT = 128, B_ACTR = 256, B_COLS = 512 };
typedef struct {
    para_t *p; int np;
    uint16_t set; uint8_t anchor, wrap, fit, vert, actr; int cols, ins[4];           /* anchor: 0 top 1 middle 2 bottom; fit: 0 no, 1 smaller letters, 2 a bigger box */
    int     scale, reduce;                                                            /* fit 1: 1/1000 % */
    lvl_t  *lst;                                                                      /* nine levels, or 0. Never changed: copies share it */
    raw_t   body, lstx;                                                               /* <a:bodyPr>, <a:lstStyle> as they were */
} body_t;

enum { S_SHAPE, S_LINE, S_PIC, S_GROUP, S_TABLE, S_OTHER };
enum { PH_NONE, PH_TITLE, PH_SUB, PH_BODY, PH_OBJ, PH_PIC, PH_DATE, PH_FOOT, PH_NUM, PH_CHART };
enum { D_GEOM = 1, D_TEXT = 2, D_LOOK = 4, D_NEW = 8 };        /* what changed since it was read */
typedef struct shape {
    uint8_t kind, ph, ctr, dirty, hasxf, fliph, flipv, sel, hidden; /* ctr: a title on a title slide */
    int     idx, id;                                              /* idx: the placeholder's number, -1 */
    int     x, y, w, h, rot;                                      /* rot: 1/60000 degree */
    int     geom, nadj, adj[8]; raw_t cust;                       /* a preset (GEO), or -1: cust, <a:custGeom> */
    fill_t  fill; pen_t pen;
    uint8_t hasstyle; int sfill, sline; col_t csfill, csline, csfont; /* <p:style> */
    body_t  tx; uint8_t hastx;
    int     img, crop[4], alpha;                                  /* crop: 1/1000 % from the left, top, right, bottom */
    int     cx, cy, cw, ch; struct shape *kid; int nkid;          /* a group: its children's own space */
    struct table *tb;
    /* as it was read: the whole, and the pieces that a change replaces (with n 0: where such a piece goes) */
    raw_t   raw, rid, rph, rsp, rxf, rgeo, rfill, rln, rtx, rpic;  /* rsp: an empty <p:spPr/>; rpic: <p:blipFill> */
    int     home;                                                 /* whose r:id's it uses: deck.home, or -1 */
    char    name[40];
} shape_t;
typedef struct { body_t tx; fill_t fill; int span, rows, skip; pen_t b[4]; raw_t rtx; } tcell_t;   /* b: left right top bottom; skip: covered by another */
typedef struct table { int nc, nr, *cw, *rh; tcell_t *c; int first, band, plain, changed; col_t style; char id[40]; } table_t;   /* changed: rows or columns, so it is written anew */

typedef struct {
    int      ref;
    uint32_t rev;                                                 /* another number after every change */
    int      layout;                                              /* in deck.l */
    fill_t   bg; uint8_t hidden, hidemaster, trans, dirty;        /* trans: TR_. dirty: 1 something, 2 a shape went, 4 the background, 8 the transition */
    shape_t *s; int n;
    char    *notes; uint8_t notesdirty;                           /* UTF-8 */
    char     part[64], npart[64];                                 /* "" until it is written */
    int      sid, home;                                           /* its number in the file (0: none yet); whose r:id's it uses, -1 */
    /* as it was read: all of it; up to <p:bg>; that; up to the first shape; after the last; after </p:cSld>; <p:transition>; <p:timing> */
    raw_t    whole, head, rbg, mid, tail, map, rtrans, rtiming, end;
} slide_t;
typedef struct { char id[24], type[24]; const char *url, *target; uint8_t ext; } rel_t;     /* type: the last word of its address, url: all of it; target: a part, or an address outside */
typedef struct { char part[64]; rel_t *r; int n; } home_t;
enum { TR_NONE, TR_FADE, TR_PUSH, TR_WIPE, TR_COVER, TR_OTHER };

typedef struct { char part[64], name[40]; col_t c[12]; char major[40], minor[40]; fill_t fs[3], bgs[3]; pen_t ln[3]; } theme_t;
typedef struct { char part[64]; int theme; uint8_t map[4]; fill_t bg; shape_t *s; int n; lvl_t title[9], body[9], other[9]; } master_t;     /* map: what bg1 tx1 bg2 tx2 are */
typedef struct { char part[64], name[48], type[24]; int master; fill_t bg; uint8_t hidemaster; shape_t *s; int n; } layout_t;
typedef struct { char part[64]; uint8_t *data; size_t n; hv_image *im, *small; int bad, isnew, used; } img_t;

typedef struct { slide_t **s; int n, cur, design; char what; } state_t;
typedef struct deck {
    int      w, h;                                                /* a slide */
    slide_t **s; int n, cur;
    theme_t *t; int nt; master_t *m; int nm; layout_t *l; int nl;
    lvl_t    deflt[9];
    cf_t    *cf; int ncf, ccf;
    img_t   *im; int nim, cim;
    char   **str; int nstr, cstr;                                 /* texts that live as long as the deck */
    zip_t    z;
    home_t  *home; int nhome;
    raw_t    theme0;                                              /* a deck from elsewhere: its own theme, before a design was chosen */
    state_t  un[100]; int nun, cun;                               /* undo */
    int      changed, lost, design;                               /* design: one of ours (DESIGN), or -1 */
    uint32_t edits, looks;                                        /* looks: goes up when the theme changes */
} deck_t;

/* deck.c */
char    *dk_str(deck_t *d, const char *s, size_t n);              /* a copy that lives as long as the deck */
raw_t    dk_raw(deck_t *d, const char *s, size_t n);
int      dk_cf(deck_t *d, const cf_t *f);
deck_t  *deck_new(int design, int wide);
void     deck_free(deck_t *d);
slide_t *slide_new(deck_t *d, int layout);
slide_t *slide_copy(const slide_t *s);
void     slide_drop(slide_t *s);
void     shape_copy(shape_t *to, const shape_t *from);
void     shape_clear(shape_t *s);
shape_t *shape_add(slide_t *s, const shape_t *q);                 /* a copy, on top */
void     shape_remove(slide_t *s, int i);
void     body_copy(body_t *to, const body_t *from);
void     body_clear(body_t *b);
uint32_t next_rev(void);
/* every change begins with one of these; what: changes of the same kind right after each other are one step ('t' typing), 0 never */
slide_t *slide_edit(deck_t *d, int what);                         /* the current slide, to be changed */
void     deck_mark(deck_t *d, int what);                          /* the list of slides is going to change */
int      deck_undo(deck_t *d);
int      deck_redo(deck_t *d);
void     slide_put(deck_t *d, int at, slide_t *s);                /* after deck_mark */
void     slide_take(deck_t *d, int at);
void     slide_relayout(deck_t *d, slide_t *s, int layout);

/* text */
int      para_ins(para_t *p, int at, const ch_t *t, int n);
void     para_del(para_t *p, int at, int n);
void     para_split(body_t *b, int k, int at);
void     para_join(body_t *b, int k);                             /* k + 1 comes behind k */
void     body_need(deck_t *d, shape_t *s);                        /* at least one paragraph */
int      body_empty(const body_t *b);
void     body_utf8(const body_t *b, sb_t *o);

/* what a shape looks like in the end */
typedef struct { uint32_t serial; lvl_t l[9]; int x, y, w, h, rot, flipv; int anchor, wrap, fit, vert, actr, cols, ins[4]; fill_t fill; pen_t pen; col_t font; int geom, nadj; const int *adj; raw_t cust; } look_t;
typedef struct { deck_t *d; int layout, number; const theme_t *t; const master_t *m; } ctx_t;    /* number: the slide's */
void     ctx_make(ctx_t *c, deck_t *d, int layout, int number);
void     look(const ctx_t *c, const shape_t *s, look_t *o);
uint32_t col_rgb(const ctx_t *c, const col_t *q, uint32_t ph);    /* 0xAARRGGBB */
void     cf_add(cf_t *to, const cf_t *f);
void     pf_add(pf_t *to, const pf_t *f);
cf_t     cf_of(const ctx_t *c, const look_t *k, const shape_t *s, int lvl, int f);
const char *font_name(const ctx_t *c, const char *f);
const shape_t *ph_find(const shape_t *s, int n, const shape_t *q);
col_t    c_rgb(uint32_t rgb);
col_t    c_theme(int idx);

/* pptin.c, pptout.c */
int      fresh_id(const slide_t *s);                              /* a number no shape on it has */
deck_t  *pptx_read(uint8_t *file, size_t n, char *why, int cap);  /* takes the file */
int      pptx_load(deck_t *d, char *why, int cap);                /* from d->z */
int      masters_load(deck_t *d);                                 /* themes, masters, layouts */
int      pptx_write(deck_t *d, sb_t *out);
int      home_read(deck_t *d, const char *part);                  /* its relationships; a number in deck.home */
const rel_t *rel_get(const deck_t *d, int home, const char *id);
void     rel_path(const char *from, const char *target, char *out, int cap);
int      add_image(deck_t *d, uint8_t *data, size_t n);           /* takes it; its number, or -1 */
hv_image *img_get(deck_t *d, int k);
int      img_size(deck_t *d, int k, int *w, int *h);

/* design.c */
typedef struct { const char *name; uint32_t c[10]; const char *major, *minor; int look; } design_t;
extern const design_t DESIGN[];
extern const int NDESIGN;
extern const char *const LAYOUT[];                                /* the names of our own layouts */
void     design_parts(zip_t *z, int design, int w, int h, int fresh);   /* the theme, master and layouts; fresh: and all the rest */
void     deck_design(deck_t *d, int design);
extern const char *const GEO[];                                   /* PowerPoint's names of the shapes known here */
extern const int NGEO;
int      geo_find(const char *name);

typedef struct pos { int p, i; } pos_t;
/* paint.c: into pixels or into a PDF */
typedef struct { double a, b, c, d, e, f; } mat_t;                /* x' = a x + c y + e, y' = b x + d y + f */
typedef struct { view_t v; pdf_t *pdf; double z; int plain; } out_t;     /* z: pixels (or points) an EMU; plain: a thumbnail, without the "click here" */
void     paint_slide(out_t *o, deck_t *d, const slide_t *s, int number, double x, double y, int edit);   /* x, y: its corner; edit: the shape whose empty text shows, or -1 */
void     fill_poly(const view_t *v, const double *xy, const int *len, int n, int evenodd, uint32_t argb);
void     paint_fill(const view_t *v, const ctx_t *c, const fill_t *f, int x, int y, int w, int h);       /* a sample, for the lists */
void     paint_text(out_t *o, const ctx_t *c, const shape_t *s, const look_t *k, const mat_t *m, const struct pos *a, const struct pos *b, uint32_t selc);
void     paint_geo(const view_t *v, int geo, double x, double y, double w, double h, uint32_t argb, double line);
void     pdf_picture(out_t *o, deck_t *d, int img, const int *crop, const mat_t *m, double w, double h);
void     cell_look(const ctx_t *c, const shape_t *s, int row, int col, look_t *k);
int      table_grow(const ctx_t *c, shape_t *s);                  /* 1 when a row became higher */
void     deck_pdf(deck_t *d, sb_t *out, const char *title);
void     paint_forget(void);
mat_t    shape_mat(const look_t *k, double z, double x, double y);
void     mat_pt(const mat_t *m, double x, double y, double *X, double *Y);
mat_t    mat_inv(const mat_t *m);
mat_t    text_mat(const look_t *k, const mat_t *m);

/* text.c */

typedef struct { int p, a, b; double x, w, y, asc, h, stretch; } line_t;       /* EMU in the box; a..b of the paragraph */
typedef struct { line_t *l; int n; double scale, reduce, tall, wide; char (*label)[12]; int np; } lay_t;
void     lay_text(const ctx_t *c, const shape_t *s, const look_t *k, lay_t *l);
void     lay_free(lay_t *l);
void     draw_text(out_t *o, const ctx_t *c, const shape_t *s, const look_t *k, const lay_t *l, const mat_t *m, const pos_t *sa, const pos_t *sb, uint32_t selc);
pos_t    lay_pos(const ctx_t *c, const shape_t *s, const look_t *k, const lay_t *l, double x, double y);
void     lay_caret(const ctx_t *c, const shape_t *s, const look_t *k, const lay_t *l, pos_t p, double *x, double *y, double *h);
int      lay_line(const lay_t *l, pos_t p);
pos_t    lay_at(const ctx_t *c, const shape_t *s, const look_t *k, const lay_t *l, int line, double x);
int      fit_scale(const ctx_t *c, shape_t *s, const look_t *k);  /* smaller letters until it fits; 1 when it changed */
#endif

/* grid.h -- drawing cells: on the screen and on the pages of a PDF */
#ifndef GRID_H
#define GRID_H
#include "book.h"
#include "../../writer/src/font.h"
#include "../../writer/src/pdf.h"

/* where to: the window (v) or a PDF. z: pixels, or points of the page, for a pixel of 1/96 inch */
typedef struct { view_t *v; pdf_t *pdf; double z; double x0, y0, x1, y1; } pen_t;     /* x0..y1: nothing outside of it */
double col_px(const sheet_t *s, int c);             /* in pixels of 1/96 inch */
double row_px(const sheet_t *s, int r);
/* the cells r0..r1, c0..c1 with the first one's corner at x, y */
void   draw_cells(pen_t *p, int sh, int r0, int r1, int c0, int c1, double x, double y, int grid);
double text_px(const style_t *s, const char *t);    /* how wide */
double fit_col(int sh, int c);                      /* the width a column needs */
int    fit_row_h(int sh, int r);                    /* and the height of a row, 1/20 point */
int    style_face(const style_t *s);
int    sheet_pdf(book_t *b, sb_t *out, const char *title, int all, int fit);
#endif

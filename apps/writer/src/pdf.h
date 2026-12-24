/* pdf.h -- writing a PDF: pages of text in font.h's fonts, lines, boxes
   and pictures. Measures are points (1/72 inch) from the page's top left. */
#ifndef PDF_H
#define PDF_H
#include "buf.h"
#include "font.h"
typedef struct {
    sb_t out, page;                       /* the file so far; the page being drawn */
    double w, h;
    int  *obj; int nobj, cobj;            /* where each object starts */
    int  *pages; int npages, cpages;
    int   fobj[F_FACES];                  /* a font's object number, once it is used */
    uint8_t *used[F_FACES];               /* which glyphs of it, a bit each; and the character of each */
    uint16_t *uni[F_FACES];
    int  *imgs; int nimg, cimg;
    int   root;
    uint8_t alpha[32];                    /* which strengths of see-through colours are used, a bit each */
} pdf_t;
void pdf_begin(pdf_t *p);
void pdf_page(pdf_t *p, double w, double h);
void pdf_text(pdf_t *p, int face, double size, uint32_t color, double x, double y, const uint32_t *s, int n);   /* y: the baseline */
void pdf_fill(pdf_t *p, double x, double y, double w, double h, uint32_t color);
void pdf_line(pdf_t *p, double x0, double y0, double x1, double y1, double t, uint32_t color);
/* a picture, once: jpeg as it is, or w * h pixels 0xAARRGGBB. Its number. */
int  pdf_image(pdf_t *p, const uint8_t *jpeg, size_t njpeg, const uint32_t *argb, int w, int h);
void pdf_draw(pdf_t *p, int image, double x, double y, double w, double h);
void pdf_alpha(pdf_t *p, unsigned a);              /* what follows is see-through, 0 to 255; until the next Q */
int  pdf_end(pdf_t *p, const char *title);         /* out holds the file; 0 if memory ran out */
void pdf_free(pdf_t *p);
#endif

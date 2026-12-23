/* font.h -- the documents' own fonts: measuring in font units, drawing in
   any size. See tools/make_office_fonts.py. */
#ifndef FONT_H
#define FONT_H
#include <stdint.h>

enum { F_SANS, F_SERIF, F_MONO, F_CALM, F_FAMILIES };
#define F_BOLD   1
#define F_ITALIC 2
#define F_FACES  (F_FAMILIES * 4)            /* face = family * 4 + F_BOLD + F_ITALIC */
#define F_EM     2048                        /* units in an em, in all of them */

/* where to draw, and what not to draw outside of */
typedef struct { uint32_t *px; int w, h, x0, y0, x1, y1; } view_t;

int  font_init(void);                        /* 0: the files are not there */
int  font_family(const char *name);          /* the family for a font name in a document */
int  font_face(int family, int bold, int italic);
void font_metrics(int face, int *asc, int *desc, int *gap);   /* positive, in font units */
int  font_adv(int face, uint32_t c);         /* how wide c is, in font units */
int  font_glyph(int *face, uint32_t c);      /* its number; *face becomes another one if that has it instead */
const uint8_t *font_file(int face, int *size);

/* one character with its left edge at x and its baseline at y, both in
   1/64 pixel; size in 1/64 pixel an em */
void font_draw(const view_t *v, int face, uint32_t c, int size, int x, int y, uint32_t color);

/* a rectangle and the like, cut to the view */
void v_fill(const view_t *v, int x, int y, int w, int h, uint32_t c);
void v_blend(const view_t *v, int x, int y, uint32_t c, int a);           /* a: 0..255 */
void v_line(const view_t *v, double x0, double y0, double x1, double y1, double thick, uint32_t c);
void v_disc(const view_t *v, double cx, double cy, double r, uint32_t c);
void v_frame(const view_t *v, int x, int y, int w, int h, uint32_t c);
#endif

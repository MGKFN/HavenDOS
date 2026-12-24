/* ui.h -- the window of Writer, Sheets and Slides: tool buttons with drawn icons,
   lists, colours, signs, questions with a text field, a scroll bar. */
#ifndef UI_H
#define UI_H
#include <haven.h>
#include "font.h"

enum { IC_UNDO, IC_REDO, IC_BOLD, IC_ITALIC, IC_UNDER, IC_STRIKE, IC_COLOR, IC_MARK, IC_LEFT, IC_CENTER, IC_RIGHT, IC_JUSTIFY, IC_BULLETS, IC_NUMBERS,
       IC_INDENT, IC_OUTDENT, IC_SPACING, IC_PICTURE, IC_TABLE, IC_SAVE, IC_FIND, IC_FILL, IC_BORDER, IC_SUM, IC_MERGE, IC_EURO, IC_PERCENT, IC_DEC_MORE, IC_DEC_LESS,
       IC_SORT, IC_WRAP, IC_CLOSE, IC_UP, IC_DOWN, IC_PLUS, IC_NEWSLIDE, IC_LAYOUT, IC_DESIGN, IC_TEXTBOX, IC_SHAPES, IC_PEN, IC_PLAY };

extern hv_input  U;                    /* this frame's input */
extern hv_theme  T;
extern view_t    V;                    /* the whole window */
extern int       ui_sc;                /* 100: the theme's normal size */
extern const char *ui_hint;            /* what the tool under the pointer does */
extern int       ui_closed;            /* the X was used while a small window was open */
int  ui_frame(int ms);                 /* hv_frame_ms, and fills in the above; 0 as hv_frame */
static inline int SZ(int px) { return px * ui_sc / 100; }

int  ui_hit(int x, int y, int w, int h);                /* pressed there now */
int  ui_over(int x, int y, int w, int h);
void ui_icon(int icon, int x, int y, int s, uint32_t fg, uint32_t extra);
int  ui_tool(int *x, int y, int icon, int on, uint32_t extra, const char *hint);      /* a square button; *x moves on */
int  ui_drop(int *x, int y, int w, const char *text, const char *hint);               /* a field that opens a list */
int  ui_word(int *x, int y, const char *text);                                        /* a word of the menu bar */
void ui_sep(int *x, int y);
int  ui_scroll(int x, int y, int h, int64_t total, int64_t page, int64_t *at, int across, int *drag);   /* 1 when moved */
/* these wait for an answer */
int  ui_colors(int x, int y, const char *none, uint32_t *c);                           /* 0 cancelled, 1 a colour, 2 "none" */
extern const uint32_t *ui_theme;       /* ten colours of the document's own, on top of the list; then 3 is an answer too, and *c which of them */
typedef void (*ui_cell_t)(void *u, int i, int x, int y, int w, int h);
int  ui_pick(int x, int y, int n, int cols, int w, int h, const char *const *name, int cur, ui_cell_t draw, void *u);      /* one of n small pictures, -1: none */
uint32_t ui_symbol(int x, int y);                                                     /* 0: none */
typedef struct { const char *label; char *buf; int cap; int *check; const char *const *choice; int nchoice, *sel; } ui_field_t;      /* a text, or a tick, or one of a few */
int  ui_form(const char *title, const char *note, ui_field_t *f, int n, const char *ok);
int  ui_grid(int x, int y, int *cols, int *rows);                                     /* how big a table */
/* letters with accents from two keys: Ctrl+' and then e. 1: the key was used, *c a letter or 0 */
int  ui_accent(int key, int mods, uint32_t *c);
#endif

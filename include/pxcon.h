/* include/pxcon.h -- text that scrolls, in pixels (shell/pxcon.c),
   v0.9.19.5: the Python prompt, Hacker Mode. And the 80x25 screen of
   another machine (Retro PC). */
#pragma once
#include "types.h"
#include "pxui.h"

typedef struct con con_t;
con_t *con_new(void);
void   con_free(con_t *c);
/* \n \r \b, ESC [ n D / C / K as MicroPython's line editor sends them */
void   con_put(con_t *c, const char *s, int n);
void   con_clear(con_t *c);
/* the lines in r, the newest at the bottom, `up` rows back; col says a
   line's colour (0: the text colour), prompt: the first n characters in
   the accent. Returns how far `up` can go. */
int    con_draw(con_t *c, prect_t r, int up, int cursor, uint32_t bg,
                uint32_t (*col)(const char *line, int *prompt));
/* everything as one text, for the clipboard; the length */
int    con_text(con_t *c, char *out, int cap);

/* cells: character and VGA attribute, as in 0xB8000. Draws them as large
   as fits in r, centred. */
void   px_vga_cells(prect_t r, const uint8_t *cells, int cols, int rows, int cx, int cy);
int    python_px(void);                 /* 0: no window for it */

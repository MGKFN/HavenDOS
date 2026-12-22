/* include/pxstage.h -- screens that have the whole display (v0.9.19.5):
   the sign-in and lock screen, setup, the installer. shell/pxstage.c.

   stage_open() gives the current console the whole screen as one pixel
   canvas (vga_stage_begin) and is refused with the Classic look, without a
   framebuffer and without the memory -- the caller then shows its text
   screen, as before. Between open and close, everything in pxui.h works,
   dialogs included; every frame starts with stage_frame(). */
#pragma once
#include "types.h"
#include "pxui.h"

typedef struct {
    int      W, H, fp;            /* the screen, the text size */
    int      light;               /* the wallpaper is light: dark text on it */
    uint32_t fg, mu, acc;         /* text and quiet text ON THE WALLPAPER */
} stage_t;

int     stage_open(void);
void    stage_close(void);
/* a new frame: the canvas on, the wallpaper in it */
int     stage_frame(stage_t *s);
void    stage_show(void);                                  /* and onto the screen */
/* waits for a key, a click, a move of the pointer, or `ms` (0: no limit) */
int     stage_wait(pxui_in_t *in, int ms);
/* a card in the middle with a soft shadow, in the theme's background */
prect_t stage_card(stage_t *s, int w, int h);
/* a wizard's page: the card, an icon, a title, a line under it, and dots
   for the step (n 0: none). *body is what is left for the content. */
prect_t stage_page(stage_t *s, const char *icon, const char *title, const char *sub,
                   int step, int n, prect_t *body);
/* the buttons at the bottom right of a page: 1 the first (Enter), 2 the
   second (Esc), 0 neither. `second` may be 0; on 0 greys the first out. */
int     stage_buttons(prect_t card, const char *first, const char *second, int on, const pxui_in_t *in);
void    stage_avatar(int cx, int cy, int r, const char *name);
int     stage_ctext(int cx, int y, const char *s, int px, int bold, uint32_t fg, uint32_t bg, int maxw);
/* text in lines of at most w, broken at spaces; returns the height */
int     stage_wrap(int x, int y, int w, const char *s, int px, uint32_t fg, uint32_t bg, int draw);
void    stage_spinner(int cx, int cy, int r, uint32_t t, uint32_t c);

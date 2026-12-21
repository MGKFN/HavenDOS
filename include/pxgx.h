/* include/pxgx.h -- the frame the pixel games and small apps share
   (shell/pxgames.c), v0.9.19.2: a quiet background, the title on the
   left, score chips on the right, the keys at the bottom, dark or light
   with the Mode. */
#pragma once
#include "types.h"
#include "pxui.h"

typedef struct {
    int W, H, fp, dark;
    int top, bot;                 /* the work area, between title and hint */
    int chip_x;                   /* next chip ends here (right to left) */
    uint32_t bg, card, card2, tx, mu, acc;
} gx_t;

int      gx_begin(gx_t *g, const char *title, const char *hint);   /* 0: no window */
void     gx_chip(gx_t *g, const char *label, const char *val);
void     gx_chipn(gx_t *g, const char *label, uint32_t v);
void     gx_end(void);
void     gx_banner(gx_t *g, const char *big, const char *small);
int      gx_button(gx_t *g, int x, int y, const char *label, int primary, const pxui_in_t *in);
int      gx_button_w(gx_t *g, const char *label);
int      gx_tabs(gx_t *g, int x, int y, const char *const *names, int n, int *cur, const pxui_in_t *in);
int      gx_quit(int key);
uint32_t gx_mix(uint32_t a, uint32_t b, int t);
void     gx_u2s(uint32_t v, char *o);

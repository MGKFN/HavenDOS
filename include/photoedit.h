/* include/photoedit.h -- turning, cutting and resizing a picture (shell/photoedit.c), v0.9.21 */
#pragma once
#include "types.h"
/* pixels 0x00RRGGBB, kmalloc()'d. Each gives 0, or -1: not enough memory,
   and the picture is as it was. *img is replaced, the old one freed. */
int pe_turn(uint32_t **img, int *w, int *h, int right);          /* a quarter */
int pe_flip(uint32_t **img, int *w, int *h);                     /* left and right swapped */
int pe_crop(uint32_t **img, int *w, int *h, int x, int y, int cw, int ch);
int pe_resize(uint32_t **img, int *w, int *h, int nw, int nh);
/* what was done, to do it again on the picture as read: that is undo */
enum { PE_TURN, PE_FLIP, PE_CROP, PE_RESIZE };
typedef struct { int what, a, b, c, d; } pe_op_t;
int pe_do(uint32_t **img, int *w, int *h, const pe_op_t *o);
/* the other side of a size, the shape kept */
int pe_other(int side, int from, int to);

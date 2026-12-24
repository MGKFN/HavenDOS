/* view.h -- a picture of the film, kept and drawn at any size (src/view.c) */
#pragma once
#include <stddef.h>
#include "movie.h"
typedef struct { uint8_t *mem; size_t cap; uint8_t *y, *u, *v; uint32_t *rgb; int w, h, hd; } keep_t;
int  keep(keep_t *k, const pic_t *p);                                       /* copies it, turned upright; 0: no memory */
void keep_free(keep_t *k);
void draw_kept(const keep_t *k, uint32_t *px, int stride, int w, int h);    /* the whole picture into w * h pixels */

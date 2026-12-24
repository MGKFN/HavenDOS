/* include/jpeg.h -- JPEG and GIF pictures (kernel/jpeg.c), v0.9.21 */
#pragma once
#include "types.h"

/* 0x00RRGGBB pixels, kmalloc()'d, turned the way the camera was held (EXIF);
   0: *why. A film's or webcam's frame may leave out its Huffman tables: the
   ones everybody means are used. max_px: more pixels than this are refused. */
uint32_t *jpeg_decode(const uint8_t *f, uint32_t n, int *w, int *h, const char **why);
uint32_t *gif_decode(const uint8_t *f, uint32_t n, int *w, int *h, uint32_t bg, const char **why);   /* its first picture */
int       jpeg_info(const uint8_t *f, uint32_t n, int *w, int *h);    /* as stored, not turned */
int       jpeg_turn(const uint8_t *f, uint32_t n);                    /* the EXIF orientation, 1..8 */
/* a webcam's frame as a file other programs open: with the tables. The
   length, or 0 when out is too small (n + 512 is enough) */
uint32_t  jpeg_complete(const uint8_t *f, uint32_t n, uint8_t *out, uint32_t cap);
/* quality 1..100; half the colour resolution, as cameras do. kmalloc()'d */
uint8_t  *jpeg_encode(const uint32_t *px, int w, int h, int pitch, int quality, uint32_t *len);

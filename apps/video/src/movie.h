/* movie.h -- a film of any kind: pictures and sound, in order (src/movie.c) */
#pragma once
#include "mp4in.h"
#ifdef __cplusplus
extern "C" {
#endif
/* a picture: three planes (the colours at half size), or rgb */
typedef struct {
    const uint8_t *y, *u, *v; int ys, uvs;
    const uint32_t *rgb;
    int w, h, turn, hd;                 /* hd: BT.709's colours, else BT.601's */
    int pts;                            /* ms */
} pic_t;

/* H.264 (src/avc.cpp) */
typedef struct avc avc_t;
avc_t *avc_open(const uint8_t *avcc, int n);
void   avc_close(avc_t *a);
int    avc_put(avc_t *a, const uint8_t *data, int n, int pts, pic_t *out);     /* 1: *out is the next picture to show */
int    avc_flush(avc_t *a, pic_t *out);                                        /* the ones still inside, one a call */
void   avc_reset(avc_t *a);                                                    /* before a jump */
/* AAC (src/aac.c). 16-bit pairs */
typedef struct aac aac_t;
aac_t *aac_open(const uint8_t *cfg, int n, int *rate);
void   aac_close(aac_t *a);
int    aac_put(aac_t *a, const uint8_t *data, int n, const int16_t **lr);      /* pairs */
void   aac_reset(aac_t *a);
/* an animated GIF (src/gif.c) */
typedef struct gif gif_t;
gif_t *gif_open(uint8_t *data, int n, int *w, int *h);          /* takes data */
void   gif_close(gif_t *g);
const uint32_t *gif_next(gif_t *g, int *ms);                    /* 0 at the end; then from the start again */

typedef struct movie movie_t;
movie_t *mv_open(const src_t *f, const char **why);
void mv_close(movie_t *m);
int  mv_length(const movie_t *m);                    /* ms; 0: not known */
int  mv_rate(const movie_t *m);                      /* sound: samples a second; 0: silent */
int  mv_has_picture(const movie_t *m);
int  mv_loops(const movie_t *m);                     /* a GIF */
const char *mv_note(const movie_t *m);               /* what of it can't be played, or "" */
/* the next picture: 1; at the end 0; 2: not there yet, call again (after a
   jump, on the way from the picture it had to begin at). It is good until
   the next call. late: the clock is this many ms ahead, so pictures that no
   other one needs are left out */
int  mv_picture(movie_t *m, pic_t *p, int late);
/* the next sound: how many pairs, when the first is due; 0 at the end */
int  mv_sound(movie_t *m, const int16_t **lr, int *ms);
/* to the picture that is shown at ms, or the one it has to begin from; where it is now */
int  mv_seek(movie_t *m, int ms);
/* far too late: only the pictures go on to the last one before ms that begins anew; 0: there is none */
int  mv_skip(movie_t *m, int ms);
#ifdef __cplusplus
}
#endif

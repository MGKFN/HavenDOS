/* mp4in.h -- what is in an .mp4, .m4v, .mov or .m4a (src/mp4in.c) */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* reads n bytes at off into buf: how many came */
typedef struct { int (*at)(void *ctx, uint32_t off, void *buf, uint32_t n); void *ctx; uint32_t size; } src_t;

typedef struct { uint32_t off, size; int32_t dts, pts; uint8_t key; } smp_t;      /* times in ms */
enum { T_NONE, T_AVC, T_AAC };
typedef struct {
    int      kind, n, w, h, turn;            /* turn: 0, 90, 180, 270 degrees to the right */
    smp_t   *s;
    uint8_t *extra; int extran;              /* avcC, or the AudioSpecificConfig */
    char     other[5];                       /* a codec that is not one of ours */
} trk_t;
typedef struct { trk_t v, a; int ms; } mp4_t;

int  mp4_open(mp4_t *m, const src_t *f, const char **why);       /* 1: something to play */
void mp4_close(mp4_t *m);
#ifdef __cplusplus
}
#endif

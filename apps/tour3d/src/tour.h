/* tour.h -- 3D Tour: what the three places share */
#ifndef TOUR_H
#define TOUR_H
#include <haven.h>
#include <GL/gl.h>
#include <GL/glu.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    float t, dt;                 /* seconds: since the start, since the last picture */
    float dx, dy;                /* the mouse, dragged this far */
    int   wheel;
    int   fwd, side, run;        /* keys held: -1, 0, 1 */
    float aspect;
    int   show;                  /* the benchmark: go where the time says, whatever was seen before */
} tick_t;

/* tune: makes the shapes again, finer or coarser, for tour_look.detail */
typedef struct { const char *name, *hint; void (*make)(void); void (*tune)(void); void (*draw)(const tick_t *k); } place_t;
/* the graphics settings, see main.c */
typedef struct { int far, detail, full; } look_t;           /* 0..2, 0..2, water one can see through and mirrors */
extern look_t look;
extern const place_t island, shapes, planets;

float    noise(float x, float y, int seed);          /* 0..1, smooth */
float    cloud(float x, float y, int seed);          /* the same in four sizes */
GLuint   texture(int w, int h, const uint32_t *argb, int repeat);
void     lens(float degrees, float aspect, float near, float far);
void     sky(uint32_t top, uint32_t horizon, float middle);       /* behind everything */
static inline float mixf(float a, float b, float t) { return a + (b - a) * t; }
static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static inline uint32_t rgb(float r, float g, float b)             /* 0..1 */
{
    return 0xff000000u | (uint32_t)(clampf(r, 0, 1) * 255) << 16 | (uint32_t)(clampf(g, 0, 1) * 255) << 8 | (uint32_t)(clampf(b, 0, 1) * 255);
}
#endif

/* gif.c -- an animated GIF, a picture at a time (stb_image, public domain) */
#include "movie.h"
#include <stdlib.h>
#include <string.h>
#define STBI_ONLY_GIF
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#define STBI_ASSERT(x) ((void)0)
#define STBI_MAX_DIMENSIONS 8192
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../../writer/src/stb/stb_image.h"

struct gif { uint8_t *data; int n, w, h, frames; stbi__context s; stbi__gif g; uint8_t *two[2]; uint32_t *px; };

static void begin(gif_t *f)
{
    STBI_FREE(f->g.out); STBI_FREE(f->g.background); STBI_FREE(f->g.history);
    memset(&f->g, 0, sizeof f->g);
    stbi__start_mem(&f->s, f->data, f->n);
    f->frames = 0;
}
gif_t *gif_open(uint8_t *data, int n, int *w, int *h)
{
    gif_t *f = calloc(1, sizeof *f);
    if (!f) { free(data); return 0; }
    f->data = data; f->n = n;
    if (n > 10) { f->w = data[6] | data[7] << 8; f->h = data[8] | data[9] << 8; }
    if (f->w > 0 && f->h > 0 && f->w <= 4096 && f->h <= 4096) f->px = malloc((size_t)f->w * f->h * 4);
    for (int i = 0; i < 2 && f->px; i++) f->two[i] = calloc((size_t)f->w * f->h, 4);
    if (!f->px || !f->two[0] || !f->two[1]) { gif_close(f); return 0; }
    begin(f);
    *w = f->w; *h = f->h;
    return f;
}
void gif_close(gif_t *f)
{
    if (!f) return;
    STBI_FREE(f->g.out); STBI_FREE(f->g.background); STBI_FREE(f->g.history);
    free(f->two[0]); free(f->two[1]); free(f->px); free(f->data); free(f);
}
const uint32_t *gif_next(gif_t *f, int *ms)
{
    int c; size_t z = (size_t)f->w * f->h * 4;
    uint8_t *p = stbi__gif_load_next(&f->s, &f->g, &c, 4, f->frames >= 2 ? f->two[f->frames & 1] : 0);
    if (!p || p == (uint8_t *)&f->s) { begin(f); return 0; }
    memcpy(f->two[f->frames & 1], p, z);                    /* "as it was before" is two back */
    f->frames++;
    for (int i = 0; i < f->w * f->h; i++, p += 4) f->px[i] = p[3] < 128 ? 0xFFFFFF : (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
    *ms = f->g.delay < 20 ? 100 : f->g.delay;               /* as browsers do */
    return f->px;
}

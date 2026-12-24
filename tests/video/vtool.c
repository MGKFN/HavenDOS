/* vtool.c -- the video player's core (apps/video/src/movie.c) on a PC.
     vtool FILE info                    what it is
     vtool FILE frames [SEEK MS]...     every picture: its time and a checksum of its planes
     vtool FILE raw OUT.yuv             the pictures, cropped, one after another (rgb for a GIF)
     vtool FILE pcm OUT.raw             the sound
     vtool FILE time                    how long all of it takes */
#include "../../apps/video/src/movie.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int at(void *c, uint32_t off, void *b, uint32_t n) { FILE *f = c; if (fseek(f, off, SEEK_SET)) return 0; return (int)fread(b, 1, n, f); }
static uint32_t sum(const pic_t *p)
{
    uint32_t h = 2166136261u;
    if (p->rgb) { for (int i = 0; i < p->w * p->h; i++) h = (h ^ p->rgb[i]) * 16777619u; return h; }
    for (int k = 0; k < 3; k++) for (int y = 0; y < (k ? (p->h + 1) / 2 : p->h); y++) {
        const uint8_t *r = (k == 0 ? p->y : k == 1 ? p->u : p->v) + y * (k ? p->uvs : p->ys);
        for (int x = 0; x < (k ? (p->w + 1) / 2 : p->w); x++) h = (h ^ r[x]) * 16777619u;
    }
    return h;
}
int main(int c, char **v)
{
    FILE *f = c > 2 ? fopen(v[1], "rb") : 0; const char *why = ""; pic_t p; const int16_t *lr; int ms;
    if (!f) return 2;
    fseek(f, 0, SEEK_END); src_t s = { at, f, (uint32_t)ftell(f) };
    movie_t *m = mv_open(&s, &why);
    if (!m) { printf("no: %s\n", why); return 1; }
    if (!strcmp(v[2], "info")) printf("%d ms, sound %d, picture %d, note \"%s\"\n", mv_length(m), mv_rate(m), mv_has_picture(m), mv_note(m));
    else if (!strcmp(v[2], "frames")) {
        for (int i = 2; i < c; i++) {
            if (i > 2) { printf("seek %s: %d\n", v[i], mv_seek(m, atoi(v[i]))); if (mv_sound(m, &lr, &ms) > 0) printf("sound %d\n", ms); }
            for (int k; (k = mv_picture(m, &p, 0)) != 0;) { if (k == 2) continue; printf("%d %08x %dx%d t%d\n", p.pts, sum(&p), p.w, p.h, p.turn); if (i > 2) break; }
        }
    } else if (!strcmp(v[2], "raw") && c > 3) {
        FILE *o = fopen(v[3], "wb");
        while (mv_picture(m, &p, 0)) {
            if (p.rgb) { for (int i = 0; i < p.w * p.h; i++) { fputc(p.rgb[i] >> 16 & 255, o); fputc(p.rgb[i] >> 8 & 255, o); fputc(p.rgb[i] & 255, o); } continue; }
            for (int k = 0; k < 3; k++) for (int y = 0; y < (k ? (p.h + 1) / 2 : p.h); y++) fwrite((k == 0 ? p.y : k == 1 ? p.u : p.v) + y * (k ? p.uvs : p.ys), 1, (size_t)(k ? (p.w + 1) / 2 : p.w), o);
        }
        fclose(o);
    } else if (!strcmp(v[2], "pcm") && c > 3) {
        FILE *o = fopen(v[3], "wb"); int n;
        while ((n = mv_sound(m, &lr, &ms)) > 0) fwrite(lr, 4, (size_t)n, o);
        fclose(o);
    } else {
        clock_t a = clock(); int n = 0, k = 0;
        while (mv_picture(m, &p, 0)) n++;
        clock_t b = clock();
        while (mv_sound(m, &lr, &ms) > 0) k++;
        printf("%d pictures in %d ms, %d sounds in %d ms\n", n, (int)((b - a) * 1000 / CLOCKS_PER_SEC), k, (int)((clock() - b) * 1000 / CLOCKS_PER_SEC));
    }
    mv_close(m); fclose(f);
    return 0;
}

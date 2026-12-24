/* ptool.c -- Slides' files without its window:
     ptool IN.pptx [touch] OUT.pptx|OUT.pdf|OUT_%d.ppm ...
     ptool new DESIGN WIDE OUT ...
   touch: every slide counts as changed, every shape's text and look too. */
#include "../../apps/slides/src/deck.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
void host_init(void);
static void touch(shape_t *s) { s->dirty |= D_TEXT | D_GEOM; if (!s->tb) s->dirty |= D_LOOK; for (int i = 0; i < s->nkid; i++) touch(&s->kid[i]); }
int main(int c, char **v)
{
    char why[200] = "";
    int k = 2;
    deck_t *d;
    host_init();
    if (c < 3 || !font_init()) return 2;
    if (!strcmp(v[1], "new")) {
        d = deck_new(atoi(v[2]), atoi(v[3])); k = 4;
        if (d) for (int i = 1; i < d->nl; i++) { slide_t *s = slide_new(d, i); slide_put(d, d->n, s); }
    } else {
        FILE *f = fopen(v[1], "rb");
        if (!f) return 2;
        fseek(f, 0, SEEK_END); size_t n = (size_t)ftell(f); rewind(f);
        uint8_t *b = malloc(n + 1);
        if (fread(b, 1, n, f) != n) return 2;
        b[n] = 0; fclose(f);
        d = pptx_read(b, n, why, sizeof why);
    }
    if (!d) { printf("%s\n", why); return 1; }
    printf("%d slides, %d layouts, %d masters, %d pictures, %d kept\n", d->n, d->nl, d->nm, d->nim, d->lost);
    for (; k < c; k++) {
        sb_t o = { 0 };
        FILE *f;
        if (!strcmp(v[k], "touch")) { for (int i = 0; i < d->n; i++) { d->s[i]->dirty |= 1; for (int j = 0; j < d->s[i]->n; j++) touch(&d->s[i]->s[j]); } continue; }
        if (!strcmp(v[k], "notes")) { for (int i = 0; i < d->n; i++) { free(d->s[i]->notes); d->s[i]->notes = strdup("First line\nand <the> second"); d->s[i]->notesdirty = 1; } continue; }
        if (!strcmp(v[k], "text")) {
            for (int i = 0; i < d->n; i++) for (int j = 0; j < d->s[i]->n; j++) if (d->s[i]->s[j].ph) {
                shape_t *s = &d->s[i]->s[j];
                body_need(d, s);
                for (const char *t = s->ph == PH_TITLE ? "The title of this slide" : "First point\nSecond point, which is long enough to need more than one line on most of the slides\nThird"; *t; t++) {
                    ch_t ch = { 0 }; ch.c = (uint8_t)*t; ch.f = s->tx.p[0].endf;
                    para_t *p = &s->tx.p[s->tx.np - 1];
                    if (*t == '\n') para_split(&s->tx, s->tx.np - 1, p->n); else para_ins(p, p->n, &ch, 1);
                }
                s->dirty |= D_TEXT; d->s[i]->dirty |= 1;
            }
            continue;
        }
        if (strstr(v[k], ".ppm")) {
            for (int i = 0; i < d->n; i++) {
                char name[400];
                out_t q = { 0 };
                int w = 960, h = (int)(960.0 * d->h / d->w + .5);
                uint32_t *px = calloc((size_t)(w * h), 4);
                q.v = (view_t){ px, w, h, 0, 0, w, h }; q.z = (double)w / d->w;
                paint_slide(&q, d, d->s[i], i + 1, 0, 0, -1);
                snprintf(name, sizeof name, v[k], i + 1);
                if (!(f = fopen(name, "wb"))) return 2;
                fprintf(f, "P6 %d %d 255\n", w, h);
                for (int a = 0; a < w * h; a++) { fputc(px[a] >> 16, f); fputc(px[a] >> 8, f); fputc((int)px[a], f); }
                fclose(f); free(px);
            }
            continue;
        }
        if (strstr(v[k], ".pdf")) deck_pdf(d, &o, "test"); else if (!pptx_write(d, &o)) { puts("cannot write"); return 1; }
        if (!(f = fopen(v[k], "wb"))) return 2;
        fwrite(o.p, 1, o.n, f); fclose(f); sb_free(&o);
    }
    deck_free(d);
    return 0;
}

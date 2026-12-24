/* aac.c -- AAC, by FAAD2 (src/faad, GPL 2 or later; "Code from FAAD2 is
   copyright (c) Nero AG, www.nero.com"). */
#include "movie.h"
#include "faad/neaacdec.h"
#include <stdlib.h>
#include <string.h>

struct aac { NeAACDecHandle d; int16_t two[2048 * 2]; };

aac_t *aac_open(const uint8_t *cfg, int n, int *rate)
{
    aac_t *a = calloc(1, sizeof *a); unsigned long r = 0; unsigned char ch = 0;
    if (!a) return 0;
    a->d = NeAACDecOpen();
    if (a->d) {
        NeAACDecConfigurationPtr c = NeAACDecGetCurrentConfiguration(a->d);
        c->outputFormat = FAAD_FMT_16BIT; c->downMatrix = 1;            /* 5.1 as two */
        NeAACDecSetConfiguration(a->d, c);
    }
    if (!a->d || NeAACDecInit2(a->d, (unsigned char *)cfg, (unsigned long)n, &r, &ch) < 0 || r < 7000 || r > 96000) { aac_close(a); return 0; }
    *rate = (int)r;
    return a;
}
void aac_close(aac_t *a) { if (a) { if (a->d) NeAACDecClose(a->d); free(a); } }
void aac_reset(aac_t *a) { NeAACDecPostSeekReset(a->d, 1); }
int aac_put(aac_t *a, const uint8_t *data, int n, const int16_t **lr)
{
    NeAACDecFrameInfo i; memset(&i, 0, sizeof i);
    const int16_t *s = NeAACDecDecode(a->d, &i, (unsigned char *)data, (unsigned long)n);
    if (i.error || !s || !i.samples || !i.channels) return 0;
    int k = (int)i.samples / i.channels;
    if (i.channels == 2) { *lr = s; return k; }
    if (k > 2048) k = 2048;
    for (int j = 0; j < k; j++) { a->two[j * 2] = s[j * i.channels]; a->two[j * 2 + 1] = s[j * i.channels + (i.channels > 1)]; }
    *lr = a->two;
    return k;
}

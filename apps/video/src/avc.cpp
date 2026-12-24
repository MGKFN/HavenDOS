// avc.cpp -- H.264, by OpenH264 (src/h264, Cisco, BSD licence): baseline,
// main and high profile, 8 bits, frames (no interlacing).
#include "movie.h"
#include "h264/codec_api.h"
#include <stdlib.h>
#include <string.h>

struct avc { ISVCDecoder *d; uint8_t *head; int headn, lenb, first; uint8_t *buf; int cap; };

static int room(avc_t *a, int n)
{
    if (n <= a->cap) return 1;
    uint8_t *b = (uint8_t *) realloc(a->buf, (size_t) n + 65536);
    if (!b) return 0;
    a->buf = b; a->cap = n + 65536;
    return 1;
}
static int init(avc_t *a)
{
    if (WelsCreateDecoder(&a->d) || !a->d) return 0;
    SDecodingParam p; memset(&p, 0, sizeof p);
    int quiet = 0; a->d->SetOption(DECODER_OPTION_TRACE_LEVEL, &quiet);
    p.uiTargetDqLayer = 255; p.eEcActiveIdc = ERROR_CON_SLICE_COPY; p.sVideoProperty.eVideoBsType = VIDEO_BITSTREAM_AVC;
    return a->d->Initialize(&p) == 0;
}
avc_t *avc_open(const uint8_t *c, int n)
{
    avc_t *a = (avc_t *) calloc(1, sizeof *a);
    if (!a) return 0;
    a->head = (uint8_t *) malloc((size_t) n * 2 + 64); a->lenb = (c[4] & 3) + 1; a->first = 1;
    // avcC: the parameter sets, each with its length before it
    int p = 5, ok = a->head != 0 && n >= 7;
    for (int set = 0; set < 2 && ok && p < n; set++)
        for (int k = set ? c[p++] : c[p++] & 31; k > 0; k--) {
            if (p + 2 > n) { ok = 0; break; }
            int l = c[p] << 8 | c[p + 1]; p += 2;
            if (l > n - p) { ok = 0; break; }
            memcpy(a->head + a->headn, "\0\0\0\1", 4); memcpy(a->head + a->headn + 4, c + p, (size_t) l);
            a->headn += 4 + l; p += l;
        }
    if (!ok || !init(a)) { avc_close(a); return 0; }
    return a;
}
void avc_close(avc_t *a)
{
    if (!a) return;
    if (a->d) { a->d->Uninitialize(); WelsDestroyDecoder(a->d); }
    free(a->head); free(a->buf); free(a);
}
static int given(uint8_t **y, const SBufferInfo &i, pic_t *o)
{
    if (i.iBufferStatus != 1 || !y[0]) return 0;
    o->y = y[0]; o->u = y[1]; o->v = y[2]; o->rgb = 0;
    o->w = i.UsrData.sSystemBuffer.iWidth; o->h = i.UsrData.sSystemBuffer.iHeight;
    o->ys = i.UsrData.sSystemBuffer.iStride[0]; o->uvs = i.UsrData.sSystemBuffer.iStride[1];
    o->pts = (int) i.uiOutYuvTimeStamp;
    return o->w > 0 && o->h > 0;
}
int avc_put(avc_t *a, const uint8_t *d, int n, int pts, pic_t *out)
{
    int k = 0;
    if (!room(a, n * 2 + a->headn + 64)) return 0;
    if (a->first) { memcpy(a->buf, a->head, (size_t) a->headn); k = a->headn; a->first = 0; }
    for (int p = 0; p + a->lenb <= n;) {
        uint32_t l = 0;
        for (int i = 0; i < a->lenb; i++) l = l << 8 | d[p++];
        if (l > (uint32_t) (n - p)) break;
        if (l && k + (int) l + 8 <= a->cap) { memcpy(a->buf + k, "\0\0\0\1", 4); memcpy(a->buf + k + 4, d + p, l); k += 4 + (int) l; }
        p += (int) l;
    }
    uint8_t *y[3] = { 0, 0, 0 }; SBufferInfo i; memset(&i, 0, sizeof i);
    i.uiInBsTimeStamp = (unsigned long long) (unsigned) pts;
    a->d->DecodeFrameNoDelay(a->buf, k, y, &i);
    return given(y, i, out);
}
int avc_flush(avc_t *a, pic_t *out)
{
    uint8_t *y[3] = { 0, 0, 0 }; SBufferInfo i; int left = 0; memset(&i, 0, sizeof i);
    a->d->GetOption(DECODER_OPTION_NUM_OF_FRAMES_REMAINING_IN_BUFFER, &left);
    if (left <= 0) return 0;
    a->d->FlushFrame(y, &i);
    return given(y, i, out);
}
void avc_reset(avc_t *a)
{
    a->d->Uninitialize(); WelsDestroyDecoder(a->d); a->d = 0;
    init(a); a->first = 1;
}

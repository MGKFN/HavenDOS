/* movie.c -- one way to play every kind of film: MP4 (H.264 and AAC), MPEG-1
 * (pl_mpeg, MIT licence) and animated GIF. No window and no clock here:
 * src/main.c asks for the next picture and the next sound, and says when. */
#include "movie.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PL_MPEG_IMPLEMENTATION
#define PLM_NO_STDIO
#include "pl_mpeg.h"

#define NOFROM (-0x7FFFFFFF)
#define WIN (2u << 20)                      /* read ahead: this much of the file at once */
typedef struct { uint8_t *b; uint32_t at, n, used; } win_t;
struct movie {
    src_t f; win_t w[2]; uint32_t tick;
    int   ms, rate, pic, loops; char note[96];
    mp4_t mp4; avc_t *avc; aac_t *aac; int vi, ai, end; uint8_t *buf; uint32_t cap; int from;
    plm_t *plm; uint32_t plmat; int16_t s16[PLM_AUDIO_SAMPLES_PER_FRAME * 2];
    gif_t *gif; int gifat, gw, gh;
};

/* two windows: the sound and the pictures may lie apart */
static int rd(movie_t *m, uint32_t off, void *to, uint32_t n)
{
    if (off >= m->f.size) return 0;
    if (n > m->f.size - off) n = m->f.size - off;
    if (n > WIN / 2) return m->f.at(m->f.ctx, off, to, n);
    win_t *w = 0;
    for (int i = 0; i < 2; i++) if (m->w[i].b && off >= m->w[i].at && off + n <= m->w[i].at + m->w[i].n) w = &m->w[i];
    if (!w) {
        w = m->w[0].used <= m->w[1].used ? &m->w[0] : &m->w[1];
        if (!w->b && !(w->b = malloc(WIN))) return m->f.at(m->f.ctx, off, to, n);
        uint32_t k = m->f.size - off < WIN ? m->f.size - off : WIN; w->at = off & ~4095u;
        if (k > WIN - (off - w->at)) k = WIN - (off - w->at);
        int got = m->f.at(m->f.ctx, w->at, w->b, k + (off - w->at));
        w->n = got > 0 ? (uint32_t)got : 0;
        if (off + n > w->at + w->n) return 0;
    }
    w->used = ++m->tick;
    memcpy(to, w->b + (off - w->at), n);
    return (int)n;
}
static int rd_ctx(void *c, uint32_t off, void *to, uint32_t n) { return rd(c, off, to, n); }

static void plm_fill(plm_buffer_t *b, void *user)
{
    movie_t *m = user; uint8_t t[16384]; int n = rd(m, m->plmat, t, sizeof t);
    if (n > 0) { m->plmat += (uint32_t)n; plm_buffer_write(b, t, (size_t)n); } else plm_buffer_signal_end(b);
}
static void plm_jump(plm_buffer_t *b, size_t at, void *user) { (void)b; ((movie_t *)user)->plmat = (uint32_t)at; }
static size_t plm_where(plm_buffer_t *b, void *user) { (void)b; return ((movie_t *)user)->plmat; }

static int need(movie_t *m, uint32_t n)
{
    if (n <= m->cap) return 1;
    uint8_t *b = realloc(m->buf, n + 65536);
    if (!b) return 0;
    m->buf = b; m->cap = n + 65536;
    return 1;
}
static void say(movie_t *m, const char *what, const char *codec)
{
    static const char *const known[][2] = { { "hvc1", "H.265" }, { "hev1", "H.265" }, { "av01", "AV1" }, { "vp09", "VP9" }, { "mp4v", "MPEG-4 Part 2" }, { "Opus", "Opus" },
        { "ac-3", "Dolby Digital" }, { "ec-3", "Dolby Digital Plus" }, { "alac", "Apple Lossless" }, { "fLaC", "FLAC" }, { "jpeg", "Motion JPEG" }, { "apcn", "ProRes" } };
    for (unsigned i = 0; i < sizeof known / sizeof *known; i++) if (!strcmp(codec, known[i][0])) codec = known[i][1];
    size_t k = strlen(m->note);
    snprintf(m->note + k, sizeof m->note - k, "%sThe %s is %s, which can't be played.", k ? " " : "", what, codec);
}

movie_t *mv_open(const src_t *f, const char **why)
{
    movie_t *m = calloc(1, sizeof *m); uint8_t h[12] = { 0 };
    if (!m) { *why = "Not enough memory"; return 0; }
    m->f = *f; m->from = NOFROM; *why = "This is not a film that can be played";
    rd(m, 0, h, 12);
    if (!memcmp(h, "GIF8", 4)) {
        uint8_t *d = f->size < 64u << 20 ? malloc(f->size) : 0;
        if (d && f->at(f->ctx, 0, d, f->size) != (int)f->size) { free(d); d = 0; }
        if (d) m->gif = gif_open(d, (int)f->size, &m->gw, &m->gh);
        if (!m->gif) { mv_close(m); return 0; }
        m->pic = m->loops = 1;
        return m;
    }
    if (!memcmp(h, "\0\0\1\xBA", 4)) {
        plm_buffer_t *b = plm_buffer_create_with_callbacks(plm_fill, plm_jump, plm_where, f->size, m);
        m->plm = b ? plm_create_with_buffer(b, 1) : 0;
        if (!m->plm || !plm_has_headers(m->plm) || (!plm_get_num_video_streams(m->plm) && !plm_get_num_audio_streams(m->plm))) { *why = "Only MPEG-1 films can be played, and this is another kind of MPEG"; mv_close(m); return 0; }
        m->pic = plm_get_num_video_streams(m->plm) > 0 && plm_get_width(m->plm) > 0;
        m->rate = plm_get_num_audio_streams(m->plm) > 0 ? plm_get_samplerate(m->plm) : 0;
        m->ms = (int)(plm_get_duration(m->plm) * 1000);
        return m;
    }
    if (!memcmp(h, "RIFF", 4) || !memcmp(h, "\x1A\x45\xDF\xA3", 4) || !memcmp(h, "OggS", 4) || !memcmp(h, "FLV", 3)) {
        *why = h[0] == 'R' ? "AVI films can't be played, only MP4 and MPEG-1" : h[0] == 0x1A ? "MKV and WebM films can't be played, only MP4 and MPEG-1" : "Only MP4 and MPEG-1 films can be played";
        mv_close(m); return 0;
    }
    src_t own = { rd_ctx, m, f->size };
    if (!mp4_open(&m->mp4, &own, why)) {
        if (m->mp4.v.other[0]) { say(m, "picture", m->mp4.v.other); static char w[96]; strcpy(w, m->note); *why = w; }
        mv_close(m); return 0;
    }
    if (m->mp4.v.kind) m->avc = avc_open(m->mp4.v.extra, m->mp4.v.extran);
    if (m->mp4.a.kind) m->aac = aac_open(m->mp4.a.extra, m->mp4.a.extran, &m->rate);
    m->pic = m->avc != 0; m->ms = m->mp4.ms;
    if (!m->avc && (m->mp4.v.other[0] || m->mp4.v.kind)) say(m, "picture", m->mp4.v.kind ? "a kind of H.264" : m->mp4.v.other);
    if (!m->aac && (m->mp4.a.other[0] || m->mp4.a.kind)) say(m, "sound", m->mp4.a.kind ? "a kind of AAC" : m->mp4.a.other);
    if (!m->avc && !m->aac) { static char w[96]; strcpy(w, m->note[0] ? m->note : "Not enough memory for this film"); *why = w; mv_close(m); return 0; }
    return m;
}
void mv_close(movie_t *m)
{
    if (!m) return;
    avc_close(m->avc); aac_close(m->aac); mp4_close(&m->mp4);
    if (m->plm) plm_destroy(m->plm);
    gif_close(m->gif);
    free(m->w[0].b); free(m->w[1].b); free(m->buf); free(m);
}
int mv_length(const movie_t *m) { return m->ms; }
int mv_rate(const movie_t *m) { return m->rate; }
int mv_has_picture(const movie_t *m) { return m->pic; }
int mv_loops(const movie_t *m) { return m->loops; }
const char *mv_note(const movie_t *m) { return m->note; }

/* no other picture needs this one: nal_ref_idc is 0 in its first slice */
static int alone(const movie_t *m, const uint8_t *d, uint32_t n)
{
    uint32_t lb = m->mp4.v.extran > 4 ? (m->mp4.v.extra[4] & 3u) + 1 : 4, p = 0;
    while (p + lb < n) {
        uint32_t l = 0;
        for (uint32_t i = 0; i < lb; i++) l = l << 8 | d[p++];
        int t = d[p] & 31;
        if (t == 1 || t == 5) return !(d[p] & 0x60);
        if (l > n - p) break;
        p += l;
    }
    return 0;
}
int mv_picture(movie_t *m, pic_t *p, int late)
{
    memset(p, 0, sizeof *p);
    if (m->gif) {
        int d = 0; const uint32_t *x = gif_next(m->gif, &d);
        if (!x) return 0;
        p->rgb = x; p->w = m->gw; p->h = m->gh; p->pts = m->gifat; m->gifat += d;
        return 1;
    }
    if (m->plm) {
        plm_frame_t *f = plm_decode_video(m->plm);
        if (!f) return 0;
        p->y = f->y.data; p->u = f->cb.data; p->v = f->cr.data; p->ys = (int)f->y.width; p->uvs = (int)f->cb.width;
        p->w = (int)f->width; p->h = (int)f->height; p->pts = (int)(f->time * 1000);
        return 1;
    }
    const trk_t *t = &m->mp4.v; int got = 0;
    while (m->avc && !got) {
        if (m->vi < t->n) {
            const smp_t *s = &t->s[m->vi++];
            if (!need(m, s->size) || rd(m, s->off, m->buf, s->size) != (int)s->size) continue;
            if ((late > 60 || s->pts < m->from) && alone(m, m->buf, s->size)) { if (s->pts < m->from) return 2; continue; }
            got = avc_put(m->avc, m->buf, (int)s->size, s->pts + 100000, p);       /* it is kept unsigned */
        } else if (!(got = avc_flush(m->avc, p))) return 0;
        if (got) { p->pts -= 100000; p->turn = t->turn; p->hd = p->h >= 720 || p->w >= 1280; }
        if (m->from > NOFROM && (!got || p->pts < m->from)) return 2;               /* on the way to where a jump goes */
    }
    m->from = NOFROM;
    return got;
}
int mv_sound(movie_t *m, const int16_t **lr, int *ms)
{
    if (m->plm) {
        plm_samples_t *s = plm_decode_audio(m->plm);
        if (!s) return 0;
        for (int i = 0; i < (int)s->count * 2; i++) { float v = s->interleaved[i] * 32767.0f; m->s16[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }
        *lr = m->s16; *ms = (int)(s->time * 1000);
        return (int)s->count;
    }
    const trk_t *t = &m->mp4.a;
    while (m->aac && m->ai < t->n) {
        const smp_t *s = &t->s[m->ai++];
        if (!need(m, s->size) || rd(m, s->off, m->buf, s->size) != (int)s->size) continue;
        int n = aac_put(m->aac, m->buf, (int)s->size, lr);
        if (n > 0) { *ms = s->pts; if (s->pts < 0) continue; return n; }
    }
    return 0;
}
int mv_seek(movie_t *m, int ms)
{
    if (ms < 0) ms = 0;
    if (m->gif) return m->gifat;
    if (m->plm) { plm_seek(m->plm, ms / 1000.0, 0); return (int)(plm_get_time(m->plm) * 1000); }
    const trk_t *v = &m->mp4.v, *a = &m->mp4.a;
    if (m->avc) {
        int k = 0;
        for (int i = 0; i < v->n; i++) { if (v->s[i].dts > ms) break; if (v->s[i].key && v->s[i].pts <= ms) k = i; }
        avc_reset(m->avc); m->vi = k; m->from = ms - 20;
    }
    if (m->aac) {
        int i = 0;
        while (i < a->n && a->s[i].pts < ms) i++;
        m->ai = i > 1 ? i - 1 : 0; aac_reset(m->aac);
    }
    return ms;
}
int mv_skip(movie_t *m, int ms)
{
    const trk_t *v = &m->mp4.v; int k = 0;
    if (!m->avc) return 0;
    for (int i = m->vi; i < v->n && v->s[i].dts <= ms; i++) if (v->s[i].key && v->s[i].pts <= ms) k = i;
    if (!k) return 0;
    avc_reset(m->avc); m->vi = k; m->from = NOFROM;
    return 1;
}

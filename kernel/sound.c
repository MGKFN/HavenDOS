/* ════════════════════════════════════════════════════════════════════
   kernel/sound.c -- the mixer, v0.9.17. See include/sound.h.

   The card plays a ring over and over. Each run of snd_work():

     1. reads where the card is (out->pos());
     2. zeroes what it has played since the last run, so a stall
        plays silence instead of the old audio again;
     3. if the card has overtaken what we wrote (an underrun: nothing
        polled for longer than the fill-ahead), starts writing again
        just ahead of the card, and counts it;
     4. mixes the stream and the effects into the ring until it holds
        SND_AHEAD_MS of sound ahead of the card.

   Everything is 48 kHz 16-bit stereo here; sources at other rates are
   resampled on the way in (linear, with the fraction carried across
   calls so a 44.1 kHz MP3 does not click every 10 ms).
   ════════════════════════════════════════════════════════════════════ */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/sound.h"
#include "../include/klog.h"

extern void *kmalloc(size_t);
extern void  kfree(void *);

#ifndef SOUND_HOST_TEST
#include "../include/kpoll.h"
extern int  cfg_snd_volume(void);
extern void cfg_set_snd_volume(int v);
extern int  cfg_snd_muted(void);
extern void cfg_set_snd_muted(int v);
extern int  cfg_snd_system(void);
extern void cfg_set_snd_system(int v);
extern void cfg_save(void);
extern int  hda_init(void);
#else
static int  g_cfg_vol = 60, g_cfg_mute, g_cfg_sys = 1;
static int  cfg_snd_volume(void){ return g_cfg_vol; }
static void cfg_set_snd_volume(int v){ g_cfg_vol = v; }
static int  cfg_snd_muted(void){ return g_cfg_mute; }
static void cfg_set_snd_muted(int v){ g_cfg_mute = v; }
static int  cfg_snd_system(void){ return g_cfg_sys; }
static void cfg_set_snd_system(int v){ g_cfg_sys = v; }
static void cfg_save(void){}
#endif

/* ── outputs ─────────────────────────────────────────────────────── */
#define SND_MAX_OUT 4
static const snd_out_t *g_outs[SND_MAX_OUT];
static int  g_nout;
static int  g_cur = -1;
static uint32_t g_w;            /* our write offset in the ring, bytes */
static uint32_t g_last;         /* the card's position at the last run */
static int  g_started;
static uint32_t g_underruns, g_fills, g_runs;

/* ── volume ──────────────────────────────────────────────────────
   Kept in the settings (kernel/config.c) and read from there each
   time: the mixer starts before the disk's config has been read. */
#define g_vol  (cfg_snd_volume())
#define g_mute (cfg_snd_muted())
#define g_sys  (cfg_snd_system())
static void cfg_once(void) {}

int  snd_volume(void)  { return g_vol; }
int  snd_muted(void)   { return g_mute; }
int  snd_system_sounds(void) { return g_sys; }
void snd_set_volume(int v)
{
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    cfg_set_snd_volume(v);
}
void snd_set_muted(int m) { cfg_set_snd_muted(m ? 1 : 0); }
void snd_set_system_sounds(int on) { cfg_set_snd_system(on ? 1 : 0); cfg_save(); }

/* The gain for a volume, Q16. Squared, so that the bottom half of the
   slider is not all "almost silent" and the top half "all loud" --
   loudness is heard roughly logarithmically, and v^2 is the usual
   cheap stand-in for that. */
static uint32_t gain_q16(void)
{
    if (g_mute || g_vol <= 0) return 0;
    return (uint32_t)((uint32_t)g_vol * (uint32_t)g_vol * 65536u / 10000u);
}

/* ── the stream ──────────────────────────────────────────────────── */
static snd_pull_fn g_pull;
static void *g_ctx;
static int  g_srate = SND_RATE, g_sch = 2, g_paused, g_ended;
static uint32_t g_step;          /* source frames per output frame, 16.16 */
static uint32_t g_frac;          /* position between s0 and s1, 16.16    */
static int16_t  g_s0[2], g_s1[2];/* the two source frames around us      */
static int      g_have1;
static uint32_t g_consumed;
#define SBUF_FRAMES 1152
static int16_t  g_sbuf[SBUF_FRAMES * 2];
static int      g_sn, g_si;      /* frames in g_sbuf, next one to take   */

void snd_stream_start(snd_pull_fn pull, void *ctx, int rate, int channels)
{
    g_pull = 0;                  /* no snd_work() sees half a setup */
    g_ctx = ctx;
    g_srate = rate > 0 ? rate : SND_RATE;
    g_sch = channels == 1 ? 1 : 2;
    g_step = (uint32_t)(((uint64_t)g_srate << 16) / SND_RATE);
    g_frac = 0; g_have1 = 0; g_sn = g_si = 0; g_consumed = 0;
    g_paused = 0; g_ended = 0;
    g_s0[0] = g_s0[1] = g_s1[0] = g_s1[1] = 0;
    g_pull = pull;
}
void snd_stream_stop(void) { g_pull = 0; g_ended = 0; g_paused = 0; }
static void (*g_end_fn)(void);
void snd_stream_on_end(void (*fn)(void)) { g_end_fn = fn; }
int  snd_stream_active(void) { return g_pull != 0 && !g_ended; }
void snd_stream_pause(int p) { g_paused = p ? 1 : 0; }
int  snd_stream_paused(void) { return g_paused; }
uint32_t snd_stream_frames_out(void) { return g_consumed; }

/* the next source frame, as stereo; 0 at the end of the stream */
static int src_next(int16_t *lr)
{
    if (g_si >= g_sn) {
        if (!g_pull) return 0;
        int n = g_pull(g_sbuf, SBUF_FRAMES, g_ctx);
        if (n <= 0) { g_ended = 1; return 0; }
        if (n > SBUF_FRAMES) n = SBUF_FRAMES;
        g_sn = n; g_si = 0;
    }
    if (g_sch == 1) { lr[0] = lr[1] = g_sbuf[g_si]; }
    else { lr[0] = g_sbuf[g_si * 2]; lr[1] = g_sbuf[g_si * 2 + 1]; }
    g_si++;
    g_consumed++;
    return 1;
}

/* mix `n` output frames of the stream into acc (L,R interleaved) */
static void stream_mix(int32_t *acc, int n)
{
    if (!g_pull || g_paused || g_ended) return;
    if (!g_have1) {
        if (!src_next(g_s0)) return;
        if (!src_next(g_s1)) { g_s1[0] = g_s0[0]; g_s1[1] = g_s0[1]; }
        g_have1 = 1;
    }
    for (int i = 0; i < n; i++) {
        int32_t f = (int32_t)(g_frac >> 1);          /* 15 bits */
        acc[i * 2]     += g_s0[0] + (((g_s1[0] - g_s0[0]) * f) >> 15);
        acc[i * 2 + 1] += g_s0[1] + (((g_s1[1] - g_s0[1]) * f) >> 15);
        g_frac += g_step;
        while (g_frac >= 65536u) {
            g_frac -= 65536u;
            g_s0[0] = g_s1[0]; g_s0[1] = g_s1[1];
            if (!src_next(g_s1)) { if (g_ended) return; }
        }
    }
}

/* ── effects ─────────────────────────────────────────────────────── */
#define SND_VOICES 6
typedef struct { int16_t *pcm; uint32_t frames, at; int fresh; } voice_t;   /* 48 kHz stereo */
static voice_t g_v[SND_VOICES];

int snd_effect(const int16_t *pcm, uint32_t frames, int rate, int channels)
{
    if (!pcm || !frames || rate <= 0) return 0;
    if (channels != 1) channels = 2;
    uint64_t outn = ((uint64_t)frames * SND_RATE + (uint32_t)rate - 1) / (uint32_t)rate;
    if (outn > SND_RATE * 30u) outn = SND_RATE * 30u;          /* 30 s at most */
    int slot = -1;
    for (int i = 0; i < SND_VOICES; i++) if (!g_v[i].pcm) { slot = i; break; }
    if (slot < 0) {                                            /* the oldest goes */
        uint32_t best = 0; slot = 0;
        for (int i = 0; i < SND_VOICES; i++) if (g_v[i].at >= best) { best = g_v[i].at; slot = i; }
        kfree(g_v[slot].pcm); g_v[slot].pcm = 0;
    }
    int16_t *o = (int16_t *)kmalloc((size_t)outn * 4u);
    if (!o) return 0;
    uint32_t step = (uint32_t)(((uint64_t)(uint32_t)rate << 16) / SND_RATE), pos = 0;
    for (uint32_t i = 0; i < (uint32_t)outn; i++, pos += step) {
        uint32_t k = pos >> 16, f = (pos & 0xFFFF) >> 1;
        uint32_t k1 = k + 1 < frames ? k + 1 : k;
        if (k >= frames) { k = k1 = frames - 1; f = 0; }
        for (int c = 0; c < 2; c++) {
            int cc = channels == 1 ? 0 : c;
            int32_t a = pcm[k * channels + cc], b = pcm[k1 * channels + cc];
            o[i * 2 + c] = (int16_t)(a + (((b - a) * (int32_t)f) >> 15));
        }
    }
    g_v[slot].frames = (uint32_t)outn; g_v[slot].at = 0; g_v[slot].fresh = 1; g_v[slot].pcm = o;
    return 1;
}

static void effects_mix(int32_t *acc, int n)
{
    for (int v = 0; v < SND_VOICES; v++) {
        voice_t *p = &g_v[v];
        if (!p->pcm) continue;
        int k = 0;
        while (k < n && p->at < p->frames) {
            acc[k * 2]     += p->pcm[p->at * 2];
            acc[k * 2 + 1] += p->pcm[p->at * 2 + 1];
            k++; p->at++;
        }
        if (p->at >= p->frames) { kfree(p->pcm); p->pcm = 0; }
    }
}

/* ── the fill ────────────────────────────────────────────────────── */
#define CHUNK 256
static int32_t g_acc[CHUNK * 2];

static void ring_zero(const snd_out_t *o, uint32_t from, uint32_t to)
{
    if (from == to) return;
    if (from < to) { memset(o->ring + from, 0, to - from); return; }
    memset(o->ring + from, 0, o->ring_bytes - from);
    memset(o->ring, 0, to);
}

static void mix_into(const snd_out_t *o, uint32_t frames)
{
    uint32_t g = gain_q16();
    while (frames) {
        int n = frames > CHUNK ? CHUNK : (int)frames;
        memset(g_acc, 0, sizeof g_acc);
        stream_mix(g_acc, n);
        effects_mix(g_acc, n);
        int16_t *dst = (int16_t *)(o->ring + g_w);
        int room = (int)((o->ring_bytes - g_w) / 4u);         /* frames to the end */
        for (int i = 0; i < n; i++) {
            if (i == room) dst = (int16_t *)o->ring - i * 2;   /* wrap */
            for (int c = 0; c < 2; c++) {
                int64_t s = ((int64_t)g_acc[i * 2 + c] * g) >> 16;
                if (s > 32767) s = 32767;
                if (s < -32768) s = -32768;
                dst[i * 2 + c] = (int16_t)s;
            }
        }
        g_w = (g_w + (uint32_t)n * 4u) % o->ring_bytes;
        frames -= (uint32_t)n;
    }
}

static int any_voice(void)
{
    for (int v = 0; v < SND_VOICES; v++) if (g_v[v].pcm) return 1;
    return 0;
}

extern void uaudio_poll(void) __attribute__((weak));
void snd_work(void)
{
    if (uaudio_poll) uaudio_poll();          /* USB headsets come and go */
    if (g_cur < 0) return;
    const snd_out_t *o = g_outs[g_cur];
    if (!o || !o->ring || !g_started) return;
    g_runs++;
    if (o->service && (g_runs % 50u) == 0) o->service();

    uint32_t rb = o->ring_bytes;
    uint32_t pos = o->pos() & ~3u;
    if (pos >= rb) pos = 0;
    ring_zero(o, g_last, pos);
    g_last = pos;

    if (g_pull && g_ended) { g_pull = 0; g_ended = 0; if (g_end_fn) g_end_fn(); }

    uint32_t target = (SND_RATE * SND_AHEAD_MS / 1000u) * 4u;
    if (target > rb / 2) target = rb / 2;
    uint32_t lead = 4u * 480u;                 /* 10 ms: where a new sound starts */
    uint32_t ahead = (g_w + rb - pos) % rb;
    int overtaken = ahead > rb / 2 + target / 2;
    int active = any_voice() || (g_pull && !g_paused && !g_ended);
    if (overtaken) {
        if (active) g_underruns++;             /* nothing polled for too long */
        g_w = (pos + lead) % rb;
        ahead = lead;
    }
    if (!active) {
        if (ahead < lead) { g_w = (pos + lead) % rb; }
        return;
    }
    /* a sound that has just started goes in 10 ms ahead of the card,
       over what is already queued, instead of after it: a click or a
       ding 250 ms late is heard as late */
    if (ahead > lead) {
        uint32_t gq = gain_q16(), from = (pos + lead) % rb, n = (ahead - lead) / 4u;
        for (int v = 0; v < SND_VOICES; v++) {
            voice_t *p = &g_v[v];
            if (!p->pcm || !p->fresh) continue;
            uint32_t at = from;
            for (uint32_t i = 0; i < n && p->at < p->frames; i++) {
                int16_t *d = (int16_t *)(o->ring + at);
                for (int c = 0; c < 2; c++) {
                    int32_t x = d[c] + (int32_t)(((int64_t)p->pcm[p->at * 2 + c] * gq) >> 16);
                    d[c] = (int16_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : x);
                }
                p->at++;
                at = (at + 4u) % rb;
            }
            if (p->at >= p->frames) { kfree(p->pcm); p->pcm = 0; }
        }
    }
    for (int v = 0; v < SND_VOICES; v++) g_v[v].fresh = 0;
    if (ahead < target) { mix_into(o, (target - ahead) / 4u); g_fills++; }
    /* the stream ran out while mixing: tell its owner, here and not
       from inside pull(), so it can start the next one */
    if (g_pull && g_ended) {
        g_pull = 0; g_ended = 0;
        if (g_end_fn) g_end_fn();
    }
}

uint32_t snd_underruns(void) { return g_underruns; }
uint32_t snd_fills(void)     { return g_fills; }
uint32_t snd_ahead_ms(void)
{
    if (g_cur < 0 || !g_outs[g_cur]) return 0;
    const snd_out_t *o = g_outs[g_cur];
    uint32_t pos = o->pos() & ~3u;
    return ((g_w + o->ring_bytes - pos) % o->ring_bytes) / 4u * 1000u / SND_RATE;
}

/* ── outputs ─────────────────────────────────────────────────────── */
static int out_begin(int i)
{
    const snd_out_t *o = g_outs[i];
    g_started = 0;
    if (!o) return -1;
    memset(o->ring, 0, o->ring_bytes);
    if (o->start && o->start() < 0) return -1;
    g_last = o->pos() & ~3u;
    if (g_last >= o->ring_bytes) g_last = 0;
    g_w = (g_last + 4u * 480u) % o->ring_bytes;
    g_cur = i;
    g_started = 1;
    return 0;
}

int snd_register(const snd_out_t *o)
{
    if (!o || g_nout >= SND_MAX_OUT) return -1;
    for (int i = 0; i < g_nout; i++) if (g_outs[i] == o) return i;
    int i = g_nout++;
    g_outs[i] = o;
    klog(KLOG_INFO, "sound: output %d is %s", i, o->name);
    /* the first output, or a newly plugged one (a USB headset): play through it */
    if (g_cur < 0 || i > 0) {
        if (g_cur >= 0 && g_outs[g_cur]->stop) g_outs[g_cur]->stop();
        if (out_begin(i) < 0) { g_cur = -1; g_started = 0; }
    }
    return i;
}

void snd_unregister(const snd_out_t *o)
{
    int k = -1;
    for (int i = 0; i < g_nout; i++) if (g_outs[i] == o) k = i;
    if (k < 0) return;
    int was = (k == g_cur);
    if (was) { g_started = 0; if (o->stop) o->stop(); }
    for (int i = k; i + 1 < g_nout; i++) g_outs[i] = g_outs[i + 1];
    g_outs[--g_nout] = 0;
    if (was) { g_cur = -1; if (g_nout) out_begin(0); }
    else if (g_cur > k) g_cur--;
}

int  snd_output_count(void) { return g_nout; }
const char *snd_output_name(int i) { return (i >= 0 && i < g_nout) ? g_outs[i]->name : ""; }
int  snd_output_current(void) { return g_cur; }
int  snd_output_select(int i)
{
    if (i < 0 || i >= g_nout) return -1;
    if (i == g_cur) return 0;
    if (g_cur >= 0 && g_outs[g_cur]->stop) g_outs[g_cur]->stop();
    return out_begin(i);
}
int  snd_ready(void) { return g_cur >= 0 && g_started; }

/* ── synthesis: tones and the system sounds ──────────────────────── */

/* sin(2*pi*x) for any x >= 0, from a 1024-entry table built once with
   a Taylor series (no libm in the kernel). */
static float g_sin[1025];
static int   g_sin_ok;
static void sin_table(void)
{
    for (int i = 0; i <= 1024; i++) {
        /* fold to [-pi/2, pi/2] where 9 terms are exact to float */
        float x = (float)i / 1024.0f * 6.28318530718f, sgn = 1.0f;
        if (x > 3.14159265359f) { x -= 3.14159265359f; sgn = -1.0f; }
        if (x > 1.57079632679f) x = 3.14159265359f - x;
        float x2 = x * x, t = x, s = x;
        for (int k = 1; k < 9; k++) { t *= -x2 / (float)((2 * k) * (2 * k + 1)); s += t; }
        g_sin[i] = sgn * s;
    }
    g_sin_ok = 1;
}
static float sin01(float x)
{
    x -= (float)(int)x;
    float p = x * 1024.0f;
    int i = (int)p;
    float f = p - (float)i;
    return g_sin[i] + (g_sin[i + 1] - g_sin[i]) * f;
}

typedef struct { uint16_t hz; uint16_t at_ms; uint16_t len_ms; uint8_t vol; uint8_t bright; } note_t;

/* a bell-ish note: fundamental plus a little 2nd and 3rd harmonic,
   a 4 ms attack and an exponential decay over its length */
static void render(int16_t *buf, uint32_t frames, const note_t *n, int count)
{
    if (!g_sin_ok) sin_table();
    memset(buf, 0, frames * 2u);
    for (int k = 0; k < count; k++) {
        uint32_t start = (uint32_t)n[k].at_ms * (SND_RATE / 1000u);
        uint32_t len = (uint32_t)n[k].len_ms * (SND_RATE / 1000u);
        float ph = 0, dph = (float)n[k].hz / (float)SND_RATE;
        float amp = (float)n[k].vol * 90.0f;
        float decay = 1.0f - 5.0f / (float)(len ? len : 1);
        float env = 1.0f, b = (float)n[k].bright / 100.0f;
        uint32_t att = SND_RATE / 250u;
        for (uint32_t i = 0; i < len && start + i < frames; i++) {
            float a = env * amp * (i < att ? (float)i / (float)att : 1.0f);
            float s = sin01(ph) + b * 0.5f * sin01(ph * 2.0f) + b * 0.25f * sin01(ph * 3.0f);
            int32_t v = buf[start + i] + (int32_t)(s * a);
            if (v > 32767) v = 32767;
            if (v < -32768) v = -32768;
            buf[start + i] = (int16_t)v;
            ph += dph; if (ph >= 1.0f) ph -= 1.0f;
            if (i >= att) env *= decay;
        }
    }
}

static int play_notes(const note_t *n, int count)
{
    if (!snd_ready()) return 0;
    uint32_t end = 0;
    for (int k = 0; k < count; k++) {
        uint32_t e = (uint32_t)n[k].at_ms + n[k].len_ms;
        if (e > end) end = e;
    }
    uint32_t frames = end * (SND_RATE / 1000u);
    int16_t *b = (int16_t *)kmalloc(frames * 2u);
    if (!b) return 0;
    render(b, frames, n, count);
    int ok = snd_effect(b, frames, SND_RATE, 1);
    kfree(b);
    return ok;
}

int snd_tone(uint32_t hz, uint32_t ms)
{
    if (ms > 5000) ms = 5000;
    note_t n = { (uint16_t)hz, 0, (uint16_t)ms, 160, 0 };
    /* a held tone, not a bell: render with a slow decay */
    return play_notes(&n, 1);
}

/* C5 523, E5 659, G5 784, C6 1047, E6 1319, G6 1568, A4 440, F4 349 */
static const note_t s_startup[] = {
    { 523,   0, 900, 120, 40 }, { 659, 110, 900, 110, 40 },
    { 784, 220, 900, 110, 40 }, {1047, 330,1400, 130, 50 },
    { 523, 330,1400,  60, 20 },
};
static const note_t s_notify[]  = { {1319, 0, 420, 110, 30 }, {1047, 120, 600, 110, 30 } };
static const note_t s_error[]   = { { 440, 0, 260, 140, 60 }, { 330, 140, 420, 140, 60 } };
static const note_t s_login[]   = { { 784, 0, 500, 110, 30 }, {1175, 120, 800, 110, 30 } };
static const note_t s_volume[]  = { {1047, 0, 120, 120, 20 } };
static const note_t s_levelup[] = { { 523, 0, 160, 120, 40 }, { 659, 70, 160, 120, 40 },
                                    { 784,140, 160, 120, 40 }, {1047,210, 400, 130, 40 } };
static const note_t s_gameover[]= { { 784, 0, 260, 120, 40 }, { 659,140, 260, 120, 40 },
                                    { 523,280, 260, 120, 40 }, { 392,420, 900, 130, 40 } };
static const note_t s_test[]    = { { 659, 0, 500, 120, 30 }, { 784, 180, 500, 120, 30 },
                                    {1047, 360, 900, 120, 30 } };

int snd_system(int which)
{
    if (!snd_ready()) return 0;
    cfg_once();
    if (!g_sys && which != SND_SYS_TEST && which != SND_SYS_VOLUME
        && which != SND_SYS_LEVELUP && which != SND_SYS_GAMEOVER) return 1;  /* off, but handled */
#define PLAY(a) play_notes(a, (int)(sizeof a / sizeof a[0]))
    switch (which) {
    case SND_SYS_STARTUP:  return PLAY(s_startup);
    case SND_SYS_NOTIFY:   return PLAY(s_notify);
    case SND_SYS_ERROR:    return PLAY(s_error);
    case SND_SYS_LOGIN:    return PLAY(s_login);
    case SND_SYS_VOLUME:   return PLAY(s_volume);
    case SND_SYS_LEVELUP:  return PLAY(s_levelup);
    case SND_SYS_GAMEOVER: return PLAY(s_gameover);
    case SND_SYS_TEST:     return PLAY(s_test);
    }
#undef PLAY
    return 0;
}

/* ── the volume keys ─────────────────────────────────────────────── */
#ifndef SOUND_HOST_TEST
extern void toast_info(const char *m);
void snd_volume_step(int delta)
{
    char m[40];
    cfg_once();
    if (delta == 0) { snd_set_muted(!g_mute); }
    else { if (g_mute) snd_set_muted(0); snd_set_volume(g_vol + delta); }
    if (g_mute) klog_snprintf(m, sizeof m, "Sound muted");
    else klog_snprintf(m, sizeof m, "Volume %d%%", g_vol);
    toast_info(m);
    if (!g_mute) snd_system(SND_SYS_VOLUME);
    cfg_save();
}

int snd_init(void)
{
    static int done;
    if (done) return snd_ready();
    done = 1;
    cfg_once();
    hda_init();
    kpoll_register("sound", 10, snd_work);   /* kpoll-site-ok: the mixer, once at boot */
    { extern void keyboard_set_volume_hook(void (*fn)(int)); keyboard_set_volume_hook(snd_volume_step); }
    return snd_ready();
}
#endif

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
#include "../include/kpoll_asm.h"

extern void *kmalloc(size_t);
extern void  kfree(void *);

#ifndef SOUND_HOST_TEST
#include "../include/kpoll.h"
extern uint32_t get_ticks(void);           /* 10 ms units */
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
static volatile int g_cur = -1;
static uint32_t g_w;            /* our write offset in the ring, bytes */
static uint32_t g_last;         /* the card's position at the last run */
static volatile int g_started;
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

/* ── the stream ──────────────────────────────────────────────────────
   v0.9.18.9: TWO HALVES, SO A BUSY MOMENT IS NOT A GAP.

   Until now one kpoll client did everything: decode, resample, mix into
   the card's ring, 250 ms ahead. Anything that kept kernel_poll() from
   running for longer than that -- a USB stick being read (kpoll_enter
   refuses the poll for the whole transfer), an app opening, a Wi-Fi
   scan, the next song being loaded -- and the card played silence.
   That is the stutter "when something happens".

   Now:
     DECODE (task context, snd_work): pulls from the player, resamples
     to 48 kHz stereo and fills a FIFO SND_FIFO_MS deep. Floating point
     (minimp3) lives only here.

     FEED (interrupt context, snd_irq, every 10 ms from the timer, for an
     output that says it can be fed from there -- HD Audio): copies from
     the FIFO and the effects into the ring, a short way ahead of the
     card. Integer only, no allocation, touches nothing but this file's
     own state and the ring. kpoll.h's rule is about shared buffers that
     are not reentrant; this half shares none -- the FIFO has one writer
     (decode) and one reader (feed), each owning its own counter.

   So the music survives the main path being away for SND_FIFO_MS, not
   250 ms. An output that cannot be fed from an interrupt (a USB headset:
   its pos() queues isochronous transfers on the xHCI) is fed from
   snd_work as before. */
static snd_pull_fn g_pull;
static void *g_ctx;
static int  g_srate = SND_RATE, g_sch = 2;
static volatile int g_paused;
static int  g_ended;
static volatile int g_decoding;    /* stream_decode() is running (never nests) */              /* pull() returned 0 (decode side) */
static uint32_t g_step;          /* source frames per output frame, 16.16 */
static uint32_t g_frac;          /* position between s0 and s1, 16.16    */
static int16_t  g_s0[2], g_s1[2];/* the two source frames around us      */
static int      g_have1;
static int      g_adv;           /* the frame at (s0,s1,frac) is written: step on */
#define SBUF_FRAMES 1152
static int16_t  g_sbuf[SBUF_FRAMES * 2];
static int      g_sn, g_si;      /* frames in g_sbuf, next one to take   */

/* the FIFO: 48 kHz stereo, decoded and resampled */
#define FIFO_FRAMES ((uint32_t)(SND_RATE / 1000u * SND_FIFO_MS))
static int16_t  g_fifo[FIFO_FRAMES * 2];
static volatile uint32_t g_fw;   /* frames written, ever (decode)        */
static volatile uint32_t g_fr;   /* frames read, ever (feed)             */
static volatile int g_src_done;  /* decode: nothing more is coming       */
static volatile int g_drained;   /* feed: ...and the FIFO is empty       */
static volatile int g_flush;     /* feed: drop what is queued in the ring */
static volatile uint32_t g_consumed_out;  /* stream frames fed, at 48 kHz */

#define BARRIER() __asm__ volatile("" ::: "memory")

/* the stream is about to change under the feed: stop it looking */
static uint32_t stream_lock(void)   { return kpoll_irq_save(); }
static void stream_unlock(uint32_t f){ kpoll_irq_restore(f); }

static void fifo_reset(void)
{
    g_fw = g_fr = 0; g_src_done = 0; g_drained = 0; g_consumed_out = 0;
}

void snd_stream_start(snd_pull_fn pull, void *ctx, int rate, int channels)
{
    uint32_t f = stream_lock();
    g_pull = 0;                  /* no snd_work() sees half a setup */
    g_ctx = ctx;
    g_srate = rate > 0 ? rate : SND_RATE;
    g_sch = channels == 1 ? 1 : 2;
    g_step = (uint32_t)(((uint64_t)g_srate << 16) / SND_RATE);
    g_frac = 0; g_have1 = 0; g_sn = g_si = 0; g_adv = 0;
    g_paused = 0; g_ended = 0;
    g_s0[0] = g_s0[1] = g_s1[0] = g_s1[1] = 0;
    fifo_reset();
    g_flush = 1;                 /* a new song or a seek is heard now, not after the old queue */
    g_pull = pull;
    stream_unlock(f);
}
void snd_stream_stop(void)
{
    uint32_t f = stream_lock();
    g_pull = 0; g_ended = 0; g_paused = 0;
    fifo_reset();
    g_flush = 1;
    stream_unlock(f);
}
static void (*g_end_fn)(void);
void snd_stream_on_end(void (*fn)(void)) { g_end_fn = fn; }
int  snd_stream_active(void) { return g_pull != 0 && !g_drained; }
void snd_stream_pause(int p) { g_paused = p ? 1 : 0; }
int  snd_stream_paused(void) { return g_paused; }
uint32_t snd_stream_frames_out(void)
{
    return (uint32_t)((uint64_t)g_consumed_out * (uint32_t)g_srate / SND_RATE);
}
uint32_t snd_fifo_ms(void) { return (g_fw - g_fr) * 1000u / SND_RATE; }

/* Make sure `need` source frames are waiting in g_sbuf. 0 if they are
   not: the stream has ended (g_ended), or -- v0.9.18.9, internet radio --
   pull() returned -1, "nothing yet, ask again". */
static int src_have(int need)
{
    while (g_sn - g_si < need) {
        if (!g_pull || g_ended) return 0;
        int rem = g_sn - g_si;
        if (rem > 0 && g_si > 0) memmove(g_sbuf, g_sbuf + g_si * g_sch, (size_t)rem * (size_t)g_sch * 2u);
        g_si = 0; g_sn = rem;
        int n = g_pull(g_sbuf + rem * g_sch, SBUF_FRAMES - rem, g_ctx);
        if (n < 0) return 0;                       /* not yet */
        if (n == 0) { g_ended = 1; return 0; }
        if (n > SBUF_FRAMES - rem) n = SBUF_FRAMES - rem;
        g_sn = rem + n;
    }
    return 1;
}
static void src_take(int16_t *lr)
{
    if (g_sch == 1) { lr[0] = lr[1] = g_sbuf[g_si]; }
    else { lr[0] = g_sbuf[g_si * 2]; lr[1] = g_sbuf[g_si * 2 + 1]; }
    g_si++;
}

/* DECODE: up to `max` output frames into the FIFO; how many it wrote.
   (g_s0, g_s1, g_frac) is always the NEXT output frame; after writing
   it, stepping on may need source frames that have not arrived (radio),
   so the step waits in g_adv until they have. */
static uint32_t stream_decode(uint32_t max)
{
    if (!g_pull || g_src_done) return 0;
    uint32_t room = FIFO_FRAMES - (g_fw - g_fr);
    if (max > room) max = room;
    if (!g_have1) {
        if (!src_have(2)) { if (g_ended) g_src_done = 1; return 0; }
        src_take(g_s0); src_take(g_s1); g_have1 = 1;
    }
    uint32_t w = g_fw, n = 0;
    while (n < max) {
        if (g_adv) {
            uint32_t nf = g_frac + g_step;
            int need = (int)(nf >> 16);
            if (need && !src_have(need)) break;   /* ended, or not yet */
            g_frac = nf & 0xFFFFu;
            for (int k = 0; k < need; k++) {
                g_s0[0] = g_s1[0]; g_s0[1] = g_s1[1];
                src_take(g_s1);
            }
            g_adv = 0;
        }
        int16_t *d = &g_fifo[(w % FIFO_FRAMES) * 2];
        int32_t f = (int32_t)(g_frac >> 1);          /* 15 bits */
        d[0] = (int16_t)(g_s0[0] + (((g_s1[0] - g_s0[0]) * f) >> 15));
        d[1] = (int16_t)(g_s0[1] + (((g_s1[1] - g_s0[1]) * f) >> 15));
        w++; n++;
        g_adv = 1;
    }
    BARRIER();                   /* the samples before the count */
    g_fw = w;
    if (g_ended) { BARRIER(); g_src_done = 1; }
    return n;
}

/* FEED: `n` output frames of the stream into acc (L,R interleaved) */
static void stream_mix(int32_t *acc, int n)
{
    if (g_paused || g_flush) return;
    uint32_t r = g_fr, have = g_fw - r;
    BARRIER();
    if (!have) return;
    if ((uint32_t)n > have) n = (int)have;
    for (int i = 0; i < n; i++, r++) {
        const int16_t *s = &g_fifo[(r % FIFO_FRAMES) * 2];
        acc[i * 2] += s[0]; acc[i * 2 + 1] += s[1];
    }
    BARRIER();
    g_fr = r;
    g_consumed_out += (uint32_t)n;
}

/* ── effects ─────────────────────────────────────────────────────────
   A voice is published by snd_effect (task context) by setting pcm
   last, consumed by the feed, and freed by snd_work once the feed has
   marked it done -- the feed may run in an interrupt, where nothing is
   freed. */
#define SND_VOICES 6
typedef struct { int16_t *volatile pcm; uint32_t frames, at; volatile int fresh, done; } voice_t;   /* 48 kHz stereo */
static voice_t g_v[SND_VOICES];

static void voices_reap(void)
{
    for (int v = 0; v < SND_VOICES; v++)
        if (g_v[v].pcm && g_v[v].done) {
            int16_t *p = g_v[v].pcm;
            uint32_t f = stream_lock();
            g_v[v].pcm = 0; g_v[v].done = 0;
            stream_unlock(f);
            kfree(p);
        }
}

int snd_effect(const int16_t *pcm, uint32_t frames, int rate, int channels)
{
    if (!pcm || !frames || rate <= 0) return 0;
    if (channels != 1) channels = 2;
    voices_reap();
    uint64_t outn = ((uint64_t)frames * SND_RATE + (uint32_t)rate - 1) / (uint32_t)rate;
    if (outn > SND_RATE * 30u) outn = SND_RATE * 30u;          /* 30 s at most */
    int16_t *o = (int16_t *)kmalloc((size_t)outn * 4u);
    if (!o) return 0;
    uint32_t step = (uint32_t)(((uint64_t)(uint32_t)rate << 16) / SND_RATE);
    /* 64 bits: with 32, the place in the source wrapped to 0 after 65536
       frames, so anything longer than 1.37 s at 48 kHz began again. The
       startup sound did, at full strength, and was cut off 0.4 s later. */
    uint64_t pos = 0;
    for (uint32_t i = 0; i < (uint32_t)outn; i++, pos += step) {
        uint32_t k = (uint32_t)(pos >> 16), f = ((uint32_t)pos & 0xFFFF) >> 1;
        uint32_t k1 = k + 1 < frames ? k + 1 : k;
        if (k >= frames) { k = k1 = frames - 1; f = 0; }
        for (int c = 0; c < 2; c++) {
            int cc = channels == 1 ? 0 : c;
            int32_t a = pcm[k * channels + cc], b = pcm[k1 * channels + cc];
            o[i * 2 + c] = (int16_t)(a + (((b - a) * (int32_t)f) >> 15));
        }
    }
    int16_t *old = 0;
    uint32_t fl = stream_lock();
    int slot = -1;
    for (int i = 0; i < SND_VOICES; i++) if (!g_v[i].pcm) { slot = i; break; }
    if (slot < 0) {                                            /* the oldest goes */
        uint32_t best = 0; slot = 0;
        for (int i = 0; i < SND_VOICES; i++) if (g_v[i].at >= best) { best = g_v[i].at; slot = i; }
        old = g_v[slot].pcm;
    }
    g_v[slot].frames = (uint32_t)outn; g_v[slot].at = 0; g_v[slot].fresh = 1; g_v[slot].done = 0;
    BARRIER();
    g_v[slot].pcm = o;
    stream_unlock(fl);
    if (old) kfree(old);
    return 1;
}

static void effects_mix(int32_t *acc, int n)
{
    for (int v = 0; v < SND_VOICES; v++) {
        voice_t *p = &g_v[v];
        if (!p->pcm || p->done) continue;
        int k = 0;
        while (k < n && p->at < p->frames) {
            acc[k * 2]     += p->pcm[p->at * 2];
            acc[k * 2 + 1] += p->pcm[p->at * 2 + 1];
            k++; p->at++;
        }
        if (p->at >= p->frames) p->done = 1;
    }
}

/* ── the feed ────────────────────────────────────────────────────── */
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
    for (int v = 0; v < SND_VOICES; v++) if (g_v[v].pcm && !g_v[v].done) return 1;
    return 0;
}

static volatile int g_feeding;   /* the feed is running (never nests) */
static uint32_t g_irq_feeds;

/* Keep the ring filled ahead of the card. From snd_irq() for an output
   that may be fed from an interrupt, else from snd_work(). */
static void feed(const snd_out_t *o, uint32_t ahead_ms)
{
    uint32_t rb = o->ring_bytes;
    uint32_t pos = o->pos() & ~3u;
    if (pos >= rb) pos = 0;
    ring_zero(o, g_last, pos);
    g_last = pos;

    uint32_t target = (SND_RATE * ahead_ms / 1000u) * 4u;
    if (target > rb / 2) target = rb / 2;
    uint32_t lead = 4u * 480u;                 /* 10 ms: where a new sound starts */
    uint32_t ahead = (g_w + rb - pos) % rb;
    int overtaken = ahead > rb / 2 + target / 2;
    int streaming = g_pull && !g_paused && !g_drained;
    int active = any_voice() || streaming;
    if (g_flush) {
        /* a new song, a seek or a stop: what was queued for the old one
           goes, and the new one starts 10 ms ahead of the card */
        if (!overtaken && ahead > lead) ring_zero(o, (pos + lead) % rb, g_w);
        g_w = (pos + lead) % rb;
        ahead = lead;
        overtaken = 0;
        g_flush = 0;
    }
    if (overtaken) {
        /* nothing fed for too long -- but a song whose first sound has
           not been decoded yet has not been interrupted (0.9.18.9
           counted a few of those at every start) */
        if (any_voice() || (streaming && g_consumed_out)) g_underruns++;
        g_w = (pos + lead) % rb;
        ahead = lead;
    }
    if (!active) {
        if (ahead < lead) { g_w = (pos + lead) % rb; }
        return;
    }
    /* a sound that has just started goes in 10 ms ahead of the card,
       over what is already queued, instead of after it */
    if (ahead > lead) {
        uint32_t gq = gain_q16(), from = (pos + lead) % rb, n = (ahead - lead) / 4u;
        for (int v = 0; v < SND_VOICES; v++) {
            voice_t *p = &g_v[v];
            if (!p->pcm || !p->fresh || p->done) continue;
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
            if (p->at >= p->frames) p->done = 1;
        }
    }
    for (int v = 0; v < SND_VOICES; v++) g_v[v].fresh = 0;
    if (ahead < target) {
        uint32_t want = (target - ahead) / 4u;
        /* the stream alone: only as far as there is decoded sound for.
           Silence written now would be played before the music that is
           about to be decoded -- a song would start 120 ms late, and a
           FIFO that ran dry would leave a hole later instead of now. */
        if (streaming && !any_voice() && !g_flush) {
            uint32_t have = g_fw - g_fr;
            BARRIER();
            /* all of it is in the ring, and the card has played it: the
               owner may start the next song (whose start drops what is
               queued, so this waits until nothing is) */
            if (!have && g_src_done && ahead <= lead) g_drained = 1;
            if (want > have) want = have;
        }
        if (want) { mix_into(o, want); g_fills++; }
    }
}

/* INTERRUPT CONTEXT: kernel/idt.c, every 10 ms, beside kpoll_tick() */
void snd_irq(void)
{
    if (g_feeding || !g_started || g_cur < 0) return;
    const snd_out_t *o = g_outs[g_cur];
    if (!o || !o->ring || !o->irq_feed) return;
    g_feeding = 1;
    g_irq_feeds++;
    feed(o, SND_IRQ_AHEAD_MS);
    g_feeding = 0;
}
uint32_t snd_irq_feeds(void) { return g_irq_feeds; }

/* ── v0.9.18.10: DECODING THROUGH A LONG COPY ─────────────────────────
   The decode half runs from kernel_poll(), and nothing calls that while
   `cp` or a file manager copy reads and writes a big file: the whole
   file is one vfs_read() and one vfs_write(), seconds of sectors with
   no poll between them. The 2 s of decoded sound ran out half way
   through an 8 MB copy on a USB stick, and the music stuttered.

   fs/blkdev.c calls this after every sector, once its kpoll_enter()
   section is closed. It decodes and nothing else: no disk, no network,
   no USB, so it cannot reenter what the copy is in the middle of. The
   player's source is in memory (a file is read whole before it plays;
   the radio's buffer is filled by its own kpoll client, which is not
   running now), and the player never reads a disk while a stream is
   open (close_file() stops the stream first). At most once a timer
   tick (10 ms), and 50 ms of sound at a time, so the copy itself is
   hardly slowed: decoding runs about 20 times faster than real time. */
static uint32_t g_busy_decodes, g_busy_tick;
void snd_busy_decode(void)
{
    if (!g_pull || g_decoding || g_ended) return;
    uint32_t t = get_ticks();
    if (t == g_busy_tick) return;
    g_busy_tick = t;
    if (snd_fifo_ms() >= SND_FIFO_MS - 100u) return;
    g_decoding = 1;
    if (stream_decode(SND_RATE / 20u)) g_busy_decodes++;
    g_decoding = 0;
}
uint32_t snd_busy_decodes(void) { return g_busy_decodes; }

extern void uaudio_poll(void) __attribute__((weak));
void snd_work(void)
{
    if (uaudio_poll) uaudio_poll();          /* USB headsets come and go */
    voices_reap();
    /* decode ahead: at most 200 ms of sound a run, so a song starting
       fills the FIFO in a tenth of a second without holding the desktop */
    if (g_pull && !g_decoding) { g_decoding = 1; stream_decode(SND_RATE / 5u); g_decoding = 0; }
    if (g_cur < 0) return;
    const snd_out_t *o = g_outs[g_cur];
    if (!o || !o->ring || !g_started) return;
    g_runs++;
    if (o->service && (g_runs % 50u) == 0) o->service();

    if (!o->irq_feed) {
        g_feeding = 1;
        feed(o, SND_AHEAD_MS);
        g_feeding = 0;
    } else if (g_irq_feeds == 0 && g_runs > 100) {
        /* no timer interrupt has fed it in a second (a machine whose tick
           does not reach snd_irq): feed from here, as before */
        uint32_t f = stream_lock();
        g_feeding = 1;
        feed(o, SND_AHEAD_MS);
        g_feeding = 0;
        stream_unlock(f);
    }
    /* the stream ran out and the card has had all of it: tell its
       owner, here and not from inside pull(), so it can start the next */
    if (g_pull && g_drained) {
        g_pull = 0; g_drained = 0;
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

/* ── outputs ─────────────────────────────────────────────────────────
   g_started is cleared before anything about the outputs changes, so
   the feed in the interrupt leaves them alone until it is set again. */
static int out_begin(int i)
{
    const snd_out_t *o = g_outs[i];
    g_started = 0;
    BARRIER();
    while (g_feeding) BARRIER();
    if (!o) return -1;
    memset(o->ring, 0, o->ring_bytes);
    if (o->start && o->start() < 0) return -1;
    g_last = o->pos() & ~3u;
    if (g_last >= o->ring_bytes) g_last = 0;
    g_w = (g_last + 4u * 480u) % o->ring_bytes;
    g_cur = i;
    BARRIER();
    g_started = 1;
    return 0;
}

int snd_register(const snd_out_t *o)
{
    if (!o || g_nout >= SND_MAX_OUT) return -1;
    for (int i = 0; i < g_nout; i++) if (g_outs[i] == o) return i;
    uint32_t f = stream_lock();
    int i = g_nout++;
    g_outs[i] = o;
    stream_unlock(f);
    klog(KLOG_INFO, "sound: output %d is %s%s", i, o->name,
         o->irq_feed ? " (fed from the timer)" : "");
    /* the first output, or a newly plugged one (a USB headset): play through it */
    if (g_cur < 0 || i > 0) {
        g_started = 0;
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
    uint32_t f = stream_lock();
    int started = g_started;
    g_started = 0;
    stream_unlock(f);
    if (was && o->stop) o->stop();
    f = stream_lock();
    for (int i = k; i + 1 < g_nout; i++) g_outs[i] = g_outs[i + 1];
    g_outs[--g_nout] = 0;
    if (!was && g_cur > k) g_cur--;
    if (was) g_cur = -1;
    else g_started = started;
    stream_unlock(f);
    if (was && g_nout) out_begin(0);
}

int  snd_output_count(void) { return g_nout; }
const char *snd_output_name(int i) { return (i >= 0 && i < g_nout) ? g_outs[i]->name : ""; }
int  snd_output_current(void) { return g_cur; }
int  snd_output_select(int i)
{
    if (i < 0 || i >= g_nout) return -1;
    if (i == g_cur) return 0;
    g_started = 0;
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

/* `cap`: the sound is no louder than at this volume, 0 for no limit */
static int play_notes_cap(const note_t *n, int count, int cap)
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
    int vol = g_vol;
    if (cap > 0 && vol > cap) {          /* the mixer's gain is volume squared (gain_q16) */
        int32_t q = (int32_t)((uint32_t)(cap * cap) * 32768u / (uint32_t)(vol * vol));
        for (uint32_t i = 0; i < frames; i++) b[i] = (int16_t)((b[i] * q) / 32768);
    }
    int ok = snd_effect(b, frames, SND_RATE, 1);
    kfree(b);
    return ok;
}

static int play_notes(const note_t *n, int count) { return play_notes_cap(n, count, 0); }

int snd_tone(uint32_t hz, uint32_t ms)
{
    if (ms > 5000) ms = 5000;
    note_t n = { (uint16_t)hz, 0, (uint16_t)ms, 160, 0 };
    /* a held tone, not a bell: render with a slow decay */
    return play_notes(&n, 1);
}

/* C5 523, E5 659, G5 784, C6 1047, E6 1319, G6 1568, A4 440, F4 349 */
/* The startup sound's notes overlap, so their levels add up: with the
   volumes of the other sounds it peaked at -4 dB, 4 to 5 dB above a
   notification. It is the one sound nobody has asked for at that moment,
   so it is the quietest of them. */
static const note_t s_startup[] = {
    { 523,   0, 900, 45, 40 }, { 659, 110, 900, 41, 40 },
    { 784, 220, 900, 41, 40 }, {1047, 330,1400, 49, 50 },
    { 523, 330,1400, 22, 20 },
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

static const note_t s_alarm[]   = { { 988, 0, 260, 170, 50 }, {1319, 150, 300, 170, 50 },
                                    { 988, 520, 260, 170, 50 }, {1319, 670, 300, 170, 50 } };

/* The volume is kept from the last time, so music played at 100% used to
   mean a startup sound at 100% the next morning. */
#define STARTUP_MAX_VOL 60

/* Several notifications (or errors) in the same instant are one sound: the
   same samples on top of each other are not more news, only louder. */
#define SAME_SOUND_TICKS 20u             /* 200 ms */
static int same_sound_again(int which)
{
    static uint32_t at[2];
    static uint8_t  was[2];
    if (which != SND_SYS_NOTIFY && which != SND_SYS_ERROR) return 0;
    int i = which == SND_SYS_ERROR;
    uint32_t t = get_ticks();
    if (was[i] && t - at[i] < SAME_SOUND_TICKS) return 1;
    was[i] = 1; at[i] = t;
    return 0;
}

int snd_system(int which)
{
    if (!snd_ready()) return 0;
    cfg_once();
    if (!g_sys && which != SND_SYS_TEST && which != SND_SYS_VOLUME
        && which != SND_SYS_LEVELUP && which != SND_SYS_GAMEOVER && which != SND_SYS_ALARM) return 1;  /* off, but handled */
    if (same_sound_again(which)) return 1;
#define PLAY(a) play_notes(a, (int)(sizeof a / sizeof a[0]))
    switch (which) {
    case SND_SYS_STARTUP:  return play_notes_cap(s_startup, (int)(sizeof s_startup / sizeof s_startup[0]), STARTUP_MAX_VOL);
    case SND_SYS_NOTIFY:   return PLAY(s_notify);
    case SND_SYS_ERROR:    return PLAY(s_error);
    case SND_SYS_LOGIN:    return PLAY(s_login);
    case SND_SYS_VOLUME:   return PLAY(s_volume);
    case SND_SYS_LEVELUP:  return PLAY(s_levelup);
    case SND_SYS_GAMEOVER: return PLAY(s_gameover);
    case SND_SYS_TEST:     return PLAY(s_test);
    case SND_SYS_ALARM:    return PLAY(s_alarm);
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

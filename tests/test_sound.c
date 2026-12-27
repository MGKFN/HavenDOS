/* tests/test_sound.c -- the mixer's two halves (kernel/sound.c), v0.9.18.9.

   A simulated card plays a one-second ring at 48 kHz; the test moves its
   read position by hand, 10 ms at a time, and calls snd_irq() at each
   step the way kernel/idt.c does. snd_work() -- the decode half, which
   needs kernel_poll() -- is called only when the test says the main
   path is free. The stream is a counting ramp, so every frame the card
   plays can be checked: nothing skipped, nothing repeated, no silence
   in the middle.

     - a stream plays gapless with snd_work() every 10 ms;
     - the main path away for 1.5 s (a USB read, an app opening): still
       no gap, no underrun -- this is the stutter Kyan heard;
     - the main path away for longer than the FIFO: a gap, and it is
       counted, never old sound played again;
     - a seek (snd_stream_start again) is heard within 20 ms;
     - the end of the stream is reported once, after the card has had it;
     - an output that may not be fed from the interrupt (a USB headset)
       is left alone by snd_irq() and fed by snd_work();
     - an effect over the stream is freed by snd_work(), not the feed. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define SOUND_HOST_TEST
#define KPOLL_ASM_H
static int g_irq_off;
static inline uint32_t kpoll_irq_save(void) { g_irq_off++; return 0; }
static inline void kpoll_irq_restore(uint32_t f) { (void)f; g_irq_off--; }

static int g_allocs;
void *kmalloc(size_t n) { g_allocs++; return malloc(n); }
void  kfree(void *p) { if (p) g_allocs--; free(p); }
static uint32_t g_ticks;
uint32_t get_ticks(void) { return g_ticks; }
void klog(int l, const char *f, ...) { (void)l; (void)f; }
int  klog_snprintf(char *b, int c, const char *f, ...) { (void)f; if (c) b[0] = 0; return 0; }

#include "../kernel/sound.c"

static int pass, fail;
#define CHECK(c, ...) do { if (c) pass++; else { fail++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ── the simulated card ──────────────────────────────────────────── */
#define RB (48000u * 4u)
static uint8_t  ring[RB];
static uint32_t cpos;
static uint32_t c_pos(void) { return cpos; }
static int c_start(void) { cpos = 0; return 0; }
static void c_stop(void) { }
static snd_out_t card = { "Speakers", ring, RB, c_pos, 0, c_stop, c_start, 1 };
static snd_out_t usb  = { "USB headset", ring, RB, c_pos, 0, c_stop, c_start, 0 };

/* what the card has played: the left channel of each frame */
static int16_t played[48000 * 90];
static uint32_t nplayed;

/* the card plays 10 ms, then the timer fires */
static void tick(int main_free)
{
    for (int i = 0; i < 480; i++) {
        int16_t *f = (int16_t *)(ring + cpos);
        if (nplayed < sizeof played / 2) played[nplayed++] = f[0];
        cpos = (cpos + 4) % RB;
    }
    g_ticks++;
    snd_irq();
    if (main_free) snd_work();
}

/* the source: a ramp 1, 2, 3 ... (wrapping below 30000), 48 kHz stereo */
static uint32_t src_at, src_len;
static int ramp_pull(int16_t *out, int frames, void *ctx)
{
    (void)ctx;
    int k = 0;
    while (k < frames && src_at < src_len) {
        int16_t v = (int16_t)(1 + src_at % 30000u);
        out[k * 2] = v; out[k * 2 + 1] = v;
        k++; src_at++;
    }
    return k;
}
/* a radio: sound arrives in bursts; between them pull() says "not yet" */
static uint32_t net_have;                 /* frames the network has delivered */
static int radio_pull(int16_t *out, int frames, void *ctx)
{
    (void)ctx;
    if (src_at >= net_have) return src_at >= src_len ? 0 : -1;
    int k = 0;
    while (k < frames && src_at < net_have) {
        int16_t v = (int16_t)(1 + src_at % 30000u);
        out[k * 2] = v; out[k * 2 + 1] = v;
        k++; src_at++;
    }
    return k;
}
static int ended_calls;
static void on_end(void) { ended_calls++; }

/* the longest run of silence between the first and the last sound */
static uint32_t longest_gap(uint32_t from, uint32_t to)
{
    uint32_t best = 0, run = 0;
    for (uint32_t i = from; i < to; i++) {
        if (played[i] == 0) { run++; if (run > best) best = run; }
        else run = 0;
    }
    return best;
}
/* frames that do not follow the one before (a skip or a repeat) */
static uint32_t breaks(uint32_t from, uint32_t to)
{
    uint32_t n = 0;
    for (uint32_t i = from + 1; i < to; i++) {
        if (!played[i] || !played[i - 1]) continue;
        int16_t want = (int16_t)(played[i - 1] == 30000 ? 1 : played[i - 1] + 1);
        if (played[i] != want) n++;
    }
    return n;
}
static uint32_t first_sound(uint32_t from)
{
    for (uint32_t i = from; i < nplayed; i++) if (played[i]) return i;
    return nplayed;
}

/* the loudest sample the card plays of one system sound, asked for `times`
   times in the same instant */
static int peak_n(int which, int times)
{
    int pk = 0;
    nplayed = 0;                             /* the capture from the start again */
    g_ticks += 100;
    while (times--) snd_system(which);
    for (int t = 0; t < 200; t++) tick(1);
    for (uint32_t i = 0; i < nplayed; i++) { int v = played[i] < 0 ? -played[i] : played[i]; if (v > pk) pk = v; }
    return pk;
}
static int peak_of(int which) { return peak_n(which, 1); }

int main(void)
{
    g_cfg_vol = 100;                         /* gain 1.0: samples come through exact */

    /* ── 1. gapless with the main path free ─────────────────────── */
    CHECK(snd_register(&card) == 0, "the card registers");
    CHECK(snd_ready(), "the card is ready");
    src_at = 0; src_len = 48000 * 6;         /* 6 s */
    snd_stream_start(ramp_pull, 0, 48000, 2);
    snd_stream_on_end(on_end);
    for (int t = 0; t < 200; t++) tick(1);
    uint32_t s0 = first_sound(0);
    CHECK(s0 < 48000 / 20, "the stream is heard within 50 ms (%u frames)", s0);
    CHECK(longest_gap(s0, nplayed) == 0, "no silence in the middle (%u)", longest_gap(s0, nplayed));
    CHECK(breaks(s0, nplayed) == 0, "no frame skipped or repeated (%u)", breaks(s0, nplayed));
    CHECK(snd_irq_feeds() >= 199, "the timer fed the card (%u)", snd_irq_feeds());
    CHECK(snd_underruns() == 0, "no underrun (%u)", snd_underruns());

    /* ── 2. the main path away for 1.5 s: nothing heard ──────────── */
    uint32_t mark = nplayed;
    for (int t = 0; t < 150; t++) tick(0);          /* no snd_work() at all */
    for (int t = 0; t < 50; t++) tick(1);
    CHECK(longest_gap(mark, nplayed) == 0, "1.5 s busy: no gap (%u frames silent)", longest_gap(mark, nplayed));
    CHECK(breaks(mark, nplayed) == 0, "1.5 s busy: no skip (%u)", breaks(mark, nplayed));
    CHECK(snd_underruns() == 0, "1.5 s busy: no underrun (%u)", snd_underruns());

    /* ── 3. the end: reported once, after the card had all of it ─── */
    for (int t = 0; t < 400 && !ended_calls; t++) tick(1);
    CHECK(ended_calls == 1, "the end is reported once (%d)", ended_calls);
    uint32_t heard = 0;
    for (uint32_t i = 0; i < nplayed; i++) if (played[i]) heard++;
    CHECK(heard >= 48000u * 6u - 480u, "all 6 s of the stream reached the card (%u)", heard);
    for (int t = 0; t < 20; t++) tick(1);
    CHECK(ended_calls == 1, "...and only once (%d)", ended_calls);
    CHECK(!snd_stream_active(), "no stream is active after its end");

    /* ── 4. away for longer than the FIFO: a counted gap, no old sound ── */
    src_at = 0; src_len = 48000 * 10; ended_calls = 0;
    snd_stream_start(ramp_pull, 0, 48000, 2);
    for (int t = 0; t < 30; t++) tick(1);
    mark = nplayed;
    for (int t = 0; t < 300; t++) tick(0);          /* 3 s: past the 2 s FIFO */
    for (int t = 0; t < 60; t++) tick(1);
    CHECK(longest_gap(mark, nplayed) > 0, "3 s busy: a gap (expected)");
    CHECK(breaks(mark, nplayed) <= 1, "3 s busy: the music picks up where it stopped (%u breaks)", breaks(mark, nplayed));
    snd_stream_stop();
    for (int t = 0; t < 30; t++) tick(1);

    /* ── 5. a seek is heard at once, not after what was queued ───── */
    src_at = 0; src_len = 48000 * 5;
    snd_stream_start(ramp_pull, 0, 48000, 2);
    for (int t = 0; t < 50; t++) tick(1);
    src_at = 20000;                                  /* the player seeks */
    snd_stream_start(ramp_pull, 0, 48000, 2);
    mark = nplayed;
    for (int t = 0; t < 10; t++) tick(1);
    uint32_t seen = 0xFFFFFFFFu;
    for (uint32_t i = mark; i < nplayed; i++) if (played[i] == 20001) { seen = i - mark; break; }
    CHECK(seen < 48000 / 50 * 2, "a seek is heard within 40 ms (%u frames)", seen);
    CHECK(seen == 0xFFFFFFFFu || breaks(mark + seen, nplayed) == 0, "and plays on from there (%u)", breaks(mark + seen, nplayed));
    snd_stream_stop();
    for (int t = 0; t < 30; t++) tick(1);

    /* ── 6. pause holds the music, play goes on from the same place ── */
    src_at = 0; src_len = 48000 * 5;
    snd_stream_start(ramp_pull, 0, 48000, 2);
    for (int t = 0; t < 50; t++) tick(1);
    snd_stream_pause(1);
    for (int t = 0; t < 30; t++) tick(1);
    mark = nplayed;
    for (int t = 0; t < 30; t++) tick(1);
    CHECK(first_sound(mark) == nplayed, "paused: silence");
    snd_stream_pause(0);
    for (int t = 0; t < 50; t++) tick(1);
    CHECK(breaks(mark, nplayed) == 0, "resumed where it paused (%u)", breaks(mark, nplayed));
    snd_stream_stop();
    for (int t = 0; t < 30; t++) tick(1);

    /* ── 7. an effect: mixed, then freed by snd_work, never in the feed ── */
    int base = g_allocs;
    int16_t blip[480]; for (int i = 0; i < 480; i++) blip[i] = 1000;
    CHECK(snd_effect(blip, 480, 48000, 1), "an effect is queued");
    CHECK(g_allocs == base + 1, "it holds one buffer");
    mark = nplayed;
    for (int t = 0; t < 5; t++) tick(0);
    CHECK(first_sound(mark) < nplayed, "the effect is heard from the timer alone");
    CHECK(g_allocs == base + 1, "the feed did not free it");
    tick(1);
    CHECK(g_allocs == base, "snd_work freed it");

    /* ── 8. an output the interrupt may not feed ─────────────────── */
    snd_unregister(&card);
    CHECK(snd_register(&usb) == 0, "the headset registers");
    uint32_t feeds = snd_irq_feeds();
    src_at = 0; src_len = 48000 * 2;
    snd_stream_start(ramp_pull, 0, 48000, 2);
    mark = nplayed;
    for (int t = 0; t < 60; t++) tick(1);
    CHECK(snd_irq_feeds() == feeds, "snd_irq leaves the headset alone");
    uint32_t s1 = first_sound(mark);
    CHECK(s1 < nplayed && breaks(s1, nplayed) == 0, "snd_work feeds the headset");
    snd_stream_stop();

    /* ── 9. a 44.1 kHz source: the position counts source frames ─── */
    snd_unregister(&usb);
    snd_register(&card);
    src_at = 0; src_len = 44100 * 4;
    snd_stream_start(ramp_pull, 0, 44100, 2);
    for (int t = 0; t < 100; t++) tick(1);           /* 1 s */
    uint32_t fo = snd_stream_frames_out();
    CHECK(fo > 44100u * 9u / 10u && fo < 44100u + 44100u / 4u, "1 s at 44.1 kHz is ~44100 source frames fed (%u)", fo);
    snd_stream_stop();
    for (int t = 0; t < 30; t++) tick(1);

    /* ── 10. a radio: bursts, "not yet" between them, never an end ── */
    src_at = 0; src_len = 48000 * 8; net_have = 48000;   /* 1 s buffered first */
    ended_calls = 0;
    snd_stream_start(radio_pull, 0, 48000, 2);
    mark = nplayed;
    for (int t = 0; t < 500; t++) {
        if (t % 37 == 0 && net_have < src_len) net_have += 48000 * 37 / 100 + 333;  /* a little faster than real time, in lumps */
        if (net_have > src_len) net_have = src_len;
        tick(1);
    }
    s1 = first_sound(mark);
    CHECK(s1 < nplayed && longest_gap(s1, nplayed) == 0, "radio: no gap (%u)", longest_gap(s1, nplayed));
    CHECK(breaks(s1, nplayed) == 0, "radio: no skip across \"not yet\" (%u)", breaks(s1, nplayed));
    CHECK(ended_calls == 0, "radio: \"not yet\" is not the end");
    net_have = src_len;                               /* the rest, then the server closes */
    for (int t = 0; t < 400 && !ended_calls; t++) tick(1);
    CHECK(ended_calls == 1, "radio: the end once the server closed (%d)", ended_calls);
    snd_stream_stop();
    for (int t = 0; t < 30; t++) tick(1);

    /* ── 11. v0.9.18.10: a 6 s copy -- no snd_work(), but sectors ──
       fs/blkdev.c calls snd_busy_decode() after each sector. 0.9.18.9
       ran out of decoded sound 2 s into an 8 MB copy on a USB stick. */
    src_at = 0; src_len = 48000 * 12; ended_calls = 0;
    snd_stream_start(ramp_pull, 0, 48000, 2);
    for (int t = 0; t < 30; t++) tick(1);
    uint32_t u0 = snd_underruns(), d0 = snd_busy_decodes();
    mark = nplayed;
    for (int t = 0; t < 600; t++) {
        for (int k = 0; k < 40; k++) snd_busy_decode();   /* 40 sectors a tick */
        tick(0);
    }
    for (int t = 0; t < 30; t++) tick(1);
    CHECK(longest_gap(mark, nplayed) == 0, "6 s copy: no gap (%u frames silent)", longest_gap(mark, nplayed));
    CHECK(breaks(mark, nplayed) == 0, "6 s copy: no skip (%u)", breaks(mark, nplayed));
    CHECK(snd_underruns() == u0, "6 s copy: no underrun (%u)", snd_underruns() - u0);
    CHECK(snd_busy_decodes() - d0 <= 600, "at most one decode a tick, however many sectors (%u)", snd_busy_decodes() - d0);
    snd_stream_stop();
    for (int t = 0; t < 30; t++) tick(1);

    /* ── 12. a station slow to send its first sound is not an underrun ── */
    u0 = snd_underruns();
    src_at = 0; src_len = 48000 * 4; net_have = 0;
    snd_stream_start(radio_pull, 0, 48000, 2);
    for (int t = 0; t < 40; t++) tick(1);           /* 400 ms of nothing yet */
    net_have = src_len;
    for (int t = 0; t < 50; t++) tick(1);
    CHECK(snd_underruns() == u0, "a late first sound: no underrun counted (%u)", snd_underruns() - u0);
    snd_stream_stop();
    for (int t = 0; t < 30; t++) tick(1);

    /* ── 13. the startup sound is gentle, whatever volume was left ──
       Kyan: "why is sound so loud when start up". */
    int lvl[SND_SYS_COUNT];
    g_cfg_vol = 60;
    for (int w = 0; w < SND_SYS_COUNT; w++) lvl[w] = peak_of(w);
    for (int w = 1; w < SND_SYS_COUNT; w++)
        CHECK(lvl[SND_SYS_STARTUP] < lvl[w], "startup (%d) is quieter than sound %d (%d)", lvl[SND_SYS_STARTUP], w, lvl[w]);
    CHECK(lvl[SND_SYS_STARTUP] > 1000, "and still heard at 60%% (%d)", lvl[SND_SYS_STARTUP]);
    int t0 = 0, t1 = 0;
    peak_of(SND_SYS_STARTUP);                /* 1.73 s: longer than 65536 frames */
    for (uint32_t i = 0; i < 48000; i++) if (played[i] > t0) t0 = played[i];
    for (uint32_t i = 48000 * 14 / 10; i < nplayed; i++) if (played[i] > t1) t1 = played[i];
    CHECK(t1 < t0 / 10, "the startup sound fades out, it does not begin again (%d, %d)", t0, t1);
    CHECK(peak_n(SND_SYS_NOTIFY, 4) == lvl[SND_SYS_NOTIFY], "four notifications at once are as loud as one");
    CHECK(peak_n(SND_SYS_NOTIFY, 1) == lvl[SND_SYS_NOTIFY], "... and the next one is heard again");
    g_cfg_vol = 100;
    int full = peak_of(SND_SYS_STARTUP);
    CHECK(full <= lvl[SND_SYS_STARTUP] + 8 && full >= lvl[SND_SYS_STARTUP] * 9 / 10, "volume 100%%: startup as at 60%% (%d, %d)", full, lvl[SND_SYS_STARTUP]);
    CHECK(peak_of(SND_SYS_ALARM) > lvl[SND_SYS_ALARM] * 2, "volume 100%%: the alarm is not held back");
    g_cfg_vol = 30;
    CHECK(peak_of(SND_SYS_STARTUP) < lvl[SND_SYS_STARTUP] / 3, "volume 30%%: startup follows the volume down");
    g_cfg_mute = 1;
    CHECK(peak_of(SND_SYS_STARTUP) == 0, "muted: no startup sound");
    g_cfg_mute = 0;
    CHECK(g_irq_off == 0, "every lock was let go (%d)", g_irq_off);

    printf("%d/%d passed\n", pass, pass + fail);
    return fail ? 1 : 0;
}

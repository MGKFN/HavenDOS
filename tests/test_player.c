/* tests/test_player.c -- the music player's decoders (shell/player.c),
   v0.9.17.

   Opens files from memory, as the player does once it has read one, and
   pulls PCM out of them the way the mixer does:

     - an MP3 with an ID3v2.3 tag (tests/mp3_fixture.inc, 1 s of 1 kHz):
       the tag's title, artist and album; the length; the decoded tone's
       pitch; and a seek;
     - WAV files built here: 8-bit unsigned, 16-bit, 24-bit, 32-bit
       float, WAVE_FORMAT_EXTENSIBLE -- and the broken ones refused.

   The pitch is counted from zero crossings, so a decoder that produced
   noise, silence or the wrong rate would fail. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>

#define PLAYER_HOST_TEST

void *kmalloc(size_t n) { return malloc(n); }
void  kfree(void *p) { free(p); }

/* the mixer, as far as the player can see it */
#include "../include/sound.h"
static snd_pull_fn s_pull; static void *s_ctx; static int s_rate, s_ch;
static uint32_t s_frames;
void snd_stream_start(snd_pull_fn p, void *ctx, int rate, int ch) { s_pull = p; s_ctx = ctx; s_rate = rate; s_ch = ch; s_frames = 0; }
void snd_stream_stop(void) { s_pull = 0; }
void snd_stream_pause(int p) { (void)p; }
int  snd_stream_paused(void) { return 0; }
uint32_t snd_stream_frames_out(void) { return s_frames; }
void snd_stream_on_end(void (*fn)(void)) { (void)fn; }
uint32_t snd_ahead_ms(void) { return 0; }
void snd_work(void) { }

#include "../kernel/mp3.c"
#include "../shell/player.c"
#include "mp3_fixture.inc"

static int total, fails;
static void ck(const char *what, int cond, const char *detail)
{
    total++;
    if (cond) printf("  ok    %s\n", what);
    else { fails++; printf("  FAIL  %s\n          %s\n", what, detail ? detail : ""); }
}
static void head(const char *t) { printf("\n%s\n", t); }

static int16_t pcm[44100 * 4 * 2];

/* pull everything; returns frames */
static int drain(int max)
{
    int got = 0;
    while (s_pull && got < max) {
        int n = s_pull(pcm + got * s_ch, 1024 > max - got ? max - got : 1024, s_ctx);
        if (n <= 0) break;
        got += n; s_frames += (uint32_t)n;
    }
    return got;
}

/* the pitch of channel 0 over frames [a, b), by rising zero crossings */
static double pitch(int a, int b)
{
    int c = 0;
    for (int i = a + 1; i < b; i++)
        if (pcm[(i - 1) * s_ch] < 0 && pcm[i * s_ch] >= 0) c++;
    return (double)c * s_rate / (b - a);
}

static int peak(int a, int b)
{
    int m = 0;
    for (int i = a; i < b; i++) { int v = abs(pcm[i * s_ch]); if (v > m) m = v; }
    return m;
}

static uint8_t *wav(int code, int ch, int rate, int bits, int frames, int ext, uint32_t *len)
{
    int bpf = ch * bits / 8, fmtlen = ext ? 40 : 16;
    uint32_t n = 12 + 8 + (uint32_t)fmtlen + 8 + (uint32_t)(frames * bpf);
    uint8_t *b = calloc(1, n);
    memcpy(b, "RIFF", 4); *(uint32_t *)(b + 4) = n - 8; memcpy(b + 8, "WAVE", 4);
    uint8_t *f = b + 12;
    memcpy(f, "fmt ", 4); *(uint32_t *)(f + 4) = (uint32_t)fmtlen;
    *(uint16_t *)(f + 8) = (uint16_t)(ext ? 0xFFFE : code);
    *(uint16_t *)(f + 10) = (uint16_t)ch; *(uint32_t *)(f + 12) = (uint32_t)rate;
    *(uint32_t *)(f + 16) = (uint32_t)(rate * bpf); *(uint16_t *)(f + 20) = (uint16_t)bpf;
    *(uint16_t *)(f + 22) = (uint16_t)bits;
    if (ext) { *(uint16_t *)(f + 24) = 22; *(uint16_t *)(f + 26) = (uint16_t)bits; *(uint16_t *)(f + 32) = (uint16_t)code; }
    uint8_t *d = f + 8 + fmtlen;
    memcpy(d, "data", 4); *(uint32_t *)(d + 4) = (uint32_t)(frames * bpf);
    uint8_t *s = d + 8;
    for (int i = 0; i < frames; i++) {
        double v = 0.5 * sin(2 * M_PI * 440.0 * i / rate);
        for (int c = 0; c < ch; c++) {
            if (code == 3) { float fv = (float)v; memcpy(s, &fv, 4); s += 4; }
            else if (bits == 8)  { *s++ = (uint8_t)(128 + (int)(v * 127)); }
            else if (bits == 16) { int16_t x = (int16_t)(v * 32767); memcpy(s, &x, 2); s += 2; }
            else if (bits == 24) { int32_t x = (int32_t)(v * 8388607); s[0] = (uint8_t)x; s[1] = (uint8_t)(x >> 8); s[2] = (uint8_t)(x >> 16); s += 3; }
            else if (bits == 32) { int32_t x = (int32_t)(v * 2147483647.0); memcpy(s, &x, 4); s += 4; }
        }
    }
    *len = n;
    return b;
}

static void wav_case(const char *what, int code, int ch, int rate, int bits, int ext)
{
    uint32_t len; char d[160];
    uint8_t *b = wav(code, ch, rate, bits, rate / 2, ext, &len);
    int r = player_open_mem(b, len, "T.WAV");
    int n = r == 0 ? drain(rate) : 0;
    double p = n > 100 ? pitch(0, n) : 0;
    int pk = n ? peak(0, n) : 0;
    snprintf(d, sizeof d, "open %d, %d frames (want %d), %.1f Hz, peak %d, %d ch at %d", r, n, rate / 2, p, pk, s_ch, s_rate);
    ck(what, r == 0 && n == rate / 2 && fabs(p - 440) < 6 && pk > 14000 && pk < 18000 &&
             s_rate == rate && s_ch == ch, d);
}

int main(void)
{
    char d[200];
    printf("music player decoders\n");
    printf("=====================\n");

    head("an MP3 with an ID3v2.3 tag");
    {
        uint8_t *b = malloc(mp3_fixture_len);
        memcpy(b, mp3_fixture, mp3_fixture_len);
        int r = player_open_mem(b, mp3_fixture_len, "FIXTURE.MP3");
        ck("it opens", r == 0, player_error());
        snprintf(d, sizeof d, "'%s' / '%s' / '%s'", player_title(), player_artist(), player_album());
        ck("the title, artist and album come from the tag",
           !strcmp(player_title(), "Fixture Song") && !strcmp(player_artist(), "Tester") &&
           !strcmp(player_album(), "Suite"), d);
        snprintf(d, sizeof d, "%u ms", player_len_ms());
        ck("its length is about a second", player_len_ms() >= 990 && player_len_ms() <= 1100, d);
        ck("mono, 44.1 kHz", s_ch == 1 && s_rate == 44100, "");
        int n = drain(44100 * 2);
        snprintf(d, sizeof d, "%d frames", n);
        /* plus the encoder's delay and padding, and the Info frame (a
           silent frame to a plain decoder): a few frames of 1152 */
        ck("about 44100 frames decode", n >= 44100 && n <= 44100 + 4 * 1152, d);
        double p = pitch(4000, 40000);
        snprintf(d, sizeof d, "%.1f Hz, peak %d", p, peak(4000, 40000));
        ck("and they are a 1 kHz tone", fabs(p - 1000) < 10 && peak(4000, 40000) > 3000, d);   /* ffmpeg's sine is 1/8 scale */

        player_seek_ms(500);
        s_frames = 0;
        int m = drain(44100);
        snprintf(d, sizeof d, "%d frames after the seek", m);
        ck("a seek to 0:00.5 leaves about half a second", m > 20000 && m < 25000, d);
        p = pitch(1500, m - 1500);
        snprintf(d, sizeof d, "%.1f Hz", p);
        ck("... still the tone, decoded cleanly after the seek", fabs(p - 1000) < 10, d);
    }

    head("WAV files");
    wav_case("16-bit stereo 44.1 kHz", 1, 2, 44100, 16, 0);
    wav_case("8-bit unsigned mono 22 kHz", 1, 1, 22050, 8, 0);
    wav_case("24-bit stereo 48 kHz", 1, 2, 48000, 24, 0);
    wav_case("32-bit integer mono 48 kHz", 1, 1, 48000, 32, 0);
    wav_case("32-bit float stereo 44.1 kHz", 3, 2, 44100, 32, 0);
    wav_case("WAVE_FORMAT_EXTENSIBLE 16-bit stereo", 1, 2, 48000, 16, 1);

    head("what is refused");
    { uint32_t len; uint8_t *b = wav(1, 2, 44100, 16, 100, 0, &len);
      memcpy(b + 8, "AVI ", 4);
      ck("a RIFF that is not WAVE", player_open_mem(b, len, "X.WAV") < 0, ""); }
    { uint32_t len; uint8_t *b = wav(2, 2, 44100, 16, 100, 0, &len);    /* ADPCM */
      ck("a compressed WAV (ADPCM)", player_open_mem(b, len, "X.WAV") < 0, ""); }
    { uint8_t *b = calloc(1, 4096); for (int i = 0; i < 4096; i++) b[i] = (uint8_t)(i * 7 + 3);
      ck("noise named .MP3", player_open_mem(b, 4096, "X.MP3") < 0, player_error()); }
    { uint32_t len; uint8_t *b = wav(1, 2, 44100, 16, 100, 0, &len);
      ck("a WAV cut off inside its header", player_open_mem(b, 30, "X.WAV") < 0, ""); }

    head("names");
    ck("SONG.MP3, song.mp3 and a.wav play", player_can_play("SONG.MP3") && player_can_play("song.mp3") &&
                                            player_can_play("a.wav"), "");
    ck("notes.txt and mp3 (no dot) do not", !player_can_play("notes.txt") && !player_can_play("mp3"), "");

    printf("\n%d/%d passed\n", total - fails, total);
    return fails ? 1 : 0;
}

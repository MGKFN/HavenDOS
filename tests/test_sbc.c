/* tests/test_sbc.c -- v0.9.20.4: usb/sbc.c, checked against ffmpeg.
 *
 * Encodes three test sounds (a 1 kHz tone in both ears, different tones
 * left and right, and a sweep with noise), writes the frames to a file,
 * has ffmpeg's SBC decoder (an independent implementation) turn them
 * back into samples, and measures how close they came: the
 * signal-to-noise ratio after lining the two up. SBC at bitpool 53 is
 * well above 30 dB on these; a wrong filter, allocation or bit order
 * gives noise, silence or a refused file. Without ffmpeg the decode
 * checks are skipped (and say so); the frame checks still run. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "../include/sbc.h"
#include "../usb/sbc.c"

static int pass, fail;
#define CHECK(c, ...) do { if (c) pass++; else { fail++; printf("  FAIL %s:%d  ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

#define N (48000 * 2)                       /* two seconds */
static int16_t in[N * 2], back[N * 2 + 4096];

static void make(int kind)
{
    unsigned r = 1;
    for (int i = 0; i < N; i++) {
        double t = i / 48000.0, l, rr;
        if (kind == 0) l = rr = 0.5 * sin(2 * M_PI * 1000 * t);
        else if (kind == 1) { l = 0.5 * sin(2 * M_PI * 440 * t); rr = 0.4 * sin(2 * M_PI * 3000 * t); }
        else {
            double f = 100 + 7000 * t / 2.0;
            r = r * 1103515245u + 12345u;
            double n = ((int)(r >> 16 & 0x7FFF) - 16384) / 16384.0;
            l = 0.4 * sin(2 * M_PI * f * t) + 0.05 * n;
            rr = 0.4 * sin(2 * M_PI * f * 1.5 * t) + 0.05 * n;
        }
        in[i * 2] = (int16_t)(l * 32767); in[i * 2 + 1] = (int16_t)(rr * 32767);
    }
}

/* the best SNR over a range of delays (the filter banks add one) */
static double snr(int nback, int *lag_out)
{
    double best = -100; int bl = 0;
    for (int lag = 0; lag < 400; lag++) {
        double sig = 0, err = 0;
        for (int i = 4000; i < N - 4000 && i + lag < nback; i++)
            for (int c = 0; c < 2; c++) {
                double a = in[i * 2 + c], b = back[(i + lag) * 2 + c];
                sig += a * a; err += (a - b) * (a - b);
            }
        double s = err > 0 ? 10 * log10(sig / err) : 200;
        if (s > best) { best = s; bl = lag; }
    }
    *lag_out = bl;
    return best;
}

static int have_ffmpeg;
static double run(int kind, int mode, int bitpool, const char *what)
{
    make(kind);
    sbc_enc_t e; sbc_enc_init(&e, SBC_48K, mode, bitpool);
    FILE *f = fopen("/tmp/hd_sbc.sbc", "wb");
    uint8_t fr[512];
    int bad_len = 0, frames = 0;
    for (int i = 0; i + 128 <= N; i += 128) {
        int n = sbc_encode(&e, in + i * 2, fr);
        if (n != sbc_frame_bytes(&e)) bad_len++;
        if (fr[0] != 0x9C) bad_len++;
        fwrite(fr, 1, n, f); frames++;
    }
    fclose(f);
    CHECK(!bad_len, "%s: every frame has the sync word and the length it should (%d wrong)", what, bad_len);
    if (!have_ffmpeg) return 0;
    remove("/tmp/hd_sbc.raw");
    if (system("ffmpeg -v error -y -f sbc -i /tmp/hd_sbc.sbc -f s16le -ac 2 /tmp/hd_sbc.raw") != 0) {
        CHECK(0, "%s: ffmpeg decodes the file", what);
        return 0;
    }
    f = fopen("/tmp/hd_sbc.raw", "rb");
    int nb = f ? (int)fread(back, 4, N + 1024, f) : 0;
    if (f) fclose(f);
    CHECK(nb >= frames * 128 - 128, "%s: ffmpeg decoded all %d frames (%d samples)", what, frames, nb);
    int lag; double s = snr(nb, &lag);
    printf("    %s: %.1f dB (delay %d samples)\n", what, s, lag);
    return s;
}

int main(void)
{
    printf("test_sbc: the SBC encoder, decoded by ffmpeg\n");
    have_ffmpeg = system("ffmpeg -v error -hide_banner -decoders 2>/dev/null | grep -q ' sbc '") == 0;
    if (!have_ffmpeg) printf("    (no ffmpeg with an SBC decoder here: decode checks skipped)\n");

    double a = run(0, SBC_STEREO, 53, "1 kHz, stereo, bitpool 53");
    double b = run(1, SBC_JOINT, 53, "440 Hz left / 3 kHz right, joint stereo");
    double c = run(2, SBC_JOINT, 53, "a sweep with noise, joint stereo");
    double d = run(2, SBC_JOINT, 35, "the same at bitpool 35");
    if (have_ffmpeg) {
        CHECK(a > 30, "a tone comes back clean (%.1f dB)", a);
        CHECK(b > 30, "different left and right stay apart (%.1f dB)", b);
        CHECK(c > 20, "a sweep with noise (%.1f dB)", c);
        CHECK(d > 15 && d < c + 0.5, "a lower bitpool still plays, a little worse (%.1f dB)", d);
    }
    { sbc_enc_t e; sbc_enc_init(&e, SBC_48K, SBC_JOINT, 53); CHECK(sbc_frame_bytes(&e) == 119, "joint stereo, bitpool 53: 119-byte frames (%d)", sbc_frame_bytes(&e)); }
    printf("%d/%d passed\n", pass, pass + fail);
    return fail ? 1 : 0;
}

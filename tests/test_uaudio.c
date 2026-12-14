/* tests/test_uaudio.c -- choosing a USB headset's output setting
   (usb/uaudio.c, uaudio_pick), v0.9.17.

   A USB Audio Class 1 device describes each format it can take as an
   alternate setting of its streaming interface. The driver must find
   the one that is PCM, 2 channels, 16-bit, offers 48 kHz, and streams
   OUT -- and must not be led off the end of a descriptor by a length
   that came off the wire. */
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#define UAUDIO_HOST_TEST
#include "../usb/uaudio.c"

static int total, fails;
static void ck(const char *what, int cond, const char *detail)
{
    total++;
    if (cond) printf("  ok    %s\n", what);
    else { fails++; printf("  FAIL  %s\n          %s\n", what, detail ? detail : ""); }
}

static uint8_t B[512];
static uint32_t n;
static void put(const uint8_t *d, int len) { memcpy(B + n, d, (size_t)len); n += (uint32_t)len; }
#define PUT(...) do { static const uint8_t d_[] = { __VA_ARGS__ }; put(d_, sizeof d_); } while (0)

static void config(void) { n = 0; PUT(9, 2, 0, 0, 2, 1, 0, 0x80, 50); }
static void ac(void)     { PUT(9, 4, 0, 0, 0, 1, 1, 0, 0);  PUT(9, 0x24, 1, 0, 1, 9, 0, 1, 1); }
static void as_if(int ifn, int alt, int neps) { uint8_t d[9] = { 9, 4, (uint8_t)ifn, (uint8_t)alt, (uint8_t)neps, 1, 2, 0, 0 }; put(d, 9); }
static void as_gen(int tag) { uint8_t d[7] = { 7, 0x24, 1, 1, 1, (uint8_t)tag, 0 }; put(d, 7); }
static void fmt(int nch, int sub, int bits, int nf, const uint32_t *f)
{
    uint8_t d[32]; int l = 8 + 3 * nf;
    d[0] = (uint8_t)l; d[1] = 0x24; d[2] = 2; d[3] = 1;
    d[4] = (uint8_t)nch; d[5] = (uint8_t)sub; d[6] = (uint8_t)bits; d[7] = (uint8_t)nf;
    for (int k = 0; k < nf; k++) { d[8 + 3 * k] = (uint8_t)f[k]; d[9 + 3 * k] = (uint8_t)(f[k] >> 8); d[10 + 3 * k] = (uint8_t)(f[k] >> 16); }
    put(d, l);
}
static void fmt_range(uint32_t lo, uint32_t hi)
{
    uint8_t d[14] = { 14, 0x24, 2, 1, 2, 2, 16, 0,
                      (uint8_t)lo, (uint8_t)(lo >> 8), (uint8_t)(lo >> 16),
                      (uint8_t)hi, (uint8_t)(hi >> 8), (uint8_t)(hi >> 16) };
    put(d, 14);
}
static void ep(int addr, int mps) { uint8_t d[9] = { 9, 5, (uint8_t)addr, 0x09, (uint8_t)mps, (uint8_t)(mps >> 8), 1, 0, 0 }; put(d, 9); PUT(7, 0x25, 1, 1, 0, 0, 0); }
static void hid(int ifn) { uint8_t d[9] = { 9, 4, (uint8_t)ifn, 0, 1, 3, 0, 0, 0 }; put(d, 9); PUT(9, 0x21, 0x11, 1, 0, 1, 0x22, 40, 0); PUT(7, 5, 0x83, 3, 8, 0, 10); }

int main(void)
{
    ua_pick_t p;
    static const uint32_t f48[] = { 48000 }, f441[] = { 44100 }, fboth[] = { 44100, 48000 };
    char d[120];

    printf("USB headset: which setting plays\n");
    printf("================================\n\n");

    /* QEMU's usb-audio: AC, AS alt 0 (no bandwidth), AS alt 1 stereo 48k */
    config(); ac(); as_if(1, 0, 0); as_if(1, 1, 1); as_gen(1); fmt(2, 2, 16, 1, f48); ep(0x01, 200);
    memset(&p, 0, sizeof p);
    int r = uaudio_pick(B, n, &p);
    snprintf(d, sizeof d, "r=%d if=%d alt=%d ep=%x mps=%d", r, p.ifnum, p.alt, p.ep, p.mps);
    ck("QEMU's usb-audio: interface 1 alt 1, endpoint 01", r == 1 && p.ifnum == 1 && p.alt == 1 &&
                                                         p.ep == 0x01 && p.mps == 200, d);

    /* a headset with mono, 24-bit and then the right one */
    config(); ac();
    as_if(1, 0, 0);
    as_if(1, 1, 1); as_gen(1); fmt(1, 2, 16, 1, f48); ep(0x01, 96);
    as_if(1, 2, 1); as_gen(1); fmt(2, 3, 24, 1, f48); ep(0x01, 288);
    as_if(1, 3, 1); as_gen(1); fmt(2, 2, 16, 2, fboth); ep(0x01, 192);
    hid(3);
    memset(&p, 0, sizeof p);
    r = uaudio_pick(B, n, &p);
    snprintf(d, sizeof d, "r=%d alt=%d", r, p.alt);
    ck("mono and 24-bit settings are passed over for 16-bit stereo (alt 3)", r == 1 && p.alt == 3, d);

    config(); ac(); as_if(1, 0, 0); as_if(1, 1, 1); as_gen(1); fmt(2, 2, 16, 1, f441); ep(0x01, 176);
    memset(&p, 0, sizeof p);
    ck("a 44.1 kHz-only device is not chosen", uaudio_pick(B, n, &p) == 0, "");

    config(); ac(); as_if(1, 0, 0); as_if(1, 1, 1); as_gen(1); fmt_range(8000, 96000); ep(0x02, 384);
    memset(&p, 0, sizeof p);
    r = uaudio_pick(B, n, &p);
    ck("a continuous 8-96 kHz range includes 48 kHz", r == 1 && p.ep == 0x02, "");

    config(); ac(); as_if(2, 0, 0); as_if(2, 1, 1); as_gen(1); fmt(1, 2, 16, 1, f48); ep(0x82, 96);
    memset(&p, 0, sizeof p);
    ck("a microphone (an IN endpoint) is not an output", uaudio_pick(B, n, &p) == 0, "");

    config(); ac(); as_if(1, 0, 0); as_if(1, 1, 1); as_gen(2); fmt(2, 2, 16, 1, f48); ep(0x01, 200);
    memset(&p, 0, sizeof p);
    ck("a non-PCM format (tag 2) is not chosen", uaudio_pick(B, n, &p) == 0, "");

    /* the same good descriptor, but cut short and with a zero length */
    config(); ac(); as_if(1, 0, 0); as_if(1, 1, 1); as_gen(1); fmt(2, 2, 16, 1, f48); ep(0x01, 200);
    { uint32_t full = n; int ok = 1;
      for (uint32_t cut = 0; cut < full; cut++) { memset(&p, 0, sizeof p); if (uaudio_pick(B, cut, &p) == 1 && cut < full - 7) ok = 0; }
      ck("a descriptor cut short at any byte never yields a setting without its endpoint", ok, ""); }
    B[18] = 0;
    memset(&p, 0, sizeof p);
    ck("a zero bLength stops the walk instead of looping", uaudio_pick(B, n, &p) == 0, "");

    printf("\n%d/%d passed\n", total - fails, total);
    return fails ? 1 : 0;
}

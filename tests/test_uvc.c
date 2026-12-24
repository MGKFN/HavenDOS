/* tests/test_uvc.c -- webcams (usb/uvc.c): what a camera says it can do, and
   how its packets become pictures. No USB here; harness/camera_0921.py lets
   HavenDOS use a simulated camera in QEMU. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#define UVC_HOST_TEST
#include "../usb/uvc.c"

static int total, bad;
static void ck(const char *what, int ok) { total++; if (!ok) bad++; printf("  %s  %s\n", ok ? "ok  " : "FAIL", what); }

static uint8_t B[8192]; static uint32_t n;
static void put(const uint8_t *d, int l) { memcpy(B + n, d, (size_t)l); n += (uint32_t)l; }
#define PUT(...) do { static const uint8_t d_[] = { __VA_ARGS__ }; put(d_, sizeof d_); } while (0)
static void iface(int num, int alt, int neps, int sub) { uint8_t d[9] = { 9, 4, (uint8_t)num, (uint8_t)alt, (uint8_t)neps, 0x0E, (uint8_t)sub, 0, 0 }; put(d, 9); }
static void frame(int sub, int idx, int w, int h, int nint, const uint32_t *iv)
{
    uint8_t d[60] = { 0 }; uint32_t most = (uint32_t)(w * h * 2);
    d[0] = (uint8_t)(26 + 4 * nint); d[1] = 0x24; d[2] = (uint8_t)sub; d[3] = (uint8_t)idx; d[5] = (uint8_t)w; d[6] = (uint8_t)(w >> 8); d[7] = (uint8_t)h; d[8] = (uint8_t)(h >> 8);
    memcpy(d + 17, &most, 4); memcpy(d + 21, iv, 4); d[25] = (uint8_t)nint; memcpy(d + 26, iv, 4u * (unsigned)nint); put(d, d[0]);
}
static void iso(int mps, int more) { uint8_t d[7] = { 7, 5, 0x81, 5, (uint8_t)mps, (uint8_t)(mps >> 8 | more << 3), 1 }; put(d, 7); }

static uint32_t camera(int infrared)
{
    static const uint32_t f30[] = { 333333, 500000, 666666 }, fast[] = { 166666, 333333 }, slow[] = { 1000000 };
    n = 0; PUT(9, 2, 0, 0, 2, 1, 0, 0x80, 250); PUT(8, 11, 0, 2, 0x0E, 3, 0, 0);
    iface(0, 0, 1, 1); PUT(13, 0x24, 1, 0x10, 0x01, 13, 0, 0, 0, 0, 0, 1, 1); PUT(7, 5, 0x83, 3, 16, 0, 6); PUT(5, 0x25, 3, 16, 0);
    iface(1, 0, 0, 2); PUT(15, 0x24, 1, 2, 0, 0, 0x81, 0, 3, 0, 0, 0, 1, 0, 0);
    PUT(11, 0x24, 6, 1, 3, 1, 1, 0, 0, 0, 0); frame(7, 1, 1280, 720, 3, f30); frame(7, 2, 640, 480, 2, fast); frame(7, 3, 321, 240, 3, f30);
    PUT(27, 0x24, 4, 2, 1, 'Y', 'U', 'Y', '2', 0, 0, 0x10, 0, 0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71, 16, 1, 0, 0, 0, 0); frame(5, 1, 1280, 720, 1, slow);
    PUT(28, 0x24, 0x10, 3, 1, 'H', '2', '6', '4', 0, 0, 0x10, 0, 0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71, 16, 1, 0, 0, 0, 0, 1); frame(5, 1, 1920, 1080, 1, slow);
    iface(1, 1, 1, 2); iso(128, 0); iface(1, 2, 1, 2); iso(1024, 0); iface(1, 3, 1, 2); iso(1024, 1); iface(1, 4, 1, 2); iso(1024, 2);
    if (infrared) { iface(2, 0, 1, 1); PUT(13, 0x24, 1, 0x50, 0x01, 13, 0, 0, 0, 0, 0, 1, 3); iface(3, 0, 0, 2); PUT(11, 0x24, 6, 1, 1, 1, 1, 0, 0, 0, 0); frame(7, 1, 340, 340, 1, f30); iface(3, 1, 1, 2); iso(512, 0); }
    B[2] = (uint8_t)n; B[3] = (uint8_t)(n >> 8);
    return n;
}
static int feed(uvc_asm_t *a, int flags, const uint8_t *d, int k) { static uint8_t p[4096]; p[0] = 12; p[1] = (uint8_t)(0x80 | flags); memset(p + 2, 0, 10); memcpy(p + 12, d, (size_t)k); return uvc_packet(a, p, 12 + k); }

int main(void)
{
    static uvc_desc_t D;
    printf("webcams\n=======\n\n");
    uint32_t l = camera(1);
    ck("a camera is recognised", uvc_parse(B, l, 1, &D) && D.vs_if == 1 && D.bcd == 0x0110 && !D.version10);
    ck("its MJPEG and YUY2 sizes, not the odd one and not H.264", D.nmode == 3 && D.mode[0].w == 1280 && D.mode[0].h == 720 && D.mode[0].mjpeg && D.mode[1].w == 640 && !D.mode[2].mjpeg && D.mode[2].fmt == 2);
    ck("30 pictures a second are enough", D.mode[0].interval == 333333 && D.mode[1].interval == 333333 && D.mode[2].interval == 1000000);
    ck("its settings, with up to three packets in one", D.nalt == 4 && D.alt[0].bytes == 128 && D.alt[1].bytes == 1024 && D.alt[3].bytes == 3072 && D.alt[3].alt == 4 && D.alt[3].ep == 0x81);
    ck("the infrared camera behind it is left alone", D.vs_if == 1 && D.nmode == 3);
    ck("not at high speed: one packet each", uvc_parse(B, l, 0, &D) && D.alt[3].bytes == 1024);
    n = 0; PUT(9, 2, 25, 0, 1, 1, 0, 0x80, 50, 9, 4, 0, 0, 1, 3, 1, 1, 0, 7, 5, 0x81, 3, 8, 0, 10);
    ck("a keyboard is not a camera", !uvc_parse(B, n, 1, &D));
    srand(3); l = camera(1); static uint8_t keep_[8192]; memcpy(keep_, B, l);
    for (int i = 0; i < 200000; i++) {
        uint32_t cut = i % 3 ? l : (uint32_t)rand() % l; uint8_t *at = malloc(cut ? cut : 1); memcpy(at, keep_, cut);
        for (int k = 0; cut && k < i % 5; k++) at[(uint32_t)rand() % cut] = (uint8_t)rand();
        uvc_parse(at, cut, i & 1, &D); free(at);
    }
    ck("200000 damaged descriptors are read without a crash", D.nmode <= UVC_MODES && D.nalt <= 16);

    static uint8_t b0[4000], b1[4000], pic[3000]; uvc_asm_t a;
    #define FRESH() do { memset(&a, 0, sizeof a); a.buf[0] = b0; a.buf[1] = b1; a.cap = sizeof b0; a.fid = -1; a.mjpeg = 1; } while (0)
    for (int i = 0; i < 3000; i++) pic[i] = (uint8_t)(i * 7);
    FRESH(); int d = 0;
    for (int i = 0; i < 3; i++) d += feed(&a, i == 2 ? 2 : 0, pic + 1000 * i, 1000);
    ck("three packets, the last one marked: a picture", d == 1 && a.done_n == 3000 && !memcmp(a.buf[!a.cur], pic, 3000));
    d = feed(&a, 2, pic, 0); ck("an empty last packet makes no second one", !d);
    FRESH(); feed(&a, 0, pic, 1000); d = feed(&a, 1, pic, 500); ck("without the mark, the next picture's first packet ends it", d == 1 && a.done_n == 1000);
    d = feed(&a, 3, pic, 500); ck("and that one is complete too", d == 1 && a.done_n == 1000);
    FRESH(); feed(&a, 0, pic, 1000); feed(&a, 0x40, pic, 1000); d = feed(&a, 2, pic, 1000); ck("a picture with a bad packet is thrown away", !d && a.broken == 1);
    d = 0; for (int i = 0; i < 3; i++) d += feed(&a, i == 2 ? 3 : 1, pic + 1000 * i, 1000); ck("the next one is good again", d == 1);
    FRESH(); d = 0; for (int i = 0; i < 6; i++) d += feed(&a, i == 5 ? 2 : 0, pic, 1000); ck("too big for the buffer: thrown away, nothing overrun", !d);
    FRESH(); a.mjpeg = 0; a.whole = 2000; feed(&a, 0, pic, 1000); d = feed(&a, 2, pic, 500); ck("a raw picture that is too short is no picture", !d);
    ck("a packet that lies about its header", !uvc_packet(&a, (const uint8_t *)"\x20\x80\1", 3) && !uvc_packet(&a, (const uint8_t *)"\0\0", 2) && !uvc_packet(&a, (const uint8_t *)"\2", 1));
    printf("\n%d/%d passed\n", total - bad, total);
    return bad != 0;
}

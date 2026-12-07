/* tests/test_qr.c -- v0.9.15.2: the QR encoder (shell/qr.c) on the host.
 *
 * The codes these strings give were read back by OpenCV's QR decoder
 * from pictures of them when this was written (7 Dec 2026); the hashes
 * below pin those exact codes. Also: the version for each length, the
 * finder and timing patterns, and the format bits (level M, a BCH-valid
 * word, the same in both copies). */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "../shell/qr.c"

static int total = 0, fails = 0;
static void head(const char *s){ printf("\n  %s\n", s); }
static void ck(const char *what, int ok, long got){
    total++;
    if(ok) printf("    ok   %s\n", what);
    else { fails++; printf("    FAIL %-60s got %ld\n", what, got); }
}
static uint32_t fnv(const uint8_t *p, int n){ uint32_t h = 2166136261u; for (int i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; } return h; }
static uint8_t o[QR_MAX * QR_MAX];
static int sz;
#define D(x, y) o[(y) * sz + (x)]
static int finder_at(int x0, int y0)
{
    for (int y = 0; y < 7; y++)
        for (int x = 0; x < 7; x++) {
            int d = x < y ? x : y, e = (6 - x) < (6 - y) ? 6 - x : 6 - y, ring = d < e ? d : e;
            if (D(x0 + x, y0 + y) != (ring != 1)) return 0;
        }
    return 1;
}
static int format_word(int second)
{
    int b = 0;
    if (!second) {
        for (int i = 0; i <= 5; i++) b |= D(8, i) << i;
        b |= D(8, 7) << 6; b |= D(8, 8) << 7; b |= D(7, 8) << 8;
        for (int i = 9; i < 15; i++) b |= D(14 - i, 8) << i;
    } else {
        for (int i = 0; i < 8; i++) b |= D(sz - 1 - i, 8) << i;
        for (int i = 8; i < 15; i++) b |= D(8, sz - 15 + i) << i;
    }
    return b;
}
int main(void)
{
    static const struct { const char *s; int ver; uint32_t hash; } T[] = {
        { "https://discord.com/ra/abcdefghijklmnopqrstuvwxyzABCDEFGHIJ-_0123", 5, 0 },
        { "hi", 1, 0 },
        { "HavenDOS 0.9.15.2 QR test with a longer text to reach version seven or eight maybe, more text here to push it up past one hundred bytes", 8, 0 },
    };
    static const uint32_t H[3] = { 0x4e8f437fu, 0xa50b2fadu, 0x49ccd3e3u };
    for (int t = 0; t < 3; t++) {
        char h[96]; snprintf(h, sizeof h, "\"%.40s%s\"", T[t].s, strlen(T[t].s) > 40 ? "..." : "");
        head(h);
        int v = qr_encode(T[t].s, o, &sz);
        ck("the smallest version that fits", v == T[t].ver, v);
        ck("17 + 4 modules a version", sz == v * 4 + 17, sz);
        ck("finder patterns in three corners", finder_at(0, 0) && finder_at(sz - 7, 0) && finder_at(0, sz - 7), 0);
        int tim = 1;
        for (int i = 8; i < sz - 8; i++) if (D(i, 6) != (i % 2 == 0) || D(6, i) != (i % 2 == 0)) tim = 0;
        ck("timing patterns alternate", tim, 0);
        ck("the dark module", D(8, sz - 8) == 1, 0);
        int f = format_word(0) ^ 0x5412, data = f >> 10, rem = data;
        for (int i = 0; i < 10; i++) rem = (rem << 1) ^ ((rem >> 9) * 0x537);
        ck("format bits: a valid BCH word", ((data << 10) | rem) == f, f);
        ck("format bits: level M", (data >> 3) == 0, data >> 3);
        ck("format bits: both copies agree", format_word(0) == format_word(1), format_word(1));
        uint32_t hv = fnv(o, sz * sz);
        printf("    (hash 0x%08x)\n", hv);
        ck("the code OpenCV read back", hv == H[t], (long)hv);
    }
    head("too long");
    static char big[300]; memset(big, 'x', 299);
    ck("over version 10 is refused", qr_encode(big, o, &sz) == -1, 0);
    printf("\n%d/%d passed\n", total - fails, total);
    return fails ? 1 : 0;
}

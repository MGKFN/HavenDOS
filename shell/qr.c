/* shell/qr.c -- a QR code encoder (v0.9.15.2), for Discord's QR login.
 *
 * Byte mode, error correction level M, versions 1 to 10 (up to 213
 * bytes) -- the smallest that fits. After the method of Project Nayuki's
 * QR Code generator (MIT): Reed-Solomon over GF(256) with 0x11D, the
 * function patterns, the zigzag placement, and the mask with the lowest
 * penalty. Builds on the host too (tests/test_qr.c), so a decoder can
 * check it.
 */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/qr.h"

static const int8_t ECC_PER_BLOCK[11] = { -1, 10, 16, 26, 18, 24, 16, 18, 22, 22, 26 };
static const int8_t NUM_BLOCKS[11]    = { -1,  1,  1,  1,  2,  2,  4,  4,  4,  5,  5 };

static int raw_modules(int ver)
{
    int r = (16 * ver + 128) * ver + 64;
    if (ver >= 2) { int na = ver / 7 + 2; r -= (25 * na - 10) * na - 55; if (ver >= 7) r -= 36; }
    return r;
}
static int data_codewords(int ver) { return raw_modules(ver) / 8 - ECC_PER_BLOCK[ver] * NUM_BLOCKS[ver]; }

/* GF(256) */
static uint8_t gmul(uint8_t x, uint8_t y)
{
    int z = 0;
    for (int i = 7; i >= 0; i--) { z = (z << 1) ^ ((z >> 7) * 0x11D); z ^= ((y >> i) & 1) * x; }
    return (uint8_t)z;
}
static void rs_divisor(int deg, uint8_t *res)
{
    memset(res, 0, (size_t)deg); res[deg - 1] = 1;
    uint8_t root = 1;
    for (int i = 0; i < deg; i++) {
        for (int j = 0; j < deg; j++) { res[j] = gmul(res[j], root); if (j + 1 < deg) res[j] ^= res[j + 1]; }
        root = gmul(root, 0x02);
    }
}
static void rs_remainder(const uint8_t *data, int len, const uint8_t *gen, int deg, uint8_t *res)
{
    memset(res, 0, (size_t)deg);
    for (int i = 0; i < len; i++) {
        uint8_t f = data[i] ^ res[0];
        memmove(res, res + 1, (size_t)(deg - 1)); res[deg - 1] = 0;
        for (int j = 0; j < deg; j++) res[j] ^= gmul(gen[j], f);
    }
}

/* the grid: m[y*QR_MAX+x], and which modules are function patterns */
static uint8_t m[QR_MAX * QR_MAX], fn[QR_MAX * QR_MAX];
static int N;
#define M(x, y)  m[(y) * QR_MAX + (x)]
#define F(x, y)  fn[(y) * QR_MAX + (x)]
static void setf(int x, int y, int v) { M(x, y) = (uint8_t)v; F(x, y) = 1; }

static void finder(int cx, int cy)
{
    for (int dy = -4; dy <= 4; dy++)
        for (int dx = -4; dx <= 4; dx++) {
            int d = dx < 0 ? -dx : dx, e = dy < 0 ? -dy : dy, dist = d > e ? d : e;
            int x = cx + dx, y = cy + dy;
            if (x >= 0 && x < N && y >= 0 && y < N) setf(x, y, dist != 2 && dist != 4);
        }
}
static void align(int cx, int cy)
{
    for (int dy = -2; dy <= 2; dy++)
        for (int dx = -2; dx <= 2; dx++) {
            int d = dx < 0 ? -dx : dx, e = dy < 0 ? -dy : dy;
            setf(cx + dx, cy + dy, (d > e ? d : e) != 1);
        }
}
static void format_bits(int mask)
{
    int data = 0 << 3 | mask, rem = data;           /* level M is 0 */
    for (int i = 0; i < 10; i++) rem = (rem << 1) ^ ((rem >> 9) * 0x537);
    int bits = (data << 10 | rem) ^ 0x5412;
    for (int i = 0; i <= 5; i++) setf(8, i, (bits >> i) & 1);
    setf(8, 7, (bits >> 6) & 1); setf(8, 8, (bits >> 7) & 1); setf(7, 8, (bits >> 8) & 1);
    for (int i = 9; i < 15; i++) setf(14 - i, 8, (bits >> i) & 1);
    for (int i = 0; i < 8; i++) setf(N - 1 - i, 8, (bits >> i) & 1);
    for (int i = 8; i < 15; i++) setf(8, N - 15 + i, (bits >> i) & 1);
    setf(8, N - 8, 1);
}
static void version_bits(int ver)
{
    if (ver < 7) return;
    int rem = ver;
    for (int i = 0; i < 12; i++) rem = (rem << 1) ^ ((rem >> 11) * 0x1F25);
    long bits = (long)ver << 12 | rem;
    for (int i = 0; i < 18; i++) {
        int b = (bits >> i) & 1, a = N - 11 + i % 3, c = i / 3;
        setf(a, c, b); setf(c, a, b);
    }
}
static void function_patterns(int ver)
{
    for (int i = 0; i < N; i++) { setf(6, i, i % 2 == 0); setf(i, 6, i % 2 == 0); }
    finder(3, 3); finder(N - 4, 3); finder(3, N - 4);
    if (ver >= 2) {
        int na = ver / 7 + 2, step = (ver * 4 + na * 2 + 1) / (na * 2 - 2) * 2, pos[7];
        pos[0] = 6;
        for (int i = na - 1, p = N - 7; i >= 1; i--, p -= step) pos[i] = p;
        for (int i = 0; i < na; i++)
            for (int j = 0; j < na; j++)
                if (!((i == 0 && j == 0) || (i == 0 && j == na - 1) || (i == na - 1 && j == 0)))
                    align(pos[i], pos[j]);
    }
    format_bits(0);
    version_bits(ver);
}
static void draw_codewords(const uint8_t *cw, int len)
{
    int i = 0;
    for (int right = N - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        for (int vert = 0; vert < N; vert++)
            for (int j = 0; j < 2; j++) {
                int x = right - j, up = ((right + 1) & 2) == 0, y = up ? N - 1 - vert : vert;
                if (!F(x, y) && i < len * 8) { M(x, y) = (cw[i >> 3] >> (7 - (i & 7))) & 1; i++; }
            }
    }
}
static void apply_mask(int k)
{
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            int inv;
            switch (k) {
            case 0: inv = (x + y) % 2 == 0; break;
            case 1: inv = y % 2 == 0; break;
            case 2: inv = x % 3 == 0; break;
            case 3: inv = (x + y) % 3 == 0; break;
            case 4: inv = (x / 3 + y / 2) % 2 == 0; break;
            case 5: inv = x * y % 2 + x * y % 3 == 0; break;
            case 6: inv = (x * y % 2 + x * y % 3) % 2 == 0; break;
            default: inv = ((x + y) % 2 + x * y % 3) % 2 == 0; break;
            }
            if (!F(x, y) && inv) M(x, y) ^= 1;
        }
}
/* runs, 2x2 boxes, finder look-alikes, and balance */
static long penalty(void)
{
    long p = 0; int dark = 0;
    for (int pass = 0; pass < 2; pass++)
        for (int a = 0; a < N; a++) {
            int run = 0, col = -1;
            uint32_t hist = 0;               /* the last 11 modules */
            for (int b = 0; b < N; b++) {
                int v = pass ? M(a, b) : M(b, a);
                if (v == col) { run++; if (run == 5) p += 3; else if (run > 5) p++; }
                else { col = v; run = 1; }
                hist = (hist << 1 | (uint32_t)v) & 0x7FF;
                if (b >= 10 && (hist == 0x5D || hist == 0x5D0)) p += 40;
            }
        }
    for (int y = 0; y + 1 < N; y++)
        for (int x = 0; x + 1 < N; x++) {
            int c = M(x, y);
            if (c == M(x + 1, y) && c == M(x, y + 1) && c == M(x + 1, y + 1)) p += 3;
        }
    for (int i = 0; i < N * N; i++) dark += M(i % N, i / N);
    int total = N * N, k = ((dark * 20 - total * 10) < 0 ? -(dark * 20 - total * 10) : (dark * 20 - total * 10)) / total;
    return p + (long)k * 10;
}

int qr_encode(const char *text, uint8_t *out, int *size)
{
    int len = (int)strlen(text), ver;
    for (ver = 1; ver <= 10; ver++) {
        int ccbits = ver <= 9 ? 8 : 16;
        if (4 + ccbits + len * 8 <= data_codewords(ver) * 8) break;
    }
    if (ver > 10) return -1;
    N = ver * 4 + 17;
    int dc = data_codewords(ver), ccbits = ver <= 9 ? 8 : 16;
    static uint8_t data[400], all[500];
    memset(data, 0, sizeof data);
    int bit = 0;
    #define PUTB(v, n) for (int _i = (n) - 1; _i >= 0; _i--, bit++) if (((v) >> _i) & 1) data[bit >> 3] |= (uint8_t)(0x80 >> (bit & 7))
    PUTB(4, 4);
    PUTB(len, ccbits);
    for (int i = 0; i < len; i++) PUTB((uint8_t)text[i], 8);
    int cap = dc * 8, term = cap - bit < 4 ? cap - bit : 4;
    bit += term;
    bit = (bit + 7) & ~7;
    for (int pad = 0xEC; bit < cap; pad ^= 0xEC ^ 0x11) PUTB(pad, 8);
    #undef PUTB
    /* blocks, their ECC, interleaved */
    int nb = NUM_BLOCKS[ver], ecl = ECC_PER_BLOCK[ver], raw = raw_modules(ver) / 8;
    int nshort = nb - raw % nb, shortlen = raw / nb;
    uint8_t gen[32]; rs_divisor(ecl, gen);
    /* every block shortlen+1 long: a short one has a dummy after its data */
    static uint8_t blk[8][160];
    int k = 0;
    for (int i = 0; i < nb; i++) {
        int dl = shortlen - ecl + (i < nshort ? 0 : 1);
        memcpy(blk[i], data + k, (size_t)dl); k += dl;
        uint8_t e[32]; rs_remainder(blk[i], dl, gen, ecl, e);
        int at = dl;
        if (i < nshort) blk[i][at++] = 0;
        memcpy(blk[i] + at, e, (size_t)ecl);
    }
    int n = 0;
    for (int i = 0; i < shortlen + 1; i++)
        for (int j = 0; j < nb; j++)
            if (i != shortlen - ecl || j >= nshort) all[n++] = blk[j][i];
    memset(m, 0, sizeof m); memset(fn, 0, sizeof fn);
    function_patterns(ver);
    draw_codewords(all, n);
    long best = -1; int bm = 0;
    for (int t = 0; t < 8; t++) {
        apply_mask(t); format_bits(t);
        long pv = penalty();
        if (best < 0 || pv < best) { best = pv; bm = t; }
        apply_mask(t);
    }
    apply_mask(bm); format_bits(bm);
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) out[y * N + x] = M(x, y);
    *size = N;
    return ver;
}

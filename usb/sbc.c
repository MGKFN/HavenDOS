/* usb/sbc.c -- v0.9.20.4: an SBC encoder, for Bluetooth headphones.
 *
 * SBC (the "low-complexity subband codec") is the one sound format every
 * pair of Bluetooth headphones has to understand (A2DP 1.3, section 4.3).
 * This writes it from the description in the A2DP specification, Appendix
 * B: the analysis filter bank (an 80-tap prototype window, folded and
 * cosine-modulated into 8 subbands), a scale factor per subband, the
 * loudness bit allocation, quantisation, and the frame with its CRC-8.
 *
 * Fixed here: 8 subbands, 16 blocks (128 samples a frame), stereo or
 * joint stereo, loudness allocation. 48 kHz is what HavenDOS's mixer
 * runs at, and a sink must accept it. The bitpool -- how many bits each
 * block gets, so how good it sounds -- is the caller's: 53 is what most
 * phones send at 48 kHz (about 345 kbit/s).
 *
 * Checked by tests/test_sbc.c, which encodes test sounds and decodes them
 * with ffmpeg's SBC decoder (an independent implementation). */
#include <stdint.h>
#include "../include/sbc.h"

/* The prototype filter, h[0..40], from the A2DP specification's table
   (B.2.2, "Proto_8_80"); it is symmetric, h[80 - i] = h[i]. The window
   the analysis uses is h with every other block of 16 negated, because
   folding 80 taps into 16 flips the cosine's sign each time. */
static const float H8[41] = {
     0.00000000E+00f,  1.56575398E-04f,  3.43256425E-04f,  5.54620202E-04f,
     8.23919506E-04f,  1.13992507E-03f,  1.47640169E-03f,  1.78371725E-03f,
     2.01182542E-03f,  2.10371989E-03f,  1.99454554E-03f,  1.61656283E-03f,
     9.02154502E-04f, -1.78805361E-04f, -1.64973098E-03f, -3.49717454E-03f,
    -5.65949473E-03f, -8.02941163E-03f, -1.04584443E-02f, -1.27472335E-02f,
    -1.46525263E-02f, -1.59045603E-02f, -1.62208471E-02f, -1.53184106E-02f,
    -1.29371806E-02f, -8.85757540E-03f, -2.92408442E-03f,  4.91578024E-03f,
     1.46404076E-02f,  2.61098752E-02f,  3.90751381E-02f,  5.31873032E-02f,
     6.79989431E-02f,  8.29847578E-02f,  9.75753918E-02f,  1.11196689E-01f,
     1.23264548E-01f,  1.33264415E-01f,  1.40753505E-01f,  1.45389847E-01f,
     1.46955068E-01f,
};
/* loudness offsets for 8 subbands, by sampling frequency (B.3.1.2) */
static const int8_t OFFSET8[4][8] = {
    { -2, 0, 0, 0, 0, 0, 0, 1 }, { -3, 0, 0, 0, 0, 0, 1, 2 },
    { -4, 0, 0, 0, 0, 0, 1, 2 }, { -4, 0, 0, 0, 0, 0, 1, 2 },
};

static float C8[80];        /* the window */
static float M8[8][16];     /* cos((k + 0.5)(i - 4) pi / 8) */
static int   g_tables;

/* cos without libm: a Taylor series on [-pi, pi] is plenty for a table */
static float cosf_(float x)
{
    const float PI = 3.14159265358979f;
    while (x > PI) x -= 2 * PI;
    while (x < -PI) x += 2 * PI;
    float x2 = x * x, t = 1, s = 1;
    for (int n = 1; n < 14; n++) { t *= -x2 / (float)((2 * n - 1) * (2 * n)); s += t; }
    return s;
}

static void tables(void)
{
    if (g_tables) return;
    for (int i = 0; i < 80; i++) {
        float h = H8[i <= 40 ? i : 80 - i];
        C8[i] = ((i / 16) & 1) ? -h : h;
    }
    for (int k = 0; k < 8; k++)
        for (int i = 0; i < 16; i++)
            M8[k][i] = cosf_(((float)k + 0.5f) * (float)(i - 4) * 3.14159265358979f / 8.0f);
    g_tables = 1;
}

void sbc_enc_init(sbc_enc_t *e, int freq, int mode, int bitpool)
{
    tables();
    for (int c = 0; c < 2; c++) for (int i = 0; i < 80; i++) e->x[c][i] = 0;
    e->freq = freq & 3;
    e->mode = mode;
    e->bitpool = bitpool;
}

int sbc_frame_bytes(const sbc_enc_t *e)
{
    int bits = 16 * e->bitpool + (e->mode == SBC_JOINT ? 8 : 0);
    return 4 + 8 + (bits + 7) / 8;      /* header, 2 x 8 scale factors, data */
}

/* one block: 8 new samples of one channel in, 8 subband samples out */
static void analyse(float *x, const int16_t *in, int stride, float *out)
{
    float y[16];
    for (int i = 79; i >= 8; i--) x[i] = x[i - 8];
    for (int i = 7; i >= 0; i--) { x[i] = (float)*in; in += stride; }
    for (int i = 0; i < 16; i++) {
        float s = 0;
        for (int j = 0; j < 5; j++) s += C8[i + 16 * j] * x[i + 16 * j];
        y[i] = s;
    }
    for (int k = 0; k < 8; k++) {
        float s = 0;
        for (int i = 0; i < 16; i++) s += M8[k][i] * y[i];
        out[k] = s;
    }
}

/* the smallest scale factor sf with every |s| < 2^(sf + 1) */
static int scale_of(const float *s, int step)
{
    float m = 0;
    for (int b = 0; b < 16; b++) { float v = s[b * step]; if (v < 0) v = -v; if (v > m) m = v; }
    int sf = 0;
    float lim = 2.0f;
    while (sf < 15 && m >= lim) { sf++; lim *= 2.0f; }
    return sf;
}

/* bits writer, MSB first, with the CRC fed over a range */
typedef struct { uint8_t *p; int bit; } bw_t;
static void put(bw_t *w, uint32_t v, int n)
{
    while (n--) {
        int b = (int)((v >> n) & 1);
        if ((w->bit & 7) == 0) w->p[w->bit >> 3] = 0;
        if (b) w->p[w->bit >> 3] |= (uint8_t)(0x80 >> (w->bit & 7));
        w->bit++;
    }
}
static uint8_t crc8_bits(uint8_t crc, const uint8_t *p, int from, int nbits)
{
    for (int i = 0; i < nbits; i++) {
        int k = from + i;
        int b = (p[k >> 3] >> (7 - (k & 7))) & 1;
        int top = (crc >> 7) & 1;
        crc = (uint8_t)(crc << 1);
        if (top ^ b) crc ^= 0x1D;
    }
    return crc;
}

/* the loudness bit allocation for stereo and joint stereo: both
   channels share the bitpool (B.3.1.2) */
static void allocate(const int sf[2][8], int fidx, int bitpool, int bits[2][8])
{
    int need[2][8], maxneed = 0;
    for (int c = 0; c < 2; c++)
        for (int b = 0; b < 8; b++) {
            int n;
            if (sf[c][b] == 0) n = -5;
            else {
                int l = sf[c][b] - OFFSET8[fidx][b];
                n = l > 0 ? l / 2 : l;
            }
            need[c][b] = n;
            if (n > maxneed) maxneed = n;
        }
    int bitcount = 0, slicecount = 0, bitslice = maxneed + 1;
    do {
        bitslice--;
        bitcount += slicecount;
        slicecount = 0;
        for (int c = 0; c < 2; c++)
            for (int b = 0; b < 8; b++) {
                if (need[c][b] > bitslice + 1 && need[c][b] < bitslice + 16) slicecount++;
                else if (need[c][b] == bitslice + 1) slicecount += 2;
            }
    } while (bitcount + slicecount < bitpool);
    if (bitcount + slicecount == bitpool) { bitcount += slicecount; bitslice--; }
    for (int c = 0; c < 2; c++)
        for (int b = 0; b < 8; b++) {
            if (need[c][b] < bitslice + 2) bits[c][b] = 0;
            else { int v = need[c][b] - bitslice; bits[c][b] = v > 16 ? 16 : v; }
        }
    int c = 0, b = 0;
    while (bitcount < bitpool && b < 8) {
        if (bits[c][b] >= 2 && bits[c][b] < 16) { bits[c][b]++; bitcount++; }
        else if (need[c][b] == bitslice + 1 && bitpool > bitcount + 1) { bits[c][b] = 2; bitcount += 2; }
        if (c == 1) { c = 0; b++; } else c = 1;
    }
    c = 0; b = 0;
    while (bitcount < bitpool && b < 8) {
        if (bits[c][b] < 16) { bits[c][b]++; bitcount++; }
        if (c == 1) { c = 0; b++; } else c = 1;
    }
}

int sbc_encode(sbc_enc_t *e, const int16_t *pcm, uint8_t *out)
{
    float s[16][2][8];                    /* [block][channel][subband] */
    for (int blk = 0; blk < 16; blk++)
        for (int c = 0; c < 2; c++)
            analyse(e->x[c], pcm + blk * 16 + c, 2, s[blk][c]);

    int sf[2][8], join = 0;
    for (int c = 0; c < 2; c++)
        for (int b = 0; b < 8; b++) sf[c][b] = scale_of(&s[0][c][b], 16);
    if (e->mode == SBC_JOINT) {
        /* per subband (not the last): mid and side when that is cheaper */
        for (int b = 0; b < 7; b++) {
            float m[16], d[16];
            for (int blk = 0; blk < 16; blk++) {
                m[blk] = (s[blk][0][b] + s[blk][1][b]) * 0.5f;
                d[blk] = (s[blk][0][b] - s[blk][1][b]) * 0.5f;
            }
            int sm = scale_of(m, 1), sd = scale_of(d, 1);
            if (sm + sd < sf[0][b] + sf[1][b]) {
                join |= 0x80 >> b;
                sf[0][b] = sm; sf[1][b] = sd;
                for (int blk = 0; blk < 16; blk++) { s[blk][0][b] = m[blk]; s[blk][1][b] = d[blk]; }
            }
        }
    }
    int bits[2][8];
    allocate(sf, e->freq, e->bitpool, bits);

    bw_t w = { out, 0 };
    put(&w, 0x9C, 8);
    put(&w, (uint32_t)e->freq, 2);
    put(&w, 3, 2);                                       /* 16 blocks */
    put(&w, e->mode == SBC_JOINT ? 3 : 2, 2);
    put(&w, 0, 1);                                       /* loudness */
    put(&w, 1, 1);                                       /* 8 subbands */
    put(&w, (uint32_t)e->bitpool, 8);
    put(&w, 0, 8);                                       /* the CRC, below */
    int crc_from = w.bit;
    if (e->mode == SBC_JOINT) put(&w, (uint32_t)join, 8);
    for (int c = 0; c < 2; c++)
        for (int b = 0; b < 8; b++) put(&w, (uint32_t)sf[c][b], 4);
    uint8_t crc = crc8_bits(0x0F, out, 8, 16);           /* byte 1 and the bitpool */
    crc = crc8_bits(crc, out, crc_from, w.bit - crc_from);
    out[3] = crc;

    for (int blk = 0; blk < 16; blk++)
        for (int c = 0; c < 2; c++)
            for (int b = 0; b < 8; b++) {
                int n = bits[c][b];
                if (!n) continue;
                uint32_t levels = (1u << n) - 1u;
                float scale = (float)(1u << (sf[c][b] + 1));
                float q = (s[blk][c][b] / scale + 1.0f) * (float)levels * 0.5f;
                int32_t v = (int32_t)q;
                if (v < 0) v = 0;
                if (v > (int32_t)levels) v = (int32_t)levels;
                put(&w, (uint32_t)v, n);
            }
    while (w.bit & 7) put(&w, 0, 1);
    return w.bit >> 3;
}

/* ════════════════════════════════════════════════════════════════════
   shell/player.c -- the music player's engine, v0.9.17. See player.h.

   A file is read whole into memory (an MP3 is a few MB; the heap has
   tens), then decoded a frame at a time as the mixer asks for sound:
   MP3 with minimp3 (kernel/mp3.c), WAV as it is (8/16/24/32-bit PCM or
   32-bit float, any rate, mono or stereo; more channels keep the first
   two). Opening an MP3 walks its frame headers once without decoding,
   which gives its length and an index of frame offsets to seek with.

   When a track ends the mixer calls player_ended() from snd_work(),
   which opens the next one -- so the queue plays through with the
   Music window closed.
   ════════════════════════════════════════════════════════════════════ */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/sound.h"
#include "../include/player.h"
#define MINIMP3_NO_SIMD
#define MINIMP3_ONLY_MP3
#include "../third_party/minimp3/minimp3.h"

extern void *kmalloc(size_t);
extern void  kfree(void *);
#ifndef PLAYER_HOST_TEST
extern int   vfs_read(const char *name, char *buf, uint32_t bufsz);
extern void  vfs_list_dir(const char *dir, void (*cb)(const char*, int, uint32_t));
extern int   klog_snprintf(char *buf, int cap, const char *fmt, ...);
extern uint32_t get_ticks(void);
#endif

#define FMT_NONE 0
#define FMT_WAV  1
#define FMT_MP3  2
#define FMT_RADIO 3              /* v0.9.18.9: MP3 arriving over the network */
#define PLAYER_MAX_FILE (48u * 1024u * 1024u)

/* ── the queue ───────────────────────────────────────────────────── */
static char g_q[PLAYER_QMAX][128];
static int  g_qn, g_cur = -1;
static int  g_state, g_shuffle, g_repeat;
static int  g_hist[32], g_hn;            /* shuffle's way back */
static uint32_t g_changes;
static char g_err[96];

/* ── the open file ───────────────────────────────────────────────── */
static uint8_t *g_data;
static uint32_t g_len;
static int      g_fmt;
static int      g_rate, g_ch;
static char     g_title[96], g_artist[64], g_album[64], g_fmtname[48];
/* WAV */
static uint32_t g_woff, g_wbytes, g_wpos;
static int      g_wbits, g_wcode, g_wch, g_wblock;
/* MP3 */
static mp3dec_t g_dec;
static uint32_t *g_fi;                   /* byte offset of every frame */
static uint32_t g_nfr, g_fr;             /* frames, the next to decode */
static int      g_spf;                   /* samples per frame (1152 or 576) */
static int      g_skip;                  /* frames to decode and drop after a seek */
static int16_t  g_pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
static int      g_pn, g_pi, g_pch;       /* frames in g_pcm, next, its channels */
static uint32_t g_base;                  /* source frame the stream started at */

static void radio_free(void);
static void close_file(void)
{
    snd_stream_stop();
    radio_free();
    if (g_data) kfree(g_data);
    if (g_fi) kfree(g_fi);
    g_data = 0; g_fi = 0; g_len = 0; g_fmt = FMT_NONE;
    g_title[0] = g_artist[0] = g_album[0] = g_fmtname[0] = 0;
}

static uint32_t le32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

static void base_name(const char *path, char *out, int cap)
{
    const char *b = path;
    for (const char *p = path; *p; p++) if (*p == '/') b = p + 1;
    int k = 0;
    while (b[k] && k < cap - 1) { out[k] = b[k]; k++; }
    out[k] = 0;
    for (int i = k - 1; i > 0; i--) if (out[i] == '.') { out[i] = 0; break; }
}

int player_can_play(const char *name)
{
    const char *dot = 0;
    for (const char *p = name; *p; p++) if (*p == '.') dot = p;
    if (!dot) return 0;
    char e[5]; int k = 0;
    for (const char *p = dot + 1; *p && k < 4; p++) e[k++] = (char)(*p >= 'a' && *p <= 'z' ? *p - 32 : *p);
    e[k] = 0;
    return !strcmp(e, "MP3") || !strcmp(e, "WAV");
}

/* ── WAV ─────────────────────────────────────────────────────────── */
static int wav_open(void)
{
    const uint8_t *d = g_data;
    if (g_len < 12 || memcmp(d, "RIFF", 4) || memcmp(d + 8, "WAVE", 4)) return -1;
    uint32_t p = 12; int have_fmt = 0;
    while (p + 8 <= g_len) {
        uint32_t sz = le32(d + p + 4);
        if (!memcmp(d + p, "fmt ", 4) && sz >= 16 && p + 8 + 16 <= g_len) {
            g_wcode = le16(d + p + 8);
            g_wch = le16(d + p + 10);
            g_rate = (int)le32(d + p + 12);
            g_wblock = le16(d + p + 20);
            g_wbits = le16(d + p + 22);
            if (g_wcode == 0xFFFE && sz >= 40) g_wcode = le16(d + p + 8 + 24);   /* extensible */
            have_fmt = 1;
        } else if (!memcmp(d + p, "data", 4) && have_fmt) {
            g_woff = p + 8;
            g_wbytes = sz;
            if (g_woff + g_wbytes > g_len || sz == 0xFFFFFFFFu) g_wbytes = g_len - g_woff;
            break;
        }
        p += 8 + sz + (sz & 1);
    }
    if (!have_fmt || !g_woff) { strcpy(g_err, "this WAV file has no sound data"); return -2; }
    if (!(g_wcode == 1 && (g_wbits == 8 || g_wbits == 16 || g_wbits == 24 || g_wbits == 32))
        && !(g_wcode == 3 && g_wbits == 32)) {
        strcpy(g_err, "this WAV file is compressed (only PCM WAV plays)"); return -2;
    }
    if (g_wch < 1 || g_rate < 4000 || g_rate > 192000 || g_wblock < g_wch * (g_wbits / 8)) {
        strcpy(g_err, "this WAV file's format is not one HavenDOS reads"); return -2;
    }
    g_ch = g_wch >= 2 ? 2 : 1;
    g_wpos = 0;
    g_fmt = FMT_WAV;
#ifndef PLAYER_HOST_TEST
    klog_snprintf(g_fmtname, sizeof g_fmtname, "WAV %d-bit%s, %d Hz, %s", g_wbits,
                  g_wcode == 3 ? " float" : "", g_rate, g_wch == 1 ? "mono" : "stereo");
#endif
    return 0;
}

static int16_t wav_sample(const uint8_t *s)
{
    if (g_wcode == 3) {
        float f; memcpy(&f, s, 4);
        if (f > 1.0f) f = 1.0f;
        if (f < -1.0f) f = -1.0f;
        return (int16_t)(f * 32767.0f);
    }
    switch (g_wbits) {
    case 8:  return (int16_t)(((int)s[0] - 128) << 8);
    case 16: return (int16_t)le16(s);
    case 24: return (int16_t)le16(s + 1);
    default: return (int16_t)le16(s + 2);
    }
}

static int wav_pull(int16_t *out, int frames)
{
    int bps = g_wbits / 8, k = 0;
    while (k < frames && g_wpos + (uint32_t)g_wblock <= g_wbytes) {
        const uint8_t *f = g_data + g_woff + g_wpos;
        out[k * g_ch] = wav_sample(f);
        if (g_ch == 2) out[k * 2 + 1] = wav_sample(f + bps);
        g_wpos += (uint32_t)g_wblock;
        k++;
    }
    return k;
}

/* ── MP3 ─────────────────────────────────────────────────────────── */

/* ID3v2 text frames, to plain text (UTF-16 and UTF-8 keep ASCII) */
static void id3_text(const uint8_t *p, uint32_t n, char *out, int cap)
{
    int k = 0;
    if (!n) { out[0] = 0; return; }
    int enc = p[0]; p++; n--;
    if (enc == 1 || enc == 2) {
        int be = (enc == 2);
        if (n >= 2 && p[0] == 0xFE && p[1] == 0xFF) { be = 1; p += 2; n -= 2; }
        else if (n >= 2 && p[0] == 0xFF && p[1] == 0xFE) { be = 0; p += 2; n -= 2; }
        for (uint32_t i = 0; i + 1 < n && k < cap - 1; i += 2) {
            uint16_t c = be ? (uint16_t)(p[i] << 8 | p[i + 1]) : (uint16_t)(p[i] | p[i + 1] << 8);
            if (!c) break;
            out[k++] = c < 0x80 ? (char)c : (c >= 0xC0 && c <= 0xFF) ? (char)("AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty"[c - 0xC0]) : '?';
        }
    } else {
        for (uint32_t i = 0; i < n && k < cap - 1; i++) {
            uint8_t c = p[i];
            if (!c) break;
            if (enc == 3 && c >= 0x80) {            /* UTF-8: one '?' per character */
                if ((c & 0xC0) == 0x80) continue;
                out[k++] = '?'; continue;
            }
            out[k++] = c < 0x80 ? (char)c : (c >= 0xC0) ? "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty"[c - 0xC0] : '?';
        }
    }
    while (k && out[k - 1] == ' ') k--;
    out[k] = 0;
}

static uint32_t id3_skip(void)
{
    const uint8_t *d = g_data;
    if (g_len < 10 || memcmp(d, "ID3", 3)) return 0;
    int ver = d[3];
    uint32_t size = ((uint32_t)(d[6] & 0x7F) << 21) | ((d[7] & 0x7F) << 14) | ((d[8] & 0x7F) << 7) | (d[9] & 0x7F);
    uint32_t end = 10 + size + ((d[5] & 0x10) ? 10 : 0);
    if (end > g_len) end = g_len;
    uint32_t p = 10;
    if ((d[5] & 0x40) && ver >= 3 && p + 4 <= end) {           /* extended header */
        uint32_t es = ver == 4 ? (((uint32_t)(d[p] & 0x7F) << 21) | ((d[p+1] & 0x7F) << 14) | ((d[p+2] & 0x7F) << 7) | (d[p+3] & 0x7F))
                               : (uint32_t)(4 + ((d[p] << 24) | (d[p+1] << 16) | (d[p+2] << 8) | d[p+3]));
        p += es;
    }
    while (ver >= 3 && p + 10 <= end && d[p]) {
        uint32_t fs = ver == 4 ? (((uint32_t)(d[p+4] & 0x7F) << 21) | ((d[p+5] & 0x7F) << 14) | ((d[p+6] & 0x7F) << 7) | (d[p+7] & 0x7F))
                               : (((uint32_t)d[p+4] << 24) | (d[p+5] << 16) | (d[p+6] << 8) | d[p+7]);
        if (fs > end - p - 10) break;
        const uint8_t *f = d + p + 10;
        if (!memcmp(d + p, "TIT2", 4)) id3_text(f, fs, g_title, sizeof g_title);
        else if (!memcmp(d + p, "TPE1", 4)) id3_text(f, fs, g_artist, sizeof g_artist);
        else if (!memcmp(d + p, "TALB", 4)) id3_text(f, fs, g_album, sizeof g_album);
        p += 10 + fs;
    }
    if (ver == 2) {                                            /* 3-letter frames */
        while (p + 6 <= end && d[p]) {
            uint32_t fs = ((uint32_t)d[p+3] << 16) | (d[p+4] << 8) | d[p+5];
            if (fs > end - p - 6) break;
            const uint8_t *f = d + p + 6;
            if (!memcmp(d + p, "TT2", 3)) id3_text(f, fs, g_title, sizeof g_title);
            else if (!memcmp(d + p, "TP1", 3)) id3_text(f, fs, g_artist, sizeof g_artist);
            else if (!memcmp(d + p, "TAL", 3)) id3_text(f, fs, g_album, sizeof g_album);
            p += 6 + fs;
        }
    }
    return end;
}

static int mp3_open(void)
{
    uint32_t start = id3_skip();
    /* walk the frames: offsets, count, the format of the first */
    uint32_t cap = g_len / 96u + 16u;          /* no frame is shorter than ~96 bytes at 8 kb/s */
    if (cap > 400000u) cap = 400000u;
    g_fi = (uint32_t *)kmalloc(cap * 4u);
    if (!g_fi) { strcpy(g_err, "not enough memory to index this MP3"); return -2; }
    mp3dec_t d; mp3dec_init(&d);
    mp3dec_frame_info_t info;
    uint32_t p = start; g_nfr = 0; g_rate = 0; g_ch = 0;
    int kbps_first = 0; uint32_t kbps_sum = 0;
    while (p < g_len && g_nfr < cap) {
        int left = (int)(g_len - p);
        if (left > 16384) left = 16384;        /* a frame and its sync check fit */
        int n = mp3dec_decode_frame(&d, g_data + p, left, 0, &info);
        if (!info.frame_bytes) break;
        if (n > 0) {
            if (!g_rate) { g_rate = info.hz; g_ch = info.channels; g_spf = n; kbps_first = info.bitrate_kbps; }
            g_fi[g_nfr++] = p + (uint32_t)info.frame_offset;
            kbps_sum += (uint32_t)info.bitrate_kbps;
        }
        p += (uint32_t)info.frame_bytes;
    }
    if (!g_nfr || !g_rate) { strcpy(g_err, "no MP3 frames found in this file"); return -2; }
    mp3dec_init(&g_dec);
    g_fr = 0; g_pn = g_pi = 0; g_skip = 0;
    g_fmt = FMT_MP3;
    uint32_t avg = kbps_sum / g_nfr;
#ifndef PLAYER_HOST_TEST
    klog_snprintf(g_fmtname, sizeof g_fmtname, "MP3 %u kb/s%s, %u.%u kHz, %s", avg,
                  (int)avg != kbps_first ? " (VBR)" : "", (uint32_t)g_rate / 1000u,
                  (uint32_t)g_rate % 1000u / 100u, g_ch == 1 ? "mono" : "stereo");
#else
    (void)avg; (void)kbps_first;
#endif
    return 0;
}

static int mp3_decode_next(void)
{
    while (g_fr < g_nfr) {
        mp3dec_frame_info_t info;
        uint32_t p = g_fi[g_fr];
        uint32_t end = g_fr + 1 < g_nfr ? g_fi[g_fr + 1] : g_len;
        /* the decoder checks the header after the frame too */
        if (end + 4 <= g_len) end += 4;
        int n = mp3dec_decode_frame(&g_dec, g_data + p, (int)(end - p), g_pcm, &info);
        g_fr++;
        if (g_skip) { g_skip--; continue; }
        if (n <= 0) continue;
        g_pn = n; g_pi = 0; g_pch = info.channels;
        return 1;
    }
    return 0;
}

static int mp3_pull(int16_t *out, int frames)
{
    int k = 0;
    while (k < frames) {
        if (g_pi >= g_pn && !mp3_decode_next()) break;
        while (k < frames && g_pi < g_pn) {
            if (g_ch == 2) {
                out[k * 2]     = g_pcm[g_pi * g_pch];
                out[k * 2 + 1] = g_pcm[g_pi * g_pch + (g_pch == 2)];
            } else out[k] = g_pch == 2 ? (int16_t)(((int)g_pcm[g_pi * 2] + g_pcm[g_pi * 2 + 1]) / 2) : g_pcm[g_pi];
            k++; g_pi++;
        }
    }
    return k;
}

static int radio_pull(int16_t *out, int frames);
static void ended(void);
static int pull(int16_t *out, int frames, void *ctx)
{
    (void)ctx;
    if (g_fmt == FMT_RADIO) return radio_pull(out, frames);
    if (g_fmt == FMT_WAV) return wav_pull(out, frames);
    if (g_fmt == FMT_MP3) return mp3_pull(out, frames);
    return 0;
}


/* ── internet radio (v0.9.18.9) ──────────────────────────────────────
   shell/radio.c owns the connection and hands the bytes over here as
   they arrive (player_radio_feed, from its kpoll client); this side
   keeps them in a buffer and decodes a frame at a time as the mixer
   asks. A buffer that is empty while the connection is still open is
   "not yet" (pull returns -1), not the end: the mixer asks again.

   The sound starts once RADIO_PREBUF bytes are in (about 1.5 s at
   128 kb/s), so a slow moment on the network is not heard at once.
   Paused, the buffer keeps filling up to RADIO_BUF (a minute at
   128 kb/s) and play picks up where it paused; past that the oldest
   goes. */
#define RADIO_BUF    (1024u * 1024u)
#define RADIO_PREBUF (24u * 1024u)
static uint8_t *g_rb;                    /* the bytes, [g_rrd, g_rwr) */
static uint32_t g_rrd, g_rwr;
static int      g_rstarted, g_reof, g_rid;
static uint32_t g_rframes, g_rdrops;
static char     g_rstation[96];

static void radio_free(void)
{
    if (g_rb) kfree(g_rb);
    g_rb = 0; g_rrd = g_rwr = 0; g_rstarted = 0; g_reof = 0;
}

int player_radio_begin(const char *station)
{
    close_file();
    g_qn = 0; g_cur = -1; g_hn = 0;
    g_rb = (uint8_t *)kmalloc(RADIO_BUF);
    if (!g_rb) { strcpy(g_err, "not enough memory for the radio"); g_state = PLAYER_STOPPED; g_changes++; return -1; }
    g_rrd = g_rwr = 0; g_rstarted = 0; g_reof = 0; g_rframes = 0; g_rdrops = 0;
    g_fmt = FMT_RADIO; g_rate = 0; g_ch = 0; g_err[0] = 0;
    strncpy(g_rstation, station ? station : "Radio", sizeof g_rstation - 1);
    g_rstation[sizeof g_rstation - 1] = 0;
    strcpy(g_title, g_rstation);
    g_artist[0] = g_album[0] = 0;
    strcpy(g_fmtname, "Connecting...");
    mp3dec_init(&g_dec);
    g_pn = g_pi = 0;
    g_base = 0;
    g_state = PLAYER_PLAYING;
    g_rid++;
    g_changes++;
    return g_rid;
}
int player_radio_id(void) { return g_fmt == FMT_RADIO ? g_rid : 0; }
int player_is_radio(void) { return g_fmt == FMT_RADIO; }
const char *player_radio_station(void) { return g_fmt == FMT_RADIO ? g_rstation : ""; }

void player_radio_title(const char *t)
{
    if (g_fmt != FMT_RADIO || !t) return;
    /* "Artist - Song": the song as the title, the artist and station under it */
    const char *dash = strstr(t, " - ");
    if (dash && dash - t < 60) {
        int al = (int)(dash - t);
        memcpy(g_artist, t, (size_t)al); g_artist[al] = 0;
        strncpy(g_title, dash + 3, sizeof g_title - 1); g_title[sizeof g_title - 1] = 0;
    } else if (t[0]) {
        strncpy(g_title, t, sizeof g_title - 1); g_title[sizeof g_title - 1] = 0;
        g_artist[0] = 0;
    } else { strcpy(g_title, g_rstation); g_artist[0] = 0; }
    strncpy(g_album, g_rstation, sizeof g_album - 1); g_album[sizeof g_album - 1] = 0;
    g_changes++;
}

/* the first decodable frame says the rate and the channels */
static int radio_probe(void)
{
    mp3dec_t d; mp3dec_init(&d);
    mp3dec_frame_info_t info;
    uint32_t p = g_rrd;
    while (p < g_rwr) {
        int n = mp3dec_decode_frame(&d, g_rb + p, (int)(g_rwr - p), 0, &info);
        if (!info.frame_bytes) return 0;
        if (n > 0 && info.hz) {
            g_rate = info.hz; g_ch = info.channels;
#ifndef PLAYER_HOST_TEST
            klog_snprintf(g_fmtname, sizeof g_fmtname, "Live radio, MP3 %d kb/s, %u.%u kHz",
                          info.bitrate_kbps, (uint32_t)g_rate / 1000u, (uint32_t)g_rate % 1000u / 100u);
#endif
            return 1;
        }
        p += (uint32_t)info.frame_bytes;
    }
    return 0;
}

int player_radio_feed(const uint8_t *d, uint32_t n)
{
    if (g_fmt != FMT_RADIO || !g_rb) return -1;
    if (n > RADIO_BUF) { d += n - RADIO_BUF; n = RADIO_BUF; }
    if (g_rwr + n > RADIO_BUF) {
        /* move what is unread to the front; drop the oldest if it still
           does not fit (a long pause) -- the decoder finds the next frame */
        uint32_t have = g_rwr - g_rrd;
        if (have + n > RADIO_BUF) { uint32_t drop = have + n - RADIO_BUF; g_rrd += drop; have -= drop; g_rdrops++; }
        memmove(g_rb, g_rb + g_rrd, have);
        g_rrd = 0; g_rwr = have;
    }
    memcpy(g_rb + g_rwr, d, n);
    g_rwr += n;
    if (!g_rstarted && g_rwr - g_rrd >= RADIO_PREBUF) {
        if (!radio_probe()) {
            if (g_rwr - g_rrd >= 256u * 1024u) { strcpy(g_err, "this station does not send MP3"); return -2; }
            return 0;
        }
        g_rstarted = 1;
        g_pn = g_pi = 0;
        snd_stream_start(pull, 0, g_rate, g_ch);
        snd_stream_on_end(ended);
        if (g_state == PLAYER_PAUSED) snd_stream_pause(1);
        g_changes++;
    }
    return 0;
}

void player_radio_end(void) { if (g_fmt == FMT_RADIO) g_reof = 1; }
uint32_t player_radio_buffered_ms(void)
{
    if (g_fmt != FMT_RADIO) return 0;
    /* by the bit rate of the stream, near enough */
    return (g_rwr - g_rrd) / 16u;          /* 128 kb/s = 16 bytes a ms */
}

static int radio_decode_next(void)
{
    for (int guard = 0; guard < 64; guard++) {
        uint32_t have = g_rwr - g_rrd;
        /* a whole frame and the next header, unless nothing more is coming */
        if (have < 4096u && !g_reof) return -1;
        if (!have) return 0;
        mp3dec_frame_info_t info;
        int n = mp3dec_decode_frame(&g_dec, g_rb + g_rrd, (int)have, g_pcm, &info);
        if (!info.frame_bytes) {
            if (g_reof) { g_rrd = g_rwr; return 0; }
            /* nothing decodable in what is here: keep the tail, wait */
            if (have > 16384u) g_rrd = g_rwr - 16384u;
            return -1;
        }
        g_rrd += (uint32_t)info.frame_bytes;
        if (n <= 0) continue;
        g_rframes++;
        g_pn = n; g_pi = 0; g_pch = info.channels;
        return 1;
    }
    return -1;
}

static int radio_pull(int16_t *out, int frames)
{
    int k = 0;
    while (k < frames) {
        if (g_pi >= g_pn) {
            int r = radio_decode_next();
            if (r <= 0) { if (k) break; return r < 0 ? -1 : 0; }
        }
        while (k < frames && g_pi < g_pn) {
            if (g_ch == 2) {
                out[k * 2]     = g_pcm[g_pi * g_pch];
                out[k * 2 + 1] = g_pcm[g_pi * g_pch + (g_pch == 2)];
            } else out[k] = g_pch == 2 ? (int16_t)(((int)g_pcm[g_pi * 2] + g_pcm[g_pi * 2 + 1]) / 2) : g_pcm[g_pi];
            k++; g_pi++;
        }
    }
    return k;
}

/* ── opening and playing ─────────────────────────────────────────── */

int player_open_mem(uint8_t *data, uint32_t len, const char *name)
{
    close_file();
    g_data = data; g_len = len; g_err[0] = 0;
    base_name(name, g_title, sizeof g_title);
    int r = wav_open();
    if (r == -1) {
        char keep[96]; strcpy(keep, g_title); g_title[0] = 0;
        r = mp3_open();
        if (!g_title[0]) strcpy(g_title, keep);
    }
    if (r < 0) { if (!g_err[0]) strcpy(g_err, "not a file HavenDOS can play"); close_file(); return -1; }
    g_base = 0;
    snd_stream_start(pull, 0, g_rate, g_ch);
    return 0;
}

#ifndef PLAYER_HOST_TEST
static uint32_t g_sz_seen; static const char *g_sz_want; static int g_sz_hit;
static void size_cb(const char *name, int isdir, uint32_t size)
{
    if (!isdir && g_sz_want && !strcmp(name, g_sz_want)) { g_sz_seen = size; g_sz_hit = 1; }
}
static uint32_t file_size(const char *path)
{
    char dir[128]; const char *base = path;
    for (const char *p = path; *p; p++) if (*p == '/') base = p + 1;
    int dl = (int)(base - path) - 1; if (dl < 0) dl = 0;
    if (dl > 127) dl = 127;
    memcpy(dir, path, (size_t)dl); dir[dl] = 0;
    g_sz_seen = 0; g_sz_want = base; g_sz_hit = 0;
    vfs_list_dir(dir, size_cb);
    g_sz_want = 0;
    return g_sz_hit ? g_sz_seen : 0xFFFFFFFFu;
}

static int open_path(const char *path)
{
    close_file();
    uint32_t size = file_size(path);
    if (size == 0xFFFFFFFFu) {
        /* not in its folder's listing (a CD track, an odd name): read up
           to the cap and see */
        size = PLAYER_MAX_FILE;
    }
    if (size > PLAYER_MAX_FILE) { strcpy(g_err, "this file is over 48 MB"); return -1; }
    if (size == 0) { strcpy(g_err, "this file is empty"); return -1; }
    uint8_t *b = (uint8_t *)kmalloc(size);
    while (!b && size > 1024u * 1024u && size == PLAYER_MAX_FILE) { size /= 2; b = (uint8_t *)kmalloc(size); }
    if (!b) { strcpy(g_err, "not enough memory for this file"); return -1; }
    int n = vfs_read(path, (char *)b, size);
    if (n <= 0) { kfree(b); strcpy(g_err, "the file would not read"); return -1; }
    return player_open_mem(b, (uint32_t)n, path);
}
#else
static int open_path(const char *path) { (void)path; strcpy(g_err, "no files in the host test"); return -1; }
#endif

static void ended(void);

static int start_index(int i)
{
    if (i < 0 || i >= g_qn) return -1;
    g_cur = i;
    g_changes++;
    if (open_path(g_q[i]) < 0) { g_state = PLAYER_STOPPED; return -1; }
    g_state = PLAYER_PLAYING;
    snd_stream_on_end(ended);
    return 0;
}

static uint32_t rnd(void)
{
    static uint32_t s = 0x9E3779B9u;
#ifndef PLAYER_HOST_TEST
    s ^= get_ticks() * 2654435761u;
#endif
    s ^= s << 13; s ^= s >> 17; s ^= s << 5;
    return s;
}

static int next_index(int wrap)
{
    if (!g_qn) return -1;
    if (g_shuffle && g_qn > 1) {
        int n;
        do n = (int)(rnd() % (uint32_t)g_qn); while (n == g_cur);
        return n;
    }
    if (g_cur + 1 < g_qn) return g_cur + 1;
    return wrap ? 0 : -1;
}

static void push_hist(int i)
{
    if (i < 0) return;
    if (g_hn == 32) { memmove(g_hist, g_hist + 1, 31 * sizeof(int)); g_hn = 31; }
    g_hist[g_hn++] = i;
}

/* from snd_work(): the track has played out */
static void ended(void)
{
    if (g_state != PLAYER_PLAYING) return;
    if (g_fmt == FMT_RADIO) {               /* the station hung up */
        strcpy(g_err, "the station stopped sending");
        close_file(); g_state = PLAYER_STOPPED; g_changes++;
        return;
    }
    if (g_repeat == 2) { start_index(g_cur); return; }
    /* a file that would not open is skipped, but not forever */
    for (int tries = 0; tries < 8; tries++) {
        int n = next_index(g_repeat == 1);
        if (n < 0) break;
        push_hist(g_cur);
        if (start_index(n) == 0) return;
    }
    close_file();
    g_state = PLAYER_STOPPED;
    g_changes++;
}

void player_queue_clear(void) { player_stop(); g_qn = 0; g_cur = -1; g_hn = 0; g_changes++; }
int  player_queue_add(const char *path)
{
    if (g_qn >= PLAYER_QMAX || !path) return -1;
    strncpy(g_q[g_qn], path, sizeof g_q[0] - 1);
    g_q[g_qn][sizeof g_q[0] - 1] = 0;
    g_changes++;
    return g_qn++;
}
int  player_queue_count(void) { return g_qn; }
const char *player_queue_path(int i) { return (i >= 0 && i < g_qn) ? g_q[i] : ""; }

int player_play_index(int i)
{
    if (g_cur >= 0 && i != g_cur) push_hist(g_cur);
    return start_index(i);
}

int player_play_file(const char *path)
{
    player_queue_clear();
    int i = player_queue_add(path);
    return i < 0 ? -1 : player_play_index(i);
}

void player_toggle(void)
{
    if (g_state == PLAYER_PLAYING) { snd_stream_pause(1); g_state = PLAYER_PAUSED; }
    else if (g_state == PLAYER_PAUSED) { snd_stream_pause(0); g_state = PLAYER_PLAYING; }
    else if (g_qn) start_index(g_cur >= 0 ? g_cur : 0);
    g_changes++;
}

void player_stop(void)
{
    close_file();
    g_state = PLAYER_STOPPED;
    g_changes++;
}

void player_next(void)
{
    int n = next_index(1);
    if (n < 0) return;
    push_hist(g_cur);
    start_index(n);
}

void player_prev(void)
{
    if (player_pos_ms() > 3000 || g_qn == 0) { player_seek_ms(0); return; }
    int n;
    if (g_shuffle && g_hn) n = g_hist[--g_hn];
    else n = g_cur > 0 ? g_cur - 1 : (g_repeat == 1 ? g_qn - 1 : 0);
    start_index(n);
}

void player_seek_ms(uint32_t ms)
{
    if (g_fmt == FMT_NONE || g_fmt == FMT_RADIO) return;
    uint32_t want = (uint32_t)((uint64_t)ms * (uint32_t)g_rate / 1000u);
    if (g_fmt == FMT_WAV) {
        uint32_t total = g_wbytes / (uint32_t)g_wblock;
        if (want > total) want = total;
        g_wpos = want * (uint32_t)g_wblock;
        g_base = want;
    } else {
        uint32_t f = want / (uint32_t)g_spf;
        if (f >= g_nfr) f = g_nfr ? g_nfr - 1 : 0;
        /* two frames before, decoded and dropped: the bit reservoir */
        uint32_t s = f >= 2 ? f - 2 : 0;
        mp3dec_init(&g_dec);
        g_fr = s; g_skip = (int)(f - s); g_pn = g_pi = 0;
        g_base = f * (uint32_t)g_spf;
    }
    int paused = snd_stream_paused();
    snd_stream_start(pull, 0, g_rate, g_ch);
    snd_stream_on_end(ended);
    if (paused) snd_stream_pause(1);
    g_changes++;
}

void player_set_shuffle(int on) { g_shuffle = on ? 1 : 0; g_changes++; }
int  player_shuffle(void) { return g_shuffle; }
void player_set_repeat(int mode) { g_repeat = (mode >= 0 && mode <= 2) ? mode : 0; g_changes++; }
int  player_repeat(void) { return g_repeat; }

int  player_state(void) { return g_state; }
int  player_index(void) { return g_state == PLAYER_STOPPED && g_fmt == FMT_NONE ? (g_qn ? g_cur : -1) : g_cur; }

uint32_t player_len_ms(void)
{
    if (g_fmt == FMT_RADIO) return 0;
    if (g_fmt == FMT_WAV) return (uint32_t)((uint64_t)(g_wbytes / (uint32_t)g_wblock) * 1000u / (uint32_t)g_rate);
    if (g_fmt == FMT_MP3) return (uint32_t)((uint64_t)g_nfr * (uint32_t)g_spf * 1000u / (uint32_t)g_rate);
    return 0;
}

uint32_t player_pos_ms(void)
{
    if (g_fmt == FMT_NONE || !g_rate) return 0;
    uint64_t f = (uint64_t)g_base + snd_stream_frames_out();
    uint64_t ahead = (uint64_t)snd_ahead_ms() * (uint32_t)g_rate / 1000u;
    if (g_state == PLAYER_PLAYING && f > (uint64_t)g_base + ahead) f -= ahead;
    uint32_t ms = (uint32_t)(f * 1000u / (uint32_t)g_rate), len = player_len_ms();
    if (g_fmt == FMT_RADIO) return ms;      /* live: how long it has played */
    return ms > len ? len : ms;
}

const char *player_title(void)  { return g_title; }
const char *player_artist(void) { return g_artist; }
const char *player_album(void)  { return g_album; }
const char *player_format(void) { return g_fmtname; }
const char *player_error(void)  { return g_err; }
uint32_t player_changes(void)   { return g_changes; }

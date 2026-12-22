/* haven_sound.c -- DOOM's sound effects and music on HavenDOS.
 *
 * Copyright (C) 2026 Tech Haven Studios. GPL 2 or later: see LICENSE.
 *
 * EFFECTS: the WAD's 8-bit samples (mostly 11025 Hz), eight channels, each
 * with a volume and a place between left and right.
 *
 * MUSIC: the WAD's songs are MUS scores (notes, no sound), and its GENMIDI
 * lump holds 175 instruments made for the Yamaha OPL2 chip of a 1993 Sound
 * Blaster. So this plays the score on a small software synthesizer that
 * works the way that chip does: a voice is two sine-like oscillators, one
 * bending the phase of the other, each with its own attack, decay, sustain
 * and release.
 *
 * Everything is mixed at 22050 Hz, a little ahead of what is playing. */
#include <haven.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "doomtype.h"
#include "i_sound.h"
#include "sounds.h"
#include "w_wad.h"
#include "z_zone.h"
#include "m_misc.h"

#define RATE  22050
#define AHEAD (RATE / 11)            /* about 90 ms: 3 tics of the game */
#define CHUNK 256

static int g_on;

/* ── effects ─────────────────────────────────────────────────────── */
#define CHANS 16
typedef struct { const byte *s; uint32_t len, at, step; int l, r; } chan_t;   /* at, step: 16.16 */
static chan_t g_ch[CHANS];
static boolean g_prefix;

static void set_place(chan_t *c, int vol, int sep)
{
    c->l = vol * (254 - sep) / 127;                  /* 0..254 */
    c->r = vol * sep / 127;
}
static boolean sfx_init(boolean prefix)
{
    g_prefix = prefix;
    if (!g_on) g_on = hv_audio_open(RATE);
    return g_on != 0;
}
static void sfx_shutdown(void) { if (g_on) hv_audio_close(); g_on = 0; }
static int sfx_lump(sfxinfo_t *s)
{
    char n[9];
    if (s->link) s = s->link;
    M_snprintf(n, sizeof n, g_prefix ? "ds%s" : "%s", s->name);
    return W_GetNumForName(n);
}
static void sfx_params(int ch, int vol, int sep) { if (ch >= 0 && ch < CHANS) set_place(&g_ch[ch], vol, sep); }
static int sfx_start(sfxinfo_t *s, int ch, int vol, int sep)
{
    if (!g_on || ch < 0 || ch >= CHANS) return -1;
    int lump = s->lumpnum, n = W_LumpLength(lump);
    const byte *d = W_CacheLumpNum(lump, PU_STATIC);        /* stays: the mixer reads it */
    chan_t *c = &g_ch[ch];
    if (n < 8 + 32 || d[0] != 3 || d[1] != 0) return -1;
    uint32_t rate = d[2] | d[3] << 8, len = d[4] | d[5] << 8 | (uint32_t)d[6] << 16 | (uint32_t)d[7] << 24;
    if (len > (uint32_t)n - 8 || len <= 48) return -1;
    c->s = d + 8 + 16; c->len = len - 32;                   /* 16 bytes of padding at both ends */
    c->at = 0; c->step = (rate << 16) / RATE;
    set_place(c, vol, sep);
    return ch;
}
static void sfx_stop(int ch) { if (ch >= 0 && ch < CHANS) g_ch[ch].s = 0; }
static boolean sfx_playing(int ch) { return ch >= 0 && ch < CHANS && g_ch[ch].s != 0; }
static void sfx_mix(int *out, int n)
{
    for (int k = 0; k < CHANS; k++) {
        chan_t *c = &g_ch[k];
        for (int i = 0; c->s && i < n; i++) {
            uint32_t p = c->at >> 16, f = c->at & 0xFFFF;
            if (p + 1 >= c->len) { c->s = 0; break; }
            int v = (((int)c->s[p] - 128) * (int)(65536 - f) + ((int)c->s[p + 1] - 128) * (int)f) >> 10;    /* 14 bits */
            out[2 * i] += v * c->l >> 8; out[2 * i + 1] += v * c->r >> 8;
            c->at += c->step;
        }
    }
}

/* ── the synthesizer ─────────────────────────────────────────────── */
typedef struct {                     /* an operator, as GENMIDI stores one */
    byte trem, ad, sr, wave, ksl, level;
} __attribute__((packed)) gop_t;
typedef struct { gop_t mod; byte feedback; gop_t car; byte unused; short offset; } __attribute__((packed)) gvoice_t;
typedef struct { unsigned short flags; byte fine, note; gvoice_t v[2]; } __attribute__((packed)) ginstr_t;
#define F_FIXED  1
#define F_DOUBLE 4

enum { ATTACK, DECAY, SUSTAIN, RELEASE, OFF };
typedef struct {
    uint32_t ph, step;               /* a full turn is 2^32 */
    int   state, wave, hold;
    float att;                       /* attenuation now, in dB: 0 loud, 96 silent */
    float a, d, r, sus, level;       /* per sample: attack factor, decay and release dB */
    float trem;
} op_t;
typedef struct {
    int   used, chan, key, second;
    uint32_t born;
    const gvoice_t *g;
    op_t  m, c;
    int   add, fb;
    float o1, o2;                    /* the modulator's last two, for feedback */
    float base;                      /* the note, before bending */
    float l, r;
} voice_t;
#define VOICES 24
static voice_t g_v[VOICES];
static ginstr_t *g_bank;
static float g_sin[1024], g_db[1024];                   /* a wave; -96..0 dB as a factor */
static uint32_t g_born, g_lfo;

static void synth_init(void)
{
    for (int i = 0; i < 1024; i++) {
        g_sin[i] = (float)sin((i + 0.5) * 2 * M_PI / 1024);
        g_db[i] = (float)pow(10, -(i * 96.0 / 1024) / 20);
    }
}
static float gain(float db) { int i = (int)(db * (1024.0f / 96)); return i >= 1024 ? 0 : g_db[i < 0 ? 0 : i]; }
static float wave(const op_t *o, float bend)             /* bend: in turns */
{
    int i = (int)((o->ph >> 22) + (int)(bend * 1024)) & 1023;
    float v = g_sin[i];
    switch (o->wave & 3) {
    case 1: return v > 0 ? v : 0;
    case 2: return v < 0 ? -v : v;
    case 3: return i & 256 ? 0 : v < 0 ? -v : v;
    default: return v;
    }
}
/* The chip's rates: 4 steps a doubling; at rate 4 an attack takes 2.8 s and
   a decay to silence 39 s. High notes are faster (ksr). */
static void op_start(op_t *o, const gop_t *g, float hz, float extra)
{
    static const float mul[16] = { 0.5f, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 10, 12, 12, 15, 15 };
    static const float ksl_db[4] = { 0, 3, 1.5f, 6 };
    int oct = 0;
    for (float f = hz; f > 48 && oct < 7; f /= 2) oct++;         /* the chip's "block" */
    int ks = g->trem & 0x10 ? oct * 2 : oct / 2;
    int a = g->ad >> 4, d = g->ad & 15, s = g->sr >> 4, r = g->sr & 15;
    o->step = (uint32_t)(hz * mul[g->trem & 15] * (4294967296.0f / RATE));
    o->ph = 0; o->wave = g->wave; o->hold = g->trem & 0x20; o->trem = g->trem & 0x80 ? 1 : 0;
    o->state = ATTACK; o->att = 96;
    o->a = !a ? 0 : a == 15 ? 1 : 1 - (float)exp(-7.0 / (2.826 * RATE / pow(2, (4 * a + ks - 4) / 4.0)));
    o->d = !d ? 0 : (float)(96 / (39.28 * RATE) * pow(2, (4 * d + ks - 4) / 4.0));
    o->r = !r ? 0 : (float)(96 / (39.28 * RATE) * pow(2, (4 * r + ks - 4) / 4.0));
    o->sus = s == 15 ? 93 : s * 3.0f;
    o->level = (g->level & 63) * 0.75f + ksl_db[g->ksl >> 6 & 3] * (oct > 3 ? oct - 3 : 0) + extra;
}
static float op_env(op_t *o)
{
    switch (o->state) {
    case ATTACK:
        o->att -= o->att * o->a;
        if (o->att < 0.2f || o->a >= 1) { o->att = 0; o->state = DECAY; }
        break;
    case DECAY:
        o->att += o->d;
        if (o->att >= o->sus) { o->att = o->sus; o->state = SUSTAIN; }
        break;
    case SUSTAIN:
        if (!o->hold) o->att += o->r;                             /* a plucked sound goes on fading */
        break;
    case RELEASE:
        o->att += o->r;
        break;
    }
    if (o->att >= 96) { o->att = 96; if (o->state != ATTACK) o->state = OFF; }
    return o->att + o->level;
}
static void voice_mix(voice_t *v, int *out, int n)
{
    static const float fbk[8] = { 0, 1 / 32.0f, 1 / 16.0f, 1 / 8.0f, 1 / 4.0f, 1 / 2.0f, 1, 2 };   /* turns, of the mean of two */
    for (int i = 0; i < n; i++) {
        float tr = (v->m.trem || v->c.trem) ? (float)(1 + g_sin[(g_lfo + (uint32_t)i * 13u) >> 6 & 1023]) * 0.5f : 0;    /* 4 Hz or so, 1 dB */
        float mo = wave(&v->m, (v->o1 + v->o2) * 0.5f * fbk[v->fb]) * gain(op_env(&v->m) + tr * v->m.trem);
        v->o2 = v->o1; v->o1 = mo;
        float co = wave(&v->c, v->add ? 0 : mo * 4) * gain(op_env(&v->c) + tr * v->c.trem);
        if (v->add) co += mo;
        v->m.ph += v->m.step; v->c.ph += v->c.step;
        out[2 * i] += (int)(co * v->l); out[2 * i + 1] += (int)(co * v->r);
        if (v->c.state == OFF && (!v->add || v->m.state == OFF)) { v->used = 0; return; }
    }
}

/* ── the score ───────────────────────────────────────────────────── */
typedef struct { const byte *d; int len, start; } song_t;
typedef struct { int instr, vol, expr, pan, last; float bend; } mch_t;
static mch_t g_mc[16];
static song_t *g_song;
static int   g_at, g_loop, g_paused, g_wait, g_musvol = 100;     /* g_wait: samples till the next event, *140 */

static float cut(int v) { return v <= 0 ? 96 : (float)(-40 * log10(v / 127.0)); }     /* dB, for a MIDI volume */
static void place(voice_t *v)
{
    int p = g_mc[v->chan].pan;
    v->l = 5200.0f * (p <= 64 ? 1 : (127 - p) / 63.0f);
    v->r = 5200.0f * (p >= 64 ? 1 : p / 64.0f);
}
static void tune(voice_t *v)
{
    static const float mul[16] = { 0.5f, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 10, 12, 12, 15, 15 };
    float hz = v->base * (float)pow(2, g_mc[v->chan].bend / 12);
    v->m.step = (uint32_t)(hz * mul[v->g->mod.trem & 15] * (4294967296.0f / RATE));
    v->c.step = (uint32_t)(hz * mul[v->g->car.trem & 15] * (4294967296.0f / RATE));
}
static void note_off(int ch, int key)
{
    for (int i = 0; i < VOICES; i++)
        if (g_v[i].used && g_v[i].chan == ch && (key < 0 || g_v[i].key == key)) { g_v[i].m.state = g_v[i].m.state == OFF ? OFF : RELEASE; g_v[i].c.state = RELEASE; }
}
static void note_on(int ch, int key, int vel)
{
    const ginstr_t *in = &g_bank[ch == 15 ? 128 + (key < 35 ? 35 : key > 81 ? 81 : key) - 35 : g_mc[ch].instr & 127];
    for (int k = 0; k < (in->flags & F_DOUBLE ? 2 : 1); k++) {
        voice_t *v = 0;
        for (int i = 0; i < VOICES && !v; i++) if (!g_v[i].used) v = &g_v[i];
        if (!v) {                                        /* the oldest one goes, fading ones first */
            for (int i = 0; i < VOICES; i++)
                if (!v || (g_v[i].c.state == RELEASE) > (v->c.state == RELEASE)
                    || ((g_v[i].c.state == RELEASE) == (v->c.state == RELEASE) && g_v[i].born < v->born)) v = &g_v[i];
        }
        memset(v, 0, sizeof *v);
        v->used = 1; v->chan = ch; v->key = key; v->second = k; v->born = ++g_born;
        v->g = &in->v[k];
        float note = (float)((in->flags & F_FIXED ? in->note : key) + v->g->offset);
        while (note < 0) note += 12;
        while (note > 95) note -= 12;
        v->base = 16.3516f * (float)pow(2, (note + (k ? (in->fine / 2 - 64) / 32.0 : 0)) / 12);
        float quiet = cut(vel) / 2 + cut(g_mc[ch].vol) / 2;
        v->add = v->g->feedback & 1; v->fb = v->g->feedback >> 1 & 7;
        op_start(&v->m, &v->g->mod, v->base, v->add ? quiet : 0);
        op_start(&v->c, &v->g->car, v->base, quiet);
        tune(v); place(v);
    }
}
static void restart(void)
{
    memset(g_v, 0, sizeof g_v);
    for (int i = 0; i < 16; i++) { g_mc[i].instr = 0; g_mc[i].vol = 100; g_mc[i].expr = 127; g_mc[i].pan = 64; g_mc[i].last = 100; g_mc[i].bend = 0; }
    g_at = g_song->start; g_wait = 0;
}
/* everything that happens now; sets g_wait to when the next is */
static void events(void)
{
    const byte *d = g_song->d;
    for (int guard = 0; guard < 4096; guard++) {
        if (g_at >= g_song->len) break;
        int e = d[g_at++], ch = e & 15, x;
#define NEXT (g_at < g_song->len ? d[g_at++] : 0)
        switch (e >> 4 & 7) {
        case 0: note_off(ch, NEXT & 127); break;
        case 1:
            x = NEXT;
            if (x & 128) g_mc[ch].last = NEXT & 127;
            note_on(ch, x & 127, g_mc[ch].last);
            break;
        case 2:
            g_mc[ch].bend = (float)(NEXT - 128) / 64;
            for (int i = 0; i < VOICES; i++) if (g_v[i].used && g_v[i].chan == ch) tune(&g_v[i]);
            break;
        case 3:
            x = NEXT & 127;
            if (x == 10 || x == 11 || x == 14) note_off(ch, -1);
            break;
        case 4: {
            int c = NEXT & 127, v = NEXT & 127;
            if (c == 0) g_mc[ch].instr = v;
            if (c == 3) g_mc[ch].vol = v;
            if (c == 4) { g_mc[ch].pan = v; for (int i = 0; i < VOICES; i++) if (g_v[i].used && g_v[i].chan == ch) place(&g_v[i]); }
            break;
        }
        case 6:                                          /* the end */
            if (!g_loop) { g_song = 0; return; }
            { voice_t keep[VOICES]; memcpy(keep, g_v, sizeof keep); restart(); memcpy(g_v, keep, sizeof keep); note_off(0, -1); }
            for (int i = 1; i < 16; i++) note_off(i, -1);
            g_wait = RATE;                               /* 1/140 s, so an empty song cannot spin */
            return;
        default: break;
        }
        if (e & 128) {
            int t = 0;
            do { x = NEXT; t = t << 7 | (x & 127); } while (x & 128);
            g_wait += t * RATE;                          /* a tick is 1/140 s */
            if (g_wait > 0) return;
        }
    }
    g_song = 0;
}
static void music_mix(int *out, int n)
{
    static int m[CHUNK * 2];
    memset(m, 0, sizeof(int) * 2 * (size_t)n);
    for (int at = 0; at < n;) {
        if (g_song && !g_paused && g_wait <= 0) events();
        int k = n - at;
        if (g_song && !g_paused && k > (g_wait + 139) / 140) k = (g_wait + 139) / 140;
        if (k < 1) k = 1;
        if (!g_paused) for (int i = 0; i < VOICES; i++) if (g_v[i].used) voice_mix(&g_v[i], m + 2 * at, k);
        if (!g_paused) g_wait -= k * 140;
        g_lfo += (uint32_t)k * 13u;
        at += k;
    }
    for (int i = 0; i < 2 * n; i++) out[i] += m[i] * g_musvol >> 7;
}

static boolean mus_init(void)
{
    if (!g_on) g_on = hv_audio_open(RATE);
    int l = W_CheckNumForName("GENMIDI");
    if (!g_on || l < 0 || W_LumpLength(l) < 8 + 175 * (int)sizeof(ginstr_t)) return false;
    g_bank = (ginstr_t *)((byte *)W_CacheLumpNum(l, PU_STATIC) + 8);
    synth_init();
    return true;
}
static void mus_shutdown(void) { g_song = 0; }
static void mus_volume(int v) { g_musvol = v; }
static void mus_pause(void) { g_paused = 1; }
static void mus_resume(void) { g_paused = 0; }
static void *mus_register(void *data, int len)
{
    const byte *d = data;
    if (!g_bank || len < 16 || memcmp(d, "MUS\x1a", 4)) return 0;
    song_t *s = malloc(sizeof *s);
    s->d = d; s->start = d[6] | d[7] << 8; s->len = s->start + (d[4] | d[5] << 8);
    if (s->len > len) s->len = len;
    return s;
}
static void mus_unregister(void *h) { if (g_song == h) g_song = 0; free(h); }
static void mus_play(void *h, boolean loop) { if (!h) return; g_song = h; g_loop = loop; g_paused = 0; restart(); }
static void mus_stop(void) { g_song = 0; memset(g_v, 0, sizeof g_v); }
static boolean mus_playing(void) { return g_song != 0; }

/* Called every frame and before every sleep */
void haven_mix(void)
{
    if (!g_on) return;
    while (hv_audio_queued() < AHEAD) {
        static int mix[CHUNK * 2];
        static int16_t o[CHUNK * 2];
        memset(mix, 0, sizeof mix);
        sfx_mix(mix, CHUNK);
        music_mix(mix, CHUNK);
        for (int i = 0; i < CHUNK * 2; i++) {
            /* half and rectified sines are not centred on zero: take out what
               does not move, as the capacitor at a sound card's output does */
            static int mid[2];                       /* 20.12 */
            int v = mix[i] - (mid[i & 1] >> 12);
            mid[i & 1] += v * 16;                    /* 1/256 a sample: 14 Hz */
            o[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
        if (hv_audio_write(o, CHUNK) < CHUNK) break;
    }
}
static void nothing(void) { }
static void cache_none(sfxinfo_t *s, int n) { (void)s; (void)n; }

static snddevice_t g_dev[] = { SNDDEVICE_SB, SNDDEVICE_ADLIB, SNDDEVICE_PAS, SNDDEVICE_GUS, SNDDEVICE_WAVEBLASTER, SNDDEVICE_SOUNDCANVAS, SNDDEVICE_AWE32 };
sound_module_t DG_sound_module = { g_dev, 7, sfx_init, sfx_shutdown, sfx_lump, haven_mix, sfx_params, sfx_start, sfx_stop, sfx_playing, cache_none };
music_module_t DG_music_module = { g_dev, 7, mus_init, mus_shutdown, mus_volume, mus_pause, mus_resume, mus_register, mus_unregister, mus_play, mus_stop, mus_playing, nothing };
int use_libsamplerate = 0;
float libsamplerate_scale = 0.65f;

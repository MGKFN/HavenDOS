/* tests/test_hda.c -- the HD Audio codec walk (drivers/hda.c), v0.9.17.

   Runs the driver's own graph walk against simulated codecs that answer
   verbs from a table of widgets:

     - QEMU's hda-duplex: one DAC wired straight to one line-out pin;
     - a Realtek-shaped laptop codec (an ALC269-style layout): speaker
       and headphone pins reaching the DAC through a mixer, a digital
       converter that must not be chosen, a mic pin that must not be
       driven, an unconnected pin that must be skipped, and a headphone
       jack with presence detect.

   What is checked is what the hardware would be told: the paths found,
   the pin controls, EAPD, amp settings, the converter format and stream,
   and that headphones in a jack turn the speaker off. */
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#define HDA_HOST_TEST
#define IO_H
#include "../drivers/hda.c"

static int total, fails;
static void ck(const char *what, int cond, const char *detail)
{
    total++;
    if (cond) printf("  ok    %s\n", what);
    else { fails++; printf("  FAIL  %s\n          %s\n", what, detail ? detail : ""); }
}
static void head(const char *t) { printf("\n%s\n", t); }

/* ── a simulated codec ─────────────────────────────────────────────── */
typedef struct {
    int      nid;
    uint32_t caps, pincaps, config, outamp, inamp;
    int      nconn;
    int      conn[8];
    /* state the driver sets */
    uint32_t pinctl, eapd, power, fmt, stream, sel;
    uint32_t amp_out, amp_in[8];
    int      present;
} sim_w_t;

typedef struct {
    uint32_t vendor;
    int      afg, first, n;
    sim_w_t  w[24];
    int      verbs;
} sim_t;

static sim_w_t *sw(sim_t *s, int nid)
{
    for (int i = 0; i < s->n; i++) if (s->w[i].nid == nid) return &s->w[i];
    return 0;
}

static uint32_t sim_verb(hda_codec_t *c, int nid, uint32_t verb, uint32_t pl)
{
    sim_t *s = (sim_t *)c->user;
    s->verbs++;
    if (verb == 0xF00) {                         /* GET_PARAMETER */
        if (nid == 0) {
            if (pl == 0x00) return s->vendor;
            if (pl == 0x04) return ((uint32_t)s->afg << 16) | 1u;
            return 0;
        }
        if (nid == s->afg) {
            if (pl == 0x05) return 1;            /* audio function group */
            if (pl == 0x04) {                    /* a range: gaps answer nothing */
                int top = s->first;
                for (int i = 0; i < s->n; i++) if (s->w[i].nid > top) top = s->w[i].nid;
                return ((uint32_t)s->first << 16) | (uint32_t)(top - s->first + 1);
            }
            if (pl == 0x12) return 0x00057F3Fu;  /* default out amp */
            if (pl == 0x0D) return 0;
            return 0;
        }
        sim_w_t *w = sw(s, nid);
        if (!w) return HDA_NORESP;
        switch (pl) {
        case 0x09: return w->caps;
        case 0x0C: return w->pincaps;
        case 0x0E: return (uint32_t)w->nconn;
        case 0x12: return w->outamp;
        case 0x0D: return w->inamp;
        }
        return 0;
    }
    sim_w_t *w = sw(s, nid);
    if (!w) return HDA_NORESP;
    switch (verb) {
    case 0xF02: {                                /* connection list, 4 a word */
        uint32_t r = 0;
        for (int j = 0; j < 4 && (int)pl + j < w->nconn; j++)
            r |= (uint32_t)w->conn[pl + j] << (8 * j);
        return r;
    }
    case 0xF1C: return w->config;
    case 0x707: w->pinctl = pl; return 0;
    case 0x70C: w->eapd = pl; return 0;
    case 0x705: w->power = pl; return 0;
    case 0x706: w->stream = pl; return 0;
    case 0x701: w->sel = pl; return 0;
    case 0x2:   w->fmt = pl; return 0;
    case 0x3:
        if (pl & 0x8000u) w->amp_out = pl;
        if (pl & 0x4000u) w->amp_in[(pl >> 8) & 7] = pl;
        return 0;
    case 0xF09: return w->present ? 0x80000000u : 0;
    }
    return 0;
}

/* widget caps: type in 23:20, bit 8 conn list, bit 2 out amp, bit 1 in
   amp, bit 3 amp override, bit 9 digital, bit 10 power control */
#define WC(type, conn, oamp, iamp, dig) \
    (((uint32_t)(type) << 20) | ((conn) ? (1u << 8) : 0) | ((oamp) ? (1u << 2) | (1u << 3) : 0) | \
     ((iamp) ? (1u << 1) | (1u << 3) : 0) | ((dig) ? (1u << 9) : 0) | (1u << 10))
/* pin config: connectivity 31:30, device 23:20, assoc 7:4, seq 3:0 */
#define PC(conn, dev, assoc, seq) \
    (((uint32_t)(conn) << 30) | ((uint32_t)(dev) << 20) | ((uint32_t)(assoc) << 4) | (uint32_t)(seq))
#define PIN_OUT   (1u << 4)
#define PIN_IN    (1u << 5)
#define PIN_HP    (1u << 3)
#define PIN_SENSE (1u << 2)
#define PIN_EAPD  (1u << 16)

static void add(sim_t *s, int nid, uint32_t caps, uint32_t pincaps, uint32_t config,
                int nconn, const int *conn)
{
    sim_w_t *w = &s->w[s->n++];
    memset(w, 0, sizeof *w);
    w->nid = nid; w->caps = caps; w->pincaps = pincaps; w->config = config;
    w->outamp = 0x00057F3Fu;     /* 0x3F steps... offset 0x3F: 0 dB at the top */
    w->inamp = 0x00270300u;      /* offset 0 */
    w->nconn = nconn;
    for (int i = 0; i < nconn; i++) w->conn[i] = conn[i];
}

static hda_codec_t g_c;

static void attach(sim_t *s)
{
    memset(&g_c, 0, sizeof g_c);
    g_c.verb = sim_verb;
    g_c.user = s;
}

static const hda_pin_t *pin_of(int nid)
{
    for (int i = 0; i < g_c.npins; i++) if (g_c.pins[i].nid == nid) return &g_c.pins[i];
    return 0;
}

int main(void)
{
    static sim_t q, r;
    char d[160];

    printf("HD Audio codec walk\n");
    printf("===================\n");

    /* ── QEMU hda-duplex: DAC 2 -> line-out pin 3 (+ an ADC and a mic) */
    head("QEMU's codec: one DAC straight to one output pin");
    memset(&q, 0, sizeof q);
    q.vendor = 0x1AF40022u; q.afg = 1; q.first = 2;
    { int c3[] = { 2 }, c4[] = { 5 };
      add(&q, 2, WC(HDA_W_OUT, 0, 1, 0, 0), 0, 0, 0, 0);
      add(&q, 3, WC(HDA_W_PIN, 1, 0, 0, 0), PIN_OUT, PC(0, 0, 1, 0), 1, c3);
      add(&q, 4, WC(HDA_W_IN, 1, 0, 1, 0), 0, 0, 1, c4);
      add(&q, 5, WC(HDA_W_PIN, 0, 0, 0, 0), PIN_IN, PC(0, 8, 2, 0), 0, 0); }
    attach(&q);
    ck("the audio function group is found", hda_codec_scan(&g_c) == 0 && g_c.afg == 1, "");
    ck("all four widgets are read", g_c.nw == 4, "");
    snprintf(d, sizeof d, "%d pins", g_c.npins);
    ck("one output pin: the line in is not driven", g_c.npins == 1 && g_c.pins[0].nid == 3, d);
    ck("its path is pin 3 -> DAC 2", g_c.pins[0].len == 2 && g_c.pins[0].path[0] == 3 &&
                                     g_c.pins[0].path[1] == 2, "");
    hda_path_enable(&g_c, &g_c.pins[0], 1, 0x0011);
    ck("the pin is set to drive (0x40)", sw(&q, 3)->pinctl == 0x40, "");
    ck("the DAC gets 48 kHz 16-bit stereo (0x0011)", sw(&q, 2)->fmt == 0x0011, "");
    ck("and stream 1, channel 0 (0x10)", sw(&q, 2)->stream == 0x10, "");
    ck("the DAC's output amp is unmuted at 0 dB", (sw(&q, 2)->amp_out & 0x80u) == 0 &&
                                                  (sw(&q, 2)->amp_out & 0x7Fu) == 0x3F &&
                                                  (sw(&q, 2)->amp_out & 0xB000u) == 0xB000u, "");

    /* ── a Realtek-shaped laptop codec ─────────────────────────────── */
    head("a laptop codec: speaker and headphones through mixers");
    memset(&r, 0, sizeof r);
    r.vendor = 0x10EC0269u; r.afg = 1; r.first = 2;
    { int c0c[] = { 2, 0x0B }, c0d[] = { 3, 0x0B }, c14[] = { 0x0C, 0x0D },
          c21[] = { 0x0C, 0x0D }, c1e[] = { 6 }, c17[] = { 0x0C };
      add(&r, 2,    WC(HDA_W_OUT, 0, 1, 0, 0), 0, 0, 0, 0);           /* DAC */
      add(&r, 3,    WC(HDA_W_OUT, 0, 1, 0, 0), 0, 0, 0, 0);           /* DAC */
      add(&r, 6,    WC(HDA_W_OUT, 0, 0, 0, 1), 0, 0, 0, 0);           /* S/PDIF converter */
      add(&r, 0x0B, WC(HDA_W_MIXER, 0, 0, 1, 0), 0, 0, 0, 0);         /* loopback mixer */
      add(&r, 0x0C, WC(HDA_W_MIXER, 1, 0, 1, 0), 0, 0, 2, c0c);
      add(&r, 0x0D, WC(HDA_W_MIXER, 1, 0, 1, 0), 0, 0, 2, c0d);
      add(&r, 0x14, WC(HDA_W_PIN, 1, 1, 0, 0), PIN_OUT | PIN_EAPD,
          PC(2, 1, 1, 0), 2, c14);                                    /* internal speaker */
      add(&r, 0x17, WC(HDA_W_PIN, 1, 1, 0, 0), PIN_OUT, PC(1, 1, 1, 1), 1, c17);   /* not connected */
      add(&r, 0x18, WC(HDA_W_PIN, 0, 0, 0, 0), PIN_IN, PC(0, 10, 3, 0), 0, 0);      /* mic jack */
      add(&r, 0x1E, WC(HDA_W_PIN, 1, 1, 0, 1), PIN_OUT, PC(0, 4, 4, 0), 1, c1e);    /* S/PDIF */
      add(&r, 0x21, WC(HDA_W_PIN, 1, 1, 0, 0), PIN_OUT | PIN_HP | PIN_SENSE,
          PC(0, 2, 2, 0), 2, c21); }                                  /* headphone jack */
    attach(&r);
    ck("the codec scans", hda_codec_scan(&g_c) == 0, "");
    snprintf(d, sizeof d, "%d pins", g_c.npins);
    ck("two output pins: speaker and headphones", g_c.npins == 2 && pin_of(0x14) && pin_of(0x21), d);
    ck("the unconnected pin 0x17 is skipped", !pin_of(0x17), "");
    ck("the S/PDIF pin and the mic are not driven", !pin_of(0x1E) && !pin_of(0x18), "");
    { const hda_pin_t *p = pin_of(0x14);
      snprintf(d, sizeof d, "len %d: %x %x %x", p ? p->len : 0, p ? p->path[0] : 0,
               p ? p->path[1] : 0, p ? p->path[2] : 0);
      ck("speaker: 0x14 -> mixer 0x0C -> DAC 2", p && p->len == 3 && p->path[1] == 0x0C &&
                                                  p->path[2] == 2, d);
      ck("... the speaker is a built-in pin (no jack)", p && !p->jack && p->dev == 1, ""); }
    { const hda_pin_t *p = pin_of(0x21);
      ck("headphones: a jack that can sense", p && p->jack && p->sense && p->dev == 2, "");
      ck("... and it reaches a DAC through a mixer", p && p->len == 3 &&
                                                     (p->path[2] == 2 || p->path[2] == 3), ""); }
    for (int i = 0; i < g_c.npins; i++) hda_path_enable(&g_c, &g_c.pins[i], 1, 0x0011);
    ck("the speaker pin drives (0x40) with EAPD on", sw(&r, 0x14)->pinctl == 0x40 &&
                                                     sw(&r, 0x14)->eapd == 0x02, "");
    ck("the headphone pin drives with its amp (0xC0)", sw(&r, 0x21)->pinctl == 0xC0, "");
    ck("the pin selects the mixer it was routed through (index 0)", sw(&r, 0x14)->sel == 0, "");
    ck("the mixer's input from the DAC is unmuted (index 0)",
       (sw(&r, 0x0C)->amp_in[0] & 0x7000u) == 0x7000u && !(sw(&r, 0x0C)->amp_in[0] & 0x80u), "");
    ck("the S/PDIF converter is left alone", sw(&r, 6)->fmt == 0 && sw(&r, 6)->stream == 0, "");
    ck("the DAC gets the format and stream", sw(&r, 2)->fmt == 0x0011 && sw(&r, 2)->stream == 0x10, "");

    head("the headphone jack");
    ck("nothing in the jack reads as no headphones", hda_hp_present(&g_c) == 0, "");
    sw(&r, 0x21)->present = 1;
    ck("headphones in read as present", hda_hp_present(&g_c) == 1, "");
    hda_route(&g_c, 1);
    ck("... and the speaker goes quiet (pin off, EAPD off)", sw(&r, 0x14)->pinctl == 0 &&
                                                            sw(&r, 0x14)->eapd == 0, "");
    ck("... while the headphones keep playing", sw(&r, 0x21)->pinctl == 0xC0, "");
    sw(&r, 0x21)->present = 0;
    hda_route(&g_c, 0);
    ck("headphones out: the speaker comes back", sw(&r, 0x14)->pinctl == 0x40 &&
                                                 sw(&r, 0x14)->eapd == 0x02, "");

    head("verbs and connection lists");
    ck("a 12-bit verb word: codec 0, node 0x14, SET_PIN_CTL 0x40",
       hda_verb_word(0, 0x14, 0x707, 0x40) == 0x01470740u, "");
    ck("a 4-bit verb word: codec 2, node 3, SET_FORMAT 0x0011",
       hda_verb_word(2, 3, 0x2, 0x0011) == 0x20320011u, "");
    { uint8_t out[8]; int n = hda_conn_list(&g_c, 0x0C, out, 8);
      ck("a connection list reads back in order", n == 2 && out[0] == 2 && out[1] == 0x0B, ""); }
    ck("a dead node answers nothing and is not walked", hda_conn_list(&g_c, 0x70, (uint8_t[4]){0}, 4) == 0, "");

    printf("\n%d/%d passed\n", total - fails, total);
    return fails ? 1 : 0;
}

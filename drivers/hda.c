/* ════════════════════════════════════════════════════════════════════
   drivers/hda.c -- Intel High Definition Audio, v0.9.17.

   WHAT THIS DRIVES

   The HP's sound is an Alder Lake HD Audio controller, 8086:51C8, with
   an analog codec on its link (a Realtek ALC2xx on HP laptops of that
   age) driving the speakers and the headphone jack. QEMU's `intel-hda`
   with `hda-output` or `hda-duplex` is the same programming model, and
   is how this was brought up.

   The 51C8 says class 04/01, not 04/03: on these machines the firmware
   offers the controller to an audio DSP driver (SOF). The HD Audio
   registers are still all there and drive the analog codec the old
   way -- that is what Linux does with snd_intel_dspcfg.dsp_driver=1.
   What the DSP alone can reach, the laptop's digital microphones, this
   does not.

   THE PARTS

     controller   reset, CORB/RIRB (the command and response rings), one
                  output stream with a buffer descriptor list over the
                  mixer's ring (include/sound.h)
     codec        the widget graph: every output pin's default config
                  says what it is (speaker, headphone, line out); a
                  search through the connection lists finds the shortest
                  path from each pin to a DAC; every hop is powered,
                  unmuted at 0 dB and selected. Both the speaker and the
                  headphone paths are set up; jack sense (2x a second)
                  turns the speaker pin off while headphones are in.

   The graph walk is in plain functions over a verb() callback, so
   tests/test_hda.c runs it against simulated codecs: QEMU's, and a
   Realtek-shaped one with mixers, selectors and a headphone jack.

   Polled throughout. No interrupt is enabled (INTCTL 0).
   ════════════════════════════════════════════════════════════════════ */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/hda.h"

#ifndef HDA_HOST_TEST
#include "../include/pci.h"
#include "../include/klog.h"
#include "../include/highfb.h"
#include "../include/mmio.h"
#include "../include/sound.h"
extern void sleep_ms(uint32_t ms);
extern uint32_t get_ticks(void);
#endif

/* ── codec side: verbs and the graph walk (host-testable) ────────── */

#define V_GET_PARAM     0xF00
#define V_GET_CONN_SEL  0xF01
#define V_SET_CONN_SEL  0x701
#define V_GET_CONN_LIST 0xF02
#define V_SET_POWER     0x705
#define V_SET_STREAM    0x706
#define V_GET_PIN_CTL   0xF07
#define V_SET_PIN_CTL   0x707
#define V_PIN_SENSE     0xF09
#define V_SET_EAPD      0x70C
#define V_GET_EAPD      0xF0C
#define V_GET_CFG       0xF1C
#define V_SET_FMT       0x2      /* 4-bit verbs, 16-bit payload */
#define V_SET_AMP       0x3

#define P_VENDOR        0x00
#define P_SUBNODES      0x04
#define P_FG_TYPE       0x05
#define P_WCAPS         0x09
#define P_PCM           0x0A
#define P_PINCAPS       0x0C
#define P_INAMP         0x0D
#define P_CONNLEN       0x0E
#define P_OUTAMP        0x12

uint32_t hda_verb_word(int cad, int nid, uint32_t verb, uint32_t payload)
{
    if (verb <= 0xF)    /* a 4-bit verb with a 16-bit payload */
        return ((uint32_t)cad << 28) | ((uint32_t)nid << 20) | (verb << 16) | (payload & 0xFFFF);
    return ((uint32_t)cad << 28) | ((uint32_t)nid << 20) | ((verb & 0xFFF) << 8) | (payload & 0xFF);
}

static uint32_t param(hda_codec_t *c, int nid, int p) { return c->verb(c, nid, V_GET_PARAM, (uint32_t)p); }

/* the connection list of a widget, as node ids; returns how many */
int hda_conn_list(hda_codec_t *c, int nid, uint8_t *out, int cap)
{
    uint32_t len = param(c, nid, P_CONNLEN);
    if (len == HDA_NORESP) return 0;
    int lng = (len >> 7) & 1, n = (int)(len & 0x7F), k = 0;
    int per = lng ? 2 : 4, bits = lng ? 16 : 8;
    int prev = -1;
    for (int i = 0; i < n && k < cap; i += per) {
        uint32_t r = c->verb(c, nid, V_GET_CONN_LIST, (uint32_t)i);
        if (r == HDA_NORESP) break;
        for (int j = 0; j < per && i + j < n && k < cap; j++) {
            uint32_t e = (r >> (j * bits)) & (lng ? 0xFFFF : 0xFF);
            int range = (int)(e >> (bits - 1)) & 1;
            int id = (int)(e & (lng ? 0x7FFF : 0x7F));
            if (range && prev >= 0) {                  /* prev..id */
                for (int x = prev + 1; x <= id && k < cap; x++) out[k++] = (uint8_t)x;
            } else out[k++] = (uint8_t)id;
            prev = id;
        }
    }
    return k;
}

static int wtype(hda_codec_t *c, int nid)
{
    for (int i = 0; i < c->nw; i++) if (c->w[i].nid == nid) return c->w[i].type;
    return -1;
}
static hda_widget_t *wget(hda_codec_t *c, int nid)
{
    for (int i = 0; i < c->nw; i++) if (c->w[i].nid == nid) return &c->w[i];
    return 0;
}

/* Breadth-first from a pin toward a DAC through mixers and selectors.
   Writes the path pin..dac into path[] (with the connection index used
   at each hop in idx[]) and returns its length, or 0. */
int hda_find_path(hda_codec_t *c, int pin, uint8_t *path, uint8_t *idx, int cap)
{
    enum { MAXQ = 64 };
    uint8_t q[MAXQ], from[256], via[256], seen[256];
    memset(seen, 0, sizeof seen);
    int qh = 0, qt = 0;
    q[qt++] = (uint8_t)pin; seen[pin] = 1; from[pin] = 0; via[pin] = 0;
    int found = -1;
    while (qh < qt && found < 0) {
        int n = q[qh++];
        hda_widget_t *w = wget(c, n);
        if (!w) continue;
        for (int i = 0; i < w->nconn; i++) {
            int m = w->conn[i];
            if (seen[m]) continue;
            int t = wtype(c, m);
            if (t == HDA_W_OUT) {
                hda_widget_t *dw = wget(c, m);
                if (dw && dw->digital) continue;       /* an S/PDIF or HDMI converter */
                seen[m] = 1; from[m] = (uint8_t)n; via[m] = (uint8_t)i; found = m; break;
            }
            if ((t == HDA_W_MIXER || t == HDA_W_SELECTOR) && qt < MAXQ) {
                seen[m] = 1; from[m] = (uint8_t)n; via[m] = (uint8_t)i; q[qt++] = (uint8_t)m;
            }
        }
    }
    if (found < 0) return 0;
    /* walk back dac -> pin, then reverse */
    uint8_t tmp[16], tix[16]; int k = 0;
    for (int n = found; k < 16; n = from[n]) {
        tmp[k] = (uint8_t)n; tix[k] = 0; k++;
        if (n == pin) break;
    }
    if (k > cap) return 0;
    /* idx at a node = which of ITS connections leads to the next node */
    for (int i = 0; i < k; i++) {
        path[i] = tmp[k - 1 - i];
        idx[i] = (i + 1 < k) ? via[tmp[k - 2 - i]] : 0;
    }
    (void)tix;
    return k;
}

static const char *const s_dev[16] = {
    "line out", "speaker", "headphones", "CD", "S/PDIF out", "digital out", "modem line",
    "modem handset", "line in", "aux", "mic", "telephony", "S/PDIF in", "digital in", "reserved", "other" };
const char *hda_device_name(int d) { return s_dev[d & 15]; }

/* Read the function group and every widget under it. 0 = an audio
   function group was found. */
int hda_codec_scan(hda_codec_t *c)
{
    c->nw = 0; c->afg = 0; c->npins = 0;
    c->vendor = param(c, 0, P_VENDOR);
    if (c->vendor == HDA_NORESP) return -1;
    uint32_t sub = param(c, 0, P_SUBNODES);
    int start = (int)(sub >> 16) & 0xFF, cnt = (int)sub & 0xFF;
    for (int f = start; f < start + cnt; f++) {
        if ((param(c, f, P_FG_TYPE) & 0xFF) == 1) { c->afg = f; break; }
    }
    if (!c->afg) return -2;
    sub = param(c, c->afg, P_SUBNODES);
    start = (int)(sub >> 16) & 0xFF; cnt = (int)sub & 0xFF;
    for (int n = start; n < start + cnt && c->nw < HDA_MAX_W; n++) {
        hda_widget_t *w = &c->w[c->nw];
        memset(w, 0, sizeof *w);
        w->nid = (uint8_t)n;
        w->caps = param(c, n, P_WCAPS);
        if (w->caps == HDA_NORESP) continue;
        w->type = (uint8_t)((w->caps >> 20) & 0xF);
        w->digital = (w->caps >> 9) & 1;
        if (w->caps & (1u << 8)) w->nconn = (uint8_t)hda_conn_list(c, n, w->conn, HDA_MAX_CONN);
        if (w->type == HDA_W_PIN) {
            w->pincaps = param(c, n, P_PINCAPS);
            w->config = c->verb(c, n, V_GET_CFG, 0);
        }
        w->outamp = (w->caps & (1u << 3)) ? param(c, n, P_OUTAMP) : param(c, c->afg, P_OUTAMP);
        w->inamp  = (w->caps & (1u << 3)) ? param(c, n, P_INAMP)  : param(c, c->afg, P_INAMP);
        c->nw++;
    }
    /* the output pins worth driving: output-capable, connected, analog */
    for (int i = 0; i < c->nw && c->npins < HDA_MAX_PINS; i++) {
        hda_widget_t *w = &c->w[i];
        if (w->type != HDA_W_PIN || w->digital) continue;
        if (!(w->pincaps & (1u << 4))) continue;              /* not output capable */
        int conn = (int)(w->config >> 30) & 3, dev = (int)(w->config >> 20) & 0xF;
        if (conn == 1) continue;                               /* nothing connected */
        if (dev != 0 && dev != 1 && dev != 2) continue;        /* line out, speaker, HP */
        hda_pin_t *p = &c->pins[c->npins];
        memset(p, 0, sizeof *p);
        p->nid = w->nid; p->dev = (uint8_t)dev;
        p->jack = (conn == 0 || conn == 3);
        p->sense = (w->pincaps >> 2) & 1;
        p->assoc = (uint8_t)((w->config >> 4) & 0xF);
        p->seq = (uint8_t)(w->config & 0xF);
        p->len = (uint8_t)hda_find_path(c, w->nid, p->path, p->idx, HDA_MAX_PATH);
        if (p->len) c->npins++;
    }
    return 0;
}

/* the 0 dB step of an amp (its offset), or the top if it has no 0 dB */
static uint32_t amp_0db(uint32_t ampcaps)
{
    uint32_t off = ampcaps & 0x7F, steps = (ampcaps >> 8) & 0x7F;
    return off <= steps ? off : steps;
}

/* power, unmute and select every hop of one pin's path */
void hda_path_enable(hda_codec_t *c, const hda_pin_t *p, int stream, uint32_t fmt)
{
    for (int i = 0; i < p->len; i++) {
        int n = p->path[i];
        hda_widget_t *w = wget(c, n);
        if (!w) continue;
        if (w->caps & (1u << 10)) c->verb(c, n, V_SET_POWER, 0);      /* D0 */
        if (w->caps & (1u << 2))                                       /* out amp */
            c->verb(c, n, V_SET_AMP, 0xB000u | amp_0db(w->outamp));
        if (i + 1 < p->len) {
            /* the hop to the next node: selected, and its input amp open */
            if (w->type != HDA_W_MIXER && w->nconn > 1) c->verb(c, n, V_SET_CONN_SEL, p->idx[i]);
            if ((w->caps & (1u << 1)) && w->type != HDA_W_PIN)
                c->verb(c, n, V_SET_AMP, 0x7000u | ((uint32_t)p->idx[i] << 8) | amp_0db(w->inamp));
        }
        if (w->type == HDA_W_PIN) {
            uint32_t ctl = 0x40;                                       /* out enable */
            if (p->dev == 2 && (w->pincaps & (1u << 3))) ctl |= 0x80;  /* HP amp */
            c->verb(c, n, V_SET_PIN_CTL, ctl);
            if (w->pincaps & (1u << 16)) c->verb(c, n, V_SET_EAPD, 0x02);
        }
        if (w->type == HDA_W_OUT) {
            c->verb(c, n, V_SET_FMT, fmt);
            c->verb(c, n, V_SET_STREAM, (uint32_t)(stream << 4));      /* channel 0 */
        }
    }
}

/* 1 if headphones are in a jack that says so */
int hda_hp_present(hda_codec_t *c)
{
    for (int i = 0; i < c->npins; i++) {
        const hda_pin_t *p = &c->pins[i];
        if (p->dev != 2 || !p->sense) continue;
        uint32_t r = c->verb(c, p->nid, V_PIN_SENSE, 0);
        if (r != HDA_NORESP && (r & 0x80000000u)) return 1;
    }
    return 0;
}

/* speakers off while headphones are in, on when they come out */
void hda_route(hda_codec_t *c, int hp_in)
{
    for (int i = 0; i < c->npins; i++) {
        const hda_pin_t *p = &c->pins[i];
        hda_widget_t *w = wget(c, p->nid);
        if (!w) continue;
        if (p->dev == 1 || (p->dev == 0 && !p->jack)) {
            c->verb(c, p->nid, V_SET_PIN_CTL, hp_in ? 0 : 0x40);
            if (w->pincaps & (1u << 16)) c->verb(c, p->nid, V_SET_EAPD, hp_in ? 0 : 0x02);
        }
    }
}

#ifndef HDA_HOST_TEST
/* ════════════════════ the controller ════════════════════════════ */

#define GCAP      0x00
#define GCTL      0x08
#define STATESTS  0x0E
#define INTCTL    0x20
#define CORBLBASE 0x40
#define CORBUBASE 0x44
#define CORBWP    0x48
#define CORBRP    0x4A
#define CORBCTL   0x4C
#define CORBSIZE  0x4E
#define RIRBLBASE 0x50
#define RIRBUBASE 0x54
#define RIRBWP    0x58
#define RINTCNT   0x5A
#define RIRBCTL   0x5C
#define RIRBSTS   0x5D
#define RIRBSIZE  0x5E
#define ICOI      0x60
#define ICII      0x64
#define ICIS      0x68
#define SD_CTL    0x00
#define SD_STS    0x03
#define SD_LPIB   0x04
#define SD_CBL    0x08
#define SD_LVI    0x0C
#define SD_FMT    0x12
#define SD_BDPL   0x18
#define SD_BDPU   0x1C

#define RING_BYTES  (48000u * 4u)            /* one second */
#define BDL_N       4

static uint32_t g_corb[256] __attribute__((aligned(128)));
static uint32_t g_rirb[512] __attribute__((aligned(128)));   /* 256 x (resp, ext) */
static uint32_t g_bdl[BDL_N * 4] __attribute__((aligned(128)));
static uint8_t  g_ring[RING_BYTES] __attribute__((aligned(128)));

static uint32_t g_base;          /* the register window */
static int      g_found, g_ok, g_corb_n = 256, g_rirb_n = 256, g_imm;
static uint16_t g_corb_wp, g_rirb_rp;
static uint32_t g_sd;            /* our stream descriptor's offset */
static int      g_tag = 1;
static uint32_t g_fmt = 0x0011;  /* 48 kHz, 16-bit, 2 channels */
static hda_codec_t g_codec;
static int      g_hp;            /* headphones in, as last seen */
static uint32_t g_timeouts;
static char     g_name[32] = "Speakers";
static const pci_dev_t *g_pci;

static uint32_t r32(uint32_t o){ return mmio_read32(g_base, o); }
static void     w32(uint32_t o, uint32_t v){ mmio_write32(g_base, o, v); }
static uint16_t r16(uint32_t o){ return mmio_read16(g_base, o); }
static void     w16(uint32_t o, uint16_t v){ mmio_write16(g_base, o, v); }
static uint8_t  r8 (uint32_t o){ return mmio_read8(g_base, o); }
static void     w8 (uint32_t o, uint8_t v){ mmio_write8(g_base, o, v); }

/* wait up to `ms` for (reg & mask) == want; 1 when it got there */
static int wait8(uint32_t o, uint8_t mask, uint8_t want, int ms)
{
    for (int i = 0; i < ms * 10; i++) { if ((r8(o) & mask) == want) return 1; for (volatile int k = 0; k < 2000; k++); }
    return (r8(o) & mask) == want;
}

/* one verb through CORB/RIRB (or the immediate interface) */
static uint32_t cmd(uint32_t word)
{
    if (g_imm) {
        for (int i = 0; i < 1000 && (r16(ICIS) & 1); i++) sleep_ms(0);
        w16(ICIS, 2);                       /* clear "valid" */
        w32(ICOI, word);
        w16(ICIS, 1);                       /* busy: send */
        for (int i = 0; i < 2000; i++) {
            if ((r16(ICIS) & 3) == 2) return r32(ICII);
            for (volatile int k = 0; k < 200; k++);
        }
        g_timeouts++;
        return HDA_NORESP;
    }
    g_corb_wp = (uint16_t)((g_corb_wp + 1) % g_corb_n);
    g_corb[g_corb_wp] = word;
    __asm__ volatile("" ::: "memory");
    w16(CORBWP, g_corb_wp);
    /* the answer is the next RIRB entry; unsolicited responses (bit 4
       of the extended word) are skipped */
    uint32_t t0 = get_ticks();
    for (;;) {
        uint16_t wp = r16(RIRBWP) & 0xFF;
        while (g_rirb_rp != wp) {
            g_rirb_rp = (uint16_t)((g_rirb_rp + 1) % g_rirb_n);
            uint32_t resp = g_rirb[g_rirb_rp * 2], ext = g_rirb[g_rirb_rp * 2 + 1];
            if (ext & 0x10) continue;
            w8(RIRBSTS, 5);
            return resp;
        }
        if (get_ticks() - t0 > 5) break;    /* 50 ms */
    }
    g_timeouts++;
    return HDA_NORESP;
}

static uint32_t codec_verb(hda_codec_t *c, int nid, uint32_t verb, uint32_t payload)
{
    return cmd(hda_verb_word(c->cad, nid, verb, payload));
}

static int rings_start(void)
{
    /* stop both DMA engines */
    w8(CORBCTL, 0); w8(RIRBCTL, 0);
    wait8(CORBCTL, 2, 0, 10); wait8(RIRBCTL, 2, 0, 10);
    /* sizes: the largest each supports */
    uint8_t cs = r8(CORBSIZE), rs = r8(RIRBSIZE);
    if (cs & 0x40) { w8(CORBSIZE, (cs & ~3) | 2); g_corb_n = 256; }
    else if (cs & 0x20) { w8(CORBSIZE, (cs & ~3) | 1); g_corb_n = 16; }
    else { w8(CORBSIZE, cs & ~3); g_corb_n = 2; }
    if (rs & 0x40) { w8(RIRBSIZE, (rs & ~3) | 2); g_rirb_n = 256; }
    else if (rs & 0x20) { w8(RIRBSIZE, (rs & ~3) | 1); g_rirb_n = 16; }
    else { w8(RIRBSIZE, rs & ~3); g_rirb_n = 2; }

    memset(g_corb, 0, sizeof g_corb); memset(g_rirb, 0, sizeof g_rirb);
    w32(CORBLBASE, (uint32_t)(uintptr_t)g_corb); w32(CORBUBASE, 0);
    w32(RIRBLBASE, (uint32_t)(uintptr_t)g_rirb); w32(RIRBUBASE, 0);
    /* CORB read pointer reset: set bit 15, see it, clear it, see it clear */
    w16(CORBRP, 0x8000);
    for (int i = 0; i < 100 && !(r16(CORBRP) & 0x8000); i++) sleep_ms(1);
    w16(CORBRP, 0);
    for (int i = 0; i < 100 && (r16(CORBRP) & 0x8000); i++) sleep_ms(1);
    w16(CORBWP, 0); g_corb_wp = 0;
    w16(RIRBWP, 0x8000); g_rirb_rp = 0;
    /* RINTCTL on as well as DMA, with every interrupt still off in
       INTCTL: QEMU (like the spec's counter) stops taking commands once
       RINTCNT responses have come back, until the "response interrupt"
       status is cleared -- and that status is only ever set with
       RINTCTL on. Found by the first QEMU boot: one answer, then none. */
    w16(RINTCNT, 1);
    w8(CORBCTL, 2); w8(RIRBCTL, 3);
    return wait8(CORBCTL, 2, 2, 10) && wait8(RIRBCTL, 3, 3, 10) ? 0 : -1;
}

static uint32_t hda_pos(void)
{
    uint32_t p = r32(g_sd + SD_LPIB);
    return p < RING_BYTES ? p : 0;
}

static void stream_stop(void)
{
    uint8_t c = r8(g_sd + SD_CTL);
    w8(g_sd + SD_CTL, c & ~2);                  /* RUN off */
    for (int i = 0; i < 50 && (r8(g_sd + SD_CTL) & 2); i++) sleep_ms(1);
}

static int stream_start(void)
{
    stream_stop();
    /* reset the stream */
    w8(g_sd + SD_CTL, 1);
    for (int i = 0; i < 50 && !(r8(g_sd + SD_CTL) & 1); i++) sleep_ms(1);
    w8(g_sd + SD_CTL, 0);
    for (int i = 0; i < 50 && (r8(g_sd + SD_CTL) & 1); i++) sleep_ms(1);
    w8(g_sd + SD_STS, 0x1C);                    /* clear status bits */

    uint32_t part = RING_BYTES / BDL_N;
    for (int i = 0; i < BDL_N; i++) {
        g_bdl[i * 4 + 0] = (uint32_t)(uintptr_t)(g_ring + i * part);
        g_bdl[i * 4 + 1] = 0;
        g_bdl[i * 4 + 2] = part;
        g_bdl[i * 4 + 3] = 0;                   /* no interrupt */
    }
    w32(g_sd + SD_BDPL, (uint32_t)(uintptr_t)g_bdl);
    w32(g_sd + SD_BDPU, 0);
    w32(g_sd + SD_CBL, RING_BYTES);
    w16(g_sd + SD_LVI, BDL_N - 1);
    w16(g_sd + SD_FMT, (uint16_t)g_fmt);
    w8(g_sd + SD_CTL + 2, (uint8_t)((r8(g_sd + SD_CTL + 2) & 0x0F) | (g_tag << 4)));
    w8(g_sd + SD_CTL, 2);                       /* RUN */
    for (int i = 0; i < 20 && !(r8(g_sd + SD_CTL) & 2); i++) sleep_ms(1);
    return (r8(g_sd + SD_CTL) & 2) ? 0 : -1;
}

static void hda_service(void)
{
    if (!g_ok) return;
    int hp = hda_hp_present(&g_codec);
    if (hp != g_hp) {
        g_hp = hp;
        hda_route(&g_codec, hp);
        strcpy(g_name, hp ? "Headphones" : "Speakers");
        klog(KLOG_INFO, "hda: headphones %s", hp ? "in" : "out");
    }
}

static int hda_start_out(void) { return stream_start(); }
static void hda_stop_out(void) { stream_stop(); }

static snd_out_t g_out = {
    g_name, g_ring, RING_BYTES, hda_pos, hda_service, hda_stop_out, hda_start_out, 1
};

/* is this PCI function an HD Audio controller? */
static int is_hda(const pci_dev_t *d)
{
    if (d->class != PCI_CLASS_MULTIMEDIA) return 0;
    if (d->subclass == 0x03) return 1;                       /* HD Audio */
    /* Intel's audio DSP controllers (cAVS, class 04/01 or 04/80) keep
       the HD Audio registers in a memory BAR; AC'97 has I/O BARs */
    if (d->vendor == 0x8086 && (d->subclass == 0x01 || d->subclass == 0x80)
        && !(d->bar[0] & 1) && d->device != 0x2415 && d->device != 0x2425
        && d->device != 0x2445 && d->device != 0x24C5 && d->device != 0x24D5
        && d->device != 0x266E && d->device != 0x27DE) return 1;
    return 0;
}

int hda_init(void)
{
    if (g_found) return g_ok ? 0 : -1;
    g_found = 1;
    const pci_dev_t *p = 0;
    for (int i = 0; i < pci_count(); i++) if (is_hda(pci_get(i))) { p = pci_get(i); break; }
    if (!p) { klog(KLOG_INFO, "hda: no HD Audio controller"); return -1; }
    g_pci = p;
    uint32_t hi = 0, lo = pci_bar_mem64(p, 0, &hi);
    klog(KLOG_INFO, "hda: %x:%x at %x:%x.%u, class %x/%x, BAR0 %x%s%x",
         p->vendor, p->device, p->bus, p->dev, p->fn, p->class, p->subclass, hi, hi ? ":" : "", lo);
    if (!lo && !hi) { klog(KLOG_WARN, "hda: BAR0 not assigned"); return -1; }
    pci_set_d0(p, sleep_ms);
    pci_enable(p, 1);
    if (p->vendor == 0x8086) {
        /* TCSEL to TC0, and snooping on (DEVC NSNPEN off), as Linux does */
        uint32_t v = pci_cfg_read32(p->bus, p->dev, p->fn, 0x44);
        pci_cfg_write32(p->bus, p->dev, p->fn, 0x44, v & ~7u);
        uint16_t devc = pci_cfg_read16(p->bus, p->dev, p->fn, 0x78);
        if (devc & 0x0800) pci_cfg_write16(p->bus, p->dev, p->fn, 0x78, devc & ~0x0800);
    }
    uint32_t v = lo;
    if (hi && !highfb_map_io(hi, lo, 0x4000u, &v)) { klog(KLOG_WARN, "hda: BAR0 above 4 GB could not be mapped"); return -1; }
    g_base = v;

    uint16_t gcap = r16(GCAP);
    int iss = (gcap >> 8) & 0xF, oss = (gcap >> 12) & 0xF;
    klog(KLOG_INFO, "hda: GCAP %x (%d in, %d out streams), version %u.%u", gcap, iss, oss, r8(0x03), r8(0x02));
    if (gcap == 0xFFFF || !oss) { klog(KLOG_WARN, "hda: no output streams"); return -1; }
    g_sd = 0x80u + (uint32_t)iss * 0x20u;

    /* controller reset: CRST 0, then 1; codecs announce themselves */
    w32(INTCTL, 0);
    w8(CORBCTL, 0); w8(RIRBCTL, 0);
    w32(GCTL, r32(GCTL) & ~1u);
    for (int i = 0; i < 100 && (r32(GCTL) & 1); i++) sleep_ms(1);
    sleep_ms(1);
    w32(GCTL, r32(GCTL) | 1u);
    for (int i = 0; i < 100 && !(r32(GCTL) & 1); i++) sleep_ms(1);
    if (!(r32(GCTL) & 1)) { klog(KLOG_WARN, "hda: controller did not leave reset"); return -1; }
    uint16_t st = 0;
    for (int i = 0; i < 100 && !(st = r16(STATESTS)); i++) sleep_ms(1);
    sleep_ms(2);
    st = r16(STATESTS);
    klog(KLOG_INFO, "hda: codecs present %x", st);
    if (!st) { klog(KLOG_WARN, "hda: no codec answered"); return -1; }
    w16(STATESTS, st);

    if (rings_start() < 0) { klog(KLOG_WARN, "hda: CORB/RIRB did not start, using immediate commands"); g_imm = 1; }

    /* the first codec with an analog output pin */
    int best = -1;
    for (int a = 0; a < 15; a++) {
        if (!(st & (1u << a))) continue;
        hda_codec_t *c = &g_codec;
        memset(c, 0, sizeof *c);
        c->cad = a; c->verb = codec_verb;
        if (!g_imm && cmd(hda_verb_word(a, 0, V_GET_PARAM, P_VENDOR)) == HDA_NORESP) {
            klog(KLOG_WARN, "hda: codec %d does not answer on CORB; trying immediate commands", a);
            g_imm = 1;
        }
        int sr = hda_codec_scan(c);
        if (sr < 0) {
            klog(KLOG_INFO, "hda: codec %d: no audio function (%d: vendor %x, nodes %x, type of 1 %x)", a, sr,
                 c->vendor, param(c, 0, P_SUBNODES), param(c, 1, P_FG_TYPE));
            continue;
        }
        klog(KLOG_INFO, "hda: codec %d: %x, %d widgets, %d output pins", a, c->vendor, c->nw, c->npins);
        if (c->npins) { best = a; break; }
    }
    if (best < 0) { klog(KLOG_WARN, "hda: no codec with an analog output"); return -1; }

    hda_codec_t *c = &g_codec;
    codec_verb(c, c->afg, V_SET_POWER, 0);                       /* function group D0 */
    sleep_ms(10);
    for (int i = 0; i < c->npins; i++) {
        hda_pin_t *pn = &c->pins[i];
        char pth[64]; int k = 0;
        for (int j = 0; j < pn->len && k < 56; j++)
            k += klog_snprintf(pth + k, (int)sizeof pth - k, j ? ">%x" : "%x", pn->path[j]);
        klog(KLOG_INFO, "hda: pin %x %s%s, path %s", pn->nid, hda_device_name(pn->dev),
             pn->jack ? " (jack)" : "", pth);
        hda_path_enable(c, pn, g_tag, g_fmt);
    }
    g_hp = hda_hp_present(c);
    hda_route(c, g_hp);
    strcpy(g_name, g_hp ? "Headphones" : "Speakers");

    g_ok = 1;
    if (snd_register(&g_out) < 0) { g_ok = 0; return -1; }
    klog(KLOG_INFO, "hda: playing at 48 kHz, 16-bit stereo (%s)", g_name);
    return 0;
}

/* ── for `sound` ─────────────────────────────────────────────────── */
int hda_present(void) { return g_ok; }
const hda_codec_t *hda_codec(void) { return g_ok ? &g_codec : 0; }
uint32_t hda_timeouts(void) { return g_timeouts; }
uint32_t hda_position(void) { return g_ok ? hda_pos() : 0; }
uint32_t hda_stream_ctl(void) { return g_ok ? (r32(g_sd + SD_CTL) & 0xFFFFFF) : 0; }
const void *hda_pci(void) { return g_pci; }
int hda_immediate(void) { return g_imm; }
uint32_t hda_verb(int nid, uint32_t verb, uint32_t payload)
{
    if (!g_ok) return HDA_NORESP;
    return codec_verb(&g_codec, nid, verb, payload);
}
#endif

/* ════════════════════════════════════════════════════════════════════
   usb/uaudio.c -- USB headsets and speakers (USB Audio Class 1), v0.9.17.

   WHAT IT PLAYS TO

   A USB Audio Class 1 device: most USB headsets, USB speakers, and the
   little USB-C to 3.5 mm dongles. Its audio goes over an ISOCHRONOUS
   endpoint: one packet every millisecond, in time, never retried. The
   xHCI driver keeps a ring of those packets running (usb/xhci_hc.c,
   iso_out) and this file keeps the ring topped up from the mixer's own
   ring, so to the mixer a headset is just another output with a read
   position -- the place up to which this file has handed sound over.

   WHAT IT CHOOSES

   The streaming interface's alternate settings each describe one
   format. This takes the one that is plain PCM, 2 channels, 16-bit and
   offers 48 kHz -- the mixer's own format, so nothing is converted --
   tells the endpoint 48 kHz, and sends 48 frames (192 bytes) a packet.

   WHAT IT DOES NOT DO (yet)

     - an asynchronous device's feedback endpoint is not read, so a
       device whose clock runs slightly differently from the host's
       will now and then drop or repeat a millisecond;
     - a device with no 48 kHz 16-bit stereo setting is listed in the
       log and not used;
     - the microphone is not opened;
     - UHCI controllers cannot stream (no isochronous support there),
       so a headset needs an xHCI port -- every PC from about 2012 on.

   It looks for a device every second from the sound mixer's own poll,
   so a headset plugged in while music plays takes over at once (the
   mixer switches to a newly registered output), and unplugging it goes
   back to the speakers.
   ════════════════════════════════════════════════════════════════════ */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/usb.h"
#include "../include/klog.h"
#include "../include/sound.h"

extern uint32_t get_ticks(void);

#define UA_RB      (SND_RATE * 4)     /* one second of 48 kHz stereo   */
#define UA_PKT     192                /* 48 frames x 4 bytes, 1 ms      */
#define UA_QUEUE   100                /* packets kept in flight, 100 ms */


/* ── the descriptor walk ─────────────────────────────────────────── */
typedef struct {
    int     ifnum, alt;
    uint8_t ep;
    uint16_t mps;
    uint8_t freq_ctl;
} ua_pick_t;

/* Find a streaming alternate setting that takes 48 kHz 16-bit stereo
   PCM on an isochronous OUT endpoint. Pure, for tests. */
int uaudio_pick(const uint8_t *b, uint32_t len, ua_pick_t *out)
{
    uint32_t off = 0;
    int cur_if = -1, cur_alt = 0, is_as = 0;
    int pcm = 0, fmt_ok = 0;
    uint8_t ep = 0; uint16_t mps = 0;

    #define UA_FLUSH() do { \
        if (is_as && pcm && fmt_ok && ep && !(ep & 0x80)) { \
            out->ifnum = cur_if; out->alt = cur_alt; out->ep = ep; out->mps = mps; \
            return 1; } } while (0)

    while (off + 2 <= len) {
        uint8_t l = b[off], t = b[off + 1];
        if (l < 2 || off + l > len) break;
        const uint8_t *d = b + off;
        if (t == 0x04 && l >= 9) {                     /* INTERFACE */
            UA_FLUSH();
            cur_if = d[2]; cur_alt = d[3];
            is_as = d[5] == 0x01 && d[6] == 0x02;      /* audio / streaming */
            pcm = 0; fmt_ok = 0; ep = 0; mps = 0;
        } else if (is_as && t == 0x24 && l >= 7 && d[2] == 0x01) {   /* AS_GENERAL */
            pcm = (d[5] | (d[6] << 8)) == 0x0001;
        } else if (is_as && t == 0x24 && l >= 8 && d[2] == 0x02) {   /* FORMAT_TYPE */
            int nch = d[4], sub = d[5], bits = d[6], nf = d[7];
            int has48 = 0;
            if (d[3] == 1 && nch == 2 && sub == 2 && bits == 16) {
                if (nf == 0 && l >= 14) {                /* a continuous range */
                    uint32_t lo = d[8] | (d[9] << 8) | ((uint32_t)d[10] << 16);
                    uint32_t hi = d[11] | (d[12] << 8) | ((uint32_t)d[13] << 16);
                    has48 = lo <= 48000 && hi >= 48000;
                }
                for (int k = 0; k < nf && 8 + 3 * k + 2 < l; k++) {
                    uint32_t f = d[8 + 3 * k] | (d[9 + 3 * k] << 8) | ((uint32_t)d[10 + 3 * k] << 16);
                    if (f == 48000) has48 = 1;
                }
            }
            fmt_ok = has48;
            out->freq_ctl = nf != 1;
        } else if (is_as && t == 0x05 && l >= 7) {     /* ENDPOINT */
            if ((d[3] & 3) == 1 && !(d[2] & 0x80) && !ep) {
                ep = d[2]; mps = (uint16_t)(d[4] | (d[5] << 8));
            }
        }
        off += l;
    }
    UA_FLUSH();
    #undef UA_FLUSH
    return 0;
}

#ifndef UAUDIO_HOST_TEST
static uint8_t   g_ring[UA_RB] __attribute__((aligned(64)));
static int       g_idx = -1;          /* device table index             */
static uint32_t  g_gen;               /* its plug-in number             */
static uint8_t   g_ep;                /* the isochronous OUT endpoint   */
static uint32_t  g_feed;              /* bytes handed to the controller */
static uint32_t  g_checked;
static uint32_t  g_tried_gen[8];      /* devices already looked at      */
static int       g_ntried;
/* bus-label-ok: the name of the OUTPUT in Settings and quick settings */
static char      g_name[40] = "USB headset";
static uint32_t  g_sent, g_full;

static uint8_t   g_cfg[1024];

/* ── the output the mixer plays through ──────────────────────────── */
static const usb_dev_t *dev(void)
{
    const usb_dev_t *d = g_idx >= 0 ? usb_device(g_idx) : 0;
    if (!d || !d->valid || d->gen != g_gen) return 0;
    return d;
}

static uint32_t ua_pos(void)
{
    const usb_dev_t *d = dev();
    if (!d) return g_feed;
    int q = usb_iso_queued(d, g_ep);
    if (q < 0) return g_feed;
    while (q < UA_QUEUE) {
        int r = usb_iso_out(d, g_ep, g_ring + g_feed, UA_PKT);
        if (r != 1) { g_full++; break; }
        g_feed = (g_feed + UA_PKT) % UA_RB;
        g_sent++; q++;
    }
    return g_feed;
}

static int ua_start(void) { return dev() ? 0 : -1; }
static void ua_stop(void) { }

/* bus-label-ok: the output's name, as above */
static snd_out_t g_out = {
    "USB headset", g_ring, UA_RB, ua_pos, 0, ua_stop, ua_start, 0
};

static void forget(const char *why)
{
    if (g_idx < 0) return;
    klog(KLOG_INFO, "usb audio: %s %s", g_name, why);
    snd_unregister(&g_out);
    g_idx = -1;
}

static int tried(uint32_t gen)
{
    for (int i = 0; i < g_ntried; i++) if (g_tried_gen[i] == gen) return 1;
    if (g_ntried < 8) g_tried_gen[g_ntried++] = gen;
    else { memmove(g_tried_gen, g_tried_gen + 1, 7 * 4); g_tried_gen[7] = gen; }
    return 0;
}

static int bind(int i)
{
    usb_dev_t *d = (usb_dev_t *)usb_device(i);
    uint16_t val = (uint16_t)((USB_DESC_CONFIG << 8) | d->cfgidx);
    int r = usb_control(d, USB_DIR_IN | USB_TYPE_STANDARD | USB_RECIP_DEVICE,
                        USB_REQ_GET_DESCRIPTOR, val, 0, g_cfg, 9);
    if (r < 9) return 0;
    uint32_t total = (uint32_t)g_cfg[2] | ((uint32_t)g_cfg[3] << 8);
    if (total > sizeof g_cfg) total = sizeof g_cfg;
    r = usb_control(d, USB_DIR_IN | USB_TYPE_STANDARD | USB_RECIP_DEVICE,
                    USB_REQ_GET_DESCRIPTOR, val, 0, g_cfg, (uint16_t)total);
    if (r < 9) return 0;

    /* is there an audio interface at all? */
    int audio = 0;
    for (uint32_t o = 0; o + 9 <= (uint32_t)r && g_cfg[o] >= 2; o += g_cfg[o])
        if (g_cfg[o + 1] == 0x04 && g_cfg[o + 5] == 0x01) audio = 1;
    if (!audio) return 0;

    ua_pick_t p; memset(&p, 0, sizeof p);
    if (!uaudio_pick(g_cfg, (uint32_t)r, &p)) {
        klog(KLOG_WARN, "usb audio %4x:%4x: no 48 kHz 16-bit stereo output setting -- not used",
             d->vendor, d->product);
        return 0;
    }
    r = usb_claim_interface(d, d->cfgidx, (uint8_t)p.ifnum, (uint8_t)p.alt);
    if (r < 0) {
        klog(KLOG_WARN, "usb audio %4x:%4x: interface %d alt %d refused (%d)",
             d->vendor, d->product, p.ifnum, p.alt, r);
        return 0;
    }
    /* 48 kHz, told to the endpoint (SET_CUR SAMPLING_FREQ). A device
       with one fixed rate may refuse; that is fine. */
    { uint8_t f[3] = { 0x80, 0xBB, 0x00 };
      usb_control(d, USB_DIR_OUT | USB_TYPE_CLASS | USB_RECIP_ENDPOINT,
                  0x01, 0x0100, p.ep, f, 3); }

    g_ep = p.ep; g_idx = i; g_gen = d->gen; g_feed = 0;
    memset(g_ring, 0, sizeof g_ring);
    if (usb_iso_queued(d, g_ep) < 0) {
        klog(KLOG_WARN, "usb audio %4x:%4x: this USB port cannot stream sound "
                        "(it needs an xHCI port)", d->vendor, d->product);
        g_idx = -1;
        return 0;
    }
    klog(KLOG_INFO, "usb audio %4x:%4x: playing to interface %d alt %d, endpoint %2x, "
                    "48 kHz 16-bit stereo", d->vendor, d->product, p.ifnum, p.alt, p.ep);
    snd_register(&g_out);
    return 1;
}

/* from snd_work(), every 10 ms */
void uaudio_poll(void)
{
    uint32_t now = get_ticks();
    if (g_idx >= 0 && !dev()) { forget("was unplugged"); }
    if (now - g_checked < 100u) return;          /* once a second */
    g_checked = now;
    if (g_idx >= 0) return;                      /* one at a time */
    for (int i = 0; i < usb_device_count(); i++) {
        const usb_dev_t *d = usb_device(i);
        if (!d || !d->valid || d->dev_class == 0x09) continue;
        if (tried(d->gen)) continue;
        if (bind(i)) return;
    }
}

int  uaudio_present(void) { return dev() != 0; }
uint32_t uaudio_sent(void) { return g_sent; }
int uaudio_queued(void) { const usb_dev_t *d = dev(); return d ? usb_iso_queued(d, g_ep) : -1; }
#endif

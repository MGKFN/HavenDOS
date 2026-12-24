/* ════════════════════════════════════════════════════════════════════
   usb/uvc.c -- webcams (USB Video Class 1.0 to 1.5), v0.9.21.

   Nearly every webcam made since about 2006, and the ones built into
   laptops, speak this one language. The camera lists its formats and
   picture sizes in the descriptor of its streaming interface; the host
   proposes one (VS_PROBE), reads back what the camera made of it, commits
   to it, and switches the interface to an alternate setting whose
   isochronous endpoint has room enough. From then on one packet comes per
   service interval, each with a header of its own: one bit flips from
   picture to picture, one marks the last packet, one an error.

   Used here: MJPEG (each picture is a JPEG, kernel/jpeg.c) and YUY2.
   Not used: H.264 from the camera, cameras that send in bulk (few), and
   the controls for brightness and so on.

   PRIVACY. Nothing in HavenDOS starts a camera but the Camera app, while
   its window is open. uvc_stop() puts the interface back to the setting
   without an endpoint, which is what turns the camera's light off.
   ════════════════════════════════════════════════════════════════════ */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/usb.h"
#include "../include/uvc.h"

static uint32_t le32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

int uvc_parse(const uint8_t *b, uint32_t len, int highspeed, uvc_desc_t *o)
{
    static const uint8_t yuy2[4] = { 'Y', 'U', 'Y', '2' };
    int in_vc = 0, in_vs = 0, vs = -1, alt = 0, fmt = 0, kind = 0;      /* kind: 1 MJPEG, 2 YUY2 */
    memset(o, 0, sizeof *o);
    for (uint32_t i = 0; i + 2 <= len && b[i] >= 2 && i + b[i] <= len; i += b[i]) {
        const uint8_t *d = b + i; uint8_t l = d[0], t = d[1];
        if (t == 0x04 && l >= 9) {                                       /* interface */
            /* the first streaming interface with something for us is the
               camera; a second one is the infrared camera for face login */
            if (d[2] != vs && in_vs && vs >= 0 && o->nmode) { in_vs = 0; if (o->nalt || o->bulk) break; }
            in_vc = d[5] == 0x0E && d[6] == 1; in_vs = d[5] == 0x0E && d[6] == 2; alt = d[3];
            if (in_vs && d[2] != vs) { vs = d[2]; o->nmode = o->nalt = 0; o->bulk = 0; kind = 0; }
        } else if (in_vc && t == 0x24 && l >= 12 && d[2] == 1) o->bcd = le16(d + 3);
        else if (in_vs && t == 0x24 && l >= 11 && (d[2] == 0x06 || d[2] == 0x04)) {
            fmt = d[3]; kind = d[2] == 0x06 ? 1 : l >= 21 && !memcmp(d + 5, yuy2, 4) ? 2 : 0;
        } else if (in_vs && t == 0x24 && d[2] == 0x10) kind = 0;         /* H.264, and others by number */
        else if (in_vs && kind && t == 0x24 && l >= 26 && d[2] == (kind == 1 ? 0x07 : 0x05) && o->nmode < UVC_MODES) {
            uvc_mode_t *m = &o->mode[o->nmode];
            m->w = le16(d + 5); m->h = le16(d + 7); m->mjpeg = kind == 1; m->fmt = (uint8_t)fmt; m->frm = d[3];
            m->most = le32(d + 17); m->interval = le32(d + 21);
            uint32_t best = 0;
            if (d[25]) { for (int k = 0; k < d[25] && 26 + 4 * k + 4 <= l; k++) { uint32_t v = le32(d + 26 + 4 * k); if (v >= 333000u && (!best || v < best)) best = v; } }
            else if (l >= 34) { uint32_t lo = le32(d + 26); best = lo < 333333u ? 333333u : lo; }
            if (best) m->interval = best;
            if (m->w >= 64 && m->h >= 48 && m->w <= 4096 && m->h <= 4096 && !(m->w & 1) && m->interval) o->nmode++;
        } else if (in_vs && t == 0x05 && l >= 7 && (d[2] & 0x80)) {
            uint32_t mps = le16(d + 4), more = highspeed ? mps >> 11 & 3 : 0;
            if ((d[3] & 3) == 2) o->bulk = 1;
            if ((d[3] & 3) == 1 && alt && o->nalt < 16 && more < 3) {
                o->alt[o->nalt].alt = (uint8_t)alt; o->alt[o->nalt].ep = d[2]; o->alt[o->nalt].bytes = (uint16_t)((mps & 0x7FF) * (more + 1)); o->nalt++;
            }
        }
    }
    o->vs_if = (uint8_t)vs; o->version10 = o->bcd < 0x0110;
    return vs >= 0 && o->nmode > 0;
}

int uvc_packet(uvc_asm_t *a, const uint8_t *p, int n)
{
    int done = 0;
    if (n < 2 || p[0] < 2 || p[0] > n) return 0;
    int fid = p[1] & 1, k = n - p[0];
    #define WHOLE() do { \
        if (a->started && !a->bad && a->n && (a->mjpeg ? a->n > 100 : a->n >= a->whole)) { a->done_n = a->n; a->cur ^= 1; a->seq++; done = 1; } \
        else if (a->started && a->n) a->broken++; \
        a->n = 0; a->bad = 0; } while (0)
    if (a->fid != fid) {                                     /* a new picture begins */
        if (a->n) WHOLE();
        a->fid = fid; a->started = 1; a->n = 0; a->bad = 0;
    }
    if (p[1] & 0x40) a->bad = 1;
    if (a->started && k > 0) {
        if ((uint32_t)k <= a->cap - a->n) { memcpy(a->buf[a->cur] + a->n, p + p[0], (size_t)k); a->n += (uint32_t)k; }
        else a->bad = 1;
    }
    if ((p[1] & 2) && a->n) { WHOLE(); a->started = 0; }     /* until the bit flips, nothing more belongs to it */
    return done;
}

#ifndef UVC_HOST_TEST
#include "../include/klog.h"
extern void *pmm_alloc_contig(uint32_t nblocks);
extern void pmm_free_contig(void *p, uint32_t nblocks);
extern uint32_t get_ticks(void);
extern void sleep_ms(uint32_t);

static int        g_idx = -1;                                /* in the core's table */
static uint32_t   g_gen, g_none_gen;                         /* devices up to g_none_gen are known to be no cameras */
static uvc_desc_t g_d;
static char       g_name[64];
static int        g_on, g_ep;
static uvc_asm_t  g_a; static uint32_t g_pages;
static uint8_t    g_cfg[4096];

static usb_dev_t *dev(void)
{
    usb_dev_t *d = g_idx >= 0 ? (usb_dev_t *)usb_device(g_idx) : 0;
    return d && d->valid && d->gen == g_gen ? d : 0;
}
static void its_name(usb_dev_t *d)
{
    uint8_t s[130]; int n = 0;
    strcpy(g_name, "Webcam");
    int r = usb_control(d, USB_DIR_IN, USB_REQ_GET_DESCRIPTOR, USB_DESC_DEVICE << 8, 0, s, 18);
    int k = r >= 18 ? s[15] : 0;
    if (!k) return;
    r = usb_control(d, USB_DIR_IN, USB_REQ_GET_DESCRIPTOR, (uint16_t)(USB_DESC_STRING << 8 | k), 0x0409, s, sizeof s);
    if (r < 4 || s[1] != USB_DESC_STRING) return;
    for (int i = 2; i + 1 < r && i + 1 < s[0] && n < (int)sizeof g_name - 1; i += 2) g_name[n++] = !s[i + 1] && s[i] >= 32 && s[i] != 127 ? (char)s[i] : '?';
    while (n && g_name[n - 1] == ' ') n--;
    g_name[n] = 0;
    if (!n) strcpy(g_name, "Webcam");
}
int uvc_find(void)
{
    if (dev()) return 1;
    if (g_idx >= 0) { uvc_stop(); g_idx = -1; }
    uint32_t top = g_none_gen;
    for (int i = 0; i < usb_device_count(); i++) {
        usb_dev_t *d = (usb_dev_t *)usb_device(i);
        if (!d || !d->valid || d->dev_class == 0x09 || d->gen <= g_none_gen) continue;
        if (d->gen > top) top = d->gen;
        uint16_t val = (uint16_t)(USB_DESC_CONFIG << 8 | d->cfgidx);
        int r = usb_control(d, USB_DIR_IN, USB_REQ_GET_DESCRIPTOR, val, 0, g_cfg, 9);
        if (r < 9) continue;
        uint32_t n = le16(g_cfg + 2);
        if (n > sizeof g_cfg) n = sizeof g_cfg;
        r = usb_control(d, USB_DIR_IN, USB_REQ_GET_DESCRIPTOR, val, 0, g_cfg, (uint16_t)n);
        if (r < 9 || !uvc_parse(g_cfg, (uint32_t)r, d->speed == USB_SPEED_HIGH, &g_d)) continue;
        g_idx = i; g_gen = d->gen; its_name(d);
        klog(KLOG_INFO, "camera %4x:%4x: %s, UVC %x.%2x, %d picture sizes, %d settings%s", d->vendor, d->product, g_name,
             (uint32_t)(g_d.bcd >> 8), (uint32_t)(g_d.bcd & 255), g_d.nmode, g_d.nalt, g_d.nalt ? "" : ", none of them usable");
        return 1;
    }
    g_none_gen = top;
    return 0;
}
const char *uvc_name(void) { return g_name; }
const uvc_desc_t *uvc_info(void) { return &g_d; }
int uvc_running(void) { return g_on; }

/* SET_CUR 1, GET_CUR 0x81 of VS_PROBE (1) and VS_COMMIT (2) */
static int ask(usb_dev_t *d, int req, int what, uint8_t *b, int n)
{
    return usb_control(d, (uint8_t)((req & 0x80 ? USB_DIR_IN : USB_DIR_OUT) | USB_TYPE_CLASS | USB_RECIP_INTERFACE), (uint8_t)req, (uint16_t)(what << 8), g_d.vs_if, b, (uint16_t)n);
}
int uvc_start(int mode, const char **why)
{
    usb_dev_t *d = dev(); uint8_t b[48]; int n = g_d.version10 ? 26 : g_d.bcd >= 0x0150 ? 48 : 34, r;
    uvc_stop();
    if (!d) { *why = "The camera was unplugged."; return 0; }
    if (mode < 0 || mode >= g_d.nmode) { *why = "This camera has no such picture size."; return 0; }
    if (!g_d.nalt) { *why = "This camera sends its pictures in a way that HavenDOS can't read yet."; return 0; }
    const uvc_mode_t *m = &g_d.mode[mode];
    for (int again = 0; ; again++) {
        memset(b, 0, sizeof b);
        b[0] = 1; b[2] = m->fmt; b[3] = m->frm; memcpy(b + 4, &m->interval, 4);
        r = ask(d, 0x01, 1, b, n);
        if (r >= 0) r = ask(d, 0x81, 1, b, n);
        if (r >= 0 && r < 26) r = USB_EXFER;
        if (r >= 0) r = ask(d, 0x01, 2, b, n);
        if (r >= 0) break;
        if (again == 2) { klog(KLOG_WARN, "camera: %ux%u refused (%d)", m->w, m->h, r); *why = "The camera refused this picture size."; return 0; }
        sleep_ms(50);
    }
    uint32_t need = le32(b + 22), most = le32(b + 18); int best = -1, big = 0;
    for (int i = 0; i < g_d.nalt; i++) {
        if (g_d.alt[i].bytes > g_d.alt[big].bytes) big = i;
        if (need && g_d.alt[i].bytes >= need && (best < 0 || g_d.alt[i].bytes < g_d.alt[best].bytes)) best = i;
    }
    if (best < 0) best = big;
    uint32_t raw = (uint32_t)m->w * m->h * 2, cap = m->mjpeg ? raw : raw + 4096;
    if (m->mjpeg && most > cap && most < 16u << 20) cap = most;
    memset(&g_a, 0, sizeof g_a);
    g_pages = (2 * ((cap + 4095) / 4096 * 4096)) / 4096;
    g_a.buf[0] = (uint8_t *)pmm_alloc_contig(g_pages);
    if (!g_a.buf[0]) { *why = "Not enough memory for the camera's pictures."; return 0; }
    g_a.buf[1] = g_a.buf[0] + g_pages / 2 * 4096; g_a.cap = cap; g_a.fid = -1; g_a.mjpeg = m->mjpeg; g_a.whole = raw;
    g_on = 1; g_ep = g_d.alt[best].ep;
    r = usb_claim_interface(d, d->cfgidx, g_d.vs_if, g_d.alt[best].alt);
    const uint8_t *p; int l;
    if (r == USB_OK) r = usb_iso_in(d, (uint8_t)g_ep, &p, &l);
    if (r < 0) {
        klog(KLOG_WARN, "camera: setting %d refused (%d)", g_d.alt[best].alt, r);
        uvc_stop(); *why = "This USB port can't take the camera's pictures."; return 0;
    }
    klog(KLOG_INFO, "camera on: %ux%u %s, setting %d with %u bytes a packet (asked for %u)", m->w, m->h, m->mjpeg ? "MJPEG" : "YUY2", g_d.alt[best].alt, g_d.alt[best].bytes, need);
    return 1;
}
void uvc_stop(void)
{
    usb_dev_t *d = dev();
    if (!g_on) return;
    g_on = 0;
    if (d) { usb_iso_in(d, (uint8_t)g_ep, 0, 0); int r = usb_set_interface(d, g_d.vs_if, 0); klog(r < 0 ? KLOG_WARN : KLOG_INFO, "camera off, %u pictures, %u broken%s", g_a.seq, g_a.broken, r < 0 ? ": it did not answer" : ""); }
    if (g_a.buf[0]) pmm_free_contig(g_a.buf[0], g_pages);
    memset(&g_a, 0, sizeof g_a);
}
int uvc_poll(const uint8_t **pic, uint32_t *n)
{
    usb_dev_t *d = dev(); const uint8_t *p; int l, got = 0, r;
    if (!g_on) return 0;
    if (!d) { uvc_stop(); return -1; }
    /* everything that came; when that is two pictures, the later one */
    for (int i = 0; i < 2048 && (r = usb_iso_in(d, (uint8_t)g_ep, &p, &l)) == 1; i++) if (l && uvc_packet(&g_a, p, l)) got = 1;
    if (r < 0) return -1;
    if (got) { *pic = g_a.buf[!g_a.cur]; *n = g_a.done_n; }
    return got;
}
#endif

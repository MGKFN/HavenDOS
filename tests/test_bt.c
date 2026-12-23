/* tests/test_bt.c -- v0.9.18: usb/btusb.c against a pretend MT7902
 * Bluetooth (0E8D:1EDE). QEMU has no such device, so this is where
 * step 1 runs before the HP:
 *
 *   - the chip id read (vendor request 63), the firmware sent with WMT
 *     commands (HCI FC6F out, the answer from vendor request 01 / 0x30,
 *     which says "nothing yet" a few times first), every byte of every
 *     section arriving in order, flagged start / continue / end
 *   - a section the card already has is skipped
 *   - endpoint reset option, then "Bluetooth on" (WMT 06, status 0x404)
 *   - HCI Reset, the address and version, events split across 16-byte
 *     interrupt transfers and reassembled
 *   - a scan: an Extended Inquiry Result with a name in its EIR, an
 *     Inquiry Result with RSSI and no name (asked for afterwards with a
 *     Remote Name Request), an LE advertisement with a name and the
 *     mouse appearance -- and what each is called
 *   - a firmware file that lies about its sections is refused, and a
 *     card that never answers a WMT command fails cleanly */
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#define BT_HOST_TEST 1
#include "../include/usb.h"

static int pass, fail;
#define CHECK(c, ...) do { if (c) pass++; else { fail++; printf("  FAIL %s:%d  ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ── kernel bits ── */
static uint32_t g_ms;
void sleep_ms(uint32_t ms) { g_ms += ms; }
void udelay(uint32_t us) { g_ms += us >= 1000 ? us / 1000 : (us ? 1 : 0); }
uint32_t get_ticks(void) { return g_ms / 10; }
void *kmalloc(uint32_t n) { return malloc(n); }
void kfree(void *p) { free(p); }
void klog(int level, const char *fmt, ...) { (void)level; (void)fmt; }
int klog_snprintf(char *b, int n, const char *fmt, ...)
{ va_list a; va_start(a, fmt); int r = vsnprintf(b, n, fmt, a); va_end(a); return r; }

/* ── the pretend card ── */
static usb_dev_t sim_dev;
static int sim_present = 1, sim_mute_wmt, sim_have_section2;
static int sim_wait_polls;                 /* "nothing yet" answers before each WMT event */
static uint8_t sim_wmt_ev[64]; static int sim_wmt_len, sim_wmt_pending, sim_wmt_skip;
static uint8_t sim_iq[4096]; static int sim_iqh, sim_iqt;   /* interrupt endpoint bytes */
static uint8_t sim_got[2][4096]; static int sim_gotn[2];    /* what each section received */
static int sim_cur = -1, sim_flags_bad, sim_ep_rst, sim_func_on, sim_reset, sim_queries;
static int sim_lescan, sim_inquiry, sim_rnr;
static uint8_t sim_last_flag;

int usb_device_count(void) { return sim_present ? 1 : 0; }
const usb_dev_t *usb_device(int i) { return (i == 0 && sim_present) ? &sim_dev : 0; }
int usb_claim_interface(usb_dev_t *d, uint8_t c, uint8_t i, uint8_t a) { (void)d; (void)c; (void)i; (void)a; return 0; }
const usb_ep_t *usb_find_ep_if(const usb_dev_t *d, int iface, int attr, int in)
{
    for (int i = 0; i < d->nep; i++) {
        const usb_ep_t *e = &d->ep[i];
        if (e->iface != iface || (e->attr & 3) != (attr & 3)) continue;
        if (!!(e->addr & 0x80) != !!in) continue;
        return e;
    }
    return 0;
}

static void iq_put(const uint8_t *b, int n) { memcpy(sim_iq + sim_iqt, b, n); sim_iqt += n; }
static void ev(uint8_t code, const uint8_t *p, int n)
{
    uint8_t h[2] = { code, (uint8_t)n };
    iq_put(h, 2); iq_put(p, n);
}
static void cc(uint16_t op, const uint8_t *ret, int n)
{
    uint8_t p[260]; p[0] = 1; p[1] = (uint8_t)op; p[2] = (uint8_t)(op >> 8);
    memcpy(p + 3, ret, n);
    ev(0x0E, p, 3 + n);
}
static void cs(uint16_t op, uint8_t st)
{
    uint8_t p[4] = { st, 1, (uint8_t)op, (uint8_t)(op >> 8) };
    ev(0x0F, p, 4);
}
static void wmt_answer(uint8_t op, uint8_t flag, int status)
{
    uint8_t *e = sim_wmt_ev;
    e[0] = 0xE4; e[2] = 2; e[3] = op; e[4] = 1; e[5] = 0; e[6] = flag;
    int n = 7;
    if (status >= 0) { e[7] = (uint8_t)(status >> 8); e[8] = (uint8_t)status; n = 9; }
    e[1] = (uint8_t)(n - 2);
    sim_wmt_len = n; sim_wmt_pending = 1; sim_wmt_skip = sim_wait_polls;
    /* the card also echoes something on the interrupt pipe; it must not
       be taken for the answer to the next HCI command */
    uint8_t junk[3] = { 0x01, 0x6F, 0xFC };
    ev(0xE4, junk, 3);
}

static const uint8_t ADDR_KB[6]  = { 0x01, 0x02, 0x03, 0x04, 0x05, 0x06 };
static const uint8_t ADDR_HP[6]  = { 0x11, 0x12, 0x13, 0x14, 0x15, 0x16 };
static const uint8_t ADDR_MS[6]  = { 0x21, 0x22, 0x23, 0x24, 0x25, 0xC6 };

static void hci(const uint8_t *b, int n)
{
    uint16_t op = (uint16_t)(b[0] | (b[1] << 8));
    const uint8_t *p = b + 3;
    if (op == 0xFC6F) {
        if (sim_mute_wmt) return;
        uint8_t wop = p[1], flag = p[4];
        int dlen = (p[2] | (p[3] << 8)) - 1;
        if (wop == 1 && flag == 0) {                       /* "do you have section N?" */
            sim_queries++;
            sim_cur++;
            int have = sim_cur == 1 && sim_have_section2;
            wmt_answer(1, have ? 2 : 0, -1);
            return;
        }
        if (wop == 1) {                                     /* a block */
            if (sim_cur < 0 || sim_cur > 1) { sim_flags_bad++; return; }
            int start = sim_gotn[sim_cur] == 0;
            if (start != (flag == 1)) sim_flags_bad++;
            if (sim_last_flag == 3 && !start) sim_flags_bad++;
            sim_last_flag = flag;
            memcpy(sim_got[sim_cur] + sim_gotn[sim_cur], p + 5, dlen);
            sim_gotn[sim_cur] += dlen;
            wmt_answer(1, 0, -1);
            return;
        }
        if (wop == 6) { sim_func_on = p[5]; wmt_answer(6, 0, 0x404); return; }
        return;
    }
    if (!sim_func_on) return;                               /* not a controller yet */
    uint8_t r[16] = { 0 };
    switch (op) {
    case 0x0C03: sim_reset++; cc(op, r, 1); break;
    case 0x1009: memcpy(r + 1, "\x66\x55\x44\x33\x22\x11", 6); cc(op, r, 7); break;
    case 0x1001: r[1] = 12; r[5] = 0x46; cc(op, r, 9); break;
    case 0x200C:
        sim_lescan = p[0]; cc(op, r, 1);
        if (p[0]) {
            /* LE: an advertisement with flags, appearance 03C2 (mouse) and
               a complete name, arriving while the inquiry runs */
            uint8_t a[64]; int o = 0;
            a[o++] = 0x02; a[o++] = 1;
            a[o++] = 0x00; a[o++] = 0x01;                  /* ADV_IND, random */
            memcpy(a + o, ADDR_MS, 6); o += 6;
            uint8_t ad[] = { 2, 0x01, 0x06, 3, 0x19, 0xC2, 0x03, 13, 0x09, 'M','X',' ','M','a','s','t','e','r',' ','3','S' };
            a[o++] = sizeof ad; memcpy(a + o, ad, sizeof ad); o += sizeof ad;
            a[o++] = (uint8_t)-58;
            ev(0x3E, a, o);
        }
        break;
    case 0x0401: {
        sim_inquiry++; cs(op, 0);
        /* an Extended Inquiry Result: a keyboard with its name in the EIR */
        uint8_t x[255]; memset(x, 0, sizeof x);
        x[0] = 1; memcpy(x + 1, ADDR_KB, 6); x[7] = 1;
        x[9] = 0x40; x[10] = 0x05; x[11] = 0x00;            /* peripheral, keyboard */
        x[14] = (uint8_t)-47;
        uint8_t eir[] = { 8, 0x09, 'M','X',' ','K','e','y','s' };
        memcpy(x + 15, eir, sizeof eir);
        ev(0x2F, x, 255);
        /* an Inquiry Result with RSSI: headphones, no name yet */
        uint8_t y[15]; memset(y, 0, sizeof y);
        y[0] = 1; memcpy(y + 1, ADDR_HP, 6);
        y[9] = 0x18; y[10] = 0x04; y[11] = 0x24;             /* audio, headphones */
        y[14] = (uint8_t)-70;
        ev(0x22, y, 15);
        uint8_t done = 0; ev(0x01, &done, 1);
        break;
    }
    case 0x0419: {
        sim_rnr++; cs(op, 0);
        uint8_t z[255]; memset(z, 0, sizeof z);
        z[0] = 0; memcpy(z + 1, p, 6);
        memcpy(z + 7, "WH-1000XM4", 10);
        ev(0x07, z, 255);
        break;
    }
    default: cc(op, r, 1); break;                           /* everything else: fine */
    }
}

int usb_control(const usb_dev_t *d, uint8_t rtype, uint8_t req, uint16_t val, uint16_t idx, void *data, uint16_t len)
{
    (void)d;
    uint8_t *b = (uint8_t *)data;
    if (rtype == 0xC0 && req == 0x63) {
        uint32_t reg = ((uint32_t)val << 16) | idx, v = 0;
        if (reg == 0x70010200) v = 0x7902;
        if (reg == 0x80021004) v = 0x0;
        memcpy(b, &v, 4); return 4;
    }
    if (rtype == 0x5E && req == 0x02) {
        uint32_t reg = ((uint32_t)val << 16) | idx, v; memcpy(&v, b, 4);
        if (reg == 0x74011890 && v == 0x00010001) sim_ep_rst++;
        return 4;
    }
    if (rtype == 0x20 && req == 0) { hci(b, len); return len; }
    if (rtype == 0xC0 && req == 0x01 && val == 0x30) {
        /* v0.9.18.6: the HP's card answers "nothing yet" with 64 zero bytes */
        if (!sim_wmt_pending) { memset(b, 0, len); return len; }
        if (sim_wmt_skip > 0) { sim_wmt_skip--; memset(b, 0, len); return len; }
        sim_wmt_pending = 0;
        memcpy(b, sim_wmt_ev, sim_wmt_len); return sim_wmt_len;
    }
    return USB_ESTALL;
}
int usb_intr_poll(const usb_dev_t *d, uint8_t ep, int in, void *data, int len, int mps)
{
    (void)d; (void)in; (void)mps;
    if (ep != 0x81) return USB_EPARAM;
    if (sim_iqh == sim_iqt) return 0;
    int n = sim_iqt - sim_iqh; if (n > len) n = len; if (n > 16) n = 16;
    memcpy(data, sim_iq + sim_iqh, n); sim_iqh += n;
    if (sim_iqh == sim_iqt) sim_iqh = sim_iqt = 0;
    return n;
}

/* v0.9.20.2: bulk, for ACL data -- what comes in is a list of transfers */
static uint8_t sim_bin[8][600]; static int sim_binn[8], sim_binh, sim_bint;
static uint8_t sim_bout[2048]; static int sim_boutn, sim_bouts;
static void bin_put(const uint8_t *b, int n) { memcpy(sim_bin[sim_bint], b, n); sim_binn[sim_bint] = n; sim_bint = (sim_bint + 1) % 8; }
int usb_bulk_poll(const usb_dev_t *d, uint8_t ep, int in, void *data, int len, int mps)
{
    (void)d; (void)in; (void)mps;
    if (ep != 0x82) return USB_EPARAM;
    if (sim_binh == sim_bint) return 0;
    int n = sim_binn[sim_binh]; if (n > len) n = len;
    memcpy(data, sim_bin[sim_binh], n); sim_binh = (sim_binh + 1) % 8;
    return n;
}
int usb_bulk(const usb_dev_t *d, uint8_t ep, int in, void *data, int len, int mps)
{
    (void)d; (void)mps;
    if (ep != 0x02 || in) return USB_EPARAM;
    memcpy(sim_bout + sim_boutn, data, len); sim_boutn += len; sim_bouts++;
    return len;
}

/* the host above the driver, as the driver sees it */
static int host_ups, host_downs, host_events, host_ticks;
static uint8_t host_acl[4][1100]; static int host_acln[4], host_nacl;
void bthost_up(void) { host_ups++; }
void bthost_down(void) { host_downs++; }
void bthost_event(const uint8_t *e, int n) { (void)e; (void)n; host_events++; }
void bthost_acl(const uint8_t *p, int n) { if (host_nacl < 4) { memcpy(host_acl[host_nacl], p, n); host_acln[host_nacl] = n; } host_nacl++; }
void bthost_tick(void) { host_ticks++; }

#include "../usb/btusb.c"

/* ── a firmware file of two sections ── */
static uint8_t fw[32 + 64 + 2 * 64 + 1000 + 600];
static void make_fw(void)
{
    memset(fw, 0, sizeof fw);
    memcpy(fw, "20250101120000a\0", 16);
    fw[32 + 12] = 2;                                    /* two sections */
    for (int s = 0; s < 2; s++) {
        uint8_t *m = fw + 32 + 64 + 64 * s;
        uint32_t off = s ? 32 + 64 + 128 + 1000 : 32 + 64 + 128, size = s ? 600 : 1000;
        memcpy(m + 4, &off, 4); memcpy(m + 8, &size, 4); memcpy(m + 16, &size, 4);
        for (uint32_t i = 0; i < size; i++) fw[off + i] = (uint8_t)(i * 7 + s * 13 + 1);
    }
}

static char lines[64][200]; static int nlines;
static void line(const char *s) { if (nlines < 64) { strncpy(lines[nlines], s, 199); nlines++; } }
static int said(const char *needle)
{
    for (int i = 0; i < nlines; i++) if (strstr(lines[i], needle)) return 1;
    return 0;
}

static void reset_sim(void)
{
    memset(&sim_dev, 0, sizeof sim_dev);
    sim_dev.valid = 1; sim_dev.vendor = 0x0E8D; sim_dev.product = 0x1EDE; sim_dev.gen = 7;
    sim_dev.nep = 3;
    sim_dev.ep[0].addr = 0x81; sim_dev.ep[0].attr = 3; sim_dev.ep[0].mps = 16;
    sim_dev.ep[1].addr = 0x82; sim_dev.ep[1].attr = 2; sim_dev.ep[1].mps = 512;
    sim_dev.ep[2].addr = 0x02; sim_dev.ep[2].attr = 2; sim_dev.ep[2].mps = 512;
    sim_cur = -1; sim_gotn[0] = sim_gotn[1] = 0; sim_flags_bad = 0; sim_ep_rst = 0; sim_func_on = 0;
    sim_reset = 0; sim_queries = 0; sim_iqh = sim_iqt = 0; sim_wmt_pending = 0; sim_last_flag = 0;
    sim_lescan = sim_inquiry = sim_rnr = 0; sim_mute_wmt = 0; sim_have_section2 = 0;
    g_idx = -1; g_up = 0; g_evn = 0; g_nfound = 0; nlines = 0;
    sim_binh = sim_bint = 0; sim_boutn = sim_bouts = 0;
}

int main(void)
{
    printf("test_bt: MediaTek Bluetooth step 1 against a pretend MT7902\n");
    make_fw();
    CHECK(bt_fw_sections(fw, sizeof fw) == 2, "two sections");
    {
        uint8_t bad[sizeof fw]; memcpy(bad, fw, sizeof fw);
        uint32_t huge = 0x7FFFFFFF; memcpy(bad + 32 + 64 + 16, &huge, 4);
        CHECK(bt_fw_sections(bad, sizeof bad) < 0, "a section past the end of the file is refused");
        CHECK(bt_fw_sections(fw, 40) < 0, "a truncated header is refused");
        memcpy(bad, fw, sizeof fw); bad[32 + 12] = 0;
        CHECK(bt_fw_sections(bad, sizeof bad) < 0, "no sections is refused");
    }

    /* the whole start, with the card answering "nothing yet" 3 times first,
       and (the HP, 0.9.18) an event of its own already waiting on the
       control pipe before the first command */
    reset_sim(); sim_wait_polls = 3;
    { uint8_t *e = sim_wmt_ev; e[0] = 0xE4; e[1] = 5; e[2] = 2; e[3] = 0x03; e[4] = 1; e[5] = 0; e[6] = 0;
      sim_wmt_len = 7; sim_wmt_pending = 1; sim_wmt_skip = 0; }
    int r = bt_start_with(fw, sizeof fw, line);
    CHECK(r == 0, "bt_start_with succeeds (%d)", r);
    for (int i = 0; i < nlines; i++) printf("    | %s\n", lines[i]);
    CHECK(sim_queries == 2, "each section asked about first (%d)", sim_queries);
    CHECK(sim_gotn[0] == 1000 && !memcmp(sim_got[0], fw + 32 + 64 + 128, 1000), "section 1 arrived whole and in order");
    CHECK(sim_gotn[1] == 600 && !memcmp(sim_got[1], fw + 32 + 64 + 128 + 1000, 600), "section 2 arrived whole and in order");
    CHECK(sim_flags_bad == 0, "blocks flagged start / continue / end (%d wrong)", sim_flags_bad);
    CHECK(sim_ep_rst == 1, "endpoint reset option written once");
    CHECK(sim_func_on == 1, "Bluetooth function switched on");
    CHECK(sim_reset == 1, "HCI Reset sent after the firmware");
    CHECK(bt_up(), "the controller is up");
    CHECK(!memcmp(g_bdaddr, "\x66\x55\x44\x33\x22\x11", 6), "address read");
    CHECK(said("11:22:33:44:55:66"), "the address is shown most significant byte first");
    CHECK(said("Bluetooth 5.3"), "HCI version 12 is Bluetooth 5.3");
    CHECK(said("Chip 7902"), "the chip is named");
    CHECK(g_wmt_stale == 1, "the event waiting before the first command was dropped (%u)", g_wmt_stale);
    CHECK(g_wmt_empty > 0, "the card's 64 zero bytes were read as \"nothing yet\" (%u)", g_wmt_empty);

    /* a scan */
    nlines = 0;
    int n = bt_scan(5, line);
    bt_list(line);
    for (int i = 0; i < nlines; i++) printf("    | %s\n", lines[i]);
    CHECK(n == 3, "three devices found (%d)", n);
    CHECK(sim_inquiry == 1 && sim_lescan == 0, "inquiry ran, the LE scan was switched off after");
    CHECK(sim_rnr == 1, "one name asked for (the one with none) (%d)", sim_rnr);
    const bt_found_t *kb = 0, *hp = 0, *ms = 0;
    for (int i = 0; i < bt_found_count(); i++) {
        const bt_found_t *f = bt_found_at(i);
        if (!memcmp(f->addr, ADDR_KB, 6)) kb = f;
        if (!memcmp(f->addr, ADDR_HP, 6)) hp = f;
        if (!memcmp(f->addr, ADDR_MS, 6)) ms = f;
    }
    CHECK(kb && !strcmp(kb->name, "MX Keys") && kb->rssi == -47 && !strcmp(bt_kind(kb->cod, kb->appearance), "keyboard"),
          "keyboard: name from its EIR, RSSI, kind");
    CHECK(hp && !strcmp(hp->name, "WH-1000XM4") && hp->rssi == -70 && !strcmp(bt_kind(hp->cod, hp->appearance), "headphones"),
          "headphones: name asked for, RSSI, kind (cod %x, '%s')", hp ? hp->cod : 0, hp ? hp->name : "");
    CHECK(ms && ms->le && ms->addr_type == 1 && !strcmp(ms->name, "MX Master 3S") && ms->rssi == -58 &&
          !strcmp(bt_kind(ms->cod, ms->appearance), "mouse"), "LE mouse: name, random address, RSSI, appearance");
    CHECK(said("keyboard") && said("mouse") && said("headphones"), "the list says what each is");

    /* ── v0.9.20.2: the pump, for the host above ── */
    CHECK(host_ups == 1, "the host was told the controller is up (%d)", host_ups);
    {
        /* commands go out one at a time: the next only after the last
           one's Command Complete */
        int r0 = sim_reset;
        bt_hci_queue(0x0C03, 0, 0);
        bt_hci_queue(0x0C03, 0, 0);
        bt_pump();
        CHECK(sim_reset == r0 + 1, "the pump sent the first queued command (%d)", sim_reset - r0);
        int ev0 = host_events;
        bt_pump();
        CHECK(host_events > ev0, "its answer went up to the host");
        CHECK(sim_reset == r0 + 2, "... and then the second went out (%d)", sim_reset - r0);
        bt_pump();
        CHECK(g_cq_wait == 0 && g_cqh == g_cqt, "queue empty and nothing waiting");

        /* ACL: one packet over two transfers, then two packets in one */
        uint8_t a[70]; a[0] = 0x0B; a[1] = 0x20; a[2] = 66; a[3] = 0;
        for (int i = 4; i < 70; i++) a[i] = (uint8_t)i;
        bin_put(a, 64); bin_put(a + 64, 6);
        uint8_t two[16] = { 0x0B, 0x20, 4, 0, 1, 2, 3, 4,  0x0B, 0x20, 4, 0, 5, 6, 7, 8 };
        bin_put(two, 16);
        host_nacl = 0;
        bt_pump();
        CHECK(host_nacl == 3, "three ACL packets handed up (%d)", host_nacl);
        CHECK(host_acln[0] == 70 && !memcmp(host_acl[0], a, 70), "the split one arrived whole");
        CHECK(host_acln[1] == 8 && host_acl[1][4] == 1 && host_acln[2] == 8 && host_acl[2][4] == 5, "the two in one transfer came apart");

        /* while a command waits for its answer, events are its own; data still flows */
        g_busy++;
        bt_hci_queue(0x0C03, 0, 0);
        uint8_t st = 0; ev(0x01, &st, 1);
        bin_put(two, 8);
        host_nacl = 0; ev0 = host_events; r0 = sim_reset;
        bt_pump();
        CHECK(host_nacl == 1, "busy: data still handed up");
        CHECK(host_events == ev0 && sim_iqh != sim_iqt, "busy: the event left for the waiting command");
        CHECK(sim_reset == r0, "busy: no queued command sent in between");
        g_busy--;
        bt_pump(); bt_pump();
        CHECK(host_events > ev0 && sim_reset == r0 + 1, "not busy: the event read, the command sent");

        /* ACL out */
        int b0 = sim_bouts;
        CHECK(bt_acl_send(two, 8) == 0 && sim_bouts == b0 + 1, "an ACL packet goes out on bulk OUT");

        /* the card unplugged: the host is told */
        sim_present = 0; sim_dev.valid = 0;
        int d0 = host_downs;
        bt_pump();
        CHECK(host_downs == d0 + 1 && !bt_up(), "card gone: the host told, Bluetooth off");
        sim_present = 1;
    }

    /* a section the card already holds is not sent again */
    reset_sim(); sim_wait_polls = 0; sim_have_section2 = 1;
    r = bt_start_with(fw, sizeof fw, line);
    CHECK(r == 0 && sim_gotn[1] == 0 && sim_gotn[0] == 1000, "a section already in the card is skipped");
    CHECK(said("already in the card"), "... and it says so");

    /* a card that never answers WMT */
    reset_sim(); sim_mute_wmt = 1;
    uint32_t t0 = g_ms;
    r = bt_start_with(fw, sizeof fw, line);
    CHECK(r < 0 && !bt_up(), "a silent card fails (%d)", r);
    CHECK(g_ms - t0 < 20000, "... within seconds, not forever (%u ms)", g_ms - t0);
    CHECK(said("did not answer"), "... and says the card did not answer");

    /* no card */
    reset_sim(); sim_present = 0;
    r = bt_start_with(fw, sizeof fw, line);
    CHECK(r < 0 && said("No MediaTek Bluetooth"), "no card: says so");
    sim_present = 1;

    /* kinds */
    CHECK(!strcmp(bt_kind(0x2540, 0), "keyboard"), "CoD 002540 is a keyboard");
    CHECK(!strcmp(bt_kind(0x2580, 0), "mouse"), "CoD 002580 is a mouse");
    CHECK(!strcmp(bt_kind(0x240404, 0), "headset"), "CoD 240404 is a headset");
    CHECK(!strcmp(bt_kind(0, 0x03C1), "keyboard"), "appearance 03C1 is a keyboard");
    CHECK(!strcmp(bt_kind(0, 0x0941), "headphones"), "appearance 0941 is headphones");
    CHECK(!strcmp(bt_addr_str(ADDR_MS), "C6:25:24:23:22:21"), "addresses print backwards from the wire");

    printf("%d/%d passed\n", pass, pass + fail);
    return fail ? 1 : 0;
}

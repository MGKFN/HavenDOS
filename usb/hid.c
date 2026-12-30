/*
 * usb/hid.c — a USB keyboard and a USB mouse, in boot protocol.
 *
 * On the machine this release is aimed at there is no PS/2 port of
 * either kind. Until this file existed, that laptop could not be typed
 * at: `lspci` showed the xHCI, `usb` showed the controller, and the
 * keyboard did nothing, because nothing above the controller knew what
 * a keyboard was.
 *
 * ── WHY BOOT PROTOCOL, AND NOT THE REPORT DESCRIPTOR ─────────────────
 *
 * A HID device describes its reports in a report descriptor: a nested,
 * variable-length grammar of usage pages, logical minima, report sizes
 * and collections, which a general driver has to parse before it knows
 * what byte three of a report means.
 *
 * Boot protocol is the escape hatch the specification provides for
 * exactly this situation. A device that advertises bInterfaceSubClass 1
 * must, on SET_PROTOCOL(0), produce a FIXED report: eight bytes for a
 * keyboard, three or four for a mouse, in a layout every such device
 * agrees on. It is what a BIOS uses, and it is what makes a keyboard
 * usable in a kernel with no report-descriptor parser.
 *
 * The cost is honest and worth writing down: a device whose subclass is
 * 0 -- which is legal, and which some keyboards are -- is not driven by
 * this file. The report-descriptor parser that would fix that is real
 * work and is not in this release.
 *
 * ── WHERE THE INPUT GOES ─────────────────────────────────────────────
 *
 * Into the same two queues PS/2 feeds. A key from a USB keyboard and a
 * key from a PS/2 keyboard are indistinguishable by the time anything
 * reads them, and the mouse report is turned back into a PS/2 packet
 * and pushed through mouse_feed() so that the acceleration, the
 * clamping and the button-edge detection that drivers/mouse.c already
 * does are not written a second time. A second copy of that arithmetic
 * is a second place for the v0.7.17 acceleration-precedence bug to live.
 *
 * ── POLLED, LIKE EVERYTHING ELSE ─────────────────────────────────────
 *
 * usb_hid_poll() is called from the two places that read the keyboard,
 * so input is drained whenever anybody asks for input and never
 * otherwise. No interrupt, no timer. See include/uhci.h on why audio
 * will be the first thing here that genuinely needs one.
 */

#include "../include/keys.h"
#include "../include/types.h"
#include "../include/string.h"
#include "../include/usb.h"
#include "../include/klog.h"
#include "../include/hid_rd.h"

extern void keyboard_inject(int c);
extern void keyboard_usb_mods(uint8_t mods);   /* v0.9.6: Alt, for Alt+Tab */
extern int  kbd_caps(void);                    /* v0.9.21.1: Caps Lock, one for all keyboards */
extern void kbd_caps_press(void);
extern int  kbd_num(void);                     /* v0.9.21.2: Num Lock of USB and Bluetooth keyboards */
extern void kbd_num_press(void);
extern void mouse_feed(uint8_t data);
extern void mouse_wheel_add(int notches);
/* v0.8.8.1: and the pointer-present count, which is drivers/mouse.c's
   because "is there a pointing device" is one question with two
   sources. A USB mouse used to feed coordinates nothing would draw --
   see the long note in that file. */
extern void mouse_usb_attach(void);
extern void mouse_usb_forget_all(void);

#define HID_SUBCLASS_BOOT  1
#define HID_PROTO_KEYBOARD 1
#define HID_PROTO_MOUSE    2
#define HID_REQ_SET_REPORT   0x09
#define HID_REQ_SET_IDLE     0x0A
#define HID_REQ_SET_PROTOCOL 0x0B

/* v0.9.2.1: 8, not 4. A wireless receiver alone is a keyboard AND a
   mouse now that every interface of it is driven (usb_hid_init). */
#define HID_MAX 8

typedef struct {
    const usb_dev_t *dev;
    uint8_t  ifnum;     /* which interface of the device (v0.9.2.1)   */
    uint8_t  ep;        /* interrupt IN endpoint address              */
    uint16_t mps;
    uint8_t  proto;     /* HID_PROTO_*                                */
    uint8_t  last[8];   /* the previous keyboard report               */
    uint8_t  rp;        /* v0.9.7: a mouse in REPORT protocol, g_rd[] */
    uint8_t  leds;      /* v0.9.21.1: the lights this keyboard was told     */
} hid_t;

static hid_t g_hid[HID_MAX];
/* v0.9.7: a mouse's parsed report descriptor, one per g_hid[] slot. */
static hrd_t   g_rd[HID_MAX];
static uint8_t g_rdbuf[512];
static int   g_nhid;

/* ── HID usage codes to this kernel's key codes ─────────────────────
   The extended codes are the ones drivers/keyboard.c already produces
   for the PS/2 arrows and navigation keys, so a reader cannot tell
   which keyboard a key came from. Taken from that file rather than
   invented here: 0x148 is Up, 0x150 is Down, and so on. */
static const char K_LOWER[] =
    "\0\0\0\0" "abcdefghijklmnopqrstuvwxyz" "1234567890"
    "\n\x1b\b\t " "-=[]\\\0;'`,./";
static const char K_UPPER[] =
    "\0\0\0\0" "ABCDEFGHIJKLMNOPQRSTUVWXYZ" "!@#$%^&*()"
    "\n\x1b\b\t " "_+{}|\0:\"~<>?";

static int usage_to_key(uint8_t u, uint8_t mods)
{
    int shift = (mods & 0x22) ? 1 : 0;      /* either shift          */
    int ctrl  = (mods & 0x11) ? 1 : 0;      /* either control        */
    if (u <= 0x1D && kbd_caps()) shift = !shift;     /* v0.9.21.1: a..z  */

    if (u >= 0x04 && u <= 0x38) {
        char c = shift ? K_UPPER[u] : K_LOWER[u];
        if (!c) return 0;
        if (ctrl && c >= 'a' && c <= 'z') return c & 0x1F;
        if (ctrl && c >= 'A' && c <= 'Z') return c & 0x1F;
        return (int)(unsigned char)c;
    }
    /* v0.9.21.2: the number pad. 1..9, 0 and the point are digits with Num
       Lock on, else the key written under them; Shift gives the other. */
    if (u >= 0x59 && u <= 0x63) {
        static const uint16_t nav[11] = { 0x14F, 0x150, 0x151, 0x14B, 0, 0x14D, 0x147, 0x148, 0x149, 0x152, 0x153 };
        return (kbd_num() != 0) != ((mods & 0x22) != 0) ? "1234567890."[u - 0x59] : nav[u - 0x59];
    }
    switch (u) {
    case 0x54: return '/';
    case 0x55: return '*';
    case 0x56: return '-';
    case 0x57: return '+';
    case 0x58: return '\n';
    case 0x67: return '=';     /* on some */
    /* v0.9.7: F1-F4, the codes drivers/keyboard.c has always pushed for
       them. A USB keyboard produced none, so F4 -- Retro PC's way out --
       and every other F-key use worked on the laptop's keyboard only. */
    case 0x3A: return 0x13B;   /* F1        */
    case 0x3B: return 0x13C;   /* F2        */
    case 0x3C: return 0x13D;   /* F3        */
    case 0x3D: return 0x13E;   /* F4        */
    case 0x3E: case 0x3F: case 0x40: case 0x41: case 0x42: case 0x43:
        return 0x101 + u;      /* F5-F10, v0.9.13: 0x13F-0x144, as PS/2 */
    case 0x46: return 0x1F3;   /* PrtSc (KEY_PRTSC), v0.9.10 */
    case 0x49: return 0x152;   /* Insert    */
    case 0x4A: return 0x147;   /* Home      */
    case 0x4B: return 0x149;   /* Page Up   */
    case 0x4C: return 0x153;   /* Delete    */
    case 0x4D: return 0x14F;   /* End       */
    case 0x4E: return 0x151;   /* Page Down */
    case 0x4F: return 0x14D;   /* Right     */
    case 0x50: return 0x14B;   /* Left      */
    case 0x51: return 0x150;   /* Down      */
    case 0x52: return 0x148;   /* Up        */
    default:   return 0;
    }
}

/* ── one keyboard report ───────────────────────────────────────────
   A boot report lists the keys HELD, not the keys pressed. Emitting
   every key in every report would repeat a held key as fast as the
   endpoint is polled, so a key is emitted only when it appears in a
   report and was not in the one before -- which is also what makes
   holding shift work rather than producing a stream of nothing. */
#define MOD_GUI  0x88u      /* bit 3 left GUI, bit 7 right GUI */

/* v0.9.20: a USB usage as the set 1 scan code of the same key (bit 7: an
   E0 key), for kbd_raw_put(). 0: a key set 1 has no use for here. */
extern void kbd_raw_put(int code, int down);
static const uint8_t usage_sc[0x66] = {
    0,0,0,0, 0x1E,0x30,0x2E,0x20,0x12,0x21,0x22,0x23,0x17,0x24,0x25,0x26,0x32,0x31,0x18,0x19,   /* a..p */
    0x10,0x13,0x1F,0x14,0x16,0x2F,0x11,0x2D,0x15,0x2C,                                          /* q..z */
    0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0A,0x0B,                                          /* 1..0 */
    0x1C,0x01,0x0E,0x0F,0x39,0x0C,0x0D,0x1A,0x1B,0x2B,0x2B,0x27,0x28,0x29,0x33,0x34,0x35,0x3A,
    0x3B,0x3C,0x3D,0x3E,0x3F,0x40,0x41,0x42,0x43,0x44,0x57,0x58,                                /* F1..F12 */
    0xB7,0x46,0, 0xD2,0xC7,0xC9,0xD3,0xCF,0xD1, 0xCD,0xCB,0xD0,0xC8,                            /* PrtSc .. up */
    0x45,0xB5,0x37,0x4A,0x4E,0x9C,0x4F,0x50,0x51,0x4B,0x4C,0x4D,0x47,0x48,0x49,0x52,0x53,       /* the number pad */
    0x56,0xDD };
static const uint8_t mod_sc[8] = { 0x1D, 0x2A, 0x38, 0xDB, 0x9D, 0x36, 0xB8, 0xDC };
static void raw_report(const uint8_t *last, const uint8_t *r)
{
    for (int b = 0; b < 8; b++)
        if ((last[0] ^ r[0]) & (1 << b)) kbd_raw_put(mod_sc[b], (r[0] >> b) & 1);
    if (r[2] == 1) return;                         /* too many keys: this report says nothing */
    for (int pass = 0; pass < 2; pass++) {         /* ups first */
        const uint8_t *a = pass ? r : last, *o = pass ? last : r;
        for (int i = 2; i < 8; i++) {
            int there = 0;
            if (a[i] < 4 || a[i] >= sizeof usage_sc || !usage_sc[a[i]]) continue;
            for (int j = 2; j < 8; j++) if (o[j] == a[i]) there = 1;
            if (!there) kbd_raw_put(usage_sc[a[i]], pass);
        }
    }
}

static void keyboard_report(hid_t *h, const uint8_t *r)
{
    int i, j;
    raw_report(h->last, r);

    /* ── the Windows key, which is a MODIFIER here ────────────────────
       On PS/2 it arrives as E0 5B and goes through the scancode table
       like any other key. On USB it is not in the key array at all:
       it is bit 3 (left) or bit 7 (right) of the modifier byte, so
       usage_to_key() never sees it and the loop below cannot find it.

       Edge-detected against the previous report's modifier byte for
       the same reason every other key here is: a boot report lists
       what is HELD, so without this a held Windows key would open the
       start menu as fast as the endpoint is polled.

       Both sides report KEY_SUPER. Nothing wants to tell them apart,
       and a start menu that opened from one side of the spacebar only
       would be worse than the key not working. */
    /* v0.9.19.2: the start menu opens when the key comes UP, and only if
       no other key was pressed with it -- so Windows+L can lock the
       screen without the menu opening as well. */
    static int gui_used;
    if ((r[0] & MOD_GUI) && !(h->last[0] & MOD_GUI)) gui_used = 0;
    if (!(r[0] & MOD_GUI) && (h->last[0] & MOD_GUI) && !gui_used)
        keyboard_inject(KEY_SUPER);

    /* v0.9.6: Alt is a modifier bit here too (0x04 left, 0x40 right),
       and the switcher needs to see it RELEASED -- so the whole byte is
       handed over on every report, not just its edges. */
    keyboard_usb_mods(r[0]);

    for (i = 2; i < 8; i++) {
        uint8_t u = r[i];
        int was = 0;
        if (u == 0 || u == 1) continue;        /* 1 is "too many keys" */
        for (j = 2; j < 8; j++) if (h->last[j] == u) { was = 1; break; }
        if (was) continue;
        { extern void mouse_note_typing(void); mouse_note_typing(); }   /* v0.9.7.10: hide the arrow */
        /* v0.9.21.3: Esc gives the mouse back here too, as on a PS/2 keyboard;
           which other key it is does not matter (0x39, the space bar) */
        { extern void appptr_key(int sc, int e0) __attribute__((weak));
          if (appptr_key && !(r[0] & (MOD_GUI | 0x44))) appptr_key(u == 0x29 ? 0x01 : 0x39, 0); }
        /* v0.9.6.5: F11, and Alt+Enter, switch a window to full screen */
        if (u == 0x44 || ((u == 0x28 || u == 0x58) && (r[0] & 0x44))) {
            keyboard_inject(KEY_FULLSCREEN);
            continue;
        }
        if (u == 0x3D && (r[0] & 0x44)) { keyboard_inject(KEY_CLOSE); continue; }      /* v0.9.21.3: Alt+F4 */
        if (u == 0x39) { kbd_caps_press(); continue; }     /* v0.9.21.1: Caps Lock */
        if (u == 0x53) { kbd_num_press(); continue; }      /* v0.9.21.2: Num Lock */
        if (r[0] & MOD_GUI) {                  /* Windows + a key */
            gui_used = 1;
            if (u == 0x0F) keyboard_inject(KEY_LOCK);   /* L */
            else if (u == 0x50) keyboard_inject(KEY_SNAP_LEFT);     /* v0.9.20.2 */
            else if (u == 0x4F) keyboard_inject(KEY_SNAP_RIGHT);
            else if (u == 0x52) keyboard_inject(KEY_SNAP_UP);
            else if (u == 0x51) keyboard_inject(KEY_SNAP_DOWN);
            else if (u == 0x1D) keyboard_inject(KEY_SNAP_MENU);     /* Z */
            continue;
        }
        if (u == 0x2B && (r[0] & 0x44)) {      /* Alt+Tab         */
            keyboard_inject((r[0] & 0x22) ? KEY_TASKSW_BACK : KEY_TASKSW);
            continue;
        }
        {
            int k = usage_to_key(u, r[0]);
            if (k) keyboard_inject(k);
        }
    }
    memcpy(h->last, r, 8);
}

/* ── one mouse report, turned back into a PS/2 packet ──────────────
   drivers/mouse.c already owns the acceleration, the divisor and the
   button-edge detection. Rebuilding that here would be a second copy of
   the arithmetic that carried the v0.7.17 precedence bug -- the one
   where every leftward movement got a 2x boost and the pointer drifted.
   One copy, fed from both sources. */
static void mouse_report(const uint8_t *r, int len)
{
    int dx = (int8_t)r[1];
    int dy = (int8_t)r[2];
    uint8_t b0;

    if (len < 3) return;

    /* HID counts Y downward; PS/2 counts it upward. */
    dy = -dy;

    b0 = (uint8_t)(0x08u |
                   ((r[0] & 1u) ? 0x01u : 0u) |     /* left   */
                   ((r[0] & 2u) ? 0x02u : 0u) |     /* right  */
                   ((r[0] & 4u) ? 0x04u : 0u));     /* middle */
    if (dx < 0) b0 |= 0x10u;
    if (dy < 0) b0 |= 0x20u;

    mouse_feed(b0);
    mouse_feed((uint8_t)(dx & 0xFF));
    mouse_feed((uint8_t)(dy & 0xFF));
    /* v0.9.6.3: most mice send the wheel as a fourth byte even in the
       boot protocol, which only promises three */
    if (len >= 4 && r[3]) mouse_wheel_add((int8_t)r[3]);
}

/* ── v0.9.7: A MOUSE IN REPORT PROTOCOL, FOR ITS WHEEL ─────────────────
   Kyan, 17 November, on the HP: "the scroll wheel on mouse still no".
   0.9.6.3 read the wheel from a boot-protocol report's fourth byte,
   which QEMU's mouse sends and the boot protocol does not promise --
   most real mice send three bytes in boot protocol and keep the wheel
   for their own report. So a mouse is now asked for its report
   descriptor, which usb/hid_rd.c (the trackpad's parser) reads; if X,
   Y and a button resolve, the mouse stays in report protocol and its
   reports are decoded from the descriptor. Anything else -- no
   descriptor, a refusal, a layout this cannot read -- is boot protocol,
   exactly as before. The decoded report is handed to mouse_report() in
   the boot layout, so the PS/2 path, the acceleration and the edge
   detection stay the one copy they are. */
static int clamp127(int v){ return v > 127 ? 127 : (v < -127 ? -127 : v); }

static void mouse_report_rp(const hrd_t *rd, const uint8_t *r, int len)
{
    const uint8_t *data = r;
    uint32_t dlen = (uint32_t)len;
    int32_t x = 0, y = 0, w = 0, v;
    uint8_t b = 0, out[4];
    int i;

    if (rd->has_report_ids) {
        if (len < 1 || r[0] != rd->pointer_report_id) return;   /* another report */
        data++; dlen--;
    }
    if (hrd_field_value(&rd->field[rd->i_x], data, dlen, &x) != HRD_OK) return;
    if (hrd_field_value(&rd->field[rd->i_y], data, dlen, &y) != HRD_OK) return;
    if (rd->i_wheel >= 0) hrd_field_value(&rd->field[rd->i_wheel], data, dlen, &w);
    for (i = 0; i < rd->nbuttons && i < 3; i++)
        if (rd->i_button[i] >= 0 &&
            hrd_field_value(&rd->field[rd->i_button[i]], data, dlen, &v) == HRD_OK && v)
            b |= (uint8_t)(1u << i);
    /* A big move becomes several packets, so nothing is clipped. */
    do {
        int sx = clamp127(x), sy = clamp127(y);
        out[0] = b; out[1] = (uint8_t)(int8_t)sx; out[2] = (uint8_t)(int8_t)sy;
        out[3] = (uint8_t)(int8_t)clamp127(w);
        mouse_report(out, 4);
        x -= sx; y -= sy; w = 0;
    } while (x || y);
}

/* Ask the mouse for its descriptor; 1 if it can be driven from it. */
static int mouse_try_report(usb_dev_t *d, uint8_t num, hrd_t *rd)
{
    int n = usb_control(d, USB_DIR_IN | USB_TYPE_STANDARD | USB_RECIP_INTERFACE,
                        USB_REQ_GET_DESCRIPTOR, 0x2200, num, g_rdbuf, sizeof g_rdbuf);
    int r;
    if (n <= 0) return 0;
    if (n > (int)sizeof g_rdbuf) n = (int)sizeof g_rdbuf;
    while (n > 0 && g_rdbuf[n - 1] == 0) n--;           /* a padded reply */
    r = hrd_parse(g_rdbuf, (uint32_t)n, rd);
    if (r != HRD_OK || rd->i_x < 0 || rd->i_y < 0 || rd->nbuttons < 1 ||
        !rd->field[rd->i_x].relative) {
        klog(KLOG_INFO, "USB HID %4x:%4x interface %u: report descriptor not "
             "usable (%s) -- boot protocol", (uint32_t)d->vendor,
             (uint32_t)d->product, (uint32_t)num,
             r != HRD_OK ? hrd_strerror(r) : "no relative X/Y and button");
        return 0;
    }
    /* REPORT protocol, said out loud: some mice come up in boot. */
    if (usb_control(d, USB_DIR_OUT | USB_TYPE_CLASS | USB_RECIP_INTERFACE,
                    HID_REQ_SET_PROTOCOL, 1, num, 0, 0) < 0)
        return 0;
    return 1;
}

/* ── discovery ───────────────────────────────────────────────────────

   ── v0.9.2.1: EVERY INTERFACE, NOT THE FIRST ─────────────────────────

   The core configures a device on its FIRST interface (usb/core.c,
   want_if -1), and until this release that interface was the only one
   this driver looked at. A plain wired mouse or keyboard has one
   interface and never noticed.

   A wireless receiver has several. The common layout -- Logitech's,
   and most gaming receivers' -- is a boot keyboard on interface 0, a
   boot mouse on interface 1 and a vendor HID interface after them, and
   a gaming keyboard often puts its N-key-rollover report on a second,
   non-boot interface. Kyan's HP, 11 November: the mouse's receiver did
   nothing at all. Its first interface is not the mouse.

   So every configured device whose selected interface is HID is
   SURVEYED (usb_survey_config: reads the descriptor, selects nothing),
   and each boot keyboard or boot mouse interface in it is driven --
   claimed beside the others with usb_claim_interface() if the core did
   not already select it, the same call that lets usbmux and Apple
   Ethernet share one iPhone. An interface already claimed by an earlier
   pass keeps its endpoints: a rescan must not reconfigure a keyboard
   somebody is typing on. */
typedef struct {
    int n;
    struct { uint8_t num, sub, proto; } f[HID_MAX];
} hid_survey_t;

static void hid_survey_cb(void *ctx, uint8_t num, uint8_t alt, uint8_t nep,
                          uint8_t cls, uint8_t sub, uint8_t proto)
{
    hid_survey_t *s = (hid_survey_t *)ctx;
    (void)nep;
    if (alt != 0 || cls != 3) return;          /* HID, default setting */
    if (s->n >= HID_MAX) return;
    s->f[s->n].num = num; s->f[s->n].sub = sub; s->f[s->n].proto = proto;
    s->n++;
}

/* Bring up ONE interface of a device. 1 if it is now driven. */
static int hid_bind(usb_dev_t *d, uint8_t num, uint8_t sub, uint8_t proto)
{
    const usb_ep_t *e;
    hid_t *h;

    if (g_nhid >= HID_MAX) return 0;
    if (sub != HID_SUBCLASS_BOOT) {
        klog(KLOG_WARN, "USB HID %4x:%4x interface %u is not boot protocol; "
                        "this kernel has no report parser for it",
             (uint32_t)d->vendor, (uint32_t)d->product, (uint32_t)num);
        return 0;
    }
    if (proto != HID_PROTO_KEYBOARD && proto != HID_PROTO_MOUSE) return 0;

    e = usb_find_ep_if(d, num, USB_EP_INTR, 1);
    if (!e) {
        /* Not held yet: claim it beside what the device already has. */
        int r = usb_claim_interface(d, d->cfgidx, num, 0);
        if (r < 0) {
            klog(KLOG_WARN, "USB HID %4x:%4x interface %u could not be "
                            "claimed (%d)", (uint32_t)d->vendor,
                 (uint32_t)d->product, (uint32_t)num, (uint32_t)r);
            return 0;
        }
        e = usb_find_ep_if(d, num, USB_EP_INTR, 1);
    }
    if (!e) {
        klog(KLOG_WARN, "USB HID %4x:%4x interface %u has no interrupt IN "
                        "endpoint", (uint32_t)d->vendor, (uint32_t)d->product,
             (uint32_t)num);
        return 0;
    }

    /* Boot protocol, and report only on change. SET_IDLE is allowed
       to STALL -- plenty of devices do -- and that is not a failure,
       so its result is deliberately not checked. SET_PROTOCOL is.
       Both go to THIS interface: wIndex is the interface number. */
    usb_control(d, USB_DIR_OUT | USB_TYPE_CLASS | USB_RECIP_INTERFACE,
                HID_REQ_SET_IDLE, 0, num, 0, 0);
    if (proto == HID_PROTO_MOUSE && mouse_try_report(d, num, &g_rd[g_nhid])) {
        h = &g_hid[g_nhid++];
        memset(h, 0, sizeof *h);
        h->dev = d; h->ifnum = num; h->ep = e->addr; h->mps = e->mps;
        h->proto = proto; h->rp = 1;
        mouse_usb_attach();
        /* short: klog cuts a line at 80 columns, and the end is the point */
        klog(KLOG_OK, "USB mouse %4x:%4x interface %u: report protocol%s",
             (uint32_t)d->vendor, (uint32_t)d->product, (uint32_t)num,
             g_rd[g_nhid - 1].i_wheel >= 0 ? ", wheel" : ", no wheel");
        return 1;
    }
    if (usb_control(d, USB_DIR_OUT | USB_TYPE_CLASS | USB_RECIP_INTERFACE,
                    HID_REQ_SET_PROTOCOL, 0, num, 0, 0) < 0) {
        klog(KLOG_WARN, "USB HID %4x:%4x interface %u refused boot protocol",
             (uint32_t)d->vendor, (uint32_t)d->product, (uint32_t)num);
        return 0;
    }

    h = &g_hid[g_nhid++];
    memset(h, 0, sizeof *h);
    h->dev   = d;
    h->ifnum = num;
    h->ep    = e->addr;
    h->mps   = e->mps;
    h->proto = proto;

    if (h->proto == HID_PROTO_MOUSE) mouse_usb_attach();

    klog(KLOG_OK, "USB %s %4x:%4x interface %u on endpoint %2x, %u-byte reports",
         h->proto == HID_PROTO_KEYBOARD ? "keyboard" : "mouse",
         (uint32_t)d->vendor, (uint32_t)d->product, (uint32_t)num,
         (uint32_t)h->ep, (uint32_t)h->mps);
    return 1;
}

int usb_hid_init(void)
{
    int i, k;
    g_nhid = 0;
    /* Before the walk, not after: this function is re-run by
       `usb rescan` and by the hot-plug client, and a pointer count
       that survived a mouse being unplugged would keep claiming a
       cursor for a device that is gone. Same reason usbnet_release()
       runs before usb_enumerate(). */
    mouse_usb_forget_all();

    for (i = 0; i < usb_device_count() && g_nhid < HID_MAX; i++) {
        usb_dev_t *d = (usb_dev_t *)usb_device(i);
        hid_survey_t sv;

        if (!d || !d->valid || !d->config) continue;
        if (d->if_class != 3) continue;                  /* not HID     */

        memset(&sv, 0, sizeof sv);
        if (usb_survey_config(d, d->cfgidx, hid_survey_cb, &sv) < 0 || !sv.n) {
            /* The survey failed: drive the one interface the core chose,
               which is all this driver ever did before 0.9.2.1. */
            hid_bind(d, d->ifnum, d->if_subclass, d->if_protocol);
            continue;
        }
        for (k = 0; k < sv.n && g_nhid < HID_MAX; k++)
            hid_bind(d, sv.f[k].num, sv.f[k].sub, sv.f[k].proto);
    }
    return g_nhid;
}

/* ── polling ───────────────────────────────────────────────────────
   Called from drivers/keyboard.c's two read paths, so USB input is
   drained whenever anything asks for input. A device with nothing to
   report NAKs; on xHCI that comes back as a short or failed transfer
   and is simply nothing to do, which is why a non-positive result is
   not an error here. */
static int on_xhci(const usb_dev_t *d)
{
    const usb_hc_t *h = usb_hc(d->hc);
    return !h || h->kind == USB_HC_XHCI;
}

void usb_hid_poll(void)
{
    int i;
    uint8_t rep[64];
    /* v0.9.18: with the xHCI's interrupt working, an idle poll that no
       interrupt asked for is skipped -- but never for more than 20 ms,
       and data found by such a poll counts against the interrupt
       (xhci_gate_report). */
    extern int  xhci_events_maybe(void);
    extern void xhci_gate_report(int found_without_irq);
    extern uint32_t get_ticks(void);
    static uint32_t last_poll;
    int asked = xhci_events_maybe();
    uint32_t now = get_ticks();
    /* v0.9.21.9: only what is ON the xHCI can wait for its interrupt. A
       mouse on another controller, in a PC that has both, is looked at
       every time, and what it says is no proof against that interrupt. */
    int skip_x = !asked && (now - last_poll) < 2u;
    if (!skip_x) last_poll = now;
    int found = 0;

    for (i = 0; i < g_nhid; i++) {
        hid_t *h = &g_hid[i];
        /* v0.9.7: a report-protocol mouse's report is as long as its
           endpoint says, not the boot protocol's four bytes */
        int want = (h->proto == HID_PROTO_KEYBOARD) ? 8 : (h->rp ? (int)h->mps : 4);
        int r, on_x = on_xhci(h->dev);

        if (on_x && skip_x) continue;
        if (want > (int)h->mps) want = (int)h->mps;
        if (want > (int)sizeof rep) want = (int)sizeof rep;
        memset(rep, 0, sizeof rep);

        /* usb_intr_poll(), not usb_interrupt(): a keyboard with no key
           pressed NAKs, and on xHCI that is a transfer which never
           completes rather than one that fails. v0.8.5 waited a full
           second for it on every poll. (v0.8.5.1) */
        r = usb_intr_poll(h->dev, h->ep, 1, rep, want, (int)h->mps);
        if (r <= 0) continue;
        if (on_x) found = 1;

        if (h->proto == HID_PROTO_KEYBOARD) {
            if (r >= 8) keyboard_report(h, rep);
        } else if (h->rp) {
            mouse_report_rp(&g_rd[i], rep, r);
        } else {
            mouse_report(rep, r);
        }
    }
    if (!skip_x) xhci_gate_report(found && !asked);

    /* v0.9.21.1: the Caps Lock light, and Num Lock's (bit 0). A USB keyboard does not switch its own:
       it is told, with one byte (bit 1 is Caps Lock here; PS/2 has it in
       bit 2). Sent when it changes, once: a receiver that refuses it, or
       doesn't answer, is not asked again until the next change. */
    for (i = 0; i < g_nhid; i++) {
        static uint8_t led;
        uint8_t want = (uint8_t)((kbd_caps() ? 0x02 : 0x00) | (kbd_num() ? 0x01 : 0x00));
        hid_t *h = &g_hid[i];
        if (h->proto != HID_PROTO_KEYBOARD || h->leds == want) continue;
        h->leds = want; led = want;
        usb_control(h->dev, USB_DIR_OUT | USB_TYPE_CLASS | USB_RECIP_INTERFACE,
                    HID_REQ_SET_REPORT, 0x0200, h->ifnum, &led, 1);
    }
}

int usb_hid_count(void) { return g_nhid; }

/* ── v0.9.20.2: Bluetooth keyboards and mice ───────────────────────
   usb/bthost.c receives the same boot reports over the air (HID over
   L2CAP, or HID over GATT) and hands them in here, so a Bluetooth
   keyboard goes through the very key table, Windows-key and Alt+Tab
   handling as a USB one, and a mouse through drivers/mouse.c's one copy
   of the acceleration. Each Bluetooth keyboard keeps its own "last
   report", because key-up is found by comparing with it. */
static hid_t g_bt_kbd[4];
void hid_feed_keyboard(int slot, const uint8_t r[8])
{
    if (slot < 0 || slot >= 4) return;
    keyboard_report(&g_bt_kbd[slot], r);
}
void hid_feed_keyboard_reset(int slot)
{
    static const uint8_t none[8];
    if (slot < 0 || slot >= 4) return;
    keyboard_report(&g_bt_kbd[slot], none);     /* every key up */
    memset(&g_bt_kbd[slot], 0, sizeof g_bt_kbd[slot]);
}
void hid_feed_mouse(const uint8_t *r, int len)
{
    uint8_t b[4] = { 0, 0, 0, 0 };
    if (len < 3) return;
    memcpy(b, r, len > 4 ? 4 : (uint32_t)len);
    mouse_report(b, len > 4 ? 4 : len);
}
/* the pointer counts as there (a USB rescan clears the count) */
void hid_feed_mouse_attach(void)
{
    extern int mouse_usb_count(void) __attribute__((weak));   /* weak: tests/test_usbhid.c */
    if (!mouse_usb_count || mouse_usb_count() <= 0) mouse_usb_attach();
}

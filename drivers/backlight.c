/* drivers/backlight.c -- v0.9.15: the laptop panel's brightness.

   Kyan's list, 7 Dec: "brightness control". On the HP (Alder Lake, its
   south display on the PCH) the panel's backlight is a PWM in the GPU's
   register space, which i915 calls the CNP+ ("cnp_") backlight:

     0xC8250  BXT_BLC_PWM_CTL1   bit 31 enable, bit 29 polarity
     0xC8254  BXT_BLC_PWM_FREQ   the period, in PWM clocks
     0xC8258  BXT_BLC_PWM_DUTY   how much of it is on

   Brightness is DUTY/FREQ. Nothing is assumed: if the GPU is not Intel,
   the PWM is off, or the period reads as zero (a panel whose brightness
   goes over the DisplayPort AUX channel instead, or QEMU), it says
   "not available" and writes nothing. Never below 5 %: a black panel
   with no way to see the slider is worse than a dim one.

   Not tested on a real machine yet. */
#include "../include/types.h"
#include "../include/xedisp.h"
#include "../include/backlight.h"

#define BLC_CTL   0xC8250u
#define BLC_FREQ  0xC8254u
#define BLC_DUTY  0xC8258u
#define BLC_EN    (1u << 31)

static gfx_dev_t g_dev;
static int       g_state;            /* 0 not tried, 1 ok, -1 not available */
static const char *g_why = "not checked";

static uint32_t rd(uint32_t off) { return *(volatile uint32_t *)(uintptr_t)(g_dev.mmio + off); }
static void wr(uint32_t off, uint32_t v) { *(volatile uint32_t *)(uintptr_t)(g_dev.mmio + off) = v; }

static int ready(void)
{
    if (g_state) return g_state > 0;
    g_state = -1;
    if (gfx_open(&g_dev) != GFX_OK || !g_dev.mmio) { g_why = "no Intel graphics found"; return 0; }
    uint32_t ctl = rd(BLC_CTL), freq = rd(BLC_FREQ), duty = rd(BLC_DUTY);
    if (!(ctl & BLC_EN))  { g_why = "the panel's PWM is off (brightness may go over AUX)"; return 0; }
    if (!freq || freq == 0xFFFFFFFFu) { g_why = "the PWM has no period"; return 0; }
    if (duty > freq) { g_why = "the PWM reads back inconsistent"; return 0; }
    g_state = 1; g_why = "Intel PWM";
    return 1;
}

int backlight_get(void)
{
    if (!ready()) return -1;
    uint32_t f = rd(BLC_FREQ), d = rd(BLC_DUTY);
    if (!f) return -1;
    /* no 64-bit divide: scale both down until the product fits */
    while (f > 0x00FFFFFFu) { f >>= 1; d >>= 1; }
    return (int)((d * 100u + f / 2) / f);
}

int backlight_set(int pct)
{
    if (!ready()) return -1;
    if (pct < 5) pct = 5;
    if (pct > 100) pct = 100;
    uint32_t f = rd(BLC_FREQ), ff = f, sh = 0;
    while (ff > 0x00FFFFFFu) { ff >>= 1; sh++; }
    uint32_t d = ((ff * (uint32_t)pct) / 100u) << sh;
    if (d > f) d = f;
    wr(BLC_DUTY, d);
    return backlight_get();
}

const char *backlight_why(void) { ready(); return g_why; }

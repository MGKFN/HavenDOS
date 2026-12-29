/* shell/powermgr.c -- v0.9.18: what HavenDOS does about power.

   kernel/power.c says what the battery, charger, lid and power button are
   doing; this decides what that means:

     battery     warnings at 20, 10 and 5 percent while it runs down (once
                 each per discharge), shown on the desktop and in the log
     lid         closed: sleep (or turn the screen off, or nothing --
                 `power lid sleep|screen|nothing`); opened: wake
     power key   sleep; pressed while asleep, wake
     Start menu  Sleep, and the `sleep` command

   SLEEP. The HP's firmware decides whether S3 (suspend to RAM, the
   machine all but off) exists; Alder Lake laptops sold with Windows
   "Modern Standby" usually only offer s2idle, where the OS itself makes
   the machine quiet. HavenDOS does the s2idle kind, on every machine:
       the screen goes dark (backlight off, and black on screen),
       sound is muted, Wi-Fi leaves its network,
       the firmware is told (the Low Power S0 _DSM: "display off",
       "entering sleep") so it can drop the keyboard light and the like,
       the timer slows from 1000 to 100 ticks a second, and the processor
       halts between them -- no polling of USB, the network or the disk;
   and it wakes on the lid opening, the power key, or a key.
   Waking: the firmware is told, the screen and sound come back, Wi-Fi
   rejoins by itself (shell/wifimgr.c), and the lock screen asks for the
   password. `power` shows whether the firmware offers S3 as well.

   Everything here runs from idle waits (kpoll_sleep_ms and ui_idle call
   powermgr_service()), never from inside a kpoll client: sleep is a
   loop of its own and must not run with a driver's buffer held. */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/klog.h"
#include "../include/power.h"
#include "../include/vga.h"
#include "../include/wm.h"
#include "../include/task.h"
#include <uacpi/uacpi.h>
#include <uacpi/types.h>
#include <uacpi/utilities.h>
#include <uacpi/namespace.h>

extern void notif_push(const char *msg);
extern void toast_warning(const char *m);
extern void toast_info(const char *m);
extern int  backlight_get(void);
extern int  backlight_set(int pct);
extern int  snd_muted(void);
extern void snd_set_muted(int m);
extern int  snd_system(int which);
extern void sleep_ms(uint32_t ms);
extern int  keyboard_haschar(void);
extern int  keyboard_getchar(void);
extern int  kpoll_register(const char *name, uint32_t interval_ms, void (*fn)(void));
extern void pit_set_rate(uint32_t hz);
extern uint32_t tsc_khz(void);
extern void wifimgr_sleep(void);
extern void wifimgr_wake(void);
extern int  vga_wm_on(void);
extern int  vga_screen_w(void);
extern int  vga_screen_h(void);
extern void px_fill(int x, int y, int w, int h, uint32_t rgb);
extern void vga_wm_set_popup(int x, int y, int w, int h, void (*fn)(int, int, int, int));
extern void desktop_lock_screen(void);
extern int  vfs_read(const char *name, char *buf, uint32_t bufsz);
extern int  vfs_write(const char *name, const char *data, uint32_t size);
extern uint32_t get_ticks(void);

#define LID_SLEEP   0
#define LID_SCREEN  1
#define LID_NOTHING 2
static int g_lid_action = LID_SLEEP;
static int g_key_action = LID_SLEEP;   /* the power key: sleep or nothing */
static int g_loaded;

static volatile int g_want_sleep;       /* a reason is waiting */
static const char  *g_want_why = "";
static int g_sleeping, g_screen_off, g_saved_bl = -1;
static int g_last_lid = -1;
static uint32_t g_last_btn;
static int g_warned;                    /* bit 0: 20 %, 1: 10 %, 2: 5 % */
static uint32_t g_sleeps, g_last_sleep_s;
static const char *g_last_wake = "never slept";

/* ── nobody there ─────────────────────────────────────────────────────
   Settings > Security > "Lock when I'm away". Called from idle waits, like
   sleep, so it runs in the app that is in front; a task behind it leaves it
   to that one. A game or a film on the whole screen is not "away". */
extern int  cfg_lock_after(void), cfg_lock_saver(void), login_is_up(void), vga_wm_mode_of(int), vga_wm_front_slot(void);
extern int  boot_is_classic(void);
extern uint32_t keyboard_seen(void), mouse_seen(void);
static uint32_t g_seen_t;
static int g_in_saver, g_lock_due;
/* how long nobody has touched the keyboard or the mouse */
uint32_t user_idle_ticks(void)
{
    static uint32_t last;
    uint32_t now = get_ticks(), seen = keyboard_seen() + mouse_seen();
    if (seen != last) { last = seen; g_seen_t = now; }
    return now - g_seen_t;
}
static void autolock_now(void)
{
    g_lock_due = 0;
    if (login_is_up() || (!vga_wm_on() && !boot_is_classic())) return;
    klog(KLOG_INFO, "security: locked, nobody was there");
    desktop_lock_screen();
    g_seen_t = get_ticks();
}
static void autolock_service(void)
{
    uint32_t now = get_ticks(), idle = user_idle_ticks();
    int secs = cfg_lock_after();
    if (secs <= 0 || idle < (uint32_t)secs * 100u) return;
    if (g_in_saver) { g_lock_due = 1; return; }          /* it goes on; the password comes after it */
    if (login_is_up() || task_current() != task_front()) return;
    if (vga_wm_on() && vga_wm_mode_of(vga_wm_front_slot()) == WM_FULL) { g_seen_t = now; return; }
    autolock_now();
}
/* shell/screensaver.c: it begins, it is over */
void autolock_saver(int on)
{
    g_in_saver = on;
    if (on) { g_lock_due = cfg_lock_saver(); return; }
    if (g_lock_due) autolock_now();
}

static void load(void)
{
    char b[64];
    if (g_loaded) return;
    g_loaded = 1;
    int n = vfs_read(".power", b, sizeof b - 1);
    if (n <= 0) return;
    b[n] = 0;
    if (strstr(b, "lid=screen")) g_lid_action = LID_SCREEN;
    if (strstr(b, "lid=nothing")) g_lid_action = LID_NOTHING;
    if (strstr(b, "key=nothing")) g_key_action = LID_NOTHING;
}
static void save(void)
{
    char b[64];
    klog_snprintf(b, sizeof b, "lid=%s\nkey=%s\n",
                  g_lid_action == LID_SCREEN ? "screen" : g_lid_action == LID_NOTHING ? "nothing" : "sleep",
                  g_key_action == LID_NOTHING ? "nothing" : "sleep");
    vfs_write(".power", b, (uint32_t)strlen(b));
}

/* ── the firmware's Low Power S0 device (PNP0D80) ─────────────────────
   _DSM, Intel's UUID c4eb40a0-6cd2-11e2-bcfd-0800200c9a66, revision 0:
   3 display off, 4 display on, 5 entering sleep, 6 leaving it. The
   UUID goes in ACPI's mixed-endian byte order. */
static uacpi_namespace_node *g_lps0;
static int g_lps0_looked;
static uacpi_iteration_decision lps0_found(void *u, uacpi_namespace_node *n, uacpi_u32 d)
{ (void)u; (void)d; g_lps0 = n; return UACPI_ITERATION_DECISION_BREAK; }
static void lps0(int fn)
{
    static const uint8_t uuid[16] = { 0xa0,0x40,0xeb,0xc4, 0xd2,0x6c, 0xe2,0x11,
                                      0xbc,0xfd, 0x08,0x00,0x20,0x0c,0x9a,0x66 };
    if (!power_ready()) return;
    if (!g_lps0_looked) { g_lps0_looked = 1; uacpi_find_devices("PNP0D80", lps0_found, 0); }
    if (!g_lps0) return;
    uacpi_data_view dv; dv.const_bytes = uuid; dv.length = 16;
    uacpi_object *args[4];
    args[0] = uacpi_object_create_buffer(dv);
    args[1] = uacpi_object_create_integer(0);
    args[2] = uacpi_object_create_integer((uacpi_u64)fn);
    uacpi_object_array none = { 0, 0 };
    args[3] = uacpi_object_create_package(none);
    if (args[0] && args[1] && args[2] && args[3]) {
        uacpi_object_array a = { args, 4 };
        uacpi_object *ret = 0;
        uacpi_eval(g_lps0, "_DSM", &a, &ret);
        if (ret) uacpi_object_unref(ret);
    }
    for (int i = 0; i < 4; i++) if (args[i]) uacpi_object_unref(args[i]);
}

/* ── the screen ─────────────────────────────────────────────────────── */
static void black(int x0, int y0, int x1, int y1)
{
    (void)x0; (void)y0; (void)x1; (void)y1;
    px_fill(0, 0, vga_screen_w(), vga_screen_h(), 0);
}
static void screen_off(void)
{
    if (g_screen_off) return;
    g_screen_off = 1;
    g_saved_bl = backlight_get();
    if (g_saved_bl >= 0) backlight_set(0);
    if (vga_wm_on()) vga_wm_set_popup(0, 0, vga_screen_w(), vga_screen_h(), black);
    else vga_blank(1);
    lps0(3);
}
static void screen_on(void)
{
    if (!g_screen_off) return;
    g_screen_off = 0;
    lps0(4);
    if (vga_wm_on()) {
        /* v0.9.18.8: presses on the black screen were the window manager's
           (a panel is up); the one that woke it is not a click on whatever
           comes back under the pointer */
        extern int mouse_take_wm_clicks(int *x, int *y) __attribute__((weak));
        vga_wm_set_popup(0, 0, 0, 0, 0);
        if (mouse_take_wm_clicks) mouse_take_wm_clicks(0, 0);
    }
    else vga_blank(0);
    if (g_saved_bl >= 0) backlight_set(g_saved_bl > 5 ? g_saved_bl : 50);
}

/* ── sleep ──────────────────────────────────────────────────────────── */
#include "../include/alarms.h"
#include "../include/defender.h"
#include "../include/reminders.h"
static int g_in_sleep, g_said_wait;
#include "../include/bgjob.h"
extern void notif_push(const char *msg);
void powermgr_sleep(const char *why)
{
    if (g_in_sleep) return;
    /* v0.9.20.2: not in the middle of a download, a scan or an update.
       The wish is kept, and powermgr_service() comes back to it. */
    if (bg_any()) {
        if (!g_want_sleep || !g_said_wait) { g_said_wait = 1; notif_push("Sleep: as soon as the work behind is done"); }
        g_want_why = why; g_want_sleep = 1;
        return;
    }
    g_said_wait = 0;
    g_in_sleep = 1;
    g_want_sleep = 0;
    klog(KLOG_INFO, "power: going to sleep (%s)", why);
    int lid_at_start = power_lid_closed();
    uint32_t btn0 = power_button_presses();
    int was_muted = snd_muted();
    snd_set_muted(1);
    wifimgr_sleep();
    screen_off();
    lps0(5);
    while (keyboard_haschar()) keyboard_getchar();   /* the key that asked */
    int slow = tsc_khz() != 0;
    if (slow) pit_set_rate(100);
    g_sleeping = 1;
    g_sleeps++;
    uint32_t t0 = get_ticks();
    const char *woke = "a key";
    for (;;) {
        sleep_ms(100);                       /* halted between ticks */
        power_poll_now();
        if (power_button_presses() != btn0) { woke = "the power key"; break; }
        int lid = power_lid_closed();
        if (lid_at_start == 1 && lid == 0) { woke = "the lid opening"; break; }
        if (lid_at_start != 1 && lid == 1) lid_at_start = 1;   /* closed while asleep */
        if (alarms_wake()) { woke = "an alarm"; break; }          /* v0.9.21 */
        if (keyboard_haschar()) {
            if (lid_at_start == 1 && lid == 1) { while (keyboard_haschar()) keyboard_getchar(); continue; }
            woke = "a key"; break;
        }
    }
    g_sleeping = 0;
    if (slow) pit_set_rate(1000);
    g_last_sleep_s = (get_ticks() - t0) / 100u;
    g_last_wake = woke;
    lps0(6);
    while (keyboard_haschar()) keyboard_getchar();
    screen_on();
    snd_set_muted(was_muted);
    wifimgr_wake();
    g_last_lid = power_lid_closed();
    g_last_btn = power_button_presses();
    klog(KLOG_INFO, "power: awake after %u s (woken by %s)", g_last_sleep_s, woke);
    g_in_sleep = 0;
    alarms_service();                        /* before the lock screen, which is in the way of it */
    { extern int boot_is_classic(void);
      if (vga_wm_on() || boot_is_classic()) desktop_lock_screen(); }
}

void powermgr_request_sleep(const char *why) { g_want_sleep = 1; g_want_why = why; }

/* From idle waits: act on a request. */
void powermgr_service(void)
{
    alarms_service();                        /* v0.9.21 */
    reminders_service();                     /* v0.9.21.2 */
    hdef_service();                          /* v0.9.21.6 */
    if (g_want_sleep && !g_in_sleep) powermgr_sleep(g_want_why);
    if (!g_in_sleep) autolock_service();
}

/* ── the kpoll client: notice things, ask for sleep, warn ─────────────── */
static void powermgr_work(void)
{
    if (!power_ready() || g_in_sleep) return;
    load();
    int lid = power_lid_closed();
    if (g_last_lid < 0) g_last_lid = lid;
    if (lid != g_last_lid) {
        g_last_lid = lid;
        if (lid == 1) {
            if (g_lid_action == LID_SLEEP) powermgr_request_sleep("the lid was closed");
            else if (g_lid_action == LID_SCREEN) screen_off();
        } else if (lid == 0) {
            screen_on();
        }
    }
    uint32_t b = power_button_presses();
    if (b != g_last_btn) {
        g_last_btn = b;
        if (g_key_action == LID_SLEEP) powermgr_request_sleep("the power key");
    }
    int pct = power_battery_percent();
    if (pct >= 0) {
        if (power_charging() || power_on_ac() == 1 || !power_discharging()) {
            if (pct > 22) g_warned = 0;
        } else {
            static char m[96];
            int bit = pct <= 5 ? 4 : pct <= 10 ? 2 : pct <= 20 ? 1 : 0;
            if (bit && !(g_warned & bit)) {
                g_warned |= bit | (bit - 1);
                int mins = power_minutes_left();
                if (mins >= 0)
                    klog_snprintf(m, sizeof m, "Battery at %d%% (about %d min left). Plug in the charger.", pct, mins);
                else
                    klog_snprintf(m, sizeof m, "Battery at %d%%. Plug in the charger.", pct);
                notif_push(m);
                toast_warning(m);
                snd_system(2);
                klog(KLOG_WARN, "power: %s", m);
            }
        }
    }
}

void powermgr_init(void)
{
    { extern void kpoll_set_idle_hook(void (*fn)(void)); kpoll_set_idle_hook(powermgr_service); }
    alarms_init();
    hdef_start();                            /* v0.9.21.6 */
    if (!power_ready()) return;
    load();
    g_last_lid = power_lid_closed();
    g_last_btn = power_button_presses();
    kpoll_register("power ui", 500, powermgr_work);  /* kpoll-site-ok: the lid, the power key and battery warnings, once at boot */
}

int powermgr_sleeping(void) { return g_sleeping; }
/* Settings > Power: 0 sleep, 1 screen off (the lid only), 2 nothing */
int  powermgr_lid(void) { load(); return g_lid_action; }
void powermgr_set_lid(int a) { load(); g_lid_action = a; save(); }
int  powermgr_key(void) { load(); return g_key_action; }
void powermgr_set_key(int a) { load(); g_key_action = a; save(); }

/* ── `power`, `battery`, `sleep` ─────────────────────────────────────── */
static void say(const char *s) { vga_puts(s); vga_puts("\n"); }

void battery_cmd(void)
{
    char b[96];
    if (!power_ready()) { vga_printf("ACPI is not running: %s\n", power_why()); return; }
    power_poll_now();
    int pct = power_battery_percent();
    if (pct < 0) { say("No battery found (a desktop PC, or the firmware does not describe one)."); }
    else {
        int mins = power_minutes_left();
        klog_snprintf(b, sizeof b, "Battery %d%%, %s", pct,
                      power_charging() ? "charging" :
                      power_on_ac() == 1 ? "plugged in" : "on battery");
        vga_puts(b);
        if (mins >= 0 && !power_charging()) vga_printf(", about %d h %02d min left", mins / 60, mins % 60);
        vga_puts("\n");
    }
}

void power_cmd(const char *a1, const char *a2)
{
    load();
    if (!strcmp(a1, "lid") && a2[0]) {
        if (!strcmp(a2, "sleep")) g_lid_action = LID_SLEEP;
        else if (!strcmp(a2, "screen")) g_lid_action = LID_SCREEN;
        else if (!strcmp(a2, "nothing")) g_lid_action = LID_NOTHING;
        else { say("power lid sleep|screen|nothing"); return; }
        save();
        vga_printf("Closing the lid now: %s.\n", a2);
        return;
    }
    if (!strcmp(a1, "key") && a2[0]) {
        g_key_action = !strcmp(a2, "nothing") ? LID_NOTHING : LID_SLEEP;
        save();
        vga_printf("The power key now: %s.\n", g_key_action == LID_SLEEP ? "sleep" : "nothing");
        return;
    }
    if (!strcmp(a1, "log")) { extern void acpi_host_set_log(int); acpi_host_set_log(1); say("ACPI messages go to the log now (`dmesg`)."); return; }
    power_describe(say);
    vga_printf("sleep         s2idle (screen off, CPU halted); %s\n",
               power_s3_offered() ? "the firmware also offers S3" : "no S3 in this firmware");
    vga_printf("slept         %u time(s), last %u s, woken by %s\n",
               g_sleeps, g_last_sleep_s, g_last_wake);
    vga_printf("lid closed    %s     power key  %s\n",
               g_lid_action == LID_SLEEP ? "sleep" : g_lid_action == LID_SCREEN ? "screen off" : "nothing",
               g_key_action == LID_SLEEP ? "sleep" : "nothing");
}

void sleep_cmd(void)
{
    say("Going to sleep. Open the lid, press the power key or any key to wake.");
    sleep_ms(600);
    powermgr_sleep("the sleep command");
    say("Awake.");
}

/* ── `irq`: which devices interrupt, and how often ───────────────────── */
#include "../include/msi.h"
extern void xhci_set_gate(int on);
extern int  xhci_gate(void);

void irq_cmd(const char *a1)
{
    if (!strcmp(a1, "poll")) { xhci_set_gate(0); say("USB is polled every tick again (until the next boot)."); return; }
    if (!strcmp(a1, "on"))   { xhci_set_gate(1); say("USB waits for its interrupt again."); return; }
    vga_printf("local APIC    %s\n", lapic_ok() ? "on (MSI available)" : "off (everything is polled)");
    { extern int lapic_timer_active(void);
      vga_printf("timer tick    %s\n", lapic_timer_active() ? "the APIC timer (the PIT stopped)" : "the PIT"); }
    { extern int cpu_rest_cstate(void); extern uint32_t cpu_rest_hint(void);
      extern int cpu_speed_shift(void); extern uint32_t cpu_speed_epp(void);
      int cs = cpu_rest_cstate();
      extern int cpu_rest_mwait(void);
      if (cpu_rest_mwait()) vga_printf("cpu rest      C%d when idle (MWAIT %x)\n", cs, cpu_rest_hint());
      else                  vga_printf("cpu rest      C1 when idle (hlt)\n");
      if (cpu_speed_shift())
          vga_printf("cpu speed     Speed Shift on%s\n", cpu_speed_epp() == 0x80 ? ", balanced" : "");
      else vga_printf("cpu speed     fixed (no Speed Shift)\n"); }
    int n = 0;
    for (int s = 0; s < MSI_SLOTS; s++) {
        const char *nm = msi_name(s);
        if (!nm || !nm[0]) continue;
        vga_printf("vector 0x%x   %-12s %u interrupt(s)\n", MSI_VEC_BASE + s, nm, msi_count(s));
        n++;
    }
    if (!n) say("No device uses MSI.");
    vga_printf("USB polling   %s\n", xhci_gate() ? "only when the controller signals (or every 20 ms)" : "every tick");
    say("`irq poll` goes back to polling USB every tick; `irq on` undoes it.");
}

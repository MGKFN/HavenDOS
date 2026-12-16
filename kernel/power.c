/* kernel/power.c -- v0.9.18: battery, charger, lid and buttons, from ACPI.

   Roadmap 0.9.18, "Battery and power": battery level and charging from
   ACPI in the tray; low-battery warning; lid close turns the screen off.

   A laptop does not have a battery register. The firmware's DSDT has a
   battery DEVICE (PNP0C0A) whose methods -- _BIF/_BIX for the design,
   _BST for "now" -- read the embedded controller, the small chip that
   actually talks to the battery. So:

     kernel/acpi_host.c   uACPI's view of the machine
     this file            the embedded controller (ACPI spec ch. 12: two
                          I/O ports, five commands), then the devices:
                          batteries, the charger (ACPI0003), the lid
                          (PNP0C0D), the power button (fixed event or
                          PNP0C0C) and Notify()s from the firmware
     shell/powermgr.c     what HavenDOS does about them

   POLLED, LIKE EVERYTHING HERE. The "power" kpoll client (250 ms) plays
   the SCI interrupt: it lets uACPI look at the GPE and fixed-event status
   bits, answers the embedded controller's queries (_Qxx), and runs the
   deferred work. The lid is read every half second, the charger every two
   and the battery every ten -- sooner when the firmware says it changed.

   `noacpi` on the boot line leaves all of this out; `acpi` shows what was
   found. */
#include "../include/types.h"
#include "../include/io.h"
#include "../include/klog.h"
#include "../include/power.h"
#include <uacpi/uacpi.h>
#include <uacpi/tables.h>
#include <uacpi/acpi.h>
#include <uacpi/event.h>
#include <uacpi/notify.h>
#include <uacpi/opregion.h>
#include <uacpi/resources.h>
#include <uacpi/utilities.h>
#include <uacpi/namespace.h>
#include <uacpi/sleep.h>

extern void     udelay(uint32_t us);
extern uint32_t kpoll_ticks(void);
extern int      kpoll_register(const char *name, uint32_t interval_ms, void (*fn)(void));
extern void     acpi_host_poll_sci(void);
extern void     acpi_host_run_work(void);

static int      g_state;            /* 0 not tried, 1 running, -1 failed/off */
static char     g_why[96] = "not started";

/* ── the embedded controller ─────────────────────────────────────────── */
#define EC_OBF   0x01
#define EC_IBF   0x02
#define EC_SCI   0x20
#define EC_RD    0x80
#define EC_WR    0x81
#define EC_QR    0x84

static uint16_t g_ec_data, g_ec_cmd;
static int      g_ec_ok, g_ec_glk, g_ec_gpe = -1;
static uacpi_namespace_node *g_ec_node;
static uint32_t g_ec_timeouts, g_ec_queries;
static volatile int g_ec_event;

/* v0.9.18.1: an EC that does not answer must not cost the machine its
   CPU. Kyan's HP sat at 80% busy with ACPI on: every wait was allowed
   ~100 ms of spinning, several times a second. Now one wait is 20 ms at
   most, and after 3 failed transactions in a row the EC is left alone
   for 5 s (its reads fail at once) before it is tried again. */
extern uint64_t pit_ns_since_boot(void);
static uint32_t pit_us(void) { return (uint32_t)(pit_ns_since_boot() / 1000u); }
static uint32_t g_ec_fail_run, g_ec_rest_until, g_ec_rests;
static int ec_resting(void)
{
    if (!g_ec_rest_until) return 0;
    if ((int32_t)(pit_us() - g_ec_rest_until) < 0) return 1;
    g_ec_rest_until = 0;
    return 0;
}
static uint32_t g_ec_to_in, g_ec_to_out, g_ec_flushed;
static int ec_wait(uint8_t mask, uint8_t want)
{
    for (int i = 0; i < 4000; i++) {           /* ~20 ms */
        if ((inb(g_ec_cmd) & mask) == want) return 1;
        udelay(5);
    }
    g_ec_timeouts++;
    if (mask == EC_OBF) g_ec_to_out++; else g_ec_to_in++;
    return 0;
}
/* A byte left in the output buffer by a transaction that timed out (or
   by the firmware's own SMM code) would be read as the answer to the
   next one, and every later transaction would be one step out. Read it
   away first, as Linux's EC driver does. */
static void ec_flush(void)
{
    for (int i = 0; i < 16 && (inb(g_ec_cmd) & EC_OBF); i++) {
        (void)inb(g_ec_data);
        g_ec_flushed++;
        udelay(5);
    }
}
static int ec_done(int ok)
{
    if (ok) { g_ec_fail_run = 0; return 1; }
    if (++g_ec_fail_run >= 3) {
        g_ec_fail_run = 0;
        g_ec_rest_until = pit_us() + 5000000u;
        if (!g_ec_rest_until) g_ec_rest_until = 1;
        if (g_ec_rests++ < 5)
            klog(KLOG_WARN, "power: the embedded controller does not answer (%u timeouts); left alone for 5 s", g_ec_timeouts);
    }
    return 0;
}
static int ec_read_raw(uint8_t addr, uint8_t *v);
static int ec_write_raw(uint8_t addr, uint8_t v);
/* v0.9.18.3: every EC access that failed, refusals while resting too.
   A method evaluated while this moved read garbage, so its answer is
   thrown away and the last good one kept (see ec_mark/ec_clean). */
static uint32_t g_ec_fails;
static int ec_read(uint8_t addr, uint8_t *v)
{
    if (ec_resting() || !ec_done(ec_read_raw(addr, v))) { g_ec_fails++; *v = 0; return 0; }
    return 1;
}
static int ec_write(uint8_t addr, uint8_t v)
{
    if (ec_resting() || !ec_done(ec_write_raw(addr, v))) { g_ec_fails++; return 0; }
    return 1;
}
static uint32_t ec_mark(void) { return g_ec_fails; }
static int ec_clean(uint32_t mark) { return g_ec_fails == mark; }
static int ec_read_raw(uint8_t addr, uint8_t *v)
{
    ec_flush();
    if (!ec_wait(EC_IBF, 0)) return 0;
    outb(g_ec_cmd, EC_RD);
    if (!ec_wait(EC_IBF, 0)) return 0;
    outb(g_ec_data, addr);
    if (!ec_wait(EC_OBF, EC_OBF)) return 0;
    *v = inb(g_ec_data);
    return 1;
}
static int ec_write_raw(uint8_t addr, uint8_t v)
{
    ec_flush();
    if (!ec_wait(EC_IBF, 0)) return 0;
    outb(g_ec_cmd, EC_WR);
    if (!ec_wait(EC_IBF, 0)) return 0;
    outb(g_ec_data, addr);
    if (!ec_wait(EC_IBF, 0)) return 0;
    outb(g_ec_data, v);
    return ec_wait(EC_IBF, 0);
}

static uacpi_status ec_handler(uacpi_region_op op, uacpi_handle data)
{
    if (op == UACPI_REGION_OP_ATTACH || op == UACPI_REGION_OP_DETACH) return UACPI_STATUS_OK;
    if (op != UACPI_REGION_OP_READ && op != UACPI_REGION_OP_WRITE) return UACPI_STATUS_INVALID_ARGUMENT;
    uacpi_region_rw_data *rw = (uacpi_region_rw_data *)data;
    uint32_t seq = 0;
    int locked = g_ec_glk && uacpi_acquire_global_lock(0xFFFF, &seq) == UACPI_STATUS_OK;
    uacpi_status st = UACPI_STATUS_OK;
    if (op == UACPI_REGION_OP_READ) {
        uint64_t v = 0;
        for (int i = 0; i < rw->byte_width; i++) {
            uint8_t b = 0;
            if (!ec_read((uint8_t)(rw->offset + i), &b)) { st = UACPI_STATUS_HARDWARE_TIMEOUT; break; }
            v |= (uint64_t)b << (8 * i);
        }
        rw->value = v;
    } else {
        for (int i = 0; i < rw->byte_width; i++)
            if (!ec_write((uint8_t)(rw->offset + i), (uint8_t)(rw->value >> (8 * i)))) {
                st = UACPI_STATUS_HARDWARE_TIMEOUT; break;
            }
    }
    if (locked) uacpi_release_global_lock(seq);
    return st;
}

static uacpi_interrupt_ret ec_gpe(uacpi_handle ctx, uacpi_namespace_node *dev, uacpi_u16 idx)
{
    (void)ctx; (void)dev; (void)idx;
    g_ec_event = 1;
    return UACPI_GPE_REENABLE | UACPI_INTERRUPT_HANDLED;
}

/* The EC says it has something (SCI_EVT): ask what, and run _Qxx. */
static void ec_queries(void)
{
    if (!g_ec_ok || !g_ec_node || ec_resting()) return;
    for (int n = 0; n < 8; n++) {
        /* v0.9.18.3: query only while the EC itself says SCI_EVT, as
           Linux does. The GPE alone is no reason: an EC with nothing
           queued may never answer a query, and each one was a timeout. */
        uint8_t st = inb(g_ec_cmd);
        g_ec_event = 0;
        if (!(st & EC_SCI)) break;
        ec_flush();
        if (!ec_done(ec_wait(EC_IBF, 0))) break;
        outb(g_ec_cmd, EC_QR);
        if (!ec_done(ec_wait(EC_OBF, EC_OBF))) break;
        uint8_t q = inb(g_ec_data);
        if (!q) break;
        static const char hx[] = "0123456789ABCDEF";
        char name[5] = { '_', 'Q', hx[q >> 4], hx[q & 15], 0 };
        g_ec_queries++;
        uacpi_execute_simple(g_ec_node, name);
    }
}

typedef struct { uint16_t port[2]; int n; } ports_t;
static uacpi_iteration_decision ec_res(void *user, uacpi_resource *r)
{
    ports_t *p = (ports_t *)user;
    if (p->n < 2) {
        if (r->type == UACPI_RESOURCE_TYPE_IO) p->port[p->n++] = r->io.minimum;
        else if (r->type == UACPI_RESOURCE_TYPE_FIXED_IO) p->port[p->n++] = r->fixed_io.address;
    }
    return UACPI_ITERATION_DECISION_CONTINUE;
}
static uacpi_iteration_decision ec_found(void *user, uacpi_namespace_node *node, uacpi_u32 depth)
{
    (void)user; (void)depth;
    if (g_ec_node) return UACPI_ITERATION_DECISION_BREAK;
    ports_t p = { {0, 0}, 0 };
    uacpi_for_each_device_resource(node, "_CRS", ec_res, &p);
    if (p.n < 2) return UACPI_ITERATION_DECISION_CONTINUE;
    g_ec_data = p.port[0]; g_ec_cmd = p.port[1];
    g_ec_node = node;
    return UACPI_ITERATION_DECISION_BREAK;
}

static void ec_setup_ecdt(void)
{
    uacpi_table t;
    if (uacpi_table_find_by_signature("ECDT", &t) != UACPI_STATUS_OK) return;
    struct acpi_ecdt *e = (struct acpi_ecdt *)t.ptr;
    if (e->ec_control.address_space_id == 1 && e->ec_data.address_space_id == 1 &&
        e->ec_control.address && e->ec_data.address) {
        g_ec_cmd = (uint16_t)e->ec_control.address;
        g_ec_data = (uint16_t)e->ec_data.address;
        g_ec_gpe = e->gpe_bit;
        if (uacpi_install_address_space_handler(uacpi_namespace_root(),
                UACPI_ADDRESS_SPACE_EMBEDDED_CONTROLLER, ec_handler, 0) == UACPI_STATUS_OK) {
            g_ec_ok = 1;
            klog(KLOG_OK, "power: embedded controller from the ECDT, ports %x/%x",
                 (uint32_t)g_ec_data, (uint32_t)g_ec_cmd);
        }
    }
    uacpi_table_unref(&t);
}

static void ec_setup_namespace(void)
{
    uacpi_find_devices("PNP0C09", ec_found, 0);
    if (!g_ec_node) return;
    uint64_t v;
    if (uacpi_eval_simple_integer(g_ec_node, "_GLK", &v) == UACPI_STATUS_OK) g_ec_glk = v != 0;
    if (uacpi_eval_simple_integer(g_ec_node, "_GPE", &v) == UACPI_STATUS_OK) g_ec_gpe = (int)v;
    if (!g_ec_ok) {
        if (uacpi_install_address_space_handler(g_ec_node,
                UACPI_ADDRESS_SPACE_EMBEDDED_CONTROLLER, ec_handler, 0) == UACPI_STATUS_OK) {
            g_ec_ok = 1;
            klog(KLOG_OK, "power: embedded controller at ports %x/%x%s",
                 (uint32_t)g_ec_data, (uint32_t)g_ec_cmd, g_ec_glk ? ", global lock" : "");
        }
    }
}

static void ec_setup_gpe(void)
{
    if (!g_ec_ok || g_ec_gpe < 0) return;
    if (uacpi_install_gpe_handler(UACPI_NULL, (uacpi_u16)g_ec_gpe, UACPI_GPE_TRIGGERING_EDGE,
                                  ec_gpe, 0) == UACPI_STATUS_OK)
        uacpi_enable_gpe(UACPI_NULL, (uacpi_u16)g_ec_gpe);
}

/* ── the devices ─────────────────────────────────────────────────────── */
#define MAXBAT 2
static uacpi_namespace_node *g_bat[MAXBAT];
static int g_nbat;
static uacpi_namespace_node *g_ac, *g_lid, *g_pbtn, *g_hidd;

static struct {
    int      present;
    int      gone_seen;         /* "not present" answers in a row */
    int      info_dirty;        /* the firmware said the design data changed */
    uint32_t unit_mw;           /* 1 = mW/mWh, 0 = mA/mAh */
    uint32_t design, full, warn, low, voltage;
    uint32_t state, rate, remain;
    char     model[24];
} g_b[MAXBAT];

static int  g_ac_online = -1;
static int  g_lid_closed = -1;
static volatile uint32_t g_btn_presses;
static volatile int g_bat_dirty = 1, g_ac_dirty = 1, g_lid_dirty = 1;
static uint32_t g_notifies;
static uint32_t g_last_bat, g_last_ac, g_last_lid;

static uacpi_iteration_decision bat_found(void *u, uacpi_namespace_node *n, uacpi_u32 d)
{ (void)u; (void)d; if (g_nbat < MAXBAT) g_bat[g_nbat++] = n; return UACPI_ITERATION_DECISION_CONTINUE; }
static uacpi_iteration_decision one_found(void *u, uacpi_namespace_node *n, uacpi_u32 d)
{ (void)d; uacpi_namespace_node **out = (uacpi_namespace_node **)u; if (!*out) *out = n; return UACPI_ITERATION_DECISION_BREAK; }

static uint32_t pkg_int(uacpi_object_array *a, uacpi_size i)
{
    uint64_t v = 0;
    if (i < a->count) uacpi_object_get_integer(a->objects[i], &v);
    return (uint32_t)v;
}
static void pkg_str(uacpi_object_array *a, uacpi_size i, char *out, int max)
{
    out[0] = 0;
    if (i >= a->count) return;
    uacpi_data_view dv;
    if (uacpi_object_get_string_or_buffer(a->objects[i], &dv) != UACPI_STATUS_OK) return;
    int k = 0;
    for (uacpi_size j = 0; j < dv.length && k < max - 1; j++) {
        char c = dv.const_text[j];
        if (!c) break;
        if (c >= 32 && c < 127) out[k++] = c;
    }
    out[k] = 0;
}

/* v0.9.18.3: the battery icon came and went on the HP. A notify 0x81
   cleared "present" and the re-read ran while the EC was failing, so the
   battery was "gone" until the next good read. Now nothing read through
   a failing EC is believed, and "not present" must be said twice. */
static void bat_info_raw(int i);
static void bat_info(int i)
{
    typeof(g_b[0]) keep = g_b[i];
    uint32_t m = ec_mark();
    bat_info_raw(i);
    if (!ec_clean(m)) { g_b[i] = keep; return; }          /* garbage: keep what we had */
    if (!g_b[i].present && keep.present && ++keep.gone_seen < 2) { g_b[i] = keep; return; }
    g_b[i].gone_seen = 0;
    g_b[i].info_dirty = 0;
}
static void bat_info_raw(int i)
{
    uacpi_object *o = 0;
    uacpi_object_array a;
    uint32_t sta = 0;
    g_b[i].present = 0;
    if (uacpi_eval_sta(g_bat[i], &sta) == UACPI_STATUS_OK && !(sta & 0x10)) return;
    if (uacpi_eval_simple_package(g_bat[i], "_BIX", &o) == UACPI_STATUS_OK &&
        uacpi_object_get_package(o, &a) == UACPI_STATUS_OK && a.count >= 13) {
        g_b[i].unit_mw = pkg_int(&a, 1) == 0;
        g_b[i].design  = pkg_int(&a, 2);
        g_b[i].full    = pkg_int(&a, 3);
        g_b[i].voltage = pkg_int(&a, 5);
        g_b[i].warn    = pkg_int(&a, 6);
        g_b[i].low     = pkg_int(&a, 7);
        pkg_str(&a, 16, g_b[i].model, sizeof g_b[i].model);
        g_b[i].present = 1;
    } else {
        if (o) { uacpi_object_unref(o); o = 0; }
        if (uacpi_eval_simple_package(g_bat[i], "_BIF", &o) == UACPI_STATUS_OK &&
            uacpi_object_get_package(o, &a) == UACPI_STATUS_OK && a.count >= 9) {
            g_b[i].unit_mw = pkg_int(&a, 0) == 0;
            g_b[i].design  = pkg_int(&a, 1);
            g_b[i].full    = pkg_int(&a, 2);
            g_b[i].voltage = pkg_int(&a, 4);
            g_b[i].warn    = pkg_int(&a, 5);
            g_b[i].low     = pkg_int(&a, 6);
            pkg_str(&a, 9, g_b[i].model, sizeof g_b[i].model);
            g_b[i].present = 1;
        }
    }
    if (o) uacpi_object_unref(o);
    if (g_b[i].full == 0 || g_b[i].full == 0xFFFFFFFFu) g_b[i].full = g_b[i].design;
}

static void bat_status(int i)
{
    uacpi_object *o = 0;
    uacpi_object_array a;
    if (!g_b[i].present || g_b[i].info_dirty) bat_info(i);
    if (!g_b[i].present) return;
    uint32_t m = ec_mark();
    if (uacpi_eval_simple_package(g_bat[i], "_BST", &o) == UACPI_STATUS_OK &&
        uacpi_object_get_package(o, &a) == UACPI_STATUS_OK && a.count >= 4 && ec_clean(m)) {
        g_b[i].state  = pkg_int(&a, 0);
        g_b[i].rate   = pkg_int(&a, 1);
        g_b[i].remain = pkg_int(&a, 2);
        uint32_t v = pkg_int(&a, 3);
        if (v && v != 0xFFFFFFFFu) g_b[i].voltage = v;
    }
    if (o) uacpi_object_unref(o);
}

static void read_ac(void)
{
    uint64_t v;
    uint32_t m = ec_mark();
    if (g_ac && uacpi_eval_simple_integer(g_ac, "_PSR", &v) == UACPI_STATUS_OK && ec_clean(m))
        g_ac_online = v != 0;
}
static void read_lid(void)
{
    uint64_t v;
    uint32_t m = ec_mark();
    if (g_lid && uacpi_eval_simple_integer(g_lid, "_LID", &v) == UACPI_STATUS_OK && ec_clean(m))
        g_lid_closed = v == 0;
}

static uacpi_status on_notify(uacpi_handle ctx, uacpi_namespace_node *node, uacpi_u64 value)
{
    (void)ctx;
    g_notifies++;
    for (int i = 0; i < g_nbat; i++) if (node == g_bat[i]) { g_bat_dirty = 1; if (value == 0x81) g_b[i].info_dirty = 1; }
    if (node == g_ac)  { g_ac_dirty = 1; g_bat_dirty = 1; }
    if (node == g_lid) g_lid_dirty = 1;
    if (node == g_pbtn && value == 0x80) g_btn_presses++;
    if (node == g_hidd && value == 0xCE) g_btn_presses++;     /* Intel HID: power button down */
    return UACPI_STATUS_OK;
}

static uacpi_interrupt_ret on_power_button(uacpi_handle ctx)
{
    (void)ctx;
    g_btn_presses++;
    return UACPI_INTERRUPT_HANDLED;
}

/* ── the poll ─────────────────────────────────────────────────────────── */
static int g_in_work;
/* v0.9.18.1: what the ACPI work costs, so `power` can say, and a budget:
   after a slow round the next one waits 20x as long as it took, so the
   firmware's methods get at most ~5% of the CPU whatever they do. */
static uint32_t g_work_us, g_work_max_us, g_work_runs, g_work_since;
static uint32_t g_part_us[4], g_part_max[4];     /* events, lid, charger, battery */
static uint32_t g_work_next, g_slow_logged;
static void part_done(int k, uint32_t *t)
{
    uint32_t n = pit_us(), d = n - *t;
    g_part_us[k] += d;
    if (d > g_part_max[k]) g_part_max[k] = d;
    *t = n;
}
static void power_work(void)
{
    if (g_state != 1 || g_in_work) return;
    uint32_t now = kpoll_ticks();               /* 10 ms each */
    if (g_work_next && (int32_t)(now - g_work_next) < 0) return;
    g_in_work = 1;
    uint32_t t0 = pit_us(), t = t0;
    if (!g_work_since) g_work_since = t0;
    acpi_host_poll_sci();
    ec_queries();
    acpi_host_run_work();
    part_done(0, &t);
    if (g_lid && (g_lid_dirty || now - g_last_lid >= 50u)) { g_lid_dirty = 0; g_last_lid = now; read_lid(); }
    part_done(1, &t);
    if (g_ac && (g_ac_dirty || now - g_last_ac >= 200u)) { g_ac_dirty = 0; g_last_ac = now; read_ac(); }
    part_done(2, &t);
    /* a firmware that keeps saying "the battery changed" gets one read
       every 5 s, not one per round (v0.9.18.6: was 2 s; on the HP one
       battery read takes ~52 ms and the events never stop) */
    if (g_nbat && ((g_bat_dirty && now - g_last_bat >= 500u) || now - g_last_bat >= 1000u)) {
        g_bat_dirty = 0; g_last_bat = now;
        for (int i = 0; i < g_nbat; i++) bat_status(i);
    }
    part_done(3, &t);
    uint32_t cost = t - t0;
    g_work_us += cost; g_work_runs++;
    if (cost > g_work_max_us) g_work_max_us = cost;
    g_work_next = 0;
    if (cost > 10000u) {
        uint32_t wait = cost / 500u;             /* 20x the cost, in 10 ms ticks */
        if (wait > 1000u) wait = 1000u;
        g_work_next = now + wait;
        if (!g_work_next) g_work_next = 1;
        if (g_slow_logged++ < 5)
            klog(KLOG_WARN, "power: ACPI work took %u ms (events %u, lid %u, charger %u, battery %u ms max); next in %u ms",
                 cost / 1000u, g_part_max[0] / 1000u, g_part_max[1] / 1000u, g_part_max[2] / 1000u,
                 g_part_max[3] / 1000u, wait * 10u);
    }
    g_in_work = 0;
}
void power_poll_now(void) { power_work(); }

static int g_off;
void power_set_off(void) { g_off = 1; }

void power_init(void)
{
    if (g_state) return;
    g_state = -1;
    if (g_off) { klog(KLOG_INFO, "power: ACPI left out (noacpi)"); return; }
    uacpi_status st = uacpi_initialize(0);
    if (st != UACPI_STATUS_OK) {
        klog_snprintf(g_why, sizeof g_why, "the ACPI tables could not be read (%s)", uacpi_status_to_string(st));
        klog(KLOG_WARN, "power: %s", g_why);
        return;
    }
    { extern int lapic_timer_takeover(const char *); lapic_timer_takeover("when ACPI was switched on"); }
    ec_setup_ecdt();
    st = uacpi_namespace_load();
    if (st != UACPI_STATUS_OK) {
        klog_snprintf(g_why, sizeof g_why, "the firmware's AML did not load (%s)", uacpi_status_to_string(st));
        klog(KLOG_WARN, "power: %s", g_why);
        return;
    }
    ec_setup_namespace();
    st = uacpi_namespace_initialize();
    if (st != UACPI_STATUS_OK)
        klog(KLOG_WARN, "power: device initialisation reported %s; carrying on", uacpi_status_to_string(st));
    ec_setup_gpe();
    uacpi_finalize_gpe_initialization();
    { extern int lapic_timer_takeover(const char *); lapic_timer_takeover("after the firmware's start-up code"); }

    uacpi_find_devices("PNP0C0A", bat_found, 0);
    uacpi_find_devices("ACPI0003", one_found, &g_ac);
    uacpi_find_devices("PNP0C0D", one_found, &g_lid);
    uacpi_find_devices("PNP0C0C", one_found, &g_pbtn);
    uacpi_find_devices("INT33D5", one_found, &g_hidd);
    if (!g_hidd) uacpi_find_devices("INTC1051", one_found, &g_hidd);
    uacpi_install_notify_handler(uacpi_namespace_root(), on_notify, 0);
    uacpi_install_fixed_event_handler(UACPI_FIXED_EVENT_POWER_BUTTON, on_power_button, 0);

    for (int i = 0; i < g_nbat; i++) { bat_info(i); bat_status(i); }
    read_ac(); read_lid();
    g_state = 1;
    klog_snprintf(g_why, sizeof g_why, "running");
    klog(KLOG_OK, "power: ACPI up -- %d batter%s, charger %s, lid %s, power button %s, EC %s",
         g_nbat, g_nbat == 1 ? "y" : "ies", g_ac ? "yes" : "no", g_lid ? "yes" : "no",
         g_pbtn ? "device" : "fixed", g_ec_ok ? "yes" : "no");
    kpoll_register("power", 250, power_work);   /* kpoll-site-ok: ACPI events and the battery, once at boot */
}

/* ── what the rest of HavenDOS asks ──────────────────────────────────── */
int power_ready(void) { return g_state == 1; }
const char *power_why(void) { return g_why; }
int power_battery_count(void)
{
    int n = 0;
    for (int i = 0; i < g_nbat; i++) if (g_b[i].present) n++;
    return n;
}
/* the batteries together, as one: percent, or -1 with no battery */
int power_battery_percent(void)
{
    uint64_t rem = 0, full = 0;
    for (int i = 0; i < g_nbat; i++) {
        if (!g_b[i].present || g_b[i].remain == 0xFFFFFFFFu) continue;
        rem += g_b[i].remain; full += g_b[i].full;
    }
    if (!full) return -1;
    uint64_t p = (rem * 100u + full / 2u) / full;
    return p > 100 ? 100 : (int)p;
}
int power_charging(void)
{
    for (int i = 0; i < g_nbat; i++) if (g_b[i].present && (g_b[i].state & 2)) return 1;
    return 0;
}
int power_discharging(void)
{
    for (int i = 0; i < g_nbat; i++) if (g_b[i].present && (g_b[i].state & 1)) return 1;
    return 0;
}
int power_on_ac(void) { return g_ac_online; }
/* minutes left on battery, or -1 when unknown or charging */
int power_minutes_left(void)
{
    uint64_t rem = 0, rate = 0;
    for (int i = 0; i < g_nbat; i++) {
        if (!g_b[i].present || !(g_b[i].state & 1)) continue;
        if (g_b[i].rate == 0 || g_b[i].rate == 0xFFFFFFFFu) return -1;
        rem += g_b[i].remain; rate += g_b[i].rate;
    }
    if (!rate) return -1;
    uint64_t m = rem * 60u / rate;
    return m > 6000 ? -1 : (int)m;
}
int power_lid_closed(void) { return g_lid_closed; }
int power_s3_offered(void)
{
    uacpi_object *o = 0;
    if (g_state != 1) return 0;
    int ok = uacpi_eval_simple_package(UACPI_NULL, "\\_S3", &o) == UACPI_STATUS_OK;
    if (o) uacpi_object_unref(o);
    return ok;
}
uint32_t power_button_presses(void) { return g_btn_presses; }

void power_describe(void (*line)(const char *s))
{
    static char b[160];
    #define P(...) do { klog_snprintf(b, (int)sizeof b, __VA_ARGS__); line(b); } while (0)
    P("ACPI          %s", g_why);
    if (g_state != 1) {
        #undef P
        return; }
    #define P(...) do { klog_snprintf(b, (int)sizeof b, __VA_ARGS__); line(b); } while (0)
    P("embedded ctl  %s (ports %x/%x, GPE %d, %u queries, %u timeouts)",
      g_ec_ok ? "yes" : "no", (uint32_t)g_ec_data, (uint32_t)g_ec_cmd, g_ec_gpe,
      g_ec_queries, g_ec_timeouts);
    P("  waits       %u for input, %u for an answer; %u stale bytes; rested %u x",
      g_ec_to_in, g_ec_to_out, g_ec_flushed, g_ec_rests);
    {   uint32_t span = pit_us() - g_work_since;
        uint32_t pct10 = span / 1000u ? (uint32_t)((uint64_t)g_work_us * 1000u / span) : 0;
        P("ACPI work     %u.%u%% of the CPU, %u rounds, slowest %u ms",
          pct10 / 10u, pct10 % 10u, g_work_runs, g_work_max_us / 1000u);
        P("  slowest     events %u ms, lid %u, charger %u, battery %u",
          g_part_max[0] / 1000u, g_part_max[1] / 1000u, g_part_max[2] / 1000u, g_part_max[3] / 1000u); }
    for (int i = 0; i < g_nbat; i++) {
        const char *u = g_b[i].unit_mw ? "mWh" : "mAh";
        if (!g_b[i].present) { P("battery %d     not present", i + 1); continue; }
        P("battery %d     %u of %u %s (design %u), %s%s, rate %u", i + 1,
          g_b[i].remain, g_b[i].full, u, g_b[i].design,
          (g_b[i].state & 2) ? "charging" : (g_b[i].state & 1) ? "discharging" : "idle",
          (g_b[i].state & 4) ? ", CRITICAL" : "", g_b[i].rate);
        if (g_b[i].model[0]) P("              model %s, %u mV", g_b[i].model, g_b[i].voltage);
    }
    if (!g_nbat) P("battery       none found");
    P("charger       %s", g_ac ? (g_ac_online == 1 ? "plugged in" : g_ac_online == 0 ? "not plugged in" : "unknown") : "none found");
    P("lid           %s", g_lid ? (g_lid_closed == 1 ? "closed" : g_lid_closed == 0 ? "open" : "unknown") : "none found");
    P("power button  %s, %u press(es) seen", g_pbtn ? "device" : g_hidd ? "Intel HID" : "fixed", g_btn_presses);
    P("notifications %u from the firmware", g_notifies);
    #undef P
}

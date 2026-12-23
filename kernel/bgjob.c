/* ════════════════════════════════════════════════════════════════════
   kernel/bgjob.c -- background jobs.  v0.9.20.2.

   include/bgjob.h says what a job is and what it asks of other code.
   ════════════════════════════════════════════════════════════════════ */
#include "../include/types.h"
#include "../include/bgjob.h"
#include "../include/task.h"
#include "../include/kpoll.h"
#include "../include/klog.h"
#include "../include/string.h"
#include "../include/appguard.h"

extern void     sleep_ms_here(uint32_t ms);      /* kernel/pit.c: never switches */
extern uint32_t kpoll_clock_us(void);
extern void     notif_push(const char *msg);
extern int      g_ip_send_depth;                 /* net/ipv4.c: a packet half built */

#define SLICE_US 4000u          /* how long a job works before bg_breathe() switches */

typedef struct {
    volatile int busy;
    const char  *title;
    int        (*fn)(void *);
    void        *arg;
    char         say[120];
    int          pct, result, critical;
    uint32_t     runs;
} job_t;

static job_t    g_j[BG_KINDS];
static int      g_kind_of[TASK_JOBS];            /* by slot: kind + 1 */
static uint32_t g_chg, g_slice;
static struct { uint32_t owner; int depth; } g_l[BGL_N];    /* owner: task id + 1 */

/* which job this is, or -1 */
static int me(void)
{
    int s = task_current() - TASK_MAX;
    return task_in_job() && s >= 0 && s < TASK_JOBS ? g_kind_of[s] - 1 : -1;
}
int bg_in_job(void) { return me() >= 0; }
int bg_slot(void)   { return me() >= 0 ? task_current() - TASK_MAX + 1 : 0; }

static int may_switch(void)
{
    return task_ready() && !task_locked() && kpoll_depth() == 0 && !kpoll_in_poll() && !g_ip_send_depth;
}

/* ── time ────────────────────────────────────────────────────────────── */

int bg_sleep(uint32_t ms)
{
    if (!task_in_job() || !may_switch()) return 0;
    uint32_t t0 = kpoll_clock_us();
    do {
        if (task_yield() != TY_RAN) sleep_ms_here(1);
    } while (kpoll_clock_us() - t0 < ms * 1000u);
    g_slice = kpoll_clock_us();
    return 1;
}

void bg_breathe(void)
{
    if (!task_in_job() || kpoll_clock_us() - g_slice < SLICE_US || !may_switch()) return;
    task_yield();
    g_slice = kpoll_clock_us();
}

/* ── locks ───────────────────────────────────────────────────────────── */

static uint32_t my_id(void) { return task_ready() ? task_id(task_current()) + 1u : 1u; }

int bg_lock_other(int l)
{
    if (!g_l[l].owner || g_l[l].owner == my_id()) return 0;
    if (task_ready() && task_find_id(g_l[l].owner - 1u) < 0) {     /* it is gone */
        g_l[l].owner = 0; g_l[l].depth = 0;
        return 0;
    }
    return 1;
}
int bg_lock(int l)
{
    while (bg_lock_other(l)) {
        if (!may_switch()) return 0;
        if (task_yield() != TY_RAN) sleep_ms_here(1);
    }
    g_l[l].owner = my_id();
    g_l[l].depth++;
    return 1;
}
void bg_unlock(int l)
{
    if (g_l[l].owner == my_id() && --g_l[l].depth <= 0) { g_l[l].owner = 0; g_l[l].depth = 0; }
}

/* ── the job ─────────────────────────────────────────────────────────── */

static void entry(void *a)
{
    int k = (int)(uintptr_t)a, s = task_current() - TASK_MAX;
    job_t *j = &g_j[k];
    volatile int rc = -1;
    g_kind_of[s] = k + 1;
    g_slice = kpoll_clock_us();
    if (appguard_enter(j->title)) {
        char m[48];
        klog_snprintf(m, sizeof m, "%s stopped: it crashed", j->title);
        bg_say(m);
        notif_push(m);
    } else {
        rc = j->fn(j->arg);
        appguard_leave();
    }
    for (int l = 0; l < BGL_N; l++)
        if (g_l[l].owner == my_id()) { g_l[l].owner = 0; g_l[l].depth = 0; }
    j->result = rc; j->pct = -1; j->critical = 0;
    j->runs++;
    g_kind_of[s] = 0;
    j->busy = 0;
    g_chg++;
}

int bg_start(int kind, const char *title, int (*fn)(void *), void *arg)
{
    if (kind < 0 || kind >= BG_KINDS || g_j[kind].busy) return 0;
    job_t *j = &g_j[kind];
    j->title = title; j->fn = fn; j->arg = arg;
    j->say[0] = 0; j->pct = -1; j->critical = 0;
    j->busy = 1;
    g_chg++;
    /* from a job, a job of another kind is a second task all the same */
    if (task_ready() && task_spawn_job(title, entry, (void *)(uintptr_t)kind) >= 0) return 1;
    klog(KLOG_WARN, "bg: no task for %s, so it runs in front", title);
    j->result = fn(arg);
    j->pct = -1; j->critical = 0; j->busy = 0;
    j->runs++;
    g_chg++;
    return 1;
}

static job_t *mine(void)
{
    int k = me();
    if (k >= 0) return &g_j[k];
    return 0;
}
void bg_say(const char *s)
{
    job_t *j = mine();
    if (!j || !strcmp(j->say, s)) return;
    strncpy(j->say, s, sizeof j->say - 1);
    j->say[sizeof j->say - 1] = 0;
    g_chg++;
}
void bg_progress(int pct)
{
    job_t *j = mine();
    if (pct > 100) pct = 100;
    if (!j || j->pct == pct) return;
    j->pct = pct;
    g_chg++;
}
void bg_critical(int on)
{
    job_t *j = mine();
    if (j) j->critical = on;
}

int         bg_busy(int k)   { return k >= 0 && k < BG_KINDS && g_j[k].busy; }
const char *bg_title(int k)  { return g_j[k].title ? g_j[k].title : ""; }
const char *bg_status(int k) { return g_j[k].say; }
int         bg_pct(int k)    { return g_j[k].busy ? g_j[k].pct : -1; }
int         bg_result(int k) { return g_j[k].result; }
uint32_t    bg_runs(int k)   { return g_j[k].runs; }
uint32_t    bg_seq(void)     { return g_chg; }
int bg_any(void) { int n = 0; for (int k = 0; k < BG_KINDS; k++) n += g_j[k].busy != 0; return n; }

int bg_critical_now(void)
{
    for (int k = 0; k < BG_KINDS; k++) if (g_j[k].busy && g_j[k].critical) return 1;
    return 0;
}
void bg_settle(void)
{
    if (!bg_critical_now() || task_in_job()) return;
    klog(KLOG_INFO, "bg: waiting for the update to be written");
    uint32_t t0 = kpoll_clock_us();
    while (bg_critical_now() && may_switch() && kpoll_clock_us() - t0 < 120000000u)
        if (task_yield() != TY_RAN) sleep_ms_here(1);
}

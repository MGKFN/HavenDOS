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

extern void     sleep_ms(uint32_t ms);
extern void     sleep_ms_here(uint32_t ms);      /* kernel/pit.c: never switches */
extern uint32_t kpoll_clock_us(void);
extern void     notif_push(const char *msg);
extern int      g_ip_send_depth;                 /* net/ipv4.c: a packet half built */

#define SLICE_US 4000u          /* how long a job works before bg_breathe() switches */

#define BG_RING 32
#define BG_LINE 160

typedef struct {
    volatile int busy;
    const char  *title;
    int        (*fn)(void *);
    void        *arg;
    char         ring[BG_RING][BG_LINE];
    uint32_t     nline;
    int          pct, result, critical;
    uint32_t     runs, from;                     /* from: its first line */
} job_t;

static job_t    g_j[BG_KINDS];
static struct { const char *q; int yes; } g_ask[BG_KINDS];
static int      g_kind_of[TASK_JOBS];            /* by slot: kind + 1 */
static uint32_t g_chg, g_slice;
static int      g_front_kind;                    /* kind + 1 of a job that had to run in front */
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

/* v0.9.21.1: a job's turn is half as long while the pointer moves: that is
   when a hand feels it. */
extern void mouse_now_px(int *x, int *y) __attribute__((weak));
static uint32_t turn_us(void)
{
    static int lx, ly;
    static uint32_t moved;
    int x = lx, y = ly;
    uint32_t now = kpoll_clock_us();
    if (mouse_now_px) mouse_now_px(&x, &y);
    if (x != lx || y != ly) { lx = x; ly = y; moved = now; }
    return now - moved < 500000u ? SLICE_US / 2u : SLICE_US;
}

/* The size of a piece of work that cannot be interrupted, from how long
   the last one took: half as much next time, or twice. Powers of two,
   4 KB to 256 KB. */
uint32_t bg_fit(uint32_t *piece, uint32_t took_us)
{
    if (took_us > SLICE_US + 1000u && *piece > 4096u) *piece /= 2u;
    else if (took_us < SLICE_US / 3u && *piece < 262144u) *piece *= 2u;
    return *piece;
}

void bg_breathe(void)
{
    if (!task_in_job() || kpoll_clock_us() - g_slice < turn_us() || !may_switch()) return;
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
    g_ask[k].q = 0;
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
    j->from = j->nline; j->pct = -1; j->critical = 0;
    j->busy = 1;
    g_chg++;
    /* from a job, a job of another kind is a second task all the same */
    if (task_ready() && task_spawn_job(title, entry, (void *)(uintptr_t)kind) >= 0) return 1;
    klog(KLOG_WARN, "bg: no task for %s, so it runs in front", title);
    int was = g_front_kind; g_front_kind = kind + 1;
    j->result = fn(arg);
    g_front_kind = was;
    j->pct = -1; j->critical = 0; j->busy = 0;
    j->runs++;
    g_chg++;
    return 1;
}

static job_t *mine(void)
{
    int k = me();
    if (k < 0 && !task_in_job()) k = g_front_kind - 1;
    return k >= 0 ? &g_j[k] : 0;
}
void bg_say(const char *s)
{
    job_t *j = mine();
    if (!j) return;
    char *l = j->ring[j->nline % BG_RING];
    strncpy(l, s, BG_LINE - 1);
    l[BG_LINE - 1] = 0;
    j->nline++;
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

int bg_ask(const char *q)
{
    int k = me();
    if (k < 0) return 0;
    uint32_t t0 = kpoll_clock_us() / 1000u, waited = 0, last = t0;
    g_ask[k].yes = 0; g_ask[k].q = q;
    g_chg++;
    while (g_ask[k].q && waited < 600000u) {
        sleep_ms(20);
        t0 = kpoll_clock_us() / 1000u;
        if (t0 >= last) waited += t0 - last;               /* the clock goes round */
        last = t0;
    }
    g_ask[k].q = 0;
    g_chg++;
    return g_ask[k].yes;
}
const char *bg_question(int k) { return g_j[k].busy ? g_ask[k].q : 0; }
void bg_answer(int k, int yes) { g_ask[k].yes = yes; g_ask[k].q = 0; g_chg++; }

int         bg_busy(int k)   { return k >= 0 && k < BG_KINDS && g_j[k].busy; }
const char *bg_title(int k)  { return g_j[k].title ? g_j[k].title : ""; }
const char *bg_status(int k) { job_t *j = &g_j[k]; return j->nline == j->from ? "" : j->ring[(j->nline - 1) % BG_RING]; }
uint32_t    bg_lines(int k)  { return g_j[k].nline; }
int         bg_pct(int k)    { return g_j[k].busy ? g_j[k].pct : -1; }
int         bg_result(int k) { return g_j[k].result; }
uint32_t    bg_runs(int k)   { return g_j[k].runs; }
uint32_t    bg_seq(void)     { return g_chg; }
void        bg_poke(void)    { g_chg++; }
int bg_any(void) { int n = 0; for (int k = 0; k < BG_KINDS; k++) n += g_j[k].busy != 0; return n; }

int bg_next_line(int k, uint32_t *at, char *out, int cap)
{
    job_t *j = &g_j[k];
    if (j->nline - *at > BG_RING) *at = j->nline - BG_RING;        /* too late for the oldest */
    if (*at == j->nline) return 0;
    strncpy(out, j->ring[*at % BG_RING], (size_t)cap - 1); out[cap - 1] = 0;
    (*at)++;
    return 1;
}
extern int  keyboard_getchar(void) __attribute__((weak));
extern void keyboard_inject(int c) __attribute__((weak));
extern int  chrome_take_close(void) __attribute__((weak));
extern void chrome_close_again(void) __attribute__((weak));
int bg_follow(bg_follow_t *f)
{
    int c, out = 0;
    kpoll_sleep_ms(10);
    /* behind another window it goes on by itself. Reading the keyboard
       there puts a task to sleep until it is in front again, and so does
       opening an app from here (the Windows key), without these two */
    if (task_ready() && task_front() != task_current()) return 0;
    int was = task_policy();
    task_set_policy(TP_RUN);
    task_set_stay(1);
    while (!out && keyboard_getchar && (c = keyboard_getchar()) != -1) {
        if (c == 27 && chrome_take_close && chrome_take_close()) {
            if (chrome_close_again) chrome_close_again();      /* the prompt closes the window */
            out = 1;
        }
        else if (c == 3) out = 1;
        else if (f->n < 32) f->key[f->n++] = c;
    }
    task_set_stay(0);
    task_set_policy(was);
    return out;
}
void bg_follow_end(bg_follow_t *f)
{
    for (int i = 0; i < f->n && keyboard_inject; i++) keyboard_inject(f->key[i]);
    f->n = 0;
}
int bg_run(int kind, const char *title, int (*fn)(void *), void *arg, void (*line)(const char *))
{
    char l[BG_LINE];
    uint32_t at = bg_lines(kind);
    bg_follow_t f = { 0, { 0 } };
    if (!bg_start(kind, title, fn, arg)) {
        klog_snprintf(l, sizeof l, "Busy with something else: %s. Try again when it is done.", bg_title(kind));
        if (line) line(l);
        return BG_BUSY;
    }
    for (;;) {
        int busy = g_j[kind].busy;
        while (bg_next_line(kind, &at, l, sizeof l)) if (line) line(l);
        if (!busy) { bg_follow_end(&f); return g_j[kind].result; }
        if (bg_follow(&f)) {
            if (line) line("It goes on in the background.");
            return BG_LEFT;
        }
    }
}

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

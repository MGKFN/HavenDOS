/* shell/alarms.c -- alarms and the countdown timer, v0.9.21.
 *
 * Roadmap: "alarms that ring with sound". The Clock app (shell/apps2.c)
 * shows and changes them; everything that has to happen with that app
 * closed is here:
 *
 *   alarms_tick()     a kpoll client, four times a second: looks at the
 *                     clock and makes the noise. It never draws.
 *   alarms_service()  from idle waits (kpoll_sleep_ms): puts the panel with
 *                     Stop and Snooze over whatever is on the screen.
 *   alarms_wake()     from powermgr_sleep(): an alarm wakes the PC.
 *
 * They belong to the account: HOME/<name>/ALARMS.TXT, a line for each --
 *   07:30 on 31 School
 * the time, on or off, the days (1 Monday, 2 Tuesday, 4 ... 64 Sunday, added
 * up; 0 is once), the name. An alarm set to ring once turns itself off.
 *
 * A muted PC stays muted: then only the panel shows. The Clock app says so.
 */
#include "../include/alarms.h"
#include "../include/string.h"

/* ── the arithmetic ──────────────────────────────────────────────────── */
/* Minutes of the day: does it ring after `from`, up to and with `to`?
   from may be negative (yesterday evening), never more than a day. */
int alarm_due(const alarm_t *a, int weekday, int from, int to)
{
    if (!a->on) return 0;
    int t = a->h * 60 + a->m;
    if (t > from && t <= to && (!a->days || a->days >> weekday & 1)) return 1;
    t -= 1440;                                                /* yesterday's */
    return t > from && t <= to && (!a->days || a->days >> (weekday + 6) % 7 & 1);
}
/* minutes until it rings next, 1..7 days; -1 when it is off */
int alarm_minutes_to(const alarm_t *a, int weekday, int now)
{
    if (!a->on) return -1;
    int t = a->h * 60 + a->m;
    for (int d = 0; d < 8; d++, t += 1440)
        if (t > now && (!a->days || a->days >> (weekday + d) % 7 & 1)) return t - now;
    return -1;
}
static const char *num(const char *s, int *v)
{
    int n = 0, any = 0;
    while (*s == ' ') s++;
    while (*s >= '0' && *s <= '9' && n < 10000) { n = n * 10 + *s++ - '0'; any = 1; }
    *v = any ? n : -1;
    return s;
}
int alarms_parse(const char *s, alarm_t *out, int max)
{
    int n = 0;
    while (*s && n < max) {
        const char *e = s;
        int h, m, d, on = 0, k = 0;
        while (*e && *e != '\n') e++;
        s = num(s, &h);
        if (*s == ':') {
            s = num(s + 1, &m);
            while (*s == ' ') s++;
            if (s[0] == 'o' && s[1] == 'n') { on = 1; s += 2; }
            else if (s[0] == 'o' && s[1] == 'f' && s[2] == 'f') s += 3;
            s = num(s, &d);
            if (h >= 0 && h < 24 && m >= 0 && m < 60 && d >= 0 && d < 128) {
                alarm_t *a = &out[n++];
                memset(a, 0, sizeof *a);
                a->h = (uint8_t)h; a->m = (uint8_t)m; a->on = (uint8_t)on; a->days = (uint8_t)d;
                if (s < e && *s == ' ') s++;
                while (s < e && k < ALARM_NAME - 1) { if (*s != '\r') a->name[k++] = *s; s++; }
                a->name[k] = 0;
            }
        }
        s = *e ? e + 1 : e;
    }
    return n;
}
int alarms_format(const alarm_t *a, int n, char *out, int cap)
{
    int k = 0;
    for (int i = 0; i < n && k + 20 + ALARM_NAME < cap; i++, a++) {
        out[k++] = (char)('0' + a->h / 10); out[k++] = (char)('0' + a->h % 10); out[k++] = ':';
        out[k++] = (char)('0' + a->m / 10); out[k++] = (char)('0' + a->m % 10); out[k++] = ' ';
        for (const char *q = a->on ? "on " : "off "; *q; q++) out[k++] = *q;
        if (a->days >= 100) out[k++] = '1';
        if (a->days >= 10) out[k++] = (char)('0' + a->days / 10 % 10);
        out[k++] = (char)('0' + a->days % 10); out[k++] = ' ';
        for (const char *q = a->name; *q; q++) out[k++] = *q == '\n' ? ' ' : *q;
        out[k++] = '\n';
    }
    out[k] = 0;
    return k;
}
static const char *const DAY[7] = { "Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun" };
void alarm_days_text(const alarm_t *a, char *out)
{
    out[0] = 0;
    if (!a->days) { strcat(out, "Once"); return; }
    if (a->days == 127) { strcat(out, "Every day"); return; }
    if (a->days == 31) { strcat(out, "Monday to Friday"); return; }
    if (a->days == 96) { strcat(out, "At weekends"); return; }
    for (int i = 0; i < 7; i++) if (a->days >> i & 1) { if (out[0]) strcat(out, " "); strcat(out, DAY[i]); }
}

#ifndef ALARMS_TEST
#include "../include/rtc.h"
#include "../include/sound.h"
#include "../include/kpoll.h"
#include "../include/klog.h"
#include "../include/toast.h"
extern const char *current_username(void);
extern int  vfs_read(const char *name, char *buf, uint32_t bufsz);
extern int  vfs_write(const char *name, const char *data, uint32_t size);
extern int  vfs_mkdir(const char *p);
extern uint32_t get_ticks(void);
extern void notif_push(const char *msg);
extern void speaker_tone(uint32_t f), speaker_off(void);
extern int  vga_wm_on(void), wm_idle_ok(void);
extern int  alarm_panel_run(const char *when, const char *name, int timer);   /* shell/startmenu.c: 1 snooze */

static alarm_t  g_al[ALARMS_MAX];
static int      g_n;
static char     g_user[40];
static int      g_seen = -1;                 /* the minute looked at last */
static uint32_t g_tend; static int g_tlive;  /* the timer */
static int      g_ring, g_ringt;             /* 1 an alarm, 2 the timer, 3 both; the last one of them */
static uint32_t g_since, g_chime; static int g_spk, g_told;
static char     g_when[8], g_name[ALARM_NAME];
static uint32_t g_snooze; static int g_snz;  /* ticks when a snoozed one comes back */
static char     g_swhen[8], g_sname[ALARM_NAME];
#define RING_MAX 12000u                      /* two minutes */

static void path(char *p)
{
    p[0] = 0; strcat(p, "HOME/"); strncat(p, g_user, 38);
    vfs_mkdir(p);
    strcat(p, "/ALARMS.TXT");
}
static int weekday(void)                     /* 0 Monday (Sakamoto) */
{
    static const int t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    uint8_t d, mo; uint16_t yr;
    rtc_get_date(&d, &mo, &yr);
    if (mo < 1 || mo > 12) return 0;
    int y = yr - (mo < 3);
    return ((y + y / 4 - y / 100 + y / 400 + t[mo - 1] + d) % 7 + 6) % 7;
}
static int minute_now(void) { uint8_t h, m, s; rtc_get_time(&h, &m, &s); return h * 60 + m; }

static void load(void)
{
    static char b[ALARMS_MAX * (24 + ALARM_NAME)];
    const char *u = current_username();
    if (!u || !u[0] || !strcmp(u, g_user)) return;
    strncpy(g_user, u, sizeof g_user - 1);
    char p[64]; path(p);
    int n = vfs_read(p, b, sizeof b - 1);
    b[n > 0 ? n : 0] = 0;
    g_n = alarms_parse(b, g_al, ALARMS_MAX);
    g_seen = -1; g_snz = 0;
}
static int save(void)
{
    static char b[ALARMS_MAX * (24 + ALARM_NAME)];
    char p[64]; path(p);
    int n = alarms_format(g_al, g_n, b, sizeof b);
    return vfs_write(p, b, (uint32_t)n) >= 0;
}
int alarms_count(void) { load(); return g_n; }
alarm_t *alarms_get(int i) { return i >= 0 && i < g_n ? &g_al[i] : 0; }
int alarms_put(int i, const alarm_t *a)
{
    load();
    if (i >= g_n || (i < 0 && g_n >= ALARMS_MAX)) return 0;
    if (i >= 0) { memmove(&g_al[i], &g_al[i + 1], sizeof *a * (size_t)(g_n - i - 1)); g_n--; }
    int at = 0;                              /* in the order of the day */
    while (at < g_n && g_al[at].h * 60 + g_al[at].m <= a->h * 60 + a->m) at++;
    memmove(&g_al[at + 1], &g_al[at], sizeof *a * (size_t)(g_n - at));
    g_al[at] = *a; g_n++;
    g_seen = minute_now();                   /* set to this very minute: tomorrow */
    return save();
}
int alarms_remove(int i)
{
    if (i < 0 || i >= g_n) return 0;
    memmove(&g_al[i], &g_al[i + 1], sizeof g_al[0] * (size_t)(g_n - i - 1)); g_n--;
    return save();
}
static void clock_text(char *o, int h, int m)
{
    o[0] = (char)('0' + h / 10); o[1] = (char)('0' + h % 10); o[2] = ':';
    o[3] = (char)('0' + m / 10); o[4] = (char)('0' + m % 10); o[5] = 0;
}
int alarms_next(char *out)
{
    int best = -1, wd = weekday(), now = minute_now();
    for (int i = 0; i < g_n; i++) { int d = alarm_minutes_to(&g_al[i], wd, now); if (d > 0 && (best < 0 || d < best)) best = d; }
    if (best < 0) return 0;
    int t = now + best;
    out[0] = 0;
    if (t >= 1440) { strcat(out, DAY[(wd + t / 1440) % 7]); strcat(out, " "); }
    clock_text(out + strlen(out), t % 1440 / 60, t % 60);
    return 1;
}

void timer_begin(uint32_t cs) { g_tend = get_ticks() + cs; g_tlive = 1; }
void timer_end(void) { g_tlive = 0; if (g_ring & 2) alarms_silence(0); }
int  timer_running(void) { return g_tlive; }
uint32_t timer_left(void) { int32_t d = (int32_t)(g_tend - get_ticks()); return g_tlive && d > 0 ? (uint32_t)d : 0; }

static void ring(int what, const char *when, const char *name)
{
    g_ring |= what; g_ringt = what == 2; g_since = get_ticks(); g_chime = g_since - 1000; g_told = 0;
    strncpy(g_when, when, sizeof g_when - 1); g_when[sizeof g_when - 1] = 0;
    strncpy(g_name, name, sizeof g_name - 1); g_name[sizeof g_name - 1] = 0;
    klog(KLOG_INFO, "clock: %s rings", what == 2 ? "the timer" : when);
}
/* what the clock says; 1 when something begins to ring */
static int look(void)
{
    int began = 0;
    if (g_tlive && !timer_left()) { g_tlive = 0; ring(2, "Timer", "Time is up"); began = 1; }
    if (g_snz && (int32_t)(get_ticks() - g_snooze) >= 0) { g_snz = 0; ring(1, g_swhen, g_sname); began = 1; }
    load();
    int now = minute_now(), from = g_seen;
    if (now == from) return began;
    g_seen = now;
    if (from < 0) return began;              /* just switched on, or just signed in */
    if (from > now) from -= 1440;
    if (now - from > 10) return began;       /* the clock was set: not every alarm of the day */
    int wd = weekday(), off = 0;
    for (int i = 0; i < g_n; i++) if (alarm_due(&g_al[i], wd, from, now)) {
        char w[8]; clock_text(w, g_al[i].h, g_al[i].m);
        ring(1, w, g_al[i].name); began = 1;
        if (!g_al[i].days) { g_al[i].on = 0; off = 1; }
    }
    if (off) save();
    return began;
}
int alarms_ringing(void) { return g_ring; }
void alarms_silence(int minutes)
{
    if (!g_ring) return;
    if (minutes && !g_ringt) {
        g_snz = 1; g_snooze = get_ticks() + (uint32_t)minutes * 6000u;
        memcpy(g_swhen, g_when, sizeof g_when); memcpy(g_sname, g_name, sizeof g_name);
    }
    g_ring = 0;
    if (g_spk) { g_spk = 0; speaker_off(); }
}
static void missed(void)
{
    static char m[64];
    m[0] = 0; strcat(m, g_ringt ? "The timer rang: " : "Missed alarm: ");
    strcat(m, g_ringt ? g_name : g_when); if (!g_ringt && g_name[0]) { strcat(m, "  "); strcat(m, g_name); }
    alarms_silence(0);
    notif_push(m);
}
static void alarms_tick(void)
{
    look();
    if (!g_ring) return;
    uint32_t t = get_ticks();
    if (snd_ready()) {
        if (t - g_chime >= 160u) { g_chime = t; snd_system(SND_SYS_ALARM); }
    } else if (!snd_muted()) {               /* the PC's own beeper: on and off in turn */
        g_spk = !g_spk;
        if (g_spk) speaker_tone(988); else speaker_off();
    }
    if (!g_told && !vga_wm_on()) {           /* no windows to put a panel over */
        static char m[64];
        g_told = 1; m[0] = 0; strcat(m, g_when); strcat(m, "  "); strcat(m, g_name);
        toast_warning(m);
    }
    if (t - g_since > (vga_wm_on() ? RING_MAX : 2000u)) missed();
}
void alarms_service(void)
{
    static int in;
    if (!g_ring || in || !vga_wm_on() || !wm_idle_ok()) return;
    in = 1;
    int again = alarm_panel_run(g_when, g_name, g_ringt);
    alarms_silence(again ? 5 : 0);
    in = 0;
}
int alarms_wake(void)
{
    static uint32_t last;
    if (get_ticks() - last < 100u) return 0;
    last = get_ticks();
    return look();
}
void alarms_init(void)
{
    kpoll_register("alarms", 250, alarms_tick);   /* kpoll-site-ok: the clock's alarms, once at boot; reads one small file when an account signs in */
}
#endif

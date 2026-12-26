/* shell/sysgate.inc -- a built-in app in ring 3: the calls it has besides the
   table (ring3/syswire.h). Part of shell/appgate.inc. */
#include "../include/alarms.h"
#include "../include/sound.h"
#include "../include/task.h"

extern const char *current_username(void);
extern void speaker_tone(uint32_t freq);
extern void speaker_off(void);
extern void appptr_show(int on);

/* One of its files: in the person's own folder, or with a / in front in the
   top one. Nothing else. make: for writing, so the folder has to be there. */
static int sys_path(inst_t *m, const char *path, int make)
{
    const char *u = current_username(), *f = m->sys->files;
    char want[96];
    if (!u || !u[0]) u = "guest";
    while (*f) {
        want[0] = 0;
        if (*f == '/') f++;
        else {
            strcpy(want, "HOME/"); strncat(want, u, 38);
            if (make && !vfs_is_dir(want)) vfs_mkdir(want);
            strcat(want, "/");
        }
        int k = (int)strlen(want);
        while (*f && *f != ' ' && k < (int)sizeof want - 1) want[k++] = *f++;
        want[k] = 0;
        if (!strcmp(want, path)) return 1;
        while (*f && *f != ' ') f++;
        while (*f == ' ') f++;
    }
    klog(KLOG_WARN, "app %s: may not use %s", m->id, path);
    return 0;
}

/* what the app keeps while it is closed: one block for each */
static struct { const ring3app_t *a; uint32_t n; uint8_t b[RING3_KEEP]; } *g_keep[8];
static int32_t sys_keep(struct uproc *p, inst_t *m)
{
    uintptr_t at = user_arg(p, 0);
    uint32_t n = U(p, 1);
    int save = I(p, 2), k = 0;
    if (!n || n > RING3_KEEP) return -1;
    room(p, at, n, !save);
    while (k < 8 && g_keep[k] && g_keep[k]->a != m->sys) k++;
    if (k == 8) return -1;
    if (!save) { if (!g_keep[k] || g_keep[k]->n != n) return 0; out(p, at, g_keep[k]->b, n); return 1; }
    if (!g_keep[k] && !(g_keep[k] = a_alloc(sizeof *g_keep[k]))) return -1;
    in(p, g_keep[k]->b, at, n);
    g_keep[k]->a = m->sys; g_keep[k]->n = n;
    return 1;
}

static int32_t sys_call(struct uproc *p, inst_t *m)
{
    int what = I(p, 0), a = I(p, 1);
    uintptr_t at = user_arg(p, 2);
    uint32_t need = what <= SYC_ARG ? 0 : MAY_ALARMS;
    alarm_t al, *ap;
    char t[40];
    if (what < 0 || (m->sys->may & need) != need) return -1;
    switch (what) {
    case SYC_POINTER_SHOW: appptr_show(a != 0); return 0;
    case SYC_WHEEL: pxui_take_wheel(a != 0); return 0;
    case SYC_ARG: return ring3apps_arg(m->sys);
    case SYC_POLICY: task_set_policy(a ? TP_RUN : TP_PAUSE); return 0;
    case SYC_TONE: if (a >= 40 && a <= 12000) speaker_tone((uint32_t)a); else speaker_off(); return 0;
    case SYC_SOUND: return a == 0 ? snd_ready() : a == 1 ? snd_muted() : snd_volume();
    case SYC_TIMER_BEGIN: timer_begin((uint32_t)a); return 0;
    case SYC_TIMER_END: timer_end(); return 0;
    case SYC_TIMER_ON: return timer_running();
    case SYC_TIMER_LEFT: return (int32_t)timer_left();
    case SYC_ALARMS: return alarms_count();
    case SYC_ALARM_GET:
        if (!(ap = alarms_get(a))) return 0;
        out(p, at, ap, sizeof *ap);
        return 1;
    case SYC_ALARM_PUT: case SYC_ALARM_DAYS:
        in(p, &al, at, sizeof al);
        al.name[ALARM_NAME - 1] = 0;
        if (what == SYC_ALARM_DAYS) { memset(t, 0, sizeof t); alarm_days_text(&al, t); out(p, at + sizeof al, t, sizeof t); return 0; }
        if (al.h > 23 || al.m > 59 || al.days > 127) return 0;
        al.on = al.on != 0;
        return alarms_put(a, &al);
    case SYC_ALARM_REMOVE: return alarms_remove(a);
    case SYC_ALARM_NEXT: { char nx[16] = ""; int r = alarms_next(nx); out(p, at, nx, sizeof nx); return r; }
    case SYC_ALARM_SILENCE: alarms_silence(a < 0 ? 0 : a > 60 ? 60 : a); return 0;
    }
    return -1;
}

static int32_t sys_gate(struct uproc *p, inst_t *m, uint32_t nr)
{
    char a[TEXTCAP];
    syw_text_t t;
    int32_t r = 0;
    switch (nr) {
    case SYW_START: memset(a, 0, 16); strncpy(a, m->id, 15); out(p, user_arg(p, 0), a, 16); break;
    case SYW_BEGIN: r = m->open = pxui_begin(); m->shown = 0; break;
    case SYW_INPUT: {
        int32_t ms = I(p, 1);
        room(p, user_arg(p, 0), sizeof m->in, 1);
        m->open = 0;
        r = 1;
        if (ms < 0) pxui_poll(&m->in);
        else r = ms ? pxui_wait_max(&m->in, (uint32_t)ms) : pxui_wait(&m->in);
        m->kmods = m->in.key >= 0 ? keyboard_key_mods() : -1;
        user_seen(p);
        out(p, user_arg(p, 0), &m->in, sizeof m->in);
        break; }
    case SYW_CLOSE: r = chrome_take_close && chrome_take_close(); break;
    case SYW_TEXT: case SYW_MONO:
        T(p, 0, a, sizeof a); in(p, &t, user_arg(p, 1), sizeof t);
        draw(m);
        if (!m->open) break;
        px_canvas_clip(t.clip[0], t.clip[1], t.clip[2], t.clip[3]);
        if (nr == SYW_TEXT) r = px_text(t.x, t.y, a, px_or(t.px), t.bold, t.fg & 0xFFFFFFu, t.bg & 0xFFFFFFu, t.maxw);
        else { int n = (int)strlen(a); r = px_mono(t.x, t.y, a, t.maxw < 0 || t.maxw > n ? n : t.maxw, px_or(t.px), t.fg & 0xFFFFFFu, t.bg & 0xFFFFFFu); }
        break;
    case SYW_ICON:
        in(p, &t, user_arg(p, 0), sizeof t);
        draw(m);
        if (!m->open) break;
        px_canvas_clip(t.clip[0], t.clip[1], t.clip[2], t.clip[3]);
        px_icon(t.x, t.y, t.bold, t.px < 1 ? 1 : t.px > 128 ? 128 : t.px, t.bg & 0xFFFFFFu);
        break;
    case SYW_FACE: {
        syw_face_t f;
        int px = px_or(I(p, 1)), bold = I(p, 2) != 0;
        f.h = px_text_h(px, bold);
        for (int c = 0; c < 256; c++) { char one[2] = { (char)c, 0 }; f.adv[c] = (uint8_t)px_text_w(one, px, bold); }
        out(p, user_arg(p, 0), &f, sizeof f);
        break; }
    case SYW_ICON_FIND: r = wm_icon_find(T(p, 0, a, 64)); break;
    case SYW_ICON_SIZE: r = px_icon_size(I(p, 0)); break;
    case SYW_USER: {
        const char *u = current_username();
        memset(a, 0, 40); if (u) strncpy(a, u, 39);
        out(p, user_arg(p, 0), a, 40);
        break; }
    case SYW_THEME: { pxui_theme_t th = *pxui_theme(); out(p, user_arg(p, 0), &th, sizeof th); break; }
    case SYW_READ:
        T(p, 0, a, 128);
        r = sys_path(m, a, 0) ? g_read(p, FROM_SYS, a, user_arg(p, 1), U(p, 2), size_at(a)) : -1;
        break;
    case SYW_SIZE: T(p, 0, a, 128); r = sys_path(m, a, 0) ? size_at(a) : -1; break;
    case SYW_WRITE: {
        uint32_t n = U(p, 2);
        T(p, 0, a, 128);
        char *k = n <= SYW_FILE_MAX && sys_path(m, a, 1) ? g_data(p, user_arg(p, 1), n) : 0;
        r = k ? vfs_write(a, k, n) : -1;
        a_free(k);
        if (r >= 0) ring3apps_wrote(m->sys);
        break; }
    case SYW_FRONT: r = task_is_front(); break;
    case SYW_KEEP: r = sys_keep(p, m); break;
    case SYW_CALL: r = sys_call(p, m); break;
    default: r = -1;
    }
    if (px_canvas_active()) pxui_end();
    return r;
}

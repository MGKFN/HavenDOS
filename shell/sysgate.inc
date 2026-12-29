/* shell/sysgate.inc -- a built-in app in ring 3: the calls it has besides the
   table (ring3/syswire.h). Part of shell/appgate.inc. */
#include "../include/alarms.h"
#include "../include/sound.h"
#include "../include/task.h"
#include "../include/player.h"
#include "../include/radio.h"

extern const char *current_username(void);
extern void speaker_tone(uint32_t freq);
extern void speaker_off(void);
extern void appptr_show(int on);
extern int  keyboard_take_ctrl_c(void);
extern int  boot_is_classic(void);
extern int  usbv_present(void), usbv_writable(void), vfs_using_fat16(void);
extern int  images_wall_set(const uint32_t *px, int w, int h, const char *path);      /* shell/images.c */
extern void images_wall_none(void);
extern const char *cfg_wall_img(void);
extern const char *audit_text(void);                                                  /* shell/login.c */
extern int  current_user_admin(void);
extern const unsigned char *vga_font_aa(void);
extern void make_path(char *dst, const char *name);
extern int  desktop_pin_file(const char *path);
extern int  cdv_present(void);
extern void cfg_save(void);

/* What no app in ring 3 may read or write, whoever is signed in: passwords,
   accounts, the settings, and which apps are in ring 3 at all. FAT knows a
   name in capitals, with a dot or space behind it, and by its short name
   (PASSWD~1), so those are the same file. */
static int same(const char *s, int n, const char *want)
{
    int k = 0;
    while (k < n && want[k]) { char c = s[k] >= 'A' && s[k] <= 'Z' ? (char)(s[k] + 32) : s[k]; if (c != want[k]) return 0; k++; }
    return k == n && !want[k];
}
static int starts(const char *want, const char *s, int n)
{
    for (int k = 0; k < n; k++) if ((s[k] >= 'A' && s[k] <= 'Z' ? s[k] + 32 : s[k]) != want[k]) return 0;
    return 1;
}
static int sys_secret(const char *path)
{
    static const char *const no[] = { ".passwd", ".passwd2", ".accounts", ".loginlog", ".havendos_config", ".power", "discord.cfg", "quarant" };
    int apps = 0;                                    /* the folder before was APPS */
    for (const char *s = path; *s; ) {
        while (*s == '/' || *s == '\\') s++;
        int n = 0, k = 0;
        while (s[n] && s[n] != '/' && s[n] != '\\') n++;
        int all = n;
        if (n == 2 && s[0] == '.' && s[1] == '.') return 1;
        while (n && (s[n - 1] == '.' || s[n - 1] == ' ')) n--;
        for (unsigned i = 0; i < sizeof no / sizeof no[0]; i++) if (same(s, n, no[i])) return 1;
        if (apps && same(s, n, "ring3")) return 1;
        apps = same(s, n, "apps");
        while (k < n && s[k] != '~') k++;
        if (k > 6) k = 6;
        if (k && s[k] == '~') for (unsigned i = 0; i < sizeof no / sizeof no[0]; i++) if (starts(no[i] + (no[i][0] == '.'), s, k < 2 ? k : 2)) return 1;
        s += all;
    }
    return 0;
}
static int ends(const char *s, const char *e, int n)         /* s ends with the n letters at e, in small letters or capitals */
{
    int l = (int)strlen(s);
    return l > n && same(s + l - n, n, e);
}
/* One of its files (shell/ring3apps.c). make: for writing, so the person's
   folder has to be there. */
static int sys_path(inst_t *m, const char *path, int make)
{
    const char *u = current_username(), *f = m->sys->files;
    char want[96];
    if (!u || !u[0]) u = "guest";
    while (*f) {
        want[0] = 0;
        int any = *f == '*' ? f[1] == '.' ? 2 : 1 : 0;
        if (*f == '/' || any) f++;
        else {
            strcpy(want, "HOME/"); strncat(want, u, 38);
            if (make && !vfs_is_dir(want)) vfs_mkdir(want);
            strcat(want, "/");
        }
        int k = (int)strlen(want);
        while (*f && *f != ' ' && k < (int)sizeof want - 1) want[k++] = *f++;
        want[k] = 0;
        if (any ? !sys_secret(path) && (any == 1 || ends(path, want, k)) : !strcmp(want, path)) return 1;
        while (*f && *f != ' ') f++;
        while (*f == ' ') f++;
    }
    klog(KLOG_WARN, "app %s: may not use %s", m->id, path);
    return 0;
}
static int sys_folder(inst_t *m, const char *path) { return (m->sys->may & MAY_FOLDERS) && !sys_secret(path); }

/* a folder, into memory: vfs_list_dir() has no place for more than the name */
static struct { char *b; uint32_t cap, n; uint32_t task; } g_ls;
static void ls_one(const char *name, int dir, uint32_t size)
{
    uint32_t len = (uint32_t)strlen(name), need = SYW_ENTRY(len > 250 ? 250 : len);
    if (len > 250) len = 250;
    if (g_ls.n + need <= g_ls.cap) {
        syw_entry_t *e = (syw_entry_t *)(void *)(g_ls.b + g_ls.n);
        memset(e, 0, need);
        e->size = size; e->dir = dir != 0; e->len = (uint8_t)len; memcpy(e->name, name, len);
    }
    g_ls.n += need;
}
static int32_t sys_list(struct uproc *p, const char *path)
{
    uintptr_t at = user_arg(p, 1);
    uint32_t cap = U(p, 2);
    if (cap > PIECE) cap = PIECE;
    if (cap) room(p, at, cap, 1);
    char *b = cap ? a_alloc(cap) : 0;
    if (cap && !b) return -1;
    while (g_ls.task && task_find_id(g_ls.task) >= 0) kpoll_sleep_ms(1);             /* another app is at it */
    g_ls.task = task_id(task_current()); g_ls.b = b; g_ls.cap = cap; g_ls.n = 0;
    vfs_list_dir(path, ls_one);
    uint32_t n = g_ls.n;
    g_ls.task = 0;
    if (cap && n) out(p, at, b, n < cap ? n : cap);
    a_free(b);
    return (int32_t)n;
}
static int32_t sys_wall(struct uproc *p)
{
    syw_wall_t w;
    in(p, &w, user_arg(p, 0), sizeof w);
    w.path[FM_PATH - 1] = 0;
    if (w.w < 1 || w.h < 1 || w.w > 32768 || w.h > 32768 || (uint64_t)w.w * (uint64_t)w.h * 4u > DATAMAX * 4ull) return -1;
    uint32_t n = (uint32_t)w.w * (uint32_t)w.h * 4u;
    char *k = g_data(p, user_arg(p, 1), n);
    int32_t r = k ? images_wall_set((const uint32_t *)(const void *)k, w.w, w.h, w.path) : -1;
    a_free(k);
    return r;
}
static int32_t sys_player(struct uproc *p)
{
    static syw_player_t s;
    int i = player_index();
    memset(&s, 0, sizeof s);
    s.state = player_state(); s.index = i; s.count = player_queue_count(); s.shuffle = player_shuffle(); s.repeat = player_repeat(); s.radio = player_is_radio();
    s.sound = snd_ready(); s.muted = snd_muted(); s.volume = snd_volume(); s.cd = cdv_present();
    s.changes = player_changes(); s.pos = player_pos_ms(); s.len = player_len_ms();
#define PUT(f, v) do { const char *v_ = (v); if (v_) strncpy(s.f, v_, sizeof s.f - 1); } while (0)
    PUT(title, player_title()); PUT(artist, player_artist()); PUT(album, player_album()); PUT(format, player_format());
    PUT(error, player_error()); PUT(radio_error, radio_error()); PUT(station, player_radio_station());
    if (i >= 0) PUT(path, player_queue_path(i));
#undef PUT
    out(p, user_arg(p, 0), &s, sizeof s);
    return 0;
}
static int32_t sys_log(struct uproc *p)
{
    int from = I(p, 0), most = I(p, 2), k = 0;
    uintptr_t at = user_arg(p, 1);
    static syw_line_t l;
    if (from < 0 || most < 0) return -1;
    for (; k < most && from + k < klog_count(); k++, at += sizeof l) {
        const char *s = klog_text(from + k);
        memset(&l, 0, sizeof l);
        l.ms = klog_ms(from + k); l.level = klog_level(from + k);
        if (s) strncpy(l.text, s, sizeof l.text - 1);
        out(p, at, &l, sizeof l);
    }
    return k;
}

/* what the app keeps while it is closed: one block for each, for as long as
   the system runs (so not from a_alloc(), which ends with the app) */
typedef struct keep { struct keep *next; const char *of; uint32_t n; uint8_t b[]; } keep_t;
static keep_t *g_keep;
/* The Stopwatch is a page of the Clock, and the Text Editor is Haven Code with
   less around it: they go on with each other's. */
static const char *keep_of(const ring3app_t *a)
{
    return !strcmp(a->id, "stopwatch") ? "clock" : !strcmp(a->id, "edit") ? "code" : a->id;
}
static int32_t sys_keep(struct uproc *p, inst_t *m)
{
    uintptr_t at = user_arg(p, 0);
    uint32_t n = U(p, 1);
    int save = I(p, 2);
    const char *of = keep_of(m->sys);
    keep_t *k = g_keep;
    if (!n || n > RING3_KEEP) return -1;
    room(p, at, n, !save);
    while (k && strcmp(k->of, of)) k = k->next;
    if (k && k->n != n) return -1;                                     /* the size is the program's: it never changes */
    if (!save) { if (k) out(p, at, k->b, n); return k != 0; }
    if (!k) {
        if (!(k = kmalloc(sizeof *k + n))) return -1;
        k->of = of; k->n = n; k->next = g_keep;
        memset(k->b, 0, n);
        g_keep = k;
    }
    in(p, k->b, at, n);
    return 1;
}

static int32_t sys_call(struct uproc *p, inst_t *m)
{
    int what = I(p, 0), a = I(p, 1);
    uintptr_t at = user_arg(p, 2);
    uint32_t need = what <= SYC_CLASSIC ? 0 : what <= SYC_ALARM_SILENCE ? MAY_ALARMS : what <= SYC_FAT16 ? MAY_FOLDERS : what <= SYC_WALL_NONE ? MAY_WALL : what <= SYC_ADMIN ? MAY_LOG : MAY_MUSIC;
    alarm_t al, *ap;
    char t[40];
    if (what < 0 || (m->sys->may & need) != need) return -1;
    switch (what) {
    case SYC_POINTER_SHOW: appptr_show(a != 0); return 0;
    case SYC_WHEEL: pxui_take_wheel(a != 0); return 0;
    case SYC_ARG: return ring3apps_arg(m->sys);
    case SYC_CTRL_C: {
        int was = m->ctrl_c;
        m->ctrl_c = 0;
        return was || (task_is_front() && keyboard_take_ctrl_c()); }
    case SYC_CLASSIC: return boot_is_classic();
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
    case SYC_USB: return usbv_present() ? usbv_writable() ? 3 : 1 : 0;
    case SYC_FAT16: return vfs_using_fat16();
    case SYC_WALL_NOW: {
        syw_wall_t w; memset(&w, 0, sizeof w);
        w.has = vga_wm_has_wallpaper(); w.lite = vga_wm_lite(); strncpy(w.path, cfg_wall_img(), sizeof w.path - 1);
        out(p, at, &w, sizeof w);
        return 0; }
    case SYC_WALL_NONE: images_wall_none(); return 0;
    case SYC_LOG_COUNT: return klog_count();
    case SYC_LOG_DROPPED: return klog_dropped();
    case SYC_ADMIN: return current_user_admin();
    case SYC_PLAY: return a >= 0 && a < player_queue_count() ? player_play_index(a) : -1;
    case SYC_TOGGLE: player_toggle(); return 0;
    case SYC_STOP: player_stop(); return 0;
    case SYC_NEXT: player_next(); return 0;
    case SYC_PREV: player_prev(); return 0;
    case SYC_SEEK: player_seek_ms(a < 0 ? 0 : (uint32_t)a); return 0;
    case SYC_SHUFFLE: player_set_shuffle(a != 0); return 0;
    case SYC_REPEAT: player_set_repeat(a < 0 || a > 2 ? 0 : a); return 0;
    case SYC_CLEAR: player_queue_clear(); return 0;
    case SYC_VOLUME: snd_set_volume(a < 0 ? 0 : a > 100 ? 100 : a); return 0;
    case SYC_MUTE: snd_set_muted(a != 0); return 0;
    case SYC_KEEP_VOLUME: cfg_save(); return 0;
    case SYC_RADIO_COUNT: return radio_count();
    case SYC_RADIO_GET: {
        const radio_station_t *r = a >= 0 && a < radio_count() ? radio_get(a) : 0;
        syw_station_t s; memset(&s, 0, sizeof s);
        if (!r) return 0;
        s.kbps = r->kbps; s.fav = r->fav; strncpy(s.name, r->name, sizeof s.name - 1); strncpy(s.info, r->info, sizeof s.info - 1);
        out(p, at, &s, sizeof s);
        return 1; }
    case SYC_RADIO_FIND: { char w[48]; if (text_at(p, at, w, sizeof w) < 0) user_bad(p, at); return radio_search(a, w); }
    case SYC_RADIO_PLAY: return a >= 0 && a < radio_count() ? radio_play(a) : -1;
    case SYC_RADIO_FAV: return radio_fav(a);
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
        T(p, 0, a, FM_PATH + 1);
        r = sys_path(m, a, 0) ? g_read(p, FROM_SYS, a, user_arg(p, 1), U(p, 2), vfs_file_size(a)) : -1;
        break;
    case SYW_SIZE: T(p, 0, a, FM_PATH + 1); r = sys_path(m, a, 0) ? vfs_file_size(a) : -1; break;
    case SYW_WRITE: {
        uint32_t n = U(p, 2);
        T(p, 0, a, FM_PATH + 1);
        char *k = n <= (m->sys->may & MAY_FOLDERS ? DATAMAX : SYW_FILE_MAX) && sys_path(m, a, 1) ? g_data(p, user_arg(p, 1), n) : 0;
        r = k ? vfs_write(a, k, n) : -1;
        a_free(k);
        if (r >= 0) ring3apps_wrote(m->sys);
        break; }
    case SYW_STAT:   T(p, 0, a, FM_PATH + 1); r = !(sys_folder(m, a) || sys_path(m, a, 0)) || !(!a[0] || !strcmp(a, "/") || vfs_exists(a) || vfs_is_dir(a)) ? 0 : vfs_is_dir(a) || !a[0] ? 2 : 1; break;
    case SYW_LIST:   T(p, 0, a, FM_PATH + 1); r = sys_folder(m, a) ? sys_list(p, a) : -1; break;
    case SYW_MKDIR:  T(p, 0, a, FM_PATH + 1); r = sys_folder(m, a) ? vfs_mkdir(a) : -1; break;
    case SYW_DELETE: T(p, 0, a, FM_PATH + 1); r = sys_path(m, a, 0) ? vfs_delete(a) : -1; break;
    case SYW_HTTP:   r = py_http(p, m); break;
    case SYW_WALL:   r = m->sys->may & MAY_WALL ? sys_wall(p) : -1; break;
    case SYW_LOG:    r = m->sys->may & MAY_LOG ? sys_log(p) : -1; break;
    case SYW_SIGNINS: {
        const char *s = m->sys->may & MAY_LOG && current_user_admin() ? audit_text() : 0;
        uint32_t n = s ? (uint32_t)strlen(s) + 1u : 0;
        if (n && n <= U(p, 1)) { out(p, user_arg(p, 0), s, n); r = (int32_t)n - 1; } else r = -1;
        break; }
    case SYW_FONT: if (U(p, 1) == SYW_FONT_SIZE) out(p, user_arg(p, 0), vga_font_aa(), SYW_FONT_SIZE); else r = -1; break;
    case SYW_OPEN: {
        syw_open_t o; memset(&o, 0, sizeof o);
        room(p, user_arg(p, 0), sizeof o, 1);
        if ((r = ring3apps_open(m->sys, o.path, &o.hex))) out(p, user_arg(p, 0), &o, sizeof o);
        break; }
    case SYW_CWD: { char full[128] = ""; T(p, 0, a, FM_PATH + 1); make_path(full, a); out(p, user_arg(p, 1), full, sizeof full); break; }
    case SYW_PLAYER: r = m->sys->may & MAY_MUSIC ? sys_player(p) : -1; break;
    case SYW_SONG: T(p, 0, a, FM_PATH + 1); r = !(m->sys->may & MAY_MUSIC) || !sys_path(m, a, 0) ? -1 : I(p, 1) ? player_play_file(a) : player_queue_add(a); break;
    case SYW_PIN: T(p, 0, a, FM_PATH + 1); r = sys_folder(m, a) ? desktop_pin_file(a) : -1; break;
    case SYW_FRONT: r = task_is_front(); break;
    case SYW_KEEP: r = sys_keep(p, m); break;
    case SYW_CALL: r = sys_call(p, m); break;
    default: r = -1;
    }
    if (px_canvas_active()) pxui_end();
    return r;
}

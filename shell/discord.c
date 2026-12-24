/* shell/discord.c -- Discord (v0.9.15.1, much more of it in v0.9.20.4).
 *
 * Kyan, 7 Dec 2026: "now we have internet make an basic port of
 * Discord?? Bc iPhone tethering works??" -- and on 23 Dec: "Discord with
 * every feature".
 *
 * WHAT IT IS
 *   Discord's own REST API over HTTPS (net/http.c http_request, BearSSL)
 *   and its gateway, the WebSocket that pushes what happens.
 *
 * THE ACCOUNT. A token from his own account or a bot's, found out by
 * trying. HE WAS TOLD, and the sign-in screen says it: Discord's terms do
 * not allow other clients on a user account, and Discord can disable an
 * account for it. This client says who it is (User-Agent: HavenDOS) and
 * does nothing on its own that a person did not ask for: it reads what is
 * on the screen, and that is all. Where Discord asks for a captcha it says
 * so: a captcha is for a person in a browser.
 *
 * v0.9.20.4
 *   - THE NETWORK IS BEHIND (include/bgjob.h). Every request, and opening
 *     the gateway, used to hold the whole desktop. Now a job makes it:
 *     BG_CHAT the requests, one after the other (api() waits for its own,
 *     the desktop goes on; quiet() does not even wait), BG_CHATPIC the
 *     pictures and downloads. All they share with the app are the few
 *     variables named at each.
 *   - The app goes on while another one is in front, so a message is
 *     announced when it is sent and not when Discord is looked at.
 *   - Replies, editing, deleting, reactions, every emoji, formatting
 *     (shell/dctext.c), all pictures of a message, files both ways, link
 *     previews, stickers, polls (to read), pins, search, threads and
 *     forums, older messages, read marks shared with the phone, hidden
 *     channels hidden, who is in voice, muted means quiet.
 *   - NOT: voice and video (Opus, a microphone, and since March 2026 the
 *     DAVE end-to-end encryption that Discord refuses callers without),
 *     slash commands, GIF search, server settings, adding friends.
 *
 * DISCORD.CFG keeps token=, guild=, channel= and, for testing against a
 * local stand-in, api= (http://host:port/api/v10), ra=, gw= and cdn=.
 *
 * shell/discord_ui.inc draws; shell/dctext.c is the text.
 */
#include "../include/types.h"
#include "../include/version.h"
#include "../include/string.h"
#include "../include/pxui.h"
#include "../include/wm.h"
#include "../include/keys.h"
#include "../include/http.h"
#include "../include/rtc.h"
#include "../include/toast.h"
#include "../include/ws.h"
#include "../include/qr.h"
#include "../include/tls_bear.h"
#include "pit.h"
#include "../include/klog.h"
#include "../include/png.h"
#include "../include/bgjob.h"
#include "../include/task.h"
#include "../include/clipboard.h"
#include "../include/filepick.h"
#include "../include/dctext.h"
#include "../third_party/bearssl/inc/bearssl.h"

extern void *kmalloc(uint32_t size);
extern void  kfree(void *p);
extern int   vfs_read(const char *name, char *buf, uint32_t bufsz);
extern int   vfs_write(const char *name, const char *data, uint32_t size);
extern uint32_t vfs_size(const char *name) __attribute__((weak));
extern uint32_t get_ticks(void);
extern void  kpoll_sleep_ms(uint32_t ms);
extern int   klog_snprintf(char *buf, int cap, const char *fmt, ...);
extern int   net_is_up(void) __attribute__((weak));
extern void  notif_push(const char *msg);
extern int   chrome_take_close(void);
extern int   kbd_shift(void);

#define CFG_FILE  "DISCORD.CFG"
#define TOK_FILE  "DISCORD.TXT"
#define BUF_MAX   (1024 * 1024)
#define MAXG 100                /* Discord's own limits: 100 servers (200 with Nitro), 500 channels */
#define MAXC 500
#define MAXM 400                /* messages kept of the open channel */
#define PAGE 50                 /* ... asked for at a time */
#define FILE_MAX (10 * 1024 * 1024)      /* what Discord takes from a free account */
#define SAVE_MAX (24 * 1024 * 1024)

typedef struct { char id[24], name[64], icon[40]; uint64_t perms; int owner, nrole; uint64_t role[32]; } dguild_t;   /* nrole -1: not asked */
enum { CH_TEXT = 0, CH_DM = 1, CH_VOICE = 2, CH_GROUP = 3, CH_CAT = 4, CH_NEWS = 5, CH_STAGE = 13, CH_FORUM = 15, CH_MEDIA = 16 };
typedef struct { char id[24], name[64], parent[24], uid[24], av[40]; char *topic; uint64_t last, perm; int type, pos; } dchan_t;   /* uid, av: who a DM is with */
typedef struct { char *url, *src; char name[64]; int w, h, pic; uint32_t size; } datt_t;     /* url: through the media proxy; src: the file itself */
typedef struct { char *title, *desc, *url; char site[48]; uint32_t col; datt_t pic; } dembed_t;
typedef struct { char id[24], name[44]; int n, me; } dreact_t;       /* id "": name is the emoji itself */
typedef struct {
    char id[24], aid[24], author[40], av[40];
    uint32_t t;                                       /* UTC */
    int   type, mine, bot, edited, forwarded, pinged, open, pinned;
    char *raw;                                        /* as Discord sent it */
    datt_t   *at; int nat;
    dembed_t *em; int nem;
    dreact_t *re; int nre;
    char *poll;
    char rid[24], rauth[40], rtext[120]; int reply;   /* what it answers */
    char tid[24], tname[64]; int tcount;              /* the thread started from it */
    char ch[24];                                      /* its channel, in search results */
    int  mw, mh;                                      /* the height worked out for a width */
} dmsg_t;
typedef struct { char id[24], name[80]; uint64_t last; int n, locked; } dthread_t;

static char     g_tok[96], g_api[128] = "https://discord.com/api/v10";
static char     g_ra[128] = "wss://remote-auth-gateway.discord.gg/?v=2";   /* QR login */
#define GW_DEFAULT "wss://gateway.discord.gg/?v=10&encoding=json"
static char     g_gw[128] = GW_DEFAULT;                                    /* v0.9.15.3 */
static char     g_gsel[24], g_csel[24];
static dguild_t *g_g; static int g_ng;
static dchan_t  *g_c; static int g_nc;
static dmsg_t   *g_m; static int g_nm;                /* oldest first */
static dmsg_t   *g_pm; static int g_npm;              /* the side panel's */
static dthread_t g_th[50]; static int g_nth;
static char     g_cname[80], g_cpar[24];              /* the open channel; a thread's parent */
static int      g_ctype;
static uint64_t g_cperm;
static int      g_more, g_detached;                   /* older ones to load; not at the newest */
static char     g_me[24];                             /* our own id */
static char     g_me_name[40], g_me_user[40], g_me_av[40]; /* v0.9.15.4: the profile panel */
static char     g_my_status[12] = "online", g_custom[64];
static int      g_user, g_nitro;                      /* 1: an account's token, not a bot's */
typedef struct { char id[24], name[40], av[40]; } dfriend_t;
static dfriend_t g_f[200]; static int g_nf;           /* friends, at Home */
static dfriend_t g_rq_in[20]; static int g_nrq;       /* ... who want to be */
#define HOME "@me"
static char    *g_buf;
static char     g_status[120];
static int      g_tz_min = 0x7fffffff;                /* local - UTC, from a Date header */
static void unread_clear(const char *ch);              /* v0.9.15.3, the gateway */
static int  msg_append(const char *o);
static int  g_nhits;                                  /* places to click: none after a change, until the next drawing */
static int  at_home(void) { return !strcmp(g_gsel, HOME); }
static int  in_front(void) { return !task_ready() || task_front() == task_current(); }

/* a word about what was done, for a moment, at the bottom of the window: a
   toast (shell/toast.c) is in letters, which a window in pixels covers */
static char g_said[160]; static uint32_t g_said_until;
static void cpy(char *d, const char *s, int cap);
static void say(const char *s) { cpy(g_said, s, sizeof g_said); g_said_until = (get_ticks() + 300u) | 1u; }

/* names by id, for mentions and typing: everyone seen so far */
typedef struct { uint64_t id; char name[40]; } dname_t;
#define NAMES 600
static dname_t g_nam[NAMES]; static int g_nnam, g_namat;
static const char *name_get(uint64_t id)
{
    for (int i = 0; i < g_nnam; i++) if (g_nam[i].id == id) return g_nam[i].name;
    return 0;
}
static void cpy(char *d, const char *s, int cap);
static void name_put(uint64_t id, const char *nm)
{
    if (!id || !nm[0]) return;
    for (int i = 0; i < g_nnam; i++) if (g_nam[i].id == id) { cpy(g_nam[i].name, nm, 40); return; }
    int at = g_nnam < NAMES ? g_nnam++ : (g_namat = (g_namat + 1) % NAMES);
    g_nam[at].id = id; cpy(g_nam[at].name, nm, 40);
}

/* ── pictures (v0.9.15.4) ──────────────────────────────────────────────
 * Kyan, 8 Dec: "no icons for servers no images". Server icons, avatars
 * and the pictures in messages, all as PNG -- HavenDOS has a PNG decoder
 * (kernel/png.c, from the Images app) and no JPEG or WebP one, so every
 * URL asks for PNG at the size it is shown:
 *   icons    <cdn>/icons/<guild>/<hash>.png?size=64
 *   avatars  <cdn>/avatars/<user>/<hash>.png?size=64
 *   pictures the attachment's or embed's proxy_url (media.discordapp.net)
 *            + format=png&width=W&height=H -- Discord's media proxy scales
 *            and converts, so a 4000x3000 photo arrives as a 400x300 PNG.
 * Fetched one at a time when nothing is being typed or clicked, only once
 * drawn (wanted), newest want first; up to 48 kept, the least recently
 * drawn thrown out first, ~12 MB at most. A failure is remembered, so a
 * picture that will not come is not asked for again on every frame.
 * v0.9.20.4: the job BG_CHATPIC fetches and decodes them. It and the app
 * share g_img: an entry it is at work on is IM_BUSY and stays where it is;
 * g_img_news counts what it finished. */
#define IMG_MAX     200
#define IMG_BYTES   (20u * 1024 * 1024)
#define IMG_DL_MAX  (3 * 1024 * 1024)
enum { IM_NONE, IM_WANT, IM_BUSY, IM_OK, IM_FAIL };
typedef struct { char url[640]; int st, w, h; uint32_t *px, used; } dimg_t;
static dimg_t   g_img[IMG_MAX];
static uint32_t g_img_frame;
static char     g_cdn[96] = "https://cdn.discordapp.com";
static uint8_t *g_dl;
static uint32_t g_img_pause;     /* ticks: no fetching before this */
static volatile uint32_t g_img_news;

static dimg_t *img_get(const char *url)
{
    if (!url || !url[0]) return 0;
    dimg_t *free_e = 0, *old = 0;
    for (int i = 0; i < IMG_MAX; i++) {
        dimg_t *e = &g_img[i];
        if (e->st == IM_NONE) { if (!free_e) free_e = e; continue; }
        if (!strcmp(e->url, url)) { e->used = g_img_frame; return e; }
        if (e->st != IM_BUSY && (!old || e->used < old->used)) old = e;
    }
    dimg_t *e = free_e ? free_e : old;
    if (!e) return 0;
    if (e->px) { kfree(e->px); e->px = 0; }
    if (strlen(url) >= sizeof e->url) { e->st = IM_FAIL; e->url[0] = 0; return e; }
    strcpy(e->url, url);
    e->st = IM_WANT; e->w = e->h = 0; e->used = g_img_frame;
    return e;
}
static uint32_t img_bytes(void)
{
    uint32_t n = 0;
    for (int i = 0; i < IMG_MAX; i++) if (g_img[i].px) n += (uint32_t)g_img[i].w * (uint32_t)g_img[i].h * 4u;
    return n;
}
static dimg_t *img_wanted(void)
{
    dimg_t *e = 0;
    for (int i = 0; i < IMG_MAX; i++)
        if (g_img[i].st == IM_WANT && g_img_frame - g_img[i].used < 3 && (!e || g_img[i].used > e->used)) e = &g_img[i];
    return e;
}
/* the job: one picture after the other for as long as there are any */
static int img_job(void *a)
{
    dimg_t *e; (void)a;
    while ((e = img_wanted()) != 0) {
        char u[100]; cpy(u, e->url, sizeof u);
        e->st = IM_BUSY;
        http_resp_t r; memset(&r, 0, sizeof r);
        r.body = g_dl; r.body_max = IMG_DL_MAX; r.follow_redirect = 1;
        int st = http_get(e->url, &r);
        if (st < 0) {
            /* the network said no (no DNS, no route, a timeout): a minute
               before the next one, and this one stays wanted */
            g_img_pause = get_ticks() + 6000u;
            klog(KLOG_WARN, "discord: pictures paused for a minute: %s (%s)", http_strerror(st), u);
            e->st = IM_WANT; g_img_news++;
            return 1;
        }
        if (r.status != 200 || r.body_len <= 0) {
            klog(KLOG_WARN, "discord: picture %d/%d: %s", st, r.status, u);
            e->st = IM_FAIL; g_img_news++; continue;
        }
        /* room: drop the least recently drawn until it fits */
        while (img_bytes() > IMG_BYTES) {
            dimg_t *o = 0;
            for (int i = 0; i < IMG_MAX; i++) if (g_img[i].px && &g_img[i] != e && (!o || g_img[i].used < o->used)) o = &g_img[i];
            if (!o) break;
            kfree(o->px); o->px = 0; o->st = IM_NONE; o->url[0] = 0;
        }
        int w, h;
        uint32_t *px = png_decode(g_dl, (uint32_t)r.body_len, &w, &h, 0x313338u);
        if (!px) {
            klog(KLOG_WARN, "discord: picture not decoded (%s): %s", png_error ? png_error : "?", u);
            e->st = IM_FAIL; g_img_news++; continue;
        }
        e->px = px; e->w = w; e->h = h; e->st = IM_OK; g_img_news++;
        bg_breathe();
    }
    return 0;
}
static void img_pump(void)
{
    if (bg_busy(BG_CHATPIC) || !img_wanted()) return;
    if (g_img_pause && (int32_t)(get_ticks() - g_img_pause) < 0) return;
    g_img_pause = 0;
    if (!g_dl && !(g_dl = (uint8_t *)kmalloc(IMG_DL_MAX))) { img_wanted()->st = IM_FAIL; return; }
    bg_start(BG_CHATPIC, "Discord pictures", img_job, 0);
}
static void job_wait(int kind);
static void img_drop_all(void)
{
    g_img_frame += 10;                       /* nothing is wanted any more: the job ends */
    job_wait(BG_CHATPIC);
    for (int i = 0; i < IMG_MAX; i++) { if (g_img[i].px) kfree(g_img[i].px); memset(&g_img[i], 0, sizeof g_img[i]); }
}

/* the picture scaled into (x,y,dw,dh), corners rounded by rad (dw/2 for a
   circle), clipped to the clip rectangle; 0 when it is not here yet */
static int g_clx0, g_cly0, g_clx1, g_cly1;
/* v0.9.19: was clip_set, the clipboard's name (include/clipboard.h) */
static void dc_clip(int x0, int y0, int x1, int y1) { g_clx0 = x0; g_cly0 = y0; g_clx1 = x1; g_cly1 = y1; px_canvas_clip(x0, y0, x1, y1); }
static int img_draw(dimg_t *e, int x, int y, int dw, int dh, int rad)
{
    if (!e) return 0;
    e->used = g_img_frame;
    if (e->st != IM_OK || dw <= 0 || dh <= 0) return 0;
    int cw, chh;
    uint32_t *cv = vga_wm_canvas(&cw, &chh);
    if (!cv) return 0;
    int x0 = x < g_clx0 ? g_clx0 : x, x1 = x + dw > g_clx1 ? g_clx1 : x + dw;
    int y0 = y < g_cly0 ? g_cly0 : y, y1 = y + dh > g_cly1 ? g_cly1 : y + dh;
    if (x1 > cw) x1 = cw;
    if (y1 > chh) y1 = chh;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    for (int py = y0; py < y1; py++) {
        int sy = (py - y) * e->h / dh;
        int dy = py - y < rad ? rad - (py - y) : py - y >= dh - rad ? (py - y) - (dh - rad - 1) : 0;
        uint32_t *row = cv + (uint32_t)py * (uint32_t)cw;
        const uint32_t *src = e->px + (uint32_t)sy * (uint32_t)e->w;
        for (int px = x0; px < x1; px++) {
            if (rad) {
                int dx = px - x < rad ? rad - (px - x) : px - x >= dw - rad ? (px - x) - (dw - rad - 1) : 0;
                if (dx && dy && dx * dx + dy * dy > rad * rad) continue;
            }
            row[px] = src[(px - x) * e->w / dw];
        }
    }
    return 1;
}


/* ── config ────────────────────────────────────────────────────────── */
static void cpy(char *d, const char *s, int cap){ int i = 0; while (s[i] && i < cap - 1) { d[i] = s[i]; i++; } d[i] = 0; }
static void trim(char *s)
{
    int n = (int)strlen(s);
    while (n && (s[n-1] == ' ' || s[n-1] == '\r' || s[n-1] == '\n' || s[n-1] == '\t')) s[--n] = 0;
    int k = 0; while (s[k] == ' ' || s[k] == '\t') k++;
    if (k) memmove(s, s + k, (size_t)(n - k + 1));
}
static char g_recent[400];               /* emoji used last, their names with commas */
static void cfg_load(void)
{
    static char t[1024];
    int n = vfs_read(CFG_FILE, t, sizeof t - 1);
    if (n > 0) {
        t[n] = 0;
        for (char *l = t; *l; ) {
            char *e = l; while (*e && *e != '\n') e++;
            char c = *e; *e = 0;
            char *v = l; while (*v && *v != '=') v++;
            if (*v) {
                *v++ = 0; trim(l); trim(v);
                if (!strcmp(l, "token")) cpy(g_tok, v, sizeof g_tok);
                else if (!strcmp(l, "guild")) cpy(g_gsel, v, sizeof g_gsel);
                else if (!strcmp(l, "channel")) cpy(g_csel, v, sizeof g_csel);
                else if (!strcmp(l, "api") && v[0]) cpy(g_api, v, sizeof g_api);
                else if (!strcmp(l, "kind")) g_user = !strcmp(v, "user");
                else if (!strcmp(l, "ra") && v[0]) cpy(g_ra, v, sizeof g_ra);
                else if (!strcmp(l, "gw") && v[0]) cpy(g_gw, v, sizeof g_gw);
                else if (!strcmp(l, "cdn") && v[0]) cpy(g_cdn, v, sizeof g_cdn);
                else if (!strcmp(l, "recent")) cpy(g_recent, v, sizeof g_recent);
                else if (!strcmp(l, "custom")) cpy(g_custom, v, sizeof g_custom);
                else if (!strcmp(l, "status") && v[0]) cpy(g_my_status, v, sizeof g_my_status);
            }
            if (!c) break;
            l = e + 1;
        }
    }
    if (!g_tok[0]) {                     /* a token left in a file, once */
        n = vfs_read(TOK_FILE, t, 200);
        if (n <= 0) n = vfs_read("/" TOK_FILE, t, 200);
        if (n <= 0) n = vfs_read("/USB/" TOK_FILE, t, 200);       /* on a USB stick */
        if (n > 0) { t[n] = 0; trim(t); cpy(g_tok, t, sizeof g_tok); }
    }
}
static void cfg_store(void)
{
    static char t[1024]; int n = 0;
    #define ADD(s) for (const char *_q = (s); *_q && n < (int)sizeof t - 2; _q++) t[n++] = *_q
    ADD("token="); ADD(g_tok); ADD("\n");
    ADD("guild="); ADD(g_gsel); ADD("\n");
    ADD("channel="); ADD(g_csel); ADD("\n");
    ADD("kind="); ADD(g_user ? "user" : "bot"); ADD("\n");
    if (strcmp(g_api, "https://discord.com/api/v10")) { ADD("api="); ADD(g_api); ADD("\n"); }
    if (strcmp(g_ra, "wss://remote-auth-gateway.discord.gg/?v=2")) { ADD("ra="); ADD(g_ra); ADD("\n"); }
    if (strcmp(g_gw, GW_DEFAULT)) { ADD("gw="); ADD(g_gw); ADD("\n"); }
    if (strcmp(g_cdn, "https://cdn.discordapp.com")) { ADD("cdn="); ADD(g_cdn); ADD("\n"); }
    if (strcmp(g_my_status, "online")) { ADD("status="); ADD(g_my_status); ADD("\n"); }
    if (g_custom[0]) { ADD("custom="); ADD(g_custom); ADD("\n"); }
    if (g_recent[0]) { ADD("recent="); ADD(g_recent); ADD("\n"); }
    #undef ADD
    vfs_write(CFG_FILE, t, (uint32_t)n);
}

/* ── JSON, just enough ─────────────────────────────────────────────── */
static const char *ws(const char *p){ while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t') p++; return p; }
static const char *skip_str(const char *p)
{
    if (*p != '"') return p;
    for (p++; *p && *p != '"'; p++) if (*p == '\\' && p[1]) p++;
    return *p ? p + 1 : p;
}
static const char *skip_val(const char *p)
{
    p = ws(p);
    if (*p == '"') return skip_str(p);
    if (*p == '{' || *p == '[') {
        int d = 0;
        for (; *p; p++) {
            if (*p == '"') { p = skip_str(p) - 1; continue; }
            if (*p == '{' || *p == '[') d++;
            else if (*p == '}' || *p == ']') { if (--d == 0) return p + 1; }
        }
        return p;
    }
    while (*p && *p != ',' && *p != '}' && *p != ']') p++;
    return p;
}
static int hexv(char c){ return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 0; }
/* one character of a string: its code point, p after it */
static const char *str_cp(const char *p, uint32_t *cp)
{
    if (*p != '\\') return p + dc_u8(p, cp);
    p++;
    switch (*p) {
    case 'n': *cp = '\n'; return p + 1;
    case 't': *cp = ' ';  return p + 1;
    case 'r': case 'b': case 'f': *cp = 0; return p + 1;
    case 'u': {
        for (int i = 1; i <= 4; i++) if (!p[i]) { *cp = 0; return p + i; }
        uint32_t c = (uint32_t)(hexv(p[1]) << 12 | hexv(p[2]) << 8 | hexv(p[3]) << 4 | hexv(p[4]));
        p += 5;
        if (c >= 0xD800 && c < 0xDC00 && p[0] == '\\' && p[1] == 'u' && p[2] && p[3] && p[4] && p[5]) {
            uint32_t lo = (uint32_t)(hexv(p[2]) << 12 | hexv(p[3]) << 8 | hexv(p[4]) << 4 | hexv(p[5]));
            c = 0x10000 + ((c - 0xD800) << 10) + ((lo - 0xDC00) & 0x3FF);
            p += 6;
        }
        *cp = c; return p; }
    case 0: *cp = 0; return p;
    default: return p + dc_u8(p, cp);
    }
}
/* the string at p into o, in our font's letters; p after it */
static const char *get_str(const char *p, char *o, int cap)
{
    int n = 0; uint32_t cp;
    p = ws(p);
    if (*p != '"') { if (cap) o[0] = 0; return skip_val(p); }
    for (p++; *p && *p != '"'; ) { p = str_cp(p, &cp); if (cp) n = dc_cp(o, n, cap, cp, 0); }
    if (cap) o[n < cap ? n : cap - 1] = 0;
    return *p ? p + 1 : p;
}
/* ... as UTF-8, nothing changed, in memory of its own (0: empty, or none) */
static char *dup_str(const char *p)
{
    if (!p) return 0;
    p = ws(p);
    if (*p != '"' || p[1] == '"') return 0;
    const char *e = skip_str(p);
    char *o = (char *)kmalloc((uint32_t)(e - p) + 4u); int n = 0; uint32_t cp;
    if (!o) return 0;
    for (p++; p < e && *p && *p != '"'; ) { p = str_cp(p, &cp); if (cp) n += dc_u8_put(cp, o + n); }
    o[n] = 0;
    return o;
}
static char *dup(const char *s) { char *o = (char *)kmalloc((uint32_t)strlen(s) + 1u); if (o) strcpy(o, s); return o; }
/* the value of key k in the object at p (p at '{'), or 0 */
static const char *field(const char *p, const char *k)
{
    p = ws(p);
    if (*p != '{') return 0;
    p++;
    for (;;) {
        p = ws(p);
        if (*p != '"') return 0;
        const char *ks = p + 1;
        p = skip_str(p);
        int kl = (int)(p - ks) - 1;
        p = ws(p); if (*p != ':') return 0;
        p = ws(p + 1);
        if (kl == (int)strlen(k) && !strncmp(ks, k, (size_t)kl)) return p;
        p = ws(skip_val(p));
        if (*p == ',') { p++; continue; }
        return 0;
    }
}
static void fstr(const char *obj, const char *k, char *o, int cap)
{
    const char *v = field(obj, k);
    if (v && *v == '"') get_str(v, o, cap); else if (cap) o[0] = 0;
}
static int fint(const char *obj, const char *k)
{
    const char *v = field(obj, k); int n = 0, neg = 0;
    if (!v) return 0;
    if (*v == '-') { neg = 1; v++; }
    while (*v >= '0' && *v <= '9') n = n * 10 + (*v++ - '0');
    return neg ? -n : n;
}
static int fbool(const char *obj, const char *k) { const char *v = field(obj, k); return v && !strncmp(v, "true", 4); }
/* an id or a permission set, with or without quotes */
static uint64_t fid(const char *obj, const char *k) { const char *v = field(obj, k); return !v ? 0 : dc_id(*v == '"' ? v + 1 : v); }
static void fraw(const char *obj, const char *k, char *o, int cap)     /* UTF-8, short */
{
    char *s = dup_str(field(obj, k)); cpy(o, s ? s : "", cap); if (s) kfree(s);
}
/* each element of the array at p: fn(element) */
static void each(const char *p, void (*fn)(const char *))
{
    p = ws(p);
    if (*p != '[') return;
    p++;
    for (;;) {
        p = ws(p);
        if (!*p || *p == ']') return;
        fn(p);
        p = ws(skip_val(p));
        if (*p == ',') p++;
    }
}

/* ── the network, behind (v0.9.20.4) ───────────────────────────────────
 * One request at a time in the job BG_CHAT. What the job and the app share:
 * g_rq (api() fills it in, starts the job and does not touch it until the
 * job has ended), g_q (quiet() adds at the end, the job takes from the
 * front) and g_gi (the server's roles and emoji, read when g_gi_done). */
/* The window can still be moved and left while something is waited for: only
   a task that reads the keyboard gives the desktop its clicks. What is typed
   meanwhile, and the X, come after it. */
static void job_follow(int kind, void (*now_and_then)(void))
{
    bg_follow_t f = { 0, { 0 } };
    uint32_t t = get_ticks();
    while (bg_busy(kind)) {
        bg_follow(&f);
        if (now_and_then && get_ticks() - t >= 40u) { t = get_ticks(); now_and_then(); }
    }
    bg_follow_end(&f);
}
static void job_wait(int kind)
{
    /* no canvas while others run: the pointer would be drawn into it */
    int a = px_canvas_active();
    if (a) pxui_end();
    job_follow(kind, 0);
    if (a) pxui_begin();
}
static int do_http(const char *method, const char *path, const char *ctype, const char *body, int blen, char *out, int cap)
{
    static char url[1024], hdr[400];               /* only one BG_CHAT job runs at a time */
    http_resp_t r;
    int st = 0;
    cpy(url, g_api, 200);
    strncat(url, path, sizeof url - (uint32_t)strlen(url) - 1);
    klog_snprintf(hdr, sizeof hdr, "Authorization: %s%s\r\nUser-Agent: %s\r\n%s%s%s", g_user ? "" : "Bot ", g_tok,
                  g_user ? "HavenDOS/" HAVENDOS_VER_NUM : "DiscordBot (https://techhavenstudios.com, " HAVENDOS_VER_NUM ") HavenDOS",
                  body ? "Content-Type: " : "", body ? (ctype ? ctype : "application/json") : "", body ? "\r\n" : "");
    for (int again = 0; ; again++) {
        memset(&r, 0, sizeof r);
        r.body = (uint8_t *)out; r.body_max = cap - 1;
        out[0] = 0;
        /* PUT and POST without a body still have to say so: Content-Length: 0 */
        int bare = !body && (!strcmp(method, "PUT") || !strcmp(method, "POST"));
        st = http_request(method, url, hdr, bare ? "" : body, bare ? 0 : blen, &r);
        out[r.body_len > 0 && r.body_len < cap ? r.body_len : 0] = 0;
        if (st > 0 && g_tz_min == 0x7fffffff) {
            /* "Date: Mon, 07 Dec 2026 17:05:31 GMT" against the clock here */
            for (const char *h = http_last_headers(); *h; h++)
                if ((h[0] == 'D' || h[0] == 'd') && !strncmp(h + 1, "ate: ", 5)) {
                    const char *c = h + 6;
                    while (*c && *c != ':') c++;
                    if (*c == ':' && c[-3] == ' ') {
                        int uh = (c[-2] - '0') * 10 + (c[-1] - '0'), um = (c[1] - '0') * 10 + (c[2] - '0');
                        uint8_t lh, lm, ls; rtc_get_time(&lh, &lm, &ls);
                        int d = (lh * 60 + lm) - (uh * 60 + um);
                        if (d > 720) d -= 1440;
                        if (d < -720) d += 1440;
                        g_tz_min = (d >= 0 ? d + 7 : d - 7) / 15 * 15;
                    }
                    break;
                }
        }
        /* "slow down": Discord says for how long. Short: wait, once. */
        if (st == 429 && !again) {
            const char *v = field(out, "retry_after"); int s = v ? fint(out, "retry_after") : 99;
            if (s <= 5) { sleep_ms((uint32_t)(s + 1) * 1000u); continue; }
        }
        return st;
    }
}
static int tz(void) { return g_tz_min == 0x7fffffff ? 0 : g_tz_min; }
static uint32_t now_utc(void)
{
    uint8_t d, mo, h, m, s; uint16_t y;
    rtc_get_date(&d, &mo, &y); rtc_get_time(&h, &m, &s);
    return dc_unix(y, mo, d, h, m, s) - (uint32_t)(tz() * 60);
}

static struct { const char *method, *ctype, *body; char path[700]; int blen, st; } g_rq;
static int rq_job(void *a) { (void)a; g_rq.st = do_http(g_rq.method, g_rq.path, g_rq.ctype, g_rq.body, g_rq.blen, g_buf, BUF_MAX); return 0; }
static void (*g_waiting)(void);                  /* called now and then while a long one goes */
/* a request and its answer, in g_buf. The status, or HTTP_ERR_*. */
static int api2(const char *method, const char *path, const char *ctype, const char *body, int blen)
{
    int a = px_canvas_active();
    if (a) pxui_end();
    job_wait(BG_CHAT);
    g_rq.method = method; g_rq.ctype = ctype; g_rq.body = body; g_rq.blen = blen;
    cpy(g_rq.path, path, sizeof g_rq.path);
    if (!bg_start(BG_CHAT, "Discord", rq_job, 0)) g_rq.st = HTTP_ERR_NOMEM;
    job_follow(BG_CHAT, g_waiting);
    if (a) pxui_begin();
    return g_rq.st;
}
static int api(const char *method, const char *path, const char *body) { return api2(method, path, 0, body, body ? (int)strlen(body) : 0); }

/* small things nobody waits for: read marks, reactions, "is typing" */
typedef struct { const char *method; char path[300], body[80]; int tell; } quiet_t;
#define QUIETS 24
static quiet_t g_q[QUIETS]; static volatile int g_nq;
static volatile int g_qerr; static char g_qmsg[120];     /* one that mattered failed */
static char g_gi_want[24]; static char g_gi_id[24]; static char *g_gi; static volatile int g_gi_done;
#define GI_MAX (512 * 1024)
static void err_text(int st, const char *what, char *o, int cap);
static int quiet_job(void *a)
{
    static char out[4096]; static quiet_t q; (void)a;
    for (;;) {
        if (g_nq) {
            q = g_q[0];
            memmove(&g_q[0], &g_q[1], sizeof g_q[0] * (size_t)(QUIETS - 1)); g_nq--;
            int st = do_http(q.method, q.path, 0, q.body[0] ? q.body : 0, (int)strlen(q.body), out, sizeof out);
            if ((st < 200 || st > 299) && q.tell) { const char *b = g_buf; g_buf = out; err_text(st, "Reaction", g_qmsg, sizeof g_qmsg); g_buf = (char *)b; g_qerr = 1; }
            continue;
        }
        if (g_gi_want[0] && !g_gi_done && (g_gi || (g_gi = (char *)kmalloc(GI_MAX)))) {
            char p[48]; strcpy(p, "/guilds/"); strcat(p, g_gi_want);
            cpy(g_gi_id, g_gi_want, sizeof g_gi_id); g_gi_want[0] = 0;
            if (do_http("GET", p, 0, 0, 0, g_gi, GI_MAX) == 200) g_gi_done = 1;
            continue;
        }
        return 0;
    }
}
static void quiet_pump(void)
{
    if ((g_nq || (g_gi_want[0] && !g_gi_done)) && !bg_busy(BG_CHAT)) bg_start(BG_CHAT, "Discord", quiet_job, 0);
}
static void quiet(const char *method, const char *path, const char *body, int tell)
{
    if (g_nq >= QUIETS) return;
    quiet_t *q = &g_q[g_nq];
    q->method = method; q->tell = tell; cpy(q->path, path, sizeof q->path); cpy(q->body, body ? body : "", sizeof q->body);
    g_nq++;
    quiet_pump();
}

static void err_text(int st, const char *what, char *o, int cap)
{
    char m[90] = "";
    if (st > 0 && g_buf && g_buf[0] == '{') {
        if (field(g_buf, "captcha_key")) cpy(m, "Discord wants a captcha first. Do this one on your phone.", sizeof m);
        else fstr(g_buf, "message", m, sizeof m);
    }
    const char *why =
        st == 401 ? "the token was refused (401). F2 changes it" :
        st == 429 ? "too much at once. Wait a moment (429)" :
        st == 413 ? "the file is too big for Discord" :
        m[0] ? m :
        st == 403 ? "you may not do this here (403)" :
        st == 404 ? "not found (404)" :
        st < 0 ? http_strerror(st) : "Discord said no";
    klog_snprintf(o, cap, st > 0 && !m[0] && st != 401 && st != 403 && st != 404 && st != 413 && st != 429 ? "%s: %s (%d)" : "%s: %s", what, why, st);
}
static void say_err(int st, const char *what) { err_text(st, what, g_status, sizeof g_status); }
static int ok2(int st) { return st >= 200 && st < 300; }

/* ── servers and channels ──────────────────────────────────────────── */
static dguild_t *guild_of(const char *id) { for (int i = 0; i < g_ng; i++) if (!strcmp(g_g[i].id, id)) return &g_g[i]; return 0; }
static void on_guild(const char *o)
{
    if (g_ng >= MAXG) return;
    dguild_t *g = &g_g[g_ng]; memset(g, 0, sizeof *g);
    fstr(o, "id", g->id, sizeof g->id);
    fstr(o, "name", g->name, sizeof g->name);
    fstr(o, "icon", g->icon, sizeof g->icon);
    g->owner = fbool(o, "owner"); g->perms = fid(o, "permissions"); g->nrole = -1;
    if (g->id[0]) g_ng++;
}
static dguild_t *g_role_of;
static void on_role_id(const char *o)
{
    if (*o == '"' && g_role_of->nrole < (int)(sizeof g_role_of->role / sizeof g_role_of->role[0])) g_role_of->role[g_role_of->nrole++] = dc_id(o + 1);
}
/* which roles are mine there: with them, what I may see (asked once) */
static void my_roles(dguild_t *g)
{
    if (!g || g->nrole >= 0) return;
    char p[80]; strcpy(p, g_user ? "/users/@me/guilds/" : "/guilds/"); strcat(p, g->id);
    if (g_user) strcat(p, "/member"); else { strcat(p, "/members/"); strcat(p, g_me); }
    if (api("GET", p, 0) != 200) return;
    const char *r = field(g_buf, "roles");
    if (r) { g_role_of = g; g->nrole = 0; each(r, on_role_id); }
}
static dguild_t *g_cg;                             /* whose channels are being read */
static dc_perm_t g_pp;
static void on_overwrite(const char *o)
{
    uint64_t id = fid(o, "id"), al = fid(o, "allow"), de = fid(o, "deny");
    if (fint(o, "type") == 1) { if (id == dc_id(g_me)) { g_pp.me_a = al; g_pp.me_d = de; } return; }
    if (id == dc_id(g_cg->id)) { g_pp.ev_a = al; g_pp.ev_d = de; return; }
    for (int i = 0; i < g_cg->nrole; i++) if (g_cg->role[i] == id) { g_pp.ro_a |= al; g_pp.ro_d |= de; return; }
}
static void chans_clear(void) { for (int i = 0; i < g_nc; i++) if (g_c[i].topic) kfree(g_c[i].topic); g_nc = 0; g_nhits = 0; }
static void on_chan(const char *o)
{
    if (g_nc >= MAXC) return;
    dchan_t *c = &g_c[g_nc]; memset(c, 0, sizeof *c);
    c->type = fint(o, "type");
    if (c->type != CH_TEXT && c->type != CH_NEWS && c->type != CH_CAT && c->type != CH_VOICE && c->type != CH_STAGE && c->type != CH_FORUM && c->type != CH_MEDIA) return;
    c->perm = ~0ull;
    if (g_cg && g_cg->nrole >= 0 && !g_cg->owner && g_cg->perms) {
        memset(&g_pp, 0, sizeof g_pp); g_pp.base = g_cg->perms;
        const char *w = field(o, "permission_overwrites"); if (w) each(w, on_overwrite);
        c->perm = dc_perms(&g_pp);
        if (!(c->perm & DCP_VIEW) && c->type != CH_CAT) return;            /* hidden, as in Discord */
    }
    fstr(o, "id", c->id, sizeof c->id);
    fstr(o, "name", c->name, sizeof c->name);
    fstr(o, "parent_id", c->parent, sizeof c->parent);
    c->topic = dup_str(field(o, "topic"));
    c->last = fid(o, "last_message_id");
    c->pos = fint(o, "position");
    g_nc++;
}
static int cat_pos(const char *id)
{
    if (!id[0]) return -1;
    for (int i = 0; i < g_nc; i++) if (g_c[i].type == CH_CAT && !strcmp(g_c[i].id, id)) return g_c[i].pos;
    return -1;
}
static int is_voice(int t) { return t == CH_VOICE || t == CH_STAGE; }
/* a category, then its channels, voice last; channels with none first */
static int chan_key(const dchan_t *c)
{
    int cat = (c->type == CH_CAT ? c->pos : cat_pos(c->parent)) + 1, p = c->pos > 990 ? 990 : c->pos;
    return cat * 2000 + (c->type == CH_CAT ? 0 : 1 + p + (is_voice(c->type) ? 1000 : 0));
}
static int chan_after(const dchan_t *a, const dchan_t *b)
{
    int ka = chan_key(a), kb = chan_key(b);
    if (ka / 2000 == kb / 2000) {                  /* two categories can have one position */
        uint64_t ca = dc_id(a->type == CH_CAT ? a->id : a->parent), cb = dc_id(b->type == CH_CAT ? b->id : b->parent);
        if (ca != cb) return ca > cb;
    }
    return ka != kb ? ka > kb : dc_id(a->id) > dc_id(b->id);
}
static void sort_chans(void)
{
    for (int i = 1; i < g_nc; i++)
        for (int j = i; j > 0 && chan_after(&g_c[j - 1], &g_c[j]); j--) { dchan_t t = g_c[j]; g_c[j] = g_c[j - 1]; g_c[j - 1] = t; }
    /* a category with nothing in it that I may see */
    int n = 0;
    for (int i = 0; i < g_nc; i++) {
        if (g_c[i].type == CH_CAT) {
            int any = 0;
            for (int k = 0; k < g_nc; k++) if (g_c[k].type != CH_CAT && !strcmp(g_c[k].parent, g_c[i].id)) any = 1;
            if (!any) { if (g_c[i].topic) kfree(g_c[i].topic); continue; }
        }
        if (n != i) g_c[n] = g_c[i];
        n++;
    }
    g_nc = n;
}
/* a display name from a user object, remembered */
static void user_name(const char *u, char *o, int cap)
{
    fstr(u, "global_name", o, cap);
    if (!o[0]) fstr(u, "username", o, cap);
    name_put(fid(u, "id"), o);
}

/* ── messages ──────────────────────────────────────────────────────── */
static int dc_line(const char *raw, char *o, int cap);      /* one plain line of a message (discord_ui.inc) */
static void att_free(datt_t *a) { if (a->url) kfree(a->url); if (a->src) kfree(a->src); a->url = a->src = 0; }
static void msg_free(dmsg_t *m)
{
    for (int i = 0; i < m->nat; i++) att_free(&m->at[i]);
    for (int i = 0; i < m->nem; i++) { dembed_t *e = &m->em[i]; kfree(e->title); kfree(e->desc); kfree(e->url); att_free(&e->pic); }
    kfree(m->at); kfree(m->em); kfree(m->re); kfree(m->raw); kfree(m->poll);
    memset(m, 0, sizeof *m);
    g_nhits = 0;                                   /* links point into messages */
}
static void msgs_clear(dmsg_t *l, int *n) { for (int i = 0; i < *n; i++) msg_free(&l[i]); *n = 0; g_nhits = 0; }

static dmsg_t *g_pmsg;                             /* the message being read */
static const char *ext_of(const char *n) { const char *d = ""; for (; *n; n++) if (*n == '.') d = n + 1; return d; }
static void on_att(const char *o)
{
    dmsg_t *m = g_pmsg;
    if (m->nat >= 10) return;
    if (!m->at) { if (!(m->at = (datt_t *)kmalloc(sizeof(datt_t) * 10))) return; memset(m->at, 0, sizeof(datt_t) * 10); }
    datt_t *a = &m->at[m->nat];
    char ct[32]; fstr(o, "content_type", ct, sizeof ct);
    fstr(o, "filename", a->name, sizeof a->name);
    a->w = fint(o, "width"); a->h = fint(o, "height"); a->size = (uint32_t)fint(o, "size");
    a->src = dup_str(field(o, "url"));
    a->url = dup_str(field(o, "proxy_url"));
    if (!a->url && a->src) a->url = dup(a->src);
    /* a video has a size too, but is no picture */
    a->pic = a->w > 0 && a->h > 0 && a->url && (!ct[0] || !strncmp(ct, "image/", 6)) && strncmp(ct, "image/svg", 9);
    m->nat++;
}
static void on_sticker(const char *o)
{
    dmsg_t *m = g_pmsg; int f = fint(o, "format_type");
    if (m->nat >= 10) return;
    if (!m->at) { if (!(m->at = (datt_t *)kmalloc(sizeof(datt_t) * 10))) return; memset(m->at, 0, sizeof(datt_t) * 10); }
    datt_t *a = &m->at[m->nat]; char id[24], u[160];
    fstr(o, "id", id, sizeof id); fstr(o, "name", a->name, sizeof a->name);
    a->w = a->h = 160;
    if (f == 1 || f == 2) {                        /* PNG, and APNG: its first picture */
        cpy(u, g_cdn, 96); strcat(u, "/stickers/"); strcat(u, id); strcat(u, ".png?size=160");
        a->url = dup(u); a->pic = 2;               /* 2: the address as it is */
    }
    m->nat++;
}
static void on_embed(const char *o)
{
    dmsg_t *m = g_pmsg;
    if (m->nem >= 4) return;
    char ty[16]; fstr(o, "type", ty, sizeof ty);
    if (!m->em) { if (!(m->em = (dembed_t *)kmalloc(sizeof(dembed_t) * 4))) return; memset(m->em, 0, sizeof(dembed_t) * 4); }
    dembed_t *e = &m->em[m->nem];
    const char *p = field(o, "provider"), *a = field(o, "author"), *im = field(o, "image");
    if (p && *p == '{') fstr(p, "name", e->site, sizeof e->site);
    if (!e->site[0] && a && *a == '{') fstr(a, "name", e->site, sizeof e->site);
    e->title = dup_str(field(o, "title")); e->desc = dup_str(field(o, "description")); e->url = dup_str(field(o, "url"));
    e->col = field(o, "color") ? (uint32_t)fint(o, "color") : 0x4e5058u;
    if (!im || *im != '{') im = field(o, "thumbnail");
    if (im && *im == '{') {
        e->pic.w = fint(im, "width"); e->pic.h = fint(im, "height");
        e->pic.url = dup_str(field(im, "proxy_url")); e->pic.src = dup_str(field(im, "url"));
        if (!e->pic.url && e->pic.src) e->pic.url = dup(e->pic.src);
        e->pic.pic = e->pic.w > 0 && e->pic.h > 0 && e->pic.url;
        cpy(e->pic.name, "picture.png", sizeof e->pic.name);
    }
    /* a link to a picture or a GIF: only the picture, as Discord shows it */
    if (!strcmp(ty, "image") || !strcmp(ty, "gifv")) { kfree(e->title); kfree(e->desc); e->title = e->desc = 0; e->site[0] = 0; }
    /* a bot's fields go under its text */
    const char *fl = field(o, "fields");
    if (fl && *(fl = ws(fl)) == '[' && ws(fl + 1)[0] == '{') {
        char *t = (char *)kmalloc(2048);
        if (t) {
            int n = 0; t[0] = 0;
            if (e->desc) { cpy(t, e->desc, 1400); n = (int)strlen(t); }
            for (fl = ws(fl + 1); *fl == '{'; ) {
                char *k = dup_str(field(fl, "name")), *v = dup_str(field(fl, "value"));
                if (n < 1900) n += klog_snprintf(t + n, 2048 - n, "%s**%s**\n%s", n ? "\n" : "", k ? k : "", v ? v : "");
                kfree(k); kfree(v);
                fl = ws(skip_val(fl)); if (*fl == ',') fl = ws(fl + 1);
            }
            kfree(e->desc); e->desc = t;
        }
    }
    if (!e->title && !e->desc && !e->pic.pic && !e->site[0]) { kfree(e->url); att_free(&e->pic); memset(e, 0, sizeof *e); return; }
    m->nem++;
}
static dreact_t *react_of(dmsg_t *m, const char *id, const char *name, int make)
{
    for (int i = 0; i < m->nre; i++) if (id[0] ? !strcmp(m->re[i].id, id) : !m->re[i].id[0] && !strcmp(m->re[i].name, name)) return &m->re[i];
    if (!make || m->nre >= 20) return 0;           /* Discord's limit is 20 kinds */
    if (!m->re) { if (!(m->re = (dreact_t *)kmalloc(sizeof(dreact_t) * 20))) return 0; }
    dreact_t *r = &m->re[m->nre++]; memset(r, 0, sizeof *r);
    cpy(r->id, id, sizeof r->id); cpy(r->name, name, sizeof r->name);
    return r;
}
static void on_react(const char *o)
{
    const char *e = field(o, "emoji"); if (!e) return;
    char id[24], nm[44]; fstr(e, "id", id, sizeof id); fraw(e, "name", nm, sizeof nm);
    dreact_t *r = react_of(g_pmsg, id, nm, 1);
    if (r) { r->n = fint(o, "count"); r->me = fbool(o, "me"); }
}
static void on_mention(const char *o) { char n[40]; user_name(o, n, sizeof n); if (fid(o, "id") == dc_id(g_me)) g_pmsg->pinged = 1; }
static char *g_poll; static int g_polln; static const char *g_pollr;
static void on_answer(const char *o)
{
    char t[120] = "", id[12]; int n = 0; const char *p = field(o, "poll_media");
    if (p) fraw(p, "text", t, sizeof t);
    klog_snprintf(id, sizeof id, "%d", fint(o, "answer_id"));
    const char *c = g_pollr && *g_pollr == '{' ? field(g_pollr, "answer_counts") : 0;
    if (c && *(c = ws(c)) == '[') for (c = ws(c + 1); *c == '{'; ) { if (fint(c, "id") == fint(o, "answer_id")) n = fint(c, "count"); c = ws(skip_val(c)); if (*c == ',') c = ws(c + 1); }
    if (g_polln < 1000) g_polln += klog_snprintf(g_poll + g_polln, 1200 - g_polln, "\n- %s  **%d**", t, n);
}
/* what a message without words says */
static const char *sys_text(int t)
{
    switch (t) {
    case 1: return "added someone to the group";
    case 2: return "left the group, or took someone out";
    case 3: return "started a call. HavenDOS can't join calls yet";
    case 4: return "changed the name of the group";
    case 5: return "changed the picture of the group";
    case 6: return "pinned a message to this channel";
    case 7: return "joined the server";
    case 8: case 9: case 10: case 11: return "boosted the server";
    case 12: return "added this channel to another server";
    case 18: return "started a thread";
    case 27: return "started a stage";
    case 28: return "ended the stage";
    case 46: return "ended a poll";
    default: return 0;
    }
}
static void msg_read(const char *o, dmsg_t *m)
{
    memset(m, 0, sizeof *m); g_pmsg = m;
    fstr(o, "id", m->id, sizeof m->id);
    fstr(o, "channel_id", m->ch, sizeof m->ch);
    m->raw = dup_str(field(o, "content"));
    m->type = fint(o, "type");
    const char *a = field(o, "author"), *v;
    if (a && *a == '{') {
        user_name(a, m->author, sizeof m->author);
        fstr(a, "id", m->aid, sizeof m->aid);
        fstr(a, "avatar", m->av, sizeof m->av);
        m->bot = fbool(a, "bot");
    }
    m->mine = g_me[0] && !strcmp(m->aid, g_me);
    v = field(o, "edited_timestamp"); m->edited = v && *v == '"';
    m->pinned = fbool(o, "pinned");
    m->pinged = fbool(o, "mention_everyone");
    if ((v = field(o, "mentions")) != 0) each(v, on_mention);
    if (m->mine) m->pinged = 0;
    /* a forwarded one: the words are in its snapshot */
    const char *sn = field(o, "message_snapshots"), *from = o;
    if (sn && *(sn = ws(sn)) == '[' && *(sn = ws(sn + 1)) == '{' && (sn = field(sn, "message")) != 0 && *sn == '{') {
        m->forwarded = 1; from = sn;
        if (!m->raw) m->raw = dup_str(field(sn, "content"));
    }
    if ((v = field(from, "attachments")) != 0) each(v, on_att);
    if ((v = field(from, "sticker_items")) != 0) each(v, on_sticker);
    if ((v = field(from, "embeds")) != 0) each(v, on_embed);
    if ((v = field(o, "reactions")) != 0) each(v, on_react);
    if ((v = field(o, "poll")) != 0 && *v == '{' && (g_poll = (char *)kmalloc(1200)) != 0) {
        char q[300] = ""; const char *qu = field(v, "question"); if (qu) fraw(qu, "text", q, sizeof q);
        g_polln = klog_snprintf(g_poll, 1200, "**Poll: %s**", q);
        g_pollr = field(v, "results");
        const char *an = field(v, "answers"); if (an) each(an, on_answer);
        if (g_pollr && *g_pollr == '{' && fbool(g_pollr, "is_finalized")) g_polln += klog_snprintf(g_poll + g_polln, 1200 - g_polln, "\n-# This poll has ended.");
        else g_polln += klog_snprintf(g_poll + g_polln, 1200 - g_polln, "\n-# Vote in the Discord app: HavenDOS only shows polls.");
        m->poll = g_poll;
    }
    if (m->type == 19) {
        m->reply = 1;
        const char *r = field(o, "referenced_message");
        if (r && *r == '{') {
            const char *ra = field(r, "author"); char *c = dup_str(field(r, "content"));
            fstr(r, "id", m->rid, sizeof m->rid);
            if (ra) user_name(ra, m->rauth, sizeof m->rauth);
            if (c) { dc_line(c, m->rtext, sizeof m->rtext); kfree(c); }
            if (!m->rtext[0]) cpy(m->rtext, "a picture or a file", sizeof m->rtext);
        } else {
            const char *rf = field(o, "message_reference");
            if (rf && *rf == '{') fstr(rf, "message_id", m->rid, sizeof m->rid);
            cpy(m->rtext, "a message that was deleted", sizeof m->rtext);
        }
    }
    if ((v = field(o, "thread")) != 0 && *v == '{') {
        fstr(v, "id", m->tid, sizeof m->tid); fstr(v, "name", m->tname, sizeof m->tname); m->tcount = fint(v, "message_count");
    }
    char ts[40]; fstr(o, "timestamp", ts, sizeof ts);
    m->t = dc_iso_unix(ts);
    if (!m->t) m->t = dc_id_unix(dc_id(m->id));
    const char *sy = sys_text(m->type);
    if (sy && !m->raw) m->raw = dup(sy);
    else if (!m->raw && !m->nat && !m->nem && !m->poll)
        m->raw = dup(g_user ? "*A message HavenDOS can't show.*" : "*No text: turn on Message Content Intent for the bot.*");
}
/* a list of messages into l, at n */
static dmsg_t *g_into; static int *g_inton, g_intomax;
static void on_msg(const char *o)
{
    if (*o == '[') { each(o, on_msg); return; }            /* a search's answer: lists in a list */
    if (*o != '{' || *g_inton >= g_intomax) return;
    const char *in = field(o, "message");                  /* a pin: {pinned_at, message} */
    msg_read(in && *in == '{' ? in : o, &g_into[(*g_inton)++]);
}

static int load_guilds(void)
{
    cpy(g_status, "Signing in...", sizeof g_status);
    /* which kind of token: the one that worked last time first */
    int st = api("GET", "/users/@me", 0);
    if (st == 401) { g_user = !g_user; st = api("GET", "/users/@me", 0); }
    if (st != 200) { say_err(st, "Signing in"); return -1; }
    fstr(g_buf, "id", g_me, sizeof g_me);
    fstr(g_buf, "username", g_me_user, sizeof g_me_user);
    fstr(g_buf, "global_name", g_me_name, sizeof g_me_name);
    if (!g_me_name[0]) cpy(g_me_name, g_me_user, sizeof g_me_name);
    fstr(g_buf, "avatar", g_me_av, sizeof g_me_av);
    g_nitro = fint(g_buf, "premium_type");
    name_put(dc_id(g_me), g_me_name);
    st = api("GET", "/users/@me/guilds", 0);
    if (st != 200) { say_err(st, "Servers"); return -1; }
    g_ng = 0; g_nhits = 0; each(g_buf, on_guild);
    if (!g_ng && !g_user) { cpy(g_status, "The bot is in no server yet: invite it to one (see the help)", sizeof g_status); return -1; }
    int ok = g_user && at_home();
    if (guild_of(g_gsel)) ok = 1;
    if (!ok) cpy(g_gsel, g_user ? HOME : g_g[0].id, sizeof g_gsel);
    g_status[0] = 0;
    return 0;
}

/* Home: the direct messages, newest first, and the friends */
static void on_dm(const char *o)
{
    if (g_nc >= MAXC) return;
    dchan_t *c = &g_c[g_nc]; memset(c, 0, sizeof *c);
    c->type = fint(o, "type"); c->perm = ~0ull;
    if (c->type != CH_DM && c->type != CH_GROUP) return;
    fstr(o, "id", c->id, sizeof c->id);
    fstr(o, "name", c->name, sizeof c->name);
    int named = c->name[0] != 0, n = 0;
    const char *r = field(o, "recipients");
    if (r && *(r = ws(r)) == '[')
        for (r = ws(r + 1); *r == '{'; ) {
            char nm[40]; user_name(r, nm, sizeof nm);
            if (c->type == CH_DM) { fstr(r, "id", c->uid, sizeof c->uid); fstr(r, "avatar", c->av, sizeof c->av); }
            if (!named) {
                if (n && n < (int)sizeof c->name - 3) { c->name[n++] = ','; c->name[n++] = ' '; }
                for (const char *q = nm; *q && n < (int)sizeof c->name - 1; q++) c->name[n++] = *q;
                c->name[n] = 0;
            }
            r = ws(skip_val(r));
            if (*r == ',') r = ws(r + 1);
        }
    c->last = fid(o, "last_message_id");
    if (!c->last) c->last = dc_id(c->id);
    g_nc++;
}
static void sort_dms(void)
{
    for (int i = 1; i < g_nc; i++)
        for (int j = i; j > 0 && g_c[j].last > g_c[j - 1].last; j--) { dchan_t t = g_c[j]; g_c[j] = g_c[j - 1]; g_c[j - 1] = t; }
}
static void on_friend(const char *o)
{
    int t = fint(o, "type");                       /* 1 a friend, 3 wants to be one */
    dfriend_t *f = t == 1 && g_nf < 200 ? &g_f[g_nf] : t == 3 && g_nrq < 20 ? &g_rq_in[g_nrq] : 0;
    const char *u = field(o, "user");
    if (!u || !f) return;
    fstr(u, "id", f->id, sizeof f->id);
    fstr(u, "avatar", f->av, sizeof f->av);
    user_name(u, f->name, sizeof f->name);
    if (t == 1) g_nf++; else g_nrq++;
}
static int load_home(void)
{
    int st = api("GET", "/users/@me/channels", 0);
    chans_clear(); g_cg = 0;
    if (st != 200) { say_err(st, "Direct messages"); return -1; }
    each(g_buf, on_dm);
    sort_dms();
    if (api("GET", "/users/@me/relationships", 0) == 200) { g_nf = g_nrq = 0; g_nhits = 0; each(g_buf, on_friend); }
    return 0;
}

static dchan_t *chan_of(const char *id) { for (int i = 0; i < g_nc; i++) if (!strcmp(g_c[i].id, id)) return &g_c[i]; return 0; }
/* what the header says about the open channel */
static void chan_facts(void)
{
    dchan_t *c = chan_of(g_csel);
    if (!c) return;
    cpy(g_cname, c->name, sizeof g_cname); g_cpar[0] = 0; g_ctype = c->type; g_cperm = c->perm;
}
static int is_forum(int t) { return t == CH_FORUM || t == CH_MEDIA; }
static int load_channels(void)
{
    if (at_home()) load_home();
    else {
        dguild_t *g = guild_of(g_gsel);
        my_roles(g);
        char path[64]; strcpy(path, "/guilds/"); strcat(path, g_gsel); strcat(path, "/channels");
        int st = api("GET", path, 0);
        chans_clear(); g_cg = guild_of(g_gsel);
        if (st != 200) { say_err(st, "Channels"); return -1; }
        each(g_buf, on_chan);
        sort_chans();
        cpy(g_gi_want, g_gsel, sizeof g_gi_want);          /* its emoji and roles, when there is time */
    }
    if (!chan_of(g_csel)) {
        int first = -1;
        for (int i = 0; i < g_nc && first < 0; i++) if (g_c[i].type != CH_CAT && !is_voice(g_c[i].type) && !is_forum(g_c[i].type)) first = i;
        for (int i = 0; i < g_nc && first < 0; i++) if (g_c[i].type != CH_CAT) first = i;
        cpy(g_csel, first >= 0 ? g_c[first].id : "", sizeof g_csel);
        g_cname[0] = 0; g_ctype = 0; g_cperm = 0;
    }
    chan_facts();
    return 0;
}

static int  g_scroll;                              /* pixels up from the bottom */
static char g_hot[24]; static uint32_t g_hot_until; /* the message jumped to, lit for a moment */
static int chan_path(char *o, int cap, const char *ch, const char *rest) { return klog_snprintf(o, cap, "/channels/%s%s", ch, rest); }

static void on_thread(const char *o)
{
    if (g_nth >= 50) return;
    dthread_t *t = &g_th[g_nth];
    char par[24]; fstr(o, "parent_id", par, sizeof par);
    if (strcmp(par, g_ctype == 11 || g_ctype == 12 || g_ctype == 10 ? g_cpar : g_csel)) return;
    fstr(o, "id", t->id, sizeof t->id); fstr(o, "name", t->name, sizeof t->name);
    t->last = fid(o, "last_message_id"); if (!t->last) t->last = dc_id(t->id);
    t->n = fint(o, "message_count");
    const char *md = field(o, "thread_metadata"); t->locked = md && *md == '{' && fbool(md, "archived");
    g_nth++;
}
/* the open threads of the open channel (a forum's posts) */
static int load_threads(void)
{
    char p[200]; const char *ch = g_cpar[0] ? g_cpar : g_csel;
    if (g_user) klog_snprintf(p, sizeof p, "/channels/%s/threads/search?sort_by=last_message_time&sort_order=desc&limit=25&offset=0", ch);
    else klog_snprintf(p, sizeof p, "/guilds/%s/threads/active", g_gsel);
    int st = api("GET", p, 0);
    g_nth = 0; g_nhits = 0;
    if (st != 200) { say_err(st, "Threads"); return -1; }
    const char *l = field(g_buf, "threads"); if (l) each(l, on_thread);
    for (int i = 1; i < g_nth; i++)
        for (int j = i; j > 0 && g_th[j].last > g_th[j - 1].last; j--) { dthread_t t = g_th[j]; g_th[j] = g_th[j - 1]; g_th[j - 1] = t; }
    return 0;
}

static void turn_round(dmsg_t *l, int a, int b) { for (b--; a < b; a++, b--) { dmsg_t t = l[a]; l[a] = l[b]; l[b] = t; } }
/* the newest messages; or, with `around`, the ones about that one */
static int load_msgs(const char *around)
{
    if (!g_csel[0]) { msgs_clear(g_m, &g_nm); return 0; }
    if (is_forum(g_ctype)) { msgs_clear(g_m, &g_nm); unread_clear(g_csel); int r = load_threads(); if (!r) g_status[0] = 0; return r; }
    char path[120], ar[60] = "";
    if (around) { strcpy(ar, "&around="); strncat(ar, around, 24); }
    klog_snprintf(path, sizeof path, "/channels/%s/messages?limit=%d%s", g_csel, PAGE, ar);
    int st = api("GET", path, 0);
    if (st != 200) { say_err(st, "Messages"); return -1; }
    msgs_clear(g_m, &g_nm);
    g_into = g_m; g_inton = &g_nm; g_intomax = MAXM;
    each(g_buf, on_msg);
    g_more = g_nm >= PAGE || (around && g_nm);
    g_detached = 0;
    if (around && g_nm) { dchan_t *c = chan_of(g_csel); g_detached = !c || dc_id(g_m[0].id) < c->last; }
    turn_round(g_m, 0, g_nm);
    if (!g_detached) unread_clear(g_csel);          /* v0.9.15.3: read now */
    g_status[0] = 0;
    return 0;
}
static int load_messages(void) { return load_msgs(0); }
/* fifty older ones above */
static int load_older(void)
{
    if (!g_nm || !g_more) return 0;
    if (g_nm + PAGE > MAXM) { g_more = 0; return 0; }
    char path[120]; klog_snprintf(path, sizeof path, "/channels/%s/messages?limit=%d&before=%s", g_csel, PAGE, g_m[0].id);
    int st = api("GET", path, 0);
    if (st != 200) { say_err(st, "Older messages"); g_more = 0; return -1; }
    /* read at the end, then turned to the front */
    int n0 = g_nm;
    g_into = g_m; g_inton = &g_nm; g_intomax = MAXM;
    each(g_buf, on_msg);
    int got = g_nm - n0;
    g_more = got >= PAGE;
    turn_round(g_m, 0, g_nm);                       /* [old: oldest first][new: newest first] -> [new: oldest first][old: newest first] */
    turn_round(g_m, got, g_nm);
    g_nhits = 0; g_status[0] = 0;
    return got;
}

static uint64_t g_acked_to; static char g_acked_ch[24]; static uint32_t g_ack_at;
/* a channel or a thread opened */
static int open_chan(const char *id, const char *thread_name, const char *parent)
{
    if (id != g_csel) cpy(g_csel, id, sizeof g_csel);
    g_scroll = 0; g_detached = 0; g_status[0] = 0;
    if (chan_of(g_csel)) chan_facts();
    else {
        cpy(g_cname, thread_name ? thread_name : "thread", sizeof g_cname);
        cpy(g_cpar, parent ? parent : "", sizeof g_cpar); g_ctype = 11;
    }
    return load_msgs(0);
}
/* a friend's direct messages, opened (made if there are none yet) */
static int open_dm(const char *uid)
{
    char body[64];
    klog_snprintf(body, sizeof body, "{\"recipient_id\":\"%s\"}", uid);
    int st = api("POST", "/users/@me/channels", body);
    if (!ok2(st)) { say_err(st, "Opening the chat"); return -1; }
    cpy(g_gsel, HOME, sizeof g_gsel);
    fstr(g_buf, "id", g_csel, sizeof g_csel);
    char c[24]; cpy(c, g_csel, sizeof c);
    load_home();
    cpy(g_csel, c, sizeof g_csel); chan_facts();
    return 0;
}

/* ── what a person does with messages ──────────────────────────────── */
/* find(): what a typed @name, #name or :name: stands for */
typedef struct { char id[24], name[36]; int anim; } dcemo_t;
static dcemo_t *g_ge; static int g_nge;             /* this server's emoji, and its roles */
typedef struct { uint64_t id; char name[40]; } drole_t;
static drole_t *g_ro; static int g_nro;
static int u8_of(const char *s, char *o, int cap) { int n = 0; while (*s && n < cap - 4) n += dc_u8_put((uint8_t)*s++, o + n); o[n] = 0; return n; }
static int letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (uint8_t)c >= 0x80; }
static int find_name(int kind, const char *at, int *len, char *out, int cap)
{
    int best = 0; char u[140];
    #define TRY(nm) (u8_of(nm, u, sizeof u) > best && !strncmp(at + 1, u, strlen(u)) && !letter(at[1 + strlen(u)]))
    if (kind == '@') {
        for (int i = 0; i < g_nnam; i++) if (TRY(g_nam[i].name)) {
            best = (int)strlen(u); char d[24]; int k = 24; uint64_t v = g_nam[i].id;
            d[--k] = 0; do { d[--k] = (char)('0' + (int)(v % 10u)); v /= 10u; } while (v);
            klog_snprintf(out, cap, "<@%s>", d + k);
        }
    } else if (kind == '#') {
        if (at_home()) return 0;
        for (int i = 0; i < g_nc; i++) if (g_c[i].type != CH_CAT && TRY(g_c[i].name)) { best = (int)strlen(u); klog_snprintf(out, cap, "<#%s>", g_c[i].id); }
    } else {
        for (int i = 0; i < g_nge; i++) {
            int n = (int)strlen(g_ge[i].name);
            if (!strncmp(at + 1, g_ge[i].name, (size_t)n) && at[1 + n] == ':') { *len = n + 2; klog_snprintf(out, cap, "<%s:%s:%s>", g_ge[i].anim ? "a" : "", g_ge[i].name, g_ge[i].id); return 1; }
        }
        return 0;
    }
    #undef TRY
    if (best) *len = best + 1;
    return best > 0;
}

static dmsg_t *msg_of(const char *id) { for (int i = 0; i < g_nm; i++) if (!strcmp(g_m[i].id, id)) return &g_m[i]; return 0; }
static char g_replyto[24], g_editing[24], g_attach[240];
static int g_attach_size;
static const char *mime_of(const char *n)
{
    static const char *const t[] = { "png", "image/png", "jpg", "image/jpeg", "jpeg", "image/jpeg", "gif", "image/gif", "txt", "text/plain", "md", "text/plain",
                                     "c", "text/plain", "h", "text/plain", "py", "text/plain", "log", "text/plain", "mp3", "audio/mpeg", "wav", "audio/wav",
                                     "mp4", "video/mp4", "pdf", "application/pdf", "zip", "application/zip", 0 };
    char e[8]; cpy(e, ext_of(n), sizeof e); strlwr(e);
    for (int i = 0; t[i]; i += 2) if (!strcmp(t[i], e)) return t[i + 1];
    return "application/octet-stream";
}
static const char *base_of(const char *p) { const char *b = p; for (; *p; p++) if (*p == '/') b = p + 1; return b; }
static void uploading(void);
/* the whole of a file; 0 when it is too big, gone or there is no memory */
static char *read_file(const char *path, int *n)
{
    for (uint32_t cap = 256 * 1024; cap <= FILE_MAX * 2u; cap *= 2u) {
        uint32_t c = cap > FILE_MAX ? FILE_MAX + 4096u : cap;
        char *b = (char *)kmalloc(c + 1u);
        if (!b) { cpy(g_status, "Not enough memory for that file", sizeof g_status); return 0; }
        int k = vfs_read(path, b, c);
        if (k <= 0) { kfree(b); cpy(g_status, "That file can't be read", sizeof g_status); return 0; }
        if ((uint32_t)k < c && k <= FILE_MAX) { *n = k; return b; }
        kfree(b);
        if (c > FILE_MAX) break;
    }
    cpy(g_status, "That file is over 10 MB, more than Discord takes", sizeof g_status);
    return 0;
}
static int send_msg(const char *typed)
{
    static char text[4200], js[8700], path[96];
    dc_compose(typed, text, sizeof text, find_name);
    if (!text[0] && !g_attach[0]) return -1;
    strcpy(js, "{\"content\":\"");
    dc_json(text, js + strlen(js), 8300);
    strcat(js, "\"");
    if (g_replyto[0]) { strcat(js, ",\"message_reference\":{\"message_id\":\""); strcat(js, g_replyto); strcat(js, "\",\"fail_if_not_exists\":false}"); }
    chan_path(path, sizeof path, g_csel, "/messages");
    int st;
    if (g_attach[0]) {
        /* multipart/form-data: the message as payload_json, then the file */
        int n = 0; char *f = read_file(g_attach, &n);
        if (!f) return -1;
        static const char bd[] = "----HavenDOSDiscordFile7d3b1f";
        char nm[80], nj[170]; const char *b = base_of(g_attach);
        cpy(nm, b, sizeof nm); for (char *q = nm; *q; q++) if (*q == '"' || (uint8_t)*q < 32) *q = '_';
        dc_json(nm, nj, sizeof nj);
        char *m = (char *)kmalloc((uint32_t)n + (uint32_t)strlen(js) + 1200u);
        if (!m) { kfree(f); cpy(g_status, "Not enough memory for that file", sizeof g_status); return -1; }
        int k = klog_snprintf(m, 400, "--%s\r\nContent-Disposition: form-data; name=\"payload_json\"\r\nContent-Type: application/json\r\n\r\n", bd);
        strcpy(m + k, js); k += (int)strlen(js);
        k += klog_snprintf(m + k, 700, ",\"attachments\":[{\"id\":0,\"filename\":\"%s\"}]}\r\n--%s\r\nContent-Disposition: form-data; name=\"files[0]\"; filename=\"%s\"\r\nContent-Type: %s\r\n\r\n", nj, bd, nm, mime_of(nm));
        memcpy(m + k, f, (size_t)n); k += n; kfree(f);
        k += klog_snprintf(m + k, 100, "\r\n--%s--\r\n", bd);
        g_attach_size = n; g_waiting = uploading;
        char ct[90]; klog_snprintf(ct, sizeof ct, "multipart/form-data; boundary=%s", bd);
        st = api2("POST", path, ct, m, k);
        g_waiting = 0;
        kfree(m);
    } else { strcat(js, "}"); st = api("POST", path, js); }
    if (!ok2(st)) { say_err(st, "Sending"); return -1; }
    g_replyto[0] = g_attach[0] = 0;
    /* v0.9.15.3: the answer is the message: shown at once, and the
       gateway's copy of it is recognised by its id and not doubled */
    if (g_detached) load_msgs(0); else msg_append(g_buf);
    return 0;
}
/* a message read again in its place (an edit) */
static void msg_again(dmsg_t *m, const char *o)
{
    dmsg_t old = *m;
    msg_read(o, m);
    if (!m->author[0]) { cpy(m->author, old.author, sizeof m->author); cpy(m->aid, old.aid, sizeof m->aid); cpy(m->av, old.av, sizeof m->av); m->mine = old.mine; m->bot = old.bot; }
    if (!field(o, "timestamp") && old.t) m->t = old.t;
    if (!field(o, "type")) m->type = old.type;
    #define KEEP(f, n, what) if (!field(o, what)) { m->f = old.f; m->n = old.n; old.f = 0; old.n = 0; }
    KEEP(at, nat, "attachments") KEEP(em, nem, "embeds") KEEP(re, nre, "reactions")
    #undef KEEP
    if (!field(o, "referenced_message") && old.reply) { m->reply = 1; memcpy(m->rid, old.rid, sizeof m->rid); memcpy(m->rauth, old.rauth, sizeof m->rauth); memcpy(m->rtext, old.rtext, sizeof m->rtext); }
    if (!m->tid[0] && old.tid[0]) { memcpy(m->tid, old.tid, sizeof m->tid); memcpy(m->tname, old.tname, sizeof m->tname); m->tcount = old.tcount; }
    m->open = old.open;
    msg_free(&old);
}
static int edit_msg(const char *typed)
{
    static char text[4200], js[8700]; char path[120], id[24];
    cpy(id, g_editing, sizeof id);
    dc_compose(typed, text, sizeof text, find_name);
    strcpy(js, "{\"content\":\""); dc_json(text, js + strlen(js), 8300); strcat(js, "\"}");
    klog_snprintf(path, sizeof path, "/channels/%s/messages/%s", g_csel, id);
    int st = api("PATCH", path, js);
    if (!ok2(st)) { say_err(st, "Changing it"); return -1; }
    g_editing[0] = 0;
    dmsg_t *m = msg_of(id);
    if (m) msg_again(m, g_buf);
    return 0;
}
static void msg_drop(const char *id)
{
    dmsg_t *m = msg_of(id);
    if (!m) return;
    msg_free(m);
    int i = (int)(m - g_m);
    memmove(&g_m[i], &g_m[i + 1], sizeof g_m[0] * (size_t)(g_nm - i - 1));
    g_nm--;
    if (!strcmp(g_replyto, id)) g_replyto[0] = 0;
    if (!strcmp(g_editing, id)) g_editing[0] = 0;
}
static void delete_msg(const char *id0)
{
    char path[120], id[24]; cpy(id, id0, sizeof id);
    klog_snprintf(path, sizeof path, "/channels/%s/messages/%s", g_csel, id);
    int st = api("DELETE", path, 0);
    if (ok2(st)) msg_drop(id); else say_err(st, "Deleting");
}
static void pin_msg(const char *id0, int on)
{
    char path[120], id[24]; cpy(id, id0, sizeof id);
    klog_snprintf(path, sizeof path, "/channels/%s/messages/pins/%s", g_csel, id);
    int st = api(on ? "PUT" : "DELETE", path, 0);
    if (st == 404) {                               /* the older address */
        klog_snprintf(path, sizeof path, "/channels/%s/pins/%s", g_csel, id);
        st = api(on ? "PUT" : "DELETE", path, 0);
    }
    dmsg_t *m = msg_of(id);
    if (!ok2(st)) say_err(st, on ? "Pinning" : "Taking the pin off");
    else { if (m) m->pinned = on; say(on ? "Pinned" : "No longer pinned"); }
}
/* my reaction on or off: shown at once, sent behind */
static void toggle_react(dmsg_t *m, const char *id, const char *name)
{
    char path[300], e[160], key[80];
    dreact_t *r = react_of(m, id, name, 1);
    if (!r) { cpy(g_status, "This message has all the reactions it can have", sizeof g_status); return; }
    int on = !r->me;
    if (id[0]) klog_snprintf(key, sizeof key, "%s:%s", name, id); else cpy(key, name, sizeof key);
    dc_url(key, e, sizeof e);
    klog_snprintf(path, sizeof path, "/channels/%s/messages/%s/reactions/%s/@me", m->ch[0] ? m->ch : g_csel, m->id, e);
    r->me = on; r->n += on ? 1 : -1;
    if (r->n <= 0) { int i = (int)(r - m->re); memmove(r, r + 1, sizeof *r * (size_t)(m->nre - i - 1)); m->nre--; g_nhits = 0; }
    m->mw = 0;
    quiet(on ? "PUT" : "DELETE", path, 0, 1);
}
/* read up to here, on the phone too (an account; a bot has no read marks) */
static void ack_now(void)
{
    if (!g_user || !g_nm || g_detached || is_forum(g_ctype)) return;
    uint64_t id = dc_id(g_m[g_nm - 1].id);
    if (!strcmp(g_acked_ch, g_csel) && id <= g_acked_to) return;
    if (get_ticks() - g_ack_at < 200u) return;
    char p[120]; klog_snprintf(p, sizeof p, "/channels/%s/messages/%s/ack", g_csel, g_m[g_nm - 1].id);
    quiet("POST", p, "{\"token\":null}", 0);
    g_acked_to = id; cpy(g_acked_ch, g_csel, sizeof g_acked_ch); g_ack_at = get_ticks();
}
static void typing_now(void)
{
    static uint32_t last; static char ch[24];
    if (!strcmp(ch, g_csel) && last && get_ticks() - last < 800u) return;
    last = get_ticks(); cpy(ch, g_csel, sizeof ch);
    char p[60]; chan_path(p, sizeof p, g_csel, "/typing");
    quiet("POST", p, 0, 0);
}
/* roles and emoji of the open server, once they are here */
static void on_role(const char *o)
{
    if (g_nro >= 250) return;
    g_ro[g_nro].id = fid(o, "id"); fstr(o, "name", g_ro[g_nro].name, sizeof g_ro[0].name); g_nro++;
}
static void on_gemo(const char *o)
{
    if (g_nge >= 300) return;
    dcemo_t *e = &g_ge[g_nge];
    fstr(o, "id", e->id, sizeof e->id); fstr(o, "name", e->name, sizeof e->name); e->anim = fbool(o, "animated");
    const char *av = field(o, "available"); if (av && !strncmp(av, "false", 5)) return;
    if (e->anim && !g_nitro && g_user) return;             /* moving ones are for Nitro */
    if (e->id[0]) g_nge++;
}
static int guild_info(void)
{
    if (!g_gi_done) return 0;
    int mine = !strcmp(g_gi_id, g_gsel);
    if (mine && !g_ge) g_ge = (dcemo_t *)kmalloc(sizeof(dcemo_t) * 300);
    if (mine && !g_ro) g_ro = (drole_t *)kmalloc(sizeof(drole_t) * 250);
    if (mine && g_ge && g_ro) {
        g_nge = g_nro = 0;
        const char *v = field(g_gi, "roles"); if (v) each(v, on_role);
        v = field(g_gi, "emojis"); if (v) each(v, on_gemo);
    }
    g_gi_done = 0;
    return mine;
}
/* a file from a message to the disk: BG_CHATPIC fetches it, the app writes it */
static struct { char path[240]; char *u, *b; int n, cap; volatile int st; } g_sv;      /* st 0 none, 1 going, 2 here, -1 failed */
static int save_job(void *a)
{
    http_resp_t r; memset(&r, 0, sizeof r); (void)a;
    r.body = (uint8_t *)g_sv.b; r.body_max = g_sv.cap; r.follow_redirect = 1;
    int st = http_get(g_sv.u, &r);
    g_sv.n = r.body_len; g_sv.st = st == 200 && r.body_len > 0 ? 2 : -1;
    return 0;
}
static void save_file(const datt_t *a)
{
    const char *u = a->src ? a->src : a->url;
    if (!u) return;
    if (g_sv.st) { say("Another file is still being saved"); return; }
    if (a->size > SAVE_MAX - 4096) { cpy(g_status, "That file is over 24 MB, too big to save here", sizeof g_status); return; }
    char *cu = dup(u);
    int size = (int)a->size;                       /* the message may go while the window is open */
    cpy(g_sv.path, a->name[0] ? a->name : "file", sizeof g_sv.path);
    if (!cu || !file_pick(1, "Save the file", "", g_sv.path, sizeof g_sv.path)) { kfree(cu); return; }
    g_sv.u = cu;
    g_sv.cap = size ? size + 4096 : 8 * 1024 * 1024;
    g_sv.b = (char *)kmalloc((uint32_t)g_sv.cap);
    if (!g_sv.b) { kfree(cu); cpy(g_status, "Not enough memory to save a file", sizeof g_status); return; }
    job_wait(BG_CHATPIC);
    g_sv.st = 1;
    if (!bg_start(BG_CHATPIC, "Discord file", save_job, 0)) g_sv.st = -1;
}
static int save_step(void)
{
    if (g_sv.st == 0 || g_sv.st == 1) return 0;
    char t[80];
    if (g_sv.st == 2 && vfs_write(g_sv.path, g_sv.b, (uint32_t)g_sv.n) >= 0) { klog_snprintf(t, sizeof t, "Saved %s", base_of(g_sv.path)); say(t); }
    else { klog_snprintf(t, sizeof t, "Could not save %s", base_of(g_sv.path)); say(t); }
    kfree(g_sv.b); kfree(g_sv.u); g_sv.b = g_sv.u = 0; g_sv.st = 0;
    return 1;
}
/* ── the gateway (v0.9.15.3) ───────────────────────────────────────────
 * Discord's WebSocket. Opened once the REST sign-in worked:
 *   <- 10 HELLO {heartbeat_interval}
 *   -> 2 IDENTIFY {token, properties, intents (bots only)}   or
 *   -> 6 RESUME {token, session_id, seq} after a drop
 *   -> 1 HEARTBEAT {last seq} every interval; <- 11 ACK. No ACK before the
 *      next beat: the connection is a zombie -- drop it and resume.
 *   <- 0 DISPATCH {t, s, d}: READY, MESSAGE_CREATE/UPDATE/DELETE,
 *      TYPING_START, PRESENCE_UPDATE, ...
 *   <- 1 send a heartbeat now; 7 reconnect and resume; 9 the session is
 *      invalid (d: resumable or not).
 * Close codes 4004 (token refused), 4010-4014 (bad shard/version/intents)
 * end it for good; anything else is tried again, 2 s, 4 s, ... up to 60 s.
 * Nothing here waits for the network. v0.9.20.4: opening the connection is
 * a job (BG_CHAT) too: GW_OPENING until g_gw_rc is there. */
#define GW_BUF_MAX   (2 * 1024 * 1024)      /* READY on a big account is large */
#define GW_BUF_MIN   (192 * 1024)
#define I_GUILDS 1
#define I_PRES   256        /* privileged */
#define I_GVOICE 128
#define I_GMSG   512
#define I_GREACT 1024
#define I_GTYPE  2048
#define I_DMSG   4096
#define I_DREACT 8192
#define I_DTYPE  16384
#define I_CONTENT 32768     /* privileged */

enum { GW_OFF, GW_OPENING, GW_WAIT_HELLO, GW_LIVE, GW_BACKOFF, GW_DEAD };
static int      g_gws = GW_OFF;
static char    *g_gwb; static int g_gwcap;
static char     g_sess[72], g_resume_url[128];
static int      g_seq = -1, g_acked = 1;
static uint32_t g_hb_ms, g_hb_last, g_hb_first, g_retry_at, g_retry_wait = 2;
static int      g_intents = I_GUILDS | I_PRES | I_GMSG | I_GTYPE | I_DMSG | I_DTYPE | I_CONTENT | I_GVOICE | I_GREACT | I_DREACT;
static char     g_gw_note[96];      /* why it is not live, for the header */
static int      g_resumes, g_identifies, g_resume_fails;

/* who is online: a friend's id and a letter (o online, i idle, d dnd) */
typedef struct { char id[24]; char st; } dpres_t;
static dpres_t  g_pres[256]; static int g_npres;
static char pres_of(const char *id)
{
    for (int i = 0; i < g_npres; i++) if (!strcmp(g_pres[i].id, id)) return g_pres[i].st;
    return 0;
}
static void pres_set(const char *id, const char *st)
{
    if (!id[0]) return;
    char c = !strcmp(st, "online") ? 'o' : !strcmp(st, "idle") ? 'i' : !strcmp(st, "dnd") ? 'd' : 0;
    for (int i = 0; i < g_npres; i++)
        if (!strcmp(g_pres[i].id, id)) { g_pres[i].st = c; return; }
    if (!c) return;
    if (g_npres >= 256) memmove(&g_pres[0], &g_pres[1], sizeof g_pres[0] * --g_npres);
    cpy(g_pres[g_npres].id, id, sizeof g_pres[0].id); g_pres[g_npres].st = c; g_npres++;
}

/* unread: channel ids with something new, and how many of those mention
   us (or are a DM); the guild a channel is in, for the dot on the rail */
typedef struct { char ch[24], guild[24]; int ment; uint64_t last; } dunread_t;
static dunread_t g_unr[256]; static int g_nunr;
static dunread_t *unread_of(const char *ch)
{
    for (int i = 0; i < g_nunr; i++) if (!strcmp(g_unr[i].ch, ch)) return &g_unr[i];
    return 0;
}
static void unread_mark(const char *ch, const char *guild, int ment, uint64_t last)
{
    dunread_t *u = unread_of(ch);
    if (!u) {
        if (g_nunr >= 256) memmove(&g_unr[0], &g_unr[1], sizeof g_unr[0] * --g_nunr);
        u = &g_unr[g_nunr++];
        cpy(u->ch, ch, sizeof u->ch); cpy(u->guild, guild[0] ? guild : HOME, sizeof u->guild); u->ment = 0;
    }
    u->ment += ment;
    if (last > u->last) u->last = last;
}
static void unread_clear(const char *ch)
{
    for (int i = 0; i < g_nunr; i++)
        if (!strcmp(g_unr[i].ch, ch)) { memmove(&g_unr[i], &g_unr[i + 1], sizeof g_unr[0] * (size_t)(g_nunr - i - 1)); g_nunr--; return; }
}
/* 0 none, 1 unread, 2+ mentions + 1 */
static int guild_unread(const char *gid)
{
    int r = 0;
    for (int i = 0; i < g_nunr; i++)
        if (!strcmp(g_unr[i].guild, gid)) { if (!r) r = 1; r += g_unr[i].ment; }
    return r;
}

/* read on this computer: tell Discord, for the phone (up to 100 at once) */
static void mark_read(const char *guild, const char *ch)
{
    static char js[8000]; int n = 0, k = 0;
    n = klog_snprintf(js, sizeof js, "{\"read_states\":[");
    for (int i = g_nunr - 1; i >= 0; i--) {
        if (strcmp(ch ? g_unr[i].ch : g_unr[i].guild, ch ? ch : guild)) continue;
        if (g_unr[i].last && k < 60) {
            char d[24]; int j = 24; uint64_t v = g_unr[i].last;
            d[--j] = 0; do { d[--j] = (char)('0' + (int)(v % 10u)); v /= 10u; } while (v);
            n += klog_snprintf(js + n, (int)sizeof js - n, "%s{\"channel_id\":\"%s\",\"message_id\":\"%s\",\"read_state_type\":0}", k++ ? "," : "", g_unr[i].ch, d + j);
        }
        memmove(&g_unr[i], &g_unr[i + 1], sizeof g_unr[0] * (size_t)(g_nunr - i - 1)); g_nunr--;
    }
    strcat(js, "]}");
    if (k && g_user) { int st = api("POST", "/read-states/ack-bulk", js); if (!ok2(st)) say_err(st, "Read marks"); }
}

/* what he has made quiet: servers and channels, by id */
static uint64_t g_mute[400]; static int g_nmute;
static int muted(const char *id)
{
    uint64_t v = dc_id(id);
    if (!v) return 0;
    for (int i = 0; i < g_nmute; i++) if (g_mute[i] == v) return 1;
    return 0;
}
/* who is in which voice channel */
typedef struct { uint64_t uid, ch; char name[40]; } dvoice_t;
static dvoice_t g_vs[200]; static int g_nvs;
static void voice_set(uint64_t uid, uint64_t ch, const char *name)
{
    int i = 0; while (i < g_nvs && g_vs[i].uid != uid) i++;
    if (!ch) { if (i < g_nvs) { memmove(&g_vs[i], &g_vs[i + 1], sizeof g_vs[0] * (size_t)(g_nvs - i - 1)); g_nvs--; } return; }
    if (i == g_nvs) { if (g_nvs >= 200) return; g_nvs++; g_vs[i].name[0] = 0; }
    g_vs[i].uid = uid; g_vs[i].ch = ch;
    if (name && name[0]) cpy(g_vs[i].name, name, sizeof g_vs[0].name);
}

/* typing: who, where, until when (ticks) */
static char     g_typ_name[40], g_typ_ch[24], g_typ_uid[24];
static uint32_t g_typ_until;

static int  gw_send(const char *s) { return ws_send_text(s); }
static void gw_heartbeat(void)
{
    char b[48];
    if (g_seq < 0) strcpy(b, "{\"op\":1,\"d\":null}");
    else {
        strcpy(b, "{\"op\":1,\"d\":");
        char d[12]; int k = 0, v = g_seq; do { d[k++] = (char)('0' + v % 10); v /= 10; } while (v);
        int n = (int)strlen(b); while (k) b[n++] = d[--k]; b[n] = 0;
        strcat(b, "}");
    }
    g_acked = 0;
    g_hb_last = boot_ms();
    gw_send(b);
}
/* the token as a JSON string (it never holds quotes, but be sure) */
static void put_tok(char *o)
{
    int n = (int)strlen(o);
    for (const char *p = g_tok; *p && n < 400; p++) if (*p != '"' && *p != '\\') o[n++] = *p;
    o[n] = 0;
}
/* online / idle / ..., and the line of his own under it */
static void put_presence(char *o, int cap)
{
    char t[160] = ""; dc_json(g_custom, t, sizeof t);
    klog_snprintf(o, cap, "{\"status\":\"%s\",\"since\":0,\"activities\":[%s%s%s],\"afk\":false}", g_my_status,
                  t[0] ? "{\"name\":\"Custom Status\",\"type\":4,\"state\":\"" : "", t, t[0] ? "\"}" : "");
}
static void gw_identify(void)
{
    static char b[1024];
    strcpy(b, "{\"op\":2,\"d\":{\"token\":\"");
    if (!g_user) strcat(b, "Bot ");
    put_tok(b);
    strcat(b, "\",\"properties\":{\"os\":\"HavenDOS\",\"browser\":\"HavenDOS\",\"device\":\"HavenDOS\"},"
              "\"compress\":false,\"large_threshold\":50");
    if (!g_user) {
        char d[12]; int k = 0, v = g_intents; do { d[k++] = (char)('0' + v % 10); v /= 10; } while (v);
        strcat(b, ",\"intents\":");
        int n = (int)strlen(b); while (k) b[n++] = d[--k]; b[n] = 0;
    } else
    { strcat(b, ",\"presence\":"); put_presence(b + strlen(b), 300); }
    strcat(b, "}}");
    g_identifies++;
    gw_send(b);
}
static void gw_resume(void)
{
    static char b[400];
    strcpy(b, "{\"op\":6,\"d\":{\"token\":\"");
    if (!g_user) strcat(b, "Bot ");
    put_tok(b);
    strcat(b, "\",\"session_id\":\""); strcat(b, g_sess); strcat(b, "\",\"seq\":");
    char d[12]; int k = 0, v = g_seq < 0 ? 0 : g_seq; do { d[k++] = (char)('0' + v % 10); v /= 10; } while (v);
    int n = (int)strlen(b); while (k) b[n++] = d[--k]; b[n] = 0;
    strcat(b, "}}");
    g_resumes++;
    gw_send(b);
}

/* open the connection; HELLO is answered in gw_tick() */
static char g_gw_u[200]; static int g_gw_res; static volatile int g_gw_rc;     /* the job's: 1 not yet */
static int gw_job(void *a) { (void)a; g_gw_rc = ws_open(g_gw_u, 0, 0); return 0; }
static void gw_connect(void)
{
    if (!g_gwb) {
        for (g_gwcap = GW_BUF_MAX; g_gwcap >= GW_BUF_MIN && !(g_gwb = (char *)kmalloc((uint32_t)g_gwcap)); g_gwcap /= 2) { }
        if (!g_gwb) { g_gws = GW_DEAD; cpy(g_gw_note, "Not live: no memory", sizeof g_gw_note); klog(KLOG_WARN, "discord: gateway off, no memory for its buffer"); return; }
    }
    if (bg_busy(BG_CHAT)) { g_gws = GW_BACKOFF; g_retry_at = boot_ms() + 200u; return; }
    g_gw_res = g_sess[0] && g_resume_url[0];
    cpy(g_gw_u, g_gw_res ? g_resume_url : g_gw, sizeof g_gw_u);
    /* resume_gateway_url comes without the query */
    if (g_gw_res && !strchr(g_gw_u, '?')) { const char *q = strchr(g_gw, '?'); if (q) strncat(g_gw_u, q, sizeof g_gw_u - strlen(g_gw_u) - 1); }
    g_gw_rc = 1; g_gws = GW_OPENING;
    if (!bg_start(BG_CHAT, "Discord", gw_job, 0)) { g_gws = GW_BACKOFF; g_retry_at = boot_ms() + 200u; }
}
static void gw_opened(int r)
{
    klog(r < 0 ? KLOG_WARN : KLOG_INFO, "discord: gateway %s %s: %s", g_gw_res ? "resume at" : "open", g_gw_u, r < 0 ? ws_strerror(r) : "connected");
    if (r < 0) {
        /* a resume address that will not answer twice: start over at the
           main one, with a fresh IDENTIFY */
        if (g_gw_res && ++g_resume_fails >= 2) { g_sess[0] = 0; g_resume_url[0] = 0; g_seq = -1; g_resume_fails = 0; }
        cpy(g_gw_note, "Not live: retrying", sizeof g_gw_note);
        g_gws = GW_BACKOFF; g_retry_at = boot_ms() + g_retry_wait * 1000u;
        if (g_retry_wait < 60) g_retry_wait *= 2;
        return;
    }
    g_resume_fails = 0;
    g_gws = GW_WAIT_HELLO; g_hb_ms = 0; g_acked = 1;
    g_hb_first = boot_ms();
}
static void gw_start(void)
{
    g_sess[0] = 0; g_resume_url[0] = 0; g_seq = -1; g_retry_wait = 2; g_gw_note[0] = 0;
    gw_connect();
}
static void gw_stop(void)
{
    if (g_gws == GW_OPENING) job_wait(BG_CHAT);
    if (g_gws != GW_OFF && g_gws != GW_DEAD) ws_shutdown(1000);    /* the session ends with the app */
    g_gws = GW_OFF;
}
static int gw_live(void) { return g_gws == GW_LIVE; }

/* the connection dropped (or we dropped it): when and how to come back */
static void gw_lost(int code)
{
    ws_shutdown(4000);           /* not 1000: the session stays resumable */
    klog(code >= 4000 ? KLOG_WARN : KLOG_INFO, "discord: gateway closed, code %d, seq %d", code, g_seq);
    if (code == 4004) {
        g_gws = GW_DEAD; cpy(g_gw_note, "Not live: token refused", sizeof g_gw_note); return;
    }
    if (code == 4014 && !g_user && (g_intents & (I_PRES | I_CONTENT))) {
        /* privileged intents not turned on for the bot: without them */
        g_intents &= ~(I_PRES | I_CONTENT);
        g_sess[0] = 0; g_seq = -1;
        g_gws = GW_BACKOFF; g_retry_at = boot_ms(); return;
    }
    if (code >= 4010 && code <= 4014) {
        g_gws = GW_DEAD; cpy(g_gw_note, "Not live: refused", sizeof g_gw_note); return;
    }
    if (code == 4007 || code == 4009) { g_sess[0] = 0; g_seq = -1; }   /* bad seq, session timed out */
    g_gws = GW_BACKOFF; g_retry_at = boot_ms() + g_retry_wait * 1000u;
    if (g_retry_wait < 60) g_retry_wait *= 2;
    cpy(g_gw_note, "Reconnecting...", sizeof g_gw_note);
}

/* a message object onto the end of the open channel; 1 when added */
static int msg_append(const char *o)
{
    char id[24]; fstr(o, "id", id, sizeof id);
    if (!id[0] || msg_of(id)) return 0;
    if (g_nm >= MAXM) { msg_free(&g_m[0]); memmove(&g_m[0], &g_m[1], sizeof g_m[0] * (MAXM - 1)); g_nm = MAXM - 1; g_more = 0; }
    msg_read(o, &g_m[g_nm++]);
    return 1;
}
static int has_id(const char *l, uint64_t id)       /* [{"id":..},..] or ["..",..] */
{
    if (!l || *(l = ws(l)) != '[') return 0;
    for (l = ws(l + 1); *l && *l != ']'; ) {
        if (*l == '{' ? fid(l, "id") == id : *l == '"' && dc_id(l + 1) == id) return 1;
        l = ws(skip_val(l));
        if (*l == ',') l = ws(l + 1);
    }
    return 0;
}
/* me by name or by a role of mine; everyone, unless that server is muted */
static int mentions_me(const char *d, const char *gid)
{
    if (!g_me[0]) return 0;
    if (fbool(d, "mention_everyone") && !muted(gid)) return 1;
    if (has_id(field(d, "mentions"), dc_id(g_me))) return 1;
    dguild_t *g = guild_of(gid);
    if (g && !muted(gid)) for (int i = 0; i < g->nrole; i++) if (has_id(field(d, "mention_roles"), g->role[i])) return 1;
    return 0;
}
static void name_for(const char *uid, char *o, int cap) { const char *n = name_get(dc_id(uid)); cpy(o, n ? n : "Someone", cap); }

static void on_presence_item(const char *o)
{
    char id[24] = "", st[16];
    const char *u = field(o, "user");
    if (u) fstr(u, "id", id, sizeof id);
    if (!id[0]) fstr(o, "user_id", id, sizeof id);
    fstr(o, "status", st, sizeof st);
    pres_set(id, st);
}

/* READY, for an account: what was read where, what is muted, who is in
   voice, and so what is unread now */
typedef struct { uint64_t ch, last; int ment; } dread_t;
#define READS 3000
static dread_t *g_rs; static int g_nrs;
static void on_read(const char *o)
{
    if (g_nrs >= READS || fint(o, "read_state_type")) return;
    g_rs[g_nrs].ch = fid(o, "id"); g_rs[g_nrs].last = fid(o, "last_message_id"); g_rs[g_nrs].ment = fint(o, "mention_count"); g_nrs++;
}
static void on_mute_ch(const char *o) { if (fbool(o, "muted") && g_nmute < 400) g_mute[g_nmute++] = fid(o, "channel_id"); }
static void on_mute(const char *o)
{
    uint64_t id = fid(o, "guild_id");
    if (id && fbool(o, "muted") && g_nmute < 400) g_mute[g_nmute++] = id;
    const char *c = field(o, "channel_overrides"); if (c) each(c, on_mute_ch);
}
static char g_rgid[24];
static void ready_chan(const char *o)
{
    uint64_t last = fid(o, "last_message_id"); char id[24]; fstr(o, "id", id, sizeof id);
    if (!last || !strcmp(id, g_csel) || is_voice(fint(o, "type"))) return;
    for (int i = 0; i < g_nrs; i++)
        if (g_rs[i].ch == dc_id(id)) {
            if (last > g_rs[i].last && (g_rs[i].ment || !(muted(id) || muted(g_rgid)))) {
                unread_clear(id);
                unread_mark(id, g_rgid, g_rgid[0] ? g_rs[i].ment : g_rs[i].ment ? g_rs[i].ment : !muted(id), last);
            }
            return;
        }
}
static void on_voice(const char *o)
{
    char nm[40] = ""; const char *mb = field(o, "member"), *u = mb && *mb == '{' ? field(mb, "user") : 0;
    if (u && *u == '{') user_name(u, nm, sizeof nm);
    voice_set(fid(o, "user_id"), fid(o, "channel_id"), nm);
}
static void ready_guild(const char *o)
{
    const char *v;
    fstr(o, "id", g_rgid, sizeof g_rgid);
    if ((v = field(o, "voice_states")) != 0) each(v, on_voice);
    if (g_nrs && (v = field(o, "channels")) != 0) each(v, ready_chan);
    if (g_nrs && (v = field(o, "threads")) != 0) each(v, ready_chan);
}
static void on_ready_user(const char *o) { char n[40]; user_name(o, n, sizeof n); }
static const char *entries(const char *v) { return v && *v == '{' ? field(v, "entries") : v; }     /* newer: {"entries":[..]} */
static void ready_all(const char *d)
{
    const char *v;
    if (!g_rs) g_rs = (dread_t *)kmalloc(sizeof(dread_t) * READS);
    g_nrs = 0; g_nvs = 0;
    if ((v = field(d, "users")) != 0) each(v, on_ready_user);
    if ((v = entries(field(d, "user_guild_settings"))) != 0) { g_nmute = 0; each(v, on_mute); }
    if (g_rs && (v = entries(field(d, "read_state"))) != 0) each(v, on_read);
    if ((v = field(d, "guilds")) != 0) each(v, ready_guild);
    g_rgid[0] = 0;
    if (g_nrs && (v = field(d, "private_channels")) != 0) each(v, ready_chan);
}

/* a message for him, when he is not looking at it */
static void announce(const char *d, const char *who, const char *how)
{
    static char note[160]; char *c = dup_str(field(d, "content")), text[90] = "";
    if (c) { dc_line(c, text, sizeof text); kfree(c); }
    klog_snprintf(note, sizeof note, "%s%s%s", who, how, text[0] ? text : "[a picture or a file]");
    /* the bar and the bell have a font of plain letters */
    char *o = note; for (const char *p = note; *p; p++) o = note + dc_cp(note, (int)(o - note), sizeof note, (uint8_t)*p, 1);
    *o = 0;
    if (strcmp(g_my_status, "dnd")) say(note);
    if (!in_front() && strcmp(g_my_status, "dnd")) notif_push(note);
}

/* one dispatch; 1 when the screen should change */
static int gw_dispatch(const char *t, const char *d)
{
    if (!strcmp(t, "READY")) {
        klog(KLOG_INFO, "discord: READY%s", ws_truncated() ? " (longer than the buffer: the rest dropped)" : "");
        fstr(d, "session_id", g_sess, sizeof g_sess);
        fstr(d, "resume_gateway_url", g_resume_url, sizeof g_resume_url);
        const char *u = field(d, "user");
        if (u && !g_me[0]) fstr(u, "id", g_me, sizeof g_me);
        if (u && g_user) g_nitro = fint(u, "premium_type");
        const char *p = field(d, "presences");
        if (p) each(p, on_presence_item);
        if (g_user) ready_all(d);
        g_retry_wait = 2; g_gw_note[0] = 0;
        return 1;
    }
    if (!strcmp(t, "RESUMED")) { g_retry_wait = 2; g_gw_note[0] = 0; return 1; }
    if (!strcmp(t, "READY_SUPPLEMENTAL")) {
        const char *mp = field(d, "merged_presences");
        const char *f = mp ? field(mp, "friends") : 0;
        if (f) each(f, on_presence_item);
        return 1;
    }
    if (!strcmp(t, "PRESENCE_UPDATE")) { on_presence_item(d); return 1; }
    if (!strcmp(t, "GUILD_CREATE") && g_ng < MAXG) {
        char id[24]; fstr(d, "id", id, sizeof id);
        const char *vs = field(d, "voice_states"); if (vs) each(vs, on_voice);
        if (guild_of(id)) return vs != 0;
        const char *pr = field(d, "properties");      /* newer clients' shape */
        on_guild(pr && !field(d, "name") ? pr : d);
        if (g_ng && !g_g[g_ng - 1].id[0]) cpy(g_g[g_ng - 1].id, id, sizeof g_g[0].id);
        return 1;
    }
    char ch[24], gid[24];
    fstr(d, "channel_id", ch, sizeof ch);
    fstr(d, "guild_id", gid, sizeof gid);
    char id[24]; fstr(d, "id", id, sizeof id);
    if (!strcmp(t, "MESSAGE_CREATE")) {
        const char *a = field(d, "author"); char aid[24] = "", who[40] = "Someone";
        if (a) { fstr(a, "id", aid, sizeof aid); user_name(a, who, sizeof who); }
        if (!strcmp(aid, g_typ_uid) && !strcmp(ch, g_typ_ch)) g_typ_until = 0;
        int dm = !gid[0], mine = g_me[0] && !strcmp(aid, g_me);
        dchan_t *c = chan_of(ch);
        if (c) { c->last = dc_id(id); if (dm && at_home()) { sort_dms(); g_nhits = 0; } }
        int here = !strcmp(ch, g_csel) && !g_detached, r = 0;
        if (here) r = msg_append(d);
        if (mine || (here && in_front())) return r || c != 0;
        int ment = (dm && !muted(ch)) || mentions_me(d, gid);
        if (!here && (ment || !(muted(ch) || muted(gid)))) unread_mark(ch, gid, ment, dc_id(id));
        if (ment) announce(d, who, dm ? ": " : " mentioned you: ");
        return 1;
    }
    if (!strcmp(t, "MESSAGE_UPDATE")) {
        dmsg_t *m = strcmp(ch, g_csel) ? 0 : msg_of(id);
        if (!m) return 0;
        if (field(d, "content")) msg_again(m, d);
        else if (field(d, "embeds")) {               /* a link's preview has arrived */
            for (int i = 0; i < m->nem; i++) { dembed_t *e = &m->em[i]; kfree(e->title); kfree(e->desc); kfree(e->url); att_free(&e->pic); }
            kfree(m->em); m->em = 0; m->nem = 0; m->mw = 0; g_pmsg = m; g_nhits = 0;
            each(field(d, "embeds"), on_embed);
        }
        return 1;
    }
    if (!strcmp(t, "MESSAGE_DELETE")) {
        if (strcmp(ch, g_csel) || !msg_of(id)) return 0;
        msg_drop(id);
        return 1;
    }
    if (!strcmp(t, "MESSAGE_DELETE_BULK")) {
        const char *l = strcmp(ch, g_csel) ? 0 : field(d, "ids"); int r = 0;
        for (int i = g_nm - 1; l && i >= 0; i--) if (has_id(l, dc_id(g_m[i].id))) { msg_drop(g_m[i].id); r = 1; }
        return r;
    }
    if (!strncmp(t, "MESSAGE_REACTION_", 17)) {
        char mid[24], eid[24] = "", nm[44] = ""; fstr(d, "message_id", mid, sizeof mid);
        dmsg_t *m = strcmp(ch, g_csel) ? 0 : msg_of(mid);
        if (!m) return 0;
        m->mw = 0; g_nhits = 0;
        const char *e = field(d, "emoji");
        if (e) { fstr(e, "id", eid, sizeof eid); fraw(e, "name", nm, sizeof nm); }
        if (!strcmp(t + 17, "REMOVE_ALL")) { m->nre = 0; return 1; }
        int add = !strcmp(t + 17, "ADD"), me = fid(d, "user_id") == dc_id(g_me);
        dreact_t *r = react_of(m, eid, nm, add);
        if (!r) return 0;
        if (!strcmp(t + 17, "REMOVE_EMOJI")) r->n = 0;
        else {
            if (me && r->me == add) return 0;        /* our own, shown already */
            r->n += add ? 1 : -1;
            if (me) r->me = add;
        }
        if (r->n <= 0) { int i = (int)(r - m->re); memmove(r, r + 1, sizeof *r * (size_t)(m->nre - i - 1)); m->nre--; }
        return 1;
    }
    if (!strcmp(t, "MESSAGE_ACK")) { unread_clear(ch); return 1; }              /* read on the phone */
    if (!strcmp(t, "VOICE_STATE_UPDATE")) { on_voice(d); return 1; }
    if (!strcmp(t, "USER_GUILD_SETTINGS_UPDATE")) { on_mute(d); return 0; }
    if (!strcmp(t, "RELATIONSHIP_ADD")) {
        int n = g_nrq; on_friend(d); g_nhits = 0;
        if (g_nrq > n) { char nt[90]; klog_snprintf(nt, sizeof nt, "%s wants to be friends on Discord", g_rq_in[n].name); say(nt); }
        return 1;
    }
    if (!strcmp(t, "THREAD_CREATE") && is_forum(g_ctype) && g_nth < 50) { on_thread(d); return 1; }
    if (!strcmp(t, "TYPING_START")) {
        char uid[24]; fstr(d, "user_id", uid, sizeof uid);
        if (strcmp(ch, g_csel) || !strcmp(uid, g_me)) return 0;
        const char *mb = field(d, "member");
        g_typ_name[0] = 0;
        if (mb) {
            fstr(mb, "nick", g_typ_name, sizeof g_typ_name);
            const char *u = field(mb, "user");
            if (!g_typ_name[0] && u) user_name(u, g_typ_name, sizeof g_typ_name);
        }
        if (!g_typ_name[0]) name_for(uid, g_typ_name, sizeof g_typ_name);
        cpy(g_typ_ch, ch, sizeof g_typ_ch); cpy(g_typ_uid, uid, sizeof g_typ_uid);
        g_typ_until = get_ticks() + 1000u;              /* 10 s */
        return 1;
    }
    if (!strcmp(t, "CHANNEL_CREATE") && !gid[0] && !strcmp(g_gsel, HOME)) {
        if (!chan_of(id) && g_nc < MAXC) { on_dm(d); sort_dms(); g_nhits = 0; return 1; }
    }
    return 0;
}

/* the gateway's share of the loop; 1 when the screen should change */
static int gw_tick(void)
{
    int changed = 0;
    if (g_gws == GW_OFF || g_gws == GW_DEAD) return 0;
    if (g_gws == GW_BACKOFF) {
        if ((int32_t)(boot_ms() - g_retry_at) < 0) return 0;
        gw_connect();
        return g_gws != GW_OPENING;
    }
    if (g_gws == GW_OPENING) {
        if (g_gw_rc > 0) return 0;
        gw_opened(g_gw_rc);
        return 1;
    }
    /* typing runs out */
    if (g_typ_until && (int32_t)(get_ticks() - g_typ_until) >= 0) { g_typ_until = 0; changed = 1; }
    for (int k = 0; k < 16; k++) {
        int n = ws_poll(g_gwb, g_gwcap);
        if (n == WS_NONE) break;
        if (n < 0) { gw_lost(ws_close_code()); return 1; }
        int op = fint(g_gwb, "op");
        const char *d = field(g_gwb, "d");
        if (op == 0) {
            char t[40]; fstr(g_gwb, "t", t, sizeof t);
            const char *sv = field(g_gwb, "s");
            if (sv && *sv >= '0' && *sv <= '9') g_seq = fint(g_gwb, "s");
            if (d) changed |= gw_dispatch(t, d);
        } else if (op == 10) {
            g_hb_ms = d ? (uint32_t)fint(d, "heartbeat_interval") : 41250u;
            if (g_hb_ms < 1000) g_hb_ms = 1000;
            /* the first beat after interval * jitter, as Discord asks */
            g_hb_last = boot_ms() - (g_hb_ms - (g_hb_ms * (boot_ms() % 100u)) / 100u);
            g_acked = 1;
            if (g_sess[0]) gw_resume(); else gw_identify();
            g_gws = GW_LIVE;
            changed = 1;
        } else if (op == 11) g_acked = 1;
        else if (op == 1) gw_heartbeat();
        else if (op == 7) { ws_shutdown(4000); g_gws = GW_BACKOFF; g_retry_at = boot_ms(); return 1; }
        else if (op == 9) {
            int resumable = d && !strncmp(d, "true", 4);
            if (!resumable) { g_sess[0] = 0; g_seq = -1; }
            ws_shutdown(4000); g_gws = GW_BACKOFF; g_retry_at = boot_ms() + 1000u + boot_ms() % 4000u;
            return 1;
        }
    }
    if (g_gws == GW_WAIT_HELLO && boot_ms() - g_hb_first > 20000u) { gw_lost(0); return 1; }
    if (g_gws == GW_LIVE && g_hb_ms && boot_ms() - g_hb_last >= g_hb_ms) {
        if (!g_acked) { gw_lost(0); return 1; }          /* a zombie: no ACK since the last beat */
        gw_heartbeat();
    }
    return changed;
}


#include "discord_ui.inc"

/* ── log in with a QR code (v0.9.15.2) ─────────────────────────────────
 * Kyan, 7 Dec: no second computer, and an iPhone cannot show a token. So,
 * as Discord's desktop app does: Discord's remote-auth gateway, version 2.
 *   us: a 2048-bit RSA key; send its public half (SPKI DER, base64)
 *   <- nonce_proof{encrypted_nonce}: decrypt (OAEP, SHA-256), send back
 *      {"op":"nonce_proof","nonce": base64url, no '='}
 *   <- pending_remote_init{fingerprint}: base64url SHA-256 of our key --
 *      the QR code is https://discord.com/ra/<fingerprint>
 *   <- pending_ticket{encrypted_user_payload}: "id:discrim:avatar:name"
 *   <- pending_login{ticket}: POST /users/@me/remote-auth/login {ticket}
 *      -> {encrypted_token}: decrypt -> the account's token
 *   <- cancel: the phone said no. Heartbeats both ways meanwhile.
 * A login answered with a captcha is reported, not attempted: a captcha
 * is for a person in a browser. */
static br_rsa_private_key g_sk;
static br_rsa_public_key  g_pk;
static unsigned char g_kpriv[BR_RSA_KBUF_PRIV_SIZE(2048)], g_kpub[BR_RSA_KBUF_PUB_SIZE(2048)];
static int g_have_key;

static int b64_enc(const uint8_t *in, int n, char *out, int url)
{
    const char *t = url ? "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_"
                        : "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int o = 0;
    for (int i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? (uint32_t)in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
        out[o++] = t[v >> 18 & 63]; out[o++] = t[v >> 12 & 63];
        if (i + 1 < n) out[o++] = t[v >> 6 & 63]; else if (!url) out[o++] = '=';
        if (i + 2 < n) out[o++] = t[v & 63]; else if (!url) out[o++] = '=';
    }
    out[o] = 0;
    return o;
}
static int b64_dec(const char *in, uint8_t *out, int cap)
{
    uint32_t acc = 0; int bits = 0, n = 0;
    for (; *in && *in != '"'; in++) {
        int c = *in, v;
        if (c >= 'A' && c <= 'Z') v = c - 'A'; else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
        else if (c >= '0' && c <= '9') v = c - '0' + 52; else if (c == '+' || c == '-') v = 62;
        else if (c == '/' || c == '_') v = 63; else continue;
        acc = acc << 6 | (uint32_t)v; bits += 6;
        if (bits >= 8) { bits -= 8; if (n < cap) out[n++] = (uint8_t)(acc >> bits); }
    }
    return n;
}
/* DER: a length, and an INTEGER from big-endian bytes */
static int der_len(uint8_t *o, int len)
{
    if (len < 128) { o[0] = (uint8_t)len; return 1; }
    if (len < 256) { o[0] = 0x81; o[1] = (uint8_t)len; return 2; }
    o[0] = 0x82; o[1] = (uint8_t)(len >> 8); o[2] = (uint8_t)len; return 3;
}
static int der_int(uint8_t *o, const uint8_t *v, int n)
{
    while (n > 1 && !v[0]) { v++; n--; }
    int pad = v[0] & 0x80 ? 1 : 0, k = 0;
    o[k++] = 0x02; k += der_len(o + k, n + pad);
    if (pad) o[k++] = 0;
    memcpy(o + k, v, (size_t)n);
    return k + n;
}
/* SubjectPublicKeyInfo for an RSA key */
static int spki(uint8_t *out)
{
    static uint8_t rsa[600], bits[620];
    int r = 0;
    r += der_int(rsa + 4, g_pk.n, (int)g_pk.nlen);
    r += der_int(rsa + 4 + r, g_pk.e, (int)g_pk.elen);
    uint8_t h[4]; int hl = 0; h[hl++] = 0x30; hl += der_len(h + hl, r);
    memmove(rsa + hl, rsa + 4, (size_t)r); memcpy(rsa, h, (size_t)hl); r += hl;
    int b = 0; bits[b++] = 0x03; b += der_len(bits + b, r + 1); bits[b++] = 0; memcpy(bits + b, rsa, (size_t)r); b += r;
    static const uint8_t alg[] = { 0x30, 0x0d, 0x06, 0x09, 0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x01, 0x01, 0x05, 0x00 };
    int o = 0; out[o++] = 0x30; o += der_len(out + o, (int)sizeof alg + b);
    memcpy(out + o, alg, sizeof alg); o += (int)sizeof alg;
    memcpy(out + o, bits, (size_t)b); o += b;
    return o;
}
static int make_key(void)
{
    if (g_have_key) return 0;
    unsigned char seed[32]; tlsb_entropy(seed);
    br_hmac_drbg_context rng;
    br_hmac_drbg_init(&rng, &br_sha256_vtable, seed, sizeof seed);
    br_rsa_keygen kg = br_rsa_keygen_get_default();
    if (!kg(&rng.vtable, &g_sk, g_kpriv, &g_pk, g_kpub, 2048, 65537)) return -1;
    g_have_key = 1;
    return 0;
}
/* the base64 in s, decrypted into o; its length or -1 */
static int rsa_dec(const char *s, uint8_t *o)
{
    static uint8_t ct[512];
    int n = b64_dec(s, ct, sizeof ct);
    if (n != 256) return -1;
    size_t len = (size_t)n;
    br_rsa_oaep_decrypt dec = br_rsa_oaep_decrypt_get_default();
    if (!dec(&br_sha256_vtable, 0, 0, &g_sk, ct, &len)) return -1;
    memcpy(o, ct, len);
    return (int)len;
}

static int g_qn; static uint8_t g_qm[QR_MAX * QR_MAX];
static char g_qline[96], g_qwho[48];

static void qr_draw(void)
{
    if (!pxui_begin()) return;
    int W = pxui_w(), H = pxui_h(), fp = vga_wm_font_px(), lh = fp + fp / 2;
    px_fill(0, 0, W, H, C_BG);
    px_text(fp * 2, fp * 2, "Log in with a QR code", fp * 3 / 2, 1, C_HEAD, C_BG, W - fp * 4);
    int y = fp * 2 + lh * 2;
    if (g_qn) {
        int room = (H - y - lh * 4), s = room / (g_qn + 8);
        if (s > (W / 2) / (g_qn + 8)) s = (W / 2) / (g_qn + 8);
        if (s < 2) s = 2;
        int side = s * (g_qn + 8), x0 = (W - side) / 2;
        px_round(x0, y, side, side, s * 2, 0xffffffu, C_BG);
        for (int my = 0; my < g_qn; my++)
            for (int mx = 0; mx < g_qn; mx++)
                if (g_qm[my * g_qn + mx]) px_fill(x0 + (mx + 4) * s, y + (my + 4) * s, s, s, 0x000000u);
        y += side + fp;
    } else y += fp * 2;
    int tw = px_text_w(g_qline, fp, 0);
    px_text((W - tw) / 2, y, g_qline, fp, 0, g_qwho[0] ? 0x23a55au : C_TEXT, C_BG, W - fp * 2);
    y += lh;
    const char *h1 = "On your phone: Discord, You (or Settings), Scan QR Code.";
    const char *h2 = "Esc cancels. T types a token instead.";
    px_text((W - px_text_w(h1, fp * 9 / 10, 0)) / 2, y, h1, fp * 9 / 10, 0, C_MUTED, C_BG, W);
    px_text((W - px_text_w(h2, fp * 9 / 10, 0)) / 2, y + lh, h2, fp * 9 / 10, 0, C_MUTED, C_BG, W);
    pxui_present();
    pxui_end();
}

/* 1: logged in (g_tok set); 0: cancelled; 2: type a token instead */
static int qr_login(void)
{
    static char msg[8192], out[1200];
    static uint8_t dec[300], der[700], dg[32];
    g_qn = 0; g_qwho[0] = 0;
    cpy(g_qline, "Making a key (a few seconds)...", sizeof g_qline); qr_draw();
    if (make_key() < 0) { cpy(g_status, "Could not make a key", sizeof g_status); return 0; }
    cpy(g_qline, "Connecting to Discord...", sizeof g_qline); qr_draw();
    int r = ws_open(g_ra, "https://discord.com", 0);
    if (r < 0) {
        cpy(g_status, "QR login: ", sizeof g_status); strcat(g_status, ws_strerror(r));
        return 0;
    }
    int dl = spki(der);
    br_sha256_context hc; br_sha256_init(&hc); br_sha256_update(&hc, der, (size_t)dl); br_sha256_out(&hc, dg);
    char mine[48]; b64_enc(dg, 32, mine, 1);
    uint32_t beat = 0, last_beat = get_ticks();
    pxui_in_t in; memset(&in, 0, sizeof in);
    int result = 0;
    for (;;) {
        int n = ws_poll(msg, sizeof msg);
        if (n >= 0) {
            char op[32]; fstr(msg, "op", op, sizeof op);
            if (!strcmp(op, "hello")) {
                beat = (uint32_t)fint(msg, "heartbeat_interval") / 10u;     /* ticks */
                strcpy(out, "{\"op\":\"init\",\"encoded_public_key\":\"");
                b64_enc(der, dl, out + strlen(out), 0);
                strcat(out, "\"}");
                ws_send_text(out);
            } else if (!strcmp(op, "nonce_proof")) {
                const char *v = field(msg, "encrypted_nonce");
                int k = v ? rsa_dec(v + 1, dec) : -1;
                if (k < 0) { cpy(g_status, "QR login: the key exchange failed", sizeof g_status); break; }
                strcpy(out, "{\"op\":\"nonce_proof\",\"nonce\":\"");
                b64_enc(dec, k, out + strlen(out), 1);
                strcat(out, "\"}");
                ws_send_text(out);
            } else if (!strcmp(op, "pending_remote_init")) {
                char fpr[64]; fstr(msg, "fingerprint", fpr, sizeof fpr);
                if (strcmp(fpr, mine)) { cpy(g_status, "QR login: Discord answered for another key", sizeof g_status); break; }
                static char url[96]; strcpy(url, "https://discord.com/ra/"); strcat(url, fpr);
                if (qr_encode(url, g_qm, &g_qn) < 0) g_qn = 0;
                cpy(g_qline, "Scan this with the Discord app on your phone", sizeof g_qline);
                qr_draw();
            } else if (!strcmp(op, "pending_ticket")) {
                const char *v = field(msg, "encrypted_user_payload");
                int k = v ? rsa_dec(v + 1, dec) : -1;
                if (k > 0) {
                    dec[k] = 0;
                    /* id:discriminator:avatar:username */
                    const char *u = (const char *)dec; int c = 0;
                    while (*u && c < 3) if (*u++ == ':') c++;
                    cpy(g_qwho, u, sizeof g_qwho);
                }
                strcpy(g_qline, "Hi "); strcat(g_qline, g_qwho[0] ? g_qwho : "there");
                strcat(g_qline, "! Tap Log In on your phone.");
                g_qn = 0; qr_draw();
            } else if (!strcmp(op, "pending_login")) {
                char ticket[256]; fstr(msg, "ticket", ticket, sizeof ticket);
                ws_close();
                cpy(g_qline, "Logging in...", sizeof g_qline); qr_draw();
                static char body[320], url[200];
                strcpy(body, "{\"ticket\":\""); strcat(body, ticket); strcat(body, "\"}");
                strcpy(url, g_api); strcat(url, "/users/@me/remote-auth/login");
                http_resp_t rr; memset(&rr, 0, sizeof rr);
                rr.body = (uint8_t *)g_buf; rr.body_max = BUF_MAX - 1;
                int st = http_request("POST", url, "Content-Type: application/json\r\nUser-Agent: HavenDOS/" HAVENDOS_VER_NUM "\r\n",
                                      body, (int)strlen(body), &rr);
                if (st == 200) {
                    const char *v = field(g_buf, "encrypted_token");
                    int k = v ? rsa_dec(v + 1, dec) : -1;
                    if (k > 0 && k < (int)sizeof g_tok) {
                        memcpy(g_tok, dec, (size_t)k); g_tok[k] = 0;
                        g_user = 1; cfg_store();
                        result = 1;
                        break;
                    }
                    cpy(g_status, "QR login: the token did not decrypt", sizeof g_status);
                } else if (st > 0 && strstr(g_buf, "captcha")) {
                    cpy(g_status, "Discord asked for a captcha, which only a browser can show. Try later, or use a token.", sizeof g_status);
                } else say_err(st, "QR login");
                break;
            } else if (!strcmp(op, "cancel")) {
                cpy(g_status, "Cancelled on the phone. Press Enter to show a new code.", sizeof g_status);
                break;
            }
        } else if (n != WS_NONE) {
            cpy(g_status, "QR login: ", sizeof g_status); strcat(g_status, ws_strerror(n));
            if (n == WS_E_CLOSED) cpy(g_status, "The QR code ran out. Press Enter for a new one.", sizeof g_status);
            break;
        }
        if (beat && get_ticks() - last_beat >= beat * 9u / 10u) { last_beat = get_ticks(); ws_send_text("{\"op\":\"heartbeat\"}"); }
        pxui_poll(&in);
        if (in.key == 0x1B) { result = 0; g_status[0] = 0; break; }
        if (in.key == 't' || in.key == 'T') { result = 2; break; }
        kpoll_sleep_ms(10);
    }
    ws_close();
    return result;
}

/* the token screen: 1 when one was entered */
static int ask_token(void)
{
    static char t[96]; int focus = 1;
    cpy(t, g_tok, sizeof t);
    pxui_in_t in; memset(&in, 0, sizeof in);
    for (;;) {
        if (!pxui_begin()) return 0;
        int W = pxui_w(), H = pxui_h(), fp = vga_wm_font_px(), lh = fp + fp / 2;
        px_fill(0, 0, W, H, C_BG);
        int x = fp * 2, y = fp * 2, w = W - fp * 4;
        px_text(x, y, "Discord on HavenDOS", fp * 3 / 2, 1, C_HEAD, C_BG, w); y += fp * 3;
        static const char *const help[] = {
            "Easiest: Log in with a QR code, and scan it with Discord on your phone.",
            "Or type a token below (or save it as DISCORD.TXT) and press Enter.",
            "",
            "YOUR OWN ACCOUNT: its token, from Discord in a browser (developer",
            "tools, Network, a request to discord.com/api: Authorization).",
            "Discord's terms do not allow other apps on an account, and Discord",
            "can disable an account for it. Your choice -- and the token is your",
            "password: never give it to anyone.",
            "",
            "A BOT (allowed): discord.com/developers, New Application, Bot, Reset",
            "Token; turn on Message Content Intent; add it to your server.",
            0 };
        for (int i = 0; help[i]; i++, y += lh)
            px_text(x, y, help[i], fp, help[i][0] >= 'A' && help[i][0] <= 'Z' && help[i][1] >= 'A' && help[i][1] <= 'Z', i == 5 || i == 6 ? 0xf0b232u : C_TEXT, C_BG, w);
        y += fp;
        if (g_status[0]) { px_text(x, y, g_status, fp, 0, C_RED, C_BG, w); }
        y += lh + fp / 2;
        prect_t fr = { x, y, w, lh + fp };
        int enter = pxui_textfield(fr, t, sizeof t, &focus, "Bot token", &in);
        prect_t br = { x, y + lh + fp * 2, fp * 8, lh + fp / 2 };
        int ok = pxui_button(br, "Sign in", 0, t[0] != 0, &in);
        prect_t qb = { x + fp * 9, y + lh + fp * 2, fp * 13, lh + fp / 2 };
        int qr = pxui_button(qb, "Log in with a QR code", 1, 1, &in);
        pxui_present();
        pxui_end();
        if ((enter || ok) && t[0]) { trim(t); cpy(g_tok, t, sizeof g_tok); return 1; }
        if (qr) return 2;
        if (pxui_wait(&in) == 0x1B) return 0;
    }
}

/* ── the side panel's contents ─────────────────────────────────────── */
static void pan_close(void) { g_pan = PAN_NONE; g_pan_focus = 0; g_pan_note[0] = 0; msgs_clear(g_pm, &g_npm); g_nhits = 0; }
static void pan_open(int what)
{
    int was = g_pan;
    pan_close(); g_pan_off = 0;
    if (was == what) return;
    g_pan = what;
    if (what == PAN_SEARCH) { g_pan_focus = 1; return; }
    busy("Loading...");
    g_status[0] = 0;
    if (what == PAN_THREADS) { if (load_threads() < 0) return; if (!g_nth) cpy(g_pan_note, "No open threads in this channel.", sizeof g_pan_note); return; }
    char p[90]; klog_snprintf(p, sizeof p, "/channels/%s/messages/pins?limit=50", g_csel);
    int st = api("GET", p, 0);
    if (st == 404) { chan_path(p, sizeof p, g_csel, "/pins"); st = api("GET", p, 0); }
    if (st != 200) { say_err(st, "Pins"); return; }
    const char *l = g_buf[0] == '{' ? field(g_buf, "items") : g_buf;
    g_into = g_pm; g_inton = &g_npm; g_intomax = PAGE;
    if (l) each(l, on_msg);
    if (!g_npm) cpy(g_pan_note, "Nothing is pinned here yet.", sizeof g_pan_note);
}
static void search_now(void)
{
    char e[330], u[220], p[420];
    if (!g_find[0]) return;
    u8_of(g_find, u, sizeof u); dc_url(u, e, sizeof e);
    klog_snprintf(p, sizeof p, "/%s/%s/messages/search?content=%s", at_home() ? "channels" : "guilds", at_home() ? g_csel : g_gsel, e);
    msgs_clear(g_pm, &g_npm); g_pan_off = 0; cpy(g_pan_note, "Searching...", sizeof g_pan_note);
    busy("");
    int st = api("GET", p, 0);
    g_pan_note[0] = 0;
    if (st == 202) { cpy(g_pan_note, "Discord is still preparing this search. Try again soon.", sizeof g_pan_note); return; }
    if (st != 200) { err_text(st, "Search", g_pan_note, sizeof g_pan_note); return; }
    const char *l = field(g_buf, "messages"); int all = fint(g_buf, "total_results");
    g_into = g_pm; g_inton = &g_npm; g_intomax = PAGE;
    if (l) each(l, on_msg);
    if (!g_npm) cpy(g_pan_note, "Nothing found.", sizeof g_pan_note);
    else klog_snprintf(g_pan_note, sizeof g_pan_note, all > g_npm ? "The newest %d of %d results" : all == 1 ? "%d result" : "%d results", g_npm, all);
}
/* to a message, wherever it is */
static void jump_to(const char *ch0, const char *id0)
{
    char ch[24], id[24]; cpy(ch, ch0[0] ? ch0 : g_csel, sizeof ch); cpy(id, id0, sizeof id);
    int same = !strcmp(ch, g_csel);
    if (!same || !msg_of(id)) {
        busy("Loading messages...");
        if (!same) {
            cpy(g_csel, ch, sizeof g_csel); g_scroll = 0;
            if (chan_of(ch)) chan_facts(); else { cpy(g_cname, "thread", sizeof g_cname); g_cpar[0] = 0; g_ctype = 11; }
        }
        if (load_msgs(id) < 0) return;
        cfg_store();
    }
    if (!msg_of(id)) { cpy(g_status, "That message is gone", sizeof g_status); return; }
    cpy(g_hot, id, sizeof g_hot); g_hot_until = (get_ticks() + 250u) | 1u; g_jump = 1;
}

static int fetch_all(void)
{
    if (load_guilds() < 0) return -1;
    load_channels();
    load_messages();
    cfg_store();
    return 0;
}

/* v0.9.15.4: Online / Idle / Do Not Disturb / Invisible -- for this
   session through the gateway (op 3), and kept in DISCORD.CFG so the next
   IDENTIFY says it too. v0.9.20.4: and the line of his own */
static void set_status(const char *st)
{
    if (st) cpy(g_my_status, st, sizeof g_my_status);
    cfg_store();
    if (!gw_live()) return;
    static char b[420];
    strcpy(b, "{\"op\":3,\"d\":"); put_presence(b + strlen(b), 380); strcat(b, "}");
    gw_send(b);
}
/* v0.9.15.4: log out. An account's token is ended at Discord too
   (POST /auth/logout, what Discord's own app does), so the copy left in
   DISCORD.CFG's history or on a stolen disk is worth nothing; then it is
   forgotten here, with everything else that was about this account. */
static void log_out(void)
{
    gw_stop();
    g_nq = 0;
    if (g_user && g_tok[0]) api("POST", "/auth/logout", "{\"provider\":null,\"voip_provider\":null}");
    g_tok[0] = 0; g_me[0] = 0; g_me_name[0] = g_me_user[0] = g_me_av[0] = 0;
    pan_close(); chans_clear(); msgs_clear(g_m, &g_nm);
    g_gsel[0] = g_csel[0] = g_cname[0] = g_cpar[0] = 0; g_ng = g_nf = g_nrq = g_nth = 0; g_nunr = 0; g_npres = 0;
    g_nnam = g_nmute = g_nvs = g_nge = g_nro = 0; g_ncoll = 0;
    g_replyto[0] = g_editing[0] = g_attach[0] = g_in[0] = g_custom[0] = g_find[0] = g_recent[0] = 0; g_cur = 0;
    memset(g_buf, 0, BUF_MAX); if (g_gwb) memset(g_gwb, 0, (size_t)g_gwcap);
    g_sess[0] = 0; g_seq = -1;
    cpy(g_my_status, "online", sizeof g_my_status);
    img_drop_all();
    cfg_store();
    vfs_write(TOK_FILE, "", 0);
    klog(KLOG_INFO, "discord: logged out");
}

/* a menu, and the window without it: what is chosen may open another one */
static int menu(int x, int y, const char *const *items, int n)
{
    int r = pxui_menu(x, y, items, n);
    if (r < 0 || !px_canvas_active()) return r;
    pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1; in.mx = in.my = -1;
    draw_all(&in);
    pxui_present();
    return r;
}
/* ── what a click does ─────────────────────────────────────────────── */
static void field_clear(void) { g_in[0] = 0; g_cur = 0; g_replyto[0] = g_editing[0] = g_attach[0] = 0; }
static void start_edit(dmsg_t *m)
{
    host(C_BG, C_TEXT, 0, 0);
    field_clear();
    if (m->raw) dc_plain(&g_host, m->raw, g_in, 4000, DCT_EDIT);
    g_cur = (int)strlen(g_in); cpy(g_editing, m->id, sizeof g_editing); g_pan_focus = 0;
}
static void start_reply(dmsg_t *m)
{
    if (g_editing[0]) field_clear();
    cpy(g_replyto, m->id, sizeof g_replyto); g_pan_focus = 0;
}
/* an emoji chosen beside the message */
static void react_to(const char *id0, int x, int y)
{
    char o[64], eid[24], nm[44], id[24]; cpy(id, id0, sizeof id);
    if (!pick_emoji(x, y, o, sizeof o, eid, nm)) return;
    dmsg_t *m = msg_of(id);
    if (!m) return;
    dreact_t *r = react_of(m, eid, nm, 0);
    if (!r || !r->me) toggle_react(m, eid, nm);
}
static void message_menu(dmsg_t *m, int x, int y)
{
    enum { REACT, REPLY, EDIT, COPY, PIN, THREAD, WHO, DEL };
    const char *items[8]; int what[8], n = 0; char id[24]; cpy(id, m->id, sizeof id);
    int sys = sys_text(m->type) != 0, manage = !at_home() && g_cperm != ~0ull && (g_cperm & DCP_MANAGE);
    #define IT(w, s) do { what[n] = w; items[n++] = s; } while (0)
    if (!sys) IT(REACT, "Add a reaction");
    if (!sys) IT(REPLY, "Reply");
    if (m->mine && !sys && !m->forwarded) IT(EDIT, "Change it");
    if (m->raw && !sys) IT(COPY, "Copy text");
    if (!sys && (at_home() || manage || g_cperm == ~0ull || (g_cperm & DCP_PIN))) IT(PIN, m->pinned ? "Take the pin off" : "Pin it");
    if (m->tid[0]) IT(THREAD, "Open its thread");
    IT(WHO, "Who is this?");
    if (m->mine || manage || (g_cperm == ~0ull && !at_home())) IT(DEL, "Delete it");
    #undef IT
    int r = menu(x, y, items, n);
    m = msg_of(id);
    if (r < 0 || !m) return;
    switch (what[r]) {
    case REACT: react_to(id, x, y); break;
    case REPLY: start_reply(m); break;
    case EDIT:  start_edit(m); break;
    case COPY: {
        static char t[CLIP_MAX]; host(C_BG, C_TEXT, 0, 0);
        dc_plain(&g_host, m->raw, t, sizeof t, DCT_COPY); clip_set(t, (int)strlen(t)); say("Message copied"); break; }
    case PIN:   pin_msg(id, !m->pinned); break;
    case THREAD: { char t[24], nm[64], pa[24]; cpy(t, m->tid, sizeof t); cpy(nm, m->tname, sizeof nm); cpy(pa, g_csel, sizeof pa); busy("Loading messages..."); open_chan(t, nm, pa); break; }
    case WHO:   show_person(dc_id(m->aid), m->author, m->av); break;
    case DEL: {
        static const char *const b[] = { "Delete", "Cancel" };
        if (kbd_shift() || pxui_dialog("Delete the message", "Delete this message for everyone? It can't be brought back.", b, 2) == 0) delete_msg(id);
        break; }
    }
}
static void me_menu(prect_t at, int *key, int *out)
{
    static const char *const items[] = { "Set a custom status...", "Online", "Idle", "Do Not Disturb", "Invisible",
                                         "Change account (F2)", "Log out" };
    static const char *const sts[] = { "online", "idle", "dnd", "invisible" };
    /* above the panel, never under the pointer: a click that
       opens it must not land on "Log out" */
    int mh = 7 * (pxui_line_h() + 12) + 8;
    int r = menu(at.x + 4, at.y - mh - 4, items, 7);
    if (r == 0) {
        char t[64]; cpy(t, g_custom, sizeof t);
        if (pxui_prompt_any("Custom status", "What are you up to? Leave it empty to take it away.", t, sizeof t, 0)) { trim(t); cpy(g_custom, t, sizeof g_custom); set_status(0); }
    }
    else if (r >= 1 && r < 5) set_status(sts[r - 1]);
    else if (r == 5) *key = KEY_F2;
    else if (r == 6) {
        static const char *const b[] = { "Log out", "Cancel" };
        if (pxui_dialog("Log out", "Log out of Discord on this computer?", b, 2) == 0) *out = 1;
    }
}
static void pick_file(void)
{
    char p[240] = "";
    if (!can(DCP_ATTACH) && !at_home()) { cpy(g_status, "You can't send files in this channel", sizeof g_status); return; }
    if (file_pick(0, "Send a file", "", p, sizeof p)) cpy(g_attach, p, sizeof g_attach);
}
static void go_guild(const char *id)
{
    cpy(g_gsel, id, sizeof g_gsel);
    pan_close(); field_clear();
    g_csel[0] = g_cname[0] = g_cpar[0] = 0; g_ctype = 0; msgs_clear(g_m, &g_nm); g_scroll = 0; g_side_off = 0; g_nge = g_nro = 0; g_nth = 0;
    busy("Loading channels...");
    load_channels(); load_messages(); cfg_store();
}
static void go_chan(const char *id0, const char *name0, const char *par0)
{
    char id[24], nm[80] = "", pa[24] = "";
    cpy(id, id0, sizeof id); if (name0) cpy(nm, name0, sizeof nm);
    if (par0) cpy(pa, par0, sizeof pa);
    if (!strcmp(id, g_csel)) return;
    if (g_pan != PAN_SEARCH) pan_close();
    field_clear();
    busy("Loading messages...");
    open_chan(id, nm, pa); cfg_store();
}
static void click(const hit_t h, pxui_in_t *in, int *key, int *out)
{
    dmsg_t *m = 0;
    if (h.kind == HK_MSG || h.kind == HK_JUMP || h.kind == HK_THREAD) m = h.idx >= 0 && h.idx < g_nm ? &g_m[h.idx] : 0;
    if (h.kind != HK_BTN || h.idx != B_FIND) if (h.kind != HK_NONE) g_pan_focus = 0;
    switch (h.kind) {
    case HK_GUILD: { const char *id = h.idx < 0 ? HOME : g_g[h.idx].id; if (strcmp(id, g_gsel)) go_guild(id); break; }
    case HK_CHAN: {
        dchan_t *c = &g_c[h.idx];
        go_chan(c->id, 0, 0);
        break; }
    case HK_CHLINK: if (h.idx < g_nc) go_chan(g_c[h.idx].id, 0, 0); break;
    case HK_CAT: fold(g_c[h.idx].id); break;
    case HK_FRIEND: {
        char id[24]; cpy(id, g_f[h.idx].id, sizeof id);
        pan_close(); field_clear(); busy("Opening the chat...");
        if (open_dm(id) == 0) { g_scroll = 0; load_messages(); cfg_store(); }
        break; }
    case HK_FREQ: {
        static const char *const items[] = { "Accept", "Ignore", "Who is this?" };
        dfriend_t f = g_rq_in[h.idx]; char p[80];
        int r = menu(in->mx, in->my, items, 3);
        klog_snprintf(p, sizeof p, "/users/@me/relationships/%s", f.id);
        if (r == 0 || r == 1) {
            int st = api(r ? "DELETE" : "PUT", p, r ? 0 : "{}");
            if (ok2(st)) { int k = 0; while (k < g_nrq && strcmp(g_rq_in[k].id, f.id)) k++; if (k < g_nrq) { memmove(&g_rq_in[k], &g_rq_in[k + 1], sizeof f * (size_t)(g_nrq - k - 1)); g_nrq--; }
                           if (!r && g_nf < 200) { int have = 0; for (k = 0; k < g_nf; k++) if (!strcmp(g_f[k].id, f.id)) have = 1; if (!have) g_f[g_nf++] = f; } g_nhits = 0; }
            else say_err(st, r ? "Ignoring" : "Accepting");
        } else if (r == 2) show_person(dc_id(f.id), f.name, f.av);
        break; }
    case HK_ME: me_menu(h.r, key, out); break;
    case HK_JUMP: if (m && m->rid[0]) jump_to("", m->rid); break;
    case HK_THREAD: if (m) go_chan(m->tid, m->tname, g_csel); break;
    case HK_TROW: if (h.idx < g_nth) { dthread_t t = g_th[h.idx]; char pa[24]; cpy(pa, g_cpar[0] ? g_cpar : g_csel, sizeof pa); go_chan(t.id, t.name, pa); } break;
    case HK_PMSG: if (h.idx < g_npm) jump_to(g_pan == PAN_SEARCH ? g_pm[h.idx].ch : "", g_pm[h.idx].id); break;
    case HK_LINK: {
        /* no web browser yet: the address goes to the clipboard */
        char u[600]; int n = h.len < 590 ? h.len : 590; memcpy(u, h.arg, (size_t)n); u[n] = 0;
        clip_set(u, n); say("Link copied. HavenDOS has no web browser yet"); break; }
    case HK_USER:
        if (h.idx < 0) { if (-1 - h.idx < g_nm) { m = &g_m[-1 - h.idx]; show_person(dc_id(m->aid), m->author, m->av); } }
        else if (h.idx < g_nnam) show_person(g_nam[h.idx].id, g_nam[h.idx].name, "");
        break;
    case HK_SPOIL: if (h.idx >= 0 && h.idx < g_nm) { g_m[h.idx].open = !g_m[h.idx].open; g_m[h.idx].mw = 0; } break;
    case HK_REACT: if (h.idx / 32 < g_nm) { m = &g_m[h.idx / 32]; if (h.idx % 32 < m->nre) { dreact_t r = m->re[h.idx % 32]; toggle_react(m, r.id, r.name); } } break;
    case HK_ATT: if (h.idx / 32 < g_nm && h.idx % 32 < g_m[h.idx / 32].nat) save_file(&g_m[h.idx / 32].at[h.idx % 32]); break;
    case HK_PIC: if (h.idx / 32 < g_nm) {
        m = &g_m[h.idx / 32]; int k = h.idx % 32; datt_t *a = k < 16 ? (k < m->nat ? &m->at[k] : 0) : k - 16 < m->nem ? &m->em[k - 16].pic : 0;
        if (a && a->pic == 1) { datt_t t = *a; if (k >= 16) cpy(t.name, "picture.png", sizeof t.name); pxui_end(); show_picture(&t); pxui_begin(); } }
        break;
    case HK_TOOL: if (h.idx / 4 < g_nm) {
        m = &g_m[h.idx / 4]; int k = h.idx % 4;
        if (k == 0) react_to(m->id, h.r.x - vga_wm_font_px() * 10, h.r.y);
        else if (k == 1) { if (m->mine) start_edit(m); else start_reply(m); }
        else message_menu(m, h.r.x, h.r.y + h.r.h); }
        break;
    case HK_AC: ac_take(h.idx); break;
    case HK_BTN:
        switch (h.idx) {
        case B_SEARCH: pan_open(PAN_SEARCH); break;
        case B_PINS: pan_open(PAN_PINS); break;
        case B_THREADS: pan_open(PAN_THREADS); break;
        case B_PANX: pan_close(); break;
        case B_FIND: g_pan_focus = 1; break;
        case B_NOW: g_scroll = 0; if (g_detached) { busy("Loading messages..."); load_msgs(0); } break;
        case B_ADD: pick_file(); break;
        case B_EMOJI: { char o[64], id[24], nm[44]; if (pick_emoji(h.r.x + h.r.w, h.r.y, o, sizeof o, id, nm)) ed_put(o, (int)strlen(o)); break; }
        case B_NOREPLY: if (g_editing[0]) field_clear(); else g_replyto[0] = 0; break;
        case B_NOATT: g_attach[0] = 0; break;
        case B_FIELD: {                                /* the caret, where it was clicked */
            int fp = vga_wm_font_px(), lh = fp + fp / 2, rows = g_eln > 8 ? 8 : g_eln, cl = ed_line(), first = cl >= rows ? cl - rows + 1 : 0;
            int l = first + (in->my - h.r.y - fp / 2) / lh, x = in->mx - (h.r.x + fp * 5 / 2);
            if (l >= g_eln) l = g_eln - 1;
            if (l < 0) l = 0;
            int i = g_els[l]; while (i < g_ele[l] && shown_w(g_in + g_els[l], ed_fwd(i) - g_els[l], fp) <= x + fp / 4) i = ed_fwd(i);
            g_cur = i; break; }
        }
        break;
    }
}
static void right_click(const hit_t h, pxui_in_t *in)
{
    if (h.kind == HK_GUILD && h.idx >= 0) {
        static const char *const items[] = { "Mark as read" };
        char id[24]; cpy(id, g_g[h.idx].id, sizeof id);
        if (menu(in->mx, in->my, items, 1) == 0) mark_read(id, 0);
    } else if (h.kind == HK_CHAN) {
        const char *items[2] = { "Mark as read", "Who is this?" }; dchan_t c = g_c[h.idx];
        int r = menu(in->mx, in->my, items, c.type == CH_DM ? 2 : 1);
        if (r == 0) mark_read(0, c.id); else if (r == 1) show_person(dc_id(c.uid), c.name, c.av);
    } else if (h.kind == HK_FRIEND) { dfriend_t f = g_f[h.idx]; show_person(dc_id(f.id), f.name, f.av); }
    else {
        /* the message under it, whatever of it was hit */
        for (int i = g_nhits - 1; i >= 0; i--)
            if (g_hits[i].kind == HK_MSG && pxui_hit(g_hits[i].r, in)) { if (g_hits[i].idx < g_nm && in->my < g_msg_bot) message_menu(&g_m[g_hits[i].idx], in->mx, in->my); return; }
    }
}

/* ── keys ──────────────────────────────────────────────────────────── */
static void find_key(int k)
{
    int n = (int)strlen(g_find);
    if (k == 0x16) { char c[90]; int l = clip_get(c, sizeof c); for (int i = 0; i < l && n < (int)sizeof g_find - 1; i++) if ((uint8_t)c[i] >= 32) g_find[n++] = c[i]; g_find[n] = 0; }
    else if (k == '\b') { if (n) g_find[n - 1] = 0; }
    else if (((k >= 32 && k < 127) || (k >= 0xA0 && k < 0x100)) && n < (int)sizeof g_find - 1) { g_find[n] = (char)k; g_find[n + 1] = 0; }
    else if (k == '\n' || k == '\r') search_now();
}
/* 1: Enter, the message is to go */
static int field_key(int k)
{
    int fp = vga_wm_font_px();
    if (!can(DCP_SEND) && !at_home()) return 0;
    if (g_nac) {
        if (k == KEY_DOWN) { g_acsel = (g_acsel + 1) % g_nac; return 0; }
        if (k == KEY_UP) { g_acsel = (g_acsel + g_nac - 1) % g_nac; return 0; }
        if (k == '\t' || k == '\n' || k == '\r') { ac_take(g_acsel); return 0; }
    }
    if (k == 0x16) {
        static char c[CLIP_MAX + 1]; int n = clip_get(c, sizeof c);
        for (int i = 0; i < n; i++) {                 /* the clipboard may hold Latin-1 */
            if (c[i] == '\r') continue;
            char ch = c[i] == '\t' ? ' ' : c[i]; uint32_t cp; int l = (uint8_t)ch >= 0x80 ? dc_u8(c + i, &cp) : 1; char u[5];
            if ((uint8_t)ch >= 0x80 && l == 1) ed_put(u, dc_u8_put((uint8_t)ch, u)); else { ed_put(l > 1 ? c + i : &ch, l); i += l - 1; }
        }
    } else if ((k == 3 || k == 24) && g_in[0]) {
        clip_set(g_in, (int)strlen(g_in));
        if (k == 24) { g_in[0] = 0; g_cur = 0; }
        say(k == 24 ? "Cut" : "Copied");
    } else if (k == 21) { g_in[0] = 0; g_cur = 0; }
    else if (k == '\b') { if (g_cur) ed_del(ed_back(g_cur), g_cur); }
    else if (k == KEY_DEL) { if (g_in[g_cur]) ed_del(g_cur, ed_fwd(g_cur)); }
    else if (k == KEY_LEFT) g_cur = ed_back(g_cur);
    else if (k == KEY_RIGHT) g_cur = ed_fwd(g_cur);
    else if (k == KEY_HOME && g_in[0]) g_cur = g_els[ed_line()];
    else if (k == KEY_END && g_in[0]) g_cur = g_ele[ed_line()];
    else if (k == KEY_UP && !g_in[0]) { for (int i = g_nm - 1; i >= 0; i--) if (g_m[i].mine && !sys_text(g_m[i].type) && g_m[i].raw) { start_edit(&g_m[i]); break; } }
    else if ((k == KEY_UP || k == KEY_DOWN) && g_eln) {
        int l = ed_line(), t = l + (k == KEY_UP ? -1 : 1);
        if (t >= 0 && t < g_eln) { int x = shown_w(g_in + g_els[l], g_cur - g_els[l], fp), i = g_els[t]; while (i < g_ele[t] && shown_w(g_in + g_els[t], ed_fwd(i) - g_els[t], fp) <= x) i = ed_fwd(i); g_cur = i; }
    }
    else if (k == '\n' || k == '\r') { if (kbd_shift()) ed_put("\n", 1); else return 1; }
    else if ((k >= 32 && k < 127) || (k >= 0xA0 && k < 0x100)) { char u[5]; ed_put(u, dc_u8_put((uint32_t)k, u)); typing_now(); }
    if (g_cur > (int)strlen(g_in)) g_cur = (int)strlen(g_in);
    return 0;
}

void app_discord(void)
{
    if (!pxui_begin()) {
        extern void vga_clear(void); extern void vga_puts(const char *); extern int keyboard_waitchar(void);
        vga_clear(); vga_puts("Discord draws in pixels: open it from the desktop. Press a key.");
        keyboard_waitchar(); return;
    }
    pxui_end();
    if (!g_buf) g_buf = (char *)kmalloc(BUF_MAX);
    if (!g_m) g_m = (dmsg_t *)kmalloc(sizeof(dmsg_t) * MAXM);
    if (!g_pm) g_pm = (dmsg_t *)kmalloc(sizeof(dmsg_t) * PAGE);
    if (!g_g) g_g = (dguild_t *)kmalloc(sizeof(dguild_t) * MAXG);
    if (!g_c) g_c = (dchan_t *)kmalloc(sizeof(dchan_t) * MAXC);
    if (!g_buf || !g_m || !g_pm || !g_g || !g_c) { toast_error("Discord: not enough memory"); return; }
    if (emo_init()) klog(KLOG_WARN, "discord: the emoji did not unpack");
    g_status[0] = 0;
    cfg_load();
    field_clear(); g_pan = PAN_NONE; g_pan_focus = 0;
    /* v0.9.15.2: with no token, straight to the QR code; T or the button
       switch between it and the token screen */
    int want_qr = !g_tok[0], need_ui = !g_tok[0];
signin:
    for (;;) {
        if (need_ui) {
            int r = want_qr ? qr_login() : ask_token();
            if (r == 2) { want_qr = !want_qr; continue; }
            if (r == 0) { if (want_qr) { want_qr = 0; continue; } return; }
        }
        busy("Connecting...");
        if (fetch_all() == 0) break;
        gw_stop();
        /* a refused token goes back to the sign-in screen; anything else
           (no network) can be tried again from there too */
        need_ui = 1; want_qr = 0;
    }
    /* v0.9.15.3: live from here on, when Discord lets us */
    if (g_gws == GW_OFF || g_gws == GW_DEAD) gw_start();
    task_set_policy(TP_RUN);                /* v0.9.20.4: also behind another app (include/task.h) */
    pxui_take_wheel(1);
    pxui_in_t in; memset(&in, 0, sizeof in); in.key = -1;
    uint32_t last = get_ticks(), idle_since = get_ticks(), news = g_img_news, said_at = 0;
    static char said[120]; said[0] = 0;
    int lmx = -1, lmy = -1, out = 0;
    for (;;) {
        if (!pxui_begin()) break;
        int k = in.key, wheel = in.wheel, fpx = vga_wm_font_px();
        /* what was clicked: the last one drawn is on top */
        if (in.pressed || in.right)
            for (int i = g_nhits - 1; i >= 0; i--)
                if (pxui_hit(g_hits[i].r, &in)) {
                    hit_t h = g_hits[i];
                    if (in.right) right_click(h, &in); else click(h, &in, &k, &out);
                    if (!px_canvas_active()) pxui_begin();
                    memset(&in, 0, sizeof in); in.key = -1; pxui_poll(&in); in.pressed = in.right = 0; in.key = -1; in.wheel = 0;
                    last = get_ticks();
                    break;
                }
        if (out) { pxui_end(); log_out(); want_qr = 1; need_ui = 1; pxui_take_wheel(0); task_set_policy(TP_PAUSE); goto signin; }
        /* v0.9.15.4: the wheel scrolls what it is over */
        if (wheel) {
            if (in.mx < g_rail_w) g_rail_off -= wheel * fpx * 3;
            else if (in.mx < g_side_w) g_side_off -= wheel * fpx * 3;
            else if (g_pan && in.mx >= g_pan_x) g_pan_off -= wheel * fpx * 4;
            else g_scroll += (is_forum(g_ctype) ? -wheel : wheel) * fpx * 4;
            if (g_rail_off < 0) g_rail_off = 0;
            if (g_side_off < 0) g_side_off = 0;
            if (g_pan_off < 0) g_pan_off = 0;
            if (g_scroll < 0) g_scroll = 0;
        }
        int page = (g_msg_bot - g_msg_top) * 4 / 5;
        if (k == KEY_PGUP) g_scroll += is_forum(g_ctype) ? -page : page;
        if (k == KEY_PGDN) g_scroll -= is_forum(g_ctype) ? -page : page;
        if (g_scroll < 0) g_scroll = 0;
        if (k == KEY_END && !g_in[0]) { g_scroll = 0; if (g_detached) { busy("Loading messages..."); pxui_begin(); load_msgs(0); } }
        if (k == 6 || k == KEY_F3) { if (g_pan != PAN_SEARCH && g_csel[0]) pan_open(PAN_SEARCH); g_pan_focus = g_pan == PAN_SEARCH; k = -1; if (!px_canvas_active()) pxui_begin(); }
        if (k == 0x1B) {
            /* the X of the window ends it; Esc first puts away what is open */
            if (chrome_take_close()) { pxui_end(); break; }
            if (g_nac) g_acoff = 1;
            else if (g_editing[0]) field_clear();
            else if (g_replyto[0] || g_attach[0]) g_replyto[0] = g_attach[0] = 0;
            else if (g_pan) pan_close();
            else if (g_scroll || g_detached) { g_scroll = 0; if (g_detached) load_msgs(0); }
            /* nothing open: Esc does no harm. It used to close the app, and one
               that brings messages from behind should not go by accident */
            k = -1;
        }
        int go = 0;
        if (k >= 0) { if (g_pan_focus) find_key(k); else go = field_key(k); }
        if (!px_canvas_active()) pxui_begin();
        draw_all(&in);
        pxui_present();
        pxui_end();
        if (go && g_csel[0] && !is_forum(g_ctype) && (g_in[0] || g_attach[0])) {
            if (g_editing[0]) {
                if (!g_in[0]) { char id[24]; cpy(id, g_editing, sizeof id); static const char *const b[] = { "Delete", "Cancel" };
                                pxui_begin(); if (pxui_dialog("Delete the message", "An empty message is a deleted one. Delete it for everyone?", b, 2) == 0) { field_clear(); delete_msg(id); } if (px_canvas_active()) pxui_end(); }
                else { busy("Saving..."); if (edit_msg(g_in) == 0) { field_clear(); g_status[0] = 0; } }
            } else {
                busy("Sending...");
                if (send_msg(g_in) == 0) { field_clear(); g_status[0] = 0; if (!gw_live()) load_messages(); g_scroll = 0; }
            }
            last = get_ticks(); memset(&in, 0, sizeof in); in.key = -1;
            continue;
        }
        if (k == KEY_F5) { busy("Refreshing..."); fetch_all(); last = get_ticks(); memset(&in, 0, sizeof in); in.key = -1; continue; }
        if (k == KEY_F2) {
            g_status[0] = 0;
            int r = ask_token();
            if (r == 2) r = qr_login();
            if (r == 1) { gw_stop(); field_clear(); pan_close(); busy("Connecting..."); if (fetch_all() == 0) gw_start(); last = get_ticks(); }
            else if (g_gws != GW_OFF && !ws_is_open()) gw_start();     /* the QR screen used the WebSocket */
            memset(&in, 0, sizeof in); in.key = -1;
            continue;
        }
        /* near the oldest message: more of them */
        if (g_top_near && g_more && !g_status[0] && get_ticks() - last >= 20u) { load_older(); last = get_ticks(); g_top_near = 0; memset(&in, 0, sizeof in); in.key = -1; continue; }
        /* wait for something to do; without the gateway, every 20 s with nothing typed, ask again */
        for (;;) {
            pxui_poll(&in);
            if (in.key >= 0 || in.pressed || in.released || in.wheel || in.right) { idle_since = get_ticks(); break; }
            if (in.in && (in.mx != lmx || in.my != lmy)) { lmx = in.mx; lmy = in.my; break; }   /* hover */
            int again = gw_tick();
            quiet_pump(); img_pump();
            if (guild_info()) { for (int i = 0; i < g_nm; i++) g_m[i].mw = 0; again = 1; }
            if (save_step()) again = 1;
            if (news != g_img_news) { news = g_img_news; again = 1; }
            if (g_qerr) { cpy(g_status, g_qmsg, sizeof g_status); g_qerr = 0; again = 1; }
            if (g_said_until && (int32_t)(get_ticks() - g_said_until) >= 0) { g_said_until = 0; again = 1; }
            if (g_hot_until && (int32_t)(get_ticks() - g_hot_until) >= 0) { g_hot_until = 0; again = 1; }
            if (strcmp(said, g_status)) { cpy(said, g_status, sizeof said); said_at = get_ticks(); }
            else if (said[0] && get_ticks() - said_at > 900u) { g_status[0] = said[0] = 0; again = 1; }
            if (in_front() && !g_scroll) ack_now();
            if (g_top_near && g_more && !g_status[0] && get_ticks() - last >= 20u) again = 1;
            if (again) { memset(&in, 0, sizeof in); pxui_poll(&in); if (in.key < 0) in.key = -1; break; }
            if (!gw_live() && g_gws != GW_OPENING && !g_in[0] && !g_scroll && !g_detached && g_csel[0] && get_ticks() - last >= 2000u && get_ticks() - idle_since >= 300u) {
                last = get_ticks();
                load_messages();
                memset(&in, 0, sizeof in); in.key = -1;
                break;
            }
            kpoll_sleep_ms(8);
        }
    }
    gw_stop();
    pan_close();
    task_set_policy(TP_PAUSE);
    pxui_take_wheel(0);
}

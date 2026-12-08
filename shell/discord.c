/* shell/discord.c -- Discord, a basic client (v0.9.15.1).
 *
 * Kyan, 7 Dec 2026: "now we have internet make an basic port of
 * Discord?? Bc iPhone tethering works??" -- it does, and HTTPS with it.
 *
 * WHAT IT IS
 *   Discord's own REST API over HTTPS (net/http.c http_request, BearSSL),
 *   signed in as a BOT. A user account's token in a client that is not
 *   Discord's is against Discord's terms and gets accounts closed; a bot
 *   is the way the API is meant to be used by other programs. So:
 *     - make an application and a bot at discord.com/developers,
 *     - turn on "Message Content Intent" for it (Bot page), or every
 *       message arrives with no text,
 *     - invite it to your server (OAuth2 > URL Generator: bot, with
 *       View Channels, Send Messages, Read Message History),
 *     - type its token here, or put it in DISCORD.TXT (on the system
 *       disk or a USB stick).
 *   It shows the servers the bot is in, their text channels and the last
 *   50 messages of one, and sends what is typed -- as the bot.
 *
 * v0.9.15.1, the same day -- Kyan: "I want to be able to login with my own
 * account ... see my discord servers friends like a full port". So a
 * token from his own account works too, found out by trying it: the bot
 * kind first ("Bot <token>"), then the account kind (the token alone).
 * With an account there is Home: direct messages and friends. HE WAS
 * TOLD, and the sign-in screen says it: Discord's terms do not allow other
 * clients on a user account, and Discord can disable an account for it.
 * There is no email-and-password sign-in -- Discord answers that with a
 * captcha, which is for a person in a browser to solve.
 *
 * v0.9.15.3 -- THE GATEWAY: Discord's WebSocket that pushes what happens
 * (wss://gateway.discord.gg, API v10, JSON, no compression). New messages,
 * edits and deletes as they happen, "Sam is typing...", friends' online
 * dots, and unread marks on channels, servers and Home. Without it (no
 * connection, refused) the app falls back to asking every 20 s, as before.
 * Still to come: replies, reactions, pictures, uploads, voice.
 *
 * DISCORD.CFG keeps token=, guild=, channel= and, for testing against a
 * local stand-in, api= (http://host:port/api/v10), ra= and gw=.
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
#include "../third_party/bearssl/inc/bearssl.h"

extern void *kmalloc(uint32_t size);
extern void  kfree(void *p);
extern int   vfs_read(const char *name, char *buf, uint32_t bufsz);
extern int   vfs_write(const char *name, const char *data, uint32_t size);
extern uint32_t get_ticks(void);
extern void  kpoll_sleep_ms(uint32_t ms);
extern int   net_is_up(void) __attribute__((weak));

#define CFG_FILE  "DISCORD.CFG"
#define TOK_FILE  "DISCORD.TXT"
#define BUF_MAX   (384 * 1024)
#define MAXG 32
#define MAXC 96
#define MAXM 50
#define TEXT_MAX 700

typedef struct { char id[24], name[48]; } dguild_t;
typedef struct { char id[24], name[48], parent[24]; int type, pos; } dchan_t;
typedef struct { char id[24], aid[24], author[40], time[6]; char text[TEXT_MAX]; int mine, wrap_w, nl, edited; } dmsg_t;

static char     g_tok[96], g_api[128] = "https://discord.com/api/v10";
static char     g_ra[128] = "wss://remote-auth-gateway.discord.gg/?v=2";   /* QR login */
#define GW_DEFAULT "wss://gateway.discord.gg/?v=10&encoding=json"
static char     g_gw[128] = GW_DEFAULT;                                    /* v0.9.15.3 */
static char     g_gsel[24], g_csel[24];
static dguild_t g_g[MAXG]; static int g_ng;
static dchan_t  g_c[MAXC]; static int g_nc;
static dmsg_t  *g_m;       static int g_nm;           /* oldest first */
static char     g_me[24];                             /* our own id */
static int      g_user;                               /* 1: an account's token, not a bot's */
typedef struct { char id[24], name[40]; } dfriend_t;
static dfriend_t g_f[64]; static int g_nf;            /* friends, at Home */
#define HOME "@me"
static char    *g_buf;
static char     g_status[120];
static int      g_tz_min = 0x7fffffff;                /* local - UTC, from a Date header */
static void unread_clear(const char *ch);              /* v0.9.15.3, the gateway */
static int  msg_append(const char *o);

/* ── config ────────────────────────────────────────────────────────── */
static void cpy(char *d, const char *s, int cap){ int i = 0; while (s[i] && i < cap - 1) { d[i] = s[i]; i++; } d[i] = 0; }
static void trim(char *s)
{
    int n = (int)strlen(s);
    while (n && (s[n-1] == ' ' || s[n-1] == '\r' || s[n-1] == '\n' || s[n-1] == '\t')) s[--n] = 0;
    int k = 0; while (s[k] == ' ' || s[k] == '\t') k++;
    if (k) memmove(s, s + k, (size_t)(n - k + 1));
}
static void cfg_load(void)
{
    static char t[512];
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
    static char t[512]; int n = 0;
    #define ADD(s) for (const char *_q = (s); *_q && n < (int)sizeof t - 2; _q++) t[n++] = *_q
    ADD("token="); ADD(g_tok); ADD("\n");
    ADD("guild="); ADD(g_gsel); ADD("\n");
    ADD("channel="); ADD(g_csel); ADD("\n");
    ADD("kind="); ADD(g_user ? "user" : "bot"); ADD("\n");
    if (strcmp(g_api, "https://discord.com/api/v10")) { ADD("api="); ADD(g_api); ADD("\n"); }
    if (strcmp(g_ra, "wss://remote-auth-gateway.discord.gg/?v=2")) { ADD("ra="); ADD(g_ra); ADD("\n"); }
    if (strcmp(g_gw, GW_DEFAULT)) { ADD("gw="); ADD(g_gw); ADD("\n"); }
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
/* what the font can show of a code point: ASCII, a few look-alikes, and
   nothing for emoji and joiners */
static int put_cp(char *o, int n, int cap, uint32_t cp)
{
    const char *rep = 0; char one[2] = { 0, 0 };
    if (cp < 128) { one[0] = (char)cp; rep = one; }
    else if (cp == 0x2018 || cp == 0x2019) rep = "'";
    else if (cp == 0x201C || cp == 0x201D) rep = "\"";
    else if (cp == 0x2013 || cp == 0x2014) rep = "-";
    else if (cp == 0x2026) rep = "...";
    else if (cp == 0xA0) rep = " ";
    else if (cp >= 0xC0 && cp <= 0xFF) {
        static const char *lat = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPsaaaaaaaceeeeiiiidnooooo/ouuuuypy";
        one[0] = lat[cp - 0xC0]; rep = one;
    }
    else if (cp == 0x200D || cp == 0xFE0F || (cp >= 0x1F000 && cp < 0x20000) || (cp >= 0x2600 && cp < 0x2800)) rep = "";
    else rep = "?";
    while (*rep && n < cap - 1) o[n++] = *rep++;
    return n;
}
/* the string at p into o (unescaped); p after it */
static const char *get_str(const char *p, char *o, int cap)
{
    int n = 0;
    p = ws(p);
    if (*p != '"') { if (cap) o[0] = 0; return skip_val(p); }
    for (p++; *p && *p != '"'; p++) {
        uint32_t cp;
        if (*p == '\\') {
            p++;
            switch (*p) {
            case 'n': cp = '\n'; break;
            case 't': cp = ' ';  break;
            case 'r': continue;
            case 'b': case 'f': continue;
            case 'u': {
                cp = (uint32_t)(hexv(p[1]) << 12 | hexv(p[2]) << 8 | hexv(p[3]) << 4 | hexv(p[4]));
                p += 4;
                if (cp >= 0xD800 && cp < 0xDC00 && p[1] == '\\' && p[2] == 'u') {
                    uint32_t lo = (uint32_t)(hexv(p[3]) << 12 | hexv(p[4]) << 8 | hexv(p[5]) << 4 | hexv(p[6]));
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    p += 6;
                }
                break; }
            default: cp = (uint8_t)*p; break;
            }
        } else if ((uint8_t)*p >= 0x80) {
            /* UTF-8 */
            uint8_t c = (uint8_t)*p; int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
            cp = c & (more == 3 ? 7 : more == 2 ? 15 : 31);
            while (more-- && (p[1] & 0xC0) == 0x80) cp = cp << 6 | ((uint8_t)*++p & 63);
        } else cp = (uint8_t)*p;
        n = put_cp(o, n, cap, cp);
    }
    if (cap) o[n < cap ? n : cap - 1] = 0;
    return *p ? p + 1 : p;
}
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

/* ── the API ───────────────────────────────────────────────────────── */
static int api(const char *method, const char *path, const char *body)
{
    static char url[256], hdr[320];
    int n = 0;
    for (const char *q = g_api; *q && n < 200; q++) url[n++] = *q;
    for (const char *q = path; *q && n < 254; q++) url[n++] = *q;
    url[n] = 0;
    n = 0;
    #define H(s) for (const char *_q = (s); *_q && n < (int)sizeof hdr - 1; _q++) hdr[n++] = *_q
    H("Authorization: "); if (!g_user) H("Bot "); H(g_tok); H("\r\n");
    if (g_user) H("User-Agent: HavenDOS/" HAVENDOS_VER_NUM "\r\n");
    else H("User-Agent: DiscordBot (https://techhavenstudios.com, " HAVENDOS_VER_NUM ") HavenDOS\r\n");
    if (body) H("Content-Type: application/json\r\n");
    #undef H
    hdr[n] = 0;
    http_resp_t r; memset(&r, 0, sizeof r);
    r.body = (uint8_t *)g_buf; r.body_max = BUF_MAX - 1;
    int st = http_request(method, url, hdr, body, body ? (int)strlen(body) : 0, &r);
    if (st > 0 && g_tz_min == 0x7fffffff) {
        /* "Date: Mon, 07 Dec 2026 17:05:31 GMT" against the clock here */
        const char *h = http_last_headers();
        for (; *h; h++)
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
    return st;
}
static void say_err(int st, const char *what)
{
    const char *why =
        st == 401 ? "the token was refused (401) -- F2 changes it" :
        st == 403 ? "the bot may not see this (403)" :
        st == 404 ? "not found (404)" :
        st == 429 ? "too many requests: wait a moment (429)" :
        st < 0 ? http_strerror(st) : "the server said no";
    int n = 0;
    for (const char *q = what; *q && n < 50; q++) g_status[n++] = *q;
    g_status[n++] = ':'; g_status[n++] = ' ';
    for (const char *q = why; *q && n < (int)sizeof g_status - 8; q++) g_status[n++] = *q;
    if (st > 0 && st != 401 && st != 403 && st != 404 && st != 429) {
        g_status[n++] = ' '; g_status[n++] = '(';
        char d[6]; int k = 0, v = st; do { d[k++] = (char)('0' + v % 10); v /= 10; } while (v);
        while (k) g_status[n++] = d[--k];
        g_status[n++] = ')';
    }
    g_status[n] = 0;
}

static void on_guild(const char *o)
{
    if (g_ng >= MAXG) return;
    fstr(o, "id", g_g[g_ng].id, sizeof g_g[0].id);
    fstr(o, "name", g_g[g_ng].name, sizeof g_g[0].name);
    if (g_g[g_ng].id[0]) g_ng++;
}
static void on_chan(const char *o)
{
    if (g_nc >= MAXC) return;
    dchan_t *c = &g_c[g_nc];
    c->type = fint(o, "type");
    if (c->type != 0 && c->type != 5 && c->type != 4) return;    /* text, news, categories */
    fstr(o, "id", c->id, sizeof c->id);
    fstr(o, "name", c->name, sizeof c->name);
    fstr(o, "parent_id", c->parent, sizeof c->parent);
    c->pos = fint(o, "position");
    g_nc++;
}
static int cat_pos(const char *id)
{
    if (!id[0]) return -1;
    for (int i = 0; i < g_nc; i++) if (g_c[i].type == 4 && !strcmp(g_c[i].id, id)) return g_c[i].pos;
    return -1;
}
/* a category, then its channels; channels with none first */
static int chan_key(const dchan_t *c){ return c->type == 4 ? (c->pos + 1) * 1000 : (cat_pos(c->parent) + 1) * 1000 + 1 + c->pos; }
static void sort_chans(void)
{
    for (int i = 1; i < g_nc; i++)
        for (int j = i; j > 0 && chan_key(&g_c[j - 1]) > chan_key(&g_c[j]); j--) {
            dchan_t t = g_c[j]; g_c[j] = g_c[j - 1]; g_c[j - 1] = t;
        }
}

/* message text: mentions and custom emoji made readable */
static char g_ment_id[16][24], g_ment_nm[16][40]; static int g_nment;
static void on_mention(const char *o)
{
    if (g_nment >= 16) return;
    fstr(o, "id", g_ment_id[g_nment], 24);
    fstr(o, "global_name", g_ment_nm[g_nment], 40);
    if (!g_ment_nm[g_nment][0]) fstr(o, "username", g_ment_nm[g_nment], 40);
    g_nment++;
}
static void tidy(char *s)
{
    static char o[TEXT_MAX]; int n = 0;
    for (const char *p = s; *p && n < TEXT_MAX - 1; ) {
        if (p[0] == '<' && (p[1] == '@' || p[1] == '#' || p[1] == ':' || (p[1] == 'a' && p[2] == ':'))) {
            const char *e = p; while (*e && *e != '>' && e - p < 60) e++;
            if (*e == '>') {
                char id[24]; int k = 0;
                const char *q = p + 2;
                if (p[1] == '@' && (*q == '!' || *q == '&')) q++;
                if (p[1] == ':' || p[1] == 'a') {
                    /* <:name:id> or <a:name:id> -> :name: */
                    const char *nm = p[1] == 'a' ? p + 3 : p + 2;
                    o[n++] = ':';
                    while (nm < e && *nm != ':' && n < TEXT_MAX - 2) o[n++] = *nm++;
                    o[n++] = ':';
                    p = e + 1; continue;
                }
                while (q < e && k < 23) id[k++] = *q++;
                id[k] = 0;
                const char *nm = 0;
                if (p[1] == '@') { for (int i = 0; i < g_nment; i++) if (!strcmp(g_ment_id[i], id)) nm = g_ment_nm[i]; }
                else for (int i = 0; i < g_nc; i++) if (!strcmp(g_c[i].id, id)) nm = g_c[i].name;
                o[n++] = p[1] == '#' ? '#' : '@';
                if (!nm) nm = p[1] == '#' ? "channel" : "someone";
                while (*nm && n < TEXT_MAX - 1) o[n++] = *nm++;
                p = e + 1; continue;
            }
        }
        o[n++] = *p++;
    }
    o[n] = 0;
    memcpy(s, o, (size_t)n + 1);
}
static void on_msg(const char *o)
{
    if (g_nm >= MAXM) return;
    dmsg_t *m = &g_m[g_nm];
    fstr(o, "id", m->id, sizeof m->id);
    fstr(o, "content", m->text, TEXT_MAX);
    const char *a = field(o, "author");
    char aid[24] = "";
    if (a) {
        fstr(a, "global_name", m->author, sizeof m->author);
        if (!m->author[0]) fstr(a, "username", m->author, sizeof m->author);
        fstr(a, "id", aid, sizeof aid);
    }
    cpy(m->aid, aid, sizeof m->aid);
    m->mine = g_me[0] && !strcmp(aid, g_me);
    { const char *e = field(o, "edited_timestamp"); m->edited = e && *e == '"'; }
    g_nment = 0;
    const char *ms = field(o, "mentions"); if (ms) each(ms, on_mention);
    tidy(m->text);
    /* what has no text: attachments, embeds, joins */
    if (!m->text[0]) {
        const char *at = field(o, "attachments"), *em = field(o, "embeds");
        int t = fint(o, "type");
        if (at && ws(at + 1)[0] != ']') cpy(m->text, "[an attachment]", TEXT_MAX);
        else if (em && ws(em + 1)[0] != ']') cpy(m->text, "[an embed]", TEXT_MAX);
        else if (t == 7) cpy(m->text, "joined the server", TEXT_MAX);
        else cpy(m->text, g_user ? "[no text]" : "[no text -- turn on Message Content Intent for the bot]", TEXT_MAX);
    }
    /* "2026-12-07T17:05:31..." -> local HH:MM */
    char ts[40]; fstr(o, "timestamp", ts, sizeof ts);
    m->time[0] = 0;
    if (ts[10] == 'T') {
        int mins = ((ts[11] - '0') * 10 + (ts[12] - '0')) * 60 + (ts[14] - '0') * 10 + (ts[15] - '0');
        if (g_tz_min != 0x7fffffff) mins = (mins + g_tz_min + 1440) % 1440;
        m->time[0] = (char)('0' + mins / 600); m->time[1] = (char)('0' + mins / 60 % 10);
        m->time[2] = ':'; m->time[3] = (char)('0' + mins % 60 / 10); m->time[4] = (char)('0' + mins % 10); m->time[5] = 0;
    }
    m->wrap_w = 0;
    g_nm++;
}

static int load_guilds(void)
{
    cpy(g_status, "Signing in...", sizeof g_status);
    /* which kind of token: the one that worked last time first */
    int st = api("GET", "/users/@me", 0);
    if (st == 401) { g_user = !g_user; st = api("GET", "/users/@me", 0); }
    if (st != 200) { say_err(st, "Signing in"); return -1; }
    fstr(g_buf, "id", g_me, sizeof g_me);
    st = api("GET", "/users/@me/guilds", 0);
    if (st != 200) { say_err(st, "Servers"); return -1; }
    g_ng = 0; each(g_buf, on_guild);
    if (!g_ng && !g_user) { cpy(g_status, "The bot is in no server yet: invite it to one (see the help)", sizeof g_status); return -1; }
    int ok = g_user && !strcmp(g_gsel, HOME);
    for (int i = 0; i < g_ng; i++) if (!strcmp(g_g[i].id, g_gsel)) ok = 1;
    if (!ok) cpy(g_gsel, g_user ? HOME : g_g[0].id, sizeof g_gsel);
    g_status[0] = 0;
    return 0;
}
/* Home: a direct message or a group, named after who is in it */
static void on_dm(const char *o)
{
    if (g_nc >= MAXC) return;
    dchan_t *c = &g_c[g_nc];
    c->type = fint(o, "type");
    if (c->type != 1 && c->type != 3) return;
    fstr(o, "id", c->id, sizeof c->id);
    fstr(o, "name", c->name, sizeof c->name);
    if (!c->name[0]) {
        const char *r = field(o, "recipients");
        int n = 0;
        if (r && *(r = ws(r)) == '[') {
            r++;
            for (;;) {
                r = ws(r);
                if (*r != '{') break;
                char nm[40]; fstr(r, "global_name", nm, sizeof nm);
                if (!nm[0]) fstr(r, "username", nm, sizeof nm);
                if (n && n < (int)sizeof c->name - 3) { c->name[n++] = ','; c->name[n++] = ' '; }
                for (const char *q = nm; *q && n < (int)sizeof c->name - 1; q++) c->name[n++] = *q;
                c->name[n] = 0;
                r = ws(skip_val(r));
                if (*r == ',') r++;
            }
        }
        if (!n) cpy(c->name, "someone", sizeof c->name);
    }
    /* newest first: the last message's id is a number that grows */
    fstr(o, "last_message_id", c->parent, sizeof c->parent);
    c->pos = 0;
    g_nc++;
}
static int newer(const char *a, const char *b)
{
    int la = (int)strlen(a), lb = (int)strlen(b);
    return la != lb ? la > lb : strcmp(a, b) > 0;
}
static void on_friend(const char *o)
{
    if (g_nf >= 64 || fint(o, "type") != 1) return;       /* 1: a friend */
    const char *u = field(o, "user");
    if (!u) return;
    fstr(u, "id", g_f[g_nf].id, sizeof g_f[0].id);
    fstr(u, "global_name", g_f[g_nf].name, sizeof g_f[0].name);
    if (!g_f[g_nf].name[0]) fstr(u, "username", g_f[g_nf].name, sizeof g_f[0].name);
    g_nf++;
}
static int load_home(void)
{
    int st = api("GET", "/users/@me/channels", 0);
    g_nc = 0;
    if (st != 200) { say_err(st, "Direct messages"); return -1; }
    each(g_buf, on_dm);
    for (int i = 1; i < g_nc; i++)
        for (int j = i; j > 0 && newer(g_c[j].parent, g_c[j - 1].parent); j--) {
            dchan_t t = g_c[j]; g_c[j] = g_c[j - 1]; g_c[j - 1] = t;
        }
    g_nf = 0;
    if (api("GET", "/users/@me/relationships", 0) == 200) each(g_buf, on_friend);
    int ok = 0;
    for (int i = 0; i < g_nc; i++) if (!strcmp(g_c[i].id, g_csel)) ok = 1;
    if (!ok) cpy(g_csel, g_nc ? g_c[0].id : "", sizeof g_csel);
    return 0;
}
/* a friend's direct messages, opened (made if there are none yet) */
static int open_dm(const char *uid)
{
    static char body[64];
    strcpy(body, "{\"recipient_id\":\""); strcat(body, uid); strcat(body, "\"}");
    int st = api("POST", "/users/@me/channels", body);
    if (st != 200) { say_err(st, "Opening the chat"); return -1; }
    fstr(g_buf, "id", g_csel, sizeof g_csel);
    load_home();
    return 0;
}

static int load_channels(void)
{
    if (!strcmp(g_gsel, HOME)) return load_home();
    static char path[64];
    strcpy(path, "/guilds/"); strcat(path, g_gsel); strcat(path, "/channels");
    int st = api("GET", path, 0);
    g_nc = 0;
    if (st != 200) { say_err(st, "Channels"); return -1; }
    each(g_buf, on_chan);
    sort_chans();
    int ok = 0, first = -1;
    for (int i = 0; i < g_nc; i++) {
        if (g_c[i].type == 4) continue;
        if (first < 0) first = i;
        if (!strcmp(g_c[i].id, g_csel)) ok = 1;
    }
    if (!ok) cpy(g_csel, first >= 0 ? g_c[first].id : "", sizeof g_csel);
    return 0;
}
static int load_messages(void)
{
    if (!g_csel[0]) { g_nm = 0; return 0; }
    static char path[80];
    strcpy(path, "/channels/"); strcat(path, g_csel); strcat(path, "/messages?limit=50");
    int st = api("GET", path, 0);
    if (st != 200) { say_err(st, "Messages"); return -1; }
    g_nm = 0; each(g_buf, on_msg);
    unread_clear(g_csel);                           /* v0.9.15.3: read now */
    /* newest first from the API: turn it round */
    for (int i = 0, j = g_nm - 1; i < j; i++, j--) { dmsg_t t = g_m[i]; g_m[i] = g_m[j]; g_m[j] = t; }
    g_status[0] = 0;
    return 0;
}
static int send_msg(const char *text)
{
    static char body[1200]; int n = 0;
    const char *pre = "{\"content\":\"";
    while (*pre) body[n++] = *pre++;
    for (const char *p = text; *p && n < (int)sizeof body - 8; p++) {
        if (*p == '"' || *p == '\\') { body[n++] = '\\'; body[n++] = *p; }
        else if ((uint8_t)*p < 32) body[n++] = ' ';
        else body[n++] = *p;
    }
    body[n++] = '"'; body[n++] = '}'; body[n] = 0;
    static char path[64];
    strcpy(path, "/channels/"); strcat(path, g_csel); strcat(path, "/messages");
    int st = api("POST", path, body);
    if (st != 200 && st != 201) { say_err(st, "Sending"); return -1; }
    /* v0.9.15.3: the answer is the message: shown at once, and the
       gateway's copy of it is recognised by its id and not doubled */
    msg_append(g_buf);
    return 0;
}

static int g_scroll;            /* lines up from the bottom */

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
 * Nothing here waits for the network except opening the connection. */
#define GW_BUF_MAX   (2 * 1024 * 1024)      /* READY on a big account is large */
#define GW_BUF_MIN   (192 * 1024)
#define I_GUILDS 1
#define I_PRES   256        /* privileged */
#define I_GMSG   512
#define I_GTYPE  2048
#define I_DMSG   4096
#define I_DTYPE  16384
#define I_CONTENT 32768     /* privileged */

enum { GW_OFF, GW_WAIT_HELLO, GW_LIVE, GW_BACKOFF, GW_DEAD };
static int      g_gws = GW_OFF;
static char    *g_gwb; static int g_gwcap;
static char     g_sess[72], g_resume_url[128];
static int      g_seq = -1, g_acked = 1;
static uint32_t g_hb_ms, g_hb_last, g_hb_first, g_retry_at, g_retry_wait = 2;
static int      g_intents = I_GUILDS | I_PRES | I_GMSG | I_GTYPE | I_DMSG | I_DTYPE | I_CONTENT;
static char     g_gw_note[96];      /* why it is not live, for the header */
static int      g_resumes, g_identifies, g_resume_fails;

/* who is online: a friend's id and a letter (o online, i idle, d dnd) */
typedef struct { char id[24]; char st; } dpres_t;
static dpres_t  g_pres[128]; static int g_npres;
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
    if (g_npres >= 128) memmove(&g_pres[0], &g_pres[1], sizeof g_pres[0] * --g_npres);
    cpy(g_pres[g_npres].id, id, sizeof g_pres[0].id); g_pres[g_npres].st = c; g_npres++;
}

/* unread: channel ids with something new, and how many of those mention
   us (or are a DM); the guild a channel is in, for the dot on the rail */
typedef struct { char ch[24], guild[24]; int ment; } dunread_t;
static dunread_t g_unr[64]; static int g_nunr;
static dunread_t *unread_of(const char *ch)
{
    for (int i = 0; i < g_nunr; i++) if (!strcmp(g_unr[i].ch, ch)) return &g_unr[i];
    return 0;
}
static void unread_mark(const char *ch, const char *guild, int ment)
{
    dunread_t *u = unread_of(ch);
    if (!u) {
        if (g_nunr >= 64) memmove(&g_unr[0], &g_unr[1], sizeof g_unr[0] * --g_nunr);
        u = &g_unr[g_nunr++];
        cpy(u->ch, ch, sizeof u->ch); cpy(u->guild, guild[0] ? guild : HOME, sizeof u->guild); u->ment = 0;
    }
    u->ment += ment;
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
static void gw_identify(void)
{
    static char b[640];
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
        strcat(b, ",\"presence\":{\"status\":\"online\",\"since\":0,\"activities\":[],\"afk\":false}");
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
static void gw_connect(void)
{
    if (!g_gwb) {
        for (g_gwcap = GW_BUF_MAX; g_gwcap >= GW_BUF_MIN && !(g_gwb = (char *)kmalloc((uint32_t)g_gwcap)); g_gwcap /= 2) { }
        if (!g_gwb) { g_gws = GW_DEAD; cpy(g_gw_note, "Not live: no memory", sizeof g_gw_note); klog(KLOG_WARN, "discord: gateway off, no memory for its buffer"); return; }
    }
    const char *url = g_sess[0] && g_resume_url[0] ? g_resume_url : g_gw;
    static char u[200];
    cpy(u, url, sizeof u);
    /* resume_gateway_url comes without the query */
    if (url == g_resume_url && !strchr(u, '?')) { const char *q = strchr(g_gw, '?'); if (q) strncat(u, q, sizeof u - strlen(u) - 1); }
    int r = ws_open(u, 0, 0);
    klog(r < 0 ? KLOG_WARN : KLOG_INFO, "discord: gateway %s %s: %s", url == g_resume_url ? "resume at" : "open", u, r < 0 ? ws_strerror(r) : "connected");
    if (r < 0) {
        /* a resume address that will not answer twice: start over at the
           main one, with a fresh IDENTIFY */
        if (url == g_resume_url && ++g_resume_fails >= 2) { g_sess[0] = 0; g_resume_url[0] = 0; g_seq = -1; g_resume_fails = 0; }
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

static int chan_index(const char *id)
{
    for (int i = 0; i < g_nc; i++) if (!strcmp(g_c[i].id, id)) return i;
    return -1;
}
static int msg_index(const char *id)
{
    for (int i = 0; i < g_nm; i++) if (!strcmp(g_m[i].id, id)) return i;
    return -1;
}
/* a message object onto the end of the open channel; 1 when added */
static int msg_append(const char *o)
{
    char id[24]; fstr(o, "id", id, sizeof id);
    if (!id[0] || msg_index(id) >= 0) return 0;
    if (g_nm >= MAXM) { memmove(&g_m[0], &g_m[1], sizeof g_m[0] * (MAXM - 1)); g_nm = MAXM - 1; }
    on_msg(o);
    return 1;
}
static int mentions_me(const char *d)
{
    if (!g_me[0]) return 0;
    if (field(d, "mention_everyone") && !strncmp(field(d, "mention_everyone"), "true", 4)) return 1;
    const char *ms = field(d, "mentions");
    if (!ms) return 0;
    /* each {"id":...} in the array */
    ms = ws(ms);
    if (*ms != '[') return 0;
    for (ms++;;) {
        ms = ws(ms);
        if (*ms != '{') return 0;
        char id[24]; fstr(ms, "id", id, sizeof id);
        if (!strcmp(id, g_me)) return 1;
        ms = ws(skip_val(ms));
        if (*ms == ',') ms++;
    }
}
/* a display name from a user object */
static void user_name(const char *u, char *o, int cap)
{
    fstr(u, "global_name", o, cap);
    if (!o[0]) fstr(u, "username", o, cap);
}
static void name_for(const char *uid, char *o, int cap)
{
    o[0] = 0;
    for (int i = 0; i < g_nf; i++) if (!strcmp(g_f[i].id, uid)) { cpy(o, g_f[i].name, cap); return; }
    for (int i = g_nm - 1; i >= 0; i--) if (!strcmp(g_m[i].aid, uid)) { cpy(o, g_m[i].author, cap); return; }
    cpy(o, "Someone", cap);
}

static void on_presence_item(const char *o)
{
    char id[24] = "", st[16];
    const char *u = field(o, "user");
    if (u) fstr(u, "id", id, sizeof id);
    if (!id[0]) fstr(o, "user_id", id, sizeof id);
    fstr(o, "status", st, sizeof st);
    pres_set(id, st);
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
        const char *p = field(d, "presences");
        if (p) each(p, on_presence_item);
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
        for (int i = 0; i < g_ng; i++) if (!strcmp(g_g[i].id, id)) return 0;
        const char *pr = field(d, "properties");      /* newer clients' shape */
        on_guild(pr && !field(d, "name") ? pr : d);
        if (g_ng && !g_g[g_ng - 1].id[0]) cpy(g_g[g_ng - 1].id, id, sizeof g_g[0].id);
        return 1;
    }
    char ch[24], gid[24];
    fstr(d, "channel_id", ch, sizeof ch);
    fstr(d, "guild_id", gid, sizeof gid);
    if (!strcmp(t, "MESSAGE_CREATE")) {
        const char *a = field(d, "author"); char aid[24] = "";
        if (a) fstr(a, "id", aid, sizeof aid);
        if (!strcmp(aid, g_typ_uid) && !strcmp(ch, g_typ_ch)) g_typ_until = 0;
        if (!strcmp(ch, g_csel)) {
            int at_bottom = g_scroll == 0;
            int r = msg_append(d);
            if (r && !at_bottom) g_scroll += 2;     /* keep what was being read in place */
            return r;
        }
        if (g_me[0] && !strcmp(aid, g_me)) return 0;            /* our own, elsewhere */
        int dm = !gid[0];
        int ment = dm || mentions_me(d);
        unread_mark(ch, gid, ment);
        if (ment) {
            static char note[120]; char who[40]; char text[64];
            if (a) user_name(a, who, sizeof who); else cpy(who, "Someone", sizeof who);
            fstr(d, "content", text, sizeof text);
            cpy(note, who, sizeof note); strcat(note, dm ? ": " : " mentioned you: ");
            strncat(note, text[0] ? text : "[an attachment]", sizeof note - strlen(note) - 1);
            toast_info(note);
        }
        return 1;
    }
    if (!strcmp(t, "MESSAGE_UPDATE")) {
        if (strcmp(ch, g_csel)) return 0;
        char id[24]; fstr(d, "id", id, sizeof id);
        int i = msg_index(id);
        if (i < 0 || !field(d, "content")) return 0;     /* an embed appearing, not an edit */
        /* re-read it in place: on_msg writes at g_nm */
        int keep = g_nm; dmsg_t save = g_m[i];
        g_nm = i; on_msg(d); g_nm = keep;
        if (!g_m[i].author[0]) { cpy(g_m[i].author, save.author, sizeof save.author); cpy(g_m[i].aid, save.aid, sizeof save.aid); g_m[i].mine = save.mine; }
        if (!g_m[i].time[0]) memcpy(g_m[i].time, save.time, sizeof save.time);
        g_m[i].edited = 1;
        return 1;
    }
    if (!strcmp(t, "MESSAGE_DELETE")) {
        if (strcmp(ch, g_csel)) return 0;
        char id[24]; fstr(d, "id", id, sizeof id);
        int i = msg_index(id);
        if (i < 0) return 0;
        memmove(&g_m[i], &g_m[i + 1], sizeof g_m[0] * (size_t)(g_nm - i - 1));
        g_nm--;
        return 1;
    }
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
        char id[24]; fstr(d, "id", id, sizeof id);
        if (chan_index(id) < 0 && g_nc < MAXC) { on_dm(d); return 1; }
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

/* ── drawing ───────────────────────────────────────────────────────── */
#define C_BG     0x313338u
#define C_SIDE   0x2b2d31u
#define C_RAIL   0x1e1f22u
#define C_TEXT   0xdbdee1u
#define C_MUTED  0x949ba4u
#define C_HEAD   0xf2f3f5u
#define C_BLURP  0x5865f2u
#define C_SEL    0x404249u
#define C_FIELD  0x383a40u
#define C_RED    0xf23f43u


static void initials(const char *name, char *o)
{
    int n = 0;
    for (const char *p = name; *p && n < 3; p++)
        if ((p == name || p[-1] == ' ') && *p != ' ') o[n++] = *p;
    if (!n) o[n++] = '?';
    o[n] = 0;
}

/* word wrap: calls out(line) for each line of s that fits w at size px */
static int wrap(const char *s, int w, int px, int draw, int x, int y, int lh, uint32_t fg)
{
    char line[256]; int lines = 0;
    while (*s) {
        int n = 0, brk = -1;
        while (s[n] && s[n] != '\n' && n < 255) {
            line[n] = s[n]; line[n + 1] = 0;
            if (px_text_w(line, px, 0) > w) break;
            if (s[n] == ' ') brk = n;
            n++;
        }
        int take = n;
        if (s[n] && s[n] != '\n' && brk > 0) take = brk;
        if (take == 0) take = n ? n : 1;
        line[take] = 0;
        if (draw) px_text(x, y + lines * lh, line, px, 0, fg, C_BG, 0);
        lines++;
        s += take;
        if (*s == '\n' || *s == ' ') s++;
    }
    return lines ? lines : 1;
}

typedef struct { prect_t r; int kind, idx; } hit_t;     /* 1 guild (-1 Home), 2 channel, 3 friend */
static hit_t g_hits[MAXG + MAXC + 70]; static int g_nhits;

static void draw_all(char *input, int *focus, const pxui_in_t *in, int *sent)
{
    int W = pxui_w(), H = pxui_h(), fp = vga_wm_font_px(), lh = fp + fp / 2;
    int rail = fp * 4, side = fp * 15;
    if (W < rail + side + fp * 20) side = fp * 10;
    g_nhits = 0;
    px_fill(0, 0, W, H, C_BG);
    /* the servers */
    px_fill(0, 0, rail, H, C_RAIL);
    int home = !strcmp(g_gsel, HOME);
    for (int i = g_user ? -1 : 0; i < g_ng; i++) {
        int s = rail - fp, x = fp / 2, y = fp / 2 + (i + g_user) * (s + fp / 2) + (g_user && i >= 0 ? fp / 2 : 0);
        int on = i < 0 ? home : !strcmp(g_g[i].id, g_gsel);
        char ini[4];
        if (i < 0) strcpy(ini, "DM"); else initials(g_g[i].name, ini);
        if (i < 0) px_fill(x + s / 4, y + s + fp / 2, s / 2, 2, C_SEL);
        px_round(x, y, s, s, on ? s / 3 : s / 2, on ? C_BLURP : C_SEL, C_RAIL);
        int tw = px_text_w(ini, fp, 1);
        px_text(x + (s - tw) / 2, y + (s - px_text_h(fp, 1)) / 2, ini, fp, 1, C_HEAD, on ? C_BLURP : C_SEL, 0);
        if (on) px_round(0, y + s / 4, 4, s / 2, 2, C_HEAD, C_RAIL);
        else {
            /* v0.9.15.3: something new there -- a pip; mentions -- a count */
            int u = guild_unread(i < 0 ? HOME : g_g[i].id);
            if (u) px_round(0, y + s / 2 - 4, 4, 8, 2, C_HEAD, C_RAIL);
            if (u > 1) {
                char nb[6]; int k = 0, v = u - 1; if (v > 99) v = 99;
                if (v >= 10) nb[k++] = (char)('0' + v / 10);
                nb[k++] = (char)('0' + v % 10); nb[k] = 0;
                int bs = fp + fp / 3, bx = x + s - bs + 2, by = y + s - bs + 2;
                px_round(bx - 2, by - 2, bs + 4, bs + 4, (bs + 4) / 2, C_RAIL, C_RAIL);
                px_round(bx, by, bs, bs, bs / 2, C_RED, C_RAIL);
                int nw = px_text_w(nb, fp * 4 / 5, 1);
                px_text(bx + (bs - nw) / 2, by + (bs - px_text_h(fp * 4 / 5, 1)) / 2, nb, fp * 4 / 5, 1, 0xffffffu, C_RED, 0);
            }
        }
        g_hits[g_nhits++] = (hit_t){ { x, y, s, s }, 1, i };
    }
    /* the channels */
    px_fill(rail, 0, side, H, C_SIDE);
    const char *gname = home ? "Direct Messages" : "";
    for (int i = 0; i < g_ng; i++) if (!strcmp(g_g[i].id, g_gsel)) gname = g_g[i].name;
    px_text(rail + fp, fp, gname, fp, 1, C_HEAD, C_SIDE, side - 2 * fp);
    px_fill(rail, fp * 3, side, 1, C_RAIL);
    int y = fp * 3 + fp / 2;
    const char *cname = "";
    for (int i = 0; i < g_nc && y < H - lh; i++) {
        if (g_c[i].type == 4) {
            char up[48]; int k = 0;
            for (const char *p = g_c[i].name; *p && k < 47; p++) up[k++] = (*p >= 'a' && *p <= 'z') ? (char)(*p - 32) : *p;
            up[k] = 0;
            y += fp / 2;
            px_text(rail + fp / 2, y + (lh - px_text_h(fp * 4 / 5, 1)) / 2, up, fp * 4 / 5, 1, C_MUTED, C_SIDE, side - fp);
            y += lh;
            continue;
        }
        int on = !strcmp(g_c[i].id, g_csel);
        dunread_t *un = on ? 0 : unread_of(g_c[i].id);
        prect_t r = { rail + fp / 2, y, side - fp, lh };
        int hov = pxui_hit(r, in);
        if (on || hov) px_round(r.x, r.y, r.w, r.h, 4, on ? C_SEL : 0x35373cu, C_SIDE);
        uint32_t bgc = on ? C_SEL : hov ? 0x35373cu : C_SIDE;
        const char *mark = home ? "@" : "#";
        if (un) px_round(rail, y + lh / 2 - 4, 4, 8, 2, C_HEAD, C_SIDE);
        px_text(r.x + fp / 2, y + (lh - px_text_h(fp, 0)) / 2, mark, fp, 0, C_MUTED, bgc, 0);
        px_text(r.x + fp / 2 + px_text_w("# ", fp, 0), y + (lh - px_text_h(fp, 0)) / 2, g_c[i].name, fp, on || un, on || un ? C_HEAD : C_MUTED, bgc, r.w - fp * 2 - (un && un->ment ? fp * 2 : 0));
        if (un && un->ment) {
            char nb[6]; int k = 0, v = un->ment > 99 ? 99 : un->ment;
            if (v >= 10) nb[k++] = (char)('0' + v / 10);
            nb[k++] = (char)('0' + v % 10); nb[k] = 0;
            int bw = px_text_w(nb, fp * 4 / 5, 1) + fp * 2 / 3, bh = fp + fp / 4;
            int bx = r.x + r.w - bw - fp / 3, by = y + (lh - bh) / 2;
            px_round(bx, by, bw, bh, bh / 2, C_RED, bgc);
            px_text(bx + fp / 3, by + (bh - px_text_h(fp * 4 / 5, 1)) / 2, nb, fp * 4 / 5, 1, 0xffffffu, C_RED, 0);
        }
        if (on) cname = g_c[i].name;
        g_hits[g_nhits++] = (hit_t){ r, 2, i };
        y += lh + 2;
    }
    if (home && g_nf && y < H - lh * 2) {
        y += fp / 2;
        px_text(rail + fp / 2, y + (lh - px_text_h(fp * 4 / 5, 1)) / 2, "FRIENDS", fp * 4 / 5, 1, C_MUTED, C_SIDE, side - fp);
        y += lh;
        for (int i = 0; i < g_nf && y < H - lh; i++) {
            prect_t r = { rail + fp / 2, y, side - fp, lh };
            int hov = pxui_hit(r, in);
            if (hov) px_round(r.x, r.y, r.w, r.h, 4, 0x35373cu, C_SIDE);
            uint32_t bgc = hov ? 0x35373cu : C_SIDE;
            /* v0.9.15.3: the real dot, from the gateway */
            char pc = pres_of(g_f[i].id);
            px_round(r.x + fp / 2, y + lh / 2 - 4, 8, 8, 4,
                     pc == 'o' ? 0x23a55au : pc == 'i' ? 0xf0b232u : pc == 'd' ? C_RED : 0x80848eu, bgc);
            px_text(r.x + fp / 2 + px_text_w("# ", fp, 0), y + (lh - px_text_h(fp, 0)) / 2, g_f[i].name, fp, 0, C_MUTED, bgc, r.w - fp * 2);
            g_hits[g_nhits++] = (hit_t){ r, 3, i };
            y += lh + 2;
        }
    }
    /* the channel: header, messages, the field */
    int mx = rail + side, mw = W - mx;
    px_text(mx + fp, fp, home ? "@" : "#", fp + 2, 1, C_MUTED, C_BG, 0);
    px_text(mx + fp + px_text_w("# ", fp + 2, 1), fp, cname, fp + 2, 1, C_HEAD, C_BG, mw / 2);
    if (g_status[0]) px_text(mx + mw / 2, fp + 2, g_status, fp * 9 / 10, 0, C_RED, C_BG, mw / 2 - fp);
    else if (gw_live()) {
        /* v0.9.15.3: a green dot -- messages arrive by themselves */
        int lw = px_text_w("Live", fp * 9 / 10, 0);
        px_round(W - fp - lw - fp, fp + 2 + px_text_h(fp * 9 / 10, 0) / 2 - 4, 8, 8, 4, 0x23a55au, C_BG);
        px_text(W - fp - lw, fp + 2, "Live", fp * 9 / 10, 0, C_MUTED, C_BG, 0);
    } else {
        const char *t = g_gw_note[0] ? g_gw_note : "F5 refresh";
        int tw0 = px_text_w(t, fp * 9 / 10, 0); if (tw0 > mw / 2) tw0 = mw / 2;
        px_text(W - fp - tw0, fp + 2, t, fp * 9 / 10, 0, C_MUTED, C_BG, mw / 2);
    }
    px_fill(mx, fp * 3, mw, 1, C_RAIL);
    int fh = lh + fp, fy = H - fh - fp;
    int typing = g_typ_until && !strcmp(g_typ_ch, g_csel);
    int top = fp * 3 + fp / 2, bottom = fy - fp / 2 - (typing ? lh - fp / 2 : 0);
    int tw = mw - fp * 3;
    /* from the newest up; g_scroll lines above the bottom */
    int cy = bottom + g_scroll * lh;
    px_canvas_clip(mx, top, W, bottom);
    for (int i = g_nm - 1; i >= 0 && cy > top; i--) {
        dmsg_t *m = &g_m[i];
        if (m->wrap_w != tw) { m->nl = wrap(m->text, tw, fp, 0, 0, 0, lh, 0); m->wrap_w = tw; }
        int need = (m->nl + 1) * lh + fp / 2;
        cy -= need;
        if (cy > bottom) continue;
        uint32_t ac = m->mine ? C_BLURP : 0xe8a87cu;
        int aw = px_text(mx + fp, cy, m->author, fp, 1, ac, C_BG, tw / 2);
        int tmw = px_text(mx + fp + aw + fp, cy + 2, m->time, fp * 4 / 5, 0, C_MUTED, C_BG, 0);
        if (m->edited) px_text(mx + fp + aw + fp + tmw + fp / 2, cy + 2, "(edited)", fp * 4 / 5, 0, C_MUTED, C_BG, 0);
        wrap(m->text, tw, fp, 1, mx + fp, cy + lh, lh, C_TEXT);
    }
    px_canvas_clip(0, 0, W, H);
    if (!g_nm) px_text(mx + fp, top + fp, g_csel[0] ? "No messages here yet." : home ? "Pick a friend to talk to." : "", fp, 0, C_MUTED, C_BG, 0);
    /* v0.9.15.3: who is typing, in the gap above the field */
    if (typing) {
        static char tl[80]; cpy(tl, g_typ_name, 40); strcat(tl, " is typing...");
        px_text(mx + fp, fy - lh + fp / 4, tl, fp * 4 / 5, 1, C_TEXT, C_BG, mw - fp * 2);
    }
    /* the field */
    prect_t fr = { mx + fp, fy, mw - fp * 2, fh };
    if (in && in->pressed) *focus = pxui_hit(fr, in) || *focus;
    px_round(fr.x, fr.y, fr.w, fr.h, 8, C_FIELD, C_BG);
    int ty = fr.y + (fr.h - px_text_h(fp, 0)) / 2;
    if (!input[0]) {
        char hint[64]; strcpy(hint, home ? "Message @" : "Message #"); strncat(hint, cname, 40);
        px_text(fr.x + fp, ty, hint, fp, 0, C_MUTED, C_FIELD, fr.w - fp * 2);
        px_fill(fr.x + fp - 2, ty, 2, px_text_h(fp, 0), C_TEXT);
    } else {
        const char *s = input;
        while (*s && px_text_w(s, fp, 0) > fr.w - fp * 3) s++;
        int w = px_text(fr.x + fp, ty, s, fp, 0, C_TEXT, C_FIELD, 0);
        px_fill(fr.x + fp + w + 1, ty, 2, px_text_h(fp, 0), C_TEXT);
    }
    (void)sent;
}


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

static int fetch_all(void)
{
    if (load_guilds() < 0) return -1;
    load_channels();
    load_messages();
    cfg_store();
    return 0;
}

/* one frame on screen with "what" in the status, before something slow */
static void busy(const char *what, char *input, int *focus)
{
    cpy(g_status, what, sizeof g_status);
    if (pxui_begin()) { draw_all(input, focus, 0, 0); pxui_present(); pxui_end(); }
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
    if (!g_buf || !g_m) { toast_error("Discord: not enough memory"); return; }
    g_status[0] = 0;
    cfg_load();
    static char input[512]; input[0] = 0;
    int focus = 1;
    /* v0.9.15.2: with no token, straight to the QR code; T or the button
       switch between it and the token screen */
    int want_qr = !g_tok[0], need_ui = !g_tok[0];
    for (;;) {
        if (need_ui) {
            int r = want_qr ? qr_login() : ask_token();
            if (r == 2) { want_qr = !want_qr; continue; }
            if (r == 0) { if (want_qr) { want_qr = 0; continue; } return; }
        }
        busy("Connecting...", input, &focus);
        if (fetch_all() == 0) break;
        gw_stop();
        /* a refused token goes back to the sign-in screen; anything else
           (no network) can be tried again from there too */
        need_ui = 1; want_qr = 0;
    }
    /* v0.9.15.3: live from here on, when Discord lets us */
    if (g_gws == GW_OFF || g_gws == GW_DEAD) { busy("Going live...", input, &focus); g_status[0] = 0; gw_start(); }
    pxui_take_wheel(1);
    pxui_in_t in; memset(&in, 0, sizeof in);
    uint32_t last = get_ticks(), idle_since = get_ticks();
    int lmx = -1, lmy = -1;
    for (;;) {
        if (!pxui_begin()) break;
        /* clicks on servers and channels */
        if (in.pressed)
            for (int i = 0; i < g_nhits; i++)
                if (pxui_hit(g_hits[i].r, &in)) {
                    const char *gid = g_hits[i].kind == 1 ? (g_hits[i].idx < 0 ? HOME : g_g[g_hits[i].idx].id) : "";
                    if (g_hits[i].kind == 3) {
                        pxui_end(); busy("Opening the chat...", input, &focus);
                        if (open_dm(g_f[g_hits[i].idx].id) == 0) { g_scroll = 0; load_messages(); cfg_store(); }
                        last = get_ticks();
                        pxui_begin();
                    } else if (g_hits[i].kind == 1 && strcmp(gid, g_gsel)) {
                        cpy(g_gsel, gid, sizeof g_gsel);
                        g_csel[0] = 0; g_nm = 0; g_scroll = 0;
                        pxui_end(); busy("Loading channels...", input, &focus);
                        load_channels(); load_messages(); cfg_store(); last = get_ticks();
                        pxui_begin();
                    } else if (g_hits[i].kind == 2 && strcmp(g_c[g_hits[i].idx].id, g_csel)) {
                        cpy(g_csel, g_c[g_hits[i].idx].id, sizeof g_csel);
                        g_scroll = 0;
                        pxui_end(); busy("Loading messages...", input, &focus);
                        load_messages(); cfg_store(); last = get_ticks();
                        pxui_begin();
                    }
                    break;
                }
        /* typing */
        int k = in.key;
        if (k == '\b') { int n = (int)strlen(input); if (n) input[n - 1] = 0; }
        else if (k >= 32 && k < 127) { int n = (int)strlen(input); if (n < (int)sizeof input - 1) { input[n] = (char)k; input[n + 1] = 0; } }
        if (in.wheel) { g_scroll += in.wheel * 3; if (g_scroll < 0) g_scroll = 0; }
        if (k == KEY_PGUP) g_scroll += 10;
        if (k == KEY_PGDN) { g_scroll -= 10; if (g_scroll < 0) g_scroll = 0; }
        if (k == KEY_END) g_scroll = 0;
        if (g_scroll > MAXM * 8) g_scroll = MAXM * 8;
        draw_all(input, &focus, &in, 0);
        pxui_present();
        pxui_end();
        if ((k == '\n' || k == '\r') && input[0] && g_csel[0]) {
            busy("Sending...", input, &focus);
            if (send_msg(input) == 0) { input[0] = 0; g_status[0] = 0; if (!gw_live()) load_messages(); g_scroll = 0; }
            last = get_ticks();
            memset(&in, 0, sizeof in);
            continue;
        }
        if (k == KEY_F5) { busy("Refreshing...", input, &focus); fetch_all(); last = get_ticks(); memset(&in, 0, sizeof in); continue; }
        if (k == KEY_F2) {
            g_status[0] = 0;
            int r = ask_token();
            if (r == 2) r = qr_login();
            if (r == 1) { gw_stop(); busy("Connecting...", input, &focus); if (fetch_all() == 0) gw_start(); last = get_ticks(); }
            else if (g_gws != GW_OFF && !ws_is_open()) gw_start();     /* the QR screen used the WebSocket */
            memset(&in, 0, sizeof in);
            continue;
        }
        if (k == 0x1B) break;
        /* wait for something to do; every 20 s with nothing typed, ask again */
        for (;;) {
            pxui_poll(&in);
            if (in.key >= 0 || in.pressed || in.released || in.wheel || in.right) { idle_since = get_ticks(); break; }
            if (in.in && (in.mx != lmx || in.my != lmy)) { lmx = in.mx; lmy = in.my; break; }   /* hover */
            if (gw_tick()) { memset(&in, 0, sizeof in); in.key = -1; break; }
            /* without the gateway: ask again every 20 s */
            if (!gw_live() && !input[0] && g_csel[0] && get_ticks() - last >= 2000u && get_ticks() - idle_since >= 300u) {
                last = get_ticks();
                load_messages();
                memset(&in, 0, sizeof in); in.key = -1;
                break;
            }
            kpoll_sleep_ms(8);
        }
    }
    gw_stop();
    pxui_take_wheel(0);
}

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
 * WHAT IT IS NOT (yet)
 *   No gateway (the websocket that pushes new messages): it asks again
 *   every 20 s, after sending, and on F5. No images, voice or DMs.
 *
 * DISCORD.CFG keeps token=, guild=, channel= and, for testing against a
 * local stand-in, api= (http://host:port/api/v10).
 */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/pxui.h"
#include "../include/wm.h"
#include "../include/keys.h"
#include "../include/http.h"
#include "../include/rtc.h"
#include "../include/toast.h"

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
typedef struct { char id[24], author[40], time[6]; char text[TEXT_MAX]; int mine, wrap_w, nl; } dmsg_t;

static char     g_tok[96], g_api[128] = "https://discord.com/api/v10";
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
    if (g_user) H("User-Agent: HavenDOS/0.9.15.1\r\n");
    else H("User-Agent: DiscordBot (https://techhavenstudios.com, 0.9.15.1) HavenDOS\r\n");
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
    m->mine = g_me[0] && !strcmp(aid, g_me);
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
    return 0;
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

static int g_scroll;            /* lines up from the bottom */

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
        prect_t r = { rail + fp / 2, y, side - fp, lh };
        int hov = pxui_hit(r, in);
        if (on || hov) px_round(r.x, r.y, r.w, r.h, 4, on ? C_SEL : 0x35373cu, C_SIDE);
        uint32_t bgc = on ? C_SEL : hov ? 0x35373cu : C_SIDE;
        const char *mark = home ? "@" : "#";
        px_text(r.x + fp / 2, y + (lh - px_text_h(fp, 0)) / 2, mark, fp, 0, C_MUTED, bgc, 0);
        px_text(r.x + fp / 2 + px_text_w("# ", fp, 0), y + (lh - px_text_h(fp, 0)) / 2, g_c[i].name, fp, on, on ? C_HEAD : C_MUTED, bgc, r.w - fp * 2);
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
            px_round(r.x + fp / 2, y + lh / 2 - 4, 8, 8, 4, C_SEL, bgc);     /* not presence: that needs the gateway */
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
    else px_text(W - fp - px_text_w("F5 refresh", fp * 9 / 10, 0), fp + 2, "F5 refresh", fp * 9 / 10, 0, C_MUTED, C_BG, 0);
    px_fill(mx, fp * 3, mw, 1, C_RAIL);
    int fh = lh + fp, fy = H - fh - fp;
    int top = fp * 3 + fp / 2, bottom = fy - fp / 2;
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
        px_text(mx + fp + aw + fp, cy + 2, m->time, fp * 4 / 5, 0, C_MUTED, C_BG, 0);
        wrap(m->text, tw, fp, 1, mx + fp, cy + lh, lh, C_TEXT);
    }
    px_canvas_clip(0, 0, W, H);
    if (!g_nm) px_text(mx + fp, top + fp, g_csel[0] ? "No messages here yet." : home ? "Pick a friend to talk to." : "", fp, 0, C_MUTED, C_BG, 0);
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
            "Type a token below (or save it as DISCORD.TXT) and press Enter.",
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
            px_text(x, y, help[i], fp, help[i][0] >= 'A' && help[i][0] <= 'Z' && help[i][1] >= 'A' && help[i][1] <= 'Z', i == 4 || i == 5 ? 0xf0b232u : C_TEXT, C_BG, w);
        y += fp;
        if (g_status[0]) { px_text(x, y, g_status, fp, 0, C_RED, C_BG, w); }
        y += lh + fp / 2;
        prect_t fr = { x, y, w, lh + fp };
        int enter = pxui_textfield(fr, t, sizeof t, &focus, "Bot token", &in);
        prect_t br = { x, y + lh + fp * 2, fp * 8, lh + fp / 2 };
        int ok = pxui_button(br, "Sign in", 1, t[0] != 0, &in);
        pxui_present();
        pxui_end();
        if ((enter || ok) && t[0]) { trim(t); cpy(g_tok, t, sizeof g_tok); return 1; }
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
    for (;;) {
        if (!g_tok[0] && !ask_token()) return;
        busy("Connecting...", input, &focus);
        if (fetch_all() == 0) break;
        /* a refused token goes back to the token screen; anything else
           (no network) can be tried again from there too */
        if (!ask_token()) return;
    }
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
            if (send_msg(input) == 0) { input[0] = 0; g_status[0] = 0; load_messages(); g_scroll = 0; }
            last = get_ticks();
            memset(&in, 0, sizeof in);
            continue;
        }
        if (k == KEY_F5) { busy("Refreshing...", input, &focus); fetch_all(); last = get_ticks(); memset(&in, 0, sizeof in); continue; }
        if (k == KEY_F2) {
            g_status[0] = 0;
            if (ask_token()) { busy("Connecting...", input, &focus); fetch_all(); last = get_ticks(); }
            memset(&in, 0, sizeof in);
            continue;
        }
        if (k == 0x1B) break;
        /* wait for something to do; every 20 s with nothing typed, ask again */
        for (;;) {
            pxui_poll(&in);
            if (in.key >= 0 || in.pressed || in.released || in.wheel || in.right) { idle_since = get_ticks(); break; }
            if (in.in && (in.mx != lmx || in.my != lmy)) { lmx = in.mx; lmy = in.my; break; }   /* hover */
            if (!input[0] && g_csel[0] && get_ticks() - last >= 2000u && get_ticks() - idle_since >= 300u) {
                last = get_ticks();
                load_messages();
                memset(&in, 0, sizeof in); in.key = -1;
                break;
            }
            kpoll_sleep_ms(8);
        }
    }
    pxui_take_wheel(0);
}

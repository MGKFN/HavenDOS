/* ════════════════════════════════════════════════════════════════════
   shell/radio.c -- internet radio, v0.9.18.9.

   Kyan, 20 Dec: "I want a way to use Spotify or smth". Spotify itself
   cannot play here: its music is DRM-protected (Widevine) and its Web
   API only remote-controls another Spotify app, for Premium accounts.
   What can: the tens of thousands of stations that send plain MP3 over
   HTTP. This finds them and plays them.

   THE DIRECTORY is radio-browser.info, a free, open community list of
   stations with a JSON API and no key. One search -- by genre (its
   "tags"), by name, or by country -- asks only for MP3 stations that
   its checker last found working, most-listened first.

   THE STREAM: http_stream_open() (net/http.c) connects and reads the
   headers, blocking for a second or two -- the Music app says
   "Connecting". Then the "radio" kpoll client takes whatever has
   arrived every 20 ms and hands it to the player (shell/player.c),
   which decodes it as the mixer asks. The song titles stations send
   (ICY metadata) become the title and artist in Music.

   The connection follows the player: when the player starts something
   else, or stops, player_radio_id() changes and the next run hangs up.
   ════════════════════════════════════════════════════════════════════ */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/http.h"
#include "../include/player.h"
#include "../include/sound.h"
#include "../include/radio.h"
#include "../include/klog.h"

extern void *kmalloc(size_t);
extern void  kfree(void *);
extern int   kpoll_register(const char *name, uint32_t interval_ms, void (*fn)(void));
extern int   net_is_up(void) __attribute__((weak));
extern int   vfs_read(const char *name, char *buf, uint32_t bufsz);
extern int   vfs_write(const char *name, const char *data, uint32_t size);
extern int   vfs_mkdir(const char *p);
extern const char *current_username(void);

/* ── the stations found ──────────────────────────────────────────── */
static radio_station_t g_st[RADIO_MAX];
static int  g_n;
static char g_err[96];

int radio_count(void) { return g_n; }
const radio_station_t *radio_get(int i) { return (i >= 0 && i < g_n) ? &g_st[i] : 0; }
const char *radio_error(void) { return g_err; }

/* ── a very small JSON reader: the fields of each object in an array ── */
static int hexv(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* A letter with an accent, as the letter without it: the console's
   fonts are ASCII. Latin-1 Supplement only; anything else is '?'. */
static char plain(uint32_t u)
{
    if (u < 0x80) return (char)u;
    static const char *const l1 =
        "AAAAAAACEEEEIIII" "DNOOOOOxOUUUUYTs" "aaaaaaaceeeeiiii" "dnooooo/ouuuuyty";
    if (u >= 0xC0 && u <= 0xFF) return l1[u - 0xC0];
    return '?';
}

/* the string value of "key" inside [o, e), into out; 1 if found */
int radio_json_str(const char *o, const char *e, const char *key, char *out, int cap)
{
    int kl = (int)strlen(key);
    out[0] = 0;
    for (const char *p = o; p + kl + 3 < e; p++) {
        if (p[0] != '"' || strncmp(p + 1, key, (size_t)kl) || p[kl + 1] != '"') continue;
        const char *q = p + kl + 2;
        while (q < e && (*q == ' ' || *q == ':')) q++;
        if (q >= e) return 0;
        if (*q != '"') {                      /* a number, true, null */
            int k = 0;
            while (q < e && *q != ',' && *q != '}' && *q != ' ' && k < cap - 1) out[k++] = *q++;
            out[k] = 0;
            if (!strcmp(out, "null")) out[0] = 0;
            return 1;
        }
        q++;
        int k = 0;
        while (q < e && *q != '"') {
            uint32_t c = (uint8_t)*q++;
            if (c == '\\' && q < e) {
                char x = *q++;
                if (x == 'n' || x == 't' || x == 'r') c = ' ';
                else if (x == 'u' && q + 4 <= e) {
                    c = 0;
                    for (int i = 0; i < 4; i++) { int h = hexv(q[i]); c = c * 16u + (uint32_t)(h < 0 ? 0 : h); }
                    q += 4;
                    if (c >= 0xD800 && c < 0xE000) { if (q + 6 <= e && q[0] == '\\' && q[1] == 'u') q += 6; c = '?'; }
                } else c = (uint8_t)x;
            } else if (c >= 0xC0 && c < 0xE0 && q < e) {          /* UTF-8, two bytes */
                c = ((c & 0x1Fu) << 6) | ((uint8_t)*q++ & 0x3Fu);
            } else if (c >= 0xE0) {                               /* three or four: skip */
                int more = c >= 0xF0 ? 3 : 2;
                while (more-- && q < e) q++;
                c = '?';
            }
            if (k < cap - 1) out[k++] = plain(c);
        }
        out[k] = 0;
        /* trim */
        while (k > 0 && out[k - 1] == ' ') out[--k] = 0;
        int s = 0; while (out[s] == ' ') s++;
        if (s) memmove(out, out + s, (size_t)(k - s + 1));
        return 1;
    }
    return 0;
}

static int ends_with_ci(const char *s, const char *suf)
{
    int a = (int)strlen(s), b = (int)strlen(suf);
    if (a < b) return 0;
    for (int i = 0; i < b; i++) {
        char x = s[a - b + i], y = suf[i];
        if (x >= 'A' && x <= 'Z') x += 32;
        if (x != y) return 0;
    }
    return 1;
}

/* the stations in a radio-browser answer; how many */
int radio_parse(const char *js, int len)
{
    g_n = 0;
    const char *e = js + len, *p = js;
    while (p < e && *p != '[') p++;
    while (p < e && g_n < RADIO_MAX) {
        while (p < e && *p != '{' && *p != ']') p++;
        if (p >= e || *p == ']') break;
        /* the object's end: braces outside strings */
        const char *o = p; int depth = 0, instr = 0;
        for (; p < e; p++) {
            if (instr) { if (*p == '\\') p++; else if (*p == '"') instr = 0; continue; }
            if (*p == '"') instr = 1;
            else if (*p == '{') depth++;
            else if (*p == '}' && --depth == 0) { p++; break; }
        }
        radio_station_t *s = &g_st[g_n];
        char codec[16], br[12], cc[8], tags[96];
        radio_json_str(o, p, "name", s->name, sizeof s->name);
        radio_json_str(o, p, "url_resolved", s->url, sizeof s->url);
        if (!s->url[0]) radio_json_str(o, p, "url", s->url, sizeof s->url);
        radio_json_str(o, p, "codec", codec, sizeof codec);
        radio_json_str(o, p, "bitrate", br, sizeof br);
        radio_json_str(o, p, "countrycode", cc, sizeof cc);
        radio_json_str(o, p, "tags", tags, sizeof tags);
        if (!s->name[0] || strncmp(s->url, "http", 4)) continue;
        if (codec[0] && strcmp(codec, "MP3")) continue;          /* only what HavenDOS decodes */
        if (ends_with_ci(s->url, ".m3u8") || ends_with_ci(s->url, ".m3u")
            || ends_with_ci(s->url, ".pls") || ends_with_ci(s->url, ".aac")) continue;
        /* a station listed twice (the same name) once */
        int dup = 0;
        for (int i = 0; i < g_n; i++) if (!strcmp(g_st[i].name, s->name)) { dup = 1; break; }
        if (dup) continue;
        s->kbps = 0;
        for (const char *q = br; *q >= '0' && *q <= '9'; q++) s->kbps = s->kbps * 10 + (*q - '0');
        /* the line under the name: country, bit rate, the first tags */
        s->info[0] = 0;
        if (cc[0]) { strncat(s->info, cc, 4); strcat(s->info, "  "); }
        if (s->kbps) { char n[12]; utoa((uint32_t)s->kbps, n, 10); strcat(s->info, n); strcat(s->info, " kb/s  "); }
        { int k = (int)strlen(s->info), c = 0;
          for (const char *q = tags; *q && k < (int)sizeof s->info - 2; q++) {
              if (*q == ',') { if (++c == 3) break; s->info[k++] = ','; s->info[k++] = ' '; continue; }
              s->info[k++] = *q;
          }
          s->info[k] = 0; }
        g_n++;
    }
    return g_n;
}

/* ── the search ──────────────────────────────────────────────────── */
static void url_enc(const char *in, char *out, int cap)
{
    static const char hx[] = "0123456789ABCDEF";
    int k = 0;
    for (; *in && k < cap - 4; in++) {
        char c = *in;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')
            out[k++] = c;
        else if (c == ' ') { out[k++] = '%'; out[k++] = '2'; out[k++] = '0'; }
        else { out[k++] = '%'; out[k++] = hx[(uint8_t)c >> 4]; out[k++] = hx[c & 15]; }
    }
    out[k] = 0;
}

/* radio-browser has several servers and asks clients not to count on
   any one: all.api.radio-browser.info is a DNS name for all of them,
   and the named ones follow in case it answers with one that is down.
   If even all.api does not resolve, there is no internet (or no DNS):
   that is said at once instead of after five more tries. */
static const char *const g_mirrors[] = {
    "all.api.radio-browser.info", "de2.api.radio-browser.info",
    "fi1.api.radio-browser.info", "de1.api.radio-browser.info",
    "nl1.api.radio-browser.info", "at1.api.radio-browser.info",
};

/* ── v0.9.21.3: the favourites ────────────────────────────────────────
   HOME/<name>/RADIO.TXT: a station a line, its name, address, kb/s and
   info with tabs between. They are kept here and not in the Music app, so
   that an app in ring 3 can only ask for a station it was given, never
   for an address of its own. */
#define FAV_LINE (sizeof(radio_station_t) + 16)
static radio_station_t g_fav[RADIO_MAX];

static void fav_path(char *p)
{
    const char *u = current_username();
    strcpy(p, "HOME/"); strncat(p, u && u[0] ? u : "guest", 38);
    vfs_mkdir(p);
    strcat(p, "/RADIO.TXT");
}
/* a field of a line, up to the tab; what follows it */
static const char *fav_field(const char *s, char *out, int cap)
{
    int k = 0;
    for (; *s && *s != '\t' && *s != '\n'; s++) if ((unsigned char)*s >= 32 && k < cap - 1) out[k++] = *s;
    out[k] = 0;
    return *s == '\t' ? s + 1 : s;
}
static int fav_load(void)
{
    char p[64]; int n = 0;
    const uint32_t cap = RADIO_MAX * FAV_LINE;
    char *b = (char *)kmalloc(cap + 1);
    if (!b) return 0;
    fav_path(p);
    int got = vfs_read(p, b, cap);
    b[got > 0 ? got : 0] = 0;
    for (const char *s = b; *s && n < RADIO_MAX; ) {
        radio_station_t *f = &g_fav[n];
        char kb[8];
        memset(f, 0, sizeof *f);
        s = fav_field(s, f->name, sizeof f->name);
        s = fav_field(s, f->url, sizeof f->url);
        s = fav_field(s, kb, sizeof kb);
        s = fav_field(s, f->info, sizeof f->info);
        while (*s && *s != '\n') s++;
        if (*s) s++;
        for (const char *d = kb; *d >= '0' && *d <= '9'; d++) f->kbps = f->kbps * 10 + (*d - '0');
        f->fav = 1;
        if (f->name[0] && !strncmp(f->url, "http", 4)) n++;
    }
    kfree(b);
    return n;
}
static int fav_save(int n)
{
    char p[64]; int k = 0;
    const int cap = (int)(RADIO_MAX * FAV_LINE);
    char *b = (char *)kmalloc((size_t)cap + 1);
    if (!b) return -1;
    b[0] = 0;
    for (int i = 0; i < n; i++) {
        klog_snprintf(b + k, (uint32_t)(cap - k), "%s\t%s\t%d\t%s\n", g_fav[i].name, g_fav[i].url, g_fav[i].kbps, g_fav[i].info);
        k += (int)strlen(b + k);
    }
    fav_path(p);
    int r = vfs_write(p, b, (uint32_t)k);
    kfree(b);
    return r;
}
static int fav_find(int n, const char *url)
{
    for (int i = 0; i < n; i++) if (!strcmp(g_fav[i].url, url)) return i;
    return -1;
}
/* which of the stations in the list are favourites */
static void fav_mark(void)
{
    int n = fav_load();
    for (int i = 0; i < g_n; i++) g_st[i].fav = fav_find(n, g_st[i].url) >= 0;
}
int radio_fav(int i)
{
    g_err[0] = 0;
    if (i < 0 || i >= g_n) { strcpy(g_err, "no such station"); return -1; }
    int n = fav_load(), at = fav_find(n, g_st[i].url), on = at < 0;
    if (on) {
        if (n >= RADIO_MAX) { klog_snprintf(g_err, sizeof g_err, "%d favourites is the most there can be", RADIO_MAX); return -1; }
        g_fav[n++] = g_st[i];
    } else {
        for (int k = at; k < n - 1; k++) g_fav[k] = g_fav[k + 1];
        n--;
    }
    if (fav_save(n) < 0) { strcpy(g_err, "it could not be written to the disk"); return -1; }
    g_st[i].fav = on;
    return on;
}

int radio_search(int kind, const char *what)
{
    static const char *const field[] = { "tag", "name", "countrycode" };
    if (kind == RADIO_FAVS) {
        g_err[0] = 0;
        g_n = fav_load();
        memcpy(g_st, g_fav, sizeof g_st);
        return g_n;
    }
    if (kind < 0 || kind > 2) kind = 0;
    g_err[0] = 0;
    char q[96];
    if (kind == 2) {                                    /* a country code is upper case */
        int k = 0;
        for (; what[k] && k < 2; k++) q[k] = (char)(what[k] >= 'a' && what[k] <= 'z' ? what[k] - 32 : what[k]);
        q[k] = 0;
    } else {
        char lo[64]; int k = 0;
        for (; what[k] && k < 63; k++) lo[k] = (char)(kind == 0 && what[k] >= 'A' && what[k] <= 'Z' ? what[k] + 32 : what[k]);
        lo[k] = 0;
        url_enc(lo, q, sizeof q);
    }
    const int cap = 400 * 1024;
    uint8_t *buf = (uint8_t *)kmalloc((size_t)cap + 1);
    if (!buf) { strcpy(g_err, "not enough memory"); return -1; }
    int got = -1;
    for (int m = 0; m < (int)(sizeof g_mirrors / sizeof g_mirrors[0]); m++) {
        char url[320];
        strcpy(url, "https://"); strcat(url, g_mirrors[m]);
        strcat(url, "/json/stations/search?"); strcat(url, field[kind]); strcat(url, "=");
        strcat(url, q);
        strcat(url, "&codec=MP3&hidebroken=true&order=clickcount&reverse=true&limit=80");
        http_resp_t r; memset(&r, 0, sizeof r);
        r.body = buf; r.body_max = cap; r.follow_redirect = 1;
        int st = http_get(url, &r);
        if (st == 200 && r.body_len > 0) { got = r.body_len; break; }
        if (st < 0) klog_snprintf(g_err, sizeof g_err, "the station list: %s", http_strerror(st));
        else klog_snprintf(g_err, sizeof g_err, "the station list answered %d", st);
        klog(KLOG_WARN, "radio: %s: %s", g_mirrors[m], g_err);
        if (m == 0 && st == HTTP_ERR_DNS) {
            strcpy(g_err, "no internet: radio-browser.info could not be looked up (is Wi-Fi on?)");
            break;
        }
    }
    int n = -1;
    if (got > 0) {
        buf[got] = 0;
        n = radio_parse((const char *)buf, got);
        fav_mark();
        g_err[0] = 0;
        if (!n) strcpy(g_err, "no MP3 stations found for that");
        klog(KLOG_INFO, "radio: %s=%s: %d stations", field[kind], q, n);
    }
    kfree(buf);
    return n;
}

/* ── playing ─────────────────────────────────────────────────────── */
static http_stream_t g_hs = { .fd = -1 };
static int  g_id;                     /* the player's radio id we feed  */
static uint32_t g_titles_seen;
static int  g_kpoll;

static void hang_up(void)
{
    if (g_hs.fd >= 0) { http_stream_close(&g_hs); klog(KLOG_INFO, "radio: hung up"); }
    g_id = 0;
}

/* the "radio" kpoll client: what has arrived, to the player */
static void radio_work(void)
{
    if (g_hs.fd < 0) return;
    if (player_radio_id() != g_id) { hang_up(); return; }
    static uint8_t b[4096];
    /* at most 64 KB a run: a burst after a stall does not hold the desktop */
    for (int i = 0; i < 16; i++) {
        int n = http_stream_read(&g_hs, b, sizeof b);
        if (n < 0) {
            klog(KLOG_INFO, "radio: the station closed the connection after %u KB", g_hs.bytes / 1024u);
            player_radio_end();
            http_stream_close(&g_hs);
            break;
        }
        if (n == 0) break;
        if (player_radio_feed(b, (uint32_t)n) == -2) {
            klog(KLOG_WARN, "radio: no MP3 in the first 256 KB -- %s", g_hs.ctype);
            player_stop();
            hang_up();
            return;
        }
    }
    if (g_hs.title_changes != g_titles_seen) {
        g_titles_seen = g_hs.title_changes;
        player_radio_title(g_hs.title);
    }
}

int radio_play_url(const char *name, const char *url)
{
    g_err[0] = 0;
    if (!g_kpoll) {
        g_kpoll = 1;
        kpoll_register("radio", 20, radio_work);   /* kpoll-site-ok: the radio's connection, once, on first use */
    }
    if (!snd_ready()) { strcpy(g_err, "no sound card is working"); return -1; }
    hang_up();
    int id = player_radio_begin(name);
    if (id < 0) { strcpy(g_err, player_error()); return -1; }
    klog(KLOG_INFO, "radio: %s -> %s", name, url);
    int st = http_stream_open(url, &g_hs);
    if (st != 200) {
        if (st < 0) klog_snprintf(g_err, sizeof g_err, "%s", http_strerror(st));
        else klog_snprintf(g_err, sizeof g_err, "the station answered %d", st);
        klog(KLOG_WARN, "radio: %s: %s", name, g_err);
        player_stop();
        return -1;
    }
    /* AAC, Ogg, HLS: said now, not after 256 KB of trying */
    if (strstr(g_hs.ctype, "aac") || strstr(g_hs.ctype, "ogg") || strstr(g_hs.ctype, "opus")
        || strstr(g_hs.ctype, "mpegurl") || strstr(g_hs.ctype, "text/")) {
        klog_snprintf(g_err, sizeof g_err, "this station sends %s, not MP3", g_hs.ctype);
        http_stream_close(&g_hs);
        player_stop();
        return -1;
    }
    g_id = id;
    g_titles_seen = 0;
    if (g_hs.name[0] && !name[0]) player_radio_title("");
    klog(KLOG_INFO, "radio: connected (%s%s, %d kb/s, metadata every %u bytes)",
         g_hs.ctype[0] ? g_hs.ctype : "no type", g_hs.tls ? ", https" : "", g_hs.kbps, g_hs.metaint);
    return 0;
}

int radio_play(int i)
{
    const radio_station_t *s = radio_get(i);
    if (!s) { strcpy(g_err, "no such station"); return -1; }
    return radio_play_url(s->name, s->url);
}

int radio_connected(void) { return g_hs.fd >= 0 && player_radio_id() == g_id; }
uint32_t radio_bytes(void) { return g_hs.bytes; }
const char *radio_stream_title(void) { return g_hs.title; }

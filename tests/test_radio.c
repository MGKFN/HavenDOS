/* tests/test_radio.c -- the station list (shell/radio.c), v0.9.18.9.

   radio-browser.info answers with a JSON array of stations. The parser
   here is small on purpose; these are the cases it has to get right:
   escapes and \u accents in names, url_resolved over url, AAC and HLS
   stations left out (HavenDOS decodes MP3), a name listed twice once,
   braces and quotes inside strings, the info line under each name. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>

void *kmalloc(size_t n) { return malloc(n); }
void  kfree(void *p) { free(p); }
int   kpoll_register(const char *n, uint32_t i, void (*f)(void)) { (void)n; (void)i; (void)f; return 0; }
void  klog(int l, const char *f, ...) { (void)l; (void)f; }
int   klog_snprintf(char *b, int c, const char *f, ...) { va_list a; va_start(a, f); int r = vsnprintf(b, (size_t)c, f, a); va_end(a); return r; }
void utoa(uint32_t v, char *s, int base) { sprintf(s, base == 16 ? "%x" : "%u", v); }
/* one file, HOME/<who>/RADIO.TXT, which can be refused */
static char g_file[2][40000], g_who[8] = "kyan", g_path[64]; static int g_full;
const char *current_username(void) { return g_who; }
static char *slot(const char *p) { strcpy(g_path, p); return g_file[strstr(p, "gast") != 0]; }
int  vfs_read(const char *p, char *b, uint32_t n) { char *f = slot(p); if (!f[0]) return -1; uint32_t l = (uint32_t)strlen(f); if (l > n) l = n; memcpy(b, f, l); return (int)l; }
int  vfs_write(const char *p, const char *d, uint32_t n) { char *f = slot(p); if (g_full) return -1; memcpy(f, d, n); f[n] = 0; return (int)n; }
int  vfs_mkdir(const char *p) { (void)p; return 0; }
/* what radio.c reaches for, never called by these tests */
#include "../include/http.h"
int  http_get(const char *u, http_resp_t *r) { (void)u; (void)r; return -2; }
const char *http_strerror(int e) { (void)e; return "x"; }
int  http_stream_open(const char *u, http_stream_t *s) { (void)u; (void)s; return -1; }
int  http_stream_read(http_stream_t *s, uint8_t *o, int c) { (void)s; (void)o; (void)c; return -1; }
void http_stream_close(http_stream_t *s) { (void)s; }
int  player_radio_begin(const char *s) { (void)s; return 1; }
int  player_radio_id(void) { return 0; }
int  player_radio_feed(const uint8_t *d, uint32_t n) { (void)d; (void)n; return 0; }
void player_radio_title(const char *t) { (void)t; }
void player_radio_end(void) {}
void player_stop(void) {}
const char *player_error(void) { return ""; }
int  snd_ready(void) { return 1; }

#include "../shell/radio.c"

static int pass, fail;
#define CHECK(c, ...) do { if (c) pass++; else { fail++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const char *J =
"[{\"changeuuid\":\"a\",\"name\":\"  Metal Rock Radio \",\"url\":\"http://x/old\","
"\"url_resolved\":\"http://stream.example:8000/metal\",\"homepage\":\"http://h/{\\\"}\","
"\"tags\":\"metal,heavy metal,rock,hard rock\",\"countrycode\":\"NL\",\"codec\":\"MP3\",\"bitrate\":128},"
"{\"name\":\"AAC Station\",\"url_resolved\":\"http://a/b\",\"codec\":\"AAC\",\"bitrate\":64},"
"{\"name\":\"HLS Station\",\"url_resolved\":\"https://a/live.m3u8\",\"codec\":\"MP3\",\"bitrate\":0},"
"{\"name\":\"Caf\\u00e9 del M\\u00fcsik\",\"url_resolved\":\"https://secure.example/cafe\",\"codec\":\"MP3\",\"bitrate\":192,\"countrycode\":\"DE\",\"tags\":\"\"},"
"{\"name\":\"Metal Rock Radio\",\"url_resolved\":\"http://dup/\",\"codec\":\"MP3\"},"
"{\"name\":\"No Url\",\"url_resolved\":\"\",\"url\":\"\",\"codec\":\"MP3\"},"
"{\"name\":\"Fallback\",\"url\":\"http://only.url/s\",\"codec\":\"MP3\",\"bitrate\":null}]";

int main(void)
{
    int n = radio_parse(J, (int)strlen(J));
    CHECK(n == 3, "three stations kept of seven (%d)", n);
    const radio_station_t *a = radio_get(0), *b = radio_get(1), *c = radio_get(2);
    CHECK(a && !strcmp(a->name, "Metal Rock Radio"), "the name, trimmed (%s)", a ? a->name : "-");
    CHECK(a && !strcmp(a->url, "http://stream.example:8000/metal"), "url_resolved over url (%s)", a ? a->url : "-");
    CHECK(a && a->kbps == 128, "the bit rate");
    CHECK(a && !strcmp(a->info, "NL  128 kb/s  metal, heavy metal, rock"), "the info line (%s)", a ? a->info : "-");
    CHECK(b && !strcmp(b->name, "Cafe del Musik"), "\\u accents as plain letters (%s)", b ? b->name : "-");
    CHECK(b && !strncmp(b->url, "https://", 8), "an https station kept");
    CHECK(c && !strcmp(c->url, "http://only.url/s"), "url when there is no url_resolved");
    CHECK(c && c->kbps == 0, "a null bit rate is 0");
    CHECK(radio_get(3) == 0, "nothing past the end");
    /* UTF-8 straight in the JSON, and an empty answer */
    const char *u = "[{\"name\":\"R\xc3\xa1" "dio \xe2\x98\x85 Star\",\"url_resolved\":\"http://s/\",\"codec\":\"MP3\"}]";
    n = radio_parse(u, (int)strlen(u));
    CHECK(n == 1 && !strcmp(radio_get(0)->name, "Radio ? Star"), "UTF-8 names (%s)", n ? radio_get(0)->name : "-");
    CHECK(radio_parse("[]", 2) == 0, "an empty list");
    CHECK(radio_parse("<html>", 6) == 0, "not JSON at all");
    /* the favourites */
    radio_parse(J, (int)strlen(J));
    CHECK(radio_fav(1) == 1 && radio_fav(0) == 1 && radio_get(0)->fav && radio_get(1)->fav, "two are kept");
    CHECK(!strcmp(g_path, "HOME/kyan/RADIO.TXT"), "in the folder of who is signed in (%s)", g_path);
    CHECK(radio_fav(7) == -1 && radio_fav(-1) == -1, "nothing past the end is kept");
    CHECK(radio_search(RADIO_FAVS, "") == 2 && !strcmp(radio_get(0)->name, "Cafe del Musik") && !strcmp(radio_get(0)->url, "https://secure.example/cafe"), "they come back in the order they were kept");
    CHECK(radio_get(1)->kbps == 128 && !strcmp(radio_get(1)->info, "NL  128 kb/s  metal, heavy metal, rock"), "with their bit rate and info");
    radio_parse(J, (int)strlen(J)); fav_mark();
    CHECK(radio_get(0)->fav && radio_get(1)->fav && !radio_get(2)->fav, "a new list knows which they are");
    strcpy(g_who, "gast");
    CHECK(radio_search(RADIO_FAVS, "") == 0, "somebody else has their own");
    strcpy(g_who, "kyan");
    radio_search(RADIO_FAVS, "");
    CHECK(radio_fav(0) == 0 && radio_count() == 2 && !radio_get(0)->fav, "one is let go, and still there to take back");
    CHECK(radio_search(RADIO_FAVS, "") == 1 && !strcmp(radio_get(0)->name, "Metal Rock Radio"), "the other one stays");
    g_full = 1;
    CHECK(radio_fav(0) == -1 && radio_get(0)->fav && radio_error()[0], "a disk that refuses is said, and nothing changes");
    g_full = 0;
    strcpy(g_file[0], "no address\n\nBad\tftp://x\t1\t\nGood\thttp://g\t64\tinfo\r\nLast\thttp://l");
    CHECK(radio_search(RADIO_FAVS, "") == 2 && !strcmp(radio_get(0)->info, "info") && !strcmp(radio_get(1)->url, "http://l"), "a damaged file: the good lines (%d)", radio_count());
    /* 64 is the most, the longest name, address and info included */
    g_file[0][0] = 0;
    for (int i = 0; i < 65; i++) {
        static char nm[64], ur[256], inf[64];
        memset(nm, 'n', 63); memset(ur, 'u', 255); memcpy(ur, "http://", 7); sprintf(ur + 7, "%d", i); ur[strlen(ur)] = 'u'; memset(inf, 'i', 63);
        g_n = 1; memset(&g_st[0], 0, sizeof g_st[0]); strcpy(g_st[0].name, nm); strcpy(g_st[0].url, ur); strcpy(g_st[0].info, inf); g_st[0].kbps = 320;
        int r = radio_fav(0);
        if (i == 64 || r != 1) CHECK(i == 64 && r == -1, "the 65th is refused, not number %d", i);
    }
    CHECK(radio_search(RADIO_FAVS, "") == 64 && strlen(radio_get(63)->info) == 63 && strlen(radio_get(63)->url) == 255, "and all 64 are whole (%d)", radio_count());
    printf("%d/%d passed\n", pass, pass + fail);
    return fail ? 1 : 0;
}

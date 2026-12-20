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
    printf("%d/%d passed\n", pass, pass + fail);
    return fail ? 1 : 0;
}

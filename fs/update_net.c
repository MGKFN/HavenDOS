/* fs/update_net.c -- v0.9.12: updates straight from the GitHub releases.

   The fourth update source (include/update_src.h), after a USB stick, the
   EFI System Partition and a CD -- and only when none of those has an
   update, so a stick still wins. It needs the network up with an address.

     1. https://api.github.com/repos/MGKFN/HavenDOS/releases?per_page=1
        -- the newest release, pre-releases included (every Beta is one;
        /releases/latest skips them), for its tag.
     2. .../releases/download/<tag>/update.inf -- the manifest, which the
        release workflow signs. Parsed by the same upd_manifest_parse().
     3. .../releases/download/<tag>/havendos.elf -- the kernel, straight
        into the updater's buffer.

   Over HTTPS with the certificate checked (net/tls_bear.c), and the
   manifest's signature checked by fs/update.c like any other source's --
   a download is trusted no more than a stick. */
#include "../include/update_src.h"
#include "../include/http.h"
#include "../include/net.h"
#include "../include/string.h"

#define REPO      "MGKFN/HavenDOS"
/* A TEST build (harness/esp_update.py --online) points these at a server
   on the build machine with include/update_net_test.h, which is never
   committed (.gitignore). */
#if defined(__has_include)
#  if __has_include("../include/update_net_test.h")
#    include "../include/update_net_test.h"
#  endif
#endif
#ifndef API_URL
#define API_URL   "https://api.github.com/repos/" REPO "/releases?per_page=5"
#endif
#ifndef DL_PREFIX
#define DL_PREFIX "https://github.com/" REPO "/releases/download/"
#endif

static char     g_tag[40];
static uint8_t  g_json[160 * 1024];   /* five releases, notes included */
static int      g_last_http;          /* the last status or HTTP_ERR_* */
static int      g_last_len;           /* bytes that last request brought */

static int      g_no_release;         /* the list came, with nothing for us */

/* 0 when GitHub answered and had no release for this system: the caller
   says that rather than "could not be reached: HTTP 200" */
int upd_net_last_error(void) { return g_no_release ? 0 : g_last_http; }
const char *upd_net_tag(void) { return g_tag; }

static int net_probe(void)
{
    return net_ready() && net_get_ip() != 0;
}

/* "tag_name": "v<a version>" -- the HIGHEST version among the newest few.
   Not simply the first: GitHub's list was seen (2 Dec) leaving a release
   out for minutes after it was published, and a release republished later
   would sort above newer ones.

   15 Dec 2026, the 64-bit beta: its releases are tagged "x64-<version>"
   and are GitHub pre-releases. Two lines in one list, and each system
   takes one of them (ver_wants_x64): the 64-bit beta's on the Beta
   channel with a processor that can run it, the ordinary ones otherwise.
   An updater from before this compares "x64-..." as no version at all,
   so it never prefers one over a real release among the five -- that is
   why the prefix is a word and not a suffix on the number. */
extern int ver_cmp(const char *a, const char *b);
static const char *tag_ver(const char *t)
{
    if (t[0] == 'v') return t + 1;
    if (!memcmp(t, "x64-", 4)) return t + 4;
    return t;
}
static int find_tag(const char *j, int n, int want64)
{
    static const char key[] = "\"tag_name\"";
    char cand[sizeof g_tag];
    int found = 0;
    g_tag[0] = 0;
    for (int i = 0; i + 10 < n; i++) {
        if (memcmp(j + i, key, 10) != 0) continue;
        i += 10;
        while (i < n && (j[i] == ' ' || j[i] == ':')) i++;
        if (i >= n || j[i] != '"') continue;
        i++;
        int k = 0, bad = 0;
        while (i < n && j[i] != '"' && k < (int)sizeof cand - 1) {
            char c = j[i++];
            /* a tag is a version: letters, digits, dots and dashes only --
               it goes into a URL */
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
                  (c >= 'A' && c <= 'Z') || c == '.' || c == '-' || c == '_')) { bad = 1; break; }
            cand[k++] = c;
        }
        cand[k] = 0;
        if (bad || k == 0) continue;
        if ((k > 4 && !memcmp(cand, "x64-", 4)) != want64) continue;
        /* compare without the leading "v" or "x64-" */
        if (!found || ver_cmp(tag_ver(cand), tag_ver(g_tag)) > 0) {
            memcpy(g_tag, cand, (size_t)k + 1);
            found = 1;
        }
    }
    return found;
}

static int get(const char *url, uint8_t *buf, int cap, int *len,
               void (*progress)(int, int))
{
    http_resp_t r;
    memset(&r, 0, sizeof r);
    r.body = buf; r.body_max = cap;
    r.follow_redirect = 1;
    r.progress = progress;
    int st = http_get(url, &r);
    g_last_http = st;
    g_last_len = r.body_len;
    if (st != 200) return 0;
    *len = r.body_len;
    return 1;
}

static int net_manifest(upd_manifest_t *m)
{
    char url[256];
    int n = 0;
    g_tag[0] = 0;
    extern int ver_wants_x64(void);
    int want64 = ver_wants_x64();
    g_no_release = 0;
    if (!get(API_URL, g_json, (int)sizeof g_json - 1, &n, 0)) return UPDM_E_READ;
    g_json[n] = 0;
    /* 22 Dec 2026: GitHub's list put the five 32-bit releases of one day
       above every x64- one, so a 64-bit system found no tag at all and said
       "GitHub could not be reached: HTTP 200". A 64-bit system now also
       takes the newest ordinary release's number and asks for x64-<it>
       directly; the list's own x64- tag is the fallback. */
    char t64[sizeof g_tag];
    t64[0] = 0;
    if (want64 && find_tag((const char *)g_json, n, 1)) strcpy(t64, g_tag);
    if (want64 && find_tag((const char *)g_json, n, 0)) {
        const char *v = tag_ver(g_tag);
        if (!t64[0] || ver_cmp(v, tag_ver(t64)) > 0) {
            char direct[sizeof g_tag];
            strcpy(direct, "x64-");
            strncat(direct, v, sizeof direct - 5);
            strcpy(g_tag, direct);
            strcpy(url, DL_PREFIX); strcat(url, g_tag); strcat(url, "/update.inf");
            if (get(url, g_json, (int)sizeof g_json - 1, &n, 0)) {
                g_json[n] = 0;
                return upd_manifest_parse((const char *)g_json, (uint32_t)n, m);
            }
        }
        g_tag[0] = 0;
        if (!t64[0]) {
            /* no 64-bit build of it yet (it is published minutes after) */
            if (g_last_http == 200 || g_last_http == 404) g_no_release = 1;
            return UPDM_E_READ;
        }
        strcpy(g_tag, t64);
    } else if (!want64 && !find_tag((const char *)g_json, n, 0)) {
        g_no_release = 1;
        return UPDM_E_READ;
    } else if (want64 && t64[0]) {
        strcpy(g_tag, t64);
    } else if (want64) {
        g_no_release = 1;
        return UPDM_E_READ;
    }
    strcpy(url, DL_PREFIX); strcat(url, g_tag); strcat(url, "/update.inf");
    if (!get(url, g_json, (int)sizeof g_json - 1, &n, 0)) return UPDM_E_READ;
    g_json[n] = 0;
    return upd_manifest_parse((const char *)g_json, (uint32_t)n, m);
}

static void (*g_prog)(uint32_t, uint32_t);
static void prog_adapt(int cur, int total)
{
    if (g_prog) g_prog((uint32_t)cur, (uint32_t)(total > 0 ? total : cur));
}

static int net_read(const upd_manifest_t *m, uint8_t *buf, uint32_t bufsz,
                    void (*progress)(uint32_t, uint32_t))
{
    char url[256];
    int n = 0;
    if (!g_tag[0] || m->size > bufsz) return 0;
    strcpy(url, DL_PREFIX); strcat(url, g_tag); strcat(url, "/havendos.elf");
    g_prog = progress;
    /* one byte more than the manifest says, so a longer file shows up as
       a size that does not match instead of being cut to fit */
    int ok = get(url, buf, (int)(m->size + 1 <= bufsz ? m->size + 1 : bufsz), &n, prog_adapt);
    g_prog = 0;
    return ok && (uint32_t)n == m->size;
}

static void net_release(void) { }

/* v0.9.12.2: what a failed download got, for the updater to print */
void upd_net_describe(char *out, int cap, uint32_t want)
{
    extern const char *http_strerror(int);
    char n[12];
    out[0] = 0;
    if (g_last_http < 0) {
        strncpy(out, http_strerror(g_last_http), (size_t)cap - 1);
        out[cap - 1] = 0;
        return;
    }
    strcpy(out, "HTTP ");
    utoa((uint32_t)g_last_http, n, 10); strcat(out, n);
    strcat(out, ", ");
    utoa((uint32_t)(g_last_len > 0 ? g_last_len : 0) / 1024u, n, 10); strcat(out, n);
    strcat(out, " of ");
    utoa(want / 1024u, n, 10); strcat(out, n);
    strcat(out, " KB arrived");
    if (http_last_resumes()) {
        strcat(out, " (resumed ");
        utoa((uint32_t)http_last_resumes(), n, 10); strcat(out, n);
        strcat(out, "x)");
    }
}

const upd_source_t UPD_SRC_NET_DESC = {
    UPD_SRC_NET, net_probe, net_manifest, net_read, net_release
};

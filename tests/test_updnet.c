/* tests/test_updnet.c -- which GitHub release the updater picks
   (fs/update_net.c), against made-up answers from GitHub.

   24 Dec 2026: from 0.9.21 there are Betas beside the Stable releases. A
   system on Stable must not see them, one on Beta takes whichever is
   higher, and the architecture does not follow the channel.
   Its subject is version strings: version-literal-file-ok. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static int fails, total;
static void ck(const char *what, int ok)
{
    total++;
    if (!ok) fails++;
    printf("  %s  %s\n", ok ? "PASS" : "FAIL", what);
}

#include "../fs/update_net.c"

/* ── what fs/update.c, kernel/verinfo.c and net/ give it ── */
static int g_64, g_ch = 50;
int ver_wants_x64(void) { return g_64; }
int ver_subscription(void) { return g_ch; }
int net_ready(void) { return 1; }
uint32_t net_get_ip(void) { return 1; }
int http_last_resumes(void) { return 0; }
const char *http_strerror(int e) { (void)e; return "error"; }
void utoa(uint32_t v, char *b, int base) { (void)base; sprintf(b, "%u", (unsigned)v); }
#include "vercmp.inc"  /* the real installed version comparison */
int upd_manifest_parse(const char *t, uint32_t n, upd_manifest_t *m) { (void)t; (void)n; (void)m; return UPDM_OK; }

/* GitHub: the list, "latest", and which tags have an update.inf */
static const char *g_list, *g_latest, *g_have;
static int g_down;
static char g_url[256];
int http_get(const char *url, http_resp_t *r)
{
    const char *b = 0;
    strcpy(g_url, url);
    r->body_len = 0;
    if (g_down) return -2;
    if (!strcmp(url, API_LATEST)) b = g_latest;
    else if (!strcmp(url, API_URL)) b = g_list;
    else {
        char tag[80], want[90];
        const char *p = url + strlen(DL_PREFIX);
        int k = 0;
        while (*p && *p != '/') tag[k++] = *p++;
        tag[k] = 0;
        sprintf(want, " %s ", tag);
        if (strstr(g_have, want)) b = "HAVENDOS-UPDATE 1\n";
    }
    if (!b) return 404;
    r->body_len = (int)strlen(b);
    memcpy(r->body, b, strlen(b));
    return 200;
}

#define T(tag) "{\"tag_name\": \"" tag "\",\"body\":\"about \\\"tag_name\\\": \\\"v9.9.9\\\"\"}"
static const char *pick(int x64, int ch)
{
    upd_manifest_t m;
    g_64 = x64; g_ch = ch;
    return net_manifest(&m) == UPDM_OK ? upd_net_tag() : "-";
}

int main(void)
{
    printf("which release the updater takes from GitHub\n");

    /* only Stable releases */
    g_latest = T("v0.9.20.4");
    g_list = "[" T("v0.9.20.4") "," T("v0.9.20.3") "," T("x64-0.9.20.4") "]";
    g_have = " v0.9.20.4 v0.9.20.3 x64-0.9.20.4 ";
    ck("Stable, 32-bit: the newest", !strcmp(pick(0, 50), "v0.9.20.4"));
    ck("Stable, 64-bit: the same number's x64-", !strcmp(pick(1, 50), "x64-0.9.20.4"));
    ck("Beta with no Beta out: the Stable one", !strcmp(pick(0, 20), "v0.9.20.4"));
    ck("  ... and on 64-bit", !strcmp(pick(1, 20), "x64-0.9.20.4"));

    /* a Beta above it */
    g_list = "[" T("v0.9.21+beta") "," T("x64-0.9.21+beta") "," T("v0.9.20.4") "," T("x64-0.9.20.4") "]";
    g_have = " v0.9.21%2Bbeta x64-0.9.21%2Bbeta v0.9.20.4 x64-0.9.20.4 ";
    ck("a Beta is out: Stable 32-bit does not see it", !strcmp(pick(0, 50), "v0.9.20.4"));
    ck("  ... nor 64-bit", !strcmp(pick(1, 50), "x64-0.9.20.4"));
    ck("  ... Beta 32-bit takes it", !strcmp(pick(0, 20), "v0.9.21+beta"));
    ck("  ... its URL has the plus as %2B", !!strstr(g_url, "/v0.9.21%2Bbeta/update.inf"));
    ck("  ... Beta 64-bit takes the 64-bit one", !strcmp(pick(1, 20), "x64-0.9.21+beta"));

    /* GitHub sorts Betas above everything else */
    g_list = "[" T("v0.9.21.2+beta") "," T("v0.9.21.1+beta") "," T("v0.9.21+beta") ","
             T("x64-0.9.21.2+beta") "," T("x64-0.9.21.1+beta") "]";
    ck("five Betas on top: Stable still finds its own", !strcmp(pick(0, 50), "v0.9.20.4"));
    ck("  ... and on 64-bit", !strcmp(pick(1, 50), "x64-0.9.20.4"));

    /* a Stable release newer than the Beta, and of the same number */
    g_latest = T("v0.9.21.1");
    g_list = "[" T("v0.9.21+beta") "," T("v0.9.21.1") "," T("x64-0.9.21+beta") "," T("x64-0.9.21.1") "]";
    g_have = " v0.9.21.1 x64-0.9.21.1 v0.9.21%2Bbeta x64-0.9.21%2Bbeta ";
    ck("a newer Stable: a Beta system takes that", !strcmp(pick(0, 20), "v0.9.21.1"));
    g_list = "[" T("v0.9.21+beta") "," T("v0.9.21") "," T("x64-0.9.21+beta") "," T("x64-0.9.21") "]";
    g_have = " v0.9.21 x64-0.9.21 v0.9.21%2Bbeta x64-0.9.21%2Bbeta ";
    ck("the same number: Stable before Beta", !strcmp(pick(0, 20), "v0.9.21"));
    ck("  ... and on 64-bit", !strcmp(pick(1, 20), "x64-0.9.21"));

    /* Browser Beta: the previous Stable and Beta share the same number;
       only the next fourth component is a newer update. */
    g_latest = T("v0.9.21.7");
    g_list = "[" T("x64-0.9.21.8+beta") "," T("v0.9.21.8+beta") ","
             T("v0.9.21.7+beta") "," T("x64-0.9.21.7+beta") "," T("v0.9.21.7") "]";
    g_have = " v0.9.21.8%2Bbeta x64-0.9.21.8%2Bbeta v0.9.21.7 x64-0.9.21.7 ";
    ck("Browser Beta 32-bit upgrades from 0.9.21.7",
       !strcmp(pick(0, 20), "v0.9.21.8+beta") && ver_cmp(tag_ver(g_tag), "0.9.21.7") > 0);
    ck("Browser Beta 64-bit upgrades from 0.9.21.7",
       !strcmp(pick(1, 20), "x64-0.9.21.8+beta") && ver_cmp(tag_ver(g_tag), "0.9.21.7") > 0);
    ck("Browser Beta leaves Stable 32-bit on 0.9.21.7", !strcmp(pick(0, 50), "v0.9.21.7"));
    ck("Browser Beta leaves Stable 64-bit on 0.9.21.7", !strcmp(pick(1, 50), "x64-0.9.21.7"));

    /* the 64-bit build comes minutes later */
    g_latest = T("v0.9.20.5");
    g_list = "[" T("v0.9.20.5") "," T("v0.9.20.4") "," T("x64-0.9.20.4") "]";
    g_have = " v0.9.20.5 v0.9.20.4 x64-0.9.20.4 ";
    ck("no x64- of the newest yet: the one before", !strcmp(pick(1, 50), "x64-0.9.20.4"));
    g_list = "[" T("v0.9.20.5") "]"; g_have = " v0.9.20.5 ";
    ck("none at all: nothing", !strcmp(pick(1, 50), "-"));
    ck("  ... said as no release, not as an error", upd_net_last_error() == 0);

    /* odd answers */
    g_latest = 0; g_list = "[" T("v0.9.21+beta") "," T("v0.9.20.4") "]"; g_have = " v0.9.20.4 ";
    ck("no \"latest\": Stable goes by the list", !strcmp(pick(0, 50), "v0.9.20.4"));
    g_list = "[" T("v0.9/../x") "," T("v0.9.21+beta") "]";
    ck("only a Beta and a tag with a slash: nothing", !strcmp(pick(0, 50), "-"));
    g_down = 1;
    ck("no network: an error with its reason", !strcmp(pick(0, 50), "-") && upd_net_last_error() == -2);

    printf("\n%d/%d passed\n", total - fails, total);
    return fails != 0;
}

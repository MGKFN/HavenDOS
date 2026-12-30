#include "network.h"
#include <haven.h>
#include <string.h>
#include <stdio.h>

int hb_fetch(hb_response *r, const char *url, hb_shield *shield, const hb_url *origin) {
    hb_url u, next;
    char current[HB_URL_CAP], resolved[HB_URL_CAP];
    r->length = r->status = 0; r->body[0] = r->type[0] = r->error[0] = r->url[0] = r->title[0] = 0;
    if (!hb_url_parse(url, &u)) { strcpy(r->error, "Invalid web address."); return 0; }
    strcpy(current, u.full);
    for (int hop = 0; hop <= 5; ++hop) {
        if (!hb_url_parse(current, &u)) break;
        if (origin && origin->secure && !u.secure) {
            strcpy(r->error, "Haven Shield blocked insecure content."); return 0;
        }
        const char *reason = hb_block(shield, &u, origin ? origin : &u);
        if (reason) { snprintf(r->error, sizeof r->error, "Haven Shield blocked: %s", reason); return 0; }
        haven_http_info_t info;
        int rc = hv_http_once(u.full, r->body, HB_BODY, &info);
        r->status = rc;
        if (rc == 301 || rc == 302 || rc == 303 || rc == 307 || rc == 308) {
            if (hop == 5 || !hb_url_resolve(&u, info.location, resolved, sizeof resolved) ||
                !hb_url_parse(resolved, &next)) {
                strcpy(r->error, "Invalid or excessive redirects."); return 0;
            }
            if (u.secure && !next.secure) { strcpy(r->error, "Insecure redirect blocked."); return 0; }
            strcpy(current, resolved); continue;
        }
        if (rc != 200 || info.length < 0 || info.length > HB_BODY) {
            if (rc == -4) strcpy(r->error, "Secure connection failed. Check the site certificate and system clock.");
            else if (rc < 0) snprintf(r->error, sizeof r->error, "Request failed or exceeded the size limit (%d).", rc);
            else snprintf(r->error, sizeof r->error, "Website returned HTTP %d.", rc);
            return 0;
        }
        r->length = info.length; r->body[r->length] = 0;
        strcpy(r->url, u.full); strcpy(r->type, info.content_type);
        return 1;
    }
    strcpy(r->error, "Invalid redirect."); return 0;
}

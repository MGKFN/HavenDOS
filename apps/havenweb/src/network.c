#include "network.h"
#include <haven.h>
#include <string.h>
#include <stdio.h>

static int fetch(hb_response *r,const char *url,hb_shield *shield,const hb_url *origin,int same_origin) {
    hb_url u, next;
    char current[HB_URL_CAP], resolved[HB_URL_CAP], location[HB_URL_CAP];
    r->length = r->status = 0; r->body[0] = r->type[0] = r->error[0] = r->url[0] = r->title[0] = 0;
    if (!hb_url_parse(url, &u)) { strcpy(r->error, "Invalid web address."); return 0; }
    strcpy(current, u.full);
    for (int hop = 0; hop <= 5; ++hop) {
        if (!hb_url_parse(current, &u)) break;
        if (same_origin && (!origin || u.secure!=origin->secure || u.port!=origin->port || strcmp(u.host,origin->host))) {
            strcpy(r->error,"Cross-origin script blocked.");return 0;
        }
        if (origin && origin->secure && !u.secure) {
            strcpy(r->error, "Haven Shield blocked insecure content."); return 0;
        }
        const char *reason = hb_block(shield, &u, origin ? origin : &u);
        if (reason) { snprintf(r->error, sizeof r->error, "Haven Shield blocked: %s", reason); return 0; }
        haven_http_info_t info;
        char request_url[HB_URL_CAP];strcpy(request_url,u.full);
        char *fragment=strchr(request_url,'#');if(fragment)*fragment=0;
        int rc = hv_http_once(request_url, r->body, HB_BODY, &info);
        r->status = rc;
        if (rc == 301 || rc == 302 || rc == 303 || rc == 307 || rc == 308) {
            if (hop == 5 || hb_url_escape(info.location, (int)strlen(info.location), location, sizeof location) < 1 ||
                !hb_url_resolve(&u, location, resolved, sizeof resolved) ||
                !hb_url_parse(resolved, &next)) {
                strcpy(r->error, "Invalid or excessive redirects."); return 0;
            }
            if (u.secure && !next.secure) { strcpy(r->error, "Insecure redirect blocked."); return 0; }
            strcpy(current, resolved); continue;
        }
        if (rc != 200 || info.length < 0 || info.length > HB_BODY) {
            if (rc == -2) strcpy(r->error, "The website's host name could not be resolved.");
            else if (rc == -3) strcpy(r->error, "The connection to the website failed.");
            else if (rc == -4) strcpy(r->error, "Secure connection failed. Check the site certificate and system clock.");
            else if (rc == -9) strcpy(r->error, "The request timed out.");
            else if (rc == -8) strcpy(r->error, "Response too large (2 MiB limit) or not enough memory.");
            else if (rc == -6) strcpy(r->error, "The server response was incomplete or unsupported.");
            else if (rc == 403) strcpy(r->error, "HTTP 403: the website refused access.");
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
int hb_fetch(hb_response *r,const char *url,hb_shield *shield,const hb_url *origin) {
    return fetch(r,url,shield,origin,0);
}
int hb_fetch_same_origin(hb_response *r,const char *url,hb_shield *shield,const hb_url *origin) {
    return fetch(r,url,shield,origin,1);
}

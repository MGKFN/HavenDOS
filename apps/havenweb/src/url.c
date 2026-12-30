#include "url.h"
#include <string.h>
#include <stdio.h>

static char lower(char c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int digit(char c) { return c >= '0' && c <= '9'; }
static int alpha(char c) { return lower(c) >= 'a' && lower(c) <= 'z'; }
static int prefix(const char *s, const char *p) {
    while (*p) { if (lower(*s++) != *p++) return 0; }
    return 1;
}
int hb_domain_match(const char *host, const char *domain) {
    size_t h = strlen(host), d = strlen(domain);
    if (!d || d > h || (h > d && host[h-d-1] != '.')) return 0;
    for (size_t i = 0; i < d; ++i) if (lower(host[h-d+i]) != lower(domain[i])) return 0;
    return 1;
}
int hb_url_parse(const char *s, hb_url *u) {
    if (!s || !u || strlen(s) >= HB_URL_CAP) return 0;
    memset(u, 0, sizeof *u);
    int n;
    if (prefix(s, "https://")) { u->secure = 1; u->port = 443; n = 8; }
    else if (prefix(s, "http://")) { u->port = 80; n = 7; }
    else return 0;
    const char *p = s + n;
    int k = 0, label = 0;
    while (*p && *p != '/' && *p != ':' && *p != '?' && *p != '#') {
        char c = lower(*p++);
        if (k >= 127 || !(alpha(c) || digit(c) || c == '-' || c == '.')) return 0;
        if (c == '.') {
            if (!label || u->host[k-1] == '-') return 0;
            label = 0;
        } else {
            if ((!label && c == '-') || ++label > 63) return 0;
        }
        u->host[k++] = c;
    }
    if (!k || !label || u->host[k-1] == '-') return 0;
    if (*p == ':') {
        ++p; int port = 0, digits = 0;
        while (digit(*p)) {
            if (++digits > 5) return 0;
            port = port * 10 + *p++ - '0';
        }
        if (!digits || port < 1 || port > 65535) return 0;
        u->port = port;
    }
    if (*p && *p != '/' && *p != '?' && *p != '#') return 0;
    for (const char *q = p; *q; ++q)
        if ((unsigned char)*q <= 32 || (unsigned char)*q >= 127 || *q == '\\') return 0;
    int used = snprintf(u->full, sizeof u->full, "%s://%s", u->secure ? "https" : "http", u->host);
    if (u->port != (u->secure ? 443 : 80))
        used += snprintf(u->full + used, sizeof u->full - (size_t)used, ":%d", u->port);
    if (*p != '/') u->full[used++] = '/';
    while (*p && *p != '#') {
        if (used >= HB_URL_CAP - 1) return 0;
        u->full[used++] = *p++;
    }
    u->full[used] = 0;
    return 1;
}
int hb_url_resolve(const hb_url *base, const char *ref, char *out, int cap) {
    char tmp[HB_URL_CAP]; hb_url parsed;
    if (!base || !ref || !*ref || !out || cap < 2) return 0;
    if (prefix(ref, "http://") || prefix(ref, "https://")) {
        if (!hb_url_parse(ref, &parsed)) return 0;
    } else {
        const char *authority = strchr(base->full + (base->secure ? 8 : 7), '/');
        if (!authority) return 0;
        int n;
        if (ref[0] == '/' && ref[1] == '/')
            n = snprintf(tmp, sizeof tmp, "%s:%s", base->secure ? "https" : "http", ref);
        else if (*ref == '/')
            n = snprintf(tmp, sizeof tmp, "%.*s%s", (int)(authority-base->full), base->full, ref);
        else if (*ref == '#')
            n = snprintf(tmp, sizeof tmp, "%s", base->full);
        else if (*ref == '?') {
            const char *q = strchr(base->full, '?');
            n = snprintf(tmp, sizeof tmp, "%.*s%s", q ? (int)(q-base->full) : (int)strlen(base->full), base->full, ref);
        } else {
            if (strchr(ref, ':')) return 0;
            const char *end = strchr(authority, '?');
            if (!end) end = base->full + strlen(base->full);
            const char *last = end;
            while (last > authority && last[-1] != '/') --last;
            n = snprintf(tmp, sizeof tmp, "%.*s%s", (int)(last-base->full), base->full, ref);
        }
        if (n < 0 || n >= (int)sizeof tmp || !hb_url_parse(tmp, &parsed)) return 0;
    }
    if (strlen(parsed.full) >= (size_t)cap) return 0;
    strcpy(out, parsed.full); return 1;
}
int hb_address(const char *s, const char *provider, char *out, int cap) {
    hb_url u; char tmp[HB_URL_CAP]; int n;
    if (!s || !*s || cap < 2) return 0;
    if (prefix(s, "http://") || prefix(s, "https://")) {
        if (!hb_url_parse(s, &u)) return 0;
    } else if (strchr(s, '.') && !strchr(s, ' ') && !strchr(s, ':')) {
        n = snprintf(tmp, sizeof tmp, "https://%s", s);
        if (n < 0 || n >= (int)sizeof tmp || !hb_url_parse(tmp, &u)) return 0;
    } else {
        if (strstr(s, "://")) return 0;
        const char *p = provider && *provider ? provider : "https://duckduckgo.com/?q=";
        size_t k = strlen(p);
        if (k >= sizeof tmp) return 0;
        memcpy(tmp, p, k);
        const char *hex = "0123456789ABCDEF";
        for (; *s; ++s) {
            unsigned char c = (unsigned char)*s;
            if (alpha((char)c) || digit((char)c) || c == '-' || c == '_' || c == '.' || c == '~') {
                if (k + 1 >= sizeof tmp) return 0;
                tmp[k++] = (char)c;
            } else {
                if (k + 3 >= sizeof tmp) return 0;
                tmp[k++] = '%'; tmp[k++] = hex[c >> 4]; tmp[k++] = hex[c & 15];
            }
        }
        tmp[k] = 0;
        if (!hb_url_parse(tmp, &u)) return 0;
    }
    if (strlen(u.full) >= (size_t)cap) return 0;
    strcpy(out, u.full); return 1;
}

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
/* Normalize literal dot segments while preserving the query and fragment. */
static int append_path(char *out,int used,const char *p) {
    const char *end=p;while(*end && *end!='?' && *end!='#')++end;
    int root=used;
    while(p<end) {
        int left=(int)(end-p);
        int dot=left>=2 && p[0]=='/' && p[1]=='.' && (left==2 || p[2]=='/');
        int up=left>=3 && p[0]=='/' && p[1]=='.' && p[2]=='.' && (left==3 || p[3]=='/');
        if(dot || up) {
            p+=up?3:2;
            if(up) {
                while(used>root && out[used-1]!='/')--used;
                if(used>root)--used;
            }
            if(p==end) {if(used>=HB_URL_CAP-1)return 0;out[used++]='/';}
            continue;
        }
        const char *a=p++;while(p<end && *p!='/')++p;
        int n=(int)(p-a);if(n>=HB_URL_CAP-used)return 0;
        memcpy(out+used,a,(size_t)n);used+=n;
    }
    if(used==root){if(used>=HB_URL_CAP-1)return 0;out[used++]='/';}
    int rest=(int)strlen(end);
    if(rest>=HB_URL_CAP-used)return 0;
    memcpy(out+used,end,(size_t)rest+1);return 1;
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
    return append_path(u->full,used,p);
}
int hb_url_resolve(const hb_url *base, const char *ref, char *out, int cap) {
    char tmp[HB_URL_CAP]; hb_url parsed;
    if (!base || !ref || !out || cap < 2) return 0;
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
        else if (*ref == '#' || !*ref) {
            const char *hash=strchr(base->full,'#');
            n=snprintf(tmp,sizeof tmp,"%.*s%s",hash?(int)(hash-base->full):(int)strlen(base->full),base->full,ref);
        }
        else if (*ref == '?') {
            const char *q = strchr(base->full, '?'),*hash=strchr(base->full,'#');
            if(hash && (!q || hash<q))q=hash;
            n = snprintf(tmp, sizeof tmp, "%.*s%s", q ? (int)(q-base->full) : (int)strlen(base->full), base->full, ref);
        } else {
            const char *colon=strchr(ref,':'),*sep=ref;
            while(*sep && *sep!='/' && *sep!='?' && *sep!='#')++sep;
            if(colon && colon<sep)return 0;
            const char *end = strchr(authority, '?'),*hash=strchr(authority,'#');
            if(hash && (!end || hash<end))end=hash;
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
int hb_url_escape(const char *s, int n, char *out, int cap) {
    static const char hex[] = "0123456789ABCDEF";
    int k = 0;
    while (n > 0 && (unsigned char)*s <= 32) { ++s; --n; }
    while (n > 0 && (unsigned char)s[n-1] <= 32) --n;
    for (int i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c < 32) continue;
        if (c == '\\') c = '/';
        if (k + (c > 32 && c < 127 ? 1 : 3) >= cap) return -1;
        if (c > 32 && c < 127) out[k++] = (char)c;
        else { out[k++] = '%'; out[k++] = hex[c >> 4]; out[k++] = hex[c & 15]; }
    }
    if (cap > 0) out[k] = 0;
    return k;
}
static int hex_digit(char c) {
    c = lower(c);
    return digit(c) ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}
int hb_url_unwrap(const hb_url *u, char *out, int cap) {
    static const struct { const char *domain, *path, *key; } links[] = {
        {"duckduckgo.com", "/l/?", "uddg="}, {"google.com", "/url?", "q="}
    };
    const char *path = strchr(u->full + (u->secure ? 8 : 7), '/');
    for (unsigned i = 0; path && i < sizeof links / sizeof links[0]; ++i) {
        if (!hb_domain_match(u->host, links[i].domain) || strncmp(path, links[i].path, strlen(links[i].path))) continue;
        const char *p = strchr(path, '?');
        const char *stop = strchr(path, '#');
        while (p && strncmp(p + 1, links[i].key, strlen(links[i].key))) p = strchr(p + 1, '&');
        if (!p || (stop && p > stop)) return 0;
        p += 1 + strlen(links[i].key);
        char raw[HB_URL_CAP], tmp[HB_URL_CAP]; hb_url target; int k = 0;
        while (*p && *p != '&' && *p != '#' && k < (int)sizeof raw - 1) {
            int a = -1, b = -1;
            if (*p == '%' && p[1] && (a = hex_digit(p[1])) >= 0) b = hex_digit(p[2]);
            if (b >= 0) { raw[k++] = (char)(a * 16 + b); p += 3; }
            else raw[k++] = *p++;
        }
        if (hb_url_escape(raw, k, tmp, sizeof tmp) < 0 || !hb_url_parse(tmp, &target) ||
            strlen(target.full) >= (size_t)cap) return 0;
        strcpy(out, target.full); return 1;
    }
    return 0;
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
        const char *p = provider && *provider ? provider : "https://html.duckduckgo.com/html/?q=";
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

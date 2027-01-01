#ifndef HB_URL_H
#define HB_URL_H
#define HB_URL_CAP 2048
typedef struct {
    char full[HB_URL_CAP], host[128];
    int secure, port;
} hb_url;
int hb_url_parse(const char *input, hb_url *out);
int hb_url_resolve(const hb_url *base, const char *ref, char *out, int cap);
/* An address as it stands in a page: trim it, and write spaces and non-ASCII
   bytes as %XX. Returns the length, or -1 if it does not fit. */
int hb_url_escape(const char *s, int n, char *out, int cap);
/* The address behind a search engine's counting link, if u is one. */
int hb_url_unwrap(const hb_url *u, char *out, int cap);
int hb_domain_match(const char *host, const char *domain);
int hb_address(const char *input, const char *provider, char *out, int cap);
#endif

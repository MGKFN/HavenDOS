#pragma once
#include "types.h"

#define HTTP_MAX_BODY (512*1024)

#define HTTP_ERR_URL      -1
#define HTTP_ERR_DNS      -2
#define HTTP_ERR_CONNECT  -3
#define HTTP_ERR_TLS      -4
#define HTTP_ERR_SEND     -5
#define HTTP_ERR_RECV     -6
#define HTTP_ERR_REDIRECT -7
#define HTTP_ERR_NOMEM    -8   /* v0.7.18: no memory to stage a download */
#define HTTP_ERR_TIMEOUT  -9   /* v0.9.18.12: a stream that did not open in time */

/* -- v0.7.6 CRITICAL ABI FIX --------------------------------------------
 * Until v0.7.5 there were TWO different definitions of this struct:
 *
 *   include/http.h  (what net/http.c compiled against)
 *       body,body_len,body_max,status,file_path[128],follow_redirect,progress
 *       -> sizeof 152, follow_redirect at +144, progress at +148
 *
 *   shell/shell.c   (a local typedef inside cmd_wget / cmd_curl)
 *       body,body_max,file_path,follow_redirect,progress,status,body_len
 *       -> sizeof 28
 *
 * shell.c declared `extern int http_get(const char*, void*)` so the compiler
 * never saw the mismatch.  http.c therefore read follow_redirect and the
 * progress FUNCTION POINTER from 124 bytes past the end of a 28-byte stack
 * object and called whatever it found.  wget and curl were calling a garbage
 * address on every request.
 *
 * Second, independent bug: file_path was a char[128] ARRAY, so http.c's
 * `if(filepath)` test was always true (an array never decays to NULL).  Every
 * response body went to the file branch and resp->body was never filled --
 * that is why `bpkg update` and `bpkg install` could never see a downloaded
 * byte even though the transfer itself succeeded.  file_path is now a real
 * pointer and http.c tests both the pointer and its first character.
 *
 * There is now exactly ONE definition and every caller includes this header.
 * --------------------------------------------------------------------- */
typedef struct {
    uint8_t    *body;            /* NULL = do not keep the body in memory   */
    int         body_max;        /* capacity of body[]                      */
    const char *file_path;       /* NULL/"" = do not stream to disk         */
    int         follow_redirect; /* 1 = follow 301/302/303/307/308          */
    void      (*progress)(int cur, int total);
    int         status;          /* out: HTTP status code                   */
    int         body_len;        /* out: bytes actually stored              */
} http_resp_t;

int http_get(const char *url, http_resp_t *resp);

/* v0.9.15.1: any method, extra header lines (each ending CRLF), a body.
   The status, or a negative HTTP_ERR_*. No redirects. */
int http_request(const char *method, const char *url, const char *headers,
                 const char *body, int blen, http_resp_t *resp);
/* the response headers of the last http_request(), as received */
const char *http_last_headers(void);

/* Human-readable text for a negative http_get() return value. */
const char *http_strerror(int err);

/* v0.9.12.2: how many times the last http_get() resumed a stalled download */
int http_last_resumes(void);

/* v0.9.18.9: a body that does not end (internet radio). Open blocks
   (DNS, connect, TLS, headers, up to 5 redirects); read never waits and
   returns audio only -- chunked framing and ICY metadata are taken out,
   the stream's current title kept in `title`. */
typedef struct {
    int      fd, tls, status, chunked, kbps;
    char     ctype[64], name[96], title[128];
    uint32_t title_changes, bytes;
    /* the reader's state */
    uint32_t metaint, meta_left, meta_want;
    int      meta_len_next, meta_have;
    char     meta[512];
    int      chunk_state;
    uint32_t chunk_left;
    int      raw_n, raw_at;
} http_stream_t;
int  http_stream_open(const char *url, http_stream_t *st);   /* 200, another status, or HTTP_ERR_* */
int  http_stream_read(http_stream_t *st, uint8_t *out, int cap);   /* bytes (0 = none yet), -1 closed */
void http_stream_close(http_stream_t *st);

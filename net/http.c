/*
 * http.c — HTTP/1.1 GET client for HavenDOS v0.7.11
 *
 * Supports:
 *   - HTTP (port 80) and HTTPS (port 443, TLS 1.2)
 *   - GET requests
 *   - Content-Length and chunked Transfer-Encoding
 *   - Streaming body to memory buffer or directly to a FAT16 file
 *   - Basic progress callback
 *
 * API:
 *   int http_get(const char *url, http_resp_t *resp)
 *     Fills resp->body/body_len if resp->file_path is NULL.
 *     Writes to file if resp->file_path is set.
 *     Returns HTTP status code or <0 on error.
 */

#include "../include/http.h"
#include "../include/tls.h"
#include "../include/tls_bear.h"   /* v0.9.12: HTTPS is BearSSL now */
#include "../include/tcp.h"
#include "../include/dns.h"
#include "../include/net.h"
#include "../include/string.h"
#include "../include/types.h"
#include "klog.h"
#include "pit.h"   /* v0.8.8.8: was a hand-copied extern */

extern int  vfs_write(const char*, const char*, uint32_t);
extern uint32_t rtc_read_seconds_approx(void);

#define HTTP_RECV_CHUNK  1024
/* v0.9.12.2: 16 KB (was 4). github.com's redirect to a download carries
   ~6 KB of headers (a long Content-Security-Policy and session cookies),
   with the Location line past byte 4096 -- cut off, so the redirect was
   never followed and the download came back empty (Kyan's HP, 3 Dec). */
#define HTTP_MAX_HEADER  16384
#define HTTP_BODY_MAX    (512*1024)   /* 512KB max in-memory body */

/* v0.7.6: read_chunked() and read_body() each carried their own private
   static uint8_t filebuf[512*1024].  Only one is ever live at a time (a
   response is either chunked or length-delimited, never both), so they now
   share one staging buffer.  Saves 512 KB of .bss outright. */
/* v0.7.18 — was a permanent 512 KB BSS reservation for a download staging
   area used only while a transfer is in flight.  Taken from the physical
   allocator per request now; a machine that never downloads never pays.
   Every use is behind a NULL check because the allocation can fail. */
extern void *pmm_alloc_contig(uint32_t nblocks);
extern void  pmm_free_contig(void *p, uint32_t nblocks);
#define FILEBUF_BLOCKS (HTTP_BODY_MAX / 4096)

/* v0.9.12: a path of up to 2 KB -- GitHub sends a download to a signed
   address of 700-900 characters, which used to be cut at 255 */
#define HTTP_PATH_MAX 2048
typedef struct {
    char host[128];
    char path[HTTP_PATH_MAX];
    uint16_t port;
    int is_https;
} parsed_url_t;

/* ── v0.9.20.2: ONE OF THESE PER TASK ────────────────────────────────
   A request's buffers were static, which is right for as long as one
   request ends before the next begins. A download in the background
   (include/bgjob.h) lets other tasks run while it waits, and one of them
   may load a page. So each task has its own set, made at its first
   request and kept; slot 0's is static, so the first task never has to
   ask for memory. */
typedef struct {
    parsed_url_t pu;
    char     hbuf[HTTP_MAX_HEADER], keep[HTTP_MAX_HEADER];
    char     url[HTTP_PATH_MAX + 160];        /* where a redirect goes     */
    char     req[HTTP_PATH_MAX + 1024];
    uint8_t  rbuf[HTTP_RECV_CHUNK + 16];
    int      use_tls, conn_rc, resumes;
    uint8_t *filebuf;
    uint32_t deadline;                        /* get_ticks(); 0 = none     */
    const char *req_hdrs;
} http_ctx_t;
extern void *kmalloc(size_t n);
extern int   task_current(void) __attribute__((weak));
extern void  bg_breathe(void) __attribute__((weak));
#define HTTP_TASKS 16                         /* TASK_MAX + TASK_JOBS fit  */
static http_ctx_t  g_cx0;
static http_ctx_t *g_cx[HTTP_TASKS];
static http_ctx_t *cx(void)
{
    int t = task_current ? task_current() : 0;
    if(t <= 0 || t >= HTTP_TASKS) return &g_cx0;
    if(!g_cx[t] && (g_cx[t] = (http_ctx_t *)kmalloc(sizeof(http_ctx_t))) != 0)
        memset(g_cx[t], 0, sizeof(http_ctx_t));
    return g_cx[t];
}
#define g_use_tls  (cx()->use_tls)
#define g_conn_rc  (cx()->conn_rc)       /* v0.9.13.3: tcp_connect's last failure, -1 or -2 */
#define g_resumes  (cx()->resumes)       /* how many times the last get resumed */
#define g_filebuf  (cx()->filebuf)
#define g_deadline (cx()->deadline)
#define g_req_hdrs (cx()->req_hdrs)


const char *http_strerror(int err)
{
    switch(err){
        case HTTP_ERR_URL:      return "bad URL";
        case HTTP_ERR_DNS:      return "DNS lookup failed";
        case HTTP_ERR_CONNECT:  /* v0.9.13.3: which way it failed */
            return cx() && g_conn_rc == -2 ? "TCP connect failed: all connections are in use"
                                   : "TCP connect failed: no answer from the server (4 tries, 15 s each)";
        case HTTP_ERR_TLS:      return tlsb_strerror(tlsb_last_error());   /* v0.9.12: why */
        case HTTP_ERR_SEND:     return "send failed";
        case HTTP_ERR_RECV:     return "receive timeout";
        case HTTP_ERR_REDIRECT: return "too many redirects";
        case HTTP_ERR_NOMEM:    return "not enough memory to stage the download";
        case HTTP_ERR_TIMEOUT:  return "the station did not answer within 20 s";
        default:                return "unknown error";
    }
}

/* ── URL parser ─────────────────────────────────────────────────── */

static int parse_url(const char *url, parsed_url_t *out)
{
    out->port = 80;
    out->path[0] = '/'; out->path[1] = 0;
    out->is_https = 0;

    const char *p = url;
    /* strip http:// or https:// */
    if(p[0]=='h'&&p[1]=='t'&&p[2]=='t'&&p[3]=='p'){
        p+=4;
        if(p[0]=='s'){ out->is_https=1; out->port=443; p++; }
        if(p[0]==':'&&p[1]=='/'&&p[2]=='/') p+=3;
        else return -1;
    }
    /* host */
    int hi=0;
    while(*p && *p!='/' && *p!=':' && hi<127) out->host[hi++]=*p++;
    out->host[hi]=0;
    if(!hi) return -1;
    /* optional port */
    if(*p==':'){
        p++; out->port=0;
        while(*p>='0'&&*p<='9') out->port=(uint16_t)(out->port*10+(*p++)-'0');
    }
    /* path */
    if(*p=='/'){
        int pi=0;
        while(*p && pi<HTTP_PATH_MAX-1) out->path[pi++]=*p++;
        out->path[pi]=0;
    }
    return 0;
}

/* ── Send HTTP GET request ──────────────────────────────────────── */
volatile uint32_t http_body_sent;           /* of the last body sent, for a progress line */
static int send_request(int fd, const char *host, const char *path)
{
    /* v0.7.5: 640 bytes with explicit bounds.  The old 512-byte buffer had
       ~59 bytes of headroom over the worst-case path(255)+host(127) and no
       bounds check at all. */
    char *req = cx()->req;                     /* v0.9.12: long paths */
    const int cap = HTTP_PATH_MAX + 1024;
    int len=0;
    #define PUT(str) for(const char *_q=(str);*_q&&len<cap-1;_q++) req[len++]=*_q
    /* GET line */
    PUT("GET "); PUT(path); PUT(" HTTP/1.1\r\nHost: "); PUT(host);
    PUT("\r\nConnection: close\r\nUser-Agent: HavenDOS\r\n\r\n");
    #undef PUT
    /* tcp_send takes up to 64 KB at a time, but one segment's worth is what
       a server is guaranteed to read before the request line ends */
    int off = 0;
    while(off < len){
        int n = len - off > 1400 ? 1400 : len - off;
        if(tcp_send(fd, req + off, (uint16_t)n) < 0) return -1;
        off += n;
    }
    return len;
}

/* ── Parse response headers ─────────────────────────────────────── */
/* v0.7.12: header field names are case-INSENSITIVE (RFC 7230 3.2).  The old
   code tested exactly two spellings per header, so a server sending
   "Content-length:" or "TRANSFER-ENCODING:" — both legal, and both seen in the
   wild — fell through as if the header were absent: an unknown body length,
   which then hit the timeout path in read_body(). */
static int hdr_is(const char *line, const char *name){
    while(*name){
        char a=*line++, b=*name++;
        if(a>='A'&&a<='Z') a+=32;
        if(b>='A'&&b<='Z') b+=32;
        if(a!=b) return 0;
    }
    return 1;
}

static int parse_headers(char *hbuf, int hlen,
                         int *status_out,
                         int *content_len_out,
                         int *chunked_out)
{
    *status_out = 0; *content_len_out = -1; *chunked_out = 0;
    hbuf[hlen] = 0;

    /* Status line: HTTP/1.x NNN ... */
    char *p = hbuf;
    while(*p && *p != ' ') p++;
    if(!*p) return -1;
    p++;
    *status_out = 0;
    while(*p>='0'&&*p<='9') *status_out=(*status_out)*10+(*p++)-'0';

    /* Scan header lines */
    while(*p){
        while(*p && (*p=='\r'||*p=='\n')) p++;
        if(!*p) break;
        char *line=p;
        while(*p && *p!='\r'&&*p!='\n') p++;
        char save=*p; *p=0;
        /* Content-Length */
        if(hdr_is(line,"content-length:")){
            char *v=line+15; while(*v==' ')v++;
            *content_len_out=0;
            while(*v>='0'&&*v<='9') *content_len_out=(*content_len_out)*10+(*v++)-'0';
        }
        /* Transfer-Encoding: chunked */
        else if(hdr_is(line,"transfer-encoding:")){
            char *v=line+18; while(*v==' ')v++;
            if(hdr_is(v,"chunked")) *chunked_out=1;
        }
        *p=save;
    }
    return 0;
}


/* HTTPS-aware receive — calls tls_recv or tcp_recv based on g_use_tls */
static int http_recv(int fd, uint8_t *buf, uint16_t len, uint32_t timeout){
    if(bg_breathe) bg_breathe();       /* v0.9.20.2: data that is there already never waits */
    return g_use_tls ? tlsb_recv(fd, buf, len, timeout)
                     : tcp_recv(fd, buf, len, timeout);
}
static int http_eof(int fd){
    return g_use_tls ? tlsb_eof(fd) : tcp_eof(fd);
}

/* ── Read chunked body ───────────────────────────────────────────── */
/* v0.7.6 fixes in this function:
     - the chunk-size line was never NUL-terminated when it hit the 15-char
       cap, so the hex parser walked off the end of szline[]
     - `total` counted bytes that were dropped because body[] was full,
       exactly the bug that was fixed in read_body() for v0.7.5 but missed here
     - no end-of-stream check, so a server that died mid-body span the
       3-second per-byte timeout forever
     - chunk extensions (`1a3;name=value`) are now skipped explicitly       */
static int read_chunked(int fd, uint8_t *body, int maxlen,
                         const char *filepath,
                         void(*progress)(int,int))
{
    uint8_t *rbuf = cx()->rbuf;
    int total=0;
    int filelen=0;
    int guard=0;
    /* Spooling to disk needs the staging buffer; http_get refuses the request
       up front when it could not be obtained, so this is belt and braces. */
    if(!g_filebuf) filepath = 0;

    while(1){
        if(++guard > 65536) break;            /* pathological chunk storm */
        if(http_eof(fd)) break;

        /* Read the chunk-size line (hex, optionally with ;extensions) */
        char szline[24]; int sl=0; int sawnl=0;
        while(sl<(int)sizeof(szline)-1){
            int c=http_recv(fd,(uint8_t*)szline+sl,1,3000);
            if(c<=0) break;
            if(szline[sl]=='\n'){ sawnl=1; break; }
            if(szline[sl]!='\r') sl++;
        }
        szline[sl]=0;                          /* v0.7.6: always terminate */
        if(!sawnl && sl==0) break;             /* stream ended */

        /* parse hex size, stopping at ';' (chunk extension) or junk */
        int csz=0, digits=0;
        for(int i=0;szline[i];i++){
            char c=szline[i];
            if(c>='0'&&c<='9')      { csz=csz*16+(c-'0');      digits++; }
            else if(c>='a'&&c<='f') { csz=csz*16+(c-'a'+10);   digits++; }
            else if(c>='A'&&c<='F') { csz=csz*16+(c-'A'+10);   digits++; }
            else break;                        /* ';' or CR — stop */
        }
        if(!digits) break;                     /* malformed size line */
        if(csz<=0) break;                      /* last chunk (0) */
        if(csz>HTTP_BODY_MAX) break;           /* absurd — bail out */

        /* Read csz bytes of chunk data */
        int rem=csz;
        while(rem>0){
            int want=rem<HTTP_RECV_CHUNK?rem:HTTP_RECV_CHUNK;
            int got=http_recv(fd,rbuf,(uint16_t)want,15000);   /* v0.9.12.2: 15 s, a phone stalls */
            if(got<=0){ rem=0; guard=70000; break; }   /* force outer break */
            if(filepath&&filepath[0]){
                if(filelen+got<HTTP_BODY_MAX){
                    memcpy(g_filebuf+filelen,rbuf,got); filelen+=got;
                } else { rem=0; guard=70000; break; }  /* staging full */
            } else if(body){
                /* v0.7.6: only count what we actually stored */
                if(total+got<maxlen) memcpy(body+total,rbuf,got);
                else { total=maxlen>0?maxlen-1:0; rem=0; guard=70000; break; }
            }
            total+=got; rem-=got;
            if(progress) progress(total,0);
        }
        if(guard>=70000) break;

        /* skip the CRLF that terminates the chunk */
        http_recv(fd,rbuf,2,1000);
    }
    if(filepath&&filepath[0]&&filelen>0){
        vfs_write(filepath,(const char*)g_filebuf,(uint32_t)filelen);
        total=filelen;
    }
    return total;
}

/* ── Read fixed-length body ─────────────────────────────────────── */
static int read_body(int fd, int content_len,
                      uint8_t *body, int maxlen,
                      const char *filepath,
                      void(*progress)(int,int))
{
    uint8_t *rbuf = cx()->rbuf;
    int total=0, filelen=0;
    const int to_file = (filepath && filepath[0] && g_filebuf);

    /* v0.7.12 FIX — `content_len>0` treated an explicit "Content-Length: 0"
       exactly like a missing header, so the loop below sat there reading until
       http_recv() timed out.  Five seconds of dead air on every 204, every 304
       and every legitimately empty 200.  A declared length of zero means the
       body is complete right now. */
    if(content_len == 0) return 0;

    int limit = (content_len>0) ? content_len : HTTP_BODY_MAX;

    /* v0.7.5 FIX: was tcp_eof(0) unconditionally.  Under HTTPS the TCP FIN
       arrives while tls_recv() still has decrypted plaintext buffered, so
       the loop exited early and truncated every HTTPS body. */
    while(!http_eof(fd) && total<limit){
        int want=HTTP_RECV_CHUNK;
        if(content_len>0 && limit-total<want) want=limit-total;
        int got=http_recv(fd,rbuf,(uint16_t)want,5000);
        if(got<=0) break;
        if(to_file){
            if(filelen+got<HTTP_BODY_MAX){
                memcpy(g_filebuf+filelen,rbuf,got); filelen+=got;
            } else break;   /* v0.7.6: staging buffer full — stop cleanly */
        } else {
            /* v0.7.5 FIX: the old code did total+=got even when the body
               buffer was full and the memcpy was skipped, so body_len
               reported bytes that were never written and callers read
               uninitialised memory. */
            if(body && total+got<maxlen) memcpy(body+total,rbuf,got);
            else if(body) { total=maxlen-1; break; }
        }
        total+=got;
        if(progress) progress(total, content_len);
    }
    if(to_file && filelen>0){
        vfs_write(filepath,(const char*)g_filebuf,(uint32_t)filelen);
        total=filelen;
    }
    return total;
}

/* ── Public: http_get ───────────────────────────────────────────── */
/* Internal: depth-limited http_get to prevent redirect stack overflow */
static int http_get_internal(const char *url, http_resp_t *resp, int depth);

int http_get(const char *url, http_resp_t *resp)
{
    /* The staging buffer lives exactly as long as the request. Redirects
       recurse inside http_get_internal, so it is acquired out here once. */
    int owned = 0;
    if(!cx()) return HTTP_ERR_NOMEM;
    if(!g_filebuf){
        g_filebuf = (uint8_t *)pmm_alloc_contig(FILEBUF_BLOCKS);
        owned = (g_filebuf != 0);
    }
    /* Say so rather than quietly returning a truncated or empty file. */
    if(!g_filebuf && resp && resp->file_path && resp->file_path[0])
        return HTTP_ERR_NOMEM;
    int r = http_get_internal(url, resp, 0);
    if(owned){ pmm_free_contig(g_filebuf, FILEBUF_BLOCKS); g_filebuf = 0; }
    return r;
}

/* v0.9.12.2: connect, TLS, and send one GET -- with an extra header line
   (a Range, for a resumed download) or none. *fd_out on success.
   v0.9.15.1: any method, with a body (http_request(), for the Discord app) */
static int open_request_m(const parsed_url_t *pu, const char *method, const char *extra,
                          const char *body, int blen, int *fd_out);
/* v0.9.18.12: a deadline for http_stream_open(). Opening a radio station
   holds the desktop (the Music window waits for it), and every step had
   its own long wait: 4 connects of up to 15 s, a 15 s handshake each,
   15 s for every byte of the headers, again after each redirect -- many
   minutes for a station that half answers. With a deadline set, each
   step gets at most what is left of it, and a connect is tried twice. */
extern uint32_t get_ticks(void);           /* 10 ms units */
static uint32_t left_ms(void)
{
    if(!g_deadline) return 15000;
    uint32_t now = get_ticks();
    if((int32_t)(g_deadline - now) <= 0) return 0;
    uint32_t ms = (g_deadline - now) * 10u;
    return ms > 15000 ? 15000 : ms;
}
static int open_request(const parsed_url_t *pu, const char *extra, int *fd_out)
{ return open_request_m(pu, "GET", extra, 0, 0, fd_out); }
static int open_request_m(const parsed_url_t *pu, const char *method, const char *extra,
                          const char *body, int blen, int *fd_out)
{
    uint32_t ip = dns_resolve(pu->host);
    if(!ip) ip = dns_resolve(pu->host);          /* v0.9.13.3: once more */
    if(!ip) return HTTP_ERR_DNS;
    /* v0.9.13.3: a connection that does not open, or a handshake that
       dies on the way, is tried again -- up to 4 times in all. Kyan's
       update failed outright on one "TCP connect failed". */
    int fd = -1, tries;
    for(tries = 0; tries < (g_deadline ? 2 : 4); tries++){
        if(g_deadline && left_ms() < 1000) return HTTP_ERR_TIMEOUT;
        if(tries) sleep_ms(1000);
        fd = tcp_connect(ip, pu->port);
        if(fd < 0){ g_conn_rc = fd; continue; }
        g_use_tls = pu->is_https;
        if(!pu->is_https) break;
        /* v0.9.12: BearSSL -- ECDHE, and the certificate is checked */
        tlsb_set_handshake_ms(g_deadline ? left_ms() : 0);
        int hs = tlsb_connect(fd, pu->host);
        tlsb_set_handshake_ms(0);
        if(hs == 0) break;
        tlsb_close(fd); fd = -1;
        /* only a handshake whose connection died is worth another go;
           a certificate or a clock that does not check out will not change */
        if(g_deadline && left_ms() < 1000) return HTTP_ERR_TIMEOUT;
        if(tlsb_last_error() != TLSB_E_IO) return HTTP_ERR_TLS;
        g_conn_rc = 0;
    }
    if(fd < 0 && g_deadline && left_ms() < 1000) return HTTP_ERR_TIMEOUT;
    if(fd < 0) return g_conn_rc ? HTTP_ERR_CONNECT : HTTP_ERR_TLS;
    if(pu->is_https || body || extra || strcmp(method, "GET")){
        char *req = cx()->req; const int cap = HTTP_PATH_MAX + 1024; int len=0;
        #define PUT(str) for(const char *_q=(str);*_q&&len<cap-1;_q++) req[len++]=*_q
        PUT(method); PUT(" "); PUT(pu->path); PUT(" HTTP/1.1\r\nHost: "); PUT(pu->host);
        PUT("\r\nConnection: close\r\nAccept: */*\r\n");
        /* a caller's headers may name their own User-Agent */
        if(!extra || !strstr(extra, "User-Agent:")) PUT("User-Agent: HavenDOS\r\n");
        if(extra) PUT(extra);
        if(body){
            char n[12]; int d = 0, v = blen; char t[12];
            do { t[d++] = (char)('0' + v % 10); v /= 10; } while(v);
            for(int k = 0; k < d; k++) n[k] = t[d - 1 - k];
            n[d] = 0;
            PUT("Content-Length: "); PUT(n); PUT("\r\n");
        }
        PUT("\r\n");
        #undef PUT
        int r1 = pu->is_https ? tlsb_send(fd,(const uint8_t*)req,(uint32_t)len) : tcp_send(fd, req, (uint16_t)len);
        int r2 = 0;
        if(r1 >= 0 && body && blen > 0){
            /* v0.9.20.4: in pieces, so that a file on its way up lets the
               others have a turn and can say how far it is */
            http_body_sent = 0;
            if(pu->is_https) for(int off = 0; off < blen && r2 >= 0; ){
                int n = blen - off > 16384 ? 16384 : blen - off;
                r2 = tlsb_send(fd,(const uint8_t*)body + off,(uint32_t)n);
                off += n; http_body_sent = (uint32_t)off;
                if(bg_breathe) bg_breathe();
            }
            else for(int off = 0; off < blen && r2 >= 0; off += 1400)
                r2 = tcp_send(fd, body + off, (uint16_t)(blen - off > 1400 ? 1400 : blen - off));
        }
        if(r1 < 0 || r2 < 0){
            if(pu->is_https) tlsb_close(fd); else tcp_close(fd);
            return HTTP_ERR_SEND;
        }
    } else if(send_request(fd, pu->host, pu->path) < 0){
        tcp_close(fd); return HTTP_ERR_SEND;
    }
    *fd_out = fd;
    return 0;
}

/* Headers up to the blank line. What does not fit in hbuf is read and
   dropped, so the body still starts where it should. */
static int read_headers(int fd, int https, char *hbuf, int cap)
{
    /* v0.9.18.12: bounded. A server whose headers never end (bare "\n"
       line ends, or a stream with no blank line) used to be read here
       for as long as it kept sending -- a radio station, forever. Now:
       a blank line either way, a full buffer, or 15 s in all. */
    extern uint32_t get_ticks(void);
    uint32_t t0 = get_ticks();
    int hlen=0;
    uint8_t tbuf[1];
    int prev3=0, prev2=0, prev1=0;
    for(;;){
        uint32_t w = left_ms();
        if(!w) break;
        int r=https ? tlsb_recv(fd,tbuf,1,w) : tcp_recv(fd,tbuf,1,(uint16_t)w);
        if(r<=0) break;
        if(hlen < cap-1) hbuf[hlen++]=(char)tbuf[0];
        else break;
        if(prev3=='\r'&&prev2=='\n'&&prev1=='\r'&&tbuf[0]=='\n') break;
        if(prev1=='\n'&&tbuf[0]=='\n') break;
        if(get_ticks() - t0 > 1500u) break;
        prev3=prev2; prev2=prev1; prev1=tbuf[0];
    }
    hbuf[hlen]=0;
    return hlen;
}

int http_last_resumes(void){ return cx() ? g_resumes : 0; }

static int http_get_internal(const char *url, http_resp_t *resp, int depth)
{
    parsed_url_t *pu = &cx()->pu;
    if(parse_url(url, pu) < 0) return HTTP_ERR_URL;

    int fd = -1;
    int oe = open_request(pu, 0, &fd);
    if(oe < 0) return oe;

    /* Read response headers into buffer */
    char *hbuf = cx()->hbuf;
    int hlen = read_headers(fd, pu->is_https, hbuf, HTTP_MAX_HEADER);

    int status=0, content_len=-1, chunked=0;
    parse_headers(hbuf, hlen, &status, &content_len, &chunked);

    resp->status = status;
    resp->body_len = 0;

    /* Handle redirects.
       v0.7.6: 303 (See Other), 307 (Temporary) and 308 (Permanent) were not
       recognised at all — the body of the redirect page was returned as if it
       were the resource.  All five status codes are handled now. */
    if((status==301||status==302||status==303||status==307||status==308)
       && resp->follow_redirect){
        /* find Location: header */
        char *loc=hbuf;
        while(*loc){
            if(hdr_is(loc,"location:")){
                loc+=9; while(*loc==' ')loc++;
                char *newurl = cx()->url; int ui=0;
                const int UMAX = HTTP_PATH_MAX + 160 - 1;
                /* v0.7.5 FIX: relative Location values ("/path") used to be
                   handed straight to parse_url(), which requires a host and
                   returned HTTP_ERR_URL.  Rebuild an absolute URL first. */
                if(*loc=='/'){
                    const char *sch = pu->is_https ? "https://" : "http://";
                    for(const char *q=sch;*q&&ui<UMAX;q++) newurl[ui++]=*q;
                    for(const char *q=pu->host;*q&&ui<UMAX;q++) newurl[ui++]=*q;
                }
                while(*loc&&*loc!='\r'&&*loc!='\n'&&ui<UMAX)
                    newurl[ui++]=*loc++;
                newurl[ui]=0;
                if(pu->is_https) tlsb_close(fd); else tcp_close(fd);
                /* Cap redirect depth to prevent stack overflow / loops */
                if(depth >= 4) return HTTP_ERR_REDIRECT;
                if(!newurl[0])  return HTTP_ERR_URL;
                return http_get_internal(newurl, resp, depth + 1);
            }
            while(*loc&&*loc!='\n')loc++;
            if(*loc)loc++;
        }
    }

    /* Read body */
    int body_len=0;
    if(chunked)
        body_len=read_chunked(fd, resp->body, resp->body_max,
                              resp->file_path, resp->progress);
    else
        body_len=read_body(fd, content_len,
                           resp->body, resp->body_max,
                           resp->file_path, resp->progress);

    /* v0.9.12.2: A DOWNLOAD THAT STOPS HALFWAY IS PICKED UP AGAIN. Over a
       phone the connection can stall or drop in the middle of 8 MB; the
       rest is asked for with a Range from where it stopped, up to eight
       times, on the same (already redirected) address. Only for a body in
       memory with a known length and a 200: anything else is as before. */
    g_resumes = 0;
    if(!chunked && status==200 && content_len>0 && resp->body &&
       !(resp->file_path && resp->file_path[0]) &&
       body_len >= 0 && body_len < content_len && content_len < resp->body_max){
        /* v0.9.13.1: eight tries in all was too few on Kyan's hotspot
           (1581 of 8431 KB after 8). Now it goes on as long as a try brings
           something new; it stops after 4 tries in a row that bring
           nothing, or 200 tries in all. */
        for(int tries = 0, dry = 0; tries < 200 && dry < 4 && body_len < content_len; tries++){
            if(fd >= 0){ if(pu->is_https) tlsb_close(fd); else tcp_close(fd); }
            char range[48], num[12]; int d = 0; uint32_t v = (uint32_t)body_len;
            do { num[d++] = (char)('0' + v % 10); v /= 10; } while(v);
            int k = 0; const char *h = "Range: bytes=";
            while(*h) range[k++] = *h++;
            while(d) range[k++] = num[--d];
            range[k++] = '-'; range[k++] = '\r'; range[k++] = '\n'; range[k] = 0;
            if(open_request(pu, range, &fd) < 0){ fd = -1; dry++; continue; }
            read_headers(fd, pu->is_https, hbuf, HTTP_MAX_HEADER);
            int st2=0, cl2=-1, ch2=0;
            parse_headers(hbuf, (int)strlen(hbuf), &st2, &cl2, &ch2);
            if(st2 != 206 || ch2 || cl2 <= 0) break;   /* the server will not resume */
            g_resumes++;
            int more = read_body(fd, cl2, resp->body + body_len,
                                 resp->body_max - body_len, 0, 0);
            if(more <= 0){ dry++; continue; }
            dry = 0;
            body_len += more;
            if(resp->progress) resp->progress(body_len, content_len);
        }
        if(fd < 0){ resp->body_len = body_len; resp->status = status; return status; }
    }

    resp->body_len = body_len;
    if(resp->body && body_len >= 0 && body_len < resp->body_max)
        resp->body[body_len] = 0;   /* null-terminate */

    if(pu->is_https) tlsb_close(fd);
    else            tcp_close(fd);
    return status;
}

/* v0.9.15.1: one request of any method, with headers and a body, for an
   API (the Discord app). No redirects and no resuming: an API answers
   where it was asked. The status, or a negative HTTP_ERR_*. `headers` is
   whole lines, each ending in CRLF. */
const char *http_last_headers(void){ return cx() && g_req_hdrs ? g_req_hdrs : ""; }
int http_request(const char *method, const char *url, const char *headers,
                 const char *body, int blen, http_resp_t *resp)
{
    parsed_url_t *pu = &cx()->pu;
    if(!cx()) return HTTP_ERR_NOMEM;
    g_req_hdrs = "";
    if(parse_url(url, pu) < 0) return HTTP_ERR_URL;
    int fd = -1;
    int oe = open_request_m(pu, method, headers, body, blen, &fd);
    if(oe < 0) return oe;
    char *hbuf = cx()->hbuf;
    int hlen = read_headers(fd, pu->is_https, hbuf, HTTP_MAX_HEADER);
    char *keep = cx()->keep;
    memcpy(keep, hbuf, (size_t)hlen + 1); g_req_hdrs = keep;
    int status = 0, content_len = -1, chunked = 0;
    parse_headers(hbuf, hlen, &status, &content_len, &chunked);
    resp->status = status;
    int body_len;
    if(status == 204) body_len = 0;
    else if(chunked) body_len = read_chunked(fd, resp->body, resp->body_max, 0, resp->progress);
    else body_len = read_body(fd, content_len, resp->body, resp->body_max, 0, resp->progress);
    if(body_len < 0) body_len = 0;
    resp->body_len = body_len;
    if(resp->body && body_len < resp->body_max) resp->body[body_len] = 0;
    if(pu->is_https) tlsb_close(fd); else tcp_close(fd);
    return status;
}

/* ════════════════════════════════════════════════════════════════════
   v0.9.18.9: A BODY THAT DOES NOT END -- internet radio.

   http_stream_open() connects, follows redirects (radio directories
   hand out addresses that redirect, often from http to https), asks for
   ICY metadata and reads the headers -- blocking, as every request
   here does, which the caller says on screen ("Connecting..."). After
   that http_stream_read() never waits: it takes what has arrived,
   undoes chunked encoding, and lifts out the ICY metadata blocks (the
   song title) so what it returns is only audio.

   A server that answers "ICY 200 OK" (SHOUTcast 1) instead of
   "HTTP/1.x 200" is understood: the status is the number after the
   first space either way.
   ════════════════════════════════════════════════════════════════════ */
static void hdr_value(const char *hbuf, const char *name, char *out, int cap)
{
    out[0] = 0;
    int nl = (int)strlen(name);
    const char *p = hbuf;
    while(*p){
        if(hdr_is(p, name)){
            p += nl; while(*p == ' ') p++;
            int k = 0;
            while(*p && *p != '\r' && *p != '\n' && k < cap - 1) out[k++] = *p++;
            out[k] = 0;
            return;
        }
        while(*p && *p != '\n') p++;
        if(*p) p++;
    }
}

/* Browser requests are deliberately single-hop. Validate at the privilege
   boundary even when the caller has already normalized the URL. */
static int browser_url_ok(const char *s)
{
    if (!s) return 0;
    int i = !strncmp(s, "https://", 8) ? 8 : !strncmp(s, "http://", 7) ? 7 : 0;
    if (!i) return 0;
    int start = i, label = 0;
    for (; s[i] && s[i] != ':' && s[i] != '/'; i++) {
        char c = s[i];
        if (i - start >= 127) return 0;
        if (c == '.') {
            if (!label || s[i-1] == '-') return 0;
            label = 0;
        } else {
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '-')) return 0;
            if ((!label && c == '-') || ++label > 63) return 0;
        }
    }
    if (!label || s[i-1] == '-') return 0;
    if (s[i] == ':') {
        unsigned port = 0; int digits = 0; i++;
        while (s[i] >= '0' && s[i] <= '9') {
            if (++digits > 5) return 0;
            port = port * 10u + (unsigned)(s[i++] - '0');
        }
        if (!digits || !port || port > 65535) return 0;
    }
    if (s[i] != '/') return 0;
    for (; s[i]; i++)
        if (i >= 2047 || (unsigned char)s[i] <= 32 ||
            (unsigned char)s[i] >= 127 || s[i] == '\\' || s[i] == '#') return 0;
    return 1;
}
static int browser_byte(int fd, uint8_t *b)
{
    return left_ms() && http_recv(fd, b, 1, left_ms()) == 1;
}
static int browser_body(int fd, uint8_t *buf, uint32_t cap, int length, int chunked)
{
    uint32_t n = 0;
    if (chunked) {
        for (unsigned chunks = 0; chunks < 65536; chunks++) {
            uint32_t size = 0; int digits = 0, extension = 0, cr = 0, complete = 0;
            for (int i = 0; i < 64; i++) {
                uint8_t c;
                if (!browser_byte(fd, &c)) return HTTP_ERR_RECV;
                if (cr) { if (c != '\n') return HTTP_ERR_RECV; complete = 1; break; }
                if (c == '\r') { cr = 1; continue; }
                if (extension) continue;
                if (c == ';' && digits) { extension = 1; continue; }
                int v = c >= '0' && c <= '9' ? c-'0' :
                        c >= 'a' && c <= 'f' ? c-'a'+10 :
                        c >= 'A' && c <= 'F' ? c-'A'+10 : -1;
                if (v < 0 || ++digits > 8) return HTTP_ERR_RECV;
                size = size * 16u + (unsigned)v;
            }
            if (!complete || !digits) return HTTP_ERR_RECV;
            if (!size) {
                /* Consume a bounded trailer section, including its final CRLF. */
                int prev = 0, line = 0;
                for (int i = 0; i < 4096; i++) {
                    uint8_t c; if (!browser_byte(fd, &c)) return HTTP_ERR_RECV;
                    if (prev == '\r' && c == '\n') {
                        if (!line) return (int)n;
                        line = 0;
                    } else if (c != '\r' && c != '\n') line++;
                    prev = c;
                }
                return HTTP_ERR_RECV;
            }
            if (size > cap - n) return HTTP_ERR_NOMEM;
            while (size) {
                uint16_t want = size > 1024 ? 1024 : (uint16_t)size;
                int got = left_ms() ? http_recv(fd, buf+n, want, left_ms()) : -1;
                if (got <= 0) return HTTP_ERR_RECV;
                n += (unsigned)got; size -= (unsigned)got;
            }
            uint8_t a, b;
            if (!browser_byte(fd, &a) || !browser_byte(fd, &b) || a != '\r' || b != '\n')
                return HTTP_ERR_RECV;
        }
        return HTTP_ERR_RECV;
    }
    if (length >= 0 && (uint32_t)length > cap) return HTTP_ERR_NOMEM;
    while (length < 0 || n < (uint32_t)length) {
        if (n == cap) {
            /* An unframed response may end at exactly the buffer limit. */
            uint8_t extra;
            if (!left_ms()) return HTTP_ERR_TIMEOUT;
            int got = http_recv(fd, &extra, 1, left_ms());
            if (got <= 0) return http_eof(fd) ? (int)n : HTTP_ERR_RECV;
            return HTTP_ERR_NOMEM;
        }
        uint32_t want = cap - n;
        if (want > 1024) want = 1024;
        if (length >= 0 && want > (uint32_t)length - n) want = (uint32_t)length - n;
        int got = left_ms() ? http_recv(fd, buf+n, (uint16_t)want, left_ms()) : -1;
        if (got <= 0) return length < 0 && http_eof(fd) ? (int)n : HTTP_ERR_RECV;
        n += (unsigned)got;
    }
    return (int)n;
}
int http_browser_get(const char *url, void *buf, uint32_t cap,
                     char *type, int type_cap, char *location, int location_cap, int *length)
{
    if (!browser_url_ok(url) || !buf || !cap || cap > HTTP_BROWSER_MAX_BODY ||
        !type || type_cap < 2 || !location || location_cap < 2 || !length)
        return HTTP_ERR_URL;
    *length = 0; type[0] = location[0] = 0;
    if (!cx()) return HTTP_ERR_NOMEM;
    parsed_url_t *pu = &cx()->pu;
    if (parse_url(url, pu) < 0) return HTTP_ERR_URL;
    g_deadline = get_ticks() + 3000u;
    int fd = -1, result = open_request(pu, "Accept-Encoding: identity\r\n", &fd);
    if (result < 0) {
        /* Keep certificate validation intact. Record the real failure, not the URL. */
        if (result == HTTP_ERR_TLS)
            klog(KLOG_WARN, "browser TLS: %s", tlsb_strerror(tlsb_last_error()));
        g_deadline = 0; return result;
    }
    char *h = cx()->hbuf;
    int n = read_headers(fd, pu->is_https, h, HTTP_MAX_HEADER);
    int status = 0;
    if (n < 2 || !((n >= 4 && !memcmp(h+n-4, "\r\n\r\n", 4)) ||
                    !memcmp(h+n-2, "\n\n", 2))) { result = HTTP_ERR_RECV; goto done; }
    for (int i=0; i<n; i++) if (!h[i]) { result=HTTP_ERR_RECV; goto done; }
    char code[8], te[64], cl[32], ce[64], loc[2048], ct[96];
    const char *p = h; while (*p && *p != ' ') p++;
    if (*p != ' ' || p[1] < '1' || p[1] > '5' ||
        p[2] < '0' || p[2] > '9' || p[3] < '0' || p[3] > '9' ||
        (p[4] != ' ' && p[4] != '\r' && p[4] != '\n')) { result = HTTP_ERR_RECV; goto done; }
    code[0]=p[1]; code[1]=p[2]; code[2]=p[3]; code[3]=0;
    status = (code[0]-'0')*100 + (code[1]-'0')*10 + code[2]-'0';
    hdr_value(h, "location:", loc, sizeof loc);
    hdr_value(h, "content-type:", ct, sizeof ct);
    if (strlen(loc) == sizeof loc - 1) { result = HTTP_ERR_NOMEM; goto done; }
    if ((int)strlen(loc) >= location_cap || (int)strlen(ct) >= type_cap) { result = HTTP_ERR_NOMEM; goto done; }
    strcpy(location, loc); strcpy(type, ct);
    if (status != 200) { result = status; goto done; }
    hdr_value(h, "content-length:", cl, sizeof cl);
    hdr_value(h, "transfer-encoding:", te, sizeof te);
    hdr_value(h, "content-encoding:", ce, sizeof ce);
    if ((ce[0] && (!hdr_is(ce, "identity") || strlen(ce)!=8)) ||
        (te[0] && (!hdr_is(te, "chunked") || strlen(te)!=7 || cl[0]))) { result = HTTP_ERR_RECV; goto done; }
    int length_value = -1;
    if (cl[0]) {
        unsigned v = 0;
        for (int i=0; cl[i]; i++) {
            if (cl[i]<'0' || cl[i]>'9' || v > cap / 10u) { result=HTTP_ERR_NOMEM; goto done; }
            v=v*10u+(unsigned)(cl[i]-'0');
            if (v > cap) { result=HTTP_ERR_NOMEM; goto done; }
        }
        length_value = (int)v;
    }
    result = browser_body(fd, buf, cap, length_value, te[0] != 0);
    if (result >= 0) { *length = result; result = status; }
done:
    if (pu->is_https) tlsb_close(fd); else tcp_close(fd);
    g_deadline = 0;
    return result;
}

static int stream_open_in_time(const char *url, http_stream_t *st);
int http_stream_open(const char *url, http_stream_t *st)
{
    memset(st, 0, sizeof *st);
    st->fd = -1;
    if(!cx()) return HTTP_ERR_NOMEM;
    g_deadline = get_ticks() + 2000u;          /* v0.9.18.12: 20 s for the whole open */
    int rc = stream_open_in_time(url, st);
    g_deadline = 0;
    return rc;
}

static int stream_open_in_time(const char *url, http_stream_t *st)
{
    parsed_url_t *pu = &cx()->pu;
    char *cur = cx()->url;
    char *hbuf = cx()->hbuf;
    strncpy(cur, url, (HTTP_PATH_MAX + 160) - 1); cur[(HTTP_PATH_MAX + 160) - 1] = 0;
    for(int depth = 0; depth < 6; depth++){
        if(parse_url(cur, pu) < 0) return HTTP_ERR_URL;
        int fd = -1;
        int oe = open_request_m(pu, "GET", "Icy-MetaData: 1\r\n", 0, 0, &fd);
        if(oe < 0) return oe;
        int hlen = read_headers(fd, pu->is_https, hbuf, HTTP_MAX_HEADER);
        if(!left_ms() && hlen < 4){ if(pu->is_https) tlsb_close(fd); else tcp_close(fd); return HTTP_ERR_TIMEOUT; }
        int status = 0, clen = -1, chunked = 0;
        parse_headers(hbuf, hlen, &status, &clen, &chunked);
        if(status == 301 || status == 302 || status == 303 || status == 307 || status == 308){
            char loc[HTTP_PATH_MAX];
            hdr_value(hbuf, "location:", loc, (int)sizeof loc);
            if(pu->is_https) tlsb_close(fd); else tcp_close(fd);
            if(!loc[0]) return HTTP_ERR_URL;
            if(loc[0] == '/'){
                int k = 0;
                const char *sch = pu->is_https ? "https://" : "http://";
                for(const char *q = sch; *q; q++) cur[k++] = *q;
                for(const char *q = pu->host; *q; q++) cur[k++] = *q;
                if(!((pu->is_https && pu->port == 443) || (!pu->is_https && pu->port == 80))){
                    char pn[8]; int d = 0; uint32_t v = pu->port; char t[8];
                    do { t[d++] = (char)('0' + v % 10); v /= 10; } while(v);
                    cur[k++] = ':'; while(d) pn[0] = t[--d], cur[k++] = pn[0];
                }
                for(const char *q = loc; *q && k < (HTTP_PATH_MAX + 160) - 1; q++) cur[k++] = *q;
                cur[k] = 0;
            } else { strncpy(cur, loc, (HTTP_PATH_MAX + 160) - 1); cur[(HTTP_PATH_MAX + 160) - 1] = 0; }
            continue;
        }
        st->fd = fd; st->tls = pu->is_https; st->status = status; st->chunked = chunked;
        char v[96];
        hdr_value(hbuf, "icy-metaint:", v, sizeof v);
        for(const char *q = v; *q >= '0' && *q <= '9'; q++) st->metaint = st->metaint * 10 + (uint32_t)(*q - '0');
        st->meta_left = st->metaint;
        hdr_value(hbuf, "content-type:", st->ctype, (int)sizeof st->ctype);
        hdr_value(hbuf, "icy-name:", st->name, (int)sizeof st->name);
        hdr_value(hbuf, "icy-br:", v, sizeof v);
        for(const char *q = v; *q >= '0' && *q <= '9'; q++) st->kbps = st->kbps * 10 + (*q - '0');
        if(status != 200){
            http_stream_close(st);
            st->status = status;
            return status > 0 ? status : HTTP_ERR_RECV;
        }
        return 200;
    }
    return HTTP_ERR_REDIRECT;
}

/* raw bytes off the connection, without waiting; -1 once it has closed */
static int stream_raw(http_stream_t *st, uint8_t *buf, int cap)
{
    if(st->fd < 0) return -1;
    if(st->tls) return tlsb_recv_nb(st->fd, buf, (uint32_t)cap);   /* v0.9.18.12: never waits */
    int a = tcp_rx_avail(st->fd);
    if(a < 0) return -1;
    if(a == 0) return 0;
    if(a > cap) a = cap;
    if(a > 65535) a = 65535;
    return tcp_recv(st->fd, buf, (uint16_t)a, 0);
}

/* The ICY title from a metadata block: StreamTitle='Artist - Song'; */
static void icy_meta(http_stream_t *st)
{
    st->meta[st->meta_have] = 0;
    const char *p = strstr(st->meta, "StreamTitle='");
    if(!p) return;
    p += 13;
    int k = 0;
    while(*p && !(p[0] == '\'' && (p[1] == ';' || !p[1])) && k < (int)sizeof st->title - 1)
        st->title[k++] = *p++;
    st->title[k] = 0;
    st->title_changes++;
}

int http_stream_read(http_stream_t *st, uint8_t *out, int cap)
{
    static uint8_t raw[4096];
    int got = 0;
    while(got < cap){
        /* what is left of the last raw read */
        if(st->raw_at >= st->raw_n){
            int want = (int)sizeof raw;
            int n = stream_raw(st, raw, want);
            if(n < 0){ if(!got) return -1; break; }
            if(n == 0) break;
            st->raw_n = n; st->raw_at = 0;
            st->bytes += (uint32_t)n;
        }
        uint8_t c = raw[st->raw_at];
        /* chunked: the size line, then that many bytes, then CRLF */
        if(st->chunked){
            if(st->chunk_state == 0){             /* reading the hex size */
                st->raw_at++;
                if(c == '\n'){ st->chunk_state = st->chunk_left ? 1 : 3; }
                else if(c == ';') st->chunk_state = 4;
                else if(c >= '0' && c <= '9') st->chunk_left = st->chunk_left * 16 + (uint32_t)(c - '0');
                else if(c >= 'a' && c <= 'f') st->chunk_left = st->chunk_left * 16 + (uint32_t)(c - 'a' + 10);
                else if(c >= 'A' && c <= 'F') st->chunk_left = st->chunk_left * 16 + (uint32_t)(c - 'A' + 10);
                continue;
            }
            if(st->chunk_state == 4){ st->raw_at++; if(c == '\n') st->chunk_state = st->chunk_left ? 1 : 3; continue; }
            if(st->chunk_state == 2){ st->raw_at++; if(c == '\n'){ st->chunk_state = 0; st->chunk_left = 0; } continue; }
            if(st->chunk_state == 3){ return got ? got : -1; }     /* the last chunk */
            if(st->chunk_left == 0){ st->chunk_state = 2; continue; }
        }
        /* how much of the raw buffer is body (not chunk framing) */
        int span = st->raw_n - st->raw_at;
        if(st->chunked && (uint32_t)span > st->chunk_left) span = (int)st->chunk_left;
        /* ICY: metaint audio bytes, a length byte, length*16 bytes of text */
        if(st->metaint){
            if(st->meta_len_next){
                st->meta_len_next = 0;
                st->meta_want = (uint32_t)c * 16u; st->meta_have = 0;
                st->raw_at++; if(st->chunked) st->chunk_left--;
                if(!st->meta_want) st->meta_left = st->metaint;
                continue;
            }
            if(st->meta_want){
                uint32_t k = (uint32_t)span < st->meta_want ? (uint32_t)span : st->meta_want;
                for(uint32_t i = 0; i < k; i++)
                    if(st->meta_have < (int)sizeof st->meta - 1) st->meta[st->meta_have++] = (char)raw[st->raw_at + i];
                st->raw_at += (int)k; if(st->chunked) st->chunk_left -= k;
                st->meta_want -= k;
                if(!st->meta_want){ icy_meta(st); st->meta_left = st->metaint; }
                continue;
            }
            if((uint32_t)span > st->meta_left) span = (int)st->meta_left;
        }
        if(span > cap - got) span = cap - got;
        memcpy(out + got, raw + st->raw_at, (size_t)span);
        got += span; st->raw_at += span;
        if(st->chunked) st->chunk_left -= (uint32_t)span;
        if(st->metaint){
            st->meta_left -= (uint32_t)span;
            if(!st->meta_left) st->meta_len_next = 1;
        }
    }
    return got;
}

void http_stream_close(http_stream_t *st)
{
    if(st->fd >= 0){ if(st->tls) tlsb_close(st->fd); else tcp_close(st->fd); }
    st->fd = -1;
}

/* net/tls_bear.c -- v0.9.12: HTTPS that real websites accept.

   net/tls.c (v0.6.8) speaks TLS 1.2 with ONE cipher suite, static-RSA key
   exchange with AES-128-CBC, and checks no certificate. Nearly every
   website has turned static RSA off -- GitHub among them -- so `wget
   https://...` failed, and where it worked anyone in between could have
   answered instead.

   This is BearSSL (third_party/bearssl, MIT): TLS 1.2 with ECDHE (X25519,
   P-256, P-384), AES-GCM and ChaCha20-Poly1305, and the certificate
   checked -- the chain up to one of Mozilla's root authorities
   (include/ca_roots.h), the name against the host asked for, and the
   dates against the clock. net/tls.c stays for the iPhone (lockdown pairs
   with a client certificate of its own); http.c uses this.

   v0.9.15.3: THREE connections at once, one slot each, found by the TCP
   socket (fd). Discord keeps its gateway open (a wss:// WebSocket) while
   sending a message is an https:// request -- two at the same time, and
   with one static engine the second reset the first. Each slot is the
   engine, its 33 KB buffer and the certificate checker; ~110 KB, static. */
#include "../include/tls_bear.h"
#include "../include/tcp.h"
#include "../include/string.h"
#include "../include/rtc.h"
#include "pit.h"
#include "../third_party/bearssl/inc/bearssl.h"
#include "../include/ca_roots.h"

extern void net_poll(void);

#define TLSB_SLOTS 7   /* v0.9.20.4: Discord alone may hold three (live, a request, a picture) */
typedef struct {
    br_ssl_client_context  sc;
    br_x509_minimal_context xc;
    unsigned char          iobuf[BR_SSL_BUFSIZE_BIDI];
    br_sslio_context       io;
    int                    fd;            /* -1: free */
    uint32_t               timeout_ms;
} tlsb_slot_t;
static tlsb_slot_t g_s[TLSB_SLOTS] = { { .fd = -1 }, { .fd = -1 }, { .fd = -1 }, { .fd = -1 }, { .fd = -1 }, { .fd = -1 }, { .fd = -1 } };
/* BearSSL's last error, or ours. v0.9.20.2: one per task -- a download in
   the background must not hand its error to the app in front. */
extern int task_current(void) __attribute__((weak));
static int         g_errs[16];
static int *err_here(void) { int t = task_current ? task_current() : 0; return &g_errs[t > 0 && t < 16 ? t : 0]; }
#define g_err (*err_here())
static uint32_t    g_hs_ms = 15000;       /* v0.9.18.12: the handshake's wait */
void tlsb_set_handshake_ms(uint32_t ms) { g_hs_ms = ms ? ms : 15000; }

static tlsb_slot_t *slot_of(int fd)
{
    if (fd < 0) return 0;
    for (int i = 0; i < TLSB_SLOTS; i++) if (g_s[i].fd == fd) return &g_s[i];
    return 0;
}

/* ── the transport: net/tcp.c ─────────────────────────────────────── */

static int low_read(void *ctx, unsigned char *buf, size_t len)
{
    tlsb_slot_t *t = (tlsb_slot_t *)ctx;
    int fd = t->fd;
    uint32_t start = boot_ms();
    if (len > 4096) len = 4096;
    for (;;) {
        int r = tcp_recv(fd, buf, (uint16_t)len, 200);
        if (r > 0) return r;
        if (r < 0 || tcp_eof(fd)) return -1;
        if (boot_ms() - start > t->timeout_ms) return -1;
    }
}

static int low_write(void *ctx, const unsigned char *buf, size_t len)
{
    int fd = ((tlsb_slot_t *)ctx)->fd;
    if (len > 1400) len = 1400;
    int r = tcp_send(fd, buf, (uint16_t)len);
    return r < 0 ? -1 : (int)len;
}

/* ── entropy and the date ─────────────────────────────────────────── */

static int has_rdrand(void)
{
    uint32_t a = 1, b, c, d;
    __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "=c"(c), "=d"(d));
    return (c >> 30) & 1;
}

void tlsb_entropy(unsigned char out[32]);
static void seed(tlsb_slot_t *t)
{
    unsigned char out[32];
    tlsb_entropy(out);
    br_ssl_engine_inject_entropy(&t->sc.eng, out, sizeof out);
}
/* v0.9.15.2: the same 32 bytes for others (Discord's RSA key) */
void tlsb_entropy(unsigned char out[32])
{
    /* RDRAND when the CPU has it (the HP's does), plus the cycle counter
       sampled across PIT ticks -- timing jitter -- all through SHA-256.
       BearSSL refuses to run without being seeded (BR_ERR_NO_RANDOM), so
       a missing seed is a refusal, never a predictable key. */
    br_sha256_context h;
    br_sha256_init(&h);
    if (has_rdrand()) {
        for (int i = 0; i < 16; i++) {
            uint32_t v = 0; unsigned char ok = 0;
            for (int t = 0; t < 10 && !ok; t++)
                __asm__ volatile("rdrand %0; setc %1" : "=r"(v), "=qm"(ok));
            br_sha256_update(&h, &v, sizeof v);
        }
    }
    for (int i = 0; i < 64; i++) {
        uint32_t lo, hi, t0 = boot_ms();
        while (boot_ms() == t0 && i < 8) { }    /* a few on a tick edge */
        __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
        br_sha256_update(&h, &lo, sizeof lo);
        br_sha256_update(&h, &hi, sizeof hi);
    }
    br_sha256_out(&h, out);
}

/* Days since 1 January of year 0 (proleptic Gregorian), as BearSSL counts */
static uint32_t days_since_0(uint32_t y, uint32_t m, uint32_t d)
{
    static const uint16_t cum[12] = {0,31,59,90,120,151,181,212,243,273,304,334};
    uint32_t yy = y;      /* years 0 .. y-1 */
    uint32_t days = yy * 365u + (yy + 3u) / 4u - (yy + 99u) / 100u + (yy + 399u) / 400u;
    days += cum[(m >= 1 && m <= 12) ? m - 1 : 0];
    int leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    if (leap && m > 2) days++;
    return days + (d ? d - 1 : 0);
}

/* ── the API ──────────────────────────────────────────────────────── */

int tlsb_connect(int fd, const char *host)
{
    g_err = 0;
    /* a slot left behind by a socket number now reused is that socket's */
    tlsb_slot_t *t = slot_of(fd);
    for (int i = 0; !t && i < TLSB_SLOTS; i++) if (g_s[i].fd < 0) t = &g_s[i];
    if (!t) { g_err = TLSB_E_BUSY; return -1; }
    t->fd = fd;
    t->timeout_ms = g_hs_ms;
    br_ssl_client_init_full(&t->sc, &t->xc, CA_ROOTS, CA_ROOTS_NUM);
    br_ssl_engine_set_buffer(&t->sc.eng, t->iobuf, sizeof t->iobuf, 1);

    /* The clock, for "not yet valid" and "expired". The RTC says local
       time; a few hours either way does not matter to a check in days. */
    {
        uint8_t h, mi, s, d, mo; uint16_t y;
        rtc_get_time(&h, &mi, &s); rtc_get_date(&d, &mo, &y);
        if (y < 2024) { g_err = TLSB_E_CLOCK; t->fd = -1; return -1; }
        br_x509_minimal_set_time(&t->xc, days_since_0(y, mo, d), (uint32_t)h * 3600u + mi * 60u + s);
    }
    seed(t);
    if (!br_ssl_client_reset(&t->sc, host, 0)) {
        g_err = br_ssl_engine_last_error(&t->sc.eng);
        t->fd = -1;
        return -1;
    }
    br_sslio_init(&t->io, &t->sc.eng, low_read, t, low_write, t);
    /* The handshake happens on the first flush: push it now, so a refused
       certificate is an error here and not on the first read. The slot
       stays taken until tlsb_close(), which every caller does on failure. */
    if (br_sslio_flush(&t->io) < 0) {
        g_err = br_ssl_engine_last_error(&t->sc.eng);
        if (!g_err) g_err = TLSB_E_IO;
        return -1;
    }
    return 0;
}

int tlsb_send(int fd, const void *data, uint32_t len)
{
    tlsb_slot_t *t = slot_of(fd);
    if (!t) { g_err = TLSB_E_IO; return -1; }
    if (br_sslio_write_all(&t->io, data, len) < 0 || br_sslio_flush(&t->io) < 0) {
        g_err = br_ssl_engine_last_error(&t->sc.eng);
        return -1;
    }
    return (int)len;
}

/* Bytes read; -1 when the connection is over (closed or failed). */
int tlsb_recv(int fd, void *buf, uint32_t len, uint32_t timeout_ms)
{
    tlsb_slot_t *t = slot_of(fd);
    if (!t) return -1;
    t->timeout_ms = timeout_ms ? timeout_ms : 15000;
    int r = br_sslio_read(&t->io, buf, len);
    if (r < 0) {
        int e = br_ssl_engine_last_error(&t->sc.eng);
        if (e) g_err = e;
        return -1;
    }
    return r;
}

/* v0.9.15.2: 1 when a read will not wait long -- decrypted data, or bytes
   of a record already here; -1 when the connection is gone */
int tlsb_pending(int fd)
{
    tlsb_slot_t *t = slot_of(fd);
    if (!t) return -1;
    unsigned st = br_ssl_engine_current_state(&t->sc.eng);
    if (st == BR_SSL_CLOSED) return -1;
    if (st & BR_SSL_RECVAPP) return 1;
    int a = tcp_rx_avail(fd);
    return a < 0 ? -1 : a > 0;
}

/* v0.9.18.12: a read that never waits, for a stream read from a kpoll
   client (internet radio). tlsb_pending() says 1 as soon as ONE byte of
   a record is in, and tlsb_recv() then waits for the whole record --
   up to 16 KB, a second of a 128 kb/s station, every time -- so the
   desktop froze on any https:// station. This drives BearSSL's engine
   directly: whatever bytes TCP has go in, whatever plain text is ready
   comes out, and nothing waits. 0: nothing yet; -1: the connection is
   over. */
int tlsb_recv_nb(int fd, void *buf, uint32_t len)
{
    tlsb_slot_t *t = slot_of(fd);
    if (!t) return -1;
    br_ssl_engine_context *e = &t->sc.eng;
    for (int guard = 0; guard < 64; guard++) {
        unsigned st = br_ssl_engine_current_state(e);
        if (st == BR_SSL_CLOSED) {
            int er = br_ssl_engine_last_error(e);
            if (er) g_err = er;
            return -1;
        }
        if (st & BR_SSL_SENDREC) {               /* an alert or a renegotiation answer */
            size_t n; unsigned char *b = br_ssl_engine_sendrec_buf(e, &n);
            if (n > 1400) n = 1400;
            if (tcp_send(fd, b, (uint16_t)n) < 0) return -1;
            br_ssl_engine_sendrec_ack(e, n);
            continue;
        }
        if (st & BR_SSL_RECVAPP) {
            size_t n; unsigned char *b = br_ssl_engine_recvapp_buf(e, &n);
            if (n > len) n = len;
            memcpy(buf, b, n);
            br_ssl_engine_recvapp_ack(e, n);
            return (int)n;
        }
        if (st & BR_SSL_RECVREC) {
            int a = tcp_rx_avail(fd);
            if (a < 0) return -1;
            if (a == 0) return tcp_eof(fd) ? -1 : 0;
            size_t n; unsigned char *b = br_ssl_engine_recvrec_buf(e, &n);
            if ((size_t)a < n) n = (size_t)a;
            if (n > 4096) n = 4096;
            int r = tcp_recv(fd, b, (uint16_t)n, 0);
            if (r < 0) return -1;
            if (r == 0) return 0;
            br_ssl_engine_recvrec_ack(e, (size_t)r);
            continue;
        }
        return 0;
    }
    return 0;
}

int tlsb_eof(int fd)
{
    tlsb_slot_t *t = slot_of(fd);
    if (!t) return 1;
    unsigned st = br_ssl_engine_current_state(&t->sc.eng);
    return (st & BR_SSL_CLOSED) && !(st & BR_SSL_RECVAPP);
}

void tlsb_close(int fd)
{
    tlsb_slot_t *t = slot_of(fd);
    if (t) {
        /* a close_notify only on a connection that got that far: on a
           dead socket br_sslio_close would wait the full timeout */
        /* v0.9.18.12: say close_notify, but do not wait for the other
           side's. br_sslio_close() reads until the server's close_notify
           arrives, throwing away what comes before it -- and a radio
           station never stops sending, so each read succeeded, the 1 s
           timeout never ran out, and stopping or changing an https://
           station froze the machine for good. */
        br_ssl_engine_context *e = &t->sc.eng;
        if (br_ssl_engine_current_state(e) != BR_SSL_CLOSED) {
            br_ssl_engine_close(e);
            for (int g = 0; g < 8; g++) {
                if (!(br_ssl_engine_current_state(e) & BR_SSL_SENDREC)) break;
                size_t n; unsigned char *b = br_ssl_engine_sendrec_buf(e, &n);
                if (n > 1400) n = 1400;
                if (tcp_send(fd, b, (uint16_t)n) < 0) break;
                br_ssl_engine_sendrec_ack(e, n);
            }
        }
        t->fd = -1;
    }
    tcp_close(fd);
}

int tlsb_open_count(void)
{
    int n = 0;
    for (int i = 0; i < TLSB_SLOTS; i++) n += g_s[i].fd >= 0;
    return n;
}

int tlsb_last_error(void) { return g_err; }

const char *tlsb_strerror(int e)
{
    switch (e) {
    case 0:                          return "no error";
    case TLSB_E_CLOCK:               return "the clock is wrong (before 2024): certificates can't be checked";
    case TLSB_E_IO:                  return "the connection closed during the handshake";
    case TLSB_E_BUSY:                return "too many secure connections open at once";
    case BR_ERR_X509_EXPIRED:        return "the site's certificate has expired (or the clock is wrong)";
    case BR_ERR_X509_NOT_TRUSTED:    return "the site's certificate is not from a trusted authority";
    case BR_ERR_X509_BAD_SERVER_NAME:return "the certificate is for a different site";
    case BR_ERR_X509_BAD_SIGNATURE:  return "the certificate's signature is wrong";
    case BR_ERR_BAD_VERSION:
    case BR_ERR_BAD_CIPHER_SUITE:    return "the site wants a TLS version or cipher HavenDOS doesn't speak";
    case BR_ERR_NO_RANDOM:           return "no randomness to make keys with";
    }
    if (e >= BR_ERR_RECV_FATAL_ALERT) return "the site ended the handshake (an alert)";
    if (e >= BR_ERR_SEND_FATAL_ALERT) return "HavenDOS ended the handshake (an alert)";
    if (e >= 32 && e < 64)            return "the site's certificate could not be checked";
    return "the secure connection failed";
}

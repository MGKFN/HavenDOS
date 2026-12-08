/* net/ws.c -- a WebSocket client (RFC 6455), v0.9.15.2.
 *
 * For Discord: its QR-code login (remote auth) first, then the gateway.
 * ws:// over TCP or wss:// over TLS (net/tls_bear.c -- one TLS connection
 * at a time, so one WebSocket at a time). Text messages only out; text or
 * binary in; pings answered; fragments joined. Frames we send are masked,
 * as a client's must be.
 */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/tcp.h"
#include "../include/tls_bear.h"
#include "../include/dns.h"
#include "../include/ws.h"
#include "pit.h"

static int g_fd = -1, g_tls;
static int g_close_code, g_trunc;       /* v0.9.15.3 */
static uint32_t g_mask_state = 0x9E3779B9u;

static int raw_send(const void *p, uint32_t n)
{
    if (g_tls) return tlsb_send(g_fd, p, n);
    const char *c = (const char *)p;
    while (n) {
        uint16_t k = n > 1400 ? 1400 : (uint16_t)n;
        if (tcp_send(g_fd, c, k) < 0) return -1;
        c += k; n -= k;
    }
    return 0;
}
/* exactly n bytes, or -1 */
static int raw_read(void *p, uint32_t n, uint32_t timeout_ms)
{
    char *c = (char *)p;
    uint32_t start = boot_ms();
    while (n) {
        int r = g_tls ? tlsb_recv(g_fd, c, n, timeout_ms)
                      : tcp_recv(g_fd, c, (uint16_t)(n > 4096 ? 4096 : n), 200);
        if (r < 0) return -1;
        if (r == 0) {
            if (g_tls || tcp_eof(g_fd)) return -1;
            if (boot_ms() - start > timeout_ms) return -1;
            continue;
        }
        c += r; n -= (uint32_t)r;
    }
    return 0;
}

static void b64(const uint8_t *in, int n, char *out)
{
    static const char *t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int o = 0;
    for (int i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? (uint32_t)in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
        out[o++] = t[v >> 18 & 63]; out[o++] = t[v >> 12 & 63];
        out[o++] = i + 1 < n ? t[v >> 6 & 63] : '=';
        out[o++] = i + 2 < n ? t[v & 63] : '=';
    }
    out[o] = 0;
}

int ws_open(const char *url, const char *origin, const char *extra)
{
    char host[128], path[256];
    uint16_t port;
    int tls;
    if (!strncmp(url, "wss://", 6)) { tls = 1; url += 6; port = 443; }
    else if (!strncmp(url, "ws://", 5)) { tls = 0; url += 5; port = 80; }
    else return WS_E_URL;
    int h = 0;
    while (*url && *url != '/' && *url != ':' && h < 127) host[h++] = *url++;
    host[h] = 0;
    if (*url == ':') { url++; port = 0; while (*url >= '0' && *url <= '9') port = (uint16_t)(port * 10 + (*url++ - '0')); }
    int p = 0;
    if (*url != '/') path[p++] = '/';
    while (*url && p < 255) path[p++] = *url++;
    path[p] = 0;

    ws_close();
    g_close_code = 0;
    uint32_t ip = dns_resolve(host);
    if (!ip) ip = dns_resolve(host);
    if (!ip) return WS_E_DNS;
    int fd = -1;
    for (int t = 0; t < 3 && fd < 0; t++) {
        if (t) sleep_ms(1000);
        fd = tcp_connect(ip, port);
        if (fd < 0) continue;
        if (tls && tlsb_connect(fd, host) != 0) {
            tlsb_close(fd); fd = -1;
            if (tlsb_last_error() != TLSB_E_IO) return WS_E_TLS;
        }
    }
    if (fd < 0) return WS_E_CONNECT;
    g_fd = fd; g_tls = tls;

    uint8_t key[16]; char k64[28];
    for (int i = 0; i < 16; i++) { g_mask_state = g_mask_state * 1664525u + 1013904223u + boot_ms(); key[i] = (uint8_t)(g_mask_state >> 24); }
    b64(key, 16, k64);
    static char req[1024]; int n = 0;
    #define PUT(s) for (const char *_q = (s); *_q && n < (int)sizeof req - 1; _q++) req[n++] = *_q
    PUT("GET "); PUT(path); PUT(" HTTP/1.1\r\nHost: "); PUT(host);
    PUT("\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: "); PUT(k64);
    PUT("\r\nSec-WebSocket-Version: 13\r\nUser-Agent: HavenDOS\r\n");
    if (origin) { PUT("Origin: "); PUT(origin); PUT("\r\n"); }
    if (extra) PUT(extra);
    PUT("\r\n");
    #undef PUT
    if (raw_send(req, (uint32_t)n) < 0) { ws_close(); return WS_E_IO; }
    /* the answer, to the blank line */
    static char hb[2048]; int hl = 0;
    while (hl < (int)sizeof hb - 1) {
        if (raw_read(&hb[hl], 1, 15000) < 0) { ws_close(); return WS_E_IO; }
        hl++;
        if (hl >= 4 && !memcmp(&hb[hl - 4], "\r\n\r\n", 4)) break;
    }
    hb[hl] = 0;
    if (strncmp(hb, "HTTP/1.1 101", 12)) { ws_close(); return WS_E_REFUSED; }
    return 0;
}

int ws_is_open(void) { return g_fd >= 0; }
/* v0.9.15.3: the code in the server's close frame (Discord's 4004 = bad
   token), 0 when the connection just dropped */
int ws_close_code(void) { return g_close_code; }
/* v0.9.15.3: 1 when the last message was longer than the buffer */
int ws_truncated(void) { return g_trunc; }

static int send_frame(int op, const void *data, uint32_t len)
{
    if (g_fd < 0) return WS_E_IO;
    uint8_t h[14]; int n = 0;
    h[n++] = (uint8_t)(0x80 | op);
    if (len < 126) h[n++] = (uint8_t)(0x80 | len);
    else if (len < 65536) { h[n++] = 0x80 | 126; h[n++] = (uint8_t)(len >> 8); h[n++] = (uint8_t)len; }
    else { h[n++] = 0x80 | 127; for (int i = 7; i >= 0; i--) h[n++] = i < 4 ? (uint8_t)(len >> (i * 8)) : 0; }
    g_mask_state = g_mask_state * 1664525u + 1013904223u + boot_ms();
    uint8_t m[4] = { (uint8_t)(g_mask_state >> 24), (uint8_t)(g_mask_state >> 16), (uint8_t)(g_mask_state >> 8), (uint8_t)g_mask_state };
    memcpy(&h[n], m, 4); n += 4;
    static uint8_t buf[16384];
    if (len + (uint32_t)n > sizeof buf) return WS_E_IO;
    memcpy(buf, h, (size_t)n);
    for (uint32_t i = 0; i < len; i++) buf[n + i] = ((const uint8_t *)data)[i] ^ m[i & 3];
    return raw_send(buf, len + (uint32_t)n) < 0 ? WS_E_IO : 0;
}

int ws_send_text(const char *s) { return send_frame(1, s, (uint32_t)strlen(s)); }

int ws_poll(char *buf, int cap)
{
    if (g_fd < 0) return WS_E_IO;
    int have = g_tls ? tlsb_pending(g_fd) : tcp_rx_avail(g_fd);
    if (have < 0) { ws_close(); return WS_E_CLOSED; }
    if (have == 0) return WS_NONE;
    int total = 0;
    g_trunc = 0;
    for (;;) {
        uint8_t h[2];
        if (raw_read(h, 2, 15000) < 0) { ws_close(); return WS_E_IO; }
        int fin = h[0] & 0x80, op = h[0] & 15;
        uint64_t len = h[1] & 127;
        if (len == 126) { uint8_t e[2]; if (raw_read(e, 2, 15000) < 0) { ws_close(); return WS_E_IO; } len = (uint64_t)e[0] << 8 | e[1]; }
        else if (len == 127) { uint8_t e[8]; if (raw_read(e, 8, 15000) < 0) { ws_close(); return WS_E_IO; } len = 0; for (int i = 0; i < 8; i++) len = len << 8 | e[i]; }
        uint8_t mk[4] = { 0, 0, 0, 0 };
        int masked = h[1] & 0x80;
        if (masked && raw_read(mk, 4, 15000) < 0) { ws_close(); return WS_E_IO; }
        if (op >= 8) {                       /* control: ping, pong, close */
            uint8_t c[125];
            if (len > 125 || raw_read(c, (uint32_t)len, 15000) < 0) { ws_close(); return WS_E_IO; }
            if (masked) for (uint32_t i = 0; i < len; i++) c[i] ^= mk[i & 3];
            if (op == 9) send_frame(10, c, (uint32_t)len);
            if (op == 8) {
                g_close_code = len >= 2 ? c[0] << 8 | c[1] : 1005;
                send_frame(8, c, len >= 2 ? 2 : 0); ws_close(); return WS_E_CLOSED;
            }
            if (!total && op != 0) return WS_NONE;
            continue;
        }
        /* data: read what fits, drop the rest */
        uint64_t keep = (uint64_t)(cap - 1 - total) < len ? (uint64_t)(cap - 1 - total) : len;
        if (keep < len) g_trunc = 1;
        if (raw_read(buf + total, (uint32_t)keep, 15000) < 0) { ws_close(); return WS_E_IO; }
        for (uint64_t r = keep; r < len; ) {
            char junk[256]; uint32_t k = len - r > sizeof junk ? sizeof junk : (uint32_t)(len - r);
            if (raw_read(junk, k, 15000) < 0) { ws_close(); return WS_E_IO; }
            r += k;
        }
        if (masked) for (uint64_t i = 0; i < keep; i++) buf[total + i] ^= (char)mk[i & 3];
        total += (int)keep;
        if (fin) break;
    }
    buf[total] = 0;
    return total;
}

/* v0.9.15.3: a close frame with a code, then close. Discord ends a
   session on 1000/1001 and keeps it resumable on anything else. */
void ws_shutdown(int code)
{
    if (g_fd < 0) return;
    uint8_t c[2] = { (uint8_t)(code >> 8), (uint8_t)code };
    send_frame(8, c, 2);
    ws_close();
}

void ws_close(void)
{
    if (g_fd < 0) return;
    if (g_tls) tlsb_close(g_fd); else tcp_close(g_fd);
    g_fd = -1;
}

const char *ws_strerror(int e)
{
    switch (e) {
    case WS_E_URL: return "a bad address";
    case WS_E_DNS: return "the name did not resolve (no network?)";
    case WS_E_CONNECT: return "could not connect";
    case WS_E_TLS: return "the secure connection failed";
    case WS_E_REFUSED: return "the server refused the WebSocket";
    case WS_E_CLOSED: return "the server closed the connection";
    default: return "the connection broke";
    }
}

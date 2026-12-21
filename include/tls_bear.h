#pragma once
#include "types.h"

/* v0.9.12 -- HTTPS with BearSSL (net/tls_bear.c): TLS 1.2, ECDHE, AES-GCM /
   ChaCha20-Poly1305, the certificate checked against Mozilla's roots, the
   host name and the date. v0.9.15.3: three connections at once. */
#define TLSB_E_CLOCK  1000   /* RTC before 2024: dates can't be checked */
#define TLSB_E_IO     1001   /* the TCP connection went away mid-handshake */
#define TLSB_E_BUSY   1002   /* v0.9.15.3: all three slots in use */

int  tlsb_connect(int fd, const char *host);      /* 0, or -1 (tlsb_last_error) */
int  tlsb_send(int fd, const void *data, uint32_t len);
int  tlsb_recv(int fd, void *buf, uint32_t len, uint32_t timeout_ms);
int  tlsb_eof(int fd);
void tlsb_close(int fd);
int  tlsb_last_error(void);
const char *tlsb_strerror(int e);

/* v0.9.15.2 */
void tlsb_set_handshake_ms(uint32_t ms);          /* v0.9.18.12: 0 = the usual 15 s */
int  tlsb_recv_nb(int fd, void *buf, uint32_t len);   /* v0.9.18.12: never waits; 0 none yet, -1 over */
int  tlsb_pending(int fd);                        /* 1 data near, 0 none, -1 gone */
void tlsb_entropy(unsigned char out[32]);         /* RDRAND + TSC jitter, hashed */

/* v0.9.15.3 */
int  tlsb_open_count(void);                       /* slots in use */

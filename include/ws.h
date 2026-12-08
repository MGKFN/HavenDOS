#pragma once
#include "types.h"

/* v0.9.15.2 -- a WebSocket client (net/ws.c), one connection at a time */
#define WS_NONE        (-100)  /* ws_poll: nothing yet */
#define WS_E_URL       (-1)
#define WS_E_DNS       (-2)
#define WS_E_CONNECT   (-3)
#define WS_E_TLS       (-4)
#define WS_E_REFUSED   (-5)
#define WS_E_IO        (-6)
#define WS_E_CLOSED    (-7)

/* ws:// or wss://; origin and extra header lines (each ending CRLF) may be 0 */
int  ws_open(const char *url, const char *origin, const char *extra);
int  ws_is_open(void);
int  ws_send_text(const char *s);
/* a whole message into buf (length >= 0), WS_NONE, or a WS_E_* (closed) */
int  ws_poll(char *buf, int cap);
void ws_close(void);
void ws_shutdown(int code); /* v0.9.15.3: a close frame, then close */
int  ws_close_code(void);   /* v0.9.15.3: the server's close code, 0 if none */
int  ws_truncated(void);    /* v0.9.15.3: the last message did not fit */
const char *ws_strerror(int e);

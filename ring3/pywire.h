/* ring3/pywire.h -- what the Python interpreter of ring 3 (ring3/pyhost.c)
   asks for besides the table every native app has. int 0x80 with one of
   these in eax; shell/appgate.inc answers, and only to the interpreter: an
   app that calls them itself gets -1. */
#ifndef PYWIRE_H
#define PYWIRE_H
#include <stdint.h>

#define PYW_SYS    0x210u
#define PYW_START  0x210u            /* (pyw_start_t *): what to run */
#define PYW_STAT   0x211u            /* (name) -> 0 nothing, 1 a file, 2 a folder */
#define PYW_READ   0x212u            /* (name, buf, cap) -> bytes, -1 */
#define PYW_OUT    0x213u            /* (text, n): what it prints, and why it stopped */
#define PYW_WHEEL  0x214u            /* (on): the wheel as a wheel, not as Up and Down */
#define PYW_HTTP   0x215u            /* (url, buf, cap, pyw_http_t *) */
#define PYW_END    0x216u

/* Names are in the app's own folder, "DATA/" in front for what it saved. */
typedef struct { char main[32]; int32_t net; } pyw_start_t;
typedef struct { int32_t rc, status, len; char why[96]; } pyw_http_t;
#endif

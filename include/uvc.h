#pragma once
/* uvc.h -- webcams (USB Video Class), v0.9.21. usb/uvc.c */
#include "types.h"

#define UVC_MODES 40
typedef struct {
    uint16_t w, h;
    uint8_t  mjpeg;                  /* else YUY2 */
    uint8_t  fmt, frm;               /* the numbers the camera calls them by */
    uint32_t interval;               /* the fastest up to 30 pictures a second, in 100 ns */
    uint32_t most;                   /* bytes of its biggest picture */
} uvc_mode_t;

typedef struct {
    uint8_t vs_if, version10;        /* the streaming interface; version10: 26 bytes of settings, not 34 */
    uint16_t bcd;
    int nmode; uvc_mode_t mode[UVC_MODES];
    int nalt; struct { uint8_t alt, ep; uint16_t bytes; } alt[16];      /* bytes: in one service interval */
    uint8_t bulk;                    /* it sends in bulk: not supported */
} uvc_desc_t;

/* What is in a configuration descriptor: 1 a camera, 0 none. No I/O. */
int  uvc_parse(const uint8_t *b, uint32_t len, int highspeed, uvc_desc_t *out);

/* Puts packets together to pictures. No I/O. */
typedef struct {
    uint8_t *buf[2]; uint32_t cap, n, done_n; int cur;       /* buf[cur] is being filled, the other is the last whole one */
    int fid, bad, started, mjpeg; uint32_t whole, seq, broken;
} uvc_asm_t;
int  uvc_packet(uvc_asm_t *a, const uint8_t *p, int n);      /* 1: a picture became whole: buf[!cur], done_n bytes */

/* The camera. All of it is called by the Camera app, and only while it is
   open: a camera that nobody looks at is off. */
int  uvc_find(void);                                         /* 1 there is one (also after it was plugged in just now) */
const char *uvc_name(void);
const uvc_desc_t *uvc_info(void);
int  uvc_start(int mode, const char **why);                  /* 1 on */
void uvc_stop(void);
int  uvc_running(void);
int  uvc_poll(const uint8_t **pic, uint32_t *n);             /* 1: a new picture, good until the next call; 0 none; -1 the camera is gone */

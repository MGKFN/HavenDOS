/* include/dctext.h -- v0.9.20.4: Discord's text (shell/dctext.c): every
 * emoji, message formatting laid out and drawn, and what is typed turned
 * into what Discord wants. No network and no window of its own, so
 * tests/test_dctext.c runs all of it on the PC. */
#pragma once
#include "types.h"

/* ── emoji ── */
int         emo_init(void);                       /* 0: ready. Unpacks at the first call. */
int         emo_count(void);
int         emo_match(const char *p, int *len);   /* the emoji UTF-8 text starts with, or -1 */
int         emo_by_name(const char *s, int n);    /* "thumbsup" -> its number, or -1 */
const char *emo_names(int i);                     /* "+1,thumbsup" */
int         emo_name(int i, char *o, int cap);    /* the first of them */
int         emo_utf8(int i, char *o);             /* o: 40 bytes; the length */
int         emo_cat(int i);                       /* 0..8, as tools/make_emoji.py */
/* does one of its names contain s? 2: one starts with it */
int         emo_like(int i, const char *s, int n);
/* drawn on the current window's canvas, inside x0,y0..x1,y1 */
void        emo_draw(int i, int x, int y, int sz, int x0, int y0, int x1, int y1);

/* ── small things ── */
int      dc_u8(const char *p, uint32_t *cp);      /* one code point; its length in bytes */
int      dc_u8_put(uint32_t cp, char *o);
/* what the font can show of a code point: ascii 0 allows Latin-1 letters */
int      dc_cp(char *o, int n, int cap, uint32_t cp, int ascii);
uint64_t dc_id(const char *s);
uint32_t dc_id_unix(uint64_t id);                 /* when a Discord id was made */
uint32_t dc_iso_unix(const char *s);              /* "2026-12-07T17:05:31..." ; 0 if not one */
typedef struct { int y, mo, d, h, mi, wd; } dc_date_t;   /* mo 1..12, wd 0 Sunday */
void     dc_date(uint32_t unix_s, int tz_min, dc_date_t *o);
uint32_t dc_unix(int y, int mo, int d, int h, int mi, int s);
extern const char *const dc_months[12];
extern const char *const dc_days[7];
/* permissions: a channel's overwrites, one at a time */
typedef struct { uint64_t base, ev_d, ev_a, ro_d, ro_a, me_d, me_a; } dc_perm_t;
#define DCP_ADMIN   (1ull << 3)
#define DCP_REACT   (1ull << 6)
#define DCP_VIEW    (1ull << 10)
#define DCP_SEND    (1ull << 11)
#define DCP_MANAGE  (1ull << 13)
#define DCP_ATTACH  (1ull << 15)
#define DCP_PIN     (1ull << 51)
uint64_t dc_perms(const dc_perm_t *p);

/* ── formatted text ── */
typedef struct {
    /* the name behind an id: kind '@' a person, '#' a channel, '&' a role */
    int  (*name)(int kind, const char *id, char *out, int cap);
    void (*emoji)(const char *id, const char *name, int x, int y, int sz);
    /* a place that can be clicked: 'u' a link, '#', '@', '|' a spoiler */
    void (*hit)(int x, int y, int w, int h, int kind, const char *arg, int len);
    uint32_t fg, bg;
    int      open;                     /* spoilers shown */
    int      tz;                       /* minutes to add to UTC */
    uint32_t now;                      /* UTC */
    int      x0, y0, x1, y1;           /* what is on the screen */
    const char *tail;                  /* "(edited)", after the text */
} rt_host_t;
/* n bytes at s, w wide with letters of px; draw 0 only measures. The height. */
int rt_text(const rt_host_t *h, const char *s, int n, int x, int y, int w, int px, int draw);

/* Plain text: DCT_LINE one line, for a notification or a quote; DCT_COPY
   for the clipboard; DCT_EDIT for the field, so that dc_compose() makes
   the same message of it again. */
enum { DCT_LINE, DCT_COPY, DCT_EDIT };
int dc_plain(const rt_host_t *h, const char *s, char *o, int cap, int how);
/* What was typed, as Discord wants it: :name: becomes the emoji, @Name and
   #name what find() answers for them (find(kind, at, &len, out, cap): 1
   when text at `at` is known, len of it used). Not inside `code`. */
typedef int (*dc_find_t)(int kind, const char *at, int *len, char *out, int cap);
int dc_compose(const char *in, char *o, int cap, dc_find_t find);
/* s as the inside of a JSON string */
int dc_json(const char *s, char *o, int cap);
/* for a URL: everything but letters, digits and -_.~ as %XX */
int dc_url(const char *s, char *o, int cap);

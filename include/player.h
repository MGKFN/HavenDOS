#pragma once
#include "types.h"
#include "string.h"
/* shell/player.c -- what plays music: a queue of files (MP3, WAV), the
   one that is playing, and its position. v0.9.17.

   The music keeps playing with no window open: the decoder is the
   mixer's stream (include/sound.h) and runs from kernel_poll(), and
   the next file is loaded from there when one ends. The Music app and
   the `play` command are two ways of driving it. */

#define PLAYER_STOPPED 0
#define PLAYER_PLAYING 1
#define PLAYER_PAUSED  2

#define PLAYER_QMAX    512

/* the queue */
void player_queue_clear(void);
int  player_queue_add(const char *path);          /* its index, or -1 */
int  player_queue_count(void);
const char *player_queue_path(int i);

/* playing */
int  player_play_index(int i);                    /* 0, or -1 (player_error() says why) */
int  player_play_file(const char *path);          /* a queue of one */
void player_toggle(void);                         /* play/pause */
void player_stop(void);
void player_next(void);
void player_prev(void);                           /* restarts the track if past 3 s */
void player_seek_ms(uint32_t ms);
void player_set_shuffle(int on);
int  player_shuffle(void);
void player_set_repeat(int mode);                 /* 0 off, 1 all, 2 one */
int  player_repeat(void);

int  player_state(void);
int  player_index(void);                          /* in the queue, -1 when nothing */
uint32_t player_pos_ms(void);
uint32_t player_len_ms(void);
const char *player_title(void);                   /* the tag's, or the file name */
const char *player_artist(void);
const char *player_album(void);
const char *player_format(void);                  /* "MP3 192 kb/s, 44.1 kHz" */
const char *player_error(void);
uint32_t player_changes(void);                    /* counts track/state changes, for redraws */

/* v0.9.18.9: internet radio. shell/radio.c connects and feeds the bytes;
   begin returns an id that changes with every station, so radio.c can
   tell that the player has moved on (stopped, or a song from the
   library) and hang up. */
int  player_radio_begin(const char *station);      /* the id, or -1 */
int  player_radio_id(void);                        /* 0 when not playing radio */
int  player_is_radio(void);
const char *player_radio_station(void);
int  player_radio_feed(const uint8_t *d, uint32_t n);   /* 0, or -2: not MP3 */
void player_radio_title(const char *t);            /* "Artist - Song" from the stream */
void player_radio_end(void);                       /* the connection closed */
uint32_t player_radio_buffered_ms(void);

/* the file types it plays, by name */
static inline int player_can_play(const char *name)
{
    const char *dot = 0;
    for (const char *p = name; *p; p++) if (*p == '.') dot = p;
    if (!dot) return 0;
    char e[5]; int k = 0;
    for (const char *p = dot + 1; *p && k < 4; p++) e[k++] = (char)(*p >= 'a' && *p <= 'z' ? *p - 32 : *p);
    e[k] = 0;
    return !strcmp(e, "MP3") || !strcmp(e, "WAV");
}

/* for tests: open a file already in memory (the buffer is taken) */
int  player_open_mem(uint8_t *data, uint32_t len, const char *name);

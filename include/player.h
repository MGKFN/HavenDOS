#pragma once
#include "types.h"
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

/* the file types it plays, by name */
int  player_can_play(const char *name);

/* for tests: open a file already in memory (the buffer is taken) */
int  player_open_mem(uint8_t *data, uint32_t len, const char *name);

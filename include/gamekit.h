/* include/gamekit.h -- what the built-in games share besides their frame
   (shell/gamekit.c), 25 Dec 2026: numbers that are kept, and the rules of
   2048, which tests/test_gamekit.c plays. */
#pragma once
#include "types.h"

/* The numbers live in HOME/<user>/GAMES.TXT, a "name value" line each, so
   everybody on a PC has their own best scores. A name is at most 11
   characters. gk_put() only remembers; gk_save() writes, when something
   changed: at the end of a game and on leaving it, never during one. */
uint32_t gk_get(const char *name, uint32_t otherwise);
void     gk_put(const char *name, uint32_t v);
int      gk_best(const char *name, uint32_t v);      /* the higher one stays; 1: a new best */
int      gk_least(const char *name, uint32_t v);     /* the lower one stays: moves, seconds */
void     gk_save(void);

/* One move of 2048. dir: 0 left, 1 right, 2 up, 3 down. to[i] is where the
   tile of square i slides to (itself when it stays, 0xff for an empty
   square); gained gets the points. Returns 1 when anything moved. */
int      gk_2048(uint32_t b[16], int dir, uint8_t to[16], uint32_t *gained);
int      gk_2048_can(const uint32_t b[16]);          /* 0: no move left */

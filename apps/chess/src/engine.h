/* engine.h -- the rules of chess, and a player. No drawing in here, so
   tests/test_chess.c can check it on a PC. */
#ifndef ENGINE_H
#define ENGINE_H
#include <stdint.h>

enum { EMPTY, PAWN, KNIGHT, BISHOP, ROOK, QUEEN, KING };      /* white > 0, black < 0 */
typedef struct {
    int8_t   b[64];                  /* a1 is 0, h1 is 7, a8 is 56 */
    int8_t   turn;                   /* 1 white, -1 black */
    uint8_t  castle;                 /* 1 white short, 2 white long, 4 black short, 8 black long */
    int8_t   ep;                     /* the square a pawn may be taken on, or -1 */
    int16_t  half;                   /* half moves since a pawn moved or a piece was taken */
    int8_t   king[2];                /* white, black */
    uint64_t key;                    /* the same position has the same key */
} board_t;
typedef struct { uint8_t from, to; int8_t promo, take; } move_t;   /* promo: a piece kind; take: what stood there */

void board_start(board_t *p);
int  board_fen(board_t *p, const char *fen);                /* 1 if it could be read */
int  moves_all(const board_t *p, move_t *out);              /* legal ones; room for 256 */
void move_do(board_t *p, move_t m);
int  in_check(const board_t *p, int side);
int  few_pieces(const board_t *p);                          /* neither side can win any more */
void move_name(const board_t *p, move_t m, char *out);      /* "Nxe5+" for a move about to be played; 8 bytes */

/* The best move it finds within ms (at most depth half moves deep).
   past: the keys of earlier positions of the game, for repetition.
   breathe() is called about every 4096 positions; stop when it says 1. */
move_t think(const board_t *p, const uint64_t *past, int npast, int ms, int depth, int (*breathe)(void), int *score);
extern uint32_t (*engine_ms)(void);
#endif

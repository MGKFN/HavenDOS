/* tests/test_chess.c -- v0.9.20: the rules in apps/chess/src/engine.c, by
   counting. The number of ways a position can go on for n half moves is
   known for these positions; one wrong rule (castling through check, en
   passant, a pinned piece) and the count is off. Then: does it find mates. */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "../apps/chess/src/engine.h"
static int ok, bad;
static uint32_t ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000); }
static long count(const board_t *p, int d)
{
    move_t m[256]; int n = moves_all(p, m); long c = 0;
    if (d == 1) return n;
    for (int i = 0; i < n; i++) { board_t q = *p; move_do(&q, m[i]); c += count(&q, d - 1); }
    return c;
}
static void perft(const char *fen, int d, long want)
{
    board_t p; board_fen(&p, fen);
    long c = count(&p, d);
    if (c == want) ok++; else { bad++; printf("  FAIL  %s depth %d: %ld, not %ld\n", fen, d, c, want); }
}
static void mate(const char *fen, const char *want)
{
    board_t p; char n[16]; int s; board_fen(&p, fen);
    move_t m = think(&p, 0, 0, 5000, 6, 0, &s); move_name(&p, m, n);
    if (!strcmp(n, want)) ok++; else { bad++; printf("  FAIL  %s: played %s, not %s (%d)\n", fen, n, want, s); }
}
int main(void)
{
    engine_ms = ms;
    perft("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 4, 197281);
    perft("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", 3, 97862);
    perft("8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 5, 674624);
    perft("r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", 4, 422333);
    perft("rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", 3, 62379);
    mate("6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1", "Rd8#");
    mate("r1bqkb1r/pppp1ppp/2n2n2/4p2Q/2B1P3/8/PPPP1PPP/RNB1K1NR w KQkq - 4 4", "Qxf7#");
    mate("kbK5/pp6/1P6/8/8/8/8/R7 w - - 0 1", "Ra6");           /* mate in 2 (Morphy) */
    /* it plays itself: every key must stay what a fresh count says, and games end */
    board_t p; board_start(&p); uint64_t past[600]; int np = 0, good = 1;
    for (int i = 0; i < 300; i++) {
        move_t all[256]; if (!moves_all(&p, all) || p.half >= 100 || few_pieces(&p)) break;
        past[np++] = p.key; move_do(&p, think(&p, past, np - 1, 20, 4, 0, 0));
        board_t q = p; char f[100]; int k = 0;
        for (int r = 7; r >= 0; r--) { for (int c = 0; c < 8; c++) { int v = q.b[r * 8 + c]; f[k++] = v ? (v > 0 ? ".PNBRQK"[v] : ".pnbrqk"[-v]) : '1'; } f[k++] = r ? '/' : ' '; }
        k += sprintf(f + k, "%c ", q.turn > 0 ? 'w' : 'b'); if (q.castle & 1) f[k++] = 'K'; if (q.castle & 2) f[k++] = 'Q'; if (q.castle & 4) f[k++] = 'k'; if (q.castle & 8) f[k++] = 'q';
        if (!q.castle) f[k++] = '-';
        f[k++] = ' '; if (q.ep < 0) strcpy(f + k, "-"); else sprintf(f + k, "%c%c", 'a' + (q.ep & 7), '1' + (q.ep >> 3));
        board_fen(&q, f); if (q.key != p.key || q.king[0] != p.king[0] || q.king[1] != p.king[1]) good = 0;
    }
    if (good) ok++; else { bad++; printf("  FAIL  a position's key drifted\n"); }
    printf("  its game against itself: %d half moves\n%d/%d passed\n", np, ok, ok + bad);
    return bad != 0;
}

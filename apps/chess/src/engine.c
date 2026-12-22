/* engine.c -- see engine.h. A plain board of 64 squares, moves tried one
   by one, alpha-beta search with iterative deepening, a table of positions
   already seen, and a quiescence search so it does not stop in the middle
   of an exchange. */
#include "engine.h"
#include <string.h>
#include <stdlib.h>

uint32_t (*engine_ms)(void);
#define ABS(x) ((x) < 0 ? -(x) : (x))
#define FILE_(s) ((s) & 7)
#define RANK_(s) ((s) >> 3)

/* ── keys ── */
static uint64_t g_z[13][64], g_zc[16], g_ze[9], g_zt;
static void keys_init(void)
{
    uint64_t s = 0x9E3779B97F4A7C15ull;
    if (g_zt) return;
#define RND (s ^= s << 13, s ^= s >> 7, s ^= s << 17)
    for (int i = 0; i < 13; i++) for (int k = 0; k < 64; k++) g_z[i][k] = RND;
    for (int i = 0; i < 16; i++) g_zc[i] = RND;
    for (int i = 0; i < 9; i++) g_ze[i] = RND;
    g_zt = RND;
}
static uint64_t key_of(const board_t *p)
{
    uint64_t k = g_zc[p->castle] ^ g_ze[p->ep < 0 ? 8 : FILE_(p->ep)] ^ (p->turn < 0 ? g_zt : 0);
    for (int i = 0; i < 64; i++) if (p->b[i]) k ^= g_z[p->b[i] + 6][i];
    return k;
}

int board_fen(board_t *p, const char *f)
{
    keys_init();
    memset(p, 0, sizeof *p);
    int r = 7, c = 0;
    for (; *f && *f != ' '; f++) {
        static const char names[] = ".PNBRQK";
        if (*f == '/') { r--; c = 0; continue; }
        if (*f >= '1' && *f <= '8') { c += *f - '0'; continue; }
        const char *q = strchr(names, *f & ~32);
        if (!q || r < 0 || c > 7) return 0;
        int v = (int)(q - names);
        p->b[r * 8 + c] = (int8_t)(*f & 32 ? -v : v);
        if (v == KING) p->king[*f & 32 ? 1 : 0] = (int8_t)(r * 8 + c);
        c++;
    }
    if (!*f) return 0;
    p->turn = f[1] == 'b' ? -1 : 1;
    for (f += 3; *f && *f != ' '; f++) p->castle |= *f == 'K' ? 1 : *f == 'Q' ? 2 : *f == 'k' ? 4 : *f == 'q' ? 8 : 0;
    p->ep = -1;
    if (*f && f[1] >= 'a' && f[1] <= 'h') p->ep = (int8_t)((f[2] - '1') * 8 + f[1] - 'a');
    p->key = key_of(p);
    return 1;
}
void board_start(board_t *p) { board_fen(p, "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"); }

/* ── the rules ── */
static const int8_t STEP[8][2] = { {1,0},{-1,0},{0,1},{0,-1},{1,1},{1,-1},{-1,1},{-1,-1} };     /* rook's 4, bishop's 4 */
static const int8_t HOP[8][2] = { {1,2},{2,1},{2,-1},{1,-2},{-1,-2},{-2,-1},{-2,1},{-1,2} };

static int attacked(const board_t *p, int sq, int by)              /* by: 1 white, -1 black */
{
    int f = FILE_(sq), r = RANK_(sq);
    int pr = r - by;                                               /* a pawn that takes here stands one row back */
    if (pr >= 0 && pr < 8) {
        if (f > 0 && p->b[pr * 8 + f - 1] == by * PAWN) return 1;
        if (f < 7 && p->b[pr * 8 + f + 1] == by * PAWN) return 1;
    }
    for (int i = 0; i < 8; i++) {
        int a = f + HOP[i][0], b = r + HOP[i][1];
        if (a >= 0 && a < 8 && b >= 0 && b < 8 && p->b[b * 8 + a] == by * KNIGHT) return 1;
    }
    for (int i = 0; i < 8; i++) {
        int a = f, b = r;
        for (int n = 1;; n++) {
            a += STEP[i][0]; b += STEP[i][1];
            if (a < 0 || a > 7 || b < 0 || b > 7) break;
            int v = p->b[b * 8 + a] * by;
            if (!v) continue;
            if (v == QUEEN || v == (i < 4 ? ROOK : BISHOP) || (v == KING && n == 1)) return 1;
            break;
        }
    }
    return 0;
}
int in_check(const board_t *p, int side) { return attacked(p, p->king[side < 0], -side); }

void move_do(board_t *p, move_t m)
{
    int v = p->b[m.from], k = ABS(v), t = p->turn;
    p->key ^= g_zc[p->castle] ^ g_ze[p->ep < 0 ? 8 : FILE_(p->ep)] ^ g_zt;
    p->half++;
    if (k == PAWN) {
        p->half = 0;
        if (m.to == p->ep) { p->b[m.to - 8 * t] = 0; p->key ^= g_z[6 - t * PAWN][m.to - 8 * t]; }
    }
    if (p->b[m.to]) { p->key ^= g_z[p->b[m.to] + 6][m.to]; p->half = 0; }
    p->key ^= g_z[v + 6][m.from];
    p->b[m.from] = 0;
    if (m.promo) v = m.promo * t;
    p->b[m.to] = (int8_t)v;
    p->key ^= g_z[v + 6][m.to];
    p->ep = -1;
    if (k == PAWN && ABS(m.to - m.from) == 16) {                   /* only when a pawn stands ready to take it */
        int f = FILE_(m.to);
        if ((f > 0 && p->b[m.to - 1] == -t * PAWN) || (f < 7 && p->b[m.to + 1] == -t * PAWN)) p->ep = (int8_t)((m.from + m.to) / 2);
    }
    if (k == KING) {
        p->king[t < 0] = (int8_t)m.to;
        if (ABS(m.to - m.from) == 2) {                             /* castling: the rook too */
            int a = m.to > m.from ? m.to + 1 : m.to - 2, b = (m.from + m.to) / 2;
            p->b[b] = p->b[a]; p->b[a] = 0;
            p->key ^= g_z[t * ROOK + 6][a] ^ g_z[t * ROOK + 6][b];
        }
        p->castle &= (uint8_t)(t > 0 ? ~3 : ~12);
    }
    static const uint8_t lost[4][2] = { {7, 1}, {0, 2}, {63, 4}, {56, 8} };
    for (int i = 0; i < 4; i++) if (m.from == lost[i][0] || m.to == lost[i][0]) p->castle &= (uint8_t)~lost[i][1];
    p->turn = (int8_t)-t;
    p->key ^= g_zc[p->castle] ^ g_ze[p->ep < 0 ? 8 : FILE_(p->ep)];
}

static int add(const board_t *p, move_t *o, int n, int from, int to)
{
    int k = ABS(p->b[from]);
    move_t m = { (uint8_t)from, (uint8_t)to, 0, (int8_t)ABS(p->b[to]) };
    if (k == PAWN && to == p->ep) m.take = PAWN;
    if (k == PAWN && (to < 8 || to > 55)) { for (int q = QUEEN; q >= KNIGHT; q--) { m.promo = (int8_t)q; o[n++] = m; } return n; }
    o[n++] = m;
    return n;
}
/* moves that may leave the own king in check; takes: only captures and queens */
static int moves_raw(const board_t *p, move_t *o, int takes)
{
    int n = 0, t = p->turn;
    for (int s = 0; s < 64; s++) {
        int v = p->b[s] * t, f = FILE_(s), r = RANK_(s);
        if (v <= 0) continue;
        if (v == PAWN) {
            int up = s + 8 * t, last = r + t == 0 || r + t == 7;
            if (!p->b[up] && (!takes || last)) {
                n = add(p, o, n, s, up);
                if (!takes && r == (t > 0 ? 1 : 6) && !p->b[up + 8 * t]) n = add(p, o, n, s, up + 8 * t);
            }
            if (f > 0 && (p->b[up - 1] * t < 0 || up - 1 == p->ep)) n = add(p, o, n, s, up - 1);
            if (f < 7 && (p->b[up + 1] * t < 0 || up + 1 == p->ep)) n = add(p, o, n, s, up + 1);
            continue;
        }
        if (v == KNIGHT) {
            for (int i = 0; i < 8; i++) {
                int a = f + HOP[i][0], b = r + HOP[i][1];
                if (a < 0 || a > 7 || b < 0 || b > 7) continue;
                int q = p->b[b * 8 + a] * t;
                if (q < 0 || (!q && !takes)) n = add(p, o, n, s, b * 8 + a);
            }
            continue;
        }
        for (int i = v == BISHOP ? 4 : 0; i < (v == ROOK ? 4 : 8); i++) {
            int a = f, b = r;
            do {
                a += STEP[i][0]; b += STEP[i][1];
                if (a < 0 || a > 7 || b < 0 || b > 7) break;
                int q = p->b[b * 8 + a] * t;
                if (q > 0) break;
                if (q < 0 || !takes) n = add(p, o, n, s, b * 8 + a);
                if (q < 0) break;
            } while (v != KING);
        }
        if (v == KING && !takes) {
            int c = t > 0 ? p->castle & 3 : p->castle >> 2;
            if (c && !attacked(p, s, -t)) {
                if ((c & 1) && !p->b[s + 1] && !p->b[s + 2] && !attacked(p, s + 1, -t)) n = add(p, o, n, s, s + 2);
                if ((c & 2) && !p->b[s - 1] && !p->b[s - 2] && !p->b[s - 3] && !attacked(p, s - 1, -t)) n = add(p, o, n, s, s - 2);
            }
        }
    }
    return n;
}
int moves_all(const board_t *p, move_t *out)
{
    move_t m[256];
    int n = moves_raw(p, m, 0), k = 0;
    for (int i = 0; i < n; i++) {
        board_t q = *p;
        move_do(&q, m[i]);
        if (!in_check(&q, p->turn)) out[k++] = m[i];
    }
    return k;
}
int few_pieces(const board_t *p)
{
    int minor = 0;
    for (int i = 0; i < 64; i++) {
        int k = ABS(p->b[i]);
        if (k == PAWN || k == ROOK || k == QUEEN) return 0;
        if (k == KNIGHT || k == BISHOP) minor++;
    }
    return minor < 2;
}
void move_name(const board_t *p, move_t m, char *o)
{
    int k = ABS(p->b[m.from]), n = 0;
    move_t all[256];
    board_t q = *p;
    if (k == KING && ABS(m.to - m.from) == 2) { strcpy(o, m.to > m.from ? "O-O" : "O-O-O"); n = (int)strlen(o); }
    else {
        if (k != PAWN) {
            int c = moves_all(p, all), same = 0, sf = 0, sr = 0;
            o[n++] = ".PNBRQK"[k];
            for (int i = 0; i < c; i++)
                if (all[i].to == m.to && all[i].from != m.from && p->b[all[i].from] == p->b[m.from]) {
                    same = 1; sf |= FILE_(all[i].from) == FILE_(m.from); sr |= RANK_(all[i].from) == RANK_(m.from);
                }
            if (same && (!sf || sr)) o[n++] = (char)('a' + FILE_(m.from));
            if (same && sf) o[n++] = (char)('1' + RANK_(m.from));
        } else if (m.take) o[n++] = (char)('a' + FILE_(m.from));
        if (m.take) o[n++] = 'x';
        o[n++] = (char)('a' + FILE_(m.to)); o[n++] = (char)('1' + RANK_(m.to));
        if (m.promo) o[n++] = ".PNBRQK"[(int)m.promo];
    }
    move_do(&q, m);
    if (in_check(&q, q.turn)) o[n++] = moves_all(&q, all) ? '+' : '#';
    o[n] = 0;
}

/* ── the player ── */
static const int WORTH[7] = { 0, 100, 320, 330, 500, 900, 0 };
/* where a piece stands well, from White's side, a8 first as on paper */
static const int8_t PLACE[6][64] = {
  {  0,  0,  0,  0,  0,  0,  0,  0, 50, 50, 50, 50, 50, 50, 50, 50, 10, 10, 20, 30, 30, 20, 10, 10,  5,  5, 10, 25, 25, 10,  5,  5,
     0,  0,  0, 22, 22,  0,  0,  0,  5, -5,-10,  0,  0,-10, -5,  5,  5, 10, 10,-22,-22, 10, 10,  5,  0,  0,  0,  0,  0,  0,  0,  0 },
  {-50,-40,-30,-30,-30,-30,-40,-50,-40,-20,  0,  0,  0,  0,-20,-40,-30,  0, 10, 15, 15, 10,  0,-30,-30,  5, 15, 20, 20, 15,  5,-30,
   -30,  0, 15, 20, 20, 15,  0,-30,-30,  5, 10, 15, 15, 10,  5,-30,-40,-20,  0,  5,  5,  0,-20,-40,-50,-40,-30,-30,-30,-30,-40,-50 },
  {-20,-10,-10,-10,-10,-10,-10,-20,-10,  0,  0,  0,  0,  0,  0,-10,-10,  0,  5, 10, 10,  5,  0,-10,-10,  5,  5, 10, 10,  5,  5,-10,
   -10,  0, 10, 10, 10, 10,  0,-10,-10, 10, 10, 10, 10, 10, 10,-10,-10,  5,  0,  0,  0,  0,  5,-10,-20,-10,-10,-10,-10,-10,-10,-20 },
  {  0,  0,  0,  0,  0,  0,  0,  0,  5, 10, 10, 10, 10, 10, 10,  5, -5,  0,  0,  0,  0,  0,  0, -5, -5,  0,  0,  0,  0,  0,  0, -5,
    -5,  0,  0,  0,  0,  0,  0, -5, -5,  0,  0,  0,  0,  0,  0, -5, -5,  0,  0,  0,  0,  0,  0, -5,  0,  0,  0,  5,  5,  0,  0,  0 },
  {-20,-10,-10, -5, -5,-10,-10,-20,-10,  0,  0,  0,  0,  0,  0,-10,-10,  0,  5,  5,  5,  5,  0,-10, -5,  0,  5,  5,  5,  5,  0, -5,
     0,  0,  5,  5,  5,  5,  0, -5,-10,  5,  5,  5,  5,  5,  0,-10,-10,  0,  5,  0,  0,  0,  0,-10,-20,-10,-10, -5, -5,-10,-10,-20 },
  {-30,-40,-40,-50,-50,-40,-40,-30,-30,-40,-40,-50,-50,-40,-40,-30,-30,-40,-40,-50,-50,-40,-40,-30,-30,-40,-40,-50,-50,-40,-40,-30,
   -20,-30,-30,-40,-40,-30,-30,-20,-10,-20,-20,-20,-20,-20,-20,-10, 20, 20,  0,  0,  0,  0, 20, 20, 20, 30, 10,  0,  0, 10, 30, 20 } };

static int judge(const board_t *p)                    /* for the side to move */
{
    int s = 0, big = 0, bishops[2] = { 0, 0 };
    uint8_t pf[2][8] = { { 0 } };
    for (int i = 0; i < 64; i++) {
        int v = p->b[i], k = ABS(v);
        if (!v) continue;
        if (k == PAWN) pf[v < 0][FILE_(i)]++;
        if (k == BISHOP) bishops[v < 0]++;
        if (k > PAWN && k < KING) big += WORTH[k];
    }
    for (int i = 0; i < 64; i++) {
        int v = p->b[i], k = ABS(v), sd = v < 0, x = 0;
        if (!v) continue;
        int at = sd ? i : i ^ 56, fwd = sd ? 7 - RANK_(i) : RANK_(i), f = FILE_(i);
        if (k == KING && big < 2600) {                              /* late: the king comes out */
            int cf = ABS(2 * f - 7), cr = ABS(2 * RANK_(i) - 7);
            x = 20 - 4 * (cf + cr);
        } else x = PLACE[k - 1][at];
        if (k == PAWN) {
            if (pf[sd][f] > 1) x -= 12;
            if (!(f > 0 && pf[sd][f - 1]) && !(f < 7 && pf[sd][f + 1])) x -= 12;
            int free_ = 1;
            for (int r = RANK_(i) + (sd ? -1 : 1); r > 0 && r < 7 && free_; r += sd ? -1 : 1)
                for (int g = f - 1; g <= f + 1; g++) if (g >= 0 && g < 8 && p->b[r * 8 + g] == (sd ? PAWN : -PAWN)) free_ = 0;
            if (free_) x += fwd * fwd * (big < 2600 ? 4 : 2);
        }
        if (k == ROOK && !pf[sd][f]) x += pf[!sd][f] ? 10 : 20;
        s += sd ? -(WORTH[k] + x) : WORTH[k] + x;
    }
    s += (bishops[0] > 1) * 30 - (bishops[1] > 1) * 30;
    return p->turn > 0 ? s + 8 : -s + 8;
}

#define MATE 30000
#define TT   (1u << 16)
typedef struct { uint64_t key; move_t m; int16_t score; int8_t depth; uint8_t kind; } tt_t;     /* kind: 1 exact, 2 at least, 3 at most */
static tt_t    *g_tt;
static int      g_stop, g_nodes;
static uint32_t g_until;
static int    (*g_breathe)(void);
static uint64_t g_path[1200];
static int      g_npath;
static move_t   g_kill[64][2];
static int      g_hist[13][64];

static int same(move_t a, move_t b) { return a.from == b.from && a.to == b.to && a.promo == b.promo; }
static void tick(void)
{
    if (++g_nodes & 1023) return;
    if ((int32_t)(engine_ms() - g_until) >= 0) g_stop = 1;
    if (!(g_nodes & 4095) && g_breathe && g_breathe()) g_stop = 1;
}
static void order(const board_t *p, move_t *m, int *v, int n, move_t best, int ply)
{
    for (int i = 0; i < n; i++) {
        int k = ABS(p->b[m[i].from]);
        v[i] = same(m[i], best) ? 1 << 30 : m[i].take ? (1 << 20) + m[i].take * 16 - k : m[i].promo == QUEEN ? 1 << 20
             : ply < 64 && same(m[i], g_kill[ply][0]) ? (1 << 19) + 1 : ply < 64 && same(m[i], g_kill[ply][1]) ? 1 << 19 : g_hist[p->b[m[i].from] + 6][m[i].to];
    }
}
static void pick(move_t *m, int *v, int i, int n)
{
    int b = i;
    for (int k = i + 1; k < n; k++) if (v[k] > v[b]) b = k;
    move_t t = m[i]; m[i] = m[b]; m[b] = t;
    int x = v[i]; v[i] = v[b]; v[b] = x;
}
static int quiet(const board_t *p, int a, int b, int ply)
{
    static const move_t none = { 0, 0, 0, 0 };
    move_t m[256]; int v[256];
    tick();
    if (g_stop) return 0;
    int s = judge(p);
    if (s >= b || ply > 60) return s;
    if (s > a) a = s;
    int n = moves_raw(p, m, 1);
    order(p, m, v, n, none, 99);
    for (int i = 0; i < n; i++) {
        pick(m, v, i, n);
        if (s + WORTH[(int)m[i].take] + (m[i].promo ? 800 : 0) + 200 < a) continue;     /* cannot help */
        board_t q = *p;
        move_do(&q, m[i]);
        if (in_check(&q, p->turn)) continue;
        int x = -quiet(&q, -b, -a, ply + 1);
        if (g_stop) return 0;
        if (x >= b) return x;
        if (x > a) a = x;
    }
    return a;
}
static int search(const board_t *p, int depth, int a, int b, int ply, int nulls)
{
    move_t m[256], best = { 0, 0, 0, 0 }; int v[256];
    tick();
    if (g_stop) return 0;
    if (ply) {
        if (p->half >= 100 || few_pieces(p)) return 0;
        for (int i = g_npath - 1, k = 0; i >= 0 && k < p->half; i--, k++) if (g_path[i] == p->key) return 0;
    }
    int chk = in_check(p, p->turn);
    if (chk) depth++;
    if (depth <= 0) return quiet(p, a, b, ply);
    if (ply > 58) return judge(p);
    tt_t *t = &g_tt[p->key & (TT - 1)];
    if (t->key == p->key) {
        best = t->m;
        int s = t->score;
        if (s > MATE - 200) s -= ply; else if (s < -MATE + 200) s += ply;
        if (ply && t->depth >= depth && (t->kind == 1 || (t->kind == 2 && s >= b) || (t->kind == 3 && s <= a))) return s;
    }
    g_path[g_npath++] = p->key;
    /* a side so far ahead that even passing holds need not look deeper */
    if (nulls && !chk && depth >= 3 && ply && ABS(b) < MATE - 200) {
        int big = 0;
        for (int i = 0; i < 64; i++) { int k = p->b[i] * p->turn; if (k > PAWN && k < KING) big++; }
        if (big > 1 && judge(p) >= b) {
            board_t q = *p;
            q.key ^= g_zt ^ g_ze[q.ep < 0 ? 8 : FILE_(q.ep)] ^ g_ze[8];
            q.turn = (int8_t)-q.turn; q.ep = -1; q.half = 0;
            int s = -search(&q, depth - 3, -b, -b + 1, ply + 1, 0);
            if (g_stop || s >= b) { g_npath--; return g_stop ? 0 : b; }
        }
    }
    int n = moves_raw(p, m, 0), legal = 0, top = -MATE - 1, a0 = a;
    order(p, m, v, n, best, ply);
    for (int i = 0; i < n; i++) {
        pick(m, v, i, n);
        board_t q = *p;
        move_do(&q, m[i]);
        if (in_check(&q, p->turn)) continue;
        legal++;
        int s, cut = legal > 4 && depth >= 3 && !chk && !m[i].take && !m[i].promo;
        if (legal == 1) s = -search(&q, depth - 1, -b, -a, ply + 1, 1);
        else {
            s = -search(&q, depth - 1 - cut, -a - 1, -a, ply + 1, 1);
            if (s > a && (s < b || cut) && !g_stop) s = -search(&q, depth - 1, -b, -a, ply + 1, 1);
        }
        if (g_stop) { g_npath--; return 0; }
        if (s > top) { top = s; best = m[i]; }
        if (s > a) a = s;
        if (a >= b) {
            if (!m[i].take && ply < 64) {
                if (!same(g_kill[ply][0], m[i])) { g_kill[ply][1] = g_kill[ply][0]; g_kill[ply][0] = m[i]; }
                g_hist[p->b[m[i].from] + 6][m[i].to] += depth * depth;
            }
            break;
        }
    }
    g_npath--;
    if (!legal) return chk ? -MATE + ply : 0;
    if (t->depth <= depth || t->key != p->key) {
        int s = top > MATE - 200 ? top + ply : top < -MATE + 200 ? top - ply : top;
        t->key = p->key; t->m = best; t->score = (int16_t)s; t->depth = (int8_t)depth;
        t->kind = top <= a0 ? 3 : top >= b ? 2 : 1;
    }
    return top;
}
move_t think(const board_t *p, const uint64_t *past, int npast, int ms, int depth, int (*breathe)(void), int *score)
{
    move_t m[256], best = { 0, 0, 0, 0 };
    int n = moves_all(p, m);
    if (score) *score = 0;
    if (!n) return best;
    best = m[0];
    if (!g_tt) g_tt = calloc(TT, sizeof *g_tt);
    if (!g_tt) return best;
    memset(g_tt, 0, TT * sizeof *g_tt); memset(g_kill, 0, sizeof g_kill); memset(g_hist, 0, sizeof g_hist);
    g_npath = 0;
    for (int i = npast > 1000 ? npast - 1000 : 0; i < npast; i++) g_path[g_npath++] = past[i];
    g_stop = 0; g_nodes = 0; g_breathe = breathe; g_until = engine_ms() + (uint32_t)ms;
    for (int d = 1; d <= depth; d++) {
        int s = search(p, d, -MATE - 1, MATE + 1, 0, 0);
        if (g_stop) break;                                      /* that depth was not finished */
        tt_t *t = &g_tt[p->key & (TT - 1)];
        if (t->key == p->key) for (int i = 0; i < n; i++) if (same(m[i], t->m)) best = m[i];
        if (score) *score = s;
        if (ABS(s) > MATE - 200) break;
    }
    return best;
}

/* tests/test_hcwrap.c -- word wrap of the Text Editor (shell/hcwrap.inc, v0.9.21.4) */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
typedef struct { char *s; int n, cap; } line_t;
#include "../shell/hcwrap.inc"

static int g_ok, g_bad;
static void ck(const char *what, int ok) { if (ok) g_ok++; else { g_bad++; printf("  FAIL %s\n", what); } }
static line_t L(const char *s) { line_t l; l.s = strdup(s); l.n = l.cap = (int)strlen(s); return l; }

int main(void)
{
    line_t e = L(""), a = L("short"), w = L("the quick brown fox jumps over the dog"), x = L("aaaaaaaaaaaaaaaaaaaaaaaaa"), t = L("0123456789");
    ck("an empty line is one row", wr_rows(&e, 10) == 1 && wr_len(&e, 0, 10) == 0 && wr_row(&e, 0, 10, 0) == 0);
    ck("a short line is one row", wr_rows(&a, 10) == 1);
    ck("exactly as long as the row: one row", wr_rows(&t, 10) == 1 && wr_rows(&t, 9) == 2);
    ck("breaks after a space", wr_len(&w, 0, 12) == 10);                       /* "the quick " */
    ck("no space: breaks at the edge", wr_len(&x, 0, 10) == 10 && wr_rows(&x, 10) == 3);
    ck("a space too far left doesn't count", ({ line_t q = L("a bbbbbbbbbbbbbbbbbbb"); wr_len(&q, 0, 12) == 12; }));
    ck("a tiny row still moves on", wr_len(&w, 0, 0) > 0 && wr_len(&w, 0, -5) > 0);
    int f; ck("the end is in the last row", wr_row(&w, w.n, 12, &f) == wr_rows(&w, 12) - 1 && f < w.n);
    ck("the first column of the next row is in that row", wr_row(&w, 10, 12, &f) == 1 && f == 10);
    ck("one before is in this row", wr_row(&w, 9, 12, &f) == 0 && f == 0);
    ck("a row that isn't there: the last one", wr_from(&w, 99, 12) == wr_from(&w, wr_rows(&w, 12) - 1, 12));
    ck("past the end of a middle row: its last character", wr_col(&w, 0, 50, 12) == 9);
    ck("past the end of the last row: the end", wr_col(&w, 99, 50, 12) == w.n);
    ck("left of the row", wr_col(&w, 1, -4, 12) == 10);

    /* against the definition, for many random texts and widths */
    srand(9214); int all = 1, there = 1, back = 1, cols = 1, fit = 1;
    for (int round = 0; round < 3000; round++) {
        line_t d[6]; int nl = 1 + rand() % 6, cap = 8 + rand() % 40, total = 0;
        for (int i = 0; i < nl; i++) {
            int n = rand() % 4 ? rand() % 200 : rand() % 3; d[i].s = malloc((size_t)n + 1); d[i].n = d[i].cap = n;
            for (int k = 0; k < n; k++) d[i].s[k] = rand() % 6 ? 'x' : ' ';
            int c = 0, k = 0;
            for (;; k++) {
                int m = wr_len(&d[i], c, cap), from;
                if (m > cap || (m <= 0 && n)) fit = 0;
                if (wr_from(&d[i], k, cap) != c) all = 0;
                for (int j = 0; j < m; j++) if (wr_row(&d[i], c + j, cap, &from) != k || from != c || wr_col(&d[i], k, j, cap) != c + j) cols = 0;
                if (c + m >= n) break;
                c += m;
            }
            if (k + 1 != wr_rows(&d[i], cap)) all = 0;
            total += k + 1;
        }
        int r = 0, k = 0;
        if (wr_step(d, nl, &r, &k, 9999, cap) != total - 1 || r != nl - 1) there = 0;
        if (wr_step(d, nl, &r, &k, -9999, cap) != 1 - total || r || k) back = 0;
        int by = rand() % total; wr_step(d, nl, &r, &k, by, cap); if (wr_step(d, nl, &r, &k, -by, cap) != -by || r || k) back = 0;
        for (int i = 0; i < nl; i++) free(d[i].s);
    }
    ck("no row is wider than the window or empty", fit);
    ck("the rows cover the line once", all);
    ck("every column is found in its row", cols);
    ck("down through all rows", there);
    ck("and back up", back);
    printf("%d/%d passed\n", g_ok, g_ok + g_bad);
    return g_bad != 0;
}

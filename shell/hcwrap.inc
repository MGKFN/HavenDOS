/* shell/hcwrap.inc -- long lines that go on in the next row (v0.9.21.4)
 *
 * Included by shell/hcode.c and tests/test_hcwrap.c. A line of the file is
 * shown as one or more rows of at most `cap` characters, broken after a space
 * where there is one. The file itself does not change. */

/* how many characters of the line, from column c on, are in this row */
static int wr_len(const line_t *l, int c, int cap)
{
    if (cap < 8) cap = 8;
    if (l->n - c <= cap) return l->n - c;
    for (int k = cap; k > cap / 3; k--) if (l->s[c + k - 1] == ' ') return k;
    return cap;
}
/* the row that column c is in; *from: the row's first column */
static int wr_row(const line_t *l, int c, int cap, int *from)
{
    int a = 0, k = 0;
    for (;;) {
        int n = wr_len(l, a, cap);
        if (a + n >= l->n || c < a + n) break;
        a += n; k++;
    }
    if (from) *from = a;
    return k;
}
static int wr_rows(const line_t *l, int cap) { return l->n <= cap ? 1 : wr_row(l, l->n, cap, 0) + 1; }
/* the first column of row k (the last row if there are fewer) */
static int wr_from(const line_t *l, int k, int cap)
{
    int a = 0;
    while (k-- > 0) { int n = wr_len(l, a, cap); if (a + n >= l->n) break; a += n; }
    return a;
}
/* `by` rows down (or up) from row *k of line *r; how far it got */
static int wr_step(const line_t *L, int nl, int *r, int *k, int by, int cap)
{
    int went = 0;
    for (; by > 0; by--, went++) {
        if (*k + 1 < wr_rows(&L[*r], cap)) ++*k;
        else if (*r + 1 < nl) { ++*r; *k = 0; }
        else break;
    }
    for (; by < 0; by++, went--) {
        if (*k > 0) --*k;
        else if (*r > 0) { --*r; *k = wr_rows(&L[*r], cap) - 1; }
        else break;
    }
    return went;
}
/* the column in row k of a line that is x characters from its left edge */
static int wr_col(const line_t *l, int k, int x, int cap)
{
    int a = wr_from(l, k, cap), n = wr_len(l, a, cap);
    if (x < 0) x = 0;
    if (a + n >= l->n) return x < n ? a + x : l->n;
    return x < n ? a + x : a + n - 1;             /* past the end is the next row's first */
}

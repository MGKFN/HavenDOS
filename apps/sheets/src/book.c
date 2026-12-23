/* book.c -- the workbook and what can be done to it; see book.h */
#include "book.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

book_t *B;
int     g_nomem;

/* ── text and formulas, kept until the workbook closes ── */
typedef struct chunk { struct chunk *next; size_t cap, n; double d[]; } chunk_t;
static chunk_t *g_mem;
static str_t  **g_tab; static uint32_t g_ntab, g_nstr;
void *hold(size_t n)
{
    n = (n + 7) & ~(size_t)7;
    if (!g_mem || g_mem->n + n > g_mem->cap) {
        size_t cap = n > 262144 - 64 ? n : 262144 - 64;
        chunk_t *k = malloc(sizeof *k + cap);
        if (!k) { g_nomem = 1; return 0; }
        k->next = g_mem; k->cap = cap; k->n = 0; g_mem = k;
    }
    void *p = (char *)g_mem->d + g_mem->n;
    g_mem->n += n;
    memset(p, 0, n);
    return p;
}
static uint32_t hash(const char *s, size_t n) { uint32_t h = 2166136261u; while (n--) h = (h ^ (uint8_t)*s++) * 16777619u; return h; }
static struct { str_t t; char z[4]; } g_empty = { { 0, 0, -1, 0 }, "" };
const char *keep_si(const char *s, size_t n, int si)
{
    str_t *t = hold(sizeof *t + n + 1);
    if (!t) return g_empty.t.s;
    t->len = (int)n; t->si = si;
    memcpy(t->s, s, n);
    return t->s;
}
const char *keep_n(const char *s, size_t n)
{
    uint32_t h = hash(s, n);
    if (g_ntab) for (str_t *t = g_tab[h & (g_ntab - 1)]; t; t = t->next) if (t->hash == h && (size_t)t->len == n && !memcmp(t->s, s, n)) return t->s;
    if (g_nstr >= g_ntab) {
        uint32_t m = g_ntab ? g_ntab * 4 : 1024;
        str_t **nt = calloc(m, sizeof *nt);
        if (!nt) { g_nomem = 1; return g_empty.t.s; }
        for (uint32_t i = 0; i < g_ntab; i++) for (str_t *t = g_tab[i], *x; t; t = x) { x = t->next; t->next = nt[t->hash & (m - 1)]; nt[t->hash & (m - 1)] = t; }
        free(g_tab); g_tab = nt; g_ntab = m;
    }
    const char *p = keep_si(s, n, -1);
    if (p == g_empty.t.s) return p;
    str_t *t = STR(p);
    t->hash = h; t->next = g_tab[h & (g_ntab - 1)]; g_tab[h & (g_ntab - 1)] = t; g_nstr++;
    return p;
}
const char *keep(const char *s) { return keep_n(s, strlen(s)); }

/* ── rows: memory for them comes in sizes of 4, 8, 16 ... cells ── */
static void *g_free[16];
static row_t *row_new(int cap)
{
    int k = 0;
    while ((4 << k) < cap) k++;
    cap = 4 << k;
    row_t *w = g_free[k];
    size_t size = sizeof *w + sizeof(cell_t) * (size_t)cap;
    if (w) { memcpy(&g_free[k], w, sizeof(void *)); }
    else if (size > 4000) { w = malloc(size); if (!w) { g_nomem = 1; return 0; } }
    else if (!(w = hold(size))) return 0;
    memset(w, 0, size);
    w->ref = 1; w->cap = cap;
    return w;
}
static void row_drop(row_t *w)
{
    if (!w || --w->ref) return;
    int k = 0;
    while ((4 << k) < w->cap) k++;
    memcpy(w, &g_free[k], sizeof(void *));
    g_free[k] = w;
}
static void sheet_drop(sheet_t *s)
{
    if (!s || --s->ref) return;
    for (int i = 0; i < s->nr; i++) row_drop(s->r[i]);
    free(s->r); free(s->c); free(s->m); free(s);
}
static sheet_t *sheet_dup(const sheet_t *s)
{
    sheet_t *t = malloc(sizeof *t);
    if (!t) { g_nomem = 1; return 0; }
    *t = *s; t->ref = 1; t->cr = s->nr;
    t->r = malloc(sizeof *t->r * (size_t)(s->nr + 1)); t->c = malloc(sizeof *t->c * (size_t)(s->nc + 1)); t->m = malloc(sizeof *t->m * (size_t)(s->nm + 1));
    if (!t->r || !t->c || !t->m) { free(t->r); free(t->c); free(t->m); free(t); g_nomem = 1; return 0; }
    if (s->nr) memcpy(t->r, s->r, sizeof *t->r * (size_t)s->nr);
    if (s->nc) memcpy(t->c, s->c, sizeof *t->c * (size_t)s->nc);
    if (s->nm) memcpy(t->m, s->m, sizeof *t->m * (size_t)s->nm);
    for (int i = 0; i < t->nr; i++) if (t->r[i]) t->r[i]->ref++;
    return t;
}
sheet_t *sheet_w(book_t *b, int i)
{
    sheet_t *s = b->s[i];
    if (s->ref == 1) return s;
    sheet_t *t = sheet_dup(s);
    if (!t) return s;                                       /* no undo for this, then */
    s->ref--;
    return b->s[i] = t;
}
row_t *row_w(sheet_t *s, int r)
{
    if (r >= s->nr) {
        if (r >= s->cr) { int c = s->cr ? s->cr * 2 : 64; if (c <= r) c = r + 64; row_t **q = realloc(s->r, sizeof *q * (size_t)c); if (!q) { g_nomem = 1; return 0; } s->r = q; s->cr = c; }
        memset(s->r + s->nr, 0, sizeof *s->r * (size_t)(r + 1 - s->nr));
        s->nr = r + 1;
    }
    row_t *w = s->r[r];
    if (!w) return s->r[r] = row_new(4);
    if (w->ref == 1) return w;
    row_t *n = row_new(w->cap);
    if (!n) return 0;
    int cap = n->cap;
    memcpy(n, w, sizeof *n + sizeof(cell_t) * (size_t)w->n);
    n->ref = 1; n->cap = cap;
    w->ref--;
    return s->r[r] = n;
}
const cell_t *cell_at(const sheet_t *s, int r, int c) { if (r < 0 || r >= s->nr || !s->r[r] || c < 0 || c >= s->r[r]->n) return 0; return &s->r[r]->c[c]; }
int cell_st(const sheet_t *s, int r, int c)
{
    const cell_t *q = cell_at(s, r, c);
    if (q && (q->st || q->t)) return q->st;
    if (r < s->nr && s->r[r] && s->r[r]->hasst) return s->r[r]->st;
    return c < s->nc ? s->c[c].st : 0;
}
static cell_t g_sink;
cell_t *cell_w(sheet_t *s, int r, int c)
{
    int st = cell_st(s, r, c);
    row_t *w = row_w(s, r);
    if (!w) return &g_sink;
    if (c >= w->n) {
        if (c >= w->cap) { row_t *n = row_new(c + 1); if (!n) return &g_sink; int cap = n->cap; memcpy(n, w, sizeof *n + sizeof(cell_t) * (size_t)w->n); n->ref = 1; n->cap = cap; w->ref = 1; row_drop(w); s->r[r] = w = n; }
        memset(&w->c[w->n], 0, sizeof(cell_t) * (size_t)(c + 1 - w->n));
        w->n = c + 1;
    }
    cell_t *q = &w->c[c];
    q->st = (uint16_t)st;
    return q;
}
val_t cell_val(int sh, int r, int c)
{
    val_t v; memset(&v, 0, sizeof v);
    const cell_t *q = sh >= 0 && sh < B->n ? cell_at(B->s[sh], r, c) : 0;
    if (!q) return v;
    if (q->t == C_FORM) return form_val(q->f, sh, r, c);
    v.t = q->t;
    if (q->t == C_STR) v.s = q->s; else if (q->t) v.n = q->n;
    return v;
}
int col_w256(const sheet_t *s, int c) { if (c < s->nc) { if (s->c[c].hidden) return 0; if (s->c[c].w) return s->c[c].w; } return s->defw; }
int row_h20(const sheet_t *s, int r) { if (r < s->nr && s->r[r]) { if (s->r[r]->hidden) return 0; if (s->r[r]->h) return s->r[r]->h; } return s->defh; }
col_t *col_get(sheet_t *s, int c)
{
    static col_t sink;
    if (c >= s->nc) { col_t *q = realloc(s->c, sizeof *q * (size_t)(c + 1)); if (!q) { g_nomem = 1; return &sink; } s->c = q; memset(q + s->nc, 0, sizeof *q * (size_t)(c + 1 - s->nc)); s->nc = c + 1; }
    return &s->c[c];
}
void used(const sheet_t *s, int *rows, int *cols)
{
    int r = 0, c = 0;
    for (int i = 0; i < s->nr; i++) { const row_t *w = s->r[i]; if (!w) continue; int n = w->n; while (n && !w->c[n - 1].t) n--; if (n) { r = i + 1; if (n > c) c = n; } }
    *rows = r; *cols = c;
}
const rng_t *merged(const sheet_t *s, int r, int c) { for (int i = 0; i < s->nm; i++) if (r >= s->m[i].r0 && r <= s->m[i].r1 && c >= s->m[i].c0 && c <= s->m[i].c1) return &s->m[i]; return 0; }

/* ── the workbook ── */
int style_id(book_t *b, const style_t *s)
{
    for (int i = b->nst - 1; i >= 0; i--) {
        const style_t *t = &b->st[i];
        if (t->font == s->font && t->size == s->size && t->bold == s->bold && t->italic == s->italic && t->under == s->under && t->strike == s->strike && t->color == s->color && t->fill == s->fill
            && t->ha == s->ha && t->va == s->va && t->wrap == s->wrap && t->indent == s->indent && t->fmt == s->fmt && t->base == s->base && t->own == s->own
            && t->l[0].on == s->l[0].on && t->l[1].on == s->l[1].on && t->l[2].on == s->l[2].on && t->l[3].on == s->l[3].on
            && (!s->l[0].on || t->l[0].c == s->l[0].c) && (!s->l[1].on || t->l[1].c == s->l[1].c) && (!s->l[2].on || t->l[2].c == s->l[2].c) && (!s->l[3].on || t->l[3].c == s->l[3].c)) return i;
    }
    if (b->nst >= 65000) return 0;
    if (b->nst == b->cst) { int c = b->cst ? b->cst * 2 : 64; style_t *q = realloc(b->st, sizeof *q * (size_t)c); if (!q) { g_nomem = 1; return 0; } b->st = q; b->cst = c; }
    b->st[b->nst] = *s;
    return b->nst++;
}
book_t *book_new(void) { book_t *b = calloc(1, sizeof *b); if (b) { b->sep = ','; b->nextid = 1; } return b; }
sheet_t *sheet_new(book_t *b, const char *name)
{
    sheet_t *s = calloc(1, sizeof *s);
    if (!s) { g_nomem = 1; return 0; }
    s->ref = 1; s->name = keep(name); s->defh = 300; s->defw = 2340; s->zoom = 100; s->id = b->nextid++;
    return s;
}
int sheet_add(book_t *b, int at, sheet_t *s)
{
    sheet_t **q = s ? malloc(sizeof *q * (size_t)(b->n + 1)) : 0;
    if (!q) return 0;
    if (at) memcpy(q, b->s, sizeof *q * (size_t)at);
    if (b->n > at) memcpy(q + at + 1, b->s + at, sizeof *q * (size_t)(b->n - at));
    q[at] = s;
    free(b->s); b->s = q; b->n++;
    for (int i = 0; i < b->nnm; i++) if (b->nm[i].sheet >= at) b->nm[i].sheet++;
    calc_regen();
    return 1;
}
void book_base(book_t *b)
{
    style_t s; memset(&s, 0, sizeof s);
    s.font = keep("Calibri"); s.size = 22; s.color = NOCOL; s.fill = NOCOL; s.fmt = keep("General"); s.base = -1; s.own = 0;
    style_id(b, &s);
    sheet_add(b, 0, sheet_new(b, "Sheet1"));
}
static void snap_drop(snap_t *u) { for (int i = 0; i < u->n; i++) sheet_drop(u->s[i]); free(u->s); free(u->nm); memset(u, 0, sizeof *u); }
void book_free(book_t *b)
{
    if (!b) return;
    for (int i = 0; i < b->nun; i++) snap_drop(&b->un[i]);
    for (int i = 0; i < b->n; i++) sheet_drop(b->s[i]);
    free(b->s); free(b->nm); free(b->st); free(b->sst);
    zip_close(&b->z);
    free(b);
    for (int k = 0; k < 16; k++) while (g_free[k]) { void *p = g_free[k]; memcpy(&g_free[k], p, sizeof(void *)); if (sizeof(row_t) + sizeof(cell_t) * ((size_t)4 << k) > 4000) free(p); }
    while (g_mem) { chunk_t *k = g_mem->next; free(g_mem); g_mem = k; }
    free(g_tab); g_tab = 0; g_ntab = g_nstr = 0;
    calc_regen();
}
int sheet_find(const book_t *b, const char *name, size_t n) { for (int i = 0; i < b->n; i++) if (strlen(b->s[i]->name) == n && !strncasecmp(b->s[i]->name, name, n)) return i; return -1; }

/* ── undo ── */
static int snap(book_t *b, snap_t *u)
{
    memset(u, 0, sizeof *u);
    u->s = malloc(sizeof *u->s * (size_t)(b->n + 1)); u->nm = malloc(sizeof *u->nm * (size_t)(b->nnm + 1));
    if (!u->s || !u->nm) { free(u->s); free(u->nm); u->s = 0; u->nm = 0; return 0; }
    for (int i = 0; i < b->n; i++) { u->s[i] = b->s[i]; b->s[i]->ref++; }
    if (b->nnm) memcpy(u->nm, b->nm, sizeof *u->nm * (size_t)b->nnm);
    u->n = b->n; u->nnm = b->nnm; u->act = b->act; u->sel = b->sel; u->r = b->r; u->c = b->c;
    return 1;
}
enum { UN = sizeof B->un / sizeof *B->un };
int g_group;                                                /* 1: what follows is one step; it is 2 once that has begun */
void edit(book_t *b)
{
    if (g_group == 2) { calc_dirty(); return; }
    if (g_group) g_group = 2;
    while (b->nun > b->at) snap_drop(&b->un[--b->nun]);
    if (b->nun == UN) { snap_drop(&b->un[0]); memmove(&b->un[0], &b->un[1], sizeof b->un[0] * (UN - 1)); b->nun--; }
    if (snap(b, &b->un[b->nun])) b->nun++;
    b->at = b->nun;
    b->edits++; b->changed = 1;
    calc_dirty();
}
static void put_back(book_t *b, snap_t *u)
{
    snap_t now;
    if (!snap(b, &now)) return;
    for (int i = 0; i < b->n; i++) sheet_drop(b->s[i]);
    free(b->s); free(b->nm);
    b->s = u->s; b->n = u->n; b->nm = u->nm; b->nnm = u->nnm; b->act = u->act; b->sel = u->sel; b->r = u->r; b->c = u->c;
    *u = now;
    b->edits++; b->changed = 1;
    calc_regen();
}
void edit_undo(book_t *b) { if (b->at) put_back(b, &b->un[--b->at]); }
void edit_redo(book_t *b) { if (b->at < b->nun) put_back(b, &b->un[b->at++]); }

/* ── cells ── */
static void look_fmt(cell_t *q, const char *fmt)            /* only a cell without a format of its own takes one */
{
    if (!fmt || strcmp(B->st[q->st].fmt, "General")) return;
    style_t s = B->st[q->st];
    s.fmt = keep(fmt); s.own = 1;
    q->st = (uint16_t)style_id(B, &s);
}
void put_cell(sheet_t *s, int r, int c, const char *t)
{
    double v; const char *f;
    cell_t *q = cell_w(s, r, c);
    if (!*t) { q->t = C_NONE; q->n = 0; return; }
    if (*t == '=' && t[1]) {
        sb_t o = { 0 }; char why[100];
        if (form_in(t + 1, &o, why, sizeof why)) {
            q->t = C_FORM; q->f = form_new(o.p);
            sb_free(&o);
            return;
        }
        sb_free(&o);
    }
    int text = !strcmp(B->st[q->st].fmt, "@");
    if (*t == '\'') { q->t = C_STR; q->s = keep(t + 1); return; }
    if (!text && parse_input(t, &v, &f)) {
        q->t = C_NUM; q->n = v;
        const char *was = B->st[q->st].fmt;
        if (f && !(fmt_isdate(was) && fmt_isdate(f))) look_fmt(q, f);
        return;
    }
    if (!text && (!strcasecmp(t, "TRUE") || !strcasecmp(t, "FALSE"))) { q->t = C_BOOL; q->n = (*t | 32) == 't'; return; }
    q->t = C_STR; q->s = keep(t);
}
static void fit_row(sheet_t *s, int r, int c)               /* a line with returns in it needs a higher row */
{
    const cell_t *q = cell_at(s, r, c);
    int lines = 1;
    if (!q || q->t != C_STR || !strchr(q->s, '\n')) return;
    for (const char *p = q->s; *p; p++) if (*p == '\n') lines++;
    style_t st = B->st[q->st];
    if (!st.wrap) { st.wrap = 1; st.own = 1; cell_w(s, r, c)->st = (uint16_t)style_id(B, &st); }
    row_t *w = row_w(s, r);
    int h = lines * st.size * 13;
    if (w && !w->ownh && h > row_h20(s, r)) w->h = (uint16_t)(h > 8180 ? 8180 : h);
}
void set_text(int r, int c, const char *t)
{
    edit(B);
    sheet_t *s = sheet_w(B, B->act);
    put_cell(s, r, c, t);
    fit_row(s, r, c);
    const cell_t *q = cell_at(s, r, c);
    if (q && q->t == C_FORM) { form_val(q->f, B->act, r, c); cell_t *w = cell_w(s, r, c); look_fmt(w, form_look(w->f, B->act)); }
}
void cell_edit_text(const sheet_t *s, int r, int c, sb_t *o)
{
    const cell_t *q = cell_at(s, r, c);
    if (!q || !q->t) return;
    if (q->t == C_FORM) { sb_putc(o, '='); sb_puts(o, q->f->src); return; }
    if (q->t == C_STR) { double v; const char *f; if ((q->s[0] == '=' && q->s[1]) || q->s[0] == '\'' || (strcmp(B->st[q->st].fmt, "@") && parse_input(q->s, &v, &f))) sb_putc(o, '\''); sb_puts(o, q->s); return; }
    if (q->t == C_BOOL) { sb_puts(o, q->n ? "TRUE" : "FALSE"); return; }
    if (q->t == C_ERR) { sb_puts(o, err_text((int)q->n)); return; }
    const char *f = B->st[q->st].fmt;
    if (fmt_isdate(f) && q->n >= 0) {                       /* a date as a date */
        double fr = q->n - floor(q->n);
        if (q->n < 1) fmt_num("h:mm:ss", q->n, 0, o, 0);
        else fmt_num(fr > 1e-9 ? "dd-mm-yyyy h:mm:ss" : "dd-mm-yyyy", q->n, 0, o, 0);
        return;
    }
    const char *e = f; while (*e && *e != ';') e++;
    if (e > f && e[-1] == '%') { num_text(floor(fabs(q->n) * 1e14 + .5) / 1e12 * (q->n < 0 ? -1 : 1), o); sb_putc(o, '%'); return; }
    num_text(q->n, o);
}
static void clamp(const sheet_t *s, rng_t *a) { if (a->r1 >= s->nr) a->r1 = s->nr - 1; }
void clear_range(rng_t a, int looks)
{
    edit(B);
    sheet_t *s = sheet_w(B, B->act);
    clamp(s, &a);
    for (int r = a.r0; r <= a.r1; r++) {
        if (!s->r[r]) continue;
        row_t *w = row_w(s, r);
        for (int c = a.c0; w && c <= a.c1 && c < w->n; c++) { w->c[c].t = C_NONE; w->c[c].n = 0; if (looks) w->c[c].st = 0; }
    }
}
/* every formula and name through f; o is what it becomes */
typedef struct { int own; const char *sheet, *to; int rows, at, n; rng_t a; int dr, dc; } job_t;
static int each_form(int (*f)(const char *src, int own, job_t *j, sb_t *o), job_t *j)
{
    for (int i = 0; i < B->n; i++) for (int r = 0; r < B->s[i]->nr; r++) {
        const row_t *w = B->s[i]->r[r];
        if (w) for (int c = 0; c < w->n; c++) if (w->c[c].t == C_FORM) {
            sb_t o = { 0 };
            if (f(w->c[c].f->src, i, j, &o)) {
                form_t *was = w->c[c].f, *n = form_new(o.p);
                if (n) { n->arr = was->arr; n->keep = was->keep; n->val = was->val; n->aref = was->aref; cell_w(sheet_w(B, i), r, c)->f = n; w = B->s[i]->r[r]; }
            }
            sb_free(&o);
        }
    }
    for (int i = 0; i < B->nnm; i++) { sb_t o = { 0 }; if (f(B->nm[i].src, -1, j, &o)) B->nm[i].src = keep(o.p); sb_free(&o); }
    return 0;
}
static int j_move(const char *src, int own, job_t *j, sb_t *o) { return form_move(src, own, j->sheet, j->rows, j->at, j->n, o); }
static int j_name(const char *src, int own, job_t *j, sb_t *o) { (void)own; return form_rename(src, j->sheet, j->to, o); }
static void merges_move(sheet_t *s, int rows, int at, int n)
{
    int k = 0;
    for (int i = 0; i < s->nm; i++) {
        rng_t m = s->m[i];
        int a = rows ? m.r0 : m.c0, b = rows ? m.r1 : m.c1;
        if (n > 0) { if (a >= at) a += n; if (b >= at) b += n; }
        else { int d = -n; a = a >= at + d ? a - d : a > at ? at : a; b = b >= at + d ? b - d : b >= at ? at - 1 : b; }
        if (rows) { m.r0 = a; m.r1 = b; } else { m.c0 = (int16_t)a; m.c1 = (int16_t)b; }
        if (b >= a && (m.r0 != m.r1 || m.c0 != m.c1)) s->m[k++] = m;
    }
    s->nm = k;
}
static void moved(int rows, int at, int n)
{
    job_t j; memset(&j, 0, sizeof j);
    j.sheet = B->s[B->act]->name; j.rows = rows; j.at = at; j.n = n;
    each_form(j_move, &j);
    calc_regen();
}
void rows_ins(int at, int n)
{
    if (B->s[B->act]->nr + n > MAXR) return;
    edit(B);
    sheet_t *s = sheet_w(B, B->act);
    if (at < s->nr) {
        int nr = s->nr;
        row_w(s, nr + n - 1);                               /* makes room */
        if (g_nomem) return;
        row_drop(s->r[nr + n - 1]);
        memmove(s->r + at + n, s->r + at, sizeof *s->r * (size_t)(nr - at));
        memset(s->r + at, 0, sizeof *s->r * (size_t)n);
        const row_t *up = at ? s->r[at - 1] : 0;             /* new rows look like the one above */
        if (up) for (int i = 0; i < n; i++) { row_t *w = row_new(up->n ? up->n : 1); if (!w) break; w->hasst = up->hasst; w->st = up->st; w->h = up->h; w->ownh = up->ownh; w->n = up->n; for (int c = 0; c < up->n; c++) w->c[c].st = up->c[c].st; s->r[at + i] = w; }
    }
    merges_move(s, 1, at, n);
    moved(1, at, n);
}
void rows_del(int at, int n)
{
    edit(B);
    sheet_t *s = sheet_w(B, B->act);
    if (at < s->nr) {
        int k = at + n > s->nr ? s->nr - at : n;
        for (int i = 0; i < k; i++) row_drop(s->r[at + i]);
        memmove(s->r + at, s->r + at + k, sizeof *s->r * (size_t)(s->nr - at - k));
        s->nr -= k;
    }
    merges_move(s, 1, at, -n);
    moved(1, at, -n);
}
void cols_ins(int at, int n)
{
    edit(B);
    sheet_t *s = sheet_w(B, B->act);
    for (int r = 0; r < s->nr; r++) {
        if (!s->r[r] || s->r[r]->n <= at) continue;
        int k = s->r[r]->n;
        if (k + n > MAXC) k = MAXC - n;
        cell_w(s, r, k + n - 1);
        row_t *w = s->r[r];
        memmove(&w->c[at + n], &w->c[at], sizeof(cell_t) * (size_t)(k - at));
        memset(&w->c[at], 0, sizeof(cell_t) * (size_t)n);
        if (at) for (int i = 0; i < n; i++) w->c[at + i].st = w->c[at - 1].st;
    }
    if (at < s->nc) { int k = s->nc; col_get(s, k + n - 1); memmove(&s->c[at + n], &s->c[at], sizeof(col_t) * (size_t)(k - at)); for (int i = 0; i < n; i++) if (at) s->c[at + i] = s->c[at - 1]; else memset(&s->c[at + i], 0, sizeof(col_t)); }
    merges_move(s, 0, at, n);
    moved(0, at, n);
}
void cols_del(int at, int n)
{
    edit(B);
    sheet_t *s = sheet_w(B, B->act);
    for (int r = 0; r < s->nr; r++) {
        if (!s->r[r] || s->r[r]->n <= at) continue;
        row_t *w = row_w(s, r);
        if (!w) return;
        int k = at + n > w->n ? w->n - at : n;
        memmove(&w->c[at], &w->c[at + k], sizeof(cell_t) * (size_t)(w->n - at - k));
        w->n -= k;
    }
    if (at < s->nc) { int k = at + n > s->nc ? s->nc - at : n; memmove(&s->c[at], &s->c[at + k], sizeof(col_t) * (size_t)(s->nc - at - k)); s->nc -= k; }
    merges_move(s, 0, at, -n);
    moved(0, at, -n);
}

/* ── looks ── */
static int whole_rows(const rng_t *a) { return a->c0 == 0 && a->c1 == MAXC - 1; }
static int whole_cols(const rng_t *a) { return a->r0 == 0 && a->r1 == MAXR - 1; }
/* a new style for every cell: made once for each old one */
typedef struct { uint16_t was, now; } pair_t;
static uint16_t restyle(uint16_t st, void (*f)(style_t *, int), int v)
{
    style_t s = B->st[st];
    f(&s, v);
    s.own = 1;
    return (uint16_t)style_id(B, &s);
}
void set_looks(rng_t a, void (*f)(style_t *s, int v), int v)
{
    static pair_t p[64];
    int np = 0;
    edit(B);
    sheet_t *s = sheet_w(B, B->act);
#define NOW(old, out) do { uint16_t o_ = (uint16_t)(old); int k_ = 0; while (k_ < np && p[k_].was != o_) k_++; if (k_ == np) { pair_t q_ = { o_, restyle(o_, f, v) }; if (np < 64) np++; else k_ = 63; p[k_] = q_; } out = p[k_].now; } while (0)
    if (whole_cols(&a)) for (int c = a.c0; c <= a.c1 && (c < 256 || c < s->nc); c++) { col_t *q = col_get(s, c); NOW(q->st, q->st); }
    else if (whole_rows(&a)) for (int r = a.r0; r <= a.r1; r++) { row_t *w = row_w(s, r); if (!w) return; NOW(w->hasst ? w->st : 0, w->st); w->hasst = 1; }
    if (whole_cols(&a) || whole_rows(&a)) {                  /* and the cells that have their own */
        for (int r = a.r0; r <= a.r1 && r < s->nr; r++) {
            if (!s->r[r]) continue;
            row_t *w = row_w(s, r);
            if (!w) return;
            for (int c = a.c0; c <= a.c1; c++) { if (c >= w->n) { if (w->hasst && whole_cols(&a) && c < 256) { uint16_t n; NOW(w->st, n); cell_w(s, r, c)->st = n; w = s->r[r]; continue; } break; } if (w->c[c].t || w->c[c].st) NOW(w->c[c].st, w->c[c].st); }
        }
        return;
    }
    if ((double)(a.r1 - a.r0 + 1) * (a.c1 - a.c0 + 1) > 3e6) return;
    for (int r = a.r0; r <= a.r1; r++) for (int c = a.c0; c <= a.c1; c++) { cell_t *q = cell_w(s, r, c); NOW(q->st, q->st); }
#undef NOW
}
/* kind: 0 none, 1 all, 2 around, 3 below, 4 above, 5 thick around, 6 double below */
void set_lines(rng_t a, int kind, uint32_t color)
{
    edit(B);
    sheet_t *s = sheet_w(B, B->act);
    int cols, rows;
    used(s, &rows, &cols);
    if (a.r1 - a.r0 > 5000) a.r1 = rows > a.r0 ? rows - 1 : a.r0;
    if (a.c1 - a.c0 > 300) a.c1 = (int16_t)(cols > a.c0 ? cols - 1 : a.c0);
    for (int r = a.r0; r <= a.r1; r++) for (int c = a.c0; c <= a.c1; c++) {
        cell_t *q = cell_w(s, r, c);
        style_t t = B->st[q->st];
        int e[4] = { c == a.c0, c == a.c1, r == a.r0, r == a.r1 };
        for (int k = 0; k < 4; k++) {
            int on = kind == 1 ? 1 : kind == 2 ? (e[k] ? 1 : -1) : kind == 3 ? (k == 3 && e[k] ? 1 : -1) : kind == 4 ? (k == 2 && e[k] ? 1 : -1) : kind == 5 ? (e[k] ? 2 : -1) : kind == 6 ? (k == 3 && e[k] ? 6 : -1) : 0;
            if (on >= 0) { t.l[k].on = (uint8_t)on; t.l[k].c = on ? color : 0; }
        }
        t.own = 1;
        q->st = (uint16_t)style_id(B, &t);
    }
    if (!kind) {                                            /* the neighbours' side of the same lines */
        for (int r = a.r0; r <= a.r1; r++) for (int k = 0; k < 2; k++) { int c = k ? a.c1 + 1 : a.c0 - 1; const cell_t *q = cell_at(s, r, c); if (q && B->st[q->st].l[k ? 0 : 1].on) { style_t t = B->st[q->st]; t.l[k ? 0 : 1].on = 0; t.own = 1; cell_w(s, r, c)->st = (uint16_t)style_id(B, &t); } }
        for (int c = a.c0; c <= a.c1; c++) for (int k = 0; k < 2; k++) { int r = k ? a.r1 + 1 : a.r0 - 1; const cell_t *q = cell_at(s, r, c); if (q && B->st[q->st].l[k ? 2 : 3].on) { style_t t = B->st[q->st]; t.l[k ? 2 : 3].on = 0; t.own = 1; cell_w(s, r, c)->st = (uint16_t)style_id(B, &t); } }
    }
}
static void center(style_t *s, int v) { (void)v; s->ha = 2; }
void unmerge(rng_t a)
{
    edit(B);
    sheet_t *s = sheet_w(B, B->act);
    int k = 0;
    for (int i = 0; i < s->nm; i++) if (s->m[i].r1 < a.r0 || s->m[i].r0 > a.r1 || s->m[i].c1 < a.c0 || s->m[i].c0 > a.c1) s->m[k++] = s->m[i];
    s->nm = k;
}
void merge(rng_t a)
{
    if ((a.r0 == a.r1 && a.c0 == a.c1) || a.r1 - a.r0 > 10000 || a.c1 - a.c0 > 1000) return;
    unmerge(a);
    sheet_t *s = sheet_w(B, B->act);
    rng_t *m = realloc(s->m, sizeof *m * (size_t)(s->nm + 1));
    if (!m) return;
    s->m = m; m[s->nm++] = a;
    cell_t *first = cell_w(s, a.r0, a.c0);
    for (int r = a.r0; r <= a.r1; r++) for (int c = a.c0; c <= a.c1; c++) {
        if (r == a.r0 && c == a.c0) continue;
        const cell_t *q = cell_at(s, r, c);
        if (!q || !q->t) continue;
        cell_t *w = cell_w(s, r, c);
        first = cell_w(s, a.r0, a.c0);
        if (!first->t) { first->t = w->t; first->n = w->n; if (w->t == C_STR) first->s = w->s; else if (w->t == C_FORM) first->f = w->f; }        /* the first thing in it stays */
        w->t = C_NONE; w->n = 0;
    }
    first = cell_w(s, a.r0, a.c0);
    first->st = restyle(first->st, center, 0);
}

/* ── sorting, filling, copying ── */
static int g_down, g_scol, g_ssh; static int32_t g_srow;
static int vcmp(const val_t *a, const val_t *b)
{
    if (!a->t || !b->t) return a->t ? -1 : b->t ? 1 : 0;    /* empty ones last, whichever way */
    int r;
    if (a->t != b->t) r = a->t < b->t ? -1 : 1;
    else if (a->t == C_STR) {
        const char *x = a->s, *y = b->s, *ex = x + strlen(x), *ey = y + strlen(y);
        r = 0;
        while (!r && x < ex && y < ey) { uint32_t p = to_lower(utf8_next(&x, ex)), q = to_lower(utf8_next(&y, ey)); r = p < q ? -1 : p > q; }
        if (!r) r = x < ex ? 1 : y < ey ? -1 : 0;
    } else r = a->n < b->n ? -1 : a->n > b->n;
    return g_down ? -r : r;
}
typedef struct { val_t v; int r; } key_t_;
static int kcmp(const void *a, const void *b) { const key_t_ *x = a, *y = b; int r = vcmp(&x->v, &y->v); return r ? r : x->r - y->r; }
void sort_range(rng_t a, int col, int down)
{
    sheet_t *s = B->s[B->act];
    clamp(s, &a);
    int n = a.r1 - a.r0 + 1;
    if (n < 2) return;
    key_t_ *k = malloc(sizeof *k * (size_t)n);
    int w = a.c1 - a.c0 + 1, cols, rows;
    used(s, &rows, &cols);
    if (a.c0 + w > cols) w = cols - a.c0;
    if (w < 1) { free(k); return; }
    cell_t *all = malloc(sizeof *all * (size_t)n * (size_t)w);
    if (!k || !all) { free(k); free(all); g_nomem = 1; return; }
    (void)g_scol; (void)g_ssh; (void)g_srow;
    g_down = down;
    for (int i = 0; i < n; i++) { k[i].v = cell_val(B->act, a.r0 + i, col); k[i].r = i; if (k[i].v.t == C_STR && !*k[i].v.s) k[i].v.t = C_NONE; }
    qsort(k, (size_t)n, sizeof *k, kcmp);
    for (int i = 0; i < n; i++) for (int c = 0; c < w; c++) { const cell_t *q = cell_at(s, a.r0 + i, a.c0 + c); if (q) all[i * w + c] = *q; else memset(&all[i * w + c], 0, sizeof *all); }
    edit(B);
    s = sheet_w(B, B->act);
    for (int i = 0; i < n; i++) for (int c = 0; c < w; c++) {
        cell_t q = all[k[i].r * w + c];
        if (q.t == C_FORM && k[i].r != i) { sb_t o = { 0 }; form_shift(q.f->src, i - k[i].r, 0, &o); q.f = form_new(o.p); sb_free(&o); }
        if (!q.t && !q.st && !cell_at(s, a.r0 + i, a.c0 + c)) continue;
        *cell_w(s, a.r0 + i, a.c0 + c) = q;
    }
    free(k); free(all);
    calc_dirty();
}
static const char *const SERIES[4][12] = { { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" }, { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" },
    { "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday" }, { "Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun" } };
/* what comes k steps after the n cells v (k from 0; from the end of them; back: k < 0) */
static void put_series(sheet_t *s, int r, int c, const cell_t *v, int n, int k, int down)
{
    int i = ((k % n) + n) % n;                               /* the cell it is a copy of */
    const cell_t *q = &v[i];
    cell_t *o = cell_w(s, r, c);
    int nums = 0, dates = 0;
    for (int j = 0; j < n; j++) if (v[j].t == C_NUM) { nums++; if (fmt_isdate(B->st[v[j].st].fmt)) dates++; }
    *o = *q;
    if (q->t == C_FORM) {
        sb_t b = { 0 };
        int d = k - i;                                       /* how far from its original */
        form_shift(q->f->src, down ? d : 0, down ? 0 : d, &b);
        o->f = form_new(b.p);
        sb_free(&b);
    } else if (nums == n && (n > 1 || dates)) {
        if (dates && n == 1) o->n = q->n + (q->n < 1 ? k / 24.0 : k);
        else {                                               /* the straight line through them */
            double sx = 0, sy = 0, xx = 0, xy = 0;
            for (int j = 0; j < n; j++) { sx += j; sy += v[j].n; xx += (double)j * j; xy += j * v[j].n; }
            double m = (xy - sx * sy / n) / (xx - sx * sx / n), b = (sy - m * sx) / n;
            double x = m * k + b; char t[40];
            snprintf(t, sizeof t, "%.13g", x);               /* 0.3, not 0.30000000000000004 */
            o->n = strtod(t, 0);
        }
    } else if (q->t == C_STR) {
        for (int l = 0; l < 4; l++) { int m = l < 2 ? 12 : 7; for (int j = 0; j < m; j++) if (!strcasecmp(q->s, SERIES[l][j])) { int st = 1; if (n > 1) for (int z = 0; z < m; z++) if (v[1].t == C_STR && v[0].t == C_STR && !strcasecmp(v[0].s, SERIES[l][z])) for (int y = 0; y < m; y++) if (!strcasecmp(v[1].s, SERIES[l][y])) st = y - z; (void)j; int base = j - i * st; o->s = keep(SERIES[l][(((base + k * st) % m) + m) % m]); return; } }
        size_t len = strlen(q->s), d = len;                  /* Week 1, Week 2 */
        while (d && q->s[d - 1] >= '0' && q->s[d - 1] <= '9') d--;
        if (d < len && d > 0 && len - d < 9) {
            int a = atoi(q->s + d), st = 1; char t[300];
            if (n > 1) { size_t e = strlen(v[1].t == C_STR ? v[1].s : ""), f = strlen(v[0].t == C_STR ? v[0].s : ""); size_t e0 = e, f0 = f; while (e && v[1].s[e - 1] >= '0' && v[1].s[e - 1] <= '9') e--; while (f && v[0].s[f - 1] >= '0' && v[0].s[f - 1] <= '9') f--; if (e < e0 && f < f0 && e == f && !strncmp(v[0].s, v[1].s, e)) st = atoi(v[1].s + e) - atoi(v[0].s + f); else st = 0; }
            if (st && d < sizeof t - 16) { memcpy(t, q->s, d); snprintf(t + d, sizeof t - d, "%0*d", (int)(q->s[d] == '0' ? len - d : 1), abs(a + (k - i) * st)); o->s = keep(t); }
        }
    }
}
void fill_range(rng_t from, rng_t to)
{
    edit(B);
    sheet_t *s = sheet_w(B, B->act);
    int down = to.r0 != from.r0 || to.r1 != from.r1, n = down ? from.r1 - from.r0 + 1 : from.c1 - from.c0 + 1;
    cell_t *v = malloc(sizeof *v * (size_t)n);
    if (!v) return;
    for (int j = down ? from.c0 : from.r0; j <= (down ? from.c1 : from.r1); j++) {
        for (int i = 0; i < n; i++) { const cell_t *q = down ? cell_at(s, from.r0 + i, j) : cell_at(s, j, from.c0 + i); if (q) v[i] = *q; else { memset(&v[i], 0, sizeof *v); v[i].st = (uint16_t)(down ? cell_st(s, from.r0 + i, j) : cell_st(s, j, from.c0 + i)); } }
        for (int k = down ? to.r0 - from.r0 : to.c0 - from.c0; k <= (down ? to.r1 - from.r0 : to.c1 - from.c0); k++) if (k < 0 || k >= n) put_series(s, down ? from.r0 + k : j, down ? j : from.c0 + k, v, n, k, down);
    }
    free(v);
    calc_dirty();
}
static int j_cut(const char *src, int own, job_t *j, sb_t *o)       /* what pointed at the cells that were moved goes with them */
{
    fref_t f[200];
    int n = form_refs(src, own, f, 200), at = 0, ch = 0;
    for (int i = 0; i < n; i++) {
        if (f[i].sh != j->own || f[i].r.r0 < j->a.r0 || f[i].r.r1 > j->a.r1 || f[i].r.c0 < j->a.c0 || f[i].r.c1 > j->a.c1) continue;
        sb_t t = { 0 };
        char *one = malloc((size_t)(f[i].b - f[i].a) + 1);
        if (!one) return 0;
        int k = 0;
        sb_add(o, src + at, (size_t)(f[i].a - at));
        /* without its $, so it all moves; they are put back below */
        for (int p = f[i].a; p < f[i].b; p++) one[k++] = src[p];
        one[k] = 0;
        char *ex = strrchr(one, '!'), *body = ex ? ex + 1 : one; char plain[60]; int d[4] = { 0 }, w = 0, seen = 0;
        k = 0;
        for (char *p = body; *p && k < 59; p++) { if (*p == '$') { d[w * 2 + (seen || (p[1] >= '0' && p[1] <= '9'))] = 1; continue; } if (*p == ':') { w = 1; seen = 0; } else seen = 1; plain[k++] = *p; }
        plain[k] = 0;
        form_shift(plain, j->dr, j->dc, &t);
        sb_add(o, one, (size_t)(body - one));
        w = 0; seen = 0;
        for (size_t q = 0; q < t.n; q++) { char c = t.p[q]; int dig = c >= '0' && c <= '9', prev = q && t.p[q - 1] != ':'; if (c == ':') { w = 1; sb_putc(o, c); continue; } if (!prev && !dig && d[w * 2]) sb_putc(o, '$'); if (dig && !(q && t.p[q - 1] >= '0' && t.p[q - 1] <= '9') && d[w * 2 + 1]) sb_putc(o, '$'); sb_putc(o, c); }
        sb_free(&t); free(one);
        at = f[i].b; ch = 1;
    }
    sb_puts(o, src + at);
    return ch;
}
void paste_cells(const sheet_t *from, rng_t a, int r0, int c0, int cut, int what)
{
    int w = a.c1 - a.c0 + 1, h = a.r1 - a.r0 + 1, cols, rows;
    used(from, &rows, &cols);
    int src = -1;
    for (int i = 0; i < B->n; i++) if (B->s[i]->id == from->id) src = i;
    if (whole_cols(&a)) { h = from->nr - a.r0; r0 = 0; }
    if (whole_rows(&a)) { w = cols - a.c0; c0 = 0; }
    if (h < 1) h = 1;
    if (w < 1) w = 1;
    if (r0 + h > MAXR) h = MAXR - r0;
    if (c0 + w > MAXC) w = MAXC - c0;
    cell_t *all = malloc(sizeof *all * (size_t)w * (size_t)h);
    if (!all) { g_nomem = 1; return; }
    for (int r = 0; r < h; r++) for (int c = 0; c < w; c++) {
        const cell_t *q = cell_at(from, a.r0 + r, a.c0 + c);
        cell_t *o = &all[r * w + c];
        if (q) *o = *q; else memset(o, 0, sizeof *o);
        if (!o->t) o->st = (uint16_t)cell_st(from, a.r0 + r, a.c0 + c);
        if (what == 1 && o->t == C_FORM) { val_t v = o->f->val; o->t = v.t; if (v.t == C_STR) o->s = v.s; else o->n = v.n; }
    }
    edit(B);
    if (cut && src >= 0) {
        sheet_t *s = sheet_w(B, src);
        for (int r = 0; r < h; r++) for (int c = 0; c < w; c++) if (cell_at(s, a.r0 + r, a.c0 + c)) { cell_t *q = cell_w(s, a.r0 + r, a.c0 + c); q->t = C_NONE; q->n = 0; q->st = 0; }
    }
    sheet_t *s = sheet_w(B, B->act);
    for (int r = 0; r < h; r++) for (int c = 0; c < w; c++) {
        cell_t q = all[r * w + c];
        if (!q.t && !q.st && !cell_at(s, r0 + r, c0 + c)) continue;
        cell_t *o = cell_w(s, r0 + r, c0 + c);
        if (what == 2) { o->st = q.st; continue; }
        if (what == 1) q.st = o->st;
        if (q.t == C_FORM) { sb_t b = { 0 }; int arr = q.f->arr; if (cut) sb_puts(&b, q.f->src); else form_shift(q.f->src, r0 - a.r0, c0 - a.c0, &b); q.f = form_new(b.p); if (q.f) q.f->arr = arr == 1; sb_free(&b); }
        *o = q;
    }
    free(all);
    if (what != 1) {                                         /* merged cells and the widths of whole columns */
        rng_t t = { r0, r0 + h - 1, (int16_t)c0, (int16_t)(c0 + w - 1) };
        int k = 0;
        for (int i = 0; i < s->nm; i++) if (s->m[i].r1 < t.r0 || s->m[i].r0 > t.r1 || s->m[i].c1 < t.c0 || s->m[i].c0 > t.c1) s->m[k++] = s->m[i];
        s->nm = k;
        for (int i = 0; i < from->nm; i++) {
            rng_t m = from->m[i];
            if (m.r0 < a.r0 || m.r1 > a.r0 + h - 1 || m.c0 < a.c0 || m.c1 > a.c0 + w - 1) continue;
            rng_t *q = realloc(s->m, sizeof *q * (size_t)(s->nm + 1));
            if (!q) break;
            s->m = q;
            q[s->nm++] = (rng_t){ m.r0 - a.r0 + r0, m.r1 - a.r0 + r0, (int16_t)(m.c0 - a.c0 + c0), (int16_t)(m.c1 - a.c0 + c0) };
        }
        if (whole_cols(&a)) for (int c = 0; c < w; c++) if (a.c0 + c < from->nc) { col_t q = from->c[a.c0 + c]; *col_get(s, c0 + c) = q; }
    }
    if (cut && src >= 0) {
        if (src == B->act) { job_t j; memset(&j, 0, sizeof j); j.own = src; j.a = a; j.dr = r0 - a.r0; j.dc = c0 - a.c0; each_form(j_cut, &j); }
    }
    calc_regen();
}

/* ── sheets ── */
void sheet_rename(int i, const char *name)
{
    edit(B);
    job_t j; memset(&j, 0, sizeof j);
    j.sheet = B->s[i]->name; j.to = name;
    each_form(j_name, &j);
    sheet_w(B, i)->name = keep(name);
    calc_regen();
}
void sheet_del(int i)
{
    if (B->n < 2) return;
    edit(B);
    job_t j; memset(&j, 0, sizeof j);
    j.sheet = B->s[i]->name;
    each_form(j_name, &j);
    sheet_drop(B->s[i]);
    memmove(B->s + i, B->s + i + 1, sizeof *B->s * (size_t)(B->n - i - 1));
    B->n--;
    int k = 0;
    for (int q = 0; q < B->nnm; q++) if (B->nm[q].sheet != i) { B->nm[k] = B->nm[q]; if (B->nm[k].sheet > i) B->nm[k].sheet--; k++; }
    B->nnm = k;
    if (B->act >= B->n) B->act = B->n - 1;
    calc_regen();
}
void sheet_copy_of(int i)
{
    char n[80];
    edit(B);
    sheet_t *t = sheet_dup(B->s[i]);
    if (!t) return;
    for (int k = 2; k < 1000; k++) { snprintf(n, sizeof n, "%.24s (%d)", t->name, k); if (sheet_find(B, n, strlen(n)) < 0) break; }
    t->name = keep(n); t->part = t->rid = 0; t->id = B->nextid++;
    for (int r = 0; r < t->nr; r++) if (t->r[r]) for (int c = 0; c < t->r[r]->n; c++) if (t->r[r]->c[c].t == C_FORM) { form_t *f = t->r[r]->c[c].f, *g = form_new(f->src); if (g) { form_t was = *f; g->arr = was.arr; g->keep = was.keep; g->val = was.val; g->aref = was.aref; cell_w(t, r, c)->f = g; } }
    sheet_add(B, i + 1, t);
    B->act = i + 1;
}
void sheet_move(int i, int to)
{
    if (to < 0 || to >= B->n || i == to) return;
    edit(B);
    sheet_t *s = B->s[i];
    memmove(B->s + i, B->s + i + 1, sizeof *B->s * (size_t)(B->n - i - 1));
    memmove(B->s + to + 1, B->s + to, sizeof *B->s * (size_t)(B->n - 1 - to));
    B->s[to] = s;
    for (int q = 0; q < B->nnm; q++) { int *k = &B->nm[q].sheet; if (*k == i) *k = to; else if (i < to && *k > i && *k <= to) --*k; else if (to < i && *k >= to && *k < i) ++*k; }
    B->act = to;
    calc_regen();
}

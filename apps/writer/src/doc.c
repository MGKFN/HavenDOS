/* doc.c -- the document in memory, and everything that changes it. */
#include "doc.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define GROW(ptr, n, cap) do { if ((n) >= (cap)) { int c_ = (cap) ? (cap) * 2 : 32; void *q_ = realloc((ptr), sizeof *(ptr) * (size_t)c_); if (!q_) oom(); (ptr) = q_; (cap) = c_; } } while (0)
static void __attribute__((noreturn)) oom(void)
{
    hv_message("Writer", "There is not enough memory for this. Close other apps and try again.");
    exit(1);
}

/* ── the pools ── */
int d_str(doc_t *d, const char *s, size_t n)
{
    if (!n) return 0;
    for (int i = d->ns - 1; i > 0; i--) if (d->s[i][0] == s[0] && !strncmp(d->s[i], s, n) && !d->s[i][n]) return i;
    if (d->ns > 32000) return 0;
    GROW(d->s, d->ns, d->cs);
    if (!(d->s[d->ns] = strndup(s, n))) oom();
    return d->ns++;
}
int d_cf(doc_t *d, const cf_t *f)
{
    for (int i = 0; i < d->ncf; i++) if (!memcmp(&d->cf[i], f, sizeof *f)) return i;
    if (d->ncf > 65000) return 0;
    GROW(d->cf, d->ncf, d->ccf);
    d->cf[d->ncf] = *f;
    return d->ncf++;
}
int d_obj(doc_t *d, const obj_t *o) { if (d->nob > 65000) return 0; GROW(d->ob, d->nob, d->cob); d->ob[d->nob] = *o; return d->nob++; }
int d_tabs(doc_t *d, const tabs_t *t)
{
    for (int i = 0; i < d->nts; i++) if (d->ts[i].n == t->n && !memcmp(d->ts[i].t, t->t, sizeof(tab_t) * (size_t)t->n)) return i;
    tabs_t *q = realloc(d->ts, sizeof *q * (size_t)(d->nts + 1));
    if (!q || d->nts > 30000) oom();
    d->ts = q; q[d->nts] = *t;
    return d->nts++;
}
int d_table(doc_t *d, const table_t *t)
{
    GROW(d->tb, d->ntb, d->ctb);
    table_t *n = &d->tb[d->ntb];
    *n = *t;
    n->col = malloc(sizeof(int) * (size_t)(t->ncol + 1));
    n->r = malloc(sizeof(row_t) * (size_t)(t->nrow + 1));
    if (!n->col || !n->r) oom();
    memcpy(n->col, t->col, sizeof(int) * (size_t)t->ncol);
    for (int i = 0; i < t->nrow; i++) {
        n->r[i] = t->r[i];
        if (!(n->r[i].c = malloc(sizeof(cell_t) * (size_t)(t->r[i].n + 1)))) oom();
        memcpy(n->r[i].c, t->r[i].c, sizeof(cell_t) * (size_t)t->r[i].n);
    }
    return d->ntb++;
}
int d_style(doc_t *d, const char *id) { for (int i = 0; i < d->nst; i++) if (!strcmp(d->st[i].id, id)) return i; return -1; }
int d_style_named(doc_t *d, const char *n) { for (int i = 0; i < d->nst; i++) if (!d->st[i].kind && !strcasecmp(d->st[i].name, n)) return i; return -1; }

/* ── paragraphs ── */
para_t *para_new(doc_t *d, int style)
{
    para_t *p = calloc(1, sizeof *p);
    if (!p) oom();
    if (style < 0 || style >= d->nst) style = 0;
    if (d->nst) { p->pf = d->st[style].pf; p->pf.style = (int16_t)style; p->endf = (uint16_t)d_cf(d, &d->st[style].cf); }
    return p;
}
para_t *para_copy(const para_t *p)
{
    para_t *q = malloc(sizeof *q);
    if (!q) oom();
    *q = *p;
    q->ln = 0; q->nln = q->cln = q->wide = 0;
    q->cap = p->n; q->t = 0;
    if (p->n) { if (!(q->t = malloc(sizeof(ch_t) * (size_t)p->n))) oom(); memcpy(q->t, p->t, sizeof(ch_t) * (size_t)p->n); }
    return q;
}
void para_free(para_t *p) { if (p) { free(p->t); free(p->ln); free(p); } }
int para_ins(para_t *p, int at, const ch_t *t, int n)
{
    if (n <= 0) return 0;
    if (p->n + n > p->cap) {
        int c = p->n + n + 16 + p->n / 2;
        ch_t *q = realloc(p->t, sizeof *q * (size_t)c);
        if (!q) oom();
        p->t = q; p->cap = c;
    }
    memmove(p->t + at + n, p->t + at, sizeof(ch_t) * (size_t)(p->n - at));
    memcpy(p->t + at, t, sizeof(ch_t) * (size_t)n);
    p->n += n; p->wide = 0;
    return n;
}
void para_del(para_t *p, int at, int n)
{
    if (n <= 0) return;
    memmove(p->t + at, p->t + at + n, sizeof(ch_t) * (size_t)(p->n - at - n));
    p->n -= n; p->wide = 0;
}
int list_ins(para_t ***l, int *n, int *cap, int at, para_t *p)
{
    GROW(*l, *n, *cap);
    memmove(*l + at + 1, *l + at, sizeof(para_t *) * (size_t)(*n - at));
    (*l)[at] = p; ++*n;
    return at;
}
static void ins(doc_t *d, int at, para_t *p) { list_ins(&d->p, &d->n, &d->cap, at, p); }
static void del(doc_t *d, int at, int n)
{
    for (int i = 0; i < n; i++) para_free(d->p[at + i]);
    if (d->n > at + n) memmove(d->p + at, d->p + at + n, sizeof(para_t *) * (size_t)(d->n - at - n));
    d->n -= n;
}

/* ── a new document ── */
static int add_style(doc_t *d, const char *id, const char *name, int based)
{
    GROW(d->st, d->nst, d->cst);
    style_t *s = &d->st[d->nst];
    memset(s, 0, sizeof *s);
    strlcpy(s->id, id, sizeof s->id); strlcpy(s->name, name, sizeof s->name);
    s->based = based; s->done = 2;                    /* 2: made here, written into styles.xml when it is used */
    if (based >= 0) { s->pf = d->st[based].pf; s->cf = d->st[based].cf; }
    s->pf.style = (int16_t)d->nst;
    return d->nst++;
}
/* every style the menu offers, unless the document has its own */
void doc_base(doc_t *d)
{
    static const struct { const char *id, *name; int size, before, after; uint32_t color; int bold, italic; } t[] = {
        { "Title", "Title", 56, 0, 120, AUTO, 0, 0 }, { "Subtitle", "Subtitle", 28, 0, 160, 0x5A5A5A, 0, 0 },
        { "Heading1", "heading 1", 32, 360, 80, 0x0F4761, 1, 0 }, { "Heading2", "heading 2", 26, 160, 80, 0x0F4761, 1, 0 }, { "Heading3", "heading 3", 24, 160, 80, 0x0F4761, 0, 0 },
        { "Quote", "Quote", 0, 160, 160, 0x404040, 0, 1 }, { "ListParagraph", "List Paragraph", 0, -1, -1, 0, 0, 0 } };
    if (!d->nst) {
        int k = add_style(d, "Normal", "Normal", -1);
        style_t *s = &d->st[k];
        s->cf.color = AUTO; s->cf.size = 22; s->cf.font = (int16_t)d_str(d, "Calibri", 7);
        s->pf.after = 160; s->pf.line = 259; s->dflt = 1;
    }
    int normal = 0;
    for (int i = 0; i < d->nst; i++) if (d->st[i].dflt && !d->st[i].kind) normal = i;
    for (int i = 0; i < (int)(sizeof t / sizeof t[0]); i++) {
        if (d_style_named(d, t[i].name) >= 0) continue;
        char id[40];
        strlcpy(id, t[i].id, sizeof id);
        if (d_style(d, id) >= 0) strlcat(id, "HD", sizeof id);     /* the id is taken by something else */
        style_t *s = &d->st[add_style(d, id, t[i].name, normal)];
        if (t[i].size) s->cf.size = (int16_t)t[i].size;
        if (t[i].color) s->cf.color = t[i].color;
        if (t[i].before >= 0) { s->pf.before = t[i].before; s->pf.after = t[i].after; }
        s->cf.bold = (uint8_t)t[i].bold; s->cf.italic = (uint8_t)t[i].italic;
        if (!strncmp(t[i].name, "heading", 7)) s->pf.keepnext = 1;
        if (!strcmp(t[i].id, "Title")) s->pf.line = 240;
        if (!strcmp(t[i].id, "Quote")) { s->pf.align = 1; }
        if (!strcmp(t[i].id, "ListParagraph")) { s->pf.left = 720; s->pf.tight = 1; }
    }
}
doc_t *doc_new(void)
{
    doc_t *d = calloc(1, sizeof *d);
    if (!d) oom();
    GROW(d->s, d->ns, d->cs);
    d->s[0] = strdup(""); d->ns = 1;
    tabs_t none = { 0 };
    d_tabs(d, &none);
    d->pw = 11906; d->ph = 16838;                      /* A4 */
    d->ml = d->mr = d->mt = d->mb = 1417; d->mhead = d->mfoot = 708; d->deftab = 708;
    return d;
}
static void undo_free(undo_t *u) { for (int i = 0; i < u->nold; i++) para_free(u->old[i]); free(u->old); memset(u, 0, sizeof *u); }
void doc_free(doc_t *d)
{
    if (!d) return;
    for (int i = 0; i < d->n; i++) para_free(d->p[i]);
    for (int k = 0; k < 4; k++) { for (int i = 0; i < d->nhf[k]; i++) para_free(d->hf[k][i]); free(d->hf[k]); }
    for (int i = 0; i < d->nun; i++) undo_free(&d->un[i]);
    for (int i = 0; i < d->ns; i++) free(d->s[i]);
    for (int i = 0; i < d->nim; i++) { free(d->im[i].data); hv_image_free(d->im[i].im); hv_image_free(d->im[i].small); }
    for (int i = 0; i < d->ntb; i++) { for (int r = 0; r < d->tb[i].nrow; r++) free(d->tb[i].r[r].c); free(d->tb[i].r); free(d->tb[i].col); }
    if (d->haszip) zip_close(&d->z);
    free(d->p); free(d->cf); free(d->s); free(d->st); free(d->ob); free(d->im); free(d->tb); free(d->ab); free(d->nu); free(d->ts); free(d->pre); free(d->sect); free(d->looks);
    free(d);
}

/* ── lists ── */
int d_newnum(doc_t *d, int bullet)
{
    int ab = -1, id = 1;
    for (int i = 0; i < d->nab; i++) if (d->ab[i].id == -1 - bullet) ab = i;     /* ours: -1 numbers, -2 bullets */
    if (ab < 0) {
        absnum_t *q = realloc(d->ab, sizeof *q * (size_t)(d->nab + 1));
        if (!q) oom();
        d->ab = q; ab = d->nab++;
        memset(&q[ab], 0, sizeof *q);
        q[ab].id = -1 - bullet;
        for (int l = 0; l < 9; l++) {
            lvl_t *v = &q[ab].l[l];
            static const char *const nf[3] = { "decimal", "lowerLetter", "lowerRoman" };
            static const char *const bu[3] = { "\xE2\x80\xA2", "\xE2\x97\x8B", "\xE2\x96\xAA" };      /* round, open, square */
            strcpy(v->fmt, bullet ? "bullet" : nf[l % 3]);
            if (bullet) strcpy(v->text, bu[l % 3]); else snprintf(v->text, sizeof v->text, "%%%d.", l + 1);
            v->start = 1; v->left = 720 + 720 * l; v->first = -360; v->bullet = bullet;
        }
    }
    num_t *q = realloc(d->nu, sizeof *q * (size_t)(d->nnu + 1));
    if (!q) oom();
    d->nu = q;
    for (int i = 0; i < d->nnu; i++) if (q[i].id >= id) id = q[i].id + 1;
    q[d->nnu].id = id; q[d->nnu].abs = ab; q[d->nnu].isnew = 1;
    for (int l = 0; l < 9; l++) q[d->nnu].start[l] = bullet ? -1 : 1;
    d->nnu++;
    return id;
}

/* ── undo ── */
static undo_t g_cur;
void edit_begin(doc_t *d, int at, int n)
{
    memset(&g_cur, 0, sizeof g_cur);
    g_cur.at = at; g_cur.nold = n; g_cur.c = d->c; g_cur.a = d->a;
    if (!(g_cur.old = malloc(sizeof(para_t *) * (size_t)(n + 1)))) oom();
    for (int i = 0; i < n; i++) g_cur.old[i] = para_copy(d->p[at + i]);
}
void edit_end(doc_t *d, int nnew, int typing)
{
    g_cur.nnew = nnew; g_cur.typing = typing;
    for (int i = 0; i < nnew; i++) d->p[g_cur.at + i]->wide = 0;
    d->changed = 1; d->edits++; d->laid = 0;
    while (d->nun > d->cun) undo_free(&d->un[--d->nun]);
    undo_t *l = d->nun ? &d->un[d->nun - 1] : 0;
    /* letters typed one after another are undone together */
    if (typing && l && l->typing == typing && l->at == g_cur.at && l->nnew == 1 && nnew == 1 && g_cur.nold == 1) { undo_free(&g_cur); return; }
    if (d->nun == 300) { undo_free(&d->un[0]); memmove(d->un, d->un + 1, sizeof(undo_t) * 299); d->nun--; }
    d->un[d->nun++] = g_cur; d->cun = d->nun;
    memset(&g_cur, 0, sizeof g_cur);
}
static void swap_back(doc_t *d, undo_t *u)
{
    int nn = u->nnew;
    para_t **now = malloc(sizeof(para_t *) * (size_t)(nn + 1));
    if (!now) oom();
    memcpy(now, d->p + u->at, sizeof(para_t *) * (size_t)nn);
    memmove(d->p + u->at, d->p + u->at + nn, sizeof(para_t *) * (size_t)(d->n - u->at - nn));
    d->n -= nn;
    for (int i = 0; i < u->nold; i++) { u->old[i]->wide = 0; ins(d, u->at + i, u->old[i]); }
    free(u->old);
    u->old = now; u->nnew = u->nold; u->nold = nn;
    pos_t c = d->c, a = d->a;
    d->c = u->c; d->a = u->a; u->c = c; u->a = a;
    d->changed = 1; d->edits++; d->laid = 0;
}
int edit_undo(doc_t *d) { if (!d->cun) return 0; swap_back(d, &d->un[--d->cun]); d->un[d->cun].typing = 0; if (d->cun) d->un[d->cun - 1].typing = 0; return 1; }
int edit_redo(doc_t *d) { if (d->cun >= d->nun) return 0; swap_back(d, &d->un[d->cun++]); return 1; }

/* ── the selection ── */
int pos_cmp(pos_t a, pos_t b) { return a.p != b.p ? (a.p < b.p ? -1 : 1) : a.i != b.i ? (a.i < b.i ? -1 : 1) : 0; }
int has_sel(const doc_t *d) { return pos_cmp(d->c, d->a) != 0; }
void sel_get(doc_t *d, pos_t *a, pos_t *b) { if (pos_cmp(d->a, d->c) <= 0) { *a = d->a; *b = d->c; } else { *a = d->c; *b = d->a; } }
int g_next_fmt = -1;
uint16_t cur_fmt(doc_t *d)
{
    if (g_next_fmt >= 0) return (uint16_t)g_next_fmt;
    pos_t a, b;
    sel_get(d, &a, &b);
    para_t *p = d->p[a.p];
    if (!p->n) return p->endf;
    return has_sel(d) && a.i < p->n ? p->t[a.i].f : p->t[a.i ? a.i - 1 : 0].f;
}
static int same_cell(const para_t *a, const para_t *b) { return a->tbl == b->tbl && a->row == b->row && a->cell == b->cell; }
/* what a new letter there looks like: like the one before, without its link */
static uint16_t typed_fmt(doc_t *d)
{
    uint16_t f = cur_fmt(d);
    if (!d->cf[f].wrap) return f;
    para_t *p = d->p[d->c.p];
    if (d->c.i < p->n && d->cf[p->t[d->c.i].f].wrap == d->cf[f].wrap) return f;      /* in the middle of it */
    cf_t c = d->cf[f];
    c.wrap = 0;
    if (c.rstyle) { const style_t *s = &d->st[p->pf.style]; c.rstyle = 0; c.color = s->cf.color; c.under = s->cf.under; }
    return (uint16_t)d_cf(d, &c);
}
/* takes a..b out of the paragraphs a.p..b.p; how many are left of them */
static int cut(doc_t *d, pos_t a, pos_t b)
{
    para_t *p = d->p[a.p], *q = d->p[b.p];
    if (a.p == b.p) { para_del(p, a.i, b.i - a.i); return 1; }
    if (!p->tbl && !q->tbl) {                  /* nothing but text at both ends: what is between goes, tables too */
        para_del(p, a.i, p->n - a.i);
        if (!a.i && !p->n && b.i < q->n) { p->pf = q->pf; p->endf = q->endf; }
        para_ins(p, a.i, q->t + b.i, q->n - b.i);
        del(d, a.p + 1, b.p - a.p);
        return 1;
    }
    /* cells stay, and lose their text */
    int last = b.p, left = b.p - a.p + 1;
    for (int k = last; k >= a.p; k--) {
        para_t *x = d->p[k];
        int from = k == a.p ? a.i : 0, to = k == b.p ? b.i : x->n;
        para_del(x, from, to - from);
        int twin = (k > 0 && same_cell(d->p[k - 1], x)) && k > a.p;
        if (twin && !x->n) { del(d, k, 1); left--; }
    }
    return left;
}
void sel_delete(doc_t *d)
{
    pos_t a, b;
    if (!has_sel(d)) return;
    sel_get(d, &a, &b);
    edit_begin(d, a.p, b.p - a.p + 1);
    int n = cut(d, a, b);
    d->c = d->a = a;
    edit_end(d, n, 0);
}
/* puts paragraphs' texts at the caret; the first joins the one it is in */
static int put(doc_t *d, para_t **l, int n, int looks)
{
    para_t *p = d->p[d->c.p];
    if (n == 1) { para_ins(p, d->c.i, l[0]->t, l[0]->n); d->c.i += l[0]->n; d->a = d->c; return 1; }
    para_t *tail = para_copy(p);
    para_del(tail, 0, d->c.i);
    para_del(p, d->c.i, p->n - d->c.i);
    if (looks && !p->n) { p->pf = l[0]->pf; }
    para_ins(p, p->n, l[0]->t, l[0]->n);
    for (int i = 1; i < n; i++) {
        para_t *q = i == n - 1 ? tail : para_copy(p);
        if (i < n - 1) { para_del(q, 0, q->n); if (looks) { q->pf = l[i]->pf; q->endf = l[i]->endf; } }
        if (i == n - 1) { if (looks && !tail->n) { q->pf = l[i]->pf; q->endf = l[i]->endf; } d->c.i = l[i]->n; }
        para_ins(q, 0, l[i]->t, l[i]->n);
        ins(d, d->c.p + i, q);
    }
    d->c.p += n - 1; d->a = d->c;
    return n;
}
static void replace(doc_t *d, para_t **l, int n, int looks, int typing)
{
    pos_t a, b;
    sel_get(d, &a, &b);
    if (d->p[a.p]->raw || d->p[b.p]->raw) return;      /* a block that is only kept */
    edit_begin(d, a.p, b.p - a.p + 1);
    int left = has_sel(d) ? cut(d, a, b) : 1;
    d->c = d->a = a;
    left += put(d, l, n, looks) - 1;
    edit_end(d, left, typing);
    g_next_fmt = -1;
}
void type_text(doc_t *d, const ch_t *t, int n, int typing)
{
    int np = 1, k = 0, at = 0;
    for (int i = 0; i < n; i++) if (t[i].c == '\n') np++;
    para_t **l = malloc(sizeof(para_t *) * (size_t)np);
    if (!l) oom();
    uint16_t f = typed_fmt(d);
    for (int i = 0; i <= n; i++) if (i == n || t[i].c == '\n') {
        l[k] = calloc(1, sizeof(para_t));
        if (!l[k]) oom();
        para_ins(l[k], 0, t + at, i - at);
        for (int j = 0; j < l[k]->n; j++) if (l[k]->t[j].c != OBJ) l[k]->t[j].f = f;
        for (int j = 0; j < l[k]->n; j++) if (l[k]->t[j].c == OBJ) l[k]->t[j].f = f;
        k++; at = i + 1;
    }
    replace(d, l, np, 0, typing && np == 1 && !has_sel(d) ? 1 : 0);
    for (int i = 0; i < np; i++) para_free(l[i]);
    free(l);
}
void type_paras(doc_t *d, para_t **l, int n) { replace(d, l, n, 1, 0); }

static void unlist(doc_t *d, para_t *p);
void key_enter(doc_t *d)
{
    if (has_sel(d)) sel_delete(d);
    para_t *p = d->p[d->c.p];
    if (p->raw) {                                      /* behind a kept block: a fresh paragraph after it */
        edit_begin(d, d->c.p, 1);
        ins(d, d->c.p + 1, para_new(d, 0));
        d->c.p++; d->c.i = 0; d->a = d->c;
        edit_end(d, 2, 0);
        return;
    }
    if (p->pf.num && !p->n) {                          /* Enter on an empty item ends the list */
        edit_begin(d, d->c.p, 1);
        if (p->pf.lvl) { p->pf.lvl--; }
        else unlist(d, p);
        edit_end(d, 1, 0);
        return;
    }
    uint16_t f = typed_fmt(d);
    edit_begin(d, d->c.p, 1);
    para_t *q = para_copy(p);
    para_del(q, 0, d->c.i);
    para_del(p, d->c.i, p->n - d->c.i);
    q->pf.pagebefore = 0;
    if (!q->n && !strncasecmp(d->st[p->pf.style].name, "heading", 7) + !strcasecmp(d->st[p->pf.style].name, "Title") > 0) {
        /* after a heading comes ordinary text */
        int s = 0;
        for (int i = 0; i < d->nst; i++) if (d->st[i].dflt && !d->st[i].kind) s = i;
        q->pf = d->st[s].pf; q->pf.style = (int16_t)s; q->endf = (uint16_t)d_cf(d, &d->st[s].cf);
    } else q->endf = f;
    if (!p->n) p->endf = f;
    if (strstr(d->s[p->pf.extra], "<w:sectPr")) p->pf.extra = 0;        /* a section ends once: at the second half */
    ins(d, d->c.p + 1, q);
    d->c.p++; d->c.i = 0; d->a = d->c;
    edit_end(d, 2, 0);
    g_next_fmt = -1;
}
/* out of its list: the bullet, the indent and the style that lists have */
static void unlist(doc_t *d, para_t *p)
{
    p->pf.num = 0; p->pf.lvl = 0; p->pf.first = 0; p->pf.left = 0;
    if (!strcasecmp(d->st[p->pf.style].name, "List Paragraph")) for (int i = 0; i < d->nst; i++) if (d->st[i].dflt && !d->st[i].kind) { to_style(d, p, i); break; }
}
static void join_next(doc_t *d, int k)                  /* paragraph k + 1 goes on in k */
{
    para_t *p = d->p[k], *q = d->p[k + 1];
    if (!same_cell(p, q)) return;
    edit_begin(d, k, 2);
    int at = p->n;
    if (p->raw || q->raw) {                             /* a kept block: deleted whole, or the empty line beside it */
        if (q->raw && p->n) at = p->n;
        del(d, q->raw ? k + 1 : p->raw && !q->n ? k + 1 : k, 1);
    } else {
        if (!p->n) { p->pf = q->pf; p->endf = q->endf; }
        para_ins(p, p->n, q->t, q->n);
        del(d, k + 1, 1);
    }
    d->c.p = k; d->c.i = at > d->p[k]->n ? d->p[k]->n : at; d->a = d->c;
    edit_end(d, 1, 0);
}
void key_back(doc_t *d)
{
    if (has_sel(d)) { sel_delete(d); return; }
    para_t *p = d->p[d->c.p];
    if (d->c.i > 0) {
        edit_begin(d, d->c.p, 1);
        d->c.i--;
        uint16_t f = p->t[d->c.i].f;
        para_del(p, d->c.i, 1);
        if (!p->n) p->endf = f;
        d->a = d->c;
        edit_end(d, 1, 2);
        return;
    }
    if (p->pf.num || p->pf.left > 0) {                  /* first the bullet goes, then the indent */
        edit_begin(d, d->c.p, 1);
        if (p->pf.num) { p->pf.num = 0; p->pf.first = 0; } else { p->pf.left = p->pf.left > d->deftab ? p->pf.left - d->deftab : 0; if (p->pf.first < 0) p->pf.first = 0; }
        edit_end(d, 1, 0);
        return;
    }
    if (d->c.p > 0) join_next(d, d->c.p - 1);
}
void key_del(doc_t *d)
{
    if (has_sel(d)) { sel_delete(d); return; }
    para_t *p = d->p[d->c.p];
    if (d->c.i < p->n) {
        edit_begin(d, d->c.p, 1);
        para_del(p, d->c.i, 1);
        edit_end(d, 1, 3);
    } else if (d->c.p + 1 < d->n) join_next(d, d->c.p);
}

/* ── looks ── */
void set_chars(doc_t *d, cfn_t fn, int v)
{
    pos_t a, b;
    if (!has_sel(d)) {                                  /* what is typed next */
        cf_t f = d->cf[typed_fmt(d)];
        fn(d, &f, v);
        g_next_fmt = d_cf(d, &f);
        para_t *p = d->p[d->c.p];
        if (!p->n) p->endf = (uint16_t)g_next_fmt;
        return;
    }
    sel_get(d, &a, &b);
    edit_begin(d, a.p, b.p - a.p + 1);
    int was = -1, now = 0;
    for (int k = a.p; k <= b.p; k++) {
        para_t *p = d->p[k];
        int i0 = k == a.p ? a.i : 0, i1 = k == b.p ? b.i : p->n;
        for (int i = i0; i < i1; i++) {
            if (p->t[i].f != was) { was = p->t[i].f; cf_t f = d->cf[was]; fn(d, &f, v); now = d_cf(d, &f); }
            p->t[i].f = (uint16_t)now;
        }
        if (k < b.p || !p->n) { cf_t f = d->cf[p->endf]; fn(d, &f, v); p->endf = (uint16_t)d_cf(d, &f); }
    }
    edit_end(d, b.p - a.p + 1, 0);
}
void set_paras(doc_t *d, pfn_t fn, int v)
{
    pos_t a, b;
    sel_get(d, &a, &b);
    edit_begin(d, a.p, b.p - a.p + 1);
    for (int k = a.p; k <= b.p; k++) if (!d->p[k]->raw) fn(d, d->p[k], v);
    edit_end(d, b.p - a.p + 1, 0);
}
/* a character keeps what somebody set on it, and follows the style in the rest */
static uint16_t restyle(doc_t *d, uint16_t fi, const cf_t *o, const cf_t *n)
{
    cf_t f = d->cf[fi];
    if (f.bold == o->bold) f.bold = n->bold;
    if (f.italic == o->italic) f.italic = n->italic;
    if (f.under == o->under) f.under = n->under;
    if (f.strike == o->strike) f.strike = n->strike;
    if (f.caps == o->caps) f.caps = n->caps;
    if (f.color == o->color) f.color = n->color;
    if (f.font == o->font) f.font = n->font;
    if (f.size == o->size) f.size = n->size;
    return (uint16_t)d_cf(d, &f);
}
void to_style(doc_t *d, para_t *p, int s)
{
    cf_t o = d->st[p->pf.style].cf, n = d->st[s].cf;
    int16_t extra = p->pf.extra, num = p->pf.num; uint8_t lvl = p->pf.lvl;
    int left = p->pf.left, first = p->pf.first;
    for (int i = 0; i < p->n; i++) p->t[i].f = restyle(d, p->t[i].f, &o, &n);
    p->endf = restyle(d, p->endf, &o, &n);
    p->pf = d->st[s].pf; p->pf.style = (int16_t)s; p->pf.extra = extra;
    if (num && !p->pf.num) { p->pf.num = num; p->pf.lvl = lvl; p->pf.left = left; p->pf.first = first; }
}
void set_style(doc_t *d, int s) { set_paras(d, to_style, s); g_next_fmt = -1; }

/* ── tables ── */
void tbl_insert(doc_t *d, int rows, int cols)
{
    if (d->p[d->c.p]->tbl) return;                       /* a table in a table: not here */
    table_t t = { 0 };
    int col[16], wide = (d->pw - d->ml - d->mr) / cols;
    row_t r[64] = { { 0 } };
    cell_t c[16] = { { 0 } };
    static const char *const pr = "<w:tblPr><w:tblW w:w=\"0\" w:type=\"auto\"/><w:tblBorders><w:top w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"auto\"/>"
        "<w:left w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"auto\"/><w:bottom w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"auto\"/>"
        "<w:right w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"auto\"/><w:insideH w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"auto\"/>"
        "<w:insideV w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"auto\"/></w:tblBorders></w:tblPr>";
    if (cols > 16) cols = 16;
    if (rows > 64) rows = 64;
    for (int i = 0; i < cols; i++) { col[i] = wide; c[i].span = 1; c[i].w = wide; }
    for (int i = 0; i < rows; i++) { r[i].n = cols; r[i].c = c; }
    t.pr = (int16_t)d_str(d, pr, strlen(pr)); t.lines = 1; t.ncol = cols; t.col = col; t.nrow = rows; t.r = r;
    int k = d_table(d, &t) + 1;
    if (has_sel(d)) sel_delete(d);
    int at = d->c.p, n0 = 1, n = 0;
    edit_begin(d, at, 1);
    para_t *p = d->p[at];
    int s = p->pf.style;
    if (d->c.i > 0) {                                     /* the text after the caret goes under the table */
        para_t *q = para_copy(p);
        para_del(q, 0, d->c.i);
        para_del(p, d->c.i, p->n - d->c.i);
        ins(d, at + 1, q);
        at++; n0 = 2;
    }
    for (int i = 0; i < rows; i++) for (int j = 0; j < cols; j++) {
        para_t *q = para_new(d, s);
        q->pf.after = 0; q->pf.line = 240; q->pf.before = 0;
        q->tbl = k; q->row = i; q->cell = j;
        ins(d, at + n++, q);
    }
    d->c.p = at; d->c.i = 0; d->a = d->c;
    edit_end(d, n0 + n, 0);
}
void tbl_op(doc_t *d, int op)
{
    para_t *cp = d->p[d->c.p];
    if (!cp->tbl) return;
    int a = d->c.p, b = d->c.p, row = cp->row, cell = cp->cell, was = cp->tbl;
    while (a > 0 && d->p[a - 1]->tbl == was) a--;
    while (b + 1 < d->n && d->p[b + 1]->tbl == was) b++;
    table_t t = d->tb[was - 1];
    int total = b - a + 1;
    if (op == T_DEL || (op == T_DEL_ROW && t.nrow == 1) || (op == T_DEL_COL && t.r[row].n == 1)) {
        edit_begin(d, a, total);
        del(d, a, total);
        int n = 0;
        if (a >= d->n || a == 0) { ins(d, a, para_new(d, 0)); n = 1; }
        d->c.p = a; d->c.i = 0; d->a = d->c;
        edit_end(d, n, 0);
        return;
    }
    if (op == T_COL_LEFT || op == T_COL_RIGHT || op == T_DEL_COL)
        for (int i = 0; i < t.nrow; i++) if (t.r[i].n != t.ncol) { hv_message("Table", "This table has joined cells. Its columns can only be changed in Word."); return; }
    int nt = d_table(d, &t);                              /* the changed one */
    table_t *q = &d->tb[nt];
    if (op == T_ROW_ABOVE || op == T_ROW_BELOW) {
        int at = row + (op == T_ROW_BELOW);
        row_t *r = realloc(q->r, sizeof *r * (size_t)(q->nrow + 2));
        if (!r) oom();
        q->r = r;
        memmove(r + at + 1, r + at, sizeof *r * (size_t)(q->nrow - at));
        r[at] = d->tb[was - 1].r[row]; r[at].head = 0;
        if (!(r[at].c = malloc(sizeof(cell_t) * (size_t)(r[at].n + 1)))) oom();
        memcpy(r[at].c, d->tb[was - 1].r[row].c, sizeof(cell_t) * (size_t)r[at].n);
        q->nrow++;
    } else if (op == T_DEL_ROW) {
        free(q->r[row].c);
        memmove(q->r + row, q->r + row + 1, sizeof(row_t) * (size_t)(q->nrow - row - 1));
        q->nrow--;
    } else {
        int at = cell + (op == T_COL_RIGHT), sum = 0, sum2 = 0;
        int *col = realloc(q->col, sizeof(int) * (size_t)(q->ncol + 2));
        if (!col) oom();
        q->col = col;
        for (int i = 0; i < q->ncol; i++) sum += col[i];
        if (op == T_DEL_COL) { memmove(col + cell, col + cell + 1, sizeof(int) * (size_t)(q->ncol - cell - 1)); q->ncol--; }
        else { memmove(col + at + 1, col + at, sizeof(int) * (size_t)(q->ncol - at)); col[at] = d->tb[was - 1].col[cell]; q->ncol++; }
        for (int i = 0; i < q->ncol; i++) sum2 += col[i];
        for (int i = 0; i < q->ncol; i++) col[i] = (int)((long long)col[i] * sum / (sum2 ? sum2 : 1));    /* as wide as it was */
        for (int i = 0; i < q->nrow; i++) {
            row_t *r = &q->r[i];
            cell_t *c = realloc(r->c, sizeof *c * (size_t)(r->n + 2));
            if (!c) oom();
            r->c = c;
            if (op == T_DEL_COL) { memmove(c + cell, c + cell + 1, sizeof *c * (size_t)(r->n - cell - 1)); r->n--; }
            else { cell_t like = c[cell]; memmove(c + at + 1, c + at, sizeof *c * (size_t)(r->n - at)); c[at] = like; r->n++; }
            for (int j = 0; j < r->n; j++) c[j].w = col[j];
        }
    }
    edit_begin(d, a, total);
    int here = 0;
    for (int k = b; k >= a; k--) {                        /* the paragraphs, from the last */
        para_t *p = d->p[k];
        int first = k == a || !same_cell(d->p[k - 1], p);
        if ((op == T_DEL_ROW && p->row == row) || (op == T_DEL_COL && p->cell == cell)) { del(d, k, 1); total--; continue; }
        int r0 = p->row, c0 = p->cell;
        p->tbl = nt + 1; p->wide = 0;
        if (op == T_DEL_ROW && r0 > row) p->row--;
        if (op == T_DEL_COL && c0 > cell) p->cell--;
        if (op == T_COL_LEFT || op == T_COL_RIGHT) {
            int at = cell + (op == T_COL_RIGHT);
            if (c0 >= at) p->cell++;
            if (first && c0 == cell) {
                para_t *e = para_copy(p);
                para_del(e, 0, e->n); e->cell = at; e->raw = 0; e->pf.num = 0;
                int kk = k;
                if (op == T_COL_RIGHT) while (kk <= b + 1000000 && kk < d->n && d->p[kk]->tbl == nt + 1 && d->p[kk]->row == r0 && d->p[kk]->cell == c0) kk++;
                ins(d, kk, e); total++;
            }
        }
    }
    if (op == T_ROW_ABOVE || op == T_ROW_BELOW) {
        int at = row + (op == T_ROW_BELOW), k = a, n = q->r[at].n;
        for (int i = a; i < a + total; i++) if (d->p[i]->row >= at) d->p[i]->row++;
        while (k < a + total && d->p[k]->row < at) k++;
        para_t *model = d->p[d->c.p];
        for (int j = 0; j < n; j++) {
            para_t *e = para_copy(model);
            para_del(e, 0, e->n); e->tbl = nt + 1; e->row = at; e->cell = j; e->raw = 0; e->pf.num = 0; e->wide = 0;
            ins(d, k + j, e); total++;
        }
        here = k;
    } else {
        here = a;
        int wr = op == T_DEL_ROW && row >= q->nrow ? q->nrow - 1 : row, wc = op == T_DEL_COL ? (cell >= q->ncol ? q->ncol - 1 : cell) : op == T_COL_RIGHT ? cell + 1 : cell;
        for (int i = a; i < a + total; i++) if (d->p[i]->row == wr && d->p[i]->cell == wc) { here = i; break; }
    }
    d->c.p = here; d->c.i = 0; d->a = d->c;
    edit_end(d, total, 0);
}

/* ── finding, counting ── */
int find_next(doc_t *d, const uint32_t *w, int n, int any, int back)
{
    pos_t s = d->c, a, b;
    sel_get(d, &a, &b);
    if (n <= 0) return 0;
    s = back ? a : b;
    for (int step = 0; step <= d->n; step++) {
        int k = ((s.p + (back ? -step : step)) % d->n + d->n) % d->n;
        para_t *p = d->p[k];
        int i0 = back ? p->n - n : 0;
        if (!step) i0 = back ? s.i - n : s.i;
        for (int i = i0; back ? i >= 0 : i + n <= p->n; i += back ? -1 : 1) {
            int j = 0;
            if (i + n > p->n) continue;
            while (j < n && (p->t[i + j].c == w[j] || (any && to_lower(p->t[i + j].c) == to_lower(w[j])))) j++;
            if (j == n) { d->a.p = d->c.p = k; d->a.i = i; d->c.i = i + n; return 1; }
        }
    }
    return 0;
}
int doc_words(doc_t *d, int *chars)
{
    int w = 0, c = 0;
    for (int k = 0; k < d->n; k++) {
        int in = 0;
        for (int i = 0; i < d->p[k]->n; i++) {
            uint32_t x = d->p[k]->t[i].c;
            int blank = x <= ' ' || x == 0xA0 || x == OBJ;
            if (!blank && !in) w++;
            in = !blank;
            if (x >= ' ' && x != OBJ) c++;
        }
    }
    if (chars) *chars = c;
    return w;
}
void sel_text(doc_t *d, sb_t *o)
{
    pos_t a, b;
    sel_get(d, &a, &b);
    for (int k = a.p; k <= b.p; k++) {
        para_t *p = d->p[k];
        int i0 = k == a.p ? a.i : 0, i1 = k == b.p ? b.i : p->n;
        for (int i = i0; i < i1; i++) { uint32_t c = p->t[i].c; if (c == OBJ) continue; if (c == BRK_L || c == BRK_P) c = '\n'; sb_utf8(o, c); }
        if (k < b.p) sb_putc(o, p->tbl && d->p[k + 1]->tbl == p->tbl && d->p[k + 1]->row == p->row ? '\t' : '\n');
    }
}

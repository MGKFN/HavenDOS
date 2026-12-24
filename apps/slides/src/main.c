/* main.c -- Slides: the window, the mouse, the keys and the files. */
#include "deck.h"
#include "show.h"
#include "../../writer/src/ui.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

HV_STACK(1024 * 1024);

static deck_t  *D;
#define SL (D->s[D->cur])
static char     g_path[HV_PATH_MAX];                /* "" until it is saved */
static int      g_quit, g_slides, g_notes = 1;      /* g_slides: the keys mean the list of slides; g_notes: the field is open */
static uint32_t g_acted, g_kept, g_kept_edits;

/* where the caret is: in a shape, in a table's cell, or in the notes */
enum { E_NONE, E_SHAPE, E_CELL, E_NOTES };
static int      g_ed, g_sh, g_cell;                 /* which; the shape's place in the slide; the cell */
static pos_t    g_a, g_c;                           /* from, to */
static int      g_next = -1, g_type = 't';          /* the format of what is typed next; typing in one go is one step back */
static double   g_goal = -1;
static body_t   g_nb;                               /* the notes, as text to be edited */
static const char *g_nof;                           /* made from these */
static uint32_t g_nrev;
static int      g_nw = 100, g_nsy;                  /* how wide the notes are, in pixels */

static shape_t *g_clip; static int g_nclip;         /* shapes that were copied */
static slide_t *g_clips;                            /* or a slide */
static body_t   g_clipb; static int g_cliph;        /* or words, with their looks; whose links they use */
static char    *g_cliptext;

static double   g_z; static int g_ox, g_oy;         /* pixels an EMU; where the slide's corner is */
static int      g_zoom;                             /* percent, 0: fits */
static int64_t  g_sx, g_sy, g_ty;                   /* scrolled: the slide, the list */
static int      g_tshow = 1;
enum { DR_NONE, DR_TEXT, DR_LINE, DR_ARROW, DR_GEO };
static int      g_draw;                             /* what the next drag on the slide draws */
static char     g_find[60];

static const char *base_name(const char *p) { const char *b = strrchr(p, '/'); return b ? b + 1 : p; }
static int ends(const char *s, const char *e) { size_t a = strlen(s), b = strlen(e); return a >= b && !strcasecmp(s + a - b, e); }
static int same(pos_t a, pos_t b) { return a.p == b.p && a.i == b.i; }
static int before(pos_t a, pos_t b) { return a.p < b.p || (a.p == b.p && a.i < b.i); }
static void sel_get(pos_t *a, pos_t *b) { if (before(g_c, g_a)) { *a = g_c; *b = g_a; } else { *a = g_a; *b = g_c; } }
static void ctx(ctx_t *c) { ctx_make(c, D, SL->layout, D->cur + 1); }

/* ── what is selected ── */
static int  nsel(void) { int n = 0; for (int i = 0; i < SL->n; i++) n += SL->s[i].sel; return n; }
static int  first_sel(void) { for (int i = 0; i < SL->n; i++) if (SL->s[i].sel) return i; return -1; }
static void sel_none(void) { for (int i = 0; i < SL->n; i++) SL->s[i].sel = 0; }
static void ed_end(void) { g_ed = E_NONE; g_next = -1; g_goal = -1; g_type ^= 32; }
static void sel_one(int i) { sel_none(); if (i >= 0 && i < SL->n) SL->s[i].sel = 1; g_slides = 0; }
static void leave(void) { ed_end(); sel_none(); }
static void go_slide(int k)
{
    if (k < 0) k = 0;
    if (k >= D->n) k = D->n - 1;
    if (k == D->cur) return;
    if (g_ed != E_NOTES) leave(); else { sel_none(); g_a = g_c = (pos_t){ 0, 0 }; g_nsy = 0; }
    D->cur = k; g_tshow = 1;
}

/* ── the text under the caret ── */
typedef struct { ctx_t c; shape_t v; look_t k; } tgt_t;      /* v: a shape with that text, for text.c */
static void notes_load(void)
{
    static uint32_t rev;
    if (g_nof == SL->notes && g_nrev == SL->rev && rev) return;
    g_nof = SL->notes; g_nrev = rev = SL->rev;
    body_clear(&g_nb);
    memset(&g_nb, 0, sizeof g_nb);
    g_nb.p = calloc(1, sizeof(para_t)); g_nb.np = g_nb.p != 0;
    if (!g_nb.p) return;
    cf_t f; memset(&f, 0, sizeof f);
    int cf = dk_cf(D, &f);
    g_nb.p[0].endf = (uint16_t)cf;
    const char *t = SL->notes ? SL->notes : "", *e = t + strlen(t);
    while (t < e) {
        ch_t c = { utf8_next(&t, e), (uint16_t)cf };
        if (c.c == '\n') { para_split(&g_nb, g_nb.np - 1, g_nb.p[g_nb.np - 1].n); g_nb.p[g_nb.np - 1].endf = (uint16_t)cf; }
        else if (c.c >= 32 || c.c == '\t') para_ins(&g_nb.p[g_nb.np - 1], g_nb.p[g_nb.np - 1].n, &c, 1);
    }
}
static void notes_tgt(tgt_t *t)
{
    static const shape_t none;
    ctx(&t->c);
    t->v = none; t->v.idx = -1; t->v.tx = g_nb;
    look(&t->c, &t->v, &t->k);
    t->k.x = t->k.y = 0; t->k.w = (int)(g_nw * 9525.0 * 100 / ui_sc); t->k.h = 1000000;
    for (int i = 0; i < 4; i++) t->k.ins[i] = 0;
    for (int i = 0; i < 9; i++) { t->k.l[i].cf.size = 1100; t->k.l[i].cf.col = c_rgb(T.text); t->k.l[i].cf.font = "Calibri"; }
}
static double notes_z(void) { return ui_sc / 100.0 / 9525; }
static int tgt(tgt_t *t)
{
    if (g_ed == E_NONE) return 0;
    if (g_ed == E_NOTES) { notes_load(); notes_tgt(t); return 1; }
    if (g_sh < 0 || g_sh >= SL->n) { g_ed = E_NONE; return 0; }
    const shape_t *s = &SL->s[g_sh];
    ctx(&t->c);
    if (g_ed == E_CELL) {
        if (!s->tb || g_cell >= s->tb->nc * s->tb->nr) { g_ed = E_NONE; return 0; }
        cell_look(&t->c, s, g_cell / s->tb->nc, g_cell % s->tb->nc, &t->k);
        memset(&t->v, 0, sizeof t->v); t->v.idx = -1; t->v.home = s->home; t->v.tx = s->tb->c[g_cell].tx;
    } else { t->v = *s; look(&t->c, s, &t->k); }
    return 1;
}
static void into(const body_t *b, pos_t *p)               /* undo can leave the caret behind the end */
{
    if (p->p >= b->np) *p = (pos_t){ b->np ? b->np - 1 : 0, b->np ? b->p[b->np - 1].n : 0 };
    if (p->i > (b->np ? b->p[p->p].n : 0)) p->i = b->np ? b->p[p->p].n : 0;
}
static const body_t *ed_body(void)
{
    const body_t *b = 0;
    if (g_ed == E_NOTES) { notes_load(); b = &g_nb; }
    else if (g_ed) {
        const shape_t *s = g_sh >= 0 && g_sh < SL->n ? &SL->s[g_sh] : 0;
        if (s && g_ed == E_CELL && s->tb && g_cell < s->tb->nc * s->tb->nr) b = &s->tb->c[g_cell].tx;
        if (s && g_ed == E_SHAPE && s->kind == S_SHAPE) b = &s->tx;
        if (!b) g_ed = E_NONE;
    }
    if (b) { into(b, &g_a); into(b, &g_c); }
    return b;
}
static void cell_need(body_t *b)
{
    cf_t f; memset(&f, 0, sizeof f);
    if (b->np || !(b->p = calloc(1, sizeof(para_t)))) return;
    b->np = 1; b->p[0].endf = (uint16_t)dk_cf(D, &f);
}
static body_t *change(int what)                           /* the same, to be changed: a step of undo begins */
{
    slide_t *s = slide_edit(D, what);
    if (g_ed == E_NOTES) { g_nrev = s->rev; g_nof = s->notes; return &g_nb; }
    shape_t *q = &s->s[g_sh];
    q->dirty |= D_TEXT;
    if (g_ed == E_CELL) { cell_need(&q->tb->c[g_cell].tx); return &q->tb->c[g_cell].tx; }
    body_need(D, q); q->hastx = 1;
    return &q->tx;
}
static void refit(slide_t *s, shape_t *q)                 /* after its words or its size changed */
{
    ctx_t c; look_t k; lay_t l;
    ctx(&c);
    (void)s;
    if (q->kind == S_TABLE) { if (table_grow(&c, q)) { q->tb->changed = 1; q->dirty |= D_GEOM; } return; }
    if (q->kind == S_GROUP || !q->hastx) return;
    look(&c, q, &k);
    if (k.fit == 1) { if (fit_scale(&c, q, &k)) q->dirty |= D_TEXT; }
    else if (k.fit == 2 && q->tx.np) {
        lay_text(&c, q, &k, &l);
        int h = (int)l.tall + k.ins[1] + k.ins[3], w = k.wrap ? k.w : (int)l.wide + k.ins[0] + k.ins[2];
        lay_free(&l);
        if (h != k.h || w != k.w) { q->x = k.x; q->y = k.y; q->w = w; q->h = h; q->rot = k.rot; q->hasxf = 1; q->dirty |= D_GEOM; }
    }
}
static void changed(void)
{
    slide_t *s = SL;
    if (g_ed == E_NOTES) {
        sb_t o = { 0 };
        body_utf8(&g_nb, &o);
        free(s->notes);
        s->notes = o.p; s->notesdirty = 1; s->rev = next_rev();
        g_nof = s->notes; g_nrev = s->rev;
    } else if (g_ed) refit(s, &s->s[g_sh]);
    s->rev = next_rev();
    if (g_ed == E_NOTES) g_nrev = s->rev;
    g_tshow = 1;
}
static void ed_shape(int i, int cell, int all)            /* the caret goes into a shape */
{
    const shape_t *s = &SL->s[i];
    if (s->kind == S_TABLE ? !s->tb : s->kind != S_SHAPE) return;
    sel_one(i);
    ed_end();
    g_ed = s->kind == S_TABLE ? E_CELL : E_SHAPE; g_sh = i; g_cell = cell < 0 ? 0 : cell;
    const body_t *b = ed_body();
    g_a = (pos_t){ 0, 0 }; g_c = (pos_t){ b->np ? b->np - 1 : 0, b->np ? b->p[b->np - 1].n : 0 };
    if (!all) g_a = g_c;
    g_acted = hv_ms();
}

/* ── changing text ── */
static int fmt_at(const body_t *b, pos_t p)
{
    if (!b->np || p.p >= b->np) return 0;
    const para_t *q = &b->p[p.p];
    return q->n ? q->t[p.i > 0 ? (p.i <= q->n ? p.i : q->n) - 1 : 0].f : q->endf;
}
static void cut_range(body_t *b, pos_t x, pos_t y)
{
    if (x.p == y.p) { if (y.i - x.i == b->p[x.p].n && y.i > x.i) b->p[x.p].endf = b->p[x.p].t[x.i].f; para_del(&b->p[x.p], x.i, y.i - x.i); return; }
    para_del(&b->p[y.p], 0, y.i);
    para_del(&b->p[x.p], x.i, b->p[x.p].n - x.i);
    for (int k = y.p - 1; k > x.p; k--) { para_del(&b->p[k], 0, b->p[k].n); para_join(b, k); }
    para_join(b, x.p);
}
static void drop_sel(body_t *b) { pos_t x, y; sel_get(&x, &y); if (!same(x, y)) cut_range(b, x, y); g_a = g_c = x; }
static void type_chars(const uint32_t *t, int n, int typing)
{
    const body_t *was = ed_body();
    if (!was) return;
    pos_t x, y;
    sel_get(&x, &y);
    int f = g_next >= 0 ? g_next : same(x, y) || x.i == was->p[x.p].n ? fmt_at(was, x) : was->p[x.p].t[x.i].f;
    body_t *b = change(typing ? g_type : 0);
    if (!b->np) return;
    drop_sel(b);
    for (int i = 0; i < n; i++) {
        para_t *p = &b->p[g_c.p];
        if (t[i] == '\n') { para_split(b, g_c.p, g_c.i); b->p[g_c.p + 1].endf = (uint16_t)f; g_c.p++; g_c.i = 0; continue; }
        ch_t c = { t[i], (uint16_t)f };
        if (!p->n) p->endf = (uint16_t)f;
        if (para_ins(p, g_c.i, &c, 1)) g_c.i++;
    }
    g_a = g_c; g_next = -1;
    changed();
}
static void type_utf8(const char *s, size_t len)
{
    const char *p = s, *e = s + len;
    int utf = 1, n = 0;
    while (p < e) if (utf8_next(&p, e) == 0xFFFD) { utf = 0; break; }
    uint32_t *t = malloc((len + 1) * 4);
    if (!t) return;
    for (p = s; p < e;) {
        uint32_t c = utf ? utf8_next(&p, e) : (uint8_t)*p++;
        if (c == '\r') { if (p < e && *p == '\n') continue; c = '\n'; }
        if (c >= 32 || c == '\n' || c == '\t') t[n++] = c;
    }
    type_chars(t, n, 0);
    free(t);
}
static int is_word(uint32_t c) { return is_letter(c) || c == '\''; }
static pos_t step(const body_t *b, pos_t p, int dir, int word)
{
    if (!b->np) return p;
    do {
        const para_t *q = &b->p[p.p];
        if (dir < 0) { if (p.i > 0) p.i--; else if (p.p > 0) { p.p--; p.i = b->p[p.p].n; return p; } else return p; }
        else { if (p.i < q->n) p.i++; else if (p.p + 1 < b->np) { p.p++; p.i = 0; return p; } else return p; }
        q = &b->p[p.p];
        if (!word) return p;
        if (dir < 0 && p.i > 0 && is_word(q->t[p.i].c) && !is_word(q->t[p.i - 1].c)) return p;
        if (dir > 0 && p.i < q->n && p.i > 0 && is_word(q->t[p.i].c) && !is_word(q->t[p.i - 1].c)) return p;
        if (p.i == 0 || p.i == q->n) return p;
    } while (1);
}
static void word_at(const body_t *b)
{
    if (!b->np) return;
    const para_t *q = &b->p[g_c.p];
    int x = g_c.i, y = g_c.i;
    while (x > 0 && is_word(q->t[x - 1].c)) x--;
    while (y < q->n && is_word(q->t[y].c)) y++;
    if (x == y && y < q->n) y++;
    g_a = (pos_t){ g_c.p, x }; g_c.i = y;
}
static void key_back(int word, int dir)
{
    const body_t *was = ed_body();
    pos_t x, y;
    sel_get(&x, &y);
    if (same(x, y)) {
        if (dir < 0 && x.i == 0 && was->np && g_ed != E_NOTES) {      /* at the beginning: first the sign goes, then the level */
            tgt_t t; tgt(&t);
            const para_t *q = &was->p[x.p];
            pf_t f = t.k.l[q->pf.lvl].pf; pf_add(&f, &q->pf);
            if (f.bu > 1 && q->n) { body_t *b = change(0); para_t *p = &b->p[x.p]; p->pf.set |= P_BU | P_LEFT | P_IND; p->pf.bu = 1; p->pf.left = f.left; p->pf.ind = 0; changed(); return; }
        }
        g_a = step(was, g_c, dir, word);
        if (same(g_a, g_c)) return;
    }
    body_t *b = change(same(x, y) ? 'd' : 0);
    drop_sel(b);
    changed();
}
/* a format for the selected letters, or for all in the selected shapes */
typedef void (*fmt_t)(cf_t *f, const void *arg);
static void fmt_body(body_t *b, pos_t x, pos_t y, fmt_t fn, const void *arg)
{
    int from = -1, to = 0;
    for (int k = x.p; k <= y.p && k < b->np; k++) {
        para_t *p = &b->p[k];
        int a = k == x.p ? x.i : 0, e = k == y.p ? y.i : p->n;
        for (int i = a; i <= e && i <= p->n; i++) {
            if (i == p->n && k == y.p && p->n && (a || e < p->n)) break;
            uint16_t *f = i == p->n ? &p->endf : &p->t[i].f;
            if (i == e && i < p->n) break;
            if (*f != from) { cf_t c = D->cf[*f]; from = *f; fn(&c, arg); to = dk_cf(D, &c); }
            *f = (uint16_t)to;
        }
    }
}
static void fmt_shape(shape_t *s, fmt_t fn, const void *arg)
{
    pos_t a = { 0, 0 };
    for (int i = 0; i < s->nkid; i++) if (s->kind == S_GROUP) fmt_shape(&s->kid[i], fn, arg);
    if (s->tb) for (int i = 0; i < s->tb->nc * s->tb->nr; i++) { body_t *b = &s->tb->c[i].tx; cell_need(b); if (b->np) fmt_body(b, a, (pos_t){ b->np - 1, b->p[b->np - 1].n }, fn, arg); }
    else if (s->kind == S_SHAPE) { body_need(D, s); if (s->tx.np) fmt_body(&s->tx, a, (pos_t){ s->tx.np - 1, s->tx.p[s->tx.np - 1].n }, fn, arg); }
    else return;
    s->dirty |= D_TEXT;
}
static void set_chars(fmt_t fn, const void *arg)
{
    if (g_ed == E_NOTES) return;
    if (g_ed) {
        pos_t x, y;
        sel_get(&x, &y);
        const body_t *was = ed_body();
        if (same(x, y) && was->np && was->p[x.p].n) {      /* for what is typed next */
            cf_t c = D->cf[g_next >= 0 ? g_next : fmt_at(was, g_c)];
            fn(&c, arg); g_next = dk_cf(D, &c);
            return;
        }
        body_t *b = change(0);
        if (b->np) fmt_body(b, x, y, fn, arg);
        changed();
        return;
    }
    if (!nsel()) return;
    slide_t *s = slide_edit(D, 0);
    for (int i = 0; i < s->n; i++) if (s->s[i].sel) { fmt_shape(&s->s[i], fn, arg); refit(s, &s->s[i]); }
}
typedef void (*pfmt_t)(para_t *p, const look_t *k, int v);
static void par_body(body_t *b, const look_t *k, int from, int to, pfmt_t fn, int v) { for (int i = from; i <= to && i < b->np; i++) fn(&b->p[i], k, v); }
static void par_shape(shape_t *s, pfmt_t fn, int v)
{
    ctx_t c; look_t k;
    ctx(&c);
    if (s->tb) for (int i = 0; i < s->tb->nc * s->tb->nr; i++) { cell_need(&s->tb->c[i].tx); cell_look(&c, s, i / s->tb->nc, i % s->tb->nc, &k); par_body(&s->tb->c[i].tx, &k, 0, 9999, fn, v); }
    else if (s->kind == S_SHAPE) { body_need(D, s); look(&c, s, &k); par_body(&s->tx, &k, 0, 99999, fn, v); }
    else return;
    s->dirty |= D_TEXT;
}
static void set_paras(pfmt_t fn, int v)
{
    if (g_ed == E_NOTES) return;
    if (g_ed) {
        pos_t x, y; tgt_t t;
        sel_get(&x, &y);
        body_t *b = change(0);
        tgt(&t);
        par_body(b, &t.k, x.p, y.p, fn, v);
        changed();
    } else if (nsel()) {
        slide_t *s = slide_edit(D, 0);
        for (int i = 0; i < s->n; i++) if (s->s[i].sel) { par_shape(&s->s[i], fn, v); refit(s, &s->s[i]); }
    }
}
static int now_text(cf_t *cf, pf_t *pf)                   /* the looks at the caret, or of the first selected shape */
{
    tgt_t t;
    int f = 0, p = 0;
    memset(cf, 0, sizeof *cf); memset(pf, 0, sizeof *pf);
    if (g_ed == E_NOTES) return 0;
    if (g_ed) {
        if (!tgt(&t)) return 0;
        pos_t x, y;
        sel_get(&x, &y);
        if (t.v.tx.np) { f = g_next >= 0 ? g_next : same(x, y) || x.i >= t.v.tx.p[x.p].n ? fmt_at(&t.v.tx, x) : t.v.tx.p[x.p].t[x.i].f; p = x.p; }
    } else {
        int i = first_sel();
        if (i < 0) return 0;
        const shape_t *s = &SL->s[i];
        if (s->kind == S_TABLE && s->tb) { ctx(&t.c); cell_look(&t.c, s, 0, 0, &t.k); memset(&t.v, 0, sizeof t.v); t.v.tx = s->tb->c[0].tx; }
        else if (s->kind == S_SHAPE) { ctx(&t.c); look(&t.c, s, &t.k); t.v = *s; }
        else return 0;
        if (t.v.tx.np) f = fmt_at(&t.v.tx, (pos_t){ 0, 0 });
    }
    const para_t *q = t.v.tx.np ? &t.v.tx.p[p] : 0;
    int l = q ? q->pf.lvl : 0;
    *cf = cf_of(&t.c, &t.k, &t.v, l, f);
    if (!q) { *cf = t.k.l[0].cf; }
    *pf = t.k.l[l].pf;
    if (q) pf_add(pf, &q->pf);
    pf->lvl = (uint8_t)l;
    return 1;
}

/* ── what the buttons set ── */
static void f_bold(cf_t *f, const void *a) { f->set |= F_B; f->bold = *(const int *)a != 0; }
static void f_italic(cf_t *f, const void *a) { f->set |= F_I; f->italic = *(const int *)a != 0; }
static void f_under(cf_t *f, const void *a) { f->set |= F_U; f->under = *(const int *)a != 0; }
static void f_strike(cf_t *f, const void *a) { f->set |= F_S; f->strike = *(const int *)a != 0; }
static void f_vert(cf_t *f, const void *a) { f->set |= F_VERT; f->vert = *(const int *)a; }
static void f_size(cf_t *f, const void *a) { f->set |= F_SIZE; f->size = *(const int *)a; }
static void f_color(cf_t *f, const void *a) { f->col = *(const col_t *)a; if (f->col.kind) f->set |= F_COL; else f->set &= (uint16_t)~F_COL; }
static void f_font(cf_t *f, const void *a) { f->font = a; if (a) f->set |= F_FONT; else f->set &= (uint16_t)~F_FONT; }
static void f_plain(cf_t *f, const void *a) { (void)a; raw_t p = f->post; int l = f->link; memset(f, 0, sizeof *f); if (l) { f->post = p; f->link = 1; } }
static const int SIZES[] = { 10, 12, 14, 16, 18, 20, 24, 28, 32, 36, 40, 44, 48, 54, 60, 72, 96 };
#define NSIZES 17
static void size_step(int dir)
{
    cf_t c; pf_t p;
    if (!now_text(&c, &p)) return;
    int s = c.size / 100, i;
    if (dir > 0) { for (i = 0; i < NSIZES && SIZES[i] <= s; i++) {} s = i < NSIZES ? SIZES[i] : s + 12; }
    else { for (i = NSIZES - 1; i >= 0 && SIZES[i] >= s; i--) {} s = i >= 0 ? SIZES[i] : s > 4 ? s - 2 : s; }
    s *= 100;
    set_chars(f_size, &s);
}
static void p_align(para_t *p, const look_t *k, int v) { (void)k; p->pf.set |= P_ALIGN; p->pf.align = (uint8_t)v; }
static void p_line(para_t *p, const look_t *k, int v) { (void)k; p->pf.set |= P_LINE; p->pf.line = v; }
static void p_level(para_t *p, const look_t *k, int v)
{
    int l = p->pf.lvl + v;
    if (l < 0 || l > 8) return;
    if (p->pf.set & P_LEFT) { int d = k->l[l].pf.left - k->l[p->pf.lvl].pf.left; p->pf.left += d ? d : v * 457200; if (p->pf.left < 0) p->pf.left = 0; }
    p->pf.lvl = (uint8_t)l;
}
static void p_list(para_t *p, const look_t *k, int v)     /* 1 none, 2 dots, 3 numbers */
{
    const pf_t *own = &k->l[p->pf.lvl].pf;
    p->pf.set &= (uint16_t)~(P_BU | P_BUFONT | P_LEFT | P_IND);
    if (own->bu == v || (v == 1 && own->bu < 2)) return;
    p->pf.set |= P_BU; p->pf.bu = (uint8_t)v;
    if (v == 1) { p->pf.set |= P_LEFT | P_IND; p->pf.left = own->ind < 0 ? own->left + own->ind : own->left; p->pf.ind = 0; return; }
    if (v == 2) { p->pf.buch = 0x2022; p->pf.set |= P_BUFONT; p->pf.bufont = "Arial"; } else { p->pf.num = 0; p->pf.start = 1; }
    if (own->ind >= 0 || v == 3) { int in = v == 3 ? 400050 : 285750; p->pf.set |= P_LEFT | P_IND; p->pf.left = (own->ind < 0 ? own->left + own->ind : own->left) + in; p->pf.ind = -in; }
}
static void do_list(int kind) { cf_t c; pf_t p; if (now_text(&c, &p)) set_paras(p_list, p.bu == kind ? 1 : kind); }

/* ── colours ── */
static const uint8_t THEME[10] = { C_BG1, C_TX1, C_BG2, C_TX2, C_AC1, C_AC2, C_AC3, C_AC4, C_AC5, C_AC6 };
static int pick_color(int x, int y, const char *none, col_t *out)       /* 0: no answer, 1 a colour, 2 none */
{
    uint32_t t[10], c;
    ctx_t q; ctx(&q);
    for (int i = 0; i < 10; i++) { col_t k = c_theme(THEME[i]); t[i] = col_rgb(&q, &k, 0) & 0xFFFFFF; }
    ui_theme = t;
    int r = ui_colors(x, y, none, &c);
    ui_theme = 0;
    if (r == 1) *out = c_rgb(c);
    if (r == 3) { *out = c_theme(THEME[c]); r = 1; }
    return r;
}
static uint32_t see(const col_t *c) { ctx_t q; ctx(&q); return col_rgb(&q, c, 0) & 0xFFFFFF; }
typedef void (*sh_t)(shape_t *s, const void *a);
static void each(shape_t *s, sh_t fn, const void *a) { if (s->kind == S_GROUP) for (int i = 0; i < s->nkid; i++) each(&s->kid[i], fn, a); else fn(s, a); s->dirty |= D_LOOK; }
static void set_shapes(sh_t fn, const void *a)
{
    if (!nsel()) return;
    slide_t *s = slide_edit(D, 0);
    for (int i = 0; i < s->n; i++) if (s->s[i].sel) each(&s->s[i], fn, a);
}
static void s_fill(shape_t *s, const void *a)
{
    const fill_t *f = a;
    if (s->tb) { for (int i = 0; i < s->tb->nc * s->tb->nr; i++) if (g_ed != E_CELL || i == g_cell) s->tb->c[i].fill = *f; s->tb->changed = 1; }
    else if (s->kind != S_LINE && s->kind != S_OTHER) s->fill = *f;
}
typedef struct { int what, v; col_t c; } penset_t;
static void pen_set(pen_t *p, const penset_t *q)
{
    if (q->what == 0) { memset(&p->f, 0, sizeof p->f); p->f.kind = 2; p->f.c[0] = q->c; if (!(p->set & 1)) { p->set |= 1; p->w = 19050; } }
    if (q->what == 1) { memset(&p->f, 0, sizeof p->f); p->f.kind = 1; }
    if (q->what == 2) { p->set |= 1; p->w = q->v; }
    if (q->what == 3) { p->set |= 2; p->dash = (uint8_t)q->v; }
    if (q->what == 4) { p->set |= 12; p->head = q->v > 1; p->tail = q->v > 0; }
}
static void s_pen(shape_t *s, const void *a)
{
    const penset_t *q = a;
    if (s->tb) { if (q->what < 4) for (int i = 0; i < s->tb->nc * s->tb->nr; i++) if (g_ed != E_CELL || i == g_cell) for (int k = 0; k < 4; k++) { pen_t *p = &s->tb->c[i].b[k]; if (q->what > 1 && !p->f.kind) { p->f.kind = 2; p->f.c[0] = c_theme(C_TX1); } pen_set(p, q); } s->tb->changed = 1; return; }
    if (s->kind == S_OTHER) return;
    if (q->what > 1 && q->what < 4 && s->kind != S_LINE) { ctx_t c; look_t k; ctx(&c); look(&c, s, &k); if (k.pen.f.kind < 2) { s->pen.f.kind = 2; s->pen.f.c[0] = c_theme(C_TX1); if (q->what == 3) { s->pen.set |= 1; s->pen.w = 19050; } } }
    pen_set(&s->pen, q);
}
static void s_clear(shape_t *s, const void *a)            /* how strong the colour is */
{
    int v = *(const int *)a;
    if (s->kind == S_PIC) { s->alpha = v * 1000; return; }
    if (s->tb || s->kind != S_SHAPE) return;
    ctx_t c; look_t k; ctx(&c); look(&c, s, &k);
    if (k.fill.kind < 2 || k.fill.kind == 4) return;
    s->fill = k.fill;
    for (int i = 0; i < 6; i++) {
        col_t *q = &s->fill.c[i]; int n = 0;
        if (!q->kind) continue;
        for (int j = 0; j < q->nmod; j++) if (q->op[j] != M_ALPHA) { q->op[n] = q->op[j]; q->v[n++] = q->v[j]; }
        q->nmod = (uint8_t)n;
        if (v < 100 && n < 5) { q->op[n] = M_ALPHA; q->v[n] = v * 1000; q->nmod++; }
    }
}

/* ── shapes: new ones, copies, order ── */
static shape_t blank(int kind)
{
    static const char *const nm[] = { "Shape", "Line", "Picture", "Group", "Table", "" };
    shape_t s;
    memset(&s, 0, sizeof s);
    s.kind = (uint8_t)kind; s.idx = -1; s.home = -1; s.img = -1; s.alpha = 100000; s.dirty = D_NEW; s.hasxf = 1;
    snprintf(s.name, sizeof s.name, "%s %d", nm[kind], fresh_id(SL));
    return s;
}
static int add(shape_t *q)                                /* on top, and selected; its place */
{
    slide_t *s = slide_edit(D, 0);
    ed_end();
    sel_none();
    shape_t *n = shape_add(s, q);
    if (!n) return -1;
    n->sel = 1; g_slides = 0;
    return s->n - 1;
}
static void add_drawn(int what, int x, int y, int w, int h, int fh, int fv)
{
    shape_t s = blank(what == DR_LINE || what == DR_ARROW ? S_LINE : S_SHAPE);
    s.x = x; s.y = y; s.w = w; s.h = h;
    if (what == DR_TEXT) {
        snprintf(s.name, sizeof s.name, "Text Box %d", fresh_id(SL));
        s.hastx = 1; s.tx.set = B_WRAP | B_FIT; s.tx.wrap = 1; s.tx.fit = 2;
        if (s.w < 500000) s.w = 500000;
        s.h = 400050;
    } else if (s.kind == S_LINE) {
        s.geom = geo_find("line"); s.fliph = (uint8_t)fh; s.flipv = (uint8_t)fv;
        s.pen.f.kind = 2; s.pen.f.c[0] = c_theme(C_TX1); s.pen.set = 1; s.pen.w = 28575;
        if (what == DR_ARROW) { s.pen.set |= 8; s.pen.tail = 1; }
    } else {
        s.geom = what - DR_GEO; s.hastx = 1;
        s.tx.set = B_ANCHOR; s.tx.anchor = 1;
        const char *g = GEO[s.geom];
        if (strstr(g, "race") || strstr(g, "racket") || !strcmp(g, "arc") || strstr(g, "onnector")) { s.pen.f.kind = 2; s.pen.f.c[0] = c_theme(C_TX1); s.pen.set = 1; s.pen.w = 28575; s.fill.kind = 1; }
        else { s.fill.kind = 2; s.fill.c[0] = c_theme(C_AC1); }
    }
    int i = add(&s);
    if (i < 0 || s.kind == S_LINE) return;
    shape_t *q = &SL->s[i];
    body_need(D, q);
    if (q->tx.np && what != DR_TEXT) {
        cf_t f; memset(&f, 0, sizeof f);
        f.set = F_COL; f.col = c_theme(s.fill.kind == 1 ? C_TX1 : C_LT1);
        q->tx.p[0].endf = (uint16_t)dk_cf(D, &f); q->tx.p[0].pf.set = P_ALIGN; q->tx.p[0].pf.align = 1;
    }
    refit(SL, q);
    if (what == DR_TEXT) ed_shape(i, 0, 0);
}
static int is_free(const shape_t *s) { return s->kind == S_SHAPE && s->ph && (s->ph == PH_PIC || s->ph == PH_OBJ) && body_empty(&s->tx); }
static void insert_picture(void)
{
    char p[HV_PATH_MAX] = "";
    if (!hv_pick_open("Insert a picture", "png jpg jpeg gif bmp", p, sizeof p)) return;
    int n = hv_path_size(p), w, h;
    uint8_t *b = n > 0 && n < 60 << 20 ? malloc((size_t)n) : 0;
    if (!b || hv_path_read(p, b, (uint32_t)n) != n) { free(b); hv_message("Picture", "The picture can't be read."); return; }
    int k = add_image(D, b, (size_t)n);
    if (k < 0 || !img_size(D, k, &w, &h) || w < 1 || h < 1) { hv_message("Picture", "Slides doesn't know this kind of picture. Use PNG or JPEG."); return; }
    int at = -1;                                          /* an empty place takes it */
    for (int i = SL->n - 1; i >= 0; i--) if (is_free(&SL->s[i]) && (at < 0 || SL->s[i].sel || SL->s[i].ph == PH_PIC)) at = i;
    shape_t s = blank(S_PIC);
    s.img = k;
    if (at >= 0) {
        ctx_t c; look_t l; ctx(&c); look(&c, &SL->s[at], &l);
        int pic = SL->s[at].ph == PH_PIC;
        double z = pic ? fmax((double)l.w / w, (double)l.h / h) : fmin((double)l.w / w, (double)l.h / h);
        s.ph = SL->s[at].ph; s.idx = SL->s[at].idx;
        if (pic) { s.x = l.x; s.y = l.y; s.w = l.w; s.h = l.h; s.crop[0] = s.crop[2] = (int)((1 - l.w / (w * z)) * 50000); s.crop[1] = s.crop[3] = (int)((1 - l.h / (h * z)) * 50000); }
        else { s.w = (int)(w * z); s.h = (int)(h * z); s.x = l.x + (l.w - s.w) / 2; s.y = l.y + (l.h - s.h) / 2; }
    } else {
        double z = fmin(fmin(D->w * .6 / w, D->h * .7 / h), 9525);
        s.w = (int)(w * z); s.h = (int)(h * z); s.x = (D->w - s.w) / 2; s.y = (D->h - s.h) / 2;
    }
    int i = add(&s);
    if (at >= 0 && i >= 0) { uint8_t keep = SL->dirty; shape_remove(SL, at); SL->dirty = keep; }
}
static void insert_table(int x, int y)
{
    int nc, nr;
    if (!ui_grid(x, y, &nc, &nr)) return;
    int at = -1;
    for (int i = SL->n - 1; i >= 0; i--) if (is_free(&SL->s[i]) && SL->s[i].ph == PH_OBJ) at = i;
    shape_t s = blank(S_TABLE);
    table_t *t = calloc(1, sizeof *t);
    if (!t) return;
    s.tb = t;
    s.x = D->w / 10; s.w = D->w * 8 / 10; s.y = D->h * 3 / 10;
    if (at >= 0) { ctx_t c; look_t l; ctx(&c); look(&c, &SL->s[at], &l); s.x = l.x; s.y = l.y; s.w = l.w; }
    t->nc = nc; t->nr = nr; t->first = t->band = 1; t->style = c_theme(C_AC1);
    strcpy(t->id, "{5C22544A-7EE6-4342-B048-85BDC9FD1C3A}");
    t->cw = calloc((size_t)nc, sizeof(int)); t->rh = calloc((size_t)nr, sizeof(int)); t->c = calloc((size_t)(nc * nr), sizeof(tcell_t));
    if (t->cw && t->rh && t->c) {
        for (int i = 0; i < nc; i++) t->cw[i] = s.w / nc;
        for (int i = 0; i < nr; i++) { t->rh[i] = 370840; s.h += 370840; }
        for (int i = 0; i < nc * nr; i++) { t->c[i].span = t->c[i].rows = 1; cell_need(&t->c[i].tx); }
        int i = add(&s);
        if (at >= 0 && i >= 0) { uint8_t keep = SL->dirty; shape_remove(SL, at); SL->dirty = keep; i--; }
        if (i >= 0) { refit(SL, &SL->s[i]); ed_shape(i, 0, 0); }
    }
    shape_clear(&s);
}
static void delete_sel(void)
{
    if (!nsel()) return;
    slide_t *s = slide_edit(D, 0);
    ed_end();
    for (int i = s->n - 1; i >= 0; i--) if (s->s[i].sel) shape_remove(s, i);
}
static void clip_clear(void)
{
    for (int i = 0; i < g_nclip; i++) shape_clear(&g_clip[i]);
    free(g_clip); g_clip = 0; g_nclip = 0;
    slide_drop(g_clips); g_clips = 0;
    body_clear(&g_clipb);
    free(g_cliptext); g_cliptext = 0;
}
static void clip_text(sb_t *o) { hv_copy(o->p ? o->p : "", (int)o->n); g_cliptext = o->p ? o->p : strdup(""); }
static void shape_words(const shape_t *s, sb_t *o)
{
    if (o->n && o->p[o->n - 1] != '\n') sb_putc(o, '\n');
    for (int i = 0; i < s->nkid; i++) shape_words(&s->kid[i], o);
    if (s->tb) for (int i = 0; i < s->tb->nc * s->tb->nr; i++) { body_utf8(&s->tb->c[i].tx, o); sb_putc(o, i % s->tb->nc == s->tb->nc - 1 ? '\n' : '\t'); }
    else body_utf8(&s->tx, o);
}
static int copy(void)
{
    sb_t o = { 0 };
    if (g_ed) {
        pos_t x, y;
        sel_get(&x, &y);
        if (same(x, y)) return 0;
        clip_clear();
        body_copy(&g_clipb, ed_body());
        para_del(&g_clipb.p[y.p], y.i, g_clipb.p[y.p].n - y.i);
        while (g_clipb.np - 1 > y.p) free(g_clipb.p[--g_clipb.np].t);
        para_del(&g_clipb.p[x.p], 0, x.i);
        if (x.p) { for (int i = 0; i < x.p; i++) free(g_clipb.p[i].t); memmove(g_clipb.p, g_clipb.p + x.p, sizeof(para_t) * (size_t)(g_clipb.np - x.p)); g_clipb.np -= x.p; }
        g_cliph = g_ed == E_NOTES ? -2 : SL->s[g_sh].home;
        body_utf8(&g_clipb, &o);
    } else if (g_slides || !nsel()) {
        clip_clear();
        g_clips = slide_copy(SL);
        for (int i = 0; i < SL->n; i++) shape_words(&SL->s[i], &o);
    } else {
        clip_clear();
        if (!(g_clip = calloc((size_t)nsel(), sizeof(shape_t)))) return 0;
        for (int i = 0; i < SL->n; i++) if (SL->s[i].sel) { shape_copy(&g_clip[g_nclip++], &SL->s[i]); shape_words(&SL->s[i], &o); }
    }
    clip_text(&o);
    return 1;
}
static void slide_dup(const slide_t *from, int at)
{
    slide_t *n = slide_copy(from);
    if (!n) return;
    n->part[0] = 0; n->sid = 0;
    deck_mark(D, 0);
    ed_end();
    slide_put(D, at, n);
    D->cur = at; g_tshow = 1; g_slides = 1;
    sel_none();
}
static void paste_shapes(shape_t *q, int n, int shift)
{
    slide_t *s = slide_edit(D, 0);
    ed_end();
    sel_none();
    for (int i = 0; i < n; i++) {
        shape_t *t = shape_add(s, &q[i]);
        if (!t) return;
        t->sel = 1;
        if (t->ph) {                                       /* a place of the layout: one of each */
            int used = 0;
            ctx_t c; look_t k; ctx(&c); look(&c, t, &k);
            for (int j = 0; j < s->n - 1; j++) used |= s->s[j].ph && s->s[j].idx == t->idx && s->s[j].ph == t->ph;
            if (used || !ph_find(D->l[s->layout].s, D->l[s->layout].n, t)) {      /* becomes a shape of its own, looking the same */
                body_t *b = &t->tx;
                if (!t->hasxf) { t->x = k.x; t->y = k.y; t->w = k.w; t->h = k.h; t->rot = k.rot; t->hasxf = 1; }
                for (int p = 0; p < b->np; p++) {
                    para_t *u = &b->p[p];
                    lvl_t *l = &k.l[u->pf.lvl];
                    pf_t pf = l->pf; pf.set = P_ALIGN | P_LEFT | P_IND | P_LINE | P_BEF | P_AFT | P_BU; if (pf.bucol.kind) pf.set |= P_BUCOL;
                    pf.lvl = u->pf.lvl; pf_add(&pf, &u->pf); u->pf = pf;
                    for (int c2 = 0; c2 <= u->n; c2++) { uint16_t *f = c2 < u->n ? &u->t[c2].f : &u->endf; cf_t a = l->cf, own = D->cf[*f]; a.pre = own.pre; a.mid = own.mid; a.post = own.post; a.set |= F_B | F_I; cf_add(&a, &own); *f = (uint16_t)dk_cf(D, &a); }
                }
                b->set |= B_ANCHOR | B_FIT | B_WRAP; b->anchor = (uint8_t)k.anchor; b->fit = 0; b->wrap = 1; b->scale = b->reduce = 0;
                if (t->kind == S_SHAPE) { if (!t->fill.kind) t->fill = k.fill; t->raw.n = 0; t->dirty = D_NEW; b->body.n = b->lstx.n = 0; b->lst = 0; }
                t->ph = 0; t->idx = -1; t->dirty |= D_GEOM;
            }
        }
        if (shift && t->hasxf) { t->x += 180000; t->y += 180000; t->dirty |= D_GEOM; }
    }
}
static void paste(void)
{
    enum { CAP = 65536 };
    char *b = malloc(CAP);
    if (!b) return;
    int n = hv_paste(b, CAP);
    if (n < 0) n = 0;
    int mine = g_cliptext && (int)strlen(g_cliptext) >= n && !strncmp(g_cliptext, b, (size_t)n) && (n > 0 || !g_cliptext[0]);
    if (mine && g_nclip && g_ed != E_NOTES) paste_shapes(g_clip, g_nclip, 1);
    else if (mine && g_clips && !g_ed) slide_dup(g_clips, D->cur + 1);
    else if (mine && g_clipb.np && g_ed && g_ed != E_NOTES && g_cliph != -2) {
        body_t *t = change(0);
        int home = SL->s[g_sh].home;
        if (t->np) {
            drop_sel(t);
            for (int k = 0; k < g_clipb.np; k++) {
                const para_t *q = &g_clipb.p[k];
                if (k) { para_split(t, g_c.p, g_c.i); g_c.p++; g_c.i = 0; }
                if (k || (!t->p[g_c.p].n && g_clipb.np > 1)) { raw_t none = { 0, 0 }; t->p[g_c.p].pf = q->pf; if (home != g_cliph) t->p[g_c.p].pf.post = none; }
                for (int i = 0; i < q->n; i++) {
                    ch_t c = q->t[i];
                    if (home != g_cliph) { cf_t f = D->cf[c.f]; f.pre.n = f.mid.n = f.post.n = 0; f.pre.s = f.mid.s = f.post.s = 0; f.link = 0; c.f = (uint16_t)dk_cf(D, &f); }
                    if (para_ins(&t->p[g_c.p], g_c.i, &c, 1)) g_c.i++;
                }
            }
            g_a = g_c;
        }
        changed();
    } else if (n > 0) {
        if (!g_ed) add_drawn(DR_TEXT, D->w / 4, D->h / 3, D->w / 2, 400000, 0, 0);
        type_utf8(b, (size_t)n);
    }
    free(b);
}
static void slide_del(void)
{
    if (D->n < 2) { deck_mark(D, 0); leave(); slide_t *n = slide_new(D, SL->layout); if (n) { slide_put(D, 1, n); slide_take(D, 0); } return; }
    deck_mark(D, 0);
    ed_end();
    slide_take(D, D->cur);
    g_slides = 1; g_tshow = 1;
}
static void slide_add(int layout)
{
    slide_t *n = slide_new(D, layout);
    if (!n) return;
    n->trans = SL->trans < TR_OTHER ? SL->trans : TR_NONE;
    if (n->trans) n->dirty |= 8;
    for (int i = 0; i < SL->n; i++) if (SL->s[i].ph == PH_NUM || SL->s[i].ph == PH_FOOT || SL->s[i].ph == PH_DATE) if (ph_find(D->l[layout].s, D->l[layout].n, &SL->s[i])) { shape_t *q = shape_add(n, &SL->s[i]); if (q) q->sel = 0; }
    deck_mark(D, 0);
    leave();
    slide_put(D, D->cur + 1, n);
    D->cur++; g_tshow = 1; g_slides = 1;
}
static int next_layout(void)                              /* what a new slide looks like: after a title slide one with text */
{
    int l = SL->layout;
    if (strcmp(D->l[l].type, "title") && strcmp(D->l[l].type, "secHead")) return l;
    for (int i = 0; i < D->nl; i++) if (!strcmp(D->l[i].type, "obj") && D->l[i].master == D->l[l].master) return i;
    return l + 1 < D->nl ? l + 1 : l;
}
static void order(int how)                                /* 0 to the front, 1 forward, 2 backward, 3 to the back */
{
    if (!nsel()) return;
    slide_t *s = slide_edit(D, 0);
    ed_end();
    shape_t *t = malloc(sizeof *t * (size_t)s->n);
    if (!t) return;
    int n = 0;
    if (how == 0 || how == 3) { for (int pass = 0; pass < 2; pass++) for (int i = 0; i < s->n; i++) if (s->s[i].sel == (how == 3 ? !pass : pass)) t[n++] = s->s[i]; memcpy(s->s, t, sizeof *t * (size_t)n); }
    else if (how == 1) { for (int i = s->n - 2; i >= 0; i--) if (s->s[i].sel && !s->s[i + 1].sel) { shape_t q = s->s[i]; s->s[i] = s->s[i + 1]; s->s[i + 1] = q; } }
    else for (int i = 1; i < s->n; i++) if (s->s[i].sel && !s->s[i - 1].sel) { shape_t q = s->s[i]; s->s[i] = s->s[i - 1]; s->s[i - 1] = q; }
    free(t);
}
static void bounds(const shape_t *s, const look_t *k, double *b)       /* left top right bottom, turned */
{
    mat_t m = shape_mat(k, 1, 0, 0);
    (void)s;
    b[0] = b[1] = 1e18; b[2] = b[3] = -1e18;
    for (int i = 0; i < 4; i++) { double x, y; mat_pt(&m, i & 1 ? k->w : 0, i & 2 ? k->h : 0, &x, &y); b[0] = fmin(b[0], x); b[1] = fmin(b[1], y); b[2] = fmax(b[2], x); b[3] = fmax(b[3], y); }
}
static void sel_bounds(double *b)
{
    ctx_t c; ctx(&c);
    b[0] = b[1] = 1e18; b[2] = b[3] = -1e18;
    for (int i = 0; i < SL->n; i++) if (SL->s[i].sel) { look_t k; double q[4]; look(&c, &SL->s[i], &k); bounds(&SL->s[i], &k, q); b[0] = fmin(b[0], q[0]); b[1] = fmin(b[1], q[1]); b[2] = fmax(b[2], q[2]); b[3] = fmax(b[3], q[3]); }
}
static void own_place(shape_t *s) { ctx_t c; look_t k; if (s->hasxf) return; ctx(&c); look(&c, s, &k); s->x = k.x; s->y = k.y; s->w = k.w; s->h = k.h; s->rot = k.rot; s->hasxf = 1; }
static void align(int how)                                /* left centre right top middle bottom, spread across, spread down */
{
    int n = nsel();
    double b[4] = { 0, 0, D->w, D->h };
    if (!n || (how > 5 && n < 3)) { if (n) hv_message("Spread evenly", "Select three things or more."); return; }
    if (n > 1) sel_bounds(b);
    slide_t *s = slide_edit(D, 0);
    ctx_t c; ctx(&c);
    if (how > 5) {
        int *at = malloc(sizeof(int) * (size_t)n), m = 0, a = how - 6;
        double *q = malloc(sizeof(double) * 4 * (size_t)s->n), sum = 0;
        if (at && q) {
            for (int i = 0; i < s->n; i++) if (s->s[i].sel) { look_t k; look(&c, &s->s[i], &k); bounds(&s->s[i], &k, q + 4 * i); sum += q[4 * i + 2 + a] - q[4 * i + a]; at[m++] = i; }
            for (int i = 1; i < m; i++) for (int j = i; j && q[4 * at[j] + a] < q[4 * at[j - 1] + a]; j--) { int t = at[j]; at[j] = at[j - 1]; at[j - 1] = t; }
            double gap = (b[2 + a] - b[a] - sum) / (m - 1), p = b[a];
            for (int i = 0; i < m; i++) { shape_t *t = &s->s[at[i]]; own_place(t); int d = (int)(p - q[4 * at[i] + a]); if (a) t->y += d; else t->x += d; t->dirty |= D_GEOM; p += q[4 * at[i] + 2 + a] - q[4 * at[i] + a] + gap; }
        }
        free(at); free(q);
        return;
    }
    for (int i = 0; i < s->n; i++) if (s->s[i].sel) {
        look_t k; double q[4]; shape_t *t = &s->s[i];
        look(&c, t, &k); bounds(t, &k, q); own_place(t);
        if (how < 3) t->x += (int)(how == 0 ? b[0] - q[0] : how == 1 ? (b[0] + b[2] - q[0] - q[2]) / 2 : b[2] - q[2]);
        else t->y += (int)(how == 3 ? b[1] - q[1] : how == 4 ? (b[1] + b[3] - q[1] - q[3]) / 2 : b[3] - q[3]);
        t->dirty |= D_GEOM;
    }
}
static void group(void)
{
    int n = 0;
    double b[4];
    for (int i = 0; i < SL->n; i++) if (SL->s[i].ph) SL->s[i].sel = 0;       /* the layout's places stay on their own */
    if ((n = nsel()) < 2) { hv_message("Group", "Select two shapes or more: hold Shift and click them. Titles and text places of the layout can't be in a group."); return; }
    sel_bounds(b);
    slide_t *s = slide_edit(D, 0);
    ed_end();
    shape_t g = blank(S_GROUP);
    if (!(g.kid = calloc((size_t)n, sizeof(shape_t)))) return;
    int top = 0;
    for (int i = 0; i < s->n; i++) if (s->s[i].sel) { g.kid[g.nkid] = s->s[i]; g.kid[g.nkid++].sel = 0; top = i; }
    g.x = g.cx = (int)b[0]; g.y = g.cy = (int)b[1]; g.w = g.cw = (int)(b[2] - b[0]); g.h = g.ch = (int)(b[3] - b[1]);
    g.sel = 1; g.id = fresh_id(s);
    int m = 0;
    for (int i = 0; i < s->n; i++) { if (!s->s[i].sel) s->s[m++] = s->s[i]; if (i == top) { shape_t q = g; s->s[m++] = q; } }
    s->n = m;
}
static void ungroup(void)
{
    int any = 0;
    for (int i = 0; i < SL->n; i++) any |= SL->s[i].sel && SL->s[i].kind == S_GROUP;
    if (!any) return;
    slide_t *s = slide_edit(D, 0);
    ed_end();
    for (int i = s->n - 1; i >= 0; i--) {
        shape_t g = s->s[i];
        if (!g.sel || g.kind != S_GROUP || !g.nkid) continue;
        shape_t *q = realloc(s->s, sizeof *q * (size_t)(s->n + g.nkid));
        if (!q) return;
        s->s = q;
        memmove(q + i + g.nkid, q + i + 1, sizeof *q * (size_t)(s->n - i - 1));
        s->n += g.nkid - 1;
        double sx = g.cw > 0 ? (double)g.w / g.cw : 1, sy = g.ch > 0 ? (double)g.h / g.ch : 1, a = g.rot / 60000.0 * M_PI / 180, cx = g.x + g.w / 2.0, cy = g.y + g.h / 2.0;
        for (int k = 0; k < g.nkid; k++) {
            shape_t t = g.kid[k];
            double w = t.w * sx, h = t.h * sy, mx = g.x + (t.x - g.cx) * sx + w / 2 - cx, my = g.y + (t.y - g.cy) * sy + h / 2 - cy;
            if (g.fliph) { mx = -mx; t.fliph ^= 1; t.rot = (21600000 - t.rot) % 21600000; }
            if (g.flipv) { my = -my; t.flipv ^= 1; t.rot = (21600000 - t.rot) % 21600000; }
            t.x = (int)(cx + mx * cos(a) - my * sin(a) - w / 2); t.y = (int)(cy + mx * sin(a) + my * cos(a) - h / 2);
            t.w = (int)w; t.h = (int)h; t.rot = (t.rot + g.rot) % 21600000;
            if (!t.fill.kind && g.fill.kind) { t.fill = g.fill; t.dirty |= D_LOOK; }
            t.dirty |= D_GEOM; t.sel = 1;
            q[i + k] = t;
        }
        free(g.kid);
        s->dirty |= 2;
    }
}
static void turn(int what)                                /* 0: a quarter to the right; 1, 2: mirrored */
{
    if (!nsel()) return;
    slide_t *s = slide_edit(D, 0);
    for (int i = 0; i < s->n; i++) if (s->s[i].sel && s->s[i].kind != S_TABLE && (s->s[i].kind != S_OTHER || !what)) {
        shape_t *t = &s->s[i];
        own_place(t);
        if (what == 0) t->rot = (t->rot + 5400000) % 21600000; else if (what == 1) t->fliph ^= 1; else t->flipv ^= 1;
        t->dirty |= D_GEOM;
    }
}
static void size_form(void)
{
    char b[5][16];
    int i = first_sel();
    if (i < 0) { hv_message("Size and position", "Click something on the slide first."); return; }
    ctx_t c; look_t k; ctx(&c); look(&c, &SL->s[i], &k);
    const int v[5] = { k.w, k.h, k.x, k.y, k.rot };
    for (int j = 0; j < 5; j++) snprintf(b[j], sizeof b[j], "%.2f", j < 4 ? v[j] / 360000.0 : v[j] / 60000.0);
    ui_field_t f[5] = { { "Width (cm)", b[0], 12, 0, 0, 0, 0 }, { "Height (cm)", b[1], 12, 0, 0, 0, 0 }, { "From the left (cm)", b[2], 12, 0, 0, 0, 0 }, { "From the top (cm)", b[3], 12, 0, 0, 0, 0 }, { "Turned (degrees)", b[4], 12, 0, 0, 0, 0 } };
    if (!ui_form("Size and position", 0, f, 5, "OK")) return;
    for (int j = 0; j < 5; j++) for (char *p = b[j]; *p; p++) if (*p == ',') *p = '.';
    slide_t *s = slide_edit(D, 0);
    shape_t *t = &s->s[i];
    double w = atof(b[0]), h = atof(b[1]), r = fmod(atof(b[4]), 360);
    own_place(t);
    if (w < 0 || w > 500 || h < 0 || h > 500) return;
    if (t->tb) { for (int j = 0; j < t->tb->nc; j++) t->tb->cw[j] = (int)(t->tb->cw[j] * (w * 360000 / (t->w ? t->w : 1))); t->tb->changed = 1; t->dirty |= D_LOOK; }
    t->w = (int)(w * 360000); t->h = (int)(h * 360000); t->x = (int)(atof(b[2]) * 360000); t->y = (int)(atof(b[3]) * 360000);
    if (!t->tb) t->rot = (int)((r < 0 ? r + 360 : r) * 60000);
    t->dirty |= D_GEOM;
    refit(s, t);
}
static void table_op(int op)                              /* row above, below, column left, right, delete row, column, table; heading, stripes */
{
    int i = g_ed == E_CELL ? g_sh : first_sel();
    if (i < 0 || !SL->s[i].tb) { hv_message("Table", "Click in a table first."); return; }
    if (op == 6) { sel_one(i); delete_sel(); return; }
    int cell = g_ed == E_CELL ? g_cell : 0;
    slide_t *s = slide_edit(D, 0);
    shape_t *q = &s->s[i];
    table_t *t = q->tb;
    int r = cell / t->nc, c = cell % t->nc, nr = t->nr + (op < 2) - (op == 4), nc = t->nc + (op == 2 || op == 3) - (op == 5);
    t->changed = 1; q->dirty |= D_TEXT | D_LOOK;
    if (op == 7) { t->first = !t->first; return; }
    if (op == 8) { t->band = !t->band; return; }
    if (nr < 1 || nc < 1) { sel_one(i); delete_sel(); return; }
    if (nc > 50 || nr > 200) return;
    for (int k = 0; k < t->nc * t->nr; k++) if (t->c[k].span > 1 || t->c[k].rows > 1 || t->c[k].skip) { t->c[k].span = t->c[k].rows = 1; t->c[k].skip = 0; }       /* joined cells come apart */
    tcell_t *n = calloc((size_t)(nr * nc), sizeof *n);
    int *cw = calloc((size_t)nc, sizeof(int)), *rh = calloc((size_t)nr, sizeof(int));
    if (!n || !cw || !rh) { free(n); free(cw); free(rh); return; }
    int R = op == 0 ? r : op == 1 ? r + 1 : op == 4 ? r : -1, C = op == 2 ? c : op == 3 ? c + 1 : op == 5 ? c : -1;      /* the row or column that comes or goes */
    for (int y = 0; y < nr; y++) for (int x = 0; x < nc; x++) {
        int oy = R < 0 ? y : op < 2 ? y - (y > R) : y + (y >= R), ox = C < 0 ? x : op == 2 || op == 3 ? x - (x > C) : x + (x >= C);
        int fresh_ = (op < 2 && y == R) || ((op == 2 || op == 3) && x == C);
        if (oy >= t->nr) oy = t->nr - 1;
        if (ox >= t->nc) ox = t->nc - 1;
        if (op == 1 && y == R) oy = r;
        if (op == 3 && x == C) ox = c;
        const tcell_t *f = &t->c[oy * t->nc + ox];
        tcell_t *g = &n[y * nc + x];
        *g = *f;
        if (fresh_) { memset(&g->tx.p, 0, sizeof g->tx.p); int e = f->tx.np ? fmt_at(&f->tx, (pos_t){ 0, 0 }) : 0; pf_t pf; memset(&pf, 0, sizeof pf); if (f->tx.np) pf = f->tx.p[0].pf; g->tx.np = 0; cell_need(&g->tx); if (g->tx.np) { g->tx.p[0].endf = (uint16_t)e; g->tx.p[0].pf = pf; } }
        else body_copy(&g->tx, &f->tx);
        cw[x] = t->cw[ox]; rh[y] = t->rh[oy];
    }
    for (int k = 0; k < t->nc * t->nr; k++) body_clear(&t->c[k].tx);
    free(t->c); free(t->cw); free(t->rh);
    t->c = n; t->cw = cw; t->rh = rh; t->nc = nc; t->nr = nr;
    int w = 0;
    for (int x = 0; x < nc; x++) w += cw[x];
    if (op == 2 || op == 3) { for (int x = 0; x < nc; x++) cw[x] = (int)((long long)cw[x] * q->w / w); } else q->w = w;
    if (op == 4 && r >= nr) r = nr - 1;
    if (op == 5 && c >= nc) c = nc - 1;
    if (op == 1) r++;
    if (op == 3) c++;
    q->dirty |= D_GEOM;
    if (g_ed == E_CELL) { g_cell = r * nc + c; g_a = g_c = (pos_t){ 0, 0 }; }
    refit(s, q);
}

/* ── files ── */
static void kept_forget(void) { if (hv_file_size("recover.dat") >= 0) hv_delete("recover.dat"); if (hv_file_size("recover.txt") >= 0) hv_delete("recover.txt"); g_kept_edits = D ? D->edits : 0; }
static void show_deck(deck_t *d, const char *path)
{
    clip_clear();
    paint_forget();
    deck_free(D);
    D = d;
    if (path != g_path) strlcpy(g_path, path, sizeof g_path);
    ed_end();
    g_nrev = 0; g_nof = 0; g_ty = 0; g_tshow = 1; g_zoom = 0; g_draw = 0; g_kept_edits = d->edits; g_slides = 1;
    if (d->lost) hv_toast("Some parts can't be shown. They stay in the file.");
}
static int save(int as)
{
    char p[HV_PATH_MAX];
    sb_t o = { 0 };
    strlcpy(p, g_path, sizeof p);
    if (as || !p[0] || !ends(p, ".pptx")) {
        if (!p[0]) strcpy(p, "Presentation.pptx");
        else if (!ends(p, ".pptx")) { char *e = strrchr(p, '.'); if (e && !strchr(e, '/')) *e = 0; strlcat(p, ".pptx", sizeof p); }
        if (!hv_pick_save("Save the presentation", "pptx", p, sizeof p)) return 0;
    }
    if (!pptx_write(D, &o)) { sb_free(&o); hv_message("Not saved", "There is not enough memory. Close other apps and try again."); return 0; }
    int ok = hv_path_write(p, o.p, (uint32_t)o.n) == (int)o.n;
    sb_free(&o);
    if (!ok) { hv_message("Not saved", "The disk is full, or it can't be written to. Try another place."); return 0; }
    strcpy(g_path, p);
    D->changed = 0;
    kept_forget();
    hv_toast("Saved");
    return 1;
}
static int may_leave(void)
{
    static const char *const b[] = { "Save", "Don't save", "Cancel" };
    char m[HV_PATH_MAX + 60];
    if (!D->changed) return 1;
    snprintf(m, sizeof m, "Save the changes in %.60s?", g_path[0] ? base_name(g_path) : "this presentation");
    int r = hv_dialog("Slides", m, b, 3);
    return r == 0 ? save(0) : r == 1;
}
static int open_path(const char *path)
{
    char why[120] = "";
    int n = hv_path_size(path);
    if (n < 0) { hv_message("Can't open it", "The file is not there any more."); return 0; }
    if (n > 300 << 20) { hv_message("Can't open it", "This file is too big for Slides."); return 0; }
    uint8_t *b = malloc((size_t)n + 1);
    if (!b) { hv_message("Can't open it", "There is not enough memory. Close other apps and try again."); return 0; }
    if (hv_path_read(path, b, (uint32_t)n) != n) { free(b); hv_message("Can't open it", "The file can't be read."); return 0; }
    deck_t *d = pptx_read(b, (size_t)n, why, sizeof why);
    if (!d) { hv_message("Can't open it", why); return 0; }
    show_deck(d, path);
    kept_forget();
    return 1;
}
static void export_pdf(void)
{
    char p[HV_PATH_MAX];
    sb_t o = { 0 };
    strlcpy(p, g_path[0] ? g_path : "Presentation.pdf", sizeof p);
    char *e = strrchr(p, '.');
    if (e && !strchr(e, '/')) *e = 0;
    strlcat(p, ".pdf", sizeof p);
    if (!hv_pick_save("Export as PDF", "pdf", p, sizeof p)) return;
    deck_pdf(D, &o, g_path[0] ? base_name(g_path) : "Presentation");
    int ok = o.p && hv_path_write(p, o.p, (uint32_t)o.n) == (int)o.n;
    sb_free(&o);
    if (ok) hv_toast("The PDF is ready"); else hv_message("No PDF", "The disk is full, or there is not enough memory.");
}
static void keep_copy(void)                               /* for when the power fails */
{
    sb_t o = { 0 };
    if (pptx_write(D, &o) && hv_write("recover.dat", o.p, (uint32_t)o.n) == (int)o.n) hv_write("recover.txt", g_path[0] ? g_path : "-", (uint32_t)strlen(g_path[0] ? g_path : "-"));
    sb_free(&o);
    g_kept = hv_ms(); g_kept_edits = D->edits;
}
static void take_kept(void)
{
    static const char *const b[] = { "Get it back", "Throw it away" };
    char why[120], path[HV_PATH_MAX] = "", m[300];
    int n = hv_file_size("recover.dat"), k = hv_read("recover.txt", path, sizeof path - 1);
    if (n < 100 || k < 1) return;
    path[k] = 0;
    snprintf(m, sizeof m, "Slides stopped before %.60s was saved.", strcmp(path, "-") ? base_name(path) : "a presentation");
    if (hv_dialog("Unsaved work", m, b, 2) == 1) { kept_forget(); return; }
    uint8_t *f = malloc((size_t)n);
    if (!f || hv_read("recover.dat", f, (uint32_t)n) != n) { free(f); return; }
    deck_t *d = pptx_read(f, (size_t)n, why, sizeof why);
    if (!d) { hv_message("Unsaved work", "The copy is damaged."); kept_forget(); return; }
    show_deck(d, "");
    D->changed = 1;
}

/* ── lists of pictures: layouts, designs, shapes ── */
static uint32_t *g_mini; static int g_minw, g_minh;
static void mini_draw(void *u, int i, int x, int y, int w, int h)
{
    (void)u; (void)h;
    if (!g_mini) return;
    for (int j = 0; j < g_minh; j++) { if (y + j < V.y0 || y + j >= V.y1) continue; for (int k = 0; k < g_minw && k < w; k++) V.px[(y + j) * V.w + x + k] = g_mini[(i * g_minh + j) * g_minw + k]; }
}
static void slide_mini(deck_t *d, const slide_t *s, uint32_t *px, int w, int h, int n)
{
    out_t o; memset(&o, 0, sizeof o);
    o.v = (view_t){ px, w, h, 0, 0, w, h }; o.z = (double)w / d->w; o.plain = 1;
    paint_slide(&o, d, s, n, 0, 0, s->n + 5);
}
static int pick_layout(int x, int y, int cur)
{
    const char *nm[60];
    int n = D->nl < 60 ? D->nl : 60, r;
    g_minw = SZ(138); g_minh = (int)((long long)g_minw * D->h / D->w);
    g_mini = calloc((size_t)(n * g_minw * g_minh), 4);
    for (int i = 0; i < n && g_mini; i++) {
        slide_t *s = slide_new(D, i);
        nm[i] = D->l[i].name;
        if (s) slide_mini(D, s, g_mini + i * g_minw * g_minh, g_minw, g_minh, 1);
        slide_drop(s);
    }
    r = g_mini ? ui_pick(x, y, n, n > 16 ? 5 : 4, g_minw, g_minh, nm, cur, mini_draw, 0) : -1;
    free(g_mini); g_mini = 0;
    return r;
}
static void design_menu(int x, int y)
{
    const char *nm[21];
    int own = D->theme0.n || D->design < 0, n = NDESIGN + own;
    g_minw = SZ(150); g_minh = (int)((long long)g_minw * D->h / D->w);
    g_mini = calloc((size_t)(n * g_minw * g_minh), 4);
    for (int i = 0; i < n && g_mini; i++) {
        uint32_t *px = g_mini + i * g_minw * g_minh;
        if (own && !i) { nm[0] = "Its own"; if (D->design < 0) slide_mini(D, D->s[0], px, g_minw, g_minh, 1); else for (int k = 0; k < g_minw * g_minh; k++) px[k] = T.raised; continue; }
        nm[i] = DESIGN[i - own].name;
        deck_t *d = deck_new(i - own, D->w * 10LL > D->h * 14LL);
        if (!d) continue;
        shape_t *q = d->s[0]->n ? &d->s[0]->s[0] : 0;
        if (q && q->tx.np) for (const char *t = nm[i]; *t; t++) { ch_t c = { (uint8_t)*t, q->tx.p[0].endf }; para_ins(&q->tx.p[0], q->tx.p[0].n, &c, 1); }
        if (d->s[0]->n > 1) shape_remove(d->s[0], 1);
        slide_mini(d, d->s[0], px, g_minw, g_minh, 1);
        deck_free(d);
    }
    int r = g_mini ? ui_pick(x, y, n, 4, g_minw, g_minh, nm, D->design + own, mini_draw, 0) : -1;
    free(g_mini); g_mini = 0;
    if (r < 0 || r - own == D->design) return;
    deck_mark(D, 0);
    deck_design(D, r - own);
    for (int i = 0; i < D->n; i++) if (D->s[i]->layout >= D->nl) D->s[i]->layout = 0;
}
static void geo_draw(void *u, int i, int x, int y, int w, int h) { (void)u; int m = SZ(6); if (i < 2) { v_line(&V, x + m, y + h - m, x + w - m, y + m, 1.6 * ui_sc / 100, T.text); if (i) { v_line(&V, x + w - m, y + m, x + w - m - SZ(7), y + m, 1.6 * ui_sc / 100, T.text); v_line(&V, x + w - m, y + m, x + w - m, y + m + SZ(7), 1.6 * ui_sc / 100, T.text); } return; } i -= 2; paint_geo(&V, i, x + m, y + m, w - 2 * m, h - 2 * m, 0xFF000000 | T.text, 1.4 * ui_sc / 100); }
static void shape_menu(int x, int y)
{
    static uint8_t ok[64]; static int n;
    int map[64];
    if (!n) for (int i = 0; i < NGEO && i < 64; i++) { const char *g = GEO[i]; ok[i] = strcmp(g, "line") && strcmp(g, "bevel") && strcmp(g, "foldedCorner"); n++; }
    int m = 2;
    for (int i = 0; i < n; i++) if (ok[i]) map[m++] = i;
    static int s_map[64]; memcpy(s_map, map, sizeof map);
    extern void slides_geo_cell(void *, int, int, int, int, int);
    int r = ui_pick(x, y, m, 10, SZ(38), SZ(34), 0, -1, slides_geo_cell, s_map);
    if (r >= 0) { g_draw = r == 0 ? DR_LINE : r == 1 ? DR_ARROW : DR_GEO + map[r]; leave(); }
}
void slides_geo_cell(void *u, int i, int x, int y, int w, int h) { geo_draw(0, i < 2 ? i : ((int *)u)[i] + 2, x, y, w, h); }

/* ── menus ── */
static void line_menu(int x, int y)
{
    static const char *const it[] = { "Colour...", "No line", "1 point", "2 points", "3 points", "6 points", "Unbroken", "Dashes", "Dots", "Arrow at the end", "Arrows at both ends", "No arrows" };
    static const penset_t v[] = { { 0, 0, { 0 } }, { 1, 0, { 0 } }, { 2, 12700, { 0 } }, { 2, 25400, { 0 } }, { 2, 38100, { 0 } }, { 2, 76200, { 0 } }, { 3, 0, { 0 } }, { 3, 1, { 0 } }, { 3, 2, { 0 } }, { 4, 1, { 0 } }, { 4, 2, { 0 } }, { 4, 0, { 0 } } };
    int i = first_sel();
    if (i < 0) { hv_message("Line", "Click a shape first."); return; }
    int r = hv_menu(x, y, it, SL->s[i].kind == S_LINE ? 12 : 9);
    if (r < 0) return;
    penset_t p = v[r];
    if (r == 0) { int q = pick_color(x, y, "No line", &p.c); if (!q) return; if (q == 2) p.what = 1; }
    set_shapes(s_pen, &p);
}
static void fill_menu(int x, int y)
{
    fill_t f; memset(&f, 0, sizeof f); f.img = -1;
    if (!nsel()) { hv_message("Fill", "Click a shape first. For the whole slide: Slide > Background."); return; }
    int r = pick_color(x, y, "No fill", &f.c[0]);
    if (!r) return;
    f.kind = r == 2 ? 1 : 2;
    set_shapes(s_fill, &f);
}
static void all_slides(void (*fn)(slide_t *s, const void *a), const void *a, int all)
{
    if (!all) { fn(slide_edit(D, 0), a); return; }
    int cur = D->cur;
    deck_mark(D, 0);
    for (int i = 0; i < D->n; i++) {
        slide_t *n = slide_copy(D->s[i]);
        if (!n) continue;
        fn(n, a); n->dirty |= 1;
        slide_drop(D->s[i]); D->s[i] = n;
    }
    D->cur = cur;
}
static void bg_set(slide_t *s, const void *a) { s->bg = *(const fill_t *)a; s->dirty |= 4; }
static void background(int x, int y)
{
    static const char *const it[] = { "Colour...", "Picture...", "From one colour to another", "As the design has it", "This background on all slides" };
    fill_t f = SL->bg;
    int r = hv_menu(x, y, it, 5), all = r == 4;
    if (r < 0) return;
    if (r < 4) memset(&f, 0, sizeof f), f.img = -1;
    if (r == 0) { int q = pick_color(x, y, "As the design has it", &f.c[0]); if (!q) return; f.kind = q == 1 ? 2 : 0; }
    if (r == 1) {
        char p[HV_PATH_MAX] = "";
        if (!hv_pick_open("A picture as the background", "png jpg jpeg gif bmp", p, sizeof p)) return;
        int n = hv_path_size(p);
        uint8_t *b = n > 0 && n < 60 << 20 ? malloc((size_t)n) : 0;
        if (!b || hv_path_read(p, b, (uint32_t)n) != n) { free(b); hv_message("Picture", "The picture can't be read."); return; }
        if ((f.img = add_image(D, b, (size_t)n)) < 0) { hv_message("Picture", "Slides doesn't know this kind of picture. Use PNG or JPEG."); return; }
        f.kind = 4;
    }
    if (r == 2) {
        if (pick_color(x, y, "Cancel", &f.c[0]) != 1) return;
        if (!ui_frame(50) || pick_color(x, y, "Cancel", &f.c[1]) != 1) return;
        f.kind = 3; f.nstop = 2; f.pos[1] = 100000; f.ang = 45 * 60000;
    }
    all_slides(bg_set, &f, all);
}
static void tr_set(slide_t *s, const void *a) { s->trans = (uint8_t)*(const int *)a; s->dirty |= 8; }
static void transition(int x, int y)
{
    static const char *const nm[] = { "None", "Fade", "Push", "Wipe", "Cover" };
    char b[5][24]; const char *it[6];
    for (int i = 0; i < 5; i++) { snprintf(b[i], sizeof b[i], "%s%s", nm[i], SL->trans == i ? "  (now)" : ""); it[i] = b[i]; }
    it[5] = "This one for all slides";
    int r = hv_menu(x, y, it, 6), v = r == 5 ? SL->trans : r;
    if (r < 0 || v == TR_OTHER) return;
    all_slides(tr_set, &v, r == 5);
}
typedef struct { char t[80]; int num, foot, title; } footer_t;
static void footer_set(slide_t *s, const void *a)
{
    const footer_t *f = a;
    const layout_t *l = &D->l[s->layout];
    for (int i = s->n - 1; i >= 0; i--) if (s->s[i].ph == PH_NUM || s->s[i].ph == PH_FOOT) { uint8_t d = s->dirty; shape_remove(s, i); s->dirty = d; }
    if (!strcmp(l->type, "title") && !f->title) return;
    for (int w = 0; w < 2; w++) {
        if (w ? !f->num : !f->t[0]) continue;
        shape_t q = { 0 };
        q.kind = S_SHAPE; q.idx = q.img = q.home = -1; q.alpha = 100000; q.dirty = D_NEW; q.hastx = 1; q.ph = w ? PH_NUM : PH_FOOT;
        for (int i = 0; i < l->n; i++) if (l->s[i].ph == q.ph) q.idx = l->s[i].idx;
        if (q.idx < 0) continue;
        strcpy(q.name, w ? "Slide Number" : "Footer");
        shape_t *n = shape_add(s, &q);
        if (!n) return;
        body_need(D, n);
        if (!n->tx.np) return;
        para_t *p = &n->tx.p[0];
        if (w) { ch_t c = { FLDNUM, p->endf }; para_ins(p, 0, &c, 1); }
        else for (const char *t = f->t; *t; t++) { ch_t c = { (uint8_t)*t, p->endf }; para_ins(p, p->n, &c, 1); }
    }
}
static void footer_form(void)
{
    footer_t f; memset(&f, 0, sizeof f);
    for (int i = 0; i < D->n; i++) for (int k = 0; k < D->s[i]->n; k++) {
        const shape_t *s = &D->s[i]->s[k];
        if (s->ph == PH_NUM) f.num = 1;
        if (s->ph == PH_FOOT && !f.t[0] && s->tx.np) { int n = 0; for (int j = 0; j < s->tx.p[0].n && n < 78; j++) f.t[n++] = latin1(s->tx.p[0].t[j].c); f.t[n] = 0; }
        if ((s->ph == PH_NUM || s->ph == PH_FOOT) && !strcmp(D->l[D->s[i]->layout].type, "title")) f.title = 1;
    }
    ui_field_t q[3] = { { "Footer", f.t, sizeof f.t, 0, 0, 0, 0 }, { "Number the slides", 0, 0, &f.num, 0, 0, 0 }, { "On title slides too", 0, 0, &f.title, 0, 0, 0 } };
    if (!ui_form("Footer and slide numbers", "They are on every slide.", q, 3, "OK")) return;
    ed_end();
    all_slides(footer_set, &f, 1);
}
static int find_in(const body_t *b, pos_t from, pos_t *a, pos_t *e)
{
    int n = (int)strlen(g_find);
    for (int p = from.p; p < b->np; p++) for (int i = p == from.p ? from.i : 0; i + n <= b->p[p].n; i++) {
        int k = 0;
        while (k < n && to_lower(b->p[p].t[i + k].c) == to_lower((uint8_t)g_find[k])) k++;
        if (k == n) { *a = (pos_t){ p, i }; *e = (pos_t){ p, i + n }; return 1; }
    }
    return 0;
}
static void find_next(void)
{
    if (!g_find[0]) return;
    int at = g_ed == E_SHAPE || g_ed == E_CELL ? g_sh : 0, cell = g_ed == E_CELL ? g_cell : 0;
    pos_t from = g_ed == E_SHAPE || g_ed == E_CELL ? g_c : (pos_t){ 0, 0 }, a, e;
    for (int n = 0; n <= D->n; n++) {
        int k = (D->cur + n) % D->n;
        for (int i = n ? 0 : at; i < D->s[k]->n; i++) {
            const shape_t *s = &D->s[k]->s[i];
            int cells = s->tb ? s->tb->nc * s->tb->nr : 1;
            for (int c = !n && i == at && s->tb ? cell : 0; c < cells; c++) {
                pos_t f = !n && i == at && (!s->tb || c == cell) ? from : (pos_t){ 0, 0 };
                if (!find_in(s->tb ? &s->tb->c[c].tx : &s->tx, f, &a, &e)) continue;
                go_slide(k); ed_shape(i, c, 0);
                g_a = a; g_c = e;
                return;
            }
        }
    }
    hv_message("Find", "It is not in this presentation.");
}
static void find_ask(void)
{
    ui_field_t f = { "Find", g_find, sizeof g_find, 0, 0, 0, 0 };
    if (ui_form("Find", "F3 goes to the next one.", &f, 1, "Find")) find_next();
}
static int g_hf, g_from;
static void do_undo(int re)
{
    int n = re ? deck_redo(D) : deck_undo(D);
    if (!n) return;
    g_nrev = 0; g_next = -1; g_tshow = 1; g_type ^= 32;
    for (int i = 0; i < D->n; i++) if (D->s[i]->layout >= D->nl) D->s[i]->layout = 0;
    const body_t *b = 0;
    if (g_ed && g_ed != E_NOTES && (g_sh >= SL->n || (g_ed == E_CELL ? !SL->s[g_sh].tb || g_cell >= SL->s[g_sh].tb->nc * SL->s[g_sh].tb->nr : SL->s[g_sh].kind != S_SHAPE))) ed_end();
    if (g_ed) b = ed_body();
    if (b) { if (g_c.p >= b->np) g_c.p = b->np ? b->np - 1 : 0; if (b->np && g_c.i > b->p[g_c.p].n) g_c.i = b->p[g_c.p].n; if (!b->np) g_c.i = 0; g_a = g_c; if (g_ed != E_NOTES) { sel_none(); SL->s[g_sh].sel = 1; } }
}
static void select_all(void)
{
    if (g_ed) { const body_t *b = ed_body(); g_a = (pos_t){ 0, 0 }; if (b->np) g_c = (pos_t){ b->np - 1, b->p[b->np - 1].n }; return; }
    for (int i = 0; i < SL->n; i++) SL->s[i].sel = !SL->s[i].hidden;
    g_slides = 0;
}
enum { C_NEW = 1, C_NEW43, C_OPEN, C_SAVE, C_SAVEAS, C_PDF, C_CLOSE, C_UNDO, C_REDO, C_CUT, C_COPY, C_PASTE, C_DUP, C_DEL, C_ALL, C_FIND, C_SHOW, C_SHOWHERE };
static void cmd(int c)
{
    char p[HV_PATH_MAX] = "";
    switch (c) {
    case C_NEW: case C_NEW43: if (may_leave()) { deck_t *d = deck_new(D->design >= 0 ? D->design : 0, c == C_NEW); if (d) { show_deck(d, ""); kept_forget(); } } break;
    case C_OPEN: if (may_leave()) { if (g_path[0]) strlcpy(p, g_path, sizeof p); if (hv_pick_open("Open a presentation", "pptx ppsx potx", p, sizeof p)) open_path(p); } break;
    case C_SAVE: save(0); break;
    case C_SAVEAS: save(1); break;
    case C_PDF: export_pdf(); break;
    case C_CLOSE: if (may_leave()) g_quit = 1; break;
    case C_UNDO: do_undo(0); break;
    case C_REDO: do_undo(1); break;
    case C_CUT: if (copy()) { if (g_ed) { pos_t x, y; sel_get(&x, &y); body_t *b = change(0); drop_sel(b); changed(); } else if (g_slides || !nsel()) slide_del(); else delete_sel(); } break;
    case C_COPY: copy(); break;
    case C_PASTE: paste(); break;
    case C_DUP: if (g_slides || !nsel()) slide_dup(SL, D->cur + 1); else { int n = 0; shape_t *q = calloc((size_t)nsel(), sizeof *q); if (!q) break; for (int i = 0; i < SL->n; i++) if (SL->s[i].sel) shape_copy(&q[n++], &SL->s[i]); paste_shapes(q, n, 1); while (n) shape_clear(&q[--n]); free(q); } break;
    case C_DEL: if (g_slides || !nsel()) slide_del(); else delete_sel(); break;
    case C_ALL: select_all(); break;
    case C_FIND: find_ask(); break;
    case C_SHOW: case C_SHOWHERE: g_from = c == C_SHOW ? 0 : D->cur; g_hf = 1; break;
    }
}
static void hide_set(slide_t *s, const void *a) { (void)a; s->hidden = !s->hidden; }
static void anchor_set(shape_t *s, const void *a)
{
    int v = *(const int *)a;
    if (s->tb) { for (int i = 0; i < s->tb->nc * s->tb->nr; i++) if (g_ed != E_CELL || i == g_cell) { s->tb->c[i].tx.set |= B_ANCHOR; s->tb->c[i].tx.anchor = (uint8_t)v; } s->tb->changed = 1; return; }
    if (s->kind != S_SHAPE) return;
    if (v < 3) { s->tx.set |= B_ANCHOR; s->tx.anchor = (uint8_t)v; } else { s->tx.set |= B_FIT; s->tx.fit = (uint8_t)(v - 3); s->tx.scale = s->tx.reduce = 0; }
    s->dirty |= D_TEXT;
}
static void set_anchor(int v) { set_shapes(anchor_set, &v); for (int i = 0; i < SL->n; i++) if (SL->s[i].sel) refit(SL, &SL->s[i]); }
static void spacing(int x, int y)
{
    static const char *const it[] = { "As the design has it", "Close (0.9)", "Single", "1.25", "1.5", "Double" };
    static const int v[] = { 0, 90000, 100000, 125000, 150000, 200000 };
    int r = hv_menu(x, y, it, 6);
    if (r > 0) set_paras(p_line, v[r]);
    else if (!r) { set_paras(p_line, 100000); }
}
static void context_menu(void)
{
    static const char *const it[] = { "Cut", "Copy", "Paste", "Duplicate", "Delete", "To the front", "To the back", "Group", "Ungroup", "Size and position..." };
    static const char *const tb[] = { "Cut", "Copy", "Paste", "Row above", "Row below", "Column left", "Column right", "Delete row", "Delete column", "Delete table", "Heading row on or off", "Stripes on or off" };
    static const char *const no[] = { "Paste", "New slide", "Layout...", "Background...", "Notes on or off" };
    int r, x = U.mx, y = U.my;
    if (g_ed == E_CELL) { r = hv_menu(x, y, tb, 12); if (r >= 0 && r < 3) cmd(C_CUT + r); else if (r >= 3) table_op(r - 3); return; }
    if (g_ed) { r = hv_menu(x, y, it, 3); if (r >= 0) cmd(C_CUT + r); return; }
    if (!nsel()) {
        r = hv_menu(x, y, no, 5);
        if (r == 0) cmd(C_PASTE); else if (r == 1) slide_add(next_layout()); else if (r == 2) { int l = pick_layout(x, y, SL->layout); if (l >= 0) { slide_relayout(D, slide_edit(D, 0), l); leave(); } } else if (r == 3) background(x, y); else if (r == 4) g_notes = !g_notes;
        return;
    }
    r = hv_menu(x, y, it, 10);
    if (r < 0) return;
    if (r < 3) cmd(C_CUT + r); else if (r < 5) cmd(C_DUP + r - 3); else if (r == 5) order(0); else if (r == 6) order(3); else if (r == 7) group(); else if (r == 8) ungroup(); else size_form();
}

/* ── the top of the window: what is clicked is done once all is drawn ── */
enum { A_NONE, A_FILE, A_EDIT, A_INSERT, A_SLIDE, A_FORMAT, A_ARRANGE, A_SHOW, A_SAVE, A_UNDO, A_REDO, A_NEWSLIDE, A_LAYOUT, A_DESIGN, A_TEXT, A_SHAPES, A_PICTURE, A_TABLE, A_FONT, A_SIZE, A_BOLD, A_ITALIC, A_UNDER, A_COLOR,
       A_LEFT, A_CENTER, A_RIGHT, A_BULLETS, A_NUMBERS, A_FILL, A_LINE, A_PLAY, A_CONTEXT, A_SLCONTEXT };
static int g_act, g_actx;
#define ACT(call, a) do { int x_ = x; if (call) { g_act = (int)(a); g_actx = x_; } } while (0)
static cf_t g_cf; static pf_t g_pf; static int g_hast;
static void top_bar(void)
{
    static const char *const word[] = { "File", "Edit", "Insert", "Slide", "Format", "Arrange", "Show" };
    int x = SZ(6), y = SZ(2), mh = SZ(32), w = V.w, pw = hv_text_w("Present", 0, 0) + SZ(42);
    char b[48];
    hv_fill(0, 0, V.w, mh + SZ(40), T.panel);
    hv_fill(0, mh + SZ(40) - 1, V.w, 1, T.border);
    for (int i = 0; i < 7; i++) ACT(ui_word(&x, y, word[i]), A_FILE + i);
    int px = V.w - pw - SZ(8), over = ui_over(px, y, pw, SZ(28));
    hv_round(px, y, pw, SZ(28), SZ(6), T.accent);
    ui_icon(IC_PLAY, px + SZ(8), y + SZ(5), SZ(18), T.on_accent, 0);
    hv_text(px + SZ(30), y + (SZ(28) - hv_text_h(0)) / 2, "Present", 0, 0, T.on_accent, T.accent);
    if (over) ui_hint = "Over the whole screen, from this slide (F5: from the first)";
    if (over && U.pressed) { g_act = A_PLAY; g_actx = px; }

    int i = first_sel();
    const shape_t *s = i >= 0 ? &SL->s[i] : 0;
    ctx_t c; look_t k;
    ctx(&c);
    if (s) look(&c, s, &k);
    x = SZ(6); y = mh + SZ(4);
    ACT(ui_tool(&x, y, IC_SAVE, 0, T.accent, "Save (Ctrl+S)"), A_SAVE);
    ACT(ui_tool(&x, y, IC_UNDO, 0, 0, "Undo (Ctrl+Z)"), A_UNDO);
    ACT(ui_tool(&x, y, IC_REDO, 0, 0, "Redo (Ctrl+Y)"), A_REDO);
    ui_sep(&x, y);
    ACT(ui_tool(&x, y, IC_NEWSLIDE, 0, T.accent, "New slide (Ctrl+M)"), A_NEWSLIDE);
    ACT(ui_tool(&x, y, IC_LAYOUT, 0, T.accent, "Layout: where the title, text and pictures stand"), A_LAYOUT);
    ACT(ui_tool(&x, y, IC_DESIGN, 0, T.accent, "Design: colours, letters and background of all slides"), A_DESIGN);
    ui_sep(&x, y);
    ACT(ui_tool(&x, y, IC_TEXTBOX, g_draw == DR_TEXT, T.accent, "Text box"), A_TEXT);
    ACT(ui_tool(&x, y, IC_SHAPES, g_draw > DR_TEXT, T.accent, "Shapes, lines and arrows"), A_SHAPES);
    ACT(ui_tool(&x, y, IC_PICTURE, 0, T.accent, "Insert a picture"), A_PICTURE);
    ACT(ui_tool(&x, y, IC_TABLE, 0, T.accent, "Insert a table"), A_TABLE);
    ui_sep(&x, y);
    if (w > SZ(960)) {
        const char *f = g_hast ? font_name(&c, g_cf.font) : "";
        strlcpy(b, f, sizeof b);
        ACT(ui_drop(&x, y, SZ(116), b, "Font"), A_FONT);
    }
    if (g_hast) snprintf(b, sizeof b, g_cf.size % 100 ? "%.1f" : "%.0f", g_cf.size / 100.0); else b[0] = 0;
    ACT(ui_drop(&x, y, SZ(56), b, "Size of the letters"), A_SIZE);
    ACT(ui_tool(&x, y, IC_BOLD, g_hast && g_cf.bold, 0, "Bold (Ctrl+B)"), A_BOLD);
    ACT(ui_tool(&x, y, IC_ITALIC, g_hast && g_cf.italic, 0, "Italic (Ctrl+I)"), A_ITALIC);
    if (w > SZ(840)) ACT(ui_tool(&x, y, IC_UNDER, g_hast && g_cf.under, 0, "Underline (Ctrl+U)"), A_UNDER);
    ACT(ui_tool(&x, y, IC_COLOR, 0, g_hast ? see(&g_cf.col) : T.text, "Colour of the letters"), A_COLOR);
    ui_sep(&x, y);
    if (w > SZ(800)) {
        static const char *const an[] = { "Left (Ctrl+L)", "Centre (Ctrl+E)", "Right (Ctrl+R)" };
        for (int j = 0; j < 3; j++) ACT(ui_tool(&x, y, IC_LEFT + j, g_hast && g_pf.align == j, 0, an[j]), A_LEFT + j);
        ACT(ui_tool(&x, y, IC_BULLETS, g_hast && g_pf.bu == 2, T.accent, "Dots"), A_BULLETS);
        ACT(ui_tool(&x, y, IC_NUMBERS, g_hast && g_pf.bu == 3, T.accent, "Numbers"), A_NUMBERS);
        ui_sep(&x, y);
    }
    ACT(ui_tool(&x, y, IC_FILL, 0, s && k.fill.kind == 2 ? see(&k.fill.c[0]) : T.panel, "Fill the shape"), A_FILL);
    ACT(ui_tool(&x, y, IC_PEN, 0, s && k.pen.f.kind == 2 ? see(&k.pen.f.c[0]) : T.panel, "Line around the shape"), A_LINE);
}
static void act(void)
{
    static const char *const file[] = { "New  (Ctrl+N)", "New for an old, square screen (4:3)", "Open...  (Ctrl+O)", "Save  (Ctrl+S)", "Save as...", "Export as PDF...  (Ctrl+P)", "Close" };
    static const char *const edit[] = { "Undo  (Ctrl+Z)", "Redo  (Ctrl+Y)", "Cut  (Ctrl+X)", "Copy  (Ctrl+C)", "Paste  (Ctrl+V)", "Duplicate  (Ctrl+D)", "Delete  (Del)", "Select all  (Ctrl+A)", "Find...  (Ctrl+F)" };
    static const char *const inse[] = { "Text box", "Picture...", "Shape...", "Line", "Arrow", "Table...", "Symbol...", "Footer and slide numbers..." };
    static const char *const form[] = { "Strike through", "Raised text", "Lowered text", "Clear the looks", "More indent  (Tab)", "Less indent  (Shift+Tab)", "Line spacing...", "Text at the top", "Text in the middle", "Text at the bottom", "Shrink text that doesn't fit", "Don't shrink it", "How strong the colour is..." };
    static const char *const arra[] = { "To the front", "Forward", "Backward", "To the back", "Group  (Ctrl+G)", "Ungroup", "Left sides in line", "Centres in line", "Right sides in line", "Tops in line", "Middles in line", "Bottoms in line", "Spread evenly across", "Spread evenly down", "Turn to the right", "Mirror sideways", "Mirror upside down", "Size and position..." };
    static const char *const fn[] = { "The design's own", "Arial", "Calibri", "Times New Roman", "Courier New" };
    int a = g_act, x = g_actx, mh = SZ(32), by = SZ(68), r, v;
    col_t c;
    g_act = A_NONE;
    if (!a) return;
    if (a != A_SHAPES && a != A_TEXT && a != A_INSERT) g_draw = DR_NONE;
    switch (a) {
    case A_FILE: r = hv_menu(x, mh, file, 7); if (r >= 0) cmd(C_NEW + r); break;
    case A_EDIT: r = hv_menu(x, mh, edit, 9); if (r >= 0) cmd(C_UNDO + r); break;
    case A_INSERT:
        r = hv_menu(x, mh, inse, 8);
        if (r == 0) { leave(); g_draw = DR_TEXT; } else if (r == 1) insert_picture(); else if (r == 2) shape_menu(x, mh); else if (r == 3 || r == 4) { leave(); g_draw = r == 3 ? DR_LINE : DR_ARROW; }
        else if (r == 5) insert_table(x, mh); else if (r == 7) footer_form();
        else if (r == 6) { if (!g_ed) hv_message("Symbol", "Click in a text first."); else { uint32_t u = ui_symbol(x, mh); if (u) type_chars(&u, 1, 0); } }
        break;
    case A_SLIDE: {
        const char *it[] = { "New  (Ctrl+M)", "New, with a layout...", "Duplicate", "Delete", SL->hidden ? "Show it again" : "Hide it in the presentation", "Layout...", "Background...", "Transition...", "Design of all slides..." };
        r = hv_menu(x, mh, it, 9);
        if (r == 0) slide_add(next_layout()); else if (r == 1) { r = pick_layout(x, mh, -1); if (r >= 0) slide_add(r); } else if (r == 2) slide_dup(SL, D->cur + 1); else if (r == 3) slide_del(); else if (r == 4) all_slides(hide_set, 0, 0);
        else if (r == 5) { r = pick_layout(x, mh, SL->layout); if (r >= 0) { slide_relayout(D, slide_edit(D, 0), r); leave(); } } else if (r == 6) background(x, mh); else if (r == 7) transition(x, mh); else if (r == 8) design_menu(x, mh);
        break; }
    case A_FORMAT:
        r = hv_menu(x, mh, form, 13);
        if (r < 0) break;
        if (!g_hast && r < 12) { hv_message("Format", "Click in a text, or on a shape with text, first."); break; }
        if (r == 0) { v = !g_cf.strike; set_chars(f_strike, &v); } else if (r < 3) { v = r == 1 ? 30000 : -25000; if (g_cf.vert == v) v = 0; set_chars(f_vert, &v); } else if (r == 3) set_chars(f_plain, 0);
        else if (r < 6) set_paras(p_level, r == 4 ? 1 : -1); else if (r == 6) spacing(x, mh); else if (r < 10) set_anchor(r - 7); else if (r < 12) set_anchor(r == 10 ? 4 : 3);
        else {
            char b[8] = "50";
            ui_field_t f = { "Strength in %", b, 4, 0, 0, 0, 0 };
            if (!nsel()) { hv_message("Colour", "Click a shape or a picture first."); break; }
            if (ui_form("How strong the colour is", "100 is solid. With less, what is behind shines through.", &f, 1, "OK")) { v = atoi(b); if (v >= 0 && v <= 100) set_shapes(s_clear, &v); }
        }
        break;
    case A_ARRANGE:
        if (!nsel()) { hv_message("Arrange", "Click something on the slide first. Hold Shift for more than one."); break; }
        r = hv_menu(x, mh, arra, 18);
        if (r < 0) break;
        if (r < 4) order(r); else if (r == 4) group(); else if (r == 5) ungroup(); else if (r < 14) align(r - 6); else if (r < 17) turn(r - 14); else size_form();
        break;
    case A_SHOW: {
        const char *it[] = { "From the first slide  (F5)", "From this slide  (Shift+F5)", "Transition...", g_notes ? "Close the notes" : "Notes for the speaker" };
        r = hv_menu(x, mh, it, 4);
        if (r == 0) cmd(C_SHOW); else if (r == 1) cmd(C_SHOWHERE); else if (r == 2) transition(x, mh); else if (r == 3) { g_notes = !g_notes; if (g_ed == E_NOTES) ed_end(); }
        break; }
    case A_SAVE: cmd(C_SAVE); break;
    case A_UNDO: cmd(C_UNDO); break;
    case A_REDO: cmd(C_REDO); break;
    case A_NEWSLIDE: slide_add(next_layout()); break;
    case A_LAYOUT: r = pick_layout(x, by, SL->layout); if (r >= 0) { slide_relayout(D, slide_edit(D, 0), r); leave(); } break;
    case A_DESIGN: design_menu(x, by); break;
    case A_TEXT: leave(); g_draw = g_draw == DR_TEXT ? DR_NONE : DR_TEXT; break;
    case A_SHAPES: g_draw = DR_NONE; shape_menu(x, by); break;
    case A_PICTURE: insert_picture(); break;
    case A_TABLE: insert_table(x, by); break;
    case A_FONT: r = hv_menu(x, by, fn, 5); if (r >= 0) set_chars(f_font, r ? fn[r] : 0); break;
    case A_SIZE: { char b[NSIZES][6]; const char *it[NSIZES]; for (int i = 0; i < NSIZES; i++) { snprintf(b[i], 6, "%d", SIZES[i]); it[i] = b[i]; } r = hv_menu(x, by, it, NSIZES); if (r >= 0) { v = SIZES[r] * 100; set_chars(f_size, &v); } break; }
    case A_BOLD: v = !g_cf.bold; set_chars(f_bold, &v); break;
    case A_ITALIC: v = !g_cf.italic; set_chars(f_italic, &v); break;
    case A_UNDER: v = !g_cf.under; set_chars(f_under, &v); break;
    case A_COLOR: r = pick_color(x, by, "The design's own", &c); if (r == 2) memset(&c, 0, sizeof c); if (r) set_chars(f_color, &c); break;
    case A_LEFT: case A_CENTER: case A_RIGHT: set_paras(p_align, a - A_LEFT); break;
    case A_BULLETS: do_list(2); break;
    case A_NUMBERS: do_list(3); break;
    case A_FILL: fill_menu(x, by); break;
    case A_LINE: line_menu(x, by); break;
    case A_PLAY: cmd(C_SHOWHERE); break;
    case A_CONTEXT: context_menu(); break;
    case A_SLCONTEXT: {
        const char *it[] = { "New slide", "Duplicate", "Delete", "Cut", "Copy", "Paste", SL->hidden ? "Show it again" : "Hide it in the presentation", "Layout...", "Background...", "Transition..." };
        r = hv_menu(U.mx, U.my, it, 10); g_slides = 1;
        if (r == 0) slide_add(next_layout()); else if (r == 1) slide_dup(SL, D->cur + 1); else if (r == 2) slide_del(); else if (r > 2 && r < 6) cmd(C_CUT + r - 3); else if (r == 6) all_slides(hide_set, 0, 0);
        else if (r == 7) { r = pick_layout(U.mx, U.my, SL->layout); if (r >= 0) slide_relayout(D, slide_edit(D, 0), r); } else if (r == 8) background(U.mx, U.my); else if (r == 9) transition(U.mx, U.my);
        break; }
    }
}

/* ── keys ── */
static void go(pos_t p, int extend) { g_c = p; if (!extend) g_a = p; g_next = -1; g_type ^= 32; }
static pos_t updown(int dir)
{
    tgt_t t; lay_t l;
    pos_t r = g_c;
    if (!tgt(&t) || !t.v.tx.np) return r;
    lay_text(&t.c, &t.v, &t.k, &l);
    int i = lay_line(&l, g_c);
    double x, y, h;
    lay_caret(&t.c, &t.v, &t.k, &l, g_c, &x, &y, &h);
    if (g_goal < 0) g_goal = x;
    if (i + dir < 0) r = (pos_t){ 0, 0 }; else if (i + dir >= l.n) r = (pos_t){ t.v.tx.np - 1, t.v.tx.p[t.v.tx.np - 1].n }; else r = lay_at(&t.c, &t.v, &t.k, &l, i + dir, g_goal);
    lay_free(&l);
    return r;
}
static void nudge(int dx, int dy)
{
    slide_t *s = slide_edit(D, 'm');
    for (int i = 0; i < s->n; i++) if (s->s[i].sel) { own_place(&s->s[i]); s->s[i].x += dx; s->s[i].y += dy; s->s[i].dirty |= D_GEOM; }
}
static void next_cell(int dir)
{
    const table_t *t = SL->s[g_sh].tb;
    int n = t->nc * t->nr, k = g_cell;
    do k += dir; while (k >= 0 && k < n && t->c[k].skip);
    if (k < 0) return;
    if (k >= n) { table_op(1); t = SL->s[g_sh].tb; k = (t->nr - 1) * t->nc; }
    ed_shape(g_sh, k, 1);
}
static void on_key(int k, int m)
{
    int sh = m & HV_MOD_SHIFT, ct = m & HV_MOD_CTRL, v;
    uint32_t c;
    double goal = g_goal;
    if (k == 0x1F2) return;
    g_goal = -1; g_acted = hv_ms();
    if (k == HV_KEY_F1 + 4) { cmd(sh ? C_SHOWHERE : C_SHOW); return; }
    if (k == HV_KEY_F1 + 2) { find_next(); return; }
    if (g_draw && k == 27) { g_draw = 0; return; }
    if (ct) switch (k) {
        case 1: cmd(C_ALL); return;
        case 2: v = !g_cf.bold; if (g_hast) set_chars(f_bold, &v); return;
        case 3: cmd(C_COPY); return;
        case 4: cmd(C_DUP); return;
        case 5: set_paras(p_align, 1); return;
        case 6: cmd(C_FIND); return;
        case 7: if (sh) ungroup(); else if (nsel()) group(); return;
        case 9: v = !g_cf.italic; if (g_hast) set_chars(f_italic, &v); return;
        case 12: set_paras(p_align, 0); return;
        case 13: slide_add(next_layout()); return;
        case 14: cmd(C_NEW); return;
        case 15: cmd(C_OPEN); return;
        case 16: cmd(C_PDF); return;
        case 18: set_paras(p_align, 2); return;
        case 19: cmd(sh ? C_SAVEAS : C_SAVE); return;
        case 21: v = !g_cf.under; if (g_hast) set_chars(f_under, &v); return;
        case 22: cmd(C_PASTE); return;
        case 23: cmd(C_CLOSE); return;
        case 24: cmd(C_CUT); return;
        case 25: cmd(C_REDO); return;
        case 26: cmd(sh ? C_REDO : C_UNDO); return;
        case ']': case '>': case '.': size_step(1); return;
        case '[': case '<': case ',': size_step(-1); return;
        case '=': case '+': g_zoom = g_zoom ? g_zoom + 25 : 125; if (g_zoom > 400) g_zoom = 400; return;
        case '-': g_zoom = g_zoom > 50 ? g_zoom - 25 : g_zoom ? 25 : 75; return;
        case '0': g_zoom = 0; return;
    }
    if (g_ed) {
        const body_t *b = ed_body();
        pos_t x, y;
        sel_get(&x, &y);
        if (ui_accent(k, m, &c)) { if (c) type_chars(&c, 1, 1); return; }
        switch (k) {
        case 27: { int i = g_ed == E_NOTES ? -1 : g_sh; ed_end(); if (i >= 0) sel_one(i); return; }
        case HV_KEY_LEFT: if (!same(x, y) && !sh && !ct) go(x, 0); else go(step(b, g_c, -1, ct), sh); return;
        case HV_KEY_RIGHT: if (!same(x, y) && !sh && !ct) go(y, 0); else go(step(b, g_c, 1, ct), sh); return;
        case HV_KEY_UP: case HV_KEY_DOWN: g_goal = goal; go(updown(k == HV_KEY_UP ? -1 : 1), sh); return;
        case HV_KEY_PGUP: go_slide(D->cur - 1); return;
        case HV_KEY_PGDN: go_slide(D->cur + 1); return;
        case HV_KEY_HOME: case HV_KEY_END: {
            pos_t p = g_c;
            if (!b->np) return;
            if (ct) p = k == HV_KEY_HOME ? (pos_t){ 0, 0 } : (pos_t){ b->np - 1, b->p[b->np - 1].n };
            else { tgt_t t; lay_t l; tgt(&t); lay_text(&t.c, &t.v, &t.k, &l); int i = lay_line(&l, p); if (l.n) p = k == HV_KEY_HOME ? (pos_t){ l.l[i].p, l.l[i].a } : lay_at(&t.c, &t.v, &t.k, &l, i, 1e15); lay_free(&l); }
            go(p, sh);
            return; }
        case 8: key_back(ct, -1); return;
        case HV_KEY_DEL: case 127: key_back(ct, 1); return;
        case 9: if (g_ed == E_CELL) next_cell(sh ? -1 : 1); else if (g_ed == E_SHAPE && (sh || g_pf.bu > 1 || !g_c.i || x.p != y.p)) set_paras(p_level, sh ? -1 : 1); else { c = '\t'; type_chars(&c, 1, 0); } return;
        case 10: case 13: c = sh ? BRK : '\n'; if (g_ed == E_NOTES) c = '\n'; type_chars(&c, 1, 0); return;
        }
        if (!ct && k >= 32 && k < 256) {
            c = (uint32_t)k; type_chars(&c, 1, 1);
            if (k == ' ' && g_ed == E_SHAPE) {              /* "- " and "1. " at the beginning make a list */
                b = ed_body();
                const para_t *p = &b->p[g_c.p];
                int kind = p->n == 2 && (p->t[0].c == '-' || p->t[0].c == '*') ? 2 : p->n == 3 && p->t[0].c == '1' && (p->t[1].c == '.' || p->t[1].c == ')') ? 3 : 0;
                if (kind) { body_t *w = change(0); para_del(&w->p[g_c.p], 0, p->n); g_c.i = 0; g_a = g_c; changed(); if (g_pf.bu != kind) set_paras(p_list, kind); }
            }
        }
        return;
    }
    int n = nsel(), one = first_sel();
    if (g_slides || !n) switch (k) {
        case HV_KEY_UP: case HV_KEY_LEFT: case HV_KEY_PGUP: go_slide(D->cur - 1); g_slides = 1; return;
        case HV_KEY_DOWN: case HV_KEY_RIGHT: case HV_KEY_PGDN: go_slide(D->cur + 1); g_slides = 1; return;
        case HV_KEY_HOME: go_slide(0); g_slides = 1; return;
        case HV_KEY_END: go_slide(D->n - 1); g_slides = 1; return;
        case HV_KEY_DEL: case 127: case 8: if (g_slides) slide_del(); return;
        case 10: case 13: if (g_slides) slide_add(next_layout()); return;
        case 9: if (SL->n) { sel_one(sh ? SL->n - 1 : 0); } return;
        case 27: g_slides = 1; return;
        default:                                           /* typing on a slide with an empty title fills it in */
            if (k >= 32 && k < 256 && !ct) for (int i = 0; i < SL->n; i++) if (SL->s[i].ph && SL->s[i].kind == S_SHAPE && SL->s[i].ph != PH_PIC && SL->s[i].ph < PH_DATE && body_empty(&SL->s[i].tx)) { ed_shape(i, 0, 0); on_key(k, m); return; }
            return;
    }
    int d = ct || (m & HV_MOD_ALT) ? 12700 : 91440;
    switch (k) {
    case HV_KEY_LEFT: nudge(-d, 0); return;
    case HV_KEY_RIGHT: nudge(d, 0); return;
    case HV_KEY_UP: nudge(0, -d); return;
    case HV_KEY_DOWN: nudge(0, d); return;
    case HV_KEY_PGUP: go_slide(D->cur - 1); return;
    case HV_KEY_PGDN: go_slide(D->cur + 1); return;
    case HV_KEY_DEL: case 127: case 8: delete_sel(); return;
    case 27: sel_none(); return;
    case 9: sel_one((one + (sh ? SL->n - 1 : 1)) % SL->n); return;
    case 10: case 13: if (n == 1) ed_shape(one, 0, 1); return;
    }
    if (n == 1 && k >= 32 && k < 256 && !ct && (SL->s[one].kind == S_SHAPE || SL->s[one].kind == S_TABLE)) { ed_shape(one, 0, 0); on_key(k, m); }
}

/* ── the slide in the window ── */
static struct { uint32_t *px; int w, h, ed, number, x, y; uint32_t rev, looks; double z; int hint; } g_pic;
static void canvas(const view_t *v)                      /* the slide itself, painted again only when it changed */
{
    int w = v->x1 - v->x0, h = v->y1 - v->y0, ed = g_ed == E_SHAPE ? g_sh : SL->n + 5;
    if (!g_pic.px || g_pic.w != w || g_pic.h != h) { free(g_pic.px); g_pic.px = malloc((size_t)w * (size_t)h * 4 + 4); g_pic.w = w; g_pic.h = h; g_pic.rev = 0; }
    if (!g_pic.px) return;
    if (g_pic.rev != SL->rev || g_pic.looks != D->looks || g_pic.z != g_z || g_pic.ed != ed || g_pic.number != D->cur || g_pic.x != g_ox || g_pic.y != g_oy || g_pic.hint != (int)T.bg) {
        out_t o; memset(&o, 0, sizeof o);
        uint32_t back = (T.bg >> 16 & 255) > 128 ? 0xE4E8EF : T.bg;
        for (int i = 0; i < w * h; i++) g_pic.px[i] = back;
        o.v = (view_t){ g_pic.px, w, h, 0, 0, w, h }; o.z = g_z;
        int X = g_ox - v->x0, Y = g_oy - v->y0, W = (int)(D->w * g_z + .5), H = (int)(D->h * g_z + .5);
        for (int s = 6; s; s--) { for (int i = -s + 2; i < W + s; i++) v_blend(&o.v, X + i, Y + H + s - 1, 0, (7 - s) * 5); for (int i = -s + 4; i < H + s; i++) { v_blend(&o.v, X + W + s - 1, Y + i, 0, (7 - s) * 5); v_blend(&o.v, X - s, Y + i, 0, (7 - s) * 4); } }
        paint_slide(&o, D, SL, D->cur + 1, X, Y, ed);
        g_pic.rev = SL->rev; g_pic.looks = D->looks; g_pic.z = g_z; g_pic.ed = ed; g_pic.number = D->cur; g_pic.x = g_ox; g_pic.y = g_oy; g_pic.hint = (int)T.bg;
    }
    for (int y = 0; y < h; y++) memcpy(V.px + (size_t)(v->y0 + y) * (size_t)V.w + v->x0, g_pic.px + (size_t)y * (size_t)w, (size_t)w * 4);
}
/* the handles of a selected shape: 0..7 around it from the top left, clockwise; 8 turns it. A line has two: 0 and 4 */
static int handles(const shape_t *s, const look_t *k, double *x, double *y)
{
    static const double hx[] = { 0, .5, 1, 1, 1, .5, 0, 0 }, hy[] = { 0, 0, 0, .5, 1, 1, 1, .5 };
    mat_t m = shape_mat(k, g_z, g_ox, g_oy);
    int have = 0;
    for (int i = 0; i < 8; i++) {
        mat_pt(&m, hx[i] * k->w, hy[i] * k->h, &x[i], &y[i]);
        if (s->kind == S_LINE) continue;
        if (s->kind == S_TABLE && i != 3 && i != 5 && i != 4) continue;
        if ((i == 1 || i == 5) && k->w * g_z < 30) continue;
        if ((i == 3 || i == 7) && k->h * g_z < 30) continue;
        have |= 1 << i;
    }
    if (s->kind == S_LINE && !k->rot) {
        int l = k->x, r = k->x + k->w, t = k->y, b = k->y + k->h;
        x[0] = g_ox + (s->fliph ? r : l) * g_z; y[0] = g_oy + (s->flipv ? b : t) * g_z;
        x[4] = g_ox + (s->fliph ? l : r) * g_z; y[4] = g_oy + (s->flipv ? t : b) * g_z;
        return 1 | 1 << 4;
    }
    double dx = x[1] - (x[1] + x[5]) / 2, dy = y[1] - (y[1] + y[5]) / 2, n = hypot(dx, dy);
    if (n < 1) { dx = 0; dy = -1; n = 1; }
    x[8] = x[1] + dx / n * SZ(24); y[8] = y[1] + dy / n * SZ(24);
    return s->kind == S_TABLE || (s->kind == S_OTHER) ? have : have | 1 << 8;
}
static int hit_shape(double ex, double ey, int *inside)   /* the topmost one there; inside: not at its edge */
{
    ctx_t c; ctx(&c);
    double near = SZ(6) / g_z;
    for (int i = SL->n - 1; i >= 0; i--) {
        const shape_t *s = &SL->s[i];
        look_t k; double x, y;
        if (s->hidden) continue;
        look(&c, s, &k);
        mat_t m = shape_mat(&k, 1, 0, 0), v = mat_inv(&m);
        mat_pt(&v, ex, ey, &x, &y);
        if (s->kind == S_LINE && k.geom == geo_find("line")) {
            int up = s->fliph != s->flipv;
            double x0 = 0, y0 = up ? k.h : 0, x1 = k.w, y1 = up ? 0 : k.h, dx = x1 - x0, dy = y1 - y0, n = dx * dx + dy * dy, t = n > 0 ? ((x - x0) * dx + (y - y0) * dy) / n : 0;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            if (hypot(x - x0 - t * dx, y - y0 - t * dy) > near + k.pen.w / 2.0) continue;
            *inside = 0;
            return i;
        }
        if (x < -near / 2 || y < -near / 2 || x > k.w + near / 2 || y > k.h + near / 2) continue;
        int in = x > near && y > near && x < k.w - near && y < k.h - near;
        /* a big frame without a colour, or an empty place, does not hide what lies in it */
        if (s->kind == S_SHAPE && k.fill.kind < 2 && body_empty(&s->tx) && in && !s->ph) continue;
        *inside = in;
        return i;
    }
    return -1;
}
static int cell_at(const shape_t *s, double ex, double ey)
{
    const table_t *t = s->tb;
    int r = 0, c = 0;
    double x = ex - s->x, y = ey - s->y;
    while (c + 1 < t->nc && x > t->cw[c]) x -= t->cw[c++];
    while (r + 1 < t->nr && y > t->rh[r]) y -= t->rh[r++];
    for (int i = 0; i <= r; i++) for (int j = 0; j <= c; j++) { const tcell_t *q = &t->c[i * t->nc + j]; if (!q->skip && i + q->rows > r && j + q->span > c) { if (i != r || j != c) return i * t->nc + j; } }
    return r * t->nc + c;
}
static pos_t pos_under(const tgt_t *t, double z, double ox, double oy)       /* in the text, under the pointer */
{
    lay_t l; double x, y;
    mat_t m = shape_mat(&t->k, z, ox, oy), q = text_mat(&t->k, &m), v = mat_inv(&q);
    pos_t r = { 0, 0 };
    if (!t->v.tx.np) return r;
    mat_pt(&v, U.mx, U.my, &x, &y);
    lay_text(&t->c, &t->v, &t->k, &l);
    r = lay_pos(&t->c, &t->v, &t->k, &l, x, y);
    lay_free(&l);
    return r;
}
static void caret(const view_t *v, const tgt_t *t, double z, double ox, double oy, int on, int text)
{
    out_t o; memset(&o, 0, sizeof o);
    lay_t l; double x, y, h, x0, y0, x1, y1;
    pos_t a, b;
    o.v = *v; o.z = z;
    mat_t m = shape_mat(&t->k, z, ox, oy), q = text_mat(&t->k, &m);
    sel_get(&a, &b);
    if (text || !same(a, b)) paint_text(&o, &t->c, &t->v, &t->k, &m, same(a, b) ? 0 : &a, &b, 0xB4CDF8);
    if (!on || !same(a, b)) return;
    lay_text(&t->c, &t->v, &t->k, &l);
    lay_caret(&t->c, &t->v, &t->k, &l, g_c, &x, &y, &h);
    if (!l.n) { x = t->k.ins[0]; y = t->k.ins[1]; h = 250000; }
    lay_free(&l);
    mat_pt(&q, x, y, &x0, &y0); mat_pt(&q, x, y + h, &x1, &y1);
    cf_t f; pf_t p;
    uint32_t col = T.text;
    if (g_ed != E_NOTES && now_text(&f, &p)) col = see(&f.col);
    v_line(v, x0, y0, x1, y1, SZ(2) > 1 ? 1.6 * ui_sc / 100 : 1.2, col);
}

/* what the mouse is doing on the slide */
enum { M_NONE, M_TEXT, M_PRESS, M_MOVE, M_SIZE, M_TURN, M_BAND, M_DRAW, M_COL };
static struct { int m, h, shape, cell, inside, moved, was, col; double x, y, ox, oy; int bx, by, bw, bh, rot, fh, fv; shape_t *keep; int n; double gx, gy; double b[4]; } Q;
static void q_free(void) { for (int i = 0; i < Q.n; i++) shape_clear(&Q.keep[i]); free(Q.keep); Q.keep = 0; Q.n = 0; }
static void q_keep(void)                                  /* how it all stood when it began */
{
    q_free();
    if (!(Q.keep = calloc((size_t)SL->n, sizeof(shape_t)))) return;
    for (Q.n = 0; Q.n < SL->n; Q.n++) { shape_copy(&Q.keep[Q.n], &SL->s[Q.n]); own_place(&Q.keep[Q.n]); }
}
static double snap1(double v, const double *to, int n, double near, double *line)      /* how far to go */
{
    double best = near, d = 0;
    for (int i = 0; i < n; i++) if (fabs(to[i] - v) < best) { best = fabs(to[i] - v); d = to[i] - v; *line = to[i]; }
    return d;
}
static int guides(double *xs, double *ys, int except_sel)
{
    int n = 0;
    ctx_t c; ctx(&c);
    xs[n] = 0; ys[n++] = 0; xs[n] = D->w / 2.0; ys[n++] = D->h / 2.0; xs[n] = D->w; ys[n++] = D->h;
    for (int i = 0; i < SL->n && n + 3 < 90; i++) { look_t k; double b[4]; if ((except_sel && SL->s[i].sel) || SL->s[i].hidden) continue; look(&c, &SL->s[i], &k); bounds(&SL->s[i], &k, b); xs[n] = b[0]; ys[n++] = b[1]; xs[n] = (b[0] + b[2]) / 2; ys[n++] = (b[1] + b[3]) / 2; xs[n] = b[2]; ys[n++] = b[3]; }
    return n;
}
static void do_move(double dx, double dy, int m)
{
    double xs[96], ys[96], near = SZ(6) / g_z;
    Q.gx = Q.gy = -1e18;
    if (m & HV_MOD_SHIFT) { if (fabs(dx) > fabs(dy)) dy = 0; else dx = 0; }
    if (!(m & HV_MOD_ALT)) {
        int n = guides(xs, ys, 1);
        double bx = 0, by = 0, lx = -1e18, ly = -1e18, best = near, bestY = near;
        for (int i = 0; i < 3; i++) {
            double vx = (i == 0 ? Q.b[0] : i == 1 ? (Q.b[0] + Q.b[2]) / 2 : Q.b[2]) + dx, vy = (i == 0 ? Q.b[1] : i == 1 ? (Q.b[1] + Q.b[3]) / 2 : Q.b[3]) + dy, l = -1e18, d = snap1(vx, xs, n, best, &l);
            if (l > -1e17 && fabs(d) < best) { best = fabs(d) + 1e-6; bx = d; lx = l; }
            l = -1e18; d = snap1(vy, ys, n, bestY, &l);
            if (l > -1e17 && fabs(d) < bestY) { bestY = fabs(d) + 1e-6; by = d; ly = l; }
        }
        dx += bx; dy += by; Q.gx = lx; Q.gy = ly;
    }
    for (int i = 0; i < SL->n && i < Q.n; i++) if (SL->s[i].sel) { shape_t *s = &SL->s[i]; own_place(s); s->x = Q.keep[i].x + (int)dx; s->y = Q.keep[i].y + (int)dy; s->dirty |= D_GEOM; }
    SL->rev = next_rev();
}
static void do_size(double ex, double ey, int m)
{
    shape_t *s = &SL->s[Q.shape];
    const shape_t *o = &Q.keep[Q.shape];
    double xs[96], ys[96], near = SZ(6) / g_z, l;
    int n = (m & HV_MOD_ALT) || o->rot ? 0 : guides(xs, ys, 1);
    Q.gx = Q.gy = -1e18;
    if (n && Q.h != 1 && Q.h != 5) { l = -1e18; ex += snap1(ex, xs, n, near, &l); Q.gx = l; }
    if (n && Q.h != 3 && Q.h != 7) { l = -1e18; ey += snap1(ey, ys, n, near, &l); Q.gy = l; }
    own_place(s);
    if (s->kind == S_LINE && !o->rot) {                    /* one end moves, the other stays */
        double fx = o->x + (o->fliph ? 0 : o->w), fy = o->y + (o->flipv ? 0 : o->h), sx = o->x + (o->fliph ? o->w : 0), sy = o->y + (o->flipv ? o->h : 0);
        double ax = Q.h == 0 ? fx : sx, ay = Q.h == 0 ? fy : sy;
        if (m & HV_MOD_SHIFT) { double a = atan2(ey - ay, ex - ax), r = hypot(ex - ax, ey - ay); a = floor(a / (M_PI / 12) + .5) * (M_PI / 12); ex = ax + r * cos(a); ey = ay + r * sin(a); }
        if (Q.h == 0) { sx = ex; sy = ey; } else { fx = ex; fy = ey; }
        s->x = (int)fmin(sx, fx); s->y = (int)fmin(sy, fy); s->w = (int)fabs(fx - sx); s->h = (int)fabs(fy - sy); s->fliph = fx < sx; s->flipv = fy < sy;
    } else {
        double a = -o->rot / 60000.0 * M_PI / 180, cx = o->x + o->w / 2.0, cy = o->y + o->h / 2.0, px = (ex - cx) * cos(a) - (ey - cy) * sin(a), py = (ex - cx) * sin(a) + (ey - cy) * cos(a);
        double L = -o->w / 2.0, R = -L, To = -o->h / 2.0, B = -To, min = 60000;
        int h = Q.h, keep = (s->kind == S_PIC || s->kind == S_GROUP) ? !(m & HV_MOD_SHIFT) : (m & HV_MOD_SHIFT) != 0;
        if (h == 0 || h == 6 || h == 7) L = fmin(px, R - min);
        if (h == 2 || h == 3 || h == 4) R = fmax(px, L + min);
        if (h <= 2) To = fmin(py, B - min);
        if (h >= 4 && h <= 6) B = fmax(py, To + min);
        if (keep && !(h & 1) && o->w > 0 && o->h > 0) { double k = fmax((R - L) / o->w, (B - To) / o->h); if (h == 0 || h == 6) L = R - o->w * k; else R = L + o->w * k; if (h <= 2) To = B - o->h * k; else B = To + o->h * k; Q.gx = Q.gy = -1e18; }
        double nx = (L + R) / 2, ny = (To + B) / 2;
        s->w = (int)(R - L); s->h = (int)(B - To);
        s->x = (int)(cx + nx * cos(-a) - ny * sin(-a) - s->w / 2.0); s->y = (int)(cy + nx * sin(-a) + ny * cos(-a) - s->h / 2.0);
        if (s->tb && o->tb && o->w > 0 && o->h > 0) { for (int i = 0; i < s->tb->nc; i++) s->tb->cw[i] = (int)((double)o->tb->cw[i] * s->w / o->w); for (int i = 0; i < s->tb->nr; i++) s->tb->rh[i] = (int)((double)o->tb->rh[i] * s->h / o->h); s->tb->changed = 1; s->dirty |= D_TEXT; }
        refit(SL, s);
    }
    s->dirty |= D_GEOM;
    SL->rev = next_rev();
}
static void do_turn(double ex, double ey, int m)
{
    shape_t *s = &SL->s[Q.shape];
    const shape_t *o = &Q.keep[Q.shape];
    double a = atan2(ex - (o->x + o->w / 2.0), -(ey - (o->y + o->h / 2.0))) * 180 / M_PI, st = m & HV_MOD_ALT ? 1 : 15;
    if (st == 15 && !(m & HV_MOD_SHIFT)) { double r = floor(a / 45 + .5) * 45; a = fabs(a - r) < 4 ? r : floor(a + .5); } else a = floor(a / st + .5) * st;
    if (a < 0) a += 360;
    own_place(s);
    s->rot = (int)(a * 60000) % 21600000; s->dirty |= D_GEOM;
    SL->rev = next_rev();
}
static int col_edge(double ex, double ey, int *shape)     /* a line between two columns of the selected table */
{
    int i = g_ed == E_CELL ? g_sh : first_sel();
    if (i < 0 || !SL->s[i].tb) return -1;
    const shape_t *s = &SL->s[i];
    double x = s->x, near = SZ(4) / g_z;
    if (ey < s->y || ey > s->y + s->h) return -1;
    *shape = i;
    for (int c = 0; c + 1 < s->tb->nc; c++) { x += s->tb->cw[c]; if (fabs(ex - x) < near) return c; }
    return -1;
}
static void mouse(const view_t *v, int on)
{
    double ex = (U.mx - g_ox) / g_z, ey = (U.my - g_oy) / g_z, hx[9], hy[9];
    int m = hv_mods(), ptr = HV_PTR_ARROW, over = -1, one = first_sel(), ts = -1;
    ctx_t c; look_t k;
    ctx(&c);
    (void)v;
    if (nsel() == 1 && !Q.m && on && !g_draw) {
        look(&c, &SL->s[one], &k);
        int have = handles(&SL->s[one], &k, hx, hy);
        for (int i = 8; i >= 0; i--) if (have >> i & 1 && hypot(U.mx - hx[i], U.my - hy[i]) <= SZ(8)) { over = i; break; }
        if (over >= 0) { static const uint8_t p[4] = { HV_PTR_NWSE, HV_PTR_NS, HV_PTR_NESW, HV_PTR_EW }; int d = over + (k.rot + 1350000) / 2700000; ptr = over == 8 ? HV_PTR_ARROW : SL->s[one].kind == S_LINE ? HV_PTR_ARROW : p[d % 4]; ui_hint = over == 8 ? "Turn it" : 0; }
    }
    int col = on && !Q.m && over < 0 && !g_draw ? col_edge(ex, ey, &ts) : -1;
    if (col >= 0) ptr = HV_PTR_EW;
    if (on && over < 0 && col < 0 && !Q.m && !g_draw) { int in = 0, i = hit_shape(ex, ey, &in); if (i >= 0 && in && (SL->s[i].kind == S_TABLE || (SL->s[i].kind == S_SHAPE && (!body_empty(&SL->s[i].tx) || SL->s[i].ph || (g_ed == E_SHAPE && g_sh == i))))) ptr = HV_PTR_TEXT; }
    if (on && (U.pressed || U.right)) {
        int in = 0, i = hit_shape(ex, ey, &in);
        g_slides = 0; g_acted = hv_ms();
        Q.x = ex; Q.y = ey; Q.moved = 0; Q.inside = in; Q.shape = i; Q.was = 0;
        if (g_ed == E_NOTES) ed_end();
        if (g_draw && U.pressed) { Q.m = M_DRAW; ed_end(); }
        else if (U.pressed && over >= 0) { Q.m = over == 8 ? M_TURN : M_SIZE; Q.h = over; Q.shape = one; ed_end(); q_keep(); }
        else if (U.pressed && col >= 0) { Q.m = M_COL; Q.col = col; Q.shape = ts; q_keep(); }
        else if (i < 0) { if (!(m & HV_MOD_SHIFT)) leave(); else ed_end(); if (U.pressed) Q.m = M_BAND; }
        else if ((m & (HV_MOD_SHIFT | HV_MOD_CTRL)) && !g_ed && U.pressed) { SL->s[i].sel ^= 1; Q.m = M_NONE; }
        else if (g_ed && g_sh == i && in) {                 /* in the text that is being edited */
            if (g_ed == E_CELL) { int n = cell_at(&SL->s[i], ex, ey); if (n != g_cell) ed_shape(i, n, 0); }
            tgt_t t; tgt(&t);
            pos_t p = pos_under(&t, g_z, g_ox, g_oy), x, y;
            sel_get(&x, &y);
            if (U.right && !before(p, x) && !before(y, p) && !same(x, y)) return;
            if (U.dbl) { g_c = p; word_at(ed_body()); }
            else { go(p, m & HV_MOD_SHIFT); if (U.pressed) Q.m = M_TEXT; }
        } else {
            Q.was = SL->s[i].sel;
            if (!SL->s[i].sel || g_ed) { ed_end(); if (!Q.was) sel_one(i); }
            if (U.pressed && U.dbl) { if (SL->s[i].kind == S_GROUP) return; ed_shape(i, SL->s[i].tb ? cell_at(&SL->s[i], ex, ey) : 0, 0); if (g_ed) { tgt_t t; tgt(&t); g_c = g_a = pos_under(&t, g_z, g_ox, g_oy); word_at(ed_body()); } }
            else if (U.pressed) { Q.m = M_PRESS; q_keep(); sel_bounds(Q.b); }
        }
        if (U.right) { g_act = A_CONTEXT; Q.m = M_NONE; }
    }
    if (!Q.m) { hv_pointer(!on ? HV_PTR_ARROW : ptr); return; }
    if (Q.m == M_TEXT) {
        tgt_t t;
        if (tgt(&t)) g_c = pos_under(&t, g_z, g_ox, g_oy);
        hv_pointer(HV_PTR_TEXT);
    }
    if (!Q.moved && Q.m != M_TEXT && hypot(ex - Q.x, ey - Q.y) * g_z > SZ(4)) {
        Q.moved = 1;
        if (Q.m == M_PRESS) Q.m = M_MOVE;
        if (Q.m == M_MOVE || Q.m == M_SIZE || Q.m == M_TURN || Q.m == M_COL) slide_edit(D, 0);
    }
    if (Q.moved) {
        if (Q.m == M_MOVE) do_move(ex - Q.x, ey - Q.y, m);
        if (Q.m == M_SIZE) do_size(ex, ey, m);
        if (Q.m == M_TURN) do_turn(ex, ey, m);
        if (Q.m == M_COL && Q.keep) {
            shape_t *s = &SL->s[Q.shape]; const table_t *o = Q.keep[Q.shape].tb;
            int d = (int)(ex - Q.x), a = o->cw[Q.col], b = o->cw[Q.col + 1];
            if (d < 100000 - a) d = 100000 - a;
            if (d > b - 100000) d = b - 100000;
            s->tb->cw[Q.col] = a + d; s->tb->cw[Q.col + 1] = b - d; s->tb->changed = 1; s->dirty |= D_TEXT;
            if (!U.down) refit(SL, s);
            SL->rev = next_rev();
        }
    }
    if (!U.down) {
        int was = Q.m;
        Q.m = M_NONE; Q.gx = Q.gy = -1e18;
        if (was == M_PRESS && Q.shape >= 0) {               /* a click, not a drag */
            const shape_t *s = &SL->s[Q.shape];
            if (nsel() > 1) sel_one(Q.shape);
            else if (Q.inside && (s->kind == S_TABLE || (s->kind == S_SHAPE && (!body_empty(&s->tx) || (s->ph && s->ph != PH_PIC))))) { ed_shape(Q.shape, s->tb ? cell_at(s, ex, ey) : 0, 0); tgt_t t; if (tgt(&t)) go(pos_under(&t, g_z, g_ox, g_oy), 0); }
            else if (s->ph == PH_PIC && s->kind == S_SHAPE && Q.inside) g_act = A_PICTURE;
        }
        if (was == M_BAND && Q.moved) {
            double x0 = fmin(ex, Q.x), y0 = fmin(ey, Q.y), x1 = fmax(ex, Q.x), y1 = fmax(ey, Q.y);
            for (int i = 0; i < SL->n; i++) { double b[4]; look(&c, &SL->s[i], &k); bounds(&SL->s[i], &k, b); if (!SL->s[i].hidden && b[0] >= x0 && b[1] >= y0 && b[2] <= x1 && b[3] <= y1) SL->s[i].sel = 1; }
        }
        if (was == M_DRAW) {
            double x0 = fmin(ex, Q.x), y0 = fmin(ey, Q.y), w = fabs(ex - Q.x), h = fabs(ey - Q.y);
            int d = g_draw, ln = d == DR_LINE || d == DR_ARROW;
            if (!Q.moved) { w = d == DR_TEXT ? D->w / 4.0 : ln ? D->w / 6.0 : D->w / 7.0; h = ln ? 0 : w * .75; if (d > DR_ARROW) { const char *g = GEO[d - DR_GEO]; if (!strncmp(g, "star", 4) || !strcmp(g, "ellipse") || !strcmp(g, "heart") || !strcmp(g, "sun") || !strcmp(g, "donut")) h = w; x0 -= w / 2; y0 -= h / 2; } }
            else if (m & HV_MOD_SHIFT) { if (!ln) { double q = fmax(w, h); if (ex < Q.x) x0 = Q.x - q; if (ey < Q.y) y0 = Q.y - q; w = h = q; } else if (w > 2 * h) h = 0; else if (h > 2 * w) w = 0; else w = h = fmax(w, h); }
            g_draw = DR_NONE;
            add_drawn(d, (int)x0, (int)y0, (int)w, (int)h, ex < Q.x && Q.moved, ey < Q.y && Q.moved);
        }
        q_free();
    }
}
static void overlay(const view_t *v)                      /* what is selected, over the slide */
{
    ctx_t c; look_t k;
    double x[9], y[9];
    int n = nsel();
    ctx(&c);
    for (int i = 0; i < SL->n; i++) {
        const shape_t *s = &SL->s[i];
        if (!s->sel) continue;
        look(&c, s, &k);
        int have = handles(s, &k, x, y), ed = g_ed && g_ed != E_NOTES && g_sh == i;
        if (s->kind != S_LINE || k.rot) for (int j = 0; j < 8; j += 2) v_line(v, x[j], y[j], x[(j + 2) % 8], y[(j + 2) % 8], ed ? 1.6 : 1.1, T.accent);
        if (g_ed == E_CELL && ed) { look_t q; cell_look(&c, s, g_cell / s->tb->nc, g_cell % s->tb->nc, &q); v_frame(v, g_ox + (int)(q.x * g_z), g_oy + (int)(q.y * g_z), (int)(q.w * g_z) + 1, (int)(q.h * g_z) + 1, T.accent); }
        if (n > 1 || Q.m == M_MOVE) continue;
        if (have >> 8 & 1) { v_line(v, x[1], y[1], x[8], y[8], 1, T.accent); v_disc(v, x[8], y[8], SZ(5), T.accent); v_disc(v, x[8], y[8], SZ(5) - 1.4, 0xFFFFFF); }
        for (int j = 0; j < 8; j++) if (have >> j & 1) { v_disc(v, x[j], y[j], 4.6 * ui_sc / 100, T.accent); v_disc(v, x[j], y[j], 4.6 * ui_sc / 100 - 1.4, 0xFFFFFF); }
    }
    if (Q.m == M_MOVE || Q.m == M_SIZE) {
        if (Q.gx > -1e17) v_fill(v, g_ox + (int)(Q.gx * g_z), v->y0, 1, v->y1 - v->y0, 0xE0457B);
        if (Q.gy > -1e17) v_fill(v, v->x0, g_oy + (int)(Q.gy * g_z), v->x1 - v->x0, 1, 0xE0457B);
    }
    if (Q.m == M_BAND || Q.m == M_DRAW) {
        int x0 = g_ox + (int)(Q.x * g_z), y0 = g_oy + (int)(Q.y * g_z), x1 = U.mx, y1 = U.my;
        if (Q.m == M_DRAW && (g_draw == DR_LINE || g_draw == DR_ARROW)) v_line(v, x0, y0, x1, y1, 1.6, T.accent);
        else v_frame(v, x0 < x1 ? x0 : x1, y0 < y1 ? y0 : y1, abs(x1 - x0) + 1, abs(y1 - y0) + 1, T.accent);
    }
}

/* ── the list of slides ── */
typedef struct { uint32_t rev, looks, *px; int w, h, n; uint32_t used; } thumb_t;
static thumb_t *g_th; static int g_nth; static uint32_t g_frame;
static int g_busy;                                        /* some are still to be painted: come back soon */
static const thumb_t *thumb(int i, int w, int h, int *budget)
{
    const slide_t *s = D->s[i];
    thumb_t *old = 0;
    for (int k = 0; k < g_nth; k++) if (g_th[k].rev == s->rev && g_th[k].looks == D->looks && g_th[k].w == w) { g_th[k].used = g_frame; if (g_th[k].n == i + 1) return &g_th[k]; old = &g_th[k]; }
    if (*budget <= 0) { g_busy = 1; if (old) return old; for (int k = 0; k < g_nth; k++) if (g_th[k].n == i + 1 && g_th[k].w == w) return &g_th[k]; return 0; }
    --*budget;
    thumb_t *t = old;
    for (int k = 0; k < g_nth && !t; k++) if (g_th[k].used + 2 < g_frame) t = &g_th[k];
    if (!t) { thumb_t *q = realloc(g_th, sizeof *q * (size_t)(g_nth + 1)); if (!q) return 0; g_th = q; t = &q[g_nth++]; memset(t, 0, sizeof *t); }
    if (t->w != w || t->h != h || !t->px) { free(t->px); t->px = malloc((size_t)(w * h) * 4); }
    if (!t->px) { t->w = 0; return 0; }
    t->rev = s->rev; t->looks = D->looks; t->w = w; t->h = h; t->n = i + 1; t->used = g_frame;
    slide_mini(D, s, t->px, w, h, i + 1);
    return t;
}
static void side(int top, int bottom, int pw)
{
    static int sdrag, press = -1, py, moving;
    int sw = SZ(12), nw = SZ(26), w = pw - sw - nw - SZ(8), h = (int)((long long)w * D->h / D->w), step = h + SZ(12), area = bottom - top, budget = 2, drop = -1;
    view_t v = V; v.x0 = 0; v.x1 = pw - sw; v.y0 = top; v.y1 = bottom;
    int64_t tall = (int64_t)step * D->n + SZ(12);
    hv_fill(0, top, pw, area, T.panel);
    hv_fill(pw - 1, top, 1, area, T.border);
    int on = ui_over(0, top, pw - sw, area) && !sdrag;
    if (ui_over(0, top, pw, area) && U.wheel) g_ty -= U.wheel * step / 2;
    if (g_tshow) { int64_t y = (int64_t)step * D->cur; if (y < g_ty) g_ty = y; if (y + step + SZ(12) > g_ty + area) g_ty = y + step + SZ(12) - area; g_tshow = 0; }
    if (press >= 0 && U.down && abs(U.my - py) > SZ(6)) moving = 1;
    if (moving) { if (U.my < top + SZ(20)) g_ty -= SZ(16); if (U.my > bottom - SZ(20)) g_ty += SZ(16); }
    if (g_ty > tall - area) g_ty = tall - area;
    if (g_ty < 0) g_ty = 0;
    if (moving) { drop = (int)((U.my - top + g_ty - SZ(6) + step / 2) / step); if (drop < 0) drop = 0; if (drop > D->n) drop = D->n; }
    for (int i = 0; i < D->n; i++) {
        int y = top + SZ(10) + (int)(step * (int64_t)i - g_ty), x = nw;
        if (y + h + 4 < top || y - 4 > bottom) continue;
        const thumb_t *t = thumb(i, w, h, &budget);
        if (i == D->cur) v_fill(&v, x - SZ(3), y - SZ(3), w + 2 * SZ(3), h + 2 * SZ(3), g_slides ? T.accent : T.muted); else v_frame(&v, x - 1, y - 1, w + 2, h + 2, T.border);
        if (t && t->px && t->h == h) for (int j = 0; j < h; j++) { if (y + j < top || y + j >= bottom) continue; memcpy(V.px + (size_t)(y + j) * (size_t)V.w + x, t->px + (size_t)j * (size_t)w, (size_t)w * 4); }
        else v_fill(&v, x, y, w, h, 0xFFFFFF);
        if (D->s[i]->hidden) { for (int j = 0; j < h; j++) for (int q = 0; q < w; q++) v_blend(&v, x + q, y + j, T.panel, 150); v_line(&v, x + w * .35, y + h * .3, x + w * .65, y + h * .7, 2, T.danger); }
        char b[12]; snprintf(b, sizeof b, "%d", i + 1);
        if (y + hv_text_h(0) < bottom && y >= top) hv_text(nw - SZ(7) - hv_text_w(b, 0, 0), y, b, 0, 0, i == D->cur ? T.text : T.muted, T.panel);
        if (on && U.my >= y - SZ(6) && U.my < y + step - SZ(6)) {
            if (U.pressed || U.right) { if (g_ed == E_NOTES) ed_end(); go_slide(i); leave(); g_slides = 1; g_tshow = 0; }
            if (U.pressed) { press = i; py = U.my; moving = 0; }
            if (U.right) g_act = A_SLCONTEXT;
        }
    }
    if (moving && drop >= 0) v_fill(&v, nw - SZ(4), top + SZ(10) + (int)(step * (int64_t)drop - g_ty) - SZ(7), w + SZ(8), SZ(3), T.accent);
    if (press >= 0 && !U.down) {
        if (moving && drop != press && drop != press + 1 && press < D->n) {
            deck_mark(D, 0);
            slide_t *s = D->s[press];
            memmove(D->s + press, D->s + press + 1, sizeof *D->s * (size_t)(D->n - press - 1));
            int to = drop > press ? drop - 1 : drop;
            memmove(D->s + to + 1, D->s + to, sizeof *D->s * (size_t)(D->n - 1 - to));
            D->s[to] = s; D->cur = to;
        }
        press = -1; moving = 0;
    }
    ui_scroll(pw - sw - 1, top, area, tall, area, &g_ty, 0, &sdrag);
}
static void notes(int x, int y, int w, int h)
{
    static int drag;
    tgt_t t; lay_t l;
    view_t v = V; v.x0 = x; v.x1 = x + w; v.y0 = y + 1; v.y1 = y + h;
    hv_fill(x, y, w, h, T.panel); hv_fill(x, y, w, 1, T.border);
    g_nw = w - SZ(24);
    notes_load(); notes_tgt(&t);
    lay_text(&t.c, &t.v, &t.k, &l);
    double z = notes_z();
    int tall = (int)(l.tall * z) + SZ(16), on = ui_over(x, y, w, h);
    lay_free(&l);
    if (on && U.wheel) g_nsy -= U.wheel * SZ(30);
    if (on && U.pressed) { if (g_ed != E_NOTES) { leave(); g_ed = E_NOTES; } g_slides = 0; pos_t p = pos_under(&t, z, x + SZ(12), y + SZ(8) - g_nsy); go(p, hv_mods() & HV_MOD_SHIFT); drag = 1; if (U.dbl) { word_at(&g_nb); drag = 0; } g_acted = hv_ms(); }
    if (on && U.right && g_ed == E_NOTES) g_act = A_CONTEXT;
    if (drag && U.down) g_c = pos_under(&t, z, x + SZ(12), y + SZ(8) - g_nsy); else drag = 0;
    if (on) hv_pointer(HV_PTR_TEXT);
    if (g_ed == E_NOTES) {
        double cx, cy, ch;
        lay_text(&t.c, &t.v, &t.k, &l); lay_caret(&t.c, &t.v, &t.k, &l, g_c, &cx, &cy, &ch); lay_free(&l);
        int a = (int)(cy * z), b = (int)((cy + ch) * z);
        if (U.key >= 0 || drag) { if (a < g_nsy) g_nsy = a; if (b + SZ(16) > g_nsy + h) g_nsy = b + SZ(16) - h; }
    }
    if (g_nsy > tall - h) g_nsy = tall - h;
    if (g_nsy < 0) g_nsy = 0;
    if (g_ed == E_NOTES) caret(&v, &t, z, x + SZ(12), y + SZ(8) - g_nsy, (hv_ms() - g_acted) / 500 % 2 == 0, 1);
    else if (body_empty(&g_nb)) hv_text_max(x + SZ(12), y + SZ(8), "Notes for the speaker: they don't show in the presentation", 0, 0, T.muted, T.panel, w - SZ(24));
    else { out_t o; memset(&o, 0, sizeof o); o.v = v; o.z = z; mat_t m = shape_mat(&t.k, z, x + SZ(12), y + SZ(8) - g_nsy); paint_text(&o, &t.c, &t.v, &t.k, &m, 0, 0, 0); }
}
static void status_bar(int y)
{
    char b[80];
    int h = V.h - y, ty = y + (h - hv_text_h(0)) / 2, x = SZ(12), zx = V.w - SZ(126), by = y + (h - SZ(22)) / 2;
    hv_fill(0, y, V.w, h, T.panel); hv_fill(0, y, V.w, 1, T.border);
    snprintf(b, sizeof b, "Slide %d of %d%s", D->cur + 1, D->n, SL->hidden ? ", hidden" : "");
    hv_text(x, ty, b, 0, 0, T.muted, T.panel); x += hv_text_w(b, 0, 0) + SZ(22);
    const char *s = g_draw ? (g_draw == DR_TEXT ? "Click where the text begins, or drag a box. Esc: no box" : "Drag on the slide to draw it, or click. Esc: nothing") : ui_hint ? ui_hint : D->changed ? "Not saved yet" : g_path[0] ? "Saved" : "";
    hv_text_max(x, ty, s, 0, 0, ui_hint || g_draw ? T.text : T.muted, T.panel, zx - x - 8);
    for (int i = 0; i < 2; i++) {
        int bx = i ? V.w - SZ(32) : zx, o = ui_over(bx, by, SZ(24), SZ(22));
        if (o) hv_round(bx, by, SZ(24), SZ(22), SZ(5), T.raised);
        hv_fill(bx + SZ(7), by + SZ(11), SZ(10), 1, T.text);
        if (i) hv_fill(bx + SZ(12) - 1, by + SZ(6), 1, SZ(10), T.text);
        if (o && U.pressed) on_key(i ? '+' : '-', HV_MOD_CTRL);
    }
    if (g_zoom) snprintf(b, sizeof b, "%d%%", g_zoom); else strcpy(b, "Fits");
    if (ui_hit(zx + SZ(24), by, SZ(70), SZ(22))) g_zoom = 0;
    hv_text_center(zx + SZ(24), ty, SZ(70), b, 0, 0, T.text, T.panel);
}

int app_main(void)
{
    int xdrag = 0, ydrag = 0;
    char title[HV_PATH_MAX + 20], path[HV_PATH_MAX];
    if (!ui_frame(50)) return 0;
    if (!font_init()) { hv_message("Slides", "Its fonts are missing. Install Slides again from the App Library."); return 1; }
    D = deck_new(0, 1);
    if (!D || !D->n) { hv_message("Slides", "There is not enough memory. Close other apps and try again."); return 1; }
    g_slides = 1;
    g_kept = hv_ms();
    int opened = hv_opened_path(path, sizeof path);
    take_kept();
    if (opened) { if (!D->changed || may_leave()) open_path(path); }
    while (!g_quit) {
        int wait = g_busy ? 10 : g_ed ? 250 : 500;
        if (Q.m) wait = 15;
        g_busy = 0;
        if (!ui_frame(wait) || ui_closed) { ui_closed = 0; if (may_leave()) break; continue; }
        g_frame++;
        if (hv_opened_path(path, sizeof path) && may_leave()) open_path(path);
        snprintf(title, sizeof title, "%s%s - Slides", D->changed ? "*" : "", g_path[0] ? base_name(g_path) : "New presentation");
        hv_title(title);
        g_hast = now_text(&g_cf, &g_pf);
        if (U.key >= 0) on_key(U.key, hv_mods());
        if (g_quit) break;
        if (D->cur >= D->n) D->cur = D->n - 1;

        int bar = SZ(72), st = SZ(28), pw = V.w > SZ(700) ? SZ(196) : SZ(150), nh = g_notes && V.h > SZ(480) ? SZ(84) : 0, sw = SZ(12);
        view_t v = V;
        v.x0 = pw; v.x1 = V.w; v.y0 = bar; v.y1 = V.h - st - nh;
        int aw = v.x1 - v.x0, ah = v.y1 - v.y0, m = SZ(22);
        if (aw < 50 || ah < 50) { hv_clear(T.bg); continue; }
        double fit = fmin((double)(aw - 2 * m) / D->w, (double)(ah - 2 * m) / D->h);
        g_z = g_zoom ? g_zoom / 100.0 * ui_sc / 100 / 9525 : fit;
        int W = (int)(D->w * g_z), H = (int)(D->h * g_z), big = g_zoom && (W + 2 * m > aw || H + 2 * m > ah);
        if (big) { v.x1 -= sw; v.y1 -= sw; aw -= sw; ah -= sw; }
        int on = ui_over(v.x0, v.y0, aw, ah) && !xdrag && !ydrag;
        if (on && U.wheel) {
            if (hv_mods() & HV_MOD_CTRL) on_key(U.wheel > 0 ? '+' : '-', HV_MOD_CTRL);
            else if (big) g_sy -= U.wheel * SZ(50);
            else if (!Q.m) go_slide(D->cur - (U.wheel > 0 ? 1 : -1));
        }
        int64_t ax = W + 2 * m, ay = H + 2 * m;
        if (g_sx > ax - aw) g_sx = ax - aw;
        if (g_sy > ay - ah) g_sy = ay - ah;
        if (g_sx < 0) g_sx = 0;
        if (g_sy < 0) g_sy = 0;
        g_ox = ax <= aw ? v.x0 + (aw - W) / 2 : v.x0 + m - (int)g_sx;
        g_oy = ay <= ah ? v.y0 + (ah - H) / 2 : v.y0 + m - (int)g_sy;

        mouse(&v, on);
        g_hast = now_text(&g_cf, &g_pf);
        canvas(&v);
        overlay(&v);
        if (g_ed && g_ed != E_NOTES) { tgt_t t; if (tgt(&t)) caret(&v, &t, g_z, g_ox, g_oy, (hv_ms() - g_acted) / 500 % 2 == 0, g_ed == E_SHAPE); }
        if (big) { ui_scroll(v.x1, v.y0, ah, ay, ah, &g_sy, 0, &ydrag); ui_scroll(v.x0, v.y1, aw, ax, aw, &g_sx, 1, &xdrag); hv_fill(v.x1, v.y1, sw, sw, T.bg); }
        if (nh) notes(pw, V.h - st - nh, V.w - pw, nh);
        side(bar, V.h - st, pw);
        top_bar();
        status_bar(V.h - st);
        act();
        if (g_quit) break;
        if (g_hf) { g_hf = 0; ed_end(); if (!show_run(D, g_from)) { if (may_leave()) break; } g_tshow = 1; }
        if (D->changed && D->edits != g_kept_edits && hv_ms() - g_kept > 60000 && hv_ms() - g_acted > 1500 && !Q.m) keep_copy();
    }
    if (D) { D->changed = 0; kept_forget(); }
    hv_pointer(HV_PTR_ARROW);
    return 0;
}
#ifndef HOST
int main(void) { return app_main(); }
#endif

/* deck.c -- see deck.h: the presentation itself, undo, and what a shape
   looks like once the layout, the master and the theme are added up. */
#include "deck.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

uint32_t next_rev(void) { static uint32_t r; return ++r; }

/* ── what lives as long as the deck ── */
char *dk_str(deck_t *d, const char *s, size_t n)
{
    if (d->nstr == d->cstr) { int c = d->cstr ? d->cstr * 2 : 256; char **q = realloc(d->str, sizeof *q * (size_t)c); if (!q) return 0; d->str = q; d->cstr = c; }
    char *m = malloc(n + 1);
    if (!m) return 0;
    if (s) memcpy(m, s, n); else memset(m, 0, n);
    m[n] = 0;
    return d->str[d->nstr++] = m;
}
raw_t dk_raw(deck_t *d, const char *s, size_t n) { raw_t r = { dk_str(d, s, n), (int)n }; if (!r.s) r.n = 0; return r; }
int dk_cf(deck_t *d, const cf_t *f)
{
    for (int i = d->ncf - 1; i >= 0; i--) if (!memcmp(&d->cf[i], f, sizeof *f)) return i;
    if (d->ncf == d->ccf) { int c = d->ccf ? d->ccf * 2 : 64; cf_t *q = realloc(d->cf, sizeof *q * (size_t)c); if (!q || c > 65535) return 0; d->cf = q; d->ccf = c; }
    memcpy(&d->cf[d->ncf], f, sizeof *f);
    return d->ncf++;
}
col_t c_rgb(uint32_t rgb) { col_t c; memset(&c, 0, sizeof c); c.kind = 1; c.rgb = rgb & 0xFFFFFF; return c; }
col_t c_theme(int i) { col_t c; memset(&c, 0, sizeof c); c.kind = 2; c.idx = (uint8_t)i; return c; }

/* ── text ── */
int para_ins(para_t *p, int at, const ch_t *t, int n)
{
    if (n <= 0) return 1;
    if (p->n + n > p->cap) { int c = (p->n + n) * 3 / 2 + 8; ch_t *q = realloc(p->t, sizeof *q * (size_t)c); if (!q) return 0; p->t = q; p->cap = c; }
    memmove(p->t + at + n, p->t + at, sizeof *p->t * (size_t)(p->n - at));
    memcpy(p->t + at, t, sizeof *t * (size_t)n);
    p->n += n;
    return 1;
}
void para_del(para_t *p, int at, int n) { if (n <= 0) return; memmove(p->t + at, p->t + at + n, sizeof *p->t * (size_t)(p->n - at - n)); p->n -= n; }
void para_split(body_t *b, int k, int at)
{
    para_t *q = realloc(b->p, sizeof *q * (size_t)(b->np + 1));
    if (!q) return;
    b->p = q;
    memmove(q + k + 2, q + k + 1, sizeof *q * (size_t)(b->np - k - 1));
    b->np++;
    para_t *n = &q[k + 1], *o = &q[k];
    *n = *o; n->t = 0; n->n = n->cap = 0;
    para_ins(n, 0, o->t + at, o->n - at);
    if (at < o->n && at > 0) o->endf = o->t[at - 1].f;
    o->n = at;
}
void para_join(body_t *b, int k)
{
    para_t *o = &b->p[k], *n = o + 1;
    if (k + 1 >= b->np) return;
    if (!o->n) { pf_t f = o->pf; free(o->t); *o = *n; if (n->n) o->pf = f; }
    else { para_ins(o, o->n, n->t, n->n); o->endf = n->endf; free(n->t); }
    memmove(n, n + 1, sizeof *n * (size_t)(b->np - k - 2));
    b->np--;
}
void body_need(deck_t *d, shape_t *s)
{
    cf_t f;
    if (s->tx.np) return;
    memset(&f, 0, sizeof f);
    s->tx.p = calloc(1, sizeof(para_t));
    if (!s->tx.p) return;
    s->tx.np = 1; s->hastx = 1;
    s->tx.p[0].endf = (uint16_t)dk_cf(d, &f);
}
int body_empty(const body_t *b) { for (int i = 0; i < b->np; i++) if (b->p[i].n) return 0; return b->np < 2; }
void body_utf8(const body_t *b, sb_t *o)
{
    for (int k = 0; k < b->np; k++) {
        if (k) sb_putc(o, '\n');
        for (int i = 0; i < b->p[k].n; i++) { uint32_t c = b->p[k].t[i].c; if (c == BRK) sb_putc(o, '\n'); else if (c != FLDNUM && c != FLDTXT) sb_utf8(o, c); }
    }
}
void body_clear(body_t *b) { for (int i = 0; i < b->np; i++) free(b->p[i].t); free(b->p); b->p = 0; b->np = 0; }
void body_copy(body_t *to, const body_t *from)
{
    *to = *from;
    to->p = from->np ? calloc((size_t)from->np, sizeof(para_t)) : 0;
    if (!to->p) to->np = 0;
    for (int i = 0; i < to->np; i++) { to->p[i] = from->p[i]; to->p[i].t = 0; to->p[i].n = to->p[i].cap = 0; para_ins(&to->p[i], 0, from->p[i].t, from->p[i].n); }
}

/* ── shapes and slides ── */
void shape_copy(shape_t *to, const shape_t *from)
{
    *to = *from;
    body_copy(&to->tx, &from->tx);
    if (from->nkid) {
        to->kid = calloc((size_t)from->nkid, sizeof(shape_t));
        if (!to->kid) to->nkid = 0;
        for (int i = 0; i < to->nkid; i++) shape_copy(&to->kid[i], &from->kid[i]);
    }
    if (from->tb) {
        table_t *f = from->tb, *t = calloc(1, sizeof *t);
        to->tb = t;
        if (!t) return;
        *t = *f;
        t->cw = malloc(sizeof(int) * (size_t)(f->nc + 1)); t->rh = malloc(sizeof(int) * (size_t)(f->nr + 1)); t->c = calloc((size_t)(f->nc * f->nr + 1), sizeof(tcell_t));
        if (!t->cw || !t->rh || !t->c) { free(t->cw); free(t->rh); free(t->c); free(t); to->tb = 0; return; }
        memcpy(t->cw, f->cw, sizeof(int) * (size_t)f->nc); memcpy(t->rh, f->rh, sizeof(int) * (size_t)f->nr);
        for (int i = 0; i < f->nc * f->nr; i++) { t->c[i] = f->c[i]; body_copy(&t->c[i].tx, &f->c[i].tx); }
    }
}
void shape_clear(shape_t *s)
{
    body_clear(&s->tx);
    for (int i = 0; i < s->nkid; i++) shape_clear(&s->kid[i]);
    free(s->kid);
    if (s->tb) { for (int i = 0; i < s->tb->nc * s->tb->nr; i++) body_clear(&s->tb->c[i].tx); free(s->tb->c); free(s->tb->cw); free(s->tb->rh); free(s->tb); }
    memset(s, 0, sizeof *s);
}
static int max_id(const shape_t *s, int n) { int m = 1; for (int i = 0; i < n; i++) { int k = s[i].nkid ? max_id(s[i].kid, s[i].nkid) : 0; if (s[i].id > m) m = s[i].id; if (k > m) m = k; } return m; }
static void renumber(shape_t *s, int *id) { s->id = ++*id; for (int i = 0; i < s->nkid; i++) renumber(&s->kid[i], id); }
int fresh_id(const slide_t *s) { return max_id(s->s, s->n) + 1; }
shape_t *shape_add(slide_t *s, const shape_t *q)
{
    shape_t *n = realloc(s->s, sizeof *n * (size_t)(s->n + 1));
    if (!n) return 0;
    s->s = n;
    shape_copy(&n[s->n], q);
    int id = max_id(n, s->n);
    renumber(&n[s->n], &id);
    return &n[s->n++];
}
void shape_remove(slide_t *s, int i)
{
    shape_clear(&s->s[i]);
    memmove(s->s + i, s->s + i + 1, sizeof *s->s * (size_t)(s->n - i - 1));
    s->n--;
    s->dirty |= 2;                                       /* an animation may have been about it */
}
slide_t *slide_new(deck_t *d, int layout)
{
    slide_t *s = calloc(1, sizeof *s);
    if (!s) return 0;
    s->ref = 1; s->rev = next_rev(); s->layout = layout; s->dirty = 1; s->home = -1;
    slide_relayout(d, s, layout);
    return s;
}
slide_t *slide_copy(const slide_t *f)
{
    slide_t *s = malloc(sizeof *s);
    if (!s) return 0;
    *s = *f;
    s->ref = 1; s->rev = next_rev();
    s->s = f->n ? calloc((size_t)f->n, sizeof(shape_t)) : 0;
    if (!s->s) s->n = 0;
    for (int i = 0; i < s->n; i++) shape_copy(&s->s[i], &f->s[i]);
    s->notes = f->notes ? strdup(f->notes) : 0;
    return s;
}
void slide_drop(slide_t *s)
{
    if (!s || --s->ref > 0) return;
    for (int i = 0; i < s->n; i++) shape_clear(&s->s[i]);
    free(s->s); free(s->notes); free(s);
}
/* the places a layout has: those that hold something keep it, empty ones go, new ones come */
void slide_relayout(deck_t *d, slide_t *s, int layout)
{
    const layout_t *l = &d->l[layout];
    s->layout = layout; s->dirty |= 1; s->rev = next_rev();
    for (int i = s->n - 1; i >= 0; i--) if (s->s[i].ph && s->s[i].ph != PH_DATE && s->s[i].ph != PH_FOOT && s->s[i].ph != PH_NUM && s->s[i].kind == S_SHAPE && body_empty(&s->s[i].tx)) shape_remove(s, i);
    uint8_t *used = calloc((size_t)s->n + 1, 1);
    for (int i = 0; i < l->n && used; i++) {
        const shape_t *p = &l->s[i];
        if (!p->ph || p->ph == PH_DATE || p->ph == PH_FOOT || p->ph == PH_NUM) continue;
        int k = -1;
        for (int pass = 0; pass < 2 && k < 0; pass++) for (int j = 0; j < s->n && k < 0; j++) {      /* the same place, or one that takes the same */
            if (used[j] || !s->s[j].ph) continue;
            int a = s->s[j].ph, b = p->ph, bodies = (a == PH_BODY || a == PH_OBJ || a == PH_SUB || a == PH_PIC || a == PH_CHART) && (b == PH_BODY || b == PH_OBJ || b == PH_SUB);
            if (pass ? bodies : a == b && s->s[j].idx == p->idx) k = j;
            else if (a == PH_TITLE && b == PH_TITLE) k = j;
        }
        if (k >= 0) {
            shape_t *q = &s->s[k];
            used[k] = 1;
            if (q->ph != p->ph || q->idx != p->idx || q->ctr != p->ctr || (q->hasxf && q->kind == S_SHAPE)) {
                q->ph = p->ph; q->idx = p->idx; q->ctr = p->ctr; q->dirty |= D_GEOM;
                if (q->kind == S_SHAPE) q->hasxf = 0;
            }
            if (q->kind == S_SHAPE && q->tx.scale) { q->tx.scale = q->tx.reduce = 0; q->dirty |= D_TEXT; }
            continue;
        }
        shape_t n;
        memset(&n, 0, sizeof n);
        n.kind = S_SHAPE; n.ph = p->ph; n.idx = p->idx; n.ctr = p->ctr; n.dirty = D_NEW; n.img = n.home = -1; n.alpha = 100000; n.hastx = 1;
        strlcpy(n.name, p->name, sizeof n.name);
        uint8_t *u = realloc(used, (size_t)s->n + 2);
        if (!u || !shape_add(s, &n)) break;
        used = u; used[s->n - 1] = 1;
        body_need(d, &s->s[s->n - 1]);
    }
    free(used);
    s->dirty &= (uint8_t)~2;
}

/* ── the deck ── */
deck_t *deck_new(int design, int wide)
{
    char why[80];
    deck_t *d = calloc(1, sizeof *d);
    if (!d) return 0;
    d->design = design;
    design_parts(&d->z, design, wide ? 12192000 : 9144000, 6858000, 1);
    if (!pptx_load(d, why, sizeof why)) { deck_free(d); return 0; }
    d->design = design;
    slide_t *s = slide_new(d, 0);
    if (s) { d->s = malloc(sizeof *d->s); if (d->s) { d->s[0] = s; d->n = 1; } }
    return d;
}
static void state_free(state_t *u) { for (int i = 0; i < u->n; i++) slide_drop(u->s[i]); free(u->s); memset(u, 0, sizeof *u); }
void deck_free(deck_t *d)
{
    if (!d) return;
    for (int i = 0; i < d->nun; i++) state_free(&d->un[i]);
    for (int i = 0; i < d->n; i++) slide_drop(d->s[i]);
    for (int i = 0; i < d->nm; i++) for (int k = 0; k < d->m[i].n; k++) shape_clear(&d->m[i].s[k]);
    for (int i = 0; i < d->nl; i++) for (int k = 0; k < d->l[i].n; k++) shape_clear(&d->l[i].s[k]);
    for (int i = 0; i < d->nm; i++) free(d->m[i].s);
    for (int i = 0; i < d->nl; i++) free(d->l[i].s);
    for (int i = 0; i < d->nim; i++) { free(d->im[i].data); if (d->im[i].im) hv_image_free(d->im[i].im); if (d->im[i].small) hv_image_free(d->im[i].small); }
    for (int i = 0; i < d->nstr; i++) free(d->str[i]);
    for (int i = 0; i < d->nhome; i++) free(d->home[i].r);
    free(d->home); free(d->s); free(d->t); free(d->m); free(d->l); free(d->cf); free(d->im); free(d->str);
    zip_close(&d->z);
    free(d);
}
void deck_mark(deck_t *d, int what)
{
    d->changed = 1; d->edits++;
    if (what && d->cun && d->cun == d->nun && d->un[d->cun - 1].what == what && d->un[d->cun - 1].cur == d->cur) return;
    while (d->nun > d->cun) state_free(&d->un[--d->nun]);
    if (d->nun == 100) { state_free(&d->un[0]); memmove(d->un, d->un + 1, sizeof d->un[0] * 99); d->nun = d->cun = 99; }
    state_t *u = &d->un[d->nun];
    memset(u, 0, sizeof *u);
    if (!(u->s = malloc(sizeof *u->s * (size_t)(d->n + 1)))) return;
    for (int i = 0; i < d->n; i++) { u->s[i] = d->s[i]; d->s[i]->ref++; }
    u->n = d->n; u->cur = d->cur; u->design = d->design; u->what = (char)what;
    d->cun = ++d->nun;
}
slide_t *slide_edit(deck_t *d, int what)
{
    deck_mark(d, what);
    slide_t *s = d->s[d->cur];
    if (s->ref > 1) {
        slide_t *n = slide_copy(s);
        if (!n) return s;                                 /* no memory: then without undo */
        slide_drop(s);
        d->s[d->cur] = s = n;
    }
    s->rev = next_rev(); s->dirty |= 1;
    return s;
}
static void swap(deck_t *d, state_t *u)
{
    state_t t = { d->s, d->n, d->cur, d->design, 0 };
    d->s = u->s; d->n = u->n; d->cur = u->cur;
    if (u->design != d->design) deck_design(d, u->design);
    *u = t;
    d->changed = 1; d->edits++;
}
int deck_undo(deck_t *d) { if (!d->cun) return 0; swap(d, &d->un[--d->cun]); return 1; }
int deck_redo(deck_t *d) { if (d->cun >= d->nun) return 0; swap(d, &d->un[d->cun++]); return 1; }
void slide_put(deck_t *d, int at, slide_t *s)
{
    slide_t **q = s ? realloc(d->s, sizeof *q * (size_t)(d->n + 1)) : 0;
    if (!q) return;
    d->s = q;
    memmove(q + at + 1, q + at, sizeof *q * (size_t)(d->n - at));
    q[at] = s; d->n++;
}
void slide_take(deck_t *d, int at)
{
    slide_drop(d->s[at]);
    memmove(d->s + at, d->s + at + 1, sizeof *d->s * (size_t)(d->n - at - 1));
    d->n--;
    if (d->cur >= d->n) d->cur = d->n - 1;
    if (d->cur < 0) d->cur = 0;
}

/* ── colours ── */
static double lin(double v) { return v <= .04045 ? v / 12.92 : pow((v + .055) / 1.055, 2.4); }
static double unlin(double v) { return v <= .0031308 ? v * 12.92 : 1.055 * pow(v, 1 / 2.4) - .055; }
static double clamp01(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static void to_hsl(const double *c, double *h)
{
    double mx = fmax(c[0], fmax(c[1], c[2])), mn = fmin(c[0], fmin(c[1], c[2])), d = mx - mn;
    h[2] = (mx + mn) / 2; h[0] = h[1] = 0;
    if (d < 1e-9) return;
    h[1] = h[2] > .5 ? d / (2 - mx - mn) : d / (mx + mn);
    h[0] = mx == c[0] ? (c[1] - c[2]) / d + (c[1] < c[2] ? 6 : 0) : mx == c[1] ? (c[2] - c[0]) / d + 2 : (c[0] - c[1]) / d + 4;
    h[0] /= 6;
}
static double hue(double p, double q, double t) { if (t < 0) t += 1; if (t > 1) t -= 1; return t < 1 / 6. ? p + (q - p) * 6 * t : t < .5 ? q : t < 2 / 3. ? p + (q - p) * (2 / 3. - t) * 6 : p; }
static void from_hsl(const double *h, double *c)
{
    double q = h[2] < .5 ? h[2] * (1 + h[1]) : h[2] + h[1] - h[2] * h[1], p = 2 * h[2] - q;
    if (h[1] < 1e-9) { c[0] = c[1] = c[2] = h[2]; return; }
    c[0] = hue(p, q, h[0] + 1 / 3.); c[1] = hue(p, q, h[0]); c[2] = hue(p, q, h[0] - 1 / 3.);
}
uint32_t col_rgb(const ctx_t *x, const col_t *q, uint32_t ph)
{
    uint32_t rgb = q->rgb;
    double a = 1, c[3], h[3];
    if (!q->kind) return ph;
    if (q->kind == 2) {
        int i = q->idx;
        if (i == C_PH) { rgb = ph; a = (ph >> 24) / 255.0; }
        else {
            if (i >= C_BG1 && i <= C_TX2) i = x->m->map[i - C_BG1];
            rgb = x->t->c[i < 12 ? i : 0].rgb;
        }
    }
    if (!q->nmod) return (uint32_t)(a * 255 + .5) << 24 | (rgb & 0xFFFFFF);
    for (int i = 0; i < 3; i++) c[i] = (rgb >> (16 - 8 * i) & 255) / 255.0;
    for (int k = 0; k < q->nmod; k++) {
        double v = q->v[k] / 100000.0;
        switch (q->op[k]) {
        case M_ALPHA: a *= v; break;
        case M_TINT: for (int i = 0; i < 3; i++) c[i] = unlin(clamp01(lin(c[i]) * v + 1 - v)); break;
        case M_SHADE: for (int i = 0; i < 3; i++) c[i] = unlin(clamp01(lin(c[i]) * v)); break;
        default:
            to_hsl(c, h);
            if (q->op[k] == M_LUMMOD) h[2] = clamp01(h[2] * v); else if (q->op[k] == M_LUMOFF) h[2] = clamp01(h[2] + v);
            else if (q->op[k] == M_SATMOD) h[1] = clamp01(h[1] * v); else h[1] = clamp01(h[1] + v);
            from_hsl(h, c);
        }
    }
    uint32_t r = (uint32_t)(clamp01(a) * 255 + .5);
    for (int i = 0; i < 3; i++) r = r << 8 | (uint32_t)(clamp01(c[i]) * 255 + .5);
    return r;
}
static void col_sub(col_t *c, const col_t *ph)            /* the theme's "colour of this shape" becomes that colour */
{
    if (c->kind != 2 || c->idx != C_PH || !ph->kind) return;
    col_t r = *ph;
    for (int i = 0; i < c->nmod && r.nmod < 5; i++) { r.op[r.nmod] = c->op[i]; r.v[r.nmod++] = c->v[i]; }
    *c = r;
}

/* ── what it all adds up to ── */
void cf_add(cf_t *t, const cf_t *f)
{
    if (f->set & F_B) t->bold = f->bold;
    if (f->set & F_I) t->italic = f->italic;
    if (f->set & F_U) t->under = f->under;
    if (f->set & F_S) t->strike = f->strike;
    if (f->set & F_SIZE) t->size = f->size;
    if (f->set & F_COL) t->col = f->col;
    if (f->set & F_FONT) t->font = f->font;
    if (f->set & F_VERT) t->vert = f->vert;
    if (f->set & F_CAPS) t->caps = f->caps;
    if (f->link) t->link = 1;
    t->set |= f->set;
}
void pf_add(pf_t *t, const pf_t *f)
{
    if (f->set & P_ALIGN) t->align = f->align;
    if (f->set & P_LEFT) t->left = f->left;
    if (f->set & P_IND) t->ind = f->ind;
    if (f->set & P_LINE) t->line = f->line;
    if (f->set & P_BEF) t->bef = f->bef;
    if (f->set & P_AFT) t->aft = f->aft;
    if (f->set & P_BU) { t->bu = f->bu; t->num = f->num; t->start = f->start; t->buch = f->buch; }
    if (f->set & P_BUCOL) t->bucol = f->bucol;
    if (f->set & P_BUSZ) t->busz = f->busz;
    if (f->set & P_BUFONT) t->bufont = f->bufont;
    t->set |= f->set;
}
void ctx_make(ctx_t *c, deck_t *d, int layout, int number)
{
    c->d = d; c->layout = layout; c->number = number;
    c->m = &d->m[d->l[layout].master]; c->t = &d->t[c->m->theme];
}
static int same_kind(int a, int b)
{
#define BODY(k) (k == PH_BODY || k == PH_OBJ || k == PH_SUB || k == PH_PIC || k == PH_CHART)
    return a == b || (BODY(a) && BODY(b));
}
const shape_t *ph_find(const shape_t *s, int n, const shape_t *q)
{
    if (!q->ph) return 0;
    for (int i = 0; i < n; i++) if (s[i].ph && s[i].idx == q->idx && same_kind(s[i].ph, q->ph)) return &s[i];
    for (int i = 0; i < n; i++) if (s[i].ph == q->ph) return &s[i];
    return 0;
}
static const shape_t *ph_master(const master_t *m, const shape_t *q)
{
    for (int i = 0; i < m->n; i++) if (m->s[i].ph && same_kind(m->s[i].ph, q->ph)) return &m->s[i];
    return 0;
}
static void body_add(look_t *o, const body_t *b)
{
    if (b->set & B_ANCHOR) o->anchor = b->anchor;
    if (b->set & B_WRAP) o->wrap = b->wrap;
    if (b->set & B_FIT) o->fit = b->fit;
    if (b->set & B_VERT) o->vert = b->vert;
    if (b->set & B_ACTR) o->actr = b->actr;
    if (b->set & B_COLS) o->cols = b->cols;
    for (int i = 0; i < 4; i++) if (b->set & B_INSL << i) o->ins[i] = b->ins[i];
}
static void lvls_add(look_t *o, const lvl_t *l) { if (l) for (int i = 0; i < 9; i++) { pf_add(&o->l[i].pf, &l[i].pf); cf_add(&o->l[i].cf, &l[i].cf); } }
/* where a shape's text may stand: how much of the width and height stays
   free on the left, top, right and bottom, in 1/1000. In the order of GEO */
static const uint16_t ROOM[][4] = { { 0 }, { 40, 40, 40, 40 }, { 146, 146, 146, 146 }, { 250, 500, 250, 0 }, { 83, 583, 417, 83 }, { 250, 250, 250, 250 }, { 140, 140, 140, 140 }, { 150, 167, 150, 0 }, { 190, 190, 190, 0 }, { 160, 160, 160, 160 }, { 146, 146, 146, 146 },
    { 380, 380, 380, 380 }, { 310, 380, 310, 240 }, { 220, 250, 220, 250 }, { 0, 250, 125, 250 }, { 125, 250, 0, 250 }, { 250, 125, 250, 0 }, { 250, 0, 250, 125 }, { 125, 250, 125, 250 }, { 250, 125, 250, 125 }, { 250, 0, 250, 0 }, { 0, 0, 180, 0 },
    { 0 }, { 40, 40, 40, 40 }, { 146, 146, 146, 146 }, { 140, 150, 140, 200 }, { 167, 250, 167, 333 }, { 0 }, { 146, 146, 146, 146 }, { 0, 250, 0, 250 }, { 0 }, { 0 }, { 30, 40, 30, 0 }, { 330, 350, 330, 350 }, { 250, 250, 250, 250 }, { 125, 125, 125, 125 }, { 0, 250, 0, 0 },
    { 0 }, { 0 }, { 0 }, { 0 }, { 146, 146, 146, 146 }, { 0 }, { 146, 146, 146, 146 }, { 125, 125, 125, 125 }, { 0, 0, 0, 167 }, { 0 }, { 0, 250, 250, 0 } };
void look(const ctx_t *c, const shape_t *s, look_t *o)
{
    const shape_t *lp = s->ph ? ph_find(c->d->l[c->layout].s, c->d->l[c->layout].n, s) : 0, *mp = s->ph ? ph_master(c->m, lp ? lp : s) : 0, *chain[3] = { mp, lp, s };
    memset(o, 0, sizeof *o);
    o->serial = next_rev();
    o->wrap = 1; o->cols = 1; o->ins[0] = o->ins[2] = 91440; o->ins[1] = o->ins[3] = 45720;
    for (int i = 0; i < 9; i++) {
        o->l[i].cf.size = 1800; o->l[i].cf.col = c_theme(C_TX1); o->l[i].cf.font = "+mn-lt"; o->l[i].cf.set = F_SIZE | F_COL | F_FONT;
        o->l[i].pf.line = 100000; o->l[i].pf.bu = 1; o->l[i].pf.busz = 100000;
    }
    lvls_add(o, !s->ph ? c->m->other : s->ph == PH_TITLE ? c->m->title : same_kind(s->ph, PH_BODY) ? c->m->body : c->m->other);
    if (!s->ph) lvls_add(o, c->d->deflt);
    if (s->hasstyle && s->csfont.kind) for (int i = 0; i < 9; i++) o->l[i].cf.col = s->csfont;
    o->geom = 0;
    if (s->hasstyle) {
        if (s->sfill > 0 && s->sfill <= 3) { o->fill = c->t->fs[s->sfill - 1]; for (int i = 0; i < 6; i++) col_sub(&o->fill.c[i], &s->csfill); }
        if (s->sline > 0 && s->sline <= 3) { o->pen = c->t->ln[s->sline - 1]; for (int i = 0; i < 6; i++) col_sub(&o->pen.f.c[i], &s->csline); }
    }
    if (!o->pen.w) o->pen.w = 9525;
    for (int i = 0; i < 3; i++) {
        const shape_t *q = chain[i];
        if (!q) continue;
        if (q->hasxf) { o->x = q->x; o->y = q->y; o->w = q->w; o->h = q->h; o->rot = q->rot; o->flipv = q->flipv; }
        body_add(o, &q->tx);
        lvls_add(o, q->tx.lst);
        if (q->fill.kind) o->fill = q->fill;
        if (q->pen.f.kind) o->pen.f = q->pen.f;
        if (q->pen.set & 1) o->pen.w = q->pen.w;
        if (q->pen.set & 2) o->pen.dash = q->pen.dash;
        if (q->pen.set & 4) o->pen.head = q->pen.head;
        if (q->pen.set & 8) o->pen.tail = q->pen.tail;
        if (q->geom || q->nadj || q->cust.n) { o->geom = q->geom; o->nadj = q->nadj; o->adj = q->adj; o->cust = q->cust; }
    }
    if (o->geom > 0 && o->geom < (int)(sizeof ROOM / sizeof ROOM[0])) for (int i = 0; i < 4; i++) o->ins[i] += (int)((long long)(i & 1 ? o->h : o->w) * ROOM[o->geom][i] / 1000);
}
cf_t cf_of(const ctx_t *c, const look_t *k, const shape_t *s, int lvl, int f)
{
    cf_t r = k->l[lvl > 8 ? 8 : lvl].cf;
    (void)s;
    if (f < c->d->ncf) cf_add(&r, &c->d->cf[f]);
    if (r.link) { if (!(c->d->cf[f].set & F_COL)) r.col = c_theme(C_HLINK); r.under = 1; }
    return r;
}
const char *font_name(const ctx_t *c, const char *f)
{
    if (!f || !f[0]) f = "+mn-lt";
    if (f[0] != '+') return f;
    f = !strncmp(f, "+mj", 3) ? c->t->major : c->t->minor;
    return f[0] ? f : "Calibri";
}

/* text.c -- the text in a shape: breaking it into lines, drawing it, and
   finding the place under the pointer. Everything is worked out in EMU, so
   the lines break the same at every zoom. */
#include "deck.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

typedef struct { int face, size, caps; uint32_t col; double k, asc, desc, up; uint8_t under, strike; } run_t;      /* k: EMU a font unit */
static run_t run_of(const ctx_t *c, const look_t *k, const shape_t *s, int lvl, int f, double scale)
{
    /* the same format comes again and again: remember the last few */
    static struct { uint32_t serial; int lvl, f; double scale; run_t r; } memo[8];
    static int at;
    for (int i = 0; i < 8; i++) if (memo[i].serial == k->serial && memo[i].lvl == lvl && memo[i].f == f && memo[i].scale == scale && memo[i].serial) return memo[i].r;
    cf_t x = cf_of(c, k, s, lvl, f);
    run_t r;
    int a, d, g, size = x.size;
    r.face = font_face(font_family(font_name(c, x.font)), x.bold, x.italic);
    r.up = 0;
    if (scale > 0 && scale != 1) size = (int)(size * scale / 50 + .5) * 50;          /* PowerPoint makes whole and half points of it */
    if (size < 100) size = 100;
    font_metrics(r.face, &a, &d, &g);
    r.k = size * 127.0 / F_EM;
    r.asc = a * r.k; r.desc = (d + g) * r.k;
    if (x.vert) { r.up = size * 127.0 * x.vert / 100000; size = size * 2 / 3; r.k = size * 127.0 / F_EM; }
    r.size = size;
    r.caps = x.caps; r.under = x.under; r.strike = x.strike;
    r.col = col_rgb(c, &x.col, 0xFF000000);
    memo[at].serial = k->serial; memo[at].lvl = lvl; memo[at].f = f; memo[at].scale = scale; memo[at].r = r;
    at = (at + 1) % 8;
    return r;
}
static uint32_t shown(const run_t *r, uint32_t c) { return r->caps ? to_upper(c) : c; }
static int num_text(const ctx_t *c, char *b) { return snprintf(b, 12, "%d", c->number); }
static double adv(const ctx_t *c, const run_t *r, uint32_t ch)
{
    if (ch == FLDNUM) { char b[12]; int n = num_text(c, b); double w = 0; for (int i = 0; i < n; i++) w += font_adv(r->face, (uint8_t)b[i]) * r->k; return w; }
    uint32_t s = shown(r, ch);
    double w = font_adv(r->face, s) * r->k;
    return r->caps == 2 && s != ch ? w * .8 : w;
}
static pf_t pf_of(const look_t *k, const para_t *p) { pf_t f = k->l[p->pf.lvl].pf; pf_add(&f, &p->pf); return f; }

/* how wide the text may be, and how high the box is: turned text swaps them */
static void inner(const look_t *k, double *w, double *h)
{
    double iw = k->w, ih = k->h;
    if (k->vert) { double t = iw; iw = ih; ih = t; }
    *w = iw - k->ins[0] - k->ins[2]; *h = ih - k->ins[1] - k->ins[3];
    if (k->cols > 1) *w /= k->cols;
    if (*w < 1000) *w = 1000;
}
static void label(const pf_t *f, int n, char *o)
{
    static const char *const ro[] = { "", "i", "ii", "iii", "iv", "v", "vi", "vii", "viii", "ix" }, *const tn[] = { "", "x", "xx", "xxx" };
    char b[12];
    int t = f->num;
    if (t == 2 || t == 3 || t == 4 || t == 9) { b[0] = (char)((t == 3 || t == 9 ? 'A' : 'a') + (n - 1) % 26); b[1] = 0; if (n > 26) { b[1] = b[0]; b[2] = 0; } }
    else if (t == 5 || t == 6) { snprintf(b, sizeof b, "%s%s", tn[n / 10 % 4], ro[n % 10]); if (t == 6) for (char *p = b; *p; p++) *p -= 32; }
    else snprintf(b, sizeof b, "%d", n);
    snprintf(o, 12, "%s%s%s", t == 8 ? "(" : "", b, t == 7 ? "" : t == 1 || t == 4 || t == 8 || t == 9 ? ")" : ".");
}
static line_t *line_add(lay_t *l, int *cap)
{
    if (l->n == *cap) { int c = *cap ? *cap * 2 : 16; line_t *q = realloc(l->l, sizeof *q * (size_t)c); if (!q) return 0; l->l = q; *cap = c; }
    memset(&l->l[l->n], 0, sizeof(line_t));
    return &l->l[l->n++];
}
void lay_free(lay_t *l) { free(l->l); free(l->label); memset(l, 0, sizeof *l); }
void lay_text(const ctx_t *c, const shape_t *s, const look_t *k, lay_t *l)
{
    const body_t *b = &s->tx;
    double w, h, y = 0;
    int cap = 0, count[9] = { 0 }, was = -1;
    memset(l, 0, sizeof *l);
    l->scale = k->fit == 1 && b->scale > 0 ? b->scale / 100000.0 : 1;
    l->reduce = k->fit == 1 && b->reduce > 0 ? b->reduce / 100000.0 : 0;
    inner(k, &w, &h);
    l->np = b->np;
    l->label = calloc((size_t)b->np + 1, 12);
    for (int q = 0; q < b->np; q++) {
        const para_t *p = &b->p[q];
        pf_t f = pf_of(k, p);
        int lv = p->pf.lvl;
        if (f.bu == 3 && p->n && l->label) {               /* numbers go on until something else comes between */
            if (was < lv) count[lv] = 0;
            for (int i = lv + 1; i < 9; i++) count[i] = 0;
            label(&f, (f.start > 0 ? f.start : 1) + count[lv]++, l->label[q]);
            was = lv;
        } else if (p->n) { if (lv <= was) for (int i = lv; i < 9; i++) count[i] = 0; if (lv < was || lv == 0) was = lv - 1; }
        int i = 0, first = 1;
        double bef = 0, aft = 0;
        do {
            line_t *n = line_add(l, &cap);
            if (!n) return;
            double left = f.left + (first ? f.ind : 0), room, x = 0, asc = 0, desc = 0, spw = 0, spa = 0, spd = 0;
            int start = i, sp = -1;
            if (left < 0) left = 0;
            if (first && f.bu > 1 && p->n) {                /* the text begins behind the sign */
                run_t r = run_of(c, k, s, lv, p->t[0].f, l->scale);
                double bw = 0;
                if (f.bu == 3 && l->label) for (const char *t = l->label[q]; *t; t++) bw += font_adv(r.face, (uint8_t)*t) * r.k; else bw = font_adv(r.face, f.buch) * r.k;
                left = left + bw > f.left ? left + bw + r.size * 30 : f.left;
            }
            room = w - left;
            if (room < 5000) room = 5000;
            for (; i < p->n; i++) {
                uint32_t ch = p->t[i].c;
                run_t r = run_of(c, k, s, lv, p->t[i].f, l->scale);
                if (r.asc > asc) asc = r.asc;
                if (r.desc > desc) desc = r.desc;
                if (ch == BRK) break;
                double a;
                if (ch == '\t') { double at = left + x, tab = 914400; a = (floor(at / tab + .001) + 1) * tab - at; } else a = adv(c, &r, ch);
                if (k->wrap && x + a > room && i > start && ch != ' ') {
                    if (sp >= 0) { i = sp; x = spw; asc = spa; desc = spd; }
                    break;
                }
                x += a;
                if (ch == ' ' || ch == '-' || ch == 0x2013 || ch == 0x2014 || ch == '\t') { sp = i + 1; spa = asc; spd = desc; spw = ch == ' ' ? x - a : x; }
            }
            int hard = i < p->n && p->t[i].c == BRK;
            if (i == start || asc == 0) { run_t r = run_of(c, k, s, lv, p->n ? p->t[i < p->n ? i : p->n - 1].f : p->endf, l->scale); if (r.asc > asc) asc = r.asc; if (r.desc > desc) desc = r.desc; }
            n->p = q; n->a = start; n->b = i; n->w = x;
            double full = asc + desc, lh = full;
            if (f.line > 0) lh = full * (f.line / 100000.0 - l->reduce); else if (f.line < 0) lh = -f.line * 127.0;
            if (first) { bef = f.bef < 0 ? -f.bef * 127.0 * l->scale : full * f.bef / 100000.0; if (q) y += bef; }
            n->h = lh; n->y = y; n->asc = asc - (full - lh) * (f.line < 0 ? .8 : 1);
            if (n->asc < 0) n->asc = 0;
            if (!q && first && lh < full) { n->asc = asc; n->h = lh = desc + asc; }     /* nothing above the first line to move into */
            y += lh;
            n->x = left;
            int last = i >= p->n;
            double slack = room - x;
            if (k->wrap) {
                if (f.align == 1) n->x += slack / 2; else if (f.align == 2) n->x += slack;
                else if (f.align == 3 && !last && !hard) { int g = 0; for (int j = start; j < i; j++) if (p->t[j].c == ' ' && j + 1 < i) g++; if (g && slack > 0) n->stretch = slack / g; }
            }
            if (n->x + x > l->wide) l->wide = n->x + x;
            if (last) { aft = f.aft < 0 ? -f.aft * 127.0 * l->scale : full * f.aft / 100000.0; if (q + 1 < b->np) y += aft; }
            if (hard) { i++; first = 0; if (i == p->n) { n = line_add(l, &cap); if (!n) return; n->p = q; n->a = n->b = i; n->h = lh; n->asc = l->l[l->n - 2].asc; n->y = y; n->x = f.left + (f.align == 1 ? (w - f.left) / 2 : f.align == 2 ? w - f.left : 0); y += lh; break; } continue; }
            first = 0;
        } while (i < p->n);
    }
    l->tall = y;
    if (!k->wrap) {                                         /* no edge to break at: the box itself is the text */
        for (int i = 0; i < l->n; i++) { pf_t f = pf_of(k, &b->p[l->l[i].p]); if (f.align == 1) l->l[i].x += (l->wide - l->l[i].w) / 2; else if (f.align == 2) l->l[i].x += l->wide - l->l[i].w; }
    }
    /* where it stands in the box */
    double over = h - l->tall, dy = k->ins[1] + (k->anchor == 1 ? over / 2 : k->anchor == 2 ? over : 0), dx = k->ins[0];
    if (k->cols > 1 && l->tall > h) {                       /* columns: a line that does not fit goes to the next */
        double top = 0; int col = 0;
        for (int i = 0; i < l->n; i++) { if (l->l[i].y + l->l[i].h - top > h && col + 1 < k->cols) { col++; top = l->l[i].y; } l->l[i].y -= top; l->l[i].x += col * w; }
        dy = k->ins[1];
    }
    double iw = k->vert ? k->h : k->w;
    if (!k->wrap) { pf_t f = b->np ? pf_of(k, &b->p[0]) : k->l[0].pf; dx = f.align == 1 ? (iw - l->wide) / 2 : f.align == 2 ? iw - l->wide - k->ins[2] : k->ins[0]; }
    else if (k->actr) dx = (iw - l->wide) / 2;
    for (int i = 0; i < l->n; i++) { l->l[i].x += dx; l->l[i].y += dy; }
}
int fit_scale(const ctx_t *c, shape_t *s, const look_t *k)
{
    static const int st[][2] = { { 0, 0 }, { 100000, 10000 }, { 92500, 10000 }, { 92500, 20000 }, { 85000, 20000 }, { 77500, 20000 }, { 70000, 20000 }, { 62500, 20000 }, { 55000, 20000 }, { 47500, 20000 }, { 40000, 20000 }, { 32500, 20000 }, { 25000, 20000 } };
    int a = s->tx.scale, b = s->tx.reduce;
    double w, h;
    if (k->fit != 1) return 0;
    inner(k, &w, &h);
    for (int i = 0; i < 13; i++) {
        lay_t l;
        s->tx.scale = st[i][0]; s->tx.reduce = st[i][1];
        lay_text(c, s, k, &l);
        int ok = l.tall <= h + 1;
        lay_free(&l);
        if (ok) break;
    }
    return a != s->tx.scale || b != s->tx.reduce;
}

/* ── places in it ── */
int lay_line(const lay_t *l, pos_t p)
{
    int r = 0;
    for (int i = 0; i < l->n; i++) if (l->l[i].p == p.p && p.i >= l->l[i].a) r = i;
    return r;
}
static double x_at(const ctx_t *c, const shape_t *s, const look_t *k, const lay_t *l, const line_t *n, int i)
{
    const para_t *p = &s->tx.p[n->p];
    double x = n->x;
    for (int j = n->a; j < i && j < n->b; j++) {
        if (p->t[j].c == '\t') { double at = x - k->ins[0]; x += (floor(at / 914400 + .001) + 1) * 914400 - at; continue; }
        run_t r = run_of(c, k, s, p->pf.lvl, p->t[j].f, l->scale);
        x += adv(c, &r, p->t[j].c) + (p->t[j].c == ' ' ? n->stretch : 0);
    }
    return x;
}
void lay_caret(const ctx_t *c, const shape_t *s, const look_t *k, const lay_t *l, pos_t p, double *x, double *y, double *h)
{
    *x = *y = *h = 0;
    if (!l->n) return;
    const line_t *n = &l->l[lay_line(l, p)];
    const para_t *q = &s->tx.p[n->p];
    run_t r = run_of(c, k, s, q->pf.lvl, q->n ? q->t[p.i > 0 ? p.i - 1 : 0].f : q->endf, l->scale);
    *x = x_at(c, s, k, l, n, p.i);
    *y = n->y + n->asc - r.asc * .95; *h = r.asc * .95 + r.desc * .8;
}
pos_t lay_at(const ctx_t *c, const shape_t *s, const look_t *k, const lay_t *l, int line, double x)
{
    pos_t r = { 0, 0 };
    if (!l->n) return r;
    const line_t *n = &l->l[line < 0 ? 0 : line >= l->n ? l->n - 1 : line];
    const para_t *p = &s->tx.p[n->p];
    r.p = n->p; r.i = n->a;
    double at = n->x;
    for (int j = n->a; j < n->b; j++) {
        double a;
        if (p->t[j].c == '\t') { double q = at - k->ins[0]; a = (floor(q / 914400 + .001) + 1) * 914400 - q; }
        else { run_t u = run_of(c, k, s, p->pf.lvl, p->t[j].f, l->scale); a = adv(c, &u, p->t[j].c) + (p->t[j].c == ' ' ? n->stretch : 0); }
        if (x < at + a / 2) return r;
        at += a; r.i = j + 1;
    }
    if (r.i == n->b && r.i > n->a && r.i < p->n && p->t[r.i].c != BRK) r.i--;            /* the end of this line, not the start of the next */
    return r;
}
pos_t lay_pos(const ctx_t *c, const shape_t *s, const look_t *k, const lay_t *l, double x, double y)
{
    int i = 0;
    while (i + 1 < l->n && !(y < l->l[i].y + l->l[i].h && (k->cols < 2 || l->l[i].x + l->l[i].w + 200000 > x))) i++;
    return lay_at(c, s, k, l, i, x);
}

/* ── drawing ── */
static void one(out_t *o, const mat_t *m, const run_t *r, uint32_t ch, double x, double y, double k)
{
    double X, Y;
    mat_pt(m, x, y - r->up, &X, &Y);
    font_draw(&o->v, r->face, ch, (int)(r->size * 127.0 * k * o->z * 64 + .5), (int)floor(X * 64), (int)floor(Y * 64 + .5), r->col & 0xFFFFFF);
}
void draw_text(out_t *o, const ctx_t *c, const shape_t *s, const look_t *k, const lay_t *l, const mat_t *m, const pos_t *sa, const pos_t *sb, uint32_t selc)
{
    for (int i = 0; i < l->n; i++) {
        const line_t *n = &l->l[i];
        const para_t *p = &s->tx.p[n->p];
        double x = n->x, base = n->y + n->asc, X0, Y0, X1, Y1;
        if (sa && !o->pdf) {                               /* what is selected */
            int a = sa->p < n->p ? n->a : sa->p > n->p ? n->b + 1 : sa->i, b = sb->p > n->p ? n->b + 1 : sb->p < n->p ? -1 : sb->i;
            if (a < n->a) a = n->a;
            if (b > n->b + 1) b = n->b + 1;
            if (b > a) {
                double xa = x_at(c, s, k, l, n, a), xb = x_at(c, s, k, l, n, b) + (b > n->b && sb->p > n->p ? 60000 : 0);
                mat_pt(m, xa, n->y, &X0, &Y0); mat_pt(m, xb, n->y + n->h, &X1, &Y1);
                v_fill(&o->v, (int)X0, (int)Y0, (int)X1 - (int)X0, (int)Y1 - (int)Y0 + 1, selc);
            }
        }
        if (n->a == 0 && p->n) {                           /* the sign or the number before it */
            pf_t f = pf_of(k, p);
            if (f.bu > 1) {
                run_t r = run_of(c, k, s, p->pf.lvl, p->t[0].f, l->scale);
                uint32_t t[12]; int nt = 0;
                double bx = x - f.left + f.left + f.ind, bk = 1;
                if (bx < k->ins[0]) bx = k->ins[0];
                if (f.align) bx = x - (f.ind < 0 ? -f.ind : 0);
                if (f.bucol.kind) r.col = col_rgb(c, &f.bucol, r.col);
                r.under = r.strike = 0; r.caps = 0;
                if (f.bu == 3 && l->label) for (const char *q = l->label[n->p]; *q; q++) t[nt++] = (uint8_t)*q;
                else { if (f.bufont) r.face = font_face(font_family(f.bufont), 0, 0); t[nt++] = f.buch; if (f.busz > 0) bk = f.busz / 100000.0; if (!font_glyph(&r.face, f.buch)) t[0] = 0x2022; }
                if (o->pdf) { mat_pt(m, bx, base, &X0, &Y0); pdf_text(o->pdf, r.face, r.size * bk / 100.0, r.col & 0xFFFFFF, X0, Y0, t, nt); }
                else for (int j = 0; j < nt; j++) { one(o, m, &r, t[j], bx, base, bk); bx += font_adv(r.face, t[j]) * r.k; }
            }
        }
        for (int j = n->a; j < n->b;) {                    /* a run of one format at a time */
            int f = p->t[j].f, e = j;
            run_t r = run_of(c, k, s, p->pf.lvl, f, l->scale);
            uint32_t t[256];
            double x0 = x, tx = x;
            int nt = 0;
            for (; e < n->b && p->t[e].f == f; e++) {
                uint32_t ch = p->t[e].c;
                if (ch == '\t') { double at = x - k->ins[0]; if (nt && o->pdf) { mat_pt(m, tx, base - r.up, &X0, &Y0); pdf_text(o->pdf, r.face, r.size / 100.0, r.col & 0xFFFFFF, X0, Y0, t, nt); nt = 0; } x += (floor(at / 914400 + .001) + 1) * 914400 - at; tx = x; continue; }
                double a = adv(c, &r, ch) + (ch == ' ' ? n->stretch : 0);
                char b[12]; int nb = 0;
                if (ch == FLDNUM) nb = num_text(c, b);
                if (o->pdf) {
                    if (nb) for (int q = 0; q < nb && nt < 256; q++) t[nt++] = (uint8_t)b[q]; else t[nt++] = shown(&r, ch);
                    if (nt > 240 || (ch == ' ' && n->stretch > 0)) { mat_pt(m, tx, base - r.up, &X0, &Y0); pdf_text(o->pdf, r.face, r.size / 100.0, r.col & 0xFFFFFF, X0, Y0, t, nt); nt = 0; tx = x + a; }
                } else if (nb) { double q = x; for (int i2 = 0; i2 < nb; i2++) { one(o, m, &r, (uint8_t)b[i2], q, base, 1); q += font_adv(r.face, (uint8_t)b[i2]) * r.k; } }
                else if (ch > 32) { uint32_t q = shown(&r, ch); one(o, m, &r, q, x, base, r.caps == 2 && q != ch ? .8 : 1); }
                x += a;
            }
            if (nt) { mat_pt(m, tx, base - r.up, &X0, &Y0); pdf_text(o->pdf, r.face, r.size / 100.0, r.col & 0xFFFFFF, X0, Y0, t, nt); }
            for (int q = 0; q < 2; q++) if (q ? r.strike : r.under) {
                double ly = base + (q ? -r.size * 127.0 * .28 : r.size * 127.0 * .11), th = r.size * 127.0 * .055 * o->z;
                mat_pt(m, x0, ly, &X0, &Y0); mat_pt(m, x, ly, &X1, &Y1);
                if (o->pdf) pdf_line(o->pdf, X0, Y0, X1, Y1, th, r.col & 0xFFFFFF); else v_line(&o->v, X0, Y0, X1, Y1, th < 1 ? 1 : th, r.col & 0xFFFFFF);
            }
            j = e;
        }
    }
}

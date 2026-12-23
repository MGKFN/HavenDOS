/* grid.c -- see grid.h */
#include "grid.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

double col_px(const sheet_t *s, int c) { int w = col_w256(s, c); return w ? floor((w * 7 + 128) / 256.0) : 0; }
double row_px(const sheet_t *s, int r) { return row_h20(s, r) / 15.0; }
int style_face(const style_t *s)
{
    static const char *was[8]; static int fam[8], next;
    int k = 0;
    while (k < 8 && was[k] != s->font) k++;
    if (k == 8) { k = next++ & 7; was[k] = s->font; fam[k] = font_family(s->font); }
    return font_face(fam[k], s->bold, s->italic);
}
static double size_px(const style_t *s) { return s->size / 2.0 * 96 / 72; }
static double adv(int face, uint32_t c) { return font_adv(face, c) / (double)F_EM; }
static double width(int face, const char *t, const char *e) { double w = 0; while (t < e) { uint32_t c = utf8_next(&t, e); if (c != '\n') w += adv(face, c); } return w; }
double text_px(const style_t *s, const char *t)
{
    double w = 0;
    int f = style_face(s);
    for (const char *e; ; t = e + 1) { e = strchr(t, '\n'); if (!e) e = t + strlen(t); double x = width(f, t, e); if (x > w) w = x; if (!*e) break; }
    return w * size_px(s);
}

/* ── the pen ── */
static void p_fill(pen_t *p, double x, double y, double w, double h, uint32_t c)
{
    if (x < p->x0) { w -= p->x0 - x; x = p->x0; }
    if (y < p->y0) { h -= p->y0 - y; y = p->y0; }
    if (x + w > p->x1) w = p->x1 - x;
    if (y + h > p->y1) h = p->y1 - y;
    if (w <= 0 || h <= 0) return;
    if (p->pdf) pdf_fill(p->pdf, x, y, w, h, c);
    else { int X = (int)floor(x + .5), Y = (int)floor(y + .5); v_fill(p->v, X, Y, (int)floor(x + w + .5) - X, (int)floor(y + h + .5) - Y, c); }
}
static void p_text(pen_t *p, const style_t *s, int face, const char *t, const char *e, double x, double base, uint32_t color, double cx0, double cx1, double cy0, double cy1)
{
    double em = size_px(s) * p->z, x0 = x;
    if (cx0 < p->x0) cx0 = p->x0;
    if (cx1 > p->x1) cx1 = p->x1;
    if (cy0 < p->y0) cy0 = p->y0;
    if (cy1 > p->y1) cy1 = p->y1;
    if (cx0 >= cx1 || cy0 >= cy1) return;
    if (p->pdf) {
        uint32_t u[1024]; int n = 0; double at = x;
        while (t < e && n < 1024) { uint32_t c = utf8_next(&t, e); double w = adv(face, c) * em; if (x + w > cx1 + 1) break; if (x < cx0 - 1) { x += w; at = x; x0 = x; continue; } u[n++] = c; x += w; }
        if (n) pdf_text(p->pdf, face, em, color, at, base, u, n);
    } else {
        view_t v = *p->v;
        v.x0 = (int)floor(cx0 + .5); v.x1 = (int)floor(cx1 + .5); v.y0 = (int)floor(cy0 + .5); v.y1 = (int)floor(cy1 + .5);
        while (t < e) { uint32_t c = utf8_next(&t, e); if (x > cx1) break; double w = adv(face, c) * em; if (x + w >= cx0 - 2) font_draw(&v, face, c, (int)(em * 64 + .5), (int)floor(x * 64), (int)floor(base * 64), color); x += w; }
    }
    double th = em / 16;
    if (!p->pdf && th < 1) th = 1;
    if (x0 < cx0) x0 = cx0;
    if (x > cx1) x = cx1;
    if (s->under) p_fill(p, x0, base + em * .1, x - x0, th, color);
    if (s->strike) p_fill(p, x0, base - em * .28, x - x0, th, color);
}
static void p_line(pen_t *p, double x0, double y0, double x1, double y1, line_t l)         /* straight across or down */
{
    double t = (l.on == 2 ? 2 : l.on == 3 ? 3 : 1) * (p->pdf ? p->z * .75 : p->z > 1 ? floor(p->z + .3) : 1);
    int down = x0 == x1, dash = l.on == 4 ? 4 : l.on == 5 ? 2 : l.on == 7 ? 1 : 0;
    double len = down ? y1 - y0 : x1 - x0, o = floor(t / 2);
    if (p->pdf) o = t / 2;
    if (l.on == 6) { line_t a = { 1, l.c }; double g = p->pdf ? p->z : 1; if (down) { p_line(p, x0 - g, y0, x1 - g, y1, a); p_line(p, x0 + g, y0, x1 + g, y1, a); } else { p_line(p, x0, y0 - g, x1, y1 - g, a); p_line(p, x0, y0 + g, x1, y1 + g, a); } return; }
    if (!dash) { if (down) p_fill(p, x0 - o, y0 - o, t, len + t, l.c); else p_fill(p, x0 - o, y0 - o, len + t, t, l.c); return; }
    double st = dash * t;
    for (double a = 0; a < len; a += 2 * st) { double k = a + st > len ? len - a : st; if (down) p_fill(p, x0 - o, y0 + a, t, k, l.c); else p_fill(p, x0 + a, y0 - o, k, t, l.c); }
}

/* ── cells ── */
/* a text's lines, at most w wide: the ends of each in e; how many */
static int lines_of(int face, const char *t, double w, int wrap, const char **a, const char **e, int max)
{
    int n = 0;
    const char *end = t + strlen(t), *p = t;
    while (n < max) {
        const char *s = p, *brk = 0, *q = p; double x = 0;
        while (q < end && *q != '\n') {
            const char *k = q; uint32_t c = utf8_next(&q, end); double d = adv(face, c);
            if (c == ' ') brk = q;
            if (wrap && x + d > w && c != ' ' && k > s) { q = brk && brk > s ? brk : k; break; }
            x += d;
            if (c == '-') brk = q;
        }
        a[n] = s; e[n] = q;
        while (wrap && e[n] > s && e[n][-1] == ' ') e[n]--;
        n++;
        if (q >= end) { break; }
        p = *q == '\n' ? q + 1 : q;
        if (p == s) break;
    }
    return n;
}
static int empty_at(const sheet_t *s, int r, int c) { const cell_t *q = cell_at(s, r, c); return (!q || !q->t) && !merged(s, r, c); }
#define PAD 2.5
static void one_cell(pen_t *p, int sh, int r, int c, double x, double y, double w, double h, int alone)
{
    const sheet_t *s = B->s[sh];
    const style_t *st = &B->st[cell_st(s, r, c)];
    val_t v = cell_val(sh, r, c);
    if (!v.t || (v.t == C_STR && !*v.s)) return;
    int face = style_face(st), ha = st->ha == 4 ? 2 : st->ha, asc, desc, gap;
    double em = size_px(st), z = p->z, room = w / z - 2 * PAD, digit = adv(face, '0') * em;
    if (!ha) ha = v.t == C_NUM ? 3 : v.t == C_STR ? 1 : 2;
    uint32_t col = st->color == NOCOL ? 0 : st->color;
    sb_t o = { 0 };
    int general = v.t == C_NUM && !strcmp(st->fmt, "General");
    if (general) {
        int chars = (int)((room + 1) / digit + .3);
        fmt_num("General", v.n, chars < 1 ? 1 : chars, &o, 0);
    } else fmt_val(st, &v, 0, &o, &col);
    if (!o.n) { sb_free(&o); return; }
    double tw = text_px(st, o.p), cx0 = x, cx1 = x + w;
    if (v.t == C_NUM && (o.p[0] == 1 || tw > room + 1.5)) {   /* a number is whole, or not there */
        int n = (int)(room / (adv(face, '#') * em));
        o.n = 0;
        for (int i = 0; i < (n < 1 ? 1 : n); i++) sb_putc(&o, '#');
        tw = text_px(st, o.p);
    }
    double ind = st->indent * 9.0;
    if (v.t == C_STR && !st->wrap && !alone && tw + ind > room) {      /* text goes on over empty neighbours */
        double need = tw + ind + 2 * PAD - w / z;
        if (ha != 3) for (int k = c + 1; k < MAXC && k < c + 60 && (ha == 2 ? need / 2 : need) > (cx1 - x - w) / z && empty_at(s, r, k); k++) cx1 += col_px(s, k) * z;
        if (ha != 1) for (int k = c - 1; k >= 0 && k > c - 60 && (ha == 2 ? need / 2 : need) > (x - cx0) / z && empty_at(s, r, k); k--) cx0 -= col_px(s, k) * z;
    }
    const char *a[200], *e[200];
    int n = lines_of(face, o.p, st->wrap ? (room - ind + .5) / em : 1e9, st->wrap, a, e, 200);
    if (!st->wrap && n > 1) { for (size_t i = 0; i < o.n; i++) if (o.p[i] == '\n') o.p[i] = ' '; n = lines_of(face, o.p, 1e9, 0, a, e, 200); }
    font_metrics(face, &asc, &desc, &gap);
    double lh = (asc + desc + gap) * em / F_EM, all = lh * n, top = st->va == 2 ? 1 : st->va == 1 ? (h / z - all) / 2 : h / z - all - .5;
    if (top < 0 && st->wrap) top = 0;
    for (int i = 0; i < n; i++) {
        double lw = width(face, a[i], e[i]) * em;
        double tx = ha == 1 ? PAD + ind : ha == 3 ? w / z - PAD - ind - lw : (w / z - lw) / 2;
        p_text(p, st, face, a[i], e[i], x + tx * z, y + (top + lh * i + (gap / 2.0 + asc) * em / F_EM) * z, col, cx0, cx1, y, y + h);
    }
    sb_free(&o);
}
static double span(const sheet_t *s, int col, int a, int b, double z) { double w = 0; for (; a < b; a++) w += (col ? col_px(s, a) : row_px(s, a)) * z; return w; }
void draw_cells(pen_t *p, int sh, int r0, int r1, int c0, int c1, double X, double Y, int grid)
{
    const sheet_t *s = B->s[sh];
    double z = p->z, y, x;
    if (r1 < r0 || c1 < c0) return;
    double *cx = malloc(sizeof *cx * (size_t)(c1 - c0 + 2)), *ry = malloc(sizeof *ry * (size_t)(r1 - r0 + 2));
    if (!cx || !ry) { free(cx); free(ry); return; }
    x = X; for (int c = c0; c <= c1 + 1; c++) { cx[c - c0] = p->pdf ? x : floor(x + .5); if (c <= c1) x += col_px(s, c) * z; }
    y = Y; for (int r = r0; r <= r1 + 1; r++) { ry[r - r0] = p->pdf ? y : floor(y + .5); if (r <= r1) y += row_px(s, r) * z; }
#define CX(c) cx[(c) - c0]
#define RY(r) ry[(r) - r0]
    const uint32_t line = 0xD9DCE1;
    if (grid) { for (int r = r0; r <= r1; r++) p_fill(p, CX(c0), RY(r + 1) - 1, CX(c1 + 1) - CX(c0), 1, line); for (int c = c0; c <= c1; c++) p_fill(p, CX(c + 1) - 1, RY(r0), 1, RY(r1 + 1) - RY(r0), line); }
    /* colours; over the lines, as Excel does it */
    for (int r = r0; r <= r1; r++) for (int c = c0; c <= c1; c++) {
        uint32_t f = B->st[cell_st(s, r, c)].fill;
        if (f == NOCOL) continue;
        int e = c;
        while (e < c1 && B->st[cell_st(s, r, e + 1)].fill == f) e++;
        p_fill(p, CX(c) - (grid ? 1 : 0), RY(r) - (grid ? 1 : 0), CX(e + 1) - CX(c) + (grid ? 1 : 0), RY(r + 1) - RY(r) + (grid ? 1 : 0), f);
        c = e;
    }
    for (int i = 0; i < s->nm; i++) {                        /* merged ones: one field */
        rng_t m = s->m[i];
        if (m.r1 < r0 || m.r0 > r1 || m.c1 < c0 || m.c0 > c1) continue;
        double mx = m.c0 >= c0 ? CX(m.c0) : CX(c0) - span(s, 1, m.c0, c0, z), my = m.r0 >= r0 ? RY(m.r0) : RY(r0) - span(s, 0, m.r0, r0, z);
        double ex = m.c1 <= c1 ? CX(m.c1 + 1) : CX(c1 + 1) + span(s, 1, c1 + 1, m.c1 + 1, z), ey = m.r1 <= r1 ? RY(m.r1 + 1) : RY(r1 + 1) + span(s, 0, r1 + 1, m.r1 + 1, z);
        uint32_t f = B->st[cell_st(s, m.r0, m.c0)].fill;
        if (grid || f != NOCOL) p_fill(p, mx, my, ex - mx - (grid ? 1 : 0), ey - my - (grid ? 1 : 0), f == NOCOL ? 0xFFFFFF : f);
        one_cell(p, sh, m.r0, m.c0, mx, my, ex - mx, ey - my, 1);
    }
    for (int r = r0; r <= r1; r++) {
        if (r >= s->nr || !s->r[r] || RY(r + 1) - RY(r) < 1) continue;
        int from = c0;                                       /* a text that begins left of what is seen */
        double back = 0;
        if (empty_at(s, r, c0)) for (int c = c0 - 1; c >= 0 && c > c0 - 60; c--) { back += col_px(s, c) * z; if (!empty_at(s, r, c)) { if (!merged(s, r, c)) one_cell(p, sh, r, c, CX(c0) - back, RY(r), col_px(s, c) * z, RY(r + 1) - RY(r), 0); break; } }
        for (int c = from; c <= c1 && c < s->r[r]->n; c++) {
            if (!s->r[r]->c[c].t || CX(c + 1) - CX(c) < 1) continue;
            if (s->nm && merged(s, r, c)) continue;
            one_cell(p, sh, r, c, CX(c), RY(r), CX(c + 1) - CX(c), RY(r + 1) - RY(r), 0);
        }
    }
    for (int r = r0; r <= r1; r++) for (int c = c0; c <= c1; c++) {
        const style_t *t = &B->st[cell_st(s, r, c)];
        double L = CX(c) - (p->pdf ? 0 : 1), R = CX(c + 1) - (p->pdf ? 0 : 1), U = RY(r) - (p->pdf ? 0 : 1), D = RY(r + 1) - (p->pdf ? 0 : 1);
        const rng_t *m = s->nm && (t->l[0].on || t->l[1].on || t->l[2].on || t->l[3].on) ? merged(s, r, c) : 0;
        if (t->l[0].on && !(m && c > m->c0)) p_line(p, L, U, L, D, t->l[0]);
        if (t->l[1].on && !(m && c < m->c1)) p_line(p, R, U, R, D, t->l[1]);
        if (t->l[2].on && !(m && r > m->r0)) p_line(p, L, U, R, U, t->l[2]);
        if (t->l[3].on && !(m && r < m->r1)) p_line(p, L, D, R, D, t->l[3]);
    }
    free(cx); free(ry);
}
double fit_col(int sh, int c)
{
    const sheet_t *s = B->s[sh];
    double w = 0;
    for (int r = 0; r < s->nr; r++) {
        const cell_t *q = cell_at(s, r, c);
        if (!q || !q->t || merged(s, r, c)) continue;
        const style_t *st = &B->st[q->st];
        val_t v = cell_val(sh, r, c);
        sb_t o = { 0 };
        fmt_val(st, &v, 11, &o, 0);
        if (o.n && !st->wrap) { double x = text_px(st, o.p) + st->indent * 9 + 2 * PAD + 3; if (x > w) w = x; }
        sb_free(&o);
    }
    return w;
}
int fit_row_h(int sh, int r)
{
    const sheet_t *s = B->s[sh];
    int h = s->defh;
    if (r >= s->nr || !s->r[r]) return h;
    for (int c = 0; c < s->r[r]->n; c++) {
        const cell_t *q = &s->r[r]->c[c];
        if (!q->t || merged(s, r, c)) continue;
        const style_t *st = &B->st[q->st];
        int n = 1, k;
        if (st->wrap && q->t == C_STR) { const char *a[200], *e[200]; n = lines_of(style_face(st), q->s, (col_px(s, c) - 2 * PAD - st->indent * 9 + .5) / size_px(st), 1, a, e, 200); }
        k = (int)ceil(n * st->size / 2.0 * 1.24 + 1.2) * 20;
        if (k > h) h = k;
    }
    return h > 8180 ? 8180 : h;
}

/* ── pages ── */
int sheet_pdf(book_t *b, sb_t *out, const char *title, int all, int fit)
{
    static pdf_t f;
    pdf_begin(&f);
    int pages = 0;
    for (int i = all ? 0 : b->act; i < (all ? b->n : b->act + 1); i++) {
        const sheet_t *s = b->s[i];
        if (s->hidden) continue;
        int rows, cols;
        used(s, &rows, &cols);
        for (int r = 0; r < s->nr; r++) if (s->r[r]) for (int c = s->r[r]->n - 1; c >= cols || (r >= rows && c >= 0); c--) { const style_t *t = &b->st[s->r[r]->c[c].st]; if (t->fill != NOCOL || t->l[0].on || t->l[1].on || t->l[2].on || t->l[3].on) { if (c < 200 && c + 1 > cols) cols = c + 1; if (r + 1 > rows) rows = r + 1; break; } }
        for (int m = 0; m < s->nm; m++) if (cell_at(s, s->m[m].r0, s->m[m].c0) && s->m[m].c1 < 200 && s->m[m].c1 + 1 > cols && cell_at(s, s->m[m].r0, s->m[m].c0)->t) cols = s->m[m].c1 + 1;
        if (!rows || !cols) continue;
        double pw = s->across ? 841.9 : 595.3, ph = s->across ? 595.3 : 841.9, mx = 50.4, my = 54, wide = 0, z = .75;
        for (int c = 0; c < cols; c++) wide += col_px(s, c);
        if (fit && wide * z > pw - 2 * mx) { z = (pw - 2 * mx) / wide; if (z < .3) z = .3; }
        for (int c0 = 0; c0 < cols; ) {
            double x = 0; int c1 = c0;
            while (c1 < cols && (c1 == c0 || x + col_px(s, c1) * z <= pw - 2 * mx + .5)) x += col_px(s, c1++) * z;
            for (int r0 = 0; r0 < rows; ) {
                double y = 0; int r1 = r0;
                while (r1 < rows && (r1 == r0 || y + row_px(s, r1) * z <= ph - 2 * my)) y += row_px(s, r1++) * z;
                pdf_page(&f, pw, ph);
                pen_t p = { 0, &f, z, mx, my, mx + x + (c1 == cols ? pw - 2 * mx - x : 0), my + y };
                draw_cells(&p, i, r0, r1 - 1, c0, c1 - 1, mx, my, 0);
                pages++;
                r0 = r1;
                if (f.out.bad || pages > 5000) break;
            }
            c0 = c1;
            if (f.out.bad || pages > 5000) break;
        }
    }
    int ok = pages && pdf_end(&f, title);
    if (ok) { *out = f.out; memset(&f.out, 0, sizeof f.out); }
    pdf_free(&f);
    return ok ? pages : 0;
}

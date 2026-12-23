/* layout.c -- where every line of the document stands, and drawing it: on
   the screen and in a PDF, with the same code so they are the same.

   Measures here are 1/160 point (LU to a twip), from a page's top left. */
#include "doc.h"
#include "pdf.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

#define PAD (108 * LU)                         /* between a cell's line and its text */
#define GAP 18                                 /* pixels between two pages */

typedef struct { int face, em, up, asc, desc, gap; uint8_t under, strike, caps, hide; uint32_t color, mark; } look_t;    /* em: the size in units; up: raised by */
static int g_page = 1, g_pages = 1;            /* for page numbers in the text */

static const look_t *look(doc_t *d, int f)
{
    if (f >= d->nlooks) {
        int n = d->ncf + 32;
        look_t *q = realloc(d->looks, sizeof *q * (size_t)n);
        if (!q) { static look_t none = { 0, 1760, 0, 1600, 400, 0, 0, 0, 0, 0, 0, 0 }; return &none; }
        for (int i = d->nlooks; i < n; i++) q[i].em = 0;
        d->looks = q; d->nlooks = n;
    }
    look_t *k = (look_t *)d->looks + f;
    if (!k->em) {
        const cf_t *c = &d->cf[f];
        int a, b, g;
        k->face = font_face(font_family(d->s[c->font]), c->bold, c->italic);
        k->em = c->size * 80; k->up = 0;
        if (c->vert) { k->up = c->vert == 1 ? k->em / 3 : -k->em / 7; k->em = k->em * 2 / 3; }
        font_metrics(k->face, &a, &b, &g);
        k->asc = a * k->em / F_EM; k->desc = b * k->em / F_EM; k->gap = g * k->em / F_EM;
        k->under = c->under; k->strike = c->strike; k->caps = c->caps; k->hide = c->hidden; k->color = c->color; k->mark = c->mark;
    }
    return k;
}
static int txt_w(int face, int em, const char *utf8)
{
    int w = 0;
    const char *p = utf8, *e = p + strlen(p);
    while (p < e) w += font_adv(face, utf8_next(&p, e)) * em / F_EM;
    return w;
}
#define CHIP_EM (8 * 160)
static const char *obj_text(const obj_t *o, char *b, int cap)
{
    if (o->kind == O_PAGE) snprintf(b, (size_t)cap, "%d", g_page);
    else if (o->kind == O_PAGES) snprintf(b, (size_t)cap, "%d", g_pages);
    else strlcpy(b, o->label, (size_t)cap);
    return b;
}
static uint32_t shown(const look_t *k, uint32_t c, int *em)
{
    *em = k->em;
    if (!k->caps) return c;
    uint32_t u = to_upper(c);
    if (k->caps == 2 && u != c) *em = k->em * 4 / 5;
    return u;
}
static int chw(doc_t *d, const look_t *k, const ch_t *c)
{
    char b[24];
    int em;
    if (k->hide) return 0;
    if (c->c == OBJ) {
        const obj_t *o = &d->ob[c->o];
        if (o->kind == O_IMG) return o->w * LU;
        if (o->kind == O_HIDE) return 0;
        if (o->kind == O_CHIP) return txt_w(0, CHIP_EM, o->label) + 6 * 160;
        return txt_w(k->face, o->kind == O_NOTE ? k->em * 2 / 3 : k->em, obj_text(o, b, sizeof b));
    }
    if (c->c < 32) return 0;
    uint32_t u = shown(k, c->c, &em);
    return (font_adv(k->face, u) * em + F_EM / 2) / F_EM;
}
/* a tab at i, which begins at x: how wide it is; -1: it goes to the next line */
static int tabw(doc_t *d, const para_t *p, int i, int x, int right)          /* one set by hand may stand outside the margin */
{
    const tabs_t *t = &d->ts[p->pf.tabs];
    int stop = 0, kind = 0;
    for (int k = 0; k < t->n && !stop; k++) if (t->t[k].pos * LU > x + 8) { stop = t->t[k].pos * LU; kind = t->t[k].kind; }
    if (p->pf.first < 0 && p->pf.left * LU > x + 8 && (!stop || stop > p->pf.left * LU)) { stop = p->pf.left * LU; kind = 0; }
    if (!stop) { int s = d->deftab * LU; stop = (x + 8) / s * s + s; }
    if (stop > right && !kind) return -1;
    if (stop > p->px + right + 1440 * LU) stop = right;
    if (kind) {                                          /* what comes after it ends, or has its middle, there */
        int w = 0;
        for (int j = i + 1; j < p->n && p->t[j].c != '\t' && p->t[j].c != BRK_L && p->t[j].c != BRK_P; j++) w += chw(d, look(d, p->t[j].f), &p->t[j]);
        stop -= kind == 1 ? w / 2 : w;
    }
    return stop > x + 160 ? stop - x : 160;
}
static int is_blank(uint32_t c) { return c == ' '; }

/* ── a paragraph into lines ── */
static line_t *new_line(para_t *p)
{
    if (p->nln >= p->cln) {
        int c = p->cln ? p->cln * 2 : 4;
        line_t *q = realloc(p->ln, sizeof *q * (size_t)c);
        if (!q) return &p->ln[p->nln - 1];
        p->ln = q; p->cln = c;
    }
    memset(&p->ln[p->nln], 0, sizeof(line_t));
    return &p->ln[p->nln++];
}
static void heights(doc_t *d, const para_t *p, line_t *l)
{
    int asc = 0, desc = 0, gap = 0, pic = 0, was = -1;
    for (int i = l->a; i < l->b || i == l->a; i++) {
        int f = i < p->n ? p->t[i].f : p->endf;
        if (i < p->n && p->t[i].c == OBJ && d->ob[p->t[i].o].kind == O_IMG && d->ob[p->t[i].o].h * LU > pic) pic = d->ob[p->t[i].o].h * LU;
        if (f == was || (i < p->n && p->t[i].c == OBJ && d->ob[p->t[i].o].kind == O_IMG && l->b - l->a > 1)) continue;
        const look_t *k = look(d, f);
        was = f;
        if (k->asc + k->up > asc) asc = k->asc + k->up;
        if (k->desc - k->up > desc) desc = k->desc - k->up;
        if (k->gap > gap) gap = k->gap;
    }
    if (!asc) { const look_t *k = look(d, p->endf); asc = k->asc; desc = k->desc; gap = k->gap; }
    asc += gap;
    int h = asc + desc;
    if (p->pf.lrule == 1) { int e = p->pf.line * LU; asc += (e - h) * 4 / 5; h = e; }
    else if (p->pf.lrule == 2) { int e = p->pf.line * LU; if (h < e) { asc += e - h; h = e; } }
    else h = (int)((long long)h * p->pf.line / 240);
    if (pic + desc > h && pic > asc && p->pf.lrule != 1) { asc = pic; h = pic + desc; }
    l->asc = asc; l->h = h;
}
static void lay_para(doc_t *d, para_t *p, int wide)
{
    p->nln = 0; p->wide = wide;
    if (p->raw) { line_t *l = new_line(p); l->h = 26 * 160; l->asc = 17 * 160; l->first = l->last = 1; return; }
    int right = wide - p->pf.right * LU, i = 0;
    do {
        int first = !p->nln, x0 = (p->pf.left + (first ? p->pf.first : 0)) * LU;
        if (first && p->label) {                         /* the number, and then the text at the indent, or at the next tab */
            const look_t *k = look(d, p->endf);
            int e = x0 + txt_w(k->face, k->em, p->ltext), l = p->pf.left * LU, s = d->deftab * LU;
            x0 = e < l ? l : (e + 160) / s * s + s;
        }
        if (x0 > right - 800) x0 = right - 800 > 0 ? right - 800 : 0;
        int edge = right, x = x0, a = i, brk = -1, brkx = 0, hard = 0, ink = x0;
        for (; i < p->n; i++) {
            uint32_t c = p->t[i].c;
            if (c == BRK_L || c == BRK_P) { i++; hard = c == BRK_L ? 1 : 2; break; }
            int w = c == '\t' ? tabw(d, p, i, x, right) : chw(d, look(d, p->t[i].f), &p->t[i]);
            if (is_blank(c)) { x += w; brk = i + 1; brkx = ink; continue; }     /* spaces may hang over the edge */
            if (c == '\t' && w > 0 && x + w > edge) edge = d->pw * LU;
            if (w < 0 || x + w > edge + 4) {
                if (w < 0 && i == a) w = 160;
                else {
                    if (c == OBJ && i > a) { brk = i; brkx = ink; }
                    if (brk > a) { i = brk; ink = brkx; }
                    else if (i == a) { i++; x += w; ink = x; }                  /* one thing wider than the paper */
                    hard = -1;
                    break;
                }
            }
            x += w; ink = x;
            if (c == '-' || c == 0x2010 || c == 0x2013 || c == 0x2014 || c == '\t' || c == OBJ || (c >= 0x3000 && c < 0xA000)) { brk = i + 1; brkx = ink; }
        }
        line_t *l = new_line(p);
        l->a = a; l->b = i; l->x = x0; l->w = ink - x0; l->first = (uint8_t)first; l->hard = (uint8_t)(hard > 0 ? hard : 0);
        int room = right - ink;
        if (room > 0 && p->pf.align == 1) l->x += room / 2;
        else if (room > 0 && p->pf.align == 2) l->x += room;
        else if (room > 0 && p->pf.align == 3 && hard < 0) {
            int n = 0, e = i;
            while (e > a && is_blank(p->t[e - 1].c)) e--;
            for (int j = a; j < e; j++) { if (is_blank(p->t[j].c)) n++; else if (p->t[j].c == '\t') n = 0; }
            if (n) { l->gap = (int)((long long)room * 256 / n); l->w += room; }
        }
        heights(d, p, l);
        if (hard == 1 && i == p->n) {                      /* the empty line after the last break */
            l = new_line(p);
            l->a = l->b = i; l->x = p->pf.left * LU + (p->pf.align == 1 ? (right - p->pf.left * LU) / 2 : p->pf.align == 2 ? right - p->pf.left * LU : 0);
            heights(d, p, l);
        }
    } while (i < p->n);
    p->ln[p->nln - 1].last = 1;
}
/* walks along a line: x of every character, with the justified gaps */
typedef struct { doc_t *d; const para_t *p; const line_t *l; int i, tab, right; double x; int w; } walk_t;
static void walk_start(walk_t *w, doc_t *d, const para_t *p, const line_t *l)
{
    memset(w, 0, sizeof *w);
    w->d = d; w->p = p; w->l = l; w->i = l->a; w->x = l->x; w->tab = -1; w->right = p->wide - p->pf.right * LU;
    if (l->gap) { for (int j = l->a; j < l->b; j++) if (p->t[j].c == '\t') w->tab = j; }
}
static double walk_w(walk_t *w)                           /* the width of character i */
{
    const ch_t *c = &w->p->t[w->i];
    /* with other alignment the tabs were measured from the left */
    if (c->c == '\t') {
        int x0 = (w->p->pf.left + (w->l->first ? w->p->pf.first : 0)) * LU, off = w->p->pf.align == 1 || w->p->pf.align == 2 ? w->l->x - x0 : 0;
        int t = tabw(w->d, w->p, w->i, (int)w->x - off, w->right);
        return t < 0 ? 160 : t;
    }
    return chw(w->d, look(w->d, c->f), c) + (w->l->gap && is_blank(c->c) && w->i > w->tab ? w->l->gap / 256.0 : 0);
}
int char_x(doc_t *d, const para_t *p, const line_t *l, int i)
{
    walk_t w;
    for (walk_start(&w, d, p, l); w.i < i && w.i < l->b; w.i++) w.x += walk_w(&w);
    return (int)w.x;
}
int pos_on_line(doc_t *d, const para_t *p, int ln, int x)
{
    const line_t *l = &p->ln[ln];
    if (p->raw) return 0;
    walk_t w;
    int end = l->b;
    if (l->hard || (!l->last && l->b > l->a && is_blank(p->t[l->b - 1].c))) end--;     /* behind them is the next line */
    for (walk_start(&w, d, p, l); w.i < end; w.i++) { double a = walk_w(&w); if (x < w.x + a / 2 && (a > 0 || x < w.x)) break; w.x += a; }
    return w.i;
}
int line_of(const para_t *p, int i)
{
    int k = 0;
    while (k + 1 < p->nln && p->ln[k + 1].a <= i) k++;
    return k;
}

/* ── numbers of lists ── */
static void number(char *o, size_t cap, const char *fmt, int n)
{
    static const struct { int v; const char *s; } R[] = { { 1000, "m" }, { 900, "cm" }, { 500, "d" }, { 400, "cd" }, { 100, "c" }, { 90, "xc" }, { 50, "l" }, { 40, "xl" }, { 10, "x" }, { 9, "ix" }, { 5, "v" }, { 4, "iv" }, { 1, "i" } };
    char b[24] = "";
    if (strstr(fmt, "Roman") && n > 0 && n < 4000) { for (int i = 0; i < 13; i++) while (n >= R[i].v && strlen(b) < 20) { strcat(b, R[i].s); n -= R[i].v; } }
    else if (strstr(fmt, "Letter") && n > 0) { int k = (n - 1) / 26 + 1; for (int i = 0; i < k && i < 5; i++) { b[i] = (char)('a' + (n - 1) % 26); b[i + 1] = 0; } }
    else if (!strcmp(fmt, "decimalZero")) snprintf(b, sizeof b, "%02d", n);
    else if (strcmp(fmt, "none")) snprintf(b, sizeof b, "%d", n);
    if (!strncmp(fmt, "upper", 5)) for (char *q = b; *q; q++) if (*q >= 'a') *q = (char)(*q - 32);
    strlcat(o, b, cap);
}
static void labels(doc_t *d, para_t **l, int n)
{
    int *cnt = calloc((size_t)d->nab * 9 + 1, sizeof(int));
    char *seen = calloc((size_t)d->nnu + 1, 1);
    for (int k = 0; cnt && seen && k < n; k++) {
        para_t *p = l[k];
        char t[24] = "";
        if (p->pf.num && !p->raw) for (int i = 0; i < d->nnu; i++) if (d->nu[i].id == p->pf.num) {
            const absnum_t *a = &d->ab[d->nu[i].abs];
            int *c = cnt + d->nu[i].abs * 9, lv = p->pf.lvl;
            if (!seen[i]) { seen[i] = 1; for (int q = 0; q < 9; q++) if (d->nu[i].start[q] >= 0) c[q] = -d->nu[i].start[q] - 1; }     /* -(start + 1): begins there */
            for (int q = 0; q < lv; q++) if (c[q] <= 0) c[q] = c[q] < 0 ? -c[q] - 1 : a->l[q].start;
            c[lv] = c[lv] > 0 ? c[lv] + 1 : c[lv] < 0 ? -c[lv] - 1 : a->l[lv].start;
            for (int q = lv + 1; q < 9; q++) c[q] = 0;
            for (const char *s = a->l[lv].text; *s; s++) {
                if (*s == '%' && s[1] >= '1' && s[1] <= '9') { int q = *++s - '1'; number(t, sizeof t, a->l[q].fmt[0] ? a->l[q].fmt : "decimal", c[q]); }
                else { char o[2] = { *s, 0 }; strlcat(t, o, sizeof t); }
            }
            break;
        }
        if (strcmp(t, p->ltext) || p->label != !!t[0]) { strcpy(p->ltext, t); p->label = t[0] != 0; p->wide = 0; }
    }
    free(cnt); free(seen);
}

/* ── lines onto pages ── */
static int hfs(const doc_t *d, int page, int foot) { return d->titlepg && !page ? 2 + foot : foot; }
static int top_of(const doc_t *d, int page) { int h = d->mhead * LU + d->hfh[hfs(d, page, 0)], m = d->mt * LU; return d->nhf[hfs(d, page, 0)] && h > m ? h : m; }
static int bot_of(const doc_t *d, int page) { int h = d->mfoot * LU + d->hfh[hfs(d, page, 1)], m = d->mb * LU; return d->ph * LU - (d->nhf[hfs(d, page, 1)] && h > m ? h : m); }

typedef struct { doc_t *d; int paged, page, y; } flow_t;
static int bottom(const flow_t *f) { return f->paged ? bot_of(f->d, f->page) : 1 << 30; }
static int full(const flow_t *f) { return f->paged ? bot_of(f->d, f->page) - top_of(f->d, f->page) : 1 << 30; }
static void next_page(flow_t *f) { if (f->paged) { f->page++; f->y = top_of(f->d, f->page); } }
static int at_top(const flow_t *f) { return f->paged ? f->y <= top_of(f->d, f->page) : 0; }

static int before(const doc_t *d, para_t **l, int k)          /* above l[k], with what the one before it leaves */
{
    const para_t *p = l[k], *q = k && l[k - 1]->tbl == p->tbl && l[k - 1]->row == p->row && l[k - 1]->cell == p->cell ? l[k - 1] : 0;
    int same = q && q->pf.style == p->pf.style, a = same && p->pf.tight ? 0 : p->pf.before, b = q && !(same && q->pf.tight) ? q->pf.after : 0;
    return (d->sumgap ? a + b : a > b ? a : b) * LU;
}
static int height(const para_t *p) { int h = 0; for (int i = 0; i < p->nln; i++) h += p->ln[i].h; return h; }
static void place(flow_t *f, para_t **l, int k)
{
    para_t *p = l[k];
    int gap = before(f->d, l, k);
    if (p->pf.pagebefore && !p->tbl && !at_top(f)) { next_page(f); gap = p->pf.before * LU; }
    if (at_top(f) && f->page) gap = 0;
    f->y += gap;
    for (int i = 0; i < p->nln;) {
        int n = 0, y = f->y, stop = p->nln;
        for (int j = i; j < p->nln; j++) if (p->ln[j].hard == 2) { stop = j + 1; break; }
        while (i + n < stop && y + p->ln[i + n].h <= bottom(f) + 40) y += p->ln[i + n++].h;
        if (i + n < stop) {                               /* the rest goes on; never one line alone */
            int left = stop - i - n;
            if (left == 1 && n > 1) n--;
            if (n == 1 && stop - i > 1 && !i) n = 0;
            if (!n && at_top(f)) n = 1;
        }
        for (int j = 0; j < n; j++) { p->ln[i + j].page = f->page; p->ln[i + j].y = f->y; f->y += p->ln[i + j].h; }
        i += n;
        if (i < p->nln || (i && p->ln[i - 1].hard == 2)) next_page(f);
    }
}
static int attr_after(const char *s, const char *tag, const char *attr)      /* a number out of kept XML */
{
    const char *q = strstr(s, tag);
    if (!q) return 0;
    const char *e = strchr(q, '>'), *a = strstr(q, attr);
    return a && (!e || a < e) ? atoi(a + strlen(attr)) : 0;
}
static int tbl_x(const doc_t *d, const table_t *t)
{
    int w = 0, room = (d->pw - d->ml - d->mr);
    for (int i = 0; i < t->ncol; i++) w += t->col[i];
    const char *pr = d->s[t->pr], *jc = strstr(pr, "<w:jc ");
    if (jc && !strncmp(jc + 6, "w:val=\"center", 13)) return (d->ml + (room - w) / 2) * LU;
    if (jc && (!strncmp(jc + 6, "w:val=\"right", 12) || !strncmp(jc + 6, "w:val=\"end", 10))) return (d->ml + room - w) * LU;
    return (d->ml + t->x) * LU;
}
static void cell_box(const doc_t *d, const table_t *t, int r, int c, int *x, int *w)
{
    int g = 0, s = 0, e = 0;
    for (int i = 0; i < c; i++) g += t->r[r].c[i].span;
    for (int i = 0; i < g && i < t->ncol; i++) s += t->col[i];
    for (int i = g; i < g + t->r[r].c[c].span && i < t->ncol; i++) e += t->col[i];
    *x = tbl_x(d, t) + s * LU; *w = e * LU;
}
static int lay_table(flow_t *f, para_t **l, int k, int n)
{
    doc_t *d = f->d;
    int id = l[k]->tbl, need_p = -1, need_y = 0;
    table_t *t = &d->tb[id - 1];
    for (int r = 0; r < t->nrow; r++) {
        int e = k, h = 0;
        while (e < n && l[e]->tbl == id && l[e]->row == r) e++;
        const char *pr = d->s[t->r[r].pr];
        int least = attr_after(pr, "<w:trHeight", "w:val=\"") * LU;
        /* each cell's text, and how high it is */
        for (int i = k; i < e;) {
            int c = l[i]->cell, x, w, y = 0, j = i;
            if (c >= t->r[r].n) { i++; continue; }
            cell_box(d, t, r, c, &x, &w);
            for (; j < e && l[j]->cell == c; j++) {
                l[j]->px = x + PAD;
                int in = w - 2 * PAD < 400 ? 400 : w - 2 * PAD;
                if (l[j]->wide != in) lay_para(d, l[j], in);
                y += before(d, l, j) + height(l[j]);
                if (j + 1 == e || l[j + 1]->cell != c) y += l[j]->pf.after * LU;
            }
            if (t->r[r].c[c].vm != 1 && y > h) h = y;
            if (t->r[r].c[c].vm == 1 && y > h && r + 1 == t->nrow) h = y;
            i = j;
        }
        if (h < least) h = least;
        if (h < 10 * LU) h = 240 * LU;
        int fits = f->y + h <= bottom(f);
        if (!fits && !at_top(f) && (h < 1500 * LU || strstr(pr, "<w:cantSplit"))) { next_page(f); fits = f->y + h <= bottom(f); }
        row_t *w = &t->r[r];
        w->p0 = f->page; w->y0 = f->y;
        flow_t end = *f;
        if (fits) end.y += h;
        for (int i = k; i < e;) {
            flow_t g = *f;
            int c = l[i]->cell, j = i;
            for (; j < e && l[j]->cell == c; j++) {
                place(&g, l, j);
            }
            g.y += l[j - 1]->pf.after * LU;
            if (g.y > bottom(&g)) g.y = bottom(&g);
            if (c < w->n && w->c[c].vm == 1 && r + 1 < t->nrow) { if (g.page > need_p || (g.page == need_p && g.y > need_y)) { need_p = g.page; need_y = g.y; } }
            else if (g.page > end.page || (g.page == end.page && g.y > end.y)) { end.page = g.page; end.y = g.y; }
            /* in the middle, or at the bottom of its cell */
            const char *va = c < w->n ? strstr(d->s[w->c[c].pr], "<w:vAlign w:val=\"") : 0;
            if (va && fits && g.page == f->page && !w->c[c].vm) {
                int off = va[17] == 'c' ? (f->y + h - g.y) / 2 : va[17] == 'b' ? f->y + h - g.y : 0;
                if (off > 0) for (int q = i; q < j; q++) for (int m = 0; m < l[q]->nln; m++) l[q]->ln[m].y += off;
            }
            i = j;
        }
        /* a cell over several rows: the last of them is as high as it needs */
        int goes_on = 0;
        if (r + 1 < t->nrow) for (int c = 0; c < t->r[r + 1].n; c++) if (t->r[r + 1].c[c].vm == 2) goes_on = 1;
        if (!goes_on && need_p >= 0) { if (need_p > end.page || (need_p == end.page && need_y > end.y)) { end.page = need_p; end.y = need_y; } need_p = -1; }
        w->p1 = end.page; w->y1 = end.y;
        f->page = end.page; f->y = end.y;
        k = e;
    }
    while (k < n && l[k]->tbl == id) k++;
    return k;
}
static void lay_list(flow_t *f, para_t **l, int n)
{
    doc_t *d = f->d;
    int wide = (d->pw - d->ml - d->mr) * LU;
    labels(d, l, n);
    for (int k = 0; k < n; k++) if (!l[k]->tbl) { l[k]->px = d->ml * LU; if (l[k]->wide != wide) lay_para(d, l[k], wide); }
    for (int k = 0; k < n;) {
        if (l[k]->tbl) {
            if (k && !l[k - 1]->tbl) f->y += l[k - 1]->pf.after * LU;
            k = lay_table(f, l, k, n);
            continue;
        }
        if (f->paged && l[k]->pf.keepnext && !(k && l[k - 1]->pf.keepnext && !l[k - 1]->tbl) && !at_top(f)) {
            int h = 0, j = k;
            for (; j < n && l[j]->pf.keepnext && !l[j]->tbl; j++) h += before(d, l, j) + height(l[j]);
            if (j < n && !l[j]->tbl) { h += before(d, l, j); for (int i = 0; i < 2 && i < l[j]->nln; i++) h += l[j]->ln[i].h; }
            else if (j < n) h += 400 * LU;
            if (f->y + h > bottom(f) && h < full(f)) next_page(f);
        }
        place(f, l, k++);
    }
}
static void lay_hf(doc_t *d, int slot, int page)
{
    flow_t f = { d, 0, 0, 0 };
    g_page = page + 1; g_pages = d->npages ? d->npages : 1;
    for (int i = 0; i < d->nhf[slot]; i++) for (int j = 0; j < d->hf[slot][i]->n; j++)
        if (d->hf[slot][i]->t[j].c == OBJ && (d->ob[d->hf[slot][i]->t[j].o].kind == O_PAGE || d->ob[d->hf[slot][i]->t[j].o].kind == O_PAGES)) d->hf[slot][i]->wide = 0;
    lay_list(&f, d->hf[slot], d->nhf[slot]);
    d->hfh[slot] = f.y;
}
void layout(doc_t *d)
{
    if (d->laid) return;
    for (int i = 0; i < 4; i++) { d->hfh[i] = 0; if (d->nhf[i]) lay_hf(d, i, 0); }
    flow_t f = { d, 1, 0, 0 };
    f.y = top_of(d, 0);
    lay_list(&f, d->p, d->n);
    d->npages = 1;
    for (int k = d->n - 1; k >= 0; k--) if (d->p[k]->nln) { d->npages = d->p[k]->ln[d->p[k]->nln - 1].page + 1; break; }
    if (f.page + 1 > d->npages && f.y > top_of(d, f.page)) d->npages = f.page + 1;
    d->laid = 1;
}

/* ── drawing: the same steps for the screen and for paper ── */
typedef struct { draw_t *g; pdf_t *pdf; int page, dim; int *pics; double x, y; } pen_t;     /* x y: the page's corner in pixels */
static uint32_t tone(const pen_t *e, uint32_t c)
{
    if (!e->dim) return c;                                   /* headers and footers are a little lighter on the screen */
    return ((c >> 16 & 255) + 2 * 255) / 3 * 0 + ((((c >> 16 & 255) * 5 + 255 * 4) / 9) << 16 | (((c >> 8 & 255) * 5 + 255 * 4) / 9) << 8 | ((c & 255) * 5 + 255 * 4) / 9);
}
static void rect(pen_t *e, double x, double y, double w, double h, uint32_t c)
{
    if (e->pdf) { pdf_fill(e->pdf, x / 160, y / 160, w / 160, h / 160, c); return; }
    double z = e->g->z;
    int x0 = (int)floor(e->x + x * z + .5), y0 = (int)floor(e->y + y * z + .5), x1 = (int)floor(e->x + (x + w) * z + .5), y1 = (int)floor(e->y + (y + h) * z + .5);
    v_fill(&e->g->v, x0, y0, x1 > x0 ? x1 - x0 : 1, y1 > y0 ? y1 - y0 : 1, tone(e, c));
}
static void text(pen_t *e, int face, int em, uint32_t color, double x, double y, const uint32_t *s, const double *at, int n)
{
    if (e->pdf) { pdf_text(e->pdf, face, em / 160.0, color, x / 160, y / 160, s, n); return; }
    double z = e->g->z;
    int size = (int)(em * z * 64 + .5), Y = (int)((e->y + y * z) * 64);
    for (int i = 0; i < n; i++) font_draw(&e->g->v, face, s[i], size, (int)((e->x + at[i] * z) * 64), Y, tone(e, color));
}
static void utf_text(pen_t *e, int face, int em, uint32_t color, double x, double y, const char *t)
{
    uint32_t s[40]; double at[40];
    int n = 0;
    const char *p = t, *end = t + strlen(t);
    double w = x;
    while (p < end && n < 40) { s[n] = utf8_next(&p, end); at[n] = w; w += font_adv(face, s[n]) * em / F_EM; n++; }
    text(e, face, em, color, x, y, s, at, n);
}
static void image(pen_t *e, doc_t *d, const obj_t *o, double x, double y)
{
    hv_image *im = img_get(d, o->img);
    double w = o->w * LU, h = o->h * LU;
    if (!im) {
        rect(e, x, y, w, h, 0xEDEFF3);
        utf_text(e, 0, CHIP_EM, 0x7A808C, x + 600, y + h / 2, "picture");
        return;
    }
    if (e->pdf) {
        img_t *m = &d->im[o->img];
        if (e->pics[o->img] < 0) e->pics[o->img] = pdf_image(e->pdf, m->data && m->n > 2 && m->data[0] == 0xFF ? m->data : 0, m->n, im->px, im->w, im->h);
        pdf_draw(e->pdf, e->pics[o->img], x / 160, y / 160, w / 160, h / 160);
        return;
    }
    const view_t *v = &e->g->v;
    double z = e->g->z;
    int X = (int)floor(e->x + x * z + .5), Y = (int)floor(e->y + y * z + .5), W = (int)(w * z + .5), H = (int)(h * z + .5);
    if (W < 1 || H < 1 || Y >= v->y1 || Y + H <= v->y0) return;
    img_t *m = &d->im[o->img];
    const hv_image *s = im;
    if (W <= 1600 && H <= 1600) {
        if (!m->small || m->small->w != W || m->small->h != H) { hv_image_free(m->small); m->small = hv_image_scaled(im, W, H); }
        if (m->small) s = m->small;
    }
    for (int j = 0; j < H; j++) {
        if (Y + j < v->y0 || Y + j >= v->y1) continue;
        const uint32_t *q = s->px + (size_t)(s->h == H ? j : (long long)j * s->h / H) * (size_t)s->w;
        for (int i = X < v->x0 ? v->x0 - X : 0; i < W && X + i < v->x1; i++) { uint32_t c = q[s->w == W ? i : (int)((long long)i * s->w / W)]; v_blend(v, X + i, Y + j, tone(e, c & 0xFFFFFF), (int)(c >> 24)); }
    }
}
static void under(pen_t *e, int kind, double x, double w, double y, int em, uint32_t c)
{
    double t = em / 18.0;
    if (kind == 2) { rect(e, x, y, w, t * .7, c); rect(e, x, y + t * 1.8, w, t * .7, c); return; }
    if (kind == 3) { rect(e, x, y, w, t * 1.8, c); return; }
    if (kind == 4 || kind == 5 || kind == 8 || kind == 6) {
        double s = kind == 4 ? t * 2 : t * 5, on = kind == 4 ? t : t * 3;
        for (double q = floor(x / s) * s; q < x + w; q += s) {
            double a = q < x ? x : q, b = q + on > x + w ? x + w : q + on;
            if (kind == 6) { rect(e, q < x ? x : q, y + (((int)(q / s)) & 1 ? t : 0), s > x + w - q ? x + w - q : s, t * .7, c); continue; }
            if (b > a) rect(e, a, y, b - a, t, c);
        }
        return;
    }
    rect(e, x, y, w, t, c);
}
static void draw_line(pen_t *e, doc_t *d, const para_t *p, const line_t *l, double y, uint32_t back, int s0, int s1, uint32_t sel)
{
    double base = y + l->asc, X = p->px;
    if (p->raw) {
        rect(e, X, y + 400, p->wide, l->h - 800, 0xEEF1F6);
        utf_text(e, 0, CHIP_EM + 160, 0x6A7180, X + 1200, base, "Something Writer cannot show. It stays in the document.");
        if (s1 > s0) rect(e, X, y, 300, l->h, sel);
        return;
    }
    if (l->first && p->pf.shade) back = p->pf.shade;
    walk_t w;
    /* behind the text first: marks, then what is selected */
    for (walk_start(&w, d, p, l); w.i < l->b; w.i++) {
        double cw = walk_w(&w);
        uint32_t m = look(d, p->t[w.i].f)->mark;
        if (m && cw > 0) rect(e, X + w.x, y, cw, l->h, m & 0xFFFFFF);
        w.x += cw;
    }
    if (s1 > s0 && s0 < l->b + l->last && s1 > l->a) {
        int a = char_x(d, p, l, s0 > l->a ? s0 : l->a), b = char_x(d, p, l, s1 < l->b ? s1 : l->b);
        if (s1 > l->b && l->last) b += 700;
        rect(e, X + a, y, b - a, l->h, sel);
    }
    int dark = back && ((back >> 16 & 255) * 3 + (back >> 8 & 255) * 6 + (back & 255)) < 1100;
    if (l->first && p->label) {
        const look_t *k = look(d, p->endf);
        double x = (p->pf.left + p->pf.first) * LU;
        if (p->pf.align == 1 || p->pf.align == 2) x = l->x - txt_w(k->face, k->em, p->ltext) - 800;
        utf_text(e, k->face, k->em, k->color == AUTO ? (dark ? 0xFFFFFF : 0) : k->color, X + x, base, p->ltext);
    }
    uint32_t s[128]; double at[128];
    int n = 0, em0 = 0;
    const look_t *k0 = 0;
    double x0 = 0;
#define FLUSH() do { if (n) text(e, k0->face, em0, k0->color == AUTO ? (dark ? 0xFFFFFF : 0) : k0->color, X + x0, base - k0->up, s, at, n); n = 0; } while (0)
    for (walk_start(&w, d, p, l); w.i < l->b; w.i++) {
        const ch_t *c = &p->t[w.i];
        const look_t *k = look(d, c->f);
        double cw = walk_w(&w);
        uint32_t ink = k->color == AUTO ? (dark ? 0xFFFFFF : 0) : k->color;
        if (!k->hide) {
            if (c->c == OBJ) {
                const obj_t *o = &d->ob[c->o];
                char b[24];
                FLUSH();
                if (o->kind == O_IMG) image(e, d, o, X + w.x, base - o->h * LU);
                else if (o->kind == O_CHIP) { rect(e, X + w.x + 200, base - 1500, cw - 400, 2000, 0xE3E8F1); utf_text(e, 0, CHIP_EM, 0x4A5568, X + w.x + 480, base - 80, o->label); }
                else if (o->kind == O_NOTE) utf_text(e, k->face, k->em * 2 / 3, ink, X + w.x, base - k->em / 3, obj_text(o, b, sizeof b));
                else if (o->kind != O_HIDE) utf_text(e, k->face, k->em, ink, X + w.x, base - k->up, obj_text(o, b, sizeof b));
            } else if (c->c == '\t') {
                FLUSH();
                const tabs_t *t = &d->ts[p->pf.tabs];
                for (int q = 0; q < t->n; q++) if (t->t[q].pos * LU > w.x + 8) {
                    if (!t->t[q].dots) break;
                    int dw = font_adv(k->face, '.') * k->em / F_EM * 5 / 4;
                    for (double z = ceil((w.x + 200) / dw) * dw; dw > 0 && z + dw < w.x + cw; z += dw) utf_text(e, k->face, k->em, ink, X + z, base, ".");
                    break;
                }
            } else if (c->c >= 32 && c->c != 0xAD) {
                int em;
                uint32_t u = shown(k, c->c, &em);
                if (n == 128 || (n && (k != k0 || em != em0))) FLUSH();
                if (!n) { k0 = k; em0 = em; x0 = w.x; }
                s[n] = u; at[n++] = X + w.x;
                if (is_blank(c->c)) FLUSH();
            }
            int tail = is_blank(c->c) && !l->last && w.i + 1 == l->b;
            if (k->under && cw > 0 && !tail && c->c != OBJ) under(e, k->under, X + w.x, cw, base + k->em / 10, k->em, ink);
            if (k->strike && cw > 0 && !tail) rect(e, X + w.x, base - k->up - k->em / 3.6, cw, k->em / 18.0, ink);
        }
        w.x += cw;
    }
    FLUSH();
#undef FLUSH
}
static void tables(pen_t *e, doc_t *d, para_t **l, int n, int page, double dy)
{
    for (int k = 0; k < n; k++) {
        if (!l[k]->tbl || (k && l[k - 1]->tbl == l[k]->tbl)) continue;
        const table_t *t = &d->tb[l[k]->tbl - 1];
        double thick = 80;                                     /* half a point */
        if (t->nrow && (t->r[0].p0 > page || t->r[t->nrow - 1].p1 < page)) continue;
        for (int pass = 0; pass < 2; pass++) for (int r = 0; r < t->nrow; r++) {
            const row_t *w = &t->r[r];
            if (page < w->p0 || page > w->p1) continue;
            double y0 = (page == w->p0 ? w->y0 : top_of(d, page)) + dy, y1 = (page == w->p1 ? w->y1 : bot_of(d, page)) + dy;
            if (page > w->p0 && y1 <= y0) continue;
            for (int c = 0; c < w->n; c++) {
                int x, cw;
                cell_box(d, t, r, c, &x, &cw);
                if (!pass) { if (w->c[c].shade) rect(e, x, y0, cw, y1 - y0, w->c[c].shade & 0xFFFFFF); continue; }
                uint32_t col = 0;
                if (!t->lines) { if (e->pdf) continue; col = 0xD5DAE3; }      /* a table without lines: faint, only while editing */
                if (w->c[c].vm != 2 || page > w->p0) rect(e, x, y0, cw + thick, thick, col);
                rect(e, x, y0, thick, y1 - y0, col); rect(e, x + cw, y0, thick, y1 - y0, col);
                int on = 0;
                if (r + 1 < t->nrow && page == w->p1) for (int q = 0, g = 0, g0 = 0; q < t->r[r + 1].n; q++) { for (int z = g0 = 0; z < c; z++) g0 += w->c[z].span; if (g == g0 && t->r[r + 1].c[q].vm == 2) on = 1; g += t->r[r + 1].c[q].span; }
                if (!on) rect(e, x, y1, cw + thick, thick, col);
            }
        }
    }
}
/* a line above or under a paragraph, or a box around it */
static void border(pen_t *e, doc_t *d, const para_t *p, const line_t *l, double dy, int first, int last)
{
    static const char *const side[4] = { "<w:top ", "<w:bottom ", "<w:left ", "<w:right " };
    const char *b = d->s[p->pf.bdr], *end = strstr(b, "</w:pBdr");
    if (!end) return;
    double x = p->px + p->pf.left * LU, w = p->wide - (p->pf.left + p->pf.right) * LU, y = l->y + dy;
    for (int i = 0; i < 4; i++) {
        const char *q = strstr(b, side[i]), *c;
        if (!q || q > end || !strncmp(strstr(q, "w:val=\"") ? strstr(q, "w:val=\"") + 7 : "", "n", 1)) continue;
        double t = attr_after(b, side[i], "w:sz=\"") * 20.0;
        uint32_t ink = 0;
        if ((c = strstr(q, "w:color=\"")) && c < strchr(q, '>') && c[9] != 'a') ink = (uint32_t)strtoul(c + 9, 0, 16) & 0xFFFFFF;
        if (t < 40) t = 40;
        double s = attr_after(b, side[i], "w:space=\"") * 160.0;
        if (i == 0 && first) rect(e, x, y - s - t, w, t, ink);
        if (i == 1 && last) rect(e, x, y + l->h + s, w, t, ink);
        if (i == 2) rect(e, x - s - t, y, t, l->h, ink);
        if (i == 3) rect(e, x + w + s, y, t, l->h, ink);
    }
}
static void draw_list(pen_t *e, doc_t *d, para_t **l, int n, int page, double dy, pos_t a, pos_t b, uint32_t sel)
{
    tables(e, d, l, n, page, dy);
    for (int k = 0; k < n; k++) {
        para_t *p = l[k];
        if (!p->nln || p->ln[0].page > page || p->ln[p->nln - 1].page < page) { if (p->nln && p->ln[0].page > page && !p->tbl) break; continue; }
        int s0 = 0, s1 = 0;
        if (k >= a.p && k <= b.p && (a.p != b.p || a.i != b.i)) { s0 = k == a.p ? a.i : 0; s1 = k == b.p ? b.i : p->n + 1; }
        uint32_t back = 0;
        if (p->tbl) { const row_t *w = &d->tb[p->tbl - 1].r[p->row]; if (p->cell < w->n) back = w->c[p->cell].shade; }
        for (int i = 0; i < p->nln; i++) {
            const line_t *q = &p->ln[i];
            if (q->page != page) continue;
            if (!e->pdf) { double y = e->y + (q->y + dy) * e->g->z; if (y > e->g->v.y1 || y + q->h * e->g->z < e->g->v.y0) continue; }
            if (p->pf.shade) rect(e, p->px + p->pf.left * LU, q->y + dy, p->wide - (p->pf.left + p->pf.right) * LU, q->h, p->pf.shade & 0xFFFFFF);
            draw_line(e, d, p, q, q->y + dy, back, s0, s1, sel);
            if ((!i || i + 1 == p->nln) && p->pf.bdr) border(e, d, p, q, dy, !i, i + 1 == p->nln);
        }
    }
}
static void draw_page(pen_t *e, doc_t *d, int page, uint32_t sel)
{
    pos_t none = { 0, 0 }, a = none, b = none;
    for (int foot = 0; foot < 2; foot++) {
        int s = hfs(d, page, foot);
        if (!d->nhf[s]) continue;
        lay_hf(d, s, page);
        e->dim = !e->pdf;
        draw_list(e, d, d->hf[s], d->nhf[s], 0, foot ? d->ph * LU - d->mfoot * LU - d->hfh[s] : d->mhead * LU, none, none, 0);
        e->dim = 0;
    }
    g_page = page + 1; g_pages = d->npages;
    if (sel) sel_get(d, &a, &b);
    draw_list(e, d, d->p, d->n, page, 0, a, b, sel);
}

int page_y(const draw_t *g, int page) { return g->oy + page * ((int)(g->d->ph * LU * g->z) + GAP); }
void draw_pages(draw_t *g)
{
    doc_t *d = g->d;
    layout(d);
    int w = (int)(d->pw * LU * g->z), h = (int)(d->ph * LU * g->z);
    for (int i = 0; i < d->npages; i++) {
        int y = page_y(g, i);
        if (y > g->v.y1 || y + h < g->v.y0) continue;
        for (int s = 6; s; s--) {                            /* a soft shadow */
            int a = 14 - 2 * s;
            for (int k = -s; k < w + s; k++) { v_blend(&g->v, g->ox + k, y + h + s - 1, 0, a); v_blend(&g->v, g->ox + k, y - s, 0, a / 2); }
            for (int k = -s; k < h + s; k++) { v_blend(&g->v, g->ox - s, y + k, 0, a * 2 / 3); v_blend(&g->v, g->ox + w + s - 1, y + k, 0, a * 2 / 3); }
        }
        v_fill(&g->v, g->ox, y, w, h, 0xFFFFFF);
        pen_t e = { g, 0, i, 0, 0, g->ox, y };
        view_t was = g->v;
        if (g->v.x0 < g->ox) g->v.x0 = g->ox;
        if (g->v.x1 > g->ox + w) g->v.x1 = g->ox + w;
        if (g->v.y0 < y) g->v.y0 = y;
        if (g->v.y1 > y + h) g->v.y1 = y + h;
        draw_page(&e, d, i, g->sel);
        int pg, x, cy, ch;
        if (g->caret && !has_sel(d) && caret_at(d, d->c, &pg, &x, &cy, &ch) && pg == i) {
            int W = g->z * 160 * 1.2 > 1.6 ? 2 : 1;
            v_fill(&g->v, (int)(g->ox + x * g->z), (int)(y + cy * g->z), W, (int)(ch * g->z) + 1, 0x111827);
        }
        g->v = was;
    }
}
int caret_at(doc_t *d, pos_t c, int *page, int *x, int *y, int *h)
{
    layout(d);
    if (c.p >= d->n) return 0;
    const para_t *p = d->p[c.p];
    if (!p->nln) return 0;
    const line_t *l = &p->ln[line_of(p, c.i)];
    int f = g_next_fmt >= 0 ? g_next_fmt : p->n ? p->t[c.i ? c.i - 1 : 0].f : p->endf;
    const look_t *k = look(d, f);
    *page = l->page;
    *x = p->px + (p->raw ? 0 : char_x(d, p, l, c.i));
    *y = l->y + l->asc - k->up - k->asc; *h = k->asc + k->desc;
    if (p->raw) { *y = l->y; *h = l->h; }
    return 1;
}
int obj_rect(draw_t *g, pos_t c, int *x, int *y, int *w, int *h)
{
    doc_t *d = g->d;
    if (c.p >= d->n || c.i >= d->p[c.p]->n || d->p[c.p]->t[c.i].c != OBJ) return 0;
    const para_t *p = d->p[c.p];
    const obj_t *o = &d->ob[p->t[c.i].o];
    layout(d);
    if (o->kind != O_IMG || !p->nln) return 0;
    const line_t *l = &p->ln[line_of(p, c.i)];
    *w = (int)(o->w * LU * g->z + .5); *h = (int)(o->h * LU * g->z + .5);
    *x = (int)(g->ox + (p->px + char_x(d, p, l, c.i)) * g->z + .5);
    *y = (int)(page_y(g, l->page) + (l->y + l->asc - o->h * LU) * g->z + .5);
    return 1;
}
pos_t pos_at(draw_t *g, int x, int y)
{
    doc_t *d = g->d;
    pos_t r = { 0, 0 };
    layout(d);
    int page = 0;
    while (page + 1 < d->npages && y >= page_y(g, page + 1) - GAP / 2) page++;
    double X = (x - g->ox) / g->z, Y = (y - page_y(g, page)) / g->z, best = 1e18;
    int ln = 0;
    for (int k = 0; k < d->n; k++) {
        const para_t *p = d->p[k];
        for (int i = 0; i < p->nln; i++) {
            const line_t *l = &p->ln[i];
            if (l->page != page) continue;
            double dy = Y < l->y ? l->y - Y : Y > l->y + l->h ? Y - l->y - l->h : 0, x0 = p->px - (p->tbl ? PAD : 0), x1 = p->px + p->wide + (p->tbl ? PAD : 0);
            double dx = X < x0 ? x0 - X : X > x1 ? X - x1 : 0;
            if (dy * 3 + dx < best) { best = dy * 3 + dx; r.p = k; ln = i; }
        }
    }
    const para_t *p = d->p[r.p];
    r.i = pos_on_line(d, p, ln, (int)X - p->px);
    return r;
}
void doc_pdf(doc_t *d, sb_t *out, const char *title)
{
    static pdf_t f;
    pen_t e; memset(&e, 0, sizeof e);
    layout(d);
    pdf_begin(&f);
    e.pdf = &f;
    if (!(e.pics = malloc(sizeof(int) * (size_t)(d->nim + 1)))) return;
    for (int i = 0; i < d->nim; i++) e.pics[i] = -1;
    for (int i = 0; i < d->npages; i++) { pdf_page(&f, d->pw / 20.0, d->ph / 20.0); draw_page(&e, d, i, 0); }
    if (pdf_end(&f, title)) { *out = f.out; memset(&f.out, 0, sizeof f.out); }
    pdf_free(&f);
    free(e.pics);
}

/* paint.c -- drawing slides, into pixels or into a PDF. Shapes are outlines
   (path_t) filled by one routine, so turning, flipping and see-through
   colours work for all of them. */
#include "deck.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

void mat_pt(const mat_t *m, double x, double y, double *X, double *Y) { *X = m->a * x + m->c * y + m->e; *Y = m->b * x + m->d * y + m->f; }
mat_t mat_inv(const mat_t *m)
{
    double k = m->a * m->d - m->b * m->c;
    if (fabs(k) < 1e-30) k = 1e-30;
    mat_t r = { m->d / k, -m->b / k, -m->c / k, m->a / k, 0, 0 };
    r.e = -(r.a * m->e + r.c * m->f); r.f = -(r.b * m->e + r.d * m->f);
    return r;
}
static mat_t mul(const mat_t *p, const mat_t *q)           /* first q, then p */
{
    mat_t r = { p->a * q->a + p->c * q->b, p->b * q->a + p->d * q->b, p->a * q->c + p->c * q->d, p->b * q->c + p->d * q->d, p->a * q->e + p->c * q->f + p->e, p->b * q->e + p->d * q->f + p->f };
    return r;
}
static mat_t box_mat(double x, double y, double w, double h, int rot, int fh, int fv)     /* from a box's own corner, 0 to w and h, to where it stands */
{
    double a = rot / 60000.0 * M_PI / 180, c = rot % 5400000 ? cos(a) : (double[]){ 1, 0, -1, 0 }[rot / 5400000 % 4], s = rot % 5400000 ? sin(a) : (double[]){ 0, 1, 0, -1 }[rot / 5400000 % 4], sx = fh ? -1 : 1, sy = fv ? -1 : 1;
    mat_t m = { c * sx, s * sx, -s * sy, c * sy, 0, 0 };
    m.e = x + w / 2 - (m.a * w / 2 + m.c * h / 2); m.f = y + h / 2 - (m.b * w / 2 + m.d * h / 2);
    return m;
}
mat_t shape_mat(const look_t *k, double z, double x, double y)
{
    mat_t s = { z, 0, 0, z, x, y }, b = box_mat(k->x, k->y, k->w, k->h, k->rot, 0, 0);
    return mul(&s, &b);
}

/* ── outlines ── */
typedef struct { double *xy; int n, cap; int *len, nc, cc; } path_t;     /* nc pieces of len points */
static void p_begin(path_t *p) { if (p->nc == p->cc) { int c = p->cc ? p->cc * 2 : 8; int *q = realloc(p->len, sizeof(int) * (size_t)c); if (!q) return; p->len = q; p->cc = c; } p->len[p->nc++] = 0; }
static void p_add(path_t *p, double x, double y)
{
    if (!p->nc) p_begin(p);
    if (p->n == p->cap) { int c = p->cap ? p->cap * 2 : 64; double *q = realloc(p->xy, sizeof(double) * 2 * (size_t)c); if (!q) return; p->xy = q; p->cap = c; }
    p->xy[2 * p->n] = x; p->xy[2 * p->n++ + 1] = y; p->len[p->nc - 1]++;
}
static void p_free(path_t *p) { free(p->xy); free(p->len); memset(p, 0, sizeof *p); }
static void p_arc(path_t *p, double cx, double cy, double rx, double ry, double a0, double sweep)      /* degrees, clockwise */
{
    int n = (int)(fabs(sweep) / 6) + 2;
    for (int i = 0; i <= n; i++) { double a = (a0 + sweep * i / n) * M_PI / 180; p_add(p, cx + rx * cos(a), cy + ry * sin(a)); }
}
static void p_curve(path_t *p, double x0, double y0, double x1, double y1, double x2, double y2, double x3, double y3)
{
    for (int i = 1; i <= 16; i++) { double t = i / 16.0, u = 1 - t, a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t; p_add(p, a * x0 + b * x1 + c * x2 + d * x3, a * y0 + b * y1 + c * y2 + d * y3); }
}
static void p_poly(path_t *p, const double *q, int n, double w, double h) { p_begin(p); for (int i = 0; i < n; i++) p_add(p, q[2 * i] * w, q[2 * i + 1] * h); }
static void p_round(path_t *p, double w, double h, double r) { p_begin(p); p_arc(p, r, r, r, r, 180, 90); p_arc(p, w - r, r, r, r, 270, 90); p_arc(p, w - r, h - r, r, r, 0, 90); p_arc(p, r, h - r, r, r, 90, 90); }
static void p_star(path_t *p, double w, double h, int n, double in) { p_begin(p); for (int i = 0; i < 2 * n; i++) { double a = -M_PI / 2 + i * M_PI / n, r = i & 1 ? in : 1; p_add(p, w / 2 + w / 2 * r * cos(a), h / 2 + h / 2 * r * sin(a)); } }

/* the preset shapes, in a box of w by h. Returns 1: an open line, 2: a line on a filled shape */
static int geometry(path_t *p, const look_t *k, double w, double h)
{
    double m = w < h ? w : h;
#define A(i, d) ((k->nadj > (i) ? k->adj[i] : (d)) / 100000.0)
#define POLY(...) do { const double q_[] = { __VA_ARGS__ }; p_poly(p, q_, (int)(sizeof q_ / sizeof q_[0]) / 2, w, h); } while (0)
    const char *g = k->geom >= 0 && k->geom < NGEO ? GEO[k->geom] : "rect";
#define IS(n) !strcmp(g, n)
    if (IS("rect") || IS("foldedCorner") || IS("bevel")) { POLY(0, 0, 1, 0, 1, 1, 0, 1); return 0; }
    if (IS("roundRect")) { double r = A(0, 16667); p_round(p, w, h, (r < 0 ? 0 : r > .5 ? .5 : r) * m); return 0; }
    if (IS("round2SameRect")) { double r = A(0, 16667) * m; p_begin(p); p_arc(p, r, r, r, r, 180, 90); p_arc(p, w - r, r, r, r, 270, 90); p_add(p, w, h); p_add(p, 0, h); return 0; }
    if (IS("ellipse")) { p_begin(p); int n = 72; for (int i = 0; i < n; i++) { double a = i * 2 * M_PI / n; p_add(p, w / 2 + w / 2 * cos(a), h / 2 + h / 2 * sin(a)); } return 0; }
    if (IS("triangle")) { double t = A(0, 50000); POLY(t, 0, 1, 1, 0, 1); return 0; }
    if (IS("rtTriangle")) { POLY(0, 0, 1, 1, 0, 1); return 0; }
    if (IS("diamond")) { POLY(.5, 0, 1, .5, .5, 1, 0, .5); return 0; }
    if (IS("parallelogram")) { double t = A(0, 25000) * m / w; POLY(t, 0, 1, 0, 1 - t, 1, 0, 1); return 0; }
    if (IS("trapezoid")) { double t = A(0, 25000) * m / w; POLY(t, 0, 1 - t, 0, 1, 1, 0, 1); return 0; }
    if (IS("pentagon")) { POLY(.5, 0, 1, .382, .809, 1, .191, 1, 0, .382); return 0; }
    if (IS("hexagon")) { double t = A(0, 25000) * m / w; POLY(0, .5, t, 0, 1 - t, 0, 1, .5, 1 - t, 1, t, 1); return 0; }
    if (IS("octagon")) { double t = A(0, 29289), a = t * m / w, b = t * m / h; POLY(a, 0, 1 - a, 0, 1, b, 1, 1 - b, 1 - a, 1, a, 1, 0, 1 - b, 0, b); return 0; }
    if (IS("star4")) { p_star(p, w, h, 4, A(0, 12500) * 2); return 0; }
    if (IS("star5")) { p_star(p, w, h, 5, .382); return 0; }
    if (IS("star6")) { p_star(p, w, h, 6, .577); return 0; }
    if (IS("sun")) {
        p_begin(p); p_arc(p, w / 2, h / 2, w * .25, h * .25, 0, 354);
        for (int i = 0; i < 8; i++) { double a = i * M_PI / 4; p_begin(p); p_add(p, w / 2 + w * .5 * cos(a), h / 2 + h * .5 * sin(a)); p_add(p, w / 2 + w * .33 * cos(a + .22), h / 2 + h * .33 * sin(a + .22)); p_add(p, w / 2 + w * .33 * cos(a - .22), h / 2 + h * .33 * sin(a - .22)); }
        return 0;
    }
    if (IS("rightArrow") || IS("leftArrow")) {
        double a = A(0, 50000) / 2, b = A(1, 50000) * m / w; if (b > 1) b = 1;
        if (g[0] == 'r') POLY(0, .5 - a, 1 - b, .5 - a, 1 - b, 0, 1, .5, 1 - b, 1, 1 - b, .5 + a, 0, .5 + a); else POLY(1, .5 - a, b, .5 - a, b, 0, 0, .5, b, 1, b, .5 + a, 1, .5 + a);
        return 0;
    }
    if (IS("upArrow") || IS("downArrow")) {
        double a = A(0, 50000) / 2, b = A(1, 50000) * m / h; if (b > 1) b = 1;
        if (g[0] == 'd') POLY(.5 - a, 0, .5 - a, 1 - b, 0, 1 - b, .5, 1, 1, 1 - b, .5 + a, 1 - b, .5 + a, 0); else POLY(.5 - a, 1, .5 - a, b, 0, b, .5, 0, 1, b, .5 + a, b, .5 + a, 1);
        return 0;
    }
    if (IS("leftRightArrow")) { double a = A(0, 50000) / 2, b = A(1, 50000) * m / w; if (b > .5) b = .5; POLY(0, .5, b, 0, b, .5 - a, 1 - b, .5 - a, 1 - b, 0, 1, .5, 1 - b, 1, 1 - b, .5 + a, b, .5 + a, b, 1); return 0; }
    if (IS("upDownArrow")) { double a = A(0, 50000) / 2, b = A(1, 50000) * m / h; if (b > .5) b = .5; POLY(.5, 0, 1, b, .5 + a, b, .5 + a, 1 - b, 1, 1 - b, .5, 1, 0, 1 - b, .5 - a, 1 - b, .5 - a, b, 0, b); return 0; }
    if (IS("chevron")) { double t = A(0, 50000) * m / w; if (t > 1) t = 1; POLY(0, 0, 1 - t, 0, 1, .5, 1 - t, 1, 0, 1, t, .5); return 0; }
    if (IS("homePlate")) { double t = A(0, 50000) * m / w; if (t > 1) t = 1; POLY(0, 0, 1 - t, 0, 1, .5, 1 - t, 1, 0, 1); return 0; }
    if (IS("plus")) { double t = A(0, 25000), a = t * m / w, b = t * m / h; POLY(a, 0, 1 - a, 0, 1 - a, b, 1, b, 1, 1 - b, 1 - a, 1 - b, 1 - a, 1, a, 1, a, 1 - b, 0, 1 - b, 0, b, a, b); return 0; }
    if (IS("wedgeRectCallout") || IS("wedgeRoundRectCallout") || IS("wedgeEllipseCallout")) {
        double tx = w / 2 + A(0, -20833) * w, ty = h / 2 + A(1, 62500) * h;
        if (g[5] == 'E') {
            double a = atan2((ty - h / 2) / h, (tx - w / 2) / w) * 180 / M_PI;
            p_begin(p); p_arc(p, w / 2, h / 2, w / 2, h / 2, a + 11, 338); p_add(p, tx, ty);
            return 0;
        }
        double r = g[5] == 'R' && g[6] == 'o' ? A(2, 16667) * m : 0, dx = tx - w / 2, dy = ty - h / 2;
        int side = fabs(dy) * w > fabs(dx) * h ? (dy > 0 ? 2 : 0) : dx > 0 ? 1 : 3;           /* the point grows out of this side */
        double f0 = (side & 1 ? dy : dx) < 0 ? 1 / 6. : 7 / 12., f1 = f0 + .25;
        p_begin(p);
        if (r > 0) p_arc(p, r, r, r, r, 180, 90); else p_add(p, 0, 0);
        if (side == 0) { p_add(p, f0 * w, 0); p_add(p, tx, ty); p_add(p, f1 * w, 0); }
        if (r > 0) p_arc(p, w - r, r, r, r, 270, 90); else p_add(p, w, 0);
        if (side == 1) { p_add(p, w, f0 * h); p_add(p, tx, ty); p_add(p, w, f1 * h); }
        if (r > 0) p_arc(p, w - r, h - r, r, r, 0, 90); else p_add(p, w, h);
        if (side == 2) { p_add(p, f1 * w, h); p_add(p, tx, ty); p_add(p, f0 * w, h); }
        if (r > 0) p_arc(p, r, h - r, r, r, 90, 90); else p_add(p, 0, h);
        if (side == 3) { p_add(p, 0, f1 * h); p_add(p, tx, ty); p_add(p, 0, f0 * h); }
        return 0;
    }
    if (IS("cloud")) {
        static const double c[][5] = { { .30, .30, .20, 130, 175 }, { .56, .22, .19, 200, 150 }, { .80, .36, .19, 250, 150 }, { .82, .66, .18, 310, 150 }, { .55, .78, .21, 10, 150 }, { .25, .72, .20, 60, 150 }, { .14, .50, .14, 100, 170 } };
        p_begin(p);
        for (int i = 0; i < 7; i++) p_arc(p, c[i][0] * w, c[i][1] * h, c[i][2] * w, c[i][2] * h * 1.05, c[i][3], c[i][4]);
        return 0;
    }
    if (IS("heart")) { p_begin(p); p_add(p, w / 2, h / 4); p_curve(p, w / 2, h / 4, w * .708, -h / 3, w * 1.52, h / 4, w / 2, h); p_curve(p, w / 2, h, -w * .52, h / 4, w * .292, -h / 3, w / 2, h / 4); return 0; }
    if (IS("teardrop")) { p_begin(p); p_arc(p, w / 2, h / 2, w / 2, h / 2, 0, 270); p_add(p, w, 0); return 0; }
    if (IS("lightningBolt")) { POLY(.392, 0, .594, .281, .511, .316, .773, .561, .690, .600, 1, 1, .461, .642, .568, .595, .232, .426, .366, .373, 0, .180); return 0; }
    if (IS("donut")) { double r = A(0, 25000) * m; p_begin(p); p_arc(p, w / 2, h / 2, w / 2, h / 2, 0, 360); p_begin(p); p_arc(p, w / 2, h / 2, w / 2 - r, h / 2 - r, 360, -360); return 0; }
    if (IS("frame")) { double r = A(0, 12500) * m; POLY(0, 0, 1, 0, 1, 1, 0, 1); p_begin(p); p_add(p, r, r); p_add(p, r, h - r); p_add(p, w - r, h - r); p_add(p, w - r, r); return 0; }
    if (IS("can")) { double r = A(0, 25000) * m / 2; p_begin(p); p_arc(p, w / 2, r, w / 2, r, 180, 180); p_arc(p, w / 2, h - r, w / 2, r, 0, 180); p_begin(p); p_arc(p, w / 2, r, w / 2, r, 0, 180); return 2; }
    if (IS("cube")) { double r = A(0, 25000) * m; p_begin(p); p_add(p, 0, r); p_add(p, r, 0); p_add(p, w, 0); p_add(p, w, h - r); p_add(p, w - r, h); p_add(p, 0, h); p_begin(p); p_add(p, 0, r); p_add(p, w - r, r); p_add(p, w, 0); p_begin(p); p_add(p, w - r, r); p_add(p, w - r, h); return 2; }
    if (IS("pie")) { double a = (k->nadj > 0 ? k->adj[0] : 0) / 60000.0, b = (k->nadj > 1 ? k->adj[1] : 16200000) / 60000.0, s = b - a; if (s <= 0) s += 360; p_begin(p); p_add(p, w / 2, h / 2); p_arc(p, w / 2, h / 2, w / 2, h / 2, a, s); return 0; }
    if (IS("blockArc")) { double a = (k->nadj > 0 ? k->adj[0] : 10800000) / 60000.0, b = (k->nadj > 1 ? k->adj[1] : 0) / 60000.0, t = A(2, 25000) * m, s = b - a; if (s <= 0) s += 360; p_begin(p); p_arc(p, w / 2, h / 2, w / 2, h / 2, a, s); p_arc(p, w / 2, h / 2, w / 2 - t, h / 2 - t, a + s, -s); return 0; }
    if (IS("arc")) { double a = (k->nadj > 0 ? k->adj[0] : 16200000) / 60000.0, b = (k->nadj > 1 ? k->adj[1] : 0) / 60000.0, s = b - a; if (s <= 0) s += 360; p_begin(p); p_arc(p, w / 2, h / 2, w / 2, h / 2, a, s); return 1; }
    p_begin(p);
    if (IS("leftBracket") || IS("rightBracket")) { double r = A(0, 8333) * m; if (g[0] == 'l') { p_arc(p, w, r, w, r, 270, -90); p_arc(p, w, h - r, w, r, 180, -90); } else { p_arc(p, 0, r, w, r, 270, 90); p_arc(p, 0, h - r, w, r, 0, 90); } return 1; }
    if (IS("leftBrace") || IS("rightBrace")) {
        double r = A(0, 8333) * m, y = A(1, 50000) * h, x = w / 2;
        if (g[0] == 'l') { p_arc(p, w, r, x, r, 270, -90); p_arc(p, 0, y - r, x, r, 0, 90); p_arc(p, 0, y + r, x, r, 270, 90); p_arc(p, w, h - r, x, r, 180, -90); }
        else { p_arc(p, 0, r, x, r, 270, 90); p_arc(p, w, y - r, x, r, 180, -90); p_arc(p, w, y + r, x, r, 270, -90); p_arc(p, 0, h - r, x, r, 0, 90); }
        return 1;
    }
    p_add(p, 0, 0);
    if (IS("bentConnector3")) { double t = A(0, 50000) * w; p_add(p, t, 0); p_add(p, t, h); }
    if (IS("curvedConnector3")) { double t = A(0, 50000) * w; p_curve(p, 0, 0, t / 2, 0, t, h / 4, t, h / 2); p_curve(p, t, h / 2, t, h * .75, t + (w - t) / 2, h, w, h); return 1; }
    p_add(p, w, h);
    return 1;
}
static int custom(path_t *p, raw_t x, double w, double h)   /* a:custGeom; guides with formulas are not worked out */
{
    xdoc_t d;
    int open = 0;
    char v[24];
    if (!xml_parse(&d, x.s, (size_t)x.n)) return -1;
    for (const xn_t *q = xml_kid(xml_kid(d.root, "a:pathLst"), "a:path"); q; q = xml_next(q, "a:path")) {
        double pw = (double)xml_int(q, "w", 0), ph = (double)xml_int(q, "h", 0), sx = pw > 0 ? w / pw : 1, sy = ph > 0 ? h / ph : 1, x0 = 0, y0 = 0, pt[8];
        for (const xn_t *k = q->kid; k; k = k->next) {
            int n = 0;
            for (const xn_t *t = xml_kid(k, "a:pt"); t && n < 4; t = xml_next(t, "a:pt"), n++) {
                xml_attr(t, "x", v, sizeof v); pt[2 * n] = !strcmp(v, "r") ? w : !strcmp(v, "hc") ? w / 2 : atof(v) * sx;
                xml_attr(t, "y", v, sizeof v); pt[2 * n + 1] = !strcmp(v, "b") ? h : !strcmp(v, "vc") ? h / 2 : atof(v) * sy;
            }
            if (xml_is(k, "a:moveTo") && n) { p_begin(p); open++; p_add(p, pt[0], pt[1]); }
            else if (xml_is(k, "a:lnTo") && n) p_add(p, pt[0], pt[1]);
            else if (xml_is(k, "a:cubicBezTo") && n == 3) p_curve(p, x0, y0, pt[0], pt[1], pt[2], pt[3], pt[4], pt[5]);
            else if (xml_is(k, "a:quadBezTo") && n == 2) p_curve(p, x0, y0, x0 + (pt[0] - x0) * 2 / 3, y0 + (pt[1] - y0) * 2 / 3, pt[2] + (pt[0] - pt[2]) * 2 / 3, pt[3] + (pt[1] - pt[3]) * 2 / 3, pt[2], pt[3]);
            else if (xml_is(k, "a:arcTo")) {
                double wr = (double)xml_int(k, "wR", 0) * sx, hr = (double)xml_int(k, "hR", 0) * sy, a = (double)xml_int(k, "stAng", 0) / 60000, s = (double)xml_int(k, "swAng", 0) / 60000;
                p_arc(p, x0 - wr * cos(a * M_PI / 180), y0 - hr * sin(a * M_PI / 180), wr, hr, a, s);
            } else if (xml_is(k, "a:close")) open = 0;
            if (p->n) { x0 = p->xy[2 * p->n - 2]; y0 = p->xy[2 * p->n - 1]; }
        }
    }
    xml_free(&d);
    return p->n < 2 ? -1 : open && p->nc == 1 ? 1 : 0;
}

/* ── filling: four lines a pixel, the ends of each exact ── */
typedef uint32_t (*shade_t)(void *u, int x, int y);        /* 0xAARRGGBB at a pixel */
typedef struct { double x0, y0, x1, y1; int dir; } edge_t;
typedef struct { double x; int dir; } cross_t;
static int by_y(const void *a, const void *b) { double p = ((const edge_t *)a)->y0, q = ((const edge_t *)b)->y0; return p < q ? -1 : p > q; }
static inline uint32_t over(uint32_t u, uint32_t o, uint32_t a)       /* a: 0..256 */
{
    uint32_t rb = ((o & 0xFF00FFu) * a + (u & 0xFF00FFu) * (256 - a)) >> 8, g = ((o & 0xFF00u) * a + (u & 0xFF00u) * (256 - a)) >> 8;
    return (rb & 0xFF00FFu) | (g & 0xFF00u);
}
static void fill(const view_t *v, const double *xy, const int *len, int nc, int evenodd, uint32_t argb, shade_t sh, void *u)
{
    int n = 0, ne = 0;
    for (int i = 0; i < nc; i++) n += len[i];
    if (n < 2 || v->x1 <= v->x0) return;
    edge_t *e = malloc(sizeof *e * (size_t)(n + 1));
    cross_t *cr = malloc(sizeof *cr * (size_t)(n + 1));
    float *cov = calloc((size_t)(v->x1 - v->x0) + 3, sizeof *cov);
    double top = 1e18, bot = -1e18;
    if (!e || !cr || !cov) goto out;
    for (int c = 0, at = 0; c < nc; at += len[c++]) for (int i = 0; i < len[c]; i++) {
        const double *a = xy + 2 * (at + i), *b = xy + 2 * (at + (i + 1) % len[c]);
        if (a[1] == b[1]) continue;
        edge_t *q = &e[ne++];
        if (a[1] < b[1]) { q->x0 = a[0]; q->y0 = a[1]; q->x1 = b[0]; q->y1 = b[1]; q->dir = 1; } else { q->x0 = b[0]; q->y0 = b[1]; q->x1 = a[0]; q->y1 = a[1]; q->dir = -1; }
        if (q->y0 < top) top = q->y0;
        if (q->y1 > bot) bot = q->y1;
    }
    qsort(e, (size_t)ne, sizeof *e, by_y);
    int y0 = top < v->y0 ? v->y0 : (int)floor(top), y1 = bot > v->y1 ? v->y1 : (int)ceil(bot), W = v->x1 - v->x0, first = 0;
    for (int y = y0; y < y1; y++) {
        int lo = W, hi = -1;
        while (first < ne && e[first].y1 <= y) first++;
        for (int s = 0; s < 4; s++) {
            double Y = y + (s + .5) / 4;
            int k = 0;
            for (int i = first; i < ne && e[i].y0 <= Y; i++) if (e[i].y1 > Y) {
                double x = e[i].x0 + (e[i].x1 - e[i].x0) * (Y - e[i].y0) / (e[i].y1 - e[i].y0);
                int j = k++;
                while (j && cr[j - 1].x > x) { cr[j] = cr[j - 1]; j--; }
                cr[j].x = x; cr[j].dir = e[i].dir;
            }
            int wn = 0;
            for (int i = 0; i + 1 < k; i++) {
                wn += evenodd ? 1 : cr[i].dir;
                if (evenodd ? !(wn & 1) : !wn) continue;
                double a = cr[i].x - v->x0, b = cr[i + 1].x - v->x0;
                if (a < 0) a = 0;
                if (b > W) b = W;
                if (b <= a) continue;
                int ia = (int)a, ib = (int)b;
                if (ia < lo) lo = ia;
                if (ib > hi) hi = ib;
                /* cov holds differences: added up from the left they are the coverage */
                if (ia == ib) { cov[ia] += (float)(b - a); cov[ia + 1] -= (float)(b - a); }
                else { double fa = ia + 1 - a, fb = b - ib; cov[ia] += (float)fa; cov[ia + 1] += (float)(1 - fa); cov[ib] += (float)(fb - 1); cov[ib + 1] -= (float)fb; }
            }
        }
        if (hi < 0) continue;
        uint32_t *d = v->px + (size_t)y * (size_t)v->w + v->x0;
        float acc = 0;
        for (int x = lo; x <= hi + 1; x++) {
            acc += cov[x]; cov[x] = 0;
            if (x >= W || acc < .004f) continue;
            uint32_t c = sh ? sh(u, x + v->x0, y) : argb;
            uint32_t a = (uint32_t)((c >> 24) * (acc > 4 ? 4 : acc) * (256 / 4 / 255.f) + .5f);
            d[x] = a >= 256 ? c & 0xFFFFFF : over(d[x], c, a);
        }
    }
out:
    free(e); free(cr); free(cov);
}
void fill_poly(const view_t *v, const double *xy, const int *len, int n, int evenodd, uint32_t argb) { fill(v, xy, len, n, evenodd, argb, 0, 0); }

/* ── what a shape is filled with ── */
typedef struct { mat_t inv; double w, h, dx, dy, lo, len; int path, n; double pos[6]; uint32_t c[6], tab[257]; const hv_image *im; int tile, alpha; double crop[4]; } paint_t;
static uint32_t between(uint32_t a, uint32_t b, double t)
{
    uint32_t r = 0;
    for (int i = 0; i < 32; i += 8) r |= (uint32_t)((a >> i & 255) * (1 - t) + (b >> i & 255) * t + .5) << i;
    return r;
}
static uint32_t sh_grad(void *u, int x, int y)
{
    paint_t *p = u;
    double X, Y, t;
    mat_pt(&p->inv, x + .5, y + .5, &X, &Y);
    if (p->path) { double a = (X - p->w / 2) / (p->w / 2), b = (Y - p->h / 2) / (p->h / 2); t = sqrt(a * a + b * b) / 1.4142; }
    else t = (X * p->dx + Y * p->dy - p->lo) / p->len;
    return p->tab[t <= 0 ? 0 : t >= 1 ? 256 : (int)(t * 256)];
}
static uint32_t sample(const hv_image *im, double x, double y)     /* between four pixels */
{
    x -= .5; y -= .5;
    int xi = (int)floor(x), yi = (int)floor(y), fx = (int)((x - xi) * 256), fy = (int)((y - yi) * 256);
    uint32_t c[4];
    for (int k = 0; k < 4; k++) { int a = xi + (k & 1), b = yi + (k >> 1); a = a < 0 ? 0 : a >= im->w ? im->w - 1 : a; b = b < 0 ? 0 : b >= im->h ? im->h - 1 : b; c[k] = im->px[b * im->w + a]; }
    uint32_t r = 0;
    for (int i = 0; i < 32; i += 8) { int t = (int)(c[0] >> i & 255) * (256 - fx) + (int)(c[1] >> i & 255) * fx, b = (int)(c[2] >> i & 255) * (256 - fx) + (int)(c[3] >> i & 255) * fx; r |= (uint32_t)((t * (256 - fy) + b * fy) >> 16) << i; }
    return r;
}
static uint32_t sh_image(void *u, int x, int y)
{
    paint_t *p = u;
    double X, Y;
    mat_pt(&p->inv, x + .5, y + .5, &X, &Y);
    if (p->tile) { X = fmod(X / 9525, p->im->w); Y = fmod(Y / 9525, p->im->h); if (X < 0) X += p->im->w; if (Y < 0) Y += p->im->h; return sample(p->im, X, Y); }
    uint32_t c = sample(p->im, (p->crop[0] + X / p->w * p->crop[2]) * p->im->w, (p->crop[1] + Y / p->h * p->crop[3]) * p->im->h);
    if (p->alpha < 255) c = (c & 0xFFFFFF) | (c >> 24) * (uint32_t)p->alpha / 255 << 24;
    return c;
}
static void grad_make(paint_t *p, const ctx_t *c, const fill_t *f, double w, double h, const mat_t *m)
{
    p->w = w; p->h = h; p->path = f->path; p->n = f->nstop;
    if (m) p->inv = mat_inv(m);
    double a = f->ang / 60000.0 * M_PI / 180;
    p->dx = cos(a); p->dy = sin(a);
    double q[4] = { 0, w * p->dx, h * p->dy, w * p->dx + h * p->dy }, lo = q[0], hi = q[0];
    for (int i = 1; i < 4; i++) { if (q[i] < lo) lo = q[i]; if (q[i] > hi) hi = q[i]; }
    p->lo = lo; p->len = hi - lo > 1 ? hi - lo : 1;
    for (int i = 0; i < f->nstop; i++) { p->pos[i] = f->pos[i] / 100000.0; p->c[i] = col_rgb(c, &f->c[i], 0xFF808080); }
    for (int i = 0; i <= 256; i++) {
        double t = i / 256.0;
        int k = 0;
        while (k + 1 < p->n && p->pos[k + 1] <= t) k++;
        p->tab[i] = t <= p->pos[0] ? p->c[0] : k + 1 >= p->n ? p->c[p->n - 1] : between(p->c[k], p->c[k + 1], (t - p->pos[k]) / (p->pos[k + 1] - p->pos[k] > 1e-9 ? p->pos[k + 1] - p->pos[k] : 1));
    }
}

/* ── a PDF's outlines ── */
static void gnum(pdf_t *p, double a, double b) { sb_num(&p->page, a, 2); sb_putc(&p->page, ' '); sb_num(&p->page, b, 2); sb_putc(&p->page, ' '); }
static void pdf_outline(pdf_t *p, const double *xy, const int *len, int nc)
{
    for (int c = 0, at = 0; c < nc; at += len[c++]) { for (int i = 0; i < len[c]; i++) { gnum(p, xy[2 * (at + i)], p->h - xy[2 * (at + i) + 1]); sb_puts(&p->page, i ? "l " : "m "); } sb_puts(&p->page, "h "); }
}
static void pdf_color(pdf_t *p, uint32_t c) { for (int i = 16; i >= 0; i -= 8) { sb_num(&p->page, (c >> i & 255) / 255.0, 3); sb_putc(&p->page, ' '); } sb_puts(&p->page, "rg "); if (c >> 24 < 255) pdf_alpha(p, c >> 24); }

/* a filled outline, in points of the device */
static void area(out_t *o, const ctx_t *c, const path_t *p, int evenodd, const fill_t *f, double w, double h, const mat_t *m)
{
    paint_t t;
    if (f->kind < 2) return;
    memset(&t, 0, sizeof t);
    hv_image *im = f->kind == 4 ? img_get(c->d, f->img) : 0;
    if (f->kind == 4 && !im) return;
    if (o->pdf) {
        pdf_t *q = o->pdf;
        sb_puts(&q->page, "q ");
        if (f->kind == 2) { pdf_color(q, col_rgb(c, &f->c[0], 0xFF808080)); pdf_outline(q, p->xy, p->len, p->nc); sb_puts(&q->page, evenodd ? "f* Q\n" : "f Q\n"); return; }
        pdf_outline(q, p->xy, p->len, p->nc); sb_puts(&q->page, evenodd ? "W* n\n" : "W n\n");
        if (f->kind == 3) {                                /* in strips */
            grad_make(&t, c, f, w, h, m);
            int N = 96;
            for (int i = 0; i < N; i++) {
                double x[4], y[4], a = t.lo + t.len * i / N, b = t.lo + t.len * (i + 1.35) / N, far = w + h;
                if (!i) a -= far;                          /* a callout's tail reaches outside */
                if (i == N - 1) b += far;
                if (t.path) { double r = 1.4142 * (N - i) / N; for (int k = 0; k < 4; k++) mat_pt(m, w / 2 + w / 2 * r * (k == 1 || k == 2 ? 1 : -1), h / 2 + h / 2 * r * (k > 1 ? 1 : -1), &x[k], &y[k]); pdf_color(q, t.tab[(N - i) * 256 / N]); }
                else { mat_pt(m, a * t.dx - far * t.dy, a * t.dy + far * t.dx, &x[0], &y[0]); mat_pt(m, a * t.dx + far * t.dy, a * t.dy - far * t.dx, &x[1], &y[1]); mat_pt(m, b * t.dx + far * t.dy, b * t.dy - far * t.dx, &x[2], &y[2]); mat_pt(m, b * t.dx - far * t.dy, b * t.dy + far * t.dx, &x[3], &y[3]); pdf_color(q, t.tab[(2 * i + 1) * 128 / N]); }
                for (int k = 0; k < 4; k++) { gnum(q, x[k], q->h - y[k]); sb_puts(&q->page, k ? "l " : "m "); }
                sb_puts(&q->page, "f\n");
            }
        } else pdf_picture(o, c->d, f->img, 0, m, w, h);
        sb_puts(&q->page, "Q\n");
        return;
    }
    if (f->kind == 2) { fill(&o->v, p->xy, p->len, p->nc, evenodd, col_rgb(c, &f->c[0], 0xFF808080), 0, 0); return; }
    if (f->kind == 3) { grad_make(&t, c, f, w, h, m); fill(&o->v, p->xy, p->len, p->nc, evenodd, 0, sh_grad, &t); return; }
    t.im = im; t.w = w; t.h = h; t.tile = f->tile; t.crop[2] = t.crop[3] = 1; t.alpha = 255; t.inv = mat_inv(m);
    fill(&o->v, p->xy, p->len, p->nc, evenodd, 0, sh_image, &t);
}

/* ── lines: every piece a small four-sided shape, with discs where they meet ── */
static void seg(path_t *o, double x0, double y0, double x1, double y1, double r)
{
    double dx = x1 - x0, dy = y1 - y0, l = hypot(dx, dy);
    if (l < 1e-6) return;
    dx *= r / l; dy *= r / l;
    p_begin(o); p_add(o, x0 - dy, y0 + dx); p_add(o, x0 + dy, y0 - dx); p_add(o, x1 + dy, y1 - dx); p_add(o, x1 - dy, y1 + dx);
}
static void disc(path_t *o, double x, double y, double r)
{
    int n = r < 1.5 ? 6 : r < 6 ? 12 : 24;
    p_begin(o);
    for (int i = 0; i < n; i++) { double a = -i * 2 * M_PI / n; p_add(o, x + r * cos(a), y + r * sin(a)); }
}
static void arrow(path_t *o, double x0, double y0, double x1, double y1, double t, int kind)      /* at x1 y1, coming from x0 y0 */
{
    double dx = x1 - x0, dy = y1 - y0, l = hypot(dx, dy), s = t * 3 < 4 ? 4 : t * 3;
    if (l < 1e-6) return;
    if (kind == 2) { disc(o, x1, y1, s / 2); return; }
    dx /= l; dy /= l;
    p_begin(o); p_add(o, x1, y1); p_add(o, x1 - dx * s + dy * s / 2, y1 - dy * s - dx * s / 2); p_add(o, x1 - dx * s - dy * s / 2, y1 - dy * s + dx * s / 2);
}
static void stroke(out_t *o, const ctx_t *c, const path_t *p, const pen_t *pen, int closed, int unit)
{
    path_t q = { 0 };
    if (pen->f.kind < 2) return;
    double t = pen->w * o->z * (unit ? 1 : 1);
    if (t < 1 && !o->pdf) t = 1;
    uint32_t col = pen->f.kind == 4 ? 0xFF808080 : col_rgb(c, &pen->f.c[0], 0xFF808080);
    for (int k = 0, at = 0; k < p->nc; at += p->len[k++]) {
        int n = p->len[k];
        const double *a = p->xy + 2 * at;
        double from = 0, on = pen->dash == 2 ? t * 1.2 : t * 4, off = pen->dash == 2 ? t * 2 : t * 3;
        double cut0 = !closed && pen->head == 1 && k == 0 ? (t * 3 < 4 ? 3 : t * 2.4) : 0, cut1 = !closed && pen->tail == 1 && k == p->nc - 1 ? (t * 3 < 4 ? 3 : t * 2.4) : 0;
        for (int i = 0; i + !closed < n; i++) {
            double x0 = a[2 * i], y0 = a[2 * i + 1], x1 = a[2 * ((i + 1) % n)], y1 = a[2 * ((i + 1) % n) + 1], l = hypot(x1 - x0, y1 - y0);
            if (l < 1e-6) continue;
            double ux = (x1 - x0) / l, uy = (y1 - y0) / l;
            if (!closed && i == 0 && pen->head && k == 0) { arrow(&q, x1, y1, x0, y0, t, pen->head); if (cut0 < l) { x0 += ux * cut0; y0 += uy * cut0; l -= cut0; } }
            if (!closed && i + 2 == n && pen->tail && k == p->nc - 1) { arrow(&q, x0, y0, x1, y1, t, pen->tail); if (cut1 < l) { x1 -= ux * cut1; y1 -= uy * cut1; l -= cut1; } }
            if (pen->dash) {
                for (double s = 0; s < l;) {
                    double m = fmod(from, on + off), left = m < on ? on - m : on + off - m, e = s + left < l ? s + left : l;
                    if (m < on) seg(&q, x0 + ux * s, y0 + uy * s, x0 + ux * e, y0 + uy * e, t / 2);
                    from += e - s + 1e-7; s = e + 1e-7;
                }
            } else {
                seg(&q, x0, y0, x1, y1, t / 2);
                if (t > 1.6 && (closed || i)) disc(&q, x0, y0, t / 2);
            }
        }
    }
    fill_t f; memset(&f, 0, sizeof f);
    if (o->pdf) { pdf_t *d = o->pdf; sb_puts(&d->page, "q "); pdf_color(d, col); pdf_outline(d, q.xy, q.len, q.nc); sb_puts(&d->page, "f Q\n"); }
    else fill(&o->v, q.xy, q.len, q.nc, 0, col, 0, 0);
    p_free(&q);
}
static path_t moved(const path_t *p, const mat_t *m)
{
    path_t q = { 0 };
    q.xy = malloc(sizeof(double) * 2 * (size_t)(p->n + 1)); q.len = malloc(sizeof(int) * (size_t)(p->nc + 1));
    if (!q.xy || !q.len) { p_free(&q); return q; }
    memcpy(q.len, p->len, sizeof(int) * (size_t)p->nc); q.n = p->n; q.nc = p->nc;
    for (int i = 0; i < p->n; i++) mat_pt(m, p->xy[2 * i], p->xy[2 * i + 1], &q.xy[2 * i], &q.xy[2 * i + 1]);
    return q;
}

/* ── pictures ── */
#define KEEP 24
static struct { const deck_t *d; int img, w, h, crop[4]; hv_image *im; uint32_t used; } g_keep[KEEP];      /* in the size they are shown in */
static uint32_t g_tick;
void paint_forget(void) { for (int i = 0; i < KEEP; i++) if (g_keep[i].im) hv_image_free(g_keep[i].im); memset(g_keep, 0, sizeof g_keep); }
static hv_image *sized(deck_t *d, int img, const int *crop, int w, int h)
{
    int old = 0;
    if (w < 1 || h < 1 || (long long)w * h > 12000000) return 0;
    for (int i = 0; i < KEEP; i++) {
        if (g_keep[i].im && g_keep[i].d == d && g_keep[i].img == img && g_keep[i].w == w && g_keep[i].h == h && !memcmp(g_keep[i].crop, crop, sizeof g_keep[i].crop)) { g_keep[i].used = ++g_tick; return g_keep[i].im; }
        if (g_keep[i].used < g_keep[old].used) old = i;
    }
    hv_image *im = img_get(d, img), part, *r;
    if (!im) return 0;
    int x = (int)((double)im->w * crop[0] / 100000), y = (int)((double)im->h * crop[1] / 100000), cw = im->w - x - (int)((double)im->w * crop[2] / 100000), ch = im->h - y - (int)((double)im->h * crop[3] / 100000);
    if (cw < 1 || ch < 1) return 0;
    if (x < 0 || y < 0 || x + cw > im->w || y + ch > im->h) { x = y = 0; cw = im->w; ch = im->h; }
    part.w = cw; part.h = ch; part.px = im->px;
    if (x || y || cw != im->w || ch != im->h) {
        if (!(part.px = malloc((size_t)cw * (size_t)ch * 4))) return 0;
        for (int j = 0; j < ch; j++) memcpy(part.px + (size_t)j * (size_t)cw, im->px + (size_t)(y + j) * (size_t)im->w + x, (size_t)cw * 4);
    }
    r = hv_image_scaled(&part, w, h);
    if (part.px != im->px) free(part.px);
    if (!r) return 0;
    if (g_keep[old].im) hv_image_free(g_keep[old].im);
    g_keep[old].d = d; g_keep[old].img = img; g_keep[old].w = w; g_keep[old].h = h; memcpy(g_keep[old].crop, crop, sizeof g_keep[old].crop); g_keep[old].im = r; g_keep[old].used = ++g_tick;
    return r;
}
static void picture(out_t *o, const ctx_t *c, const shape_t *s, const look_t *k, const mat_t *m, const path_t *dp, int rect)
{
    if (o->pdf) { pdf_t *q = o->pdf; sb_puts(&q->page, "q "); if (!rect) { pdf_outline(q, dp->xy, dp->len, dp->nc); sb_puts(&q->page, "W n "); } if (s->alpha < 100000) pdf_alpha(q, (uint32_t)(s->alpha * 255LL / 100000)); mat_t f = *m; if (s->fliph) { f.a = -f.a; f.b = -f.b; f.e -= f.a * k->w; f.f -= f.b * k->w; } if (s->flipv) { f.c = -f.c; f.d = -f.d; f.e -= f.c * k->h; f.f -= f.d * k->h; } pdf_picture(o, c->d, s->img, s->crop, &f, k->w, k->h); sb_puts(&q->page, "Q\n"); return; }
    if (rect && fabs(m->b) < 1e-12 && m->a > 0 && m->d > 0 && !s->fliph && !s->flipv && s->alpha >= 100000) {
        double x0, y0, x1, y1;
        mat_pt(m, 0, 0, &x0, &y0); mat_pt(m, k->w, k->h, &x1, &y1);
        int X = (int)floor(x0 + .5), Y = (int)floor(y0 + .5), w = (int)floor(x1 + .5) - X, h = (int)floor(y1 + .5) - Y;
        hv_image *im = sized(c->d, s->img, s->crop, w, h);
        if (im) {
            for (int j = 0; j < h; j++) {
                int y = Y + j;
                if (y < o->v.y0 || y >= o->v.y1) continue;
                uint32_t *d = o->v.px + (size_t)y * (size_t)o->v.w; const uint32_t *q = im->px + (size_t)j * (size_t)w;
                for (int i = X < o->v.x0 ? o->v.x0 - X : 0; i < w && X + i < o->v.x1; i++) { uint32_t a = q[i] >> 24; if (a == 255) d[X + i] = q[i] & 0xFFFFFF; else if (a) d[X + i] = over(d[X + i], q[i], a + (a >> 7)); }
            }
            return;
        }
    }
    paint_t t;
    memset(&t, 0, sizeof t);
    static const int none[4];
    double sc = hypot(m->a, m->b);
    int w = (int)(k->w * sc) + 1, h = (int)(k->h * sc) + 1;
    t.im = sized(c->d, s->img, s->crop, w, h);
    t.crop[2] = t.crop[3] = 1;
    if (!t.im) { if (!(t.im = img_get(c->d, s->img))) return; t.crop[0] = s->crop[0] / 100000.0; t.crop[1] = s->crop[1] / 100000.0; t.crop[2] = 1 - t.crop[0] - s->crop[2] / 100000.0; t.crop[3] = 1 - t.crop[1] - s->crop[3] / 100000.0; }
    (void)none;
    t.w = k->w; t.h = k->h; t.alpha = (int)(s->alpha * 255LL / 100000); t.inv = mat_inv(m);
    if (s->fliph) { t.inv.a = -t.inv.a; t.inv.c = -t.inv.c; t.inv.e = k->w - t.inv.e; }
    if (s->flipv) { t.inv.b = -t.inv.b; t.inv.d = -t.inv.d; t.inv.f = k->h - t.inv.f; }
    fill(&o->v, dp->xy, dp->len, dp->nc, 0, 0, sh_image, &t);
}

/* ── text that is turned: written straight on black and on white, which tells its colours and how much shows, and then turned ── */
typedef struct { mat_t inv; uint32_t *px; int w, h; } turned_t;
static uint32_t sh_turned(void *u, int x, int y)
{
    turned_t *t = u;
    double X, Y;
    mat_pt(&t->inv, x + .5, y + .5, &X, &Y);
    if (X < 0 || Y < 0 || X >= t->w || Y >= t->h) return 0;
    hv_image im = { t->w, t->h, t->px };
    return sample(&im, X, Y);
}
mat_t text_mat(const look_t *k, const mat_t *m)           /* from where the lines are to where the shape is */
{
    if (!k->vert) return *m;
    mat_t q = k->vert == 1 ? (mat_t){ 0, 1, -1, 0, k->w, 0 } : (mat_t){ 0, -1, 1, 0, 0, k->h };       /* a quarter turn */
    return mul(m, &q);
}
static void body_paint(out_t *o, const ctx_t *c, const shape_t *s, const look_t *k, const mat_t *m, const pos_t *a, const pos_t *b, uint32_t selc)
{
    lay_t l;
    mat_t tm = text_mat(k, m);
    lay_text(c, s, k, &l);
    if (o->pdf && (fabs(tm.b) > 1e-12 || tm.a < 0)) {
        double sc = hypot(tm.a, tm.b), co = tm.a / sc, si = tm.b / sc;
        pdf_t *p = o->pdf;
        sb_puts(&p->page, "q "); sb_num(&p->page, co, 6); sb_putc(&p->page, ' '); sb_num(&p->page, -si, 6); sb_putc(&p->page, ' '); sb_num(&p->page, si, 6); sb_putc(&p->page, ' '); sb_num(&p->page, co, 6); sb_putc(&p->page, ' ');
        /* text is drawn upright at the origin (top left, as pdf.c counts), then moved */
        gnum(p, tm.e - si * p->h, p->h - tm.f - co * p->h); sb_puts(&p->page, "cm\n");
        mat_t up = { sc, 0, 0, sc, 0, 0 };
        draw_text(o, c, s, k, &l, &up, 0, 0, 0);
        sb_puts(&p->page, "Q\n");
    } else if (!o->pdf && (fabs(tm.b) > 1e-12 || tm.a < 0)) {
        double sc = hypot(tm.a, tm.b), wide = (k->vert ? k->h : k->w), high = l.tall + 400000, y0 = l.n ? l.l[0].y - 200000 : 0;
        if (l.wide > wide) wide = l.wide;
        int w = (int)(wide * sc) + 4, h = (int)(high * sc) + 4;
        if ((long long)w * h < 8000000 && l.n) {
            uint32_t *A = calloc((size_t)w * (size_t)h, 4), *B = malloc((size_t)w * (size_t)h * 4);
            if (A && B) {
                out_t t = *o;
                mat_t up = { sc, 0, 0, sc, 0, -y0 * sc };
                memset(B, 255, (size_t)w * (size_t)h * 4);
                t.v = (view_t){ A, w, h, 0, 0, w, h }; draw_text(&t, c, s, k, &l, &up, 0, 0, 0);
                t.v.px = B; draw_text(&t, c, s, k, &l, &up, 0, 0, 0);
                for (int i = 0; i < w * h; i++) {
                    int al = 255 - ((int)(B[i] >> 8 & 255) - (int)(A[i] >> 8 & 255));
                    uint32_t q = 0;
                    if (al > 0) for (int j = 0; j < 24; j += 8) { int v = (int)(A[i] >> j & 255) * 255 / al; q |= (uint32_t)(v > 255 ? 255 : v) << j; }
                    A[i] = al > 0 ? q | (uint32_t)al << 24 : 0;
                }
                for (int i = 1; i < w * h; i++) if (!A[i]) A[i] = A[i - 1] & 0xFFFFFF;        /* no dark edges */
                mat_t place = { tm.a / sc, tm.b / sc, tm.c / sc, tm.d / sc, tm.e + tm.c * y0, tm.f + tm.d * y0 };
                turned_t u = { mat_inv(&place), A, w, h };
                double xy[8]; int n = 4;
                mat_pt(&place, 0, 0, &xy[0], &xy[1]); mat_pt(&place, w, 0, &xy[2], &xy[3]); mat_pt(&place, w, h, &xy[4], &xy[5]); mat_pt(&place, 0, h, &xy[6], &xy[7]);
                fill(&o->v, xy, &n, 1, 0, 0, sh_turned, &u);
            }
            free(A); free(B);
        }
    } else draw_text(o, c, s, k, &l, &tm, a, b, selc);
    lay_free(&l);
}

/* ── tables ── */
void cell_look(const ctx_t *c, const shape_t *s, int row, int col, look_t *k)
{
    const table_t *t = s->tb;
    const tcell_t *q = &t->c[row * t->nc + col];
    shape_t v;
    memset(&v, 0, sizeof v);
    v.tx = q->tx; v.idx = -1;
    look(c, &v, k);
    for (int i = 0; i < col; i++) k->x += t->cw[i];
    for (int i = 0; i < row; i++) k->y += t->rh[i];
    for (int i = 0; i < q->span; i++) k->w += t->cw[col + i];
    for (int i = 0; i < q->rows; i++) k->h += t->rh[row + i];
    k->fill = q->fill;
    int head = t->first && row == 0;
    if (!t->plain) {
        if (!k->fill.kind) {
            k->fill.kind = 2; k->fill.c[0] = t->style;
            if (!head) { col_t *f = &k->fill.c[0]; f->nmod = 1; f->op[0] = M_TINT; f->v[0] = t->band && (row - t->first) % 2 == 0 ? 40000 : 20000; }
        }
        if (head) for (int i = 0; i < 9; i++) { k->l[i].cf.bold = 1; k->l[i].cf.col = c_theme(C_LT1); }
        else for (int i = 0; i < 9; i++) k->l[i].cf.col = c_theme(C_DK1);
    }
    k->x += s->x; k->y += s->y;
}
/* a row is as high as its text needs */
int table_grow(const ctx_t *c, shape_t *s)
{
    table_t *t = s->tb;
    int grew = 0;
    for (int r = 0; r < t->nr; r++) for (int i = 0; i < t->nc; i++) {
        tcell_t *q = &t->c[r * t->nc + i];
        if (q->skip || q->rows > 1) continue;
        look_t k; lay_t l; shape_t v;
        cell_look(c, s, r, i, &k);
        memset(&v, 0, sizeof v); v.tx = q->tx;
        lay_text(c, &v, &k, &l);
        int need = (int)l.tall + k.ins[1] + k.ins[3];
        lay_free(&l);
        if (need > t->rh[r]) { t->rh[r] = need; grew = 1; }
    }
    int h = 0;
    for (int r = 0; r < t->nr; r++) h += t->rh[r];
    if (h != s->h) { s->h = h; grew = 1; }
    return grew;
}
static void table(out_t *o, const ctx_t *c, const shape_t *s, const mat_t *dev)
{
    const table_t *t = s->tb;
    for (int pass = 0; pass < 2; pass++) for (int r = 0; r < t->nr; r++) for (int i = 0; i < t->nc; i++) {
        const tcell_t *q = &t->c[r * t->nc + i];
        if (q->skip) continue;
        look_t k;
        cell_look(c, s, r, i, &k);
        mat_t b = box_mat(k.x, k.y, k.w, k.h, 0, 0, 0), m = mul(dev, &b);
        if (!pass) {
            path_t p = { 0 };
            p_begin(&p); p_add(&p, 0, 0); p_add(&p, k.w, 0); p_add(&p, k.w, k.h); p_add(&p, 0, k.h);
            path_t d = moved(&p, &m);
            for (int j = 0; j < d.n * 2 && !o->pdf; j++) d.xy[j] = floor(d.xy[j] + .5);      /* no light lines between cells */
            area(o, c, &d, 0, &k.fill, k.w, k.h, &m);
            p_free(&p); p_free(&d);
            continue;
        }
        for (int j = 0; j < 4; j++) {                      /* left right top bottom */
            pen_t e = q->b[j];
            if (!e.f.kind && t->plain == 1) continue;
            if (!e.f.kind) { e.f.kind = 2; e.f.c[0] = c_theme(t->plain ? C_TX1 : C_LT1); e.w = t->plain ? 12700 : j == 3 && r == 0 && t->first ? 38100 : 12700; }
            if (!e.w) e.w = 12700;
            path_t p = { 0 };
            p_begin(&p);
            p_add(&p, j == 1 ? k.w : 0, j == 3 ? k.h : 0); p_add(&p, j == 0 ? 0 : k.w, j == 2 ? 0 : k.h);
            path_t d = moved(&p, &m);
            stroke(o, c, &d, &e, 0, 0);
            p_free(&p); p_free(&d);
        }
        shape_t v; memset(&v, 0, sizeof v); v.tx = q->tx;
        body_paint(o, c, &v, &k, &m, 0, 0, 0);
    }
}

/* ── one shape ── */
static const char *hint(const shape_t *s) { return s->ph == PH_TITLE ? "Click to add a title" : s->ph == PH_SUB ? "Click to add a subtitle" : s->ph == PH_PIC ? "Click to add a picture" : "Click to add text"; }
static void shape(out_t *o, const ctx_t *c, const shape_t *s, const mat_t *dev, int edit)       /* edit: 1 its caret is in it, 0 no; -1: the show, so no hints */
{
    look_t k;
    if (s->hidden) return;
    look(c, s, &k);
    if (s->kind == S_GROUP || (s->kind == S_OTHER && s->nkid)) {
        mat_t b = box_mat(k.x, k.y, k.w, k.h, k.rot, s->fliph, s->flipv), m = mul(dev, &b);
        double sx = s->cw > 0 ? (double)k.w / s->cw : 1, sy = s->ch > 0 ? (double)k.h / s->ch : 1;
        if (s->kind == S_OTHER) { m = *dev; sx = sy = 1; }
        for (int i = 0; i < s->nkid; i++) {                /* the children live in the group's own space */
            shape_t q = s->kid[i];
            if (s->kind == S_GROUP) { q.x = (int)((q.x - s->cx) * sx); q.y = (int)((q.y - s->cy) * sy); q.w = (int)(q.w * sx); q.h = (int)(q.h * sy); }
            if (s->fill.kind && !q.fill.kind) q.fill = s->fill;
            shape(o, c, &q, &m, -1);
        }
        return;
    }
    if (s->kind == S_TABLE && s->tb) { table(o, c, s, dev); return; }
    mat_t tb = box_mat(k.x, k.y, k.w, k.h, k.rot, 0, 0), tm = mul(dev, &tb), gb = box_mat(k.x, k.y, k.w, k.h, k.rot, s->fliph, s->flipv), gm = mul(dev, &gb);
    if (s->kind == S_OTHER) {                              /* something Slides cannot draw: where it is and what */
        path_t p = { 0 };
        p_round(&p, k.w, k.h, (k.w < k.h ? k.w : k.h) * .04);
        path_t d = moved(&p, &tm);
        if (!o->pdf) fill(&o->v, d.xy, d.len, d.nc, 0, 0x30808080, 0, 0);
        pen_t e; memset(&e, 0, sizeof e); e.f.kind = 2; e.f.c[0] = c_rgb(0x9AA1AD); e.w = 9525; e.dash = 1;
        stroke(o, c, &d, &e, 1, 0);
        p_free(&p); p_free(&d);
        if (!o->pdf && s->name[0]) { double x, y; mat_pt(&tm, k.w / 2.0, k.h / 2.0, &x, &y); int f = font_face(F_SANS, 0, 0), em = (int)(1800 * 127 * o->z * 64), w = 0; for (const char *t = s->name; *t; t++) w += font_adv(f, (uint8_t)*t); int px = (int)(x * 64) - (int)((long long)w * em / F_EM / 2); for (const char *t = s->name; *t; t++) { font_draw(&o->v, f, (uint8_t)*t, em, px, (int)(y * 64) + em / 3, 0x6B7486); px += (int)((long long)font_adv(f, (uint8_t)*t) * em / F_EM); } }
        return;
    }
    path_t p = { 0 };
    int open = -1;
    if (k.geom < 0 && k.cust.n) open = custom(&p, k.cust, k.w, k.h);
    if (open < 0) { p_free(&p); if (k.geom < 0) k.geom = 0; open = geometry(&p, &k, k.w, k.h); }
    path_t d = moved(&p, &gm);
    int text = s->tx.np && !body_empty(&s->tx);
    if (s->kind == S_PIC) {
        if (k.fill.kind > 1) area(o, c, &d, 0, &k.fill, k.w, k.h, &gm);
        if (s->img >= 0) picture(o, c, s, &k, &tm, &d, k.geom == 0 && !k.cust.n);
        if (k.pen.f.kind > 1 && k.pen.w) stroke(o, c, &d, &k.pen, 1, 0);
    } else {
        int hollow = s->kind == S_LINE || open == 1;
        if (!hollow || (open == 1 && s->fill.kind > 1 && s->kind != S_LINE)) area(o, c, &d, 0, &k.fill, k.w, k.h, &gm);
        if (open == 2) { path_t a = d; a.nc = 1; a.n = d.len[0]; stroke(o, c, &a, &k.pen, 1, 0); a = d; int skip = d.len[0]; a.xy += 2 * skip; a.len++; a.nc--; a.n -= skip; if (k.pen.f.kind > 1) stroke(o, c, &a, &k.pen, 0, 0); else if (k.fill.kind == 2) { pen_t e = k.pen; e.f = k.fill; e.w = 9525; if (e.f.c[0].nmod < 5) { e.f.c[0].op[e.f.c[0].nmod] = M_SHADE; e.f.c[0].v[e.f.c[0].nmod++] = 60000; } stroke(o, c, &a, &e, 0, 0); } }
        else if (k.pen.f.kind > 1) stroke(o, c, &d, &k.pen, !hollow, 0);
        if (!text && s->ph && s->ph != PH_DATE && s->ph != PH_FOOT && s->ph != PH_NUM && edit >= 0 && !o->pdf) {       /* an empty place */
            pen_t e; memset(&e, 0, sizeof e); e.f.kind = 2; e.f.c[0] = c_rgb(0x9AA1AD); e.w = 9525; e.dash = 1;
            stroke(o, c, &d, &e, 1, 0);
            if (!edit && !o->plain) {
                shape_t q = *s; para_t pa; ch_t ch[40]; const char *t = hint(s); int n = 0;
                memset(&pa, 0, sizeof pa); memset(ch, 0, sizeof ch);
                if (s->tx.np) { pa.pf = s->tx.p[0].pf; pa.endf = s->tx.p[0].endf; }
                for (; t[n]; n++) { ch[n].c = (uint8_t)t[n]; ch[n].f = pa.endf; }
                pa.t = ch; pa.n = n; q.tx.p = &pa; q.tx.np = 1;
                for (int i = 0; i < 9; i++) { col_t *x = &k.l[i].cf.col; uint32_t v = col_rgb(c, x, 0) & 0xFFFFFF; *x = c_rgb(between(v, (v >> 8 & 255) > 128 ? 0x606060 : 0xB0B0B0, .55)); }
                k.serial = next_rev();
                body_paint(o, c, &q, &k, &tm, 0, 0, 0);
            }
        }
    }
    if (text && edit < 1) body_paint(o, c, s, &k, &tm, 0, 0, 0);
    p_free(&p); p_free(&d);
}
void paint_slide(out_t *o, deck_t *d, const slide_t *s, int number, double x, double y, int edit)
{
    ctx_t c;
    ctx_make(&c, d, s->layout, number);
    const layout_t *l = &d->l[s->layout];
    const fill_t *b = s->bg.kind ? &s->bg : l->bg.kind ? &l->bg : &c.m->bg;
    fill_t white;
    memset(&white, 0, sizeof white); white.kind = 2; white.c[0] = c_theme(C_BG1);
    if (b->kind < 2) b = &white;
    mat_t m = { o->z, 0, 0, o->z, x, y };
    view_t keep = o->v;
    path_t p = { 0 }, q;
    p_begin(&p); p_add(&p, 0, 0); p_add(&p, d->w, 0); p_add(&p, d->w, d->h); p_add(&p, 0, d->h);
    q = moved(&p, &m);
    if (!o->pdf) {                                          /* nothing beside the slide */
        int x0 = (int)floor(x + .5), y0 = (int)floor(y + .5), x1 = (int)floor(x + d->w * o->z + .5), y1 = (int)floor(y + d->h * o->z + .5);
        for (int i = 0; i < 4; i++) { q.xy[2 * i] = i == 1 || i == 2 ? x1 : x0; q.xy[2 * i + 1] = i > 1 ? y1 : y0; }
        if (o->v.x0 < x0) o->v.x0 = x0;
        if (o->v.y0 < y0) o->v.y0 = y0;
        if (o->v.x1 > x1) o->v.x1 = x1;
        if (o->v.y1 > y1) o->v.y1 = y1;
    }
    area(o, &c, &q, 0, b, d->w, d->h, &m);
    p_free(&p); p_free(&q);
    if (!s->hidemaster) {
        if (!l->hidemaster) for (int i = 0; i < c.m->n; i++) if (!c.m->s[i].ph) shape(o, &c, &c.m->s[i], &m, -1);
        for (int i = 0; i < l->n; i++) if (!l->s[i].ph) shape(o, &c, &l->s[i], &m, -1);
    }
    for (int i = 0; i < s->n; i++) shape(o, &c, &s->s[i], &m, edit == -2 ? -1 : i == edit);
    o->v = keep;
}
void paint_fill(const view_t *v, const ctx_t *c, const fill_t *f, int x, int y, int w, int h)
{
    out_t o; memset(&o, 0, sizeof o); o.v = *v; o.z = 1;
    mat_t m = { 1, 0, 0, 1, x, y };
    path_t p = { 0 };
    p_begin(&p); p_add(&p, x, y); p_add(&p, x + w, y); p_add(&p, x + w, y + h); p_add(&p, x, y + h);
    area(&o, c, &p, 0, f, w, h, &m);
    p_free(&p);
}
void paint_text(out_t *o, const ctx_t *c, const shape_t *s, const look_t *k, const mat_t *m, const pos_t *a, const pos_t *b, uint32_t selc) { body_paint(o, c, s, k, m, a, b, selc); }

/* a small picture of a shape, for the list of shapes */
void paint_geo(const view_t *v, int geo, double x, double y, double w, double h, uint32_t argb, double line)
{
    look_t k; path_t p = { 0 };
    memset(&k, 0, sizeof k);
    k.geom = geo;
    int open = geometry(&p, &k, w, h);
    mat_t m = { 1, 0, 0, 1, x, y };
    path_t d = moved(&p, &m), q = { 0 };
    for (int c = 0, at = 0; c < d.nc; at += d.len[c++]) for (int i = 0; i + (open == 1 || (open == 2 && c)) < d.len[c]; i++) { int j = (i + 1) % d.len[c]; seg(&q, d.xy[2 * (at + i)], d.xy[2 * (at + i) + 1], d.xy[2 * (at + j)], d.xy[2 * (at + j) + 1], line / 2); }
    fill(v, q.xy, q.len, q.nc, 0, argb, 0, 0);
    p_free(&p); p_free(&d); p_free(&q);
}

/* ── a PDF, a page a slide ── */
static int *g_pimg, g_npimg;                                /* the pictures already in the file */
void pdf_picture(out_t *o, deck_t *d, int img, const int *crop, const mat_t *m, double w, double h)
{
    pdf_t *p = o->pdf;
    hv_image *im = img_get(d, img);
    if (!im) return;
    if (img >= g_npimg) { int *q = realloc(g_pimg, sizeof(int) * (size_t)(d->nim + 1)); if (!q) return; g_pimg = q; while (g_npimg <= d->nim) g_pimg[g_npimg++] = -1; }
    if (g_pimg[img] < 0) {
        const uint8_t *f = d->im[img].data; int iw = im->w, ih = im->h, jpg = d->im[img].n > 3 && f[0] == 0xFF && f[1] == 0xD8;
        if (jpg) img_size(d, img, &iw, &ih);
        g_pimg[img] = pdf_image(p, jpg ? f : 0, d->im[img].n, im->px, iw, ih);
    }
    double l = 0, t = 0, r = 1, b = 1;
    if (crop) { l = crop[0] / 100000.0; t = crop[1] / 100000.0; r = 1 - crop[2] / 100000.0; b = 1 - crop[3] / 100000.0; }
    if (crop && (crop[0] || crop[1] || crop[2] || crop[3])) { double xy[8]; int n = 4; mat_pt(m, 0, 0, &xy[0], &xy[1]); mat_pt(m, w, 0, &xy[2], &xy[3]); mat_pt(m, w, h, &xy[4], &xy[5]); mat_pt(m, 0, h, &xy[6], &xy[7]); pdf_outline(p, xy, &n, 1); sb_puts(&p->page, "W n "); }
    double iw = w / (r - l), ih = h / (b - t), x0, y0;
    mat_pt(m, -l * iw, (1 - t) * ih, &x0, &y0);            /* a PDF's picture stands on its lower left corner */
    double v[6] = { m->a * iw, -m->b * iw, -m->c * ih, m->d * ih, x0, p->h - y0 };
    for (int i = 0; i < 6; i++) { sb_num(&p->page, v[i], 3); sb_putc(&p->page, ' '); }
    sb_printf(&p->page, "cm /I%d Do\n", g_pimg[img]);
}
void deck_pdf(deck_t *d, sb_t *out, const char *title)
{
    pdf_t p;
    pdf_begin(&p);
    free(g_pimg); g_pimg = 0; g_npimg = 0;
    double z = 1.0 / PT;
    for (int i = 0; i < d->n; i++) {
        if (d->s[i]->hidden) continue;
        out_t o; memset(&o, 0, sizeof o);
        o.pdf = &p; o.z = z;
        pdf_page(&p, d->w * z, d->h * z);
        paint_slide(&o, d, d->s[i], i + 1, 0, 0, -2);
    }
    if (pdf_end(&p, title)) { *out = p.out; memset(&p.out, 0, sizeof p.out); }
    pdf_free(&p);
}

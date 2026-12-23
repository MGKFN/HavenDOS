/* xlsx.c -- opening and saving .xlsx and .csv. The file's parts are kept;
   on saving, only the cells, the columns, what is merged, new looks and the
   list of sheets are written again. The rest (charts, coloured rules, page
   settings ...) goes back as it came. */
#include "book.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* ── opening ── */
typedef struct { char t[12]; uint32_t rgb[12]; int n; } theme_t;
static theme_t g_th;
static const uint32_t INDEXED[64] = { 0x000000, 0xFFFFFF, 0xFF0000, 0x00FF00, 0x0000FF, 0xFFFF00, 0xFF00FF, 0x00FFFF, 0x000000, 0xFFFFFF, 0xFF0000, 0x00FF00, 0x0000FF, 0xFFFF00, 0xFF00FF, 0x00FFFF,
    0x800000, 0x008000, 0x000080, 0x808000, 0x800080, 0x008080, 0xC0C0C0, 0x808080, 0x9999FF, 0x993366, 0xFFFFCC, 0xCCFFFF, 0x660066, 0xFF8080, 0x0066CC, 0xCCCCFF, 0x000080, 0xFF00FF, 0xFFFF00, 0x00FFFF, 0x800080, 0x800000, 0x008080, 0x0000FF,
    0x00CCFF, 0xCCFFFF, 0xCCFFCC, 0xFFFF99, 0x99CCFF, 0xFF99CC, 0xCC99FF, 0xFFCC99, 0x3366FF, 0x33CCCC, 0x99CC00, 0xFFCC00, 0xFF9900, 0xFF6600, 0x666699, 0x969696, 0x003366, 0x339966, 0x003300, 0x333300, 0x993300, 0x993366, 0x333399, 0x333333 };
static uint32_t tinted(uint32_t c, double t)                /* lighter or darker, as Excel does it */
{
    double r = (c >> 16 & 255) / 255.0, g = (c >> 8 & 255) / 255.0, b = (c & 255) / 255.0, hi = fmax(r, fmax(g, b)), lo = fmin(r, fmin(g, b)), l = (hi + lo) / 2, h = 0, s = 0, d = hi - lo;
    if (d > 1e-9) { s = l > .5 ? d / (2 - hi - lo) : d / (hi + lo); h = hi == r ? (g - b) / d + (g < b ? 6 : 0) : hi == g ? (b - r) / d + 2 : (r - g) / d + 4; h /= 6; }
    l = t < 0 ? l * (1 + t) : l * (1 - t) + t;
    double q = l < .5 ? l * (1 + s) : l + s - l * s, p = 2 * l - q; uint32_t o = 0;
    for (int i = 0; i < 3; i++) { double x = h + (1 - i) / 3.0; if (x < 0) x++; if (x > 1) x--; double v = x < 1 / 6.0 ? p + (q - p) * 6 * x : x < .5 ? q : x < 2 / 3.0 ? p + (q - p) * (2 / 3.0 - x) * 6 : p; o = o << 8 | (uint32_t)(v * 255 + .5); }
    return o;
}
static uint32_t color(const xn_t *x, uint32_t none)
{
    char v[40];
    uint32_t c = none;
    if (!x) return none;
    if (xml_attr(x, "rgb", v, sizeof v)) c = (uint32_t)strtoul(v, 0, 16) & 0xFFFFFF;
    else if (xml_has(x, "theme")) { long t = xml_int(x, "theme", 0); static const uint8_t map[4] = { 1, 0, 3, 2 }; if (t >= 0 && t < 4) t = map[t]; if (t < 0 || t >= g_th.n) return none; c = g_th.rgb[t]; }
    else if (xml_has(x, "indexed")) { long i = xml_int(x, "indexed", 64); if (i < 0 || i > 63) return none; c = INDEXED[i]; }
    else return none;
    if (xml_attr(x, "tint", v, sizeof v) && c != none) c = tinted(c, strtod(v, 0));
    return c;
}
static char *part(book_t *b, const char *name, xdoc_t *d)
{
    size_t n;
    memset(d, 0, sizeof *d);
    char *t = zip_get(&b->z, name, &n);
    if (t && !xml_parse(d, t, n)) { free(t); t = 0; }
    return t;
}
static void read_theme(book_t *b, const char *name)
{
    xdoc_t d; char v[20];
    static const uint32_t office[12] = { 0x000000, 0xFFFFFF, 0x44546A, 0xE7E6E6, 0x4472C4, 0xED7D31, 0xA5A5A5, 0xFFC000, 0x5B9BD5, 0x70AD47, 0x0563C1, 0x954F72 };
    memcpy(g_th.rgb, office, sizeof office); g_th.n = 12;
    char *t = part(b, name, &d);
    if (!t) return;
    xn_t *s = xml_kid(xml_kid(d.root, "a:themeElements"), "a:clrScheme");
    int i = 0;
    for (xn_t *k = s ? s->kid : 0; k && i < 12; k = k->next) {
        if (!k->nname) continue;
        xn_t *c = xml_kid(k, "a:srgbClr");
        if (c && xml_attr(c, "val", v, sizeof v)) g_th.rgb[i] = (uint32_t)strtoul(v, 0, 16);
        else if ((c = xml_kid(k, "a:sysClr")) && xml_attr(c, "lastClr", v, sizeof v)) g_th.rgb[i] = (uint32_t)strtoul(v, 0, 16);
        i++;
    }
    xml_free(&d); free(t);
}
static const char *const LINES[] = { "none", "thin", "medium", "thick", "dashed", "dotted", "double", "hair" };
static int line_kind(const char *s)
{
    for (int i = 1; i < 8; i++) if (!strcmp(s, LINES[i])) return i;
    return !s[0] || !strcmp(s, "none") ? 0 : !strncmp(s, "medium", 6) ? 2 : 4;
}
static int nth(const xn_t *list, const char *name) { int n = 0; for (xn_t *k = xml_kid(list, name); k; k = xml_next(k, name)) n++; return n; }
static xn_t **index_of(const xn_t *list, const char *name, int *n)
{
    int c = nth(list, name), i = 0;
    xn_t **a = malloc(sizeof *a * (size_t)(c + 1));
    *n = a ? c : 0;
    if (a) for (xn_t *k = xml_kid(list, name); k; k = xml_next(k, name)) a[i++] = k;
    return a;
}
static int read_styles(book_t *b, const char *name)
{
    xdoc_t d; char v[300];
    char *t = part(b, name, &d);
    style_t base; memset(&base, 0, sizeof base);
    base.font = keep("Calibri"); base.size = 22; base.color = base.fill = NOCOL; base.fmt = keep("General");
    if (!t) { base.base = -1; style_id(b, &base); return 1; }
    int nfo, nfi, nbo, nxf;
    xn_t **fo = index_of(xml_kid(d.root, "fonts"), "font", &nfo), **fi = index_of(xml_kid(d.root, "fills"), "fill", &nfi), **bo = index_of(xml_kid(d.root, "borders"), "border", &nbo), **xf = index_of(xml_kid(d.root, "cellXfs"), "xf", &nxf);
    xn_t *fm = xml_kid(d.root, "numFmts");
    if (nxf > 64000) nxf = 64000;
    for (int i = 0; i < nxf; i++) {
        const xn_t *x = xf[i], *k;
        style_t s = base;
        s.base = i;
        long a = xml_int(x, "fontId", 0);
        if (a >= 0 && a < nfo) {
            const xn_t *f = fo[a];
            if (xml_attr(xml_kid(f, "name"), "val", v, sizeof v)) s.font = keep(v);
            if (xml_attr(xml_kid(f, "sz"), "val", v, sizeof v)) s.size = (int16_t)(strtod(v, 0) * 2 + .5);
            if (s.size < 2 || s.size > 800) s.size = 22;
            if ((k = xml_kid(f, "b"))) s.bold = (uint8_t)(xml_int(k, "val", 1) != 0);
            if ((k = xml_kid(f, "i"))) s.italic = (uint8_t)(xml_int(k, "val", 1) != 0);
            if ((k = xml_kid(f, "strike"))) s.strike = (uint8_t)(xml_int(k, "val", 1) != 0);
            if ((k = xml_kid(f, "u"))) { v[0] = 0; xml_attr(k, "val", v, sizeof v); s.under = strcmp(v, "none") != 0; }
            s.color = color(xml_kid(f, "color"), NOCOL);
        }
        a = xml_int(x, "fillId", 0);
        if (a > 1 && a < nfi) {
            const xn_t *p = xml_kid(fi[a], "patternFill");
            v[0] = 0; xml_attr(p, "patternType", v, sizeof v);
            if (!strcmp(v, "solid")) s.fill = color(xml_kid(p, "fgColor"), NOCOL); else if (v[0] && strcmp(v, "none")) s.fill = color(xml_kid(p, "bgColor"), 0xD9D9D9);
            const xn_t *g = xml_kid(fi[a], "gradientFill");
            if (g) s.fill = color(xml_kid(xml_kid(g, "stop"), "color"), NOCOL);
        }
        a = xml_int(x, "borderId", 0);
        if (a > 0 && a < nbo) {
            static const char *const side[] = { "left", "right", "top", "bottom" };
            for (int q = 0; q < 4; q++) { k = xml_kid(bo[a], side[q]); v[0] = 0; if (k) xml_attr(k, "style", v, sizeof v); s.l[q].on = (uint8_t)line_kind(v); if (s.l[q].on) s.l[q].c = color(xml_kid(k, "color"), 0); }
        }
        a = xml_int(x, "numFmtId", 0);
        const char *fc = fmt_builtin((int)a);
        for (k = xml_kid(fm, "numFmt"); k; k = xml_next(k, "numFmt")) if (xml_int(k, "numFmtId", -1) == a) { if (xml_attr(k, "formatCode", v, sizeof v)) fc = v; break; }
        s.fmt = keep(fc);
        if (!strcasecmp(fc, "General")) s.fmt = keep("General");
        if ((k = xml_kid(x, "alignment"))) {
            if (xml_attr(k, "horizontal", v, sizeof v)) s.ha = !strcmp(v, "left") || !strcmp(v, "justify") ? 1 : !strcmp(v, "center") || !strcmp(v, "distributed") ? 2 : !strcmp(v, "right") ? 3 : !strcmp(v, "centerContinuous") ? 4 : 0;
            if (xml_attr(k, "vertical", v, sizeof v)) s.va = !strcmp(v, "center") ? 1 : !strcmp(v, "top") ? 2 : 0;
            xml_attr(k, "wrapText", v, sizeof v); s.wrap = xml_has(k, "wrapText") && (v[0] == '1' || v[0] == 't');
            a = xml_int(k, "indent", 0); s.indent = (uint8_t)(a < 0 ? 0 : a > 15 ? 15 : a);
        }
        if (b->nst == b->cst) { int c = b->cst ? b->cst * 2 : 64; style_t *q = realloc(b->st, sizeof *q * (size_t)c); if (!q) break; b->st = q; b->cst = c; }
        b->st[b->nst++] = s;                                 /* one for one: a cell's s is its number */
    }
    if (!b->nst) { base.base = -1; style_id(b, &base); }
    free(fo); free(fi); free(bo); free(xf);
    xml_free(&d); free(t);
    return 1;
}
static const char **g_si; static int g_nsi;
static void si_text(const xn_t *x, sb_t *o, int *rich)
{
    for (const xn_t *k = x->kid; k; k = k->next) { if (xml_is(k, "t")) xml_text(k, o); else if (xml_is(k, "r")) { *rich = 1; xml_text(xml_kid(k, "t"), o); } else if (xml_is(k, "rPh")) *rich = 1; }
}
static void unescape(sb_t *o)                               /* _x000D_ */
{
    size_t w = 0;
    for (size_t i = 0; i < o->n; i++) {
        if (o->p[i] == '_' && i + 6 < o->n && o->p[i + 1] == 'x' && o->p[i + 6] == '_') { char h[5]; memcpy(h, o->p + i + 2, 4); h[4] = 0; char *e; long c = strtol(h, &e, 16); if (!*e && c < 128) { if (c != 13 && c) o->p[w++] = (char)c; i += 6; continue; } }
        o->p[w++] = o->p[i];
    }
    o->n = w;
    if (o->p) o->p[w] = 0;
}
static void read_strings(book_t *b, const char *name)
{
    xdoc_t d;
    g_si = 0; g_nsi = 0;
    char *t = part(b, name, &d);
    if (!t) return;
    int n = nth(d.root, "si");
    if (n && (g_si = calloc((size_t)n, sizeof *g_si))) for (xn_t *k = xml_kid(d.root, "si"); k; k = xml_next(k, "si")) {
        sb_t o = { 0 }; int rich = 0;
        si_text(k, &o, &rich);
        unescape(&o);
        g_si[g_nsi] = rich ? keep_si(o.p ? o.p : "", o.n, g_nsi) : keep_n(o.p ? o.p : "", o.n);
        if (STR(g_si[g_nsi])->si < 0) STR(g_si[g_nsi])->si = g_nsi;
        g_nsi++;
        sb_free(&o);
    }
    b->nsi = g_nsi;
    xml_free(&d);
    b->sst = t; b->nsst = strlen(t);
}
static int err_of(const char *s) { for (int i = 1; i < 8; i++) if (!strcmp(s, err_text(i))) return i; return E_VALUE; }
typedef struct { const char *src; int r, c; } shared_t;
static void read_cells(sheet_t *s, const xn_t *data)
{
    char v[400];
    shared_t *sh = 0; int nsh = 0, r = -1;
    for (const xn_t *w = xml_kid(data, "row"); w; w = xml_next(w, "row")) {
        r = (int)xml_int(w, "r", r + 2) - 1;
        if (r < 0 || r >= MAXR) continue;
        int c = -1;
        if (xml_has(w, "ht") || xml_int(w, "hidden", 0) || xml_int(w, "customFormat", 0)) {
            row_t *q = row_w(s, r);
            if (!q) return;
            if (xml_attr(w, "ht", v, sizeof v)) { double h = strtod(v, 0) * 20; q->h = (uint16_t)(h < 1 ? 1 : h > 8180 ? 8180 : h); q->ownh = xml_has(w, "customHeight"); }
            xml_attr(w, "hidden", v, sizeof v);
            q->hidden = xml_has(w, "hidden") && (v[0] == '1' || v[0] == 't');
            if (xml_int(w, "customFormat", 0)) { long st = xml_int(w, "s", 0); q->hasst = 1; q->st = (uint16_t)(st >= 0 && st < B->nst ? st : 0); }
        }
        for (const xn_t *x = xml_kid(w, "c"); x; x = xml_next(x, "c")) {
            int rr;
            if (xml_attr(x, "r", v, sizeof v)) { if (!ref_read(v, &rr, &c)) continue; } else c++;
            if (c >= MAXC) continue;
            cell_t *q = cell_w(s, r, c);
            long st = xml_int(x, "s", 0);
            q->st = (uint16_t)(st >= 0 && st < B->nst ? st : 0);
            char ty[12] = "";
            xml_attr(x, "t", ty, sizeof ty);
            const xn_t *vx = xml_kid(x, "v"), *f = xml_kid(x, "f");
            sb_t o = { 0 };
            xml_text(vx, &o);
            const char *val = o.p ? o.p : "";
            if (!strcmp(ty, "s")) { int i = atoi(val); if (vx && i >= 0 && i < g_nsi) { q->t = C_STR; q->s = g_si[i]; } }
            else if (!strcmp(ty, "inlineStr")) { sb_t t = { 0 }; int rich = 0; const xn_t *is = xml_kid(x, "is"); if (is) si_text(is, &t, &rich); q->t = C_STR; q->s = keep(t.p ? t.p : ""); sb_free(&t); }
            else if (!strcmp(ty, "str")) { unescape(&o); q->t = C_STR; q->s = keep(o.p ? o.p : ""); }
            else if (!strcmp(ty, "b")) { q->t = C_BOOL; q->n = val[0] == '1' || val[0] == 't'; }
            else if (!strcmp(ty, "e")) { q->t = C_ERR; q->n = err_of(val); }
            else if (!strcmp(ty, "d")) { double n; const char *fm; char *tt = strchr(o.p ? o.p : v, 'T'); if (tt) *tt = ' '; if (parse_input(val, &n, &fm)) { q->t = C_NUM; q->n = n; } else { q->t = C_STR; q->s = keep(val); } }
            else if (vx && o.n) { q->t = C_NUM; q->n = strtod(val, 0); }
            sb_free(&o);
            if (!f) continue;
            val_t was; memset(&was, 0, sizeof was);
            was.t = q->t; if (q->t == C_STR) was.s = q->s; else if (q->t) was.n = q->n; else was.t = C_NUM;
            char ft[12] = ""; const char *src = 0;
            xml_attr(f, "t", ft, sizeof ft);
            xml_text(f, &o);
            long si = xml_int(f, "si", -1);
            if (!strcmp(ft, "shared") && si >= 0 && si < 100000) {
                if (si >= nsh) { shared_t *g = realloc(sh, sizeof *g * (size_t)(si + 64)); if (!g) { sb_free(&o); break; } memset(g + nsh, 0, sizeof *g * (size_t)(si + 64 - nsh)); sh = g; nsh = (int)si + 64; }
                if (o.n) { src = keep(o.p); sh[si] = (shared_t){ src, r, c }; }
                else if (sh[si].src) { form_shift(sh[si].src, r - sh[si].r, c - sh[si].c, &o); src = keep(o.p); }
            } else if (o.n) src = keep(o.p);
            sb_free(&o);
            if (!src || !strcmp(ft, "dataTable")) continue;
            form_t *fn = form_new(src);
            if (!fn) break;
            fn->keep = 2; fn->val = was;
            if (!strcmp(ft, "array")) { fn->arr = 1; if (xml_attr(f, "ref", v, sizeof v)) { fn->aref = keep(v); if (strchr(v, ':')) fn->arr = 2; } }
            q->t = C_FORM; q->f = fn;
        }
        if (g_nomem) break;
    }
    free(sh);
}
static int range_read(const char *s, rng_t *a)
{
    int r, c, n = ref_read(s, &r, &c);
    if (!n) return 0;
    *a = (rng_t){ r, r, (int16_t)c, (int16_t)c };
    if (s[n] == ':' && ref_read(s + n + 1, &r, &c)) { a->r1 = r; a->c1 = (int16_t)c; }
    return 1;
}
static void read_sheet(sheet_t *s)
{
    xdoc_t d; char v[80];
    char *t = part(B, s->part, &d);
    if (!t) return;
    const xn_t *x = xml_kid(d.root, "sheetFormatPr"), *k;
    if (x) {
        if (xml_attr(x, "defaultRowHeight", v, sizeof v)) { s->defh = (int)(strtod(v, 0) * 20 + .5); if (s->defh < 20 || s->defh > 8180) s->defh = 300; }
        if (xml_attr(x, "defaultColWidth", v, sizeof v)) s->defw = (int32_t)(strtod(v, 0) * 256); else if (xml_attr(x, "baseColWidth", v, sizeof v)) s->defw = (int32_t)((strtod(v, 0) + 5 / 7.0 + .43) * 256);
        if (s->defw < 1 || s->defw > 65280) s->defw = 2340;
    }
    x = xml_kid(xml_kid(d.root, "sheetViews"), "sheetView");
    if (x) {
        s->nogrid = xml_has(x, "showGridLines") && !xml_int(x, "showGridLines", 1);
        long z = xml_int(x, "zoomScale", 100); s->zoom = (int)(z < 30 ? 30 : z > 400 ? 400 : z);
        if ((k = xml_kid(x, "pane")) && xml_attr(k, "state", v, sizeof v) && !strncmp(v, "frozen", 6)) { s->fr = (int)xml_int(k, "ySplit", 0); s->fc = (int)xml_int(k, "xSplit", 0); if (s->fr < 0 || s->fr > 200) s->fr = 0; if (s->fc < 0 || s->fc > 50) s->fc = 0; }
        for (k = xml_kid(x, "selection"); k; k = xml_next(k, "selection")) if (xml_attr(k, "activeCell", v, sizeof v)) { int r, c; if (ref_read(v, &r, &c)) { s->cr0 = r; s->cc0 = (int16_t)c; } }
    }
    for (k = xml_kid(xml_kid(d.root, "cols"), "col"); k; k = xml_next(k, "col")) {
        long a = xml_int(k, "min", 1), e = xml_int(k, "max", a), st = xml_int(k, "style", 0);
        if (e >= MAXC && a > 1 && e - a > 500) e = a + 60;    /* "all the others": as far as anybody looks */
        for (long c = a; c <= e && c <= MAXC && c > 0; c++) {
            col_t *q = col_get(s, (int)c - 1);
            if (xml_attr(k, "width", v, sizeof v)) q->w = (int32_t)(strtod(v, 0) * 256 + .5);
            q->own = 1; q->st = (uint16_t)(st >= 0 && st < B->nst ? st : 0);
            v[0] = 0; xml_attr(k, "hidden", v, sizeof v); q->hidden = v[0] == '1' || v[0] == 't';
        }
    }
    read_cells(s, xml_kid(d.root, "sheetData"));
    for (k = xml_kid(xml_kid(d.root, "mergeCells"), "mergeCell"); k; k = xml_next(k, "mergeCell")) {
        rng_t a;
        if (!xml_attr(k, "ref", v, sizeof v) || !range_read(v, &a)) continue;
        rng_t *q = realloc(s->m, sizeof *q * (size_t)(s->nm + 1));
        if (!q) break;
        s->m = q; q[s->nm++] = a;
    }
    v[0] = 0; xml_attr(xml_kid(d.root, "pageSetup"), "orientation", v, sizeof v); s->across = !strcmp(v, "landscape");
    xml_free(&d); free(t);
}
/* the target of a relationship, as a path in the file */
static int target(const xdoc_t *rels, const char *base, const char *id, const char *type, char *o, size_t cap)
{
    char v[300];
    for (xn_t *k = xml_kid(rels->root, "Relationship"); k; k = xml_next(k, "Relationship")) {
        if (id && (!xml_attr(k, "Id", v, sizeof v) || strcmp(v, id))) continue;
        if (type) { xml_attr(k, "Type", v, sizeof v); size_t n = strlen(v), m = strlen(type); if (n < m || strcmp(v + n - m, type)) continue; }
        if (!xml_attr(k, "Target", v, sizeof v)) return 0;
        if (v[0] == '/') strlcpy(o, v + 1, cap);
        else { strlcpy(o, base, cap); const char *t = v; while (!strncmp(t, "../", 3)) { t += 3; size_t n = strlen(o); if (n) o[n - 1] = 0; char *s = strrchr(o, '/'); if (s) s[1] = 0; else o[0] = 0; } strlcat(o, t, cap); }
        return 1;
    }
    return 0;
}
static char g_wb[200], g_wbrels[200], g_dir[200], g_styles[200], g_sst[200];     /* where the parts are */
static void places(book_t *b)
{
    xdoc_t d;
    char *t = part(b, "_rels/.rels", &d);
    if (!t || !target(&d, "", 0, "/officeDocument", g_wb, sizeof g_wb)) strcpy(g_wb, "xl/workbook.xml");
    if (t) { xml_free(&d); free(t); }
    strlcpy(g_dir, g_wb, sizeof g_dir);
    char *s = strrchr(g_dir, '/'); if (s) s[1] = 0; else g_dir[0] = 0;
    snprintf(g_wbrels, sizeof g_wbrels, "%.80s_rels/%.80s.rels", g_dir, g_wb + strlen(g_dir));
}
book_t *xlsx_read(uint8_t *file, size_t n, char *why, int cap)
{
    book_t *was = B, *b = book_new();
    char v[300], p[300];
    xdoc_t d, r;
    /* text is kept for one workbook at a time: the caller lets the old one go first */
    if (!b || was || !zip_open(&b->z, file, n)) { if (b && !was) { B = b; book_free(b); B = was; } snprintf(why, (size_t)cap, "This file is damaged, or it is no Excel file."); return 0; }
    b->has = 1; g_nomem = 0;
    B = b;
    places(b);
    char *t = part(b, g_wb, &d), *rt = part(b, g_wbrels, &r);
    if (!t || !xml_kid(d.root, "sheets")) {
        snprintf(why, (size_t)cap, zip_find(&b->z, "word/document.xml") >= 0 ? "This is a Word document. Open it with Writer." : "There is no workbook in this file.");
        if (t) { xml_free(&d); free(t); }
        if (rt) { xml_free(&r); free(rt); }
        book_free(b); B = 0;
        return 0;
    }
    xml_attr(xml_kid(d.root, "workbookPr"), "date1904", v, sizeof v);
    b->date1904 = xml_has(xml_kid(d.root, "workbookPr"), "date1904") && (v[0] == '1' || v[0] == 't');
    p[0] = 0; target(&r, g_dir, 0, "/theme", p, sizeof p); read_theme(b, p);
    if (!rt || !target(&r, g_dir, 0, "/styles", g_styles, sizeof g_styles)) g_styles[0] = 0;
    read_styles(b, g_styles);
    if (!rt || !target(&r, g_dir, 0, "/sharedStrings", g_sst, sizeof g_sst)) g_sst[0] = 0;
    read_strings(b, g_sst);
    for (xn_t *k = xml_kid(xml_kid(d.root, "sheets"), "sheet"); k; k = xml_next(k, "sheet")) {
        if (!xml_attr(k, "name", v, sizeof v)) strcpy(v, "Sheet");
        sheet_t *s = sheet_new(b, v);
        if (!s) break;
        if (xml_attr(k, "state", v, sizeof v)) s->hidden = !strncmp(v, "hidden", 6) || !strcmp(v, "veryHidden");
        if (xml_attr(k, "r:id", v, sizeof v) && rt && target(&r, g_dir, v, 0, p, sizeof p)) { s->rid = keep(v); s->part = keep(p); if (strstr(p, "chartsheet") || strstr(p, "dialogsheet")) s->hidden = 2; }
        s->id = (int)xml_int(k, "sheetId", s->id);
        if (s->id >= b->nextid) b->nextid = s->id + 1;
        sheet_add(b, b->n, s);
    }
    for (int i = 0; i < b->n; i++) if (b->s[i]->part && b->s[i]->hidden != 2) read_sheet(b->s[i]);
    xn_t *dn = xml_kid(d.root, "definedNames");
    int nn = nth(dn, "definedName");
    if (nn && (b->nm = calloc((size_t)nn, sizeof *b->nm))) for (xn_t *k = xml_kid(dn, "definedName"); k; k = xml_next(k, "definedName")) {
        sb_t o = { 0 }, a = { 0 };
        xml_text(k, &o);
        name_t *m = &b->nm[b->nnm++];
        xml_attr(k, "name", v, sizeof v);
        m->name = keep(v); m->src = keep(o.p ? o.p : ""); m->sheet = (int)xml_int(k, "localSheetId", -1);
        static const char *const at[] = { "hidden", "function", "comment", "vbProcedure", "xlm" };
        for (int i = 0; i < 5; i++) if (xml_attr(k, at[i], v, sizeof v)) { sb_printf(&a, " %s=\"", at[i]); sb_xmls(&a, v); sb_putc(&a, '"'); }
        m->attr = keep(a.p ? a.p : "");
        sb_free(&o); sb_free(&a);
    }
    b->act = (int)xml_int(xml_kid(xml_kid(d.root, "bookViews"), "workbookView"), "activeTab", 0);
    if (b->act < 0 || b->act >= b->n || b->s[b->act]->hidden) for (b->act = b->n - 1; b->act > 0 && b->s[b->act]->hidden; b->act--) ;
    xml_free(&d); free(t);
    if (rt) { xml_free(&r); free(rt); }
    free(g_si); g_si = 0;
    if (!b->n || g_nomem) { snprintf(why, (size_t)cap, b->n ? "There is not enough memory for it. Close other apps and try again." : "There are no sheets in this file."); book_free(b); B = 0; return 0; }
    b->r = b->s[b->act]->cr0; b->c = b->s[b->act]->cc0;
    b->sel = (rng_t){ b->r, b->r, b->c, b->c };
    b->changed = 0;
    calc_regen();
    return b;
}

/* ── saving ── */
#define NS "http://schemas.openxmlformats.org/spreadsheetml/2006/main"
#define RNS "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
#define HEAD "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
static void base_parts(book_t *b)
{
    static const char *const P[][2] = {
        { "[Content_Types].xml", HEAD "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/><Default Extension=\"xml\" ContentType=\"application/xml\"/>"
            "<Override PartName=\"/xl/workbook.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/><Override PartName=\"/xl/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/></Types>" },
        { "_rels/.rels", HEAD "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"" RNS "/officeDocument\" Target=\"xl/workbook.xml\"/></Relationships>" },
        { "xl/workbook.xml", HEAD "<workbook xmlns=\"" NS "\" xmlns:r=\"" RNS "\"><bookViews><workbookView/></bookViews><sheets></sheets></workbook>" },
        { "xl/_rels/workbook.xml.rels", HEAD "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rIdStyles\" Type=\"" RNS "/styles\" Target=\"styles.xml\"/></Relationships>" },
        { "xl/styles.xml", HEAD "<styleSheet xmlns=\"" NS "\"><fonts count=\"1\"><font><sz val=\"11\"/><name val=\"Calibri\"/><family val=\"2\"/></font></fonts><fills count=\"2\"><fill><patternFill patternType=\"none\"/></fill><fill><patternFill patternType=\"gray125\"/></fill></fills>"
            "<borders count=\"1\"><border><left/><right/><top/><bottom/><diagonal/></border></borders><cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs><cellXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/></cellXfs>"
            "<cellStyles count=\"1\"><cellStyle name=\"Normal\" xfId=\"0\" builtinId=\"0\"/></cellStyles></styleSheet>" } };
    for (int i = 0; i < 5; i++) zip_put(&b->z, P[i][0], P[i][1], strlen(P[i][1]));
    b->has = 1;
    b->st[0].base = 0;
}
/* text put into a part before the end tag of an element, or a new element in its place among the others */
static int before(sb_t *o, const char *all, size_t n, const char *at, const char *what, size_t nw) { size_t k = (size_t)(at - all); sb_add(o, all, k); sb_add(o, what, nw); sb_add(o, at, n - k); return 1; }
static int add_rel(book_t *b, const char *rels, const char *id, const char *type, const char *tg)
{
    size_t n; char x[400]; sb_t o = { 0 };
    char *t = zip_get(&b->z, rels, &n), *e = t ? strstr(t, "</Relationships>") : 0;
    if (!e) { free(t); return 0; }
    snprintf(x, sizeof x, "<Relationship Id=\"%s\" Type=\"" RNS "/%s\" Target=\"/%s\"/>", id, type, tg);
    before(&o, t, n, e, x, strlen(x));
    zip_put(&b->z, rels, o.p, o.n);
    sb_free(&o); free(t);
    return 1;
}
/* an element <tag ... needle ... /> taken out of a part */
static void cut_el(book_t *b, const char *name, const char *tag, const char *needle)
{
    size_t n; char *t = zip_get(&b->z, name, &n);
    if (!t) return;
    for (char *p = strstr(t, tag); p; p = strstr(p + 1, tag)) {
        char *e = strchr(p, '>');
        if (!e) break;
        char c = *e; *e = 0;
        char *hit = strstr(p, needle);
        *e = c;
        if (!hit) continue;
        if (e[-1] != '/') { char *q = strstr(e, "</"); if (q && (q = strchr(q, '>'))) e = q; }
        memmove(p, e + 1, n - (size_t)(e + 1 - t) + 1);
        n -= (size_t)(e + 1 - p);
        zip_put(&b->z, name, t, n);
        break;
    }
    free(t);
}
static void add_type(book_t *b, const char *part_, const char *type)
{
    size_t n; char x[400]; sb_t o = { 0 };
    char *t = zip_get(&b->z, "[Content_Types].xml", &n), *e = t ? strstr(t, "</Types>") : 0;
    snprintf(x, sizeof x, "PartName=\"/%s\"", part_);
    if (e && !strstr(t, x)) {
        snprintf(x, sizeof x, "<Override PartName=\"/%s\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.%s+xml\"/>", part_, type);
        before(&o, t, n, e, x, strlen(x));
        zip_put(&b->z, "[Content_Types].xml", o.p, o.n);
    }
    sb_free(&o); free(t);
}
static void out_color(sb_t *o, const char *tag, uint32_t c) { sb_printf(o, "<%s rgb=\"FF%06X\"/>", tag, (unsigned)(c & 0xFFFFFF)); }
/* a list in styles.xml with add behind it and its count right */
static void grow_list(sb_t *o, const xn_t *list, const char *tag, const char *add, size_t nadd, int count)
{
    sb_printf(o, "<%s count=\"%d\">", tag, count);
    if (list) for (const xn_t *k = list->kid; k; k = k->next) if (k->nname) xml_raw(k, o);
    sb_add(o, add, nadd);
    sb_printf(o, "</%s>", tag);
}
static int *g_xf;                                           /* a style's number in the file */
static int write_styles(book_t *b)
{
    xdoc_t d; size_t n; char v[300];
    char *t = zip_get(&b->z, g_styles, &n);
    if (!t || !xml_parse(&d, t, n)) { free(t); return 0; }
    xn_t *R = d.root, *fonts = xml_kid(R, "fonts"), *fills = xml_kid(R, "fills"), *bords = xml_kid(R, "borders"), *xfs = xml_kid(R, "cellXfs"), *fmts = xml_kid(R, "numFmts");
    int nfo = nth(fonts, "font"), nfi = nth(fills, "fill"), nbo = nth(bords, "border"), nxf = nth(xfs, "xf"), nfm = nth(fmts, "numFmt"), id = 163, got, any = 0;
    xn_t **xf = index_of(xfs, "xf", &got);
    sb_t fo = { 0 }, fi = { 0 }, bo = { 0 }, x = { 0 }, fm = { 0 };
    for (xn_t *k = xml_kid(fmts, "numFmt"); k; k = xml_next(k, "numFmt")) { int i = (int)xml_int(k, "numFmtId", 0); if (i > id) id = i; }
    int first = nfm;
    /* formats made here, to use them again */
    struct { const char *f; int id; } *mf = malloc(sizeof *mf * (size_t)(b->nst + 1)); int nmf = 0;
    int ok = (g_xf = malloc(sizeof *g_xf * (size_t)(b->nst + 1))) && mf && xf;
    for (int i = 0; ok && i < b->nst; i++) {
        style_t *s = &b->st[i];
        if (!s->own && s->base >= 0) { g_xf[i] = s->base; continue; }
        any = 1;
        const xn_t *was = s->base >= 0 && s->base < got ? xf[s->base] : got ? xf[0] : 0;
        const style_t *old = s->base >= 0 && s->base < b->nst && b->st[s->base].base == s->base && !b->st[s->base].own ? &b->st[s->base] : 0;
        long fid = xml_int(was, "fontId", 0), lid = xml_int(was, "fillId", 0), bid = xml_int(was, "borderId", 0), nid = xml_int(was, "numFmtId", 0);
        if (!old || old->font != s->font || old->size != s->size || old->bold != s->bold || old->italic != s->italic || old->under != s->under || old->strike != s->strike || old->color != s->color) {
            sb_printf(&fo, "<font>%s%s%s%s<sz val=\"%d%s\"/>", s->bold ? "<b/>" : "", s->italic ? "<i/>" : "", s->strike ? "<strike/>" : "", s->under ? "<u/>" : "", s->size / 2, s->size & 1 ? ".5" : "");
            if (s->color != NOCOL) out_color(&fo, "color", s->color);
            sb_puts(&fo, "<name val=\""); sb_xmls(&fo, s->font); sb_puts(&fo, "\"/></font>");
            fid = nfo++;
        }
        if (!old || old->fill != s->fill) { if (s->fill == NOCOL) lid = 0; else { sb_puts(&fi, "<fill><patternFill patternType=\"solid\">"); out_color(&fi, "fgColor", s->fill); sb_puts(&fi, "<bgColor indexed=\"64\"/></patternFill></fill>"); lid = nfi++; } }
        int same = old != 0;
        for (int k = 0; k < 4 && same; k++) same = old->l[k].on == s->l[k].on && old->l[k].c == s->l[k].c;
        if (!same) {
            static const char *const side[] = { "left", "right", "top", "bottom" };
            if (!s->l[0].on && !s->l[1].on && !s->l[2].on && !s->l[3].on) bid = 0;
            else {
                sb_puts(&bo, "<border>");
                for (int k = 0; k < 4; k++) { if (!s->l[k].on) { sb_printf(&bo, "<%s/>", side[k]); continue; } sb_printf(&bo, "<%s style=\"%s\">", side[k], LINES[s->l[k].on]); out_color(&bo, "color", s->l[k].c); sb_printf(&bo, "</%s>", side[k]); }
                sb_puts(&bo, "<diagonal/></border>");
                bid = nbo++;
            }
        }
        if (!old || old->fmt != s->fmt) {
            int k = fmt_builtin_id(s->fmt);
            if (k < 0) for (int q = 0; q < nmf; q++) if (mf[q].f == s->fmt) k = mf[q].id;
            if (k < 0) { k = ++id; mf[nmf].f = s->fmt; mf[nmf++].id = k; sb_printf(&fm, "<numFmt numFmtId=\"%d\" formatCode=\"", k); sb_xmls(&fm, s->fmt); sb_puts(&fm, "\"/>"); nfm++; }
            nid = k;
        }
        sb_printf(&x, "<xf numFmtId=\"%ld\" fontId=\"%ld\" fillId=\"%ld\" borderId=\"%ld\" xfId=\"%ld\" applyNumberFormat=\"1\" applyFont=\"1\" applyFill=\"1\" applyBorder=\"1\" applyAlignment=\"1\"", nid, fid, lid, bid, xml_int(was, "xfId", 0));
        if (xml_attr(was, "applyProtection", v, sizeof v)) sb_printf(&x, " applyProtection=\"%.5s\"", v);
        if (xml_attr(was, "quotePrefix", v, sizeof v)) sb_printf(&x, " quotePrefix=\"%.5s\"", v);
        sb_puts(&x, "><alignment");
        if (s->ha) sb_printf(&x, " horizontal=\"%s\"", s->ha == 1 ? "left" : s->ha == 2 ? "center" : s->ha == 3 ? "right" : "centerContinuous");
        if (s->va) sb_printf(&x, " vertical=\"%s\"", s->va == 1 ? "center" : "top");
        const xn_t *al = xml_kid(was, "alignment");
        if (xml_attr(al, "textRotation", v, sizeof v)) sb_printf(&x, " textRotation=\"%.5s\"", v);
        if (s->wrap) sb_puts(&x, " wrapText=\"1\"");
        if (s->indent) sb_printf(&x, " indent=\"%d\"", s->indent);
        if (xml_attr(al, "shrinkToFit", v, sizeof v)) sb_printf(&x, " shrinkToFit=\"%.5s\"", v);
        sb_puts(&x, "/>");
        if (xml_kid(was, "protection")) xml_raw(xml_kid(was, "protection"), &x);
        sb_puts(&x, "</xf>");
        g_xf[i] = nxf++;
    }
    if (ok && any) {
        sb_t o = { 0 };
        const char *end = R->e;
        sb_add(&o, t, (size_t)(R->open_end - t));
        if (nfm) grow_list(&o, fmts, "numFmts", fm.p ? fm.p : "", fm.n, nfm);
        (void)first;
        for (xn_t *k = R->kid; k; k = k->next) {
            if (!k->nname || xml_is(k, "numFmts")) continue;
            if (xml_is(k, "fonts")) grow_list(&o, k, "fonts", fo.p ? fo.p : "", fo.n, nfo);
            else if (xml_is(k, "fills")) grow_list(&o, k, "fills", fi.p ? fi.p : "", fi.n, nfi);
            else if (xml_is(k, "borders")) grow_list(&o, k, "borders", bo.p ? bo.p : "", bo.n, nbo);
            else if (xml_is(k, "cellXfs")) grow_list(&o, k, "cellXfs", x.p ? x.p : "", x.n, nxf);
            else xml_raw(k, &o);
        }
        const char *c = end; while (c > t && *c != '<') c--;
        sb_add(&o, c, n - (size_t)(c - t));
        if (!o.bad) zip_put(&b->z, g_styles, o.p, o.n); else ok = 0;
        sb_free(&o);
    }
    sb_free(&fo); sb_free(&fi); sb_free(&bo); sb_free(&x); sb_free(&fm);
    free(mf); free(xf);
    xml_free(&d); free(t);
    return ok;
}
static sb_t g_newsi; static int g_nnew; static str_t **g_mark; static int g_nmark, g_cmark;     /* texts that were not in the file */
static int string_id(const char *s)
{
    str_t *t = STR(s);
    if (t->si >= 0) return t->si;
    int sp = t->len && (s[0] == ' ' || s[t->len - 1] == ' ' || strchr(s, '\n') || strstr(s, "  "));
    sb_puts(&g_newsi, sp ? "<si><t xml:space=\"preserve\">" : "<si><t>");
    sb_xmls(&g_newsi, s);
    sb_puts(&g_newsi, "</t></si>");
    t->si = B->nsi + g_nnew++;
    if (g_nmark == g_cmark) { int c = g_cmark ? g_cmark * 2 : 1024; str_t **q = realloc(g_mark, sizeof *q * (size_t)c); if (!q) { g_nomem = 1; return t->si; } g_mark = q; g_cmark = c; }
    g_mark[g_nmark++] = t;
    return t->si;
}
static void out_cell(sb_t *o, const sheet_t *s, int sh, int r, int c, const cell_t *q)
{
    (void)s;
    sb_puts(o, "<c r=\""); ref_name(o, r, c); sb_putc(o, '"');
    if (g_xf[q->st]) sb_printf(o, " s=\"%d\"", g_xf[q->st]);
    if (!q->t) { sb_puts(o, "/>"); return; }
    val_t v = cell_val(sh, r, c);
    if (v.t == C_STR) sb_puts(o, q->t == C_FORM ? " t=\"str\"" : " t=\"s\""); else if (v.t == C_BOOL) sb_puts(o, " t=\"b\""); else if (v.t == C_ERR && v.n != E_LOOP) sb_puts(o, " t=\"e\"");
    sb_putc(o, '>');
    if (q->t == C_FORM) {
        sb_t f = { 0 };
        form_out(q->f->src, &f);
        if (q->f->arr) { sb_puts(o, "<f t=\"array\" ref=\""); if (q->f->aref && q->f->arr > 1) sb_puts(o, q->f->aref); else ref_name(o, r, c); sb_puts(o, "\">"); } else sb_puts(o, "<f>");
        sb_xmls(o, f.p ? f.p : ""); sb_puts(o, "</f>");
        sb_free(&f);
    }
    sb_puts(o, "<v>");
    if (v.t == C_STR) { if (q->t == C_FORM) sb_xmls(o, v.s); else sb_printf(o, "%d", string_id(v.s)); }
    else if (v.t == C_BOOL) sb_putc(o, v.n ? '1' : '0');
    else if (v.t == C_ERR) sb_puts(o, v.n == E_LOOP ? "0" : err_text((int)v.n));
    else num_text(v.n, o);
    sb_puts(o, "</v></c>");
}
static void out_data(sb_t *o, int sh)
{
    const sheet_t *s = B->s[sh];
    sb_puts(o, "<sheetData>");
    for (int r = 0; r < s->nr; r++) {
        const row_t *w = s->r[r];
        if (!w) continue;
        int n = w->n;
        while (n && !w->c[n - 1].t && !w->c[n - 1].st) n--;
        if (!n && !w->hasst && !w->h && !w->hidden) continue;
        sb_printf(o, "<row r=\"%d\"", r + 1);
        if (w->hasst) sb_printf(o, " s=\"%d\" customFormat=\"1\"", g_xf[w->st]);
        if (w->h) { sb_puts(o, " ht=\""); sb_num(o, w->h / 20.0, 2); sb_puts(o, w->ownh ? "\" customHeight=\"1\"" : "\""); }
        if (w->hidden) sb_puts(o, " hidden=\"1\"");
        sb_putc(o, '>');
        for (int c = 0; c < n; c++) if (w->c[c].t || w->c[c].st) out_cell(o, s, sh, r, c, &w->c[c]);
        sb_puts(o, "</row>");
        if (o->bad) return;
    }
    sb_puts(o, "</sheetData>");
}
static void out_cols(sb_t *o, const sheet_t *s)
{
    int any = 0;
    for (int c = 0; c < s->nc; c++) {
        const col_t *q = &s->c[c];
        if (!q->w && !q->st && !q->hidden) continue;
        int e = c;
        while (e + 1 < s->nc && !memcmp(&s->c[e + 1], q, sizeof *q)) e++;
        if (!any) sb_puts(o, "<cols>");
        any = 1;
        sb_printf(o, "<col min=\"%d\" max=\"%d\" width=\"", c + 1, e + 1);
        sb_num(o, (q->w ? q->w : s->defw) / 256.0, 6);
        sb_putc(o, '"');
        if (q->st) sb_printf(o, " style=\"%d\"", g_xf[q->st]);
        if (q->hidden) sb_puts(o, " hidden=\"1\"");
        if (q->w) sb_puts(o, " customWidth=\"1\"");
        sb_puts(o, "/>");
        c = e;
    }
    if (any) sb_puts(o, "</cols>");
}
static void out_view(sb_t *o, const sheet_t *s, const xn_t *was, int active, int r, int c)
{
    char v[60];
    sb_puts(o, "<sheetViews><sheetView");
    if (s->nogrid) sb_puts(o, " showGridLines=\"0\"");
    if (active) sb_puts(o, " tabSelected=\"1\"");
    if (s->zoom != 100) sb_printf(o, " zoomScale=\"%d\" zoomScaleNormal=\"%d\"", s->zoom, s->zoom);
    static const char *const at[] = { "showFormulas", "showRowColHeaders", "showZeros", "rightToLeft", "view" };
    for (int i = 0; i < 5; i++) if (was && xml_attr(was, at[i], v, sizeof v)) sb_printf(o, " %s=\"%s\"", at[i], v);
    sb_puts(o, " workbookViewId=\"0\">");
    const char *pane = "";
    if (s->fr || s->fc) {
        pane = s->fr && s->fc ? "bottomRight" : s->fr ? "bottomLeft" : "topRight";
        sb_puts(o, "<pane");
        if (s->fc) sb_printf(o, " xSplit=\"%d\"", s->fc);
        if (s->fr) sb_printf(o, " ySplit=\"%d\"", s->fr);
        sb_puts(o, " topLeftCell=\""); ref_name(o, s->fr, s->fc);
        sb_printf(o, "\" activePane=\"%s\" state=\"frozen\"/>", pane);
    }
    sb_puts(o, "<selection");
    if (*pane) sb_printf(o, " pane=\"%s\"", pane);
    sb_puts(o, " activeCell=\""); ref_name(o, r, c); sb_puts(o, "\" sqref=\""); ref_name(o, r, c);
    sb_puts(o, "\"/></sheetView></sheetViews>");
}
/* the order a sheet's parts must have */
static const char *const ORDER[] = { "sheetPr", "dimension", "sheetViews", "sheetFormatPr", "cols", "sheetData", "sheetCalcPr", "sheetProtection", "protectedRanges", "scenarios", "autoFilter", "sortState", "dataConsolidate", "customSheetViews", "mergeCells" };
static int place(const xn_t *k) { for (int i = 0; i < 15; i++) if (xml_is(k, ORDER[i])) return i; return 99; }
static int write_sheet(book_t *b, int i)
{
    sheet_t *s = b->s[i];
    xdoc_t d; size_t n = 0; memset(&d, 0, sizeof d);
    char *t = s->part ? zip_get(&b->z, s->part, &n) : 0;
    if (t && !xml_parse(&d, t, n)) { free(t); return 0; }
    sb_t o = { 0 };
    const xn_t *k = d.root ? d.root->kid : 0;
    int done = 0, rows, cols;
    if (t) sb_add(&o, t, (size_t)(d.root->open_end - t)); else sb_puts(&o, HEAD "<worksheet xmlns=\"" NS "\" xmlns:r=\"" RNS "\">");
    for (;;) {
        while (k && !k->nname) k = k->next;
        int at = k ? place(k) : 99;
        for (; done <= 14 && done <= at; done++) {           /* ours, each in its place */
            if (done == 1) { used(s, &rows, &cols); sb_puts(&o, "<dimension ref=\"A1"); if (rows > 1 || cols > 1) { sb_putc(&o, ':'); ref_name(&o, rows - 1, cols - 1); } sb_puts(&o, "\"/>"); }
            else if (done == 2) out_view(&o, s, d.root ? xml_kid(xml_kid(d.root, "sheetViews"), "sheetView") : 0, i == b->act, i == b->act ? b->r : s->cr0, i == b->act ? b->c : s->cc0);
            else if (done == 3 && !t) { sb_puts(&o, "<sheetFormatPr defaultRowHeight=\""); sb_num(&o, s->defh / 20.0, 2); sb_puts(&o, "\"/>"); }
            else if (done == 4) out_cols(&o, s);
            else if (done == 5) out_data(&o, i);
            else if (done == 14 && s->nm) { sb_printf(&o, "<mergeCells count=\"%d\">", s->nm); for (int q = 0; q < s->nm; q++) { sb_puts(&o, "<mergeCell ref=\""); ref_name(&o, s->m[q].r0, s->m[q].c0); sb_putc(&o, ':'); ref_name(&o, s->m[q].r1, s->m[q].c1); sb_puts(&o, "\"/>"); } sb_puts(&o, "</mergeCells>"); }
        }
        if (!k) break;
        if (at != 1 && at != 2 && at != 4 && at != 5 && at != 14) xml_raw(k, &o);
        k = k->next;
    }
    if (!t && s->across) sb_puts(&o, "<pageSetup orientation=\"landscape\"/>");
    sb_puts(&o, "</worksheet>");
    if (t) { xml_free(&d); free(t); }
    if (!s->part) {
        char p[300], id[40]; int q = 1;
        do snprintf(p, sizeof p, "%.200sworksheets/sheet%d.xml", g_dir, q++); while (zip_find(&b->z, p) >= 0);
        snprintf(id, sizeof id, "rIdSheet%d", s->id);
        for (int u = 0; u < b->nun; u++) for (int z = 0; z < b->un[u].n; z++) if (b->un[u].s[z]->id == s->id) { b->un[u].s[z]->part = keep(p); b->un[u].s[z]->rid = keep(id); }
        s->part = keep(p); s->rid = keep(id);
        add_rel(b, g_wbrels, id, "worksheet", p);
        add_type(b, p, "worksheet");
    }
    int ok = !o.bad && zip_put(&b->z, s->part, o.p, o.n);
    sb_free(&o);
    return ok;
}
static int write_book(book_t *b)
{
    xdoc_t d; size_t n; char v[80];
    char *t = zip_get(&b->z, g_wb, &n);
    if (!t || !xml_parse(&d, t, n)) { free(t); return 0; }
    sb_t o = { 0 };
    int names = 0, calc = 0;
    sb_add(&o, t, (size_t)(d.root->open_end - t));
    for (xn_t *k = d.root->kid; ; k = k ? k->next : 0) {
        if (k && !k->nname) continue;
        int late = !k || xml_is(k, "calcPr") || xml_is(k, "oleSize") || xml_is(k, "customWorkbookViews") || xml_is(k, "pivotCaches") || xml_is(k, "extLst") || xml_is(k, "definedNames") || xml_is(k, "fileRecoveryPr") || xml_is(k, "webPublishing");
        if (late && !names) {
            names = 1;
            if (b->nnm) { sb_puts(&o, "<definedNames>"); for (int i = 0; i < b->nnm; i++) { sb_puts(&o, "<definedName name=\""); sb_xmls(&o, b->nm[i].name); sb_putc(&o, '"'); if (b->nm[i].sheet >= 0) sb_printf(&o, " localSheetId=\"%d\"", b->nm[i].sheet); sb_puts(&o, b->nm[i].attr); sb_putc(&o, '>'); sb_xmls(&o, b->nm[i].src); sb_puts(&o, "</definedName>"); } sb_puts(&o, "</definedNames>"); }
        }
        if (late && !calc && !(k && xml_is(k, "definedNames"))) { calc = 1; sb_puts(&o, "<calcPr calcId=\"191029\" fullCalcOnLoad=\"1\"/>"); }
        if (!k) break;
        if (xml_is(k, "definedNames") || xml_is(k, "calcPr")) continue;
        if (xml_is(k, "sheets")) {
            sb_puts(&o, "<sheets>");
            for (int i = 0; i < b->n; i++) { sb_puts(&o, "<sheet xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" name=\""); sb_xmls(&o, b->s[i]->name); sb_printf(&o, "\" sheetId=\"%d\"%s r:id=\"%s\"/>", b->s[i]->id, b->s[i]->hidden == 1 ? " state=\"hidden\"" : "", b->s[i]->rid ? b->s[i]->rid : ""); }
            sb_puts(&o, "</sheets>");
        } else if (xml_is(k, "bookViews")) {
            sb_puts(&o, "<bookViews><workbookView");
            static const char *const at[] = { "xWindow", "yWindow", "windowWidth", "windowHeight", "tabRatio" };
            for (int i = 0; i < 5; i++) if (xml_attr(xml_kid(k, "workbookView"), at[i], v, sizeof v)) sb_printf(&o, " %s=\"%s\"", at[i], v);
            sb_printf(&o, " activeTab=\"%d\"/></bookViews>", b->act);
        } else xml_raw(k, &o);
    }
    sb_puts(&o, "</workbook>");
    xml_free(&d); free(t);
    int ok = !o.bad && zip_put(&b->z, g_wb, o.p, o.n);
    sb_free(&o);
    return ok;
}
int xlsx_write(book_t *b, sb_t *out)
{
    g_nomem = 0;
    if (!b->has) base_parts(b);
    places(b);
    { xdoc_t r; char *t = part(b, g_wbrels, &r); g_styles[0] = g_sst[0] = 0; if (t) { target(&r, g_dir, 0, "/styles", g_styles, sizeof g_styles); target(&r, g_dir, 0, "/sharedStrings", g_sst, sizeof g_sst); xml_free(&r); free(t); } }
    if (!g_styles[0]) return 0;
    char *styles; size_t nstyles;                           /* put back afterwards: what is made here is made again next time */
    if (!(styles = zip_get(&b->z, g_styles, &nstyles))) return 0;
    memset(&g_newsi, 0, sizeof g_newsi); g_nnew = 0; g_nmark = 0;
    int ok = write_styles(b);
    for (int i = 0; ok && i < b->n; i++) if (b->s[i]->hidden != 2) ok = write_sheet(b, i);
    if (ok) ok = write_book(b);
    if (ok && g_nnew) {
        sb_t o = { 0 };
        char p[260]; char *e = b->sst ? strstr(b->sst, "</sst>") : 0;
        if (!g_sst[0]) { snprintf(p, sizeof p, "%.200ssharedStrings.xml", g_dir); strlcpy(g_sst, p, sizeof g_sst); add_rel(b, g_wbrels, "rIdStrings", "sharedStrings", p); add_type(b, p, "sharedStrings"); }
        if (e) {                                            /* its counts may be left out */
            char *a = strstr(b->sst, "<sst"), *q = a;
            sb_add(&o, b->sst, (size_t)(a - b->sst));
            while (*q && *q != '>') { if (!strncmp(q, " count=\"", 8) || !strncmp(q, " uniqueCount=\"", 14)) { q = strchr(q, '"') + 1; while (*q && *q != '"') q++; if (*q) q++; continue; } sb_putc(&o, *q++); }
            sb_add(&o, q, (size_t)(e - q));
        } else sb_puts(&o, HEAD "<sst xmlns=\"" NS "\">");
        sb_add(&o, g_newsi.p, g_newsi.n);
        sb_puts(&o, "</sst>");
        ok = !o.bad && zip_put(&b->z, g_sst, o.p, o.n);
        sb_free(&o);
    }
    /* sheets that are gone, and the order in which Excel would work things out: it finds a new one */
    xdoc_t r; char *t = part(b, g_wbrels, &r);
    if (t) {
        char id[80], ty[200], p[300];
        for (xn_t *k = xml_kid(r.root, "Relationship"); k; k = xml_next(k, "Relationship")) {
            xml_attr(k, "Id", id, sizeof id); xml_attr(k, "Type", ty, sizeof ty);
            size_t l = strlen(ty);
            int chain = l > 9 && !strcmp(ty + l - 9, "calcChain"), sheet = l > 10 && !strcmp(ty + l - 10, "/worksheet"), used_ = 0;
            if (!chain && !sheet) continue;
            for (int i = 0; sheet && i < b->n; i++) if (b->s[i]->rid && !strcmp(b->s[i]->rid, id)) used_ = 1;
            if (used_ || !target(&r, g_dir, id, 0, p, sizeof p)) continue;
            char nd[340]; snprintf(nd, sizeof nd, "Id=\"%s\"", id);
            if (sheet) { int kept = 0; for (int u = 0; u < b->nun; u++) for (int z = 0; z < b->un[u].n; z++) if (b->un[u].s[z]->rid && !strcmp(b->un[u].s[z]->rid, id)) kept = 1; if (kept) for (int u = 0; u < b->nun; u++) for (int z = 0; z < b->un[u].n; z++) if (b->un[u].s[z]->rid && !strcmp(b->un[u].s[z]->rid, id)) b->un[u].s[z]->part = b->un[u].s[z]->rid = 0; }
            cut_el(b, g_wbrels, "<Relationship ", nd);
            snprintf(nd, sizeof nd, "PartName=\"/%s\"", p);
            cut_el(b, "[Content_Types].xml", "<Override", nd);
            zip_del(&b->z, p);
        }
        xml_free(&r); free(t);
    }
    if (ok) ok = zip_write(&b->z, out) && !out->bad && !g_nomem;
    zip_put(&b->z, g_styles, styles, nstyles);
    free(styles);
    for (int i = 0; i < g_nmark; i++) g_mark[i]->si = -1;
    free(g_mark); g_mark = 0; g_cmark = g_nmark = 0;
    sb_free(&g_newsi);
    free(g_xf); g_xf = 0;
    return ok;
}

/* ── .csv ── */
book_t *csv_read(const char *s, size_t n)
{
    book_t *b = book_new();
    if (!b) return 0;
    B = b; g_nomem = 0;
    book_base(b);
    const char *e = s + n, *p;
    if (n >= 3 && !memcmp(s, "\xEF\xBB\xBF", 3)) s += 3;
    int utf = 1, cnt[3] = { 0 }, q = 0, r = 0, c = 0;
    for (p = s; p < e;) if (utf8_next(&p, e) == 0xFFFD) { utf = 0; break; }
    static const char SEP[] = ";\t,";
    int lines = 0;
    for (p = s; p < e && lines < 10; p++) { if (*p == '"') q = !q; else if (!q) { if (*p == '\n') lines++; for (int i = 0; i < 3; i++) if (*p == SEP[i]) cnt[i]++; } }
    b->sep = cnt[0] >= (lines ? lines : 1) || (cnt[0] && !cnt[2]) ? ';' : cnt[1] > cnt[2] ? '\t' : ',';
    if (e - s > 4 && !strncasecmp(s, "sep=", 4)) { b->sep = s[4]; while (s < e && *s != '\n') s++; if (s < e) s++; }
    sheet_t *sh = b->s[0];
    int wide[64] = { 0 };
    sb_t f = { 0 };
    for (p = s; p < e && r < MAXR;) {
        int quoted = 0;
        f.n = 0; sb_puts(&f, ""); if (f.p) f.p[0] = 0;
        if (*p == '"') { quoted = 1; p++; while (p < e) { if (*p == '"') { if (p + 1 < e && p[1] == '"') { sb_putc(&f, '"'); p += 2; continue; } p++; break; } if (*p != '\r') { if (utf) sb_putc(&f, *p); else sb_utf8(&f, (uint8_t)*p); } p++; } }
        while (p < e && *p != b->sep && *p != '\n') { if (*p != '\r') { if (utf) sb_putc(&f, *p); else sb_utf8(&f, (uint8_t)*p); } p++; }
        if (f.n && c < MAXC) {
            const char *t = f.p;
            double v; const char *fm;
            cell_t *k = cell_w(sh, r, c);
            /* 0612345678 is a telephone number */
            if (parse_input(t, &v, &fm) && !(t[0] == '0' && t[1] >= '0' && t[1] <= '9' && !fm) && !(quoted && strspn(t, "0123456789") > 11)) { k->t = C_NUM; k->n = v; if (fm) { style_t st = b->st[k->st]; st.fmt = keep(fm); st.own = 1; k->st = (uint16_t)style_id(b, &st); } }
            else { k->t = C_STR; k->s = keep(t); }
            int l = 0; for (const char *z = t; *z && *z != '\n'; z++) l += (*z & 0xC0) != 0x80;
            if (c < 64 && l > wide[c]) wide[c] = l;
        }
        if (p >= e) break;
        if (*p == '\n') { r++; c = 0; } else c++;
        p++;
        if (g_nomem) break;
    }
    sb_free(&f);
    for (int i = 0; i < 64; i++) if (wide[i] > 8) col_get(sh, i)->w = (wide[i] > 50 ? 51 : wide[i] + 1) * 256;
    if (g_nomem) { book_free(b); B = 0; return 0; }
    b->changed = 0;
    return b;
}
void csv_write(book_t *b, sb_t *o)
{
    const sheet_t *s = b->s[b->act];
    int rows, cols;
    used(s, &rows, &cols);
    for (int r = 0; r < rows; r++) {
        for (int c = 0; c < cols; c++) {
            val_t v = cell_val(b->act, r, c);
            sb_t t = { 0 };
            if (c) sb_putc(o, b->sep);
            const char *f = b->st[cell_st(s, r, c)].fmt;
            if (v.t == C_NUM && !fmt_isdate(f)) { num_text(v.n, &t); if (b->sep == ';') { char *d = t.p ? strchr(t.p, '.') : 0; if (d) *d = ','; } }     /* with ; a comma is what Excel expects */
            else fmt_val(&b->st[cell_st(s, r, c)], &v, 0, &t, 0);
            if (t.n && (memchr(t.p, b->sep, t.n) || strpbrk(t.p, "\"\r\n"))) { sb_putc(o, '"'); for (size_t i = 0; i < t.n; i++) { if (t.p[i] == '"') sb_putc(o, '"'); sb_putc(o, t.p[i]); } sb_putc(o, '"'); }
            else if (t.n) sb_add(o, t.p, t.n);
            sb_free(&t);
        }
        sb_puts(o, "\r\n");
    }
}

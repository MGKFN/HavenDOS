/* docxin.c -- opening a .docx (and plain text). What is not understood is
   kept as XML; see doc.h. */
#include "doc.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_NO_PSD
#define STBI_NO_TGA
#define STBI_NO_PIC
#define STBI_NO_PNM
#define STBI_NO_THREAD_LOCALS
#define STBI_NO_SIMD
#define STBI_ASSERT(x) ((void)0)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#include "stb/stb_image.h"
#pragma GCC diagnostic pop

typedef struct { doc_t *d; xdoc_t rels; int wrap; const pf_t *cellpf; } rd_t;     /* rels: of the part being read; cellpf: what the table's style says of paragraphs */

/* the styles of tables: only their lines and the spacing of their text */
typedef struct { char id[40], based[40]; int lines; pf_t pf; const xn_t *ppr; } tstyle_t;
static tstyle_t g_ts[120];
static int      g_nts;
static pf_t     g_defpf;                 /* the document's defaults */
static tstyle_t *tstyle(const char *id) { for (int i = 0; i < g_nts; i++) if (!strcmp(g_ts[i].id, id)) return &g_ts[i]; return 0; }

static uint32_t color(const char *v, uint32_t none)
{
    if (!v[0] || !strcmp(v, "auto")) return none;
    return (uint32_t)strtoul(v, 0, 16) & 0xFFFFFF;
}
static const struct { const char *n; uint32_t c; } MARK[] = { { "yellow", 0xFFFF00 }, { "green", 0x00FF00 }, { "cyan", 0x00FFFF }, { "magenta", 0xFF00FF }, { "blue", 0x0000FF },
    { "red", 0xFF0000 }, { "darkBlue", 0x000080 }, { "darkCyan", 0x008080 }, { "darkGreen", 0x008000 }, { "darkMagenta", 0x800080 }, { "darkRed", 0x800000 },
    { "darkYellow", 0x808000 }, { "darkGray", 0x808080 }, { "lightGray", 0xC0C0C0 }, { "black", 0 }, { "white", 0xFFFFFF } };
static const char *const UNDER[] = { "none", "single", "double", "thick", "dotted", "dash", "wave", "words", "dotDash" };

/* w:rPr over f. extra: whether to keep the rest too */
static void rpr(doc_t *d, const xn_t *x, cf_t *f, int keep)
{
    char v[60];
    sb_t ex = { 0 };
    for (const xn_t *k = x ? x->kid : 0; k; k = k->next) {
        if (!k->nname) continue;
        if (xml_is(k, "w:b")) f->bold = (uint8_t)xml_on(k);
        else if (xml_is(k, "w:i")) f->italic = (uint8_t)xml_on(k);
        else if (xml_is(k, "w:strike")) f->strike = (uint8_t)xml_on(k);
        else if (xml_is(k, "w:caps")) f->caps = xml_on(k) ? 1 : 0;
        else if (xml_is(k, "w:smallCaps")) f->caps = xml_on(k) ? 2 : 0;
        else if (xml_is(k, "w:vanish")) f->hidden = (uint8_t)xml_on(k);
        else if (xml_is(k, "w:u")) { xml_attr(k, "w:val", v, sizeof v); f->under = v[0] ? 1 : 0; for (int i = 0; i < 9; i++) if (!strcmp(v, UNDER[i])) f->under = (uint8_t)i; }
        else if (xml_is(k, "w:color")) { xml_attr(k, "w:val", v, sizeof v); f->color = color(v, AUTO); }
        else if (xml_is(k, "w:highlight")) { xml_attr(k, "w:val", v, sizeof v); f->mark = 0; for (int i = 0; i < 16; i++) if (!strcmp(v, MARK[i].n)) f->mark = 0x01000000u | MARK[i].c; }
        else if (xml_is(k, "w:sz")) { long s = xml_int(k, "w:val", f->size); f->size = (int16_t)(s < 2 ? 2 : s > 800 ? 800 : s); }
        else if (xml_is(k, "w:vertAlign")) { xml_attr(k, "w:val", v, sizeof v); f->vert = v[0] == 's' && v[1] == 'u' ? (v[2] == 'p' ? 1 : 2) : 0; }
        else if (xml_is(k, "w:rStyle")) { xml_attr(k, "w:val", v, sizeof v); f->rstyle = (int16_t)d_str(d, v, strlen(v)); }
        else if (xml_is(k, "w:rFonts")) {
            if (xml_attr(k, "w:asciiTheme", v, sizeof v) || xml_attr(k, "w:hAnsiTheme", v, sizeof v)) strlcpy(v, strncmp(v, "major", 5) ? d->minor : d->major, sizeof v);
            else if (!xml_attr(k, "w:ascii", v, sizeof v)) xml_attr(k, "w:hAnsi", v, sizeof v);
            if (v[0]) f->font = (int16_t)d_str(d, v, strlen(v));
        }
        else if (xml_is(k, "w:szCs") || xml_is(k, "w:bCs") || xml_is(k, "w:iCs") || xml_is(k, "w:rPrChange") || xml_is(k, "w:ins") || xml_is(k, "w:del")) ;
        else if (keep) xml_raw(k, &ex);
    }
    if (keep) f->extra = (int16_t)(ex.n ? d_str(d, ex.p, ex.n) : 0);
    sb_free(&ex);
}
static void ppr(doc_t *d, const xn_t *x, pf_t *f, int keep)
{
    char v[60];
    sb_t ex = { 0 };
    for (const xn_t *k = x ? x->kid : 0; k; k = k->next) {
        if (!k->nname) continue;
        if (xml_is(k, "w:jc")) { xml_attr(k, "w:val", v, sizeof v); f->align = !strcmp(v, "center") ? 1 : !strcmp(v, "right") || !strcmp(v, "end") ? 2 : !strcmp(v, "both") || !strcmp(v, "distribute") ? 3 : 0; }
        else if (xml_is(k, "w:ind")) {
            f->left = (int)xml_int(k, "w:left", xml_int(k, "w:start", f->left));
            f->right = (int)xml_int(k, "w:right", xml_int(k, "w:end", f->right));
            if (xml_has(k, "w:hanging")) f->first = -(int)xml_int(k, "w:hanging", 0);
            else f->first = (int)xml_int(k, "w:firstLine", f->first);
        }
        else if (xml_is(k, "w:spacing")) {
            f->before = xml_int(k, "w:beforeAutospacing", 0) ? 280 : (int)xml_int(k, "w:before", f->before);
            f->after = xml_int(k, "w:afterAutospacing", 0) ? 280 : (int)xml_int(k, "w:after", f->after);
            f->line = (int)xml_int(k, "w:line", f->line);
            if (f->line < 20) f->line = 240;
            if (xml_attr(k, "w:lineRule", v, sizeof v)) f->lrule = !strcmp(v, "exact") ? 1 : !strcmp(v, "atLeast") ? 2 : 0;
        }
        else if (xml_is(k, "w:numPr")) {
            f->num = (int16_t)xml_int(xml_kid(k, "w:numId"), "w:val", f->num);
            long l = xml_int(xml_kid(k, "w:ilvl"), "w:val", f->lvl);
            f->lvl = (uint8_t)(l < 0 || l > 8 ? 0 : l);
        }
        else if (xml_is(k, "w:keepNext")) f->keepnext = (uint8_t)xml_on(k);
        else if (xml_is(k, "w:pageBreakBefore")) f->pagebefore = (uint8_t)xml_on(k);
        else if (xml_is(k, "w:contextualSpacing")) f->tight = (uint8_t)xml_on(k);
        else if (xml_is(k, "w:pStyle") || xml_is(k, "w:rPr") || xml_is(k, "w:pPrChange")) ;
        else {
            if (xml_is(k, "w:tabs")) {
                tabs_t t = d->ts[f->tabs];
                for (xn_t *q = xml_kid(k, "w:tab"); q; q = xml_next(q, "w:tab")) {
                    int pos = (int)xml_int(q, "w:pos", 0), i = 0;
                    xml_attr(q, "w:val", v, sizeof v);
                    for (i = 0; i < t.n && t.t[i].pos < pos; i++) ;
                    if (i < t.n && t.t[i].pos == pos) { t.n--; memmove(&t.t[i], &t.t[i + 1], sizeof(tab_t) * (size_t)(t.n - i)); }
                    if (!strcmp(v, "clear") || !strcmp(v, "bar") || t.n == 16) continue;
                    memmove(&t.t[i + 1], &t.t[i], sizeof(tab_t) * (size_t)(t.n - i));
                    memset(&t.t[i], 0, sizeof(tab_t));
                    t.t[i].pos = pos; t.t[i].kind = !strcmp(v, "center") ? 1 : !strcmp(v, "right") || !strcmp(v, "end") || !strcmp(v, "decimal") ? 2 : 0;
                    xml_attr(q, "w:leader", v, sizeof v);
                    t.t[i].dots = v[0] && strcmp(v, "none"); t.n++;
                }
                f->tabs = (int16_t)d_tabs(d, &t);
            }
            if (xml_is(k, "w:pBdr")) f->bdr = (int16_t)d_str(d, k->s, (size_t)(k->e - k->s));
            if (xml_is(k, "w:shd")) { xml_attr(k, "w:fill", v, sizeof v); f->shade = v[0] && strcmp(v, "auto") ? 0x01000000u | color(v, 0) : 0; }
            if (keep) xml_raw(k, &ex);
        }
    }
    if (keep) f->extra = (int16_t)(ex.n ? d_str(d, ex.p, ex.n) : 0);
    sb_free(&ex);
}

/* ── the parts beside the text ── */
static char *part(doc_t *d, const char *name, xdoc_t *x)
{
    size_t n;
    char *t = zip_get(&d->z, name, &n);
    if (t && xml_parse(x, t, n)) return t;
    free(t);
    memset(x, 0, sizeof *x);
    return 0;
}
/* the name of a part, as another one says it: "media/a.png" beside word/document.xml */
static void beside(const char *from, const char *to, char *out, size_t cap)
{
    if (*to == '/') { strlcpy(out, to + 1, cap); return; }
    strlcpy(out, from, cap);
    char *s = strrchr(out, '/');
    if (s) s[1] = 0; else out[0] = 0;
    while (!strncmp(to, "../", 3)) { to += 3; size_t l = strlen(out); if (l) out[l - 1] = 0; if ((s = strrchr(out, '/'))) s[1] = 0; else out[0] = 0; }
    strlcat(out, to, cap);
}
static void rels_name(const char *of, char *out, size_t cap)
{
    const char *s = strrchr(of, '/');
    size_t n = s ? (size_t)(s - of) + 1 : 0;
    strlcpy(out, of, n + 1 < cap ? n + 1 : cap);
    strlcat(out, "_rels/", cap); strlcat(out, of + n, cap); strlcat(out, ".rels", cap);
}
static int rel_target(const xdoc_t *r, const char *id, const char *type, char *out, int cap)
{
    char v[200];
    for (xn_t *k = xml_kid(r->root, "Relationship"); k; k = xml_next(k, "Relationship")) {
        if (id) { xml_attr(k, "Id", v, sizeof v); if (strcmp(v, id)) continue; }
        if (type) { xml_attr(k, "Type", v, sizeof v); size_t a = strlen(v), b = strlen(type); if (a < b || strcmp(v + a - b, type)) continue; }
        xml_attr(k, "TargetMode", v, sizeof v);
        if (!strcmp(v, "External")) continue;
        return xml_attr(k, "Target", out, cap);
    }
    return 0;
}
static void theme(doc_t *d, const char *name)
{
    xdoc_t x;
    char *t = part(d, name, &x);
    strcpy(d->major, "Calibri Light"); strcpy(d->minor, "Calibri");
    xn_t *f = xml_kid(xml_kid(x.root, "a:themeElements"), "a:fontScheme");
    char v[40];
    if (xml_attr(xml_kid(xml_kid(f, "a:majorFont"), "a:latin"), "typeface", v, sizeof v) && v[0]) strcpy(d->major, v);
    if (xml_attr(xml_kid(xml_kid(f, "a:minorFont"), "a:latin"), "typeface", v, sizeof v) && v[0]) strcpy(d->minor, v);
    xml_free(&x); free(t);
}
static void resolve(doc_t *d, int i, const cf_t *cd, const pf_t *pd, int deep)
{
    style_t *s = &d->st[i];
    if (s->done) return;
    char v[40];
    s->based = -1;
    if (xml_attr(xml_kid(s->x, "w:basedOn"), "w:val", v, sizeof v) && deep < 20) s->based = d_style(d, v);
    if (s->based == i) s->based = -1;
    if (s->based >= 0) resolve(d, s->based, cd, pd, deep + 1);
    s = &d->st[i];
    s->cf = s->based >= 0 ? d->st[s->based].cf : *cd;
    s->pf = s->based >= 0 ? d->st[s->based].pf : *pd;
    ppr(d, xml_kid(s->x, "w:pPr"), &s->pf, 0);
    rpr(d, xml_kid(s->x, "w:rPr"), &s->cf, 0);
    s->pf.style = (int16_t)i;
    s->done = 1;
}
static void styles(doc_t *d, const char *name)
{
    xdoc_t x;
    char *t = part(d, name, &x), v[60];
    cf_t cd; pf_t pd;
    g_nts = 0;
    memset(&cd, 0, sizeof cd); memset(&pd, 0, sizeof pd);
    cd.color = AUTO; cd.size = 20; cd.font = (int16_t)d_str(d, "Times New Roman", 15); pd.line = 240;
    xn_t *df = xml_kid(x.root, "w:docDefaults");
    rpr(d, xml_kid(xml_kid(df, "w:rPrDefault"), "w:rPr"), &cd, 0);
    ppr(d, xml_kid(xml_kid(df, "w:pPrDefault"), "w:pPr"), &pd, 0);
    for (xn_t *k = xml_kid(x.root, "w:style"); k; k = xml_next(k, "w:style")) {
        xml_attr(k, "w:type", v, sizeof v);
        int kind = !strcmp(v, "paragraph") ? 0 : !strcmp(v, "character") ? 1 : 2;
        if (kind == 2) {
            if (strcmp(v, "table") || g_nts == 120) continue;
            tstyle_t *q = &g_ts[g_nts++];
            memset(q, 0, sizeof *q);
            xml_attr(k, "w:styleId", q->id, sizeof q->id);
            xml_attr(xml_kid(k, "w:basedOn"), "w:val", q->based, sizeof q->based);
            xn_t *b = xml_kid(xml_kid(k, "w:tblPr"), "w:tblBorders"), *b1 = xml_kid(b, "w:insideH");
            if (!b1) b1 = xml_kid(b, "w:top");
            q->lines = b1 ? (xml_attr(b1, "w:val", v, sizeof v), strcmp(v, "none") && strcmp(v, "nil")) : -1;
            q->ppr = xml_kid(k, "w:pPr");
            continue;
        }
        if (d->nst >= d->cst) { int c = d->cst ? d->cst * 2 : 64; style_t *q = realloc(d->st, sizeof *q * (size_t)c); if (!q) break; d->st = q; d->cst = c; }
        style_t *s = &d->st[d->nst];
        memset(s, 0, sizeof *s);
        xml_attr(k, "w:styleId", s->id, sizeof s->id);
        xml_attr(xml_kid(k, "w:name"), "w:val", s->name, sizeof s->name);
        s->kind = kind; s->x = k; s->dflt = (int)xml_int(k, "w:default", 0);
        xml_attr(k, "w:default", v, sizeof v);
        if (!strcmp(v, "true")) s->dflt = 1;
        d->nst++;
    }
    for (int i = 0; i < d->nst; i++) resolve(d, i, &cd, &pd, 0);
    g_defpf = pd;
    for (int i = 0; i < g_nts; i++) {
        const tstyle_t *up[8] = { &g_ts[i] };
        int n = 1;
        while (n < 8 && up[n - 1]->based[0] && (up[n] = tstyle(up[n - 1]->based))) { if (g_ts[i].lines < 0) g_ts[i].lines = up[n]->lines; n++; }
        g_ts[i].pf = pd;
        while (n--) ppr(d, up[n]->ppr, &g_ts[i].pf, 0);
        if (g_ts[i].lines < 0) g_ts[i].lines = 0;
    }
    for (int i = 0; i < d->nst; i++) d->st[i].x = 0;
    /* the first one must be the default paragraph style: paragraphs without a name use it */
    for (int i = 1; i < d->nst; i++) if (d->st[i].dflt && !d->st[i].kind) {
        style_t s = d->st[0]; d->st[0] = d->st[i]; d->st[i] = s;
        for (int k = 0; k < d->nst; k++) { if (d->st[k].based == 0) d->st[k].based = i; else if (d->st[k].based == i) d->st[k].based = 0; d->st[k].pf.style = (int16_t)k; }
        break;
    }
    if (d->nst && d->st[0].kind) d->nst = 0;             /* no paragraph style at all */
    if (!d->nst) { doc_base(d); d->st[0].cf = cd; d->st[0].pf = pd; }
    xml_free(&x); free(t);
}
static void level(const xn_t *k, lvl_t *l, doc_t *d)
{
    char v[60];
    pf_t p; memset(&p, 0, sizeof p);
    l->start = (int)xml_int(xml_kid(k, "w:start"), "w:val", 1);
    xml_attr(xml_kid(k, "w:numFmt"), "w:val", l->fmt, sizeof l->fmt);
    xml_attr(xml_kid(k, "w:lvlText"), "w:val", v, sizeof v);
    strlcpy(l->text, v, sizeof l->text);
    ppr(d, xml_kid(k, "w:pPr"), &p, 0);
    l->left = p.left; l->first = p.first;
    l->bullet = !strcmp(l->fmt, "bullet");
}
static void numbering(doc_t *d, const char *name)
{
    xdoc_t x;
    char *t = part(d, name, &x);
    int na = 0, nn = 0;
    for (xn_t *k = xml_kid(x.root, "w:abstractNum"); k; k = xml_next(k, "w:abstractNum")) na++;
    for (xn_t *k = xml_kid(x.root, "w:num"); k; k = xml_next(k, "w:num")) nn++;
    d->ab = calloc((size_t)na + 1, sizeof *d->ab); d->nu = calloc((size_t)nn + 1, sizeof *d->nu);
    if (!d->ab || !d->nu) { xml_free(&x); free(t); return; }
    for (xn_t *k = xml_kid(x.root, "w:abstractNum"); k; k = xml_next(k, "w:abstractNum")) {
        absnum_t *a = &d->ab[d->nab++];
        a->id = (int)xml_int(k, "w:abstractNumId", 0);
        for (xn_t *l = xml_kid(k, "w:lvl"); l; l = xml_next(l, "w:lvl")) { long i = xml_int(l, "w:ilvl", 0); if (i >= 0 && i < 9) level(l, &a->l[i], d); }
    }
    for (xn_t *k = xml_kid(x.root, "w:num"); k; k = xml_next(k, "w:num")) {
        num_t *n = &d->nu[d->nnu++];
        long ab = xml_int(xml_kid(k, "w:abstractNumId"), "w:val", 0);
        n->id = (int)xml_int(k, "w:numId", 0); n->abs = 0;
        for (int i = 0; i < d->nab; i++) if (d->ab[i].id == ab) n->abs = i;
        for (int i = 0; i < 9; i++) n->start[i] = -1;
        for (xn_t *o = xml_kid(k, "w:lvlOverride"); o; o = xml_next(o, "w:lvlOverride")) { long i = xml_int(o, "w:ilvl", 0); if (i >= 0 && i < 9) n->start[i] = (int)xml_int(xml_kid(o, "w:startOverride"), "w:val", -1); }
    }
    if (!d->nab) d->nnu = 0;
    xml_free(&x); free(t);
}

/* ── pictures ── */
static int image_of(rd_t *r, const char *rid, const char *from)
{
    doc_t *d = r->d;
    char to[200], name[64];
    if (!rel_target(&r->rels, rid, 0, to, sizeof to)) return -1;
    beside(from, to, name, sizeof name);
    for (int i = 0; i < d->nim; i++) if (!strcmp(d->im[i].part, name)) return i;
    if (d->nim >= d->cim) { int c = d->cim ? d->cim * 2 : 16; img_t *q = realloc(d->im, sizeof *q * (size_t)c); if (!q) return -1; d->im = q; d->cim = c; }
    img_t *m = &d->im[d->nim];
    memset(m, 0, sizeof *m);
    strlcpy(m->part, name, sizeof m->part); strlcpy(m->rid, rid, sizeof m->rid);
    return d->nim++;
}
static hv_image *decode(const uint8_t *data, size_t n)
{
    int w, h, c;
    if (n > 0x7fffffff || !stbi_info_from_memory(data, (int)n, &w, &h, &c) || (long long)w * h > 60000000) return 0;
    uint8_t *p = stbi_load_from_memory(data, (int)n, &w, &h, &c, 4);
    if (!p) return 0;
    hv_image *im = malloc(sizeof *im);
    if (!im) { free(p); return 0; }
    im->w = w; im->h = h; im->px = (uint32_t *)(void *)p;
    for (int i = 0; i < w * h; i++) { uint8_t *b = p + 4 * (size_t)i; uint32_t v = (uint32_t)b[3] << 24 | (uint32_t)b[0] << 16 | (uint32_t)b[1] << 8 | b[2]; memcpy(b, &v, 4); }
    if ((w > 1800 || h > 1800)) {                       /* a photo: this much is enough for paper, and memory is not endless */
        double k = 1800.0 / (w > h ? w : h);
        hv_image *s = hv_image_scaled(im, (int)(w * k) + 1, (int)(h * k) + 1);
        if (s) { free(im->px); free(im); im = s; }
    }
    return im;
}
hv_image *img_get(doc_t *d, int k)
{
    if (k < 0 || k >= d->nim) return 0;
    img_t *m = &d->im[k];
    if (m->im || m->bad) return m->im;
    if (!m->data && d->haszip) m->data = (uint8_t *)zip_get(&d->z, m->part, &m->n);
    m->im = m->data ? decode(m->data, m->n) : 0;
    m->bad = !m->im;
    return m->im;
}
int add_image(doc_t *d, uint8_t *data, size_t n)
{
    hv_image *im = decode(data, n);
    if (!im) { free(data); return -1; }
    if (d->nim >= d->cim) { int c = d->cim ? d->cim * 2 : 16; img_t *q = realloc(d->im, sizeof *q * (size_t)c); if (!q) { free(data); return -1; } d->im = q; d->cim = c; }
    img_t *m = &d->im[d->nim];
    memset(m, 0, sizeof *m);
    m->data = data; m->n = n; m->im = im; m->isnew = 1;
    obj_t o; memset(&o, 0, sizeof o);
    o.kind = O_IMG; o.img = d->nim++;
    int max = d->pw - d->ml - d->mr;
    int w, h, c;
    if (!stbi_info_from_memory(data, (int)n, &w, &h, &c)) { w = im->w; h = im->h; }
    o.w = w * 15; o.h = h * 15;                           /* 96 dots an inch */
    if (o.w > max) { o.h = (int)((long long)o.h * max / o.w); o.w = max; }
    if (o.h > d->ph / 2) { o.w = (int)((long long)o.w * (d->ph / 2) / o.h); o.h = d->ph / 2; }
    return d_obj(d, &o);
}

/* ── the text ── */
static int g_old;
static xn_t *deep(xn_t *x, const char *name)
{
    if (!x) return 0;
    if (xml_is(x, name)) return x;
    for (xn_t *k = x->kid; k; k = k->next) { xn_t *f = k->nname ? deep(k, name) : 0; if (f) return f; }
    return 0;
}
static void add_ch(para_t *p, uint32_t c, int f, int o) { ch_t t = { c, (uint16_t)f, (uint16_t)o }; para_ins(p, p->n, &t, 1); }
static void add_raw(rd_t *r, para_t *p, int f, const char *s, const char *e, int kind, int outer, const char *label)
{
    obj_t o; memset(&o, 0, sizeof o);
    o.kind = (uint8_t)kind; o.outer = (uint8_t)outer; o.img = -1;
    o.raw = d_str(r->d, s, (size_t)(e - s));
    strlcpy(o.label, label, sizeof o.label);
    if (kind == O_CHIP) r->d->lost++;
    add_ch(p, OBJ, f, d_obj(r->d, &o));
}
static void drawing(rd_t *r, para_t *p, int f, xn_t *x, const char *from)
{
    doc_t *d = r->d;
    xn_t *blip = deep(x, "a:blip"), *ext = deep(x, "wp:extent"), *old = deep(x, "v:imagedata");
    char rid[40] = "";
    if (blip) xml_attr(blip, "r:embed", rid, sizeof rid); else if (old) xml_attr(old, "r:id", rid, sizeof rid);
    int im = rid[0] ? image_of(r, rid, from) : -1;
    if (im < 0) { add_raw(r, p, f, x->s, x->e, O_CHIP, 0, deep(x, "c:chart") ? "chart" : deep(x, "wps:txbx") || deep(x, "v:textbox") ? "text box" : "drawing"); return; }
    obj_t o; memset(&o, 0, sizeof o);
    o.kind = O_IMG; o.img = im;
    o.w = (int)(xml_int(ext, "cx", 0) / 635); o.h = (int)(xml_int(ext, "cy", 0) / 635);
    if (!ext) {                                           /* the old way: style="width:120pt;height:90pt" */
        char st[200]; xn_t *sh = deep(x, "v:shape"); char *q;
        if (xml_attr(sh, "style", st, sizeof st)) {
            if ((q = strstr(st, "width:"))) o.w = (int)(strtod(q + 6, 0) * 20);
            if ((q = strstr(st, "height:"))) o.h = (int)(strtod(q + 7, 0) * 20);
        }
    }
    if (o.w < 20 || o.h < 20) { hv_image *q = img_get(d, im); o.w = q ? q->w * 15 : 1000; o.h = q ? q->h * 15 : 1000; }
    o.raw = d_str(d, x->s, (size_t)(x->e - x->s));
    add_ch(p, OBJ, f, d_obj(d, &o));
}
static void inlines(rd_t *r, para_t *p, xn_t *k, const cf_t *base, const char *from);
static int is_field(const xn_t *k, const char *type) { char v[20]; xn_t *c = xml_kid(k, "w:fldChar"); return xml_is(k, "w:r") && c && xml_attr(c, "w:fldCharType", v, sizeof v) && !strcmp(v, type); }

static void run(rd_t *r, para_t *p, xn_t *x, const cf_t *base, const char *from)
{
    doc_t *d = r->d;
    cf_t f = *base;
    xn_t *pr = xml_kid(x, "w:rPr"), *rs = xml_kid(pr, "w:rStyle");
    char v[60];
    if (rs) {                                             /* a character style, under what the run says itself */
        xml_attr(rs, "w:val", v, sizeof v);
        int s = d_style(d, v);
        if (s >= 0 && d->st[s].kind) {
            const cf_t *c = &d->st[s].cf, *z = &d->st[0].cf;       /* what differs from plain text is what it sets */
            if (c->bold) f.bold = 1;
            if (c->italic) f.italic = 1;
            if (c->under) f.under = c->under;
            if (c->strike) f.strike = 1;
            if (c->vert) f.vert = c->vert;
            if (c->caps) f.caps = c->caps;
            if (c->color != AUTO && c->color != z->color) f.color = c->color;
            if (c->mark) f.mark = c->mark;
            (void)z;
        }
    }
    rpr(d, pr, &f, 1);
    f.wrap = (int16_t)r->wrap;
    int fi = d_cf(d, &f);
    for (xn_t *k = x->kid; k; k = k->next) {
        if (!k->nname || xml_is(k, "w:rPr") || xml_is(k, "w:lastRenderedPageBreak")) continue;
        if (xml_is(k, "w:t")) { for (xn_t *t = k->kid; t; t = t->next) { const char *s = t->s; while (s < t->e) { uint32_t c = xml_char(&s, t->e); if (c == '\n' || c == '\r' || c == '\t') c = ' '; if (c >= 32) add_ch(p, c, fi, 0); } } }
        else if (xml_is(k, "w:tab")) add_ch(p, '\t', fi, 0);
        else if (xml_is(k, "w:br") || xml_is(k, "w:cr")) { xml_attr(k, "w:type", v, sizeof v); add_ch(p, !strcmp(v, "page") ? BRK_P : BRK_L, fi, 0); }
        else if (xml_is(k, "w:noBreakHyphen")) add_ch(p, 0x2011, fi, 0);
        else if (xml_is(k, "w:softHyphen")) add_ch(p, 0xAD, fi, 0);
        else if (xml_is(k, "w:sym")) { xml_attr(k, "w:char", v, sizeof v); add_ch(p, (uint32_t)strtoul(v, 0, 16) & 0xFFFF, fi, 0); }
        else if (xml_is(k, "w:drawing") || xml_is(k, "w:pict")) drawing(r, p, fi, k, from);
        else if (xml_is(k, "mc:AlternateContent")) { if (deep(k, "a:blip")) drawing(r, p, fi, k, from); else add_raw(r, p, fi, k->s, k->e, O_CHIP, 0, deep(k, "w:txbxContent") ? "text box" : "drawing"); }
        else if (xml_is(k, "w:footnoteReference") || xml_is(k, "w:endnoteReference")) { snprintf(v, sizeof v, "%ld", xml_int(k, "w:id", 1)); add_raw(r, p, fi, k->s, k->e, O_NOTE, 0, v); r->d->lost++; }
        else if (xml_is(k, "w:object")) drawing(r, p, fi, k, from);
        else if (xml_is(k, "w:fldChar") || xml_is(k, "w:instrText") || xml_is(k, "w:footnoteRef") || xml_is(k, "w:endnoteRef") || xml_is(k, "w:separator") || xml_is(k, "w:continuationSeparator") ||
                 xml_is(k, "w:annotationRef") || xml_is(k, "w:commentReference") || xml_is(k, "w:delText") || xml_is(k, "w:delInstrText") || xml_is(k, "w:ptab"))
            add_raw(r, p, fi, k->s, k->e, O_HIDE, 0, "");
        else add_raw(r, p, fi, k->s, k->e, O_CHIP, 0, "object");
    }
}
static void inlines(rd_t *r, para_t *p, xn_t *k, const cf_t *base, const char *from)
{
    doc_t *d = r->d;
    for (; k; k = k->next) {
        if (!k->nname || xml_is(k, "w:pPr") || xml_is(k, "w:proofErr")) continue;
        int fi = p->n ? p->t[p->n - 1].f : p->endf;
        if (xml_is(k, "w:r")) {
            if (is_field(k, "begin")) {                   /* a page number is a thing of its own */
                sb_t in = { 0 };
                xn_t *q = k;
                int nest = 0;
                for (; q; q = q->next) { if (is_field(q, "begin")) nest++; xml_text(xml_kid(q, "w:instrText"), &in); if (is_field(q, "end") && !--nest) break; }
                char *s = in.p ? in.p : (char *)"";
                while (*s == ' ') s++;
                int kind = !strncmp(s, "PAGE", 4) && (s[4] == ' ' || !s[4]) ? O_PAGE : !strncmp(s, "NUMPAGES", 8) ? O_PAGES : 0;
                sb_free(&in);
                if (q && kind) {
                    xn_t *with = xml_next(k, "w:r");
                    cf_t f = *base;
                    rpr(d, xml_kid(xml_kid(k, "w:rPr") || !with ? k : with, "w:rPr"), &f, 1);
                    f.wrap = (int16_t)r->wrap;
                    add_raw(r, p, d_cf(d, &f), k->s, q->e, kind, 1, "");
                    k = q;
                    continue;
                }
            }
            run(r, p, k, base, from);
        }
        else if (xml_is(k, "w:hyperlink") || xml_is(k, "w:ins") || xml_is(k, "w:smartTag") || xml_is(k, "w:moveTo") || xml_is(k, "w:fldSimple")) {
            char v[60] = "";
            if (xml_is(k, "w:fldSimple") && xml_attr(k, "w:instr", v, sizeof v) && (strstr(v, "PAGE ") || strstr(v, "NUMPAGES") || !strcmp(v, "PAGE"))) {
                xn_t *q = deep(k, "w:r");
                cf_t f = *base;
                rpr(d, xml_kid(q, "w:rPr"), &f, 1);
                add_raw(r, p, d_cf(d, &f), k->s, k->e, strstr(v, "NUMPAGES") ? O_PAGES : O_PAGE, 1, "");
                continue;
            }
            int was = r->wrap;
            sb_t w = { 0 };                               /* the start tags around it, from the outside in */
            if (was) sb_puts(&w, d->s[was]);
            sb_add(&w, k->s, (size_t)(k->open_end - k->s));
            if (k->open_end[-2] == '/') { add_raw(r, p, fi, k->s, k->e, O_HIDE, 1, ""); sb_free(&w); continue; }
            r->wrap = d_str(d, w.p, w.n);
            sb_free(&w);
            inlines(r, p, k->kid, base, from);
            r->wrap = was;
        }
        else if (xml_is(k, "w:sdt")) inlines(r, p, xml_kid(xml_kid(k, "w:sdtContent"), "w:r") ? xml_kid(k, "w:sdtContent")->kid : 0, base, from);
        else if (xml_is(k, "m:oMath") || xml_is(k, "m:oMathPara")) add_raw(r, p, fi, k->s, k->e, O_CHIP, 1, "formula");
        else add_raw(r, p, fi, k->s, k->e, O_HIDE, 1, "");       /* bookmarks, comments' ranges, what was deleted */
    }
}
static para_t *paragraph(rd_t *r, xn_t *x, const char *from)
{
    doc_t *d = r->d;
    char v[60];
    int s = 0;
    xn_t *pr = xml_kid(x, "w:pPr");
    if (xml_attr(xml_kid(pr, "w:pStyle"), "w:val", v, sizeof v)) { s = d_style(d, v); if (s < 0 || d->st[s].kind) s = 0; }
    para_t *p = para_new(d, s);
    int snum = p->pf.num;
    xn_t *np = xml_kid(pr, "w:numPr"), *ind = xml_kid(pr, "w:ind");
    /* the list's own indents lie between the style's and the paragraph's */
    pf_t t = p->pf;
    ppr(d, np ? pr : 0, &t, 0);
    int num = np ? t.num : snum, lvl = np ? t.lvl : p->pf.lvl;
    if (num) for (int i = 0; i < d->nnu; i++) if (d->nu[i].id == num) { lvl_t *l = &d->ab[d->nu[i].abs].l[lvl]; if (np || !p->pf.left) { p->pf.left = l->left; p->pf.first = l->first; } }
    (void)ind;
    if (r->cellpf) {                                      /* a table's style goes over the defaults, and under all the rest */
        if (p->pf.after == g_defpf.after) p->pf.after = r->cellpf->after;
        if (p->pf.before == g_defpf.before) p->pf.before = r->cellpf->before;
        if (p->pf.line == g_defpf.line && p->pf.lrule == g_defpf.lrule) { p->pf.line = r->cellpf->line; p->pf.lrule = r->cellpf->lrule; }
    }
    ppr(d, pr, &p->pf, 1);
    cf_t f = d->st[s].cf;
    rpr(d, xml_kid(pr, "w:rPr"), &f, 0);
    p->endf = (uint16_t)d_cf(d, &f);
    inlines(r, p, x->kid, &d->st[s].cf, from);
    return p;
}
static void blocks(rd_t *r, xn_t *k, para_t ***l, int *n, int *cap, int tbl, int row, int cell, const char *from);
static void table(rd_t *r, xn_t *x, para_t ***l, int *n, int *cap, const char *from)
{
    doc_t *d = r->d;
    table_t t; memset(&t, 0, sizeof t);
    int col[64], nr = 0;
    char v[60];
    xn_t *pr = xml_kid(x, "w:tblPr");
    for (xn_t *g = xml_kid(xml_kid(x, "w:tblGrid"), "w:gridCol"); g && t.ncol < 64; g = xml_next(g, "w:gridCol")) col[t.ncol++] = (int)xml_int(g, "w:w", 1000);
    for (xn_t *q = xml_kid(x, "w:tr"); q; q = xml_next(q, "w:tr")) nr++;
    if (!nr) return;
    row_t *rows = calloc((size_t)nr, sizeof *rows);
    if (!rows) return;
    if (pr) t.pr = (int16_t)d_str(d, pr->s, (size_t)(pr->e - pr->s));
    t.x = (int)xml_int(xml_kid(pr, "w:tblInd"), "w:w", 0);
    /* lines: when it says so, or its style is any but the plain one */
    xn_t *bo = xml_kid(pr, "w:tblBorders");
    if (bo) { xml_attr(xml_kid(bo, "w:insideH") ? xml_kid(bo, "w:insideH") : xml_kid(bo, "w:top"), "w:val", v, sizeof v); t.lines = v[0] && strcmp(v, "none") && strcmp(v, "nil"); }
    tstyle_t *ts = xml_attr(xml_kid(pr, "w:tblStyle"), "w:val", v, sizeof v) ? tstyle(v) : 0;
    if (!bo && ts) t.lines = ts->lines;
    if (g_old) t.x -= 108;                                 /* before Word 2013 the text lined up with the margin, not the line */
    t.nrow = nr; t.r = rows; t.col = col;
    nr = 0;
    int widest = 0;
    for (xn_t *q = xml_kid(x, "w:tr"); q; q = xml_next(q, "w:tr"), nr++) {
        row_t *w = &rows[nr];
        xn_t *tp = xml_kid(q, "w:trPr");
        if (tp) w->pr = (int16_t)d_str(d, tp->s, (size_t)(tp->e - tp->s));
        w->head = xml_on(xml_kid(tp, "w:tblHeader"));
        int nc = 0, sum = 0;
        for (xn_t *c = xml_kid(q, "w:tc"); c; c = xml_next(c, "w:tc")) nc++;
        if (!(w->c = calloc((size_t)nc + 1, sizeof(cell_t)))) break;
        for (xn_t *c = xml_kid(q, "w:tc"); c; c = xml_next(c, "w:tc")) {
            cell_t *e = &w->c[w->n];
            xn_t *cp = xml_kid(c, "w:tcPr"), *vm = xml_kid(cp, "w:vMerge");
            if (cp) e->pr = (int16_t)d_str(d, cp->s, (size_t)(cp->e - cp->s));
            e->span = (int)xml_int(xml_kid(cp, "w:gridSpan"), "w:val", 1);
            if (e->span < 1) e->span = 1;
            e->w = (int)xml_int(xml_kid(cp, "w:tcW"), "w:w", 0);
            if (vm) { xml_attr(vm, "w:val", v, sizeof v); e->vm = !strcmp(v, "restart") ? 1 : 2; }
            if (xml_attr(xml_kid(cp, "w:shd"), "w:fill", v, sizeof v) && strcmp(v, "auto")) e->shade = 0x01000000u | color(v, 0);
            sum += e->span; w->n++;
        }
        if (sum > widest) widest = sum;
    }
    if (widest > 64) widest = 64;
    while (t.ncol < widest) { col[t.ncol] = t.ncol ? col[t.ncol - 1] : (d->pw - d->ml - d->mr) / widest; t.ncol++; }   /* no grid, or one too short */
    int id = d_table(d, &t) + 1, made = 0;
    r->cellpf = ts ? &ts->pf : 0;
    nr = 0;
    for (xn_t *q = xml_kid(x, "w:tr"); q; q = xml_next(q, "w:tr"), nr++) {
        int nc = 0;
        for (xn_t *c = xml_kid(q, "w:tc"); c; c = xml_next(c, "w:tc"), nc++) {
            int was = *n;
            blocks(r, c->kid, l, n, cap, id, nr, nc, from);
            if (*n == was) { para_t *e = para_new(d, 0); e->tbl = id; e->row = nr; e->cell = nc; list_ins(l, n, cap, *n, e); }
            made++;
        }
    }
    for (int i = 0; i < t.nrow; i++) free(rows[i].c);
    free(rows);
    r->cellpf = 0;
    (void)made;
}
static void blocks(rd_t *r, xn_t *k, para_t ***l, int *n, int *cap, int tbl, int row, int cell, const char *from)
{
    doc_t *d = r->d;
    for (; k; k = k->next) {
        if (!k->nname || xml_is(k, "w:tcPr") || xml_is(k, "w:sectPr")) continue;
        para_t *p = 0;
        if (xml_is(k, "w:p")) p = paragraph(r, k, from);
        else if (xml_is(k, "w:tbl") && !tbl) { table(r, k, l, n, cap, from); continue; }
        else if (xml_is(k, "w:sdt")) { xn_t *c = xml_kid(k, "w:sdtContent"); if (c) blocks(r, c->kid, l, n, cap, tbl, row, cell, from); continue; }
        else if (xml_is(k, "w:ins") || xml_is(k, "w:customXml")) { blocks(r, k->kid, l, n, cap, tbl, row, cell, from); continue; }
        else if (xml_is(k, "w:bookmarkStart") || xml_is(k, "w:bookmarkEnd") || xml_is(k, "w:proofErr")) continue;
        else { p = para_new(d, 0); p->raw = (int16_t)d_str(d, k->s, (size_t)(k->e - k->s)); d->lost++; }
        p->tbl = tbl; p->row = row; p->cell = cell;
        list_ins(l, n, cap, *n, p);
    }
}
static void header(rd_t *r, int slot, const char *name)
{
    doc_t *d = r->d;
    xdoc_t x, was = r->rels;
    char rn[100];
    char *t = part(d, name, &x), *rt;
    if (!t) return;
    rels_name(name, rn, sizeof rn);
    rt = part(d, rn, &r->rels);
    int cap = 0;
    blocks(r, x.root->kid, &d->hf[slot], &d->nhf[slot], &cap, 0, 0, 0, name);
    strlcpy(d->hfpart[slot], name, sizeof d->hfpart[slot]);
    xml_free(&r->rels); free(rt);
    r->rels = was;
    xml_free(&x); free(t);
}
static void section(rd_t *r, const xn_t *s)
{
    doc_t *d = r->d;
    char v[60], id[40], to[200], name[64];
    xn_t *sz = xml_kid(s, "w:pgSz"), *m = xml_kid(s, "w:pgMar");
    d->pw = (int)xml_int(sz, "w:w", d->pw); d->ph = (int)xml_int(sz, "w:h", d->ph);
    d->ml = (int)xml_int(m, "w:left", d->ml); d->mr = (int)xml_int(m, "w:right", d->mr);
    d->mt = abs((int)xml_int(m, "w:top", d->mt)); d->mb = abs((int)xml_int(m, "w:bottom", d->mb));
    d->mhead = (int)xml_int(m, "w:header", d->mhead); d->mfoot = (int)xml_int(m, "w:footer", d->mfoot);
    if (d->pw < 2000 || d->pw > 40000) d->pw = 11906;
    if (d->ph < 2000 || d->ph > 40000) d->ph = 16838;
    if (d->ml + d->mr > d->pw - 1000) d->ml = d->mr = d->pw / 8;
    if (d->mt + d->mb > d->ph - 1000) d->mt = d->mb = d->ph / 8;
    d->titlepg = xml_on(xml_kid(s, "w:titlePg"));
    for (int foot = 0; foot < 2; foot++) {
        const char *tag = foot ? "w:footerReference" : "w:headerReference";
        for (xn_t *k = xml_kid(s, tag); k; k = xml_next(k, tag)) {
            xml_attr(k, "w:type", v, sizeof v); xml_attr(k, "r:id", id, sizeof id);
            int slot = !strcmp(v, "default") ? foot : !strcmp(v, "first") ? 2 + foot : -1;
            if (slot < 0 || d->nhf[slot] || !rel_target(&r->rels, id, 0, to, sizeof to)) continue;
            beside(d->docpart, to, name, sizeof name);
            header(r, slot, name);
        }
    }
}

doc_t *docx_read(uint8_t *file, size_t n, char *why, int cap)
{
    doc_t *d = doc_new();
    rd_t r; memset(&r, 0, sizeof r); r.d = d;
    xdoc_t x, tmp;
    char *t, *rt, name[64], to[200], rn[100];
    if (!zip_open(&d->z, file, n)) {
        zip_close(&d->z); doc_free(d);
        strlcpy(why, n > 8 && file && !memcmp(why, "", 1) ? "This is not a Word document (.docx), or it is damaged or has a password." : "It is damaged.", (size_t)cap);
        return 0;
    }
    d->haszip = 1;
    strcpy(d->docpart, "word/document.xml");
    t = part(d, "_rels/.rels", &tmp);
    if (t && rel_target(&tmp, 0, "/officeDocument", to, sizeof to)) strlcpy(d->docpart, *to == '/' ? to + 1 : to, sizeof d->docpart);
    xml_free(&tmp); free(t);
    t = part(d, d->docpart, &x);
    xn_t *body = xml_kid(x.root, "w:body");
    if (!body) { strlcpy(why, "There is no text in it that Writer can read.", (size_t)cap); xml_free(&x); free(t); doc_free(d); return 0; }
    rels_name(d->docpart, rn, sizeof rn);
    rt = part(d, rn, &r.rels);
    strcpy(name, "word/theme/theme1.xml");
    if (rel_target(&r.rels, 0, "/theme", to, sizeof to)) beside(d->docpart, to, name, sizeof name);
    theme(d, name);
    strcpy(name, "word/styles.xml");
    if (rel_target(&r.rels, 0, "/styles", to, sizeof to)) beside(d->docpart, to, name, sizeof name);
    styles(d, name);
    strcpy(name, "word/numbering.xml");
    if (rel_target(&r.rels, 0, "/numbering", to, sizeof to)) beside(d->docpart, to, name, sizeof name);
    numbering(d, name);
    strcpy(name, "word/settings.xml");
    char *st = part(d, name, &tmp);
    d->deftab = (int)xml_int(xml_kid(tmp.root, "w:defaultTabStop"), "w:val", 720);
    if (d->deftab < 100) d->deftab = 720;
    d->sumgap = xml_on(xml_kid(xml_kid(tmp.root, "w:compat"), "w:doNotUseHTMLParagraphAutoSpacing"));
    g_old = 1;
    for (xn_t *k = xml_kid(xml_kid(tmp.root, "w:compat"), "w:compatSetting"); k; k = xml_next(k, "w:compatSetting")) {
        char v[40];
        if (xml_attr(k, "w:name", v, sizeof v) && !strcmp(v, "compatibilityMode") && xml_int(k, "w:val", 0) >= 15) g_old = 0;
    }
    xml_free(&tmp); free(st);

    d->pre = strndup(x.text, (size_t)(x.root->open_end - x.text));
    xn_t *s = xml_kid(body, "w:sectPr");
    if (s) d->sect = strndup(s->s, (size_t)(s->e - s->s));
    if (s) section(&r, s);
    blocks(&r, body->kid, &d->p, &d->n, &d->cap, 0, 0, 0, d->docpart);
    if (!d->n || d->p[d->n - 1]->tbl) list_ins(&d->p, &d->n, &d->cap, d->n, para_new(d, 0));     /* there is a line after a table */
    doc_base(d);
    xml_free(&x); free(t); xml_free(&r.rels); free(rt);
    return d;
}
doc_t *text_read(const char *t, size_t n)
{
    doc_t *d = doc_new();
    doc_base(d);
    const char *p = t, *e = t + n;
    if (n >= 3 && !memcmp(t, "\xEF\xBB\xBF", 3)) p += 3;
    int utf = 1;                                          /* or one byte a letter, as older programs write */
    for (const char *q = p; q < e; ) if (utf8_next(&q, e) == 0xFFFD) { utf = 0; break; }
    para_t *l = para_new(d, 0);
    if (n) { l->pf.after = 0; l->pf.line = 240; }
    pf_t pf = l->pf;
    while (p < e) {
        uint32_t c = utf ? utf8_next(&p, e) : (uint8_t)*p++;
        if (c == '\r') { if (p < e && *p == '\n') continue; c = '\n'; }
        if (c == '\n') { list_ins(&d->p, &d->n, &d->cap, d->n, l); l = para_new(d, 0); l->pf = pf; continue; }
        if (c >= 32 || c == '\t' || c == BRK_P) add_ch(l, c, l->endf, 0);
    }
    list_ins(&d->p, &d->n, &d->cap, d->n, l);
    return d;
}

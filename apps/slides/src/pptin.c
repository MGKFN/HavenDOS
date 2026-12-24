/* pptin.c -- opening a .pptx. See deck.h: what is not understood stays in
   the shape's own XML, and pptout.c puts it back. */
#include "deck.h"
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
#include "../../writer/src/stb/stb_image.h"
#pragma GCC diagnostic pop

/* ── relationships ── */
void rel_path(const char *from, const char *target, char *o, int cap)      /* "../media/a.png" seen from a part */
{
    if (*target == '/') { strlcpy(o, target + 1, (size_t)cap); return; }
    strlcpy(o, from, (size_t)cap);
    char *e = strrchr(o, '/');
    if (e) *e = 0; else o[0] = 0;
    while (!strncmp(target, "../", 3)) { target += 3; e = strrchr(o, '/'); if (e) *e = 0; else o[0] = 0; }
    if (o[0]) strlcat(o, "/", (size_t)cap);
    strlcat(o, target, (size_t)cap);
}
int home_read(deck_t *d, const char *part)
{
    char name[96], v[200], to[2100];
    const char *b = strrchr(part, '/');
    size_t n;
    home_t *q = realloc(d->home, sizeof *q * (size_t)(d->nhome + 1));
    if (!q) return -1;
    d->home = q;
    home_t *h = &q[d->nhome];
    memset(h, 0, sizeof *h);
    strlcpy(h->part, part, sizeof h->part);
    int dir = b ? (int)(b - part) + 1 : 0;
    snprintf(name, sizeof name, "%.*s_rels/%s.rels", dir, part, part + dir);
    char *t = zip_get(&d->z, name, &n);
    xdoc_t x;
    if (t && xml_parse(&x, t, n)) {
        int c = 0;
        for (xn_t *k = xml_kid(x.root, "Relationship"); k; k = xml_next(k, "Relationship")) c++;
        h->r = calloc((size_t)c + 1, sizeof(rel_t));
        for (xn_t *k = xml_kid(x.root, "Relationship"); k && h->r; k = xml_next(k, "Relationship")) {
            rel_t *r = &h->r[h->n++];
            xml_attr(k, "Id", r->id, sizeof r->id);
            xml_attr(k, "Type", v, sizeof v);
            strlcpy(r->type, strrchr(v, '/') ? strrchr(v, '/') + 1 : v, sizeof r->type);
            r->url = dk_str(d, v, strlen(v));
            r->ext = xml_attr(k, "TargetMode", v, sizeof v) && !strcmp(v, "External");
            xml_attr(k, "Target", to, sizeof to);
            if (!r->ext) { rel_path(part, to, v, sizeof v); strcpy(to, v); }
            r->target = dk_str(d, to, strlen(to));
            if (!r->url || !r->target) h->n--;
        }
        xml_free(&x);
    }
    free(t);
    return d->nhome++;
}
const rel_t *rel_get(const deck_t *d, int home, const char *id)
{
    if (home >= 0 && home < d->nhome) for (int i = 0; i < d->home[home].n; i++) if (!strcmp(d->home[home].r[i].id, id)) return &d->home[home].r[i];
    return 0;
}
static const rel_t *rel_type(const deck_t *d, int home, const char *type)
{
    if (home >= 0) for (int i = 0; i < d->home[home].n; i++) if (!strcmp(d->home[home].r[i].type, type)) return &d->home[home].r[i];
    return 0;
}

/* ── pictures ── */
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
    if (w > 1920 || h > 1920) {
        double k = 1920.0 / (w > h ? w : h);
        hv_image *s = hv_image_scaled(im, (int)(w * k) + 1, (int)(h * k) + 1);
        if (s) { free(im->px); free(im); im = s; }
    }
    return im;
}
static img_t *img_add(deck_t *d)
{
    if (d->nim >= d->cim) { int c = d->cim ? d->cim * 2 : 16; img_t *q = realloc(d->im, sizeof *q * (size_t)c); if (!q) return 0; d->im = q; d->cim = c; }
    img_t *m = &d->im[d->nim++];
    memset(m, 0, sizeof *m);
    return m;
}
static int img_part(deck_t *d, const char *part)
{
    for (int i = 0; i < d->nim; i++) if (!strcmp(d->im[i].part, part)) return i;
    img_t *m = img_add(d);
    if (!m) return -1;
    strlcpy(m->part, part, sizeof m->part);
    return d->nim - 1;
}
hv_image *img_get(deck_t *d, int k)
{
    if (k < 0 || k >= d->nim) return 0;
    img_t *m = &d->im[k];
    if (m->im || m->bad) return m->im;
    if (!m->data) m->data = (uint8_t *)zip_get(&d->z, m->part, &m->n);
    m->im = m->data ? decode(m->data, m->n) : 0;
    m->bad = !m->im;
    return m->im;
}
int img_size(deck_t *d, int k, int *w, int *h)
{
    int c;
    if (k < 0 || k >= d->nim || !img_get(d, k)) return 0;
    if (!stbi_info_from_memory(d->im[k].data, (int)d->im[k].n, w, h, &c)) { *w = d->im[k].im->w; *h = d->im[k].im->h; }
    return 1;
}
int add_image(deck_t *d, uint8_t *data, size_t n)
{
    for (int i = 0; i < d->nim; i++) if (d->im[i].data && d->im[i].n == n && !memcmp(d->im[i].data, data, n)) { free(data); return i; }
    hv_image *im = decode(data, n);
    img_t *m = im ? img_add(d) : 0;
    if (!m) { free(data); return -1; }
    m->data = data; m->n = n; m->im = im; m->isnew = 1;
    return d->nim - 1;
}

/* ── colours, fills, lines ── */
static const char *const SCHEME[] = { "dk1", "lt1", "dk2", "lt2", "accent1", "accent2", "accent3", "accent4", "accent5", "accent6", "hlink", "folHlink", "bg1", "tx1", "bg2", "tx2", "phClr" };
static int scheme(const char *v) { for (int i = 0; i < 17; i++) if (!strcmp(v, SCHEME[i])) return i; return C_TX1; }
static col_t color(const xn_t *x)                         /* the first colour inside x */
{
    static const struct { const char *n; uint32_t c; } name[] = { { "black", 0 }, { "white", 0xFFFFFF }, { "red", 0xFF0000 }, { "green", 0x008000 }, { "blue", 0x0000FF }, { "yellow", 0xFFFF00 }, { "gray", 0x808080 }, { "grey", 0x808080 },
        { "orange", 0xFFA500 }, { "purple", 0x800080 }, { "pink", 0xFFC0CB }, { "cyan", 0x00FFFF }, { "magenta", 0xFF00FF }, { "lime", 0x00FF00 }, { "navy", 0x000080 }, { "teal", 0x008080 }, { "maroon", 0x800000 }, { "brown", 0xA52A2A },
        { "silver", 0xC0C0C0 }, { "gold", 0xFFD700 }, { "ltGray", 0xD3D3D3 }, { "dkGray", 0xA9A9A9 }, { "dkBlue", 0x00008B }, { "ltBlue", 0xADD8E6 } };
    static const char *const op[] = { "a:lumMod", "a:lumOff", "a:tint", "a:shade", "a:alpha", "a:satMod", "a:satOff" };
    col_t c;
    char v[40];
    memset(&c, 0, sizeof c);
    for (const xn_t *k = x ? x->kid : 0; k; k = k->next) {
        if (xml_is(k, "a:srgbClr")) { xml_attr(k, "val", v, sizeof v); c.kind = 1; c.rgb = (uint32_t)strtoul(v, 0, 16) & 0xFFFFFF; }
        else if (xml_is(k, "a:schemeClr")) { xml_attr(k, "val", v, sizeof v); c.kind = 2; c.idx = (uint8_t)scheme(v); }
        else if (xml_is(k, "a:sysClr")) { c.kind = 1; if (xml_attr(k, "lastClr", v, sizeof v)) c.rgb = (uint32_t)strtoul(v, 0, 16) & 0xFFFFFF; else { xml_attr(k, "val", v, sizeof v); c.rgb = strstr(v, "indow") && !strstr(v, "ext") ? 0xFFFFFF : 0; } }
        else if (xml_is(k, "a:prstClr")) { xml_attr(k, "val", v, sizeof v); c.kind = 1; for (int i = 0; i < 24; i++) if (!strcmp(name[i].n, v)) c.rgb = name[i].c; }
        else if (xml_is(k, "a:scrgbClr")) { c.kind = 1; c.rgb = (uint32_t)(xml_int(k, "r", 0) * 255 / 100000) << 16 | (uint32_t)(xml_int(k, "g", 0) * 255 / 100000) << 8 | (uint32_t)(xml_int(k, "b", 0) * 255 / 100000); }
        else if (xml_is(k, "a:hslClr")) { c.kind = 1; c.rgb = 0x808080; }
        else continue;
        for (const xn_t *m = k->kid; m; m = m->next) for (int i = 0; i < 7; i++) if (xml_is(m, op[i]) && c.nmod < 5) { c.op[c.nmod] = (uint8_t)i; c.v[c.nmod++] = (int)xml_int(m, "val", 100000); }
        break;
    }
    return c;
}
static int blip(deck_t *d, int home, const xn_t *x)       /* the picture of a blipFill */
{
    char id[24];
    const xn_t *b = xml_kid(x, "a:blip");
    if (!b || !xml_attr(b, "r:embed", id, sizeof id)) return -1;
    const rel_t *r = rel_get(d, home, id);
    return r && !r->ext ? img_part(d, r->target) : -1;
}
static fill_t one_fill(deck_t *d, int home, const xn_t *k)
{
    fill_t f;
    memset(&f, 0, sizeof f);
    f.img = -1;
    if (xml_is(k, "a:noFill")) f.kind = 1;
    else if (xml_is(k, "a:solidFill")) { f.kind = 2; f.c[0] = color(k); if (!f.c[0].kind) f.c[0] = c_rgb(0xFFFFFF); }
    else if (xml_is(k, "a:pattFill")) { f.kind = 2; f.c[0] = color(xml_kid(k, "a:bgClr")); if (!f.c[0].kind) f.c[0] = color(xml_kid(k, "a:fgClr")); if (!f.c[0].kind) f.c[0] = c_rgb(0xFFFFFF); }
    else if (xml_is(k, "a:gradFill")) {
        const xn_t *l = xml_kid(k, "a:gsLst"), *lin = xml_kid(k, "a:lin");
        for (const xn_t *g = xml_kid(l, "a:gs"); g; g = xml_next(g, "a:gs")) {
            if (f.nstop == 6) { f.c[5] = color(g); f.pos[5] = (int)xml_int(g, "pos", 100000); continue; }    /* more than six: the last one stands at the end */
            f.c[f.nstop] = color(g); f.pos[f.nstop++] = (int)xml_int(g, "pos", 0);
        }
        for (int i = 1; i < f.nstop; i++) for (int j = i; j && f.pos[j] < f.pos[j - 1]; j--) { col_t c = f.c[j]; int p = f.pos[j]; f.c[j] = f.c[j - 1]; f.pos[j] = f.pos[j - 1]; f.c[j - 1] = c; f.pos[j - 1] = p; }
        f.kind = f.nstop > 1 ? 3 : f.nstop ? 2 : 1;
        f.ang = lin ? (int)xml_int(lin, "ang", 0) : 5400000;
        f.path = !lin && xml_kid(k, "a:path");
    } else if (xml_is(k, "a:blipFill")) { f.img = blip(d, home, k); f.kind = 4; f.tile = xml_kid(k, "a:tile") != 0; }
    return f;
}
static fill_t fill_in(deck_t *d, int home, const xn_t *x, raw_t *raw)      /* among x's children */
{
    fill_t f;
    memset(&f, 0, sizeof f);
    for (const xn_t *k = x ? x->kid : 0; k; k = k->next) if (k->nname && (f = one_fill(d, home, k)).kind) { if (raw) { raw->s = k->s; raw->n = (int)(k->e - k->s); } return f; }
    return f;
}
static pen_t pen_of(deck_t *d, int home, const xn_t *x)
{
    static const char *const ds[] = { "solid", "dash", "sysDash", "dot", "sysDot", "lgDash", "dashDot", "lgDashDot", "sysDashDot" };
    pen_t p;
    char v[24];
    memset(&p, 0, sizeof p);
    if (!x) return p;
    p.f = fill_in(d, home, x, 0);
    if (xml_has(x, "w")) { p.w = (int)xml_int(x, "w", 9525); p.set |= 1; }
    const xn_t *k = xml_kid(x, "a:prstDash");
    if (k) { xml_attr(k, "val", v, sizeof v); p.set |= 2; for (int i = 0; i < 9; i++) if (!strcmp(v, ds[i])) p.dash = (uint8_t)(i == 0 ? 0 : i == 3 || i == 4 ? 2 : i >= 6 ? 3 : 1); }
    if ((k = xml_kid(x, "a:headEnd"))) { xml_attr(k, "type", v, sizeof v); p.set |= 4; p.head = v[0] && strcmp(v, "none") ? (!strcmp(v, "oval") ? 2 : 1) : 0; }
    if ((k = xml_kid(x, "a:tailEnd"))) { xml_attr(k, "type", v, sizeof v); p.set |= 8; p.tail = v[0] && strcmp(v, "none") ? (!strcmp(v, "oval") ? 2 : 1) : 0; }
    return p;
}

/* ── text ── */
static int is_true(const xn_t *x, const char *a) { char v[8]; return xml_attr(x, a, v, sizeof v) && (!strcmp(v, "1") || !strcmp(v, "true")); }
static cf_t rpr(deck_t *d, int home, const xn_t *x)
{
    cf_t f;
    char v[60];
    memset(&f, 0, sizeof f);
    if (!x) return f;
    if (xml_has(x, "b")) { f.set |= F_B; f.bold = (uint8_t)is_true(x, "b"); }
    if (xml_has(x, "i")) { f.set |= F_I; f.italic = (uint8_t)is_true(x, "i"); }
    if (xml_attr(x, "u", v, sizeof v)) { f.set |= F_U; f.under = strcmp(v, "none") != 0; }
    if (xml_attr(x, "strike", v, sizeof v)) { f.set |= F_S; f.strike = strcmp(v, "noStrike") != 0; }
    if (xml_has(x, "sz")) { f.set |= F_SIZE; f.size = (int)xml_int(x, "sz", 1800); if (f.size < 100) f.size = 100; if (f.size > 400000) f.size = 400000; }
    if (xml_has(x, "baseline")) { f.set |= F_VERT; f.vert = (int)xml_int(x, "baseline", 0); }
    if (xml_attr(x, "cap", v, sizeof v)) { f.set |= F_CAPS; f.caps = !strcmp(v, "all") ? 1 : !strcmp(v, "small") ? 2 : 0; }
    int stage = 0;                                        /* 0 before the fill's place, 1 between it and the font's, 2 after */
    for (const xn_t *k = x->kid; k; k = k->next) {
        if (!k->nname) continue;
        fill_t c = one_fill(d, home, k);
        if (c.kind) { if (c.kind != 1 && c.kind != 4) { f.set |= F_COL; f.col = c.c[0]; } stage = 1; continue; }
        if (xml_is(k, "a:latin")) { if (xml_attr(k, "typeface", v, sizeof v) && v[0]) { f.set |= F_FONT; f.font = 0; for (int i = 0; i < d->ncf; i++) if (d->cf[i].font && !strcmp(d->cf[i].font, v)) f.font = d->cf[i].font; if (!f.font) f.font = dk_str(d, v, strlen(v)); } stage = 2; continue; }
        if (xml_is(k, "a:ea") || xml_is(k, "a:cs") || xml_is(k, "a:sym") || !strncmp(k->name, "a:hlink", 7) || xml_is(k, "a:rtl") || xml_is(k, "a:extLst")) stage = 2;
        else if (!xml_is(k, "a:ln") && !stage) stage = 1;
        if (xml_is(k, "a:hlinkClick") && xml_has(k, "r:id")) f.link = 1;
        raw_t *r = stage == 0 ? &f.pre : stage == 1 ? &f.mid : &f.post;
        if (!r->n) r->s = k->s;
        r->n = (int)(k->e - r->s);
    }
    return f;
}
static const char *const AUTONUM[] = { "arabicPeriod", "arabicParenR", "alphaLcPeriod", "alphaUcPeriod", "alphaLcParenR", "romanLcPeriod", "romanUcPeriod", "arabicPlain", "arabicParenBoth", "alphaUcParenR" };
static int spacing(const xn_t *x, int none)               /* 1/1000 %, or -1/100 pt */
{
    const xn_t *p = xml_kid(x, "a:spcPct"), *t = xml_kid(x, "a:spcPts");
    char v[24];
    if (p) { xml_attr(p, "val", v, sizeof v); return strchr(v, '%') ? atoi(v) * 1000 : atoi(v); }
    return t ? -(int)xml_int(t, "val", 0) : none;
}
static pf_t ppr(const xn_t *x)
{
    pf_t f;
    char v[60];
    memset(&f, 0, sizeof f);
    if (!x) return f;
    f.lvl = (uint8_t)xml_int(x, "lvl", 0);
    if (f.lvl > 8) f.lvl = 8;
    if (xml_attr(x, "algn", v, sizeof v)) { f.set |= P_ALIGN; f.align = !strcmp(v, "ctr") ? 1 : !strcmp(v, "r") ? 2 : !strncmp(v, "just", 4) || !strcmp(v, "dist") ? 3 : 0; }
    if (xml_has(x, "marL")) { f.set |= P_LEFT; f.left = (int)xml_int(x, "marL", 0); }
    if (xml_has(x, "indent")) { f.set |= P_IND; f.ind = (int)xml_int(x, "indent", 0); }
    for (const xn_t *k = x->kid; k; k = k->next) {
        if (!k->nname) continue;
        if (xml_is(k, "a:lnSpc")) { f.set |= P_LINE; f.line = spacing(k, 100000); }
        else if (xml_is(k, "a:spcBef")) { f.set |= P_BEF; f.bef = spacing(k, 0); }
        else if (xml_is(k, "a:spcAft")) { f.set |= P_AFT; f.aft = spacing(k, 0); }
        else if (xml_is(k, "a:buNone")) { f.set |= P_BU; f.bu = 1; }
        else if (xml_is(k, "a:buBlip")) { f.set |= P_BU; f.bu = 2; f.buch = 0x2022; }
        else if (xml_is(k, "a:buChar")) { f.set |= P_BU; f.bu = 2; xml_attr(k, "char", v, sizeof v); const char *p = v; f.buch = v[0] ? utf8_next(&p, v + strlen(v)) : 0x2022; }
        else if (xml_is(k, "a:buAutoNum")) { f.set |= P_BU; f.bu = 3; xml_attr(k, "type", v, sizeof v); f.start = (int)xml_int(k, "startAt", 1); for (int i = 0; i < 10; i++) if (!strcmp(v, AUTONUM[i])) f.num = (uint8_t)i; }
        else if (xml_is(k, "a:buClr")) { f.set |= P_BUCOL; f.bucol = color(k); }
        else if (xml_is(k, "a:buSzPct")) { f.set |= P_BUSZ; xml_attr(k, "val", v, sizeof v); f.busz = strchr(v, '%') ? atoi(v) * 1000 : atoi(v); }
        else if (xml_is(k, "a:buFont")) { f.set |= P_BUFONT; xml_attr(k, "typeface", v, sizeof v); f.bufont = strstr(v, "ingdings") ? "Wingdings" : strstr(v, "ymbol") ? "Symbol" : "Arial"; }
        else if (xml_is(k, "a:tabLst") || xml_is(k, "a:extLst")) { if (!f.post.n) f.post.s = k->s; f.post.n = (int)(k->e - f.post.s); }
    }
    if ((f.set & P_BU) && f.bu == 2 && f.buch < 0x100 && f.bufont && f.bufont[0] != 'A') f.buch += 0xF000;       /* a sign of Wingdings or Symbol */
    return f;
}
static lvl_t *lst(deck_t *d, int home, const xn_t *x)     /* a:lstStyle and the like: nine levels */
{
    int any = 0;
    char n[16];
    for (const xn_t *k = x ? x->kid : 0; k; k = k->next) any |= k->nname > 0;
    if (!any) return 0;
    lvl_t *l = (lvl_t *)(void *)dk_str(d, 0, sizeof(lvl_t) * 9);
    if (!l) return 0;
    const xn_t *def = xml_kid(x, "a:defPPr");
    for (int i = 0; i < 9; i++) {
        snprintf(n, sizeof n, "a:lvl%dpPr", i + 1);
        const xn_t *k = xml_kid(x, n);
        if (def) { l[i].pf = ppr(def); l[i].cf = rpr(d, home, xml_kid(def, "a:defRPr")); }
        if (k) { pf_t p = ppr(k); cf_t c = rpr(d, home, xml_kid(k, "a:defRPr")); pf_add(&l[i].pf, &p); cf_add(&l[i].cf, &c); }
        l[i].cf.link = 0; l[i].cf.pre.n = l[i].cf.mid.n = l[i].cf.post.n = 0;
    }
    return l;
}
static void add_text(para_t *p, const xn_t *t, int f)
{
    ch_t c;
    memset(&c, 0, sizeof c);
    c.f = (uint16_t)f;
    for (const xn_t *k = t ? t->kid : 0; k; k = k->next) if (!k->nname) for (const char *s = k->s; s < k->e;) { c.c = xml_char(&s, k->e); if (c.c == '\n' || c.c == '\r') continue; if (c.c == BRK || c.c >= 32 || c.c == '\t') para_ins(p, p->n, &c, 1); }
}
static void body_props(body_t *b, const xn_t *x)
{
    static const char *const in[] = { "lIns", "tIns", "rIns", "bIns" };
    char v[16];
    if (!x) return;
    b->body.s = x->s; b->body.n = (int)(x->e - x->s);
    if (xml_attr(x, "anchor", v, sizeof v)) { b->set |= B_ANCHOR; b->anchor = !strcmp(v, "ctr") ? 1 : !strcmp(v, "b") ? 2 : 0; }
    if (xml_has(x, "anchorCtr")) { b->set |= B_ACTR; b->actr = (uint8_t)is_true(x, "anchorCtr"); }
    if (xml_attr(x, "wrap", v, sizeof v)) { b->set |= B_WRAP; b->wrap = strcmp(v, "none") != 0; }
    if (xml_attr(x, "vert", v, sizeof v)) { b->set |= B_VERT; b->vert = !strcmp(v, "vert") || !strcmp(v, "eaVert") ? 1 : !strcmp(v, "vert270") ? 3 : 0; }
    if (xml_has(x, "numCol")) { b->set |= B_COLS; b->cols = (int)xml_int(x, "numCol", 1); if (b->cols < 1 || b->cols > 16) b->cols = 1; }
    for (int i = 0; i < 4; i++) if (xml_has(x, in[i])) { b->set |= (uint16_t)(B_INSL << i); b->ins[i] = (int)xml_int(x, in[i], 0); }
    const xn_t *k = xml_kid(x, "a:normAutofit");
    if (k) {
        b->set |= B_FIT; b->fit = 1;
        if (xml_attr(k, "fontScale", v, sizeof v)) b->scale = strchr(v, '%') ? atoi(v) * 1000 : atoi(v);
        if (xml_attr(k, "lnSpcReduction", v, sizeof v)) b->reduce = strchr(v, '%') ? atoi(v) * 1000 : atoi(v);
    }
    if (xml_kid(x, "a:spAutoFit")) { b->set |= B_FIT; b->fit = 2; }
    if (xml_kid(x, "a:noAutofit")) { b->set |= B_FIT; b->fit = 0; }
}
static void body_read(deck_t *d, int home, body_t *b, const xn_t *x)
{
    int n = 0;
    body_props(b, xml_kid(x, "a:bodyPr"));
    const xn_t *ls = xml_kid(x, "a:lstStyle");
    if (ls) { b->lstx.s = ls->s; b->lstx.n = (int)(ls->e - ls->s); b->lst = lst(d, home, ls); }
    for (const xn_t *k = xml_kid(x, "a:p"); k; k = xml_next(k, "a:p")) n++;
    if (!n || !(b->p = calloc((size_t)n, sizeof(para_t)))) return;
    for (const xn_t *k = xml_kid(x, "a:p"); k; k = xml_next(k, "a:p")) {
        para_t *p = &b->p[b->np++];
        int last = -1;
        p->pf = ppr(xml_kid(k, "a:pPr"));
        for (const xn_t *r = k->kid; r; r = r->next) {
            if (xml_is(r, "a:r") || xml_is(r, "a:fld") || xml_is(r, "a:br")) {
                cf_t f = rpr(d, home, xml_kid(r, "a:rPr"));
                last = dk_cf(d, &f);
                if (xml_is(r, "a:r")) add_text(p, xml_kid(r, "a:t"), last);
                else {
                    char t[32] = "";
                    ch_t c; memset(&c, 0, sizeof c);
                    c.f = (uint16_t)last; c.c = BRK;
                    if (xml_is(r, "a:fld")) { xml_attr(r, "type", t, sizeof t); c.c = !strcmp(t, "slidenum") ? FLDNUM : 0; }
                    if (c.c) para_ins(p, p->n, &c, 1); else add_text(p, xml_kid(r, "a:t"), last);
                }
            } else if (xml_is(r, "mc:AlternateContent") || xml_is(r, "a14:m")) d->lost++;
        }
        cf_t e = rpr(d, home, xml_kid(k, "a:endParaRPr"));
        p->endf = (uint16_t)(p->n ? last : dk_cf(d, &e));
    }
}

/* ── shapes ── */
static void put_raw(raw_t *r, const xn_t *x) { r->s = x->s; r->n = (int)(x->e - x->s); }
static void place(shape_t *s, const xn_t *x)               /* a:xfrm */
{
    const xn_t *o = xml_kid(x, "a:off"), *e = xml_kid(x, "a:ext"), *co = xml_kid(x, "a:chOff"), *ce = xml_kid(x, "a:chExt");
    if (!x || !o || !e) return;
    s->hasxf = 1;
    s->x = (int)xml_int(o, "x", 0); s->y = (int)xml_int(o, "y", 0); s->w = (int)xml_int(e, "cx", 0); s->h = (int)xml_int(e, "cy", 0);
    s->rot = (int)xml_int(x, "rot", 0) % 21600000; s->fliph = (uint8_t)is_true(x, "flipH"); s->flipv = (uint8_t)is_true(x, "flipV");
    if (s->rot < 0) s->rot += 21600000;
    if (s->w < 0) s->w = 0;
    if (s->h < 0) s->h = 0;
    s->cx = s->x; s->cy = s->y; s->cw = s->w; s->ch = s->h;
    if (co && ce) { s->cx = (int)xml_int(co, "x", 0); s->cy = (int)xml_int(co, "y", 0); s->cw = (int)xml_int(ce, "cx", 0); s->ch = (int)xml_int(ce, "cy", 0); }
}
static void props(deck_t *d, shape_t *s, const xn_t *x)    /* p:spPr */
{
    char v[40];
    if (!x) return;
    if (!x->kid) { put_raw(&s->rsp, x); return; }
    const xn_t *xf = xml_kid(x, "a:xfrm"), *g = xml_kid(x, "a:prstGeom"), *cg = xml_kid(x, "a:custGeom"), *ln = xml_kid(x, "a:ln"), *after = xf;
    place(s, xf);
    if (xf) put_raw(&s->rxf, xf); else { s->rxf.s = x->open_end; s->rxf.n = 0; }
    if (g) {
        after = g;
        xml_attr(g, "prst", v, sizeof v);
        s->geom = geo_find(v);
        for (const xn_t *a = xml_kid(xml_kid(g, "a:avLst"), "a:gd"); a && s->nadj < 8; a = xml_next(a, "a:gd")) { xml_attr(a, "fmla", v, sizeof v); s->adj[s->nadj++] = !strncmp(v, "val ", 4) ? atoi(v + 4) : 0; }
    }
    if (cg) { after = cg; s->geom = -1; put_raw(&s->cust, cg); }
    if (g || cg) put_raw(&s->rgeo, g ? g : cg); else s->rgeo.s = xf ? xf->e : x->open_end;
    s->rfill.s = after ? after->e : x->open_end;
    s->fill = fill_in(d, s->home, x, &s->rfill);
    if (!s->fill.kind && xml_kid(x, "a:grpFill")) { put_raw(&s->rfill, xml_kid(x, "a:grpFill")); }
    s->rln.s = s->rfill.s + s->rfill.n;
    if (ln) { put_raw(&s->rln, ln); s->pen = pen_of(d, s->home, ln); }
}
static void style(shape_t *s, const xn_t *x)               /* p:style */
{
    if (!x) return;
    const xn_t *f = xml_kid(x, "a:fillRef"), *l = xml_kid(x, "a:lnRef"), *t = xml_kid(x, "a:fontRef");
    s->hasstyle = 1;
    if (f) { s->sfill = (int)xml_int(f, "idx", 0); s->csfill = color(f); if (s->sfill > 1000) s->sfill = 0; }
    if (l) { s->sline = (int)xml_int(l, "idx", 0); s->csline = color(l); }
    if (t) s->csfont = color(t);
}
static void nv(shape_t *s, const xn_t *x)                  /* p:nvSpPr and its like: the name, the place it takes */
{
    static const struct { const char *n; int k; } ph[] = { { "title", PH_TITLE }, { "ctrTitle", PH_TITLE }, { "subTitle", PH_SUB }, { "body", PH_BODY }, { "obj", PH_OBJ }, { "pic", PH_PIC }, { "dt", PH_DATE }, { "ftr", PH_FOOT }, { "sldNum", PH_NUM }, { "chart", PH_CHART }, { "tbl", PH_CHART }, { "dgm", PH_CHART }, { "media", PH_CHART }, { "clipArt", PH_CHART } };
    char v[40];
    s->idx = -1;
    if (!x) return;
    const xn_t *c = xml_kid(x, "p:cNvPr"), *p = xml_kid(xml_kid(x, "p:nvPr"), "p:ph");
    if (c) {
        s->id = (int)xml_int(c, "id", 0); xml_attr(c, "name", s->name, sizeof s->name); s->hidden = (uint8_t)is_true(c, "hidden");
        const char *q = strstr(c->s, " id=\"");
        if (q && q < c->open_end) { s->rid.s = q + 5; s->rid.n = (int)strcspn(q + 5, "\""); }
    }
    if (!p) return;
    put_raw(&s->rph, p);
    s->ph = PH_OBJ; s->idx = (int)xml_int(p, "idx", 0);
    if (xml_attr(p, "type", v, sizeof v)) for (int i = 0; i < 14; i++) if (!strcmp(v, ph[i].n)) { s->ph = (uint8_t)ph[i].k; s->ctr = i == 1; }
}
static void table_read(deck_t *d, shape_t *s, const xn_t *x)
{
    static const struct { const char *id; int c; } st[] = { { "{5C22544A", C_AC1 }, { "{21E4AEA4", C_AC2 }, { "{F5AB1C69", C_AC3 }, { "{00A15C55", C_AC4 }, { "{7DF18680", C_AC5 }, { "{93296810", C_AC6 } };
    static const char *const side[] = { "a:lnL", "a:lnR", "a:lnT", "a:lnB" }, *const mar[] = { "marL", "marT", "marR", "marB" };
    const xn_t *pr = xml_kid(x, "a:tblPr"), *g = xml_kid(x, "a:tblGrid");
    int nc = 0, nr = 0;
    char v[16];
    for (const xn_t *k = xml_kid(g, "a:gridCol"); k; k = xml_next(k, "a:gridCol")) nc++;
    for (const xn_t *k = xml_kid(x, "a:tr"); k; k = xml_next(k, "a:tr")) nr++;
    if (!nc || !nr || nc > 100 || nr > 1000) return;
    table_t *t = calloc(1, sizeof *t);
    if (!t) return;
    t->cw = calloc((size_t)nc, sizeof(int)); t->rh = calloc((size_t)nr, sizeof(int)); t->c = calloc((size_t)(nc * nr), sizeof(tcell_t));
    if (!t->cw || !t->rh || !t->c) { free(t->cw); free(t->rh); free(t->c); free(t); return; }
    t->nc = nc; t->nr = nr; t->first = pr && is_true(pr, "firstRow"); t->band = pr && is_true(pr, "bandRow");
    t->style = c_theme(C_AC1);
    sb_t id = { 0 };
    xml_text(xml_kid(pr, "a:tableStyleId"), &id);
    if (id.p) strlcpy(t->id, id.p, sizeof t->id);
    sb_free(&id);
    for (int i = 0; i < 6; i++) if (!strncmp(t->id, st[i].id, 9)) t->style = c_theme(st[i].c);
    if (!t->id[0] || !strncmp(t->id, "{2D5ABB26", 9)) t->plain = 1;                          /* no style: no lines, no colours */
    if (!strncmp(t->id, "{5940675A", 9)) t->plain = 2;                                       /* only the lines */
    nc = 0;
    for (const xn_t *k = xml_kid(g, "a:gridCol"); k; k = xml_next(k, "a:gridCol")) t->cw[nc++] = (int)xml_int(k, "w", 0);
    nr = 0;
    for (const xn_t *r = xml_kid(x, "a:tr"); r; r = xml_next(r, "a:tr"), nr++) {
        int c = 0;
        t->rh[nr] = (int)xml_int(r, "h", 0);
        for (const xn_t *k = xml_kid(r, "a:tc"); k && c < t->nc; k = xml_next(k, "a:tc"), c++) {
            tcell_t *q = &t->c[nr * t->nc + c];
            const xn_t *cp = xml_kid(k, "a:tcPr"), *tx = xml_kid(k, "a:txBody");
            q->span = (int)xml_int(k, "gridSpan", 1); q->rows = (int)xml_int(k, "rowSpan", 1);
            if (q->span < 1 || c + q->span > t->nc) q->span = 1;
            if (q->rows < 1 || nr + q->rows > t->nr) q->rows = 1;
            q->skip = is_true(k, "hMerge") || is_true(k, "vMerge");
            if (tx) { body_read(d, s->home, &q->tx, tx); put_raw(&q->rtx, tx); }
            q->fill = fill_in(d, s->home, cp, 0);
            for (int i = 0; i < 4 && cp; i++) {
                q->b[i] = pen_of(d, s->home, xml_kid(cp, side[i]));
                if (xml_has(cp, mar[i])) { q->tx.set |= (uint16_t)(B_INSL << i); q->tx.ins[i] = (int)xml_int(cp, mar[i], 0); }
            }
            if (cp && xml_attr(cp, "anchor", v, sizeof v)) { q->tx.set |= B_ANCHOR; q->tx.anchor = !strcmp(v, "ctr") ? 1 : !strcmp(v, "b") ? 2 : 0; }
        }
    }
    s->tb = t; s->kind = S_TABLE;
}
static void shapes(deck_t *d, int home, const xn_t *tree, shape_t **out, int *n);
static int shape_read(deck_t *d, int home, const xn_t *x, shape_t *s)
{
    char v[24];
    memset(s, 0, sizeof *s);
    s->img = -1; s->home = home; s->alpha = 100000; s->idx = -1;
    put_raw(&s->raw, x);
    if (xml_is(x, "p:sp")) {
        const xn_t *t = xml_kid(x, "p:txBody"), *st = xml_kid(x, "p:style"), *sp = xml_kid(x, "p:spPr");
        nv(s, xml_kid(x, "p:nvSpPr"));
        props(d, s, sp);
        style(s, st);
        s->rtx.s = st ? st->e : sp ? sp->e : x->open_end;
        if (t) { put_raw(&s->rtx, t); s->hastx = 1; body_read(d, home, &s->tx, t); }
        if (geo_find("line") == s->geom && s->geom > 0) s->kind = S_LINE;
    } else if (xml_is(x, "p:cxnSp")) {
        nv(s, xml_kid(x, "p:nvCxnSpPr")); props(d, s, xml_kid(x, "p:spPr")); style(s, xml_kid(x, "p:style"));
        s->kind = S_LINE;
    } else if (xml_is(x, "p:pic")) {
        const xn_t *b = xml_kid(x, "p:blipFill"), *c = xml_kid(b, "a:srcRect"), *a = xml_kid(xml_kid(b, "a:blip"), "a:alphaModFix");
        nv(s, xml_kid(x, "p:nvPicPr")); props(d, s, xml_kid(x, "p:spPr")); style(s, xml_kid(x, "p:style"));
        s->kind = S_PIC; s->img = blip(d, home, b);
        if (b) put_raw(&s->rpic, b);
        if (c) { s->crop[0] = (int)xml_int(c, "l", 0); s->crop[1] = (int)xml_int(c, "t", 0); s->crop[2] = (int)xml_int(c, "r", 0); s->crop[3] = (int)xml_int(c, "b", 0); }
        if (s->crop[0] + s->crop[2] >= 99000 || s->crop[1] + s->crop[3] >= 99000) memset(s->crop, 0, sizeof s->crop);
        if (a) s->alpha = (int)xml_int(a, "amt", 100000);
    } else if (xml_is(x, "p:grpSp")) {
        const xn_t *g = xml_kid(x, "p:grpSpPr"), *f = xml_kid(g, "a:xfrm");
        nv(s, xml_kid(x, "p:nvGrpSpPr"));
        place(s, f);
        if (f) put_raw(&s->rxf, f);
        s->kind = S_GROUP;
        shapes(d, home, x, &s->kid, &s->nkid);
    } else if (xml_is(x, "p:graphicFrame")) {
        const xn_t *f = xml_kid(x, "p:xfrm"), *g = xml_kid(xml_kid(x, "a:graphic"), "a:graphicData");
        nv(s, xml_kid(x, "p:nvGraphicFramePr"));
        place(s, f);
        if (f) put_raw(&s->rxf, f);
        s->kind = S_OTHER;
        if (xml_kid(g, "a:tbl")) table_read(d, s, xml_kid(g, "a:tbl"));
        if (s->kind == S_OTHER) { xml_attr(g, "uri", v, sizeof v); d->lost++; const xn_t *o = g ? g->kid : 0; while (o && !o->nname) o = o->next; strlcpy(s->name, o && !strncmp(o->name, "c:", 2) ? "Chart" : o && !strncmp(o->name, "dgm", 3) ? "Diagram" : "Object", sizeof s->name); }
    } else if (xml_is(x, "mc:AlternateContent")) {          /* two versions: the simple one is shown, both are kept */
        shapes(d, home, xml_kid(x, "mc:Fallback"), &s->kid, &s->nkid);
        s->kind = S_OTHER; s->name[0] = 0;
        if (s->nkid) { s->x = s->cx = s->kid[0].x; s->y = s->cy = s->kid[0].y; s->w = s->cw = s->kid[0].w; s->h = s->ch = s->kid[0].h; s->hasxf = 1; }
        else { s->hidden = 1; d->lost++; }
    } else if (xml_is(x, "p:contentPart")) { s->kind = S_OTHER; s->hidden = 1; d->lost++; }
    else return 0;
    return 1;
}
static void shapes(deck_t *d, int home, const xn_t *tree, shape_t **out, int *n)
{
    int c = 0;
    for (const xn_t *k = tree ? tree->kid : 0; k; k = k->next) c += k->nname > 0;
    *n = 0;
    *out = c ? calloc((size_t)c, sizeof(shape_t)) : 0;
    for (const xn_t *k = tree ? tree->kid : 0; k && *out; k = k->next) if (k->nname && shape_read(d, home, k, &(*out)[*n])) ++*n;
}

/* ── the parts ── */
static char *part_text(deck_t *d, const char *part, xdoc_t *x)   /* lives as long as the deck; 0: missing or no XML */
{
    size_t n;
    char *t = zip_get(&d->z, part, &n), *k = t ? dk_str(d, t, n) : 0;
    free(t);
    return k && xml_parse(x, k, n) ? k : 0;
}
static fill_t bg_of(deck_t *d, int home, int theme, const xn_t *csld)
{
    fill_t f;
    const xn_t *b = xml_kid(csld, "p:bg"), *p = xml_kid(b, "p:bgPr"), *r = xml_kid(b, "p:bgRef");
    memset(&f, 0, sizeof f);
    f.img = -1;
    if (p) return fill_in(d, home, p, 0);
    if (r) {
        int i = (int)xml_int(r, "idx", 1001) - 1001;
        col_t c = color(r);
        if (i < 0 || i > 2) return f;
        f = d->t[theme].bgs[i];
        if (!f.kind) { f.kind = 2; f.c[0] = c_theme(C_PH); }
        for (int k = 0; k < 6; k++) if (f.c[k].kind == 2 && f.c[k].idx == C_PH) { col_t q = c; for (int m = 0; m < f.c[k].nmod && q.nmod < 5; m++) { q.op[q.nmod] = f.c[k].op[m]; q.v[q.nmod++] = f.c[k].v[m]; } f.c[k] = q; }
    }
    return f;
}
static int theme_load(deck_t *d, const char *part)
{
    xdoc_t x;
    for (int i = 0; i < d->nt; i++) if (!strcmp(d->t[i].part, part)) return i;
    theme_t *q = realloc(d->t, sizeof *q * (size_t)(d->nt + 1));
    if (!q) return 0;
    d->t = q;
    theme_t *t = &q[d->nt];
    memset(t, 0, sizeof *t);
    strlcpy(t->part, part, sizeof t->part);
    static const uint32_t def[12] = { 0, 0xFFFFFF, 0x44546A, 0xE7E6E6, 0x4472C4, 0xED7D31, 0xA5A5A5, 0xFFC000, 0x5B9BD5, 0x70AD47, 0x0563C1, 0x954F72 };
    for (int i = 0; i < 12; i++) t->c[i] = c_rgb(def[i]);
    strcpy(t->major, "Calibri Light"); strcpy(t->minor, "Calibri");
    for (int i = 0; i < 3; i++) { t->fs[i].kind = 2; t->fs[i].c[0] = c_theme(C_PH); t->ln[i].f = t->fs[i]; t->ln[i].w = 6350 * (i + 1); t->ln[i].set = 1; }
    int home = home_read(d, part);
    if (part_text(d, part, &x)) {
        char n[24];
        xml_attr(x.root, "name", t->name, sizeof t->name);
        const xn_t *e = xml_kid(x.root, "a:themeElements"), *c = xml_kid(e, "a:clrScheme"), *f = xml_kid(e, "a:fontScheme"), *s = xml_kid(e, "a:fmtScheme"), *k;
        for (int i = 0; i < 12; i++) { snprintf(n, sizeof n, "a:%s", SCHEME[i]); if ((k = xml_kid(c, n))) { col_t v = color(k); if (v.kind == 1) t->c[i] = v; } }
        xml_attr(xml_kid(xml_kid(f, "a:majorFont"), "a:latin"), "typeface", t->major, sizeof t->major);
        xml_attr(xml_kid(xml_kid(f, "a:minorFont"), "a:latin"), "typeface", t->minor, sizeof t->minor);
        const xn_t *l[3] = { xml_kid(s, "a:fillStyleLst"), xml_kid(s, "a:bgFillStyleLst"), xml_kid(s, "a:lnStyleLst") };
        for (int j = 0; j < 3; j++) {
            int i = 0;
            for (k = l[j] ? l[j]->kid : 0; k && i < 3; k = k->next) {
                if (!k->nname) continue;
                if (j == 2) t->ln[i] = pen_of(d, home, k); else { fill_t v = one_fill(d, home, k); if (v.kind) { if (j) t->bgs[i] = v; else t->fs[i] = v; } }
                i++;
            }
        }
        xml_free(&x);
    }
    return d->nt++;
}
static int master_load(deck_t *d, const char *part)
{
    xdoc_t x;
    char v[24];
    for (int i = 0; i < d->nm; i++) if (!strcmp(d->m[i].part, part)) return i;
    int home = home_read(d, part);
    const rel_t *r = rel_type(d, home, "theme");
    int th = theme_load(d, r ? r->target : "ppt/theme/theme1.xml");
    master_t *q = realloc(d->m, sizeof *q * (size_t)(d->nm + 1));
    if (!q) return 0;
    d->m = q;
    master_t *m = &q[d->nm++];
    memset(m, 0, sizeof *m);
    strlcpy(m->part, part, sizeof m->part);
    m->theme = th; m->map[0] = C_LT1; m->map[1] = C_DK1; m->map[2] = C_LT2; m->map[3] = C_DK2; m->bg.img = -1;
    if (!part_text(d, part, &x)) return d->nm - 1;
    const xn_t *c = xml_kid(x.root, "p:cSld"), *k = xml_kid(x.root, "p:clrMap"), *ts = xml_kid(x.root, "p:txStyles");
    static const char *const mp[] = { "bg1", "tx1", "bg2", "tx2" };
    for (int i = 0; i < 4 && k; i++) if (xml_attr(k, mp[i], v, sizeof v)) { int s = scheme(v); if (s < 12) m->map[i] = (uint8_t)s; }
    m->bg = bg_of(d, home, th, c);
    lvl_t *l;
    if ((l = lst(d, home, xml_kid(ts, "p:titleStyle")))) memcpy(m->title, l, sizeof m->title);
    if ((l = lst(d, home, xml_kid(ts, "p:bodyStyle")))) memcpy(m->body, l, sizeof m->body);
    if ((l = lst(d, home, xml_kid(ts, "p:otherStyle")))) memcpy(m->other, l, sizeof m->other);
    int n; shape_t *s;
    shapes(d, home, xml_kid(c, "p:spTree"), &s, &n);
    m->s = s; m->n = n;
    xml_free(&x);
    return d->nm - 1;
}
static int layout_load(deck_t *d, const char *part, int master)
{
    xdoc_t x;
    for (int i = 0; i < d->nl; i++) if (!strcmp(d->l[i].part, part)) return i;
    if (master < 0) { const rel_t *r = rel_type(d, home_read(d, part), "slideMaster"); master = master_load(d, r ? r->target : "ppt/slideMasters/slideMaster1.xml"); }
    int home = home_read(d, part);
    layout_t *q = realloc(d->l, sizeof *q * (size_t)(d->nl + 1));
    if (!q) return 0;
    d->l = q;
    layout_t *l = &q[d->nl++];
    memset(l, 0, sizeof *l);
    strlcpy(l->part, part, sizeof l->part);
    l->master = master; l->bg.img = -1;
    if (!part_text(d, part, &x)) return d->nl - 1;
    const xn_t *c = xml_kid(x.root, "p:cSld");
    char v[8];
    xml_attr(c, "name", l->name, sizeof l->name); xml_attr(x.root, "type", l->type, sizeof l->type);
    l->hidemaster = xml_attr(x.root, "showMasterSp", v, sizeof v) && (v[0] == '0' || v[0] == 'f');
    l->bg = bg_of(d, home, d->m[master].theme, c);
    int n; shape_t *s;
    shapes(d, home, xml_kid(c, "p:spTree"), &s, &n);
    d->l[d->nl - 1].s = s; d->l[d->nl - 1].n = n;
    xml_free(&x);
    return d->nl - 1;
}
int masters_load(deck_t *d)
{
    int home = home_read(d, "ppt/presentation.xml");
    char id[24];
    xdoc_t x;
    const xn_t *l;
    for (int i = 0; i < d->nm; i++) { for (int k = 0; k < d->m[i].n; k++) shape_clear(&d->m[i].s[k]); free(d->m[i].s); }
    for (int i = 0; i < d->nl; i++) { for (int k = 0; k < d->l[i].n; k++) shape_clear(&d->l[i].s[k]); free(d->l[i].s); }
    d->nm = d->nl = d->nt = 0;
    if (!part_text(d, "ppt/presentation.xml", &x)) return 0;
    l = xml_kid(x.root, "p:sldMasterIdLst");
    for (const xn_t *k = xml_kid(l, "p:sldMasterId"); k; k = xml_next(k, "p:sldMasterId")) {
        if (!xml_attr(k, "r:id", id, sizeof id)) continue;
        const rel_t *r = rel_get(d, home, id);
        if (!r) continue;
        char part[120];
        strlcpy(part, r->target, sizeof part);
        int m = master_load(d, part), mh = home_read(d, part);
        xdoc_t y;
        if (!part_text(d, part, &y)) continue;             /* the layouts in the master's own order */
        for (const xn_t *q = xml_kid(xml_kid(y.root, "p:sldLayoutIdLst"), "p:sldLayoutId"); q; q = xml_next(q, "p:sldLayoutId"))
            if (xml_attr(q, "r:id", id, sizeof id) && (r = rel_get(d, mh, id))) { char lp[120]; strlcpy(lp, r->target, sizeof lp); layout_load(d, lp, m); }
        xml_free(&y);
    }
    xml_free(&x);
    d->looks++;
    return d->nm > 0 && d->nl > 0;
}
static slide_t *slide_load(deck_t *d, const char *part)
{
    xdoc_t x;
    char v[8];
    slide_t *s = calloc(1, sizeof *s);
    if (!s) return 0;
    s->ref = 1; s->rev = next_rev(); s->home = home_read(d, part); s->bg.img = -1;
    strlcpy(s->part, part, sizeof s->part);
    const char *t = part_text(d, part, &x);
    const rel_t *r = rel_type(d, s->home, "slideLayout");
    if (r) { char lp[120]; strlcpy(lp, r->target, sizeof lp); s->layout = layout_load(d, lp, -1); }
    if (!t || !xml_is(x.root, "p:sld")) { if (t) xml_free(&x); free(s); return 0; }
    const xn_t *c = xml_kid(x.root, "p:cSld"), *tree = xml_kid(c, "p:spTree"), *bg = xml_kid(c, "p:bg"), *first = 0, *last = 0, *tr, *tm = xml_kid(x.root, "p:timing");
    if (!tree) { xml_free(&x); free(s); return 0; }
    s->hidden = xml_attr(x.root, "show", v, sizeof v) && (v[0] == '0' || v[0] == 'f');
    s->hidemaster = xml_attr(x.root, "showMasterSp", v, sizeof v) && (v[0] == '0' || v[0] == 'f');
    s->bg = bg_of(d, s->home, d->m[d->l[s->layout].master].theme, c);
    shapes(d, s->home, tree, &s->s, &s->n);
    const xn_t *gp = xml_kid(tree, "p:grpSpPr"), *ex = xml_kid(tree, "p:extLst");
    first = gp; last = ex;
    const char *end = t + strlen(t), *a = first ? first->e : tree->open_end, *z = last ? last->s : tree->e - strlen("</p:spTree>");
    s->whole.s = t; s->whole.n = (int)(end - t);
    s->head.s = t; s->head.n = (int)((bg ? bg->s : c->open_end) - t);
    s->rbg.s = bg ? bg->s : c->open_end; s->rbg.n = bg ? (int)(bg->e - bg->s) : 0;
    s->mid.s = s->rbg.s + s->rbg.n; s->mid.n = (int)(a - s->mid.s);
    s->tail.s = z; s->tail.n = (int)(c->e - z);
    /* what stands behind </p:cSld>, in this order: clrMapOvr, transition, timing, extLst */
    const xn_t *mp = xml_kid(x.root, "p:clrMapOvr");
    if (mp) put_raw(&s->map, mp);
    tr = xml_kid(x.root, "p:transition");
    for (const xn_t *k = c->next; k && !tr; k = k->next) if (xml_is(k, "mc:AlternateContent") && (strstr(k->s, "p:transition") && strstr(k->s, "p:transition") < k->e)) tr = k;
    if (tr) {
        put_raw(&s->rtrans, tr);
        const xn_t *q = tr;
        if (!xml_is(tr, "p:transition")) q = xml_kid(xml_kid(tr, "mc:Fallback"), "p:transition");
        s->trans = TR_OTHER;
        for (const xn_t *k = q ? q->kid : 0; k; k = k->next) {
            if (xml_is(k, "p:fade")) s->trans = TR_FADE; else if (xml_is(k, "p:push")) s->trans = TR_PUSH; else if (xml_is(k, "p:wipe")) s->trans = TR_WIPE; else if (xml_is(k, "p:cover")) s->trans = TR_COVER;
        }
    }
    if (tm) put_raw(&s->rtiming, tm);
    const xn_t *el = xml_kid(x.root, "p:extLst");
    s->end.s = el ? el->s : end; s->end.n = el ? (int)(x.root->e - el->s) : 0;
    xml_free(&x);
    /* the notes */
    if ((r = rel_type(d, s->home, "notesSlide"))) {
        size_t n;
        strlcpy(s->npart, r->target, sizeof s->npart);
        char *nt = zip_get(&d->z, s->npart, &n);
        if (nt && xml_parse(&x, nt, n)) {
            for (const xn_t *k = xml_kid(xml_kid(xml_kid(x.root, "p:cSld"), "p:spTree"), "p:sp"); k; k = xml_next(k, "p:sp")) {
                const xn_t *p = xml_kid(xml_kid(xml_kid(k, "p:nvSpPr"), "p:nvPr"), "p:ph"), *b = xml_kid(k, "p:txBody");
                char ty[16];
                if (!p || !b || !xml_attr(p, "type", ty, sizeof ty) || strcmp(ty, "body")) continue;
                sb_t o = { 0 };
                int first_p = 1;
                for (const xn_t *q = xml_kid(b, "a:p"); q; q = xml_next(q, "a:p"), first_p = 0) {
                    if (!first_p) sb_putc(&o, '\n');
                    for (const xn_t *u = q->kid; u; u = u->next) if (xml_is(u, "a:br")) sb_putc(&o, '\n'); else if (xml_is(u, "a:r") || xml_is(u, "a:fld")) xml_text(xml_kid(u, "a:t"), &o);
                }
                free(s->notes);
                s->notes = o.p;
                break;
            }
            xml_free(&x);
        }
        free(nt);
    }
    return s;
}
int pptx_load(deck_t *d, char *why, int cap)
{
    xdoc_t x;
    char id[24];
    size_t n;
    char *app = zip_get(&d->z, "docProps/app.xml", &n);
    int ours = app && strstr(app, "<Application>HavenDOS Slides</Application>");
    free(app);
    strlcpy(why, "This is not a PowerPoint presentation, or it is damaged.", (size_t)cap);
    if (!part_text(d, "ppt/presentation.xml", &x)) return 0;
    const xn_t *sz = xml_kid(x.root, "p:sldSz");
    d->w = (int)xml_int(sz, "cx", 9144000); d->h = (int)xml_int(sz, "cy", 6858000);
    if (d->w < 100000 || d->h < 100000) { d->w = 12192000; d->h = 6858000; }
    lvl_t *l = lst(d, -1, xml_kid(x.root, "p:defaultTextStyle"));
    if (l) memcpy(d->deflt, l, sizeof d->deflt);
    if (!masters_load(d)) { xml_free(&x); return 0; }
    d->design = -1;
    if (ours) for (int i = 0; i < NDESIGN; i++) if (!strncmp(d->t[0].name, "Haven ", 6) && !strcmp(d->t[0].name + 6, DESIGN[i].name)) d->design = i;
    int home = home_read(d, "ppt/presentation.xml");
    for (const xn_t *k = xml_kid(xml_kid(x.root, "p:sldIdLst"), "p:sldId"); k; k = xml_next(k, "p:sldId")) {
        const rel_t *r = xml_attr(k, "r:id", id, sizeof id) ? rel_get(d, home, id) : 0;
        char part[120];
        if (!r) continue;
        strlcpy(part, r->target, sizeof part);
        slide_t *s = slide_load(d, part);
        if (!s) { d->lost++; continue; }
        s->sid = (int)xml_int(k, "id", 0);
        slide_put(d, d->n, s);
    }
    xml_free(&x);
    return 1;
}
deck_t *pptx_read(uint8_t *file, size_t n, char *why, int cap)
{
    deck_t *d = calloc(1, sizeof *d);
    strlcpy(why, "There is not enough memory. Close other apps and try again.", (size_t)cap);
    if (!d) { free(file); return 0; }
    if (!zip_open(&d->z, file, n)) { strlcpy(why, "This is not a PowerPoint presentation, or it has a password.", (size_t)cap); deck_free(d); return 0; }
    if (!pptx_load(d, why, cap)) { deck_free(d); return 0; }
    if (!d->n) { slide_t *s = slide_new(d, 0); if (s) slide_put(d, 0, s); }
    return d;
}

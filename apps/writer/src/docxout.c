/* docxout.c -- writing the document. The .docx it came from is the start:
   only the text's part is made again, and what the text needs is added to
   the others. */
#include "doc.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

static const char *const NS = "xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\"";
static const char *const UNDER[] = { "none", "single", "double", "thick", "dotted", "dash", "wave", "words", "dotDash" };
static const struct { const char *n; uint32_t c; } MARK[] = { { "yellow", 0xFFFF00 }, { "green", 0x00FF00 }, { "cyan", 0x00FFFF }, { "magenta", 0xFF00FF }, { "blue", 0x0000FF },
    { "red", 0xFF0000 }, { "darkBlue", 0x000080 }, { "darkCyan", 0x008080 }, { "darkGreen", 0x008000 }, { "darkMagenta", 0x800080 }, { "darkRed", 0x800000 },
    { "darkYellow", 0x808000 }, { "darkGray", 0x808080 }, { "lightGray", 0xC0C0C0 }, { "black", 0 }, { "white", 0xFFFFFF } };

/* Word wants the properties in one fixed order, so ours and the kept ones
   are put in a list first */
static const char *const PORD[] = { "pStyle", "keepNext", "keepLines", "pageBreakBefore", "framePr", "widowControl", "numPr", "suppressLineNumbers", "pBdr", "shd", "tabs",
    "suppressAutoHyphens", "kinsoku", "wordWrap", "overflowPunct", "topLinePunct", "autoSpaceDE", "autoSpaceDN", "bidi", "adjustRightInd", "snapToGrid", "spacing", "ind",
    "contextualSpacing", "mirrorIndents", "suppressOverlap", "jc", "textDirection", "textAlignment", "textboxTightWrap", "outlineLvl", "divId", "cnfStyle", "rPr", "sectPr", "pPrChange", 0 };
static const char *const RORD[] = { "rStyle", "rFonts", "b", "bCs", "i", "iCs", "caps", "smallCaps", "strike", "dstrike", "outline", "shadow", "emboss", "imprint", "noProof",
    "snapToGrid", "vanish", "webHidden", "color", "spacing", "w", "kern", "position", "sz", "szCs", "highlight", "u", "effect", "bdr", "shd", "fitText", "vertAlign", "rtl", "cs",
    "em", "lang", "eastAsianLayout", "specVanish", "oMath", 0 };
typedef struct { int ord; size_t at, n; } item_t;
typedef struct { const char *const *ord; sb_t t; item_t it[60]; int n; } props_t;
static int order(const char *const *o, const char *name, size_t n) { int i = 0; for (; o[i]; i++) if (strlen(o[i]) == n && !strncmp(o[i], name, n)) return i; return 58; }
static void prop(props_t *p, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void prop(props_t *p, const char *fmt, ...)                   /* one whole element, "<w:name ..." */
{
    char b[400];
    va_list ap;
    va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    if (p->n == 60) return;
    p->it[p->n].ord = order(p->ord, b + 3, strcspn(b + 3, " />"));
    p->it[p->n].at = p->t.n; p->it[p->n].n = strlen(b); p->n++;
    sb_puts(&p->t, b);
}
static void kept(props_t *p, const char *raw)
{
    if (!raw[0]) return;
    sb_t w = { 0 };
    xdoc_t x;
    sb_puts(&w, "<k>"); sb_puts(&w, raw); sb_puts(&w, "</k>");
    if (!w.bad && xml_parse(&x, w.p, w.n)) {
        for (xn_t *k = x.root->kid; k && p->n < 60; k = k->next) {
            if (!k->nname) continue;
            p->it[p->n].ord = k->nname > 2 ? order(p->ord, k->name + 2, (size_t)k->nname - 2) : 58;
            p->it[p->n].at = p->t.n; p->it[p->n].n = (size_t)(k->e - k->s); p->n++;
            xml_raw(k, &p->t);
        }
        xml_free(&x);
    }
    sb_free(&w);
}
static void props_out(props_t *p, const char *tag, sb_t *o)
{
    if (p->n) {
        sb_printf(o, "<w:%s>", tag);
        for (int k = 0; k < 60; k++) for (int i = 0; i < p->n; i++) if (p->it[i].ord == k) sb_add(o, p->t.p + p->it[i].at, p->it[i].n);
        sb_printf(o, "</w:%s>", tag);
    }
    sb_free(&p->t);
    p->n = 0;
}
static void onoff(props_t *p, const char *tag, int now, int was) { if (now != was) { if (now) prop(p, "<w:%s/>", tag); else prop(p, "<w:%s w:val=\"0\"/>", tag); } }

/* what f says beyond the style s */
static void rprops(doc_t *d, props_t *p, const cf_t *f, const cf_t *s)
{
    if (f->rstyle) prop(p, "<w:rStyle w:val=\"%s\"/>", d->s[f->rstyle]);
    if (f->font != s->font) {
        sb_t n = { 0 };
        sb_xmls(&n, d->s[f->font]);
        if (n.p) prop(p, "<w:rFonts w:ascii=\"%s\" w:hAnsi=\"%s\" w:cs=\"%s\"/>", n.p, n.p, n.p);
        sb_free(&n);
    }
    onoff(p, "b", f->bold, s->bold); onoff(p, "i", f->italic, s->italic); onoff(p, "strike", f->strike, s->strike); onoff(p, "vanish", f->hidden, s->hidden);
    if (f->caps != s->caps) { onoff(p, "caps", f->caps == 1, s->caps == 1); onoff(p, "smallCaps", f->caps == 2, s->caps == 2); }
    if (f->under != s->under) prop(p, "<w:u w:val=\"%s\"/>", UNDER[f->under < 9 ? f->under : 1]);
    if (f->color != s->color) { if (f->color == AUTO) prop(p, "<w:color w:val=\"auto\"/>"); else prop(p, "<w:color w:val=\"%06X\"/>", (unsigned)f->color); }
    if (f->size != s->size) { prop(p, "<w:sz w:val=\"%d\"/>", f->size); prop(p, "<w:szCs w:val=\"%d\"/>", f->size); }
    if (f->vert != s->vert) prop(p, "<w:vertAlign w:val=\"%s\"/>", f->vert == 1 ? "superscript" : f->vert == 2 ? "subscript" : "baseline");
    if (f->mark != s->mark) {
        const char *n = "none";
        int best = 1 << 30;
        if (f->mark) for (int i = 0; i < 16; i++) {       /* Word has sixteen of these: the nearest */
            int r = (int)(f->mark >> 16 & 255) - (int)(MARK[i].c >> 16 & 255), g = (int)(f->mark >> 8 & 255) - (int)(MARK[i].c >> 8 & 255), b = (int)(f->mark & 255) - (int)(MARK[i].c & 255);
            if (r * r + g * g + b * b < best) { best = r * r + g * g + b * b; n = MARK[i].n; }
        }
        prop(p, "<w:highlight w:val=\"%s\"/>", n);
    }
    kept(p, d->s[f->extra]);
}
static void close_wrap(doc_t *d, int w, sb_t *o)          /* the end tags of "<a ..><b ..>", inside out */
{
    const char *s = d->s[w], *names[12]; int len[12], n = 0;
    for (; *s && n < 12; s++) if (*s == '<') { names[n] = s + 1; len[n++] = (int)strcspn(s + 1, " />"); }
    while (n--) { sb_puts(o, "</"); sb_add(o, names[n], (size_t)len[n]); sb_putc(o, '>'); }
}
static int g_pic;
static void picture(doc_t *d, const obj_t *b, sb_t *o)
{
    int id = ++g_pic;
    long cx = (long)b->w * 635, cy = (long)b->h * 635;
    sb_printf(o, "<w:drawing><wp:inline xmlns:wp=\"http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing\" distT=\"0\" distB=\"0\" distL=\"0\" distR=\"0\">"
        "<wp:extent cx=\"%ld\" cy=\"%ld\"/><wp:docPr id=\"%d\" name=\"Picture %d\"/>", cx, cy, 9000 + id, id);
    sb_printf(o, "<a:graphic xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\"><a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/picture\">"
        "<pic:pic xmlns:pic=\"http://schemas.openxmlformats.org/drawingml/2006/picture\"><pic:nvPicPr><pic:cNvPr id=\"%d\" name=\"Picture %d\"/><pic:cNvPicPr/></pic:nvPicPr>", 9000 + id, id);
    sb_printf(o, "<pic:blipFill><a:blip xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" r:embed=\"%s\"/><a:stretch><a:fillRect/></a:stretch></pic:blipFill>", d->im[b->img].rid);
    sb_printf(o, "<pic:spPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"%ld\" cy=\"%ld\"/></a:xfrm><a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></pic:spPr></pic:pic></a:graphicData></a:graphic></wp:inline></w:drawing>", cx, cy);
}
static void field(sb_t *o, const char *rp, const char *what)
{
    sb_printf(o, "<w:r>%s<w:fldChar w:fldCharType=\"begin\"/></w:r><w:r>%s<w:instrText xml:space=\"preserve\"> %s </w:instrText></w:r>"
                 "<w:r>%s<w:fldChar w:fldCharType=\"separate\"/></w:r><w:r>%s<w:t>1</w:t></w:r><w:r>%s<w:fldChar w:fldCharType=\"end\"/></w:r>", rp, rp, what, rp, rp, rp);
}
static void para_out(doc_t *d, para_t *p, sb_t *o)
{
    if (p->raw) { sb_puts(o, d->s[p->raw]); return; }
    props_t q; memset(&q, 0, sizeof q); q.ord = PORD;
    const style_t *st = &d->st[p->pf.style];
    pf_t s = st->pf; const pf_t *f = &p->pf;
    sb_puts(o, "<w:p>");
    if (p->pf.style) prop(&q, "<w:pStyle w:val=\"%s\"/>", st->id);
    if (f->num != s.num || f->lvl != s.lvl) prop(&q, "<w:numPr><w:ilvl w:val=\"%d\"/><w:numId w:val=\"%d\"/></w:numPr>", f->lvl, f->num);
    if (f->num) for (int i = 0; i < d->nnu; i++) if (d->nu[i].id == f->num) { lvl_t *l = &d->ab[d->nu[i].abs].l[f->lvl]; if (f->num != s.num || !s.left) { s.left = l->left; s.first = l->first; } }
    onoff(&q, "keepNext", f->keepnext, s.keepnext); onoff(&q, "pageBreakBefore", f->pagebefore, s.pagebefore); onoff(&q, "contextualSpacing", f->tight, s.tight);
    if (f->before != s.before || f->after != s.after || f->line != s.line || f->lrule != s.lrule)
        prop(&q, "<w:spacing w:before=\"%d\" w:beforeAutospacing=\"0\" w:after=\"%d\" w:afterAutospacing=\"0\" w:line=\"%d\" w:lineRule=\"%s\"/>", f->before, f->after, f->line, f->lrule == 1 ? "exact" : f->lrule == 2 ? "atLeast" : "auto");
    if (f->left != s.left || f->right != s.right || f->first != s.first)
        prop(&q, "<w:ind w:left=\"%d\" w:right=\"%d\" w:%s=\"%d\"/>", f->left, f->right, f->first < 0 ? "hanging" : "firstLine", abs(f->first));
    if (f->align != s.align) prop(&q, "<w:jc w:val=\"%s\"/>", f->align == 1 ? "center" : f->align == 2 ? "right" : f->align == 3 ? "both" : "left");
    kept(&q, d->s[f->extra]);
    props_t r; memset(&r, 0, sizeof r); r.ord = RORD;
    cf_t e = d->cf[p->endf];
    e.extra = e.rstyle = 0;
    rprops(d, &r, &e, &st->cf);
    if (r.n && q.n < 60) {
        sb_t t = { 0 };
        props_out(&r, "rPr", &t);
        q.it[q.n].ord = order(PORD, "rPr", 3); q.it[q.n].at = q.t.n; q.it[q.n].n = t.n; q.n++;
        sb_add(&q.t, t.p, t.n);
        sb_free(&t);
    }
    props_out(&q, "pPr", o);

    int wrap = 0;
    sb_t rp = { 0 };
    int rpf = -1;
    for (int i = 0; i < p->n;) {
        const cf_t *c = &d->cf[p->t[i].f];
        if (c->wrap != wrap) { if (wrap) close_wrap(d, wrap, o); wrap = c->wrap; if (wrap) sb_puts(o, d->s[wrap]); }
        if (rpf != p->t[i].f) {
            rpf = p->t[i].f; rp.n = 0; if (rp.p) rp.p[0] = 0;
            rprops(d, &r, c, &st->cf);
            props_out(&r, "rPr", &rp);
        }
        const char *look = rp.p && rp.n ? rp.p : "";
        if (p->t[i].c == OBJ && d->ob[p->t[i].o].outer) { sb_puts(o, d->s[d->ob[p->t[i].o].raw]); i++; continue; }
        if (p->t[i].c == OBJ && (d->ob[p->t[i].o].kind == O_PAGE || d->ob[p->t[i].o].kind == O_PAGES)) { field(o, look, d->ob[p->t[i].o].kind == O_PAGE ? "PAGE" : "NUMPAGES"); i++; continue; }
        sb_puts(o, "<w:r>"); sb_puts(o, look);
        int open = 0;
        for (; i < p->n && p->t[i].f == rpf; i++) {
            uint32_t x = p->t[i].c;
            const char *el = x == '\t' ? "<w:tab/>" : x == BRK_L ? "<w:br/>" : x == BRK_P ? "<w:br w:type=\"page\"/>" : x == 0x2011 ? "<w:noBreakHyphen/>" : x == 0xAD ? "<w:softHyphen/>" : 0;
            const obj_t *b = x == OBJ ? &d->ob[p->t[i].o] : 0;
            if (b && (b->outer || b->kind == O_PAGE || b->kind == O_PAGES)) break;
            if ((el || b) && open) { sb_puts(o, "</w:t>"); open = 0; }
            if (el) sb_puts(o, el);
            else if (b) { if (b->raw) sb_puts(o, d->s[b->raw]); else if (b->kind == O_IMG) picture(d, b, o); }
            else {
                if (!open) { sb_puts(o, "<w:t xml:space=\"preserve\">"); open = 1; }
                if (x >= 0xF000 && x < 0xF100) { sb_puts(o, "</w:t>"); sb_printf(o, "<w:sym w:font=\"Symbol\" w:char=\"%04X\"/>", (unsigned)x); open = 0; }
                else sb_xml(o, x);
            }
        }
        if (open) sb_puts(o, "</w:t>");
        sb_puts(o, "</w:r>");
    }
    if (wrap) close_wrap(d, wrap, o);
    sb_free(&rp);
    sb_puts(o, "</w:p>");
}
static void blocks_out(doc_t *d, para_t **l, int n, sb_t *o)
{
    for (int i = 0; i < n;) {
        if (!l[i]->tbl) { para_out(d, l[i++], o); continue; }
        int id = l[i]->tbl;
        const table_t *t = &d->tb[id - 1];
        sb_puts(o, "<w:tbl>");
        if (t->pr) sb_puts(o, d->s[t->pr]); else sb_puts(o, "<w:tblPr/>");
        sb_puts(o, "<w:tblGrid>");
        for (int c = 0; c < t->ncol; c++) sb_printf(o, "<w:gridCol w:w=\"%d\"/>", t->col[c]);
        sb_puts(o, "</w:tblGrid>");
        for (int r = 0; r < t->nrow; r++) {
            sb_puts(o, "<w:tr>");
            if (t->r[r].pr) sb_puts(o, d->s[t->r[r].pr]);
            for (int c = 0; c < t->r[r].n; c++) {
                const cell_t *e = &t->r[r].c[c];
                sb_puts(o, "<w:tc>");
                if (e->pr) {                               /* as it was, but as wide as it is now */
                    const char *q = d->s[e->pr], *w = strstr(q, "<w:tcW "), *z = w ? strchr(w, '>') : 0;
                    if (z && e->w > 0 && !strstr(q, "w:type=\"pct\"")) { sb_add(o, q, (size_t)(w - q)); sb_printf(o, "<w:tcW w:w=\"%d\" w:type=\"dxa\"/>", e->w); sb_puts(o, z[-1] == '/' ? z + 1 : strstr(z, "</w:tcW>") ? strstr(z, "</w:tcW>") + 8 : z + 1); }
                    else sb_puts(o, q);
                } else sb_printf(o, "<w:tcPr><w:tcW w:w=\"%d\" w:type=\"dxa\"/></w:tcPr>", e->w);
                int any = 0;
                while (i < n && l[i]->tbl == id && l[i]->row == r && l[i]->cell == c) { any = !l[i]->raw; para_out(d, l[i++], o); }
                if (!any) sb_puts(o, "<w:p/>");          /* a cell ends with a paragraph, always */
                sb_puts(o, "</w:tc>");
            }
            sb_puts(o, "</w:tr>");
        }
        while (i < n && l[i]->tbl == id) i++;            /* never happens: a paragraph of no cell */
        sb_puts(o, "</w:tbl>");
    }
}

/* ── the other parts ── */
static int put_sb(doc_t *d, const char *name, sb_t *b) { int ok = !b->bad && zip_put(&d->z, name, b->p, b->n); sb_free(b); return ok; }
/* puts text before the last end tag of a part; makes the part when it is missing */
static int insert(doc_t *d, const char *name, const char *empty, const char *what, const char *before)
{
    size_t n;
    char *t = zip_get(&d->z, name, &n);
    sb_t b = { 0 };
    if (!t) { t = strdup(empty); if (!t) return 0; }
    char *e = before ? strstr(t, before) : 0;
    int end = !e;
    if (end) e = strrchr(t, '<');
    if (e && end && e[1] != '/' && strrchr(t, '/') > e) {      /* <Relationships .../>: it has no end tag yet */
        char *sl = strrchr(e, '/');
        sb_add(&b, t, (size_t)(sl - t)); sb_putc(&b, '>'); sb_puts(&b, what);
        sb_puts(&b, "</"); sb_add(&b, e + 1, strcspn(e + 1, " />")); sb_putc(&b, '>');
    } else if (e) { sb_add(&b, t, (size_t)(e - t)); sb_puts(&b, what); sb_puts(&b, e); }
    free(t);
    return e && put_sb(d, name, &b);
}
static void rels_of(const char *of, char *out, size_t cap)
{
    const char *s = strrchr(of, '/');
    size_t n = s ? (size_t)(s - of) + 1 : 0;
    strlcpy(out, of, n + 1); strlcat(out, "_rels/", cap); strlcat(out, of + n, cap); strlcat(out, ".rels", cap);
}
static const char *const RELS0 = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"></Relationships>";
static int add_rel(doc_t *d, const char *type, const char *target, char *rid, size_t cap)
{
    char name[100], x[400];
    rels_of(d->docpart, name, sizeof name);
    size_t n;
    char *t = zip_get(&d->z, name, &n);
    for (int i = 1; i < 10000; i++) { snprintf(rid, cap, "rIdHd%d", i); snprintf(x, sizeof x, "\"%s\"", rid); if (!t || !strstr(t, x)) break; }
    free(t);
    snprintf(x, sizeof x, "<Relationship Id=\"%s\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/%s\" Target=\"%s\"/>", rid, type, target);
    return insert(d, name, RELS0, x, 0);
}
static void content_type(doc_t *d, const char *ext, const char *part, const char *type)
{
    char x[300], look[120];
    size_t n;
    char *t = zip_get(&d->z, "[Content_Types].xml", &n);
    if (!t) return;
    if (ext) {
        snprintf(look, sizeof look, "Extension=\"%s\"", ext);
        if (!strstr(t, look)) { snprintf(x, sizeof x, "<Default Extension=\"%s\" ContentType=\"%s\"/>", ext, type); insert(d, "[Content_Types].xml", "", x, "<Override"); }
    } else {
        snprintf(look, sizeof look, "PartName=\"/%s\"", part);
        if (!strstr(t, look)) { snprintf(x, sizeof x, "<Override PartName=\"/%s\" ContentType=\"%s\"/>", part, type); insert(d, "[Content_Types].xml", "", x, 0); }
    }
    free(t);
}
static const char *const WML = "application/vnd.openxmlformats-officedocument.wordprocessingml.";
static void override(doc_t *d, const char *part, const char *kind) { char t[150]; snprintf(t, sizeof t, "%s%s+xml", WML, kind); content_type(d, 0, part, t); }
static void folder(const doc_t *d, const char *file, char *out, size_t cap)
{
    strlcpy(out, d->docpart, cap);
    char *s = strrchr(out, '/');
    if (s) s[1] = 0; else out[0] = 0;
    strlcat(out, file, cap);
}
/* a zip with nothing but the skeleton of a document */
static void skeleton(doc_t *d)
{
    sb_t b = { 0 };
    strcpy(d->docpart, "word/document.xml");
    sb_puts(&b, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/><Default Extension=\"xml\" ContentType=\"application/xml\"/></Types>");
    put_sb(d, "[Content_Types].xml", &b);
    override(d, "word/document.xml", "document.main"); override(d, "word/styles.xml", "styles"); override(d, "word/settings.xml", "settings");
    sb_puts(&b, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"word/document.xml\"/></Relationships>");
    put_sb(d, "_rels/.rels", &b);
    sb_puts(&b, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/>"
        "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/settings\" Target=\"settings.xml\"/></Relationships>");
    put_sb(d, "word/_rels/document.xml.rels", &b);
    sb_printf(&b, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<w:settings %s><w:defaultTabStop w:val=\"%d\"/><w:compat><w:compatSetting w:name=\"compatibilityMode\" w:uri=\"http://schemas.microsoft.com/office/word\" w:val=\"15\"/></w:compat></w:settings>", NS, d->deftab);
    put_sb(d, "word/settings.xml", &b);
    /* the first style is the document's plain text, and what everything begins from */
    const style_t *s = &d->st[0];
    sb_printf(&b, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<w:styles %s><w:docDefaults><w:rPrDefault><w:rPr><w:rFonts w:ascii=\"%s\" w:hAnsi=\"%s\" w:eastAsia=\"%s\" w:cs=\"%s\"/><w:sz w:val=\"%d\"/><w:szCs w:val=\"%d\"/></w:rPr></w:rPrDefault>", NS,
              d->s[s->cf.font], d->s[s->cf.font], d->s[s->cf.font], d->s[s->cf.font], s->cf.size, s->cf.size);
    sb_printf(&b, "<w:pPrDefault><w:pPr><w:spacing w:after=\"%d\" w:line=\"%d\" w:lineRule=\"auto\"/></w:pPr></w:pPrDefault></w:docDefaults><w:style w:type=\"paragraph\" w:default=\"1\" w:styleId=\"%s\"><w:name w:val=\"Normal\"/><w:qFormat/></w:style></w:styles>",
              s->pf.after, s->pf.line, s->id);
    put_sb(d, "word/styles.xml", &b);
    d->st[0].done = 1;
    d->haszip = 1;
}
static int used(doc_t *d, int s)
{
    for (int i = 0; i < d->n; i++) if (d->p[i]->pf.style == s) return 1;
    for (int k = 0; k < 4; k++) for (int i = 0; i < d->nhf[k]; i++) if (d->hf[k][i]->pf.style == s) return 1;
    return 0;
}
static void styles_out(doc_t *d, const char *part)
{
    sb_t b = { 0 };
    for (int i = 1; i < d->nst; i++) {
        style_t *s = &d->st[i];
        if (s->done != 2 || !used(d, i)) continue;
        const style_t *u = &d->st[s->based >= 0 ? s->based : 0];
        props_t q; memset(&q, 0, sizeof q);
        sb_printf(&b, "<w:style w:type=\"paragraph\"%s w:styleId=\"%s\"><w:name w:val=\"%s\"/><w:basedOn w:val=\"%s\"/>", strchr(s->id, 'D') ? " w:customStyle=\"0\"" : "", s->id, s->name, u->id);
        if (strncmp(s->id, "List", 4)) sb_printf(&b, "<w:next w:val=\"%s\"/>", u->id);
        sb_puts(&b, "<w:qFormat/>");
        q.ord = PORD;
        onoff(&q, "keepNext", s->pf.keepnext, u->pf.keepnext); onoff(&q, "contextualSpacing", s->pf.tight, u->pf.tight);
        if (s->pf.before != u->pf.before || s->pf.after != u->pf.after || s->pf.line != u->pf.line) prop(&q, "<w:spacing w:before=\"%d\" w:after=\"%d\" w:line=\"%d\" w:lineRule=\"auto\"/>", s->pf.before, s->pf.after, s->pf.line);
        if (s->pf.left != u->pf.left) prop(&q, "<w:ind w:left=\"%d\"/>", s->pf.left);
        if (s->pf.align != u->pf.align) prop(&q, "<w:jc w:val=\"center\"/>");
        if (!strncmp(s->name, "heading ", 8)) prop(&q, "<w:outlineLvl w:val=\"%d\"/>", s->name[8] - '1');
        props_out(&q, "pPr", &b);
        q.ord = RORD;
        rprops(d, &q, &s->cf, &u->cf);
        props_out(&q, "rPr", &b);
        sb_puts(&b, "</w:style>");
        s->done = 1;
    }
    if (b.n) insert(d, part, "", b.p, 0);
    sb_free(&b);
}
static void numbering_out(doc_t *d, const char *part)
{
    int any = 0, high = 0;
    for (int i = 0; i < d->nnu; i++) if (d->nu[i].isnew) any = 1;
    if (!any) return;
    sb_t a = { 0 }, n = { 0 };
    char empty[600], rid[20];
    for (int i = 0; i < d->nab; i++) if (d->ab[i].id > high) high = d->ab[i].id;
    snprintf(empty, sizeof empty, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<w:numbering %s></w:numbering>", NS);
    if (zip_find(&d->z, part) < 0) {
        zip_put(&d->z, part, empty, strlen(empty));
        override(d, part, "numbering"); add_rel(d, "numbering", "numbering.xml", rid, sizeof rid);
    }
    for (int i = 0; i < d->nab; i++) {
        absnum_t *b = &d->ab[i];
        if (b->id >= 0) continue;
        b->id = ++high;
        sb_printf(&a, "<w:abstractNum w:abstractNumId=\"%d\"><w:multiLevelType w:val=\"hybridMultilevel\"/>", b->id);
        for (int l = 0; l < 9; l++) {
            lvl_t *v = &b->l[l];
            sb_printf(&a, "<w:lvl w:ilvl=\"%d\"><w:start w:val=\"%d\"/><w:numFmt w:val=\"%s\"/><w:lvlText w:val=\"%s\"/><w:lvlJc w:val=\"left\"/><w:pPr><w:ind w:left=\"%d\" w:hanging=\"%d\"/></w:pPr></w:lvl>", l, v->start, v->fmt, v->text, v->left, -v->first);
        }
        sb_puts(&a, "</w:abstractNum>");
    }
    for (int i = 0; i < d->nnu; i++) {
        num_t *q = &d->nu[i];
        if (!q->isnew) continue;
        q->isnew = 0;
        sb_printf(&n, "<w:num w:numId=\"%d\"><w:abstractNumId w:val=\"%d\"/>", q->id, d->ab[q->abs].id);
        for (int l = 0; l < 9; l++) if (q->start[l] >= 0) sb_printf(&n, "<w:lvlOverride w:ilvl=\"%d\"><w:startOverride w:val=\"%d\"/></w:lvlOverride>", l, q->start[l]);
        sb_puts(&n, "</w:num>");
    }
    if (a.n) insert(d, part, empty, a.p, "<w:num ");           /* all w:abstractNum stand before the first w:num */
    size_t k;
    char *t = zip_get(&d->z, part, &k);
    if (n.n) insert(d, part, empty, n.p, t && strstr(t, "<w:numIdMacAtCleanup") ? "<w:numIdMacAtCleanup" : 0);
    free(t);
    sb_free(&a); sb_free(&n);
}
static void images_out(doc_t *d)
{
    static const char *const EXT[4] = { "png", "jpeg", "gif", "bmp" };
    for (int i = 0; i < d->nim; i++) {
        img_t *m = &d->im[i];
        if (!m->isnew || !m->data) continue;
        int k = m->data[0] == 0x89 ? 0 : m->data[0] == 0xFF ? 1 : m->data[0] == 'G' ? 2 : 3;
        char file[60], type[20];
        for (int c = 1; c < 10000; c++) { snprintf(file, sizeof file, "media/haven%d.%s", c, EXT[k]); folder(d, file, m->part, sizeof m->part); if (zip_find(&d->z, m->part) < 0) break; }
        zip_put(&d->z, m->part, m->data, m->n);
        snprintf(type, sizeof type, "image/%s", EXT[k]);
        content_type(d, EXT[k], 0, type);
        add_rel(d, "image", file, m->rid, sizeof m->rid);
        m->isnew = 0;
    }
}
static void sect_out(doc_t *d, sb_t *o)
{
    char refs[400] = "", rid[20], file[40], part[64];
    for (int k = 0; k < 2; k++) if (d->hfnew[k]) {            /* a header or footer made here */
        sb_t b = { 0 };
        const char *tag = k ? "ftr" : "hdr", *word = k ? "footer" : "header";
        int own = d->hfpart[k][0] && zip_find(&d->z, d->hfpart[k]) >= 0;      /* the document's own one is written over */
        if (own) strcpy(part, d->hfpart[k]);
        else for (int c = 1; c < 1000; c++) { snprintf(file, sizeof file, "%s%d.xml", word, c); folder(d, file, part, sizeof part); if (zip_find(&d->z, part) < 0) break; }
        sb_printf(&b, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<w:%s %s>", tag, NS);
        blocks_out(d, d->hf[k], d->nhf[k], &b);
        sb_printf(&b, "</w:%s>", tag);
        put_sb(d, part, &b);
        d->hfnew[k] = 0;
        if (own) continue;
        override(d, part, word); add_rel(d, word, file, rid, sizeof rid);
        size_t l = strlen(refs);
        snprintf(refs + l, sizeof refs - l, "<w:%sReference xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" w:type=\"default\" r:id=\"%s\"/>", word, rid);
        strcpy(d->hfpart[k], part);
        d->hfnew[k] = 0;
    }
    if (!d->sect) {
        sb_t b = { 0 };
        sb_puts(&b, "<w:sectPr></w:sectPr>");
        d->sect = b.p;
    }
    /* the paper as it is now, in the place of what it said */
    xdoc_t x;
    sb_t n = { 0 };
    if (xml_parse(&x, d->sect, strlen(d->sect))) {
        sb_add(&n, x.root->s, (size_t)(x.root->open_end - x.root->s));
        if (n.n > 1 && n.p[n.n - 2] == '/') { n.p[n.n - 2] = '>'; n.p[--n.n] = 0; }
        sb_puts(&n, refs);
        int done = 0;
        for (int pass = 0; pass < 2; pass++) for (xn_t *k = x.root->kid; k; k = k->next) {
            if (!k->nname) continue;
            int early = xml_is(k, "w:headerReference") || xml_is(k, "w:footerReference") || xml_is(k, "w:footnotePr") || xml_is(k, "w:endnotePr") || xml_is(k, "w:type");
            if (early != !pass) continue;
            if (pass && !done) {
                sb_printf(&n, "<w:pgSz w:w=\"%d\" w:h=\"%d\"%s/><w:pgMar w:top=\"%d\" w:right=\"%d\" w:bottom=\"%d\" w:left=\"%d\" w:header=\"%d\" w:footer=\"%d\" w:gutter=\"0\"/>",
                          d->pw, d->ph, d->pw > d->ph ? " w:orient=\"landscape\"" : "", d->mt, d->mr, d->mb, d->ml, d->mhead, d->mfoot);
                done = 1;
            }
            if (!xml_is(k, "w:pgSz") && !xml_is(k, "w:pgMar")) xml_raw(k, &n);
        }
        if (!done) sb_printf(&n, "<w:pgSz w:w=\"%d\" w:h=\"%d\"%s/><w:pgMar w:top=\"%d\" w:right=\"%d\" w:bottom=\"%d\" w:left=\"%d\" w:header=\"%d\" w:footer=\"%d\" w:gutter=\"0\"/>",
                             d->pw, d->ph, d->pw > d->ph ? " w:orient=\"landscape\"" : "", d->mt, d->mr, d->mb, d->ml, d->mhead, d->mfoot);
        sb_puts(&n, "</w:sectPr>");
        xml_free(&x);
        if (!n.bad) { free(d->sect); d->sect = n.p; }
    }
    sb_puts(o, d->sect);
}
int docx_write(doc_t *d, sb_t *out)
{
    sb_t b = { 0 };
    char part[64];
    if (!d->haszip) skeleton(d);
    folder(d, "styles.xml", part, sizeof part); styles_out(d, part);
    folder(d, "numbering.xml", part, sizeof part); numbering_out(d, part);
    images_out(d);
    if (d->pre) sb_puts(&b, d->pre);
    else sb_printf(&b, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<w:document %s>", NS);
    sb_puts(&b, "<w:body>");
    g_pic = 0;
    blocks_out(d, d->p, d->n, &b);
    sect_out(d, &b);
    sb_puts(&b, "</w:body></w:document>");
    return put_sb(d, d->docpart, &b) && zip_write(&d->z, out);
}
void text_write(doc_t *d, sb_t *o)
{
    for (int k = 0; k < d->n; k++) {
        para_t *p = d->p[k];
        if (p->label) { sb_puts(o, p->ltext); sb_putc(o, ' '); }
        for (int i = 0; i < p->n; i++) { uint32_t c = p->t[i].c; if (c == BRK_L || c == BRK_P) sb_puts(o, "\r\n"); else if (c != OBJ) sb_utf8(o, c); }
        if (p->tbl && k + 1 < d->n && d->p[k + 1]->tbl == p->tbl && d->p[k + 1]->row == p->row) sb_putc(o, '\t');
        else if (k + 1 < d->n) sb_puts(o, "\r\n");
    }
}

/* pptout.c -- saving a .pptx. A slide nobody changed is written as it was;
   in a changed one only the pieces that changed are new, and the rest is
   the XML it came with. */
#include "deck.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define XML "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
#define REL "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
#define NS "xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" xmlns:r=\"" REL "\" xmlns:p=\"http://schemas.openxmlformats.org/presentationml/2006/main\""
#define CT "application/vnd.openxmlformats-officedocument."

typedef struct { deck_t *d; int home; rel_t *r; int n, cap; int bad; } job_t;     /* a slide being written: its relationships */

/* ── relationships ── */
static const char *rel_add(job_t *j, const char *type, const char *url, const char *target, int ext)
{
    char id[24], u[200];
    for (int i = 0; i < j->n; i++) if (!strcmp(j->r[i].type, type) && !strcmp(j->r[i].target, target) && j->r[i].ext == ext) return j->r[i].id;
    if (j->n == j->cap) { int c = j->cap ? j->cap * 2 : 16; rel_t *q = realloc(j->r, sizeof *q * (size_t)c); if (!q) { j->bad = 1; return ""; } j->r = q; j->cap = c; }
    for (int k = j->n + 1;; k++) {
        int used = 0;
        snprintf(id, sizeof id, "rId%d", k);
        for (int i = 0; i < j->n; i++) used |= !strcmp(j->r[i].id, id);
        if (!used) break;
    }
    rel_t *r = &j->r[j->n];
    memset(r, 0, sizeof *r);
    strlcpy(r->id, id, sizeof r->id); strlcpy(r->type, type, sizeof r->type);
    snprintf(u, sizeof u, REL "/%s", type);
    r->url = url ? url : dk_str(j->d, u, strlen(u));
    r->target = dk_str(j->d, target, strlen(target)); r->ext = (uint8_t)ext;
    if (!r->url || !r->target) { j->bad = 1; return ""; }
    return j->r[j->n++].id;
}
static void rels_write(deck_t *d, const char *part, const rel_t *r, int n)
{
    sb_t o = { 0 };
    char name[120], dir[80];
    const char *b = strrchr(part, '/');
    int k = b ? (int)(b - part) + 1 : 0;
    snprintf(dir, sizeof dir, "%.*s", k, part);
    sb_puts(&o, XML "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">");
    for (int i = 0; i < n; i++) {
        sb_printf(&o, "<Relationship Id=\"%s\" Type=\"%s\" Target=\"", r[i].id, r[i].url);
        if (!r[i].ext) {                                  /* as seen from the part's own folder */
            const char *a = dir, *t = r[i].target;
            const char *s1, *s2;
            while ((s1 = strchr(a, '/')) && (s2 = strchr(t, '/')) && s1 - a == s2 - t && !strncmp(a, t, (size_t)(s1 - a) + 1)) { a = s1 + 1; t = s2 + 1; }
            for (; (s1 = strchr(a, '/')); a = s1 + 1) sb_puts(&o, "../");
            sb_xmls(&o, t);
        } else sb_xmls(&o, r[i].target);
        sb_puts(&o, r[i].ext ? "\" TargetMode=\"External\"/>" : "\"/>");
    }
    sb_puts(&o, "</Relationships>");
    snprintf(name, sizeof name, "%s_rels/%s.rels", dir, part + k);
    zip_put(&d->z, name, o.p, o.n);
    sb_free(&o);
}
/* XML of a shape that came from the slide "home": its r:id's become this slide's */
static void raw_out(job_t *j, sb_t *o, const char *s, int n, int home)
{
    if (home == j->home) { sb_add(o, s, (size_t)n); return; }
    const char *e = s + n, *at = s;
    for (const char *p = s; p + 4 < e; p++) {
        if (p[0] != ' ' || p[1] != 'r' || p[2] != ':') continue;
        const char *q = p + 3;
        while (q < e && *q != '=' && *q != '>' && *q != ' ') q++;
        if (q + 1 >= e || *q != '=' || (q[1] != '"' && q[1] != '\'')) continue;
        char id[24];
        const char *v = q + 2, *z = memchr(v, q[1], (size_t)(e - v));
        if (!z) break;
        snprintf(id, sizeof id, "%.*s", (int)(z - v), v);
        const rel_t *r = rel_get(j->d, home, id);
        sb_add(o, at, (size_t)(v - at));
        if (r) sb_puts(o, rel_add(j, r->type, r->url, r->target, r->ext));
        at = p = z;
    }
    sb_add(o, at, (size_t)(e - at));
}
static const char *img_ext(const uint8_t *p, size_t n)
{
    if (n > 3 && p[0] == 0xFF && p[1] == 0xD8) return "jpeg";
    if (n > 3 && !memcmp(p, "GIF", 3)) return "gif";
    if (n > 2 && p[0] == 'B' && p[1] == 'M') return "bmp";
    return "png";
}
static const char *img_rel(job_t *j, int k)
{
    deck_t *d = j->d;
    if (k < 0 || k >= d->nim) return "";
    img_t *m = &d->im[k];
    if (!m->part[0]) {
        for (int i = 1;; i++) {
            const char *e = img_ext(m->data, m->n);
            static const char *const all[] = { "png", "jpeg", "gif", "bmp", "jpg", "emf", "wmf", "svg", "tiff", "tif" };
            int used = 0;
            for (int q = 0; q < 10; q++) { snprintf(m->part, sizeof m->part, "ppt/media/image%d.%s", i, all[q]); used |= zip_find(&d->z, m->part) >= 0; }
            snprintf(m->part, sizeof m->part, "ppt/media/image%d.%s", i, e);
            if (!used) break;
        }
        if (!zip_put(&d->z, m->part, m->data, m->n)) j->bad = 1;
    }
    return rel_add(j, "image", 0, m->part, 0);
}

/* ── colours, fills, lines ── */
static void col_out(sb_t *o, const col_t *c)
{
    static const char *const sch[] = { "dk1", "lt1", "dk2", "lt2", "accent1", "accent2", "accent3", "accent4", "accent5", "accent6", "hlink", "folHlink", "bg1", "tx1", "bg2", "tx2", "phClr" };
    static const char *const op[] = { "lumMod", "lumOff", "tint", "shade", "alpha", "satMod", "satOff" };
    if (c->kind == 2) sb_printf(o, "<a:schemeClr val=\"%s\"", sch[c->idx < 17 ? c->idx : 0]); else sb_printf(o, "<a:srgbClr val=\"%06X\"", (unsigned)c->rgb & 0xFFFFFF);
    if (!c->nmod) { sb_puts(o, "/>"); return; }
    sb_putc(o, '>');
    for (int i = 0; i < c->nmod; i++) sb_printf(o, "<a:%s val=\"%d\"/>", op[c->op[i]], c->v[i]);
    sb_puts(o, c->kind == 2 ? "</a:schemeClr>" : "</a:srgbClr>");
}
static void fill_out(job_t *j, sb_t *o, const fill_t *f)
{
    if (f->kind == 1) sb_puts(o, "<a:noFill/>");
    if (f->kind == 2) { sb_puts(o, "<a:solidFill>"); col_out(o, &f->c[0]); sb_puts(o, "</a:solidFill>"); }
    if (f->kind == 3) {
        sb_puts(o, "<a:gradFill rotWithShape=\"1\"><a:gsLst>");
        for (int i = 0; i < f->nstop; i++) { sb_printf(o, "<a:gs pos=\"%d\">", f->pos[i]); col_out(o, &f->c[i]); sb_puts(o, "</a:gs>"); }
        if (f->path) sb_puts(o, "</a:gsLst><a:path path=\"circle\"><a:fillToRect l=\"50000\" t=\"50000\" r=\"50000\" b=\"50000\"/></a:path></a:gradFill>");
        else sb_printf(o, "</a:gsLst><a:lin ang=\"%d\" scaled=\"0\"/></a:gradFill>", f->ang);
    }
    if (f->kind == 4 && f->img >= 0) sb_printf(o, "<a:blipFill><a:blip r:embed=\"%s\"/>%s</a:blipFill>", img_rel(j, f->img), f->tile ? "<a:tile tx=\"0\" ty=\"0\" sx=\"100000\" sy=\"100000\" flip=\"none\" algn=\"tl\"/>" : "<a:stretch><a:fillRect/></a:stretch>");
}
static void pen_out(job_t *j, sb_t *o, const pen_t *p, const char *tag)
{
    static const char *const ds[] = { "solid", "dash", "sysDot", "dashDot" }, *const ends[] = { "none", "triangle", "oval" };
    if (!p->f.kind && !p->set) return;
    sb_printf(o, "<a:%s", tag);
    if (p->set & 1) sb_printf(o, " w=\"%d\"", p->w);
    sb_putc(o, '>');
    fill_out(j, o, &p->f);
    if (p->set & 2) sb_printf(o, "<a:prstDash val=\"%s\"/>", ds[p->dash & 3]);
    if (p->set & 4) sb_printf(o, "<a:headEnd type=\"%s\"/>", ends[p->head < 3 ? p->head : 0]);
    if (p->set & 8) sb_printf(o, "<a:tailEnd type=\"%s\"/>", ends[p->tail < 3 ? p->tail : 0]);
    sb_printf(o, "</a:%s>", tag);
}

/* ── text ── */
static void rpr_out(job_t *j, sb_t *o, const cf_t *f, const char *tag, int home)
{
    sb_printf(o, "<a:%s lang=\"en-US\"", tag);
    if (f->set & F_SIZE) sb_printf(o, " sz=\"%d\"", f->size);
    if (f->set & F_B) sb_printf(o, " b=\"%d\"", f->bold);
    if (f->set & F_I) sb_printf(o, " i=\"%d\"", f->italic);
    if (f->set & F_U) sb_printf(o, " u=\"%s\"", f->under ? "sng" : "none");
    if (f->set & F_S) sb_printf(o, " strike=\"%s\"", f->strike ? "sngStrike" : "noStrike");
    if (f->set & F_CAPS) sb_printf(o, " cap=\"%s\"", f->caps == 1 ? "all" : f->caps == 2 ? "small" : "none");
    if (f->set & F_VERT) sb_printf(o, " baseline=\"%d\"", f->vert);
    sb_puts(o, " dirty=\"0\"");
    if (!(f->set & (F_COL | F_FONT)) && !f->pre.n && !f->mid.n && !f->post.n) { sb_puts(o, "/>"); return; }
    sb_putc(o, '>');
    raw_out(j, o, f->pre.s, f->pre.n, home);
    if (f->set & F_COL) { sb_puts(o, "<a:solidFill>"); col_out(o, &f->col); sb_puts(o, "</a:solidFill>"); }
    raw_out(j, o, f->mid.s, f->mid.n, home);
    if ((f->set & F_FONT) && f->font) { sb_puts(o, "<a:latin typeface=\""); sb_xmls(o, f->font); sb_puts(o, "\"/>"); }
    raw_out(j, o, f->post.s, f->post.n, home);
    sb_printf(o, "</a:%s>", tag);
}
static void space_out(sb_t *o, const char *tag, int v)
{
    if (v >= 0) sb_printf(o, "<a:%s><a:spcPct val=\"%d\"/></a:%s>", tag, v, tag); else sb_printf(o, "<a:%s><a:spcPts val=\"%d\"/></a:%s>", tag, -v, tag);
}
static void ppr_out(sb_t *o, const pf_t *f)
{
    static const char *const al[] = { "l", "ctr", "r", "just" }, *const num[] = { "arabicPeriod", "arabicParenR", "alphaLcPeriod", "alphaUcPeriod", "alphaLcParenR", "romanLcPeriod", "romanUcPeriod", "arabicPlain", "arabicParenBoth", "alphaUcParenR" };
    if (!f->set && !f->lvl && !f->post.n) return;
    sb_puts(o, "<a:pPr");
    if (f->set & P_LEFT) sb_printf(o, " marL=\"%d\"", f->left < 0 ? 0 : f->left);
    if (f->lvl) sb_printf(o, " lvl=\"%d\"", f->lvl);
    if (f->set & P_IND) sb_printf(o, " indent=\"%d\"", f->ind);
    if (f->set & P_ALIGN) sb_printf(o, " algn=\"%s\"", al[f->align & 3]);
    sb_putc(o, '>');
    if (f->set & P_LINE) space_out(o, "lnSpc", f->line);
    if (f->set & P_BEF) space_out(o, "spcBef", f->bef);
    if (f->set & P_AFT) space_out(o, "spcAft", f->aft);
    if (f->set & P_BUCOL) { sb_puts(o, "<a:buClr>"); col_out(o, &f->bucol); sb_puts(o, "</a:buClr>"); }
    if (f->set & P_BUSZ) sb_printf(o, "<a:buSzPct val=\"%d\"/>", f->busz);
    if ((f->set & P_BUFONT) && f->bufont) sb_printf(o, "<a:buFont typeface=\"%s\"/>", f->bufont);
    if (f->set & P_BU) {
        if (f->bu == 1) sb_puts(o, "<a:buNone/>");
        if (f->bu == 2) { sb_puts(o, "<a:buChar char=\""); sb_xml(o, f->buch >= 0xF000 && f->buch < 0xF100 ? f->buch - 0xF000 : f->buch); sb_puts(o, "\"/>"); }
        if (f->bu == 3) { sb_printf(o, "<a:buAutoNum type=\"%s\"", num[f->num < 10 ? f->num : 0]); if (f->start > 1) sb_printf(o, " startAt=\"%d\"", f->start); sb_puts(o, "/>"); }
    }
    raw_t r = f->post;
    sb_add(o, r.s, (size_t)r.n);
    sb_puts(o, "</a:pPr>");
}
static void bodypr_out(sb_t *o, const body_t *b, int cell)
{
    static const char *const in[] = { "lIns", "tIns", "rIns", "bIns" }, *const an[] = { "t", "ctr", "b" };
    sb_puts(o, "<a:bodyPr");
    if (cell) { sb_puts(o, "/>"); return; }
    xdoc_t x;
    int ok = b->body.n && xml_parse(&x, b->body.s, (size_t)b->body.n);
    if (ok) {                                             /* its attributes, without those written below */
        static const char *const mine[] = { "wrap", "lIns", "tIns", "rIns", "bIns", "anchor", "anchorCtr" };
        const char *p = b->body.s, *e = x.root->open_end;
        while (p < e && *p != ' ' && *p != '\n' && *p != '\t' && *p != '>' && *p != '/') p++;
        while (p < e) {
            while (p < e && (*p == ' ' || *p == '\n' || *p == '\t' || *p == '\r')) p++;
            const char *q = p;
            while (q < e && *q != '=' && *q != '>' && *q != '/') q++;
            if (q >= e || *q != '=') break;
            const char *z = q + 1;
            char c = *z++;
            while (z < e && *z != c) z++;
            z++;
            int skip = 0;
            for (int i = 0; i < 7; i++) skip |= (int)strlen(mine[i]) == q - p && !strncmp(mine[i], p, (size_t)(q - p));
            if (!skip) { sb_putc(o, ' '); sb_add(o, p, (size_t)(z - p)); }
            p = z;
        }
    }
    if (b->set & B_WRAP) sb_printf(o, " wrap=\"%s\"", b->wrap ? "square" : "none");
    for (int i = 0; i < 4; i++) if (b->set & B_INSL << i) sb_printf(o, " %s=\"%d\"", in[i], b->ins[i]);
    if (b->set & B_ANCHOR) sb_printf(o, " anchor=\"%s\"", an[b->anchor < 3 ? b->anchor : 0]);
    if (b->set & B_ACTR) sb_printf(o, " anchorCtr=\"%d\"", b->actr);
    sb_putc(o, '>');
    const xn_t *warp = ok ? xml_kid(x.root, "a:prstTxWarp") : 0;
    if (warp) xml_raw(warp, o);
    if (b->set & B_FIT) {
        if (b->fit == 0) sb_puts(o, "<a:noAutofit/>");
        else if (b->fit == 2) sb_puts(o, "<a:spAutoFit/>");
        else {
            sb_puts(o, "<a:normAutofit");
            if (b->scale > 0 && b->scale != 100000) sb_printf(o, " fontScale=\"%d\"", b->scale);
            if (b->reduce > 0) sb_printf(o, " lnSpcReduction=\"%d\"", b->reduce);
            sb_puts(o, "/>");
        }
    }
    if (ok) {
        for (const xn_t *k = x.root->kid; k; k = k->next) if (k->nname && k != warp && !xml_is(k, "a:normAutofit") && !xml_is(k, "a:spAutoFit") && !xml_is(k, "a:noAutofit")) xml_raw(k, o);
        xml_free(&x);
    }
    sb_puts(o, "</a:bodyPr>");
}
static void text_out(job_t *j, sb_t *o, const body_t *b, const char *tag, int home, int cell)
{
    static const cf_t none;
    sb_printf(o, "<%s>", tag);
    bodypr_out(o, b, cell);
    if (b->lstx.n) raw_out(j, o, b->lstx.s, b->lstx.n, home); else sb_puts(o, "<a:lstStyle/>");
    for (int q = 0; q < b->np || q == 0; q++) {
        if (!b->np) { sb_puts(o, "<a:p><a:endParaRPr lang=\"en-US\"/></a:p>"); break; }
        const para_t *p = &b->p[q];
        sb_puts(o, "<a:p>");
        ppr_out(o, &p->pf);
        for (int i = 0; i < p->n;) {
            uint32_t c = p->t[i].c;
            int f = p->t[i].f;
            const cf_t *cf = f < j->d->ncf ? &j->d->cf[f] : &none;
            if (c == BRK) { sb_puts(o, "<a:br>"); rpr_out(j, o, cf, "rPr", home); sb_puts(o, "</a:br>"); i++; continue; }
            if (c == FLDNUM) { sb_puts(o, "<a:fld id=\"{B6F15528-21DE-4FAA-801E-634DDDAF4B2B}\" type=\"slidenum\">"); rpr_out(j, o, cf, "rPr", home); sb_puts(o, "<a:t>\xE2\x80\xB9#\xE2\x80\xBA</a:t></a:fld>"); i++; continue; }
            sb_puts(o, "<a:r>"); rpr_out(j, o, cf, "rPr", home); sb_puts(o, "<a:t>");
            for (; i < p->n && p->t[i].f == f && p->t[i].c != BRK && p->t[i].c != FLDNUM; i++) sb_xml(o, p->t[i].c);
            sb_puts(o, "</a:t></a:r>");
        }
        rpr_out(j, o, p->endf < j->d->ncf ? &j->d->cf[p->endf] : &none, "endParaRPr", home);
        sb_puts(o, "</a:p>");
    }
    sb_printf(o, "</%s>", tag);
}

/* ── shapes ── */
static void xfrm_out(sb_t *o, const shape_t *s, const char *tag)
{
    if (!s->hasxf) return;
    sb_printf(o, "<%s", tag);
    if (s->rot) sb_printf(o, " rot=\"%d\"", s->rot);
    if (s->fliph) sb_puts(o, " flipH=\"1\"");
    if (s->flipv) sb_puts(o, " flipV=\"1\"");
    sb_printf(o, "><a:off x=\"%d\" y=\"%d\"/><a:ext cx=\"%d\" cy=\"%d\"/>", s->x, s->y, s->w, s->h);
    if (s->kind == S_GROUP) sb_printf(o, "<a:chOff x=\"%d\" y=\"%d\"/><a:chExt cx=\"%d\" cy=\"%d\"/>", s->cx, s->cy, s->cw, s->ch);
    sb_printf(o, "</%s>", tag);
}
static void geom_out(sb_t *o, const shape_t *s)
{
    static const char *const one[] = { "bentConnector3", "curvedConnector3", "frame" }, *const hf[] = { "star5", "star6", "hexagon" };
    if (s->geom < 0) { sb_add(o, s->cust.s, (size_t)s->cust.n); return; }
    const char *g = GEO[s->geom < NGEO ? s->geom : 0];
    sb_printf(o, "<a:prstGeom prst=\"%s\"><a:avLst>", g);
    int num = s->nadj > 1;
    for (int i = 0; i < 3; i++) { num |= !strcmp(g, one[i]); if (!strcmp(g, hf[i])) num = 0; }
    for (int i = 0; i < s->nadj; i++) {
        if (num) sb_printf(o, "<a:gd name=\"adj%d\"", i + 1); else sb_printf(o, "<a:gd name=\"%s\"", i == 0 ? "adj" : g[0] == 'h' || i == 2 ? "vf" : "hf");
        sb_printf(o, " fmla=\"val %d\"/>", s->adj[i]);
    }
    sb_puts(o, "</a:avLst></a:prstGeom>");
}
static void sppr_out(job_t *j, sb_t *o, const shape_t *s)
{
    xfrm_out(o, s, "a:xfrm");
    if (s->hasxf || s->geom || s->kind == S_PIC) geom_out(o, s);
    fill_out(j, o, &s->fill);
    pen_out(j, o, &s->pen, "ln");
}
static void ph_out(sb_t *o, const shape_t *s)
{
    static const char *const t[] = { "", "title", "subTitle", "body", "", "pic", "dt", "ftr", "sldNum", "chart" };
    if (!s->ph) return;
    sb_puts(o, "<p:ph");
    if (s->ph == PH_TITLE && s->ctr) sb_puts(o, " type=\"ctrTitle\""); else if (t[s->ph][0]) sb_printf(o, " type=\"%s\"", t[s->ph]);
    if (s->idx > 0) sb_printf(o, " idx=\"%d\"", s->idx);
    sb_puts(o, "/>");
}
static void blip_out(job_t *j, sb_t *o, const shape_t *s)
{
    sb_printf(o, "<p:blipFill><a:blip r:embed=\"%s\"", img_rel(j, s->img));
    if (s->alpha < 100000) sb_printf(o, "><a:alphaModFix amt=\"%d\"/></a:blip>", s->alpha); else sb_puts(o, "/>");
    if (s->crop[0] || s->crop[1] || s->crop[2] || s->crop[3]) sb_printf(o, "<a:srcRect l=\"%d\" t=\"%d\" r=\"%d\" b=\"%d\"/>", s->crop[0], s->crop[1], s->crop[2], s->crop[3]);
    sb_puts(o, "<a:stretch><a:fillRect/></a:stretch></p:blipFill>");
}
static void table_out(job_t *j, sb_t *o, const shape_t *s)
{
    static const char *const side[] = { "lnL", "lnR", "lnT", "lnB" }, *const mar[] = { "marL", "marT", "marR", "marB" }, *const an[] = { "t", "ctr", "b" };
    const table_t *t = s->tb;
    sb_puts(o, "<a:tbl><a:tblPr");
    if (t->first) sb_puts(o, " firstRow=\"1\"");
    if (t->band) sb_puts(o, " bandRow=\"1\"");
    sb_putc(o, '>');
    if (t->id[0]) sb_printf(o, "<a:tableStyleId>%s</a:tableStyleId>", t->id);
    sb_puts(o, "</a:tblPr><a:tblGrid>");
    for (int i = 0; i < t->nc; i++) sb_printf(o, "<a:gridCol w=\"%d\"/>", t->cw[i]);
    sb_puts(o, "</a:tblGrid>");
    for (int r = 0; r < t->nr; r++) {
        sb_printf(o, "<a:tr h=\"%d\">", t->rh[r]);
        for (int i = 0; i < t->nc; i++) {
            const tcell_t *q = &t->c[r * t->nc + i];
            sb_puts(o, "<a:tc");
            if (q->skip) {                                /* covered: from the left, from above, or both */
                int h = 0, v = 0;
                for (int k = i - 1; k >= 0 && !h; k--) { const tcell_t *m = &t->c[r * t->nc + k]; if (!m->skip) { h = k + m->span > i; break; } }
                for (int k = r - 1; k >= 0 && !v; k--) { const tcell_t *m = &t->c[k * t->nc + i]; if (!m->skip) { v = k + m->rows > r; break; } }
                if (h) sb_puts(o, " hMerge=\"1\"");
                if (v || !h) sb_puts(o, " vMerge=\"1\"");
            } else {
                if (q->rows > 1) sb_printf(o, " rowSpan=\"%d\"", q->rows);
                if (q->span > 1) sb_printf(o, " gridSpan=\"%d\"", q->span);
            }
            sb_putc(o, '>');
            text_out(j, o, &q->tx, "a:txBody", s->home, 1);
            sb_puts(o, "<a:tcPr");
            for (int k = 0; k < 4; k++) if (q->tx.set & B_INSL << k) sb_printf(o, " %s=\"%d\"", mar[k], q->tx.ins[k]);
            if (q->tx.set & B_ANCHOR) sb_printf(o, " anchor=\"%s\"", an[q->tx.anchor < 3 ? q->tx.anchor : 0]);
            sb_putc(o, '>');
            for (int k = 0; k < 4; k++) pen_out(j, o, &q->b[k], side[k]);
            fill_out(j, o, &q->fill);
            sb_puts(o, "</a:tcPr></a:tc>");
        }
        sb_puts(o, "</a:tr>");
    }
    sb_puts(o, "</a:tbl>");
}
/* the pieces of a shape's XML that are new */
typedef struct { const char *at; int n, seq; sb_t t; } cut_t;
typedef struct { cut_t *c; int n, cap; } cuts_t;
static sb_t *cut(cuts_t *q, raw_t r)
{
    static sb_t none;
    if (!r.s) { none.n = 0; return &none; }
    if (q->n == q->cap) { int c = q->cap ? q->cap * 2 : 8; cut_t *k = realloc(q->c, sizeof *k * (size_t)c); if (!k) { none.n = 0; return &none; } q->c = k; q->cap = c; }
    cut_t *k = &q->c[q->n];
    memset(k, 0, sizeof *k);
    k->at = r.s; k->n = r.n; k->seq = q->n++;
    return &k->t;
}
static int by_place(const void *a, const void *b) { const cut_t *x = a, *y = b; return x->at < y->at ? -1 : x->at > y->at ? 1 : x->n && !y->n ? 1 : !x->n && y->n ? -1 : x->seq - y->seq; }
static void cuts_of(job_t *j, const shape_t *s, cuts_t *q)
{
    if (s->rid.n) { char b[16]; int n = snprintf(b, sizeof b, "%d", s->id); if (n != s->rid.n || memcmp(b, s->rid.s, (size_t)n)) sb_puts(cut(q, s->rid), b); }
    if (s->dirty & D_GEOM && s->rph.n) {
        sb_t p = { 0 };
        ph_out(&p, s);
        sb_add(cut(q, s->rph), p.p, p.n);
        sb_free(&p);
    }
    if (s->rsp.s) { if (s->dirty & (D_GEOM | D_LOOK)) { sb_t *o = cut(q, s->rsp); sb_puts(o, "<p:spPr>"); sppr_out(j, o, s); sb_puts(o, "</p:spPr>"); } }
    else {
        if (s->dirty & D_GEOM) {
            if (s->rxf.s) xfrm_out(cut(q, s->rxf), s, s->kind == S_TABLE || (s->kind == S_OTHER && !s->nkid) ? "p:xfrm" : "a:xfrm");
            else if (s->kind == S_OTHER && s->nkid && s->hasxf) {      /* two versions of a thing: both stand where it now is */
                const char *p = s->raw.s, *e = p + s->raw.n;
                char was[2][60];
                snprintf(was[0], sizeof was[0], "<a:off x=\"%d\" y=\"%d\"/>", s->kid[0].x, s->kid[0].y); snprintf(was[1], sizeof was[1], "<a:ext cx=\"%d\" cy=\"%d\"/>", s->kid[0].w, s->kid[0].h);
                for (; p < e; p++) for (int i = 0; i < 2; i++) {
                    int n = (int)strlen(was[i]);
                    if (*p != '<' || e - p < n || memcmp(p, was[i], (size_t)n)) continue;
                    raw_t r = { p, n };
                    if (i) sb_printf(cut(q, r), "<a:ext cx=\"%d\" cy=\"%d\"/>", s->w, s->h); else sb_printf(cut(q, r), "<a:off x=\"%d\" y=\"%d\"/>", s->x, s->y);
                    p += n - 1;
                    break;
                }
            }
        }
        if (s->dirty & D_LOOK && s->rfill.s) { fill_out(j, cut(q, s->rfill), &s->fill); pen_out(j, cut(q, s->rln), &s->pen, "ln"); }
    }
    if (s->dirty & D_LOOK && s->rpic.n) blip_out(j, cut(q, s->rpic), s);
    if (s->dirty & D_TEXT && s->rtx.s && !s->tb) { sb_t *o = cut(q, s->rtx); if (s->hastx) text_out(j, o, &s->tx, "p:txBody", s->home, 0); }
    if (s->tb && s->dirty & (D_TEXT | D_LOOK)) {
        if (s->tb->changed || s->dirty & D_LOOK) {
            const char *a = strstr(s->raw.s, "<a:tbl>"), *e = a ? strstr(a, "</a:tbl>") : 0;
            if (e && e < s->raw.s + s->raw.n) { raw_t r = { a, (int)(e + 8 - a) }; table_out(j, cut(q, r), s); }
        } else for (int i = 0; i < s->tb->nc * s->tb->nr; i++) if (s->tb->c[i].rtx.n) text_out(j, cut(q, s->tb->c[i].rtx), &s->tb->c[i].tx, "a:txBody", s->home, 1);
    }
    if (s->kind == S_GROUP) for (int i = 0; i < s->nkid; i++) cuts_of(j, &s->kid[i], q);
}
static void shape_out(job_t *j, sb_t *o, const shape_t *s)
{
    if (s->raw.n && !(s->dirty & D_NEW)) {
        cuts_t q = { 0 };
        const char *p = s->raw.s, *e = p + s->raw.n;
        cuts_of(j, s, &q);
        if (q.n) qsort(q.c, (size_t)q.n, sizeof *q.c, by_place);
        for (int i = 0; i < q.n; i++) {
            if (q.c[i].at >= p && q.c[i].at + q.c[i].n <= e) { raw_out(j, o, p, (int)(q.c[i].at - p), s->home); sb_add(o, q.c[i].t.p, q.c[i].t.n); p = q.c[i].at + q.c[i].n; }
            j->bad |= q.c[i].t.bad;
            sb_free(&q.c[i].t);
        }
        raw_out(j, o, p, (int)(e - p), s->home);
        free(q.c);
        return;
    }
    static const char *const nvn[] = { "nvSpPr", "nvCxnSpPr", "nvPicPr", "nvGrpSpPr", "nvGraphicFramePr" }, *const tag[] = { "sp", "cxnSp", "pic", "grpSp", "graphicFrame" };
    static const char *const cnv[] = { "<p:cNvSpPr", "<p:cNvCxnSpPr/>", "<p:cNvPicPr><a:picLocks noChangeAspect=\"1\"/></p:cNvPicPr>", "<p:cNvGrpSpPr/>", "<p:cNvGraphicFramePr><a:graphicFrameLocks noGrp=\"1\"/></p:cNvGraphicFramePr>" };
    int k = s->kind;
    if (k > S_TABLE) return;
    sb_printf(o, "<p:%s><p:%s><p:cNvPr id=\"%d\" name=\"", tag[k], nvn[k], s->id);
    sb_xmls(o, s->name);
    sb_puts(o, "\"/>"); sb_puts(o, cnv[k]);
    if (k == S_SHAPE) sb_puts(o, s->ph ? "><a:spLocks noGrp=\"1\"/></p:cNvSpPr>" : s->hastx && !s->geom && !s->hasstyle ? " txBox=\"1\"/>" : "/>");
    sb_puts(o, "<p:nvPr>"); ph_out(o, s); sb_printf(o, "</p:nvPr></p:%s>", nvn[k]);
    if (k == S_PIC) blip_out(j, o, s);
    if (k == S_GROUP) { sb_puts(o, "<p:grpSpPr>"); xfrm_out(o, s, "a:xfrm"); sb_puts(o, "</p:grpSpPr>"); for (int i = 0; i < s->nkid; i++) shape_out(j, o, &s->kid[i]); }
    else if (k == S_TABLE) { xfrm_out(o, s, "p:xfrm"); sb_puts(o, "<a:graphic><a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/table\">"); if (s->tb) table_out(j, o, s); sb_puts(o, "</a:graphicData></a:graphic>"); }
    else { sb_puts(o, "<p:spPr>"); sppr_out(j, o, s); sb_puts(o, "</p:spPr>"); }
    if (k < S_GROUP && s->hasstyle) {
        sb_printf(o, "<p:style><a:lnRef idx=\"%d\">", s->sline); col_out(o, &s->csline);
        sb_printf(o, "</a:lnRef><a:fillRef idx=\"%d\">", s->sfill); col_out(o, &s->csfill);
        sb_puts(o, "</a:fillRef><a:effectRef idx=\"0\"><a:schemeClr val=\"accent1\"/></a:effectRef><a:fontRef idx=\"minor\">"); if (s->csfont.kind) col_out(o, &s->csfont);
        sb_puts(o, "</a:fontRef></p:style>");
    }
    if (k == S_SHAPE && (s->hastx || s->ph)) text_out(j, o, &s->tx, "p:txBody", s->home, 0);
    sb_printf(o, "</p:%s>", tag[k]);
}

/* ── a slide ── */
static void show_attr(sb_t *o, int hidden)                /* show="0" in <p:sld ...> */
{
    char *r = o->p ? strstr(o->p, "<p:sld ") : 0, *e = r ? strchr(r, '>') : 0;
    if (!e) return;
    char *a = strstr(r, " show=\"");
    if (a && a < e) { char *z = strchr(a + 7, '"'); if (z) { memmove(a, z + 1, (size_t)(o->p + o->n - z)); o->n -= (size_t)(z + 1 - a); } }
    if (!hidden) return;
    size_t at = (size_t)(r + 6 - o->p), m = strlen(" show=\"0\"");
    sb_puts(o, " show=\"0\"");
    memmove(o->p + at + m, o->p + at, o->n - m - at);
    memcpy(o->p + at, " show=\"0\"", m);
}
static void prefixes(sb_t *o)                             /* a shape from another slide may use a prefix this one never said */
{
    static const char *const ns[][2] = { { "mc", "http://schemas.openxmlformats.org/markup-compatibility/2006" }, { "p14", "http://schemas.microsoft.com/office/powerpoint/2010/main" }, { "a14", "http://schemas.microsoft.com/office/drawing/2010/main" },
        { "p15", "http://schemas.microsoft.com/office/powerpoint/2012/main" }, { "a16", "http://schemas.microsoft.com/office/drawing/2014/main" }, { "v", "urn:schemas-microsoft-com:vml" } };
    char b[40], add[600];
    for (int i = 0; i < 6; i++) {
        snprintf(b, sizeof b, "xmlns:%s=", ns[i][0]);
        if (!o->p || strstr(o->p, b)) continue;
        snprintf(b, sizeof b, "<%s:", ns[i][0]);
        if (!strstr(o->p, b)) continue;
        char *r = strstr(o->p, "<p:sld ");
        if (!r) return;
        size_t at = (size_t)(r + 6 - o->p), m = (size_t)snprintf(add, sizeof add, " xmlns:%s=\"%s\"", ns[i][0], ns[i][1]);
        sb_puts(o, add);
        if (o->bad) return;
        memmove(o->p + at + m, o->p + at, o->n - m - at);
        memcpy(o->p + at, add, m);
    }
}
static void trans_out(sb_t *o, int t)
{
    static const char *const n[] = { "", "<p:fade/>", "<p:push dir=\"l\"/>", "<p:wipe dir=\"l\"/>", "<p:cover dir=\"l\"/>" };
    if (t > TR_NONE && t < TR_OTHER) sb_printf(o, "<p:transition spd=\"med\">%s</p:transition>", n[t]);
}
static void slide_out(job_t *j, sb_t *o, const slide_t *s)
{
    if (!s->dirty) { sb_add(o, s->whole.s, (size_t)s->whole.n); return; }
    if (s->head.n) { sb_add(o, s->head.s, (size_t)s->head.n); show_attr(o, s->hidden); }
    else sb_printf(o, XML "<p:sld " NS "%s><p:cSld>", s->hidden ? " show=\"0\"" : "");
    if (s->dirty & 4) {
        if (s->bg.kind) { sb_puts(o, "<p:bg><p:bgPr>"); fill_out(j, o, &s->bg); sb_puts(o, "<a:effectLst/></p:bgPr></p:bg>"); }
    } else sb_add(o, s->rbg.s, (size_t)s->rbg.n);
    if (s->head.n) sb_add(o, s->mid.s, (size_t)s->mid.n);
    else sb_puts(o, "<p:spTree><p:nvGrpSpPr><p:cNvPr id=\"1\" name=\"\"/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr><p:grpSpPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"0\" cy=\"0\"/><a:chOff x=\"0\" y=\"0\"/><a:chExt cx=\"0\" cy=\"0\"/></a:xfrm></p:grpSpPr>");
    for (int i = 0; i < s->n; i++) shape_out(j, o, &s->s[i]);
    if (s->head.n) sb_add(o, s->tail.s, (size_t)s->tail.n); else sb_puts(o, "</p:spTree></p:cSld>");
    if (s->map.n) sb_add(o, s->map.s, (size_t)s->map.n); else sb_puts(o, "<p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr>");
    if (s->dirty & 8) trans_out(o, s->trans); else sb_add(o, s->rtrans.s, (size_t)s->rtrans.n);
    if (!(s->dirty & 2)) sb_add(o, s->rtiming.s, (size_t)s->rtiming.n);
    if (s->end.n) sb_add(o, s->end.s, (size_t)s->end.n); else sb_puts(o, "</p:sld>");
    prefixes(o);
}

/* ── notes ── */
static void note_text(sb_t *o, const char *t)
{
    sb_puts(o, "<a:p>");
    for (const char *p = t ? t : ""; *p;) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        if (n) { sb_puts(o, "<a:r><a:rPr lang=\"en-US\" dirty=\"0\"/><a:t>"); for (const char *q = p; q < p + n;) sb_xml(o, utf8_next(&q, p + n)); sb_puts(o, "</a:t></a:r>"); }
        if (!e) break;
        sb_puts(o, "</a:p><a:p>");
        p = e + 1;
    }
    sb_puts(o, "</a:p>");
}
#define TREE "<p:cSld>%s<p:spTree><p:nvGrpSpPr><p:cNvPr id=\"1\" name=\"\"/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr><p:grpSpPr/>"
static const char *notes_master(deck_t *d, job_t *pres)   /* its part; one is made if there is none */
{
    for (int i = 0; i < pres->n; i++) if (!strcmp(pres->r[i].type, "notesMaster")) return pres->r[i].target;
    static const char part[] = "ppt/notesMasters/notesMaster1.xml", th[] = "ppt/theme/themeNotes.xml";
    sb_t o = { 0 };
    size_t n;
    char *t = zip_get(&d->z, d->nt ? d->t[0].part : "", &n);
    if (!t) return 0;
    zip_put(&d->z, th, t, n);
    free(t);
    sb_printf(&o, XML "<p:notesMaster " NS ">" TREE, "<p:bg><p:bgRef idx=\"1001\"><a:schemeClr val=\"bg1\"/></p:bgRef></p:bg>");
    sb_puts(&o, "<p:sp><p:nvSpPr><p:cNvPr id=\"2\" name=\"Slide Image Placeholder 1\"/><p:cNvSpPr><a:spLocks noGrp=\"1\" noRot=\"1\" noChangeAspect=\"1\"/></p:cNvSpPr><p:nvPr><p:ph type=\"sldImg\" idx=\"2\"/></p:nvPr></p:nvSpPr><p:spPr><a:xfrm><a:off x=\"685800\" y=\"1143000\"/><a:ext cx=\"5486400\" cy=\"3086100\"/></a:xfrm><a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom><a:noFill/><a:ln w=\"12700\"><a:solidFill><a:prstClr val=\"black\"/></a:solidFill></a:ln></p:spPr></p:sp>"
                 "<p:sp><p:nvSpPr><p:cNvPr id=\"3\" name=\"Notes Placeholder 2\"/><p:cNvSpPr><a:spLocks noGrp=\"1\"/></p:cNvSpPr><p:nvPr><p:ph type=\"body\" sz=\"quarter\" idx=\"3\"/></p:nvPr></p:nvSpPr><p:spPr><a:xfrm><a:off x=\"685800\" y=\"4400550\"/><a:ext cx=\"5486400\" cy=\"3600450\"/></a:xfrm><a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></p:spPr><p:txBody><a:bodyPr/><a:lstStyle/><a:p><a:r><a:rPr lang=\"en-US\"/><a:t>Notes</a:t></a:r></a:p></p:txBody></p:sp></p:spTree></p:cSld>"
                 "<p:clrMap bg1=\"lt1\" tx1=\"dk1\" bg2=\"lt2\" tx2=\"dk2\" accent1=\"accent1\" accent2=\"accent2\" accent3=\"accent3\" accent4=\"accent4\" accent5=\"accent5\" accent6=\"accent6\" hlink=\"hlink\" folHlink=\"folHlink\"/><p:notesStyle><a:lvl1pPr><a:defRPr sz=\"1200\"/></a:lvl1pPr></p:notesStyle></p:notesMaster>");
    zip_put(&d->z, part, o.p, o.n);
    sb_free(&o);
    job_t j = { d, -1, 0, 0, 0, 0 };
    rel_add(&j, "theme", 0, th, 0);
    rels_write(d, part, j.r, j.n);
    free(j.r);
    rel_add(pres, "notesMaster", 0, part, 0);
    return part;
}
static void notes_out(deck_t *d, job_t *pres, slide_t *s, const char *from)       /* from: the notes part it had, or "" */
{
    sb_t o = { 0 };
    size_t n;
    char *old = from[0] ? zip_get(&d->z, from, &n) : 0;
    const char *m = notes_master(d, pres);
    xdoc_t x;
    int done = 0;
    if (!m) { s->npart[0] = 0; free(old); return; }
    if (old && xml_parse(&x, old, n)) {
        for (const xn_t *k = xml_kid(xml_kid(xml_kid(x.root, "p:cSld"), "p:spTree"), "p:sp"); k; k = xml_next(k, "p:sp")) {
            const xn_t *p = xml_kid(xml_kid(xml_kid(k, "p:nvSpPr"), "p:nvPr"), "p:ph"), *b = xml_kid(k, "p:txBody"), *a = xml_kid(b, "a:p"), *z = a;
            char ty[16];
            if (!p || !a || !xml_attr(p, "type", ty, sizeof ty) || strcmp(ty, "body")) continue;
            for (const xn_t *q = a; q; q = xml_next(q, "a:p")) z = q;
            sb_add(&o, old, (size_t)(a->s - old)); note_text(&o, s->notes); sb_puts(&o, z->e);
            done = 1;
            break;
        }
        xml_free(&x);
    }
    free(old);
    if (!done) {
        sb_printf(&o, XML "<p:notes " NS ">" TREE, "");
        sb_puts(&o, "<p:sp><p:nvSpPr><p:cNvPr id=\"2\" name=\"Slide Image Placeholder 1\"/><p:cNvSpPr><a:spLocks noGrp=\"1\" noRot=\"1\" noChangeAspect=\"1\"/></p:cNvSpPr><p:nvPr><p:ph type=\"sldImg\"/></p:nvPr></p:nvSpPr><p:spPr/></p:sp>"
                    "<p:sp><p:nvSpPr><p:cNvPr id=\"3\" name=\"Notes Placeholder 2\"/><p:cNvSpPr><a:spLocks noGrp=\"1\"/></p:cNvSpPr><p:nvPr><p:ph type=\"body\" idx=\"1\"/></p:nvPr></p:nvSpPr><p:spPr/><p:txBody><a:bodyPr/><a:lstStyle/>");
        note_text(&o, s->notes);
        sb_puts(&o, "</p:txBody></p:sp></p:spTree></p:cSld><p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr></p:notes>");
    }
    zip_put(&d->z, s->npart, o.p, o.n);
    sb_free(&o);
    job_t j = { d, -1, 0, 0, 0, 0 };
    rel_add(&j, "notesMaster", 0, m, 0); rel_add(&j, "slide", 0, s->part, 0);
    rels_write(d, s->npart, j.r, j.n);
    free(j.r);
}

/* ── the whole file ── */
static int num_in(const char *s) { while (*s && (*s < '0' || *s > '9')) s++; return atoi(s); }
static void new_part(deck_t *d, char *o, size_t cap, const char *fmt)              /* a name no part has, and no slide had */
{
    for (int i = 1;; i++) {
        snprintf(o, cap, fmt, i);
        if (zip_find(&d->z, o) < 0) return;
    }
}
/* every part that can be reached from the outside; the others stay out of the file */
static void reach(deck_t *d, uint8_t *seen, const char *part)
{
    char name[140];
    size_t n;
    const char *b = strrchr(part, '/');
    int k = b ? (int)(b - part) + 1 : 0;
    snprintf(name, sizeof name, "%.*s_rels/%s.rels", k, part, part + k);
    int at = zip_find(&d->z, name);
    if (at < 0 || seen[at]) return;
    seen[at] = 1;
    char *t = zip_get(&d->z, name, &n);
    xdoc_t x;
    if (t && xml_parse(&x, t, n)) {
        for (const xn_t *r = xml_kid(x.root, "Relationship"); r; r = xml_next(r, "Relationship")) {
            char v[400], to[400];
            if (xml_attr(r, "TargetMode", v, sizeof v) && !strcmp(v, "External")) continue;
            if (!xml_attr(r, "Target", v, sizeof v)) continue;
            rel_path(part, v, to, sizeof to);
            int i = zip_find(&d->z, to);
            if (i < 0) continue;
            if (!seen[i]) { seen[i] = 1; reach(d, seen, d->z.e[i].name); }
        }
        xml_free(&x);
    }
    free(t);
}
static void types_out(deck_t *d, const uint8_t *seen)
{
    static const struct { const char *pre, *type; } known[] = { { "ppt/slides/slide", CT "presentationml.slide+xml" }, { "ppt/notesSlides/", CT "presentationml.notesSlide+xml" }, { "ppt/notesMasters/", CT "presentationml.notesMaster+xml" }, { "ppt/theme/theme", CT "theme+xml" } };
    static const char *const def[][2] = { { "png", "image/png" }, { "jpeg", "image/jpeg" }, { "jpg", "image/jpeg" }, { "gif", "image/gif" }, { "bmp", "image/bmp" } };
    size_t n;
    char *t = zip_get(&d->z, "[Content_Types].xml", &n), v[300], ty[200];
    xdoc_t x;
    sb_t o = { 0 };
    if (!t || !xml_parse(&x, t, n)) { free(t); return; }
    uint8_t *said = calloc((size_t)d->z.n + 1, 1);
    int have = 0;
    if (!said) { xml_free(&x); free(t); return; }
    sb_add(&o, t, (size_t)(x.root->open_end - t));
    for (const xn_t *k = xml_kid(x.root, "Default"); k; k = xml_next(k, "Default")) {
        xml_attr(k, "Extension", v, sizeof v);
        for (int i = 0; i < 5; i++) if (!strcasecmp(v, def[i][0])) have |= 1 << i;
        xml_raw(k, &o);
    }
    for (int i = 0; i < 5; i++) if (!(have >> i & 1)) sb_printf(&o, "<Default Extension=\"%s\" ContentType=\"%s\"/>", def[i][0], def[i][1]);
    for (const xn_t *k = xml_kid(x.root, "Override"); k; k = xml_next(k, "Override")) {
        xml_attr(k, "PartName", v, sizeof v);
        int i = zip_find(&d->z, v[0] == '/' ? v + 1 : v);
        if (i < 0 || !seen[i] || said[i]) continue;
        said[i] = 1;
        xml_attr(k, "ContentType", ty, sizeof ty);
        if (!strcmp(d->z.e[i].name, "ppt/presentation.xml")) strcpy(ty, CT "presentationml.presentation.main+xml");       /* also after a slide show or a template */
        sb_puts(&o, "<Override PartName=\""); sb_xmls(&o, v); sb_printf(&o, "\" ContentType=\"%s\"/>", ty);
    }
    for (int i = 0; i < d->z.n; i++) {
        const char *e = d->z.e[i].name;
        if (!seen[i] || said[i] || strstr(e, "/_rels/")) continue;
        for (int k = 0; k < 4; k++) if (!strncmp(e, known[k].pre, strlen(known[k].pre))) { sb_printf(&o, "<Override PartName=\"/%s\" ContentType=\"%s\"/>", e, known[k].type); break; }
    }
    sb_puts(&o, "</Types>");
    xml_free(&x); free(t); free(said);
    zip_put(&d->z, "[Content_Types].xml", o.p, o.n);
    sb_free(&o);
}
static int keeps(const char *type)                        /* a relationship that no r:id in the slide needs to name */
{
    static const char *const by_id[] = { "image", "hyperlink", "chart", "media", "video", "audio", "oleObject", "package", "slide" };
    for (int i = 0; i < 9; i++) if (!strcmp(type, by_id[i])) return 0;
    return strncmp(type, "diagram", 7) != 0;
}
int pptx_write(deck_t *d, sb_t *out)
{
    size_t n;
    int bad = 0, sid = 256;
    job_t pres = { d, home_read(d, "ppt/presentation.xml"), 0, 0, 0, 0 };
    char *t = zip_get(&d->z, "ppt/presentation.xml", &n);
    xdoc_t x;
    if (!t || pres.home < 0) { free(t); return 0; }
    if (!xml_parse(&x, t, n)) { free(t); return 0; }
    /* names and numbers for the slides that have none, or one that another has */
    for (int i = 0; i < d->n; i++) if (d->s[i]->sid > sid) sid = d->s[i]->sid;
    for (int i = 0; i < d->n; i++) {
        slide_t *s = d->s[i];
        int again = !s->part[0], again_n = 0;
        for (int k = 0; k < i; k++) { again |= !strcmp(d->s[k]->part, s->part); if (s->npart[0] && !strcmp(d->s[k]->npart, s->npart)) again_n = 1; if (s->sid && d->s[k]->sid == s->sid) s->sid = 0; }
        if (again) { new_part(d, s->part, sizeof s->part, "ppt/slides/slide%d.xml"); s->sid = 0; zip_put(&d->z, s->part, "", 0); }
        if (s->sid < 256) s->sid = ++sid;
        if (again_n || (again && s->npart[0])) { char was[64]; strlcpy(was, s->npart, sizeof was); new_part(d, s->npart, sizeof s->npart, "ppt/notesSlides/notesSlide%d.xml"); zip_put(&d->z, s->npart, "", 0);
            size_t m; char *q = zip_get(&d->z, was, &m); if (q) zip_put(&d->z, s->npart, q, m); free(q); s->notesdirty = 1; }
        if (!s->npart[0] && s->notes && s->notes[0]) { new_part(d, s->npart, sizeof s->npart, "ppt/notesSlides/notesSlide%d.xml"); zip_put(&d->z, s->npart, "", 0); s->notesdirty = 1; }
    }
    if (d->home[pres.home].n) {
        pres.cap = d->home[pres.home].n + d->n + 8;
        if (!(pres.r = malloc(sizeof(rel_t) * (size_t)pres.cap))) { free(t); xml_free(&x); return 0; }
        for (int i = 0; i < d->home[pres.home].n; i++) {   /* its own, without slides that are gone */
            const rel_t *r = &d->home[pres.home].r[i];
            int keep = strcmp(r->type, "slide") != 0;
            for (int k = 0; k < d->n && !keep; k++) keep = !strcmp(d->s[k]->part, r->target);
            if (keep) pres.r[pres.n++] = *r;
        }
    }
    /* the slides */
    for (int i = 0; i < d->n && !bad; i++) {
        slide_t *s = d->s[i];
        job_t j = { d, s->home, 0, 0, 0, 0 };
        if (s->home >= 0) {
            const home_t *h = &d->home[s->home];
            if ((j.r = malloc(sizeof(rel_t) * (size_t)(h->n + 8)))) j.cap = h->n + 8; else { bad = 1; break; }
            for (int k = 0; k < h->n; k++) if (strcmp(h->r[k].type, "slideLayout") && strcmp(h->r[k].type, "notesSlide")) {
                rel_t *r = &j.r[j.n++];
                *r = h->r[k];
                if (!strcmp(r->type, "slide")) { int there = 0; for (int q = 0; q < d->n; q++) there |= !strcmp(d->s[q]->part, r->target); if (!there) r->target = s->part; }      /* a link to a slide that is gone */
            }
        }
        sb_t o = { 0 };
        slide_out(&j, &o, s);
        int m = 0;
        for (int k = 0; k < j.n; k++) {                   /* what nothing names any more goes */
            char q[30];
            snprintf(q, sizeof q, "\"%s\"", j.r[k].id);
            if (!s->dirty || keeps(j.r[k].type) || (o.p && strstr(o.p, q))) j.r[m++] = j.r[k];
        }
        j.n = m;
        rel_add(&j, "slideLayout", 0, d->l[s->layout].part, 0);
        if (s->npart[0]) rel_add(&j, "notesSlide", 0, s->npart, 0);
        bad |= o.bad | j.bad | !zip_put(&d->z, s->part, o.p, o.n);
        rels_write(d, s->part, j.r, j.n);
        sb_free(&o); free(j.r);
        if (s->notesdirty && s->npart[0]) notes_out(d, &pres, s, s->npart);
        rel_add(&pres, "slide", 0, s->part, 0);
    }
    /* the list of them */
    sb_t o = { 0 };
    const xn_t *l = xml_kid(x.root, "p:sldIdLst"), *nm = xml_kid(x.root, "p:notesMasterIdLst"), *ex = xml_kid(x.root, "p:extLst"), *cs = xml_kid(x.root, "p:custShowLst"), *mm = xml_kid(x.root, "p:sldMasterIdLst");
    const char *p = t;
    const char *nmid = 0;
    for (int i = 0; i < pres.n; i++) if (!strcmp(pres.r[i].type, "notesMaster")) nmid = pres.r[i].id;
    if (mm) { sb_add(&o, p, (size_t)(mm->e - p)); p = mm->e; if (!nm && nmid) sb_printf(&o, "<p:notesMasterIdLst><p:notesMasterId r:id=\"%s\"/></p:notesMasterIdLst>", nmid); }
    const xn_t *before = l ? l : xml_kid(x.root, "p:sldSz");
    if (before) { sb_add(&o, p, (size_t)(before->s - p)); p = l ? l->e : before->s; }
    sb_puts(&o, "<p:sldIdLst>");
    for (int i = 0; i < d->n; i++) sb_printf(&o, "<p:sldId id=\"%d\" r:id=\"%s\"/>", d->s[i]->sid, rel_add(&pres, "slide", 0, d->s[i]->part, 0));
    sb_puts(&o, "</p:sldIdLst>");
    if (cs) {                                             /* shows of some of the slides: only while all of those are there */
        int ok = 1;
        for (const char *q = cs->s; (q = strstr(q, "r:id=\"")) && q < cs->e; q += 6) { char id[24]; snprintf(id, sizeof id, "%.*s", (int)strcspn(q + 6, "\""), q + 6); int f = 0; for (int i = 0; i < pres.n; i++) f |= !strcmp(pres.r[i].id, id); ok &= f; }
        if (!ok) { sb_add(&o, p, (size_t)(cs->s - p)); p = cs->e; }
    }
    if (ex) for (const xn_t *k = ex->kid; k; k = k->next) {     /* sections: only while they name just these slides */
        const char *q = k->nname ? strstr(k->s, "<p14:sectionLst") : 0;
        if (!q || q >= k->e) continue;
        int c = 0, ok = 1;
        for (; (q = strstr(q, "<p14:sldId ")) && q < k->e; q += 5) { int id = num_in(strstr(q, "id=\"")), f = 0; for (int i = 0; i < d->n; i++) f |= d->s[i]->sid == id; ok &= f; c++; }
        if (ok && c == d->n) continue;
        sb_add(&o, p, (size_t)(k->s - p)); p = k->e;
    }
    sb_puts(&o, p);
    bad |= o.bad | !zip_put(&d->z, "ppt/presentation.xml", o.p, o.n);
    sb_free(&o);
    rels_write(d, "ppt/presentation.xml", pres.r, pres.n);
    bad |= pres.bad;
    free(pres.r); xml_free(&x); free(t);
    /* what is not used any more stays out, but only of the file: undo may bring it back */
    uint8_t *seen = calloc((size_t)d->z.n + 1, 1), *gone = malloc((size_t)d->z.n + 1);
    if (seen && gone && !bad) {
        int c = zip_find(&d->z, "[Content_Types].xml");
        if (c >= 0) seen[c] = 1;
        reach(d, seen, "");
        types_out(d, seen);
        for (int i = 0; i < d->z.n; i++) { gone[i] = (uint8_t)d->z.e[i].gone; if (!seen[i]) d->z.e[i].gone = 1; }
        bad = !zip_write(&d->z, out);
        for (int i = 0; i < d->z.n; i++) d->z.e[i].gone = gone[i];
    } else bad = 1;
    free(seen); free(gone);
    return !bad && !out->bad;
}

/* main.c -- Writer: the window, the keys and the files. */
#include "doc.h"
#include "ui.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

HV_STACK(1024 * 1024);

static doc_t  *D;
static char    g_path[HV_PATH_MAX];                 /* "" until it is saved */
static int     g_zoom = 100, g_fit = 0;             /* percent */
static int64_t g_sy, g_sx;
static int     g_show = 1;                           /* scroll to the caret */
static uint32_t g_acted, g_kept;                     /* when a key came last; when a copy was kept */
static uint32_t g_kept_edits;
static int     g_find, g_focus[2], g_case;           /* the find bar */
static char    g_what[80], g_with[80], g_found[60];
static para_t **g_clip;                              /* what was copied here, with its looks */
static int     g_nclip;
static char   *g_cliptext;
static double  g_goal = -1;                          /* the column Up and Down keep to */

static const char *base_name(const char *p) { const char *b = strrchr(p, '/'); return b ? b + 1 : p; }
static int ends(const char *s, const char *e) { size_t a = strlen(s), b = strlen(e); return a >= b && !strcasecmp(s + a - b, e); }
static void clip_clear(void) { for (int i = 0; i < g_nclip; i++) para_free(g_clip[i]); free(g_clip); g_clip = 0; g_nclip = 0; free(g_cliptext); g_cliptext = 0; }

/* ── files ── */
static void kept_forget(void) { if (hv_file_size("recover.dat") >= 0) hv_delete("recover.dat"); if (hv_file_size("recover.txt") >= 0) hv_delete("recover.txt"); g_kept_edits = D ? D->edits : 0; }
static void show_doc(doc_t *d, const char *path)
{
    clip_clear();
    doc_free(D);
    D = d;
    if (path != g_path) strlcpy(g_path, path, sizeof g_path);
    g_sy = g_sx = 0; g_show = 1; g_next_fmt = -1; g_found[0] = 0; g_kept_edits = d->edits;
    if (d->lost) hv_toast("Some parts can't be shown. They stay in the file.");
}
static doc_t *fresh(void)
{
    doc_t *d = doc_new();
    doc_base(d);
    list_ins(&d->p, &d->n, &d->cap, 0, para_new(d, 0));
    return d;
}
static int save(int as)
{
    char p[HV_PATH_MAX];
    sb_t o = { 0 };
    strlcpy(p, g_path, sizeof p);
    if (as || !p[0]) {
        if (!p[0]) strcpy(p, "Document.docx");
        else if (ends(p, ".txt") || ends(p, ".md")) { char *e = strrchr(p, '.'); strcpy(e, ".docx"); }
        if (!hv_pick_save("Save the document", "docx txt", p, sizeof p)) return 0;
    }
    int text = !ends(p, ".docx");
    if (text && (as || !g_path[0])) {
        static const char *const b[] = { "Save as text", "Cancel" };
        if (hv_dialog("Save as text", "A text file keeps the words, not the looks, pictures and tables.", b, 2) != 0) return 0;
    }
    int ok = 1;
    if (text) text_write(D, &o); else ok = docx_write(D, &o);
    if (!ok || o.bad) { sb_free(&o); hv_message("Not saved", "There is not enough memory. Close other apps and try again."); return 0; }
    ok = hv_path_write(p, o.p ? o.p : "", (uint32_t)o.n) == (int)o.n;
    sb_free(&o);
    if (!ok) { hv_message("Not saved", "The disk is full, or it can't be written to. Try another place."); return 0; }
    strcpy(g_path, p);
    D->changed = 0;
    kept_forget();
    hv_toast("Saved");
    return 1;
}
static int may_leave(void)                               /* 0: stay, there is something to save */
{
    static const char *const b[] = { "Save", "Don't save", "Cancel" };
    char m[HV_PATH_MAX + 60];
    if (!D->changed) return 1;
    snprintf(m, sizeof m, "Save the changes in %.60s?", g_path[0] ? base_name(g_path) : "this document");
    int r = hv_dialog("Writer", m, b, 3);
    return r == 0 ? save(0) : r == 1;
}
static int open_path(const char *path)
{
    char why[120] = "";
    int n = hv_path_size(path);
    if (n < 0) { hv_message("Can't open it", "The file is not there any more."); return 0; }
    if (n > 200 << 20) { hv_message("Can't open it", "This file is too big for Writer."); return 0; }
    char *b = malloc((size_t)n + 1);
    if (!b) { hv_message("Can't open it", "There is not enough memory. Close other apps and try again."); return 0; }
    if (hv_path_read(path, b, (uint32_t)n) != n) { free(b); hv_message("Can't open it", "The file can't be read."); return 0; }
    b[n] = 0;
    doc_t *d;
    if (n > 3 && b[0] == 'P' && b[1] == 'K') d = docx_read((uint8_t *)b, (size_t)n, why, sizeof why);
    else if (ends(path, ".docx") && n) { d = 0; free(b); strcpy(why, "This is not a Word document, or it has a password."); }
    else { d = text_read(b, (size_t)n); free(b); }
    if (!d) { hv_message("Can't open it", why); return 0; }
    show_doc(d, path);
    kept_forget();
    return 1;
}
/* a copy in the app's own folder now and then, for when the power fails */
static void keep_copy(void)
{
    sb_t o = { 0 };
    if (docx_write(D, &o) && !o.bad && hv_write("recover.dat", o.p, (uint32_t)o.n) == (int)o.n) hv_write("recover.txt", g_path[0] ? g_path : "-", (uint32_t)strlen(g_path[0] ? g_path : "-"));
    sb_free(&o);
    g_kept = hv_ms(); g_kept_edits = D->edits;
}
static void take_kept(void)
{
    static const char *const b[] = { "Get it back", "Throw it away" };
    char why[120], path[HV_PATH_MAX] = "", m[300];
    int n = hv_file_size("recover.dat"), k = hv_read("recover.txt", path, sizeof path - 1);
    if (n < 100 || k < 1) return;
    path[k] = 0;
    int named = strcmp(path, "-") != 0;
    snprintf(m, sizeof m, "Writer stopped before %.60s was saved.", named ? base_name(path) : "a document");
    if (hv_dialog("Unsaved work", m, b, 2) == 1) { kept_forget(); return; }
    uint8_t *f = malloc((size_t)n);
    if (!f || hv_read("recover.dat", f, (uint32_t)n) != n) { free(f); return; }
    doc_t *d = docx_read(f, (size_t)n, why, sizeof why);
    if (!d) { hv_message("Unsaved work", "The copy is damaged."); kept_forget(); return; }
    show_doc(d, "");                                      /* the old place needs to be picked again */
    if (named) { strlcpy(g_path, base_name(path), sizeof g_path); g_path[0] = 0; }
    D->changed = 1;
}

/* ── what the buttons do ── */
static void f_bold(doc_t *d, cf_t *f, int v) { (void)d; f->bold = (uint8_t)v; }
static void f_italic(doc_t *d, cf_t *f, int v) { (void)d; f->italic = (uint8_t)v; }
static void f_under(doc_t *d, cf_t *f, int v) { (void)d; f->under = (uint8_t)v; }
static void f_strike(doc_t *d, cf_t *f, int v) { (void)d; f->strike = (uint8_t)v; }
static void f_vert(doc_t *d, cf_t *f, int v) { (void)d; f->vert = (uint8_t)v; }
static void f_color(doc_t *d, cf_t *f, int v) { (void)d; f->color = (uint32_t)v; }
static void f_mark(doc_t *d, cf_t *f, int v) { (void)d; f->mark = (uint32_t)v; }
static void f_font(doc_t *d, cf_t *f, int v) { (void)d; f->font = (int16_t)v; }
static void f_size(doc_t *d, cf_t *f, int v) { (void)d; f->size = (int16_t)v; }
static const int SIZES[] = { 8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 28, 36, 48, 72 };
#define NSIZES 14
static void f_step(doc_t *d, cf_t *f, int v)
{
    (void)d;
    int s = f->size, i = 0;
    if (v > 0) { while (i < NSIZES && SIZES[i] * 2 <= s) i++; f->size = (int16_t)(i < NSIZES ? SIZES[i] * 2 : s + 20); }
    else { i = NSIZES - 1; while (i >= 0 && SIZES[i] * 2 >= s) i--; f->size = (int16_t)(i >= 0 ? SIZES[i] * 2 : s > 4 ? s - 2 : s); }
    if (f->size > 800) f->size = 800;
}
static void f_plain(doc_t *d, cf_t *f, int v)
{
    (void)v;
    const cf_t *s = &d->st[d->p[d->c.p]->pf.style].cf;
    int16_t w = f->wrap, rs = f->wrap ? f->rstyle : 0;
    *f = *s; f->wrap = w; f->rstyle = rs; f->extra = 0;
}
static void p_align(doc_t *d, para_t *p, int v) { (void)d; p->pf.align = (uint8_t)v; }
static void p_line(doc_t *d, para_t *p, int v) { (void)d; p->pf.line = v; p->pf.lrule = 0; }
static void p_after(doc_t *d, para_t *p, int v) { (void)d; p->pf.after = v; p->pf.tight = 0; }
static void p_before(doc_t *d, para_t *p, int v) { (void)d; p->pf.before = v; }
static const absnum_t *list_of(doc_t *d, int id) { for (int i = 0; i < d->nnu; i++) if (d->nu[i].id == id) return &d->ab[d->nu[i].abs]; return 0; }
static int list_kind(doc_t *d, const para_t *p) { const absnum_t *a = p->pf.num ? list_of(d, p->pf.num) : 0; return !a ? 0 : a->l[p->pf.lvl].bullet ? 2 : 1; }    /* 1 numbers, 2 bullets */
static void p_indent(doc_t *d, para_t *p, int v)
{
    const absnum_t *a = p->pf.num ? list_of(d, p->pf.num) : 0;
    if (a) {
        int l = p->pf.lvl + v;
        if (l < 0 || l > 8) return;
        if (!a->l[l].fmt[0]) return;
        p->pf.lvl = (uint8_t)l; p->pf.left = a->l[l].left; p->pf.first = a->l[l].first;
        return;
    }
    p->pf.left += v * d->deftab;
    if (p->pf.left < 0) p->pf.left = 0;
    if (p->pf.left > d->pw - d->ml - d->mr - 1000) p->pf.left -= d->deftab;
}
static int g_num;
static void p_list(doc_t *d, para_t *p, int on)
{
    if (on) {
        const absnum_t *a = list_of(d, g_num);
        int normal = d->st[p->pf.style].dflt, s = d_style_named(d, "List Paragraph");
        if (normal && s >= 0) to_style(d, p, s);
        p->pf.num = (int16_t)g_num;
        if (a) { p->pf.left = a->l[p->pf.lvl].left; p->pf.first = a->l[p->pf.lvl].first; }
    } else {
        p->pf.num = 0; p->pf.lvl = 0; p->pf.left = 0; p->pf.first = 0;
        if (!strcasecmp(d->st[p->pf.style].name, "List Paragraph")) for (int i = 0; i < d->nst; i++) if (d->st[i].dflt && !d->st[i].kind) { to_style(d, p, i); break; }
    }
}
static void do_list(int kind)
{
    pos_t a, b;
    int all = 1;
    sel_get(D, &a, &b);
    for (int k = a.p; k <= b.p; k++) if (list_kind(D, D->p[k]) != kind) all = 0;
    if (!all) {                                          /* it goes on with the list above, or begins one */
        g_num = a.p > 0 && !D->p[a.p]->tbl && list_kind(D, D->p[a.p - 1]) == kind ? D->p[a.p - 1]->pf.num : d_newnum(D, kind == 2);
    }
    set_paras(D, p_list, !all);
}
static void type_utf32(const uint32_t *s, int n, int typing)
{
    ch_t *t = calloc((size_t)n + 1, sizeof *t);
    if (!t) return;
    for (int i = 0; i < n; i++) t[i].c = s[i];
    type_text(D, t, n, typing);
    free(t);
}
static void type_utf8(const char *s, size_t len)
{
    const char *p = s, *e = s + len;
    int utf = 1, n = 0;
    while (p < e) if (utf8_next(&p, e) == 0xFFFD) { utf = 0; break; }
    uint32_t *t = malloc((len + 1) * 4);
    if (!t) return;
    for (p = s; p < e;) {
        uint32_t c = utf ? utf8_next(&p, e) : (uint8_t)*p++;
        if (c == '\r') { if (p < e && *p == '\n') continue; c = '\n'; }
        if (c >= 32 || c == '\n' || c == '\t') t[n++] = c;
    }
    type_utf32(t, n, 0);
    free(t);
}
static void copy_sel(void)
{
    pos_t a, b;
    sb_t o = { 0 };
    if (!has_sel(D)) return;
    clip_clear();
    sel_get(D, &a, &b);
    sel_text(D, &o);
    if (!(g_clip = malloc(sizeof *g_clip * (size_t)(b.p - a.p + 1)))) return;
    for (int k = a.p; k <= b.p; k++) {
        para_t *q = para_copy(D->p[k]);
        if (k == b.p) para_del(q, b.i, q->n - b.i);
        if (k == a.p) para_del(q, 0, a.i);
        q->raw = 0;
        g_clip[g_nclip++] = q;
    }
    hv_copy(o.p ? o.p : "", (int)o.n);
    g_cliptext = o.p ? o.p : strdup("");
}
static void paste(void)
{
    enum { CAP = 65536 };
    char *b = malloc(CAP);
    if (!b) return;
    int n = hv_paste(b, CAP);
    if (n < 0) n = 0;
    if (g_clip && g_cliptext && (int)strlen(g_cliptext) >= n && !strncmp(g_cliptext, b, (size_t)n) && (n > 0 || !g_cliptext[0])) type_paras(D, g_clip, g_nclip);
    else if (n > 0) type_utf8(b, (size_t)n);
    free(b);
}
static void insert_obj(int o)
{
    ch_t t = { OBJ, 0, (uint16_t)o };
    if (o >= 0) type_text(D, &t, 1, 0);
}
static void insert_picture(void)
{
    char p[HV_PATH_MAX] = "";
    if (!hv_pick_open("Insert a picture", "png jpg jpeg gif bmp", p, sizeof p)) return;
    int n = hv_path_size(p);
    uint8_t *b = n > 0 && n < 60 << 20 ? malloc((size_t)n) : 0;
    if (!b || hv_path_read(p, b, (uint32_t)n) != n) { free(b); hv_message("Picture", "The picture can't be read."); return; }
    int o = add_image(D, b, (size_t)n);
    if (o < 0) { hv_message("Picture", "Writer doesn't know this kind of picture. Use PNG or JPEG."); return; }
    insert_obj(o);
}
static void page_break(void)
{
    uint32_t t[2] = { BRK_P, '\n' };
    if (D->p[D->c.p]->tbl) { hv_message("Page break", "A page can't end inside a table."); return; }
    type_utf32(t, 2, 0);
}
static void page_setup(void)
{
    static const char *const paper[] = { "A4", "Letter", "A5" }, *const way[] = { "Upright", "Sideways" }, *const marg[] = { "Normal (2.5 cm)", "Narrow (1.3 cm)", "Wide (5 cm left and right)", "As it is now" };
    static const int size[3][2] = { { 11906, 16838 }, { 12240, 15840 }, { 8391, 11906 } };
    int s = 0, w = D->pw > D->ph, m = 3, lo = w ? D->ph : D->pw;
    for (int i = 0; i < 3; i++) if (abs(size[i][0] - lo) < 100) s = i;
    ui_field_t f[3] = { { "Paper", 0, 0, 0, paper, 3, &s }, { "Direction", 0, 0, 0, way, 2, &w }, { "Margins", 0, 0, 0, marg, 4, &m } };
    if (!ui_form("Page setup", 0, f, 3, "OK")) return;
    D->pw = size[s][w]; D->ph = size[s][!w];
    if (m < 3) { static const int mm[3] = { 1417, 720, 1417 }; D->mt = D->mb = mm[m]; D->ml = D->mr = m == 2 ? 2835 : mm[m]; if (D->mhead > D->mt / 2) D->mhead = D->mfoot = D->mt / 2; }
    D->laid = 0; D->changed = 1; D->edits++;
}
/* the text of a header or footer, when that is all it is; 0 when it holds more */
static int hf_text(int k, char *b, int cap, int *page)
{
    int n = 0;
    *page = 0; b[0] = 0;
    for (int i = 0; i < D->nhf[k]; i++) {
        para_t *p = D->hf[k][i];
        if (p->tbl || p->raw) return 0;
        for (int j = 0; j < p->n; j++) {
            uint32_t c = p->t[j].c;
            if (c == OBJ) { int o = D->ob[p->t[j].o].kind; if (o == O_PAGE || o == O_PAGES) *page |= o == O_PAGE ? 1 : 2; else if (o != O_HIDE) return 0; continue; }
            if (c == '\t') c = ' ';
            if (n + 1 < cap && c >= 32 && (c != ' ' || n)) b[n++] = latin1(c);
        }
        if (i + 1 < D->nhf[k] && n && n + 1 < cap) b[n++] = ' ';
    }
    while (n && b[n - 1] == ' ') n--;
    b[n] = 0;
    if (*page == 3 && n >= 2 && !strcmp(b + n - 2, " /")) { n -= 2; b[n] = 0; }
    else if (*page == 3 && !strcmp(b, "/")) b[0] = 0;
    return 1;
}
static void hf_make(int k, const char *t, int page)
{
    for (int i = 0; i < D->nhf[k]; i++) para_free(D->hf[k][i]);
    free(D->hf[k]);
    D->hf[k] = 0; D->nhf[k] = 0; D->hfnew[k] = 1;
    int cap = 0;
    para_t *p = para_new(D, 0);
    p->pf.after = 0; p->pf.line = 240;
    for (const char *s = t; *s; s++) { ch_t c = { (uint8_t)*s, p->endf, 0 }; para_ins(p, p->n, &c, 1); }
    if (page) {
        obj_t o; memset(&o, 0, sizeof o);
        o.img = -1; o.kind = O_PAGE;
        ch_t c = { '\t', p->endf, 0 }, sp = { ' ', p->endf, 0 }, sl = { '/', p->endf, 0 };
        if (t[0]) { tabs_t tb; memset(&tb, 0, sizeof tb); tb.n = 1; tb.t[0].pos = D->pw - D->ml - D->mr; tb.t[0].kind = 2; p->pf.tabs = (int16_t)d_tabs(D, &tb); para_ins(p, p->n, &c, 1); }
        else p->pf.align = 1;
        c.c = OBJ; c.o = (uint16_t)d_obj(D, &o); para_ins(p, p->n, &c, 1);
        if (page == 2) { para_ins(p, p->n, &sp, 1); para_ins(p, p->n, &sl, 1); para_ins(p, p->n, &sp, 1); o.kind = O_PAGES; c.o = (uint16_t)d_obj(D, &o); para_ins(p, p->n, &c, 1); }
    }
    list_ins(&D->hf[k], &D->nhf[k], &cap, 0, p);
}
static void header_footer(void)
{
    static const char *const num[] = { "None", "1", "1 / 5" };
    char h[120], f[120];
    int hp, fp, own = hf_text(0, h, sizeof h, &hp) & hf_text(1, f, sizeof f, &fp), n = fp == 3 ? 2 : fp ? 1 : 0;
    ui_field_t q[3] = { { "Header", h, sizeof h, 0, 0, 0, 0 }, { "Footer", f, sizeof f, 0, 0, 0, 0 }, { "Page number", 0, 0, 0, num, 3, &n } };
    if (!ui_form("Header and footer", own ? "The same on every page." : "This document has its own. What you fill in here replaces it.", q, 3, "OK")) return;
    if (h[0] || D->nhf[0]) hf_make(0, h, 0);
    if (f[0] || n || D->nhf[1]) hf_make(1, f, n);
    D->laid = 0; D->changed = 1; D->edits++;
}
static void export_pdf(void)
{
    char p[HV_PATH_MAX], name[80];
    sb_t o = { 0 };
    strlcpy(p, g_path[0] ? g_path : "Document", sizeof p - 4);
    char *e = strrchr(p, '.');
    if (e && !strchr(e, '/')) *e = 0;
    strcat(p, ".pdf");
    if (!hv_pick_save("Export as PDF", "pdf", p, sizeof p)) return;
    strlcpy(name, base_name(p), sizeof name);
    if ((e = strrchr(name, '.'))) *e = 0;
    doc_pdf(D, &o, name);
    if (!o.n || o.bad) hv_message("Not saved", "There is not enough memory. Close other apps and try again.");
    else if (hv_path_write(p, o.p, (uint32_t)o.n) != (int)o.n) hv_message("Not saved", "The disk is full, or it can't be written to. Try another place.");
    else hv_toast("The PDF is saved");
    sb_free(&o);
}
static void new_table(int x, int y)
{
    int c, r;
    if (D->p[D->c.p]->tbl) { hv_message("Table", "A table inside a table can't be made here."); return; }
    if (ui_grid(x, y, &c, &r)) tbl_insert(D, r, c);
}
static void insert_date(void)
{
    static const char *const M[] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
    hv_date t = hv_now();
    char b[60];
    snprintf(b, sizeof b, "%d %s %d", t.day, M[(t.month + 11) % 12], t.year);
    type_utf8(b, strlen(b));
}

/* ── finding ── */
static int what32(const char *s, uint32_t *o) { int n = 0; for (; *s && n < 80; s++) o[n++] = (uint8_t)*s; return n; }
static void find(int back)
{
    uint32_t w[80];
    int n = what32(g_what, w);
    if (!n) return;
    if (find_next(D, w, n, !g_case, back)) { g_found[0] = 0; g_show = 1; } else strcpy(g_found, "Not found");
}
static int matches(void)
{
    uint32_t w[80];
    pos_t a, b;
    int n = what32(g_what, w);
    sel_get(D, &a, &b);
    if (!n || a.p != b.p || b.i - a.i != n) return 0;
    for (int i = 0; i < n; i++) { uint32_t c = D->p[a.p]->t[a.i + i].c; if (c != w[i] && (g_case || to_lower(c) != to_lower(w[i]))) return 0; }
    return 1;
}
static void replace_one(void)
{
    uint32_t w[80];
    if (matches()) { int n = what32(g_with, w); if (n) type_utf32(w, n, 0); else sel_delete(D); }
    find(0);
}
static void replace_all(void)
{
    uint32_t w[80], v[80];
    int n = what32(g_what, w), m = what32(g_with, v), count = 0;
    if (!n) return;
    for (int pass = 0; pass < 2; pass++) {                /* first count, so nothing changes for nothing */
        if (pass) { if (!count) break; count = 0; edit_begin(D, 0, D->n); }
        for (int k = 0; k < D->n; k++) {
            para_t *p = D->p[k];
            for (int i = 0; i + n <= p->n;) {
                int j = 0;
                while (j < n && (p->t[i + j].c == w[j] || (!g_case && to_lower(p->t[i + j].c) == to_lower(w[j])))) j++;
                if (j < n) { i++; continue; }
                count++;
                if (pass) {
                    ch_t t[80];
                    for (int q = 0; q < m; q++) { t[q].c = v[q]; t[q].f = p->t[i].f; t[q].o = 0; }
                    para_del(p, i, n);
                    para_ins(p, i, t, m);
                    i += m;
                } else i += n;
            }
        }
        if (pass) { if (D->c.i > D->p[D->c.p]->n) D->c.i = D->p[D->c.p]->n; D->a = D->c; edit_end(D, D->n, 0); }
    }
    snprintf(g_found, sizeof g_found, count == 1 ? "1 replaced" : "%d replaced", count);
}

/* ── moving about ── */
static void go(pos_t c, int keep) { D->c = c; if (!keep) D->a = c; g_next_fmt = -1; g_show = 1; }
static int skip(const para_t *p, int i) { return p->t[i].c == OBJ && D->ob[p->t[i].o].kind == O_HIDE; }     /* not there, for a person */
static pos_t step(pos_t c, int dir, int word)
{
    para_t *p = D->p[c.p];
    if (dir < 0) {
        if (!c.i) { if (c.p) { c.p--; c.i = D->p[c.p]->n; } return c; }
        c.i--;
        while (c.i > 0 && skip(p, c.i)) c.i--;
        if (word) { while (c.i > 0 && !is_letter(p->t[c.i].c)) c.i--; while (c.i > 0 && is_letter(p->t[c.i - 1].c)) c.i--; }
    } else {
        if (c.i >= p->n) { if (c.p + 1 < D->n) { c.p++; c.i = 0; } return c; }
        c.i++;
        while (c.i < p->n && skip(p, c.i)) c.i++;
        if (word) { while (c.i < p->n && is_letter(p->t[c.i].c)) c.i++; while (c.i < p->n && !is_letter(p->t[c.i].c)) c.i++; }
    }
    return c;
}
/* the line above or below, at the same place in it */
static pos_t updown(pos_t c, int dir, int lines)
{
    layout(D);
    para_t *p = D->p[c.p];
    int ln = line_of(p, c.i);
    if (g_goal < 0) g_goal = p->px + (p->raw ? 0 : char_x(D, p, &p->ln[ln], c.i));
    while (lines-- > 0) {
        ln += dir;
        if (ln < 0 || ln >= p->nln) {
            int k = c.p + dir;
            if (p->tbl && k >= 0 && k < D->n && D->p[k]->tbl == p->tbl && D->p[k]->row == p->row && D->p[k]->cell != p->cell) {      /* out of the cell: the same column, the next row */
                int row = p->row + dir, cell = p->cell, best = -1;
                while (k >= 0 && k < D->n && D->p[k]->tbl == p->tbl && D->p[k]->row == p->row) k += dir;
                for (int q = k; q >= 0 && q < D->n && D->p[q]->tbl == p->tbl && D->p[q]->row == row; q += dir) if (D->p[q]->cell == cell && best < 0) best = q;
                if (best >= 0) k = best;
            }
            if (k < 0 || k >= D->n) { c.i = dir < 0 ? 0 : p->n; return c; }
            c.p = k; p = D->p[k];
            ln = dir < 0 ? p->nln - 1 : 0;
        }
    }
    c.i = pos_on_line(D, p, ln, (int)g_goal - p->px);
    return c;
}
static void word_at(pos_t c)
{
    para_t *p = D->p[c.p];
    int a = c.i, b = c.i;
    if (b < p->n && !is_letter(p->t[b].c) && a > 0 && is_letter(p->t[a - 1].c)) b = a = a - 1;
    while (a > 0 && is_letter(p->t[a - 1].c)) a--;
    while (b < p->n && is_letter(p->t[b].c)) b++;
    if (a == b && b < p->n) b++;
    D->a = (pos_t){ c.p, a }; D->c = (pos_t){ c.p, b }; g_next_fmt = -1;
}
static int next_cell(int dir)
{
    para_t *p = D->p[D->c.p];
    int k = D->c.p;
    while (k >= 0 && k < D->n && D->p[k]->tbl == p->tbl && D->p[k]->row == p->row && D->p[k]->cell == p->cell) k += dir;
    if (k < 0 || k >= D->n || D->p[k]->tbl != p->tbl) { if (dir > 0) tbl_op(D, T_ROW_BELOW); return 1; }
    if (dir < 0) while (k > 0 && D->p[k - 1]->tbl == p->tbl && D->p[k - 1]->row == D->p[k]->row && D->p[k - 1]->cell == D->p[k]->cell) k--;
    int e = k;
    while (e + 1 < D->n && D->p[e + 1]->tbl == p->tbl && D->p[e + 1]->row == D->p[k]->row && D->p[e + 1]->cell == D->p[k]->cell) e++;
    D->a = (pos_t){ k, 0 }; D->c = (pos_t){ e, D->p[e]->n }; g_next_fmt = -1; g_show = 1;
    return 1;
}

/* ── commands, for the menus and the keys ── */
enum { C_NEW, C_OPEN, C_SAVE, C_SAVEAS, C_PDF, C_PAGE, C_CLOSE, C_UNDO, C_REDO, C_CUT, C_COPY, C_PASTE, C_ALL, C_FIND, C_SUPER, C_SUB, C_PLAIN, C_PICTURE, C_BREAK, C_HF, C_DATE, C_COUNT };
static int g_quit;
static void cmd(int c)
{
    const cf_t *f = &D->cf[cur_fmt(D)];
    g_show = c != C_SAVE;
    switch (c) {
    case C_NEW: if (may_leave()) { show_doc(fresh(), ""); kept_forget(); } break;
    case C_OPEN: if (may_leave()) { char p[HV_PATH_MAX]; strcpy(p, g_path); char *b = strrchr(p, '/'); if (b) b[1] = 0; else p[0] = 0; if (hv_pick_open("Open a document", "docx txt md", p, sizeof p)) open_path(p); } break;
    case C_SAVE: save(0); break;
    case C_SAVEAS: save(1); break;
    case C_PDF: export_pdf(); break;
    case C_PAGE: page_setup(); break;
    case C_CLOSE: if (may_leave()) g_quit = 1; break;
    case C_UNDO: edit_undo(D); g_next_fmt = -1; break;
    case C_REDO: edit_redo(D); g_next_fmt = -1; break;
    case C_CUT: copy_sel(); sel_delete(D); break;
    case C_COPY: copy_sel(); break;
    case C_PASTE: paste(); break;
    case C_ALL: D->a = (pos_t){ 0, 0 }; D->c = (pos_t){ D->n - 1, D->p[D->n - 1]->n }; g_next_fmt = -1; g_show = 0; break;
    case C_FIND: {
        pos_t a, b;
        sel_get(D, &a, &b);
        if (a.p == b.p && b.i > a.i && b.i - a.i < 60) { int n = 0; for (int i = a.i; i < b.i; i++) if (D->p[a.p]->t[i].c >= 32 && D->p[a.p]->t[i].c < 256) g_what[n++] = (char)D->p[a.p]->t[i].c; g_what[n] = 0; }
        g_find = 1; g_focus[0] = 1; g_focus[1] = 0; g_found[0] = 0;
        break; }
    case C_SUPER: set_chars(D, f_vert, f->vert == 1 ? 0 : 1); break;
    case C_SUB: set_chars(D, f_vert, f->vert == 2 ? 0 : 2); break;
    case C_PLAIN: set_chars(D, f_plain, 0); break;
    case C_PICTURE: insert_picture(); break;
    case C_BREAK: page_break(); break;
    case C_HF: header_footer(); break;
    case C_DATE: insert_date(); break;
    case C_COUNT: {
        int ch, w = doc_words(D, &ch); char m[120];
        snprintf(m, sizeof m, "%d words, %d characters, %d paragraphs, %d page%s", w, ch, D->n, D->npages, D->npages == 1 ? "" : "s");
        hv_message("Word count", m);
        break; }
    }
}
static void name_of(const char *s, char *b);
static int style_menu(int x, int y)
{
    const char *it[24]; int st[24], n = 0;
    static char nm[24][44];
    static const char *const base[] = { "Normal", "Title", "Subtitle", "heading 1", "heading 2", "heading 3", "Quote" };
    for (int i = 0; i < 7; i++) { int s = i ? d_style_named(D, base[i]) : 0; if (s >= 0) st[n++] = s; }
    for (int k = 0; k < D->n && n < 20; k++) { int s = D->p[k]->pf.style, had = 0; for (int i = 0; i < n; i++) if (st[i] == s) had = 1; if (!had) st[n++] = s; }
    for (int i = 0; i < n; i++) { name_of(D->st[st[i]].name, nm[i]); it[i] = nm[i]; }
    int r = hv_menu(x, y, it, n);
    if (r >= 0) set_style(D, st[r]);
    return r;
}
static void spacing_menu(int x, int y)
{
    static const char *const it[] = { "Single", "1.15", "1.5", "Double", "Space after: none", "Space after: 8 points", "Space before: none", "Space before: 12 points" };
    static const int v[] = { 240, 276, 360, 480 };
    int r = hv_menu(x, y, it, 8);
    if (r >= 0 && r < 4) set_paras(D, p_line, v[r]);
    else if (r >= 0) set_paras(D, r < 6 ? p_after : p_before, r == 5 ? 160 : r == 7 ? 240 : 0);
}
static void table_menu(int x, int y)
{
    static const char *const in[] = { "Row above", "Row below", "Column left", "Column right", "Delete row", "Delete column", "Delete table" }, *const out[] = { "Insert a table..." };
    if (D->p[D->c.p]->tbl) { int r = hv_menu(x, y, in, 7); if (r >= 0) { tbl_op(D, r); g_show = 1; } }
    else if (hv_menu(x, y, out, 1) == 0) new_table(x, y);
}
static void context_menu(void)
{
    static const char *const it[] = { "Cut", "Copy", "Paste", "Select all", "Row above", "Row below", "Column left", "Column right", "Delete row", "Delete column", "Delete table" };
    static const int c[] = { C_CUT, C_COPY, C_PASTE, C_ALL };
    int r = hv_menu(U.mx, U.my, it, D->p[D->c.p]->tbl ? 11 : 4);
    if (r >= 4) { tbl_op(D, r - 4); g_show = 1; } else if (r >= 0) cmd(c[r]);
}

/* ── the top of the window ── */
static double zoom_px(void) { return g_zoom / 100.0 * ui_sc / 100.0 * 96.0 / 72.0 / 160.0; }      /* pixels a layout unit */
/* What is clicked up there is done once the whole window is drawn: a list or
   a question that opens lies over a finished picture. */
enum { A_NONE, A_FILE, A_EDIT, A_INSERT, A_FORMAT, A_TABLE, A_VIEW, A_SAVE, A_UNDO, A_REDO, A_STYLE, A_FONT, A_SIZE, A_BOLD, A_ITALIC, A_UNDER, A_STRIKE, A_COLOR, A_MARK,
       A_LEFT, A_CENTER, A_RIGHT, A_JUSTIFY, A_BULLETS, A_NUMBERS, A_OUTDENT, A_INDENT, A_SPACING, A_PICTURE, A_NEWTABLE };
static int g_act, g_actx;
#define ACT(call, a) do { int x_ = x; if (call) { g_act = (int)(a); g_actx = x_; } } while (0)
static void name_of(const char *s, char *b)               /* as the window can show it */
{
    int q = 0;
    const char *e = s + strlen(s);
    while (s < e && q < 40) b[q++] = latin1(utf8_next(&s, e));
    b[q] = 0;
    if (b[0] >= 'a' && b[0] <= 'z') b[0] -= 32;
}
static void top_bar(void)
{
    static const char *const word[] = { "File", "Edit", "Insert", "Format", "Table", "View" };
    int x = SZ(6), y = SZ(2), mh = SZ(32), wide = V.w > SZ(880);
    hv_fill(0, 0, V.w, mh + SZ(40), T.panel);
    hv_fill(0, mh + SZ(40) - 1, V.w, 1, T.border);
    for (int i = 0; i < 6; i++) ACT(ui_word(&x, y, word[i]), A_FILE + i);

    const cf_t *f = &D->cf[cur_fmt(D)];
    const para_t *p = D->p[D->c.p];
    char b[48];
    x = SZ(6); y = mh + SZ(4);
    ACT(ui_tool(&x, y, IC_SAVE, 0, T.accent, "Save (Ctrl+S)"), A_SAVE);
    ACT(ui_tool(&x, y, IC_UNDO, 0, 0, "Undo (Ctrl+Z)"), A_UNDO);
    ACT(ui_tool(&x, y, IC_REDO, 0, 0, "Redo (Ctrl+Y)"), A_REDO);
    ui_sep(&x, y);
    name_of(D->st[p->pf.style].name, b);
    ACT(ui_drop(&x, y, SZ(wide ? 112 : 92), b, "Style: headings and more"), A_STYLE);
    if (V.w > SZ(620)) {
        name_of(D->s[f->font], b);
        ACT(ui_drop(&x, y, SZ(wide ? 138 : 104), b, "Font"), A_FONT);
        snprintf(b, sizeof b, f->size & 1 ? "%d.5" : "%d", f->size / 2);
        ACT(ui_drop(&x, y, SZ(54), b, "Size"), A_SIZE);
    }
    ui_sep(&x, y);
    ACT(ui_tool(&x, y, IC_BOLD, f->bold, 0, "Bold (Ctrl+B)"), A_BOLD);
    ACT(ui_tool(&x, y, IC_ITALIC, f->italic, 0, "Italic (Ctrl+I)"), A_ITALIC);
    ACT(ui_tool(&x, y, IC_UNDER, f->under, 0, "Underline (Ctrl+U)"), A_UNDER);
    if (wide) ACT(ui_tool(&x, y, IC_STRIKE, f->strike, 0, "Strike through"), A_STRIKE);
    ACT(ui_tool(&x, y, IC_COLOR, 0, f->color == AUTO ? T.text : f->color, "Text colour"), A_COLOR);
    ACT(ui_tool(&x, y, IC_MARK, 0, f->mark ? f->mark & 0xFFFFFF : 0xFFE600, "Highlight"), A_MARK);
    ui_sep(&x, y);
    if (V.w > SZ(780)) {
        static const char *const an[] = { "Left (Ctrl+L)", "Centre (Ctrl+E)", "Right (Ctrl+R)", "Both sides" };
        for (int i = 0; i < 4; i++) ACT(ui_tool(&x, y, IC_LEFT + i, p->pf.align == i, 0, an[i]), A_LEFT + i);
        ui_sep(&x, y);
    }
    int k = list_kind(D, p);
    ACT(ui_tool(&x, y, IC_BULLETS, k == 2, T.accent, "List with dots, or type - and a space"), A_BULLETS);
    ACT(ui_tool(&x, y, IC_NUMBERS, k == 1, T.accent, "List with numbers, or type 1. and a space"), A_NUMBERS);
    if (wide) {
        ACT(ui_tool(&x, y, IC_OUTDENT, 0, T.accent, "Less indent"), A_OUTDENT);
        ACT(ui_tool(&x, y, IC_INDENT, 0, T.accent, "More indent"), A_INDENT);
        ACT(ui_tool(&x, y, IC_SPACING, 0, T.accent, "Space between lines"), A_SPACING);
        ui_sep(&x, y);
    }
    if (x + SZ(64) < V.w) {
        ACT(ui_tool(&x, y, IC_PICTURE, 0, T.accent, "Insert a picture"), A_PICTURE);
        ACT(ui_tool(&x, y, IC_TABLE, 0, T.accent, "Insert a table"), A_NEWTABLE);
    }
}
static void act(void)
{
    static const char *const file[] = { "New  (Ctrl+N)", "Open...  (Ctrl+O)", "Save  (Ctrl+S)", "Save as...", "Export as PDF...  (Ctrl+P)", "Page setup...", "Close" };
    static const char *const edit[] = { "Undo  (Ctrl+Z)", "Redo  (Ctrl+Y)", "Cut  (Ctrl+X)", "Copy  (Ctrl+C)", "Paste  (Ctrl+V)", "Select all  (Ctrl+A)", "Find and replace...  (Ctrl+F)" };
    static const char *const inse[] = { "Picture...", "Table...", "Symbol...", "Page break  (Ctrl+Enter)", "Header, footer, page number...", "Date" };
    static const char *const form[] = { "Raised text", "Lowered text", "Clear the looks", "Spacing...", "Word count" };
    static const char *const view[] = { "50%", "75%", "100%", "125%", "150%", "200%", "Fit the width" };
    static const char *const fn[] = { "Arial", "Calibri", "Times New Roman", "Courier New" };
    static const char *const sn[] = { "8", "9", "10", "11", "12", "14", "16", "18", "20", "24", "28", "36", "48", "72" };
    static const int z[] = { 50, 75, 100, 125, 150, 200 };
    int a = g_act, x = g_actx, mh = SZ(32), by = SZ(68), r;
    const cf_t *f = &D->cf[cur_fmt(D)];
    uint32_t c;
    g_act = A_NONE;
    if (!a) return;
    if (a != A_SAVE) g_show = 1;
    switch (a) {
    case A_FILE: r = hv_menu(x, mh, file, 7); if (r >= 0) cmd(C_NEW + r); break;
    case A_EDIT: r = hv_menu(x, mh, edit, 7); if (r >= 0) cmd(C_UNDO + r); break;
    case A_INSERT:
        r = hv_menu(x, mh, inse, 6);
        if (r == 0) cmd(C_PICTURE); else if (r == 1) new_table(x, mh); else if (r == 2) { c = ui_symbol(x, mh); if (c) type_utf32(&c, 1, 0); }
        else if (r > 2) cmd(r == 3 ? C_BREAK : r == 4 ? C_HF : C_DATE);
        break;
    case A_FORMAT: r = hv_menu(x, mh, form, 5); if (r == 3) spacing_menu(x, mh); else if (r >= 0) cmd(r == 0 ? C_SUPER : r == 1 ? C_SUB : r == 2 ? C_PLAIN : C_COUNT); break;
    case A_TABLE: table_menu(x, mh); break;
    case A_VIEW: r = hv_menu(x, mh, view, 7); if (r == 6) g_fit = 1; else if (r >= 0) { g_zoom = z[r]; g_fit = 0; } break;
    case A_SAVE: cmd(C_SAVE); break;
    case A_UNDO: cmd(C_UNDO); break;
    case A_REDO: cmd(C_REDO); break;
    case A_STYLE: style_menu(x, by); break;
    case A_FONT: r = hv_menu(x, by, fn, 4); if (r >= 0) set_chars(D, f_font, d_str(D, fn[r], strlen(fn[r]))); break;
    case A_SIZE: r = hv_menu(x, by, sn, NSIZES); if (r >= 0) set_chars(D, f_size, SIZES[r] * 2); break;
    case A_BOLD: set_chars(D, f_bold, !f->bold); break;
    case A_ITALIC: set_chars(D, f_italic, !f->italic); break;
    case A_UNDER: set_chars(D, f_under, !f->under); break;
    case A_STRIKE: set_chars(D, f_strike, !f->strike); break;
    case A_COLOR: r = ui_colors(x, by, "Automatic", &c); if (r) set_chars(D, f_color, (int)(r == 2 ? AUTO : c)); break;
    case A_MARK: r = ui_colors(x, by, "No highlight", &c); if (r) set_chars(D, f_mark, (int)(r == 2 ? 0 : 0x01000000u | c)); break;
    case A_LEFT: case A_CENTER: case A_RIGHT: case A_JUSTIFY: set_paras(D, p_align, a - A_LEFT); break;
    case A_BULLETS: do_list(2); break;
    case A_NUMBERS: do_list(1); break;
    case A_OUTDENT: set_paras(D, p_indent, -1); break;
    case A_INDENT: set_paras(D, p_indent, 1); break;
    case A_SPACING: spacing_menu(x, by); break;
    case A_PICTURE: cmd(C_PICTURE); break;
    case A_NEWTABLE: new_table(x, by); break;
    }
}
static int find_bar(int y)
{
    int h = SZ(44), x = SZ(10), fh = SZ(30), w = V.w > SZ(760) ? SZ(170) : SZ(110), key = U.key;
    hv_fill(0, y, V.w, h, T.panel); hv_fill(0, y + h - 1, V.w, 1, T.border);
    if (g_focus[0] || g_focus[1]) {
        if (key == 27) { g_find = 0; g_focus[0] = g_focus[1] = 0; U.key = -1; return 0; }
        if (key == 9) { g_focus[0] = !g_focus[0]; g_focus[1] = !g_focus[0]; U.key = -1; }
        if (key == 10 || key == 13) { if (g_focus[1]) replace_one(); else find(hv_mods() & HV_MOD_SHIFT); U.key = -1; }
        if (key == 7) { find(0); U.key = -1; }
    }
    char was[80];
    strcpy(was, g_what);
    hv_textfield(x, y + SZ(6), w, fh, g_what, sizeof g_what, &g_focus[0], "Find"); x += w + SZ(6);
    if (strcmp(was, g_what)) g_found[0] = 0;
    if (hv_button(x, y + SZ(6), SZ(56), fh, "Next", 1)) find(0);
    x += SZ(60);
    if (hv_button(x, y + SZ(6), SZ(76), fh, "Previous", 0)) find(1);
    x += SZ(84);
    hv_textfield(x, y + SZ(6), w, fh, g_with, sizeof g_with, &g_focus[1], "Replace with"); x += w + SZ(6);
    if (hv_button(x, y + SZ(6), SZ(68), fh, "Replace", 0)) replace_one();
    x += SZ(72);
    if (hv_button(x, y + SZ(6), SZ(40), fh, "All", 0)) replace_all();
    x += SZ(48);
    hv_text_max(x, y + SZ(12), g_found, 0, 0, T.muted, T.panel, V.w - x - SZ(44));
    x = V.w - SZ(38);
    if (ui_tool(&x, y + SZ(6), IC_CLOSE, 0, 0, "Close (Esc)")) { g_find = 0; g_focus[0] = g_focus[1] = 0; }
    return h;
}
static void status_bar(int y, int page)
{
    static uint32_t counted = ~0u;
    static int words;
    static doc_t *of;
    char b[80];
    int h = V.h - y, ty = y + (h - hv_text_h(0)) / 2, x = SZ(12);
    if ((counted != D->edits || of != D) && hv_ms() - g_acted > 300) { words = doc_words(D, 0); counted = D->edits; of = D; }
    hv_fill(0, y, V.w, h, T.panel); hv_fill(0, y, V.w, 1, T.border);
    snprintf(b, sizeof b, "Page %d of %d", page + 1, D->npages);
    hv_text(x, ty, b, 0, 0, T.muted, T.panel); x += hv_text_w(b, 0, 0) + SZ(22);
    snprintf(b, sizeof b, words == 1 ? "1 word" : "%d words", words);
    hv_text(x, ty, b, 0, 0, T.muted, T.panel); x += hv_text_w(b, 0, 0) + SZ(22);
    const char *s = ui_hint ? ui_hint : D->changed ? "Not saved yet" : g_path[0] ? "Saved" : "";
    int zx = V.w - SZ(126);
    hv_text_max(x, ty, s, 0, 0, ui_hint ? T.text : T.muted, T.panel, zx - x - 8);
    int by = y + (h - SZ(22)) / 2;
    for (int i = 0; i < 2; i++) {
        int bx = i ? V.w - SZ(32) : zx, o = ui_over(bx, by, SZ(24), SZ(22));
        if (o) hv_round(bx, by, SZ(24), SZ(22), SZ(5), T.raised);
        hv_fill(bx + SZ(7), by + SZ(11), SZ(10), 1, T.text);
        if (i) hv_fill(bx + SZ(12) - 1, by + SZ(6), 1, SZ(10), T.text);
        if (o && U.pressed) { g_zoom += i ? 10 : -10; g_zoom = g_zoom / 10 * 10; g_fit = 0; if (g_zoom < 30) g_zoom = 30; if (g_zoom > 400) g_zoom = 400; g_show = 1; }
    }
    snprintf(b, sizeof b, "%d%%", g_zoom);
    hv_text_center(zx + SZ(24), ty, SZ(70), b, 0, 0, T.text, T.panel);
}

/* ── keys ── */
static void auto_list(void)                              /* "- " and "1. " at the beginning of a line */
{
    para_t *p = D->p[D->c.p];
    int kind = p->n == 2 && (p->t[0].c == '-' || p->t[0].c == '*') ? 2 : p->n == 3 && p->t[0].c == '1' && (p->t[1].c == '.' || p->t[1].c == ')') ? 1 : 0;
    if (!kind || p->pf.num || D->c.i != p->n) return;
    g_num = D->c.p > 0 && !p->tbl && list_kind(D, D->p[D->c.p - 1]) == kind && kind == 2 ? D->p[D->c.p - 1]->pf.num : d_newnum(D, kind == 2);
    edit_begin(D, D->c.p, 1);
    para_del(p, 0, p->n);
    p_list(D, p, 1);
    D->c.i = 0; D->a = D->c;
    edit_end(D, 1, 0);
}
static void on_key(int k, int m, int page_px)
{
    int sh = m & HV_MOD_SHIFT, ct = m & HV_MOD_CTRL;
    uint32_t c;
    const cf_t *f = &D->cf[cur_fmt(D)];
    double goal = g_goal;
    pos_t a, b;
    g_goal = -1; g_acted = hv_ms();
    if (k == 0x1F2) return;                              /* another size */
    if (ui_accent(k, m, &c)) { if (c) { type_utf32(&c, 1, 1); g_show = 1; } return; }
    sel_get(D, &a, &b);
    switch (k) {
    case HV_KEY_LEFT: if (has_sel(D) && !sh && !ct) go(a, 0); else go(step(D->c, -1, ct), sh); return;
    case HV_KEY_RIGHT: if (has_sel(D) && !sh && !ct) go(b, 0); else go(step(D->c, 1, ct), sh); return;
    case HV_KEY_UP: g_goal = goal; go(updown(D->c, -1, 1), sh); return;
    case HV_KEY_DOWN: g_goal = goal; go(updown(D->c, 1, 1), sh); return;
    case HV_KEY_PGUP: case HV_KEY_PGDN: { int lh = (int)(280 * LU * zoom_px()); g_goal = goal; go(updown(D->c, k == HV_KEY_PGUP ? -1 : 1, page_px / (lh > 0 ? lh : 1)), sh); return; }
    case HV_KEY_HOME: case HV_KEY_END: {
        pos_t p = D->c;
        layout(D);
        if (ct) p = k == HV_KEY_HOME ? (pos_t){ 0, 0 } : (pos_t){ D->n - 1, D->p[D->n - 1]->n };
        else { const para_t *q = D->p[p.p]; int l = line_of(q, p.i); if (k == HV_KEY_HOME) p.i = q->ln[l].a; else p.i = q->raw ? 0 : pos_on_line(D, q, l, 1 << 28); }
        go(p, sh);
        return; }
    case HV_KEY_DEL: case 127: if (ct && !has_sel(D)) D->a = step(D->c, 1, 1); key_del(D); g_show = 1; return;
    case HV_KEY_F1 + 2: find(0); return;
    case 27: if (g_find) g_find = 0; else D->a = D->c; return;
    }
    if (ct) {
        g_show = 1;
        switch (k) {
        case 1: cmd(C_ALL); return;
        case 2: set_chars(D, f_bold, !f->bold); return;
        case 3: cmd(C_COPY); return;
        case 5: set_paras(D, p_align, 1); return;
        case 6: cmd(C_FIND); return;
        case 7: find(0); return;
        case 8: if (!has_sel(D)) D->a = step(D->c, -1, 1); sel_delete(D); return;
        case 9: set_chars(D, f_italic, !f->italic); return;
        case 10: page_break(); return;
        case 12: set_paras(D, p_align, 0); return;
        case 13: set_paras(D, p_indent, sh ? -1 : 1); return;
        case 14: cmd(C_NEW); return;
        case 15: cmd(C_OPEN); return;
        case 16: cmd(C_PDF); return;
        case 18: set_paras(D, p_align, 2); return;
        case 19: cmd(sh ? C_SAVEAS : C_SAVE); return;
        case 21: set_chars(D, f_under, !f->under); return;
        case 22: cmd(C_PASTE); return;
        case 23: cmd(C_CLOSE); return;
        case 24: cmd(C_CUT); return;
        case 25: cmd(C_REDO); return;
        case 26: cmd(sh ? C_REDO : C_UNDO); return;
        case '1': case '2': case '3': case '5': case '0':
            if (m & HV_MOD_ALT) { char n[12] = "heading 1"; n[8] = (char)k; int s = k == '0' ? 0 : d_style_named(D, n); if (s >= 0) set_style(D, s); }
            else if (k != '3' && k != '0') set_paras(D, p_line, k == '1' ? 240 : k == '2' ? 480 : 360);
            return;
        case ']': case '>': case '.': set_chars(D, f_step, 1); return;
        case '[': case '<': case ',': set_chars(D, f_step, -1); return;
        case '=': case '+': case '-': g_zoom += k == '-' ? -10 : 10; g_fit = 0; if (g_zoom < 30) g_zoom = 30; if (g_zoom > 400) g_zoom = 400; return;
        }
        return;
    }
    if (k == 8) { key_back(D); g_next_fmt = -1; g_show = 1; return; }
    if (k == 10 || k == 13) { if (sh) { c = BRK_L; type_utf32(&c, 1, 0); } else key_enter(D); g_show = 1; return; }
    if (k == 9) {
        para_t *p = D->p[D->c.p];
        if (p->tbl) next_cell(sh ? -1 : 1);
        else if (sh || (p->pf.num && !D->c.i) || a.p != b.p) set_paras(D, p_indent, sh ? -1 : 1);
        else { c = '\t'; type_utf32(&c, 1, 0); }
        g_show = 1;
        return;
    }
    if (k >= 32 && k < 256) { c = (uint32_t)k; type_utf32(&c, 1, 1); if (k == ' ') auto_list(); g_show = 1; }
}

int app_main(void)
{
    int drag = 0, sdrag = 0, xdrag = 0, resize = 0, rw = 0, rh = 0, area = 400;
    uint32_t click = 0;
    char title[HV_PATH_MAX + 20], path[HV_PATH_MAX];
    if (!ui_frame(50)) return 0;
    if (!font_init()) { hv_message("Writer", "Its fonts are missing. Install Writer again from the App Library."); return 1; }
    D = fresh();
    g_kept = hv_ms();
    int opened = hv_opened_path(path, sizeof path);
    take_kept();
    if (opened) { if (!D->changed || may_leave()) open_path(path); }
    while (!g_quit) {
        if (!ui_frame(500) || ui_closed) { ui_closed = 0; if (may_leave()) break; continue; }
        if (hv_opened_path(path, sizeof path) && may_leave()) open_path(path);
        snprintf(title, sizeof title, "%s%s - Writer", D->changed ? "*" : "", g_path[0] ? base_name(g_path) : "New document");
        hv_title(title);

        /* the keys first, so what is drawn is what is */
        int bar = SZ(32) + SZ(40), fbar = g_find ? SZ(44) : 0, st = SZ(28), sw = SZ(12);
        area = V.h - bar - fbar - st;
        if (U.key >= 0 && !(g_find && (g_focus[0] || g_focus[1]))) on_key(U.key, hv_mods(), area);
        if (g_quit) break;

        layout(D);
        if (g_fit) { int z = (int)((V.w - sw - SZ(30)) * 100 / (D->pw * LU * 96.0 / 72 / 160 * ui_sc / 100)); g_zoom = z < 30 ? 30 : z > 400 ? 400 : z; }
        draw_t g; memset(&g, 0, sizeof g);
        g.d = D; g.v = V; g.z = zoom_px(); g.sel = 0xB9D2FB;
        int pw = (int)(D->pw * LU * g.z), top = bar + fbar;
        g.v.y0 = top; g.v.y1 = V.h - st; g.v.x1 = V.w - sw;
        int64_t tall = page_y(&g, D->npages) - g.oy + SZ(24), across = pw + SZ(32);
        if (U.wheel && ui_over(0, top, V.w, area)) { if (hv_mods() & HV_MOD_CTRL) { g_zoom += U.wheel > 0 ? 10 : -10; g_fit = 0; if (g_zoom < 30) g_zoom = 30; if (g_zoom > 400) g_zoom = 400; g.z = zoom_px(); pw = (int)(D->pw * LU * g.z); } else g_sy -= U.wheel * SZ(60); }
        for (int pass = 0; pass < 2; pass++) {
            if (g_sy > tall - area) g_sy = tall - area;
            if (g_sy < 0) g_sy = 0;
            if (g_sx > across - (V.w - sw)) g_sx = across - (V.w - sw);
            if (g_sx < 0) g_sx = 0;
            g.ox = pw + SZ(32) <= V.w - sw ? (V.w - sw - pw) / 2 : SZ(16) - (int)g_sx;
            g.oy = top + SZ(16) - (int)g_sy;
            if (!g_show || pass) break;
            int pg, x, y, h;
            if (caret_at(D, D->c, &pg, &x, &y, &h)) {
                int cy = page_y(&g, pg) + (int)(y * g.z), ch = (int)(h * g.z), cx = g.ox + (int)(x * g.z), m = SZ(24);
                if (ch > area / 2) ch = area / 2;
                if (cy < top + m) g_sy -= top + m - cy; else if (cy + ch > V.h - st - m) g_sy += cy + ch - (V.h - st - m);
                if (cx < m) g_sx -= m - cx + SZ(60); else if (cx > V.w - sw - m) g_sx += cx - (V.w - sw - m) + SZ(60);
            }
        }
        g_show = 0;

        /* the mouse on the paper */
        int on = ui_over(0, top, V.w - sw, area) && !sdrag && !xdrag, ix, iy, iw, ih, pic = 0;
        pos_t sa, sb;
        sel_get(D, &sa, &sb);
        if (sa.p == sb.p && sb.i == sa.i + 1) pic = obj_rect(&g, sa, &ix, &iy, &iw, &ih);
        int corner = pic && on && U.mx >= ix + iw - SZ(9) && U.mx <= ix + iw + SZ(9) && U.my >= iy + ih - SZ(9) && U.my <= iy + ih + SZ(9);
        hv_pointer(resize || corner ? HV_PTR_NWSE : on ? HV_PTR_TEXT : HV_PTR_ARROW);
        if (on && U.pressed) {
            g_focus[0] = g_focus[1] = 0; g_goal = -1; g_acted = hv_ms();
            if (corner) { resize = 1; rw = iw; rh = ih; }
            else {
                pos_t c = pos_at(&g, U.mx, U.my), im = c;
                uint32_t now = hv_ms();
                int ox, oy, ow, oh, hit = 0;
                for (int q = 0; q < 2 && !hit; q++) { im.i = c.i - q; if (im.i >= 0 && obj_rect(&g, im, &ox, &oy, &ow, &oh) && ui_over(ox, oy, ow, oh)) hit = 1; }
                if (hit) { D->a = im; im.i++; D->c = im; g_next_fmt = -1; }
                else if (now - click < 450 && has_sel(D) && !U.dbl) { D->a = (pos_t){ c.p, 0 }; D->c = (pos_t){ c.p, D->p[c.p]->n }; }
                else if (U.dbl) { word_at(c); click = now; }
                else { D->c = c; if (!(hv_mods() & HV_MOD_SHIFT)) D->a = c; g_next_fmt = -1; drag = 1; }
            }
        }
        if (on && U.right) {
            pos_t c = pos_at(&g, U.mx, U.my);
            if (!has_sel(D) || pos_cmp(c, sa) < 0 || pos_cmp(c, sb) > 0) { D->c = D->a = c; g_next_fmt = -1; }
        }
        if (drag && U.down) {
            if (U.my < top) g_sy -= SZ(20);
            if (U.my > V.h - st) g_sy += SZ(20);
            D->c = pos_at(&g, U.mx, U.my < top ? top : U.my > V.h - st ? V.h - st : U.my);
        } else drag = 0;
        if (resize && pic) {
            double k = (double)(U.mx - ix) / (rw > 0 ? rw : 1), k2 = (double)(U.my - iy) / (rh > 0 ? rh : 1);
            if (k2 > k) k = k2;
            if (k < .03) k = .03;
            iw = (int)(rw * k); ih = (int)(rh * k);
            if (!U.down) {
                obj_t o = D->ob[D->p[sa.p]->t[sa.i].o];
                int max = D->pw - D->ml - D->mr;
                o.w = (int)(o.w * k); o.h = (int)(o.h * k);
                if (o.w > max) { o.h = (int)((long long)o.h * max / o.w); o.w = max; }
                if (o.w < 100) o.w = 100;
                if (o.h < 100) o.h = 100;
                o.raw = 0;
                edit_begin(D, sa.p, 1);
                D->p[sa.p]->t[sa.i].o = (uint16_t)d_obj(D, &o);
                edit_end(D, 1, 0);
                resize = pic = 0;
            }
        } else resize = 0;

        /* drawing */
        v_fill(&g.v, 0, top, V.w, area, ((T.bg >> 16 & 255) > 128) ? 0xE4E8EF : T.bg);
        g.caret = !(g_focus[0] || g_focus[1]) && ((hv_ms() - g_acted) / 500 % 2 == 0 || U.pressed);
        draw_pages(&g);
        if (pic) {
            v_frame(&g.v, ix - 1, iy - 1, iw + 2, ih + 2, T.accent);
            v_fill(&g.v, ix + iw - SZ(5), iy + ih - SZ(5), SZ(10), SZ(10), T.accent);
            v_fill(&g.v, ix + iw - SZ(5) + 2, iy + ih - SZ(5) + 2, SZ(10) - 4, SZ(10) - 4, 0xFFFFFF);
        }
        ui_scroll(V.w - sw, top, area, tall, area, &g_sy, 0, &sdrag);
        if (across > V.w - sw) ui_scroll(0, V.h - st - sw, V.w - sw, across, V.w - sw, &g_sx, 1, &xdrag);
        int page = 0;
        while (page + 1 < D->npages && page_y(&g, page + 1) < top + area / 2) page++;
        top_bar();
        if (g_find) find_bar(bar);
        status_bar(V.h - st, page);
        act();
        if (on && U.right) context_menu();
        if (g_quit) break;

        if (D->changed && D->edits != g_kept_edits && hv_ms() - g_kept > 60000 && hv_ms() - g_acted > 1500) keep_copy();
    }
    if (D) { D->changed = 0; kept_forget(); }
    hv_pointer(HV_PTR_ARROW);
    return 0;
}
#ifndef HOST
int main(void) { return app_main(); }
#endif

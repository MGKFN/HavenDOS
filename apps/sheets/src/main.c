/* main.c -- Sheets: the window, the keys and the files. */
#include "grid.h"
#include "../../writer/src/ui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

HV_STACK(4 * 1024 * 1024);
#define BAR (SZ(32) + SZ(40))                          /* how high the menus and the tools are */

static char    g_path[HV_PATH_MAX];                  /* "" until it is saved */
static uint32_t g_acted, g_kept, g_kept_edits;
static int     g_quit, g_show = 1;                   /* show: scroll to the cell */
static int     g_xr, g_xc;                           /* the corner of the selection that moves */
static int     g_tabc = -1;                          /* the column Tab began in: Enter goes back to it */
/* the cell that is typed in */
static int     g_ed;                                 /* 1: typing over it, arrows go on to the next cell; 2: arrows move in the text */
static char    g_e[8192], g_was[8192];
static int     g_ec, g_ea, g_bar;                    /* the caret, the other end of what is selected; bar: typing in the bar above */
static int     g_er, g_ek, g_es;                     /* row, column, sheet */
static int     g_refa = -1, g_refb, g_pr, g_pc, g_xpr, g_xpc;      /* a reference that is being pointed at */
/* what was copied */
static sheet_t *g_cp; static rng_t g_cpr; static int g_cut; static char *g_cptext;
/* finding */
static int     g_find, g_focus[2], g_case, g_names;
static char    g_what[80], g_with[80], g_found[60], g_name[40];

static const char *base_name(const char *p) { const char *b = strrchr(p, '/'); return b ? b + 1 : p; }
static int ends(const char *s, const char *e) { size_t a = strlen(s), b = strlen(e); return a >= b && !strcasecmp(s + a - b, e); }
static sheet_t *S(void) { return B->s[B->act]; }
static int one(rng_t a) { return a.r0 == a.r1 && a.c0 == a.c1; }
static int whole_c(rng_t a) { return a.r0 == 0 && a.r1 == MAXR - 1; }
static int whole_r(rng_t a) { return a.c0 == 0 && a.c1 == MAXC - 1; }

/* ── selecting ── */
static void sel_grow(void)                               /* around the merged cells it touches */
{
    const sheet_t *s = S();
    rng_t *a = &B->sel;
    if (whole_c(*a) || whole_r(*a)) return;
    for (int again = 1; again;) {
        again = 0;
        for (int i = 0; i < s->nm; i++) {
            rng_t m = s->m[i];
            if (m.r1 < a->r0 || m.r0 > a->r1 || m.c1 < a->c0 || m.c0 > a->c1) continue;
            if (m.r0 < a->r0) { a->r0 = m.r0; again = 1; }
            if (m.r1 > a->r1) { a->r1 = m.r1; again = 1; }
            if (m.c0 < a->c0) { a->c0 = m.c0; again = 1; }
            if (m.c1 > a->c1) { a->c1 = m.c1; again = 1; }
        }
    }
}
static void sel(int r, int c, int ext)
{
    r = r < 0 ? 0 : r >= MAXR ? MAXR - 1 : r; c = c < 0 ? 0 : c >= MAXC ? MAXC - 1 : c;
    if (!ext) { const rng_t *m = merged(S(), r, c); if (m) { r = m->r0; c = m->c0; } B->r = r; B->c = (int16_t)c; }
    g_xr = r; g_xc = c;
    B->sel.r0 = r < B->r ? r : B->r; B->sel.r1 = r < B->r ? B->r : r;
    B->sel.c0 = (int16_t)(c < B->c ? c : B->c); B->sel.c1 = (int16_t)(c < B->c ? B->c : c);
    sel_grow();
}
static void sel_rng(rng_t a) { B->sel = a; B->r = a.r0; B->c = a.c0; g_xr = a.r1; g_xc = a.c1; sel_grow(); }
static int there(int r, int c) { const cell_t *q = cell_at(S(), r, c); return q && q->t; }
static int jump(int r, int c, int dr, int dc)             /* Ctrl and an arrow: to the edge of what is there */
{
    int rows, cols, at = dr ? r : c, d = dr ? dr : dc, max = dr ? MAXR - 1 : MAXC - 1;
    used(S(), &rows, &cols);
    int lim = dr ? rows : cols;
#define AT(i) (dr ? there(i, c) : there(r, i))
    if ((d < 0 && !at) || (d > 0 && at >= max)) return at;
    if (AT(at) && AT(at + d)) { while (at + d >= 0 && at + d <= max && AT(at + d)) at += d; return at; }
    at += d;
    if (at > lim) { if (d > 0) return max; at = lim; }
    while (at > 0 && at < max && !AT(at)) { if (d > 0 && at >= lim) return max; at += d; }
    return at;
}
static void step(int dr, int dc, int ext, int far, int n)
{
    const sheet_t *s = S();
    int r = ext ? g_xr : B->r, c = ext ? g_xc : B->c;
    const rng_t *m = merged(s, r, c);
    if (far) { int k = jump(r, c, dr, dc); if (dr) r = k; else c = k; }
    else while (n-- > 0) {
        if (m && !ext) { if (dr > 0) r = m->r1; if (dc > 0) c = m->c1; if (dr < 0) r = m->r0; if (dc < 0) c = m->c0; }
        do { r += dr; c += dc; } while (r > 0 && c > 0 && r < MAXR && c < MAXC && ((dr && !row_h20(s, r)) || (dc && !col_w256(s, c))));
        if (r < 0 || c < 0 || r >= MAXR || c >= MAXC) break;
        m = merged(s, r, c);
    }
    sel(r, c, ext); g_show = 1;
}

/* ── files ── */
static void clip_clear(void) { g_cp = 0; g_cut = 0; free(g_cptext); g_cptext = 0; }
static void kept_forget(void) { if (hv_file_size("recover.dat") >= 0) hv_delete("recover.dat"); if (hv_file_size("recover.txt") >= 0) hv_delete("recover.txt"); g_kept_edits = B ? B->edits : 0; }
static void view_reset(void);
static void show_book(const char *path)
{
    if (path != g_path) strlcpy(g_path, path, sizeof g_path);
    g_ed = 0; g_refa = -1; g_found[0] = 0; g_kept_edits = B->edits; g_tabc = -1; g_names = 0;
    rng_t a = B->sel; int r = B->r, c = B->c;
    sel(r, c, 0);
    if (!one(a)) { B->sel = a; g_xr = a.r1; g_xc = a.c1; sel_grow(); }
    view_reset();
}
static void close_book(void) { clip_clear(); if (B) book_free(B); B = 0; }
static void fresh(void) { close_book(); B = book_new(); book_base(B); show_book(""); B->changed = 0; }
static int is_csv(const char *p) { return ends(p, ".csv") || ends(p, ".txt"); }
static int read_book(const char *path, char *why, int cap)       /* the old one is closed first */
{
    int n = hv_path_size(path);
    if (n < 0) { snprintf(why, (size_t)cap, "The file is not there any more."); return 0; }
    if (n > 200 << 20) { snprintf(why, (size_t)cap, "This file is too big for Sheets."); return 0; }
    char *b = malloc((size_t)n + 1);
    if (!b) { snprintf(why, (size_t)cap, "There is not enough memory. Close other apps and try again."); return 0; }
    if (hv_path_read(path, b, (uint32_t)n) != n) { free(b); snprintf(why, (size_t)cap, "The file can't be read."); return 0; }
    b[n] = 0;
    int zip = n > 3 && b[0] == 'P' && b[1] == 'K';
    if (!zip && !is_csv(path)) { int old = n > 3 && !memcmp(b, "\xD0\xCF\x11", 3); free(b); snprintf(why, (size_t)cap, "%s", old ? "This is an old .xls file, or it has a password. Save it as .xlsx first." : "This is not an Excel file."); return 0; }
    close_book();
    if (zip) B = xlsx_read((uint8_t *)b, (size_t)n, why, cap); else { B = csv_read(b, (size_t)n); free(b); if (!B) snprintf(why, (size_t)cap, "There is not enough memory for this file."); }
    if (B && g_nomem) { g_nomem = 0; close_book(); snprintf(why, (size_t)cap, "There is not enough memory for this file."); }
    if (!B) return 0;
    calc_all();
    return 1;
}
static int open_path(const char *path)
{
    char why[160] = "", w2[160], p[HV_PATH_MAX];
    strlcpy(p, path, sizeof p);
    if (read_book(p, why, sizeof why)) {
        int more = 0;                                    /* what is in the file and not on the screen */
        show_book(p); kept_forget();
        for (int i = 0; i < B->z.n && B->has; i++) if (strstr(B->z.e[i].name, "charts/chart") || strstr(B->z.e[i].name, "xl/media/") || strstr(B->z.e[i].name, "pivotTable")) more = 1;
        if (more) hv_toast("Charts and pictures can't be shown yet. They stay in the file.");
        return 1;
    }
    if (!B) { if (!g_path[0] || !read_book(g_path, w2, sizeof w2)) fresh(); else show_book(g_path); }
    hv_message("Can't open it", why);
    return 0;
}
static int ed_end(void);
static int save(int as)
{
    char p[HV_PATH_MAX];
    sb_t o = { 0 };
    if (!ed_end()) return 0;
    strlcpy(p, g_path, sizeof p);
    if (as || !p[0]) {
        if (!p[0]) strcpy(p, "Workbook.xlsx");
        if (!hv_pick_save("Save the workbook", "xlsx csv", p, sizeof p)) return 0;
    }
    int csv = is_csv(p);
    if (csv && (as || !g_path[0] || B->n > 1)) {
        static const char *const b[] = { "Save as .csv", "Cancel" };
        if (hv_dialog("Save as .csv", B->n > 1 ? "A .csv file keeps the values of this one sheet, not the others, the formulas and the looks." : "A .csv file keeps the values, not the formulas and the looks.", b, 2) != 0) return 0;
    }
    calc_all();
    int ok = 1;
    if (csv) csv_write(B, &o); else ok = xlsx_write(B, &o);
    if (!ok || o.bad) { sb_free(&o); hv_message("Not saved", "There is not enough memory. Close other apps and try again."); return 0; }
    ok = hv_path_write(p, o.p ? o.p : "", (uint32_t)o.n) == (int)o.n;
    sb_free(&o);
    if (!ok) { hv_message("Not saved", "The disk is full, or it can't be written to. Try another place."); return 0; }
    strcpy(g_path, p);
    B->changed = 0;
    kept_forget();
    hv_toast("Saved");
    return 1;
}
static int may_leave(void)                               /* 0: stay, there is something to save */
{
    static const char *const b[] = { "Save", "Don't save", "Cancel" };
    char m[HV_PATH_MAX + 60];
    if (!ed_end()) return 0;
    if (!B->changed) return 1;
    snprintf(m, sizeof m, "Save the changes in %.60s?", g_path[0] ? base_name(g_path) : "this workbook");
    int r = hv_dialog("Sheets", m, b, 3);
    return r == 0 ? save(0) : r == 1;
}
/* a copy in the app's own folder now and then, for when the power fails */
static void keep_copy(void)
{
    sb_t o = { 0 };
    const char *p = g_path[0] ? g_path : "-";
    if (xlsx_write(B, &o) && !o.bad && hv_write("recover.dat", o.p, (uint32_t)o.n) == (int)o.n) hv_write("recover.txt", p, (uint32_t)strlen(p));
    sb_free(&o);
    g_kept = hv_ms(); g_kept_edits = B->edits;
}
static void take_kept(void)
{
    static const char *const b[] = { "Get it back", "Throw it away" };
    char why[160], path[HV_PATH_MAX] = "", m[300];
    int n = hv_file_size("recover.dat"), k = hv_read("recover.txt", path, sizeof path - 1);
    if (n < 100 || k < 1) return;
    path[k] = 0;
    snprintf(m, sizeof m, "Sheets stopped before %.60s was saved.", strcmp(path, "-") ? base_name(path) : "a workbook");
    if (hv_dialog("Unsaved work", m, b, 2) == 1) { kept_forget(); return; }
    uint8_t *f = malloc((size_t)n);
    if (!f || hv_read("recover.dat", f, (uint32_t)n) != n) { free(f); return; }
    close_book();
    B = xlsx_read(f, (size_t)n, why, sizeof why);
    if (!B) { fresh(); hv_message("Unsaved work", "The copy is damaged."); kept_forget(); return; }
    calc_all();
    show_book("");                                       /* where it goes has to be picked again */
    B->changed = 1;
}
static void export_pdf(void)
{
    static const char *const what[] = { "This sheet", "The whole workbook" }, *const way[] = { "Upright", "Sideways" };
    static int all, fit = 1;
    int across = S()->across;
    char p[HV_PATH_MAX], name[80];
    sb_t o = { 0 };
    ui_field_t f[3] = { { "Pages of", 0, 0, 0, what, 2, &all }, { "Paper", 0, 0, 0, way, 2, &across }, { "Make it fit the width of the page", 0, 0, &fit, 0, 0, 0 } };
    if (!ui_form("Export as PDF", 0, f, 3, "Next")) return;
    for (int i = 0; i < B->n; i++) if ((all || i == B->act) && B->s[i]->across != across) { B->s[i]->across = (uint8_t)across; B->changed = 1; }
    strlcpy(p, g_path[0] ? g_path : "Workbook", sizeof p - 4);
    char *e = strrchr(p, '.');
    if (e && !strchr(e, '/')) *e = 0;
    strcat(p, ".pdf");
    if (!hv_pick_save("Export as PDF", "pdf", p, sizeof p)) return;
    strlcpy(name, base_name(p), sizeof name);
    if ((e = strrchr(name, '.'))) *e = 0;
    calc_all();
    if (!sheet_pdf(B, &o, name, all, fit)) hv_message("Not saved", o.bad ? "There is not enough memory. Close other apps and try again." : "There is nothing on it yet.");
    else if (hv_path_write(p, o.p, (uint32_t)o.n) != (int)o.n) hv_message("Not saved", "The disk is full, or it can't be written to. Try another place.");
    else hv_toast("The PDF is saved");
    sb_free(&o);
}

/* ── where the cells are on the screen ── */
static int    GX, GY, GR, GB, HH, HW;                 /* the cells' field; the headers' sizes */
static double Z, FX, FY;                             /* pixels for a pixel of 1/96 inch; where the part that moves begins */
static int    g_r0, g_c0; static double g_oy, g_ox;    /* the first row and column in it, and how much of them is gone */
static void view_reset(void) { g_r0 = S()->fr; g_c0 = S()->fc; g_oy = g_ox = 0; g_show = 1; }
static double cw(int c) { return col_px(S(), c) * Z; }
static double rh(int r) { return row_px(S(), r) * Z; }
static void places(void)
{
    const sheet_t *s = S();
    Z = s->zoom / 100.0 * ui_sc / 100.0;
    HH = SZ(22); HW = SZ(g_r0 > 99900 ? 62 : g_r0 > 9900 ? 52 : 42);
    GX = HW; GB = V.h - SZ(28) - SZ(30); GR = V.w - SZ(12);
    FX = GX; FY = GY;
    for (int c = 0; c < s->fc; c++) FX += cw(c);
    for (int r = 0; r < s->fr; r++) FY += rh(r);
    if (g_r0 < s->fr) { g_r0 = s->fr; g_oy = 0; }
    if (g_c0 < s->fc) { g_c0 = s->fc; g_ox = 0; }
}
/* the left edge of column c, the top of row r, on the screen; far off is just outside */
static double cx(int c)
{
    const sheet_t *s = S();
    double x = GX;
    if (c <= s->fc && s->fc) { for (int i = 0; i < c; i++) x += cw(i); return x; }
    if (c < g_c0) return FX - 5000;
    x = FX - g_ox;
    for (int i = g_c0; i < c; i++) { x += cw(i); if (x > GR + 3000) return x; }
    return x;
}
static double ry(int r)
{
    const sheet_t *s = S();
    double y = GY;
    if (r <= s->fr && s->fr) { for (int i = 0; i < r; i++) y += rh(i); return y; }
    if (r < g_r0) return FY - 5000;
    y = FY - g_oy;
    for (int i = g_r0; i < r; i++) { y += rh(i); if (y > GB + 3000) return y; }
    return y;
}
static int col_at(int mx) { const sheet_t *s = S(); double x = GX; int c = 0; if (mx < FX) { while (c < s->fc - 1 && x + cw(c) <= mx) x += cw(c++); return c; } x = FX - g_ox; for (c = g_c0; c < MAXC - 1 && x + cw(c) <= mx; c++) x += cw(c); return c; }
static int row_at(int my) { const sheet_t *s = S(); double y = GY; int r = 0; if (my < FY) { while (r < s->fr - 1 && y + rh(r) <= my) y += rh(r++); return r; } y = FY - g_oy; for (r = g_r0; r < MAXR - 1 && y + rh(r) <= my; r++) y += rh(r); return r; }
static void scroll_y(double d)
{
    g_oy += d;
    while (g_oy < 0 && g_r0 > S()->fr) g_oy += rh(--g_r0);
    while (g_r0 < MAXR - 1 && g_oy >= rh(g_r0) && g_oy > 0) g_oy -= rh(g_r0++);
    if (g_oy < 0) g_oy = 0;
}
static void scroll_x(double d)
{
    g_ox += d;
    while (g_ox < 0 && g_c0 > S()->fc) g_ox += cw(--g_c0);
    while (g_c0 < MAXC - 1 && g_ox >= cw(g_c0) && g_ox > 0) g_ox -= cw(g_c0++);
    if (g_ox < 0) g_ox = 0;
}
static void show_cell(int r, int c)
{
    const sheet_t *s = S();
    double room;
    if (c >= s->fc) {
        if (c < g_c0 || (c == g_c0 && g_ox > 0)) { g_c0 = c; g_ox = 0; }
        else if (cx(c + 1) > GR) { double w = cw(c); room = GR - FX; g_c0 = c; g_ox = 0; while (w < room && g_c0 > s->fc) w += cw(--g_c0); if (w > room && g_c0 < c) g_ox = w - room; }
    }
    if (r >= s->fr) {
        if (r < g_r0 || (r == g_r0 && g_oy > 0)) { g_r0 = r; g_oy = 0; }
        else if (ry(r + 1) > GB) { double h = rh(r); room = GB - FY; g_r0 = r; g_oy = 0; while (h < room && g_r0 > s->fr) h += rh(--g_r0); if (h > room && g_r0 < r) g_oy = h - room; }
    }
}

/* ── widths and heights ── */
static int w256(double px) { return px <= 0 ? 0 : (int)ceil(px * 256 / 7); }
static void width_set(int c0, int c1, double px)         /* 0: hidden; < 0: as wide as what is in it */
{
    int rows, cols;
    edit(B);
    sheet_t *s = sheet_w(B, B->act);
    used(s, &rows, &cols);
    if (c1 - c0 > 2000) c1 = cols > c0 ? cols - 1 : c0;
    for (int c = c0; c <= c1; c++) {
        double w = px < 0 ? fit_col(B->act, c) : px;
        col_t *q = col_get(s, c);
        if (px == 0) { q->hidden = 1; continue; }
        q->hidden = 0;
        if (w <= 0) { q->w = 0; q->own = 0; } else { q->w = w256(w > 1700 ? 1700 : w < 4 ? 4 : w); q->own = 1; }
    }
}
static void height_set(int r0, int r1, double px)
{
    int rows, cols;
    edit(B);
    sheet_t *s = sheet_w(B, B->act);
    used(s, &rows, &cols);
    if (r1 - r0 > 100000) r1 = rows > r0 ? rows - 1 : r0;
    for (int r = r0; r <= r1; r++) {
        row_t *w = row_w(s, r);
        if (!w) return;
        w->hidden = px == 0;
        if (px > 0) { int h = (int)(px * 15 + .5); w->h = (uint16_t)(h > 8180 ? 8180 : h < 60 ? 60 : h); w->ownh = 1; }
        else if (px < 0) { int h = fit_row_h(B->act, r); w->ownh = 0; w->h = (uint16_t)(h == s->defh ? 0 : h); }
    }
}
static void unhide(int cols)
{
    rng_t a = B->sel;
    edit(B);
    sheet_t *s = sheet_w(B, B->act);
    if (cols) { for (int c = a.c0 ? a.c0 - 1 : 0; c <= a.c1 + 1 && c < s->nc; c++) s->c[c].hidden = 0; }
    else for (int r = a.r0 ? a.r0 - 1 : 0; r <= a.r1 + 1 && r < s->nr; r++) if (s->r[r] && s->r[r]->hidden) { row_t *w = row_w(s, r); if (w) w->hidden = 0; }
}
static void fit_rows(int r0, int r1)                     /* part of a change that was begun */
{
    sheet_t *s = sheet_w(B, B->act);
    for (int r = r0; r <= r1 && r < s->nr; r++) if (s->r[r] && !s->r[r]->ownh) { int h = fit_row_h(B->act, r); if (h == s->defh) h = 0; if (s->r[r]->h != h) { row_t *w = row_w(s, r); if (w) w->h = (uint16_t)h; } }
}
static void looks(void (*f)(style_t *, int), int v, int tall)
{
    g_group = 1;
    set_looks(B->sel, f, v);
    if (tall) fit_rows(B->sel.r0, B->sel.r1);
    g_group = 0;
}
/* after typing: a number that doesn't fit makes the column wider */
static void after_typing(int r, int c)
{
    const cell_t *q = cell_at(S(), r, c);
    if (!q || !q->t) return;
    val_t v = cell_val(B->act, r, c);
    const style_t *st = &B->st[q->st];
    if (st->wrap) fit_rows(r, r);
    if (v.t != C_NUM || merged(S(), r, c) || (c < S()->nc && S()->c[c].own)) return;
    sb_t o = { 0 };
    fmt_val(st, &v, 11, &o, 0);
    double w = o.n && o.p[0] != 1 ? text_px(st, o.p) + 8 : 0;
    sb_free(&o);
    if (w > col_px(S(), c)) col_get(sheet_w(B, B->act), c)->w = w256(w);
}

/* ── typing in a cell ── */
static int is_form(void) { return g_e[0] == '=' && g_ed; }
static int back(int i) { if (i > 0) do i--; while (i > 0 && (g_e[i] & 0xC0) == 0x80); return i; }
static int fwd(int i) { if (g_e[i]) do i++; while ((g_e[i] & 0xC0) == 0x80); return i; }
static void ed_put(int a, int b, const char *t, size_t n)                 /* t instead of a..b */
{
    size_t len = strlen(g_e);
    if (len - (size_t)(b - a) + n + 1 > sizeof g_e) return;
    memmove(g_e + a + n, g_e + b, len - (size_t)b + 1);
    memcpy(g_e + a, t, n);
    g_ec = g_ea = a + (int)n;
}
static void ed_type(const char *t, size_t n) { int a = g_ec < g_ea ? g_ec : g_ea, b = g_ec < g_ea ? g_ea : g_ec; ed_put(a, b, t, n); g_refa = -1; }
static void ed_begin(int mode, const char *with)          /* with: 0 what is in it */
{
    sb_t o = { 0 };
    if (g_ed) return;
    g_ed = mode; g_er = B->r; g_ek = B->c; g_es = B->act; g_bar = 0; g_refa = -1;
    cell_edit_text(S(), g_er, g_ek, &o);
    strlcpy(g_was, o.p ? o.p : "", sizeof g_was);
    if (o.n >= sizeof g_e) { g_ed = 0; sb_free(&o); hv_message("Sheets", "This text is too long to change here."); return; }
    strlcpy(g_e, with ? with : g_was, sizeof g_e);
    sb_free(&o);
    g_ec = g_ea = (int)strlen(g_e);
    B->sel = (rng_t){ g_er, g_er, (int16_t)g_ek, (int16_t)g_ek }; g_xr = g_er; g_xc = g_ek; sel_grow();
    g_show = 1;
}
static void ed_cancel(void) { if (!g_ed) return; g_ed = 0; g_refa = -1; if (B->act != g_es) { B->act = g_es; view_reset(); } sel(g_er, g_ek, 0); }
static int ed_end(void)                                  /* 0: it is no good yet, and the person goes on */
{
    if (!g_ed) return 1;
    if (g_e[0] == '=' && g_e[1] && strcmp(g_e, g_was)) {
        static const char *const b[] = { "Change it", "Keep it as text" };
        sb_t o = { 0 }; char why[120];
        int act = B->act;
        B->act = g_es;
        int ok = form_in(g_e + 1, &o, why, sizeof why);
        sb_free(&o);
        B->act = act;
        if (!ok && hv_dialog("This formula can't be worked out", why, b, 2) != 1) { g_ed = 2; if (B->act != g_es) { B->act = g_es; view_reset(); } sel(g_er, g_ek, 0); return 0; }
    }
    int other = B->act != g_es;
    g_ed = 0; g_refa = -1;
    if (other) { B->act = g_es; view_reset(); }
    sel(g_er, g_ek, 0);
    if (strcmp(g_e, g_was)) { g_group = 1; set_text(g_er, g_ek, g_e); after_typing(g_er, g_ek); g_group = 0; }
    if (g_nomem) { g_nomem = 0; hv_message("Sheets", "There is not enough memory left. Save, and close other apps."); }
    return 1;
}
/* may a click on a cell put it in the formula? */
static int may_point(void)
{
    if (!is_form() || g_ec != g_ea) return 0;
    if (g_refa >= 0 && g_ec == g_refb) return 1;
    int i = g_ec, q = 0;
    for (int k = 0; k < i; k++) if (g_e[k] == '"') q ^= 1;
    while (i > 0 && g_e[i - 1] == ' ') i--;
    return !q && i > 0 && strchr("=(,;+-*/^&<>:{", g_e[i - 1]) != 0;
}
static void point(int r, int c, int r2, int c2)
{
    sb_t o = { 0 };
    if (g_refa < 0) { g_refa = g_refb = g_ec; }
    g_pr = r; g_pc = c; g_xpr = r2; g_xpc = c2;
    const char *n = S()->name;
    if (B->act != g_es) {
        int plain = !(n[0] >= '0' && n[0] <= '9');
        for (const char *p = n; *p; p++) if (!((*p >= '0' && *p <= '9') || ((*p | 32) >= 'a' && (*p | 32) <= 'z') || *p == '_')) plain = 0;
        int a, b;
        if (ref_read(n, &a, &b)) plain = 0;
        if (plain) sb_puts(&o, n); else { sb_putc(&o, '\''); for (const char *p = n; *p; p++) { if (*p == '\'') sb_putc(&o, '\''); sb_putc(&o, *p); } sb_putc(&o, '\''); }
        sb_putc(&o, '!');
    }
    int a = r < r2 ? r : r2, b = r < r2 ? r2 : r, d = c < c2 ? c : c2, e = c < c2 ? c2 : c;
    const rng_t *m = a == b && d == e ? merged(S(), a, d) : 0;
    if (m) { a = b = m->r0; d = e = m->c0; }
    if (a == 0 && b == MAXR - 1) { char t[8]; for (int k = 0; k < 2; k++) { sb_t q = { 0 }; ref_name(&q, 0, k ? e : d); q.p[q.n - 1] = 0; strlcpy(t, q.p, sizeof t); sb_free(&q); if (k) sb_putc(&o, ':'); sb_puts(&o, t); } }
    else if (d == 0 && e == MAXC - 1) sb_printf(&o, "%d:%d", a + 1, b + 1);
    else { ref_name(&o, a, d); if (a != b || d != e) { sb_putc(&o, ':'); ref_name(&o, b, e); } }
    int at = g_refa;
    ed_put(g_refa, g_refb, o.p, o.n);
    g_refa = at; g_refb = at + (int)o.n;
    sb_free(&o);
}
static void dollars(void)                                /* F4: A1, $A$1, A$1, $A1 */
{
    fref_t f[100];
    int n = form_refs(g_e + 1, g_es, f, 100);
    for (int i = 0; i < n; i++) {
        int a = f[i].a + 1, b = f[i].b + 1, k = 0;
        if (g_ec < a || g_ec > b) continue;
        char t[160]; int st = -1;
        const char *p = g_e + a, *e = g_e + b, *ex = 0;
        for (const char *q = p; q < e; q++) if (*q == '!') ex = q;
        if (ex) { if (ex + 1 - p > 100) return; memcpy(t, p, (size_t)(ex + 1 - p)); k = (int)(ex + 1 - p); p = ex + 1; }
        const char *q = p;
        int d0 = *q == '$', d1 = 0;
        for (q++; q < e && *q != ':'; q++) if (*q == '$') d1 = 1;
        st = d0 && d1 ? 2 : d1 ? 3 : d0 ? 0 : 1;             /* the next one */
        while (p < e) {
            if (st == 1 || st == 3) t[k++] = '$';
            while (p < e && *p != ':' && !(*p >= '0' && *p <= '9')) { if (*p != '$') t[k++] = *p; p++; }
            if (st == 1 || st == 2) t[k++] = '$';
            while (p < e && *p != ':') { if (*p != '$') t[k++] = *p; p++; }
            if (p < e) { t[k++] = ':'; p++; }
        }
        ed_put(a, b, t, (size_t)k);
        g_refa = -1;
        return;
    }
}
/* the word before the caret, when it can be the beginning of a function */
static int fn_word(int *a)
{
    int i = g_ec;
    if (!is_form() || g_ec != g_ea) return 0;
    while (i > 1 && (((g_e[i - 1] | 32) >= 'a' && (g_e[i - 1] | 32) <= 'z') || g_e[i - 1] == '.')) i--;
    if (i == g_ec || (g_e[i - 1] >= '0' && g_e[i - 1] <= '9') || strchr("$\"'!_", g_e[i - 1])) return 0;
    if (((g_e[g_ec] | 32) >= 'a' && (g_e[g_ec] | 32) <= 'z') || g_e[g_ec] == '(') return 0;
    *a = i;
    return g_ec - i;
}
static const char *fn_around(void)                       /* the help of the function the caret is in */
{
    int depth = 0, quote = 0;
    if (!is_form()) return 0;
    for (int i = g_ec - 1; i > 0; i--) {
        if (g_e[i] == '"') quote ^= 1;
        if (quote) continue;
        if (g_e[i] == ')') depth++;
        if (g_e[i] == '(' && depth-- == 0) {
            int b = i, a = i;
            while (a > 1 && (((g_e[a - 1] | 32) >= 'a' && (g_e[a - 1] | 32) <= 'z') || (g_e[a - 1] >= '0' && g_e[a - 1] <= '9') || g_e[a - 1] == '.')) a--;
            if (a < b) return fn_help(g_e + a, (size_t)(b - a));
            depth = 0;
        }
    }
    return 0;
}

static const uint32_t REFC[6] = { 0x2563EB, 0xDC2626, 0x7C3AED, 0x059669, 0xD97706, 0xDB2777 };
/* the text being typed, in a box; returns the place under mx, or -1. hit: only that */
static int ed_text(int x, int y, int w, int h, int face, double em, uint32_t fg, int bar, int hit, int mx, int my)
{
    static int skip[2];                                    /* what is scrolled off */
    int asc, desc, gap, wide = 0, cx0 = 0, line = 0, cline = 0, best = 0;
    double bd = 1e9;
    font_metrics(face, &asc, &desc, &gap);
    int lh = (int)((asc + desc + gap) * em / F_EM + .5), base = (int)((asc + gap / 2) * em / F_EM + .5);
    if (lh < 1) lh = 1;
    fref_t f[60]; int nf = is_form() ? form_refs(g_e + 1, g_es, f, 60) : 0;
    double X = 0;
    const char *p = g_e, *e = g_e + strlen(g_e);
    for (;;) {                                           /* where the caret is */
        if (p - g_e == g_ec) { cx0 = (int)X; cline = line; }
        if (p >= e) break;
        uint32_t c = utf8_next(&p, e);
        if (c == '\n' && !bar) { line++; X = 0; continue; }
        X += font_adv(face, c == '\n' ? ' ' : c) * em / F_EM;
        if (X > wide) wide = (int)X;
    }
    int *sk = &skip[bar], room = w - SZ(8);
    if (!hit) {
        if (cx0 - *sk > room) *sk = cx0 - room;
        if (cx0 - *sk < 0) *sk = cx0;
        if (wide <= room) *sk = 0;
    }
    int top = bar ? (h - lh) / 2 : 0;
    if (bar) cline = 0;
    else if ((cline + 1) * lh > h) top = h - (cline + 1) * lh;
    view_t v = V;
    if (v.x0 < x) v.x0 = x;
    if (v.x1 > x + w) v.x1 = x + w;
    if (v.y0 < y) v.y0 = y;
    if (v.y1 > y + h) v.y1 = y + h;
    int s0 = g_ec < g_ea ? g_ec : g_ea, s1 = g_ec < g_ea ? g_ea : g_ec, active = bar == g_bar;
    for (p = g_e, X = 0, line = 0;;) {
        int at = (int)(p - g_e), sx = x + SZ(3) + (int)X - *sk, sy = y + top + line * lh;
        if (hit) { double d = fabs((double)mx - sx) + (my < sy ? sy - my : my >= sy + lh ? my - sy - lh + 1 : 0) * 1000.0; if (d < bd) { bd = d; best = at; } }
        if (p >= e) break;
        uint32_t c = utf8_next(&p, e), col = fg;
        double a = font_adv(face, c == '\n' ? ' ' : c) * em / F_EM;
        if (!hit) {
            for (int i = 0; i < nf; i++) if (at - 1 >= f[i].a && at - 1 < f[i].b) { int k = 0; for (int q = 0; q < i; q++) if (f[q].sh != f[i].sh || memcmp(&f[q].r, &f[i].r, sizeof f[i].r)) k++; col = REFC[k % 6]; }
            if (at >= s0 && at < s1 && active) v_fill(&v, sx, sy, (int)(a + 1), lh, 0xB9D2FB), col = 0;
            if (c != '\n') font_draw(&v, face, c, (int)(em * 64), sx * 64, (sy + base) * 64, col);
        }
        if (c == '\n' && !bar) { line++; X = 0; } else X += a;
    }
    if (hit) return best;
    if (active && !g_names && ((hv_ms() - g_acted) / 500 % 2 == 0)) v_fill(&v, x + SZ(3) + cx0 - *sk, y + top + cline * lh + 1, SZ(1) > 1 ? 2 : 1, lh - 2, fg);
    return wide;
}

/* ── copying ── */
static void val_show(int sh, int r, int c, sb_t *o)
{
    val_t v = cell_val(sh, r, c);
    if (!v.t) return;
    size_t at = o->n;
    fmt_val(&B->st[cell_st(B->s[sh], r, c)], &v, 0, o, 0);
    if (o->n > at && o->p[at] == 1) { o->n = at; num_text(v.n, o); }
}
static void clamp_sel(rng_t *a)
{
    int rows, cols;
    used(S(), &rows, &cols);
    if (whole_c(*a) || a->r1 >= rows + 1000) a->r1 = rows > a->r0 ? rows - 1 : a->r0;
    if (whole_r(*a) || a->c1 >= cols + 100) a->c1 = (int16_t)(cols > a->c0 ? cols - 1 : a->c0);
}
static void copy_sel(int cut)
{
    sb_t o = { 0 };
    rng_t a = B->sel;
    clip_clear();
    clamp_sel(&a);
    for (int r = a.r0; r <= a.r1 && o.n < 1 << 20; r++) {
        for (int c = a.c0; c <= a.c1; c++) {
            if (c > a.c0) sb_putc(&o, '\t');
            sb_t t = { 0 };
            val_show(B->act, r, c, &t);
            for (size_t i = 0; i < t.n; i++) sb_putc(&o, t.p[i] == '\n' || t.p[i] == '\t' ? ' ' : t.p[i]);
            sb_free(&t);
        }
        sb_putc(&o, '\n');
    }
    if (one(B->sel) && o.n) o.n--;
    sb_putc(&o, 0);
    hv_copy(o.p ? o.p : "", o.n ? (int)o.n - 1 : 0);
    g_cptext = o.p;
    g_cp = S(); g_cpr = B->sel; g_cut = cut;
    calc_all();
}
static void paste_text(const char *t, size_t n)
{
    int r = B->r, c = B->c, r1 = r, c1 = c;
    g_group = 1;
    edit(B);
    sheet_t *s = sheet_w(B, B->act);
    const char *p = t, *e = t + n;
    int utf = 1;
    for (const char *q = t; q < e;) if (utf8_next(&q, e) == 0xFFFD) { utf = 0; break; }
    while (p < e && r < MAXR) {
        c = B->c;
        for (;;) {
            sb_t o = { 0 };
            if (p < e && *p == '"' && memchr(p + 1, '"', (size_t)(e - p - 1))) {       /* a cell with a return in it, as Excel puts it */
                const char *q = p + 1;
                while (q < e && !(*q == '"' && (q + 1 >= e || q[1] != '"'))) { if (*q == '"') q++; q++; }
                if (q < e && (q + 1 >= e || q[1] == '\t' || q[1] == '\n' || q[1] == '\r')) { for (p++; p < q; p++) { if (*p == '"') p++; sb_putc(&o, *p); } p++; }
            }
            while (p < e && *p != '\t' && *p != '\n' && *p != '\r') { if (utf) sb_putc(&o, *p); else sb_utf8(&o, (uint8_t)*p); p++; }
            sb_putc(&o, 0);
            if (c < MAXC && o.p) { put_cell(s, r, c, o.p); if (o.p[0]) after_typing(r, c); }
            sb_free(&o);
            if (c > c1) c1 = c;
            if (p < e && *p == '\t') { p++; c++; continue; }
            break;
        }
        if (p < e && *p == '\r') p++;
        if (p < e && *p == '\n') p++;
        r1 = r++;
    }
    g_group = 0;
    calc_regen();
    sel_rng((rng_t){ B->r, r1, B->c, (int16_t)(c1 < MAXC ? c1 : MAXC - 1) });
}
static void paste(int what)
{
    enum { CAP = 65536 };
    char *b = malloc(CAP);
    if (!b) return;
    int n = hv_paste(b, CAP);
    if (n < 0) n = 0;
    int mine = 0;
    if (g_cp && g_cptext && (int)strlen(g_cptext) >= n && !strncmp(g_cptext, b, (size_t)n) && (n > 0 || !g_cptext[0] || n == 0)) for (int i = 0; i < B->n; i++) if (B->s[i]->id == g_cp->id || B->s[i] == g_cp) mine = 1;
    if (mine) {
        rng_t a = g_cpr, t = B->sel;
        int h = a.r1 - a.r0 + 1, w = a.c1 - a.c0 + 1, th = t.r1 - t.r0 + 1, tw = t.c1 - t.c0 + 1;
        int nr = !g_cut && h < 10000 && th % h == 0 && !whole_c(t) && !whole_c(a) ? th / h : 1, nc = !g_cut && w < 1000 && tw % w == 0 && !whole_r(t) && !whole_r(a) ? tw / w : 1;
        if (nr * nc > 20000) nr = nc = 1;
        const sheet_t *from = g_cp;
        g_group = 1;
        for (int i = 0; i < nr; i++) for (int k = 0; k < nc; k++) paste_cells(from, a, t.r0 + i * h, t.c0 + k * w, g_cut, what);
        g_group = 0;
        B->r = t.r0; B->c = t.c0;
        if (!whole_c(a) && !whole_r(a)) sel_rng((rng_t){ t.r0, t.r0 + h * nr - 1, t.c0, (int16_t)(t.c0 + w * nc - 1) });
        if (g_cut) clip_clear();
    } else if (n > 0) paste_text(b, (size_t)n);
    free(b);
    g_show = 1;
}

/* ── looks ── */
static void f_bold(style_t *s, int v) { s->bold = (uint8_t)v; }
static void f_italic(style_t *s, int v) { s->italic = (uint8_t)v; }
static void f_under(style_t *s, int v) { s->under = (uint8_t)v; }
static void f_strike(style_t *s, int v) { s->strike = (uint8_t)v; }
static void f_color(style_t *s, int v) { s->color = (uint32_t)v; }
static void f_fill(style_t *s, int v) { s->fill = (uint32_t)v; }
static void f_size(style_t *s, int v) { s->size = (int16_t)v; }
static void f_ha(style_t *s, int v) { s->ha = (uint8_t)v; if (v != 1 && v != 3) s->indent = 0; }
static void f_va(style_t *s, int v) { s->va = (uint8_t)v; }
static void f_wrap(style_t *s, int v) { s->wrap = (uint8_t)v; }
static void f_indent(style_t *s, int v) { int k = s->indent + v; s->indent = (uint8_t)(k < 0 ? 0 : k > 15 ? 15 : k); if (v > 0 && s->ha != 3) s->ha = 1; }
static const char *g_str;
static void f_font(style_t *s, int v) { (void)v; s->font = g_str; }
static void f_fmt(style_t *s, int v) { (void)v; s->fmt = g_str; }
static void f_plain(style_t *s, int v) { (void)v; int32_t base = s->base; *s = B->st[0]; s->base = base; }
static void f_dec(style_t *s, int v)                     /* a decimal more or less */
{
    char o[200]; int n = 0, changed = 0;
    const char *p = strcmp(s->fmt, "General") ? s->fmt : "0";
    if (!strcmp(p, "@") || fmt_isdate(p)) return;
    while (*p && n < 180) {
        if (*p == '"') { o[n++] = *p++; while (*p && *p != '"' && n < 180) o[n++] = *p++; if (*p) o[n++] = *p++; continue; }
        if (*p == '[') { while (*p && *p != ']' && n < 180) o[n++] = *p++; continue; }
        if (*p == '\\' && p[1]) { o[n++] = *p++; o[n++] = *p++; continue; }
        if (*p == '0' || *p == '#') {
            while (*p == '0' || *p == '#' || *p == ',') o[n++] = *p++;
            int d = 0;
            if (*p == '.') { p++; while (*p == '0' || *p == '#' || *p == '?') { d++; p++; } }
            d += v; if (d < 0) d = 0;
            if (d > 15) d = 15;
            if (d) { o[n++] = '.'; while (d--) o[n++] = '0'; }
            changed = 1;
            while (*p && *p != ';' && n < 180) o[n++] = *p++;
            continue;
        }
        o[n++] = *p++;
    }
    o[n] = 0;
    if (changed) s->fmt = keep(o);
}
static void set_fmt(const char *f) { g_str = keep(f); looks(f_fmt, 0, 0); }
static const char *const FMT_NAME[] = { "Automatic", "1234.50", "1,234.50", "Euro", "Dollar", "Percent", "23-12-2026", "23 December 2026", "Wed 23 Dec", "14:30", "1/2", "1.2E+03", "Text", "Own format..." };
static const char *const FMT_CODE[] = { "General", "0.00", "#,##0.00", "[$\xE2\x82\xAC-2] #,##0.00", "[$$-409]#,##0.00", "0%", "dd-mm-yyyy", "d mmmm yyyy", "ddd d mmm", "h:mm", "# ?/?", "0.00E+00", "@" };
enum { NFMT = 13 };
static void own_format(void)
{
    char b[120]; int n = 0;
    const char *s = B->st[cell_st(S(), B->r, B->c)].fmt, *e = s + strlen(s);
    while (s < e && n < 119) b[n++] = latin1(utf8_next(&s, e));
    b[n] = 0;
    ui_field_t f = { "Format", b, sizeof b, 0, 0, 0, 0 };
    if (!ui_form("Own number format", "As in Excel: 0.00  #,##0  dd-mm-yyyy  0.0%  \"km\"", &f, 1, "OK") || !b[0]) return;
    sb_t o = { 0 };
    for (n = 0; b[n]; n++) sb_utf8(&o, (uint8_t)b[n]);
    sb_putc(&o, 0);
    set_fmt(o.p);
    sb_free(&o);
}
static void fmt_menu(int x, int y) { int r = hv_menu(x, y, FMT_NAME, NFMT + 1); if (r == NFMT) own_format(); else if (r >= 0) set_fmt(FMT_CODE[r]); }

/* ── what the menus do ── */
static void go_sheet(int i)
{
    if (i < 0 || i >= B->n || i == B->act) return;
    if (g_ed && !may_point() && !ed_end()) return;
    sheet_t *s = S();
    s->cr0 = B->r; s->cc0 = B->c;
    B->act = i;
    if (!g_ed) { sel(S()->cr0, S()->cc0, 0); }
    view_reset();
}
static int name_ok(const char *n, int self)
{
    if (!n[0] || strlen(n) > 31) { hv_message("Name", "A name has 1 to 31 characters."); return 0; }
    if (strpbrk(n, "[]:*?/\\") || n[0] == '\'') { hv_message("Name", "A name can't have [ ] : * ? / or \\ in it."); return 0; }
    int k = sheet_find(B, n, strlen(n));
    if (k >= 0 && k != self) { hv_message("Name", "There is a sheet with this name already."); return 0; }
    return 1;
}
static void rename_sheet(int i)
{
    char b[40]; int n = 0;
    const char *s = B->s[i]->name, *e = s + strlen(s);
    while (s < e && n < 31) b[n++] = latin1(utf8_next(&s, e));
    b[n] = 0;
    ui_field_t f = { "Name", b, 32, 0, 0, 0, 0 };
    if (!ui_form("Name of the sheet", 0, &f, 1, "OK")) return;
    sb_t o = { 0 };
    for (n = 0; b[n]; n++) sb_utf8(&o, (uint8_t)b[n]);
    sb_putc(&o, 0);
    if (name_ok(o.p, i) && strcmp(o.p, B->s[i]->name)) sheet_rename(i, o.p);
    sb_free(&o);
}
static void new_sheet(void)
{
    char n[20];
    edit(B);
    for (int k = B->n + 1; ; k++) { snprintf(n, sizeof n, "Sheet%d", k); if (sheet_find(B, n, strlen(n)) < 0) break; }
    sheet_t *s = sheet_new(B, keep(n));
    if (!s) return;
    S()->cr0 = B->r; S()->cc0 = B->c;
    sheet_add(B, B->act + 1, s);
    for (int q = 0; q < B->nnm; q++) if (B->nm[q].sheet > B->act) B->nm[q].sheet++;
    B->act++;
    sel(0, 0, 0); view_reset(); calc_regen();
}
static void tab_menu(int i)
{
    static const char *const it[] = { "Name...", "Make a copy", "Move left", "Move right", "Delete" }, *const yn[] = { "Delete", "Cancel" };
    char m[120];
    go_sheet(i);
    if (B->act != i || !ed_end()) return;
    int r = hv_menu(U.mx, U.my, it, B->n > 1 ? 5 : 4), rows, cols;
    if (r == 0) rename_sheet(i);
    if (r == 1) { sheet_copy_of(i); view_reset(); }
    if (r == 2) sheet_move(i, i - 1);
    if (r == 3) sheet_move(i, i + 1);
    if (r == 4) {
        used(S(), &rows, &cols);
        snprintf(m, sizeof m, "Delete %.40s and everything on it?", S()->name);
        if (rows && hv_dialog("Delete the sheet", m, yn, 2) != 0) return;
        sheet_del(i); sel(S()->cr0, S()->cc0, 0); view_reset();
    }
}
static int num_at(int r, int c) { return r >= 0 && c >= 0 && cell_val(B->act, r, c).t == C_NUM; }
static void auto_sum(const char *fn)
{
    rng_t a = B->sel;
    sb_t o = { 0 };
    if (!ed_end()) return;
    if (!one(a) && !merged(S(), a.r0, a.c0)) {           /* under each column, or beside a row */
        clamp_sel(&a);
        int across = a.r0 == a.r1, last = 1;
        for (int c = a.c0; c <= a.c1 && !across; c++) if (there(a.r1, c)) last = 0;
        g_group = 1;
        if (across) { int to = there(a.r0, a.c1) ? a.c1 + 1 : a.c1; sb_printf(&o, "=%s(", fn); ref_name(&o, a.r0, a.c0); sb_putc(&o, ':'); ref_name(&o, a.r0, to - 1); sb_putc(&o, ')'); if (to < MAXC) { set_text(a.r0, to, o.p); after_typing(a.r0, to); sel(a.r0, to, 0); } }
        else {
            int to = last && a.r1 > a.r0 ? a.r1 : a.r1 + 1;
            for (int c = a.c0; c <= a.c1 && to < MAXR; c++) {
                int any = 0;
                for (int r = a.r0; r < to && !any; r++) any = num_at(r, c);
                if (!any) continue;
                o.n = 0; sb_printf(&o, "=%s(", fn); ref_name(&o, a.r0, c); sb_putc(&o, ':'); ref_name(&o, to - 1, c); sb_putc(&o, ')');
                set_text(to, c, o.p); after_typing(to, c);
            }
            sel_rng((rng_t){ to, to, a.c0, a.c1 });
        }
        g_group = 0;
        sb_free(&o);
        g_show = 1;
        return;
    }
    int r = B->r, c = B->c, r0 = r, c0 = c;
    while (num_at(r0 - 1, c)) r0--;
    if (r0 == r) while (num_at(r, c0 - 1)) c0--;
    sb_printf(&o, "=%s(", fn);
    int from = (int)o.n;
    if (r0 < r || c0 < c) { ref_name(&o, r0, c0); sb_putc(&o, ':'); ref_name(&o, r0 < r ? r - 1 : r, r0 < r ? c : c - 1); }
    int to = (int)o.n;
    sb_puts(&o, ")");
    ed_begin(1, o.p);
    g_ec = g_ea = to;
    if (to > from) { g_refa = from; g_refb = to; g_pr = r0; g_pc = c0; g_xpr = r0 < r ? r - 1 : r; g_xpc = r0 < r ? c : c - 1; }
    sb_free(&o);
}
static void fn_menu(int x, int y)
{
    static const char *const it[] = { "Sum", "Average", "Count the numbers", "Count what is filled", "Smallest", "Biggest", "If ... then ... else", "Sum if", "Count if", "Look up in a table", "Round", "Today" };
    static const char *const fn[] = { "SUM", "AVERAGE", "COUNT", "COUNTA", "MIN", "MAX", "IF", "SUMIF", "COUNTIF", "VLOOKUP", "ROUND", "TODAY" };
    int r = hv_menu(x, y, it, 12);
    if (r < 0) return;
    if (r < 6 && !g_ed) { auto_sum(fn[r]); return; }
    char b[24];
    snprintf(b, sizeof b, "%s%s(%s", g_ed ? "" : "=", fn[r], r == 11 ? ")" : "");
    if (g_ed) ed_type(b, strlen(b)); else ed_begin(1, b);
}
/* sorts what is selected; one cell stands for the table around it */
static void sort(int down)
{
    rng_t a = B->sel;
    int col = B->c;
    if (one(a)) {
        for (int again = 1; again;) {
            again = 0;
            for (int c = a.c0; c <= a.c1; c++) { if (a.r0 && there(a.r0 - 1, c)) { a.r0--; again = 1; } if (there(a.r1 + 1, c)) { a.r1++; again = 1; } }
            for (int r = a.r0; r <= a.r1; r++) { if (a.c0 && there(r, a.c0 - 1)) { a.c0--; again = 1; } if (there(r, a.c1 + 1)) { a.c1++; again = 1; } }
        }
    } else clamp_sel(&a);
    for (int i = 0; i < S()->nm; i++) { rng_t m = S()->m[i]; if (m.r1 >= a.r0 && m.r0 <= a.r1 && m.c1 >= a.c0 && m.c0 <= a.c1) { hv_message("Sort", "There are merged cells in it. Split them first."); return; } }
    /* a first row that looks different is a heading */
    int head = 0;
    if (a.r1 > a.r0) for (int c = a.c0; c <= a.c1; c++) { val_t t = cell_val(B->act, a.r0, c), u = cell_val(B->act, a.r0 + 1, c); if ((t.t == C_STR && u.t == C_NUM) || (t.t == C_STR && B->st[cell_st(S(), a.r0, c)].bold && !B->st[cell_st(S(), a.r0 + 1, c)].bold)) head = 1; if (t.t == C_NUM) { head = 0; break; } }
    if (head) a.r0++;
    if (a.r1 <= a.r0) return;
    sort_range(a, col, down);
    int r = B->r;
    B->sel = a; B->r = r < a.r0 ? a.r0 : r; g_xr = a.r1; g_xc = a.c1; B->c = (int16_t)col;
}
static void fill_way(int right)
{
    rng_t a = B->sel, f = a;
    if (right ? a.c0 == a.c1 : a.r0 == a.r1) { if (right ? !a.c0 : !a.r0) return; if (right) { f.c0--; a.c0--; } else { f.r0--; a.r0--; } }
    clamp_sel(&a);
    if (right) f.c1 = f.c0; else f.r1 = f.r0;
    f.r1 = right ? a.r1 : f.r1; f.c1 = right ? f.c1 : a.c1;
    /* the same thing, not a series: one row of numbers does that by itself */
    sheet_t *s = S(); s->ref++;
    g_group = 1;
    edit(B);
    if (right) { rng_t q = f; for (int c = a.c0 + 1; c <= a.c1; c++) paste_cells(s, q, a.r0, c, 0, 0); }
    else for (int r = a.r0 + 1; r <= a.r1; r++) paste_cells(s, f, r, a.c0, 0, 0);
    g_group = 0;
    s->ref--;
}
static void freeze(void)
{
    sheet_t *s;
    edit(B);
    s = sheet_w(B, B->act);
    if (s->fr || s->fc) { s->fr = s->fc = 0; return; }
    int r = B->r - g_r0, c = B->c - g_c0;                  /* what is above and left of the cell, from the first one seen */
    if (g_r0 || g_c0) { r = B->r; c = B->c; }
    if (r > 60 || c > 30) { hv_message("Freeze", "Pick a cell nearer to the top left: what is above and left of it stays."); edit_undo(B); return; }
    s->fr = r < 0 ? 0 : r; s->fc = c < 0 ? 0 : c;
    g_r0 = s->fr; g_c0 = s->fc; g_oy = g_ox = 0;
}
static void put_date(int time)
{
    hv_date t = hv_now();
    char b[40];
    if (time) snprintf(b, sizeof b, "%d:%02d", t.hour, t.minute); else snprintf(b, sizeof b, "%02d-%02d-%04d", t.day, t.month, t.year);
    if (g_ed) ed_type(b, strlen(b)); else ed_begin(1, b);
}

/* ── finding ── */
static int has_text(const char *h, const char *w, size_t *at, size_t *len)        /* w is the field's Latin-1 */
{
    const char *e = h + strlen(h);
    for (const char *p = h; p < e;) {
        const char *q = p; const uint8_t *k = (const uint8_t *)w;
        while (*k && q < e) { uint32_t c = utf8_next(&q, e); if (c != *k && (g_case || to_lower(c) != to_lower(*k))) break; k++; }
        if (!*k) { *at = (size_t)(p - h); *len = (size_t)(q - p); return 1; }
        utf8_next(&p, e);
    }
    return 0;
}
static int cell_has(int r, int c)
{
    sb_t o = { 0 }; size_t a, b; int y = 0;
    const cell_t *q = cell_at(S(), r, c);
    if (!q || !q->t) return 0;
    val_show(B->act, r, c, &o); sb_putc(&o, 0);
    y = has_text(o.p, g_what, &a, &b);
    if (!y) { o.n = 0; cell_edit_text(S(), r, c, &o); sb_putc(&o, 0); y = has_text(o.p, g_what, &a, &b); }
    sb_free(&o);
    return y;
}
static void find(int back)
{
    int rows, cols;
    if (!g_what[0]) return;
    if (!ed_end()) return;
    used(S(), &rows, &cols);
    int64_t n = (int64_t)rows * cols, at = (int64_t)B->r * cols + (B->c < cols ? B->c : cols - 1);
    if (B->r >= rows) at = back ? n : -1;
    for (int64_t i = 0; i < n; i++) {
        at += back ? -1 : 1;
        if (at >= n) at = 0;
        if (at < 0) at = n - 1;
        int r = (int)(at / cols), c = (int)(at % cols);
        if (!S()->r[r]) { if (!back) { at = (int64_t)(r + 1) * cols - 1; i += cols - c - 1; } continue; }
        if (cell_has(r, c)) { sel(r, c, 0); g_show = 1; g_found[0] = 0; return; }
    }
    strcpy(g_found, "Not found");
}
static int swap_in(int r, int c)                         /* how many */
{
    sb_t o = { 0 }, t = { 0 }; size_t a, l; int n = 0;
    cell_edit_text(S(), r, c, &o); sb_putc(&o, 0);
    const char *p = o.p;
    while (has_text(p, g_what, &a, &l)) { sb_add(&t, p, a); for (const char *w = g_with; *w; w++) sb_utf8(&t, (uint8_t)*w); p += a + l; n++; if (!l) break; }
    sb_puts(&t, p); sb_putc(&t, 0);
    if (n) set_text(r, c, t.p);
    sb_free(&o); sb_free(&t);
    return n;
}
static void replace(int all)
{
    int rows, cols, n = 0;
    if (!g_what[0] || !ed_end()) return;
    if (!all) { if (cell_has(B->r, B->c)) swap_in(B->r, B->c); find(0); return; }
    used(S(), &rows, &cols);
    g_group = 1;
    for (int r = 0; r < rows; r++) if (S()->r[r]) for (int c = 0; c < cols; c++) if (there(r, c)) n += swap_in(r, c);
    g_group = 0;
    snprintf(g_found, sizeof g_found, "%d replaced", n);
}

/* ── commands ── */
enum { C_NEW, C_OPEN, C_SAVE, C_SAVEAS, C_PDF, C_CLOSE, C_UNDO, C_REDO, C_CUT, C_COPY, C_PASTE, C_VALUES, C_LOOKS, C_ALL, C_FIND,
       C_ROW, C_COL, C_ROWDEL, C_COLDEL, C_SHEET, C_DATE, C_TIME, C_CLEAR, C_SORT, C_SORTD, C_FILLD, C_FILLR, C_HIDER, C_HIDEC, C_SHOWR, C_SHOWC, C_FITR, C_FITC, C_PLAIN, C_MERGE, C_FREEZE, C_GRID, C_WIDTH };
static void after_undo(void)
{
    if (B->act >= B->n) B->act = B->n - 1;
    rng_t a = B->sel;
    g_xr = B->r == a.r0 ? a.r1 : a.r0; g_xc = B->c == a.c0 ? a.c1 : a.c0;
    if (S()->fr > g_r0) g_r0 = S()->fr;
    if (g_cut) clip_clear();
    int ok = 0;
    for (int i = 0; i < B->n; i++) if (g_cp && B->s[i] == g_cp) ok = 1;
    if (!ok) clip_clear();
    g_show = 1;
}
static void cmd(int c)
{
    rng_t a = B->sel;
    if (c != C_OPEN && c != C_NEW && c != C_CLOSE && c != C_DATE && c != C_TIME && !ed_end()) return;
    g_show = c != C_SAVE && c != C_ALL && c != C_COPY && c != C_CUT;
    /* what was copied is seen as it was then: a change of its sheet keeps the old one alive in the undo list */
    switch (c) {
    case C_NEW: if (may_leave()) { fresh(); kept_forget(); } break;
    case C_OPEN: if (may_leave()) { char p[HV_PATH_MAX]; strcpy(p, g_path); char *b = strrchr(p, '/'); if (b) b[1] = 0; else p[0] = 0; if (hv_pick_open("Open a workbook", "xlsx csv xlsm", p, sizeof p)) open_path(p); } break;
    case C_SAVE: save(0); break;
    case C_SAVEAS: save(1); break;
    case C_PDF: export_pdf(); break;
    case C_CLOSE: if (may_leave()) g_quit = 1; break;
    case C_UNDO: { int was = B->act; edit_undo(B); after_undo(); if (was != B->act) view_reset(); break; }
    case C_REDO: { int was = B->act; edit_redo(B); after_undo(); if (was != B->act) view_reset(); break; }
    case C_CUT: copy_sel(1); break;
    case C_COPY: copy_sel(0); break;
    case C_PASTE: paste(0); break;
    case C_VALUES: paste(1); break;
    case C_LOOKS: paste(2); break;
    case C_ALL: B->sel = (rng_t){ 0, MAXR - 1, 0, MAXC - 1 }; g_xr = MAXR - 1; g_xc = MAXC - 1; break;
    case C_FIND: g_find = 1; g_focus[0] = 1; g_focus[1] = 0; g_found[0] = 0; break;
    case C_ROW: if (!whole_c(a)) rows_ins(a.r0, a.r1 - a.r0 + 1); break;
    case C_COL: if (!whole_r(a)) cols_ins(a.c0, a.c1 - a.c0 + 1); break;
    case C_ROWDEL: if (!whole_c(a)) { rows_del(a.r0, a.r1 - a.r0 + 1); sel(a.r0, whole_r(a) ? 0 : B->c, 0); } break;
    case C_COLDEL: if (!whole_r(a)) { cols_del(a.c0, a.c1 - a.c0 + 1); sel(whole_c(a) ? 0 : B->r, a.c0, 0); } break;
    case C_SHEET: new_sheet(); break;
    case C_DATE: put_date(0); break;
    case C_TIME: put_date(1); break;
    case C_CLEAR: clear_range(a, 0); break;
    case C_SORT: sort(0); break;
    case C_SORTD: sort(1); break;
    case C_FILLD: fill_way(0); break;
    case C_FILLR: fill_way(1); break;
    case C_HIDER: if (!whole_c(a)) height_set(a.r0, a.r1, 0); break;
    case C_HIDEC: if (!whole_r(a)) width_set(a.c0, a.c1, 0); break;
    case C_SHOWR: unhide(0); break;
    case C_SHOWC: unhide(1); break;
    case C_FITR: height_set(a.r0, a.r1, -1); break;
    case C_FITC: width_set(a.c0, a.c1, -1); break;
    case C_PLAIN: looks(f_plain, 0, 1); break;
    case C_MERGE: {
        const rng_t *m = merged(S(), a.r0, a.c0);
        if (m) unmerge(a); else if (!one(a)) { g_group = 1; merge(a); set_looks(a, f_ha, 2); g_group = 0; }
        break; }
    case C_FREEZE: freeze(); break;
    case C_GRID: edit(B); sheet_w(B, B->act)->nogrid ^= 1; break;
    case C_WIDTH: {
        char w[12], h[12];
        snprintf(w, sizeof w, "%d", (int)col_px(S(), a.c0)); snprintf(h, sizeof h, "%d", (int)(row_px(S(), a.r0) + .5));
        char ww[12], hh[12]; strcpy(ww, w); strcpy(hh, h);
        ui_field_t f[2] = { { "Width", w, sizeof w, 0, 0, 0, 0 }, { "Height", h, sizeof h, 0, 0, 0, 0 } };
        if (!ui_form("Size of the cells", "In pixels: 64 by 20 is the usual size.", f, 2, "OK")) break;
        g_group = 1;
        if (strcmp(w, ww) && atoi(w) > 0) width_set(a.c0, a.c1, atoi(w));
        if (strcmp(h, hh) && atoi(h) > 0) height_set(a.r0, a.r1, atoi(h));
        g_group = 0;
        break; }
    }
    if (g_nomem) { g_nomem = 0; hv_message("Sheets", "There is not enough memory left. Save, and close other apps."); }
}
static void zoom_to(int z) { if (z < 40) z = 40; if (z > 300) z = 300; S()->zoom = z; g_show = 1; }

/* ── the top of the window ── */
enum { A_NONE, A_FILE, A_EDIT, A_INSERT, A_FORMAT, A_DATA, A_VIEW, A_SAVE, A_UNDO, A_REDO, A_FONT, A_SIZE, A_BOLD, A_ITALIC, A_UNDER, A_COLOR, A_FILL, A_LINES, A_LEFT, A_CENTER, A_RIGHT, A_WRAP, A_MERGE,
       A_FMT, A_EURO, A_PERCENT, A_MORE, A_LESS, A_SUM, A_SORT, A_FNS, A_TAB, A_TABNEW, A_TABNAME, A_TABMENU };
static int g_act, g_actx, g_actn;
#define ACT(call, a) do { int x_ = x; if (call) { g_act = (int)(a); g_actx = x_; } } while (0)
static void to_l1(const char *s, char *b, int cap) { int q = 0; const char *e = s + strlen(s); while (s < e && q < cap - 1) b[q++] = latin1(utf8_next(&s, e)); b[q] = 0; }
static void top_bar(void)
{
    static const char *const word[] = { "File", "Edit", "Insert", "Format", "Data", "View" };
    int x = SZ(6), y = SZ(2), mh = SZ(32), wide = V.w > SZ(1010), big = V.w > SZ(850), mid = V.w > SZ(745);
    hv_fill(0, 0, V.w, mh + SZ(40), T.panel);
    hv_fill(0, mh + SZ(40) - 1, V.w, 1, T.border);
    for (int i = 0; i < 6; i++) ACT(ui_word(&x, y, word[i]), A_FILE + i);
    const style_t *s = &B->st[cell_st(S(), B->r, B->c)];
    char b[48];
    x = SZ(6); y = mh + SZ(4);
    ACT(ui_tool(&x, y, IC_SAVE, 0, T.accent, "Save (Ctrl+S)"), A_SAVE);
    ACT(ui_tool(&x, y, IC_UNDO, 0, 0, "Undo (Ctrl+Z)"), A_UNDO);
    ACT(ui_tool(&x, y, IC_REDO, 0, 0, "Redo (Ctrl+Y)"), A_REDO);
    ui_sep(&x, y);
    if (big) {
        to_l1(s->font, b, sizeof b);
        ACT(ui_drop(&x, y, SZ(wide ? 118 : 96), b, "Font"), A_FONT);
    }
    if (mid) {
        snprintf(b, sizeof b, s->size & 1 ? "%d.5" : "%d", s->size / 2);
        ACT(ui_drop(&x, y, SZ(54), b, "Size"), A_SIZE);
    }
    ACT(ui_tool(&x, y, IC_BOLD, s->bold, 0, "Bold (Ctrl+B)"), A_BOLD);
    ACT(ui_tool(&x, y, IC_ITALIC, s->italic, 0, "Italic (Ctrl+I)"), A_ITALIC);
    if (mid) ACT(ui_tool(&x, y, IC_UNDER, s->under, 0, "Underline (Ctrl+U)"), A_UNDER);
    ACT(ui_tool(&x, y, IC_COLOR, 0, s->color == NOCOL ? T.text : s->color, "Text colour"), A_COLOR);
    ACT(ui_tool(&x, y, IC_FILL, 0, s->fill == NOCOL ? 0xFFE600 : s->fill, "Colour of the cell"), A_FILL);
    ACT(ui_tool(&x, y, IC_BORDER, 0, T.accent, "Lines"), A_LINES);
    ui_sep(&x, y);
    if (mid) {
        static const char *const an[] = { "Left (Ctrl+L)", "Centre (Ctrl+E)", "Right (Ctrl+R)" };
        for (int i = 0; i < 3; i++) ACT(ui_tool(&x, y, IC_LEFT + i, s->ha == i + 1, 0, an[i]), A_LEFT + i);
    }
    ACT(ui_tool(&x, y, IC_WRAP, s->wrap, T.accent, "Long text on more lines"), A_WRAP);
    ACT(ui_tool(&x, y, IC_MERGE, merged(S(), B->r, B->c) != 0, T.accent, "One cell of these, or split it again"), A_MERGE);
    ui_sep(&x, y);
    if (wide) {
        const char *nm = "Own";
        for (int i = 0; i < NFMT; i++) if (!strcmp(FMT_CODE[i], s->fmt)) nm = FMT_NAME[i];
        ACT(ui_drop(&x, y, SZ(108), nm, "How a number looks"), A_FMT);
    }
    ACT(ui_tool(&x, y, IC_EURO, 0, 0, "Euro"), A_EURO);
    ACT(ui_tool(&x, y, IC_PERCENT, 0, 0, "Percent"), A_PERCENT);
    ACT(ui_tool(&x, y, IC_DEC_MORE, 0, T.accent, "A decimal more"), A_MORE);
    ACT(ui_tool(&x, y, IC_DEC_LESS, 0, T.accent, "A decimal less"), A_LESS);
    ui_sep(&x, y);
    ACT(ui_tool(&x, y, IC_SUM, 0, 0, "Sum (Alt+=)"), A_SUM);
    if (x + SZ(34) < V.w) ACT(ui_tool(&x, y, IC_SORT, 0, T.accent, "Sort"), A_SORT);
}
static const int SIZES[] = { 8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 28, 36, 48, 72 };
static void lines_menu(int x, int y)
{
    static const char *const it[] = { "All lines", "Around it", "Thick, around it", "Below", "Above", "Double, below", "No lines" };
    static const int k[] = { 1, 2, 5, 3, 4, 6, 0 };
    int r = hv_menu(x, y, it, 7);
    if (r >= 0) set_lines(B->sel, k[r], 0);
}
static void act(void)
{
    static const char *const file[] = { "New  (Ctrl+N)", "Open...  (Ctrl+O)", "Save  (Ctrl+S)", "Save as...", "Export as PDF...  (Ctrl+P)", "Close" };
    static const char *const edi[] = { "Undo  (Ctrl+Z)", "Redo  (Ctrl+Y)", "Cut  (Ctrl+X)", "Copy  (Ctrl+C)", "Paste  (Ctrl+V)", "Paste only the values", "Paste only the looks", "Select all  (Ctrl+A)", "Find and replace...  (Ctrl+F)" };
    static const char *const inse[] = { "Row above", "Column left", "Sheet", "Function...", "Symbol...", "Date  (Ctrl+;)", "Time" };
    static const char *const form[] = { "Number format...", "Lines...", "Merge or split cells", "Strike through", "Top, middle or bottom...", "More indent", "Less indent", "Width and height...", "Make columns fit", "Make rows fit", "Clear the looks" };
    static const char *const data[] = { "Sort A to Z", "Sort Z to A", "Fill down  (Ctrl+D)", "Fill right", "Delete rows", "Delete columns", "Hide rows", "Hide columns", "Show hidden rows", "Show hidden columns" };
    static const char *const fn[] = { "Calibri", "Arial", "Times New Roman", "Courier New" };
    static const char *const sn[] = { "8", "9", "10", "11", "12", "14", "16", "18", "20", "24", "28", "36", "48", "72" };
    static const char *const va[] = { "Bottom", "Middle", "Top" };
    static const int z[] = { 50, 75, 100, 125, 150, 200 };
    int a = g_act, x = g_actx, mh = SZ(32), by = SZ(68), r;
    const style_t *s = &B->st[cell_st(S(), B->r, B->c)];
    uint32_t c;
    g_act = A_NONE;
    if (!a) return;
    if (a >= A_FONT && a != A_SUM && a < A_TAB && a != A_FNS && !ed_end()) return;
    switch (a) {
    case A_FILE: r = hv_menu(x, mh, file, 6); if (r >= 0) cmd(C_NEW + r); break;
    case A_EDIT: r = hv_menu(x, mh, edi, 9); if (r >= 0) cmd(C_UNDO + r); break;
    case A_INSERT:
        r = hv_menu(x, mh, inse, 7);
        if (r == 0) cmd(C_ROW); else if (r == 1) cmd(C_COL); else if (r == 2) cmd(C_SHEET); else if (r == 3) fn_menu(x, mh);
        else if (r == 4) { c = ui_symbol(x, mh); if (c) { sb_t o = { 0 }; sb_utf8(&o, c); if (!g_ed) ed_begin(2, 0); ed_type(o.p, o.n); sb_free(&o); } }
        else if (r > 4) put_date(r == 6);
        break;
    case A_FORMAT:
        r = hv_menu(x, mh, form, 11);
        if (r < 0 || !ed_end()) break;
        s = &B->st[cell_st(S(), B->r, B->c)];
        if (r == 0) fmt_menu(x, mh); else if (r == 1) lines_menu(x, mh); else if (r == 2) cmd(C_MERGE); else if (r == 3) looks(f_strike, !s->strike, 0);
        else if (r == 4) { r = hv_menu(x, mh, va, 3); if (r >= 0) looks(f_va, r, 0); }
        else if (r == 5 || r == 6) looks(f_indent, r == 5 ? 1 : -1, 0);
        else cmd(r == 7 ? C_WIDTH : r == 8 ? C_FITC : r == 9 ? C_FITR : C_PLAIN);
        break;
    case A_DATA: r = hv_menu(x, mh, data, 10); if (r >= 0) { static const int k[] = { C_SORT, C_SORTD, C_FILLD, C_FILLR, C_ROWDEL, C_COLDEL, C_HIDER, C_HIDEC, C_SHOWR, C_SHOWC }; cmd(k[r]); } break;
    case A_VIEW: {
        const char *const view[] = { "50%", "75%", "100%", "125%", "150%", "200%", S()->fr || S()->fc ? "Let everything move again" : "Freeze above and left of the cell", S()->nogrid ? "Show the grid lines" : "Hide the grid lines" };
        r = hv_menu(x, mh, view, 8);
        if (r >= 6) cmd(r == 6 ? C_FREEZE : C_GRID); else if (r >= 0) zoom_to(z[r]);
        break; }
    case A_SAVE: cmd(C_SAVE); break;
    case A_UNDO: if (g_ed) ed_cancel(); else cmd(C_UNDO); break;
    case A_REDO: cmd(C_REDO); break;
    case A_FONT: r = hv_menu(x, by, fn, 4); if (r >= 0) { g_str = keep(fn[r]); looks(f_font, 0, 1); } break;
    case A_SIZE: r = hv_menu(x, by, sn, 14); if (r >= 0) looks(f_size, SIZES[r] * 2, 1); break;
    case A_BOLD: looks(f_bold, !s->bold, 0); break;
    case A_ITALIC: looks(f_italic, !s->italic, 0); break;
    case A_UNDER: looks(f_under, !s->under, 0); break;
    case A_COLOR: r = ui_colors(x, by, "Automatic", &c); if (r) looks(f_color, (int)(r == 2 ? NOCOL : c), 0); break;
    case A_FILL: r = ui_colors(x, by, "No colour", &c); if (r) looks(f_fill, (int)(r == 2 ? NOCOL : c), 0); break;
    case A_LINES: lines_menu(x, by); break;
    case A_LEFT: case A_CENTER: case A_RIGHT: r = a - A_LEFT + 1; looks(f_ha, s->ha == r ? 0 : r, 0); break;
    case A_WRAP: looks(f_wrap, !s->wrap, 1); break;
    case A_MERGE: cmd(C_MERGE); break;
    case A_FMT: fmt_menu(x, by); break;
    case A_EURO: set_fmt(FMT_CODE[3]); break;
    case A_PERCENT: set_fmt(FMT_CODE[5]); break;
    case A_MORE: looks(f_dec, 1, 0); break;
    case A_LESS: looks(f_dec, -1, 0); break;
    case A_SUM: if (g_ed) ed_type("SUM(", 4); else auto_sum("SUM"); break;
    case A_SORT: { static const char *const it[] = { "A to Z, small to big", "Z to A, big to small" }; r = hv_menu(x, by, it, 2); if (r >= 0) cmd(r ? C_SORTD : C_SORT); break; }
    case A_FNS: fn_menu(x, BAR + SZ(32)); break;
    case A_TAB: go_sheet(g_actn); break;
    case A_TABNEW: cmd(C_SHEET); break;
    case A_TABNAME: if (ed_end()) rename_sheet(g_actn); break;
    case A_TABMENU: tab_menu(g_actn); break;
    }
}
static int g_barx, g_barw;
static void form_bar(int y)                              /* the cell's name, and what is in it */
{
    int h = SZ(34), x = SZ(6), key = U.key;
    hv_fill(0, y, V.w, h, T.panel); hv_fill(0, y + h - 1, V.w, 1, T.border);
    if (!g_names) {
        rng_t a = B->sel;
        const rng_t *m = merged(S(), B->r, B->c);
        sb_t o = { 0 };
        if (one(a) || (m && !memcmp(m, &a, sizeof a)) || g_ed) ref_name(&o, g_ed ? g_er : B->r, g_ed ? g_ek : B->c);
        else if (whole_c(a) || whole_r(a)) sb_printf(&o, whole_c(a) ? "%d column%s" : "%d row%s", whole_c(a) ? a.c1 - a.c0 + 1 : a.r1 - a.r0 + 1, (whole_c(a) ? a.c1 != a.c0 : a.r1 != a.r0) ? "s" : "");
        else { ref_name(&o, a.r0, a.c0); sb_putc(&o, ':'); ref_name(&o, a.r1, a.c1); }
        sb_putc(&o, 0);
        strlcpy(g_name, o.p, sizeof g_name);
        sb_free(&o);
    }
    if (g_names && (key == 10 || key == 13 || key == 27 || key == 9)) {
        U.key = -1; g_names = 0;
        if (key != 27) {
            char up[40]; int r, c, r2, c2, n = 0;
            for (; g_name[n]; n++) up[n] = g_name[n] >= 'a' && g_name[n] <= 'z' ? g_name[n] - 32 : g_name[n];
            up[n] = 0;
            int k = ref_read(up, &r, &c);
            if (k && !up[k]) { sel(r, c, 0); g_show = 1; }
            else if (k && up[k] == ':' && (n = ref_read(up + k + 1, &r2, &c2)) && !up[k + 1 + n]) { sel(r, c, 0); sel(r2, c2, 1); }
            else {
                int ok = 0;
                for (int i = 0; i < B->nnm && !ok; i++) if (!strcasecmp(B->nm[i].name, g_name)) { fref_t f; if (form_refs(B->nm[i].src, B->act, &f, 1) && f.sh >= 0) { go_sheet(f.sh); sel(f.r.r0, f.r.c0, 0); sel(f.r.r1, f.r.c1, 1); g_show = ok = 1; } }
                if (!ok) hv_message("Go to", "Type a cell, like B12, or cells, like A1:C20.");
            }
        }
    }
    int was = g_names;
    hv_textfield(x, y + SZ(3), SZ(104), SZ(27), g_name, sizeof g_name, &g_names, "");
    if (g_names && !was) { if (!ed_end()) g_names = 0; else g_name[0] = 0; g_focus[0] = g_focus[1] = 0; }
    x += SZ(110);
    ACT(ui_tool(&x, y + SZ(1), IC_SUM, 0, 0, "Functions"), A_FNS);
    g_barx = x + SZ(4); g_barw = V.w - g_barx - SZ(8);
    hv_round(g_barx, y + SZ(3), g_barw, SZ(27), SZ(5), T.border);
    hv_round(g_barx + 1, y + SZ(3) + 1, g_barw - 2, SZ(27) - 2, SZ(5), 0xFFFFFF);
    int face = font_face(F_CALM, 0, 0);
    if (!g_ed) {
        sb_t o = { 0 };
        cell_edit_text(S(), B->r, B->c, &o);
        char *hold_e = 0; int c = g_ec, an = g_ea, b = g_bar;
        if (o.n && o.n < sizeof g_e) { hold_e = strdup(g_e); strcpy(g_e, o.p); g_ec = g_ea = 0; g_bar = 0; ed_text(g_barx + 2, y + SZ(4), g_barw - 4, SZ(25), face, SZ(15), 0x202428, 1, 0, 0, 0); if (hold_e) strcpy(g_e, hold_e); free(hold_e); g_ec = c; g_ea = an; g_bar = b; }
        sb_free(&o);
    } else ed_text(g_barx + 2, y + SZ(4), g_barw - 4, SZ(25), face, SZ(15), 0x202428, 1, 0, 0, 0);
}
static int find_bar(int y)
{
    int h = SZ(44), x = SZ(10), fh = SZ(30), w = V.w > SZ(760) ? SZ(170) : SZ(110), key = U.key;
    hv_fill(0, y, V.w, h, T.panel); hv_fill(0, y + h - 1, V.w, 1, T.border);
    if (g_focus[0] || g_focus[1]) {
        if (key == 27) { g_find = 0; g_focus[0] = g_focus[1] = 0; U.key = -1; return 0; }
        if (key == 9) { g_focus[0] = !g_focus[0]; g_focus[1] = !g_focus[0]; U.key = -1; }
        if (key == 10 || key == 13) { if (g_focus[1]) replace(0); else find(hv_mods() & HV_MOD_SHIFT); U.key = -1; }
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
    if (hv_button(x, y + SZ(6), SZ(68), fh, "Replace", 0)) replace(0);
    x += SZ(72);
    if (hv_button(x, y + SZ(6), SZ(40), fh, "All", 0)) replace(1);
    x += SZ(48);
    hv_text_max(x, y + SZ(12), g_found, 0, 0, T.muted, T.panel, V.w - x - SZ(44));
    x = V.w - SZ(38);
    if (ui_tool(&x, y + SZ(6), IC_CLOSE, 0, 0, "Close (Esc)")) { g_find = 0; g_focus[0] = g_focus[1] = 0; }
    if (g_focus[0] || g_focus[1]) g_names = 0;
    return h;
}
static void tabs(int y, int h, int right)
{
    int x = SZ(6);
    char b[48];
    static int first;
    static uint32_t last; static int lasti;
    hv_fill(0, y, V.w, h, T.panel); hv_fill(0, y, V.w, 1, T.border);
    if (first > B->act) first = B->act;
    for (;;) {                                           /* the one in use is always seen */
        int w = SZ(6);
        for (int i = first; i <= B->act; i++) { to_l1(B->s[i]->name, b, sizeof b); w += hv_text_w(b, 0, 0) + SZ(26); }
        if (w < right - SZ(30) || first >= B->act) break;
        first++;
    }
    if (first && w256(1)) { ACT(ui_tool(&x, y - SZ(1), IC_LEFT, 0, 0, "Sheets before these"), A_NONE); if (g_actx == x - SZ(34) && ui_hit(0, y, x, h)) first--; }
    for (int i = first; i < B->n && x < right - SZ(60); i++) {
        if (B->s[i]->hidden) continue;
        to_l1(B->s[i]->name, b, sizeof b);
        int w = hv_text_w(b, 0, 0) + SZ(22), on = i == B->act, o = ui_over(x, y + SZ(2), w, h - SZ(4));
        if (on || o) hv_round(x, y + SZ(3), w, h - SZ(6), SZ(6), on ? T.raised : T.bg);
        if (on) hv_fill(x + SZ(8), y + h - SZ(4), w - SZ(16), SZ(2), T.accent);
        hv_text(x + SZ(11), y + (h - hv_text_h(0)) / 2, b, 0, on, on ? T.text : T.muted, on ? T.raised : o ? T.bg : T.panel);
        if (o && U.pressed) { uint32_t now = hv_ms(); g_actn = i; if (lasti == i && now - last < 500) g_act = A_TABNAME; else g_act = A_TAB; last = now; lasti = i; }
        if (o && U.right) { g_actn = i; g_act = A_TABMENU; }
        if (o) ui_hint = "Click twice for another name, right-click for more";
        x += w + SZ(4);
    }
    ACT(ui_tool(&x, y - SZ(1), IC_PLUS, 0, 0, "Another sheet"), A_TABNEW);
}
static void status_bar(int y)
{
    static struct { rng_t a; uint32_t edits; int act, at; book_t *b; } was;
    static char sum[120];
    int h = V.h - y, ty = y + (h - hv_text_h(0)) / 2, x = SZ(12);
    char b[80];
    if (memcmp(&was.a, &B->sel, sizeof was.a) || was.edits != B->edits || was.act != B->act || was.b != B || was.at != B->at) {
        rng_t a = B->sel; double t = 0; int n = 0, all = 0;
        clamp_sel(&a);
        const char *f = 0;
        for (int r = a.r0; r <= a.r1 && r < S()->nr; r++) if (S()->r[r]) for (int c = a.c0; c <= a.c1 && c < S()->r[r]->n; c++) {
            val_t v = cell_val(B->act, r, c);
            if (v.t && !(v.t == C_STR && !*v.s)) all++;
            if (v.t == C_NUM) { t += v.n; n++; if (!f || !strcmp(f, "General")) f = B->st[S()->r[r]->c[c].st].fmt; }
        }
        sum[0] = 0;
        if (all > 1) {
            sb_t o = { 0 }, m = { 0 };
            if (n && !fmt_isdate(f)) { sb_puts(&o, "Sum "); fmt_num(f, t, 0, &o, 0); sb_puts(&o, "    Average "); fmt_num(f, t / n, 11, &o, 0); sb_puts(&o, "    "); }
            sb_printf(&o, "Count %d", all); sb_putc(&o, 0);
            to_l1(o.p, sum, sizeof sum);
            sb_free(&o); sb_free(&m);
        }
        was.a = B->sel; was.edits = B->edits; was.act = B->act; was.b = B; was.at = B->at;
    }
    hv_fill(0, y, V.w, h, T.panel); hv_fill(0, y, V.w, 1, T.border);
    int zx = V.w - SZ(126), sw = sum[0] ? hv_text_w(sum, 0, 0) + SZ(20) : 0;
    const char *help = fn_around(), *s = ui_hint ? ui_hint : help ? help : may_point() ? "Click a cell, or drag over cells, to put them in the formula" : B->changed ? "Not saved yet" : g_path[0] ? "Saved" : "";
    hv_text_max(x, ty, s, 0, 0, ui_hint || help ? T.text : T.muted, T.panel, zx - sw - x - 8);
    if (sw && zx - sw > x + SZ(60)) hv_text(zx - sw, ty, sum, 0, 0, T.text, T.panel);
    int by = y + (h - SZ(22)) / 2;
    for (int i = 0; i < 2; i++) {
        int bx = i ? V.w - SZ(32) : zx, o = ui_over(bx, by, SZ(24), SZ(22));
        if (o) hv_round(bx, by, SZ(24), SZ(22), SZ(5), T.raised);
        hv_fill(bx + SZ(7), by + SZ(11), SZ(10), 1, T.text);
        if (i) hv_fill(bx + SZ(12) - 1, by + SZ(6), 1, SZ(10), T.text);
        if (o && U.pressed) zoom_to((S()->zoom + (i ? 10 : -10)) / 10 * 10);
    }
    snprintf(b, sizeof b, "%d%%", S()->zoom);
    hv_text_center(zx + SZ(24), ty, SZ(70), b, 0, 0, T.text, T.panel);
}

/* ── the cells ── */
static view_t pane(int right, int low)
{
    view_t v = V;
    int fx = (int)floor(FX + .5), fy = (int)floor(FY + .5);
    v.x0 = right ? fx : GX; v.x1 = right ? GR : fx; v.y0 = low ? fy : GY; v.y1 = low ? GB : fy;
    if (v.x1 > GR) v.x1 = GR;
    if (v.y1 > GB) v.y1 = GB;
    return v;
}
static int R5(double x) { return (int)floor(x + .5); }
/* the box of some cells: a frame t wide, or (t 0) a tint */
static void box(rng_t a, uint32_t c, int t, int dash)
{
    const sheet_t *s = S();
    for (int k = 0; k < 4; k++) {
        view_t v = pane(k & 1, k >> 1);
        if (v.x0 >= v.x1 || v.y0 >= v.y1) continue;
        if (!(k & 1) && a.c0 >= s->fc) continue;
        if (!(k >> 1) && a.r0 >= s->fr) continue;
        if ((k & 1) && a.c1 < g_c0) continue;
        if ((k >> 1) && a.r1 < g_r0) continue;
        int x0 = R5((k & 1) && a.c0 < s->fc ? FX - 5000 : cx(a.c0)) - 1, x1 = R5(!(k & 1) && a.c1 >= s->fc ? FX + 5000 : cx(a.c1 + 1)) - 1;
        int y0 = R5((k >> 1) && a.r0 < s->fr ? FY - 5000 : ry(a.r0)) - 1, y1 = R5(!(k >> 1) && a.r1 >= s->fr ? FY + 5000 : ry(a.r1 + 1)) - 1;
        if (!t) {
            int X0 = x0 + 1 > v.x0 ? x0 + 1 : v.x0, X1 = x1 < v.x1 ? x1 : v.x1, Y0 = y0 + 1 > v.y0 ? y0 + 1 : v.y0, Y1 = y1 < v.y1 ? y1 : v.y1;
            for (int y = Y0; y < Y1; y++) { uint32_t *p = V.px + y * V.w + X0; for (int x = X0; x < X1; x++, p++) { uint32_t q = *p; *p = ((((q & 0xFF00FF) * 218 + (c & 0xFF00FF) * 38) >> 8) & 0xFF00FF) | ((((q & 0xFF00) * 218 + (c & 0xFF00) * 38) >> 8) & 0xFF00); } }
            continue;
        }
        int o = t / 2;
        if (dash) {
            int ph = (int)(hv_ms() / 120 % 8);
            for (int x = (x0 > v.x0 ? x0 : v.x0) & ~7; x < x1 && x < v.x1; x += 8) { v_fill(&v, x + ph, y0 - o, 4, t, c); v_fill(&v, x + ph, y1 - o, 4, t, c); }
            for (int y = (y0 > v.y0 ? y0 : v.y0) & ~7; y < y1 && y < v.y1; y += 8) { v_fill(&v, x0 - o, y + ph, t, 4, c); v_fill(&v, x1 - o, y + ph, t, 4, c); }
            continue;
        }
        v_fill(&v, x0 - o, y0 - o, x1 - x0 + t, t, c); v_fill(&v, x0 - o, y1 - o, x1 - x0 + t, t, c);
        v_fill(&v, x0 - o, y0 - o, t, y1 - y0 + t, c); v_fill(&v, x1 - o, y0 - o, t, y1 - y0 + t, c);
    }
}
static int last_row(int y1, double y, int r) { while (r < MAXR - 1 && y + rh(r) < y1) y += rh(r++); return r; }
static int last_col(int x1, double x, int c) { while (c < MAXC - 1 && x + cw(c) < x1) x += cw(c++); return c; }
static void heads(int hot_c, int hot_r)
{
    const sheet_t *s = S();
    rng_t a = B->sel;
    char b[12];
    int fy = GY - HH, sz = SZ(12), th = hv_text_h(sz);
    hv_fill(0, fy, V.w, HH, T.panel); hv_fill(0, GY, HW, GB - GY, T.panel);
    for (int k = 0; k < 2; k++) {
        if (!k && !s->fc) continue;
        double x = k ? FX - g_ox : GX; int end = k ? GR : R5(FX);
        for (int c = k ? g_c0 : 0; c < (k ? MAXC : s->fc) && x < end; c++) {
            double w = cw(c);
            int x0 = R5(x), x1 = R5(x + w), on = c >= a.c0 && c <= a.c1, lo = k ? R5(FX) : GX;
            x += w;
            if (x1 <= x0) continue;
            if (x1 > end) x1 = end;
            int xa = x0 < lo ? lo : x0;
            uint32_t bg = on ? T.raised : T.panel;
            if (on) { hv_fill(xa, fy, x1 - xa, HH, bg); hv_fill(xa, GY - SZ(2), x1 - xa, SZ(2), T.accent); }
            hv_fill(x1 - 1, fy + SZ(4), 1, HH - SZ(8), T.border);
            sb_t o = { 0 }; ref_name(&o, 0, c); o.p[o.n - 1] = 0; strlcpy(b, o.p, sizeof b); sb_free(&o);
            int tw = hv_text_w(b, sz, on), tx = x0 + (R5(x) - x0 - tw) / 2;
            if (tx >= lo && tx + tw <= end) hv_text(tx, fy + (HH - th) / 2, b, sz, on, on ? T.text : T.muted, bg);
        }
    }
    for (int k = 0; k < 2; k++) {
        if (!k && !s->fr) continue;
        double y = k ? FY - g_oy : GY; int end = k ? GB : R5(FY);
        for (int r = k ? g_r0 : 0; r < (k ? MAXR : s->fr) && y < end; r++) {
            double h = rh(r);
            int y0 = R5(y), y1 = R5(y + h), on = r >= a.r0 && r <= a.r1, lo = k ? R5(FY) : GY;
            y += h;
            if (y1 <= y0) continue;
            if (y1 > end) y1 = end;
            int ya = y0 < lo ? lo : y0;
            uint32_t bg = on ? T.raised : T.panel;
            if (on) { hv_fill(0, ya, HW, y1 - ya, bg); hv_fill(HW - SZ(2), ya, SZ(2), y1 - ya, T.accent); }
            hv_fill(SZ(6), y1 - 1, HW - SZ(12), 1, T.border);
            snprintf(b, sizeof b, "%d", r + 1);
            int ty = y0 + (R5(y) - y0 - th) / 2;
            if (ty >= lo - 2 && ty + th <= end + 2) hv_text(HW - SZ(6) - hv_text_w(b, sz, on), ty, b, sz, on, on ? T.text : T.muted, bg);
        }
    }
    hv_fill(0, fy, HW, HH, T.panel);
    hv_fill(0, GY - 1, GR, 1, T.border); hv_fill(HW - 1, fy, 1, GB - fy, T.border);
    (void)hot_c; (void)hot_r;
}
static void draw_grid(void)
{
    const sheet_t *s = S();
    hv_fill(GX, GY, GR - GX, GB - GY, 0xFFFFFF);
    for (int k = 0; k < 4; k++) {
        view_t v = pane(k & 1, k >> 1);
        if (v.x0 >= v.x1 || v.y0 >= v.y1) continue;
        int right = k & 1, low = k >> 1, r0 = low ? g_r0 : 0, c0 = right ? g_c0 : 0;
        double x = right ? FX - g_ox : GX, y = low ? FY - g_oy : GY;
        int r1 = low ? last_row(v.y1, y, r0) : s->fr - 1, c1 = right ? last_col(v.x1, x, c0) : s->fc - 1;
        pen_t p = { &v, 0, Z, v.x0, v.y0, v.x1, v.y1 };
        draw_cells(&p, B->act, r0, r1, c0, c1, x, y, !s->nogrid);
    }
    if (s->fc) hv_fill(R5(FX) - 1, GY, 1, GB - GY, 0x8A93A3);
    if (s->fr) hv_fill(GX, R5(FY) - 1, GR - GX, 1, 0x8A93A3);
}
/* the field over the cell that is typed in */
static int g_bx, g_by, g_bw, g_bh, g_bface; static double g_bem;
static void cell_box(void)
{
    g_bw = 0;
    if (!g_ed || B->act != g_es) return;
    const style_t *st = &B->st[cell_st(S(), g_er, g_ek)];
    const rng_t *m = merged(S(), g_er, g_ek);
    rng_t a = m ? *m : (rng_t){ g_er, g_er, (int16_t)g_ek, (int16_t)g_ek };
    int x = R5(cx(a.c0)), y = R5(ry(a.r0)), w = R5(cx(a.c1 + 1)) - x, h = R5(ry(a.r1 + 1)) - y, lines = 1, asc, desc, gap;
    if (x < GX - 10 || y < GY - 10 || x > GR - 8 || y > GB - 4) return;
    g_bface = style_face(st); g_bem = st->size / 2.0 * 96 / 72 * Z;
    if (g_e[0] == '=') { g_bface = font_face(F_CALM, 0, 0); if (st->size > 28) g_bem = 14 * 96 / 72 * Z; }
    double wide = 0, max = 0;
    for (const char *p = g_e, *e = g_e + strlen(g_e); p < e;) { uint32_t c = utf8_next(&p, e); if (c == '\n') { lines++; wide = 0; continue; } wide += font_adv(g_bface, c) * g_bem / F_EM; if (wide > max) max = wide; }
    font_metrics(g_bface, &asc, &desc, &gap);
    int need = (int)max + SZ(12), nh = (int)(lines * (int)((asc + desc + gap) * g_bem / F_EM + .5));
    if (w < need) w = need;
    if (w > GR - x) w = GR - x;
    if (h < nh) h = nh;
    if (h > GB - y) h = GB - y;
    g_bx = x; g_by = y; g_bw = w; g_bh = h;
}

/* ── keys ── */
static void done_and(int dr, int dc)                       /* what Enter and Tab do */
{
    if (!ed_end()) return;
    rng_t a = B->sel;
    if (!one(a) && !merged(S(), B->r, B->c) && !whole_c(a) && !whole_r(a)) {      /* round and round in what is selected */
        int r = B->r + dr, c = B->c + dc;
        if (r > a.r1) { r = a.r0; c++; }
        if (r < a.r0) { r = a.r1; c--; }
        if (c > a.c1) { c = a.c0; r = dr ? a.r0 : r + 1 > a.r1 ? a.r0 : r + 1; }
        if (c < a.c0) { c = a.c1; r = dr ? a.r1 : r - 1 < a.r0 ? a.r1 : r - 1; }
        B->r = r; B->c = (int16_t)c; g_show = 1;
        return;
    }
    if (dc) { if (g_tabc < 0) g_tabc = B->c; }
    else if (g_tabc >= 0) { int c = g_tabc; g_tabc = -1; sel(B->r, c, 0); }
    step(dr, dc, 0, 0, 1);
}
static void ed_copy(int cut)
{
    int a = g_ec < g_ea ? g_ec : g_ea, b = g_ec < g_ea ? g_ea : g_ec;
    if (a == b) return;
    hv_copy(g_e + a, b - a);
    clip_clear();
    if (cut) ed_type("", 0);
}
static void ed_paste(void)
{
    enum { CAP = 8192 };
    static char b[CAP];
    int n = hv_paste(b, CAP - 1);
    if (n <= 0) return;
    sb_t o = { 0 }; int utf = 1;
    for (const char *p = b; p < b + n;) if (utf8_next(&p, b + n) == 0xFFFD) { utf = 0; break; }
    for (int i = 0; i < n; i++) { if (b[i] == '\r') continue; if (b[i] == '\t') b[i] = ' '; if (b[i] == '\n' && (i == n - 1 || is_form())) continue; if (utf) sb_putc(&o, b[i]); else sb_utf8(&o, (uint8_t)b[i]); }
    if (o.n) ed_type(o.p, o.n);
    sb_free(&o);
}
static void ed_go(int to, int sh) { g_ec = to; if (!sh) g_ea = to; g_refa = -1; }
static int ed_key(int k, int m)                            /* 1: used */
{
    int sh = m & HV_MOD_SHIFT, ct = m & HV_MOD_CTRL, al = m & HV_MOD_ALT, a;
    if (k == HV_KEY_UP || k == HV_KEY_DOWN || k == HV_KEY_LEFT || k == HV_KEY_RIGHT) {
        int dr = k == HV_KEY_UP ? -1 : k == HV_KEY_DOWN, dc = k == HV_KEY_LEFT ? -1 : k == HV_KEY_RIGHT;
        if (g_ed == 1 && may_point()) {
            int fresh_ = g_refa < 0;
            int r = fresh_ ? (B->act == g_es ? g_er : 0) : sh ? g_xpr : g_pr, c = fresh_ ? (B->act == g_es ? g_ek : 0) : sh ? g_xpc : g_pc;
            if (ct) { int j = jump(r, c, dr, dc); if (dr) r = j; else c = j; } else { r += dr; c += dc; }
            if (r < 0 || c < 0 || r >= MAXR || c >= MAXC) return 1;
            if (sh && !fresh_) point(g_pr, g_pc, r, c); else point(r, c, r, c);
            show_cell(r, c);
            return 1;
        }
        if (g_ed == 1) { if (ed_end()) step(dr, dc, 0, 0, 1); return 1; }
        if (dc) { if (g_ec != g_ea && !sh && !ct) ed_go(dc < 0 ? (g_ec < g_ea ? g_ec : g_ea) : (g_ec < g_ea ? g_ea : g_ec), 0); else { int i = g_ec; do i = dc < 0 ? back(i) : fwd(i); while (ct && i > 0 && g_e[i] && (dc < 0 ? g_e[i - 1] : g_e[i]) != ' '); ed_go(i, sh); } return 1; }
        int bar = g_bar;                                     /* the line above or below */
        int asc, desc, gap, face = bar ? font_face(F_CALM, 0, 0) : g_bface; double em = bar ? SZ(15) : g_bem;
        font_metrics(face, &asc, &desc, &gap);
        int ls = g_ec; double x = 0;
        while (ls > 0 && g_e[ls - 1] != '\n') ls--;
        for (const char *p = g_e + ls; p < g_e + g_ec;) x += font_adv(face, utf8_next(&p, g_e + g_ec)) * em / F_EM;
        int to = -1;
        if (dr < 0 && ls > 0) { to = ls - 1; while (to > 0 && g_e[to - 1] != '\n') to--; }
        if (dr > 0) { const char *n = strchr(g_e + g_ec, '\n'); if (n) to = (int)(n - g_e) + 1; }
        if (to < 0) { ed_go(dr < 0 ? 0 : (int)strlen(g_e), sh); return 1; }
        double w = 0;
        while (g_e[to] && g_e[to] != '\n') { const char *p = g_e + to; double d = font_adv(face, utf8_next(&p, g_e + strlen(g_e))) * em / F_EM; if (w + d / 2 > x) break; w += d; to = (int)(p - g_e); }
        ed_go(to, sh);
        return 1;
    }
    switch (k) {
    case HV_KEY_HOME: { int i = g_ec; if (ct) i = 0; else while (i > 0 && g_e[i - 1] != '\n') i--; ed_go(i, sh); g_ed = 2; return 1; }
    case HV_KEY_END: { int i = g_ec; while (g_e[i] && (ct || g_e[i] != '\n')) i++; ed_go(i, sh); g_ed = 2; return 1; }
    case HV_KEY_DEL: case 127: if (g_ec == g_ea) g_ea = fwd(g_ec); ed_type("", 0); return 1;
    case HV_KEY_F1 + 1: g_ed = g_ed == 1 ? 2 : 1; return 1;
    case HV_KEY_F1 + 3: dollars(); return 1;
    case 27: ed_cancel(); return 1;
    case HV_KEY_PGUP: case HV_KEY_PGDN: if (ct) go_sheet(B->act + (k == HV_KEY_PGDN ? 1 : -1)); return 1;
    }
    if (ct && !al) {
        switch (k) {
        case 1: g_ea = 0; g_ec = (int)strlen(g_e); g_refa = -1; return 1;
        case 3: ed_copy(0); return 1;
        case 24: ed_copy(1); return 1;
        case 22: ed_paste(); return 1;
        case 26: ed_cancel(); return 1;
        case 8: if (g_ec == g_ea) { int i = g_ec; do i = back(i); while (i > 0 && g_e[i - 1] != ' '); g_ea = i; } ed_type("", 0); return 1;
        case 19: cmd(sh ? C_SAVEAS : C_SAVE); return 1;
        case ';': put_date(0); return 1;
        }
    }
    if (k == 10 || k == 13) { if (al) ed_type("\n", 1), g_ed = 2; else done_and(sh ? -1 : 1, 0); return 1; }
    if (k == 9) {
        int n = fn_word(&a);
        const char *f = n ? fn_begins(g_e + a, (size_t)n, 0) : 0;
        if (f && !sh) { char b[40]; snprintf(b, sizeof b, "%s(", f); ed_put(a, g_ec, b, strlen(b)); g_refa = -1; return 1; }
        done_and(0, sh ? -1 : 1);
        return 1;
    }
    if (k == 8) { if (g_ec == g_ea) g_ea = back(g_ec); ed_type("", 0); return 1; }
    if (k >= 32 && k < 256 && k != 127 && (!ct || al)) { sb_t o = { 0 }; sb_utf8(&o, (uint32_t)k); ed_type(o.p, o.n); sb_free(&o); return 1; }
    return 0;
}
static void on_key(int k, int m)
{
    int sh = m & HV_MOD_SHIFT, ct = m & HV_MOD_CTRL, al = m & HV_MOD_ALT;
    uint32_t c;
    g_acted = hv_ms();
    if (k == 0x1F2) return;
    if (!(ct && k == ';') && ui_accent(k, m, &c)) { if (c) { sb_t o = { 0 }; sb_utf8(&o, c); if (!g_ed) ed_begin(1, ""); ed_type(o.p, o.n); sb_free(&o); } return; }
    if (g_ed && ed_key(k, m)) return;
    const style_t *s = &B->st[cell_st(S(), B->r, B->c)];
    int page = (int)((GB - FY) / (S()->defh / 15.0 * Z)) - 1;
    if (page < 1) page = 1;
    if (k != 9 && k != 10 && k != 13 && !(k >= 32 && k < 256)) g_tabc = -1;
    switch (k) {
    case HV_KEY_UP: step(-1, 0, sh, ct, 1); return;
    case HV_KEY_DOWN: step(1, 0, sh, ct, 1); return;
    case HV_KEY_LEFT: step(0, -1, sh, ct, 1); return;
    case HV_KEY_RIGHT: step(0, 1, sh, ct, 1); return;
    case HV_KEY_PGUP: case HV_KEY_PGDN: if (ct) go_sheet(B->act + (k == HV_KEY_PGDN ? 1 : -1)); else { int r = (sh ? g_xr : B->r) + (k == HV_KEY_PGDN ? page : -page); scroll_y((k == HV_KEY_PGDN ? 1 : -1) * page * S()->defh / 15.0 * Z); sel(r, sh ? g_xc : B->c, sh); g_show = 1; } return;
    case HV_KEY_HOME: sel(ct ? S()->fr : sh ? g_xr : B->r, ct ? S()->fc : 0, sh); g_show = 1; return;
    case HV_KEY_END: { int r, q; used(S(), &r, &q); sel(ct ? (r ? r - 1 : 0) : sh ? g_xr : B->r, q ? q - 1 : 0, sh); g_show = 1; return; }
    case HV_KEY_DEL: case 127: cmd(C_CLEAR); return;
    case HV_KEY_F1 + 1: ed_begin(2, 0); return;
    case HV_KEY_F1 + 2: find(sh); return;
    case 27: if (g_cp) clip_clear(); else if (g_find) g_find = 0; return;
    }
    if (al && !ct && k == '=') { auto_sum("SUM"); return; }
    if (al && !ct && (k == 10 || k == 13)) return;
    if (ct && !al) {
        g_show = 1;
        switch (k) {
        case ' ': B->sel.r0 = 0; B->sel.r1 = MAXR - 1; g_xr = MAXR - 1; g_show = 0; return;
        case 1: cmd(C_ALL); return;
        case 2: looks(f_bold, !s->bold, 0); return;
        case 3: cmd(C_COPY); return;
        case 4: cmd(C_FILLD); return;
        case 5: looks(f_ha, 2, 0); return;
        case 6: cmd(C_FIND); return;
        case 7: find(0); return;
        case 9: looks(f_italic, !s->italic, 0); return;
        case 12: looks(f_ha, 1, 0); return;
        case 14: cmd(C_NEW); return;
        case 15: cmd(C_OPEN); return;
        case 16: cmd(C_PDF); return;
        case 18: looks(f_ha, 3, 0); return;
        case 19: cmd(sh ? C_SAVEAS : C_SAVE); return;
        case 20: cmd(C_SHEET); return;
        case 21: looks(f_under, !s->under, 0); return;
        case 22: cmd(sh ? C_VALUES : C_PASTE); return;
        case 23: cmd(C_CLOSE); return;
        case 24: cmd(C_CUT); return;
        case 25: cmd(C_REDO); return;
        case 26: cmd(sh ? C_REDO : C_UNDO); return;
        case ';': put_date(0); return;
        case ':': put_date(1); return;
        case '=': case '+': zoom_to(S()->zoom + 10); return;
        case '-': case '_': zoom_to(S()->zoom - 10); return;
        case '0': zoom_to(100); return;
        }
        return;
    }
    if (k == ' ' && sh) { B->sel.c0 = 0; B->sel.c1 = MAXC - 1; g_xc = MAXC - 1; return; }
    if (k == 8) { ed_begin(1, ""); return; }
    if (k == 10 || k == 13) { done_and(sh ? -1 : 1, 0); return; }
    if (k == 9) { done_and(0, sh ? -1 : 1); return; }
    if (k >= 32 && k < 256) { sb_t o = { 0 }; sb_utf8(&o, (uint32_t)k); sb_putc(&o, 0); ed_begin(1, o.p); sb_free(&o); }
}
static void context_menu(int where)                       /* 0 cells, 1 columns, 2 rows */
{
    static const char *const cell[] = { "Cut", "Copy", "Paste", "Paste only the values", "Empty the cells", "Row above", "Column left", "Delete rows", "Delete columns", "Sort A to Z", "Sort Z to A" };
    static const int cc[] = { C_CUT, C_COPY, C_PASTE, C_VALUES, C_CLEAR, C_ROW, C_COL, C_ROWDEL, C_COLDEL, C_SORT, C_SORTD };
    static const char *const col[] = { "Cut", "Copy", "Paste", "Insert left", "Delete", "Make it fit", "Width...", "Hide", "Show hidden ones" };
    static const int kc[] = { C_CUT, C_COPY, C_PASTE, C_COL, C_COLDEL, C_FITC, C_WIDTH, C_HIDEC, C_SHOWC };
    static const char *const row[] = { "Cut", "Copy", "Paste", "Insert above", "Delete", "Make it fit", "Height...", "Hide", "Show hidden ones" };
    static const int kr[] = { C_CUT, C_COPY, C_PASTE, C_ROW, C_ROWDEL, C_FITR, C_WIDTH, C_HIDER, C_SHOWR };
    int r = hv_menu(U.mx, U.my, where == 1 ? col : where == 2 ? row : cell, where ? 9 : 11);
    if (r >= 0) cmd(where == 1 ? kc[r] : where == 2 ? kr[r] : cc[r]);
}

/* ── the mouse on the cells ── */
enum { M_NONE, M_CELLS, M_COLS, M_ROWS, M_WIDTH, M_HEIGHT, M_FILL, M_POINT, M_TEXT };
static int g_m, g_ms, g_mfrom, g_ctx = -1;                 /* what is going on, and with which row or column */
static rng_t g_to;
static int edge_col(int mx)                                /* the column whose right edge is near */
{
    int c = col_at(mx), d = SZ(4);
    if (mx > cx(c + 1) - d) return c;
    if (mx < cx(c) + d && c > 0) { c--; return c; }
    return -1;
}
static int edge_row(int my) { int r = row_at(my), d = SZ(3); if (my > ry(r + 1) - d) return r; if (my < ry(r) + d && r > 0) return r - 1; return -1; }
static void mouse(int busy)
{
    int in = ui_over(GX, GY, GR - GX, GB - GY) && !busy, inc = ui_over(GX, GY - HH, GR - GX, HH) && !busy, inr = ui_over(0, GY, HW, GB - GY) && !busy;
    int inbar = ui_over(g_barx, BAR, g_barw, SZ(34)) && !busy, shape = HV_PTR_ARROW, sh = hv_mods() & HV_MOD_SHIFT;
    int inbox = in && g_bw && ui_over(g_bx, g_by, g_bw, g_bh);
    rng_t a = B->sel;
    int hx = R5(cx(a.c1 + 1)) - 1, hy = R5(ry(a.r1 + 1)) - 1, handle = !g_ed && in && !whole_c(a) && !whole_r(a) && U.mx >= hx - SZ(5) && U.mx <= hx + SZ(6) && U.my >= hy - SZ(5) && U.my <= hy + SZ(6);
    int ec = inc ? edge_col(U.mx) : -1, er = inr ? edge_row(U.my) : -1;
    if (ec >= 0 || g_m == M_WIDTH) shape = HV_PTR_EW; else if (er >= 0 || g_m == M_HEIGHT) shape = HV_PTR_NS; else if (handle || g_m == M_FILL) shape = HV_PTR_NWSE; else if (inbar || inbox) shape = HV_PTR_TEXT;
    hv_pointer(shape);
    if (U.pressed && (in || inc || inr || inbar || ui_over(0, GY - HH, HW, HH))) { g_acted = hv_ms(); if (!inbar || g_ed) g_names = 0; g_focus[0] = g_focus[1] = 0; g_names = 0; }
    if (U.pressed && inbar) {
        if (!g_ed) ed_begin(2, 0);
        g_ed = g_ed ? 2 : 0; g_bar = 1; g_refa = -1;
        if (g_ed) { int i = ed_text(g_barx + 2, BAR + SZ(4), g_barw - 4, SZ(25), font_face(F_CALM, 0, 0), SZ(15), 0, 1, 1, U.mx, U.my); g_ec = i; if (!sh) g_ea = i; g_m = M_TEXT; }
    } else if (U.pressed && inbox) {
        int i = ed_text(g_bx, g_by, g_bw, g_bh, g_bface, g_bem, 0, 0, 1, U.mx, U.my);
        g_bar = 0; g_ed = 2; g_refa = -1; g_ec = i; if (!sh) g_ea = i;
        if (U.dbl) { g_ea = 0; g_ec = (int)strlen(g_e); }
        g_m = M_TEXT;
    } else if (U.pressed && ec >= 0 && U.dbl) { if (ed_end()) { int all = whole_c(a) && ec >= a.c0 && ec <= a.c1; width_set(all ? a.c0 : ec, all ? a.c1 : ec, -1); } }
    else if (U.pressed && er >= 0 && U.dbl) { if (ed_end()) { int all = whole_r(a) && er >= a.r0 && er <= a.r1; height_set(all ? a.r0 : er, all ? a.r1 : er, -1); } }
    else if (U.pressed && ec >= 0) { if (ed_end()) { g_m = M_WIDTH; g_ms = ec; g_mfrom = U.mx; } }
    else if (U.pressed && er >= 0) { if (ed_end()) { g_m = M_HEIGHT; g_ms = er; g_mfrom = U.my; } }
    else if (U.pressed && handle && U.dbl) {                /* down as far as the column beside it goes */
        int c = a.c0 ? a.c0 - 1 : a.c1 + 1, r = a.r1;
        while (there(r + 1, c)) r++;
        if (r > a.r1) { rng_t to = a; to.r1 = r; fill_range(a, to); B->sel = to; g_xr = r; }
    } else if (U.pressed && handle) { g_m = M_FILL; g_to = a; }
    else if (U.pressed && in) {
        int r = row_at(U.my), c = col_at(U.mx);
        if (may_point()) { if (sh && g_refa >= 0) point(g_pr, g_pc, r, c); else point(r, c, r, c); g_m = M_POINT; }
        else if (ed_end()) { sel(r, c, sh); g_tabc = -1; g_m = M_CELLS; if (U.dbl) { g_m = M_NONE; ed_begin(2, 0); if (g_ed) { cell_box(); if (g_bw) { g_ec = g_ea = ed_text(g_bx, g_by, g_bw, g_bh, g_bface, g_bem, 0, 0, 1, U.mx, U.my); } } } }
    } else if (U.pressed && inc) {
        int c = col_at(U.mx);
        if (may_point()) { point(0, c, MAXR - 1, c); g_m = M_POINT; g_ms = -2; }
        else if (ed_end()) { if (!sh) { B->c = (int16_t)c; B->r = g_r0; g_xc = c; } g_xc = c; B->sel = (rng_t){ 0, MAXR - 1, (int16_t)(c < B->c ? c : B->c), (int16_t)(c < B->c ? B->c : c) }; g_xr = MAXR - 1; g_m = M_COLS; }
    } else if (U.pressed && inr) {
        int r = row_at(U.my);
        if (may_point()) { point(r, 0, r, MAXC - 1); g_m = M_POINT; g_ms = -3; }
        else if (ed_end()) { if (!sh) { B->r = r; B->c = (int16_t)g_c0; } g_xr = r; B->sel = (rng_t){ r < B->r ? r : B->r, r < B->r ? B->r : r, 0, MAXC - 1 }; g_xc = MAXC - 1; g_m = M_ROWS; }
    } else if (U.pressed && ui_over(0, GY - HH, HW, HH) && ed_end()) cmd(C_ALL);
    if (U.right && in && !inbox && ed_end()) { int r = row_at(U.my), c = col_at(U.mx); if (r < a.r0 || r > a.r1 || c < a.c0 || c > a.c1) sel(r, c, 0); g_ctx = 0; }
    if (U.right && inc && ed_end()) { int c = col_at(U.mx); if (!whole_c(a) || c < a.c0 || c > a.c1) { B->sel = (rng_t){ 0, MAXR - 1, (int16_t)c, (int16_t)c }; B->r = 0; B->c = (int16_t)c; g_xr = MAXR - 1; g_xc = c; } g_ctx = 1; }
    if (U.right && inr && ed_end()) { int r = row_at(U.my); if (!whole_r(a) || r < a.r0 || r > a.r1) { B->sel = (rng_t){ r, r, 0, MAXC - 1 }; B->r = r; B->c = 0; g_xc = MAXC - 1; g_xr = r; } g_ctx = 2; }

    if (g_m && !U.pressed && (U.down || U.released)) {
        if (U.down && g_m != M_WIDTH && g_m != M_HEIGHT && g_m != M_TEXT) {        /* over the edge: it goes on */
            if (g_m != M_ROWS) { if (U.mx > GR) scroll_x(SZ(30)); else if (U.mx < GX) scroll_x(-SZ(30)); }
            if (g_m != M_COLS) { if (U.my > GB) scroll_y(SZ(24)); else if (U.my < GY) scroll_y(-SZ(24)); }
        }
        int mx = U.mx < GX ? GX : U.mx >= GR ? GR - 1 : U.mx, my = U.my < GY ? GY : U.my >= GB ? GB - 1 : U.my, r = row_at(my), c = col_at(mx);
        if (g_m == M_CELLS && (r != g_xr || c != g_xc)) sel(r, c, 1);
        if (g_m == M_COLS) { g_xc = c; B->sel.c0 = (int16_t)(c < B->c ? c : B->c); B->sel.c1 = (int16_t)(c < B->c ? B->c : c); }
        if (g_m == M_ROWS) { g_xr = r; B->sel.r0 = r < B->r ? r : B->r; B->sel.r1 = r < B->r ? B->r : r; }
        if (g_m == M_POINT && g_refa >= 0) { if (g_ms == -2) { if (c != g_xpc) point(0, g_pc, MAXR - 1, c); } else if (g_ms == -3) { if (r != g_xpr) point(g_pr, 0, r, MAXC - 1); } else if (r != g_xpr || c != g_xpc) point(g_pr, g_pc, r, c); }
        if (g_m == M_TEXT) g_ec = g_bar ? ed_text(g_barx + 2, BAR + SZ(4), g_barw - 4, SZ(25), font_face(F_CALM, 0, 0), SZ(15), 0, 1, 1, U.mx, U.my) : g_bw ? ed_text(g_bx, g_by, g_bw, g_bh, g_bface, g_bem, 0, 0, 1, U.mx, U.my) : g_ec;
        if (g_m == M_FILL) {
            int dn = r > a.r1 ? r - a.r1 : r < a.r0 ? a.r0 - r : 0, rt = c > a.c1 ? c - a.c1 : c < a.c0 ? a.c0 - c : 0;
            g_to = a;
            if (dn && dn * 20 >= rt * 64) { if (r > a.r1) g_to.r1 = r; else g_to.r0 = r; } else if (rt) { if (c > a.c1) g_to.c1 = (int16_t)c; else g_to.c0 = (int16_t)c; }
        }
    }
    if (!U.down && g_m) {
        if (g_m == M_WIDTH && U.mx != g_mfrom) { double w = col_px(S(), g_ms) + (U.mx - g_mfrom) / Z; int all = whole_c(a) && g_ms >= a.c0 && g_ms <= a.c1; width_set(all ? a.c0 : g_ms, all ? a.c1 : g_ms, w < 2 ? 0 : w); }
        if (g_m == M_HEIGHT && U.my != g_mfrom) { double h = row_px(S(), g_ms) + (U.my - g_mfrom) / Z; int all = whole_r(a) && g_ms >= a.r0 && g_ms <= a.r1; height_set(all ? a.r0 : g_ms, all ? a.r1 : g_ms, h < 2 ? 0 : h); }
        if (g_m == M_FILL && memcmp(&g_to, &a, sizeof a)) { fill_range(a, g_to); B->sel = g_to; g_xr = g_to.r1; g_xc = g_to.c1; }
        g_m = M_NONE; g_ms = 0;
    }
}
static void over_grid(void)                                /* what lies on the cells */
{
    rng_t a = B->sel;
    if (!g_ed && !(one(a) || (merged(S(), a.r0, a.c0) && !memcmp(merged(S(), a.r0, a.c0), &a, sizeof a)))) {
        /* the cell that is typed in keeps its own colour */
        const rng_t *m = merged(S(), B->r, B->c);
        rng_t o = m ? *m : (rng_t){ B->r, B->r, B->c, B->c };
        uint32_t c = T.accent;
        if (o.r0 > a.r0) box((rng_t){ a.r0, o.r0 - 1, a.c0, a.c1 }, c, 0, 0);
        if (o.r1 < a.r1) box((rng_t){ o.r1 + 1, a.r1, a.c0, a.c1 }, c, 0, 0);
        if (o.c0 > a.c0) box((rng_t){ o.r0, o.r1, a.c0, (int16_t)(o.c0 - 1) }, c, 0, 0);
        if (o.c1 < a.c1) box((rng_t){ o.r0, o.r1, (int16_t)(o.c1 + 1), a.c1 }, c, 0, 0);
    }
    if (g_cp && g_cp->id == S()->id && !g_ed) box(g_cpr, T.accent, 2, 1);
    if (is_form()) {
        fref_t f[60];
        int n = form_refs(g_e + 1, g_es, f, 60);
        for (int i = 0; i < n; i++) if (f[i].sh == B->act) { int k = 0; for (int q = 0; q < i; q++) if (f[q].sh != f[i].sh || memcmp(&f[q].r, &f[i].r, sizeof f[i].r)) k++; box(f[i].r, REFC[k % 6], 0, 0); box(f[i].r, REFC[k % 6], 2, 0); }
    }
    if (g_m == M_FILL) box(g_to, T.muted, 2, 0);
    if (!g_ed) {
        box(a, T.accent, 2, 0);
        if (!whole_c(a) && !whole_r(a)) {
            int k = (a.r1 >= S()->fr ? 2 : 0) | (a.c1 >= S()->fc ? 1 : 0), x = R5(cx(a.c1 + 1)) - 1, y = R5(ry(a.r1 + 1)) - 1, d = SZ(3);
            view_t v = pane(k & 1, k >> 1);
            v_fill(&v, x - d - 1, y - d - 1, 2 * d + 2, 2 * d + 2, 0xFFFFFF); v_fill(&v, x - d, y - d, 2 * d, 2 * d, T.accent);
        }
    }
    cell_box();
    if (g_bw) {
        hv_fill(g_bx - 2, g_by - 2, g_bw + 3, g_bh + 3, T.accent);
        hv_fill(g_bx, g_by, g_bw - 1, g_bh - 1, 0xFFFFFF);
        uint32_t c = B->st[cell_st(S(), g_er, g_ek)].color;
        ed_text(g_bx, g_by, g_bw - 1, g_bh - 1, g_bface, g_bem, c == NOCOL || c == 0xFFFFFF ? 0 : c, 0, 0, 0, 0);
    }
    if (g_m == M_WIDTH) hv_fill(U.mx, GY, 1, GB - GY, T.accent);
    if (g_m == M_HEIGHT) hv_fill(GX, U.my, GR - GX, 1, T.accent);
}
static void fn_list(void)                                  /* functions that begin like what is typed */
{
    int a, n = fn_word(&a), k = 0, w = 0;
    const char *f[7];
    if (!n || n < 1) return;
    while (k < 7 && (f[k] = fn_begins(g_e + a, (size_t)n, k))) { int q = hv_text_w(f[k], 0, 0); if (q > w) w = q; k++; }
    if (!k) return;
    int x = g_bar || !g_bw ? g_barx : g_bx, y = g_bar || !g_bw ? BAR + SZ(36) : g_by + g_bh + SZ(4), h = SZ(26);
    char b[140];
    const char *help = fn_help(f[0], strlen(f[0]));
    snprintf(b, sizeof b, "Tab: %s", help ? help : f[0]);
    int hw = hv_text_w(b, SZ(12), 0);
    if (hw > w) w = hw;
    w += SZ(24);
    int all = h * k + SZ(30);
    if (y + all > GB) y = (g_bar || !g_bw ? BAR + SZ(36) : g_by - all - SZ(4));
    if (x + w > V.w - SZ(6)) x = V.w - SZ(6) - w;
    hv_round(x - 1, y - 1, w + 2, all + 2, SZ(8), T.border); hv_round(x, y, w, all, SZ(8), T.panel);
    for (int i = 0; i < k; i++) {
        int o = ui_over(x, y + SZ(4) + i * h, w, h);
        if (o || !i) hv_round(x + SZ(4), y + SZ(4) + i * h, w - SZ(8), h, SZ(5), T.raised);
        hv_text(x + SZ(12), y + SZ(4) + i * h + (h - hv_text_h(0)) / 2, f[i], 0, !i, T.text, o || !i ? T.raised : T.panel);
        if (o && U.pressed) { char t[40]; snprintf(t, sizeof t, "%s(", f[i]); ed_put(a, g_ec, t, strlen(t)); g_refa = -1; }
    }
    hv_text(x + SZ(12), y + SZ(6) + k * h, b, SZ(12), 0, T.muted, T.panel);
}
static int over_list(void)                                 /* the pointer is on that list */
{
    int a, n = fn_word(&a), k = 0;
    if (!n) return 0;
    while (k < 7 && fn_begins(g_e + a, (size_t)n, k)) k++;
    int y = g_bar || !g_bw ? BAR + SZ(36) : g_by + g_bh + SZ(4), all = SZ(26) * k + SZ(30);
    if (y + all > GB && !(g_bar || !g_bw)) y = g_by - all - SZ(4);
    return k && ui_over(g_bar || !g_bw ? g_barx : g_bx, y, SZ(260), all);
}

int app_main(void)
{
    int vdrag = 0, hdrag = 0;
    int64_t vt = 0, ht = 0;
    char title[HV_PATH_MAX + 20], path[HV_PATH_MAX];
    if (!ui_frame(50)) return 0;
    if (!font_init()) { hv_message("Sheets", "Its fonts are missing. Install Sheets again from the App Library."); return 1; }
    fresh();
    g_kept = hv_ms();
    int opened = hv_opened_path(path, sizeof path);
    take_kept();
    if (opened && (!B->changed || may_leave())) open_path(path);
    while (!g_quit) {
        if (!ui_frame(g_cp && !g_ed ? 120 : 500) || ui_closed) { ui_closed = 0; if (may_leave()) break; continue; }
        if (hv_opened_path(path, sizeof path) && may_leave()) open_path(path);
        snprintf(title, sizeof title, "%s%s - Sheets", B->changed || (g_ed && strcmp(g_e, g_was)) ? "*" : "", g_path[0] ? base_name(g_path) : "New workbook");
        hv_title(title);

        GY = BAR + SZ(34) + (g_find ? SZ(44) : 0) + SZ(22);
        places();
        if (U.key >= 0 && !g_names && !(g_find && (g_focus[0] || g_focus[1]))) { on_key(U.key, hv_mods()); U.key = -1; }
        if (g_quit) break;
        GY = BAR + SZ(34) + (g_find ? SZ(44) : 0) + SZ(22);
        places();
        if (g_show) { if (g_ed) { if (B->act == g_es && g_refa < 0) show_cell(g_er, g_ek); } else show_cell(one(B->sel) || whole_c(B->sel) || whole_r(B->sel) ? B->r : g_xr, one(B->sel) || whole_c(B->sel) || whole_r(B->sel) ? B->c : g_xc); g_show = 0; }
        if (U.wheel && ui_over(0, GY - HH, V.w, GB - GY + HH)) {
            int m = hv_mods();
            if (m & HV_MOD_CTRL) { zoom_to(S()->zoom + (U.wheel > 0 ? 10 : -10)); g_show = 0; places(); }
            else if (m & HV_MOD_SHIFT) scroll_x(-U.wheel * SZ(60));
            else scroll_y(-U.wheel * SZ(48));
        }
        cell_box();
        mouse(vdrag || hdrag || over_list());
        places();

        draw_grid();
        over_grid();
        heads(-1, -1);

        /* scroll bars, in 64ths of a row and a column */
        int rows, cols, vr = 0, vc = 0;
        used(S(), &rows, &cols);
        vr = last_row(GB, FY - g_oy, g_r0) - g_r0; vc = last_col(GR, FX - g_ox, g_c0) - g_c0;
        if (vr < 1) vr = 1;
        if (vc < 1) vc = 1;
        double fh = rh(g_r0), fw = cw(g_c0);
        int64_t at = (int64_t)(g_r0 - S()->fr) * 64 + (fh > 0 ? (int)(g_oy / fh * 64) : 0), ax = (int64_t)(g_c0 - S()->fc) * 64 + (fw > 0 ? (int)(g_ox / fw * 64) : 0);
        if (!vdrag) { int n = rows > g_r0 + vr ? rows : g_r0 + vr; vt = (int64_t)(n + vr / 2 + 20 - S()->fr) * 64; }
        if (!hdrag) { int n = cols > g_c0 + vc ? cols : g_c0 + vc; ht = (int64_t)(n + 6 - S()->fc) * 64; }
        int half = V.w * 6 / 10, ty = GB, th = SZ(30);
        hv_fill(GR, GY - HH, V.w - GR, HH, T.panel);
        if (ui_scroll(GR, GY, GB - GY, vt, (int64_t)vr * 64, &at, 0, &vdrag)) { g_r0 = S()->fr + (int)(at / 64); if (g_r0 >= MAXR) g_r0 = MAXR - 1; g_oy = rh(g_r0) * (double)(at % 64) / 64; }
        tabs(ty, th, half);
        if (ui_scroll(half, ty + SZ(9), V.w - half - SZ(12), ht, (int64_t)vc * 64, &ax, 1, &hdrag)) { g_c0 = S()->fc + (int)(ax / 64); if (g_c0 >= MAXC) g_c0 = MAXC - 1; g_ox = cw(g_c0) * (double)(ax % 64) / 64; }
        top_bar();
        form_bar(BAR);
        if (g_find) find_bar(BAR + SZ(34));
        fn_list();
        status_bar(V.h - SZ(28));
        act();
        if (g_ctx >= 0) { int w = g_ctx; g_ctx = -1; context_menu(w); }
        if (g_quit) break;
        if (!g_ed && B->changed && B->edits != g_kept_edits && hv_ms() - g_kept > 60000 && hv_ms() - g_acted > 1500) keep_copy();
    }
    if (B) { B->changed = 0; kept_forget(); }
    hv_pointer(HV_PTR_ARROW);
    return 0;
}
#ifndef HOST
int main(void) { return app_main(); }
#endif

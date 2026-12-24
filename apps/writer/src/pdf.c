/* pdf.c -- see pdf.h. The fonts go into the file whole (each is about
   50 KB, less when packed), so it looks the same on every computer; the
   glyphs come with their characters, so its text can be found and copied. */
#include "pdf.h"
#include "zip.h"
#include <stdlib.h>
#include <string.h>

static int new_obj(pdf_t *p)
{
    if (p->nobj == p->cobj) { int c = p->cobj ? p->cobj * 2 : 64; int *q = realloc(p->obj, sizeof(int) * (size_t)c); if (!q) { p->out.bad = 1; return 1; } p->obj = q; p->cobj = c; }
    p->obj[p->nobj] = 0;
    return ++p->nobj;                      /* numbers begin at 1 */
}
static void open_obj(pdf_t *p, int n) { p->obj[n - 1] = (int)p->out.n; sb_printf(&p->out, "%d 0 obj\n", n); }
static void stream(pdf_t *p, int n, const char *dict, const void *d, size_t len, int pack)
{
    sb_t z = { 0 };
    if (pack) { zlib_mem(d, len, &z); if (z.bad) p->out.bad = 1; d = z.p; len = z.n; }
    open_obj(p, n);
    sb_printf(&p->out, "<< %s%s /Length %u >>\nstream\n", dict, pack ? " /Filter /FlateDecode" : "", (unsigned)len);
    if (d) sb_add(&p->out, d, len);
    sb_puts(&p->out, "\nendstream\nendobj\n");
    sb_free(&z);
}
void pdf_begin(pdf_t *p) { memset(p, 0, sizeof *p); sb_puts(&p->out, "%PDF-1.5\n%\xE2\xE3\xCF\xD3\n"); p->root = new_obj(p); new_obj(p); }   /* 1 the catalogue, 2 the pages */
static void flush(pdf_t *p)
{
    if (!p->w) return;
    int c = new_obj(p), g = new_obj(p);
    stream(p, c, "", p->page.p, p->page.n, 1);
    open_obj(p, g);
    sb_printf(&p->out, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 ");
    sb_num(&p->out, p->w, 2); sb_putc(&p->out, ' '); sb_num(&p->out, p->h, 2);
    sb_printf(&p->out, "] /Contents %d 0 R /Resources 3 0 R >>\nendobj\n", c);
    if (p->npages == p->cpages) { int k = p->cpages ? p->cpages * 2 : 16; int *q = realloc(p->pages, sizeof(int) * (size_t)k); if (!q) { p->out.bad = 1; return; } p->pages = q; p->cpages = k; }
    p->pages[p->npages++] = g;
    p->page.n = 0;
}
void pdf_page(pdf_t *p, double w, double h)
{
    if (p->nobj == 2) new_obj(p);         /* 3: the resources, shared by all pages */
    flush(p);
    p->w = w; p->h = h;
}
static void color(pdf_t *p, uint32_t c, const char *op)
{
    sb_num(&p->page, (c >> 16 & 255) / 255.0, 3); sb_putc(&p->page, ' ');
    sb_num(&p->page, (c >> 8 & 255) / 255.0, 3); sb_putc(&p->page, ' ');
    sb_num(&p->page, (c & 255) / 255.0, 3); sb_putc(&p->page, ' '); sb_puts(&p->page, op);
}
static void nums(pdf_t *p, double a, double b) { sb_num(&p->page, a, 2); sb_putc(&p->page, ' '); sb_num(&p->page, b, 2); sb_putc(&p->page, ' '); }
void pdf_text(pdf_t *p, int face, double size, uint32_t c, double x, double y, const uint32_t *s, int n)
{
    int cur = -1;
    if (n <= 0) return;
    sb_puts(&p->page, "BT "); color(p, c, "rg ");
    nums(p, 1, 0); nums(p, 0, 1); nums(p, x, p->h - y); sb_puts(&p->page, "Tm ");
    for (int i = 0; i < n; i++) {
        int f = face, g = font_glyph(&f, s[i]);
        if (f != cur) {
            if (cur >= 0) sb_puts(&p->page, "> Tj ");
            if (!p->used[f]) { p->used[f] = calloc(1, 8192); p->uni[f] = calloc(65536, 2); p->fobj[f] = new_obj(p); if (!p->used[f] || !p->uni[f]) { p->out.bad = 1; return; } }
            sb_printf(&p->page, "/F%d ", f); sb_num(&p->page, size, 2); sb_puts(&p->page, " Tf <");
            cur = f;
        }
        p->used[f][g >> 3] |= (uint8_t)(1 << (g & 7));
        if (!p->uni[f][g]) p->uni[f][g] = (uint16_t)(s[i] < 0x10000 ? s[i] : 0xFFFD);
        sb_printf(&p->page, "%04X", (unsigned)g);
    }
    sb_puts(&p->page, "> Tj ET\n");
}
void pdf_fill(pdf_t *p, double x, double y, double w, double h, uint32_t c)
{
    color(p, c, "rg "); nums(p, x, p->h - y - h); nums(p, w, h); sb_puts(&p->page, "re f\n");
}
void pdf_line(pdf_t *p, double x0, double y0, double x1, double y1, double t, uint32_t c)
{
    color(p, c, "RG "); sb_num(&p->page, t, 2); sb_puts(&p->page, " w ");
    nums(p, x0, p->h - y0); sb_puts(&p->page, "m "); nums(p, x1, p->h - y1); sb_puts(&p->page, "l S\n");
}
int pdf_image(pdf_t *p, const uint8_t *jpeg, size_t nj, const uint32_t *argb, int w, int h)
{
    int o = new_obj(p), comps = 3;
    char d[200];
    sb_t t = { 0 };
    if (jpeg)                              /* how many colours it has stands in its frame header */
        for (size_t i = 2; i + 9 < nj && jpeg[i] == 0xFF;) {
            int m = jpeg[i + 1];
            if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) { comps = jpeg[i + 9]; break; }
            i += 2 + ((size_t)jpeg[i + 2] << 8 | jpeg[i + 3]);
        }
    if (comps != 1 && comps != 3) jpeg = 0;
    sb_printf(&t, "/Type /XObject /Subtype /Image /Width %d /Height %d /BitsPerComponent 8 /ColorSpace /Device%s%s", w, h, jpeg && comps == 1 ? "Gray" : "RGB", jpeg ? " /Filter /DCTDecode" : "");
    strlcpy(d, t.p ? t.p : "", sizeof d);
    sb_free(&t);
    if (jpeg) stream(p, o, d, jpeg, nj, 0);
    else {
        uint8_t *rgb = malloc((size_t)w * (size_t)h * 3 + 1);
        if (!rgb) { p->out.bad = 1; return -1; }
        for (int i = 0; i < w * h; i++) {          /* see-through parts show the paper */
            uint32_t c = argb[i], a = c >> 24;
            for (int k = 0; k < 3; k++) rgb[3 * i + k] = (uint8_t)(((c >> (16 - 8 * k) & 255) * a + 255 * (255 - a)) / 255);
        }
        stream(p, o, d, rgb, (size_t)w * (size_t)h * 3, 1);
        free(rgb);
    }
    if (p->nimg == p->cimg) { int k = p->cimg ? p->cimg * 2 : 16; int *q = realloc(p->imgs, sizeof(int) * (size_t)k); if (!q) { p->out.bad = 1; return -1; } p->imgs = q; p->cimg = k; }
    p->imgs[p->nimg] = o;
    return p->nimg++;
}
void pdf_draw(pdf_t *p, int k, double x, double y, double w, double h)
{
    if (k < 0) return;
    sb_puts(&p->page, "q "); nums(p, w, 0); nums(p, 0, h); nums(p, x, p->h - y - h); sb_printf(&p->page, "cm /I%d Do Q\n", k);
}
void pdf_alpha(pdf_t *p, unsigned a) { if (a > 255) a = 255; p->alpha[a >> 3] |= (uint8_t)(1 << (a & 7)); sb_printf(&p->page, "/A%u gs ", a); }
static void font_objs(pdf_t *p, int f)
{
    int a, d, g, n, file = new_obj(p), desc = new_obj(p), cid = new_obj(p), tu = new_obj(p);
    const uint8_t *b = font_file(f, &n);
    char name[40], t[80];
    static const char *const fam[] = { "HavenSans", "HavenSerif", "HavenMono", "HavenCalm" };
    static const char *const sty[] = { "", ",Bold", ",Italic", ",BoldItalic" };
    sb_t m = { 0 };
    font_metrics(f, &a, &d, &g);
    strcpy(name, fam[f / 4]); strcat(name, sty[f & 3]);
    sb_printf(&m, "/Length1 %d", n); strlcpy(t, m.p ? m.p : "", sizeof t); m.n = 0;
    stream(p, file, t, b, (size_t)n, 1);
    open_obj(p, desc);
    sb_printf(&p->out, "<< /Type /FontDescriptor /FontName /%s /Flags %d /FontBBox [-600 -400 1600 1200] /ItalicAngle %d /Ascent %d /Descent %d /CapHeight 716 /StemV 80 /FontFile2 %d 0 R >>\nendobj\n",
              name, 4 | (f / 4 == F_SERIF ? 2 : 0) | (f / 4 == F_MONO ? 1 : 0) | (f & 2 ? 64 : 0), f & 2 ? -12 : 0, a * 1000 / F_EM, -d * 1000 / F_EM, file);
    open_obj(p, cid);
    sb_printf(&p->out, "<< /Type /Font /Subtype /CIDFontType2 /BaseFont /%s /CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) /Supplement 0 >> /FontDescriptor %d 0 R /CIDToGIDMap /Identity /DW 500 /W [", name, desc);
    int count = 0;
    for (int i = 0; i < 65536; i++) if (p->used[f][i >> 3] & 1 << (i & 7)) {
        sb_printf(&p->out, "%d [", i); sb_num(&p->out, font_adv(f, p->uni[f][i]) * 1000.0 / F_EM, 2); sb_puts(&p->out, "] ");
        count++;
    }
    sb_puts(&p->out, "] >>\nendobj\n");
    sb_puts(&m, "/CIDInit /ProcSet findresource begin 12 dict begin begincmap /CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def "
                "/CMapName /Adobe-Identity-UCS def /CMapType 2 def 1 begincodespacerange <0000> <FFFF> endcodespacerange\n");
    int in = 0;
    for (int i = 0; i < 65536; i++) if (p->used[f][i >> 3] & 1 << (i & 7)) {
        if (!in) sb_printf(&m, "%d beginbfchar\n", count > 100 ? 100 : count);
        sb_printf(&m, "<%04X> <%04X>\n", (unsigned)i, (unsigned)p->uni[f][i]);
        count--;
        if (++in == 100 || !count) { sb_puts(&m, "endbfchar\n"); in = 0; }
    }
    sb_puts(&m, "endcmap CMapName currentdict /CMap defineresource pop end end\n");
    stream(p, tu, "", m.p, m.n, 1);
    sb_free(&m);
    open_obj(p, p->fobj[f]);
    sb_printf(&p->out, "<< /Type /Font /Subtype /Type0 /BaseFont /%s /Encoding /Identity-H /DescendantFonts [%d 0 R] /ToUnicode %d 0 R >>\nendobj\n", name, cid, tu);
}
int pdf_end(pdf_t *p, const char *title)
{
    if (!p->w) pdf_page(p, 595.3, 841.9);
    flush(p);
    for (int f = 0; f < F_FACES; f++) if (p->used[f] && !p->out.bad) font_objs(p, f);
    open_obj(p, 3);
    sb_puts(&p->out, "<< /Font <<");
    for (int f = 0; f < F_FACES; f++) if (p->used[f]) sb_printf(&p->out, " /F%d %d 0 R", f, p->fobj[f]);
    sb_puts(&p->out, " >> /XObject <<");
    for (int i = 0; i < p->nimg; i++) sb_printf(&p->out, " /I%d %d 0 R", i, p->imgs[i]);
    sb_puts(&p->out, " >> /ExtGState <<");
    for (int i = 0; i < 256; i++) if (p->alpha[i >> 3] & 1 << (i & 7)) { sb_printf(&p->out, " /A%d << /ca ", i); sb_num(&p->out, i / 255.0, 3); sb_puts(&p->out, " /CA "); sb_num(&p->out, i / 255.0, 3); sb_puts(&p->out, " >>"); }
    sb_puts(&p->out, " >> >>\nendobj\n");
    open_obj(p, 2);
    sb_puts(&p->out, "<< /Type /Pages /Kids [");
    for (int i = 0; i < p->npages; i++) sb_printf(&p->out, "%d 0 R ", p->pages[i]);
    sb_printf(&p->out, "] /Count %d >>\nendobj\n", p->npages);
    open_obj(p, 1);
    sb_puts(&p->out, "<< /Type /Catalog /Pages 2 0 R >>\nendobj\n");
    int info = new_obj(p);
    open_obj(p, info);
    sb_puts(&p->out, "<< /Producer (HavenDOS) /Title (");
    for (; *title; title++) if (*title >= 32 && *title < 127) { if (strchr("()\\", *title)) sb_putc(&p->out, '\\'); sb_putc(&p->out, *title); }
    sb_puts(&p->out, ") >>\nendobj\n");
    size_t x = p->out.n;
    sb_printf(&p->out, "xref\n0 %d\n0000000000 65535 f \n", p->nobj + 1);
    for (int i = 0; i < p->nobj; i++) sb_printf(&p->out, "%010d 00000 n \n", p->obj[i]);
    sb_printf(&p->out, "trailer\n<< /Size %d /Root 1 0 R /Info %d 0 R >>\nstartxref\n%u\n%%%%EOF\n", p->nobj + 1, info, (unsigned)x);
    return !p->out.bad && !p->page.bad;
}
void pdf_free(pdf_t *p)
{
    for (int f = 0; f < F_FACES; f++) { free(p->used[f]); free(p->uni[f]); }
    free(p->obj); free(p->pages); free(p->imgs);
    sb_free(&p->out); sb_free(&p->page);
    memset(p, 0, sizeof *p);
}

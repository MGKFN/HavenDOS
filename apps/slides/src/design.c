/* design.c -- the designs Slides comes with, and the empty presentation: a
   theme, a master and nine layouts, as PowerPoint writes them. A design is a
   set of colours, two fonts and a way to decorate (look). */
#include "deck.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* dk1 lt1 dk2 lt2, six accents */
const design_t DESIGN[] = {
    { "Simple",  { 0x1F2430, 0xFFFFFF, 0x44546A, 0xEEF1F6, 0x2F6FE4, 0xE8743B, 0x19A979, 0xF2B134, 0x945ECF, 0xE0457B }, "Calibri", "Calibri", 0 },
    { "Ocean",   { 0x0B2B3C, 0xFFFFFF, 0x0F4C5C, 0xE3F2F5, 0x1286A8, 0x2EC4B6, 0xFF9F1C, 0x5B7DB1, 0xE4572E, 0x7AC74F }, "Calibri", "Calibri", 1 },
    { "Night",   { 0x12151C, 0xF4F6FA, 0x1E2430, 0xB9C2D4, 0x4C8DFF, 0x2DD4BF, 0xF5A524, 0xF31260, 0xA78BFA, 0x84CC16 }, "Arial", "Arial", 2 },
    { "Paper",   { 0x3A2F28, 0xFBF6EC, 0x6B4F3A, 0xEFE5D2, 0xA4452C, 0x5F7A61, 0xC99846, 0x4F6D8A, 0x8C5E7C, 0x7D8471 }, "Georgia", "Georgia", 3 },
    { "Sunrise", { 0x3B1D3A, 0xFFFFFF, 0x7A2E5D, 0xFFF1E6, 0xF25C54, 0xF7B267, 0x9D4EDD, 0x3A86FF, 0x2A9D8F, 0xE76F9B }, "Calibri", "Calibri", 4 },
    { "Forest",  { 0x1E2B22, 0xFFFFFF, 0x2F5D3A, 0xEDF4EC, 0x3C8D40, 0xA3B18A, 0xD9902F, 0x5A7D9A, 0x9C6644, 0x6A994E }, "Calibri", "Calibri", 5 },
    { "Berry",   { 0x2A1B3D, 0xFFFFFF, 0x5B2A86, 0xF3ECFA, 0x7B2CBF, 0xE0457B, 0x3FA7D6, 0xF2B134, 0x59CD90, 0xFF6B6B }, "Arial", "Arial", 6 },
    { "School",  { 0x1B2A49, 0xFFFFFF, 0x24478F, 0xFFF8E1, 0x24478F, 0xFFB703, 0xE63946, 0x2A9D8F, 0x8E7DBE, 0xFB8500 }, "Arial", "Calibri", 7 },
    { "Contrast",{ 0x000000, 0xFFFFFF, 0x222222, 0xF2F2F2, 0xD90429, 0x2B2D42, 0x8D99AE, 0xFFB703, 0x118AB2, 0x06D6A0 }, "Arial", "Arial", 8 },
    { "Mint",    { 0x12372A, 0xFFFFFF, 0x436850, 0xEAF7F0, 0x20B486, 0x0E7C7B, 0xF4A259, 0xBC4B51, 0x5B8E7D, 0x8CB369 }, "Calibri", "Calibri", 9 },
};
const int NDESIGN = (int)(sizeof DESIGN / sizeof DESIGN[0]);
const char *const LAYOUT[] = { "Title Slide", "Title and Content", "Section Header", "Two Content", "Comparison", "Title Only", "Picture with Caption", "Big Statement", "Blank" };
#define NLAY 9

const char *const GEO[] = { "rect", "roundRect", "ellipse", "triangle", "rtTriangle", "diamond", "parallelogram", "trapezoid", "pentagon", "hexagon", "octagon", "star4", "star5", "star6",
    "rightArrow", "leftArrow", "upArrow", "downArrow", "leftRightArrow", "upDownArrow", "chevron", "homePlate", "wedgeRectCallout", "wedgeRoundRectCallout", "wedgeEllipseCallout", "cloud", "heart",
    "line", "donut", "plus", "bentConnector3", "curvedConnector3", "round2SameRect", "lightningBolt", "sun", "frame", "can", "leftBrace", "rightBrace", "leftBracket", "rightBracket", "pie", "blockArc", "teardrop", "bevel", "foldedCorner", "arc", "cube" };
const int NGEO = (int)(sizeof GEO / sizeof GEO[0]);
int geo_find(const char *n)
{
    static const char *const also[][2] = { { "straightConnector1", "line" }, { "flowChartProcess", "rect" }, { "flowChartDecision", "diamond" }, { "flowChartAlternateProcess", "roundRect" }, { "flowChartConnector", "ellipse" },
        { "flowChartInputOutput", "parallelogram" }, { "cloudCallout", "cloud" }, { "mathPlus", "plus" }, { "snip1Rect", "rect" }, { "round1Rect", "roundRect" }, { "round2DiagRect", "roundRect" }, { "bentConnector2", "bentConnector3" }, { "curvedConnector2", "curvedConnector3" },
        { "star8", "star6" }, { "star7", "star6" }, { "heptagon", "octagon" }, { "decagon", "octagon" }, { "dodecagon", "octagon" }, { "flowChartMagneticDisk", "can" }, { "notchedRightArrow", "rightArrow" }, { "stripedRightArrow", "rightArrow" }, { "chord", "pie" } };
    for (int i = 0; i < NGEO; i++) if (!strcmp(n, GEO[i])) return i;
    if (!strcmp(n, "flowChartTerminator")) return 1;
    for (int i = 0; i < (int)(sizeof also / sizeof also[0]); i++) if (!strcmp(n, also[i][0])) return geo_find(also[i][1]);
    return 0;
}

#define NS "xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" xmlns:p=\"http://schemas.openxmlformats.org/presentationml/2006/main\""
#define XML "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
#define REL "http://schemas.openxmlformats.org/officeDocument/2006/relationships/"
#define TREE "<p:spTree><p:nvGrpSpPr><p:cNvPr id=\"1\" name=\"\"/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr><p:grpSpPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"0\" cy=\"0\"/><a:chOff x=\"0\" y=\"0\"/><a:chExt cx=\"0\" cy=\"0\"/></a:xfrm></p:grpSpPr>"

static int g_w, g_h, g_id;
static int X(int v) { return (int)((long long)v * g_w / 1280); }         /* the drawings below are for 1280 by 720 */
static int Y(int v) { return (int)((long long)v * g_h / 720); }
static void xf(sb_t *o, int x, int y, int w, int h) { sb_printf(o, "<a:xfrm><a:off x=\"%d\" y=\"%d\"/><a:ext cx=\"%d\" cy=\"%d\"/></a:xfrm>", X(x), Y(y), X(w), Y(h)); }
static void put(zip_t *z, const char *name, sb_t *o) { zip_put(z, name, o->p ? o->p : "", o->n); o->n = 0; }

static void deco(sb_t *o, const char *geo, int x, int y, int w, int h, const char *clr, int alpha)      /* a coloured shape of the design */
{
    sb_printf(o, "<p:sp><p:nvSpPr><p:cNvPr id=\"%d\" name=\"Decoration %d\"/><p:cNvSpPr/><p:nvPr userDrawn=\"1\"/></p:nvSpPr><p:spPr>", g_id, g_id - 1); g_id++;
    if (!strcmp(geo, "ellipse")) sb_printf(o, "<a:xfrm><a:off x=\"%d\" y=\"%d\"/><a:ext cx=\"%d\" cy=\"%d\"/></a:xfrm>", X(x), Y(y), Y(w), Y(h)); else xf(o, x, y, w, h);
    sb_printf(o, "<a:prstGeom prst=\"%s\"><a:avLst/></a:prstGeom><a:solidFill><a:schemeClr val=\"%s\">", geo, clr);
    if (alpha < 100) sb_printf(o, "<a:alpha val=\"%d\"/>", alpha * 1000);
    sb_puts(o, "</a:schemeClr></a:solidFill><a:ln><a:noFill/></a:ln></p:spPr><p:txBody><a:bodyPr/><a:lstStyle/><a:p><a:endParaRPr lang=\"en-US\"/></a:p></p:txBody></p:sp>");
}
/* a place for text. lst: what its letters look like, for the first level */
static void place(sb_t *o, const char *name, const char *type, int idx, int x, int y, int w, int h, const char *body, const char *lst, const char *text)
{
    sb_printf(o, "<p:sp><p:nvSpPr><p:cNvPr id=\"%d\" name=\"%s\"/><p:cNvSpPr><a:spLocks noGrp=\"1\"/></p:cNvSpPr><p:nvPr><p:ph", g_id++, name);
    if (type[0]) sb_printf(o, " type=\"%s\"", type);
    if (!strcmp(type, "dt") || !strcmp(type, "ftr") || !strcmp(type, "sldNum")) sb_puts(o, " sz=\"quarter\"");
    if (idx) sb_printf(o, " idx=\"%d\"", idx);
    sb_puts(o, "/></p:nvPr></p:nvSpPr>");
    if (w) { sb_puts(o, "<p:spPr>"); xf(o, x, y, w, h); sb_puts(o, "<a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></p:spPr>"); } else sb_puts(o, "<p:spPr/>");
    sb_printf(o, "<p:txBody><a:bodyPr%s</a:bodyPr><a:lstStyle>%s</a:lstStyle>", body, lst);
    if (!strcmp(type, "sldNum")) sb_puts(o, "<a:p><a:fld id=\"{B6F15528-21DE-4FAA-801E-634DDDAF4B2B}\" type=\"slidenum\"><a:rPr lang=\"en-US\"/><a:t>\xE2\x80\xB9#\xE2\x80\xBA</a:t></a:fld><a:endParaRPr lang=\"en-US\"/></a:p>");
    else sb_printf(o, "<a:p><a:r><a:rPr lang=\"en-US\"/><a:t>%s</a:t></a:r><a:endParaRPr lang=\"en-US\"/></a:p>", text);
    sb_puts(o, "</p:txBody></p:sp>");
}
static void footers(sb_t *o, int where)
{
    static const char *const sz = "<a:lvl1pPr algn=\"%s\"><a:defRPr sz=\"1200\"><a:solidFill><a:schemeClr val=\"tx1\"><a:tint val=\"75000\"/></a:schemeClr></a:solidFill></a:defRPr></a:lvl1pPr>";
    char l[260];
    snprintf(l, sizeof l, sz, "l");   place(o, "Date Placeholder", "dt", where ? 10 : 2, 88, 667, where ? 0 : 288, 38, where ? ">" : " vert=\"horz\" anchor=\"ctr\">", where ? "" : l, "");
    snprintf(l, sizeof l, sz, "ctr"); place(o, "Footer Placeholder", "ftr", where ? 11 : 3, 424, 667, where ? 0 : 432, 38, where ? ">" : " vert=\"horz\" anchor=\"ctr\">", where ? "" : l, "");
    snprintf(l, sizeof l, sz, "r");   place(o, "Slide Number Placeholder", "sldNum", where ? 12 : 4, 904, 667, where ? 0 : 288, 38, where ? ">" : " vert=\"horz\" anchor=\"ctr\">", where ? "" : l, "");
}
static void bg(sb_t *o, const char *clr) { sb_printf(o, "<p:bg><p:bgPr><a:solidFill><a:schemeClr val=\"%s\"/></a:solidFill><a:effectLst/></p:bgPr></p:bg>", clr); }
static void bg2(sb_t *o, const char *a, const char *b, int ang) { sb_printf(o, "<p:bg><p:bgPr><a:gradFill rotWithShape=\"1\"><a:gsLst><a:gs pos=\"0\"><a:schemeClr val=\"%s\"/></a:gs><a:gs pos=\"100000\"><a:schemeClr val=\"%s\"/></a:gs></a:gsLst><a:lin ang=\"%d\" scaled=\"0\"/></a:gradFill><a:effectLst/></p:bgPr></p:bg>", a, b, ang * 60000); }

static void theme(sb_t *o, const design_t *d)
{
    static const char *const n[] = { "dk1", "lt1", "dk2", "lt2", "accent1", "accent2", "accent3", "accent4", "accent5", "accent6" };
    sb_printf(o, XML "<a:theme xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" name=\"Haven %s\"><a:themeElements><a:clrScheme name=\"Haven %s\">", d->name, d->name);
    for (int i = 0; i < 10; i++) sb_printf(o, "<a:%s><a:srgbClr val=\"%06X\"/></a:%s>", n[i], (unsigned)d->c[i], n[i]);
    sb_printf(o, "<a:hlink><a:srgbClr val=\"%06X\"/></a:hlink><a:folHlink><a:srgbClr val=\"%06X\"/></a:folHlink></a:clrScheme>", (unsigned)d->c[4], (unsigned)d->c[8]);
    sb_printf(o, "<a:fontScheme name=\"Haven %s\"><a:majorFont><a:latin typeface=\"%s\"/><a:ea typeface=\"\"/><a:cs typeface=\"\"/></a:majorFont><a:minorFont><a:latin typeface=\"%s\"/><a:ea typeface=\"\"/><a:cs typeface=\"\"/></a:minorFont></a:fontScheme>", d->name, d->major, d->minor);
    sb_puts(o, "<a:fmtScheme name=\"Haven\"><a:fillStyleLst>");
    for (int i = 0; i < 3; i++) sb_puts(o, "<a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill>");
    sb_puts(o, "</a:fillStyleLst><a:lnStyleLst>");
    for (int i = 0; i < 3; i++) sb_printf(o, "<a:ln w=\"%d\" cap=\"flat\" cmpd=\"sng\" algn=\"ctr\"><a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill><a:prstDash val=\"solid\"/></a:ln>", 9525 * (i + 1));
    sb_puts(o, "</a:lnStyleLst><a:effectStyleLst>");
    for (int i = 0; i < 3; i++) sb_puts(o, "<a:effectStyle><a:effectLst/></a:effectStyle>");
    sb_puts(o, "</a:effectStyleLst><a:bgFillStyleLst>");
    for (int i = 0; i < 3; i++) sb_puts(o, "<a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill>");
    sb_puts(o, "</a:bgFillStyleLst></a:fmtScheme></a:themeElements><a:objectDefaults/><a:extraClrSchemeLst/></a:theme>");
}
static void levels(sb_t *o, const char *tag, const design_t *d, int title)
{
    static const int size[] = { 2800, 2400, 2000, 1800, 1800, 1800, 1800, 1800, 1800 };
    sb_printf(o, "<p:%s>", tag);
    for (int i = 0; i < (title ? 1 : 9); i++) {
        if (title) sb_printf(o, "<a:lvl1pPr algn=\"l\" defTabSz=\"914400\" rtl=\"0\" eaLnBrk=\"1\" latinLnBrk=\"0\" hangingPunct=\"1\"><a:lnSpc><a:spcPct val=\"90000\"/></a:lnSpc><a:spcBef><a:spcPct val=\"0\"/></a:spcBef><a:buNone/><a:defRPr sz=\"4000\" b=\"%d\" kern=\"1200\">", d->look == 3 ? 0 : 1);
        else sb_printf(o, "<a:lvl%dpPr marL=\"%d\" indent=\"-228600\" algn=\"l\" defTabSz=\"914400\" rtl=\"0\" eaLnBrk=\"1\" latinLnBrk=\"0\" hangingPunct=\"1\"><a:lnSpc><a:spcPct val=\"95000\"/></a:lnSpc><a:spcBef><a:spcPts val=\"%d\"/></a:spcBef>"
                          "<a:buClr><a:schemeClr val=\"accent1\"/></a:buClr><a:buFont typeface=\"Arial\"/><a:buChar char=\"\xE2\x80\xA2\"/><a:defRPr sz=\"%d\" kern=\"1200\">", i + 1, 228600 + 457200 * i, i ? 500 : 1000, size[i]);
        const char *c = title ? (d->look == 6 ? "bg1" : d->look == 0 || d->look == 2 || d->look == 8 ? "tx1" : "tx2") : "tx1";
        sb_printf(o, "<a:solidFill><a:schemeClr val=\"%s\"/></a:solidFill><a:latin typeface=\"+m%s-lt\"/><a:ea typeface=\"+m%s-ea\"/><a:cs typeface=\"+m%s-cs\"/></a:defRPr></a:lvl%dpPr>", c, title ? "j" : "n", title ? "j" : "n", title ? "j" : "n", i + 1);
    }
    sb_printf(o, "</p:%s>", tag);
}
static void master(sb_t *o, const design_t *d)
{
    int k = d->look;
    g_id = 2;
    sb_puts(o, XML "<p:sldMaster " NS "><p:cSld>");
    if (k == 4) bg2(o, "bg1", "bg2", 45); else if (k == 9) bg(o, "bg2"); else bg(o, "bg1");
    sb_puts(o, TREE);
    switch (k) {
    case 0: deco(o, "rect", 88, 158, 64, 5, "accent1", 100); break;
    case 1: deco(o, "rect", 0, 0, 1280, 14, "accent1", 100); deco(o, "ellipse", 1140, 560, 280, 280, "accent2", 16); deco(o, "ellipse", 1060, 640, 160, 160, "accent1", 14); break;
    case 2: deco(o, "rect", 0, 0, 10, 720, "accent1", 100); deco(o, "rect", 88, 158, 1104, 1, "tx2", 40); break;
    case 3: deco(o, "rect", 40, 36, 1200, 2, "accent1", 100); deco(o, "rect", 40, 682, 1200, 2, "accent1", 100); break;
    case 4: deco(o, "ellipse", 1080, -160, 380, 380, "accent2", 35); deco(o, "ellipse", 1190, 40, 200, 200, "accent1", 30); break;
    case 5: deco(o, "rect", 0, 0, 40, 720, "tx2", 100); deco(o, "rect", 40, 0, 10, 720, "accent2", 100); break;
    case 6: deco(o, "rect", 0, 0, 1280, 140, "accent1", 100); deco(o, "rect", 0, 140, 1280, 8, "accent2", 100); break;
    case 7: deco(o, "rect", 0, 700, 1280, 20, "accent1", 100); deco(o, "rect", 0, 692, 1280, 8, "accent2", 100); break;
    case 8: deco(o, "rect", 88, 40, 90, 12, "accent1", 100); break;
    case 9: deco(o, "roundRect", 44, 150, 1192, 504, "bg1", 100); break;
    }
    int ty = k == 6 ? 20 : k == 9 ? 30 : 44, th = k == 9 || k == 6 ? 104 : 110;
    place(o, "Title Placeholder 1", "title", 0, 88, ty, 1104, th, " vert=\"horz\" lIns=\"91440\" tIns=\"45720\" rIns=\"91440\" bIns=\"45720\" rtlCol=\"0\" anchor=\"ctr\"><a:normAutofit/>", "", "Click to add a title");
    place(o, "Text Placeholder 2", "body", 1, 88, 178, 1104, 464, " vert=\"horz\" lIns=\"91440\" tIns=\"45720\" rIns=\"91440\" bIns=\"45720\" rtlCol=\"0\"><a:normAutofit/>", "", "Click to add text");
    footers(o, 0);
    sb_puts(o, "</p:spTree></p:cSld>");
    if (k == 2) sb_puts(o, "<p:clrMap bg1=\"dk1\" tx1=\"lt1\" bg2=\"dk2\" tx2=\"lt2\"");
    else sb_puts(o, "<p:clrMap bg1=\"lt1\" tx1=\"dk1\" bg2=\"lt2\" tx2=\"dk2\"");
    sb_puts(o, " accent1=\"accent1\" accent2=\"accent2\" accent3=\"accent3\" accent4=\"accent4\" accent5=\"accent5\" accent6=\"accent6\" hlink=\"hlink\" folHlink=\"folHlink\"/><p:sldLayoutIdLst>");
    for (int i = 0; i < NLAY; i++) sb_printf(o, "<p:sldLayoutId id=\"%u\" r:id=\"rId%d\"/>", 2147483649u + (unsigned)i, i + 1);
    sb_puts(o, "</p:sldLayoutIdLst><p:txStyles>");
    levels(o, "titleStyle", d, 1); levels(o, "bodyStyle", d, 0);
    sb_puts(o, "<p:otherStyle><a:defPPr><a:defRPr lang=\"en-US\"/></a:defPPr></p:otherStyle></p:txStyles></p:sldMaster>");
}
static void layout(sb_t *o, const design_t *d, int n)
{
    static const char *const type[] = { "title", "obj", "secHead", "twoObj", "twoTxTwoObj", "titleOnly", "picTx", "tx", "blank" };
    int k = d->look, bold = k != 3;                      /* full: a title slide in colour */
    int full = k == 1 || k == 2 || k == 4 || k == 5 || k == 6 || k == 7 || k == 8 || k == 9, own = n == 0 || n == 2 || n == 7;
    g_id = 2;
    sb_printf(o, XML "<p:sldLayout " NS "%s%s%s preserve=\"1\"%s><p:cSld name=\"%s\">", n == 7 ? "" : " type=\"", n == 7 ? "" : type[n], n == 7 ? "" : "\"", own || (n == 8 && (k == 9 || k == 6 || k == 0 || k == 2)) ? " showMasterSp=\"0\"" : "", LAYOUT[n]);
    const char *tc = "tx1", *sc = "tx2";                 /* the title's and the second colour */
    if (own) {
        if (k == 1) bg2(o, "tx2", "accent1", 45);
        else if (k == 2) bg(o, "bg2");
        else if (k == 4) bg2(o, "accent3", "accent1", 45);
        else if (k == 5 || k == 9) bg(o, "tx2");
        else if (k == 6) bg2(o, "accent1", "tx2", 60);
        else if (k == 7) bg(o, "accent1");
        else if (k == 8) bg(o, n == 0 ? "tx1" : "accent1");
        if (full) { tc = k == 2 ? "tx1" : "bg1"; sc = k == 2 ? "tx2" : "bg2"; }
    }
    sb_puts(o, TREE);
    if (own) switch (k) {
    case 0: deco(o, "rect", 0, 0, 24, 720, "accent1", 100); break;
    case 1: deco(o, "ellipse", 920, 330, 620, 620, "bg1", 9); deco(o, "ellipse", 1010, -190, 400, 400, "accent2", 30); break;
    case 2: deco(o, "rect", 0, 0, 10, 720, "accent1", 100); deco(o, "ellipse", 940, 120, 480, 480, "accent1", 18); deco(o, "ellipse", 1080, 380, 260, 260, "accent2", 20); break;
    case 3: deco(o, "rect", 40, 36, 1200, 2, "accent1", 100); deco(o, "rect", 40, 682, 1200, 2, "accent1", 100); deco(o, "rect", 40, 44, 1200, 1, "accent1", 100); deco(o, "rect", 40, 675, 1200, 1, "accent1", 100); break;
    case 4: deco(o, "ellipse", 900, 380, 560, 560, "accent2", 45); deco(o, "ellipse", 1040, 240, 260, 260, "bg1", 15); break;
    case 5: deco(o, "rect", 0, 560, 1280, 160, "accent1", 100); deco(o, "rect", 0, 552, 1280, 8, "accent2", 100); break;
    case 6: deco(o, "rect", 0, 0, 1280, 720, "bg1", 5); deco(o, "ellipse", -160, 420, 460, 460, "accent2", 28); deco(o, "ellipse", 1030, -140, 420, 420, "accent3", 25); break;
    case 7: deco(o, "rect", 0, 540, 1280, 180, "accent2", 100); deco(o, "ellipse", 1040, 60, 170, 170, "accent2", 100); break;
    case 8: deco(o, "rect", 88, 96, 180, 18, n == 0 ? "accent1" : "bg1", 100); break;
    case 9: deco(o, "ellipse", 960, -120, 500, 500, "accent1", 60); deco(o, "ellipse", -120, 500, 360, 360, "accent1", 40); break;
    }
    char t[300], s[300];
    const char *al = k == 3 ? "ctr" : "l";
#define LV(b, al, sz, bo, clr) snprintf(b, sizeof b, "<a:lvl1pPr marL=\"0\" indent=\"0\" algn=\"%s\"><a:buNone/><a:defRPr sz=\"%d\" b=\"%d\"><a:solidFill><a:schemeClr val=\"%s\"/></a:solidFill></a:defRPr></a:lvl1pPr>", al, sz, bo, clr)
    switch (n) {
    case 0:
        LV(t, al, 5400, bold, tc); LV(s, al, 2400, 0, sc);
        place(o, "Title 1", "ctrTitle", 0, k == 3 ? 120 : 88, 150, k == 3 ? 1040 : 900, 220, " anchor=\"b\"><a:normAutofit/>", t, "Click to add a title");
        place(o, "Subtitle 2", "subTitle", 1, k == 3 ? 120 : 88, 386, k == 3 ? 1040 : 900, 110, "><a:normAutofit/>", s, "Click to add a subtitle");
        break;
    case 1: place(o, "Title 1", "title", 0, 0, 0, 0, 0, ">", "", "Click to add a title"); place(o, "Content Placeholder 2", "", 1, 0, 0, 0, 0, ">", "", "Click to add text"); break;
    case 2:
        LV(t, al, 4800, bold, tc); LV(s, al, 2400, 0, sc);
        place(o, "Title 1", "title", 0, 88, 210, 1000, 180, " anchor=\"b\"><a:normAutofit/>", t, "Click to add a title");
        place(o, "Text Placeholder 2", "body", 1, 88, 404, 1000, 110, "><a:normAutofit/>", s, "Click to add text");
        break;
    case 3:
        place(o, "Title 1", "title", 0, 0, 0, 0, 0, ">", "", "Click to add a title");
        place(o, "Content Placeholder 2", "", 1, 88, 178, 540, 464, "><a:normAutofit/>", "", "Click to add text"); place(o, "Content Placeholder 3", "", 2, 652, 178, 540, 464, "><a:normAutofit/>", "", "Click to add text");
        break;
    case 4:
        LV(s, "l", 2400, 1, "accent1");
        place(o, "Title 1", "title", 0, 0, 0, 0, 0, ">", "", "Click to add a title");
        place(o, "Text Placeholder 2", "body", 1, 88, 174, 540, 60, " anchor=\"b\"><a:normAutofit/>", s, "Click to add text"); place(o, "Content Placeholder 3", "", 2, 88, 240, 540, 402, "><a:normAutofit/>", "", "Click to add text");
        place(o, "Text Placeholder 4", "body", 3, 652, 174, 540, 60, " anchor=\"b\"><a:normAutofit/>", s, "Click to add text"); place(o, "Content Placeholder 5", "", 4, 652, 240, 540, 402, "><a:normAutofit/>", "", "Click to add text");
        break;
    case 5: place(o, "Title 1", "title", 0, 0, 0, 0, 0, ">", "", "Click to add a title"); break;
    case 6:
        LV(s, "l", 2000, 0, "tx1");
        place(o, "Title 1", "title", 0, 0, 0, 0, 0, ">", "", "Click to add a title");
        place(o, "Picture Placeholder 2", "pic", 1, 88, 178, 660, 464, ">", "<a:lvl1pPr marL=\"0\" indent=\"0\" algn=\"ctr\"><a:buNone/><a:defRPr sz=\"2000\"/></a:lvl1pPr>", "Click to add a picture"); place(o, "Text Placeholder 3", "body", 2, 780, 178, 412, 464, "><a:normAutofit/>", s, "Click to add text");
        break;
    case 7:
        LV(t, "ctr", 6000, 1, tc);
        place(o, "Title 1", "title", 0, 100, 140, 1080, 440, " anchor=\"ctr\"><a:normAutofit/>", t, "One big sentence");
        break;
    }
    footers(o, 1);
    sb_puts(o, "</p:spTree></p:cSld><p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr></p:sldLayout>");
}
void design_parts(zip_t *z, int design, int w, int h, int fresh)
{
    const design_t *d = &DESIGN[design >= 0 && design < NDESIGN ? design : 0];
    sb_t o = { 0 };
    char n[80];
    g_w = w; g_h = h;
    theme(&o, d); put(z, "ppt/theme/theme1.xml", &o);
    master(&o, d); put(z, "ppt/slideMasters/slideMaster1.xml", &o);
    for (int i = 0; i < NLAY; i++) { layout(&o, d, i); snprintf(n, sizeof n, "ppt/slideLayouts/slideLayout%d.xml", i + 1); put(z, n, &o); }
    if (!fresh) { sb_free(&o); return; }
    sb_puts(&o, XML "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">");
    for (int i = 0; i < NLAY; i++) sb_printf(&o, "<Relationship Id=\"rId%d\" Type=\"" REL "slideLayout\" Target=\"../slideLayouts/slideLayout%d.xml\"/>", i + 1, i + 1);
    sb_printf(&o, "<Relationship Id=\"rId%d\" Type=\"" REL "theme\" Target=\"../theme/theme1.xml\"/></Relationships>", NLAY + 1);
    put(z, "ppt/slideMasters/_rels/slideMaster1.xml.rels", &o);
    for (int i = 0; i < NLAY; i++) {
        sb_puts(&o, XML "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"" REL "slideMaster\" Target=\"../slideMasters/slideMaster1.xml\"/></Relationships>");
        snprintf(n, sizeof n, "ppt/slideLayouts/_rels/slideLayout%d.xml.rels", i + 1); put(z, n, &o);
    }
    sb_puts(&o, XML "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/><Default Extension=\"xml\" ContentType=\"application/xml\"/>"
                "<Override PartName=\"/ppt/presentation.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.presentation.main+xml\"/>"
                "<Override PartName=\"/ppt/slideMasters/slideMaster1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.slideMaster+xml\"/>"
                "<Override PartName=\"/ppt/theme/theme1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.theme+xml\"/>"
                "<Override PartName=\"/ppt/tableStyles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.tableStyles+xml\"/>"
                "<Override PartName=\"/docProps/core.xml\" ContentType=\"application/vnd.openxmlformats-package.core-properties+xml\"/><Override PartName=\"/docProps/app.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.extended-properties+xml\"/>");
    for (int i = 0; i < NLAY; i++) sb_printf(&o, "<Override PartName=\"/ppt/slideLayouts/slideLayout%d.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.slideLayout+xml\"/>", i + 1);
    sb_puts(&o, "</Types>"); put(z, "[Content_Types].xml", &o);
    sb_puts(&o, XML "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"" REL "officeDocument\" Target=\"ppt/presentation.xml\"/>"
                "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties\" Target=\"docProps/core.xml\"/><Relationship Id=\"rId3\" Type=\"" REL "extended-properties\" Target=\"docProps/app.xml\"/></Relationships>");
    put(z, "_rels/.rels", &o);
    hv_date t = hv_now();
    sb_printf(&o, XML "<cp:coreProperties xmlns:cp=\"http://schemas.openxmlformats.org/package/2006/metadata/core-properties\" xmlns:dc=\"http://purl.org/dc/elements/1.1/\" xmlns:dcterms=\"http://purl.org/dc/terms/\" xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\">"
                  "<dcterms:created xsi:type=\"dcterms:W3CDTF\">%04d-%02d-%02dT%02d:%02d:%02dZ</dcterms:created></cp:coreProperties>", t.year, t.month, t.day, t.hour, t.minute, t.second);
    put(z, "docProps/core.xml", &o);
    sb_puts(&o, XML "<Properties xmlns=\"http://schemas.openxmlformats.org/officeDocument/2006/extended-properties\"><Application>HavenDOS Slides</Application></Properties>"); put(z, "docProps/app.xml", &o);
    sb_puts(&o, XML "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"" REL "slideMaster\" Target=\"slideMasters/slideMaster1.xml\"/><Relationship Id=\"rId2\" Type=\"" REL "theme\" Target=\"theme/theme1.xml\"/><Relationship Id=\"rId3\" Type=\"" REL "tableStyles\" Target=\"tableStyles.xml\"/></Relationships>");
    put(z, "ppt/_rels/presentation.xml.rels", &o);
    sb_puts(&o, XML "<a:tblStyleLst xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" def=\"{5C22544A-7EE6-4342-B048-85BDC9FD1C3A}\"/>"); put(z, "ppt/tableStyles.xml", &o);
    sb_printf(&o, XML "<p:presentation " NS " saveSubsetFonts=\"1\"><p:sldMasterIdLst><p:sldMasterId id=\"2147483648\" r:id=\"rId1\"/></p:sldMasterIdLst><p:sldIdLst/><p:sldSz cx=\"%d\" cy=\"%d\"%s/><p:notesSz cx=\"6858000\" cy=\"9144000\"/><p:defaultTextStyle><a:defPPr><a:defRPr lang=\"en-US\"/></a:defPPr>",
              w, h, w == 9144000 ? " type=\"screen4x3\"" : "");
    for (int i = 0; i < 9; i++) sb_printf(&o, "<a:lvl%dpPr marL=\"%d\" algn=\"l\" defTabSz=\"914400\" rtl=\"0\" eaLnBrk=\"1\" latinLnBrk=\"0\" hangingPunct=\"1\"><a:defRPr sz=\"1800\" kern=\"1200\"><a:solidFill><a:schemeClr val=\"tx1\"/></a:solidFill><a:latin typeface=\"+mn-lt\"/><a:ea typeface=\"+mn-ea\"/><a:cs typeface=\"+mn-cs\"/></a:defRPr></a:lvl%dpPr>", i + 1, 457200 * i, i + 1);
    sb_puts(&o, "</p:defaultTextStyle></p:presentation>");
    put(z, "ppt/presentation.xml", &o);
    sb_free(&o);
}
/* another design. Our own decks get its master and layouts; a deck from
   elsewhere keeps its own and gets the colours and the fonts. -1: its own again */
void deck_design(deck_t *d, int k)
{
    size_t n;
    if (k == d->design) return;
    char *app = zip_get(&d->z, "docProps/app.xml", &n);
    int ours = app && strstr(app, "<Application>HavenDOS Slides</Application>") && d->nl == NLAY && !d->theme0.n;
    free(app);
    if (ours && k >= 0) design_parts(&d->z, k, d->w, d->h, 0);
    else if (d->nt) {
        const char *part = d->t[0].part;
        if (!d->theme0.n) { char *t = zip_get(&d->z, part, &n); if (t) d->theme0 = dk_raw(d, t, n); free(t); }
        if (k < 0) zip_put(&d->z, part, d->theme0.s, (size_t)d->theme0.n);
        else {
            sb_t a = { 0 }, o = { 0 };
            const char *s = d->theme0.s;
            theme(&a, &DESIGN[k]);
            static const char *const tag[2][2] = { { "<a:clrScheme", "</a:clrScheme>" }, { "<a:fontScheme", "</a:fontScheme>" } };
            for (int i = 0; i < 2; i++) {
                const char *b = strstr(s, tag[i][0]), *e = b ? strstr(b, tag[i][1]) : 0, *nb = strstr(a.p, tag[i][0]), *ne = nb ? strstr(nb, tag[i][1]) : 0;
                if (!e || !ne) continue;
                sb_add(&o, s, (size_t)(b - s)); sb_add(&o, nb, (size_t)(ne - nb) + strlen(tag[i][1])); s = e + strlen(tag[i][1]);
            }
            sb_puts(&o, s);
            zip_put(&d->z, part, o.p, o.n);
            sb_free(&a); sb_free(&o);
        }
    }
    masters_load(d);
    d->design = k;
    for (int i = 0; i < d->n; i++) d->s[i]->rev = next_rev();
}

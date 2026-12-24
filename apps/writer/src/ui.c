/* ui.c -- see ui.h */
#include "ui.h"
#include "buf.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

hv_input U;
hv_theme T;
view_t   V;
int      ui_sc = 100;
const char *ui_hint;
int      ui_closed;

int ui_frame(int ms)
{
    int r = hv_frame_ms(&U, ms);
    if (!r) return 0;
    T = hv_get_theme();
    ui_sc = T.size * 100 / 14;
    if (ui_sc < 80) ui_sc = 80;
    V.px = hv_canvas(&V.w, &V.h);
    V.x0 = V.y0 = 0; V.x1 = V.w; V.y1 = V.h;
    ui_hint = 0;
    return 1;
}
int ui_over(int x, int y, int w, int h) { return U.inside && U.mx >= x && U.my >= y && U.mx < x + w && U.my < y + h; }
int ui_hit(int x, int y, int w, int h) { return U.pressed && ui_over(x, y, w, h); }

/* ── icons, drawn on a field of 20 by 20 ── */
void ui_icon(int k, int X, int Y, int s, uint32_t fg, uint32_t extra)
{
    double z = s / 20.0, t = 1.5 * z;
#define L(a, b, c, d) v_line(&V, X + (a) * z, Y + (b) * z, X + (c) * z, Y + (d) * z, t, fg)
#define LC(a, b, c, d, col, th) v_line(&V, X + (a) * z, Y + (b) * z, X + (c) * z, Y + (d) * z, (th) * z, col)
#define BOX(a, b, w, h, c) v_fill(&V, (int)(X + (a) * z + .5), (int)(Y + (b) * z + .5), (int)((w) * z + .5), (int)((h) * z + .5), c)
#define CH(ch, face, em, a, b, c) font_draw(&V, face, ch, (int)((em) * z * 64), (int)((X + (a) * z) * 64), (int)((Y + (b) * z) * 64), c)
    switch (k) {
    case IC_UNDO: case IC_REDO: {
        double m = k == IC_REDO ? -1 : 1, c = 10;
#define M(v) (c + ((v) - c) * m)
        L(M(4), 8, M(12), 8); L(M(4), 8, M(7.5), 4.5); L(M(4), 8, M(7.5), 11.5);
        double px = 12, py = 8;
        for (int i = 1; i <= 8; i++) { double a = -1.5708 + i * 3.1416 / 8, x = 12 + 3.6 * cos(a), y = 11.6 + 3.6 * sin(a); L(M(px), py, M(x), y); px = x; py = y; }
        L(M(12), 15.2, M(8.5), 15.2);
        break; }
    case IC_BOLD: CH('B', font_face(F_SANS, 1, 0), 16, 4.4, 15.6, fg); break;
    case IC_ITALIC: CH('I', font_face(F_SERIF, 1, 1), 17, 6.6, 15.6, fg); break;
    case IC_UNDER: CH('U', font_face(F_SANS, 0, 0), 14, 5, 13.6, fg); LC(4.5, 16.6, 15.5, 16.6, fg, 1.4); break;
    case IC_STRIKE: CH('S', font_face(F_SANS, 0, 0), 15, 5, 15.4, fg); LC(3.5, 10.2, 16.5, 10.2, fg, 1.4); break;
    case IC_COLOR: CH('A', font_face(F_SANS, 0, 0), 14, 5.3, 12.8, fg); BOX(3.5, 15, 13, 3, extra); break;
    case IC_MARK: LC(6, 12, 13, 4, fg, 3.4); LC(5, 13.2, 7.2, 14, fg, 1.6); BOX(3.5, 15.6, 13, 3, extra); break;
    case IC_FILL: L(5, 8, 10, 3.5); L(10, 3.5, 15, 8.5); L(15, 8.5, 9.5, 13); L(9.5, 13, 5, 8); L(5, 8, 15, 8.5); LC(16.6, 10.5, 16.6, 12.2, fg, 1.8); BOX(3.5, 15.6, 13, 3, extra); break;
    case IC_LEFT: L(3.5, 5, 16.5, 5); L(3.5, 8.4, 12, 8.4); L(3.5, 11.8, 16.5, 11.8); L(3.5, 15.2, 10, 15.2); break;
    case IC_CENTER: L(3.5, 5, 16.5, 5); L(6, 8.4, 14, 8.4); L(3.5, 11.8, 16.5, 11.8); L(7, 15.2, 13, 15.2); break;
    case IC_RIGHT: L(3.5, 5, 16.5, 5); L(8, 8.4, 16.5, 8.4); L(3.5, 11.8, 16.5, 11.8); L(10, 15.2, 16.5, 15.2); break;
    case IC_JUSTIFY: for (int i = 0; i < 4; i++) L(3.5, 5 + 3.4 * i, 16.5, 5 + 3.4 * i); break;
    case IC_BULLETS: for (int i = 0; i < 3; i++) { v_disc(&V, X + 4.4 * z, Y + (5 + 5 * i) * z, 1.5 * z, extra); L(8, 5 + 5 * i, 16.5, 5 + 5 * i); } break;
    case IC_NUMBERS: for (int i = 0; i < 3; i++) { CH((uint32_t)('1' + i), font_face(F_SANS, 1, 0), 6.6, 2.6, 7.2 + 5 * i, extra); L(8, 5 + 5 * i, 16.5, 5 + 5 * i); } break;
    case IC_INDENT: case IC_OUTDENT: {
        double a = k == IC_INDENT ? 3.4 : 6.4, b = k == IC_INDENT ? 6.4 : 3.4;
        L(3.5, 4.4, 16.5, 4.4); L(9, 8.2, 16.5, 8.2); L(9, 12, 16.5, 12); L(3.5, 15.8, 16.5, 15.8);
        LC(a, 7.4, b, 10.1, extra, 1.6); LC(b, 10.1, a, 12.8, extra, 1.6);
        break; }
    case IC_SPACING: L(9, 5, 16.5, 5); L(9, 10, 16.5, 10); L(9, 15, 16.5, 15); LC(5, 4.4, 5, 15.6, extra, 1.5); LC(5, 4.4, 3, 6.8, extra, 1.5); LC(5, 4.4, 7, 6.8, extra, 1.5); LC(5, 15.6, 3, 13.2, extra, 1.5); LC(5, 15.6, 7, 13.2, extra, 1.5); break;
    case IC_PICTURE: L(3.5, 4.5, 16.5, 4.5); L(16.5, 4.5, 16.5, 15.5); L(16.5, 15.5, 3.5, 15.5); L(3.5, 15.5, 3.5, 4.5); LC(5, 13.6, 8.4, 9.4, extra, 1.6); LC(8.4, 9.4, 11, 12.4, extra, 1.6); LC(11, 12.4, 12.8, 10.8, extra, 1.6); LC(12.8, 10.8, 15, 13.6, extra, 1.6); v_disc(&V, X + 12.6 * z, Y + 7.6 * z, 1.3 * z, extra); break;
    case IC_TABLE: case IC_BORDER: BOX(4, 4.4, 12.5, 3.4, k == IC_TABLE ? extra : 0); /* fall through */
    case IC_MERGE:
        if (k == IC_BORDER) BOX(4, 4.4, 12.5, 3.4, T.panel);
        L(3.5, 4, 16.5, 4); L(16.5, 4, 16.5, 16); L(16.5, 16, 3.5, 16); L(3.5, 16, 3.5, 4); L(3.5, 8, 16.5, 8); L(3.5, 12, 16.5, 12);
        if (k != IC_MERGE) L(10, 4, 10, 16); else { L(10, 4, 10, 8); L(10, 12, 10, 16); LC(6, 10, 14, 10, extra, 1.5); }
        break;
    case IC_SAVE: L(3.5, 3.5, 14, 3.5); L(14, 3.5, 16.5, 6); L(16.5, 6, 16.5, 16.5); L(16.5, 16.5, 3.5, 16.5); L(3.5, 16.5, 3.5, 3.5); LC(7, 5.8, 12.6, 5.8, extra, 3); BOX(6.4, 11, 7.4, 5, extra); break;
    case IC_FIND: for (int i = 0; i < 12; i++) { double a = i * .5236, b = a + .5236; L(8.6 + 4.6 * cos(a), 8.6 + 4.6 * sin(a), 8.6 + 4.6 * cos(b), 8.6 + 4.6 * sin(b)); } LC(12.2, 12.2, 16.4, 16.4, fg, 2.2); break;
    case IC_SUM: CH(0x3A3, font_face(F_SANS, 1, 0), 16, 4.8, 15.6, fg); break;
    case IC_EURO: CH(0x20AC, font_face(F_SANS, 0, 0), 16, 5.4, 15.6, fg); break;
    case IC_PERCENT: CH('%', font_face(F_SANS, 0, 0), 14.5, 3.6, 15, fg); break;
    case IC_DEC_MORE: case IC_DEC_LESS: {
        int f = font_face(F_SANS, 1, 0);
        CH(',', f, 9, 2.4, 9.4, fg); CH('0', f, 9, 5.4, 9.4, fg); if (k == IC_DEC_MORE) CH('0', f, 9, 10.6, 9.4, fg);
        double a = k == IC_DEC_MORE ? 5 : 15, b = k == IC_DEC_MORE ? 15 : 5, q = k == IC_DEC_MORE ? 12.4 : 7.6;
        LC(a, 14.6, b, 14.6, extra, 1.5); LC(b, 14.6, q, 12.2, extra, 1.5); LC(b, 14.6, q, 17, extra, 1.5);
        break; }
    case IC_SORT: CH('A', font_face(F_SANS, 1, 0), 9, 2.6, 9, fg); CH('Z', font_face(F_SANS, 1, 0), 9, 3, 17.4, fg); LC(13.6, 4, 13.6, 16, extra, 1.6); LC(13.6, 16, 10.8, 13, extra, 1.6); LC(13.6, 16, 16.4, 13, extra, 1.6); break;
    case IC_WRAP: L(3.5, 5, 16.5, 5); L(3.5, 10, 13.5, 10); LC(13.5, 10, 15.6, 11, extra, 1.5); LC(15.6, 11, 15.6, 13.4, extra, 1.5); LC(15.6, 13.4, 13.5, 14.6, extra, 1.5); LC(13.5, 14.6, 9, 14.6, extra, 1.5); LC(9, 14.6, 11, 12.6, extra, 1.5); LC(9, 14.6, 11, 16.6, extra, 1.5); L(3.5, 15, 6, 15); break;
    case IC_CLOSE: L(5.5, 5.5, 14.5, 14.5); L(14.5, 5.5, 5.5, 14.5); break;
    case IC_UP: L(5, 12.5, 10, 7.5); L(10, 7.5, 15, 12.5); break;
    case IC_DOWN: L(5, 7.5, 10, 12.5); L(10, 12.5, 15, 7.5); break;
    case IC_NEWSLIDE: L(3.5, 5, 13, 5); L(3.5, 5, 3.5, 15.5); L(3.5, 15.5, 16.5, 15.5); L(16.5, 15.5, 16.5, 9.5); LC(15.6, 2.4, 15.6, 7.6, extra, 1.7); LC(13, 5, 18.2, 5, extra, 1.7); break;
    case IC_LAYOUT: L(3.5, 4.5, 16.5, 4.5); L(16.5, 4.5, 16.5, 15.5); L(16.5, 15.5, 3.5, 15.5); L(3.5, 15.5, 3.5, 4.5); BOX(5.4, 6.4, 9.2, 2, extra); BOX(5.4, 10, 4, 3.8, extra); BOX(10.6, 10, 4, 3.8, extra); break;
    case IC_DESIGN: for (int i = 0; i < 14; i++) { double a = i * .4488, b = a + .4488; L(10 + 7 * cos(a), 10 + 6.4 * sin(a), 10 + 7 * cos(b), 10 + 6.4 * sin(b)); } v_disc(&V, X + 6.4 * z, Y + 9 * z, 1.5 * z, 0xE0457B); v_disc(&V, X + 9.6 * z, Y + 6.6 * z, 1.5 * z, 0xF2B134); v_disc(&V, X + 13.2 * z, Y + 8.6 * z, 1.5 * z, 0x19A979); v_disc(&V, X + 10 * z, Y + 13 * z, 1.5 * z, extra); break;
    case IC_TEXTBOX: L(3.5, 4, 16.5, 4); L(16.5, 4, 16.5, 16); L(16.5, 16, 3.5, 16); L(3.5, 16, 3.5, 4); LC(6.8, 7.4, 13.2, 7.4, extra, 1.7); LC(10, 7.4, 10, 13.4, extra, 1.7); break;
    case IC_SHAPES: L(3.5, 3.5, 10.5, 3.5); L(10.5, 3.5, 10.5, 10.5); L(10.5, 10.5, 3.5, 10.5); L(3.5, 10.5, 3.5, 3.5); v_disc(&V, X + 12.6 * z, Y + 12.6 * z, 4.4 * z, extra); break;
    case IC_PEN: L(4.5, 12.5, 13, 4); L(13, 4, 15.6, 6.6); L(15.6, 6.6, 7.2, 15); L(7.2, 15, 4, 15.8); L(4, 15.8, 4.5, 12.5); BOX(9, 15.6, 8, 2.6, extra); break;
    case IC_PLAY: for (int i = 0; i < 12; i++) { double h = 5.6 * (1 - i / 12.0); LC(6.5 + i * .8, 10 - h, 6.5 + i * .8, 10 + h, fg, 1.1); } break;
    case IC_PLUS: L(10, 4.5, 10, 15.5); L(4.5, 10, 15.5, 10); break;
    }
}
int ui_tool(int *x, int y, int icon, int on, uint32_t extra, const char *hint)
{
    int s = SZ(30), X = *x, over = ui_over(X, y, s, s);
    *x += s + SZ(2);
    if (on || over) hv_round(X, y, s, s, SZ(6), on ? T.sel : T.raised);
    if (over && hint) ui_hint = hint;
    int i = SZ(20), o = (s - i) / 2;
    ui_icon(icon, X + o, y + o, i, on ? T.sel_text : T.text, extra);
    return ui_hit(X, y, s, s);
}
int ui_drop(int *x, int y, int w, const char *text, const char *hint)
{
    int X = *x, h = SZ(30), over = ui_over(X, y, w, h);
    *x += w + SZ(4);
    hv_round(X, y, w, h, SZ(6), over ? T.accent : T.border);
    hv_round(X + 1, y + 1, w - 2, h - 2, SZ(6) - 1, T.field);
    hv_text_max(X + SZ(8), y + (h - hv_text_h(0)) / 2, text, 0, 0, T.text, T.field, w - SZ(26));
    ui_icon(IC_DOWN, X + w - SZ(18), y + (h - SZ(14)) / 2, SZ(14), T.muted, 0);
    if (over && hint) ui_hint = hint;
    return ui_hit(X, y, w, h);
}
int ui_word(int *x, int y, const char *t)
{
    int w = hv_text_w(t, 0, 0) + SZ(18), h = SZ(28), X = *x, over = ui_over(X, y, w, h);
    *x += w;
    if (over) hv_round(X, y, w, h, SZ(6), T.raised);
    hv_text(X + SZ(9), y + (h - hv_text_h(0)) / 2, t, 0, 0, T.text, over ? T.raised : T.panel);
    return ui_hit(X, y, w, h);
}
void ui_sep(int *x, int y) { hv_fill(*x + SZ(4), y + SZ(6), 1, SZ(18), T.border); *x += SZ(9); }

int ui_scroll(int x, int y, int len, int64_t total, int64_t page, int64_t *at, int across, int *drag)
{
    int w = SZ(12), was = (int)*at;
    static int grab;
    if (across) hv_fill(x, y, len, w, T.bg); else hv_fill(x, y, w, len, T.bg);
    if (total <= page || len < 40) { *drag = 0; return 0; }
    int64_t max = total - page;
    int th = (int)(len * page / total);
    if (th < SZ(28)) th = SZ(28);
    int pos = (int)((len - th) * *at / max), m = across ? U.mx - x : U.my - y;
    if (pos > len - th) pos = len - th;
    if (across ? ui_hit(x, y, len, w) : ui_hit(x, y, w, len)) { *drag = 1; grab = m >= pos && m < pos + th ? m - pos : th / 2; }
    if (!U.down) *drag = 0;
    if (*drag) {
        int p = m - grab;
        p = p < 0 ? 0 : p > len - th ? len - th : p;
        *at = max * p / (len - th);
        pos = p;
    }
    uint32_t c = *drag ? T.accent : T.muted;
    if (across) hv_round(x + pos + 2, y + SZ(3), th - 4, w - SZ(6), SZ(3), c); else hv_round(x + SZ(3), y + pos + 2, w - SZ(6), th - 4, SZ(3), c);
    return was != (int)*at;
}

/* ── small windows over the window ── */
static uint32_t *g_under;
static int       g_uw, g_uh;
static int over_begin(void)
{
    g_uw = V.w; g_uh = V.h;
    if (!(g_under = malloc((size_t)(V.w * V.h) * 4))) return 0;
    memcpy(g_under, V.px, (size_t)(V.w * V.h) * 4);
    return 1;
}
static int over_frame(void)                       /* what is under it again; 0: closed, or another size */
{
    if (!ui_frame(400)) { ui_closed = 1; return 0; }
    if (V.w != g_uw || V.h != g_uh) return 0;
    memcpy(V.px, g_under, (size_t)(V.w * V.h) * 4);
    return 1;
}
static void over_end(void) { free(g_under); g_under = 0; U.pressed = U.released = 0; U.key = -1; }
static void panel(int x, int y, int w, int h)
{
    for (int s = 8; s; s--) for (int k = 0; k < 2; k++) { int a = (9 - s) * 3;
        for (int i = -s; i < w + s; i++) v_blend(&V, x + i, k ? y + h + s : y - s, 0, a);
        for (int i = -s; i < h + s; i++) v_blend(&V, k ? x + w + s : x - s, y + i, 0, a); }
    hv_round(x, y, w, h, SZ(9), T.border);
    hv_round(x + 1, y + 1, w - 2, h - 2, SZ(9) - 1, T.panel);
}
static void inside(int *x, int *y, int w, int h)
{
    if (*x + w > V.w - 8) *x = V.w - 8 - w;
    if (*y + h > V.h - 8) *y = V.h - 8 - h;
    if (*x < 4) *x = 4;
    if (*y < 4) *y = 4;
}
const uint32_t *ui_theme;
int ui_colors(int x, int y, const char *none, uint32_t *c)
{
    static const uint32_t pal[6][10] = {
        { 0x000000, 0x434343, 0x666666, 0x999999, 0xB7B7B7, 0xCCCCCC, 0xD9D9D9, 0xEFEFEF, 0xF6F6F6, 0xFFFFFF },
        { 0x980000, 0xE02020, 0xFF9900, 0xFFE600, 0x2FB344, 0x00B8B8, 0x3B82F6, 0x1D4ED8, 0x8B3FE0, 0xE0409F },
        { 0xF2C6C6, 0xFAD4D4, 0xFDE6C4, 0xFFF6C2, 0xD3EFD8, 0xCDEFEF, 0xD6E6FD, 0xCFDCF8, 0xE5D5F8, 0xF9D3E7 },
        { 0xE0A0A0, 0xF2A3A3, 0xFBCB88, 0xFFEE8A, 0xA5DCB0, 0x99DEDE, 0xA9CBFB, 0x9BB6F0, 0xC9A6F0, 0xF2A3CC },
        { 0x7A0000, 0xB01515, 0xC26A00, 0xB89B00, 0x1E7A30, 0x007D7D, 0x1F5FCC, 0x1E3A8A, 0x5E21A6, 0xA8236F },
        { 0x4C0000, 0x6E0D0D, 0x7A4300, 0x6E5D00, 0x124D1E, 0x004F4F, 0x123B80, 0x101F4D, 0x3B1269, 0x691545 } };
    int s = SZ(22), g = SZ(4), w = 10 * (s + g) + SZ(20), own = ui_theme ? s + g + SZ(8) : 0, h = 6 * (s + g) + SZ(20) + SZ(34) + own, r = 0;
    inside(&x, &y, w, h);
    if (!over_begin()) return 0;
    for (int first = 1; over_frame() && !r; first = 0) {
        panel(x, y, w, h);
        int X = x + SZ(12), Y = y + SZ(10), over = ui_over(X, Y, w - SZ(24), SZ(28));
        if (over) hv_round(X, Y, w - SZ(24), SZ(28), SZ(6), T.raised);
        hv_text(X + SZ(8), Y + (SZ(28) - hv_text_h(0)) / 2, none, 0, 0, T.text, over ? T.raised : T.panel);
        if (!first && over && U.pressed) r = 2;
        for (int i = 0; i < 10 && ui_theme; i++) {
            int cx = X + i * (s + g), cy = Y + SZ(34), o = ui_over(cx, cy, s, s);
            hv_round(cx - (o ? 2 : 0), cy - (o ? 2 : 0), s + (o ? 4 : 0), s + (o ? 4 : 0), SZ(5), o ? T.accent : T.border);
            hv_round(cx + 1, cy + 1, s - 2, s - 2, SZ(4), ui_theme[i]);
            if (o && U.pressed) { *c = (uint32_t)i; r = 3; }
        }
        for (int j = 0; j < 6; j++) for (int i = 0; i < 10; i++) {
            int cx = X + i * (s + g), cy = Y + SZ(34) + own + j * (s + g), o = ui_over(cx, cy, s, s);
            hv_round(cx - (o ? 2 : 0), cy - (o ? 2 : 0), s + (o ? 4 : 0), s + (o ? 4 : 0), SZ(5), o ? T.accent : T.border);
            hv_round(cx + 1, cy + 1, s - 2, s - 2, SZ(4), pal[j][i]);
            if (o && U.pressed) { *c = pal[j][i]; r = 1; }
        }
        if (U.key == 27 || (U.pressed && !ui_over(x, y, w, h))) break;
    }
    over_end();
    return r;
}
int ui_pick(int x, int y, int n, int cols, int cw, int ch, const char *const *name, int cur, ui_cell_t draw, void *u)
{
    int g = SZ(10), nh = name ? hv_text_h(0) + SZ(4) : 0, step = ch + nh + g, rows = (n + cols - 1) / cols, w = cols * (cw + g) + g, h = rows * step + g, all = h, r = -1, top = 0;
    if (h > V.h - 16) h = V.h - 16;
    inside(&x, &y, w, h);
    if (!over_begin()) return -1;
    while (over_frame() && r < 0) {
        if (U.wheel) top -= U.wheel * step / 2;
        if (U.key == HV_KEY_DOWN || U.key == HV_KEY_PGDN) top += step;
        if (U.key == HV_KEY_UP || U.key == HV_KEY_PGUP) top -= step;
        if (top > all - h) top = all - h;
        if (top < 0) top = 0;
        panel(x, y, w, h);
        view_t keep = V;
        V.y0 = y + 2; V.y1 = y + h - 2;
        for (int i = 0; i < n; i++) {
            int cx = x + g + i % cols * (cw + g), cy = y + g + i / cols * step - top, o = ui_over(cx, cy, cw, ch + nh) && ui_over(x, y, w, h), e = SZ(3);
            if (cy + ch + nh < y || cy > y + h) continue;
            if (o || i == cur) v_fill(&V, cx - e, cy - e, cw + 2 * e, ch + 2 * e, o ? T.accent : T.border);
            draw(u, i, cx, cy, cw, ch);
            if (name && cy + ch >= y && cy + ch + nh <= y + h) { int t = hv_text_w(name[i], 0, 0); if (t > cw) hv_text_max(cx, cy + ch + SZ(3), name[i], 0, 0, T.text, T.panel, cw); else hv_text(cx + (cw - t) / 2, cy + ch + SZ(3), name[i], 0, 0, T.text, T.panel); }
            if (o && U.pressed) r = i;
        }
        V = keep;
        if (U.key == 27 || (U.pressed && !ui_over(x, y, w, h))) break;
    }
    over_end();
    return r;
}
uint32_t ui_symbol(int x, int y)
{
    static const uint16_t sy[] = { 0xE9, 0xE8, 0xEB, 0xEA, 0xEF, 0xED, 0xF6, 0xF3, 0xFC, 0xFA, 0xE1, 0xE0, 0xE2, 0xE4, 0xE7, 0xF1, 0xEE, 0xF4, 0xFB, 0xF9, 0xC9, 0xCB, 0xCF, 0xD6, 0xDC, 0xDF, 0xE6, 0xF8, 0xE5, 0x133,
        0x20AC, 0xA3, 0xA7, 0xA9, 0xAE, 0x2122, 0xB0, 0xB1, 0xD7, 0xF7, 0xB2, 0xB3, 0xBD, 0xBC, 0xBE, 0x3BC, 0x3C0, 0x3A9, 0x3B1, 0x3B2, 0x394, 0x3A3, 0x221A, 0x221E, 0x2248, 0x2260, 0x2264, 0x2265, 0x2192, 0x2190,
        0x2191, 0x2193, 0x2013, 0x2014, 0x2026, 0x2022, 0x2018, 0x2019, 0x201C, 0x201D, 0x201E, 0xAB, 0xBB, 0xBF, 0xA1, 0xB6, 0x2020, 0x2030, 0xB7, 0xAC };
    int n = (int)(sizeof sy / sizeof sy[0]), s = SZ(32), w = 10 * s + SZ(20), h = (n + 9) / 10 * s + SZ(20);
    uint32_t r = 0;
    inside(&x, &y, w, h);
    if (!over_begin()) return 0;
    while (over_frame() && !r) {
        panel(x, y, w, h);
        for (int i = 0; i < n; i++) {
            int cx = x + SZ(10) + i % 10 * s, cy = y + SZ(10) + i / 10 * s, o = ui_over(cx, cy, s, s), em = SZ(19) * 64;
            if (o) hv_round(cx, cy, s, s, SZ(6), T.sel);
            int a = font_adv(0, sy[i]) * em / F_EM;
            font_draw(&V, 0, sy[i], em, cx * 64 + (s * 64 - a) / 2, (cy + s * 7 / 10) * 64, o ? T.sel_text : T.text);
            if (o && U.pressed) r = sy[i];
        }
        if (U.key == 27 || (U.pressed && !ui_over(x, y, w, h))) break;
    }
    over_end();
    return r;
}
int ui_grid(int x, int y, int *cols, int *rows)
{
    int s = SZ(20), g = SZ(4), w = 10 * (s + g) + SZ(20), h = 8 * (s + g) + SZ(48), r = 0;
    inside(&x, &y, w, h);
    if (!over_begin()) return 0;
    *cols = *rows = 0;
    while (over_frame() && !r) {
        panel(x, y, w, h);
        int X = x + SZ(12), Y = y + SZ(12);
        if (ui_over(X, Y, 10 * (s + g), 8 * (s + g))) { *cols = (U.mx - X) / (s + g) + 1; *rows = (U.my - Y) / (s + g) + 1; }
        if (U.key == HV_KEY_RIGHT && *cols < 10) { ++*cols; if (!*rows) *rows = 1; }
        if (U.key == HV_KEY_LEFT && *cols > 1) --*cols;
        if (U.key == HV_KEY_DOWN && *rows < 8) { ++*rows; if (!*cols) *cols = 1; }
        if (U.key == HV_KEY_UP && *rows > 1) --*rows;
        for (int j = 0; j < 8; j++) for (int i = 0; i < 10; i++) {
            int in = i < *cols && j < *rows, cx = X + i * (s + g), cy = Y + j * (s + g);
            hv_round(cx, cy, s, s, SZ(4), in ? T.accent : T.border);
            hv_round(cx + 1, cy + 1, s - 2, s - 2, SZ(3), in ? T.sel : T.field);
        }
        if (*cols) hv_textf(X, Y + 8 * (s + g) + SZ(4), 0, 0, T.text, T.panel, "%d columns, %d rows", *cols, *rows);
        else hv_text(X, Y + 8 * (s + g) + SZ(4), "How big?", 0, 0, T.muted, T.panel);
        if (*cols && *rows && (ui_hit(X, Y, 10 * (s + g), 8 * (s + g)) || U.key == 10)) r = 1;
        if (U.key == 27 || (U.pressed && !ui_over(x, y, w, h))) break;
    }
    over_end();
    return r;
}
int ui_form(const char *title, const char *note, ui_field_t *f, int n, const char *ok)
{
    int lh = hv_text_h(0), fh = lh + SZ(14), rh = fh + SZ(8), lw = 0, r = 0, focus = -1;
    for (int i = 0; i < n; i++) { int t = hv_text_w(f[i].label, 0, 0); if (!f[i].check && t > lw) lw = t; if (f[i].buf && focus < 0) focus = i; }
    int w = lw + SZ(330), h = SZ(20) + hv_text_h(T.size + 3) + SZ(12) + (note ? lh + SZ(10) : 0) + n * rh + SZ(56);
    if (note && hv_text_w(note, 0, 0) + SZ(48) > w) w = hv_text_w(note, 0, 0) + SZ(48);
    if (w > V.w - 16) w = V.w - 16;
    int x = (V.w - w) / 2, y = (V.h - h) / 3;
    if (y < 4) y = 4;
    if (!over_begin()) return 0;
    while (over_frame() && !r) {
        int key = U.key;
        if (key == 9) {                                 /* the next text */
            for (int i = 1; i <= n; i++) { int k = (focus + i) % n; if (f[k].buf) { focus = k; break; } }
            U.key = -1;
        }
        panel(x, y, w, h);
        int Y = y + SZ(18);
        hv_text(x + SZ(22), Y, title, T.size + 3, 1, T.text, T.panel);
        Y += hv_text_h(T.size + 3) + SZ(12);
        if (note) { hv_text_max(x + SZ(22), Y, note, 0, 0, T.muted, T.panel, w - SZ(44)); Y += lh + SZ(10); }
        for (int i = 0; i < n; i++, Y += rh) {
            int fx = x + SZ(34) + lw, fw = w - (fx - x) - SZ(22), fo = focus == i;
            if (f[i].check) {
                int bw = SZ(24), by = Y + (fh - bw) / 2;    /* the words are drawn here: the panel has its own colour */
                if (ui_hit(x + SZ(22) + bw, by, w - SZ(44) - bw, bw)) *f[i].check = !*f[i].check;
                hv_checkbox(x + SZ(22), by, bw, bw, "", f[i].check);
                hv_text(x + SZ(30) + bw, Y + (fh - lh) / 2, f[i].label, 0, 0, T.text, T.panel);
                continue;
            }
            hv_text(x + SZ(22), Y + SZ(7), f[i].label, 0, 0, T.text, T.panel);
            if (f[i].choice) { if (hv_button(fx, Y, fw, fh, f[i].choice[*f[i].sel], 0)) { int c = hv_menu(fx, Y + fh, f[i].choice, f[i].nchoice); if (c >= 0) *f[i].sel = c; } continue; }
            hv_textfield(fx, Y, fw, fh, f[i].buf, f[i].cap, &fo, "");
            if (fo) focus = i; else if (focus == i && U.pressed) focus = -1;
        }
        int bw = hv_text_w(ok, 0, 0) + SZ(40), cw = hv_text_w("Cancel", 0, 0) + SZ(36);
        if (hv_button(x + w - SZ(22) - bw, y + h - fh - SZ(16), bw, fh, ok, 1) || key == 10 || key == 13) r = 1;
        if (hv_button(x + w - SZ(32) - bw - cw, y + h - fh - SZ(16), cw, fh, "Cancel", 0) || key == 27) break;
    }
    over_end();
    return r;
}

int ui_accent(int key, int mods, uint32_t *c)
{
    static int dead;
    static const struct { char d; const char *from; uint16_t to[14]; } t[] = {
        { '\'', "aeiouyAEIOUYcC", { 0xE1, 0xE9, 0xED, 0xF3, 0xFA, 0xFD, 0xC1, 0xC9, 0xCD, 0xD3, 0xDA, 0xDD, 0xE7, 0xC7 } },
        { '`', "aeiouAEIOU", { 0xE0, 0xE8, 0xEC, 0xF2, 0xF9, 0xC0, 0xC8, 0xCC, 0xD2, 0xD9 } },
        { '"', "aeiouyAEIOUsS", { 0xE4, 0xEB, 0xEF, 0xF6, 0xFC, 0xFF, 0xC4, 0xCB, 0xCF, 0xD6, 0xDC, 0xDF, 0xDF } },
        { '^', "aeiouAEIOU", { 0xE2, 0xEA, 0xEE, 0xF4, 0xFB, 0xC2, 0xCA, 0xCE, 0xD4, 0xDB } },
        { '~', "anoANO", { 0xE3, 0xF1, 0xF5, 0xC3, 0xD1, 0xD5 } } };
    *c = 0;
    if (key < 0) return 0;
    if ((mods & HV_MOD_CTRL) && (key == '\'' || key == '`' || key == '"' || key == ':' || key == ';' || key == '^' || key == '~')) { dead = key == ':' || key == ';' ? '"' : key; return 1; }
    if (!dead || key > 255) { dead = 0; return 0; }
    int d = dead;
    dead = 0;
    for (int i = 0; i < 5; i++) if (t[i].d == d) for (int k = 0; t[i].from[k]; k++) if (t[i].from[k] == key) { *c = t[i].to[k]; return 1; }
    return 0;
}

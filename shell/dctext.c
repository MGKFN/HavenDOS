/* shell/dctext.c -- v0.9.20.4: Discord's text. See include/dctext.h.
 *
 * Until now a message was turned into ASCII when it arrived: emoji were
 * dropped, **bold** showed its stars, and what had been changed could not
 * be sent back. Now the message is kept as Discord sent it and laid out
 * when it is drawn.
 *
 * The formatting is Discord's Markdown: **bold**, *italic* (our font has no
 * italic: a lighter grey), __underline__, ~~strike~~, ||spoiler||, `code`,
 * ``` blocks, # headings, -# small, > quotes, - lists, [text](link), links,
 * mentions, <t:..> times and emoji. A star with no partner is a star. */
#include "../include/types.h"
#include "../include/string.h"
#include "../include/wm.h"
#include "../include/png.h"
#include "../include/dctext.h"
#include "../include/emoji_data.h"

extern void *kmalloc(uint32_t size);
extern void  kfree(void *p);

/* ── code points ───────────────────────────────────────────────────── */
int dc_u8(const char *p, uint32_t *cp)
{
    uint8_t c = (uint8_t)*p;
    if (c < 0xC0) { *cp = c; return 1; }
    int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1, n = 1;
    uint32_t v = c & (more == 3 ? 7u : more == 2 ? 15u : 31u);
    while (more-- && ((uint8_t)p[n] & 0xC0) == 0x80) v = v << 6 | ((uint8_t)p[n++] & 63u);
    *cp = v;
    return n;
}
int dc_u8_put(uint32_t cp, char *o)
{
    if (cp < 0x80) { o[0] = (char)cp; return 1; }
    if (cp < 0x800) { o[0] = (char)(0xC0 | cp >> 6); o[1] = (char)(0x80 | (cp & 63)); return 2; }
    if (cp < 0x10000) { o[0] = (char)(0xE0 | cp >> 12); o[1] = (char)(0x80 | (cp >> 6 & 63)); o[2] = (char)(0x80 | (cp & 63)); return 3; }
    o[0] = (char)(0xF0 | (cp >> 18 & 7)); o[1] = (char)(0x80 | (cp >> 12 & 63)); o[2] = (char)(0x80 | (cp >> 6 & 63)); o[3] = (char)(0x80 | (cp & 63));
    return 4;
}
int dc_cp(char *o, int n, int cap, uint32_t cp, int ascii)
{
    const char *rep = 0; char one[2] = { 0, 0 };
    if (cp < 128) { one[0] = (char)cp; rep = one; }
    else if (cp == 0x2018 || cp == 0x2019) rep = "'";
    else if (cp == 0x201C || cp == 0x201D) rep = "\"";
    else if (cp == 0x2013 || cp == 0x2014) rep = "-";
    else if (cp == 0x2026) rep = "...";
    else if (cp == 0x2022) rep = ascii ? "*" : "\xB7";
    else if (cp == 0x2122) rep = "(TM)";
    else if (cp == 0x2190) rep = "<-";
    else if (cp == 0x2192) rep = "->";
    else if (cp == 0x20AC) rep = "EUR";
    else if (cp == 0xA0 || (cp >= 0x2002 && cp <= 0x200A)) rep = " ";
    else if (cp > 0xA0 && cp <= 0xFF && !ascii) { one[0] = (char)cp; rep = one; }
    else if (cp >= 0xC0 && cp <= 0xFF) {
        static const char *lat = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPsaaaaaaaceeeeiiiidnooooo/ouuuuypy";
        one[0] = lat[cp - 0xC0]; rep = one;
    }
    else if (cp < 0xA0 || cp == 0xAD || (cp >= 0x200B && cp <= 0x200F) || cp == 0x2060 || cp == 0xFEFF || (cp >= 0xFE00 && cp <= 0xFE0F) ||
             (cp >= 0x1F000 && cp < 0x20000) || (cp >= 0x2600 && cp < 0x2800)) rep = "";
    else rep = "?";
    while (*rep && n < cap - 1) o[n++] = *rep++;
    return n;
}
uint64_t dc_id(const char *s)
{
    uint64_t v = 0;
    while (*s >= '0' && *s <= '9') v = v * 10u + (uint64_t)(*s++ - '0');
    return v;
}

/* ── time ──────────────────────────────────────────────────────────── */
const char *const dc_months[12] = { "January", "February", "March", "April", "May", "June", "July", "August",
                                    "September", "October", "November", "December" };
const char *const dc_days[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
static int days_from(int y, int m, int d)          /* since 1 January 1970 */
{
    y -= m <= 2;
    int era = y / 400, yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}
uint32_t dc_unix(int y, int mo, int d, int h, int mi, int s)
{
    return (uint32_t)days_from(y, mo, d) * 86400u + (uint32_t)(h * 3600 + mi * 60 + s);
}
void dc_date(uint32_t t, int tz, dc_date_t *o)
{
    t += (uint32_t)(tz * 60);
    int z = (int)(t / 86400u), r = (int)(t % 86400u);
    o->h = r / 3600; o->mi = r / 60 % 60; o->wd = (z + 4) % 7;
    z += 719468;
    int era = z / 146097, doe = z - era * 146097;
    int yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int mp = (5 * doy + 2) / 153;
    o->d = doy - (153 * mp + 2) / 5 + 1; o->mo = mp < 10 ? mp + 3 : mp - 9;
    o->y = yoe + era * 400 + (o->mo <= 2);
}
static int num(const char *s, int n) { int v = 0; while (n--) { if (*s < '0' || *s > '9') return -1; v = v * 10 + (*s++ - '0'); } return v; }
uint32_t dc_iso_unix(const char *s)
{
    if (strlen(s) < 19 || s[4] != '-' || s[7] != '-' || s[10] != 'T') return 0;
    int y = num(s, 4), mo = num(s + 5, 2), d = num(s + 8, 2), h = num(s + 11, 2), mi = num(s + 14, 2), se = num(s + 17, 2);
    if (y < 1970 || mo < 1 || mo > 12 || d < 1 || h < 0 || mi < 0 || se < 0) return 0;
    return dc_unix(y, mo, d, h, mi, se);
}
uint32_t dc_id_unix(uint64_t id) { return (uint32_t)(((id >> 22) + 1420070400000ull) / 1000u); }

/* Discord's order: everyone's, then all my roles' together, then mine */
uint64_t dc_perms(const dc_perm_t *p)
{
    uint64_t v = p->base;
    if (v & DCP_ADMIN) return ~0ull;
    v = (v & ~p->ev_d) | p->ev_a;
    v = (v & ~p->ro_d) | p->ro_a;
    v = (v & ~p->me_d) | p->me_a;
    if (!(v & DCP_VIEW)) return 0;
    return v;
}

/* ── emoji ─────────────────────────────────────────────────────────── */
static uint8_t  *g_tab, *g_pix;
static uint32_t  g_at[EMO_N];
static int       g_emo;                 /* 0 not tried, 1 ready, -1 no memory */
int emo_count(void) { return EMO_N; }
int emo_init(void)
{
    if (g_emo) return g_emo > 0 ? 0 : -1;
    g_emo = -1;
    g_tab = (uint8_t *)kmalloc(EMO_TAB_RAW);
    if (!g_tab) return -1;
    if (png_inflate_zlib(emo_tab_z, sizeof emo_tab_z, g_tab, EMO_TAB_RAW) != EMO_TAB_RAW) return -1;
    uint32_t o = 0;
    for (int i = 0; i < EMO_N; i++) {
        g_at[i] = o;
        o += 1u + 3u * g_tab[o] + 1u;
        while (g_tab[o]) o++;
        o++;
    }
    /* without the pictures they are still found and sent, and show as :name: */
    g_pix = (uint8_t *)kmalloc(EMO_PIX_RAW);
    if (g_pix && png_inflate_zlib(emo_pix_z, sizeof emo_pix_z, g_pix, EMO_PIX_RAW) != EMO_PIX_RAW) { kfree(g_pix); g_pix = 0; }
    g_emo = 1;
    return 0;
}
static uint32_t ecp(int i, int k) { const uint8_t *p = g_tab + g_at[i] + 1 + 3 * k; return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16; }
const char *emo_names(int i) { return emo_init() || i < 0 || i >= EMO_N ? "" : (const char *)g_tab + g_at[i] + 2 + 3 * g_tab[g_at[i]]; }
int emo_cat(int i) { return emo_init() || i < 0 || i >= EMO_N ? 0 : g_tab[g_at[i] + 1 + 3 * g_tab[g_at[i]]]; }
int emo_name(int i, char *o, int cap)
{
    const char *s = emo_names(i); int n = 0;
    while (s[n] && s[n] != ',' && n < cap - 1) { o[n] = s[n]; n++; }
    o[n] = 0;
    return n;
}
int emo_utf8(int i, char *o)
{
    int n = 0;
    if (!emo_init() && i >= 0 && i < EMO_N) for (int k = 0; k < g_tab[g_at[i]]; k++) n += dc_u8_put(ecp(i, k), o + n);
    o[n] = 0;
    return n;
}
/* FE0F ("as a picture") may be there or not, and a skin colour is shown
   as the plain yellow one */
static int skip_cp(uint32_t c) { return c == 0xFE0F || (c >= 0x1F3FB && c <= 0x1F3FF); }
int emo_match(const char *p, int *len)
{
    uint8_t c0 = (uint8_t)p[0];
    if (c0 < 0x80) {
        /* 1 and # are only emoji as keycaps */
        if (!((c0 >= '0' && c0 <= '9') || c0 == '#' || c0 == '*')) return -1;
        const char *q = p + 1;
        if (!memcmp(q, "\xEF\xB8\x8F", 3)) q += 3;
        if (strncmp(q, "\xE2\x83\xA3", 3)) return -1;
    }
    if (!c0 || (c0 >= 0x80 && c0 < 0xE2 && c0 != 0xC2)) return -1;     /* letters: no emoji below U+2000 but (c), (r) */
    if (emo_init()) return -1;
    uint32_t cp[12]; int at[12], n = 0, o = 0, fe = 0;
    while (n < 12 && p[o]) {
        uint32_t c; int l = dc_u8(p + o, &c);
        if (skip_cp(c)) { if (!n) { if (c == 0xFE0F) return -1; cp[n] = c; o += l; at[n++] = o; continue; }
                          if (n == 1 && c == 0xFE0F) fe = 1;
                          o += l; at[n - 1] = o; continue; }
        if (n && c < 0x80) break;
        cp[n] = c; o += l; at[n++] = o;
    }
    if (!n) return -1;
    int best = -1, bn = 0;
    for (int i = 0; i < EMO_N; i++) {
        int m = g_tab[g_at[i]], k = 0, j = 0;
        if (ecp(i, 0) != cp[0]) continue;
        for (; j < m; j++) {
            uint32_t e = ecp(i, j);
            if (j && skip_cp(e)) continue;
            if (k >= n || cp[k] != e) break;
            k++;
        }
        if (j == m && k > bn) { best = i; bn = k; }
    }
    /* (c), (r), (tm) and the plain arrows are letters unless the picture
       was asked for */
    if (best >= 0 && bn == 1 && cp[0] < 0x2600 && !fe && cp[0] != 0x231A && cp[0] != 0x231B && cp[0] != 0x25FD && cp[0] != 0x25FE && !(cp[0] >= 0x23E9 && cp[0] <= 0x23FF)) return -1;
    if (best >= 0) *len = at[bn - 1];
    return best;
}
int emo_by_name(const char *s, int n)
{
    if (n <= 0 || emo_init()) return -1;
    for (int i = 0; i < EMO_N; i++)
        for (const char *q = emo_names(i); *q; ) {
            int k = 0; while (q[k] && q[k] != ',') k++;
            if (k == n && !strncmp(q, s, (size_t)n)) return i;
            q += k; if (*q == ',') q++;
        }
    return -1;
}
int emo_like(int i, const char *s, int n)
{
    int r = 0;
    if (n <= 0) return 1;
    for (const char *q = emo_names(i), *b = q; *q; q++) {
        if (*q == ',') { b = q + 1; continue; }
        if (!strncmp(q, s, (size_t)n)) { if (q == b) return 2; r = 1; }
    }
    return r;
}

/* the picture at sz x sz, alpha in the top byte; the last ones kept */
#define EC_N 160
static struct { int16_t e, sz; uint32_t *px; } g_ec[EC_N];
static int g_ecn;
static const uint32_t *emo_at(int e, int sz)
{
    for (int i = 0; i < EC_N; i++) if (g_ec[i].px && g_ec[i].e == e && g_ec[i].sz == sz) return g_ec[i].px;
    uint32_t *o = (uint32_t *)kmalloc((uint32_t)(sz * sz * 4));
    if (!o) return 0;
    const uint8_t *s = g_pix + (uint32_t)e * EMO_S * EMO_S;
    /* four looks at each pixel, each between the four around it: smooth
       both smaller and larger */
    for (int y = 0; y < sz; y++)
        for (int x = 0; x < sz; x++) {
            uint32_t a = 0, r = 0, g = 0, b = 0;
            for (int k = 0; k < 4; k++) {
                int fx = (x * 4 + 1 + (k & 1) * 2) * EMO_S * 64 / sz - 128, fy = (y * 4 + 1 + (k >> 1) * 2) * EMO_S * 64 / sz - 128;
                if (fx < 0) fx = 0;
                if (fy < 0) fy = 0;
                int ix = fx >> 8, iy = fy >> 8; fx &= 255; fy &= 255;
                for (int c = 0; c < 4; c++) {
                    int px = ix + (c & 1), py = iy + (c >> 1);
                    uint32_t w = (uint32_t)((c & 1 ? fx : 256 - fx) * (c >> 1 ? fy : 256 - fy)) >> 8;
                    if (px >= EMO_S || py >= EMO_S || !w) continue;
                    uint8_t v = s[py * EMO_S + px];
                    if (v == 255) continue;
                    uint32_t q = emo_pal[v];
                    a += w; r += (q >> 16) * w; g += (q >> 8 & 255) * w; b += (q & 255) * w;
                }
            }
            uint32_t al = a / 4 > 255 ? 255 : a / 4;
            o[y * sz + x] = a ? al << 24 | (r / a) << 16 | (g / a) << 8 | b / a : 0;
        }
    int at = g_ecn; g_ecn = (g_ecn + 1) % EC_N;
    if (g_ec[at].px) kfree(g_ec[at].px);
    g_ec[at].e = (int16_t)e; g_ec[at].sz = (int16_t)sz; g_ec[at].px = o;
    return o;
}
void emo_draw(int e, int x, int y, int sz, int x0, int y0, int x1, int y1)
{
    int cw, ch;
    if (emo_init() || !g_pix || e < 0 || e >= EMO_N || sz < 4 || sz > 128) return;
    if (x >= x1 || y >= y1 || x + sz <= x0 || y + sz <= y0) return;
    uint32_t *cv = vga_wm_canvas(&cw, &ch);
    const uint32_t *s = cv ? emo_at(e, sz) : 0;
    if (!s) return;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > cw) x1 = cw;
    if (y1 > ch) y1 = ch;
    for (int py = y < y0 ? y0 : y; py < y + sz && py < y1; py++)
        for (int px = x < x0 ? x0 : x; px < x + sz && px < x1; px++) {
            uint32_t v = s[(py - y) * sz + px - x], a = v >> 24, *d = &cv[(uint32_t)py * (uint32_t)cw + (uint32_t)px];
            if (!a) continue;
            if (a >= 250) { *d = v & 0xFFFFFFu; continue; }
            uint32_t b = *d, na = 255 - a;
            *d = (((v >> 16 & 255) * a + (b >> 16 & 255) * na) / 255) << 16 |
                 (((v >> 8 & 255) * a + (b >> 8 & 255) * na) / 255) << 8 | ((v & 255) * a + (b & 255) * na) / 255;
        }
}

/* ── formatted text ────────────────────────────────────────────────── */
enum { ST_B = 1, ST_I = 2, ST_U = 4, ST_S = 8, ST_CODE = 16, ST_LINK = 32, ST_MENT = 64, ST_SPOIL = 128, ST_DIM = 256 };
typedef struct {
    const rt_host_t *h;
    int x0, x, y, w, px, lh, draw, high;      /* high: the tallest thing on this line */
    int glue;                                 /* no space since the last piece */
    const char *arg; int argn, argk;          /* what a click on this text does */
    int esz;
} rt_t;

static int alnum(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (uint8_t)c >= 0x80; }
static void newline(rt_t *t) { t->y += t->high > t->lh ? t->high : t->lh; t->x = t->x0; t->high = 0; t->glue = 0; }
static int seen(rt_t *t) { return t->draw && t->y + (t->high > t->lh ? t->high : t->lh) > t->h->y0 && t->y < t->h->y1; }
static int text_w(rt_t *t, const char *s, int st) { return st & ST_CODE ? (int)strlen(s) * px_mono_w(t->px) : px_text_w(s, t->px, st & ST_B ? 1 : 0); }

static void paint(rt_t *t, const char *s, int w, int st)
{
    if (!seen(t)) return;
    uint32_t fg = t->h->fg, bg = t->h->bg;
    int y = t->y + (t->high > t->lh ? (t->high - t->lh) : 0), th = px_text_h(t->px, 0);
    if (st & ST_I) fg = 0xffffffu;
    if (st & ST_DIM) fg = 0x949ba4u;
    if (st & ST_LINK) fg = 0x00a8fcu;
    if (st & ST_MENT) { fg = 0xc9cdfbu; bg = 0x3c4270u; }
    if (st & ST_CODE) bg = 0x232428u;
    if (st & ST_SPOIL) bg = t->h->open ? 0x45474du : 0x1a1b1eu;
    if (bg != t->h->bg) px_fill(t->x, y + 1, w, t->lh - 2, bg);
    if ((st & ST_SPOIL) && !t->h->open) ;
    else if (st & ST_CODE) px_mono(t->x, y + (t->lh - px_mono_h(t->px)) / 2, s, -1, t->px, fg, bg);
    else px_text(t->x, y + (t->lh - th) / 2, s, t->px, st & ST_B ? 1 : 0, fg, bg, 0);
    if (st & ST_U) px_fill(t->x, y + (t->lh + th) / 2 - 1, w, 1, fg);
    if (st & ST_S) px_fill(t->x, y + t->lh / 2 + 1, w, 1, fg);
    if (t->h->hit) {
        if ((st & ST_SPOIL) && !t->h->open) t->h->hit(t->x, y, w, t->lh, '|', "", 0);
        else if (t->arg) t->h->hit(t->x, y, w, t->lh, t->argk, t->arg, t->argn);
    }
}
/* one piece without spaces; on the next line when it does not fit here */
static void piece(rt_t *t, char *s, int st)
{
    int w = text_w(t, s, st), n = (int)strlen(s), end = t->x0 + t->w;
    if (!n) return;
    int hang = t->glue && n <= 2 && !alnum(s[0]);           /* the comma after **bold** stays with it */
    if (t->x + w > end && t->x > t->x0 && !hang) newline(t);
    while (t->x + w > end && n > 1 && !hang) {              /* longer than a line: cut */
        int k = n;
        while (k > 1) { char c = s[k]; s[k] = 0; int kw = text_w(t, s, st); s[k] = c; if (t->x + kw <= end) break; k--; }
        char c = s[k]; s[k] = 0;
        int kw = text_w(t, s, st);
        paint(t, s, kw, st); t->x += kw;
        s[k] = c; s += k; n -= k; w = text_w(t, s, st);
        newline(t);
    }
    paint(t, s, w, st);
    t->x += w; t->glue = 1;
}
static void space(rt_t *t, int st)
{
    int w = st & ST_CODE ? px_mono_w(t->px) : px_text_w(" ", t->px, 0);
    if (t->x > t->x0 && t->x + w <= t->x0 + t->w) {
        if (st & (ST_U | ST_S | ST_CODE | ST_SPOIL | ST_MENT)) { char s[2] = " "; paint(t, s, w, st); }
        t->x += w;
    }
    t->glue = 0;
}
static void emoji(rt_t *t, int e, const char *id, const char *nm)
{
    int sz = t->esz, need = sz + 2;
    if (t->x + need > t->x0 + t->w && t->x > t->x0) newline(t);
    if (sz + 4 > t->high) t->high = sz + 4;
    if (seen(t)) {
        int y = t->y + ((t->high > t->lh ? t->high : t->lh) - sz) / 2;
        if (e >= 0) emo_draw(e, t->x, y, sz, t->h->x0, t->h->y0, t->h->x1, t->h->y1);
        else if (t->h->emoji) t->h->emoji(id, nm, t->x, y, sz);
    }
    t->x += need; t->glue = 1;
}

/* words of plain text */
static void words(rt_t *t, const char *s, const char *e, int st)
{
    char b[120]; int n = 0;
    while (s < e) {
        if (*s == ' ' || *s == '\n' || *s == '\t' || *s == '\r') {
            b[n] = 0; piece(t, b, st); n = 0;
            if (*s == '\n') newline(t); else if (*s != '\r') space(t, st);
            s++; continue;
        }
        uint32_t c; s += dc_u8(s, &c);
        n = dc_cp(b, n, (int)sizeof b, c, 0);
        if (n > (int)sizeof b - 8) { b[n] = 0; piece(t, b, st); n = 0; }
    }
    b[n] = 0; piece(t, b, st);
}
/* a link or mention that is clicked */
static void linked(rt_t *t, const char *s, const char *e, int st, int kind, const char *arg, int argn)
{
    const char *a = t->arg; int an = t->argn, ak = t->argk;
    t->arg = arg; t->argn = argn; t->argk = kind;
    words(t, s, e, st);
    t->arg = a; t->argn = an; t->argk = ak;
}

static const char *find_close(const char *s, const char *e, const char *tok, int tn)
{
    for (const char *p = s; p + tn <= e; p++) {
        if (*p == '\\' && p + 1 < e) { p++; continue; }
        if (*p == '`') {                            /* not inside `code` */
            int k = 0; while (p + k < e && p[k] == '`') k++;
            const char *q = p + k;
            for (; q < e; q++) if (*q == '`') { int j = 0; while (q + j < e && q[j] == '`') j++; if (j == k) break; q += j - 1; }
            if (q < e) p = q + k - 1; else p += k - 1;
            continue;
        }
        if (strncmp(p, tok, (size_t)tn)) continue;
        if (tn == 1 && p + 1 < e && p[1] == tok[0]) {   /* ** is not * twice */
            while (p + 1 < e && p[1] == tok[0]) p++;
            continue;
        }
        if (p == s) return 0;                        /* nothing between them */
        if (tok[0] == '*' && tn == 1 && p[-1] == ' ') continue;
        if (tok[0] == '_' && tn == 1 && p + 1 < e && alnum(p[1])) continue;
        /* "**a*b***": take the last of a run */
        while (tn > 1 && p + tn < e && p[tn] == tok[0]) p++;
        return p;
    }
    return 0;
}
static const char *url_end(const char *s, const char *e)
{
    const char *p = s; int par = 0;
    while (p < e && (uint8_t)*p > ' ' && *p != '<' && *p != '>' && *p != '"') { if (*p == '(') par++; if (*p == ')') { if (!par) break; par--; } p++; }
    while (p > s && strchr(".,!?:;'*_~|", p[-1])) p--;
    return p;
}
static int is_url(const char *s, const char *e) { return (e - s > 8 && !strncmp(s, "https://", 8)) || (e - s > 7 && !strncmp(s, "http://", 7)); }

static void put2(char *o, int *n, int v) { o[(*n)++] = (char)('0' + v / 10 % 10); o[(*n)++] = (char)('0' + v % 10); }
static void putn(char *o, int *n, uint32_t v) { char d[12]; int k = 0; do { d[k++] = (char)('0' + v % 10u); v /= 10u; } while (v); while (k) o[(*n)++] = d[--k]; }
static void puts_(char *o, int *n, const char *s) { while (*s) o[(*n)++] = *s++; }
/* <t:1700000000:R> */
static void stamp(const rt_host_t *h, uint32_t v, char how, char *o)
{
    int n = 0; dc_date_t d; dc_date(v, h->tz, &d);
    if (how == 'R') {
        int late = v <= h->now; uint32_t s = late ? h->now - v : v - h->now, k;
        const char *u;
        if (s < 60) { k = s; u = "second"; } else if (s < 3600) { k = s / 60; u = "minute"; }
        else if (s < 86400) { k = s / 3600; u = "hour"; } else if (s < 86400u * 30) { k = s / 86400; u = "day"; }
        else if (s < 86400u * 365) { k = s / (86400u * 30); u = "month"; } else { k = s / (86400u * 365); u = "year"; }
        if (!late) puts_(o, &n, "in ");
        putn(o, &n, k); o[n++] = ' '; puts_(o, &n, u); if (k != 1) o[n++] = 's';
        if (late) puts_(o, &n, " ago");
        o[n] = 0; return;
    }
    if (how == 'F') { puts_(o, &n, dc_days[d.wd]); o[n++] = ' '; }
    if (how == 'd') { put2(o, &n, d.d); o[n++] = '/'; put2(o, &n, d.mo); o[n++] = '/'; putn(o, &n, (uint32_t)d.y); }
    else if (how != 't' && how != 'T') { putn(o, &n, (uint32_t)d.d); o[n++] = ' '; puts_(o, &n, dc_months[d.mo - 1]); o[n++] = ' '; putn(o, &n, (uint32_t)d.y); }
    if (how != 'd' && how != 'D') { if (n) o[n++] = ' '; put2(o, &n, d.h); o[n++] = ':'; put2(o, &n, d.mi); }
    if (how == 'T') { o[n++] = ':'; put2(o, &n, (int)(v % 60u)); }
    o[n] = 0;
}

/* what stands between < and >; the length used, or 0. `out` gets the text
   to show, *k what it is: '@' '#' '&' ':' 't' 'u' '/'; id its id */
static int angle(const rt_host_t *h, const char *p, const char *e, int *k, char *id, char *out, int cap)
{
    const char *q = p + 1; int n = 0;
    while (q < e && *q != '>' && *q != '\n' && q - p < 400) q++;
    if (q >= e || *q != '>' || q == p + 1) return 0;
    int used = (int)(q - p) + 1;
    const char *s = p + 1;
    id[0] = 0; out[0] = 0;
    if (is_url(s, q)) { *k = 'u'; return used; }
    if (*s == '@' || *s == '#') {
        *k = *s++;
        if (*k == '@' && *s == '!') s++;
        else if (*k == '@' && *s == '&') { *k = '&'; s++; }
        while (s < q && *s >= '0' && *s <= '9' && n < 23) id[n++] = *s++;
        id[n] = 0;
        if (s != q || !n) return 0;
        char nm[64];
        out[0] = *k == '#' ? '#' : '@'; out[1] = 0;
        if (h->name && h->name(*k, id, nm, sizeof nm)) strncat(out, nm, (uint32_t)cap - 2);
        else strncat(out, *k == '#' ? "channel" : *k == '&' ? "role" : "someone", (uint32_t)cap - 2);
        return used;
    }
    if (*s == ':' || (s[0] == 'a' && s[1] == ':')) {
        s += *s == 'a' ? 2 : 1;
        while (s < q && *s != ':' && n < cap - 1) out[n++] = *s++;
        out[n] = 0;
        if (*s != ':' || !n) return 0;
        s++; n = 0;
        while (s < q && *s >= '0' && *s <= '9' && n < 23) id[n++] = *s++;
        id[n] = 0;
        if (s != q || !n) return 0;
        *k = ':';
        return used;
    }
    if (s[0] == 't' && s[1] == ':') {
        uint32_t v = 0; char how = 'f'; s += 2;
        const char *d0 = s;
        while (s < q && *s >= '0' && *s <= '9') v = v * 10u + (uint32_t)(*s++ - '0');
        if (s == d0) return 0;
        if (*s == ':' && s + 2 == q) { how = s[1]; s += 2; }
        if (s != q || cap < 60) return 0;
        stamp(h, v, how, out);
        *k = 't';
        return used;
    }
    if (*s == '/') {                                 /* </play:123>: a command */
        while (s < q && *s != ':' && n < cap - 1) out[n++] = *s++;
        out[n] = 0; *k = '/';
        return *s == ':' ? used : 0;
    }
    return 0;
}

static void inl(rt_t *t, const char *s, const char *e, int st)
{
    const char *w = s;                               /* plain text not laid out yet */
    #define FLUSH() do { if (p > w) words(t, w, p, st); } while (0)
    for (const char *p = s; p < e; ) {
        char c = *p;
        if (c == '\\' && p + 1 < e && strchr("*_~|`<>\\#[]():-", p[1])) { FLUSH(); w = p + 1; p += 2; continue; }
        if (c == '`') {
            int k = 0; while (p + k < e && p[k] == '`') k++;
            const char *a = p + k, *q = a;
            for (; q < e; q++) if (*q == '`') { int j = 0; while (q + j < e && q[j] == '`') j++; if (j == k) break; q += j - 1; }
            if (q < e && q > a) { FLUSH(); words(t, a, q, (st & ST_SPOIL) | ST_CODE); p = w = q + k; continue; }
            p += k; continue;
        }
        if (c == '*' || c == '_' || c == '~' || c == '|') {
            int k = 1; while (p + k < e && p[k] == c && k < 3) k++;
            int add = 0;
            if (c == '~' || c == '|') { if (k >= 2) { k = 2; add = c == '~' ? ST_S : ST_SPOIL; } }
            else if (k == 3) add = c == '*' ? ST_B | ST_I : ST_U | ST_I;
            else if (k == 2) add = c == '*' ? ST_B : ST_U;
            else add = ST_I;
            if (k == 1 && c == '*' && p + 1 < e && p[1] == ' ') add = 0;
            if (k == 1 && c == '_' && p > s && alnum(p[-1])) add = 0;
            char tok[4] = { c, c, c, 0 }; tok[k] = 0;
            const char *q = add ? find_close(p + k, e, tok, k) : 0;
            if (q) { FLUSH(); inl(t, p + k, q, st | add); p = w = q + k; continue; }
            p += k; continue;
        }
        if (c == '<') {
            int k; char id[24], out[80];
            int n = angle(t->h, p, e, &k, id, out, sizeof out);
            if (n) {
                FLUSH();
                int o = (int)strlen(out);
                if (k == 'u') linked(t, p + 1, p + n - 1, st | ST_LINK, 'u', p + 1, n - 2);
                else if (k == ':') emoji(t, -1, id, out);
                else if (k == '@' || k == '#') linked(t, out, out + o, st | ST_MENT, k, id, (int)strlen(id));
                else words(t, out, out + o, st | (k == 't' ? ST_CODE & 0 : ST_MENT));
                p = w = p + n; continue;
            }
        }
        if (c == '[') {
            int d = 0; const char *q = p;
            for (; q < e && *q != '\n'; q++) { if (*q == '[') d++; if (*q == ']' && --d == 0) break; }
            if (q + 2 < e && *q == ']' && q[1] == '(' && is_url(q + 2, e)) {
                const char *u = q + 2, *z = u; int par = 0;
                while (z < e && (uint8_t)*z > ' ' && !(*z == ')' && !par)) { if (*z == '(') par++; if (*z == ')') par--; z++; }
                const char *ue = z;
                while (z < e && *z != ')' && *z != '\n') z++;           /* a "title" */
                if (z < e && *z == ')' && q > p + 1) {
                    FLUSH();
                    const char *a = t->arg; int an = t->argn, ak = t->argk;
                    t->arg = u; t->argn = (int)(ue - u); t->argk = 'u';
                    inl(t, p + 1, q, st | ST_LINK);
                    t->arg = a; t->argn = an; t->argk = ak;
                    p = w = z + 1; continue;
                }
            }
        }
        if (c == 'h' && (p == s || !alnum(p[-1])) && is_url(p, e)) {
            const char *q = url_end(p, e);
            FLUSH(); linked(t, p, q, st | ST_LINK, 'u', p, (int)(q - p)); p = w = q; continue;
        }
        if (c == '@' && ((e - p >= 9 && !strncmp(p, "@everyone", 9)) || (e - p >= 5 && !strncmp(p, "@here", 5)))) {
            int n = p[1] == 'e' ? 9 : 5;
            FLUSH(); words(t, p, p + n, st | ST_MENT); p = w = p + n; continue;
        }
        if ((uint8_t)c >= 0x80 || (c >= '0' && c <= '9') || c == '#' || c == '*') {
            int n = 0, m = emo_match(p, &n);
            if (m >= 0 && p + n <= e) { FLUSH(); emoji(t, m, 0, 0); p = w = p + n; continue; }
        }
        { uint32_t cp; p += dc_u8(p, &cp); }
    }
    if (e > w) words(t, w, e, st);
    #undef FLUSH
}

/* only emoji (up to 27): shown large, as in Discord */
static int only_emoji(const rt_host_t *h, const char *s, const char *e)
{
    int n = 0;
    while (s < e) {
        if (*s == ' ' || *s == '\n') { s++; continue; }
        int l = 0, k; char id[24], out[80];
        if (*s == '<') { l = angle(h, s, e, &k, id, out, sizeof out); if (!l || k != ':') return 0; }
        else if (emo_match(s, &l) < 0) return 0;
        s += l;
        if (++n > 27) return 0;
    }
    return n;
}

int rt_text(const rt_host_t *h, const char *s, int n, int x, int y, int w, int px, int draw)
{
    rt_t t; memset(&t, 0, sizeof t);
    const char *e = s + n;
    while (e > s && (e[-1] == '\n' || e[-1] == ' ')) e--;
    if (s >= e) return 0;
    t.h = h; t.x0 = t.x = x; t.y = y; t.w = w; t.px = px; t.lh = px + px / 2; t.draw = draw;
    t.esz = only_emoji(h, s, e) ? px * 3 : px + px * 3 / 8;
    while (s < e) {
        if (!strncmp(s, "```", 3)) {
            const char *a = s + 3, *q = strstr(a, "```");
            if (q && q < e && q > a) {
                const char *l = a;                               /* ```c\n: the language */
                while (l < q && (alnum(*l) || *l == '+' || *l == '-' || *l == '#')) l++;
                if (*l == '\n' && l < q) a = l + 1;
                const char *z = q; while (z > a && z[-1] == '\n') z--;
                int pad = px / 2, mw = px_mono_w(px), mh = px_mono_h(px) + 2, cols = (w - 2 * pad) / mw, rows = 0;
                if (cols < 4) cols = 4;
                for (int pass = 0; pass < 2; pass++) {
                    if (pass) { if (t.draw) px_round(x, t.y + 2, w, rows * mh + 2 * pad, 4, 0x232428u, h->bg); }
                    int row = 0, col = 0; char ln[260];
                    for (const char *p = a; ; ) {
                        uint32_t c = '\n'; int l = 1;
                        if (p < z) l = dc_u8(p, &c);
                        if (c == '\n' || col >= cols || col > 250) {
                            ln[col] = 0;
                            int yy = t.y + 2 + pad + row * mh;
                            if (pass && col && yy + mh > h->y0 && yy < h->y1) px_mono(x + pad, yy, ln, -1, px, 0xdbdee1u, 0x232428u);
                            row++; col = 0;
                            if (p >= z) break;
                            if (c == '\n') { p++; continue; }
                        }
                        if (c == '\t') { do ln[col++] = ' '; while (col % 4 && col < cols); } else if (c != '\r') col = dc_cp(ln, col, (int)sizeof ln, c, 1);
                        p += l;
                    }
                    rows = row;
                    if (!draw) break;
                }
                t.y += rows * mh + 2 * pad + 6;
                s = q + 3; if (*s == '\n') s++;
                continue;
            }
        }
        const char *l = s; while (l < e && *l != '\n') l++;
        int big = s[0] == '#' ? (s[1] == ' ' ? 1 : s[1] == '#' && s[2] == ' ' ? 2 : s[1] == '#' && s[2] == '#' && s[3] == ' ' ? 3 : 0) : 0;
        if (big && l > s + big + 1) {
            t.px = big == 1 ? px * 3 / 2 : big == 2 ? px * 5 / 4 : px * 9 / 8; t.lh = t.px + t.px / 2;
            inl(&t, s + big + 1, l, ST_B);
            newline(&t); t.px = px; t.lh = px + px / 2;
            s = l < e ? l + 1 : e; continue;
        }
        if (!strncmp(s, "-# ", 3) && l > s + 3) {
            t.px = px * 4 / 5; if (t.px < 10) t.px = 10;
            inl(&t, s + 3, l, ST_DIM);
            newline(&t); t.px = px;
            s = l < e ? l + 1 : e; continue;
        }
        if (s[0] == '>' && (s[1] == ' ' || (s[1] == '>' && s[2] == '>' && s[3] == ' '))) {
            int all = s[1] == '>';
            const char *a = s + (all ? 4 : 2);
            if (all) l = e;
            int y0 = t.y;
            t.x0 = t.x = x + px; t.w = w - px;
            inl(&t, a, l, 0); newline(&t);
            if (draw) px_round(x, y0 + 2, 4, t.y - y0 - 4, 2, 0x4e5058u, h->bg);
            t.x0 = t.x = x; t.w = w;
            s = l < e ? l + 1 : e; continue;
        }
        int ind = 0; while (s[ind] == ' ' && ind < 8) ind++;
        if ((s[ind] == '-' || s[ind] == '*') && s[ind + 1] == ' ' && l > s + ind + 2) {
            int dx = px + ind * px / 2;
            if (draw) px_round(x + dx - px * 2 / 3, t.y + t.lh / 2 - 2, 5, 5, 2, h->fg, h->bg);
            t.x0 = t.x = x + dx; t.w = w - dx;
            inl(&t, s + ind + 2, l, 0); newline(&t);
            t.x0 = t.x = x; t.w = w;
            s = l < e ? l + 1 : e; continue;
        }
        /* a paragraph: up to a line that is something else, so that **bold
           may go on over two lines** */
        while (l < e) {
            const char *m = l + 1;
            int j = 0; while (m[j] == ' ' && j < 8) j++;
            if (!strncmp(m, "```", 3) || !strncmp(m, "# ", 2) || !strncmp(m, "## ", 3) || !strncmp(m, "### ", 4) || !strncmp(m, "-# ", 3) ||
                !strncmp(m, "> ", 2) || !strncmp(m, ">>> ", 4) || ((m[j] == '-' || m[j] == '*') && m[j + 1] == ' ')) break;
            l = m; while (l < e && *l != '\n') { if (!strncmp(l, "```", 3)) break; l++; }
            if (l < e && *l != '\n') break;
        }
        { const char *f = strstr(s, "```"); if (f && f > s && f < l && strstr(f + 3, "```")) l = f; }
        inl(&t, s, l, 0);
        s = l < e && *l == '\n' ? l + 1 : l;
        if (s >= e && h->tail) {
            int p0 = t.px; char tl[24]; strncpy(tl, h->tail, sizeof tl - 1); tl[sizeof tl - 1] = 0;
            space(&t, 0); t.px = px * 4 / 5;
            piece(&t, tl, ST_DIM);
            t.px = p0;
            newline(&t);
            return t.y - y;
        }
        newline(&t);
    }
    if (h->tail) {
        char tl[24]; strncpy(tl, h->tail, sizeof tl - 1); tl[sizeof tl - 1] = 0;
        t.px = px * 4 / 5; piece(&t, tl, ST_DIM); newline(&t);
    }
    return t.y - y;
}

/* ── text out, text in ─────────────────────────────────────────────── */
int dc_plain(const rt_host_t *h, const char *s, char *o, int cap, int how)
{
    int n = 0; const char *e = s + strlen(s);
    #define P(c) do { if (n < cap - 1) o[n++] = (c); } while (0)
    while (s < e && n < cap - 1) {
        if (*s == '<') {
            int k; char id[24], out[80], nm[64];
            int l = angle(h, s, e, &k, id, out, sizeof out);
            if (l) {
                int keep = how == DCT_EDIT && (k == ':' || k == 't' || k == '&' || k == '/' || k == 'u' || !h->name || !h->name(k, id, nm, sizeof nm));
                if (keep || k == 'u') for (int i = 0; i < l; i++) P(s[i]);
                else {
                    if (k == ':') P(':');
                    for (const char *q = out; *q; ) { uint32_t c = (uint8_t)*q++; if (how == DCT_EDIT) { char u[4]; int m = dc_u8_put(c, u); for (int i = 0; i < m; i++) P(u[i]); } else n = dc_cp(o, n, cap, c, 1); }
                    if (k == ':') P(':');
                }
                s += l; continue;
            }
        }
        int l = 0, m = emo_match(s, &l);
        if (m >= 0) {
            char nm[48]; int k = emo_name(m, nm, sizeof nm);
            /* a skin colour has no name here: leave such a one as it is */
            char u[44]; int ul = emo_utf8(m, u);
            if (how == DCT_EDIT && ul != l && l > ul) for (int i = 0; i < l; i++) P(s[i]);
            else if (n + k + 2 < cap - 1) { P(':'); for (int i = 0; i < k; i++) P(nm[i]); P(':'); }
            s += l; continue;
        }
        uint32_t c; l = dc_u8(s, &c);
        if (how == DCT_LINE && (c == '\n' || c == '\r')) P(' ');
        else if (how == DCT_EDIT) { if (c != '\r') { if (n + l > cap - 1) break; for (int i = 0; i < l; i++) P(s[i]); } }
        else if (how == DCT_LINE && (c == '`' || (c == '*' && s[1] == '*') || (c == '|' && s[1] == '|'))) { if (c != '`') l = 2; }
        else n = dc_cp(o, n, cap, c, 1);
        s += l;
    }
    #undef P
    o[n] = 0;
    return n;
}

static int name_ch(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '+' || c == '-'; }
int dc_compose(const char *in, char *o, int cap, dc_find_t find)
{
    int n = 0, code = 0; const char *s = in;
    char r[96];
    while (*s && n < cap - 1) {
        if (*s == '`') { code = !code; if (!strncmp(s, "```", 3)) { o[n++] = '`'; if (n < cap - 1) o[n++] = '`'; s += 2; if (n >= cap - 1) break; } }
        else if (!code && *s == '<') {                /* already a mention or an emoji: as it is */
            const char *q = s; while (*q && *q != '>' && *q != ' ' && q - s < 90) q++;
            if (*q == '>' && strchr("@#:at", s[1])) { while (s <= q && n < cap - 1) o[n++] = *s++; continue; }
        }
        else if (!code && *s == 'h' && is_url(s, s + strlen(s))) {      /* an address has its own : and # */
            while ((uint8_t)*s > ' ' && n < cap - 1) o[n++] = *s++;
            continue;
        }
        else if (!code && *s == ':' ) {
            int k = 1; while (name_ch(s[k])) k++;
            if (k > 1 && s[k] == ':') {
                int l = k + 1, e = -1; r[0] = 0;
                if (!(find && find(':', s, &l, r, sizeof r)) && (e = emo_by_name(s + 1, k - 1)) >= 0) emo_utf8(e, r);
                if (r[0]) { for (char *q = r; *q && n < cap - 1; ) o[n++] = *q++; s += l; continue; }
            }
        }
        else if (!code && (*s == '@' || *s == '#') && find && (s == in || !alnum(s[-1]))) {
            int l = 0;
            if (find(*s, s, &l, r, sizeof r) && l > 0) { for (char *q = r; *q && n < cap - 1; ) o[n++] = *q++; s += l; continue; }
        }
        o[n++] = *s++;
    }
    o[n] = 0;
    while (n && (o[n - 1] == ' ' || o[n - 1] == '\n')) o[--n] = 0;
    return n;
}
int dc_json(const char *s, char *o, int cap)
{
    int n = 0;
    for (; *s && n < cap - 7; s++) {
        uint8_t c = (uint8_t)*s;
        if (c == '"' || c == '\\') { o[n++] = '\\'; o[n++] = (char)c; }
        else if (c == '\n') { o[n++] = '\\'; o[n++] = 'n'; }
        else if (c < 32) o[n++] = ' ';
        else o[n++] = (char)c;
    }
    /* never half a character */
    if (*s) while (n && ((uint8_t)o[n - 1] & 0xC0) == 0x80) n--;
    if (*s && n && (uint8_t)o[n - 1] >= 0xC0) n--;
    o[n] = 0;
    return n;
}
int dc_url(const char *s, char *o, int cap)
{
    static const char hx[] = "0123456789ABCDEF"; int n = 0;
    for (; *s && n < cap - 4; s++) {
        uint8_t c = (uint8_t)*s;
        if (c < 128 && (alnum((char)c) || c == '-' || c == '_' || c == '.' || c == '~')) o[n++] = (char)c;
        else { o[n++] = '%'; o[n++] = hx[c >> 4]; o[n++] = hx[c & 15]; }
    }
    o[n] = 0;
    return n;
}

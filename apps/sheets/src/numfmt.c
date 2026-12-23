/* numfmt.c -- numbers and dates as text, by Excel's formats ("0.00%",
   "dd-mm-yyyy", "[Red]-#,##0.00"), and back from what is typed. */
#include "book.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#ifdef HOST
#include <time.h>
#endif
#include <haven.h>

static const char *const BUILTIN[50] = { "General", "0", "0.00", "#,##0", "#,##0.00", 0, 0, 0, 0, "0%", "0.00%", "0.00E+00", "# ?/?", "# ?\?/??",
    "dd-mm-yyyy", "d-mmm-yy", "d-mmm", "mmm-yy", "h:mm AM/PM", "h:mm:ss AM/PM", "h:mm", "h:mm:ss", "dd-mm-yyyy h:mm", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    "#,##0;-#,##0", "#,##0;[Red]-#,##0", "#,##0.00;-#,##0.00", "#,##0.00;[Red]-#,##0.00", 0, 0, 0, 0, "mm:ss", "[h]:mm:ss", "mm:ss.0", "##0.0E+0", "@" };
const char *fmt_builtin(int id) { return id >= 0 && id < 50 && BUILTIN[id] ? BUILTIN[id] : id >= 5 && id <= 8 ? "\"\xE2\x82\xAC\" #,##0.00" : id >= 27 && id <= 36 ? "dd-mm-yyyy" : "General"; }
int fmt_builtin_id(const char *f) { for (int i = 0; i < 50; i++) if (BUILTIN[i] && !strcmp(BUILTIN[i], f)) return i; return -1; }

/* ── the calendar: day 1 is 1 January 1900, and Excel's 29 February 1900 is kept ── */
static long days_of(int y, int m, int d)                  /* since 1 January 1970 */
{
    y -= m <= 2;
    long era = (y >= 0 ? y : y - 399) / 400;
    int yoe = (int)(y - era * 400), doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}
double date_num(int y, int m, int d)
{
    y += (m - 1) / 12; m = (m - 1) % 12 + 1;
    if (m < 1) { m += 12; y--; }
    long n = days_of(y, m, 1) + d - 1 + 25569;
    if (B && B->date1904) return (double)(n - 1462);
    return (double)(n < 61 ? n - 1 : n);
}
void date_of(double v, int *y, int *m, int *d)
{
    long n = (long)floor(v + (B && B->date1904 ? 1462 : 0));
    if (n == 60) { *y = 1900; *m = 2; *d = 29; return; }
    if (n < 60) n++;
    long z = n - 25569 + 719468, era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = (unsigned)(z - era * 146097), yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    *d = (int)(doy - (153 * mp + 2) / 5 + 1); *m = (int)(mp < 10 ? mp + 3 : mp - 9); *y = (int)(yoe + era * 400) + (*m <= 2);
}
double now_num(void)
{
    hv_date t = hv_now();
    return date_num(t.year, t.month, t.day) + (t.hour * 3600 + t.minute * 60 + t.second) / 86400.0;
}

/* ── digits ── */
/* v (not negative) with nd decimals; the last one rounded as a person would:
   from the 15 digits that count, not from the bits */
static void fixed(double v, int nd, char *ip, char *dp)
{
    char t[40];
    int ex, n = 0;
    if (nd > 30) nd = 30;
    ip[0] = '0'; ip[1] = 0; dp[0] = 0;
    snprintf(t, sizeof t, "%.14e", v);
    char *e = strchr(t, 'e');
    if (!e) return;
    ex = atoi(e + 1);
    char d[360];
    memset(d, '0', sizeof d);
    int lead = ex < 0 ? -ex : 0;                           /* d: the number without its point; before it: ex + 1 digits, at least 1 */
    if (lead > nd + 1) lead = nd + 1 + 1;
    if (ex > 308) ex = 308;
    n = 1;                                                 /* one more for a carry */
    if (lead > nd + 1) { for (int i = 0; i < nd; i++) dp[i] = '0'; dp[nd] = 0; return; }
    int at = 1 + lead;
    for (char *p = t; p < e; p++) if (*p != '.') d[at++] = *p;
    int il = ex >= 0 ? ex + 1 : 1, total = n + il + nd;     /* digits that stay */
    if (d[total] >= '5') { int i = total - 1; while (i >= 0 && d[i] == '9') d[i--] = '0'; if (i >= 0) d[i]++; }
    int s = d[0] == '0' ? 1 : 0;
    while (s < il && d[s] == '0') s++;
    memcpy(ip, d + s, (size_t)(1 + il - s)); ip[1 + il - s] = 0;
    memcpy(dp, d + 1 + il, (size_t)nd); dp[nd] = 0;
}
static void trim0(char *s) { size_t n = strlen(s); while (n && s[n - 1] == '0') s[--n] = 0; }
static void sci(double v, int nd, char *o, size_t cap)
{
    char t[40], ip[320], dp[40];
    snprintf(t, sizeof t, "%.*e", nd, v);
    char *e = strchr(t, 'e');
    int ex = e ? atoi(e + 1) : 0;
    double m = v;
    if (ex > 0) for (int i = 0; i < ex; i++) m /= 10; else for (int i = 0; i > ex; i--) m *= 10;
    fixed(m, nd, ip, dp);
    if (ip[0] == '1' && ip[1] == '0') { ip[1] = 0; ex++; }
    trim0(dp);
    snprintf(o, cap, "%s%s%sE%c%02d", ip, dp[0] ? "." : "", dp, ex < 0 ? '-' : '+', abs(ex));
}
static void general(double v, int chars, sb_t *o)
{
    char ip[320], dp[40], t[400];
    int neg = v < 0, room;
    if (neg) v = -v;
    if (!(v < 1e300 * 1e8)) { sb_puts(o, "#NUM!"); return; }
    if (v == 0) { sb_puts(o, "0"); return; }
    room = chars ? (chars < 11 ? chars : 11) - neg : 11;
    if (chars && chars < 11 && neg && room < 1) room = 1;
    if (v < 1e11 && v >= 1e-9) {
        fixed(v, 0, ip, dp);
        int il = v < 1 ? 1 : (int)strlen(ip), nd = room - 1 - il;
        if (nd > 9) nd = 9;
        if (nd < 0) nd = 0;
        fixed(v, nd, ip, dp);
        trim0(dp);
        snprintf(t, sizeof t, "%s%s%s", ip, dp[0] ? "." : "", dp);
        int small = v < 1e-4 && nd < 15;                    /* 0.00001234 reads better as 1.234E-05 */
        if ((int)strlen(t) <= room && !small) { if (neg && strcmp(t, "0")) sb_putc(o, '-'); sb_puts(o, t); return; }
    }
    for (int nd = 5; nd >= 0; nd--) {
        sci(v, nd, t, sizeof t);
        if ((int)strlen(t) <= room || !chars) { if (neg) sb_putc(o, '-'); sb_puts(o, t); return; }
    }
    if (v < 1) { sb_puts(o, "0"); return; }
    sb_puts(o, "\x01");                                     /* no room: #### */
}
void num_text(double v, sb_t *o)
{
    char t[60], *e;
    if (v != v || v - v != 0) { sb_puts(o, "0"); return; }
    volatile double back;                                  /* as a double, not as the processor has it */
    for (int p = 15; p <= 17; p++) { snprintf(t, sizeof t, "%.*g", p, v); back = strtod(t, 0); if (back == v) break; }
    if ((e = strchr(t, 'e'))) *e = 'E';
    sb_puts(o, t);
}

/* ── formats ── */
static const char *const MON[2][12] = { { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" },
    { "januari", "februari", "maart", "april", "mei", "juni", "juli", "augustus", "september", "oktober", "november", "december" } };
static const char *const DAY[2][7] = { { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" }, { "zondag", "maandag", "dinsdag", "woensdag", "donderdag", "vrijdag", "zaterdag" } };

/* over one item of a format: what it is; *p moves on. 'q' a piece of text (a..b), 'b' something in [] */
static int item(const char **p, const char **a, const char **b)
{
    const char *s = *p;
    if (*s == '"') { const char *e = strchr(s + 1, '"'); *a = s + 1; *b = e ? e : s + strlen(s); *p = e ? e + 1 : *b; return 'q'; }
    if ((*s == '\\' || *s == '_' || *s == '*') && s[1]) {
        int k = *s, n = 1;
        while ((s[1 + n] & 0xC0) == 0x80) n++;
        *a = s + 1; *b = s + 1 + n; *p = *b;
        return k == '\\' ? 'q' : k;
    }
    if (*s == '[') { const char *e = strchr(s, ']'); if (e) { *a = s + 1; *b = e; *p = e + 1; return 'b'; } }
    if ((*s & 0xC0) == 0xC0) { int n = 1; while ((s[n] & 0xC0) == 0x80) n++; *a = s; *b = s + n; *p = *b; return 'q'; }
    *a = s; *b = s + 1; *p = *b;
    return (unsigned char)*s;
}
static const char *section_end(const char *f) { const char *a, *b; while (*f && *f != ';') item(&f, &a, &b); return f; }
static int is_date_section(const char *f, const char *e)
{
    const char *a, *b;
    if (!strncasecmp(f, "General", 7)) return 0;
    while (f < e) {
        int k = item(&f, &a, &b);
        if (k == 'b' && b - a <= 2 && (*a == 'h' || *a == 'm' || *a == 's' || *a == 'H' || *a == 'M' || *a == 'S')) return 1;
        if (k == 'q' || k == '_' || k == '*' || k == 'b') continue;
        if (k == 'E' || k == 'e') { if (f < e && (*f == '+' || *f == '-')) return 0; continue; }
        if (k && strchr("yYmMdDhHsS", k)) return 1;
        if (k == '0' || k == '#' || k == '?') return 0;
    }
    return 0;
}
int fmt_isdate(const char *f) { return is_date_section(f, section_end(f)); }

static void date_text(const char *f, const char *e, double v, sb_t *o)
{
    const char *a, *b, *p, *q = f;
    int y, m, d, half = 0, sub = 0, nl = 0, last = 0;
    while (q < e) {
        const char *s = q; int k = item(&q, &a, &b);
        if ((k == 'A' || k == 'a') && (!strncasecmp(s, "AM/PM", 5) || !strncasecmp(s, "A/P", 3))) half = 1;
        if (k == '.' && q < e && *q == '0') { int n = 0; while (q < e && *q == '0') { q++; n++; } if (n > sub) sub = n; }
        if (k == 'b' && *a == '$' && b - a > 3 && (!strncasecmp(b - 3, "413", 3) || !strncasecmp(b - 3, "813", 3))) nl = 1;
    }
    double unit = 86400.0 * (sub > 2 ? 1000 : sub == 2 ? 100 : sub ? 10 : 1), per = unit / 86400;
    double t = floor(v * unit + 0.5);                       /* in the smallest thing shown */
    double day = floor(t / unit), sec = (t - day * unit) / per;
    int S = (int)sec, h = S / 3600, mi = S / 60 % 60, s = S % 60;
    date_of(day, &y, &m, &d);
    int wd = (int)(((long)day + (B && B->date1904 ? 1462 : 0) + 6) % 7);
    while (f < e) {
        const char *at = f;
        int k = item(&f, &a, &b);
        if (k == 'q') { sb_add(o, a, (size_t)(b - a)); continue; }
        if (k == '_') { sb_putc(o, ' '); continue; }
        if (k == '*') continue;
        if (k == 'b') {
            if (*a == '$') { p = a + 1; while (p < b && *p != '-') p++; sb_add(o, a + 1, (size_t)(p - a - 1)); continue; }
            double tot = floor(t / per + 1e-9);
            int c = *a | 32;
            if (c == 'h') { sb_printf(o, b - a > 1 ? "%02.0f" : "%.0f", floor(tot / 3600)); last = 'h'; }
            else if (c == 'm' && b - a <= 2) { sb_printf(o, b - a > 1 ? "%02.0f" : "%.0f", floor(tot / 60)); last = 'm'; }
            else if (c == 's') { sb_printf(o, b - a > 1 ? "%02.0f" : "%.0f", tot); last = 's'; }
            continue;
        }
        int c = k | 32;
        if (c == 'a' && !strncasecmp(at, "AM/PM", 5)) { sb_puts(o, h < 12 ? "AM" : "PM"); f = at + 5; continue; }
        if (c == 'a' && !strncasecmp(at, "A/P", 3)) { sb_putc(o, h < 12 ? 'A' : 'P'); f = at + 3; continue; }
        if (!strchr("ymdhs", c) || k < 'A') {
            if (k == '.' && f < e && *f == '0') { int n = 0; while (f < e && *f == '0') { f++; n++; } char z[12]; snprintf(z, sizeof z, "%.*f", n > 3 ? 3 : n, sec - floor(sec)); sb_puts(o, z + 1); continue; }
            sb_putc(o, k);
            continue;
        }
        int n = 1;
        while (f < e && (*f | 32) == c && *f >= 'A') { f++; n++; }
        if (c == 'y') { if (n <= 2) sb_printf(o, "%02d", y % 100); else sb_printf(o, "%04d", y); }
        else if (c == 'd') { if (n <= 2) sb_printf(o, n == 2 ? "%02d" : "%d", d); else { const char *w = DAY[nl][wd < 0 ? 0 : wd]; sb_add(o, w, n == 3 ? (nl ? 2 : 3) : strlen(w)); } }
        else if (c == 'h') sb_printf(o, n > 1 ? "%02d" : "%d", half ? (h + 11) % 12 + 1 : h);
        else if (c == 's') sb_printf(o, n > 1 ? "%02d" : "%d", s);
        else {
            int minutes = last == 'h' && n <= 2;
            if (!minutes && n <= 2) {                       /* before seconds: minutes too */
                const char *g = f;
                while (g < e) { int x = item(&g, &a, &b); if (x == 'b') { if ((*a | 32) == 's') minutes = 1; continue; } if (x == 'q' || x == '_' || x == '*') continue; if ((x | 32) == 's') { minutes = 1; break; } if (x >= 'A') break; }
            }
            if (minutes) sb_printf(o, n > 1 ? "%02d" : "%d", mi);
            else if (n <= 2) sb_printf(o, n > 1 ? "%02d" : "%d", m);
            else { const char *w = MON[nl][m - 1]; sb_add(o, w, n == 3 ? 3 : n == 5 ? 1 : strlen(w)); }
        }
        last = c;
    }
}
static void fraction(const char *f, const char *e, double v, sb_t *o)
{
    const char *sl = memchr(f, '/', (size_t)(e - f)), *p = sl + 1;
    int fix = 0, n = 0, whole = 0;
    while (p < e && *p == ' ') p++;
    while (p < e && *p >= '0' && *p <= '9') fix = fix * 10 + *p++ - '0';
    while (p < e && *p == '?') { p++; n++; }
    if (!n && !fix) while (p < e && *p == '#') { p++; n++; }
    for (p = f; p < sl; p++) if (*p == ' ' && p > f && p + 1 < sl) whole = 1;
    double w = whole ? floor(v) : 0, x = v - w;
    int max = n >= 3 ? 999 : n == 2 ? 99 : 9, bn = 0, bd = 1;
    double best = 1e9;
    if (fix) { bd = fix; bn = (int)floor(x * fix + .5); }
    else for (int d = 1; d <= max; d++) { int k = (int)floor(x * d + .5); double q = fabs(x - (double)k / d); if (q < best - 1e-12) { best = q; bn = k; bd = d; } }
    if (whole && bn == bd) { w++; bn = 0; }
    if (whole && (w || !bn)) sb_printf(o, "%.0f", w);
    if (bn || !whole) sb_printf(o, "%s%d/%d", whole ? " " : "", bn, bd);
}
static void number_text(const char *f, const char *e, double v, int chars, sb_t *o)
{
    const char *a, *b, *p, *lastdig = 0;
    int ni = 0, nd = 0, dot = 0, pct = 0, th = 0, scale = 0, ex = 0, nex = 0, explus = 0, slash = 0, comma = 0;
    for (p = f; p < e;) {
        int k = item(&p, &a, &b);
        if (k == 'q' || k == '_' || k == '*' || k == 'b') continue;
        if ((k == '0' || k == '#' || k == '?') && !ex) { if (dot) nd++; else { ni++; if (comma) th = 1; } comma = 0; lastdig = p; }
        else if (k == '.' && !dot) { dot = 1; if (comma) scale += comma; comma = 0; }
        else if (k == ',' && (ni || nd)) comma++;
        else if (k == '%') pct++;
        else if (k == '/' ) slash = 1;
        else if ((k == 'E' || k == 'e') && p < e && (*p == '+' || *p == '-')) { ex = 1; explus = *p == '+'; p++; while (p < e && (*p == '0' || *p == '#' || *p == '?')) { nex++; p++; } }
    }
    if (comma) scale += comma;
    if (slash && ni) { fraction(f, e, v, o); return; }
    for (int i = 0; i < pct; i++) v *= 100;
    for (int i = 0; i < scale; i++) v /= 1000;
    int E = 0;
    if (ex) {
        if (v != 0) {
            E = (int)floor(log10(v) + 1e-12);
            if (ni > 1) E = (int)floor((double)E / ni) * ni;
            double m = v;
            for (int i = 0; i < E; i++) m /= 10;
            for (int i = 0; i > E; i--) m *= 10;
            char x1[320], x2[40]; fixed(m, nd, x1, x2);
            if ((int)strlen(x1) > (ni > 1 ? ni : 1)) { int st = ni > 1 ? ni : 1; for (int i = 0; i < st; i++) m /= 10; E += st; }
            v = m;
        }
    }
    char ip[320], dp[40];
    fixed(v, nd, ip, dp);
    int len = (int)strlen(ip), k = 0, kd = 0, sd = (int)strlen(dp), started = 0;
    if (len == 1 && ip[0] == '0') len = 0;
    while (sd && dp[sd - 1] == '0') sd--;
    (void)lastdig;
    int seen = 0;
    for (p = f; p < e;) {
        const char *at = p;
        int c = item(&p, &a, &b);
        if (c == 'q') { sb_add(o, a, (size_t)(b - a)); continue; }
        if (c == '_') { sb_putc(o, ' '); continue; }
        if (c == '*') continue;
        if (c == 'b') { if (*a == '$') { const char *q = a + 1; while (q < b && *q != '-') q++; sb_add(o, a + 1, (size_t)(q - a - 1)); } continue; }
        if (c == 'G' && !strncasecmp(at, "General", 7)) { p = at + 7; general(v, chars, o); continue; }
        if (c == '0' || c == '#' || c == '?') {
            if (seen) {                                      /* decimals */
                int digit = kd < nd ? dp[kd] : '0', sig = kd < sd;
                kd++;
                if (sig || c == '0') sb_putc(o, digit); else if (c == '?') sb_putc(o, ' ');
                continue;
            }
            int pos = ni - 1 - k++;                          /* counted from the point */
            if (!started) { started = 1; for (int i = len - 1; i > pos; i--) { sb_putc(o, ip[len - 1 - i]); if (th && i % 3 == 0) sb_putc(o, ','); } }
            if (pos < len) { sb_putc(o, ip[len - 1 - pos]); if (th && pos && pos % 3 == 0) sb_putc(o, ','); }
            else if (c == '0') { sb_putc(o, '0'); if (th && pos && pos % 3 == 0) sb_putc(o, ','); }
            else if (c == '?') sb_putc(o, ' ');
            continue;
        }
        if (c == '.' && !seen) { if (!ni && !started) for (int i = 0; i < len; i++) sb_putc(o, ip[i]); seen = 1; sb_putc(o, '.'); continue; }
        if (c == ',') continue;
        if ((c == 'E' || c == 'e') && ex && p < e && (*p == '+' || *p == '-')) {
            p++;
            while (p < e && (*p == '0' || *p == '#' || *p == '?')) p++;
            sb_putc(o, 'E');
            if (E < 0) sb_putc(o, '-'); else if (explus) sb_putc(o, '+');
            sb_printf(o, "%0*d", nex, abs(E));
            continue;
        }
        sb_putc(o, c);
    }
}
static const struct { const char *n; uint32_t c; } COL[] = { { "Red", 0xE02020 }, { "Blue", 0x0000FF }, { "Green", 0x00A000 }, { "Black", 0 }, { "White", 0xFFFFFF }, { "Yellow", 0xD0B000 }, { "Cyan", 0x00A0C0 }, { "Magenta", 0xD000D0 } };
/* the colour and the condition of a section */
static int brackets(const char *f, const char *e, double v, uint32_t *color, int *cond)
{
    const char *a, *b;
    int ok = 1;
    while (f < e) {
        if (item(&f, &a, &b) != 'b') continue;
        for (int i = 0; i < 8; i++) if ((size_t)(b - a) == strlen(COL[i].n) && !strncasecmp(a, COL[i].n, (size_t)(b - a)) && color) *color = COL[i].c;
        if (*a == '<' || *a == '>' || *a == '=') {
            int op = *a, op2 = a[1] == '=' || a[1] == '>' ? a[1] : 0;
            double x = strtod(a + (op2 ? 2 : 1), 0);
            *cond = 1;
            ok = op == '=' ? v == x : op == '<' ? (op2 == '=' ? v <= x : op2 == '>' ? v != x : v < x) : op2 == '=' ? v >= x : v > x;
        }
    }
    return ok;
}
void fmt_num(const char *f, double v, int chars, sb_t *o, uint32_t *color)
{
    if (!f || !f[0] || !strcasecmp(f, "General") || !strcmp(f, "@")) { general(v, chars, o); return; }
    const char *s[5], *e[5];
    int n = 0, pick = -1, conds = 0, plain = 0;
    for (const char *p = f; n < 4;) { s[n] = p; p = section_end(p); e[n++] = p; if (!*p) break; p++; }
    if (n == 4 || (n > 1 && memchr(s[n - 1], '@', (size_t)(e[n - 1] - s[n - 1])))) n--;
    for (int i = 0; i < n && pick < 0; i++) { int c = 0; if (brackets(s[i], e[i], v, 0, &c) && c) pick = i; conds |= c; }
    if (pick < 0) pick = conds ? n - 1 : n == 1 ? 0 : v < 0 ? 1 : v == 0 && n >= 3 ? 2 : 0;
    if (conds || pick == 0) plain = v < 0;                  /* the minus is ours to write */
    if (e[pick] == s[pick]) return;                         /* ;; hides it */
    int dummy;
    if (color) brackets(s[pick], e[pick], v, color, &dummy);
    if (is_date_section(s[pick], e[pick])) { if (v < 0 || v > 2958466) { sb_puts(o, "\x01"); return; } date_text(s[pick], e[pick], v, o); return; }
    size_t was = o->n;
    if (plain) sb_putc(o, '-');
    number_text(s[pick], e[pick], fabs(v), chars, o);
    if (plain) {                                            /* -0.00 is 0.00 */
        int any = 0;
        for (size_t i = was; i < o->n; i++) if (o->p[i] >= '1' && o->p[i] <= '9') any = 1;
        if (!any && o->n > was) { memmove(o->p + was, o->p + was + 1, o->n - was - 1); o->n--; o->p[o->n] = 0; }
    }
}
int fmt_text(const char *f, const char *t, sb_t *o)
{
    const char *s = f, *e, *a, *b;
    if (!f || !strchr(f, '@') || !strcmp(f, "@")) { sb_puts(o, t); return 0; }
    for (;;) { e = section_end(s); if (!*e) break; s = e + 1; }
    if (!memchr(s, '@', (size_t)(e - s))) { sb_puts(o, t); return 0; }
    while (s < e) {
        int k = item(&s, &a, &b);
        if (k == 'q') sb_add(o, a, (size_t)(b - a)); else if (k == '_') sb_putc(o, ' '); else if (k == '@') sb_puts(o, t); else if (k == '*' || k == 'b') ; else sb_putc(o, k);
    }
    return 1;
}
void fmt_val(const style_t *s, const val_t *v, int chars, sb_t *o, uint32_t *color)
{
    switch (v->t) {
    case C_NUM: fmt_num(s->fmt, v->n, chars, o, color); break;
    case C_STR: fmt_text(s->fmt, v->s, o); break;
    case C_BOOL: sb_puts(o, v->n ? "TRUE" : "FALSE"); break;
    case C_ERR: sb_puts(o, err_text((int)v->n)); break;
    }
}

/* ── reading what is typed ── */
static int digits(const char **p, int max, int *v) { int n = 0; *v = 0; while (**p >= '0' && **p <= '9' && n < max) { *v = *v * 10 + *(*p)++ - '0'; n++; } return n; }
static int month_named(const char **p)
{
    int n = 0;
    while (((*p)[n] | 32) >= 'a' && ((*p)[n] | 32) <= 'z') n++;
    if (n < 3) return 0;
    for (int l = 0; l < 2; l++) for (int i = 0; i < 12; i++) if (!strncasecmp(*p, MON[l][i], (size_t)n) || (n == 3 && l == 1 && i == 2 && !strncasecmp(*p, "mrt", 3))) { *p += n; if (**p == '.') ++*p; return i + 1; }
    return 0;
}
static int mdays(int y, int m) { static const int n[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 }; return m == 2 && ((y % 4 == 0 && y % 100) || y % 400 == 0) ? 29 : n[m - 1]; }
static int read_time(const char **p, double *v, const char **fmt)
{
    const char *s = *p;
    int h, m, c = 0, n = digits(&s, 3, &h), ap = 0, sec = 0;
    double f = 0;
    if (!n || *s != ':') return 0;
    s++;
    if (digits(&s, 2, &m) < 1 || m > 59) return 0;
    if (*s == ':') { s++; if (digits(&s, 2, &c) < 1 || c > 59) return 0; sec = 1; if (*s == '.') { char *e; f = strtod(s, &e); s = e; } }
    while (*s == ' ') s++;
    if ((*s | 32) == 'a' || (*s | 32) == 'p') { ap = *s | 32; if ((s[1] | 32) == 'm') s += 2; else s++; if (h > 12 || !h) return 0; h = h % 12 + (ap == 'p' ? 12 : 0); }
    *v = (h * 3600.0 + m * 60 + c + f) / 86400;
    *fmt = h > 23 ? "[h]:mm:ss" : ap ? (sec ? "h:mm:ss AM/PM" : "h:mm AM/PM") : sec ? "h:mm:ss" : "h:mm";
    *p = s;
    return 1;
}
static int read_date(const char **p, double *v, const char **fmt)
{
    const char *s = *p;
    int d, m, y, n = digits(&s, 4, &d), named = 0;
    if (!n) { if (!(m = month_named(&s))) return 0; while (*s == ' ' || *s == '-') s++; n = digits(&s, 4, &y); if (n != 4) return 0; *v = date_num(y, m, 1); *fmt = "mmm-yy"; *p = s; return 1; }
    char c = *s;
    if (n == 4) {                                           /* 2026-12-23 */
        if ((c != '-' && c != '/') || d < 1900) return 0;
        y = d; s++;
        if (!digits(&s, 2, &m) || *s++ != c || !digits(&s, 2, &d)) return 0;
    } else {
        if (n > 2 || (c != '-' && c != '/' && c != ' ' && c != '.')) return 0;
        s++;
        if ((*s | 32) >= 'a') { if (!(m = month_named(&s))) return 0; named = 1; if (*s == ' ' || *s == '-' || *s == '/') s++; }
        else { if (c == ' ' || !digits(&s, 2, &m)) return 0; if (*s == c) s++; else if (c == '.') return 0; else if (*s && *s != ' ') return 0; }
        n = digits(&s, 4, &y);
        if (!n) { int a, b; date_of(now_num(), &y, &a, &b); if (c == '.' ) return 0; *fmt = "d-mmm"; }
        else if (n == 2) y += y < 40 ? 2000 : 1900;
        else if (n != 4 || y < 1900) return 0;
        if (m > 12 && d <= 12) { int t = m; m = d; d = t; }
        if (n) *fmt = named ? "d mmmm yyyy" : "dd-mm-yyyy";
    }
    if (m < 1 || m > 12 || d < 1 || d > mdays(y, m)) return 0;
    if (!*fmt) *fmt = "dd-mm-yyyy";
    *v = date_num(y, m, d);
    *p = s;
    return 1;
}
int parse_input(const char *t, double *v, const char **fmt)
{
    char b[64], x[64];
    int n = 0, neg = 0, pct = 0, q = 0, cur = 0, dots = 0, commas = 0, th = 1;
    const char *p = t, *f = 0;
    double a;
    *fmt = 0;
    while (*p == ' ') p++;
    size_t l = strlen(p);
    while (l && p[l - 1] == ' ') l--;
    if (!l || l >= sizeof b) return 0;
    memcpy(b, p, l); b[l] = 0;
    p = b;
    if (read_time(&p, v, fmt) && !*p) return 1;
    p = b; *fmt = 0;
    if (read_date(&p, v, fmt)) {
        if (!*p) return 1;
        if (*p == ' ') { p++; if (read_time(&p, &a, &f) && !*p) { *v += a; *fmt = "dd-mm-yyyy h:mm"; return 1; } }
    }
    *fmt = 0;
    p = b;
    if (*p == '(' && b[l - 1] == ')') { neg = 1; b[l - 1] = 0; p++; }
    for (int i = 0; i < 2; i++) {
        if (*p == '-' && !neg) { neg = 1; p++; } else if (*p == '+' && !i) p++;
        if (!strncmp(p, "\xE2\x82\xAC", 3)) { cur = 1; p += 3; } else if (*p == '$' && !cur) { cur = 2; p++; } else if (!strncmp(p, "\xC2\xA3", 2)) { cur = 3; p += 2; }
        while (*p == ' ') p++;
    }
    for (; *p; p++) {
        if (*p >= '0' && *p <= '9') { x[n++] = *p; q++; }
        else if (*p == '.' || *p == ',') { if (*p == '.') dots++; else commas++; x[n++] = *p; }
        else if ((*p == 'e' || *p == 'E') && q && (p[1] == '-' || p[1] == '+' || (p[1] >= '0' && p[1] <= '9'))) {
            int m = 1; if (p[1] == '-' || p[1] == '+') m = 2;
            for (int i = m; p[i]; i++) if (p[i] < '0' || p[i] > '9') return 0;
            if (p[m] == 0 || strlen(p) > 5) return 0;
            strcpy(x + n, p); n += (int)strlen(p); *fmt = "0.00E+00";
            break;
        }
        else if (*p == '%' && !p[1]) pct = 1;
        else if (*p == ' ' && p[1] == '%') continue;
        else if (!strcmp(p, " \xE2\x82\xAC") || !strcmp(p, "\xE2\x82\xAC")) { cur = 1; break; }
        else return 0;
    }
    x[n] = 0;
    if (!q) return 0;
    /* a point, or a comma as people write in much of Europe; the other one, or more of the same, are thousands */
    char dec = 0;
    if (dots && commas) dec = strrchr(x, '.') > strrchr(x, ',') ? '.' : ',';
    else if (dots == 1) dec = '.';
    else if (commas == 1) { const char *c = strchr(x, ','); size_t k = strspn(c + 1, "0123456789"); dec = k == 3 && c > x && !(x[0] == '0') ? 0 : ','; }
    if ((dec == '.' ? dots : dec == ',' ? commas : 0) > 1) return 0;
    int k = 0, since = -1, sawdec = 0;
    for (int i = 0; i < n; i++) {
        if ((x[i] == '.' || x[i] == ',')) {
            if (x[i] == dec) { if (since >= 0 && since != 3) return 0; x[k++] = '.'; sawdec = 1; since = -1; }
            else { if (sawdec || (since >= 0 && since != 3) || !i) return 0; since = 0; }
        } else { x[k++] = x[i]; if (since >= 0 && x[i] >= '0' && x[i] <= '9') since++; else if (since >= 0 && since != 3) return 0; }
    }
    if (since >= 0 && since != 3) return 0;
    x[k] = 0;
    *v = strtod(x, 0);
    if (neg) *v = -*v;
    if (pct) { *v /= 100; *fmt = sawdec ? "0.00%" : "0%"; }
    else if (cur) *fmt = cur == 1 ? "\"\xE2\x82\xAC\" #,##0.00" : cur == 2 ? "\"$\"#,##0.00" : "\"\xC2\xA3\"#,##0.00";
    else if (!*fmt && ((dots && commas) || dots > 1 || commas > 1 || (commas == 1 && !dec))) *fmt = sawdec ? "#,##0.00" : "#,##0";
    (void)th;
    return 1;
}

/* ================================================================
   shell/convert.c -- Convert, the second half of the Calculator.
   v0.9.20 (Kyan, 22 Dec: "Converter will be baked into calculator under
   a convert option with all kinds"). It was an app of its own with six
   kinds; there are fourteen now.

   Every unit is a decimal: a whole number and a power of ten, so a mile
   is exactly 1609.344 m and nothing is rounded before the answer is
   shown. The sums run on 18 digits kept in whole numbers -- the kernel's
   build has no floating point -- and the answers show at most ten.

   Classic look: shell/apps2.c keeps the text Converter of v0.9.5.
   ================================================================ */
#include "types.h"
#include "string.h"

/* ── numbers: m * 10^e, m below 10^19 ─────────────────────────────── */
typedef struct { uint64_t m; int e; } sc_t;

/* x * y / 2^0 as four 32-bit words, the lowest first */
static void mul128(uint64_t x, uint64_t y, uint32_t r[4])
{
    uint64_t a0 = (uint32_t)x, a1 = x >> 32, b0 = (uint32_t)y, b1 = y >> 32;
    uint64_t p00 = a0 * b0, p01 = a0 * b1, p10 = a1 * b0, p11 = a1 * b1;
    uint64_t mid = (p00 >> 32) + (uint32_t)p01 + (uint32_t)p10;
    uint64_t hi = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
    r[0] = (uint32_t)p00; r[1] = (uint32_t)mid; r[2] = (uint32_t)hi; r[3] = (uint32_t)(hi >> 32);
}
/* r /= 10; the digit that fell off */
static uint32_t div128_10(uint32_t r[4])
{
    uint32_t rem = 0;
    for (int i = 3; i >= 0; i--) {
        /* 32 bits at a time through 16-bit halves: no 64-bit division */
        uint32_t h = (rem << 16) | (r[i] >> 16);
        uint32_t qh = h / 10u; rem = h % 10u;
        uint32_t l = (rem << 16) | (r[i] & 0xFFFFu);
        uint32_t ql = l / 10u; rem = l % 10u;
        r[i] = (qh << 16) | ql;
    }
    return rem;
}
static uint64_t div64_10(uint64_t v, uint32_t *rem)
{
    uint32_t r[4] = { (uint32_t)v, (uint32_t)(v >> 32), 0, 0 };
    uint32_t d = div128_10(r);
    if (rem) *rem = d;
    return ((uint64_t)r[1] << 32) | r[0];
}
#define SC_MAX 10000000000000000000ull      /* 10^19 */
static sc_t sc_mul(sc_t a, sc_t b)
{
    uint32_t r[4]; int e = a.e + b.e;
    mul128(a.m, b.m, r);
    uint32_t d = 0;
    while (r[3] || r[2] || (((uint64_t)r[1] << 32) | r[0]) >= SC_MAX) { d = div128_10(r); e++; }
    uint64_t m = ((uint64_t)r[1] << 32) | r[0];
    if (d >= 5) m++;
    return (sc_t){ m, e };
}
static sc_t sc_div(sc_t a, sc_t b)
{
    if (!a.m || !b.m) return (sc_t){ 0, 0 };
    /* a as large as it goes, b as small: the most digits in the answer */
    while (a.m < SC_MAX / 10u) { a.m *= 10u; a.e--; }
    for (;;) { uint32_t d; uint64_t q = div64_10(b.m, &d); if (d) break; b.m = q; b.e++; }
    /* long division, a digit at a time: the whole part, then decimals */
    uint64_t q = 0, r = 0;
    for (int i = 63; i >= 0; i--) {
        uint64_t top = r >> 63;
        r = (r << 1) | ((a.m >> i) & 1u);
        if (top || r >= b.m) { r -= b.m; q |= 1ull << i; }
    }
    int e = a.e - b.e;
    while (q < SC_MAX / 10u && r) {
        /* r * 10 / b by adding: r < b < 10^19, so r * 10 may pass 64 bits */
        uint64_t acc = 0; uint32_t dg = 0;
        for (int k = 0; k < 10; k++) {
            uint64_t was = acc; acc += r;
            if (acc < was || acc >= b.m) { acc -= b.m; dg++; }
        }
        q = q * 10u + dg; r = acc; e--;
    }
    return (sc_t){ q, e };
}

/* "12.5" -> 125, -1; 0 when it is not a number. *neg for a minus */
static int sc_parse(const char *s, sc_t *out, int *neg)
{
    sc_t v = { 0, 0 }; int any = 0, dot = 0;
    *neg = 0;
    if (*s == '-') { *neg = 1; s++; }
    for (; *s; s++) {
        if ((*s == '.' || *s == ',') && !dot) { dot = 1; continue; }
        if (*s < '0' || *s > '9') return 0;
        any = 1;
        if (v.m < SC_MAX / 100u) { v.m = v.m * 10u + (uint64_t)(*s - '0'); if (dot) v.e--; }
        else if (!dot) v.e++;
    }
    *out = v;
    return any;
}

/* at most `sig` digits, thousands in groups, no zeros at the end; very
   large and very small numbers as 1.5 x 10^12 */
static void sc_fmt(sc_t v, int neg, char *o, int sig)
{
    char d[24]; int n = 0, k = 0;
    if (!v.m) { strcpy(o, "0"); return; }
    { uint64_t m = v.m; char t[24]; int c = 0;
      while (m) { uint32_t r; m = div64_10(m, &r); t[c++] = (char)r; }
      while (c) d[n++] = t[--c]; }
    if (n > sig) {
        int up = d[sig] >= 5;
        v.e += n - sig; n = sig;
        for (int i = n - 1; up && i >= 0; i--) { if (d[i] == 9) d[i] = 0; else { d[i]++; up = 0; } }
        if (up) { for (int i = n - 1; i > 0; i--) d[i] = d[i - 1]; d[0] = 1; v.e++; }
    }
    while (n > 1 && !d[n - 1]) { n--; v.e++; }
    int point = n + v.e;                    /* digits before the point */
    if (neg) o[k++] = '-';
    if (point > 15 || point < -6) {
        int x = point - 1;
        o[k++] = (char)('0' + d[0]);
        if (n > 1) { o[k++] = '.'; for (int i = 1; i < n && i < 8; i++) o[k++] = (char)('0' + d[i]); }
        strcpy(o + k, " x 10^"); k += 6;
        if (x < 0) { o[k++] = '-'; x = -x; }
        if (x >= 10) o[k++] = (char)('0' + x / 10 % 10);
        o[k++] = (char)('0' + x % 10); o[k] = 0;
        return;
    }
    if (point <= 0) { o[k++] = '0'; o[k++] = '.'; for (int i = point; i < 0; i++) o[k++] = '0'; for (int i = 0; i < n; i++) o[k++] = (char)('0' + d[i]); }
    else {
        for (int i = 0; i < point; i++) {
            if (i && (point - i) % 3 == 0) o[k++] = ',';
            o[k++] = (char)('0' + (i < n ? d[i] : 0));
        }
        if (point < n) { o[k++] = '.'; for (int i = point; i < n; i++) o[k++] = (char)('0' + d[i]); }
    }
    o[k] = 0;
}

/* ── the units ────────────────────────────────────────────────────── */
/* one of these is m * 10^e of the kind's base; how: 0 so, 1 upside down
   (litres per 100 km: 100 / km per litre) */
typedef struct { const char *name, *sym; uint64_t m; int e; uint8_t how; } cunit_t;
typedef struct { const char *name; const cunit_t *u; int n, start; } ckind_t;

static const cunit_t c_len[] = {
    { "Millimetres", "mm", 1, -3, 0 }, { "Centimetres", "cm", 1, -2, 0 }, { "Metres", "m", 1, 0, 0 }, { "Kilometres", "km", 1, 3, 0 },
    { "Inches", "in", 254, -4, 0 }, { "Feet", "ft", 3048, -4, 0 }, { "Yards", "yd", 9144, -4, 0 }, { "Miles", "mi", 1609344, -3, 0 },
    { "Nautical miles", "nmi", 1852, 0, 0 }, { "Micrometres", "um", 1, -6, 0 }, { "Nanometres", "nm", 1, -9, 0 },
    { "Light years", "ly", 94607304725808ull, 2, 0 } };
static const cunit_t c_area[] = {
    { "Square centimetres", "cm2", 1, -4, 0 }, { "Square metres", "m2", 1, 0, 0 }, { "Hectares", "ha", 1, 4, 0 }, { "Square kilometres", "km2", 1, 6, 0 },
    { "Square inches", "in2", 64516, -8, 0 }, { "Square feet", "ft2", 9290304, -8, 0 }, { "Square yards", "yd2", 83612736, -8, 0 },
    { "Acres", "ac", 40468564224ull, -7, 0 }, { "Square miles", "mi2", 2589988110336ull, -6, 0 },
    { "Football pitches", "", 7140, 0, 0 } };
static const cunit_t c_vol[] = {
    { "Millilitres", "ml", 1, -3, 0 }, { "Centilitres", "cl", 1, -2, 0 }, { "Litres", "l", 1, 0, 0 }, { "Cubic metres", "m3", 1, 3, 0 },
    { "Teaspoons (5 ml)", "tsp", 5, -3, 0 }, { "Tablespoons (15 ml)", "tbsp", 15, -3, 0 },
    { "Cups (US)", "cup", 2365882365ull, -10, 0 }, { "Pints (UK)", "pt", 56826125, -8, 0 }, { "Pints (US)", "pt", 473176473, -9, 0 },
    { "Gallons (UK)", "gal", 454609, -5, 0 }, { "Gallons (US)", "gal", 3785411784ull, -9, 0 },
    { "Fluid ounces (UK)", "fl oz", 284130625, -10, 0 }, { "Fluid ounces (US)", "fl oz", 295735295625ull, -13, 0 } };
static const cunit_t c_mass[] = {
    { "Milligrams", "mg", 1, -6, 0 }, { "Grams", "g", 1, -3, 0 }, { "Kilograms", "kg", 1, 0, 0 }, { "Tonnes", "t", 1, 3, 0 },
    { "Ounces", "oz", 28349523125ull, -12, 0 }, { "Pounds", "lb", 45359237, -8, 0 }, { "Stone", "st", 635029318, -8, 0 },
    { "Tons (US)", "ton", 90718474, -5, 0 }, { "Carats", "ct", 2, -4, 0 } };
static const cunit_t c_temp[] = { { "Celsius", "\xB0" "C", 0, 0, 0 }, { "Fahrenheit", "\xB0" "F", 0, 0, 0 }, { "Kelvin", "K", 0, 0, 0 } };
static const cunit_t c_speed[] = {
    { "Kilometres per hour", "km/h", 1, 0, 0 }, { "Metres per second", "m/s", 36, -1, 0 }, { "Miles per hour", "mph", 1609344, -6, 0 },
    { "Knots", "kn", 1852, -3, 0 }, { "Feet per second", "ft/s", 109728, -5, 0 }, { "Mach (sea level)", "", 122508, -2, 0 } };
static const cunit_t c_time[] = {
    { "Milliseconds", "ms", 1, -3, 0 }, { "Seconds", "s", 1, 0, 0 }, { "Minutes", "min", 60, 0, 0 }, { "Hours", "h", 3600, 0, 0 },
    { "Days", "d", 86400, 0, 0 }, { "Weeks", "wk", 604800, 0, 0 }, { "Months (30.44 days)", "", 26297460, -1, 0 }, { "Years (365.25 days)", "", 31557600, 0, 0 } };
static const cunit_t c_data[] = {
    { "Bits", "bit", 125, -3, 0 }, { "Bytes", "B", 1, 0, 0 },
    { "Kilobytes (1000)", "kB", 1, 3, 0 }, { "Megabytes (1000)", "MB", 1, 6, 0 }, { "Gigabytes (1000)", "GB", 1, 9, 0 }, { "Terabytes (1000)", "TB", 1, 12, 0 },
    { "Kibibytes (1024)", "KiB", 1024, 0, 0 }, { "Mebibytes (1024)", "MiB", 1048576, 0, 0 }, { "Gibibytes (1024)", "GiB", 1073741824, 0, 0 },
    { "Tebibytes (1024)", "TiB", 1099511627776ull, 0, 0 } };
static const cunit_t c_rate[] = {
    { "Kilobits per second", "kbit/s", 1, 3, 0 }, { "Megabits per second", "Mbit/s", 1, 6, 0 }, { "Gigabits per second", "Gbit/s", 1, 9, 0 },
    { "Kilobytes per second", "kB/s", 8, 3, 0 }, { "Megabytes per second", "MB/s", 8, 6, 0 }, { "Gigabytes per second", "GB/s", 8, 9, 0 } };
static const cunit_t c_energy[] = {
    { "Joules", "J", 1, 0, 0 }, { "Kilojoules", "kJ", 1, 3, 0 }, { "Calories", "cal", 4184, -3, 0 }, { "Kilocalories (food)", "kcal", 4184, 0, 0 },
    { "Watt hours", "Wh", 36, 2, 0 }, { "Kilowatt hours", "kWh", 36, 5, 0 }, { "British thermal units", "BTU", 105505585262ull, -8, 0 } };
static const cunit_t c_power[] = {
    { "Watts", "W", 1, 0, 0 }, { "Kilowatts", "kW", 1, 3, 0 }, { "Megawatts", "MW", 1, 6, 0 },
    { "Horsepower (metric, pk)", "pk", 73549875, -5, 0 }, { "Horsepower (UK, US)", "hp", 74569987158ull, -8, 0 } };
static const cunit_t c_press[] = {
    { "Pascals", "Pa", 1, 0, 0 }, { "Hectopascals", "hPa", 1, 2, 0 }, { "Kilopascals", "kPa", 1, 3, 0 }, { "Bar", "bar", 1, 5, 0 },
    { "PSI", "psi", 6894757293ull, -6, 0 }, { "Atmospheres", "atm", 101325, 0, 0 }, { "Millimetres of mercury", "mmHg", 133322387, -6, 0 } };
static const cunit_t c_angle[] = {
    { "Degrees", "\xB0", 1, 0, 0 }, { "Radians", "rad", 5729577951308232088ull, -17, 0 }, { "Gradians", "gon", 9, -1, 0 },
    { "Arc minutes", "'", 1666666666666666667ull, -20, 0 }, { "Arc seconds", "\"", 2777777777777777778ull, -22, 0 }, { "Turns", "", 360, 0, 0 } };
static const cunit_t c_fuel[] = {
    { "Kilometres per litre", "km/l", 1, 0, 0 }, { "Litres per 100 km", "l/100 km", 1, 2, 1 },
    { "Miles per gallon (UK)", "mpg", 3540061899346471ull, -16, 0 }, { "Miles per gallon (US)", "mpg", 4251437074976321ull, -16, 0 } };
static const cunit_t c_base[] = { { "Decimal", "10", 10, 0, 0 }, { "Hexadecimal", "16", 16, 0, 0 }, { "Binary", "2", 2, 0, 0 }, { "Octal", "8", 8, 0, 0 } };

#define KIND(n, a, st) { n, a, (int)(sizeof a / sizeof a[0]), st }
static const ckind_t kinds[] = {
    KIND("Length", c_len, 3),       KIND("Weight", c_mass, 2),     KIND("Temperature", c_temp, 0),
    KIND("Volume", c_vol, 2),       KIND("Area", c_area, 1),       KIND("Speed", c_speed, 0),
    KIND("Time", c_time, 3),        KIND("Data size", c_data, 4),  KIND("Data speed", c_rate, 1),
    KIND("Energy", c_energy, 5),    KIND("Power", c_power, 1),     KIND("Pressure", c_press, 3),
    KIND("Angle", c_angle, 0),      KIND("Fuel use", c_fuel, 1),   KIND("Number bases", c_base, 0),
};
#define NKINDS ((int)(sizeof kinds / sizeof kinds[0]))

/* whole numbers in base b */
static int base_parse(const char *s, uint32_t b, uint64_t *out)
{
    uint64_t v = 0; int any = 0;
    for (; *s; s++) {
        uint32_t d = *s >= '0' && *s <= '9' ? (uint32_t)(*s - '0') : (*s | 32) >= 'a' && (*s | 32) <= 'f' ? (uint32_t)((*s | 32) - 'a' + 10) : 99;
        uint64_t most = b == 10 ? div64_10(0xFFFFFFFFFFFFFFFFull - d, 0) : (0xFFFFFFFFFFFFFFFFull - d) >> (b == 2 ? 1 : b == 8 ? 3 : 4);
        if (d >= b || v > most) return 0;
        v = v * b + d; any = 1;
    }
    *out = v;
    return any;
}
static void base_fmt(uint64_t v, uint32_t b, char *o)
{
    char t[70]; int n = 0, k = 0, grp = b == 2 || b == 16 ? 4 : 3;
    do {
        uint32_t d;
        if (b == 10) v = div64_10(v, &d);
        else { int sh = b == 2 ? 1 : b == 8 ? 3 : 4; d = (uint32_t)v & (b - 1); v >>= sh; }
        t[n++] = "0123456789ABCDEF"[d];
    } while (v);
    while (n) { o[k++] = t[--n]; if (n && n % grp == 0) o[k++] = b == 10 ? ',' : ' '; }
    o[k] = 0;
}

/* `text` in unit `from` of kind k, in unit `to`. 0 when the text is not a
   number there. o: at least 96 characters. */
int convert_text(int k, int from, int to, const char *text, char *o)
{
    const ckind_t *K = &kinds[k];
    if (K->u == c_base) {
        uint64_t v;
        if (!base_parse(text, (uint32_t)K->u[from].m, &v)) return 0;
        base_fmt(v, (uint32_t)K->u[to].m, o);
        return 1;
    }
    sc_t v; int neg;
    if (!sc_parse(text, &v, &neg)) return 0;
    if (K->u == c_temp) {
        /* in millionths of a degree, through Celsius */
        int64_t x = 0;
        while (v.e < -6) { uint32_t d; v.m = div64_10(v.m, &d); v.e++; }
        while (v.e > -6) { if (v.m > 100000000000000ull) return 0; v.m *= 10u; v.e--; }
        if (v.m > 1000000000000000ull) return 0;
        x = neg ? -(int64_t)v.m : (int64_t)v.m;
        sc_t q; int n2;
        if (from == 1) { x = (x - 32000000) * 5; n2 = x < 0; q = sc_div((sc_t){ (uint64_t)(n2 ? -x : x), 0 }, (sc_t){ 9, 0 });
                         while (q.e < 0) { uint32_t d; q.m = div64_10(q.m, &d); if (q.e == -1 && d >= 5) q.m++; q.e++; }
                         while (q.e > 0) { q.m *= 10u; q.e--; }
                         x = n2 ? -(int64_t)q.m : (int64_t)q.m; }
        if (from == 2) x -= 273150000;
        if (to == 1) { x = x * 9; n2 = x < 0; q = sc_div((sc_t){ (uint64_t)(n2 ? -x : x), 0 }, (sc_t){ 5, 0 });
                       while (q.e < 0) { uint32_t d; q.m = div64_10(q.m, &d); if (q.e == -1 && d >= 5) q.m++; q.e++; }
                       while (q.e > 0) { q.m *= 10u; q.e--; }
                       x = (n2 ? -(int64_t)q.m : (int64_t)q.m) + 32000000; }
        if (to == 2) x += 273150000;
        n2 = x < 0;
        /* a place less than the sums keep, so 0.1 comes back as 0.1 */
        uint64_t a = ((uint64_t)(n2 ? -x : x) + 5u); uint32_t d; a = div64_10(a, &d);
        sc_fmt((sc_t){ a, -5 }, n2 && a, o, 15);
        return 1;
    }
    const cunit_t *f = &K->u[from], *t = &K->u[to];
    if (from == to) { sc_fmt(v, neg, o, 12); return 1; }
    sc_t fu = { f->m, f->e }, tu = { t->m, t->e };
    v = f->how ? sc_div(fu, v) : sc_mul(v, fu);
    v = t->how ? sc_div(tu, v) : sc_div(v, tu);
    sc_fmt(v, neg, o, 10);
    return 1;
}

#ifndef HOST_TEST
#include "keys.h"
#include "vga.h"
#include "wm.h"
#include "pxui.h"
extern int clip_set(const char *s, int n);
extern int clip_get(char *out, int max);
extern int keyboard_mods(void);

static int  cv_kind, cv_from = -1, cv_top, cv_ktop;
static char cv_val[48] = "1";
static int  cv_fresh = 1;                 /* the first key typed replaces the 1 */

static void kind_set(int k)
{
    if (k == cv_kind && cv_from >= 0) return;
    if ((kinds[k].u == c_base) != (kinds[cv_kind].u == c_base)) { strcpy(cv_val, kinds[k].u == c_base ? "255" : "1"); cv_fresh = 1; }
    if (cv_val[0] == '-' && kinds[k].u != c_temp) memmove(cv_val, cv_val + 1, strlen(cv_val));
    cv_kind = k; cv_from = kinds[k].start; cv_top = 0;
}

/* a frame of the Convert half in (x, y, w, h), and its keys and clicks.
   The caller has pxui_begin() open. */
void convert_frame(int x, int y, int w, int h, pxui_in_t *in, uint32_t bg, uint32_t card, uint32_t tx, uint32_t mu, uint32_t acc)
{
    const pxui_theme_t *t = pxui_theme();
    int fp = t->px, lh = px_text_h(fp, 0), key = in->key;
    if (cv_from < 0) { cv_kind = 0; cv_from = kinds[0].start; }

    /* keys */
    if (key == '\t') { kind_set((cv_kind + ((keyboard_mods() & KMOD_SHIFT) ? NKINDS - 1 : 1)) % NKINDS); }
    else if (key == KEY_UP && cv_from > 0) cv_from--;
    else if (key == KEY_DOWN && cv_from < kinds[cv_kind].n - 1) cv_from++;
    else if (key == '\b' || key == 127) { int l = (int)strlen(cv_val); if (cv_fresh) l = 0; cv_fresh = 0; if (l) l--; cv_val[l] = 0; }
    else if (key == KEY_DEL) { cv_val[0] = 0; cv_fresh = 0; }
    else if (key == 0x16 && (keyboard_mods() & KMOD_CTRL)) {
        char p[48]; int n = clip_get(p, sizeof p - 1), k = 0;
        for (int i = 0; i < n && k < 40; i++) if ((p[i] >= '0' && p[i] <= '9') || p[i] == '.' || p[i] == '-') cv_val[k++] = p[i];
        cv_val[k] = 0; cv_fresh = 0;
    }
    else if (key > 0 && key < 127) {
        const ckind_t *K = &kinds[cv_kind];
        int num = key >= '0' && key <= '9', ok = num;
        if (K->u == c_base) ok = (num && (uint32_t)(key - '0') < K->u[cv_from].m) || (K->u[cv_from].m == 16 && (key | 32) >= 'a' && (key | 32) <= 'f');
        else if (key == '.' || key == ',') { key = '.'; ok = cv_fresh || !strchr(cv_val, '.'); }
        else if (key == '-') ok = K->u == c_temp && (cv_fresh || !cv_val[0]);
        if (ok) {
            if (cv_fresh) cv_val[0] = 0;
            cv_fresh = 0;
            int l = (int)strlen(cv_val);
            if (l < (K->u == c_base ? 40 : 18)) { cv_val[l] = (char)key; cv_val[l + 1] = 0; }
        }
    }

    /* the kinds, down the left */
    int kw = fp * 10; if (kw > w * 2 / 5) kw = w * 2 / 5;
    int kh = lh + 12, kvis = h / kh, over_k = in->in && in->mx >= x && in->mx < x + kw && in->my >= y && in->my < y + h;
    if (in->wheel && over_k) cv_ktop -= in->wheel;
    static int shown = -1;
    if (shown != cv_kind) { shown = cv_kind; if (cv_kind < cv_ktop) cv_ktop = cv_kind; if (cv_kind >= cv_ktop + kvis) cv_ktop = cv_kind - kvis + 1; }
    if (cv_ktop > NKINDS - kvis) cv_ktop = NKINDS - kvis;
    if (cv_ktop < 0) cv_ktop = 0;
    for (int i = cv_ktop, yy = y; i < NKINDS && yy + kh <= y + h; i++, yy += kh) {
        prect_t r = { x, yy, kw - 8, kh - 3 };
        int ov = pxui_hit(r, in), on = i == cv_kind;
        uint32_t b = on ? acc : ov ? card : bg;
        if (b != bg) px_round(r.x, r.y, r.w, r.h, 8, b, bg);
        px_text(r.x + 10, r.y + (r.h - lh) / 2, kinds[i].name, fp, on, on ? 0xffffffu : tx, b, r.w - 14);
        if (ov && in->released) { kind_set(i); shown = -1; }
    }

    /* the number and its unit */
    const ckind_t *K = &kinds[cv_kind];
    int rx = x + kw + 6, rw = w - kw - 6, big = 32;
    int ch = px_text_h(big, 1) + lh + 22;
    px_round(rx, y, rw, ch, 14, card, bg);
    { char ex[96]; int bad = cv_val[0] && !convert_text(cv_kind, cv_from, cv_from, cv_val, ex);
      const char *s = cv_val[0] ? cv_val : "0";
      while (big > 16 && px_text_w(s, big, 1) > rw - 40) big -= 4;
      int tw = px_text(rx + 16, y + 10, s, big, 1, cv_val[0] ? tx : mu, card, rw - 36);
      px_fill(rx + 18 + (cv_val[0] ? tw : 0), y + 14, 2, px_text_h(big, 1) - 8, acc);
      px_text(rx + 16, y + ch - lh - 10, bad ? "That does not fit here" : K->u[cv_from].name, fp, 0, bad ? 0xff453au : mu, card, rw - 32); }

    /* every other unit */
    int uy = y + ch + 8, uh = lh + 14, vis = (y + h - uy) / uh;
    int over = in->in && in->mx >= rx && in->my >= uy;
    if (in->wheel && over) cv_top -= in->wheel;
    if (key == KEY_UP || key == KEY_DOWN) { if (cv_from < cv_top) cv_top = cv_from; if (cv_from >= cv_top + vis) cv_top = cv_from - vis + 1; }
    if (cv_top > K->n - vis) cv_top = K->n - vis;
    if (cv_top < 0) cv_top = 0;
    for (int i = cv_top, yy = uy; i < K->n && yy + uh <= y + h; i++, yy += uh) {
        prect_t r = { rx, yy, rw, uh - 4 };
        int ov = pxui_hit(r, in), on = i == cv_from;
        uint32_t b = on ? acc : ov ? card : bg;
        char o[96]; int ok = convert_text(cv_kind, cv_from, i, cv_val[0] ? cv_val : "0", o);
        if (b != bg) px_round(r.x, r.y, r.w, r.h, 8, b, bg);
        else px_fill(r.x + 10, r.y + r.h + 1, r.w - 20, 1, card);
        if (!ok) strcpy(o, "-");
        if (K->u[i].sym[0] && K->u != c_base && ok) { strcat(o, " "); strcat(o, K->u[i].sym); }
        int vw = px_text_w(o, fp, 1), mv = rw * 6 / 10; if (vw > mv) vw = mv;
        px_text(r.x + 12, r.y + (r.h - lh) / 2, K->u[i].name, fp, 0, on ? 0xffffffu : mu, b, rw - vw - 34);
        px_text(r.x + rw - 12 - vw, r.y + (r.h - lh) / 2, o, fp, 1, on ? 0xffffffu : tx, b, mv);
        if (ov && in->released) { cv_from = i; if (K->u == c_base) { strcpy(cv_val, "1"); cv_fresh = 1; } }
        if (ov && in->right && ok) { char c2[96]; convert_text(cv_kind, cv_from, i, cv_val[0] ? cv_val : "0", c2); clip_set(c2, (int)strlen(c2));
                                     extern void toast_info(const char *m); toast_info("Copied"); }
    }
    if (K->n > vis && vis > 0) {                                    /* there is more */
        int th = (y + h - uy) * vis / K->n, ty = uy + (y + h - uy - th) * cv_top / (K->n - vis);
        px_round(rx + rw - 4, ty, 3, th, 1, mu, bg);
    }
}
#endif

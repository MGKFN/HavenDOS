/* test_convert.c -- the Calculator's Convert half (shell/convert.c).
   Its sums are decimal numbers kept in whole numbers, so the known
   answers must come out exact, and there and back must land where it
   started, for every pair of units in every kind. */
#define HOST_TEST 1
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>
#include "../shell/convert.c"

static int total, fails;
static void eq(const char *what, const char *got, const char *want)
{
    total++;
    if (strcmp(got, want)) { fails++; printf("    FAIL %s: got '%s', want '%s'\n", what, got, want); }
}
static int kind(const char *n) { for (int i = 0; i < NKINDS; i++) if (!strcmp(kinds[i].name, n)) return i; return -1; }
static int unit(int k, const char *n) { for (int i = 0; i < kinds[k].n; i++) if (!strncmp(kinds[k].u[i].name, n, strlen(n))) return i; return -1; }
static void c(const char *kn, const char *v, const char *a, const char *b, const char *want)
{
    char o[96] = "(no)", w[120]; int k = kind(kn);
    if (!convert_text(k, unit(k, a), unit(k, b), v, o)) strcpy(o, "(no)");
    snprintf(w, sizeof w, "%s %s in %s", v, a, b);
    eq(w, o, want);
}

int main(void)
{
    c("Length", "1", "Miles", "Kilometres", "1.609344");
    c("Length", "1", "Miles", "Millimetres", "1,609,344");
    c("Length", "5.5", "Feet", "Centimetres", "167.64");
    c("Length", "1", "Metres", "Inches", "39.37007874");
    c("Length", "1", "Light years", "Kilometres", "9,460,730,473,000");
    c("Length", "1", "Nanometres", "Light years", "1.0570008 x 10^-25");
    c("Weight", "1", "Pounds", "Grams", "453.59237");
    c("Weight", "80", "Kilograms", "Stone", "12.59784355");
    c("Temperature", "100", "Celsius", "Fahrenheit", "212");
    c("Temperature", "-40", "Celsius", "Fahrenheit", "-40");
    c("Temperature", "0", "Fahrenheit", "Celsius", "-17.77778");
    c("Temperature", "0", "Kelvin", "Celsius", "-273.15");
    c("Temperature", "36.6", "Celsius", "Fahrenheit", "97.88");
    c("Volume", "1", "Gallons (US)", "Litres", "3.785411784");
    c("Volume", "1", "Pints (UK)", "Millilitres", "568.26125");
    c("Area", "1", "Acres", "Square metres", "4,046.856422");
    c("Area", "1", "Hectares", "Square feet", "107,639.1042");
    c("Speed", "100", "Kilometres per hour", "Metres per second", "27.77777778");
    c("Speed", "60", "Miles per hour", "Kilometres per hour", "96.56064");
    c("Time", "1", "Weeks", "Minutes", "10,080");
    c("Data size", "1", "Terabytes", "Gibibytes", "931.3225746");
    c("Data size", "8", "Bits", "Bytes", "1");
    c("Data speed", "100", "Megabits", "Megabytes", "12.5");
    c("Energy", "1", "Kilowatt hours", "Kilocalories", "860.4206501");
    c("Power", "100", "Kilowatts", "Horsepower (metric", "135.9621617");
    c("Pressure", "2.2", "Bar", "PSI", "31.9083023");
    c("Angle", "180", "Degrees", "Radians", "3.141592654");
    c("Fuel use", "5", "Litres per 100 km", "Kilometres per litre", "20");
    c("Fuel use", "20", "Kilometres per litre", "Litres per 100 km", "5");
    c("Fuel use", "7", "Litres per 100 km", "Miles per gallon (US)", "33.60208333");
    c("Number bases", "255", "Decimal", "Hexadecimal", "FF");
    c("Number bases", "ff", "Hexadecimal", "Binary", "1111 1111");
    c("Number bases", "18446744073709551615", "Decimal", "Hexadecimal", "FFFF FFFF FFFF FFFF");
    c("Number bases", "12", "Binary", "Decimal", "(no)");
    c("Length", "abc", "Miles", "Metres", "(no)");
    c("Length", "0", "Miles", "Metres", "0");
    c("Fuel use", "0", "Litres per 100 km", "Kilometres per litre", "0");

    /* against the machine's own arithmetic, and there and back */
    static const char *const vals[] = { "1", "3.75", "12345.678", "0.001", "999999" };
    int pairs = 0, off = 0, back = 0;
    for (int k = 0; k < NKINDS; k++) {
        if (kinds[k].u == c_base || kinds[k].u == c_temp) continue;
        for (int a = 0; a < kinds[k].n; a++) for (int b = 0; b < kinds[k].n; b++) for (int v = 0; v < 5; v++) {
            char o[96], p[96], q[96]; const cunit_t *A = &kinds[k].u[a], *B = &kinds[k].u[b];
            long double x = strtold(vals[v], 0), fa = A->m, fb = B->m;
            for (int i = 0; i < A->e; i++) fa *= 10; for (int i = 0; i > A->e; i--) fa /= 10;
            for (int i = 0; i < B->e; i++) fb *= 10; for (int i = 0; i > B->e; i--) fb /= 10;
            long double base = A->how ? fa / x : x * fa, want = B->how ? fb / base : base / fb;
            pairs++;
            if (!convert_text(k, a, b, vals[v], o)) { off++; continue; }
            char *d = p; long double e10 = 1; char *t = strstr(o, " x 10^");
            if (t) { int e = atoi(t + 6); *t = 0; while (e > 0) { e10 *= 10; e--; } while (e < 0) { e10 /= 10; e++; } }
            for (char *s = o; *s; s++) if (*s != ',') *d++ = *s;
            *d = 0;
            long double got = strtold(p, 0) * e10, r = got / want;
            if (r < 0.9999999L || r > 1.0000001L) { off++; if (off < 5) printf("    %s %s -> %s: %s, want %Lg\n", vals[v], A->name, B->name, o, want); }
            if (!t && convert_text(k, b, a, p, q)) {
                long double z = 0; char m[96]; d = m; for (char *s = q; *s && *s != 'x'; s++) if (*s != ',' && *s != ' ') *d++ = *s; *d = 0;
                z = strtold(m, 0); r = z / x;
                if (strstr(q, "x 10") == 0 && (r < 0.999999L || r > 1.000001L)) back++;
            }
        }
    }
    char w[16]; snprintf(w, sizeof w, "%d", off); eq("every pair agrees with floating point", w, "0");
    snprintf(w, sizeof w, "%d", back); eq("every pair comes back", w, "0");
    total++; if (pairs < 2000) { fails++; printf("    FAIL only %d pairs\n", pairs); }
    printf("  %d pairs of units\n  %d/%d passed\n", pairs, total - fails, total);
    return fails ? 1 : 0;
}

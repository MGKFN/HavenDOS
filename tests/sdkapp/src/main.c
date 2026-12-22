/* The SDK's C library, checked from inside an app. tests/test_apploader.c
   loads this with the kernel's own loader and counts its answers. */
#include <haven.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <setjmp.h>
#include <time.h>

HV_STACK(300 * 1024);
static int bad, all;
#define T(x) do { all++; if (!(x)) { bad++; hv_log("BAD line %d: %s", __LINE__, #x); } } while (0)
static int fmt(const char *want, const char *f, ...)
{
    char b[200]; va_list ap;
    va_start(ap, f); int n = vsnprintf(b, sizeof b, f, ap); va_end(ap);
    if (strcmp(b, want)) hv_log("printf(\"%s\") gave [%s], not [%s]", f, b, want);
    return !strcmp(b, want) && n == (int)strlen(want);
}
static int near(double a, double b) { double d = a - b; return (d < 0 ? -d : d) < 1e-9 * (1 + fabs(b)); }
static int cmpi(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }
static const char *const table[] = { "relocated", "pointers" };     /* needs the loader to fix addresses */
static int (*const fns[])(const void *, const void *) = { cmpi };
static char zeros[100000];
static jmp_buf jb;
static int left;
static void at_end(void) { left = 1; hv_log("atexit ran"); }

int main(int argc, char **argv)
{
    T(argc == 1 && argv[0] && !argv[1]);
    T(!strcmp(table[1], "pointers") && fns[0] == cmpi);
    int z = 0; for (unsigned i = 0; i < sizeof zeros; i++) z |= zeros[i];
    T(!z);
    char deep[200 * 1024]; memset(deep, 7, sizeof deep); T(deep[1000] == 7 && deep[sizeof deep - 1] == 7);

    T(fmt("-42 +42 0042 42   |", "%d %+d %04d %-5d|", -42, 42, 42, 42));
    T(fmt("ff 0XFF 377 7fffffff", "%x %#X %o %x", 255, 255, 255, 0x7fffffff));
    T(fmt("-9223372036854775807 18446744073709551615", "%lld %llu", -9223372036854775807ll, 18446744073709551615ull));
    T(fmt("abc   abc|ab|x%", "%s %5s|%.2s|%c%%", "abc", "abc", "abc", 'x'));
    T(fmt("3.14 003.1 -0.500000 100", "%.2f %05.1f %f %.0f", 3.14159, 3.14159, -0.5, 99.9));
    T(fmt("1.500000e+10 1e-05 0.0001 123456 1.23457e+06", "%e %g %g %g %g", 1.5e10, 0.00001, 0.0001, 123456.0, 1234567.0));
    T(fmt("00012 [  7] [7  ]", "%.5d [%*d] [%-*d]", 12, 3, 7, 3, 7));
    T(fmt("5 123456789 65535", "%zu %ld %hu", (size_t)5, 123456789l, 65535));

    int a = 0, b = 0, n = 0; char w[20]; float fl; double db;
    T(sscanf("12 0x1f hello, 3.5", "%d %i %[a-z], %f", &a, &b, w, &fl) == 4 && a == 12 && b == 31 && !strcmp(w, "hello") && fl == 3.5f);
    T(sscanf("key=\"some value\" 7", "%19[^=]=\"%*[^\"]\" %d%n", w, &a, &n) == 2 && a == 7 && n == 18);
    T(sscanf("-2.5e2", "%lf", &db) == 1 && db == -250);
    T(strtol("-0x10", 0, 0) == -16 && atoi(" 99x") == 99 && strtoul("777", 0, 8) == 511 && near(atof("0.001"), 0.001));

    volatile long long big = 1000000000000ll, seven = 7; volatile unsigned long long ub = 0xFFFFFFFFFFFFFFFFull, ud = 0x100000001ull;
    T(big / seven == 142857142857ll && big % seven == 1 && -big / seven == -142857142857ll && -big % seven == -1);
    T(ub / ud == 0xFFFFFFFFull && ub % ud == 0 && ub / 10 == 1844674407370955161ull);

    T(near(sin(1), 0.8414709848078965) && near(cos(1), 0.5403023058681398) && near(tan(1), 1.5574077246549022));
    T(near(atan2(-1, -1), -2.356194490192345) && near(asin(0.5), 0.5235987755982989) && near(acos(-1), M_PI));
    T(near(exp(1), M_E) && near(log(10), 2.302585092994046) && near(pow(2, 0.5), M_SQRT2) && pow(-2, 3) == -8 && near(log10(1000), 3));
    T(floor(-1.5) == -2 && ceil(-1.5) == -1 && round(2.5) == 3 && fmod(7.5, 2) == 1.5 && sqrt(81) == 9 && ldexp(3, 4) == 48);
    T(near(sin(1e8), 0.9316390271097260));

    char s[64] = "one,two;;three"; char *t = strtok(s, ",;");
    T(!strcmp(t, "one") && !strcmp(strtok(0, ",;"), "two") && !strcmp(strtok(0, ",;"), "three") && !strtok(0, ",;"));
    T(strstr("haystack", "st") && !strstr("haystack", "sx") && !strcasecmp("HaVen", "hAvEN") && strrchr("a.b.c", '.')[1] == 'c');
    char m[] = "0123456789abcdefghij"; memmove(m + 3, m, 15); T(!memcmp(m, "0120123456789abcde", 18));
    memmove(m, m + 3, 15); T(!memcmp(m, "0123456789abcde", 15));

    static int v[1000]; srand(5); for (int i = 0; i < 1000; i++) v[i] = rand() % 5000;
    qsort(v, 1000, sizeof v[0], cmpi); int ok = 1; for (int i = 1; i < 1000; i++) if (v[i - 1] > v[i]) ok = 0;
    T(ok); T(bsearch(&v[500], v, 1000, sizeof v[0], cmpi) != 0);

    /* malloc: a few thousand random steps, every block keeps its bytes */
    static unsigned char *p[200]; static unsigned sz[200]; ok = 1;
    for (int step = 0; step < 20000; step++) {
        int i = rand() % 200;
        if (p[i]) {
            for (unsigned k = 0; k < sz[i]; k += 97) if (p[i][k] != (unsigned char)i) ok = 0;
            if (rand() % 3 == 0) {
                unsigned ns = (unsigned)rand() % 9000 + 1; p[i] = realloc(p[i], ns); if (!p[i]) { ok = 0; break; }
                memset(p[i], i, ns); sz[i] = ns;
            } else { free(p[i]); p[i] = 0; }
        } else { sz[i] = rand() % 50 ? (unsigned)rand() % 3000 + 1 : (unsigned)rand() % 300000 + 1; p[i] = malloc(sz[i]); if (!p[i] || ((uintptr_t)p[i] & 15)) { ok = 0; break; } memset(p[i], i, sz[i]); }
    }
    T(ok); for (int i = 0; i < 200; i++) free(p[i]);
    void *whole = malloc(7 * 1024 * 1024); T(whole != 0); free(whole);

    FILE *f = fopen("t.txt", "w"); T(f != 0);
    fprintf(f, "line %d\nsecond\n", 1); T(ftell(f) == 14); fclose(f);
    f = fopen("t.txt", "r+"); char l[40];
    T(fgets(l, sizeof l, f) && !strcmp(l, "line 1\n") && fgetc(f) == 's' && ungetc('s', f) == 's' && fgets(l, sizeof l, f) && !strcmp(l, "second\n"));
    T(!fgets(l, sizeof l, f) && feof(f)); fseek(f, -7, SEEK_END); fputs("SECOND", f); fclose(f);
    int size; char *whole2 = hv_load("t.txt", &size); T(whole2 && size == 14 && !strcmp(whole2, "line 1\nSECOND\n")); free(whole2);
    T(rename("t.txt", "u.txt") == 0 && !fopen("t.txt", "r") && remove("u.txt") == 0 && !fopen("u.txt", "rb"));

    int r = setjmp(jb); if (!r) longjmp(jb, 5); T(r == 5);
    time_t tt = 86400ll * 59 + 3661; struct tm *tm = localtime(&tt); T(tm->tm_mon == 2 && tm->tm_mday == 1 && tm->tm_hour == 1 && tm->tm_min == 1 && tm->tm_sec == 1 && tm->tm_wday == 0);
    hv_image *im = hv_image_load("icon.png"); T(im && im->w == 256 && im->h == 256 && (im->px[128 * 256 + 128] >> 24) == 255 && (im->px[0] >> 24) == 0); hv_image_free(im);

    atexit(at_end);
    printf("%d of %d\n", all - bad, all);
    exit(bad ? 1 : 0);
}

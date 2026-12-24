/* tests/test_ziparc.c -- shell/ziparc.c without HavenDOS:
     test_ziparc read FILE DIR      every entry to DIR (the names it would use)
     test_ziparc make OUT NAME...   a zip of these files
     test_ziparc names              the names
   tests/ziparc_judge.py makes the zips with Python's zipfile and reads ours with it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define ZIP_TEST
void *kmalloc(size_t n) { return malloc(n); }
void kfree(void *p) { free(p); }
#include "../shell/ziparc.c"
static uint8_t *slurp(const char *p, uint32_t *n)
{
    FILE *f = fopen(p, "rb"); if (!f) return 0;
    fseek(f, 0, SEEK_END); *n = (uint32_t)ftell(f); rewind(f);
    uint8_t *b = malloc(*n ? *n : 1); if (fread(b, 1, *n, f) != *n) return 0; fclose(f); return b;
}
static const char *name(const char *s, int utf8)
{
    static char o[224]; zipent_t e; memset(&e, 0, sizeof e);
    e.nlen = (uint16_t)strlen(s); e.utf8 = (uint8_t)utf8;
    return zip_path((const uint8_t *)s, &e, o, sizeof o) ? o : "-";
}
int main(int c, char **v)
{
    if (c > 1 && !strcmp(v[1], "names")) {
        static const struct { const char *in; int utf8; const char *want; } T[] = {
            { "a/b.txt", 0, "a/b.txt" }, { "a\\b.txt", 0, "a/b.txt" }, { "../x", 0, "-" }, { "a/../../x", 0, "-" }, { "a/..", 0, "-" }, { "/etc/x", 0, "-" },
            { "C:\\x", 0, "-" }, { "\\\\s\\x", 0, "-" }, { "./a", 0, "a" }, { "a//b", 0, "a/b" }, { "a/", 0, "a" }, { "a?b*.txt", 0, "a_b_.txt" }, { "a. /b.", 0, "a/b" },
            { "\xC3\xA4.txt", 1, "\xE4.txt" }, { "\xC3\xA4.txt", 0, "\xE4.txt" }, { "\x84.txt", 0, "\xE4.txt" }, { "a\xCC\x88.txt", 1, "\xE4.txt" }, { "\xE2\x82\xAC.txt", 1, "_.txt" },
            { "", 0, "-" }, { "...", 0, "-" }, { "a\nb", 0, "a_b" }, { "x/. ./y", 0, "x/y" }, { "x/.. /y", 0, "-" } };
        int bad = 0, n = sizeof T / sizeof *T;
        for (int i = 0; i < n; i++) if (strcmp(name(T[i].in, T[i].utf8), T[i].want)) { bad++; printf("FAIL %s -> %s, not %s\n", T[i].in, name(T[i].in, T[i].utf8), T[i].want); }
        printf("%d/%d passed\n", n - bad, n);
        return bad != 0;
    }
    if (c == 4 && !strcmp(v[1], "read")) {
        uint32_t n; uint8_t *f = slurp(v[2], &n); zipent_t *e; int k; const char *why;
        if (!f) return 2;
        if (!zip_scan(f, n, &e, &k, &why)) { printf("no: %s\n", why); return 1; }
        for (int i = 0; i < k; i++) {
            char p[224], q[600];
            if (!zip_path(f, &e[i], p, sizeof p)) { printf("name\n"); continue; }
            if (e[i].dir) { printf("dir %s\n", p); continue; }
            if (e[i].size > 100000000u) { printf("big %s\n", p); continue; }
            uint8_t *o = malloc(e[i].size ? e[i].size : 1);
            if (!zip_data(f, &e[i], o, &why)) printf("bad %s: %s\n", p, why);
            else { printf("ok %s\n", p); snprintf(q, sizeof q, "%s/%d", v[3], i); FILE *g = fopen(q, "wb"); if (g) { fwrite(o, 1, e[i].size, g); fclose(g); } }
            free(o);
        }
        free(e); free(f);
        return 0;
    }
    if (c > 3 && !strcmp(v[1], "make")) {
        zipw_t z; memset(&z, 0, sizeof z);
        z.stamp = 0x59992000u; z.dcap = 100000; z.dir = malloc(z.dcap); z.cap = z.dcap;
        for (int i = 3; i < c; i++) { uint32_t n = 0; free(slurp(v[i], &n)); z.cap += zip_room(n, (int)strlen(v[i])); }
        z.b = malloc(z.cap);
        zip_add(&z, "folder \xE4", 0, 0, 1);
        for (int i = 3; i < c; i++) {
            uint32_t n; uint8_t *d = slurp(v[i], &n); char q[300]; const char *b = strrchr(v[i], '/');
            snprintf(q, sizeof q, "folder \xE4/%s", b ? b + 1 : v[i]);
            if (!zip_add(&z, q, d, n, 0)) return 3;
            free(d);
        }
        uint32_t n = zip_finish(&z);
        FILE *g = fopen(v[2], "wb"); fwrite(z.b, 1, n, g); fclose(g);
        free(z.b); free(z.dir);
        return n == 0;
    }
    return 2;
}

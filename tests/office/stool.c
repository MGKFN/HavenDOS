/* stool.c -- Sheets' files and formulas without its window, for tests:
     stool IN.xlsx|csv OUT.xlsx|csv     opened and saved again
     stool IN.xlsx -v                   every cell: sheet, name, value, as shown
     stool -f "FORMULA" ...             what each gives in an empty workbook
     stool -p TEXT ...                  what typing each into a cell makes of it
   Built by tests/office/run.py. */
#include "book.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <haven.h>

const haven_abi_t *hv_sys;
static haven_abi_t g_abi;
static void f_date(haven_date_t *d) { time_t t = time(0); struct tm *m = gmtime(&t); memset(d, 0, sizeof *d); d->year = m->tm_year + 1900; d->month = m->tm_mon + 1; d->day = m->tm_mday; d->hour = m->tm_hour; d->minute = m->tm_min; d->second = m->tm_sec; }
static uint32_t f_rand(void) { return (uint32_t)rand(); }
static void show(int sh, int r, int c)
{
    val_t v = cell_val(sh, r, c);
    sb_t o = { 0 }, t = { 0 };
    ref_name(&o, r, c);
    printf("%s\t%s\t", B->s[sh]->name, o.p);
    if (v.t == C_NUM) printf("n\t%.15g", v.n); else if (v.t == C_STR) printf("s\t%s", v.s); else if (v.t == C_BOOL) printf("b\t%s", v.n ? "TRUE" : "FALSE"); else printf("e\t%s", err_text((int)v.n));
    fmt_val(&B->st[cell_st(B->s[sh], r, c)], &v, 0, &t, 0);
    printf("\t%s\n", t.p ? t.p : "");
    sb_free(&o); sb_free(&t);
}
int main(int n, char **a)
{
    g_abi.date = f_date; g_abi.entropy = f_rand; hv_sys = &g_abi;
    if (n > 2 && (!strcmp(a[1], "-f") || !strcmp(a[1], "-p"))) {
        B = book_new(); book_base(B);
        for (int i = 2; i < n; i++) {
            char b[4000]; snprintf(b, sizeof b, "%s%s", a[1][1] == 'f' ? "=" : "", a[i]);
            set_text(i - 2, 0, b);
            sb_t e = { 0 }; cell_edit_text(B->s[0], i - 2, 0, &e);
            printf("%s\t%s\t", a[i], e.p ? e.p : ""); show(0, i - 2, 0);
            sb_free(&e);
        }
        book_free(B);
        return 0;
    }
    if (n != 3) { puts("stool IN OUT | IN -v | -f FORMULA ... | -p TEXT ..."); return 1; }
    FILE *f = fopen(a[1], "rb");
    if (!f) { perror(a[1]); return 1; }
    fseek(f, 0, SEEK_END); size_t len = (size_t)ftell(f); rewind(f);
    uint8_t *d = malloc(len + 1);
    if (fread(d, 1, len, f) != len) return 1;
    fclose(f); d[len] = 0;
    char why[200] = "";
    clock_t t0 = clock();
    if (len > 3 && d[0] == 'P' && d[1] == 'K') B = xlsx_read(d, len, why, sizeof why); else { B = csv_read((char *)d, len); free(d); }
    if (!B) { printf("not opened: %s\n", why); return 1; }
    clock_t t1 = clock();
    calc_all();
    clock_t t2 = clock();
    if (!strcmp(a[2], "-v")) {
        for (int s = 0; s < B->n; s++) for (int r = 0; r < B->s[s]->nr; r++) for (int c = 0; B->s[s]->r[r] && c < B->s[s]->r[r]->n; c++) if (B->s[s]->r[r]->c[c].t) show(s, r, c);
    } else {
        sb_t o = { 0 };
        if (strstr(a[2], ".csv")) csv_write(B, &o); else if (!xlsx_write(B, &o)) { puts("not written"); return 1; }
        clock_t t3 = clock();
        f = fopen(a[2], "wb"); fwrite(o.p ? o.p : "", 1, o.n, f); fclose(f); sb_free(&o);
        fprintf(stderr, "read %.0f ms, worked out %.0f ms, written %.0f ms\n", (t1 - t0) * 1e3 / CLOCKS_PER_SEC, (t2 - t1) * 1e3 / CLOCKS_PER_SEC, (t3 - t2) * 1e3 / CLOCKS_PER_SEC);
    }
    book_free(B);
    return 0;
}

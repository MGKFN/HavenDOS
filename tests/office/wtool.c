/* wtool.c -- Writer's files without its window: wtool IN.docx|IN.txt OUT.docx|OUT.pdf|OUT.txt */
#include "../../apps/writer/src/doc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
void host_init(void);
int main(int c, char **v)
{
    char why[200] = "";
    host_init();
    if (c < 3 || !font_init()) return 2;
    FILE *f = fopen(v[1], "rb");
    if (!f) return 2;
    fseek(f, 0, SEEK_END); size_t n = (size_t)ftell(f); rewind(f);
    uint8_t *b = malloc(n + 1);
    if (fread(b, 1, n, f) != n) return 2;
    b[n] = 0; fclose(f);
    doc_t *d = strstr(v[1], ".docx") ? docx_read(b, n, why, sizeof why) : text_read((char *)b, n);
    if (!d) { printf("%s\n", why); return 1; }
    layout(d);
    printf("%d paragraphs, %d pages, %d styles, %d pictures, %d kept\n", d->n, d->npages, d->nst, d->nim, d->lost);
    for (int k = 2; k < c; k++) {
        sb_t o = { 0 };
        if (strstr(v[k], ".pdf")) doc_pdf(d, &o, "test"); else if (strstr(v[k], ".txt")) text_write(d, &o); else if (!docx_write(d, &o)) return 1;
        if (!(f = fopen(v[k], "wb"))) return 2;
        fwrite(o.p, 1, o.n, f); fclose(f); sb_free(&o);
    }
    doc_free(d);
    return 0;
}

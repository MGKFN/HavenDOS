/* tests/test_jpeg.c -- kernel/jpeg.c on a PC; tests/jpeg_judge.py drives it.
     test_jpeg IN OUT.ppm           decode (JPEG or GIF)
     test_jpeg IN.ppm OUT.jpg Q     encode
     test_jpeg complete IN OUT      with the Huffman tables */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#define JPEG_TEST
void *kmalloc(size_t n) { return malloc(n); }
void kfree(void *p) { free(p); }
#include "../kernel/jpeg.c"
int main(int c, char **v)
{
    int comp = c == 4 && !strcmp(v[1], "complete"), w = 0, h = 0; const char *why = "";
    if (c < 3) return 2;
    FILE *f = fopen(v[comp ? 2 : 1], "rb"); if (!f) return 2;
    fseek(f, 0, SEEK_END); uint32_t n = (uint32_t)ftell(f); rewind(f);
    uint8_t *b = malloc(n ? n : 1); if (fread(b, 1, n, f) != n) return 2;
    fclose(f);
    if (comp) { uint8_t *o = malloc(n + 512); uint32_t k = jpeg_complete(b, n, o, n + 512); f = fopen(v[3], "wb"); fwrite(o, 1, k, f); fclose(f); free(o); free(b); return !k; }
    if (c == 4) {
        int at = 0; sscanf((char *)b, "P6 %d %d 255%n", &w, &h, &at); at++;
        uint32_t *p = malloc((size_t)w * h * 4); for (int i = 0; i < w * h; i++) p[i] = b[at + i * 3] << 16 | b[at + i * 3 + 1] << 8 | b[at + i * 3 + 2];
        uint8_t *o = jpeg_encode(p, w, h, w, atoi(v[3]), &n); if (!o) return 1;
        f = fopen(v[2], "wb"); fwrite(o, 1, n, f); fclose(f); free(o); free(p); free(b); return 0;
    }
    uint32_t *p = n > 4 && !memcmp(b, "GIF8", 4) ? gif_decode(b, n, &w, &h, 0xFFFFFF, &why) : jpeg_decode(b, n, &w, &h, &why);
    if (!p) { printf("no: %s\n", why); free(b); return 1; }
    f = fopen(v[2], "wb"); fprintf(f, "P6 %d %d 255\n", w, h);
    for (int i = 0; i < w * h; i++) { fputc(p[i] >> 16 & 255, f); fputc(p[i] >> 8 & 255, f); fputc(p[i] & 255, f); }
    fclose(f); free(p); free(b);
    return 0;
}

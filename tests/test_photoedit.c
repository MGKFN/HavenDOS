/* tests/test_photoedit.c -- shell/photoedit.c (v0.9.21) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
static int refuse;
void *kmalloc(size_t n) { return refuse && !--refuse ? 0 : malloc(n); }
void kfree(void *p) { free(p); }
#include "../shell/photoedit.c"
static int n, bad;
static void ck(const char *s, int ok) { n++; if (!ok) { bad++; printf("  FAIL %s\n", s); } }
static uint32_t *pic(int w, int h) { uint32_t *p = malloc(w * h * 4); for (int i = 0; i < w * h; i++) p[i] = (uint32_t)(i % w) << 16 | (uint32_t)(i / w) << 8 | 7; return p; }
#define AT(x, y) (p[(y) * w + (x)])
#define PX(x, y) ((uint32_t)(x) << 16 | (uint32_t)(y) << 8 | 7)
int main(void)
{
    int w = 5, h = 3; uint32_t *p = pic(5, 3);
    ck("turned right", !pe_turn(&p, &w, &h, 1) && w == 3 && h == 5 && AT(2, 0) == PX(0, 0) && AT(0, 4) == PX(4, 2) && AT(0, 0) == PX(0, 2));
    ck("and left again: as it was", !pe_turn(&p, &w, &h, 0) && w == 5 && h == 3 && AT(4, 2) == PX(4, 2) && AT(1, 0) == PX(1, 0));
    pe_flip(&p, &w, &h); ck("flipped", AT(0, 1) == PX(4, 1) && AT(2, 1) == PX(2, 1)); pe_flip(&p, &w, &h);
    ck("cut out", !pe_crop(&p, &w, &h, 1, 1, 3, 2) && w == 3 && h == 2 && AT(0, 0) == PX(1, 1) && AT(2, 1) == PX(3, 2));
    ck("cut past the edge: only what is there", !pe_crop(&p, &w, &h, -5, 1, 100, 100) && w == 3 && h == 1);
    ck("nothing left: refused", pe_crop(&p, &w, &h, 3, 0, 5, 5) == -1 && w == 3); free(p);
    w = h = 100; p = pic(100, 100);
    ck("half as big: averages", !pe_resize(&p, &w, &h, 50, 50) && w == 50 && AT(10, 20) >> 16 == 21 && (AT(10, 20) >> 8 & 255) == 41 && (AT(3, 3) & 255) == 7);
    ck("bigger: smooth, corners kept", !pe_resize(&p, &w, &h, 333, 77) && w == 333 && h == 77 && AT(0, 0) == PX(1, 1) && AT(332, 76) >> 16 == 99);
    { int ok = 1; for (int x = 1; x < w; x++) ok &= AT(x, 40) >> 16 >= AT(x - 1, 40) >> 16; ck("never a step back", ok); }
    ck("to one pixel", !pe_resize(&p, &w, &h, 1, 1) && (p[0] >> 16) >= 49 && (p[0] >> 16) <= 51);
    ck("and from one", !pe_resize(&p, &w, &h, 40, 30) && AT(39, 29) == AT(0, 0));
    for (int i = 1; i <= 2; i++) { refuse = i; ck("no memory: as it was", pe_resize(&p, &w, &h, 9, 9) == -1 && w == 40 && AT(39, 29) == AT(0, 0)); }
    refuse = 1; ck("no memory for a turn", pe_turn(&p, &w, &h, 1) == -1 && w == 40);
    pe_op_t o = { PE_CROP, 2, 3, 10, 11 }; ck("by its record", !pe_do(&p, &w, &h, &o) && w == 10 && h == 11); free(p);
    ck("the other side", pe_other(1080, 1920, 960) == 540 && pe_other(1, 5000, 10) == 1);
    printf("%d/%d passed\n", n - bad, n);
    return !!bad;
}

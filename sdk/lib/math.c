/* math.c -- math.h, by the processor's own x87 instructions, which both
   the 32-bit and the 64-bit system have. */
#include <math.h>
typedef long double ld;

double sqrt(double x) { ld r; __asm__("fsqrt" : "=t"(r) : "0"((ld)x)); return (double)r; }
static ld reduce(ld x)                      /* the processor's sin and cos stop at 2^63 */
{
    ld two_pi = 6.283185307179586476925286766559L, r;
    if (x < 1e6L && x > -1e6L) return x;
    __asm__ volatile("1: fprem1\n\tfnstsw %%ax\n\ttestb $4, %%ah\n\tjnz 1b" : "=t"(r) : "0"(x), "u"(two_pi) : "ax", "cc");
    return r;
}
double sin(double x) { ld r; __asm__("fsin" : "=t"(r) : "0"(reduce(x))); return (double)r; }
double cos(double x) { ld r; __asm__("fcos" : "=t"(r) : "0"(reduce(x))); return (double)r; }
double tan(double x) { ld a = reduce(x), s, c; __asm__("fsincos" : "=t"(c), "=u"(s) : "0"(a)); return (double)(s / c); }
double atan2(double y, double x) { ld r; __asm__("fpatan" : "=t"(r) : "0"((ld)x), "u"((ld)y) : "st(1)"); return (double)r; }
double atan(double x) { return atan2(x, 1); }
double asin(double x) { return atan2(x, sqrt((1 - x) * (1 + x))); }
double acos(double x) { return atan2(sqrt((1 - x) * (1 + x)), x); }
static ld ylog2(ld y, ld x) { ld r; __asm__("fyl2x" : "=t"(r) : "0"(x), "u"(y) : "st(1)"); return r; }
double log(double x)   { return (double)ylog2(0.693147180559945309417232L, x); }
double log2(double x)  { return (double)ylog2(1, x); }
double log10(double x) { return (double)ylog2(0.301029995663981195213739L, x); }
static ld exp2l_(ld x)
{
    ld i, r;
    if (x > 16000) return __builtin_huge_val();
    if (x < -16000) return 0;
    __asm__("frndint" : "=t"(i) : "0"(x));
    __asm__("f2xm1" : "=t"(r) : "0"(x - i));
    __asm__("fscale" : "=t"(r) : "0"(r + 1), "u"(i));
    return r;
}
double exp(double x) { return (double)exp2l_(x * 1.442695040888963407359925L); }
double ldexp(double x, int e) { ld r; __asm__("fscale" : "=t"(r) : "0"((ld)x), "u"((ld)e)); return (double)r; }
double trunc(double x)
{
    if (!(x < 9e18 && x > -9e18)) return x;
    return (double)(long long)x;
}
double floor(double x) { double t = trunc(x); return t > x ? t - 1 : t; }
double ceil(double x)  { double t = trunc(x); return t < x ? t + 1 : t; }
double round(double x) { return x < 0 ? -floor(0.5 - x) : floor(x + 0.5); }
double fmod(double x, double y)
{
    ld r;
    __asm__ volatile("1: fprem\n\tfnstsw %%ax\n\ttestb $4, %%ah\n\tjnz 1b" : "=t"(r) : "0"((ld)x), "u"((ld)y) : "ax", "cc");
    return (double)r;
}
double pow(double x, double y)
{
    if (y == 0 || x == 1) return 1;
    if (x == 0) return y < 0 ? __builtin_huge_val() : 0;
    if (x < 0) {
        if (trunc(y) != y) return __builtin_nan("");
        double r = pow(-x, y);
        return fmod(y, 2) != 0 ? -r : r;
    }
    return (double)exp2l_(ylog2(y, x));
}
double hypot(double x, double y) { return sqrt(x * x + y * y); }
double sinh(double x) { return (exp(x) - exp(-x)) / 2; }
double cosh(double x) { return (exp(x) + exp(-x)) / 2; }
double tanh(double x) { double a, b; if (x > 20) return 1; if (x < -20) return -1; a = exp(x); b = exp(-x); return (a - b) / (a + b); }

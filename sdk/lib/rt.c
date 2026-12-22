/* rt.c -- what a compiler calls by itself on 32-bit: 64-bit division.
   (The compiler's own library has these too; an app links with nothing
   from outside, so here they are.) */
#ifndef __x86_64__
typedef unsigned long long u64;
typedef long long s64;
typedef unsigned int u32;

static u64 divmod(u64 n, u64 d, u64 *rem)
{
    if (!(d >> 32)) {                       /* two 64/32 steps of the processor's own */
        u32 dl = (u32)d, hi = (u32)(n >> 32), lo = (u32)n, qh, ql, r;
        qh = hi / dl; r = hi % dl;
        __asm__("divl %4" : "=a"(ql), "=d"(r) : "0"(lo), "1"(r), "r"(dl));
        if (rem) *rem = r;
        return ((u64)qh << 32) | ql;
    }
    u64 q = 0, r = 0;
    for (int i = 63; i >= 0; i--) {
        r = (r << 1) | ((n >> i) & 1);
        if (r >= d) { r -= d; q |= 1ull << i; }
    }
    if (rem) *rem = r;
    return q;
}
u64 __udivdi3(u64 a, u64 b) { return divmod(a, b, 0); }
u64 __umoddi3(u64 a, u64 b) { u64 r; divmod(a, b, &r); return r; }
u64 __udivmoddi4(u64 a, u64 b, u64 *r) { return divmod(a, b, r); }
s64 __divdi3(s64 a, s64 b)
{
    u64 q = divmod(a < 0 ? -(u64)a : (u64)a, b < 0 ? -(u64)b : (u64)b, 0);
    return (a < 0) != (b < 0) ? (s64)-q : (s64)q;
}
s64 __moddi3(s64 a, s64 b)
{
    u64 r;
    divmod(a < 0 ? -(u64)a : (u64)a, b < 0 ? -(u64)b : (u64)b, &r);
    return a < 0 ? (s64)-r : (s64)r;
}
s64 __divmoddi4(s64 a, s64 b, s64 *r) { *r = __moddi3(a, b); return __divdi3(a, b); }
#endif
typedef int rt_not_empty;

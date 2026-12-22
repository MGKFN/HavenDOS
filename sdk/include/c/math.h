#ifndef _HV_MATH_H
#define _HV_MATH_H
#define M_PI   3.14159265358979323846
#define M_PI_2 1.57079632679489661923
#define M_PI_4 0.78539816339744830962
#define M_E    2.7182818284590452354
#define M_SQRT2 1.41421356237309504880
#define HUGE_VAL __builtin_huge_val()
#define INFINITY __builtin_inff()
#define NAN      __builtin_nanf("")
#define isnan(x) __builtin_isnan(x)
#define isinf(x) __builtin_isinf(x)
double sin(double x), cos(double x), tan(double x), asin(double x), acos(double x), atan(double x), atan2(double y, double x);
double sqrt(double x), pow(double x, double y), exp(double x), log(double x), log2(double x), log10(double x);
double floor(double x), ceil(double x), round(double x), trunc(double x), fmod(double x, double y), hypot(double x, double y);
double ldexp(double x, int e), sinh(double x), cosh(double x), tanh(double x);
static inline double fabs(double x) { return x < 0 ? -x : x; }
static inline double fmin(double a, double b) { return a < b ? a : b; }
static inline double fmax(double a, double b) { return a > b ? a : b; }
static inline float sinf(float x) { return (float)sin(x); }
static inline float cosf(float x) { return (float)cos(x); }
static inline float tanf(float x) { return (float)tan(x); }
static inline float atanf(float x) { return (float)atan(x); }
static inline float asinf(float x) { return (float)asin(x); }
static inline float acosf(float x) { return (float)acos(x); }
static inline float atan2f(float y, float x) { return (float)atan2(y, x); }
static inline float sqrtf(float x) { return (float)sqrt(x); }
static inline float powf(float x, float y) { return (float)pow(x, y); }
static inline float expf(float x) { return (float)exp(x); }
static inline float logf(float x) { return (float)log(x); }
static inline float floorf(float x) { return (float)floor(x); }
static inline float ceilf(float x) { return (float)ceil(x); }
static inline float roundf(float x) { return (float)round(x); }
static inline float fmodf(float x, float y) { return (float)fmod(x, y); }
static inline float hypotf(float x, float y) { return (float)hypot(x, y); }
static inline float fabsf(float x) { return x < 0 ? -x : x; }
static inline float fminf(float a, float b) { return a < b ? a : b; }
static inline float fmaxf(float a, float b) { return a > b ? a : b; }
#endif

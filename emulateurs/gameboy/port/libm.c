/* VIDEO.XOA's mathematics (apps/video/libc/math.h), written for this
 * program, to the precision of a double: range reduction, then short
 * series. FFmpeg's video decoders compute with integers; its audio
 * decoders and its demuxers use these mostly while they build their tables
 * or read a file's description. No code of others. */
#include <stdint.h>
#include <math.h>
#include "port.h"                       /* GB.XOA: in the place of "video.h" (Gambatte has its own video.h). */

static uint64_t bits_of(double x) {
    union { double d; uint64_t u; } v;
    v.d = x;
    return v.u;
}

static double from_bits(uint64_t u) {
    union { double d; uint64_t u; } v;
    v.u = u;
    return v.d;
}

static int exponent_of(double x) { return (int)((bits_of(x) >> 52) & 0x7ffu) - 1023; }

double fabs(double x) { return from_bits(bits_of(x) & 0x7fffffffffffffffull); }

double copysign(double x, double y) {
    return from_bits((bits_of(x) & 0x7fffffffffffffffull) | (bits_of(y) & 0x8000000000000000ull));
}

double trunc(double x) {
    int e = exponent_of(x);
    if (e >= 52) return x;                        /* Already whole, or not a number. */
    if (e < 0) return copysign(0.0, x);
    return from_bits(bits_of(x) & ~((1ull << (52 - e)) - 1ull));
}

double floor(double x) {
    double t = trunc(x);
    return x < 0.0 && t != x ? t - 1.0 : t;
}

double ceil(double x) {
    double t = trunc(x);
    return x > 0.0 && t != x ? t + 1.0 : t;
}

double round(double x) {
    double t = trunc(x);
    if (fabs(x - t) >= 0.5) t += x < 0.0 ? -1.0 : 1.0;
    return t;
}

/* Nearest, ties to even, as the processor rounds by default. */
double rint(double x) {
    if (fabs(x) >= 4503599627370496.0 || x != x) return x;
    volatile double big = x < 0.0 ? -4503599627370496.0 : 4503599627370496.0;
    volatile double sum = x + big;
    double r = sum - big;
    return r == 0.0 ? copysign(0.0, x) : r;
}

long lrint(double x) { return (long)rint(x); }
long long llrint(double x) { return (long long)rint(x); }
long lround(double x) { return (long)round(x); }
long long llround(double x) { return (long long)round(x); }

double fmod(double x, double y) {
    if (y == 0.0 || x != x || y != y || isinf(x)) return NAN;
    if (isinf(y)) return x;
    double q = trunc(x / y);
    return x - q * y;
}

double fmin(double x, double y) { return x != x ? y : y != y ? x : x < y ? x : y; }
double fmax(double x, double y) { return x != x ? y : y != y ? x : x > y ? x : y; }

double frexp(double x, int *exponent) {
    int e = exponent_of(x);
    *exponent = 0;
    if (x == 0.0 || e == 1024) return x;          /* Zero, infinity, not a number. */
    if (e == -1023) {                              /* Subnormal: made normal first. */
        x *= 18014398509481984.0;                  /* 2^54 */
        e = exponent_of(x);
        *exponent = -54;
    }
    *exponent += e + 1;
    return from_bits((bits_of(x) & 0x800fffffffffffffull) | (1022ull << 52));
}

double ldexp(double x, int e) {
    if (x == 0.0 || x != x || isinf(x)) return x;
    while (e > 1023) { x *= 8.98846567431158e307; e -= 1023; if (isinf(x)) return x; }   /* 2^1023 */
    while (e < -1022) { x *= 2.2250738585072014e-308; e += 1022; if (x == 0.0) return x; }
    return x * from_bits((uint64_t)(e + 1023) << 52);
}

double scalbn(double x, int e) { return ldexp(x, e); }

double modf(double x, double *whole) {
    double t = trunc(x);
    *whole = t;
    return isinf(x) ? copysign(0.0, x) : x - t;
}

double sqrt(double x) {
    if (x < 0.0) return NAN;
    if (x == 0.0 || x != x || isinf(x)) return x;
    int e;
    double m = frexp(x, &e);                       /* x = m * 2^e, m in [0.5, 1) */
    if (e & 1) { m *= 2.0; --e; }                  /* Now m in [0.5, 2), e even. */
    double y = 0.41731 + 0.59016 * m;              /* Within a few percent of sqrt(m). */
    for (int i = 0; i < 5; ++i) y = 0.5 * (y + m / y);
    return ldexp(y, e / 2);
}

double cbrt(double x) {
    if (x == 0.0 || x != x || isinf(x)) return x;
    int e;
    double a = fabs(x), m = frexp(a, &e);
    while (e % 3) { m *= 2.0; --e; }               /* m in [0.5, 4) */
    double y = 0.6 + 0.4 * m;
    for (int i = 0; i < 8; ++i) y = y - (y * y * y - m) / (3.0 * y * y);
    y = ldexp(y, e / 3);
    return x < 0.0 ? -y : y;
}

double hypot(double x, double y) {
    double a = fabs(x), b = fabs(y);
    if (isinf(a) || isinf(b)) return HUGE_VAL;
    if (a < b) { double t = a; a = b; b = t; }
    if (a == 0.0) return 0.0;
    double r = b / a;
    return a * sqrt(1.0 + r * r);
}

/* exp: x = k ln 2 + r, |r| <= ln 2 / 2, then exp(r) by its series. */
static const double LN2_HIGH = 6.93147180369123816490e-01, LN2_LOW = 1.90821492927058770002e-10;

double exp(double x) {
    if (x != x) return x;
    if (x > 709.782712893384) return HUGE_VAL;
    if (x < -745.1332191019411) return 0.0;
    double k = floor(x / M_LN2 + 0.5);
    double r = (x - k * LN2_HIGH) - k * LN2_LOW;
    double term = 1.0, sum = 1.0;
    for (int n = 1; n < 20; ++n) {
        term *= r / n;
        sum += term;
        if (fabs(term) < 1e-17 * sum) break;
    }
    return ldexp(sum, (int)k);
}

double expm1(double x) {
    if (fabs(x) < 0.25) {
        double term = x, sum = x;
        for (int n = 2; n < 20; ++n) { term *= x / n; sum += term; }
        return sum;
    }
    return exp(x) - 1.0;
}

double exp2(double x) {
    if (x == floor(x) && fabs(x) < 1100.0) return ldexp(1.0, (int)x);
    return exp(x * M_LN2);
}

/* log: x = m 2^e with m in [sqrt(1/2), sqrt(2)), log m = 2 atanh((m-1)/(m+1)). */
double log(double x) {
    if (x != x || x < 0.0) return NAN;
    if (x == 0.0) return -HUGE_VAL;
    if (isinf(x)) return x;
    int e;
    double m = frexp(x, &e);
    if (m < M_SQRT1_2) { m *= 2.0; --e; }
    double s = (m - 1.0) / (m + 1.0), s2 = s * s, term = s, sum = 0.0;
    for (int n = 1; n < 60; n += 2) {
        sum += term / n;
        term *= s2;
        if (fabs(term) < 1e-18) break;
    }
    return 2.0 * sum + e * LN2_LOW + e * LN2_HIGH;
}

double log2(double x) {
    if (x > 0.0 && !isinf(x)) {
        int e;
        double m = frexp(x, &e);
        if (m == 0.5) return e - 1;                /* A power of two: exact. */
    }
    return log(x) * M_LOG2E;
}

double log10(double x) { return log(x) * M_LOG10E; }

double log1p(double x) {
    if (fabs(x) < 1e-4) return x - x * x / 2.0 + x * x * x / 3.0;
    return log(1.0 + x);
}

static double power_whole(double x, long long n) {
    double r = 1.0;
    unsigned long long m = n < 0 ? 0ull - (unsigned long long)n : (unsigned long long)n;
    for (double p = x; m; m >>= 1, p *= p)
        if (m & 1u) r *= p;
    return n < 0 ? 1.0 / r : r;
}

double pow(double x, double y) {
    if (y == 0.0 || x == 1.0) return 1.0;
    if (x != x || y != y) return NAN;
    if (y == floor(y) && fabs(y) <= 1024.0) return power_whole(x, (long long)y);
    if (x < 0.0) {
        if (y != floor(y)) return NAN;
        double r = exp(y * log(-x));
        return fmod(y, 2.0) != 0.0 ? -r : r;
    }
    if (x == 0.0) return y > 0.0 ? 0.0 : HUGE_VAL;
    return exp(y * log(x));
}

/* sin and cos: x = k pi/2 + r, |r| <= pi/4 (pi/2 in three parts). */
static const double PIO2_1 = 1.57079632673412561417e+00, PIO2_2 = 6.07710050650619224932e-11,
                    PIO2_3 = 2.02226624879595063154e-21;

static double sin_near(double r) {
    double r2 = r * r, term = r, sum = r;
    for (int n = 3; n < 30; n += 2) { term *= -r2 / ((n - 1) * n); sum += term; }
    return sum;
}

static double cos_near(double r) {
    double r2 = r * r, term = 1.0, sum = 1.0;
    for (int n = 2; n < 30; n += 2) { term *= -r2 / ((n - 1) * n); sum += term; }
    return sum;
}

static double reduce(double x, int *quarter) {
    double k = floor(x / M_PI_2 + 0.5);
    double r = ((x - k * PIO2_1) - k * PIO2_2) - k * PIO2_3;
    *quarter = (int)(long long)fmod(k, 4.0);
    if (*quarter < 0) *quarter += 4;
    return r;
}

double sin(double x) {
    if (x != x || isinf(x)) return NAN;
    int q;
    double r = reduce(x, &q);
    switch (q) {
    case 0: return sin_near(r);
    case 1: return cos_near(r);
    case 2: return -sin_near(r);
    default: return -cos_near(r);
    }
}

double cos(double x) {
    if (x != x || isinf(x)) return NAN;
    int q;
    double r = reduce(x, &q);
    switch (q) {
    case 0: return cos_near(r);
    case 1: return -sin_near(r);
    case 2: return -cos_near(r);
    default: return sin_near(r);
    }
}

double tan(double x) { return sin(x) / cos(x); }

double atan(double x) {
    if (x != x) return x;
    int negative = x < 0.0, inverted = 0, shifted = 0;
    if (negative) x = -x;
    if (x > 1.0) { x = 1.0 / x; inverted = 1; }
    if (x > 0.26794919243112270) {                 /* tan(pi/12): atan x = pi/6 + atan((x sqrt3 - 1)/(x + sqrt3)) */
        x = (x * 1.73205080756887729353 - 1.0) / (x + 1.73205080756887729353);
        shifted = 1;
    }
    double x2 = x * x, term = x, sum = 0.0;
    for (int n = 1; n < 80; n += 2) {
        sum += term / n;
        term *= -x2;
        if (fabs(term) < 1e-18) break;
    }
    if (shifted) sum += M_PI / 6.0;
    if (inverted) sum = M_PI_2 - sum;
    return negative ? -sum : sum;
}

double atan2(double y, double x) {
    if (x != x || y != y) return NAN;
    if (x > 0.0) return atan(y / x);
    if (x < 0.0) return y >= 0.0 ? atan(y / x) + M_PI : atan(y / x) - M_PI;
    if (y > 0.0) return M_PI_2;
    if (y < 0.0) return -M_PI_2;
    return 0.0;
}

double asin(double x) { return fabs(x) > 1.0 ? NAN : atan2(x, sqrt(1.0 - x * x)); }
double acos(double x) { return fabs(x) > 1.0 ? NAN : atan2(sqrt(1.0 - x * x), x); }
double sinh(double x) { return fabs(x) < 0.25 ? (expm1(x) - expm1(-x)) / 2.0 : (exp(x) - exp(-x)) / 2.0; }
double cosh(double x) { return (exp(x) + exp(-x)) / 2.0; }

double tanh(double x) {
    if (x > 20.0) return 1.0;
    if (x < -20.0) return -1.0;
    double e = expm1(2.0 * x);
    return e / (e + 2.0);
}

/* Abramowitz and Stegun 7.1.26: within 1.5e-7. */
double erf(double x) {
    double t = 1.0 / (1.0 + 0.3275911 * fabs(x));
    double y = 1.0 - (((((1.061405429 * t - 1.453152027) * t) + 1.421413741) * t - 0.284496736) * t + 0.254829592) * t
                     * exp(-x * x);
    return x < 0.0 ? -y : y;
}

float sinf(float x) { return (float)sin(x); }
float cosf(float x) { return (float)cos(x); }
float tanf(float x) { return (float)tan(x); }
float asinf(float x) { return (float)asin(x); }
float acosf(float x) { return (float)acos(x); }
float atanf(float x) { return (float)atan(x); }
float atan2f(float y, float x) { return (float)atan2(y, x); }
float sinhf(float x) { return (float)sinh(x); }
float coshf(float x) { return (float)cosh(x); }
float tanhf(float x) { return (float)tanh(x); }
float expf(float x) { return (float)exp(x); }
float exp2f(float x) { return (float)exp2(x); }
float logf(float x) { return (float)log(x); }
float log2f(float x) { return (float)log2(x); }
float log10f(float x) { return (float)log10(x); }
float powf(float x, float y) { return (float)pow(x, y); }
float sqrtf(float x) { return (float)sqrt(x); }
float cbrtf(float x) { return (float)cbrt(x); }
float hypotf(float x, float y) { return (float)hypot(x, y); }
float floorf(float x) { return (float)floor(x); }
float ceilf(float x) { return (float)ceil(x); }
float roundf(float x) { return (float)round(x); }
float truncf(float x) { return (float)trunc(x); }
float rintf(float x) { return (float)rint(x); }
long lrintf(float x) { return lrint(x); }
long long llrintf(float x) { return llrint(x); }
long lroundf(float x) { return lround(x); }
long long llroundf(float x) { return llround(x); }
double nearbyint(double x) { return rint(x); }
float nearbyintf(float x) { return (float)rint(x); }
float fabsf(float x) { return (float)fabs(x); }
float fmodf(float x, float y) { return (float)fmod(x, y); }
float fminf(float x, float y) { return (float)fmin(x, y); }
float fmaxf(float x, float y) { return (float)fmax(x, y); }
float copysignf(float x, float y) { return (float)copysign(x, y); }
float frexpf(float x, int *exponent) { return (float)frexp(x, exponent); }
float ldexpf(float x, int exponent) { return (float)ldexp(x, exponent); }

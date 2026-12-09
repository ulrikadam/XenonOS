/* What the compiler calls by itself for a 32-bit PowerPC without a library:
 * 64-bit division, conversions between 64-bit integers and floating point
 * numbers, bit counts and byte swaps. Written for this program (as
 * apps/lecteur/libc.c's), by shifts and subtractions only, so that none
 * of them calls itself. Only built for the console (the PC has them). */
#include <stdint.h>
#include "video.h"

#if defined(__powerpc__)
typedef unsigned long long du_t;
typedef long long di_t;

du_t __udivmoddi4(du_t a, du_t b, du_t *rest);
du_t __udivdi3(du_t a, du_t b);
du_t __umoddi3(du_t a, du_t b);
di_t __divdi3(di_t a, di_t b);
di_t __moddi3(di_t a, di_t b);
double __floatundidf(du_t a);
double __floatdidf(di_t a);
du_t __fixunsdfdi(double x);
di_t __fixdfdi(double x);
float __floatundisf(du_t a);
float __floatdisf(di_t a);
du_t __fixunssfdi(float x);
di_t __fixsfdi(float x);
int __clzsi2(uint32_t a);
int __clzdi2(du_t a);
int __ctzsi2(uint32_t a);
int __ctzdi2(du_t a);
int __popcountsi2(uint32_t a);
int __popcountdi2(du_t a);
uint32_t __bswapsi2(uint32_t a);
du_t __bswapdi2(du_t a);
di_t __mulodi4(di_t a, di_t b, int *overflow);
di_t __ashldi3(di_t a, int shift);
di_t __ashrdi3(di_t a, int shift);
du_t __lshrdi3(du_t a, int shift);
int __cmpdi2(di_t a, di_t b);
int __ucmpdi2(du_t a, du_t b);

du_t __udivmoddi4(du_t a, du_t b, du_t *rest) {
    du_t quotient = 0;
    if (!b) { if (rest) *rest = 0; return ~0ull; }
    if (b > a) { if (rest) *rest = a; return 0; }
    int shift = __builtin_clzll(b) - __builtin_clzll(a);
    b <<= shift;
    for (; shift >= 0; --shift, b >>= 1) {
        quotient <<= 1;
        if (a >= b) { a -= b; quotient |= 1u; }
    }
    if (rest) *rest = a;
    return quotient;
}

du_t __udivdi3(du_t a, du_t b) { return __udivmoddi4(a, b, 0); }

du_t __umoddi3(du_t a, du_t b) {
    du_t rest;
    __udivmoddi4(a, b, &rest);
    return rest;
}

di_t __divdi3(di_t a, di_t b) {
    du_t q = __udivmoddi4(a < 0 ? 0ull - (du_t)a : (du_t)a, b < 0 ? 0ull - (du_t)b : (du_t)b, 0);
    return (a < 0) != (b < 0) ? (di_t)(0ull - q) : (di_t)q;
}

di_t __moddi3(di_t a, di_t b) {
    du_t rest;
    __udivmoddi4(a < 0 ? 0ull - (du_t)a : (du_t)a, b < 0 ? 0ull - (du_t)b : (du_t)b, &rest);
    return a < 0 ? (di_t)(0ull - rest) : (di_t)rest;
}

double __floatundidf(du_t a) { return (double)(uint32_t)(a >> 32) * 4294967296.0 + (double)(uint32_t)a; }
double __floatdidf(di_t a) { return a < 0 ? -__floatundidf(0ull - (du_t)a) : __floatundidf((du_t)a); }

du_t __fixunsdfdi(double x) {
    if (!(x > 0.0)) return 0;
    if (x >= 18446744073709551616.0) return ~0ull;
    uint32_t high = (uint32_t)(x / 4294967296.0);
    double low = x - (double)high * 4294967296.0;
    return ((du_t)high << 32) | (uint32_t)low;
}

di_t __fixdfdi(double x) { return x < 0.0 ? -(di_t)__fixunsdfdi(-x) : (di_t)__fixunsdfdi(x); }
float __floatundisf(du_t a) { return (float)__floatundidf(a); }
float __floatdisf(di_t a) { return (float)__floatdidf(a); }
du_t __fixunssfdi(float x) { return __fixunsdfdi((double)x); }
di_t __fixsfdi(float x) { return __fixdfdi((double)x); }

int __clzsi2(uint32_t a) {
    int n = 0;
    if (!a) return 32;
    while (!(a & 0x80000000u)) { a <<= 1; ++n; }
    return n;
}

int __clzdi2(du_t a) { return (uint32_t)(a >> 32) ? __clzsi2((uint32_t)(a >> 32)) : 32 + __clzsi2((uint32_t)a); }

int __ctzsi2(uint32_t a) {
    int n = 0;
    if (!a) return 32;
    while (!(a & 1u)) { a >>= 1; ++n; }
    return n;
}

int __ctzdi2(du_t a) { return (uint32_t)a ? __ctzsi2((uint32_t)a) : 32 + __ctzsi2((uint32_t)(a >> 32)); }

int __popcountsi2(uint32_t a) {
    a = a - ((a >> 1) & 0x55555555u);
    a = (a & 0x33333333u) + ((a >> 2) & 0x33333333u);
    a = (a + (a >> 4)) & 0x0f0f0f0fu;
    return (int)((a * 0x01010101u) >> 24);
}

int __popcountdi2(du_t a) { return __popcountsi2((uint32_t)a) + __popcountsi2((uint32_t)(a >> 32)); }

uint32_t __bswapsi2(uint32_t a) {
    return (a >> 24) | ((a >> 8) & 0xff00u) | ((a << 8) & 0xff0000u) | (a << 24);
}

du_t __bswapdi2(du_t a) { return ((du_t)__bswapsi2((uint32_t)a) << 32) | __bswapsi2((uint32_t)(a >> 32)); }

di_t __mulodi4(di_t a, di_t b, int *overflow) {
    du_t x = a < 0 ? 0ull - (du_t)a : (du_t)a, y = b < 0 ? 0ull - (du_t)b : (du_t)b;
    int negative = (a < 0) != (b < 0);
    *overflow = 0;
    if (x && y > ~0ull / x) *overflow = 1;
    du_t product = x * y;
    if (product > (du_t)0x7fffffffffffffffull + (negative ? 1u : 0u)) *overflow = 1;
    return negative ? (di_t)(0ull - product) : (di_t)product;
}

di_t __ashldi3(di_t a, int shift) {
    du_t u = (du_t)a;
    uint32_t high = (uint32_t)(u >> 32), low = (uint32_t)u;
    if (shift >= 32) { high = low << (shift - 32); low = 0; }
    else if (shift > 0) { high = (high << shift) | (low >> (32 - shift)); low <<= shift; }
    return (di_t)(((du_t)high << 32) | low);
}

du_t __lshrdi3(du_t a, int shift) {
    uint32_t high = (uint32_t)(a >> 32), low = (uint32_t)a;
    if (shift >= 32) { low = high >> (shift - 32); high = 0; }
    else if (shift > 0) { low = (low >> shift) | (high << (32 - shift)); high >>= shift; }
    return ((du_t)high << 32) | low;
}

di_t __ashrdi3(di_t a, int shift) {
    int32_t high = (int32_t)((du_t)a >> 32);
    uint32_t low = (uint32_t)a;
    if (shift >= 32) { low = (uint32_t)(high >> (shift - 32)); high = high < 0 ? -1 : 0; }
    else if (shift > 0) { low = (low >> shift) | ((uint32_t)high << (32 - shift)); high >>= shift; }
    return (di_t)(((du_t)(uint32_t)high << 32) | low);
}

int __cmpdi2(di_t a, di_t b) { return a < b ? 0 : a > b ? 2 : 1; }
int __ucmpdi2(du_t a, du_t b) { return a < b ? 0 : a > b ? 2 : 1; }
#else
int _fltused = 0;                               /* The PC's linker asks for it wherever floating point is used. */
#endif

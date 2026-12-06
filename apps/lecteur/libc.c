/* LECTEUR.XOA's own small C library (the headers are in apps/lecteur/libc):
 * what its three decoders call, since no library is linked to a program.
 * The memory is the piece the kernel lent at the start (memory_take),
 * handed out from one end: a block given back is taken back once every
 * block after it was too, which is how the decoders use it (one file is
 * opened, played, and the program ends). */
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdio.h>
#include "lecteur.h"

typedef uint32_t __attribute__((may_alias)) word_t;

/* ---- bytes ---- */
void *memcpy(void *to, const void *from, size_t bytes) {
    uint8_t *t = to;
    const uint8_t *f = from;
    if (!(((uintptr_t)t | (uintptr_t)f) & 3u))
        for (; bytes >= 4u; bytes -= 4u, t += 4, f += 4) *(word_t *)t = *(const word_t *)f;
    while (bytes--) *t++ = *f++;
    return to;
}

void *memmove(void *to, const void *from, size_t bytes) {
    uint8_t *t = to;
    const uint8_t *f = from;
    if ((uintptr_t)t <= (uintptr_t)f || (uintptr_t)t >= (uintptr_t)f + bytes) {
        while (bytes--) *t++ = *f++;            /* Forwards: what is read is never written before. */
        return to;
    }
    t += bytes;
    f += bytes;
    while (bytes--) *--t = *--f;
    return to;
}

void *memset(void *to, int value, size_t bytes) {
    uint8_t *t = to, byte = (uint8_t)value;
    if (!((uintptr_t)t & 3u)) {
        word_t all = byte * 0x01010101u;
        for (; bytes >= 4u; bytes -= 4u, t += 4) *(word_t *)t = all;
    }
    while (bytes--) *t++ = byte;
    return to;
}

int memcmp(const void *a, const void *b, size_t bytes) {
    const uint8_t *x = a, *y = b;
    for (; bytes; --bytes, ++x, ++y)
        if (*x != *y) return *x < *y ? -1 : 1;
    return 0;
}

size_t strlen(const char *text) {
    size_t n = 0;
    while (text[n]) ++n;
    return n;
}

char *strchr(const char *text, int c) {
    for (;; ++text) {
        if (*text == (char)c) return (char *)text;
        if (!*text) return 0;
    }
}

void *memchr(const void *from, int c, size_t bytes) {
    const uint8_t *p = from;
    for (; bytes; --bytes, ++p)
        if (*p == (uint8_t)c) return (void *)p;
    return 0;
}

int abs(int value) { return value < 0 ? -value : value; }

/* ---- memory ---- */
#define HEAD 16u                                /* Each block's description, before it. */
struct block_head { uint32_t bytes, before, given, unused; };
static uint8_t *heap;
static uint32_t heap_bytes, heap_used, heap_last = 0xffffffffu;

void lecteur_heap(void *base, uint32_t bytes) {
    heap = base;
    heap_bytes = base ? bytes & ~15u : 0;
    heap_used = 0;
    heap_last = 0xffffffffu;
}

uint32_t lecteur_heap_used(void) { return heap_used; }

/* V1.17.0: what was handed out after the mark is all taken back (a song's
 * decoders, at the next song). */
uint32_t lecteur_heap_mark(void) { return heap_used; }

void lecteur_heap_back(uint32_t mark) {
    if (!heap || mark > heap_used) return;
    while (heap_last != 0xffffffffu && heap_last >= mark) heap_last = ((struct block_head *)(heap + heap_last))->before;
    heap_used = mark;
}

static struct block_head *head_of(void *block) {
    if (!block || !heap || (uint8_t *)block < heap + HEAD || (uint8_t *)block >= heap + heap_used) return 0;
    return (struct block_head *)((uint8_t *)block - HEAD);
}

void *malloc(size_t bytes) {
    if (!heap || bytes > heap_bytes) return 0;
    uint32_t need = ((uint32_t)bytes + 15u) & ~15u;
    if (need + HEAD > heap_bytes - heap_used) return 0;
    struct block_head *h = (struct block_head *)(heap + heap_used);
    h->bytes = need;
    h->before = heap_last;
    h->given = 0;
    heap_last = heap_used;
    heap_used += HEAD + need;
    return (uint8_t *)h + HEAD;
}

void free(void *block) {
    struct block_head *h = head_of(block);
    if (!h) return;
    h->given = 1;
    /* The last blocks given back are taken back, as many as there are. */
    while (heap_last != 0xffffffffu && ((struct block_head *)(heap + heap_last))->given) {
        heap_used = heap_last;
        heap_last = ((struct block_head *)(heap + heap_last))->before;
    }
}

char *strdup(const char *text) {
    size_t n = strlen(text) + 1u;
    char *copy = malloc(n);
    if (copy) memcpy(copy, text, n);
    return copy;
}

void *calloc(size_t count, size_t bytes) {
    if (bytes && count > heap_bytes / bytes) return 0;
    void *block = malloc(count * bytes);
    if (block) memset(block, 0, count * bytes);
    return block;
}

void *realloc(void *old, size_t bytes) {
    struct block_head *h = head_of(old);
    if (!old) return malloc(bytes);
    if (!h || bytes > heap_bytes) return 0;
    uint32_t need = ((uint32_t)bytes + 15u) & ~15u, at = (uint32_t)((uint8_t *)h - heap);
    if (need <= h->bytes) return old;
    if (at == heap_last) {                      /* The last one grows where it is. */
        if (need - h->bytes > heap_bytes - heap_used) return 0;
        heap_used += need - h->bytes;
        h->bytes = need;
        return old;
    }
    void *block = malloc(bytes);
    if (!block) return 0;
    memcpy(block, old, h->bytes);
    free(old);
    return block;
}

/* stb_vorbis sorts its codebooks: a few thousand values at most. */
void qsort(void *base, size_t count, size_t size, int (*compare)(const void *, const void *)) {
    uint8_t *b = base;
    for (size_t gap = count / 2u; gap; gap = gap == 2u ? 1u : gap * 5u / 11u) {
        for (size_t i = gap; i < count; ++i) {
            for (size_t j = i; j >= gap && compare(b + (j - gap) * size, b + j * size) > 0; j -= gap) {
                uint8_t *x = b + (j - gap) * size, *y = b + j * size;
                for (size_t k = 0; k < size; ++k) {
                    uint8_t t = x[k];
                    x[k] = y[k];
                    y[k] = t;
                }
            }
        }
    }
}

/* ---- numbers (stb_vorbis's tables, made when a file is opened) ---- */
typedef union { double d; uint64_t u; } bits64;

static double from_bits(uint64_t u) {
    bits64 b;
    b.u = u;
    return b.d;
}

static double two_to(int e) { return from_bits((uint64_t)(uint32_t)(e + 1023) << 52); }     /* -1022 to 1023. */

double ldexp(double x, int e) {
    if (e > 2100) e = 2100;
    if (e < -2200) e = -2200;
    while (e > 1023) {
        x *= two_to(1023);
        e -= 1023;
    }
    while (e < -1022) {
        x *= two_to(-1022);
        e += 1022;
    }
    return x * two_to(e);
}

double floor(double x) {
    const double big = 4503599627370496.0;     /* 2^52: from there on, every number is whole. */
    if (x != x || x >= big || x <= -big) return x;
    double r = x >= 0.0 ? (x + big) - big : (x - big) + big;      /* The nearest whole number. */
    return r > x ? r - 1.0 : r;
}

static const double ln2_hi = 6.93147180369123816490e-01, ln2_lo = 1.90821492927058770002e-10;

double exp(double x) {
    if (x != x) return x;
    if (x > 709.78) return from_bits(0x7ff0000000000000ull);
    if (x < -745.2) return 0.0;
    double k = floor(x * 1.44269504088896340736 + 0.5);
    double r = (x - k * ln2_hi) - k * ln2_lo, term = 1.0, sum = 1.0;    /* |r| <= ln 2 / 2. */
    for (int i = 1; i <= 18; ++i) {
        term *= r / i;
        sum += term;
    }
    return ldexp(sum, (int)k);
}

double log(double x) {
    if (x != x || x < 0.0) return from_bits(0x7ff8000000000000ull);
    if (x == 0.0) return from_bits(0xfff0000000000000ull);
    bits64 b;
    b.d = x;
    int e = (int)((b.u >> 52) & 0x7ffu);
    if (e == 0x7ff) return x;                   /* Infinite. */
    if (!e) {                                   /* Very small: made ordinary first. */
        b.d = x * 18014398509481984.0;          /* 2^54 */
        e = (int)((b.u >> 52) & 0x7ffu) - 54;
    }
    e -= 1023;
    b.u = (b.u & 0x000fffffffffffffull) | 0x3ff0000000000000ull;
    double m = b.d;                             /* 1 to 2, then 0.707 to 1.414. */
    if (m > 1.41421356237309504880) {
        m *= 0.5;
        e += 1;
    }
    double s = (m - 1.0) / (m + 1.0), s2 = s * s, term = s, sum = 0.0;
    for (int i = 1; i <= 41; i += 2) {
        sum += term / i;
        term *= s2;
    }
    return 2.0 * sum + e * ln2_hi + e * ln2_lo;
}

double pow(double x, double y) {
    if (y == 0.0) return 1.0;
    if (floor(y) == y && y >= -1048576.0 && y <= 1048576.0) {
        /* A whole power is exact when it can be: stb_vorbis counts with it. */
        uint32_t n = (uint32_t)(y < 0.0 ? -y : y);
        double result = 1.0, base = x;
        for (; n; n >>= 1) {
            if (n & 1u) result *= base;
            base *= base;
        }
        return y < 0.0 ? 1.0 / result : result;
    }
    if (x < 0.0) return from_bits(0x7ff8000000000000ull);
    if (x == 0.0) return 0.0;
    return exp(y * log(x));
}

static double sin_near(double r) {             /* |r| <= pi / 4. */
    double r2 = r * r, term = r, sum = r;
    for (int i = 1; i <= 10; ++i) {
        term *= -r2 / ((2.0 * i) * (2.0 * i + 1.0));
        sum += term;
    }
    return sum;
}

static double cos_near(double r) {
    double r2 = r * r, term = 1.0, sum = 1.0;
    for (int i = 1; i <= 10; ++i) {
        term *= -r2 / ((2.0 * i - 1.0) * (2.0 * i));
        sum += term;
    }
    return sum;
}

/* sin(x + quarter turns): x is brought within an eighth of a turn of a
 * multiple of a quarter (fdlibm's two parts of pi / 2). */
static double sine(double x, int quarters) {
    const double half_pi_hi = 1.57079632673412561417e+00, half_pi_lo = 6.07710050650619224932e-11;
    if (x != x || x > 1e9 || x < -1e9) return from_bits(0x7ff8000000000000ull);
    double k = floor(x * 0.63661977236758134308 + 0.5);
    double r = (x - k * half_pi_hi) - k * half_pi_lo;
    switch (((int)k + quarters) & 3) {
    case 0: return sin_near(r);
    case 1: return cos_near(r);
    case 2: return -sin_near(r);
    default: return -cos_near(r);
    }
}

double sin(double x) { return sine(x, 0); }
double cos(double x) { return sine(x, 1); }

double fabs(double x) { return x < 0.0 ? -x : x; }
double ceil(double x) { return -floor(-x); }

/* Half the exponent for a first guess (within 4 %), then four of Newton's
 * steps: each doubles the digits found. */
double sqrt(double x) {
    if (x != x || x < 0.0) return from_bits(0x7ff8000000000000ull);
    if (x == 0.0 || x > 1.7e308) return x;
    bits64 b;
    b.d = x;
    b.u = (b.u >> 1) + 0x1ff8000000000000ull;
    double y = b.d;
    for (int i = 0; i < 5; ++i) y = 0.5 * (y + x / y);
    return y;
}

/* Within an eighth of a turn (tan(pi / 8) = 0.414), then its series. */
double atan(double x) {
    const double quarter = 0.78539816339744830962, half = 1.57079632679489661923;
    if (x != x) return x;
    if (x < 0.0) return -atan(-x);
    if (x > 2.41421356237309504880) return half - atan(1.0 / x);
    if (x > 0.41421356237309504880) return quarter + atan((x - 1.0) / (x + 1.0));
    double x2 = x * x, term = x, sum = 0.0;
    for (int i = 1; i <= 45; i += 2) {
        sum += term / i;
        term *= -x2;
    }
    return sum;
}

double atan2(double y, double x) {
    const double pi = 3.14159265358979323846;
    if (x != x || y != y) return x + y;
    if (x > 0.0) return atan(y / x);
    if (x < 0.0) return y >= 0.0 ? atan(y / x) + pi : atan(y / x) - pi;
    return y > 0.0 ? pi / 2.0 : y < 0.0 ? -pi / 2.0 : 0.0;
}

/* faad2's warnings have nowhere to go on the console. */
FILE *stderr, *stdout;
int printf(const char *format, ...) {
    (void)format;
    return 0;
}
int fprintf(FILE *file, const char *format, ...) {
    (void)file;
    (void)format;
    return 0;
}

#if defined(__powerpc__)
/* What the compiler calls for 64-bit numbers on a 32-bit processor (dr_flac
 * counts its frames with them). Only shifts by a constant here: those are
 * made in place. */
typedef unsigned long long du_t;
typedef long long di_t;

du_t __udivmoddi4(du_t a, du_t b, du_t *rest) {
    du_t quotient = 0, remainder = 0;
    if (!b) {
        if (rest) *rest = 0;
        return 0;
    }
    if (!(a >> 32) && !(b >> 32)) {
        uint32_t x = (uint32_t)a, y = (uint32_t)b;
        if (rest) *rest = x % y;
        return x / y;
    }
    for (int i = 0; i < 64; ++i) {
        remainder = (remainder << 1) | (a >> 63);
        a <<= 1;
        quotient <<= 1;
        if (remainder >= b) {
            remainder -= b;
            quotient |= 1u;
        }
    }
    if (rest) *rest = remainder;
    return quotient;
}

du_t __udivdi3(du_t a, du_t b) { return __udivmoddi4(a, b, 0); }

du_t __umoddi3(du_t a, du_t b) {
    du_t rest = 0;
    __udivmoddi4(a, b, &rest);
    return rest;
}

di_t __divdi3(di_t a, di_t b) {
    du_t q = __udivmoddi4(a < 0 ? 0ull - (du_t)a : (du_t)a, b < 0 ? 0ull - (du_t)b : (du_t)b, 0);
    return (a < 0) != (b < 0) ? (di_t)(0ull - q) : (di_t)q;
}

di_t __moddi3(di_t a, di_t b) {
    du_t rest = 0;
    __udivmoddi4(a < 0 ? 0ull - (du_t)a : (du_t)a, b < 0 ? 0ull - (du_t)b : (du_t)b, &rest);
    return a < 0 ? (di_t)(0ull - rest) : (di_t)rest;
}

double __floatundidf(du_t a) { return (double)(uint32_t)(a >> 32) * 4294967296.0 + (double)(uint32_t)a; }

double __floatdidf(di_t a) { return a < 0 ? -__floatundidf(0ull - (du_t)a) : __floatundidf((du_t)a); }

du_t __fixunsdfdi(double x) {
    if (!(x > 0.0)) return 0;
    if (x >= 18446744073709551616.0) return ~0ull;
    double high = floor(x / 4294967296.0);
    return ((du_t)(uint32_t)high << 32) | (uint32_t)(x - high * 4294967296.0);
}

di_t __fixdfdi(double x) { return x < 0.0 ? -(di_t)__fixunsdfdi(-x) : (di_t)__fixunsdfdi(x); }

/* The same with single precision numbers (dr_flac's seeking guesses). */
float __floatundisf(du_t a) { return (float)__floatundidf(a); }
float __floatdisf(di_t a) { return (float)__floatdidf(a); }
du_t __fixunssfdi(float x) { return __fixunsdfdi((double)x); }
di_t __fixsfdi(float x) { return __fixdfdi((double)x); }
#else
int _fltused = 0;                               /* The PC's linker asks for it wherever floating point is used. */
#endif

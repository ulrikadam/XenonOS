/* libxo: integer maths, angles in 4096ths of a turn, and float functions for XO_APP_FLOAT programs (xo.h). */
#define XO_APP_LIBRARY 1                       /* One of libxo's own files (xo_app.h). */
#include "xo.h"

extern const int xo_sine_table[257];
extern const unsigned short xo_atan_table[257];

u32 xo_isqrt(u32 value) {
    u32 root = 0, bit = 1u << 30;
    while (bit > value) bit >>= 2;
    while (bit) {
        if (value >= root + bit) {
            value -= root + bit;
            root = (root >> 1) + bit;
        } else {
            root >>= 1;
        }
        bit >>= 2;
    }
    return root;
}

/* The sine of a quarter turn's angle (0 to 1024), the table read between two of its values. */
static int quarter(u32 a) {
    u32 i = a >> 2, rest = a & 3u;
    if (i >= 256u) return xo_sine_table[256];
    return xo_sine_table[i] + (int)(((xo_sine_table[i + 1u] - xo_sine_table[i]) * (int)rest) >> 2);
}

int xo_sin(u32 angle) {
    angle &= XO_TURN - 1u;
    if (angle < 1024u) return quarter(angle);
    if (angle < 2048u) return quarter(2048u - angle);
    if (angle < 3072u) return -quarter(angle - 2048u);
    return -quarter(4096u - angle);
}

int xo_cos(u32 angle) { return xo_sin(angle + 1024u); }

u32 xo_atan2(int y, int x) {
    if (!x && !y) return 0;
    u32 ax = (u32)xo_abs(x), ay = (u32)xo_abs(y), small = ax < ay ? ax : ay, big = ax < ay ? ay : ax;
    /* small / big in 65536ths (no 64-bit division: the console's compiler has no library for it), the table
     * read between two values; its unit: 16ths of a 4096th of a turn. */
    while (big >= 65536u) {
        big >>= 1;
        small >>= 1;
    }
    u32 ratio = (small << 16) / big, i = ratio >> 8, rest = ratio & 255u;
    u32 t = i >= 256u ? xo_atan_table[256]
                      : xo_atan_table[i] + (((u32)(xo_atan_table[i + 1u] - xo_atan_table[i]) * rest) >> 8);
    u32 a = (t + 8u) >> 4;                      /* 0 to 512. */
    if (ay > ax) a = 1024u - a;                 /* Above the diagonal. */
    if (x < 0) a = 2048u - a;
    if (y < 0) a = 4096u - a;
    return a & (XO_TURN - 1u);
}

#ifdef XO_APP_FLOAT
/* Sine near 0 (|r| <= pi/4): its series to the 11th power. */
static float sine_near(float r) {
    float r2 = r * r;
    return r * (1.0f + r2 * (-1.0f / 6 + r2 * (1.0f / 120 + r2 * (-1.0f / 5040 + r2 * (1.0f / 362880)))));
}
static float cosine_near(float r) {
    float r2 = r * r;
    return 1.0f + r2 * (-0.5f + r2 * (1.0f / 24 + r2 * (-1.0f / 720 + r2 * (1.0f / 40320))));
}

float xo_sinf(float radians) {
    /* The nearest quarter turn, then the rest, at most an eighth of a turn. */
    float q = radians * (2.0f / XO_PI);
    int k = (int)(q < 0 ? q - 0.5f : q + 0.5f);
    float r = radians - (float)k * (XO_PI / 2.0f);
    switch (k & 3) {
    case 0: return sine_near(r);
    case 1: return cosine_near(r);
    case 2: return -sine_near(r);
    default: return -cosine_near(r);
    }
}

float xo_cosf(float radians) { return xo_sinf(radians + XO_PI / 2.0f); }

float xo_sqrtf(float value) {
    if (!(value > 0.0f)) return 0.0f;
    union { float f; u32 u; } guess = {value};
    guess.u = (guess.u >> 1) + 0x1fbd1df5u;     /* About right, from the exponent's half. */
    float g = guess.f;
    for (u32 i = 0; i < 4u; ++i) g = 0.5f * (g + value / g);
    return g;
}

float xo_atan2f(float y, float x) {
    if (x == 0.0f && y == 0.0f) return 0.0f;
    float ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    float t = ax < ay ? ax / ay : ay / ax, t2 = t * t;
    /* atan on 0 to 1: a polynomial within 1e-5. */
    float a = t * (0.99997726f + t2 * (-0.33262347f + t2 * (0.19354346f + t2 * (-0.11643287f
                   + t2 * (0.05265332f - t2 * 0.01172120f)))));
    if (ay > ax) a = XO_PI / 2.0f - a;
    if (x < 0) a = XO_PI - a;
    return y < 0 ? -a : a;
}
#endif

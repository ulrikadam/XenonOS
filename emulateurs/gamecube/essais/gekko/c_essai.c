/* GC.XOA (GPL-2.0): a C program for the processor's trials (essais/essai_gekko.py), built for the Gekko by Zig. */
/* Integers, a sort, a CRC, signed divisions and remainders, divisions by constants (the compiler's mulhw), 64-bit
 * products and shifts, doubles and singles, conversions; its results in `results`, then a host call. Built with
 * -ffp-contract=off so that Python can make the same roundings, one operation at a time. No C library. */
typedef unsigned int u32;
typedef int s32;
typedef unsigned long long u64;

volatile u32 results[16];
static unsigned char text[4096];
static s32 numbers[200];
static u32 seed = 12345u;

static u32 next(void) {
    seed = seed * 1103515245u + 12345u;
    return seed;
}

static u32 crc32(const unsigned char *p, u32 n) {
    u32 crc = 0xFFFFFFFFu;
    for (u32 i = 0; i < n; ++i) {
        crc ^= p[i];
        for (u32 k = 0; k < 8u; ++k) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static u32 bits_low(double d) {
    union { double d; u64 u; } x;
    x.d = d;
    return (u32)x.u;
}

static u32 bits_high(double d) {
    union { double d; u64 u; } x;
    x.d = d;
    return (u32)(x.u >> 32);
}

static u32 single_bits(float f) {
    union { float f; u32 u; } x;
    x.f = f;
    return x.u;
}

int main(void) {
    u32 total = 0, q = 0, r = 0, dc = 0, conv = 0;
    u64 h = 0x0123456789ABCDEFull;
    double s = 0.0, x = 2.0, y = 1.0;
    float f = 0.0f, g = 1.0f;

    for (u32 i = 0; i < 4096u; ++i) text[i] = (unsigned char)(next() >> 16);
    results[0] = crc32(text, 4096u);

    for (u32 i = 0; i < 200u; ++i) numbers[i] = (s32)((next() >> 8) % 2001u) - 1000;
    for (u32 i = 1; i < 200u; ++i) {                    /* insertion sort */
        s32 v = numbers[i];
        u32 j = i;
        while (j > 0u && numbers[j - 1u] > v) {
            numbers[j] = numbers[j - 1u];
            --j;
        }
        numbers[j] = v;
    }
    for (u32 i = 0; i < 200u; ++i) total += (u32)(numbers[i] * (s32)(i + 1u));
    results[1] = total;

    for (u32 i = 0; i < 100u; ++i) {                    /* signed divisions, never by 0 or -1 */
        s32 a = (s32)next(), b = (s32)(next() >> 20) - 2048;
        if (b == 0 || b == -1) b = 7;
        q += (u32)(a / b);
        r += (u32)(a % b);
    }
    results[2] = q;
    results[3] = r;

    for (u32 i = 0; i < 100u; ++i) {                    /* by constants: the compiler's multiplications */
        u32 v = next();
        dc += v / 10u + v % 7u + (u32)((s32)v / 3) + (u32)((s32)v % 5);
    }
    results[4] = dc;

    for (u32 i = 0; i < 64u; ++i) {                     /* 64-bit products and shifts */
        h = h * 6364136223846793005ull + 1442695040888963407ull;
        h ^= h >> (i % 31u + 1u);
    }
    results[5] = (u32)h;
    results[6] = (u32)(h >> 32);

    for (s32 k = 1; k <= 1000; ++k) s += 1.0 / ((double)k * (double)k);
    results[7] = bits_high(s);
    results[8] = bits_low(s);
    for (u32 k = 0; k < 6u; ++k) y = 0.5 * (y + x / y);        /* Newton: the square root of 2 */
    results[9] = bits_high(y);
    results[10] = bits_low(y);

    for (s32 k = 1; k <= 300; ++k) f += 1.0f / (float)k;
    results[11] = single_bits(f);
    for (u32 k = 0; k < 20u; ++k) g = g * 1.0625f - 0.03125f;
    results[12] = single_bits(g);

    for (u32 k = 0; k < 50u; ++k) conv += (u32)(s32)((double)(s32)next() * 0.001);
    results[13] = conv;
    results[14] = single_bits((float)s);                /* a double rounded to single (frsp) */
    results[15] = 0x600DC0DEu;

    __asm__ volatile(".long 0x04000000");               /* hostcall 0: the end */
    return 0;
}

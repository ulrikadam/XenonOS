/* XBOX.XOA (GPL-2.0): vitesse, the speed trial program: work for the processor alone, its results said.
 *
 * About 140 million instructions: 1 MiB of bytes made by a linear congruential generator and its CRC-32 (the
 * table-driven, reflected one: zlib's), an insertion sort of 10 000 numbers of the same generator, a loop in single
 * precision (SSE on a Pentium III) and one in double precision (the x87). Each result is said by DbgPrint ("VITESSE
 * ..."), as decimal numbers, so that essais/essai_programme.py can compute them again in Python and compare; it
 * also counts the instructions the machine ran and the PC's time. */
#include "xboxkrnl.h"

#define BYTES (1u << 20)
#define NUMBERS 10000u
#define TURNS 200000u

static u8 block[BYTES];
static u32 table[256];
static u32 numbers[NUMBERS];

static u32 next(u32 *seed) {
    *seed = *seed * 1664525u + 1013904223u;
    return *seed;
}

int main(void) {
    u32 seed = 12345u, crc = 0xFFFFFFFFu, ordered = 1, sum = 0;
    union { float f; u32 u; } single;
    union { double d; u32 w[2]; } twice;
    float f = 0.0f;
    double d = 0.0;
    for (u32 i = 0; i < BYTES; ++i) block[i] = (u8)(next(&seed) >> 24);
    for (u32 n = 0; n < 256u; ++n) {
        u32 c = n;
        for (u32 k = 0; k < 8u; ++k) c = (c & 1u) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        table[n] = c;
    }
    for (u32 i = 0; i < BYTES; ++i) crc = table[(crc ^ block[i]) & 0xFFu] ^ (crc >> 8);
    DbgPrint("VITESSE CRC32 %u\n", crc ^ 0xFFFFFFFFu);
    for (u32 i = 0; i < NUMBERS; ++i) numbers[i] = next(&seed);
    for (u32 i = 1; i < NUMBERS; ++i) {
        u32 v = numbers[i], j = i;
        while (j > 0 && numbers[j - 1] > v) {
            numbers[j] = numbers[j - 1];
            --j;
        }
        numbers[j] = v;
    }
    for (u32 i = 0; i < NUMBERS; ++i) {
        sum = sum * 31u + numbers[i];
        if (i && numbers[i - 1] > numbers[i]) ordered = 0;
    }
    DbgPrint("VITESSE TRI %u %u %u %u\n", ordered, numbers[0], numbers[NUMBERS - 1], sum);
    for (u32 i = 0; i < TURNS; ++i) f = f * 0.9999f + 0.001f * (float)(i & 7u);
    single.f = f;
    DbgPrint("VITESSE SIMPLE %u\n", single.u);
    for (u32 i = 0; i < TURNS; ++i) d = d * 0.99999 + 0.001 * (double)(i & 7u);
    twice.d = d;
    DbgPrint("VITESSE DOUBLE %u %u\n", twice.w[0], twice.w[1]);
    return 0;
}

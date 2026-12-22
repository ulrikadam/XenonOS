/* GC.XOA (GPL-2.0): the speed trial's C program (essais/essai_vitesse.py): ordinary compiled code for the Gekko. */
/* Built by essais/ppc.py (cc: Zig's clang, powerpc-none-elf, -mcpu=750, the FPU, -O2, crt0.S) and run on the PC
 * bench alone (no device). The number of rounds is read at 0x80001800 (the trial writes it); each round:
 *   - one byte of a 16 KiB buffer changed, then the buffer's CRC-32 carried on (table-driven, as zlib's crc32);
 *   - a product of two 16 x 16 integer matrices (one element of A changed first), the sum of the product kept;
 *   - y[i] = y[i] * 0.5f + x[i] on 1024 singles (the product is exact: fused or not, one rounding);
 *   - 64 numbers drawn by a linear congruential generator sorted by insertion, a weighted sum kept.
 * At the end its results at 0x80001804 (CRC, matrices, the singles' bits summed, the sorts), then the host call
 * 0 stops the bench's processor. Every value is computed again in Python by the trial. */
typedef unsigned char u8;
typedef unsigned int u32;
typedef int s32;

#define ROUNDS (*(volatile u32 *)0x80001800u)
#define OUT ((volatile u32 *)0x80001804u)
#define BYTES 16384u
#define N 16u
#define SINGLES 1024u
#define SORTED 64u

static u32 table[256];
static u8 data[BYTES];
static s32 a[N][N], b[N][N];
static float x[SINGLES], y[SINGLES];
static u32 numbers[SORTED];

static u32 seed = 12345u;
static u32 next(void) {
    seed = seed * 1664525u + 1013904223u;
    return seed;
}

static u32 crc_update(u32 crc, const u8 *p, u32 n) {
    u32 c = ~crc;
    for (u32 i = 0; i < n; ++i) c = table[(c ^ p[i]) & 0xFFu] ^ (c >> 8);
    return ~c;
}

int main(void) {
    u32 rounds = ROUNDS, crc = 0, matrices = 0, singles = 0, sorts = 0;
    for (u32 n = 0; n < 256u; ++n) {
        u32 c = n;
        for (u32 k = 0; k < 8u; ++k) c = (c & 1u) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        table[n] = c;
    }
    for (u32 i = 0; i < BYTES; ++i) data[i] = (u8)(next() >> 24);
    for (u32 i = 0; i < N; ++i)
        for (u32 j = 0; j < N; ++j) {
            a[i][j] = (s32)(next() >> 20) - 2048;
            b[i][j] = (s32)(next() >> 20) - 2048;
        }
    for (u32 i = 0; i < SINGLES; ++i) {
        x[i] = (float)(s32)((next() >> 16) & 0xFFFFu) / 256.0f;
        y[i] = 0.0f;
    }
    for (u32 r = 0; r < rounds; ++r) {
        data[r % BYTES] ^= (u8)(r * 7u + 1u);
        crc = crc_update(crc, data, BYTES);
        a[r % N][(r / N) % N] += 1;
        for (u32 i = 0; i < N; ++i)
            for (u32 j = 0; j < N; ++j) {
                s32 s = 0;
                for (u32 k = 0; k < N; ++k) s += a[i][k] * b[k][j];
                matrices += (u32)s;
            }
        for (u32 i = 0; i < SINGLES; ++i) y[i] = y[i] * 0.5f + x[i];
        for (u32 i = 0; i < SORTED; ++i) numbers[i] = next() >> 8;
        for (u32 i = 1; i < SORTED; ++i) {
            u32 v = numbers[i], j = i;
            while (j && numbers[j - 1u] > v) {
                numbers[j] = numbers[j - 1u];
                --j;
            }
            numbers[j] = v;
        }
        for (u32 i = 0; i < SORTED; ++i) sorts += numbers[i] * (i + 1u);
    }
    for (u32 i = 0; i < SINGLES; ++i) {
        union { float f; u32 u; } bits;
        bits.f = y[i];
        singles += bits.u;
    }
    OUT[0] = crc;
    OUT[1] = matrices;
    OUT[2] = singles;
    OUT[3] = sorts;
    __asm__ volatile(".long 0x04000000" : : : "memory");    /* host call 0: the end */
    for (;;) {
    }
}

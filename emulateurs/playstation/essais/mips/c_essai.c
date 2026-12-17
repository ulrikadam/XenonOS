/* PS1.XOA: a trial in C for the processor (compiled for MIPS I): sorting, a checksum, products and divisions,
 * calls: everything a game's code is made of. Its results go to the registers through `done`. */
typedef unsigned int u32;
typedef unsigned char u8;
static u32 table[256];
static u32 crc32(const u8 *data, u32 n) {
    u32 c = 0xffffffffu;
    for (u32 i = 0; i < n; ++i) c = table[(c ^ data[i]) & 255u] ^ (c >> 8);
    return ~c;
}
static void sort(int *v, int n) {
    for (int i = 1; i < n; ++i) {
        int x = v[i], j = i - 1;
        while (j >= 0 && v[j] > x) { v[j + 1] = v[j]; --j; }
        v[j + 1] = x;
    }
}
static u32 fib(u32 n) { return n < 2u ? n : fib(n - 1u) + fib(n - 2u); }
void done(u32 a, u32 b, u32 c, u32 d);
static u8 text[1024];
static int numbers[64];
void c_essai(void) {
    for (u32 n = 0; n < 256u; ++n) {
        u32 c = n;
        for (int k = 0; k < 8; ++k) c = (c & 1u) ? 0xedb88320u ^ (c >> 1) : c >> 1;
        table[n] = c;
    }
    u32 seed = 12345u;
    for (u32 i = 0; i < sizeof(text); ++i) { seed = seed * 1103515245u + 12345u; text[i] = (u8)(seed >> 16); }
    for (int i = 0; i < 64; ++i) { seed = seed * 1103515245u + 12345u; numbers[i] = (int)(seed >> 8) % 1000 - 500; }
    sort(numbers, 64);
    int ordered = 1, sum = 0;
    for (int i = 0; i < 64; ++i) { sum += numbers[i] * (i + 1); if (i && numbers[i - 1] > numbers[i]) ordered = 0; }
    done(crc32(text, sizeof(text)), (u32)sum, fib(15u), (u32)ordered * 0x1000u + (u32)(numbers[0] + 1000) / 7u);
}
/* The speed's trial: the same kind of work, `turns` times; what it found, so that nothing is left out. */
u32 c_vitesse(u32 turns) {
    u32 found = 0;
    for (u32 n = 0; n < 256u; ++n) {
        u32 c = n;
        for (int k = 0; k < 8; ++k) c = (c & 1u) ? 0xedb88320u ^ (c >> 1) : c >> 1;
        table[n] = c;
    }
    for (u32 t = 0; t < turns; ++t) {
        u32 seed = t * 2654435761u + 1u;
        for (u32 i = 0; i < sizeof(text); ++i) { seed = seed * 1103515245u + 12345u; text[i] = (u8)(seed >> 16); }
        for (int i = 0; i < 64; ++i) { seed = seed * 1103515245u + 12345u; numbers[i] = (int)(seed >> 8) % 1000 - 500; }
        sort(numbers, 64);
        found += crc32(text, sizeof(text)) + (u32)numbers[32] + fib(12u);
    }
    return found;
}

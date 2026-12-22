/* XBOX.XOA (GPL-2.0): trial program boucle (essais/essai_vitesse.py): long loops, to measure the interpreter.
 *
 * Built once for each part (-DPARTIE=n); each runs alone in its own XBE, so that the bench times it whole:
 *   0  DEC ECX / JNZ, 150 000 000 turns (300 million instructions): the processor's shortest loop;
 *   1  CRC-32 of 1 MiB, by a table, 48 times: ordinary integer C (loads, shifts, XOR, a table);
 *   2  1 MiB of words changed 192 times (a[i] = a[i] * 3 + (a[i] >> 5) + round): memory read and written;
 *   3  x87 in double precision, 10 times 4 000 000 turns of d = d * 0.99999 + 0.001 * (i & 7);
 *   4  SSE: 1024 floats, 4 at a time (MULPS, ADDPS), 12 000 times;
 *   5  a kernel call, KeGetCurrentIrql, 3 000 000 times (the price of a trap);
 * then says "BOUCLE n RESULTAT ..." by DbgPrint (essai_vitesse.py checks it against its own computation) and
 * returns 0. */
#include "xboxkrnl.h"

#ifndef PARTIE
#define PARTIE 0
#endif

#if PARTIE == 1 || PARTIE == 2
static u32 words[256u * 1024u];
#endif
#if PARTIE == 1
static u32 table[256];
#endif
#if PARTIE == 4
static float fa[1024] __attribute__((aligned(16))), fb[1024] __attribute__((aligned(16)));
#endif

int main(void) {
#if PARTIE == 0
    u32 n = 150000000u;
    __asm__ volatile("1:\n\tdecl %0\n\tjnz 1b" : "+r"(n));
    DbgPrint("BOUCLE 0 RESULTAT %u\n", n);
#elif PARTIE == 1
    const u8 *bytes = (const u8 *)words;
    u32 crc = 0;
    for (u32 i = 0; i < 256u; ++i) {
        u32 c = i;
        for (u32 k = 0; k < 8u; ++k) c = (c & 1u) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        table[i] = c;
    }
    for (u32 i = 0; i < 256u * 1024u; ++i) words[i] = i * 2654435761u;
    for (u32 round = 0; round < 48u; ++round) {
        u32 c = ~crc;
        for (u32 i = 0; i < 1024u * 1024u; ++i) c = table[(c ^ bytes[i]) & 0xFFu] ^ (c >> 8);
        crc = ~c;
    }
    DbgPrint("BOUCLE 1 RESULTAT %08X\n", crc);
#elif PARTIE == 2
    u32 sum = 0;
    for (u32 i = 0; i < 256u * 1024u; ++i) words[i] = i;
    for (u32 round = 0; round < 192u; ++round)
        for (u32 i = 0; i < 256u * 1024u; ++i) words[i] = words[i] * 3u + (words[i] >> 5) + round;
    for (u32 i = 0; i < 256u * 1024u; ++i) sum ^= words[i] + i;
    DbgPrint("BOUCLE 2 RESULTAT %08X\n", sum);
#elif PARTIE == 3
    volatile double kept = 0.0;
    u32 lo, hi;
    for (u32 round = 0; round < 10u; ++round) {
        double d = 0.0;
        for (u32 i = 0; i < 4000000u; ++i) d = d * 0.99999 + 0.001 * (double)(i & 7u);
        kept = d;
    }
    {
        double d = kept;
        u8 raw[8];
        __builtin_memcpy(raw, &d, 8);
        lo = raw[0] | (u32)raw[1] << 8 | (u32)raw[2] << 16 | (u32)raw[3] << 24;
        hi = raw[4] | (u32)raw[5] << 8 | (u32)raw[6] << 16 | (u32)raw[7] << 24;
    }
    DbgPrint("BOUCLE 3 RESULTAT %08X%08X\n", hi, lo);
#elif PARTIE == 4
    u32 sum = 0;
    for (u32 i = 0; i < 1024u; ++i) {
        fa[i] = (float)(i & 63u) * 0.25f;
        fb[i] = (float)(i % 10u) * 0.001f;
    }
    for (u32 round = 0; round < 12000u; ++round)
        for (u32 i = 0; i < 1024u; ++i) fa[i] = fa[i] * 0.999f + fb[i];
    for (u32 i = 0; i < 1024u; ++i) {
        u32 bits;
        __builtin_memcpy(&bits, &fa[i], 4);
        sum = sum * 31u + bits;
    }
    DbgPrint("BOUCLE 4 RESULTAT %08X\n", sum);
#elif PARTIE == 5
    u32 sum = 0;
    for (u32 i = 0; i < 3000000u; ++i) sum += KeGetCurrentIrql();
    DbgPrint("BOUCLE 5 RESULTAT %u\n", sum);
#endif
    return 0;
}

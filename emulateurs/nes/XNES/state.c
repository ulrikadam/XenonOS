#include "state.h"
/* 1.1: see state.h. Little-endian numbers in the header; the machine's own bytes as they are (the same
 * build, the same console: the header's size says so). 1.2: a new mark (new mappers, new fields), and the CHR RAM
 * kept as the cartridge has it: 8 or 32 KiB, or TQROM's 8 KiB beside its CHR ROM. */
#define MARK 0x32534e58u                        /* "XNS2" */
#define HEAD 16u

static u32 sum(const u8 *p, u32 n, u32 h) {
    while (n--) h = (h ^ *p++) * 16777619u;
    return h;
}

static u32 rom_sum(const Nes *n) {
    return sum(n->chr, n->chr_ram ? 0u : n->chrsize, sum(n->prg, n->prgsize, 2166136261u));
}

static void put32(u8 *p, u32 v) {
    for (u32 i = 0; i < 4u; ++i) p[i] = (u8)(v >> (i * 8u));
}

static u32 get32(const u8 *p) { return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }

static void copy(u8 *to, const u8 *from, u32 n) {
    while (n--) *to++ = *from++;
}

/* The parts kept: from ram to the picture, from the sound's registers to the sound being made. */
#define PART1_AT __builtin_offsetof(Nes, ram)
#define PART1_END __builtin_offsetof(Nes, pixels)
#define PART2_AT __builtin_offsetof(Nes, apu)
#define PART2_END __builtin_offsetof(Nes, audio)

static u32 size_of(const Nes *n) {
    return HEAD + (u32)(PART1_END - PART1_AT) + (u32)(PART2_END - PART2_AT) + n->chrram_size;
}

u32 nes_state_save(const Nes *n, u8 *out, u32 room) {
    u32 size = size_of(n), at = HEAD;
    if (!out || size > room) return 0;
    put32(out, MARK);
    put32(out + 4, (u32)sizeof(Nes));
    put32(out + 8, rom_sum(n));
    put32(out + 12, size);
    copy(out + at, (const u8 *)n + PART1_AT, (u32)(PART1_END - PART1_AT));
    at += (u32)(PART1_END - PART1_AT);
    copy(out + at, (const u8 *)n + PART2_AT, (u32)(PART2_END - PART2_AT));
    at += (u32)(PART2_END - PART2_AT);
    copy(out + at, n->chr + n->chrram_at, n->chrram_size);
    return size;
}

int nes_state_load(Nes *n, const u8 *in, u32 bytes) {
    u32 at = HEAD;
    if (!in || bytes < HEAD || get32(in) != MARK || get32(in + 4) != (u32)sizeof(Nes) || get32(in + 8) != rom_sum(n)
        || get32(in + 12) != bytes || bytes != size_of(n))
        return 0;
    /* What the cartridge said when it was read stays as it is now (the same ROM: the same). */
    u32 prgsize = n->prgsize, chrsize = n->chrsize, mapper = n->mapper, chr_ram = n->chr_ram;
    u32 chrram_at = n->chrram_at, chrram_size = n->chrram_size;
    copy((u8 *)n + PART1_AT, in + at, (u32)(PART1_END - PART1_AT));
    at += (u32)(PART1_END - PART1_AT);
    copy((u8 *)n + PART2_AT, in + at, (u32)(PART2_END - PART2_AT));
    at += (u32)(PART2_END - PART2_AT);
    copy(n->chr + chrram_at, in + at, chrram_size);
    n->prgsize = prgsize;
    n->chrsize = chrsize;
    n->mapper = mapper;
    n->chr_ram = chr_ram;
    n->chrram_at = chrram_at;
    n->chrram_size = chrram_size;
    n->audiocount = 0;
    return 1;
}

/* Two rows at a time, as the chip keeps them (8 words: 4 points of a row, the 4 below); 0x00RRGGBB made the
 * chip's bytes: blue, green, red, zero. Rows past `height`: black. */
void nes_tiles(const u32 *pixels, u32 height, u32 *tiles) {
    for (u32 y = 0; y < 256u; y += 2u) {
        u32 *rows = tiles + (y / 32u) * 256u * 32u + ((y & 31u) / 2u) * 64u, flip = (y & 8u) ? 32u : 0u;
        for (u32 x = 0; x < 256u; x += 4u) {
            u32 *o = rows + (x / 32u) * 1024u + ((((x & 31u) / 4u) * 8u) ^ flip);
            for (u32 k = 0; k < 4u; ++k) {
                u32 a = y < height ? pixels[y * 256u + x + k] & 0xffffffu : 0u;
                u32 b = y + 1u < height ? pixels[(y + 1u) * 256u + x + k] & 0xffffffu : 0u;
                o[k] = (a & 0xffu) << 24 | (a & 0xff00u) << 8 | (a & 0xff0000u) >> 8;
                o[4u + k] = (b & 0xffu) << 24 | (b & 0xff00u) << 8 | (b & 0xff0000u) >> 8;
            }
        }
    }
}

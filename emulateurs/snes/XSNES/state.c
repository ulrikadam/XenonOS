#include "state.h"
/* 0.6: see state.h. 0.7: a new mark, the sound machine is not the same (a 0.6 state is refused). */
#define MARK 0x32535358u                        /* "XSS2" */
#define HEAD 16u

static u32 sum(const u8 *p, u32 n, u32 h) {
    while (n--) h = (h ^ *p++) * 16777619u;
    return h;
}

static void put32(u8 *p, u32 v) {
    for (u32 i = 0; i < 4u; ++i) p[i] = (u8)(v >> (i * 8u));
}

static u32 get32(const u8 *p) { return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }

static void copy(u8 *to, const u8 *from, u32 n) {
    while (n--) *to++ = *from++;
}

/* From the cartridge's memory to the picture; from the picture's end to the sound being made. */
#define PART1_AT __builtin_offsetof(Snes, sram)
#define PART1_END __builtin_offsetof(Snes, pixels)
#define PART2_AT __builtin_offsetof(Snes, wramaddr)
#define PART2_END __builtin_offsetof(Snes, audio)
#define SIZE (HEAD + (u32)(PART1_END - PART1_AT) + (u32)(PART2_END - PART2_AT))

u32 snes_state_save(const Snes *n, u8 *out, u32 room) {
    u32 at = HEAD;
    if (!out || SIZE > room || !n->rom) return 0;
    put32(out, MARK);
    put32(out + 4, (u32)sizeof(Snes));
    put32(out + 8, sum(n->rom, n->size, 2166136261u));
    put32(out + 12, SIZE);
    copy(out + at, (const u8 *)n + PART1_AT, (u32)(PART1_END - PART1_AT));
    at += (u32)(PART1_END - PART1_AT);
    copy(out + at, (const u8 *)n + PART2_AT, (u32)(PART2_END - PART2_AT));
    return SIZE;
}

int snes_state_load(Snes *n, const u8 *in, u32 bytes) {
    u32 at = HEAD;
    if (!in || !n->rom || bytes != SIZE || get32(in) != MARK || get32(in + 4) != (u32)sizeof(Snes)
        || get32(in + 8) != sum(n->rom, n->size, 2166136261u) || get32(in + 12) != SIZE)
        return 0;
    copy((u8 *)n + PART1_AT, in + at, (u32)(PART1_END - PART1_AT));
    at += (u32)(PART1_END - PART1_AT);
    copy((u8 *)n + PART2_AT, in + at, (u32)(PART2_END - PART2_AT));
    n->audiocount = 0;
    return 1;
}

void snes_tiles(const u32 *pixels, u32 height, u32 *tiles) { snes_tiles_rows(pixels, height, tiles, 0, 256u); }

/* 0.11: the lines [from, to) only (both even): each pair of lines has its own words of the tiles, so that several
 * threads may each put their lines of one picture. */
void snes_tiles_rows(const u32 *pixels, u32 height, u32 *tiles, u32 from, u32 to) {
    for (u32 y = from & ~1u; y < to && y < 256u; y += 2u) {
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

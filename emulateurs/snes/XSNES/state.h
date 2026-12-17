#ifndef XSNES_STATE_H
#define XSNES_STATE_H
#include "snes.h"
/* 0.6 (XenonOS V1.32.0): the whole machine as one piece of bytes, to take a game up where it was left
 * (services of version 16): everything in Snes but the ROM's place and size, the picture and the sound being
 * made. A header first: a mark, the size of Snes as built, a sum of the ROM: another game's state, or another
 * build's, is refused. */
#define XSNES_STATE_MOST (512u * 1024u)
u32 snes_state_save(const Snes *n, u8 *out, u32 room);
int snes_state_load(Snes *n, const u8 *in, u32 bytes);
/* The picture as the graphics chip reads it (film_show): 256 points a row, rows to 256, in its tiles. */
#define XSNES_TILES_WORDS (256u * 256u)
void snes_tiles(const u32 *pixels, u32 height, u32 *tiles);
void snes_tiles_rows(const u32 *pixels, u32 height, u32 *tiles, u32 from, u32 to);     /* 0.11: lines [from, to), even. */
#endif

#ifndef XNES_STATE_H
#define XNES_STATE_H
#include "nes.h"
/* 1.1 (XenonOS V1.32.0): the whole machine as one piece of bytes, to take a game up where it was left
 * (services of version 16, game_store and game_fetch): everything in Nes but the cartridge's ROM, the picture
 * and the sound being made; the cartridge's own RAM for its pictures (CHR-RAM) too. A header first: a mark,
 * the size of Nes as built, and a sum of the ROM: a state of another game, or of another build, is refused. */
#define XNES_STATE_MOST (64u * 1024u)
u32 nes_state_save(const Nes *n, u8 *out, u32 room);
int nes_state_load(Nes *n, const u8 *in, u32 bytes);
/* 1.1: the picture as the graphics chip reads it (film_show): 256 points a row, rows to 256, in its tiles. */
#define XNES_TILES_WORDS (256u * 256u)
void nes_tiles(const u32 *pixels, u32 height, u32 *tiles);
#endif

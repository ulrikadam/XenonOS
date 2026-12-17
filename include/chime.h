#ifndef XENONOS_CHIME_H
#define XENONOS_CHIME_H
#include "xenonos.h"

/* V1.78.0 (the user's "sons de démarrage et de menu"): the interface's own sounds, made by the kernel from nothing
 * (kernel/chime.c): a few soft notes each, a sine and its octave under a short rise and a long fall. No recording,
 * nobody's jingle. A sound is a list of notes; the kernel asks for it block by block (512 stereo frames at 48 kHz,
 * 16 bits, the low byte first: what xo_sound_pcm takes) and gives the blocks to the sound driver as it has room.
 * One sound at a time: a new one takes the place of the one before. Whole numbers only. */
enum {
    XO_CHIME_MOVE,              /* The cross: another card, another row. */
    XO_CHIME_TURN,              /* LB, RB: another section, another page. */
    XO_CHIME_OPEN,              /* A. */
    XO_CHIME_BACK,              /* B. */
    XO_CHIME_START,             /* The menu takes the screen, at power-on. */
    XO_CHIMES
};
#define XO_CHIME_BLOCK 2048u    /* XO_SOUND_GRANULE. */

/* The sound `which` from its start, as loud as `volume` says (0: none, 256: full). */
void xo_chime_play(u32 which, u32 volume);
/* The next block of it into `block` (XO_CHIME_BLOCK bytes): 1; 0 when the sound is over (nothing written). */
u32 xo_chime_block(u8 *block);
u32 xo_chime_busy(void);
/* How long the sound `which` is, in milliseconds. */
u32 xo_chime_length(u32 which);

#endif

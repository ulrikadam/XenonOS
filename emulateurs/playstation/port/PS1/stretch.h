/* PS1.XOA (GPL-2.0): the sound stretched to the time the console really takes (17 December 2026, the user's
 * "Étirer le son"). While the console runs the machine slower than a real PlayStation, its sound chip makes less
 * than a second of sound a second, and what was missing was heard as gaps ("son haché": at 59 % of the speed, 26 000
 * frames a second for 44 100). Here the sound is cut in pieces of 80 ms that overlap by 8 ms, each put where it
 * best continues the one before (the overlap's likeness, looked for over 23 ms), and laid end to end at the speed of
 * the console: the same notes, as high, only slower, as the game is. When the machine keeps up with a real one
 * again, the sound goes through as it is made. Written from the description of overlap-add with a search for the
 * best overlap (SOLA, Roucos and Wilgus 1985), no code taken. Built for the console and for the PC trials
 * (essais/essai_etirer.py), from the same text. */
#ifndef PS1_STRETCH_H
#define PS1_STRETCH_H
#include "ps1.h"

#define STRETCH_RATE 44100u                     /* The machine's sound, frames a second. */
#define STRETCH_PIECE 3528u                     /* 80 ms: a piece of sound kept whole. */
#define STRETCH_OVERLAP 352u                    /* 8 ms: two pieces faded one into the other. */
#define STRETCH_SEEK 1024u                      /* 23 ms: where the next piece may start, looked for. */
#define STRETCH_KEEP 16384u                     /* Frames waiting to be used, 0.37 s at most. */
#define STRETCH_OUT 4096u                       /* Frames given to the kernel at once, at most (XO_PCM_MOST). */
#define STRETCH_AIM_MS 120u                     /* The kernel's queue kept about this full. */

/* Where the sound goes (the kernel's sound_pcm and sound_waiting, or the PC's model of them). */
struct stretch_out {
    u32 (*pcm)(const short *samples, u32 frames, u32 rate, u32 channels);
    u32 (*waiting)(void);                       /* Milliseconds still to be heard. */
};

struct stretch {
    s16 in[2u * STRETCH_KEEP];                  /* The machine's sound, not used yet (left, right). */
    u32 have;                                   /* Frames in `in`. */
    s16 tail[2u * STRETCH_OVERLAP];             /* The end of the last piece, to be faded into the next. */
    u32 resume;                                 /* Frame of `in` that follows `tail` in the machine's sound. */
    u32 started, stretching;
    u32 fraction;                               /* What was left of the last step, 1/65536ths of a frame. */
    u32 tempo;                                  /* The machine's speed against a real one, 1/65536ths. */
    u32 made, since_ms;                         /* Frames made since since_ms: the speed measured on them. */
    u32 given;                                  /* Frames given to the kernel, for the journal. */
    s16 out[2u * STRETCH_OUT];
};

void stretch_reset(struct stretch *s, u32 now_ms);
/* The sound the machine made during a picture, at `now_ms` (the console's milliseconds): given to `o`, stretched
 * when the machine is slower than a real one. */
void stretch_give(struct stretch *s, const s16 *pcm, u32 frames, u32 now_ms, const struct stretch_out *o);
/* The speed the sound is stretched to, in hundredths (100: not stretched). */
u32 stretch_percent(const struct stretch *s);

#endif

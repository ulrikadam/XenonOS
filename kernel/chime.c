/* V1.78.0: the interface's sounds (include/chime.h). */
#include "chime.h"
#include "ui_assets.h"

#define RATE 48000u
#define NOTES 12u
#define RISE 144u                           /* A note's rise: 3 ms of frames. */

struct note {
    unsigned short start_ms, length_ms;     /* When it begins in the sound; how long it takes to fall to nothing. */
    unsigned short hz;                      /* Tenths of a hertz would not be heard: whole ones. */
    unsigned short level;                   /* Of 256, before the sound's own volume. */
    unsigned short octave;                  /* How much of its octave above is mixed in, of 256. */
};
struct sound {
    u32 count;
    struct note note[NOTES];
};
/* The cross: one short high note. LB and RB: two, going up. A: a fourth up, rounder. B: the same, down. The start:
 * a chord of D rising note by note (D, A, D, F sharp, A, D) over a low D, each with its octave, each a long fall. */
static const struct sound sounds[XO_CHIMES] = {
    {1, {{0, 45, 1175, 70, 40}}},
    {2, {{0, 60, 784, 80, 50}, {38, 90, 1175, 80, 50}}},
    {2, {{0, 80, 587, 100, 70}, {55, 150, 880, 100, 70}}},
    {2, {{0, 70, 880, 90, 70}, {50, 140, 587, 90, 70}}},
    {7, {{0, 2400, 147, 70, 90}, {0, 1900, 294, 60, 80}, {130, 1800, 440, 60, 80}, {260, 1800, 587, 60, 80},
         {390, 1900, 740, 55, 80}, {520, 2000, 880, 55, 80}, {700, 2300, 1175, 50, 60}}},
};

static struct {
    u32 on, which, volume;
    u32 frame;                              /* The frame the next block starts at. */
    u32 phase[NOTES];                       /* Each note's place in its wave, of 2^32. */
} chime;

u32 xo_chime_length(u32 which) {
    u32 most = 0;
    if (which >= XO_CHIMES) return 0;
    for (u32 i = 0; i < sounds[which].count; ++i) {
        u32 end = (u32)sounds[which].note[i].start_ms + sounds[which].note[i].length_ms;
        if (end > most) most = end;
    }
    return most;
}

void xo_chime_play(u32 which, u32 volume) {
    if (which >= XO_CHIMES || !volume) {
        chime.on = 0;
        return;
    }
    chime.which = which;
    chime.volume = volume > 256u ? 256u : volume;
    chime.frame = 0;
    for (u32 i = 0; i < NOTES; ++i) chime.phase[i] = 0;
    chime.on = 1;
}

u32 xo_chime_busy(void) { return chime.on; }

u32 xo_chime_block(u8 *block) {
    if (!chime.on || !block) return 0;
    const struct sound *s = &sounds[chime.which];
    u32 frames = XO_CHIME_BLOCK / 4u, all = xo_chime_length(chime.which) * (RATE / 1000u);
    if (chime.frame >= all) {
        chime.on = 0;
        return 0;
    }
    for (u32 f = 0; f < frames; ++f) {
        int sum = 0;
        u32 at = chime.frame + f;
        for (u32 i = 0; i < s->count; ++i) {
            const struct note *n = &s->note[i];
            u32 start = (u32)n->start_ms * (RATE / 1000u), length = (u32)n->length_ms * (RATE / 1000u);
            if (at < start || at >= start + length) continue;
            u32 age = at - start, left = 256u - age * 256u / length;        /* 256 at its start, 0 at its end. */
            u32 fall = left * left >> 8;                                    /* Faster at first: a struck note. */
            u32 gain = (age < RISE ? fall * age / RISE : fall) * n->level >> 8;
            chime.phase[i] += (u32)n->hz * (0xffffffffu / RATE);
            int wave = xo_sine[chime.phase[i] >> 22];
            int above = xo_sine[(chime.phase[i] >> 21) & 1023u];
            sum += (wave + above * (int)n->octave / 256) * (int)gain / 256;
        }
        sum = sum * (int)chime.volume / 256;                                /* xo_sine is of 16384: half the range. */
        if (sum > 32767) sum = 32767;
        if (sum < -32768) sum = -32768;
        u32 word = (u32)sum & 0xffffu;
        block[4u * f] = block[4u * f + 2u] = (u8)word;
        block[4u * f + 1u] = block[4u * f + 3u] = (u8)(word >> 8);
    }
    chime.frame += frames;
    return 1;
}

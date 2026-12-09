/* NOM.XOA: sounds, from "python xoa.py new NOM --modele son". A plays a tune of square-wave notes (sound_note),
 * X a chord made by the program itself, sample by sample (sound_pcm), Y the file SON.WAV of the program's
 * folder when there is one (16-bit PCM, mono or stereo), B leaves.
 *
 * What it shows of libxo: xo_beep, a sound built in memory and played with xo_sound_play (xo_frame feeds it
 * to the kernel a piece at a time), xo_sound_load for a WAV file, the sine of xo_sin without floating point.
 * Try it on the PC first: python xoa.py run NOM */
#define XO_APP_NEEDS 11                         /* sound_pcm (V1.15.0). */
#include "xo.h"

#define RATE 48000u
#define SECONDS 2u

static void screen(const char *said) {
    xo->clear();
    xo->color(XO_COLOR_TITLE);
    xo_printf("NOM - DES SONS AVEC LIBXO\n\n");
    xo->color(XO_COLOR_WHITE);
    xo_printf("A : UN AIR EN NOTES\nX : UN ACCORD FAIT PAR LE PROGRAMME\nY : SON.WAV\nB : QUITTER\n\n");
    xo->color(XO_COLOR_GREEN);
    xo_printf("%s\n", said);
}

/* Three notes at once (do, mi, sol), fading out: 2 seconds, stereo, built with integer sines. */
static u32 make_chord(struct xo_sound *chord) {
    static const u32 hertz[3] = {262, 330, 392};
    u32 frames = RATE * SECONDS;
    chord->samples = (short *)xo_alloc(frames * 2u * 2u);
    if (!chord->samples) return 0;
    chord->frames = frames;
    chord->rate = RATE;
    chord->channels = 2;
    /* Each note's angle, in 65536ths of a 4096th of a turn, grows by hertz * 4096 * 65536 / RATE a sample
     * (no 64-bit division: the console's compiler has no library for it). */
    u32 phase[3] = {0, 0, 0}, step[3];
    for (u32 k = 0; k < 3u; ++k) step[k] = hertz[k] * (XO_TURN * 65536u / RATE);
    for (u32 i = 0; i < frames; ++i) {
        int sum = 0;
        for (u32 k = 0; k < 3u; ++k) {
            sum += xo_sin(phase[k] >> 16);
            phase[k] += step[k];
        }
        int fade = (int)(frames - i) * 256 / (int)frames;          /* 256 at the start, 0 at the end. */
        short v = (short)((sum / 3 / 8) * fade / 256);             /* 65536ths to a quiet 16-bit sample. */
        chord->samples[2u * i] = v;
        chord->samples[2u * i + 1u] = v;
    }
    return 1;
}

static u32 run(const struct xo_api *api) {
    static const u32 tune[8] = {523, 587, 659, 698, 784, 880, 988, 1047};
    struct xo_sound chord, file;
    xo_begin(api);
    u32 have_chord = make_chord(&chord), have_file = xo_sound_load(&file, "SON.WAV");
    screen(have_file ? "SON.WAV EST LA." : "PAS DE SON.WAV A COTE DU PROGRAMME.");
    for (;;) {
        xo_frame(60);
        if (xo_pressed(XO_PAD_B)) break;
        if (xo_pressed(XO_PAD_A)) {
            for (u32 i = 0; i < 8u; ++i) xo_beep(tune[i], 150);
            screen("UN AIR : HUIT NOTES DANS LA FILE DU NOYAU.");
        } else if (xo_pressed(XO_PAD_X) && have_chord) {
            xo_sound_play(&chord);
            screen("UN ACCORD : DO, MI, SOL.");
        } else if (xo_pressed(XO_PAD_Y) && have_file) {
            xo_sound_play(&file);
            screen("SON.WAV.");
        }
    }
    xo_sound_stop();
    if (have_chord) xo_sound_free(&chord);
    if (have_file) xo_sound_free(&file);
    return 0;
}

XO_APP(run);

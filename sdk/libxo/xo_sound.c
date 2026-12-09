/* libxo: notes and WAV sounds (xo.h). */
#define XO_APP_LIBRARY 1                       /* One of libxo's own files (xo_app.h). */
#include "xo.h"

#define PIECE 1024u                             /* Frames given to sound_pcm at a time. */
#define AHEAD 2u                                /* Pieces kept waiting in the kernel. */

static const struct xo_sound *playing;
static u32 played;

void xo_beep(u32 frequency_hz, u32 duration_ms) { xo->sound_note(frequency_hz, duration_ms, 60); }

static u32 little16(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8; }
static u32 little32(const u8 *p) { return little16(p) | little16(p + 2) << 16; }

u32 xo_sound_load(struct xo_sound *sound, const char *name) {
    u32 bytes = 0;
    memset(sound, 0, sizeof(*sound));
    u8 *file = (u8 *)xo_file_load(name, &bytes);
    if (!file) return 0;
    u32 ok = 0, at = 12, channels = 0, rate = 0, bits = 0;
    if (bytes >= 12u && !memcmp(file, "RIFF", 4) && !memcmp(file + 8, "WAVE", 4)) {
        while (at + 8u <= bytes) {              /* Its pieces: "fmt " then "data", others passed by. */
            u32 size = little32(file + at + 4);
            const u8 *body = file + at + 8;
            if (size > bytes - at - 8u) size = bytes - at - 8u;
            if (!memcmp(file + at, "fmt ", 4) && size >= 16u) {
                channels = little16(body + 2);
                rate = little32(body + 4);
                bits = little16(body + 14);
                ok = little16(body) == 1u && bits == 16u && (channels == 1u || channels == 2u)
                     && rate >= XO_PCM_RATE_LEAST && rate <= XO_PCM_RATE_MOST;
            } else if (!memcmp(file + at, "data", 4) && ok) {
                u32 frames = size / (2u * channels);
                sound->samples = (short *)xo_alloc(frames * 2u * channels + 4u);
                if (!sound->samples) break;
                for (u32 i = 0; i < frames * channels; ++i)     /* Little end first in the file. */
                    sound->samples[i] = (short)little16(body + 2u * i);
                sound->frames = frames;
                sound->rate = rate;
                sound->channels = channels;
                break;
            }
            at += 8u + size + (size & 1u);
        }
    }
    xo_free(file);
    return sound->samples != 0;
}

void xo_sound_free(struct xo_sound *sound) {
    if (playing == sound) xo_sound_stop();
    xo_free(sound->samples);
    memset(sound, 0, sizeof(*sound));
}

void xo_sound_play(const struct xo_sound *sound) {
    playing = sound && sound->samples ? sound : 0;
    played = 0;
    xo_sound_update();
}

void xo_sound_stop(void) {
    playing = 0;
    played = 0;
}

u32 xo_sound_playing(void) { return playing != 0; }

void xo_sound_update(void) {
    if (!playing || xo->version < 11u) return;
    /* Keeps a little ahead of what is heard: a piece at a time, as long as the kernel takes them. */
    for (u32 turn = 0; turn < AHEAD && played < playing->frames; ++turn) {
        if (xo->sound_waiting() > PIECE * AHEAD) break;
        u32 frames = playing->frames - played;
        if (frames > PIECE) frames = PIECE;
        u32 taken = xo->sound_pcm(playing->samples + played * playing->channels, frames, playing->rate,
                                  playing->channels);
        played += taken;
        if (taken < frames) break;
    }
    if (played >= playing->frames) {
        xo->sound_pcm(0, 0, playing->rate, playing->channels);     /* The end: what is left is heard. */
        playing = 0;
    }
}

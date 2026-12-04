#ifndef XENONOS_WAV_H
#define XENONOS_WAV_H
#include "xenonos.h"

/* Sound files of the WAV kind, uncompressed (PCM): 8, 16, 24 or 32 bits,
 * any number of channels (the first two are played), 4 000 to 192 000
 * frames a second. Turned into what the console plays: 48 000 frames a
 * second, 16 bits, stereo, low byte first. Pure calculation: the caller
 * reads the file (docs/SON.md). A file is untrusted. */
enum { XO_WAV_OK, XO_WAV_BAD_ARGUMENT, XO_WAV_NOT_WAV, XO_WAV_UNSUPPORTED, XO_WAV_BAD_FILE };

struct xo_wav {
    u32 rate, channels, sample_bytes, frame_bytes;
    u32 data_offset, data_bytes;        /* Where the sound is in the file; whole frames only. */
    u32 phase;                          /* Position between two frames, out of 48 000. */
    int before[2];
};

/* 1 when the name ends in ".WAV", whatever the case. */
u32 xo_wav_is(const char *name);
/* Reads the description at the start of the file: `head` holds its first
 * `bytes` bytes (8192 are plenty), `file_bytes` is its whole size. */
u32 xo_wav_open(const u8 *head, u32 bytes, u32 file_bytes, struct xo_wav *);
/* Starts again from silence (after a jump in the file). */
void xo_wav_restart(struct xo_wav *);
/* Makes frames to play from `frames` frames of the file at `in`. Stops when
 * `out` holds `capacity` frames (4 bytes each) or when the input is used
 * up. Returns the frames made; `used` receives the frames of input passed. */
u32 xo_wav_convert(struct xo_wav *, const u8 *in, u32 frames, u32 *used, u8 *out, u32 capacity);

#endif

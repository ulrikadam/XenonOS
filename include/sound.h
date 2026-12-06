#ifndef XENONOS_SOUND_H
#define XENONOS_SOUND_H
#include "xenonos.h"

/* Sound output: square-wave notes mixed by the kernel into the console's
 * audio controller (48 kHz, 16-bit stereo). See docs/SON.md.
 * The audio path itself (DAC, HDMI audio) is the one XeLL set up before
 * starting the kernel: this driver only takes over the sample buffer.
 */
#define XO_SOUND_BUFFER_BYTES 65536u
#define XO_SOUND_GRANULE 2048u          /* One descriptor: 512 stereo frames. */
#define XO_SOUND_QUEUE 16u              /* Notes waiting to be played. */

/* Memory handed to the audio controller, and nothing else. */
extern u8 xo_sound_buffer[XO_SOUND_BUFFER_BYTES];
extern u8 xo_sound_table[256];

/* Points the controller at the kernel's (silent) buffer. Returns 0. */
u32 xo_sound_start(void);
/* Queues a note: frequency 20-12000 Hz (0 = silence), duration up to 5 s,
 * volume 0-100. Returns 0 when queued, 1 when refused (queue full, not
 * started, bad duration). */
u32 xo_sound_note(u32 frequency_hz, u32 duration_ms, u32 volume);
void xo_sound_stop(void);               /* Forgets the notes not yet played. */
u32 xo_sound_busy(void);                /* 1 while notes remain to be rendered. */
/* Call often: keeps about 30 ms of audio ahead of the controller. */
void xo_sound_pump(void);
/* Ready-made sound (an audio CD): how many blocks of 2048 bytes (512 stereo
 * frames at 48 kHz, 16 bits, low byte first) can be queued now, and the
 * call that queues one. About a third of a second can wait in the ring. */
u32 xo_sound_room(void);
u32 xo_sound_pcm(const u8 *block);
/* V1.15.0: the bytes queued that the controller has not played yet. */
u32 xo_sound_unplayed(void);

/* Raw position register, for diagnostics: read descriptor in bits 0-4, last
 * valid descriptor in bits 8-12, bytes left in the current one above. */
u32 xo_sound_position(void);

#endif

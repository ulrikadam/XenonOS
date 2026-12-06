/* LECTEUR.XOA (docs/LECTEUR.md): what its files share. main.c reads the
 * file and shows it; libc.c is its small C library; mp3.c, flac.c and
 * ogg.c each hold one of the decoders of apps/lecteur/third_party, built
 * apart because their names would meet. */
#ifndef LECTEUR_H
#define LECTEUR_H
#include <stdint.h>
#include <stddef.h>

/* libc.c: the memory lent by the kernel, handed out by malloc. */
void lecteur_heap(void *base, uint32_t bytes);
uint32_t lecteur_heap_used(void);
/* V1.17.0: the place reached, and everything handed out after it taken back. */
uint32_t lecteur_heap_mark(void);
void lecteur_heap_back(uint32_t mark);

/* main.c: the file being played, read through the kernel from a place of
 * its own (for dr_flac): the bytes read; 1 once moved (0 from the start, 1
 * from here, 2 from the end), 0 when that is outside the file; the place. */
uint32_t lecteur_read(void *out, uint32_t bytes);
int lecteur_seek(int64_t offset, int origin);
uint32_t lecteur_tell(void);
/* V1.16.0: bytes from anywhere in the file (the place above is not moved). */
uint32_t lecteur_get(uint32_t offset, void *out, uint32_t bytes);

/* mp3.c: MPEG audio, layers I, II and III (minimp3). One frame from `in`:
 * the samples given for each channel (0: none), and what the frame is;
 * `bytes` in it is always what can be passed (junk included), 0 when more
 * of the file is needed. pcm 0: the frame is only looked at. */
#define MP3_MOST_SAMPLES 2304
struct mp3_frame { int bytes, offset, channels, rate, layer, kbps; };
void mp3_restart(void);
int mp3_decode(const uint8_t *in, int bytes, int16_t *pcm, struct mp3_frame *frame);

/* flac.c: FLAC (dr_flac), read through lecteur_read from the file's start.
 * The frames come with all their channels, side by side. */
struct flac_about { uint32_t rate, channels, bits, frames; };
int flac_open(struct flac_about *about);
uint32_t flac_decode(int16_t *out, uint32_t frames);
int flac_seek(uint32_t frame);

/* ogg.c: Ogg Vorbis (stb_vorbis, pushed data). ogg_open: 1 when the
 * headers were read (`used`: their bytes), 0 when more of the start of the
 * file is needed, -1 when it is not Vorbis or is damaged. ogg_decode: the
 * bytes used (0 with no frames: more is needed); `frames` stereo frames
 * written (left, right). The position: the stream's frame, -1 unknown. */
struct ogg_about { uint32_t rate, channels; };
int ogg_open(const uint8_t *data, int bytes, int *used, char *memory, int memory_bytes, struct ogg_about *about);
int ogg_decode(const uint8_t *data, int bytes, int16_t *stereo, int *frames);
void ogg_flush(void);
int64_t ogg_position(void);
const char *ogg_comment(int index);            /* "NAME=value", 0 after the last. */
#define OGG_MOST_FRAMES 4096

/* aac.c (V1.16.0): AAC (faad2) in an MP4 box (minimp4) or as ADTS frames.
 * aac_open_mp4: 1 when an AAC track was found and its decoder made ready, 0
 * when the box holds no AAC, -1 when it is damaged; then each frame, as
 * stereo frames (0: none this time; `over` once it is over), the frames a
 * second it says (HE-AAC doubles them). aac_seek_mp4 goes to the frame of
 * the box holding that sound frame and returns where that frame begins.
 * ADTS: the start of the stream (`skip`: the bytes before the first frame),
 * then a frame at a time from `data`: the bytes used (-1: none could be). */
struct aac_about { uint32_t rate, channels, frames, kbps; };
int aac_open_mp4(uint32_t size, struct aac_about *about);
const char *aac_tag(int which);                 /* 0 title, 1 artist, 2 album: UTF-8, or 0. */
uint32_t aac_decode_mp4(int16_t *stereo, uint32_t most, uint32_t *rate, int *over);
uint32_t aac_seek_mp4(uint32_t target);
int aac_open_adts(const uint8_t *data, uint32_t bytes, struct aac_about *about, uint32_t *skip);
int aac_decode_adts(const uint8_t *data, uint32_t bytes, int16_t *stereo, uint32_t most, uint32_t *frames,
                    uint32_t *rate);
void aac_reset(void);

/* spectre.c (V1.16.0): the bars. The frames decoded are pushed as they come;
 * the levels (0 to 1) of `count` bands are those of the 1024 frames before
 * the one being heard (its number among those pushed). */
void spectre_debut(void);
void spectre_pousse(const int16_t *stereo, uint32_t frames);
uint32_t spectre_compte(void);
void spectre_mesure(uint32_t heard, uint32_t rate, float *levels, uint32_t count);

#endif

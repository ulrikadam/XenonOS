/* LECTEUR.XOA: FLAC, by dr_flac (public domain or MIT-0,
 * third_party/dr_flac.h, unchanged; THIRD_PARTY.md). The file is read
 * through main.c (lecteur_read), its memory taken from libc.c. Without
 * the vector code, nor files of its own, nor FLAC inside Ogg. */
#include "lecteur.h"
#include <stdlib.h>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#define DR_FLAC_NO_SIMD
#define DR_FLAC_NO_WCHAR
#define DR_FLAC_NO_OGG
#include "third_party/dr_flac.h"
#pragma clang diagnostic pop

static drflac *flac;

static size_t on_read(void *user, void *out, size_t bytes) {
    (void)user;
    return lecteur_read(out, (uint32_t)bytes);
}

static drflac_bool32 on_seek(void *user, int offset, drflac_seek_origin origin) {
    (void)user;
    return (drflac_bool32)lecteur_seek(offset, origin == DRFLAC_SEEK_SET ? 0 : origin == DRFLAC_SEEK_CUR ? 1 : 2);
}

static drflac_bool32 on_tell(void *user, drflac_int64 *cursor) {
    (void)user;
    *cursor = lecteur_tell();
    return 1;
}

static void *on_malloc(size_t bytes, void *user) {
    (void)user;
    return malloc(bytes);
}

static void *on_realloc(void *old, size_t bytes, void *user) {
    (void)user;
    return realloc(old, bytes);
}

static void on_free(void *block, void *user) {
    (void)user;
    free(block);
}

int flac_open(struct flac_about *about) {
    drflac_allocation_callbacks memory = {0, on_malloc, on_realloc, on_free};
    if (!lecteur_seek(0, 0)) return 0;
    flac = drflac_open(on_read, on_seek, on_tell, 0, &memory);
    if (!flac) return 0;
    about->rate = flac->sampleRate;
    about->channels = flac->channels;
    about->bits = flac->bitsPerSample;
    about->frames = flac->totalPCMFrameCount > 0xffffffffull ? 0xffffffffu : (uint32_t)flac->totalPCMFrameCount;
    return 1;
}

uint32_t flac_decode(int16_t *out, uint32_t frames) {
    return flac ? (uint32_t)drflac_read_pcm_frames_s16(flac, frames, out) : 0;
}

int flac_seek(uint32_t frame) { return flac ? (int)drflac_seek_to_pcm_frame(flac, frame) : 0; }

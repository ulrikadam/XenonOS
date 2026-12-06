/* LECTEUR.XOA: MPEG audio, layers I, II and III, by minimp3 (CC0,
 * third_party/minimp3.h, unchanged; THIRD_PARTY.md). Without the vector
 * code: the console's processor runs the plain C. */
#include "lecteur.h"

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_NO_SIMD
#include "third_party/minimp3.h"
#pragma clang diagnostic pop

static mp3dec_t decoder;

void mp3_restart(void) { mp3dec_init(&decoder); }

int mp3_decode(const uint8_t *in, int bytes, int16_t *pcm, struct mp3_frame *frame) {
    mp3dec_frame_info_t info;
    memset(&info, 0, sizeof(info));
    int samples = bytes > 0 ? mp3dec_decode_frame(&decoder, in, bytes, pcm, &info) : 0;
    frame->bytes = info.frame_bytes;
    frame->offset = info.frame_offset;
    frame->channels = info.channels;
    frame->rate = info.hz;
    frame->layer = info.layer;
    frame->kbps = info.bitrate_kbps;
    return samples;
}

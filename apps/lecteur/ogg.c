/* LECTEUR.XOA: Ogg Vorbis, by stb_vorbis (MIT or public domain,
 * third_party/stb_vorbis.c, unchanged; THIRD_PARTY.md), given the file by
 * pieces (its "pushdata" way): main.c reads, this file decodes. Its memory
 * is the piece main.c hands it, never malloc. */
#include "lecteur.h"

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PULLDATA_API
#include "third_party/stb_vorbis.c"
#pragma clang diagnostic pop

static stb_vorbis *vorbis;
static stb_vorbis_alloc memory_given;

int ogg_open(const uint8_t *data, int bytes, int *used, char *memory, int memory_bytes, struct ogg_about *about) {
    int error = 0, consumed = 0;
    memory_given.alloc_buffer = memory;
    memory_given.alloc_buffer_length_in_bytes = memory_bytes;
    vorbis = stb_vorbis_open_pushdata(data, bytes, &consumed, &error, &memory_given);
    if (!vorbis) return error == VORBIS_need_more_data ? 0 : -1;
    stb_vorbis_info info = stb_vorbis_get_info(vorbis);
    about->rate = info.sample_rate;
    about->channels = (uint32_t)info.channels;
    *used = consumed;
    return 1;
}

static int16_t sample(float value) {
    float scaled = value * 32767.0f;
    if (scaled >= 32767.0f) return 32767;
    if (scaled <= -32768.0f) return -32768;
    return (int16_t)(scaled + (scaled >= 0.0f ? 0.5f : -0.5f));
}

int ogg_decode(const uint8_t *data, int bytes, int16_t *stereo, int *frames) {
    int channels = 0, samples = 0;
    float **output = 0;
    *frames = 0;
    if (!vorbis || bytes <= 0) return 0;
    int used = stb_vorbis_decode_frame_pushdata(vorbis, data, bytes, &channels, &output, &samples);
    if (samples <= 0 || channels <= 0 || !output) return used;
    if (samples > OGG_MOST_FRAMES) samples = OGG_MOST_FRAMES;
    /* Vorbis's order: 3, 5 to 8 channels are left, centre, right, ...;
     * 4 are front left, front right, back left, back right. */
    int left = 0, right = channels == 1 ? 0 : channels == 2 || channels == 4 ? 1 : 2;
    int centre = channels == 3 || channels >= 5 ? 1 : -1;
    for (int i = 0; i < samples; ++i) {
        float l = output[left][i], r = output[right][i];
        if (centre >= 0) {
            l += 0.5f * output[centre][i];
            r += 0.5f * output[centre][i];
        }
        stereo[i * 2] = sample(l);
        stereo[i * 2 + 1] = sample(r);
    }
    *frames = samples;
    return used;
}

void ogg_flush(void) {
    if (vorbis) stb_vorbis_flush_pushdata(vorbis);
}

int64_t ogg_position(void) { return vorbis ? stb_vorbis_get_sample_offset64(vorbis) : -1; }

const char *ogg_comment(int index) {
    if (!vorbis) return 0;
    stb_vorbis_comment comments = stb_vorbis_get_comment(vorbis);
    return index >= 0 && index < comments.comment_list_length ? comments.comment_list[index] : 0;
}

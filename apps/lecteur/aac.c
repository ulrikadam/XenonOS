/* LECTEUR.XOA: AAC (V1.16.0), by faad2 (GPL version 2 or later,
 * third_party/faad2, unchanged; THIRD_PARTY.md), in an MP4 box read by
 * minimp4 (CC0, third_party/minimp4.h, unchanged: an .M4A), or as ADTS
 * frames one after the other (an .AAC). As the GPL's section 2c asks, the
 * screen says "Code from FAAD2 is copyright (c) Nero AG, www.nero.com" while
 * an AAC plays (main.c). Five channels and more are mixed into two by faad2. */
#include "lecteur.h"
#include <stdlib.h>
#include <string.h>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#define MINIMP4_IMPLEMENTATION
#include "third_party/minimp4.h"
#include "third_party/faad2/include/neaacdec.h"
#pragma clang diagnostic pop

static NeAACDecHandle decoder;
static MP4D_demux_t demux;
static int demux_open;
static unsigned track, next_frame, frame_samples;
static uint8_t frame[32768];                    /* An AAC frame is 768 bytes a channel at most. */

static int read_callback(int64_t offset, void *buffer, size_t size, void *token) {
    (void)token;
    if (offset < 0 || offset > 0xffffffffll || size > 0xffffffffu) return 1;
    return lecteur_get((uint32_t)offset, buffer, (uint32_t)size) == size ? 0 : 1;
}

static int decoder_new(void) {
    decoder = NeAACDecOpen();
    if (!decoder) return 0;
    NeAACDecConfigurationPtr setting = NeAACDecGetCurrentConfiguration(decoder);
    setting->outputFormat = FAAD_FMT_16BIT;
    setting->downMatrix = 1;
    NeAACDecSetConfiguration(decoder, setting);
    return 1;
}

static uint32_t to_stereo(const int16_t *pcm, const NeAACDecFrameInfo *info, int16_t *stereo, uint32_t most) {
    uint32_t channels = info->channels, frames = channels ? (uint32_t)(info->samples / channels) : 0;
    if (frames > most) frames = most;
    for (uint32_t i = 0; i < frames; ++i) {
        stereo[i * 2u] = pcm[i * channels];
        stereo[i * 2u + 1u] = pcm[i * channels + (channels > 1u ? 1u : 0u)];
    }
    return frames;
}

int aac_open_mp4(uint32_t size, struct aac_about *about) {
    memset(&demux, 0, sizeof(demux));
    demux_open = 0;
    if (!MP4D_open(&demux, read_callback, 0, size)) return -1;
    demux_open = 1;
    for (track = 0; track < demux.track_count; ++track) {
        const MP4D_track_t *t = &demux.track[track];
        unsigned kind = t->object_type_indication;
        if (t->handler_type == MP4D_HANDLER_TYPE_SOUN && t->dsi && t->dsi_bytes
            && (kind == MP4_OBJECT_TYPE_AUDIO_ISO_IEC_14496_3 || (kind >= 0x66u && kind <= 0x68u)))
            break;
    }
    if (track >= demux.track_count) return 0;
    const MP4D_track_t *t = &demux.track[track];
    unsigned long rate = 0;
    unsigned char channels = 0;
    if (!decoder_new() || NeAACDecInit2(decoder, t->dsi, t->dsi_bytes, &rate, &channels) < 0) return -1;
    about->rate = (uint32_t)rate;
    about->channels = channels;
    about->kbps = t->avg_bitrate_bps / 1000u;
    about->frames = 0;
    if (t->timescale) {
        double seconds = ((double)t->duration_hi * 4294967296.0 + t->duration_lo) / t->timescale;
        double frames = seconds * (double)rate;
        about->frames = frames > 0.0 && frames < 4294967295.0 ? (uint32_t)frames : 0;
    }
    unsigned bytes = 0, dts = 0, pts = 0, duration = 0;
    int sync = 0;
    MP4D_frame_offset(&demux, track, 0, &bytes, &dts, &pts, &duration, &sync);
    frame_samples = duration && t->timescale ? (unsigned)((double)duration * rate / t->timescale) : 1024u;
    if (!frame_samples || frame_samples > 8192u) frame_samples = 1024u;
    next_frame = 0;
    return 1;
}

const char *aac_tag(int which) {
    if (!demux_open) return 0;
    const unsigned char *tag = which == 0 ? demux.tag.title : which == 1 ? demux.tag.artist : demux.tag.album;
    return (const char *)tag;
}

uint32_t aac_decode_mp4(int16_t *stereo, uint32_t most, uint32_t *rate, int *over) {
    const MP4D_track_t *t = &demux.track[track];
    *over = 0;
    for (uint32_t tries = 0; tries < 16u && next_frame < t->sample_count; ++tries) {
        unsigned bytes = 0, dts = 0, pts = 0, duration = 0;
        int sync = 0;
        MP4D_file_offset_t at = MP4D_frame_offset(&demux, track, next_frame, &bytes, &dts, &pts, &duration, &sync);
        ++next_frame;
        if (!bytes || bytes > sizeof(frame) || at > 0xffffffffull) continue;
        if (lecteur_get((uint32_t)at, frame, bytes) != bytes) {
            *over = 1;                          /* It can no longer be read: it ends there. */
            return 0;
        }
        NeAACDecFrameInfo info;
        memset(&info, 0, sizeof(info));
        int16_t *pcm = NeAACDecDecode(decoder, &info, frame, bytes);
        if (info.error || !pcm || !info.samples || !info.channels) continue;
        *rate = (uint32_t)info.samplerate;
        return to_stereo(pcm, &info, stereo, most);
    }
    *over = next_frame >= t->sample_count;
    return 0;
}

uint32_t aac_seek_mp4(uint32_t target) {
    const MP4D_track_t *t = &demux.track[track];
    uint32_t index = target / frame_samples;
    if (index > t->sample_count) index = t->sample_count;
    next_frame = index;
    NeAACDecPostSeekReset(decoder, (long)index);
    return index * frame_samples;
}

int aac_open_adts(const uint8_t *data, uint32_t bytes, struct aac_about *about, uint32_t *skip) {
    unsigned long rate = 0;
    unsigned char channels = 0;
    demux_open = 0;
    if (!decoder_new()) return -1;
    long used = NeAACDecInit(decoder, (unsigned char *)data, bytes, &rate, &channels);
    if (used < 0 || !rate) return -1;
    about->rate = (uint32_t)rate;
    about->channels = channels;
    about->kbps = 0;
    about->frames = 0;
    *skip = (uint32_t)used;
    return 1;
}

int aac_decode_adts(const uint8_t *data, uint32_t bytes, int16_t *stereo, uint32_t most, uint32_t *frames,
                    uint32_t *rate) {
    NeAACDecFrameInfo info;
    memset(&info, 0, sizeof(info));
    *frames = 0;
    int16_t *pcm = NeAACDecDecode(decoder, &info, (unsigned char *)data, bytes);
    if (info.error || !pcm) return info.bytesconsumed ? (int)info.bytesconsumed : -1;
    if (info.samples && info.channels) {
        *rate = (uint32_t)info.samplerate;
        *frames = to_stereo(pcm, &info, stereo, most);
    }
    return (int)info.bytesconsumed;
}

void aac_reset(void) {
    if (decoder) NeAACDecPostSeekReset(decoder, 0);
}

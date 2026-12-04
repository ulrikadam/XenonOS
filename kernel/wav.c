#include "wav.h"

/* See include/wav.h. Written from the description of the RIFF/WAVE format:
 * a list of pieces, each with a four-letter name and a length; "fmt " says
 * how the sound is stored, "data" holds it.
 */
#define PLAYED 48000u

static u32 le16(const u8 *p) { return p[0] | ((u32)p[1] << 8); }
static u32 le32(const u8 *p) { return le16(p) | (le16(p + 2) << 16); }
static u32 named(const u8 *p, const char *name) {
    return p[0] == (u8)name[0] && p[1] == (u8)name[1] && p[2] == (u8)name[2] && p[3] == (u8)name[3];
}

u32 xo_wav_is(const char *name) {
    u32 length = 0;
    if (!name) return 0;
    while (name[length]) ++length;
    if (length <= 4u || name[length - 4u] != '.') return 0;
    const char *e = name + length - 3u;
    return (e[0] == 'W' || e[0] == 'w') && (e[1] == 'A' || e[1] == 'a') && (e[2] == 'V' || e[2] == 'v');
}

void xo_wav_restart(struct xo_wav *w) {
    if (!w) return;
    w->phase = PLAYED;                  /* The first frame read becomes the frame before. */
    w->before[0] = w->before[1] = 0;
}

u32 xo_wav_open(const u8 *head, u32 bytes, u32 file_bytes, struct xo_wav *w) {
    if (!head || !w) return XO_WAV_BAD_ARGUMENT;
    w->rate = w->channels = w->sample_bytes = w->frame_bytes = w->data_offset = w->data_bytes = 0;
    xo_wav_restart(w);
    if (bytes > file_bytes) bytes = file_bytes;
    if (bytes < 12u || !named(head, "RIFF") || !named(head + 8, "WAVE")) return XO_WAV_NOT_WAV;
    u32 described = 0;
    for (u32 at = 12; at <= bytes - 8u && at + 8u <= bytes;) {
        u32 length = le32(head + at + 4u);
        if (named(head + at, "fmt ")) {
            if (length < 16u || length > bytes - at - 8u) return XO_WAV_BAD_FILE;
            const u8 *f = head + at + 8u;
            u32 kind = le16(f), bits = le16(f + 14);
            /* "Extensible": the real kind is further on. */
            if (kind == 0xfffeu && length >= 26u) kind = le16(f + 24);
            if (kind != 1u) return XO_WAV_UNSUPPORTED;              /* Compressed, or decimal numbers. */
            w->channels = le16(f + 2);
            w->rate = le32(f + 4);
            w->frame_bytes = le16(f + 12);
            if (bits != 8u && bits != 16u && bits != 24u && bits != 32u) return XO_WAV_UNSUPPORTED;
            w->sample_bytes = bits / 8u;
            if (!w->channels || w->channels > 8u || w->rate < 4000u || w->rate > 192000u)
                return XO_WAV_UNSUPPORTED;
            if (w->frame_bytes != w->channels * w->sample_bytes) return XO_WAV_BAD_FILE;
            described = 1;
        } else if (named(head + at, "data")) {
            if (!described) return XO_WAV_BAD_FILE;
            u32 start = at + 8u, room = file_bytes - start;
            /* A length of zero or beyond the file: a recording cut short. Play what is there. */
            if (!length || length > room) length = room;
            w->data_offset = start;
            w->data_bytes = length - length % w->frame_bytes;
            return w->data_bytes ? XO_WAV_OK : XO_WAV_BAD_FILE;
        }
        u32 step = 8u + length + (length & 1u);                     /* Pieces start on even places. */
        if (step < length || step > bytes - at) break;              /* The next one is out of reach. */
        at += step;
    }
    return described ? XO_WAV_UNSUPPORTED : XO_WAV_BAD_FILE;       /* No sound found in the part read. */
}

/* One sample as a 16-bit number: the two highest bytes, or the single byte
 * of an 8-bit sound, which counts from 0 instead of around 0. */
static int sample(const u8 *p, u32 bytes) {
    if (bytes == 1u) return ((int)p[0] - 128) * 256;
    int value = (int)(p[bytes - 2u] | ((u32)p[bytes - 1u] << 8));
    return value >= 32768 ? value - 65536 : value;
}

u32 xo_wav_convert(struct xo_wav *w, const u8 *in, u32 frames, u32 *used, u8 *out, u32 capacity) {
    u32 made = 0, at = 0;
    if (used) *used = 0;
    if (!w || !in || !out || !used || !w->frame_bytes || !w->rate) return 0;
    u32 right = w->channels > 1u ? w->sample_bytes : 0;             /* One channel: the same on both sides. */
    while (made < capacity) {
        /* Step over the frames already passed. */
        while (w->phase >= PLAYED && at < frames) {
            const u8 *frame = in + at * w->frame_bytes;
            w->before[0] = sample(frame, w->sample_bytes);
            w->before[1] = sample(frame + right, w->sample_bytes);
            w->phase -= PLAYED;
            at++;
        }
        if (w->phase >= PLAYED || at >= frames) break;              /* More of the file is needed. */
        const u8 *next = in + at * w->frame_bytes;
        int part = (int)(w->phase * 256u / PLAYED);                 /* 0 to 255: how far towards `next`. */
        for (u32 side = 0; side < 2u; ++side) {
            int a = w->before[side], b = sample(next + (side ? right : 0u), w->sample_bytes);
            int value = a + (b - a) * part / 256;
            out[made * 4u + side * 2u] = (u8)value;
            out[made * 4u + side * 2u + 1u] = (u8)((u32)value >> 8);
        }
        made++;
        w->phase += w->rate;
    }
    *used = at;
    return made;
}

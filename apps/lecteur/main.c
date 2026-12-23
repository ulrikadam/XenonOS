/* LECTEUR.XOA: XenonOS's sound player (V1.15.0, V1.16.0, docs/LECTEUR.md).
 *
 * The kernel opens it when a sound is chosen in the file browser (MP3, MP2,
 * MP1, AAC, M4A, FLAC, OGG, AIFF; WAV since V1.17.0) and gives it that file as its document
 * (version 11): it is read piece by piece (doc_read), decoded here, and the
 * sound is handed to the kernel (sound_pcm), which plays it. The decoders
 * are minimp3, dr_flac, stb_vorbis, faad2 with minimp4 (mp3.c, flac.c,
 * ogg.c, aac.c; THIRD_PARTY.md); WAV and AIFF are read here. A file is
 * untrusted: every length read from it is checked before use, and every
 * loop ends.
 *
 * V1.16.0: its own image (dessin.c), the interface's letters (police.c), the
 * album's picture when the file has one (the kernel's PNG and JPEG
 * decoders, built with it), bars of what is heard (spectre.c).
 *
 * A pauses (and plays again from the start once it is over), LB and RB
 * jump ten seconds, the triggers a minute, left and right go to the
 * folder's previous and next sounds, up and down change the volume, B goes
 * back to the files. It always ends with 0: what went wrong is said on its
 * own screen.
 *
 * V1.17.0 (version 12): the folder's other sounds (doc_next), one after the
 * other; the guide button's orders (pause, next, previous, another sound
 * opened); behind the menu it goes on playing, draws nothing and reads no
 * pad, and draws everything again once in front.
 *
 * V1.88.0 (version 23 when the kernel has it): B sends it behind the menu,
 * where the music goes on; the guide's panel then pauses, goes to the next or
 * previous song, ten seconds further or back, or stops it.
 */
#define XO_APP_NEEDS 12                  /* The document, the program's own sound, the guide's orders. */
#define XO_APP_FLOAT 1                   /* stb_vorbis and minimp3 compute with it. */
#include "xo_app.h"
#include "lecteur.h"
#include "dessin.h"
#include "picture.h"
#include <stdlib.h>
#include <string.h>

static const struct xo_api *kernel;      /* The kernel's services. */

/* ---- the file, through the kernel ---- */
#define WINDOW_BYTES 65536u
#define PIECE_MOST 262144u                      /* Read from the kernel at once, at most. */
static u8 window[WINDOW_BYTES];
static u32 window_at, window_have;
static u32 file_size, file_at;

/* Bytes of the file from `offset`, through the window, or straight where
 * they go for a large piece. Returns how many were read. */
static u32 file_get(u32 offset, void *out, u32 bytes) {
    u8 *to = out;
    u32 done = 0;
    if (offset >= file_size) return 0;
    if (bytes > file_size - offset) bytes = file_size - offset;
    while (done < bytes) {
        u32 at = offset + done, left = bytes - done;
        if (at >= window_at && at - window_at < window_have) {
            u32 n = window_at + window_have - at;
            if (n > left) n = left;
            memcpy(to + done, window + (at - window_at), n);
            done += n;
            continue;
        }
        if (left >= WINDOW_BYTES) {
            u32 n = kernel->doc_read(at, to + done, left < PIECE_MOST ? left : PIECE_MOST);
            if (!n) break;
            done += n;
            continue;
        }
        window_at = at & ~4095u;
        u32 want = file_size - window_at < WINDOW_BYTES ? file_size - window_at : WINDOW_BYTES;
        window_have = kernel->doc_read(window_at, window, want);
        if (window_have <= at - window_at) {    /* Nothing new: it can no longer be read. */
            window_have = 0;
            break;
        }
    }
    return done;
}

uint32_t lecteur_read(void *out, uint32_t bytes) {
    u32 n = file_get(file_at, out, bytes);
    file_at += n;
    return n;
}

int lecteur_seek(int64_t offset, int origin) {
    int64_t to = (origin == 0 ? 0 : origin == 1 ? (int64_t)file_at : (int64_t)file_size) + offset;
    if (to < 0 || to > (int64_t)file_size) return 0;
    file_at = (u32)to;
    return 1;
}

uint32_t lecteur_tell(void) { return file_at; }

uint32_t lecteur_get(uint32_t offset, void *out, uint32_t bytes) { return file_get(offset, out, bytes); }

static u32 le16(const u8 *p) { return p[0] | (u32)p[1] << 8; }
static u32 le32(const u8 *p) { return p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }
static u32 be16(const u8 *p) { return (u32)p[0] << 8 | p[1]; }
static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static u32 same4(const u8 *p, const char *id) { return p[0] == (u8)id[0] && p[1] == (u8)id[1] && p[2] == (u8)id[2] && p[3] == (u8)id[3]; }

/* ---- MPEG and Ogg: the file comes into a buffer that slides ---- */
#define STREAM_BYTES 262144u
static u8 stream[STREAM_BYTES];
static u32 stream_have, stream_used, stream_next, stream_end;

static void stream_jump(u32 offset) {
    stream_have = stream_used = 0;
    stream_next = offset < stream_end ? offset : stream_end;
}

static u32 stream_left(void) { return stream_have - stream_used; }

/* What was used goes; one piece of the file comes after what is left: 64
 * KiB at most, so that a key read at full speed only (1 MB a second) never
 * holds the kernel longer than a fifth of the sound waiting to be heard. */
#define STREAM_PIECE 65536u
static void stream_fill(void) {
    if (stream_used) {
        memmove(stream, stream + stream_used, stream_have - stream_used);
        stream_have -= stream_used;
        stream_used = 0;
    }
    u32 want = STREAM_BYTES - stream_have < STREAM_PIECE ? STREAM_BYTES - stream_have : STREAM_PIECE;
    if (want > stream_end - stream_next) want = stream_end - stream_next;
    if (!want) return;
    u32 got = file_get(stream_next, stream + stream_have, want);
    stream_have += got;
    stream_next += got;
    if (got < want) stream_end = stream_next;   /* It can no longer be read: it ends here. */
}

/* ---- what is being played ---- */
enum { KIND_NONE, KIND_WAV, KIND_AIFF, KIND_MP3, KIND_FLAC, KIND_OGG, KIND_M4A, KIND_ADTS };
enum { COVER_NONE, COVER_FILE, COVER_OGG };      /* Where the album's picture is. */
#define TAG_BYTES 64u
static struct {
    u32 kind, rate, channels, bits;
    u32 total, position, ended;                 /* Frames: all (0: not known), decoded so far; the end reached. */
    u32 audio_start, audio_end;                 /* Where the sound is in the file. */
    u32 block, sample_bytes, big_endian, floating, unsigned8;   /* WAV and AIFF. */
    u32 has_toc;                                /* MPEG: Xing's table of contents. */
    u32 skipping, skip_to;                      /* Ogg, M4A: frames left out after a jump, up to that one. */
    u32 aac;                                    /* faad2's notice is shown. */
    u32 cover_from, cover_at, cover_bytes;      /* The picture: in the file (at, bytes), or a comment of the Ogg. */
    int cover_comment;
    u8 toc[100];
    char title[TAG_BYTES], artist[TAG_BYTES], album[TAG_BYTES], format[80];
} song;

/* ---- texts ---- */
static u32 put(char *to, u32 room, u32 n, const char *from) {
    while (*from && n + 1u < room) to[n++] = *from++;
    to[n] = 0;
    return n;
}

/* A number, its thousands apart: "44 100". */
static u32 put_number(char *to, u32 room, u32 n, u32 value) {
    char digits[16];
    u32 count = 0;
    do {
        if (count == 3u || count == 7u) digits[count++] = ' ';
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value && count < sizeof(digits));
    while (count && n + 1u < room) to[n++] = digits[--count];
    to[n] = 0;
    return n;
}

static u32 put_two(char *to, u32 room, u32 n, u32 value) {
    char pair[3] = {(char)('0' + value / 10u % 10u), (char)('0' + value % 10u), 0};
    return put(to, room, n, pair);
}

/* "3:07", "1:02:03". */
static u32 put_time(char *to, u32 room, u32 n, u32 seconds) {
    if (seconds >= 3600u) {
        n = put_number(to, room, n, seconds / 3600u);
        n = put(to, room, n, ":");
        n = put_two(to, room, n, seconds / 60u % 60u);
    } else {
        n = put_number(to, room, n, seconds / 60u);
    }
    n = put(to, room, n, ":");
    return put_two(to, room, n, seconds % 60u);
}

/* V1.16.0: "44,1 kHz", "48 kHz". */
static u32 put_khz(char *to, u32 room, u32 n, u32 rate) {
    n = put_number(to, room, n, rate / 1000u);
    u32 rest = rate % 1000u;
    if (rest) {
        char digits[5] = {',', (char)('0' + rest / 100u), (char)('0' + rest / 10u % 10u), (char)('0' + rest % 10u), 0};
        u32 length = 4;
        while (length > 1u && digits[length - 1u] == '0') digits[--length] = 0;
        n = put(to, room, n, digits);
    }
    return put(to, room, n, " kHz");
}

static u32 put_channels(char *to, u32 room, u32 n, u32 channels) {
    if (channels <= 2u) return put(to, room, n, channels == 1u ? "mono" : "st\xe9" "r\xe9" "o");
    n = put_number(to, room, n, channels);
    return put(to, room, n, " canaux");
}

#define DOT " \xb7" " "                          /* A middle dot between two words. */

static u32 lower(u32 c) { return c >= 'A' && c <= 'Z' ? c + 32u : c; }

/* One character of UTF-8; '?' for what is not. */
static u32 utf8_next(const u8 *s, u32 bytes, u32 *at) {
    u32 c = s[*at], need = c < 0x80u ? 0 : (c & 0xe0u) == 0xc0u ? 1u : (c & 0xf0u) == 0xe0u ? 2u : (c & 0xf8u) == 0xf0u ? 3u : 4u;
    if (need == 4u || need >= bytes - *at) {
        ++*at;
        return '?';
    }
    u32 code = c & (0x7fu >> need);
    for (u32 k = 1; k <= need; ++k) {
        u32 next = s[*at + k];
        if ((next & 0xc0u) != 0x80u) {
            ++*at;
            return '?';
        }
        code = code << 6 | (next & 0x3fu);
    }
    *at += need + 1u;
    return code;
}

static u32 utf8_valid(const u8 *s, u32 bytes) {
    for (u32 at = 0; at < bytes;) {
        u32 before = at;
        if (utf8_next(s, bytes, &at) == '?' && s[before] != '?') return 0;
    }
    return 1;
}

enum { TEXT_LATIN1, TEXT_UTF16_MARKED, TEXT_UTF16BE, TEXT_UTF8, TEXT_UTF16LE, TEXT_GUESS };

/* A tag's text, as the screen's letters can show it (Latin-1): what they
 * cannot becomes '?', what is not a letter a space; it stops at a zero. */
static void tag_text(char *to, const u8 *from, u32 bytes, u32 encoding) {
    u32 n = 0, at = 0;
    if (encoding == TEXT_UTF16_MARKED) {
        encoding = bytes >= 2u && from[0] == 0xfeu && from[1] == 0xffu ? TEXT_UTF16BE : TEXT_UTF16LE;
        if (bytes >= 2u && ((from[0] == 0xffu && from[1] == 0xfeu) || (from[0] == 0xfeu && from[1] == 0xffu))) at = 2;
    }
    if (encoding == TEXT_GUESS) encoding = utf8_valid(from, bytes) ? TEXT_UTF8 : TEXT_LATIN1;
    while (at < bytes && n + 1u < TAG_BYTES) {
        u32 code;
        if (encoding == TEXT_UTF16LE || encoding == TEXT_UTF16BE) {
            if (bytes - at < 2u) break;
            code = encoding == TEXT_UTF16LE ? le16(from + at) : be16(from + at);
            at += 2;
            if (code >= 0xd800u && code < 0xdc00u) {        /* Beyond the first 65 536: not shown. */
                at += 2;
                code = '?';
            }
        } else if (encoding == TEXT_UTF8) {
            code = utf8_next(from, bytes, &at);
        } else {
            code = from[at++];
        }
        if (!code) break;
        if (code < 0x20u || (code >= 0x7fu && code < 0xa0u)) code = ' ';
        if (code == ' ' && (!n || to[n - 1u] == ' ')) continue;
        to[n++] = code <= 0xffu ? (char)code : '?';
    }
    while (n && to[n - 1u] == ' ') --n;
    to[n] = 0;
}

/* "TITLE=...", "ARTIST=...", "ALBUM=..." (Vorbis comments: FLAC, Ogg). */
static void comment(const u8 *text, u32 bytes) {
    static const char *const keys[3] = {"title=", "artist=", "album="};
    char *into[3] = {song.title, song.artist, song.album};
    for (u32 k = 0; k < 3u; ++k) {
        u32 i = 0;
        while (keys[k][i] && i < bytes && lower(text[i]) == (u32)(u8)keys[k][i]) ++i;
        if (!keys[k][i] && !into[k][0]) tag_text(into[k], text + i, bytes - i, TEXT_UTF8);
    }
}

static void vorbis_comments(const u8 *block, u32 bytes) {
    if (bytes < 8u) return;
    u32 vendor = le32(block);
    if (vendor > bytes - 8u) return;
    u32 at = 8u + vendor, count = le32(block + 4u + vendor);
    for (u32 i = 0; i < count && i < 1024u && bytes - at >= 4u; ++i) {
        u32 n = le32(block + at);
        at += 4u;
        if (n > bytes - at) break;
        comment(block + at, n);
        at += n;
    }
}

/* ---- ID3 tags (MPEG) ---- */
static u32 syncsafe(const u8 *p) { return (u32)(p[0] & 0x7fu) << 21 | (u32)(p[1] & 0x7fu) << 14 | (u32)(p[2] & 0x7fu) << 7 | (p[3] & 0x7fu); }

/* What an ID3v2 tag at the start takes, its head included; 0: none. */
static u32 id3v2_size(const u8 *h, u32 have) {
    if (have < 10u || h[0] != 'I' || h[1] != 'D' || h[2] != '3' || h[3] == 0xffu || h[4] == 0xffu) return 0;
    if ((h[6] | h[7] | h[8] | h[9]) & 0x80u) return 0;
    return syncsafe(h + 6) + 10u + ((h[5] & 0x10u) ? 10u : 0u);
}

/* Its title, artist and album, from the part of it that was read; where
 * its picture is (V1.16.0: the front cover first). */
static void id3v2_picture(const u8 *f, u32 head, u32 size, u32 at, u32 have, u32 version) {
    u32 kind_at = head, encoding = f[head], p = head + 1u;
    if (size < 8u || head + 64u > have - at) return;   /* Its start must have been read. */
    if (version == 2u) {
        p += 3u;                                        /* "JPG", "PNG". */
    } else {
        while (p < head + size && p < have - at && f[p]) ++p;     /* The MIME type, then its zero. */
        ++p;
    }
    kind_at = p++;
    if (kind_at >= head + size || p >= have - at) return;
    u32 two = encoding == 1u || encoding == 2u;         /* UTF-16: the description ends with two zeros. */
    while (p + (two ? 1u : 0u) < head + size && p + 1u < have - at && (f[p] || (two && f[p + 1u]))) p += two ? 2u : 1u;
    p += two ? 2u : 1u;
    if (p >= head + size) return;
    if (song.cover_from && f[kind_at] != 3u) return;    /* A front cover is kept over any other. */
    song.cover_from = COVER_FILE;
    song.cover_at = at + p;
    song.cover_bytes = head + size - p;
}

static void id3v2_tags(const u8 *tag, u32 have) {
    u32 version = tag[3], flags = tag[5], end = syncsafe(tag + 6) + 10u, at = 10, head = version == 2u ? 6u : 10u;
    if (version < 2u || version > 4u || ((flags & 0x80u) && version < 4u)) return;   /* Unsynchronised: not read. */
    if ((flags & 0x40u) && version >= 3u) {                                         /* An extended head. */
        if (end < 14u) return;
        u32 extra = version == 3u ? be32(tag + 10) + 4u : syncsafe(tag + 10);
        if (extra > end - 10u) return;
        at += extra;
    }
    while (at < end && end - at > head && at < have && have - at > head) {
        const u8 *f = tag + at;
        if (!f[0]) break;                                       /* Padding. */
        u32 size = version == 2u ? (u32)f[3] << 16 | (u32)f[4] << 8 | f[5] : version == 4u ? syncsafe(f + 4) : be32(f + 4);
        if (size > end - at - head) break;
        u32 whole = size <= have - at - head;                   /* All of it was read. */
        u32 skip = version == 3u ? (f[9] & 0xe0u) : version == 4u ? (f[9] & 0x4cu) : 0;  /* Packed, coded, grouped. */
        u32 lead = version == 4u && (f[9] & 0x01u) ? 4u : 0;
        char *into = 0;
        if (version == 2u) {
            into = f[0] == 'T' && f[1] == 'T' && f[2] == '2' ? song.title
                 : f[0] == 'T' && f[1] == 'P' && f[2] == '1' ? song.artist
                 : f[0] == 'T' && f[1] == 'A' && f[2] == 'L' ? song.album : 0;
        } else {
            into = same4(f, "TIT2") ? song.title : same4(f, "TPE1") ? song.artist : same4(f, "TALB") ? song.album : 0;
        }
        if (into && whole && !into[0] && !skip && size > lead + 1u) {
            u32 encoding = f[head + lead];
            if (encoding <= 3u) tag_text(into, f + head + lead + 1u, size - lead - 1u, encoding);
        }
        if (!skip && !lead && (version == 2u ? f[0] == 'P' && f[1] == 'I' && f[2] == 'C' : same4(f, "APIC")))
            id3v2_picture(f, head, size, at, have, version);
        at += head + size;
    }
}

/* ID3v1 and APE tags at the end: their place is not sound; ID3v1's fields
 * are used when nothing better was found. */
static void tags_at_end(void) {
    u8 tail[128];
    song.audio_end = file_size;
    if (file_size >= 128u && file_get(file_size - 128u, tail, 128) == 128u && tail[0] == 'T' && tail[1] == 'A' && tail[2] == 'G') {
        song.audio_end -= 128u;
        if (!song.title[0]) tag_text(song.title, tail + 3, 30, TEXT_GUESS);
        if (!song.artist[0]) tag_text(song.artist, tail + 33, 30, TEXT_GUESS);
        if (!song.album[0]) tag_text(song.album, tail + 63, 30, TEXT_GUESS);
    }
    u8 ape[32];
    if (song.audio_end >= 32u && file_get(song.audio_end - 32u, ape, 32) == 32u && same4(ape, "APET") && same4(ape + 4, "AGEX")) {
        u32 size = le32(ape + 12) + ((le32(ape + 20) & 0x80000000u) ? 32u : 0u);
        if (size <= song.audio_end) song.audio_end -= size;
    }
}

/* ---- MPEG audio ---- */
static const u32 mpeg_rates[3] = {44100, 48000, 32000};

/* The frame head at `h`: its frames a second (0: no MPEG frame), samples, side information's bytes. */
static u32 mpeg_head(const u8 *h, u32 *samples, u32 *side) {
    if (h[0] != 0xffu || (h[1] & 0xe0u) != 0xe0u) return 0;
    u32 version = (h[1] >> 3) & 3u, layer = (h[1] >> 1) & 3u, index = (h[2] >> 2) & 3u, mono = (u32)(h[3] >> 6) == 3u;
    if (version == 1u || !layer || index == 3u) return 0;
    *samples = layer == 3u ? 384u : layer == 2u || version == 3u ? 1152u : 576u;
    *side = layer != 1u ? 0 : version == 3u ? (mono ? 17u : 32u) : (mono ? 9u : 17u);
    return mpeg_rates[index] >> (version == 3u ? 0 : version == 2u ? 1u : 2u);
}

/* The first frame may say how many there are (Xing, Info, VBRI), and where
 * each hundredth of the sound is (Xing's table). */
static void mpeg_count(const u8 *frame, u32 have) {
    u32 samples = 0, side = 0;
    if (have < 4u || !mpeg_head(frame, &samples, &side)) return;
    u32 at = 4u + side + ((frame[1] & 1u) ? 0 : 2u);
    if (have >= at + 120u && (same4(frame + at, "Xing") || same4(frame + at, "Info"))) {
        u32 flags = be32(frame + at + 4u), p = at + 8u;
        if (flags & 1u) {
            u32 frames = be32(frame + p);
            if (frames && frames <= 0xffffffffu / samples) song.total = frames * samples;
            p += 4u;
        }
        if (flags & 2u) p += 4u;
        if (flags & 4u) {
            for (u32 i = 0; i < 100u; ++i) song.toc[i] = frame[p + i];
            song.has_toc = 1;
        }
        return;
    }
    if (have >= 62u && same4(frame + 36, "VBRI")) {
        u32 frames = be32(frame + 50);
        if (frames && frames <= 0xffffffffu / samples) song.total = frames * samples;
    }
}

static int16_t mp3_pcm[MP3_MOST_SAMPLES];
static int16_t stereo[XO_PCM_MOST * 2u];        /* What is to be heard next: stereo frames. */

static const char *mpeg_open(u32 start) {
    struct mp3_frame f;
    u32 found = 0;
    tags_at_end();
    if (start >= song.audio_end) return "Aucun son dans ce fichier";
    stream_end = song.audio_end;
    stream_jump(start);
    stream_fill();
    mp3_restart();
    for (u32 tries = 0; tries < 64u && stream_left(); ++tries) {
        int samples = mp3_decode(stream + stream_used, (int)stream_left(), 0, &f);
        if (samples > 0) {
            found = 1;
            break;
        }
        if (f.bytes <= 0 && (stream_next >= stream_end || stream_left() >= STREAM_BYTES)) break;
        if (f.bytes > 0) stream_used += (u32)f.bytes > stream_left() ? stream_left() : (u32)f.bytes;
        stream_fill();                          /* One more piece: a frame is looked for in 4 MiB at most. */
    }
    if (!found) return "Ce n'est pas un son MPEG lisible";
    song.audio_start = stream_next - stream_have + stream_used + (u32)f.offset;
    song.rate = (u32)f.rate;
    song.channels = (u32)f.channels;
    mpeg_count(stream + stream_used + f.offset, stream_left() - (u32)f.offset);
    if (!song.total && f.kbps > 0) {
        double seconds = (double)(song.audio_end - song.audio_start) * 8.0 / (f.kbps * 1000.0);
        song.total = seconds * song.rate < 4294967295.0 ? (u32)(seconds * song.rate) : 0;
    }
    mp3_restart();
    stream_jump(song.audio_start);
    song.kind = KIND_MP3;
    u32 n = put(song.format, sizeof(song.format), 0, f.layer == 1 ? "MP1" DOT : f.layer == 2 ? "MP2" DOT : "MP3" DOT);
    n = put_khz(song.format, sizeof(song.format), n, song.rate);
    n = put(song.format, sizeof(song.format), n, DOT);
    n = put_channels(song.format, sizeof(song.format), n, song.channels);
    if (f.kbps > 0 && !song.has_toc) {
        n = put(song.format, sizeof(song.format), n, DOT);
        n = put_number(song.format, sizeof(song.format), n, (u32)f.kbps);
        put(song.format, sizeof(song.format), n, " kbit/s");
    } else if (song.has_toc) {
        put(song.format, sizeof(song.format), n, DOT "d\xe9" "bit variable");
    }
    return 0;
}

/* The next frame of MPEG audio in stereo[]: its frames; 0 for none this
 * time (song.ended says whether it is over). */
static u32 mpeg_next(void) {
    struct mp3_frame f;
    for (u32 tries = 0; tries < 32u; ++tries) {
        if (stream_left() < 32768u && stream_next < stream_end) stream_fill();
        if (!stream_left()) break;
        int samples = mp3_decode(stream + stream_used, (int)stream_left(), mp3_pcm, &f);
        if (f.bytes <= 0) {                     /* Nothing whole: more is needed, or it is over. */
            if (stream_next >= stream_end) break;
            if (stream_left() >= STREAM_BYTES) stream_used += 1u;     /* Never stuck on a full buffer. */
            stream_fill();
            continue;
        }
        stream_used += (u32)f.bytes > stream_left() ? stream_left() : (u32)f.bytes;
        if (samples <= 0 || (u32)f.rate != song.rate) continue;      /* Junk, or another kind of frame. */
        for (int i = 0; i < samples; ++i) {
            stereo[i * 2] = mp3_pcm[f.channels == 2 ? i * 2 : i];
            stereo[i * 2 + 1] = mp3_pcm[f.channels == 2 ? i * 2 + 1 : i];
        }
        song.position += (u32)samples;
        return (u32)samples;
    }
    if (!stream_left() || (stream_next >= stream_end && stream_left() < 4u)) song.ended = 1;
    else if (stream_next >= stream_end && !mp3_decode(stream + stream_used, (int)stream_left(), 0, &f) && f.bytes <= 0)
        song.ended = 1;                         /* What is left holds no frame. */
    return 0;
}

/* ---- Ogg Vorbis ---- */
#define VORBIS_MEMORY (4u << 20)

/* The last page's position: how many frames the whole stream has. */
static void ogg_count(void) {
    u32 bytes = file_size < 65536u ? file_size : 65536u, at = file_size - bytes;
    u32 got = file_get(at, stream, bytes);
    for (u32 i = got >= 27u ? got - 27u : 0; got >= 27u; --i) {
        const u8 *p = stream + i;
        if (same4(p, "OggS") && !p[4]) {
            u32 low = le32(p + 6), high = le32(p + 10);
            if (low != 0xffffffffu || high != 0xffffffffu) {
                song.total = high ? 0xffffffffu : low;
                return;
            }
        }
        if (!i) break;
    }
}

static const char *ogg_start(void) {
    u8 page[64];
    u32 got = file_get(0, page, sizeof(page));
    if (got < 28u || page[26] == 0 || 27u + page[26] + 8u > got) return "Fichier Ogg incomplet";
    const u8 *packet = page + 27u + page[26];
    if (same4(packet, "Opus")) return "Son Opus : pas encore lu";
    if (packet[0] == 0x7fu && same4(packet + 1, "FLAC")) return "FLAC dans un Ogg : pas encore lu";
    if (same4(packet, "Spee")) return "Son Speex : pas lu";
    if (packet[0] != 1u || !same4(packet + 1, "vorb")) return "Ce Ogg ne contient pas de Vorbis";
    char *memory = malloc(VORBIS_MEMORY);
    if (!memory) return "Pas assez de m\xe9" "moire";
    struct ogg_about about = {0, 0};
    int used = 0, result = 0;
    /* Its three headers must come in one piece: larger and larger. */
    for (u32 bytes = 65536u; !result; bytes *= 4u) {
        if (bytes > file_size) bytes = file_size;
        u8 *head = bytes <= STREAM_BYTES ? stream : malloc(bytes);
        if (!head) return "Pas assez de m\xe9" "moire pour ses en-t\xea" "tes";
        u32 read = file_get(0, head, bytes);
        result = ogg_open(head, (int)read, &used, memory, (int)VORBIS_MEMORY, &about);
        if (head != stream) free(head);
        if (result < 0) return "Fichier Ogg Vorbis illisible";
        if (!result && (read < bytes || bytes >= file_size || bytes >= (16u << 20))) return "En-t\xea" "tes Ogg illisibles";
    }
    if (about.rate < XO_PCM_RATE_LEAST || about.rate > XO_PCM_RATE_MOST) return "Fr\xe9" "quence non prise en charge";
    for (int i = 0; i < 1024; ++i) {
        const char *c = ogg_comment(i);
        if (!c) break;
        comment((const u8 *)c, (u32)strlen(c));
        u32 k = 0;
        const char *key = "metadata_block_picture=";
        while (key[k] && lower((u8)c[k]) == (u32)(u8)key[k]) ++k;
        if (!key[k] && !song.cover_from) {              /* V1.16.0: its picture, in base64. */
            song.cover_from = COVER_OGG;
            song.cover_comment = i;
        }
    }
    song.rate = about.rate;
    song.channels = about.channels;
    song.audio_start = (u32)used;
    ogg_count();
    stream_end = song.audio_end = file_size;
    stream_jump(song.audio_start);
    song.kind = KIND_OGG;
    u32 n = put(song.format, sizeof(song.format), 0, "Ogg Vorbis" DOT);
    n = put_khz(song.format, sizeof(song.format), n, song.rate);
    n = put(song.format, sizeof(song.format), n, DOT);
    put_channels(song.format, sizeof(song.format), n, song.channels);
    return 0;
}

/* The next frame of Ogg Vorbis in stereo[]: its frames; 0 for none this
 * time (song.ended says whether it is over). After a jump (song.skip_to),
 * the frames before the one aimed at are decoded and left out: each page
 * says where its sound ends, so the jump lands on the very frame. */
static u32 ogg_next(void) {
    u32 over = 0;
    for (u32 tries = 0; tries < 64u && !over; ++tries) {
        if (stream_left() < 65536u && stream_next < stream_end) stream_fill();
        if (!stream_left()) {
            over = 1;
            break;
        }
        int frames = 0, used = ogg_decode(stream + stream_used, (int)stream_left(), stereo, &frames);
        if (used <= 0 && !frames) {             /* More is needed, or it is over. */
            over = stream_next >= stream_end || stream_left() >= STREAM_BYTES;
            if (!over) stream_fill();
            continue;
        }
        stream_used += (u32)used > stream_left() ? stream_left() : (u32)used;
        if (frames <= 0) continue;
        int64_t where = ogg_position();         /* The frame after these, once a page said it. */
        u32 known = where >= (int64_t)frames && where <= 0xffffffffll, end = known ? (u32)where : 0;
        if (song.skipping) {
            if (!known) {
                if (++song.skipping < 256u) continue;   /* Never said: given up, heard from here. */
            } else if (end <= song.skip_to) {
                continue;
            } else if (end - (u32)frames < song.skip_to) {
                u32 drop = song.skip_to - (end - (u32)frames);
                memmove(stereo, stereo + drop * 2u, ((u32)frames - drop) * 4u);
                frames -= (int)drop;
            }
            song.skipping = 0;
        }
        song.position = known ? end : song.position + (u32)frames;
        return (u32)frames;
    }
    song.ended = over;
    return 0;
}

/* ---- FLAC ---- */
static int16_t multi[4096u * 8u];               /* All the channels, side by side. */

static const char *flac_start(u32 start) {
    u8 h[4];
    u32 at = start + 4u;
    for (u32 blocks = 0; blocks < 128u && file_get(at, h, 4) == 4u; ++blocks) {
        u32 size = (u32)h[1] << 16 | (u32)h[2] << 8 | h[3];
        if ((h[0] & 0x7fu) == 4u) {             /* The comments. */
            u32 n = size < 65536u ? size : 65536u;
            vorbis_comments(stream, file_get(at + 4u, stream, n));
        }
        if ((h[0] & 0x7fu) == 6u && size >= 32u) {      /* V1.16.0: a picture (its head is short). */
            u32 n = size < 65536u ? size : 65536u, data = 0, length = 0;
            u32 got = file_get(at + 4u, stream, n);
            /* Where its picture is: read in the part read, its length as the block says. */
            if (got >= 32u && (be32(stream) == 3u || !song.cover_from)) {
                u32 mime = be32(stream + 4), description = got >= 12u + mime ? be32(stream + 8u + mime) : 0xffffffffu;
                if (mime < got && description < got && 32u + mime + description <= got) {
                    data = 32u + mime + description;
                    length = be32(stream + data - 4u);
                    if (length && length <= size - data) {
                        song.cover_from = COVER_FILE;
                        song.cover_at = at + 4u + data;
                        song.cover_bytes = length;
                    }
                }
            }
        }
        if (h[0] & 0x80u) break;                /* The last block. */
        at += 4u + size;
    }
    struct flac_about about = {0, 0, 0, 0};
    if (!flac_open(&about)) return "Fichier FLAC illisible";
    if (!about.channels || about.channels > 8u) return "Fichier FLAC illisible";
    if (about.rate < XO_PCM_RATE_LEAST || about.rate > XO_PCM_RATE_MOST) return "Fr\xe9" "quence non prise en charge";
    song.rate = about.rate;
    song.channels = about.channels;
    song.bits = about.bits;
    song.total = about.frames == 0xffffffffu ? 0 : about.frames;
    song.kind = KIND_FLAC;
    u32 n = put(song.format, sizeof(song.format), 0, "FLAC" DOT);
    n = put_khz(song.format, sizeof(song.format), n, song.rate);
    n = put(song.format, sizeof(song.format), n, DOT);
    n = put_number(song.format, sizeof(song.format), n, song.bits);
    n = put(song.format, sizeof(song.format), n, " bits" DOT);
    put_channels(song.format, sizeof(song.format), n, song.channels);
    return 0;
}

/* Left, right and the centre between them, from `channels` side by side
 * (WAV's and FLAC's order: left, right, then the centre for 3 and 5 to 8). */
static void to_stereo(const int16_t *in, u32 frames, u32 channels) {
    u32 right = channels > 1u ? 1u : 0, centre = channels == 3u || channels >= 5u ? 2u : 0;
    for (u32 i = 0; i < frames; ++i) {
        const int16_t *f = in + i * channels;
        int l = f[0], r = f[right];
        if (centre) {
            l += f[centre] / 2;
            r += f[centre] / 2;
            l = l > 32767 ? 32767 : l < -32768 ? -32768 : l;
            r = r > 32767 ? 32767 : r < -32768 ? -32768 : r;
        }
        stereo[i * 2u] = (int16_t)l;
        stereo[i * 2u + 1u] = (int16_t)r;
    }
}

static u32 flac_next(void) {
    u32 frames = flac_decode(multi, 4096u);
    if (!frames) {
        song.ended = 1;
        return 0;
    }
    to_stereo(multi, frames, song.channels);
    song.position += frames;
    return frames;
}

/* ---- WAV and AIFF: the samples as they are ---- */
static void pcm_format(const char *name) {
    u32 n = put(song.format, sizeof(song.format), 0, name);
    n = put(song.format, sizeof(song.format), n, DOT);
    n = put_khz(song.format, sizeof(song.format), n, song.rate);
    n = put(song.format, sizeof(song.format), n, DOT);
    n = put_number(song.format, sizeof(song.format), n, song.bits);
    n = put(song.format, sizeof(song.format), n, song.floating ? " bits flottants" DOT : " bits" DOT);
    put_channels(song.format, sizeof(song.format), n, song.channels);
}

/* What every WAV and AIFF must be to be played. */
static const char *pcm_check(void) {
    u32 bytes = song.bits / 8u;
    if (!song.channels || song.channels > 8u || !bytes || bytes > 4u || song.bits % 8u) return "Son non pris en charge";
    if (song.floating && song.bits != 32u) return "Son non pris en charge";
    if (song.rate < XO_PCM_RATE_LEAST || song.rate > XO_PCM_RATE_MOST) return "Fr\xe9" "quence non prise en charge";
    song.sample_bytes = bytes;
    song.block = bytes * song.channels;
    if (song.audio_start >= file_size) return "Aucun son dans ce fichier";
    if (song.audio_end > file_size) song.audio_end = file_size;
    song.total = (song.audio_end - song.audio_start) / song.block;
    if (!song.total) return "Aucun son dans ce fichier";
    return 0;
}

static const char *wav_start(void) {
    u8 h[48];
    u32 at = 12, format = 0, found = 0;
    for (u32 chunks = 0; chunks < 256u && at <= file_size - 8u && file_get(at, h, 8) == 8u; ++chunks) {
        u32 size = le32(h + 4), body = at + 8u;
        if (same4(h, "fmt ") && size >= 16u && file_get(body, h, 40) >= 16u) {
            format = le16(h);
            song.channels = le16(h + 2);
            song.rate = le32(h + 4);
            song.bits = le16(h + 14);
            if (format == 0xfffeu && size >= 40u) format = le16(h + 24);    /* The extended kind. */
        } else if (same4(h, "LIST") && size >= 4u) {
            u32 n = size < 65536u ? size : 65536u;
            n = file_get(body, stream, n);
            for (u32 p = 4; n >= 4u && same4(stream, "INFO") && p + 8u <= n;) {
                u32 length = le32(stream + p + 4);
                if (length > n - p - 8u) break;
                char *into = same4(stream + p, "INAM") ? song.title : same4(stream + p, "IART") ? song.artist
                           : same4(stream + p, "IPRD") ? song.album : 0;
                if (into && !into[0]) tag_text(into, stream + p + 8u, length, TEXT_GUESS);
                p += 8u + length + (length & 1u);
            }
        } else if (same4(h, "data")) {
            song.audio_start = body;
            song.audio_end = size > file_size - body ? file_size : body + size;
            found = 1;
            break;
        }
        if (size > file_size - body) break;
        at = body + size + (size & 1u);
    }
    if (!format || !found) return "Fichier WAV incoh\xe9" "rent";
    if (format != 1u && format != 3u) return "WAV compress\xe9" " : pas lu";
    song.floating = format == 3u;
    song.unsigned8 = song.bits == 8u;
    song.big_endian = 0;
    const char *problem = pcm_check();
    if (problem) return problem;
    song.kind = KIND_WAV;
    pcm_format("WAV");
    return 0;
}

/* A rate written as an 80-bit floating point number (AIFF): its whole part. */
static u32 extended_rate(const u8 *p) {
    u32 exponent = ((p[0] & 0x7fu) << 8 | p[1]), high = be32(p + 2);
    if (p[0] & 0x80u || exponent < 16383u || exponent > 16383u + 31u) return 0;
    return high >> (31u - (exponent - 16383u));
}

static const char *aiff_start(u32 compressed) {
    u8 h[32];
    u32 at = 12, common = 0, found = 0, packing = 0;
    for (u32 chunks = 0; chunks < 256u && at <= file_size - 8u && file_get(at, h, 8) == 8u; ++chunks) {
        u32 size = be32(h + 4), body = at + 8u;
        if (same4(h, "COMM") && size >= 18u && file_get(body, h, 22) >= 18u) {
            song.channels = be16(h);
            song.bits = be16(h + 6);
            song.rate = extended_rate(h + 8);
            packing = compressed && size >= 22u ? be32(h + 18) : 0x4e4f4e45u;      /* "NONE" */
            common = 1;
        } else if (same4(h, "SSND") && size >= 8u && file_get(body, h, 8) == 8u) {
            u32 offset = be32(h);
            if (offset > size - 8u) break;
            song.audio_start = body + 8u + offset;
            song.audio_end = size > file_size - body ? file_size : body + size;
            found = 1;
        } else if ((same4(h, "NAME") || same4(h, "AUTH")) && size) {
            u32 n = file_get(body, stream, size < 256u ? size : 256u);
            tag_text(same4(h, "NAME") ? song.title : song.artist, stream, n, TEXT_GUESS);
        }
        if (size > file_size - body) break;
        at = body + size + (size & 1u);
    }
    if (!common || !found) return "Fichier AIFF incoh\xe9" "rent";
    song.big_endian = packing == 0x4e4f4e45u || packing == 0x74776f73u || packing == 0x666c3332u || packing == 0x464c3332u;
    song.floating = packing == 0x666c3332u || packing == 0x464c3332u;                    /* "fl32", "FL32" */
    if (!song.big_endian && packing != 0x736f7774u) return "AIFF compress\xe9" " : pas encore lu";    /* "sowt": low byte first. */
    if (song.floating) song.bits = 32;
    song.unsigned8 = 0;
    const char *problem = pcm_check();
    if (problem) return problem;
    song.kind = KIND_AIFF;
    pcm_format(compressed ? "AIFF-C" : "AIFF");
    return 0;
}

typedef union { float f; u32 u; } float_bits;

static int pcm_sample(const u8 *p) {
    u32 b = song.sample_bytes;
    if (song.floating) {
        float_bits v;
        v.u = song.big_endian ? be32(p) : le32(p);
        float scaled = v.f * 32767.0f;
        if (!(scaled > -32768.0f)) return v.f != v.f ? 0 : -32768;
        return scaled >= 32767.0f ? 32767 : (int)scaled;
    }
    if (b == 1u) return song.unsigned8 ? ((int)p[0] - 128) * 256 : (int)(int8_t)p[0] * 256;
    const u8 *top = song.big_endian ? p : p + b - 2u;          /* The two bytes that count most. */
    u32 value = song.big_endian ? be16(top) : le16(top);
    return (int)(int16_t)value;
}

static u32 pcm_next(void) {
    u32 left = song.total > song.position ? song.total - song.position : 0, frames = left < 4096u ? left : 4096u;
    if (frames > STREAM_BYTES / song.block) frames = STREAM_BYTES / song.block;
    u32 got = frames ? file_get(song.audio_start + song.position * song.block, stream, frames * song.block) / song.block : 0;
    if (!got) {
        song.ended = 1;
        return 0;
    }
    for (u32 i = 0; i < got * song.channels; ++i) multi[i] = (int16_t)pcm_sample(stream + i * song.sample_bytes);
    to_stereo(multi, got, song.channels);
    song.position += got;
    return got;
}

/* ---- AAC (V1.16.0): in an MP4 box (.M4A), or ADTS frames (.AAC) ---- */
static void aac_format(u32 kbps) {
    u32 n = put(song.format, sizeof(song.format), 0, "AAC" DOT);
    n = put_khz(song.format, sizeof(song.format), n, song.rate);
    n = put(song.format, sizeof(song.format), n, DOT);
    n = put_channels(song.format, sizeof(song.format), n, song.channels);
    if (kbps) {
        n = put(song.format, sizeof(song.format), n, DOT);
        n = put_number(song.format, sizeof(song.format), n, kbps);
        put(song.format, sizeof(song.format), n, " kbit/s");
    }
}

/* An MP4 box of the file: its body [body, body_end) when one named `name`
 * is found between at and end (the boxes one after the other). */
static u32 box_find(u32 at, u32 end, const char *name, u32 *body, u32 *body_end) {
    for (u32 count = 0; count < 4096u && at < end && end - at >= 8u; ++count) {
        u8 h[16];
        if (file_get(at, h, 16) < 8u) return 0;
        u32 size = be32(h), head = 8;
        if (size == 1u) {                       /* 64 bits: kept only when they fit in 32. */
            if (be32(h + 8) || end - at < 16u) return 0;
            size = be32(h + 12);
            head = 16;
        } else if (!size) {
            size = end - at;
        }
        if (size < head || size > end - at) return 0;
        if (same4(h + 4, name)) {
            *body = at + head;
            *body_end = at + size;
            return 1;
        }
        at += size;
    }
    return 0;
}

/* moov > udta > meta > ilst > covr > data: the picture of an M4A. */
static void m4a_cover(void) {
    u32 a = 0, b = file_size;
    if (!box_find(a, b, "moov", &a, &b) || !box_find(a, b, "udta", &a, &b) || !box_find(a, b, "meta", &a, &b)) return;
    if (b - a < 4u) return;
    a += 4u;                                    /* A full box: its version and flags. */
    if (!box_find(a, b, "ilst", &a, &b) || !box_find(a, b, "covr", &a, &b) || !box_find(a, b, "data", &a, &b)) return;
    if (b - a <= 8u) return;
    song.cover_from = COVER_FILE;
    song.cover_at = a + 8u;                     /* Its kind and its language first. */
    song.cover_bytes = b - a - 8u;
}

static const char *m4a_start(void) {
    struct aac_about about = {0, 0, 0, 0};
    int found = aac_open_mp4(file_size, &about);
    if (!found) return "Ce M4A ne contient pas d'AAC (Apple Lossless ?) : pas lu";
    if (found < 0) return "Fichier M4A illisible";
    if (about.rate < XO_PCM_RATE_LEAST || about.rate > XO_PCM_RATE_MOST) return "Fr\xe9" "quence non prise en charge";
    char *into[3] = {song.title, song.artist, song.album};
    for (int i = 0; i < 3; ++i) {
        const char *tag = aac_tag(i);
        if (tag) tag_text(into[i], (const u8 *)tag, (u32)strlen(tag), TEXT_UTF8);
    }
    m4a_cover();
    song.rate = about.rate;
    song.channels = about.channels ? about.channels : 2u;
    song.total = about.frames;
    song.kind = KIND_M4A;
    song.aac = 1;
    aac_format(about.kbps);
    return 0;
}

/* HE-AAC says its real frames a second with its first frame: what was counted follows. */
static void aac_rate(u32 rate) {
    if (!rate || rate == song.rate || rate < XO_PCM_RATE_LEAST || rate > XO_PCM_RATE_MOST) return;
    song.total = (u32)((double)song.total * rate / song.rate);
    song.position = (u32)((double)song.position * rate / song.rate);
    song.skip_to = (u32)((double)song.skip_to * rate / song.rate);
    song.rate = rate;
    aac_format(0);
}

static u32 m4a_next(void) {
    for (u32 tries = 0; tries < 64u; ++tries) {
        u32 rate = 0;
        int over = 0;
        u32 frames = aac_decode_mp4(stereo, OGG_MOST_FRAMES, &rate, &over);
        if (!frames) {
            if (over) song.ended = 1;
            return 0;
        }
        aac_rate(rate);
        if (song.skipping) {                    /* After a jump: up to the very frame. */
            if (song.position + frames <= song.skip_to) {
                song.position += frames;
                continue;
            }
            if (song.position < song.skip_to) {
                u32 drop = song.skip_to - song.position;
                memmove(stereo, stereo + drop * 2u, (frames - drop) * 4u);
                song.position += drop;
                frames -= drop;
            }
            song.skipping = 0;
        }
        song.position += frames;
        return frames;
    }
    return 0;
}

static u32 adts_frame_bytes(const u8 *h) { return ((u32)(h[3] & 3u) << 11) | ((u32)h[4] << 3) | (h[5] >> 5); }
static u32 adts_sync(const u8 *h) { return h[0] == 0xffu && (h[1] & 0xf6u) == 0xf0u; }

static const char *adts_start(u32 start) {
    struct aac_about about = {0, 0, 0, 0};
    u32 skip = 0;
    tags_at_end();
    if (start >= song.audio_end) return "Aucun son dans ce fichier";
    stream_end = song.audio_end;
    stream_jump(start);
    stream_fill();
    if (aac_open_adts(stream, stream_left(), &about, &skip) < 0 || skip > stream_left()) return "Fichier AAC illisible";
    if (about.rate < XO_PCM_RATE_LEAST || about.rate > XO_PCM_RATE_MOST) return "Fr\xe9" "quence non prise en charge";
    song.audio_start = start + skip;
    /* How long: the frames' mean length over the first ones. */
    u32 at = skip, frames = 0, bytes = 0;
    while (frames < 64u && at + 7u <= stream_left() && adts_sync(stream + at)) {
        u32 n = adts_frame_bytes(stream + at);
        if (n < 7u) break;
        bytes += n;
        at += n;
        ++frames;
    }
    song.rate = about.rate;
    song.channels = about.channels ? about.channels : 2u;
    if (frames && bytes)
        song.total = (u32)((double)(song.audio_end - song.audio_start) * frames / bytes * 1024.0);
    u32 kbps = frames && bytes ? (u32)((double)bytes * 8.0 / frames * song.rate / 1024.0 / 1000.0) : 0;
    stream_used = skip;
    song.kind = KIND_ADTS;
    song.aac = 1;
    aac_format(kbps);
    return 0;
}

static u32 adts_next(void) {
    for (u32 tries = 0; tries < 64u; ++tries) {
        if (stream_left() < 32768u && stream_next < stream_end) stream_fill();
        if (stream_left() < 7u) break;
        if (!adts_sync(stream + stream_used)) {         /* Not a frame's start: the next one. */
            u32 i = 1;
            while (i + 1u < stream_left() && !adts_sync(stream + stream_used + i)) ++i;
            stream_used += i;
            continue;
        }
        u32 frames = 0, rate = 0;
        int used = aac_decode_adts(stream + stream_used, stream_left(), stereo, OGG_MOST_FRAMES, &frames, &rate);
        if (used <= 0) {
            stream_used += 1u;
            continue;
        }
        stream_used += (u32)used > stream_left() ? stream_left() : (u32)used;
        if (!frames) continue;
        aac_rate(rate);
        song.position += frames;
        return frames;
    }
    if (stream_left() < 7u && stream_next >= stream_end) song.ended = 1;
    return 0;
}

/* ---- the song ---- */
/* Reads what the file is; 0 when it can be played, else why not. */
static const char *song_open(void) {
    u8 h[16];
    if (file_get(0, h, 16) < 16u) return "Fichier trop court";
    if (same4(h, "RIFF") && same4(h + 8, "WAVE")) return wav_start();
    if (same4(h, "FORM") && (same4(h + 8, "AIFF") || same4(h + 8, "AIFC"))) return aiff_start(same4(h + 8, "AIFC"));
    if (same4(h + 4, "ftyp")) return m4a_start();
    u32 have = file_get(0, stream, STREAM_BYTES), start = id3v2_size(stream, have);
    if (start) id3v2_tags(stream, have);
    if (start >= file_size) return "Aucun son dans ce fichier";
    if (file_get(start, h, 4) == 4u && same4(h, "fLaC")) return flac_start(start);
    if (!start && same4(h, "OggS")) return ogg_start();
    if (adts_sync(h)) return adts_start(start);
    return mpeg_open(start);
}

/* The next sound in stereo[] (0 frames: none this time, or the end); kept
 * for the bars as it comes. */
static u32 song_next(void) {
    u32 frames;
    switch (song.kind) {
    case KIND_WAV:
    case KIND_AIFF: frames = pcm_next(); break;
    case KIND_FLAC: frames = flac_next(); break;
    case KIND_MP3: frames = mpeg_next(); break;
    case KIND_OGG: frames = ogg_next(); break;
    case KIND_M4A: frames = m4a_next(); break;
    case KIND_ADTS: frames = adts_next(); break;
    default:
        song.ended = 1;
        frames = 0;
    }
    spectre_pousse(stereo, frames);
    return frames;
}

/* Goes to that frame: exactly for WAV, AIFF, FLAC, Ogg and M4A, near it for
 * MPEG and ADTS (from the file's size, or Xing's table). */
static void song_seek(u32 target) {
    if (song.total && target > song.total) target = song.total;
    u32 bytes = song.audio_end - song.audio_start;
    double part = song.total ? (double)target / song.total : 0.0;
    song.skipping = 0;
    switch (song.kind) {
    case KIND_FLAC:
        if (!flac_seek(target)) return;
        break;
    case KIND_MP3:
        if (!song.total) return;
        if (song.has_toc) {
            double percent = part * 100.0;
            u32 i = percent >= 99.0 ? 99u : (u32)percent;
            double from = song.toc[i], to = i < 99u ? song.toc[i + 1u] : 256.0;
            part = (from + (to - from) * (percent - i)) / 256.0;
        }
        mp3_restart();
        stream_jump(song.audio_start + (u32)(part * bytes));
        break;
    case KIND_OGG: {
        if (!song.total) return;
        /* Two seconds and a page before, then decoded up to the very frame. */
        double before = (double)bytes / song.total * song.rate * 2.0 + 65536.0, at = part * bytes - before;
        ogg_flush();
        stream_jump(song.audio_start + (at > 0.0 ? (u32)at : 0));
        song.skip_to = target;
        song.skipping = 1;
        break;
    }
    case KIND_M4A:
        song.position = aac_seek_mp4(target);
        song.skip_to = target;
        song.skipping = 1;
        song.ended = 0;
        return;
    case KIND_ADTS:
        if (!song.total) return;
        aac_reset();
        stream_jump(song.audio_start + (u32)(part * bytes));
        break;
    default:
        break;
    }
    song.position = target;
    song.ended = 0;
}

/* ---- the album's picture (V1.16.0) ---- */
static u32 base64_value(u8 c) {
    return c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26u : c >= '0' && c <= '9' ? c - '0' + 52u
         : c == '+' ? 62u : c == '/' ? 63u : 64u;
}

static u32 base64_decode(const char *in, u32 bytes, u8 *out, u32 capacity) {
    u32 bits = 0, have = 0, n = 0;
    for (u32 i = 0; i < bytes; ++i) {
        u32 v = base64_value((u8)in[i]);
        if (v > 63u) continue;
        bits = (bits << 6) | v;
        have += 6;
        if (have >= 8u) {
            have -= 8;
            if (n >= capacity) return n;
            out[n++] = (u8)(bits >> have);
        }
    }
    return n;
}

/* A FLAC picture block (in a FLAC, or base64 in an Ogg's comments): where its picture is in it. */
static u32 picture_block(const u8 *block, u32 bytes, u32 *data) {
    if (bytes < 32u) return 0;
    u32 at = 4, mime = be32(block + at);
    if (mime > bytes - at - 4u) return 0;
    at += 4u + mime;
    if (bytes - at < 4u) return 0;
    u32 description = be32(block + at);
    if (description > bytes - at - 4u) return 0;
    at += 4u + description;
    if (bytes - at < 20u) return 0;
    u32 length = be32(block + at + 16u);
    at += 20u;
    if (length > bytes - at) return 0;
    *data = at;
    return length;
}

/* Its size, read in its head: PNG's IHDR, JPEG's first frame. */
static u32 picture_size(const u8 *p, u32 bytes, u32 *w, u32 *h) {
    if (bytes >= 24u && p[0] == 0x89u && p[1] == 'P' && p[2] == 'N' && p[3] == 'G') {
        *w = be32(p + 16);
        *h = be32(p + 20);
        return *w && *h;
    }
    if (bytes < 4u || p[0] != 0xffu || p[1] != 0xd8u) return 0;
    for (u32 at = 2; at + 9u <= bytes;) {
        if (p[at] != 0xffu) return 0;
        u32 kind = p[at + 1u];
        if (kind == 0xffu) {
            ++at;
            continue;
        }
        u32 length = be16(p + at + 2u);
        if (kind >= 0xc0u && kind <= 0xcfu && kind != 0xc4u && kind != 0xc8u && kind != 0xccu) {
            *h = be16(p + at + 5u);
            *w = be16(p + at + 7u);
            return *w && *h;
        }
        if (length < 2u) return 0;
        at += 2u + length;
    }
    return 0;
}

/* The kernel's own decoders (kernel/png.c, kernel/jpeg.c, built with the
 * program: sources.txt), told apart as kernel/picture.c does. */
static u32 picture_decode(const u8 *file, u32 bytes, u32 *pixels, u32 capacity, u8 *work, u32 work_bytes, u32 *w,
                          u32 *h) {
    if (xo_png_is(file, bytes)) return xo_png_decode(file, bytes, pixels, capacity, work, work_bytes, w, h);
    if (xo_jpeg_is(file, bytes)) return xo_jpeg_decode(file, bytes, pixels, capacity, w, h);
    return XO_PICTURE_NOT_THIS;
}

#define COVER_MOST_BYTES (12u << 20)
#define COVER_MOST_POINTS (4096u * 4096u)

/* Decodes the picture and draws it in its box (x, y, side): 1 when drawn. */
static u32 cover_draw(int x, int y, int side, int r) {
    u8 *file = 0;
    u32 bytes = 0, at = 0;
    if (song.cover_from == COVER_FILE && song.cover_bytes && song.cover_bytes <= COVER_MOST_BYTES) {
        file = malloc(song.cover_bytes);
        if (!file) return 0;
        bytes = file_get(song.cover_at, file, song.cover_bytes);
    } else if (song.cover_from == COVER_OGG) {
        const char *c = ogg_comment(song.cover_comment);
        const char *value = c ? strchr(c, '=') : 0;
        u32 length = value ? (u32)strlen(value + 1) : 0;
        if (!length || length / 4u * 3u > COVER_MOST_BYTES) return 0;
        file = malloc(length / 4u * 3u + 3u);
        if (!file) return 0;
        u32 block = base64_decode(value + 1, length, file, length / 4u * 3u + 3u);
        bytes = picture_block(file, block, &at);
    }
    u32 w = 0, h = 0, drawn = 0;
    if (file && bytes && picture_size(file + at, bytes, &w, &h) && w <= 8192u && h <= 8192u
        && (unsigned long long)w * h <= COVER_MOST_POINTS) {
        u32 *pixels = malloc(w * h * 4u);
        u32 work_bytes = bytes + 5u * w * h + 4096u;
        u8 *work = pixels ? malloc(work_bytes) : 0;
        u32 dw = 0, dh = 0;
        if (work && picture_decode(file + at, bytes, pixels, w * h, work, work_bytes, &dw, &dh) == XO_PICTURE_OK
            && dw && dh) {
            /* Not square: the middle of it, the shorter side whole. */
            u32 cut = dw < dh ? dw : dh;
            const u32 *from = pixels + (dh - cut) / 2u * dw + (dw - cut) / 2u;
            if (dw == cut) {
                dessin_image(from, cut, cut, x, y, side, side, r);
            } else {
                for (u32 row = 0; row < cut; ++row) memmove(pixels + row * cut, from + row * dw, cut * 4u);
                dessin_image(pixels, cut, cut, x, y, side, side, r);
            }
            drawn = 1;
        }
        free(work);
        free(pixels);
    }
    free(file);
    return drawn;
}

/* ---- the screen (V1.16.0) ---- */
#define FOND_HAUT 0x131a33u
#define FOND_BAS 0x070a14u
#define LUEUR 0x3a2f8au
#define BLANC 0xeef1f8u
#define DOUX 0xc3cce0u
#define TERNE 0x7f8ab0u
#define VERT 0x5dcaa5u
#define VIOLET 0x7f77ddu
#define PISTE 0x262e4au
#define PASTILLE 0x9fe1cbu
#define ENCRE 0x10152au
#define AMBRE 0xffc04du
#define BOUTON_A 0x639922u
#define BOUTON_B 0xe24b4au
#define GRIS 0x3a4160u

enum { PLAYING, PAUSED, ENDED };
#define BARS 36u

/* The design's places (720p; px() makes them 1080p's). */
#define MARGE 64
#define POCHETTE_Y 96
#define POCHETTE 312
#define COLONNE (MARGE + POCHETTE + 44)
#define DROITE (1280 - MARGE)
#define BARRES_Y 262
#define BARRES_H 146
#define TEMPS_Y 450
#define BOUTONS_Y 548
#define AIDE_Y 658

static struct {
    float shown[BARS], peak[BARS];
    u32 peak_since[BARS];
    u32 last;
} bars;

static u32 place, places;                       /* V1.17.0: the song's place in its folder (from 1), how many. */

static void centre_texte(const struct police *p, int cx, int y, const char *text, u32 rgb) {
    dessin_texte(p, cx - (int)dessin_largeur(p, text) / 2, y, text, rgb, 255);
}

/* A button of the pad: a disc (A, B) or a pill (LB RB, arrows), then what it does. */
static int aide_disque(int x, int y, const char *letter, u32 fill, const char *what) {
    const struct police *p = police(POLICE_PETIT);
    int r = px(12);
    dessin_disque(x + r, y + r, r, fill, 255);
    centre_texte(p, x + r, y + r - (int)p->height / 2, letter, 0xffffffu);
    return x + 2 * r + px(8) + (int)dessin_texte(p, x + 2 * r + px(8), y + r - (int)p->height / 2, what, TERNE, 255) + px(26);
}

static int aide_pilule(int x, int y, const char *label, u32 first, u32 second, const char *what) {
    const struct police *p = police(POLICE_PETIT);
    const struct pictos *s = picto_set(PICTOS_PETITS);
    int h = px(24), w = label ? (int)dessin_largeur(p, label) + px(16) : (int)s->size * 2 + px(14);
    dessin_arrondi(x, y, w, h, h / 2, GRIS, 255);
    if (label) {
        dessin_texte(p, x + px(8), y + (h - (int)p->height) / 2, label, BLANC, 255);
    } else {
        int top = y + (h - (int)s->size) / 2;
        dessin_picto(s, first, x + px(5), top, BLANC, 255);
        dessin_picto(s, second, x + px(9) + (int)s->size, top, BLANC, 255);
    }
    int text_x = x + w + px(8);
    return text_x + (int)dessin_texte(p, text_x, y + (h - (int)p->height) / 2, what, TERNE, 255) + px(26);
}

/* What does not move: the background, the picture, the names, the help.
 * Kept as the background, under what moves. */
static void ecran_fixe(const char *name) {
    const struct police *petit = police(POLICE_PETIT), *texte = police(POLICE_TEXTE), *grand = police(POLICE_GRAND);
    int cover = px(POCHETTE), cx = px(MARGE), cy = px(POCHETTE_Y), col = px(COLONNE), right = px(DROITE);
    dessin_fond(FOND_HAUT, FOND_BAS, LUEUR, cx + cover / 2, cy + cover / 2, px(560));
    dessin_picto(picto_set(PICTOS_PETITS), PICTO_NOTE, cx, px(30), VERT, 255);
    char head[48];
    u32 n = put(head, sizeof(head), 0, "Pulsar");       /* V1.22.0: the user's name for it. */
    if (places) {                               /* V1.17.0: "3 / 12", its place in the folder. */
        n = put(head, sizeof(head), n, DOT);
        n = put_number(head, sizeof(head), n, place);
        n = put(head, sizeof(head), n, " / ");
        put_number(head, sizeof(head), n, places);
    }
    dessin_texte(petit, cx + px(30), px(30), head, TERNE, 255);
    /* The format, in a pill on the right. */
    int fw = (int)dessin_largeur(petit, song.format) + px(28), fh = px(30);
    dessin_arrondi(right - fw, px(26), fw, fh, fh / 2, PASTILLE, 255);
    dessin_texte(petit, right - fw + px(14), px(26) + (fh - (int)petit->height) / 2, song.format, ENCRE, 255);
    /* The picture, or a drawn one. */
    if (!cover_draw(cx, cy, cover, px(18))) {
        dessin_arrondi(cx, cy, cover, cover, px(18), 0x3c3489u, 255);
        dessin_arrondi(cx + px(14), cy + px(14), cover - px(28), cover - px(28), px(12), 0x4a41a8u, 120);
        const struct pictos *big = picto_set(PICTOS_GRANDS);
        dessin_picto(big, PICTO_NOTE, cx + (cover - (int)big->size) / 2, cy + (cover - (int)big->size) / 2, 0xafa9ecu, 255);
    }
    /* The names. */
    u32 room = (u32)(right - col);
    const char *title = song.title[0] ? song.title : name;
    const struct police *tp = dessin_largeur(grand, title) <= room ? grand : texte;
    int y = px(132);
    dessin_texte_coupe(tp, col, y, title, room, BLANC, 255);
    y += (int)tp->height + px(4);
    if (song.artist[0]) {
        dessin_texte_coupe(texte, col, y, song.artist, room, DOUX, 255);
        y += (int)texte->height + px(2);
    }
    if (song.album[0]) dessin_texte_coupe(petit, col, y, song.album, room, TERNE, 255);
    else if (song.title[0]) dessin_texte_coupe(petit, col, y, name, room, TERNE, 255);
    /* The help, and faad2's notice for an AAC (the GPL's section 2c). */
    int x = cx, hy = px(AIDE_Y);
    x = aide_disque(x, hy, "A", BOUTON_A, "Pause");
    x = aide_disque(x, hy, "B", BOUTON_B, kernel->version >= 23u ? "Menu" : "Retour");     /* V1.88.0. */
    x = aide_pilule(x, hy, 0, PICTO_LEFT, PICTO_RIGHT, "Morceau");
    x = aide_pilule(x, hy, "LB  RB", 0, 0, "10 s");
    x = aide_pilule(x, hy, "LT  RT", 0, 0, "1 min");
    aide_pilule(x, hy, 0, PICTO_UP, PICTO_DOWN, "Volume");
    if (song.aac) {
        const char *notice = "Code from FAAD2 is copyright (c) Nero AG, www.nero.com";
        dessin_texte(petit, right - (int)dessin_largeur(petit, notice), px(618), notice, 0x5d6787u, 255);
    }
    memcpy(toile.fond, toile.points, toile.width * toile.height * 4u);
}

/* The word above the title: playing, paused, over. */
static void ecran_etat(u32 state) {
    const struct police *petit = police(POLICE_PETIT);
    int col = px(COLONNE), y = px(102);
    dessin_efface(col, y, px(DROITE) - col, (int)petit->height + px(4));
    const char *said = state == PAUSED ? "En pause" : state == ENDED ? "Termin\xe9" " \xb7" " A pour r\xe9" "\xe9" "couter"
                                                    : "En lecture";
    dessin_texte(petit, col, y, said, state == PLAYING ? VERT : AMBRE, 255);
    dessin_envoie(col, y, px(DROITE) - col, (int)petit->height + px(4));
}

/* The buttons' row: back, the play or pause button, forward, the volume. */
static void ecran_boutons(u32 state, u32 volume) {
    const struct pictos *moyens = picto_set(PICTOS_MOYENS), *petits = picto_set(PICTOS_PETITS);
    int top = px(BOUTONS_Y) - px(40), h = px(80), cx = px(640), cy = px(BOUTONS_Y), r = px(34), m = (int)moyens->size;
    dessin_efface(px(MARGE), top, px(DROITE) - px(MARGE), h);
    dessin_picto(moyens, PICTO_BACK, cx - px(110) - m / 2, cy - m / 2, DOUX, 255);
    dessin_picto(moyens, PICTO_FORWARD, cx + px(110) - m / 2, cy - m / 2, DOUX, 255);
    dessin_disque(cx, cy, r, BLANC, 255);
    if (state == PLAYING) dessin_picto(moyens, PICTO_PAUSE, cx - m / 2, cy - m / 2, ENCRE, 255);
    else dessin_picto(moyens, PICTO_PLAY, cx - m / 2 + px(3), cy - m / 2, ENCRE, 255);
    int step = px(10), bw = px(6), bh = px(16), right = px(DROITE), x0 = right - 10 * step + (step - bw);
    for (u32 i = 0; i < 10u; ++i)
        dessin_arrondi(x0 + (int)i * step, cy - bh / 2, bw, bh, bw / 2, i < volume ? VERT : PISTE, 255);
    dessin_picto(petits, PICTO_VOLUME, x0 - (int)petits->size - px(10), cy - (int)petits->size / 2, DOUX, 255);
    dessin_envoie(px(MARGE), top, px(DROITE) - px(MARGE), h);
}

static u32 seconds_of(u32 frame) { return song.rate ? frame / song.rate : 0; }

/* The bar of time, its knob, the time heard and the length. */
static void ecran_temps(u32 heard, u32 state) {
    const struct police *petit = police(POLICE_PETIT);
    int x = px(MARGE), w = px(DROITE) - px(MARGE), y = px(TEMPS_Y), thick = px(6), knob = px(8);
    int top = y - knob - px(2), h = knob * 2 + px(8) + (int)petit->height + px(10);
    dessin_efface(x - knob - px(2), top, w + 2 * knob + px(4), h);
    u32 shown = state == ENDED ? song.total : heard < song.total ? heard : song.total;
    int done = song.total ? (int)((double)w * shown / song.total) : 0;
    dessin_arrondi(x, y, w, thick, thick / 2, PISTE, 255);
    if (done > 0) dessin_arrondi(x, y, done > thick ? done : thick, thick, thick / 2, VERT, 255);
    if (song.total) dessin_disque(x + done, y + thick / 2, knob, BLANC, 255);
    char t[32];
    put_time(t, sizeof(t), 0, state == ENDED && song.total ? seconds_of(song.total) : seconds_of(heard));
    dessin_texte(petit, x, y + knob + px(10), t, DOUX, 255);
    if (song.total) {
        put_time(t, sizeof(t), 0, seconds_of(song.total));
        dessin_texte(petit, x + w - (int)dessin_largeur(petit, t), y + knob + px(10), t, TERNE, 255);
    }
    dessin_envoie(x - knob - px(2), top, w + 2 * knob + px(4), h);
}

/* The bars: the bands of what is heard, falling back slowly. */
static void ecran_barres(u32 heard, u32 state, u32 now) {
    float level[BARS];
    u32 dt = bars.last ? now - bars.last : 33u;
    bars.last = now;
    if (dt > 200u) dt = 200u;
    if (state == PLAYING) spectre_mesure(heard, song.rate, level, BARS);
    else for (u32 i = 0; i < BARS; ++i) level[i] = 0.0f;
    int x = px(COLONNE), w = px(DROITE) - x, y = px(BARRES_Y), h = px(BARRES_H), gap = px(6);
    int bw = (w - (int)(BARS - 1u) * gap) / (int)BARS, left = x + (w - (bw * (int)BARS + gap * (int)(BARS - 1u))) / 2;
    dessin_efface(x, y, w, h);
    for (u32 i = 0; i < BARS; ++i) {
        float fall = bars.shown[i] - 0.0016f * (float)dt;
        bars.shown[i] = level[i] > fall ? level[i] : fall > 0.0f ? fall : 0.0f;
        if (level[i] >= bars.peak[i]) {
            bars.peak[i] = level[i];
            bars.peak_since[i] = now;
        } else if (now - bars.peak_since[i] > 400u) {
            bars.peak[i] -= 0.0007f * (float)dt;
            if (bars.peak[i] < 0.0f) bars.peak[i] = 0.0f;
        }
        int bh = (int)(bars.shown[i] * (float)(h - px(8))) + px(4), bx = left + (int)i * (bw + gap);
        u32 colour = dessin_melange(VERT, VIOLET, i * 256u / (BARS - 1u));
        dessin_arrondi(bx, y + h - bh, bw, bh, bw / 2 < bh / 2 ? bw / 2 : bh / 2, colour, 235);
        if (bars.peak[i] > 0.02f) {
            int py = y + h - (int)(bars.peak[i] * (float)(h - px(8))) - px(8);
            dessin_arrondi(bx, py, bw, px(3), px(1), BLANC, 150);
        }
    }
    dessin_envoie(x, y, w, h);
}

/* A whole new image: everything, then shown. */
static void ecran_tout(const char *name, u32 heard, u32 state, u32 volume, u32 now) {
    ecran_fixe(name);
    ecran_etat(state);
    ecran_boutons(state, volume);
    ecran_temps(heard, state);
    ecran_barres(heard, state, now);
    dessin_envoie(0, 0, (int)toile.width, (int)toile.height);
    dessin_montre();
}

/* What went wrong, on the same background. */
static void ecran_message(const char *title, const char *line, const char *other) {
    const struct police *petit = police(POLICE_PETIT), *texte = police(POLICE_TEXTE);
    int w = px(820), h = px(250), x = ((int)toile.width - w) / 2, y = px(190);
    dessin_fond(FOND_HAUT, FOND_BAS, LUEUR, (int)toile.width / 2, px(300), px(520));
    dessin_picto(picto_set(PICTOS_PETITS), PICTO_NOTE, px(MARGE), px(30), VERT, 255);
    dessin_texte(petit, px(MARGE) + px(30), px(30), "Pulsar", TERNE, 255);
    dessin_arrondi(x, y, w, h, px(20), 0x1a2242u, 235);
    dessin_texte_coupe(texte, x + px(36), y + px(36), title, (u32)(w - px(72)), BLANC, 255);
    dessin_texte_coupe(petit, x + px(36), y + px(36) + (int)texte->height + px(22), line, (u32)(w - px(72)), AMBRE, 255);
    if (other) dessin_texte_coupe(petit, x + px(36), y + px(36) + (int)texte->height + px(22) + (int)petit->height + px(8),
                                  other, (u32)(w - px(72)), DOUX, 255);
    aide_disque(x + px(36), y + h - px(56), "B", BOUTON_B, "Retour aux fichiers");
    dessin_envoie(0, 0, (int)toile.width, (int)toile.height);
    dessin_montre();
}

/* ---- the program ---- */
/* The pad's buttons pressed since the last look, and the triggers (V1.17.0)
 * pushed past two thirds as two more (let go under a quarter). */
#define PAD_LT 0x10000u
#define PAD_RT 0x20000u

static u32 pressed_now(u32 *held) {
    struct xo_pad_state pad;
    kernel->pad(&pad);
    u32 now = 0;
    if (pad.connected) {
        now = pad.buttons & 0xffffu;
        if (pad.lt > 170u || (pad.lt > 64u && (*held & PAD_LT))) now |= PAD_LT;
        if (pad.rt > 170u || (pad.rt > 64u && (*held & PAD_RT))) now |= PAD_RT;
    }
    /* V1.22.0 (the user's "la souris fonctionne très bien dans l'OS mais pas dans les app"): the mouse as
     * the pad, its left button A (pause, play), the right one B (back), the middle one the next sound,
     * its wheel the volume. */
    struct xo_app_mouse mouse = {0, 0, 0, 0};
    if (kernel->mouse(&mouse)) {
        if (mouse.buttons & 1u) now |= XO_PAD_A;
        if (mouse.buttons & 2u) now |= XO_PAD_B;
        if (mouse.buttons & 4u) now |= XO_PAD_RIGHT;
    }
    u32 pressed = now & ~*held;
    *held = now;
    if (mouse.wheel > 0) pressed |= XO_PAD_UP;
    if (mouse.wheel < 0) pressed |= XO_PAD_DOWN;
    return pressed;
}

/* Says what went wrong and waits for B: 0. Drawn again when it comes back
 * from behind; 1 when another sound was opened meanwhile (V1.17.0). */
static u32 stop_with(const char *title, const char *line, const char *other) {
    u32 held = 0xffffffffu, shown = 0;          /* What launched it is still held. */
    for (;;) {
        u32 orders = kernel->orders();
        if ((orders & 0xffu) == XO_ORDER_NEW) return 1;
        if (orders & XO_ORDER_BEHIND) {
            shown = 0;
            held = 0xffffffffu;
            kernel->sleep_ms(50);
            continue;
        }
        if (!shown) ecran_message(title, line, other);
        shown = 1;
        if (pressed_now(&held) & XO_PAD_B) return 0;
        kernel->sleep_ms(20);
    }
}

/* Up and down: louder or softer, in 10 steps (a quarter of a square). */
static const u32 gain[11] = {0, 655, 1638, 3277, 5243, 7864, 11141, 15073, 19661, 25559, 32768};

static void soften(u32 frames, u32 volume) {
    if (volume >= 10u) return;
    for (u32 i = 0; i < frames * 2u; ++i) stereo[i] = (int16_t)((int)stereo[i] * (int)gain[volume] / 32768);
}

/* The frame being heard: what was decoded, less what still waits (in the
 * program, then in the kernel's queue). For the bars: the same among those pushed. */
static u32 waiting_frames(u32 pending) { return song.rate / 1000u * kernel->sound_waiting() + pending; }
static u32 heard_frame(u32 pending) {
    u32 waiting = waiting_frames(pending);
    return song.position > waiting ? song.position - waiting : 0;
}

static void blit(u32 x, u32 y, u32 w, u32 h, const u32 *rgb) { kernel->gfx_blit(x, y, w, h, rgb); }
static void present(void) { kernel->gfx_present(); }

/* ---- the folder (V1.17.0) ---- */
static u32 heap_mark;                           /* The heap with the screen's two images, before any song. */

/* The document the kernel holds now (`size` bytes, its place `where`), the
 * song before forgotten: 0 when it can be played, else why not. */
static const char *song_take(u32 size, const u32 *where) {
    memset(&song, 0, sizeof(song));
    window_at = window_have = file_at = 0;
    stream_have = stream_used = stream_next = stream_end = 0;
    lecteur_heap_back(heap_mark);               /* The decoders' memory. */
    file_size = size;
    place = where[0];
    places = where[1];
    return song_open();
}

/* The next (1) or previous (-1) sound of the folder that can be played,
 * opened from its start: 1. 0 when there is none that way: the song is as
 * it was, or, when only sounds that cannot be played follow (32 at most),
 * opened again, at `heard`, or over when `over`. *problem: why it could not
 * even be opened again (the folder or the key changed). */
static u32 song_step(int step, char *name, u32 room, u32 heard, u32 over, const char **problem) {
    u32 where[2], size = 0, moved = 0;
    *problem = 0;
    while (moved < 32u && (size = kernel->doc_next(step, name, room, where)) != 0) {
        ++moved;
        if (!song_take(size, where)) return 1;
    }
    if (!moved) return 0;
    while (moved && (size = kernel->doc_next(-step, name, room, where)) != 0) --moved;
    *problem = moved || !size ? "Le dossier a chang\xe9" : song_take(size, where);
    if (*problem) return 0;
    if (over) {
        song.position = song.total;
        song.ended = 1;
    } else if (heard) {
        song_seek(heard);
    }
    return 0;
}

/* The song taken: played until B (0) or another sound opened (1). */
static u32 play(char *name, u32 room) {
    u32 held = 0xffffffffu, state = PLAYING, volume = 10, flushed = 0, drawn = 0, changed = 0;
    u32 have = 0, sent = 0;                     /* Frames of stereo[]: decoded, given to the kernel. */
    u32 behind = 0, last = 0;                   /* Behind the menu; the folder has no next one. */
    const char *problem = 0;
    u32 now = kernel->uptime_ms();
    ecran_tout(name, 0, state, volume, now);
    for (;;) {
        u32 orders = kernel->orders(), order = orders & 0xffu, pressed = 0, full = 0, before = state, loud = volume;
        u32 again = 0;                          /* Everything drawn again. */
        if (order == XO_ORDER_NEW) return 1;    /* Another sound, chosen in the files. */
        if (orders & XO_ORDER_BEHIND) {
            behind = 1;
            held = 0xffffffffu;                 /* What is held when it comes back does not count. */
        } else {
            again = behind;
            behind = 0;
            pressed = pressed_now(&held);
            /* V1.88.0 (the user's "il faut absolument garder la lecture active avec un appui sur B"): B goes
             * back to the menu and the music goes on there (version 23); once it is over, or on an older
             * kernel, B ends it as before. */
            if (pressed & XO_PAD_B) {
                if (state == ENDED || kernel->version < 23u || !kernel->program_behind()) return 0;
                held = 0xffffffffu;
                pressed = 0;
            }
        }
        int jump = pressed & XO_PAD_LB ? -10 : pressed & XO_PAD_RB ? 10 : pressed & PAD_LT ? -60
                 : pressed & PAD_RT ? 60 : order == XO_ORDER_FORWARD ? 10 : order == XO_ORDER_BACKWARD ? -10 : 0;
        int track = (pressed & XO_PAD_RIGHT) || order == XO_ORDER_NEXT ? 1
                  : (pressed & XO_PAD_LEFT) || order == XO_ORDER_PREVIOUS ? -1 : 0;
        if (((pressed & XO_PAD_A) || order == XO_ORDER_PAUSE) && state == ENDED) {
            song_seek(0);
            have = sent = flushed = last = 0;
            state = PLAYING;
        } else if ((pressed & XO_PAD_A) || order == XO_ORDER_PAUSE) {
            state = state == PAUSED ? PLAYING : PAUSED;
            if (state == PAUSED) kernel->sound_pcm(0, 0, song.rate, 2);    /* What was made is heard. */
        } else if (track) {
            u32 heard = state == ENDED ? song.total : heard_frame(have - sent);
            /* Previous, three seconds in: this one from its start. */
            u32 moved = track < 0 && song.rate && heard >= 3u * song.rate ? 0
                      : song_step(track, name, room, heard, state == ENDED, &problem);
            if (problem) return stop_with(name, "Ce son ne peut plus \xea" "tre lu :", problem);
            if (moved) {
                have = sent = flushed = last = 0;
                state = PLAYING;
                again = 1;
            } else if (track < 0) {
                song_seek(0);
                have = sent = flushed = last = 0;
                state = PLAYING;
                changed = 1;
            }
        } else if (jump && song.total) {
            u32 at = heard_frame(have - sent), by = (u32)(jump < 0 ? -jump : jump) * song.rate;
            song_seek(jump < 0 ? (at > by ? at - by : 0) : (song.total - at > by ? at + by : song.total));
            have = sent = flushed = last = 0;
            if (state == ENDED) state = PLAYING;
            changed = 1;
        } else if ((pressed & XO_PAD_UP) && volume < 10u) {
            ++volume;
        } else if ((pressed & XO_PAD_DOWN) && volume) {
            --volume;
        }
        if (state == PLAYING) {
            for (u32 turn = 0; turn < 16u && !full; ++turn) {
                if (sent < have) {
                    sent += kernel->sound_pcm(stereo + sent * 2u, have - sent, song.rate, 2);
                    full = sent < have;
                    continue;
                }
                if (song.ended) break;
                have = song_next();
                sent = 0;
                soften(have, volume);
            }
            /* The end: the folder's next sound at once, without a silence between. */
            if (song.ended && sent >= have && !last) {
                if (song_step(1, name, room, 0, 1, &problem)) {
                    have = sent = flushed = 0;
                    again = 1;
                } else if (problem) {
                    return stop_with(name, "Ce son ne peut plus \xea" "tre lu :", problem);
                } else {
                    last = 1;
                }
            }
            if (song.ended && sent >= have && last) {
                if (!flushed) flushed = kernel->sound_pcm(0, 0, song.rate, 2);
                if (flushed && !kernel->sound_waiting()) state = ENDED;
                full = 1;
            }
        }
        if (behind) {                           /* Nothing drawn behind the menu. */
            if (full || state != PLAYING) kernel->sleep_ms(state == PLAYING ? 8u : 40u);
            continue;
        }
        /* The image: the bars thirty times a second, the time four times, the rest when it changes. */
        now = kernel->uptime_ms();
        u32 waiting = waiting_frames(have - sent), sent_any = 0;
        u32 heard = song.position > waiting ? song.position - waiting : 0;
        u32 pushed = spectre_compte(), heard_pushed = pushed > waiting ? pushed - waiting : 0;
        if (again) {
            ecran_tout(name, heard, state, volume, now);
            drawn = now;
            changed = 0;
        } else {
            if (state != before) {
                ecran_etat(state);
                sent_any = 1;
            }
            if (state != before || volume != loud) {
                ecran_boutons(state, volume);
                sent_any = 1;
            }
            if (changed || state != before || now - drawn >= 250u) {
                ecran_temps(heard, state);
                drawn = now;
                changed = 0;
                sent_any = 1;
            }
            if (now - bars.last >= 33u) {
                ecran_barres(heard_pushed, state, now);
                sent_any = 1;
            }
            if (sent_any) dessin_montre();
        }
        if (full || state != PLAYING) kernel->sleep_ms(8);
    }
}

static u32 lecteur(const struct xo_api *given) {
    char name[256];
    kernel = given;
    /* The kernel loads it into zeros; started again without that (the PC's
     * tests), nothing of the file before is kept either. */
    memset(&song, 0, sizeof(song));
    memset(&bars, 0, sizeof(bars));
    window_at = window_have = file_at = 0;
    stream_have = stream_used = stream_next = stream_end = 0;
    place = places = 0;
    lecteur_heap(0, 0);
    spectre_debut();
    dessin_blit = blit;
    dessin_present = present;
    toile.width = kernel->width;
    toile.height = kernel->height;
    toile.grand = toile.height >= 1000u;
    kernel->gfx_start(FOND_BAS);
    /* Memory: the image twice (it and its background), then the decoders. */
    void *memory = 0;
    u32 lent = 64u << 20;
    while (!memory && lent >= (24u << 20)) {
        memory = kernel->memory_take(lent);
        if (!memory) lent -= 8u << 20;
    }
    if (!memory) {                              /* Nothing to draw with: the kernel's letters say so. */
        u32 held = 0xffffffffu;
        kernel->gfx_text(48, 48, 2, AMBRE, FOND_BAS, "PAS ASSEZ DE MEMOIRE LIBRE : FERME LES AUTRES PROGRAMMES.");
        kernel->gfx_text(48, 96, 2, TERNE, FOND_BAS, "B : RETOUR AUX FICHIERS");
        kernel->gfx_present();
        while (!(pressed_now(&held) & XO_PAD_B)) kernel->sleep_ms(20);
        return 0;
    }
    lecteur_heap(memory, lent);
    toile.points = malloc(toile.width * toile.height * 4u);
    toile.fond = malloc(toile.width * toile.height * 4u);
    if (!toile.points || !toile.fond) return 0;
    heap_mark = lecteur_heap_mark();
    /* The document, and again each time another sound is opened while it plays. */
    for (;;) {
        u32 where[2] = {0, 0};
        u32 size = kernel->doc_next(0, name, sizeof(name), where);
        if (!size) size = kernel->doc_name(name, sizeof(name));        /* Its folder could not be read. */
        if (!size) {
            if (stop_with("Aucun son \xe0" " lire", "Choisis un son dans Fichiers (MP3, AAC, FLAC, OGG, WAV, AIFF) :",
                          "il s'ouvre ici."))
                continue;
            return 0;
        }
        const char *problem = song_take(size, where);
        if (problem) {
            if (stop_with(name, "Ce son ne peut pas \xea" "tre lu :", problem)) continue;
            return 0;
        }
        if (!play(name, sizeof(name))) return 0;
    }
}

#ifndef __powerpc__
/* The PC's tests: what the screen says, at any time (dessin.c). */
uint32_t lecteur_textes(char *out, uint32_t bytes) { return lecteur_test_textes(out, bytes); }
/* And the bars as they are shown (0 to 1). */
uint32_t lecteur_test_barres(float *out, uint32_t count) {
    for (uint32_t i = 0; i < count && i < BARS; ++i) out[i] = bars.shown[i];
    return BARS;
}
#endif

XO_APP(lecteur);

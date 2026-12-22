/* V1.80.0: an audio CD's titles, the words only (include/cdinfo.h). */
#include "cdinfo.h"
#include "crypto.h"

static u32 put(char *out, u32 at, u32 room, const char *text) {
    for (u32 i = 0; text[i]; ++i) {
        if (at + 1u >= room) return room;
        out[at++] = text[i];
    }
    out[at < room ? at : room - 1u] = 0;
    return at;
}

static u32 put_hex(char *out, u32 at, u32 value, u32 digits) {
    static const char hex[] = "0123456789ABCDEF";
    for (u32 d = digits; d; --d) out[at++] = hex[(value >> (4u * (d - 1u))) & 15u];
    return at;
}

static u32 put_number(char *out, u32 at, u32 room, u32 value) {
    char text[12];
    u32 n = 0;
    do {
        text[n++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value && n < sizeof(text));
    while (n && at + 1u < room) out[at++] = text[--n];
    if (at < room) out[at] = 0;
    return at;
}

u32 xo_cdinfo_disc(const struct xo_dvd_toc *toc, char id[XO_CDINFO_ID_BYTES], char toc_text[XO_CDINFO_TOC_BYTES]) {
    u32 last = 0, sound = 0, offsets[XO_DVD_TRACKS + 1u];
    if (!toc || !id || !toc_text || !toc->tracks || toc->tracks > XO_DVD_TRACKS) return 0;
    for (u32 t = 0; t < toc->tracks; ++t) sound += !toc->data[t];
    if (!sound) return 0;
    last = toc->tracks;
    while (last && toc->data[last - 1u]) --last;          /* An Enhanced CD: its data track(s) at the end. */
    if (!last) return 0;
    for (u32 t = 0; t < last; ++t) offsets[t + 1u] = toc->start[t] + 150u;
    if (last < toc->tracks) {                             /* The first session's end: 11 400 sectors before the data. */
        u32 data = toc->start[last] + 150u;
        offsets[0] = data > 11400u ? data - 11400u : 0u;
        if (offsets[0] <= offsets[last]) offsets[0] = toc->start[last] + 150u;      /* Not believable: as it is. */
    } else {
        offsets[0] = toc->start[toc->tracks] + 150u;
    }
    /* MusicBrainz's sum: the first track, the last, the end, 99 starts (0 past the last), in capital hexadecimal;
     * its SHA-1 in base 64 with '.', '_' and '-' for '+', '/' and '='. */
    char text[2 + 2 + 8 + 99 * 8 + 1];
    u32 n = put_hex(text, 0, 1u, 2);
    n = put_hex(text, n, last, 2);
    n = put_hex(text, n, offsets[0], 8);
    for (u32 t = 1; t <= 99u; ++t) n = put_hex(text, n, t <= last ? offsets[t] : 0u, 8);
    struct xo_sha1 h;
    u8 sum[21];
    xo_sha1_start(&h);
    xo_sha1_add(&h, (const u8 *)text, n);
    xo_sha1_finish(&h, sum);
    sum[20] = 0;
    static const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._";
    u32 k = 0;
    for (u32 i = 0; i < 21u; i += 3u) {                   /* 20 bytes: six groups of three, then two and a '-'. */
        u32 word = (u32)sum[i] << 16 | (u32)(i + 1u < 21u ? sum[i + 1u] : 0u) << 8 | (u32)(i + 2u < 21u ? sum[i + 2u] : 0u);
        id[k++] = letters[word >> 18 & 63u];
        id[k++] = letters[word >> 12 & 63u];
        id[k++] = i + 1u < 20u ? letters[word >> 6 & 63u] : '-';
        id[k++] = i + 2u < 20u ? letters[word & 63u] : '-';
    }
    id[27] = '-';
    id[28] = 0;
    u32 at = put_number(toc_text, 0, XO_CDINFO_TOC_BYTES, 1u);
    at = put(toc_text, at, XO_CDINFO_TOC_BYTES, "+");
    at = put_number(toc_text, at, XO_CDINFO_TOC_BYTES, last);
    for (u32 t = 0; t <= last; ++t) {
        at = put(toc_text, at, XO_CDINFO_TOC_BYTES, "+");
        at = put_number(toc_text, at, XO_CDINFO_TOC_BYTES, offsets[t]);
    }
    return last;
}

u32 xo_cdinfo_request(u8 *out, u32 room, const char *id, const char *toc_text, const char *agent) {
    char *text = (char *)out;
    if (!out || !room || !id || !id[0] || !toc_text || !agent) return 0;
    for (u32 i = 0; id[i]; ++i)                           /* Its own signs only: nothing else reaches the line. */
        if (!((id[i] >= 'A' && id[i] <= 'Z') || (id[i] >= 'a' && id[i] <= 'z') || (id[i] >= '0' && id[i] <= '9')
              || id[i] == '.' || id[i] == '_' || id[i] == '-'))
            return 0;
    for (u32 i = 0; toc_text[i]; ++i)
        if (!((toc_text[i] >= '0' && toc_text[i] <= '9') || toc_text[i] == '+')) return 0;
    u32 at = put(text, 0, room, "GET /ws/2/discid/");
    at = put(text, at, room, id);
    at = put(text, at, room, "?toc=");
    at = put(text, at, room, toc_text);
    at = put(text, at, room, "&cdstubs=no&inc=artist-credits+recordings&fmt=json HTTP/1.0\r\nHost: ");
    at = put(text, at, room, XO_CDINFO_HOST);
    at = put(text, at, room, "\r\nUser-Agent: ");
    at = put(text, at, room, agent);
    at = put(text, at, room, "\r\nAccept: application/json\r\nConnection: close\r\n\r\n");
    return at >= room ? 0u : at;              /* put() says room when it was cut. */
}

/* ---- a little JSON: positions in the answer; 0 is never one (the body comes after the headers) ---- */
static u32 blank(const u8 *a, u32 at, u32 end) {
    while (at < end && (a[at] == ' ' || a[at] == '\t' || a[at] == '\n' || a[at] == '\r')) ++at;
    return at;
}

static u32 past_string(const u8 *a, u32 at, u32 end) {
    for (++at; at < end; ++at) {
        if (a[at] == '\\') ++at;
        else if (a[at] == '"') return at + 1u;
    }
    return 0;                                             /* Cut. */
}

/* After the value that begins at `at`; 0 when it is cut or is not one. */
static u32 past_value(const u8 *a, u32 at, u32 end) {
    u32 depth = 0;
    at = blank(a, at, end);
    if (at >= end) return 0;
    if (a[at] == '"') return past_string(a, at, end);
    if (a[at] != '{' && a[at] != '[') {
        u32 from = at;
        while (at < end && a[at] != ',' && a[at] != '}' && a[at] != ']' && a[at] != ' ' && a[at] != '\n' && a[at] != '\r')
            ++at;
        return at < end && at > from ? at : 0u;
    }
    for (; at < end; ++at) {
        if (a[at] == '"') {
            u32 after = past_string(a, at, end);
            if (!after) return 0;
            at = after - 1u;
        } else if (a[at] == '{' || a[at] == '[') {
            if (++depth > 64u) return 0;
        } else if (a[at] == '}' || a[at] == ']') {
            if (!--depth) return at + 1u;
        }
    }
    return 0;
}

/* The value of `key` in the object at `object`; 0: none, or the object is cut before it. */
static u32 member(const u8 *a, u32 object, u32 end, const char *key) {
    u32 at = blank(a, object, end);
    if (!object || at >= end || a[at] != '{') return 0;
    at = blank(a, at + 1u, end);
    while (at < end && a[at] == '"') {
        u32 name = at + 1u, after = past_string(a, at, end);
        if (!after) return 0;
        u32 colon = blank(a, after, end);
        if (colon >= end || a[colon] != ':') return 0;
        u32 value = blank(a, colon + 1u, end), k = 0;
        while (key[k] && name + k + 1u < after && a[name + k] == (u8)key[k]) ++k;
        if (!key[k] && name + k + 1u == after) return value < end ? value : 0u;
        u32 next = past_value(a, value, end);
        if (!next) return 0;
        at = blank(a, next, end);
        if (at >= end || a[at] != ',') return 0;
        at = blank(a, at + 1u, end);
    }
    return 0;
}

/* The first element of the array at `array`, and the one after `element`; 0: none more. */
static u32 first_of(const u8 *a, u32 array, u32 end) {
    u32 at = blank(a, array, end);
    if (!array || at >= end || a[at] != '[') return 0;
    at = blank(a, at + 1u, end);
    return at < end && a[at] != ']' ? at : 0u;
}

static u32 next_of(const u8 *a, u32 element, u32 end) {
    u32 at = past_value(a, element, end);
    if (!at) return 0;
    at = blank(a, at, end);
    if (at >= end || a[at] != ',') return 0;
    at = blank(a, at + 1u, end);
    return at < end ? at : 0u;
}

/* A string's text in Latin-1 (escapes and UTF-8 read; a sign Latin-1 has not: '?'; a control: a space), cut to
 * `room`. Its length; 0 when it is not a whole string. */
static u32 text_of(const u8 *a, u32 at, u32 end, char *out, u32 room) {
    u32 n = 0;
    out[0] = 0;
    if (!at || at >= end || a[at] != '"' || !past_string(a, at, end)) return 0;
    for (++at; at < end && a[at] != '"';) {
        u32 c = a[at], sign;
        if (c == '\\' && at + 1u < end) {
            u32 e = a[at + 1u];
            at += 2u;
            if (e == 'u') {
                u32 code = 0, k = 0;
                for (; k < 4u && at < end; ++k, ++at) {
                    u32 d = a[at];
                    code = code << 4 | (d >= '0' && d <= '9' ? d - '0' : d >= 'a' && d <= 'f' ? d - 'a' + 10u
                                        : d >= 'A' && d <= 'F' ? d - 'A' + 10u : 0u);
                }
                if (code >= 0xd800u && code < 0xdc00u && at + 6u <= end && a[at] == '\\' && a[at + 1u] == 'u') at += 6u;
                sign = code < 0x20u ? ' ' : code <= 0xffu ? code : '?';
            } else {
                sign = e == 'n' || e == 't' || e == 'r' || e == 'b' || e == 'f' ? ' ' : e;
            }
        } else if (c < 0x80u) {
            sign = c < 0x20u ? ' ' : c;
            at += 1u;
        } else if ((c & 0xe0u) == 0xc0u && at + 1u < end) {
            sign = (c & 0x1fu) << 6 | (a[at + 1u] & 0x3fu);
            if (sign < 0xa0u) sign = '?';
            at += 2u;
        } else {
            sign = '?';
            at += (c & 0xf0u) == 0xe0u ? 3u : (c & 0xf8u) == 0xf0u ? 4u : 1u;
        }
        if (n + 1u < room) out[n++] = (char)sign;
    }
    out[n] = 0;
    return n;
}

static u32 number_of(const u8 *a, u32 at, u32 end) {
    u32 value = 0;
    for (u32 k = 0; at && at < end && a[at] >= '0' && a[at] <= '9' && k < 9u; ++at, ++k) value = value * 10u + (a[at] - '0');
    return value;
}

static u32 same_text(const u8 *a, u32 at, u32 end, const char *text) {
    char got[XO_CDINFO_ID_BYTES];
    if (!text_of(a, at, end, got, sizeof(got))) return 0;
    u32 k = 0;
    while (text[k] && got[k] == text[k]) ++k;
    return !text[k] && !got[k];
}

u32 xo_cdinfo_status(const u8 *answer, u32 bytes) {
    if (!answer || bytes < 12u || answer[0] != 'H' || answer[1] != 'T' || answer[2] != 'T' || answer[3] != 'P'
        || answer[4] != '/' || answer[8] != ' ')
        return 0;
    return number_of(answer, 9, 12);
}

u32 xo_cdinfo_read(const u8 *answer, u32 bytes, const char *id, u32 tracks, struct xo_cdinfo *out) {
    const u8 *a = answer;
    if (!a || bytes < 16u || !out || !id || a[0] != 'H' || a[1] != 'T' || a[2] != 'T' || a[3] != 'P' || a[4] != '/'
        || a[8] != ' ')
        return XO_CDINFO_WRONG;
    u32 status = number_of(a, 9, bytes);
    if (status == 404u) return XO_CDINFO_UNKNOWN;
    if (status == 503u || status == 429u) return XO_CDINFO_BUSY;
    if (status != 200u) return XO_CDINFO_WRONG;
    u32 body = 0;
    for (u32 i = 12u; i + 3u < bytes && !body; ++i)
        if (a[i] == '\r' && a[i + 1u] == '\n' && a[i + 2u] == '\r' && a[i + 3u] == '\n') body = i + 4u;
    if (!body) return XO_CDINFO_WRONG;
    u32 releases = member(a, blank(a, body, bytes), bytes, "releases");
    if (!releases) return XO_CDINFO_UNKNOWN;
    /* The medium that has this very disc; else the first with as many tracks; else the first. */
    u32 release = 0, medium = 0, count = 0;
    for (u32 pass = 0; pass < 3u && !medium; ++pass) {
        u32 r = first_of(a, releases, bytes);
        for (u32 ri = 0; r && ri < 200u && !medium; ++ri, r = next_of(a, r, bytes)) {
            u32 m = first_of(a, member(a, r, bytes, "media"), bytes);
            for (u32 mi = 0; m && mi < 64u && !medium; ++mi, m = next_of(a, m, bytes)) {
                if (pass == 0u) {
                    u32 d = first_of(a, member(a, m, bytes, "discs"), bytes);
                    for (u32 di = 0; d && di < 512u && !medium; ++di, d = next_of(a, d, bytes))
                        if (same_text(a, member(a, d, bytes, "id"), bytes, id)) medium = m;
                } else if (pass == 1u ? number_of(a, member(a, m, bytes, "track-count"), bytes) == tracks : 1) {
                    medium = m;
                }
            }
            if (medium) release = r;
        }
    }
    if (!release || !medium) return XO_CDINFO_UNKNOWN;
    static struct xo_cdinfo found;              /* 4.8 KiB: not on the stack. */
    for (u32 i = 0; i < sizeof(found); ++i) ((u8 *)&found)[i] = 0;
    text_of(a, member(a, release, bytes, "title"), bytes, found.album, sizeof(found.album));
    u32 n = 0, credit = first_of(a, member(a, release, bytes, "artist-credit"), bytes);
    for (u32 ci = 0; credit && ci < 16u; ++ci, credit = next_of(a, credit, bytes)) {
        char part[XO_CDINFO_TEXT];
        text_of(a, member(a, credit, bytes, "name"), bytes, part, sizeof(part));
        n = put(found.artist, n, sizeof(found.artist), part);
        text_of(a, member(a, credit, bytes, "joinphrase"), bytes, part, sizeof(part));
        n = put(found.artist, n, sizeof(found.artist), part);
    }
    u32 track = first_of(a, member(a, medium, bytes, "tracks"), bytes);
    for (; track && count < XO_DVD_TRACKS; track = next_of(a, track, bytes)) {
        if (!text_of(a, member(a, track, bytes, "title"), bytes, found.title[count], XO_CDINFO_TEXT)) {
            /* Its recording's title, when the track has none of its own. */
            text_of(a, member(a, member(a, track, bytes, "recording"), bytes, "title"), bytes, found.title[count], XO_CDINFO_TEXT);
        }
        count++;
    }
    found.tracks = count;
    if (!found.album[0] && !count) return XO_CDINFO_UNKNOWN;
    *out = found;
    return XO_CDINFO_FOUND;
}

/* ---- the WAV's head ---- */
static void le32(u8 *p, u32 v) {
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
    p[2] = (u8)(v >> 16);
    p[3] = (u8)(v >> 24);
}

static void four(u8 *out, const char *id) {
    for (u32 i = 0; i < 4u; ++i) out[i] = (u8)id[i];
}

static u32 tag(u8 *out, u32 at, u32 room, const char *id, const char *text) {
    u32 length = 0;
    while (text && text[length] && length < XO_CDINFO_TEXT) ++length;
    if (!length) return at;
    u32 whole = length + 1u, padded = whole + (whole & 1u);
    if (at + 8u + padded > room) return room + 1u;
    four(out + at, id);
    le32(out + at + 4u, whole);
    for (u32 i = 0; i < length; ++i) out[at + 8u + i] = (u8)text[i];
    out[at + 8u + length] = 0;
    if (padded > whole) out[at + 8u + whole] = 0;
    return at + 8u + padded;
}

u32 xo_cdinfo_wav_head(u8 *out, u32 room, u32 sound, const char *title, const char *artist, const char *album) {
    static const u8 fmt[24] = {'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 2, 0, 0x44, 0xac, 0, 0, 0x10, 0xb1, 2, 0, 4, 0, 16, 0};
    if (!out || room < 44u) return 0;
    u32 at = 12;
    for (u32 i = 0; i < 24u; ++i) out[at + i] = fmt[i];
    at += 24u;
    u32 list = at;
    if ((title && title[0]) || (artist && artist[0]) || (album && album[0])) {
        if (at + 12u > room) return 0;
        four(out + at, "LIST");
        four(out + at + 8u, "INFO");
        at += 12u;
        at = tag(out, at, room, "INAM", title);
        if (at <= room) at = tag(out, at, room, "IART", artist);
        if (at <= room) at = tag(out, at, room, "IPRD", album);
        if (at > room) return 0;
        le32(out + list + 4u, at - list - 8u);
    }
    if (at + 8u > room || sound > 0xffffffffu - at - 8u) return 0;
    four(out + at, "data");
    le32(out + at + 4u, sound);
    at += 8u;
    four(out, "RIFF");
    le32(out + 4, at - 8u + sound);
    four(out + 8, "WAVE");
    return at;
}

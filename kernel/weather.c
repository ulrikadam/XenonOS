/* V1.78.0: the weather's words (include/weather.h). */
#include "weather.h"

static u32 put(u8 *out, u32 at, u32 room, const char *text) {
    for (u32 i = 0; text[i]; ++i) {
        if (at >= room) return room + 1u;
        out[at++] = (u8)text[i];
    }
    return at;
}

static u32 put_byte(u8 *out, u32 at, u32 room, u32 byte) {
    if (at >= room) return room + 1u;
    out[at] = (u8)byte;
    return at + 1u;
}

/* A number of ten-thousandths as "-12.3456". */
static u32 put_degrees(u8 *out, u32 at, u32 room, int value) {
    u32 whole, rest, digits = 0;
    char text[8];
    if (value < 0) {
        at = put_byte(out, at, room, '-');
        value = -value;
    }
    whole = (u32)value / 10000u;
    rest = (u32)value % 10000u;
    do {
        text[digits++] = (char)('0' + whole % 10u);
        whole /= 10u;
    } while (whole && digits < sizeof(text));
    while (digits && at <= room) at = put_byte(out, at, room, (u32)text[--digits]);
    if (at <= room) at = put_byte(out, at, room, '.');
    for (u32 scale = 1000u; scale && at <= room; scale /= 10u) at = put_byte(out, at, room, '0' + rest / scale % 10u);
    return at;
}

static u32 put_end(u8 *out, u32 at, u32 room, const char *host) {
    at = put(out, at, room, " HTTP/1.0\r\nHost: ");
    if (at <= room) at = put(out, at, room, host);
    if (at <= room) at = put(out, at, room, "\r\nUser-Agent: XenonOS\r\nConnection: close\r\n\r\n");
    return at > room ? 0u : at;
}

u32 xo_weather_request(u8 *out, u32 room, int latitude, int longitude) {
    if (!out || latitude < -900000 || latitude > 900000 || longitude < -1800000 || longitude > 1800000) return 0;
    u32 at = put(out, 0, room, "GET /v1/forecast?latitude=");
    if (at <= room) at = put_degrees(out, at, room, latitude);
    if (at <= room) at = put(out, at, room, "&longitude=");
    if (at <= room) at = put_degrees(out, at, room, longitude);
    if (at <= room) at = put(out, at, room, "&current_weather=true");
    return at > room ? 0u : put_end(out, at, room, XO_WEATHER_HOST);
}

static u32 put_escaped(u8 *out, u32 at, u32 room, u32 byte) {
    static const char hex[] = "0123456789ABCDEF";
    at = put_byte(out, at, room, '%');
    if (at <= room) at = put_byte(out, at, room, (u32)hex[byte >> 4]);
    if (at <= room) at = put_byte(out, at, room, (u32)hex[byte & 15u]);
    return at;
}

u32 xo_weather_place_request(u8 *out, u32 room, const char *typed) {
    u32 length = 0;
    while (typed && typed[length]) ++length;
    if (!out || !length || length > XO_WEATHER_TYPED_MOST) return 0;
    u32 at = put(out, 0, room, "GET /v1/search?name=");
    for (u32 i = 0; i < length && at <= room; ++i) {    /* Latin-1 said as UTF-8, every sign that is not plain escaped. */
        u32 c = (u8)typed[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.') {
            at = put_byte(out, at, room, c);
        } else if (c < 0x80u) {
            at = put_escaped(out, at, room, c < 0x20u ? ' ' : c);
        } else {
            at = put_escaped(out, at, room, 0xc0u | (c >> 6));
            if (at <= room) at = put_escaped(out, at, room, 0x80u | (c & 0x3fu));
        }
    }
    if (at <= room) at = put(out, at, room, "&count=1&language=fr&format=json");
    return at > room ? 0u : put_end(out, at, room, XO_WEATHER_PLACES_HOST);
}

/* Where what follows the headers begins in an answer "HTTP/1.x 200"; 0 when it is not one. */
static u32 body_of(const u8 *a, u32 bytes) {
    if (!a || bytes < 16u || a[0] != 'H' || a[1] != 'T' || a[2] != 'T' || a[3] != 'P' || a[4] != '/' || a[8] != ' '
        || a[9] != '2' || a[10] != '0' || a[11] != '0')
        return 0;
    for (u32 i = 12u; i + 3u < bytes; ++i)
        if (a[i] == '\r' && a[i + 1u] == '\n' && a[i + 2u] == '\r' && a[i + 3u] == '\n') return i + 4u;
    return 0;
}

/* Where `words` ends in the answer, looked for from `from`; 0 when it is not there. */
static u32 after(const u8 *a, u32 bytes, u32 from, const char *words) {
    u32 length = 0;
    while (words[length]) ++length;
    for (u32 i = from; i + length <= bytes; ++i) {
        u32 k = 0;
        while (k < length && a[i + k] == (u8)words[k]) ++k;
        if (k == length) return i + length;
    }
    return 0;
}

/* A number as the service writes it ("-7.75", "3"), in parts of `scale` (10: tenths): 1 when there is one. */
static u32 number_at(const u8 *a, u32 bytes, u32 at, u32 scale, int *value) {
    u32 negative = 0, digits = 0, whole = 0, part = 0, unit = scale;
    while (at < bytes && a[at] == ' ') ++at;
    if (at < bytes && a[at] == '-') {
        negative = 1;
        ++at;
    }
    for (; at < bytes && a[at] >= '0' && a[at] <= '9'; ++at, ++digits) {
        if (whole > 100000u) return 0;
        whole = whole * 10u + (u32)(a[at] - '0');
    }
    if (!digits) return 0;
    if (at < bytes && a[at] == '.')
        for (++at; at < bytes && a[at] >= '0' && a[at] <= '9'; ++at) {
            unit /= 10u;
            part += (u32)(a[at] - '0') * unit;          /* What is finer than the scale is left out. */
        }
    if (at >= bytes) return 0;                          /* Cut in the middle of a number: not read. */
    *value = negative ? -(int)(whole * scale + part) : (int)(whole * scale + part);
    return 1;
}

u32 xo_weather_read(const u8 *answer, u32 bytes, struct xo_weather *out) {
    int tenths = 0, code = 0, day = 1;
    u32 body = body_of(answer, bytes);
    if (!body || !out) return 0;
    u32 now = after(answer, bytes, body, "\"current_weather\":{");     /* Not its units, written before it. */
    if (!now) return 0;
    u32 t = after(answer, bytes, now, "\"temperature\":"), c = after(answer, bytes, now, "\"weathercode\":");
    u32 d = after(answer, bytes, now, "\"is_day\":");
    if (!t || !c || !number_at(answer, bytes, t, 10u, &tenths) || !number_at(answer, bytes, c, 1u, &code)) return 0;
    if (d && !number_at(answer, bytes, d, 1u, &day)) day = 1;
    if (tenths < -900 || tenths > 700 || code < 0 || code > 99) return 0;       /* Not a temperature of this world. */
    out->tenths = tenths;
    out->code = (u32)code;
    out->day = day != 0;
    return 1;
}

u32 xo_weather_place_read(const u8 *answer, u32 bytes, struct xo_weather_place *out) {
    int latitude = 0, longitude = 0;
    u32 body = body_of(answer, bytes), n = 0;
    if (!body || !out) return 0;
    u32 first = after(answer, bytes, body, "\"results\":[{");
    if (!first) return 0;                               /* No such place. */
    u32 name = after(answer, bytes, first, "\"name\":\""), la = after(answer, bytes, first, "\"latitude\":");
    u32 lo = after(answer, bytes, first, "\"longitude\":");
    if (!name || !la || !lo || !number_at(answer, bytes, la, 10000u, &latitude) || !number_at(answer, bytes, lo, 10000u, &longitude))
        return 0;
    if (latitude < -900000 || latitude > 900000 || longitude < -1800000 || longitude > 1800000) return 0;
    for (u32 i = name; i < bytes && answer[i] != '"' && n + 1u < XO_WEATHER_PLACE_BYTES;) {     /* UTF-8 to Latin-1. */
        u32 c = answer[i], sign;
        if (c == '\\') {                                /* An escape: the sign after it, or '?' for a \uXXXX. */
            sign = i + 1u < bytes && answer[i + 1u] != 'u' ? answer[i + 1u] : '?';
            i += sign == '?' ? 6u : 2u;
        } else if (c < 0x80u) {
            sign = c < 0x20u ? ' ' : c;
            i += 1u;
        } else if ((c & 0xe0u) == 0xc0u && i + 1u < bytes) {
            sign = ((c & 0x1fu) << 6) | (answer[i + 1u] & 0x3fu);
            if (sign > 0xffu || sign < 0xa0u) sign = '?';
            i += 2u;
        } else {                                        /* Three bytes or four: no such sign in Latin-1. */
            sign = '?';
            i += (c & 0xf0u) == 0xe0u ? 3u : (c & 0xf8u) == 0xf0u ? 4u : 1u;
        }
        out->name[n++] = (char)sign;
    }
    if (!n) return 0;
    out->name[n] = 0;
    out->latitude = latitude;
    out->longitude = longitude;
    return 1;
}

u32 xo_weather_sky(u32 code, u32 day) {
    if (code == 0u) return day ? XO_SKY_CLEAR : XO_SKY_NIGHT;
    if (code <= 2u) return day ? XO_SKY_PARTLY : XO_SKY_NIGHT;
    if (code == 3u) return XO_SKY_CLOUDS;
    if (code == 45u || code == 48u) return XO_SKY_FOG;
    if ((code >= 71u && code <= 77u) || code == 85u || code == 86u) return XO_SKY_SNOW;
    if (code >= 95u) return XO_SKY_STORM;
    if (code >= 51u) return XO_SKY_RAIN;
    return XO_SKY_CLOUDS;
}

int xo_weather_fahrenheit(int tenths) {
    int nine = tenths * 9;
    return (nine >= 0 ? (nine + 2) / 5 : -((-nine + 2) / 5)) + 320;
}

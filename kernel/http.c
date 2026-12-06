#include "http.h"

/* The only pages the kernel may ask for (M104, the user's choice of
 * 2026-12-04): the CD titles' service, without any parameter (it answers
 * "500 Command syntax error.", which proves the whole way). Asking it for
 * titles (M105) needs the user's decision about what identifies the
 * asker. */
static const char *const pages[][2] = {{"gnudb.gnudb.org", "/~cddb/cddb.cgi"}};

static u32 same_text(const char *a, const char *b) {
    u32 i = 0;
    for (; a[i] && b[i] && i < 256u; ++i)
        if (a[i] != b[i]) return 0;
    return a[i] == b[i];
}

u32 xo_http_allowed(const char *host, const char *path) {
    if (!host || !path) return 0;
    for (u32 i = 0; i < sizeof(pages) / sizeof(pages[0]); ++i)
        if (same_text(host, pages[i][0]) && same_text(path, pages[i][1])) return 1;
    return 0;
}

static u32 put(u8 *out, u32 at, u32 capacity, const char *text) {
    for (u32 i = 0; text[i]; ++i) {
        if (at >= capacity) return capacity + 1u;           /* No room: refused below. */
        out[at++] = (u8)text[i];
    }
    return at;
}

u32 xo_http_request(u8 *out, u32 capacity, const char *host, const char *path) {
    if (!out || !xo_http_allowed(host, path)) return 0;
    u32 at = put(out, 0, capacity, "GET ");
    at = put(out, at, capacity, path);
    at = put(out, at, capacity, " HTTP/1.0\r\nHost: ");
    at = put(out, at, capacity, host);
    at = put(out, at, capacity, "\r\nUser-Agent: XenonOS\r\nConnection: close\r\n\r\n");
    return at > capacity ? 0 : at;
}

u32 xo_http_read(const u8 *d, u32 length, struct xo_http_answer *out) {
    if (!out) return 0;
    out->status = out->headers_done = out->body_bytes = out->line_bytes = 0;
    out->line[0] = 0;
    /* "HTTP/1.x NNN": anything else is not an answer. */
    if (!d || length < 12u || d[0] != 'H' || d[1] != 'T' || d[2] != 'T' || d[3] != 'P' || d[4] != '/'
        || d[5] != '1' || d[6] != '.' || (d[7] != '0' && d[7] != '1') || d[8] != ' ')
        return 0;
    u32 status = 0;
    for (u32 i = 9; i < 12u; ++i) {
        if (d[i] < '0' || d[i] > '9') return 0;
        status = status * 10u + (u32)(d[i] - '0');
    }
    if (status < 100u || status > 599u || (length > 12u && d[12] != ' ' && d[12] != '\r')) return 0;
    out->status = status;
    /* The headers end with an empty line. */
    u32 body = 0;
    for (u32 i = 12; i + 3u < length; ++i) {
        if (d[i] == '\r' && d[i + 1] == '\n' && d[i + 2] == '\r' && d[i + 3] == '\n') {
            body = i + 4u;
            break;
        }
    }
    if (!body) return 1;
    out->headers_done = 1;
    out->body_bytes = length - body;
    /* Its first line, printable characters only, in capitals. */
    u32 n = 0;
    for (u32 i = body; i < length && n < XO_HTTP_LINE_MAX; ++i) {
        u8 c = d[i];
        if (c == '\r' || c == '\n') break;
        if (c >= 'a' && c <= 'z') c = (u8)(c - 32u);
        out->line[n++] = (c >= 0x20u && c < 0x7fu) ? (char)c : '?';
    }
    out->line[n] = 0;
    out->line_bytes = n;
    return 1;
}

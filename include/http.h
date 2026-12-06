#ifndef XENONOS_HTTP_H
#define XENONOS_HTTP_H
#include "xenonos.h"

/* M104: the request for one page of a fixed list (kernel/http.c), in plain
 * HTTP/1.0, and the answer read with care: its status, the size of what
 * follows the headers, and its first line in printable capitals. Pure.
 * Nothing about the user is ever in a request. See docs/RESEAU.md. */
#define XO_HTTP_PORT 80u
#define XO_HTTP_LINE_MAX 64u                /* The first line kept, shown on a 64-column screen. */
struct xo_http_answer {
    u32 status;                             /* 100 to 599; 0: not an HTTP answer. */
    u32 headers_done;                       /* The blank line after the headers was there. */
    u32 body_bytes;
    u32 line_bytes;
    char line[XO_HTTP_LINE_MAX + 1u];
};
/* 1 for a page of the list on that host. */
u32 xo_http_allowed(const char *host, const char *path);
/* The request: its length, or 0 when not on the list or there is no room. */
u32 xo_http_request(u8 *out, u32 capacity, const char *host, const char *path);
/* Reads an answer (whole, or what was kept of it): 1 when it is one. */
u32 xo_http_read(const u8 *data, u32 length, struct xo_http_answer *out);

#endif

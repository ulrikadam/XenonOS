#ifndef XENONOS_TCP_H
#define XENONOS_TCP_H
#include "xenonos.h"

/* M104: one TCP connection at a time (RFC 9293), opened by the console
 * only: it never listens, and a segment that would open one towards it is
 * ignored. It sends one request, keeps what comes back (XO_TCP_KEEP bytes
 * at most), and closes. Pure: it is given the frames received and hands
 * back the ones to send; it touches no hardware. Driven by kernel/inet.c. */
enum { XO_TCP_IDLE, XO_TCP_SYN_SENT, XO_TCP_ESTABLISHED, XO_TCP_CLOSING, XO_TCP_DONE };
enum {
    XO_TCP_PENDING,
    XO_TCP_OK,                              /* The whole answer, closed by the other side. */
    XO_TCP_REFUSED,                         /* Reset before it was open. */
    XO_TCP_NO_ANSWER,                       /* Our opening, or our request, never acknowledged. */
    XO_TCP_CUT,                             /* Reset in the middle of the answer. */
    XO_TCP_TOO_LONG,                        /* More than we keep: cut by us. */
    XO_TCP_TOO_SLOW,                        /* Not over within XO_TCP_LIMIT_MS: cut by us. */
};
#define XO_TCP_KEEP 8192u
#define XO_TCP_REQUEST_MAX 256u
#define XO_TCP_RETRY_MS 1000u
#define XO_TCP_TRIES 3u
#define XO_TCP_LIMIT_MS 10000u
#define XO_TCP_SEGMENT_MAX 1460u            /* Our frames: 1514 bytes. */
struct xo_tcp {
    u32 state, result;
    u8 mac[6], hop_mac[6];                  /* Ours; the router's, through which everything goes. */
    u32 address, peer, port, peer_port;
    u32 iss, una, nxt, rcv;                 /* Our first number, the first not acknowledged, the next to send,
                                             * the next expected from the other side. */
    u32 tries, sent_at, started_at;
    u32 request_bytes, received, peer_closed;
    u8 request[XO_TCP_REQUEST_MAX];
    u8 data[XO_TCP_KEEP];
};
/* Opens towards `peer`:`peer_port` from our `port`, with `iss` our first
 * number (unpredictable), and the request to send once it is open. */
void xo_tcp_start(struct xo_tcp *t, const u8 mac[6], u32 address, const u8 hop_mac[6], u32 peer, u32 peer_port,
                  u32 port, u32 iss, const u8 *request, u32 request_bytes, u32 now_ms);
/* `frame` 0: the clock's step. Returns the length of a frame written to
 * `out` to send, or 0. The state becomes XO_TCP_DONE with `result`. */
u32 xo_tcp_step(struct xo_tcp *t, u32 now_ms, const u8 *frame, u32 length, u8 *out, u32 capacity);
void xo_tcp_forget(struct xo_tcp *t);

#endif

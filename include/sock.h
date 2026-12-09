#ifndef XENONOS_SOCK_H
#define XENONOS_SOCK_H
#include "xenonos.h"

/* V1.21.0: the TCP connections of programs to the Internet (services of
 * version 14, include/xo_app.h), the user's decision of 6 December 2026:
 * "Oui, après la vidéo" (the Internet opened to programs, to any site, only
 * while the switch of M103 is on). Up to XO_SOCKS at once, each opened by
 * the console only (it never listens: a segment that would open one towards
 * it is ignored), to a name looked up through the home router's name
 * server, or written as an address; only a public address of the Internet
 * is ever reached (xo_dns_public): never the home network. RFC 9293, kept
 * small: a segment ahead of its turn is kept where it will be read (since
 * V1.23.7, XO_SOCK_AHEAD stretches at most; before, it was thrown away and
 * came again with all that followed) and answered with what is expected,
 * our own sent again from the first one not acknowledged, waits doubled,
 * no window scaling. Pure: it is given
 * the frames received and hands back the ones to send, one at a time; it
 * touches no hardware. Its memory (XO_SOCK_MEMORY) is lent by the caller. */
#define XO_SOCKS 4u
#define XO_SOCK_NAME_MAX 254u                   /* 253 characters and the final zero. */
#define XO_SOCK_RING 65536u                     /* What came and was not read yet, for each. */
#define XO_SOCK_SEND 16384u                     /* What is to be sent and not acknowledged yet. */
#define XO_SOCK_MEMORY (XO_SOCKS * (XO_SOCK_RING + XO_SOCK_SEND))
#define XO_SOCK_SEGMENT 1360u                   /* Our segments: room left for tunnels on the way. */
#define XO_SOCK_ARP_WAIT_MS 1000u
#define XO_SOCK_ARP_TRIES 3u
#define XO_SOCK_DNS_WAIT_MS 2000u
#define XO_SOCK_DNS_TRIES 3u
#define XO_SOCK_RTO_MS 1000u                    /* The first wait for an acknowledgement, */
#define XO_SOCK_RTO_MOST_MS 8000u               /* doubled up to this. */
#define XO_SOCK_SYN_TRIES 4u
#define XO_SOCK_TRIES 8u                        /* Sent again this many times at most. */
#define XO_SOCK_CLOSE_MS 10000u                 /* A closing connection is forgotten after that. */
#define XO_SOCK_AHEAD 4u                        /* V1.23.7: stretches kept ahead of a missing segment. */
#define XO_SOCK_AGAIN 3u                        /* What is expected said again this often: the other side
                                                 * then sends the missing segment without waiting. */

struct xo_sock {
    u32 state, result, owner;                   /* owner: the program + 1; 0 once it let go. */
    char name[XO_SOCK_NAME_MAX];
    u32 peer, peer_port, port, dns_id, dns_port;
    u32 iss, una, rcv, peer_window;             /* Our first number, the first not acknowledged,
                                                 * the next expected; how much the other side takes. */
    u32 sent, fin_out, fin_wanted, fin_acked, peer_fin, rst_due, ack_due, window_said;
    u32 tries, rto, timing, sent_at, probe_noted, probe_at, closing_at, noted;
    u32 rx_head, rx_count, tx_count;
    /* V1.23.7: what came ahead of its turn, already in the ring past what is missing: each stretch's
     * first number and the one after its last; the other side's end seen ahead, and where. */
    u32 ahead_count, ahead[XO_SOCK_AHEAD][2], fin_ahead, fin_at, again;
    u8 *rx, *tx;
};
struct xo_socks {
    u32 open;                                   /* The switch of M103. */
    u32 home;                                   /* V1.36.0: the home network only (xo_socks_home). */
    u8 mac[6], router_mac[6], server_mac[6];
    u32 address, mask, router, server;          /* The lease of the way out. */
    u32 known[2], arp_tries[2], arp_at[2], arp_noted[2], next;     /* [0] the router, [1] the name server. */
    u8 *memory;
    struct xo_sock s[XO_SOCKS];
};
/* Everything forgotten; `memory`: XO_SOCK_MEMORY bytes, or 0 (none opens). */
void xo_socks_init(struct xo_socks *n, u8 *memory);
/* V1.36.0: this set reaches the home network only (the network drive, include/nas.h): an address written as
 * such, never a public one of the Internet, never a name; its frames go to the "router" given to
 * xo_socks_route, which is the drive itself when it is on the same network. Kept until xo_socks_init. */
void xo_socks_home(struct xo_socks *n);
/* The switch: closed, every connection ends (XO_NET_CLOSED) and nothing more is sent. */
void xo_socks_switch(struct xo_socks *n, u32 open);
/* The way out: our hardware address, our address and mask, the router and the name server the home
 * router gave. Another one than before ends every connection (XO_NET_NO_WAY). */
void xo_socks_route(struct xo_socks *n, const u8 mac[6], u32 address, u32 mask, u32 router, u32 server);
/* A connection for `owner` (a program + 1) to `name` (a name or a dotted address) and `port`, with 16
 * unpredictable bytes (our first number, our ports, the question's number). Its number, 1 to XO_SOCKS,
 * whose state tells how it goes; 0 when all are in use. */
u32 xo_sock_open(struct xo_socks *n, u32 owner, const char *name, u32 port, const u8 random[16], u32 now_ms);
u32 xo_sock_state(const struct xo_socks *n, u32 owner, u32 which);        /* XO_NET_..., 0: not its own. */
u32 xo_sock_send(struct xo_socks *n, u32 owner, u32 which, const u8 *data, u32 bytes);    /* Bytes taken. */
u32 xo_sock_receive(struct xo_socks *n, u32 owner, u32 which, u8 *out, u32 capacity);    /* Bytes given. */
/* Let go: closed gently once everything came and was read and all it gave is sent, else reset. */
void xo_sock_close(struct xo_socks *n, u32 owner, u32 which, u32 now_ms);
void xo_sock_close_all(struct xo_socks *n, u32 owner);                     /* The program ended. */
u32 xo_socks_busy(const struct xo_socks *n);                               /* 1 while any is in use. */
/* A frame received (taken, nothing sent: returns 0), or, `frame` 0, the clock's step: the length of one
 * frame written to `out` to send by the way out, 0 when there is nothing more to send now. */
u32 xo_socks_step(struct xo_socks *n, u32 now_ms, const u8 *frame, u32 length, u8 *out, u32 capacity);

#endif

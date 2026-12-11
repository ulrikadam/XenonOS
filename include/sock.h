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
 * no window scaling. V1.44.0: selective acknowledgements (RFC 2018): "SACK
 * permitted" in our opening and, when the other side permits it too, the
 * stretches held past a gap named in every acknowledgement sent while the
 * gap is open, the newest first; what the other side says it holds of ours
 * is not used (our own sendings are small). Pure: it is given
 * the frames received and hands back the ones to send, one at a time; it
 * touches no hardware. Its memory (XO_SOCK_MEMORY) is lent by the caller. */
#define XO_SOCKS 4u
#define XO_SOCK_NAME_MAX 254u                   /* 253 characters and the final zero. */
/* What came and was not read yet, for each. V1.42.0: twice what a window can say (no window scaling: 65535 at
 * most). With 64 KiB, an answer of the network drive to a read asked ahead (65620 bytes) filled the ring while
 * the program was busy, the window said shut at every block, and its opening again hung on one acknowledgement
 * (the review of 10 December 2026). Now such an answer waits whole and the window stays open. */
#define XO_SOCK_RING 131072u
#define XO_SOCK_SEND 16384u                     /* What is to be sent and not acknowledged yet. */
#define XO_SOCK_MEMORY (XO_SOCKS * (XO_SOCK_RING + XO_SOCK_SEND))
#define XO_SOCK_SEGMENT 1360u                   /* Our segments: room left for tunnels on the way. */
#define XO_SOCK_ARP_WAIT_MS 1000u
#define XO_SOCK_ARP_TRIES 3u
#define XO_SOCK_DNS_WAIT_MS 2000u
#define XO_SOCK_DNS_TRIES 3u
#define XO_SOCK_RTO_MS 1000u                    /* The first wait for an acknowledgement, */
#define XO_SOCK_HOME_RTO_MS 250u                /* V1.41.2: at home (the network drive, a few ms away), */
#define XO_SOCK_RTO_MOST_MS 8000u               /* doubled up to this. */
#define XO_SOCK_SYN_TRIES 4u
#define XO_SOCK_TRIES 8u                        /* Sent again this many times at most. */
#define XO_SOCK_CLOSE_MS 10000u                 /* A closing connection is forgotten after that. */
#define XO_SOCK_AHEAD 4u                        /* V1.23.7: stretches kept ahead of a missing segment. */
#define XO_SOCK_ACK_OWED_MS 10u                 /* V1.39.0: at home, a segment's acknowledgement waits this long
                                                 * for the next one (2 ms in V1.38.0: shorter than the ~3 ms
                                                 * between two frames of the Wi-Fi, so each was acknowledged). */
#define XO_SOCK_AGAIN 3u                        /* What is expected said again this often: the other side
                                                 * then sends the missing segment without waiting. */
#define XO_SOCK_REOPEN_MS 50u                   /* V1.42.0: a window said open again after it was shut is said */
#define XO_SOCK_REOPEN_SAYS 2u                  /* again after this long without data, this often at most. */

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
    /* V1.38.0: at home (xo_socks_home), every other segment acknowledged: one owed, since when. */
    u32 every_other, ack_owed, ack_owed_seen, ack_owed_at;
    /* V1.40.0: what happened since the counts were last taken (xo_socks_take_stats). */
    u32 seen_ahead, seen_again, resent, ring_full, window_shut;
    u32 heard_at;                               /* V1.40.1: when its last segment came. */
    /* V1.42.0: the window said open again after it was shut: how often it may still be said again, whether
     * its first saying left and when; the other side's probes answered and the window said again, counted. */
    u32 reopened, reopened_seen, reopened_at, probes, said_again;
    /* V1.44.0: the other side said "SACK permitted" when it answered our opening; acknowledgements that
     * named the stretches held past a gap, counted. */
    u32 sack, sacked;
    u8 *rx, *tx;
};
/* V1.40.1: a connection as it stands, for the journal: bytes come and not read yet, the room last said, the
 * other side's window, ours sent and not acknowledged, waiting to be sent, stretches kept ahead of what is
 * missing, an acknowledgement owed, the wait before sending again and the tries, how long since a segment
 * came. */
struct xo_sock_view {
    u32 state, unread, room_said, peer_window, unacked, waiting, ahead, owed, rto, tries, quiet_ms;
};
/* V1.40.0: a set's counts, its connections' together: segments that came out of order (one before them was
 * missing), that came again (had already: the other side sent them again), ours sent again (nothing
 * acknowledged in time), segments the ring had no room for, acknowledgements that said a window shut (less
 * than a segment). V1.42.0: the other side's empty segments that were not where we are (its probes of a shut
 * window, its keep-alives), each answered; our window said again because nothing came after it opened. */
struct xo_socks_stats {
    u32 ahead, again, resent, full, shut, probes, said_again;
    u32 sacked;                                 /* V1.44.0: acknowledgements sent with the stretches held. */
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
 * xo_socks_route, which is the drive itself when it is on the same network. Kept until xo_socks_init.
 * V1.38.0: its connections acknowledge every other segment (RFC 1122), the end of a message (PSH) and what
 * comes out of order at once, an acknowledgement owed after XO_SOCK_ACK_OWED_MS (V1.39.0: 10 ms; 2 ms before):
 * half the frames sent while a file comes. */
void xo_socks_home(struct xo_socks *n);
/* V1.40.0: the counts since the last call, and back to zero. */
void xo_socks_take_stats(struct xo_socks *n, struct xo_socks_stats *out);
/* V1.40.1: the owner's connection `which` as it stands; 0 when it is not one. */
u32 xo_sock_view(const struct xo_socks *n, u32 owner, u32 which, u32 now_ms, struct xo_sock_view *out);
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

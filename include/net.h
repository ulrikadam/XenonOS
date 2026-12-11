#ifndef XENONOS_NET_H
#define XENONOS_NET_H
#include "xenonos.h"

/* The smallest network stack that lets the kernel talk to a PC on the same
 * cable: it answers ARP and ping for its address, sends UDP broadcasts (its
 * log), and accepts UDP commands on one port. The cable's address is the
 * fixed link-local one, or since M101 the one the home router gives (DHCP).
 * No routing, no TCP, no name lookup: the kernel never tries to reach
 * anything beyond the home network. Frames are untrusted input and are
 * checked field by field. Pure functions: no hardware access. See
 * docs/RESEAU.md.
 */
#define XO_NET_ADDRESS 0xa9fe243cu      /* 169.254.36.60 */
#define XO_NET_LOG_PORT 3600u           /* Kernel -> PC, broadcast. */
#define XO_NET_COMMAND_PORT 3601u       /* PC -> kernel. */
#define XO_NET_COMMAND_MAX 128u
#define XO_NET_FRAME_MAX 1514u

struct xo_net_command {
    u32 length;                         /* 0: no command in this frame. */
    u8 text[XO_NET_COMMAND_MAX];
    u8 sender_mac[6];
    u32 sender_address, sender_port;
};

void xo_net_configure(const u8 mac[6]);
/* Examines one received frame. Returns the length of a frame to send back
 * (ARP or ping reply, written to `reply`), or 0. A valid UDP datagram for
 * the command port is copied to *command. */
u32 xo_net_input(const u8 *frame, u32 length, u8 *reply, u32 capacity, struct xo_net_command *command);
/* Builds a UDP broadcast from the log port to `port`. Returns the frame
 * length, or 0 when it does not fit. */
u32 xo_net_broadcast(u8 *frame, u32 capacity, u32 port, const u8 *data, u32 length);

/* The same datagram for one machine of the same network, given its
 * hardware address: only for private and link-local addresses, and with a
 * time-to-live of 1, so that no router can pass it on. Returns 0 otherwise. */
u32 xo_net_direct(u8 *frame, u32 capacity, const u8 mac[6], u32 address, u32 port,
                  const u8 *data, u32 length);
u32 xo_net_is_local(u32 address);       /* 10/8, 172.16/12, 192.168/16, 169.254/16. */

/* The ARP and ping answers of xo_net_input, for another hardware address
 * and IPv4 address than the wired ones: the Wi-Fi side, once it has a
 * lease. Returns the length of the reply written to `reply`, or 0. */
u32 xo_net_answer(const u8 mac[6], u32 address, const u8 *frame, u32 length, u8 *reply, u32 capacity);
/* The whole of xo_net_input, commands included, for that other identity. */
u32 xo_net_input_as(const u8 mac[6], u32 address, const u8 *frame, u32 length, u8 *reply, u32 capacity,
                    struct xo_net_command *command);
/* Who the datagram builders below speak as, until changed back: the Wi-Fi
 * side while a log line is prepared for it. Null or zero: the wired side. */
void xo_net_identity(const u8 *mac, u32 address);
/* The cable's address (M101): the one the home router gave, with its mask
 * (its subnet's broadcast is then taken too), or 0 for the fixed one. */
void xo_net_set_wired(u32 address, u32 mask);
u32 xo_net_wired(void);

/* ---- M103: what kernel/inet.c needs to go beyond the home network, and
 * only it: pure builders and readers, from and to the identity given. ---- */
/* A broadcast ARP question: who has `target`? (we are `mac`, `address`). */
u32 xo_net_arp_ask(u8 *frame, u32 capacity, const u8 mac[6], u32 address, u32 target);
/* An ARP answer to us (`mac`, `address`): 1, with who answered. */
u32 xo_net_arp_answer(const u8 *frame, u32 length, const u8 mac[6], u32 address, u32 *sender, u8 sender_mac[6]);
/* A UDP datagram from (mac, address, port) to (to_mac, to, to_port), with
 * the usual time to live: its length, or 0. */
u32 xo_net_udp(u8 *frame, u32 capacity, const u8 mac[6], u32 address, u32 port, const u8 to_mac[6], u32 to,
               u32 to_port, const u8 *data, u32 length);
/* A UDP datagram received for (address, port), checked like the commands:
 * its payload's length (0: not one), where it came from, and the payload. */
u32 xo_net_udp_for(const u8 *frame, u32 length, u32 address, u32 port, u32 *from, u32 *from_port,
                   const u8 **payload);
/* M104: a TCP segment (RFC 9293). An opening (SYN) carries our largest
 * segment, 1460 bytes. Its length, or 0. */
u32 xo_net_tcp(u8 *frame, u32 capacity, const u8 mac[6], u32 address, u32 port, const u8 to_mac[6], u32 to,
               u32 to_port, u32 seq, u32 ack, u32 flags, u32 window, const u8 *data, u32 length);
/* A TCP segment received for (address, port), its checksum verified: 1. */
struct xo_net_segment {
    u32 from, from_port, seq, ack, flags, window, length;
    const u8 *data;
    const u8 *options;                          /* V1.44.0: its options, as they came (untrusted). */
    u32 options_bytes;
};
/* V1.44.0: a segment with options of its own (whole words of them, 40 bytes at most, written as they are),
 * and the option `kind` looked for among those of a segment received. */
u32 xo_net_tcp_with(u8 *frame, u32 capacity, const u8 mac[6], u32 address, u32 port, const u8 to_mac[6], u32 to,
                    u32 to_port, u32 seq, u32 ack, u32 flags, u32 window, const u8 *options, u32 options_bytes,
                    const u8 *data, u32 length);
u32 xo_net_tcp_option(const u8 *options, u32 bytes, u32 kind, const u8 **value, u32 *length);
u32 xo_net_tcp_for(const u8 *frame, u32 length, u32 address, u32 port, struct xo_net_segment *out);
/* V1.43.0: what is wrong with a frame received for `address` (IPv4): nothing, or it is not for it
 * (XO_NET_FINE); its header's checksum is wrong; it says more bytes than came (cut short on the way); its TCP
 * or UDP checksum is wrong. For the journal's counts only: the readers refuse such frames by themselves, and
 * said nothing. */
enum { XO_NET_FINE, XO_NET_BAD_HEADER, XO_NET_CUT_SHORT, XO_NET_BAD_SUM };
u32 xo_net_health(const u8 *frame, u32 length, u32 address);

/* ---- DHCP client messages. Used on the Wi-Fi link since the user's
 * decision of 2026-11-29 ("Oui, l'adresse"), and on the cable since M101.
 * Pure: they build and read frames. ---- */
enum { XO_DHCP_DISCOVER = 1, XO_DHCP_OFFER = 2, XO_DHCP_REQUEST = 3, XO_DHCP_ACK = 5, XO_DHCP_NAK = 6 };
struct xo_dhcp_lease {
    u32 kind;                           /* XO_DHCP_OFFER, XO_DHCP_ACK or XO_DHCP_NAK. */
    u32 address, server, mask, router, seconds;
    u32 dns;                            /* M101: its first name server, if it gave one (kept for later). */
};
/* A broadcast DISCOVER or REQUEST (342 bytes). Returns its length, or 0.
 * A REQUEST with `server` 0 asks again for an address held (M101: no server
 * named, the address in "requested", as after a restart). */
u32 xo_dhcp_build(u8 *frame, u32 capacity, const u8 mac[6], u32 xid, u32 kind, u32 requested, u32 server);
/* Reads a server's answer to our transaction. Returns its kind, or 0 when
 * the frame is not a valid answer for us. */
u32 xo_dhcp_parse(const u8 *frame, u32 length, const u8 mac[6], u32 xid, struct xo_dhcp_lease *out);

/* ---- The DHCP client (M101): the cable's, and the Wi-Fi's renewals ----
 * One step per turn of the main loop, and one per frame received: it never
 * waits. A step may hand back a frame to send. Only a private address is
 * taken. Half way through the lease it asks again for the same address,
 * every XO_DHCP_RENEW_EVERY_MS; at the end of the lease without an answer,
 * or on a refusal, the address is given up and asked for afresh (after
 * XO_DHCP_WAIT_MS for a refusal; XO_DHCP_TRIES refusals in a row: it gives
 * up). */
enum { XO_DHCP_IDLE, XO_DHCP_SELECTING, XO_DHCP_REQUESTING, XO_DHCP_BOUND, XO_DHCP_RENEWING, XO_DHCP_GAVE_UP };
#define XO_DHCP_WAIT_MS 2000u               /* For an offer or an answer, */
#define XO_DHCP_TRIES 4u                    /* this many times, then it gives up, */
#define XO_DHCP_AGAIN_MS 30000u             /* V1.46.0: and asks afresh after this long (it gave up for good). */
#define XO_DHCP_RENEW_EVERY_MS 10000u
#define XO_DHCP_LONGEST 2000000u            /* Seconds of a lease counted at most (23 days). */
struct xo_dhcp_client {
    u32 state, xid, tries, sent_at;
    u32 refused;                            /* Refusals in a row. */
    u32 offered, server;                    /* The offer asked for. */
    u32 address, mask, router, dns, seconds;    /* The lease held; address 0: none. */
    u32 bound_at, noted;                    /* When it was granted, and whether that was noted. */
    u32 changed;                            /* Set when the address held changed: cleared by the caller. */
};
void xo_dhcp_start(struct xo_dhcp_client *c, u32 xid);    /* From nothing: a DISCOVER at the next step. */
void xo_dhcp_stop(struct xo_dhcp_client *c);              /* No link: nothing held. */
void xo_dhcp_renew(struct xo_dhcp_client *c);             /* Now: held -> asked again; else asked afresh. */
/* A lease obtained elsewhere (the Wi-Fi's first): held from the next step on. */
void xo_dhcp_bound(struct xo_dhcp_client *c, u32 xid, const struct xo_dhcp_lease *lease);
/* `frame` 0: the clock's step. Returns the length of a frame written to
 * `out` to send, or 0. */
u32 xo_dhcp_step(struct xo_dhcp_client *c, const u8 mac[6], u32 now_ms, const u8 *frame, u32 length,
                 u8 *out, u32 capacity);
/* Milliseconds before the lease is asked again (0: now, or none held). */
u32 xo_dhcp_renews_in(const struct xo_dhcp_client *c, u32 now_ms);

/* ---- Log lines waiting to be sent (kernel/netlog.c) ---- */
#define XO_NETLOG_LINES 128u     /* M120: was 48; M119's start-up pushed out its first three lines. */
#define XO_NETLOG_WIDTH 100u

void xo_netlog_reset(void);
void xo_netlog_char(char ch);           /* Console tap: a line ends at '\n'. */
void xo_netlog_line(const char *text);  /* One complete line. */
/* Builds the next waiting line as a broadcast frame ("XO nnnnn text").
 * Returns its length, or 0 when nothing waits. */
u32 xo_netlog_take(u8 *frame, u32 capacity);
u32 xo_netlog_dropped(void);            /* Lines lost because the queue was full. */
/* The machine whose command was last accepted. Broadcasts are thinned out on
 * some home networks (seen in M15 and M16): each line is therefore also sent
 * straight to that machine. Ignored unless xo_net_direct would accept it. */
void xo_netlog_listener(const u8 mac[6], u32 address);
/* The next waiting line as a datagram for the listener, WITHOUT taking it
 * out of the queue: call it just before xo_netlog_take, which then sends the
 * same line, same number, as a broadcast. 0 when there is no listener. */
u32 xo_netlog_direct(u8 *frame, u32 capacity);
/* The same as a broadcast, also without taking the line out of the queue. */
u32 xo_netlog_peek(u8 *frame, u32 capacity);

/* ---- Commands (kernel/netlog.c) ---- */
enum { XO_COMMAND_NONE, XO_COMMAND_PING, XO_COMMAND_TEXT, XO_COMMAND_PAD, XO_COMMAND_INFO, XO_COMMAND_SOUND,
       XO_COMMAND_USB };
struct xo_command {
    u32 kind;
    u32 buttons, milliseconds;          /* XO_COMMAND_PAD. */
    u32 id;                             /* From a "#n " prefix; 0 when absent. */
};
/* Understands "PING", "TEXTE", "INFO", "SON", "USB" and "MANETTE hhhh [ms]".
 * A command may start with "#n " (n from 1 to 99999999): the sender repeats
 * it with the same number until it is acknowledged, and the kernel carries
 * out a given number only once. */
u32 xo_command_parse(const u8 *text, u32 length, struct xo_command *out);
/* M108: whether a command of `kind` may be carried out. The PC's commands
 * are closed at power-on and opened on the pad only (kernel/main.c):
 * closed, only PING is answered. */
u32 xo_command_allowed(u32 kind, u32 open);
/* One line of the answer to "USB": "U c p D hex" (device descriptor) or
 * "U c p C ooo hex" (configuration descriptor from offset ooo), with at most
 * 32 bytes of data. `line` holds XO_NETLOG_WIDTH characters. Returns the
 * number of characters written, not counting the final 0. */
u32 xo_netlog_usb_line(char *line, u32 controller, u32 port_number, u32 in_config, u32 offset,
                       const u8 *data, u32 count);

#endif

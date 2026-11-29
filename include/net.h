#ifndef XENONOS_NET_H
#define XENONOS_NET_H
#include "xenonos.h"

/* The smallest network stack that lets the kernel talk to a PC on the same
 * cable: it answers ARP and ping for a fixed link-local address, sends UDP
 * broadcasts (its log), and accepts UDP commands on one port. No DHCP, no
 * routing, no TCP, no name lookup: the kernel never tries to reach anything
 * beyond the cable. Frames are untrusted input and are checked field by
 * field. Pure functions: no hardware access. See docs/RESEAU.md.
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

/* ---- DHCP client messages. Used on the Wi-Fi link only, since the user's
 * decision of 2026-11-29 ("Oui, l'adresse"); the wired side keeps its fixed
 * address. Pure: they build and read frames. ---- */
enum { XO_DHCP_DISCOVER = 1, XO_DHCP_OFFER = 2, XO_DHCP_REQUEST = 3, XO_DHCP_ACK = 5, XO_DHCP_NAK = 6 };
struct xo_dhcp_lease {
    u32 kind;                           /* XO_DHCP_OFFER, XO_DHCP_ACK or XO_DHCP_NAK. */
    u32 address, server, mask, router, seconds;
};
/* A broadcast DISCOVER or REQUEST (342 bytes). Returns its length, or 0. */
u32 xo_dhcp_build(u8 *frame, u32 capacity, const u8 mac[6], u32 xid, u32 kind, u32 requested, u32 server);
/* Reads a server's answer to our transaction. Returns its kind, or 0 when
 * the frame is not a valid answer for us. */
u32 xo_dhcp_parse(const u8 *frame, u32 length, const u8 mac[6], u32 xid, struct xo_dhcp_lease *out);

/* ---- Log lines waiting to be sent (kernel/netlog.c) ---- */
#define XO_NETLOG_LINES 48u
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
/* One line of the answer to "USB": "U c p D hex" (device descriptor) or
 * "U c p C ooo hex" (configuration descriptor from offset ooo), with at most
 * 32 bytes of data. `line` holds XO_NETLOG_WIDTH characters. Returns the
 * number of characters written, not counting the final 0. */
u32 xo_netlog_usb_line(char *line, u32 controller, u32 port_number, u32 in_config, u32 offset,
                       const u8 *data, u32 count);

#endif

#ifndef XENONOS_INET_H
#define XENONOS_INET_H
#include "xenonos.h"
#include "tcp.h"
#include "http.h"

/* M103: the way out of the home network, behind a switch. Closed at every
 * power-on; opened only from the user's own pad (kernel/main.c refuses a
 * press sent by the PC). While open, one lookup at a time of a name of the
 * list (kernel/dns.c), through the home router; since M104, optionally
 * followed by one page of the list (kernel/http.c) read over one TCP
 * connection to that name, port 80 (kernel/tcp.c). Nothing else leaves.
 * Pure: it is given the frames received and hands back the ones to send;
 * it touches no hardware. See docs/RESEAU.md. */
enum { XO_INET_IDLE, XO_INET_FINDING_HOP, XO_INET_ASKING, XO_INET_DONE,
       XO_INET_FINDING_ROUTER, XO_INET_CONNECTED,       /* M104's two at the end. */
       XO_INET_TIMING };                                /* V1.29.0: the time asked. */
enum {
    XO_INET_PENDING,                        /* Under way (or nothing asked yet). */
    XO_INET_FOUND,                          /* `found` holds the name's address. */
    XO_INET_NO_SUCH_NAME, XO_INET_NO_ADDRESS, XO_INET_SERVER_FAILED,
    XO_INET_NO_ANSWER,                      /* The name server never answered. */
    XO_INET_NO_HOP,                         /* The router (or the server, on the home network) never answered. */
    XO_INET_NO_ROUTE,                       /* No address from the home router to go out with. */
    XO_INET_NO_SERVER,                      /* The home router gave no name server. */
    XO_INET_NOT_ALLOWED,                    /* Not a name, or a page, of the list. */
    XO_INET_CLOSED,                         /* The switch is off. */
    /* M104, the page: */
    XO_INET_PAGE,                           /* Read: `page` holds what it said. */
    XO_INET_REFUSED,                        /* The connection was refused. */
    XO_INET_NO_CONNECTION,                  /* Never acknowledged. */
    XO_INET_CUT,                            /* Reset in the middle of the answer. */
    XO_INET_TOO_LONG,                       /* More than we keep: cut by us (`page` holds its beginning). */
    XO_INET_TOO_SLOW,                       /* Not over in time: cut by us. */
    XO_INET_NOT_HTTP,                       /* Whatever came back is not an HTTP answer. */
    /* V1.29.0, the time: */
    XO_INET_TIME,                           /* `seconds` holds the time (NTP's count, from 1900). */
    XO_INET_NO_TIME,                        /* No answer that could be the time asked. */
};
#define XO_NTP_PORT 123u
#define XO_NTP_BYTES 48u
#define XO_NTP_UNIX 2208988800u             /* 1900 to 1970, in seconds. */
#define XO_INET_HOP_WAIT_MS 1000u
#define XO_INET_ASK_WAIT_MS 2000u
#define XO_INET_TRIES 3u
#define XO_INET_NAME_MAX 64u
#define XO_INET_PATH_MAX 64u
struct xo_inet {
    u32 open;                               /* The switch. */
    u8 mac[6], hop_mac[6];                  /* Ours on the way out; the first hop's, once learnt. */
    u32 address, server, hop, id, port;
    u32 state, result, tries, sent_at, started_at, took_ms, found;
    char name[XO_INET_NAME_MAX];
    /* M104: the page read once the name is found, when asked for. */
    u32 router, fetch, tcp_port, iss, named_ms;
    char path[XO_INET_PATH_MAX];
    struct xo_tcp tcp;
    struct xo_http_answer page;
    /* V1.29.0: the time asked once the name is found: our UDP port, what we said our time was (unpredictable,
     * never our clock: the answer must give it back), what came. */
    u32 timing, ntp_port, nonce[2], seconds, fraction;
};
void xo_inet_open(struct xo_inet *n);       /* Everything else forgotten. */
void xo_inet_close(struct xo_inet *n);      /* Everything forgotten. */
/* Starts looking `name` up with the lease of one way out (our hardware
 * address, our address, the mask, the router and the name server the home
 * router gave), question number `id`, from UDP port `port`. Returns
 * XO_INET_PENDING when started, else why not (also left in `result`). */
u32 xo_inet_lookup(struct xo_inet *n, const u8 mac[6], u32 address, u32 mask, u32 router, u32 server,
                   const char *name, u32 id, u32 port, u32 now_ms);
/* M104: the same lookup, then the page `path` of that name read from TCP
 * port `tcp_port`, our first number `iss`, through the router. */
u32 xo_inet_fetch(struct xo_inet *n, const u8 mac[6], u32 address, u32 mask, u32 router, u32 server,
                  const char *name, const char *path, u32 id, u32 port, u32 tcp_port, u32 iss, u32 now_ms);
/* V1.29.0 (the user's "ouvrir de base Internet et synchroniser l'horloge", 7 December 2026): the same lookup, then
 * the time asked to the address found (NTP, RFC 5905, client mode, 48 bytes: nothing about the console or the
 * user; the transmit field carries `nonce`, unpredictable, never our clock), from UDP port `ntp_port`, through
 * the router; the answer kept only when it comes from there, gives the nonce back, and says it is synchronised. */
u32 xo_inet_time(struct xo_inet *n, const u8 mac[6], u32 address, u32 mask, u32 router, u32 server,
                 const char *name, u32 id, u32 port, u32 ntp_port, const u32 nonce[2], u32 now_ms);
/* `frame` 0: the clock's step. Returns the length of a frame written to
 * `out` to send by the same way out, or 0. The state becomes XO_INET_DONE
 * with `result` and `took_ms` once it is over. */
u32 xo_inet_step(struct xo_inet *n, u32 now_ms, const u8 *frame, u32 length, u8 *out, u32 capacity);

#endif

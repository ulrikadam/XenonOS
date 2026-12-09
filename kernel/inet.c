#include "inet.h"
#include "dns.h"
#include "net.h"

/* See include/inet.h. The only code that sends beyond the home network
 * (M103, M104): an ARP question for the first hop, the name server's
 * question, then, when a page was asked for, an ARP question for the
 * router and one TCP connection to the name found; since V1.29.0, when the
 * time was asked for, the router's ARP question and the NTP question to the
 * name found (three at most); nothing else, and only while the switch is on. */

static void forget(struct xo_inet *n) {
    volatile u8 *p = (volatile u8 *)n;
    for (u32 i = 0; i < sizeof(*n); ++i) p[i] = 0;
}

void xo_inet_open(struct xo_inet *n) {
    if (!n) return;
    forget(n);
    n->open = 1;
}

void xo_inet_close(struct xo_inet *n) {
    if (n) forget(n);
}

static u32 refuse(struct xo_inet *n, u32 why) {
    n->state = XO_INET_IDLE;
    return n->result = why;
}

/* On the home network, not ourselves, not its broadcast. */
static u32 neighbour(u32 hop, u32 address, u32 mask) {
    return hop && hop != address && (hop & mask) == (address & mask) && (hop | mask) != 0xffffffffu;
}

u32 xo_inet_lookup(struct xo_inet *n, const u8 mac[6], u32 address, u32 mask, u32 router, u32 server,
                   const char *name, u32 id, u32 port, u32 now_ms) {
    if (!n) return XO_INET_CLOSED;
    u32 open = n->open;
    forget(n);
    n->open = open;
    if (!open) return refuse(n, XO_INET_CLOSED);
    if (!xo_dns_allowed(name)) return refuse(n, XO_INET_NOT_ALLOWED);
    /* Our way out: a private address of the home network, from its router. */
    if (!mac || (mac[0] & 1u) || !address || !mask || !xo_net_is_local(address) || port < 1024u || port > 0xffffu)
        return refuse(n, XO_INET_NO_ROUTE);
    if (!server) return refuse(n, XO_INET_NO_SERVER);
    /* The first hop: the name server itself when it is on the home network
     * (often the router), else the router. */
    u32 hop = (server & mask) == (address & mask) ? server : router;
    if (!neighbour(hop, address, mask)) return refuse(n, XO_INET_NO_ROUTE);
    for (u32 i = 0; i < 6u; ++i) n->mac[i] = mac[i];
    for (u32 i = 0; name[i] && i < XO_INET_NAME_MAX - 1u; ++i) n->name[i] = name[i];
    n->address = address;
    n->server = server;
    n->hop = hop;
    n->id = id & 0xffffu;
    n->port = port;
    n->started_at = now_ms;
    n->state = XO_INET_FINDING_HOP;
    return n->result = XO_INET_PENDING;
}

u32 xo_inet_fetch(struct xo_inet *n, const u8 mac[6], u32 address, u32 mask, u32 router, u32 server,
                  const char *name, const char *path, u32 id, u32 port, u32 tcp_port, u32 iss, u32 now_ms) {
    u32 code = xo_inet_lookup(n, mac, address, mask, router, server, name, id, port, now_ms);
    if (code != XO_INET_PENDING) return code;
    if (!xo_http_allowed(name, path)) return refuse(n, XO_INET_NOT_ALLOWED);
    /* The page comes through the router, whatever the name server's place. */
    if (!neighbour(router, address, mask) || tcp_port < 1024u || tcp_port > 0xffffu || tcp_port == port)
        return refuse(n, XO_INET_NO_ROUTE);
    for (u32 i = 0; path[i] && i < XO_INET_PATH_MAX - 1u; ++i) n->path[i] = path[i];
    n->router = router;
    n->tcp_port = tcp_port;
    n->iss = iss;
    n->fetch = 1;
    return XO_INET_PENDING;
}

u32 xo_inet_time(struct xo_inet *n, const u8 mac[6], u32 address, u32 mask, u32 router, u32 server,
                 const char *name, u32 id, u32 port, u32 ntp_port, const u32 nonce[2], u32 now_ms) {
    u32 code = xo_inet_lookup(n, mac, address, mask, router, server, name, id, port, now_ms);
    if (code != XO_INET_PENDING) return code;
    if (!neighbour(router, address, mask) || !nonce || (!nonce[0] && !nonce[1]) || ntp_port < 1024u || ntp_port > 0xffffu
        || ntp_port == port)
        return refuse(n, XO_INET_NO_ROUTE);
    n->router = router;
    n->ntp_port = ntp_port;
    n->nonce[0] = nonce[0];
    n->nonce[1] = nonce[1];
    n->timing = 1;
    return XO_INET_PENDING;
}

static void finish(struct xo_inet *n, u32 now_ms, u32 result) {
    n->state = XO_INET_DONE;
    n->result = result;
    n->took_ms = now_ms - n->started_at;
}

static u32 ask(struct xo_inet *n, u32 now_ms, u8 *out, u32 capacity) {
    u8 question[XO_DNS_QUERY_MAX];
    u32 size = xo_dns_query(question, sizeof(question), n->id, n->name);
    ++n->tries;
    n->sent_at = now_ms;
    if (!size) return 0;
    return xo_net_udp(out, capacity, n->mac, n->address, n->port, n->hop_mac, n->server, XO_DNS_PORT, question, size);
}

/* V1.29.0: the time's question, to the name found, port 123, through the router. */
static u32 ask_time(struct xo_inet *n, u32 now_ms, u8 *out, u32 capacity) {
    u8 question[XO_NTP_BYTES];
    for (u32 i = 0; i < XO_NTP_BYTES; ++i) question[i] = 0;
    question[0] = 0x23u;                    /* No leap second known, version 4, a client. */
    for (u32 i = 0; i < 4u; ++i) {
        question[40u + i] = (u8)(n->nonce[0] >> (24u - 8u * i));
        question[44u + i] = (u8)(n->nonce[1] >> (24u - 8u * i));
    }
    n->state = XO_INET_TIMING;
    ++n->tries;
    n->sent_at = now_ms;
    return xo_net_udp(out, capacity, n->mac, n->address, n->ntp_port, n->hop_mac, n->found, XO_NTP_PORT, question,
                      XO_NTP_BYTES);
}

static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }

/* The answer: ours (the nonce given back), from a server (mode 4), version 3 or 4, synchronised (stratum 1
 * to 15, not "alarm"), a time. */
static u32 time_answer(struct xo_inet *n, const u8 *a, u32 bytes) {
    if (bytes < XO_NTP_BYTES) return 0;
    u32 mode = a[0] & 7u, version = (a[0] >> 3) & 7u, leap = a[0] >> 6, stratum = a[1];
    if (mode != 4u || version < 3u || version > 4u || leap == 3u || !stratum || stratum > 15u) return 0;
    if (be32(a + 24) != n->nonce[0] || be32(a + 28) != n->nonce[1] || !be32(a + 40)) return 0;
    n->seconds = be32(a + 40);
    n->fraction = be32(a + 44);
    return 1;
}

/* The page: one connection to the name found, port 80, through the router. */
static u32 connect(struct xo_inet *n, u32 now_ms, u8 *out, u32 capacity) {
    u8 request[XO_TCP_REQUEST_MAX];
    u32 size = xo_http_request(request, sizeof(request), n->name, n->path);
    n->state = XO_INET_CONNECTED;
    xo_tcp_start(&n->tcp, n->mac, n->address, n->hop_mac, n->found, XO_HTTP_PORT, n->tcp_port, n->iss, request, size,
                 now_ms);
    u32 sent = xo_tcp_step(&n->tcp, now_ms, 0, 0, out, capacity);
    if (n->tcp.state == XO_TCP_DONE) finish(n, now_ms, XO_INET_NO_CONNECTION);
    return sent;
}

static u32 to_the_page(struct xo_inet *n, u32 now_ms, u8 *out, u32 capacity) {
    if (n->router == n->hop && n->timing) {    /* Its address is known. */
        n->tries = 0;                           /* The time's own three tries. */
        return ask_time(n, now_ms, out, capacity);
    }
    if (n->router == n->hop) return connect(n, now_ms, out, capacity);
    n->state = XO_INET_FINDING_ROUTER;
    n->tries = 1;
    n->sent_at = now_ms;
    return xo_net_arp_ask(out, capacity, n->mac, n->address, n->router);
}

static void conclude(struct xo_inet *n, u32 now_ms) {
    u32 r = n->tcp.result, read = xo_http_read(n->tcp.data, n->tcp.received, &n->page);
    u32 result = r == XO_TCP_OK ? (read ? XO_INET_PAGE : XO_INET_NOT_HTTP)
               : r == XO_TCP_REFUSED ? XO_INET_REFUSED
               : r == XO_TCP_CUT ? XO_INET_CUT
               : r == XO_TCP_TOO_LONG ? XO_INET_TOO_LONG
               : r == XO_TCP_TOO_SLOW ? XO_INET_TOO_SLOW : XO_INET_NO_CONNECTION;
    xo_tcp_forget(&n->tcp);
    finish(n, now_ms, result);
}

u32 xo_inet_step(struct xo_inet *n, u32 now_ms, const u8 *frame, u32 length, u8 *out, u32 capacity) {
    if (!n || !out || !n->open) return 0;
    u32 s = n->state;
    if (s != XO_INET_FINDING_HOP && s != XO_INET_ASKING && s != XO_INET_FINDING_ROUTER && s != XO_INET_CONNECTED
        && s != XO_INET_TIMING)
        return 0;
    if (s == XO_INET_TIMING) {              /* V1.29.0. */
        if (frame) {
            u32 from = 0, from_port = 0;
            const u8 *payload = 0;
            u32 bytes = xo_net_udp_for(frame, length, n->address, n->ntp_port, &from, &from_port, &payload);
            if (!bytes || from != n->found || from_port != XO_NTP_PORT || !time_answer(n, payload, bytes)) return 0;
            finish(n, now_ms, XO_INET_TIME);
            return 0;
        }
        if (now_ms - n->sent_at < XO_INET_ASK_WAIT_MS) return 0;
        if (XO_INET_TRIES <= n->tries) {        /* Three questions at most. */
            finish(n, now_ms, XO_INET_NO_TIME);
            return 0;
        }
        return ask_time(n, now_ms, out, capacity);
    }
    if (s == XO_INET_CONNECTED) {
        u32 sent = xo_tcp_step(&n->tcp, now_ms, frame, length, out, capacity);
        if (n->tcp.state == XO_TCP_DONE) conclude(n, now_ms);
        return sent;
    }
    if (frame) {
        if (s != XO_INET_ASKING) {
            u32 sender = 0, wanted = s == XO_INET_FINDING_HOP ? n->hop : n->router;
            u8 mac[6];
            if (!xo_net_arp_answer(frame, length, n->mac, n->address, &sender, mac) || sender != wanted) return 0;
            for (u32 i = 0; i < 6u; ++i) n->hop_mac[i] = mac[i];
            n->tries = 0;
            if (s == XO_INET_FINDING_ROUTER) return n->timing ? ask_time(n, now_ms, out, capacity) : connect(n, now_ms, out, capacity);
            n->state = XO_INET_ASKING;
            return ask(n, now_ms, out, capacity);
        }
        u32 from = 0, from_port = 0;
        const u8 *payload = 0;
        u32 bytes = xo_net_udp_for(frame, length, n->address, n->port, &from, &from_port, &payload);
        if (!bytes || from != n->server || from_port != XO_DNS_PORT) return 0;
        u32 address = 0, got = xo_dns_answer(payload, bytes, n->id, n->name, &address);
        if (got == XO_DNS_IGNORED) return 0;
        n->found = address;
        if (got == XO_DNS_FOUND && (n->fetch || n->timing)) {
            n->named_ms = now_ms - n->started_at;
            return to_the_page(n, now_ms, out, capacity);
        }
        finish(n, now_ms, got == XO_DNS_FOUND ? XO_INET_FOUND
                        : got == XO_DNS_NO_SUCH_NAME ? XO_INET_NO_SUCH_NAME
                        : got == XO_DNS_NO_ADDRESS ? XO_INET_NO_ADDRESS : XO_INET_SERVER_FAILED);
        return 0;
    }
    u32 wait = s == XO_INET_ASKING ? XO_INET_ASK_WAIT_MS : XO_INET_HOP_WAIT_MS;
    if (n->tries && now_ms - n->sent_at < wait) return 0;
    if (n->tries >= XO_INET_TRIES) {
        finish(n, now_ms, s == XO_INET_ASKING ? XO_INET_NO_ANSWER : XO_INET_NO_HOP);
        return 0;
    }
    if (s == XO_INET_ASKING) return ask(n, now_ms, out, capacity);
    ++n->tries;
    n->sent_at = now_ms;
    return xo_net_arp_ask(out, capacity, n->mac, n->address, s == XO_INET_FINDING_HOP ? n->hop : n->router);
}

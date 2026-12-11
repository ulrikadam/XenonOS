#include "sock.h"
#include "dns.h"
#include "net.h"
#include "xo_app.h"

/* See include/sock.h. With kernel/inet.c, the only code that sends beyond
 * the home network: for a program, only while the switch is on, only to a
 * public address. Every frame received is untrusted. */

enum { FREE, FINDING, CONNECTING, OPEN, CLOSING, DONE };
#define FIN 0x01u
#define SYN 0x02u
#define RST 0x04u
#define PSH 0x08u
#define ACK 0x10u

#define OPTION_SACK_PERMITTED 4u
#define OPTION_SACK 5u

static void zero(void *p, u32 bytes) {
    volatile u8 *b = (volatile u8 *)p;
    for (u32 i = 0; i < bytes; ++i) b[i] = 0;
}

static void forget(struct xo_sock *s) {
    u8 *rx = s->rx, *tx = s->tx;
    zero(s, sizeof(*s));
    s->rx = rx;
    s->tx = tx;
}

/* Where a connection's next frame goes first: the name server's question to the server itself when it is on
 * the home network, everything else to the router. 0: the router's slot, 1: the name server's. */
static u32 target_of(const struct xo_socks *n, const struct xo_sock *s) {
    if (s->state == FINDING && (n->server & n->mask) == (n->address & n->mask)) return n->server;
    return n->router;
}

static u32 slot_of(const struct xo_socks *n, u32 target) { return target == n->router ? 0u : 1u; }

void xo_socks_init(struct xo_socks *n, u8 *memory) {
    if (!n) return;
    zero(n, sizeof(*n));
    n->memory = memory;
    for (u32 i = 0; memory && i < XO_SOCKS; ++i) {
        n->s[i].rx = memory + i * (XO_SOCK_RING + XO_SOCK_SEND);
        n->s[i].tx = n->s[i].rx + XO_SOCK_RING;
    }
}

static void finish(struct xo_sock *s, u32 why) {
    s->state = DONE;
    s->result = why;
    s->sent = s->fin_out = s->timing = s->ack_due = 0;
    s->ahead_count = s->fin_ahead = s->again = 0;
    s->reopened = 0;                            /* V1.42.0. */
}

/* Ended for the program: what it holds stays, for it to read and let go. */
static void end_all(struct xo_socks *n, u32 why) {
    for (u32 i = 0; i < XO_SOCKS; ++i) {
        struct xo_sock *s = &n->s[i];
        if (s->state == FREE) continue;
        if (!s->owner) forget(s);                       /* Closing: nobody waits for it. */
        else if (s->state != DONE) finish(s, why);
    }
}

void xo_socks_home(struct xo_socks *n) {
    if (n) n->home = 1;
}

/* V1.36.0: an address of the home network: private, not ours, not the network's nor its broadcast. */
static u32 home_address(const struct xo_socks *n, u32 a) {
    u32 top = a >> 24;
    if (xo_dns_public(a) || !top || top == 127u || top >= 224u || a == n->address) return 0;
    if ((a & 0xffff0000u) == 0xa9fe0000u) return 0;            /* 169.254/16: nobody's lease. */
    if ((a & n->mask) == (n->address & n->mask) && ((a & ~n->mask) == 0 || (a | n->mask) == 0xffffffffu)) return 0;
    return 1;
}

void xo_socks_switch(struct xo_socks *n, u32 open) {
    if (!n) return;
    if (!open) end_all(n, XO_NET_CLOSED);
    n->open = open ? 1u : 0u;
}

void xo_socks_route(struct xo_socks *n, const u8 mac[6], u32 address, u32 mask, u32 router, u32 server) {
    if (!n) return;
    u32 same = mac && n->address == address && n->mask == mask && n->router == router && n->server == server;
    for (u32 i = 0; same && i < 6u; ++i) same = n->mac[i] == mac[i];
    if (same) return;
    end_all(n, XO_NET_NO_WAY);
    for (u32 i = 0; i < 6u; ++i) n->mac[i] = mac ? mac[i] : 0;
    n->address = mac ? address : 0;
    n->mask = mask;
    n->router = router;
    n->server = server;
    for (u32 i = 0; i < 2u; ++i) n->known[i] = n->arp_tries[i] = n->arp_noted[i] = 0;
}

/* "a.b.c.d": 1, with the address. */
static u32 dotted(const char *name, u32 *address) {
    u32 value = 0, parts = 0, digits = 0, part = 0;
    for (u32 i = 0;; ++i) {
        char c = name[i];
        if (c >= '0' && c <= '9') {
            part = part * 10u + (u32)(c - '0');
            if (++digits > 3u || part > 255u) return 0;
        } else if (c == '.' || !c) {
            if (!digits || ++parts > 4u) return 0;
            value = (value << 8) | part;
            part = digits = 0;
            if (!c) break;
        } else {
            return 0;
        }
    }
    if (parts != 4u) return 0;
    *address = value;
    return 1;
}

static u32 port_used(const struct xo_socks *n, u32 port) {
    for (u32 i = 0; i < XO_SOCKS; ++i)
        if (n->s[i].state != FREE && (n->s[i].port == port || n->s[i].dns_port == port)) return 1;
    return 0;
}

u32 xo_sock_open(struct xo_socks *n, u32 owner, const char *name, u32 port, const u8 random[16], u32 now_ms) {
    (void)now_ms;
    if (!n || !owner || !name || !random || !n->memory) return 0;
    u32 which = 0;
    while (which < XO_SOCKS && n->s[which].state != FREE) ++which;
    if (which == XO_SOCKS) return 0;
    struct xo_sock *s = &n->s[which];
    forget(s);
    s->owner = owner;
    s->rx_head = s->rx_count = s->tx_count = 0;
    s->rto = XO_SOCK_RTO_MS;
    s->every_other = n->home;                   /* V1.38.0. */
    s->iss = ((u32)random[0] << 24) | ((u32)random[1] << 16) | ((u32)random[2] << 8) | random[3];
    s->dns_id = ((u32)random[4] << 8) | random[5];
    s->port = 49152u + ((((u32)random[6] << 8) | random[7]) & 0x3fffu);         /* 49152 to 65535. */
    s->dns_port = 49152u + ((((u32)random[8] << 8) | random[9]) & 0x3fffu);
    for (u32 k = 0; (port_used(n, s->port) || s->port == s->dns_port) && k < 64u; ++k)
        s->port = 49152u + ((s->port - 49152u + 0x2b1u) & 0x3fffu);
    for (u32 k = 0; (port_used(n, s->dns_port) || s->port == s->dns_port) && k < 64u; ++k)
        s->dns_port = 49152u + ((s->dns_port - 49152u + 0x1e3u) & 0x3fffu);
    s->state = FINDING;                         /* Taken: its ports are now its own. */
    u32 length = 0;
    for (; name[length] && length < XO_SOCK_NAME_MAX; ++length) {
        char c = name[length];
        s->name[length] = (char)(c >= 'A' && c <= 'Z' ? c + 32 : c);
    }
    s->peer_port = port;
    u32 address = 0;
    if (!n->open) finish(s, XO_NET_CLOSED);
    else if (!n->address || !n->router) finish(s, XO_NET_NO_WAY);
    else if (length >= XO_SOCK_NAME_MAX || !port || port > 0xffffu) finish(s, XO_NET_BAD_NAME);
    else if (dotted(s->name, &address)) {
        if (n->home ? !home_address(n, address) : !xo_dns_public(address)) finish(s, XO_NET_NO_ADDRESS);
        else {
            s->peer = address;
            s->state = CONNECTING;
        }
    } else if (n->home || !xo_dns_name_valid(s->name)) {          /* V1.36.0: no names at home. */
        finish(s, XO_NET_BAD_NAME);
    } else if (!n->server) {
        finish(s, XO_NET_NO_WAY);
    }
    return which + 1u;
}

/* V1.41.2: the first wait before a segment is sent again, once the connection is open. At home (the network
 * drive: a few milliseconds away, and it answers every request at once) a quarter of a second, not a whole
 * one: on the console every request lost on the way cost a second (the "PIRE ATTENTE 10xx MS" of each journal,
 * with "1 RENVOYES" beside it). Sent again for nothing, a segment is only dropped by the other side. */
static u32 first_rto(const struct xo_sock *s) { return s->every_other ? XO_SOCK_HOME_RTO_MS : XO_SOCK_RTO_MS; }

static struct xo_sock *mine(struct xo_socks *n, u32 owner, u32 which) {
    if (!n || !owner || !which || which > XO_SOCKS) return 0;
    struct xo_sock *s = &n->s[which - 1u];
    return s->state != FREE && s->owner == owner ? s : 0;
}

u32 xo_sock_state(const struct xo_socks *n, u32 owner, u32 which) {
    const struct xo_sock *s = mine((struct xo_socks *)n, owner, which);
    if (!s) return XO_NET_NONE;
    switch (s->state) {
    case FINDING: return XO_NET_FINDING;
    case CONNECTING: return XO_NET_CONNECTING;
    case OPEN: return s->peer_fin ? XO_NET_ENDED : XO_NET_OPEN;
    default: return s->result;
    }
}

u32 xo_sock_send(struct xo_socks *n, u32 owner, u32 which, const u8 *data, u32 bytes) {
    struct xo_sock *s = mine(n, owner, which);
    if (!s || !data || s->state != OPEN || s->fin_wanted) return 0;
    u32 room = XO_SOCK_SEND - s->tx_count;
    if (bytes > room) bytes = room;
    for (u32 i = 0; i < bytes; ++i) s->tx[s->tx_count + i] = data[i];
    s->tx_count += bytes;
    return bytes;
}

static u32 room_of(const struct xo_sock *s) {
    u32 room = XO_SOCK_RING - s->rx_count;
    return room > 0xffffu ? 0xffffu : room;
}

u32 xo_sock_receive(struct xo_socks *n, u32 owner, u32 which, u8 *out, u32 capacity) {
    struct xo_sock *s = mine(n, owner, which);
    if (!s || !out) return 0;
    u32 bytes = capacity < s->rx_count ? capacity : s->rx_count;
    for (u32 i = 0; i < bytes; ++i) out[i] = s->rx[(s->rx_head + i) % XO_SOCK_RING];
    s->rx_head = (s->rx_head + bytes) % XO_SOCK_RING;
    s->rx_count -= bytes;
    /* The window opened again after it was nearly shut: said at once. V1.42.0: and said again should nothing
     * come (emit): that acknowledgement carries nothing the other side would ask for again, so that lost on the
     * way it left both sides waiting for each other. */
    if (bytes && s->state == OPEN && s->window_said < 2u * XO_SOCK_SEGMENT && room_of(s) >= 4u * XO_SOCK_SEGMENT) {
        s->ack_due = 1;
        s->reopened = XO_SOCK_REOPEN_SAYS;
        s->reopened_seen = 0;
    }
    return bytes;
}

void xo_sock_close(struct xo_socks *n, u32 owner, u32 which, u32 now_ms) {
    struct xo_sock *s = mine(n, owner, which);
    if (!s) return;
    s->owner = 0;
    s->ahead_count = s->fin_ahead = s->again = 0;       /* What came ahead is for nobody now. */
    if (s->state == OPEN && s->peer_fin && !s->rx_count) {
        s->fin_wanted = 1;                      /* Gently: what is left goes, then our end. */
        s->state = CLOSING;
        s->closing_at = now_ms;
    } else if (s->state == OPEN) {
        s->rst_due = 1;                         /* In the middle: reset, then forgotten. */
        s->state = CLOSING;
        s->closing_at = now_ms;
    } else {
        forget(s);
    }
}

void xo_sock_close_all(struct xo_socks *n, u32 owner) {
    for (u32 i = 0; n && owner && i < XO_SOCKS; ++i) {
        struct xo_sock *s = &n->s[i];
        if (s->state == FREE || s->owner != owner) continue;
        s->owner = 0;
        s->ahead_count = s->fin_ahead = s->again = 0;
        if (s->state == OPEN) {
            s->rst_due = 1;
            s->state = CLOSING;
        } else {
            forget(s);
        }
    }
}

void xo_socks_take_stats(struct xo_socks *n, struct xo_socks_stats *out) {
    if (!out) return;
    out->ahead = out->again = out->resent = out->full = out->shut = out->probes = out->said_again = 0;
    out->sacked = 0;
    for (u32 i = 0; n && i < XO_SOCKS; ++i) {
        struct xo_sock *s = &n->s[i];
        out->ahead += s->seen_ahead;
        out->again += s->seen_again;
        out->resent += s->resent;
        out->full += s->ring_full;
        out->shut += s->window_shut;
        out->probes += s->probes;               /* V1.42.0. */
        out->said_again += s->said_again;
        out->sacked += s->sacked;               /* V1.44.0. */
        s->seen_ahead = s->seen_again = s->resent = s->ring_full = s->window_shut = s->probes = s->said_again = 0;
        s->sacked = 0;
    }
}

u32 xo_sock_view(const struct xo_socks *n, u32 owner, u32 which, u32 now_ms, struct xo_sock_view *out) {
    if (!out) return 0;
    zero(out, sizeof(*out));
    const struct xo_sock *s = mine((struct xo_socks *)n, owner, which);
    if (!s) return 0;
    out->state = s->state;
    out->unread = s->rx_count;
    out->room_said = s->window_said;
    out->peer_window = s->peer_window;
    out->unacked = s->sent;
    out->waiting = s->tx_count - s->sent;
    out->ahead = s->ahead_count;
    out->owed = s->ack_owed;
    out->rto = s->rto;
    out->tries = s->tries;
    out->quiet_ms = s->heard_at ? now_ms - s->heard_at : 0xffffffffu;
    return 1;
}

u32 xo_socks_busy(const struct xo_socks *n) {
    for (u32 i = 0; n && i < XO_SOCKS; ++i)
        if (n->s[i].state != FREE) return 1;
    return 0;
}

/* ---- frames received ---- */

/* ---- V1.23.7: what came ahead of its turn ----
 * A segment that followed a lost one was thrown away, and came again with all that followed it (the
 * review of 7 December 2026). It is now kept where it will be read: in the ring, past what is still
 * missing, never over what the program has not read yet. `ahead` says which stretches are there; when
 * the missing segment comes, they follow it at once. All of it is the other side's word, untrusted:
 * every place is counted from what is expected and held under the room the ring has left. */
static void keep_ahead(struct xo_sock *s, u32 seq, const u8 *data, u32 length) {
    u32 room = XO_SOCK_RING - s->rx_count, first = seq - s->rcv;
    if (first >= room) return;                  /* Behind us, or past what the ring can hold. */
    if (length > room - first) length = room - first;
    u32 last = first + length, from = first, kept = 0;
    for (u32 i = 0; i < s->ahead_count; ++i) {  /* The stretches it touches become one with it. */
        u32 a = s->ahead[i][0] - s->rcv, b = s->ahead[i][1] - s->rcv;
        if (a <= last && first <= b) {
            if (a < first) first = a;
            if (b > last) last = b;
        } else {
            s->ahead[kept][0] = s->ahead[i][0];
            s->ahead[kept][1] = s->ahead[i][1];
            ++kept;
        }
    }
    if (kept == XO_SOCK_AHEAD) return;          /* No place to note it (none was touched): it comes again. */
    for (u32 i = 0; i < length; ++i) s->rx[(s->rx_head + s->rx_count + from + i) % XO_SOCK_RING] = data[i];
    s->ahead[kept][0] = s->rcv + first;
    s->ahead[kept][1] = s->rcv + last;
    s->ahead_count = kept + 1u;
}

/* What is expected has moved: the stretches it reached are the program's to read. */
static void join_ahead(struct xo_sock *s) {
    for (u32 i = 0; i < s->ahead_count;) {
        u32 first = s->ahead[i][0] - s->rcv, last = s->ahead[i][1] - s->rcv;
        if (first && first < 0x80000000u) {     /* Something is still missing before it. */
            ++i;
            continue;
        }
        if (last < 0x80000000u) {               /* What it holds past what we had. */
            s->rx_count += last;
            s->rcv += last;
        }
        --s->ahead_count;
        for (u32 k = i; k < s->ahead_count; ++k) {      /* V1.44.0: the others keep their order, the newest */
            s->ahead[k][0] = s->ahead[k + 1u][0];       /* last: the acknowledgements name it first. */
            s->ahead[k][1] = s->ahead[k + 1u][1];
        }
        i = 0;                                  /* Another one may touch now. */
    }
}

static void peer_ended(struct xo_sock *s) {
    s->rcv += 1u;
    s->peer_fin = 1;
    s->ack_due = 1;
    s->ahead_count = s->fin_ahead = s->again = 0;       /* Nothing comes after its end. */
}

static void take_data(struct xo_sock *s, const struct xo_net_segment *g) {
    u32 length = g->length, seq = g->seq;
    const u8 *data = g->data;
    /* V1.42.0: an empty segment that is not inside what we take (RFC 9293, 3.10.7.4: from what we expect, for
     * as much as our window): the other side's probe of a window it believes shut (Linux: the byte before the
     * next one, no data), or its keep-alive. Answered with what we expect and the room we have, as every
     * segment that is not acceptable must be. Until now it got no answer: once our word that the window had
     * opened again was lost, the other side asked, and asked again, and never heard (the review of 10 December
     * 2026: the network drive's connection let go after 2 s, something heard a moment before). */
    if (!length && !(g->flags & FIN) && seq != s->rcv && seq - s->rcv >= room_of(s)) {
        s->ack_due = 1;
        ++s->probes;
        return;
    }
    if (length) s->reopened = 0;                /* It sends: it knows our window. */
    if ((length || (g->flags & FIN)) && seq != s->rcv) {   /* Had already, or out of order (its end too):
                                                             * what we expect, said again. */
        s->ack_due = 1;
        u32 first = seq - s->rcv, room = XO_SOCK_RING - s->rx_count;
        if (length && first >= 0x80000000u) ++s->seen_again;       /* V1.40.0: counted. */
        else if (length) ++s->seen_ahead;
        if (s->state != OPEN || s->peer_fin || first >= 0x80000000u) return;       /* Had already. */
        if (length) {
            keep_ahead(s, seq, data, length);
            if (s->again < XO_SOCK_AGAIN) ++s->again;
        }
        if ((g->flags & FIN) && first < room && length <= room - first) {
            s->fin_ahead = 1;                   /* Its end, ahead too: remembered, not taken yet. */
            s->fin_at = seq + length;
        }
        return;
    }
    u32 free_room = XO_SOCK_RING - s->rx_count, take = length < free_room ? length : free_room;
    if (s->state == CLOSING) take = length;     /* Let go: taken and dropped. */
    for (u32 i = 0; s->state != CLOSING && i < take; ++i)
        s->rx[(s->rx_head + s->rx_count + i) % XO_SOCK_RING] = data[i];
    if (s->state != CLOSING) s->rx_count += take;
    if (take < length && s->state != CLOSING) ++s->ring_full;      /* V1.40.0: no room for all of it. */
    s->rcv += take;
    /* V1.38.0: at home, every other one (a message's end at once). */
    if (length && s->every_other && !(g->flags & PSH) && !s->ack_owed && take == length) s->ack_owed = 1;
    else if (length) s->ack_due = 1;
    if ((g->flags & FIN) && take == length && !s->peer_fin) {
        peer_ended(s);
        return;
    }
    if (!take || s->peer_fin) return;
    join_ahead(s);
    s->again = 0;                               /* What was missing came. */
    if (s->fin_ahead && s->fin_at - s->rcv >= 0x80000000u) s->fin_ahead = 0;       /* It said more after "its end". */
    if (s->fin_ahead && s->fin_at == s->rcv) peer_ended(s);
}

static void take_ack(struct xo_sock *s, const struct xo_net_segment *g, u32 now_ms) {
    if (!(g->flags & ACK)) return;
    u32 flight = s->sent + s->fin_out, acked = g->ack - s->una;
    if (acked > flight) return;                 /* Not ours to acknowledge. */
    s->peer_window = g->window;
    if (!acked) return;
    u32 data = acked < s->sent ? acked : s->sent;
    for (u32 i = data; i < s->tx_count; ++i) s->tx[i - data] = s->tx[i];
    s->tx_count -= data;
    s->sent -= data;
    s->una += data;
    if (acked > data) {                         /* Our end too. */
        s->fin_out = 0;
        s->fin_acked = 1;
        s->una += 1u;
    }
    s->tries = 0;
    s->rto = first_rto(s);
    s->timing = s->sent + s->fin_out ? 1u : 0u;
    s->sent_at = now_ms;
}

static void take_segment(struct xo_sock *s, const struct xo_net_segment *g, u32 now_ms) {
    s->heard_at = now_ms;                       /* V1.40.1. */
    if (s->state == CONNECTING) {
        if ((g->flags & ACK) && g->ack != s->iss + 1u) return;
        if (g->flags & RST) {
            if (g->flags & ACK) finish(s, XO_NET_REFUSED);
            return;
        }
        if ((g->flags & (SYN | ACK)) != (SYN | ACK)) return;
        s->rcv = g->seq + 1u;
        s->una = s->iss + 1u;
        s->peer_window = g->window;
        /* V1.44.0: it permits selective acknowledgements too: the stretches held past a gap will be named. */
        s->sack = xo_net_tcp_option(g->options, g->options_bytes, OPTION_SACK_PERMITTED, 0, 0);
        s->sent = s->fin_out = 0;
        s->state = OPEN;
        s->ack_due = 1;
        s->tries = 0;
        s->rto = first_rto(s);
        s->timing = 0;
        return;
    }
    if (g->flags & RST) {                       /* Only exactly where we are (RFC 5961): no blind reset. */
        if (g->seq != s->rcv) return;
        if (s->state == CLOSING) forget(s);
        else finish(s, XO_NET_CUT);
        return;
    }
    if (g->flags & SYN) {                       /* Its opening again: our acknowledgement was lost. */
        s->ack_due = 1;
        return;
    }
    take_ack(s, g, now_ms);
    take_data(s, g);
}

static void take_frame(struct xo_socks *n, const u8 *frame, u32 length, u32 now_ms) {
    u32 sender = 0;
    u8 sender_mac[6];
    if (xo_net_arp_answer(frame, length, n->mac, n->address, &sender, sender_mac)) {
        /* Only from those we asked, once asked: nobody else's word changes where our frames go. */
        for (u32 t = 0; t < 2u; ++t) {
            u8 *mac = t ? n->server_mac : n->router_mac;
            if (sender != (t ? n->server : n->router) || slot_of(n, sender) != t || !n->arp_noted[t] || n->known[t])
                continue;
            for (u32 i = 0; i < 6u; ++i) mac[i] = sender_mac[i];
            n->known[t] = 1;
        }
        return;
    }
    for (u32 i = 0; i < XO_SOCKS; ++i) {
        struct xo_sock *s = &n->s[i];
        if (s->state == FINDING && s->noted) {
            u32 from = 0, from_port = 0, address = 0;
            const u8 *payload = 0;
            u32 bytes = xo_net_udp_for(frame, length, n->address, s->dns_port, &from, &from_port, &payload);
            if (!bytes || from != n->server || from_port != XO_DNS_PORT) continue;
            u32 said = xo_dns_answer(payload, bytes, s->dns_id, s->name, &address);
            if (said == XO_DNS_IGNORED) continue;
            if (said == XO_DNS_FOUND) {
                s->peer = address;
                s->state = CONNECTING;
                s->tries = s->noted = 0;
                s->rto = XO_SOCK_RTO_MS;
            } else {
                finish(s, said == XO_DNS_NO_SUCH_NAME ? XO_NET_NO_SUCH_NAME
                          : said == XO_DNS_NO_ADDRESS ? XO_NET_NO_ADDRESS : XO_NET_NAME_FAILED);
            }
            return;
        }
        if (s->state == CONNECTING || s->state == OPEN || s->state == CLOSING) {
            struct xo_net_segment g;
            if (!xo_net_tcp_for(frame, length, n->address, s->port, &g)) continue;
            if (g.from != s->peer || g.from_port != s->peer_port) continue;
            take_segment(s, &g, now_ms);
            return;
        }
    }
}

/* ---- frames sent ---- */

/* V1.44.0: a segment's options. An opening: our largest segment (1460) and "SACK permitted". Any other one
 * that acknowledges, once the other side permitted it and while stretches are held past a gap: where each
 * begins and the number after its last byte, the one that last changed first (RFC 2018), four at most (all
 * that are ever kept); two bytes of padding first, as every stack writes it. Their length, a whole number of
 * words. */
static u32 options_of(struct xo_sock *s, u32 flags, u8 *o) {
    if (flags & SYN) {
        static const u8 opening[8] = {2, 4, 0x05, 0xb4, 1, 1, OPTION_SACK_PERMITTED, 2};
        for (u32 i = 0; i < 8u; ++i) o[i] = opening[i];
        return 8;
    }
    if (!(flags & ACK) || (flags & RST) || !s->sack || !s->ahead_count) return 0;
    u32 blocks = s->ahead_count < 4u ? s->ahead_count : 4u, n = 0;
    o[n++] = 1;
    o[n++] = 1;
    o[n++] = OPTION_SACK;
    o[n++] = (u8)(2u + 8u * blocks);
    for (u32 k = 0; k < blocks; ++k)
        for (u32 edge = 0; edge < 2u; ++edge) {
            u32 number = s->ahead[s->ahead_count - 1u - k][edge];
            o[n++] = (u8)(number >> 24);
            o[n++] = (u8)(number >> 16);
            o[n++] = (u8)(number >> 8);
            o[n++] = (u8)number;
        }
    ++s->sacked;
    return n;
}

static u32 segment(struct xo_socks *n, struct xo_sock *s, u8 *out, u32 capacity, u32 seq, u32 flags,
                   const u8 *data, u32 length) {
    u8 options[40];
    u32 options_bytes = options_of(s, flags, options);
    s->window_said = room_of(s);
    if (s->window_said < XO_SOCK_SEGMENT) ++s->window_shut;      /* V1.40.0: counted. */
    s->ack_due = 0;
    s->ack_owed = s->ack_owed_seen = 0;         /* V1.38.0: every segment carries it. */
    return xo_net_tcp_with(out, capacity, n->mac, n->address, s->port, n->router_mac, s->peer, s->peer_port, seq,
                           flags & ACK ? s->rcv : 0, flags, s->window_said, options, options_bytes, data, length);
}

/* The hardware address of `target` (the router, or the name server on the home network): asked for, once
 * a second, three times; then every connection that waits for it ends. */
static const u8 *hop(struct xo_socks *n, u32 target, u32 now_ms, u8 *out, u32 capacity, u32 *sent) {
    u32 t = slot_of(n, target);
    if (n->known[t]) return t ? n->server_mac : n->router_mac;
    if (n->arp_noted[t] && now_ms - n->arp_at[t] < XO_SOCK_ARP_WAIT_MS) return 0;
    if (n->arp_tries[t] >= XO_SOCK_ARP_TRIES) {         /* Nobody answers: those who wait for it end. */
        for (u32 i = 0; i < XO_SOCKS; ++i) {
            struct xo_sock *s = &n->s[i];
            if ((s->state == FINDING || s->state == CONNECTING) && slot_of(n, target_of(n, s)) == t)
                finish(s, XO_NET_NO_WAY);
        }
        n->arp_tries[t] = n->arp_noted[t] = 0;
        return 0;
    }
    ++n->arp_tries[t];
    n->arp_noted[t] = 1;
    n->arp_at[t] = now_ms;
    *sent = xo_net_arp_ask(out, capacity, n->mac, n->address, target);
    return 0;
}

static u32 emit(struct xo_socks *n, struct xo_sock *s, u32 now_ms, u8 *out, u32 capacity) {
    u32 sent = 0;
    if (s->state == FINDING) {
        const u8 *mac = hop(n, target_of(n, s), now_ms, out, capacity, &sent);
        if (!mac) return sent;
        if (s->noted && now_ms - s->sent_at < XO_SOCK_DNS_WAIT_MS) return 0;
        if (s->tries >= XO_SOCK_DNS_TRIES) {
            finish(s, XO_NET_NAME_FAILED);
            return 0;
        }
        u8 question[XO_DNS_NAME_QUERY_MAX];
        u32 bytes = xo_dns_query_name(question, sizeof(question), s->dns_id, s->name);
        if (!bytes) {
            finish(s, XO_NET_BAD_NAME);
            return 0;
        }
        ++s->tries;
        s->noted = 1;
        s->sent_at = now_ms;
        return xo_net_udp(out, capacity, n->mac, n->address, s->dns_port, mac, n->server, XO_DNS_PORT, question,
                          bytes);
    }
    if (s->state == CONNECTING) {
        if (!hop(n, n->router, now_ms, out, capacity, &sent)) return sent;
        if (s->noted && now_ms - s->sent_at < s->rto) return 0;
        if (s->tries >= XO_SOCK_SYN_TRIES) {
            finish(s, XO_NET_NO_ANSWER);
            return 0;
        }
        if (s->noted) s->rto = s->rto * 2u > XO_SOCK_RTO_MOST_MS ? XO_SOCK_RTO_MOST_MS : s->rto * 2u;
        ++s->tries;
        s->noted = 1;
        s->sent_at = now_ms;
        return segment(n, s, out, capacity, s->iss, SYN, 0, 0);
    }
    if (s->state != OPEN && s->state != CLOSING) return 0;
    if (s->rst_due) {                           /* Let go in the middle: one reset, then forgotten. */
        u32 bytes = segment(n, s, out, capacity, s->una + s->sent + s->fin_out, RST | ACK, 0, 0);
        forget(s);
        return bytes;
    }
    if (s->state == CLOSING && (now_ms - s->closing_at >= XO_SOCK_CLOSE_MS || (s->fin_acked && s->peer_fin))) {
        forget(s);
        return 0;
    }
    /* Nothing acknowledged in time: sent again from the first byte not acknowledged. */
    if (s->timing && s->sent + s->fin_out && now_ms - s->sent_at >= s->rto) {
        if (++s->tries > XO_SOCK_TRIES) {
            u32 bytes = segment(n, s, out, capacity, s->una + s->sent + s->fin_out, RST | ACK, 0, 0);
            if (s->state == CLOSING) forget(s);
            else finish(s, XO_NET_CUT);
            return bytes;
        }
        s->sent = s->fin_out = 0;
        ++s->resent;                            /* V1.40.0: counted. */
        s->rto = s->rto * 2u > XO_SOCK_RTO_MOST_MS ? XO_SOCK_RTO_MOST_MS : s->rto * 2u;
        s->timing = 0;
    }
    u32 waiting = s->tx_count - s->sent;
    u32 window = s->peer_window > s->sent ? s->peer_window - s->sent : 0;
    if (waiting && !window && !s->sent && (!s->probe_noted || now_ms - s->probe_at >= s->rto)) {
        window = 1;                             /* A shut window: one byte now and then, to hear it open. */
        s->probe_noted = 1;
        s->probe_at = now_ms;
    }
    if (waiting && window && !s->fin_out) {
        u32 bytes = waiting < window ? waiting : window;
        if (bytes > XO_SOCK_SEGMENT) bytes = XO_SOCK_SEGMENT;
        u32 length = segment(n, s, out, capacity, s->una + s->sent, ACK | PSH, s->tx + s->sent, bytes);
        if (!length) return 0;
        if (!s->timing) {
            s->timing = 1;
            s->sent_at = now_ms;
        }
        s->sent += bytes;
        return length;
    }
    if (s->fin_wanted && !s->fin_out && !s->fin_acked && s->sent == s->tx_count) {
        u32 length = segment(n, s, out, capacity, s->una + s->sent, FIN | ACK, 0, 0);
        s->fin_out = 1;
        if (!s->timing) {
            s->timing = 1;
            s->sent_at = now_ms;
        }
        return length;
    }
    if (s->ack_owed && !s->ack_due) {           /* V1.38.0: one owed, sent a little later at most. */
        if (!s->ack_owed_seen) {
            s->ack_owed_seen = 1;
            s->ack_owed_at = now_ms;
        } else if (now_ms - s->ack_owed_at >= XO_SOCK_ACK_OWED_MS) {      /* V1.39.0: 10 ms, not 2. */
            s->ack_due = 1;
        }
    }
    /* V1.42.0: the window said open again after it was shut, and no data since: said again, twice at most
     * (fewer than the three alike that would make the other side send a segment again). */
    if (s->reopened && !s->reopened_seen && s->window_said >= 2u * XO_SOCK_SEGMENT) {
        s->reopened_seen = 1;                   /* Its first saying left just before. */
        s->reopened_at = now_ms;
    }
    if (s->reopened && s->reopened_seen && s->state == OPEN && !s->peer_fin && !s->ack_due
        && now_ms - s->reopened_at >= XO_SOCK_REOPEN_MS) {
        --s->reopened;
        s->reopened_at = now_ms;
        s->ack_due = 1;
        ++s->said_again;
    }
    if (s->ack_due || s->again) {               /* V1.23.7: once for each segment that came ahead, three at most. */
        if (s->again) --s->again;
        return segment(n, s, out, capacity, s->una + s->sent + s->fin_out, ACK, 0, 0);
    }
    return 0;
}

u32 xo_socks_step(struct xo_socks *n, u32 now_ms, const u8 *frame, u32 length, u8 *out, u32 capacity) {
    if (!n || !n->memory) return 0;
    if (frame) {
        if (length >= 14u && n->address) take_frame(n, frame, length, now_ms);
        return 0;
    }
    if (!out || !n->open || !n->address) return 0;
    /* One connection after the other, the next one first next time: none waits behind a long sending. */
    for (u32 k = 0; k < XO_SOCKS; ++k) {
        u32 i = (n->next + k) % XO_SOCKS;
        u32 bytes = emit(n, &n->s[i], now_ms, out, capacity);
        if (bytes) {
            n->next = (i + 1u) % XO_SOCKS;
            return bytes;
        }
    }
    return 0;
}

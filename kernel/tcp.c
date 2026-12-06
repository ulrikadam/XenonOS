#include "tcp.h"
#include "net.h"

/* See include/tcp.h. Segments are untrusted: only those from the peer's
 * address and port to ours, with a right checksum, are looked at; data is
 * taken only in order, everything else is answered with our place. */
#define FIN 0x01u
#define SYN 0x02u
#define RST 0x04u
#define PSH 0x08u
#define ACK 0x10u

void xo_tcp_forget(struct xo_tcp *t) {
    if (!t) return;
    volatile u8 *p = (volatile u8 *)t;
    for (u32 i = 0; i < sizeof(*t); ++i) p[i] = 0;
}

/* a comes after b, sequence numbers turning over. */
static u32 after(u32 a, u32 b) { return a != b && !((a - b) & 0x80000000u); }

static u32 window(const struct xo_tcp *t) {
    u32 room = XO_TCP_KEEP - t->received;
    return room > 0xffffu ? 0xffffu : room;
}

static u32 segment(struct xo_tcp *t, u8 *out, u32 capacity, u32 seq, u32 flags, const u8 *data, u32 length) {
    return xo_net_tcp(out, capacity, t->mac, t->address, t->port, t->hop_mac, t->peer, t->peer_port, seq,
                      (flags & ACK) ? t->rcv : 0, flags, window(t), data, length);
}

static u32 finish(struct xo_tcp *t, u32 result) {
    t->state = XO_TCP_DONE;
    t->result = result;
    return 0;
}

void xo_tcp_start(struct xo_tcp *t, const u8 mac[6], u32 address, const u8 hop_mac[6], u32 peer, u32 peer_port,
                  u32 port, u32 iss, const u8 *request, u32 request_bytes, u32 now_ms) {
    if (!t) return;
    xo_tcp_forget(t);
    if (!mac || !hop_mac || !request || !request_bytes || request_bytes > XO_TCP_REQUEST_MAX) {
        finish(t, XO_TCP_NO_ANSWER);
        return;
    }
    for (u32 i = 0; i < 6u; ++i) {
        t->mac[i] = mac[i];
        t->hop_mac[i] = hop_mac[i];
    }
    for (u32 i = 0; i < request_bytes; ++i) t->request[i] = request[i];
    t->request_bytes = request_bytes;
    t->address = address;
    t->peer = peer;
    t->peer_port = peer_port;
    t->port = port;
    t->iss = t->una = t->nxt = iss;
    t->started_at = now_ms;
    t->state = XO_TCP_SYN_SENT;
}

u32 xo_tcp_step(struct xo_tcp *t, u32 now_ms, const u8 *frame, u32 length, u8 *out, u32 capacity) {
    if (!t || !out || t->state == XO_TCP_IDLE || t->state == XO_TCP_DONE) return 0;
    if (now_ms - t->started_at >= XO_TCP_LIMIT_MS) {        /* Too long: cut, the other side told. */
        u32 opened = t->state != XO_TCP_SYN_SENT;
        finish(t, t->peer_closed ? XO_TCP_OK : XO_TCP_TOO_SLOW);
        return opened ? segment(t, out, capacity, t->nxt, RST, 0, 0) : 0;
    }
    if (frame) {
        struct xo_net_segment s;
        if (!xo_net_tcp_for(frame, length, t->address, t->port, &s) || s.from != t->peer
            || s.from_port != t->peer_port)
            return 0;
        if (t->state == XO_TCP_SYN_SENT) {
            if ((s.flags & ACK) && s.ack != t->iss + 1u) return 0;     /* Not about our opening. */
            if (s.flags & RST) return (s.flags & ACK) ? finish(t, XO_TCP_REFUSED) : 0;
            if ((s.flags & (SYN | ACK)) != (SYN | ACK)) return 0;      /* Never opened towards us. */
            t->rcv = s.seq + 1u;
            t->una = t->iss + 1u;
            t->nxt = t->una + t->request_bytes;
            t->state = XO_TCP_ESTABLISHED;
            t->tries = 1;
            t->sent_at = now_ms;
            return segment(t, out, capacity, t->una, ACK | PSH, t->request, t->request_bytes);
        }
        if (s.flags & RST) {                    /* Taken only at our very place (RFC 5961). */
            if (s.seq == t->rcv) finish(t, t->peer_closed ? XO_TCP_OK : XO_TCP_CUT);
            return 0;
        }
        if ((s.flags & SYN) || !(s.flags & ACK)) return 0;
        if (after(s.ack, t->una) && !after(s.ack, t->nxt)) t->una = s.ack;
        if (t->state == XO_TCP_CLOSING) {
            if (t->una == t->nxt) finish(t, XO_TCP_OK);         /* Our end acknowledged. */
            return 0;
        }
        u32 fin = s.flags & FIN;
        if (!s.length && !fin) return 0;                        /* A bare acknowledgement. */
        if (s.seq != t->rcv) return segment(t, out, capacity, t->nxt, ACK, 0, 0);     /* Not the next: our place. */
        if (s.length > XO_TCP_KEEP - t->received) {             /* More than we keep: cut. */
            finish(t, XO_TCP_TOO_LONG);
            return segment(t, out, capacity, t->nxt, RST, 0, 0);
        }
        for (u32 i = 0; i < s.length; ++i) t->data[t->received + i] = s.data[i];
        t->received += s.length;
        t->rcv += s.length;
        if (!fin) return segment(t, out, capacity, t->nxt, ACK, 0, 0);
        t->rcv += 1u;                                           /* Their end, then ours. */
        t->peer_closed = 1;
        t->nxt += 1u;
        t->state = XO_TCP_CLOSING;
        t->tries = 1;
        t->sent_at = now_ms;
        return segment(t, out, capacity, t->nxt - 1u, FIN | ACK, 0, 0);
    }
    /* The clock: what is not acknowledged is sent again, three times. */
    if (t->tries && now_ms - t->sent_at < XO_TCP_RETRY_MS) return 0;
    if (t->state == XO_TCP_SYN_SENT) {
        if (t->tries >= XO_TCP_TRIES) return finish(t, XO_TCP_NO_ANSWER);
        ++t->tries;
        t->sent_at = now_ms;
        return segment(t, out, capacity, t->iss, SYN, 0, 0);
    }
    if (t->state == XO_TCP_CLOSING) {
        if (t->tries >= XO_TCP_TRIES) return finish(t, XO_TCP_OK);     /* The answer is whole anyway. */
        ++t->tries;
        t->sent_at = now_ms;
        return segment(t, out, capacity, t->nxt - 1u, FIN | ACK, 0, 0);
    }
    if (t->una == t->nxt) return 0;                             /* Waiting for the answer. */
    if (t->tries >= XO_TCP_TRIES) {
        finish(t, XO_TCP_NO_ANSWER);
        return segment(t, out, capacity, t->nxt, RST, 0, 0);
    }
    ++t->tries;
    t->sent_at = now_ms;
    u32 from = t->una - (t->iss + 1u);
    return segment(t, out, capacity, t->una, ACK | PSH, t->request + from, t->nxt - t->una);
}

#include "net.h"

/* Ethernet II, ARP (RFC 826), IPv4 (RFC 791), ICMP echo (RFC 792) and UDP
 * (RFC 768), reduced to what one cable between the console and a PC needs.
 */
static u8 own_mac[6];
/* Who answers ARP and ping: the wired side by default, or the identity
 * given to xo_net_answer for the time of one call. */
static const u8 *me_mac = own_mac;
static u32 me_address = XO_NET_ADDRESS;
/* The cable's own: fixed, or given by the home router (M101). */
static u32 wired_address = XO_NET_ADDRESS, wired_broadcast = 0xa9feffffu;

static u32 be16(const u8 *p) { return ((u32)p[0] << 8) | p[1]; }
static u32 be32(const u8 *p) { return (be16(p) << 16) | be16(p + 2); }

static void put16(u8 *p, u32 v) {
    p[0] = (u8)(v >> 8);
    p[1] = (u8)v;
}

static void put32(u8 *p, u32 v) {
    put16(p, v >> 16);
    put16(p + 2, v);
}

static void copy(u8 *to, const u8 *from, u32 count) {
    for (u32 i = 0; i < count; ++i) to[i] = from[i];
}

/* Internet checksum over `count` bytes, added to `sum`; not yet folded. */
static u32 add(u32 sum, const u8 *data, u32 count) {
    for (u32 i = 0; i + 1u < count; i += 2u) sum += be16(data + i);
    if (count & 1u) sum += (u32)data[count - 1u] << 8;
    return sum;
}

static u32 fold(u32 sum) {
    while (sum >> 16) sum = (sum & 0xffffu) + (sum >> 16);
    return (~sum) & 0xffffu;
}

void xo_net_configure(const u8 mac[6]) {
    copy(own_mac, mac, 6);
}

static u32 arp(const u8 *f, u32 length, u8 *reply, u32 capacity) {
    const u8 *a = f + 14;
    if (length < 42u || capacity < 42u) return 0;
    /* Ethernet/IPv4 request for our address; anything else is ignored. */
    if (be16(a) != 1u || be16(a + 2) != 0x0800u || a[4] != 6u || a[5] != 4u || be16(a + 6) != 1u)
        return 0;
    if (be32(a + 24) != me_address) return 0;
    copy(reply, a + 8, 6);                  /* To the asker. */
    copy(reply + 6, me_mac, 6);
    put16(reply + 12, 0x0806);
    u8 *r = reply + 14;
    put16(r, 1);
    put16(r + 2, 0x0800);
    r[4] = 6;
    r[5] = 4;
    put16(r + 6, 2);                        /* Reply. */
    copy(r + 8, me_mac, 6);
    put32(r + 14, me_address);
    copy(r + 18, a + 8, 6);
    copy(r + 24, a + 14, 4);
    return 42;
}

static void ip_header(u8 *ip, u32 total, u32 protocol, u32 source, u32 destination) {
    ip[0] = 0x45;
    ip[1] = 0;
    put16(ip + 2, total);
    put16(ip + 4, 0);
    put16(ip + 6, 0x4000);                  /* Do not fragment. */
    ip[8] = 64;
    ip[9] = (u8)protocol;
    put16(ip + 10, 0);
    put32(ip + 12, source);
    put32(ip + 16, destination);
    put16(ip + 10, fold(add(0, ip, 20)));
}

u32 xo_net_input(const u8 *f, u32 length, u8 *reply, u32 capacity, struct xo_net_command *command) {
    if (command) command->length = 0;
    if (!f || !reply || length < 14u || length > XO_NET_FRAME_MAX + 4u) return 0;
    u32 kind = be16(f + 12);
    if (kind == 0x0806u) return arp(f, length, reply, capacity);
    if (kind != 0x0800u || length < 34u) return 0;

    const u8 *ip = f + 14;
    u32 header = (ip[0] & 15u) * 4u, total = be16(ip + 2);
    if ((ip[0] >> 4) != 4u || header < 20u || total < header || total > length - 14u) return 0;
    if (fold(add(0, ip, header)) != 0u) return 0;           /* Damaged header. */
    if (be16(ip + 6) & 0x3fffu) return 0;                   /* Fragments are not handled. */
    u32 source = be32(ip + 12), destination = be32(ip + 16);
    u32 for_us = destination == me_address;
    u32 broadcast = destination == 0xffffffffu || destination == 0xa9feffffu || destination == wired_broadcast;
    if (!for_us && !broadcast) return 0;
    const u8 *body = ip + header;
    u32 body_bytes = total - header;

    if (ip[9] == 1u) {                                      /* ICMP: answer a ping. */
        if (!for_us || body_bytes < 8u || body[0] != 8u || body[1] != 0u) return 0;
        if (fold(add(0, body, body_bytes)) != 0u) return 0;
        if (capacity < 34u + body_bytes) return 0;
        copy(reply, f + 6, 6);
        copy(reply + 6, me_mac, 6);
        put16(reply + 12, 0x0800);
        ip_header(reply + 14, 20u + body_bytes, 1, me_address, source);
        u8 *echo = reply + 34;
        copy(echo, body, body_bytes);
        echo[0] = 0;                                        /* Echo reply. */
        put16(echo + 2, 0);
        put16(echo + 2, fold(add(0, echo, body_bytes)));
        return 34u + body_bytes;
    }

    /* V1.23.4 (the review of 7 December 2026): a command only from the home network (the lock the user
     * opens at the pad stays the first guard: this is the second). */
    if (ip[9] == 17u && command && xo_net_is_local(source)) {  /* UDP: a command. */
        if (body_bytes < 8u) return 0;
        u32 udp_bytes = be16(body + 4);
        if (udp_bytes < 8u || udp_bytes > body_bytes || be16(body + 2) != XO_NET_COMMAND_PORT) return 0;
        if (be16(body + 6)) {                               /* Checksum present: verified. */
            u32 sum = add(0, ip + 12, 8) + 17u + udp_bytes;
            if (fold(add(sum, body, udp_bytes)) != 0u) return 0;
        }
        u32 payload = udp_bytes - 8u;
        if (!payload || payload > XO_NET_COMMAND_MAX) return 0;
        copy(command->text, body + 8, payload);
        copy(command->sender_mac, f + 6, 6);
        command->sender_address = source;
        command->sender_port = be16(body);
        command->length = payload;
    }
    return 0;
}

u32 xo_net_is_local(u32 address) {
    return (address >> 24) == 10u || (address >> 20) == 0xac1u || (address >> 16) == 0xc0a8u
        || (address >> 16) == 0xa9feu;
}

/* `mac` zero: broadcast. */
static u32 datagram(u8 *frame, u32 capacity, const u8 *mac, u32 address, u32 port,
                    const u8 *data, u32 length) {
    if (!frame || (length && !data) || length > 1400u || capacity < 42u + length) return 0;
    for (u32 i = 0; i < 6u; ++i) frame[i] = mac ? mac[i] : 0xff;
    copy(frame + 6, me_mac, 6);
    put16(frame + 12, 0x0800);
    ip_header(frame + 14, 28u + length, 17, me_address, address);
    if (mac) {                                              /* Never beyond the first hop. */
        frame[22] = 1;
        put16(frame + 24, 0);
        put16(frame + 24, fold(add(0, frame + 14, 20)));
    }
    u8 *udp = frame + 34;
    put16(udp, XO_NET_LOG_PORT);
    put16(udp + 2, port);
    put16(udp + 4, 8u + length);
    put16(udp + 6, 0);
    copy(udp + 8, data, length);
    u32 sum = add(0, frame + 26, 8) + 17u + 8u + length;
    sum = fold(add(sum, udp, 8u + length));
    put16(udp + 6, sum ? sum : 0xffffu);                    /* Zero would mean "none". */
    return 42u + length;
}

u32 xo_net_broadcast(u8 *frame, u32 capacity, u32 port, const u8 *data, u32 length) {
    return datagram(frame, capacity, 0, 0xffffffffu, port, data, length);
}

u32 xo_net_direct(u8 *frame, u32 capacity, const u8 mac[6], u32 address, u32 port,
                  const u8 *data, u32 length) {
    if (!mac || (mac[0] & 1u) || !xo_net_is_local(address) || address == me_address) return 0;
    return datagram(frame, capacity, mac, address, port, data, length);
}

void xo_net_identity(const u8 *mac, u32 address) {
    me_mac = mac && address ? mac : own_mac;
    me_address = mac && address ? address : wired_address;
}

void xo_net_set_wired(u32 address, u32 mask) {
    wired_address = address ? address : XO_NET_ADDRESS;
    wired_broadcast = address && mask ? (address | ~mask) : 0xa9feffffu;
    if (me_mac == own_mac) me_address = wired_address;
}

u32 xo_net_wired(void) { return wired_address; }

/* ---- M103: beyond the home network (kernel/inet.c only) ---- */

u32 xo_net_arp_ask(u8 *frame, u32 capacity, const u8 mac[6], u32 address, u32 target) {
    if (!frame || !mac || capacity < 42u || !address || !target) return 0;
    for (u32 i = 0; i < 6u; ++i) frame[i] = 0xff;
    copy(frame + 6, mac, 6);
    put16(frame + 12, 0x0806);
    u8 *a = frame + 14;
    put16(a, 1);
    put16(a + 2, 0x0800);
    a[4] = 6;
    a[5] = 4;
    put16(a + 6, 1);                        /* A question. */
    copy(a + 8, mac, 6);
    put32(a + 14, address);
    for (u32 i = 0; i < 6u; ++i) a[18 + i] = 0;
    put32(a + 24, target);
    return 42;
}

u32 xo_net_arp_answer(const u8 *f, u32 length, const u8 mac[6], u32 address, u32 *sender, u8 sender_mac[6]) {
    if (!f || !mac || !sender || !sender_mac || length < 42u || be16(f + 12) != 0x0806u) return 0;
    const u8 *a = f + 14;
    if (be16(a) != 1u || be16(a + 2) != 0x0800u || a[4] != 6u || a[5] != 4u || be16(a + 6) != 2u) return 0;
    if (be32(a + 24) != address || (a[8] & 1u)) return 0;      /* To us, from one machine. */
    for (u32 i = 0; i < 6u; ++i)
        if (a[18 + i] != mac[i]) return 0;
    *sender = be32(a + 14);
    copy(sender_mac, a + 8, 6);
    return 1;
}

u32 xo_net_udp(u8 *frame, u32 capacity, const u8 mac[6], u32 address, u32 port, const u8 to_mac[6], u32 to,
               u32 to_port, const u8 *data, u32 length) {
    if (!frame || !mac || !to_mac || (to_mac[0] & 1u) || !address || !to || !port || !to_port || port > 0xffffu
        || to_port > 0xffffu || (length && !data) || length > 1400u || capacity < 42u + length)
        return 0;
    copy(frame, to_mac, 6);
    copy(frame + 6, mac, 6);
    put16(frame + 12, 0x0800);
    ip_header(frame + 14, 28u + length, 17, address, to);
    u8 *udp = frame + 34;
    put16(udp, port);
    put16(udp + 2, to_port);
    put16(udp + 4, 8u + length);
    put16(udp + 6, 0);
    copy(udp + 8, data, length);
    u32 sum = add(0, frame + 26, 8) + 17u + 8u + length;
    sum = fold(add(sum, udp, 8u + length));
    put16(udp + 6, sum ? sum : 0xffffu);
    return 42u + length;
}

u32 xo_net_udp_for(const u8 *f, u32 length, u32 address, u32 port, u32 *from, u32 *from_port,
                   const u8 **payload) {
    if (!f || !from || !from_port || !payload || length < 42u || length > XO_NET_FRAME_MAX + 4u
        || be16(f + 12) != 0x0800u)
        return 0;
    const u8 *ip = f + 14;
    u32 header = (ip[0] & 15u) * 4u, total = be16(ip + 2);
    if ((ip[0] >> 4) != 4u || header < 20u || total < header + 8u || total > length - 14u) return 0;
    if (fold(add(0, ip, header)) != 0u || (be16(ip + 6) & 0x3fffu) || ip[9] != 17u || be32(ip + 16) != address)
        return 0;
    const u8 *udp = ip + header;
    u32 udp_bytes = be16(udp + 4);
    if (udp_bytes <= 8u || udp_bytes > total - header || be16(udp + 2) != port) return 0;
    if (be16(udp + 6)) {                                    /* Checksum present: verified. */
        u32 sum = add(0, ip + 12, 8) + 17u + udp_bytes;
        if (fold(add(sum, udp, udp_bytes)) != 0u) return 0;
    }
    *from = be32(ip + 12);
    *from_port = be16(udp);
    *payload = udp + 8;
    return udp_bytes - 8u;
}

u32 xo_net_tcp_with(u8 *frame, u32 capacity, const u8 mac[6], u32 address, u32 port, const u8 to_mac[6], u32 to,
                    u32 to_port, u32 seq, u32 ack, u32 flags, u32 window, const u8 *options, u32 options_bytes,
                    const u8 *data, u32 length) {
    u32 header = 20u + options_bytes;
    if (!frame || !mac || !to_mac || (to_mac[0] & 1u) || !address || !to || !port || !to_port || port > 0xffffu
        || to_port > 0xffffu || flags > 0x3fu || (length && !data) || length > 1460u
        || (options_bytes && !options) || (options_bytes & 3u) || options_bytes > 40u
        || capacity < 34u + header + length)
        return 0;
    copy(frame, to_mac, 6);
    copy(frame + 6, mac, 6);
    put16(frame + 12, 0x0800);
    ip_header(frame + 14, 20u + header + length, 6, address, to);
    u8 *t = frame + 34;
    put16(t, port);
    put16(t + 2, to_port);
    put32(t + 4, seq);
    put32(t + 8, ack);
    t[12] = (u8)((header / 4u) << 4);
    t[13] = (u8)flags;
    put16(t + 14, window > 0xffffu ? 0xffffu : window);
    put16(t + 16, 0);
    put16(t + 18, 0);
    copy(t + 20, options, options_bytes);
    copy(t + header, data, length);
    u32 sum = add(0, frame + 26, 8) + 6u + header + length;
    put16(t + 16, fold(add(sum, t, header + length)));
    return 34u + header + length;
}

u32 xo_net_tcp(u8 *frame, u32 capacity, const u8 mac[6], u32 address, u32 port, const u8 to_mac[6], u32 to,
               u32 to_port, u32 seq, u32 ack, u32 flags, u32 window, const u8 *data, u32 length) {
    static const u8 largest[4] = {2, 4, 0x05, 0xb4};        /* An opening says our largest segment: 1460. */
    u32 opening = (flags & 0x02u) != 0;
    return xo_net_tcp_with(frame, capacity, mac, address, port, to_mac, to, to_port, seq, ack, flags, window,
                           opening ? largest : 0, opening ? 4u : 0u, data, length);
}

/* V1.44.0: the option `kind` among a segment's options (untrusted: every length is checked): 1 with its value
 * and the value's length, 0 when it is not there or the options are not well formed up to it. */
u32 xo_net_tcp_option(const u8 *options, u32 bytes, u32 kind, const u8 **value, u32 *length) {
    for (u32 at = 0; options && at < bytes;) {
        u32 k = options[at];
        if (k == 0u) return 0;                              /* The end of the list. */
        if (k == 1u) {                                      /* Padding. */
            ++at;
            continue;
        }
        if (at + 1u >= bytes) return 0;
        u32 size = options[at + 1u];
        if (size < 2u || size > bytes - at) return 0;
        if (k == kind) {
            if (value) *value = options + at + 2u;
            if (length) *length = size - 2u;
            return 1;
        }
        at += size;
    }
    return 0;
}

u32 xo_net_tcp_for(const u8 *f, u32 length, u32 address, u32 port, struct xo_net_segment *s) {
    if (!f || !s || length < 54u || length > XO_NET_FRAME_MAX + 4u || be16(f + 12) != 0x0800u) return 0;
    const u8 *ip = f + 14;
    u32 header = (ip[0] & 15u) * 4u, total = be16(ip + 2);
    if ((ip[0] >> 4) != 4u || header < 20u || total < header + 20u || total > length - 14u) return 0;
    if (fold(add(0, ip, header)) != 0u || (be16(ip + 6) & 0x3fffu) || ip[9] != 6u || be32(ip + 16) != address)
        return 0;
    const u8 *t = ip + header;
    u32 bytes = total - header, offset = (u32)(t[12] >> 4) * 4u;
    if (offset < 20u || offset > bytes || be16(t + 2) != port) return 0;
    u32 sum = add(0, ip + 12, 8) + 6u + bytes;
    if (fold(add(sum, t, bytes)) != 0u) return 0;          /* Never optional for TCP. */
    s->from = be32(ip + 12);
    s->from_port = be16(t);
    s->seq = be32(t + 4);
    s->ack = be32(t + 8);
    s->flags = t[13];
    s->window = be16(t + 14);
    s->data = t + offset;
    s->length = bytes - offset;
    s->options = t + 20;                                    /* V1.44.0. */
    s->options_bytes = offset - 20u;
    return 1;
}

/* V1.43.0: see include/net.h. The same checks as the readers above make, which say nothing when they refuse. */
u32 xo_net_health(const u8 *f, u32 length, u32 address) {
    if (!f || length < 34u || be16(f + 12) != 0x0800u) return XO_NET_FINE;
    const u8 *ip = f + 14;
    u32 header = (ip[0] & 15u) * 4u, total = be16(ip + 2);
    if ((ip[0] >> 4) != 4u || header < 20u || header > length - 14u || be32(ip + 16) != address) return XO_NET_FINE;
    if (fold(add(0, ip, header)) != 0u) return XO_NET_BAD_HEADER;
    if (total < header || total > length - 14u) return XO_NET_CUT_SHORT;
    if (be16(ip + 6) & 0x3fffu) return XO_NET_FINE;            /* A piece of a larger one: not judged. */
    const u8 *t = ip + header;
    u32 bytes = total - header, sum = add(0, ip + 12, 8) + ip[9] + bytes;
    if (ip[9] == 6u && bytes >= 20u && fold(add(sum, t, bytes)) != 0u) return XO_NET_BAD_SUM;
    if (ip[9] == 17u && bytes >= 8u && be16(t + 6) && fold(add(sum, t, bytes)) != 0u) return XO_NET_BAD_SUM;
    return XO_NET_FINE;
}

u32 xo_net_input_as(const u8 mac[6], u32 address, const u8 *frame, u32 length, u8 *reply, u32 capacity,
                    struct xo_net_command *command) {
    if (command) command->length = 0;
    if (!mac || !address) return 0;
    xo_net_identity(mac, address);
    u32 answered = xo_net_input(frame, length, reply, capacity, command);
    xo_net_identity(0, 0);
    return answered;
}

u32 xo_net_answer(const u8 mac[6], u32 address, const u8 *frame, u32 length, u8 *reply, u32 capacity) {
    return xo_net_input_as(mac, address, frame, length, reply, capacity, 0);
}

/* ---- DHCP client messages (RFC 2131, RFC 2132) ---- */

#define BOOTP_BYTES 300u                    /* The minimum some servers insist on. */

u32 xo_dhcp_build(u8 *frame, u32 capacity, const u8 mac[6], u32 xid, u32 kind, u32 requested, u32 server) {
    if (!frame || !mac || capacity < 42u + BOOTP_BYTES || (kind != XO_DHCP_DISCOVER && kind != XO_DHCP_REQUEST))
        return 0;
    for (u32 i = 0; i < 42u + BOOTP_BYTES; ++i) frame[i] = 0;
    for (u32 i = 0; i < 6u; ++i) frame[i] = 0xff;
    copy(frame + 6, mac, 6);
    put16(frame + 12, 0x0800);
    ip_header(frame + 14, 28u + BOOTP_BYTES, 17, 0, 0xffffffffu);
    u8 *udp = frame + 34, *b = udp + 8;
    put16(udp, 68);
    put16(udp + 2, 67);
    put16(udp + 4, 8u + BOOTP_BYTES);
    b[0] = 1;                               /* Request. */
    b[1] = 1;                               /* Ethernet. */
    b[2] = 6;
    put32(b + 4, xid);
    put16(b + 10, 0x8000);                  /* Answer by broadcast: we have no address yet. */
    copy(b + 28, mac, 6);
    put32(b + 236, 0x63825363u);            /* Options follow. */
    u8 *o = b + 240;
    *o++ = 53;                              /* Message type. */
    *o++ = 1;
    *o++ = (u8)kind;
    if (kind == XO_DHCP_REQUEST) {
        *o++ = 50;                          /* The address offered, or held. */
        *o++ = 4;
        put32(o, requested);
        o += 4;
        if (server) {                       /* Asking again for one held: no server named (M101). */
            *o++ = 54;                      /* The server that offered it. */
            *o++ = 4;
            put32(o, server);
            o += 4;
        }
    }
    *o++ = 55;                              /* We ask for: mask, router, name server, lease time. */
    *o++ = 4;
    *o++ = 1;
    *o++ = 3;
    *o++ = 6;
    *o++ = 51;
    *o++ = 255;
    u32 sum = add(0, frame + 26, 8) + 17u + 8u + BOOTP_BYTES;
    sum = fold(add(sum, udp, 8u + BOOTP_BYTES));
    put16(udp + 6, sum ? sum : 0xffffu);
    return 42u + BOOTP_BYTES;
}

u32 xo_dhcp_parse(const u8 *f, u32 length, const u8 mac[6], u32 xid, struct xo_dhcp_lease *out) {
    if (!f || !mac || !out || length < 14u + 20u + 8u + 240u || be16(f + 12) != 0x0800u) return 0;
    const u8 *ip = f + 14;
    u32 header = (ip[0] & 15u) * 4u, total = be16(ip + 2);
    if ((ip[0] >> 4) != 4u || header < 20u || total < header + 8u + 240u || total > length - 14u) return 0;
    if (fold(add(0, ip, header)) != 0u || ip[9] != 17u || (be16(ip + 6) & 0x3fffu)) return 0;
    const u8 *udp = ip + header;
    u32 udp_bytes = be16(udp + 4);
    if (be16(udp) != 67u || be16(udp + 2) != 68u || udp_bytes < 8u + 240u || udp_bytes > total - header) return 0;
    if (be16(udp + 6)) {
        u32 sum = add(0, ip + 12, 8) + 17u + udp_bytes;
        if (fold(add(sum, udp, udp_bytes)) != 0u) return 0;
    }
    const u8 *b = udp + 8;
    u32 bootp = udp_bytes - 8u;
    if (b[0] != 2u || b[1] != 1u || b[2] != 6u || be32(b + 4) != xid || be32(b + 236) != 0x63825363u) return 0;
    for (u32 i = 0; i < 6u; ++i)
        if (b[28 + i] != mac[i]) return 0;
    out->kind = out->server = out->mask = out->router = out->seconds = out->dns = 0;
    out->address = be32(b + 16);
    for (u32 at = 240; at < bootp;) {
        u32 option = b[at];
        if (option == 255u) break;
        if (option == 0u) {
            ++at;
            continue;
        }
        if (at + 2u > bootp || b[at + 1] > bootp - at - 2u) return 0;
        u32 size = b[at + 1];
        const u8 *value = b + at + 2;
        if (option == 53u && size == 1u) out->kind = value[0];
        else if (option == 54u && size == 4u) out->server = be32(value);
        else if (option == 51u && size == 4u) out->seconds = be32(value);
        else if (option == 1u && size == 4u) out->mask = be32(value);
        else if (option == 3u && size >= 4u) out->router = be32(value);
        else if (option == 6u && size >= 4u) out->dns = be32(value);
        at += 2u + size;
    }
    return out->kind;
}

/* ---- The DHCP client (M101) ---- */

static u32 lease_ms(u32 seconds) {
    if (!seconds) seconds = 86400u;                 /* No lease time given: a day. */
    if (seconds > XO_DHCP_LONGEST) seconds = XO_DHCP_LONGEST;
    return seconds * 1000u;
}

static void lose(struct xo_dhcp_client *c) {
    if (c->address) c->changed = 1;
    c->address = c->mask = c->router = c->dns = c->seconds = 0;
    c->noted = 0;
}

static void again(struct xo_dhcp_client *c) {      /* From nothing: a DISCOVER next. */
    lose(c);
    c->state = XO_DHCP_SELECTING;
    c->tries = 0;
    c->offered = c->server = 0;
    ++c->xid;
}

void xo_dhcp_start(struct xo_dhcp_client *c, u32 xid) {
    if (!c) return;
    lose(c);
    c->xid = xid;
    c->state = XO_DHCP_SELECTING;
    c->tries = c->sent_at = c->offered = c->server = c->refused = 0;
}

void xo_dhcp_stop(struct xo_dhcp_client *c) {
    if (!c) return;
    lose(c);
    c->state = XO_DHCP_IDLE;
    c->tries = c->refused = 0;
}

void xo_dhcp_renew(struct xo_dhcp_client *c) {
    if (!c || c->state == XO_DHCP_IDLE) return;
    if (c->address && c->noted) {
        c->state = XO_DHCP_RENEWING;
    } else if (!c->address) {
        c->state = XO_DHCP_SELECTING;
        c->offered = c->server = 0;
    }
    c->tries = c->refused = 0;
}

void xo_dhcp_bound(struct xo_dhcp_client *c, u32 xid, const struct xo_dhcp_lease *lease) {
    if (!c || !lease) return;
    c->state = XO_DHCP_BOUND;
    c->xid = xid;
    c->tries = c->sent_at = c->offered = c->server = c->changed = c->refused = 0;
    c->address = lease->address;
    c->mask = lease->mask;
    c->router = lease->router;
    c->dns = lease->dns;
    c->seconds = lease->seconds;
    c->noted = 0;                                   /* Its time starts at the next step. */
}

/* V1.23.4 (the review of 7 December 2026): what a lease says is not taken as it comes. A mask that is
 * not a row of ones from the top, or shorter than eight of them (0 made every address a neighbour),
 * becomes the usual one of the address's private range; a router outside that network is forgotten. */
static u32 mask_kept(u32 address, u32 mask) {
    u32 holes = ~mask;
    if (mask >= 0xff000000u && !(holes & (holes + 1u))) return mask;
    if ((address >> 24) == 10u) return 0xff000000u;
    if ((address >> 20) == 0xac1u) return 0xfff00000u;
    if ((address >> 16) == 0xa9feu) return 0xffff0000u;
    return 0xffffff00u;
}

static void hold(struct xo_dhcp_client *c, const struct xo_dhcp_lease *lease, u32 now_ms) {
    if (c->address != lease->address) c->changed = 1;
    c->address = lease->address;
    c->mask = mask_kept(lease->address, lease->mask);
    c->router = lease->router && (lease->router & c->mask) == (lease->address & c->mask) ? lease->router : 0;
    c->dns = lease->dns;
    c->seconds = lease->seconds;
    c->bound_at = now_ms;
    c->noted = 1;
    c->state = XO_DHCP_BOUND;
    c->tries = c->refused = 0;
}

u32 xo_dhcp_step(struct xo_dhcp_client *c, const u8 mac[6], u32 now_ms, const u8 *frame, u32 length,
                 u8 *out, u32 capacity) {
    struct xo_dhcp_lease got;
    if (!c || !mac || c->state == XO_DHCP_IDLE) return 0;
    if (c->state == XO_DHCP_GAVE_UP) {
        /* V1.46.0 (lot 4): a router slower to start than the console, or switched on later, left the cable
         * without an address until the cable was pulled out. Asked afresh every XO_DHCP_AGAIN_MS, on the
         * clock's step; `sent_at`: when it gave up. */
        if (frame || now_ms - c->sent_at < XO_DHCP_AGAIN_MS) return 0;
        c->state = XO_DHCP_SELECTING;
        c->tries = c->refused = c->offered = c->server = 0;
    }
    if (c->address && !c->noted) {
        c->bound_at = now_ms;
        c->noted = 1;
    }
    if (frame) {
        u32 kind = xo_dhcp_parse(frame, length, mac, c->xid, &got);
        if (c->state == XO_DHCP_SELECTING && kind == XO_DHCP_OFFER && got.server && xo_net_is_local(got.address)) {
            c->offered = got.address;
            c->server = got.server;
            c->state = XO_DHCP_REQUESTING;
            c->tries = 1;
            c->sent_at = now_ms;
            return xo_dhcp_build(out, capacity, mac, c->xid, XO_DHCP_REQUEST, c->offered, c->server);
        }
        /* V1.23.4: the acknowledgement of the server whose offer was taken, not of another. */
        if (kind == XO_DHCP_ACK && xo_net_is_local(got.address)
            && ((c->state == XO_DHCP_REQUESTING && got.address == c->offered
                 && (got.server == c->server || !got.server))
                || (c->state == XO_DHCP_RENEWING && got.address == c->address))) {
            hold(c, &got, now_ms);
            return 0;
        }
        if (kind == XO_DHCP_NAK && (c->state == XO_DHCP_REQUESTING || c->state == XO_DHCP_RENEWING)) {
            again(c);
            if (++c->refused >= XO_DHCP_TRIES) {
                c->state = XO_DHCP_GAVE_UP;
                c->sent_at = now_ms;                /* V1.46.0: asked afresh XO_DHCP_AGAIN_MS from now. */
                return 0;
            }
            c->tries = 1;                           /* Asked afresh after a pause: a router refusing */
            c->sent_at = now_ms;                    /* over and over is not answered in a tight loop. */
        }
        return 0;
    }
    u32 whole = lease_ms(c->seconds);
    if (c->state == XO_DHCP_BOUND) {
        if (now_ms - c->bound_at < whole / 2u) return 0;
        c->state = XO_DHCP_RENEWING;                /* Half way: asked again. */
        c->tries = 0;
    }
    if (c->state == XO_DHCP_RENEWING) {
        if (now_ms - c->bound_at >= whole) {        /* Run out without an answer. */
            again(c);
            return 0;
        }
        if (c->tries && now_ms - c->sent_at < XO_DHCP_RENEW_EVERY_MS) return 0;
        ++c->tries;
        c->sent_at = now_ms;
        return xo_dhcp_build(out, capacity, mac, c->xid, XO_DHCP_REQUEST, c->address, 0);
    }
    if (c->tries && now_ms - c->sent_at < XO_DHCP_WAIT_MS) return 0;
    if (c->tries >= XO_DHCP_TRIES) {
        c->state = XO_DHCP_GAVE_UP;
        c->sent_at = now_ms;                        /* V1.46.0: asked afresh XO_DHCP_AGAIN_MS from now. */
        return 0;
    }
    ++c->tries;
    c->sent_at = now_ms;
    return xo_dhcp_build(out, capacity, mac, c->xid, c->state == XO_DHCP_SELECTING ? XO_DHCP_DISCOVER : XO_DHCP_REQUEST,
                         c->offered, c->server);
}

u32 xo_dhcp_renews_in(const struct xo_dhcp_client *c, u32 now_ms) {
    if (!c || !c->address || !c->noted || c->state != XO_DHCP_BOUND) return 0;
    u32 half = lease_ms(c->seconds) / 2u, gone = now_ms - c->bound_at;
    return gone < half ? half - gone : 0;
}

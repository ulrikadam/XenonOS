"""The page read from the CD titles' service (M104), executed on Windows x64:
one TCP connection opened by the console (kernel/tcp.c), one page of a fixed
list asked in plain HTTP/1.0 (kernel/http.c), driven by the way out
(kernel/inet.c) after the name's lookup of M103. The server's segments are
built here independently, from RFC 9293 and 791; the answer imitates
gnudb's, seen from the PC on 2026-12-04."""
import ctypes
import os
import random
import struct
import unittest
from native_video import load_renderer
from test_dns import (CONSOLE_MAC, BOX_MAC, OTHER_MAC, LAN, ROUTER, OTHER, GNUDB, MASK, PORT, ID, NAME, PENDING,
                      DONE, I_NOT_ALLOWED, I_NO_ROUTE, I_NO_HOP, HttpAnswer, Inet, QUESTION_NAME, Tcp, answer,
                      arp_question, arp_reply, build, dns_frame, n32, read_query, record)
from test_net import checksum, frame, ip

FIN, SYN, RST, PSH, ACK = 0x01, 0x02, 0x04, 0x08, 0x10
T_IDLE, SYN_SENT, ESTABLISHED, CLOSING, T_DONE = range(5)
(I_PAGE, I_REFUSED, I_NO_CONNECTION, I_CUT, I_TOO_LONG, I_TOO_SLOW, I_NOT_HTTP) = range(11, 18)
FINDING_ROUTER, CONNECTED = 4, 5
PATH, TCP_PORT, ISS, SISN = b"/~cddb/cddb.cgi", 61000, 0xfffffff0, 0x7f000000      # ISS turns over at once.
ELSEWHERE = bytes([51, 15, 20, 31])
REQUEST = (b"GET /~cddb/cddb.cgi HTTP/1.0\r\nHost: gnudb.gnudb.org\r\nUser-Agent: XenonOS\r\n"
           b"Connection: close\r\n\r\n")
BODY = b"500 Command syntax error.\n"
ANSWER = (b"HTTP/1.1 200 OK\r\nServer: nginx\r\nContent-Type: text/html; charset=UTF-8\r\nConnection: close\r\n\r\n"
          + BODY)


def wrap32(value):
    return value & 0xffffffff


def tcp_frame(seq, ack, flags, data=b"", source=GNUDB, source_port=80, port=TCP_PORT, to=LAN, window=65535,
              damage=False):
    """A segment from the server, built here."""
    header = struct.pack(">HHIIBBHHH", source_port, port, wrap32(seq), wrap32(ack), 5 << 4, flags, window, 0, 0)
    pseudo = source + to + struct.pack(">BBH", 0, 6, len(header) + len(data))
    value = checksum(pseudo + header + data) ^ (0x0100 if damage else 0)
    segment = header[:16] + struct.pack(">H", value) + header[18:] + data
    return frame(ip(6, segment, source=source, destination=to), destination=CONSOLE_MAC, source=BOX_MAC)


def read_segment(data, to=GNUDB, hop_mac=BOX_MAC):
    """A segment from the console, read and checked layer by layer."""
    assert len(data) >= 54 and data[:6] == hop_mac and data[6:12] == CONSOLE_MAC and data[12:14] == b"\x08\x00", \
        "the segment's frame"
    header = data[14:34]
    assert checksum(header) == 0 and header[9] == 6 and header[8] == 64, "the segment's IP header"
    assert (header[12:16], header[16:20]) == (LAN, to), "the segment's addresses"
    total = struct.unpack(">H", header[2:4])[0]
    assert total == len(data) - 14, "the segment's length"
    segment = data[34:]
    assert checksum(LAN + to + struct.pack(">BBH", 0, 6, len(segment)) + segment) == 0, "the segment's checksum"
    source_port, port, seq, ack, offset, flags, window = struct.unpack(">HHIIBBH", segment[:16])
    size = (offset >> 4) * 4
    assert (source_port, port) == (TCP_PORT, 80), "the segment's ports"
    return {"seq": seq, "ack": ack, "flags": flags, "window": window, "options": segment[20:size],
            "data": segment[size:]}


class Way:
    """The way out, driven as kernel/main.c drives it."""
    def __init__(self, lib):
        self.lib, self.n = lib, Inet()
        self.out = ctypes.create_string_buffer(b"\xa5" * 1602, 1602)
        lib.xo_inet_open(ctypes.byref(self.n))

    def step(self, now, data=None):
        size = self.lib.xo_inet_step(ctypes.byref(self.n), now, data, len(data) if data else 0, self.out, 1600)
        assert size <= 1600 and self.out.raw[1600:] == b"\xa5\xa5", "written past the room given"
        return self.out.raw[:size]

    def fetch(self, now=0, server=ROUTER, router=ROUTER, path=PATH, tcp_port=TCP_PORT):
        return self.lib.xo_inet_fetch(ctypes.byref(self.n), CONSOLE_MAC, n32(LAN), MASK, n32(router), n32(server),
                                      NAME.encode(), path, ID, PORT, tcp_port, ISS, now)

    def to_opening(self, now=0):
        """The router's address, the name, then the opening: returns it."""
        assert self.fetch(now) == PENDING, "the fetch refused"
        assert self.step(now) == arp_question(ROUTER), "the ARP question"
        read_query(self.step(now + 1, arp_reply(ROUTER, BOX_MAC)))
        return read_segment(self.step(now + 2, dns_frame(answer(records=[record(QUESTION_NAME, 1, GNUDB)]))))

    def to_request(self, now=0):
        self.to_opening(now)
        return read_segment(self.step(now + 10, tcp_frame(SISN, ISS + 1, SYN | ACK)))


def run_page_rules(lib):
    """Every rule of the connection and the page, in one go (AssertionError: the rule broken)."""
    out = ctypes.create_string_buffer(300)
    assert lib.xo_http_request(out, 300, NAME.encode(), b"/~cddb/cddb.cgi?cmd=motd") == 0, "a page off the list asked"
    w = Way(lib)
    assert w.fetch(path=b"/~cddb/cddb.cgi?cmd=motd") == I_NOT_ALLOWED, "a page off the list read"
    assert w.fetch(router=bytes([10, 0, 0, 1])) == I_NO_ROUTE, "a router off the home network taken"
    assert w.fetch(tcp_port=PORT) == I_NO_ROUTE, "the same port twice"
    opening = w.to_opening()
    assert (opening["flags"], opening["seq"], opening["ack"], opening["data"]) == (SYN, ISS, 0, b""), "the opening"
    assert opening["options"] == b"\x02\x04\x05\xb4", "the opening's largest segment"
    assert w.n.state == CONNECTED and w.n.found == n32(GNUDB), "the name found"
    for wrong, why in ((tcp_frame(SISN, 0, SYN), "an opening towards us answered"),
                       (tcp_frame(SISN, ISS + 2, SYN | ACK), "an answer to another opening taken"),
                       (tcp_frame(SISN, ISS + 1, SYN | ACK, source=ELSEWHERE), "an answer from elsewhere taken"),
                       (tcp_frame(SISN, ISS + 1, SYN | ACK, source_port=81), "an answer from another port taken"),
                       (tcp_frame(SISN, ISS + 1, SYN | ACK, port=TCP_PORT + 1), "a segment for another port taken"),
                       (tcp_frame(SISN, ISS + 1, SYN | ACK, damage=True), "a damaged segment taken"),
                       (tcp_frame(SISN, ISS + 1, RST), "a reset without acknowledgement taken")):
        assert w.step(5, wrong) == b"" and w.n.tcp.state == SYN_SENT, why
    request = read_segment(w.step(10, tcp_frame(SISN, ISS + 1, SYN | ACK)))
    assert (request["flags"], request["seq"], request["ack"]) == (ACK | PSH, wrap32(ISS + 1), SISN + 1), \
        "the request's numbers"
    assert request["data"] == REQUEST, "the request"
    after = wrap32(ISS + 1 + len(REQUEST))
    one, two = ANSWER[:60], ANSWER[60:]
    early = read_segment(w.step(20, tcp_frame(SISN + 1 + 60, after, ACK | PSH, two)))
    assert (early["flags"], early["ack"], early["data"]) == (ACK, SISN + 1, b""), "a piece out of order taken"
    first = read_segment(w.step(21, tcp_frame(SISN + 1, after, ACK | PSH, one)))
    assert first["ack"] == SISN + 1 + 60, "the first piece"
    assert first["window"] == 8192 - 60, "the room left not said"
    assert w.step(22, tcp_frame(SISN + 1 + 160, after, RST)) == b"" and w.n.state == CONNECTED, "a reset anywhere taken"
    end = read_segment(w.step(23, tcp_frame(SISN + 1 + 60, after, ACK | PSH | FIN, two)))
    assert (end["flags"], end["seq"], end["ack"]) == (FIN | ACK, after, SISN + 2 + len(ANSWER)), "our end"
    assert w.step(24, tcp_frame(SISN + 2 + len(ANSWER), wrap32(after + 1), ACK)) == b"", "something after the end"
    assert (w.n.state, w.n.result, w.n.took_ms) == (DONE, I_PAGE, 24), "the page"
    assert (w.n.page.status, w.n.page.body_bytes, w.n.page.line) == (200, len(BODY), b"500 COMMAND SYNTAX ERROR."), \
        "what the page said"
    # Refused at the opening.
    w = Way(lib)
    w.to_opening()
    assert w.step(5, tcp_frame(0, ISS + 1, RST | ACK)) == b"" and w.n.result == I_REFUSED, "a refusal"
    # Never answered: three openings a second apart.
    w = Way(lib)
    w.to_opening()
    sends = [t for t in range(2, 5003, 250) if w.step(t)]
    assert sends == [1002, 2002] and w.n.result == I_NO_CONNECTION, "the openings: %r" % sends
    # The request never acknowledged: sent again twice, then cut.
    w = Way(lib)
    w.to_request()
    again = []
    for t in range(10, 4011, 500):
        data = w.step(t)
        if data:
            again.append((t, read_segment(data)["flags"]))
    assert again == [(1010, ACK | PSH), (2010, ACK | PSH), (3010, RST)] and w.n.result == I_NO_CONNECTION, \
        "the request sent again: %r" % again
    # Too long: what does not fit is not kept; cut.
    w = Way(lib)
    w.to_request()
    seq = SISN + 1
    head = b"HTTP/1.1 200 OK\r\n\r\n" + b"x" * 1441
    w.step(20, tcp_frame(seq, after, ACK, head))
    seq += len(head)
    for _ in range(4):
        w.step(21, tcp_frame(seq, after, ACK, b"y" * 1460))
        seq += 1460
    cut = read_segment(w.step(22, tcp_frame(seq, after, ACK, b"z" * 1460)))
    assert cut["flags"] == RST and w.n.result == I_TOO_LONG, "more than we keep taken"
    assert (w.n.page.status, w.n.page.line) == (200, b"X" * 64), "the beginning of a page too long"
    # Too slow: ten seconds at most, then cut.
    w = Way(lib)
    w.to_request()
    w.step(20, tcp_frame(SISN + 1, after, ACK))
    assert w.step(2 + 9999) == b"" and w.n.state == CONNECTED, "cut too soon"
    assert read_segment(w.step(2 + 10000))["flags"] == RST and w.n.result == I_TOO_SLOW, "no time limit"
    # Cut by the server at our place.
    w = Way(lib)
    w.to_request()
    w.step(20, tcp_frame(SISN + 1, after, ACK | PSH, one))
    w.step(21, tcp_frame(SISN + 1 + 60, after, RST))
    assert w.n.result == I_CUT, "a reset at our place not taken"
    # Not an HTTP answer.
    w = Way(lib)
    w.to_request()
    w.step(20, tcp_frame(SISN + 1, after, ACK | PSH | FIN, b"XTTP/1.1 200 OK\r\n\r\nhello"))
    w.step(21, tcp_frame(SISN + 8 + 23 - 7, after + 1, ACK))
    assert w.n.result == I_NOT_HTTP, "a non-HTTP answer read as one"
    # The name server elsewhere on the home network: the router's address asked after the name.
    w = Way(lib)
    assert w.fetch(server=OTHER) == PENDING
    assert w.step(0) == arp_question(OTHER), "the name server's address"
    read_query(w.step(1, arp_reply(OTHER, OTHER_MAC)), hop_mac=OTHER_MAC, server=OTHER)
    assert w.step(2, dns_frame(answer(records=[record(QUESTION_NAME, 1, GNUDB)]), source=OTHER,
                               source_mac=OTHER_MAC)) == arp_question(ROUTER), "the page through the name server"
    assert w.n.state == FINDING_ROUTER
    assert w.step(3, arp_reply(OTHER, OTHER_MAC)) == b"", "the router's address from anyone"
    opening = read_segment(w.step(4, arp_reply(ROUTER, BOX_MAC)))
    assert opening["flags"] == SYN, "the opening through the router"
    # The router never answers.
    w = Way(lib)
    w.fetch(server=OTHER)
    w.step(0)
    w.step(1, arp_reply(OTHER, OTHER_MAC))
    w.step(2, dns_frame(answer(records=[record(QUESTION_NAME, 1, GNUDB)]), source=OTHER, source_mac=OTHER_MAC))
    sends = [t for t in range(2, 4003, 250) if w.step(t)]
    assert sends == [1002, 2002] and w.n.result == I_NO_HOP, "the router's tries: %r" % sends
    # Closed in the middle: everything forgotten, nothing sent.
    w = Way(lib)
    w.to_request()
    lib.xo_inet_close(ctypes.byref(w.n))
    assert bytes(w.n) == bytes(ctypes.sizeof(Inet)) and w.step(30) == b"", "closing leaves the connection"


# Rules taken out one at a time: each must be noticed. (Faults that would write past a buffer are left out.)
FAULTS = [
    ("kernel/tcp.c", "an opening towards us answered", "            if ((s.flags & (SYN | ACK)) != (SYN | ACK)) return 0;",
     "            if (!(s.flags & SYN)) return 0;"),
    ("kernel/tcp.c", "an answer to another opening taken",
     "            if ((s.flags & ACK) && s.ack != t->iss + 1u) return 0;     /* Not about our opening. */\n", ""),
    ("kernel/tcp.c", "an answer from elsewhere taken",
     "        if (!xo_net_tcp_for(frame, length, t->address, t->port, &s) || s.from != t->peer\n",
     "        if (!xo_net_tcp_for(frame, length, t->address, t->port, &s)\n"),
    ("kernel/tcp.c", "an answer from another port taken", "            || s.from_port != t->peer_port)", ")"),
    ("kernel/tcp.c", "a reset without acknowledgement taken",
     "            if (s.flags & RST) return (s.flags & ACK) ? finish(t, XO_TCP_REFUSED) : 0;",
     "            if (s.flags & RST) return finish(t, XO_TCP_REFUSED);"),
    ("kernel/tcp.c", "a piece out of order taken",
     "        if (s.seq != t->rcv) return segment(t, out, capacity, t->nxt, ACK, 0, 0);     /* Not the next: our place. */\n",
     ""),
    ("kernel/tcp.c", "a reset anywhere taken", "            if (s.seq == t->rcv) finish(t, t->peer_closed ? XO_TCP_OK : XO_TCP_CUT);",
     "            finish(t, t->peer_closed ? XO_TCP_OK : XO_TCP_CUT);"),
    ("kernel/tcp.c", "the room left not said", "    return room > 0xffffu ? 0xffffu : room;", "    return 0xffffu;"),
    ("kernel/tcp.c", "no end to the openings", "        if (t->tries >= XO_TCP_TRIES) return finish(t, XO_TCP_NO_ANSWER);",
     "        if (t->tries >= 0xffffffffu) return finish(t, XO_TCP_NO_ANSWER);"),
    ("kernel/tcp.c", "no time limit", "    if (now_ms - t->started_at >= XO_TCP_LIMIT_MS) {", "    if (0) {"),
    ("kernel/tcp.c", "the request not sent again",
     "    return segment(t, out, capacity, t->una, ACK | PSH, t->request + from, t->nxt - t->una);", "    return 0;"),
    ("kernel/tcp.c", "our end not said",
     "        t->sent_at = now_ms;\n        return segment(t, out, capacity, t->nxt - 1u, FIN | ACK, 0, 0);\n    }\n    /* The clock",
     "        t->sent_at = now_ms;\n        return segment(t, out, capacity, t->nxt - 1u, ACK, 0, 0);\n    }\n    /* The clock"),
    ("kernel/http.c", "a page off the list asked", "    if (!out || !xo_http_allowed(host, path)) return 0;",
     "    if (!out || !host || !path) return 0;"),
    ("kernel/http.c", "a non-HTTP answer read as one", "    if (!d || length < 12u || d[0] != 'H' || d[1] != 'T'",
     "    if (!d || length < 12u || d[1] != 'T'"),
    ("kernel/inet.c", "the page through the name server",
     "    if (n->router == n->hop) return connect(n, now_ms, out, capacity);\n",
     "    return connect(n, now_ms, out, capacity);\n"),
    ("kernel/inet.c", "a page off the list read", "    if (!xo_http_allowed(name, path)) return refuse(n, XO_INET_NOT_ALLOWED);\n", ""),
    ("kernel/inet.c", "a router off the home network taken",
     "    if (!neighbour(router, address, mask) || tcp_port < 1024u", "    if (tcp_port < 1024u"),
    ("kernel/net.c", "a damaged segment taken",
     "    if (fold(add(sum, t, bytes)) != 0u) return 0;          /* Never optional for TCP. */", "    (void)sum;"),
    ("kernel/net.c", "a segment for another port taken",
     "    if (offset < 20u || offset > bytes || be16(t + 2) != port) return 0;",
     "    if (offset < 20u || offset > bytes) return 0;"),
]
PAGE_EXPORTS = ("xo_inet_open", "xo_inet_close", "xo_inet_fetch", "xo_inet_step", "xo_http_request")


def scenario(lib):
    try:
        run_page_rules(lib)
    except AssertionError as broken:
        return str(broken) or "a rule broken"
    return None


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class PageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def test_every_rule_holds(self):
        self.assertIsNone(scenario(self.lib))

    def test_the_request_and_the_list(self):
        out = ctypes.create_string_buffer(b"\xa5" * 300, 300)
        size = self.lib.xo_http_request(out, 300, NAME.encode(), PATH)
        self.assertEqual(out.raw[:size], REQUEST)
        self.assertEqual(self.lib.xo_http_request(out, size, NAME.encode(), PATH), size)        # Just the room.
        self.assertEqual(self.lib.xo_http_request(out, size - 1, NAME.encode(), PATH), 0)
        for host, path in ((b"gnudb.gnudb.org", b"/"), (b"gnudb.gnudb.org", b"/~cddb/cddb.cgi?cmd=motd"),
                           (b"example.com", PATH), (b"GNUDB.GNUDB.ORG", PATH), (None, PATH), (NAME.encode(), None)):
            self.assertEqual(self.lib.xo_http_allowed(host, path), 0, (host, path))
            self.assertEqual(self.lib.xo_http_request(out, 300, host, path), 0)
        self.assertNotIn(b"@", REQUEST)                                     # Nothing about anyone.

    def read(self, data):
        class_ = HttpAnswer()
        ok = self.lib.xo_http_read(data, len(data), ctypes.byref(class_))
        return ok, class_

    def test_answers_read_with_care(self):
        ok, page = self.read(ANSWER)
        self.assertEqual((ok, page.status, page.headers_done, page.body_bytes, page.line),
                         (1, 200, 1, len(BODY), b"500 COMMAND SYNTAX ERROR."))
        ok, page = self.read(b"HTTP/1.0 404 Not Found\r\n\r\n")
        self.assertEqual((ok, page.status, page.body_bytes, page.line_bytes), (1, 404, 0, 0))
        ok, page = self.read(b"HTTP/1.1 301 Moved\r\nLocation: https://x\r\n")    # Cut in the headers.
        self.assertEqual((ok, page.status, page.headers_done), (1, 301, 0))
        ok, page = self.read(b"HTTP/1.1 200 OK\r\n\r\nab\x00\x07\xffcd\r\nnext")
        self.assertEqual(page.line, b"AB???CD")                             # Printable capitals only.
        ok, page = self.read(b"HTTP/1.1 200 OK\r\n\r\n" + b"w" * 200)
        self.assertEqual((page.line_bytes, page.line), (64, b"W" * 64))     # Cut to the screen's width.
        for bad in (b"", b"HTTP/1.1 20", b"HTTP/2.0 200 OK\r\n\r\n", b"HTTP/1.1 099 x\r\n\r\n",
                    b"HTTP/1.1 600 x\r\n\r\n", b"HTTP/1.1 2x0 x\r\n\r\n", b"HTTP/1.12000 x\r\n\r\n",
                    b"http/1.1 200 OK\r\n\r\n", b"HTTP/1.1 2000\r\n\r\n", b"<html>\r\n\r\n"):
            self.assertEqual(self.read(bad)[0], 0, bad)
        self.assertEqual(self.lib.xo_http_read(ANSWER, len(ANSWER), None), 0)
        self.assertEqual(self.lib.xo_http_read(None, 20, ctypes.byref(HttpAnswer())), 0)

    def test_damaged_answers_are_harmless(self):
        rng = random.Random(104)
        for _ in range(4000):
            data = bytearray(ANSWER)
            for _ in range(rng.randrange(1, 6)):
                data[rng.randrange(len(data))] = rng.randrange(256)
            ok, page = self.read(bytes(data[:rng.randrange(len(data) + 1)]))
            self.assertTrue(page.line_bytes <= 64 and all(0x20 <= c < 0x7f for c in page.line))
            self.assertTrue(page.status == 0 or 100 <= page.status <= 599)

    def test_damaged_segments_are_harmless(self):
        rng = random.Random(1041)
        w = Way(self.lib)
        w.to_request()
        after = wrap32(ISS + 1 + len(REQUEST))
        samples = [tcp_frame(SISN + 1, after, ACK | PSH, ANSWER[:60]), tcp_frame(SISN + 1, after, RST),
                   tcp_frame(SISN + 1, after, ACK | FIN), tcp_frame(SISN, ISS + 1, SYN | ACK)]
        for _ in range(3000):
            data = bytearray(rng.choice(samples))
            for _ in range(rng.randrange(1, 5)):
                data[rng.randrange(len(data))] = rng.randrange(256)
            sent = w.step(30, bytes(data[:rng.randrange(len(data) + 1)]))
            if sent:
                read_segment(sent)                                          # Anything sent is well formed.
            self.assertLessEqual(w.n.tcp.received, 8192)
            if w.n.state == DONE:
                w = Way(self.lib)
                w.to_request()

    def test_tcp_alone(self):
        t, out = Tcp(), ctypes.create_string_buffer(1600)
        self.lib.xo_tcp_start(ctypes.byref(t), CONSOLE_MAC, n32(LAN), BOX_MAC, n32(GNUDB), 80, TCP_PORT, 5, REQUEST,
                              len(REQUEST), 0)
        self.assertEqual(t.state, SYN_SENT)
        size = self.lib.xo_tcp_step(ctypes.byref(t), 0, None, 0, out, 1600)
        self.assertEqual(read_segment(out.raw[:size])["seq"], 5)
        self.assertEqual(self.lib.xo_tcp_step(ctypes.byref(t), 0, None, 0, None, 1600), 0)
        self.assertEqual(self.lib.xo_tcp_step(None, 0, None, 0, out, 1600), 0)
        self.lib.xo_tcp_start(ctypes.byref(t), CONSOLE_MAC, n32(LAN), BOX_MAC, n32(GNUDB), 80, TCP_PORT, 5, b"x" * 257,
                              257, 0)
        self.assertEqual((t.state, t.result), (T_DONE, 3))                  # A request too long is never sent.
        self.lib.xo_tcp_forget(ctypes.byref(t))
        self.assertEqual(bytes(t), bytes(ctypes.sizeof(Tcp)))
        self.lib.xo_tcp_start(None, CONSOLE_MAC, 0, BOX_MAC, 0, 0, 0, 0, REQUEST, 1, 0)
        self.lib.xo_tcp_forget(None)

    def test_the_way_out_has_the_kernel_s_size(self):
        room = ctypes.sizeof(Inet)
        buffer = (ctypes.c_uint8 * (room + 64))(*([0xa5] * (room + 64)))
        self.lib.xo_inet_close(buffer)
        self.assertEqual((bytes(buffer[:room]), bytes(buffer[room:])), (bytes(room), b"\xa5" * 64))


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class PageFaultTests(unittest.TestCase):
    def test_the_files_as_they_are_hold_every_rule(self):
        self.assertIsNone(scenario(build(exports=PAGE_EXPORTS)))

    def test_each_rule_taken_out_is_noticed(self):
        for path, name, *change in FAULTS:
            with self.subTest(fault=name):
                self.assertIsNotNone(scenario(build((path, *change), exports=PAGE_EXPORTS)), name)


class PageFormTests(unittest.TestCase):
    def test_only_the_way_out_opens_a_connection_and_never_listens(self):
        from native_video import ROOT
        for path in (ROOT / "kernel").glob("*.c"):
            text = path.read_text(encoding="utf-8")
            if path.name not in ("tcp.c", "net.c", "sock.c") and "xo_net_tcp(" in text:    # V1.21.0: sock.c.
                self.fail(path.name + " builds TCP segments")
            if path.name not in ("inet.c", "tcp.c") and "xo_tcp_" in text:
                self.fail(path.name + " drives a connection")
        http = (ROOT / "kernel/http.c").read_text(encoding="utf-8")
        self.assertIn('static const char *const pages[][2] = {{"gnudb.gnudb.org", "/~cddb/cddb.cgi"}};', http)
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        self.assertIn('#define INET_PAGE "/~cddb/cddb.cgi"', main)
        tcp = (ROOT / "kernel/tcp.c").read_text(encoding="utf-8")
        self.assertNotIn("LISTEN", tcp.upper().replace("NEVER LISTENS", ""))


if __name__ == "__main__":
    unittest.main()

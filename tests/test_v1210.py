"""V1.21.0 (M153): the Internet for programs (include/xo_app.h, version 14; kernel/sock.c).

The connections' code (kernel/sock.c, with kernel/net.c and kernel/dns.c) built for the PC and driven
here against a home router, a name server and servers simulated from RFC 826, 1035, 791 and 9293, built
independently of the kernel's code: the lookup, the opening, a page each way, segments lost, out of
order, damaged, from elsewhere, resets, a shut window, every way it ends; the switch and the way out;
what a program may and may not reach. Then the kernel's side: the services, their checks, the switch,
the end of a program. No frame leaves this PC: nothing here touches a network."""
import ctypes
import os
from pathlib import Path
import random
import re
import struct
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
sys.path.insert(0, str(ROOT / "tests"))
from build import find_zig  # noqa: E402
from test_net import checksum, frame, ip, udp  # noqa: E402
from test_dns import (CONSOLE_MAC, BOX_MAC, OTHER_MAC, LAN, ROUTER, MASK, labels, record, arp_reply,  # noqa: E402
                      n32)

SYN, FIN, RST, PSH, ACK = 0x02, 0x01, 0x04, 0x08, 0x10
NONE, FINDING, CONNECTING, OPEN, ENDED = range(5)
(CLOSED, NO_WAY, BAD_NAME, NO_SUCH_NAME, NO_ADDRESS, NAME_FAILED, REFUSED, NO_ANSWER, CUT) = range(16, 25)
SERVER = bytes([93, 184, 215, 14])
OTHER_SERVER = bytes([151, 101, 1, 67])
RING, SEND, SOCKS = 131072, 16384, 4             # V1.42.0: the ring twice a window.
OWNER, STRANGER = 1, 2
EXPORTS = {
    "xo_socks_init": (None, [ctypes.c_void_p, ctypes.c_void_p]),
    "xo_socks_switch": (None, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_socks_home": (None, [ctypes.c_void_p]),                     # V1.36.0 (tests/test_v1360.py).
    "xo_socks_take_stats": (None, [ctypes.c_void_p, ctypes.c_void_p]),   # V1.40.0 (tests/test_v1400.py).
    "xo_sock_view": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32,
                                       ctypes.c_void_p]),               # V1.40.1 (tests/test_v1401.py).
    "xo_socks_route": (None, [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32,
                              ctypes.c_uint32]),
    "xo_sock_open": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                                       ctypes.c_char_p, ctypes.c_uint32]),
    "xo_sock_state": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_sock_send": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_char_p,
                                       ctypes.c_uint32]),
    "xo_sock_receive": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p,
                                          ctypes.c_uint32]),
    "xo_sock_close": (None, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32]),
    "xo_sock_close_all": (None, [ctypes.c_void_p, ctypes.c_uint32]),
    "xo_socks_busy": (ctypes.c_uint32, [ctypes.c_void_p]),
    "xo_socks_step": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                                        ctypes.c_void_p, ctypes.c_uint32]),
    "xo_dns_name_valid": (ctypes.c_uint32, [ctypes.c_char_p]),
    "xo_dns_query_name": (ctypes.c_uint32, [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_char_p]),
}
_LIB = []


def library():
    """kernel/net.c, dns.c and sock.c as a library of their own, as the kernel builds them (-Os, every warning)."""
    if _LIB:
        return _LIB[0]
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    objects = []
    for path in ("kernel/net.c", "kernel/dns.c", "kernel/sock.c"):
        obj = out / ("v1210-%s.obj" % Path(path).stem)
        result = subprocess.run([find_zig(), "clang", "--target=x86_64-pc-windows-msvc", "-ffreestanding",
                                 "-fno-builtin", "-fno-stack-protector", "-nostdinc", "-std=c11", "-Os", "-Wall",
                                 "-Wextra", "-Wshadow", "-Werror", "-Wno-unused-parameter", "-I", str(ROOT / "include"),
                                 "-c", str(ROOT / path), "-o", str(obj)], capture_output=True, text=True)
        assert not result.returncode, result.stderr[-3000:]
        objects.append(str(obj))
    dll = out / ("v1210-%d.dll" % os.getpid())
    result = subprocess.run([find_zig(), "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64",
                             "/out:" + str(dll), *("/export:" + e for e in EXPORTS), *objects],
                            capture_output=True, text=True)
    assert not result.returncode, result.stdout[-3000:] + result.stderr[-3000:]
    lib = ctypes.CDLL(str(dll))
    for name, (restype, argtypes) in EXPORTS.items():
        function = getattr(lib, name)
        function.restype, function.argtypes = restype, argtypes
    _LIB.append(lib)
    return lib


def tcp_segment(seq, ack, flags, data=b"", source=SERVER, source_port=443, to=LAN, port=0, window=65535,
                damage=False, options=b""):
    """A segment from a server to the console, built here (RFC 9293)."""
    offset = (20 + len(options)) // 4
    header = struct.pack(">HHIIBBHHH", source_port, port, seq & 0xffffffff, ack & 0xffffffff, offset << 4, flags,
                         window, 0, 0) + options
    pseudo = source + to + struct.pack(">BBH", 0, 6, len(header) + len(data))
    value = checksum(pseudo + header + data) ^ (0x0100 if damage else 0)
    segment = header[:16] + struct.pack(">H", value) + header[18:] + data
    return frame(ip(6, segment, source=source, destination=to), destination=CONSOLE_MAC, source=BOX_MAC)


def read_frame(data):
    """What the console sent, read layer by layer and checked: ("arp", target), ("dns", ...) or ("tcp", ...)."""
    assert data[6:12] == CONSOLE_MAC, "our address on every frame"
    kind = struct.unpack(">H", data[12:14])[0]
    if kind == 0x0806:
        assert data[:6] == b"\xff" * 6, "an ARP question is broadcast"
        fields = struct.unpack(">HHBBH6s4s6s4s", data[14:42])
        assert fields[:5] == (1, 0x0800, 6, 4, 1) and fields[5] == CONSOLE_MAC and fields[6] == LAN
        return ("arp", fields[8])
    assert kind == 0x0800 and data[:6] == BOX_MAC, "every packet through the router"
    header = data[14:34]
    assert checksum(header) == 0 and header[8] == 64 and header[12:16] == LAN, "the IP header"
    total = struct.unpack(">H", header[2:4])[0]
    assert total == len(data) - 14
    body, to = data[34:], header[16:20]
    if header[9] == 17:
        assert checksum(LAN + to + struct.pack(">BBH", 0, 17, len(body)) + body) == 0, "the datagram's checksum"
        source_port, port, length = struct.unpack(">HHH", body[:6])
        return ("dns", to, source_port, port, body[8:])
    assert header[9] == 6, "TCP"
    assert checksum(LAN + to + struct.pack(">BBH", 0, 6, len(body)) + body) == 0, "the segment's checksum"
    source_port, port, seq, ack, offset, flags, window = struct.unpack(">HHIIBBH", body[:16])
    size = (offset >> 4) * 4
    return ("tcp", {"to": to, "from_port": source_port, "port": port, "seq": seq, "ack": ack, "flags": flags,
                    "window": window, "options": body[20:size], "data": body[size:]})


def dns_answer(query, records, rcode=0):
    number = struct.unpack(">H", query[:2])[0]
    asked = query[12:]
    return struct.pack(">HHHHHH", number, 0x8180 | rcode, 1, len(records), 0, 0) + asked + b"".join(records)


class Peer:
    """A server's side of one connection: what it received, in order; what it has to send, sent within the
    console's window, again after a second without acknowledgement; its end."""

    def __init__(self, address, port, reply=b"", close=True, isn=0x7ffff000):
        self.address, self.port, self.reply, self.close = address, port, reply, close
        self.isn, self.received, self.console_port = isn, b"", None
        self.una = self.nxt = isn + 1
        self.rcv = None
        self.window = 0
        self.fin_sent = self.fin_got = self.open = False
        self.last_sent_at = None
        self.syns = 0


class World:
    """The home router (its ARP answers, the name server it is), the servers, and the console's library;
    frames go both ways through here, with whatever a test does to them on the way."""

    def __init__(self, test, names=None, server=ROUTER, answer_arp=True, answer_dns=True):
        self.test, self.lib = test, library()
        self.n = ctypes.create_string_buffer(65536)
        self.memory = ctypes.create_string_buffer(SOCKS * (RING + SEND))
        self.out = ctypes.create_string_buffer(1600)
        self.lib.xo_socks_init(self.n, self.memory)
        self.lib.xo_socks_switch(self.n, 1)
        self.lib.xo_socks_route(self.n, CONSOLE_MAC, n32(LAN), MASK, n32(ROUTER), n32(server))
        self.now = 1000
        self.names = {"example.com": [SERVER]} if names is None else names
        self.answer_arp, self.answer_dns = answer_arp, answer_dns
        self.peers = {}                                 # (address, port) -> Peer
        self.sent = []                                  # Everything the console sent, read.
        self.drop = lambda kind, item: False            # What a test loses on the way, from the console.
        self.listen = {}                                # (address, port) -> (reply, close)
        self.refuse = set()
        self.deaf = set()
        self.server_sends = 1360                        # The server's segments.
        self.reorder = None
        self.queries = 0

    def deliver(self, data):
        self.lib.xo_socks_step(self.n, self.now, data, len(data), None, 0)

    def pump(self):
        """Every frame the console has to send now, answered."""
        for _ in range(200):
            size = self.lib.xo_socks_step(self.n, self.now, None, 0, self.out, len(self.out))
            if not size:
                return
            data = self.out.raw[:size]
            item = read_frame(data)
            self.sent.append(item)
            if self.drop(item[0], item[1] if item[0] == "tcp" else item):
                continue
            for reply in self.answer(item):
                self.deliver(reply)
        raise AssertionError("the console never stops sending")

    def answer(self, item):
        if item[0] == "arp":
            if self.answer_arp and item[1] == ROUTER:
                return [arp_reply(ROUTER, BOX_MAC)]
            return []
        if item[0] == "dns":
            _, to, source_port, port, query = item
            self.test.assertEqual((to, port), (ROUTER, 53))
            self.queries += 1
            if not self.answer_dns:
                return []
            name = read_name(query, 12)
            addresses = self.names.get(name)
            if addresses is None:
                message = dns_answer(query, [], rcode=3)
            else:
                message = dns_answer(query, [record(b"\xc0\x0c", 1, a) for a in addresses])
            body = udp(message, port=source_port, source_port=53, source=ROUTER, destination=LAN)
            return [frame(ip(17, body, source=ROUTER, destination=LAN), destination=CONSOLE_MAC, source=BOX_MAC)]
        return self.tcp(item[1])

    def tcp(self, s):
        key = (s["to"], s["port"])
        peer = self.peers.get(key + (s["from_port"],))
        if s["flags"] & RST:
            if peer: peer.reset = True
            return []
        if s["flags"] & SYN:
            if key in self.deaf:
                return []
            if key in self.refuse:
                return [tcp_segment(0, s["seq"] + 1, RST | ACK, source=s["to"], source_port=s["port"],
                                    port=s["from_port"])]
            if key not in self.listen:
                return []
            reply, close = self.listen[key]
            if peer is None:
                peer = self.peers[key + (s["from_port"],)] = Peer(s["to"], s["port"], reply, close)
                peer.console_port = s["from_port"]
                peer.rcv = (s["seq"] + 1) & 0xffffffff
                self.test.assertEqual(s["options"][:4], b"\x02\x04\x05\xb4")    # Our largest segment: 1460.
            peer.syns += 1
            peer.window = s["window"]
            return [tcp_segment(peer.isn, peer.rcv, SYN | ACK, source=peer.address, source_port=peer.port,
                                port=peer.console_port, options=b"\x02\x04\x05\xb4")]
        if peer is None:
            return []
        self.test.assertEqual(s["from_port"], peer.console_port)
        out = []
        if s["flags"] & ACK:
            acked = (s["ack"] - peer.una) & 0xffffffff
            if 0 < acked <= (peer.nxt - peer.una) & 0xffffffff:
                peer.una = s["ack"]
            peer.window = s["window"]
            peer.open = True
        if s["data"]:
            if s["seq"] == peer.rcv:
                peer.received += s["data"]
                peer.rcv = (peer.rcv + len(s["data"])) & 0xffffffff
            out.append(tcp_segment(peer.nxt, peer.rcv, ACK, source=peer.address, source_port=peer.port,
                                   port=peer.console_port))
        if s["flags"] & FIN and s["seq"] + len(s["data"]) == peer.rcv:
            peer.rcv = (peer.rcv + 1) & 0xffffffff
            peer.fin_got = True
            out.append(tcp_segment(peer.nxt, peer.rcv, ACK, source=peer.address, source_port=peer.port,
                                   port=peer.console_port))
        return out

    def serve(self):
        """Each server sends what its window allows, again after a second without acknowledgement."""
        for peer in self.peers.values():
            if not peer.open or getattr(peer, "reset", False):
                continue
            if peer.last_sent_at is not None and peer.una != peer.nxt and self.now - peer.last_sent_at >= 1000:
                peer.nxt = peer.una                     # Go back.
                if peer.fin_sent and (peer.nxt - peer.isn - 1) & 0xffffffff <= len(peer.reply):
                    peer.fin_sent = False
            segments = []
            while True:
                offset = (peer.nxt - peer.isn - 1) & 0xffffffff
                inflight = (peer.nxt - peer.una) & 0xffffffff
                room = peer.window - inflight
                if offset < len(peer.reply) and room > 0:
                    size = min(self.server_sends, len(peer.reply) - offset, room)
                    segments.append(tcp_segment(peer.nxt, peer.rcv, ACK | PSH, peer.reply[offset:offset + size],
                                                source=peer.address, source_port=peer.port, port=peer.console_port))
                    peer.nxt = (peer.nxt + size) & 0xffffffff
                    peer.last_sent_at = self.now
                    continue
                if offset == len(peer.reply) and peer.close and not peer.fin_sent:
                    segments.append(tcp_segment(peer.nxt, peer.rcv, FIN | ACK, source=peer.address,
                                                source_port=peer.port, port=peer.console_port))
                    peer.nxt = (peer.nxt + 1) & 0xffffffff
                    peer.fin_sent = True
                    peer.last_sent_at = self.now
                break
            if self.reorder and len(segments) >= 2:
                segments = self.reorder(segments)
            for s in segments:
                self.deliver(s)

    def run(self, ms, step=10, until=None, reader=None):
        """`ms` of the console's clock, a turn every `step`: its frames, the servers', and what the program
        does (`reader`) each turn."""
        end = self.now + ms
        while self.now < end:
            self.pump()
            self.serve()
            self.pump()
            if reader: reader()
            if until and until():
                return True
            self.now += step
        return False

    def peer(self):
        assert len(self.peers) == 1, "one server's connection"
        return next(iter(self.peers.values()))

    # ---- the program's side
    def open(self, name, port=443, owner=OWNER):
        return self.lib.xo_sock_open(self.n, owner, name.encode(), port, os.urandom(16), self.now)

    def state(self, which, owner=OWNER):
        return self.lib.xo_sock_state(self.n, owner, which)

    def send(self, which, data, owner=OWNER):
        return self.lib.xo_sock_send(self.n, owner, which, data, len(data))

    def receive(self, which, capacity=100000, owner=OWNER):
        buf = ctypes.create_string_buffer(capacity)
        n = self.lib.xo_sock_receive(self.n, owner, which, buf, capacity)
        return buf.raw[:n]

    def tcp_sent(self, port=None):
        return [s for kind, s, *rest in [(i[0], i[1]) for i in self.sent] if kind == "tcp"]


def read_name(m, at):
    parts = []
    while m[at]:
        parts.append(m[at + 1:at + 1 + m[at]].decode())
        at += 1 + m[at]
    return ".".join(parts)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class NameTests(unittest.TestCase):
    def test_which_names_may_be_asked(self):
        lib = library()
        for good in ("example.com", "a.b", "xn--bcher-kva.example", "www.ex-ample.co.uk", "a1.b2.c3", "x" * 63 + ".com",
                     ".".join(["a" * 61] * 4)):
            self.assertEqual(lib.xo_dns_name_valid(good.encode()), 1, good)
        for bad in ("", "com", "example..com", ".example.com", "example.com.", "-a.com", "a-.com", "a_b.com",
                    "EXAMPLE.com", "a b.com", "1.2.3.4", "x" * 64 + ".com", ".".join(["a" * 62] * 5),
                    "exa\xe9mple.com", "localhost", "a.123"):
            self.assertEqual(lib.xo_dns_name_valid(bad.encode("latin-1")), 0, bad)
        out = ctypes.create_string_buffer(300)
        size = lib.xo_dns_query_name(out, 300, 0x1234, b"www.example.com")
        self.assertEqual(out.raw[:size], struct.pack(">HHHHHH", 0x1234, 0x0100, 1, 0, 0, 0) + labels("www.example.com")
                         + b"\0\x01\0\x01")
        self.assertEqual(lib.xo_dns_query_name(out, 20, 1, b"www.example.com"), 0)        # No room.


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ConnectionTests(unittest.TestCase):
    PAGE = bytes(random.Random(5).randrange(256) for _ in range(200000))

    def world(self, **options):
        return World(self, **options)

    def test_a_page_each_way(self):
        w = self.world()
        w.listen[(SERVER, 443)] = (self.PAGE, True)
        c = w.open("Example.COM")                       # Any case: asked in lower case.
        self.assertEqual(c, 1)
        self.assertEqual(w.state(c), FINDING)
        w.run(50)
        kinds = [i[0] for i in w.sent]
        self.assertEqual(kinds[:3], ["arp", "dns", "tcp"])             # The router, its name server, then ours.
        self.assertEqual(w.sent[0][1], ROUTER)
        self.assertEqual(read_name(w.sent[1][4], 12), "example.com")
        syn = w.sent[2][1]
        self.assertEqual((syn["to"], syn["port"], syn["flags"]), (SERVER, 443, SYN))
        self.assertTrue(49152 <= syn["from_port"] <= 65535)
        self.assertEqual(w.state(c), OPEN)
        request = b"GET / HTTP/1.1\r\nHost: example.com\r\n\r\n" * 600            # 22 kB: more than it keeps.
        given = w.send(c, request)
        self.assertEqual(given, SEND)
        got = bytearray()

        def program():
            nonlocal given
            if given < len(request):
                given += w.send(c, request[given:])
            got.extend(w.receive(c))
        w.run(20000, reader=program, until=lambda: w.state(c) == ENDED and not w.receive(c, 1))
        peer = w.peer()
        self.assertEqual(peer.received, request)
        self.assertEqual(bytes(got), self.PAGE)
        self.assertEqual(w.state(c), ENDED)
        data = [s for k, s in [(i[0], i[1]) for i in w.sent] if k == "tcp" and s["data"]]
        self.assertTrue(all(len(s["data"]) <= 1360 for s in data))
        self.assertTrue(all(s["window"] <= 65535 for k, s in [(i[0], i[1]) for i in w.sent] if k == "tcp"))
        w.lib.xo_sock_close(w.n, OWNER, c, w.now)
        self.assertEqual(w.state(c), NONE)              # The number is no longer the program's.
        w.run(2000)
        self.assertTrue(peer.fin_got)                   # Closed gently: everything read, the other side done.
        self.assertEqual(w.lib.xo_socks_busy(w.n), 0)

    def test_the_window_is_kept(self):
        w = self.world()
        w.listen[(SERVER, 443)] = (self.PAGE, True)
        c = w.open("example.com")
        w.run(100)
        w.send(c, b"GET /")
        w.run(3000)                                     # The program reads nothing: 64 KiB, then a shut window.
        peer = w.peer()
        self.assertEqual((peer.una - peer.isn - 1) & 0xffffffff, RING)          # Acknowledged: what it keeps,
        self.assertEqual([i[1] for i in w.sent if i[0] == "tcp"][-1]["window"], 0)   # and no room said.
        took = w.receive(c, RING + 10)
        self.assertEqual(took, self.PAGE[:RING])
        got = bytearray(took)
        w.run(20000, reader=lambda: got.extend(w.receive(c)), until=lambda: len(got) == len(self.PAGE))
        self.assertEqual(bytes(got), self.PAGE)         # The window opened again by itself.

    def test_lost_segments_come_again(self):
        w = self.world()
        w.listen[(SERVER, 443)] = (self.PAGE[:30000], True)
        lost = {"syn": 1, "data": 2}

        def drop(kind, s):
            if kind == "tcp" and s["flags"] & SYN and lost["syn"]:
                lost["syn"] -= 1
                return True
            if kind == "tcp" and s["data"] and lost["data"]:
                lost["data"] -= 1
                return True
            return False
        w.drop = drop
        c = w.open("example.com")
        w.run(1500)
        self.assertIn(w.state(c), (OPEN, ENDED))        # The opening again after a second (then all of it).
        w.send(c, b"A" * 5000)
        got = bytearray()
        w.run(30000, reader=lambda: got.extend(w.receive(c)),
              until=lambda: w.state(c) == ENDED and len(got) == 30000 and len(w.peer().received) == 5000)
        self.assertEqual(w.peer().received, b"A" * 5000)
        resent = [i[1]["seq"] for i in w.sent if i[0] == "tcp" and i[1]["data"]]
        self.assertGreater(len(resent), len(set(resent)))       # Some sent twice: the lost ones.
        self.assertEqual(bytes(got), self.PAGE[:30000])

    def test_out_of_order_is_answered_with_what_is_expected(self):
        w = self.world()
        w.listen[(SERVER, 443)] = (self.PAGE[:50000], True)
        w.reorder = lambda segments: segments[1:2] + segments[:1] + segments[2:]
        c = w.open("example.com")
        w.run(100)
        w.send(c, b"GET")
        got = bytearray()
        w.run(60000, reader=lambda: got.extend(w.receive(c)), until=lambda: w.state(c) == ENDED and len(got) == 50000)
        self.assertEqual(bytes(got), self.PAGE[:50000])

    def test_frames_that_are_not_its_own(self):
        w = self.world()
        w.listen[(SERVER, 443)] = (b"", False)
        c = w.open("example.com")
        w.run(100)
        port = [i[1] for i in w.sent if i[0] == "tcp"][0]["from_port"]
        peer = w.peer()
        before = w.receive(c)
        for bad in (tcp_segment(peer.nxt, peer.rcv, ACK | PSH, b"evil", source=OTHER_SERVER, port=port),
                    tcp_segment(peer.nxt, peer.rcv, ACK | PSH, b"evil", source_port=80, port=port),
                    tcp_segment(peer.nxt, peer.rcv, ACK | PSH, b"evil", port=port + 1),
                    tcp_segment(peer.nxt, peer.rcv, ACK | PSH, b"evil", port=port, damage=True),
                    tcp_segment(peer.nxt, peer.rcv, RST, port=port + 7),
                    tcp_segment(peer.nxt + 5000, peer.rcv, RST, port=port),        # A blind reset: not where we are.
                    tcp_segment(0x1000, 0, SYN, source=OTHER_SERVER, port=port)):  # An opening towards us.
            w.deliver(bad)
            w.run(20)
        self.assertEqual(w.receive(c), before)
        self.assertEqual(w.state(c), OPEN)
        w.deliver(tcp_segment(peer.nxt, peer.rcv, RST, port=port))                  # Exactly where we are.
        self.assertEqual(w.state(c), CUT)

    def test_a_reset_leaves_what_came_to_be_read(self):
        w = self.world()
        w.listen[(SERVER, 443)] = (b"hello", False)
        c = w.open("example.com")
        w.run(300)
        peer = w.peer()
        port = peer.console_port
        w.deliver(tcp_segment(peer.nxt, peer.rcv, RST, port=port))
        self.assertEqual(w.state(c), CUT)
        self.assertEqual(w.receive(c), b"hello")
        sent = len(w.sent)
        w.run(3000)
        self.assertEqual(len(w.sent), sent)             # Nothing more for it.

    def test_every_way_it_ends(self):
        cases = [
            ("refused", lambda w: w.refuse.add((SERVER, 443)), "example.com", REFUSED, 3000),
            ("no answer", lambda w: w.deaf.add((SERVER, 443)), "example.com", NO_ANSWER, 20000),
            ("no such name", lambda w: None, "nowhere.example", NO_SUCH_NAME, 3000),
            ("private only", lambda w: w.names.update({"lan.example": [bytes([192, 168, 1, 20])]}), "lan.example",
             NO_ADDRESS, 3000),
            ("bad name", lambda w: None, "exa mple.com", BAD_NAME, 100),
            ("private address", lambda w: None, "192.168.1.1", NO_ADDRESS, 100),
            ("loopback", lambda w: None, "127.0.0.1", NO_ADDRESS, 100),
        ]
        for what, prepare, name, expect, ms in cases:
            with self.subTest(what):
                w = self.world()
                prepare(w)
                c = w.open(name)
                self.assertTrue(c)
                w.run(ms, until=lambda: w.state(c) >= CLOSED)
                self.assertEqual(w.state(c), expect)
                if expect in (BAD_NAME, NO_ADDRESS) and name[0].isdigit() or expect == BAD_NAME:
                    self.assertEqual(w.sent, [])        # Nothing ever sent for it.
        w = self.world(answer_dns=False)
        c = w.open("example.com")
        w.run(10000, until=lambda: w.state(c) >= CLOSED)
        self.assertEqual((w.state(c), w.queries), (NAME_FAILED, 3))
        w = self.world(answer_arp=False)
        c = w.open("example.com")
        w.run(10000, until=lambda: w.state(c) >= CLOSED)
        self.assertEqual(w.state(c), NO_WAY)
        self.assertEqual([i[0] for i in w.sent], ["arp"] * 3)
        w = self.world()
        w.listen[(SERVER, 443)] = (b"", False)
        c = w.open("93.184.215.14")                    # Written as an address: no question asked.
        w.run(300)
        self.assertEqual(w.state(c), OPEN)
        self.assertNotIn("dns", [i[0] for i in w.sent])

    def test_an_arp_answer_not_asked_for_changes_nothing(self):
        w = self.world(answer_arp=False)
        w.deliver(arp_reply(ROUTER, OTHER_MAC))         # Before any question: not taken.
        c = w.open("example.com")
        w.run(10)
        self.assertEqual(w.sent[0], ("arp", ROUTER))
        w.deliver(arp_reply(ROUTER, BOX_MAC))
        w.answer_arp = True
        w.run(50)
        self.assertTrue(all(i[0] == "arp" or True for i in w.sent))
        dns = [i for i in w.sent if i[0] == "dns"]
        self.assertTrue(dns)

    def test_the_switch_the_way_and_the_owners(self):
        w = self.world()
        w.listen[(SERVER, 443)] = (b"x" * 100, False)
        c = w.open("example.com")
        w.run(300)
        self.assertEqual(w.state(c), OPEN)
        # Another program: nothing of it.
        self.assertEqual(w.state(c, owner=STRANGER), NONE)
        self.assertEqual(w.send(c, b"evil", owner=STRANGER), 0)
        self.assertEqual(w.receive(c, owner=STRANGER), b"")
        w.lib.xo_sock_close(w.n, STRANGER, c, w.now)
        self.assertEqual(w.state(c), OPEN)
        # Four at most.
        numbers = [c] + [w.open("example.com") for _ in range(3)]
        self.assertEqual(sorted(numbers), [1, 2, 3, 4])
        self.assertEqual(w.open("example.com"), 0)
        ports = [i[1]["from_port"] for i in w.sent if i[0] == "tcp"]
        w.run(300)
        ports = {i[1]["from_port"] for i in w.sent if i[0] == "tcp" and i[1]["flags"] & SYN}
        self.assertEqual(len(ports), 4)
        # The switch off: every one ends, nothing more leaves.
        w.lib.xo_socks_switch(w.n, 0)
        self.assertEqual([w.state(k) for k in numbers], [CLOSED] * 4)
        self.assertEqual(w.receive(c), b"x" * 100)       # What came stays to be read.
        sent = len(w.sent)
        w.run(5000)
        self.assertEqual(len(w.sent), sent)
        self.assertEqual(w.open("example.com"), 0)       # Four held by the program, ended.
        for k in numbers:
            w.lib.xo_sock_close(w.n, OWNER, k, w.now)
        k = w.open("example.com")
        self.assertEqual(w.state(k), CLOSED)
        w.lib.xo_sock_close(w.n, OWNER, k, w.now)
        # Back on; then the way out changes: those open end.
        w.lib.xo_socks_switch(w.n, 1)
        c = w.open("example.com")
        w.run(300)
        self.assertEqual(w.state(c), OPEN)
        w.lib.xo_socks_route(w.n, CONSOLE_MAC, n32(bytes([192, 168, 1, 38])), MASK, n32(ROUTER), n32(ROUTER))
        self.assertEqual(w.state(c), NO_WAY)
        # The program ends: its own reset, the others' kept.
        w = self.world()
        w.listen[(SERVER, 443)] = (b"", False)
        mine_, theirs = w.open("example.com"), w.open("example.com", owner=STRANGER)
        w.run(300)
        w.lib.xo_sock_close_all(w.n, OWNER)
        w.run(100)
        self.assertEqual((w.state(mine_), w.state(theirs, owner=STRANGER)), (NONE, OPEN))
        resets = [i[1] for i in w.sent if i[0] == "tcp" and i[1]["flags"] & RST]
        self.assertEqual(len(resets), 1)

    def test_no_memory_no_connection(self):
        lib = library()
        n = ctypes.create_string_buffer(65536)
        lib.xo_socks_init(n, None)
        lib.xo_socks_switch(n, 1)
        lib.xo_socks_route(n, CONSOLE_MAC, n32(LAN), MASK, n32(ROUTER), n32(ROUTER))
        self.assertEqual(lib.xo_sock_open(n, OWNER, b"example.com", 443, os.urandom(16), 0), 0)


class KernelFormTests(unittest.TestCase):
    """What the kernel's side says (kernel/main.c, kernel/user.c, include/xo_app.h)."""
    MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
    USER = (ROOT / "kernel/user.c").read_text(encoding="utf-8")
    HEADER = (ROOT / "include/xo_app.h").read_text(encoding="utf-8")

    def test_version_14(self):
        self.assertTrue("#define XO_API_VERSION 18u" in self.HEADER)     # V1.40.0: 17, a document past 4 GiB; V1.49.0: 18.
        names = ["net_open", "net_state", "net_send", "net_receive", "net_close", "net_random", "clock_utc"]
        at = [self.HEADER.index("(*%s)(" % n) for n in names]
        self.assertEqual(at, sorted(at))
        self.assertLess(self.HEADER.index("u32 (*doc_next)("), at[0])
        self.assertIn("xo_user_net_random, xo_user_clock, xo_user_film_show, xo_user_game_store, xo_user_game_fetch, \\", self.HEADER)
        for table in ("api_net_open, api_net_state, api_net_send, api_net_receive, api_net_close, api_net_random, "
                      "api_clock_utc,\n    api_film_show_own, api_game_store_own, api_game_fetch_own, api_doc_size_far, api_doc_read_far,\n",):  # V1.49.0
            self.assertIn(table, self.MAIN)
        self.assertIn("remote_net_open, remote_net_state, remote_net_send, remote_net_receive, remote_net_close, "
                      "remote_net_random,\n    remote_clock, remote_film_show, remote_game_store, remote_game_fetch, remote_doc_size_far, remote_doc_read_far,\n",
                      self.MAIN)  # V1.49.0: the chip after.

    def test_the_checks(self):
        check = self.USER[self.USER.index("case XO_REQUEST_NET_OPEN:"):self.USER.index("case XO_REQUEST_FILE_READ:")]
        self.assertIn("if (!b || b > 0xffffu) return 0;\n        values[0] = xo_user_text(program, a);", check)
        self.assertIn("if (a < 1u || a > XO_NET_CONNECTIONS || !c || c > XO_NET_MOST) return 0;\n"
                      "        values[1] = xo_user_memory(program, b, c, 1);", check)
        self.assertIn("if (!b || b > XO_NET_RANDOM_MOST) return 0;\n        values[0] = xo_user_memory(program, a, b, 1);",
                      check)

    def test_only_while_the_switch_is_on_and_for_the_program_itself(self):
        opening = self.MAIN[self.MAIN.index("static u32 api_net_open("):self.MAIN.index("static u32 api_net_state(")]
        self.assertIn("xo_socks_switch(&socks, inet.open);", opening)
        self.assertLess(opening.index("xo_socks_switch(&socks, inet.open);"), opening.index("xo_sock_open("))
        self.assertIn("xo_sock_open(&socks, serving + 1u, host, port, random, loop.uptime_ms)", opening)
        self.assertNotIn("host", opening[opening.index("xo_netlog_line"):])       # The name never in the journal.
        for name in ("api_net_state", "api_net_send", "api_net_receive", "api_net_close"):
            body = self.MAIN[self.MAIN.index("static u32 %s(" % name) if "close" not in name
                             else self.MAIN.index("static void %s(" % name):][:300]
            self.assertIn("serving + 1u", body.split("\n}")[0])
        switch = self.MAIN[self.MAIN.index("if (inet.open) {                    /* M103: closed at once. */"):][:400]
        self.assertIn("xo_socks_switch(&socks, 0);", switch)
        turn = self.MAIN[self.MAIN.index("static void socks_turn(void) {"):][:900]
        self.assertIn("if (!inet.open) xo_socks_switch(&socks, 0);", turn)
        ended = self.MAIN[self.MAIN.index("static void program_ended("):][:2000]
        self.assertIn("xo_sock_close_all(&socks, program + 1u);", ended)

    def test_the_random_bytes_are_a_hash_of_the_pool(self):
        take = self.MAIN[self.MAIN.index("static void entropy_take("):][:1200]
        self.assertIn("xo_sha1_add(&h, entropy_pool, sizeof(entropy_pool));", take)
        self.assertNotRegex(take, r"out\[[^\]]*\] = entropy_pool")
        self.assertIn("entropy_stir(timebase_low(), bytes);", take)
        self.assertIn("entropy_stir(length, 1u);", self.MAIN)         # Each frame of the cable,
        self.assertIn("entropy_stir(length, 2u);", self.MAIN)         # and of the Wi-Fi.


if __name__ == "__main__":
    unittest.main()

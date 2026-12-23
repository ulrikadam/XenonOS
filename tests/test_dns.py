"""The way out of the home network (M103), executed on Windows x64: the one
name the kernel may ask for (kernel/dns.c), the lookup through the home
router (kernel/inet.c) and the frames it needs (kernel/net.c). Name server
answers, ARP answers and datagrams are built here independently, from RFC
1035, 826 and 768."""
import ctypes
import os
import random
import struct
import subprocess
import unittest
from native_video import EXPORTS, ROOT, find_zig, load_renderer
from test_net import BROADCAST, checksum, frame, ip, udp

IGNORED, FOUND, NO_SUCH_NAME, NO_ADDRESS, FAILED = range(5)
IDLE, FINDING_HOP, ASKING, DONE = range(4)
(PENDING, I_FOUND, I_NO_SUCH_NAME, I_NO_ADDRESS, I_SERVER_FAILED, I_NO_ANSWER, I_NO_HOP, I_NO_ROUTE, I_NO_SERVER,
 I_NOT_ALLOWED, I_CLOSED) = range(11)
NAME = "gnudb.gnudb.org"
CONSOLE_MAC, BOX_MAC, OTHER_MAC = bytes.fromhex("0a0b0c0d0e0f"), bytes.fromhex("3c52820a0b0c"), bytes.fromhex("0e1e2e3e4e5e")
LAN, ROUTER, OTHER = bytes([192, 168, 1, 37]), bytes([192, 168, 1, 1]), bytes([192, 168, 1, 99])
REMOTE, GNUDB = bytes([9, 9, 9, 9]), bytes([51, 15, 20, 30])
MASK, PORT, ID = 0xffffff00, 50123, 0x4d2e


def n32(address):
    return int.from_bytes(address, "big")


class Tcp(ctypes.Structure):                  # include/tcp.h (M104)
    _fields_ = ([("state", ctypes.c_uint32), ("result", ctypes.c_uint32), ("mac", ctypes.c_uint8 * 6),
                 ("hop_mac", ctypes.c_uint8 * 6)]
                + [(name, ctypes.c_uint32) for name in ("address", "peer", "port", "peer_port", "iss", "una", "nxt",
                                                         "rcv", "tries", "sent_at", "started_at", "request_bytes",
                                                         "received", "peer_closed")]
                + [("request", ctypes.c_uint8 * 256), ("data", ctypes.c_uint8 * 8192)])


class HttpAnswer(ctypes.Structure):           # include/http.h (M104)
    _fields_ = [("status", ctypes.c_uint32), ("headers_done", ctypes.c_uint32), ("body_bytes", ctypes.c_uint32),
                ("line_bytes", ctypes.c_uint32), ("line", ctypes.c_char * 65)]


class Inet(ctypes.Structure):
    _fields_ = ([("open", ctypes.c_uint32), ("mac", ctypes.c_uint8 * 6), ("hop_mac", ctypes.c_uint8 * 6)]
                + [(name, ctypes.c_uint32) for name in ("address", "server", "hop", "id", "port", "state", "result",
                                                         "tries", "sent_at", "started_at", "took_ms", "found")]
                + [("name", ctypes.c_char * 64)]
                + [(name, ctypes.c_uint32) for name in ("router", "fetch", "tcp_port", "iss", "named_ms")]
                + [("path", ctypes.c_char * 64), ("tcp", Tcp), ("page", HttpAnswer)]
                + [(name, ctypes.c_uint32) for name in ("timing", "ntp_port", "nonce0", "nonce1", "seconds", "fraction")])


def labels(name):
    return b"".join(bytes([len(part)]) + part.encode() for part in name.split(".")) + b"\0"


def question(name=NAME, kind=1):
    return labels(name) + struct.pack(">HH", kind, 1)


def record(owner, kind, data, rclass=1, ttl=300):
    owner = owner if isinstance(owner, bytes) else labels(owner)
    return owner + struct.pack(">HHIH", kind, rclass, ttl, len(data)) + data


def answer(number=ID, records=(), rcode=0, flags=0x8180, asked=None, count=None, questions=1):
    """A name server's answer, built here: header, our question echoed, records."""
    asked = question() if asked is None else asked
    return struct.pack(">HHHHHH", number, flags | rcode, questions, len(records) if count is None else count, 0, 0) \
        + asked + b"".join(records)


QUESTION_NAME = b"\xc0\x0c"                 # A pointer to the question's name.


def arp_question(target, mac=CONSOLE_MAC, address=LAN):
    return BROADCAST + mac + b"\x08\x06" + struct.pack(">HHBBH6s4s6s4s", 1, 0x0800, 6, 4, 1, mac, address, bytes(6),
                                                        target)


def arp_reply(sender, sender_mac, to=LAN, to_mac=CONSOLE_MAC, operation=2):
    return to_mac + sender_mac + b"\x08\x06" + struct.pack(">HHBBH6s4s6s4s", 1, 0x0800, 6, 4, operation, sender_mac,
                                                          sender, to_mac, to)


def dns_frame(message, source=ROUTER, source_port=53, port=PORT, to=LAN, source_mac=BOX_MAC, damage=False):
    body = udp(message, port=port, source_port=source_port, source=source, destination=to, damage=damage)
    return frame(ip(17, body, source=source, destination=to), destination=CONSOLE_MAC, source=source_mac)


def the_question(number=ID):
    return struct.pack(">HHHHHH", number, 0x0100, 1, 0, 0, 0) + question()


def read_query(data, hop_mac=BOX_MAC, server=ROUTER):
    """The question as sent: checked layer by layer; returns its payload."""
    assert len(data) >= 42 and data[:6] == hop_mac and data[6:12] == CONSOLE_MAC and data[12:14] == b"\x08\x00", \
        "the question's frame"
    header = data[14:34]
    assert checksum(header) == 0 and header[9] == 17 and header[8] == 64, "the question's IP header"
    assert (header[12:16], header[16:20]) == (LAN, server), "the question's addresses"
    body = data[34:]
    assert struct.unpack(">HHH", body[:6]) == (PORT, 53, len(body)), "the question's ports"
    assert checksum(LAN + server + struct.pack(">BBH", 0, 17, len(body)) + body) == 0, "the question's checksum"
    return body[8:]


def run_dns_rules(lib):
    """Every rule of the names, in one go (AssertionError: the rule broken)."""
    for name, allowed in ((b"gnudb.gnudb.org", 1), (b"GNUDB.GNUDB.ORG", 0), (b"gnudb.gnudb.org.", 0),
                          (b"gnudb.gnudb.org.example.com", 0), (b"example.com", 0), (b"gnudb.org", 0), (b"", 0)):
        assert lib.xo_dns_allowed(name) == allowed, "a name off the list allowed: %r" % name
    out = ctypes.create_string_buffer(b"\xa5" * 100, 100)
    size = lib.xo_dns_query(out, 100, ID, NAME.encode())
    assert out.raw[:size] == the_question(), "the question"
    assert lib.xo_dns_query(out, 100, ID, b"example.com") == 0, "a name off the list asked"

    def read(message, number=ID):
        address = ctypes.c_uint32(77)
        code = lib.xo_dns_answer(message, len(message), number, NAME.encode(), ctypes.byref(address))
        return code, address.value
    good = answer(records=[record(QUESTION_NAME, 1, GNUDB)])
    assert read(good) == (FOUND, n32(GNUDB)), "a plain answer"
    assert read(good, ID + 1)[0] == IGNORED, "another number taken"
    assert read(answer(records=[record(QUESTION_NAME, 1, GNUDB)], asked=question("example.com")))[0] == IGNORED, \
        "another question's answer taken"
    assert read(answer(records=[record(QUESTION_NAME, 1, bytes([192, 168, 1, 5]))]))[0] == NO_ADDRESS, \
        "a private address taken"
    assert read(answer(records=[record(QUESTION_NAME, 1, GNUDB)], flags=0x8380))[0] == FAILED, "a cut answer used"
    assert read(answer(records=[record("other.example.com", 1, GNUDB)]))[0] == NO_ADDRESS, \
        "an address for another name taken"
    chain = answer(records=[record(QUESTION_NAME, 5, labels("cdn.example.net")),
                            record("cdn.example.net", 1, GNUDB)])
    assert read(chain) == (FOUND, n32(GNUDB)), "an alias not followed"
    assert read(answer(rcode=3))[0] == NO_SUCH_NAME and read(answer(rcode=2))[0] == FAILED, "the server's verdicts"


def run_inet_rules(lib):
    """Every rule of the lookup, in one go (AssertionError: the rule broken)."""
    n = Inet()
    out = ctypes.create_string_buffer(b"\xa5" * 1602, 1602)

    def step(now, data=None):
        size = lib.xo_inet_step(ctypes.byref(n), now, data, len(data) if data else 0, out, 1600)
        assert size <= 1600 and out.raw[1600:] == b"\xa5\xa5", "written past the room given"
        return out.raw[:size]

    def lookup(server=ROUTER, router=ROUTER, name=NAME.encode(), port=PORT, address=LAN, mask=MASK, now=1000):
        return lib.xo_inet_lookup(ctypes.byref(n), CONSOLE_MAC, n32(address), mask, n32(router), n32(server), name,
                                  ID, port, now)
    assert lookup() == I_CLOSED and step(1000) == b"", "the switch ignored"
    lib.xo_inet_open(ctypes.byref(n))
    assert lookup(name=b"example.com") == I_NOT_ALLOWED and step(1000) == b"", "a name off the list looked up"
    assert lookup(address=bytes(4)) == I_NO_ROUTE and lookup(port=53) == I_NO_ROUTE, "no way out taken"
    assert lookup(server=bytes(4)) == I_NO_SERVER, "no name server taken"
    assert lookup(server=REMOTE, router=bytes([10, 0, 0, 1])) == I_NO_ROUTE, "a router off the home network taken"
    # The router is the name server: its hardware address asked, then the question.
    assert lookup() == PENDING and n.state == FINDING_HOP
    assert step(1000) == arp_question(ROUTER), "the ARP question"
    assert step(1500) == b"", "the ARP question asked again too soon"
    assert step(1600, arp_reply(OTHER, OTHER_MAC)) == b"", "an ARP answer from anyone taken"
    assert step(1600, arp_reply(ROUTER, BOX_MAC, to=OTHER)) == b"", "an ARP answer to anyone taken"
    sent = step(1700, arp_reply(ROUTER, BOX_MAC))
    assert read_query(sent) == the_question(), "the question sent"
    good = answer(records=[record(QUESTION_NAME, 1, GNUDB)])
    for wrong, why in ((dns_frame(good, source=OTHER), "an answer from anyone taken"),
                       (dns_frame(good, source_port=5353), "an answer from another port taken"),
                       (dns_frame(good, port=PORT + 1), "a datagram for another port taken"),
                       (dns_frame(good, damage=True), "a damaged answer taken"),
                       (dns_frame(answer(ID + 1, [record(QUESTION_NAME, 1, GNUDB)])), "another number taken")):
        assert step(1800, wrong) == b"" and n.state == ASKING, why
    step(1900, dns_frame(good))
    assert (n.state, n.result, n.found, n.took_ms) == (DONE, I_FOUND, n32(GNUDB), 900), "the answer"
    assert step(9000) == b"", "something sent once over"
    # Three ARP questions a second apart, then given up.
    lookup(now=0)
    sends = [t for t in range(0, 4001, 250) if step(t)]
    assert sends == [0, 1000, 2000] and n.result == I_NO_HOP, "the ARP tries: %r" % sends
    # The question three times, two seconds apart, then given up.
    lookup(now=0)
    step(0)
    read_query(step(1, arp_reply(ROUTER, BOX_MAC)))
    sends = [t for t in range(1, 8002, 500) if step(t)]
    assert sends == [2001, 4001] and n.result == I_NO_ANSWER, "the question's tries: %r" % sends
    # A name server beyond the router: the router's address asked, the question sent through it.
    assert lookup(server=REMOTE, now=0) == PENDING, "the router skipped"
    assert step(0) == arp_question(ROUTER), "the router skipped"
    assert read_query(step(1, arp_reply(ROUTER, BOX_MAC)), server=REMOTE) == the_question(), "the question's way"
    step(2, dns_frame(good, source=REMOTE))
    assert (n.result, n.found) == (I_FOUND, n32(GNUDB)), "the answer from beyond the router"
    # Closed: everything forgotten, nothing sent.
    lookup(now=0)
    lib.xo_inet_close(ctypes.byref(n))
    assert bytes(n) == bytes(ctypes.sizeof(Inet)), "closing leaves the route"
    assert step(5000) == b"", "something sent once closed"


# Rules taken out one at a time: each must be noticed. (Faults that would loop forever are left out.)
FAULTS = [
    ("kernel/dns.c", "a name off the list asked", "    if (!out || !xo_dns_allowed(name)) return 0;",
     "    if (!out || !name) return 0;"),
    ("kernel/dns.c", "another number taken", "    if (be16(m) != (id & 0xffffu) || !(m[2] & 0x80u)",
     "    if (!(m[2] & 0x80u)"),
    ("kernel/dns.c", "another question's answer taken",
     "    if (!read_name(m, length, 12, owner, &after) || !same_text(owner, name)) return XO_DNS_IGNORED;",
     "    if (!read_name(m, length, 12, owner, &after)) return XO_DNS_IGNORED;"),
    ("kernel/dns.c", "a private address taken",
     "            } else if (type == 1u && size == 4u && xo_dns_public(be32(m + at))) {",
     "            } else if (type == 1u && size == 4u) {"),
    ("kernel/dns.c", "a cut answer used", "    if (m[2] & 0x02u) return XO_DNS_FAILED;             /* Cut short: never used. */\n", ""),
    ("kernel/dns.c", "an address for another name taken", "        if (kind == 1u && same_text(owner, wanted)) {",
     "        if (kind == 1u) {"),
    ("kernel/dns.c", "an alias not followed",
     "                if (++aliases > ALIASES_MOST || !read_name(m, length, at, wanted, &unused)) return XO_DNS_IGNORED;",
     "                if (++aliases > ALIASES_MOST) return XO_DNS_IGNORED;"),
    ("kernel/inet.c", "the switch ignored", "    if (!open) return refuse(n, XO_INET_CLOSED);\n", ""),
    ("kernel/inet.c", "a name off the list looked up", "    if (!xo_dns_allowed(name)) return refuse(n, XO_INET_NOT_ALLOWED);\n", ""),
    ("kernel/inet.c", "an ARP answer from anyone taken",
     "            if (!xo_net_arp_answer(frame, length, n->mac, n->address, &sender, mac) || sender != wanted) return 0;",
     "            if (!xo_net_arp_answer(frame, length, n->mac, n->address, &sender, mac)) return 0;"),
    ("kernel/inet.c", "an answer from anyone taken",
     "        if (!bytes || from != n->server || from_port != XO_DNS_PORT) return 0;",
     "        if (!bytes || from_port != XO_DNS_PORT) return 0;"),
    ("kernel/inet.c", "an answer from another port taken",
     "        if (!bytes || from != n->server || from_port != XO_DNS_PORT) return 0;",
     "        if (!bytes || from != n->server) return 0;"),
    ("kernel/inet.c", "the router skipped", "    u32 hop = (server & mask) == (address & mask) ? server : router;",
     "    u32 hop = server;"),
    ("kernel/inet.c", "no end to the tries", "    if (n->tries >= XO_INET_TRIES) {", "    if (n->tries >= 0xffffffffu) {"),
    ("kernel/inet.c", "asked again too soon", "    if (n->tries && now_ms - n->sent_at < wait) return 0;",
     "    if (n->tries && now_ms - n->sent_at < wait / 1000u) return 0;"),
    ("kernel/inet.c", "closing leaves the route", "    if (n) forget(n);", "    if (n) n->open = 0;"),
    ("kernel/net.c", "an ARP answer to anyone taken", "    if (be32(a + 24) != address || (a[8] & 1u)) return 0;",
     "    if (a[8] & 1u) return 0;"),
    ("kernel/net.c", "a damaged answer taken",
     "        if (fold(add(sum, udp, udp_bytes)) != 0u) return 0;\n    }\n    *from = be32(ip + 12);",
     "        (void)sum;\n    }\n    *from = be32(ip + 12);"),
    ("kernel/net.c", "a datagram for another port taken",
     "    if (udp_bytes <= 8u || udp_bytes > total - header || be16(udp + 2) != port) return 0;",
     "    if (udp_bytes <= 8u || udp_bytes > total - header) return 0;"),
]
FAULT_EXPORTS = ("xo_dns_allowed", "xo_dns_query", "xo_dns_answer", "xo_inet_open", "xo_inet_close", "xo_inet_lookup", "xo_inet_fetch",
                 "xo_inet_step")
_built = 0


def build(change=None, exports=FAULT_EXPORTS):
    """kernel/net.c, dns.c and inet.c, perhaps with one rule taken out, as a library of their own."""
    global _built
    _built += 1
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    objects = []
    for path in ("kernel/net.c", "kernel/dns.c", "kernel/inet.c", "kernel/tcp.c", "kernel/http.c"):
        text = (ROOT / path).read_text(encoding="utf-8")
        if change and change[0] == path:
            assert text.count(change[1]) == 1, change[1]
            text = text.replace(change[1], change[2])
        source = out / ("inet%d-%s" % (_built, path.split("/")[1]))
        source.write_text(text, encoding="utf-8", newline="\n")
        obj = source.with_suffix(".obj")
        result = subprocess.run([find_zig(), "clang", "--target=x86_64-pc-windows-msvc", "-ffreestanding",
                                 "-fno-builtin", "-fno-stack-protector", "-nostdinc", "-std=c11", "-O2", "-Wall",
                                 "-Wextra", "-Wshadow", "-Werror", "-Wno-unused-parameter", "-Wno-unused-variable",
                                 "-I", str(ROOT / "include"), "-c", str(source),
                                 "-o", str(obj)], capture_output=True, text=True)
        assert not result.returncode, result.stderr[-3000:]
        objects.append(str(obj))
    dll = out / ("inet%d.dll" % _built)
    result = subprocess.run([find_zig(), "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64",
                             "/out:" + str(dll), *("/export:" + e for e in exports), *objects],
                            capture_output=True, text=True)
    assert not result.returncode, result.stdout[-3000:] + result.stderr[-3000:]
    lib = ctypes.CDLL(str(dll))
    for e in exports:
        function = getattr(lib, e)
        function.restype, function.argtypes = EXPORTS[e]
    return lib


def scenario(lib):
    try:
        run_dns_rules(lib)
        run_inet_rules(lib)
    except AssertionError as broken:
        return str(broken) or "a rule broken"
    return None


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class DnsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def read(self, message, number=ID, name=NAME):
        address = ctypes.c_uint32(77)
        code = self.lib.xo_dns_answer(message, len(message), number, name.encode(), ctypes.byref(address))
        return code, address.value

    def test_every_rule_holds(self):
        self.assertIsNone(scenario(self.lib))

    def test_the_question_and_its_room(self):
        out = ctypes.create_string_buffer(b"\xa5" * 100, 100)
        self.assertEqual(self.lib.xo_dns_query(out, 33, 0xbeef, NAME.encode()), 33)
        self.assertEqual(out.raw[:33], the_question(0xbeef))
        self.assertEqual(out.raw[33:], b"\xa5" * 67)
        self.assertEqual(self.lib.xo_dns_query(out, 32, 0xbeef, NAME.encode()), 0)
        self.assertEqual(self.lib.xo_dns_query(None, 100, 1, NAME.encode()), 0)
        self.assertEqual(self.lib.xo_dns_query(out, 100, 1, None), 0)
        self.assertEqual(self.lib.xo_dns_allowed(None), 0)

    def test_answers_read_as_the_server_wrote_them(self):
        spelled = answer(asked=question("GnUdB.gNuDb.OrG"), records=[record(QUESTION_NAME, 1, GNUDB)])
        self.assertEqual(self.read(spelled), (FOUND, n32(GNUDB)))               # Letters in any case.
        plain = answer(records=[record(NAME, 1, GNUDB)])                        # Without a pointer.
        self.assertEqual(self.read(plain), (FOUND, n32(GNUDB)))
        first_private = answer(records=[record(QUESTION_NAME, 1, bytes([10, 1, 2, 3])),
                                        record(QUESTION_NAME, 1, GNUDB)])
        self.assertEqual(self.read(first_private), (FOUND, n32(GNUDB)))
        other_kinds = answer(records=[record(QUESTION_NAME, 28, bytes(16)), record(QUESTION_NAME, 16, b"\x03abc"),
                                      record(QUESTION_NAME, 1, GNUDB, rclass=3), record(QUESTION_NAME, 1, GNUDB)])
        self.assertEqual(self.read(other_kinds), (FOUND, n32(GNUDB)))
        self.assertEqual(self.read(answer()), (NO_ADDRESS, 0))                  # Nothing in it.
        for rcode, code in ((1, FAILED), (2, FAILED), (3, NO_SUCH_NAME), (5, FAILED)):
            self.assertEqual(self.read(answer(rcode=rcode)), (code, 0), rcode)

    def test_aliases(self):
        hops = ["a%d.example.net" % i for i in range(10)]

        def chain(count):
            records, owner = [], NAME
            for name in hops[:count]:
                records.append(record(owner, 5, labels(name)))
                owner = name
            records.append(record(owner, 1, GNUDB))
            return answer(records=records)
        self.assertEqual(self.read(chain(8)), (FOUND, n32(GNUDB)))
        self.assertEqual(self.read(chain(9))[0], IGNORED)                      # Too many: never followed further.
        loop = answer(records=[record(QUESTION_NAME, 5, labels("x.example.net")),
                               record("x.example.net", 5, labels(NAME))] * 5)
        self.assertEqual(self.read(loop)[0], IGNORED)

    def test_answers_that_are_not_ours_or_cannot_be_read(self):
        good_record = record(QUESTION_NAME, 1, GNUDB)
        for message in (answer(records=[good_record], flags=0x0100),          # A question, not an answer.
                        answer(records=[good_record], flags=0x8980),          # Another kind of question.
                        answer(records=[good_record], questions=2),
                        answer(records=[good_record], asked=question(kind=28)),
                        answer(records=[good_record], asked=question("gnudb.gnudb.org.example.com")),
                        answer(records=[good_record], asked=b"\xc0\x0c" + struct.pack(">HH", 1, 1)),   # Loops.
                        answer(records=[good_record], asked=b"\xc0\xff" + struct.pack(">HH", 1, 1)),   # Past the end.
                        answer(records=[good_record], asked=b"\x40gnudb\x00" + struct.pack(">HH", 1, 1)),
                        answer(records=[record(QUESTION_NAME, 5, labels("x.example.net"))], count=3),
                        answer(records=[QUESTION_NAME + struct.pack(">HHIH", 1, 1, 9, 40) + GNUDB]),     # Too long.
                        answer()[:11], b""):
            self.assertEqual(self.read(message), (IGNORED, 0), message[:40])
        dotted = answer(asked=b"\x0bgnudb.gnudb\x03org\x00" + struct.pack(">HH", 1, 1), records=[good_record])
        self.assertEqual(self.read(dotted)[0], IGNORED)                        # A dot inside a label.
        self.assertEqual(self.lib.xo_dns_answer(answer(), 40, ID, None, None), IGNORED)

    def test_public_addresses(self):
        for text, public in (("51.15.20.30", 1), ("8.8.8.8", 1), ("0.1.2.3", 0), ("10.0.0.1", 0), ("100.64.0.1", 0),
                             ("100.127.255.255", 0), ("100.128.0.1", 1), ("127.0.0.1", 0), ("169.254.36.60", 0),
                             ("172.16.0.1", 0), ("172.31.255.255", 0), ("172.32.0.1", 1), ("192.0.0.8", 0),
                             ("192.0.2.1", 0), ("192.168.1.1", 0), ("198.18.0.1", 0), ("198.19.255.255", 0),
                             ("198.51.100.7", 0), ("203.0.113.9", 0), ("224.0.0.1", 0), ("255.255.255.255", 0),
                             ("223.255.255.254", 1)):
            self.assertEqual(self.lib.xo_dns_public(n32(bytes(int(p) for p in text.split(".")))), public, text)

    def test_damaged_answers_are_harmless(self):
        rng = random.Random(103)
        samples = [answer(records=[record(QUESTION_NAME, 1, GNUDB)]),
                   answer(records=[record(QUESTION_NAME, 5, labels("cdn.example.net")),
                                   record("cdn.example.net", 1, GNUDB)])]
        for _ in range(4000):
            data = bytearray(rng.choice(samples))
            for _ in range(rng.randrange(1, 6)):
                data[rng.randrange(len(data))] = rng.randrange(256)
            data = bytes(data[:rng.randrange(len(data) + 1)])
            code, address = self.read(data)
            self.assertIn(code, range(5))
            self.assertTrue(address == 0 or self.lib.xo_dns_public(address))


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class InetTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        self.n = Inet()
        self.lib.xo_inet_open(ctypes.byref(self.n))

    def step(self, now, data=None):
        out = ctypes.create_string_buffer(1600)
        size = self.lib.xo_inet_step(ctypes.byref(self.n), now, data, len(data) if data else 0, out, 1600)
        return out.raw[:size]

    def lookup(self, now=0, server=ROUTER):
        code = self.lib.xo_inet_lookup(ctypes.byref(self.n), CONSOLE_MAC, n32(LAN), MASK, n32(ROUTER), n32(server),
                                       NAME.encode(), ID, PORT, now)
        self.assertEqual(code, PENDING)

    def asked(self, now=0):
        self.lookup(now)
        self.step(now)
        read_query(self.step(now + 1, arp_reply(ROUTER, BOX_MAC)))

    def test_the_server_s_verdicts(self):
        for rcode, result in ((0, I_NO_ADDRESS), (3, I_NO_SUCH_NAME), (2, I_SERVER_FAILED)):
            self.asked()
            self.step(5, dns_frame(answer(rcode=rcode)))
            self.assertEqual((self.n.state, self.n.result, self.n.found), (DONE, result, 0), rcode)

    def test_a_second_lookup_starts_afresh(self):
        self.asked()
        self.step(5, dns_frame(answer(records=[record(QUESTION_NAME, 1, GNUDB)])))
        self.assertEqual(self.n.result, I_FOUND)
        self.lookup(100)
        self.assertEqual((self.n.found, self.n.result, bytes(self.n.hop_mac)), (0, PENDING, bytes(6)))
        self.assertEqual(self.step(100), arp_question(ROUTER))           # The router asked again.
        self.assertEqual(self.n.open, 1)

    def test_answers_while_finding_the_router_are_not_taken(self):
        self.lookup()
        self.step(0)
        self.assertEqual(self.step(5, dns_frame(answer(records=[record(QUESTION_NAME, 1, GNUDB)]))), b"")
        self.assertEqual(self.n.state, FINDING_HOP)

    def test_nothing_given(self):
        out = ctypes.create_string_buffer(1600)
        self.assertEqual(self.lib.xo_inet_step(None, 0, None, 0, out, 1600), 0)
        self.lookup()
        self.assertEqual(self.lib.xo_inet_step(ctypes.byref(self.n), 0, None, 0, None, 1600), 0)
        self.assertEqual(self.step(0, b""), b"")
        self.assertEqual(self.step(0, b"\x00" * 10), b"")
        self.assertEqual(self.lib.xo_inet_lookup(None, CONSOLE_MAC, 1, 1, 1, 1, NAME.encode(), 1, 2000, 0), I_CLOSED)
        self.assertEqual(self.lib.xo_inet_lookup(ctypes.byref(self.n), None, n32(LAN), MASK, n32(ROUTER), n32(ROUTER),
                                                 NAME.encode(), ID, PORT, 0), I_NO_ROUTE)
        self.lib.xo_inet_open(None)
        self.lib.xo_inet_close(None)

    def test_damaged_frames_are_harmless(self):
        rng = random.Random(1031)
        self.asked()
        samples = [dns_frame(answer(records=[record(QUESTION_NAME, 1, GNUDB)])), arp_reply(ROUTER, BOX_MAC)]
        for _ in range(3000):
            data = bytearray(rng.choice(samples))
            for _ in range(rng.randrange(1, 5)):
                data[rng.randrange(len(data))] = rng.randrange(256)
            sent = self.step(10, bytes(data[:rng.randrange(len(data) + 1)]))
            self.assertEqual(sent, b"")
            if self.n.state == DONE:
                self.assertTrue(self.n.found == 0 or self.lib.xo_dns_public(self.n.found))
                self.asked()


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class FaultTests(unittest.TestCase):
    def test_the_files_as_they_are_hold_every_rule(self):
        self.assertIsNone(scenario(build()))

    def test_each_rule_taken_out_is_noticed(self):
        for path, name, *change in FAULTS:
            with self.subTest(fault=name):
                self.assertIsNotNone(scenario(build((path, *change))), name)


class FormTests(unittest.TestCase):
    def test_only_the_switch_opens_and_only_the_pad(self):
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        # V1.29.0 (the user's "Ouvert, réglable"): from the pad, or at power-on when Réglages › Réseau says so.
        # V1.87.2: and a program, only while A is held on a pad of the console, never at a press sent by the PC.
        self.assertEqual(main.count("xo_inet_open(&inet);"), 3)
        ask = main[main.index("static u32 api_net_ask_open(void) {"):]
        ask = ask[:ask.index("\n}\n")]
        refuse = ask.index("if (loop.remote_until || loop.near_until || !(held & XO_PAD_A)) {")
        self.assertLess(refuse, ask.index("xo_inet_open(&inet);"))
        self.assertLess(ask.index("return 0;"), ask.index("xo_inet_open(&inet);"))
        self.assertNotIn("xo_menu_set_net_boot", ask)                      # Internet at power-on stays the user's.
        turn = main[main.index("static void net_time_turn(void) {"):]
        turn = turn[:turn.index("\n}\n")]
        marks = ["if (!net_time.boot_done && settings_read() && loop.wifi_auto_done) {", "if (!xo_menu_net_boot()) {",
                 "} else if (lease) {", "if (!inet.open) {", "xo_inet_open(&inet);"]
        at = [turn.index(m) for m in marks]
        self.assertEqual(at, sorted(at))
        self.assertIn("if (loop.remote_until && xo_menu_net_boot() != net_boot_kept) {", main)     # Never from the PC.
        self.assertIn('"INTERNET AU DEMARRAGE",', (ROOT / "scripts/essai.py").read_text(encoding="utf-8"))
        opening = main[main.index("} else if (action == XO_ACTION_NET_OPEN) {"):]
        opening = opening[:opening.index("} else if (action == XO_ACTION_NET_LOOKUP) {")]
        self.assertLess(opening.index("if (loop.remote_until) {"), opening.index("xo_inet_open(&inet);"))
        self.assertIn("} else {\n                xo_inet_open(&inet);", opening)
        remote = main[main.index("static void remote_command("):]
        self.assertNotIn("inet", remote[:remote.index("\n}\n")])
        self.assertIn('#define INET_NAME "gnudb.gnudb.org"', main)
        dns = (ROOT / "kernel/dns.c").read_text(encoding="utf-8")
        self.assertIn('static const char *const allowed[] = {"gnudb.gnudb.org", "pool.ntp.org"};', dns)     # V1.29.0.

    def test_only_the_way_out_sends_beyond_the_home_network(self):
        for path in (ROOT / "kernel").glob("*.c"):
            text = path.read_text(encoding="utf-8")
            for call in ("xo_net_udp(", "xo_net_arp_ask(", "xo_dns_query("):
                if call in text and path.name not in ("net.c", "inet.c", "dns.c", "sock.c"):     # V1.21.0: sock.c.
                    self.fail("%s calls %s" % (path.name, call))
            if path.name not in ("main.c", "inet.c") and "xo_inet_" in text:
                self.fail(path.name + " drives the way out")


if __name__ == "__main__":
    unittest.main()

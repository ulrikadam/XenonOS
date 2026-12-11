"""V1.44.0 (the user's "Oui, fais-le", 10 December 2026): selective acknowledgements (RFC 2018) in the
kernel's TCP (kernel/sock.c, kernel/net.c).

On the console (V1.43.0) no frame came damaged and yet 7 to 9 % of the segments came after a gap: frames lost
before the kernel. Told only "something is missing", the network drive often waited 200 ms and more before
sending again, and the film waited for it half the time. The kernel already kept what came after a gap; now:
- its opening says "SACK permitted" (after its largest segment);
- when the other side says so too, every acknowledgement sent while a gap is open names the stretches held,
  the one that last changed first, four at most; never when the other side did not permit it;
- the other side's options are untrusted: read with every length checked.

The last class is a sender written here as a Linux drive of that age is understood to work (with SACK: what
lies before a stretch held is sent again at once, and the end of a burst is probed after 10 ms; without: three
acknowledgements alike, or 200 ms): MY model, read in Linux's sources from memory, not the drive itself. It
shows that the stretches named are right (every byte arrives, in order) and what they are worth in that
model. Nothing here was observed on a console.
"""
import ctypes
import os
import random
import struct
import unittest
from pathlib import Path

import native_video
import test_v1210 as socks

ROOT = Path(__file__).resolve().parents[1]
NL = chr(10)
MSS = b"\x02\x04\x05\xb4"
PERMITTED = MSS + b"\x01\x01\x04\x02"       # The largest segment, two bytes of padding, "SACK permitted".
STREAM = random.Random(1440).randbytes(700000)
SEGMENT = 1360


class TcpStats(ctypes.Structure):               # include/sock.h
    _fields_ = [(n, ctypes.c_uint32) for n in ("ahead", "again", "resent", "full", "shut", "probes", "said_again",
                                               "sacked")]


class DriveWorld(socks.World):
    """tests/test_v1210.py's world, whose server answers an opening with the options a test gives it."""
    answer_options = PERMITTED

    def tcp(self, s):
        out = super().tcp(s)
        if s["flags"] & socks.SYN and out:
            peer = self.peers[(s["to"], s["port"], s["from_port"])]
            out = [socks.tcp_segment(peer.isn, peer.rcv, socks.SYN | socks.ACK, source=peer.address,
                                     source_port=peer.port, port=peer.console_port, options=self.answer_options)]
        return out


class Link:
    """One connection opened to a server that says nothing by itself: the test is the server."""

    def __init__(self, options=PERMITTED):
        self.w = DriveWorld(unittest.TestCase())
        self.w.answer_options = options
        self.w.listen[(socks.SERVER, 443)] = (b"", False)
        self.c = self.w.open("example.com")
        self.w.run(100)
        assert self.w.state(self.c) == socks.OPEN, "the connection opens"
        self.p = self.w.peer()

    def give(self, offset, data=b"", flags=socks.ACK):
        seq = (self.p.isn + 1 + offset) & 0xffffffff
        self.w.deliver(socks.tcp_segment(seq, self.p.rcv, flags, data, source=self.p.address,
                                         source_port=self.p.port, port=self.p.console_port))

    def piece(self, offset, length=SEGMENT):
        self.give(offset, STREAM[offset:offset + length], socks.ACK | socks.PSH)

    def said(self):
        """What the console sends now: for each segment, what it expects (from the first byte) and the
        stretches it names (None: no such option), each (from, the byte after its last)."""
        before = len(self.w.sent)
        self.w.pump()
        out = []
        for kind, s in [(i[0], i[1]) for i in self.w.sent[before:]]:
            if kind != "tcp": continue
            out.append(((s["ack"] - self.p.isn - 1) & 0xffffffff, self.stretches(s["options"])))
        return out

    def stretches(self, options):
        at = 0
        while at < len(options):
            kind = options[at]
            if kind == 0: break
            if kind == 1:
                at += 1
                continue
            size = options[at + 1]
            assert 2 <= size <= len(options) - at, "an option of the console's is well formed"
            if kind == 5:
                assert (size - 2) % 8 == 0 and size > 2
                edges = struct.unpack(">%dI" % ((size - 2) // 4), options[at + 2:at + size])
                return [((edges[i] - self.p.isn - 1) & 0xffffffff, (edges[i + 1] - self.p.isn - 1) & 0xffffffff)
                        for i in range(0, len(edges), 2)]
            at += size
        return None

    def read(self, capacity=200000):
        return self.w.receive(self.c, capacity)

    def stats(self):
        s = TcpStats()
        self.w.lib.xo_socks_take_stats(self.w.n, ctypes.byref(s))
        return s


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class SackTests(unittest.TestCase):
    def test_the_opening_says_so(self):
        k = Link()
        opening = next(s for kind, s in [(i[0], i[1]) for i in k.w.sent] if kind == "tcp" and s["flags"] & socks.SYN)
        self.assertEqual(opening["options"], PERMITTED)             # Whole words; the largest segment first.
        self.assertEqual(opening["data"], b"")
        answers = [s for kind, s in [(i[0], i[1]) for i in k.w.sent] if kind == "tcp" and not s["flags"] & socks.SYN]
        self.assertTrue(all(s["options"] == b"" for s in answers))  # Nothing held: nothing named.

    def test_the_stretches_held_are_named_the_newest_first(self):
        k = Link()
        k.piece(1 * SEGMENT)
        self.assertEqual(k.said()[-1], (0, [(1360, 2720)]))
        k.piece(3 * SEGMENT)
        self.assertEqual(k.said()[-1], (0, [(4080, 5440), (1360, 2720)]))      # The one just come, first.
        k.piece(5 * SEGMENT, 500)
        self.assertEqual(k.said()[-1], (0, [(6800, 7300), (4080, 5440), (1360, 2720)]))
        k.piece(2 * SEGMENT)                                        # It joins two of them: one stretch, the newest.
        self.assertEqual(k.said()[-1], (0, [(1360, 5440), (6800, 7300)]))
        self.assertEqual(k.read(), b"")                             # Nothing is the program's before the gap goes.
        k.piece(0)
        self.assertEqual(k.said()[-1], (5440, [(6800, 7300)]))      # The gap filled: on to the next one.
        k.piece(4 * SEGMENT)
        self.assertEqual(k.said()[-1], (7300, None))                # No gap: no option at all.
        self.assertEqual(k.read(), STREAM[:7300])
        self.assertGreater(k.stats().sacked, 4)

    def test_the_order_holds_when_a_gap_goes(self):
        k = Link()
        for n in (1, 3, 5):
            k.piece(n * SEGMENT, 400)
        self.assertEqual(k.said()[-1], (0, [(6800, 7200), (4080, 4480), (1360, 1760)]))
        k.piece(0)                              # The oldest stretch joins what is expected: the two others
        self.assertEqual(k.said()[-1], (1760, [(6800, 7200), (4080, 4480)]))   # stay as they were, the newest first.
        k.piece(3 * SEGMENT + 400, 400)         # The older of the two grows: it is the newest now.
        self.assertEqual(k.said()[-1], (1760, [(4080, 4880), (6800, 7200)]))

    def test_four_at_most_and_whole_words(self):
        k = Link()
        for n in (1, 3, 5, 7, 9):                                   # Five stretches: the fifth has no place.
            k.piece(n * SEGMENT, 100)
        k.w.pump()
        last = [s for kind, s in [(i[0], i[1]) for i in k.w.sent] if kind == "tcp"][-1]
        self.assertEqual(len(last["options"]), 36)                  # 2 of padding, 2, four stretches of 8.
        named = k.stretches(last["options"])
        self.assertEqual(named, [(n * SEGMENT, n * SEGMENT + 100) for n in (7, 5, 3, 1)])
        k.piece(9 * SEGMENT, 100)                                   # Still no place: said again, the same four.
        self.assertEqual(k.said()[-1][1], named)

    def test_a_request_sent_meanwhile_names_them_too(self):
        k = Link()
        k.piece(SEGMENT)
        k.said()
        k.w.send(k.c, b"GET /again")
        before = len(k.w.sent)
        k.w.pump()
        sent = [s for kind, s in [(i[0], i[1]) for i in k.w.sent[before:]] if kind == "tcp" and s["data"]]
        self.assertEqual(sent[0]["data"], b"GET /again")
        self.assertEqual(k.stretches(sent[0]["options"]), [(1360, 2720)])

    def test_never_without_its_permission(self):
        for options in (MSS, b"", MSS + b"\x01\x03\x03\x07", b"\x01\x01\x01\x01"):
            with self.subTest(options=options):
                k = Link(options)
                for n in (1, 3, 5):
                    k.piece(n * SEGMENT)
                said = k.said()
                self.assertTrue(said and all(named is None for _, named in said))      # Acknowledged as before,
                k.piece(0)
                k.piece(2 * SEGMENT)
                k.piece(4 * SEGMENT)
                k.said()
                self.assertEqual(k.read(), STREAM[:6 * SEGMENT])    # and everything kept all the same.
                self.assertEqual(k.stats().sacked, 0)

    def test_its_options_are_not_trusted(self):
        # A length of zero, a length past the end, an end of list before it, the option cut off.
        for options in (MSS + b"\x04\x00\x00\x00", b"\x08\x0a\x04\x02", MSS + b"\x00\x04\x02\x00",
                        b"\x03\x09\x04\x02", MSS + b"\x01\x01\x01\x04"):
            with self.subTest(options=options):
                k = Link(options)
                k.piece(SEGMENT)
                self.assertEqual(k.said()[-1], (0, None))           # Not permitted: nothing named, nothing broken.
                k.piece(0)
                k.said()
                self.assertEqual(k.read(), STREAM[:2 * SEGMENT])
        # Other options around it, in any order: found.
        for options in (b"\x04\x02\x01\x01" + MSS, MSS + b"\x04\x02\x08\x0a" + bytes(8) + b"\x01\x03\x03\x07"):
            with self.subTest(options=options):
                k = Link(options)
                k.piece(SEGMENT)
                self.assertEqual(k.said()[-1], (0, [(1360, 2720)]))

    def test_the_end_of_the_other_side_and_a_reset_name_nothing(self):
        k = Link()
        k.piece(SEGMENT)
        k.said()
        k.w.lib.xo_sock_close(k.w.n, socks.OWNER, k.c, k.w.now)     # Let go in the middle: a reset.
        before = len(k.w.sent)
        k.w.pump()
        resets = [s for kind, s in [(i[0], i[1]) for i in k.w.sent[before:]] if kind == "tcp" and s["flags"] & socks.RST]
        self.assertEqual(len(resets), 1)
        self.assertEqual(resets[0]["options"], b"")


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class OptionTests(unittest.TestCase):
    setUpClass = classmethod(lambda cls: setattr(cls, "lib", native_video.load_renderer()))

    def find(self, options, kind):
        value, length = ctypes.c_void_p(), ctypes.c_uint32()
        found = self.lib.xo_net_tcp_option(options, len(options), kind, ctypes.byref(value), ctypes.byref(length))
        return (found, ctypes.string_at(value, length.value) if found else None)

    def test_found_among_the_others(self):
        options = MSS + b"\x01\x01\x04\x02" + b"\x08\x0a" + bytes(range(8)) + b"\x00"
        self.assertEqual(self.find(options, 2), (1, b"\x05\xb4"))
        self.assertEqual(self.find(options, 4), (1, b""))
        self.assertEqual(self.find(options, 8), (1, bytes(range(8))))
        self.assertEqual(self.find(options, 5), (0, None))
        self.assertEqual(self.lib.xo_net_tcp_option(options, len(options), 4, None, None), 1)

    def test_never_past_the_end(self):
        for options in (b"", b"\x04", b"\x04\x00", b"\x04\x01", b"\x04\x03", b"\x02\x04\x05", b"\x00\x04\x02",
                        b"\x08\xff\x04\x02", b"\x01" * 40):
            self.assertEqual(self.find(options, 4)[0], 0, options)
        self.assertEqual(self.lib.xo_net_tcp_option(None, 8, 4, None, None), 0)


class Drive:
    """A sender, block by block as the network drive answers reads of 64 KiB: every segment of a block, then
    it waits for all of it to be acknowledged. `lost`: (block, segment, attempt) lost on the way. With `sack`:
    what lies before a stretch the console says it holds is sent again at once (again after 20 ms), and with
    nothing heard for 10 ms the block's last segment is sent again as a probe. Without: three acknowledgements
    alike send the first one missing again, then each acknowledgement that moves on but not to the end sends
    the next; else 200 ms, doubled each time. One millisecond a turn. Returns the milliseconds it took."""

    def __init__(self, link, total, lost, sack, block=48):
        self.k, self.total, self.lost, self.sack, self.block = link, total, set(lost), sack, block
        self.attempts, self.got = {}, bytearray()

    def send(self, number, index):
        attempt = self.attempts[index] = self.attempts.get(index, 0) + 1
        if (number, index % self.block, attempt) in self.lost: return
        self.k.piece(index * SEGMENT, min(SEGMENT, self.total - index * SEGMENT))

    def run(self):
        k, segments = self.k, -(-self.total // SEGMENT)
        start = k.w.now
        for number in range(-(-segments // self.block)):
            first, end = number * self.block, min((number + 1) * self.block, segments)
            for index in range(first, end): self.send(number, index)
            una, alike, recovering, held = first, 0, False, set()
            heard = retried = k.w.now
            wait, again_at = 200, {}
            while una < end:
                for expected, named in k.said():
                    now_una = min(-(-expected // SEGMENT), end) if expected < self.total else end
                    heard = k.w.now
                    for a, b in named or []:
                        held.update(range(a // SEGMENT, -(-b // SEGMENT)))
                    if now_una > una:
                        una, alike, wait, retried = now_una, 0, 200, k.w.now
                        if not self.sack and recovering and una < end: self.send(number, una)
                        elif una >= end: recovering = False
                    elif not self.sack:
                        alike += 1
                        if alike == 3 and not recovering:
                            recovering = True
                            self.send(number, una)
                if una >= end: break
                if self.sack:
                    top = max(held) if held else -1
                    for index in range(una, top):
                        if index not in held and k.w.now - again_at.get(index, -100) >= 20:
                            again_at[index] = k.w.now
                            self.send(number, index)
                    if k.w.now - heard >= 10 and k.w.now - again_at.get("probe", -100) >= 10:
                        again_at["probe"] = k.w.now
                        self.send(number, end - 1)
                if k.w.now - retried >= wait:
                    retried, wait = k.w.now, min(wait * 2, 1600)
                    recovering = not self.sack
                    self.send(number, una)
                self.got += k.read()
                k.w.now += 1
                assert k.w.now - start < 600000, "the stream never ends"
            self.got += k.read()
        return k.w.now - start


# Lost on the way, in a stream of 8 blocks of 48 segments: (block, segment, attempt). The last one of a block
# (nothing follows it), the one before the last (one acknowledgement alike follows), one in the middle (many
# follow), two in a row near the end, one whose first sending again is lost too.
LOST = [(0, 47, 1), (1, 46, 1), (2, 20, 1), (3, 45, 1), (3, 46, 1), (5, 10, 1), (5, 10, 2), (6, 47, 1), (7, 44, 1)]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class DriveTests(unittest.TestCase):
    TOTAL = 8 * 48 * SEGMENT - 300

    def test_every_byte_arrives_either_way(self):
        for sack in (True, False):
            with self.subTest(sack=sack):
                k = Link(PERMITTED if sack else MSS)
                drive = Drive(k, self.TOTAL, LOST, sack)
                drive.run()
                self.assertEqual(bytes(drive.got), STREAM[:self.TOTAL])
                self.assertEqual(k.stats().sacked > 0, sack)

    def test_what_the_stretches_named_are_worth_in_this_model(self):
        plain = Drive(Link(MSS), self.TOTAL, LOST, False).run()
        named = Drive(Link(PERMITTED), self.TOTAL, LOST, True).run()
        clean = Drive(Link(PERMITTED), self.TOTAL, [], True).run()
        self.assertGreaterEqual(plain - clean, 5 * 200)             # Five ends of bursts waited 200 ms and more.
        self.assertLess(named - clean, 200)                         # Named: tens of milliseconds for all nine.
        self.assertLess((named - clean) * 5, plain - clean)

    def test_a_drive_that_names_nothing_back_is_fine(self):
        """The console's own sendings are small: what the other side says it holds of ours is not used, and
        does not disturb."""
        k = Link()
        k.w.send(k.c, b"GET /")
        k.w.pump()
        k.give(0, flags=socks.ACK)
        self.assertEqual(k.w.peer().received, b"GET /")


class FormTests(unittest.TestCase):
    def test_the_code(self):
        sock = (ROOT / "kernel/sock.c").read_text(encoding="utf-8")
        options = sock[sock.index("static u32 options_of(struct xo_sock *s, u32 flags, u8 *o) {"):]
        options = options[:options.index(NL + "}" + NL)]
        self.assertIn("static const u8 opening[8] = {2, 4, 0x05, 0xb4, 1, 1, OPTION_SACK_PERMITTED, 2};", options)
        self.assertIn("    if (!(flags & ACK) || (flags & RST) || !s->sack || !s->ahead_count) return 0;", options)
        self.assertIn("    u32 blocks = s->ahead_count < 4u ? s->ahead_count : 4u, n = 0;", options)
        self.assertIn("s->ahead[s->ahead_count - 1u - k][edge]", options)       # The newest first.
        self.assertEqual(sock.count("xo_net_tcp_with("), 1)                     # Every segment by one way.
        self.assertNotIn("xo_net_tcp(", sock)
        self.assertIn("s->sack = xo_net_tcp_option(g->options, g->options_bytes, OPTION_SACK_PERMITTED, 0, 0);", sock)
        net = (ROOT / "kernel/net.c").read_text(encoding="utf-8")
        self.assertIn("(options_bytes & 3u) || options_bytes > 40u", net)
        self.assertIn("static const u8 largest[4] = {2, 4, 0x05, 0xb4};", net)  # The older way: as it was.
        self.assertEqual((ROOT / "include/sock.h").read_text(encoding="utf-8").count("#define XO_SOCK_AHEAD 4u"), 1)

    def test_the_journal(self):
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        beat = main[main.index("static void nas_beat(void) {"):]
        beat = beat[:beat.index(NL + "}" + NL)]
        self.assertIn("    if (tcp.ahead || tcp.sacked) {", beat)   # Said whenever there were gaps: zero is news.
        self.assertIn('" ACCUSE SELECTIF" : " ACCUSES SELECTIFS"', beat)

    def test_the_documents(self):
        for name in ("AGENTS.md", "docs/VALIDATION.md", "docs/JALONS.md", "docs/LECTEUR-RESEAU.md"):
            self.assertIn("V1.44.0", (ROOT / name).read_text(encoding="utf-8"), name)
        agents = (ROOT / "AGENTS.md").read_text(encoding="utf-8")
        for word in ("options_of", "xo_net_tcp_with", "xo_net_tcp_option", "RFC 2018"):
            self.assertIn(word, agents)


if __name__ == "__main__":
    unittest.main()

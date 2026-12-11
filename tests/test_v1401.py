"""V1.40.1 (the user's "n'oublie pas ça aussi", 9 December 2026): the network drive after the console's evening.

1. A file's read waits 2 s for the drive's answer, then signs in again and asks once more (8 s until now: the
   stops seen in a film were that wait, each time); the rest (signing in, listings, the second try) waits 8 s.
2. What the drive's connection was waiting for, in the journal, whenever it is let go: numbers only.
3. The Wi-Fi's data pipe: five reads armed at once, each with a frame's buffer of its own (one until now), so
   that the module hands five frames over while the kernel is busy; the join's packet by packet reads still
   work in between.
The NAS is tests/test_v1360.py's, the TCP world tests/test_v1210.py's, the module tests/usb_sim.py's."""
import ctypes
import os
from pathlib import Path
import random
import struct
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
import test_v1360 as v  # noqa: E402
import test_v1380 as h  # noqa: E402
import test_v1210 as socks  # noqa: E402
import test_wificonnect as wc  # noqa: E402

OK, NO_ANSWER = 0, 2
READ = 8


class ForgetfulNas(v.Nas):
    """A NAS whose answer to its `forget`-th READ is lost on the way (the connection stays open)."""

    def __init__(self, *args, forget=None, **options):
        super().__init__(*args, **options)
        self.forget, self.read_count = forget, 0

    def handle(self, m):
        if struct.unpack_from("<H", m, 12)[0] == READ:
            self.read_count += 1
            if self.read_count == self.forget:
                return None
        return super().handle(m)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class WaitTests(h.Harness):
    def setUp(self):
        rng = random.Random(51)
        self.files = v.tree(rng)
        self.files["Films"]["long.avi"] = bytes(rng.randrange(256) for _ in range(1_000_000))
        self.whole = self.files["Films"]["long.avi"]

    def start(self, forget):
        self.wire = v.Wire(lambda k: ForgetfulNas(self.files, random.Random(k), forget=forget if k == 0 else None),
                           random.Random(5))
        self.memory = ctypes.create_string_buffer(v.NAS_MEMORY + 64)
        self.nas = ctypes.create_string_buffer(65536)
        self.lib.xo_nas_init(self.nas, self.memory, ctypes.byref(self.wire.io), ctypes.byref(self.wire.link))
        self.give(0, "192.168.1.20", "Media")
        self.film = self.named(self.listing(self.named(self.listing(), "Films")[3]), "long.avi")

    def test_a_lost_answer_costs_two_seconds(self):
        self.start(forget=3)
        took = []
        for at in range(0, 400000, 65536):
            before = self.wire.now
            error, data = self.read(self.film, at, 65536)
            took.append(self.wire.now - before)
            self.assertEqual((error, data), (OK, self.whole[at:at + 65536]), at)
        self.assertEqual(self.wire.connects, 2)                       # Signed in again, once.
        self.assertGreaterEqual(self.wire.history[0].read_count, 3)
        slow = max(took)
        self.assertGreaterEqual(slow, 2000)                           # The 2 s waited...
        self.assertLess(slow, 3500)                                   # ...and not 8.
        self.assertEqual(sorted(took)[-2] < 1000, True)               # Only that read.
        self.assertGreaterEqual(self.stats().longest_ms, 2000)
        self.check_clean()

    def test_the_whole_wait_for_the_rest(self):
        self.start(forget=None)
        self.lib.xo_nas_hang_up(self.nas)
        # Signing in, then the listing: the drive mute from then on, 8 s waited (not 2).
        self.wire.make = lambda k: v.Nas(self.files, random.Random(k), drop_after=0)
        self.wire.pump = lambda _: (setattr(self.wire, "now", self.wire.now + 5), 1)[1]   # Open, but mute.
        self.wire.callbacks[2] = v.PUMP(self.wire.pump)
        self.wire.io.pump = ctypes.cast(self.wire.callbacks[2], ctypes.c_void_p)
        self.lib.xo_nas_init(self.nas, self.memory, ctypes.byref(self.wire.io), ctypes.byref(self.wire.link))
        self.lib.xo_nas_set(self.nas, 0, b"192.168.1.20", b"Media", b"Alice", bytes(16))
        before = self.wire.now
        self.assertEqual(self.lib.xo_nas_connect(self.nas), NO_ANSWER)
        self.assertGreaterEqual(self.wire.now - before, 8000)

    def test_the_wait_given_back_after_a_read(self):
        text = (ROOT / "kernel/nas.c").read_text(encoding="utf-8")
        body = text[text.index("    for (u32 attempt = 0; attempt < 2u; ++attempt) {"):]
        body = body[:body.index("    nas->result = error;")]
        self.assertIn("nas->smb.wait_ms = attempt ? 0u : XO_NAS_FILE_WAIT_MS;", body)
        self.assertIn("    nas->smb.wait_ms = 0;", body)                # Before any other exchange.
        self.assertIn("#define XO_NAS_FILE_WAIT_MS 2000u", (ROOT / "include/nas.h").read_text(encoding="utf-8"))
        smb = (ROOT / "kernel/smb.c").read_text(encoding="utf-8")
        self.assertEqual(smb.count("> longest(s)) return XO_SMB_NO_ANSWER;"), 2)
        self.assertNotIn("> XO_SMB_WAIT_MS) return XO_SMB_NO_ANSWER;", smb)


class View(ctypes.Structure):
    _fields_ = [(name, ctypes.c_uint32) for name in ("state", "unread", "room_said", "peer_window", "unacked",
                                                     "waiting", "ahead", "owed", "rto", "tries", "quiet_ms")]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ViewTests(unittest.TestCase):
    PAGE = bytes(random.Random(41).randrange(256) for _ in range(30000))

    def view(self, w, c, owner=socks.OWNER):
        out = View()
        return w.lib.xo_sock_view(w.n, owner, c, w.now, ctypes.byref(out)), out

    def test_as_it_stands(self):
        w = socks.World(self)
        w.listen[(socks.SERVER, 443)] = (self.PAGE, False)
        c = w.open("example.com")
        self.assertEqual(self.view(w, c)[1].quiet_ms, 0xffffffff)       # Nothing came yet.
        w.run(100)
        w.send(c, b"GET")
        w.run(3000, until=lambda: w.peer().received == b"GET" and self.view(w, c)[1].unread == len(self.PAGE))
        ok, s = self.view(w, c)
        self.assertEqual((ok, s.unread, s.ahead), (1, len(self.PAGE), 0))
        self.assertEqual(s.room_said, min(socks.RING - len(self.PAGE), 65535))    # The room left, as a window.
        self.assertGreater(s.peer_window, 0)
        self.assertLess(s.quiet_ms, 100)
        w.run(1500)                                                     # Nothing more comes.
        self.assertGreaterEqual(self.view(w, c)[1].quiet_ms, 1400)
        self.assertEqual(w.receive(c), self.PAGE)
        self.assertEqual(self.view(w, c)[1].unread, 0)
        self.assertEqual(self.view(w, c, socks.STRANGER)[0], 0)        # Not its connection.
        self.assertEqual(self.view(w, 0)[0], 0)
        self.assertEqual(self.view(w, socks.SOCKS + 1)[0], 0)

    def test_the_journal_lines(self):
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        tell = main[main.index("static void nas_tell_connection(void) {"):]
        tell = tell[:tell.index("\n}\n")]
        for name in ("address", "share", "user", "secret", "path", "name"):
            self.assertNotIn(name, tell)                                # How much, never what.
        texts = [t for t in tell.split('"')[1::2]]
        self.assertIn("LECTEUR RESEAU : CONNEXION LACHEE, ", texts)
        self.assertIn("TCP : A LIRE ", texts)
        # The longest each line can be, every number at its widest, within the journal's 100 characters.
        first = sum(len(t) for t in ("LECTEUR RESEAU : CONNEXION LACHEE, ", "RIEN RECU DEPUIS ", " MS",
                                     ", AVANCE DEMANDEE ", "OUI")) + 10
        second = sum(len(t) for t in ("TCP : A LIRE ", ", FENETRES ", " ET ", ", NON ACQUITTES ", ", TROUS ",
                                      ", ESSAIS ")) + 6 + 5 + 5 + 6 + 1 + 10
        self.assertLessEqual(max(first, second), 99)
        hang = main[main.index("static void nas_link_hang_up(void *self) {"):]
        hang = hang[:hang.index("\n}\n")]
        self.assertLess(hang.index("nas_tell_connection();"), hang.index("xo_sock_close("))


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class BatchTests(unittest.TestCase):
    """The Wi-Fi's frames, five held by the controller while the kernel is away."""
    setUpClass = classmethod(lambda cls: setattr(cls, "lib", wc.base.load_renderer()))
    setUp = wc.ConnectTests.setUp
    start = wc.ConnectTests.start
    log = wc.ConnectTests.log
    lines = wc.ConnectTests.lines
    key_still_works = wc.ConnectTests.key_still_works
    tearDown = wc.ConnectTests.tearDown
    wrap = wc.ConnectTests.wrap
    listed = wc.ConnectTests.listed
    connect = wc.ConnectTests.connect
    online = wc.ConnectTests.online
    serve = wc.ConnectTests.serve
    ping = wc.ConnectTests.ping
    LAN = wc.ConnectTests.LAN

    def waiting(self, module):
        return len(module.data_pending)

    def test_five_frames_held_then_all_taken_in_order(self):
        module = self.online()
        self.serve(20)
        for index in range(12):
            self.ping(module, index)
        self.sim.delay(20)                                              # The kernel away: no turn.
        first = 12 - self.waiting(module)                               # What was left of the batch armed.
        self.assertTrue(1 <= first <= 5, first)
        for _ in range(first):                                          # Taken, the last arming a new batch.
            self.lib.xo_wifi_service(ctypes.byref(wc.NetCommand()))
        self.sim.delay(20)
        self.assertEqual(12 - self.waiting(module), first + 5)          # Five more held at once.
        self.serve(60)
        self.assertEqual(len(module.ping_replies), 12)
        for index, reply in enumerate(module.ping_replies):            # Each answered, in its order.
            self.assertEqual(reply[42:], bytes([index]) * 24)
        self.assertEqual((self.lib.xo_wifi_online(), self.hub.bad_dma), (1, []))

    def test_a_join_between_two_batches(self, leave=True):
        module = self.online()
        self.ping(module, 1)
        self.serve(15)
        self.assertEqual(len(module.ping_replies), 1)
        if leave:
            self.lib.xo_wifi_disconnect()                               # The batch stays armed.
        # Packet by packet: the frames the batch already holds handed over 64 bytes at a time (until V1.40.0
        # they were dropped, the access point's first key message with them), then the batch withdrawn.
        out = self.connect()
        self.assertEqual((out.outcome, self.lib.xo_wifi_online()), (OK, 1))
        for index in range(2, 9):
            self.ping(module, index)
        self.serve(60)
        self.assertEqual([r[42:] for r in module.ping_replies[1:]], [bytes([i]) * 24 for i in range(2, 9)])
        self.assertEqual(self.hub.bad_dma, [])

    def test_a_join_while_online(self):
        self.test_a_join_between_two_batches(leave=False)


if __name__ == "__main__":
    unittest.main()

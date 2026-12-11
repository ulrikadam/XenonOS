"""V1.38.0 (M170): the network drive, better (the user's "si je ne mets pas de nom de partage ça ne fonctionne
pas, la plupart des serveurs ont plusieurs partages", "comment enregistrer plusieurs serveurs ?", "fait toutes
les améliorations"): a server's shares from its srvsvc pipe, four servers, a file read ahead, NAS.SAV's second
layout (the first one taken), the row "Serveur", every other segment acknowledged at home, the Wi-Fi's next frame
armed at once. The NAS is tests/test_v1360.py's, written from the specifications."""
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
import test_v1210 as socks  # noqa: E402
from test_v1280 import Base, SCREEN, ACTION  # noqa: E402

OK, END, NO_ANSWER, CLOSED, BAD_ANSWER, TOO_BIG, SIGNATURE, NO_DIALECT, DENIED, NO_SHARE, NOT_FOUND, NO_ACCESS, \
    REFUSED, BAD_REQUEST, DROPPED = range(15)
ALL = 0xffffffff
PIPE_ACCESS = 0x0012019f
A, B, UP, DOWN, LEFT, RIGHT = 0x1000, 0x2000, 0x0001, 0x0002, 0x0004, 0x0008


class Stats(ctypes.Structure):
    _fields_ = [("bytes", ctypes.c_uint32), ("asked", ctypes.c_uint32), ("ahead", ctypes.c_uint32),
                ("wait_ms", ctypes.c_uint32), ("longest_ms", ctypes.c_uint32), ("dropped", ctypes.c_uint32)]   # V1.40.0.


def other_tree(rng):
    return {"Concert.mkv": bytes(rng.randrange(256) for _ in range(1_000_000)),
            "Albums": {"un.flac": b"FLAC" * 5000, "deux.flac": b"fLaC" * 3000}}


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class Harness(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = v.library()

    def make(self, servers, seed=3):
        """`servers`: address -> the NAS's options (its shares, its user...). Each connection gets the NAS of the
        address it was opened to."""
        rng = random.Random(seed)
        self.servers = servers
        self.wire = v.Wire(lambda k: v.Nas(servers[self.wire.addresses[-1]]["tree"],
                                           random.Random(seed * 100 + k), address=self.wire.addresses[-1],
                                           **{o: x for o, x in servers[self.wire.addresses[-1]].items() if o != "tree"}),
                           rng)
        self.memory = ctypes.create_string_buffer(v.NAS_MEMORY + 64)
        self.nas = ctypes.create_string_buffer(65536)
        self.lib.xo_nas_init(self.nas, self.memory, ctypes.byref(self.wire.io), ctypes.byref(self.wire.link))

    def give(self, index, address, share="", user="Alice", password="s3cret"):
        secret = ctypes.create_string_buffer(16)
        if user:
            self.lib.xo_smb_secret(password.encode(), user.encode(), b"", secret)
        self.lib.xo_nas_set(self.nas, index, address.encode(), share.encode(), user.encode(), secret)
        self.volume = self.lib.xo_nas_volume(self.nas)

    def listing(self, folder=0, page=16):
        out, got = [], 0
        while True:
            entries, count, more = (v.Entry * page)(), ctypes.c_uint32(), ctypes.c_uint32()
            error = self.lib.xo_fat_list(self.volume, folder, got, entries, page, ctypes.byref(count),
                                         ctypes.byref(more))
            if error:
                return error
            out += [(e.name.decode(), e.directory, e.size, e.cluster, e.attributes) for e in entries[:count.value]]
            got += count.value
            if not more.value:
                return out

    def read(self, entry, offset=0, size=None):
        size = entry[2] - offset if size is None else size
        room, done = ctypes.create_string_buffer(size + 1), ctypes.c_uint32()
        error = self.lib.xo_fat_read(self.volume, entry[3], entry[2], offset, room, size, ctypes.byref(done))
        return error, room.raw[:done.value]

    def named(self, listing, name):
        return next(e for e in listing if e[0] == name)

    def stats(self):
        s = Stats()
        self.lib.xo_nas_take_stats(self.nas, ctypes.byref(s))
        return s

    def check_clean(self):
        for nas in self.wire.history:
            self.assertEqual(nas.problems, [])
            self.assertTrue(all(not a & v.WRITE_RIGHTS for a in nas.access))
            self.assertTrue(all(a == PIPE_ACCESS for a in nas.pipe_access))


class SharesTests(Harness):
    """No share given: the server's own list, from IPC$'s srvsvc ([MS-SRVS] NetrShareEnum over [MS-RPCE])."""

    LISTED = [("Media", 0), ("Films", 0), ("IPC$", 0x80000003), ("C$", 0x80000000), ("ADMIN$", 0x80000000),
              ("print$", 0), ("Imprimante", 1), ("Secret$", 0), ("Donn\xe9es", 0), ("Temp", 0x40000000)]

    def server(self, **options):
        rng = random.Random(11)
        self.media, self.films = v.tree(rng), other_tree(rng)
        self.make({"192.168.1.20": dict(tree=self.media, shares={"Media": self.media, "Films": self.films,
                                                               "Donn\xe9es": {}, "Temp": {}},
                                        listed=self.LISTED, **options)})
        self.give(0, "192.168.1.20")

    def test_the_shares_then_their_files(self):
        self.server()
        self.assertEqual(self.lib.xo_nas_connect(self.nas), OK)      # Signed in; no share to open yet.
        top = self.listing()
        self.assertEqual([e[0] for e in top], ["Donn?es", "Films", "Media", "Temp"])   # Disks only, none hidden.
        self.assertTrue(all(e[1] == 1 and e[4] == 1 for e in top))
        media = self.listing(self.named(top, "Media")[3])
        self.assertEqual(len(media), 6)
        music = self.listing(self.named(media, "Musique")[3])
        error, data = self.read(music[0])
        self.assertEqual((error, data), (0, self.media["Musique"][music[0][0]]))
        films = self.listing(self.named(top, "Films")[3])
        self.assertEqual([e[0] for e in films], ["Albums", "Concert.mkv"])
        concert = films[1]
        error, data = self.read(concert, 123456, 70000)
        self.assertEqual((error, data), (0, self.films["Concert.mkv"][123456:123456 + 70000]))
        self.assertEqual(self.listing(self.named(top, "Media")[3]), media)      # The same numbers.
        nas = self.wire.history[-1]
        self.assertEqual(nas.rpc_calls, [11, 0])                      # Bound once, asked once.
        self.assertEqual(nas.pipe_access, [PIPE_ACCESS])
        self.assertIn(4, nas.seen)                                    # One share left for the other.
        self.assertLessEqual(len(nas.trees), 1)
        self.assertEqual(self.wire.connects, 1)
        self.check_clean()

    def test_in_pieces(self):
        """Fragments of 50 bytes, an IOCTL's answer of 100: the rest read from the pipe."""
        self.server(fragment=50, overflow=100)
        self.assertEqual([e[0] for e in self.listing()], ["Donn?es", "Films", "Media", "Temp"])
        self.assertGreater(len(self.wire.history[-1].reads), 5)      # The pipe read 100 bytes at a time.
        self.check_clean()

    def test_refused(self):
        self.server(enumerate_ok=False)
        self.assertEqual(self.listing(), 1)
        self.assertEqual(self.lib.xo_nas_result(self.nas), NO_ACCESS)
        self.check_clean()


class ServersTests(Harness):
    """Four servers: the top shows those given, each its share or its shares."""

    def setUp(self):
        rng = random.Random(21)
        self.first, self.music, self.films = v.tree(rng), v.tree(rng), other_tree(rng)
        self.make({"192.168.1.20": dict(tree=self.first),                                      # Share "Media".
                   "192.168.1.30": dict(tree=self.music, shares={"Musique": self.music, "Films": self.films},
                                        user="Bob", password="mot")})
        self.give(0, "192.168.1.20", "Media")
        self.give(2, "192.168.1.30", "", user="Bob", password="mot")

    def test_the_top_and_each_server(self):
        self.assertEqual([self.lib.xo_nas_server_ready(self.nas, i) for i in range(5)], [1, 0, 1, 0, 0])
        self.assertEqual(self.lib.xo_nas_connect(self.nas), OK)      # Several: none reached yet.
        self.assertEqual(self.wire.connects, 0)
        top = self.listing()
        self.assertEqual([(e[0], e[1]) for e in top], [("192.168.1.20 - Media", 1), ("192.168.1.30", 1)])
        self.assertEqual(self.wire.connects, 0)
        shares = self.listing(top[1][3])
        self.assertEqual([e[0] for e in shares], ["Films", "Musique"])
        self.assertEqual(self.wire.addresses, ["192.168.1.30"])
        films = self.listing(self.named(shares, "Films")[3])
        error, data = self.read(self.named(films, "Concert.mkv"), 0, 200000)
        self.assertEqual((error, data), (0, self.films["Concert.mkv"][:200000]))
        media = self.listing(top[0][3])
        self.assertEqual(len(media), 6)
        film = self.listing(self.named(media, "Films")[3])[1]
        self.assertEqual(self.read(film)[1], self.first["Films"]["court.mkv"])
        self.assertEqual(self.wire.addresses, ["192.168.1.30", "192.168.1.20"])
        self.check_clean()

    def test_focus(self):
        generation = self.lib.xo_nas_generation(self.nas)
        self.lib.xo_nas_focus(self.nas, 2)
        self.assertNotEqual(self.lib.xo_nas_generation(self.nas), generation)
        self.assertEqual([e[0] for e in self.listing()], ["Films", "Musique"])
        self.lib.xo_nas_focus(self.nas, 0)
        self.assertEqual(self.lib.xo_nas_connect(self.nas), OK)      # One server, its share: opened now.
        self.assertEqual(len(self.listing()), 6)
        self.lib.xo_nas_focus(self.nas, 1)                           # None there: nothing shown.
        self.assertEqual(self.lib.xo_nas_connect(self.nas), NO_SHARE)
        self.lib.xo_nas_focus(self.nas, ALL)
        self.give(2, "")                                              # Forgotten: one server left, shown as the top.
        self.assertEqual(self.lib.xo_nas_server_ready(self.nas, 2), 0)
        self.assertEqual(len(self.listing()), 6)
        self.check_clean()


class AheadTests(Harness):
    """A file read on from where it stopped: the next 64 KiB asked meanwhile."""

    def setUp(self):
        rng = random.Random(31)
        self.files = v.tree(rng)
        self.files["Films"]["long.avi"] = bytes(rng.randrange(256) for _ in range(1_500_000))
        self.make({"192.168.1.20": dict(tree=self.files)})
        self.give(0, "192.168.1.20", "Media")
        self.film = self.named(self.listing(self.named(self.listing(), "Films")[3]), "long.avi")
        self.whole = self.files["Films"]["long.avi"]
        self.stats()

    def test_on_and_on(self):
        for at in range(0, len(self.whole), 65536):
            error, data = self.read(self.film, at, min(65536, len(self.whole) - at))
            self.assertEqual((error, data), (0, self.whole[at:at + 65536]))
        s = self.stats()
        blocks = (len(self.whole) + 65535) // 65536
        self.assertEqual(s.bytes, len(self.whole))
        self.assertEqual(s.asked, 2)                                  # The first two; then each came ahead.
        self.assertEqual(s.ahead, blocks - 2)
        reads = [r for r in self.wire.history[-1].reads]
        self.assertEqual(len(reads), blocks)                          # Nothing asked twice, nothing past the end.
        self.check_clean()

    def test_small_pieces_and_a_listing_between(self):
        got = bytearray()
        for k, at in enumerate(range(0, 400000, 10000)):
            if k == 20:
                self.assertEqual(len(self.listing()), 6)              # The block asked ahead is let go.
            error, data = self.read(self.film, at, 10000)
            self.assertEqual(error, 0)
            got += data
        self.assertEqual(bytes(got), self.whole[:400000])
        s = self.stats()
        self.assertGreater(s.ahead, 0)
        self.assertLess(s.asked + s.ahead, 12)                       # 64 KiB at a time.
        self.check_clean()

    def test_here_and_there(self):
        rng = random.Random(4)
        for _ in range(25):
            at = rng.randrange(len(self.whole))
            size = rng.randrange(1, 150000)
            error, data = self.read(self.film, at, min(size, len(self.whole) - at))
            self.assertEqual((error, data), (0, self.whole[at:at + size]))
        self.assertEqual(self.stats().ahead, 0)                      # Never read on: nothing asked ahead.
        self.check_clean()

    def test_lost_with_a_block_asked_ahead(self):
        nas = self.wire.history[-1]
        nas.drop_after = nas.messages + 3                             # Cut during the third block.
        for at in range(0, 600000, 65536):
            error, data = self.read(self.film, at, 65536)
            self.assertEqual((error, data), (0, self.whole[at:at + 65536]), at)
        self.assertEqual(self.wire.connects, 2)
        self.check_clean()


class SaveTests(Harness):
    def setUp(self):
        self.make({})

    def test_four_servers(self):
        self.give(0, "192.168.1.20", "Media", "Alice", "s3cret")
        self.give(3, "10.0.0.5", "", "", "")
        out = ctypes.create_string_buffer(v.SAVE_BYTES)
        self.assertEqual(self.lib.xo_nas_save(self.nas, out), v.SAVE_BYTES)
        self.assertEqual(out.raw[:8], b"XNAS\x02\0\0\0")
        self.assertEqual(out.raw[8 + 3 * 112:8 + 3 * 112 + 8], b"10.0.0.5")
        other = ctypes.create_string_buffer(65536)
        self.lib.xo_nas_init(other, self.memory, ctypes.byref(self.wire.io), ctypes.byref(self.wire.link))
        self.assertEqual(self.lib.xo_nas_load(other, out.raw, v.SAVE_BYTES), 1)
        again = ctypes.create_string_buffer(v.SAVE_BYTES)
        self.lib.xo_nas_save(other, again)
        self.assertEqual(again.raw, out.raw)
        self.assertEqual([self.lib.xo_nas_server_ready(other, i) for i in range(4)], [1, 0, 0, 1])
        for bad in (out.raw[:-1], b"XNAS\x01" + out.raw[5:], out.raw[:20] + b"x" * 16 + out.raw[36:]):
            self.assertEqual(self.lib.xo_nas_load(other, bad, len(bad)), 0)

    def v1(self, address, share, user, domain, secret):
        pad = lambda text, size: text.encode() + bytes(size - len(text.encode()))
        return b"XNAS" + struct.pack("<I", 1) + pad(address, 16) + pad(share, 64) + pad(user, 64) + pad(domain, 64) + secret

    def test_the_first_layout_taken(self):
        secret = bytes(range(1, 17))
        old = self.v1("192.168.1.20", "Film", "Alice", "", secret)
        self.assertEqual(len(old), v.SAVE_V1_BYTES)
        self.assertEqual(self.lib.xo_nas_load(self.nas, old, len(old)), 1)
        out = ctypes.create_string_buffer(v.SAVE_BYTES)
        self.lib.xo_nas_save(self.nas, out)
        first = out.raw[8:8 + 112]
        self.assertEqual((first[:12], first[16:20], first[56:61], first[96:]),
                         (b"192.168.1.20", b"Film", b"Alice", secret))
        self.assertEqual(out.raw[8 + 112:], bytes(3 * 112))
        for user, domain in (("A" * 45, ""), ("Alice", "MAISON")):   # Too long, or a domain: the password again.
            old = self.v1("192.168.1.20", "Film", user, domain, secret)
            self.assertEqual(self.lib.xo_nas_load(self.nas, old, len(old)), 1)
            self.lib.xo_nas_save(self.nas, out)
            self.assertEqual(out.raw[8 + 96:8 + 112], bytes(16))


class MenuSlotTests(Base):
    def setUp(self):
        super().setUp()
        self.lib.xo_menu_set_nas(b"", b"", b"", 0, 0, 0)
        v.first_server(self)

    def group(self):
        self.section(5)
        self.press(A)
        self.press(UP)
        self.press(A)
        self.assertEqual(self.lines()[0], "LECTEUR RESEAU")

    def test_left_right_and_a(self):
        self.group()
        self.assertEqual(self.rows()[0], "SERVEUR : 1 SUR 4")
        self.assertEqual(self.press(RIGHT), ACTION("XO_ACTION_NAS_SLOT"))
        self.assertEqual((self.lib.xo_menu_nas_slot(), self.rows()[0]), (1, "SERVEUR : 2 SUR 4"))
        self.press(LEFT)
        self.assertEqual(self.press(LEFT), ACTION("XO_ACTION_NAS_SLOT"))
        self.assertEqual((self.lib.xo_menu_nas_slot(), self.rows()[0]), (3, "SERVEUR : 4 SUR 4"))
        self.assertEqual(self.press(A), ACTION("XO_ACTION_NAS_SLOT"))
        self.assertEqual(self.lib.xo_menu_nas_slot(), 0)
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_GROUP"))
        self.assertEqual(self.lib.xo_menu_private(), 1)

    def test_open_this_one(self):
        self.lib.xo_menu_set_nas(b"", b"", b"", 0, 0, 1)             # Another server given, not this one.
        self.group()
        self.press(RIGHT)
        for _ in range(5):
            self.press(DOWN)
        self.assertTrue(self.lines()[self.lines().index("> OUVRIR LE LECTEUR RESEAU")])
        self.assertEqual(self.press(A), 0)                            # Its address first.
        self.assertIn("> ADRESSE DU NAS : AUCUNE", self.lines())
        self.lib.xo_menu_set_nas(b"192.168.1.30", b"", b"", 0, 1, 1)
        for _ in range(4):
            self.press(DOWN)
        self.assertEqual(self.press(A), ACTION("XO_ACTION_NAS_OPEN"))
        self.assertEqual(self.lib.xo_menu_nas_target(), 1)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class EveryOtherTests(unittest.TestCase):
    """At home every other segment acknowledged (a message's end at once); elsewhere each one, as before."""

    class World(socks.World):
        def serve(self):
            for peer in self.peers.values():                          # PSH on a message's last segment only.
                if not peer.open:
                    continue
                if peer.last_sent_at is not None and peer.una != peer.nxt and self.now - peer.last_sent_at >= 1000:
                    peer.nxt = peer.una
                for _ in range(1):                                # One frame a turn, as the Wi-Fi gives them.
                    offset = (peer.nxt - peer.isn - 1) & 0xffffffff
                    room = peer.window - ((peer.nxt - peer.una) & 0xffffffff)
                    if offset >= len(peer.reply) or room <= 0:
                        break
                    size = min(1360, len(peer.reply) - offset, room)
                    end = (offset + size) % 65000 < size or offset + size == len(peer.reply)
                    self.deliver(socks.tcp_segment(peer.nxt, peer.rcv, socks.ACK | (socks.PSH if end else 0),
                                                   peer.reply[offset:offset + size], source=peer.address,
                                                   source_port=peer.port, port=peer.console_port))
                    self.segments += 1
                    peer.nxt = (peer.nxt + size) & 0xffffffff
                    peer.last_sent_at = self.now

    def transfer(self, home):
        w = self.World(self)
        w.segments = 0
        if home:
            w.lib.xo_socks_home(w.n)
        where = bytes([192, 168, 1, 20]) if home else socks.SERVER          # Away: a server of the Internet.
        reply = bytes(random.Random(8).randrange(256) for _ in range(300000))
        w.listen[(where, 445)] = (reply, False)
        c = w.open("192.168.1.20" if home else "example.com", 445)
        got = bytearray()
        w.run(60000, step=1, reader=lambda: got.extend(w.receive(c)), until=lambda: len(got) == len(reply))
        self.assertEqual(bytes(got), reply)
        acks = [s for s in w.tcp_sent() if not s["data"] and s["flags"] == socks.ACK]
        return len(acks), w.segments

    def test_home_and_away(self):
        home, segments = self.transfer(True)
        self.assertLess(home, 0.7 * segments)
        self.assertGreater(home, 0.4 * segments)
        away, segments = self.transfer(False)
        self.assertGreaterEqual(away, segments)


class SourceTests(unittest.TestCase):
    def test_the_wifi_armed_again_in_the_kernel_only(self):
        text = (ROOT / "kernel/usb.c").read_text(encoding="utf-8")
        # V1.40.1: the kernel's batch of five reads armed again as soon as its last one is taken; the small
        # loader's version (the first, inside #ifdef XO_IN_LOADER) arms one read per poll, as before.
        loader = text[text.index("#ifdef XO_IN_LOADER" + chr(10) + "u32 xo_usb_wifi_data_poll("):]
        loader = loader[:loader.index(chr(10) + "#else" + chr(10))]
        self.assertNotIn("wifi_rx_arm", loader)
        kernel = text[text.index("/* V1.40.1: the buffer of the batch's read"):text.index("static u32 wifi_receive(")]
        tail = kernel[kernel.index("*bytes = done;"):]
        self.assertIn("if (--wifi.rx_left == 0u) {", tail)
        self.assertLess(tail.index("if (--wifi.rx_left == 0u) {"), tail.index("wifi_rx_arm(line);"))

    def test_the_journal_says_how_much_never_what(self):
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        beat = main[main.index("static void nas_beat(void) {"):]
        beat = beat[:beat.index("\n}\n")]
        for name in ("address", "share", "user", "secret", "path", "name"):
            self.assertNotIn(name, beat)
        self.assertIn('"LECTEUR RESEAU 5S : "', beat)

    def test_the_menu_row(self):
        menu = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
        self.assertIn('{"SERVEUR", "Serveur", XO_ICON_NETWORK, DO_NAS_SLOT}', menu)
        essai = (ROOT / "scripts/essai.py").read_text(encoding="utf-8")
        self.assertIn('"SERVEUR"', essai)


if __name__ == "__main__":
    unittest.main()

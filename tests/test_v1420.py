"""V1.42.0 (the user's "Lot 1", 10 December 2026, after the review of the whole kernel of that day): what the
review found grave and that a PC can prove whole, no device touched.

1. TCP (kernel/sock.c). The other side's empty segment that is not where we are (its probe of a window it
   believes shut, its keep-alive) is answered; a window said open again after it was shut is said again when
   no data follows; the ring is twice a window, so that a block of the network drive asked ahead waits whole
   and the window stays open. Before: once our one word that the window had opened was lost, the drive asked
   and never heard, and the connection was let go after 2 s.
2. The key's writer (kernel/fat_write.c). Two entries left on one chain by a rename cut by the power: deleting
   one leaves the clusters to the other; a file replaced (xo_fatw_replace, the saves and the favourites) cut
   anywhere, twice over, always leaves a whole copy; a new entry whose writing failed is looked for before its
   clusters are given back; a folder's new cluster is given back only while the folder does not reach it.
3. The shares of a server (kernel/smb.c): a fragment that says a verifier and holds less no longer makes the
   stub's length wrap around.
4. The kernel's own stack: 64 KiB, a mark at its bottom, how deep it went (kernel/stack.c).

The TCP world is tests/test_v1210.py's, the key and its checker tests/test_v1310.py's, the NAS
tests/test_v1360.py's. Each rule is taken out again, one at a time: each must be noticed.

Nothing here was observed on a console.
"""
import ctypes
import os
from pathlib import Path
import random
import struct
import subprocess
import sys
import types
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig  # noqa: E402
from native_video import FatEntry, SECTOR_HOOK, load_renderer  # noqa: E402
from verify_elf import verify  # noqa: E402
import test_v1210 as socks  # noqa: E402
import test_v1237 as ahead  # noqa: E402
import test_v1310 as key  # noqa: E402
import test_v1360 as v  # noqa: E402
import test_v1380 as h  # noqa: E402

HOST = ROOT / "build/host-tests"
OK = 0
NL = chr(10)


# ---------------------------------------------------------------- 1. TCP ----
class TcpStats(ctypes.Structure):                   # include/sock.h
    _fields_ = [(n, ctypes.c_uint32) for n in ("ahead", "again", "resent", "full", "shut", "probes", "said_again",
                                               "sacked")]                  # V1.44.0: the last one.


PAGE = random.Random(142).randbytes(300000)
PROBE_RULE = ("    if (!length && !(g->flags & FIN) && seq != s->rcv && seq - s->rcv >= room_of(s)) {", "    if (0) {")
SAID_AGAIN_RULE = ("        && now_ms - s->reopened_at >= XO_SOCK_REOPEN_MS) {", "        && 0) {")


def world(test, lib=None):
    """tests/test_v1210.py's world, over the kernel's sock.c or over one with a rule taken out."""
    socks.library()
    saved = socks._LIB[:]
    if lib is not None:
        socks._LIB[:] = [lib]
    try:
        return socks.World(test)
    finally:
        socks._LIB[:] = saved


def counts(w):
    s = TcpStats()
    w.lib.xo_socks_take_stats(w.n, ctypes.byref(s))
    return s


def stalled(test, lib=None, lose=1, probing=False, wait=3000):
    """A page longer than the ring and a program that reads nothing: the window shuts. Then the program reads
    everything at once, and the console's next `lose` empty acknowledgements are lost on the way. `probing`:
    the server does what Linux does about a window it believes shut: every 200 ms, an empty segment numbered
    one before its next byte. Whether the whole page came, after how long, the counts."""
    w = world(test, lib)
    w.listen[(socks.SERVER, 443)] = (PAGE, False)
    c = w.open("example.com")
    w.run(100)
    w.send(c, b"GET")
    w.run(3000)
    peer = w.peer()
    test.assertEqual([i[1] for i in w.sent if i[0] == "tcp"][-1]["window"], 0)      # Shut, and said so.
    test.assertEqual((peer.una - peer.isn - 1) & 0xffffffff, socks.RING)
    counts(w)
    left = {"n": lose}

    def drop(kind, s):
        if kind == "tcp" and not s["data"] and s["flags"] == socks.ACK and left["n"]:
            left["n"] -= 1
            return True
        return False
    w.drop = drop
    got = bytearray(w.receive(c, 200000))
    start = probed = w.now
    while w.now - start < wait and len(got) < len(PAGE):
        w.pump()
        w.serve()
        if probing and peer.window == 0 and w.now - probed >= 200:
            probed = w.now
            w.deliver(socks.tcp_segment(peer.nxt - 1, peer.rcv, socks.ACK, source=peer.address,
                                        source_port=peer.port, port=peer.console_port))
        w.pump()
        got += w.receive(c)
        w.now += 10
    return bytes(got) == PAGE, w.now - start, counts(w)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class WindowTests(unittest.TestCase):
    def test_the_window_said_again(self):
        whole, took, s = stalled(self, lose=1)
        self.assertTrue(whole)                          # Its first saying lost: said again 50 ms later.
        self.assertLess(took, 1000)
        self.assertGreaterEqual(s.said_again, 1)
        self.assertEqual(s.probes, 0)

    def test_a_probe_is_answered(self):
        whole, took, s = stalled(self, lose=3, probing=True)
        self.assertTrue(whole)                          # All three lost: the server asks, and hears.
        self.assertLess(took, 1500)
        self.assertGreaterEqual(s.probes, 1)
        self.assertEqual(s.said_again, 2)

    def test_said_again_twice_and_no_more(self):
        whole, took, s = stalled(self, lose=3, wait=2000)
        self.assertFalse(whole)                         # A server that never asks: nothing more to be done.
        self.assertEqual((s.said_again, s.probes), (2, 0))

    def test_nothing_lost_nothing_added(self):
        whole, took, s = stalled(self, lose=0)
        self.assertTrue(whole)
        self.assertEqual(s.probes, 0)

    def test_each_rule_taken_out_is_noticed(self):
        """As before V1.42.0: the probe unanswered, the window said once."""
        mute = ahead.variant("v1420-mute", *PROBE_RULE)
        self.assertFalse(stalled(self, mute, lose=3, probing=True, wait=4000)[0])
        once = ahead.variant("v1420-once", *SAID_AGAIN_RULE)
        self.assertFalse(stalled(self, once, lose=1, wait=4000)[0])
        self.assertTrue(stalled(self, once, lose=1, probing=True)[0])      # The probe alone is enough,
        self.assertTrue(stalled(self, mute, lose=1)[0])                    # and so is the second saying.

    def test_empty_segments(self):
        k = ahead.Link()
        k.give(0)                                       # Where we are: an acknowledgement, nothing to answer.
        self.assertEqual(k.said(), [])
        k.give(100)                                     # Ahead, inside our window: none either.
        self.assertEqual(k.said(), [])
        k.give(0, far=-1)                               # One before: a probe. What we expect, our whole room.
        self.assertEqual(k.said(), [(0, 65535)])
        k.give(70000)                                   # Past our window.
        self.assertEqual(k.said(), [(0, 65535)])
        k.give(0, far=-1)
        k.give(0, far=-1)                               # Two before our turn: one answer.
        self.assertEqual(k.said(), [(0, 65535)])
        k.give(0, b"x", far=-1)                         # A keep-alive with a byte we had: answered as before.
        self.assertEqual(k.said(), [(0, 65535)])
        self.assertEqual(k.said(), [])
        self.assertEqual(k.read(), b"")                 # And nothing of all that was taken for data.
        self.assertEqual(counts(k.w).probes, 4)

    def test_a_block_asked_ahead_waits_whole(self):
        """The network drive's answer to a read of 64 KiB (65620 bytes) while the program is busy."""
        w = world(self)
        w.listen[(socks.SERVER, 443)] = (PAGE[:65620], False)
        c = w.open("example.com")
        w.run(100)
        w.send(c, b"GET")
        w.run(3000)                                     # Nothing read.
        peer = w.peer()
        self.assertEqual((peer.una - peer.isn - 1) & 0xffffffff, 65620)     # All of it came and waits.
        self.assertGreaterEqual(min(i[1]["window"] for i in w.sent if i[0] == "tcp"), socks.RING - 65620)
        s = counts(w)
        self.assertEqual((s.shut, s.full, s.probes, s.said_again), (0, 0, 0, 0))
        self.assertEqual(w.receive(c, 70000), PAGE[:65620])

    def test_the_form(self):
        header = (ROOT / "include/sock.h").read_text(encoding="utf-8")
        self.assertIn("#define XO_SOCK_RING 131072u\n", header)
        self.assertIn("#define XO_SOCK_REOPEN_MS 50u", header)
        self.assertIn("#define XO_SOCK_REOPEN_SAYS 2u", header)     # Fewer than three alike.
        self.assertIn("    u32 ahead, again, resent, full, shut, probes, said_again;\n", header)
        self.assertEqual(socks.RING, 131072)
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        beat = main[main.index("static void nas_beat(void) {"):]
        beat = beat[:beat.index(NL + "}" + NL)]
        self.assertIn("    if (tcp.probes || tcp.said_again) {", beat)
        self.assertIn('" SONDES REPONDUES, FENETRE REDITE "', beat)
        self.assertLessEqual(len("TCP 5S : 4294967295 SONDES REPONDUES, FENETRE REDITE 4294967295"), 99)


# ------------------------------------------------- 2. the key's writer ----
OLD = bytes((i * 5 + 1) & 255 for i in range(1300))
NEW = bytes((i * 3 + 7) & 255 for i in range(2000))
SAME = bytes((i * 11 + 2) & 255 for i in range(1300))       # As long as OLD: the same number of clusters.
NEWER = bytes((i * 13 + 5) & 255 for i in range(700))
LAST = bytes((i * 17 + 9) & 255 for i in range(1600))
SAC = {"Sac": {"%02d fichier.txt" % i: bytes([65 + i]) * (300 + 97 * i) for i in range(10)}, "Audio": {}}
# A folder with one place left in its cluster (512 bytes: 16 places; ".", ".." and 13 short names).
PLEIN = {"PLEIN": {"F%02d.BIN" % i: bytes([i]) * 600 for i in range(1, 14)}, "Audio": {}}
_libs = {}


def built(*changes):
    """kernel/fat_write.c as tests/test_v1310.py builds it, with these rules changed (none: the kernel's)."""
    if changes not in _libs:
        text = key.SOURCE.read_text(encoding="utf-8")
        for old, new in changes:
            assert text.count(old) == 1, old
            text = text.replace(old, new)
        HOST.mkdir(parents=True, exist_ok=True)
        source = HOST / ("v1420-fatw-%d-%d.c" % (os.getpid(), len(_libs)))
        source.write_text(text, encoding="utf-8", newline=NL)
        saved = key.SOURCE
        key.SOURCE = source
        try:
            _libs[changes] = key.build()
        finally:
            key.SOURCE = saved
    return _libs[changes]


def kept(sectors, blocks):
    """What a key holds, as an image to start another key from."""
    return types.SimpleNamespace(sectors=dict(sectors), blocks=blocks)


def replace(lib, folder, name, payload):
    path = "%s/%s" % (folder, name)
    room = ctypes.create_string_buffer(payload, len(payload)) if payload else None
    return lib.xo_fatw_replace(path.encode(), (path + ".new").encode(), name.encode(), room, len(payload), key.STAMP)


def read_tree(sectors, where):
    try:
        return key.check(sectors, cut=True), None
    except key.Broken as e:
        return None, "%s: %s" % (where, e)


def twins_after_a_cut(lib):
    """A file renamed, the power cut at every write. Where both names are left on one chain, either may be
    deleted first: the other keeps its bytes; the last one deleted gives the clusters back."""
    image = key.make_image()
    folder, old, new = "Pictures", "Notes.txt", "Un nom bien plus long.txt"
    first = key.find_first(image.sectors, folder + "/" + old)
    seen = 0
    for cut in range(0, 80):
        k = key.Key(image, cut_at=cut)
        key.opened(lib, k)
        code = lib.xo_fatw_rename((folder + "/" + old).encode(), new.encode())
        state = dict(k.sectors)
        tree, problem = read_tree(state, "rename cut after %d writes" % cut)
        if problem:
            return problem
        if old in tree[folder] and new in tree[folder]:
            seen += 1
            for gone, stays in ((old, new), (new, old)):
                k2 = key.Key(kept(state, image.blocks))
                key.opened(lib, k2)
                where = "cut after %d writes, %r deleted first" % (cut, gone)
                if lib.xo_fatw_delete((folder + "/" + gone).encode()) != OK:
                    return where + ": refused"
                after, problem = read_tree(k2.view(), where)
                if problem:
                    return problem
                if gone in after[folder] or after[folder].get(stays) != b"hello":
                    return where + ": the other one lost its bytes"
                if lib.xo_fatw_delete((folder + "/" + stays).encode()) != OK:
                    return where + ": the other one refused"
                after, problem = read_tree(k2.view(), where)
                if problem:
                    return problem
                if stays in after[folder] or key.tables(k2.view(), key.volume(k2.view()))[0][first] & 0x0fffffff:
                    return where + ": the clusters were never given back"
        if code == OK:
            break
    else:
        return "the rename never ended"
    return None if seen else "no cut left the two names"


def kernel_reads(sectors, folder, name):
    """What the kernel's own reader (kernel/fat.c, as the console will read the key at its next start) gives for
    the file `name` of the root's folder `folder`: its bytes, or None."""
    lib = load_renderer()

    def read(lba, out):
        ctypes.memmove(out, sectors.get(lba, bytes(512)), 512)
        return 0
    hook = SECTOR_HOOK(read)
    fs = ctypes.create_string_buffer(lib.xo_test_fat_bytes())
    if lib.xo_fat_mount(fs, ctypes.cast(hook, ctypes.c_void_p)):
        return None

    def listing(directory):
        out = []
        while True:
            entries, count, more = (FatEntry * 64)(), ctypes.c_uint32(), ctypes.c_uint32()
            if lib.xo_fat_list(fs, directory, len(out), entries, 64, ctypes.byref(count), ctypes.byref(more)):
                return []
            out += [(e.name.decode("ascii"), e.directory, e.size, e.cluster) for e in entries[:count.value]]
            if not more.value or not count.value:
                return out
    inside = next((e for e in listing(0) if e[0].lower() == folder.lower() and e[1]), None)
    found = inside and next((e for e in listing(inside[3]) if e[0].lower() == name.lower() and not e[1]), None)
    if not found:
        return None
    room, done = ctypes.create_string_buffer(found[2] + 1), ctypes.c_uint32()
    if lib.xo_fat_read(fs, found[3], found[2], 0, room, found[2], ctypes.byref(done)) or done.value != found[2]:
        return None
    return room.raw[:found[2]]


def whole_copy(sectors, allowed, where, folder="Audio", name="Partie.sta"):
    """A whole copy stands under one of the two names: for the checker, and for the kernel's own reader."""
    tree, problem = read_tree(sectors, where)
    if problem:
        return problem
    files = tree[folder]
    if not any(isinstance(x, bytes) and x in allowed for x in (files.get(name), files.get(name + ".new"))):
        return where + ": no whole copy under either name"
    if not any(kernel_reads(sectors, folder, n) in allowed for n in (name, name + ".new")):
        return where + ": the kernel's reader finds no whole copy under either name"
    return None


def replaced_and_cut(lib, old=OLD, new=NEW, second_step=5):
    """A file replaced, the power cut at every write; then replaced again, cut again at every write (from
    where the new file was left alone) or every `second_step` writes (elsewhere); then replaced for good."""
    image = key.make_image()
    k0 = key.Key(image)
    key.opened(lib, k0)
    if replace(lib, "Audio", "Partie.sta", old) != OK:
        return "the first writing failed"
    base, alone = dict(k0.view()), 0
    for cut in range(0, 300):
        k1 = key.Key(kept(base, image.blocks), cut_at=cut)
        key.opened(lib, k1)
        code = replace(lib, "Audio", "Partie.sta", new)
        state, where = dict(k1.sectors), "cut after %d writes" % cut
        problem = whole_copy(state, (old, new), where)
        if problem:
            return problem
        files = key.check(state, cut=True)["Audio"]
        orphan = "Partie.sta" not in files and files.get("Partie.sta.new") == new
        alone += orphan
        k2 = key.Key(kept(state, image.blocks))
        key.opened(lib, k2)
        if replace(lib, "Audio", "Partie.sta", NEWER) != OK:
            return where + ": the next writing was refused"
        after, problem = read_tree(k2.view(), where + ", then written again")
        if problem:
            return problem
        if after["Audio"] != {"Partie.sta": NEWER}:
            return where + ", then written again: %r" % sorted(after["Audio"])
        if kernel_reads(k2.view(), "Audio", "Partie.sta") != NEWER:
            return where + ", then written again: the kernel's reader does not find it"
        for cut2 in range(0, 300, 1 if orphan else second_step):
            k3 = key.Key(kept(state, image.blocks), cut_at=cut2)
            key.opened(lib, k3)
            code3 = replace(lib, "Audio", "Partie.sta", NEWER)
            state2, where2 = dict(k3.sectors), "%s, then after %d more" % (where, cut2)
            problem = whole_copy(state2, (old, new, NEWER), where2)
            if problem:
                return problem
            if code3 == OK:
                break
            if orphan or cut2 % (3 * second_step) == 0:
                k4 = key.Key(kept(state2, image.blocks))
                key.opened(lib, k4)
                if replace(lib, "Audio", "Partie.sta", LAST) != OK:
                    return where2 + ": the last writing was refused"
                after, problem = read_tree(k4.view(), where2 + ", then written for good")
                if problem:
                    return problem
                if after["Audio"] != {"Partie.sta": LAST}:
                    return where2 + ", then written for good: %r" % sorted(after["Audio"])
        else:
            return where + ": the second writing never ended"
        if code == OK:
            break
    else:
        return "the writing never ended"
    return None if alone else "no cut left the new file alone"


def replaced_same_size(lib):
    return replaced_and_cut(lib, OLD, SAME, second_step=25)


def twins_in_a_tree(lib):
    """A folder deleted whole while two of its entries stand on one chain: stopped after each entry and taken
    up again, never an entry left on free clusters; at the end everything is given back."""
    image = key.make_image(SAC)
    state = None
    for cut in range(0, 80):
        k = key.Key(image, cut_at=cut)
        key.opened(lib, k)
        code = lib.xo_fatw_rename(b"Sac/09 fichier.txt", b"Un nom bien plus long.txt")
        tree, problem = read_tree(dict(k.sectors), "rename cut after %d writes" % cut)
        if problem:
            return problem
        if "09 fichier.txt" in tree["Sac"] and "Un nom bien plus long.txt" in tree["Sac"]:
            state = dict(k.sectors)
            break
        if code == OK:
            break
    if state is None:
        return "no cut left the two names"
    for stop in range(1, 14):
        k2 = key.Key(kept(state, image.blocks))
        key.opened(lib, k2)
        tick = key.TICK(lambda done, total, stop=stop: done >= stop)
        deleted = ctypes.c_uint32()
        code = lib.xo_fatw_delete_tree(b"Sac", ctypes.cast(tick, ctypes.c_void_p), ctypes.byref(deleted))
        where = "stopped after %d entries" % stop
        if code not in (OK, key.STOPPED):
            return "%s: code %d" % (where, code)
        tree, problem = read_tree(k2.view(), where)
        if problem:
            return problem
        if code == key.STOPPED and lib.xo_fatw_delete_tree(b"Sac", None, ctypes.byref(deleted)) != OK:
            return where + ": not taken up again"
        try:
            tree = key.check(k2.view())                 # Strictly: no cluster lost, FSInfo's count right.
        except key.Broken as e:
            return "%s, then deleted: %s" % (where, e)
        if "Sac" in tree:
            return where + ": the folder is still there"
    return None


class Flaky(key.Key):
    """A key whose `fail_at`-th read fails: that one only, or (`for_good`) every read from then on."""

    def __init__(self, image, **options):
        self.reads_done, self.fail_at, self.for_good = 0, None, False
        super().__init__(image, **options)

    def failing(self):
        self.reads_done += 1
        if self.fail_at is None:
            return False
        return self.reads_done == self.fail_at or (self.for_good and self.reads_done > self.fail_at)

    def read(self, lba, out):
        return 1 if self.failing() else super().read(lba, out)

    def read_many(self, lba, count, out):
        return 1 if self.failing() else super().read_many(lba, count, out)


WORKS = (
    ("a copy", lambda lib: key.copy_file(lib, "PLEIN/Un fichier au nom long.bin", key.LONG[:3000])),
    ("a folder", lambda lib: lib.xo_fatw_folder(b"PLEIN/Un dossier au nom long", key.STAMP)),
    ("a rename", lambda lib: lib.xo_fatw_rename(b"PLEIN/F01.BIN", b"Un nom bien plus long.bin")),
    ("a file replaced", lambda lib: replace(lib, "PLEIN", "F02.BIN", key.LONG[:1500])),
)


def reads_that_fail(lib, works=WORKS, for_good_step=3):
    """Each read of each piece of work failing in turn, once or for good: whatever the work answers, the key
    holds no entry on free clusters, no chain through one, no cluster two files share."""
    image = key.make_image(PLEIN)
    for name, work in works:
        dry = Flaky(image)
        key.opened(lib, dry)
        before = dry.reads_done
        if work(lib) != OK:
            return name + ": refused with every read right"
        total = dry.reads_done - before
        for for_good in (False, True):
            for i in range(1, total + 1, for_good_step if for_good else 1):
                k = Flaky(image)
                key.opened(lib, k)
                k.fail_at, k.for_good = k.reads_done + i, for_good
                work(lib)
                try:
                    key.check(k.view(), image.sectors, cut=True)
                except key.Broken as e:
                    return "%s, read %d of %d failing%s: %s" % (name, i, total, " for good" if for_good else "", e)
    return None


def copy_and_folder_only(lib):
    return reads_that_fail(lib, WORKS[:2])


SMALL = ("#define TREE_FIRSTS 2048u", "#define TREE_FIRSTS 4u")
# What is taken out, and the scene that must notice.
FAULTS = [
    ("a twin's clusters given back", [("f->cluster && !others) code = give_back", "f->cluster) code = give_back")],
     twins_after_a_cut),
    ("a twin's clusters given back, a file replaced", [("f->cluster && !others) code = give_back",
                                                        "f->cluster) code = give_back")], replaced_same_size),
    ("a twin not looked for in a tree", [("there && !tree.twins);", "there);")], twins_in_a_tree),
    ("more entries than are compared", [SMALL, ("        else tree.twins = 1;" + NL, "")], twins_in_a_tree),
    ("an entry that stands, its clusters given back",
     [("            if (stands == 1u) code = XO_FATXW_OK;" + NL + "            else if (stands == 2u) piece.kept = 1;" + NL,
       "            (void)stands;" + NL)], copy_and_folder_only),
    ("a folder's entry that stands, its cluster given back",
     [("            if (stands == 1u) return XO_FATXW_OK;" + NL, "            (void)stands;" + NL),
      ("            if (stands == 2u) return code;      /* Not known: its cluster stays taken (lost at worst). */" + NL,
       "")], copy_and_folder_only),
    ("a folder's new cluster given back under it",
     [("        if (!fat_get(last, &link) && link >= 0x0ffffff8u) untake(added);", "        (void)link;" + NL
       + "        untake(added);")], copy_and_folder_only),
    ("the new file left alone deleted first",
     [("        if (!code) code = xo_fatw_rename(fresh, name);" + NL
       + "        else if (code == XO_FATXW_NOT_FOUND) code = XO_FATXW_OK;",
       "        if (code == XO_FATXW_NOT_FOUND) code = XO_FATXW_OK;")], replaced_and_cut),
]


def noticed(lib, scene):
    try:
        return scene(lib) is not None
    except Exception:
        return True


class KeyTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = built()

    def test_two_names_on_one_chain(self):
        self.assertIsNone(twins_after_a_cut(self.lib))

    def test_a_file_replaced_cut_twice(self):
        self.assertIsNone(replaced_and_cut(self.lib))

    def test_a_file_replaced_by_one_as_long(self):
        self.assertIsNone(replaced_same_size(self.lib))

    def test_a_folder_deleted_with_two_names_on_one_chain(self):
        self.assertIsNone(twins_in_a_tree(self.lib))
        self.assertIsNone(twins_in_a_tree(built(SMALL)))        # More entries than are compared: each looks.

    def test_reads_that_fail(self):
        self.assertIsNone(reads_that_fail(self.lib))

    def test_a_new_file_left_alone_takes_its_name(self):
        """Only "name.new" is there (cut after the old file went): the next writing, refused at once (a key that
        keeps nothing more), still leaves it under its name."""
        image = key.make_image()
        k = key.Key(image)
        key.opened(self.lib, k)
        self.assertEqual(key.copy_file(self.lib, "Audio/Partie.sta.new", NEW), OK)
        state = dict(k.view())
        k2 = key.Key(kept(state, image.blocks))
        key.opened(self.lib, k2)
        self.assertEqual(replace(self.lib, "Audio", "Partie.sta", NEWER), OK)
        self.assertEqual(key.check(k2.view())["Audio"], {"Partie.sta": NEWER})
        for cut in range(1, 12):                        # Cut right after it took its name, and a little later.
            k3 = key.Key(kept(state, image.blocks), cut_at=cut)
            key.opened(self.lib, k3)
            replace(self.lib, "Audio", "Partie.sta", NEWER)
            self.assertIsNone(whole_copy(dict(k3.sectors), (NEW, NEWER), "cut after %d writes" % cut))

    def test_nothing_else_changed(self):
        """With no cut and no failing read, the writer does what it did: tests/test_v1310.py's scenes."""
        self.assertTrue(key.all_good(self.lib))

    def test_what_is_refused(self):
        image = key.make_image()
        k = key.Key(image)
        key.opened(self.lib, k)
        before = dict(k.view())
        self.assertEqual(replace(self.lib, "APP", "PULSAR.SAV", OLD), key.PROTECTED)     # Never a .SAV.
        self.assertEqual(replace(self.lib, "Content", "x.bin", OLD), key.PROTECTED)
        self.assertEqual(replace(self.lib, "Nulle part", "x.bin", OLD), key.NOT_FOUND)   # Its folder must be there.
        self.assertEqual(self.lib.xo_fatw_replace(None, b"a.new", b"a", None, 0, 0), key.BAD_NAME)
        self.assertEqual(k.view(), before)
        self.assertEqual(replace(self.lib, "Audio", "Vide.txt", b""), OK)               # An empty file.
        self.assertEqual(key.check(k.view())["Audio"], {"Vide.txt": b""})

    def test_each_rule_taken_out_is_noticed(self):
        for name, changes, scene in FAULTS[:4]:
            with self.subTest(name):
                self.assertTrue(noticed(built(*changes), scene), name)

    def test_each_rule_taken_out_is_noticed_2(self):
        for name, changes, scene in FAULTS[4:]:
            with self.subTest(name):
                self.assertTrue(noticed(built(*changes), scene), name)

    def test_the_kernel_s_side(self):
        disk = (ROOT / "kernel/disk.c").read_text(encoding="utf-8")
        body = disk[disk.index("u32 xo_disk_key_replace("):]
        body = body[:body.index(NL + "}" + NL)]
        self.assertIn("code = xo_fatw_protected(path) || xo_fatw_protected(folder) ? XO_FATXW_PROTECTED : key_writer();",
                      body)
        self.assertIn("    if (!code) code = xo_fatw_replace(path, fresh, name, data, bytes, stamp);", body)
        self.assertNotIn("xo_fatw_begin(", body)        # The sequence is the writer's own now.
        self.assertIn("    xo_fat_forget(&volume);", body)
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        # Both names are looked for by those who read: a cut between the two leaves ".new" alone.
        self.assertIn("(file_in(fs, saves, name, cluster, size) || file_in(fs, saves, fresh, cluster, size));", main)
        self.assertIn('!file_in(fs, games, FAVORITES_FILE ".new", &cluster, &size))', main)
        writer = key.SOURCE.read_text(encoding="utf-8")
        self.assertEqual(writer.count("delete_found("), 3)              # Its definition, a file, a tree's entry.
        self.assertIn("code = delete_found(&f, 0);", writer)            # A file alone: always looked for.


# -------------------------------------------- 3. the shares of a server ----
class Sly(v.Nas):
    """A NAS whose answer to NetrShareEnum says a verifier of `auth` bytes. `honest`: the true answer, then the
    8 bytes that go before a verifier and the verifier; else no stub at all and `extra` bytes more than the
    verifier (8 are needed)."""

    def __init__(self, *args, auth=16, extra=0, honest=False, **options):
        super().__init__(*args, **options)
        self.auth, self.extra, self.honest = auth, extra, honest

    def rpc(self, pdu):
        kind, call = pdu[2], struct.unpack_from("<I", pdu, 12)[0]
        if kind != 0:
            return super().rpc(pdu)
        if self.honest:
            whole = super().rpc(pdu)
            stub = whole[24:]
            pad = -len(stub) % 4
            body = whole[16:24] + stub + bytes(pad) + struct.pack("<BBBBI", 10, 2, pad, 0, 0) + bytes(self.auth)
        else:
            self.rpc_calls.append(kind)
            body = struct.pack("<IHBB", 0, 0, 0, 0) + bytes(self.auth + self.extra)
        return struct.pack("<BBBB4sHHI", 5, 0, 2, 3, b"\x10\0\0\0", 16 + len(body), self.auth, call) + body


OLD_CHECK = ("size < 24u + tail || p + size > got)", "size < 24u + auth || p + size > got)")


def dressed(lib):
    for name in ("xo_nas_connect", "xo_nas_result", "xo_fat_list", "xo_fat_read"):
        getattr(lib, name).restype = ctypes.c_uint32
    lib.xo_nas_volume.restype = ctypes.c_void_p
    lib.xo_fat_list.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32,
                                ctypes.c_void_p, ctypes.c_void_p]
    return lib


def old_library():
    """kernel/smb.c with the check as it was before V1.42.0, as a library of its own."""
    text = (ROOT / "kernel/smb.c").read_text(encoding="utf-8")
    assert text.count(OLD_CHECK[0]) == 1
    HOST.mkdir(parents=True, exist_ok=True)
    source = HOST / "v1420-smb-old.c"
    source.write_text(text.replace(*OLD_CHECK), encoding="utf-8", newline=NL)
    objects = []
    for name, path in (("digest", ROOT / "kernel/digest.c"), ("smb", source), ("nas", ROOT / "kernel/nas.c"),
                       ("fat", ROOT / "kernel/fat.c")):
        obj = HOST / ("v1420-old-" + name + ".obj")
        result = subprocess.run([find_zig(), "clang", *v.PC, "-c", str(path), "-o", str(obj)], capture_output=True,
                                text=True)
        assert not result.returncode, result.stderr[-3000:]
        objects.append(str(obj))
    dll = HOST / "v1420-old.dll"
    result = subprocess.run([find_zig(), "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64",
                             "/out:" + str(dll), *("/export:" + e for e in v.EXPORTS), *objects],
                            capture_output=True, text=True)
    assert not result.returncode, result.stdout[-3000:] + result.stderr[-3000:]
    return dressed(ctypes.CDLL(str(dll)))


class SharesTests(h.Harness):
    def server(self, **sly):
        rng = random.Random(11)
        self.media = v.tree(rng)
        self.wire = v.Wire(lambda k: Sly(self.media, random.Random(300 + k), address="192.168.1.20",
                                         shares={"Media": self.media}, listed=[("Media", 0), ("Films", 0)], **sly),
                           rng)
        self.memory = ctypes.create_string_buffer(v.NAS_MEMORY + 64)
        self.nas = ctypes.create_string_buffer(65536)
        self.lib.xo_nas_init(self.nas, self.memory, ctypes.byref(self.wire.io), ctypes.byref(self.wire.link))
        self.give(0, "192.168.1.20")

    def test_a_verifier_and_nothing_before_it(self):
        for extra in (0, 1, 7):
            with self.subTest(extra=extra):
                self.server(auth=16, extra=extra)
                self.assertEqual(self.listing(), 1)                     # Refused: nothing listed, nothing copied.
                self.assertEqual(self.lib.xo_nas_result(self.nas), v.BAD_ANSWER)

    def test_a_true_verifier_is_stepped_over(self):
        self.server(auth=16, honest=True)
        self.assertEqual([e[0] for e in self.listing()], ["Films", "Media"])
        self.check_clean()

    def test_the_old_check_ran_off_the_room(self):
        """The same answer given to the check as it was: the process does not come back from it."""
        result = subprocess.run([sys.executable, str(Path(__file__).resolve()), "--old-shares"],
                                capture_output=True, text=True, timeout=300)
        self.assertNotIn("CAME BACK", result.stdout)
        self.assertNotEqual(result.returncode, 0)

    def test_the_form(self):
        text = (ROOT / "kernel/smb.c").read_text(encoding="utf-8")
        self.assertIn("            u32 tail = auth ? auth + 8u : 0u;" + NL, text)
        self.assertIn("                u32 bytes = size - 24u - tail;" + NL, text)
        self.assertEqual(text.count(OLD_CHECK[0]), 1)
        self.assertNotIn(OLD_CHECK[1], text)


def old_shares():
    """Run apart (see test_the_old_check_ran_off_the_room): it is meant not to come back."""
    case = SharesTests("test_the_form")
    case.lib = old_library()
    case.server(auth=16, extra=0)
    case.listing()
    print("CAME BACK")


# ------------------------------------------------ 4. the kernel's stack ----
_stack = []


def stack_library():
    if _stack:
        return _stack[0]
    HOST.mkdir(parents=True, exist_ok=True)
    obj, dll = HOST / "v1420-stack.obj", HOST / ("v1420-stack-%d.dll" % os.getpid())
    result = subprocess.run([find_zig(), "clang", "--target=x86_64-pc-windows-msvc", "-ffreestanding", "-fno-builtin",
                             "-fno-stack-protector", "-nostdinc", "-std=c11", "-Os", "-Wall", "-Wextra", "-Wshadow",
                             "-Werror", "-I", str(ROOT / "include"), "-c", str(ROOT / "kernel/stack.c"), "-o",
                             str(obj)], capture_output=True, text=True)
    assert not result.returncode, result.stderr[-3000:]
    exports = ("xo_stack_prepare", "xo_stack_marked", "xo_stack_used")
    result = subprocess.run([find_zig(), "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64",
                             "/out:" + str(dll), *("/export:" + e for e in exports), str(obj)],
                            capture_output=True, text=True)
    assert not result.returncode, result.stdout[-3000:] + result.stderr[-3000:]
    lib = ctypes.CDLL(str(dll))
    lib.xo_stack_prepare.restype = None
    lib.xo_stack_prepare.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
    lib.xo_stack_marked.restype = lib.xo_stack_used.restype = ctypes.c_uint32
    lib.xo_stack_marked.argtypes = [ctypes.c_void_p]
    lib.xo_stack_used.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
    _stack.append(lib)
    return lib


WORDS, MARK_WORDS = 4096, 16


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class StackTests(unittest.TestCase):
    def room(self, fill=0xa5a5a5a5):
        words = (ctypes.c_uint32 * WORDS)(*([fill] * WORDS))
        base = ctypes.addressof(words)
        return words, base, base + 4 * WORDS

    def test_prepared(self):
        lib = stack_library()
        words, base, top = self.room()
        lib.xo_stack_prepare(base, base + 4 * 3000)
        self.assertEqual(list(words[:MARK_WORDS]), [0x50494c45 ^ i for i in range(MARK_WORDS)])
        self.assertEqual(set(words[MARK_WORDS:3000]), {0})              # Cleared up to where it was told,
        self.assertEqual(set(words[3000:]), {0xa5a5a5a5})               # and not a word further.
        self.assertEqual(lib.xo_stack_marked(base), 1)

    def test_the_mark(self):
        lib = stack_library()
        words, base, top = self.room()
        lib.xo_stack_prepare(base, top)
        for i in range(MARK_WORDS):
            for bit in (0, 7, 31):
                kept_word = words[i]
                words[i] = kept_word ^ (1 << bit)
                self.assertEqual(lib.xo_stack_marked(base), 0, (i, bit))        # Any bit of any word.
                words[i] = kept_word
        self.assertEqual(lib.xo_stack_marked(base), 1)
        words[MARK_WORDS] = 1                                             # Just above it: not the mark.
        self.assertEqual(lib.xo_stack_marked(base), 1)
        self.assertEqual(lib.xo_stack_marked(None), 0)

    def test_how_deep(self):
        lib = stack_library()
        words, base, top = self.room()
        lib.xo_stack_prepare(base, top)
        self.assertEqual(lib.xo_stack_used(base, top), 0)                # Never used.
        for at in (4000, 2500, 2501, 17, 16):
            words[at] = 0x80000000
            deepest = min(i for i in range(MARK_WORDS, WORDS) if words[i])
            self.assertEqual(lib.xo_stack_used(base, top), 4 * (WORDS - deepest), at)
        self.assertEqual(lib.xo_stack_used(base, top), 4 * (WORDS - MARK_WORDS))     # To the mark, not into it.
        self.assertEqual(lib.xo_stack_used(base, base), 0)
        self.assertEqual(lib.xo_stack_used(None, top), 0)

    def test_the_kernel_s_side(self):
        script = (ROOT / "arch/powerpc/kernel.ld").read_text(encoding="utf-8")
        self.assertIn("        __stack_bottom = .;" + NL + "        . += 0x10000;", script)
        symbols = verify((ROOT / "build/xenon.elf").read_bytes())["symbols"]
        self.assertEqual(symbols["__stack_top"] - symbols["__stack_bottom"], 0x10000)
        self.assertLessEqual(symbols["__bss_end"], symbols["__stack_bottom"])
        # The reserve left: the alarm the user chose the 11 December 2026 (512 KiB, as tests/test_v1235.py), not 1 MiB any
        # more: V1.74.0 leaves 1 009 KiB.
        self.assertGreaterEqual(0x400000 - symbols["__reserve_start"], 512 * 1024)
        self.assertIn('symbols["__stack_top"] - symbols["__stack_bottom"] == 0x10000',
                      (ROOT / "scripts/verify_elf.py").read_text(encoding="utf-8"))
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        start = main[main.index("__attribute__((noreturn)) void kernel_main(u32 dtb, u32 entry, u32 pir) {"):]
        # Before anything goes deeper: the first call of all.
        self.assertTrue(start[start.index(NL) + 1:].startswith("    u32 msr;" + NL + '    __asm__ volatile("mfmsr %0" : "=r"(msr));'
                                                                + NL + "    stack_boot();"))
        step = main[main.index("static void step(void) {"):]
        step = step[:step.index(NL + "}" + NL)]
        self.assertIn("    clock();" + NL + "    stack_watch();", step)
        boot = main[main.index("static __attribute__((noinline)) void stack_boot(void) {"):]
        boot = boot[:boot.index(NL + "}" + NL)]
        self.assertIn("    u32 *below = (u32 *)(((u32)&here - 1024u) & ~3u);", boot)
        self.assertIn("below > __stack_bottom + XO_STACK_MARK_WORDS && below < __stack_top", boot)
        watch = main[main.index("static void stack_watch(void) {"):]
        watch = watch[:watch.index(NL + "}" + NL)]
        self.assertIn('xo_netlog_line("PILE DU NOYAU : MARQUE ECRASEE, ETEINDRE ET RALLUMER LA CONSOLE");', watch)
        self.assertIn("    if (used < stack_told + 1024u) return;", watch)           # Said as it grows, not each time.
        self.assertIn('" OCTETS AU PLUS SUR "', watch)
        self.assertIn('"kernel/stack.c"', (ROOT / "scripts/build.py").read_text(encoding="utf-8"))


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class OrderTests(unittest.TestCase):
    def test_the_menu_starts_clean(self):
        """Found by the whole suite: tests/test_v1330.py leaves a list opened from a platform's page, and
        tests/test_v1340.py, run after it in the same process, went back to that page and not to the main menu.
        The menu's start forgets it (on the console the menu starts once: nothing changed there)."""
        menu = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
        start = menu[menu.index("void xo_menu_start(const struct xo_menu_info *info) {"):]
        self.assertIn("    menu.from_page = 0;", start[:start.index(NL + "}" + NL)])
        # The two, one after the other, in this very process (the library is the same one for both).
        suite = unittest.defaultTestLoader.loadTestsFromNames(
            ["test_v1330", "test_v1340.ListTests.test_a_search_its_rows_and_back_to_the_whole_list"])
        result = unittest.TestResult()
        suite.run(result)
        self.assertGreater(result.testsRun, 10)
        self.assertEqual([str(t) for t, _ in result.failures + result.errors], [])


class FormTests(unittest.TestCase):
    def test_the_documents(self):
        for name in ("AGENTS.md", "docs/VALIDATION.md", "docs/JALONS.md"):
            self.assertIn("V1.42.0", (ROOT / name).read_text(encoding="utf-8"), name)
        agents = (ROOT / "AGENTS.md").read_text(encoding="utf-8")
        for word in ("xo_fatw_replace", "kernel/stack.c", "XO_SOCK_RING"):
            self.assertIn(word, agents)


if __name__ == "__main__":
    if "--old-shares" in sys.argv:
        old_shares()
        sys.exit(0)
    unittest.main()

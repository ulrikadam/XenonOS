"""V1.13.0 (M143), on Windows x64, the user's "ok pour le corectif mais
ajoute ca aussi" of 6 December 2026:

- the HDMI sound prepared again after the 1080p's preparation and after
  the 720p's return (seen on the console with V1.12.0: the 1080p was
  silent, "Son sans XeLL" brought the sound back), as libxenon always runs
  xenon_sound_init after xenos_init;
- a Mac's discs read (kernel/hfs.c): HFS, HFS Plus, HFSX, an HFS Plus volume
  in an HFS wrapper, at the start of the disc or in an Apple partition map;
  alone against the discs of tests/hfs_image.py, then through the drive and
  the disc's page.

The discs are written from Apple's public descriptions; none was observed
on a console (the user's DVD was named "FORMAT HFS (MAC)" by V1.8.0, and its
kind is not known). What these tests prove is that the reader does what the
descriptions say, and that a damaged disc gives an error, never a read
outside the disc or past a buffer. kernel/main.c is checked by its form.
"""
import ctypes
import os
import random
import re
import struct
import unittest
from pathlib import Path
from dvd_sim import Drive, IsoImage
from hfs_image import SECTOR, UNIT, Big, HfsImage, Item, latin
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, FatEntry, MenuInfo, PadState,
                          load_renderer, load_variant, menu_goto, screen_text, snapshot)
from test_disc import READ8_HOOK, WRITE8_HOOK
from usb_sim import Simulator

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
HFS = (ROOT / "kernel/hfs.c").read_text(encoding="utf-8")
DISK = (ROOT / "kernel/disk.c").read_text(encoding="utf-8")
OK, READ_ERROR, NO_PARTITION, BAD_GEOMETRY, BAD_CHAIN = 0, 1, 2, 4, 5
UNTRIED, SIGNATURE, MAP, HEADER, EXTENTS, CATALOG, ROOT_STAGE, MOUNTED = range(8)
KIND_HFS, KIND_PLUS, KIND_X, KIND_WRAPPED = 1, 2, 3, 4
SECTOR_HOOK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p)
RUN_HOOK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p)
A, B, DOWN = 0x1000, 0x2000, 0x0002

LONG = bytes((i * 13 + i // 700) & 255 for i in range(23 * 4096 + 321))
TEXT = b"Bonjour depuis un disque de Mac.\r\nDeuxieme ligne.\r"
TREE = {
    "Lisez-moi.txt": TEXT,
    "Photos de vacances": {"Plage au matin.bmp": b"BM" + bytes(60), "Notes.txt": b"abc"},
    "Longue.bin": Item(LONG, pieces=12),
    "Vide.bin": b"",
    "\xc9t\xe9 \xe0 No\xebl.txt": b"accents",
    "Jeux": {"Niveau 1": {"Carte.dat": bytes(range(200))}},
    ".DS_Store": b"finder",
    "Ic\xf4ne cach\xe9e": Item(b"icon", invisible=True),
    "Dossier cach\xe9": Item(folder={"Dedans.txt": b"x"}, invisible=True),
}
PLUS_TREE = dict(TREE, **{"Film.mov": Big, "\0\0\0\0HFS+ Private Data": {}, ".journal": b"j" * 100})


class Report(ctypes.Structure):
    """struct xo_hfs_report of include/hfs.h."""
    _fields_ = [(name, ctypes.c_uint32) for name in ("stage", "kind", "mapped", "start", "block", "node", "files",
                                                      "folders")]


class Reader:
    """The reader alone, fed sectors straight from the image."""

    def __init__(self, lib, image, last=None, fail_at=None, fast=False):
        self.lib, self.image, self.runs = lib, image, []

        def read(sector, out):
            data = image.read(sector)
            if data is None or (fail_at is not None and sector == fail_at): return 1
            ctypes.memmove(out, data, SECTOR)
            return 0

        def run(sector, count, out):
            self.runs.append((sector, count))
            for i in range(count):
                data = image.read(sector + i)
                if data is None or (fail_at is not None and sector + i == fail_at): return 1
                ctypes.memmove(out + i * SECTOR, data, SECTOR)
            return 0

        self.hooks = (SECTOR_HOOK(read), RUN_HOOK(run))
        self.fs = ctypes.create_string_buffer(lib.xo_test_fat_bytes())
        self.last = len(image.sectors) - 1 if last is None else last
        self.code = lib.xo_hfs_mount(self.fs, ctypes.cast(self.hooks[0], ctypes.c_void_p), self.last)
        if fast and not self.code:
            lib.xo_hfs_fast(ctypes.cast(self.hooks[1], ctypes.c_void_p))
        self.report = Report.from_buffer_copy(ctypes.string_at(lib.xo_hfs_report(), ctypes.sizeof(Report)))

    def listing(self, directory=0, skip=0, limit=64):
        entries = (FatEntry * max(limit, 1))()
        count, more = ctypes.c_uint32(), ctypes.c_uint32()
        code = self.lib.xo_fat_list(self.fs, directory, skip, entries, limit, ctypes.byref(count), ctypes.byref(more))
        return code, [(e.name.decode("latin-1"), e.directory, e.size, e.cluster) for e in entries[:count.value]], \
            more.value

    def entry(self, name, directory=0):
        return next(e for e in self.listing(directory)[1] if e[0] == name)

    def content(self, entry, offset=0, length=None):
        length = entry[2] - offset if length is None else length
        buffer = ctypes.create_string_buffer(length + 2)
        buffer[length:length + 2] = b"\xa5\xa5"
        done = ctypes.c_uint32()
        code = self.lib.xo_fat_read(self.fs, entry[3], entry[2], offset, buffer, length, ctypes.byref(done))
        assert buffer.raw[length:] == b"\xa5\xa5", "written past the request"
        return code, buffer.raw[:done.value]

    def place(self, entry):
        sector, count = ctypes.c_uint32(), ctypes.c_uint32()
        code = self.lib.xo_hfs_place(entry[3], ctypes.byref(sector), ctypes.byref(count))
        return code, sector.value, count.value


def visible_tree(tree):
    out = {}
    for name, content in sorted(tree.items(), key=lambda kv: kv[0].lower()):
        if isinstance(content, Item):
            if content.invisible:
                continue
            content = content.folder if content.folder is not None else content.data
        if name.startswith(".") or name.startswith("\0"):
            continue
        out[name] = visible_tree(content) if isinstance(content, dict) else content
    return out


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class HfsReaderTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        self.readers = []

    def tearDown(self):
        for reader in self.readers:                     # Never a sector outside the disc.
            self.assertTrue(all(0 <= s <= reader.last for s in reader.image.reads), reader.image.reads[-5:])

    def reader(self, image, **options):
        reader = Reader(self.lib, image, **options)
        self.readers.append(reader)
        return reader

    def check_tree(self, reader, tree, directory=0, path=""):
        code, entries, more = reader.listing(directory, limit=512)
        self.assertEqual((code, more), (OK, 0), path)
        shown = visible_tree(tree)
        self.assertEqual([e[0] for e in entries], [latin(n) for n in shown], path)
        for (name, folder, size, place), (key, content) in zip(entries, shown.items()):
            child = path + "/" + key
            if isinstance(content, dict):
                self.assertEqual((folder, size), (1, 0), child)
                self.check_tree(reader, content, place, child)
            elif content is Big:                        # 4 GiB or more: shown empty, never read.
                self.assertEqual((folder, size, place), (0, 0, 0), child)
            else:
                want = reader.image.expected[child]
                self.assertEqual((folder, size), (0, len(want)), child)
                self.assertEqual(reader.content((name, folder, size, place)), (OK, want), child)

    # ---- every kind of volume
    def test_every_kind_and_layout(self):
        cases = [
            dict(kind="plus"), dict(kind="x"), dict(kind="plus", block=2048, node=8192),
            dict(kind="plus", block=512, node=4096, per_node=3), dict(kind="plus", catalog_pieces=11, per_node=4),
            dict(kind="plus", wrapper=(1024, 8, 3)), dict(kind="plus", wrapper=(2048, 4, 2), mapped=2048),
            dict(kind="plus", mapped=512), dict(kind="plus", mapped=2048), dict(kind="plus", mapped=2048, spacing=512),
            dict(kind="x", mapped=2048, at=37), dict(kind="plus", block=4096, per_node=2, catalog_pieces=3),
        ]
        for options in cases:
            with self.subTest(**{k: str(v) for k, v in options.items()}):
                image = HfsImage(PLUS_TREE, **options)
                reader = self.reader(image, fast=True)
                self.assertEqual((reader.code, reader.report.stage), (OK, MOUNTED))
                kind = KIND_WRAPPED if options.get("wrapper") else KIND_X if options["kind"] == "x" else KIND_PLUS
                self.assertEqual((reader.report.kind, reader.report.mapped, reader.report.start),
                                 (kind, 1 if options.get("mapped") else 0, image.start))
                self.assertEqual((reader.report.block, reader.report.node), (image.block, image.node))
                self.assertEqual((reader.report.files, reader.report.folders), (image.files, image.folders))
                self.check_tree(reader, PLUS_TREE)

    def test_hfs_the_old_kind(self):
        cases = [dict(), dict(block=512), dict(block=2048, first=4), dict(threads=True), dict(per_node=2),
                 dict(catalog_pieces=5, per_node=3), dict(mapped=2048), dict(mapped=2048, spacing=512, first=7)]
        for options in cases:
            with self.subTest(**{k: str(v) for k, v in options.items()}):
                image = HfsImage(TREE, kind="hfs", **options)
                reader = self.reader(image, fast=True)
                self.assertEqual((reader.code, reader.report.stage, reader.report.kind), (OK, MOUNTED, KIND_HFS))
                self.assertEqual((reader.report.block, reader.report.node), (image.block, 512))
                self.check_tree(reader, TREE)

    def test_one_sector_at_a_time_without_runs(self):
        for kind in ("plus", "hfs"):
            image = HfsImage(TREE, kind=kind)
            reader = self.reader(image)
            self.check_tree(reader, TREE)
            self.assertEqual(reader.runs, [])

    def test_whole_sectors_by_runs_never_across_pieces(self):
        for options in (dict(kind="plus"), dict(kind="plus", block=2048), dict(kind="hfs", block=2048, first=4)):
            with self.subTest(**options):
                image = HfsImage(TREE, **options)
                reader = self.reader(image, fast=True)
                entry = reader.entry("Longue.bin")
                for offset, length in ((0, None), (1, 100), (2047, 2), (2048, 4097), (5000, 9000), (3 * SECTOR, None),
                                       (len(LONG) - 5, None)):
                    code, data = reader.content(entry, offset, length)
                    self.assertEqual((code, data), (OK, LONG[offset:offset + (length or len(LONG) - offset)]))
                self.assertTrue(any(count >= 2 for _, count in reader.runs))
                self.assertTrue(all(count <= 16 for _, count in reader.runs))
                for sector, count in reader.runs:              # Never a junk sector between two pieces.
                    self.assertFalse([s for s in range(sector, sector + count) if image.sectors[s] == b"\xee" * SECTOR])

    def test_a_volume_off_the_sectors_is_read_a_piece_at_a_time(self):
        # HFS's blocks start 2560 bytes in, 1536 bytes each; the wrapper puts HFS Plus 7168 bytes in.
        for options in (dict(kind="hfs"), dict(kind="plus", wrapper=(1024, 8, 3))):
            image = HfsImage(TREE, **options)
            reader = self.reader(image, fast=True)
            self.check_tree(reader, TREE)
            entry = reader.entry("Longue.bin")
            self.assertEqual(reader.content(entry, 777, 30000), (OK, LONG[777:30777]))

    def test_names_as_latin_1(self):
        names = {"Caf\xe9 cr\xe8me.txt": b"1", "\xc0 \xc7a \xd1o\xebl \xff.txt": b"2", "Gr\xfc\xdfe \xe5\xf8.txt": b"3",
                 "šach € 日.txt": b"4", "Ångström.txt": b"5"}
        reader = self.reader(HfsImage(names), fast=True)
        code, entries, _ = reader.listing()
        self.assertEqual(code, OK)
        self.assertEqual(sorted(e[0] for e in entries), sorted(latin(n) for n in names))
        self.assertIn("sach ? ?.txt", [e[0] for e in entries])          # A mark without its letter: left out.
        table = re.search(r"static const u8 roman\[128\] = \{([^}]*)\}", HFS).group(1)
        values = [int(v, 16) for v in re.findall(r"0x[0-9a-f]+", table)]
        for b in range(0x80, 0x100):                    # The table says Latin-1 where Latin-1 has the letter.
            c = bytes([b]).decode("mac_roman")
            if 0xa0 <= ord(c) <= 0xff:
                self.assertEqual(values[b - 0x80], ord(c), hex(b))
        letters = "".join(bytes([b]).decode("mac_roman") for b in range(0x80, 0x100))
        classic = {"R%d " % i + letters[i:i + 20] + ".t": b"x" for i in range(0, 128, 20)}
        reader = self.reader(HfsImage(classic, kind="hfs"))
        code, entries, _ = reader.listing(limit=64)
        self.assertEqual(code, OK)
        shown = {"".join(chr(values[b - 0x80]) if b >= 0x80 else chr(b) for b in name.encode("mac_roman"))
                 for name in classic}
        self.assertEqual({e[0] for e in entries}, shown)

    def test_what_the_finder_hides_is_not_listed(self):
        reader = self.reader(HfsImage(PLUS_TREE))
        names = [e[0] for e in reader.listing(limit=100)[1]]
        for hidden in (".DS_Store", ".journal", "HFS+ Private Data", "Ic\xf4ne cach\xe9e", "Dossier cach\xe9"):
            self.assertFalse([n for n in names if hidden in n], hidden)
        self.assertIn("Lisez-moi.txt", names)

    def test_a_folder_listed_by_pages(self):
        tree = {"F%02d.TXT" % i: b"x" * (i + 1) for i in range(46)}
        for kind in ("plus", "hfs"):
            reader = self.reader(HfsImage(tree, kind=kind, per_node=5))
            got = []
            for skip in range(0, 46, 10):
                code, entries, more = reader.listing(skip=skip, limit=10)
                self.assertEqual(code, OK)
                self.assertEqual(more, 1 if skip + 10 < 46 else 0)
                got += [e[0] for e in entries]
            self.assertEqual(got, sorted(tree))

    def test_an_hfs_file_without_thread_is_found_in_the_folders_seen_or_the_catalog(self):
        image = HfsImage(TREE, kind="hfs")
        reader = self.reader(image)
        photos = reader.entry("Photos de vacances")
        notes = reader.entry("Notes.txt", photos[3])
        self.assertEqual(reader.content(notes), (OK, b"abc"))
        reader.listing()                                # The root listed last: Notes.txt is in a folder seen lately.
        self.lib.xo_hfs_mount(reader.fs, ctypes.cast(reader.hooks[0], ctypes.c_void_p), reader.last)
        reader.listing()                                # Mounted again, nothing seen but the root: the whole catalog.
        image.reads.clear()
        self.assertEqual(reader.content(notes), (OK, b"abc"))
        self.assertGreater(len(image.reads), 1)
        reader.listing()
        reader.listing(photos[3])
        self.lib.xo_hfs_mount(reader.fs, ctypes.cast(reader.hooks[0], ctypes.c_void_p), reader.last)
        reader.listing(photos[3])
        reader.listing()
        self.assertEqual(reader.content(notes), (OK, b"abc"))
        image = HfsImage(TREE, kind="hfs", threads=True)   # With its thread: found from anywhere.
        reader = self.reader(image)
        photos = reader.entry("Photos de vacances")
        notes = reader.entry("Notes.txt", photos[3])
        self.lib.xo_hfs_mount(reader.fs, ctypes.cast(reader.hooks[0], ctypes.c_void_p), reader.last)
        reader.listing()
        self.assertEqual(reader.content(notes), (OK, b"abc"))

    def test_the_place_of_a_file_for_the_measure(self):
        image = HfsImage(TREE, block=2048)
        reader = self.reader(image)
        entry = reader.entry("Lisez-moi.txt")
        code, sector, count = reader.place(entry)
        self.assertEqual(code, 0)
        self.assertEqual(image.sectors[sector][:len(TEXT)], TEXT)
        self.assertEqual(count, 1)
        code, sector, count = reader.place(reader.entry("Longue.bin"))
        self.assertEqual(code, 0)
        self.assertEqual(image.sectors[sector][:SECTOR], LONG[:SECTOR])
        self.assertLess(count, -(-len(LONG) // SECTOR))   # Its first piece only.
        reader = self.reader(HfsImage(TREE, wrapper=(1024, 8, 3)))
        self.assertEqual(reader.place(reader.entry("Lisez-moi.txt"))[0], 1)   # Off the sectors: not measured.

    # ---- not a Mac's disc, and damaged ones
    def test_not_a_mac_disc(self):
        iso = IsoImage({"A.TXT": b"x"})
        reader = self.reader(iso)
        self.assertEqual((reader.code, reader.report.stage, reader.report.kind), (NO_PARTITION, SIGNATURE, 0))
        empty = HfsImage(TREE)
        empty.patch(1024, b"\0\0")
        reader = self.reader(empty)
        self.assertEqual((reader.code, reader.report.stage), (NO_PARTITION, SIGNATURE))
        mapped = HfsImage(TREE, mapped=2048)
        raw = bytearray(mapped.data)
        raw[2 * 2048 + 48:2 * 2048 + 80] = b"Apple_UFS".ljust(32, b"\0")
        mapped.patch(0, bytes(raw))
        reader = self.reader(mapped)
        self.assertEqual((reader.code, reader.report.stage, reader.report.mapped), (NO_PARTITION, MAP, 1))
        reader = self.reader(HfsImage(TREE), last=1)     # A disc of two sectors: the header, nothing more.
        self.assertEqual((reader.code, reader.report.stage), (BAD_GEOMETRY, EXTENTS))

    def test_what_is_refused_and_where(self):
        image = HfsImage(TREE, node=16384)              # More than the reader keeps.
        reader = self.reader(image)
        self.assertEqual((reader.code, reader.report.stage), (BAD_GEOMETRY, CATALOG))
        for offset, data, stage in ((1026, b"\0\5", HEADER), (1024 + 40, (3000).to_bytes(4, "big"), HEADER),
                                    (1024 + 40, (0).to_bytes(4, "big"), HEADER),
                                    (1024 + 44, (1).to_bytes(4, "big"), EXTENTS),
                                    (1024 + 288, (0x7fffff00).to_bytes(4, "big"), CATALOG),
                                    (1024 + 192, (1).to_bytes(4, "big"), EXTENTS)):
            with self.subTest(offset=offset):
                image = HfsImage(TREE)
                image.patch(offset, data)
                reader = self.reader(image)
                self.assertEqual((reader.code, reader.report.stage), (BAD_GEOMETRY, stage))
        image = HfsImage(TREE)                          # The root's thread gone.
        node = image.node_offset("catalog", 1)          # The first leaf: the root's record, then its thread.
        raw = bytearray(image.data[node:node + image.node])
        second = int.from_bytes(raw[image.node - 4:image.node - 2], "big")
        self.assertEqual(raw[second + 2:second + 8], (2).to_bytes(4, "big") + bytes(2))
        raw[second + 2:second + 6] = (77).to_bytes(4, "big")
        image.patch(node, bytes(raw))
        reader = self.reader(image)
        self.assertEqual((reader.code, reader.report.stage), (BAD_GEOMETRY, ROOT_STAGE))

    def test_a_read_error_is_said(self):
        image = HfsImage(TREE)
        catalog = image.node_offset("catalog", 0) // SECTOR
        reader = self.reader(image, fail_at=catalog)
        self.assertEqual(reader.code, READ_ERROR)
        reader = self.reader(image)
        entry = reader.entry("Longue.bin")
        first = reader.place(entry)[1]
        reader3 = self.reader(image, fail_at=first + 1)
        self.assertEqual(reader3.content(reader3.entry("Longue.bin"))[0], READ_ERROR)

    def test_damaged_discs_never_read_outside_nor_past_a_buffer(self):
        rng = random.Random(1143)
        for kind in ("plus", "hfs"):
            for round_ in range(120):
                image = HfsImage(TREE, kind=kind, per_node=3, catalog_pieces=4)
                raw = bytearray(image.data)
                spots = [1024 + rng.randrange(512)]
                for tree in ("catalog", "extents"):
                    try:
                        node = image.node_offset(tree, rng.randrange(1, 4))
                    except KeyError:
                        continue
                    spots.append(node + rng.randrange(image.node if tree == "catalog" else image.extents_node))
                for spot in spots:
                    for _ in range(rng.randrange(1, 4)):
                        raw[(spot + rng.randrange(-8, 8)) % len(raw)] = rng.randrange(256)
                image.patch(0, bytes(raw))
                reader = self.reader(image, fast=bool(round_ % 2))
                self.assertIn(reader.code, (OK, NO_PARTITION, BAD_GEOMETRY, BAD_CHAIN, READ_ERROR))
                if reader.code:
                    continue
                code, entries, _ = reader.listing(limit=64)
                self.assertIn(code, (OK, BAD_CHAIN, READ_ERROR))
                for entry in entries:
                    if entry[1]:
                        self.assertIn(reader.listing(entry[3], limit=64)[0], (OK, BAD_CHAIN, READ_ERROR))
                    elif entry[2] < 1 << 20:
                        self.assertIn(reader.content(entry)[0], (OK, BAD_CHAIN, READ_ERROR))


def file_record(image, name):
    """Where the data of the catalog record of `name` (in the root) begins on the disc (HFS Plus)."""
    raw = name.encode("utf-16-be")
    key = struct.pack(">HIH", 6 + len(raw), 2, len(raw) // 2) + raw
    at = image.data.index(key)
    return at + len(key)


def rules(lib):
    """The rules FAULTS takes out, each noticed here (AssertionError: the rule broken)."""
    image = HfsImage(TREE)
    reader = Reader(lib, image, last=1)
    assert max(image.reads) <= 1, "limit"
    image = HfsImage(TREE, per_node=3)
    node = image.node_offset("catalog", 1)
    records = int.from_bytes(image.data[node + 10:node + 12], "big")
    table = image.node - 2 * (records + 1)
    image.patch(node + table, (table + 2).to_bytes(2, "big"))     # The last record reaches into the table.
    assert Reader(lib, image).listing()[0] == BAD_CHAIN, "table"
    image = HfsImage(PLUS_TREE)
    image.patch(file_record(image, "Lisez-moi.txt") + 104 + 4, (0x00ffffff).to_bytes(4, "big"))
    reader = Reader(lib, image)
    assert reader.code == OK
    assert reader.content(reader.entry("Lisez-moi.txt"))[0] == BAD_CHAIN, "pieces"
    reader = Reader(lib, HfsImage(PLUS_TREE))
    names = [e[0] for e in reader.listing(limit=100)[1]]
    assert latin("Ic\xf4ne cach\xe9e") not in names, "hidden"
    assert reader.entry("Film.mov")[2:] == (0, 0), "4 GiB"


def scenario(lib):
    try:
        rules(lib)
    except AssertionError as broken:
        return str(broken) or "a rule broken"
    return None


FAULTS = [
    ("limit", "    if (number == NONE || number >= hfs.limit) return 0;", "    if (number == NONE) return 0;"),
    ("table", "    if (from < 14u || to <= from || to > t->node - 2u * (records + 1u)) return 0;",
     "    if (from < 14u || to <= from) return 0;"),
    ("pieces", "    if (f->count >= PIECES || start > hfs.total || count > hfs.total - start || count > NONE - f->blocks) return 1;",
     "    if (f->count >= PIECES || count > NONE - f->blocks) return 1;"),
    ("hidden", "    if (flags & INVISIBLE) return 1;", "    (void)flags;"),
    ("4 GiB", "                if (!folder) size = be32(d + 88) ? NONE : be32(d + 92);",
     "                if (!folder) size = be32(d + 92);"),
]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class HfsFaultTests(unittest.TestCase):
    def test_the_rules_hold(self):
        self.assertIsNone(scenario(load_renderer()))

    def test_each_rule_taken_out_is_noticed(self):
        for name, old, new in FAULTS:
            with self.subTest(fault=name):
                self.assertEqual(scenario(load_variant("kernel/hfs.c", old, new)), name)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class DiscPageTests(unittest.TestCase):
    """The disc's page with a Mac's disc in the drive."""

    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        s, c = snapshot(1280, 720, 1280), Config()
        self.assertEqual(self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)), 0)
        self.config = c
        self.buf = (ctypes.c_uint32 * (c.bytes // 4))()
        self.assertEqual(self.lib.xo_console_init(ctypes.byref(c), self.buf, c.bytes, BACKGROUND), 0)
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write), DELAY_HOOK(self.sim.delay))
        self.hooks8 = (READ8_HOOK(self.sim.read8), WRITE8_HOOK(self.sim.write8))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        self.lib.xo_test_set_hooks8(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks8))
        self.lib.xo_disk_select(0)

    def tearDown(self):
        self.lib.xo_test_set_hooks8(None, None)
        self.lib.xo_disk_select(0)
        if self.sim.drive:
            self.assertEqual(self.sim.drive.other_commands, [])
            self.assertTrue(all(p[0] in (0x03, 0x12, 0x28, 0x43) for p in self.sim.drive.packets))

    def lines(self):
        return [line for line in screen_text(self.lib)[:-1] if line]

    def press(self, buttons):
        state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
        action = self.lib.xo_menu_input(ctypes.byref(state))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))
        return action

    def open_disc(self, disc):
        self.sim.drive = Drive(self.sim, disc)
        info = MenuInfo(0, 0x1000, 0, self.config)
        self.lib.xo_menu_start(ctypes.byref(info))
        menu_goto(self.press, self.lines, "FICHIERS DU DISQUE")
        self.press(A)
        return self.sim.drive

    def test_a_mac_disc_is_read_on_its_page(self):
        for options in (dict(kind="plus"), dict(kind="hfs"), dict(kind="plus", mapped=2048, wrapper=(2048, 4, 2))):
            with self.subTest(**{k: str(v) for k, v in options.items()}):
                self.lib.xo_disk_select(0)
                image = HfsImage(TREE, **options)
                self.open_disc(image)
                text = "\n".join(self.lines())
                self.assertIn("LISEZ-MOI.TXT", text.upper())
                self.assertIn("PHOTOS DE VACANCES", text.upper())
                self.assertNotIn(".DS_STORE", text.upper())
                self.assertEqual(self.lib.xo_disk_hfs(), 1)
                self.assertEqual(self.lib.xo_disk_disc_kind(), 0)

    def test_a_damaged_mac_disc_is_named(self):
        image = HfsImage(TREE)
        image.patch(1026, b"\0\7")                       # A version HFS Plus does not have.
        self.open_disc(image)
        self.assertIn("DISQUE DE MAC (HFS) ABIME OU NON GERE : VOIR LE JOURNAL", self.lines())
        self.assertEqual((self.lib.xo_disk_hfs(), self.lib.xo_disk_disc_kind()), (2, 2))

    def test_an_iso_disc_is_never_tried_as_a_mac_one(self):
        self.open_disc(IsoImage({"A.TXT": b"x"}))
        self.assertEqual(self.lib.xo_disk_hfs(), 0)


class FormTests(unittest.TestCase):
    def test_the_reader_has_no_way_to_write(self):
        for word in ("write", "xo_dvd_", "xo_hdd_", "xenos", "smc"):
            self.assertNotIn(word, HFS.lower().replace("written", "").replace("writes", ""), word)

    def test_tried_after_iso_9660_and_udf_before_the_naming(self):
        mount = DISK[DISK.index("static u32 mount_disc(void) {"):]
        mount = mount[:mount.index("\n}\n")]
        order = [mount.index(w) for w in ("xo_iso_mount(", "xo_udf_mount(", "xo_hfs_mount(", "identify();")]
        self.assertEqual(order, sorted(order))
        self.assertIn("if (udf != XO_FAT_NO_PARTITION) {", mount[:mount.index("xo_hfs_mount(")])
        self.assertIn('"kernel/hfs.c"', (ROOT / "scripts/build.py").read_text(encoding="utf-8"))
        for path in (ROOT / "loader").glob("*"):
            self.assertNotIn("hfs", path.read_text(encoding="utf-8", errors="replace"), path.name)

    def test_the_hdmi_sound_again_after_each_new_screen(self):
        again = MAIN[MAIN.index("static void hd_sound_again(void) {"):]
        again = again[:again.index("\n}\n")]
        self.assertIn("u32 code = hdmi_prepare();", again)
        self.assertIn("hdmi_log(code);", again)
        self.assertLess(again.index("loop.working++;"), again.index("hdmi_prepare();"))
        hd_set = MAIN[MAIN.index("static void hd_set(void) {"):]
        hd_set = hd_set[:hd_set.index("\n}\n")]
        ok = hd_set[hd_set.index("if (hd_try.code == XO_XENOS_OK || hd_try.code == XO_XENOS_TROUBLE) {"):]
        self.assertLess(ok.index("hd_sound_again();"), ok.index("hd_try.since = loop.uptime_ms;"))
        self.assertLess(hd_set.index("xo_xenos_hd("), hd_set.index("hd_sound_again();"))
        back = MAIN[MAIN.index("static void hd_back(const char *why) {"):]
        back = back[:back.index("\n}\n")]
        self.assertLess(back.index("video_prepare();"), back.index("hd_sound_again();"))
        self.assertIn("if (code == XO_XENOS_OK || code == XO_XENOS_TROUBLE) hd_sound_again();", back)
        self.assertEqual(MAIN.count("hd_sound_again();"), 4)       # V1.14.0: and the 1080p at power-on; V1.62.0: its way back.

    def test_the_journal_lines_fit(self):
        self.assertLess(len("DISQUE : MAC, HFS+ DANS HFS, CARTE APPLE, DEBUT 4294967295"), 100)
        self.assertLess(len("DISQUE : BLOC 1048576, NOEUD 8192, FICHIERS 4294967295, DOSSIERS 4294967295"), 100)
        self.assertLess(len("DISQUE : NON LU A L'ETAPE 6, BLOC 1048576, NOEUD 8192"), 100)
        self.assertLess(len("SON HDMI : PREPARE DE NOUVEAU APRES L'ECRAN (COMME LIBXENON)"), 100)
        self.assertLess(len("1080 : REGLAGES DU 1080P : CEUX DU TABLEAU DE BORD (RELEVE)"), 100)

    def test_the_version(self):
        version = (ROOT / "include/version.h").read_text(encoding="utf-8")
        self.assertIn('#define XO_VERSION "V1.84.0"', version)
        self.assertIn('#define XO_VERSION_MILESTONE "M167"', version)


if __name__ == "__main__":
    unittest.main()

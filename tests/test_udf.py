"""The UDF reader (V1.7.0, M136), on Windows x64: kernel/udf.c against the
discs of tests/udf_image.py, alone, then through the drive, the disc's page
and the measure (kernel/disk.c, kernel/files.c, tests/dvd_sim.py).

The discs are written from ECMA-167 and OSTA UDF; none was observed on a
console, and the drive is the one test_disc.py assumes. What these tests
prove is that the reader does what the standards say, and that a damaged
disc gives an error, never a read outside the disc or past a buffer.
"""
import ctypes
import os
import struct
import unittest
from dvd_sim import Drive, IsoImage
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, ROOT, WRITE_HOOK, Config, FatEntry, MenuInfo, PadState,
                          load_renderer, load_variant, menu_goto, screen_text, snapshot)
from test_hdd_write import action_number
from udf_image import SECTOR, START, Big, UdfImage, crc_itu
from usb_sim import Simulator

OK, READ_ERROR, NO_PARTITION, BAD_GEOMETRY, BAD_CHAIN = 0, 1, 2, 4, 5
(UNTRIED, RECOGNITION, ANCHOR, VOLUME, BLOCK, MAPS, SPARING, VAT, METADATA, FILE_SET, ROOT_STAGE,
 MOUNTED) = range(12)
DVD_OK, REFUSED = 0, 3
SECTOR_HOOK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p)
RUN_HOOK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p)
READ8_HOOK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32)
WRITE8_HOOK = ctypes.CFUNCTYPE(None, ctypes.c_uint32, ctypes.c_uint32)
A, B, X, DOWN = 0x1000, 0x2000, 0x4000, 0x0002
FILES = 5

LONG = bytes((i * 7 + i // 300) & 255 for i in range(9 * SECTOR + 123))
TEXT = b"Bonjour depuis un disque UDF.\r\nDeuxieme ligne.\r\n"
TREE = {
    "Lisezmoi.txt": TEXT,
    "Photos de vacances": {"Plage au matin.bmp": b"BM" + bytes(60), "Notes.txt": b"abc"},
    "Longue.bin": LONG,
    "Vide.bin": b"",
    "\xc9t\xe9 \xe0 No\xebl.txt": b"accents",
    "Jeux": {"Niveau 1": {"Carte.dat": bytes(range(200))}},
    "Film.iso": Big,
}
LAYOUTS = {"plain": 0x1, "vat": 0x21, "vat15": 0x21, "sparable": 0x3, "metadata": 0x41}
OPTIONS = ({}, {"extended": True, "ad": "long", "fragment": True, "aed": True},
           {"embed": True, "indirect": True, "sparse": True, "deleted": True, "wide": True},
           {"ad": "ext", "fragment": True})


class Report(ctypes.Structure):
    """struct xo_udf_report of include/udf.h."""
    _fields_ = [(name, ctypes.c_uint32) for name in ("stage", "recognised", "anchor", "revision", "maps", "sectors")]


def disc(layout="plain", tree=TREE, **options):
    if layout == "sparable":
        options.setdefault("spare", (0,))               # The packet of the file set and the root, moved.
    return UdfImage(tree, layout=layout, **options)


def fix_tag(image, sector, offset):
    """The checksum of the tag at `offset` made right again (a file identifier's CRC is not checked)."""
    raw = bytearray(image.sectors[sector])
    raw[offset + 4] = (sum(raw[offset:offset + 16]) - raw[offset + 4]) & 0xff
    image.sectors[sector] = bytes(raw)


def retag(image, sector):
    image.patch(sector, 0, b"", retag=True)


def find(image, needle, kind=None):
    """(sector, offset) of the first `needle` on the disc (in a tag of `kind` when given)."""
    for number, data in enumerate(image.sectors):
        at = data.find(needle)
        if at < 0 or (kind is not None and struct.unpack("<H", data[:2])[0] != kind and kind != 257):
            continue
        return number, at
    raise KeyError(needle)


class Reader:
    """The reader alone, fed sectors straight from the image."""

    def __init__(self, lib, image, last=None, session=0, fail_at=None, fast=False):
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
        self.code = lib.xo_udf_mount(self.fs, ctypes.cast(self.hooks[0], ctypes.c_void_p), self.last, session)
        if fast and not self.code:
            lib.xo_udf_fast(ctypes.cast(self.hooks[1], ctypes.c_void_p))
        self.report = Report.from_buffer_copy(ctypes.string_at(lib.xo_udf_report(), ctypes.sizeof(Report)))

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


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class UdfReaderTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        self.readers = []

    def tearDown(self):
        for reader in self.readers:                     # Never a sector outside the disc.
            self.assertTrue(all(sector <= reader.last for sector in reader.image.reads), reader.image.reads[-5:])

    def reader(self, image, **options):
        reader = Reader(self.lib, image, **options)
        if options.get("last", None) != 0:
            self.readers.append(reader)
        return reader

    def check_tree(self, reader, tree, directory=0, path=""):
        code, entries, more = reader.listing(directory, limit=512)
        self.assertEqual((code, more), (OK, 0), path)
        self.assertEqual([e[0] for e in entries], list(tree), path)
        for (name, folder, size, place), (key, content) in zip(entries, tree.items()):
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

    # ---- every kind of disc
    def test_every_layout_with_every_option(self):
        for layout, maps in LAYOUTS.items():
            for options in OPTIONS:
                with self.subTest(layout=layout, **options):
                    image = disc(layout, **options)
                    reader = self.reader(image, fast=True)
                    self.assertEqual((reader.code, reader.report.stage), (OK, MOUNTED))
                    self.assertEqual((reader.report.maps, reader.report.revision, reader.report.anchor),
                                     (maps, image.revision, 256))
                    self.assertEqual(reader.report.sectors, len(image.sectors))
                    self.check_tree(reader, TREE)

    def test_one_sector_at_a_time_without_runs(self):
        image = disc("vat", fragment=True)
        reader = self.reader(image)
        self.check_tree(reader, TREE)
        self.assertEqual(reader.runs, [])

    def test_whole_sectors_by_runs_never_across_pieces(self):
        for layout in ("plain", "vat", "metadata"):
            with self.subTest(layout=layout):
                image = disc(layout, fragment=True, ad="long")
                reader = self.reader(image, fast=True)
                entry = reader.entry("Longue.bin")
                for offset, length in ((0, None), (1, 100), (2047, 2), (2048, 4097), (5000, 9000), (3 * SECTOR, None)):
                    code, data = reader.content(entry, offset, length)
                    self.assertEqual((code, data), (OK, LONG[offset:offset + (length or len(LONG) - offset)]))
                self.assertTrue(any(count >= 2 for _, count in reader.runs))
                self.assertTrue(all(count <= 16 for _, count in reader.runs))
                data = image.sectors
                for sector, count in reader.runs:              # Never a junk sector between two pieces.
                    self.assertFalse([s for s in range(sector, sector + count) if data[s] == b"\xee" * SECTOR])

    def test_a_folder_listed_by_pages(self):
        tree = {"F%02d.TXT" % i: b"x" * (i + 1) for i in range(46)}
        for options in ({}, {"embed": True}):
            reader = self.reader(disc("plain", tree, **options))
            seen = []
            for skip in range(0, 46, 10):
                code, entries, more = reader.listing(0, skip, 10)
                self.assertEqual((code, more), (OK, int(skip + 10 < 46)))
                seen += entries
            self.assertEqual([(e[0], e[2]) for e in seen], [(name, len(data)) for name, data in tree.items()])

    def test_names(self):
        tree = {"\xc9t\xe9 \xe0 No\xebl.txt": b"a", "Ωmega.txt": b"b", "x" * 80 + ".txt": b"c"}
        for wide in (False, True):
            reader = self.reader(disc("plain", tree, wide=wide))
            self.assertEqual([e[0] for e in reader.listing()[1]],
                             ["\xc9t\xe9 \xe0 No\xebl.txt", "?mega.txt", ("x" * 80 + ".txt")[:63]])

    # ---- where the volume is found
    def test_after_an_iso_9660_terminator(self):
        reader = self.reader(disc("plain", cd001=True))
        self.assertEqual((reader.code, reader.report.recognised), (OK, 0x1d))

    def test_not_a_udf_disc(self):
        reader = self.reader(IsoImage({"A.TXT": b"x"}))
        self.assertEqual((reader.code, reader.report.stage, reader.report.recognised), (NO_PARTITION, RECOGNITION, 16))
        blank = disc("plain")
        blank.wipe(16, 17, 18)
        self.assertEqual(self.reader(blank).code, NO_PARTITION)
        self.assertEqual(self.lib.xo_fat_list(self.readers[-1].fs, 0, 0, None, 0, ctypes.byref(ctypes.c_uint32()),
                                              ctypes.byref(ctypes.c_uint32())), READ_ERROR)    # Nothing mounted.

    def test_the_anchor_elsewhere(self):
        for where in (-1, -257):
            image = disc("plain", tail=300, anchors=(where,))
            reader = self.reader(image)
            self.assertEqual((reader.code, reader.report.anchor), (OK, len(image.sectors) + where))
        image = disc("plain", tail=300, anchors=())
        self.assertEqual((self.reader(image).code, self.readers[-1].report.stage), (BAD_GEOMETRY, ANCHOR))

    def test_the_last_session(self):
        image = disc("plain", tail=600, anchors=())
        session = START + image.length + 20
        image.wipe(16, 17, 18)
        image.recognition_at(session + 16)
        image.anchor_at(session + 256)
        reader = self.reader(image, session=session)
        self.assertEqual((reader.code, reader.report.anchor), (OK, session + 256))
        self.check_tree(reader, TREE)

    def test_without_the_size_of_the_disc(self):
        reader = self.reader(disc("plain"), last=0)
        self.assertEqual((reader.code, reader.report.sectors), (OK, 0))
        self.check_tree(reader, TREE)
        reader = self.reader(disc("vat"), last=0)       # The allocation table is found from the end only.
        self.assertEqual((reader.code, reader.report.stage), (BAD_GEOMETRY, VAT))

    # ---- damaged volumes: an error, and the stage it stopped at
    def damaged(self, image, stage, code=BAD_GEOMETRY):
        reader = self.reader(image)
        self.assertEqual((reader.code, reader.report.stage), (code, stage))
        return reader

    def test_damaged_anchors(self):
        image = disc()
        image.patch(256, 4, bytes([image.sectors[256][4] ^ 1]))     # Its checksum.
        self.damaged(image, ANCHOR)
        image = disc()
        image.patch(256, 12, struct.pack("<I", 257), retag=True)    # Where it says it lies.
        self.damaged(image, ANCHOR)
        image = disc()
        image.patch(256, 40, b"\x99")                               # What its CRC covers.
        self.damaged(image, ANCHOR)
        image = disc()
        image.patch(256, 2, struct.pack("<H", 9), retag=True)       # Its version.
        self.damaged(image, ANCHOR)

    def test_the_reserve_sequence_when_the_main_one_is_damaged(self):
        image = disc()
        image.patch(34, 4, bytes([image.sectors[34][4] ^ 1]))       # The main logical volume.
        self.assertEqual(self.reader(image).code, OK)
        self.check_tree(self.readers[-1], TREE)
        image.patch(50, 4, bytes([image.sectors[50][4] ^ 1]))       # And the reserve's.
        self.damaged(image, VOLUME)

    def both(self, image, offset, data):
        for sector in (34, 50):                                     # The logical volume, main and reserve.
            image.patch(sector, offset, data, retag=True)

    def test_damaged_logical_volumes(self):
        image = disc()
        self.both(image, 212, struct.pack("<I", 512))
        self.damaged(image, BLOCK)
        image = disc()
        self.both(image, 268, struct.pack("<I", 5))
        self.damaged(image, MAPS)
        image = disc()
        self.both(image, 264, struct.pack("<I", 300))
        self.damaged(image, MAPS)
        image = disc("vat")
        self.both(image, 446 + 5, b"*UDF Odd Partition".ljust(23, b"\0"))
        self.assertEqual(self.damaged(image, MAPS).report.maps, 0xf1)
        image = disc()
        self.both(image, 440 + 4, struct.pack("<H", 7))             # A partition nobody describes.
        self.damaged(image, MAPS)

    def test_damaged_allocation_tables(self):
        image = disc("vat")
        image.wipe(len(image.sectors) - 1)
        self.damaged(image, VAT)
        image = disc("vat")
        image.patch(len(image.sectors) - 1, 176, struct.pack("<H", 100), retag=True)
        self.damaged(image, VAT)
        image = disc("vat15")
        sector, at = find(image, b"*UDF Virtual Alloc Tbl")
        image.patch(sector, at, b"*UDF Virtual Alloc Tbx", retag=True)
        self.damaged(image, VAT)
        tree = {"F%03d.TXT" % i: b"y" for i in range(400)}         # A table too long for its entry.
        image = disc("vat", tree)
        self.check_tree(self.reader(image), tree)

    def test_damaged_sparing_tables(self):
        image = disc("sparable")
        image.patch(40, 17, b"*UDF Sparing Tablx", retag=True)
        self.damaged(image, SPARING)
        image = disc("sparable")
        image.patch(40, 60, struct.pack("<I", 10 ** 6), retag=True)
        self.damaged(image, SPARING)

    def test_the_metadata_mirror(self):
        image = disc("metadata")
        image.wipe(START + image.meta_fe)
        self.check_tree(self.reader(image), TREE)
        image.wipe(START + image.mirror_fe)
        self.damaged(image, METADATA)

    def test_damaged_file_sets_and_roots(self):
        image = disc()
        fsd = START + image.fsd
        image.patch(fsd, 12, struct.pack("<I", 99), retag=True)
        self.damaged(image, FILE_SET)
        image = disc()
        image.wipe(image.sector_of("/"))
        self.damaged(image, ROOT_STAGE)
        image = disc()
        image.patch(image.sector_of("/"), 27, b"\x05", retag=True)  # The root, a file.
        self.damaged(image, ROOT_STAGE)

    def test_read_errors(self):
        image = disc()
        self.assertEqual(self.reader(image, fail_at=256).code, READ_ERROR)
        reader = self.reader(disc(), fail_at=image.sector_of("/Longue.bin"))
        self.assertEqual(reader.code, OK)
        self.assertEqual(reader.listing()[0], READ_ERROR)
        image = disc()
        first = START + struct.unpack("<I", image.sectors[image.sector_of("/Longue.bin")][180:184])[0]
        reader = self.reader(image, fail_at=first + 3, fast=True)
        self.assertEqual(reader.content(reader.entry("Longue.bin"))[0], READ_ERROR)

    # ---- damaged files: an error for them alone
    def test_damaged_identifiers(self):
        image = disc()
        sector, at = find(image, b"\x08Lisezmoi.txt")
        start = at - 38
        image.patch(sector, start + 4, bytes([image.sectors[sector][start + 4] ^ 1]))
        reader = self.reader(image)
        self.assertEqual((reader.code, reader.listing()[0]), (OK, BAD_CHAIN))
        image = disc()
        image.patch(sector, start + 36, struct.pack("<H", 60000))
        fix_tag(image, sector, start)
        self.assertEqual(self.reader(image).listing()[0], BAD_CHAIN)
        image = disc()
        image.patch(sector, start + 28, struct.pack("<H", 3))      # A map that does not exist.
        fix_tag(image, sector, start)
        self.assertEqual(self.reader(image).listing()[0], BAD_CHAIN)

    def test_damaged_entries(self):
        image = disc()
        entry = image.sector_of("/Longue.bin")
        image.patch(entry, 172, struct.pack("<I", 5000), retag=True)   # Descriptors past the sector.
        reader = self.reader(image)
        self.assertEqual(reader.content(reader.entry("Longue.bin"))[0], BAD_CHAIN)
        image = disc()
        image.patch(entry, 180, struct.pack("<I", 0x0ffffff0), retag=True)  # A piece outside the partition.
        reader = self.reader(image)
        self.assertEqual(reader.content(reader.entry("Longue.bin"))[0], BAD_CHAIN)
        image = disc()
        part, block = image.places["/Longue.bin"]
        ads = b"".join(struct.pack("<II", SECTOR, 1) for _ in range(70))     # More pieces than kept.
        image.sectors[entry] = image.entry(block, 5, 70 * SECTOR, ads, 0).ljust(SECTOR, b"\0")
        reader = self.reader(image)
        self.assertEqual(reader.listing()[0], OK)
        self.assertEqual(reader.content(reader.entry("Longue.bin"))[0], BAD_CHAIN)

    def test_chains_that_loop(self):
        image = disc("plain", fragment=True, aed=True)
        sector, _ = find(image, struct.pack("<HH", 258, 2), 258)
        block = struct.unpack("<I", image.sectors[sector][12:16])[0]
        image.patch(sector, 24, struct.pack("<II", (3 << 30) | SECTOR, block), retag=True)  # Itself, again.
        reader = self.reader(image)
        self.assertEqual(reader.content(reader.entry("Longue.bin"))[0], BAD_CHAIN)
        image = disc("plain", indirect=True)
        part, old = image.places["/Longue.bin"]
        image.patch(START + old + 1, 40, struct.pack("<I", old), retag=True)   # Back to the old entry.
        self.assertEqual(self.reader(image).listing()[0], BAD_CHAIN)

    def test_the_first_piece_for_the_measure(self):
        sector, count = ctypes.c_uint32(), ctypes.c_uint32()
        image = disc()
        reader = self.reader(image)
        entry = reader.entry("Longue.bin")
        self.assertEqual(self.lib.xo_udf_place(entry[3], ctypes.byref(sector), ctypes.byref(count)), 0)
        self.assertEqual(image.sectors[sector.value:sector.value + count.value],
                         [LONG[i:i + SECTOR].ljust(SECTOR, b"\0") for i in range(0, len(LONG), SECTOR)])
        image = disc(fragment=True)
        reader = self.reader(image)
        self.assertEqual(self.lib.xo_udf_place(reader.entry("Longue.bin")[3], ctypes.byref(sector),
                                               ctypes.byref(count)), 0)
        self.assertEqual(count.value, 5)                            # The first piece only.
        reader = self.reader(disc(embed=True))
        self.assertEqual(self.lib.xo_udf_place(reader.entry("Lisezmoi.txt")[3], ctypes.byref(sector),
                                               ctypes.byref(count)), 1)    # Inside its entry: nothing to measure.
        self.assertEqual(self.lib.xo_udf_place(0, ctypes.byref(sector), ctypes.byref(count)), 1)


def rules(lib):
    """The rules FAULTS takes out, each noticed here (AssertionError: the rule broken)."""
    for name, change in (("checksum", (4, None)), ("place", (12, struct.pack("<I", 257))),
                         ("crc", (40, b"\x99"))):
        image = disc()
        offset, data = change
        if data is None:
            image.patch(256, 4, bytes([image.sectors[256][4] ^ 1]))
        else:
            image.patch(256, offset, data, retag=name == "place")
        assert Reader(lib, image).code == BAD_GEOMETRY, name
    reader = Reader(lib, disc(deleted=True))
    names = [e[0] for e in reader.listing()[1]]
    assert "Efface.txt" not in names, "deleted"
    assert "?" not in names, "parent"
    assert reader.entry("Film.iso")[2:] == (0, 0), "4 GiB"


def scenario(lib):
    try:
        rules(lib)
    except AssertionError as broken:
        return str(broken) or "a rule broken"
    return None


FAULTS = [
    ("checksum", "    return (sum & 0xffu) == p[4] && (version == 2u || version == 3u);",
     "    return version == 2u || version == 3u;"),
    ("place", "    if (!tag_ok(p, kind) || le32(p + 12) != where) return 0;", "    if (!tag_ok(p, kind)) return 0;"),
    ("crc", "    return 16u + covered > SECTOR || crc_itu(p + 16, covered) == le16(p + 8);",
     "    return 16u + covered > SECTOR || crc_itu(p + 16, covered) == le16(p + 8) || 1;"),
    ("deleted", "        if (traits & 0x0cu) continue;", "        if (traits & 0x08u) continue;"),
    ("parent", "        if (traits & 0x0cu) continue;", "        if (traits & 0x04u) continue;"),
    ("4 GiB", "            if (le32(p + 60)) e->cluster = 0;           /* 4 GiB or more: shown empty, never read. */\n"
              "            else e->size = le32(p + 56);", "            e->size = le32(p + 56);"),
]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class UdfFaultTests(unittest.TestCase):
    def test_the_rules_hold(self):
        self.assertIsNone(scenario(load_renderer()))

    def test_each_rule_taken_out_is_noticed(self):
        for name, old, new in FAULTS:
            with self.subTest(fault=name):
                self.assertEqual(scenario(load_variant("kernel/udf.c", old, new)), name)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class UdfDriveTests(unittest.TestCase):
    """Through the drive and the disc's page, as kernel/disk.c and kernel/files.c run."""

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
        if self.sim.drive:                              # The same packets as for any disc: nothing new.
            self.assertEqual(self.sim.drive.other_commands, [])
            self.assertTrue(all(p[0] in (0x03, 0x12, 0x28, 0x43) for p in self.sim.drive.packets))
            disc_ = self.sim.drive.disc
            if disc_ is not None:
                self.assertTrue(all(sector < len(disc_.sectors) for sector in disc_.reads))

    def drive(self, image):
        self.sim.drive = Drive(self.sim, image)
        return self.sim.drive

    def lines(self):
        return [line for line in screen_text(self.lib)[:-1] if line]

    def press(self, buttons):
        state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
        self.lib.xo_menu_input(ctypes.byref(state))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))

    def open_disc(self):
        info = MenuInfo(0, 0x1000, 0, self.config)
        self.lib.xo_menu_start(ctypes.byref(info))
        menu_goto(self.press, self.lines, "FICHIERS DU DISQUE")
        self.press(A)
        self.assertEqual(self.lib.xo_menu_screen(), FILES)

    def names(self):
        return [line[2:50].rstrip() for line in self.lines() if line[:2] in ("> ", "  ") and len(line) > 50]

    def test_a_udf_disc_is_browsed_and_read(self):
        tree = {"Lisezmoi.txt": TEXT, "Photos": {"Notes.txt": b"abc"}, "Longue.bin": LONG}
        drive = self.drive(disc("vat", tree))
        self.open_disc()
        self.assertEqual(self.lines()[1], "DOSSIER : RACINE DU DISQUE")
        self.assertEqual(self.names(), ["Lisezmoi.txt", "Photos", "Longue.bin"])
        self.assertEqual(self.lib.xo_disk_udf(), 1)
        self.assertIn(0x43, [p[0] for p in drive.packets])             # Its last sector, from the list of tracks.
        self.press(A)
        self.assertEqual(self.lines()[:4], ["Lisezmoi.txt", "TAILLE : %d OCTETS" % len(TEXT),
                                            "Bonjour depuis un disque UDF.", "Deuxieme ligne."])
        self.press(B)
        self.press(DOWN)
        self.press(A)
        self.assertEqual(self.lines()[1], "DOSSIER : Photos")
        self.assertEqual(self.names(), ["Notes.txt"])

    def test_x_measures_a_udf_file(self):
        self.drive(disc("plain", {"Longue.bin": LONG, "Petit.txt": b"x"}))
        self.open_disc()
        state = PadState(1, X, 0, 0, 0, 0, 0, 0)
        self.assertEqual(self.lib.xo_menu_input(ctypes.byref(state)), action_number("XO_ACTION_DISC_MEASURE"))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))
        file = self.lib.xo_files_selected()
        read, stopped = ctypes.c_uint32(), ctypes.c_uint32()
        self.assertEqual(self.lib.xo_disk_measure(file, 16, 8 << 20, None, ctypes.byref(read),
                                                  ctypes.byref(stopped)), DVD_OK)
        self.assertEqual((read.value, stopped.value), (len(LONG), 0))

    def test_an_iso_disc_stays_iso(self):
        self.drive(IsoImage({"A.TXT": b"x"}))
        self.open_disc()
        self.assertEqual(self.names(), ["A.TXT"])
        self.assertEqual(self.lib.xo_disk_udf(), 0)

    def test_a_udf_disc_that_cannot_be_read(self):
        image = disc("vat")
        image.wipe(len(image.sectors) - 1)                              # No allocation table.
        self.drive(image)
        self.open_disc()
        self.assertIn("LE CONTENU DU DISQUE EST INCOHERENT OU NON GERE", self.lines())
        self.assertEqual((self.lib.xo_disk_disc_problem(), self.lib.xo_disk_udf()), (304, 2))

    def test_neither_iso_9660_nor_udf(self):
        image = disc("plain")
        image.wipe(16, 17, 18)
        self.drive(image)
        self.open_disc()
        self.assertIn("CE N'EST PAS UN DISQUE DE DONNEES (ISO 9660, UDF, HFS)", self.lines())
        self.assertEqual((self.lib.xo_disk_disc_problem(), self.lib.xo_disk_udf()), (302, 0))


class UdfFormTests(unittest.TestCase):
    def test_tried_only_when_no_iso_9660_volume_was_found(self):
        disk = (ROOT / "kernel/disk.c").read_text(encoding="utf-8")
        self.assertIn("    if (format == XO_FAT_NO_PARTITION && xo_dvd_report()->outcome == XO_DVD_OK) {", disk)
        self.assertLess(disk.index("xo_iso_mount(&other, disc_sector);"), disk.index("xo_udf_mount(&other, disc_sector"))
        udf = (ROOT / "kernel/udf.c").read_text(encoding="utf-8")
        self.assertNotIn("xo_dvd_", udf)                    # Only the sectors handed to it: no packet of its own.
        self.assertNotIn("write", udf.lower().replace("written", "").replace("nothing is ever", ""))

    def test_the_journal_says_what_was_read(self):
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        self.assertEqual(main.count("udf_line(line, ROOM(line));"), 2)
        line = main[main.index("static void udf_line(char *line, u32 room) {"):]
        line = line[:line.index("\n}\n")]
        for text in ('"DISQUE : UDF "', '", SECTEURS "', '", ETAPE "', '", RECONNU "', '", ANCRE "', '", CARTES "'):
            self.assertIn(text, line)
        self.assertIn('", JOLIET" : ", SANS JOLIET"', main)

    def test_built_in(self):
        build = (ROOT / "scripts/build.py").read_text(encoding="utf-8")
        self.assertIn('"kernel/iso.c", "kernel/udf.c"', build)
        self.assertIn('"include/iso.h", "include/udf.h"', build)


if __name__ == "__main__":
    unittest.main()

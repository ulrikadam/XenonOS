"""Runs the hard disk driver, the FATX reader and the browser on the hard
disk on Windows x64, against a disk and a partition written for the tests
(tests/hdd_sim.py). The disk behaves as libxenon's driver assumes, and the
partition follows the Free60 description: none of it was observed on a
console.
"""
import ctypes
import os
import struct
import unittest
from hdd_sim import DATA_SECTOR, SECTOR, FatxImage, HardDisk
from native_video import menu_goto, screen_text  # M124: the main menu in sections.
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, FatEntry, MenuInfo,
                          PadState, load_renderer, screen_text, snapshot)
from usb_sim import Simulator

OK, READ_ERROR, NOT_FATX, BAD_GEOMETRY, BAD_CHAIN = 0, 1, 2, 4, 5
HDD_OK, ABSENT, TIMEOUT, REFUSED, UNSUPPORTED = range(5)
DOWN, A, B = 0x0002, 0x1000, 0x2000
MAIN, FILES = 0, 5
SECTOR_HOOK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p)
KEPT = []           # kernel/fatx.c keeps the hook of its last mount: never freed (see tests/test_fatx_write.py, Reader).
READ8_HOOK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32)
WRITE8_HOOK = ctypes.CFUNCTYPE(None, ctypes.c_uint32, ctypes.c_uint32)

LONG = bytes((i * 11 + i // 700) & 255 for i in range(3 * 16384 + 777))
TEXT = b"Bonjour depuis le disque dur.\r\nDeuxieme ligne.\r\n"
TREE = {
    "name.txt": TEXT,
    "Content": {"0000000000000000": {"Jeu": {"sauvegarde.bin": bytes(range(200))}}},
    "Longue.bin": LONG,
    "Vide.bin": b"",
    "Efface.tmp": None,                     # A deleted entry.
    "Cache": {},
}


class Report(ctypes.Structure):
    _fields_ = [("outcome", ctypes.c_uint32), ("present", ctypes.c_uint32), ("status", ctypes.c_uint32),
                ("error", ctypes.c_uint32), ("sectors", ctypes.c_uint32), ("reads", ctypes.c_uint32),
                ("model", ctypes.c_char * 41)]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class FatxTests(unittest.TestCase):
    """The reader alone, fed sectors straight from the image."""

    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def mount(self, image, expect=OK, fail_at=None, first=1000):
        def read(sector, out):
            data = image.read(sector - first) if sector >= first else None
            if data is None or (fail_at is not None and sector - first >= fail_at): return 1
            ctypes.memmove(out, data, SECTOR)
            return 0
        self.hook = SECTOR_HOOK(read)
        KEPT.append(self.hook)
        self.fs = ctypes.create_string_buffer(self.lib.xo_test_fat_bytes())
        self.image = image
        code = self.lib.xo_fatx_mount(self.fs, ctypes.cast(self.hook, ctypes.c_void_p), first, image.sectors)
        self.assertEqual(code, expect)

    def listing(self, directory=0, skip=0, limit=64):
        entries = (FatEntry * max(limit, 1))()
        count, more = ctypes.c_uint32(), ctypes.c_uint32()
        code = self.lib.xo_fat_list(self.fs, directory, skip, entries, limit, ctypes.byref(count), ctypes.byref(more))
        return code, [(e.name.decode("latin-1"), e.directory, e.size, e.cluster)
                      for e in entries[:count.value]], more.value

    def find(self, name, directory=0):
        return next(e for e in self.listing(directory)[1] if e[0] == name)

    def content(self, entry, offset=0, length=None):
        length = entry[2] if length is None else length
        buffer = ctypes.create_string_buffer(length + 2)
        buffer[length:length + 2] = b"\xa5\xa5"
        done = ctypes.c_uint32()
        code = self.lib.xo_fat_read(self.fs, entry[3], entry[2], offset, buffer, length, ctypes.byref(done))
        self.assertEqual(buffer.raw[length:], b"\xa5\xa5")
        return code, buffer.raw[:done.value]

    def tearDown(self):
        image = getattr(self, "image", None)
        if image:                                                   # Never a sector outside the partition.
            self.assertTrue(all(0 <= sector < image.sectors for sector in image.reads))

    def test_root_and_nested_folders(self):
        for options in ({}, {"scatter": True}, {"sectors": 0x8000, "per_cluster": 8}):
            self.mount(FatxImage(TREE, **options))
            self.assertEqual(self.lib.xo_fatx_clusters(), self.image.clusters)
            code, entries, more = self.listing()
            self.assertEqual((code, more), (OK, 0))
            self.assertEqual([(n, d, s) for n, d, s, _ in entries],
                             [("name.txt", 0, len(TEXT)), ("Content", 1, 0), ("Longue.bin", 0, len(LONG)),
                              ("Vide.bin", 0, 0), ("Cache", 1, 0)])        # The deleted entry is not shown.
            folder = self.find("Jeu", self.find("0000000000000000", self.find("Content")[3])[3])
            self.assertEqual([(n, s) for n, _, s, _ in self.listing(folder[3])[1]], [("sauvegarde.bin", 200)])
            self.assertEqual(self.listing(self.find("Cache")[3])[1:], ([], 0))

    def test_both_table_widths(self):
        self.assertTrue(FatxImage(TREE).wide)
        self.assertFalse(FatxImage(TREE, sectors=0x8000, per_cluster=8).wide)

    def test_file_contents_whole_and_in_pieces(self):
        for options in ({}, {"scatter": True}, {"sectors": 0x8000, "per_cluster": 8}):
            self.mount(FatxImage(TREE, **options))
            entry = self.find("Longue.bin")
            self.assertEqual(self.content(entry), (OK, LONG))
            size = self.image.per_cluster * SECTOR
            for offset, length in ((0, 1), (size - 1, 2), (size, size), (5, 2 * size), (len(LONG) - 3, 3)):
                self.assertEqual(self.content(entry, offset, length), (OK, LONG[offset:offset + length]))
            self.assertEqual(self.content(entry, len(LONG) - 3, 50), (OK, LONG[-3:]))
            self.assertEqual(self.content(entry, len(LONG), 10), (OK, b""))
            empty = self.find("Vide.bin")
            self.assertEqual((empty[3], self.content(empty)), (0, (OK, b"")))
            self.assertEqual(self.content(self.find("name.txt")), (OK, TEXT))

    def test_paging(self):
        self.mount(FatxImage({"F%02d.TXT" % i: b"x" * (i + 1) for i in range(20)}))
        code, first, more = self.listing(limit=8)
        self.assertEqual((code, len(first), more), (OK, 8, 1))
        code, rest, more = self.listing(skip=16, limit=8)
        self.assertEqual((code, [n for n, _, _, _ in rest], more), (OK, ["F16.TXT", "F17.TXT", "F18.TXT", "F19.TXT"], 0))

    def test_not_a_fatx_partition(self):
        image = FatxImage(TREE)
        image.patch(0, 0, b"FATX")                                  # The original Xbox's spelling.
        self.mount(image, NOT_FATX)
        self.assertEqual(bytes(self.lib.xo_fatx_found(i) for i in range(4)), b"FATX")
        self.assertEqual(self.listing()[0], READ_ERROR)             # Nothing mounted: nothing listed.
        image.patch(0, 0, bytes(4))
        self.mount(image, NOT_FATX)

    def test_unreadable(self):
        self.mount(FatxImage(TREE), READ_ERROR, fail_at=0)
        image = FatxImage(TREE)
        self.mount(image, OK, fail_at=image.first_data)
        self.assertEqual(self.listing()[0], READ_ERROR)

    def test_damaged_header(self):
        for offset, data in ((8, struct.pack(">I", 0)), (8, struct.pack(">I", 3)), (8, struct.pack(">I", 4)),
                             (8, struct.pack(">I", 256)), (8, struct.pack(">I", 48)),
                             (12, struct.pack(">I", 0)), (12, struct.pack(">I", 0x7fffffff))):
            image = FatxImage(TREE)
            image.patch(0, offset, data)
            self.mount(image, BAD_GEOMETRY)

    def test_damaged_folders_are_refused_not_followed(self):
        def damaged(name, offset, data):
            image = FatxImage(TREE)
            sector, at = image.find(1, name)
            image.patch(sector, at + offset, data)
            self.mount(image)
            return self.listing()[0]
        self.assertEqual(damaged("Longue.bin", 0, b"\x2b"), BAD_CHAIN)           # A name of 43 letters.
        self.assertEqual(damaged("Longue.bin", 0x2c, struct.pack(">I", 0x7fffffff)), BAD_CHAIN)
        self.assertEqual(damaged("Content", 0x2c, struct.pack(">I", 0x00ffffff)), BAD_CHAIN)

    def test_chains_that_loop_or_break(self):
        image = FatxImage(TREE)
        self.mount(image)
        entry = self.find("Longue.bin")
        image.link(entry[3] + 1, entry[3])                          # The second cluster points back to the first.
        self.mount(image)
        # A loop is not detected as such: the file's size bounds the reading,
        # which ends, with the wrong contents and no sector outside the disk.
        code, data = self.content(entry)
        self.assertEqual((code, len(data)), (OK, len(LONG)))
        self.assertNotEqual(data, LONG)
        self.assertLess(len(image.reads), 2000)
        image = FatxImage(TREE)
        self.mount(image)
        entry = self.find("Longue.bin")
        image.link(entry[3], 0xffffffff)                            # Ends after one cluster: shorter than its size.
        self.mount(image)
        self.assertEqual(self.content(entry)[0], BAD_CHAIN)
        self.assertEqual(self.content(entry, 0, 100), (OK, LONG[:100]))
        image.link(entry[3], 0)                                     # Points at a free cluster.
        self.mount(image)
        self.assertEqual(self.content(entry)[0], BAD_CHAIN)
        image = FatxImage(TREE)
        image.link(1, 1)                                            # The root folder follows itself.
        image.patch(image.cluster_sector(1) + image.per_cluster - 1, 0, b"\x01" * SECTOR)
        for s in range(image.per_cluster):                          # No end marker anywhere in it.
            image.put(image.cluster_sector(1) + s, (FatxImage.entry("A", False, 0, 0)) * 8)
        self.mount(image)
        self.assertEqual(self.listing(limit=8, skip=5000)[0], BAD_CHAIN)

    def test_a_file_is_not_a_folder_and_outside_is_outside(self):
        self.mount(FatxImage(TREE))
        self.assertEqual(self.listing(self.image.clusters + 1)[0], BAD_CHAIN)
        self.assertEqual(self.content(("x", 0, 100, self.image.clusters + 1))[0], BAD_CHAIN)
        self.assertEqual(self.content(("x", 0, 100, 0))[0], BAD_CHAIN)

    def test_no_place_for_a_save(self):
        self.mount(FatxImage(TREE))
        lba = ctypes.c_uint32(77)
        self.assertNotEqual(self.lib.xo_fat_file_sector(self.fs, self.find("name.txt")[3], ctypes.byref(lba)), 0)
        self.assertEqual(lba.value, 77)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class HardDiskTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()
        cls.lib.xo_hdd_report.restype = ctypes.POINTER(Report)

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
        # Whatever the test did: the disk was only ever asked who it is and
        # to read; nothing was written to its data port; the disc drive next
        # to it was left alone.
        if self.sim.hard:
            self.assertTrue(all(command in (0xec, 0x24) for command in self.sim.hard.commands))
            self.assertEqual(self.sim.hard.data_writes, 0)
            self.assertTrue(all(count == 1 for _, count in self.sim.hard.read_sectors))
        touched = self.sim.reads8 + [a for a, _ in self.sim.writes8] + self.sim.reads + [a for a, _, _ in self.sim.writes]
        self.assertFalse([hex(a) for a in touched if 0xea001200 <= a < 0xea001300 or 0xea001340 <= a < 0xea001400])
        self.assertFalse([hex(a) for a, _, _ in self.sim.writes if 0xea001300 <= a < 0xea001400])

    def disk(self, image=None, **options):
        self.sim.hard = HardDisk(self.sim, image, **options)
        return self.sim.hard

    def report(self):
        return self.lib.xo_hdd_report().contents

    def read(self, sector):
        out = ctypes.create_string_buffer(SECTOR + 4)
        out[SECTOR:] = b"\xa5" * 4
        code = self.lib.xo_hdd_read(sector, out)
        self.assertEqual(out.raw[SECTOR:], b"\xa5" * 4)
        return code, out.raw[:SECTOR]

    def lines(self):
        return [line for line in screen_text(self.lib)[:-1] if line]

    def press(self, buttons):
        state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
        self.lib.xo_menu_input(ctypes.byref(state))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))

    def open_hard(self):
        info = MenuInfo(0, 0x1000, 0, self.config)
        self.lib.xo_menu_start(ctypes.byref(info))
        menu_goto(self.press, self.lines, "FICHIERS DU DISQUE DUR")
        self.assertIn("> FICHIERS DU DISQUE DUR", self.lines())
        self.press(A)
        self.assertEqual(self.lib.xo_menu_screen(), FILES)

    # ---- the disk
    def test_disk_says_its_model_and_size_never_its_serial(self):
        disk = self.disk(FatxImage(TREE))
        self.assertEqual(self.lib.xo_hdd_probe(), HDD_OK)
        report = self.report()
        self.assertEqual((report.present, report.model, report.sectors), (1, b"TESTDISK XO-250", disk.sectors))
        self.assertNotIn(b"SERIAL", bytes(report))
        self.assertEqual(disk.commands, [0xec])
        self.assertEqual([(a & 0xff, v) for a, v in self.sim.writes8], [(6, 0xe0), (7, 0xec)])

    def test_no_disk(self):
        self.assertEqual(self.lib.xo_hdd_probe(), ABSENT)
        self.assertEqual(self.read(0)[0], ABSENT)
        self.assertEqual(self.sim.writes8, [])

    def test_old_addressing_is_refused(self):
        self.disk(FatxImage(TREE), wide=False)
        self.assertEqual(self.lib.xo_hdd_probe(), UNSUPPORTED)
        self.assertEqual(self.read(0)[0], UNSUPPORTED)

    def test_sectors_low_and_high_on_the_disk(self):
        image = FatxImage(TREE)
        disk = self.disk(image)
        self.assertEqual(self.read(DATA_SECTOR), (HDD_OK, image.data[0]))
        self.assertEqual(self.read(5)[0:1], (HDD_OK,))
        high = DATA_SECTOR + image.first_data                       # Far beyond 2^23: the upper byte matters.
        self.assertEqual(self.read(high), (HDD_OK, image.data[image.first_data]))
        self.assertEqual(disk.read_sectors, [(DATA_SECTOR, 1), (5, 1), (high, 1)])
        self.assertEqual(self.report().reads, 3)
        # The address goes out in two halves, the upper one first, as libxenon sends it.
        last = [(a & 0xff, v) for a, v in self.sim.writes8][-10:]
        self.assertEqual(last, [(2, 0), (3, high >> 24), (4, 0), (5, 0), (2, 1), (3, high & 255),
                                (4, high >> 8 & 255), (5, high >> 16 & 255), (6, 0xe0), (7, 0x24)])

    def test_beyond_the_end_is_not_even_asked(self):
        disk = self.disk(FatxImage(TREE))
        self.assertEqual(self.read(disk.sectors)[0], REFUSED)
        self.assertEqual(self.read(0xffffffff)[0], REFUSED)
        self.assertEqual(disk.read_sectors, [])

    def test_slow_and_stuck_disk(self):
        image = FatxImage(TREE)
        disk = self.disk(image)
        disk.busy_ms = 300                                          # Waking up.
        self.assertEqual(self.read(DATA_SECTOR), (HDD_OK, image.data[0]))
        disk.stuck = True
        before = self.sim.time
        self.assertEqual(self.read(DATA_SECTOR)[0], TIMEOUT)
        self.assertLess(self.sim.time - before, 25000)
        self.assertEqual(self.report().status, 0x80)

    # ---- the browser on the hard disk
    def entries(self):
        result = []
        for line in self.lines():
            if line[:2] in ("> ", "  ") and len(line) > 50:
                result.append((line[0] == ">", line[2:50].rstrip(), line[51:].strip()))
        return result

    def test_browsing_the_hard_disk(self):
        self.disk(FatxImage(TREE))
        self.open_hard()
        self.assertEqual(self.lines()[:2], ["DISQUE DUR INTERNE (LECTURE SEULE)", "DOSSIER : RACINE DU DISQUE DUR"])
        self.assertEqual(self.entries(), [(True, "name.txt", str(len(TEXT))), (False, "Content", "<DOSSIER>"),
                                          (False, "Longue.bin", str(len(LONG))), (False, "Vide.bin", "0"),
                                          (False, "Cache", "<DOSSIER>")])
        self.assertEqual((self.lib.xo_disk_source(), self.lib.xo_disk_on_disc()), (2, 1))
        self.press(A)
        self.assertEqual(self.lines(), ["name.txt", "TAILLE : %d OCTETS" % len(TEXT),
                                        "Bonjour depuis le disque dur.", "Deuxieme ligne.", "B : RETOUR"])
        self.press(B)
        self.press(DOWN)
        self.press(A)
        self.assertEqual(self.lines()[1], "DOSSIER : Content")
        self.press(B)
        self.press(B)
        self.assertEqual(self.lib.xo_menu_screen(), MAIN)

    def test_messages(self):
        self.open_hard()
        self.assertIn("PAS DE DISQUE DUR INTERNE", self.lines())
        self.press(B)
        image = FatxImage(TREE)
        image.patch(0, 0, b"JUNK")
        self.disk(image)
        self.open_hard()
        self.assertIn("PAS DE PARTITION XBOX 360 A L'ENDROIT ATTENDU", self.lines())
        self.press(B)
        self.disk(None)                                             # A disk too small to hold the partition.
        self.open_hard()
        self.assertIn("PAS DE PARTITION XBOX 360 A L'ENDROIT ATTENDU", self.lines())
        self.press(B)
        self.disk(FatxImage(TREE), wide=False)
        self.open_hard()
        self.assertIn("LE DISQUE DUR NE REPOND PAS COMME ATTENDU", self.lines())


if __name__ == "__main__":
    unittest.main()

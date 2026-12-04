"""Runs the disc reader, the drive driver and the browser on a disc on
Windows x64, against a disc image and a drive written for the tests
(tests/dvd_sim.py). The drive behaves as libxenon's driver assumes: none of
it was observed on a console.
"""
import ctypes
import os
import struct
import unittest
from dvd_sim import SECTOR, AudioDisc, Drive, IsoImage
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, FatEntry, MenuInfo,
                          PadState, load_renderer, screen_text, snapshot)
from usb_sim import Simulator

OK, READ_ERROR, NOT_ISO, BAD_GEOMETRY, BAD_CHAIN = 0, 1, 2, 4, 5
DVD_OK, ABSENT, TIMEOUT, REFUSED, NO_DISC, NOT_READY = range(6)
DOWN, A, B = 0x0002, 0x1000, 0x2000
MAIN, FILES = 0, 5
SECTOR_HOOK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p)
READ8_HOOK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32)
WRITE8_HOOK = ctypes.CFUNCTYPE(None, ctypes.c_uint32, ctypes.c_uint32)

LONG = bytes((i * 7 + i // 300) & 255 for i in range(3 * SECTOR + 123))
TEXT = b"Bonjour depuis le disque.\r\nDeuxieme ligne.\r\n"
TREE = {
    "Lisezmoi.txt": TEXT,
    "Photos de vacances": {"Plage au matin.bmp": b"BM" + bytes(60), "Notes.txt": b"abc"},
    "Longue.bin": LONG,
    "Vide.bin": b"",
    "Jeux": {"Niveau 1": {"Carte.dat": bytes(range(200))}},
}


class Report(ctypes.Structure):
    _fields_ = [("outcome", ctypes.c_uint32), ("present", ctypes.c_uint32), ("status", ctypes.c_uint32),
                ("error", ctypes.c_uint32), ("sense", ctypes.c_uint32), ("retries", ctypes.c_uint32),
                ("reads", ctypes.c_uint32), ("model", ctypes.c_char * 25),
                ("asked", ctypes.c_uint32), ("asked_sense", ctypes.c_uint32)]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class IsoTests(unittest.TestCase):
    """The reader alone, fed sectors straight from the image."""

    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def mount(self, image, expect=OK, fail_at=None):
        def read(sector, out):
            data = image.read(sector)
            if data is None or (fail_at is not None and sector >= fail_at): return 1
            ctypes.memmove(out, data, SECTOR)
            return 0
        self.hook = SECTOR_HOOK(read)
        self.fs = ctypes.create_string_buffer(self.lib.xo_test_fat_bytes())
        self.image = image
        self.assertEqual(self.lib.xo_iso_mount(self.fs, ctypes.cast(self.hook, ctypes.c_void_p)), expect)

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
        self.assertEqual(buffer.raw[length:], b"\xa5\xa5")          # Never writes past the request.
        return code, buffer.raw[:done.value]

    def tearDown(self):
        image = getattr(self, "image", None)
        if image:                                                   # Never a sector outside the disc.
            self.assertTrue(all(sector < len(image.sectors) for sector in image.reads))

    def test_plain_names(self):
        self.mount(IsoImage(TREE))
        self.assertEqual((self.lib.xo_iso_wide(), self.lib.xo_iso_sectors()), (0, len(self.image.sectors)))
        code, entries, more = self.listing()
        self.assertEqual((code, more), (OK, 0))
        self.assertEqual([(n, d, s) for n, d, s, _ in entries],
                         [("LISEZMOI.TXT", 0, len(TEXT)), ("PHOTOS DE VACANCES", 1, 0),
                          ("LONGUE.BIN", 0, len(LONG)), ("VIDE.BIN", 0, 0), ("JEUX", 1, 0)])

    def test_long_names_when_the_disc_has_them(self):
        self.mount(IsoImage(TREE, joliet=True))
        self.assertEqual(self.lib.xo_iso_wide(), 1)
        self.assertEqual([n for n, _, _, _ in self.listing()[1]],
                         ["Lisezmoi.txt", "Photos de vacances", "Longue.bin", "Vide.bin", "Jeux"])
        folder = self.find("Photos de vacances")
        self.assertEqual([(n, s) for n, _, s, _ in self.listing(folder[3])[1]],
                         [("Plage au matin.bmp", 62), ("Notes.txt", 3)])

    def test_nested_folders_hide_themselves_and_their_parent(self):
        self.mount(IsoImage(TREE, joliet=True))
        games = self.find("Jeux")
        level = self.find("Niveau 1", games[3])
        self.assertEqual([(n, d, s) for n, d, s, _ in self.listing(level[3])[1]], [("Carte.dat", 0, 200)])
        self.assertEqual(self.content(self.find("Carte.dat", level[3])), (OK, bytes(range(200))))

    def test_file_contents_whole_and_in_pieces(self):
        for joliet in (False, True):
            self.mount(IsoImage(TREE, joliet=joliet))
            entry = self.find("Longue.bin" if joliet else "LONGUE.BIN")
            self.assertEqual(self.content(entry), (OK, LONG))
            for offset, length in ((0, 1), (SECTOR - 1, 2), (SECTOR, SECTOR), (5, 3 * SECTOR), (len(LONG) - 3, 3)):
                self.assertEqual(self.content(entry, offset, length), (OK, LONG[offset:offset + length]))
            self.assertEqual(self.content(entry, len(LONG) - 3, 50), (OK, LONG[-3:]))   # Stops at the size.
            self.assertEqual(self.content(entry, len(LONG), 10), (OK, b""))
            empty = self.find("Vide.bin" if joliet else "VIDE.BIN")
            self.assertEqual((empty[3], self.content(empty)), (0, (OK, b"")))

    def test_paging(self):
        self.mount(IsoImage({"F%02d.TXT" % i: b"x" * i for i in range(20)}))
        code, first, more = self.listing(limit=8)
        self.assertEqual((code, len(first), more), (OK, 8, 1))
        code, rest, more = self.listing(skip=16, limit=8)
        self.assertEqual((code, [n for n, _, _, _ in rest], more), (OK, ["F16.TXT", "F17.TXT", "F18.TXT", "F19.TXT"], 0))
        self.assertEqual(self.listing(skip=20)[1:], ([], 0))

    def test_not_a_data_disc(self):
        image = IsoImage(TREE)
        image.sectors[16] = bytes(SECTOR)
        self.mount(image, NOT_ISO)
        self.assertEqual(self.listing()[0], READ_ERROR)             # Nothing mounted: nothing listed.
        image = IsoImage(TREE)
        image.patch(16, 1, b"CD002")
        self.mount(image, NOT_ISO)

    def test_unreadable_disc(self):
        self.mount(IsoImage(TREE), READ_ERROR, fail_at=16)
        image = IsoImage(TREE)
        self.mount(image)
        root = struct.unpack("<I", image.sectors[16][158:162])[0]
        self.mount(image, OK, fail_at=root)
        self.assertEqual(self.listing()[0], READ_ERROR)

    def test_unsupported_block_size(self):
        self.mount(IsoImage(TREE, block=512), BAD_GEOMETRY)

    def test_damaged_descriptor(self):
        for offset, data in ((80, struct.pack("<I", 5)),            # A disc of five sectors.
                             (158, struct.pack("<I", 9)),           # Root folder before the descriptors.
                             (158, struct.pack("<I", 0x7fffffff)),  # Root folder beyond the disc.
                             (156, b"\x10"),                        # Root record too short.
                             (181, b"\x00")):                       # Root is not a folder.
            image = IsoImage(TREE)
            image.patch(16, offset, data)
            self.mount(image, BAD_GEOMETRY)

    def test_damaged_folders_are_refused_not_followed(self):
        def damaged(offset, data, name=b"LONGUE.BIN;1"):
            image = IsoImage(TREE)
            self.mount(image)
            root = struct.unpack("<I", image.sectors[16][158:162])[0]
            image.patch(root, image.find(root, name) + offset, data)
            self.mount(image)                                       # Drops the cached sector.
            return self.listing()[0]
        self.assertEqual(damaged(0, b"\x05"), BAD_CHAIN)            # Record shorter than its header.
        # A record that claims the room of its neighbours is believable in
        # itself: the neighbours disappear, nothing outside the sector is read.
        self.assertEqual(damaged(0, b"\xfe"), OK)
        self.assertEqual([n for n, _, _, _ in self.listing()[1]], ["LISEZMOI.TXT", "PHOTOS DE VACANCES", "LONGUE.BIN"])
        image = IsoImage({"F%02d.TXT" % i: b"x" for i in range(46)})
        self.mount(image)
        root = struct.unpack("<I", image.sectors[16][158:162])[0]
        image.patch(root, image.find(root, b"F45.TXT;1"), b"\xff")  # Record running out of the sector.
        self.mount(image)
        self.assertEqual(self.listing()[0], BAD_CHAIN)
        self.assertEqual(damaged(32, b"\xf0"), BAD_CHAIN)           # Name longer than the record.
        self.assertEqual(damaged(2, struct.pack("<I", 0x00ffffff)), BAD_CHAIN)   # File beyond the disc.
        self.assertEqual(damaged(10, struct.pack("<I", 0x7fffffff)), BAD_CHAIN)  # File larger than the disc.
        self.assertEqual(damaged(2, struct.pack("<I", 0x00ffffff), b"JEUX"), BAD_CHAIN)

    def test_folder_that_is_not_one(self):
        self.mount(IsoImage(TREE))
        entry = self.find("LONGUE.BIN")
        self.assertEqual(self.listing(entry[3])[0], BAD_CHAIN)      # A file's sectors are not a folder.
        self.assertEqual(self.listing(len(self.image.sectors) + 5)[0], BAD_CHAIN)
        self.assertEqual(self.content((0, 0, 100, len(self.image.sectors)))[0], BAD_CHAIN)
        self.assertEqual(self.content((0, 0, 0x7fffffff, entry[3]), 0, 16)[0], BAD_CHAIN)

    def test_files_in_several_pieces_are_hidden(self):
        image = IsoImage(TREE)
        self.mount(image)
        root = struct.unpack("<I", image.sectors[16][158:162])[0]
        image.patch(root, image.find(root, b"LONGUE.BIN;1") + 25, b"\x80")
        self.mount(image)
        self.assertNotIn("LONGUE.BIN", [n for n, _, _, _ in self.listing()[1]])

    def test_a_disc_volume_has_no_place_for_a_save(self):
        self.mount(IsoImage(TREE))
        lba = ctypes.c_uint32(77)
        self.assertNotEqual(self.lib.xo_fat_file_sector(self.fs, self.find("LISEZMOI.TXT")[3], ctypes.byref(lba)), 0)
        self.assertEqual(lba.value, 77)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class DriveTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()
        cls.lib.xo_dvd_report.restype = ctypes.POINTER(Report)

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
        # Whatever the test did: only the drive's registers, never the hard
        # disk's (0xea001300), and nothing but the three reading packets.
        touched = self.sim.reads8 + [a for a, _ in self.sim.writes8] + self.sim.reads + [a for a, _, _ in self.sim.writes]
        self.assertFalse([hex(a) for a in touched if 0xea001240 <= a < 0xea001400])
        if self.sim.drive:
            self.assertEqual(self.sim.drive.other_commands, [])
            self.assertTrue(all(p[0] in (0x03, 0x12, 0x28, 0x43, 0xbe) for p in self.sim.drive.packets))

    def drive(self, disc=None, **options):
        self.sim.drive = Drive(self.sim, disc, **options)
        return self.sim.drive

    def report(self):
        return self.lib.xo_dvd_report().contents

    def read(self, sector):
        out = ctypes.create_string_buffer(SECTOR + 4)
        out[SECTOR:] = b"\xa5" * 4
        code = self.lib.xo_dvd_read(sector, out)
        self.assertEqual(out.raw[SECTOR:], b"\xa5" * 4)
        return code, out.raw[:SECTOR]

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
        for _ in range(4):
            self.press(DOWN)
        self.assertEqual(self.lines()[5], "> FICHIERS DU DISQUE")
        self.press(A)
        self.assertEqual(self.lib.xo_menu_screen(), FILES)

    # ---- the drive
    def test_drive_names_itself(self):
        drive = self.drive()
        self.assertEqual(self.lib.xo_dvd_probe(), DVD_OK)
        report = self.report()
        self.assertEqual((report.present, report.model), (1, b"TESTDRV DVD-ROM XO-1"))
        self.assertEqual(drive.packets, [bytes([0x12, 0, 0, 0, 36, 0xc0]) + bytes(6)])
        self.assertEqual(report.asked, 0)
        # The packet goes out as libxenon sends it.
        self.assertEqual([(a & 0xff, v) for a, v in self.sim.writes8],
                         [(6, 0), (1, 0), (2, 0), (5, 0xff), (4, 0xff), (7, 0xa0)])

    def test_a_drive_that_will_not_name_itself_still_reads(self):
        image = IsoImage(TREE)
        self.drive(image).mute = True
        self.assertEqual(self.lib.xo_dvd_probe(), DVD_OK)
        report = self.report()
        self.assertEqual((report.present, report.model, report.asked, report.asked_sense),
                         (1, b"", REFUSED, 0x052400))
        self.assertEqual(self.read(16), (DVD_OK, image.sectors[16]))

    def test_no_drive(self):
        self.assertEqual(self.lib.xo_dvd_probe(), ABSENT)
        self.assertEqual(self.read(16)[0], ABSENT)
        self.assertEqual(self.sim.writes8, [])                      # Nothing is written to an empty bus.

    def test_sectors_are_read_in_order(self):
        image = IsoImage(TREE, joliet=True)
        drive = self.drive(image)
        for sector in (16, 17, len(image.sectors) - 1, 20):
            self.assertEqual(self.read(sector), (DVD_OK, image.sectors[sector]))
        self.assertEqual(self.report().reads, 4)
        reads = [p for p in drive.packets if p[0] == 0x28]
        self.assertEqual(reads[0], bytes([0x28, 0, 0, 0, 0, 16, 0, 0, 1, 0, 0, 0]))
        self.assertTrue(all(p[7:9] == b"\x00\x01" for p in reads))   # One sector at a time.

    def test_slow_drive(self):
        image = IsoImage(TREE)
        self.drive(image, ).busy_ms = 40
        self.assertEqual(self.read(18), (DVD_OK, image.sectors[18]))

    def test_empty_tray(self):
        self.drive(None)
        self.assertEqual(self.read(16)[0], NO_DISC)
        self.assertEqual(self.report().sense, 0x023a00)
        self.assertLess(self.sim.time, 2000)

    def test_disc_spinning_up(self):
        image = IsoImage(TREE)
        drive = self.drive(image)
        drive.not_ready, drive.attention = 3, True
        self.assertEqual(self.lib.xo_dvd_probe(), DVD_OK)           # Counters start again here.
        self.assertEqual(self.read(16), (DVD_OK, image.sectors[16]))
        self.assertEqual(self.report().retries, 4)
        self.assertGreaterEqual(self.sim.time, 2000)                # Half a second between tries.

    def test_disc_never_ready(self):
        drive = self.drive(IsoImage(TREE))
        drive.not_ready = 1000
        self.assertEqual(self.read(16)[0], NOT_READY)
        self.assertLess(self.sim.time, 15000)                       # Bounded: about ten seconds.

    def test_stuck_drive_gives_up(self):
        drive = self.drive(IsoImage(TREE))
        self.assertEqual(self.lib.xo_dvd_probe(), DVD_OK)
        drive.stuck = True
        self.assertEqual(self.read(16)[0], TIMEOUT)
        self.assertLess(self.sim.time, 3000)
        self.assertEqual(self.report().status, 0x80)

    def test_sector_outside_the_disc(self):
        self.drive(IsoImage(TREE))
        self.assertEqual(self.read(0x00ffffff)[0], REFUSED)
        self.assertEqual(self.report().sense >> 16, 5)

    # ---- the browser on a disc
    def entries(self):
        result = []
        for line in self.lines():
            if line[:2] in ("> ", "  ") and len(line) > 50:
                result.append((line[0] == ">", line[2:50].rstrip(), line[51:].strip()))
        return result

    def test_browsing_a_disc(self):
        self.drive(IsoImage(TREE, joliet=True))
        self.open_disc()
        self.assertEqual(self.lines()[:2], ["FICHIERS DU DISQUE", "DOSSIER : RACINE DU DISQUE"])
        self.assertEqual(self.entries(), [(True, "Lisezmoi.txt", str(len(TEXT))),
                                          (False, "Photos de vacances", "<DOSSIER>"),
                                          (False, "Longue.bin", str(len(LONG))), (False, "Vide.bin", "0"),
                                          (False, "Jeux", "<DOSSIER>")])
        self.assertEqual(self.lib.xo_disk_on_disc(), 1)
        self.press(A)
        self.assertEqual(self.lines(), ["Lisezmoi.txt", "TAILLE : %d OCTETS" % len(TEXT),
                                        "Bonjour depuis le disque.", "Deuxieme ligne.", "B : RETOUR"])
        self.press(B)
        self.press(DOWN)
        self.press(A)
        self.assertEqual(self.lines()[1], "DOSSIER : Photos de vacances")
        self.assertEqual([name for _, name, _ in self.entries()], ["Plage au matin.bmp", "Notes.txt"])
        self.press(B)
        self.assertEqual(self.lines()[1], "DOSSIER : RACINE DU DISQUE")
        self.press(B)
        self.assertEqual(self.lib.xo_menu_screen(), MAIN)

    def test_messages_without_a_readable_disc(self):
        self.open_disc()
        self.assertIn("LE LECTEUR DE DISQUE NE REPOND PAS", self.lines())
        self.press(B)
        self.drive(None)
        self.open_disc()
        self.assertIn("PAS DE DISQUE LISIBLE DANS LE LECTEUR", self.lines())
        self.assertIn("A : REESSAYER     B : RETOUR", self.lines())
        self.sim.drive.disc = AudioDisc([bytes(2352)])
        self.sim.drive.no_toc = True                                # Neither data nor a list of tracks.
        self.press(A)                                               # Tries again with a disc now in.
        self.assertIn("CE N'EST PAS UN DISQUE DE DONNEES (ISO 9660)", self.lines())
        image = IsoImage(TREE)
        image.sectors[16] = bytes(SECTOR)
        self.sim.drive.disc = image
        self.press(A)
        self.assertIn("CE N'EST PAS UN DISQUE DE DONNEES (ISO 9660)", self.lines())
        self.sim.drive.disc = IsoImage(TREE)
        self.press(A)
        self.assertEqual(self.lines()[1], "DOSSIER : RACINE DU DISQUE")

    def test_the_key_browser_is_not_the_disc(self):
        self.drive(IsoImage(TREE))
        self.open_disc()
        self.press(B)
        packets = len(self.sim.drive.packets)
        for _ in range(12):                                         # All the way round to the row above.
            self.press(DOWN)
        self.assertEqual(self.lines()[4], "> FICHIERS DE LA CLE USB")
        self.press(A)
        self.assertEqual(self.lines()[0], "FICHIERS DE LA CLE USB")
        self.assertEqual(self.lib.xo_disk_on_disc(), 0)
        self.assertEqual(len(self.sim.drive.packets), packets)      # The drive is left alone.


if __name__ == "__main__":
    unittest.main()

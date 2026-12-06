"""Runs the disc reader, the drive driver and the browser on a disc on
Windows x64, against a disc image and a drive written for the tests
(tests/dvd_sim.py). The drive behaves as libxenon's driver assumes: none of
it was observed on a console.

Since M98 a READ carries up to 16 sectors, as libxenon's does: files are
read by runs, X on a file of a data disc measures both ways, and the
driver's rules for a run are taken out one at a time (DVD_FAULTS), on
kernel/dvd.c built alone. Since M99 (the user's decision) the measure asks
the drive for its highest read speed between its two passes (SET CD SPEED),
and counts the waits; nowhere else is that packet sent. Since M100 the
kernel lives while the drive makes it wait (a hook called about every
20 ms), B stops the wait, and a disc changed under the reads, or a tray
that moved, is read again from its root.
"""
import ctypes
import os
import re
import struct
import subprocess
import unittest
from pathlib import Path
from dvd_sim import SECTOR, AudioDisc, Drive, IsoImage
from native_video import menu_goto, screen_text  # M124: the main menu in sections.
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, FatEntry, MenuInfo,
                          PadState, load_renderer, screen_text, snapshot)
from usb_sim import Simulator
from native_video import find_zig
from test_hdd_write import SHIM, action_number

OK, READ_ERROR, NOT_ISO, BAD_GEOMETRY, BAD_CHAIN = 0, 1, 2, 4, 5
DVD_OK, ABSENT, TIMEOUT, REFUSED, NO_DISC, NOT_READY, STOPPED = range(7)
IDLE_HOOK = ctypes.CFUNCTYPE(ctypes.c_uint32)
OTHER = {"Autre disque.txt": b"Un autre disque.\r\n", "Musique": {"piste.txt": b"x"}}
DOWN, A, B, X = 0x0002, 0x1000, 0x2000, 0x4000
ROOT = Path(__file__).resolve().parents[1]
RUN = 16
BIG = bytes((i * 13 + i // 2048) & 255 for i in range(40 * SECTOR + 77))      # Two whole runs and a half.
RUN_HOOK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p)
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
                ("asked", ctypes.c_uint32), ("asked_sense", ctypes.c_uint32), ("commands", ctypes.c_uint32),
                ("speed", ctypes.c_uint32), ("speed_sense", ctypes.c_uint32)]


class Measure(ctypes.Structure):
    """struct xo_files_measure of include/files.h (M99)."""
    _fields_ = [("code", ctypes.c_uint32), ("stopped", ctypes.c_uint32), ("speed", ctypes.c_uint32),
                ("bytes", ctypes.c_uint32 * 2), ("ms", ctypes.c_uint32 * 2), ("pauses", ctypes.c_uint32 * 2)]


SPEED = bytes([0xbb, 0, 0xff, 0xff, 0xff, 0xff, 0, 0, 0, 0, 0, 0])
NOT_ASKED = 0xffffffff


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

    def test_whole_sectors_by_runs(self):
        """M98: the whole sectors of a file read by runs of 16 at most, the
        pieces at either end one sector at a time; never past the request."""
        image = IsoImage({"GROS.BIN": BIG, "PETIT.TXT": TEXT})
        self.mount(image)
        runs = []

        def run(sector, count, out):
            runs.append((sector, count))
            if not 1 <= count <= RUN or sector + count > len(image.sectors): return 1
            ctypes.memmove(out, b"".join(image.read(sector + i) for i in range(count)), count * SECTOR)
            return 0
        self.run_hook = RUN_HOOK(run)
        self.lib.xo_iso_fast(ctypes.cast(self.run_hook, ctypes.c_void_p))
        entry = self.find("GROS.BIN")
        self.assertEqual(self.content(entry), (OK, BIG))
        first = entry[3]
        self.assertEqual(runs, [(first, 16), (first + 16, 16), (first + 32, 8)])
        runs.clear()
        self.assertEqual(self.content(entry, 5, 20 * SECTOR), (OK, BIG[5:5 + 20 * SECTOR]))
        self.assertEqual(runs, [(first + 1, 16), (first + 17, 3)])     # The first piece and the last by the cache.
        runs.clear()
        self.assertEqual(self.content(entry, 0, SECTOR + 7), (OK, BIG[:SECTOR + 7]))
        self.assertEqual(runs, [])                                    # One whole sector: no run.
        self.assertEqual(self.content(self.find("PETIT.TXT")), (OK, TEXT))
        self.assertEqual(runs, [])
        self.mount(image)                                             # A new mount forgets the runs.
        self.assertEqual(self.content(self.find("GROS.BIN")), (OK, BIG))
        self.assertEqual(runs, [])

    def test_a_run_that_fails(self):
        image = IsoImage({"GROS.BIN": BIG})
        self.mount(image)
        self.run_hook = RUN_HOOK(lambda sector, count, out: 1)
        self.lib.xo_iso_fast(ctypes.cast(self.run_hook, ctypes.c_void_p))
        self.assertEqual(self.content(self.find("GROS.BIN"))[0], READ_ERROR)
        self.lib.xo_iso_fast(None)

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
        self.speed_ok = False                                       # M99: the speed only in its own tests.

    def tearDown(self):
        self.lib.xo_dvd_on_idle(None)                               # M100: never left to the next test.
        self.lib.xo_test_set_hooks8(None, None)
        self.lib.xo_disk_select(0)
        # Whatever the test did: only the drive's registers, never the hard
        # disk's (0xea001300), and nothing but the three reading packets.
        touched = self.sim.reads8 + [a for a, _ in self.sim.writes8] + self.sim.reads + [a for a, _, _ in self.sim.writes]
        self.assertFalse([hex(a) for a in touched if 0xea001240 <= a < 0xea001400])
        if self.sim.drive:
            self.assertEqual(self.sim.drive.other_commands, [])
            allowed = (0x03, 0x12, 0x28, 0x43, 0xbe) + ((0xbb,) if self.speed_ok else ())
            self.assertTrue(all(p[0] in allowed for p in self.sim.drive.packets))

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
        menu_goto(self.press, self.lines, "FICHIERS DU DISQUE")
        self.assertIn("> FICHIERS DU DISQUE", self.lines())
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

    # ---- several sectors by one READ (M98)
    def read_many(self, sector, count):
        out = ctypes.create_string_buffer(count * SECTOR + 4 if count else 4)
        out[len(out) - 4:] = b"\xa5" * 4
        code = self.lib.xo_dvd_read_many(sector, count, out)
        self.assertEqual(out.raw[len(out) - 4:], b"\xa5" * 4)         # Never past the run.
        return code, out.raw[:count * SECTOR]

    def test_sixteen_sectors_a_command(self):
        image = IsoImage({"GROS.BIN": BIG})
        drive = self.drive(image)
        self.assertEqual(self.lib.xo_dvd_probe(), DVD_OK)
        self.assertEqual(self.read_many(16, 16), (DVD_OK, b"".join(image.sectors[16:32])))
        self.assertEqual((self.report().reads, self.report().commands), (16, 1))
        self.assertEqual(drive.packets[-1], bytes([0x28, 0, 0, 0, 0, 16, 0, 0, 16, 0, 0, 0]))
        for count in (1, 2, 5):
            self.assertEqual(self.read_many(17, count), (DVD_OK, b"".join(image.sectors[17:17 + count])))
        self.assertEqual(self.report().commands, 4)
        self.assertEqual(self.read(18), (DVD_OK, image.sectors[18]))   # The one-sector READ is as it was.
        self.assertEqual(self.report().commands, 5)

    def test_a_run_too_long_or_empty_sends_nothing(self):
        drive = self.drive(IsoImage(TREE))
        self.assertEqual(self.lib.xo_dvd_probe(), DVD_OK)
        sent = len(drive.packets)
        for count in (0, 17, 300):
            self.assertEqual(self.read_many(16, count)[0], REFUSED, count)
        self.assertEqual(self.lib.xo_dvd_read_many(16, 2, None), REFUSED)
        self.assertEqual(len(drive.packets), sent)

    def test_a_drive_that_pauses_between_sectors(self):
        image = IsoImage({"GROS.BIN": BIG})
        drive = self.drive(image)
        drive.pause_every, drive.busy_ms = 3, 5
        self.assertEqual(self.read_many(20, 16), (DVD_OK, b"".join(image.sectors[20:36])))

    def test_a_failure_between_two_sectors_is_seen_at_once(self):
        image = IsoImage({"GROS.BIN": BIG})
        drive = self.drive(image)
        self.assertEqual(self.lib.xo_dvd_probe(), DVD_OK)
        drive.fail_after = 5
        start = self.sim.time
        self.assertEqual(self.read_many(20, 16)[0], REFUSED)
        self.assertLess(self.sim.time - start, 100)                   # Not a five-second wait.
        self.assertEqual((self.report().sense, self.report().reads), (0x031100, 0))
        self.assertEqual([p[0] for p in drive.packets[-2:]], [0x28, 0x03])   # Not asked again.

    def test_a_run_while_the_disc_spins_up(self):
        image = IsoImage({"GROS.BIN": BIG})
        drive = self.drive(image)
        drive.not_ready, drive.attention = 2, True
        self.assertEqual(self.lib.xo_dvd_probe(), DVD_OK)
        self.assertEqual(self.read_many(16, 8), (DVD_OK, b"".join(image.sectors[16:24])))
        self.assertEqual(self.report().retries, 3)
        drive.not_ready = 1000
        self.assertEqual(self.read_many(16, 8)[0], NOT_READY)
        self.assertLess(self.sim.time, 30000)

    def test_a_run_past_the_end_of_the_disc(self):
        image = IsoImage(TREE)
        self.drive(image)
        self.assertEqual(self.read_many(len(image.sectors) - 2, 4)[0], REFUSED)
        self.assertEqual(self.report().sense >> 16, 5)
        self.drive(None)
        self.assertEqual(self.read_many(16, 4)[0], NO_DISC)
        self.sim.drive = None
        self.lib.xo_disk_select(0)
        self.assertEqual(self.lib.xo_dvd_probe(), ABSENT)
        self.assertEqual(self.read_many(16, 4)[0], ABSENT)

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
        self.assertIn("CE N'EST PAS UN DISQUE DE DONNEES (ISO 9660, UDF, HFS)", self.lines())
        image = IsoImage(TREE)
        image.sectors[16] = bytes(SECTOR)
        self.sim.drive.disc = image
        self.press(A)
        self.assertIn("CE N'EST PAS UN DISQUE DE DONNEES (ISO 9660, UDF, HFS)", self.lines())
        self.sim.drive.disc = IsoImage(TREE)
        self.press(A)
        self.assertEqual(self.lines()[1], "DOSSIER : RACINE DU DISQUE")

    def test_a_file_opened_from_a_disc_is_read_by_runs(self):
        image = IsoImage({"GROS.TXT": BIG.replace(b"\0", b"a")[:30 * SECTOR], "PETIT.TXT": TEXT}, joliet=True)
        drive = self.drive(image)
        self.open_disc()
        self.press(A)                                               # The text reader takes its window.
        reads = [p for p in drive.packets if p[0] == 0x28]
        self.assertIn(8, [p[7] << 8 | p[8] for p in reads])         # Its 16 KiB window: eight sectors by one READ.
        self.assertEqual(self.lines()[0], "GROS.TXT")

    def test_x_measures_both_ways(self):
        image = IsoImage({"GROS.BIN": BIG, "Dossier": {"x.txt": b"x"}, "VIDE.BIN": b""}, joliet=True)
        drive = self.drive(image)
        self.open_disc()
        self.assertEqual(self.lines()[-1], "A : OUVRIR  X : MESURER LA LECTURE  Y : COPIER  B : RETOUR")   # M105: Y too.
        state = PadState(1, X, 0, 0, 0, 0, 0, 0)
        self.assertEqual(self.lib.xo_menu_input(ctypes.byref(state)), action_number("XO_ACTION_DISC_MEASURE"))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))
        file = self.lib.xo_files_selected()
        self.assertTrue(file)
        self.assertEqual(FatEntry.from_address(file).name, b"GROS.BIN")
        # What kernel/main.c does for the action (disc_measure), both passes.
        sizes, ms = [], [400, 25]
        for per in (1, RUN):
            before = len(drive.packets)
            read, stopped = ctypes.c_uint32(), ctypes.c_uint32()
            self.assertEqual(self.lib.xo_disk_measure(file, per, 8 << 20, None, ctypes.byref(read),
                                                      ctypes.byref(stopped)), DVD_OK)
            sizes.append(read.value)
            counts = [p[7] << 8 | p[8] for p in drive.packets[before:] if p[0] == 0x28]
            self.assertEqual(counts, [1] * 41 if per == 1 else [16, 16, 9])
        self.assertEqual(sizes, [len(BIG)] * 2)
        m = Measure(0, 0, 0, (sizes[0], sizes[1]), (400, 25), (300, 20))
        self.lib.xo_files_after_measure(ctypes.byref(m))
        lines = self.lines()
        self.assertEqual(lines[0], "MESURE DE LA LECTURE DU DISQUE")
        self.assertIn("VITESSE DU LECTEUR :        80 KO EN 400 MS, 200 KO/S", lines)
        self.assertIn("  DONT 300 PAUSES D'UNE MS A ATTENDRE LE LECTEUR", lines)
        self.assertIn("VITESSE MAXIMALE DEMANDEE : 80 KO EN 25 MS, 3200 KO/S", lines)
        self.assertIn("RIEN N'A ETE ECRIT NI GARDE. LE LECTEUR OUBLIE", lines)
        self.assertEqual(lines[-1], "B : RETOUR")
        self.press(B)
        self.assertEqual(self.lines()[1], "DOSSIER : RACINE DU DISQUE")
        for name, keys in (("Dossier", "A : OUVRIR     B : RETOUR"),          # Nothing to measure there,
                           ("VIDE.BIN", "A : OUVRIR     Y : COPIER SUR LE DISQUE DUR     B : RETOUR")):    # M105.
            self.press(DOWN)
            self.assertEqual(self.lines()[-1], keys, name)
            state.buttons = X
            self.assertEqual(self.lib.xo_menu_input(ctypes.byref(state)), 0)
            state.buttons = 0
            self.lib.xo_menu_input(ctypes.byref(state))

    def test_the_measure_stops_and_refuses(self):
        image = IsoImage({"GROS.BIN": BIG})
        drive = self.drive(image)
        self.open_disc()
        state = PadState(1, X, 0, 0, 0, 0, 0, 0)
        self.lib.xo_menu_input(ctypes.byref(state))
        file = self.lib.xo_files_selected()
        calls = []
        tick = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32)(
            lambda done, size: calls.append((done, size)) or 1)
        read, stopped = ctypes.c_uint32(), ctypes.c_uint32()
        self.assertEqual(self.lib.xo_disk_measure(file, 1, 8 << 20, ctypes.cast(tick, ctypes.c_void_p),
                                                  ctypes.byref(read), ctypes.byref(stopped)), DVD_OK)
        self.assertEqual((read.value, stopped.value, calls), (32 * SECTOR, 1, [(32 * SECTOR, len(BIG))]))
        self.assertEqual(self.lib.xo_disk_measure(file, 1, 3 * SECTOR, None, ctypes.byref(read),
                                                  ctypes.byref(stopped)), DVD_OK)
        self.assertEqual(read.value, 3 * SECTOR)                     # At most `most` bytes.
        for per in (0, RUN + 1):
            self.assertEqual(self.lib.xo_disk_measure(file, per, 8 << 20, None, ctypes.byref(read),
                                                      ctypes.byref(stopped)), REFUSED)
        entry = FatEntry.from_address(file)
        outside = FatEntry(b"X", 0, 4 * SECTOR, len(image.sectors) - 2, 1)
        self.assertEqual(self.lib.xo_disk_measure(ctypes.byref(outside), 1, 8 << 20, None, ctypes.byref(read),
                                                  ctypes.byref(stopped)), REFUSED)
        drive.fail_after = 3
        self.assertEqual(self.lib.xo_disk_measure(file, RUN, 8 << 20, None, ctypes.byref(read),
                                                  ctypes.byref(stopped)), REFUSED)
        m = Measure(REFUSED, 0, NOT_ASKED, (len(BIG), 0), (400, 0), (0, 0))
        self.lib.xo_files_after_measure(ctypes.byref(m))
        self.assertIn("LE LECTEUR A REFUSE OU N'A PAS REPONDU (CODE 3).", self.lines())
        self.assertNotIn("VITESSE MAXIMALE", " ".join(self.lines()))
        self.lib.xo_disk_select(0)                                  # The key: nothing to measure.
        self.assertEqual(self.lib.xo_disk_measure(ctypes.byref(entry), 1, 8 << 20, None, ctypes.byref(read),
                                                  ctypes.byref(stopped)), REFUSED)

    # ---- the highest read speed (M99)
    def measure_x(self):
        state = PadState(1, X, 0, 0, 0, 0, 0, 0)
        self.assertEqual(self.lib.xo_menu_input(ctypes.byref(state)), action_number("XO_ACTION_DISC_MEASURE"))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))
        file = self.lib.xo_files_selected()
        self.assertTrue(file)
        return file

    def a_pass(self, file, m, index):
        """A pass as kernel/main.c runs it: its time and its pauses."""
        before, after = (ctypes.c_uint32 * 3)(), (ctypes.c_uint32 * 3)()
        read, stopped = ctypes.c_uint32(), ctypes.c_uint32()
        self.lib.xo_dvd_waits(before)
        start = self.sim.time
        self.assertEqual(self.lib.xo_disk_measure(file, RUN, 8 << 20, None, ctypes.byref(read), ctypes.byref(stopped)),
                         DVD_OK)
        self.lib.xo_dvd_waits(after)
        m.bytes[index], m.ms[index], m.pauses[index] = read.value, self.sim.time - start, after[2] - before[2]
        return after[0] - before[0]

    def test_the_highest_speed_between_the_two_passes(self):
        self.speed_ok = True
        drive = self.drive(IsoImage({"GROS.BIN": BIG}))
        drive.sector_ms, drive.fast_sector_ms = 4, 1
        self.open_disc()
        file = self.measure_x()
        m = Measure(0, 0, NOT_ASKED)
        waits = self.a_pass(file, m, 0)
        self.assertEqual(drive.speeds, [])                          # Opening and the first pass ask nothing.
        m.speed = self.lib.xo_disk_disc_speed()
        self.a_pass(file, m, 1)
        self.assertEqual((m.speed, drive.speeds, self.report().speed), (DVD_OK, [SPEED], DVD_OK))
        self.assertEqual([p for p in drive.packets if p[0] == 0xbb], [SPEED])  # Once.
        self.assertGreater(m.ms[0], 3 * m.ms[1])                    # 4 ms a sector, then 1.
        self.assertGreaterEqual(m.pauses[0], 41 * 4)
        self.assertLess(m.pauses[1], m.pauses[0] // 3)
        self.assertGreaterEqual(waits, 41)
        self.lib.xo_files_after_measure(ctypes.byref(m))
        lines = self.lines()
        rate = [(m.bytes[i] >> 10) * 1000 // m.ms[i] for i in (0, 1)]
        self.assertIn("VITESSE DU LECTEUR :        80 KO EN %d MS, %d KO/S" % (m.ms[0], rate[0]), lines)
        self.assertIn("VITESSE MAXIMALE DEMANDEE : 80 KO EN %d MS, %d KO/S" % (m.ms[1], rate[1]), lines)
        self.assertIn("  DONT %d PAUSES D'UNE MS A ATTENDRE LE LECTEUR" % m.pauses[1], lines)

    def test_a_drive_that_refuses_the_speed(self):
        self.speed_ok = True
        image = IsoImage({"GROS.BIN": BIG})
        drive = self.drive(image)
        drive.no_speed = True
        self.open_disc()
        file = self.measure_x()
        self.assertEqual(self.lib.xo_disk_disc_speed(), REFUSED)
        self.assertEqual((self.report().speed, self.report().speed_sense), (REFUSED, 0x052000))
        m = Measure(0, 0, REFUSED)
        self.a_pass(file, m, 1)                                     # Still read, at its own speed.
        self.assertEqual(m.bytes[1], len(BIG))
        m.bytes[0], m.ms[0], m.ms[1] = len(BIG), 400, 400
        self.lib.xo_files_after_measure(ctypes.byref(m))
        lines = self.lines()
        self.assertIn("LE LECTEUR A REFUSE LA VITESSE MAXIMALE (CODE 3).", lines)
        self.assertIn("SANS LA VITESSE MAXIMALE :  80 KO EN 400 MS, 200 KO/S", lines)
        self.assertNotIn("VITESSE MAXIMALE DEMANDEE", " ".join(lines))

    def test_no_speed_off_a_data_disc(self):
        drive = self.drive(AudioDisc([bytes(2352)] * 3))
        self.open_disc()
        self.assertEqual(self.lines()[0], "CD AUDIO")
        self.assertEqual(self.lib.xo_disk_disc_speed(), REFUSED)
        self.lib.xo_disk_select(0)                                  # The key.
        self.assertEqual(self.lib.xo_disk_disc_speed(), REFUSED)
        self.assertEqual((drive.speeds, [p for p in drive.packets if p[0] == 0xbb]), ([], []))

    # ---- the kernel lives while the drive makes it wait (M100)
    def idle(self, stop_at=None):
        self.calls = 0

        def called():
            self.calls += 1
            return 1 if stop_at and self.calls >= stop_at else 0
        self.idle_hook = IDLE_HOOK(called)
        self.lib.xo_dvd_on_idle(ctypes.cast(self.idle_hook, ctypes.c_void_p))

    def test_the_kernel_lives_while_a_disc_spins_up(self):
        image = IsoImage(TREE)
        drive = self.drive(image)
        drive.not_ready = 6                                          # Three seconds.
        self.idle()
        self.assertEqual(self.read(16), (DVD_OK, image.sectors[16]))
        self.assertGreaterEqual(self.calls, 6 * 500 // 20)          # About every 20 ms.
        drive.sector_ms = 100                                       # A slow sector: the long wait too.
        before = self.calls
        self.assertEqual(self.read_many(20, 2)[0], DVD_OK)
        self.assertGreaterEqual(self.calls - before, 8)

    def test_b_stops_a_spin_up_and_a_long_wait(self):
        drive = self.drive(IsoImage({"GROS.BIN": BIG}))
        drive.not_ready = 1000
        self.idle(stop_at=5)
        start = self.sim.time
        self.assertEqual(self.read(16)[0], STOPPED)
        self.assertLess(self.sim.time - start, 1000)                # Not ten seconds.
        self.assertEqual(self.report().outcome, STOPPED)
        drive.not_ready, drive.sector_ms = 0, 500
        self.idle(stop_at=3)
        self.assertEqual(self.read_many(20, 4)[0], STOPPED)
        self.idle()                                                 # Asked again, it reads.
        drive.sector_ms = 0
        self.assertEqual(self.read_many(20, 4)[0], DVD_OK)

    def test_b_on_the_disc_page_while_it_spins_up(self):
        drive = self.drive(IsoImage(TREE, joliet=True))
        drive.not_ready = 1000
        self.idle(stop_at=3)
        self.open_disc()
        self.assertIn("LECTURE DU DISQUE ARRETEE (B)", self.lines())
        self.assertEqual(self.lines()[-1], "A : REESSAYER     B : RETOUR")
        drive.not_ready = 0
        self.idle()
        self.press(A)
        self.assertEqual(self.lines()[1], "DOSSIER : RACINE DU DISQUE")

    def test_a_disc_changed_under_the_reads(self):
        drive = self.drive(IsoImage(TREE, joliet=True))
        self.open_disc()
        self.press(DOWN)
        self.press(A)
        self.assertEqual(self.lines()[1], "DOSSIER : Photos de vacances")
        changes = self.lib.xo_dvd_changes()
        drive.disc, drive.attention = IsoImage(OTHER, joliet=True), True     # Another disc, the drive says so.
        self.press(B)
        self.assertEqual(self.lib.xo_dvd_changes(), changes + 1)
        self.assertEqual(self.lines()[1], "DOSSIER : RACINE DU DISQUE")
        self.assertEqual([name for _, name, _ in self.entries()], ["Autre disque.txt", "Musique"])

    def test_the_tray_moves(self):
        drive = self.drive(IsoImage(TREE, joliet=True))
        self.open_disc()
        self.lib.xo_disk_tray(1000)
        self.assertEqual(self.lib.xo_files_watch(1000), 1)
        self.assertIn("LE TIROIR A BOUGE.", self.lines())
        self.assertEqual(self.lines()[-1], "B : RETOUR")
        self.assertEqual(self.lib.xo_files_watch(2000), 0)          # Still moving.
        drive.disc = IsoImage(OTHER, joliet=True)
        self.assertEqual(self.lib.xo_files_watch(4001), 1)          # Still for three seconds: read again.
        self.assertEqual(self.lines()[1], "DOSSIER : RACINE DU DISQUE")
        self.assertEqual([name for _, name, _ in self.entries()], ["Autre disque.txt", "Musique"])
        self.assertEqual(self.lib.xo_files_watch(9000), 0)          # Done.
        # A file open when the tray moves: nothing of the old disc is mixed with the new.
        self.press(A)
        self.assertEqual(self.lines()[0], "Autre disque.txt")
        self.press(B)
        self.lib.xo_disk_tray(10000)
        self.assertEqual(self.lib.xo_disk_changed(), 1)
        drive.disc = IsoImage(TREE, joliet=True)
        self.press(A)                                               # The same file, from the old listing.
        self.assertIn("LE DISQUE A CHANGE : B, PUIS IL EST RELU", self.lines())
        self.press(B)
        self.assertEqual(self.lines()[1], "DOSSIER : RACINE DU DISQUE")
        self.assertEqual([name for _, name, _ in self.entries()][0], "Lisezmoi.txt")
        self.assertEqual(self.lib.xo_disk_changed(), 0)

    def test_the_tray_leaves_the_other_pages_alone(self):
        self.drive(IsoImage(TREE))
        self.lib.xo_disk_select(0)                                  # The key's page.
        self.lib.xo_disk_tray(1000)
        self.assertEqual((self.lib.xo_files_watch(1000), self.lib.xo_files_watch(5000)), (0, 0))
        self.assertEqual(self.lib.xo_disk_changed(), 0)

    def test_the_key_browser_is_not_the_disc(self):
        self.drive(IsoImage(TREE))
        self.open_disc()
        self.press(B)
        packets = len(self.sim.drive.packets)
        menu_goto(self.press, self.lines, "FICHIERS DE LA CLE USB")     # M124: from the disc's section.
        self.assertIn("> FICHIERS DE LA CLE USB", self.lines())
        self.press(A)
        self.assertEqual(self.lines()[0], "FICHIERS DE LA CLE USB")
        self.assertEqual(self.lib.xo_disk_on_disc(), 0)
        self.assertEqual(len(self.sim.drive.packets), packets)      # The drive is left alone.


# ---- the driver alone, each rule of a run taken out (M98)

_built = 0


def build_dvd(change=None):
    global _built
    text = (ROOT / "kernel/dvd.c").read_text(encoding="utf-8")
    if change:
        assert text.count(change[0]) == 1, change[0]
        text = text.replace(*change)
    _built += 1
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    name = "dvd%d" % _built
    source, shim = out / (name + ".c"), out / "dvd_shim.c"
    source.write_text(text, encoding="utf-8", newline="\n")
    shim.write_text(SHIM, encoding="utf-8", newline="\n")
    objects = []
    for c in (source, shim):
        obj = out / (c.stem + ".obj")
        result = subprocess.run([find_zig(), "clang", "--target=x86_64-pc-windows-msvc", "-ffreestanding",
                                 "-fno-builtin", "-fno-stack-protector", "-nostdinc", "-std=c11", "-O2", "-Wall",
                                 "-Wextra", "-Wshadow", "-Werror", "-I", str(ROOT / "include"), "-c", str(c),
                                 "-o", str(obj)], capture_output=True, text=True)
        assert not result.returncode, result.stderr[-3000:]
        objects.append(str(obj))
    dll = out / (name + ".dll")
    exports = ("xo_shim_hooks", "xo_dvd_probe", "xo_dvd_read", "xo_dvd_read_many", "xo_dvd_set_speed",
               "xo_dvd_report", "xo_dvd_waits", "xo_dvd_on_idle", "xo_dvd_changes")
    result = subprocess.run([find_zig(), "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64",
                             "/out:" + str(dll), *("/export:" + e for e in exports), *objects],
                            capture_output=True, text=True)
    assert not result.returncode, result.stdout[-3000:] + result.stderr[-3000:]
    lib = ctypes.CDLL(str(dll))
    for e in exports[1:5]:
        getattr(lib, e).restype = ctypes.c_uint32
    lib.xo_dvd_waits.restype = None
    lib.xo_dvd_waits.argtypes = [ctypes.c_void_p]
    lib.xo_dvd_on_idle.restype = None
    lib.xo_dvd_on_idle.argtypes = [ctypes.c_void_p]
    lib.xo_dvd_changes.restype = ctypes.c_uint32
    lib.xo_dvd_read.argtypes = [ctypes.c_uint32, ctypes.c_void_p]
    lib.xo_dvd_read_many.argtypes = [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]
    lib.xo_dvd_report.restype = ctypes.POINTER(Report)
    return lib


class MiniDvdSim:
    """The drive's registers only, and a clock that moves when the driver waits."""

    def __init__(self, disc):
        self.time = 0
        self.drive = Drive(self, disc)
        R, W, D = (ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32),
                   ctypes.CFUNCTYPE(None, ctypes.c_uint32, ctypes.c_uint32), ctypes.CFUNCTYPE(None, ctypes.c_uint32))
        self.hooks = (R(self.read8), W(self.write8), R(self.read32), W(self.write32), D(self.delay))
        self.outside = []

    def mine(self, address):
        if not 0xea001200 <= address < 0xea001240:
            self.outside.append(address)
            return False
        return True

    def read8(self, address):
        return self.drive.read8(address & 0x3f) if self.mine(address) else 0xff

    def write8(self, address, value):
        if self.mine(address):
            self.drive.write8(address & 0x3f, value)

    def read32(self, address):
        return self.drive.read32() if self.mine(address) and address == 0xea001200 else 0xffffffff

    def write32(self, address, value):
        if self.mine(address) and address == 0xea001200:
            self.drive.write32(value)

    def delay(self, ms):
        self.time += ms


def dvd_scenario(lib):
    """None when every rule of a run holds, else what is wrong."""
    image = IsoImage({"GROS.BIN": BIG})
    sim = MiniDvdSim(image)
    drive = sim.drive
    lib.xo_shim_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in sim.hooks))
    out = ctypes.create_string_buffer(17 * SECTOR)
    if lib.xo_dvd_probe() != DVD_OK:
        return "the drive not found"
    for count in (0, 17):
        if lib.xo_dvd_read_many(16, count, out) != REFUSED:
            return "a run of %d taken" % count
    if [p for p in drive.packets if p[0] == 0x28]:
        return "a READ sent for a refused run"
    drive.pause_every, drive.busy_ms = 3, 4
    if lib.xo_dvd_read_many(20, 16, out) != DVD_OK or out.raw[:16 * SECTOR] != b"".join(image.sectors[20:36]):
        return "a run not read whole, in order"
    if drive.packets[-1] != bytes([0x28, 0, 0, 0, 0, 20, 0, 0, 16, 0, 0, 0]):
        return "not the READ libxenon sends: %s" % drive.packets[-1].hex()
    report = lib.xo_dvd_report().contents
    if (report.reads, report.commands) != (16, 1):
        return "not counted: %d sectors, %d commands" % (report.reads, report.commands)
    drive.pause_every, drive.fail_after = 1, 5                  # Busy a moment, then failed.
    start = sim.time
    if lib.xo_dvd_read_many(20, 16, out) != REFUSED or sim.time - start > 100:
        return "a failure between two sectors not seen at once"
    drive.pause_every, drive.fail_after = None, None
    drive.not_ready = 2
    if lib.xo_dvd_read_many(16, 4, out) != DVD_OK or out.raw[:4 * SECTOR] != b"".join(image.sectors[16:20]):
        return "a disc spinning up not waited for"
    drive.not_ready = 1000
    start = sim.time
    if lib.xo_dvd_read_many(16, 4, out) != NOT_READY or sim.time - start > 15000:
        return "a disc never ready not given up in time"
    drive.not_ready = 0
    # M99: the highest read speed, the end of the command waited for, a refusal seen.
    drive.busy_ms = 3
    if lib.xo_dvd_set_speed() != DVD_OK or drive.speeds != [SPEED]:
        return "not the speed command, or not taken"
    drive.no_speed = True
    if lib.xo_dvd_set_speed() != REFUSED or lib.xo_dvd_report().contents.speed_sense != 0x052000:
        return "a refused speed not seen"
    drive.no_speed, drive.busy_ms = False, 0
    counts = (ctypes.c_uint32 * 3)()
    lib.xo_dvd_waits(counts)
    before = list(counts)
    drive.sector_ms, drive.fast_sector_ms = 3, 3
    if lib.xo_dvd_read_many(16, 4, out) != DVD_OK:
        return "not read at its pace"
    lib.xo_dvd_waits(counts)
    if counts[0] - before[0] < 5 or counts[2] - before[2] < 4 * 3 or counts[1] - before[1] < counts[2] - before[2]:
        return "the waits not counted: %r" % [counts[i] - before[i] for i in range(3)]
    drive.sector_ms = 0
    # M100: the kernel's turn while it waits, B obeyed, a changed disc counted.
    calls = []
    hook = IDLE_HOOK(lambda: calls.append(1) or (1 if stop_at[0] and len(calls) >= stop_at[0] else 0))
    stop_at = [0]
    lib.xo_dvd_on_idle(ctypes.cast(hook, ctypes.c_void_p))
    drive.not_ready = 4
    if lib.xo_dvd_read_many(16, 2, out) != DVD_OK or len(calls) < 4 * 500 // 20:
        return "the kernel not given its turn while the disc spins up: %d" % len(calls)
    calls.clear()
    drive.sector_ms = drive.fast_sector_ms = 100
    if lib.xo_dvd_read_many(16, 2, out) != DVD_OK or len(calls) < 8:
        return "the kernel not given its turn in a long wait: %d" % len(calls)
    calls.clear()
    stop_at[0] = 3
    drive.sector_ms = drive.fast_sector_ms = 0
    drive.not_ready = 1000
    start = sim.time
    if lib.xo_dvd_read_many(16, 2, out) != STOPPED or sim.time - start > 1000:
        return "B not obeyed while the disc spins up"
    calls.clear()
    drive.not_ready = 0
    drive.sector_ms = drive.fast_sector_ms = 500
    if lib.xo_dvd_read_many(16, 2, out) != STOPPED:
        return "B not obeyed in a long wait"
    stop_at[0] = 0
    drive.sector_ms = drive.fast_sector_ms = 0
    changes = lib.xo_dvd_changes()
    drive.attention = True
    if lib.xo_dvd_read(16, out) != DVD_OK or lib.xo_dvd_changes() != changes + 1:
        return "a changed disc not counted"
    lib.xo_dvd_on_idle(None)
    drive.stuck = True
    start = sim.time
    if lib.xo_dvd_read_many(16, 4, out) != TIMEOUT or sim.time - start > 3000:
        return "a stuck drive not given up in time"
    if sim.outside or drive.other_commands or any(p[0] not in (0x03, 0x12, 0x28, 0xbb) for p in drive.packets):
        return "something else than the drive's registers, or another packet"
    return None


DVD_FAULTS = [
    ("more than 16 sectors", "    if (!out || !count || count > XO_DVD_RUN) return last.outcome = XO_DVD_REFUSED;",
     "    if (!out || !count) return last.outcome = XO_DVD_REFUSED;"),
    ("an empty run sent", "    if (!out || !count || count > XO_DVD_RUN) return last.outcome = XO_DVD_REFUSED;",
     "    if (!out || count > XO_DVD_RUN) return last.outcome = XO_DVD_REFUSED;"),
    ("a failure between two sectors not looked at",
     "    if (xo_mmio_read8(STATUS) & FAILED) {                     /* Failed between two sectors. */",
     "    if ((xo_mmio_read8(STATUS) & FAILED) && 0) {"),
    ("each sector not waited for",
     "static u32 take(u8 *out, u32 limit_ms) {\n    if (wait(BUSY, 0, limit_ms)) return failed();",
     "static u32 take(u8 *out, u32 limit_ms) {\n    (void)limit_ms;"),
    ("the data not waited for", "    if (wait(BUSY | REQUEST, REQUEST, limit_ms)) return failed();\n"
     "    for (u32 i = 0; i < XO_DVD_SECTOR_BYTES; i += 4u) {", "    for (u32 i = 0; i < XO_DVD_SECTOR_BYTES; i += 4u) {"),
    ("the count not sent", "                      0, (u8)(count >> 8), (u8)count, 0, 0, 0};",
     "                      0, 0, 1, 0, 0, 0};"),
    ("a run not counted", "        if (!code) {\n            last.reads += count;", "        if (!code) {\n            last.reads += 1u;"),
    ("not asked again while the disc spins up",
     "        if (!((key == 2u && reason == 0x04u) || key == 6u)) return last.outcome = XO_DVD_REFUSED;\n"
     "        last.retries++;\n        if (rest(500)) return last.outcome = XO_DVD_STOPPED;\n    }\n"
     "    return last.outcome = XO_DVD_NOT_READY;\n}\n\n/* The read speed",
     "        if (key != 6u) return last.outcome = XO_DVD_REFUSED;\n"
     "        last.retries++;\n        if (rest(500)) return last.outcome = XO_DVD_STOPPED;\n    }\n"
     "    return last.outcome = XO_DVD_NOT_READY;\n}\n\n/* The read speed"),
    # The read speed (M99).
    ("another speed asked", "    static const u8 command[12] = {0xbb, 0, 0xff, 0xff, 0xff, 0xff, 0, 0, 0, 0, 0, 0};",
     "    static const u8 command[12] = {0xbb, 0, 0xff, 0xff, 0, 0, 0, 0, 0, 0, 0, 0};"),
    ("the speed's end not waited for",
     "    if (!code && wait(BUSY | READY | REQUEST, READY, 5000)) code = failed();\n", ""),
    ("the speed's refusal not looked at",
     "    if (!code && (xo_mmio_read8(STATUS) & FAILED)) {\n        last.error = xo_mmio_read8(ERROR);\n"
     "        code = XO_DVD_REFUSED;\n    }\n    last.speed_sense",
     "    if (!code && (xo_mmio_read8(STATUS) & FAILED) && 0) {\n        last.error = xo_mmio_read8(ERROR);\n"
     "        code = XO_DVD_REFUSED;\n    }\n    last.speed_sense"),
    ("the pauses not counted", "        xo_delay_ms(1);\n        ++pauses;\n", "        xo_delay_ms(1);\n"),
    # The kernel lives while it waits (M100).
    ("no turn while the disc spins up", "        xo_delay_ms(20);\n        if (idle && idle()) {",
     "        xo_delay_ms(20);\n        if (0) {"),
    ("B not obeyed while the disc spins up", "        xo_delay_ms(20);\n        if (idle && idle()) {",
     "        xo_delay_ms(20);\n        if (idle && idle() && 0) {"),
    ("no turn in a long wait", "        if (idle && ms % 20u == 19u && idle()) halted = 1;",
     "        if (0) halted = 1;"),
    ("B not obeyed after a long wait",
     "            return last.outcome = halted ? XO_DVD_STOPPED : XO_DVD_OK;\n        }\n"
     "        if (code == XO_DVD_TIMEOUT || code == XO_DVD_STOPPED) return last.outcome = code;\n"
     "        last.sense = sense();\n        u32 key = last.sense >> 16, reason = (last.sense >> 8) & 0xffu;\n"
     "        if (key == 6u) ++changes;\n",
     "            return last.outcome = XO_DVD_OK;\n        }\n"
     "        if (code == XO_DVD_TIMEOUT || code == XO_DVD_STOPPED) return last.outcome = code;\n"
     "        last.sense = sense();\n        u32 key = last.sense >> 16, reason = (last.sense >> 8) & 0xffu;\n"
     "        if (key == 6u) ++changes;\n"),
    ("a changed disc not counted", "        if (key == 6u) ++changes;                   /* The disc changed (M100). */\n", ""),
]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class DriveFaultTests(unittest.TestCase):
    def test_a_run_holds_every_rule(self):
        self.assertIsNone(dvd_scenario(build_dvd()))

    def test_each_rule_taken_out_is_noticed(self):
        for name, *change in DVD_FAULTS:
            self.assertIsNotNone(dvd_scenario(build_dvd(change)), name)


class FormTests(unittest.TestCase):
    def test_the_measure_reads_only_and_names_nothing(self):
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        body = main[main.index("static void disc_measure(void) {"):]
        body = body[:body.index("\n}\n")]
        for wrong in ("file->name", "xo_netlog_line(name", "put(line, n, name"):
            self.assertNotIn(wrong, body)
        self.assertEqual(main.count("disc_measure();"), 1)
        disk = (ROOT / "kernel/disk.c").read_text(encoding="utf-8")
        measure = disk[disk.index("u32 xo_disk_measure("):]
        measure = measure[:measure.index("\n}\n")]
        for wrong in ("xo_hdd_", "xo_fatxw_", "xo_usb_storage_write", "xo_disk_write", "gate"):
            self.assertNotIn(wrong, measure)
        self.assertIn("if (source != XO_DISK_DISC ||", measure)

    def test_the_menu_takes_no_button_while_the_kernel_works(self):
        # M100: in the drive's waits, during a copy or a measure, the pad goes to the operation only.
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        step = main[main.index("static void step(void) {"):]
        step = step[:step.index("\n}\n")]
        self.assertEqual(step.count("xo_menu_input("), 3)
        self.assertEqual(step.count("!loop.app_running && !loop.working"), 3)
        for name in ("static void hdd_copy(void) {", "static void disc_measure(void) {"):
            body = main[main.index(name):]
            body = body[:body.index("\n}\n")]
            self.assertEqual((body.count("loop.working++;"), body.count("loop.working--;")), (1, 1), name)
        idle = main[main.index("static u32 disc_idle(void) {"):]
        idle = idle[:idle.index("\n}\n")]
        for line in ("if (idle_inside || loop.app_running || programs_open()) return 0;", "loop.working++;",
                     "loop.working--;", "return (pressed & XO_PAD_B) != 0;"):
            self.assertIn(line, idle)
        # At power-on, and given back by the drive's interrupt trial (M128), which takes it away meanwhile.
        self.assertEqual(main.count("xo_dvd_on_idle(disc_idle);"), 2)
        self.assertEqual(main.count("xo_dvd_on_idle(0);"), 1)
        run = main[main.index("static void disc_trial_run(void) {"):]
        run = run[:run.index("\n}\n")]
        self.assertLess(run.index("xo_dvd_on_idle(0);"), run.index("xo_dvd_on_idle(disc_idle);"))
        self.assertIn("        if (event.kind == XO_SMC_TRAY) {\n            xo_disk_tray(loop.uptime_ms);", main)
        self.assertNotIn("xo_disk_tray_code", main)                    # V1.9.0: the tray's button is gone.
        self.assertEqual(main.count("xo_files_watch(loop.uptime_ms)"), 1)

    def test_the_speed_only_from_the_measure(self):
        # M99: the user's decision; one caller each, the packet as announced.
        text = {p.name: p.read_text(encoding="utf-8") for p in (ROOT / "kernel").glob("*.c")}
        self.assertEqual({n: t.count("xo_dvd_set_speed(") for n, t in text.items() if "xo_dvd_set_speed(" in t},
                         {"dvd.c": 1, "disk.c": 1})
        self.assertEqual({n: t.count("xo_disk_disc_speed(") for n, t in text.items() if "xo_disk_disc_speed(" in t},
                         {"disk.c": 1, "main.c": 1})
        main = text["main.c"]
        body = main[main.index("static void disc_measure(void) {"):]
        self.assertIn("            m.speed = xo_disk_disc_speed();", body[:body.index("\n}\n")])
        dvd = text["dvd.c"]
        self.assertIn("    static const u8 command[12] = {0xbb, 0, 0xff, 0xff, 0xff, 0xff, 0, 0, 0, 0, 0, 0};", dvd)
        self.assertEqual(sorted(set(re.findall(r"command\[12\] = \{0x([0-9a-f]{2})", dvd))),
                         ["03", "12", "28", "43", "bb", "be"])
        disk = text["disk.c"]
        speed = disk[disk.index("u32 xo_disk_disc_speed(void) {"):]
        self.assertIn("if (source != XO_DISK_DISC || !xo_disk_current(&problem) || audio) return XO_DVD_REFUSED;",
                      speed[:speed.index("\n}\n")])


if __name__ == "__main__":
    unittest.main()

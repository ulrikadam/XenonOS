"""V1.23.5 (the review of the kernel, the user's "les 2 d'un coup": the hard disk and the easy weight).

The hard disk's files (kernel/fatx.c): on the console a film read from the hard disk took 6 to 11 ms a
picture, 27 000 commands a minute: one sector a command, and the file's chain walked again from its first
cluster at each read. Now whole sectors go by runs (32 at most, one command, straight where they go) and
the place the last read stopped at is kept. Against the partition of tests/hdd_sim.py: the same bytes,
far fewer commands.

The weight: the text helpers of kernel/main.c are no longer copied into their 700 callers."""
import ctypes
import os
from pathlib import Path
import random
import unittest

from hdd_sim import SECTOR, FatxImage
from native_video import FatEntry, load_renderer
import test_hdd

ROOT = Path(__file__).resolve().parents[1]
RUN_HOOK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p)
OK = 0
FILM = bytes((i * 7 + i // 513 + (i >> 11)) & 255 for i in range(37 * 16384 + 1234))
TREE = {"Film.bin": FILM, "Autre.bin": test_hdd.LONG, "Petit.txt": test_hdd.TEXT}


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class HardDiskFileTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()
        cls.lib.xo_fatx_runs.argtypes = [ctypes.c_void_p]

    def mount(self, image, runs=True, first=1000):
        self.image, self.singles, self.runs, self.sectors_by_runs = image, [], [], 0

        def read(sector, out):
            data = image.read(sector - first) if sector >= first else None
            if data is None: return 1
            self.singles.append(sector - first)
            ctypes.memmove(out, data, SECTOR)
            return 0

        def many(sector, count, out):
            # As the driver: 32 sectors at most, the whole run inside the partition.
            if not 1 <= count <= 32 or sector < first or sector - first + count > image.sectors:
                self.fail("a run of %d sectors at %d" % (count, sector - first))
            self.runs.append((sector - first, count))
            self.sectors_by_runs += count
            for i in range(count):
                ctypes.memmove(out + i * SECTOR, image.read(sector - first + i), SECTOR)
            return 0
        self.hook, self.many_hook = test_hdd.SECTOR_HOOK(read), RUN_HOOK(many)
        test_hdd.KEPT.append((self.hook, self.many_hook))          # Never freed: the kernel keeps them until the next mount.
        self.fs = ctypes.create_string_buffer(self.lib.xo_test_fat_bytes())
        self.assertEqual(self.lib.xo_fatx_mount(self.fs, ctypes.cast(self.hook, ctypes.c_void_p), first, image.sectors), OK)
        if runs: self.lib.xo_fatx_runs(ctypes.cast(self.many_hook, ctypes.c_void_p))

    def find(self, name):
        entries = (FatEntry * 16)()
        count, more = ctypes.c_uint32(), ctypes.c_uint32()
        self.assertEqual(self.lib.xo_fat_list(self.fs, 0, 0, entries, 16, ctypes.byref(count), ctypes.byref(more)), OK)
        return next((e.size, e.cluster) for e in entries[:count.value] if e.name == name.encode())

    def content(self, entry, offset, length):
        buffer = ctypes.create_string_buffer(length + 2)
        buffer[length:length + 2] = b"\xa5\xa5"
        done = ctypes.c_uint32()
        code = self.lib.xo_fat_read(self.fs, entry[1], entry[0], offset, buffer, length, ctypes.byref(done))
        self.assertEqual(buffer.raw[length:], b"\xa5\xa5")              # Never past the room given.
        return code, buffer.raw[:done.value]

    def test_the_same_bytes_by_runs(self):
        rng = random.Random(1235)
        for options in ({}, {"scatter": True}, {"sectors": 0x10000, "per_cluster": 8}):
            for runs in (True, False):
                with self.subTest(options=options, runs=runs):
                    self.mount(FatxImage(TREE, **options), runs)
                    film, other = self.find("Film.bin"), self.find("Autre.bin")
                    cluster = self.image.per_cluster * SECTOR
                    places = [(0, len(FILM)), (0, 1), (511, 2), (512, 512), (cluster - 1, 2), (cluster, cluster),
                              (5, 3 * cluster), (len(FILM) - 3, 3), (len(FILM) - 3, 50), (len(FILM), 10)]
                    places += [(rng.randrange(len(FILM)), rng.randrange(1, 70000)) for _ in range(60)]
                    for offset, length in places:
                        self.assertEqual(self.content(film, offset, length), (OK, FILM[offset:offset + length]),
                                         (offset, length))
                        if rng.randrange(3) == 0:               # Another file in between: nothing kept is taken for it.
                            at = rng.randrange(len(test_hdd.LONG))
                            self.assertEqual(self.content(other, at, 3000), (OK, test_hdd.LONG[at:at + 3000]))
                    self.assertEqual(bool(self.runs), runs)

    def test_a_film_read_as_the_player_reads_it(self):
        """64 KiB at a time from start to end: a command a cluster, and the chain never walked again."""
        counts = {}
        for runs in (False, True):
            self.mount(FatxImage(TREE), runs)
            film = self.find("Film.bin")
            self.singles.clear()
            got = b""
            for offset in range(0, len(FILM), 65536):
                code, data = self.content(film, offset, min(65536, len(FILM) - offset))
                self.assertEqual(code, OK)
                got += data
            self.assertEqual(got, FILM)
            counts[runs] = len(self.singles) + len(self.runs)
        sectors, clusters = (len(FILM) + SECTOR - 1) // SECTOR, (len(FILM) + 16383) // 16384
        self.assertGreaterEqual(counts[False], sectors)                 # One sector a command, as before.
        self.assertLessEqual(counts[True], clusters + 16)               # A run a cluster, and a few of the table.
        self.assertTrue(all(count <= 32 for _, count in self.runs))

    def test_the_chain_is_not_walked_again(self):
        # Small clusters scattered over a wide table: a chain's entries lie in many sectors of the table.
        self.mount(FatxImage(TREE, scatter=True, sectors=0x90000, per_cluster=8))
        film, far = self.find("Film.bin"), 140 * 4096
        self.singles.clear()
        self.content(film, far, 100)                                    # Far in: its chain walked once.
        walked = len([s for s in self.singles if s < self.image.first_data])
        self.assertGreater(walked, 1)
        self.singles.clear()
        self.runs.clear()
        for step in range(1, 5):
            self.assertEqual(self.content(film, far + step * 100, 100)[1], FILM[far + step * 100:far + step * 100 + 100])
        table = [s for s in self.singles if s < self.image.first_data]
        self.assertEqual(table, [])                                     # No sector of the table read again.
        # Back to the start, then forward: right too (what is kept is past what is asked: from the first cluster).
        self.assertEqual(self.content(film, 0, 5000), (OK, FILM[:5000]))
        self.assertEqual(self.content(film, 80 * 4096 + 7, 40000), (OK, FILM[80 * 4096 + 7:80 * 4096 + 40007]))

    def test_forgotten_when_the_disk_is_written_and_at_each_mount(self):
        self.mount(FatxImage(TREE, scatter=True, sectors=0x90000, per_cluster=8))
        film, far = self.find("Film.bin"), 140 * 4096
        self.content(film, far, 100)
        self.lib.xo_fatx_forget()
        self.singles.clear()
        self.assertEqual(self.content(film, far + 100, 100)[1], FILM[far + 100:far + 200])
        self.assertGreater(len([s for s in self.singles if s < self.image.first_data]), 1)   # The chain walked again.
        disk = (ROOT / "kernel/disk.c").read_text(encoding="utf-8")
        for writer in ("static u32 hard_write(u32 sector, const u8 *data) {\n    xo_fatx_forget();",
                       "static u32 hard_write_many(u32 sector, u32 count, const u8 *data) {\n    xo_fatx_forget();"):
            self.assertEqual(disk.count(writer), 1, writer)
        self.assertEqual(disk.count("xo_hdd_write("), 1)                # No other way to the disk.
        self.assertEqual(disk.count("xo_hdd_write_many("), 1)
        self.assertIn("if (!format) xo_fatx_runs(hard_read_many);", disk)
        fatx = (ROOT / "kernel/fatx.c").read_text(encoding="utf-8")
        self.assertIn("x.many = 0;", fatx)                              # Said again after each mount.
        self.assertIn("if (number >= x.sectors || run > x.sectors - number) return XO_FAT_READ_ERROR;", fatx)


class WeightTests(unittest.TestCase):
    def test_the_text_helpers_are_not_copied_into_their_callers(self):
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        nl = chr(10)
        for defined in ("static u32 put_in(char *out, u32 room, u32 n, const char *text) {",
                        "static u32 put_hex_in(char *out, u32 room, u32 n, u32 value, u32 digits) {",
                        "static u32 put_dec_in(char *out, u32 room, u32 n, u32 value) {",
                        "static void log_number_in(char *out, u32 room, const char *label, u32 value, const char *tail) {",
                        "static u32 relay(u32 call, u32 a, u32 b, u32 c, u32 d, u32 e, u32 f) {"):
            self.assertEqual(main.count("ONE_COPY" + nl + defined), 1, defined)     # On the line before it.
        self.assertEqual(main.count("#define ONE_COPY __attribute__((noinline))"), 1)

    def test_one_table_of_the_tiles(self):
        """A point's place in its tile does not depend on the image: one table serves every canvas."""
        lib = load_renderer()
        lib.xo_video_offset.restype = ctypes.c_uint32
        lib.xo_video_offset.argtypes = [ctypes.c_uint32] * 3
        tables = {pitch: [lib.xo_video_offset(x, y, pitch) & 1023 for y in range(32) for x in range(32)]
                  for pitch in (32, 640, 1280, 1920)}
        self.assertEqual(len({tuple(t) for t in tables.values()}), 1)
        self.assertEqual(sorted(tables[1280]), list(range(1024)))       # Each word of the tile once.
        header = (ROOT / "include/paint.h").read_text(encoding="utf-8")
        self.assertIn("const unsigned short *place;", header)
        self.assertNotIn("unsigned short place[1024];", header)
        paint = (ROOT / "kernel/paint.c").read_text(encoding="utf-8")
        self.assertIn("band->place = whole->place;", paint)
        self.assertIn("if (!tile_place_made) {", paint)

    def test_each_drawing_of_a_sign_is_kept_once(self):
        """The fonts: signs drawn alike share one drawing (slot_*), and every sign still has its own advance."""
        import re
        assets = (ROOT / "kernel/ui_assets.c").read_text(encoding="utf-8")
        for name in ("small", "body", "title"):
            slot = re.search(r"const u8 slot_%s\[(\d+)\] = \{(.*?)\};" % name, assets, re.S)
            self.assertEqual(int(slot.group(1)), 191)
            slots = [int(v, 0) for v in re.findall(r"0x[0-9a-fA-F]+|[0-9]+", slot.group(2))]
            drawings = max(slots) + 1
            self.assertEqual(sorted(set(slots)), list(range(drawings)))    # No drawing nobody points at.
            self.assertLess(drawings, 170)                              # 191 signs, some 155 drawings.
            self.assertEqual(slots[0], slots[160 - 32 - 33])            # The space and the unbreakable one.
            # V1.23.6: each drawing cut down to its ink: a box and a place for each, the rows of every box,
            # one after the other, and nothing else.
            numbers = lambda kind, what: [int(v, 0) for v in re.findall(
                "0x[0-9a-fA-F]+|[0-9]+", re.search(r"const %s %s_%s\[[0-9]+\] = \{(.*?)\};" % (kind, what, name),
                                                   assets, re.S).group(1))]
            box, offset, ink = numbers("u8", "box"), numbers("u32", "offset"), numbers("u8", "glyphs")
            width, height = [int(v) for v in re.search(r"xo_font_%s = \{([0-9]+)u, ([0-9]+)u," % name, assets).groups()]
            self.assertEqual((len(box), len(offset)), (drawings * 4, drawings))
            at = 0
            for d in range(drawings):
                left, top, w, h = box[d * 4:d * 4 + 4]
                self.assertEqual(offset[d], at)
                self.assertTrue(left + w <= width and top + h <= height and (w == 0) == (h == 0))
                at += (w + 1) // 2 * h
            self.assertEqual(at, len(ink))
            self.assertEqual(box[slots[0] * 4:slots[0] * 4 + 4], [0, 0, 0, 0])      # The space: no ink.
        paint = (ROOT / "kernel/paint.c").read_text(encoding="utf-8")
        self.assertIn("f->glyphs + f->offset[drawing]", paint)
        self.assertNotIn("glyph_bytes", paint)

    def test_the_reserve(self):
        """What the built kernel leaves of its window: above 1 060 KiB (874 before V1.23.5)."""
        import json
        import subprocess
        import sys
        elf = ROOT / "build/xenon.elf"
        if not elf.is_file(): self.skipTest("the kernel is not built")
        out = subprocess.run([sys.executable, str(ROOT / "scripts/verify_elf.py"), str(elf)], capture_output=True, text=True)
        report = json.loads(out.stdout)
        symbols = report.get("symbols", report)
        reserve = symbols["__image_end"] - symbols["__smp_stacks_end"]
        self.assertGreater(reserve, 512 * 1024)        # V1.42.0: the kernel's own stack, from 16 KiB to 64 (1 200 before);
        # V1.49.0: the chip for programs, about 11 KiB of code (1 150 before); V1.51.0: the other languages, about
        # 6 KiB, the code's last page crossed (1 140 before; said to the user). After V1.51.1, the user's "Oui, à
        # 512 Ko" (11 December 2026): an alarm, not a wall (kernel.ld stops the build under 64 KiB left); each
        # version says its growth in docs/VALIDATION.md (1 130 before).


if __name__ == "__main__":
    unittest.main()

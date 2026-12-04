"""Execute the real FAT32 reader on Windows x64 against volumes built by
tests/fat_image.py (an independent implementation of the format).
"""
import ctypes
import os
import struct
import unittest
from fat_image import FatImage
from native_video import FatEntry, SECTOR_HOOK, load_renderer

OK, READ_ERROR, NO_PARTITION, NOT_FAT32, BAD_GEOMETRY, BAD_CHAIN = range(6)
TEXT = b"Bonjour depuis la cle USB.\r\nDeuxieme ligne.\r\n"
BIG = bytes((i * 7 + i // 251) & 255 for i in range(20000))
TREE = {
    "XENON.ELF": BIG,
    "LISEZMOI.TXT": TEXT,
    "Un nom de fichier assez long.txt": b"long",
    "VIDE.BIN": b"",
    "EFFACE.TXT": None,
    "Content": {"0000000000000000": {"DONNEES.BIN": b"abc"}, "NOTES.TXT": b"notes"},
    "DOSSIER": {},
}


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class FatTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def mount(self, image, expect=OK, fail_at=None):
        def read(lba, out):
            if fail_at is not None and lba >= fail_at: return 1
            ctypes.memmove(out, image.read(lba), 512)
            return 0
        self.hook = SECTOR_HOOK(read)               # Kept alive for later calls.
        self.fs = ctypes.create_string_buffer(self.lib.xo_test_fat_bytes())
        self.image = image
        code = self.lib.xo_fat_mount(self.fs, ctypes.cast(self.hook, ctypes.c_void_p))
        self.assertEqual(code, expect)

    def listing(self, directory=0, skip=0, limit=64):
        entries = (FatEntry * max(limit, 1))()
        count, more = ctypes.c_uint32(), ctypes.c_uint32()
        code = self.lib.xo_fat_list(self.fs, directory, skip, entries, limit,
                                    ctypes.byref(count), ctypes.byref(more))
        return code, [(e.name.decode("ascii"), e.directory, e.size, e.cluster)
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
        if getattr(self, "image", None):
            self.assertTrue(all(lba < self.image.blocks for lba in self.image.reads))

    def test_root_listing(self):
        self.mount(FatImage(TREE))
        code, entries, more = self.listing()
        self.assertEqual((code, more), (OK, 0))
        self.assertEqual([(n, d, s) for n, d, s, _ in entries],
                         [("XENON.ELF", 0, 20000), ("LISEZMOI.TXT", 0, len(TEXT)),
                          ("Un nom de fichier assez long.txt", 0, 4), ("VIDE.BIN", 0, 0),
                          ("Content", 1, 0), ("DOSSIER", 1, 0)])

    def test_subfolders_hide_dot_entries(self):
        self.mount(FatImage(TREE))
        content = self.find("Content")
        code, entries, _ = self.listing(content[3])
        self.assertEqual([(n, d) for n, d, _, _ in entries], [("0000000000000000", 1), ("NOTES.TXT", 0)])
        code, inner, _ = self.listing(entries[0][3])
        self.assertEqual([(n, s) for n, _, s, _ in inner], [("DONNEES.BIN", 3)])
        self.assertEqual(self.listing(self.find("DOSSIER")[3])[1], [])

    def test_file_contents_in_every_layout(self):
        for options in ({}, {"sectors_per_cluster": 8}, {"fragmented": True},
                        {"sectors_per_cluster": 4, "fragmented": True, "partition_start": 2048},
                        {"partition_start": 63, "reserved": 5}):
            with self.subTest(options=options):
                self.mount(FatImage(TREE, **options))
                big = self.find("XENON.ELF")
                self.assertEqual(self.content(big), (OK, BIG))
                for offset, length in ((0, 1), (511, 2), (512, 512), (4095, 4098), (19999, 1),
                                       (19990, 100), (20000, 10), (30000, 10), (7, 0)):
                    self.assertEqual(self.content(big, offset, length), (OK, BIG[offset:offset + length]))
                self.assertEqual(self.content(self.find("LISEZMOI.TXT")), (OK, TEXT))
                self.assertEqual(self.content(self.find("VIDE.BIN"), 0, 16), (OK, b""))
                deep = self.listing(self.listing(self.find("Content")[3])[1][0][3])[1][0]
                self.assertEqual(self.content(deep), (OK, b"abc"))

    def test_large_folder_paging(self):
        tree = {"Fichier numero %03d avec un nom long.dat" % i: bytes([i & 255]) * (i + 1)
                for i in range(300)}
        self.mount(FatImage(tree, sectors_per_cluster=2, fragmented=True))
        code, everything, more = self.listing(limit=400)
        self.assertEqual((code, more, len(everything)), (OK, 0, 300))
        self.assertEqual([e[0] for e in everything], list(tree))
        collected, skip = [], 0
        while True:
            code, page, more = self.listing(skip=skip, limit=14)
            self.assertEqual(code, OK)
            collected += page
            skip += len(page)
            if not more: break
            self.assertEqual(len(page), 14)
        self.assertEqual(collected, everything)
        self.assertEqual(self.listing(skip=300, limit=14), (OK, [], 0))
        self.assertEqual(self.listing(limit=0), (OK, [], 1))
        self.assertEqual(self.content(everything[299]), (OK, bytes([299 & 255]) * 300))

    def test_long_names_are_checked_and_sanitised(self):
        image = FatImage({"Été à la plage.txt": b"x", "Un nom tres long " + "z" * 80 + ".txt": b"y",
                          "Second long name.txt": b"z"})
        self.mount(image)
        names = [e[0] for e in self.listing()[1]]
        self.assertEqual(names[0], "?t? ? la plage.txt")                 # Not ASCII: question marks.
        self.assertEqual(len(names[1]), 63)                               # Truncated, terminated.
        self.assertTrue(names[1].startswith("Un nom tres long zzzz"))
        # A long name whose checksum does not match its short entry is ignored.
        lba = image.cluster_lba(image.root)
        sector = bytearray(image.sectors[lba])
        self.assertEqual(sector[32 + 11], 0x0f)
        sector[32 + 13] ^= 0xff
        image.sectors[lba] = bytes(sector)
        self.mount(image)
        self.assertRegex(self.listing()[1][0][0], r"^T~1\.TXT$|^[A-Z?]+~1\.TXT$")

    def test_volumes_that_are_refused(self):
        blank = FatImage(TREE)
        blank.sectors[0] = bytes(512)
        self.mount(blank, NO_PARTITION)
        self.assertEqual(self.listing()[0], READ_ERROR)                   # Not mounted: no access.

        def patched(offset, fmt, value, expect):
            image = FatImage(TREE)
            boot = bytearray(image.sectors[0])
            struct.pack_into(fmt, boot, offset, value)
            image.sectors[0] = bytes(boot)
            self.mount(image, expect)
        patched(17, "<H", 512, NOT_FAT32)            # Fixed root folder: FAT12/16.
        patched(22, "<H", 9, NOT_FAT32)              # 16-bit FAT size.
        patched(36, "<I", 0, NOT_FAT32)
        patched(11, "<H", 4096, NO_PARTITION)        # Not 512-byte sectors.
        patched(13, "<B", 3, NO_PARTITION)           # Cluster size not a power of two.
        patched(16, "<B", 0, NO_PARTITION)
        patched(44, "<I", 1, BAD_GEOMETRY)           # Root cluster out of range.
        patched(44, "<I", 5000, BAD_GEOMETRY)
        patched(32, "<I", 40, BAD_GEOMETRY)          # Smaller than its own tables.
        patched(32, "<I", 0xfffffff0, BAD_GEOMETRY)  # FAT too small for that many clusters.
        patched(510, "<H", 0, NO_PARTITION)
        exfat = FatImage(TREE)
        exfat.sectors[0] = b"\xeb\x76\x90EXFAT   " + bytes(499) + b"\x55\xaa"
        self.mount(exfat, NO_PARTITION)
        other = FatImage(TREE, partition_start=64)
        mbr = bytearray(other.sectors[0])
        mbr[446 + 4] = 0x07                          # NTFS/exFAT partition type.
        other.sectors[0] = bytes(mbr)
        self.mount(other, NO_PARTITION)

    def test_read_errors_are_reported(self):
        self.mount(FatImage(TREE), READ_ERROR, fail_at=0)
        self.mount(FatImage(TREE, partition_start=64), READ_ERROR, fail_at=64)
        image = FatImage(TREE)
        self.mount(image, OK, fail_at=image.data_lba)
        self.assertEqual(self.listing()[0], READ_ERROR)
        self.mount(image, OK, fail_at=image.data_lba + 1)
        big = self.find("XENON.ELF")
        self.assertEqual(self.content(big)[0], READ_ERROR)

    def test_damaged_chains_terminate(self):
        tree = {"F%03d.BIN" % i: b"x" for i in range(40)}
        for value in (None, 0, 1, 5000, 0x0ffffff7):
            with self.subTest(value=value):
                image = FatImage(tree)
                self.mount(image)
                self.assertEqual(len(self.listing()[1]), 40)
                # None: the root folder chain loops back on itself.
                image.set_fat(image.root, image.root if value is None else value)
                image.reads.clear()
                self.mount(image)
                # Looking past everything forces the whole chain to be followed.
                code, entries, _ = self.listing(skip=10 ** 6)
                self.assertEqual((code, entries), (BAD_CHAIN, []))
                self.assertLess(len(image.reads), 3 * image.clusters)      # Bounded work.
                if value is None:
                    # A looping folder still returns finite pages, never hangs.
                    self.assertEqual(len(self.listing(limit=14)[1]), 14)
        image = FatImage({"BIG.BIN": BIG})
        self.mount(image)
        big = self.find("BIG.BIN")
        image.set_fat(big[3] + 2, big[3])                                 # File chain loops.
        self.mount(image)
        image.reads.clear()
        code, data = self.content(big)                                    # Wrong data, but the
        self.assertEqual((code, len(data)), (OK, len(BIG)))               # size bounds the work.
        self.assertLess(len(image.reads), 100)
        image.set_fat(big[3] + 2, 0x0fffffff)                             # Chain ends too early.
        self.mount(image)
        self.assertEqual(self.content(big)[0], BAD_CHAIN)
        self.assertEqual(self.content(big, 0, 1536), (OK, BIG[:1536]))     # Before the damage.
        self.assertEqual(self.content((big[0], 0, 100, 1))[0], BAD_CHAIN)  # Bad first cluster.
        self.assertEqual(self.listing(directory=1)[0], BAD_CHAIN)
        self.assertEqual(self.listing(directory=999999)[0], BAD_CHAIN)

    # ---- several sectors with one request
    def fast(self, limit=16, fail_at=None):
        """Gives the mounted volume a run reader; `runs` records (lba, count)."""
        self.runs = []

        def run(lba, count, out):
            self.runs.append((lba, count))
            if not 1 <= count <= limit or (fail_at is not None and lba + count > fail_at):
                return 1
            ctypes.memmove(out, b"".join(self.image.read(lba + i) for i in range(count)), 512 * count)
            del self.image.reads[-count:]                           # `reads` keeps the single sectors only.
            return 0
        self.run_hook = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p)(run)
        self.lib.xo_fat_fast(self.fs, ctypes.cast(self.run_hook, ctypes.c_void_p))

    def test_runs_give_the_same_bytes_in_every_layout(self):
        import random
        rng = random.Random(3)
        data = bytes(rng.randrange(256) for _ in range(70000))
        for per_cluster in (1, 2, 8, 64):
            for fragmented in (False, True):
                self.mount(FatImage({"GROS.BIN": data, "PETIT.TXT": b"abc"}, sectors_per_cluster=per_cluster,
                                    fragmented=fragmented))
                self.fast()
                entry = self.find("GROS.BIN")
                self.assertEqual(self.content(entry), (OK, data))
                self.assertTrue(all(1 <= count <= 16 for _, count in self.runs))
                for _ in range(60):
                    offset = rng.randrange(0, 70000)
                    length = rng.choice((1, 100, 511, 512, 513, 4096, 8192, 8193, 20000, 70000))
                    self.assertEqual(self.content(entry, offset, length),
                                     (OK, data[offset:offset + length]), (per_cluster, fragmented, offset, length))
                self.assertEqual(self.content(self.find("PETIT.TXT")), (OK, b"abc"))

    def test_a_file_in_one_piece_is_read_sixteen_sectors_at_a_time(self):
        data = bytes(range(256)) * 400                              # 102 400 bytes: 200 sectors.
        self.mount(FatImage({"GROS.BIN": data}, sectors_per_cluster=4))
        self.fast()
        entry = self.find("GROS.BIN")
        before = len(self.image.reads)
        self.assertEqual(self.content(entry), (OK, data))
        self.assertEqual([count for _, count in self.runs], [16] * 12 + [8])
        self.assertEqual([lba for lba, _ in self.runs], [self.runs[0][0] + 16 * i for i in range(13)])
        self.assertLess(len(self.image.reads) - before, 4)          # Only the table of clusters, sector by sector.

    def test_a_file_in_pieces_is_read_piece_by_piece(self):
        data = bytes(range(256)) * 64                               # 32 sectors, every other cluster.
        self.mount(FatImage({"GROS.BIN": data}, sectors_per_cluster=4, fragmented=True))
        self.fast()
        self.assertEqual(self.content(self.find("GROS.BIN")), (OK, data))
        self.assertEqual([count for _, count in self.runs], [4] * 8)

    def test_reading_on_does_not_walk_the_chain_again(self):
        data = bytes(200 * 512)
        image = FatImage({"GROS.BIN": data}, sectors_per_cluster=1, fragmented=True)
        self.mount(image)
        entry = self.find("GROS.BIN")
        self.content(entry, 0, 512)
        # The table of clusters holds 128 entries a sector: a walk from the
        # start for each piece would read its sectors again and again.
        before = len(image.reads)
        for offset in range(512, 200 * 512, 512):
            self.assertEqual(self.content(entry, offset, 512)[0], OK)
        table = [lba for lba in image.reads[before:] if lba < image.cluster_lba(2)]
        self.assertLessEqual(len(table), 8)
        # Going back, or to another file, still gives the right bytes.
        marked = bytes([7]) * 512 + bytes(199 * 512)
        self.mount(FatImage({"A.BIN": marked, "B.BIN": b"autre" * 300}, fragmented=True))
        a, b = self.find("A.BIN"), self.find("B.BIN")
        self.assertEqual(self.content(a, 150 * 512, 512), (OK, bytes(512)))
        self.assertEqual(self.content(b, 700, 10), (OK, (b"autre" * 300)[700:710]))
        self.assertEqual(self.content(a, 0, 512), (OK, bytes([7]) * 512))
        self.assertEqual(self.content(a, 151 * 512, 5), (OK, bytes(5)))

    def test_a_failed_run_is_a_read_error(self):
        data = bytes(40 * 512)
        self.mount(FatImage({"GROS.BIN": data}, sectors_per_cluster=4))
        entry = self.find("GROS.BIN")
        self.fast(fail_at=self.image.cluster_lba(entry[3]) + 20)
        self.assertEqual(self.content(entry)[0], READ_ERROR)
        self.assertEqual(self.content(entry, 0, 512), (OK, bytes(512)))     # Still usable before the bad place.

    def test_runs_never_leave_a_damaged_volume(self):
        data = bytes(64 * 512)
        image = FatImage({"GROS.BIN": data}, sectors_per_cluster=2)
        self.mount(image)
        self.fast()
        entry = self.find("GROS.BIN")
        for value in (0, 1, image.clusters + 2, 0x0ffffff7, entry[3]):       # Free, bad, outside, a loop.
            image.set_fat(entry[3] + 3, value)
            self.lib.xo_fat_forget(self.fs)
            self.mount(image)
            self.fast()
            code, got = self.content(entry)
            self.assertIn(code, (BAD_CHAIN, OK))
            self.assertTrue(all(lba + count <= image.blocks for lba, count in self.runs))
            self.assertLess(len(self.runs), 200)

    def test_bad_arguments(self):
        self.mount(FatImage(TREE))
        count, more = ctypes.c_uint32(), ctypes.c_uint32()
        self.assertEqual(self.lib.xo_fat_list(None, 0, 0, None, 0, ctypes.byref(count), ctypes.byref(more)), READ_ERROR)
        self.assertEqual(self.lib.xo_fat_list(self.fs, 0, 0, None, 4, ctypes.byref(count), ctypes.byref(more)), READ_ERROR)
        self.assertEqual(self.lib.xo_fat_mount(None, None), READ_ERROR)
        self.assertEqual(self.lib.xo_fat_read(self.fs, 2, 10, 0, None, 10, ctypes.byref(count)), READ_ERROR)


if __name__ == "__main__":
    unittest.main()

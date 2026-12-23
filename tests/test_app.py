"""Program loading, tested on Windows x64.

The loader, the browser flow and the sample program's logic run for real;
PowerPC code is never executed here: a loaded program is only compared byte
for byte with what should be in memory. Running it needs the console.
"""
import ctypes
import os
import struct
import subprocess
import sys
import unittest
from pathlib import Path
from fat_image import FatImage
from native_video import menu_goto, screen_text  # M124: the main menu in sections.
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, FatEntry, MenuInfo,
                          PadState, SECTOR_HOOK, load_renderer, screen_text, snapshot)
from usb_sim import OHCI, Simulator, UsbKey

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig

BASE, END, STACK = 0x00400000, 0x00800000, 0x00010000
SHIFT, USER_MAGIC = 0x30000000, 0x584f4155              # A program without rights: linked that much higher.
IMAGE_END = END - STACK
OK, BAD_ARGUMENT, NOT_PROGRAM, BAD_FORMAT, BAD_ADDRESS, BAD_HEADER, BAD_VERSION, READ_ERROR, NOT_ALONE = range(9)
UP, DOWN, START, BACK, LB, A, B, X = 0x0001, 0x0002, 0x0010, 0x0020, 0x0100, 0x1000, 0x2000, 0x4000
FILES, RUN = 5, 3


def header(entry=BASE + 16, magic=0x584f4150, version=1):
    return struct.pack(">4I", magic, version, entry, 0)


def make_elf(segments=None, machine=20, kind=2, ident=b"\x7fELF\x01\x02\x01", phentsize=32,
             extra_headers=(), phoff=52):
    """segments: (address, data, memory size or None, physical address or None)."""
    if segments is None:
        segments = [(BASE, header() + b"\x60\x00\x00\x00" * 64, None, None)]
    count = len(segments) + len(extra_headers)
    offset = phoff + count * 32
    table, body = b"", b""
    for raw in extra_headers:
        table += raw
    for address, data, memory, physical in segments:
        table += struct.pack(">8I", 1, offset + len(body), address,
                             address if physical is None else physical, len(data),
                             len(data) if memory is None else memory, 5, 16)
        body += data
    elf = ident.ljust(16, b"\0") + struct.pack(">HHIIIIIHHHHHH", kind, machine, 1, BASE, phoff, 0, 0,
                                               52, phentsize, count, 40, 0, 0)
    return elf.ljust(phoff, b"\0") + table + body


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class LoaderTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()
        cls.window = cls.lib.xo_test_app_window()

    def volume(self, tree, fail_at=None, **options):
        image = FatImage(tree, **options)

        def read(lba, out):
            if fail_at is not None and lba >= fail_at: return 1
            ctypes.memmove(out, image.read(lba), 512)
            return 0
        self.hook = SECTOR_HOOK(read)
        self.fs = ctypes.create_string_buffer(self.lib.xo_test_fat_bytes())
        self.assertEqual(self.lib.xo_fat_mount(self.fs, ctypes.cast(self.hook, ctypes.c_void_p)), 0)
        self.image = image
        return image

    def find(self, name):
        entry = FatEntry()
        self.assertEqual(self.lib.xo_app_find(self.fs, 0, name.encode(), ctypes.byref(entry)), 0)
        return entry

    def fill(self):
        """Program area and its guard bytes filled with a known pattern."""
        ctypes.memset(self.window, 0xa5, END - BASE + 32)

    def memory(self, address, length):
        return ctypes.string_at(self.window + 16 + address - BASE, length)

    def untouched(self, *written):
        """True when nothing outside the given (address, length) ranges changed."""
        everything = ctypes.string_at(self.window, END - BASE + 32)
        expected = bytearray(b"\xa5" * len(everything))
        for address, length in written:
            start = 16 + address - BASE
            expected[start:start + length] = everything[start:start + length]
        return everything == bytes(expected)

    def load(self, data, name="TEST.XOA", program=0, **options):
        self.volume({name: data}, **options)
        self.fill()
        entry = ctypes.c_uint32(0xdeadbeef)
        code = self.lib.xo_app_load(self.fs, ctypes.byref(self.find(name)), program, ctypes.byref(entry))
        return code, entry.value

    def refused(self, data, expect):
        code, entry = self.load(data)
        self.assertEqual((code, entry), (expect, 0))
        self.assertTrue(self.untouched())               # Not one byte written.

    def test_simple_program_is_copied_exactly(self):
        code_bytes = header() + bytes(range(256)) * 9
        flushes = self.lib.xo_test_flush_calls()
        self.assertEqual(self.load(make_elf([(BASE, code_bytes, len(code_bytes) + 300, None)])),
                         (OK, BASE + 16))
        self.assertEqual(self.memory(BASE, len(code_bytes)), code_bytes)
        self.assertEqual(self.memory(BASE + len(code_bytes), 300), bytes(300))     # BSS zeroed.
        self.assertTrue(self.untouched((BASE, len(code_bytes) + 300)))
        self.assertGreater(self.lib.xo_test_flush_calls(), flushes)                # Instruction cache.

    # ---- a program without rights (docs/PROTECTION.md): linked 0x30000000 higher
    def test_a_program_without_rights_is_loaded_in_the_same_area(self):
        code_bytes = header(SHIFT + BASE + 16, magic=USER_MAGIC) + bytes(range(256)) * 5
        data = bytes((i * 7 + 3) & 255 for i in range(3000))
        elf = make_elf([(SHIFT + BASE, code_bytes, len(code_bytes) + 100, None),
                        (SHIFT + BASE + 0x20000, data, 9000, None)])
        self.assertEqual(self.load(elf), (OK, SHIFT + BASE + 16))          # Where translation will show it.
        self.assertEqual(self.memory(BASE, len(code_bytes)), code_bytes)    # Where it is in memory.
        self.assertEqual(self.memory(BASE + len(code_bytes), 100), bytes(100))
        self.assertEqual(self.memory(BASE + 0x20000, 3000), data)
        self.assertEqual(self.memory(BASE + 0x20000 + 3000, 6000), bytes(6000))
        self.assertTrue(self.untouched((BASE, len(code_bytes) + 100), (BASE + 0x20000, 9000)))

    def test_a_program_without_rights_is_checked_as_any_other(self):
        tail = b"\x60\x00\x00\x00" * 64
        good = header(SHIFT + BASE + 16, magic=USER_MAGIC) + tail
        self.assertEqual(self.load(make_elf([(SHIFT + BASE, good, None, None)]))[0], OK)
        # The wrong magic number for where it is linked, either way.
        self.refused(make_elf([(SHIFT + BASE, header(SHIFT + BASE + 16) + tail, None, None)]), BAD_HEADER)
        self.refused(make_elf([(BASE, header(BASE + 16, magic=USER_MAGIC) + tail, None, None)]), BAD_HEADER)
        # Its entry given as the memory's address, not as its own.
        self.refused(make_elf([(SHIFT + BASE, header(BASE + 16, magic=USER_MAGIC) + tail, None, None)]), BAD_HEADER)
        # One part up there and one part down here, in either order.
        self.refused(make_elf([(SHIFT + BASE, good, None, None), (BASE + 0x10000, tail, None, None)]), BAD_ADDRESS)
        self.refused(make_elf([(BASE, header() + tail, None, None), (SHIFT + BASE + 0x10000, tail, None, None)]),
                     BAD_ADDRESS)
        # Outside its 4 MiB, into its stack, below its area, or far above.
        for address in (SHIFT + BASE - 0x1000, SHIFT + IMAGE_END, SHIFT + END, SHIFT + 0x00100000, 0x40400000,
                        0x80400000, 0xfffff000):
            with self.subTest(address=hex(address)):
                self.refused(make_elf([(address, good, None, None)]), BAD_ADDRESS)
        self.refused(make_elf([(SHIFT + BASE, good, IMAGE_END - BASE + 1, None)]), BAD_ADDRESS)
        self.refused(make_elf([(SHIFT + BASE, header(SHIFT + BASE + 16, magic=USER_MAGIC, version=24) + tail, None, None)]),
                     BAD_VERSION)

    def test_how_many_tasks_a_program_asks_for(self):
        tail = bytes(64)
        def up(tasks): return header(SHIFT + BASE + 16, magic=USER_MAGIC, version=9)[:12] + struct.pack(">I", tasks) + tail
        for asked, given in ((0, 0), (1, 1), (3, 3), (4, 3), (0xffffffff, 3)):      # Three at most, whatever the file says.
            self.assertEqual(self.load(make_elf([(SHIFT + BASE, up(asked), None, None)]))[0], OK)
            self.assertEqual(self.lib.xo_app_tasks(0), given)
        # None for a program with all rights, nor for one that was refused: not those of the program before.
        self.assertEqual(self.load(make_elf([(BASE, header()[:12] + struct.pack(">I", 3) + tail, None, None)]))[0], OK)
        self.assertEqual(self.lib.xo_app_tasks(0), 0)
        self.load(make_elf([(SHIFT + BASE, up(2), None, None)]))
        self.assertEqual(self.lib.xo_app_tasks(0), 2)
        self.refused(make_elf([(SHIFT + BASE, up(2), IMAGE_END - BASE + 1, None)]), BAD_ADDRESS)
        self.assertEqual(self.lib.xo_app_tasks(0), 0)

    def test_the_second_program_goes_to_its_own_area_and_nowhere_else(self):
        self.assertEqual([self.lib.xo_app_base(p) for p in (0, 1, 2, 0xffffffff)], [BASE, 0x01a00000, 0, 0])
        second, size = self.lib.xo_test_app_second(), END - BASE + 32
        code_bytes = header(SHIFT + BASE + 16, magic=USER_MAGIC)[:12] + struct.pack(">I", 2) + bytes(range(256)) * 5
        data = bytes((i * 7 + 3) & 255 for i in range(3000))
        elf = make_elf([(SHIFT + BASE, code_bytes, len(code_bytes) + 100, None),
                        (SHIFT + BASE + 0x20000, data, 9000, None)])
        ctypes.memset(second, 0xa5, size)
        self.assertEqual(self.load(elf, program=1), (OK, SHIFT + BASE + 16))       # As the program sees it: the same.
        self.assertTrue(self.untouched())                               # Not one byte of the first one's area.
        expected = bytearray(b"\xa5" * size)
        expected[16:16 + len(code_bytes) + 100] = code_bytes + bytes(100)
        expected[16 + 0x20000:16 + 0x20000 + 9000] = data + bytes(6000)
        self.assertEqual(ctypes.string_at(second, size), bytes(expected))
        self.assertEqual((self.lib.xo_app_tasks(1), self.lib.xo_app_tasks(2)), (2, 0))
        # And the first one's file leaves the second's area, and its number of tasks, as they are.
        self.assertEqual(self.load(make_elf([(SHIFT + BASE, header(SHIFT + BASE + 16, magic=USER_MAGIC) + bytes(64),
                                              None, None)]))[0], OK)
        self.assertEqual(ctypes.string_at(second, size), bytes(expected))
        self.assertEqual((self.lib.xo_app_tasks(0), self.lib.xo_app_tasks(1)), (0, 2))

    def test_only_a_program_without_rights_can_be_the_second(self):
        second, size = self.lib.xo_test_app_second(), END - BASE + 32
        ctypes.memset(second, 0xa5, size)
        all_rights = make_elf([(BASE, header() + bytes(64), None, None)])
        self.assertEqual(self.load(all_rights)[0], OK)
        self.assertEqual(self.load(all_rights, program=1), (NOT_ALONE, 0))
        self.assertTrue(self.untouched())
        good = make_elf([(SHIFT + BASE, header(SHIFT + BASE + 16, magic=USER_MAGIC) + bytes(64), None, None)])
        for program in (2, 3, 0xffffffff):                              # And there is no third one.
            self.volume({"TEST.XOA": good})
            entry = ctypes.c_uint32(7)
            self.assertEqual(self.lib.xo_app_load(self.fs, ctypes.byref(self.find("TEST.XOA")), program,
                                                  ctypes.byref(entry)), BAD_ARGUMENT)
        # The same checks as for the first one: not one byte too far.
        for address in (SHIFT + BASE - 0x1000, SHIFT + IMAGE_END, SHIFT + END, SHIFT + 0x01a00000, 0x01a00000):
            self.assertEqual(self.load(make_elf([(address, bytes(64), None, None)]), program=1)[0], BAD_ADDRESS, hex(address))
        self.assertEqual(ctypes.string_at(second, size), b"\xa5" * size)

    def test_two_segments_fragmented_file_and_large_clusters(self):
        text = header(BASE + 0x40) + bytes((i * 3) & 255 for i in range(9000))
        data = bytes((i * 5 + 1) & 255 for i in range(5000))
        elf = make_elf([(BASE, text, None, None), (BASE + 0x10000, data, 20000, None)])
        for options in ({"fragmented": True}, {"sectors_per_cluster": 8}, {"partition_start": 63}):
            with self.subTest(options=options):
                self.assertEqual(self.load(elf, **options), (OK, BASE + 0x40))
                self.assertEqual(self.memory(BASE, len(text)), text)
                self.assertEqual(self.memory(BASE + 0x10000, 20000), data + bytes(15000))
                self.assertTrue(self.untouched((BASE, len(text)), (BASE + 0x10000, 20000)))

    def test_program_may_fill_the_area_up_to_the_stack(self):
        body = header() + b"\x60\x00\x00\x00" * 8
        elf = make_elf([(BASE, body, None, None), (IMAGE_END - 0x1000, b"fin", 0x1000, None)])
        self.assertEqual(self.load(elf)[0], OK)
        self.assertEqual(self.memory(IMAGE_END - 0x1000, 0x1000), b"fin" + bytes(0x1000 - 3))
        self.assertEqual(self.memory(IMAGE_END, 16), b"\xa5" * 16)                  # Stack area intact.

    def test_the_real_sample_program_loads(self):
        data = (ROOT / "build/BONJOUR.XOA").read_bytes()
        code, entry = self.load(data, "BONJOUR.XOA")
        self.assertEqual(code, OK)
        self.assertEqual(self.memory(BASE, 12), struct.pack(">3I", USER_MAGIC, 8, entry))
        self.assertTrue(SHIFT + BASE + 16 <= entry < SHIFT + BASE + 0x10000)
        self.assertLess(len(data), 16384)                                           # Stays small.

    def test_the_game_loads_with_its_data_area(self):
        data = (ROOT / "build/COMETE.XOA").read_bytes()
        code, entry = self.load(data, "COMETE.XOA")
        self.assertEqual(code, OK)
        self.assertEqual(self.memory(BASE, 8), struct.pack(">2I", USER_MAGIC, 8))   # Without rights.
        self.assertTrue(SHIFT + BASE + 16 <= entry < SHIFT + BASE + 0x10000)
        # Its grid and trail arrays are zeroed memory after the file contents.
        phoff, = struct.unpack_from(">I", data, 28)
        loads = [struct.unpack_from(">8I", data, phoff + i * 32) for i in range(struct.unpack_from(">H", data, 44)[0])]
        bss = [(pa - SHIFT + fs, ms - fs) for kind, off, va, pa, fs, ms, fl, al in loads if kind == 1 and ms > fs]
        self.assertEqual(len(bss), 1)
        self.assertGreater(bss[0][1], 60 * 38 * 3)
        self.assertEqual(self.memory(*bss[0]), bytes(bss[0][1]))

    def test_the_kernel_itself_is_refused(self):
        self.refused((ROOT / "build/xenon.elf").read_bytes(), BAD_ADDRESS)

    def test_files_that_are_not_programs(self):
        self.refused(b"Bonjour, je suis un fichier texte assez long pour etre examine." * 3, NOT_PROGRAM)
        self.refused(b"\x7fELF", NOT_PROGRAM)                                       # Too short.
        self.refused(bytes(4096), NOT_PROGRAM)
        self.refused(make_elf(ident=b"\x7fELF\x02\x02\x01"), BAD_FORMAT)            # 64-bit.
        self.refused(make_elf(ident=b"\x7fELF\x01\x01\x01"), BAD_FORMAT)            # Little-endian.
        self.refused(make_elf(machine=62), BAD_FORMAT)                              # x86-64.
        self.refused(make_elf(machine=21), BAD_FORMAT)                              # PowerPC64.
        self.refused(make_elf(kind=3), BAD_FORMAT)                                  # Shared object.
        self.refused(make_elf(phentsize=56), BAD_FORMAT)

    def test_bad_addresses(self):
        body = header() + bytes(64)
        for address in (0, 0x100, 0x00100000, BASE - 16, IMAGE_END, END, 0x1e000000, 0xea002000,
                        0xfffffff0):
            with self.subTest(address=hex(address)):
                self.refused(make_elf([(BASE, body, None, None), (address, b"data", None, None)]),
                             BAD_ADDRESS)
        # Starts inside the area but runs past it, or wraps around 4 GiB.
        self.refused(make_elf([(BASE, body, IMAGE_END - BASE + 1, None)]), BAD_ADDRESS)
        self.refused(make_elf([(BASE, body, None, None), (IMAGE_END - 8, b"12345678", 9, None)]), BAD_ADDRESS)
        self.refused(make_elf([(BASE, body, 0xffffffff, None)]), BAD_ADDRESS)
        self.refused(make_elf([(BASE, body, None, None), (BASE + 0x1000, b"x", 0xfffff000, None)]), BAD_ADDRESS)
        # Two segments on the same memory.
        self.refused(make_elf([(BASE, body, 0x2000, None), (BASE + 0x1000, b"x", None, None)]), BAD_ADDRESS)
        # Physical and virtual addresses must agree.
        self.refused(make_elf([(BASE, body, None, 0x00100000)]), BAD_FORMAT)

    def test_malformed_tables(self):
        body = header() + bytes(64)
        good = make_elf([(BASE, body, None, None)])
        self.refused(good[:44] + struct.pack(">H", 0) + good[46:], BAD_FORMAT)      # No segment.
        self.refused(good[:44] + struct.pack(">H", 9) + good[46:], BAD_FORMAT)      # Too many.
        self.refused(good[:28] + struct.pack(">I", 0x7fffffff) + good[32:], BAD_FORMAT)
        self.refused(good[:28] + struct.pack(">I", 8) + good[32:], BAD_FORMAT)      # Table in header.
        # File size larger than memory size; data beyond the end of the file.
        self.refused(make_elf([(BASE, body, 8, None)]), BAD_FORMAT)
        table = bytearray(good)
        struct.pack_into(">I", table, 52 + 16, len(good))                           # p_filesz
        struct.pack_into(">I", table, 52 + 20, len(good))
        self.refused(bytes(table), BAD_FORMAT)
        struct.pack_into(">I", table, 52 + 4, 0xfffffff0)                           # p_offset
        self.refused(bytes(table), BAD_FORMAT)
        # Only non-loadable entries.
        note = struct.pack(">8I", 4, 0, 0, 0, 0, 0, 0, 0)
        self.refused(make_elf([], extra_headers=[note]), BAD_FORMAT)
        # Non-loadable entries with wild values are simply ignored.
        wild = struct.pack(">8I", 0x6474e551, 0xffffffff, 0x100000, 0x100000, 0xffffffff, 0xffffffff, 7, 0)
        self.assertEqual(self.load(make_elf([(BASE, body, None, None)], extra_headers=[wild]))[0], OK)

    def test_header_checks(self):
        tail = bytes(64)
        self.refused(make_elf([(BASE, header(magic=0x584f4151) + tail, None, None)]), BAD_HEADER)
        # Built for a newer kernel, or no version at all: refused. Older: accepted.
        self.refused(make_elf([(BASE, header(version=24) + tail, None, None)]), BAD_VERSION)      # V1.40.0: 17 known; V1.49.0: 18; V1.82.7: 19; V1.83.0: 20; V1.85.0: 21; V1.87.0: 22; V1.87.2: 23.
        self.refused(make_elf([(BASE, header(version=0xffffffff) + tail, None, None)]), BAD_VERSION)
        self.refused(make_elf([(BASE, header(version=0) + tail, None, None)]), BAD_VERSION)
        for version in (1, 2, 3, 4, 5, 6, 7, 8, 9):
            self.assertEqual(self.load(make_elf([(BASE, header(version=version) + tail, None, None)]))[0], OK)
        # Entry outside the loaded bytes, in the header itself, unaligned, or in the BSS.
        for entry in (0, 0x00100000, BASE, BASE + 12, BASE + 18, BASE + 80, IMAGE_END, 0xffffffff):
            with self.subTest(entry=hex(entry)):
                self.refused(make_elf([(BASE, header(entry) + tail, 4096, None)]), BAD_HEADER)
        # No segment at the base address, or one too small to hold a header.
        self.refused(make_elf([(BASE + 0x1000, header() + tail, None, None)]), BAD_HEADER)
        self.refused(make_elf([(BASE, header()[:12], 4096, None)]), BAD_HEADER)

    def test_read_errors_and_arguments(self):
        elf = make_elf([(BASE, header() + bytes(6000), None, None)])
        image = self.volume({"TEST.XOA": elf})
        entry = self.find("TEST.XOA")
        start = image.cluster_lba(entry.cluster)
        for fail_at in (start, start + 1, start + 8):
            with self.subTest(fail_at=fail_at - start):
                self.volume({"TEST.XOA": elf}, fail_at=fail_at)
                address = ctypes.c_uint32(7)
                self.assertEqual(self.lib.xo_app_load(self.fs, ctypes.byref(entry), 0, ctypes.byref(address)),
                                 READ_ERROR)
                self.assertEqual(address.value, 0)
        self.volume({"TEST.XOA": elf, "DOSSIER.XOA": {}})
        address = ctypes.c_uint32()
        self.assertEqual(self.lib.xo_app_load(None, ctypes.byref(entry), 0, ctypes.byref(address)), BAD_ARGUMENT)
        self.assertEqual(self.lib.xo_app_load(self.fs, None, 0, ctypes.byref(address)), BAD_ARGUMENT)
        self.assertEqual(self.lib.xo_app_load(self.fs, ctypes.byref(entry), 0, None), BAD_ARGUMENT)
        folder = FatEntry(b"DOSSIER.XOA", 1, 0, entry.cluster)
        self.assertEqual(self.lib.xo_app_load(self.fs, ctypes.byref(folder), 0, ctypes.byref(address)), BAD_ARGUMENT)
        claimed = FatEntry(b"TEST.XOA", 0, 0x7fffffff, entry.cluster)             # Lying about its size.
        self.assertEqual(self.lib.xo_app_load(self.fs, ctypes.byref(claimed), 0, ctypes.byref(address)), NOT_PROGRAM)

    def test_find_and_extension(self):
        self.volume({"Lisezmoi.txt": b"un", "PROG.XOA": b"deux", "DOSSIER": {"LISEZMOI.TXT": b"trois"},
                     **{"F%02d.BIN" % i: b"x" for i in range(30)}, "Dernier fichier.txt": b"quatre"})
        for name, size in (("LISEZMOI.TXT", 2), ("lisezmoi.txt", 2), ("prog.xoa", 4),
                           ("DERNIER FICHIER.TXT", 6), ("F29.BIN", 1)):
            self.assertEqual(self.find(name).size, size)
        entry = FatEntry()
        for name in (b"ABSENT.TXT", b"LISEZMOI", b"LISEZMOI.TXTX", b"DOSSIER", b""):
            self.assertNotEqual(self.lib.xo_app_find(self.fs, 0, name, ctypes.byref(entry)), 0)
        self.assertNotEqual(self.lib.xo_app_find(self.fs, 0, None, ctypes.byref(entry)), 0)
        for name, expected in ((b"BONJOUR.XOA", 1), (b"bonjour.xoa", 1), (b"A.XOA", 1), (b".XOA", 0),
                               (b"XOA", 0), (b"BONJOUR.XO", 0), (b"BONJOUR.XOAX", 0), (b"X.ELF", 0), (b"", 0)):
            self.assertEqual(self.lib.xo_app_is_program(name), expected)
        self.assertEqual(self.lib.xo_app_is_program(None), 0)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class LaunchFlowTests(unittest.TestCase):
    """Browser and menu up to the launch request; the launch itself is kernel glue."""

    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        s, c = snapshot(1280, 720, 1280), Config()
        self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c))
        self.buf = (ctypes.c_uint32 * (c.bytes // 4))()
        self.lib.xo_console_init(ctypes.byref(c), self.buf, c.bytes, BACKGROUND)
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write), DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        program = (ROOT / "build/BONJOUR.XOA").read_bytes()
        tree = {"BONJOUR.XOA": program, "LISEZMOI.TXT": b"texte", "JEUX": {"AUTRE.XOA": program}}
        self.key = UsbKey(FatImage(tree))
        self.sim.devices[OHCI[1]].plug(1, self.key)
        self.lib.xo_usb_start()
        self.lib.xo_usb_poll()
        self.lib.xo_menu_start(ctypes.byref(MenuInfo(0, 0x1000, 0, c)))
        menu_goto(self.press, lambda: [x for x in screen_text(self.lib)[:-1] if x], "FICHIERS DE LA CLE USB")
        self.press(A)
        self.assertEqual(self.lib.xo_menu_screen(), FILES)

    def test_a_program_opened_from_its_card(self):
        # M124: a card of the section Programmes opens the browser on its program, the launch asked.
        self.assertEqual(self.lib.xo_files_open_program(b"bonjour.xoa"), 1)
        lines = [x for x in screen_text(self.lib)[:-1] if x]
        self.assertEqual(lines[0], "BONJOUR.XOA")
        self.assertIn("A : LANCER     B : ANNULER", lines)
        self.assertEqual(self.lib.xo_files_open_program(b"AUTRE.XOA"), 0)         # In a folder: not the root's.
        self.assertEqual(self.lib.xo_files_open_program(b"LISEZMOI.TXT"), 0)      # Not a program.
        self.assertEqual([x for x in screen_text(self.lib)[:-1] if x][0], "FICHIERS DE LA CLE USB")

    def tearDown(self):
        self.assertLessEqual(set(self.key.opcodes), {0x00, 0x03, 0x12, 0x25, 0x28})

    def press(self, buttons):
        state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
        action = self.lib.xo_menu_input(ctypes.byref(state))
        state.buttons = 0
        self.assertEqual(self.lib.xo_menu_input(ctypes.byref(state)), 0)
        return action

    def lines(self):
        return [line for line in screen_text(self.lib)[:-1] if line]

    def selected(self):
        pointer = self.lib.xo_files_selected()
        return ctypes.cast(pointer, ctypes.POINTER(FatEntry)).contents if pointer else None

    def test_program_needs_confirmation(self):
        self.assertIsNone(self.selected())
        self.assertEqual(self.press(A), 0)
        self.assertEqual(self.lines(), ["BONJOUR.XOA", "PROGRAMME XENONOS, %d OCTETS" % self.selected().size,
                                        "S'IL DEMANDE TOUS LES DROITS, TU SERAS PREVENU ENSUITE.",
                                        "NE LANCE QUE CEUX DONT TU CONNAIS L'ORIGINE.",
                                        "A : LANCER     B : ANNULER"])
        self.assertEqual(self.press(B), 0)                                  # Cancelled.
        self.assertIsNone(self.selected())
        self.assertEqual(self.lines()[0], "FICHIERS DE LA CLE USB")
        self.press(A)
        self.assertEqual(self.press(A), RUN)
        self.assertEqual(self.selected().name, b"BONJOUR.XOA")
        self.assertEqual(self.lib.xo_files_directory(), 0)

    def test_other_files_are_only_previewed(self):
        self.press(DOWN)
        self.assertEqual(self.press(A), 0)
        self.assertEqual(self.lines()[0], "LISEZMOI.TXT")
        self.assertEqual(self.press(A), 0)                                  # A does nothing here.
        self.assertIsNone(self.selected())

    def test_program_in_a_folder_and_result_screens(self):
        self.press(DOWN)
        self.press(DOWN)
        self.press(A)                                                       # Into JEUX.
        self.press(A)
        self.assertEqual(self.press(A), RUN)
        self.assertEqual(self.selected().name, b"AUTRE.XOA")
        folder = self.lib.xo_files_directory()
        self.assertNotEqual(folder, 0)
        # What the kernel does next: load it, and report the outcome.
        problem = ctypes.c_uint32()
        self.lib.xo_disk_volume.restype = ctypes.c_void_p
        fs = self.lib.xo_disk_volume(ctypes.byref(problem))
        entry = ctypes.c_uint32()
        self.assertEqual(self.lib.xo_app_load(fs, self.lib.xo_files_selected(), 0, ctypes.byref(entry)), OK)
        found = FatEntry()
        self.assertEqual(self.lib.xo_app_find(fs, folder, b"autre.xoa", ctypes.byref(found)), 0)
        self.lib.xo_files_resume(None, 0, 7)
        self.assertEqual(self.lines(), ["AUTRE.XOA", "PROGRAMME TERMINE, RESULTAT 7", "B : RETOUR"])
        self.assertEqual(self.press(A), 0)                                  # No relaunch from here.
        self.assertEqual(self.press(B), 0)
        self.assertEqual(self.lines()[1], "DOSSIER : JEUX")
        self.lib.xo_files_resume(None, 0, 0xffffffff)
        self.assertEqual(self.lines()[1], "PROGRAMME INTERROMPU DEPUIS LA MANETTE.")
        # A program brought back from another page: its own name, whatever the browser points at.
        self.lib.xo_files_resume(b"COMETE.XOA", 0, 0xfffffff9)
        self.assertEqual(self.lines(), ["COMETE.XOA", "LE PROGRAMME RESTE OUVERT ET ATTEND.",
                                        "BOUTON GUIDE : Y REVENIR, OU L'ARRETER.", "B : RETOUR"])
        self.assertEqual(self.press(B), 0)
        self.assertEqual(self.lines()[1], "DOSSIER : JEUX")
        for code, text in ((NOT_PROGRAM, "CE FICHIER N'EST PAS UN PROGRAMME XENONOS"),
                           (BAD_ADDRESS, "PROGRAMME PREVU POUR UNE AUTRE ADRESSE MEMOIRE"),
                           (BAD_VERSION, "PROGRAMME PREVU POUR UNE AUTRE VERSION DE XENONOS"),
                           (READ_ERROR, "ERREUR DE LECTURE DU PROGRAMME"), (99, "ERREUR DE LECTURE DU PROGRAMME"),
                           (9, "ERREUR DE LECTURE DU PROGRAMME")):
            self.lib.xo_files_resume(None, 1, code)
            self.assertEqual(self.lines()[1:3], [text, "LE PROGRAMME N'A PAS ETE LANCE."])
        self.lib.xo_files_resume(None, 1, NOT_ALONE)
        self.assertEqual(self.lines()[1:4], ["CE PROGRAMME A TOUS LES DROITS : IL NE TOURNE QUE SEUL,",
                                             "ET UN AUTRE PROGRAMME EST OUVERT", "LE PROGRAMME N'A PAS ETE LANCE."])


SERVICES = [("clear", ctypes.CFUNCTYPE(None)),
            ("locate", ctypes.CFUNCTYPE(None, ctypes.c_uint32, ctypes.c_uint32)),
            ("color", ctypes.CFUNCTYPE(None, ctypes.c_uint32)),
            ("puts", ctypes.CFUNCTYPE(None, ctypes.c_char_p)),
            ("put_dec", ctypes.CFUNCTYPE(None, ctypes.c_uint32)),
            ("put_hex", ctypes.CFUNCTYPE(None, ctypes.c_uint32)),
            ("pad", ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.POINTER(PadState))),
            ("sleep_ms", ctypes.CFUNCTYPE(None, ctypes.c_uint32)),
            ("uptime_ms", ctypes.CFUNCTYPE(ctypes.c_uint32)),
            ("file_read", ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32,
                                           ctypes.c_void_p, ctypes.c_uint32))]
GRAPHICS = [("gfx_start", ctypes.CFUNCTYPE(None, ctypes.c_uint32)),
            ("gfx_fill", ctypes.CFUNCTYPE(None, *[ctypes.c_uint32] * 5)),
            ("gfx_blit", ctypes.CFUNCTYPE(None, *[ctypes.c_uint32] * 4, ctypes.c_void_p)),
            ("gfx_text", ctypes.CFUNCTYPE(None, *[ctypes.c_uint32] * 5, ctypes.c_char_p)),
            ("gfx_present", ctypes.CFUNCTYPE(None)),
            ("gfx_end", ctypes.CFUNCTYPE(None))]
SOUND = [("sound_note", ctypes.CFUNCTYPE(None, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32)),
         ("sound_stop", ctypes.CFUNCTYPE(None))]
PICTURES = [("image_load", ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_char_p, ctypes.POINTER(ctypes.c_uint32),
                                            ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32),
                                            ctypes.POINTER(ctypes.c_uint32)))]
SAVES = [("save_read", ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32)),
         ("save_write", ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32))]
MEMORY = [("memory_take", ctypes.CFUNCTYPE(ctypes.c_void_p, ctypes.c_uint32)),
          ("memory_give", ctypes.CFUNCTYPE(None, ctypes.c_void_p))]
THREE_D = [("g3d_start", ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32)),
           ("g3d_mesh", ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p,
                                         ctypes.c_uint32)),
           ("g3d_draw", ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p)),
           ("g3d_show", ctypes.CFUNCTYPE(ctypes.c_uint32)),
           ("g3d_end", ctypes.CFUNCTYPE(None))]
TASKS = [("task_start", ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p)),
         ("task_done", ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32)),
         ("task_wait", ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32))]
WORK = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p)
STAR_MARK, HEAD_MARK = 0x00a1a1a1, 0x00b2b2b2       # First pixel of the fake drawings.


class Api(ctypes.Structure):
    """struct xo_api of include/xo_app.h, with the PC's pointer size."""
    _fields_ = ([("version", ctypes.c_uint32), ("columns", ctypes.c_uint32), ("rows", ctypes.c_uint32)]
                + SERVICES + [("width", ctypes.c_uint32), ("height", ctypes.c_uint32)] + GRAPHICS + SOUND + PICTURES
                + SAVES + MEMORY + THREE_D + [("tasks", ctypes.c_uint32)] + TASKS)


class FakeKernel:
    """The services of include/xo_app.h, implemented in Python for the tests.
    `driver`, when given, is asked for the pad state at every poll."""

    def __init__(self, script=(), files=None, width=1280, height=720, driver=None, drawings=(),
                 save=None, chip=True, images=None, tasks=0):
        self.script, self.files, self.driver = list(script), files or {}, driver
        self.width, self.height = width, height
        self.screen = [[" "] * 64 for _ in range(23)]
        self.row = self.col = 0
        self.time, self.polls, self.violations = 5000, 0, 0
        self.graphics, self.presents = False, 0
        self.cells, self.marks, self.texts, self.head = {}, {}, {}, None
        self.notes, self.stops, self.drawings, self.blits = [], 0, dict(drawings), 0
        # `save`: {"data": bytes} shared between runs, like the file on the key; None = no file.
        self.save, self.save_writes = save, 0
        # 3D: `chip` False = not to be had; `images`: the chip stops answering after that many.
        self.chip, self.images, self.three_d = chip, images, False
        self.meshes, self.objects, self.shown, self.fills = [], [], [], 0
        values = {name: kind(getattr(self, name))
                  for name, kind in SERVICES + GRAPHICS + SOUND + PICTURES + SAVES + MEMORY + THREE_D + TASKS}
        self.task_results, self.handed = {}, 0
        self.api = Api(version=9, columns=64, rows=23, width=width, height=height, tasks=tasks, **values)

    # ---- tasks: one is run to its end as soon as it is started
    def task_start(self, work, argument):
        free = [n for n in range(1, self.api.tasks + 1) if n not in self.task_results]
        if not free: return 0
        self.handed += 1
        self.task_results[free[0]] = WORK(work)(argument)
        return free[0]

    def task_done(self, task): return int(task in self.task_results)

    def task_wait(self, task):
        if task not in self.task_results:
            self.violations += 1
            return 0
        return self.task_results.pop(task)

    # ---- 3D: what is asked is kept, nothing is drawn
    def g3d_start(self, rgb):
        if self.three_d: self.violations += 1
        self.gfx_start(rgb)                             # The image is taken either way.
        self.three_d = bool(self.chip)
        return 1 if self.chip else 0

    def g3d_mesh(self, vertices, vertex_count, indices, index_count):
        if not self.three_d or len(self.meshes) >= 8 or not 3 <= vertex_count <= 340 or index_count % 3:
            self.violations += 1
            return 0
        self.meshes.append((ctypes.string_at(vertices, 48 * vertex_count), ctypes.string_at(indices, 2 * index_count)))
        return len(self.meshes)

    def g3d_draw(self, mesh, pose, light):
        if not self.three_d or not 1 <= mesh <= len(self.meshes):
            self.violations += 1
            return 0
        # The picture was there before the first object was drawn.
        self.objects.append((mesh, struct.unpack("=32f", ctypes.string_at(pose, 128)),
                             struct.unpack("=4f", ctypes.string_at(light, 16)), self.fills, dict(self.texts)))
        return 1

    def g3d_show(self):
        if not self.three_d: return 0
        if self.images is not None and len(self.shown) >= self.images:
            self.three_d = False
            return 0
        self.shown.append(len(self.objects))
        return 1

    def g3d_end(self): self.three_d = False

    # ---- memory on request: none of the sample programs asks for any
    def memory_take(self, size):
        return None

    def memory_give(self, base):
        pass

    # ---- text
    def clear(self):
        self.screen = [[" "] * 64 for _ in range(23)]
        self.row = self.col = 0

    def locate(self, row, col): self.row, self.col = row, col
    def color(self, index): assert index < 6

    def puts(self, text):
        for ch in text.decode("ascii"):
            if ch == "\n":
                self.row, self.col = self.row + 1, 0
            else:
                if self.row >= 23 or self.col >= 64:
                    self.violations += 1                 # Wrote outside the screen.
                    continue
                self.screen[self.row][self.col] = ch
                self.col += 1

    def put_dec(self, value): self.puts(str(value).encode())
    def put_hex(self, value): self.puts(b"%08X" % value)

    # ---- pad, time, files
    def pad(self, state):
        self.polls += 1
        if self.driver:
            connected, buttons, *sticks = self.driver(self)
        else:
            connected, buttons, *sticks = self.script.pop(0) if self.script else (1, B)
        state.contents.connected, state.contents.buttons = connected, buttons
        state.contents.lx, state.contents.ly = [value & 0xffff for value in sticks] or [0, 0]
        return connected

    def sleep_ms(self, milliseconds): self.time += milliseconds
    def uptime_ms(self): return self.time

    def file_read(self, name, offset, out, size):
        data = self.files.get(name.decode(), b"")[offset:offset + size]
        ctypes.memmove(out, data, len(data))
        return len(data)

    # ---- graphics: cells of 32 pixels are remembered by colour
    def gfx_start(self, rgb):
        self.graphics, self.background = True, rgb
        self.cells, self.marks, self.texts = {}, {}, {}

    def gfx_fill(self, x, y, w, h, rgb):
        if not self.graphics or x + w > self.width or y + h > self.height or not w or not h:
            self.violations += 1
            return
        self.fills += 1
        if w == 32 and h == 32 and x % 32 == 0 and y % 32 == 0:
            self.cells[(x // 32, y // 32)] = rgb
            self.marks.pop((x // 32, y // 32), None)
            if rgb == 0xfff4c0: self.head = (x // 32, y // 32)
        else:
            self.marks[(x // 32, y // 32)] = rgb

    def gfx_blit(self, x, y, w, h, pixels):
        """The game only blits its two one-cell drawings, on the grid."""
        if not self.graphics or (w, h) != (32, 32) or x % 32 or y % 32 or x + w > self.width or y + h > self.height:
            self.violations += 1
            return
        self.blits += 1
        first = ctypes.cast(pixels, ctypes.POINTER(ctypes.c_uint32))[0]
        position = (x // 32, y // 32)
        if first == HEAD_MARK:
            self.cells[position], self.head = 0xfff4c0, position
            self.marks.pop(position, None)
        elif first == STAR_MARK:
            self.marks[position] = 0xffd23c
        else:
            self.violations += 1

    # ---- pictures: (width, height, first pixel) per file name
    def image_load(self, name, pixels, capacity, width, height):
        drawing = self.drawings.get(name.decode())
        if not drawing or drawing[0] * drawing[1] > capacity: return 0
        for i in range(drawing[0] * drawing[1]): pixels[i] = drawing[2]
        width[0], height[0] = drawing[0], drawing[1]
        return 1

    def gfx_text(self, x, y, scale, rgb, background, text):
        if not self.graphics or x + len(text) * 6 * scale > self.width or y + 9 * scale > self.height:
            self.violations += 1
        self.texts[(x, y)] = text.decode("ascii")

    def gfx_present(self): self.presents += 1

    def gfx_end(self):
        self.graphics = self.three_d = False

    # ---- saved data
    def save_read(self, out, capacity):
        data = (self.save or {}).get("data", b"")[:capacity]
        ctypes.memmove(out, data, len(data))
        return len(data)

    def save_write(self, data, size):
        if self.save is None or size > 496: return 0
        self.save["data"] = ctypes.string_at(data, size)
        self.save_writes += 1
        return 1

    # ---- sound: notes are only recorded
    def sound_note(self, hz, ms, volume):
        if hz > 12000 or not 0 < ms <= 5000 or volume > 100: self.violations += 1
        self.notes.append((hz, ms, volume))

    def sound_stop(self): self.stops += 1

    def lines(self):
        return ["".join(row).rstrip() for row in self.screen]


def compile_program(name, source=None, export="xo_app_test_entry"):
    """apps/<name> compiled for the PC: its logic only, not its PowerPC code."""
    zig = find_zig()
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    obj, dll = out / (name + ".obj"), out / (name + ".dll")
    subprocess.run([zig, "clang", "--target=x86_64-pc-windows-msvc", "-ffreestanding", "-fno-builtin",
                    "-fno-stack-protector", "-nostdinc", "-std=c11", "-O2", "-Wall", "-Wextra",
                    "-Werror", "-I", str(ROOT / "include"), "-I", str(ROOT / "apps/cube3d"),
                    "-c", str(source or ROOT / "apps" / name / "main.c"), "-o", str(obj)], check=True)
    subprocess.run([zig, "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64",
                    "/out:" + str(dll), "/export:" + export, str(obj)], check=True)
    program = ctypes.CDLL(str(dll))
    if export == "xo_app_test_entry":
        program.xo_app_test_entry.restype = ctypes.c_uint32
        program.xo_app_test_entry.argtypes = [ctypes.POINTER(Api)]
    return program


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class SampleProgramTests(unittest.TestCase):
    """apps/bonjour compiled for the PC and run against a fake kernel:
    checks the program's own logic, not its PowerPC code."""

    @classmethod
    def setUpClass(cls):
        cls.program = compile_program("bonjour")

    def run_program(self, script, files):
        kernel = FakeKernel(script, files)
        result = self.program.xo_app_test_entry(ctypes.byref(kernel.api))
        self.assertEqual(kernel.violations, 0)
        self.assertEqual((kernel.graphics, kernel.presents), (False, 0))     # Text only,
        self.assertEqual((kernel.notes, kernel.stops), ([], 0))             # and silent.
        return result, kernel

    def test_counts_presses_and_leaves_on_b(self):
        script = [(1, A), (1, A), (1, 0), (1, UP | X), (1, 0), (0, 0), (1, LB), (1, LB | B)]
        result, kernel = self.run_program(script, {"LISEZMOI.TXT": b"Premiere ligne\r\nSeconde ligne\r\n"})
        # A was already held at start (it launched the program): not counted.
        self.assertEqual(result, 4)                     # UP, X, LB, B.
        self.assertEqual(kernel.polls, len(script))
        lines = kernel.lines()
        self.assertEqual(lines[0], "BONJOUR DEPUIS UN PROGRAMME !")
        self.assertEqual(lines[3], "SERVICES DU NOYAU, VERSION 9 - ECRAN DE 64 X 23")
        self.assertEqual(lines[5], "LISEZMOI.TXT : Premiere ligne")
        self.assertEqual(lines[7], "TEMPS    : 5 S")
        self.assertEqual(lines[8], "BOUTONS  : LB")
        self.assertEqual(lines[9], "APPUIS   : 4")
        self.assertEqual(lines[13], "AU REVOIR.")
        self.assertEqual(kernel.time, 5000 + 20 * (len(script) - 1))

    def test_without_file_or_pad(self):
        result, kernel = self.run_program([(0, 0)] * 30 + [(1, 0), (1, B)], {})
        self.assertEqual(result, 1)
        self.assertEqual(kernel.lines()[5], "LISEZMOI.TXT : (ABSENT)")

    def test_every_button_held_fits_on_its_row(self):
        result, kernel = self.run_program([(1, 0), (1, 0xffff & ~B), (1, 0xffff)], {})
        lines = kernel.lines()
        self.assertEqual(lines[8], "BOUTONS  : HAUT BAS GAUCHE DROITE A X Y LB RB START BACK GUIDE")
        self.assertEqual(lines[9], "APPUIS   : 16")       # 15 at once, then B.
        self.assertEqual(result, 16)

    def test_unreadable_text_is_made_safe(self):
        result, kernel = self.run_program([(1, 0), (1, B)], {"LISEZMOI.TXT": bytes(range(1, 200))})
        line = kernel.lines()[5]
        self.assertEqual(line, "LISEZMOI.TXT : .........")          # Stops at the first line break.
        result, kernel = self.run_program([(1, 0), (1, B)], {"LISEZMOI.TXT": b"x" * 500})
        self.assertEqual(kernel.lines()[5], "LISEZMOI.TXT : " + "x" * 49)    # Clipped to the screen.


class ChronoKernel(FakeKernel):
    """The fake kernel, with memory on request, and a record of each service asked for."""
    QUIET = {"uptime_ms", "sleep_ms", "file_read", "memory_take", "memory_give"}

    def __init__(self, script, files, memory=True):
        self.calls, self.memory_ok, self.blocks = [], memory, {}
        super().__init__(script, files)

    def memory_take(self, size):
        self.calls.append("memory_take")
        if not self.memory_ok: return None
        block = ctypes.create_string_buffer(size)          # Full of zeros, as the kernel's.
        self.blocks[ctypes.addressof(block)] = block
        return ctypes.addressof(block)

    def memory_give(self, base):
        self.calls.append("memory_give")
        if self.blocks.pop(base, None) is None: self.violations += 1

    def sleep_ms(self, milliseconds):
        self.calls.append("sleep_ms" if milliseconds == 100 else "sleep_ms other")
        super().sleep_ms(milliseconds)

    def uptime_ms(self):
        self.calls.append("uptime_ms")
        return super().uptime_ms()

    def file_read(self, name, offset, out, size):
        self.calls.append("file_read")
        return super().file_read(name, offset, out, size)

    def pad(self, state):
        self.calls.append("pad")
        return super().pad(state)

    def puts(self, text):
        self.calls.append("puts")
        super().puts(text)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ChronoTests(unittest.TestCase):
    """apps/chrono, the program that works behind (docs/PROTECTION.md, step 7,
    part 3): during its work it asks for nothing the one behind is not given."""

    @classmethod
    def setUpClass(cls):
        cls.program = compile_program("chrono")

    def run_program(self, files, memory=True):
        kernel = ChronoKernel([(1, 0), (1, A), (1, 0), (1, B)], files, memory)
        result = self.program.xo_app_test_entry(ctypes.byref(kernel.api))
        self.assertEqual(kernel.violations, 0)
        self.assertEqual((kernel.graphics, kernel.notes), (False, []))
        self.assertEqual(kernel.blocks, {})                 # Everything taken was given back.
        return result, kernel

    def test_a_minute_of_work_that_needs_no_screen(self):
        result, kernel = self.run_program({"LIVRE.TXT": bytes(14523)})
        self.assertEqual(result, 1)
        lines = kernel.lines()
        self.assertEqual(lines[0], "CHRONO : UN PROGRAMME QUI TRAVAILLE DERRIERE")
        self.assertEqual(lines[10], "TRAVAIL FINI.")
        self.assertEqual(lines[11], "DUREE DU TRAVAIL      : 60000 MS")
        self.assertEqual(lines[12], "ATTENTES DE 100 MS    : 600")
        self.assertEqual(lines[13], "LA PLUS LONGUE        : 100 MS")
        self.assertEqual(lines[14], "LECTURES DE LIVRE.TXT : 60 (30720 OCTETS)")
        self.assertEqual(lines[15], "MEMOIRE PRISE ET RENDUE : 12 FOIS, TOUJOURS VIDE")
        self.assertEqual(lines[18], "TRAVAUX FAITS DEPUIS LE LANCEMENT : 1")
        # From its first wait to its last, only what the one behind is answered for.
        work = [i for i, name in enumerate(kernel.calls) if name == "sleep_ms"]
        self.assertEqual(len(work), 600)
        between = set(kernel.calls[work[0]:work[-1] + 1])
        self.assertLessEqual(between, ChronoKernel.QUIET)
        self.assertEqual(between, ChronoKernel.QUIET)       # And all of them.

    def test_without_the_file_or_memory(self):
        result, kernel = self.run_program({}, memory=False)
        lines = kernel.lines()
        self.assertEqual(lines[14], "LIVRE.TXT ABSENT : AUCUNE LECTURE.")
        self.assertEqual(lines[16], "MEMOIRE REFUSEE       : 12 FOIS")
        self.assertEqual(result, 1)


BACK_COLOR, WALL, HEAD, TRAIL, STAR, ALERT = 0x0a1020, 0x304878, 0xfff4c0, 0x2f9fd8, 0xffd23c, 0xff6a50
PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_START = 0x1, 0x2, 0x4, 0x8, 0x10
MOVES = {(1, 0): PAD_RIGHT, (-1, 0): PAD_LEFT, (0, 1): PAD_DOWN, (0, -1): PAD_UP}


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class GameTests(unittest.TestCase):
    """apps/comete compiled for the PC and played against the fake kernel."""

    @classmethod
    def setUpClass(cls):
        cls.program = compile_program("comete")

    def play(self, driver, **options):
        kernel = FakeKernel(driver=driver, **options)
        result = self.program.xo_app_test_entry(ctypes.byref(kernel.api))
        self.assertEqual(kernel.violations, 0)          # Never draws outside the image.
        self.assertFalse(kernel.graphics)               # Gave the screen back.
        return result, kernel

    @staticmethod
    def lost(kernel):
        return any(text.startswith("PERDU") for text in kernel.texts.values())

    def test_flying_straight_ends_on_the_wall(self):
        def driver(kernel):
            return (1, B) if self.lost(kernel) else (1, 0)
        result, kernel = self.play(driver)
        # A star may happen to lie on the way: the result is the score reached.
        self.assertIn(result, range(0, 4))
        # 40 x 22 cells; the field is columns 2-37, rows 2-20, walls included.
        self.assertEqual(kernel.cells[(2, 2)], WALL)
        self.assertEqual(kernel.cells[(37, 20)], WALL)
        self.assertEqual(kernel.cells[(37, 11)], WALL)
        self.assertNotIn((1, 11), kernel.cells)
        self.assertNotIn((20, 21), kernel.cells)
        # Started at (20, 11) heading right; stopped against the wall.
        self.assertEqual(kernel.cells[(36, 11)], ALERT)
        trail = 4 + 2 * result
        self.assertEqual([kernel.cells[(x, 11)] for x in range(35 - trail, 36)], [BACK_COLOR] + [TRAIL] * trail)
        self.assertEqual(kernel.texts[(64, 34)], "SCORE %03d  RECORD %03d" % (result, result))
        self.assertRegex(kernel.texts[(38 * 32 - 30 * 12, 38)], r"^EFFACER \d{4} MS  DECOR \d{4} MS$")
        # Sounds: two notes to start, two per star, three falling notes for the crash.
        self.assertEqual(kernel.notes[:2], [(523, 80, 40), (784, 120, 40)])
        self.assertEqual(kernel.notes[-3:], [(220, 120, 70), (165, 120, 70), (110, 300, 70)])
        self.assertEqual(len(kernel.notes), 2 + 2 * result + 3)
        self.assertEqual(kernel.stops, 1)
        # 17 moves, 150 ms each at first, 5 ms faster per star.
        self.assertTrue(17 * 135 <= kernel.time - 5000 < 17 * 150 + 200)
        self.assertGreater(kernel.presents, 17)

    def test_half_turn_is_ignored(self):
        polls = []

        def driver(kernel):
            polls.append(kernel.head)
            if self.lost(kernel): return 1, B
            return 1, PAD_LEFT                          # Straight back: must not crash at once.
        result, kernel = self.play(driver)
        self.assertEqual(kernel.cells[(36, 11)], ALERT)  # Still went right to the wall.

    def test_pause_while_the_pad_is_off(self):
        seen = []

        def driver(kernel):
            seen.append(kernel.head)
            if len(seen) < 300: return 0, 0             # 1.2 s without a pad.
            return (1, B) if len(seen) > 400 else (1, 0)
        result, kernel = self.play(driver)
        self.assertEqual(set(seen[:300]), {(20, 11)})   # Did not move while paused.
        self.assertNotEqual(seen[-1], (20, 11))

    def test_restart_after_a_crash(self):
        state = {"restarted": 0}

        def driver(kernel):
            if self.lost(kernel) and not state["restarted"]:
                state["restarted"] = kernel.polls
                return 1, PAD_START
            if state["restarted"] and kernel.polls > state["restarted"] + 60: return 1, B
            return 1, 0
        result, kernel = self.play(driver)
        # The record of the first game is kept; the new game starts from zero.
        self.assertEqual(kernel.texts[(64, 34)], "SCORE 000  RECORD %03d" % result)
        self.assertEqual(kernel.cells[(36, 11)], BACK_COLOR)     # Field redrawn.
        self.assertEqual(kernel.cells[(37, 11)], WALL)
        self.assertEqual(kernel.head[1], 11)
        self.assertTrue(20 < kernel.head[0] < 36)                # Flying again from the centre.

    def test_a_player_collects_stars(self):
        state = {"direction": (1, 0), "last": None, "goal": 5}

        def score(kernel):
            return int(kernel.texts[(64, 34)][6:9])

        def driver(kernel):
            if kernel.polls > 200000: return 1, B                # Safety net for the test itself.
            if self.lost(kernel): return 1, PAD_START if kernel.polls % 2 else 0
            if score(kernel) >= state["goal"]: return 1, B
            head = kernel.head
            if state["last"] and head != state["last"]:
                state["direction"] = (head[0] - state["last"][0], head[1] - state["last"][1])
            state["last"] = head
            star = next(cell for cell, colour in kernel.marks.items() if colour == STAR)
            dx = (star[0] > head[0]) - (star[0] < head[0])
            dy = (star[1] > head[1]) - (star[1] < head[1])
            current = state["direction"]
            wishes = [(dx, 0)] * bool(dx) + [(0, dy)] * bool(dy) + [current, (0, 1), (0, -1), (1, 0), (-1, 0)]
            for wish in wishes:
                if wish == (-current[0], -current[1]): continue          # No half turn.
                target = (head[0] + wish[0], head[1] + wish[1])
                if kernel.cells.get(target) in (WALL, TRAIL): continue    # Do not fly into things.
                return 1, MOVES[wish]
            return 1, 0
        result, kernel = self.play(driver)
        self.assertGreaterEqual(result, 5)
        self.assertEqual(kernel.texts[(64, 34)][:9], "SCORE %03d" % 5)
        # The trail grows by two cells per star, one cell per move.
        trail = list(kernel.cells.values()).count(TRAIL)
        self.assertTrue(4 + 2 * 4 <= trail <= 4 + 2 * 5)
        self.assertEqual(list(kernel.cells.values()).count(HEAD), 1)
        self.assertEqual(list(kernel.marks.values()).count(STAR), 1)     # Exactly one star waiting.
        star = next(cell for cell, colour in kernel.marks.items() if colour == STAR)
        self.assertTrue(3 <= star[0] <= 36 and 3 <= star[1] <= 19)        # Inside the walls.

    def bot(self, goal, then="quit"):
        """A driver that collects `goal` stars, then quits or stops steering."""
        state = {"direction": (1, 0), "last": None}

        def driver(kernel):
            if kernel.polls > 200000: return 1, B
            lost = self.lost(kernel)
            if lost: return 1, B
            if int(kernel.texts[(64, 34)][6:9]) >= goal:
                return (1, B) if then == "quit" else (1, 0)          # Else: fly on into a wall.
            head = kernel.head
            if state["last"] and head != state["last"]:
                state["direction"] = (head[0] - state["last"][0], head[1] - state["last"][1])
            state["last"] = head
            star = next(cell for cell, colour in kernel.marks.items() if colour == STAR)
            dx = (star[0] > head[0]) - (star[0] < head[0])
            dy = (star[1] > head[1]) - (star[1] < head[1])
            current = state["direction"]
            for wish in [(dx, 0)] * bool(dx) + [(0, dy)] * bool(dy) + [current, (0, 1), (0, -1), (1, 0), (-1, 0)]:
                if wish == (-current[0], -current[1]): continue
                if kernel.cells.get((head[0] + wish[0], head[1] + wish[1])) in (WALL, TRAIL): continue
                return 1, MOVES[wish]
            return 1, 0
        return driver

    def test_record_is_kept_between_runs(self):
        save = {"data": b""}                                       # A blank save file.
        result, kernel = self.play(self.bot(3), save=save)
        self.assertEqual(result, 3)
        self.assertEqual(save["data"], bytes([3, 0, 0, 0]))        # Saved when leaving with a record.
        self.assertEqual(kernel.save_writes, 1)
        # Next run: the record is shown from the start, and a worse game does not overwrite it.
        result, kernel = self.play(self.bot(1), save=save)
        self.assertEqual(kernel.texts[(64, 34)][11:], "RECORD 003")
        self.assertEqual((result, kernel.save_writes, save["data"]), (3, 0, bytes([3, 0, 0, 0])))
        # Beaten after a crash: saved, and said so on screen.
        result, kernel = self.play(self.bot(4, then="crash"), save=save)
        self.assertGreaterEqual(result, 4)
        self.assertEqual(save["data"], bytes([result, 0, 0, 0]))
        self.assertIn("NOUVEAU RECORD ENREGISTRE SUR LA CLE", kernel.texts.values())

    def test_game_works_without_a_save_file(self):
        result, kernel = self.play(self.bot(2, then="crash"), save=None)
        self.assertGreaterEqual(result, 2)
        self.assertIn("NOUVEAU RECORD (NON ENREGISTRE)", kernel.texts.values())
        self.assertEqual(kernel.texts[(64, 34)], "SCORE %03d  RECORD %03d" % (result, result))
        # A save holding nonsense is ignored rather than shown as a record.
        for data in (b"\xff\xff\xff\xff", b"\x01\x02", bytes(4)):
            # B must be seen released before it counts: a few idle polls first.
            result, kernel = self.play(lambda k: (1, B if k.polls > 3 else 0), save={"data": data})
            self.assertEqual(kernel.texts[(64, 34)], "SCORE 000  RECORD 000")

    def test_drawings_from_the_key_replace_the_squares(self):
        def driver(kernel):
            return (1, B) if self.lost(kernel) else (1, 0)
        both = {"ETOILE.BMP": (32, 32, STAR_MARK), "TETE.BMP": (32, 32, HEAD_MARK)}
        result, kernel = self.play(driver, drawings=both)
        self.assertGreater(kernel.blits, 17)                      # Head at every move, plus stars.
        self.assertEqual(kernel.cells[(36, 11)], ALERT)            # Same game underneath.
        self.assertEqual(list(kernel.marks.values()).count(STAR), 1)
        # Without both drawings, or with one of the wrong size, squares are used.
        for drawings in ({}, {"ETOILE.BMP": (32, 32, STAR_MARK)},
                         {"ETOILE.BMP": (16, 16, STAR_MARK), "TETE.BMP": (32, 32, HEAD_MARK)},
                         {"ETOILE.BMP": (32, 32, STAR_MARK), "TETE.BMP": (64, 64, HEAD_MARK)}):
            with self.subTest(drawings=sorted(drawings)):
                result, kernel = self.play(driver, drawings=drawings)
                self.assertEqual(kernel.blits, 0)
                self.assertEqual(kernel.cells[(36, 11)], ALERT)

    def test_other_screen_sizes(self):
        def driver(kernel):
            return (1, B) if self.lost(kernel) else (1, 0)
        for width, height in ((640, 480), (1920, 1080), (1360, 768), (1920, 1200)):
            with self.subTest(size=(width, height)):
                result, kernel = self.play(driver, width=width, height=height)
                self.assertEqual(result, 0)
                self.assertIn(ALERT, kernel.cells.values())
                columns = {x for x, _ in kernel.cells}
                rows = {y for _, y in kernel.cells}
                self.assertLess(max(columns), width // 32)
                self.assertLess(max(rows), height // 32)
        result, kernel = self.play(driver, width=320, height=200)         # Too small: says so.
        self.assertEqual((result, kernel.presents), (0, 0))
        self.assertEqual(kernel.lines()[0], "ECRAN TROP PETIT POUR COMETE")


DRAW_GOLDEN = __import__("json").loads((ROOT / "tests/xe_draw_golden.json").read_text(encoding="utf-8"))
SCENE_DATA = DRAW_GOLDEN["scene"]["data"]
A_BUTTON = A


def close(ours, theirs, tolerance=2e-6):
    return all(abs(a - b) <= tolerance * max(1.0, abs(b)) for a, b in zip(ours, theirs))


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class Cube3dTests(unittest.TestCase):
    """apps/cube3d compiled for the PC against the fake kernel: what it asks
    of the 3D services, not what the chip draws."""

    @classmethod
    def setUpClass(cls):
        cls.program = compile_program("cube3d")

    def play(self, driver, **options):
        kernel = FakeKernel(driver=driver, **options)
        result = self.program.xo_app_test_entry(ctypes.byref(kernel.api))
        self.assertEqual(kernel.violations, 0)
        self.assertFalse(kernel.three_d)                # 3D ended,
        self.assertFalse(kernel.graphics)               # and the image given back.
        return result, kernel

    @staticmethod
    def until(images, buttons=0, sticks=(0, 0)):
        def driver(kernel):
            return (1, B) if len(kernel.shown) >= images else (1, buttons, *sticks)
        return driver

    def test_it_gives_the_cube_of_the_example_and_shows_images_until_b(self):
        result, kernel = self.play(self.until(10))
        self.assertEqual(result, 10)
        self.assertEqual(kernel.shown, list(range(1, 11)))              # One object in each image.
        self.assertEqual(len(kernel.meshes), 1)
        corners, order = kernel.meshes[0]
        # Byte for byte the cube libxenon's example gives its own code.
        self.assertEqual(corners, bytes.fromhex(SCENE_DATA["cube"]))
        self.assertEqual(order, bytes.fromhex(SCENE_DATA["cube_indices"]))
        self.assertEqual({o[2] for o in kernel.objects}, {(0.0, 0.0, -1.0, 0.0)})
        # The picture the faces carry was drawn before the first object, and never presented.
        first = kernel.objects[0]
        self.assertGreaterEqual(first[3], 5)
        self.assertIn("XENONOS", first[4].values())
        self.assertEqual(kernel.presents, 0)
        self.assertEqual(kernel.background, 0x1e5aa8)

    def test_the_cube_turns_by_itself_and_a_stops_it(self):
        result, kernel = self.play(self.until(6))
        poses = [o[1] for o in kernel.objects]
        self.assertEqual(len(set(poses)), 6)                            # Each image differs from the one before.

        def driver(kernel):                                             # A pressed anew on the third image.
            images = len(kernel.shown)
            return (1, B) if images >= 8 else (1, A_BUTTON if images == 2 else 0)
        result, kernel = self.play(driver)
        poses = [o[1] for o in kernel.objects]
        self.assertEqual(len(set(poses[:2])), 2)
        self.assertEqual(len(set(poses[1:])), 1)                        # Stopped from there on.

    def test_the_stick_turns_the_cube(self):
        result, still = self.play(self.until(4))
        result, pushed = self.play(self.until(4, sticks=(30000, 0)))
        self.assertNotEqual(still.objects[1][1], pushed.objects[1][1])
        result, rest = self.play(self.until(4, sticks=(3000, -3000)))   # Near its rest: as if untouched.
        self.assertEqual(still.objects[1][1], rest.objects[1][1])

    def test_every_pose_keeps_the_cube_in_front(self):
        """The middle of the cube is three units away whatever the turn, and
        the second matrix is a pure turn: rows of length one."""
        result, kernel = self.play(self.until(40, sticks=(-32768, 32767)))
        for mesh, pose, light, fills, texts in kernel.objects:
            world = [pose[16 + 4 * i:20 + 4 * i] for i in range(4)]
            self.assertTrue(close([row[3] for row in world], (0.0, 0.0, -3.0, 1.0)))
            for row in world[:3]:
                self.assertTrue(close([sum(v * v for v in row[:3])], [1.0], 1e-5))

    def test_without_3d_it_says_so_and_leaves_on_b(self):
        result, kernel = self.play(lambda kernel: (1, 0) if kernel.polls < 5 else (1, B), chip=False)
        self.assertEqual(result, 0)
        self.assertEqual((kernel.meshes, kernel.objects, kernel.shown), ([], [], []))
        self.assertIn("LA 3D N'EST PAS DISPONIBLE.", kernel.lines())

    def test_a_chip_that_stops_ends_the_program(self):
        result, kernel = self.play(lambda kernel: (1, 0), images=7)
        self.assertEqual(result, 7)
        self.assertEqual(len(kernel.shown), 7)

    def test_no_pad_does_not_stop_the_images(self):
        result, kernel = self.play(lambda kernel: (0, 0), images=5)
        self.assertEqual(result, 5)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class PoseTests(unittest.TestCase):
    """apps/cube3d/g3d_math.h against libxenon's cube example: the poses the
    example's own code computed on this PC (tests/xe_draw_golden.json) must
    come out of the program's arithmetic too."""

    @classmethod
    def setUpClass(cls):
        source = ROOT / "build/host-tests/g3d_check.c"
        source.parent.mkdir(parents=True, exist_ok=True)
        source.write_text(
            '#include "xenonos.h"\n#include "g3d_math.h"\nint _fltused = 0;\n'
            "/* The example's loop on its turn f: M_BuildPersp(45 degrees, 640/480, 1, 200), glTranslate(0, 0, -3),\n"
            " * glRotate(f / 100, .5, .1, 1). */\n"
            "void g3d_check(float degrees, float *pose) {\n"
            "    g3d_m44 projection;\n    g3d_m43 model;\n"
            "    g3d_perspective(projection, 45.0f, 640.0f / 480.0f, 1.0f, 200.0f);\n"
            "    g3d_identity(model);\n    g3d_translate(model, 0.0f, 0.0f, -3.0f);\n"
            "    g3d_rotate(model, degrees, .5f, .1f, 1.0f);\n    g3d_pose(pose, projection, model);\n}\n"
            "/* One axis at a time, as the example's shorter ways. */\n"
            "void g3d_axis(float degrees, float x, float y, float z, float *pose) {\n"
            "    g3d_m44 projection;\n    g3d_m43 model;\n"
            "    g3d_perspective(projection, 45.0f, 640.0f / 480.0f, 1.0f, 200.0f);\n"
            "    g3d_identity(model);\n    g3d_rotate(model, degrees, x, y, z);\n    g3d_pose(pose, projection, model);\n}\n"
            "double g3d_sine(double x) { return g3d_sin(x); }\n", encoding="utf-8", newline="\n")
        zig = find_zig()
        obj, dll = source.with_suffix(".obj"), source.with_suffix(".dll")
        subprocess.run([zig, "clang", "--target=x86_64-pc-windows-msvc", "-ffreestanding", "-fno-builtin",
                        "-fno-stack-protector", "-nostdinc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                        "-I", str(ROOT / "include"), "-I", str(ROOT / "apps/cube3d"), "-c", str(source),
                        "-o", str(obj)], check=True)
        subprocess.run([zig, "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64", "/out:" + str(dll),
                        "/export:g3d_check", "/export:g3d_axis", "/export:g3d_sine", str(obj)], check=True)
        cls.math = ctypes.CDLL(str(dll))
        cls.math.g3d_check.argtypes = [ctypes.c_float, ctypes.c_void_p]
        cls.math.g3d_axis.argtypes = [ctypes.c_float] * 4 + [ctypes.c_void_p]
        cls.math.g3d_sine.argtypes, cls.math.g3d_sine.restype = [ctypes.c_double], ctypes.c_double

    def pose(self, degrees):
        out = (ctypes.c_float * 32)()
        self.math.g3d_check(degrees, out)
        return list(out)

    def test_the_poses_of_the_example(self):
        """Its turns 660, 12060 and 24060: 6.6, 120.6 and 240.6 degrees."""
        for name, degrees in (("pose_a", 6.6), ("pose_b", 120.6), ("pose_c", 240.6)):
            theirs = struct.unpack("=32f", bytes.fromhex(SCENE_DATA[name]))
            self.assertTrue(close(self.pose(degrees), theirs), (name, self.pose(degrees), theirs))

    def test_the_sine(self):
        import math
        for i in range(-2000, 2001):
            x = i * 0.0137
            self.assertAlmostEqual(self.math.g3d_sine(x), math.sin(x), delta=1e-9)

    def test_a_turn_around_one_axis_is_a_turn(self):
        import math
        for axis in ((1, 0, 0), (0, 1, 0), (0, 0, 1), (-1, 0, 0), (0, -1, 0), (0, 0, -1)):
            out = (ctypes.c_float * 32)()
            self.math.g3d_axis(30.0, *axis, out)
            world = [list(out)[16 + 4 * i:19 + 4 * i] for i in range(3)]
            general = (ctypes.c_float * 32)()
            # The same turn by the general way: an axis that is not exactly one of the three.
            self.math.g3d_axis(30.0, axis[0] or 1e-7, axis[1] or 1e-7, axis[2] or 1e-7, general)
            other = [list(general)[16 + 4 * i:19 + 4 * i] for i in range(3)]
            for a, b in zip(world, other):
                self.assertTrue(close(a, b, 1e-5), (axis, world, other))
            self.assertAlmostEqual(sum(world[i][i] for i in range(3)), 1 + 2 * math.cos(math.radians(30)), places=5)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class GardeTests(unittest.TestCase):
    """apps/garde compiled for the PC against the fake kernel: its text and
    its buttons. What it tries against the kernel is left out of the PC
    build: that only means something on the console."""

    @classmethod
    def setUpClass(cls):
        cls.program = compile_program("garde")

    def play(self, script):
        kernel = FakeKernel(script)
        result = self.program.xo_app_test_entry(ctypes.byref(kernel.api))
        self.assertEqual(kernel.violations, 0)
        self.assertEqual((kernel.graphics, kernel.presents), (False, 0))    # Text only.
        return result, kernel

    def test_it_says_what_it_is_and_leaves_on_b(self):
        result, kernel = self.play([(1, A), (1, 0), (1, 0), (1, B)])        # The A that launched it does not count.
        lines = kernel.lines()
        self.assertEqual(lines[0], "GARDE : UN PROGRAMME SANS DROITS")
        self.assertEqual(lines[4], "A     : ECRIRE DANS LE NOYAU")
        self.assertEqual(lines[10], "B     : QUITTER")
        self.assertEqual(lines[14], "REGISTRES DE CALCUL : PAS REGARDES ICI")
        self.assertEqual(lines[16], "")                                     # Nothing was tried.
        self.assertEqual(lines[19], "EN ROUTE DEPUIS 0 S")
        self.assertEqual(result, 0)
        self.assertTrue(all(len(line) <= 64 for line in lines))

    def test_each_button_names_what_it_tries(self):
        for button, name in ((A, "ECRITURE DANS LE NOYAU"), (X, "LECTURE DU NOYAU"), (0x8000, "INSTRUCTION RESERVEE"),
                             (0x0200, "CALCUL VECTORIEL")):
            result, kernel = self.play([(1, 0), (1, button), (1, 0), (1, B)])
            self.assertEqual(kernel.lines()[16], name + " : PAS TENTE ICI.")
        result, kernel = self.play([(1, 0), (1, LB), (1, 0), (1, B)])
        self.assertEqual(kernel.lines()[16], "BOUCLE SANS FIN...")
        result, kernel = self.play([(1, 0), (1, START), (1, 0), (1, B)])
        self.assertEqual(kernel.lines()[16], "MEMOIRE : LE NOYAU N'EN PRETE PAS.")

    def test_it_uses_the_memory_it_borrows_and_gives_it_back(self):
        block = (ctypes.c_uint32 * 0x8000)()
        given = []

        class Lending(FakeKernel):
            def memory_take(self, size):
                assert size == ctypes.sizeof(block)
                return ctypes.addressof(block)

            def memory_give(self, base): given.append(base)

        for first, said in ((0, "MEMOIRE PRETEE : BONNE"), (1, "MEMOIRE PRETEE : FAUSSE")):
            ctypes.memset(block, 0, ctypes.sizeof(block))
            block[0x7fff] = first                                           # Not full of zeros: it must notice.
            kernel = Lending([(1, 0), (1, START), (1, 0), (1, B)])
            self.program.xo_app_test_entry(ctypes.byref(kernel.api))
            self.assertEqual((kernel.lines()[16], kernel.violations), (said, 0))
            self.assertEqual(block[0x7fff], (0x7fff * 0x01000193 + 1) & 0xffffffff)
        self.assertEqual(given, [ctypes.addressof(block)] * 2)

    def test_its_result_is_the_seconds_it_ran(self):
        result, kernel = self.play([(1, 0)] * 160 + [(1, B)])              # 20 ms a turn.
        self.assertEqual(result, 3)
        self.assertEqual(kernel.lines()[19], "EN ROUTE DEPUIS 3 S")


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class TachesTests(unittest.TestCase):
    """apps/taches compiled for the PC: its text, its buttons, how it shares
    its calculation and what it checks. Its tasks run one after the other
    here, and what it tries against the kernel is left out."""

    @classmethod
    def setUpClass(cls):
        cls.program = compile_program("taches")

    class Kernel(FakeKernel):
        """Time passes, and memory can be had."""

        def __init__(self, script, tasks):
            super().__init__(script, tasks=tasks)
            self.block = (ctypes.c_uint32 * 0xc000)()
            self.taken, self.given = [], []

        def uptime_ms(self):
            self.time += 10
            return self.time

        def memory_take(self, size):
            self.taken.append(size)
            return ctypes.addressof(self.block)

        def memory_give(self, base): self.given.append(base)

    def play(self, script, tasks=3, kind=None):
        kernel = (kind or self.Kernel)(script, tasks)
        result = self.program.xo_app_test_entry(ctypes.byref(kernel.api))
        self.assertEqual((kernel.violations, kernel.graphics), (0, False))
        self.assertEqual(len(kernel.taken), len(kernel.given))
        self.assertTrue(all(len(line) <= 64 for line in kernel.lines()))
        return result, kernel

    def test_it_says_what_it_is_and_leaves_on_b(self):
        result, kernel = self.play([(1, A), (1, 0), (1, B)])                # The A that launched it does not count.
        lines = kernel.lines()
        self.assertEqual((result, kernel.handed), (0, 0))
        self.assertEqual(lines[0], "TACHES : UN PROGRAMME SUR PLUSIEURS FILS")
        self.assertEqual(lines[2], "TACHES DONNEES PAR LE NOYAU, EN PLUS DU PROGRAMME : 3")
        self.assertEqual(lines[10], "B     : QUITTER")

    def test_the_calculation_is_the_same_however_it_is_shared(self):
        result, kernel = self.play([(1, 0), (1, A), (1, 0), (1, B)])
        lines = kernel.lines()
        self.assertEqual(lines[16], "1 FIL  : 10 MS, RESULTAT BON")
        for row, threads in ((17, 2), (18, 3), (19, 4)):
            self.assertEqual(lines[row], "%d FILS : 10 MS, 1,00 FOIS PLUS VITE, RESULTAT BON" % threads)
        self.assertEqual(lines[20], "MEMOIRE REMPLIE PAR LES TACHES, RELUE PAR LE PROGRAMME : OUI")
        self.assertEqual(lines[21], "SERVICES REFUSES PENDANT UNE TACHE : PAS REGARDE ICI")
        self.assertEqual(kernel.handed, 1 + 2 + 3 + 3 + 1)                  # The calculation, the memory, the last.
        self.assertEqual(kernel.task_results, {})                           # Every one was waited for.
        self.assertEqual(kernel.taken, [0x30000, 1, 1])

    def test_fewer_threads_or_none_is_no_trouble(self):
        result, kernel = self.play([(1, 0), (1, A), (1, 0), (1, B)], tasks=1)
        self.assertEqual([line[:6] for line in kernel.lines()[16:19]], ["1 FIL ", "2 FILS", ""])
        self.assertEqual(kernel.lines()[20][-5:], ": OUI")
        result, kernel = self.play([(1, 0), (1, A), (1, 0), (1, B)], tasks=0)
        self.assertEqual(kernel.lines()[16], "1 FIL  : 10 MS, RESULTAT BON")
        self.assertEqual(kernel.lines()[17], "")
        self.assertEqual(kernel.lines()[20], "LE NOYAU N'A DONNE AUCUNE TACHE : RIEN D'AUTRE A ESSAYER.")

    def test_a_wrong_result_is_seen(self):
        class Wrong(self.Kernel):
            def task_wait(self, task): return super().task_wait(task) ^ 1
        result, kernel = self.play([(1, 0), (1, A), (1, 0), (1, B)], kind=Wrong)
        lines = kernel.lines()
        self.assertTrue(lines[16].endswith("RESULTAT BON"))                 # No task in this one.
        for row in (17, 18, 19): self.assertTrue(lines[row].endswith("RESULTAT FAUX"), lines[row])
        self.assertTrue(lines[20].endswith(": NON"))

    def test_memory_filled_wrongly_is_seen(self):
        class Wrong(self.Kernel):
            def task_wait(self, task):
                if self.taken: self.block[0x4000 * task - 1] ^= 1            # A block's last word.
                return super().task_wait(task)
        result, kernel = self.play([(1, 0), (1, A), (1, 0), (1, B)], kind=Wrong)
        self.assertTrue(kernel.lines()[19].endswith("RESULTAT BON"))
        self.assertTrue(kernel.lines()[20].endswith(": NON"))

    def test_each_button_names_what_it_tries(self):
        for button, name in ((0x8000, "ECRITURE DANS LE NOYAU"), (X, "MEMOIRE RENDUE RELUE"), (START, "PILE DEPASSEE"),
                             (LB, "TACHE SANS FIN")):
            result, kernel = self.play([(1, 0), (1, button), (1, 0), (1, B)])
            self.assertEqual(kernel.lines()[20], name + " : PAS TENTE ICI.")
            self.assertEqual((result, kernel.task_results), (0, {}))
            result, kernel = self.play([(1, 0), (1, button), (1, 0), (1, B)], tasks=0)
            self.assertIn(kernel.lines()[20], ("LE NOYAU N'A PAS DONNE DE TACHE.",
                                               "PAS DE MEMOIRE OU PAS DE TACHE : RIEN ESSAYE."))

    def test_it_can_leave_with_a_task_still_there(self):
        result, kernel = self.play([(1, 0), (1, 0x0200)])                   # RB
        self.assertEqual((result, list(kernel.task_results)), (4321, [1]))
        result, kernel = self.play([(1, 0), (1, 0x0200), (1, 0), (1, B)], tasks=0)
        self.assertEqual((result, kernel.lines()[20]), (0, "LE NOYAU N'A PAS DONNE DE TACHE."))


if __name__ == "__main__":
    unittest.main()

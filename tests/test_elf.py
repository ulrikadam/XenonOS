import struct
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from verify_elf import verify


class ElfTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.original = (ROOT / "build/xenon.elf").read_bytes()
        cls.phoff = struct.unpack_from(">I", cls.original, 28)[0]

    def reject(self, offset, value, fmt=">I"):
        mutated = bytearray(self.original)
        struct.pack_into(fmt, mutated, offset, value)
        with self.assertRaises(ValueError):
            verify(mutated)

    def test_valid(self):
        self.assertEqual(verify(self.original)["entry"], 0x100000)

    def test_wrong_class(self):
        self.reject(4, 2, "B")

    def test_wrong_endian(self):
        self.reject(5, 1, "B")

    def test_wrong_architecture(self):
        self.reject(18, 62, ">H")

    def test_wrong_entry(self):
        self.reject(24, 0x80000000)

    def test_truncated_headers(self):
        for size in (0, 4, 51, 80):
            with self.subTest(size=size), self.assertRaises(ValueError):
                verify(self.original[:size])

    def test_truncated_segment(self):
        self.reject(self.phoff + 4, len(self.original) - 1)

    def test_filesize_larger_than_memory(self):
        self.reject(self.phoff + 20, 1)

    def test_mmio_load_address(self):
        self.reject(self.phoff + 12, 0xea001000)

    def test_writable_code(self):
        self.reject(self.phoff + 24, 7)

    def test_dynamic_segment(self):
        self.reject(self.phoff, 2)

    def test_bad_alignment(self):
        self.reject(self.phoff + 28, 3)

    def test_overlapping_segments(self):
        data = bytearray(self.original)
        struct.pack_into(">II", data, self.phoff + 32 + 8, 0x100000, 0x100000)
        with self.assertRaises(ValueError):
            verify(data)

    def test_argv_code_collision(self):
        off = struct.unpack_from(">I", self.original, self.phoff + 4)[0]
        self.reject(off + 8, 0x60000000)

    def test_secondary_entry_missing(self):
        off = struct.unpack_from(">I", self.original, self.phoff + 4)[0]
        self.reject(off + 0x60, 0)

    def test_loader_copy_model(self):
        # Model the pinned loader's PT_LOAD zero/copy, not CPU emulation.
        report = verify(self.original)
        ram = bytearray(b"\xa5") * 0x200000
        for segment in report["segments"]:
            p, m, f, o = (segment[k] for k in ("address", "memory_size", "file_size", "offset"))
            ram[p:p + m] = bytes(m)
            ram[p:p + f] = self.original[o:o + f]
        symbols = report["symbols"]
        self.assertTrue(all(x == 0 for x in ram[symbols["__bss_start"]:symbols["__stack_top"]]))
        self.assertEqual(ram[0x100004:0x100008], b"_arg")
        # XeLL overwrites these 12 bytes; both branch entries must survive.
        first, secondary = ram[0x100000:0x100004], ram[0x100060:0x100064]
        ram[0x100008:0x100014] = struct.pack(">III", 0x5f617267, 0, 0)
        self.assertEqual(ram[0x100000:0x100004], first)
        self.assertEqual(ram[0x100060:0x100064], secondary)


if __name__ == "__main__":
    unittest.main()

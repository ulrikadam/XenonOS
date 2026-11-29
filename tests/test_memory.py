"""Execute the real C primitives on Windows x64, without a C runtime/SDK.
Does not test PowerPC instructions or Xbox hardware.
"""
import ctypes
import os
from pathlib import Path
import random
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig


@unittest.skipUnless(os.name == "nt", "native harness currently targets Windows x64")
class MemoryTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        zig = find_zig()
        out = ROOT / "build/host-tests"
        out.mkdir(parents=True, exist_ok=True)
        obj, dll = out / "memory.obj", out / "memory.dll"
        subprocess.run([zig, "clang", "--target=x86_64-pc-windows-msvc", "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-nostdinc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT / "include"), "-c", str(ROOT / "kernel/memory.c"), "-o", str(obj)], check=True)
        subprocess.run([zig, "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64", "/out:" + str(dll), "/export:xo_fill", "/export:xo_copy", "/export:xo_checksum", "/export:xo_selftest", str(obj)], check=True)
        cls.lib = ctypes.CDLL(str(dll))
        cls.lib.xo_fill.argtypes = [ctypes.c_void_p, ctypes.c_ubyte, ctypes.c_uint32]
        cls.lib.xo_fill.restype = ctypes.c_void_p
        cls.lib.xo_copy.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32]
        cls.lib.xo_copy.restype = ctypes.c_void_p
        cls.lib.xo_checksum.argtypes = [ctypes.c_void_p, ctypes.c_uint32]
        cls.lib.xo_checksum.restype = ctypes.c_uint32
        cls.lib.xo_selftest.restype = ctypes.c_uint32

    def test_boot_selftest(self):
        self.assertEqual(self.lib.xo_selftest(), 0)

    def test_fill_boundaries(self):
        for count in (0, 1, 7, 128, 4096):
            data = (ctypes.c_ubyte * (count + 2))(*([0xa5] * (count + 2)))
            ptr = ctypes.addressof(data) + 1
            self.assertEqual(self.lib.xo_fill(ptr, 0x37, count), ptr)
            self.assertEqual(bytes(data), b"\xa5" + b"\x37" * count + b"\xa5")

    def test_copy_and_checksum_randomized(self):
        rng = random.Random(360)
        for count in (0, 1, 3, 16, 127, 256, 4096):
            expected = bytes(rng.randrange(256) for _ in range(count))
            src = ctypes.create_string_buffer(expected)
            dst = (ctypes.c_ubyte * (count + 2))(*([0xa5] * (count + 2)))
            ptr = ctypes.addressof(dst) + 1
            self.assertEqual(self.lib.xo_copy(ptr, src, count), ptr)
            self.assertEqual(bytes(dst), b"\xa5" + expected + b"\xa5")
            oracle = 2166136261
            for value in expected:
                oracle = ((oracle ^ value) * 16777619) & 0xffffffff
            self.assertEqual(self.lib.xo_checksum(ptr, count), oracle)


if __name__ == "__main__":
    unittest.main()

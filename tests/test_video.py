import ctypes
import os
import unittest
from native_video import Config, load_renderer, reference_index, snapshot


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class VideoTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def valid(self, width=640, height=480, pitch=640):
        s, c = snapshot(width, height, pitch), Config()
        self.assertEqual(self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)), 0)
        return c

    def test_modes(self):
        for w, h, p in ((320, 240, 320), (640, 480, 640), (1280, 720, 1280),
                        (1920, 1080, 1920), (1360, 768, 1376), (1920, 1200, 2048)):
            with self.subTest(mode=(w, h, p)):
                c = self.valid(w, h, p)
                self.assertEqual(c.bytes, p * ((h + 31) // 32 * 32) * 4)
                self.assertLessEqual(c.base + c.bytes, 0x20000000)

    def test_wrong_scanout(self):
        for field, value in (("enable", 0), ("enable", 3), ("control", 0),
                             ("control", 0xffffffff), ("offset_x", 1), ("offset_y", 1),
                             ("start_x", 1), ("start_y", 1)):
            s, c = snapshot(), Config(1, 2, 3, 4, 5)
            setattr(s, field, value)
            self.assertNotEqual(self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)), 0)
            self.assertEqual(bytes(c), bytes(ctypes.sizeof(c)))

    def test_reject_addresses(self):
        for base in (0, 0x100000, 0x1e000004, 0x1ffffffc, 0xea001000, 0xffffffff):
            s, c = snapshot(), Config()
            s.base = base
            self.assertNotEqual(self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)), 0)

    def test_reject_sizes(self):
        for field, value in (("width", 0), ("width", 319), ("width", 1921),
                             ("height", 0), ("height", 1201), ("height", 0xffffffff),
                             ("pitch", 639), ("pitch", 641), ("pitch", 4096)):
            s, c = snapshot(), Config()
            setattr(s, field, value)
            self.assertNotEqual(self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)), 0)

    def test_tile_is_bijection(self):
        offsets = {self.lib.xo_video_offset(x, y, 640) for y in range(32) for x in range(32)}
        self.assertEqual(offsets, set(range(1024)))

    def test_tile_edges_and_bit_order(self):
        for pitch in (640, 1280, 1920, 2048):
            for y in (0, 1, 7, 8, 15, 16, 31, 32, 63, 719):
                for x in (0, 1, 3, 4, 15, 16, 31, 32, 63, pitch - 1):
                    self.assertEqual(self.lib.xo_video_offset(x, y, pitch), reference_index(x, y, pitch))

    def test_check_rejects_forged_or_short(self):
        c = self.valid()
        self.assertEqual(self.lib.xo_video_check(ctypes.byref(c), c.bytes), 0)
        self.assertNotEqual(self.lib.xo_video_check(ctypes.byref(c), c.bytes - 4), 0)
        self.assertNotEqual(self.lib.xo_video_check(None, c.bytes), 0)
        c.bytes += 4
        self.assertNotEqual(self.lib.xo_video_check(ctypes.byref(c), c.bytes), 0)
        c = self.valid()
        c.base += 0x1000
        self.assertNotEqual(self.lib.xo_video_check(ctypes.byref(c), c.bytes), 0)

if __name__ == "__main__":
    unittest.main()

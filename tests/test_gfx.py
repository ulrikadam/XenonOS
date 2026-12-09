"""Execute the real pixel-graphics code on Windows x64. The framebuffer is
ordinary PC memory, read back through the independent tile formula of
tests/native_video.py: no GPU, cache or PowerPC behaviour is involved.
"""
import ctypes
import os
from pathlib import Path
import random
import unittest
from native_video import (BACKGROUND, Config, load_renderer, reference_index, screen_text, snapshot)


def stored(rgb):
    """Framebuffer word for a 0x00RRGGBB colour (bytes B, G, R, 0)."""
    return ((rgb & 0xff) << 24) | ((rgb & 0xff00) << 8) | ((rgb & 0xff0000) >> 8)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class GfxTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def start(self, width=640, height=480, pitch=640):
        s, c = snapshot(width, height, pitch), Config()
        self.assertEqual(self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)), 0)
        self.config, self.words = c, c.bytes // 4
        self.raw = (ctypes.c_uint32 * (self.words + 2))()
        self.raw[0] = self.raw[-1] = 0xdeadbeef
        self.buf = ctypes.cast(ctypes.byref(self.raw, 4), ctypes.POINTER(ctypes.c_uint32))
        self.assertEqual(self.lib.xo_gfx_begin(ctypes.byref(c), self.buf, c.bytes), 0)
        self.lib.xo_gfx_clear(0x102030)
        self.model = [[0x102030] * width for _ in range(height)]
        return c

    def tearDown(self):
        self.lib.xo_gfx_stop()

    def check(self):
        """Every visible pixel equals the model; guard words are intact."""
        c = self.config
        self.assertEqual((self.raw[0], self.raw[-1]), (0xdeadbeef, 0xdeadbeef))
        data = self.raw[1:-1]
        for y in range(c.height):
            row = self.model[y]
            for x in range(c.width):
                if data[reference_index(x, y, c.pitch)] != stored(row[x]):
                    self.fail("pixel (%d, %d) differs" % (x, y))

    def model_fill(self, x, y, w, h, rgb):
        c = self.config
        for py in range(y, min(y + h, c.height)):
            for px in range(x, min(x + w, c.width)):
                self.model[py][px] = rgb

    def dirty(self):
        offset, size = ctypes.c_uint32(), ctypes.c_uint32()
        if not self.lib.xo_gfx_dirty(ctypes.byref(offset), ctypes.byref(size)): return None
        return offset.value, size.value

    def test_clear_covers_the_whole_reservation(self):
        c = self.start()
        self.assertEqual(set(self.raw[1:-1]), {stored(0x102030)})
        self.assertEqual(self.dirty(), (0, c.pitch * 32 * 4 * ((c.height + 31) // 32)))
        self.assertIsNone(self.dirty())                             # Reported once.

    def test_rectangles_of_every_kind(self):
        self.start()
        cases = [(0, 0, 32, 32), (32, 64, 96, 64), (5, 7, 1, 1), (31, 31, 2, 2), (10, 10, 300, 200),
                 (0, 0, 640, 480), (639, 479, 1, 1), (600, 440, 500, 500), (33, 0, 30, 480),
                 (0, 100, 640, 1), (64, 64, 32, 31), (64, 64, 31, 32)]
        for i, (x, y, w, h) in enumerate(cases):
            rgb = 0x010203 * (i + 1) & 0xffffff
            self.lib.xo_gfx_fill(x, y, w, h, rgb)
            self.model_fill(x, y, w, h, rgb)
        self.check()

    def test_random_rectangles_in_several_modes(self):
        rng = random.Random(2026)
        for width, height, pitch in ((320, 240, 320), (1280, 720, 1280), (1360, 768, 1376)):
            with self.subTest(mode=(width, height)):
                self.start(width, height, pitch)
                for _ in range(60):
                    x, y = rng.randrange(-40, width + 40), rng.randrange(-40, height + 40)
                    w, h = rng.choice((1, 3, 32, 64, 100, 333)), rng.choice((1, 2, 32, 96, 150))
                    rgb = rng.randrange(1 << 24)
                    self.lib.xo_gfx_fill(x & 0xffffffff, y & 0xffffffff, w, h, rgb)
                    if x >= 0 and y >= 0: self.model_fill(x, y, w, h, rgb)   # Negative = huge: ignored.
                self.check()

    def test_clipping_and_overflowing_arguments(self):
        self.start()
        self.dirty()                                                 # Forget the initial clear.
        for x, y, w, h in ((640, 0, 10, 10), (0, 480, 10, 10), (0xffffffff, 0, 5, 5), (0, 0, 0, 5),
                           (0, 0, 5, 0), (0x80000000, 0x80000000, 0xffffffff, 0xffffffff)):
            self.lib.xo_gfx_fill(x, y, w, h, 0xffffff)
        self.assertIsNone(self.dirty())                              # Nothing to publish.
        self.check()                                                 # Nothing changed.
        self.lib.xo_gfx_fill(630, 470, 0xffffffff, 0xffffffff, 0x00ff00)
        self.model_fill(630, 470, 10, 10, 0x00ff00)
        self.check()

    def test_dirty_range_covers_exactly_the_touched_tile_rows(self):
        c = self.start()
        self.dirty()
        row = c.pitch * 32 * 4
        for (x, y, w, h), expected in (((0, 0, 1, 1), (0, row)), ((100, 31, 5, 2), (0, 2 * row)),
                                       ((0, 64, 640, 32), (2 * row, row)),
                                       ((7, 200, 3, 250), (6 * row, 9 * row))):
            self.lib.xo_gfx_fill(x, y, w, h, 0xabcdef)
            self.assertEqual(self.dirty(), expected)
            self.assertEqual(expected[0] % 128, 0)
            self.assertEqual(expected[1] % 128, 0)
        # Several drawings between two presents are merged into one range.
        self.lib.xo_gfx_fill(0, 40, 4, 4, 0)
        self.lib.xo_gfx_fill(0, 300, 4, 4, 0)
        self.assertEqual(self.dirty(), (row, 9 * row))
        # Every changed word lies inside the reported range.
        before = list(self.raw[1:-1])
        self.lib.xo_gfx_fill(50, 130, 70, 20, 0x123456)
        offset, size = self.dirty()
        changed = [i for i in range(self.words) if self.raw[1 + i] != before[i]]
        self.assertTrue(changed)
        self.assertTrue(all(offset <= i * 4 < offset + size for i in changed))

    def test_blit_copies_an_image(self):
        self.start()
        width, height = 37, 45
        image = (ctypes.c_uint32 * (width * height))(*[(x * 5 << 16 | y * 5 << 8 | (x ^ y)) & 0xffffff
                                                       for y in range(height) for x in range(width)])
        for x, y in ((0, 0), (20, 50), (620, 460), (300, 17)):
            self.lib.xo_gfx_blit(x, y, width, height, image)
            for py in range(height):
                for px in range(width):
                    if x + px < 640 and y + py < 480:
                        self.model[y + py][x + px] = image[py * width + px]
        self.check()
        self.lib.xo_gfx_blit(0, 0, width, height, None)             # Ignored.
        self.lib.xo_gfx_blit(700, 0, width, height, image)
        self.check()

    # V1.23.1 (the user's "les vidéos doivent être très fluides"): the copy goes four points at a time;
    # every start and width, and a word's unused byte left out as before.
    def test_every_start_and_width(self):
        self.start()
        rng = random.Random(3)
        for x in (0, 1, 2, 3, 29, 30, 31, 32, 33, 61, 300, 636, 637, 638, 639):
            for width in (1, 2, 3, 4, 5, 7, 8, 9, 31, 32, 33, 64, 65):
                y, height = rng.randrange(0, 470), rng.randrange(1, 5)
                image = (ctypes.c_uint32 * (width * height))(*[rng.getrandbits(32) for _ in range(width * height)])
                self.lib.xo_gfx_blit(x, y, width, height, image)
                for py in range(height):
                    for px in range(width):
                        if x + px < 640 and y + py < 480:
                            self.model[y + py][x + px] = image[py * width + px] & 0xffffff
        self.check()

    def test_a_whole_picture(self):
        self.start()
        rng = random.Random(4)
        image = (ctypes.c_uint32 * (640 * 480))(*[rng.getrandbits(32) for _ in range(640 * 480)])
        self.lib.xo_gfx_blit(0, 0, 640, 480, image)
        for py in range(480):
            self.model[py] = [image[py * 640 + px] & 0xffffff for px in range(640)]
        self.check()

    def test_the_table_is_checked_not_trusted(self):
        source = (Path(__file__).resolve().parents[1] / "kernel/gfx.c").read_text(encoding="utf-8")
        self.assertIn("if (g.place[i + k] != g.place[i] + k) g.fours = 0;", source)
        self.assertIn("if (g.fours) {", source)

    def test_text_is_drawn_inside_its_cells(self):
        c = self.start()
        self.dirty()
        self.lib.xo_gfx_text(40, 100, 3, 0xffffff, 0x000080, b"SCORE 042")
        data = self.raw[1:-1]
        colors = set()
        for y in range(c.height):
            for x in range(c.width):
                value = data[reference_index(x, y, c.pitch)]
                inside = 40 <= x < 40 + 9 * 18 and 100 <= y < 100 + 27
                if inside: colors.add(value)
                else: self.assertEqual(value, stored(0x102030))     # Nothing outside the cells.
        self.assertEqual(colors, {stored(0xffffff), stored(0x000080)})
        self.assertEqual(self.dirty(), (3 * c.pitch * 128, c.pitch * 128))
        before = list(self.raw)
        for args in ((0, 0, 0, 1, 2, b"X"), (0, 0, 9, 1, 2, b"X"), (0, 480, 2, 1, 2, b"X"),
                     (640, 0, 2, 1, 2, b"X"), (0, 0, 2, 1, 2, None), (0, 0, 2, 1, 2, b"")):
            self.lib.xo_gfx_text(*args)
        self.assertEqual(list(self.raw), before)
        self.lib.xo_gfx_text(630, 470, 8, 0xffffff, 0, b"CLIPPED TEXT")   # Clipped, no overrun.
        self.assertEqual((self.raw[0], self.raw[-1]), (0xdeadbeef, 0xdeadbeef))

    def test_nothing_is_drawn_when_not_started(self):
        self.start()
        self.lib.xo_gfx_stop()
        self.assertEqual(self.lib.xo_gfx_active(), 0)
        before = list(self.raw)
        self.lib.xo_gfx_clear(0xffffff)
        self.lib.xo_gfx_fill(0, 0, 100, 100, 0xffffff)
        self.lib.xo_gfx_text(0, 0, 2, 0xffffff, 0, b"X")
        self.lib.xo_gfx_blit(0, 0, 1, 1, (ctypes.c_uint32 * 1)(0xffffff))
        self.assertEqual(list(self.raw), before)
        self.assertIsNone(self.dirty())
        small = (ctypes.c_uint32 * 4)()
        self.assertNotEqual(self.lib.xo_gfx_begin(ctypes.byref(self.config), small, 16), 0)
        self.assertNotEqual(self.lib.xo_gfx_begin(ctypes.byref(self.config), None, self.config.bytes), 0)
        self.assertNotEqual(self.lib.xo_gfx_begin(None, self.buf, self.config.bytes), 0)
        self.assertEqual(self.lib.xo_gfx_active(), 0)

    def test_console_is_held_then_repainted(self):
        c = self.start()
        self.lib.xo_gfx_stop()
        self.assertEqual(self.lib.xo_console_init(ctypes.byref(c), self.buf, c.bytes, BACKGROUND), 0)
        self.lib.xo_console_puts(b"MENU PRINCIPAL\nLIGNE DEUX\n")
        self.lib.xo_console_status(b"SECONDES 00001", 0)
        self.lib.xo_console_take_dirty()
        # A program takes the screen: the console records text without drawing.
        self.lib.xo_console_hold(1)
        self.assertEqual(self.lib.xo_gfx_begin(ctypes.byref(c), self.buf, c.bytes), 0)
        self.lib.xo_gfx_clear(0xff0000)
        picture = list(self.raw)
        self.lib.xo_console_puts(b"MESSAGE PENDANT LE JEU\n")
        self.lib.xo_console_status(b"SECONDES 00002", 0)
        self.assertEqual(list(self.raw), picture)
        self.assertEqual(self.lib.xo_console_take_dirty(), 0)
        self.lib.xo_gfx_stop()
        self.lib.xo_console_hold(0)
        self.assertEqual(self.lib.xo_console_take_dirty(), 1)
        after = list(self.raw)
        self.assertEqual(screen_text(self.lib)[:3], ["MENU PRINCIPAL", "LIGNE DEUX", "MESSAGE PENDANT LE JEU"])
        # Same pixels as a console that was never covered by graphics.
        self.assertEqual(self.lib.xo_console_init(ctypes.byref(c), self.buf, c.bytes, BACKGROUND), 0)
        self.lib.xo_console_puts(b"MENU PRINCIPAL\nLIGNE DEUX\nMESSAGE PENDANT LE JEU\n")
        self.lib.xo_console_status(b"SECONDES 00002", 0)
        self.assertEqual(list(self.raw), after)
        self.lib.xo_console_hold(0)                                 # Releasing twice is harmless.
        self.assertEqual(list(self.raw), after)


if __name__ == "__main__":
    unittest.main()

"""Draws the text pages in the launcher's look on Windows x64 and reads the
image back. This proves where things are drawn and what a change redraws;
how it looks on a television is for the eye to judge (docs/images/page.png
is the same drawing).
"""
import ctypes
import os
import unittest
from native_video import BACKGROUND, Config, load_renderer, snapshot, untile

BACK, BAR, CHOSEN, WHITE = 0x0b1026, 0x141c3a, 0x2f6fed, 0xffffff


def rgb(word):
    return ((word >> 8) & 255) << 16 | ((word >> 16) & 255) << 8 | ((word >> 24) & 255)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class SkinTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def start(self, width=1280, height=720):
        s, c = snapshot(width, height, width), Config()
        self.assertEqual(self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)), 0)
        words = c.bytes // 4
        # The console keeps its own (unseen) image; the page is drawn in another.
        self.text_image = (ctypes.c_uint32 * words)()
        self.assertEqual(self.lib.xo_console_init(ctypes.byref(c), self.text_image, c.bytes, BACKGROUND), 0)
        self.lib.xo_console_hold(1)
        self.raw = (ctypes.c_uint32 * (words + 2))()
        self.raw[0] = self.raw[words + 1] = 0xdeadbeef
        self.config = c
        self.assertEqual(self.lib.xo_gfx_begin(ctypes.byref(c), ctypes.byref(self.raw, 4), c.bytes), 0)
        self.lib.xo_skin_forget()
        left, top, scale = ctypes.c_uint32(), ctypes.c_uint32(), ctypes.c_uint32()
        self.assertEqual(self.lib.xo_console_place(ctypes.byref(left), ctypes.byref(top), ctypes.byref(scale)), 1)
        self.left, self.top, self.scale = left.value, top.value, scale.value
        self.line, self.wide = 9 * scale.value, 6 * scale.value
        return c

    def tearDown(self):
        if getattr(self, "raw", None) is not None:
            self.assertEqual((self.raw[0], self.raw[len(self.raw) - 1]), (0xdeadbeef, 0xdeadbeef))
        self.lib.xo_gfx_stop()
        self.lib.xo_console_hold(0)

    def show(self):
        return self.lib.xo_skin_show(self.config.width, self.config.height)

    def image(self):
        return [[rgb(word) for word in row] for row in untile(self.config, list(self.raw)[1:-1])]

    def page(self):
        self.lib.xo_console_home()
        self.lib.xo_console_color(1)
        self.lib.xo_console_puts(b"FICHIERS DE LA CLE USB\n\n")
        self.lib.xo_console_color(5)
        self.lib.xo_console_puts(b"DOSSIER : RACINE DE LA CLE\n")
        self.lib.xo_console_color(1)
        self.lib.xo_console_puts(b"> premier.txt        12\n")
        self.lib.xo_console_color(0)
        self.lib.xo_console_puts(b"  second.txt         34\n")
        self.lib.xo_console_clear_below()

    def row_colours(self, image, row):
        y = self.top + row * self.line
        return set(c for line in image[y:y + self.line] for c in line)

    def test_bar_strip_and_choice_band(self):
        for width, height in ((1280, 720), (640, 480), (1920, 1080)):
            c = self.start(width, height)
            self.page()
            self.assertEqual(self.show(), 1)
            image = self.image()
            rows = self.lib.xo_console_rows()
            self.assertEqual(image[0][0], BAR)                      # Bar behind the two top rows...
            self.assertEqual(image[self.top + 2 * self.line - 1][0], BAR)
            self.assertEqual(image[self.top + 2 * self.line][0], BACK)
            self.assertEqual(image[height - 1][width - 1], BAR)     # ...strip behind the status row.
            self.assertEqual(image[self.top + rows * self.line][0], BAR)
            self.assertEqual(image[self.top + rows * self.line - 1][0], BACK)
            # The row that starts with ">" has the band, and only that one.
            banded = [row for row in range(rows) if CHOSEN in self.row_colours(image, row)]
            self.assertEqual(banded, [3], (width, banded))
            self.assertEqual(self.row_colours(image, 3) - {CHOSEN, BACK}, {WHITE})
            # The title is white on the bar.
            self.assertEqual(self.row_colours(image, 0), {BAR, WHITE})
            # An ordinary row keeps the colour the page gave it, on the background.
            self.assertEqual(len(self.row_colours(image, 4)), 2)
            self.assertIn(BACK, self.row_colours(image, 4))

    def test_characters_are_where_the_text_screen_has_them(self):
        self.start()
        self.page()
        self.show()
        image = self.image()
        # Row 4 is "  second.txt ...": two blank cells, then ink from the third on.
        y = self.top + 4 * self.line
        inked = sorted(set(x for line in image[y:y + self.line] for x, c in enumerate(line) if c != BACK))
        self.assertGreaterEqual(inked[0], self.left + 2 * self.wide)
        self.assertLess(inked[0], self.left + 3 * self.wide)
        self.assertLess(inked[-1], self.left + 23 * self.wide)

    def test_only_changed_rows_are_redrawn(self):
        self.start()
        self.page()
        self.assertEqual(self.show(), 1)
        self.assertEqual(self.show(), 0)                            # Nothing changed: nothing drawn.
        before = self.image()
        self.lib.xo_console_goto(4, 2)
        self.lib.xo_console_puts(b"S")
        self.assertEqual(self.show(), 1)
        after = self.image()
        changed = [y for y in range(len(before)) if before[y] != after[y]]
        y = self.top + 4 * self.line
        self.assertTrue(changed and y <= min(changed) and max(changed) < y + self.line)

    def test_moving_the_choice_moves_the_band(self):
        self.start()
        self.page()
        self.show()
        self.lib.xo_console_goto(3, 0)
        self.lib.xo_console_puts(b" ")
        self.lib.xo_console_goto(4, 0)
        self.lib.xo_console_puts(b">")
        self.assertEqual(self.show(), 1)
        image = self.image()
        rows = self.lib.xo_console_rows()
        self.assertEqual([row for row in range(rows) if CHOSEN in self.row_colours(image, row)], [4])

    def test_forgetting_redraws_everything(self):
        self.start()
        self.page()
        self.show()
        first = self.image()
        self.lib.xo_gfx_clear(0x123456)                             # The image was used for something else.
        self.assertEqual(self.show(), 0)                            # Not told: it believes its page is there.
        self.lib.xo_skin_forget()
        self.assertEqual(self.show(), 1)
        self.assertEqual(self.image(), first)

    def test_accents_and_the_status_row(self):
        self.start()
        self.page()
        self.lib.xo_console_status(b"SECONDES 00042", 5)
        self.lib.xo_console_goto(6, 0)
        self.lib.xo_console_puts("Cl\xe9 USB".encode("latin-1"))
        self.assertEqual(self.show(), 1)
        image = self.image()
        rows = self.lib.xo_console_rows()
        self.assertEqual(len(self.row_colours(image, rows)), 2)     # Status text on the strip.
        self.assertIn(BAR, self.row_colours(image, rows))
        self.assertEqual(len(self.row_colours(image, 6)), 2)

    def test_nothing_without_the_image(self):
        self.start()
        self.page()
        before = list(self.raw)
        self.lib.xo_gfx_stop()
        self.assertEqual(self.show(), 0)
        self.assertEqual(list(self.raw), before)


if __name__ == "__main__":
    unittest.main()

"""Draws the graphical main menu on Windows x64 and reads the image back.
This proves where things are drawn and what a move redraws; how it looks on
a television is for the eye to judge (docs/images/lanceur.png is the same
drawing, saved by scripts/captures.py).
"""
import ctypes
import os
import unittest
from native_video import (Config, MenuInfo, PadState, load_renderer, screen_text, snapshot, untile)

CHOSEN, TILE, BAR, BACK = 0x2f6fed, 0x1e2a52, 0x141c3a, 0x0b1026
ITEMS, ROWS, COLUMNS = 13, 3, 5
UP, DOWN, LEFT, RIGHT = 1, 2, 4, 8


def rgb(word):
    return ((word >> 8) & 255) << 16 | ((word >> 16) & 255) << 8 | ((word >> 24) & 255)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class LauncherTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def start(self, width=1280, height=720):
        s, c = snapshot(width, height, width), Config()
        self.assertEqual(self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)), 0)
        words = c.bytes // 4
        self.raw = (ctypes.c_uint32 * (words + 2))()
        self.raw[0] = self.raw[words + 1] = 0xdeadbeef
        self.config = c
        self.assertEqual(self.lib.xo_gfx_begin(ctypes.byref(c), ctypes.byref(self.raw, 4), c.bytes), 0)
        self.lib.xo_launcher_forget()
        return c

    def tearDown(self):
        if getattr(self, "raw", None) is not None:
            self.assertEqual((self.raw[0], self.raw[len(self.raw) - 1]), (0xdeadbeef, 0xdeadbeef))
        self.lib.xo_gfx_stop()

    def show(self, selection, status=b"M34", notice=b""):
        c = self.config
        return self.lib.xo_launcher_show(c.width, c.height, selection, status, notice)

    def image(self):
        return [[rgb(word) for word in row] for row in untile(self.config, list(self.raw)[1:-1])]

    def tile_box(self, index):
        """The rectangle of a tile, by the layout rule of docs/LANCEUR.md."""
        c = self.config
        scale = 3 if c.width >= 1920 else 2 if c.width >= 1280 else 1
        margin, gap, bar, strip = c.width // 32, c.width // 64, 27 * scale, 36 * scale
        width = (c.width - 2 * margin - (COLUMNS - 1) * gap) // COLUMNS
        top = bar + gap
        height = (c.height - strip - gap - top - (ROWS - 1) * gap) // ROWS
        x = margin + (index // ROWS) * (width + gap)
        y = top + (index % ROWS) * (height + gap)
        return x, y, width, height

    def chosen_tiles(self, image):
        found = []
        for index in range(ITEMS):
            x, y, w, h = self.tile_box(index)
            inside = [image[y + h // 8][x + w // 8], image[y + h - h // 8][x + w - w // 8]]
            self.assertIn(inside[0], (CHOSEN, TILE), index)
            self.assertEqual(inside[0], inside[1], index)
            if inside[0] == CHOSEN: found.append(index)
        return found

    def test_one_tile_is_chosen_and_it_is_the_right_one(self):
        for width, height in ((1280, 720), (640, 480), (1920, 1080)):
            self.start(width, height)
            for selection in (0, 4, 12):
                self.lib.xo_launcher_forget()
                self.assertEqual(self.show(selection), 1)
                image = self.image()
                self.assertEqual(self.chosen_tiles(image), [selection], (width, selection))
                # Tiles stay inside the image, between the bar and the strip.
                x, y, w, h = self.tile_box(ITEMS - 1)
                self.assertLessEqual(x + w, width - width // 32)
                self.assertLess(y + h, height - 36 * (3 if width >= 1920 else 2 if width >= 1280 else 1))
                self.assertEqual(image[0][0], BAR)
                self.assertEqual(image[height - 1][width - 1], BAR)
                self.assertEqual(image[y + h + 2][x + w + 2], BACK)

    def test_every_tile_has_its_icon_and_its_label(self):
        self.start()
        self.show(0)
        image = self.image()
        drawings = set()
        for index in range(1, ITEMS):                               # Tile 0 is the chosen one.
            x, y, w, h = self.tile_box(index)
            marks = frozenset((px - x, py - y) for py in range(y, y + h) for px in range(x, x + w)
                              if image[py][px] != TILE)
            self.assertGreater(len(marks), 400, index)              # Something is drawn there.
            self.assertNotIn(marks, drawings, index)                # And it is not another tile's.
            drawings.add(marks)
            # Nothing touches the edge of the tile: icon and label fit inside.
            self.assertTrue(all(2 <= mx < w - 2 and 2 <= my < h - 2 for mx, my in marks), index)

    def test_a_move_redraws_two_tiles_and_nothing_else(self):
        self.start()
        self.show(2)
        before = self.image()
        self.assertEqual(self.show(2), 0)                           # Nothing changed: nothing drawn.
        self.assertEqual(self.show(7), 1)
        after = self.image()
        self.assertEqual(self.chosen_tiles(after), [7])
        boxes = [self.tile_box(2), self.tile_box(7)]
        for y, (old, new) in enumerate(zip(before, after)):
            if old == new: continue
            for x in (i for i in range(len(old)) if old[i] != new[i]):
                self.assertTrue(any(bx <= x < bx + bw and by <= y < by + bh for bx, by, bw, bh in boxes), (x, y))

    def test_status_and_notice_have_their_own_places(self):
        c = self.start()
        self.show(0, b"M34   Wifi non connect\xe9", b"")
        before = self.image()
        self.assertEqual(self.show(0, b"M34   Wifi connect\xe9   61 \xb0C", b""), 1)
        middle = self.image()
        changed = [y for y in range(c.height) if before[y] != middle[y]]
        self.assertTrue(changed and max(changed) < 54)              # The bar only.
        self.assertEqual(self.show(0, b"M34   Wifi connect\xe9   61 \xb0C", b"MANETTE CONNECTEE"), 1)
        after = self.image()
        changed = [y for y in range(c.height) if middle[y] != after[y]]
        self.assertTrue(changed and min(changed) >= c.height - 72)  # The strip only.

    def test_long_texts_are_cut_not_spilled(self):
        c = self.start(640, 480)
        self.show(0, b"S" * 200, b"N" * 200)
        image = self.image()
        margin = c.width // 32
        for y in list(range(0, 27)) + list(range(c.height - 36, c.height)):
            self.assertEqual(image[y][c.width - 1], BAR)            # Nothing reaches the right edge.
            self.assertEqual(image[y][margin - 2], BAR)

    # ---- the system panel
    def panel(self, chosen, count=2):
        c = self.config
        texts = [b"Reprendre le programme", b"Arr\xeater le programme", b"Trois", b"Quatre", b"Cinq"][:count]
        array = (ctypes.c_char_p * len(texts))(*texts)
        self.lib.xo_launcher_panel(c.width, c.height, b"Programme sur le fil 2", b"Wifi connect\xe9   61 \xb0C",
                                   array, len(texts), chosen)

    def test_panel_is_a_box_in_the_middle_over_what_was_there(self):
        for width, height in ((1280, 720), (640, 480), (1920, 1080)):
            c = self.start(width, height)
            self.show(3)
            before = self.image()
            self.panel(0)
            after = self.image()
            changed = [(x, y) for y in range(height) for x in range(0, width, 4) if before[y][x] != after[y][x]]
            xs, ys = [x for x, _ in changed], [y for _, y in changed]
            # Centred, half the width, and nothing touched outside it.
            self.assertGreaterEqual(min(xs), width // 4)
            self.assertLess(max(xs), width - width // 4)
            self.assertLess(abs((min(ys) + max(ys)) // 2 - height // 2), height // 20)
            self.assertGreater(min(ys), 0)
            self.assertLess(max(ys), height - 1)
            self.assertEqual(after[0], before[0])                   # The bar of the launcher is still there.

    def test_panel_marks_the_chosen_line(self):
        self.start()
        self.show(0)
        self.panel(0)
        first = self.image()
        self.panel(1)
        second = self.image()
        def rows_of(image):
            return sorted(set(y for y in range(len(image)) if CHOSEN in image[y][400:880]))
        top, bottom = rows_of(first), rows_of(second)
        self.assertTrue(top and bottom)
        self.assertLess(max(top), min(bottom))                      # The mark moved down one line.
        self.assertEqual(len(top), len(bottom))
        differing = [y for y in range(len(first)) if first[y] != second[y]]
        self.assertGreaterEqual(min(differing), min(top))
        self.assertLessEqual(max(differing), max(bottom))           # Only the two lines changed.

    def test_panel_with_too_many_choices_or_none(self):
        self.start(640, 480)
        self.show(0)
        before = list(self.raw)
        array = (ctypes.c_char_p * 1)(b"x")
        self.lib.xo_launcher_panel(640, 480, b"", b"", array, 0, 0)
        self.lib.xo_launcher_panel(640, 480, b"", b"", None, 2, 0)
        self.assertEqual(list(self.raw), before)
        self.panel(1, count=5)                                      # Cut to four; nothing out of the image.
        self.panel(9)                                               # A mark that is on no line.

    def test_everything_is_published_again_after_a_change_from_outside(self):
        c = self.start()
        offset, size = ctypes.c_uint32(), ctypes.c_uint32()
        self.show(0)
        self.assertEqual(self.lib.xo_gfx_dirty(ctypes.byref(offset), ctypes.byref(size)), 1)
        self.assertEqual(self.lib.xo_gfx_dirty(ctypes.byref(offset), ctypes.byref(size)), 0)
        self.lib.xo_gfx_touch_all()
        self.assertEqual(self.lib.xo_gfx_dirty(ctypes.byref(offset), ctypes.byref(size)), 1)
        self.assertEqual((offset.value, size.value), (0, c.bytes))

    def test_nothing_is_drawn_when_it_cannot_be(self):
        c = self.start()
        before = list(self.raw)
        self.assertEqual(self.show(ITEMS), 0)                       # No such entry.
        self.assertEqual(self.lib.xo_launcher_show(200, 100, 0, b"", b""), 0)
        self.lib.xo_gfx_stop()
        self.assertEqual(self.show(0), 0)                           # Outside the pixel image.
        self.assertEqual(list(self.raw), before)

    def test_left_and_right_jump_a_column_in_the_menu(self):
        self.start()
        # The menu writes its text on the console: it needs one of its own
        # here, not the one a previous test left pointing at freed memory.
        self.text_image = (ctypes.c_uint32 * (self.config.bytes // 4))()
        self.assertEqual(self.lib.xo_console_init(ctypes.byref(self.config), self.text_image,
                                                  self.config.bytes, 0), 0)
        info = MenuInfo(0, 0x1000, 0, self.config)
        self.lib.xo_menu_start(ctypes.byref(info))

        def press(buttons):
            state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
            self.lib.xo_menu_input(ctypes.byref(state))
            state.buttons = 0
            self.lib.xo_menu_input(ctypes.byref(state))
            return self.lib.xo_menu_selection()
        self.assertEqual([press(RIGHT), press(RIGHT), press(DOWN), press(RIGHT), press(RIGHT)], [3, 6, 7, 10, 0])
        self.assertEqual([press(LEFT), press(LEFT), press(UP)], [10, 7, 6])
        # Same tile on the screen as in the list: column, then row.
        self.assertEqual(self.tile_box(7)[0], self.tile_box(6)[0])
        self.assertGreater(self.tile_box(7)[1], self.tile_box(6)[1])
        self.assertGreater(self.tile_box(9)[0], self.tile_box(6)[0])


if __name__ == "__main__":
    unittest.main()

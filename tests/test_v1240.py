"""V1.24.0 (the user's "Oui commence", 8 December 2026): the video by the graphics chip, step 1.

A trial of the Workshop: a film's picture of its own size, enlarged and smoothed by the chip into the
image shown, as the interface's background has been since V1.8.0; first drawn into the hidden image and
read back, then shown 250 times with a bar that moves, timed.

On the PC: what is pure (kernel/film.c: the part of the screen a picture takes, the square's corners,
where a point lands, the card and its bar in the screen's layout), against a model written here; the
Workshop's new row and its question, against the kernel's own menu; and by the form, what the trial sends
to the chip and when. The chip itself is seen on the console only."""
import ctypes
import os
from pathlib import Path
import re
import unittest

from native_video import load_renderer
import test_menu

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
MENU = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
HEADER = (ROOT / "include/menu.h").read_text(encoding="utf-8")
NL = chr(10)
WHITE, BLOCK, BAR = 0xffffff00, 64, 8
ONE, MINUS_ONE = 0x3f800000, 0xbf800000


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


def number_of(enum_start, name):
    """A name's number in one of include/menu.h's lists."""
    body = HEADER[HEADER.index(enum_start):]
    names = re.findall(r"\bXO_[A-Z0-9_]+\b", re.sub(r"/\*.*?\*/", "", body[:body.index("};")], flags=re.S))
    return names.index(name)


def offset(x, y, pitch):
    """The screen's layout, written a second time (xo_video_offset)."""
    tile = (y // 32) * (pitch * 32) + (x // 32) * 1024
    local = (x & 3) + (y & 1) * 4 + ((x & 31) // 4) * 8 + ((y & 31) // 2) * 64
    return (tile + local) ^ ((y & 8) * 4)


def block(which, w, h):
    colour = (0x2020e000, 0x20e02000, 0xe0202000)[which]
    return colour, (w // 8, w - w // 8, w // 2)[which], (h // 8, h // 8, h - h // 8)[which]


def dot(which, w, h):
    return (w // 4 + 5, w // 2 + 7, w - w // 4 - 9)[which], (h - h // 4 - 5, h // 4 + 3, h - h // 4 - 5)[which]


def card_point(x, y, w, h):
    """The card, written a second time."""
    if x >= w or y >= h: return 0
    if x == 0 or y == 0 or x == w - 1 or y == h - 1: return WHITE
    for k in range(3):
        colour, cx, cy = block(k, w, h)
        if cx - BLOCK // 2 <= x < cx + BLOCK // 2 and cy - BLOCK // 2 <= y < cy + BLOCK // 2: return colour
        if (x, y) == dot(k, w, h): return WHITE
    return 0x60000000 | (y * 255 // (h - 1)) << 16 | (x * 255 // (w - 1)) << 8


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class FilmTests(unittest.TestCase):
    SIZES = ((1280, 720, 1280), (720, 576, 736), (100, 70, 128))

    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def fit(self, w, h, sw=1280, sh=720):
        a, b = ctypes.c_uint32(77), ctypes.c_uint32(77)
        self.lib.xo_film_fit(w, h, sw, sh, ctypes.byref(a), ctypes.byref(b))
        return a.value, b.value

    def test_the_part_of_the_screen_a_picture_takes(self):
        self.assertEqual(self.fit(1280, 720), (1280, 720))             # A 720p film: the whole screen.
        self.assertEqual(self.fit(720, 576), (900, 720))               # Bars beside it.
        self.assertEqual(self.fit(1920, 1080), (1280, 720))
        self.assertEqual(self.fit(1920, 800), (1280, 532))             # Bars above and below; even sides.
        self.assertEqual(self.fit(640, 480), (960, 720))
        self.assertEqual(self.fit(100, 1000), (72, 720))
        self.assertEqual(self.fit(1280, 720, 1920, 1080), (1920, 1080))
        for w, h in ((0, 576), (720, 0), (5000, 576), (720, 5000)):
            self.assertEqual(self.fit(w, h), (0, 0))
        self.assertEqual(self.fit(720, 576, 0, 720), (0, 0))
        for w in range(16, 2000, 97):                                  # Never past the screen, one side whole.
            for h in range(16, 1200, 89):
                a, b = self.fit(w, h)
                self.assertTrue(a <= 1280 and b <= 720 and (a == 1280 or b == 720) and a % 2 == 0 and b % 2 == 0, (w, h, a, b))
                self.assertLessEqual(abs(a * h - b * w), 2 * max(w, h), (w, h, a, b))    # Its shape, to a point.

    def corners(self, sw, sh, shift, screen=(1280, 720)):
        quad = (ctypes.c_uint32 * 48)(*([0xdeadbeef] * 48))
        self.lib.xo_film_corners(quad, sw, sh, screen[0], screen[1], shift)
        return [list(quad[i * 12:i * 12 + 12]) for i in range(4)]

    def test_the_corners_are_the_interfaces_when_the_picture_covers_the_screen(self):
        xs, ys, us, vs = (-1, -1, 1, 1), (-1, 1, 1, -1), (0, 0, 1, 1), (1, 0, 0, 1)
        for sw, sh in ((1280, 720), (900, 720), (1280, 532)):
            for shift in (0, 1):
                for i, v in enumerate(self.corners(sw, sh, shift)):
                    # chip_ui_corners' numbers (kernel/main.c), with the picture's part in place of the screen.
                    self.assertEqual(v[0], self.lib.xo_paint_float(xs[i] * sw - shift, 1280))
                    self.assertEqual(v[1], self.lib.xo_paint_float(ys[i] * sh + shift, 720))
                    self.assertEqual(v[2:10], [0, 0, 0, MINUS_ONE, ONE, 0, 0, 0])
                    self.assertEqual(v[10:], [ONE if us[i] else 0, ONE if vs[i] else 0])
        whole = self.corners(1280, 720, 0)
        self.assertEqual([v[:2] for v in whole], [[MINUS_ONE, MINUS_ONE], [MINUS_ONE, ONE], [ONE, ONE], [ONE, MINUS_ONE]])
        ui = function(MAIN, "static void chip_ui_corners(u32 shift) {")
        for line in ("static const int xs[4] = {-1, -1, 1, 1}, ys[4] = {-1, 1, 1, -1};",
                     "static const u32 us[4] = {0, 0, 1, 1}, vs[4] = {1, 0, 0, 1};"):
            self.assertIn(line, ui)                                    # The same order as the interface's square.
            self.assertIn(line, (ROOT / "kernel/film.c").read_text(encoding="utf-8"))

    def place(self, x, y, w, h, sw, sh):
        a, b = ctypes.c_uint32(), ctypes.c_uint32()
        self.lib.xo_film_place(x, y, w, h, sw, sh, 1280, 720, ctypes.byref(a), ctypes.byref(b))
        return a.value, b.value

    def test_where_a_point_lands(self):
        for x, y in ((0, 0), (1279, 719), (640, 360), (17, 503)):
            self.assertEqual(self.place(x, y, 1280, 720, 1280, 720), (x, y))       # At its own size: itself.
        self.assertEqual(self.place(0, 0, 720, 576, 900, 720), (190, 0))           # After the bar,
        self.assertEqual(self.place(719, 575, 720, 576, 900, 720), (1089, 719))    # before the other one.
        self.assertEqual(self.place(90, 72, 720, 576, 900, 720), (190 + 113, 90))  # The red square's middle.
        last = -1
        for x in range(720):                                           # Left to right, never back.
            sx, _ = self.place(x, 0, 720, 576, 900, 720)
            self.assertTrue(last <= sx < 1090 and sx >= 190)
            last = sx
        # Every square's middle lands in its own square, well inside (the chip smooths the edges).
        for w, h, _ in self.SIZES[:2]:
            sw, sh = self.fit(w, h)
            for k in range(3):
                _, cx, cy = block(k, w, h)
                sx, sy = self.place(cx, cy, w, h, sw, sh)
                left, top = self.place(cx - 24, cy - 24, w, h, sw, sh)
                right, bottom = self.place(cx + 23, cy + 23, w, h, sw, sh)
                self.assertTrue(left + 8 < sx < right - 8 and top + 8 < sy < bottom - 8)

    def card(self, w, h, pitch):
        rows = (h + 31) & ~31
        memory = (ctypes.c_uint32 * (pitch * rows + 64))(*([0x11111111] * (pitch * rows + 64)))
        self.lib.xo_film_card(memory, w, h, pitch)
        return memory, rows

    def test_the_card_in_the_screens_layout(self):
        for w, h, pitch in self.SIZES:
            memory, rows = self.card(w, h, pitch)
            for y in range(rows):
                for x in range(0, pitch, 1 if w < 200 or y % 37 == 0 else 13 if y % 3 == 0 else pitch):
                    self.assertEqual(memory[offset(x, y, pitch)], card_point(x, y, w, h), (w, h, x, y))
            self.assertEqual(list(memory[pitch * rows:]), [0x11111111] * 64)       # Nothing past its rows.
            for k in range(3):
                colour, cx, cy = block(k, w, h)
                x, y = ctypes.c_uint32(), ctypes.c_uint32()
                self.assertEqual(self.lib.xo_film_block(k, w, h, ctypes.byref(x), ctypes.byref(y)), colour)
                self.assertEqual((x.value, y.value), (cx, cy))
                self.assertEqual(self.lib.xo_film_card_point(cx, cy, w, h), colour)
                self.lib.xo_film_dot(k, w, h, ctypes.byref(x), ctypes.byref(y))
                self.assertEqual((x.value, y.value), dot(k, w, h))
                if w >= 720:                                           # A point alone: its neighbours are not white.
                    self.assertEqual(self.lib.xo_film_card_point(x.value, y.value, w, h), WHITE)
                    for dx, dy in ((1, 0), (0, 1), (-1, 0), (0, -1)):
                        self.assertNotEqual(self.lib.xo_film_card_point(x.value + dx, y.value + dy, w, h), WHITE)
        # A picture refused changes nothing.
        memory = (ctypes.c_uint32 * 4096)(*([0x22222222] * 4096))
        for w, h, pitch in ((64, 32, 48), (64, 32, 60), (0, 32, 64), (64, 0, 64)):
            self.lib.xo_film_card(memory, w, h, pitch)
        self.lib.xo_film_card(None, 64, 32, 64)
        self.assertEqual(set(memory), {0x22222222})

    def test_the_bar_moves_and_leaves_the_card_as_it_was(self):
        for w, h, pitch in self.SIZES[:2]:
            memory, rows = self.card(w, h, pitch)
            size = ctypes.sizeof(memory)
            before = ctypes.string_at(memory, size)
            at = 1
            for turn in range(400):
                self.lib.xo_film_bar(memory, w, h, pitch, at, 0)
                self.assertEqual(ctypes.string_at(memory, size), before)      # Taken away: the card again.
                at = 1 if at + 4 >= w - 1 - BAR else at + 4
                self.lib.xo_film_bar(memory, w, h, pitch, at, 1)
                self.assertEqual(memory[offset(at, h // 2, pitch)], WHITE)
                self.assertEqual(memory[offset(at + BAR - 1, h // 2, pitch)], WHITE)
                if turn % 67 == 0:                                     # What changed: the bar's points, all white.
                    now = ctypes.string_at(memory, size)
                    changed = [i for i in range(0, size, 4) if now[i:i + 4] != before[i:i + 4]]
                    self.assertEqual(len(changed), BAR * (h * 5 // 8 - h * 3 // 8))
                    self.assertEqual({memory[i // 4] for i in changed}, {WHITE})
            self.lib.xo_film_bar(memory, w, h, pitch, at, 0)
            for place in (0, w - 1, w + 500):                          # Never over the line all around, nor past it.
                self.lib.xo_film_bar(memory, w, h, pitch, place, 1)
                self.assertEqual(memory[offset(0, h // 2, pitch)], WHITE)
                self.assertEqual(memory[offset(w - 1, h // 2, pitch)], WHITE)
                self.assertEqual([memory[offset(x, h // 2, pitch)] for x in range(w, pitch)], [0] * (pitch - w))
                self.lib.xo_film_bar(memory, w, h, pitch, place, 0)
                self.assertEqual(ctypes.string_at(memory, size), before)
            # The squares and the points alone are outside the bar's rows.
            for k in range(3):
                self.assertFalse(h * 3 // 8 - BLOCK // 2 <= block(k, w, h)[2] < h * 5 // 8 + BLOCK // 2)
                self.assertFalse(h * 3 // 8 <= dot(k, w, h)[1] < h * 5 // 8)


if __name__ == "__main__":
    unittest.main()

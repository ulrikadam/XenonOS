"""V1.74.0 (16 December 2026, the user's "c'est exactement cette interface que je veux, elle est magnifique" of the
draft "Arc"): the first step of that interface in the kernel: the layout "arc" and the theme Arc.

"disposition=arc" lays every section of the menu out one way: the sections are discs on an arc, the edge of a world
the theme's picture shows (its top at 548 of 720, its radius 1400), the arc goes round, the chosen section is at its
top, larger and in its own colour, its name under it; above, where the section is in the round, its name, the lines
of xenon's light, and its entries as low wide cards, a pictogram at their left. A change of section turns the arc.
The buttons do what they did (LB and RB the sections, the cross the cards): kernel/menu.c is not changed.

- the word is read, a number is not;
- on every section, the five discs seen are where the arc puts them, each one its section, the chosen one at the top;
- the cards are where the grid the cross follows puts them: one row (V1.76.0: five across, the row slides);
- the arc turns: half way through a change, the face is neither the one before nor the one after;
- no card is laid apart in this layout: the processor draws the chosen one;
- the theme's picture is that arc: its brightest line is the edge the discs sit on;
- the sections' pictograms exist at 64 points, and only theirs.
Nothing here was observed on a console.
"""
import ctypes
import math
import os
import re
import sys
import unittest
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
from test_v1630 import FaceTests  # noqa: E402

SHELL = (ROOT / "kernel/shell.c").read_text(encoding="utf-8")
ASSETS = (ROOT / "include/ui_assets.h").read_text(encoding="utf-8")
ARC = (ROOT / "themes/Arc/THEME.TXT").read_bytes()
RB, LAYOUT = 0x0200, 7                                  # include/theme.h: "disposition" is the eighth value.
TAB, CARD = 1, 2                                        # include/shell.h
APEX, RADIUS, STEP = 548, 1400, 9.6


def place(d):
    """Where the disc `d` places from the top is: the arc's own sum, made here."""
    a = math.radians(d * STEP)
    return int(640 + RADIUS * math.sin(a)), int(APEX + RADIUS * (1 - math.cos(a)) - 4 - (30 if d == 0 else 0))


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ArcTests(FaceTests):
    def hit(self, x, y):
        kind, index, chosen = ctypes.c_uint32(0), ctypes.c_uint32(0), ctypes.c_uint32(0)
        found = self.lib.xo_shell_hit(x, y, ctypes.byref(kind), ctypes.byref(index), ctypes.byref(chosen))
        return (kind.value, index.value) if found else None

    def test_the_word_is_read(self):
        self.use(ARC)
        self.assertEqual(self.lib.xo_theme_value(LAYOUT), 3)
        for text, lines in ((b"disposition=arc\n", 1), (b"disposition=3\n", 0), (b"disposition=cercle\n", 0), (b"disposition=tuiles\n", 1)):
            t = ctypes.create_string_buffer(256)
            self.assertEqual(self.lib.xo_theme_read(text, len(text), t), lines, text)
        whole = ctypes.create_string_buffer(256)
        understood = [line for line in ARC.decode("latin-1").splitlines() if "=" in line and not line.startswith(";")]
        self.assertEqual(self.lib.xo_theme_read(ARC, len(ARC), whole), len(understood) - 1)        # Its name is not counted.
        self.assertIn(b"disposition=arc", ARC)
        self.assertIn(b"glissement=fondu", ARC)            # V1.75.0: the chip lets a face go out as the next comes through.

    def test_every_section_is_on_the_arc(self):
        self.use(ARC)
        for s in range(7):
            self.section(s)
            self.draw(50000 + s * 2000, 0, 0)
            for d in (-2, -1, 0, 1, 2):
                self.assertEqual(self.hit(*place(d)), (TAB, (s + d) % 7), (s, d))
            self.assertIsNone(self.hit(640, 100))           # No row of tabs any more.

    def test_the_cards_follow_the_grid(self):
        self.use(ARC)
        # V1.76.0: one row, five cards of 200 by 128 across from 96, 22 between them; a section with more shows its
        # first five (the sixth is seen leaving the image: no card to click), and the cross goes along the one row.
        for s, count in ((0, 5), (5, 8), (3, 7), (4, 4)):          # V1.88.0: Multimédia has seven.                       # V1.78.0: Réglages has eight.
            self.section(s)
            self.assertEqual(self.lib.xo_menu_entries(s), count)
            self.draw(70000 + s * 2000, 0, 0)
            rows, per_row = ctypes.c_uint32(0), ctypes.c_uint32(0)
            self.lib.xo_menu_grid(count, 0, ctypes.byref(rows), ctypes.byref(per_row))
            self.assertEqual((rows.value, per_row.value), (1, count))
            for i in range(count):
                x = 96 + i * 222
                self.assertEqual(self.hit(x + 100, 298 + 64), (CARD, i) if i < 5 else None, (s, i))
            self.assertLess(298 + 128, place(0)[1] - 64)                                # Clear of the disc at the top.

    def test_the_arc_turns(self):
        self.use(ARC)
        self.section(2)
        before = self.draw(90000, 0, 1)
        self.press(RB)
        self.assertEqual(self.lib.xo_menu_section(), 3)
        self.draw(91000, 0, 1)                              # The change is seen here: it begins.
        half = self.draw(91130, 0, 1)
        after = self.draw(92000, 0, 1)
        self.assertNotEqual(half, before)
        self.assertNotEqual(half, after)
        self.assertEqual(after, self.draw(93000, 0, 1))     # At rest: nothing moves any more.
        self.assertEqual(self.hit(*place(0)), (TAB, 3))
        self.assertEqual(self.hit(*place(-1)), (TAB, 2))

    def test_no_card_is_laid_apart(self):
        self.use(ARC)
        self.lib.xo_shell_apart(1)
        try:
            self.section(5)
            self.draw(95000, 0, 0)
            five = [ctypes.c_int(0) for _ in range(5)]
            self.assertEqual(self.lib.xo_shell_apart_card(*[ctypes.byref(v) for v in five]), 0)
        finally:
            self.lib.xo_shell_apart(0)

    def test_the_other_layouts_keep_their_tabs(self):
        self.use(None)
        self.section(5)
        self.draw(97000, 0, 0)
        self.assertIsNotNone(self.hit(640, 100))
        self.assertNotEqual(self.hit(*place(0)), (TAB, 5))


class PictureTests(unittest.TestCase):
    def test_the_picture_is_that_arc(self):
        picture = Image.open(ROOT / "themes/Arc/FOND.JPG").convert("L")
        self.assertEqual(picture.size, (1280, 720))
        for x in (640, 640 - 460, 640 + 460, 640 - 233, 640 + 233):
            edge = APEX + RADIUS - math.sqrt(RADIUS ** 2 - (x - 640) ** 2)
            column = [picture.getpixel((x, y)) for y in range(380, 720)]
            brightest = 380 + max(range(len(column)), key=lambda i: column[i])
            self.assertLess(abs(brightest - edge), 5, (x, brightest, edge))

    def test_the_sources_say_the_same_arc(self):
        self.assertIn("#define ARC_APEX 548", SHELL)
        self.assertIn("#define ARC_RADIUS 1400", SHELL)
        self.assertIn("#define ARC_STEP 1748", SHELL)       # 9.6 degrees, in 65536ths of a turn.
        self.assertEqual(round(STEP / 360 * 65536), 1748)


class IconTests(unittest.TestCase):
    def test_the_sections_pictograms_at_64(self):
        drawn = (ROOT / "kernel/ui_assets.c").read_text(encoding="utf-8")
        names = re.findall(r"XO_ICON_([A-Z_]+),", ASSETS)
        import ui_arrays                        # V1.85.0: in interface/INTERFACE.DAT, at the place the kernel gives.
        self.assertEqual(ui_arrays.metrics()["arc"], (64, len(names), 0))
        self.assertEqual(len(ui_arrays.arrays()["slots_arc"][1]), len(names))
        self.assertIn("struct xo_icons xo_icons_arc = {", drawn)
        values = ui_arrays.arrays()["slots_arc"][1]
        there = {names[i] for i in range(len(names)) if values[i] != 255}
        self.assertEqual(there, {"HOME", "PROGRAMS", "GAMEPAD", "PLAY", "FOLDER", "SETTINGS", "CPU"})
        table = re.search(r"arc_icons\[XO_MENU_SECTIONS\] = \{([^}]*)\}", SHELL).group(1)
        self.assertEqual(set(re.findall(r"XO_ICON_([A-Z_]+)", table)), there)


if __name__ == "__main__":
    unittest.main()

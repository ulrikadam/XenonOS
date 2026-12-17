"""V1.68.0 (the user's "Continue d'abord", 15 December 2026): the chosen tile of the home in tiles ("disposition=
tuiles"), laid apart by the chip as a section's chosen card (V1.66.0) and a page's chosen row (V1.67.0). A tile is
not a square, and grows half as much as a card: the chip is told how tall it is.
Nothing here was observed on a console.
"""
import ctypes
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
from test_v1630 import function  # noqa: E402
from test_v1660 import ApartTests  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
SHELL = (ROOT / "kernel/shell.c").read_text(encoding="utf-8")
RIGHT = 0x0008


class TileTests(ApartTests):
    def tiles(self):
        self.use((ROOT / "themes/Tuiles/THEME.TXT").read_bytes())
        self.section(0)
        self.lib.xo_shell_reset()

    def test_the_home_apart_differs_inside_the_chosen_tile_only(self):
        self.tiles()
        self.lib.xo_shell_apart(0)
        self.draw(1000, 0, 0)
        before = self.draw(9000, 0, 0)
        self.lib.xo_shell_apart(1)
        apart = self.draw(9000, 0, 0)
        where = self.place()
        self.assertIsNotNone(where)
        x, y, wide, grow = where
        self.assertGreater(self.tall, 100)
        self.assertNotEqual(self.tall, wide)                                # Not a square.
        self.assertLessEqual(grow, 6)                                       # Half a card's growth.
        box = self.rows_and_columns(before, apart)
        margin = grow + 14
        self.assertTrue(x - margin <= box[0] and box[2] <= x + wide + margin, (box, where))
        self.assertTrue(y - margin <= box[1] and box[3] <= y + self.tall + margin + 12, (box, where, self.tall))

    def test_the_chosen_tile_follows_the_menu_without_the_face(self):
        self.tiles()
        self.lib.xo_shell_apart(1)
        self.draw(1000, 0, 0)
        self.draw(9000, 0, 0)
        places = {self.place()[:2]}
        for _ in range(2):
            self.press(RIGHT)
            ctypes.memset(self.k.buf, 0, ctypes.sizeof(self.k.buf))
            self.lib.xo_shell_chosen(self.k.canvas)                         # The face is not drawn again.
            alone = bytes(self.k.buf)
            x, y, wide, grow = self.place()
            places.add((x, y))
            drawn = self.rows_and_columns(alone, bytes(len(alone)))
            self.assertTrue(x - grow - 14 <= drawn[0] and drawn[2] <= x + wide + grow + 14, (drawn, x, wide))
            # Where the face itself draws it chosen.
            self.lib.xo_shell_apart(0)
            self.lib.xo_shell_reset()
            self.draw(1000, 0, 0)
            whole = self.draw(9000, 0, 0)
            self.lib.xo_shell_apart(1)
            unchosen = self.draw(9000, 0, 0)
            box = self.rows_and_columns(whole, unchosen)
            self.assertTrue(x - grow - 14 <= box[0] and box[2] <= x + wide + grow + 14, (box, x, wide))
        self.assertEqual(len(places), 3)


class FormTests(unittest.TestCase):
    def test_how_tall(self):
        numbers = function(MAIN, "static void focus_numbers(u32 width, u32 height, int x, int y, int size, int tall, int grow, u32 part, int *scale, u32 *scale_den,")
        self.assertIn("middle_y = 2 * y + tall;", numbers)
        self.assertIn("focus_pose(pose_before, focus.bx, focus.by, focus.bsize, focus.btall, focus.bgrow, 256u - part);", MAIN)
        self.assertIn("*grow = apart.row ? 0 : apart.tile ? (int)xo_theme_value(XO_THEME_GROW) / 2 : (int)xo_theme_value(XO_THEME_GROW);", SHELL)
        tiles = function(SHELL, "static void home_tiles(struct xo_canvas *c, const struct fonts *f, u32 now, u32 motion, u32 a, int shift) {")
        self.assertIn("u32 chosen = i == selection && !apart.on;", tiles)
        self.assertIn("apart.valid = !shift && !dy && ai >= 254u;", tiles)


if __name__ == "__main__":
    unittest.main()

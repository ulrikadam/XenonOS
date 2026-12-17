"""V1.69.0 (the user's "Le verre dépoli", 15 December 2026): frosted glass. With "verre_depoli=oui" and a picture,
the cards, the tiles and the pages' panels show the theme's picture blurred through them, tinted by their colour.

The picture is kept small and blurred once (128 x 72 colours, read between four of them); a plate is then that
picture where it is on the image, its colour over it. No picture, or "non": everything as before.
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

PAINT = (ROOT / "kernel/paint.c").read_text(encoding="utf-8")
SHELL = (ROOT / "kernel/shell.c").read_text(encoding="utf-8")
W, H = 1280, 720
FROST = 11
GLASS_MARK = 0x01000000


def word(r, g, b):
    return (b << 24) | (g << 16) | (r << 8)


class FrostTests(ApartTests):
    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        cls.lib.xo_theme_picture.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32]
        cls.lib.xo_theme_picture.restype = None

    def tearDown(self):
        self.lib.xo_theme_picture(None, 0, 0)
        self.lib.xo_paint_frost(0)
        super().tearDown()

    def picture(self, colour_of, pw=64, ph=36):
        self.words = (ctypes.c_uint32 * (pw * ph))(*[colour_of(x, y) for y in range(ph) for x in range(pw)])
        self.lib.xo_theme_picture(self.words, pw, ph)

    def point(self, x, y):
        raw = bytes(self.k.buf)
        i = self.index_all[y][x] * 4
        return raw[i + 1], raw[i + 2], raw[i + 3]              # Red, green, blue (little-endian words on the PC).

    def clear(self):
        self.lib.xo_canvas_layer(self.k.canvas, 0)
        ctypes.memset(self.k.buf, 0, ctypes.sizeof(self.k.buf))

    def test_the_word(self):
        self.use(None)
        self.assertEqual(self.lib.xo_theme_value(FROST), 0)                 # Classique: no.
        for text, value, given in ((b"verre_depoli=oui\n", 1, 1), (b"verre_depoli=non\n", 0, 1), (b"verre_depoli=1\n", 0, 0),
                                   (b"verre_depoli=flou\n", 0, 0)):
            self.use(text)
            self.assertEqual((self.lib.xo_theme_value(FROST), self.lib.xo_theme_value_given(FROST)), (value, given), text)
        self.assertIn(b"verre_depoli=oui", (ROOT / "themes/Horizon/THEME.TXT").read_bytes())

    def test_none_without_a_picture_or_when_not_asked(self):
        self.assertEqual(self.lib.xo_paint_frost(1), 0)
        self.picture(lambda x, y: word(200, 100, 50))
        self.assertEqual(self.lib.xo_paint_frost(0), 0)
        self.assertEqual(self.lib.xo_paint_frost(1), 1)
        self.lib.xo_theme_picture(None, 0, 0)
        self.assertEqual(self.lib.xo_paint_frost(1), 0)

    def test_a_plate_is_the_picture_tinted(self):
        self.picture(lambda x, y: word(200, 100, 50))
        mark = GLASS_MARK | ((128 >> 1) << 25)                              # XO_PAINT_GLASS(128): half the colour.
        self.assertEqual(self.lib.xo_paint_frost(1), 1)
        self.clear()
        self.lib.xo_paint_round(self.k.canvas, 100, 100, 300, 200, 20, 0x000000 | mark, 255)
        r, g, b = self.point(250, 200)
        self.assertTrue(abs(r - 100) <= 3 and abs(g - 50) <= 3 and abs(b - 25) <= 3, (r, g, b))
        self.assertEqual(self.point(50, 50), (0, 0, 0))                     # Nothing outside,
        self.assertEqual(self.point(100, 100), (0, 0, 0))                   # nor beyond the rounded corner.
        self.clear()                                                        # Half there: half of it over what was.
        self.lib.xo_paint_round(self.k.canvas, 100, 100, 300, 200, 20, 0x000000 | mark, 128)
        r, g, b = self.point(250, 200)
        self.assertTrue(abs(r - 50) <= 3 and abs(g - 25) <= 3, (r, g, b))
        self.lib.xo_paint_frost(0)                                          # Not asked: the colour, as ever.
        self.clear()
        self.lib.xo_paint_round(self.k.canvas, 100, 100, 300, 200, 20, 0xff0000 | mark, 255)
        self.assertEqual(self.point(250, 200), (255, 0, 0))

    def test_blurred_and_where_the_picture_is(self):
        self.picture(lambda x, y: word(255, 255, 255) if x < 32 else word(0, 0, 0))     # White left, black right.
        self.lib.xo_paint_frost(1)
        self.clear()
        self.lib.xo_paint_round(self.k.canvas, 0, 300, W, 100, 0, 0x000000 | GLASS_MARK, 255)      # No tint.
        row = [self.point(x, 350)[0] for x in range(0, W, 8)]
        self.assertGreater(row[10], 250)
        self.assertLess(row[-10], 5)
        self.assertTrue(all(a >= b for a, b in zip(row, row[1:])))          # From one to the other, never back,
        soft = [v for v in row if 5 < v < 250]
        self.assertGreater(len(soft), 3)                                    # over more than 24 points: blurred.

    def test_the_face_shows_it_through_its_plates_only(self):
        data = (ROOT / "themes/Horizon/THEME.TXT").read_bytes()
        self.section(5)
        self.use(data.replace(b"verre_depoli=oui", b"verre_depoli=non"))
        self.picture(lambda x, y: word(4 * x, 250 - 6 * y, 90))            # A theme's picture is given after it is used.
        self.lib.xo_shell_reset()
        self.draw(1000, 0, 0)
        plain = self.draw(9000, 0, 0)
        self.use(data)
        self.picture(lambda x, y: word(4 * x, 250 - 6 * y, 90))
        frosted = self.draw(9000, 0, 0)
        box = self.rows_and_columns(plain, frosted)
        self.assertIsNotNone(box)
        self.assertGreater(box[1], 200)                                     # Below the titles: the cards,
        self.assertLess(box[3], 620)                                        # above the keys' line.
        self.use(None)                                                      # Another theme without the word: none.
        self.draw(9000, 0, 0)
        self.assertEqual(self.lib.xo_paint_frost(self.lib.xo_theme_value(FROST)), 0)


class FormTests(unittest.TestCase):
    def test_where(self):
        self.assertIn("    frost_on = xo_paint_frost(xo_theme_value(XO_THEME_FROST));", SHELL)
        self.assertEqual(SHELL.count("    glass(c, "), 3)                   # The cards, the tiles, a page's panel (the arc's cards are posters).
        rounded = function(PAINT, "void xo_paint_round(struct xo_canvas *c, int x, int y, int w, int h, int radius, u32 rgb, u32 alpha) {")
        self.assertIn("rgb &= 0xffffffu;", rounded)                         # The mark never reaches the colour.
        self.assertIn("#define FROST_W 128u", PAINT)


if __name__ == "__main__":
    unittest.main()

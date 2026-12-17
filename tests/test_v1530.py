"""V1.53.0 (the user's "écris-les", 12 December 2026, about the four drafts of work/maquettes/interface-brouillons.html;
docs/THEMES.md): the drafts A (Néon) and D (Évolution douce) become themes, the relief a theme may ask for:

- "halo": the chosen card lights up around it; "grossir": how much it grows (Classique 8 points of 720p);
- "ombre": a shadow under the cards; "verre": how solid they are (Classique 200), a light edge on top when given;
- "pastilles": a disc of the section's colour behind each pictogram;
- "titres=capitales": the section's title in spaced capitals;
- "fond_anime": the background's style the theme wants (else Réglages').
Classique asks for none of it: drawn as before. B (Vitrine) and C (Tuiles vivantes) are other layouts, later.
"""
import ctypes
import os
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
sys.path.insert(0, str(ROOT / "scripts"))
from native_video import Config, MenuInfo, PadState, load_renderer  # noqa: E402
from test_interface import Canvas, Status, reference_index  # noqa: E402

SHELL = (ROOT / "kernel/shell.c").read_text(encoding="utf-8")
PAINT = (ROOT / "kernel/paint.c").read_text(encoding="utf-8")
HALO, SHADOW, GLASS, PILLS, GROW, CAPITALS, STYLE = range(7)


def word(rgb):
    return (rgb & 0xff) << 24 | (rgb & 0xff00) << 8 | (rgb & 0xff0000) >> 8


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ReliefTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def tearDown(self):
        self.lib.xo_theme_use(None)

    def use(self, text):
        t = ctypes.create_string_buffer(256)
        data = text.encode("latin-1")
        count = self.lib.xo_theme_read(data, len(data), t)
        self.lib.xo_theme_use(t)
        return count

    def test_classique_asks_for_nothing(self):
        self.lib.xo_theme_use(None)
        self.assertEqual([self.lib.xo_theme_value(k) for k in range(7)], [0, 0, 200, 0, 8, 0, 0])
        self.assertFalse(any(self.lib.xo_theme_value_given(k) for k in range(7)))

    def test_the_values(self):
        count = self.use("halo=190\nombre=999\nverre=150\npastilles=oui\ngrossir=40\ntitres=capitales\nfond_anime=aurore\n"
                         "halo=fort\ntitres=12\nfond_anime=pluie\n")
        self.assertEqual(count, 7)                                  # Words a key does not know: left out.
        self.assertEqual([self.lib.xo_theme_value(k) for k in range(7)], [190, 255, 150, 110, 12, 1, 3])   # V1.54.1: 12 at most.
        self.use("pastilles=non\ntitres=normaux\nfond_anime=les_deux\n")
        self.assertEqual([self.lib.xo_theme_value(k) for k in (PILLS, CAPITALS, STYLE)], [0, 0, 0])
        self.assertTrue(self.lib.xo_theme_value_given(STYLE))

    def face(self, text, section=0, under=0):
        k = Canvas(self.lib, 1280, 720)
        tc = Config(0x1e000000, 1280, 720, 1280, 1280 * 736 * 4)
        buf = (ctypes.c_uint32 * (tc.bytes // 4))()
        self.lib.xo_console_init(ctypes.byref(tc), buf, tc.bytes, 0x00102030)
        self.lib.xo_menu_start(ctypes.byref(MenuInfo(0, 0x1000, 0, k.c)))
        self.lib.xo_shell_reset()
        if text is None:
            self.lib.xo_theme_use(None)
        else:
            self.use(text)
        state = PadState(1, 0, 0, 0, 0, 0, 0, 0)
        while self.lib.xo_menu_section() != section:
            state.buttons = 0x0200
            self.lib.xo_menu_input(ctypes.byref(state))
            state.buttons = 0
            self.lib.xo_menu_input(ctypes.byref(state))
        status = Status(b"21:30", b"V1.53.0", b"", 1, 54, 12, 23, 0, b"", 0, 0, 0)
        ctypes.memset(k.buf, 0, ctypes.sizeof(k.buf))
        backdrop = ctypes.create_string_buffer(4 * (8 + 3 * 1920 + 8))
        for now in (5000, 65000):
            if under:                                               # The gradient under it, for a shadow to show.
                self.lib.xo_backdrop_prepare(backdrop, 1280, 720, now, 4)
                self.lib.xo_backdrop_rows(k.canvas, backdrop, 0, 720)
            self.lib.xo_shell_face(k.canvas, now, 0, ctypes.byref(status), 0)
        return lambda x, y: k.buf[reference_index(x, y, k.c.pitch)]

    def test_the_halo_and_the_growth(self):
        plain, lit = self.face(None), self.face("accent=#FF2BD6\nhalo=255\ngrossir=16\n")
        # Left of the chosen card (the first of five, at 94), where Classique draws nothing. V1.54.1: it grows 12
        # points at most and its halo is 9 wide: inside the 28 points between two cards.
        self.assertEqual(plain(76, 430), 0)
        self.assertNotEqual(lit(76, 430), 0)
        self.assertEqual(lit(83, 430), word(0xff2bd6))               # Its frame: 12 points out, 3 wide.
        self.assertEqual(lit(72, 430), 0)

    def test_the_pills_and_the_capitals(self):
        plain = self.face(None)
        pills = self.face("accueil=#3FCF8E\npastilles=255\ntitres=capitales\n")
        # Beside the pictogram of the second card: a disc there, nothing in Classique but the card.
        self.assertNotEqual(plain(372, 404), pills(372, 404))
        self.assertIn("title_text(c, f->title, scaled(c, 64) + shift", SHELL)

    def test_the_shadow_under_the_cards(self):
        plain, shaded = self.face(None, under=1), self.face("ombre=255\n", under=1)
        self.assertNotEqual(plain(420, 532), shaded(420, 532))         # Under the second card's bottom edge.


class FormTests(unittest.TestCase):
    def test_one_plate_for_cards_and_tiles(self):
        self.assertEqual(SHELL.count("plate(c, x - g, y - g, size + 2 * g, r, chosen, p, alpha);"), 2)
        self.assertEqual(SHELL.count("if (!logo) icon_pill("), 2)
        self.assertIn("if (xo_theme_value_given(XO_THEME_STYLE)) style = xo_theme_value(XO_THEME_STYLE);", PAINT)

    def test_the_drafts_written(self):
        neon = (ROOT / "themes/Neon/THEME.TXT").read_bytes().decode("latin-1")
        # V1.71.0: "animation=douce" now ("vive", the halo that breathes, has the whole face drawn again at each image:
        # 25 to 38 ms on the console, V1.70.1's journal); the word "vive" itself is still read (tests/test_v1541.py).
        for line in ("halo=190", "grossir=10", "titres=capitales", "fond_anime=lumieres", "animation=douce"):
            self.assertIn(line, neon)
        douce = (ROOT / "themes/Douce/THEME.TXT").read_bytes().decode("latin-1")
        for line in ("nom=\xc9volution douce", "jeux=#FF9F43", "multimedia=#3FCF8E", "reglages=#4F8BFF", "verre=140",
                     "ombre=140", "pastilles=oui", "fond_anime=fixe", "verre_depoli=oui"):       # V1.71.0: its own picture.
            self.assertIn(line, douce)


if __name__ == "__main__":
    unittest.main()

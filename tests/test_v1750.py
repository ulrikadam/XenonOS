"""V1.75.0 (16 December 2026, the user's "c'est un bon commencement mais tu as encore énormément de travail pour que
ça ressemble à ce que tu m'as montré ; continue et essaie de faire tout en une fois"): the interface "Arc", second
step: what the chip does, and the face nearer the draft.

- the world's light is a little white picture (xo_shell_arc_light) the chip lays in the chosen section's colour;
- the sections' discs are the chip's own objects when it can: the face then leaves them out (xo_shell_arc), each has
  a picture of its own (xo_shell_arc_disc) laid where xo_shell_arc_place says, and the chip turns them;
- the faces cross-fade by the chip ("glissement=fondu"), at the page's cut: the arc's sections begin under the top bar;
- the cards are little posters: a light from the section's colour down to the dark;
- under a section's name, what it is for, in every language; xenon's lines for the top bar's mark.
The chip's own part (kernel/main.c) cannot run on the PC: its hooks are read here, its sums are the shell's, tried
here. Nothing here was observed on a console.
"""
import ctypes
import math
import os
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
from test_interface import Canvas, reference_index  # noqa: E402
from test_v1630 import FaceTests  # noqa: E402

SHELL = (ROOT / "kernel/shell.c").read_text(encoding="utf-8")
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
ARC = (ROOT / "themes/Arc/THEME.TXT").read_bytes()
APEX, RADIUS, STEP = 548, 1400, 9.6
TAB = 1


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ChipTests(FaceTests):
    def place(self, u):
        x, y, r = ctypes.c_int(0), ctypes.c_int(0), ctypes.c_int(0)
        seen, lit = ctypes.c_uint32(0), ctypes.c_uint32(0)
        found = self.lib.xo_shell_arc_place(1280, 720, u, ctypes.byref(x), ctypes.byref(y), ctypes.byref(r), ctypes.byref(seen), ctypes.byref(lit))
        return (x.value / 16, y.value / 16, r.value / 16, seen.value, lit.value) if found else None

    def test_where_the_arc_puts_a_disc(self):
        for u in (0, 64, 128, 256, 300, 512, 700, -256, -128, -512, -640):
            x, y, r, seen, lit = self.place(u)
            a = math.radians(u / 256 * STEP)
            near = max(0, 256 - abs(u))
            self.assertLess(abs(x - (640 + RADIUS * math.sin(a))), 1.5, u)
            self.assertLess(abs(y - (APEX + RADIUS * (1 - math.cos(a)) - 4 - 30 * near / 256)), 1.5, u)
            self.assertEqual(lit, near)
            far = abs(u)
            radius = 64 - 26 * far / 256 if far <= 256 else 38 - 8 * (far - 256) / 256 if far <= 512 else 30 - 4 * (far - 512) / 256
            self.assertLess(abs(r - radius), 0.2, u)
        self.assertEqual(self.place(0)[3:], (255, 256))
        self.assertEqual(self.place(256)[4], 0)
        self.assertGreater(self.place(256)[3], self.place(512)[3])
        self.assertIsNone(self.place(900))
        self.assertIsNone(self.place(-1000))
        self.assertLess(abs((self.place(200)[0] - 640) - (640 - self.place(-200)[0])), 0.25)      # The same on both sides.

    def test_the_face_leaves_the_discs_to_the_chip(self):
        self.use(ARC)
        self.section(3)
        with_discs = self.draw(50000, 0, 0)
        hits = [self.lib.xo_shell_hit(640 + dx, 520, None, None, None) for dx in (-233, 0, 233)]
        self.lib.xo_shell_arc(1)
        try:
            without = self.draw(51000, 0, 0)
            self.assertNotEqual(with_discs, without)
            self.assertEqual([self.lib.xo_shell_hit(640 + dx, 520, None, None, None) for dx in (-233, 0, 233)], hits)
            buf = self.k.buf
            for x, y in ((640, 480), (640, 500), (873, 560)):                # Where the discs were: nothing drawn.
                self.assertEqual(buf[reference_index(x, y, self.k.c.pitch)], 0, (x, y))
            self.assertNotEqual(buf[reference_index(640, 600, self.k.c.pitch)] | buf[reference_index(644, 604, self.k.c.pitch)]
                                | buf[reference_index(636, 596, self.k.c.pitch)] | buf[reference_index(650, 600, self.k.c.pitch)], 0x100)
        finally:
            self.lib.xo_shell_arc(0)
        self.assertEqual(self.draw(52000, 0, 0), with_discs)

    def test_a_disc_s_own_picture(self):
        self.use(ARC)
        k = Canvas(self.lib, 160, 160)
        self.lib.xo_canvas_layer(k.canvas, 1)
        covered = []
        for chosen in (0, 1):
            ctypes.memset(k.buf, 0, ctypes.sizeof(k.buf))
            self.lib.xo_shell_arc_disc(k.canvas, 2, chosen)
            rows = k.rows()
            self.assertNotEqual(rows[80][80], 0)                              # Its middle.
            self.assertNotEqual(rows[80][20] & 0xff, 0)                       # Its disc, 64 from the middle.
            self.assertEqual([rows[y][x] for x, y in ((0, 0), (159, 0), (0, 159), (159, 159), (0, 40), (159, 120))], [0] * 6)
            covered.append(sum(1 for row in rows for word in row if word & 0xff))
        self.assertGreater(covered[1], covered[0] + 3000)                     # The chosen one: its light around it.
        ctypes.memset(k.buf, 0, ctypes.sizeof(k.buf))
        self.lib.xo_shell_arc_disc(k.canvas, 5, 1)
        other = k.rows()
        ctypes.memset(k.buf, 0, ctypes.sizeof(k.buf))
        self.lib.xo_shell_arc_disc(k.canvas, 2, 1)
        self.assertNotEqual(other, k.rows())                                  # Each section its own colour and pictogram.

    def test_the_world_s_light(self):
        w, h = 320, 180
        buf = (ctypes.c_uint32 * (w * 192))()
        self.lib.xo_shell_arc_light(buf, w, h, w)

        def light(tx, ty):
            word = buf[reference_index(tx, ty, w)]
            self.assertEqual(word, (word & 0xff) * 0x01010101)                # White, weighed.
            return word & 0xff

        def expected(tx, ty):
            x, y = tx * 4 + 2 - 640, ty * 4 + 2 - (APEX + RADIUS)
            d = math.hypot(x, y) - RADIUS
            near = 0.35 + 0.65 * math.exp(-(x / 461) ** 2)
            value = 0.9 * math.exp(-d / 9) + 0.62 * math.exp(-d / 46) + 0.42 * math.exp(-d / 150) if d >= 0 else 0.5 * math.exp(d / 26)
            return 255 * min(1.0, value) * near

        worst = max(abs(light(tx, ty) - expected(tx, ty)) for ty in range(0, h, 3) for tx in range(0, w, 5))
        self.assertLess(worst, 20)                                            # The table's steps (a sixteenth), no more.
        top = (APEX // 4, 160)
        self.assertGreater(light(top[1], top[0] - 1), 200)                    # Bright along the edge, at the top;
        self.assertLess(light(160, 20), 12)                                   # nearly nothing high above;
        self.assertGreater(light(160, top[0] - 2), light(20, 170))            # less on the sides;
        self.assertEqual([light(160 - k, 120) for k in range(1, 60, 7)], [light(159 + k, 120) for k in range(1, 60, 7)])

    def test_the_cards_are_posters(self):
        self.use(ARC)
        self.section(0)
        self.draw(60000, 0, 0)
        pitch = self.k.c.pitch

        def brightness(x, y):
            word = self.k.buf[reference_index(x, y, pitch)]
            return ((word >> 8) & 0xff) + ((word >> 16) & 0xff) + ((word >> 24) & 0xff)

        # V1.76.0: with no memory lent for their pictures, the cards are their two colours, plain: 200 by 128 from 96,
        # 22 between them, at 298.
        for card in (1, 2, 3):                                                # Not the chosen one (it is raised).
            x = 96 + card * 222 + 170
            column = [brightness(x, 298 + dy) for dy in (4, 34, 70, 110)]
            self.assertEqual(column, sorted(column, reverse=True), card)      # Lighter at the top, darker down.
            self.assertGreater(column[0], column[-1] + 120, card)

    def test_what_each_section_is_for(self):
        said = re.search(r"arc_says\[XO_MENU_SECTIONS\] = \{(.*?)\};", SHELL, re.S).group(1)
        sentences = ["".join(eval("b" + piece).decode("latin-1") for piece in re.findall(r'"[^"]*"', part)) for part in
                     re.split(r",\s*\n?\s*(?=\")", said) if part.strip()]
        self.assertEqual(len(sentences), 7, sentences)
        self.assertEqual(sentences[0], "L'essentiel, \xe0 port\xe9e de main.")
        self.assertEqual(sentences[6], "La console et son \xe9tat.")
        for path in sorted((ROOT / "langues").glob("*.TXT")):
            keys = {line.split("=", 1)[0] for line in path.read_bytes().decode("latin-1").splitlines() if "=" in line and not line.startswith(";")}
            for sentence in sentences:
                self.assertIn(sentence, keys, path.name)


class Panel(ctypes.Structure):                          # include/shell.h, struct xo_shell_panel
    _fields_ = [("icon", ctypes.c_uint32), ("label", ctypes.c_char * 48), ("name", ctypes.c_char * 64), ("choices", ctypes.c_char_p * 6),
                ("icons", ctypes.c_uint32 * 6), ("count", ctypes.c_uint32), ("chosen", ctypes.c_uint32), ("danger", ctypes.c_uint32)]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class GuideTests(FaceTests):
    def panel(self):
        names = [b"Reprendre", b"Accueil", b"Volume"]
        p = Panel(1, b"Jeu ouvert", b"PS1", (ctypes.c_char_p * 6)(*names), (ctypes.c_uint32 * 6)(23, 0, 14), 3, 0, 3)
        ctypes.memset(self.k.buf, 0, ctypes.sizeof(self.k.buf))
        self.lib.xo_shell_panel(self.k.canvas, ctypes.byref(self.status), ctypes.byref(p))
        pitch = self.k.c.pitch
        return lambda x, y: self.k.buf[reference_index(x, y, pitch)]

    def test_the_guide_s_panel_is_a_sheet_at_the_right(self):
        self.use(ARC)
        at = self.panel()
        veil = at(100, 100)
        self.assertEqual({at(x, y) for x in range(20, 830, 30) for y in range(20, 700, 40)}, {veil})     # Left of it: the veil alone.
        self.assertNotEqual(at(900, 400), veil)                               # The sheet, from 840 to the edge,
        self.assertEqual(at(900, 5), at(1270, 715))                           # top to bottom.
        self.assertNotEqual(at(841, 300), at(900, 300))                       # Its edge, in the accent's colour.
        self.use(None)                                                        # Classique: the card in the middle, as before.
        at = self.panel()
        self.assertNotEqual(at(640, 360), at(100, 100))
        self.assertEqual(at(1270, 5), at(100, 100))


class SourceTests(unittest.TestCase):
    def test_the_chip_s_hooks(self):
        self.assertEqual(MAIN.count("if (!chip_arc_light_draw()) return 0xf6u;"), 2)       # Each way an image is composed.
        self.assertEqual(MAIN.count("if (!chip_arc_discs_draw()) return 0xf7u;"), 2)
        self.assertIn("if (kind == SLIDE_SECTIONS && xo_theme_value(XO_THEME_LAYOUT) == 3u) kind = SLIDE_PAGE;", MAIN)
        self.assertIn("if (slide.on || focus.due || focus.on || arc.turning || arc.lighting || arc.levelling || launch.on == 1u) moving = 1;", MAIN)
        off = MAIN[MAIN.index("static void chip_ui_off(u32 code) {"):]
        self.assertIn("xo_shell_arc(0);", off[:off.index("\n}\n")])                       # The face draws its discs again.
        turn = MAIN[MAIN.index("static u32 arc_turn(u32 section, u32 page) {"):]
        turn = turn[:turn.index("\n}\n")]
        self.assertIn("xo_theme_value(XO_THEME_LAYOUT) == 3u && slide.tint_right && chip_ui.on", turn)
        self.assertIn("#define ARC_SIDE 160u", MAIN)
        self.assertIn("xo_shell_arc_light(arc.light, ARC_LIGHT_W, ARC_LIGHT_H, ARC_LIGHT_W);", MAIN)

    def test_the_theme_and_the_version(self):
        self.assertIn(b"glissement=fondu", ARC)
        self.assertIn(b"disposition=arc", ARC)
        self.assertIn('#define XO_VERSION "V1.', (ROOT / "include/version.h").read_text(encoding="utf-8"))
        self.assertIn("arc_strip(c, x, y + scaled(c, 9), scaled(c, 62), scaled(c, 18), alpha);", SHELL)      # The top bar's mark.


if __name__ == "__main__":
    unittest.main()

"""V1.54.1 (the user's trial of the themes, 12 December 2026: "c'est pas mal mais il faut nettement les améliorer :
design, animation, texte et icône qui dépasse"):

- nothing past its place: the chosen card grows 12 points of 720 at most and its halo is 9 wide (inside the 28
  points between two cards); the pills are rounded squares, the pictogram up and the words down to leave them room;
  the glass's light line inside the top edge, away from the frame; Vitrine's button of the words' height with the
  small pictogram; the tiles' pictogram small, in their corner;
- the animation a theme may ask for ("animation"): "douce", the cards coming in one after the other from below when
  the section changes; "vive", and the chosen card's halo breathing (2.4 s a breath);
- Vitrine shows the last game's console on the right (its logo, else a pad); the tiles say the heat and the load
  with two gauges, and "Reprendre" as a button; the lights of the background take the theme's veils.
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
MOTION = 8


def theme(lib, text):
    t = ctypes.create_string_buffer(256)
    data = text.encode("latin-1")
    lib.xo_theme_read(data, len(data), t)
    lib.xo_theme_use(t)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class MotionTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def tearDown(self):
        self.lib.xo_theme_use(None)

    def test_the_words(self):
        for word, value in (("non", 0), ("douce", 1), ("vive", 2)):
            theme(self.lib, "animation=%s\n" % word)
            self.assertEqual(self.lib.xo_theme_value(MOTION), value)
        theme(self.lib, "animation=3\n")                                        # Words only.
        self.assertFalse(self.lib.xo_theme_value_given(MOTION))
        self.lib.xo_theme_use(None)
        self.assertEqual(self.lib.xo_theme_value(MOTION), 0)                    # Classique: as before.

    def faces(self, text, times):
        k = Canvas(self.lib, 1280, 720)
        tc = Config(0x1e000000, 1280, 720, 1280, 1280 * 736 * 4)
        buf = (ctypes.c_uint32 * (tc.bytes // 4))()
        self.lib.xo_console_init(ctypes.byref(tc), buf, tc.bytes, 0x00102030)
        self.lib.xo_menu_start(ctypes.byref(MenuInfo(0, 0x1000, 0, k.c)))
        # The menu is the whole process's: a module run before may have left a page open or another section
        # chosen (seen now and then: every point read was empty). Back to the main menu's first section.
        for buttons in [0x2000] * 8 + [0x0200] * 8:
            if buttons == 0x2000 and self.lib.xo_menu_screen() == 0:
                continue
            if buttons == 0x0200 and self.lib.xo_menu_section() == 0:
                break
            press = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
            self.lib.xo_menu_input(ctypes.byref(press))
            press.buttons = 0
            self.lib.xo_menu_input(ctypes.byref(press))
        self.lib.xo_shell_reset()
        theme(self.lib, text)
        status = Status(b"21:30", b"V1.54.1", b"", 1, 54, 12, 23, 0, b"", 0, 0, 0)
        self.lib.xo_shell_face(k.canvas, 5000, 0, ctypes.byref(status), 1)
        state = PadState(1, 0x0200, 0, 0, 0, 0, 0, 0)                          # RB: Programmes, its cards coming in.
        self.lib.xo_menu_input(ctypes.byref(state))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))
        shots = []
        for now in times:
            ctypes.memset(k.buf, 0, ctypes.sizeof(k.buf))
            self.lib.xo_shell_face(k.canvas, now, 0, ctypes.byref(status), 1)
            # Several columns: with an even number of cards the middle of the screen is the gap between two
            # (how many programs there are is the whole process's too).
            shots.append([k.buf[reference_index(x, y, k.c.pitch)] for x in range(120, 1180, 40) for y in range(200, 640, 4)])
        return shots

    def test_the_cards_come_in(self):
        early, late = self.faces("animation=douce\n", (6000 + 40, 9000))
        self.assertNotEqual(early, late)                                        # Still coming.
        self.lib.xo_theme_use(None)                                             # Classique: still once it has come.
        self.assertFalse(self.lib.xo_shell_moving(20000, 1))

    def test_the_halo_breathes_only_when_lively(self):
        theme(self.lib, "halo=200\nanimation=vive\n")
        self.assertTrue(self.lib.xo_shell_moving(90000, 1))
        theme(self.lib, "halo=200\nanimation=douce\n")
        self.lib.xo_shell_reset()
        self.assertIn("if (xo_theme_value(XO_THEME_MOTION) < 2u || !halo) return halo;", SHELL)


class FormTests(unittest.TestCase):
    def test_nothing_past_its_place(self):
        self.assertIn("int e = scaled(c, 3) * i;", SHELL)                        # The halo: 9 points.
        self.assertIn("static const u32 value_most[XO_THEME_VALUES] = {255u, 255u, 255u, 255u, 12u,",
                      (ROOT / "kernel/theme.c").read_text(encoding="utf-8"))
        self.assertIn("xo_paint_round(c, x - pad, y - pad, icon + 2 * pad, icon + 2 * pad, (icon + 2 * pad) / 3", SHELL)
        self.assertEqual(SHELL.count("(logo ? 0 : pill_room(c))"), 2)
        self.assertEqual(SHELL.count("(logo ? 0 : 2 * pill_room(c))"), 2)
        self.assertIn("int icon = (int)f->marks->size, bh = (int)f->body->height + scaled(c, 22)", SHELL)
        self.assertIn("xo_paint_icon(c, f->marks, icon, x + w - pad - mark", SHELL)
        self.assertIn("y + scaled(c, 6), w - 2 * r", SHELL)                     # The glass's line, inside.

    def test_the_lights_and_the_cover(self):
        self.assertIn("xo_theme_given(veil) ? xo_theme_colour(veil) : 0xb9b0ffu", PAINT)
        self.assertIn("const u32 *logo = xo_menu_resume_logo(&lw, &lh);", SHELL)

    def test_the_themes_move(self):
        for folder, word in (("Neon", "douce"), ("Douce", "douce"), ("Vitrine", "douce"), ("Tuiles", "douce"),
                             ("Couchant", "douce")):               # V1.71.0: Néon too (tests/test_v1530.py).
            self.assertIn("animation=" + word, (ROOT / "themes" / folder / "THEME.TXT").read_bytes().decode("latin-1"))


if __name__ == "__main__":
    unittest.main()

"""V1.54.0 (the user's "écris-les" then "Oui, continue", 12 December 2026: the drafts B and C of
work/maquettes/interface-brouillons.html; docs/THEMES.md): a theme may lay Accueil out its own way.

- "disposition=vitrine" (B): the last game played in large, its console, a button "Reprendre", the other cards in a
  row below with their reflection; up and down go between the button and the row;
- "disposition=tuiles" (C): "Bonjour" or "Bonsoir", the date and the clock, then the cards as tiles of their
  sections' colours, each saying what is going on (the last game, the key, the programs, the Wi-Fi, the system),
  in the rows the cross goes by;
- the last game given to its emulator is kept in Games\\DERNIER.TXT (written as the favourites are, only when it is
  another one) and read at power-on; "Reprendre", first in Accueil with such a theme, opens its card (its saved
  state offered there as from any list);
- Classique and the themes without "disposition" keep Accueil as it was: no card "Reprendre".
"""
import ctypes
import os
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
sys.path.insert(0, str(ROOT / "scripts"))
import test_v1280  # noqa: E402
from native_video import Config, MenuInfo, load_renderer  # noqa: E402
from test_interface import Canvas, Status, reference_index  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
SHELL = (ROOT / "kernel/shell.c").read_text(encoding="utf-8")
NL = chr(10)
LAYOUT = 7


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


def word(rgb):
    return (rgb & 0xff) << 24 | (rgb & 0xff00) << 8 | (rgb & 0xff0000) >> 8


def theme(lib, text):
    t = ctypes.create_string_buffer(256)
    data = text.encode("latin-1")
    lib.xo_theme_read(data, len(data), t)
    lib.xo_theme_use(t)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ResumeTests(test_v1280.Base):
    def tearDown(self):
        self.lib.xo_theme_use(None)
        self.lib.xo_menu_set_resume(b"", b"", 64)
        super().tearDown()

    def labels(self):
        return [self.lib.xo_menu_entry_label(0, i).decode("latin-1") for i in range(self.lib.xo_menu_entries(0))]

    def test_only_with_a_layout_and_a_last_game(self):
        self.lib.xo_menu_set_resume("Aventure des Lucioles".encode("latin-1"), b"Super Nintendo", 64)
        self.lib.xo_theme_use(None)
        self.assertEqual(self.labels()[0], "Cl\xe9 USB")                       # Classique: as it was.
        theme(self.lib, "disposition=vitrine\n")
        self.assertEqual(self.lib.xo_theme_value(LAYOUT), 1)
        self.assertEqual(self.labels()[:2], ["Reprendre", "Cl\xe9 USB"])
        self.assertEqual(self.lib.xo_menu_entry_detail(0, 0).decode("latin-1"), "Aventure des Lucioles")
        self.lib.xo_menu_set_resume(b"", b"", 64)
        self.assertEqual(self.labels()[0], "Cl\xe9 USB")                       # No last game: no card.

    def test_reprendre_and_the_cross(self):
        self.lib.xo_menu_set_resume(b"Baie des Cometes", b"NES", 64)
        theme(self.lib, "disposition=vitrine\n")
        self.section(0)
        self.press(test_v1280.RIGHT)                                           # The page written again.
        while self.lib.xo_menu_selection() != 0:
            self.press(test_v1280.RIGHT)
        self.assertIn("> REPRENDRE : BAIE DES COMETES", self.lines())
        self.press(0x0002)                                                     # DOWN: the row.
        self.assertEqual(self.lib.xo_menu_selection(), 1)
        self.press(0x0001)                                                     # UP: the button again.
        self.assertEqual(self.lib.xo_menu_selection(), 0)
        self.assertEqual(self.press(test_v1280.A), test_v1280.ACTION("XO_ACTION_RESUME"))


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class DrawingTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def tearDown(self):
        self.lib.xo_theme_use(None)
        self.lib.xo_menu_set_resume(b"", b"", 64)

    def face(self, text):
        k = Canvas(self.lib, 1280, 720)
        tc = Config(0x1e000000, 1280, 720, 1280, 1280 * 736 * 4)
        buf = (ctypes.c_uint32 * (tc.bytes // 4))()
        self.lib.xo_console_init(ctypes.byref(tc), buf, tc.bytes, 0x00102030)
        self.lib.xo_menu_start(ctypes.byref(MenuInfo(0, 0x1000, 0, k.c)))
        self.lib.xo_menu_set_resume(b"Aventure des Lucioles", b"Super Nintendo", 64)
        self.lib.xo_shell_reset()
        theme(self.lib, text)
        status = Status(b"21:30", b"V1.54.0", b"jeu. 11 dec.", 1, 54, 12, 23, 0, b"", 0, 0, 0)
        for now in (5000, 65000):
            self.lib.xo_shell_face(k.canvas, now, 0, ctypes.byref(status), 0)
        return {k.buf[reference_index(x, y, k.c.pitch)] for y in range(0, 720, 2) for x in range(0, 1280, 2)}

    def test_vitrine_s_button(self):
        drawn = self.face("disposition=vitrine\njeux=#FFB347\n")
        self.assertIn(word(0xffb347), drawn)                                    # "Reprendre", in Jeux' colour.

    def test_the_tiles_colours(self):
        drawn = self.face("disposition=tuiles\njeux=#FF9F43\nfichiers=#F7C948\nreglages=#4FC3F7\nsysteme=#8F7BFF\n")
        for colour in (0xff9f43, 0xf7c948, 0x4fc3f7, 0x8f7bff):                 # Each tile its section's edge.
            self.assertIn(word(colour), drawn, hex(colour))

    def test_the_drafts_written(self):
        for folder, layout in (("Vitrine", "disposition=vitrine"), ("Tuiles", "disposition=tuiles")):
            self.assertIn(layout, (ROOT / "themes" / folder / "THEME.TXT").read_bytes().decode("latin-1"))


class FormTests(unittest.TestCase):
    def test_the_last_game_kept(self):
        play = function(MAIN, "static void game_play(void) {")
        self.assertLess(play.index("last_played(console, g);"), play.index("run_program(fs, &emulator"))
        kept = function(MAIN, "static void last_played(u32 console, const struct xo_game *g) {")
        # V1.76.0, V1.77.0: what was played before is kept too, of every kind (kernel/games.c, xo_recents_note: the same
        # thing again changes nothing); the list is the key's APP\\DERNIERS.TXT.
        self.assertIn("r.kind = XO_RECENT_GAME;", kept)
        self.assertIn("recent_note(&r);", kept)
        noted = function(MAIN, "static void recent_note(const struct xo_recent *fresh) {")
        self.assertIn("if (count == 0xffffffffu) return;           /* The head already. */", noted)
        self.assertIn("xo_disk_key_replace(recents_path(), RECENTS_FILE, text, bytes, fatx_stamp(), &written)", noted)
        self.assertIn('#define LAST_FILE "DERNIER.TXT"', MAIN)
        self.assertIn("last_load(fs, games);", function(MAIN, "static void favorites_load(void) {"))

    def test_reprendre_opens_the_card(self):
        # V1.76.0: the card chosen among the games kept (the one card of these layouts: the last game).
        self.assertIn('shelf_from(&game, 1, "Reprendre");', MAIN)
        self.assertIn("static void favorites_open(void) { shelf_from(fav.list, fav.count, \"Favoris\"); }", MAIN)

    def test_classique_s_accueil_untouched(self):
        face = function(SHELL, "static void sections_face(")
        self.assertIn("if (section == XO_MENU_SECTION_HOME && layout) {", face)


if __name__ == "__main__":
    unittest.main()

"""V1.52.0 (the user's "les thèmes, ce serait pas mieux de les dissocier du noyau pour en créer autant que l'on veut ?",
then "Oui, commence", 12 December 2026; docs/THEMES.md):

- a theme is a folder on the key, APP\\Themes\\<name>\\, with its THEME.TXT ("carte=#17183F", "nom=Néon") and, if it
  wants one, FOND.JPG or FOND.PNG: never code; the kernel keeps the drawing;
- each colour a theme leaves out stays Classique's, the interface as it was, built in: the theme when none is chosen
  or when the chosen one cannot be read;
- a theme may give each section of the menu its colour (the cards, the tab, the frames of that section);
- its picture is drawn under the menu, stretched to the screen, instead of the gradient and its waves;
- Réglages > Personnalisation > Thème goes from one to the next, as the language does; REGLAGES.SAV (version 9)
  keeps the theme's folder; the journal says its number, never its name;
- two themes are written: Coucher de soleil (a colour a section) and Néon (one accent), in themes/.
"""
import ctypes
import os
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
sys.path.insert(0, str(ROOT / "scripts"))
from native_video import Config, MenuInfo, PadState, load_renderer  # noqa: E402
from test_interface import Canvas, Status, reference_index  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
THEME = (ROOT / "kernel/theme.c").read_text(encoding="utf-8")
PAINT = (ROOT / "kernel/paint.c").read_text(encoding="utf-8")
SHELL = (ROOT / "kernel/shell.c").read_text(encoding="utf-8")
NL = chr(10)
COLOURS = ("fond_haut fond_bas voile1 voile2 voile3 texte texte_vif texte_doux sombre carte bord pastille panneau accent "
           "accent_clair carte_choisie ligne_choisie accueil programmes jeux multimedia fichiers reglages systeme").split()
RELIEF = ("halo", "ombre", "verre", "pastilles", "grossir", "titres", "fond_anime", "disposition", "animation", "glissement", "fond_mouvement",
          "verre_depoli")   # V1.53.0 to V1.69.0.
CLASSIQUE = {"fond_haut": 0x0b1026, "fond_bas": 0x17143c, "texte": 0xe8ecf8, "texte_vif": 0xffffff, "texte_doux": 0x8090b0,
             "sombre": 0x05060d, "carte": 0x17183f, "bord": 0x2a2f55, "pastille": 0x2a2f55, "panneau": 0x0e1230}


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


def word(rgb):
    return (rgb & 0xff) << 24 | (rgb & 0xff00) << 8 | (rgb & 0xff0000) >> 8


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ThemeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def tearDown(self):
        self.lib.xo_theme_use(None)

    def read(self, text):
        t = ctypes.create_string_buffer(256)
        data = text.encode("latin-1")
        count = self.lib.xo_theme_read(data, len(data), t)
        return count, t

    def name(self, t):
        return ctypes.string_at(ctypes.addressof(t) + 4 + 4 * len(COLOURS)).decode("latin-1")

    def test_classique_is_the_interface_as_it_was(self):
        self.lib.xo_theme_use(None)
        for k, key in enumerate(COLOURS):
            self.assertFalse(self.lib.xo_theme_given(k), key)
            if key in CLASSIQUE:
                self.assertEqual(self.lib.xo_theme_colour(k), CLASSIQUE[key], key)
        for old in ("#define CARD 0x17183fu", "#define WHITE 0xe8ecf8u"):     # No colour left in the drawing.
            self.assertNotIn(old, SHELL)
        self.assertIn("if (!own && !section) return base;", SHELL)              # Réglages' colour, as before.

    def test_a_file(self):
        count, t = self.read("; une note\r\nnom=N\xe9on\r\n  Carte = #170A35 \r\nbord=3d1f7a\r\njeux=#FFB347\r\n"
                             "texte=#12345\r\ninconnu=#FFFFFF\r\naccent=rouge\r\ncarte=#000001\r\n")
        self.assertEqual(count, 3)                                             # carte (twice: the last), bord, jeux.
        self.assertEqual(self.name(t), "N\xe9on")
        self.lib.xo_theme_use(t)
        self.assertEqual(self.lib.xo_theme_colour(COLOURS.index("carte")), 0x000001)
        self.assertEqual(self.lib.xo_theme_colour(COLOURS.index("bord")), 0x3d1f7a)
        self.assertEqual(self.lib.xo_theme_colour(COLOURS.index("texte")), CLASSIQUE["texte"])   # Not a colour: left out.
        self.assertFalse(self.lib.xo_theme_given(COLOURS.index("accent")))
        self.assertTrue(self.lib.xo_theme_given(COLOURS.index("jeux")))
        before = self.lib.xo_theme_sets()
        self.lib.xo_theme_use(None)
        self.assertEqual(self.lib.xo_theme_sets(), before + 1)                 # What is drawn, again.
        self.assertEqual(self.read("")[0], 0)

    def test_the_themes_written(self):
        names = {}
        for folder in sorted((ROOT / "themes").iterdir()):
            with self.subTest(folder.name):
                self.assertLessEqual(len(folder.name), 12)
                raw = (folder / "THEME.TXT").read_bytes()
                self.assertLess(len(raw), 16 * 1024)
                text = raw.decode("latin-1")
                given = [line.split("=")[0] for line in text.splitlines() if "=" in line and not line.startswith(";")]
                colours = [k for k in given if k != "nom"]
                self.assertEqual(sorted(set(colours) - set(COLOURS) - set(RELIEF)), [])    # V1.53.0: the relief too.
                count, t = self.read(text)
                self.assertEqual(count, len(colours))
                names[folder.name] = self.name(t)
        self.assertEqual(names, {"Abysses": "Abysses", "Arc": "Arc", "Aurore": "Aurore", "Braise": "Braise", "Clair": "Clair", "Cosmos": "N\xe9buleuse",
                                 "Couchant": "Coucher de soleil", "Douce": "\xc9volution douce", "Foret": "For\xeat",
                                 "Horizon": "Horizon", "Minuit": "Minuit", "Neon": "N\xe9on", "Tuiles": "Tuiles vivantes",
                                 "Vitrine": "Vitrine"})                      # V1.71.0: thirteen (tests/test_v1710.py).

    def face(self, section, data):
        k = Canvas(self.lib, 1280, 720)
        text_config = Config(0x1e000000, 1280, 720, 1280, 1280 * 736 * 4)
        text = (ctypes.c_uint32 * (text_config.bytes // 4))()
        self.lib.xo_console_init(ctypes.byref(text_config), text, text_config.bytes, 0x00102030)
        self.lib.xo_menu_start(ctypes.byref(MenuInfo(0, 0x1000, 0, k.c)))
        self.lib.xo_shell_reset()
        if data is None:
            self.lib.xo_theme_use(None)
        else:
            t = ctypes.create_string_buffer(256)
            self.lib.xo_theme_read(data, len(data), t)
            self.lib.xo_theme_use(t)
        state = PadState(1, 0x0200, 0, 0, 0, 0, 0, 0)
        while self.lib.xo_menu_section() != section:
            state.buttons = 0x0200
            self.lib.xo_menu_input(ctypes.byref(state))
            state.buttons = 0
            self.lib.xo_menu_input(ctypes.byref(state))
        status = Status(b"21:30", b"V1.52.0", b"", 1, 54, 12, 23, 0, b"", 0, 0, 0)
        for now in (5000, 65000):
            self.lib.xo_shell_face(k.canvas, now, 0, ctypes.byref(status), 0)
        return {k.buf[reference_index(x, y, k.c.pitch)] for y in range(0, 720, 2) for x in range(0, 1280, 2)}

    def test_a_colour_a_section(self):
        # V1.71.0: Couchant has one accent now; Évolution douce keeps a colour a section (no picture is given here).
        douce = (ROOT / "themes/Douce/THEME.TXT").read_bytes()
        games = self.face(2, douce)
        self.assertIn(word(0xff9f43), games)                                   # Jeux: its frame, its tab.
        self.assertNotIn(word(0xff9f43), self.face(2, None))
        self.assertIn(word(0x3fcf8e), self.face(3, douce))                      # Multimédia: its own.
        self.assertIn(word(0x8f7bff), self.face(2, None))                       # Classique: Réglages' violet.

    def test_the_picture_under_the_menu(self):
        k = Canvas(self.lib, 1280, 720)
        backdrop = ctypes.create_string_buffer(4 * (8 + 3 * 1920 + 8))
        points = (ctypes.c_uint32 * (4 * 2))(*[word(0x102030 + i) for i in range(8)])
        self.lib.xo_theme_use(None)
        self.lib.xo_theme_picture(points, 4, 2)
        self.lib.xo_backdrop_prepare(backdrop, 1280, 720, 5000, 0)
        self.lib.xo_backdrop_rows(k.canvas, backdrop, 0, 720)
        at = lambda x, y: k.buf[reference_index(x, y, k.c.pitch)]   # noqa: E731
        self.assertEqual(at(0, 0), points[0])
        self.assertEqual(at(1279, 0), points[3])                                # Stretched: 320 points a point.
        self.assertEqual(at(640, 719), points[6])
        self.lib.xo_theme_picture(None, 0, 0)
        self.lib.xo_backdrop_rows(k.canvas, backdrop, 0, 720)
        self.assertNotEqual(at(0, 0), points[0])                                # The gradient again.


import test_v1280  # noqa: E402


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class MenuTests(test_v1280.Base):
    def open_look(self):
        self.section(5)
        for _ in range(2):
            self.press(0x0008)                                                  # RIGHT: Personnalisation.
        self.press(0x1000)
        for _ in range(3):
            self.press(0x0002)                                                  # DOWN: Thème, the fourth.

    def test_without_themes(self):
        self.lib.xo_menu_set_themes(None, 0, 0)
        self.open_look()
        self.assertIn("> THEME : CLASSIQUE", self.lines())
        self.assertIn("AUTRES THEMES : LEURS DOSSIERS DANS APP\\THEMES, SUR LA CLE.", self.lines())
        self.assertEqual(self.press(0x1000), 0)                                 # Nothing to go to.

    def test_from_one_to_the_next(self):
        names = b"".join(n.encode("latin-1").ljust(24, b"\0") for n in ("Coucher de soleil", "N\xe9on"))
        self.lib.xo_menu_set_themes(names, 2, 0)
        self.open_look()
        self.assertNotIn("AUTRES THEMES : LEURS DOSSIERS DANS APP\\THEMES, SUR LA CLE.", self.lines())
        self.assertEqual(self.press(0x1000), test_v1280.ACTION("XO_ACTION_SETTINGS"))
        self.assertEqual(self.lib.xo_menu_theme(), 1)
        self.assertIn("> THEME : COUCHER DE SOLEIL", self.lines())              # The page stays, the row too.
        self.press(0x1000)
        self.assertIn("> THEME : NEON", self.lines())
        self.press(0x1000)
        self.assertEqual(self.lib.xo_menu_theme(), 0)                           # Round, Classique again.
        self.lib.xo_menu_set_themes(None, 0, 0)


class FormTests(unittest.TestCase):
    def test_the_key_s_themes(self):
        scan = function(MAIN, "LITTLE static void themes_scan(struct xo_fat *fs, u8 *file) {")
        self.assertIn("!e->directory || !n || n > SETTINGS_THEME", scan)
        self.assertIn("looks.count--;                  /* No THEME.TXT: not a theme. */", scan)
        read = function(MAIN, "SMALL static u32 theme_file(struct xo_fat *fs, u32 k, u8 *file, u32 *dir) {")
        self.assertIn("size > XO_THEME_FILE_MOST", read)
        load = function(MAIN, "SMALL static void theme_load(u32 k) {")
        self.assertLess(load.index("xo_theme_use(0);"), load.index("xo_heap_give(looks.picture);"))   # Never drawn from freed memory.
        self.assertNotIn("looks.folder", load.split("xo_netlog_line")[0].split("u32 n = put(line")[1])   # Its number, never its name.
        picture = function(MAIN, "SMALL static u32 theme_picture(struct xo_fat *fs, u32 dir, u32 *width, u32 *height) {")
        self.assertIn("size > THEME_PICTURE_FILE_MOST", picture)
        self.assertIn("*width * *height > THEME_PICTURE_POINTS", picture)
        self.assertIn("xo_heap_give(work);", picture)
        self.assertLess(MAIN.index("languages_start();"), MAIN.index("themes_start();                     /* V1.52.0. */"))
        self.assertIn("if (xo_menu_theme() != looks.loaded) theme_load(xo_menu_theme());", MAIN)
        self.assertIn("xo_theme_sets() * 0x2545f491u", MAIN)

    def test_kept_in_version_9(self):
        save = function(MAIN, "static void settings_write(u32 quiet) {")
        self.assertIn("{'X', 'O', 'U', 'I', 14u,", save)                    # V1.72.0: version 12.
        self.assertIn("data[19 + k] = (u8)looks.folder[looks.loaded - 1u][k];", save)
        self.assertIn("#define SETTINGS_OLD 39u", MAIN)
        self.assertIn("#define SETTINGS_THEME 12u", MAIN)
        load = function(MAIN, "static void settings_load(void) {")
        self.assertIn("(data[4] == 8u && length >= 19u)", load)                 # Version 8 still read.

    def test_the_drawing_stays_the_kernel_s(self):
        self.assertIn("*at(c, x, y) = row[", PAINT)
        self.assertNotRegex(THEME, r"#include\s*<")
        self.assertIn('"kernel/theme.c"', (ROOT / "scripts/build.py").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()

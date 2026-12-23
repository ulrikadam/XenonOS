"""V1.51.0 (the user's "donne moi ton plan pour la traduction de tout l'OS dans d'autres langues", then "Oui,
commence"): the interface in another language, against the kernel's own code built for the PC:

- kernel/lang.c: a file's lines found whole, with their numbers taken out ("#"), piece by piece between their "·"
  (the spaces around kept), by a beginning ("*": the rest kept, a name); notes, "@nom", empty translations, twice
  the same text, lines ending in CR; French again; a text the file does not have stays as it is, and is told;
- langues/EN.TXT: well made (Latin-1, one text a line, the same "#" and "*" on both sides, no text twice, a name),
  read whole by the kernel's code, and it says every text the menus, the files, the pages and the drawing write;
- kernel/menu.c: Réglages › Langue et région › Langue de l'interface goes from French to the languages of the key
  and back (A, left and right), XO_ACTION_SETTINGS; its value on the text screen; the line about other languages
  only when the key has none;
- the drawing: the sections, the cards, a sub-menu of Réglages and the keys drawn in English; the text screen
  stays French; nothing French left on those pages but names;
- by the form, kernel/main.c: APP\\Langues read, the language kept in REGLAGES.SAV version 8 by two capitals, French
  when its file cannot be read, the journal saying a code and a number only; the kernel never sets xo_lang_missed."""
import ctypes
import os
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import test_v1280  # noqa: E402
import textes  # noqa: E402
from native_video import Config, MenuInfo, load_renderer  # noqa: E402
from test_interface import Canvas, Status, View  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
LANG = (ROOT / "kernel/lang.c").read_text(encoding="utf-8")
EN = ROOT / "langues/EN.TXT"
NL = chr(10)
A, B, LEFT, RIGHT, DOWN = 0x1000, 0x2000, 0x0004, 0x0008, 0x0002
MISSED = ctypes.CFUNCTYPE(None, ctypes.c_char_p)
ORDER_TEXT = 5


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


class Language:
    """A language file given to the kernel's code, its memory kept while it is the language."""

    def __init__(self, lib, data, slots=1024):
        self.lib = lib
        self.data = ctypes.create_string_buffer(data, len(data) + 1)
        self.slots = (ctypes.c_uint32 * slots)()
        self.count = lib.xo_lang_set(self.data, len(data), self.slots, slots)

    def __call__(self, french):
        raw = french.encode("latin-1")                      # Kept while read: xo_lang may give it back.
        return ctypes.string_at(self.lib.xo_lang(raw)).decode("latin-1")

    def close(self):
        self.lib.xo_lang_set(None, 0, None, 0)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class LangTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        self.missed = []
        self.hook = MISSED(lambda text: self.missed.append(text.decode("latin-1")))
        ctypes.c_void_p.in_dll(self.lib, "xo_lang_missed").value = ctypes.cast(self.hook, ctypes.c_void_p).value

    def tearDown(self):
        ctypes.c_void_p.in_dll(self.lib, "xo_lang_missed").value = None
        self.lib.xo_lang_set(None, 0, None, 0)

    def test_whole_numbers_pieces_and_beginnings(self):
        said = Language(self.lib, "; a note=never a text\r\n@nom=Essai\r\nRetour=Back\r\n# jeux=# games\r\npage # sur #=page # of #\r\n"
                        "Absent de la cl\xe9 : *=Not on the key: *\r\nTaille : # Mo=Size: # MB\r\nRetour=Second\r\nVide=\r\n"
                        "1,5 # x=no".encode("latin-1"))
        self.assertEqual(said.count, 6)                                     # Not the note, the name, the empty one.
        self.assertEqual(said("Retour"), "Back")                            # The first of two.
        self.assertEqual(said("554 jeux"), "554 games")
        self.assertEqual(said("Taille : 1,5 Mo"), "Size: 1,5 MB")           # A number with its comma, whole.
        self.assertEqual(said("40 jeux \xb7 page 2 sur 26"), "40 games \xb7 page 2 of 26")
        self.assertEqual(said("Retour  \xb7  12 jeux"), "Back  \xb7  12 games")    # The spaces around kept.
        self.assertEqual(said("Inconnu \xb7 3 jeux"), "Inconnu \xb7 3 games")  # A piece it has not: as it is.
        self.assertEqual(said("Absent de la cl\xe9 : XNES.XOA"), "Not on the key: XNES.XOA")
        self.assertEqual(self.missed, [])
        self.assertEqual(said("Vide"), "Vide")                              # No translation: French.
        self.assertEqual(said("Rien \xe0 voir"), "Rien \xe0 voir")
        self.assertEqual(self.missed, ["Vide", "Rien \xe0 voir"])          # Told.
        self.assertEqual(said("1993"), "1993")                              # No letter: never asked.
        self.assertEqual(said("; a note"), "; a note")
        self.assertEqual(said("@nom"), "@nom")
        said.close()
        self.assertEqual(said("Retour"), "Retour")                          # French again.

    def test_what_is_refused(self):
        for slots in (8, 100):                                              # Too few, not a power of two.
            self.assertEqual(Language(self.lib, b"Retour=Back", slots).count, 0)
        self.assertEqual(Language(self.lib, b"; only a note\n@nom=x").count, 0)
        self.assertEqual(Language(self.lib, b"Retour=Back").count, 1)
        self.assertEqual(Language(self.lib, b"\n".join(b"T%d=x" % i for i in range(20)), 16).count, 8)   # Half the slots.

    def test_copy_ends_and_cuts(self):
        said = Language(self.lib, b"Retour=Back to where it was")
        out = ctypes.create_string_buffer(8)
        self.assertEqual(self.lib.xo_lang_copy(out, 8, b"Retour"), 7)
        self.assertEqual(out.value, b"Back to")


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class FileTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()
        cls.raw = EN.read_bytes()
        cls.text = cls.raw.decode("latin-1")
        cls.pairs = textes.file_lines(EN)

    def tearDown(self):
        self.lib.xo_lang_set(None, 0, None, 0)

    def test_well_made(self):
        self.assertNotIn(b"\r", self.raw)
        self.assertNotIn(b"\xef\xbb\xbf", self.raw[:3])                     # Latin-1, never UTF-8.
        self.assertIn("@nom=English", self.text.splitlines())
        keys = []
        for line in self.text.splitlines():
            if not line or line.startswith(";") or line.startswith("@"):
                continue
            self.assertIn("=", line)
            key, value = line.split("=", 1)
            keys.append(key)
            self.assertTrue(key and value, line)
            self.assertEqual(key.count("#"), value.count("#"), line)
            self.assertEqual(key.count("*"), value.count("*"), line)
            self.assertLessEqual(key.count("*"), 1, line)                  # V1.51.2: a hole anywhere, one.
            self.assertLess(len(value), 112, line)
            self.assertFalse([c for c in value if not (32 <= ord(c) < 127 or 160 <= ord(c) < 256)], line)
        self.assertEqual(len(keys), len(set(keys)))
        self.assertEqual(len(keys), len([k for k in self.pairs if not k.startswith("@")]))
        self.assertEqual(Language(self.lib, self.raw, 8192).count, len(keys))   # The kernel's code reads them all.

    def test_every_language(self):
        """Each file of langues/ (V1.51.0, the user's "écris toutes les langues qui ne demandent pas d'autre police"):
        the same texts as English, well made, read whole by the kernel's code; 24 at most, two letters of its file
        each, its name in the menu's room."""
        import langues
        english, _, _ = langues.lines(EN)
        files = sorted(EN.parent.glob("*.TXT"))
        self.assertLessEqual(len(files), 24)                               # XO_MENU_LANGUAGES.
        codes = set()
        for path in files:
            with self.subTest(path.name):
                name, problems = langues.check(path, english)
                self.assertEqual(problems, [])
                self.assertLessEqual(len(name), 23)                         # XO_MENU_LANGUAGE_NAME.
                self.assertLessEqual(len(path.name), 15)
                self.assertNotIn(path.name[:2].upper(), codes)              # REGLAGES.SAV keeps two letters.
                codes.add(path.name[:2].upper())
                self.assertEqual(Language(self.lib, path.read_bytes(), 8192).count, len(english))
                self.lib.xo_lang_set(None, 0, None, 0)

    def test_every_text_drawn_is_said(self):
        names = {"Xe", "XenonOS", "XenonOS ", "Wi-Fi", "Emulator", "HomeBrew", "=r", "ao\xfbt", "jeu",
                 "Le dossier XENONOS/",                                     # Glued to a name: left French.
                 "Music", "Pictures", "Video", "Videos", "Audio", "Photos", "Films",    # Folders looked for: names.
                 "Arc"}                                                     # V1.86.0: the theme folder to start with.
        internal = re.compile(r"^[a-z][a-z' ,:^0-9.()-]*$")                 # The checks' own words, in English.
        found = textes.texts()
        drawn = {"menu.c", "files.c", "shell.c", "wifiscan.c", "main.c"}
        missing = [t for t, where in found.items() if where in drawn and t.strip() == t and t not in names
                   and not internal.match(t) and t not in self.pairs and re.sub(r"\d+", "#", t) not in self.pairs]
        self.assertEqual(missing, [])


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class MenuTests(test_v1280.Base):
    open_group = test_v1280.SettingsTests.open_group

    def tearDown(self):
        self.lib.xo_menu_set_languages(None, 0, 0)
        self.lib.xo_lang_set(None, 0, None, 0)

    def names(self, *names):
        self.kept_names = b"".join(n.encode("latin-1").ljust(24, b"\0") for n in names)
        return self.kept_names

    def test_from_french_to_the_key_s_languages_and_back(self):
        self.lib.xo_menu_set_languages(self.names("English", "Espa\xf1ol"), 2, 0)
        self.open_group(3)
        self.assertEqual(self.rows()[0], "LANGUE DE L'INTERFACE : FRANCAIS")
        self.assertNotIn("AUTRES LANGUES : LEURS FICHIERS DANS APP\\LANGUES, SUR LA CLE.", self.lines())
        self.assertEqual(self.press(A), test_v1280.ACTION("XO_ACTION_SETTINGS"))
        self.assertEqual((self.lib.xo_menu_language(), self.rows()[0]), (1, "LANGUE DE L'INTERFACE : ENGLISH"))
        self.assertEqual(self.press(RIGHT), test_v1280.ACTION("XO_ACTION_SETTINGS"))
        self.assertEqual((self.lib.xo_menu_language(), self.rows()[0]), (2, "LANGUE DE L'INTERFACE : ESPANOL"))
        self.press(RIGHT)
        self.assertEqual((self.lib.xo_menu_language(), self.rows()[0]), (0, "LANGUE DE L'INTERFACE : FRANCAIS"))
        self.press(LEFT)
        self.assertEqual(self.lib.xo_menu_language(), 2)
        self.lib.xo_menu_set_languages(self.names("English"), 1, 0)        # The caller's word: French after all.
        self.assertEqual(self.lib.xo_menu_language(), 0)
        self.lib.xo_menu_set_languages(self.names("English"), 1, 5)        # None such: French.
        self.assertEqual(self.lib.xo_menu_language(), 0)

    def test_none_on_the_key(self):
        self.open_group(3)
        self.assertIn("AUTRES LANGUES : LEURS FICHIERS DANS APP\\LANGUES, SUR LA CLE.", self.lines())
        self.assertEqual(self.press(A), 0)
        self.assertEqual(self.lib.xo_menu_language(), 0)
        self.assertEqual(self.press(RIGHT), 0)

    def test_the_view_in_english_the_text_screen_in_french(self):
        english = Language(self.lib, EN.read_bytes(), 8192)
        self.lib.xo_menu_set_languages(self.names("English"), 1, 1)
        self.open_group(3)
        view = View.from_address(self.lib.xo_view_now())
        self.assertEqual(view.title, b"Language")
        self.assertEqual([(view.row[i].label, view.row[i].detail) for i in range(view.rows)],
                         [(b"Interface language", b"English"), (b"Time zone", b"Paris, Brussels (UTC+1)"),
                          (b"Keyboard language", b"AZERTY France"),
                          (b"Weather location", b"None"), (b"Temperature in", b"\xb0C")])     # V1.78.0.
        self.assertEqual(view.place, b"The language, the local time, the keyboard. Left and right: change.")
        self.assertEqual(self.lines()[0], "LANGUE ET REGION")                # The text screen: French.
        self.assertEqual([view.key[i].label for i in range(view.keys)], [b"Choisir", b"Ouvrir", b"Sous-menu", b"Retour"])   # Said when drawn.
        english.close()


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class DrawingTests(unittest.TestCase):
    """kernel/shell.c: the sections and Réglages drawn in English, nothing French left on them but names."""

    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        self.k = Canvas(self.lib, 1280, 720)
        self.text_config = Config(0x1e000000, 1280, 720, 1280, 1280 * 736 * 4)
        self.text = (ctypes.c_uint32 * (self.text_config.bytes // 4))()
        self.lib.xo_console_init(ctypes.byref(self.text_config), self.text, self.text_config.bytes, 0x00102030)
        self.lib.xo_menu_start(ctypes.byref(MenuInfo(0, 0x1000, 0, self.k.c)))
        self.lib.xo_shell_reset()
        self.status = Status(b"21:30", b"V1.51.0", b"", 1, 54, 12, 23, 0, b"", 0, 0, 0)
        self.english = Language(self.lib, EN.read_bytes(), 8192)
        self.missed = []
        self.hook = MISSED(lambda text: self.missed.append(text.decode("latin-1")))
        ctypes.c_void_p.in_dll(self.lib, "xo_lang_missed").value = ctypes.cast(self.hook, ctypes.c_void_p).value

    def tearDown(self):
        ctypes.c_void_p.in_dll(self.lib, "xo_lang_missed").value = None
        self.english.close()

    press = test_v1280.Base.press

    def drawn(self, face):
        from test_v1500 import Orders
        kept = Orders()
        for now in (5000, 65000):
            self.lib.xo_paint_list_start(self.k.canvas, ctypes.byref(kept))
            self.lib.xo_shell_face(self.k.canvas, now, face, ctypes.byref(self.status), 0)
            self.lib.xo_paint_list_stop(self.k.canvas)
        raw = ctypes.string_at(ctypes.addressof(kept) + Orders.text.offset, 16384)
        return [raw[o.text:raw.index(b"\0", o.text)].decode("latin-1") for o in kept.order[:kept.orders] if o.kind == ORDER_TEXT]

    def test_the_sections_and_reglages(self):
        said = set()
        for _ in range(7):                                                  # Every section, its cards.
            said |= set(self.drawn(0))
            self.press(0x0200)
        for word in ("Home", "Programs", "Games", "Media", "Files", "Settings", "System", "Network", "Display",
                     "Language", "Shut down", "Hardware", "About", "Pictures", "Music", "Videos", "All files"):
            self.assertIn(word, said)
        for french in ("Accueil", "R\xe9glages", "Syst\xe8me", "Fichiers", "\xc9teindre"):
            self.assertNotIn(french, said)
        while self.lib.xo_menu_section() != 5:
            self.press(0x0200)
        for card in range(5):                                               # Each sub-menu of Réglages, as a page.
            self.press(A)
            said |= set(self.drawn(1))
            self.press(B)
            self.press(0x0008)                                              # RIGHT: the next card.
        for word in ("Back", "Open", "Choose", "Animated background", "Interface color", "Time zone", "Mouse speed"):
            self.assertIn(word, said)
        pairs = textes.file_lines(EN)
        left = sorted(t for t in said if t in pairs and pairs[t] != t)      # Drawn French a translation was for.
        self.assertEqual(left, [])


# ---- by the form ----
class FormTests(unittest.TestCase):
    def test_the_key_s_languages(self):
        scan = function(MAIN, "LITTLE static void languages_scan(void) {")
        self.assertIn('return xo_place(fs, XO_PLACE_LANGUAGES, folder);', MAIN)
        self.assertIn('!name_is(e->name + n - 4u, ".TXT")', scan)
        self.assertIn("e->size > LANGUAGE_FILE_MOST", scan)
        load = function(MAIN, "SMALL static void language_load(u32 k) {")
        self.assertLess(load.index("xo_lang_set(0, 0, 0, 0);"), load.index("xo_heap_give(langs.text);"))   # Never drawn from freed memory.
        self.assertIn("count = xo_lang_set(langs.text, size, langs.slots, LANGUAGE_SLOTS);", load)
        self.assertIn("xo_menu_set_languages(&langs.name[0][0], langs.count, langs.loaded);", load)
        for line in re.findall(r"put\(line[^;]*;|xo_netlog_line\([^;]*;", load):
            for word in ("name", "file["):
                self.assertNotIn(word, line)                                # A code and a number, never a name.

    def test_kept_in_version_8(self):
        save = function(MAIN, "static void settings_save(void) {")
        self.assertIn("(u8)xo_menu_mouse_left_handed(), (u8)asked[0], (u8)asked[1], 0};", save)
        load = function(MAIN, "static void settings_load(void) {")
        self.assertIn("langs.wanted[k] = data[4] >= 8u && data[17 + k] >= 'A' && data[17 + k] <= 'Z' ? (char)data[17 + k] : 0;", load)
        self.assertIn("languages_start();                  /* V1.51.0. */", MAIN)
        act = MAIN[MAIN.index("} else if (action == XO_ACTION_SETTINGS) {"):]
        self.assertLess(act.index("language_load(xo_menu_language());"), act.index("settings_save();"))

    def test_the_kernel_never_listens(self):
        for path in (ROOT / "kernel").glob("*.c"):
            text = path.read_text(encoding="utf-8")
            self.assertNotRegex(text, r"xo_lang_missed\s*=", path.name)
        self.assertIn("void (*xo_lang_missed)(const char *french);", LANG)


if __name__ == "__main__":
    unittest.main()

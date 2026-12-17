"""V1.51.2 (the user's "Oui, ajoute-les", 11 December 2026, after "que gagnerait-on en écrivant tous les textes en dur
du noyau du français vers l'anglais, ou texte1 = bonjour dans fr.txt et texte1 = Hello dans EN.txt ?"): the French
texts stay the keys, and two things such keys could not do are added.

- English behind the language chosen: a text the language's file does not have is drawn in English (APP\\Langues\\EN.TXT
  read too, into memory of its own), then in French; French and English themselves have nothing behind;
- sentences with holes: a '*' anywhere in a French text ("Le dossier XENONOS/* n'existe pas encore sur le disque
  dur.", "« * » : # sur #"), each language putting it where its grammar wants; the hole is kept as it is (a name),
  or said in the language when it begins with a number the file has ("12 Ko" -> "12 KB"); the most precise text wins.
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
import textes  # noqa: E402
from native_video import load_renderer  # noqa: E402
from test_v1510 import MISSED, Language  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
LANG = (ROOT / "kernel/lang.c").read_text(encoding="utf-8")
NL = chr(10)


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


class Behind:
    """A second file given as the language behind (English), its memory kept while it is."""

    def __init__(self, lib, data, slots=1024):
        self.data = ctypes.create_string_buffer(data, len(data) + 1)
        self.slots = (ctypes.c_uint32 * slots)()
        self.count = lib.xo_lang_set_back(self.data, len(data), self.slots, slots)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class HoleTests(unittest.TestCase):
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

    def language(self, text):
        self.lang = Language(self.lib, text.encode("latin-1"))
        return self.lang

    def test_a_hole_in_the_middle(self):
        said = self.language("Le dossier XENONOS/* n'existe pas encore sur le disque dur.=The folder XENONOS/* does not"
                             " exist on the hard disk yet.\n")
        self.assertEqual(said("Le dossier XENONOS/MUSIQUE n'existe pas encore sur le disque dur."),
                         "The folder XENONOS/MUSIQUE does not exist on the hard disk yet.")
        self.assertEqual(said("Le dossier XENONOS/MUSIQUE n'existe pas."), "Le dossier XENONOS/MUSIQUE n'existe pas.")
        self.assertEqual(self.missed, ["Le dossier XENONOS/MUSIQUE n'existe pas."])
        self.assertEqual(said("Le dossier XENONOS/ n'existe pas encore sur le disque dur."),     # A hole: a sign at least.
                         "Le dossier XENONOS/ n'existe pas encore sur le disque dur.")

    def test_the_language_s_order(self):
        said = self.language("Lancer * ?=* starten?\n\xab * \xbb : # sur #=\xbb*\xab: # von #\n")
        self.assertEqual(said("Lancer Pulsar ?"), "Pulsar starten?")
        self.assertEqual(said("\xab mario \xbb : 3 sur 120"), "\xbbmario\xab: 3 von 120")
        self.assertEqual(said("5 jeux  \xb7  \xab mario \xbb : 3 sur 120"), "5 jeux  \xb7  \xbbmario\xab: 3 von 120")

    def test_a_name_is_never_said_a_size_is(self):
        said = self.language("Retour=Back\n# Ko=# KB\nLancer * ?=Launch *?\nUn programme XenonOS de *.=A XenonOS "
                             "program of *.\n")
        self.assertEqual(said("Lancer Retour ?"), "Launch Retour?")                # A program called so: its name.
        self.assertEqual(said("Un programme XenonOS de 12 Ko."), "A XenonOS program of 12 KB.")
        self.assertEqual(said("Un programme XenonOS de 1,5 Ko."), "A XenonOS program of 1,5 KB.")
        self.assertEqual(said("Un programme XenonOS de 12 Zo."), "A XenonOS program of 12 Zo.")   # Not in the file.

    def test_the_most_precise_text_wins_and_the_ends_still_work(self):
        said = self.language("Taille : *=Size: *\nTaille : * (copie)=Size: * (copy)\n"
                             "Absent de la cl\xe9 : *=Not on the key: *\n")
        self.assertEqual(said("Taille : 12 Ko (copie)"), "Size: 12 Ko (copy)")
        self.assertEqual(said("Taille : 12 Ko"), "Size: 12 Ko")
        self.assertEqual(said("Absent de la cl\xe9 : MARIO.SFC"), "Not on the key: MARIO.SFC")

    def test_english_behind(self):
        said = self.language("Retour=Zur\xfcck\n")
        behind = Behind(self.lib, b"Retour=Back\nOuvrir=Open\n# jeux=# games\nLancer * ?=Launch *?\n")
        self.assertEqual(behind.count, 4)
        self.assertEqual(said("Retour"), "Zur\xfcck")                              # The language first.
        self.assertEqual(said("Ouvrir"), "Open")
        self.assertEqual(said("12 jeux"), "12 games")
        self.assertEqual(said("Lancer Pulsar ?"), "Launch Pulsar?")
        self.assertEqual(said("Retour \xb7 Ouvrir \xb7 Fermer"), "Zur\xfcck \xb7 Open \xb7 Fermer")
        self.assertEqual(self.missed, [])
        self.assertEqual(said("Fermer"), "Fermer")                                 # Neither: French, told.
        self.assertEqual(self.missed, ["Fermer"])
        self.language("Retour=Tilbage\n")                                          # Another language: nothing behind.
        self.assertEqual(said("Ouvrir"), "Ouvrir")
        self.lib.xo_lang_set(None, 0, None, 0)
        self.assertEqual(Behind(self.lib, b"Retour=Back\n").count, 0)              # Never behind French.
        self.assertEqual(said("Retour"), "Retour")

    def test_every_language_with_english_behind(self):
        english = (ROOT / "langues/EN.TXT").read_bytes()
        for path in sorted((ROOT / "langues").glob("*.TXT")):
            if path.stem == "EN":
                continue
            with self.subTest(path.name):
                pairs = textes.file_lines(path)
                said = Language(self.lib, path.read_bytes(), 8192)
                Behind(self.lib, english, 8192)
                self.assertEqual(said("Le dossier XENONOS/MUSIQUE n'existe pas encore sur le disque dur."),
                                 pairs["Le dossier XENONOS/* n'existe pas encore sur le disque dur."].replace("*", "MUSIQUE"))
                self.assertEqual(said("Un programme XenonOS de 12 Ko."),
                                 pairs["Un programme XenonOS de *."].replace("*", pairs["# Ko"].replace("#", "12")))
                said.close()


class FileTests(unittest.TestCase):
    def test_the_holes_are_in_every_language(self):
        english = textes.file_lines(ROOT / "langues/EN.TXT")
        holes = [k for k in english if k.count("*") == 1]
        self.assertIn("Le dossier XENONOS/* n'existe pas encore sur le disque dur.", holes)
        self.assertIn("\xab * \xbb : # sur #", holes)
        self.assertIn("Lancer * ?", holes)
        self.assertNotIn("Lancer *", english)
        for path in sorted((ROOT / "langues").glob("*.TXT")):
            pairs = textes.file_lines(path)
            for key in holes:
                with self.subTest(path.name, key=key):
                    self.assertEqual(pairs[key].count("*"), 1)                 # The hole kept, once.
                    self.assertEqual(pairs[key].count("#"), key.count("#"))

    def test_the_sentences_asked_for(self):
        files = (ROOT / "kernel/files.c").read_text(encoding="utf-8")
        self.assertIn('"Le dossier XENONOS/"', files)
        self.assertIn('" n\'existe pas encore sur le disque dur."', files)
        self.assertIn('put_words(title, sizeof(title), n, " ?");', files)
        self.assertIn('n = put_words(out, room, n, " \\xbb : ");', files)


class FormTests(unittest.TestCase):
    def test_english_is_read_behind_another_language(self):
        load = function(MAIN, "SMALL static void language_load(u32 k) {")
        self.assertLess(load.index("xo_lang_set(0, 0, 0, 0);"), load.index("xo_heap_give(langs.back);"))  # Never drawn from freed memory.
        self.assertIn('langs.loaded && !name_is(code, "EN")', load)
        self.assertIn("xo_lang_set_back(langs.back, size, langs.back_slots, LANGUAGE_SLOTS)", load)
        self.assertIn('", ANGLAIS DERRIERE : "', load)
        read = function(MAIN, "SMALL static u8 *language_read(struct xo_fat *fs, u32 k, u32 *size) {")
        self.assertIn("*size > LANGUAGE_FILE_MOST", read)
        self.assertIn("xo_heap_give(text);", read)                                  # A file not read whole: given back.

    def test_the_language_module(self):
        self.assertIn("table_set(&lang.back, 0, 0, 0, 0);", function(LANG, "u32 xo_lang_set(u8 *file, u32 bytes, u32 *slots, u32 slot_count) {"))
        self.assertIn("return lang.main.text ? table_set(&lang.back", LANG)
        self.assertIn("digit(s[hole]) ? piece(", LANG)
        self.assertNotRegex(LANG, r"#include\s*<")                                  # No libc in the kernel.


if __name__ == "__main__":
    unittest.main()

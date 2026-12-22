"""V1.48.0 (10 December 2026, the user's "Étudier le portage", "Oui, télécharge", "je veux un .xoa"): the Nintendo 64's
games given to N64.XOA, the port of mupen64-360 to XenonOS (work in progress, not in this repository yet).

The section Jeux knew the N64 (its folder, its games' extensions) with no emulator: its games showed and could not
be started. They now go to N64.XOA, looked for as the NES's and the Super Nintendo's are (beside the games, then
APP\\Emulator\\N64, APP\\Emulator, APP, the root). Nothing else changes in the kernel. Nothing here was observed on
a console.
"""
import ctypes
import os
import unittest
from pathlib import Path

from native_video import load_renderer

ROOT = Path(__file__).resolve().parents[1]
NL = chr(10)


class Kind(ctypes.Structure):                   # include/games.h
    _fields_ = [("folder", ctypes.c_char_p), ("label", ctypes.c_char_p), ("extension", ctypes.c_char_p * 4),
                ("emulator", ctypes.c_char_p)]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class KindTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def kind(self, folder):
        p = self.lib.xo_games_kind(folder)
        self.assertTrue(p, folder)
        return ctypes.cast(p, ctypes.POINTER(Kind)).contents

    def test_the_n64_has_its_emulator(self):
        for folder in (b"N64", b"n64"):
            k = self.kind(folder)
            self.assertEqual(k.emulator, b"N64.XOA")
            self.assertEqual(k.label, b"Nintendo 64")
            self.assertEqual([e for e in k.extension if e], [b".n64", b".z64", b".v64"])

    def test_the_others_as_they_were(self):
        self.assertEqual(self.kind(b"NES").emulator, b"XNES.XOA")
        self.assertEqual(self.kind(b"Snes").emulator, b"XSNES.XOA")
        for folder in (b"Wii", b"XBOX360"):          # PlayStation has had PS1.XOA since V1.73.0 (test_v1730.py).  # The Mega Drive has had MD.XOA since V1.49.2 (test_v1492.py).  # The GameCube: GC.XOA since V1.84.0 (test_v1840.py).
            self.assertIsNone(self.kind(folder).emulator, folder)

    def test_its_games(self):
        n64 = self.lib.xo_games_kind(b"N64")
        for name, game in (("Jeu (Europe).n64", 1), ("JEU.Z64", 1), ("Jeu.v64", 1), ("Jeu.zip", 1),
                           ("Jeu.nes", 0), ("gamelist.xml", 0)):
            self.assertEqual(self.lib.xo_games_is_game(n64, name.encode()), game, name)


class FormTests(unittest.TestCase):
    def test_one_line(self):
        games = (ROOT / "kernel/games.c").read_text(encoding="utf-8")
        self.assertIn('{"N64", "Nintendo 64", {".n64", ".z64", ".v64", 0}, "N64.XOA"},', games)

    def test_the_documents(self):
        for name in ("AGENTS.md", "docs/VALIDATION.md", "docs/JALONS.md", "docs/JEUX.md"):
            self.assertIn("V1.48.0", (ROOT / name).read_text(encoding="utf-8"), name)
        self.assertIn("N64.XOA", (ROOT / "docs/JEUX.md").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()

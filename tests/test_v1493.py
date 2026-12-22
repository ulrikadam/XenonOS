"""V1.49.3 (11 December 2026, the user's "Oui, fais-la"): the Game Boy's and the Game Boy Color's games given to
GB.XOA, one emulator for both written for XenonOS apart from this repository (the port of Gambatte, libretro's
version).

The section Jeux did not know these two consoles: their folders showed as unknown and their games could not be
started. Two lines of the table of consoles now name them, their games' extensions and GB.XOA, looked for as the
other emulators are (beside the games, then APP\\Emulator\\<its folder>, APP\\Emulator, APP, the root). Nothing else
changes in the kernel. Nothing here was observed on a console.
"""
import ctypes
import os
import unittest
from pathlib import Path

from native_video import load_renderer

ROOT = Path(__file__).resolve().parents[1]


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

    def test_the_game_boys_have_their_emulator(self):
        for folder in (b"GB", b"Gb", b"gb"):
            k = self.kind(folder)
            self.assertEqual(k.emulator, b"GB.XOA")
            self.assertEqual(k.label, b"Game Boy")
            self.assertEqual([e for e in k.extension if e], [b".gb"])
        for folder in (b"GBC", b"Gbc", b"gbc"):
            k = self.kind(folder)
            self.assertEqual(k.emulator, b"GB.XOA")
            self.assertEqual(k.label, b"Game Boy Color")
            self.assertEqual([e for e in k.extension if e], [b".gbc", b".gb"])

    def test_the_others_as_they_were(self):
        self.assertEqual(self.kind(b"NES").emulator, b"XNES.XOA")
        self.assertEqual(self.kind(b"Snes").emulator, b"XSNES.XOA")
        self.assertEqual(self.kind(b"N64").emulator, b"N64.XOA")
        self.assertEqual(self.kind(b"Mastersystem").emulator, b"SMS.XOA")
        self.assertEqual(self.kind(b"Megadrive").emulator, b"MD.XOA")
        for folder in (b"Wii", b"Saturn", b"Dreamcast", b"PS2", b"XBOX360"):   # PlayStation: PS1.XOA since V1.73.0 (test_v1730.py).  # The GameCube: GC.XOA since V1.84.0 (test_v1840.py).
            self.assertIsNone(self.kind(folder).emulator, folder)
        for folder in (b"gba", b"game and watch", b"Lynx"):             # Still unknown.
            self.assertFalse(self.lib.xo_games_kind(folder), folder)

    def test_their_games(self):
        gb = self.lib.xo_games_kind(b"gb")
        for name, game in (("Jeu (Europe).gb", 1), ("JEU.GB", 1), ("Jeu.zip", 1), ("Jeu.gbc", 0), ("Jeu.gba", 0),
                           ("Jeu.mp4", 0)):
            self.assertEqual(self.lib.xo_games_is_game(gb, name.encode()), game, name)
        gbc = self.lib.xo_games_kind(b"gbc")
        for name, game in (("Jeu (Europe).gbc", 1), ("JEU.GBC", 1), ("Jeu.gb", 1), ("Jeu.zip", 1), ("Jeu.gba", 0),
                           ("Jeu.mp4", 0)):
            self.assertEqual(self.lib.xo_games_is_game(gbc, name.encode()), game, name)


class FormTests(unittest.TestCase):
    def test_two_lines(self):
        games = (ROOT / "kernel/games.c").read_text(encoding="utf-8")
        self.assertIn('{"GB", "Game Boy", {".gb", 0, 0, 0}, "GB.XOA"},', games)
        self.assertIn('{"GBC", "Game Boy Color", {".gbc", ".gb", 0, 0}, "GB.XOA"},', games)


if __name__ == "__main__":
    unittest.main()

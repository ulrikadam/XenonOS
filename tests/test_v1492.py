"""V1.49.2 (11 December 2026, the user's "Oui, ajoute-la"): the Mega Drive's games given to MD.XOA, a Mega Drive
emulator written for XenonOS apart from this repository (the port of Mednafen's Mega Drive module).

The section Jeux knew the Mega Drive (its folder, its games' extensions) with no emulator: its games showed and could
not be started. They now go to MD.XOA, looked for as the other emulators are (beside the games, then
APP\\Emulator\\<its folder>, APP\\Emulator, APP, the root). Nothing else changes in the kernel. Nothing here was
observed on a console.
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

    def test_the_mega_drive_has_its_emulator(self):
        for folder in (b"MEGADRIVE", b"Megadrive", b"megadrive"):
            k = self.kind(folder)
            self.assertEqual(k.emulator, b"MD.XOA")
            self.assertEqual(k.label, b"Mega Drive")
            self.assertEqual([e for e in k.extension if e], [b".md", b".gen", b".smd", b".bin"])

    def test_the_others_as_they_were(self):
        self.assertEqual(self.kind(b"NES").emulator, b"XNES.XOA")
        self.assertEqual(self.kind(b"Snes").emulator, b"XSNES.XOA")
        self.assertEqual(self.kind(b"N64").emulator, b"N64.XOA")
        self.assertEqual(self.kind(b"Mastersystem").emulator, b"SMS.XOA")
        for folder in (b"Wii", b"Saturn", b"Dreamcast", b"PS2", b"XBOX360"):   # PlayStation: PS1.XOA since V1.73.0 (test_v1730.py).  # The GameCube: GC.XOA since V1.84.0 (test_v1840.py).
            self.assertIsNone(self.kind(folder).emulator, folder)

    def test_its_games(self):
        md = self.lib.xo_games_kind(b"Megadrive")
        for name, game in (("Jeu (Europe).md", 1), ("JEU.GEN", 1), ("Jeu.smd", 1), ("Jeu.bin", 1), ("Jeu.zip", 1),
                           ("Jeu.sms", 0), ("gamelist.xml", 0)):
            self.assertEqual(self.lib.xo_games_is_game(md, name.encode()), game, name)


class FormTests(unittest.TestCase):
    def test_one_line(self):
        games = (ROOT / "kernel/games.c").read_text(encoding="utf-8")
        self.assertIn('{"MEGADRIVE", "Mega Drive", {".md", ".gen", ".smd", ".bin"}, "MD.XOA"},', games)


if __name__ == "__main__":
    unittest.main()

"""V1.49.1 (10 December 2026, the user's "avant de copier ajoute au noyau la lecture de mastersystem"): the Master
System's games given to SMS.XOA, a Master System emulator written for XenonOS apart from this repository.

The section Jeux knew the Master System (its folder, its games' extension) with no emulator: its games showed and
could not be started. They now go to SMS.XOA, looked for as the other emulators are (beside the games, then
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

    def test_the_master_system_has_its_emulator(self):
        for folder in (b"MASTERSYSTEM", b"Mastersystem", b"mastersystem"):
            k = self.kind(folder)
            self.assertEqual(k.emulator, b"SMS.XOA")
            self.assertEqual(k.label, b"Master System")
            self.assertEqual([e for e in k.extension if e], [b".sms"])

    def test_the_others_as_they_were(self):
        self.assertEqual(self.kind(b"NES").emulator, b"XNES.XOA")
        self.assertEqual(self.kind(b"Snes").emulator, b"XSNES.XOA")
        self.assertEqual(self.kind(b"N64").emulator, b"N64.XOA")
        for folder in (b"Wii", b"Saturn", b"Dreamcast", b"PS2", b"XBOX360"):   # PlayStation: PS1.XOA since V1.73.0 (test_v1730.py).  # The Mega Drive has had MD.XOA since V1.49.2 (test_v1492.py).  # The GameCube: GC.XOA since V1.84.0 (test_v1840.py).
            self.assertIsNone(self.kind(folder).emulator, folder)

    def test_its_games(self):
        sms = self.lib.xo_games_kind(b"Mastersystem")
        for name, game in (("Jeu (Europe).sms", 1), ("JEU.SMS", 1), ("Jeu.zip", 1), ("Jeu.md", 0), ("Jeu.gg", 0),
                           ("gamelist.xml", 0)):
            self.assertEqual(self.lib.xo_games_is_game(sms, name.encode()), game, name)


class FormTests(unittest.TestCase):
    def test_one_line(self):
        games = (ROOT / "kernel/games.c").read_text(encoding="utf-8")
        self.assertIn('{"MASTERSYSTEM", "Master System", {".sms", 0, 0, 0}, "SMS.XOA"},', games)


if __name__ == "__main__":
    unittest.main()

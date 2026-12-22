"""V1.73.0 (16 December 2026, the user's "dans l'onglet Jeux il n'y a pas PlayStation, on l'a bien noté dans le
noyau ?"): the PlayStation's games given to PS1.XOA, an emulator written for XenonOS apart from this repository.

The table of consoles knew the folder PS1 without an emulator, and its games as .cue, .chd, .pbp and .iso. Its line
now names PS1.XOA, looked for as the other emulators are (beside the games, then APP\\Emulator\\<its folder>,
APP\\Emulator, APP, the root), and the disc images that program reads from its document: .bin and .img (whole
sectors) and .iso (their data alone). A .cue is no longer a game: it only names other files, which a program cannot
open, and listing it would show each game twice; .chd and .pbp are packed formats PS1.XOA does not read. The folder
Bios beside the games is a folder: it is never listed. Nothing else changes in the kernel. Nothing here was observed
on a console.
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

    def test_the_playstation_has_its_emulator(self):
        for folder in (b"PS1", b"Ps1", b"ps1"):
            k = self.kind(folder)
            self.assertEqual(k.emulator, b"PS1.XOA")
            self.assertEqual(k.label, b"PlayStation")
            self.assertEqual([e for e in k.extension if e], [b".bin", b".img", b".iso"])

    def test_the_others_as_they_were(self):
        for folder, emulator in ((b"NES", b"XNES.XOA"), (b"Snes", b"XSNES.XOA"), (b"N64", b"N64.XOA"), (b"Mastersystem", b"SMS.XOA"),
                                 (b"Megadrive", b"MD.XOA"), (b"gb", b"GB.XOA"), (b"gbc", b"GB.XOA")):
            self.assertEqual(self.kind(folder).emulator, emulator)
        for folder in (b"Wii", b"Saturn", b"Dreamcast", b"PS2", b"XBOX360"):  # The GameCube: GC.XOA since V1.84.0 (test_v1840.py).
            self.assertIsNone(self.kind(folder).emulator, folder)
        self.assertEqual([e for e in self.kind(b"PS2").extension if e], [b".iso", b".chd"])

    def test_its_games(self):
        ps1 = self.lib.xo_games_kind(b"PS1")
        for name, game in (("Jeu (Europe).bin", 1), ("JEU.BIN", 1), ("Jeu (Track 1).bin", 1), ("Jeu.img", 1), ("Jeu.iso", 1),
                           ("Jeu.zip", 1), ("Jeu.cue", 0), ("Jeu.chd", 0), ("Jeu.pbp", 0), ("Jeu.m3u", 0), ("Bios", 0),
                           ("gamelist.xml", 0)):
            self.assertEqual(self.lib.xo_games_is_game(ps1, name.encode()), game, name)

    def test_the_sources_say_so(self):
        games = (ROOT / "kernel" / "games.c").read_text(encoding="utf-8")
        self.assertIn('{"PS1", "PlayStation", {".bin", ".img", ".iso", 0}, "PS1.XOA"},', games)
        docs = (ROOT / "docs" / "EMULATEURS.md").read_text(encoding="utf-8")
        self.assertIn("| `PS1` | PlayStation | `.bin`, `.img`, `.iso` | `PS1.XOA` | V1.73.0 |", docs)


if __name__ == "__main__":
    unittest.main()

"""V1.84.0 (the user's "commence l'emulateur xbox 1gen et game cube", 18 December 2026): the GameCube's and the
Xbox's games of the Jeux tab are given to GC.XOA and XBOX.XOA, the first steps of their emulators (emulateurs/gamecube and
emulateurs/xbox, built with the kit like PS1.XOA). Read in the source: what the emulators do is theirs to say."""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GAMES = (ROOT / "kernel/games.c").read_text(encoding="utf-8")


def kind(folder):
    line = re.search(r'\{"' + re.escape(folder) + r'", "([^"]+)", \{([^}]*)\}, ([^}]*)\},', GAMES)
    return line.group(1), [e.strip() for e in line.group(2).split(",")], line.group(3).strip()


class KindsTests(unittest.TestCase):
    def test_gamecube(self):
        name, extensions, program = kind("GAMECUBE")
        self.assertEqual((name, program), ("GameCube", '"GC.XOA"'))
        self.assertEqual(extensions, ['".iso"', '".gcm"', '".dol"', '".rvz"'])     # A homebrew .dol too.

    def test_xbox(self):
        name, extensions, program = kind("XBOX ORIGINAL")
        self.assertEqual((name, program), ("Xbox", '"XBOX.XOA"'))
        self.assertEqual(extensions, ['".iso"', '".xiso"', "0", "0"])

    def test_the_others_as_they_were(self):
        for folder in ("WII", "WIIU", "SATURN", "DREAMCAST", "PS2", "XBOX360"):
            self.assertEqual(kind(folder)[2], "0", folder)
        self.assertEqual(kind("PS1")[2], '"PS1.XOA"')

    def test_the_version(self):
        self.assertIn('#define XO_VERSION "V1.8', (ROOT / "include/version.h").read_text(encoding="utf-8"))     # V1.85.0 since.


if __name__ == "__main__":
    unittest.main()

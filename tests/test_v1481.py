"""V1.48.1 (the user's "Oui, lève-la", 10 December 2026): a game given as a plain file has no size limit.

On the console with V1.48.0 every N64 game was refused on its card ("Jeu trop grand."): the section Jeux
refused any game of more than 4 MiB, a limit made for the NES and the Super Nintendo; the N64's games are 8 to
64 MiB. A plain file is never read by the kernel: it is the emulator's document, which the emulator reads from
the key. A game taken out of its .zip is held in the kernel's memory: its limits stay. Checked by the form of
the code (game_play runs on the console only).
"""
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
NL = chr(10)
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")


def function(text, head):
    cut = text[text.index(head):]
    return cut[:cut.index(NL + "}" + NL)]


class FormTests(unittest.TestCase):
    def test_a_plain_file_has_no_limit(self):
        play = function(MAIN, "static void game_play(void) {")
        plain = play[play.index("    } else {" + NL + "        /* V1.48.1"):play.index("    document.given = 0;")]
        self.assertNotIn("GAMES_ROM_MOST", plain)
        self.assertNotIn("Jeu trop grand", MAIN)
        self.assertIn("        document.memory = 0;", plain)
        self.assertIn("        document.size = g->size;", plain)

    def test_a_zip_keeps_its_limits(self):
        play = function(MAIN, "static void game_play(void) {")
        self.assertIn("        if (g->size > GAMES_ZIP_MOST) {", play)
        self.assertIn("        if (!code && (member.size > GAMES_ROM_MOST || !member.size)) code = XO_ZIP_TOO_LARGE;", play)
        self.assertIn("#define GAMES_ZIP_MOST (8u << 20)", MAIN)
        self.assertIn("#define GAMES_ROM_MOST (4u << 20)", MAIN)


if __name__ == "__main__":
    unittest.main()

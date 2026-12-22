"""V1.82.6 (the user's "il ne veut pas démarrer", 18 December 2026): a program with all rights launched from the Arc,
its movements on, stayed behind its launch's picture. The kernel then asked "CE PROGRAMME DEMANDE TOUS LES DROITS"
under that picture, and drawn as the menu's page (the page was the program's only once the question was drawn): an
answer was waited for that nobody could see (the journal of 18 December: the question at 14:28:46, the program at
14:29:31; again at 14:29:43, then nothing). The launch's face now goes first, and the page is the program's before
the question is drawn. Read in the source (the screen of the console is the console's to show).
"""
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
NL = "\n"


def function(start):
    at = MAIN.index(start)
    return MAIN[at:MAIN.index(NL + "}" + NL, at) + 3]


class QuestionTests(unittest.TestCase):
    def test_the_question_is_seen_before_it_is_waited_for(self):
        q = function("static u32 all_rights_accepted(void) {")
        self.assertLess(q.index("launch_end();"), q.index("api_clear();"))
        self.assertLess(q.index("loop.app_running = 1;"), q.index("api_clear();"))
        self.assertLess(q.index("publish();"), q.index("while (!(pressed & (XO_PAD_A | XO_PAD_B))) {"))
        self.assertEqual(q.count("loop.app_running = 1;"), 1)
        self.assertIn("u32 held = 0xffffu, pressed = 0;", q)                 # A fresh press, as before.
        self.assertIn("return !(pressed & XO_PAD_B);", q)
        self.assertIn('xo_console_puts("A : LE LANCER QUAND MEME     B : ANNULER\\n");', q)

    def test_asked_after_the_launch_was_shown(self):
        run = MAIN[MAIN.index("    launch_show(name);"):]
        self.assertLess(run.index("launch_show(name);"), run.index("!all_rights_accepted()"))

    def test_launch_end_may_come_twice(self):
        end = function("static void launch_end(void) {\n    launch.name[0]")
        self.assertIn("if (!launch.on) return;", end)                      # The caller's own, after, does nothing.

    def test_the_version(self):
        self.assertIn('#define XO_VERSION "V1.8', (ROOT / "include/version.h").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()

"""V1.82.7 (the user's "La vitesse d'abord", 18 December 2026): the race on the console, drawn during the next
picture on the other core (Y held), computed an image in about 17 ms, but each image shown waited for the screen's
next blank: the screen shows one every 16.7 ms, so each image cost two of them (60 %; with the drawing at the
image's end the same wait, hidden between two images). film_show's `shown_width | XO_FILM_NOW` (version 19): shown
at once, without waiting for the blank; what the program asks next no longer waits for it. Only for whoever asks
(the PlayStation's emulator): a film, the other emulators, the menu keep the blank. Read in the source; what the
screen shows is the console's to say.
"""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
HEADER = (ROOT / "include/xo_app.h").read_text(encoding="utf-8")
SIM = (ROOT / "sdk/simulateur/sim.c").read_text(encoding="utf-8")
NL = "\n"


def function(start, text=MAIN):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


class AtOnceTests(unittest.TestCase):
    def test_the_flag_and_the_version(self):
        self.assertIn("#define XO_FILM_NOW 0x40000000u", HEADER)
        self.assertIn("#define XO_FILM_SHARP 0x80000000u", HEADER)
        self.assertIn("#define XO_API_VERSION 20u", HEADER)
        self.assertIn("19 a film's picture", HEADER)
        self.assertIn("`shown_width | XO_FILM_NOW`: the program does not wait for", HEADER)    # V1.82.8: kept.

    def test_shown_at_once_only_when_asked(self):
        show = function("static u32 api_film_show(u32 points, u32 width, u32 height, u32 pitch, u32 shown_width, u32 shown_height) {")
        self.assertIn("u32 at_once = shown_width & XO_FILM_NOW;", show)
        self.assertIn("shown_width &= ~(XO_FILM_SHARP | XO_FILM_NOW);", show)
        self.assertLess(show.index("shown_width &= ~(XO_FILM_SHARP | XO_FILM_NOW);"), show.index("xo_emu_picture("))
        # V1.82.8: kept for the screen's blank (tests/test_v1828.py); the others wait for it here, as before.
        self.assertLess(show.index("if (at_once && loop.app_remote) {"), show.index("if (present_sync) present_wait();"))   # V1.83.1.
        self.assertEqual(show.count("present_wait();"), 1)
        # Every other picture still waits for the blank: the face, the programs' own images.
        self.assertIn("if (present_sync) present_wait();       /* V1.8.0: the chip writes the image shown, at the blank. */", MAIN)
        self.assertIn("if (present_sync && hidden_image()) present_wait();", function("static void api_gfx_present(void) {"))

    def test_the_simulator_takes_it(self):
        self.assertIn("shown_w &= ~(XO_FILM_SHARP | XO_FILM_NOW);", SIM)

    def test_the_version(self):
        self.assertIn('#define XO_VERSION "V1.8', (ROOT / "include/version.h").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()

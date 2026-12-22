"""V1.82.8 (the user's "oui, quelques problèmes d'affichage mais je ne sais pas l'expliquer", 18 December 2026: the
race at full speed with V1.82.7, whose pictures were written into the image while the screen showed it). A picture
asked to be shown without the program waiting (XO_FILM_NOW) is now kept and drawn at the screen's next blank, as
every other picture, by thread 0 between the program's requests while the program computes its next picture; a
newer one takes its place. Read in the source; what the screen shows is the console's to say.
"""
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
HEADER = (ROOT / "include/xo_app.h").read_text(encoding="utf-8")
NL = "\n"


def function(start):
    at = MAIN.index(start)
    return MAIN[at:MAIN.index(NL + "}" + NL, at) + 3]


class KeptTests(unittest.TestCase):
    def test_kept_when_asked(self):
        show = function("static u32 api_film_show(u32 points, u32 width, u32 height, u32 pitch, u32 shown_width, u32 shown_height) {")
        kept = show[show.index("if (at_once && loop.app_remote) {"):show.index("if (present_sync) present_wait();")]   # V1.83.1.
        for word in ("film.pending = 1;", "film.points = points;", "film.width = width;", "film.height = height;",
                     "film.pitch = pitch;", "film.smooth = smooth;", "return 1;", "film.dropped++;"):
            self.assertIn(word, kept)
        self.assertNotIn("xo_xe_scene", kept)                       # Nothing drawn there.
        self.assertLess(show.index("xo_flush_framebuffer(points"), show.index("if (at_once && loop.app_remote) {"))   # Cache first.

    def test_drawn_at_the_blank(self):
        later = function("static void film_pending_show(void) {")
        self.assertLess(later.index("film.pending = 0;"), later.index("xo_xe_scene_picture(film.points"))
        self.assertNotIn("present_wait", later)                     # V1.83.1: the blank is film_pending_due's.
        self.assertIn("xo_xe_scene_show_into(0xff000000u, (u32)video.base, &draw_report);", later)
        self.assertIn('film_stop("ARRET", code);', later)
        self.assertIn("if (!film.on || !may_draw() || g3d.on || film.broken || !display || !hidden_image() || !film.mesh) return;", later)

    def test_between_the_program_s_requests(self):
        attend = function("static u32 attend_program(u32 program, u32 helper, u32 *leave) {")
        self.assertIn("        if (film.pending) {\n            if (!film_pending_due()) continue;\n"
                      "            film_pending_show();\n        }\n        step();", attend)          # V1.83.1.
        self.assertEqual(MAIN.count("film_pending_show();"), 2)       # And in api_sleep_ms (V1.83.1).

    def test_never_from_a_program_s_memory_after_it(self):
        go = function("static void film_let_go(void) {")
        self.assertLess(go.index("film.pending = 0;"), go.index("if (!film.on) return;"))
        self.assertIn("film_let_go();", function("static void api_gfx_end(void) {"))

    def test_said_in_the_kit(self):
        self.assertIn("Since V1.82.8 the kernel\n     * keeps the picture and draws it at the screen's next blank", HEADER)

    def test_the_version(self):
        self.assertIn('#define XO_VERSION "V1.8', (ROOT / "include/version.h").read_text(encoding="utf-8"))     # V1.83.0 since.


if __name__ == "__main__":
    unittest.main()

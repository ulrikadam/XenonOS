"""V1.70.1 (the journal of the trial of V1.70.0, 15 December 2026): what a face drawn again costs, in the journal.

"INTERFACE : ... DESSIN n MS" is the mean of every image of ten seconds, most of them the background alone: the
trial of V1.70.0 could not say whether the faster drawing was faster on the console. Two lines more, each ten
seconds, for the interface by the chip:
    FACE REDESSINEE : n FOIS, ECRITE EN a DIXIEMES DE MS, BANDES b, AU PLUS c ET d
    FOND SEUL : n FOIS, BANDES b DIXIEMES DE MS, AU PLUS d
Timing only: nothing drawn differs. Nothing here was observed on a console.
"""
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
from test_v1630 import function  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
NL = chr(10)


class FormTests(unittest.TestCase):
    def test_timed_around_the_writing_and_the_bands(self):
        draw = function(MAIN, "static void ui_draw(u32 now) {")
        self.assertIn("        u32 write_tb = timebase_low();", draw)
        self.assertIn("        u32 bands_tb = timebase_low();" + NL + "        ok = chip_ui_bands(layer_due);" + NL
                      + "        redrawn_count(layer_due, bands_tb - write_tb, timebase_low() - bands_tb);", draw)
        self.assertLess(draw.index("u32 write_tb = timebase_low();"), draw.index("xo_shell_face(&chip_layer_canvas"))
        self.assertIn("        redrawn_log();", draw)

    def test_the_lines_fit_and_start_again(self):
        log = function(MAIN, "static void redrawn_log(void) {")
        self.assertIn('"FACE REDESSINEE : "', log)
        self.assertIn('"FOND SEUL : "', log)
        self.assertIn("u32 tenth = XO_TIMEBASE_HZ / 10000u;", log)
        longest = "FACE REDESSINEE : 9999 FOIS, ECRITE EN 99999 DIXIEMES DE MS, BANDES 99999, AU PLUS 99999 ET 99999"
        self.assertLessEqual(len(longest), 100)                             # XO_NETLOG_WIDTH.
        self.assertIn("redrawn.count[k] = redrawn.write[k] = redrawn.bands[k] = redrawn.write_most[k] = redrawn.bands_most[k] = 0;", log)
        count = function(MAIN, "static void redrawn_count(u32 face_too, u32 write_ticks, u32 band_ticks) {")
        self.assertIn("u32 k = face_too != 0u;", count)


if __name__ == "__main__":
    unittest.main()

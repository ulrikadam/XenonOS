"""V1.57.0 (the journal of the user's trial of V1.56.1, 12 December 2026, the 1080p now kept in Réglages): the menu
at 13.2 s, of which one turn of 6.3 s for the power-on's 1080p, held 3.7 s by the reading of the screen's EDID
(xenos_do_probe_ddc_edid: a byte at a time through the system controller). The EDID is read once at power-on for
the HDMI sound, then again for the HDMI sound prepared after the 1080p (hd_sound_again); the 1080p itself
(xo_xenos_hd) reads none.

- the last good EDID is kept (kernel/xenos_init.c); around the power-on's 1080p only (hd_boot), libxenon's
  readings are given it again, without a message to the screen: fewer messages, none new; the same registers;
- the journal says how many readings were spared.
Nothing here was observed on a console.
"""
import ctypes
import os
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
from native_video import load_renderer  # noqa: E402
from test_hdmi_sound import Report as SoundReport, hdmi_edid  # noqa: E402
from test_xenos_init import Report, attach  # noqa: E402
from xenos_model import BOARDS, Board  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
XENOS = (ROOT / "kernel/xenos_init.c").read_text(encoding="utf-8")
NL = chr(10)


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class AgainTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def power_on_then_1080p(self, again):
        board = Board(**{**BOARDS["trinity_hdmi"], "edid": hdmi_edid()})
        attach(self.lib, board)
        sound = SoundReport()
        self.assertEqual(self.lib.xo_hdmi_sound_trial(ctypes.byref(sound)), 0)     # Power-on: read once.
        self.assertEqual(sound.monitor, 1)
        before = len(board.events)
        given = self.lib.xo_xenos_edid_given_again()
        self.lib.xo_xenos_edid_again(again)
        report = Report()
        code = self.lib.xo_xenos_hd(board.pvr, ctypes.byref(report))
        self.assertEqual(self.lib.xo_hdmi_sound_trial(ctypes.byref(sound)), 0)     # Its sound again.
        self.lib.xo_xenos_edid_again(0)
        return code, report, board, board.events[before:], self.lib.xo_xenos_edid_given_again() - given, sound

    def test_the_power_on_s_edid_given_again(self):
        code_new, report_new, board_new, events_new, given_new, sound_new = self.power_on_then_1080p(0)
        code_again, report_again, board_again, events_again, given_again, sound_again = self.power_on_then_1080p(1)
        self.assertEqual((code_new, code_again), (0, 0))
        self.assertEqual(given_new, 0)
        self.assertEqual(given_again, 1)                                            # Its sound (the 1080p reads none).
        self.assertLess(len(events_again), len(events_new) // 2)                    # Most messages were the EDID.
        self.assertEqual(board_again.gpu, board_new.gpu)                            # The same 1080p.
        self.assertEqual((sound_again.monitor, sound_again.written), (sound_new.monitor, sound_new.written))
        sent_again = set(e for e in events_again if e.startswith("s "))
        self.assertLessEqual(sent_again, set(e for e in events_new if e.startswith("s ")))   # None new.

    def test_off_it_reads_the_screen(self):
        _, _, _, events, given, _ = self.power_on_then_1080p(0)
        self.assertEqual(given, 0)
        self.assertGreater(len(events), 1000)


class FormTests(unittest.TestCase):
    def test_around_the_power_on_s_1080p_only(self):
        self.assertEqual(MAIN.count("xo_xenos_edid_again(1);"), 1)
        hd = function(MAIN, "static void hd_boot(void) {")
        self.assertLess(hd.index("xo_xenos_edid_again(1);"), hd.index("xo_xenos_hd(cpu_version()"))
        self.assertLess(hd.index("hd_sound_again();"), hd.index("xo_xenos_edid_again(0);"))
        self.assertIn('"1080P : AU DEMARRAGE, IDENTITE DE L\'ECRAN REPRISE "', hd)

    def test_libxenons_text_unchanged_the_sound_s_reading_only(self):
        sound = function(XENOS, "static struct edid *sound_edid(void) {")
        self.assertIn("if (edid_again && edid_kept_bytes) {", sound)
        self.assertIn("struct edid *edid = edid_one_pass();", sound)        # V1.62.0: in one pass (it was xenos_get_edid).
        self.assertIn("monitor = xenos_detect_hdmi_monitor(sound_edid()) ? 1u : 0u;", XENOS)
        self.assertGreater(XENOS.index("static struct edid *sound_edid(void) {"), XENOS.index("/* LIBXENON-END */"))


if __name__ == "__main__":
    unittest.main()

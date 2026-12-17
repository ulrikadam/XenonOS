"""V1.62.1 (the journal of the user's trial of V1.62.0, 15 December 2026, 18 h 12): the screen's EDID in one pass,
1 816 messages instead of 3 103, but 2.8 s: 1.56 ms a message, and not one wait of a millisecond. The sound
prepared after the 1080p says the same: 13 messages in 21 ms. Before, with the port read once a millisecond, 3 089
messages took 3.5 s: the controller answered in less than a millisecond. Read without a pause, as libxenon reads
it, it answers more slowly.

- the port is read again every eighth of a millisecond (xo_delay_eighth: the time base, nothing of the controller
  touched meanwhile); eight of them count as one of the hundred milliseconds a question may take, as before;
- the journal says after how many eighths the answers came, to set this right from what the console says;
- the small loader asks as it always did.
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
from test_hdmi_sound import Report, hdmi_edid  # noqa: E402
from test_xenos_init import attach  # noqa: E402
from xenos_model import BOARDS, Board  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
SMC = (ROOT / "kernel/smc.c").read_text(encoding="utf-8")
NL = chr(10)


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


class Late(Board):
    """A controller whose answer is there only at the `late`-th reading of its port after the first."""

    def __init__(self, late, **board):
        super().__init__(**board)
        self.late, self.looks = late, 0

    def port_read(self, address):
        if address == 0xea001094 and self.inbox:
            self.looks += 1
            if self.looks <= self.late:
                return 0
            self.looks = 0
        return super().port_read(address)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class EighthTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def board(self, kind=Board, **change):
        board = kind(**{**BOARDS["trinity_hdmi"], **change})
        attach(self.lib, board)
        return board

    def spread(self):
        out = (ctypes.c_uint32 * 10)()
        self.lib.xo_smc_ask_spread(out)
        return list(out)

    def asked(self, board):
        """The cable's question: its code, the eighths and milliseconds it waited, where its answer was counted."""
        eighths, waited, spread = self.lib.xo_test_eighths(), self.lib.xo_smc_ask_waited(), self.spread()
        code = ctypes.c_uint32()
        problem = self.lib.xo_smc_cable(ctypes.byref(code))
        counted = [i for i, (new, old) in enumerate(zip(self.spread(), spread)) if new != old]
        return (problem, code.value, self.lib.xo_test_eighths() - eighths, self.lib.xo_smc_ask_waited() - waited,
                counted, sum(self.spread()) - sum(spread))

    def test_an_eighth_between_two_readings(self):
        for late, milliseconds, place in ((0, 0, 0), (1, 0, 1), (3, 0, 3), (7, 0, 7), (8, 1, 8), (9, 1, 9), (20, 2, 9),
                                          (799, 99, 9)):
            with self.subTest(late=late):
                board = self.board(Late, late=late)
                self.assertEqual(self.asked(board), (0, 0x1f, late, milliseconds, [place], 1))
                self.assertEqual(board.delays, 0)                           # Never a whole millisecond at a time.

    def test_never_read_without_a_pause(self):
        # What V1.62.0 did: 20 000 readings before the first wait. One reading, then an eighth, each time.
        board = self.board(Late, late=500)
        reads = []
        inner = board.port_read
        board.port_read = lambda address: (reads.append(address), inner(address))[1]
        attach(self.lib, board)
        before = self.lib.xo_test_eighths()
        self.assertEqual(self.asked(board)[:2], (0, 0x1f))
        looks = reads.count(0xea001094) - 1                                 # The last one found the answer.
        self.assertEqual(self.lib.xo_test_eighths() - before + 0, 500)
        self.assertLessEqual(looks - 500, 9)                                # And what was drained before the question.

    def test_no_answer_a_hundred_milliseconds_as_before(self):
        board = self.board(silent=True)
        problem, _, eighths, milliseconds, counted, answers = self.asked(board)
        self.assertEqual((problem, eighths, milliseconds, counted, answers), (2, 800, 100, [], 0))
        self.assertEqual(board.delays, 0)
        self.assertEqual([e for e in board.events if e.startswith("s ")], ["s " + bytes([0x0f]).ljust(16, b"\0").hex()])

    def test_the_whole_reading_on_a_board_that_answers_at_once(self):
        board = self.board(edid=hdmi_edid())
        eighths, before = self.lib.xo_test_eighths(), self.spread()
        report = Report()
        self.assertEqual(self.lib.xo_hdmi_sound_trial(ctypes.byref(report)), 0)
        self.assertEqual(self.lib.xo_test_eighths(), eighths)
        after = self.spread()
        self.assertEqual(after[0] - before[0], report.messages)             # Each of its answers counted, at 0.
        self.assertEqual(after[1:], before[1:])

    def test_a_controller_that_takes_three_eighths(self):
        # The whole reading on such a controller: three eighths a message, never a millisecond.
        board = self.board(Late, late=3, edid=hdmi_edid())
        eighths, before, waited = self.lib.xo_test_eighths(), self.spread(), self.lib.xo_smc_ask_waited()
        report = Report()
        self.assertEqual(self.lib.xo_hdmi_sound_trial(ctypes.byref(report)), 0)
        self.assertEqual((report.monitor, report.written), (1, 11))
        self.assertEqual(self.lib.xo_test_eighths() - eighths, 3 * report.messages)
        self.assertEqual(self.spread()[3] - before[3], report.messages)
        self.assertEqual(self.lib.xo_smc_ask_waited(), waited)


class FormTests(unittest.TestCase):
    def test_the_kernels_only(self):
        ask = function(SMC, "static u32 ask_message(const u8 query[16], u8 message[16]) {")
        self.assertIn("#ifndef XO_IN_LOADER" + NL + "            xo_delay_eighth();", ask)
        self.assertIn("            if (++eighths % ASK_EIGHTHS) continue;" + NL + "            ask_waited++;" + NL + "#else" + NL
                      + "            xo_delay_ms(1);" + NL + "#endif" + NL + "            ms++;" + NL
                      + "            continue;", ask)
        self.assertNotIn("ASK_SOON", SMC.replace("ASK_SOON readings", ""))  # No more reading without a pause.
        self.assertEqual(SMC.count("xo_mmio_write32le("), 5)                # Not one write more.
        self.assertEqual(SMC.count("xo_delay_eighth("), 2)                  # V1.63.1: before a message is sent too.
        loader = (ROOT / "loader/loader.c").read_text(encoding="utf-8")
        self.assertNotIn("xo_delay_eighth", loader)

    def test_an_eighth_on_the_time_base(self):
        eighth = function(MAIN, "void xo_delay_eighth(void) {")
        self.assertIn("if (timebase_low() - start >= XO_TIMEBASE_HZ / 8000u) return;", eighth)
        self.assertIn("spins < 51000u", eighth)                             # Bounded, as xo_delay_ms.
        self.assertNotIn("xo_mmio", eighth)                                 # Nothing of the controller meanwhile.

    def test_on_the_journal(self):
        log = function(MAIN, "static void boot_log(void) {")
        self.assertIn('"CONTROLEUR : REPONSES APRES 0 A 8 HUITIEMES DE MS :"', log)
        self.assertIn('", PLUS TARD "', log)
        self.assertLess(log.index("hdmi_log(boot_hdmi_code);"), log.index("xo_smc_ask_spread(spread);"))


if __name__ == "__main__":
    unittest.main()

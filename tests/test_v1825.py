"""V1.82.5 (the user's "La vitesse d'abord", 18 December 2026): a thread that waits always leaves its core to the
other thread (M35's hints: low priority, a few cycles held back), whether thread 0's own rest is on or not. That rest
was set from a page taken out in V1.35.0 and stayed off since: a program's task with nothing to do then waited
turning as fast as it could, and the kernel gives a program's second task the core of the program's own thread (the
PlayStation's emulator computes there). Read in the source: on the PC the hints are nothing (kernel/smp.c).
What it gives on the console is the console's to say.
"""
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SMP = (ROOT / "kernel/smp.c").read_text(encoding="utf-8")
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
NL = "\n"


def function(start, text):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


class RestTests(unittest.TestCase):
    def test_a_waiting_thread_always_rests(self):
        pause = function("void xo_smp_pause(void) {", SMP)
        self.assertNotIn("resting", pause)
        self.assertLess(pause.index("low();"), pause.index("pause();"))
        self.assertLess(pause.index("pause();"), pause.index("normal();"))
        step = function("void xo_smp_step(u32 thread) {", SMP)
        idle = step[step.index("if (wanted == slot->done) {"):step.index("maybe_sleep(thread, slot);")]
        self.assertNotIn("resting", idle)
        self.assertIn("low();\n        pause();", idle)
        work = step[step.index("maybe_sleep(thread, slot);"):]
        self.assertIn("normal();", work)                            # Its priority back before any work.

    def test_thread_0_s_own_rest_unchanged(self):
        rest = function("void xo_smp_rest_main(void) {", SMP)
        self.assertIn("if (!resting) return;", rest)
        self.assertNotIn("xo_smp_rest_set(", MAIN)                  # Still never set: off, as before.

    def test_where_waits_rest(self):
        member = function("static u32 user_member(void *argument) {", MAIN)
        self.assertIn("if (next == XO_TEAM_WAIT) {\n            xo_smp_pause();", member)
        self.assertIn("xo_smp_pause();", MAIN[MAIN.index("    case XO_REQUEST_TASK_WAIT:"):][:400])

    def test_the_version(self):
        self.assertIn('#define XO_VERSION "V1.8', (ROOT / "include/version.h").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()

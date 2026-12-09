"""V1.23.8 (the review of the kernel, point 2; the user's "Ok continue"): a program that ended behind the menu.

Its end was read only at the Guide button. Until then its thread was free: the next band of the interface,
or a share of a copy, ran on it, and that job's result took the place of the program's: a fault went for a
plain end. A program's thread is now held from its start until its end is read (kernel/smp.c,
xo_smp_hold): it takes no job, counts as busy, and its last result stays.

Against the kernel's own smp.c on the PC, where the test plays each thread's turn."""
import ctypes
import os
from pathlib import Path
import unittest

from native_video import load_renderer

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
SMP = (ROOT / "kernel/smp.c").read_text(encoding="utf-8")
NL = chr(10)
FAULT = 0xfffffffc


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class HeldThreadTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()
        cls.lib.xo_smp_start()
        for thread in range(1, 6): cls.lib.xo_smp_arrive(thread)
        cls.program = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p)(lambda a: FAULT)
        cls.band = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p)(lambda a: 0)

    def setUp(self):
        self.lib.xo_smp_test_awake()
        value = ctypes.c_uint32()
        for thread in range(1, 6): self.lib.xo_smp_wait(thread, ctypes.byref(value), 5)
        self.assertEqual(self.lib.xo_smp_busy(), 0)

    def pointer(self, job):
        return ctypes.cast(job, ctypes.c_void_p)

    def done(self, thread):
        value = ctypes.c_uint32(0xdeadbeef)
        return self.lib.xo_smp_done(thread, ctypes.byref(value)), value.value

    def bands(self, count=5):
        """`count` jobs given to whoever is free, as the interface gives its bands; the threads that took one."""
        took, value = [], ctypes.c_uint32()
        for _ in range(count):
            thread = self.lib.xo_smp_run(self.pointer(self.band), None)
            if thread: took.append(thread)
        for thread in took: self.assertEqual(self.lib.xo_smp_wait(thread, ctypes.byref(value), 5), 1)
        return took

    def test_what_went_wrong_before(self):
        """Not held: the program's thread is the first one given away, and its result is the band's."""
        thread = self.lib.xo_smp_run(self.pointer(self.program), None)
        self.lib.xo_smp_step(thread)                    # The program ends, behind the menu.
        self.assertEqual(self.done(thread), (1, FAULT))
        self.assertIn(thread, self.bands())
        self.assertEqual(self.done(thread), (1, 0))     # A fault read as a plain end.

    def test_a_held_thread_keeps_its_result(self):
        thread = self.lib.xo_smp_run(self.pointer(self.program), None)
        self.lib.xo_smp_hold(thread, 1)
        self.assertEqual(self.lib.xo_smp_busy(), 1 << thread)
        self.lib.xo_smp_step(thread)                    # It ends: still its owner's.
        self.assertEqual(self.lib.xo_smp_busy(), 1 << thread)
        for _ in range(20):
            took = self.bands()
            self.assertEqual(sorted(took), sorted(set(range(1, 6)) - {thread}))     # The four others, never it.
        self.assertEqual(self.lib.xo_smp_run_on(thread, self.pointer(self.band), None), 0)
        self.assertEqual(self.done(thread), (1, FAULT))                             # Read at the Guide button.
        self.lib.xo_smp_hold(thread, 0)                 # Its end is read.
        self.assertEqual(self.lib.xo_smp_busy(), 0)
        self.assertIn(thread, self.bands())             # Anybody's again.

    def test_only_a_real_thread_is_held(self):
        for thread in (0, 6, 99, 0xffffffff):
            self.lib.xo_smp_hold(thread, 1)
        self.assertEqual(self.lib.xo_smp_busy(), 0)
        self.assertEqual(sorted(self.bands()), [1, 2, 3, 4, 5])
        self.lib.xo_smp_hold(3, 1)
        self.lib.xo_smp_hold(5, 1)
        self.lib.xo_smp_hold(3, 0)                      # One let go: the other still held.
        self.assertEqual(self.lib.xo_smp_busy(), 1 << 5)
        self.lib.xo_smp_test_awake()                    # Everything back to its first state.
        self.assertEqual(self.lib.xo_smp_busy(), 0)


class FormTests(unittest.TestCase):
    def test_held_from_its_start_to_its_end_read(self):
        run = function(MAIN, "static void run_program(struct xo_fat *fs, const struct xo_fat_entry *file, u32 source, u32 directory, u32 media) {")
        self.assertLess(run.index("opened[program].helper = helper;"), run.index("xo_smp_hold(helper, 1);"))
        self.assertLess(run.index("xo_smp_hold(helper, 1);"), run.index("front(program, 0);"))
        ended = function(MAIN, "static void program_ended(u32 program, u32 result) {")
        self.assertLess(ended.index("xo_smp_hold(helper, 0);"), ended.index("team_close(program)"))
        self.assertEqual(MAIN.count("xo_smp_hold("), 2)
        # A lost program's thread is waited for by its being busy: it must not stay held.
        self.assertLess(ended.index("xo_smp_hold(helper, 0);"), ended.index("opened[program].state = OPEN_LOST;"))

    def test_every_way_to_a_thread_passes_a_held_one(self):
        self.assertIn("if (!job || !idle(thread) || ((held >> thread) & 1u)) return 0;", function(SMP, "u32 xo_smp_run_on(u32 thread, xo_smp_job job, void *argument) {"))
        self.assertIn("if (!idle(t) || ((held >> t) & 1u)) continue;", function(SMP, "u32 xo_smp_run(xo_smp_job job, void *argument) {"))
        self.assertIn("if (present(t) && (!idle(t) || ((held >> t) & 1u))) mask |= 1u << t;", function(SMP, "u32 xo_smp_busy(void) {"))
        # The other ways in ask xo_smp_busy first (kernel/spread.c, the tasks of a program).
        self.assertIn("u32 busy = xo_smp_busy(), alive = xo_smp_alive();", (ROOT / "kernel/spread.c").read_text(encoding="utf-8"))
        self.assertIn("return (xo_smp_alive() >> thread & 1u) && !(xo_smp_busy() >> thread & 1u);", MAIN)


if __name__ == "__main__":
    unittest.main()

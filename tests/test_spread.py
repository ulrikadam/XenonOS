"""Filling and copying large blocks shared between processor threads, run
on Windows x64. The PC plays each helper thread's turn while the caller
waits for it: the test proves that every word ends up right whatever the
cutting, and that nothing is written outside the block. It does not prove
that the parts are written at the same time: only the console shows that.
"""
import ctypes
import os
import random
import unittest
from native_video import load_renderer

GUARD = 64                                  # Words kept around the block, never to be touched.


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class SpreadTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()
        cls.lib.xo_smp_start()
        for thread in range(1, 6):
            cls.lib.xo_smp_arrive(thread)

    def setUp(self):
        self.lib.xo_spread_limit(4)
        self.rng = random.Random(31)

    def block(self, words, value=0x5a5a5a5a):
        memory = (ctypes.c_uint32 * (words + 2 * GUARD))(*([value] * (words + 2 * GUARD)))
        return memory, ctypes.byref(memory, GUARD * 4)

    def check(self, memory, words, expected, guard=0x5a5a5a5a):
        data = list(memory)
        self.assertEqual(data[:GUARD], [guard] * GUARD)
        self.assertEqual(data[GUARD + words:], [guard] * GUARD)
        self.assertEqual(data[GUARD:GUARD + words], expected)

    def test_fill_of_every_awkward_size(self):
        for words in (1, 31, 32, 33, 0xffff, 0x10000, 0x10001, 0x10000 + 37, 0x28000 + 5, 5 * 0x10000 + 127):
            memory, at = self.block(words)
            self.lib.xo_spread_fill(at, words, 0x12345678)
            self.check(memory, words, [0x12345678] * words)
            self.assertEqual(self.lib.xo_spread_last(), 1 if words < 0x10000 else 5, words)
            self.assertEqual(self.lib.xo_smp_busy(), 0)

    def test_copy_keeps_every_word_in_its_place(self):
        for words in (7, 0x10000 + 1, 0x30000 + 61):
            source = (ctypes.c_uint32 * words)(*[self.rng.getrandbits(32) for _ in range(words)])
            memory, at = self.block(words)
            self.lib.xo_spread_copy(at, source, words)
            self.check(memory, words, list(source))

    def test_limit_chooses_how_many_threads_share(self):
        words = 0x40000
        for helpers, expected in ((0, 1), (1, 2), (3, 4), (4, 5), (99, 5)):
            self.lib.xo_spread_limit(helpers)
            memory, at = self.block(words)
            self.lib.xo_spread_fill(at, words, helpers + 1)
            self.check(memory, words, [helpers + 1] * words)
            self.assertEqual(self.lib.xo_spread_last(), expected)

    def test_busy_threads_are_left_alone(self):
        job = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p)(lambda a: 0)
        pointer = ctypes.cast(job, ctypes.c_void_p)
        self.assertEqual(self.lib.xo_smp_run_on(2, pointer, None), 2)
        self.assertEqual(self.lib.xo_smp_run_on(4, pointer, None), 4)
        words = 0x40000
        memory, at = self.block(words)
        self.lib.xo_spread_fill(at, words, 9)
        self.check(memory, words, [9] * words)
        self.assertEqual(self.lib.xo_spread_last(), 3)              # Caller, threads 3 and 5.
        self.assertEqual(self.lib.xo_smp_busy(), 0b10100)           # The busy ones were not disturbed.
        for thread in (2, 4):
            self.lib.xo_smp_wait(thread, ctypes.byref(ctypes.c_uint32()), 1)

    def test_thread_one_never_helps(self):
        jobs = self.lib.xo_smp_jobs(1)
        memory, at = self.block(0x80000)
        self.lib.xo_spread_fill(at, 0x80000, 1)
        self.assertEqual(self.lib.xo_smp_jobs(1), jobs)

    def test_nothing_to_do(self):
        memory, at = self.block(16)
        self.lib.xo_spread_fill(at, 0, 1)
        self.lib.xo_spread_fill(None, 16, 1)
        self.lib.xo_spread_copy(at, None, 16)
        self.lib.xo_spread_copy(None, at, 16)
        self.check(memory, 16, [0x5a5a5a5a] * 16)


if __name__ == "__main__":
    unittest.main()

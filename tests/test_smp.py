"""Runs the code of the secondary processor threads on Windows x64.

The PC has no second Xenon thread to offer: the test plays each thread in
turn by calling xo_smp_step itself. It proves the bookkeeping (who is alive,
which request is finished, which result belongs to whom), not that six
PowerPC threads run side by side: only the console can show that.
"""
import ctypes
import os
import unittest
from native_video import load_renderer


def primes_below(limit):
    return sum(1 for n in range(2, limit) if all(n % d for d in range(2, int(n ** 0.5) + 1)))


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class SmpTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()
        cls.lib.xo_smp_start()

    def result(self, thread):
        value = ctypes.c_uint32(0xdeadbeef)
        return self.lib.xo_smp_done(thread, ctypes.byref(value)), value.value

    def test_work_matches_an_independent_count(self):
        for limit in (0, 1, 2, 3, 4, 10, 100, 1000, 5000):
            self.assertEqual(self.lib.xo_smp_work(limit), primes_below(limit), limit)

    def test_entry_refuses_thread_zero_and_unknown_threads(self):
        before = self.lib.xo_smp_alive()
        for thread in (0, 6, 7, 0xffffffff):
            self.lib.xo_smp_entry(thread)            # Returns at once: nothing to run.
            self.lib.xo_smp_step(thread)
            self.assertEqual(self.lib.xo_smp_post(thread, 10), 0)
            self.assertEqual(self.result(thread), (0, 0xdeadbeef))
            self.assertEqual(self.lib.xo_smp_beats(thread), 0)
        self.assertEqual(self.lib.xo_smp_alive(), before)

    def test_thread_zero_is_always_counted(self):
        self.assertEqual(self.lib.xo_smp_alive() & 1, 1)

    def test_1_absent_thread_gets_no_request(self):
        # Runs first (name order): no thread has arrived yet. A turn of the
        # loop alone does not make one alive, and nothing can be asked of it.
        for thread in range(1, 6):
            beats = self.lib.xo_smp_beats(thread)
            self.lib.xo_smp_step(thread)
            self.assertEqual(self.lib.xo_smp_beats(thread), beats + 1)
            self.assertEqual(self.lib.xo_smp_alive() >> thread & 1, 0)
            self.assertEqual(self.lib.xo_smp_post(thread, 100), 0)
            self.assertEqual(self.result(thread), (0, 0xdeadbeef))

    def test_2_threads_arrive_one_by_one(self):
        self.assertEqual(self.lib.xo_smp_alive(), 1)
        expected = 1
        for thread in (3, 1, 5):
            self.assertEqual(self.lib.xo_smp_arrive(thread), 1)
            expected |= 1 << thread
            self.assertEqual(self.lib.xo_smp_alive(), expected)
        for thread in (0, 6, 100):
            self.assertEqual(self.lib.xo_smp_arrive(thread), 0)
        self.assertEqual(self.lib.xo_smp_alive(), expected)
        for thread in (2, 4):
            self.lib.xo_smp_arrive(thread)
        self.assertEqual(self.lib.xo_smp_alive(), 0x3f)

    def test_3_each_thread_answers_its_own_request(self):
        limits = {1: 50, 2: 300, 3: 7, 4: 1000, 5: 2}
        for thread, limit in limits.items():
            self.assertEqual(self.result(thread), (1, 0))      # Idle: nothing pending.
            self.assertEqual(self.lib.xo_smp_post(thread, limit), 1)
            self.assertEqual(self.result(thread), (0, 0xdeadbeef))
            self.assertEqual(self.lib.xo_smp_post(thread, 9), 0)  # One request at a time.
        # Threads take their turn in another order than the requests.
        for thread in (4, 2, 5, 1, 3):
            self.lib.xo_smp_step(thread)
            self.assertEqual(self.result(thread), (1, primes_below(limits[thread])))
        # The refused second request changed nothing; a turn with nothing
        # pending keeps the result.
        for thread, limit in limits.items():
            self.lib.xo_smp_step(thread)
            self.assertEqual(self.result(thread), (1, primes_below(limit)))

    def test_4_a_thread_can_be_asked_again(self):
        for limit in (20, 200, 20):
            self.assertEqual(self.lib.xo_smp_post(2, limit), 1)
            self.lib.xo_smp_step(2)
            self.assertEqual(self.result(2), (1, primes_below(limit)))

    # ---- handing jobs out
    def expected_choice(self):
        """The rule of xo_smp_run, written a second time: a free thread whose
        neighbour is free first, the kernel's neighbour last, then the
        thread that has worked least, then the lowest number."""
        busy, best = self.lib.xo_smp_busy(), None
        for thread in range(1, 6):
            if busy >> thread & 1:
                continue
            neighbour = thread ^ 1
            cost = 2 if neighbour == 0 else 1 if busy >> neighbour & 1 else 0
            key = (cost, self.lib.xo_smp_jobs(thread), thread)
            if best is None or key < best:
                best = key
        return best[2] if best else 0

    def test_5_jobs_go_to_the_best_free_thread(self):
        seen = []
        job = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p)(lambda a: seen.append(a) or (a or 0) * 3)
        pointer = ctypes.cast(job, ctypes.c_void_p)
        self.assertEqual(self.lib.xo_smp_busy(), 0)
        chosen = []
        for number in range(1, 6):
            expected = self.expected_choice()
            self.assertEqual(self.lib.xo_smp_run(pointer, number * 100), expected)
            chosen.append(expected)
        self.assertEqual(sorted(chosen), [1, 2, 3, 4, 5])
        self.assertEqual(chosen[-1], 1)                             # The kernel's own core last.
        self.assertNotEqual(chosen[0] ^ 1, chosen[1])               # Two cores before two threads of one.
        self.assertEqual(self.lib.xo_smp_busy(), 0x3e)
        self.assertEqual(self.lib.xo_smp_run(pointer, 600), 0)      # Nobody free.
        self.assertEqual(seen, [])                                  # Nothing ran on the caller.
        for number, thread in enumerate(chosen, 1):
            value = ctypes.c_uint32()
            jobs = self.lib.xo_smp_jobs(thread)
            self.assertEqual(self.lib.xo_smp_wait(thread, ctypes.byref(value), 5), 1)
            self.assertEqual(value.value, number * 300)             # Its own argument, its own result.
            self.assertEqual(self.lib.xo_smp_jobs(thread), jobs + 1)
        self.assertEqual(sorted(seen), [100, 200, 300, 400, 500])
        self.assertEqual(self.lib.xo_smp_busy(), 0)

    def test_6_no_job_no_thread(self):
        job = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p)(lambda a: 1)
        pointer = ctypes.cast(job, ctypes.c_void_p)
        self.assertEqual(self.lib.xo_smp_run(None, 1), 0)
        for thread in (0, 6, 99):
            self.assertEqual(self.lib.xo_smp_run_on(thread, pointer, 1), 0)
        self.assertEqual(self.lib.xo_smp_run_on(3, None, 1), 0)
        self.assertEqual(self.lib.xo_smp_busy(), 0)
        self.assertEqual(self.lib.xo_smp_run_on(3, pointer, 1), 3)
        self.assertEqual(self.lib.xo_smp_run_on(3, pointer, 1), 0)  # Busy.
        value = ctypes.c_uint32()
        self.assertEqual(self.lib.xo_smp_wait(3, ctypes.byref(value), 5), 1)

    # ---- requests from a job to thread 0
    def ask(self, call, values):
        answer = ctypes.c_uint32(0xdeadbeef)
        return self.lib.xo_smp_ask(call, (ctypes.c_uint32 * 6)(*values), ctypes.byref(answer)), answer.value

    def test_7_a_request_reaches_thread_zero_and_its_answer_comes_back(self):
        seen = []

        def serve():
            call, values = ctypes.c_uint32(), (ctypes.c_uint32 * 6)()
            while self.lib.xo_smp_asked(ctypes.byref(call), values):
                seen.append((call.value, list(values)))
                self.lib.xo_smp_answer(call.value * 1000 + values[5])
        hook = ctypes.CFUNCTYPE(None)(serve)
        self.lib.xo_smp_ask_hook(ctypes.cast(hook, ctypes.c_void_p))
        try:
            self.lib.xo_smp_ask_stop(0)
            call, values = ctypes.c_uint32(), (ctypes.c_uint32 * 6)()
            self.assertEqual(self.lib.xo_smp_asked(ctypes.byref(call), values), 0)   # Nothing waiting.
            self.assertEqual(self.ask(7, [1, 2, 3, 4, 5, 6]), (1, 7006))
            self.assertEqual(self.ask(9, [0xffffffff, 0, 0, 0, 0, 1]), (1, 9001))
            self.assertEqual(seen, [(7, [1, 2, 3, 4, 5, 6]), (9, [0xffffffff, 0, 0, 0, 0, 1])])
            self.lib.xo_smp_answer(5)                               # Nothing asked: ignored.
            self.assertEqual(self.ask(3, [0] * 6), (1, 3000))
            # Thread 0 asks the job to stop: no request is taken any more.
            self.lib.xo_smp_ask_stop(1)
            self.assertEqual(self.ask(4, [0] * 6), (0, 0xdeadbeef))
            self.assertEqual(len(seen), 3)
            self.lib.xo_smp_ask_stop(0)
            self.assertEqual(self.ask(4, [0] * 6), (1, 4000))
        finally:
            self.lib.xo_smp_ask_hook(None)

    def test_8_an_unanswered_request_is_dropped_when_asking_starts_again(self):
        self.lib.xo_smp_ask_stop(0)
        self.assertEqual(self.ask(2, [9] * 6), (0, 0xdeadbeef))     # Nobody plays thread 0.
        call, values = ctypes.c_uint32(), (ctypes.c_uint32 * 6)()
        self.assertEqual(self.lib.xo_smp_asked(ctypes.byref(call), values), 1)
        self.assertEqual((call.value, list(values)), (2, [9] * 6))
        self.lib.xo_smp_ask_stop(1)
        self.assertEqual(self.lib.xo_smp_asked(ctypes.byref(call), values), 0)   # Stopped: not served.
        self.lib.xo_smp_ask_stop(0)
        self.assertEqual(self.lib.xo_smp_asked(ctypes.byref(call), values), 0)   # And forgotten.

    def test_9_rest_changes_nothing_but_the_pace(self):
        self.assertEqual(self.lib.xo_smp_rest_on(), 1)              # On from the start.
        for on in (0, 1):
            self.lib.xo_smp_rest_set(on)
            self.assertEqual(self.lib.xo_smp_rest_on(), on)
            beats = self.lib.xo_smp_beats(4)
            self.lib.xo_smp_step(4)                                 # An idle turn, resting or not.
            self.lib.xo_smp_rest_main()
            self.assertEqual(self.lib.xo_smp_beats(4), beats + 1)
            self.assertEqual(self.lib.xo_smp_post(4, 100), 1)       # Work is still taken at once.
            self.lib.xo_smp_step(4)
            self.assertEqual(self.result(4), (1, primes_below(100)))
        self.lib.xo_smp_rest_set(7)
        self.assertEqual(self.lib.xo_smp_rest_on(), 1)


if __name__ == "__main__":
    unittest.main()

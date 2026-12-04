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
    PROGRAM = 0                         # Whose requests to thread 0 are played, but where it says otherwise.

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
        return self.lib.xo_smp_ask(self.PROGRAM, call, (ctypes.c_uint32 * 6)(*values), ctypes.byref(answer)), answer.value

    def test_7_a_request_reaches_thread_zero_and_its_answer_comes_back(self):
        seen = []

        def serve():
            call, values = ctypes.c_uint32(), (ctypes.c_uint32 * 6)()
            while self.lib.xo_smp_asked(self.PROGRAM, ctypes.byref(call), values):
                seen.append((call.value, list(values)))
                self.lib.xo_smp_answer(self.PROGRAM, call.value * 1000 + values[5])
        hook = ctypes.CFUNCTYPE(None)(serve)
        self.lib.xo_smp_ask_hook(ctypes.cast(hook, ctypes.c_void_p))
        try:
            self.lib.xo_smp_ask_stop(self.PROGRAM, 0)
            call, values = ctypes.c_uint32(), (ctypes.c_uint32 * 6)()
            self.assertEqual(self.lib.xo_smp_asked(self.PROGRAM, ctypes.byref(call), values), 0)   # Nothing waiting.
            self.assertEqual(self.ask(7, [1, 2, 3, 4, 5, 6]), (1, 7006))
            self.assertEqual(self.ask(9, [0xffffffff, 0, 0, 0, 0, 1]), (1, 9001))
            self.assertEqual(seen, [(7, [1, 2, 3, 4, 5, 6]), (9, [0xffffffff, 0, 0, 0, 0, 1])])
            self.lib.xo_smp_answer(self.PROGRAM, 5)                               # Nothing asked: ignored.
            self.assertEqual(self.ask(3, [0] * 6), (1, 3000))
            # Thread 0 asks the job to stop: no request is taken any more.
            self.lib.xo_smp_ask_stop(self.PROGRAM, 1)
            self.assertEqual(self.ask(4, [0] * 6), (0, 0xdeadbeef))
            self.assertEqual(len(seen), 3)
            self.lib.xo_smp_ask_stop(self.PROGRAM, 0)
            self.assertEqual(self.ask(4, [0] * 6), (1, 4000))
        finally:
            self.lib.xo_smp_ask_hook(None)

    def test_8_an_unanswered_request_is_dropped_when_asking_starts_again(self):
        self.lib.xo_smp_ask_stop(self.PROGRAM, 0)
        self.assertEqual(self.ask(2, [9] * 6), (0, 0xdeadbeef))     # Nobody plays thread 0.
        call, values = ctypes.c_uint32(), (ctypes.c_uint32 * 6)()
        self.assertEqual(self.lib.xo_smp_asked(self.PROGRAM, ctypes.byref(call), values), 1)
        self.assertEqual((call.value, list(values)), (2, [9] * 6))
        self.lib.xo_smp_ask_stop(self.PROGRAM, 1)
        self.assertEqual(self.lib.xo_smp_asked(self.PROGRAM, ctypes.byref(call), values), 0)   # Stopped: not served.
        self.lib.xo_smp_ask_stop(self.PROGRAM, 0)
        self.assertEqual(self.lib.xo_smp_asked(self.PROGRAM, ctypes.byref(call), values), 0)   # And forgotten.

    def test_8b_two_programs_ask_without_waiting_for_each_other(self):
        lib, values = self.lib, (ctypes.c_uint32 * 6)
        call, got, answer = ctypes.c_uint32(), values(), ctypes.c_uint32(0xdeadbeef)
        def waiting(program):
            return (call.value, list(got)) if lib.xo_smp_asked(program, ctypes.byref(call), got) else None
        for program in (0, 1): lib.xo_smp_ask_stop(program, 0)
        # Nobody plays thread 0 yet: both requests stay, each in its own place.
        self.assertEqual(lib.xo_smp_ask(0, 11, values(1, 2, 3, 4, 5, 6), ctypes.byref(answer)), 0)
        self.assertEqual(lib.xo_smp_ask(1, 22, values(9, 8, 7, 6, 5, 4), ctypes.byref(answer)), 0)
        self.assertEqual(waiting(0), (11, [1, 2, 3, 4, 5, 6]))
        self.assertEqual(waiting(1), (22, [9, 8, 7, 6, 5, 4]))
        lib.xo_smp_answer(1, 5)                                     # The second is answered, the first still waits.
        self.assertEqual((waiting(0), waiting(1)), ((11, [1, 2, 3, 4, 5, 6]), None))
        lib.xo_smp_ask_stop(0, 1)                                   # The first is stopped: not the second.
        hook = ctypes.CFUNCTYPE(None)(lambda: [lib.xo_smp_answer(p, 100 + p) for p in (0, 1)
                                               if lib.xo_smp_asked(p, ctypes.byref(call), got)])
        lib.xo_smp_ask_hook(ctypes.cast(hook, ctypes.c_void_p))
        try:
            self.assertEqual(lib.xo_smp_ask(0, 1, values(), ctypes.byref(answer)), 0)
            self.assertEqual((lib.xo_smp_ask(1, 1, values(), ctypes.byref(answer)), answer.value), (1, 101))
            lib.xo_smp_ask_stop(0, 0)
            self.assertEqual((lib.xo_smp_ask(0, 1, values(), ctypes.byref(answer)), answer.value), (1, 100))
            for stopped in (0, 1):                                  # Whichever is stopped, then let go on again.
                for stop in (1, 0):
                    lib.xo_smp_ask_stop(stopped, stop)
                    self.assertEqual([lib.xo_smp_ask(p, 1, values(), ctypes.byref(answer)) for p in (0, 1)],
                                     [int(not (stop and p == stopped)) for p in (0, 1)], (stopped, stop))
                lib.xo_smp_ask_stop(1 - stopped, 1)                 # Letting one go on does not let the other.
                lib.xo_smp_ask_stop(stopped, 0)
                self.assertEqual(lib.xo_smp_ask(1 - stopped, 1, values(), ctypes.byref(answer)), 0)
                lib.xo_smp_ask_stop(1 - stopped, 0)
            answer.value = 100
            for none in (2, 0xffffffff):                            # No such program: no answer, nothing waiting.
                lib.xo_smp_ask_stop(none, 1)
                lib.xo_smp_answer(none, 7)
                self.assertEqual((lib.xo_smp_ask(none, 1, values(), ctypes.byref(answer)), waiting(none)), (0, None))
            self.assertEqual(answer.value, 100)
        finally:
            lib.xo_smp_ask_hook(None)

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

    # ---- sleep: the bookkeeping (stopping a thread for real is PowerPC code)
    HALF_SECOND, TENTH = 49875000 // 2, 49875000 // 10

    def sleeping(self):
        """Switches sleep on with a sleeper that only notes who slept."""
        self.slept = []
        self.sleeper = ctypes.CFUNCTYPE(None, ctypes.c_uint32)(lambda thread: self.slept.append(thread))
        self.lib.xo_smp_test_awake()
        self.addCleanup(self.lib.xo_smp_test_awake)
        self.lib.xo_smp_test_clock(1000)
        for thread in range(1, 6):
            self.lib.xo_smp_step(thread)                            # Idle from now: sleep is still off.
        self.lib.xo_smp_sleep_set(1, ctypes.cast(self.sleeper, ctypes.c_void_p))

    def test_a1_sleep_is_off_until_asked(self):
        self.lib.xo_smp_test_awake()
        self.assertEqual(self.lib.xo_smp_sleep_on(), 0)
        self.lib.xo_smp_test_clock(10 ** 9)
        for thread in range(1, 6):
            self.lib.xo_smp_step(thread)
            self.assertEqual((self.lib.xo_smp_asleep(thread), self.lib.xo_smp_wakes(thread)), (0, 0))
        self.lib.xo_smp_sleep_set(1, None)                          # No way to sleep given: stays off.
        self.assertEqual(self.lib.xo_smp_sleep_on(), 0)

    def test_a2_a_thread_sleeps_after_half_a_second_without_work(self):
        self.sleeping()
        lib = self.lib
        lib.xo_smp_test_clock(1000 + self.HALF_SECOND - 1)
        lib.xo_smp_step(3)
        self.assertEqual((lib.xo_smp_asleep(3), self.slept), (0, []))       # Not yet.
        lib.xo_smp_test_clock(1000 + self.HALF_SECOND)
        lib.xo_smp_step(3)
        self.assertEqual((lib.xo_smp_asleep(3), self.slept, lib.xo_smp_wakes(3)), (1, [3], 1))
        for _ in range(4):                                          # Then at every look, as long as nothing comes.
            lib.xo_smp_step(3)
        self.assertEqual((self.slept, lib.xo_smp_wakes(3)), ([3] * 5, 5))
        self.assertEqual([lib.xo_smp_asleep(t) for t in (1, 2, 4, 5)], [0] * 4)   # The others have not looked yet.

    def test_a3_work_wakes_a_thread_for_the_next_half_second(self):
        self.sleeping()
        lib = self.lib
        lib.xo_smp_test_clock(1000 + self.HALF_SECOND)
        lib.xo_smp_step(2)
        self.assertEqual(lib.xo_smp_asleep(2), 1)
        self.assertEqual(lib.xo_smp_post(2, 100), 1)                # A sleeping thread still takes work...
        lib.xo_smp_step(2)                                          # ...at its next look.
        self.assertEqual(self.result(2), (1, primes_below(100)))
        self.assertEqual(lib.xo_smp_asleep(2), 0)
        before = len(self.slept)
        lib.xo_smp_test_clock(1000 + 2 * self.HALF_SECOND - 1)
        lib.xo_smp_step(2)
        self.assertEqual((lib.xo_smp_asleep(2), len(self.slept)), (0, before))   # Awake while work may follow.
        lib.xo_smp_test_clock(1000 + 2 * self.HALF_SECOND)
        lib.xo_smp_step(2)
        self.assertEqual((lib.xo_smp_asleep(2), len(self.slept)), (1, before + 1))

    def test_a4_awake_threads_are_given_work_first(self):
        self.sleeping()
        lib = self.lib
        lib.xo_smp_test_clock(1000 + self.HALF_SECOND)
        for thread in (2, 3, 4):
            lib.xo_smp_step(thread)                                 # Asleep; 1 and 5 have not looked: awake.
        job = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p)(lambda a: 0)
        pointer = ctypes.cast(job, ctypes.c_void_p)
        first = lib.xo_smp_run(pointer, None)
        self.assertEqual(first, 5)                                  # Awake, and not the kernel's neighbour.
        self.assertEqual(lib.xo_smp_run(pointer, None), 1)          # The last one awake.
        third = lib.xo_smp_run(pointer, None)
        self.assertIn(third, (2, 3, 4))                             # Then a sleeping one: better late than never.
        for thread in range(1, 6):
            lib.xo_smp_step(thread)
        self.assertEqual(lib.xo_smp_busy(), 0)

    def test_a5_switching_sleep_off_wakes_everyone(self):
        self.sleeping()
        lib = self.lib
        lib.xo_smp_test_clock(1000 + self.HALF_SECOND)
        for thread in range(1, 6):
            lib.xo_smp_step(thread)
        self.assertEqual([lib.xo_smp_asleep(t) for t in range(1, 6)], [1] * 5)
        lib.xo_smp_sleep_set(0, None)
        slept = len(self.slept)
        for thread in range(1, 6):
            lib.xo_smp_step(thread)
        self.assertEqual([lib.xo_smp_asleep(t) for t in range(1, 6)], [0] * 5)
        self.assertEqual(len(self.slept), slept)                    # Nobody slept again.

    def test_a6_a_thread_that_does_not_come_back_is_lost_for_good(self):
        self.sleeping()
        lib = self.lib
        start = 1000 + self.HALF_SECOND
        lib.xo_smp_test_clock(start)
        for thread in (2, 4):
            lib.xo_smp_step(thread)
        self.assertEqual(lib.xo_smp_watch(), 0)
        # Thread 4 keeps waking; thread 2 is never heard of again.
        lib.xo_smp_test_clock(start + self.TENTH)
        lib.xo_smp_step(4)
        self.assertEqual(lib.xo_smp_watch(), 0)                     # Exactly a tenth of a second: not late yet.
        lib.xo_smp_test_clock(start + self.TENTH + 1)
        self.assertEqual(lib.xo_smp_watch(), 1 << 2)
        self.assertEqual(lib.xo_smp_lost(), 1 << 2)
        # A lost thread is given nothing, by choice or by name.
        job = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p)(lambda a: 0)
        pointer = ctypes.cast(job, ctypes.c_void_p)
        self.assertEqual(lib.xo_smp_run_on(2, pointer, None), 0)
        chosen = set()
        for _ in range(4):
            chosen.add(lib.xo_smp_run(pointer, None))
        self.assertEqual(chosen, {1, 3, 4, 5})
        self.assertEqual(lib.xo_smp_run(pointer, None), 0)          # The four others are busy: nobody left.
        for thread in range(1, 6):
            lib.xo_smp_step(thread)
        # Even if it came back much later, and the clock went round.
        lib.xo_smp_test_clock((start + (1 << 31) + 5) & 0xffffffff)
        lib.xo_smp_step(4)
        self.assertEqual(lib.xo_smp_watch() & (1 << 2), 1 << 2)

    def test_a7_a_thread_that_woke_after_the_clock_was_read_is_not_lost(self):
        self.sleeping()
        lib = self.lib
        lib.xo_smp_test_clock(5000 + self.HALF_SECOND)
        lib.xo_smp_step(5)
        self.assertEqual(lib.xo_smp_asleep(5), 1)
        lib.xo_smp_test_clock(4000 + self.HALF_SECOND)              # The watcher's reading is the older one.
        self.assertEqual(lib.xo_smp_watch(), 0)

    def test_a8_awake_threads_are_never_counted_lost(self):
        self.sleeping()
        lib = self.lib
        lib.xo_smp_test_clock(1000 + 100 * self.TENTH)              # Ten seconds on: nobody looked, nobody sleeps.
        self.assertEqual(lib.xo_smp_watch(), 0)
        self.assertEqual(lib.xo_smp_post(3, 50), 1)                 # Busy for a long time is not lost either.
        lib.xo_smp_test_clock(1000 + 300 * self.TENTH)
        self.assertEqual(lib.xo_smp_watch(), 0)
        lib.xo_smp_step(3)

    def test_a9_thread_one_guards_thread_zero_whenever_it_has_no_work(self):
        self.sleeping()
        lib = self.lib
        calls = []
        guard = ctypes.CFUNCTYPE(None)(lambda: calls.append(len(self.slept)))
        self.addCleanup(lib.xo_smp_guard_set, None)
        lib.xo_smp_guard_set(ctypes.cast(guard, ctypes.c_void_p))
        for thread in (2, 3, 4, 5):
            lib.xo_smp_step(thread)
        self.assertEqual(calls, [])                                 # Only thread 1 shares thread 0's core.
        lib.xo_smp_step(1)
        self.assertEqual(calls, [0])                                # Awake with nothing to do: it looks.
        lib.xo_smp_test_clock(1000 + self.HALF_SECOND)
        lib.xo_smp_step(1)
        lib.xo_smp_step(1)
        self.assertEqual(calls, [0, 0, 1])                          # Before each sleep too: a thousand times a second.
        self.assertEqual(lib.xo_smp_post(1, 30), 1)
        lib.xo_smp_step(1)
        self.assertEqual(len(calls), 3)                             # Not while it works.
        lib.xo_smp_guard_set(None)
        lib.xo_smp_step(1)
        self.assertEqual(len(calls), 3)


if __name__ == "__main__":
    unittest.main()

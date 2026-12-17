"""The tasks of a program without rights (kernel/team.c, docs/PROTECTION.md).

Who may do what and when runs here as it is, one thread playing all of
them in turn: this says nothing of the order in which real threads see each
other's words. What kernel/main.c does with it is only looked at, as text:
it is not built for the PC. Problem state, translation and several threads
only run on the console.
"""
import ctypes
import itertools
import os
import re
import unittest
from pathlib import Path

from native_video import OfProgram, load_renderer

ROOT = Path(__file__).resolve().parents[1]
NONE, RUNNING, ENDED = range(3)
WAIT, RUN, LEAVE = range(3)
FAULT, INTERRUPTED = 0xfffffffc, 0xfffffffa
MAIN = 2


def requests():
    """The requests of include/xo_app.h, by name."""
    text = (ROOT / "include/xo_app.h").read_text(encoding="utf-8")
    block = re.search(r"enum \{\s*(XO_REQUEST_EXIT,.*?)\};", text, re.S).group(1)
    block = re.sub(r"/\*.*?\*/", "", block, flags=re.S)
    numbers, value = {}, 0
    for item in block.split(","):
        name, _, given = item.strip().partition("=")
        if given: value = int(given)
        numbers[name.strip().replace("XO_REQUEST_", "")] = value
        value += 1
    return numbers


class Task(ctypes.Structure):
    _fields_ = [("entry", ctypes.c_uint32), ("stack", ctypes.c_uint32)]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class TeamTests(unittest.TestCase):
    PROGRAM = 0

    @classmethod
    def setUpClass(cls):
        cls.lib = OfProgram(load_renderer(), cls.PROGRAM)

    def setUp(self):
        for program in (0, 1):
            load_renderer().xo_team_reset(program)
            self.addCleanup(load_renderer().xo_team_reset, program)

    def team(self, *threads, ready=True):
        self.assertEqual(self.lib.xo_team_main(MAIN), 0)            # Not before the thread was given to it.
        self.assertEqual((self.lib.xo_team_claim(MAIN), self.lib.xo_team_main(MAIN)), (1, 1))
        for index, thread in enumerate(threads):
            self.assertEqual(self.lib.xo_team_add(thread), index)
            if ready: self.lib.xo_team_ready(index)

    def next(self, index):
        task = Task(1, 2)
        return self.lib.xo_team_next(index, ctypes.byref(task)), task.entry, task.stack

    def work(self, thread):
        out = (ctypes.c_uint32 * 2)(5, 6)
        return self.lib.xo_team_work(thread, out), out[0], out[1]

    def fault(self):
        code = ctypes.c_uint32(0)
        return self.lib.xo_team_fault(ctypes.byref(code)), code.value

    # ---- members
    def test_three_members_at_most_and_the_last_can_be_taken_off(self):
        lib = self.lib
        for thread in (0, 1, 6, 7, 0xffffffff): self.assertEqual(lib.xo_team_add(thread), 3)    # Never one of these.
        self.team(4, 3, 5)
        self.assertEqual(lib.xo_team_add(2), 3)
        self.assertEqual([lib.xo_team_claimed(t) for t in range(9)], [0, 0] + [self.PROGRAM + 1] * 4 + [0, 0, 0])
        self.assertEqual((lib.xo_team_size(), [lib.xo_team_thread(i) for i in range(4)]), (3, [4, 3, 5, 0]))
        lib.xo_team_remove()
        self.assertEqual((lib.xo_team_size(), lib.xo_team_thread(2)), (2, 0))
        self.assertEqual((lib.xo_team_claimed(5), lib.xo_team_claimed(3)), (0, self.PROGRAM + 1))
        self.assertEqual(lib.xo_team_add(3), 3)                     # Already one of them, then the same place again.
        self.assertEqual((lib.xo_team_add(5), lib.xo_team_thread(2)), (2, 5))
        lib.xo_team_remove()
        for _ in range(5): lib.xo_team_remove()
        self.assertEqual(lib.xo_team_size(), 0)

    def test_a_member_is_given_nothing_before_it_is_ready(self):
        self.team(4, 3, ready=False)
        self.assertEqual([self.lib.xo_team_is_ready(i) for i in range(3)], [0, 0, 0])
        self.assertEqual(self.lib.xo_team_start(1, 2, 3), 0)
        self.lib.xo_team_ready(1)
        self.assertEqual([self.lib.xo_team_is_ready(i) for i in range(3)], [0, 1, 0])
        self.assertEqual(self.lib.xo_team_start(1, 2, 3), 2)        # The second member's.
        self.lib.xo_team_ready(7)                                   # Out of the table: nothing.
        self.assertEqual(self.lib.xo_team_is_ready(7), 0)

    # ---- a task from start to end
    def test_a_task_goes_to_a_member_and_its_result_comes_back(self):
        lib = self.lib
        self.team(4, 3)
        self.assertEqual((self.next(0), self.work(4)), ((WAIT, 1, 2), (0, 5, 6)))
        self.assertEqual(lib.xo_team_start(0x30400100, 0x30400200, 0x30500000), 1)
        self.assertEqual((lib.xo_team_state(1), lib.xo_team_running()), (RUNNING, 4))
        self.assertEqual(lib.xo_team_collect(1), 0)                 # Not yet.
        self.assertEqual(self.next(0), (RUN, 0x30400100, 0x30820000))
        self.assertEqual(self.work(4), (1, 0x30400200, 0x30500000))
        self.assertEqual(self.work(3), (0, 5, 6))                   # Not another member's,
        self.assertEqual(self.work(MAIN), (0, 5, 6))                # nor the program's.
        self.assertEqual(self.next(1)[0], WAIT)
        lib.xo_team_end(0, 1234, 0)
        self.assertEqual((lib.xo_team_state(1), lib.xo_team_running(), self.next(0)[0]), (ENDED, 0, WAIT))
        self.assertEqual(self.work(4)[0], 0)
        self.assertEqual(lib.xo_team_collect(1), 1234)
        self.assertEqual((lib.xo_team_state(1), lib.xo_team_collect(1)), (NONE, 0))      # Only once.

    def test_a_member_is_free_again_only_once_its_result_was_collected(self):
        lib = self.lib
        self.team(4, 3, 5)
        self.assertEqual([lib.xo_team_start(8, i, i) for i in range(5)], [1, 2, 3, 0, 0])
        lib.xo_team_end(1, 11, 0)
        self.assertEqual(lib.xo_team_start(8, 9, 9), 0)             # Ended, not collected.
        self.assertEqual((lib.xo_team_collect(2), lib.xo_team_start(8, 20, 21)), (11, 2))
        self.assertEqual(self.work(3), (1, 20, 21))
        self.assertEqual([lib.xo_team_state(n) for n in (0, 1, 2, 3, 4, 0xffffffff)],
                         [NONE, RUNNING, RUNNING, RUNNING, NONE, NONE])
        self.assertEqual([lib.xo_team_collect(n) for n in (0, 4, 0xffffffff)], [0, 0, 0])

    def test_running_names_a_thread_until_the_last_task_ended(self):
        lib = self.lib
        self.team(4, 3, 5)
        for _ in range(3): lib.xo_team_start(8, 9, 10)
        self.assertEqual(lib.xo_team_running(), 4)
        lib.xo_team_end(0, 0, 0)
        self.assertEqual(lib.xo_team_running(), 3)
        lib.xo_team_end(2, 0, 0)
        self.assertEqual(lib.xo_team_running(), 3)
        lib.xo_team_end(1, 0, 0)
        self.assertEqual(lib.xo_team_running(), 0)

    def test_each_task_has_a_stack_of_its_own_with_nothing_below(self):
        self.team(4, 3, 5)
        for _ in range(3): self.lib.xo_team_start(8, 9, 10)
        tops = [self.next(i)[2] for i in range(3)]
        self.assertEqual(tops, [0x30820000, 0x30840000, 0x30860000])
        # 64 KiB each, 64 KiB of nothing before each, all between the program (which ends at 0x30800000)
        # and the memory lent (from 0x31000000).
        spans = [(top - 0x20000, top - 0x10000, top) for top in tops]
        self.assertEqual(spans[0][0], 0x30800000)
        for (_, _, end), (hole, start, _) in zip(spans, spans[1:]): self.assertEqual((hole, start - hole), (end, 0x10000))
        self.assertLessEqual(tops[-1], 0x31000000)

    # ---- the end
    def test_a_member_leaves_when_asked_after_the_task_it_was_given(self):
        lib = self.lib
        self.team(4, 3)
        lib.xo_team_start(8, 9, 10)
        lib.xo_team_leave(0)
        self.assertEqual([self.next(0)[0], self.next(1)[0]], [RUN, WAIT])
        lib.xo_team_end(0, 0, 0)
        self.assertEqual([self.next(0)[0], self.next(1)[0]], [LEAVE, WAIT])
        lib.xo_team_collect(1)
        self.assertEqual(lib.xo_team_start(8, 9, 10), 2)            # Never to one that was asked to go.
        lib.xo_team_leave(9)                                        # Out of the team: nothing.
        self.assertEqual(self.next(3)[0], LEAVE)                    # No such member: it has nothing to wait for.

    def test_a_fault_is_kept_even_once_the_result_was_collected(self):
        lib = self.lib
        self.team(4, 3, 5)
        for _ in range(3): lib.xo_team_start(8, 9, 10)
        lib.xo_team_end(0, 5, 0)
        self.assertEqual(self.fault(), (0, 0))
        lib.xo_team_end(1, FAULT, FAULT)
        self.assertEqual(self.fault(), (3, FAULT))
        lib.xo_team_collect(2)
        lib.xo_team_start(8, 9, 10)
        lib.xo_team_end(1, 7, 0)
        self.assertEqual(self.fault(), (3, FAULT))                  # Still there.
        lib.xo_team_end(2, INTERRUPTED, INTERRUPTED)
        self.assertEqual(self.fault(), (3, FAULT))
        lib.xo_team_reset()
        self.assertEqual((self.fault(), lib.xo_team_size(), lib.xo_team_running()), ((0, 0), 0, 0))

    # ---- what may be asked
    def test_a_task_may_only_learn_what_to_do_and_end(self):
        self.team(4, 3)
        for running in (False, True):
            if running: self.lib.xo_team_start(8, 9, 10)
            for thread in (0, 1, 3, 4, 5, 6, 7, 8, 0xffffffff):
                allowed = {n for n in range(200) if self.lib.xo_team_may(thread, n)}
                # A thread that is not of the program's: nothing at all.
                self.assertEqual(allowed, {requests()["EXIT"], requests()["TASK_WORK"]} if thread in (3, 4) else set(),
                                 (thread, running))

    def test_before_the_program_s_thread_is_known_nothing_is_served(self):
        self.assertEqual(self.lib.xo_team_claim(MAIN), 1)
        for thread in range(8):
            self.assertEqual({n for n in range(200) if self.lib.xo_team_may(thread, n)},
                             {requests()["EXIT"], requests()["TASK_WORK"]} if thread == MAIN else set())

    def test_while_a_task_runs_nothing_that_reads_the_program_s_memory_is_served(self):
        """A text or a name could change between the kernel's check and its
        use: that is how a program could have reached WIFI.SAV."""
        number = requests()
        self.team(4, 3)
        everything = set(range(200)) - {number["TASK_WORK"]}        # That one is for the tasks.
        meanwhile = {number[name] for name in ("EXIT", "TASKS", "TASK_START", "TASK_DONE", "TASK_WAIT",
                                               "PAD", "SLEEP", "UPTIME", "PLAYER_PAD", "MOUSE",   # V1.14.0: written only.
                                               # V1.23.0 (the user's "Oui, sans les noms"): data, never a name.
                                               "SOUND_PCM", "SOUND_WAITING", "GFX_BLIT", "GFX_PRESENT", "DOC_READ",
                                               "ORDERS", "G3D_DRAW", "G3D_SHOW",
                                               "FILM_SHOW",       # V1.25.0: numbers; the chip reads the picture.
                                               "DOC_READ_FAR",    # V1.40.0: as DOC_READ, data, never a name.
                                               "CLEAR", "LOCATE", "COLOR", "PUTS", "DEC", "HEX")}   # Shown only.
        def allowed(): return {n for n in range(200) if self.lib.xo_team_may(MAIN, n)}
        self.assertEqual(allowed(), everything)                     # kernel/user.c judges the rest.
        self.lib.xo_team_start(8, 9, 10)
        self.lib.xo_team_start(8, 9, 10)
        self.assertEqual(allowed(), meanwhile)
        self.lib.xo_team_end(0, 0, 0)
        self.assertEqual(allowed(), meanwhile)                      # One is still running.
        self.lib.xo_team_end(1, 0, 0)
        self.assertEqual(allowed(), everything)                     # Ended, collected or not.
        # Never while a task runs: a name or a text (read, then used: a task could change it between), the
        # pages (taken, given back), what the kernel keeps reading (a mesh), the document's name.
        for name in ("FILE_READ", "SAVE_WRITE", "SAVE_READ", "MEMORY_TAKE", "MEMORY_GIVE", "IMAGE_LOAD",
                     "GFX_TEXT", "G3D_MESH", "G3D_START", "G3D_END", "INFO", "DOC_NAME", "DOC_NEXT", "NET_OPEN",
                     "NET_SEND", "NET_RECEIVE", "GFX_START", "GFX_END", "NOTE"):
            self.assertNotIn(number[name], meanwhile, name)

    def test_the_numbers_of_the_requests_have_not_moved(self):
        number = requests()
        self.assertEqual((number["EXIT"], number["PAD"], number["G3D_END"], number["INFO"]), (0, 7, 28, 64))
        self.assertEqual([number[n] for n in ("TASKS", "TASK_START", "TASK_DONE", "TASK_WAIT", "TASK_WORK")],
                         [65, 66, 67, 68, 69])


class SecondProgramTeamTests(TeamTests):
    """All of the above, for the second program."""
    PROGRAM = 1


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class TwoProgramsTests(unittest.TestCase):
    def setUp(self):
        self.lib = load_renderer()
        self.programs = [OfProgram(self.lib, 0), OfProgram(self.lib, 1)]
        for program in self.programs:
            program.xo_team_reset()
            self.addCleanup(program.xo_team_reset)

    def owners(self): return [self.lib.xo_team_claimed(thread) for thread in range(8)]

    def test_two_programs_never_have_a_thread_of_the_same_core(self):
        """Every order of four wishes among: three programs (one that does
        not exist), eight threads, and each program's end."""
        wishes = [(program, thread) for program in (0, 1, 2) for thread in range(2, 6)] + [(0, 1), (1, 0), (1, 6), (0, 7)]
        wishes += [(0, None), (1, None)]
        for order in itertools.product(wishes, repeat=4):
            owners = [0] * 8
            for program, thread in order:
                if thread is None:
                    self.lib.xo_team_reset(program)
                    owners = [0 if owner == program + 1 else owner for owner in owners]
                    continue
                good = (program < 2 and 2 <= thread <= 5 and not owners[thread]
                        and owners[thread ^ 1] in (0, program + 1))
                if good: owners[thread] = program + 1
                if self.lib.xo_team_claim(program, thread) != good: self.fail((order, program, thread))
            if self.owners() != owners: self.fail((order, self.owners(), owners))
            for core in range(4):
                if len({owner for owner in owners[2 * core:2 * core + 2] if owner}) > 1: self.fail((order, owners))
            self.lib.xo_team_reset(0)
            self.lib.xo_team_reset(1)

    def test_a_member_on_the_other_program_s_core_is_refused(self):
        first, second = self.programs
        self.assertEqual((first.xo_team_claim(2), second.xo_team_claim(4)), (1, 1))
        for thread in (2, 3): self.assertEqual(second.xo_team_add(thread), 3)
        for thread in (4, 5): self.assertEqual(first.xo_team_add(thread), 3)
        self.assertEqual((first.xo_team_add(3), second.xo_team_add(5)), (0, 0))
        self.assertEqual(self.owners(), [0, 0, 1, 1, 2, 2, 0, 0])
        self.assertEqual((first.xo_team_main(4), second.xo_team_main(2)), (0, 0))       # Nor as its own thread.
        second.xo_team_reset()
        self.assertEqual(self.owners(), [0, 0, 1, 1, 0, 0, 0, 0])
        self.assertEqual((first.xo_team_add(4), second.xo_team_claim(5)), (1, 0))       # Now that core is the first's.

    def test_their_tasks_never_mix(self):
        first, second = self.programs
        for program, main, member in ((first, 2, 3), (second, 4, 5)):
            self.assertEqual((program.xo_team_claim(main), program.xo_team_main(main)), (1, 1))
            self.assertEqual(program.xo_team_add(member), 0)
            program.xo_team_ready(0)
        self.assertEqual(first.xo_team_start(0x30400100, 0x11, 0x12), 1)
        self.assertEqual((first.xo_team_running(), second.xo_team_running()), (3, 0))
        self.assertEqual((first.xo_team_state(1), second.xo_team_state(1)), (RUNNING, NONE))
        out, task = (ctypes.c_uint32 * 2)(), Task()
        self.assertEqual((second.xo_team_work(3, out), second.xo_team_next(0, ctypes.byref(task))), (0, WAIT))
        self.assertEqual((first.xo_team_work(3, out), list(out)), (1, [0x11, 0x12]))
        self.assertEqual(second.xo_team_start(0x30400200, 0x21, 0x22), 1)
        self.assertEqual((second.xo_team_work(5, out), list(out)), (1, [0x21, 0x22]))
        # A task of one stops nothing of what the other may ask; each thread asks for its own program only.
        number = requests()
        second.xo_team_end(0, 99, 0)
        # V1.23.0: console text is allowed while tasks run; a save is not.
        self.assertEqual((first.xo_team_may(2, number["SAVE_READ"]), second.xo_team_may(4, number["SAVE_READ"])), (0, 1))
        self.assertEqual((first.xo_team_may(2, number["PUTS"]), second.xo_team_may(4, number["PUTS"])), (1, 1))
        for program, thread in ((first, 4), (first, 5), (second, 2), (second, 3)):
            self.assertEqual([n for n in range(200) if program.xo_team_may(thread, n)], [])
        self.assertEqual((second.xo_team_collect(1), first.xo_team_collect(1)), (99, 0))
        # Nor does a fault, or the end, of one reach the other.
        code = ctypes.c_uint32(0)
        first.xo_team_end(0, FAULT, FAULT)
        self.assertEqual((second.xo_team_fault(ctypes.byref(code)), first.xo_team_fault(ctypes.byref(code))), (0, 3))
        second.xo_team_leave(0)
        self.assertEqual([p.xo_team_next(0, ctypes.byref(task)) for p in self.programs], [WAIT, LEAVE])
        first.xo_team_reset()
        self.assertEqual((second.xo_team_size(), second.xo_team_thread(0), first.xo_team_size()), (1, 5, 0))
        self.assertEqual((first.xo_team_may(2, number["EXIT"]), second.xo_team_may(4, number["PUTS"])), (0, 1))

    def test_a_program_that_does_not_exist_has_no_team(self):
        for number in (2, 3, 0x80000000, 0xfffffffe, 0xffffffff):
            none, task, out = OfProgram(self.lib, number), Task(1, 2), (ctypes.c_uint32 * 2)(5, 6)
            self.assertEqual((none.xo_team_claim(2), none.xo_team_main(2), none.xo_team_add(3)), (0, 0, 3))
            for function, given in ((none.xo_team_reset, ()), (none.xo_team_remove, ()), (none.xo_team_leave, (0,)),
                                    (none.xo_team_ready, (0,)), (none.xo_team_end, (0, 1, 2))): function(*given)
            self.assertEqual((none.xo_team_size(), none.xo_team_thread(0), none.xo_team_is_ready(0),
                              none.xo_team_running(), none.xo_team_start(1, 2, 3), none.xo_team_state(1),
                              none.xo_team_collect(1), none.xo_team_fault(ctypes.byref(ctypes.c_uint32())),
                              none.xo_team_work(2, out)), (0,) * 9)
            self.assertEqual(none.xo_team_next(0, ctypes.byref(task)), LEAVE)
            self.assertEqual([(t, n) for t in range(8) for n in range(80) if none.xo_team_may(t, n)], [])
        self.assertEqual(self.owners(), [0] * 8)


class FormTests(unittest.TestCase):
    """Code that only runs on the console: its form, nothing more."""

    @classmethod
    def setUpClass(cls):
        cls.main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")

    def between(self, begin, end):
        start = self.main.index(begin)
        return self.main[start:self.main.index(end, start)]

    def order(self, text, *parts):
        places = [text.index(part) for part in parts]
        self.assertEqual(places, sorted(places), parts)

    def test_who_asks_is_judged_before_anything_else(self):
        service = self.between("u32 xo_user_service(u32 *request) {", "static void user_ready(")
        self.order(service, "thread = xo_cpu_thread(), program = program_of(thread);",
                   "if (!xo_team_may(program, thread, request[0])) return 0;",
                   "switch (request[0]) {")
        wait = service[service.index("case XO_REQUEST_TASK_WAIT:"):service.index("case XO_REQUEST_TASK_WORK:")]
        self.assertEqual(wait.count("if (programs[program].stop) xo_user_exit(0xffffffffu);"), 2)        # In the wait, and after it.
        self.order(wait, "while (xo_team_state(", "return xo_team_collect(program, request[1]);")
        work = service[service.index("case XO_REQUEST_TASK_WORK:"):service.index("case XO_REQUEST_MEMORY_TAKE:")]
        self.order(work, "xo_user_memory(program, request[1], 8, 4)", "xo_team_work(program, thread,")

    def test_the_members_are_ready_before_the_program_s_thread_starts(self):
        start = self.between("static u32 user_start(", "static void user_end(")
        self.order(start, "programs[program].running) return 0;", "xo_team_reset(program);", "if (!irq_active) return 0;",
                   "programs[program].stop = 0;", "xo_user_reset(program);", "!xo_team_claim(program, thread)) continue;",
                   "if (!team_open(program, thread, tasks) || !xo_team_main(program, thread)) return 0;", "user_job")
        end = self.between("static void user_end(", "static u32 program_job(")
        self.order(end, "programs[program].running = 0;", "if (!programs_open()) {", "vector_install(0xc00u, xo_vector_stub);",
                   "xo_user_reset(program);", "xo_team_reset(program);")
        opened = self.between("static u32 team_open(", "static u32 team_close(")
        self.order(opened, "xo_heap_take_above(tasks * XO_TASK_STACK_BYTES, XO_OWNER_OF(program), XO_LEND_BASE)",
                   "xo_spread_fill((volatile u32 *)stacks", "xo_vm_user_map(program, XO_TASK_STACK(index)",
                   "if (xo_team_add(program, thread) != index) continue;", "xo_smp_run_on(thread, user_member",
                   "!xo_team_is_ready(program, index); ++ms", "if (!xo_team_is_ready(program, index)) return 0;")      # One at a time.
        self.assertIn("{(own & ~1u) ^ 6u, own ^ 1u, (own | 1u) ^ 6u}", opened)
        for own in (2, 3, 4, 5):                                    # The other core first; never thread 0 or 1.
            chosen = [(own & ~1) ^ 6, own ^ 1, (own | 1) ^ 6]
            self.assertEqual(sorted([own, *chosen]), [2, 3, 4, 5])
            self.assertNotEqual(chosen[0] // 2, own // 2)

    def test_nothing_is_put_back_before_every_task_has_stopped(self):
        job = self.between("static u32 user_job(", "static u32 team_open(")
        self.order(job, "user_ready(thread, program);", "xo_user_call(", "programs[program].stop = 1;",
                   "xo_team_running(program) && timebase_low()", "if (!xo_team_running(program)) user_unready(thread);")
        self.assertEqual(job.count("user_unready("), 1)
        close = self.between("static u32 team_close(u32 program) {", "static u32 user_start(")
        self.order(close, "programs[program].stop = 1;", "while ((thread = xo_team_running(program)) != 0", "if (thread) return thread;",
                   "for (u32 index = xo_team_size(program); index--;) {", "xo_team_leave(program, index);",
                   "if (!xo_smp_wait(thread, &unused, 2000)) return thread;")
        self.assertEqual(self.main.count("xo_vm_restore();"), 1)    # Only in user_unready.
        member = self.between("static u32 user_member(", "static u32 user_job(")
        self.assertEqual(member.count("user_unready(thread);"), 1)
        self.order(member, "!= XO_TEAM_LEAVE) {", "xo_team_end(program, index, result, fault);\n        user_stage[thread] = USER_READY;\n    }\n"
                   "    user_unready(thread);")

    def test_each_task_starts_with_nothing_remembered_and_a_timer(self):
        member = self.between("static u32 user_member(", "static u32 user_job(")
        self.order(member, "user_ready(thread, program);", "xo_team_ready(program, index);", "xo_vm_drop();",
                   "xo_cpu_dec_set(XO_IRQ_PERIOD);",
                   "programs[program].stop ? 0xffffffffu : xo_user_call(task.entry, task.stack, vector)",
                   "if (fault) programs[program].stop = 1;", "xo_team_end(program, index, result, fault);")
        self.assertIn("result == XO_USER_FAULT || result == XO_USER_INTERRUPTED ? result : 0", member)

    def test_memory_is_kept_as_long_as_a_thread_may_use_it(self):
        ended = self.between("static void program_ended(u32 program, u32 result) {", "static void front(")
        came = self.between("static void lost_came_back(void) {", "static void run_program(")
        run = self.between("static void run_program(struct xo_fat *fs, const struct xo_fat_entry *file, u32 source, u32 directory, u32 media) {", "static struct {")
        self.order(came, "xo_smp_busy() >> opened[program].lost & 1u", "opened[program].lost = programs[program].running ? team_close(program) : 0;",
                   "if (opened[program].lost) continue;", "if (programs[program].running) user_end(program);",
                   "xo_heap_give_all(XO_OWNER_OF(program));", "opened[program].state = OPEN_NONE;")
        self.order(ended, "if (opened[program].lost) {", "opened[program].state = OPEN_LOST;",
                   "    } else {\n        xo_heap_give_all(XO_OWNER_OF(program));", "opened[program].state = OPEN_NONE;")
        self.assertEqual(ended.count("xo_heap_give_all("), 1)
        self.assertLess(run.index("lost_came_back();"), run.index("xo_spread_fill("))
        # Nowhere else: until M65, showing a picture gave back what a program that was given up may still use.
        self.assertEqual(self.main.count("xo_heap_give_all(XO_OWNER_OF("), 2)
        self.assertEqual(self.main.count("xo_heap_give_all("), 2)       # V1.35.0: the distributor's trial gone.
        self.assertNotRegex(self.main, r"xo_heap_(take|give_all|owner)\([^;]*XO_OWNER_(PROGRAM|SECOND)")
        self.order(ended, "u32 thread = team_close(program), code = 0;", "opened[program].lost = thread;",
                   "thread = xo_team_fault(program, &code);", "at_fault = thread;", "user_end(program);")
        self.order(run, "opened[program].lost = team_close(program);", "if (!opened[program].lost) user_end(program);",
                   "program_ended(program, result);")
        front = self.between("static void front(u32 program, u32 stop) {", "static u32 waiting_program(")
        self.order(front, "u32 result = attend_program(program, opened[program].helper, &leave);",
                   "if (result == 0xfffffffeu) opened[program].lost = loop.app_lost;", "program_ended(program, result);")
        self.assertIn("const u32 *fault = xo_user_frames[at_fault];", ended)

    def test_memory_goes_back_to_the_program_that_asked_and_no_other(self):
        take = self.between("static void *api_memory_take(", "static void api_memory_give(")
        give = self.between("static void api_memory_give(", "}")
        self.assertIn("xo_heap_take_above(bytes, XO_OWNER_OF(serving), XO_LEND_BASE)", take)       # M126: above the lent part.
        self.assertIn("if (xo_heap_owner(base) == XO_OWNER_OF(serving)) xo_heap_give(base);", give)
        # The one that waits is served for itself, and the one before is named again after (serve_behind).
        self.assertEqual(sorted(re.findall(r"\bserving = ([^;]*);", self.main)), ["program"] * 4 + ["was"])
        behind = self.between("static void serve_aside(u32 program) {", "\n}\n")     # V1.17.0: serve_behind's.
        self.order(behind, "u32 was = serving;", "serving = program;", "u32 result = serve(call, values);", "serving = was;",
                   "xo_smp_answer(program, result);")
        # Nothing of that name inside a function: it would hide this one (as happened while M66 was written).
        # A copy of it on the right of "=" is no such name (serve_behind).
        hiding = r"^(.*\bu32 [^;(=]*\bserving\b.*)$"
        self.assertEqual(re.findall(hiding, self.main, re.M), ["static u32 serving;"])
        self.assertEqual(re.findall(hiding, "    u32 serving = 0;\n    u32 was = serving;", re.M), ["    u32 serving = 0;"])
        attend = self.between("static u32 attend_program(", "static u32 all_rights_accepted(")
        # V1.23.2: showing the image is answered before it is done, once; everything else after, as before.
        self.order(attend, "xo_smp_asked(program, &call, values)", "serving = program;",
                   "u32 early = call == CALL_GFX_PRESENT;", "if (early) xo_smp_answer(program, 0);",
                   "u32 answer = serve(call, values);", "if (!early) xo_smp_answer(program, answer);")
        self.assertEqual(attend.count("xo_smp_answer("), 3)       # V1.25.0: and a film's picture, taken.

    def test_the_vectors_stay_while_a_program_may_need_them(self):
        # V1.35.0 (the Workshop gone): only once at power-on (row 4, M70): nothing with a program open, step 2
        # only after step 1 went well.
        self.assertEqual(len(re.findall(r"\bvm_(?:switch|trial)\(\);", self.main)), 2)
        boot = self.between("static void vm_boot(void) {", "\n}\n")
        self.order(boot, "vm_boot_done = 1;", "if (programs_open() || sleep_level == 2u || vm_running) {", "return;",
                   "vm_trial();", "if (vm_good()) vm_switch();")
        self.assertEqual(self.main.count("vm_boot();"), 1)
        loop = self.main[self.main.index("    u32 guide_before = 1;\n    for (;;) {"):]
        loop = loop[:loop.index("vm_boot();")]
        self.assertIn("if (!vm_boot_done && irq_tried && loop.fast_auto_done && (loop.wifi_auto_done || boot_screen_on) && !action\n"   # V1.56.0.
                      "            && xo_menu_screen() == XO_MENU_MAIN && (loop.uptime_ms >= 8000u || boot_screen_on)) {", loop)

    def test_a_program_with_all_rights_is_given_no_task(self):
        for table in ("static struct xo_api api = {", "static struct xo_api remote_api = {"):
            self.assertIn("0, no_task_start, no_task, no_task, ", self.between(table, "};"))


if __name__ == "__main__":
    unittest.main()

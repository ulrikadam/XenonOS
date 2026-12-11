"""V1.45.0 (the user's "Oui, lot 2", 10 December 2026): the console says what happens to it.

1. The main loop is watched (kernel/watch.c): thread 1 looks at its count of turns; still the same after a
   second, thread 0's timer is asked where the loop stands (the instruction, where it would go back to, the
   callers found in the stack); the loop tells the journal when it turns again; after 30 s without a turn the
   guard is told to write it on the screen. Here: the module alone, its clock and the stack given by the test.
2. A fault of the kernel on a helper thread is kept for the main loop to tell, and the thread counts as lost.
3. The fast USB controller: transfers that met a transmission error are counted; a plug the controller
   switched off with its device still there is told, on the fast controller and on the ordinary ones.

What the real controller writes in a token after a transmission error is read in the EHCI specification, and
what kernel/main.c does around the module (the guard on thread 1, the timer's interrupt, the screen) cannot
run on a PC: its text is checked, nothing more. Nothing here was observed on a console.
"""
import ctypes
import os
import struct
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig  # noqa: E402

import test_v1430 as reception

HOST = ROOT / "build/host-tests"
NL = chr(10)
U32 = ctypes.c_uint32
PER_MS = 49875                                  # XO_TIMEBASE_HZ / 1000.
SAY_MS, SHOW_MS, TRACE = 1000, 30000, 8
NOTHING, SHOW = 0, 1
BOTTOM, BYTES = 0x00310000, 0x1000


class Report(ctypes.Structure):                 # include/watch.h
    _fields_ = [("ms", U32), ("sampled", U32), ("user", U32), ("depth", U32), ("trace", U32 * TRACE), ("shown", U32),
                ("missed", U32)]


class Frame(ctypes.Structure):                  # include/screen.h
    _fields_ = [(n, U32) for n in ("vector", "pir", "srr0_high", "srr0", "srr1_high", "srr1", "dar_high", "dar",
                                   "dsisr", "lr", "ctr", "r1", "r3", "r4", "r0", "nesting", "last_vector")]


_watch = []


def watch_library():
    if _watch:
        return _watch[0]
    HOST.mkdir(parents=True, exist_ok=True)
    obj, dll = HOST / "v1450-watch.obj", HOST / ("v1450-watch-%d.dll" % os.getpid())
    result = subprocess.run([find_zig(), "clang", "--target=x86_64-pc-windows-msvc", "-ffreestanding", "-fno-builtin",
                             "-fno-stack-protector", "-nostdinc", "-std=c11", "-Os", "-Wall", "-Wextra", "-Wshadow",
                             "-Werror", "-I", str(ROOT / "include"), "-c", str(ROOT / "kernel/watch.c"), "-o",
                             str(obj)], capture_output=True, text=True)
    assert not result.returncode, result.stderr[-3000:]
    exports = ("xo_watch_reset", "xo_watch_hold", "xo_watch_guard", "xo_watch_sample", "xo_watch_take",
               "xo_watch_now", "xo_watch_fault", "xo_watch_fault_take")
    result = subprocess.run([find_zig(), "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64",
                             "/out:" + str(dll), *("/export:" + e for e in exports), str(obj)],
                            capture_output=True, text=True)
    assert not result.returncode, result.stdout[-3000:] + result.stderr[-3000:]
    lib = ctypes.CDLL(str(dll))
    lib.xo_watch_reset.restype = lib.xo_watch_hold.restype = lib.xo_watch_now.restype = None
    lib.xo_watch_sample.restype = lib.xo_watch_fault.restype = None
    lib.xo_watch_reset.argtypes = lib.xo_watch_hold.argtypes = [U32]
    lib.xo_watch_guard.restype = lib.xo_watch_take.restype = lib.xo_watch_fault_take.restype = U32
    lib.xo_watch_guard.argtypes = [U32, U32]
    lib.xo_watch_sample.argtypes = [U32, U32, U32, U32, ctypes.c_char_p, U32, U32]
    lib.xo_watch_take.argtypes = lib.xo_watch_now.argtypes = [ctypes.POINTER(Report)]
    lib.xo_watch_fault.argtypes = [ctypes.POINTER(Frame)]
    lib.xo_watch_fault_take.argtypes = [ctypes.POINTER(Frame), ctypes.POINTER(U32)]
    _watch.append(lib)
    return lib


def stack_of(frames, fill=0xa5):
    """The bytes of a stack from BOTTOM: `frames` are (a frame's address, the address of its caller's frame,
    where its function goes back to), as the 32-bit PowerPC convention writes them: a frame begins with its
    caller's, whose second word holds the return."""
    memory = bytearray([fill]) * BYTES
    for frame, caller, back in frames:
        memory[frame - BOTTOM:frame - BOTTOM + 4] = struct.pack(">I", caller)
        if BOTTOM <= caller <= BOTTOM + BYTES - 8:
            memory[caller - BOTTOM + 4:caller - BOTTOM + 8] = struct.pack(">I", back)
    return bytes(memory)


CHAIN = [(BOTTOM + 0x100, BOTTOM + 0x140, 0x00123500), (BOTTOM + 0x140, BOTTOM + 0x200, 0x00124000),
         (BOTTOM + 0x200, BOTTOM + 0x260, 0x00125000), (BOTTOM + 0x260, 0, 0)]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class WatchTests(unittest.TestCase):
    def setUp(self):
        self.lib = watch_library()
        self.ticks, self.turns, self.shows = 0xfffe0000, 7, 0     # The clock wraps during every test.
        self.lib.xo_watch_reset(PER_MS)
        while self.lib.xo_watch_take(ctypes.byref(Report())): pass
        self.lib.xo_watch_reset(PER_MS)
        self.run_ms(1)

    def run_ms(self, ms, turning=True, sample=None, timer_every=10):
        """`ms` milliseconds: the guard looks once in each; the main loop turns or not; thread 0's timer comes
        every `timer_every` of them when `sample` (the arguments of xo_watch_sample) is given."""
        for i in range(ms):
            self.ticks = (self.ticks + PER_MS) & 0xffffffff
            if turning: self.turns += 1
            self.shows += self.lib.xo_watch_guard(self.turns, self.ticks) == SHOW
            if sample is not None and i % timer_every == timer_every - 1: self.lib.xo_watch_sample(*sample)

    def sample(self, at=0x00123400, back=0x00123500, pointer=BOTTOM + 0x100, user=0, frames=CHAIN, memory=None):
        return (at, back, pointer, user, memory if memory is not None else stack_of(frames), BOTTOM, BOTTOM + BYTES)

    def taken(self):
        r = Report()
        return r if self.lib.xo_watch_take(ctypes.byref(r)) else None

    def test_a_loop_that_turns_is_told_nothing(self):
        self.run_ms(5000, sample=self.sample())
        self.assertIsNone(self.taken())
        self.assertEqual(self.shows, 0)
        self.run_ms(900, turning=False, sample=self.sample())       # Under a second: not a stall.
        self.run_ms(5)
        self.assertIsNone(self.taken())

    def test_a_stall_is_told_when_the_loop_turns_again(self):
        self.run_ms(1500, turning=False, sample=self.sample())
        self.assertIsNone(self.taken())                             # Not while it lasts: the loop tells it itself.
        self.run_ms(1)
        r = self.taken()
        self.assertEqual((r.ms, r.sampled, r.user, r.shown, r.missed), (1501, 1, 0, 0, 0))
        # The instruction, where it would go back to (not twice: the stack says the same), its two callers.
        self.assertEqual(list(r.trace)[:r.depth], [0x00123400, 0x00123500, 0x00124000, 0x00125000])
        self.assertEqual(list(r.trace)[r.depth:], [0] * (TRACE - r.depth))
        self.assertIsNone(self.taken())                             # Once.
        self.assertEqual(self.shows, 0)

    def test_the_timer_is_asked_only_once_a_stall_is_a_second_old(self):
        answers = self.sample(at=0x00111111)
        self.run_ms(999, turning=False, sample=answers, timer_every=1)
        self.run_ms(1, turning=False)                               # The second is up: asked now.
        self.lib.xo_watch_sample(*self.sample(at=0x00222222))
        self.lib.xo_watch_sample(*self.sample(at=0x00333333))       # Answered already: not read again.
        self.run_ms(1)
        r = self.taken()
        self.assertEqual(r.trace[0], 0x00222222)

    def test_no_timer_no_place(self):
        self.run_ms(2000, turning=False)                            # Interrupts masked, or the timer off.
        self.run_ms(1)
        r = self.taken()
        self.assertEqual((r.ms, r.sampled, r.depth, list(r.trace)), (2001, 0, 0, [0] * TRACE))

    def test_an_old_answer_is_not_taken_for_a_new_stall(self):
        self.run_ms(1500, turning=False, sample=self.sample(at=0x00aaaaaa))
        self.run_ms(1)
        self.assertEqual(self.taken().trace[0], 0x00aaaaaa)
        self.run_ms(1500, turning=False)                            # A second stall, the timer silent this time.
        self.run_ms(1)
        self.assertEqual(self.taken().sampled, 0)

    def test_a_program_s_own_code_gives_its_instruction_only(self):
        self.run_ms(1200, turning=False, sample=self.sample(at=0x80001234, user=0x4000))
        self.run_ms(1)
        r = self.taken()
        self.assertEqual((r.user, r.depth, r.trace[0]), (1, 1, 0x80001234))

    def test_the_stack_is_never_read_outside_itself(self):
        top = BOTTOM + BYTES
        for pointer, frames in (
                (BOTTOM + 0x102, CHAIN),                            # Not on a word.
                (BOTTOM - 0x100, CHAIN),                            # Under the stack: another one.
                (top - 4, CHAIN),                                   # No room for a frame.
                (0xfffffffc, CHAIN),
                (BOTTOM + 0x100, [(BOTTOM + 0x100, BOTTOM + 0x80, 0x00666666)]),       # A caller below: not one.
                (BOTTOM + 0x100, [(BOTTOM + 0x100, BOTTOM + 0x100, 0x00666666)]),      # Itself: a loop.
                (BOTTOM + 0x100, [(BOTTOM + 0x100, BOTTOM + 0x142, 0x00666666)]),      # Not on a word.
                (BOTTOM + 0x100, [(BOTTOM + 0x100, top - 4, 0x00666666)]),             # Its return past the end.
                (BOTTOM + 0x100, [(BOTTOM + 0x100, top + 0x100, 0x00666666)])):
            with self.subTest(pointer=hex(pointer), frames=frames):
                self.setUp()
                self.run_ms(1100, turning=False, sample=self.sample(pointer=pointer, frames=frames))
                self.run_ms(1)
                r = self.taken()
                self.assertEqual(list(r.trace)[:r.depth], [0x00123400, 0x00123500])
        self.setUp()                                                # No stack given at all.
        self.run_ms(1100, turning=False, sample=(0x00123400, 0x00123500, BOTTOM + 0x100, 0, None, BOTTOM, top))
        self.run_ms(1)
        self.assertEqual(self.taken().depth, 2)
        self.setUp()                                                # Bounds the wrong way round.
        self.run_ms(1100, turning=False, sample=(0x00123400, 0x00123500, BOTTOM + 0x100, 0, stack_of(CHAIN), top, BOTTOM))
        self.run_ms(1)
        self.assertEqual(self.taken().depth, 2)

    def test_eight_addresses_at_most(self):
        frames = [(BOTTOM + 0x40 * i, BOTTOM + 0x40 * (i + 1), 0x00200000 + i) for i in range(1, 30)]
        self.run_ms(1100, turning=False, sample=self.sample(pointer=BOTTOM + 0x40, frames=frames))
        self.run_ms(1)
        r = self.taken()
        self.assertEqual(r.depth, TRACE)
        self.assertEqual(list(r.trace), [0x00123400, 0x00123500] + [0x00200001 + i for i in range(6)])

    def test_thirty_seconds_are_told_on_the_screen_once(self):
        self.run_ms(SHOW_MS - 1, turning=False, sample=self.sample())
        self.assertEqual(self.shows, 0)
        now = Report()
        self.lib.xo_watch_now(ctypes.byref(now))                    # What the guard would write.
        self.assertEqual((now.ms, now.sampled, now.depth, now.trace[0]), (SHOW_MS - 1, 1, 4, 0x00123400))
        self.run_ms(1, turning=False)
        self.assertEqual(self.shows, 1)
        self.run_ms(20000, turning=False)
        self.assertEqual(self.shows, 1)                             # Once a stall.
        self.run_ms(1)
        r = self.taken()
        self.assertEqual((r.ms, r.shown, r.sampled), (SHOW_MS + 20001, 1, 1))
        self.run_ms(SHOW_MS + 5, turning=False)                     # The next one has its own.
        self.assertEqual(self.shows, 2)

    def test_a_stall_that_ends_before_the_last_one_was_read_is_counted(self):
        self.run_ms(1500, turning=False, sample=self.sample(at=0x00aaaaaa))
        self.run_ms(1)                                              # Ended; the loop has not read it yet
        self.run_ms(1300, turning=False, sample=self.sample(at=0x00bbbbbb))
        self.run_ms(1)                                              # when a second one ends: not written over it.
        r = self.taken()
        self.assertEqual((r.ms, r.trace[0], r.missed), (1501, 0x00aaaaaa, 0))
        self.assertIsNone(self.taken())
        self.run_ms(1100, turning=False, sample=self.sample(at=0x00cccccc))
        self.run_ms(1)
        r = self.taken()
        self.assertEqual((r.trace[0], r.missed), (0x00cccccc, 1))   # Said with the next one.

    def test_not_watched_while_held(self):
        self.lib.xo_watch_hold(1)                                   # A program on the kernel's own thread.
        self.run_ms(40000, turning=False, sample=self.sample())
        self.lib.xo_watch_hold(0)
        self.run_ms(900, turning=False)                             # Counted from the release only.
        self.run_ms(1)
        self.assertIsNone(self.taken())
        self.assertEqual(self.shows, 0)
        self.run_ms(1200, turning=False, sample=self.sample())
        self.run_ms(1)
        self.assertEqual(self.taken().ms, 1201)

    def test_a_guard_that_was_busy_blames_nobody(self):
        """Thread 1 had a job for three seconds and did not look: the loop turned meanwhile."""
        self.ticks = (self.ticks + 3000 * PER_MS) & 0xffffffff
        self.turns += 500
        self.run_ms(50)
        self.assertIsNone(self.taken())
        self.assertEqual(self.shows, 0)

    def test_nothing_before_it_is_started(self):
        self.lib.xo_watch_reset(0)
        self.run_ms(40000, turning=False)
        self.assertEqual(self.shows, 0)
        self.assertIsNone(self.taken())


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class FaultTests(unittest.TestCase):
    def setUp(self):
        self.lib = watch_library()
        while self.take()[0]: pass

    def fault(self, thread, vector=0x300, at=0x00150000):
        f = Frame(vector=vector, pir=thread, srr0=at, srr1=0x9030, dar=0x10, dsisr=0x40000000, lr=at + 0x40,
                  r1=0x00320000, nesting=1, last_vector=vector)
        self.lib.xo_watch_fault(ctypes.byref(f))

    def take(self):
        f, more = Frame(), U32(99)
        got = self.lib.xo_watch_fault_take(ctypes.byref(f), ctypes.byref(more))
        return got, f, more.value

    def test_kept_for_the_main_loop(self):
        self.assertEqual(self.take()[0], 0)
        self.fault(3)
        got, f, more = self.take()
        self.assertEqual((got, more), (1, 0))
        self.assertEqual((f.vector, f.pir, f.srr0, f.lr, f.dar, f.dsisr, f.r1), (0x300, 3, 0x00150000, 0x00150040,
                                                                               0x10, 0x40000000, 0x00320000))
        self.assertEqual(self.take()[0], 0)                         # Once.

    def test_the_first_one_stays_when_another_comes_before_it_is_told(self):
        self.fault(3, at=0x00150000)
        self.fault(4, vector=0x700, at=0x00160000)
        got, f, more = self.take()
        self.assertEqual((got, f.pir, f.srr0, more), (1, 3, 0x00150000, 1))
        self.assertEqual(self.take()[0], 0)
        self.fault(5, at=0x00170000)                                # Told: the next one has its own report.
        got, f, more = self.take()
        self.assertEqual((got, f.pir, f.srr0, more), (1, 5, 0x00170000, 0))

    def test_nothing_given_nothing_done(self):
        self.lib.xo_watch_fault(None)
        self.assertEqual(self.take()[0], 0)
        self.fault(2)
        self.assertEqual(self.lib.xo_watch_fault_take(None, None), 0)
        self.assertEqual(self.take()[0], 1)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class UsbTests(reception.Bench):
    def written(self):
        return [line.strip() for line in self.lines()]

    def test_a_transmission_error_is_counted_and_changes_nothing(self):
        module = self.online()
        self.serve(10)
        before = self.lib.xo_ehci_flawed()
        self.fast().flaky = 3                                       # Three transfers end well, after an error.
        for index in range(6):
            self.ping(module, index)
        for _ in range(40):
            self.turn()
        self.assertEqual(self.fast().flaky, 0)
        self.assertEqual(self.lib.xo_ehci_flawed() - before, 3)
        self.assertEqual([r[42:] for r in module.ping_replies], [bytes([i]) * 24 for i in range(6)])
        self.assertEqual(self.counters()[2], 0)                     # Not one send failed.
        for _ in range(20):
            self.turn()
        self.assertEqual(self.lib.xo_ehci_flawed() - before, 3)     # None since.

    def test_the_key_s_transfers_count_too(self):
        self.online()
        before = self.lib.xo_ehci_flawed()
        self.fast().flaky = 1
        self.assertIsNotNone(self.file(b"A.TXT"))
        self.assertEqual(self.lib.xo_ehci_flawed() - before, 1)

    def ours(self):
        """The fast controller's plugs that hold a device of ours: connected, ours, enabled."""
        return [i for i, status in enumerate(self.fast().portsc) if status & 0x2005 == 0x0005]

    def test_a_plug_cut_by_the_fast_controller_is_told_once(self):
        """V1.46.0 also puts it right (tests/test_v1460.py): here, only that it is told, once, and how."""
        self.online()
        plugs = self.ours()
        self.assertEqual(len(plugs), 2)                             # The key and the module.
        self.assertEqual([self.lib.xo_ehci_cut(p) for p in range(4)], [0, 0, 0, 0])
        told = {}
        for plug in plugs:
            self.lib.xo_console_home()
            self.lib.xo_console_clear_below()
            self.fast().portsc[plug] &= ~4                          # Still connected, still ours: not enabled.
            self.assertEqual(self.lib.xo_ehci_cut(plug), 1)
            self.lib.xo_usb_poll()
            self.lib.xo_usb_poll()
            lines = [line for line in self.written() if line.startswith("USB RAPIDE : PRISE") and "COUPEE" in line]
            self.assertEqual(len(lines), 1, lines)
            self.assertTrue(lines[0].startswith("USB RAPIDE : PRISE %d COUPEE, " % plug), lines)
            self.assertLessEqual(len(lines[0]), 64)                 # One line of the text screen.
            told[plug] = lines[0].split(", ")[1]
        self.assertEqual(sorted(told.values()), ["CLE TOUJOURS BRANCHE", "MODULE WIFI TOUJOURS BRANCHE"])

    def test_a_plug_that_is_empty_or_given_back_is_not_cut(self):
        self.online()
        fast = self.fast()
        empty = next(i for i, status in enumerate(fast.portsc) if not status & 1)
        self.assertEqual(self.lib.xo_ehci_cut(empty), 0)
        self.assertEqual(self.lib.xo_ehci_cut(99), 0)
        plug = self.ours()[0]
        saved = fast.portsc[plug]
        fast.portsc[plug] = (saved & ~4) | 0x100                    # In reset: not enabled for a moment.
        self.assertEqual(self.lib.xo_ehci_cut(plug), 0)
        fast.portsc[plug] = (saved & ~4) | 0x2000                   # The ordinary controller's.
        self.assertEqual(self.lib.xo_ehci_cut(plug), 0)
        fast.portsc[plug] = saved

    def test_a_plug_cut_by_an_ordinary_controller_is_told(self):
        self.online()
        receiver = 3                                                # The wireless receiver, at ordinary speed.
        self.assertEqual(self.hub.port[receiver] & 3, 3)
        self.lib.xo_console_home()
        self.lib.xo_console_clear_below()
        self.lib.xo_usb_poll()
        self.assertEqual([line for line in self.written() if "COUPEE" in line], [])
        self.hub.port[receiver] = (self.hub.port[receiver] & ~2) | 0x20000     # Switched off, and it says so.
        self.lib.xo_usb_poll()
        self.assertEqual([line for line in self.written() if "COUPEE" in line],
                         ["USB : PRISE 3 DU CONTROLEUR 1 COUPEE, APPAREIL TOUJOURS BRANCHE"])
        self.lib.xo_console_home()
        self.lib.xo_console_clear_below()
        self.lib.xo_usb_poll()
        self.assertEqual([line for line in self.written() if "COUPEE" in line], [])   # Its change was taken: once.

    def test_a_thread_whose_kernel_code_faulted_is_lost(self):
        lib = self.lib
        lib.xo_smp_test_awake()
        self.addCleanup(lib.xo_smp_test_awake)
        for thread in range(1, 6): lib.xo_smp_arrive(thread)
        self.assertEqual(lib.xo_smp_lost(), 0)
        lib.xo_smp_gone(3)
        lib.xo_smp_gone(0)                                          # Never thread 0, never one that is not there.
        lib.xo_smp_gone(6)
        self.assertEqual(lib.xo_smp_lost(), 1 << 3)
        self.assertEqual(lib.xo_smp_post(3, 10), 0)                 # It takes no job any more,
        self.assertEqual(lib.xo_smp_busy() & (1 << 3), 1 << 3)      # and nobody waits for it to be free.
        self.assertEqual(lib.xo_smp_post(4, 10), 1)                 # The others go on.
        lib.xo_smp_step(4)


class FormTests(unittest.TestCase):
    main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")

    def body(self, head, text=None):
        text = self.main if text is None else text
        cut = text[text.index(head):]
        return cut[:cut.index(NL + "}" + NL)]

    def test_the_guard_is_thread_one_s_and_starts_with_the_main_loop(self):
        guard = self.body("static void watch_guard(void) {")
        self.assertIn("xo_watch_guard(xenonos_mailbox.heartbeat, timebase_low()) == XO_WATCH_SHOW", guard)
        self.assertIn("    if (xenonos_mailbox.stage == 0xeeu) return;", guard)     # Never over a fault's report.
        start = self.main.index("    xo_watch_reset(XO_TIMEBASE_HZ / 1000u);")
        after = self.main[start:start + 400]
        self.assertIn("    xo_smp_guard_set(watch_guard);" + NL + "    u32 guide_before = 1;" + NL + "    for (;;) {"
                      + NL + "        step();", after)
        self.assertEqual(self.main.count("xo_smp_guard_set("), 1)
        step = self.body("static void step(void) {")
        self.assertIn("    xenonos_mailbox.heartbeat++;", step)     # The count the guard looks at,
        self.assertIn("    watch_tell();", step)                    # and what it left, told every turn.

    def test_the_timer_answers_for_thread_zero_only_and_reads_memory_only(self):
        interrupt = self.body("void xo_interrupt(u32 vector, u32 *frame) {")
        self.assertIn("""        if (thread == 0)
            xo_watch_sample(frame[IRQ_FRAME_SRR0_LOW], frame[IRQ_FRAME_LR_LOW], frame[IRQ_FRAME_R1_LOW],
                            frame[IRQ_FRAME_SRR1_LOW] & 0x4000u, (const u8 *)__stack_bottom, (u32)__stack_bottom,
                            (u32)__stack_top);""", interrupt)
        self.assertIn("#define IRQ_FRAME_R1_LOW 3u", self.main)     # arch/powerpc/cpu.S: r1 at 8, LR at 256.
        self.assertIn("#define IRQ_FRAME_LR_LOW 65u", self.main)
        cpu = (ROOT / "arch/powerpc/cpu.S").read_text(encoding="utf-8")
        self.assertIn("    std 1, 8(4)", cpu)
        self.assertIn("    mflr 0" + NL + "    std 0, 256(4)", cpu)
        watch = (ROOT / "kernel/watch.c").read_text(encoding="utf-8")
        self.assertNotIn("xo_mmio", watch)                          # No register: memory and its own words.
        self.assertNotIn("#include \"usb", watch)

    def test_a_program_on_the_kernel_s_thread_is_not_a_stall(self):
        self.assertIn("""        xo_watch_hold(1);                       /* V1.45.0: the loop does not turn while it runs here: not a stall. */
        result = xo_app_call(entry, &api, XO_APP_END);
        xo_watch_hold(0);""", self.main)

    def test_the_screen_is_written_without_the_text_console(self):
        show = self.body("static void watch_show(void) {")
        self.assertIn("xo_video_cell(&video, (volatile u32 *)video.base", show)
        self.assertIn("xo_flush_framebuffer(video.base, video.bytes);", show)
        self.assertNotIn("xo_console_", show)                       # The main loop may be in the middle of it.
        self.assertNotIn("xo_netlog_", show)                        # Nor the journal: the main loop sends it.
        self.assertIn('"NOYAU OCCUPE OU BLOQUE DEPUIS 30 S."', show)
        self.assertIn('"S\'IL ECRIT SUR UN DISQUE : ATTENDRE."', show)
        self.assertNotIn("ETEINDRE", show)                          # A long write stands the loop still too.
        for line in show.split(NL):                                 # Forty columns, as the report's screen.
            if '"' in line and "put(lines[" in line:
                self.assertLessEqual(len(line.split('"')[1]), 40, line)

    def test_a_helper_thread_s_fault_is_kept_not_drawn(self):
        crash = self.body("__attribute__((noreturn)) void xo_crash_main(void) {")
        first = crash.index("    if (xo_crash_frame.pir & 7u) {")
        self.assertLess(first, crash.index("xenonos_mailbox.stage = 0xee;"))    # Before anything is drawn.
        branch = crash[first:crash.index("    xenonos_mailbox.stage = 0xee;")]
        self.assertIn("        xo_watch_fault(&xo_crash_frame);", branch)
        self.assertIn("        xo_crash_frame.nesting = 0;", branch)           # The next fault has its report.
        self.assertIn("        for (;;) {}", branch)
        self.assertNotIn("xo_screen_crash", branch)
        tell = self.body("static void watch_tell(void) {")
        self.assertIn('"FAUTE DU NOYAU SUR UN FIL D\'AIDE : "', tell)
        self.assertIn("            xo_smp_gone(f.pir & 7u);", tell)
        for hidden in ("f.r0", "f.r3", "f.r4", "f.ctr"):            # What the report's screen may hide (a backup).
            self.assertNotIn(hidden, tell)

    def test_the_journal(self):
        tell = self.body("static void watch_tell(void) {")
        for text in ('"FIL PRINCIPAL : ARRETE "', '", DIT A L\'ECRAN"', '"FIL PRINCIPAL : ETAIT EN"',
                     '"FIL PRINCIPAL : DANS UN PROGRAMME, EN"',
                     '"FIL PRINCIPAL : ENDROIT INCONNU (MINUTERIE ETEINTE OU INTERRUPTIONS MASQUEES)"'):
            self.assertIn(text, tell)
        self.assertIn("    if (r.shown) publish();", tell)
        beat = self.body("static void usb_fast_beat(void) {")
        self.assertIn("    u32 flawed = xo_ehci_flawed(), fresh = flawed - seen;", beat)
        self.assertIn('" TRANSFERTS AVEC ERREUR DE TRANSMISSION"', beat)
        self.assertIn("    usb_fast_beat();", self.body("static void wifi_fast_beat(void) {"))
        # The longest line the watch can write fits the journal's width (100).
        self.assertLessEqual(len("FIL PRINCIPAL : DANS UN PROGRAMME, EN") + TRACE * 9, 99 + 9 * (TRACE - 1))
        self.assertLessEqual(len("FIL PRINCIPAL : ETAIT EN") + TRACE * 9, 99)

    def test_the_small_loader_has_none_of_it(self):
        ehci = (ROOT / "kernel/ehci.c").read_text(encoding="utf-8")
        usb = (ROOT / "kernel/usb.c").read_text(encoding="utf-8")
        for text, words in ((ehci, ("++flawed", "u32 xo_ehci_cut(u32 port) {", "static u32 flawed;")),
                            (usb, ("fast_cut_watch(", "PORT_ENABLE_CHANGE) &&"))):
            # For each line, whether the small loader (XO_IN_LOADER) compiles it.
            stack, found = [], {word: 0 for word in words}
            for line in text.split(NL):
                bare = line.strip()
                if bare.startswith("#ifdef XO_IN_LOADER"): stack.append(True)
                elif bare.startswith("#ifndef XO_IN_LOADER"): stack.append(False)
                elif bare.startswith("#if"): stack.append(None)
                elif bare.startswith("#else") and stack[-1] is not None: stack[-1] = not stack[-1]
                elif bare.startswith("#endif"): stack.pop()
                for word in words:
                    if word in line:
                        found[word] += 1
                        self.assertIn(False, stack, word + " : " + line)
            self.assertEqual(stack, [])
            self.assertTrue(all(found.values()), found)
        build = (ROOT / "scripts/build.py").read_text(encoding="utf-8")
        self.assertIn('"kernel/watch.c"', build)

    def test_the_documents(self):
        for name in ("AGENTS.md", "docs/VALIDATION.md", "docs/JALONS.md", "docs/COEURS.md", "docs/EXCEPTIONS.md",
                     "docs/USB.md"):
            self.assertIn("V1.45.0", (ROOT / name).read_text(encoding="utf-8"), name)
        agents = (ROOT / "AGENTS.md").read_text(encoding="utf-8")
        for word in ("kernel/watch.c", "watch_guard", "xo_watch_sample", "xo_smp_gone", "xo_ehci_flawed", "xo_ehci_cut"):
            self.assertIn(word, agents)
        self.assertTrue((ROOT / "scripts/ou.py").exists())


if __name__ == "__main__":
    unittest.main()

"""Step 3 of the 3D work: the chip's own image memory (kernel/xe_edram.c).

That file carries libxenon's edram.c unchanged, behind the kernel's
adaptation layer. Here the same unchanged code is also built the way
libxenon runs it (tests/edram_ref_shim.c: nothing softened, a failed check
stops it at once), and both are run against two simulated chips in the same
state. Everything they do to the chip must be the same: every register read
and written, in order, and every word of commands.

What this proves: the kernel's layer changes nothing to what libxenon's code
does. What it does not prove: that the real chip answers as the simulated
one, whose image memory and checksums are made up to let that code through.
"""
import copy
import ctypes
import hashlib
import os
import subprocess
import sys
import threading
import unittest
from pathlib import Path

from native_video import DELAY_HOOK, READ_HOOK, WRITE_HOOK, load_renderer
from usb_sim import Simulator

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig

BYTES = 0x430000
BUS = 0x10020000                                    # The block of steps 1 and 2.
EBUS = 0x10500000                                   # The 16 KiB of step 3: a multiple of 1 MiB.
CHIP = 0x5841
BODY_SHA256 = "c16428b05193066423177b528671ed9ee3b3fa09263c3721f406913ce0fdb2a3"
OK, NOT_READY, ASSERT, ABORT, FATAL, SILENT, ENDLESS = range(7)

# libxenon keeps the address of its block for good: one block for the kernel's
# build and one for the reference build, for the whole run.
RING = (ctypes.c_uint8 * BYTES)()
KERNEL_BLOCK = (ctypes.c_uint8 * 0x4000)()
REFERENCE_BLOCK = (ctypes.c_uint8 * 0x4000)()
_reference = None


class Report(ctypes.Structure):
    _fields_ = [(name, ctypes.c_uint32) for name in ("code", "line", "id", "reads")]


def body_of_libxenon():
    """The unchanged part of kernel/xe_edram.c, with the line directive in front."""
    text = (ROOT / "kernel/xe_edram.c").read_text(encoding="utf-8")
    begin = text.index("\n", text.index("/* LIBXENON:")) + 1
    return text[begin:text.index("/* END of libxenon's edram.c. */")]


def load_reference():
    global _reference
    if _reference is not None: return _reference
    zig = find_zig()
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    (out / "edram_body.inc").write_text(body_of_libxenon(), encoding="utf-8", newline="\n")
    obj, dll = out / "edram_ref.obj", out / "edram_ref.dll"
    subprocess.run([zig, "clang", "--target=x86_64-pc-windows-msvc", "-ffreestanding", "-fno-builtin",
                    "-fno-stack-protector", "-nostdinc", "-std=c11", "-O2", "-w", "-fwrapv", "-I", str(out),
                    "-c", str(ROOT / "tests/edram_ref_shim.c"), "-o", str(obj)], check=True)
    subprocess.run([zig, "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64", "/out:" + str(dll),
                    "/export:ref_hooks", "/export:ref_run", "/export:ref_id", str(obj)], check=True)
    _reference = ctypes.CDLL(str(dll))
    _reference.ref_hooks.restype = None
    _reference.ref_hooks.argtypes = [ctypes.c_void_p] * 5
    _reference.ref_run.restype = None
    _reference.ref_run.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32]
    _reference.ref_id.restype = ctypes.c_uint32
    return _reference


_kept = []                                          # Hooks of runs that stopped: their threads still hold them.


@unittest.skipUnless(os.name == "nt", "native harness currently targets Windows x64")
class ImageMemoryTests(unittest.TestCase):
    def setUp(self):
        self.lib = load_renderer()
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write), DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        self.chip = self.sim.xenos
        self.chip.memory = (BUS, ctypes.addressof(RING), BYTES)
        self.lib.xo_xe_forget()
        self.lib.xo_xe_edram_budget(20000000)

    def tearDown(self):
        self.lib.xo_xe_edram_budget(20000000)

    def ready(self):
        """Steps 1 and 2, as on the console before step 3."""
        self.assertEqual(self.lib.xo_xe_start(RING, BUS, None), 0)
        self.assertEqual(self.lib.xo_xe_settings(None), 0)

    def kernel(self, block=KERNEL_BLOCK, bus=EBUS):
        report = Report()
        code = self.lib.xo_xe_edram(block, bus, CHIP, ctypes.byref(report))
        self.assertEqual(code, report.code)
        return code, report

    def reference(self, chip):
        """libxenon's code, run libxenon's way, on a chip of its own. Where
        libxenon would stop the program, the thread running it is left
        there for good: nothing more can come from it."""
        dll = load_reference()
        words, batches, outcome = [], [], []
        over = threading.Event()

        def sync():
            batches.append(list(words))
            words.clear()

        def stop(code, line):
            if not outcome: outcome.append((code, line))
            over.set()
            threading.Event().wait()                                    # Never comes back.

        hooks = (ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32)(chip.read),
                 ctypes.CFUNCTYPE(None, ctypes.c_uint32, ctypes.c_uint32)(chip.write),
                 ctypes.CFUNCTYPE(None, ctypes.c_uint32)(lambda word: words.append(word)),
                 ctypes.CFUNCTYPE(None)(sync),
                 ctypes.CFUNCTYPE(None, ctypes.c_uint32, ctypes.c_uint32)(stop))
        _kept.append(hooks)
        dll.ref_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in hooks))

        def run():
            dll.ref_run(REFERENCE_BLOCK, EBUS, CHIP)
            if not outcome: outcome.append((0, 0))
            over.set()

        threading.Thread(target=run, daemon=True).start()
        self.assertTrue(over.wait(120), "the reference build neither finished nor stopped")
        code, line = outcome[0]
        return code, line, dll.ref_id(), batches

    def both(self, prepare=lambda chip: None):
        """Runs the two builds from the same state of the chip and checks
        that they did the same to it. Returns what the kernel reported."""
        self.ready()
        prepare(self.chip)
        twin = copy.deepcopy(self.chip)
        self.chip.log.clear()
        twin.log.clear()
        before = len(self.chip.buffers)
        code, report = self.kernel()
        expected, line, ident, batches = self.reference(twin)
        self.assertEqual((code, report.line), (expected, line))
        self.assertEqual(report.id, ident)
        # The kernel also moves the ring's pointer to hand its commands over: its own business.
        mine = [entry for entry in self.chip.log if entry[:2] != ("w", 0x0714)]
        self.assertEqual(len(mine), len(twin.log))
        self.assertEqual(mine, twin.log)
        sent = self.chip.buffers[before:]
        self.assertEqual([batch[:-4] for batch in sent], batches)
        for batch in sent:                                              # Each batch ends with the round trip.
            self.assertEqual((batch[-4], batch[-2], batch[-1]), (0x15e0 >> 2, 0x1720 >> 2, 0x20000))
        self.assertEqual(self.chip.outside, [])
        return code, report, sent

    def test_the_copy_of_libxenons_code_is_unchanged(self):
        body = body_of_libxenon()
        directive, _, rest = body.partition("\n")
        self.assertEqual(directive, '#line 18 "libxenon/drivers/xenos/edram.c"')
        self.assertEqual(hashlib.sha256(rest.encode("utf-8")).hexdigest(), BODY_SHA256)

    def test_a_memory_that_works_at_once(self):
        code, report, sent = self.both()
        self.assertEqual((code, report.id), (OK, 0x4d000031))
        self.assertEqual(self.lib.xo_xe_edram_ready(), 1)
        self.assertEqual(len(sent), 1)                                  # One test drawing, one round trip.
        self.assertGreater(len(sent[0]), 500)
        self.assertGreater(report.reads, 100)
        self.assertEqual(self.chip.crc_count, [18, 18, 18, 18])         # Emptied twice, compared once.

    def test_one_part_wrong_at_first_then_set_right(self):
        """The third and fourth checksums of the third group wrong: libxenon
        takes that for its first part, changes its setting and draws again."""
        def prepare(chip):
            chip.crc_bad = {2: {13: 1, 14: 2}}
        code, report, sent = self.both(prepare)
        self.assertEqual(code, OK)
        self.assertEqual(len(sent), 3)                                  # The first drawing, a setting tried, drawn again.
        self.assertEqual(self.lib.xo_xe_edram_ready(), 1)

    def test_a_memory_that_never_works(self):
        """Four tries, then libxenon stops ("failed, again and again"). The
        kernel stops at the same place, having done exactly the same."""
        def prepare(chip):
            chip.crc_always_bad = {13: 1, 14: 2}
        code, report, sent = self.both(prepare)
        self.assertEqual(code, FATAL)
        self.assertEqual(self.lib.xo_xe_edram_ready(), 0)
        self.assertGreater(len(sent), 12)                               # Each try draws several times.

    def test_a_check_of_libxenons_that_fails(self):
        """Register 0x3c58 must read 0xa0 at one point of the training. When
        it does not, libxenon stops there; the kernel leaves the chip alone
        from that very access on."""
        def prepare(chip):
            chip.extra_3c58 = 0x1000
        code, report, sent = self.both(prepare)
        self.assertEqual(code, ASSERT)
        self.assertGreater(report.line, 400)                            # A line of edram.c, in its training function.
        self.assertEqual(sent, [])                                      # Nothing was drawn.
        self.assertEqual(self.lib.xo_xe_edram_ready(), 0)

    def test_a_memory_that_does_not_keep_what_is_written(self):
        """The first thing libxenon checks: a value written to the memory's
        register 0x5002 must read back. Otherwise: "edram_p2 failed"."""
        def prepare(chip):
            real = chip.write

            def deaf(reg, value):
                at = chip.ed_at
                real(reg, value)
                if reg == 0x3c48 and at == 0x5002: chip.edram[0x5002] = 0
            chip.write = deaf
        self.ready()
        prepare(self.chip)
        self.chip.log.clear()
        code, report = self.kernel()
        self.assertEqual(code, ABORT)
        writes = len(self.chip.log)
        self.assertEqual(self.lib.xo_xe_edram_ready(), 0)
        self.assertGreater(report.line, 600)                            # In edram_init_state1.
        self.assertLess(writes, 400)                                    # It stopped early.

    def test_a_wait_that_does_not_end(self):
        self.ready()
        self.chip.stuck_3c4c = True
        self.lib.xo_xe_edram_budget(3000)
        self.chip.log.clear()
        code, report = self.kernel()
        self.assertEqual((code, report.line), (ENDLESS, 0x3c4c))        # The register it was waiting on.
        self.assertLessEqual(len([1 for kind, _, _ in self.chip.log if kind == "r"]), 3000)
        self.assertEqual(self.lib.xo_xe_edram_ready(), 0)
        # Asked again once the chip answers: it goes through.
        self.chip.stuck_3c4c = False
        self.lib.xo_xe_edram_budget(20000000)
        self.assertEqual(self.kernel()[0], OK)

    def test_a_chip_that_stops_answering_during_the_drawing(self):
        self.ready()
        self.chip.dead = True
        code, report = self.kernel()
        self.assertEqual(code, SILENT)
        self.assertEqual((self.lib.xo_xe_on(), self.lib.xo_xe_edram_ready()), (0, 0))
        self.assertEqual(self.kernel()[0], NOT_READY)                   # Steps 1 and 2 are to be done again.

    def test_not_before_the_first_two_steps(self):
        self.assertEqual(self.kernel()[0], NOT_READY)
        self.assertEqual(self.chip.writes, [])
        self.assertEqual(self.lib.xo_xe_start(RING, BUS, None), 0)
        writes = len(self.chip.writes)
        self.assertEqual(self.kernel()[0], NOT_READY)                   # Step 2 is missing.
        self.assertEqual(len(self.chip.writes), writes)

    def test_a_block_that_will_not_do(self):
        self.ready()
        writes = len(self.chip.writes)
        other = (ctypes.c_uint8 * 0x4000)()
        for block, bus in ((KERNEL_BLOCK, EBUS + 0x1000), (KERNEL_BLOCK, 0), (None, EBUS)):
            self.assertEqual(self.kernel(block, bus)[0], NOT_READY)
        self.assertEqual(self.kernel()[0], OK)
        self.assertEqual(self.kernel(other, EBUS)[0], NOT_READY)        # libxenon's code keeps the first one.
        self.assertGreater(len(self.chip.writes), writes)


if __name__ == "__main__":
    unittest.main()

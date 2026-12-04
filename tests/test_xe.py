"""The graphics chip's command processor, first step (kernel/xe.c), on
Windows x64 against a simulated chip.

The simulated chip does what libxenon's xe.c expects of the real one. These
tests prove that the kernel sends what libxenon sends, in the same order,
and that it copes with a chip that misbehaves. They do not prove that the
real chip answers: only the console can.
"""
import ctypes
import hashlib
import os
import struct
import unittest

from native_video import DELAY_HOOK, READ_HOOK, WRITE_HOOK, load_renderer
from usb_sim import Simulator

BYTES, ALIGN = 0x430000, 0x20000
BUS = 0x10020000                                    # Where the block would be on the console.
WRITEBACK, PRIMARY, SECONDARY = BUS, BUS + 0x20000, BUS + 0x30000
UCODE_SHA256 = "6e0a71985cba6f25b23f5df6a91e63c84fbaf805614a9c7d4a4bab7cb1abe035"
GINIT_WORDS = 1472                                  # Produced by libxenon's own functions, run on a PC.
GINIT_SHA256 = "3899c2dd22d158206e1feb7969188217b2a32a33093728e7cd1a07daa4e100ff"
(OK, MEMORY, BUSY, UCODE, BUSY_LOADED, RESET_BUSY, RESET_FLAG, RESET_BUSY_AGAIN, RESET_WRITE, RESET_READ,
 SETUP_BUSY, MASTER_FIRST, MASTER_SECOND, GUARD, SILENT) = range(15)

# Xe_pResetRingbuffer + Xe_pSetupRingbuffer, as libxenon writes them. Two
# writes of 0x0704 depend on what is read there: nothing the first time,
# the ring's settings the second time.
RING = [(0x0704, 0x80000000), (0x017c, 0), (0x0714, 0), (0x0704, 0),
        (0x0704, 0x0802000c), (0x0700, PRIMARY), (0x0718, 0x10)]
RING_AGAIN = [(0x0704, 0x8802000c), (0x017c, 0), (0x0714, 0), (0x0704, 0x0802000c),
              (0x0704, 0x0802000c), (0x0700, PRIMARY), (0x0718, 0x10)]
# Everything the processor writes for Xe_pMasterInit, the microcode words left out.
MASTER = ([(0x07d8, 0x1000ffff)] + RING
          + [(0x117c, 0), "ucode0", (0x117c, 0), (0x07e0, 0), "ucode1", (0x07e4, 0)]
          + [(0x07d8, 0xffff), (0x07d0, 0xffff), (0x07f0, 0), (0x0774, 0), (0x0770, 0),
             (0x3214, 7), (0x3294, 1), (0x3408, 0x800)]
          + [(0x07d8, 0x1000ffff), (0x00f0, 1), (0x00f0, 0)] + RING_AGAIN
          + [(0x07d8, 0xffff), (0x3214, 7), (0x3294, 1), (0x3408, 0x800), (0x07ec, 0x1a)]
          + [(0x07d4, 0), (0x07d4, 1), (0x2054, 0x1e), (0x2154, 0x1e), (0x3c10, 0xd),
             (0x3c40, 0x17), (0x3c48, 0), (0x3c40, 0x1017), (0x3c48, 0), (0x87e4, 0x17)])
# Xe_pEnableWriteback.
WRITEBACK_ON = [(0x0704, 0x0002000c), (0x070c, (WRITEBACK + 0x10000) | 2), (0x0704, 0x0002060c)]


class Report(ctypes.Structure):
    _fields_ = [(name, ctypes.c_uint32) for name in ("stage", "detail", "check", "scratch", "read", "written", "trips")]


@unittest.skipUnless(os.name == "nt", "native harness currently targets Windows x64")
class Chip(unittest.TestCase):
    """A simulated chip, and the block of memory handed to it."""

    def setUp(self):
        self.lib = load_renderer()
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write), DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        self.chip = self.sim.xenos
        self.block = (ctypes.c_uint8 * BYTES)()
        self.chip.memory = (BUS, ctypes.addressof(self.block), BYTES)
        self.lib.xo_xe_forget()

    def start(self, bus=BUS, block=True):
        report = Report()
        code = self.lib.xo_xe_start(self.block if block else None, bus, ctypes.byref(report))
        return code, report

    def trip(self):
        report = Report()
        return self.lib.xo_xe_trip(ctypes.byref(report)), report

    def plain(self):
        """What the processor wrote, each microcode table folded into one mark."""
        folded = []
        for reg, value in self.chip.writes:
            mark = {0x1180: "ucode0", 0x07e8: "ucode1"}.get(reg)
            if mark is None: folded.append((reg, value))
            elif not folded or folded[-1] != mark: folded.append(mark)
        return folded


@unittest.skipUnless(os.name == "nt", "native harness currently targets Windows x64")
class CommandProcessorTests(Chip):
    """Step 1: the command processor is started and answers."""

    def test_the_start_is_libxenons_word_for_word(self):
        code, report = self.start()
        self.assertEqual((code, report.stage, report.check), (OK, OK, 0x0f00))
        plain = self.plain()
        self.assertEqual(plain[:len(MASTER)], MASTER)
        self.assertEqual(plain[len(MASTER):len(MASTER) + 3], WRITEBACK_ON)
        self.assertEqual(plain[len(MASTER) + 3:], [(0x0714, 46)])       # The commands are handed over: one write.
        self.assertEqual(self.chip.outside, [])                         # The chip stayed inside the block.
        self.assertEqual(self.lib.xo_xe_on(), 1)

    def test_the_microcode_is_libxenons(self):
        self.start()
        first, second = self.chip.ucode
        self.assertEqual((len(first), len(second)), (0x120, 0x900))
        words = struct.pack(">%dI" % (len(first) + len(second)), *(first + second))
        self.assertEqual(hashlib.sha256(words).hexdigest(), UCODE_SHA256)
        # Each table is written once and read back once, from its first word.
        self.assertEqual([value for reg, value in self.chip.writes if reg in (0x117c, 0x07e0, 0x07e4)], [0, 0, 0, 0])

    def test_a_number_goes_through_the_commands_and_comes_back(self):
        code, report = self.start()
        self.assertEqual((code, report.scratch, report.trips), (OK, 1, 1))
        # First what libxenon puts in the ring before a call (the chip's cache of
        # that buffer is dropped), then the commands of the buffer itself.
        self.assertEqual(self.chip.commands, [(0x28c4, 0x01000000), (0x28bc, 0x2000), (0x28c0, SECONDARY),
                                              (0x0774, WRITEBACK + 0x10100), (0x0770, 0x20033),
                                              (0x15e0, 0x1234567), (0x15e0, 1), (0x1720, 0x20000)])
        self.assertEqual(self.chip.calls, [(SECONDARY, 10)])            # Ten words of commands, called once.
        self.assertEqual((report.written, report.read), (46, 46))       # The chip read all that was written.
        # In the ring: the cache of the called buffer is dropped first (libxenon's packets), then the call.
        ring = struct.unpack(">46I", bytes(self.block[0x20000:0x20000 + 46 * 4]))
        self.assertEqual(ring[:14], (0x00000a31, 0x01000000, 0x00010a2f, 0x2000, SECONDARY,
                                     0xc0043c00, 3, 0x00000a31, 0, 0x80000000, 8,
                                     0xc0013f00, SECONDARY, 10))
        self.assertEqual(set(ring[14:]), {0x80000000})                  # Thirty-two packets that do nothing.

    def test_more_round_trips_without_starting_again(self):
        self.start()
        writes = len(self.chip.writes)
        for expected in (2, 3, 4):
            code, report = self.trip()
            self.assertEqual((code, report.scratch, report.trips), (OK, expected, expected - 0))
        self.assertEqual([reg for reg, _ in self.chip.writes[writes:]], [0x0714] * 3)   # Nothing but the pointer.
        # Each batch of commands starts on a multiple of 128 bytes.
        self.assertEqual([address for address, _ in self.chip.calls],
                         [SECONDARY + 128 * index for index in range(4)])
        code, report = self.start()                                     # Asked again: only a round trip.
        self.assertEqual((code, report.trips), (OK, 5))
        self.assertEqual(len([1 for reg, _ in self.chip.writes if reg == 0x00f0]), 2)

    def test_the_ring_goes_round(self):
        self.start()
        for expected in range(2, 420):                                  # The ring holds 8192 words: 178 batches.
            code, report = self.trip()
            self.assertEqual((code, report.scratch), (OK, expected), expected)
            self.assertEqual(report.read, report.written)
        self.assertLess(report.written, 0x2000)
        self.assertEqual(self.chip.outside, [])

    def test_only_registers_libxenon_writes(self):
        self.start()
        for _ in range(3): self.trip()
        self.assertLessEqual({reg for reg, _ in self.chip.writes},
                             {0x00f0, 0x017c, 0x0700, 0x0704, 0x070c, 0x0714, 0x0718, 0x0770, 0x0774, 0x07d0, 0x07d4,
                              0x07d8, 0x07e0, 0x07e4, 0x07e8, 0x07ec, 0x07f0, 0x117c, 0x1180, 0x2054, 0x2154, 0x3214,
                              0x3294, 0x3408, 0x3c10, 0x3c40, 0x3c48, 0x87e4})
        self.assertLessEqual({reg for reg, _ in self.chip.commands},
                             {0x0770, 0x0774, 0x15e0, 0x1720, 0x28bc, 0x28c0, 0x28c4})
        # Nothing reaches the display registers (0x6000 and above) from here.
        self.assertEqual([a for a, _, _ in self.sim.writes if 0xec806000 <= a < 0xec807000], [])

    def test_a_block_that_will_not_do_writes_nothing(self):
        for bus, block in ((0, True), (BUS + 0x10000, True), (BUS + 4, True), (0x20000000, True), (BUS, False),
                           (0x20000000 - 0x420000, True)):
            code, report = self.start(bus, block)
            self.assertEqual((code, report.stage), (MEMORY, MEMORY))
        self.assertEqual(self.chip.writes, [])
        self.assertEqual(self.lib.xo_xe_on(), 0)
        self.assertEqual(self.trip()[0], MEMORY)                        # Not started: no round trip either.

    def test_a_chip_already_busy_is_left_alone(self):
        self.chip.stuck_busy = True
        code, report = self.start()
        self.assertEqual((code, report.detail), (BUSY, 0x80040000))
        self.assertEqual(self.chip.writes, [])                          # Nothing was written.
        self.assertLessEqual(self.sim.time, 3100)
        self.chip.stuck_busy = False
        self.chip.busy = 40                                             # Busy for a while, then ready: it starts.
        self.assertEqual(self.start()[0], OK)

    def test_microcode_read_back_wrong(self):
        self.chip.bad_ucode = 0x4d2
        code, report = self.start()
        self.assertEqual((code, report.detail), (UCODE, 0x4d2))
        self.assertNotIn((0x00f0, 1), self.chip.writes)                 # It stopped there.
        self.assertEqual(self.lib.xo_xe_on(), 0)

    def test_the_reset_that_does_not_take(self):
        self.chip.no_flag = True
        code, report = self.start()
        self.assertEqual((code, report.detail), (RESET_FLAG, 0x0000ffff))
        self.assertNotIn((0x07ec, 0x1a), self.chip.writes)

    def test_the_wait_of_the_master_start_has_an_end(self):
        self.chip.stuck_3c4c = True
        code, report = self.start()
        self.assertEqual(code, MASTER_FIRST)
        self.assertNotIn((0x3c40, 0x1017), self.chip.writes)
        self.assertLessEqual(self.sim.time, 3200)

    def test_a_chip_that_takes_commands_and_does_nothing(self):
        self.chip.dead = True
        code, report = self.start()
        self.assertEqual((code, report.scratch), (SILENT, 0xa5a5a5a5))  # What the kernel had put there itself.
        self.assertEqual(self.lib.xo_xe_on(), 0)                        # Nothing more is sent.
        self.assertLessEqual(self.sim.time, 2200)
        writes = len(self.chip.writes)
        self.assertEqual(self.trip()[0], MEMORY)
        self.assertEqual(len(self.chip.writes), writes)
        # Started afresh once the chip works again.
        self.chip.dead = False
        self.assertEqual(self.start()[0], OK)


@unittest.skipUnless(os.name == "nt", "native harness currently targets Windows x64")
class SettingsTests(Chip):
    """Step 2: the settings libxenon sends before any drawing."""

    def settings(self):
        report = Report()
        return self.lib.xo_xe_settings(ctypes.byref(report)), report

    def test_the_settings_are_what_libxenons_own_code_produces(self):
        """Xe_pGInit and Xe_pInvalidateGpuCache(0, 512 MiB) of libxenon were
        built and run on a PC as they stand; the kernel must hand the chip
        the same words, then the round trip."""
        self.start()
        code, report = self.settings()
        self.assertEqual((code, report.trips, report.scratch), (OK, 2, 2))
        self.assertEqual(self.lib.xo_xe_settled(), 1)
        words = self.chip.buffers[-1]
        self.assertEqual(len(words), GINIT_WORDS + 4)
        packed = struct.pack(">%dI" % GINIT_WORDS, *words[:GINIT_WORDS])
        self.assertEqual(hashlib.sha256(packed).hexdigest(), GINIT_SHA256)
        self.assertEqual(words[GINIT_WORDS:], [0x15e0 >> 2, 2, 0x1720 >> 2, 0x20000])
        self.assertEqual(words[:2], [0xc0114800, 0x000003ff])
        self.assertEqual(self.chip.outside, [])
        self.assertEqual(report.read, report.written)
        # One batch, handed over by one write of the pointer; no register is written directly.
        self.assertEqual(self.chip.writes[-1][0], 0x0714)
        self.assertEqual(self.chip.calls[-1], (SECONDARY + 128, GINIT_WORDS + 4))

    def test_the_settings_are_sent_once(self):
        self.start()
        self.assertEqual(self.settings()[0], OK)
        for expected in (3, 4):
            code, report = self.settings()
            self.assertEqual((code, report.trips), (OK, expected))
            self.assertEqual(len(self.chip.buffers[-1]), 4)             # Only the round trip.
        self.assertEqual(self.trip()[1].trips, 5)
        self.assertEqual(self.lib.xo_xe_settled(), 1)

    def test_no_settings_before_the_start(self):
        code, report = self.settings()
        self.assertEqual((code, self.lib.xo_xe_settled()), (MEMORY, 0))
        self.assertEqual(self.chip.writes, [])

    def test_a_chip_that_stops_on_the_settings(self):
        self.start()
        self.chip.dead = True
        code, report = self.settings()
        self.assertEqual((code, report.scratch), (SILENT, 1))           # The last number that did come back.
        self.assertEqual((self.lib.xo_xe_on(), self.lib.xo_xe_settled()), (0, 0))
        self.assertEqual(self.settings()[0], MEMORY)                    # Nothing more is sent.
        # Started afresh, the settings are sent again in full.
        self.chip.dead = False
        self.assertEqual(self.start()[0], OK)
        self.assertEqual(self.settings()[0], OK)
        self.assertEqual(len(self.chip.buffers[-1]), GINIT_WORDS + 4)
        self.assertEqual(self.lib.xo_xe_settled(), 1)

    def test_the_first_check_is_kept(self):
        code, report = self.start()
        self.assertEqual(report.check, 0x0f00)
        self.assertEqual(self.trip()[1].check, 0x0f00)                  # It read zero after the first trip, on the console.
        self.assertEqual(self.settings()[1].check, 0x0f00)


if __name__ == "__main__":
    unittest.main()

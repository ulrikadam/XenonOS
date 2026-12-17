"""V1.9.0 (M138), on Windows x64: what the user decided on 5 December 2026
("on termine le CPU en 1 fois", then "Oui, fais tout"):

- the devices served by interrupt: kernel/irq.c counts them; kernel/usb.c,
  kernel/ehci.c, kernel/enet.c and kernel/gpu.c allow, clear and forbid
  their requests with the values of the public standards (OHCI, EHCI, the
  R5xx's registers as Linux's radeon driver uses them) and of Linux's
  xenon_net (work/linux-xenon-2.6.24);
- the vector unit's copies: arch/powerpc/vmx.S followed instruction by
  instruction, kernel/words.c's way with its PC stand-in, the check;
- thread 0's rest until something comes (kernel/smp.c);
- the tray's button gone (the drive refused it with V1.8.0), the switch of
  Réglages › Avancé.

kernel/main.c (the devices' table, its guards, the screen's check, the
images timed on the blank, the vector unit measured at power-on) is not
built for the PC: it is checked by its form. Nothing here was seen on a
console: whether each request comes, and is cleared as these registers
say, is for the console's journal ("APPAREILS : ...").
"""
import ctypes
import os
import random
import re
import unittest
from pathlib import Path

from fat_image import FatImage
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, MenuInfo, PadState, load_renderer,
                          menu_goto, screen_text, snapshot)
from test_ehci import Fast
from test_hdd_write import action_number
from usb_sim import EHCI, GPU, OHCI, SMC, Simulator, UsbKey

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
DOWN, A, B = 0x0002, 0x1000, 0x2000
GO_ON, MASK = 0, 1
SERVABLE = (0x24, 0x2c, 0x30, 0x34, 0x38, 0x4c, 0x58)
MASK64 = (1 << 64) - 1


def function(text, head):
    """The body of a C function of `text`, from its head to its closing brace."""
    start = text.index(head)
    return text[start:text.index("\n}\n", start) + 2]


# ---------------------------------------------------------------- kernel/irq.c
@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class IrqTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def tearDown(self):
        for thread in range(8):
            for number in SERVABLE:
                self.lib.xo_irq_device_serve(thread, number, 0)
        self.lib.xo_irq_reset()

    def test_each_device_is_counted_while_served(self):
        for number in SERVABLE:
            self.lib.xo_irq_device_serve(2, number, 1)
            self.assertEqual(self.lib.xo_irq_device_serving(2, number), 1)
            self.assertEqual(self.lib.xo_irq_devices_served(2), 1 << (number // 4))
            for count in (1, 2, 3):
                self.assertEqual(self.lib.xo_irq_external(2, number, 0), GO_ON, hex(number))
                self.assertEqual(self.lib.xo_irq_device_count(2, number), count)
            self.assertEqual(self.lib.xo_irq_stopped(2), 0)
            self.lib.xo_irq_device_serve(2, number, 0)
            self.assertEqual(self.lib.xo_irq_devices_served(2), 0)
            self.assertEqual(self.lib.xo_irq_external(2, number, 0), MASK)     # Let go: masked, as before.
            self.assertTrue(self.lib.xo_irq_stopped(2))
            self.lib.xo_irq_reset()

    def test_other_numbers_are_never_served(self):
        # The system controller and the disk have their own ways (M78, M84); sound and flash none at all.
        for number in (0x08, 0x14, 0x18, 0x20, 0x44, 0x50, 0x74, 0x78, 0x7c, 0x80, 0x25, 0xffffffff):
            self.lib.xo_irq_device_serve(0, number, 1)
            self.assertEqual(self.lib.xo_irq_device_serving(0, number), 0, hex(number))
            self.assertEqual(self.lib.xo_irq_devices_served(0), 0, hex(number))

    def test_serving_again_starts_from_zero_and_threads_stay_apart(self):
        self.lib.xo_irq_device_serve(0, 0x2c, 1)
        self.lib.xo_irq_external(0, 0x2c, 0)
        self.assertEqual(self.lib.xo_irq_device_count(0, 0x2c), 1)
        self.lib.xo_irq_device_serve(0, 0x2c, 1)
        self.assertEqual(self.lib.xo_irq_device_count(0, 0x2c), 0)
        self.assertEqual(self.lib.xo_irq_devices_served(1), 0)
        self.assertEqual(self.lib.xo_irq_external(1, 0x2c, 0), MASK)
        self.lib.xo_irq_device_serve(8, 0x2c, 1)                        # No such thread.
        self.assertEqual(self.lib.xo_irq_devices_served(0), 1 << 11)

    def test_a_served_device_is_counted_before_anything_else_is_looked_at(self):
        irq = (ROOT / "kernel/irq.c").read_text(encoding="utf-8")
        external = function(irq, "u32 xo_irq_external(u32 thread, u32 number, u32 now) {")
        self.assertLess(external.index("device[thread].served >> (number / 4u)"), external.index("hdd[thread].armed &&"))
        self.assertIn("|| device[thread].served;", external)            # A number not served is still noted.


# ---------------------------------------------------------------- the devices' registers
class Recorder:
    """The simulator's registers, with some reads made to say something else."""

    def __init__(self, sim):
        self.sim, self.said, self.reads, self.writes = sim, {}, [], []

    def read(self, address):
        self.reads.append(address)
        return self.said[address] if address in self.said else self.sim.read(address)

    def write(self, address, value):
        self.writes.append((address, value))
        self.sim.write(address, value)

    def page(self, base):
        """The writes to one device's page, as (offset, value)."""
        return [(address - base, value) for address, value in self.writes if base <= address < base + 0x1000]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class RegisterTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        s, c = snapshot(1280, 720, 1280), Config()
        self.assertEqual(self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)), 0)
        self.buf = (ctypes.c_uint32 * (c.bytes // 4))()
        self.assertEqual(self.lib.xo_console_init(ctypes.byref(c), self.buf, c.bytes, BACKGROUND), 0)
        self.sim = Simulator(self.lib.xo_test_pool())
        self.recorder = Recorder(self.sim)
        self.hooks = (READ_HOOK(self.recorder.read), WRITE_HOOK(self.recorder.write), DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))

    def tearDown(self):
        self.lib.xo_ehci_irq(0)
        self.lib.xo_ehci_stop()

    def test_an_ordinary_controller(self):
        self.assertGreaterEqual(self.lib.xo_usb_start(), 1)
        self.assertEqual(self.lib.xo_usb_running(0), 1)
        writes = self.recorder.writes
        del writes[:]
        self.lib.xo_usb_irq(0, 1)
        # Everything it asked for cleared, then the master switch, the done queue and an error; not the plugs.
        self.assertEqual(self.recorder.page(OHCI[0]), [(0x0c, 0x7f), (0x10, 0x80000012)])
        del writes[:]
        self.recorder.said[OHCI[0] + 0x0c] = 0x80000002 | 0x40
        self.assertEqual(self.lib.xo_usb_irq_ack(0), 0x42)
        self.assertEqual(self.recorder.page(OHCI[0]), [(0x0c, 0x42)])  # Each bit by writing it.
        self.recorder.said[OHCI[0] + 0x0c] = 0
        del writes[:]
        self.assertEqual(self.lib.xo_usb_irq_ack(0), 0)
        self.assertEqual(writes, [])                                    # Nothing asked: nothing written.
        self.lib.xo_usb_irq(0, 0)
        self.assertEqual(writes, [(OHCI[0] + 0x14, 0xffffffff)])        # What XenonOS and libxenon write at start.
        del writes[:]
        for index in (2, 0xffffffff):                                   # No such controller.
            self.lib.xo_usb_irq(index, 1)
            self.assertEqual(self.lib.xo_usb_irq_ack(index), 0)
            self.assertEqual(self.lib.xo_usb_running(index), 0)
        self.assertEqual(writes, [])

    def test_the_high_speed_controller(self):
        key = UsbKey(FatImage({"NOTE.TXT": b"bonjour"}, sectors_per_cluster=8))
        key.high_speed, key.allowed = True, ()
        self.sim.devices[OHCI[0]].plug(1, key)
        self.assertGreaterEqual(self.lib.xo_usb_start(), 1)
        self.lib.xo_usb_poll()
        fast = self.sim.devices[EHCI[0]]
        del fast.writes[:]
        del self.sim.devices[EHCI[1]].writes[:]
        self.lib.xo_ehci_irq(1)                                         # Not running: kept for its start.
        self.assertEqual(fast.writes, [])
        report = Fast()
        self.assertEqual(self.lib.xo_usb_storage_fast(ctypes.byref(report), 0), 0)
        self.assertEqual(self.lib.xo_ehci_on(), 1)
        intr = [value for off, value in fast.writes if off == 0x28]
        self.assertEqual(intr, [0, 0x33])                               # libxenon's 0 first, then the standard's.
        self.assertGreater(fast.writes.index((0x28, 0x33)), fast.writes.index((0x28, 0)))
        del fast.writes[:]
        self.recorder.said[EHCI[0] + 0x24] = 0x1025                     # Halted bit aside: only the six it may clear.
        self.assertEqual(self.lib.xo_ehci_irq_ack(), 0x25)
        self.assertEqual(fast.writes, [(0x24, 0x25)])
        del fast.writes[:]
        self.lib.xo_ehci_irq(0)
        self.assertEqual(fast.writes, [(0x28, 0)])
        self.assertEqual(self.sim.devices[EHCI[1]].writes, [])

    def test_the_wired_network(self):
        nic = self.sim.devices[SMC]
        nic.net_memory = self.lib.xo_test_enet_memory()
        self.assertEqual(self.lib.xo_enet_start(), 0)
        del nic.net_writes[:]
        self.lib.xo_enet_irq(1)
        self.assertEqual(nic.net_writes, [(0x424, 0x00010054), (0x420, 0x00010054)])   # Linux's mask, then its status.
        del nic.net_writes[:]
        del self.recorder.reads[:]
        self.recorder.said[0xea001420] = 0x44
        self.assertEqual(self.lib.xo_enet_irq_ack(), 0x44)
        self.assertEqual((self.recorder.reads, nic.net_writes), ([0xea001420], []))    # Read only, as Linux does.
        self.lib.xo_enet_irq(0)
        self.assertEqual(nic.net_writes, [(0x424, 0)])

    def test_the_screen_s_blank(self):
        gpu = self.sim.devices[GPU]
        del gpu.writes[:]
        self.lib.xo_gpu_blank_ack()
        self.lib.xo_gpu_blank_irq(1)
        self.lib.xo_gpu_blank_irq(0)
        self.assertEqual(gpu.writes, [(0x534, 0x10), (0x540, 1), (0x540, 0)])


# ---------------------------------------------------------------- arch/powerpc/vmx.S
SOURCE = re.sub(r"/\*.*?\*/", "", (ROOT / "arch/powerpc/vmx.S").read_text(encoding="utf-8"), flags=re.S)
VEC = 0x02000000


class VectorModel:
    """The instructions of one function of vmx.S, on big-endian memory; the
    processor's MSR as given. Knows just what that file uses."""

    def __init__(self, name, memory, registers, msr=VEC, stack=0x1800):
        body = SOURCE[SOURCE.index("\n%s:" % name) + len(name) + 2:SOURCE.index(".size %s," % name)]
        self.code, self.labels = [], []
        for line in body.split("\n"):
            line = line.split("#")[0].strip()
            if not line: continue
            if re.fullmatch(r"\d+:", line): self.labels.append((line[:-1], len(self.code)))
            else: self.code.append(line)
        self.memory, self.msr = memory, msr
        self.r = [0xbad0000000000000 + i for i in range(32)]
        self.r[1] = stack
        for i, value in enumerate(registers): self.r[3 + i] = 0xdeadbeef00000000 | value
        self.v = [bytes([0xee]) * 16 for _ in range(32)]
        self.ctr, self.eq, self.touched, self.vectors, self.went = 0, False, set(), set(), None
        self.stored = []                                                # Every address written.

    def label(self, target, pc):
        name, way = target[:-1], target[-1]
        if way == "f": return min(at for n, at in self.labels if n == name and at >= pc)
        return max(at for n, at in self.labels if n == name and at < pc)

    def set(self, register, value):
        self.r[register] = value & MASK64
        self.touched.add(register)

    def address(self, a, b):
        return (((0 if a == 0 else self.r[a]) + self.r[b]) & 0xffffffff)

    def run(self):
        pc = steps = 0
        while True:
            steps += 1
            assert steps < 200000, "endless"
            op, _, rest = self.code[pc].partition(" ")
            a = [x.strip() for x in rest.split(",")] if rest else []
            pc += 1
            if op == "cmplwi":
                self.eq = (self.r[int(a[0])] & 0xffffffff) == int(a[1])
            elif op == "beqlr":
                if self.eq: return
            elif op == "mfmsr":
                self.set(int(a[0]), self.msr)
            elif op == "andis.":
                self.set(int(a[0]), self.r[int(a[1])] & (int(a[2], 0) << 16))
                self.eq = (self.r[int(a[0])] & 0xffffffff) == 0
            elif op == "bne":
                if not self.eq: pc = self.label(a[0], pc)
            elif op == "b":
                self.went = a[0]
                return
            elif op == "mtctr":
                self.ctr = self.r[int(a[0])]
            elif op == "li":
                self.set(int(a[0]), int(a[1]))
            elif op == "addi":
                self.set(int(a[0]), self.r[int(a[1])] + int(a[2]))
            elif op == "stwu":
                offset, base = re.fullmatch(r"(-?\d+)\((\d+)\)", a[1]).groups()
                at = (self.r[int(base)] + int(offset)) & 0xffffffff
                self.memory[at:at + 4] = (self.r[int(a[0])] & 0xffffffff).to_bytes(4, "big")
                self.stored.append(at)
                self.set(int(base), at)
            elif op == "stw":
                offset, base = re.fullmatch(r"(-?\d+)\((\d+)\)", a[1]).groups()
                at = (self.r[int(base)] + int(offset)) & 0xffffffff
                self.memory[at:at + 4] = (self.r[int(a[0])] & 0xffffffff).to_bytes(4, "big")
                self.stored.append(at)
            elif op == "rlwinm":
                assert a[2:] == ["0", "0", "27"]
                self.set(int(a[0]), self.r[int(a[1])] & 0xfffffff0)
            elif op == "lvx":
                at = self.address(int(a[1]), int(a[2])) & ~15
                self.v[int(a[0])] = bytes(self.memory[at:at + 16])
                self.vectors.add(int(a[0]))
            elif op == "stvx":
                at = self.address(int(a[1]), int(a[2])) & ~15
                self.memory[at:at + 16] = self.v[int(a[0])]
                self.stored.append(at)
            elif op == "bdnz":
                self.ctr = (self.ctr - 1) & MASK64
                if self.ctr & 0xffffffff: pc = self.label(a[0], pc)
            elif op == "blr":
                return
            else:
                raise AssertionError("instruction not known: " + op)


class VectorAssemblerTests(unittest.TestCase):
    def memory(self):
        return bytearray(random.Random(190).randbytes(8192))

    def test_a_copy_moves_whole_blocks_and_nothing_else(self):
        for blocks in (0, 1, 2, 7, 16):
            memory = self.memory()
            before, size = bytes(memory), 128 * blocks
            model = VectorModel("xo_vmx_copy", memory, (4096 + 16, 32, blocks))
            model.run()
            self.assertIsNone(model.went)
            self.assertEqual(memory[4112:4112 + size], before[32:32 + size])
            self.assertEqual(memory[:4112], before[:4112])
            self.assertEqual(memory[4112 + size:], before[4112 + size:])
            self.assertLessEqual(model.touched, {0, *range(3, 13)})     # Only what a function may change,
            self.assertLessEqual(model.vectors, set(range(8)))          # and the volatile vectors.

    def test_a_fill_writes_the_value_in_every_word_and_nothing_else(self):
        for stack in (0x1800, 0x1804, 0x1808, 0x180c):                  # Wherever the stack stands.
            for blocks in (0, 1, 3, 16):
                for value in (0, 0x12345678, 0xffffffff, 0x80000001):
                    memory = self.memory()
                    before, size = bytes(memory), 128 * blocks
                    model = VectorModel("xo_vmx_fill", memory, (2048 + 16, blocks, value), stack=stack)
                    model.run()
                    self.assertIsNone(model.went)
                    self.assertEqual(memory[2064:2064 + size], value.to_bytes(4, "big") * (size // 4))
                    self.assertEqual(memory[:2064], before[:2064])
                    outside = [at for at in model.stored if not 2064 <= at < 2064 + size]
                    # The frame: its back chain and one slot of 16 bytes, above its first two words, below the caller's.
                    self.assertTrue(all(stack - 48 <= at and at + 4 <= stack for at in outside), (stack, outside))
                    self.assertTrue(all(at == stack - 48 or at >= stack - 48 + 8 for at in outside))
                    self.assertEqual(memory[2064 + size:stack - 48], before[2064 + size:stack - 48])
                    self.assertEqual(memory[stack:], before[stack:])
                    self.assertEqual(model.r[1], stack)                 # The stack given back.
                    self.assertLessEqual(model.touched - {1}, {0, *range(3, 13)})
                    self.assertLessEqual(model.vectors, {0})

    def test_without_vectors_the_64_bit_way_with_the_same_arguments(self):
        for name, args, other in (("xo_vmx_copy", (4096, 0, 3), "xo_wide_copy"),
                                  ("xo_vmx_fill", (4096, 3, 0x1234), "xo_wide_fill")):
            memory = self.memory()
            before = bytes(memory)
            model = VectorModel(name, memory, args, msr=0x00009032)
            model.run()
            self.assertEqual(model.went, other)
            self.assertEqual(bytes(memory), before)                     # Nothing written,
            self.assertEqual([model.r[3 + i] & 0xffffffff for i in range(3)], list(args))   # the arguments kept,
            self.assertEqual(model.vectors, set())                      # no vector touched.

    def test_only_these_instructions(self):
        self.assertEqual(sorted(set(re.findall(r"^    ([a-z.]+)", SOURCE, re.M))),
                         ["addi", "andis.", "b", "bdnz", "beqlr", "blr", "bne", "cmplwi", "li", "lvx", "mfmsr", "mtctr",
                          "rlwinm", "stvx", "stw", "stwu"])

    def test_built_with_vectors_alone_and_never_into_the_loader(self):
        build = (ROOT / "scripts/build.py").read_text(encoding="utf-8")
        self.assertIn('"arch/powerpc/vmx.S"', build[build.index("sources = ["):build.index("headers = [")])
        self.assertIn('if source.endswith("vmx.S"): flags = flags + ["-maltivec"]', build)
        loader = build[build.index("loader_sources = ["):build.index("loader_dir =")]
        self.assertNotIn("vmx", loader)
        kernel = build[build.index("def link(name"):build.index("# Programs loaded from the USB key")]
        self.assertEqual(kernel.count("-maltivec"), 1)                  # The C stays -mno-altivec (V1.20.0: the
                                                                        # programs' own part is apart).
        start = (ROOT / "arch/powerpc/start.S").read_text(encoding="utf-8")
        self.assertEqual(start.count("oris 11, 11, 0x0200"), 2)         # Every thread's vector unit on, as libxenon.


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class VectorWordsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        self.rng = random.Random(190)
        self.lib.xo_spread_wide(0, 0)
        self.addCleanup(self.lib.xo_spread_wide, 0, 0)
        self.addCleanup(self.lib.xo_test_wide_fault, 0)
        self.lib.xo_test_wide_reset()

    def aligned(self, words):
        owner = (ctypes.c_uint32 * (words + 32))()
        skip = -ctypes.addressof(owner) % 128 // 4
        array = (ctypes.c_uint32 * words).from_buffer(owner, 4 * skip)
        self.addCleanup(lambda: owner)
        return array

    def test_every_size_and_start(self):
        source = self.aligned(400)
        for i in range(400): source[i] = self.rng.getrandbits(32)
        wrong, blocks = self.lib.xo_test_vmx_wrong(), self.lib.xo_test_vmx_blocks()
        for words in (*range(0, 70), 95, 96, 97, 128, 129, 300):
            for start in (0, 1, 2, 3):
                for origin in (0, 1, 2, 3, 5):
                    target = self.aligned(400)
                    for i in range(400): target[i] = 0x5a5a5a5a
                    at = ctypes.addressof(target) + 4 * (16 + start)
                    self.lib.xo_words_copy(at, ctypes.addressof(source) + 4 * origin, words, 2)
                    expected = [0x5a5a5a5a] * 400
                    expected[16 + start:16 + start + words] = source[origin:origin + words]
                    self.assertEqual(list(target), expected, (words, start, origin))
                self.lib.xo_words_fill(at, words, 0x87654321, 2)
                expected[16 + start:16 + start + words] = [0x87654321] * words
                self.assertEqual(list(target), expected, (words, start))
        self.assertEqual(self.lib.xo_test_vmx_wrong(), wrong)           # Always multiples of 16.
        self.assertGreater(self.lib.xo_test_vmx_blocks(), blocks)

    def test_vectors_where_both_are_alike_to_16_bytes_64_bits_where_to_8(self):
        one, two = self.aligned(400), self.aligned(400)
        a, b = ctypes.addressof(one), ctypes.addressof(two)
        for to, origin, vector_blocks, wide_blocks in ((0, 0, 10, 0), (1, 1, 9, 0), (3, 3, 9, 0), (0, 2, 0, 10),
                                                     (1, 3, 0, 9), (0, 1, 0, 0), (1, 2, 0, 0)):
            vector, wide = self.lib.xo_test_vmx_blocks(), self.lib.xo_test_wide_blocks()
            self.lib.xo_words_copy(b + 4 * to, a + 4 * origin, 320, 2)
            self.assertEqual((self.lib.xo_test_vmx_blocks() - vector, self.lib.xo_test_wide_blocks() - wide),
                             (vector_blocks, wide_blocks), (to, origin))

    def test_the_check_passes_and_sees_each_kind_of_fault(self):
        work = self.aligned(512)
        self.assertEqual(self.lib.xo_wide_check(work, 2), 0)
        for fault in (1, 2, 3):
            self.lib.xo_test_wide_fault(fault)
            self.assertGreater(self.lib.xo_wide_check(work, 2), 0, fault)
        self.lib.xo_test_wide_fault(0)
        self.assertEqual(self.lib.xo_wide_check(work, 2), 0)

    def test_the_way_is_kept_and_said(self):
        for copies, fills, wide, vector in ((0, 0, 0, 0), (1, 1, 3, 0), (2, 2, 3, 3), (2, 1, 3, 1), (1, 2, 3, 2),
                                            (5, 0, 1, 1)):
            self.lib.xo_spread_wide(copies, fills)
            self.assertEqual((self.lib.xo_spread_wide_now(), self.lib.xo_spread_vector_now()), (wide, vector))


class VectorFormTests(unittest.TestCase):
    def test_vectors_only_after_the_64_bit_way_was_found_exact_and_only_where_they_win(self):
        start = function(MAIN, "static void copies_start(void) {")
        self.assertLess(start.index("u32 exact = !copies.checked_wrong;"), start.index("if (exact) copies_vector();"))
        vector = function(MAIN, "static void copies_vector(void) {")
        self.assertLess(vector.index("copies.vector_wrong = xo_wide_check(piece, XO_WIDE_VECTOR);"),
                        vector.index("copies_block("))
        self.assertLess(vector.index("if (copies.vector_wrong) {"), vector.index("copies_block("))
        self.assertIn("copies.vector = xo_wide_better(&copies.vector_ticks[0], &copies.vector_ticks[1], 1)", vector)
        self.assertEqual(vector.count("xo_spread_wide("), 1)
        self.assertIn("xo_spread_limit(4);", vector)                     # The helpers given back.
        self.assertEqual(vector.count("xo_heap_give((void *)piece);"), 2)


# ---------------------------------------------------------------- kernel/smp.c
@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class RestTests(unittest.TestCase):
    EVENTS = ctypes.CFUNCTYPE(ctypes.c_uint32)

    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def rest(self, moves_after, limit, seen=5):
        calls, clock = [0], [1000]

        def events():
            calls[0] += 1
            return seen + (1 if moves_after is not None and calls[0] > moves_after else 0)

        def now():
            clock[0] += 3
            return clock[0] & 0xffffffff
        e, n = self.EVENTS(events), self.EVENTS(now)
        moved = self.lib.xo_smp_rest_main_until(ctypes.cast(e, ctypes.c_void_p), seen, ctypes.cast(n, ctypes.c_void_p),
                                                limit)
        return moved, calls[0], clock[0]

    def test_ends_when_something_comes(self):
        moved, calls, _ = self.rest(4, 1000)
        self.assertEqual((moved, calls), (1, 5))

    def test_ends_when_the_time_is_up(self):
        moved, calls, clock = self.rest(None, 30)
        self.assertEqual(moved, 0)
        self.assertLess(clock - 1000, 30 + 3 * 3)

    def test_something_already_there_ends_it_at_once(self):
        moved, calls, _ = self.rest(0, 1000)
        self.assertEqual((moved, calls), (1, 1))

    def test_the_clock_may_wrap(self):
        calls, clock = [0], [0xfffffff0]
        e = self.EVENTS(lambda: 7)

        def now():
            clock[0] = (clock[0] + 5) & 0xffffffff
            return clock[0]
        n = self.EVENTS(now)
        self.assertEqual(self.lib.xo_smp_rest_main_until(ctypes.cast(e, ctypes.c_void_p), 7,
                                                         ctypes.cast(n, ctypes.c_void_p), 40), 0)
        self.assertLess(clock[0], 0x40)


# ---------------------------------------------------------------- kernel/main.c, by its form
class DeviceFormTests(unittest.TestCase):
    def test_the_table_holds_xells_lines_and_linuxs_numbers(self):
        table = MAIN[MAIN.index("} device_kinds[DEVICES] = {"):]
        table = table[:table.index("};")]
        rows = re.findall(r'\{"([^"]+)", (\w+), (\w+), (\w+), (\w+)\}', table)
        self.assertEqual([(name, line, number, usual) for name, line, number, usual, _ in rows], [
            ("LECTEUR", "1u", "XO_IRQ_DVD", "0x00800489u"), ("USB 0 LENT", "4u", "XO_IRQ_OHCI0", "0x0080048bu"),
            ("USB 0 RAPIDE", "5u", "XO_IRQ_EHCI0", "0x0080048cu"), ("USB 1 LENT", "6u", "XO_IRQ_OHCI1", "0x0080048du"),
            ("USB 1 RAPIDE", "7u", "XO_IRQ_EHCI1", "0x0080048eu"), ("RESEAU CABLE", "10u", "XO_IRQ_ENET", "0x00800493u"),
            ("ECRAN", "DEVICE_NO_LINE", "XO_IRQ_GRAPHICS", "0")])
        irq = (ROOT / "include/irq.h").read_text(encoding="utf-8")
        for name, value in (("OHCI0", "0x2c"), ("EHCI0", "0x30"), ("OHCI1", "0x34"), ("EHCI1", "0x38"), ("ENET", "0x4c"),
                            ("GRAPHICS", "0x58"), ("DVD", "0x24")):
            self.assertIn("#define XO_IRQ_%s %su" % (name, value), irq)
        # Each line's usual value (M74) already names its own number, as Linux's join value does.
        for _, line, number, usual, _ in rows[:-1]:
            value = int(usual[:-1], 16)
            self.assertEqual((value & 0xffff0000, value & 0xff), (0x00800000, 0x80 | {
                "XO_IRQ_DVD": 0x24, "XO_IRQ_OHCI0": 0x2c, "XO_IRQ_EHCI0": 0x30, "XO_IRQ_OHCI1": 0x34,
                "XO_IRQ_EHCI1": 0x38, "XO_IRQ_ENET": 0x4c}[number] // 4))

    def test_joining_checks_the_line_clears_counts_then_joins_then_allows(self):
        join = function(MAIN, "static void device_join(u32 which) {")
        order = ["devices.one[which].line_before = xo_mmio_read32le(at);",
                 "(devices.one[which].line_before & ~BRIDGE_WAITING) != kind->usual",
                 "device_clear(which);", "xo_irq_device_serve(0, kind->number, 1);",
                 "xo_mmio_write32le(BRIDGE_LINES + 4u * kind->line, BRIDGE_TO_THREAD_0 | (kind->number / 4u));",
                 "device_allow(which, 1);"]
        places = [join.index(text) for text in order]
        self.assertEqual(places, sorted(places))
        self.assertEqual(join.count("xo_mmio_write"), 1)                # The line, nothing else of the bridge.
        self.assertLess(join.index("xo_dvd_status() == DEVICE_ABSENT"), join.index("device_clear(which);"))
        self.assertLess(join.index("!xo_enet_started()"), join.index("device_clear(which);"))

    def test_letting_go_forbids_first_and_gives_the_line_back_its_very_value(self):
        leave = function(MAIN, "static void device_leave(u32 which, u32 why) {")
        order = ["device_allow(which, 0);", "xo_mmio_write32le(at, devices.one[which].line_before);",
                 "timebase_low() - begin < XO_TIMEBASE_HZ / 100u", "xo_irq_device_serve(0, kind->number, 0);"]
        places = [leave.index(text) for text in order]
        self.assertEqual(places, sorted(places))

    def test_the_service_joins_them_and_lets_them_go(self):
        stop = function(MAIN, "static void smcserve_stop(u32 why) {")
        self.assertLess(stop.index("IRQ_PRIORITY, 0, IRQ_NONE"), stop.index("devices_leave_all(DEVICE_LEFT_SERVICE);"))
        start = function(MAIN, "static void smcserve_start(void) {")
        self.assertLess(start.index("smcserve.on = 1;"), start.index("devices.pending = devices.wanted;"))
        self.assertNotIn("devices_join(", start)                        # Never there: from the main loop only.
        turn = function(MAIN, "static void smcserve_turn(void) {")
        self.assertLess(turn.index("u32 asked = devices_turn();"), turn.index("&& !asked) return;"))
        self.assertLess(turn.index("u32 asked = devices_turn();"), turn.index("IRQ_PRIORITY, 0, IRQ_ALL_IN"))
        # Joined from the main loop, never inside a driver's wait or with a program open.
        self.assertEqual(MAIN.count("devices_join();"), 1)
        self.assertIn("if (devices.pending && !action && !loop.working && !programs_open()) {\n            devices_join();",
                      MAIN)
        step = function(MAIN, "static void step(void) {")
        self.assertNotIn("devices_join", step)
        interrupt = function(MAIN, "void xo_interrupt(u32 vector, u32 *frame) {")
        self.assertIn("|| xo_irq_devices_served(thread))) {", interrupt)

    def test_the_guards(self):
        turn = function(MAIN, "static u32 devices_turn(void) {")
        self.assertLess(turn.index("device_clear(i);"), turn.index("device_leave(i, DEVICE_LEFT_STORM);"))
        self.assertIn("devices.one[i].in_second > device_kinds[i].per_second", turn)
        self.assertIn("count > DEVICE_DISC_PER * (xo_dvd_packets() - devices.one[i].packets_at) + DEVICE_DISC_SLACK", turn)
        join = function(MAIN, "static void devices_join(void) {")
        self.assertIn("count < DEVICE_SCREEN_LEAST || count > DEVICE_SCREEN_MOST", join)
        self.assertIn("XO_TIMEBASE_HZ / 10u", join)                     # A tenth of a second, no more.
        self.assertIn("#define DEVICE_SCREEN_LEAST 3u", MAIN)
        self.assertIn("#define DEVICE_SCREEN_MOST 12u", MAIN)

    def test_the_images_wait_for_the_blank_only_once_it_was_checked(self):
        wait = function(MAIN, "static void present_wait(void) {")
        self.assertIn("u32 found = screen_served() ? screen_blank_wait() : xo_gpu_wait_blank(timebase_low, XO_TIMEBASE_HZ / 25u);",
                      wait)
        self.assertIn("static u32 screen_served(void) { return devices.one[DEVICE_SCREEN].on == 1u; }", MAIN)
        blank = function(MAIN, "static u32 screen_blank_wait(void) {")
        self.assertLess(blank.index("if (xo_gpu_in_blank()) return 1;"), blank.index("u32 seen = screen_blanks();"))
        self.assertLess(blank.index("u32 seen = screen_blanks();"), blank.index("smcserve_turn();"))
        self.assertIn("XO_TIMEBASE_HZ / 25u", blank)

    def test_thread_0_rests_until_something_comes_only_while_devices_are_served(self):
        self.assertIn("else if (devices.joined && xo_smp_rest_on()) devices_rest();", MAIN)
        rest = function(MAIN, "static void devices_rest(void) {")
        self.assertIn("XO_TIMEBASE_HZ / 1000u", rest)                    # The pad's pace at most.

    def test_the_switch_never_from_the_pc_and_kept_in_version_4(self):
        setting = function(MAIN, "static void devices_setting(void) {")
        self.assertLess(setting.index("if (loop.remote_until) {"), setting.index("devices.wanted = xo_menu_devices_wanted();"))
        self.assertIn("#define SETTINGS_OLD 39u", MAIN)                      # V1.29.0: version 6, after it (V1.72.0: 12, the emulators after).
        save = function(MAIN, "static void settings_write(u32 quiet) {")
        self.assertIn("'X', 'O', 'U', 'I', 14u,", save)                    # V1.29.0: version 6 (V1.51.0: 8; V1.52.0: 9).
        self.assertIn("(u8)devices_wanted_get(), (u8)hd_wanted, (u8)xo_menu_net_boot(),\n", save)
        load = function(MAIN, "static void settings_load(void) {")
        self.assertIn("(data[4] == 3u && length >= 10u)", load)          # Version 3 still read.
        self.assertIn("if (data[4] >= 4u) devices_wanted_set(data[10] != 0);", load)
        self.assertIn("} devices = {.wanted = 1u};", MAIN)                # On unless the key says otherwise.
        essai = (ROOT / "scripts/essai.py").read_text(encoding="utf-8")
        self.assertIn('"INTERRUPTIONS DES APPAREILS",', essai)               # V1.14.0: the resolution's rows after it.

    def test_only_the_decided_registers(self):
        gpu = (ROOT / "kernel/gpu.c").read_text(encoding="utf-8")
        self.assertIn("#define GPU_INT_MASK 0x6540u", gpu)
        self.assertIn("#define GPU_BLANK_ACK 0x10u", gpu)
        self.assertEqual(len(re.findall(r"xo_mmio_write32be\(GPU_BASE \+ GPU_(INT_MASK|BLANK_STATUS)", gpu)), 2)
        self.assertNotIn("0xed0", gpu.lower())
        enet = (ROOT / "kernel/enet.c").read_text(encoding="utf-8")
        self.assertIn("#define ENET_IRQS 0x00010054u", enet)
        usb = (ROOT / "kernel/usb.c").read_text(encoding="utf-8")
        self.assertIn("#define OHCI_IRQS 0x80000012u", usb)
        ehci = (ROOT / "kernel/ehci.c").read_text(encoding="utf-8")
        self.assertIn("#define EHCI_IRQS 0x33u", ehci)
        # The sound has no interrupt (Linux's snd-xenon never gets one): nothing of it here.
        self.assertNotIn("XO_IRQ_AUDIO", (ROOT / "include/irq.h").read_text(encoding="utf-8"))


# ---------------------------------------------------------------- the tray's button, the switch
class TrayGoneTests(unittest.TestCase):
    def test_no_tray_packet_no_button(self):
        dvd = (ROOT / "kernel/dvd.c").read_text(encoding="utf-8")
        self.assertNotIn("0x1b", dvd)
        self.assertNotIn("xo_dvd_tray", dvd)
        files = (ROOT / "kernel/files.c").read_text(encoding="utf-8")
        self.assertNotIn("TIROIR\"", files.replace("LE TIROIR A BOUGE", ""))
        self.assertNotIn("Tiroir", files)
        self.assertNotIn("DISC_TRAY", (ROOT / "include/menu.h").read_text(encoding="utf-8"))
        self.assertNotIn("xo_disk_tray_toggle", (ROOT / "kernel/disk.c").read_text(encoding="utf-8"))
        self.assertNotIn("disc_tray", MAIN)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class SwitchTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        s, c = snapshot(1280, 720, 1280), Config()
        self.assertEqual(self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)), 0)
        self.buf = (ctypes.c_uint32 * (c.bytes // 4))()
        self.assertEqual(self.lib.xo_console_init(ctypes.byref(c), self.buf, c.bytes, BACKGROUND), 0)
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write), DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        self.info = MenuInfo(0, 0x1000, 0, c)
        self.lib.xo_menu_start(ctypes.byref(self.info))
        self.lib.xo_menu_set_devices(1, 0)
        self.addCleanup(self.lib.xo_menu_set_devices, 1, 0)

    def lines(self):
        return [line for line in screen_text(self.lib)[:-1] if line]

    def press(self, buttons=0):
        state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
        action = self.lib.xo_menu_input(ctypes.byref(state))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))
        return action

    def test_the_row_of_avance(self):
        menu_goto(self.press, self.lines, "AVANCE")
        self.press(A)
        self.assertEqual(self.lines()[0], "AVANCE")
        self.lib.xo_menu_set_devices(1, 6)
        self.assertIn("  INTERRUPTIONS DES APPAREILS : OUI (6 RELIES)", self.lines())
        for _ in range(3):
            self.press(DOWN)
        self.assertIn("> INTERRUPTIONS DES APPAREILS : OUI (6 RELIES)", self.lines())
        self.assertEqual(self.press(A), action_number("XO_ACTION_DEVICE_IRQ"))
        self.assertEqual(self.lib.xo_menu_devices_wanted(), 0)            # The caller lets them go and keeps it.
        self.assertIn("> INTERRUPTIONS DES APPAREILS : NON", self.lines())
        self.assertEqual(self.press(A), action_number("XO_ACTION_DEVICE_IRQ"))
        self.assertEqual(self.lib.xo_menu_devices_wanted(), 1)
        self.assertEqual(self.press(B), 0)


if __name__ == "__main__":
    unittest.main()

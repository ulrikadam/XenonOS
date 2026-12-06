"""Memory copied and filled eight bytes at a time (kernel/words.c,
arch/powerpc/wide.S).

The C part runs as it is, with a PC stand-in for the two assembler
functions that also counts their blocks and refuses a wrong address. The
assembler itself is followed instruction by instruction by the small model
below, which knows just what those two functions use. Neither says
anything of the speed, nor of the real processor: the console's page does
both.
"""
import ctypes
import os
import random
import re
import unittest
from pathlib import Path

from native_video import load_renderer

ROOT = Path(__file__).resolve().parents[1]
SOURCE = re.sub(r"/\*.*?\*/", "", (ROOT / "arch/powerpc/wide.S").read_text(encoding="utf-8"), flags=re.S)
MASK = (1 << 64) - 1
GUARD = 16


class Model:
    """The instructions of one function, on big-endian memory."""

    def __init__(self, name, memory, registers):
        body = SOURCE[SOURCE.index("\n%s:" % name) + len(name) + 2:SOURCE.index(".size %s," % name)]
        self.code, self.labels = [], {}
        for line in body.split("\n"):
            line = line.strip()
            if not line: continue
            if line.endswith(":"): self.labels[line[:-1]] = len(self.code)
            else: self.code.append(line)
        self.memory, self.r = memory, [0xbad0000000000000 + i for i in range(32)]
        self.start = list(self.r)
        # The high half of what C hands over is whatever was there: never to be trusted.
        for i, value in enumerate(registers): self.r[3 + i] = 0xdeadbeef00000000 | value
        self.ctr, self.zero, self.touched = 0, False, set()

    def place(self, operand):
        offset, base = re.fullmatch(r"(\d+)\((\d+)\)", operand).groups()
        address = (self.r[int(base)] + int(offset)) & 0xffffffff        # 32-bit mode.
        assert address % 8 == 0 and address + 8 <= len(self.memory), hex(address)
        return address

    def set(self, register, value):
        self.r[register] = value & MASK
        self.touched.add(register)

    def run(self):
        pc = steps = 0
        while True:
            steps += 1
            assert steps < 200000, "endless"
            op, _, rest = self.code[pc].partition(" ")
            a = [x.strip() for x in rest.split(",")] if rest else []
            pc += 1
            if op == "ld":
                at = self.place(a[1])
                self.set(int(a[0]), int.from_bytes(self.memory[at:at + 8], "big"))
            elif op == "std":
                at = self.place(a[1])
                self.memory[at:at + 8] = self.r[int(a[0])].to_bytes(8, "big")
            elif op == "addi":
                self.set(int(a[0]), self.r[int(a[1])] + int(a[2]))
            elif op == "cmplwi":
                self.zero = (self.r[int(a[0])] & 0xffffffff) == int(a[1])
            elif op == "mtctr":
                self.ctr = self.r[int(a[0])]
            elif op == "rldimi":
                assert a == ["5", "5", "32", "0"]
                low = self.r[5] & 0xffffffff
                self.set(5, low << 32 | low)
            elif op == "beqlr":
                if self.zero: return
            elif op == "bdnz":
                self.ctr = (self.ctr - 1) & MASK
                if self.ctr & 0xffffffff: pc = self.labels[a[0][:-1]]
            elif op == "blr":
                return
            else:
                raise AssertionError("instruction not known: " + op)


class AssemblerTests(unittest.TestCase):
    def memory(self, seed=64):
        return bytearray(random.Random(seed).randbytes(8192))

    def test_a_copy_moves_whole_blocks_and_nothing_else(self):
        for blocks in (0, 1, 2, 7, 16):
            memory = self.memory()
            before, size = bytes(memory), 128 * blocks
            model = Model("xo_wide_copy", memory, (4096 + 8, 24, blocks))
            model.run()
            self.assertEqual(memory[4104:4104 + size], before[24:24 + size])
            self.assertEqual(memory[:4104], before[:4104])
            self.assertEqual(memory[4104 + size:], before[4104 + size:])
            self.assertLessEqual(model.touched, {0, *range(3, 13)})     # Only what a function may change.

    def test_a_fill_writes_the_value_in_every_word_and_nothing_else(self):
        for blocks in (0, 1, 3, 16):
            for value in (0, 0x12345678, 0xffffffff, 0x80000001):
                memory = self.memory()
                before, size = bytes(memory), 128 * blocks
                model = Model("xo_wide_fill", memory, (2048 + 8, blocks, value))
                model.run()
                self.assertEqual(memory[2056:2056 + size], value.to_bytes(4, "big") * (size // 4))
                self.assertEqual(memory[:2056], before[:2056])
                self.assertEqual(memory[2056 + size:], before[2056 + size:])
                self.assertLessEqual(model.touched, {0, *range(3, 13)})

    def test_the_stack_and_the_processor_s_own_registers_are_left_alone(self):
        self.assertEqual(sorted(set(re.findall(r"^    ([a-z]+)", SOURCE, re.M))),
                         ["addi", "bdnz", "beqlr", "blr", "cmplwi", "ld", "mtctr", "rldimi", "std"])

    def test_an_interrupt_keeps_the_registers_whole(self):
        """What these functions need of arch/powerpc/cpu.S: r0 and r3 to r12
        and CTR are saved and put back on 64 bits."""
        cpu = (ROOT / "arch/powerpc/cpu.S").read_text(encoding="utf-8")
        entry = cpu[cpu.index("\nxo_interrupt_entry:"):cpu.index(".size xo_interrupt_entry")]
        for register in (0, *range(5, 13)):
            self.assertIn("std %d, %d(4)" % (register, 8 * register), entry)
            self.assertIn("ld %d, %d(4)" % (register, 8 * register), entry)
        for register, scratch in ((3, 272), (4, 273)):              # Kept in a scratch register first.
            self.assertRegex(entry, r"mfspr 0, %d\n\s*std 0, %d\(4\)" % (scratch, 8 * register))
        self.assertIn("ld 3, 24(4)", entry)
        self.assertIn("ld 4, 32(4)", entry)
        self.assertRegex(entry, r"mfctr 0\n\s*std 0, 264\(4\)")
        self.assertRegex(entry, r"ld 0, 264\(4\)\n\s*mtctr 0")

    def test_a_missing_translation_keeps_the_registers_whole(self):
        """The same for arch/powerpc/vm_entry.S, which may run between any two
        of these loads and stores: what it uses is saved and put back on 64
        bits, and nothing in it touches another register of theirs."""
        entry = (ROOT / "arch/powerpc/vm_entry.S").read_text(encoding="utf-8")
        miss = entry[entry.index("\nxo_vm_miss:"):entry.index(".size xo_vm_miss")]
        back = miss[miss.index("\nexcept_return:"):]
        for register, offset in ((2, 0), (5, 8), (6, 16), (15, 24)):
            self.assertIn("std %d, %d(4)" % (register, offset), miss)
            self.assertIn("ld %d, %d(4)" % (register, offset), back)
        self.assertIn("mfspr 3, 272", back)
        self.assertIn("mfspr 4, 273", back)
        lines = (ROOT / "arch/powerpc/vm_libxenon.inc").read_text(encoding="utf-8")
        lines = re.sub(r"/\*.*?\*/", "", lines, flags=re.S)
        used = set()
        for name in ("XO_VM_CODE", "XO_VM_DATA", "XO_VM_USER"):
            macro = lines[lines.index(".macro " + name):]
            macro = macro[:macro.index(".endm")]
            self.assertNotRegex(macro, r"mtctr|bdnz|mtlr")
            used |= {int(r) for r in re.findall(r"%r(\d+)", macro)}
        self.assertLessEqual(used, {2, 3, 4, 5, 6, 15})
        self.assertNotRegex(miss, r"mtctr|bdnz|mtlr")


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class WordsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        self.rng = random.Random(61)
        self.lib.xo_spread_wide(0, 0)
        self.addCleanup(self.lib.xo_spread_wide, 0, 0)
        self.lib.xo_test_wide_reset()

    def aligned(self, words):
        """Words that start on a multiple of 128 bytes; the owner is kept alive with them."""
        owner = (ctypes.c_uint32 * (words + 32))()
        skip = -ctypes.addressof(owner) % 128 // 4
        return (ctypes.c_uint32 * words).from_buffer(owner, 4 * skip)

    def test_every_size_and_start_both_ways(self):
        source = self.aligned(400)
        for i in range(400): source[i] = self.rng.getrandbits(32)
        for wide in (0, 1):
            for words in (*range(0, 70), 95, 96, 97, 128, 129, 300):
                for start in (0, 1, 2, 3):
                    for origin in (0, 1, 2):
                        target = self.aligned(400)
                        for i in range(400): target[i] = 0x5a5a5a5a
                        at = ctypes.addressof(target) + 4 * (GUARD + start)
                        self.lib.xo_words_copy(at, ctypes.addressof(source) + 4 * origin, words, wide)
                        expected = [0x5a5a5a5a] * 400
                        expected[GUARD + start:GUARD + start + words] = source[origin:origin + words]
                        self.assertEqual(list(target), expected, (wide, words, start, origin))
                    self.lib.xo_words_fill(at, words, 0x87654321, wide)
                    expected[GUARD + start:GUARD + start + words] = [0x87654321] * words
                    self.assertEqual(list(target), expected, (wide, words, start))
        self.assertEqual(self.lib.xo_test_wide_wrong(), 0)          # Always multiples of 8.
        self.assertGreater(self.lib.xo_test_wide_blocks(), 0)

    def test_blocks_are_used_where_the_addresses_allow_it_only(self):
        one, two = self.aligned(400), self.aligned(400)
        a, b = ctypes.addressof(one), ctypes.addressof(two)
        for to, origin, words, wide, blocks in ((0, 0, 320, 1, 10), (0, 0, 319, 1, 9), (1, 1, 321, 1, 10),
                                                (1, 1, 320, 1, 9), (0, 1, 320, 1, 0), (1, 0, 320, 1, 0),
                                                (1, 3, 321, 1, 10), (0, 0, 31, 1, 0), (0, 0, 320, 0, 0)):
            self.lib.xo_test_wide_reset()
            self.lib.xo_words_copy(a + 4 * to, b + 4 * origin, words, wide)
            self.assertEqual(self.lib.xo_test_wide_blocks(), blocks, (to, origin, words, wide))
        for to, words, wide, blocks in ((0, 320, 1, 10), (1, 320, 1, 9), (1, 321, 1, 10), (0, 320, 0, 0)):
            self.lib.xo_test_wide_reset()
            self.lib.xo_words_fill(a + 4 * to, words, 7, wide)
            self.assertEqual(self.lib.xo_test_wide_blocks(), blocks, (to, words, wide))

    def test_words_that_differ_are_counted(self):
        words = self.aligned(64)
        self.assertEqual(self.lib.xo_words_not(words, 64, 0), 0)
        words[0] = words[63] = 1
        self.assertEqual([self.lib.xo_words_not(words, n, 0) for n in (0, 1, 63, 64)], [0, 1, 1, 2])
        self.assertEqual(self.lib.xo_words_not(words, 64, 1), 62)

    def test_the_console_s_check_passes_and_sees_each_kind_of_fault(self):
        work = self.aligned(512 + 2 * GUARD)
        for i in range(len(work)): work[i] = 0x5a5a5a5a
        at = ctypes.addressof(work) + 4 * 2 * GUARD                 # Still a multiple of 128.
        self.assertEqual(at % 128, 0)
        work = (ctypes.c_uint32 * 512).from_address(at)
        self.assertEqual(self.lib.xo_wide_check(work, 1), 0)
        self.assertGreater(self.lib.xo_test_wide_blocks(), 1000)
        for fault in (1, 2, 3):                                     # A word wrong, one written too far, one block missing.
            self.lib.xo_test_wide_fault(fault)
            self.assertGreater(self.lib.xo_wide_check(work, 1), 0, fault)
        self.lib.xo_test_wide_reset()
        self.assertEqual(self.lib.xo_wide_check(work, 1), 0)

    def test_the_new_way_is_kept_only_when_it_is_worth_it(self):
        def better(old, new):
            kind = ctypes.c_uint32 * len(old)
            return self.lib.xo_wide_better(kind(*old), kind(*new), len(old))
        self.assertEqual(better([1000, 1000], [500, 500]), 1)
        self.assertEqual(better([1000, 1000], [950, 1000]), 1)      # 5 % better once, the same otherwise.
        self.assertEqual(better([1000, 1000], [950, 1020]), 1)      # 2 % worse elsewhere is let through,
        self.assertEqual(better([1000, 1000], [500, 1021]), 0)      # but not more,
        self.assertEqual(better([1000, 1000], [1021, 500]), 0)      # wherever it is.
        self.assertEqual(better([1000, 1000], [951, 951]), 0)       # Not enough to be worth it.
        self.assertEqual(better([1000, 1000], [1000, 1000]), 0)
        self.assertEqual(better([0, 1000], [0, 500]), 0)            # A clock that does not move.
        self.assertEqual(better([1000, 1000], [0, 500]), 0)
        self.assertEqual(better([0xffffffff] * 2, [0x7fffffff] * 2), 1)
        self.assertEqual(better([0x7fffffff] * 2, [0xffffffff] * 2), 0)
        self.assertEqual(better([], []), 0)

    # ---- shared between threads
    def test_the_shared_copies_take_the_way_chosen_for_each(self):
        self.lib.xo_smp_start()
        for thread in range(1, 6): self.lib.xo_smp_arrive(thread)
        self.lib.xo_spread_limit(4)
        words = 0x30000 + 61
        source, target = self.aligned(words), self.aligned(words + 8)
        for i in range(0, words, 7): source[i] = self.rng.getrandbits(32)
        self.assertEqual(self.lib.xo_spread_wide_now(), 0)          # Off at the start.
        for copies, fills in ((0, 0), (1, 0), (0, 1), (1, 1)):
            self.lib.xo_spread_wide(copies, fills)
            self.assertEqual(self.lib.xo_spread_wide_now(), copies | fills << 1)
            self.lib.xo_test_wide_reset()
            self.lib.xo_spread_copy(target, source, words)
            self.assertEqual((self.lib.xo_test_wide_blocks() > 0, self.lib.xo_spread_last()), (bool(copies), 5))
            self.assertEqual(target[:words], source[:words])
            self.lib.xo_test_wide_reset()
            self.lib.xo_spread_fill(target, words, 0xabcdef01)
            self.assertEqual(self.lib.xo_test_wide_blocks() > 0, bool(fills))
            self.assertEqual(self.lib.xo_words_not(target, words, 0xabcdef01), 0)
            self.assertEqual(target[words:], [0] * 8)
        self.assertEqual(self.lib.xo_test_wide_wrong(), 0)


class PageTests(unittest.TestCase):
    def test_nothing_switches_the_new_way_on_before_it_was_measured_exact(self):
        """kernel/main.c is not built for the PC: its form only."""
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        trial = main[main.index("static void copies_trial(void) {"):]
        trial = trial[:trial.index("static void copies_line(")]
        self.assertLess(trial.index("xo_wide_check("), trial.index("xo_wide_better("))
        self.assertRegex(trial, r"copies\.good = copies\.wrong \? 0 :")
        self.assertIn("xo_spread_limit(4);", trial)                 # Every thread again afterwards.
        # Words found wrong are not forgotten by a trial that could not run.
        self.assertEqual(trial.count("copies.wrong = 0;"), 1)
        self.assertLess(trial.index("if (!piece) {"), trial.index("copies.wrong = 0;"))
        self.assertLess(trial.index("copies.wrong = 0;"), trial.index("copies.wrong = xo_wide_check("))
        self.assertEqual(trial.count("xo_heap_take("), trial.count("xo_heap_give("))
        for call in re.findall(r"xo_spread_wide\(([^)]*)\)", main):
            self.assertIn(call, ("wide, wide", "copies.good & 1u, copies.good >> 1", "0, 0", "exact, exact",
                                 # V1.9.0: the vector unit's way, only once measured exact and faster (test_v190.py).
                                 "copies.vector & 1u ? XO_WIDE_VECTOR : XO_WIDE_64, "
                                 "copies.vector & 2u ? XO_WIDE_VECTOR : XO_WIDE_64"))

    def test_the_new_way_comes_on_at_power_on_only_once_checked(self):
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        start = main[main.index("static void copies_start(void) {"):]
        start = start[:start.index("\n}\n")]
        self.assertEqual(start.count("xo_spread_wide("), 2)
        self.assertLess(start.index("xo_spread_wide(0, 0);"), start.index("if (copies.wrong) {"))
        self.assertLess(start.index("if (copies.wrong) {"), start.index("xo_wide_check("))
        self.assertLess(start.index("xo_wide_check("), start.index("u32 exact = !copies.checked_wrong;"))
        self.assertLess(start.index("u32 exact = !copies.checked_wrong;"), start.index("xo_spread_wide(exact, exact);"))
        self.assertEqual((start.count("xo_heap_take("), start.count("xo_heap_give(")), (1, 1))
        self.assertEqual(main.count("xo_spread_wide(exact, exact);"), 1)
        # After the report screen, the menu and the distributor; before the loop.
        boot = main[main.index("void kernel_main(u32 dtb"):]
        order = [boot.index(text) for text in ("vectors_install();", "xo_menu_start(&info);", "reserve_boot();",
                                               "zones_boot();", "copies_start();", "for (;;) {")]
        self.assertEqual(order, sorted(order))

    def test_the_page_s_lines_fit_the_screen(self):
        """64 columns on the user's screen: M61 cut one of its lines."""
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        page = main[main.index("static void copies_line("):main.index("static void sleep_test(void) {\n    sleep_toggle")]
        texts = re.findall(r'"((?:[^"\\]|\\.)*)"', page)
        self.assertGreater(len(texts), 20)
        for text in texts:
            for line in text.split("\\n"): self.assertLessEqual(len(line), 62, line)


if __name__ == "__main__":
    unittest.main()

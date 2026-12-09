"""Address translation and programs without rights (docs/PROTECTION.md).

What switches translation on is libxenon's own assembler text, carried into
arch/powerpc/vm_libxenon.inc by scripts/vm_from_libxenon.py. That script also
runs libxenon's reload lines through a small interpreter and keeps what they
compute in tests/vm_golden.json. Here:

- the carried text is checked against its hash, line by line against what
  the assembler is given;
- kernel/vm.c, which states the same arithmetic in C, must give the same
  three values for every case, for the segments and for the user pages;
- the tables, the user pages and the routine of the trial are run on the
  PC; the checks of what a program hands over are in tests/test_user.py.

What this does not prove: anything about the processor. The assembler file
is not run here, and neither is translation nor the problem state.
"""
import ctypes
import json
import os
import re
import unittest
from pathlib import Path

from native_video import OfProgram, load_renderer

ROOT = Path(__file__).resolve().parents[1]
GOLDEN = json.loads((ROOT / "tests/vm_golden.json").read_text(encoding="utf-8"))
LIBXENON_SHA256 = "595d3c4719515cbb43b6b130cb63515cdb2a1425f860908671e661ec20005725"
INC = (ROOT / "arch/powerpc/vm_libxenon.inc").read_text(encoding="utf-8")
ENTRY = (ROOT / "arch/powerpc/vm_entry.S").read_text(encoding="utf-8")
MMIO = (ROOT / "arch/powerpc/mmio.S").read_text(encoding="utf-8")
PROGRAM_PAGES = ("mfspr %r5, 1023; rldicl %r5, %r5, 0, 61; sldi %r5, %r5, 2; addis %r5, %r5, xo_vm_program@ha; "
                 "lwz %r5, xo_vm_program@l(%r5); rldicl %r5, %r5, 0, 63; sldi %r5, %r5, 14; add %r4, %r4, %r5; "
                 "addis %r4, %r4, xo_vm_user_pages@ha")
THREAD_TABLE = ("mfspr %r5, 1023; rldicl %r5, %r5, 0, 61; sldi %r5, %r5, 6; add %r4, %r4, %r5; "
                "addis %r4, %r4, xo_vm_tables@ha")
USER_BASE, APP_BASE, APP_END, SHIFT = 0x30000000, 0x00400000, 0x00800000, 0x30000000


def macros():
    """{name: [(libxenon's line, the line given to the assembler)]}"""
    found = {}
    for name, body in re.findall(r"\.macro XO_VM_(\w+)\n(.*?)\.endm", INC, re.S):
        lines = body.split("\n")[:-1]
        assert len(lines) % 2 == 0
        found[name] = [(lines[i][3:-3], lines[i + 1]) for i in range(0, len(lines), 2)]
        assert all(lines[i].startswith("/* ") and lines[i].endswith(" */") for i in range(0, len(lines), 2))
    return found


def part(name):
    """One function of arch/powerpc/vm_entry.S, without its remarks."""
    text = ENTRY[ENTRY.index("\n%s:" % name):ENTRY.index(".size %s," % name)]
    return re.sub(r"/\*.*?\*/", "", text, flags=re.S)


class Load(ctypes.Structure):
    _fields_ = [("index", ctypes.c_uint32 * 2), ("rpn", ctypes.c_uint32 * 2), ("vpn", ctypes.c_uint32 * 2)]


class Walk(ctypes.Structure):
    _fields_ = [("places", ctypes.c_uint32), ("read", ctypes.c_void_p * 8), ("scratch", ctypes.c_void_p),
                ("scratch_words", ctypes.c_uint32), ("stride_words", ctypes.c_uint32)]


class CarriedTextTests(unittest.TestCase):
    def test_the_golden_file_is_of_the_text_expected(self):
        self.assertEqual(GOLDEN["libxenon_sha256"], LIBXENON_SHA256)
        self.assertIn(LIBXENON_SHA256, INC)

    def test_six_pieces(self):
        self.assertEqual(sorted(macros()), ["CODE", "DATA", "SLB", "SOFT", "TLB", "USER"])

    def test_each_line_is_given_to_the_assembler_as_libxenon_wrote_it(self):
        """But for its trailing remark, the lines that name its tables, and
        "tlbiel", which this assembler only takes as a word."""
        different = []
        for name, lines in macros().items():
            for theirs, given in lines:
                plain = re.sub(r"\s*//.*$", "", theirs).strip()
                # A remark of libxenon's inside the line was rewritten with brackets in ours.
                if plain.replace("(", "/*").replace(")", "*/") == given.strip() or plain == given.strip(): continue
                different.append((name, plain, given.strip()))
        self.assertEqual(sorted(different), sorted([
            ("CODE", "addis %r4, %r4, pagetable@ha - 0x80000000", THREAD_TABLE),
            ("CODE", "lwz %r4, pagetable@l(%r4)", "lwz %r4, xo_vm_tables@l(%r4)"),
            ("DATA", "addis %r4, %r4, pagetable@h - 0x80000000", THREAD_TABLE),
            ("DATA", "lwz %r4, pagetable@l(%r4) ( load physical addr & attribs )", "lwz %r4, xo_vm_tables@l(%r4)"),
            ("USER", "addis %r4, %r4, userpagetable@ha - 0x80000000", PROGRAM_PAGES),
            ("USER", "lwz %r4, userpagetable@l(%r4)", "lwz %r4, xo_vm_user_pages@l(%r4)"),
            ("TLB", "tlbiel  %r3, 0", ".long 0x7c001a24"),
            ("TLB", "tlbiel  %r3, 1", ".long 0x7c201a24"),
        ]))

    def test_r5_is_free_where_the_thread_s_table_is_found(self):
        """Our line uses r5 to find the calling thread's table: libxenon's
        lines must set r5 afterwards before they read it."""
        for name in ("CODE", "DATA"):
            given = [g.strip() for _, g in macros()[name]]
            after = given[given.index(THREAD_TABLE) + 1:]
            first = next(line for line in after if re.search(r"%r5\b", line))
            self.assertRegex(first, r"^rldicr %r5, %r4,")           # Written, not read.
        given = [g.strip() for _, g in macros()["USER"]]            # The same where the program's pages are found.
        at = given.index(PROGRAM_PAGES)
        self.assertFalse([line for line in given[:at] if re.search(r"%r5\b", line)])
        first = next(line for line in given[at + 1:] if re.search(r"%r5\b", line))
        self.assertRegex(first, r"^rldicl %r5,%r4,")
        self.assertEqual(given[at + 1], "lwz %r4, xo_vm_user_pages@l(%r4)")

    def test_the_pages_looked_at_are_those_of_the_thread_s_program(self):
        """Our own line, followed instruction by instruction."""
        for thread in range(8):
            for word in (0, 1, 2, 3, 0xffffffff):                   # What xo_vm_program holds for that thread.
                for index in (0, 4, 4 * 4095):                      # Where libxenon's lines are in a table.
                    r4, r5 = index, 0xdeadbeefdeadbeef
                    for step in PROGRAM_PAGES.split("; "):
                        if step == "mfspr %r5, 1023": r5 = thread
                        elif step == "rldicl %r5, %r5, 0, 61": r5 &= 7
                        elif step == "sldi %r5, %r5, 2": r5 <<= 2
                        elif step == "addis %r5, %r5, xo_vm_program@ha": self.assertEqual(r5, 4 * thread)
                        elif step == "lwz %r5, xo_vm_program@l(%r5)": r5 = word
                        elif step == "rldicl %r5, %r5, 0, 63": r5 &= 1
                        elif step == "sldi %r5, %r5, 14": r5 <<= 14
                        elif step == "add %r4, %r4, %r5": r4 += r5
                        else: self.assertEqual(step, "addis %r4, %r4, xo_vm_user_pages@ha")
                    self.assertEqual(r4, (word & 1) * 4096 * 4 + index)     # Never past the second table.

    def test_the_processor_registers_named_are_libxenon_s(self):
        self.assertEqual(GOLDEN["sprs"], {"PpeTlbIndexHint": 946, "PpeTlbIndex": 947, "PpeTlbVpn": 948,
                                           "PpeTlbRpn": 949, "hid6": 1017, "lpcr": 318, "lpidr": 319})
        for name, value in GOLDEN["sprs"].items():
            self.assertIn("#define %s %d\n" % (name, value), INC)

    def test_what_the_kernel_writes_around_names_no_other_register(self):
        """Outside libxenon's pieces, arch/powerpc/vm_entry.S moves only the
        machine state, the two scratch registers of exceptions, and what
        libxenon's pieces changed, to put it back."""
        code = re.sub(r"/\*.*?\*/", "", ENTRY, flags=re.S)
        moved = set(re.findall(r"\bm[tf]spr\s+(?:(?:\d+|\\register),\s*)?(\w+)", code))
        # 272 and 273: the two scratch registers of exceptions; 1023: which thread this is (read).
        self.assertEqual(moved, {"lpcr", "hid6", "lpidr", "272", "273", "1023", "3", "4"})
        self.assertEqual(re.findall(r"mtspr\s+1023", code), [])
        self.assertNotIn("hid1", code.lower())
        self.assertNotIn("1009", code)
        for name, times in (("SLB", 2), ("SOFT", 2), ("CODE", 1), ("DATA", 1), ("USER", 1), ("TLB", 5)):
            self.assertEqual(len(re.findall(r"^\s*XO_VM_%s\s*$" % name, code, re.M)), times, name)

    def test_everything_changed_is_put_back(self):
        """Each register kept before libxenon's lines is written back, from the
        same place, by the function that undoes it."""
        for on, off in (("xo_vm_enter", "xo_vm_leave"), ("xo_vm_setup", "xo_vm_restore")):
            enter, leave = part(on), part(off)
            for name in ("lpcr", "hid6", "lpidr"):
                kept = re.search(r"mfspr 5, %s\n\s*std 5, (\d+)\(8\)" % name, enter[:enter.index("XO_VM_SLB")])
                self.assertIsNotNone(kept, (on, name))
                self.assertRegex(leave, r"ld 5, %s\(8\)\n\s*mtspr %s, 5" % (kept.group(1), name))
            self.assertIn("slbia", leave)
            self.assertIn("XO_VM_TLB", leave)
        leave = part("xo_vm_leave")
        self.assertLess(leave.index("rfid"), leave.index("\n1:"))       # Translation off first.
        self.assertNotIn("rfid", part("xo_vm_setup") + part("xo_vm_restore"))

    def test_the_trial_is_an_entry_and_a_leave(self):
        trial = part("xo_vm_trial")
        self.assertLess(trial.index("bl xo_vm_enter"), trial.index("bctrl"))
        self.assertLess(trial.index("bctrl"), trial.index("bl xo_vm_leave"))

    def test_a_limit_of_zero_lets_no_miss_through(self):
        """The reload code counts every miss and gives up above the limit the
        kernel set: before the kernel set any, at the very first."""
        miss = ENTRY[ENTRY.index("xo_vm_miss:"):ENTRY.index("XO_VM_CODE")]
        self.assertRegex(miss, r"lwz 5, 60\(4\)\n\s*addi 5, 5, 1\n\s*stw 5, 60\(4\)\n\s*lwz 6, 56\(4\)\n\s*cmplw 5, 6\n\s*bgt page_fault")

    def test_an_instruction_missed_in_a_user_page_goes_to_the_user_pages(self):
        miss = re.sub(r"/\*.*?\*/", "", ENTRY[ENTRY.index("xo_vm_miss:"):ENTRY.index("XO_VM_DATA")], flags=re.S)
        self.assertRegex(miss, r"mfsrr0 3\n\s*rldicl 5, 3, 36, 60\n\s*sldi 5, 5, 2\n\s*mfspr 6, 1023\n\s*rldicl 6, 6, 0, 61\n"
                               r"\s*sldi 6, 6, 6\n\s*add 5, 5, 6\n\s*addis 5, 5, xo_vm_tables@ha\n"
                               r"\s*lwz 5, xo_vm_tables@l\(5\)\n\s*cmpwi 5, -1\n\s*beq user_page_handler\n\s*XO_VM_CODE")

    def test_devices_are_reached_as_libxenon_reaches_them_under_translation(self):
        """arch/powerpc/mmio.S: with translation on, a plain 32-bit address, and
        the processor's own registers in segment 2; without, as before."""
        enter = MMIO[MMIO.index(".macro ENTER64"):MMIO.index(".endm")]
        self.assertRegex(enter, r"mfmsr 5\n\s*andi\. 6, 5, 0x10[^\n]*\n\s*bne 8f")
        translated = enter[enter.index("\n8:"):]
        self.assertNotIn("mtmsrd", translated)
        self.assertRegex(translated, r"clrldi 7, 3, 32\n\s*srwi\. 6, 7, 28\n\s*bne 9f\n\s*oris 7, 7, 0x2000\n9:")
        self.assertEqual(MMIO.count("ENTER64"), MMIO.count("LEAVE64"))

    # ---- a program without rights
    def test_a_program_starts_in_problem_state_with_translation_and_empty_registers(self):
        call = part("xo_user_call")
        self.assertRegex(call, r"mfmsr 5\n\s*std 5, 8\(9\)\n\s*ori 5, 5, 0x4030\s*\n\s*lis 6, 0x0200\n\s*andc 5, 5, 6\n"
                               r"\s*cmplwi 10, 0\n\s*beq 1f\n")          # V1.20.0: the vector unit, when asked for.
        self.assertRegex(call, r"\n1:\n\s*mtsrr1 5\n\s*mtsrr0 3")
        for register in list(range(2, 32)):
            self.assertRegex(call, r"\n\s*li %d, 0\n" % register)
        self.assertLess(call.index("li 31, 0"), call.index("rfid"))

    def test_a_request_is_served_only_for_a_program_without_rights(self):
        """The system call's entry: refused (a fault like any other) unless it
        comes from problem state on a thread that runs such a program."""
        entry = part("xo_user_syscall")
        self.assertRegex(entry, r"mfsrr1 4\n\s*andi\. 4, 4, 0x4000\n\s*beq 9f")
        self.assertRegex(entry, r"lwz 3, 0\(4\)\n\s*cmplwi 3, 0\n\s*beq 9f")
        self.assertRegex(entry, r"\n9:\n\s*li 3, 0xC00\n\s*mfspr 4, 273\n\s*ba xo_exception_entry")
        self.assertLess(entry.index("beq 9f"), entry.index("bl xo_user_service"))
        # The kernel's own machine state is put on before its C code runs, and the program's when it goes back.
        self.assertRegex(entry, r"ld 5, 8\(4\)\n\s*mtmsrd 5\n\s*isync\n\s*li 2, 0\n\s*li 13, 0\n\s*addi 3, 4, 16\n\s*bl xo_user_service")
        self.assertRegex(entry, r"lwz 5, 52\(4\)\n\s*mtsrr0 5\n\s*ld 5, 56\(4\)\n\s*mtsrr1 5")
        for register in (0, 4, 5, 6, 7, 8, 9, 10, 11, 12):               # Nothing of the kernel goes back but the answer.
            self.assertRegex(entry[entry.index("mtsrr1 5"):], r"\n\s*li %d, 0\n" % register)

    def test_a_fault_of_a_program_without_rights_ends_that_program_only(self):
        """arch/powerpc/vectors.S: before anything of the report, a fault that
        came from problem state on a thread that runs a program is noted in
        that thread's frame and leaves through xo_user_exit. Interrupts (0x500,
        0x900 and above), a machine check, a reset and a fault of the
        kernel's own go to the report as before."""
        vectors = (ROOT / "arch/powerpc/vectors.S").read_text(encoding="utf-8")
        entry = re.sub(r"/\*.*?\*/", "", vectors[vectors.index("\nxo_exception_entry:"):vectors.index("xo_crash32:")], flags=re.S)
        head = entry[:entry.index("\n7:")]
        self.assertRegex(head, r"mtspr 273, 4\s*\n\s*mfsrr1 4\n\s*andi\. 4, 4, 0x4000\n\s*beq 7f")
        self.assertRegex(head, r"cmplwi 3, 0xf20\n\s*beq 8f\n\s*cmplwi 3, 0x300\n\s*blt 7f\n\s*cmplwi 3, 0x800\n\s*bgt 7f\n\s*cmplwi 3, 0x500\n\s*beq 7f\n8:")
        self.assertRegex(head, r"addi 4, 4, xo_user_frames@l\n\s*lwz 5, 0\(4\)\n\s*cmplwi 5, 0\n\s*beq 7f")
        for offset, source in ((72, "stw 3"), (76, "mfsrr0 5\n\\s*stw 5"), (80, "mfspr 5, 19\n\\s*stw 5"),
                               (84, "mfspr 5, 18\n\\s*stw 5"), (88, "mfsrr1 5\n\\s*stw 5")):
            self.assertRegex(head, source.replace("\n", "\\n") + r", %d\(4\)" % offset)
        self.assertRegex(head, r"lis 3, 0xffff\n\s*ori 3, 3, 0xfffc\s*\n\s*b xo_user_exit\s*$")
        # The report is untouched after the label: r4 is still saved first, and set again there.
        self.assertRegex(entry[entry.index("\n7:"):], r"^\n7:\n\s*lis 4, xo_crash_frame@ha")
        header = (ROOT / "include/vm.h").read_text(encoding="utf-8")
        self.assertIn("#define XO_USER_FAULT 0xfffffffcu", header)
        for name, word in (("VECTOR", 18), ("AT", 19), ("ADDRESS", 20), ("DSISR", 21), ("STATE", 22)):
            self.assertIn("#define XO_USER_FAULT_%s %du" % (name, word), header)       # Words 18 to 22: bytes 72 to 88.

    def test_interrupts_are_masked_and_handled_before_a_program_starts(self):
        """Problem state allows interrupts whatever is asked: the kernel's own
        state must be masked before it is kept, the devices' held back, and
        the timer's entry in place."""
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        job = main[main.index("static void user_ready("):main.index("static u32 user_start(")]
        self.assertLess(job.index("IRQ_NONE"), job.index("xo_user_call("))
        self.assertLess(job.index("xo_cpu_irq_off();"), job.index("xo_user_call("))
        start = main[main.index("static u32 user_start("):main.index("static void user_end(")]
        self.assertLess(start.index("if (!irq_active) return 0;"), start.index("xo_smp_run_on"))

    def test_leaving_a_program_puts_the_kernel_s_machine_state_back(self):
        leave = part("xo_user_exit")
        self.assertRegex(leave, r"ld 5, 8\(9\)\n\s*mtmsrd 5")
        self.assertRegex(leave, r"lwz 1, 0\(9\)\n\s*li 0, 0\n\s*stw 0, 0\(9\)")     # And no program runs here any more.


@unittest.skipUnless(os.name == "nt", "native harness currently targets Windows x64")
class ArithmeticTests(unittest.TestCase):
    PROGRAM = 0

    @classmethod
    def setUpClass(cls):
        cls.lib = OfProgram(load_renderer(), cls.PROGRAM)
        cls.kernel = list(ctypes.cast(cls.lib.xo_test_vm_table(), ctypes.POINTER(ctypes.c_uint32 * 16)).contents)
        cls.tables = ctypes.cast(cls.lib.xo_test_vm_tables(), ctypes.POINTER(ctypes.c_uint32 * 128)).contents
        both = ctypes.cast(cls.lib.xo_test_vm_user_pages(), ctypes.POINTER(ctypes.c_uint32 * 4096 * 2)).contents
        cls.pages, cls.other = both[cls.PROGRAM], both[1 - cls.PROGRAM]
        cls.program_of = ctypes.cast(cls.lib.xo_test_vm_program(), ctypes.POINTER(ctypes.c_uint32 * 8)).contents

    def setUp(self):
        for program in (0, 1): load_renderer().xo_vm_user_clear(program)
        for i in range(128): self.tables[i] = 0

    def entry(self, address, hint, table=None):
        words = (ctypes.c_uint32 * 2)(hint >> 32, hint & 0xffffffff)
        out = Load()
        table = (ctypes.c_uint32 * 16)(*(self.kernel if table is None else table))
        if not self.lib.xo_vm_entry(table, address, words, ctypes.byref(out)): return None
        return [out.index[0] << 32 | out.index[1], out.rpn[0] << 32 | out.rpn[1], out.vpn[0] << 32 | out.vpn[1]]

    def user(self, address, hint=0, store=0):
        words = (ctypes.c_uint32 * 2)(hint >> 32, hint & 0xffffffff)
        out = Load()
        if not self.lib.xo_vm_user_entry(address, store, words, ctypes.byref(out)): return None
        return [out.index[0] << 32 | out.index[1], out.rpn[0] << 32 | out.rpn[1], out.vpn[0] << 32 | out.vpn[1]]

    # ---- the kernel's table
    def test_the_table_is_the_one_the_golden_file_was_computed_with(self):
        self.assertEqual(self.kernel, GOLDEN["table"])
        theirs = GOLDEN["libxenon_table"]
        self.assertEqual(GOLDEN["table"][:2], [0x190, 0x40190])            # Memory, where it is, cached.
        self.assertEqual(GOLDEN["table"][:2], theirs[8:10])                 # libxenon's words for memory.
        for segment in (0x2, 0xd, 0xe):                                     # The devices: libxenon's own words.
            self.assertEqual(GOLDEN["table"][segment], theirs[segment])
            self.assertEqual(GOLDEN["table"][segment] & 0x3fff, 0x1b8)      # "Guarded".
        self.assertEqual([i for i, word in enumerate(GOLDEN["table"]) if word], [0x0, 0x1, 0x2, 0xd, 0xe])

    def test_the_c_arithmetic_is_libxenon_s_for_every_case(self):
        self.assertEqual(len(GOLDEN["cases"]), 216)
        for case in GOLDEN["cases"]:
            self.assertEqual(self.entry(case["address"], case["hint"]), case["loaded"], case)

    def test_memory_is_where_it_was(self):
        """With this table an address leads to the same place in memory as without translation."""
        for address in range(0, 0x20000000, 0x00373000):
            index, rpn, vpn = self.entry(address, 0)
            self.assertEqual(rpn, (address & ~0xffff) | 0x190)
            self.assertEqual(vpn & 7, 5)                                    # Valid, large.
        for address in (0x30000000, 0x7fffffff, 0x80000000, 0xc8000000, 0xcfffffff, 0xf0000000, 0xffffffff):
            self.assertIsNone(self.entry(address, 0), hex(address))

    def test_devices_are_where_libxenon_has_them(self):
        self.assertEqual(self.entry(0xea001000, 0)[1], 0xea000000 | 0x1b8)          # A device of the bus.
        self.assertEqual(self.entry(0xec806110, 0)[1], 0xec800000 | 0x1b8)          # The graphics chip.
        self.assertEqual(self.entry(0xd0108010, 0)[1], 0xd0100000 | 0x1b8)          # The settings of the bus.
        self.assertEqual(self.entry(0x20050008, 0)[1], 0x20000050000 | 0x1b8)       # The processor's own registers.

    def test_the_arithmetic_holds_for_libxenon_s_own_segments(self):
        """Segments above memory, and one above 4 GiB (the processor's own registers)."""
        theirs = GOLDEN["libxenon_table"]
        self.assertEqual(self.entry(0xea001000, 0, theirs)[1], 0xea000000 | 0x1b8)
        self.assertEqual(self.entry(0x80104567, 0, theirs)[1], 0x00100000 | 0x190)
        self.assertEqual(self.entry(0x20061000, 0, theirs)[1], 0x20000060000 | 0x1b8)
        for address in (0x00001000, 0x10000000, 0x30000000, 0x7fff0000, 0xf0000000):
            self.assertIsNone(self.entry(address, 0, theirs), hex(address))        # Its faults, and its "user pages".

    # ---- each thread has its table
    def test_a_thread_reaches_nothing_until_its_table_is_set(self):
        self.assertEqual(list(self.tables), [0] * 128)
        self.lib.xo_vm_kernel_table(0)
        self.assertEqual(list(self.tables)[:16], GOLDEN["table"])
        self.assertEqual(list(self.tables)[16:], [0] * 112)
        self.lib.xo_vm_kernel_table(8)                                      # No such thread: nothing.
        self.assertEqual(list(self.tables)[16:], [0] * 112)

    def test_the_table_of_a_program_without_rights_holds_user_pages_only(self):
        self.lib.xo_vm_user_table(3)
        mine = list(self.tables)[48:64]
        self.assertEqual(mine, GOLDEN["user_table"])
        self.assertEqual(self.program_of[3], self.PROGRAM)
        self.assertEqual(mine, [0, 0, 0, 0xffffffff] + [0] * 12)           # No memory of the kernel, no device.
        self.assertEqual(list(self.tables)[:48] + list(self.tables)[64:], [0] * 112)
        for address in range(0, 0x100000000, 0x01000000):                   # Through that table nothing is mapped:
            self.assertIsNone(self.entry(address, 0, mine))                 # it is the user pages or a fault.

    # ---- the user pages
    def test_the_c_arithmetic_of_user_pages_is_libxenon_s_for_every_case(self):
        for index, word in GOLDEN["user_pages"].items(): self.pages[int(index)] = word
        self.assertEqual(len(GOLDEN["user_cases"]), 144)
        for case in GOLDEN["user_cases"]:
            store = 1 if case["dsisr"] & 0x02000000 else 0
            self.assertEqual(self.user(case["address"], case["hint"], store), case["loaded"], case)

    def test_a_program_s_area_is_given_page_by_page(self):
        self.assertEqual(self.lib.xo_vm_user_map(SHIFT + APP_BASE, APP_BASE, APP_END - APP_BASE, 0x190), 0)
        given = {i: word for i, word in enumerate(self.pages) if word}
        self.assertEqual(sorted(given), list(range(64, 128)))               # Its 4 MiB, 64 pages, and nothing else.
        self.assertEqual(given, {64 + i: (APP_BASE + (i << 16)) | 0x190 for i in range(64)})
        self.assertEqual(self.user(SHIFT + APP_BASE + 0x1234)[1], APP_BASE | 0x190)
        self.assertEqual(self.user(SHIFT + APP_END - 4, store=1)[1], (APP_END - 0x10000) | 0x190)
        for address in (SHIFT + APP_BASE - 4, SHIFT + APP_END, SHIFT, 0x00400000, 0x00100000, 0x1e000000, 0x40400000,
                        0xea001000):
            self.assertIsNone(self.user(address), hex(address))
        self.assertEqual(self.lib.xo_vm_user_unmap(SHIFT + APP_BASE, 0x10000), 0)
        self.assertIsNone(self.user(SHIFT + APP_BASE))
        self.lib.xo_vm_user_clear()
        self.assertEqual([w for w in self.pages if w], [])

    def test_a_page_given_to_read_is_never_written(self):
        self.assertEqual(self.lib.xo_vm_user_map(0x30900000, 0x00900000, 0x20000, 0x193), 0)
        self.assertEqual(self.user(0x30900040)[1], 0x00900000 | 0x193)
        self.assertIsNone(self.user(0x30900040, store=1))

    def test_only_whole_pages_of_memory_are_given(self):
        before = list(self.pages)
        bad = [(SHIFT + APP_BASE + 4, APP_BASE, 0x10000, 0x190), (SHIFT + APP_BASE, APP_BASE + 4, 0x10000, 0x190),
               (SHIFT + APP_BASE, APP_BASE, 0x8000, 0x190), (SHIFT + APP_BASE, APP_BASE, 0, 0x190),
               (0x20000000, APP_BASE, 0x10000, 0x190), (0x40000000, APP_BASE, 0x10000, 0x190),
               (0x3fff0000, APP_BASE, 0x20000, 0x190),                       # Past the end of the user pages.
               (SHIFT + APP_BASE, 0x20000000, 0x10000, 0x190),              # Not memory:
               (SHIFT + APP_BASE, 0xea000000, 0x10000, 0x190),              # a device,
               (SHIFT + APP_BASE, 0x1fff0000, 0x20000, 0x190),              # or past its end.
               (SHIFT + APP_BASE, APP_BASE, 0x10000, 0x1b8), (SHIFT + APP_BASE, APP_BASE, 0x10000, 0),
               (SHIFT + APP_BASE, APP_BASE, 0x10000, 0x191)]
        for request in bad:
            self.assertEqual(self.lib.xo_vm_user_map(*request), 1, [hex(v) for v in request])
        self.assertEqual(self.lib.xo_vm_user_unmap(SHIFT + 4, 0x10000), 1)
        self.assertEqual(list(self.pages), before)

    # ---- the routine of the trial
    def test_the_walk_returns_the_same_sum_twice_and_another_for_other_memory(self):
        places = [(ctypes.c_uint32 * 4)(*[i * 7 + j for j in range(4)]) for i in range(8)]
        scratch = (ctypes.c_uint32 * 0x3000)()
        walk = Walk(8, (ctypes.c_void_p * 8)(*[ctypes.addressof(p) for p in places]), ctypes.addressof(scratch),
                    0x3000, 0x400)
        first = self.lib.xo_vm_walk(ctypes.byref(walk))
        written = [scratch[at] for at in range(0, 0x3000, 0x400)]
        self.assertEqual(len(set(written)), 12)                             # One word in each stride, all different.
        self.assertEqual([w for at, w in enumerate(scratch) if at % 0x400], [0] * (0x3000 - 12))
        self.assertEqual(self.lib.xo_vm_walk(ctypes.byref(walk)), first)
        places[5][2] ^= 1
        self.assertNotEqual(self.lib.xo_vm_walk(ctypes.byref(walk)), first)
        places[5][2] ^= 1
        self.assertEqual(self.lib.xo_vm_walk(ctypes.byref(walk)), first)
        walk.places = 3
        self.assertNotEqual(self.lib.xo_vm_walk(ctypes.byref(walk)), first)

    def test_the_walk_without_scratch_only_reads(self):
        place = (ctypes.c_uint32 * 4)(1, 2, 3, 4)
        walk = Walk(1, (ctypes.c_void_p * 8)(ctypes.addressof(place)), None, 0, 0)
        self.assertEqual(self.lib.xo_vm_walk(ctypes.byref(walk)), self.lib.xo_vm_walk(ctypes.byref(walk)))
        self.assertEqual(list(place), [1, 2, 3, 4])


@unittest.skipUnless(os.name == "nt", "native harness currently targets Windows x64")
class SecondProgramArithmeticTests(ArithmeticTests):
    """All of the above, for the second program."""
    PROGRAM = 1


@unittest.skipUnless(os.name == "nt", "native harness currently targets Windows x64")
class TwoProgramsTests(unittest.TestCase):
    SECOND = 0x01a00000

    def setUp(self):
        self.lib = load_renderer()
        self.pages = ctypes.cast(self.lib.xo_test_vm_user_pages(), ctypes.POINTER(ctypes.c_uint32 * 4096 * 2)).contents
        self.tables = ctypes.cast(self.lib.xo_test_vm_tables(), ctypes.POINTER(ctypes.c_uint32 * 16 * 8)).contents
        self.program = ctypes.cast(self.lib.xo_test_vm_program(), ctypes.POINTER(ctypes.c_uint32 * 8)).contents
        for program in (0, 1): self.lib.xo_vm_user_clear(program)
        for thread in range(8): self.lib.xo_vm_user_table(thread, 2)
        self.addCleanup(lambda: [self.lib.xo_vm_user_clear(program) for program in (0, 1)])

    def reached(self, program, address, store=0):
        out = Load()
        if not self.lib.xo_vm_user_entry(program, address, store, (ctypes.c_uint32 * 2)(), ctypes.byref(out)): return None
        return out.rpn[1] & 0xffff0000

    def test_one_address_leads_each_program_to_its_own_memory(self):
        self.assertEqual(self.lib.xo_vm_user_map(0, SHIFT + APP_BASE, APP_BASE, APP_END - APP_BASE, 0x190), 0)
        self.assertEqual(self.lib.xo_vm_user_map(1, SHIFT + APP_BASE, self.SECOND, APP_END - APP_BASE, 0x190), 0)
        for page in range(64):
            address = SHIFT + APP_BASE + page * 0x10000 + 0x44
            self.assertEqual(self.reached(0, address, 1), APP_BASE + page * 0x10000)
            self.assertEqual(self.reached(1, address, 1), self.SECOND + page * 0x10000)
        memory = [{word & 0xffff0000 for word in table if word} for table in self.pages]
        self.assertEqual((len(memory[0]), len(memory[1]), memory[0] & memory[1]), (64, 64, set()))
        self.lib.xo_vm_user_clear(0)
        self.assertIsNone(self.reached(0, SHIFT + APP_BASE))
        self.assertEqual(self.reached(1, SHIFT + APP_BASE), self.SECOND)

    def test_no_page_of_the_memory_is_ever_in_both_tables(self):
        """Whatever is asked, at whatever address, to read or to write."""
        first = (0x12340000, 0x40000)                               # Four pages.
        self.assertEqual(self.lib.xo_vm_user_map(0, 0x33000000, *first, 0x193), 0)
        before = list(self.pages[1])
        for place in range(first[0] - 0x50000, first[0] + 0x60000, 0x10000):
            for size in (0x10000, 0x20000, 0x70000):
                overlap = place < first[0] + first[1] and first[0] < place + size
                for flags in (0x190, 0x193):
                    self.assertEqual(self.lib.xo_vm_user_map(1, 0x38000000, place, size, flags), int(overlap),
                                     (hex(place), hex(size)))
                    self.lib.xo_vm_user_clear(1)
        self.assertEqual(list(self.pages[1]), before)
        self.assertEqual(self.lib.xo_vm_user_map(1, 0x38000000, 0, 0x20000000 - 0x10000, 0x190), 1)     # All the memory.
        self.assertEqual(self.lib.xo_vm_user_map(0, 0x39000000, *first, 0x190), 0)      # Its own, twice: that is its business.
        for address in (0x33000000, 0x39000000): self.lib.xo_vm_user_unmap(0, address, first[1])
        self.assertEqual(self.lib.xo_vm_user_map(1, 0x38000000, *first, 0x190), 0)      # Free again.
        self.assertEqual(self.lib.xo_vm_user_map(0, 0x33000000, *first, 0x190), 1)      # And now the other way.

    def test_a_thread_is_of_one_program_or_of_none(self):
        self.lib.xo_vm_user_table(4, 1)
        self.lib.xo_vm_user_table(2, 0)
        users = [0, 0, 0, 0xffffffff] + [0] * 12
        self.assertEqual([(list(self.tables[t]), self.program[t]) for t in (2, 4)], [(users, 0), (users, 1)])
        for none in (2, 7, 0xffffffff):                             # Of no program: it reaches nothing at all.
            self.lib.xo_vm_user_table(4, none)
            self.assertEqual((list(self.tables[4]), self.program[4]), ([0] * 16, 0))
            self.lib.xo_vm_user_table(4, 1)
        self.lib.xo_vm_user_table(8, 0)                             # No such thread.
        self.assertEqual(list(self.tables[2]), users)

    def test_a_program_that_does_not_exist_has_no_page(self):
        before = [list(table) for table in self.pages]
        for program in (2, 3, 0x80000000, 0xffffffff):
            self.assertEqual(self.lib.xo_vm_user_map(program, SHIFT + APP_BASE, APP_BASE, 0x10000, 0x190), 1)
            self.assertEqual(self.lib.xo_vm_user_unmap(program, SHIFT + APP_BASE, 0x10000), 1)
            self.lib.xo_vm_user_clear(program)
            self.assertIsNone(self.reached(program, SHIFT + APP_BASE))
        self.assertEqual([list(table) for table in self.pages], before)


if __name__ == "__main__":
    unittest.main()

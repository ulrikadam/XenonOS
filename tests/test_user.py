"""What a program without rights may ask, and with what (kernel/user.c,
docs/PROTECTION.md). These checks are the kernel's only defence against
what such a program hands over, and they run here as they are. What the
processor does (problem state, pages, the system call, the timer that ends
a program) only runs on the console; the last class looks at the form of
that code, no more.
"""
import ctypes
import os
import re
import unittest
from pathlib import Path

from native_video import OfProgram, load_renderer

ROOT = Path(__file__).resolve().parents[1]
SHIFT, BASE, END = 0x30000000, 0x00400000, 0x00800000
LOW, HIGH = SHIFT + BASE, SHIFT + END                   # The program's own 4 MiB, as it sees them.
HEAP, HEAP_END, LENT = 0x10000000, 0x1e000000, 0x21000000      # V1.10.0: the distributor ends below the screen.
PAGE, CACHED, READ_ONLY = 0x10000, 0x190, 0x193
HEADER = (ROOT / "include/xo_app.h").read_text(encoding="utf-8")
NAMES = re.findall(r"XO_REQUEST_[A-Z0-9_]+", HEADER[HEADER.index("enum {\n    XO_REQUEST_EXIT"):].split("};")[0])
NUMBER = {name[len("XO_REQUEST_"):]: i for i, name in enumerate(NAMES)}
NUMBER["INFO"] = 64


@unittest.skipUnless(os.name == "nt", "native harness currently targets Windows x64")
class RequestTests(unittest.TestCase):
    PROGRAM = 0

    def setUp(self):
        self.lib = OfProgram(load_renderer(), self.PROGRAM)
        for program in (0, 1): load_renderer().xo_user_reset(program)
        self.window = self.lib.xo_test_app_window() + 16    # Stands for the program area of the memory.
        ctypes.memset(self.window, ord("A"), END - BASE)
        self.lib.xo_user_reset()
        self.assertEqual(self.lib.xo_vm_user_map(LOW, BASE, END - BASE, CACHED), 0)
        self.addCleanup(self.lib.xo_user_reset)

    def put(self, address, data):
        ctypes.memmove(self.window + address - LOW, data, len(data))

    def check(self, name, *given):
        request = (ctypes.c_uint32 * 7)(NUMBER[name] if isinstance(name, str) else name,
                                        *(list(given) + [0] * (6 - len(given))))
        values = (ctypes.c_uint32 * 6)()
        return list(values) if self.lib.xo_user_check(request, values) else None

    # ---- addresses
    def test_an_address_must_lie_in_what_the_program_was_given(self):
        memory = self.lib.xo_user_memory
        self.assertEqual(memory(LOW, 1, 1), BASE)
        self.assertEqual(memory(LOW + 0x1234, 0x50000, 4), BASE + 0x1234)
        self.assertEqual(memory(HIGH - 32, 32, 4), END - 32)
        self.assertEqual(memory(LOW, END - BASE, 4), BASE)
        for address, size in ((LOW - 1, 1), (HIGH, 1), (HIGH - 31, 32), (LOW, END - BASE + 1), (LOW, 0), (0, 4),
                              (BASE, 4), (0x00100000, 4), (0x1e000000, 4), (0xea001000, 4), (0xfffffffc, 8),
                              (LOW, 0xffffffff), (HIGH - 4, 0xfffffffc), (0x3fffffff, 2), (0x40000000, 4)):
            self.assertEqual(memory(address, size, 1), 0, (hex(address), hex(size)))

    def test_an_address_must_be_aligned_as_the_kernel_reads_it(self):
        memory = self.lib.xo_user_memory
        for offset in (1, 2, 3): self.assertEqual(memory(LOW + offset, 4, 4), 0)
        self.assertEqual(memory(LOW + 2, 4, 2), BASE + 2)
        self.assertEqual(memory(LOW + 1, 4, 2), 0)
        self.assertEqual(memory(LOW, 4, 0), 0)

    def test_a_piece_that_is_not_in_one_piece_in_memory_is_refused(self):
        memory = self.lib.xo_user_memory
        self.assertEqual(self.lib.xo_vm_user_map(0x35000000, 0x12000000, 2 * PAGE, CACHED), 0)
        self.assertEqual(self.lib.xo_vm_user_map(0x35020000, 0x15000000, PAGE, CACHED), 0)
        self.assertEqual(memory(0x35000000, 2 * PAGE, 4), 0x12000000)
        self.assertEqual(memory(0x35020000, PAGE, 4), 0x15000000)
        self.assertEqual(memory(0x3501fffc, 8, 4), 0)               # Two neighbours for it, not in memory.
        self.assertEqual(memory(0x3502fffc, 8, 4), 0)               # And nothing after that one.

    def test_a_page_given_to_read_is_never_handed_to_the_kernel(self):
        self.assertEqual(self.lib.xo_vm_user_map(0x36000000, 0x12000000, PAGE, READ_ONLY), 0)
        self.assertEqual(self.lib.xo_user_memory(0x36000000, 4, 4), 0)

    # ---- texts
    def test_a_text_must_end_soon_and_in_the_program_s_memory(self):
        text = self.lib.xo_user_text
        self.assertEqual(text(LOW), 0)                              # No end at all.
        self.put(LOW + 0x100, b"BONJOUR\0")
        self.assertEqual(text(LOW + 0x100), BASE + 0x100)
        self.assertEqual(text(LOW + 0x107), BASE + 0x107)           # An empty one.
        self.put(LOW + 0x8000 + 4095, b"\0")
        self.assertEqual(text(LOW + 0x8000), BASE + 0x8000)         # 4095 characters and the end,
        self.assertEqual(text(LOW + 0x7fff), 0)                     # but not one more.
        self.assertEqual(text(HIGH - 8), 0)                         # It would run out of the area.
        self.put(HIGH - 1, b"\0")
        self.assertEqual(text(HIGH - 8), END - 8)
        for address in (LOW - 1, HIGH, BASE, 0x00100000, 0, 0xffffffff):
            self.assertEqual(text(address), 0, hex(address))

    # ---- the requests
    def test_the_numbers_are_those_of_the_kernel_s_calls(self):
        self.assertEqual(NUMBER["EXIT"], 0)
        self.assertEqual([NUMBER[n] for n in ("CLEAR", "UPTIME", "FILE_READ", "MEMORY_GIVE", "G3D_END")],
                         [1, 9, 10, 23, 28])
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        calls = re.findall(r"CALL_[A-Z0-9_]+", main[main.index("enum {\n    CALL_CLEAR = 1"):].split("};")[0])
        self.assertEqual(["XO_REQUEST_" + c[5:] for c in calls], NAMES[1:29] + ["XO_REQUEST_PLAYER_PAD", "XO_REQUEST_MOUSE",
                                                                  "XO_REQUEST_DOC_NAME", "XO_REQUEST_DOC_READ",
                                                                  "XO_REQUEST_SOUND_PCM", "XO_REQUEST_SOUND_WAITING",
                                                                  "XO_REQUEST_ORDERS", "XO_REQUEST_DOC_NEXT",
                                                                  "XO_REQUEST_NET_OPEN", "XO_REQUEST_NET_STATE",
                                                                  "XO_REQUEST_NET_SEND", "XO_REQUEST_NET_RECEIVE",
                                                                  "XO_REQUEST_NET_CLOSE", "XO_REQUEST_NET_RANDOM",
                                                                  "XO_REQUEST_CLOCK",      # V1.21.0.
                                                                  "XO_REQUEST_FILM_SHOW",   # V1.25.0.
                                                                  "XO_REQUEST_GAME_STORE", "XO_REQUEST_GAME_FETCH",   # V1.32.0.
                                                                  "XO_REQUEST_DOC_SIZE_FAR", "XO_REQUEST_DOC_READ_FAR",   # V1.40.0.
                                                                  "XO_REQUEST_CHIP_START", "XO_REQUEST_CHIP_SHADER",
                                                                  "XO_REQUEST_CHIP_RUN", "XO_REQUEST_CHIP_END",
                                                                  "XO_REQUEST_PAD_RUMBLE", "XO_REQUEST_UPDATE_BEGIN",
                                                                  "XO_REQUEST_UPDATE_PART", "XO_REQUEST_UPDATE_CHECK",
                                                                  "XO_REQUEST_UPDATE_INSTALL", "XO_REQUEST_NET_ASK_OPEN", "XO_REQUEST_PROGRAM_BEHIND"])  # V1.49.0; V1.85.0; V1.87.0; V1.87.2.

    def test_what_the_kernel_answers_itself_and_what_is_unknown_never_pass(self):
        for number in (NUMBER["EXIT"], NUMBER["INFO"], NUMBER["MEMORY_TAKE"], NUMBER["MEMORY_GIVE"], 29, 63, 65,
                       0x80000001, 0xffffffff):
            self.assertIsNone(self.check(number, LOW, LOW, LOW, LOW, LOW, LOW), number)

    def test_requests_without_an_address_pass_as_they_are(self):
        for name in ("CLEAR", "LOCATE", "DEC", "HEX", "SLEEP", "UPTIME", "GFX_START", "GFX_FILL", "GFX_PRESENT",
                     "GFX_END", "NOTE", "SOUND_STOP", "G3D_START", "G3D_SHOW", "G3D_END"):
            self.assertEqual(self.check(name, 1, 2, 3, 4, 5, 6), [1, 2, 3, 4, 5, 6], name)
        self.assertEqual(self.check("COLOR", 5), [5, 0, 0, 0, 0, 0])
        self.assertIsNone(self.check("COLOR", 6))

    def test_every_address_is_turned_into_its_place_and_no_other_value_changes(self):
        self.put(LOW + 0x100, b"LISEZMOI.TXT\0")
        name, place = LOW + 0x100, BASE + 0x100
        self.assertEqual(self.check("PUTS", name), [place, 12, 0, 0, 0, 0])      # V1.23.4: with its length.
        self.assertEqual(self.check("PAD", LOW + 0x200), [BASE + 0x200, 0, 0, 0, 0, 0])
        self.assertEqual(self.check("FILE_READ", name, 77, LOW + 0x301, 99), [place, 77, BASE + 0x301, 99, 0, 0])
        self.assertEqual(self.check("GFX_BLIT", 1, 2, 32, 16, LOW + 0x400), [1, 2, 32, 16, BASE + 0x400, 0])
        self.assertEqual(self.check("GFX_TEXT", 1, 2, 3, 4, 5, name), [1, 2, 3, 4, 5, place])
        self.assertEqual(self.check("IMAGE_LOAD", name, LOW + 0x1000, 1024, LOW + 0x10, LOW + 0x14),
                         [place, BASE + 0x1000, 1024, BASE + 0x10, BASE + 0x14, 0])
        self.assertEqual(self.check("SAVE_READ", LOW + 5, 496), [BASE + 5, 496, 0, 0, 0, 0])
        self.assertEqual(self.check("SAVE_WRITE", LOW + 5, 496), [BASE + 5, 496, 0, 0, 0, 0])
        self.assertEqual(self.check("G3D_MESH", LOW + 0x1000, 340, LOW + 0x8002, 2040),
                         [BASE + 0x1000, 340, BASE + 0x8002, 2040, 0, 0])
        self.assertEqual(self.check("G3D_DRAW", 7, LOW + 0x100, LOW + 0x200), [7, BASE + 0x100, BASE + 0x200, 0, 0, 0])

    def test_one_bad_address_is_enough_to_refuse_a_request(self):
        """Each request with addresses, each of them in turn replaced by one
        that is not the program's: the kernel's, a device's, the memory's
        own address of the program area, one just outside."""
        self.put(LOW + 0x100, b"A.BMP\0")
        name = LOW + 0x100
        good = {
            "PUTS": ([name], [0]), "PAD": ([LOW], [0]), "FILE_READ": ([name, 0, LOW, 16], [0, 2]),
            "GFX_BLIT": ([0, 0, 8, 8, LOW], [4]), "GFX_TEXT": ([0, 0, 1, 0, 0, name], [5]),
            "IMAGE_LOAD": ([name, LOW, 64, LOW + 4, LOW + 8], [0, 1, 3, 4]), "SAVE_READ": ([LOW, 16], [0]),
            "SAVE_WRITE": ([LOW, 16], [0]), "G3D_MESH": ([LOW, 3, LOW, 3], [0, 2]),
            "G3D_DRAW": ([1, LOW, LOW], [1, 2]),
        }
        for request, (given, places) in good.items():
            self.assertIsNotNone(self.check(request, *given), request)
            for place in places:
                for bad in (0, 0x00100000, BASE, 0x1e000000, 0xea001000, 0x20050000, LOW - 4, HIGH, 0x31000000,
                            0xfffffffc):
                    self.assertIsNone(self.check(request, *[bad if i == place else v for i, v in enumerate(given)]),
                                      (request, place, hex(bad)))

    def test_sizes_that_would_wrap_or_overrun_are_refused(self):
        self.put(LOW + 0x100, b"A.BMP\0")
        name = LOW + 0x100
        for w, h in ((0, 8), (8, 0), (8193, 1), (1, 8193), (0x10000, 0x4000), (0x8000, 0x8000), (0xffffffff, 2),
                     (2048, 2048)):                                 # The last one: 16 MiB, more than the program has.
            self.assertIsNone(self.check("GFX_BLIT", 0, 0, w, h, LOW), (w, h))
        self.assertIsNotNone(self.check("GFX_BLIT", 5000, 5000, 1024, 1024, LOW))      # 4 MiB exactly.
        self.assertIsNone(self.check("GFX_BLIT", 5000, 5000, 1024, 1024, LOW + 4))
        for capacity in (0, 0x40000000, 0x40000001, 0x80000000, 0xffffffff, 0x100001):
            self.assertIsNone(self.check("IMAGE_LOAD", name, LOW, capacity, LOW, LOW), hex(capacity))
        for vertices, indices in ((0, 3), (3, 0), (341, 3), (3, 2041), (0x05555556, 3), (3, 0x80000002)):
            self.assertIsNone(self.check("G3D_MESH", LOW, vertices, LOW, indices), (vertices, indices))
        for size in (0, END - BASE + 1, 0xffffffff):
            self.assertIsNone(self.check("FILE_READ", name, 0, LOW, size))
            self.assertIsNone(self.check("SAVE_READ", LOW, size))
            self.assertIsNone(self.check("SAVE_WRITE", LOW, size))

    def test_a_program_cannot_end_with_one_of_the_kernel_s_codes(self):
        result = self.lib.xo_user_result
        for code in (0, 1, 1234, 0x80000000, 0xffffffef): self.assertEqual(result(code), code)
        for code in range(0xfffffff0, 0x100000000): self.assertEqual(result(code), 0xffffffef, hex(code))

    # ---- memory on request
    def test_lent_memory_is_reached_only_while_it_is_lent(self):
        lib = self.lib
        address = lib.xo_user_lend(HEAP + 0x50000, 0x20001)         # Three whole blocks.
        self.assertEqual(address, HEAP + 0x50000 + LENT)
        self.assertEqual(lib.xo_user_memory(address, 0x30000, 4), HEAP + 0x50000)
        self.assertEqual(lib.xo_user_memory(address + 0x30000, 1, 1), 0)
        self.assertEqual(lib.xo_user_memory(address - 1, 1, 1), 0)
        self.assertEqual(self.check("GFX_BLIT", 0, 0, 64, 64, address), [0, 0, 64, 64, HEAP + 0x50000, 0])
        for wrong in (address + 4, address + PAGE, HEAP + 0x50000, LOW, 0, 0xffffffff):
            self.assertEqual(lib.xo_user_take_back(wrong), 0, hex(wrong))
        self.assertNotEqual(lib.xo_user_memory(address, 4, 4), 0)   # Still there.
        self.assertEqual(lib.xo_user_take_back(address), HEAP + 0x50000)
        for offset in (0, PAGE, 2 * PAGE): self.assertEqual(lib.xo_user_memory(address + offset, 4, 4), 0)
        self.assertEqual(lib.xo_user_take_back(address), 0)         # Once only.
        self.assertIsNone(self.check("GFX_BLIT", 0, 0, 64, 64, address))
        self.assertEqual(lib.xo_user_memory(LOW, END - BASE, 4), BASE)      # The program's own memory did not move.

    def test_only_the_distributor_s_memory_is_lent(self):
        lend = self.lib.xo_user_lend
        for place, size in ((0x00100000, PAGE), (BASE, PAGE), (HEAP - PAGE, PAGE), (HEAP_END, PAGE),
                            (HEAP_END - PAGE, PAGE + 1), (0x1f000000, PAGE), (0xea000000, PAGE), (HEAP + 4, PAGE),
                            (HEAP, 0), (HEAP, HEAP_END - HEAP + 1), (HEAP, 0xffffffff), (HEAP, 0xffff0001)):
            self.assertEqual(lend(place, size), 0, (hex(place), hex(size)))
        self.assertEqual(lend(HEAP_END - PAGE, PAGE), HEAP_END - PAGE + LENT)
        self.assertEqual(self.lib.xo_user_take_back(HEAP_END - PAGE + LENT), HEAP_END - PAGE)
        self.assertEqual(lend(HEAP, HEAP_END - HEAP), HEAP + LENT)          # All of it, at once.

    def test_no_more_than_sixty_four_pieces_at_once(self):
        lib = self.lib
        lent = [lib.xo_user_lend(HEAP + i * PAGE, 1) for i in range(64)]
        self.assertTrue(all(lent))
        self.assertEqual(lib.xo_user_can_lend(1), 0)                # Known before any memory is taken.
        self.assertEqual(lib.xo_user_lend(HEAP + 64 * PAGE, 1), 0)
        self.assertEqual(lib.xo_user_memory(HEAP + 64 * PAGE + LENT, 1, 1), 0)
        self.assertEqual(lib.xo_user_take_back(lent[10]), HEAP + 10 * PAGE)
        self.assertEqual(lib.xo_user_can_lend(1), 1)
        self.assertEqual(lib.xo_user_lend(HEAP + 64 * PAGE, 1), HEAP + 64 * PAGE + LENT)
        self.assertEqual([lib.xo_user_can_lend(size) for size in (0, HEAP_END - HEAP + 1, 0xffffffff)], [0, 0, 0])

    def test_a_reset_leaves_nothing_to_the_next_program(self):
        address = self.lib.xo_user_lend(HEAP, PAGE)
        self.lib.xo_user_reset()
        self.assertEqual(self.lib.xo_user_memory(address, 1, 1), 0)
        self.assertEqual(self.lib.xo_user_memory(LOW, 1, 1), 0)
        self.assertEqual(self.lib.xo_user_take_back(address), 0)

    # ---- names
    def test_saves_are_told_by_their_name(self):
        for name in (b"WIFI.SAV", b"wifi.sav", b"COMETE.Sav", b".SAV", b"a.b.sAV"):
            self.assertEqual(self.lib.xo_user_is_save(name), 1, name)
        for name in (b"", b"SAV", b"WIFI.SAVE", b"WIFI.SA", b"SAV.TXT", b"LISEZMOI.TXT"):
            self.assertEqual(self.lib.xo_user_is_save(name), 0, name)
        self.assertEqual([self.lib.xo_user_is_kernel_save(n) for n in
                          (b"WIFI.SAV", b"Wifi.sav", b"WIFI.SAVE", b"WIFI", b"XWIFI.SAV", b"COMETE.SAV", b"",
                           b"REGLAGES.SAV", b"Reglages.sav", b"REGLAGES", b"XREGLAGES.SAV")],
                         [1, 1, 0, 0, 0, 0, 0, 1, 1, 0, 0])
        self.assertEqual((self.lib.xo_user_is_save(None), self.lib.xo_user_is_kernel_save(None)), (0, 0))


class SecondProgramRequestTests(RequestTests):
    """All of the above, for the second program."""
    PROGRAM = 1


@unittest.skipUnless(os.name == "nt", "native harness currently targets Windows x64")
class SeparationTests(unittest.TestCase):
    """Two programs open at once: what is one's is never the other's."""
    SECOND = 0x01a00000

    def setUp(self):
        self.lib = load_renderer()
        self.programs = [OfProgram(self.lib, 0), OfProgram(self.lib, 1)]
        for program in self.programs:
            program.xo_user_reset()
            self.addCleanup(program.xo_user_reset)
        self.assertEqual(self.programs[0].xo_vm_user_map(LOW, BASE, END - BASE, CACHED), 0)
        self.assertEqual(self.programs[1].xo_vm_user_map(LOW, self.SECOND, END - BASE, CACHED), 0)

    def test_the_same_address_is_each_program_s_own_memory(self):
        first, second = self.programs
        for offset in (0, 0x1234, END - BASE - 4):
            self.assertEqual(first.xo_user_memory(LOW + offset, 4, 1), BASE + offset)
            self.assertEqual(second.xo_user_memory(LOW + offset, 4, 1), self.SECOND + offset)
        for program, window, word in ((first, self.lib.xo_test_app_window(), b"UN"),
                                      (second, self.lib.xo_test_app_second(), b"DEUX")):
            ctypes.memmove(window + 16 + 0x100, word + b"\0", len(word) + 1)
            place = program.xo_user_text(LOW + 0x100)
            self.assertEqual(ctypes.string_at(window + 16 + place - program.xo_user_memory(LOW, 1, 1)), word)
            request = (ctypes.c_uint32 * 7)(NUMBER["PUTS"], LOW + 0x100)
            values = (ctypes.c_uint32 * 6)()
            self.assertEqual(program.xo_user_check(request, values), 1)
            self.assertEqual(values[0], place)

    def test_memory_lent_to_one_is_out_of_the_other_s_reach(self):
        first, second = self.programs
        address = first.xo_user_lend(HEAP + 0x50000, 0x20000)
        self.assertEqual(first.xo_user_memory(address, 0x20000, 4), HEAP + 0x50000)
        self.assertEqual(second.xo_user_memory(address, 4, 4), 0)
        self.assertEqual(second.xo_user_take_back(address), 0)      # Not its own: nothing is hidden, nothing given back.
        self.assertEqual(first.xo_user_memory(address, 4, 4), HEAP + 0x50000)
        for place in (HEAP + 0x50000, HEAP + 0x60000, HEAP + 0x40000):      # All or a part of the same pages.
            self.assertEqual(second.xo_user_lend(place, 0x20000), 0, hex(place))
        mine = second.xo_user_lend(HEAP + 0x70000, 0x10000)
        self.assertEqual(second.xo_user_memory(mine, 4, 4), HEAP + 0x70000)
        self.assertEqual(first.xo_user_memory(mine, 4, 4), 0)
        self.assertEqual(first.xo_user_take_back(address), HEAP + 0x50000)
        self.assertEqual(second.xo_user_lend(HEAP + 0x50000, 0x20000), address)     # Free: now it can have them.

    def test_each_has_its_own_sixty_four_pieces(self):
        first, second = self.programs
        for i in range(64): self.assertNotEqual(first.xo_user_lend(HEAP + i * PAGE, 1), 0)
        self.assertEqual((first.xo_user_can_lend(1), second.xo_user_can_lend(1)), (0, 1))
        for i in range(64, 128): self.assertNotEqual(second.xo_user_lend(HEAP + i * PAGE, 1), 0)
        self.assertEqual(second.xo_user_can_lend(1), 0)

    def test_when_one_ends_nothing_changes_for_the_other(self):
        first, second = self.programs
        a, b = first.xo_user_lend(HEAP, PAGE), second.xo_user_lend(HEAP + PAGE, PAGE)
        first.xo_user_reset()
        self.assertEqual([first.xo_user_memory(x, 4, 4) for x in (LOW, a)], [0, 0])
        self.assertEqual([second.xo_user_memory(x, 4, 4) for x in (LOW, b)], [self.SECOND, HEAP + PAGE])
        self.assertEqual(second.xo_user_take_back(b), HEAP + PAGE)

    def test_a_program_that_does_not_exist_has_nothing(self):
        for number in (2, 3, 0x80000000, 0xffffffff):
            none = OfProgram(self.lib, number)
            none.xo_user_reset()
            self.assertEqual((none.xo_user_memory(LOW, 4, 4), none.xo_user_text(LOW)), (0, 0))
            self.assertEqual((none.xo_user_can_lend(1), none.xo_user_lend(HEAP, 1), none.xo_user_take_back(HEAP + LENT)),
                             (0, 0, 0))
            request, values = (ctypes.c_uint32 * 7)(NUMBER["PAD"], LOW), (ctypes.c_uint32 * 6)()
            self.assertEqual(none.xo_user_check(request, values), 0)
        self.assertEqual(self.programs[0].xo_user_memory(LOW, 4, 4), BASE)


class FormTests(unittest.TestCase):
    """Code that only runs on the console: its form, nothing more."""

    @classmethod
    def setUpClass(cls):
        cls.main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        cls.entry = re.sub(r"/\*.*?\*/", "", (ROOT / "arch/powerpc/vm_entry.S").read_text(encoding="utf-8"), flags=re.S)

    def between(self, begin, end):
        start = self.main.index(begin)
        return self.main[start:self.main.index(end, start)]

    def test_thread_0_is_given_its_table_before_it_translates(self):
        """Missing in M57 and M58: thread 0's table was empty, and the trial
        of step 1 would have ended on the report."""
        trial = self.between("static void vm_trial(void) {", "\n}\n")          # V1.35.0: at power-on only.
        self.assertLess(trial.index("xo_vm_kernel_table(0);"), trial.index("xo_vm_trial("))
        switch = self.between("static void vm_switch(void) {", "\n}\n")
        self.assertLess(switch.index("xo_vm_kernel_table(0);"), switch.index("xo_vm_enter();"))

    def test_every_request_is_checked_before_it_is_relayed(self):
        service = self.between("u32 xo_user_service(u32 *request) {", "static void user_ready(")
        self.assertRegex(service, r"default:\s*if \(!xo_user_check\(program, request, values\)\) return 0;\s*"
                                  r"return relay\(request\[0\], values\[0\]")
        self.assertIn("xo_user_exit(xo_user_result(request[1]))", service)
        give = service[service.index("case XO_REQUEST_MEMORY_GIVE:"):]
        self.assertLess(give.index("xo_user_take_back"), give.index("xo_vm_drop();"))
        self.assertLess(give.index("xo_vm_drop();"), give.index("relay(CALL_MEMORY_GIVE"))

    def test_the_processor_forgets_a_page_after_the_table_changed(self):
        drop = self.entry[self.entry.index("\nxo_vm_drop:"):self.entry.index(".size xo_vm_drop")]
        self.assertRegex(drop, r"xo_vm_drop:\s*sync\s+XO_VM_TLB\s+isync\s+blr")

    def test_a_program_starts_without_vectors_and_with_empty_registers(self):
        call = self.entry[self.entry.index("\nxo_user_call:"):self.entry.index(".size xo_user_call")]
        self.assertRegex(call, r"lis 6, 0x0200\n\s*andc 5, 5, 6\n\s*cmplwi 10, 0\n\s*beq 1f\n")   # V1.20.0.
        self.assertRegex(call, r"\n1:\n\s*mtsrr1 5")
        self.assertRegex(call, r"lfd 0, xo_user_zero@l\(5\)\n\s*mtfsf 0xff, 0")
        for register in range(1, 32): self.assertRegex(call, r"\n\s*fmr %d, 0\n" % register)
        self.assertIn("mtcrf 0xff, 0", call)
        self.assertLess(call.index("fmr 31, 0"), call.index("li 5, 0"))         # r5 was used, then cleared.
        self.assertRegex(self.entry, r"xo_user_zero:\s*\.long 0, 0")
        self.assertIn("(volatile u32 *)0xf20u", self.between("static void vectors_install(", "xo_crash_main"))

    def test_the_timer_ends_a_program_that_must_stop(self):
        interrupt = self.between("void xo_interrupt(u32 vector, u32 *frame) {", "static void vector_install(")
        self.assertRegex(interrupt, r"& 0x4000u\) && xo_user_frames\[thread\]\[0\]\)")     # Only from problem state.
        self.assertIn("u32 stop = programs[program_of(thread)].stop;", interrupt)
        self.assertIn("else if (stop) user_interrupt(thread, frame, 0xffffffffu);", interrupt)
        job = self.between("static void user_ready(", "static u32 team_open(")     # Both threads' jobs.
        self.assertLess(job.index("xo_cpu_dec_set(XO_IRQ_PERIOD);"), job.index("xo_user_call("))
        self.assertLess(job.index("xo_cpu_irq_off();"), job.index("xo_cpu_dec_set("))
        self.assertIn("programs[program].stop = 0;", self.between("static u32 user_start(", "static void user_end("))
        self.assertIn("programs[program].stop = 1;", self.between("static u32 attend_program(", "static void run_program("))
        self.assertIn("#define XO_USER_FRAME_STATE 2u", (ROOT / "include/vm.h").read_text(encoding="utf-8"))
        self.assertRegex(self.entry, r"stw 1, 0\(9\)\n\s*mfmsr 5\n\s*std 5, 8\(9\)")    # Bytes 8 to 15: words 2 and 3.

    def test_a_program_with_all_rights_needs_a_yes(self):
        run = self.between("static void run_program(struct xo_fat *fs, const struct xo_fat_entry *file, u32 source, u32 directory, u32 media) {", "static struct {")
        self.assertLess(run.index("!all_rights_accepted()"), run.index("xo_smp_run(program_job"))
        self.assertLess(run.index("xo_spread_fill((volatile u32 *)xo_app_base(program)"), run.index("xo_app_load("))
        asked = self.between("static u32 all_rights_accepted(void) {", "static void run_program(")
        self.assertIn("held = 0xffffu", asked)                      # A fresh press: the one that chose the file does not count.
        self.assertIn("return !(pressed & XO_PAD_B);", asked)

    def test_the_wifi_secret_is_out_of_a_program_s_reach(self):
        self.assertRegex(self.between("static u32 api_file_read(", "\n}"), r"xo_user_is_save\(name\)")
        run = self.between("static void run_program(struct xo_fat *fs, const struct xo_fat_entry *file, u32 source, u32 directory, u32 media) {", "static struct {")
        self.assertLess(run.index("xo_save_name(file->name"), run.index("xo_user_is_kernel_save(opened[program].save)"))
        # The save and the files are those of the program served, where it was started (step 7).
        for name in ("api_save_read", "api_save_write"):
            body = self.between("static u32 %s(" % name, "\n}")
            self.assertIn("const char *save = save_of(serving);", body)
            self.assertIn("save_folder(fs, save), save,", body)
        # V1.22.0: beside the program, else at the root of the same key; nowhere else.
        folder = self.between("static u32 save_folder(struct xo_fat *fs, const char *save) {", "\n}")
        self.assertIn("here = opened[serving].directory", folder)
        self.assertIn("== XO_SAVE_ABSENT) return 0;", folder)
        self.assertIn("return here;", folder)
        for name in ("api_file_read", "api_image_load"):
            body = self.between("static u32 %s(" % name, "\n}")
            self.assertIn("struct xo_fat *fs = program_files(serving, &problem);", body)
            self.assertIn("opened[serving].directory, name, &file)", body)

    def test_every_sample_program_is_built_without_rights(self):
        for name in ("bonjour", "comete", "cube3d", "garde", "taches", "chrono"):
            source = (ROOT / "apps" / name / "main.c").read_text(encoding="utf-8")
            self.assertNotIn("#define XO_APP_ALL_RIGHTS", source)
        for name in ("BONJOUR", "COMETE", "CUBE3D", "GARDE", "TACHES", "CHRONO"):
            program = ROOT / "build" / (name + ".XOA")
            if program.is_file():
                data = program.read_bytes()
                # Magic, version, an entry up there; then how many tasks it asks for.
                version, tasks = (9, 3) if name == "TACHES" else (8, 0)
                at = data.index(b"XOAU")
                self.assertEqual(data[at + 4:at + 10], bytes([0, 0, 0, version, 0x30, 0x40]), name)
                self.assertEqual(data[at + 12:at + 16], bytes([0, 0, 0, tasks]), name)


if __name__ == "__main__":
    unittest.main()

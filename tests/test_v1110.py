"""V1.11.0 (M141), on Windows x64: the 1080's survey ("oui on fait ça",
6 December 2026), and the sound's lead.

- The small loader, when the screen it finds is not libxenon's (the
  Microsoft dashboard's), first READS the settings it comes with: the ANA
  chip's registers libxenon writes or reads, through libxenon's own read,
  and the graphics chip's registers libxenon's mode setting writes. They
  are left at 0x010F0000 for the kernel, sealed by a sum. Run here against
  the board model of tests/xenos_model.py: nothing is written.
- The kernel takes the survey first thing at power-on, checked (damaged ones
  refused), and reads the sound's words libxenon or Linux read, and the
  bridge's line 12, as the console came.

Nothing here was seen on a console: what the dashboard leaves is for the
journal ("RELEVE ...", "SON AU DEPART ...").
"""
import ctypes
import os
import random
import re
import unittest
from pathlib import Path

from native_video import load_renderer
from test_xenos_init import attach
from xenos_model import BOARDS, GPU, Board, swap

ROOT = Path(__file__).resolve().parents[1]
XENOS = (ROOT / "kernel/xenos_init.c").read_text(encoding="utf-8")
LOADER = (ROOT / "loader/loader.c").read_text(encoding="utf-8")
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
ANA_COUNT, GPU_COUNT = 98, 85


class Survey(ctypes.Structure):
    """struct xo_survey of include/xenos_init.h."""
    _fields_ = [("magic", ctypes.c_uint32), ("sum", ctypes.c_uint32), ("ana_failed", ctypes.c_uint32),
                ("entry", ctypes.c_uint32 * 10), ("ana", ctypes.c_uint32 * ANA_COUNT), ("gpu", ctypes.c_uint32 * GPU_COUNT)]


def table(name):
    body = XENOS[XENOS.index(name):]
    body = body[body.index("{") + 1:body.index("};")]
    return [int(v, 16) for v in re.findall(r"0x[0-9a-f]+", body)]


ANA_PLACES = table("const u8 xo_survey_ana_places[XO_SURVEY_ANA] = {")
GPU_PLACES = table("const unsigned short xo_survey_gpu_places[XO_SURVEY_GPU] = {")


def function(text, head):
    start = text.index(head)
    return text[start:text.index("\n}\n", start) + 2]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class SurveyTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def board(self, **change):
        board = Board(**{**BOARDS["trinity_hdmi"], **change})
        board.gpu.update({0x6000: 2199, 0x6020: 1124, 0x6134: 1920, 0x6138: 1080, 0x6584: 1920 << 16 | 1080})
        board.ana.update({0x26: 0x12345678, 0xd0: 0x04000001})
        attach(self.lib, board)
        return board

    def survey(self, board):
        out, entry = Survey(), (ctypes.c_uint32 * 10)(*range(100, 110))
        del board.events[:]
        self.lib.xo_xenos_survey(ctypes.byref(out), entry)
        return out

    def test_it_reads_everything_and_writes_nothing(self):
        board = self.board()
        out = self.survey(board)
        self.assertEqual(out.magic, 0x52454c31)
        self.assertEqual(out.sum, self.lib.xo_survey_sum(ctypes.byref(out)))
        self.assertEqual(out.ana_failed, 0)
        self.assertEqual(list(out.entry), list(range(100, 110)))
        self.assertEqual(list(out.ana), [board.ana_value(p) for p in ANA_PLACES])
        self.assertEqual(out.gpu[GPU_PLACES.index(0x6584)], 1920 << 16 | 1080)
        self.assertEqual([e for e in board.events if e.startswith("w")], [])          # Nothing written.
        sent = [bytes.fromhex(e[2:]) for e in board.events if e.startswith("s ")]
        self.assertEqual(len(sent), ANA_COUNT)
        self.assertTrue(all(m[0] == 0x11 and m[1] == 0x10 and m[3] == 0xf0 for m in sent))   # libxenon's ANA read.
        self.assertEqual([m[6] for m in sent], ANA_PLACES)
        reads = [int(e[2:], 16) - GPU for e in board.events if e.startswith("r ") and GPU <= int(e[2:], 16) < GPU + 0x10000]
        self.assertEqual(reads, GPU_PLACES)
        self.assertEqual(list(out.gpu), [swap(board.read(GPU + p)) for p in GPU_PLACES])   # As the model answers.
        self.assertEqual(self.lib.xo_smc_sound_on(), 4)                               # The gate closed again.

    def test_a_silent_controller_is_counted_and_still_nothing_written(self):
        board = self.board(silent=True)
        out = self.survey(board)
        self.assertEqual(out.ana_failed, ANA_COUNT)
        self.assertEqual(set(out.ana), {0xffffffff})
        self.assertEqual(out.sum, self.lib.xo_survey_sum(ctypes.byref(out)))
        self.assertEqual([e for e in board.events if e.startswith("w")], [])

    def test_the_kernel_takes_only_a_whole_survey(self):
        board = self.board()
        good = self.survey(board)
        out = Survey()
        self.assertEqual(self.lib.xo_survey_take(ctypes.byref(good), ctypes.byref(out)), 1)
        self.assertEqual(bytes(out), bytes(good))
        self.assertEqual(self.lib.xo_survey_take(None, ctypes.byref(out)), 0)
        raw = bytearray(bytes(good))
        rng = random.Random(1080)
        for _ in range(400):
            damaged = bytearray(raw)
            at = rng.randrange(len(damaged))
            damaged[at] ^= 1 << rng.randrange(8)
            copy = Survey.from_buffer_copy(bytes(damaged))
            self.assertEqual(self.lib.xo_survey_take(ctypes.byref(copy), ctypes.byref(out)), 0, at)
        for _ in range(200):
            junk = Survey.from_buffer_copy(rng.randbytes(ctypes.sizeof(Survey)))
            junk.magic = 0x52454c31
            self.assertEqual(self.lib.xo_survey_take(ctypes.byref(junk), ctypes.byref(out)), 0)
            self.assertEqual(out.magic, 0)

    def test_the_sounds_words_as_the_console_came(self):
        board = self.board()
        board.soc.update({0xea001608: 0x1d08001c, 0xea000040: 0x00801091})
        del board.events[:]
        leftover = (ctypes.c_uint32 * 16)()
        self.lib.xo_leftover_read(leftover)
        self.assertEqual(list(leftover[10:16]), [board.default(0xea001600), board.default(0xea001604), 0x1d08001c,
                                                 board.default(0xea001614), board.default(0xea001618), 0x00801091])
        self.assertEqual([e for e in board.events if e.startswith("w")], [])
        read = [int(e[2:], 16) for e in board.events if e.startswith("r ")]
        for place in (0xea001600, 0xea001604, 0xea001608, 0xea001614, 0xea001618, 0xea000040):
            self.assertIn(place, read)


class PlacesTests(unittest.TestCase):
    def test_the_graphics_places_are_those_libxenons_mode_setting_writes(self):
        names = {}
        for m in re.finditer(r"#define\s+(\w+)\s+(0x[0-9a-fA-F]+)", XENOS):
            names.setdefault(m.group(1), int(m.group(2), 16))
        written = set()
        for f in ("xenos_set_mode_f1", "xenos_set_mode_f2", "xenos_set_mode"):
            body = function(XENOS, "void %s(struct mode_s *mode)" % f)
            for m in re.finditer(r"xenos_write32\(\s*(\w+)", body):
                n = m.group(1)
                written.add(int(n, 16) if n.startswith("0x") else names[n])
        self.assertEqual(sorted(written), GPU_PLACES)
        self.assertEqual(len(GPU_PLACES), GPU_COUNT)

    def test_the_ana_places_are_those_libxenon_writes_or_reads(self):
        body = function(XENOS, "void xenos_init_ana_new(uint32_t *mode_ana, int hdmi)")
        places = {int(v, 0) for v in re.findall(r"xenon_smc_ana_(?:read|write)\(\s*(0x[0-9A-Fa-f]+|\d+)", body)}
        for name in ("addr_0", "addr_1", "fixed_addr"):
            array = re.search(r"int %s\[\] = \{([^}]*)\}" % name, body).group(1)
            places |= {int(v, 0) for v in re.findall(r"0x[0-9A-Fa-f]+|\d+", array)}
        for low, high in re.findall(r"for \(i = (0x[0-9A-Fa-f]+); i <= (0x[0-9A-Fa-f]+); \+\+i\)", body):
            places |= set(range(int(low, 16), int(high, 16) + 1))
        self.assertEqual(sorted(places), ANA_PLACES)
        self.assertEqual(len(ANA_PLACES), ANA_COUNT)


class FormTests(unittest.TestCase):
    def test_the_survey_writes_nothing_to_either_chip(self):
        survey = function(XENOS, "void xo_xenos_survey(struct xo_survey *out, const u32 *entry) {")
        for word in ("xenon_smc_ana_write", "xenos_write32", "write32", "xenon_smc_i2c_write", "xenos_init("):
            self.assertNotIn(word, survey, word)
        self.assertLess(survey.index("xo_smc_bridge_gate(1);"), survey.index("xenon_smc_ana_read("))
        self.assertLess(survey.index("xenon_smc_ana_read("), survey.index("xo_smc_bridge_gate(0);"))

    def test_the_loader_reads_before_it_prepares_and_never_leaves_an_old_one(self):
        start = function(LOADER, "static void screen_start(void) {")
        self.assertLess(start.index("survey->magic = 0;"), start.index("if (xo_video_validate(&s, &screen)) {"))
        self.assertLess(start.index("xo_xenos_survey(survey, (const u32 *)&s);"), start.index("xo_xenos_trial("))
        self.assertLess(start.index("if (xo_video_validate(&s, &screen)) {"), start.index("xo_xenos_survey("))
        ld = (ROOT / "arch/powerpc/loader.ld").read_text(encoding="utf-8")
        self.assertIn('ASSERT(__loader_end <= 0x010F0000, "the loader reaches the survey\'s place")', ld)
        self.assertIn("#define XO_SURVEY_BASE 0x010f0000u", (ROOT / "include/xenos_init.h").read_text(encoding="utf-8"))

    def test_the_kernel_takes_it_first_and_wipes_its_mark(self):
        main = function(MAIN, "void kernel_main(")
        self.assertLess(main.index("xo_leftover_read(&leftover_seen);"),
                        main.index("survey_ok = xo_survey_take((const volatile struct xo_survey *)XO_SURVEY_BASE, &survey_seen);"))
        self.assertLess(main.index("xo_survey_take("), main.index("((volatile struct xo_survey *)XO_SURVEY_BASE)->magic = 0;"))

    def test_the_journal_lines_fit(self):
        self.assertLess(len("RELEVE ANA") + 6 * 12, 100)
        self.assertLess(len("RELEVE ECRAN") + 5 * 14, 100)
        self.assertLess(len("SON AU DEPART :") + 5 * 12 + len(" L12=00000000"), 100)
        self.assertLess(len("RELEVE DU DEPART : IMAGE 8191X8191, VUE 65535X65535, TOTAL 8192X8192, ANA RATES 98"), 100)


if __name__ == "__main__":
    unittest.main()

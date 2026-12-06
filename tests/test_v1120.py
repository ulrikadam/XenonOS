"""V1.12.0 (M142), on Windows x64: the 1080p's trial ("Oui, écris l'essai",
6 December 2026).

kernel/xenos_init.c (xo_xenos_hd) sets the screen in 1080p libxenon's own
way, its text unchanged, with a mode built from the survey of this
console's dashboard (V1.11.0, journal of 6 December 2026, 1 h 24) and the
dashboard's values for the registers libxenon's mode leaves otherwise. Run
here against the board model of tests/xenos_model.py: every graphics
register the survey read ends as the dashboard had it, but the image's
address (the kernel's own) and the colours (the kernel's, as in 720p).
kernel/main.c (the question, the 15 s to keep it, the way back to 720p) is
checked by its form, and the menu by its pages.

What the PC cannot say: that the television shows it. That is the
console's, with the way back to 720p if it does not.
"""
import ctypes
import os
import re
import unittest
from pathlib import Path

from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, MenuInfo, PadState, load_renderer,
                          menu_goto, screen_text, snapshot)
from test_hdd_write import action_number
from test_xenos_init import Report, attach
from xenos_model import BOARDS, Board
from usb_sim import Simulator

ROOT = Path(__file__).resolve().parents[1]
XENOS = (ROOT / "kernel/xenos_init.c").read_text(encoding="utf-8")
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
MENU = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
A, B, X, DOWN = 0x1000, 0x2000, 0x4000, 0x0002

# The graphics registers as this console's dashboard left them in 1080p (the survey, journal of 6 December 2026).
DASHBOARD = {
    0x04a0: 0x00000100, 0x06ac: 0x00000000, 0x2840: 0x1fc59000, 0x2844: 0x00000500, 0x2848: 0x00080000,
    0x6000: 0x00000897, 0x6004: 0x00bf083f, 0x6008: 0x00100000, 0x600c: 0x00000000, 0x6010: 0x00000464,
    0x6014: 0x00290461, 0x6018: 0x00060000, 0x601c: 0x00000000, 0x6020: 0x00000000, 0x6024: 0x09826099,
    0x6028: 0x00010001, 0x6030: 0x00000000, 0x6038: 0x00000000, 0x603c: 0x04010040, 0x6040: 0x04010040,
    0x6044: 0x00000000, 0x6048: 0x00000000, 0x604c: 0x00000000, 0x6050: 0x00000000, 0x6054: 0x00020002,
    0x6058: 0x907f73a1, 0x6060: 0x00000090, 0x6064: 0x03a20090, 0x6068: 0x007503a2, 0x60e8: 0x00000000,
    0x60ec: 0x00000000, 0x6100: 0x00000001, 0x6104: 0x00000002, 0x6108: 0x00000000, 0x6110: 0x1fc59000,
    0x6120: 0x00000500, 0x6124: 0x00000000, 0x6128: 0x00000000, 0x612c: 0x00000000, 0x6130: 0x00000000,
    0x6134: 0x00000500, 0x6138: 0x000002d0, 0x6144: 0x00000000, 0x6148: 0x00000001, 0x6380: 0x00000001,
    0x6384: 0x01000000, 0x6388: 0x00000000, 0x638c: 0x00000000, 0x6390: 0x00008000, 0x6394: 0x00000000,
    0x6398: 0x01000000, 0x639c: 0x00000000, 0x63a0: 0x00008000, 0x63a4: 0x00000000, 0x63a8: 0x00000000,
    0x63ac: 0x01000000, 0x63b0: 0x00008000, 0x63b4: 0x00000000, 0x6484: 0x00000000, 0x6488: 0x00000000,
    0x649c: 0x00000007, 0x64a0: 0x00000002, 0x64c0: 0x00000000, 0x6524: 0x00000000, 0x6528: 0x00000000,
    0x6550: 0x000000ff, 0x6580: 0x00000000, 0x6584: 0x050002d0, 0x6590: 0x00000001, 0x6594: 0x00000504,
    0x65a0: 0x00000000, 0x65b0: 0x00000000, 0x65b4: 0x00aaaaa0, 0x65b8: 0x0003d600, 0x65c0: 0x01000000,
    0x65c4: 0x00aaaaa0, 0x65c8: 0x00035600, 0x65cc: 0x00000000, 0x65d0: 0x00000000, 0x65dc: 0x00000000,
    0x65e8: 0x0000013f, 0x6cbc: 0x00000003, 0x7900: 0x00000001, 0x7938: 0x00000700, 0x793c: 0x00000000,
}
# What stays the kernel's: the image's address, its colours (limited range, as libxenon's 720p), a status bit, and
# libxenon's 0x06ac (1 since its 720p, which works).
KERNELS = {0x06ac, 0x2840, 0x6110, 0x6384, 0x6390, 0x6398, 0x63a0, 0x63ac, 0x63b0, 0x64a0}


def function(text, head):
    start = text.index(head)
    return text[start:text.index("\n}\n", start) + 2]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ModeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def run_on(self, call, **change):
        board = Board(**{**BOARDS["trinity_hdmi"], **change})
        attach(self.lib, board)
        report = Report()
        code = call(board.pvr, ctypes.byref(report))
        return code, report, board

    def test_the_dashboards_1080p_but_the_kernels_image_and_colours(self):
        code, report, board = self.run_on(self.lib.xo_xenos_hd)
        self.assertEqual(code, 0)
        self.assertEqual((report.width, report.height, report.refused, report.stuck, report.failed), (1920, 1080, 0, 0, 0))
        wrong = {reg: (board.gpu.get(reg), want) for reg, want in DASHBOARD.items()
                 if reg not in KERNELS and board.gpu.get(reg) != want}
        self.assertEqual(wrong, {})
        self.assertEqual((board.gpu[0x6110], board.gpu[0x2840]), (0x1e000000, 0x1e000000))   # The kernel's image.
        self.assertEqual((board.gpu[0x6134], board.gpu[0x6138], board.gpu[0x6120]), (1280, 720, 1280))  # Unchanged.

    def test_it_writes_where_libxenons_720p_writes_and_the_dashboards_few_more(self):
        _, _, hd = self.run_on(self.lib.xo_xenos_hd)
        _, _, sd = self.run_on(self.lib.xo_xenos_trial)
        extra = set(hd.gpu) - set(sd.gpu)
        listed = {int(r, 16) for r in re.findall(r"\{(0x[0-9a-f]{4}), 0x[0-9a-f]{8}\}", function(XENOS, "static const struct { unsigned short reg; uint32_t value; } hd_gpu[] = {"))}
        self.assertLessEqual(extra, listed)
        self.assertEqual(len(listed), 16)
        writes = [e for e in hd.events if e.startswith("w ") and not e.startswith("w ec8")]
        self.assertEqual({e.split()[1] for e in writes}, {e.split()[1] for e in sd.events if e.startswith("w ") and not e.startswith("w ec8")})

    def test_another_board_or_cable_is_refused_before_anything_is_written(self):
        for change in (dict(BOARDS["corona_hdmi"]), dict(avpack=0x4c), dict(dve_raw=0x3)):
            code, report, board = self.run_on(self.lib.xo_xenos_hd, **{k: v for k, v in change.items() if k != "pvr"})
            self.assertEqual(code, 6, change)                      # XO_XENOS_NOT_THIS.
            self.assertEqual([e for e in board.events if e.startswith("w ")], [], change)
        code, report, board = self.run_on(self.lib.xo_xenos_hd, silent=True)
        self.assertEqual(code, 1)                                  # No answer: nothing written.
        self.assertEqual([e for e in board.events if e.startswith("w ")], [])


class SourceTests(unittest.TestCase):
    def test_libxenons_text_is_used_and_only_six_ana_values_change(self):
        hd = function(XENOS, "u32 xo_xenos_hd(u32 pvr, struct xo_xenos_report *out) {")
        for call in ("xenos_init_phase0();", "xenos_init_phase1();", "xenos_set_mode(&mode_1080p);",
                     "xenon_smc_ana_write(0xdf, 0);"):
            self.assertIn(call, hd)
        self.assertLess(hd.index("isCoronaOrWinchester()"), hd.index("xenos_init_phase0();"))
        ana = re.findall(r"\{(0x[0-9a-f]{2}), (0x[0-9a-f]{8})\}", XENOS[XENOS.index("hd_ana[] = {"):XENOS.index("hd_gpu[] = {")])
        self.assertEqual([(int(a, 16), int(v, 16)) for a, v in ana], [
            (0x12, 0xf852d750), (0x13, 0x60780898), (0x14, 0x0006d02d), (0x15, 0x52020465), (0xd0, 0x000559d5), (0xd1, 0x000259d5)])
        mode = function(XENOS, "static void hd_mode(void) {")
        for field, value in (("total_width", 2200), ("total_height", 1125), ("active_height", 1080),
                             ("real_active_width", 1920), ("hsync_offset", 191), ("vsync_offset", 41), ("width", 1280),
                             ("height", 720), ("is_progressive", 1), ("hdmi", 1)):
            self.assertIn("mode_1080p.%s = %d;" % (field, value), mode)
        start = XENOS.index("u32 xo_xenos_hd(")
        self.assertGreater(start, XENOS.index("/* LIBXENON-END */"))       # Outside libxenon's text.
        self.assertIn("#ifndef XO_IN_LOADER", XENOS[XENOS.rindex("/* ---- V1.12.0", 0, start) - 40:start])

    def test_the_dashboards_numbers_agree_with_the_mode(self):
        self.assertEqual(DASHBOARD[0x6000], 2200 - 1)
        self.assertEqual(DASHBOARD[0x6010], 1125 - 1)
        self.assertEqual(DASHBOARD[0x6004], 191 << 16 | (1920 + 191))
        self.assertEqual(DASHBOARD[0x6014], 41 << 16 | (1080 + 41))
        self.assertEqual(DASHBOARD[0x6584], 1280 << 16 | 720)


class FormTests(unittest.TestCase):
    def test_from_the_question_only_never_from_the_pc_never_at_power_on(self):
        self.assertEqual(MAIN.count("hd_set();"), 2)                # V1.14.0: and from Reglages, Resolution.
        self.assertIn("hd_set();", function(MAIN, "static void resolution_choose(void) {"))
        self.assertIn("if (action == XO_ACTION_HD_SET) hd_set();", MAIN)
        self.assertEqual(MENU.count("return XO_ACTION_HD_SET;"), 1)
        ask = MENU[MENU.index("    case XO_MENU_ASK_HD:                                /* V1.12.0. */\n        if"):]
        self.assertLess(ask.index("return XO_ACTION_HD_SET;"), ask.index("    case XO_MENU_HD_KEEP:"))
        hd_set = function(MAIN, "static void hd_set(void) {")
        self.assertLess(hd_set.index("if (loop.remote_until || programs_open()) {"), hd_set.index("xo_xenos_hd("))
        self.assertLess(hd_set.index('xo_netlog_line("1080P : ESSAI,'), hd_set.index("xo_xenos_hd("))
        self.assertLess(hd_set.index("device_leave(DEVICE_SCREEN, DEVICE_LEFT_TRIAL);"), hd_set.index("xo_xenos_hd("))
        self.assertLess(hd_set.index("chip_ui.lost = 1;"), hd_set.index("xo_xenos_hd("))
        boot = function(MAIN, "void kernel_main(")
        self.assertNotIn("xo_xenos_hd", boot)

    def test_kept_only_by_the_real_pads_a_within_15_s_else_720p(self):
        self.assertIn("#define HD_KEEP_MS 15000u", MAIN)
        turn = function(MAIN, "static void hd_turn(void) {")
        self.assertIn("if (loop.uptime_ms - hd_try.since >= HD_KEEP_MS) {", turn)   # now - start.
        self.assertIn('hd_back("SANS REPONSE");', turn)
        keep = function(MAIN, "static void hd_keep(void) {")
        self.assertLess(keep.index("if (loop.remote_until) {"), keep.index("hd_try.kept = 1;"))
        back = function(MAIN, "static void hd_back(const char *why) {")
        self.assertIn("u32 code = video_prepare();", back)
        self.assertIn("hd_turn();", MAIN[MAIN.index("    for (;;) {"):])
        self.assertIn('else hd_back("B");', MAIN)

    def test_the_survey_reads_the_total_height_where_libxenon_writes_it(self):
        self.assertIn("survey_gpu(0x6010u)", function(MAIN, "static void survey_log(u32 whole) {"))
        self.assertNotIn("survey_gpu(0x6020u)", MAIN)

    def test_the_version(self):                     # Since V1.13.0 (M143): tests/test_v1130.py.
        version = (ROOT / "include/version.h").read_text(encoding="utf-8")
        self.assertIn('#define XO_VERSION "V1.18.0"', version)
        self.assertIn('#define XO_VERSION_MILESTONE "M150"', version)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class MenuTests(unittest.TestCase):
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

    def lines(self):
        return [line for line in screen_text(self.lib)[:-1] if line]

    def press(self, buttons=0):
        state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
        action = self.lib.xo_menu_input(ctypes.byref(state))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))
        return action

    def test_the_question_then_the_page_to_keep_it(self):
        menu_goto(self.press, self.lines, "ATELIER")
        self.press(A)
        for _ in range(12):
            if "> LE 1080 (ESSAIS, L'ECRAN NE CHANGE PAS)" in self.lines():
                break
            self.press(DOWN)
        self.assertEqual(self.press(A), action_number("XO_ACTION_HD_TRIAL"))
        self.assertEqual(self.press(A), 0)                                      # The question first.
        self.assertEqual(self.lines()[0], "ESSAYER LE 1080P ?")
        self.assertEqual(self.lines()[-1], "A : ESSAYER     B : ANNULER")
        self.assertEqual(self.press(B), action_number("XO_ACTION_HD_TRIAL"))   # Back to the 1080's page.
        self.assertEqual(self.press(A), 0)
        self.assertEqual(self.press(A), action_number("XO_ACTION_HD_SET"))
        self.assertEqual(self.press(A), action_number("XO_ACTION_HD_KEEP"))
        self.assertEqual(self.press(B), action_number("XO_ACTION_HD_BACK"))
        self.lib.xo_menu_hd_page()
        self.assertEqual(self.press(X), action_number("XO_ACTION_HD_TRIAL"))


if __name__ == "__main__":
    unittest.main()

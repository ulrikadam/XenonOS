"""V1.81.0 (the user's "il faut aussi changer l'écran de démarrage du chargeur (xenon.elf) je pense, et l'écran
d'extinction avec une petite animation", 16 December 2026).

- the small loader's screen is the kernel's animation's beginning: its whole filament is, point for point (a few
  levels of light at most), the kernel's image at its 620th millisecond; the loader leaves its mark once it is
  whole, the kernel takes it before anything else and goes on from there on an image of the same size only;
- the power-off's farewell: the start-up's animation backwards and faster, "À bientôt" going, the filament going
  out, then the dark and the end said; drawn after the fade, the journal counting its images;
- the loader still fits where it must (XeLL's 256 KiB image beside its first stage).
tests/test_logo.py draws the loader's screen against a model of its own. Nothing here was observed on a console.
"""
import ctypes
import json
import os
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
sys.path.insert(0, str(ROOT / "scripts"))
from native_video import Config, load_renderer, reference_index  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
LOADER = (ROOT / "loader/loader.c").read_text(encoding="utf-8")
NL = chr(10)
W, H = 1280, 720


class Anim(ctypes.Structure):                           # include/bootanim.h
    _fields_ = [("done", ctypes.c_uint32), ("steps", ctypes.c_uint32), ("label", ctypes.c_char_p), ("scratch", ctypes.c_void_p),
                ("scratch_words", ctypes.c_uint32), ("shown", ctypes.c_uint32), ("last_ms", ctypes.c_uint32), ("started", ctypes.c_uint32)]


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ImageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        import numpy
        cls.lib = load_renderer()
        cls.c = Config(0x1e000000, W, H, W, W * 736 * 4)
        cls.index = numpy.array([[reference_index(x, y, W) for x in range(W)] for y in range(H)])

    def image(self, buf):
        import numpy
        flat = numpy.frombuffer(buf, dtype=numpy.uint32)[self.index]
        return numpy.stack([(flat >> 8) & 255, (flat >> 16) & 255, (flat >> 24) & 255], axis=-1).astype(int)

    def fresh(self):
        return (ctypes.c_uint32 * (self.c.bytes // 4))()

    def test_the_loader_s_whole_filament_is_the_kernel_s_620th_millisecond(self):
        loader, kernel = self.fresh(), self.fresh()
        self.assertEqual(self.lib.xo_boot_screen(ctypes.byref(self.c), loader, 4, 4, 1, b""), 0)
        a = Anim()
        self.assertEqual(self.lib.xo_boot_anim_frame(ctypes.byref(self.c), kernel, ctypes.byref(a), 620, 1), 0)
        apart = abs(self.image(loader) - self.image(kernel))
        self.assertLessEqual(apart.max(), 6)                            # The same image: the kernel goes on from it.
        lit = self.image(kernel).max(axis=-1) > 40
        self.assertGreater(lit.sum(), 3000)                             # (and it is not the dark alone).
        rows = lit.any(axis=1).nonzero()[0]
        self.assertTrue(330 < rows[0] and rows[-1] < 390, (rows[0], rows[-1]))      # A line across the middle.

    def test_the_farewell(self):
        import numpy
        buf, a = self.fresh(), Anim()
        f = self.lib.xo_boot_anim_farewell
        self.assertEqual(f(ctypes.byref(self.c), buf, ctypes.byref(a), 0), 0)
        first = self.image(buf)
        boot, b = self.fresh(), Anim()
        self.lib.xo_boot_anim_frame(ctypes.byref(self.c), boot, ctypes.byref(b), 2240, 1)
        name = slice(300, 420)                                          # The name and its mark, as the start-up's 2 240th ms,
        self.assertLessEqual(abs(first[name] - self.image(boot)[name]).max(), 0)
        words = first[440:470].max(axis=-1)                             # "À bientôt" under it (the start-up has none there).
        self.assertGreater((words > 60).sum(), 100)
        self.assertEqual((self.image(boot)[440:470].max(axis=-1) > 60).sum(), 0)
        seen = []
        for ms in (300, 700, 1000, 1300, 1450):
            self.assertEqual(f(ctypes.byref(self.c), buf, ctypes.byref(a), ms), 0, ms)
            img = self.image(buf)
            seen.append(((img[440:470].max(axis=-1) > 60).sum(), (img.max(axis=-1) > 40).sum()))
        self.assertEqual([w for w, _ in seen][1:], [0, 0, 0, 0])        # The words gone after 700 ms,
        self.assertGreater(seen[0][0], 0)
        self.assertGreater(seen[-1][1], 0)                              # the filament still there near the end,
        self.assertLess(seen[-1][1], seen[3][1])                        # going out into the middle.
        self.assertEqual(f(ctypes.byref(self.c), buf, ctypes.byref(a), 1500), 1)    # Over: the dark only.
        self.assertEqual(self.image(buf).max(), 0)
        self.assertEqual(f(ctypes.byref(self.c), buf, None, 10), 2)
        small = Config(0x1e000000, 600, 400, 608, 608 * 416 * 4)
        self.assertEqual(f(ctypes.byref(small), (ctypes.c_uint32 * (small.bytes // 4))(), ctypes.byref(Anim()), 10), 2)


class SourceTests(unittest.TestCase):
    def test_the_loader_s_mark(self):
        step = function(LOADER, "static void screen_step(u32 done) {")
        self.assertLess(step.index("xo_flush_framebuffer(screen.base, screen.bytes);"), step.index("if (done == LOADER_STEPS) {"))
        self.assertLess(step.index("mark[2] = screen.height;"), step.index("mark[0] = XO_BOOT_MARK_MAGIC;"))     # The magic last.
        self.assertIn("*(volatile u32 *)XO_BOOT_MARK_BASE = 0;", function(LOADER, "static void screen_start(void) {"))
        logo_h = (ROOT / "include/logo.h").read_text(encoding="utf-8")
        self.assertIn("#define XO_BOOT_MARK_BASE 0x010f0800u", logo_h)    # Beside the survey (784 bytes at 0x010f0000).
        self.assertIn("#define XO_BOOT_MARK_MS 620u", logo_h)
        self.assertNotIn("xo_boot_screen", (ROOT / "kernel/main.c").read_text(encoding="utf-8"))    # The loader's alone.

    def test_the_kernel_goes_on_from_it(self):
        take = function(MAIN, "static void boot_mark_take(void) {")
        self.assertIn("mark[0] = 0;", take)                             # Taken once.
        start = MAIN.index("    boot_mark_take();")
        self.assertLess(start, MAIN.index("    xo_leftover_read(&leftover_seen);"))       # First thing, before the survey.
        ahead = function(MAIN, "static void boot_ahead(void) {")
        self.assertIn("boot_mark_width == video.width && boot_mark_height == video.height", ahead)   # The same image only.
        self.assertIn("boot_motion.ahead = XO_BOOT_MARK_MS * (XO_TIMEBASE_HZ / 1000u);", ahead)
        self.assertEqual(MAIN.count("boot_motion.start_tb = timebase_low() - boot_motion.ahead;"), 2)
        self.assertIn("boot_ahead();", function(MAIN, "static void boot_screen_start(void) {"))

    def test_the_farewell_after_the_fade(self):
        goodbye = function(MAIN, "static void ui_goodbye(void) {")
        self.assertLess(goodbye.index("xo_shell_goodbye(&ui_canvas, t);"), goodbye.index("ui_farewell();"))
        farewell = function(MAIN, "static void ui_farewell(void) {")
        self.assertIn("if (over || ms > 2 * XO_BOOT_FAREWELL_MS) break;", farewell)      # Never longer than 3 s.
        self.assertIn("if (bye.scratch) xo_heap_give(bye.scratch);", farewell)
        self.assertIn('"EXTINCTION : AU REVOIR ANIME, IMAGES "', farewell)
        off = MAIN[MAIN.index("        if (action == XO_ACTION_POWER_OFF) {"):]
        self.assertLess(off.index("ui_goodbye();"), off.index("xo_smc_power_off()"))       # Then the power goes.

    def test_the_loader_still_fits(self):
        report = ROOT / "build/build-report.json"
        if not report.exists():
            self.skipTest("no build")
        loader = json.loads(report.read_text(encoding="utf-8"))["loader"]
        self.assertLess(loader["loaded_gzip_bytes"], 64 * 1024)         # As M118 had it: far under XeLL's room.

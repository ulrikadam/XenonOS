"""V1.55.0 (the user's "au démarrage de XenonOS on n'exploite pas le plein potentiel de la Xbox 360 comme le fait
l'OS d'origine", then "Oui, étape 1", 12 December 2026; docs/DEMARRAGE-ANIME.md): the start-up screen alive.

- a helper thread (5, 4, 3 or 2, never 1, which watches thread 0) draws it about thirty times a second
  (kernel/bootanim.c): the bar reaching the steps without a jump and a light running along it, a halo breathing
  around the logo's rounded frame, lights rising behind, three dots after the words;
- thread 0 only gives it the steps and the words; it holds the job (asks it to stop, waits for it) before the
  1080p's settings, the chip's start and the menu, and a fault of thread 0 stops it before the report is drawn;
- without a free thread the screen stays as before, still; the loader's start-up screen (kernel/logo.c) is the
  same, and the loader does not change.

V1.77.0 (the user's "le démarrage animé" of the draft "Arc"): the animation itself is XenonOS's own start-up now: on
the dark, a filament of light, the lines of xenon's light rising from it and coming down to a mark, the name in the
large light letters, then the words of the step and a fine line that fills. What the helper thread does and when it
is held have not changed; an image is made apart (in memory lent) and copied tile by tile, or drawn straight.
"""
import ctypes
import os
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
from native_video import Config, load_renderer, reference_index  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
ANIM = (ROOT / "kernel/bootanim.c").read_text(encoding="utf-8")
BUILD = (ROOT / "scripts/build.py").read_text(encoding="utf-8")
NL = chr(10)
W, H = 1280, 720
LOGO = 216
X, Y = (W - LOGO) // 2, (H - LOGO) // 2 - H // 14
BAR_X, BAR_Y = (W - 240) // 2, Y + LOGO + 40
BACKGROUND = 0x28181000


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


class Anim(ctypes.Structure):                           # include/bootanim.h, struct xo_boot_anim
    _fields_ = [("done", ctypes.c_uint32), ("steps", ctypes.c_uint32), ("label", ctypes.c_void_p), ("scratch", ctypes.c_void_p),
                ("scratch_words", ctypes.c_uint32), ("shown", ctypes.c_uint32), ("last_ms", ctypes.c_uint32), ("started", ctypes.c_uint32)]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class AnimTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()
        table = re.search(r"xo_xenon_lines\[XO_XENON_LINES\]\[2\] = \{(.*?)\};", (ROOT / "kernel/shell.c").read_text(encoding="utf-8"), re.S)
        pairs = re.findall(r"\{(\d+), 0x([0-9a-f]{6})u\}", table.group(1))
        assert len(pairs) == 19
        cls.lines = [(W // 2 - 260 + 520 * int(place) // 1000, int(colour, 16)) for place, colour in pairs]

    def setUp(self):
        self.config = Config(0x1e000000, W, H, W, W * 736 * 4)
        self.fb = (ctypes.c_uint32 * (self.config.bytes // 4))()
        self.scratch = (ctypes.c_uint32 * (640 * 320))()
        self.label = ctypes.create_string_buffer(b"CLE USB")
        self.anim = Anim(0, 11, ctypes.addressof(self.label), ctypes.addressof(self.scratch), len(self.scratch), 0, 0, 0)

    def frame(self, ms, whole=0):
        return self.lib.xo_boot_anim_frame(ctypes.byref(self.config), self.fb, ctypes.byref(self.anim), ms, whole)

    def light(self, x, y):
        word = self.fb[reference_index(x, y, W)]
        return ((word >> 8) & 0xff) + ((word >> 16) & 0xff) + ((word >> 24) & 0xff)

    def lit(self, y, least=200):
        return [x for x in range(W) if self.light(x, y) >= least]

    def tall(self, x, bottom=512):
        rows = [y for y in range(192, bottom) if self.light(x, y) >= 100]
        return (rows[0], rows[-1] + 1) if rows else (0, 0)

    def test_the_dark_everywhere_first(self):
        for i in range(len(self.fb)):
            self.fb[i] = 0x28181000                                            # What the loader left: its own screen.
        self.assertEqual(self.frame(0), 0)
        self.assertTrue(all(self.light(x, y) == 0 for y in range(0, H, 9) for x in range(0, W, 7)))
        self.fb[reference_index(40, 40, W)] = 0xffffff00                       # Later, only the stage is made again,
        self.frame(33)
        self.assertEqual(self.light(40, 40), 0x2fd)
        self.frame(66, 1)                                                      # unless the whole image is asked.
        self.assertEqual(self.light(40, 40), 0)

    def test_the_filament_grows_from_the_middle(self):
        wide = []
        for ms in (60, 150, 300, 620):
            self.frame(ms)
            lit = self.lit(H // 2, 600)
            self.assertTrue(lit, ms)
            self.assertLess(abs((lit[0] + lit[-1] + 1) - W), 3, ms)              # About the middle.
            wide.append(lit[-1] + 1 - lit[0])
        self.assertEqual(wide, sorted(wide))
        self.assertLess(wide[0], 200)
        self.assertGreater(wide[-1], 500)
        self.assertEqual(self.lit(H // 2 - 45, 60) + self.lit(H // 2 + 45, 60), [])   # A line and its glow, no more.
        self.frame(1300)
        self.assertEqual(self.lit(H // 2, 600), [])                              # Gone, once the lines stand.

    def test_xenons_lines_rise_the_nearest_first(self):
        self.frame(650)
        for x, _ in self.lines:                                                # None yet: the filament and its glow only.
            top, bottom = self.tall(x)
            self.assertTrue(top >= H // 2 - 35 and bottom <= H // 2 + 35, x)
        self.frame(1000)
        middle, edge = self.tall(self.lines[9][0]), self.tall(self.lines[0][0])
        self.assertGreater(middle[1] - middle[0], edge[1] - edge[0] + 30)
        self.frame(1640)
        for x, colour in self.lines:                                           # All of them standing: 150 points, about the middle.
            top, bottom = self.tall(x)
            self.assertLess(abs(bottom - top - 150), 3, x)
            self.assertLess(abs(top + bottom - H), 3, x)
            word = self.fb[reference_index(x + 1, H // 2, W)]                  # Its own colour (a neighbour's glow may tint it).
            for shift, here in ((16, (word >> 8) & 0xff), (8, (word >> 16) & 0xff), (0, (word >> 24) & 0xff)):
                self.assertLess(abs(((colour >> shift) & 0xff) - here), 48, x)

    def test_they_come_down_to_a_mark_over_the_name(self):
        self.frame(600)
        self.assertEqual(self.lit(400, 60), [])                                # No name yet.
        self.frame(3300)
        for x, _ in self.lines:
            top, bottom = self.tall(x, 346)                                    # Above the name.
            self.assertLess(abs(bottom - top - 13), 2, x)                      # The mark: 13 points high,
            self.assertLess(abs(top + bottom - 2 * (H // 2 - 33)), 3, x)        # 33 above the middle.
        ink = [x for y in range(372, 424, 4) for x in self.lit(y, 500)]
        self.assertTrue(ink)
        self.assertLess(abs(min(ink) + max(ink) - W), 12)                      # The name, about the middle,
        self.assertGreater(max(ink) - min(ink), 300)                           # its letters set apart.
        before = max(ink) - min(ink)
        self.setUp()
        self.frame(2000)
        early = [x for y in range(372, 424, 4) for x in self.lit(y, 60)]
        self.assertGreater(max(early) - min(early), before + 60)               # Further apart while it appears.

    def test_the_words_and_the_line_of_the_steps(self):
        def words():
            return [(x, y) for y in range(452, 478) for x in range(480, 800) if self.light(x, y) >= 150]

        def line():
            return len(self.lit(493, 600))

        self.frame(2200)
        self.assertEqual(words(), [])
        self.assertEqual(line(), 0)
        self.frame(4000)
        first = words()
        self.assertTrue(first)
        self.assertEqual(line(), 0)                                            # No step done.
        self.anim.done = 6
        seen, at = [], 4033
        for _ in range(60):
            self.frame(at)
            seen.append(line())
            at += 33
        self.assertEqual(seen, sorted(seen))                                   # Never back,
        self.assertLess(max(b - a for a, b in zip(seen, seen[1:])), 40)        # never a jump,
        self.assertLess(abs(seen[-1] - 240 * 6 // 11), 3)                      # and there: six steps of eleven.
        other = ctypes.create_string_buffer(b"CONNEXION AU WIFI")
        self.anim.label = ctypes.addressof(other)
        self.frame(at)
        self.assertNotEqual(words(), first)                                    # Other words: at the next image.

    def test_made_apart_or_straight_the_same_image(self):
        for ms in (0, 200, 700, 1200, 1800, 2400, 5000):
            self.setUp()
            self.anim.done = 4
            self.frame(ms)
            apart = bytes(self.fb)
            self.setUp()
            self.anim.done = 4
            self.anim.scratch = None                                           # No memory lent: straight on the screen.
            self.anim.scratch_words = 0
            self.frame(ms)
            self.assertEqual(bytes(self.fb), apart, ms)
        for y in range(0, H, 5):                                               # And nothing outside the stage.
            for x in range(0, W, 5):
                if not (320 <= x < 960 and 192 <= y < 512):
                    self.assertEqual(self.light(x, y), 0, (x, y))

    def test_too_small_an_image(self):
        small = Config(0x1e000000, 320, 240, 320, 320 * 256 * 4)
        self.assertEqual(self.lib.xo_boot_anim_frame(ctypes.byref(small), self.fb, ctypes.byref(self.anim), 0, 1), 1)
        self.assertEqual(set(self.fb[:4096]), {0})


class FormTests(unittest.TestCase):
    def test_a_helper_never_thread_1(self):
        go = function(MAIN, "static void boot_motion_go(void) {")
        self.assertIn("static const u32 order[4] = {5u, 4u, 3u, 2u};", go)
        self.assertIn("xo_smp_run_on(order[k], boot_motion_job, 0)", go)
        self.assertNotIn("xo_smp_run(boot_motion_job", MAIN)

    def test_held_before_the_screen_changes_hands(self):
        hd = function(MAIN, "static void hd_boot(void) {")
        self.assertLess(hd.index("boot_motion_hold();"), hd.index("xo_xenos_hd(cpu_version()"))
        self.assertLess(MAIN.index("            boot_motion_hold();                 /* V1.55.0: the image is the chip's for a moment. */"),
                        MAIN.index("            chip_ui_boot();\n            boot_screen_again();"))
        end = function(MAIN, "static void boot_screen_end(void) {")
        self.assertLess(end.index("boot_motion_hold();"), end.index("ui_draw(1);"))
        crash = function(MAIN, "__attribute__((noreturn)) void xo_crash_main(void) {")
        self.assertLess(crash.index("boot_motion.stop = 1;"), crash.index("xo_screen_crash("))
        hold = function(MAIN, "static void boot_motion_hold(void) {")
        self.assertIn("xo_smp_wait(boot_motion.helper, &frames, 100u)", hold)

    def test_the_job_touches_the_image_only(self):
        self.assertNotRegex(ANIM, r"xo_mmio|xo_usb|xo_fat|xo_net|#include\s*<")
        job = function(MAIN, "static u32 boot_motion_job(void *argument) {")
        self.assertNotRegex(job, r"xo_netlog|xo_console|xo_mmio|publish")
        self.assertIn("xo_flush_framebuffer(video.base, video.bytes);", job)

    def test_the_loader_unchanged(self):
        loader = BUILD[BUILD.index("loader_sources = ["):]
        loader = loader[:loader.index("]")]
        self.assertNotIn("bootanim", loader)
        self.assertIn('"kernel/bootanim.c"', BUILD)
        self.assertIn("V1.55.0", (ROOT / "docs/DEMARRAGE-ANIME.md").read_text(encoding="utf-8"))

    def test_the_journal_says_it(self):
        self.assertIn('"DEMARRAGE : ECRAN ANIME, "', MAIN)

    def test_thread_0_draws_the_same_screen_when_there_is_no_job(self):
        # V1.77.0: held, not started yet, or no free thread: one image of the animation, settled when the job never drew.
        show = function(MAIN, "static void boot_screen_show(u32 done) {")
        self.assertIn("if (!boot_motion.frames && since < BOOT_SETTLED_MS) since = BOOT_SETTLED_MS;", show)
        self.assertIn("xo_boot_anim_frame(&video, (volatile u32 *)video.base, &boot_motion.anim, since, done == 0u || boot_whole)", show)
        self.assertNotIn("xo_boot_screen(", MAIN)                              # The loader's screen is the loader's only.
        go = function(MAIN, "static void boot_motion_go(void) {")
        self.assertIn("boot_motion.anim.scratch = xo_heap_take(BOOT_SCRATCH_BYTES, XO_OWNER_KERNEL);", go)
        self.assertIn("(void)xo_canvas_begin(&first, &video, (volatile u32 *)video.base);", go)
        end = function(MAIN, "static void boot_screen_end(void) {")
        self.assertIn("if (boot_motion.anim.scratch) xo_heap_give(boot_motion.anim.scratch);", end)


if __name__ == "__main__":
    unittest.main()

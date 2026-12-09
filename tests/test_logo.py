"""XenonOS's logo and its start-up screen (M122, kernel/logo.c,
kernel/logo_data.c, scripts/make_logo.py, docs/LOGO.md).

On Windows x64, the kernel's own drawing code: the screen it draws, word
for word, against a model built from the script's picture of the tile, the
kernel's font for the small texts and the bar's arithmetic; the bar moving
one step at a time and touching nothing else; a step past the end, no
step at all, images too small (nothing drawn). The generated data is the
script's. Each rule taken out (FAULTS) is noticed. By form: when the screen
is shown during the start, and what ends it.

Nothing here was observed on a console.
"""
import ctypes
import os
import re
import sys
import unittest
from pathlib import Path

from native_video import BACKGROUND, Config, load_renderer, load_variant, reference_index

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import make_logo  # noqa: E402
from parties import part  # noqa: E402

LILAC, TILE, GREY, TRACK, FILL = 0xffb0b900, 0x3f181700, 0xb0908000, 0x552f2a00, 0xff7b8f00
SIZE, BAR_W, BAR_H = 216, 240, 8
GARBAGE = 0x12345678
_rows = None


def rows():
    global _rows
    if _rows is None:
        _rows = make_logo.render()
    return _rows


def config(width, height, pitch):
    lines = (height + 31) // 32 * 32
    return Config(0x1e000000, width, height, pitch, pitch * lines * 4)


def buffer(c, value):
    n = c.bytes // 4
    return (ctypes.c_uint32 * n)(*([value] * n))


def model(lib, c, done, steps, label=b"DEMARRAGE"):
    """The screen expected: the background, the tile, its texts, the label, the bar."""
    ref = buffer(c, BACKGROUND)
    x0, y0 = (c.width - SIZE) // 2, (c.height - SIZE) // 2 - c.height // 14
    for j, row in enumerate(rows()):
        for i, p in enumerate(row):
            ref[reference_index(x0 + i, y0 + j, c.pitch)] = make_logo.word(p)
    bar_x, bar_y = (c.width - BAR_W) // 2, y0 + SIZE + 40
    for x, y, scale, text, ink, ground in ((x0 + 14, y0 + 12, 3, b"54", LILAC, TILE),
                                           (x0 + 45, y0 + 177, 3, b"XenonOS", LILAC, TILE),
                                           ((c.width - 12 * len(label[:32])) // 2, bar_y + BAR_H + 16, 2, label[:32], GREY,
                                            BACKGROUND)):
        for k, ch in enumerate(text):
            lib.xo_video_cell(ctypes.byref(c), ref, x + k * 6 * scale, y, scale, bytes([ch]), ink, ground)
    steps = steps or 1
    filled = BAR_W * min(done, steps) // steps
    for y in range(bar_y, bar_y + BAR_H):
        for x in range(bar_x, bar_x + BAR_W):
            ref[reference_index(x, y, c.pitch)] = FILL if x < bar_x + filled else TRACK
    return ref


def scenario(lib):
    c = config(1280, 720, 1280)
    buf = buffer(c, GARBAGE)
    if lib.xo_boot_screen(ctypes.byref(c), buf, 0, 6, 1, b"DEMARRAGE") or list(buf) != list(model(lib, c, 0, 6)):
        return "the screen as it starts"
    for done in range(1, 7):                                  # The bar alone, one step at a time.
        if lib.xo_boot_screen(ctypes.byref(c), buf, done, 6, 0, b"DEMARRAGE") or list(buf) != list(model(lib, c, done, 6)):
            return "step %d" % done
    if lib.xo_boot_screen(ctypes.byref(c), buf, 9, 6, 0, b"DEMARRAGE") or list(buf) != list(model(lib, c, 6, 6)):
        return "a step past the end"
    if lib.xo_boot_screen(ctypes.byref(c), buf, 0, 0, 1, b"DEMARRAGE") or list(buf) != list(model(lib, c, 0, 1)):
        return "no step at all"
    # M123: the loader's word, and one longer than allowed (cut at 32 characters).
    for label in (b"CHARGEMENT", b"X" * 40):
        buf = buffer(c, GARBAGE)
        if lib.xo_boot_screen(ctypes.byref(c), buf, 2, 4, 1, label) or list(buf) != list(model(lib, c, 2, 4, label)):
            return "the word " + label[:12].decode()
    small = config(640, 480, 640)
    buf = buffer(small, GARBAGE)
    if lib.xo_boot_screen(ctypes.byref(small), buf, 3, 6, 1, b"DEMARRAGE") or list(buf) != list(model(lib, small, 3, 6)):
        return "a 640 x 480 screen"
    for width, height, pitch in ((300, 480, 320), (640, 340, 640)):
        tiny = config(width, height, pitch)
        buf = buffer(tiny, GARBAGE)
        if lib.xo_boot_screen(ctypes.byref(tiny), buf, 0, 6, 1, b"DEMARRAGE") != 1 or any(w != GARBAGE for w in buf):
            return "a %d x %d screen drawn" % (width, height)
    return None


FAULTS = [
    ("a run one pixel short", "u32 n = xo_logo_runs[k] + 1u, index", "u32 n = xo_logo_runs[k], index"),
    ("rows of another width", "y + at / XO_LOGO_SIZE, c->pitch)", "y + at / (XO_LOGO_SIZE - 1u), c->pitch)"),
    ("no background", "        xo_video_fill(c, fb, XO_BACKGROUND_NORMAL);\n", ""),
    ("54 moved", "x + 14u, y + 12u", "x + 15u, y + 12u"),
    ("another colour for the texts", "#define LILAC 0xffb0b900u", "#define LILAC 0xffb0b800u"),
    ("the bar past its steps", "    if (done > steps) done = steps;\n", ""),
    ("the bar from the wrong side", "rect(c, fb, bar_x, bar_y, filled, XO_BOOT_BAR_HEIGHT, FILL);",
     "rect(c, fb, bar_x + XO_BOOT_BAR_WIDTH - filled, bar_y, filled, XO_BOOT_BAR_HEIGHT, FILL);"),
    ("a narrow image let in", "c->width < 320u || ", ""),
    ("the logo lower", "- c->height / 14u;", "- c->height / 15u;"),
    ("a word past its length", "while (label && label[n] && n < XO_BOOT_LABEL_MOST) n++;",
     "while (label && label[n] && n < XO_BOOT_LABEL_MOST + 8u) n++;"),
]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ScreenTests(unittest.TestCase):
    def test_the_screen_drawn(self):
        self.assertIsNone(scenario(load_renderer()))

    # V1.21.1: the loop in two parts (tests/parties.py), each a test that another process may run.
    PARTS = 2

    def rules_taken_out(self, number):
        for name, old, new in part(FAULTS, number, self.PARTS):
            with self.subTest(fault=name):
                self.assertIsNotNone(scenario(load_variant("kernel/logo.c", old, new)), name)

    def test_each_rule_taken_out_is_noticed(self):
        self.rules_taken_out(0)

    def test_each_rule_taken_out_is_noticed_2(self):
        self.rules_taken_out(1)


class DataTests(unittest.TestCase):
    def test_the_scripts_data(self):
        self.assertEqual((ROOT / "kernel/logo_data.c").read_text(encoding="utf-8"), make_logo.c_source(rows()))

    def test_runs_cover_the_tile(self):
        palette, runs = make_logo.encode(rows())
        self.assertLessEqual(len(palette), 256)
        self.assertEqual(sum(runs[k] + 1 for k in range(0, len(runs), 2)), SIZE * SIZE)
        self.assertTrue(all(runs[k] < len(palette) for k in range(1, len(runs), 2)))
        # The four colours of the drawing are there, unmixed, and the corners are the background.
        for colour in (make_logo.BACKGROUND, make_logo.EDGE, make_logo.TILE, make_logo.INK):
            self.assertIn(colour, palette)
        self.assertEqual(rows()[0][0], make_logo.BACKGROUND)
        self.assertEqual(make_logo.word(make_logo.BACKGROUND), BACKGROUND)
        self.assertEqual(make_logo.word(make_logo.TILE), TILE)
        self.assertEqual(make_logo.word(make_logo.EDGE), FILL)


class FormTests(unittest.TestCase):
    def setUp(self):
        self.main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        self.boot = self.main[self.main.index("void kernel_main(u32 dtb, u32 entry, u32 pir) {"):]

    def body(self, name):
        text = self.main[self.main.index(name):]
        return text[:text.index("\n}\n")]

    def test_from_the_screen_to_the_launcher(self):
        boot = self.boot
        marks = ["    display = !xenonos_mailbox.video_error;", "    boot_screen_start();",
                 "        xo_screen_boot(", "    xo_smp_start();", "    boot_screen_show(1);", "    boot_screen_show(2);",
                 "    boot_screen_show(3);", "    boot_screen_show(4);", "    boot_screen_show(5);", "    boot_screen_wait();",   # V1.23.9.
                 "    for (;;) {"]
        at = [boot.index(m) for m in marks]
        self.assertEqual(at, sorted(at))
        for m in marks[1:-1]:
            self.assertEqual(self.main.count(m.strip()), 1, m)
        self.assertIn("#define BOOT_STEPS 11u", self.main)      # V1.23.9, V1.24.1: five more in the loop.

    def test_held_text_and_the_way_out(self):
        start = self.body("static void boot_screen_start(void) {")
        self.assertIn("    if (!display || xenonos_mailbox.selftest_error) return;", start)    # A failed self-test shows.
        self.assertLess(start.index("xo_console_hold(1);"), start.index("boot_screen_show(0);"))
        end = self.body("static void boot_screen_end(void) {")
        self.assertLess(end.index("ui_draw(1);"), end.index("    if (!ui.on) xo_console_hold(0);"))
        show = self.body("static void boot_screen_show(u32 done) {")
        self.assertIn("xo_console_hold(0);", show)                         # Too small an image: the text.
        crash = (ROOT / "kernel/screen.c").read_text(encoding="utf-8")
        crash = crash[crash.index("xo_screen_crash("):]
        self.assertIn("xo_console_init(", crash)                            # A crash screen shows, held or not.
        console = (ROOT / "kernel/console.c").read_text(encoding="utf-8")
        self.assertIn("    con.page = con.hold = 0;", console[console.index("u32 xo_console_init("):])

    def test_only_drawing(self):
        logo = (ROOT / "kernel/logo.c").read_text(encoding="utf-8")
        self.assertEqual(re.findall(r"xo_mmio_\w+|xo_gpu_\w+|xo_smc_\w+", logo), [])


if __name__ == "__main__":
    unittest.main()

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


# V1.81.0: the small loader's screen is the beginning of the kernel's animation: the dark, and xenon's filament, as
# long as the loading is far. Its model, written apart from kernel/logo.c: the same glows (kernel/bootanim.c's), each
# point by how many of sixteen samples fall inside, laid over what is there; then the white line.
GLOWS = [(30, 0x785aff, 12), (22, 0x8266ff, 16), (15, 0x8c96ff, 24), (9, 0xa9b4ff, 36), (5, 0xcfd8ff, 56), (3, 0xe8ecff, 90)]


def words(buf, c):
    import numpy
    flat = numpy.frombuffer(buf, dtype=numpy.uint32).copy()
    index = numpy.array([[reference_index(x, y, c.pitch) for x in range(c.width)] for y in range(c.height)])
    return flat, index


def model(c, done, steps, before, whole):
    """The image expected, from `before` (the words as they were, flat), as a flat array of words."""
    import numpy
    flat, index = before.copy(), INDEX(c)
    steps = steps or 1
    done = min(done, steps)
    s = lambda v: v * c.height // 720
    cx, cy, full, most = c.width // 2, c.height // 2, s(520), s(30)
    w, thick = full * done // steps, (s(2) or 1)
    if whole:
        flat[:] = 0
    else:
        for y in range(cy - most - 1, cy + most + 1):
            for x in range(cx - full // 2 - most - 1, cx + full // 2 + most + 1):
                flat[index[y][x]] = 0
    if w < 2:
        return flat
    x0, x1 = cx - w // 2, cx - w // 2 + w
    for r_, rgb, alpha in GLOWS:
        r = s(r_)
        ys, xs = numpy.mgrid[cy - r:cy + r, x0 - r:x1 + r]
        inside = numpy.zeros(ys.shape, dtype=numpy.int64)
        for q in range(16):
            sx, sy = 8 * xs + 1 + 2 * (q & 3), 8 * ys + 1 + 2 * (q >> 2)
            ex = numpy.clip(sx, 8 * x0, 8 * x1)
            inside += ((sx - ex) ** 2 + (sy - 8 * cy) ** 2 <= 64 * r * r)
        at = numpy.array([[index[y][x] for x in range(x0 - r, x1 + r)] for y in range(cy - r, cy + r)])
        a_ = alpha * inside // 16
        a = a_ + (a_ >> 7)
        b = 256 - a
        old = flat[at].astype(numpy.int64)
        blue = (((old >> 24) & 255) * b + (rgb & 255) * a) >> 8
        green = (((old >> 16) & 255) * b + ((rgb >> 8) & 255) * a) >> 8
        red = (((old >> 8) & 255) * b + ((rgb >> 16) & 255) * a) >> 8
        flat[at] = numpy.where(inside > 0, (blue << 24) | (green << 16) | (red << 8), old).astype(numpy.uint32)
    for y in range(cy - thick // 2, cy - thick // 2 + thick):
        for x in range(x0, x1):
            flat[index[y][x]] = 0xffffff00
    return flat


_index = {}


def INDEX(c):
    key = (c.width, c.height, c.pitch)
    if key not in _index:
        _index[key] = [[reference_index(x, y, c.pitch) for x in range(c.width)] for y in range(c.height)]
    return _index[key]


def scenario(lib):
    import numpy
    c = config(1280, 720, 1280)
    buf = buffer(c, GARBAGE)
    before = numpy.frombuffer(buf, dtype=numpy.uint32).copy()
    if lib.xo_boot_screen(ctypes.byref(c), buf, 0, 4, 1, b"") or not (numpy.frombuffer(buf, dtype=numpy.uint32) == model(c, 0, 4, before, 1)).all():
        return "the screen as it starts"
    for done in range(1, 5):                                  # The filament alone, one step at a time.
        before = numpy.frombuffer(buf, dtype=numpy.uint32).copy()
        if lib.xo_boot_screen(ctypes.byref(c), buf, done, 4, 0, b"") or not (numpy.frombuffer(buf, dtype=numpy.uint32) == model(c, done, 4, before, 0)).all():
            return "step %d" % done
    before = numpy.frombuffer(buf, dtype=numpy.uint32).copy()
    if lib.xo_boot_screen(ctypes.byref(c), buf, 9, 4, 0, b"") or not (numpy.frombuffer(buf, dtype=numpy.uint32) == model(c, 4, 4, before, 0)).all():
        return "a step past the end"
    buf = buffer(c, GARBAGE)                                  # Not whole: only the filament's band is touched.
    lib.xo_boot_screen(ctypes.byref(c), buf, 2, 4, 0, b"CHARGEMENT")
    flat = numpy.frombuffer(buf, dtype=numpy.uint32)
    if flat[INDEX(c)[0][0]] != GARBAGE or flat[INDEX(c)[719][1279]] != GARBAGE or flat[INDEX(c)[360][640]] != 0xffffff00:
        return "the band alone"
    for width, height, pitch in ((620, 480, 640), (1280, 380, 1280)):
        tiny = config(width, height, pitch)
        buf = buffer(tiny, GARBAGE)
        if lib.xo_boot_screen(ctypes.byref(tiny), buf, 0, 4, 1, b"") != 1 or any(w != GARBAGE for w in buf):
            return "a %d x %d screen drawn" % (width, height)
    return None


FAULTS = [
    ("no dark first", "        xo_video_fill(c, fb, 0);                    /* The dark, everywhere. */\n", ""),
    ("the band not dark again", "c->pitch)] = 0;\n    }\n    if (w < 2) return 0;", "c->pitch)] |= 0u;\n    }\n    if (w < 2) return 0;"),
    ("a glow of another colour", "{30, 0x785affu, 12}", "{30, 0x005affu, 12}"),
    ("the filament past its steps", "    if (done > steps) done = steps;\n", ""),
    ("the line not white", "c->pitch)] = 0xffffff00u;", "c->pitch)] = 0xfffffe00u;"),
    ("a narrow image let in", "c->width < 640u || ", ""),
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

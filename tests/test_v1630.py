"""V1.63.0 (the user's "Thèmes par la puce", then "Oui, étape 1", 15 December 2026): the first step of the menu
drawn by the chip. His journals (452 samples): an image of the menu that moves takes the processor 16 to 21 ms to
draw and 7 to 10 ms to show, about thirty a second on a screen that shows sixty.

When the section or the page changes, the new face is drawn once, as it will be at rest, on a second layer; the
chip then moves the face before out and the new one in, an image at each blank, the processor drawing no face
meanwhile. The top of the face stays: the face is cut along a row nothing is drawn on (136 of 720 between two
sections, 74 to or from a page).

- the reckoning (where the bands are, which way, the cut), compiled as it is;
- the bands' corners and the pose the chip is given, against the whole image's own corners;
- "nothing is drawn on the cut", on the real faces of every theme; a question over the whole image is refused;
- the face drawn at rest at once is the face at rest; once settled nothing of it moves again;
- "glissement=non" in a theme; the check at power-on; any doubt and the face changes as before.
The chip itself is not on the PC: that it puts a moved object where the pose says is what the power-on's check
reads back on the console. Nothing here was observed on a console.
"""
import ctypes
import os
import struct
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig  # noqa: E402
from native_video import DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, MenuInfo, PadState, load_renderer  # noqa: E402
from test_interface import LIST_BYTES, Canvas, Status, reference_index  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
PAINT = (ROOT / "kernel/paint.c").read_text(encoding="utf-8")
SHELL = (ROOT / "kernel/shell.c").read_text(encoding="utf-8")
THEME = (ROOT / "kernel/theme.c").read_text(encoding="utf-8")
XE = (ROOT / "kernel/xe_draw.c").read_text(encoding="utf-8")
NL = chr(10)
SLIDE = 9                                           # XO_THEME_SLIDE.
W, H = 1280, 720
RB, RIGHT, LEFT, A, B = 0x0200, 0x0008, 0x0004, 0x1000, 0x2000
CUT_SECTIONS, CUT_PAGE = 136, 74
QUIET = []                                          # Hooks kept for good.


def quiet_bus(lib):
    """The menu's pages are opened here one after the other. Should one of them ask a device, it meets a bus that
    answers nothing and never ends: not the hooks a module run before in the same process may have left, freed."""
    hooks = (READ_HOOK(lambda address: 0), WRITE_HOOK(lambda address, value: None), DELAY_HOOK(lambda ms: None))
    QUIET.append(hooks)
    lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in hooks))


def bare_menu(lib):
    """15 December 2026: the menu keeps what its caller gave it and does not copy: the consoles' logos, the
    programs' and games' pictures, a search's room. A module run before in the same process (tests/test_v1330.py's
    Shelf) may have left some there and Python given their memory back since: the faces drawn here, which open
    every page, then read memory that is no longer there (a whole lot of modules lost, now and then, as the
    modules happened to be dealt to the processes; reproduced at will with logos in memory given back to Windows).
    So these faces start from the menu a process has at its start: nothing of the caller's."""
    lib.xo_menu_set_logos(None, None, None, None, 0)
    lib.xo_menu_set_homebrew_logo(None, 0)
    lib.xo_menu_set_consoles(None, None, 0)
    lib.xo_menu_set_console_places(None, None, 0)
    lib.xo_menu_set_favorites(0)
    lib.xo_menu_set_games(None, None, None, None, 0)
    lib.xo_menu_set_programs(None, None, None, 0)
    lib.xo_menu_set_search_room(None, 0)


def apart(a, b):
    """The largest difference between two images' bytes."""
    return 0 if a == b else max(abs(x - y) for x, y in zip(a, b))


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


def reckoning():
    at = MAIN.index("#define SLIDE_MS 280u")
    return MAIN[at:MAIN.index("/* ---- the slide's reckoning ends ---- */")]


def run(name, source):
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    path = out / (name + ".c")
    path.write_text(source, encoding="utf-8", newline=NL)
    exe = out / (name + ".exe")
    subprocess.run([find_zig(), "cc", "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror", str(path), "-o", str(exe)], check=True)
    return subprocess.run([str(exe)], capture_output=True, text=True, check=True).stdout


RECKONING = r"""
#include <stdio.h>
typedef unsigned int u32;
@RECKONING@
int main(void) {
    u32 wrong = 0, forward = 9;
    int new_at, old_at;
    wrong += (slide_cut(720, SLIDE_SECTIONS) != 136u || slide_cut(720, SLIDE_PAGE) != 74u) << 0;
    /* Along the slide: from nothing to all, never back, most of the way in its first half. */
    wrong += (slide_eased(0) != 0u || slide_eased(SLIDE_MS) != 256u || slide_eased(100000u) != 256u) << 1;
    for (u32 ms = 1; ms <= SLIDE_MS; ++ms) wrong += (slide_eased(ms) < slide_eased(ms - 1u)) << 2;
    wrong += (slide_eased(SLIDE_MS / 2u) < 256u * 3u / 4u) << 3;
    /* The two bands side by side all along, a screen apart: never a gap, never one over the other. */
    for (u32 ms = 0; ms <= SLIDE_MS + 20u; ++ms) {
        slide_places(1280, 1, ms, &new_at, &old_at);
        wrong += (new_at - old_at != 1280 || new_at < 0 || new_at > 1280) << 4;
        slide_places(1280, 0, ms, &new_at, &old_at);
        wrong += (old_at - new_at != 1280 || new_at > 0 || new_at < -1280) << 5;
    }
    slide_places(1280, 1, 0, &new_at, &old_at);
    wrong += (new_at != 1280 || old_at != 0) << 6;               /* Forward: the new one from the right. */
    slide_places(1280, 1, SLIDE_MS, &new_at, &old_at);
    wrong += (new_at != 0 || old_at != -1280) << 7;              /* At the end each at its place, the old one gone. */
    slide_places(1280, 0, 0, &new_at, &old_at);
    wrong += (new_at != -1280 || old_at != 0) << 8;
    /* What asks for it. */
    wrong += (slide_asked(0, 2, 0, 3, 7, &forward) != SLIDE_SECTIONS || forward != 1u) << 9;     /* The next section. */
    wrong += (slide_asked(0, 3, 0, 2, 7, &forward) != SLIDE_SECTIONS || forward != 0u) << 10;    /* The one before. */
    wrong += (slide_asked(0, 6, 0, 0, 7, &forward) != SLIDE_SECTIONS || forward != 1u) << 11;    /* Round the end. */
    wrong += (slide_asked(0, 0, 0, 6, 7, &forward) != SLIDE_SECTIONS || forward != 0u) << 12;
    wrong += (slide_asked(0, 2, 1, 2, 7, &forward) != SLIDE_PAGE || forward != 1u) << 13;        /* A page opened, */
    wrong += (slide_asked(1, 2, 0, 2, 7, &forward) != SLIDE_PAGE || forward != 0u) << 14;        /* left. */
    wrong += (slide_asked(0, 2, 0, 2, 7, &forward) != SLIDE_NONE) << 15;
    wrong += (slide_asked(1, 2, 1, 5, 7, &forward) != SLIDE_NONE) << 16;                         /* From page to page. */
    /* V1.65.0: how much of itself each band shows (tests/test_v1650.py says the rest). */
    u32 new_part = 0, old_part = 0;
    slide_weights(256, 0, &new_part, &old_part);
    wrong += (new_part != 256u || old_part != 64u) << 17;
    printf("%u\n", wrong);
    return 0;
}
"""

CORNERS = r"""
#include <stdio.h>
#include <string.h>
typedef unsigned int u32;
#define CHIP_ONE 0x3f800000u
#define CHIP_MINUS_ONE 0xbf800000u
static struct { u32 width, height; } video = {1280u, 720u};
static const u32 chip_pose[32] = {
    CHIP_ONE, 0, 0, 0, 0, CHIP_ONE, 0, 0, 0, 0, CHIP_ONE, 0, 0, 0, 0, CHIP_ONE,
    CHIP_ONE, 0, 0, 0, 0, CHIP_ONE, 0, 0, 0, 0, CHIP_ONE, 0, 0, 0, 0, CHIP_ONE,
};
static u32 chip_ui_quad[48];
@FUNCTIONS@
static float f(u32 bits) { float v; memcpy(&v, &bits, 4); return v; }
int main(void) {
    u32 wrong = 0, band[48], top[48], rest[48], pose[32];
    for (u32 shift = 0; shift < 2u; ++shift) {
        chip_ui_corners(shift);
        chip_band_corners(band, shift, 0, 720);
        wrong += (memcmp(band, chip_ui_quad, sizeof(band)) != 0) << 0;       /* All the rows: the whole image's corners. */
        chip_band_corners(top, shift, 0, 136);
        chip_band_corners(rest, shift, 136, 720);
        for (u32 i = 0; i < 4u; ++i) {
            /* Left and right as the whole image; the picture's columns too. */
            wrong += (top[i * 12u] != chip_ui_quad[i * 12u] || rest[i * 12u + 10u] != chip_ui_quad[i * 12u + 10u]) << 1;
            for (u32 k = 2; k < 10u; ++k) wrong += (top[i * 12u + k] != chip_ui_quad[i * 12u + k]) << 2;
        }
        /* Corners 0 and 3 are the low ones, 1 and 2 the high ones: the top band ends where the other begins, to the bit. */
        wrong += (top[1] != rest[13] || top[37] != rest[25] || top[11] != rest[23] || top[47] != rest[35]) << 3;
        wrong += (top[13] != chip_ui_quad[13] || rest[1] != chip_ui_quad[1]) << 4;      /* The image's top and bottom. */
        float cut = 1.0f - 2.0f * 136.0f / 720.0f + (shift ? 1.0f / 720.0f : 0.0f);
        wrong += (f(top[1]) - cut > 1e-6f || cut - f(top[1]) > 1e-6f) << 5;
        wrong += (f(top[11]) - 136.0f / 720.0f > 1e-6f || 136.0f / 720.0f - f(top[11]) > 1e-6f) << 6;
        wrong += (top[23] != 0u || rest[11] != CHIP_ONE) << 7;                           /* The picture's first row, its last. */
    }
    for (int points = -1280; points <= 1280; points += 64) {
        slide_pose(pose, points);
        for (u32 i = 0; i < 32u; ++i)
            if (i != 3u) wrong += (pose[i] != chip_pose[i]) << 8;            /* The example's pose, */
        float want = 2.0f * (float)points / 1280.0f;
        wrong += (f(pose[3]) - want > 1e-6f || want - f(pose[3]) > 1e-6f) << 9; /* moved: the image is two wide. */
    }
    slide_pose(pose, 0);
    wrong += (memcmp(pose, chip_pose, sizeof(pose)) != 0) << 10;
    printf("%u\n", wrong);
    return 0;
}
"""


class ReckoningTests(unittest.TestCase):
    def test_the_reckoning(self):
        self.assertEqual(run("v1630_reckoning", RECKONING.replace("@RECKONING@", reckoning())).strip(), "0")

    def test_the_bands_and_the_pose(self):
        functions = NL.join((function(PAINT, "u32 xo_paint_float(int num, u32 den) {"),
                             function(MAIN, "static void chip_ui_corners(u32 shift) {"),
                             function(MAIN, "static void chip_band_corners(u32 *quad, u32 shift, u32 from, u32 to) {"),
                             function(MAIN, "static void slide_pose(u32 *pose, int points) {")))
        self.assertEqual(run("v1630_corners", CORNERS.replace("@FUNCTIONS@", functions)).strip(), "0")

    def test_the_pose_is_the_examples_own_way(self):
        # apps/cube3d/g3d_math.h (the example's M_LoadMV, seen on the console): each row of the first matrix is
        # weighed by the corner's place and 1; a cube moved aside has its place in the row's last number.
        math = (ROOT / "apps/cube3d/g3d_math.h").read_text(encoding="utf-8")
        self.assertIn("pose[4 * i + 3] = -(ai0 * world[0][3] + ai1 * world[1][3] + ai2 * world[2][3] + ai3 * world[3][3]);", math)
        self.assertIn("    pose[3] = xo_paint_float(2 * points, video.width);", function(MAIN, "static void slide_pose(u32 *pose, int points) {"))


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class FaceTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = lib = load_renderer()
        quiet_bus(lib)
        cls.k = Canvas(lib, W, H)
        cls.text_config = Config(0x1e000000, W, H, W, W * 736 * 4)
        cls.text = (ctypes.c_uint32 * (cls.text_config.bytes // 4))()
        assert lib.xo_console_init(ctypes.byref(cls.text_config), cls.text, cls.text_config.bytes, 0x00102030) == 0
        bare_menu(lib)
        lib.xo_menu_start(ctypes.byref(MenuInfo(0, 0x1000, 0, cls.k.c)))
        cls.status = Status(b"21:30", b"V1.63.0", "jeu. 11 d\xe9c.".encode("latin-1"), 1, 54, 12, 23, 0, b"", 0, 0, 0)
        cls.index = [[reference_index(x, y, cls.k.c.pitch) for x in range(0, W, 4)] for y in range(H)]
        cls.themes = [("Classique", None)] + [(f.name, (f / "THEME.TXT").read_bytes()) for f in sorted((ROOT / "themes").iterdir())]

    def tearDown(self):
        self.lib.xo_theme_use(None)
        self.home()

    def use(self, data):
        if data is None:
            self.lib.xo_theme_use(None)
            return
        t = ctypes.create_string_buffer(256)
        self.lib.xo_theme_read(data, len(data), t)
        self.lib.xo_theme_use(t)

    def press(self, buttons):
        state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
        self.lib.xo_menu_input(ctypes.byref(state))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))

    def home(self):
        for _ in range(8):
            if self.lib.xo_menu_screen() == 0:
                break
            self.press(B)

    def section(self, s):
        self.home()
        while self.lib.xo_menu_section() != s:
            self.press(RB)

    def draw(self, now, face, motion, ground=0):
        ctypes.memset(self.k.buf, ground, ctypes.sizeof(self.k.buf))
        self.lib.xo_shell_face(self.k.canvas, now, face, ctypes.byref(self.status), motion)
        return bytes(self.k.buf)

    def rows_drawn(self, now, face):
        drawn = set()
        for ground in (0x00, 0xff):
            self.draw(now, face, 0, ground)
            base = ground * 0x01010101
            buf = self.k.buf
            drawn |= {y for y in range(H) if any(buf[i] != base for i in self.index[y])}
        return drawn

    def orders(self, now, face):
        kept = ctypes.create_string_buffer(LIST_BYTES)
        self.lib.xo_paint_list_start(self.k.canvas, kept)
        self.lib.xo_shell_face(self.k.canvas, now, face, ctypes.byref(self.status), 0)
        self.lib.xo_paint_list_stop(self.k.canvas)
        self.assertEqual(int.from_bytes(kept.raw[8:12], "little"), 0)
        return kept

    def pages(self):
        """Every page one press of A opens from the main menu: (section, card) with the page open."""
        for s in range(1, 7):
            for card in range(4):
                self.section(s)
                for _ in range(card):
                    self.press(RIGHT)
                self.press(A)
                if self.lib.xo_menu_screen() != 0:
                    yield s, card
                self.home()


class CutTests(FaceTests):
    def test_never_free_where_something_is_drawn(self):
        self.lib.xo_shell_reset()
        self.draw(1000, 0, 0)
        looked = 0
        for name, data in self.themes[:1] + [t for t in self.themes if t[0] == "Tuiles"]:
            self.use(data)
            for s in range(7):
                self.section(s)
                kept, drawn = self.orders(9000, 0), self.rows_drawn(9000, 0)
                missed = [y for y in sorted(drawn) if not self.lib.xo_paint_list_crosses(kept, y)]
                self.assertEqual(missed, [], (name, s))
                looked += 1
            for s, card in list(self.pages())[:6]:
                self.section(s)
                for _ in range(card):
                    self.press(RIGHT)
                self.press(A)
                kept, drawn = self.orders(9000, 1), self.rows_drawn(9000, 1)
                self.assertEqual([y for y in sorted(drawn) if not self.lib.xo_paint_list_crosses(kept, y)], [], (name, s, card))
                looked += 1
        self.assertGreaterEqual(looked, 20)

    def test_nothing_on_the_cut_between_two_sections(self):
        self.lib.xo_shell_reset()
        self.draw(1000, 0, 0)
        for name, data in self.themes:
            self.use(data)
            if self.lib.xo_theme_value(7) == 3:             # V1.75.0, the layout "arc": its sections begin right under the top
                for s in range(7):                          # bar, and change at the page's cut.
                    self.section(s)
                    self.assertEqual(self.lib.xo_paint_list_crosses(self.orders(9000, 0), CUT_PAGE), 0, (name, s))
                    self.assertNotIn(CUT_PAGE, self.rows_drawn(9000, 0), (name, s))
                continue
            for s in range(7):
                self.section(s)
                kept = self.orders(9000, 0)
                for row in range(CUT_SECTIONS - 4, CUT_SECTIONS + 5):       # Tuiles' first tile's box begins at 141.
                    self.assertEqual(self.lib.xo_paint_list_crosses(kept, row), 0, (name, s, row))
                self.assertFalse(set(range(CUT_SECTIONS - 12, CUT_SECTIONS + 13)) & self.rows_drawn(9000, 0), (name, s))
                self.assertEqual(self.lib.xo_paint_list_crosses(kept, CUT_PAGE), 0, (name, s))    # And to a page.
                self.assertEqual(self.lib.xo_paint_list_crosses(kept, 100), 1)                     # The tabs.

    def test_nothing_on_the_cut_of_a_page_or_it_is_refused(self):
        self.lib.xo_shell_reset()
        self.draw(1000, 0, 0)
        free = crossed = 0
        for s, card in self.pages():
            kept = self.orders(9000, 1)
            if self.lib.xo_paint_list_crosses(kept, CUT_PAGE):
                crossed += 1
                continue
            free += 1
            self.assertNotIn(CUT_PAGE, self.rows_drawn(9000, 1), (s, card))
            self.assertEqual(self.lib.xo_paint_list_crosses(kept, 40), 1)               # The top bar is above it.
        self.assertGreaterEqual(free, 10)                                               # The ordinary pages slide.
        self.assertLess(crossed, free)

    def test_a_fill_over_the_whole_image_crosses(self):
        kept = ctypes.create_string_buffer(LIST_BYTES)
        self.lib.xo_paint_list_start(self.k.canvas, kept)
        self.lib.xo_paint_fill(self.k.canvas, 0, 0, W, H, 0x000000, 150)
        self.lib.xo_paint_list_stop(self.k.canvas)
        self.assertEqual((self.lib.xo_paint_list_crosses(kept, CUT_PAGE), self.lib.xo_paint_list_crosses(kept, CUT_SECTIONS)), (1, 1))
        for y, h, row, said in ((100, 36, 99, 0), (100, 36, 100, 1), (100, 36, 135, 1), (100, 36, 136, 0)):
            self.lib.xo_paint_list_start(self.k.canvas, kept)
            self.lib.xo_paint_round(self.k.canvas, 10, y, 50, h, 8, 0xffffff, 255)
            self.lib.xo_paint_list_stop(self.k.canvas)
            self.assertEqual(self.lib.xo_paint_list_crosses(kept, row), said, (y, h, row))
        self.lib.xo_paint_list_start(self.k.canvas, kept)                               # A disc: sixteenths of a point.
        self.lib.xo_paint_disc(self.k.canvas, 200 * 16, 300 * 16, 20 * 16, 0xffffff, 255)
        self.lib.xo_paint_list_stop(self.k.canvas)
        self.assertEqual([self.lib.xo_paint_list_crosses(kept, r) for r in (270, 285, 300, 318, 330)], [0, 1, 1, 1, 0])
        self.assertEqual(self.lib.xo_paint_list_crosses(None, 5), 1)                    # No list: not known.

    def test_orders_lost_are_not_known(self):
        small = Canvas(self.lib, 64, 64)
        kept = ctypes.create_string_buffer(LIST_BYTES)
        self.lib.xo_paint_list_start(small.canvas, kept)
        for i in range(1100):
            self.lib.xo_paint_fill(small.canvas, i % 60, 0, 1, 1, 0xffffff, 255)
        self.lib.xo_paint_list_stop(small.canvas)
        self.assertEqual(self.lib.xo_paint_list_crosses(kept, 40), 1)


class RestTests(FaceTests):
    def change(self, text=None):
        self.use(text)
        self.section(2)
        self.lib.xo_shell_reset()
        self.draw(1000, 0, 1)
        self.draw(5000, 0, 1)                                           # Section 2, at rest.
        self.press(RB)                                                  # Section 3.

    def test_drawn_at_once_as_it_will_be_at_rest(self):
        for text in (None, b"animation=douce\n", (ROOT / "themes/Tuiles/THEME.TXT").read_bytes()):
            with self.subTest(theme=text):
                self.change(text)
                at_once = self.draw(5016, 0, 0)
                # What it is, long after, movements on. A card that came in keeps 255 parts of 256 of itself
                # (kernel/shell.c, arriving): a level of colour at most, of 255.
                self.assertLessEqual(apart(at_once, self.draw(9000, 0, 1)), 2)
                self.change(text)
                self.assertGreater(apart(self.draw(5016, 0, 1), at_once), 30)   # Moved by the processor: on its way.

    def test_once_settled_nothing_moves_again(self):
        for text in (None, b"animation=douce\n"):
            with self.subTest(theme=text):
                self.change(text)
                at_once = self.draw(5016, 0, 0)
                self.assertEqual(self.lib.xo_shell_moving(5032, 1), 1)  # The processor's own slide has just begun,
                self.lib.xo_shell_settle(5016)
                self.assertEqual(self.lib.xo_shell_moving(5032, 1), 0)  # and is taken as over.
                for now in (5032, 5100, 5300, 5900):
                    self.assertLessEqual(apart(self.draw(now, 0, 1), at_once), 2, now)

    def test_a_page_too(self):
        self.use(None)
        self.section(5)
        self.lib.xo_shell_reset()
        self.draw(1000, 0, 1)
        self.draw(5000, 0, 1)
        self.press(A)
        self.assertNotEqual(self.lib.xo_menu_screen(), 0)
        at_once = self.draw(5016, 1, 0)
        self.lib.xo_shell_settle(5016)
        self.assertEqual(self.lib.xo_shell_moving(5032, 1), 0)
        self.assertLessEqual(apart(self.draw(5032, 1, 1), at_once), 2)
        self.assertLessEqual(apart(self.draw(9000, 1, 1), at_once), 2)

    def test_the_themes_word(self):
        self.lib.xo_theme_use(None)
        self.assertEqual(self.lib.xo_theme_value(SLIDE), 1)             # Classique: the chip slides.
        for text, value in ((b"glissement=non\n", 0), (b"glissement=oui\n", 1), (b"GLISSEMENT=NON\n", 0)):
            self.use(text)
            self.assertEqual((self.lib.xo_theme_value(SLIDE), self.lib.xo_theme_value_given(SLIDE)), (value, 1), text)
        for text in (b"glissement=1\n", b"glissement=peut-etre\n", b"fond_haut=112233\n"):
            self.use(text)
            self.assertEqual((self.lib.xo_theme_value(SLIDE), self.lib.xo_theme_value_given(SLIDE)), (1, 0), text)
        for folder in sorted((ROOT / "themes").iterdir()):              # None of the themes given says no.
            self.use((folder / "THEME.TXT").read_bytes())
            self.assertEqual(self.lib.xo_theme_value(SLIDE), 2 if folder.name == "Arc" else 1, folder.name)       # Arc: "fondu".


class FormTests(unittest.TestCase):
    def test_when_the_chip_slides(self):
        draw = function(MAIN, "static void ui_draw(u32 now) {")
        # V1.63.1: each reason not to is counted for the journal (tests/test_v1631.py).
        self.assertIn("            u32 why_not = !slide.right || !chip_ui.face_ready || !motion || ui_quiet || ui.resting || drawn.rest" + NL
                      + "                          || !xo_theme_value(XO_THEME_SLIDE) ? 3u" + NL
                      + "                          : drawn.pointer || slide.was_pointer ? 1u : slide.crossed[kind] ? 2u : 0u;", draw)
        self.assertIn("            else begins = slide_start(kind, forward);", draw)
        # The face is not drawn again at each image while it slides; when it is, at rest.
        self.assertIn("        u32 layer_due = slide.on ? begins || !chip_ui.face_ready || sum != slide.drawn_sum" + NL, draw)   # V1.66.0: the rest in test_v1660.
        self.assertIn("xo_shell_face(&chip_layer_canvas, drawn_for, shown_as, &drawn, slide.on ? 0u : motion);", draw)
        self.assertIn("            if (slide.on) {" + NL + "                xo_shell_settle(drawn_for);", draw)
        self.assertIn("    if (slide.on || focus.due || focus.on || arc.turning || arc.lighting || arc.levelling || launch.on == 1u) moving = 1;", draw)     # V1.66.0: and
        # for the chosen card; V1.75.0: and while the arc turns.
        # Something across the cut on the new face: the processor's way, drawn again before anything is shown.
        refused = draw[draw.index("if (begins && xo_paint_list_crosses(ui_list, (int)slide_cut(video.height, kind))) {"):]
        refused = refused[:refused.index("            }" + NL)]
        self.assertIn("slide.on = 0;", refused)
        self.assertIn("xo_shell_face(&chip_layer_canvas, drawn_for, shown_as, &drawn, motion);", refused)
        self.assertIn("slide.not[2]++;", refused)
        self.assertLess(draw.index("slide.not[2]++;"), draw.index("ok = chip_ui_bands(layer_due);"))
        # The processor drawing the whole image: no layer to slide from.
        self.assertIn("        slide.on = slide.known = slide.arrow_on = chip_ui.scene_on = 0;", draw)

    def test_the_image_of_a_slide(self):
        image = function(MAIN, "static u32 chip_ui_compose_slide(u32 target, u32 kind, int new_at, int old_at, u32 new_part, u32 old_part) {")
        order = ["chip_ground_draw()", "xo_xe_scene_blend_over()", "slide.mesh_top[kind], chip_pose, chip_light, (u32)chip_ui.layer)",
                 "slide.mesh_rest[kind], pose_old, faint ? weigh_old : chip_light, (u32)chip_ui.old)",
                 "slide.mesh_rest[kind], pose_new, faint ? weigh_new : chip_light, (u32)chip_ui.layer)", "xo_xe_scene_show_into(0xff000000u, target, &draw_report);"]
        places = [image.index(piece) for piece in order]
        self.assertEqual(places, sorted(places))
        self.assertEqual(image.count("xo_xe_scene_draw("), 4)                  # Of the 32 an image may hold (V1.66.0: the chosen card that leaves).
        show = function(MAIN, "static void chip_ui_show(void) {")
        self.assertIn("slide.start_tb = now - XO_TIMEBASE_HZ / 60u;", show)   # By the clock, not by what was foreseen.
        self.assertIn("if (ms >= SLIDE_MS) {" + NL + "            slide_end();", show)
        self.assertIn("    if (!slid) code = chip_ui_compose(chip_ui.target);", show)

    def test_nothing_new_goes_to_the_chip(self):
        # The same functions of kernel/xe_draw.c as before, and its text untouched by this version.
        at = MAIN.index("/* ---- V1.63.0: the slide (its reckoning and its state are above ui_draw) ----")
        new = MAIN[at:MAIN.index("static void chip_ui_off(u32 code) {")] + function(MAIN, "static u32 chip_slide_check(u32 *worst) {")
        new += function(MAIN, "static u32 chip_arrow_draw(void) {") + function(MAIN, "static u32 chip_arrow_check(u32 *worst) {")
        import re
        self.assertEqual(set(re.findall(r"xo_xe_\w+", new)), {"xo_xe_scene_mesh", "xo_xe_scene_picture", "xo_xe_scene_draw",
                                                                "xo_xe_scene_blend_over", "xo_xe_scene_show_into",
                                                                "xo_xe_scene_tint"})          # V1.65.0: one new, tests/test_v1650.py.
        self.assertNotIn("V1.63.0", XE)
        self.assertIn("#define DRAW_MESHES 8", XE)                             # The check's two at most, the four bands.
        self.assertEqual(function(MAIN, "static u32 chip_slide_meshes(void) {").count("xo_xe_scene_mesh("), 3)    # V1.63.1: the pointer's.

    def test_checked_at_power_on_or_not_at_all(self):
        boot = function(MAIN, "static void chip_ui_boot(void) {")
        self.assertLess(boot.index("chip_ui.checked = 1;"), boot.index("chip_slide_boot();"))
        self.assertLess(boot.index("chip_slide_boot();"), boot.index('xo_netlog_line("INTERFACE PAR LA PUCE : OUI");'))
        slide_boot = function(MAIN, "static void chip_slide_boot(void) {")
        self.assertIn("slide.right = slide.on = slide.known = slide.arrow_right = slide.arrow_on = slide.tint_right = 0;", slide_boot)
        self.assertIn("slide.right = chip_slide_check(&worst);", slide_boot)
        check = function(MAIN, "static u32 chip_slide_check(u32 *worst) {")
        self.assertIn("if (chip_ui_compose_slide(XO_BACK_BASE, kind, 64, -320, 256u, 256u)) {", check)     # Into the hidden image.
        self.assertIn("const u32 there[3][2] = {{top_x, top_y}, {new_x + 64u, new_y}, {old_x - 320u, old_y}};", check)
        self.assertIn("return *worst <= 3u;", check)
        again = function(MAIN, "static void chip_ui_again(void) {")
        self.assertIn("if (slide.right && !chip_slide_meshes()) {", again)                     # A new scene: its bands again.
        self.assertIn("slide.on = slide.arrow_on = chip_ui.scene_on = 0;", function(MAIN, "static void chip_ui_off(u32 code) {"))
        memory = function(MAIN, "static u32 chip_ui_memory(void) {")
        self.assertLess(memory.index("if (!chip_ui.layer || !chip_ui.back) return 0;"), memory.index("chip_ui.old = xo_heap_take("))

    def test_what_was_typed_does_not_stay(self):
        self.assertIn("slide.wipe = slide.was_private;", function(MAIN, "static u32 slide_start(u32 kind, u32 forward) {"))
        end = function(MAIN, "static void slide_end(void) {")
        self.assertIn("for (u32 i = 0; i < video.bytes / 4u; ++i) chip_ui.old[i] = 0;", end)

    def test_on_the_journal(self):
        draw = function(MAIN, "static void ui_draw(u32 now) {")
        for piece in ('"GLISSEMENTS : "', '", IMAGES "', '", AU PLUS "'):          # V1.63.1: a shorter line, and why not.
            self.assertIn(piece, draw)
        self.assertIn('"INTERFACE PAR LA PUCE : GLISSEMENTS VERIFIES, ECART AU PLUS "', MAIN)

    def test_the_theme_s_key(self):
        self.assertIn('"disposition", "animation", "glissement", "fond_mouvement",', THEME)        # V1.64.0: one more (V1.69.0: and another).
        self.assertIn("static const u32 value_classic[XO_THEME_VALUES] = {0u, 0u, 200u, 0u, 8u, 0u, 0u, 0u, 0u, 1u, 1u, 0u};", THEME)
        settle = function(SHELL, "void xo_shell_settle(u32 now_ms) {")
        self.assertIn("shell.slide_ms = shell.grow_ms = shell.page_ms = now_ms - 2000u;", settle)


if __name__ == "__main__":
    unittest.main()

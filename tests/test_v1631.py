"""V1.63.1 (the journal of the user's trials of V1.63.0, 15 December 2026, 19 h).

The power-on's check passed ("GLISSEMENTS VERIFIES, ECART AU PLUS 0"), and no slide came: a mouse was plugged in,
its pointer drawn on the face, and a face with a pointer was not slid. Mouse unplugged: 21 slides in 20 s, about 15
images each (sixty a second), but up to 66 ms between two images in half of them: an image asked for nothing new,
or the top bar's figures, had the face drawn again in the middle of a slide.

- the mouse's pointer is the chip's own object (a picture of one tile laid at its place by a pose, checked at
  power-on): the face is drawn without it and slides under it;
- while it slides the face is drawn again only if the menu itself changed;
- the journal says how many slides were asked and why the others were not done; its lines hold in 100 signs;
- the system controller: the wait before a message is sent goes by eighths of a millisecond too (the journal:
  1 916 messages in 2.1 s, their answers 1.2 s of it), and is counted.
Nothing here was observed on a console.
"""
import ctypes
import os
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig  # noqa: E402
from native_video import Config, MenuInfo, load_renderer  # noqa: E402
from test_interface import Canvas, Status, reference_index  # noqa: E402
from test_v1630 import quiet_bus  # noqa: E402
from test_xenos_init import attach  # noqa: E402
from xenos_model import BOARDS, Board  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
PAINT = (ROOT / "kernel/paint.c").read_text(encoding="utf-8")
SMC = (ROOT / "kernel/smc.c").read_text(encoding="utf-8")
NL = chr(10)
W, H = 1280, 720


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


ARROW = r"""
#include <stdio.h>
#include <string.h>
typedef unsigned int u32;
#define CHIP_ONE 0x3f800000u
#define CHIP_MINUS_ONE 0xbf800000u
#define ARROW_SIDE 32u
static struct { u32 width, height; } video = {1280u, 720u};
static const u32 chip_pose[32] = {
    CHIP_ONE, 0, 0, 0, 0, CHIP_ONE, 0, 0, 0, 0, CHIP_ONE, 0, 0, 0, 0, CHIP_ONE,
    CHIP_ONE, 0, 0, 0, 0, CHIP_ONE, 0, 0, 0, 0, CHIP_ONE, 0, 0, 0, 0, CHIP_ONE,
};
static u32 chip_ui_quad[48];
@FUNCTIONS@
static float f(u32 bits) { float v; memcpy(&v, &bits, 4); return v; }
static u32 near(float a, float b) { return a - b < 1e-6f && b - a < 1e-6f; }
int main(void) {
    u32 wrong = 0, square[48], pose[32];
    for (u32 shift = 0; shift < 2u; ++shift) {
        chip_ui_corners(shift);
        chip_arrow_corners(square, shift);
        /* Corner 1 is the top left one: the whole image's own, to the bit. */
        wrong += (square[12] != chip_ui_quad[12] || square[13] != chip_ui_quad[13]) << 0;
        /* 32 points wide and tall, on an image two wide and two tall. */
        wrong += (!near(f(square[24]) - f(square[12]), 64.0f / 1280.0f) || !near(f(square[13]) - f(square[1]), 64.0f / 720.0f)) << 1;
        wrong += (square[0] != square[12] || square[24] != square[36] || square[1] != square[37] || square[13] != square[25]) << 2;
        /* Its whole picture: from 0 to 1 both ways, the first row at the top. */
        wrong += (square[10] != 0u || square[22] != 0u || square[34] != CHIP_ONE || square[46] != CHIP_ONE) << 3;
        wrong += (square[11] != CHIP_ONE || square[23] != 0u || square[35] != 0u || square[47] != CHIP_ONE) << 4;
        for (u32 i = 0; i < 4u; ++i)
            for (u32 k = 2; k < 10u; ++k) wrong += (square[i * 12u + k] != chip_ui_quad[i * 12u + k]) << 5;
    }
    arrow_pose(pose, 0, 0);
    wrong += (memcmp(pose, chip_pose, sizeof(pose)) != 0) << 6;
    for (u32 x = 0; x < 1280u; x += 97u)
        for (u32 y = 0; y < 720u; y += 89u) {
            arrow_pose(pose, x, y);
            for (u32 i = 0; i < 32u; ++i)
                if (i != 3u && i != 7u) wrong += (pose[i] != chip_pose[i]) << 7;
            wrong += (!near(f(pose[3]), 2.0f * (float)x / 1280.0f)) << 8;          /* To the right, */
            wrong += (!near(f(pose[7]), -2.0f * (float)y / 720.0f)) << 9;          /* and down: the image's top is at 1. */
        }
    printf("%u\n", wrong);
    return 0;
}
"""


class ArrowTests(unittest.TestCase):
    def test_the_square_and_its_pose(self):
        functions = NL.join((function(PAINT, "u32 xo_paint_float(int num, u32 den) {"),
                             function(MAIN, "static void chip_ui_corners(u32 shift) {"),
                             function(MAIN, "static void chip_arrow_corners(u32 *quad, u32 shift) {"),
                             function(MAIN, "static void arrow_pose(u32 *pose, u32 x, u32 y) {")))
        out = ROOT / "build/host-tests"
        out.mkdir(parents=True, exist_ok=True)
        source = out / "v1631_arrow.c"
        source.write_text(ARROW.replace("@FUNCTIONS@", functions), encoding="utf-8", newline=NL)
        exe = out / "v1631_arrow.exe"
        subprocess.run([find_zig(), "cc", "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror", str(source), "-o", str(exe)], check=True)
        self.assertEqual(subprocess.run([str(exe)], capture_output=True, text=True, check=True).stdout.strip(), "0")

    def test_laid_over_both_images_when_it_is_the_chips(self):
        draw = function(MAIN, "static u32 chip_arrow_draw(void) {")
        self.assertIn("if (!slide.arrow_on) return 1;", draw)
        self.assertIn("xo_xe_scene_picture((u32)chip_ui.arrow, ARROW_SIDE, ARROW_SIDE, ARROW_SIDE, 0)", draw)
        for name in ("static u32 chip_ui_compose(u32 target) {", "static u32 chip_ui_compose_slide(u32 target, u32 kind, int new_at, int old_at, u32 new_part, u32 old_part) {"):
            image = function(MAIN, name)
            self.assertLess(image.index("(u32)chip_ui.layer))"), image.index("if (!chip_arrow_draw()) return 0xf3u;"))
            self.assertLess(image.index("if (!chip_arrow_draw()) return 0xf3u;"), image.index("xo_xe_scene_show_into("))

    def test_checked_at_power_on_or_drawn_on_the_face_as_before(self):
        check = function(MAIN, "static u32 chip_arrow_check(u32 *worst) {")
        self.assertIn("chip_ui.arrow[xo_video_offset(in_x, in_y, ARROW_SIDE)] = CHIP_UI_POINT;", check)
        self.assertIn("u32 code = chip_ui_compose(XO_BACK_BASE);", check)              # Into the hidden image.
        self.assertIn("u32 gap = chip_gap(chip_point(XO_BACK_BASE, at_x + in_x, at_y + in_y), CHIP_UI_POINT);", check)
        self.assertLess(check.index("slide.arrow_on = 0;"), check.index("if (code) return 0;"))
        self.assertIn("xo_shell_pointer(&canvas, 0, 0);", check)                       # Then its picture for good.
        boot = function(MAIN, "static void chip_slide_boot(void) {")
        self.assertLess(boot.index("if (!slide.right) return;"), boot.index("slide.arrow_right = chip_arrow_check(&worst);"))
        draw = function(MAIN, "static void ui_draw(u32 now) {")
        self.assertIn("        slide.arrow_on = slide.arrow_right && status.pointer && !status.rest;", draw)
        self.assertIn("        if (slide.arrow_on) drawn.pointer = drawn.pointer_x = drawn.pointer_y = 0;", draw)
        self.assertIn("for (u32 i = 0; i < sizeof(drawn); ++i) said = (said ^ ((const u8 *)&drawn)[i]) * 0x01000193u;", draw)
        # A check draws its own image: never the pointer over it; a new scene has no square for it yet.
        again = function(MAIN, "static void chip_ui_again(void) {")
        self.assertLess(again.index("slide.on = slide.arrow_on = chip_ui.scene_on = 0;"), again.index("chip_scene(&shown, 0xff000000u)"))
        meshes = function(MAIN, "static u32 chip_slide_meshes(void) {")
        self.assertIn("if (!slide.mesh_arrow) slide.arrow_right = 0;", meshes)
        self.assertIn("#define DRAW_MESHES 8", (ROOT / "kernel/xe_draw.c").read_text(encoding="utf-8"))    # 2, 4 and 1.

    def test_a_slide_waits_for_nothing_but_the_menu(self):
        draw = function(MAIN, "static void ui_draw(u32 now) {")
        self.assertIn("slide.on ? begins || !chip_ui.face_ready || sum != slide.drawn_sum", draw)
        due = draw[draw.index("        if (layer_due) {"):]
        self.assertLess(due.index("chip_ui.status_sum = said;"), due.index("xo_paint_list_start("))    # Kept only when drawn:
        self.assertEqual(draw.count("chip_ui.status_sum = said;"), 1)                                  # the bar's turn after.
        self.assertIn("            slide.drawn_sum = sum;", draw)
        self.assertIn("            slide.was_pointer = drawn.pointer;", draw)

    def test_the_journal_s_lines_hold(self):
        draw = function(MAIN, "static void ui_draw(u32 now) {")
        for piece in ('"GLISSEMENTS : "', '" SUR "', '" MS, SANS : SOURIS "', '", COUPE "', '", AUTRE "'):
            self.assertIn(piece, draw)
        width = int(__import__("re").search(r"#define XO_NETLOG_WIDTH (\d+)u", (ROOT / "include/net.h").read_text(encoding="utf-8")).group(1))
        for line in ("GLISSEMENTS : 999 SUR 999, IMAGES 9999, AU PLUS 9999 MS, SANS : SOURIS 999, COUPE 999, AUTRE 999",
                     "INTERFACE PAR LA PUCE : POINTEUR DE LA SOURIS PAR LE PROCESSEUR, ECART AU PLUS 255",
                     "INTERFACE PAR LA PUCE : GLISSEMENTS NON (VERIFICATION MAUVAISE), ECART AU PLUS 255",
                     "CONTROLEUR : ATTENDU AVANT D'ENVOYER 99999 HUITIEMES DE MS"):
            self.assertLess(len(line), width, line)
        for text in ('"INTERFACE PAR LA PUCE : POINTEUR DE LA SOURIS VERIFIE, ECART AU PLUS "',
                     '"CONTROLEUR : ATTENDU AVANT D\'ENVOYER "'):
            self.assertIn(text, MAIN)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class PointerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = lib = load_renderer()
        quiet_bus(lib)
        cls.k = Canvas(lib, W, H)
        cls.text_config = Config(0x1e000000, W, H, W, W * 736 * 4)
        cls.text = (ctypes.c_uint32 * (cls.text_config.bytes // 4))()
        assert lib.xo_console_init(ctypes.byref(cls.text_config), cls.text, cls.text_config.bytes, 0x00102030) == 0
        lib.xo_menu_start(ctypes.byref(MenuInfo(0, 0x1000, 0, cls.k.c)))

    def status(self, pointer, x=0, y=0):
        return Status(b"21:30", b"V1.63.1", b"", 1, 54, 12, 23, 0, b"", pointer, x, y)

    def test_the_pointer_alone_is_the_face_s_pointer(self):
        self.lib.xo_theme_use(None)
        self.lib.xo_shell_reset()
        for x, y in ((640, 360), (3, 5), (1270, 700)):
            ctypes.memset(self.k.buf, 0, ctypes.sizeof(self.k.buf))
            self.lib.xo_shell_face(self.k.canvas, 9000, 0, ctypes.byref(self.status(1, x, y)), 0)
            with_it = bytes(self.k.buf)
            ctypes.memset(self.k.buf, 0, ctypes.sizeof(self.k.buf))
            self.lib.xo_shell_face(self.k.canvas, 9000, 0, ctypes.byref(self.status(0)), 0)
            self.assertNotEqual(bytes(self.k.buf), with_it)
            self.lib.xo_shell_pointer(self.k.canvas, x, y)
            self.assertEqual(bytes(self.k.buf), with_it, (x, y))

    def test_it_holds_in_one_tile(self):
        tile = Canvas(self.lib, 32, 32)
        ctypes.memset(tile.buf, 0, ctypes.sizeof(tile.buf))
        self.lib.xo_canvas_layer(tile.canvas, 1)
        self.lib.xo_shell_pointer(tile.canvas, 0, 0)
        drawn = [(x, y) for y in range(32) for x in range(32) if tile.buf[reference_index(x, y, 32)]]
        self.assertGreater(len(drawn), 60)
        self.assertLess(max(x for x, _ in drawn), 12)                        # 12 points by 19, as drawn on the face.
        self.assertLess(max(y for _, y in drawn), 19)
        self.assertEqual(ctypes.sizeof(tile.buf), 32 * 32 * 4)               # One tile: its picture's whole memory.
        self.lib.xo_shell_pointer(None, 0, 0)                                # No canvas: nothing.


class Slow(Board):
    """A controller that is not ready for a new message during `busy` looks after it took one."""

    def __init__(self, busy, **board):
        super().__init__(**board)
        self.busy, self.left = busy, 0

    def port_read(self, address):
        if address == 0xea001084 and self.left:
            self.left -= 1
            return 0
        return super().port_read(address)

    def port_write(self, address, value):
        if address == 0xea001084 and value == 0 and len(self.outgoing) == 4:
            self.left = self.busy
        return super().port_write(address, value)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class SendTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def asked(self, board):
        code = ctypes.c_uint32()
        eighths, waited = self.lib.xo_test_eighths(), self.lib.xo_smc_send_waited()
        problem = self.lib.xo_smc_cable(ctypes.byref(code))
        return problem, self.lib.xo_test_eighths() - eighths, self.lib.xo_smc_send_waited() - waited

    def test_an_eighth_at_a_time_before_it_is_sent(self):
        for busy in (0, 1, 5, 40):
            with self.subTest(busy=busy):
                board = Slow(busy, **BOARDS["trinity_hdmi"])
                attach(self.lib, board)
                self.assertEqual(self.asked(board), (0, 0, 0))               # Ready: sent at once.
                self.assertEqual(self.asked(board), (0, busy, busy))         # Still at the one before: by eighths.
                self.assertEqual(board.delays, 0)                            # Never a whole millisecond.

    def test_never_ready_a_hundred_milliseconds_as_before(self):
        board = Slow(100000, **BOARDS["trinity_hdmi"])
        attach(self.lib, board)
        self.assertEqual(self.asked(board)[0], 0)
        problem, eighths, waited = self.asked(board)
        self.assertEqual((problem, eighths, waited), (1, 800, 800))
        self.assertEqual(len([e for e in board.events if e.startswith("s ")]), 1)       # The second was never sent.

    def test_the_loader_as_before(self):
        send = function(SMC, "static u32 send(const u8 message[16]) {")
        self.assertIn("#else" + NL + "    for (u32 ms = 0; !(xo_mmio_read32le(SMC_STATUS) & SMC_READY); ++ms) {" + NL
                      + "        if (ms >= 100u) return 1;" + NL + "        xo_delay_ms(1);" + NL + "    }" + NL + "#endif", send)
        self.assertIn("        if (eighths >= 800u) return 1;", send)
        self.assertEqual(SMC.count("xo_mmio_write32le("), 5)                             # Not one write more.


if __name__ == "__main__":
    unittest.main()

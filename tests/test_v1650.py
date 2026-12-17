"""V1.65.0 (step 3 of the menu by the chip, the user's "Oui, étape 3", 15 December 2026): a second pixel program
for the chip, "the picture's point times four weights", so that a picture can be made fainter (the example's own
only makes it darker: it leaves the picture's transparency as it is).

- the program is the example's file with its last instruction changed, three words: read here field by field,
  and passed through the kernel's own checker of shaders (kernel/chip_check.c);
- it is loaded when first asked for (xo_xe_scene_tint), in the scene's room;
- the interface checks it at power-on (known points whole, then by half, read back) and uses it only then;
- first use: while the chip slides, the old content leaves down to a quarter of itself and the new one comes
  from a quarter; a theme that says "glissement=fondu" has them fade where they are instead.
What the chip makes of the three words is seen on the console only. Nothing here was observed on a console.
"""
import ctypes
import os
import re
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig  # noqa: E402
from native_video import load_renderer  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
XE = (ROOT / "kernel/xe_draw.c").read_text(encoding="utf-8")
THEME = (ROOT / "kernel/theme.c").read_text(encoding="utf-8")
NL = chr(10)
SLIDE = 9


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


def words(name):
    body = re.search(r"static const u32 " + name + r"\[73\] = \{(.*?)\};", XE, re.S).group(1)
    return [int(w, 16) for w in re.findall(r"0x[0-9a-f]{8}", body)]


def code(blob):
    """The program's instructions, three words each (libxenon's file: header, then its data's place and size)."""
    raw = b"".join(w.to_bytes(4, "big") for w in blob)
    be = lambda o: int.from_bytes(raw[o:o + 4], "big")
    offset, data = be(4), be(24)
    at, size = offset + be(data), be(data + 4)
    return raw, at, size, [tuple(be(at + i * 12 + k * 4) for k in range(3)) for i in range(size // 12)]


class ProgramTests(unittest.TestCase):
    def test_the_examples_file_but_for_three_words(self):
        old, new = words("shader_3d_ps"), words("shader_tint_ps")
        self.assertEqual(len(new), 73)
        self.assertEqual([i for i in range(73) if old[i] != new[i]], [67, 68, 69])
        _, _, size, lines = code(new)
        self.assertEqual((size, len(lines)), (72, 6))
        # Six places: two of control words, the picture's fetch, two instructions, one left empty.
        self.assertEqual(lines[:4] + lines[5:], code(old)[3][:4] + code(old)[3][5:])
        self.assertEqual(lines[5], (0, 0, 0))

    def test_what_the_last_instruction_says(self):
        i0, i1, i2 = code(words("shader_tint_ps"))[3][4]
        self.assertEqual((i0 >> 15) & 1, 1)                                 # Written out: the point's colour,
        self.assertEqual(i0 & 63, 0)                                        # the first of them,
        self.assertEqual((i0 >> 16) & 15, 0xf)                              # its four numbers at once,
        self.assertEqual(((i0 >> 20) & 15, i0 >> 26), (0, 50))              # none by the other half of the instruction.
        self.assertEqual((i0 >> 24) & 3, 0)                                 # Not cut to 0..1: weights are 0 to 1.
        self.assertEqual((i2 >> 24) & 31, 1)                                # A product,
        self.assertEqual(((i2 >> 31) & 1, (i2 >> 16) & 255), (1, 1))        # of register 1: the picture's point,
        self.assertEqual(((i2 >> 30) & 1, (i2 >> 8) & 255), (0, 0))         # by constant 0: the four weights,
        self.assertEqual(i1, 0)                                             # each number by its own, none turned.
        # The example's own last instruction, for the difference: light * colours, the transparency kept.
        o0, _, o2 = code(words("shader_3d_ps"))[3][4]
        self.assertEqual(((o0 >> 16) & 15, (o0 >> 20) & 15, (o2 >> 24) & 31), (7, 8, 1))
        # The picture is fetched into register 1 by the instruction before the last two.
        fetch = code(words("shader_tint_ps"))[3][2]
        self.assertEqual(((fetch[0] >> 12) & 63, fetch[0] & 31), (1, 1))

    @unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
    def test_the_kernels_own_checker_takes_it(self):
        lib = load_renderer()
        raw, at, size, _ = code(words("shader_tint_ps"))
        layout = ctypes.create_string_buffer(64)
        self.assertEqual(lib.xo_chip_shader_layout(raw, len(raw), 1, None, 0, layout), 0)
        where = ctypes.c_uint32(99)
        self.assertEqual(lib.xo_chip_microcode(raw[at:at + size], size, 1, ctypes.byref(where)), 0)
        old = code(words("shader_3d_ps"))
        self.assertEqual(lib.xo_chip_microcode(old[0][old[1]:old[1] + old[2]], old[2], 1, ctypes.byref(where)), 0)

    def test_loaded_when_asked_for(self):
        tint = function(XE, "u32 xo_xe_scene_tint(u32 on) {")
        self.assertIn("if (on && !tint_ps) {", tint)
        self.assertIn("tint_ps = Xe_LoadShaderFromMemory(xe, (void *)shader_tint_ps);", tint)
        self.assertIn("if (gate.stopped || !tint_ps) {", tint)
        shaders = function(XE, "static void draw_shaders(struct XenosDevice *xe) {")
        self.assertIn("tint_ps = 0;", shaders)                              # A new scene: nothing kept of the room before.
        self.assertNotIn("shader_tint_ps", shaders)                         # What the scene sends at its start is unchanged.
        self.assertIn("Xe_SetShader(xe, SHADER_TYPE_PIXEL, scene_tinted && tint_ps ? tint_ps : draw_ps, 0);", XE)
        self.assertGreater(XE.index("static const u32 shader_tint_ps[73] = {"), XE.index("/* LIBXENON-END: xe.c */"))


WEIGHTS = r"""
#include <stdio.h>
typedef unsigned int u32;
@RECKONING@
int main(void) {
    u32 wrong = 0, a = 0, b = 0, forward = 0;
    int x, y;
    (void)slide_cut; (void)forward; (void)x; (void)y;
    slide_weights(0, 0, &a, &b);
    wrong += (a != 64u || b != 256u) << 0;                  /* Sliding: the new one from a quarter, */
    slide_weights(256, 0, &a, &b);
    wrong += (a != 256u || b != 64u) << 1;                  /* whole at the end; the old one down to a quarter. */
    slide_weights(0, 1, &a, &b);
    wrong += (a != 0u || b != 256u) << 2;                   /* Fading: from nothing, */
    slide_weights(256, 1, &a, &b);
    wrong += (a != 256u || b != 0u) << 3;                   /* to all of it. */
    slide_weights(9999, 1, &a, &b);
    wrong += (a != 256u || b != 0u) << 4;
    for (u32 e = 0; e < 256u; ++e)
        for (u32 fading = 0; fading < 2u; ++fading) {
            u32 a2, b2;
            slide_weights(e, fading, &a, &b);
            slide_weights(e + 1u, fading, &a2, &b2);
            wrong += (a2 < a || b2 > b || a > 256u || b > 256u) << 5;       /* Never back, never more than itself. */
        }
    slide_places(1280, 1, 0, &x, &y);
    (void)slide_asked(0, 0, 0, 0, 7, &forward);
    printf("%u\n", wrong);
    return 0;
}
"""


class FadeTests(unittest.TestCase):
    def test_how_much_of_itself_each_band_shows(self):
        at = MAIN.index("#define SLIDE_MS 280u")
        text = MAIN[at:MAIN.index("/* ---- the slide's reckoning ends ---- */")]
        out = ROOT / "build/host-tests"
        out.mkdir(parents=True, exist_ok=True)
        source = out / "v1650_weights.c"
        source.write_text(WEIGHTS.replace("@RECKONING@", text), encoding="utf-8", newline=NL)
        exe = out / "v1650_weights.exe"
        subprocess.run([find_zig(), "cc", "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror", str(source), "-o", str(exe)], check=True)
        self.assertEqual(subprocess.run([str(exe)], capture_output=True, text=True, check=True).stdout.strip(), "0")

    def test_only_when_the_check_passed(self):
        image = function(MAIN, "static u32 chip_ui_compose_slide(u32 target, u32 kind, int new_at, int old_at, u32 new_part, u32 old_part) {")
        self.assertIn("u32 faint = slide.tint_right && (new_part < 256u || old_part < 256u);", image)
        self.assertIn("if (faint && !xo_xe_scene_tint(1)) return 0xf4u;", image)
        self.assertLess(image.index("slide.mesh_top[kind], chip_pose, chip_light"), image.index("xo_xe_scene_tint(1)"))   # The top: as it is.
        self.assertLess(image.index("if (faint) xo_xe_scene_tint(0);"), image.index("chip_arrow_draw()"))                 # The pointer too.
        show = function(MAIN, "static void chip_ui_show(void) {")
        self.assertIn("if (slide.tint_right) slide_weights(slide_eased(ms), slide.fading, &new_part, &old_part);", show)
        self.assertIn("if (slide.fading) new_at = old_at = 0;", show)
        self.assertIn("slide.fading = slide.tint_right && xo_theme_value(XO_THEME_SLIDE) == 2u;", MAIN)

    def test_checked_at_power_on(self):
        check = function(MAIN, "static u32 chip_tint_check(u32 *worst) {")
        self.assertIn("for (u32 part = 256u; part >= 128u; part -= 128u) {", check)     # Whole, then by half.
        self.assertIn("expected |= ((over * part + under * (256u - part)) / 256u) << shift;", check)
        self.assertIn("xo_xe_scene_show_into(0xff000000u, XO_BACK_BASE, &draw_report)", check)   # Into the hidden image.
        self.assertIn("return worst_now <= 3u;", check)
        boot = function(MAIN, "static void chip_slide_boot(void) {")
        self.assertIn("slide.tint_right = chip_tint_check(&worst);", boot)
        self.assertIn('"INTERFACE PAR LA PUCE : FONDU VERIFIE, ECART AU PLUS "', boot)
        width = int(re.search(r"#define XO_NETLOG_WIDTH (\d+)u", (ROOT / "include/net.h").read_text(encoding="utf-8")).group(1))
        self.assertLess(len("INTERFACE PAR LA PUCE : PAS DE FONDU (VERIFICATION MAUVAISE), ECART AU PLUS 255"), width)

    @unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
    def test_the_themes_word(self):
        lib = load_renderer()
        try:
            for text, value in ((b"glissement=fondu\n", 2), (b"glissement=oui\n", 1), (b"glissement=non\n", 0)):
                t = ctypes.create_string_buffer(256)
                lib.xo_theme_read(text, len(text), t)
                lib.xo_theme_use(t)
                self.assertEqual(lib.xo_theme_value(SLIDE), value, text)
        finally:
            lib.xo_theme_use(None)
        self.assertEqual(lib.xo_theme_value(SLIDE), 1)


if __name__ == "__main__":
    unittest.main()

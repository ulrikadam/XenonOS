"""V1.64.0 (step 2 of the menu by the chip, the user's "Oui, étape 2", 15 December 2026).

A theme's picture was stretched by the processor from half the image's size. When the chip draws the interface it
is now the chip's own ground: made the image's size once, laid by a pose a little larger than the screen, and
moved slowly (a theme says "fond_mouvement=non" to keep it still); the background's lights go over it on the half
picture, alone. Checked at power-on like the rest (a known square laid twice its size and moved, read back), or
drawn as before. A theme with a picture is written, Horizon.

And where an image's time goes while the chip slides: the trials of V1.63.0 and V1.63.1 showed 66 ms between two
images again and again, and nothing said where; the journal now says, for the worst one of each ten seconds.
Nothing here was observed on a console.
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
THEME = (ROOT / "kernel/theme.c").read_text(encoding="utf-8")
NL = chr(10)
DRIFT = 10                                          # XO_THEME_DRIFT.


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


RECKONING = r"""
#include <stdio.h>
typedef unsigned int u32;
@RECKONING@
int main(void) {
    u32 wrong = 0;
    int x, y, most = 0, least = 0, step = 0;
    /* A wave: from nothing up to 4096, down to -4096, back; the same a period later; never a jump. */
    wrong += (ground_wave(0, 1000) != 0 || ground_wave(250, 1000) != 4096 || ground_wave(750, 1000) != -4096) << 0;
    for (u32 ms = 0; ms < GROUND_SWAY_X_MS * 2u; ++ms) {
        int v = ground_wave(ms, GROUND_SWAY_X_MS), w = ground_wave(ms + 1u, GROUND_SWAY_X_MS);
        if (v > most) most = v;
        if (v < least) least = v;
        if (w - v > step) step = w - v;
        if (v - w > step) step = v - w;
        wrong += (v != ground_wave(ms + GROUND_SWAY_X_MS, GROUND_SWAY_X_MS)) << 1;
    }
    wrong += (most != 4096 || least != -4096) << 2;
    wrong += (step > 2) << 3;                               /* A millisecond moves it two parts of 4096 at most. */
    /* The picture never shows an edge: its place stays inside what its scale hides on each side. */
    int hidden = (GROUND_SCALE_NUM - GROUND_SCALE_DEN) * (GROUND_DEN / GROUND_SCALE_DEN);
    for (u32 ms = 0; ms < 200000u; ms += 7u) {
        ground_place(ms, 1, &x, &y);
        wrong += (x > hidden || x < -hidden || y > hidden || y < -hidden) << 4;
    }
    wrong += (hidden != 245760 || 4096 * GROUND_REACH >= hidden) << 5;
    /* Between two images of the screen it moves a small part of a point (an image is 1280 points for 2). */
    ground_place(10000, 1, &x, &y);
    int x0 = x;
    ground_place(10017, 1, &x, &y);
    wrong += ((x - x0) * 640 > GROUND_DEN / 4 || (x0 - x) * 640 > GROUND_DEN / 4) << 6;      /* A quarter of a point. */
    ground_place(12345, 0, &x, &y);
    wrong += (x != 0 || y != 0) << 7;                       /* Not moving: at its place. */
    printf("%u\n", wrong);
    return 0;
}
"""


class ReckoningTests(unittest.TestCase):
    def test_the_ground_s_reckoning(self):
        at = MAIN.index("#define GROUND_SCALE_NUM 53")
        text = MAIN[at:MAIN.index("/* ---- the ground's reckoning ends ---- */")]
        out = ROOT / "build/host-tests"
        out.mkdir(parents=True, exist_ok=True)
        source = out / "v1640_ground.c"
        source.write_text(RECKONING.replace("@RECKONING@", text), encoding="utf-8", newline=NL)
        exe = out / "v1640_ground.exe"
        subprocess.run([find_zig(), "cc", "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror", str(source), "-o", str(exe)], check=True)
        self.assertEqual(subprocess.run([str(exe)], capture_output=True, text=True, check=True).stdout.strip(), "0")


class FormTests(unittest.TestCase):
    def test_the_ground_of_both_images(self):
        ground = function(MAIN, "static u32 chip_ground_draw(void) {")
        self.assertIn("if (!chip_ui.scene_on)" + NL + "        return xo_xe_scene_picture((u32)chip_ui.back,", ground)    # As before.
        self.assertIn("pose[0] = pose[5] = xo_paint_float(chip_ui.scene_scale_num, (u32)chip_ui.scene_scale_den);", ground)
        self.assertIn("xo_xe_scene_picture((u32)chip_ui.scene, video.width, video.height, video.pitch, 1)", ground)       # Smoothed.
        self.assertLess(ground.index("(u32)chip_ui.scene))"), ground.index("xo_xe_scene_blend_over()"))                   # The lights over it.
        for name in ("static u32 chip_ui_compose(u32 target) {", "static u32 chip_ui_compose_slide(u32 target, u32 kind, int new_at, int old_at, u32 new_part, u32 old_part) {"):
            image = function(MAIN, name)
            self.assertIn("if (!chip_ground_draw()) return 0xf0u;", image)
            self.assertLess(image.index("chip_ground_draw()"), image.index("(u32)chip_ui.layer)"))
        self.assertEqual(set(re.findall(r"xo_xe_\w+", ground)), {"xo_xe_scene_picture", "xo_xe_scene_draw", "xo_xe_scene_blend_over"})
        self.assertNotIn("V1.64.0", (ROOT / "kernel/xe_draw.c").read_text(encoding="utf-8"))      # Nothing new goes to the chip.

    def test_checked_at_power_on_or_as_before(self):
        check = function(MAIN, "static u32 chip_scene_check(u32 *worst) {")
        self.assertIn("chip_ui.scene_scale_num = 2;", check)
        self.assertIn("u32 code = chip_ui_compose(XO_BACK_BASE);", check)
        self.assertLess(check.index("chip_ui.scene_on = 0;"), check.index("if (code) return 0;"))
        self.assertIn("chip_ui.scene_sets = 0;", check)                         # The theme's picture is made again after.
        self.assertIn("return gap <= 3u;", check)
        boot = function(MAIN, "static void chip_slide_boot(void) {")
        self.assertIn("chip_ui.scene_right = chip_scene_check(&worst);", boot)
        turn = function(MAIN, "static void ground_turn(u32 now_ms, u32 animated) {")
        self.assertIn("chip_ui.scene_on = chip_ui.scene_right && chip_ui.scene && given && pw && ph;", turn)
        self.assertIn("u32 moving = animated && xo_theme_value(XO_THEME_DRIFT);", turn)    # Still when the background is.
        for name in ("static void chip_ui_off(u32 code) {", "static void chip_ui_again(void) {"):
            self.assertIn("chip_ui.scene_on = 0;", function(MAIN, name))        # A check draws its own image.

    def test_the_half_picture_carries_the_lights_alone(self):
        bands = function(MAIN, "static u32 chip_ui_bands(u32 layer_due) {")
        self.assertIn("u32 back = !chip_ui.scene_on || chip_ui.scene_lights;", bands)       # V1.70.2: the face's bands first.
        self.assertIn("xo_canvas_layer(&chip_back_canvas, chip_ui.scene_on);", bands)
        self.assertIn("for (u32 k = 0; k < more; ++k) ui_bands[count + k].bare = chip_ui.scene_on;", bands)     # V1.70.2: after the face's.
        self.assertIn("u32 ok = count ? bands_run(ui_bands, count) : 1u;", bands)
        job = function(MAIN, "static u32 ui_band_job(void *argument) {")
        self.assertIn("if (band->backdrop && !band->bare) xo_backdrop_rows(", job)
        self.assertIn("        set[k].bare = 0;", function(MAIN, "static u32 bands_of(struct ui_band *set, const struct xo_canvas *whole, u32 height, const struct xo_backdrop *backdrop,"))

    def test_where_an_image_s_time_goes(self):
        draw = function(MAIN, "static void ui_draw(u32 now) {")
        self.assertIn("        slide.mark_start = start;", draw)
        self.assertIn("            slide.mark_drawn = before;", draw)
        show = function(MAIN, "static void chip_ui_show(void) {")
        for piece in ("slide.worst_away = slide.mark_start - slide.end_tb;", "slide.worst_draw = slide.mark_drawn - slide.mark_start;",
                      "slide.worst_wait = now - slide.mark_drawn;", "slide.end_tb = timebase_low();"):
            self.assertIn(piece, show)
        width = int(re.search(r"#define XO_NETLOG_WIDTH (\d+)u", (ROOT / "include/net.h").read_text(encoding="utf-8")).group(1))
        for line in ("GLISSEMENTS : LE PIRE : AILLEURS 9999 MS, DESSIN 9999 MS, ECRAN 9999 MS, FACE REDESSINEE 1",
                     "INTERFACE PAR LA PUCE : IMAGE DE FOND PAR LE PROCESSEUR, ECART AU PLUS 255"):
            self.assertLess(len(line), width, line)
        for piece in ('"GLISSEMENTS : LE PIRE : AILLEURS "', '" MS, ECRAN "', '" MS, FACE REDESSINEE "'):
            self.assertIn(piece, draw)

    def test_the_theme_s_key(self):
        self.assertIn('"glissement", "fond_mouvement",', THEME)                       # V1.69.0: one more after it.
        self.assertIn('"non", "oui", "non", "lent", "fondu", "non", "oui",', THEME)           # V1.65.0: one more word; V1.74.0: "arc" after.


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class HorizonTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def tearDown(self):
        self.lib.xo_theme_use(None)

    def use(self, data):
        t = ctypes.create_string_buffer(256)
        read = self.lib.xo_theme_read(data, len(data), t)
        self.lib.xo_theme_use(t)
        return read

    def test_the_word(self):
        self.lib.xo_theme_use(None)
        self.assertEqual(self.lib.xo_theme_value(DRIFT), 1)                 # Classique: it moves, when there is one.
        for text, value in ((b"fond_mouvement=non\n", 0), (b"fond_mouvement=lent\n", 1)):
            self.use(text)
            self.assertEqual((self.lib.xo_theme_value(DRIFT), self.lib.xo_theme_value_given(DRIFT)), (value, 1))
        self.use(b"fond_mouvement=vite\n")
        self.assertEqual((self.lib.xo_theme_value(DRIFT), self.lib.xo_theme_value_given(DRIFT)), (1, 0))

    def test_horizon_is_read_whole(self):
        data = (ROOT / "themes/Horizon/THEME.TXT").read_bytes()
        lines = [l for l in data.decode("latin-1").splitlines() if l.strip() and not l.startswith(";") and not l.startswith("nom=")]
        self.assertEqual(self.use(data), len(lines))                        # Every line of it understood.
        self.assertEqual(self.lib.xo_theme_value(DRIFT), 1)
        self.assertLessEqual(len((ROOT / "themes/Horizon").name), 12)

    def test_its_picture_is_one_the_kernel_reads(self):
        data = (ROOT / "themes/Horizon/FOND.JPG").read_bytes()
        self.assertLess(len(data), 8 * 1024 * 1024)
        points = 1920 * 1080
        out = (ctypes.c_uint32 * points)()
        work = ctypes.create_string_buffer(len(data) + 5 * points)
        width, height = ctypes.c_uint32(), ctypes.c_uint32()
        code = self.lib.xo_picture_decode(data, len(data), out, points, work, len(work), ctypes.byref(width), ctypes.byref(height))
        self.assertEqual((code, width.value, height.value), (0, 1280, 720))  # The screen's own size.
        sky, hill = out[40 * 1280 + 640], out[700 * 1280 + 640]             # 0x00RRGGBB: dark blue above, nearly black below.
        self.assertGreater(sky & 0xff, (sky >> 16) & 0xff)
        self.assertLess(max(hill & 0xff, (hill >> 8) & 0xff, (hill >> 16) & 0xff), 60)


if __name__ == "__main__":
    unittest.main()

"""V1.66.0 (step 4 of the menu by the chip, the user's "Oui, étape 4", 15 December 2026): the chosen card.

Each time another card was chosen the processor drew the whole face again, then again for each image of the
card's growth. Now a section's face at rest is drawn with its chosen card as any other, and the chosen card alone
on a layer of its own that the chip lays over the face; another card chosen, and the processor draws that one
card, the chip shrinking and fading the one before while it grows and brings out the new one.

- the reckoning (how far along, the pose that grows a card about its own middle), compiled as it is;
- the chosen card alone is the card the face draws chosen, at the same place, for every card of every section,
  and follows the menu without the face being drawn again;
- the face apart differs from the face as before inside that card only;
- when the face is drawn again and when it is not; any doubt, and the processor's way.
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
from test_v1630 import FaceTests, function  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
SHELL = (ROOT / "kernel/shell.c").read_text(encoding="utf-8")
NL = chr(10)
W, H = 1280, 720
RB, RIGHT = 0x0200, 0x0008

RECKONING = r"""
#include <stdio.h>
typedef unsigned int u32;
@RECKONING@
static double at(int num, u32 den) { return (double)num / (double)den; }
static int near(double a, double b) { return a - b < 1e-6 && b - a < 1e-6; }
int main(void) {
    u32 wrong = 0, sd, ad, ud;
    int s, a, u;
    wrong += (focus_eased(0) != 0u || focus_eased(FOCUS_MS) != 256u || focus_eased(99999u) != 256u) << 0;
    for (u32 ms = 1; ms <= FOCUS_MS; ++ms) wrong += (focus_eased(ms) < focus_eased(ms - 1u)) << 1;
    for (int x = 40; x < 1100; x += 173)
        for (int y = 230; y < 480; y += 97)
            for (int grow = 0; grow <= 12; grow += 4)
                for (u32 part = 0; part <= 256u; part += 32u) {
                    int size = 196;
                    focus_numbers(1280, 720, x, y, size, size, grow, part, &s, &sd, &a, &ad, &u, &ud);
                    double scale = at(s, sd), across = at(a, ad), up = at(u, ud);
                    /* The card's middle, in the image's own measure (two wide, two tall, up is more). */
                    double mx = (2.0 * x + size) / 1280.0 - 1.0, my = 1.0 - (2.0 * y + size) / 720.0;
                    wrong += (!near(mx * scale + across, mx) || !near(my * scale + up, my)) << 2;    /* It stays where it is. */
                    /* Drawn `size + 2 * grow` wide, it shows from `size` (part 0) to as it is drawn (part 256). */
                    double shown = (size + 2.0 * grow) * scale, wanted = size + 2.0 * grow * part / 256.0;
                    wrong += (!near(shown, wanted)) << 3;
                    wrong += (scale > 1.0 + 1e-9 || scale <= 0.5) << 4;                              /* Never larger than drawn. */
                }
    focus_numbers(1280, 720, 100, 300, 160, 160, 8, 256, &s, &sd, &a, &ad, &u, &ud);
    wrong += (s != (int)sd || a != 0 || u != 0) << 5;                                               /* At rest: as it is. */
    printf("%u\n", wrong);
    return 0;
}
"""


class ReckoningTests(unittest.TestCase):
    def test_the_chosen_card_s_reckoning(self):
        at = MAIN.index("#define FOCUS_MS 160u")
        text = MAIN[at:MAIN.index("/* ---- the chosen card's reckoning ends ---- */")]
        out = ROOT / "build/host-tests"
        out.mkdir(parents=True, exist_ok=True)
        source = out / "v1660_focus.c"
        source.write_text(RECKONING.replace("@RECKONING@", text), encoding="utf-8", newline=NL)
        exe = out / "v1660_focus.exe"
        subprocess.run([find_zig(), "cc", "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror", str(source), "-o", str(exe)], check=True)
        self.assertEqual(subprocess.run([str(exe)], capture_output=True, text=True, check=True).stdout.strip(), "0")


class ApartTests(FaceTests):
    def tearDown(self):
        self.lib.xo_shell_apart(0)
        super().tearDown()

    def place(self):
        x, y, size, tall, grow = (ctypes.c_int() for _ in range(5))
        ok = self.lib.xo_shell_apart_card(ctypes.byref(x), ctypes.byref(y), ctypes.byref(size), ctypes.byref(tall), ctypes.byref(grow))
        self.tall = tall.value                                              # V1.68.0: how tall, kept aside.
        return (x.value, y.value, size.value, grow.value) if ok else None

    def rows_and_columns(self, a, b):
        """Where two images differ: (left, top, right, bottom), or None."""
        xs, ys = [], []
        wa, wb = memoryview(a).cast("I"), memoryview(b).cast("I")
        for y in range(0, H):
            row = self.index_all[y]
            hits = [x for x in range(W) if wa[row[x]] != wb[row[x]]]
            if hits:
                ys.append(y)
                xs += [hits[0], hits[-1]]
        return (min(xs), ys[0], max(xs), ys[-1]) if ys else None

    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        from test_interface import reference_index
        cls.index_all = [[reference_index(x, y, cls.k.c.pitch) for x in range(W)] for y in range(H)]

    def test_the_face_apart_differs_inside_the_chosen_card_only(self):
        for name, data in self.themes[:1] + [t for t in self.themes if t[0] in ("Douce", "Horizon")]:
            self.use(data)
            for s in (1, 3, 5):
                self.section(s)
                self.press(RIGHT)
                self.lib.xo_shell_reset()
                self.lib.xo_shell_apart(0)
                self.draw(1000, 0, 0)
                before = self.draw(9000, 0, 0)
                self.lib.xo_shell_apart(1)
                apart = self.draw(9000, 0, 0)
                where = self.place()
                self.assertIsNotNone(where, (name, s))
                x, y, size, grow = where
                box = self.rows_and_columns(before, apart)
                self.assertIsNotNone(box, (name, s))                        # The chosen card is drawn as another.
                halo = 14                                                   # A halo's rings, beyond the growth.
                self.assertGreaterEqual(box[0], x - grow - halo, (name, s, box, where))
                self.assertGreaterEqual(box[1], y - grow - halo, (name, s, box, where))
                self.assertLessEqual(box[2], x + size + grow + halo, (name, s, box, where))
                self.assertLessEqual(box[3], y + size + grow + halo + 12, (name, s, box, where))     # And its shadow.
                # The chosen card alone, laid over it: the face as before, but where the card's glass lets the
                # other card through.
                self.lib.xo_shell_chosen(self.k.canvas)
                both = bytes(self.k.buf)
                again = self.rows_and_columns(before, both)
                if again:
                    self.assertGreaterEqual(again[0], x - grow - halo)
                    self.assertLessEqual(again[2], x + size + grow + halo)
                self.assertNotEqual(both, apart)

    def test_the_chosen_card_follows_the_menu_without_the_face(self):
        self.use(None)
        self.section(5)
        self.lib.xo_shell_reset()
        self.lib.xo_shell_apart(1)
        self.draw(1000, 0, 0)
        self.draw(9000, 0, 0)
        first = self.place()
        self.assertIsNotNone(first)
        seen = {first[:2]}
        for _ in range(3):
            self.press(RIGHT)                                               # Another card: the face is not drawn again.
            ctypes.memset(self.k.buf, 0, ctypes.sizeof(self.k.buf))
            self.lib.xo_shell_chosen(self.k.canvas)
            alone = bytes(self.k.buf)
            where = self.place()
            self.assertIsNotNone(where)
            seen.add(where[:2])
            # Where the face itself would draw it chosen: the same points.
            self.lib.xo_shell_apart(0)
            self.lib.xo_shell_reset()
            self.draw(1000, 0, 0)
            whole = self.draw(9000, 0, 0)
            self.lib.xo_shell_apart(1)
            unchosen = self.draw(9000, 0, 0)
            box = self.rows_and_columns(whole, unchosen)
            x, y, size, grow = self.place()
            self.assertEqual((x, y), where[:2])
            self.assertTrue(x - grow - 14 <= box[0] and box[2] <= x + size + grow + 14, (box, where))
            self.assertTrue(any(alone))
        self.assertEqual(len(seen), 4)                                      # Four cards, four places.

    def test_none_where_there_is_no_card_at_rest(self):
        self.use((ROOT / "themes/Vitrine/THEME.TXT").read_bytes())          # The home as a shop window: not laid in cards
        # (V1.68.0: the home in tiles has its chosen tile apart, tests/test_v1680.py).
        self.section(0)
        self.lib.xo_shell_reset()
        self.lib.xo_shell_apart(1)
        self.draw(1000, 0, 0)
        self.draw(9000, 0, 0)
        self.assertIsNone(self.place())
        self.use(None)
        self.section(2)
        self.lib.xo_shell_reset()
        self.draw(1000, 0, 1)
        self.draw(5000, 0, 1)
        self.press(RB)
        self.draw(5016, 0, 1)                                               # The processor's own slide has begun:
        self.assertIsNone(self.place())                                     # not at rest.
        self.draw(9000, 0, 1)
        self.assertIsNotNone(self.place())
        self.lib.xo_shell_apart(0)
        self.assertIsNone(self.place())

    def test_a_click_knows_the_card_chosen_now(self):
        self.use(None)
        self.section(5)
        self.lib.xo_shell_reset()
        self.lib.xo_shell_apart(1)
        self.draw(1000, 0, 0)
        self.draw(9000, 0, 0)
        x, y, size, _ = self.place()
        self.press(RIGHT)                                                   # The face is not drawn again.
        kind, index, chosen = ctypes.c_uint32(), ctypes.c_uint32(), ctypes.c_uint32()
        self.assertEqual(self.lib.xo_shell_hit(x + 5, y + 5, ctypes.byref(kind), ctypes.byref(index), ctypes.byref(chosen)), 1)
        self.assertEqual((kind.value, chosen.value), (2, self.lib.xo_menu_selection()))


class FormTests(unittest.TestCase):
    def test_when_the_face_is_drawn_again(self):
        draw = function(MAIN, "static void ui_draw(u32 now) {")
        # V1.66.1: the text screen's count aside (choosing a card writes it again), on the main menu only.
        self.assertIn("    u32 rest = sum - xo_menu_selection() - xo_console_generation() * 0x9e3779b1u, chosen_now = xo_menu_selection();", draw)
        self.assertIn("    if (!now && focus.mode && !slide.on && rest && rest == focus.rest && chosen_now != focus.selection) {" + NL
                      + "        focus.due = 1;", draw)                             # V1.67.0: a page's list too (tests/test_v1670.py).
        self.assertIn("    focus.rest = rest;", draw)
        self.assertIn("    u32 stirring = moving;", draw)
        self.assertIn("    if (slide.on || focus.due || focus.on || arc.turning || arc.lighting || arc.levelling || launch.on == 1u) moving = 1;", draw)
        self.assertIn(": !chip_ui.face_ready || said != chip_ui.status_sum || why < 2u || why == 4u || stirring" + NL
                      + "                                   || apart != focus.asked;", draw)
        self.assertIn("u32 apart = focus.right && !slide.on && rest && motion && !stirring && !drawn.rest && !ui.resting", draw)
        self.assertIn("&& !(xo_theme_value(XO_THEME_MOTION) >= 2u && xo_theme_value(XO_THEME_HALO));", draw)   # A halo that breathes.
        self.assertIn("        if (focus.due && focus.mode && !layer_due) focus_draw(0);", draw)
        # V1.66.2: after a slide nothing of the face is taken as still moving: the card is held apart at once.
        self.assertIn("                if (begins) face.busy_until = loop.uptime_ms;", draw)
        # No chosen card at rest after all: the face again as before, before anything is shown, and not asked again.
        refused = draw[draw.index("                if (!focus.mode) {"):]
        refused = refused[:refused.index("                } else {")]
        self.assertIn("focus.blocked = rest + 1u;", refused)
        self.assertIn("xo_shell_apart(0);", refused)
        self.assertIn("xo_shell_face(&chip_layer_canvas, drawn_for, shown_as, &drawn, motion);", refused)
        self.assertIn("        xo_shell_apart(0);", draw[draw.index("slide.on = slide.known = slide.arrow_on = chip_ui.scene_on = 0;"):])

    def test_laid_over_the_face(self):
        image = function(MAIN, "static u32 chip_ui_compose(u32 target) {")
        self.assertLess(image.index("(u32)chip_ui.layer))"), image.index("chip_focus_draw()"))
        self.assertLess(image.index("chip_focus_draw()"), image.index("chip_arrow_draw()"))
        focus = function(MAIN, "static u32 chip_focus_draw(void) {")
        self.assertIn("if (!focus.on) return xo_xe_scene_draw(chip_ui.mesh, chip_pose, chip_light, (u32)focus.now);", focus)   # At rest: as it is.
        self.assertLess(focus.index("pose_before, weigh_before, (u32)focus.before)"), focus.index("pose_now, weigh_now, (u32)focus.now)"))
        self.assertIn("xo_xe_scene_tint(0);", focus)
        slide = function(MAIN, "static u32 chip_ui_compose_slide(u32 target, u32 kind, int new_at, int old_at, u32 new_part, u32 old_part) {")
        self.assertIn("(u32)slide.focus_old))", slide)                      # It leaves with its face.

    def test_only_when_the_chip_can(self):
        boot = function(MAIN, "static void chip_slide_boot(void) {")
        self.assertIn("focus.right = slide.tint_right && chip_ui.scene_right && focus.now && focus.before;", boot)
        for name in ("static void chip_ui_off(u32 code) {", "static void chip_ui_again(void) {"):
            self.assertIn("focus.mode = focus.on = focus.due =", function(MAIN, name))
        self.assertIn("if (!apart.on) shell.grow_ms = now;", SHELL)
        draw = function(MAIN, "static void ui_draw(u32 now) {")
        self.assertIn('"CARTE CHOISIE PAR LA PUCE : "', draw)


if __name__ == "__main__":
    unittest.main()

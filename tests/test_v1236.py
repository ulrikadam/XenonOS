"""V1.23.6 (the review of the kernel, the user's "continue le noyau : allègement, amélioration, rapidité").

- The letters and the pictograms are kept cut down to their ink (scripts/make_ui_assets.py, kernel/paint.c):
  250 KiB less in the kernel, and the same points on the screen: every drawing is put back in its box here
  and compared with what the script draws.
- The interface's bands are waited for without steps of a millisecond (kernel/main.c, as kernel/spread.c).
- A key of the keyboard or of the remote control is no longer taken for a press sent by the PC: it was
  refused wherever the PC must not act (Internet opened, a setting kept, a trial of the Workshop)."""
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
sys.path.insert(0, str(ROOT / "tests"))
from build import find_zig  # noqa: E402
import make_ui_assets  # noqa: E402
import ui_arrays  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
PAINT = (ROOT / "kernel/paint.c").read_text(encoding="utf-8")
ASSETS = (ROOT / "kernel/ui_assets.c").read_text(encoding="utf-8")
NL = chr(10)


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


ARRAYS = ui_arrays.arrays()                 # V1.85.0: in kernel/ui_assets.c or interface/INTERFACE.DAT.


def numbers(kind, name):
    found, values = ARRAYS[name]
    assert found == kind, name
    return values


def put_back(ink, box, offset, which, width, height):
    """The drawing `which` in its whole box: rows of levels, as the script draws them."""
    left, top, w, h = box[which * 4:which * 4 + 4]
    rows = [[0] * width for _ in range(height)]
    row_bytes = (w + 1) // 2
    for y in range(h):
        for x in range(w):
            byte = ink[offset[which] + y * row_bytes + x // 2]
            rows[top + y][left + x] = byte & 15 if x % 2 else byte >> 4
    return rows


class InkTests(unittest.TestCase):
    def test_every_pictogram_is_the_scripts(self):
        saved = 0
        for name, size, only in make_ui_assets.ICON_SIZES:
            drawn = make_ui_assets.icon_levels(size, only)
            ink, box, offset = numbers("u8", "icons_" + name), numbers("u8", "icon_box_" + name), numbers("u32", "icon_offset_" + name)
            self.assertEqual((len(box), len(offset)), (len(drawn) * 4, len(drawn)))
            at = 0
            for which, levels in enumerate(drawn):
                left, top, w, h = box[which * 4:which * 4 + 4]
                self.assertEqual(offset[which], at)
                self.assertTrue(w and h and left + w <= size and top + h <= size, (name, which))
                self.assertEqual(put_back(ink, box, offset, which, size, size), levels.tolist(), (name, which))
                # Cut to the ink: its first and last rows and columns hold some.
                self.assertTrue(levels[top].any() and levels[top + h - 1].any()
                                and levels[:, left].any() and levels[:, left + w - 1].any(), (name, which))
                at += (w + 1) // 2 * h
            self.assertEqual(at, len(ink))
            saved += (size + 1) // 2 * size * len(drawn) - len(ink)
        self.assertGreater(saved, 60000)                    # 145 464 bytes before, 81 993 now.

    def test_every_letter_is_the_scripts(self):
        for name, size, cell_w, cell_h in make_ui_assets.FONTS:
            # V1.76.0: the large light letters are drawn their own way (make_ui_assets.glyphs_thin).
            width, height, _, advances, drawn = (make_ui_assets.glyphs_thin(size, make_ui_assets.THIN[name]) if name in make_ui_assets.THIN
                                                 else make_ui_assets.glyphs(size, cell_w, cell_h))
            ink, box, offset = numbers("u8", "glyphs_" + name), numbers("u8", "box_" + name), numbers("u32", "offset_" + name)
            slot = numbers("u8", "slot_" + name)
            self.assertEqual(numbers("u8", "advance_" + name), list(advances))
            self.assertEqual(len(slot), len(drawn))
            for sign, levels in enumerate(drawn):
                self.assertEqual(put_back(ink, box, offset, slot[sign], width, height), levels.tolist(), (name, sign))

    def test_the_kernel_draws_the_ink_where_it_was(self):
        icon = function(PAINT, "void xo_paint_icon(struct xo_canvas *c, const struct xo_icons *set, u32 icon, int x, int y, u32 rgb, u32 alpha) {")
        self.assertIn("const u8 *box = set->box + at * 4u;", icon)
        self.assertIn("xo_paint_mask(c, x + (int)box[0], y + (int)box[1], box[2], box[3], set->data + set->offset[at],", icon)
        self.assertLess(icon.index("if (at == 255u) return;"), icon.index("set->box + at * 4u"))
        self.assertNotIn("icon_bytes", PAINT + (ROOT / "include/ui_assets.h").read_text(encoding="utf-8"))

    def test_the_reserve(self):
        """What the built kernel leaves of its window: 1 083.9 KiB at V1.23.5, above 1 300 now."""
        elf = ROOT / "build/xenon.elf"
        if not elf.is_file(): self.skipTest("the kernel is not built")
        out = subprocess.run([sys.executable, str(ROOT / "scripts/verify_elf.py"), str(elf)], capture_output=True, text=True)
        report = json.loads(out.stdout)
        symbols = report.get("symbols", report)
        self.assertGreater(symbols["__image_end"] - symbols["__smp_stacks_end"], 512 * 1024)       # V1.42.0: the stack, 16 KiB to 64;
        # V1.49.0: the chip for programs (1 150 before); V1.51.0: the other languages (1 140 before); after V1.51.1,
        # the user's "Oui, à 512 Ko": an alarm, kernel.ld's 64 KiB the wall (1 130 before).


class BandTests(unittest.TestCase):
    def test_a_band_is_watched_for_before_the_wait_by_steps(self):
        run = function(MAIN, "static u32 bands_run(struct ui_band *set, u32 count) {")
        watch = "for (u32 spins = 0; launched[k] && spins < 4000000u && !xo_smp_done(launched[k], &result); ++spins) {}"
        wait = "if (launched[k] && !xo_smp_wait(launched[k], &result, 200u)) {"
        self.assertEqual((run.count(watch), run.count(wait)), (1, 1))
        # On the console only (the PC plays a thread's turn inside xo_smp_wait), and the wait stays after it.
        self.assertLess(run.index("#ifdef __powerpc__"), run.index(watch))
        self.assertLess(run.index(watch), run.index("#endif"))
        self.assertLess(run.index("#endif"), run.index(wait))
        # Watching takes nothing away: the wait that follows still finds the result.
        done = function((ROOT / "kernel/smp.c").read_text(encoding="utf-8"), "u32 xo_smp_done(u32 thread, u32 *result) {")
        self.assertEqual(done.count("slots[thread]"), 1)
        self.assertIn("*result = slots[thread].result;", done)


# ---- a key at the console: the kernel's own functions, the pad and the PC beside it ----
SOURCE = r'''
#include <stdio.h>
typedef unsigned int u32;
struct xo_pad_state { u32 connected, buttons, lt, rt, lx, ly, rx, ry; };
#define UP 0x0001u
#define DOWN 0x0002u
#define A 0x1000u
#define B 0x2000u
static struct { u32 uptime_ms, remote_buttons, remote_until, remote_changed, remote_started, near_buttons, near_until; } loop;
static struct xo_pad_state pad, two, *second;
static const struct xo_pad_state *xo_usb_pad(void) { return &pad; }
static const struct xo_pad_state *xo_usb_player(u32 n) { return n == 2u ? second : 0; }
static struct xo_pad_state merged;
@FUNCTIONS@
int main(void) {
    u32 wrong = 0;
    wrong += effective_pad() != &pad;                       /* Nothing pressed anywhere: the pad itself. */
    loop.uptime_ms = 1000u;
    press_for(A);                                           /* Enter on the keyboard. */
    wrong += (loop.remote_until || loop.remote_buttons) << 1;       /* Never a press sent by the PC. */
    wrong += (loop.near_until != 1060u || !loop.remote_started || !loop.remote_changed) << 2;
    wrong += (effective_pad()->buttons != A || !effective_pad()->connected) << 3;
    loop.remote_buttons = B;                                /* The PC presses at the same time: both. */
    loop.remote_until = 1100u;
    wrong += (effective_pad()->buttons != (A | B)) << 4;
    loop.near_until = loop.near_buttons = 0;                /* The key let go: the PC's alone. */
    wrong += (effective_pad()->buttons != B) << 5;
    loop.remote_until = loop.remote_buttons = 0;
    pad.connected = 1;                                      /* The pad held, a key, the second player. */
    pad.buttons = UP;
    two.connected = 1;
    two.buttons = B;
    second = &two;
    press_for(DOWN);
    wrong += (effective_pad()->buttons != (UP | DOWN | B)) << 6;
    printf("%u", wrong);
    return 0;
}
'''

KEY_FAULTS = [
    ("the key goes as a press of the PC", "    loop.near_until = loop.uptime_ms + 60u;", "    loop.remote_until = loop.near_until = loop.uptime_ms + 60u;"),
    ("the key's button is forgotten", " | (loop.near_until ? loop.near_buttons : 0u);", ";"),
    ("a key alone is not seen", "    u32 sent = loop.remote_until || loop.near_until;", "    u32 sent = loop.remote_until;"),
    ("the PC's press is forgotten", "(loop.remote_until ? loop.remote_buttons : 0u) | ", ""),
]


def key_trial(name, change=None):
    body = NL.join(function(MAIN, start) for start in (
        "static u32 further(u32 a, u32 b) {",
        "static const struct xo_pad_state *effective_pad(void) {",
        "static void press_for(u32 buttons) {"))
    if change:
        assert body.count(change[0]) == 1, change[0]
        body = body.replace(*change)
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source, program = out / (name + ".c"), out / (name + ".exe")
    source.write_text(SOURCE.replace("@FUNCTIONS@", body), encoding="utf-8", newline=NL)
    built = subprocess.run([find_zig(), "cc", "-O2", "-w", str(source), "-o", str(program)], capture_output=True, text=True)
    assert not built.returncode, built.stderr
    return subprocess.run([str(program)], capture_output=True, text=True, timeout=60).stdout


@unittest.skipUnless(os.name == "nt", "a Windows program")
class KeyTests(unittest.TestCase):
    def test_a_key_is_not_a_press_of_the_pc(self):
        self.assertEqual(key_trial("v1236_key"), "0")

    def test_every_fault_is_noticed(self):
        for number, (what, old, new) in enumerate(KEY_FAULTS):
            with self.subTest(what):
                self.assertNotEqual(key_trial("v1236_key_fault%d" % number, (old, new)), "0")

    def test_the_key_is_let_go_and_the_pcs_guards_stay(self):
        release = "        if (loop.near_until && loop.uptime_ms >= loop.near_until) {" + NL \
                  + "            loop.near_until = loop.near_buttons = 0;"
        self.assertEqual(MAIN.count(release), 1)
        self.assertLess(MAIN.index("loop.remote_until = loop.remote_buttons = 0;    /* Remote press released. */"), MAIN.index(release))
        # The remote control and the keyboard go the same way, and nothing but the PC's command sets remote_until.
        self.assertIn("if (buttons) press_for(buttons);", MAIN)
        self.assertEqual(MAIN.count("loop.remote_until = loop.uptime_ms + "), 1)
        self.assertIn("loop.remote_until = loop.uptime_ms + command.milliseconds;", MAIN)
        self.assertNotIn("near_until", MAIN[MAIN.index("    case XO_COMMAND_PAD:"):MAIN.index("    case XO_COMMAND_INFO:")])
        # Every refusal of a press sent by the PC is still there (27 places read remote_until at V1.23.5; V1.35.0:
        # those of the Workshop's trials left with them).
        self.assertGreaterEqual(MAIN.count("APPUI VENU DU PC"), 10)


if __name__ == "__main__":
    unittest.main()

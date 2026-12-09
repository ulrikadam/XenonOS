"""The panel of the guide button (panel in kernel/main.c), taken as it
stands and run on the PC.

In the menu it must stay up until a button answers it. With M67 it closed
at its first turn on the console, after a program had been stopped from its
own panel: the stop asked was still set, and the panel closes at once while
a stop is asked, as it must for a program in front. tests/test_kept.py
checks that no stop is left once a program has ended; this file checks
what the real panel does with one and without one.
"""
import os
import subprocess
import unittest
from pathlib import Path

from native_video import find_zig

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
NL = chr(10)

SOURCE = r"""
#include <stdio.h>
#include <stdlib.h>
typedef unsigned int u32;
#define XO_PAD_UP 0x0001u
#define XO_PAD_DOWN 0x0002u
#define XO_PAD_GUIDE 0x0400u
#define XO_PAD_A 0x1000u
#define XO_PAD_B 0x2000u
#define XO_LAUNCHER_TEXT 80u
@HELPERS@
static struct { u32 uptime_ms, app_stop; } loop;
static struct { u32 on, app; } ui = {1, 0};
static struct { u32 stale; } g3d;
static struct { u32 width, height, bytes, base; } video = {64, 32, 64 * 32 * 4, 0};
/* V1.18.0: the panel drawn by the interface (kernel/shell.c), here only counted. */
#define XO_SHELL_PANEL_CHOICES 6u
struct xo_shell_panel { u32 icon; char label[48]; char name[64]; const char *choices[6]; u32 icons[6]; u32 count, chosen, danger; };
struct xo_shell_status { u32 unused; };
struct xo_canvas { u32 unused; };
static struct { u32 on, lost; } chip_ui;
static struct { u32 on; } film;                     /* V1.25.0: no film by the chip here. */
static u32 display = 1, back[64 * 32], aside[64 * 32], drawn, last_choice, presented, script[8][2], script_count, done_at;
#define XO_BACK_BASE ((u32)back)
#define XO_ASIDE_BASE ((u32)aside)
static u32 hidden_image(void) { return 1; }
static u32 xo_gfx_active(void) { return 0; }
static u32 drawing_target(void) { return 0; }
static u32 xo_gfx_begin(void *v, u32 target, u32 bytes) { (void)v; (void)target; (void)bytes; return 0; }
static void xo_console_hold(u32 on) { (void)on; }
static void xo_gfx_clear(u32 rgb) { (void)rgb; }
static void xo_gfx_stop(void) {}
static void xo_gfx_touch_all(void) {}
static void publish(void) {}
static u32 xo_wifi_online(void) { return 0; }
static u32 xo_smc_sensors(u32 *degrees) { degrees[0] = 50; return 0; }
static void xo_spread_copy(volatile u32 *to, const u32 *from, u32 words) { for (u32 i = 0; i < words; ++i) to[i] = from[i]; }
static u32 xo_canvas_begin(struct xo_canvas *c, void *v, u32 target) { (void)c; (void)v; (void)target; return 0; }
static void panel_status(struct xo_shell_status *s) { s->unused = 0; }
static void xo_dma_sync(const void *at, u32 bytes) { (void)at; (void)bytes; }
static void xo_shell_panel(struct xo_canvas *c, const struct xo_shell_status *s, const struct xo_shell_panel *p) {
    (void)c; (void)s;
    ++drawn;
    last_choice = p->chosen;
    back[0] = 0xBADu;                               /* The panel over the picture. */
}
static void api_gfx_present(void) { ++presented; }
static void step(void) { ++loop.uptime_ms; }
static void serve_media(void) {}                /* V1.17.0: the player's music, not this model's. */
/* The buttons held at each moment: script[i] = {from this millisecond, these buttons}. */
static u32 pad_buttons(void) {
    u32 held = 0;
    for (u32 i = 0; i < script_count; ++i) if (loop.uptime_ms >= script[i][0]) held = script[i][1];
    return held;
}
static u32 xo_smp_done(u32 helper, u32 *result) {
    if (helper != 3u) exit(9);
    if (!done_at || loop.uptime_ms < done_at) return 0;
    *result = 1;
    return 1;
}
@FUNCTION@
/* stop helper done_at then pairs of (ms, buttons) -> chosen, the time it took, panels drawn, picture back */
int main(int argc, char **argv) {
    if (argc < 4) return 8;
    loop.app_stop = (u32)atoi(argv[1]);
    u32 helper = (u32)atoi(argv[2]);
    done_at = (u32)atoi(argv[3]);
    for (int i = 4; i + 1 < argc && script_count < 8; i += 2, ++script_count) {
        script[script_count][0] = (u32)strtoul(argv[i], 0, 0);
        script[script_count][1] = (u32)strtoul(argv[i + 1], 0, 0);
    }
    struct xo_shell_panel p = {0};
    p.count = 2;
    p.choices[0] = "Revenir au programme";
    p.choices[1] = "Arreter le programme";
    p.danger = 1;
    back[0] = 0x1234u;                              /* The menu's picture. */
    u32 chosen = panel(&p, helper);
    printf("%u %u %u %u %u", chosen, loop.uptime_ms, drawn, back[0] == 0x1234u, ui.app);
    return 0;
}
"""


def function(text, name):
    start = text.index(name)
    return text[start:text.index(NL + "}" + NL, start) + 3]


def build():
    start = MAIN.index("#define ROOM(out)")
    helpers = MAIN[start:MAIN.index(NL, MAIN.index("#define log_number(", start)) + 1]
    for helper in ("static u32 put_in(char *out, u32 room, u32 n, const char *text) {",
                   "static u32 put_dec_in(char *out, u32 room, u32 n, u32 value) {",
                   "static u32 put_hex_in(char *out, u32 room, u32 n, u32 value, u32 digits) {",
                   "static void log_number_in(char *out, u32 room, const char *label, u32 value, const char *tail) {"):
        helpers += function(MAIN, helper) + NL
    source_text = SOURCE.replace("@HELPERS@", helpers).replace(
        "@FUNCTION@", function(MAIN, "static u32 panel(struct xo_shell_panel *p, u32 helper) {"))
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source, program = out / "panel.c", out / "panel.exe"
    source.write_text(source_text, encoding="utf-8", newline=NL)
    result = subprocess.run([find_zig(), "cc", "-target", "x86-windows-gnu", "-O1", "-w", str(source), "-o", str(program)],
                            capture_output=True, text=True)
    assert not result.returncode, result.stderr[-3000:]
    return program


@unittest.skipUnless(os.name == "nt", "a Windows program")
class PanelTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.program = build()

    def run_panel(self, stop=0, helper=0, done_at=0, *script):
        result = subprocess.run([str(self.program), str(stop), str(helper), str(done_at)] + [str(x) for x in script],
                                capture_output=True, text=True, timeout=60)
        self.assertEqual(result.returncode, 0, result.stdout)
        chosen, took, drawn, picture_back, app = map(int, result.stdout.split())
        self.assertEqual((picture_back, app), (1, 0))       # The menu's picture and owner come back.
        return chosen, took, drawn

    def test_in_the_menu_it_waits_for_an_answer(self):
        # The guide button that opened it is still held for 80 ms: it does not close it.
        chosen, took, drawn = self.run_panel(0, 0, 0, 0, 0x400, 80, 0, 5000, 0x1000, 5100, 0)
        self.assertEqual(chosen, 1)
        self.assertGreaterEqual(took, 5000)
        chosen, _, drawn = self.run_panel(0, 0, 0, 0, 0x400, 80, 0, 900, 0x0002, 950, 0, 1200, 0x1000, 1300, 0)
        self.assertEqual((chosen, drawn), (2, 2))          # Down once, drawn again, then A.
        for button in (0x2000, 0x400):                     # B, or the guide button pressed again: closed.
            chosen, took, _ = self.run_panel(0, 0, 0, 0, 0x400, 80, 0, 3000, button, 3100, 0)
            self.assertEqual(chosen, 0)
            self.assertGreaterEqual(took, 3000)

    def test_a_stop_still_asked_closes_it_at_once(self):
        """As M67 did in the menu after a program was stopped from its panel:
        so no stop may be left once a program has ended (test_kept.py)."""
        chosen, took, drawn = self.run_panel(1, 0, 0, 0, 0x400, 80, 0, 5000, 0x1000, 5100, 0)
        self.assertEqual(chosen, 0)
        self.assertLess(took, 100)                          # Only the wait for the guide button to be let go.
        self.assertEqual(drawn, 1)                          # Drawn once, gone at once: what was seen.

    def test_a_program_that_ends_meanwhile_closes_it(self):
        chosen, took, _ = self.run_panel(0, 3, 700, 0, 0x400, 80, 0, 5000, 0x1000, 5100, 0)
        self.assertEqual(chosen, 0)
        self.assertLess(took, 800)


class FormTests(unittest.TestCase):
    def test_a_program_s_end_clears_the_stop_asked(self):
        ended = function(MAIN, "static void program_ended(u32 program, u32 result) {")
        self.assertIn("    loop.app_running = 0;" + NL, ended)
        self.assertEqual(ended.count("loop.app_stop = 0;"), 1)


if __name__ == "__main__":
    unittest.main()

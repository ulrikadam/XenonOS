"""V1.23.9 (the user's request of 8 December 2026: "au démarrage à la connexion du wifi le système ne
répond pas quelques secondes [...] et juste après l'écran a un petit flash au passage à la 1080. On
pourrait pas englober tout ça pendant l'écran de démarrage ?").

The logo left two seconds after power-on, and the rest was done under the menu: the key taken by the fast
controller, the Wi-Fi joined again, the 1080p. The logo now stays until these four steps are done (the
key, its settings, the 1080p, the Wi-Fi), says what is being done, and the menu, deaf meanwhile, comes
once, ready. Without a key it leaves after 6 s; at 20 s whatever happens.

The kernel's own functions of the start-up screen against stand-ins for the screen and the steps; every
rule taken out on purpose is noticed. The menu deaf, against the kernel's own menu."""
import ctypes
import os
from pathlib import Path
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig  # noqa: E402
import test_menu  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
NL = chr(10)


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


SOURCE = r'''
#include <stdio.h>
#include <string.h>
typedef unsigned int u32;
#define XO_NETLOG_WIDTH 96
#define BOOT_KEY_WAIT_MS @KEY_WAIT@
#define BOOT_SCREEN_MOST_MS @MOST@
static struct { u32 base, bytes; } video;
static struct { u32 usb_running, uptime_ms, fast_auto_done, wifi_auto_done; } loop;
static struct { u32 settings_done; } face;
static struct { u32 boot_done; } hd_try;
static struct { u32 on; } ui;
static struct { u32 tried, wanted; } chip_ui;
static u32 vm_boot_done, smcserve_boot_done;    /* V1.26.1: in the journal's measures only. */
/* V1.55.0: the start-up screen's helper job, absent here: the screen is drawn still, as before. */
static struct { struct { u32 done, steps; const char *label; u32 *scratch; u32 scratch_words; } anim; u32 stop, whole, frames, drawing, helper, start_tb, faults, paused, ahead; } boot_motion;
static u32 motion_holds;
static void boot_motion_go(void) { boot_motion.paused = 0; }
static void boot_motion_hold(void) { boot_motion.paused = 1; motion_holds++; }
static u32 boot_screen_on, blocks, bar, steps, wholes, held = 1, deaf, menus, wrong_draw;
static const char *said = "";
static char journal[XO_NETLOG_WIDTH];
static u32 xo_usb_storage_blocks(void) { return blocks; }
/* V1.77.0: the start-up's screen is one image of its animation (kernel/bootanim.c), drawn by thread 0 when no job
 * draws it: what the animation is told (the steps, the words) is what it shows. */
#define XO_TIMEBASE_HZ 49875000u
#define BOOT_SETTLED_MS 3200u
static u32 timebase_low(void) { return 1; }
static u32 xo_heap_give(const void *base) { (void)base; return 0; }
static u32 xo_boot_anim_frame(const void *c, volatile u32 *fb, void *a, u32 time_ms, u32 whole) {
    (void)c; (void)fb; (void)a; (void)time_ms;
    bar = boot_motion.anim.done;
    steps = boot_motion.anim.steps;
    if (whole) {
        wholes++;
        said = boot_motion.anim.label;
    }
    return 0;
}
static void xo_flush_framebuffer(u32 base, u32 bytes) { (void)base; (void)bytes; }
static void xo_console_hold(u32 on) { held = on; }
static void xo_menu_deaf(u32 on) { deaf = on; }
static void ui_draw(u32 now) {
    (void)now;
    if (boot_screen_on) wrong_draw = 1;         /* Never while the logo has the screen. */
    ui.on = 1;
    menus++;
}
static void publish(void) {}
static char steps_said[XO_NETLOG_WIDTH];
static void xo_netlog_line(const char *line) {
    if (!strncmp(line, "DEMARRAGE : CLE ", 16)) strncpy(steps_said, line, sizeof(steps_said) - 1);     /* V1.25.1. */
    else strncpy(journal, line, sizeof(journal) - 1);
}
static u32 put(char *out, u32 n, const char *text) { strcpy(out + n, text); return n + (u32)strlen(text); }
static u32 put_dec(char *out, u32 n, u32 value) { return n + (u32)sprintf(out + n, "%u", value); }
@FUNCTIONS@
static void again(u32 usb, u32 key) {
    memset(&loop, 0, sizeof(loop));
    face.settings_done = hd_try.boot_done = ui.on = menus = wholes = deaf = chip_ui.tried = 0;
    chip_ui.wanted = 1;
    journal[0] = 0;
    loop.usb_running = usb;
    blocks = key;
    held = boot_screen_on = 1;
    boot_label = "DEMARRAGE";
    boot_screen_show(0);                        /* As kernel_main: the logo, then its five steps. */
    for (u32 i = 1; i <= 5u; ++i) boot_screen_show(i);
    boot_screen_wait();
}
int main(void) {
    u32 wrong = 0;
    /* A key, its settings, the Wi-Fi, the 1080p: the logo until the last one. */
    again(1, 60000);
    wrong += !boot_screen_on || !deaf || menus || bar != 5u || steps != 11u || !held || strcmp(said, "DEMARRAGE");
    loop.uptime_ms = 2500u;
    boot_screen_turn();
    boot_screen_say("CLE USB");
    boot_screen_say("CLE USB");                 /* Said twice: drawn once. */
    wrong += (!boot_screen_on || bar != 6u || strcmp(said, "CLE USB") || wholes != 2u) << 1;   /* V1.56.0: the Wi-Fi counted. */
    loop.fast_auto_done = 1;
    loop.uptime_ms = 5500u;
    boot_screen_turn();
    wrong += (!boot_screen_on || bar != 7u) << 2;                        /* V1.56.0: the Wi-Fi counted, not waited for. */
    face.settings_done = 1;
    boot_screen_turn();
    boot_screen_say("PROTECTION");
    wrong += (bar != 8u || strcmp(said, "PROTECTION") || wholes != 3u) << 3;
    loop.uptime_ms = 9000u;
    boot_screen_turn();
    wrong += (!boot_screen_on || bar != 8u || menus || !deaf) << 4;     /* Not before the 1080p. */
    boot_screen_say("ECRAN EN 1080P");
    hd_try.boot_done = 1;
    loop.uptime_ms = 9400u;
    boot_screen_turn();
    wrong += (!boot_screen_on || bar != 9u || menus || !deaf) << 15;     /* V1.24.1: not before the chip. */
    boot_screen_say("PUCE GRAPHIQUE");
    boot_screen_again();                        /* Its start emptied the image: the logo again, whole. */
    wrong += (wholes != 6u || bar != 9u || strcmp(said, "PUCE GRAPHIQUE")) << 16;
    chip_ui.tried = 1;
    loop.uptime_ms = 12400u;
    boot_screen_turn();
    wrong += (boot_screen_on || bar != 11u || deaf || menus != 1u || !ui.on) << 5;      /* The menu, once, hearing. */
    wrong += (motion_holds == 0u) << 20;                                  /* V1.55.0: the job held first. */
    wrong += (strcmp(journal, "DEMARRAGE : LE MENU PREND L'ECRAN A 12400 MS, ETAPES FAITES 5 SUR 5") != 0) << 6;
    /* V1.25.1: when each step was first seen done. */
    wrong += (strcmp(steps_said, "DEMARRAGE : CLE 5500 REGLAGES 5500 WIFI 0 1080P 9400 PUCE 12400 MS") != 0) << 19;   /* V1.56.0: behind the menu. */
    boot_screen_turn();
    boot_screen_say("PLUS RIEN");
    boot_screen_again();
    wrong += (menus != 1u || wholes != 6u) << 7;                         /* Over: nothing more is drawn. */
    /* The chip switched off in Réglages: not waited for, once the settings are read. */
    again(1, 60000);
    loop.fast_auto_done = hd_try.boot_done = 1;
    loop.uptime_ms = 7000u;
    boot_screen_turn();
    wrong += (!boot_screen_on || bar != 8u) << 17;                       /* The settings are not read yet. */
    face.settings_done = 1;
    chip_ui.wanted = 0;
    boot_screen_turn();
    wrong += (boot_screen_on || menus != 1u) << 18;
    /* No key: nothing to read, nothing to join. */
    again(1, 0);
    loop.uptime_ms = BOOT_KEY_WAIT_MS - 1u;
    boot_screen_turn();
    wrong += (!boot_screen_on || menus) << 8;
    loop.uptime_ms = BOOT_KEY_WAIT_MS;
    boot_screen_turn();
    wrong += (boot_screen_on || menus != 1u || deaf || !strstr(journal, "ETAPES FAITES 1 SUR 5")) << 9;
    /* A key, and a step that never ends. */
    again(1, 60000);
    loop.fast_auto_done = face.settings_done = 1;
    loop.uptime_ms = BOOT_SCREEN_MOST_MS - 1u;
    boot_screen_turn();
    wrong += (!boot_screen_on || bar != 8u) << 10;
    loop.uptime_ms = BOOT_SCREEN_MOST_MS;
    boot_screen_turn();
    wrong += (boot_screen_on || menus != 1u || deaf) << 11;
    /* No USB at all: the menu at once, as before. */
    again(0, 0);
    wrong += (boot_screen_on || menus != 1u || deaf || bar != 11u) << 12;
    /* No screen, or a failed self-test: no logo was ever shown. */
    again(1, 60000);
    boot_screen_end();
    menus = 0;
    boot_screen_wait();
    boot_screen_turn();
    wrong += (menus != 0u) << 13;
    wrong += wrong_draw << 14;
    printf("%u", wrong);
    return 0;
}
'''

FAULTS = [
    ("the menu hears under the logo", "        xo_menu_deaf(1);\n", ""),
    ("the menu deaf for ever", "    xo_menu_deaf(0);                            /* V1.23.9: the menu hears again. */\n", ""),
    ("the logo leaves before the last step", "    if (done < 5u && loop.uptime_ms < BOOT_SCREEN_MOST_MS", "    if (done < 4u && loop.uptime_ms < BOOT_SCREEN_MOST_MS"),
    ("the 1080p is not waited for", "loop.fast_auto_done + face.settings_done + hd_try.boot_done + 1u",
     "loop.fast_auto_done + face.settings_done + 1u + 1u"),
    ("the chip is not waited for", "(chip_ui.tried || (face.settings_done && !chip_ui.wanted) ? 1u : 0u)", "1u"),
    ("a chip switched off is waited for", "(chip_ui.tried || (face.settings_done && !chip_ui.wanted) ? 1u : 0u)", "(chip_ui.tried ? 1u : 0u)"),
    ("the logo is not drawn again after the chip", "    if (!boot_screen_on) return;\n    boot_whole = 1;\n", "    if (!boot_screen_on) return;\n"),
    ("the logo for 20 s without a key", "        && (xo_usb_storage_blocks() || loop.uptime_ms < BOOT_KEY_WAIT_MS)) {", "        ) {"),
    ("the logo for ever", "    if (done < 5u && loop.uptime_ms < BOOT_SCREEN_MOST_MS", "    if (done < 5u"),
    ("the bar does not move", "        if (5u + done != boot_steps_done) boot_screen_show(5u + done);\n", ""),
    ("what is done is not said", "    boot_label = label;\n    boot_whole = 1;\n", "    boot_label = label;\n"),
    ("the logo kept without USB", "    if (boot_screen_on && loop.usb_running) {", "    if (boot_screen_on) {"),
    ("the menu drawn under the logo", "    boot_screen_on = 0;\n#ifndef XO_CRASH_TEST", "#ifndef XO_CRASH_TEST"),
]


def trial(name, change=None):
    body = NL.join(function(MAIN, start) for start in (
        "static void boot_screen_show(u32 done) {", "static void boot_screen_say(const char *label) {",
        "static void boot_screen_again(void) {",
        "static void boot_screen_end(void) {", "static void boot_screen_wait(void) {", "static void boot_screen_turn(void) {"))
    body = ('#define BOOT_STEPS 11u' + NL + 'static const char *boot_label = "DEMARRAGE";' + NL
            + "static u32 boot_whole, boot_steps_done;" + NL + body)
    if change:
        assert body.count(change[0]) == 1, change[0]
        body = body.replace(*change)
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source, program = out / (name + ".c"), out / (name + ".exe")
    text = SOURCE.replace("@FUNCTIONS@", body).replace("@KEY_WAIT@", "6000u").replace("@MOST@", "20000u")
    source.write_text(text, encoding="utf-8", newline=NL)
    built = subprocess.run([find_zig(), "cc", "-O2", "-w", str(source), "-o", str(program)], capture_output=True, text=True)
    assert not built.returncode, built.stderr
    return subprocess.run([str(program)], capture_output=True, text=True, timeout=60).stdout


@unittest.skipUnless(os.name == "nt", "a Windows program")
class LogoTests(unittest.TestCase):
    def test_the_logo_until_the_start_up_is_over(self):
        self.assertEqual(trial("v1239_logo"), "0")

    def test_every_fault_is_noticed(self):
        for number, (what, old, new) in enumerate(FAULTS):
            with self.subTest(what):
                self.assertNotEqual(trial("v1239_logo_fault%d" % number, (old, new)), "0")


class FormTests(unittest.TestCase):
    def test_what_the_harness_assumes(self):
        self.assertIn("#define BOOT_STEPS 11u", MAIN)
        self.assertIn('static const char *boot_label = "DEMARRAGE";' + NL + "static u32 boot_whole, boot_steps_done;", MAIN)
        self.assertIn("#define BOOT_KEY_WAIT_MS 6000u" + NL + "#define BOOT_SCREEN_MOST_MS 20000u", MAIN)

    def test_nothing_is_drawn_over_the_logo(self):
        draw = function(MAIN, "static void ui_draw(u32 now) {")
        self.assertLess(draw.index("    if (boot_screen_on) return;"), draw.index("    if (!ui.on) {"))
        self.assertLess(draw.index("    if (boot_screen_on) return;"), draw.index("xo_gfx_begin("))

    def test_the_chip_is_started_under_the_logo(self):
        # V1.24.1 (seen on the console with V1.24.0: the screen black for a moment once the menu was there).
        boot = function(MAIN, "static void chip_ui_boot(void) {")
        self.assertIn("    if (programs_open() || g3d.on || !display || !hidden_image() || (!ui.on && !boot_screen_on)) {", boot)
        said = boot.index('    boot_screen_say("PUCE GRAPHIQUE");')
        start = boot.index("    u32 code = chip_scene(&shown, boot_screen_on ? chip_color(BOOT_GROUND_RGB) : 0xff000000u);")
        self.assertLess(said, start)
        # The logo's own colour, not black: XO_BACKGROUND_NORMAL keeps blue first.
        console = (ROOT / "include/console.h").read_text(encoding="utf-8")
        self.assertIn("#define XO_BACKGROUND_NORMAL 0x28181000u", console)
        self.assertIn("#define BOOT_GROUND_RGB 0x101828u", MAIN)
        # The logo whole again right after, and the menu's first image is the chip's.
        self.assertIn("            chip_ui_boot();" + NL + "            boot_screen_again();", MAIN)
        self.assertEqual(MAIN.count("boot_screen_again();"), 1)
        draw = function(MAIN, "static void ui_draw(u32 now) {")
        self.assertNotIn("chip_ui.on = 0", draw[:draw.index("    if (ui.app) return;")])

    def test_the_same_steps_in_the_same_order(self):
        boot = MAIN[MAIN.index("void kernel_main(u32 dtb, u32 entry, u32 pir) {"):]
        marks = ["    boot_screen_wait();", "    for (;;) {", "fast_boot()", "            hd_boot();", "                settings_load();",
                 "                wifi_reconnect();", "        boot_screen_turn();", "        if (xo_wifi_losses() != loop.wifi_losses_seen) {"]
        at = [boot.index(m) for m in marks]
        self.assertEqual(at, sorted(at))
        self.assertEqual(MAIN.count("boot_screen_turn();"), 1)
        # Each long step says what it does, before it starts.
        key = function(MAIN, "static u32 fast_boot(void) {")
        self.assertLess(key.index('boot_screen_say("CLE USB");'), key.index("xo_usb_storage_fast(&report, with);"))
        wifi = function(MAIN, "static u32 wifi_reconnect(void) {")
        self.assertLess(wifi.index('boot_screen_say("CONNEXION AU WIFI");'), wifi.index("xo_wifi_auto(wifi_store, length, &link);"))
        hd = function(MAIN, "static void hd_boot(void) {")
        self.assertLess(hd.index('boot_screen_say("ECRAN EN 1080P");'), hd.index("xo_xenos_hd(cpu_version(), &hd_try.report);"))
        for label in ("DEMARRAGE", "CLE USB", "CONNEXION AU WIFI", "ECRAN EN 1080P"):
            self.assertLessEqual(len(label), 32)        # XO_BOOT_LABEL_MOST.
        # The way back from a 1080p the screen does not show is read from the pad itself, deaf menu or not.
        step = function(MAIN, "static void step(void) {")
        self.assertIn("        hd_escape_turn();", step)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class DeafMenuTests(unittest.TestCase):
    """The kernel's own menu: deaf, nothing moves; hearing again, a button acts once released and pressed."""
    DOWN, RB, A = 0x0002, 0x0200, 0x1000

    @classmethod
    def setUpClass(cls):
        test_menu.MenuTests.setUpClass.__func__(cls)
        cls.lib.xo_menu_deaf.argtypes = [ctypes.c_uint32]
        cls.lib.xo_menu_deaf.restype = None

    def setUp(self):
        test_menu.MenuTests.setUp(self)

    def tearDown(self):
        self.lib.xo_menu_deaf(0)

    def give(self, buttons):
        state = test_menu.PadState(1, buttons, 0, 0, 0, 0, 0, 0)
        return self.lib.xo_menu_input(ctypes.byref(state))

    def where(self):
        return self.lib.xo_menu_screen(), self.lib.xo_menu_section(), self.lib.xo_menu_selection()

    def test_deaf_then_hearing(self):
        start = self.where()
        self.lib.xo_menu_deaf(1)
        for buttons in (self.DOWN, 0, self.RB, 0, self.A, 0, self.DOWN | self.A, 0):
            self.assertEqual(self.give(buttons), 0)
            self.assertEqual(self.where(), start)
        self.give(self.DOWN)                            # Held when the logo leaves:
        self.lib.xo_menu_deaf(0)
        self.assertEqual(self.give(self.DOWN), 0)
        self.assertEqual(self.where(), start)           # it does nothing,
        self.give(0)
        self.give(self.DOWN)
        self.assertNotEqual(self.where(), start)        # until released and pressed again.


if __name__ == "__main__":
    unittest.main()

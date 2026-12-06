"""The front's lights (M129, V1.4.0, the user's request): libxenon's two
messages, 0x99 (the four lights) and 0x8C (the light in the middle), sent by
kernel/smc.c against the simulated controller, and what kernel/main.c sends
for each row of Réglages › Avancé › Voyants (essai).

Which bit lights which light, and in which colour, the PC cannot say: the
high four bits green and the low four red is what Linux's logo (99 01 63)
suggests. Only the console can show it.
"""
import ctypes
import os
import re
import unittest
from pathlib import Path

from native_video import DELAY_HOOK, READ_HOOK, WRITE_HOOK, load_renderer
from usb_sim import SMC, Simulator

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
SMC_C = (ROOT / "kernel/smc.c").read_text(encoding="utf-8")
NL = chr(10)


def function(text, name):
    start = text.index(name)
    return text[start:text.index(NL + "}" + NL, start) + 3]


@unittest.skipUnless(os.name == "nt", "native harness currently targets Windows x64")
class MessageTests(unittest.TestCase):
    def setUp(self):
        self.lib = load_renderer()
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write), DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        self.smc = self.sim.devices[SMC]
        self.smc.messages.clear()

    def test_the_four_lights_as_libxenon_sends_them(self):
        for override, lights, head in ((0, 0, b"\x99\x00\x00"), (1, 0xf0, b"\x99\x01\xf0"), (1, 0x0f, b"\x99\x01\x0f"),
                                       (1, 0x63, b"\x99\x01\x63"), (7, 0x1ff, b"\x99\x01\xff")):
            self.smc.messages.clear()
            self.assertEqual(self.lib.xo_smc_set_led(override, lights), 0)
            self.assertEqual(self.smc.messages, [head + bytes(13)])

    def test_the_middle_light_as_libxenon_sends_it(self):
        for override, on, head in ((1, 1, b"\x8c\x01\x00"), (1, 0, b"\x8c\x03\x00"), (0, 1, b"\x8c\x00\x00"),
                                   (0, 0, b"\x8c\x02\x00")):
            self.smc.messages.clear()
            self.assertEqual(self.lib.xo_smc_set_power_led(override, on), 0)
            self.assertEqual(self.smc.messages, [head + bytes(13)])

    def test_nothing_written_when_the_controller_is_not_ready(self):
        self.smc.ready = False
        self.sim.writes.clear()
        self.assertEqual(self.lib.xo_smc_set_led(1, 0xf0), 1)
        self.assertEqual(self.lib.xo_smc_set_power_led(1, 0), 1)
        self.assertEqual(self.sim.writes, [])
        self.assertEqual(self.smc.messages, [])


class FormTests(unittest.TestCase):
    def table(self):
        start = MAIN.index("static const struct { u8 middle, override, value; const char *text, *note; } led_choice")
        body = MAIN[start:MAIN.index("};", start)]
        return [tuple(int(v, 0) for v in row) for row in re.findall(r"\{(\d), (\d), (0x[0-9a-f]+|\d+), \"", body)]

    def test_each_row_and_what_it_sends(self):
        # The menu's order (kernel/menu.c, led_text): as the console, green, red, orange, off, one by one,
        # Linux's logo, the middle light on, off.
        # V1.5.1: what the console showed (the Slim's four lights are green only; F0 lit nothing, FF all four).
        self.assertEqual(self.table(), [(0, 0, 0), (0, 1, 0xff), (0, 1, 0), (0, 1, 0x10), (0, 1, 0x20), (0, 1, 0x40),
                                        (0, 1, 0x80), (0, 1, 0x10), (0, 1, 0x63), (1, 1, 1), (1, 1, 0)])
        menu = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
        texts = re.findall(r'"((?:QUATRE LUMIERES|LUMIERE CENTRALE) : [^"]+)"', menu)
        self.assertEqual(texts, ["QUATRE LUMIERES : COMME LA CONSOLE", "QUATRE LUMIERES : ALLUMEES",
                                 "QUATRE LUMIERES : ETEINTES", "QUATRE LUMIERES : SEULEMENT LA 1",
                                 "QUATRE LUMIERES : SEULEMENT LA 2", "QUATRE LUMIERES : SEULEMENT LA 3",
                                 "QUATRE LUMIERES : SEULEMENT LA 4", "QUATRE LUMIERES : UNE PAR UNE",
                                 "QUATRE LUMIERES : LE MOTIF DE LINUX", "LUMIERE CENTRALE : ALLUMEE",
                                 "LUMIERE CENTRALE : ETEINTE"])

    def test_one_by_one_ends_as_the_console(self):
        body = function(MAIN, "static void leds_set(u32 choice) {")
        self.assertIn("for (u32 k = 0; k < 4u && !code; ++k) {", body)
        self.assertIn("if (!code) code = xo_smc_set_led(0, 0);", body)
        self.assertEqual(body.count("loop.working++;"), 1)
        self.assertEqual(body.count("loop.working--;"), 1)

    def test_only_from_the_pad_and_its_page(self):
        body = function(MAIN, "static void leds_set(u32 choice) {")
        self.assertLess(body.index("if (loop.remote_until) {"), body.index("xo_smc_set_"))
        self.assertEqual(MAIN.count("leds_set("), 2)                 # Its definition and the action's branch.
        self.assertIn("} else if (action == XO_ACTION_LEDS) {" + NL + "            leds_set(xo_menu_led_choice());",
                      MAIN)
        for name in ("xo_smc_set_led(", "xo_smc_set_power_led("):
            users = [p.name for p in (ROOT / "kernel").glob("*.c") if name in p.read_text(encoding="utf-8")]
            self.assertEqual(sorted(users), ["main.c", "smc.c"], name)
        # Every call in main.c is inside leds_set.
        self.assertEqual(MAIN.count("xo_smc_set_led("), body.count("xo_smc_set_led("))
        self.assertEqual(MAIN.count("xo_smc_set_power_led("), body.count("xo_smc_set_power_led("))

    def test_still_no_fan_voltage_or_speed_message(self):
        for value in ("0x88", "0x94", "0x89", "0x9a"):
            self.assertNotRegex(SMC_C, r"message\[0\] = %s|\{%s," % (value, value))


if __name__ == "__main__":
    unittest.main()

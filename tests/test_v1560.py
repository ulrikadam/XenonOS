"""V1.56.0 (the user's "Oui, derrière le menu", 12 December 2026, step 3 of the plan of docs/DEMARRAGE-ANIME.md):

- the logo no longer waits for the Wi-Fi: the translation, the system controller's service, the 1080p and the chip
  come at once after the key and the settings, and the menu with them;
- the Wi-Fi is joined again once the menu has the screen, and the menu lives meanwhile: while the module is waited
  for at high speed (kernel/usb.c calls the kernel's turn, xo_usb_on_wait), about thirty times a second the clock,
  the first pad, the menu's moves and the drawing; never the Wi-Fi, the key, the network or another device; what
  a press asks of the kernel waits in loop.action until the Wi-Fi is done;
- the Wi-Fi's mark of the status row blinks while it is joined; the journal says how long, and how often the menu
  lived meanwhile.
"""
import ctypes
import os
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
from native_video import Config, MenuInfo, load_renderer, reference_index  # noqa: E402
from test_interface import Canvas, Status  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
USB = (ROOT / "kernel/usb.c").read_text(encoding="utf-8")
NL = chr(10)


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class MarkTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def bar(self, wifi, now):
        k = Canvas(self.lib, 1280, 720)
        tc = Config(0x1e000000, 1280, 720, 1280, 1280 * 736 * 4)
        buf = (ctypes.c_uint32 * (tc.bytes // 4))()
        self.lib.xo_console_init(ctypes.byref(tc), buf, tc.bytes, 0x00102030)
        self.lib.xo_menu_start(ctypes.byref(MenuInfo(0, 0x1000, 0, k.c)))
        self.lib.xo_shell_reset()
        status = Status(b"21:30", b"V1.56.0", b"", wifi, 54, 12, 23, 0, b"", 0, 0, 0)
        self.lib.xo_shell_face(k.canvas, 1000, 0, ctypes.byref(status), 0)
        ctypes.memset(k.buf, 0, ctypes.sizeof(k.buf))
        self.lib.xo_shell_face(k.canvas, now, 0, ctypes.byref(status), 0)
        return [k.buf[reference_index(x, y, 1280)] for y in range(20, 80, 2) for x in range(640, 1280, 2)]

    def test_the_mark_blinks_while_joined(self):
        self.assertNotEqual(self.bar(2, 5000), self.bar(2, 5500))             # Lit, then dim.
        self.assertEqual(self.bar(1, 5000), self.bar(1, 5500))                # Joined: still.
        self.assertEqual(self.bar(0, 5000), self.bar(0, 5500))                # Not joined: still.
        self.assertEqual(self.bar(2, 5500), self.bar(0, 5500))                # Dim as "not joined".


class FormTests(unittest.TestCase):
    def test_the_logo_does_not_wait_for_the_wifi(self):
        turn = function(MAIN, "static void boot_screen_turn(void) {")
        self.assertIn("u32 done = loop.fast_auto_done + face.settings_done + hd_try.boot_done + 1u", turn)
        self.assertNotIn("loop.wifi_auto_done +", turn)
        self.assertIn("(loop.wifi_auto_done || boot_screen_on) && !action", MAIN)          # The translation at once.

    def test_the_wifi_once_the_menu_is_there(self):
        at = MAIN.index("        if (!loop.wifi_auto_done && loop.fast_auto_done && !action && xo_menu_screen() == XO_MENU_MAIN && !boot_screen_on")
        block = MAIN[at:MAIN.index("                publish();", at)]
        self.assertLess(block.index("xo_usb_on_wait(wifi_menu_turn);"), block.index("wifi_reconnect();"))
        self.assertLess(block.index("wifi_reconnect();"), block.index("xo_usb_on_wait(0);"))
        self.assertIn("DEMARRAGE : WIFI DERRIERE LE MENU, RETROUVE EN MS ", block)
        self.assertEqual(MAIN.count("xo_usb_on_wait(wifi_menu_turn);"), 1)                  # At power-on only.

    def test_the_menu_s_turn_touches_the_pad_and_the_image_only(self):
        turn = function(MAIN, "static void wifi_menu_turn(void) {")
        for never in ("network(", "xo_usb_poll(", "xo_usb_poll_more(", "xo_wifi", "xo_disk", "step(", "publish("):
            self.assertNotIn(never, turn)
        self.assertIn("xo_usb_poll_pad()", turn)
        self.assertIn("if (!loop.action) {", turn)                                         # One action waits at a time.
        self.assertIn("XO_TIMEBASE_HZ / 30u", turn)
        self.assertIn("xenonos_mailbox.heartbeat++;", turn)

    def test_the_usb_side_kernel_only(self):
        keep = function(USB, "static void wifi_fast_keep(void) {")
        self.assertIn("wifi_wait_turn();", keep)
        hook = function(USB, "static void wifi_wait_turn(void) {")
        self.assertIn("if (!wait_turn || wait_turn_inside) return;", hook)
        # Inside the loader's "#ifndef XO_IN_LOADER": the small loader stays 8dbc7e5a.
        at = USB.index("static void (*wait_turn)(void);")
        before = USB[:at]
        self.assertGreater(before.rindex("#ifndef XO_IN_LOADER"), before.rindex("#endif"))


if __name__ == "__main__":
    unittest.main()

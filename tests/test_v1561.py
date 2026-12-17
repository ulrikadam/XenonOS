"""V1.56.1 (the user's trial of V1.56.0, 12 December 2026: "ça a mis 8 ans à se connecter !!!"; the journal was
not listened to): while the Wi-Fi was joined behind the menu, the menu's turn drew the whole interface thirty
times a second (its moving background, a breathing halo), each image waiting for the screen's blank. Thread 0
spent most of the Wi-Fi's waits drawing, and the waits went on that much longer (they count their own
milliseconds only).

- the turn now draws only what changed (ui_quiet): after a press, 0.4 s of movement; the Wi-Fi's mark, one image
  twice a second; neither the background's movement nor a breathing halo;
- the journal says where the time goes: the list of networks, each try to join one (xo_wifi_on_mark), and the
  menu's own milliseconds.
"""
import ctypes
import os
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
import test_wifistore  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
NL = chr(10)
MARK = ctypes.CFUNCTYPE(None, ctypes.c_uint32, ctypes.c_uint32)


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class MarkTests(test_wifistore.StoreTests):
    def test_the_steps_told(self):
        seen = []
        hook = MARK(lambda step, value: seen.append((step, value)))
        self.lib.xo_wifi_on_mark(ctypes.cast(hook, ctypes.c_void_p).value)
        try:
            module = self.start(test_wifistore.HOME, "rom")
            module.passphrase, module.wrap, module.dhcp = test_wifistore.PHRASE, self.wrap, dict(self.LAN)
            store, length = self.store_with((b"Maison-Test", test_wifistore.PHRASE))
            result, out = self.auto(store, length)
        finally:
            self.lib.xo_wifi_on_mark(None)
        self.assertEqual(result, 1)
        self.assertEqual(seen[0][0], 1)                                     # The list first, with its networks,
        self.assertGreater(seen[0][1], 0)
        self.assertEqual(seen[1:], [(2, 0)])                                # then one try, joined.


class FormTests(unittest.TestCase):
    def test_the_turn_draws_what_changed_only(self):
        draw = function(MAIN, "static void ui_draw(u32 now) {")
        quiet = draw[draw.index("    if (ui_quiet) {"):]
        self.assertIn("animated = 0;", quiet[:200])
        self.assertIn("moving = (int)(face.busy_until - loop.uptime_ms) > 0;", quiet[:200])
        self.assertNotIn("wifi_joining ? loop.uptime_ms / 500u : 0u) * 0x45d9f3bu", MAIN)      # Not in the sum,
        self.assertIn("u32 blink = wifi_joining ? loop.uptime_ms / 500u + 1u : 0u;", draw)    # one image apart.
        turn = function(MAIN, "static void wifi_menu_turn(void) {")
        self.assertLess(turn.index("ui_quiet = 1;"), turn.index("ui_draw(0);"))
        self.assertLess(turn.index("ui_draw(0);"), turn.index("ui_quiet = 0;"))
        self.assertIn("wifi_turn_ticks += timebase_low() - now;", turn)

    def test_the_steps_listened_to_around_the_reconnection_only(self):
        self.assertEqual(MAIN.count("xo_wifi_on_mark(wifi_mark);"), 1)
        at = MAIN.index("xo_wifi_on_mark(wifi_mark);")
        self.assertLess(at, MAIN.index("                wifi_reconnect();", at))
        self.assertLess(MAIN.index("                wifi_reconnect();", at), MAIN.index("xo_wifi_on_mark(0);", at))


if __name__ == "__main__":
    unittest.main()

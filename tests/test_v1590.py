"""V1.59.0 (the journal of the user's trial of V1.58.0, 12 December 2026: the menu at 6.3 s, then the Wi-Fi behind
it tried the strongest access point first, which gave no address, and found the next one at 21 s; the user's
"Wi-Fi d'abord"):

- the access point that gave an address is kept (REGLAGES.SAV, version 10, bytes 31 to 37), only when it changed,
  without a note on the screen; never said in the journal;
- at power-on it is tried first when it is heard (xo_wifi_prefer), the others after, strongest first, three tries
  at most as before.
"""
import ctypes
import os
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
import test_wifistore  # noqa: E402
from test_wifiscan import ap  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
NL = chr(10)


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class PreferTests(test_wifistore.StoreTests):
    def nets(self):
        return [ap(1, b"Maison-Test", 1, 40), ap(2, b"Maison-Test", 6, 70)]      # The repeater the strongest.

    def run_auto(self, prefer, channel=0):
        module = self.start(self.nets(), "rom")
        module.passphrase, module.wrap, module.dhcp = test_wifistore.PHRASE, self.wrap, dict(self.LAN)
        store, length = self.store_with((b"Maison-Test", test_wifistore.PHRASE))
        self.lib.xo_wifi_prefer(prefer, channel)
        try:
            result, out = self.auto(store, length)
        finally:
            self.lib.xo_wifi_prefer(None, 0)
        point = ctypes.create_string_buffer(6)
        joined = ctypes.c_uint32()
        got = self.lib.xo_wifi_auto_point(point, ctypes.byref(joined))
        self.joined_channel = joined.value
        return result, module, got, point.raw

    def test_the_strongest_first_without_one_kept(self):
        result, module, got, point = self.run_auto(None)
        self.assertEqual(result, 1)
        self.assertEqual(module.joins[0]["bssid"], self.nets()[0]["bssid"])        # Strongest (40 dBm is nearer).
        self.assertEqual((got, point), (1, self.nets()[0]["bssid"]))

    def test_the_kept_one_first(self):
        kept = self.nets()[1]["bssid"]
        result, module, got, point = self.run_auto(kept)
        self.assertEqual(result, 1)
        self.assertEqual(module.joins[0]["bssid"], kept)
        self.assertEqual(len(module.joins), 1)
        self.assertEqual((got, point), (1, kept))

    def test_its_channel_alone_first(self):                                 # V1.60.0.
        kept = self.nets()[1]["bssid"]
        result, module, got, point = self.run_auto(kept, 6)
        self.assertEqual((result, got, point, self.joined_channel), (1, 1, kept, 6))
        self.assertEqual(len(module.joins), 1)
        channels = sorted({c[1] for entry in module.scans for c in entry["channels"]})
        self.assertEqual(channels, [6])                                         # Never every channel.

    def test_its_channel_wrong_then_every_channel(self):                    # V1.60.0.
        kept = self.nets()[1]["bssid"]
        result, module, got, point = self.run_auto(kept, 11)                    # Not there on channel 11.
        self.assertEqual((result, point), (1, kept))
        channels = sorted({c[1] for entry in module.scans for c in entry["channels"]})
        self.assertGreater(len(channels), 3)

    def test_a_kept_one_not_heard_changes_nothing(self):
        result, module, got, point = self.run_auto(bytes([2, 0, 0, 0, 0, 9]))
        self.assertEqual(result, 1)
        self.assertEqual(module.joins[0]["bssid"], self.nets()[0]["bssid"])


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class QuickTests(test_wifistore.StoreTests):
    """V1.61.0: during the reconnection, two DISCOVERs without an offer, then the next access point; by hand, four."""

    def test_two_discovers_then_the_next(self):
        nets = [ap(1, b"Maison-Test", 1, 40), ap(2, b"Maison-Test", 6, 70)]
        module = self.start(nets, "rom")
        module.passphrase, module.wrap = test_wifistore.PHRASE, self.wrap      # No address anywhere.
        store, length = self.store_with((b"Maison-Test", test_wifistore.PHRASE))
        result, out = self.auto(store, length)
        self.assertEqual(result, 2)
        self.assertEqual(len(module.joins), 2)                                  # Both tried,
        self.assertEqual([seen[0] for seen in module.dhcp_seen], [1, 1, 1, 1])  # two DISCOVERs each.

    def test_by_hand_four_as_before(self):
        module = self.listed()
        out = self.connect()
        self.assertEqual(out.kept, 0)
        self.assertEqual([seen[0] for seen in module.dhcp_seen], [1, 1, 1, 1])


class FormTests(unittest.TestCase):
    def test_kept_in_version_10_quietly(self):
        self.assertIn("#define SETTINGS_OLD 39u", MAIN)                     # V1.72.0: version 12, the emulators after.
        save = function(MAIN, "static void settings_write(u32 quiet) {")
        self.assertIn("{'X', 'O', 'U', 'I', 15u,", save)
        self.assertIn("data[38] = (u8)wifi_point_channel;", save)
        self.assertIn("data[31] = (u8)wifi_point_known;", save)
        self.assertIn("if (!quiet)", save)
        load = function(MAIN, "static void settings_load(void) {")
        self.assertIn("(data[4] == 9u && length >= 31u)", load)                  # Version 9 still read.
        self.assertIn("wifi_point_known = data[4] >= 10u && data[31] == 1u;", load)

    def test_given_to_the_power_on_s_reconnection(self):
        at = MAIN.index("xo_wifi_prefer(wifi_point_known ? wifi_point : 0, wifi_point_channel);")
        self.assertLess(at, MAIN.index("                wifi_reconnect();", at))
        self.assertIn("settings_write(1);", MAIN[at:at + 1500])
        self.assertIn('"WIFI : POINT D\'ACCES RETENU POUR LE PROCHAIN DEMARRAGE"', MAIN)
        self.assertNotRegex(MAIN[at:at + 1500], r"put_hex\([^;]*point")               # Never in the journal.


if __name__ == "__main__":
    unittest.main()

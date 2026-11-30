"""Execute the real store of known Wi-Fi networks, and the reconnection that
uses it, on Windows x64. The simulated module and access point are those of
the other Wi-Fi tests."""
import ctypes
import hashlib
import os
import unittest
import test_wifiscan as base
import test_wificonnect as full
from native_video import MenuInfo, PadState, Config, WifiLink, Wpa, snapshot
from wpa_ap import OFFER, AccessPoint

ap = base.ap
BYTES, MOST = 459, 7
PHRASE, HOME = full.PHRASE, full.HOME
PAD_UP, PAD_A, PAD_B, PAD_Y = 0x0001, 0x1000, 0x2000, 0x8000
MENU_MAIN, MENU_WIFI_RESULT, ACTION_REMEMBER = 0, 10, 10


def master(phrase, name):
    return hashlib.pbkdf2_hmac("sha1", phrase, name, 4096, 32)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class StoreTests(unittest.TestCase):
    setUpClass = classmethod(lambda cls: setattr(cls, "lib", base.load_renderer()))
    setUp = base.ScanTests.setUp
    start = base.ScanTests.start
    log = base.ScanTests.log
    lines = base.ScanTests.lines
    key_still_works = base.ScanTests.key_still_works
    wrap = full.ConnectTests.wrap
    listed = full.ConnectTests.listed
    connect = full.ConnectTests.connect
    serve = full.ConnectTests.serve
    LAN = full.ConnectTests.LAN

    def tearDown(self):
        self.lib.xo_wifi_disconnect()
        self.lib.xo_wifi_forget()
        self.lib.xo_netlog_reset()

    # ---- the store itself
    def put(self, store, length, name, key):
        size = self.lib.xo_wifistore_put(store, length, name, len(name), key)
        self.assertEqual(store.raw[BYTES:], b"\xa5" * 16)           # Never past its 459 bytes.
        return size

    def find(self, store, length, name):
        key = ctypes.create_string_buffer(32)
        found = self.lib.xo_wifistore_find(store.raw, length, name, len(name), key)
        return key.raw if found else None

    def test_store_keeps_finds_replaces(self):
        store = ctypes.create_string_buffer(b"\xa5" * (BYTES + 16), BYTES + 16)
        self.assertEqual(self.lib.xo_wifistore_count(store.raw, BYTES), 0)       # Not a store.
        length = self.lib.xo_wifistore_clear(store)
        self.assertEqual((length, store.raw[:4], store.raw[4:BYTES], self.lib.xo_wifistore_count(store.raw, length)),
                         (4, b"XOWF", bytes(BYTES - 4), 0))
        length = self.put(store, length, b"Maison-Test", bytes(range(32)))
        length = self.put(store, length, b"x" * 32, bytes(range(32, 64)))
        self.assertEqual((length, self.lib.xo_wifistore_count(store.raw, length)), (4 + 2 * 65, 2))
        self.assertEqual(self.find(store, length, b"Maison-Test"), bytes(range(32)))
        self.assertEqual(self.find(store, length, b"x" * 32), bytes(range(32, 64)))
        for other in (b"maison-test", b"Maison-Tes", b"Maison-Test ", b"x" * 31, b"", b"x" * 33):
            self.assertIsNone(self.find(store, length, other))
        length = self.put(store, length, b"Maison-Test", b"\x77" * 32)          # Same name: its key changes.
        self.assertEqual((length, self.find(store, length, b"Maison-Test")), (4 + 2 * 65, b"\x77" * 32))
        for name in (b"", b"y" * 33):                                           # Unacceptable names.
            self.assertEqual(self.lib.xo_wifistore_put(store, length, name, len(name), bytes(32)), 0)
        self.assertEqual(self.lib.xo_wifistore_put(None, 4, b"a", 1, bytes(32)), 0)
        self.assertEqual(self.lib.xo_wifistore_put(store, length, b"a", 1, None), 0)

    def test_full_store_drops_the_oldest(self):
        store = ctypes.create_string_buffer(b"\xa5" * (BYTES + 16), BYTES + 16)
        length = self.lib.xo_wifistore_clear(store)
        for index in range(MOST + 2):
            length = self.put(store, length, b"reseau %d" % index, bytes([index]) * 32)
        self.assertEqual((length, self.lib.xo_wifistore_count(store.raw, length)), (BYTES, MOST))
        self.assertIsNone(self.find(store, length, b"reseau 0"))
        self.assertIsNone(self.find(store, length, b"reseau 1"))
        for index in range(2, MOST + 2):
            self.assertEqual(self.find(store, length, b"reseau %d" % index), bytes([index]) * 32)

    def test_damaged_stores_are_empty_and_restarted(self):
        store = ctypes.create_string_buffer(b"\xa5" * (BYTES + 16), BYTES + 16)
        length = self.put(store, self.lib.xo_wifistore_clear(store), b"abc", bytes(32))
        good = store.raw[:length]
        for bad in (b"", good[:3], b"XOWG" + good[4:], good[:-1], good + b"\0", b"XOWF" + bytes(65),
                    b"XOWF" + bytes([33]) + bytes(64), b"XOWF" + good[4:] * 8):
            self.assertEqual(self.lib.xo_wifistore_count(bad, len(bad)), 0, bad[:8])
            self.assertEqual(self.lib.xo_wifistore_find(bad, len(bad), b"abc", 3, ctypes.create_string_buffer(32)), 0)
        self.assertEqual(self.lib.xo_wifistore_count(None, 4), 0)
        ruined = ctypes.create_string_buffer(b"\x99" * (BYTES + 16), BYTES + 16)
        ruined[BYTES:] = b"\xa5" * 16
        length = self.put(ruined, 200, b"neuf", b"\x11" * 32)       # Started afresh, nothing of the old kept.
        self.assertEqual((length, ruined.raw[:4], ruined.raw[69:BYTES]), (69, b"XOWF", bytes(BYTES - 69)))

    # ---- from a kept master key
    def test_handshake_from_a_stored_key(self):
        address, station = bytes.fromhex("0c1122334455"), bytes.fromhex("0a66778899aa")
        point = AccessPoint(PHRASE, b"Maison-Test", address, station, self.wrap)
        wpa = Wpa()
        self.lib.xo_wpa_start_key(ctypes.byref(wpa), master(PHRASE, b"Maison-Test"), address, station, OFFER,
                                  bytes(range(16)))
        self.assertEqual(bytes(wpa.pmk), point.pmk)
        reply, size = ctypes.create_string_buffer(160), ctypes.c_uint32()
        first = point.first()
        self.assertEqual(self.lib.xo_wpa_input(ctypes.byref(wpa), first, len(first), reply, ctypes.byref(size)), 1)
        third = point.take_second(reply.raw[:size.value])
        self.assertIsNotNone(third)                                 # The access point accepts our proof.
        self.assertEqual(self.lib.xo_wpa_input(ctypes.byref(wpa), third, len(third), reply, ctypes.byref(size)), 2)
        self.assertTrue(point.take_fourth(reply.raw[:size.value]))
        # Starting from a key that sits inside the same structure works too.
        self.lib.xo_wpa_start_key(ctypes.byref(wpa), bytes(wpa.pmk), address, station, OFFER, bytes(16))
        self.assertEqual(bytes(wpa.pmk), point.pmk)

    def kept(self):
        name, size, key = ctypes.create_string_buffer(32), ctypes.c_uint32(), ctypes.create_string_buffer(32)
        if not self.lib.xo_wifi_kept(name, ctypes.byref(size), key): return None
        return name.raw[:size.value], key.raw

    def test_what_a_kept_connection_leaves_to_remember(self):
        module = self.listed()
        self.assertIsNone(self.kept())
        module.dhcp = dict(self.LAN)
        out = self.connect()
        self.assertEqual(out.kept, 1)
        self.assertEqual(self.kept(), (b"Maison-Test", master(PHRASE, b"Maison-Test")))
        self.assertNotIn(master(PHRASE, b"Maison-Test")[:8], bytes(out))       # Not in the result handed back.
        self.lib.xo_wifi_forget()                                   # Leaving the page drops it...
        self.assertIsNone(self.kept())
        self.assertEqual(self.lib.xo_wifi_online(), 1)              # ...not the link.
        self.assertEqual(self.lib.xo_wifi_kept(None, None, None), 0)

    def test_nothing_to_remember_without_a_kept_connection(self):
        module = self.listed()
        self.assertEqual(self.connect().kept, 0)                    # Connected, but no address.
        self.assertIsNone(self.kept())
        module.dhcp = dict(self.LAN)
        self.assertEqual(self.connect(phrase=b"mauvaise phrase").outcome, full.NO_THIRD)
        self.assertIsNone(self.kept())                              # A wrong passphrase leaves nothing.

    # ---- reconnection
    def store_with(self, *networks):
        store = ctypes.create_string_buffer(BYTES)
        length = self.lib.xo_wifistore_clear(store)
        for name, phrase in networks:
            length = self.lib.xo_wifistore_put(store, length, name, len(name), master(phrase, name))
        return store.raw, length

    def auto(self, store, length):
        out = WifiLink()
        return self.lib.xo_wifi_auto(store, length, ctypes.byref(out)), out

    def test_reconnection_to_a_known_network(self):
        module = self.start(HOME, "rom")
        module.passphrase, module.wrap, module.dhcp = PHRASE, self.wrap, dict(self.LAN)
        store, length = self.store_with((b"ailleurs", b"autre phrase"), (b"Maison-Test", PHRASE))
        result, out = self.auto(store, length)
        self.assertEqual((result, out.outcome, out.kept, out.address), (1, 0, 1, 0xc0a80125))
        self.assertEqual(self.lib.xo_wifi_online(), 1)
        self.assertTrue(module.ap.accepted_fourth)                  # No passphrase was involved.
        self.assertEqual(module.joins[0]["bssid"], HOME[0]["bssid"])
        self.assertEqual((self.lib.xo_wifi_listed(), self.kept()), (0, None))   # Nothing lingers.
        self.assertEqual(len(module.scans), 4)                      # One search, passive as ever.
        self.assertTrue(all(c[2] & 1 for entry in module.scans for c in entry["channels"]))
        module.pings = 0
        full.ConnectTests.ping(self, module, 1)
        self.serve(20)
        self.assertEqual(len(module.ping_replies), 1)               # A working link.
        self.key_still_works()

    def test_no_known_network_in_range_sends_nothing_more(self):
        module = self.start(HOME, "rom")
        module.passphrase, module.wrap, module.dhcp = PHRASE, self.wrap, dict(self.LAN)
        store, length = self.store_with((b"ailleurs", PHRASE), (b"Invites", PHRASE), (b"groupe ancien", PHRASE))
        result, out = self.auto(store, length)                      # Known names, but open or with an old cipher.
        self.assertEqual((result, self.lib.xo_wifi_online(), module.joins), (0, 0, []))
        empty = ctypes.create_string_buffer(BYTES)
        searches = len(module.scans)
        for store, length in ((empty.raw, self.lib.xo_wifistore_clear(empty)), (b"", 0), (bytes(BYTES), BYTES)):
            self.assertEqual(self.auto(store, length)[0], 0)
        self.assertEqual(len(module.scans), searches)               # An empty store: not even a search.
        self.assertEqual(self.lib.xo_wifi_auto(store, length, None), 0)

    def test_known_network_whose_key_no_longer_fits(self):
        module = self.start(HOME, "rom")
        module.passphrase, module.wrap, module.dhcp = b"nouvelle phrase", self.wrap, dict(self.LAN)
        store, length = self.store_with((b"Maison-Test", PHRASE))   # The passphrase was changed since.
        result, out = self.auto(store, length)
        self.assertEqual((result, out.outcome, out.kept, self.lib.xo_wifi_online()), (2, full.NO_THIRD, 0, 0))
        self.assertEqual((module.keys, len(module.left)), ([], 1))

    def test_strongest_known_network_is_chosen(self):
        nets = [ap(1, b"loin", 1, 80), ap(2, b"pres", 6, 40), ap(3, b"moyen", 11, 60)]
        module = self.start(nets, "rom")
        module.passphrase, module.wrap, module.dhcp = PHRASE, self.wrap, dict(self.LAN)
        store, length = self.store_with((b"loin", PHRASE), (b"moyen", PHRASE))
        self.assertEqual(self.auto(store, length)[0], 1)
        self.assertEqual(module.joins[0]["bssid"], nets[2]["bssid"])

    # ---- the menu key
    def test_y_on_the_result_page_asks_to_remember(self):
        s, c = snapshot(1280, 720, 1280), Config()
        self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c))
        module = self.start(HOME, "rom")
        module.passphrase, module.wrap, module.dhcp = PHRASE, self.wrap, dict(self.LAN)
        info = MenuInfo(0, 0x1000, 0, c)
        self.lib.xo_menu_start(ctypes.byref(info))

        def press(buttons):
            state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
            action = self.lib.xo_menu_input(ctypes.byref(state))
            self.lib.xo_menu_input(ctypes.byref(PadState(1, 0, 0, 0, 0, 0, 0, 0)))
            return action
        for _ in range(5):
            press(PAD_UP)
        press(PAD_A)
        press(PAD_A)
        self.lib.xo_wifi_scan_page()
        press(PAD_A)                                                # The keyboard; the test connects directly.
        self.lib.xo_keyboard_close()
        self.assertEqual(self.lib.xo_wifi_connect_page(0, PHRASE, len(PHRASE)), 0)
        self.assertIn("Y : RETENIR CE RESEAU POUR LES PROCHAINS DEMARRAGES", self.lines())
        self.assertIn("LE MOT DE PASSE EST EFFACE.", self.lines())


if __name__ == "__main__":
    unittest.main()

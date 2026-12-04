"""Execute the real network search on Windows x64 against a simulated module.
The simulated firmware's answers to these commands (characteristics,
receiver, scan) are NOT observations: they follow the structures of the
Linux mwifiex driver, with made-up contents.
"""
import ctypes
import os
import random
import struct
import unittest
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, WifiScan,
                          load_renderer, screen_text, snapshot)
from fat_image import FatImage
from usb_sim import OHCI, Simulator, UsbKey, WifiModule, wireless_receiver

OK, MODULE, SEND, SILENT, RECEIVE, REFUSED, MALFORMED = range(7)
OPEN, WEP, WPA, WPA2 = range(4)
START = b"MRVL\x01" + bytes(11)
RATES = bytes([0x02, 0x04, 0x0b, 0x0c, 0x12, 0x16, 0x18, 0x24, 0x30, 0x48, 0x60, 0x6c])


def ap(index, name, channel, signal, security="wpa2", **more):
    """One made-up access point; its hardware address is derived from `index`."""
    net = {"bssid": bytes([0x02, 0xaa, 0xbb, 0xcc, index >> 8, index & 255]), "channel": channel,
           "signal": signal, "security": security}
    if name is not None: net["name"] = name
    net.update(more)
    return net


HOME = [ap(1, b"Maison-Test", 6, 48), ap(2, b"atelier", 1, 71, "wpa"), ap(3, b"Invites", 11, 60, "open"),
        ap(4, b"vieux routeur", 13, 83, "wep"), ap(5, b"Bureau 2", 6, 55)]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ScanTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        s, c = snapshot(1280, 720, 1280), Config()
        self.assertEqual(self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)), 0)
        self.buf = (ctypes.c_uint32 * (c.bytes // 4))()
        self.assertEqual(self.lib.xo_console_init(ctypes.byref(c), self.buf, c.bytes, BACKGROUND), 0)
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write),
                      DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        self.lib.xo_console_tap(None)
        self.lib.xo_netlog_reset()
        self.hub = self.sim.devices[OHCI[1]]

    def start(self, networks=HOME, mode="rom"):
        self.key = UsbKey(FatImage({"A.TXT": b"x" * 600}))
        self.hub.plug(0, self.key)
        self.module = WifiModule(mode) if mode else None
        if self.module:
            self.module.networks = [dict(n) for n in networks]
            self.hub.plug(2, self.module)
        self.hub.plug(3, wireless_receiver())
        self.assertEqual(self.lib.xo_usb_start(), 2)
        self.lib.xo_usb_poll()
        return self.module

    def scan(self):
        out = WifiScan()
        self.assertEqual(self.lib.xo_wifi_scan(ctypes.byref(out)), out.outcome)
        self.assertLessEqual(out.count, 32)
        for n in out.network[:out.count]:
            self.assertLessEqual(n.name_bytes, 32)
        return out

    def found(self, out):
        return [(bytes(n.name[:n.name_bytes]), n.channel, n.signal, n.security) for n in out.network[:out.count]]

    def log(self):
        out, lines = ctypes.create_string_buffer(1600), []
        while True:
            length = self.lib.xo_netlog_take(out, 1600)
            if not length: return lines
            lines.append(out.raw[51:length].decode("ascii"))

    def lines(self):
        return [line for line in screen_text(self.lib)[:-1] if line]

    def key_still_works(self):
        out = ctypes.create_string_buffer(512)
        for lba in (0, self.key.image.data_lba):
            self.assertEqual(self.lib.xo_usb_storage_read(lba, out), 0)
            self.assertEqual(out.raw, self.key.image.sectors.get(lba, bytes(512)))

    # ---- the normal case
    def test_search_from_a_cold_module(self):
        module = self.start()
        out = self.scan()
        self.assertEqual((out.outcome, out.stage, out.code), (OK, 3, 0))
        self.assertEqual(self.found(out), [(b"Maison-Test", 6, 48, WPA2), (b"Bureau 2", 6, 55, WPA2),
                                           (b"Invites", 11, 60, OPEN), (b"atelier", 1, 71, WPA),
                                           (b"vieux routeur", 13, 83, WEP)])       # Strongest first.
        self.assertEqual((out.seen, out.count, out.commands), (5, 5, 4))
        self.assertEqual((out.info, out.release, out.capabilities, out.region, out.antennas),
                         (1, module.release, module.capabilities, 0x10, 1))
        self.assertEqual((out.hardware, out.version, out.filter_result), (2, 1, 0))
        self.assertEqual(module.filter, 0x00010013)                 # The value the Linux driver uses.
        # Exactly these messages, in this order, reached the module.
        question, start, init, spec, control, *scans = module.received
        self.assertEqual(start, START)
        self.assertEqual((question[:8], init[:8]), (bytes.fromhex("CEFA0DF0A9000800"),) * 2)
        number = spec[8]
        after = lambda step: (number - 1 + step) % 255 + 1          # Numbers run from 1 to 255, then again.
        self.assertEqual(spec, bytes.fromhex("CEFA0DF0" "03004700") + bytes([number, 0, 0, 0])
                         + bytes(8) + b"\xff" * 6 + bytes(49))
        self.assertEqual(control, bytes.fromhex("CEFA0DF0" "28000C00") + bytes([after(1), 0, 0, 0])
                         + struct.pack("<I", 0x00010013))
        self.assertEqual(len(scans), 4)
        for index, (message, channels) in enumerate(zip(scans, ([1, 2, 3, 4], [5, 6, 7, 8], [9, 10, 11, 12],
                                                                [13]))):
            body = (bytes([3]) + bytes(6)                           # Any kind of network, no particular one.
                    + struct.pack("<HHH", 0x0102, 2, 1)
                    + struct.pack("<HH", 0x0101, 7 * len(channels))
                    + b"".join(struct.pack("<BBBHH", 0, c, 0x13, 0, 200) for c in channels)
                    + struct.pack("<HH", 0x0001, 12) + RATES)
            self.assertEqual(message, bytes.fromhex("CEFA0DF0") + struct.pack("<HHHH", 6, 8 + len(body),
                                                                              after(2 + index), 0) + body)
        self.assertEqual(module.mode, "firmware")
        self.assertEqual(self.hub.bad_dma, [])
        self.key_still_works()
        self.assertEqual(self.key.written, [])

    def test_the_module_only_listens(self):
        module = self.start()
        self.scan()
        self.assertEqual(len(module.scans), 4)
        for entry in module.scans:
            self.assertEqual((entry["mode"], entry["bssid"]), (3, bytes(6)))
            self.assertEqual([kind for kind, _ in entry["tlvs"]], [0x0102, 0x0101, 0x0001])     # No name asked for.
            for radio, channel, mode, shortest, longest in entry["channels"]:
                self.assertTrue(mode & 1, "channel %d is not passive" % channel)
                self.assertEqual((radio, shortest, longest), (0, 0, 200))
        heard = [c[1] for entry in module.scans for c in entry["channels"]]
        self.assertEqual(heard, list(range(1, 14)))                 # Channels 1 to 13, once each.

    def test_firmware_already_running_is_not_started_again(self):
        module = self.start(mode="firmware")
        out = self.scan()
        self.assertEqual((out.outcome, out.count), (OK, 5))
        self.assertNotIn(START, module.received)
        self.assertEqual(module.mode, "firmware")
        out = self.scan()                                           # And again, without any restart.
        self.assertEqual((out.outcome, out.count), (OK, 5))
        self.assertNotIn(START, module.received)
        self.assertEqual(len(module.scans), 8)
        self.key_still_works()

    def test_addresses_never_leave_the_search(self):
        module = self.start()
        out = self.scan()
        raw = bytes(out)
        self.assertNotIn(WifiModule.MAC, raw)
        self.assertNotIn(WifiModule.MAC[:4], raw)
        for net in HOME:
            self.assertNotIn(net["bssid"], raw)
            self.assertIn(net["name"], raw)                         # The names are there, as expected.
        self.assertEqual(self.lib.xo_wifi_scan_page(), OK)
        text = "\n".join(self.lines() + self.log())
        for secret in [WifiModule.MAC] + [net["bssid"] for net in HOME]:
            self.assertNotIn(secret.hex().upper(), text.replace(":", "").replace(" ", ""))

    # ---- what is heard
    def test_same_access_point_heard_twice_counts_once(self):
        twice = [ap(1, b"Maison-Test", 6, 70, on=5), ap(1, b"Maison-Test", 6, 48, on=6),
                 ap(1, b"Maison-Test", 6, 75, on=9), ap(2, b"Maison-Test", 6, 52)]      # Same name, other box.
        self.start(twice)
        out = self.scan()
        self.assertEqual(self.found(out), [(b"Maison-Test", 6, 48, WPA2), (b"Maison-Test", 6, 52, WPA2)])
        self.assertEqual((out.seen, out.count), (2, 2))

    def test_hidden_names_and_missing_fields(self):
        nets = [ap(1, b"", 3, 50), ap(2, bytes(8), 3, 51), ap(3, None, 3, 52), ap(4, b"x" * 32, 3, 53),
                ap(5, b"sans canal", None, 54, on=3),
                ap(6, b"\xc3\xa9t\xc3\xa9 \x01", 3, 55),                                # Not plain ASCII.
                ap(7, b"deux noms", 3, 56, extra=bytes([0, 5]) + b"autre"),             # First name wins.
                ap(8, b"nom trop long", 3, 57, extra=b"")]
        nets[7]["name"] = b"y" * 33                                                     # Longer than allowed.
        self.start(nets)
        out = self.scan()
        self.assertEqual(self.found(out), [(b"", 3, 50, WPA2), (b"", 3, 51, WPA2), (b"", 3, 52, WPA2),
                                           (b"x" * 32, 3, 53, WPA2), (b"sans canal", 0, 54, WPA2),
                                           (b"\xc3\xa9t\xc3\xa9 \x01", 3, 55, WPA2), (b"deux noms", 3, 56, WPA2),
                                           (b"", 3, 57, WPA2)])

    def test_security_is_read_from_the_beacon(self):
        rsn = bytes([48, 20, 1, 0]) + bytes(18)
        nets = [ap(1, b"a", 1, 40, "open"), ap(2, b"b", 1, 41, "wep"), ap(3, b"c", 1, 42, "wpa"),
                ap(4, b"d", 1, 43, "wpa2"), ap(5, b"e", 1, 44, "wpa", extra=rsn),       # Both: the stronger.
                ap(6, b"f", 1, 45, "open", extra=bytes([221, 4, 0x00, 0x50, 0xf2, 0x04])),   # Other vendor data.
                ap(7, b"g", 1, 46, "open", extra=bytes([221, 3, 0x00, 0x50, 0xf2]))]    # Too short to tell.
        self.start(nets)
        self.assertEqual([n[3] for n in self.found(self.scan())], [OPEN, WEP, WPA, WPA2, WPA2, OPEN, OPEN])

    def test_more_access_points_than_the_table_holds(self):
        many = [ap(100 + i, b"reseau %02d" % i, 1 + i % 13, 30 + i) for i in range(45)]
        module = self.start(many)
        out = self.scan()
        self.assertEqual((out.outcome, out.seen, out.count), (OK, 45, 32))
        self.assertGreater(out.answer_bytes, 2000)                  # Answers of many packets each.
        signals = [n[2] for n in self.found(out)]
        self.assertEqual(signals, sorted(signals))
        self.assertEqual(len(set(n[0] for n in self.found(out))), 32)
        self.assertEqual(self.hub.bad_dma, [])
        self.assertEqual(module.mode, "firmware")

    def test_answer_that_exactly_fills_its_last_packet(self):
        for zero_packet in (False, True):
            with self.subTest(zero_packet=zero_packet):
                module = self.start([ap(1, b"Maison-Test", 2, 48), ap(2, b"voisin", 7, 60)])
                module.zero_packet = zero_packet
                base = len(module.scan(1, bytes([3]) + bytes(6) + struct.pack("<HH", 0x0101, 7)
                                       + struct.pack("<BBBHH", 0, 2, 0x13, 0, 200)))
                module.scans.clear()
                pad = (-(base + 2)) % 64                            # A filler element brings it to 64 x n.
                module.networks[0]["extra"] = bytes([221, pad]) + bytes(pad)
                out = self.scan()
                self.assertEqual((out.outcome, out.commands), (OK, 4))
                self.assertEqual(self.found(out), [(b"Maison-Test", 2, 48, WPA2), (b"voisin", 7, 60, WPA2)])
                self.assertEqual(out.answer_bytes % 64, (out.answer_bytes - (base + 2 + pad)) % 64)
                self.hub.unplug(2)

    def test_events_before_an_answer_are_skipped(self):
        module = self.start()
        module.before_answer = [struct.pack("<III", 0xbeefface, 0x17, 0), struct.pack("<II", 0xbeefface, 0x2b)]
        out = self.scan()
        self.assertEqual((out.outcome, out.count, out.commands), (OK, 5, 4))

    # ---- failures
    def test_no_module(self):
        self.start(mode=None)
        out = self.scan()
        self.assertEqual((out.outcome, out.stage, out.code, out.count), (MODULE, 0, 1, 0))
        self.assertEqual(self.lib.xo_wifi_scan(None), MODULE)

    def test_firmware_that_cannot_be_started(self):
        module = self.start()
        module.starts = False
        out = self.scan()
        self.assertEqual((out.outcome, out.stage, out.code), (MODULE, 0, 8))        # "Start not confirmed".
        self.assertEqual(len(module.received), 2)                   # Nothing was sent after that.

    def test_commands_left_unanswered(self):
        for command, stage, wait in ((0x0003, 1, 2000), (0x0028, 2, 2000), (0x0006, 3, 4 * 200 + 3000)):
            with self.subTest(command=command):
                module = self.start()
                module.mute = {command}
                before = self.sim.time
                out = self.scan()
                self.assertEqual((out.outcome, out.stage, out.count), (SILENT, stage, 0))
                self.assertGreaterEqual(self.sim.time - before, wait)
                self.assertLess(self.sim.time - before, wait + 300)
                module.mute = set()                                 # The pipe is still usable afterwards.
                self.assertEqual(self.scan().outcome, OK)
                self.key_still_works()
                self.hub.unplug(2)

    def test_search_refused_by_the_firmware(self):
        module = self.start()
        module.scan_result = 2
        out = self.scan()
        self.assertEqual((out.outcome, out.stage, out.code, out.commands, out.count), (REFUSED, 3, 2, 0, 0))
        self.assertEqual(len(module.scans), 1)                      # It did not insist.

    def test_refused_transfers(self):
        module = self.start(mode="firmware")
        original = module.data_out

        def data_out(number, data):                                 # The module refuses the scan command.
            if number == 1 and bytes(data[4:6]) == b"\x06\x00": return "STALL"
            return original(number, data)
        module.data_out = data_out
        out = self.scan()
        self.assertEqual((out.outcome, out.stage, out.code), (SEND, 3, 0x104))
        module.data_out = original
        self.assertEqual(self.scan().outcome, OK)                   # Reopened by the next search.
        self.key_still_works()

    def test_answers_that_contradict_themselves(self):
        cases = {
            "cut short": lambda m: m[:-10],
            "longer than announced": lambda m: m + bytes(70),
            "absurd length": lambda m: m[:6] + struct.pack("<H", 5000) + m[8:],
            "shorter than its first packet": lambda m: m[:6] + struct.pack("<H", 20) + m[8:],
        }
        for name, damage in cases.items():
            with self.subTest(name=name):
                module = self.start([ap(i, b"reseau %d" % i, 2, 40 + i) for i in range(6)])
                module.damage = damage
                out = self.scan()
                self.assertEqual((out.outcome, out.stage, out.count), (MALFORMED, 3, 0))
                module.damage = None
                self.assertEqual(self.scan().outcome, OK)           # Usable again afterwards.
                self.assertEqual(self.hub.bad_dma, [])
                self.hub.unplug(2)

    def test_lengths_inside_the_answer_are_not_trusted(self):
        def rebuilt(body):
            return lambda m: m[:6] + struct.pack("<H", 8 + len(body(m[12:]))) + m[8:12] + body(m[12:])
        cases = {
            "total too large": rebuilt(lambda b: struct.pack("<H", 60000) + b[2:]),
            "count too large": rebuilt(lambda b: b[:2] + b"\xff" + b[3:]),
            "first size zero": rebuilt(lambda b: b[:3] + b"\x00\x00" + b[5:]),
            "first size too large": rebuilt(lambda b: b[:3] + b"\xff\x7f" + b[5:]),
            "nothing after the header": rebuilt(lambda b: b[:3]),
            "header cut": rebuilt(lambda b: b[:1]),
            "element too long": rebuilt(lambda b: b[:3 + 2 + 19] + b"\x00\xf0" + b[3 + 2 + 21:]),
        }
        for name, damage in cases.items():
            with self.subTest(name=name):
                module = self.start([ap(i, b"reseau %d" % i, 2, 40 + i) for i in range(3)])
                module.damage = damage
                out = self.scan()
                self.assertEqual(out.outcome, OK)
                self.assertLessEqual(out.count, 3)
                self.hub.unplug(2)

    def test_random_damage_is_harmless(self):
        rng = random.Random(18)
        module = self.start([ap(i, b"reseau %d" % i, 1 + i % 13, 40 + i) for i in range(20)], mode="firmware")

        def damage(message):
            data = bytearray(message)
            for _ in range(rng.randrange(1, 8)):
                data[rng.randrange(12, len(data))] = rng.randrange(256)
            return bytes(data)
        module.damage = damage
        for _ in range(60):
            out = self.scan()
            self.assertEqual(out.outcome, OK)
            self.assertLessEqual(out.seen, 80)
        self.assertEqual(self.hub.bad_dma, [])
        self.key_still_works()

    # ---- the page and the log
    def row(self, name, channel, signal, security):
        return ("  %-32s   %02d    -%d DBM   %s" % (name, channel, signal, security)).rstrip()

    def test_result_page_and_masked_log(self):
        nets = HOME + [ap(6, b"", 9, 62, "wpa"), ap(7, b"caf\xc3\xa9 du coin", 4, 90, "open")]
        self.start(nets)
        self.assertEqual(self.lib.xo_wifi_scan_page(), OK)
        self.assertEqual(self.lines(), [
            "RESEAUX WIFI",
            "  NOM                               CANAL  SIGNAL    SECURITE",
            ">" + self.row("Maison-Test", 6, 48, "WPA2")[1:], self.row("Bureau 2", 6, 55, "WPA2"),
            self.row("Invites", 11, 60, "OUVERT"), self.row("(NOM CACHE)", 9, 62, "WPA"),
            self.row("atelier", 1, 71, "WPA"), self.row("vieux routeur", 13, 83, "WEP"),
            self.row("caf\xc3? du coin", 4, 90, "OUVERT"),
            "ECOUTE SEULE : LE MODULE N'A RIEN EMIS.", "CROIX : CHOISIR   A : SE CONNECTER   X : ESSAI SANS MOT DE PASSE",
            "B : RETOUR AU MENU"])
        self.assertTrue(all(len(line) <= 64 for line in self.lines()))
        log = self.log()
        self.assertEqual(log[:3], ["WIFI : MICROLOGICIEL 14.76.36.P18 CAPACITES 00000303 REGION 0010 ANTENNES 1",
                                   "WIFI : RECEPTION, RESULTAT 0000",
                                   "WIFI : ECOUTE, 4 COMMANDES, %d OCTETS, 7 RESEAUX"
                                   % sum(len(self.module.scan(1, m[12:])) for m in self.module.received[-4:])])
        self.assertEqual(log[3:], ["WIFI : CANAL 06  -48 DBM  WPA2  NOM DE 11 OCTETS",
                                   "WIFI : CANAL 06  -55 DBM  WPA2  NOM DE 8 OCTETS",
                                   "WIFI : CANAL 11  -60 DBM  OUVERT  NOM DE 7 OCTETS",
                                   "WIFI : CANAL 09  -62 DBM  WPA  NOM CACHE",
                                   "WIFI : CANAL 01  -71 DBM  WPA  NOM DE 7 OCTETS",
                                   "WIFI : CANAL 13  -83 DBM  WEP  NOM DE 13 OCTETS",
                                   "WIFI : CANAL 04  -90 DBM  OUVERT  NOM DE 13 OCTETS"])
        for net in nets:                                            # No name in the log, in any case.
            if net.get("name"):
                self.assertFalse(any(net["name"].decode("latin-1").upper() in line.upper() for line in log))

    def test_page_is_not_copied_to_the_log_by_the_console(self):
        self.start()
        self.lib.xo_console_tap(self.lib.xo_netlog_char)            # As in the running kernel.
        try:
            self.assertEqual(self.lib.xo_wifi_scan_page(), OK)
        finally:
            self.lib.xo_console_tap(None)
        log = self.log()
        self.assertTrue(log and all(line.startswith("WIFI : ") for line in log), log)
        self.assertFalse(any("MAISON" in line.upper() for line in log))

    def test_page_with_many_networks(self):
        self.start([ap(100 + i, b"reseau %02d" % i, 1 + i % 13, 30 + i) for i in range(45)])
        self.assertEqual(self.lib.xo_wifi_scan_page(), OK)
        lines = self.lines()
        self.assertEqual(lines[:3], ["RESEAUX WIFI", "  NOM                               CANAL  SIGNAL    SECURITE",
                                     ">" + self.row("reseau 00", 1, 30, "WPA2")[1:]])   # The page did not scroll.
        self.assertEqual(len([line for line in lines if line[2:].startswith("reseau ")]), 13)
        self.assertIn("ET 32 AUTRES", lines)
        self.assertEqual(lines[-1], "B : RETOUR AU MENU")
        # Exactly as many as fit: fewer networks leave no "others" line.
        self.hub.unplug(2)
        self.start([ap(100 + i, b"reseau %02d" % i, 1 + i % 13, 30 + i) for i in range(13)])
        self.assertEqual(self.lib.xo_wifi_scan_page(), OK)
        lines = self.lines()
        self.assertEqual((lines[0], len([line for line in lines if line[2:].startswith("reseau ")])),
                         ("RESEAUX WIFI", 13))
        self.assertFalse(any("AUTRES" in line for line in lines))
        self.log()
        self.hub.unplug(2)
        self.start([ap(100 + i, b"reseau %02d" % i, 1 + i % 13, 30 + i) for i in range(45)])
        self.assertEqual(self.lib.xo_wifi_scan_page(), OK)
        self.assertEqual(self.log()[2].split(", ")[-1], "45 RESEAUX")

    def test_page_when_nothing_is_heard_or_nothing_works(self):
        self.start([])
        self.assertEqual(self.lib.xo_wifi_scan_page(), OK)
        self.assertEqual(self.lines()[:2], ["RESEAUX WIFI", "AUCUN RESEAU ENTENDU."])
        self.assertEqual(self.log()[-1].split(", ")[-1], "0 RESEAUX")
        self.hub.unplug(2)
        self.start(mode=None)
        self.lib.xo_console_puts(b"ANCIEN TEXTE\n" * 30)
        self.assertEqual(self.lib.xo_wifi_scan_page(), MODULE)
        self.assertEqual(self.lines(), ["RESEAUX WIFI", "LA RECHERCHE N'A PAS ABOUTI.",
                                        "ECHEC 1 A L'ETAPE 0, CODE 00000001",
                                        "ECOUTE SEULE : LE MODULE N'A RIEN EMIS.", "B : RETOUR AU MENU"])
        self.assertEqual(self.log(), ["WIFI : ECHEC 1 A L'ETAPE 0, CODE 00000001, APRES 0 COMMANDES"])
        module = self.start()
        module.scan_result = 2
        self.assertEqual(self.lib.xo_wifi_scan_page(), REFUSED)
        self.assertEqual(self.lines()[2], "ECHEC 5 A L'ETAPE 3, CODE 00000002")
        self.assertEqual(self.log()[-1], "WIFI : ECHEC 5 A L'ETAPE 3, CODE 00000002, APRES 0 COMMANDES")


if __name__ == "__main__":
    unittest.main()

"""Execute the real Wi-Fi connection on Windows x64, end to end: simulated
USB module, and behind it an access point written independently in Python
(tests/wpa_ap.py). What the simulated FIRMWARE does (commands, frame
headers, key installation) is not observed beyond the association: it
follows the Linux mwifiex driver.
"""
import ctypes
import os
import struct
import unittest
import test_wifiscan as base
from native_video import menu_goto, screen_text  # M124: the main menu in sections.
from native_video import Config, MenuInfo, NetCommand, PadState, WifiLink, snapshot
from test_net import BOUND, IDLE, SELECTING, Client, asked
from test_wpa import NEW_KEY, OTHER_KEY
from usb_sim import WifiModule

ap = base.ap
OK, UNFIT, ASSOCIATION, NO_FIRST, NO_THIRD, BAD_PROOF, MALFORMED, SEND, KEYS = range(9)
PAD_UP, PAD_DOWN, PAD_RIGHT, PAD_START, PAD_A, PAD_B, PAD_X = 0x0001, 0x0002, 0x0008, 0x0010, 0x1000, 0x2000, 0x4000
MENU_MAIN, MENU_WIFI_LIST, MENU_WIFI_RESULT, MENU_WIFI_PASSWORD = 0, 8, 10, 11
ACTION_WIFI_JOIN, ACTION_WIFI_CONNECT = 8, 9
PHRASE = b"phrase de test 42"
HOME = [ap(1, b"Maison-Test", 6, 48), ap(2, b"groupe ancien", 1, 60, group=bytes.fromhex("000fac02")),
        ap(3, b"Invites", 11, 70, "open")]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ConnectTests(unittest.TestCase):
    setUpClass = classmethod(lambda cls: setattr(cls, "lib", base.load_renderer()))
    setUp = base.ScanTests.setUp
    start = base.ScanTests.start
    log = base.ScanTests.log
    lines = base.ScanTests.lines
    key_still_works = base.ScanTests.key_still_works

    def tearDown(self):
        self.lib.xo_wifi_disconnect()
        self.lib.xo_wifi_forget()
        self.lib.xo_netlog_reset()
        self.lib.xo_keyboard_close()

    def wrap(self, key, data):
        out = ctypes.create_string_buffer(len(data) + 8)
        self.assertEqual(self.lib.xo_aes_wrap(key, data, len(data), out), 1)
        return out.raw

    def listed(self, phrase=PHRASE, mode="rom"):
        module = self.start(HOME, mode)
        module.passphrase, module.wrap = phrase, self.wrap
        self.assertEqual(self.lib.xo_wifi_scan_page(), 0)
        self.log()
        return module

    def connect(self, row=0, phrase=PHRASE):
        out = WifiLink()
        self.assertEqual(self.lib.xo_wifi_connect(row, phrase, len(phrase), ctypes.byref(out)), out.outcome)
        return out

    # ---- the whole way
    def test_connection_with_the_right_passphrase(self):
        module = self.listed()
        before = len(module.received)
        out = self.connect()
        self.assertEqual((out.outcome, out.code), (OK, 0))
        self.assertEqual((out.join.answered, out.join.status), (1, 0))
        self.assertEqual((out.first, out.second, out.third, out.fourth), (1, 1, 1, 1))
        self.assertEqual((out.keys, out.pairwise_result, out.group_result), (2, 0, 0))
        self.assertEqual((out.frames_after, out.join.left, out.join.left_result), (3, 1, 0))
        point = module.ap
        self.assertTrue(point.accepted_second and point.accepted_fourth)   # The access point agreed, twice.
        # The module received exactly the two keys of this handshake, as Linux hands them over.
        self.assertEqual(module.keys, [(1, 0x0100, 22, 2, 6, point.ptk[32:48], 28),
                                       (1, 0x0100, 22, 2, 5, point.group_key, 28)])
        # Commands: association, our key, the group's key, deauthentication.
        self.assertEqual([m[4:6] for m in module.received[before:]], [b"\x12\x00", b"\x5e\x00", b"\x5e\x00",
                                                                      b"\x24\x00"])
        # On the data pipe: messages 2 and 4 to the access point, then four requests for an
        # address that nobody answers here.
        self.assertEqual(len(module.frames), 6)
        self.assertEqual([seen[0] for seen in module.dhcp_seen], [1, 1, 1, 1])
        self.assertEqual((out.dhcp, out.address, out.pings), (0, 0, 0))
        for frame, size in zip(module.frames, (121, 99)):
            self.assertEqual(struct.unpack("<BBHHH", frame[:8]), (0, 0, 14 + size, 20, 0))
            self.assertEqual(frame[8:20], bytes(12))
            self.assertEqual(frame[20:34], HOME[0]["bssid"] + WifiModule.MAC + b"\x88\x8e")
            self.assertEqual(len(frame), 34 + size)
        self.assertEqual(module.left, [(HOME[0]["bssid"], 3)])
        self.assertEqual(self.hub.bad_dma, [])
        self.key_still_works()
        self.assertEqual(self.key.written, [])

    def test_key_calculated_by_another_thread(self):
        # The processor threads are there for the whole process once they
        # have arrived: the key then goes to one of them, never to thread 1
        # (the kernel's own core) while another is free.
        for thread in range(1, 6):
            self.lib.xo_smp_arrive(thread)
        module = self.listed()
        self.lib.xo_console_tap(self.lib.xo_netlog_char)
        try:
            self.assertEqual(self.lib.xo_wifi_connect_page(0, PHRASE, len(PHRASE)), OK)
        finally:
            self.lib.xo_console_tap(None)
        helper = self.lib.xo_wifi_key_thread()
        self.assertIn(helper, (2, 3, 4, 5))
        self.assertIn("WIFI : CLE CALCULEE PAR LE FIL %d EN 0 MS" % helper, self.log())
        self.assertEqual(self.lib.xo_smp_busy(), 0)
        # OK above means the simulated access point accepted the proof made
        # with that key: it is the right one.

    def test_wrong_passphrase_with_a_helper_thread(self):
        for thread in range(1, 6):
            self.lib.xo_smp_arrive(thread)
        self.listed()
        out = self.connect(phrase=b"pas le bon mot de passe")
        self.assertNotEqual(out.outcome, OK)
        self.assertEqual(self.lib.xo_smp_busy(), 0)                 # The helper is free again.

    def test_twice_in_a_row(self):
        module = self.listed()
        first = self.connect()
        ptk = module.ap.ptk
        second = self.connect()
        self.assertEqual((first.outcome, second.outcome), (OK, OK))
        self.assertNotEqual(ptk, module.ap.ptk)                     # Fresh keys each time.
        self.assertEqual(len(module.keys), 4)

    def test_passphrases_of_every_accepted_length(self):
        for phrase in (b"12345678", b"x" * 63, b"Avec des SIGNES !{~} et 9"):
            with self.subTest(phrase=phrase):
                module = self.listed(phrase)
                self.assertEqual(self.connect(phrase=phrase).outcome, OK)
                self.assertTrue(module.ap.accepted_fourth)
                self.hub.unplug(2)

    # ---- the wrong passphrase
    def test_wrong_passphrase(self):
        module = self.listed()
        before = self.sim.time
        out = self.connect(phrase=b"mauvaise phrase")
        self.assertEqual(out.outcome, NO_THIRD)
        self.assertEqual((out.first, out.second, out.third, out.fourth), (3, 3, 0, 0))    # It asked three times.
        self.assertEqual((out.keys, out.frames_after), (0, 0))
        self.assertEqual(module.keys, [])                           # No key reached the module.
        self.assertFalse(module.ap.accepted_second)
        self.assertEqual(module.left, [(HOME[0]["bssid"], 3)])      # We left properly.
        self.assertGreaterEqual(self.sim.time - before, 10000)
        self.assertEqual(self.connect().outcome, OK)                # The right one works afterwards.

    # ---- what is not attempted
    def test_unfit_requests_send_nothing(self):
        module = self.listed()
        before = len(module.received)
        for row, phrase in ((0, b"1234567"), (0, b"x" * 64), (0, b""), (1, PHRASE), (2, PHRASE), (3, PHRASE),
                            (99, PHRASE)):
            out = self.connect(row, phrase)
            self.assertEqual((out.outcome, out.join.answered), (UNFIT, 0), (row, phrase))
        self.assertEqual(self.lib.xo_wifi_connect(0, None, 10, ctypes.byref(WifiLink())), UNFIT)
        self.assertEqual(self.lib.xo_wifi_connect(0, PHRASE, len(PHRASE), None), UNFIT)
        self.assertEqual((len(module.received), module.frames), (before, []))
        self.lib.xo_wifi_forget()
        self.assertEqual(self.connect().outcome, UNFIT)

    # ---- failures along the way
    def test_refused_association(self):
        module = self.listed()
        module.join_status = 17
        out = self.connect()
        self.assertEqual((out.outcome, out.join.status, out.first, out.keys), (ASSOCIATION, 17, 0, 0))
        self.assertEqual((module.frames, module.keys), ([], []))

    def test_access_point_that_never_starts(self):
        module = self.listed()
        module.sends_first_message = False
        out = self.connect()
        self.assertEqual((out.outcome, out.first, out.join.left), (NO_FIRST, 0, 1))
        self.assertEqual(module.keys, [])

    def test_impostor_third_message(self):
        module = self.listed()
        original = module.station_frame

        def station_frame(frame):                                   # Answers message 2 with a forged message 3.
            from wpa_ap import AccessPoint
            forger = AccessPoint(b"autre phrase", b"Maison-Test", HOME[0]["bssid"], WifiModule.MAC, self.wrap)
            forger.anonce, forger.replay = module.ap.anonce, module.ap.replay
            forger.derive(frame[34 + 17:34 + 49])
            module.data_pending.append(module.delivered(HOME[0]["bssid"], forger.third()))
        module.station_frame = station_frame
        out = self.connect()
        self.assertEqual((out.outcome, out.second, out.fourth, out.keys), (BAD_PROOF, 1, 0, 0))
        self.assertEqual(module.keys, [])
        self.assertEqual(len(module.left), 1)
        module.station_frame = original

    def test_module_refusing_a_key(self):
        for refused, keys in ((6, 1), (5, 2)):
            with self.subTest(refused=refused):
                module = self.listed()
                module.key_results = {refused: 2}
                out = self.connect()
                self.assertEqual((out.outcome, out.code, out.keys, out.frames_after), (KEYS, 2, keys, 0))
                self.assertEqual(len(module.keys), keys)
                self.assertEqual(len(module.left), 1)
                self.hub.unplug(2)

    def test_message_that_cannot_be_sent(self):
        module = self.listed()
        original = module.data_out

        def data_out(number, data):
            if number == 2: return "STALL"
            return original(number, data)
        module.data_out = data_out
        out = self.connect()
        self.assertEqual((out.outcome, out.code, out.first, out.second), (SEND, 0x104, 1, 0))
        self.assertEqual(module.keys, [])

    # ---- an address, then ARP and ping
    LAN = {"address": bytes([192, 168, 1, 37]), "server": bytes([192, 168, 1, 1]), "mask": bytes([255, 255, 255, 0]),
           "router": bytes([192, 168, 1, 1]), "lease": 86400}

    def online(self, pings=0):
        module = self.listed()
        module.dhcp, module.pings = dict(self.LAN), pings
        out = self.connect()
        self.assertEqual((out.outcome, out.dhcp, out.kept, self.lib.xo_wifi_online()), (OK, 2, 1, 1))
        self.log()
        return module

    def serve(self, turns=60):
        """Turns of the kernel's main loop, as far as the Wi-Fi link goes."""
        commands = []
        for _ in range(turns):
            command = NetCommand()
            self.lib.xo_wifi_service(ctypes.byref(command))
            if command.length: commands.append(bytes(command.text[:command.length]))
            self.sim.delay(1)
        return commands

    def test_address_from_the_access_point_and_the_link_stays(self):
        module = self.listed()
        module.dhcp, module.pings = dict(self.LAN), 3
        before = self.sim.time
        out = self.connect()
        self.assertEqual((out.outcome, out.dhcp, out.kept), (OK, 2, 1))
        self.assertEqual((out.address, out.mask, out.router, out.lease_seconds),
                         (0xc0a80125, 0xffffff00, 0xc0a80101, 86400))
        self.assertLess(self.sim.time - before, 3000)               # No waiting once the address is there.
        # One DISCOVER, then one REQUEST for the address offered: broadcasts of 342 bytes.
        self.assertEqual(module.dhcp_seen, [(1, None, 342, b"\xff" * 6, b"\x80\x00"),
                                            (3, self.LAN["address"], 342, b"\xff" * 6, b"\x80\x00")])
        self.assertEqual((self.lib.xo_wifi_online(), module.left), (1, []))     # Still there.
        self.assertEqual((module.arp_replies, module.ping_replies), ([], []))   # Nothing served yet.
        # The main loop then serves the link, a frame at a time, without waiting.
        before = self.sim.time
        self.assertEqual(self.serve(40), [])
        self.assertLess(self.sim.time - before, 100)                # Hardly more than the test's own 40 ms.
        (arp,) = module.arp_replies
        self.assertEqual(arp[:12], module.HOST_MAC + WifiModule.MAC)
        self.assertEqual(struct.unpack(">HHBBH6s4s6s4s", arp[14:42]),
                         (1, 0x0800, 6, 4, 2, WifiModule.MAC, self.LAN["address"], module.HOST_MAC, module.HOST_IP))
        self.assertEqual(len(module.ping_replies), 3)
        for index, reply in enumerate(module.ping_replies):
            self.assertEqual(reply[:12], module.HOST_MAC + WifiModule.MAC)
            self.assertEqual((reply[26:30], reply[30:34]), (self.LAN["address"], module.HOST_IP))
            self.assertEqual((module.checksum(reply[14:34]), module.checksum(reply[34:])), (0, 0))
            self.assertEqual(reply[42:], bytes(range(index, index + 32)))
        self.assertEqual(self.hub.bad_dma, [])
        self.key_still_works()                                      # The key, while a read is pending.
        self.assertEqual(self.serve(20), [])
        self.assertEqual(self.lib.xo_wifi_online(), 1)

    def ping(self, module, index):
        echo = struct.pack(">BBHHH", 8, 0, 0, 9, index) + bytes([index]) * 24
        echo = echo[:2] + struct.pack(">H", module.checksum(echo)) + echo[4:]
        module.data_pending.append(module.delivered(module.HOST_MAC,
                                                    module.ipv4(1, module.HOST_IP, self.LAN["address"], echo), 0x0800))

    def test_link_keeps_answering_and_survives_the_rest(self):
        module = self.online()
        for index in range(5):
            self.ping(module, index)
            self.serve(15)
            self.assertEqual(len(module.ping_replies), index + 1)
            if index == 1: self.lib.xo_wifi_forget()                # Leaving the pages erases the list, not the link.
            if index == 2: self.key_still_works()
        big = bytes(range(256)) * 5                                 # A frame of many packets.
        echo = struct.pack(">BBHHH", 8, 0, 0, 9, 77) + big
        echo = echo[:2] + struct.pack(">H", module.checksum(echo)) + echo[4:]
        module.data_pending.append(module.delivered(module.HOST_MAC,
                                                    module.ipv4(1, module.HOST_IP, self.LAN["address"], echo), 0x0800))
        self.serve(30)
        self.assertEqual(module.ping_replies[-1][42:], big)
        self.assertEqual((self.lib.xo_wifi_online(), self.hub.bad_dma), (1, []))

    def test_commands_and_log_over_the_link(self):
        module = self.online()
        payload = b"#7 PING"
        udp = struct.pack(">HHHH", 50000, 3601, 8 + len(payload), 0) + payload
        module.data_pending.append(module.delivered(module.HOST_MAC, module.ipv4(17, module.HOST_IP, b"\xff" * 4, udp),
                                                    0x0800, b"\xff" * 6))
        self.assertEqual(self.serve(20), [payload])                 # Handed to the kernel, like on the cable.
        other = struct.pack(">HHHH", 50000, 3602, 8 + len(payload), 0) + payload
        module.data_pending.append(module.delivered(module.HOST_MAC, module.ipv4(17, module.HOST_IP, b"\xff" * 4, other),
                                                    0x0800, b"\xff" * 6))
        self.assertEqual(self.serve(20), [])                        # Another port: nothing.
        # A log line: broadcast while nobody commands, then straight to whoever does.
        sent = len(module.frames)
        self.lib.xo_netlog_line(b"BONJOUR")
        self.lib.xo_wifi_log()
        frame = module.frames[-1][20:]
        self.assertEqual(len(module.frames), sent + 1)
        self.assertEqual((frame[:6], frame[6:12], frame[26:30], frame[30:34]),
                         (b"\xff" * 6, WifiModule.MAC, self.LAN["address"], b"\xff" * 4))
        line = frame[42:]
        self.assertEqual((struct.unpack(">HH", frame[34:38]), line[:3], line[8:]), ((3600, 3600), b"XO ", b" BONJOUR"))
        self.lib.xo_netlog_listener(module.HOST_MAC, int.from_bytes(module.HOST_IP, "big"))
        self.lib.xo_wifi_log()
        self.assertEqual(module.frames[-1][20:26], b"\xff" * 6)      # Still broadcast as well...
        frame = module.frames[-2][20:]                              # ...after the direct copy.
        self.assertEqual((frame[:6], frame[6:12], frame[26:30], frame[30:34], frame[22]),
                         (module.HOST_MAC, WifiModule.MAC, self.LAN["address"], module.HOST_IP, 1))
        self.assertEqual((module.checksum(frame[14:34]), frame[42:]), (0, line))    # The same line, same number.
        # The same line is still there for the cable, under the wired identity.
        out = ctypes.create_string_buffer(1600)
        length = self.lib.xo_netlog_take(out, 1600)
        self.assertEqual((out.raw[26:30], out.raw[42:length]), (bytes([169, 254, 36, 60]), line))
        self.lib.xo_wifi_log()                                      # Nothing waits: nothing is sent.
        self.assertEqual(len(module.frames), sent + 3)
        counters = (ctypes.c_uint32 * 5)()
        self.lib.xo_wifi_counters(counters)
        # In: the host's ARP question and two datagrams. Out: the ARP answer and three log frames (two lines).
        self.assertEqual(list(counters), [3, 4, 0, 0, 2])

    # ---- a module that stops taking packets (M93)
    LOG_SEND_MS, MISSES_MOST = 200, 5                       # As kernel/wifiscan.c.

    def test_a_module_that_stops_taking_packets(self):
        module = self.online()
        module.deaf_data = True                             # Seen on the console: the key at the front, copying.
        start = self.sim.time
        for index in range(8):
            self.lib.xo_netlog_line(b"LIGNE %d" % index)
            self.lib.xo_wifi_log()
        self.assertEqual(self.lib.xo_wifi_online(), 0)
        # Five sends of a fifth of a second at most, then nothing: until M92, a second a send, for ever.
        self.assertLessEqual(self.sim.time - start, self.MISSES_MOST * (self.LOG_SEND_MS + 3))
        self.assertIn("WIFI : LIAISON PERDUE (ENVOIS SANS REPONSE)", self.log())
        later = self.sim.time
        self.lib.xo_netlog_line(b"APRES")
        self.lib.xo_wifi_log()
        self.assertEqual(self.sim.time, later)              # Nothing tried any more.

    def test_a_few_misses_do_not_cut_the_link(self):
        module = self.online()
        for deaf, lines in ((True, self.MISSES_MOST - 1), (False, 1), (True, self.MISSES_MOST - 1)):
            module.deaf_data = deaf
            for index in range(lines):
                self.lib.xo_netlog_line(b"LIGNE %d" % index)
                self.lib.xo_wifi_log()
                self.log()
        self.assertEqual(self.lib.xo_wifi_online(), 1)      # A send that goes through starts the count again.
        module.deaf_data = False
        self.ping(module, 1)
        self.serve(20)
        self.assertEqual(len(module.ping_replies), 1)

    def test_disconnecting(self):
        module = self.online()
        self.lib.xo_wifi_disconnect()
        self.assertEqual((self.lib.xo_wifi_online(), module.left), (0, [(HOME[0]["bssid"], 3)]))
        self.assertEqual(self.log(), ["WIFI : DECONNECTE"])
        self.ping(module, 1)
        self.assertEqual(self.serve(20), [])
        self.assertEqual(module.ping_replies, [])                   # Off the network: no answer.
        frames = len(module.frames)
        self.lib.xo_netlog_line(b"RIEN")
        self.lib.xo_wifi_log()
        self.lib.xo_wifi_disconnect()                               # Twice is harmless.
        self.assertEqual((len(module.frames), len(module.left)), (frames, 1))
        self.key_still_works()

    def test_searching_or_connecting_again_drops_the_link_first(self):
        module = self.online()
        self.assertEqual(self.lib.xo_wifi_scan_page(), 0)
        self.assertEqual((self.lib.xo_wifi_online(), len(module.left)), (0, 1))
        out = self.connect()
        self.assertEqual((out.outcome, out.kept, self.lib.xo_wifi_online()), (OK, 1, 1))
        out = self.connect()                                        # Again while connected.
        self.assertEqual((out.outcome, out.kept, len(module.left)), (OK, 1, 2))
        self.assertEqual(self.lib.xo_wifi_report(1), 0)             # The module test needs it down too.
        self.assertEqual((self.lib.xo_wifi_online(), len(module.left)), (0, 3))

    def test_link_cut_by_the_access_point(self):
        for event in (3, 8, 9):
            with self.subTest(event=event):
                module = self.online()
                module.pending.append(struct.pack("<IIH", 0xbeefface, event, 3))
                self.serve(30)
                self.assertEqual(self.lib.xo_wifi_online(), 1)      # Serving alone does not look.
                self.lib.xo_wifi_watch()                            # The once-a-second check does.
                self.assertEqual(self.lib.xo_wifi_online(), 0)
                self.assertEqual(self.log(), ["WIFI : LIAISON PERDUE (LA BOX A COUPE)"])
                self.assertEqual(module.left, [])                   # Nothing to tell: it already knows.
                self.hub.unplug(2)
        module = self.online()
        module.pending.append(struct.pack("<II", 0xbeefface, 0x2b))            # Another event: nothing happens.
        self.lib.xo_wifi_watch()
        before = self.sim.time
        self.lib.xo_wifi_watch()                                    # Nothing waiting: a few milliseconds.
        self.assertLess(self.sim.time - before, 6)
        self.assertEqual(self.lib.xo_wifi_online(), 1)

    def test_module_unplugged_while_connected(self):
        module = self.online()
        self.hub.unplug(2)
        self.lib.xo_usb_poll()
        self.serve(10)
        self.assertEqual(self.lib.xo_wifi_online(), 0)
        self.assertEqual(self.hub.bad_dma, [])
        self.key_still_works()

    def test_only_a_private_address_is_accepted(self):
        for address, accepted in ((bytes([10, 0, 0, 7]), True), (bytes([172, 20, 1, 9]), True),
                                  (bytes([8, 8, 8, 8]), False), (bytes([193, 168, 1, 37]), False),
                                  (bytes(4), False)):
            with self.subTest(address=address):
                module = self.listed()
                module.dhcp, module.pings = dict(self.LAN, address=address), 2
                out = self.connect()
                self.assertEqual(out.outcome, OK)
                self.assertEqual((out.dhcp == 2, out.address != 0, out.kept, self.lib.xo_wifi_online()),
                                 (accepted, accepted, accepted, accepted))
                self.lib.xo_wifi_disconnect()
                if not accepted:
                    self.assertEqual(len(module.left), 1)           # No address: it left by itself.
                    self.assertTrue(all(seen[0] == 1 for seen in module.dhcp_seen))    # It never asked for it.
                self.hub.unplug(2)

    def test_refused_and_silent_servers(self):
        module = self.listed()
        module.dhcp = dict(self.LAN, verdict=6)                     # Offers, then says no.
        out = self.connect()
        self.assertEqual((out.outcome, out.dhcp, out.address, out.kept), (OK, 0, 0, 0))
        self.assertEqual([seen[0] for seen in module.dhcp_seen], [1, 3, 1, 3])     # Twice over, then it gives up.
        self.assertEqual(len(module.left), 1)
        self.hub.unplug(2)
        module = self.listed()
        module.dhcp, module.dhcp_answers = dict(self.LAN), False
        before = self.sim.time
        out = self.connect()
        self.assertEqual((out.outcome, out.dhcp), (OK, 0))
        self.assertEqual([seen[0] for seen in module.dhcp_seen], [1, 1, 1, 1])
        self.assertLess(self.sim.time - before, 12000)
        self.assertEqual((self.lib.xo_wifi_online(), len(module.left)), (0, 1))

    def test_pings_for_someone_else_are_not_answered(self):
        module = self.online()
        echo = struct.pack(">BBHHH", 8, 0, 0, 9, 1) + bytes(24)
        echo = echo[:2] + struct.pack(">H", module.checksum(echo)) + echo[4:]
        module.data_pending.append(module.delivered(
            module.HOST_MAC, module.ipv4(1, module.HOST_IP, bytes([192, 168, 1, 99]), echo), 0x0800))
        self.serve(20)
        self.assertEqual(module.ping_replies, [])

    def test_page_and_log_with_an_address(self):
        module = self.listed()
        module.dhcp = dict(self.LAN)
        self.assertEqual(self.lib.xo_wifi_connect_page(0, PHRASE, len(PHRASE)), OK)
        self.assertEqual(self.lines()[4:], ["CLES INSTALLEES DANS LE MODULE : LIAISON CHIFFREE ETABLIE.",
                                            "ADRESSE DONNEE PAR LA BOX : 192.168.1.37",
                                            "XENONOS RESTE CONNECTE AU RESEAU.",
                                            'POUR DECONNECTER : MENU "RESEAUX WIFI", OU ETEINDRE.',
                                            "Y : RETENIR CE RESEAU POUR LES PROCHAINS DEMARRAGES",
                                            "LE MOT DE PASSE EST EFFACE.", "B : RETOUR AU MENU"])
        self.assertTrue(all(len(line) <= 64 for line in self.lines()))
        self.assertEqual(self.log()[-2:], ["WIFI : ADRESSE 192.168.1.37, BAIL 86400 S, LIAISON GARDEE",
                                           "WIFI : CONNEXION, ISSUE 0, CODE 00000000"])
        self.assertEqual((self.lib.xo_wifi_online(), module.left), (1, []))

    # ---- secrets
    def test_no_secret_in_the_result_the_log_or_the_screen(self):
        module = self.listed()
        self.lib.xo_console_tap(self.lib.xo_netlog_char)            # As in the running kernel.
        try:
            self.assertEqual(self.lib.xo_wifi_connect_page(0, PHRASE, len(PHRASE)), OK)
        finally:
            self.lib.xo_console_tap(None)
        point = module.ap
        log, screen = self.log(), self.lines()
        # Present or not depending on whether other tests brought helper threads up.
        log = [line for line in log if not line.startswith("WIFI : CLE CALCULEE PAR LE FIL ")]
        self.assertEqual(log, ["WIFI : ASSOCIATION, RESULTAT 0000, CAPACITES 0011, IDENTIFIANT 5",
                               "WIFI : POIGNEE DE MAIN, RECUS 1 ET 1, ENVOYES 1 ET 1",
                               "WIFI : CLES 2, RESULTATS 0000 0000, TRAMES ENSUITE 3",
                               "WIFI : PAS D'ADRESSE, DHCP 0",
                               "WIFI : CONNEXION, ISSUE 0, CODE 00000000",
                               "WIFI : DECONNEXION, RESULTAT 0000"])
        self.assertEqual(screen, ["CONNEXION AU RESEAU WIFI", "Maison-Test", "ASSOCIATION ACCEPTEE PAR LA BOX.",
                                  "MOT DE PASSE ACCEPTE : POIGNEE DE MAIN TERMINEE.",
                                  "CLES INSTALLEES DANS LE MODULE : LIAISON CHIFFREE ETABLIE.",
                                  "LA BOX N'A PAS DONNE D'ADRESSE.", "DECONNEXION FAITE.",
                                  "LA LIAISON N'A PAS ETE GARDEE.",
                                  "LE MOT DE PASSE ET LES CLES SONT EFFACES.", "B : RETOUR AU MENU"])
        self.assertTrue(all(len(line) <= 64 for line in screen))
        text = "".join(log + screen).replace(" ", "")
        secrets = [PHRASE, point.pmk, point.ptk[:16], point.ptk[16:32], point.ptk[32:], point.group_key,
                   WifiModule.MAC, HOME[0]["bssid"]]
        for secret in secrets:
            self.assertNotIn(secret.hex().upper(), text)
        self.assertNotIn(PHRASE.decode().upper().replace(" ", ""), text)
        out = self.connect()
        raw = bytes(out)
        for secret in secrets:
            self.assertNotIn(secret[:8], raw)

    def test_pages_for_failures(self):
        module = self.listed()
        self.assertEqual(self.lib.xo_wifi_connect_page(0, b"mauvaise phrase", 15), NO_THIRD)
        self.assertEqual(self.lines()[2:6], ["ASSOCIATION ACCEPTEE PAR LA BOX.",
                                             "LA BOX N'A PAS ACCEPTE NOTRE PREUVE :",
                                             "LE MOT DE PASSE EST PROBABLEMENT FAUX.", "DECONNEXION FAITE."])
        self.assertEqual(self.log()[-4:], ["WIFI : POIGNEE DE MAIN, RECUS 3 ET 0, ENVOYES 3 ET 0",
                                           "WIFI : CLES 0, RESULTATS 0000 0000, TRAMES ENSUITE 0",
                                           "WIFI : CONNEXION, ISSUE 4, CODE 00000000",
                                           "WIFI : DECONNEXION, RESULTAT 0000"])
        self.assertEqual(self.lib.xo_wifi_connect_page(1, PHRASE, len(PHRASE)), UNFIT)
        self.assertEqual(self.lines()[1:4], ["groupe ancien",
                                             "CONNEXION IMPOSSIBLE A CE RESEAU : IL FAUT UN NOM VISIBLE, UNE",
                                             "SECURITE WPA2 (AES) ET UN MOT DE PASSE DE 8 A 63 CARACTERES."])
        module.join_status = 17
        self.assertEqual(self.lib.xo_wifi_connect_page(0, PHRASE, len(PHRASE)), ASSOCIATION)
        self.assertEqual(self.lines()[2], "ASSOCIATION REFUSEE PAR LA BOX, CODE 00000011")
        module.join_status = 0
        module.key_results = {5: 2}
        self.assertEqual(self.lib.xo_wifi_connect_page(0, PHRASE, len(PHRASE)), KEYS)
        self.assertEqual(self.lines()[3:6], ["MOT DE PASSE ACCEPTE : POIGNEE DE MAIN TERMINEE.",
                                             "LE MODULE A REFUSE LES CLES.", "DECONNEXION FAITE."])
        self.assertTrue(all(len(line) <= 64 for line in self.lines()))

    # ---- from the menu, with the keyboard
    def press(self, buttons=0):
        state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
        action = self.lib.xo_menu_input(ctypes.byref(state))
        released = PadState(1, 0, 0, 0, 0, 0, 0, 0)
        self.assertEqual(self.lib.xo_menu_input(ctypes.byref(released)), 0)
        return action

    def to_the_list(self):
        s, c = snapshot(1280, 720, 1280), Config()
        self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c))
        info = MenuInfo(0, 0x1000, 0, c)
        self.lib.xo_menu_start(ctypes.byref(info))
        menu_goto(self.press, lambda: [x for x in screen_text(self.lib)[:-1] if x], "RESEAUX WIFI", PAD_DOWN, 0x0200)
        self.press(PAD_A)
        self.assertEqual(self.press(PAD_A), 7)
        self.assertEqual(self.lib.xo_wifi_scan_page(), 0)

    def test_list_keyboard_connection(self):
        module = self.start(HOME, "rom")
        module.passphrase, module.wrap = b"aaaaaaaab", self.wrap
        self.to_the_list()
        self.assertIn("CROIX : CHOISIR   A : SE CONNECTER   X : ESSAI SANS MOT DE PASSE", self.lines())
        self.assertEqual(self.press(PAD_A), 0)                      # Opens the keyboard, starts nothing yet.
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_private()), (MENU_WIFI_PASSWORD, 1))
        self.assertEqual(self.lines()[0], "MOT DE PASSE DU RESEAU CHOISI")
        self.assertEqual(module.joins, [])
        for _ in range(7):
            self.press(PAD_A)
        self.assertEqual(self.press(PAD_START), 0)                  # Seven characters: not enough.
        self.assertEqual(self.lib.xo_menu_screen(), MENU_WIFI_PASSWORD)
        self.press(PAD_A)
        self.press(PAD_RIGHT)
        self.press(PAD_A)
        self.assertEqual(self.press(PAD_START), ACTION_WIFI_CONNECT)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_private()), (MENU_WIFI_RESULT, 1))
        # What the kernel does for that action: take the text, erase the keyboard, connect.
        text = ctypes.create_string_buffer(63)
        length = self.lib.xo_keyboard_text(text, 63)
        self.lib.xo_keyboard_close()
        self.assertEqual(text.raw[:length], b"aaaaaaaab")
        self.assertEqual(self.lib.xo_wifi_connect_page(self.lib.xo_menu_list_row(), text.raw[:length], length), OK)
        self.assertTrue(module.ap.accepted_fourth)
        self.assertEqual(self.lib.xo_keyboard_length(), 0)
        self.assertEqual(self.press(PAD_B), 0)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_wifi_listed()), (MENU_MAIN, 0))

    def test_cancelling_the_keyboard_returns_to_the_list(self):
        module = self.start(HOME, "firmware")
        self.to_the_list()
        self.press(PAD_DOWN)
        self.press(PAD_A)
        for _ in range(9):
            self.press(PAD_A)
        self.assertEqual(self.press(PAD_B), 0)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_list_row()), (MENU_WIFI_LIST, 1))
        self.assertEqual(self.lib.xo_keyboard_length(), 0)          # What was typed is gone.
        self.assertTrue([l for l in self.lines() if l.startswith(">")][0].startswith("> groupe ancien"))
        self.assertEqual(module.joins, [])
        self.press(PAD_UP)
        self.assertEqual(self.press(PAD_X), ACTION_WIFI_JOIN)       # The test without passphrase is still there.
        self.assertEqual(self.lib.xo_menu_screen(), MENU_WIFI_RESULT)


    # ---- the lease kept up (M101)
    def dhcp_state(self):
        return Client.from_address(self.lib.xo_wifi_dhcp())

    def lease_turns(self, now, turns=20):
        """Turns of the main loop at one moment of its clock: the lease's step, then the link's frames."""
        for _ in range(turns):
            self.lib.xo_wifi_lease(now)
            command = NetCommand()
            self.lib.xo_wifi_service(ctypes.byref(command))
            self.sim.delay(1)

    def test_the_lease_is_asked_again_half_way(self):
        module = self.online()
        c = self.dhcp_state()
        self.assertEqual((c.state, c.address, c.noted, c.seconds), (BOUND, 0xc0a80125, 0, 86400))
        self.lease_turns(5000, 5)                                   # Its time starts at the next turn.
        self.assertEqual((c.bound_at, c.noted, len(module.dhcp_seen)), (5000, 1, 2))
        self.lease_turns(5000 + 43199999, 5)
        self.assertEqual(len(module.dhcp_seen), 2)                  # Not yet.
        self.lease_turns(5000 + 43200000, 20)
        self.assertEqual(module.dhcp_seen[2:], [(3, self.LAN["address"], 342, b"\xff" * 6, b"\x80\x00")])
        kind, _, ciaddr, flags, options = asked(module.dhcp_frames[2])
        self.assertEqual((kind, ciaddr, flags, options[50]), (3, bytes(4), b"\x80\x00", self.LAN["address"]))
        self.assertNotIn(54, options)                               # Asked again, as after a restart.
        self.assertEqual((c.state, c.address, c.bound_at), (BOUND, 0xc0a80125, 5000 + 43200000))
        self.assertEqual(self.lib.xo_wifi_online(), 1)
        self.assertFalse([line for line in self.log() if "ADRESSE" in line])     # The same address: nothing to say.
        self.ping(module, 4)                                        # Still answered.
        self.lease_turns(5000 + 43200001, 15)
        self.assertEqual(len(module.ping_replies), 1)

    def test_a_lease_run_out_then_found_again(self):
        module = self.online()
        self.lease_turns(0, 3)
        module.dhcp_answers = False                                 # The router stops answering.
        self.lease_turns(43200000, 3)
        self.lease_turns(43210000, 3)
        self.assertEqual([seen[0] for seen in module.dhcp_seen], [1, 3, 3, 3])
        self.lease_turns(86400000, 3)                               # Run out: given up, asked afresh.
        c = self.dhcp_state()
        self.assertEqual((c.state, c.address), (SELECTING, 0))
        self.assertEqual([seen[0] for seen in module.dhcp_seen], [1, 3, 3, 3, 1])
        self.assertIn("WIFI : ADRESSE PERDUE, DEMANDEE A NOUVEAU", self.log())
        sent = len(module.frames)
        self.lib.xo_netlog_line(b"BONJOUR")
        self.lib.xo_wifi_log()                                      # No address: the lines wait.
        self.assertEqual(len(module.frames), sent)
        self.ping(module, 1)                                        # Nor is anyone answered.
        module.dhcp_answers = True
        self.lease_turns(86402000, 40)
        self.assertEqual([seen[0] for seen in module.dhcp_seen][5:], [1, 3])
        self.assertEqual((c.state, c.address, c.bound_at), (BOUND, 0xc0a80125, 86402000))
        self.assertEqual(module.ping_replies, [])
        lines = self.log()
        self.assertIn("WIFI : ADRESSE DONNEE A NOUVEAU PAR LA BOX", lines)
        self.assertIn("BONJOUR", lines[0])                          # The line that waited.
        self.ping(module, 2)
        self.lease_turns(86403000, 15)
        self.assertEqual(len(module.ping_replies), 1)
        self.assertEqual((self.lib.xo_wifi_online(), module.left), (1, []))

    def test_a_router_gone_silent_ends_the_link(self):
        module = self.online()
        self.lease_turns(0, 3)
        module.dhcp_answers = False
        for now in (43200000, 86400000, 86402000, 86404000, 86406000):
            self.lease_turns(now, 3)
        self.assertEqual([seen[0] for seen in module.dhcp_seen], [1, 3, 3, 1, 1, 1, 1])
        self.assertEqual((self.lib.xo_wifi_online(), module.left), (1, []))
        self.lease_turns(86408000, 3)                               # Four DISCOVERs unanswered: it leaves.
        self.assertEqual((self.lib.xo_wifi_online(), len(module.left)), (0, 1))
        self.assertEqual((self.dhcp_state().state, self.dhcp_state().address), (IDLE, 0))
        lines = self.log()
        self.assertIn("WIFI : LA BOX NE DONNE PLUS D'ADRESSE", lines)
        self.assertEqual(lines.count("WIFI : LA BOX NE DONNE PLUS D'ADRESSE"), 1)
        self.lease_turns(90000000, 3)                               # Gone: nothing more.
        self.assertEqual(len(module.dhcp_seen), 7)

    def test_y_asks_the_lease_again_now(self):
        module = self.online()
        self.lease_turns(1000, 3)
        self.lib.xo_wifi_renew()
        self.lease_turns(2000, 20)
        self.assertEqual([seen[0] for seen in module.dhcp_seen], [1, 3, 3])
        self.assertNotIn(54, asked(module.dhcp_frames[2])[4])
        c = self.dhcp_state()
        self.assertEqual((c.state, c.bound_at), (BOUND, 2000))
        # Refused four times in a row: the address given up, then the link.
        module.dhcp["verdict"] = 6
        self.lib.xo_wifi_renew()
        self.lease_turns(3000, 20)
        self.assertEqual((c.state, c.address, c.refused), (SELECTING, 0, 1))
        self.assertEqual(self.lib.xo_wifi_online(), 1)
        for now in (5000, 7000, 9000):
            self.lease_turns(now, 20)
        self.assertEqual([seen[0] for seen in module.dhcp_seen], [1, 3, 3, 3, 1, 3, 1, 3, 1, 3])
        self.assertEqual((self.lib.xo_wifi_online(), len(module.left)), (0, 1))
        self.lib.xo_wifi_renew()                                    # No link: Y does nothing.
        self.assertEqual(self.dhcp_state().state, IDLE)

    # ---- the group key renewed (M102)
    def rekey(self, module, key, index, turns=20, **options):
        module.data_pending.append(module.delivered(module.ap.address, module.ap.group_first(key, index, **options)))
        self.serve(turns)

    def test_the_group_key_renewed(self):
        module = self.online()
        keys = len(module.keys)
        at_connection = module.keys[keys - 1]                       # The group's, as installed when connecting.
        self.assertEqual(self.lib.xo_wifi_group_renewals(), 0)
        self.rekey(module, NEW_KEY, 2)
        self.assertEqual(module.ap.group_seconds, [True])           # Acknowledged, as the access point expects.
        (installed,) = module.keys[keys:]
        self.assertEqual((installed[:5], installed[5], installed[6]), (at_connection[:5], NEW_KEY, at_connection[6]))
        self.assertEqual(self.lib.xo_wifi_group_renewals(), 1)
        self.assertIn("WIFI : CLE DE GROUPE RENOUVELEE (1)", self.log())
        self.rekey(module, OTHER_KEY, 1)
        self.assertEqual((module.ap.group_seconds, module.keys[-1][5]), ([True, True], OTHER_KEY))
        self.assertEqual(self.lib.xo_wifi_group_renewals(), 2)
        self.assertIn("WIFI : CLE DE GROUPE RENOUVELEE (2)", self.log())
        self.ping(module, 1)                                        # The link still answers.
        self.serve(15)
        self.assertEqual(len(module.ping_replies), 1)
        self.assertEqual((self.lib.xo_wifi_online(), module.left, self.hub.bad_dma), (1, [], []))
        self.lib.xo_wifi_disconnect()                               # A new link counts from nothing.
        self.assertEqual(self.lib.xo_wifi_online(), 0)

    def test_group_messages_that_are_refused(self):
        module = self.online()
        ap, keys = module.ap, len(module.keys)
        good = ap.group_first(NEW_KEY, 2)
        forged = good[:81] + bytes([good[81] ^ 1]) + good[82:]
        for frame in (forged, forged, ap.group_first(NEW_KEY, 2, key_data=ap.rsn), ap.first()):
            module.data_pending.append(module.delivered(ap.address, frame))
        self.serve(40)
        # Nothing installed, nothing answered.
        self.assertEqual((len(module.keys), ap.group_seconds, self.lib.xo_wifi_group_renewals()), (keys, [], 0))
        lines = self.log()
        for line in ("WIFI : MESSAGE DE CLE MAL SIGNE, IGNORE", "WIFI : MESSAGE DE CLE INUTILISABLE, IGNORE",
                     "WIFI : LA BOX REDEMANDE LA CLE DE LIAISON (NON GERE)"):
            self.assertEqual(lines.count(line), 1, line)            # Once per link, however many.
        self.assertFalse([line for line in lines if "RENOUVELEE" in line])
        self.rekey(module, NEW_KEY, 2)                              # The next one is taken.
        self.assertEqual((ap.group_seconds, self.lib.xo_wifi_group_renewals()), ([True], 1))
        self.assertEqual(self.lib.xo_wifi_online(), 1)

    def test_the_module_refusing_the_group_key(self):
        module = self.online()
        module.key_results = {5: 3}
        self.rekey(module, NEW_KEY, 2)
        self.assertEqual((module.ap.group_seconds, self.lib.xo_wifi_group_renewals()), ([], 0))     # Not acknowledged.
        self.assertIn("WIFI : NOUVELLE CLE DE GROUPE REFUSEE PAR LE MODULE, CODE 0003", self.log())
        module.key_results = {}
        self.rekey(module, NEW_KEY, 2)                              # The box tries again, with a new counter.
        self.assertEqual((module.ap.group_seconds, self.lib.xo_wifi_group_renewals()), ([True], 1))

    def test_frames_handed_to_the_way_out_and_one_sent(self):
        # M103: once served, each frame also goes to the hook; xo_wifi_send sends one with the link's address.
        seen = []
        hook = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_uint32)(
            lambda data, length: seen.append(ctypes.string_at(data, length)))
        module = self.online()
        try:
            self.lib.xo_wifi_on_frame(ctypes.cast(hook, ctypes.c_void_p))
            self.ping(module, 3)
            self.serve(15)
            self.assertEqual(len(module.ping_replies), 1)           # Served as before...
            pings = [f for f in seen if f[12:14] == b"\x08\x00" and f[23] == 1]
            self.assertEqual(len(pings), 1)                         # ...and handed on, as Ethernet II.
            self.assertEqual((pings[0][:6], pings[0][30:34]), (WifiModule.MAC, self.LAN["address"]))
            self.assertEqual(ctypes.string_at(self.lib.xo_wifi_mac(), 6), WifiModule.MAC)
            arp = (b"\xff" * 6 + WifiModule.MAC + b"\x08\x06"
                   + struct.pack(">HHBBH6s4s6s4s", 1, 0x0800, 6, 4, 1, WifiModule.MAC, self.LAN["address"], bytes(6),
                                 self.LAN["router"]))
            replies = len(module.arp_replies)
            self.assertEqual(self.lib.xo_wifi_send(arp, len(arp)), 0)
            self.assertEqual(len(module.arp_replies), replies + 1)  # The network saw it go.
            self.assertEqual(module.arp_replies[-1], arp)
            self.lib.xo_wifi_disconnect()
            self.assertNotEqual(self.lib.xo_wifi_send(arp, len(arp)), 0)    # No link: nothing sent.
        finally:
            self.lib.xo_wifi_on_frame(None)

    def test_no_group_key_without_the_link(self):
        module = self.online()
        ap = module.ap
        message = ap.group_first(NEW_KEY, 2)
        self.lib.xo_wifi_disconnect()
        keys = len(module.keys)
        module.data_pending.append(module.delivered(ap.address, message))
        self.serve(10)
        self.assertEqual((len(module.keys), ap.group_seconds), (keys, []))

if __name__ == "__main__":
    unittest.main()

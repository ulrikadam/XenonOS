"""Execute the real association test on Windows x64 against a simulated
module and access point. What the simulated firmware answers to the
association and deauthentication commands, and what it delivers on its data
pipe, is NOT observed: it follows the structures of the Linux mwifiex driver.
"""
import ctypes
import os
import struct
import unittest
import test_wifiscan as base
from native_video import menu_goto, screen_text  # M124: the main menu in sections.
from native_video import MenuInfo, PadState, WifiJoin, Config, snapshot
from usb_sim import WifiModule

ap = base.ap
OK, UNFIT, SEND, SILENT, RECEIVE, MALFORMED, REFUSED, NO_FRAME = range(8)
PAD_UP, PAD_DOWN, PAD_A, PAD_B, PAD_X = 0x0001, 0x0002, 0x1000, 0x2000, 0x4000
MENU_MAIN, MENU_WIFI_LIST, MENU_WIFI_RESULT = 0, 8, 10
ACTION_WIFI_SCAN, ACTION_WIFI_JOIN = 7, 8
CCMP, TKIP, PSK = bytes.fromhex("000fac04"), bytes.fromhex("000fac02"), bytes.fromhex("000fac02")
HOME = [ap(1, b"Maison-Test", 6, 48), ap(2, b"atelier", 1, 71, "wpa"), ap(3, b"Invites", 11, 60, "open"),
        ap(4, b"Bureau 2", 6, 55, group=TKIP)]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class JoinTests(unittest.TestCase):
    setUpClass = classmethod(lambda cls: setattr(cls, "lib", base.load_renderer()))
    setUp = base.ScanTests.setUp
    start = base.ScanTests.start
    log = base.ScanTests.log
    lines = base.ScanTests.lines
    key_still_works = base.ScanTests.key_still_works

    def tearDown(self):
        self.lib.xo_wifi_forget()

    def listed(self, networks=HOME, mode="firmware"):
        module = self.start(networks, mode)
        self.assertEqual(self.lib.xo_wifi_scan_page(), 0)
        self.log()
        return module

    def join(self, row):
        out = WifiJoin()
        self.assertEqual(self.lib.xo_wifi_join(row, ctypes.byref(out)), out.outcome)
        return out

    # ---- the normal case
    def test_association_first_message_and_leaving(self):
        module = self.listed()
        before = len(module.received)
        out = self.join(0)
        self.assertEqual((out.outcome, out.answered, out.status, out.identifier), (OK, 1, 0, 5))
        self.assertEqual((out.frames, out.ethertype, out.eapol, out.eapol_type), (1, 0x888e, 1, 3))
        self.assertEqual((out.key_info, out.key_data_bytes), (0x008a, 0))
        self.assertEqual(list(out.event[:out.events]), [0x2b])
        self.assertEqual((out.left, out.left_result), (1, 0))
        # Exactly two commands: the association, then the deauthentication.
        association, leaving = module.received[before:]
        self.assertEqual((association[4:6], leaving[4:6]), (b"\x12\x00", b"\x24\x00"))
        (entry,) = module.joins
        self.assertTrue(entry["complete"])
        self.assertEqual((entry["bssid"], entry["capability"], entry["listen"], entry["beacon"], entry["dtim"]),
                         (HOME[0]["bssid"], 0x0011, 10, 100, 0))
        self.assertEqual(entry["tlvs"], [
            (0, b"Maison-Test"),                                    # Network name.
            (3, bytes([6])),                                        # Channel.
            (4, bytes(6)),
            (1, bytes([0x82, 0x84, 0x8b, 0x96])),                   # Rates shared with the access point.
            (0x011f, bytes(2)),                                     # Open system authentication.
            (0x0101, bytes([0, 6, 0, 0, 0, 0, 0])),
            (48, bytes.fromhex("0100") + CCMP + bytes.fromhex("0100") + CCMP + bytes.fromhex("0100") + PSK
             + bytes(2)),                                           # WPA2, CCMP, passphrase.
            (0x0113, bytes(8) + struct.pack("<Q", 12345))])
        self.assertEqual(module.left, [(HOME[0]["bssid"], 3)])
        self.assertEqual(module.frames, [])                         # Nothing was sent on the data pipe.
        self.assertEqual(self.hub.bad_dma, [])
        self.key_still_works()

    def test_offer_repeats_the_access_points_group_cipher(self):
        module = self.listed()
        row = 1                                                     # "Bureau 2": second strongest.
        self.assertEqual(self.join(row).outcome, OK)
        offer = dict(module.joins[0]["tlvs"])[48]
        self.assertEqual(offer, bytes.fromhex("0100") + TKIP + bytes.fromhex("0100") + CCMP
                         + bytes.fromhex("0100") + PSK + bytes(2))
        self.assertEqual(module.joins[0]["bssid"], HOME[3]["bssid"])

    def test_firmware_time_stamp_is_given_back(self):
        module = self.listed([ap(1, b"Maison-Test", 6, 48), ap(2, b"voisin", 6, 40)])
        stamp = bytes(range(0x10, 0x20))                            # Two access points, eight bytes each.
        module.damage = lambda m: m[:-16] + stamp if m[-20:-16] == struct.pack("<HH", 0x0113, 16) else m
        self.assertEqual(self.lib.xo_wifi_scan_page(), 0)
        self.assertEqual(self.join(1).outcome, OK)                  # "Maison-Test" is the weaker one.
        self.assertEqual(dict(module.joins[0]["tlvs"])[0x0113], stamp[:8] + struct.pack("<Q", 12345))

    def test_receive_header_of_other_sizes(self):
        for offset in (19, 24, 40):
            with self.subTest(offset=offset):
                module = self.start(HOME, "firmware")
                module.receive_offset = offset
                self.assertEqual(self.lib.xo_wifi_scan_page(), 0)
                out = self.join(0)
                self.assertEqual((out.outcome, out.eapol, out.key_info, out.frame_bytes), (OK, 1, 0x008a, 121))
                self.hub.unplug(2)

    # ---- networks that are not tried
    def test_unfit_rows_send_nothing(self):
        nets = [ap(1, b"ouvert", 1, 40, "open"), ap(2, b"wep", 1, 41, "wep"), ap(3, b"wpa", 1, 42, "wpa"),
                ap(4, b"", 1, 43), ap(5, b"entreprise", 1, 44, akm=bytes.fromhex("000fac01")),
                ap(6, b"tkip seul", 1, 45, pairwise=TKIP), ap(7, b"sans canal", None, 46, on=1),
                ap(8, b"groupe inconnu", 1, 47, group=bytes.fromhex("000fac05")), ap(9, b"bon", 1, 48)]
        module = self.listed(nets)
        before = len(module.received)
        for row in list(range(8)) + [9, 31, 32, 1000]:
            out = self.join(row)
            self.assertEqual((out.outcome, out.answered, out.left), (UNFIT, 0, 0), row)
        self.assertEqual(len(module.received), before)
        self.assertEqual(self.lib.xo_wifi_join(8, None), UNFIT)
        self.assertEqual(self.join(8).outcome, OK)                  # The last one fits.

    def test_nothing_can_be_joined_once_the_list_is_forgotten(self):
        module = self.listed()
        self.lib.xo_wifi_forget()
        self.assertEqual(self.lib.xo_wifi_listed(), 0)
        self.assertEqual(self.join(0).outcome, UNFIT)
        self.assertEqual(module.joins, [])

    # ---- failures
    def test_refused_association(self):
        module = self.listed()
        module.join_status = 17
        out = self.join(0)
        self.assertEqual((out.outcome, out.answered, out.status, out.frames, out.left), (REFUSED, 1, 17, 0, 0))
        self.assertEqual(module.left, [])                           # Nothing to leave.

    def test_no_first_message(self):
        module = self.listed()
        module.sends_first_message = False
        before = self.sim.time
        out = self.join(0)
        self.assertEqual((out.outcome, out.frames, out.eapol), (NO_FRAME, 0, 0))
        self.assertGreaterEqual(self.sim.time - before, 5000)
        self.assertLess(self.sim.time - before, 5600)
        self.assertEqual(module.left, [(HOME[0]["bssid"], 3)])      # Still leaves properly.

    def test_another_frame_first(self):
        module = self.listed()
        module.sends_first_message = False
        body = WifiModule.MAC + HOME[0]["bssid"] + bytes.fromhex("0800") + bytes(40)       # Ethernet II, not EAPOL.
        header = struct.pack("<BBHHHHBBbbB", 0, 0, len(body), 20, 0, 7, 0, 2, 30, -90, 0)
        original = module.join

        def join(sequence, command):
            answer = original(sequence, command)
            module.data_pending.append(header + bytes(20 - len(header)) + body)
            return answer
        module.join = join
        out = self.join(0)
        self.assertEqual((out.outcome, out.frames, out.ethertype, out.eapol, out.frame_bytes), (OK, 1, 0x0800, 0, 54))

    def test_lying_receive_headers_are_ignored(self):
        for header in (struct.pack("<BBHH", 0, 0, 60000, 20), struct.pack("<BBHH", 0, 0, 100, 4),
                       struct.pack("<BBHH", 0, 0, 300, 20), b"\x00\x00\x10"):
            with self.subTest(header=header):
                module = self.listed()
                module.sends_first_message = False
                original = module.join

                def join(sequence, command):
                    answer = original(sequence, command)
                    module.data_pending.append(header + bytes(90))
                    return answer
                module.join = join
                out = self.join(0)
                self.assertEqual((out.outcome, out.frames), (NO_FRAME, 0))
                self.assertEqual(self.hub.bad_dma, [])
                self.assertEqual(len(module.left), 1)
                self.hub.unplug(2)

    def test_unanswered_commands(self):
        module = self.listed()
        module.mute = {0x0012}
        before = self.sim.time
        out = self.join(0)
        self.assertEqual((out.outcome, out.answered, out.left), (SILENT, 0, 0))
        self.assertGreaterEqual(self.sim.time - before, 10000)
        self.assertEqual(module.left, [])
        module.mute = {0x0024}
        out = self.join(0)
        self.assertEqual((out.outcome, out.left), (OK, 0))          # Associated; the farewell went unanswered.

    def test_module_without_a_data_pipe(self):
        module = WifiModule("firmware")
        module.config = bytes.fromhex("0902270001010480FA" "0904000002FFFFFF05" "07050102400000" "07058102400000")
        module.networks = [dict(n) for n in HOME]
        self.key = base.UsbKey(base.FatImage({"A.TXT": b"x"}))
        self.hub.plug(0, self.key)
        self.hub.plug(2, module)
        self.assertEqual(self.lib.xo_usb_start(), 2)
        self.lib.xo_usb_poll()
        self.assertEqual(self.lib.xo_wifi_scan_page(), 0)           # Commands still work.
        got, out = ctypes.c_uint32(), ctypes.create_string_buffer(64)
        self.assertEqual(self.lib.xo_usb_wifi_data_send(b"abcd", 4, 100), 3)
        self.assertEqual(self.lib.xo_usb_wifi_data_receive(out, 64, ctypes.byref(got), 100), 3)
        join = self.join(0)
        self.assertEqual((join.outcome, join.code, join.left), (RECEIVE, 3, 1))
        self.assertEqual(self.hub.bad_dma, [])

    # ---- data pipe transport
    def test_data_pipe_carries_whole_frames_both_ways(self):
        module = self.listed()
        for size in (1, 63, 64, 65, 200, 1600):
            sent = bytes(i * 5 % 253 for i in range(size))
            self.assertEqual(self.lib.xo_usb_wifi_data_send(sent, size, 100), 0)
            self.assertEqual(module.frames[-1], sent)
        self.assertEqual(self.lib.xo_usb_wifi_data_send(bytes(1601), 1601, 100), 3)
        self.assertEqual(self.lib.xo_usb_wifi_data_send(None, 4, 100), 3)
        self.assertEqual(module.received[-1][4:6], b"\x06\x00")     # Nothing leaked onto the command pipe.
        module.data_pending.append(bytes(range(100)))
        got, out = ctypes.c_uint32(), ctypes.create_string_buffer(64)
        self.assertEqual(self.lib.xo_usb_wifi_data_receive(out, 64, ctypes.byref(got), 100), 0)
        self.assertEqual((got.value, out.raw), (64, bytes(range(64))))
        self.assertEqual(self.lib.xo_usb_wifi_data_receive(out, 64, ctypes.byref(got), 100), 0)
        self.assertEqual((got.value, out.raw[:36]), (36, bytes(range(64, 100))))
        self.assertEqual(self.lib.xo_usb_wifi_data_receive(out, 64, ctypes.byref(got), 30), 1)
        self.assertEqual(self.hub.bad_dma, [])
        self.key_still_works()

    # ---- pages, log, menu
    def test_cursor_on_the_list(self):
        self.listed()
        self.assertEqual(self.lib.xo_wifi_listed(), 4)
        self.assertTrue(self.lines()[2].startswith("> Maison-Test"))
        self.lib.xo_wifi_list_draw(2)
        marked = [line for line in self.lines() if line.startswith(">")]
        self.assertEqual(len(marked), 1)
        self.assertTrue(marked[0].startswith("> Invites"))
        self.assertEqual(self.lines()[0], "RESEAUX WIFI")
        self.assertIn("CROIX : CHOISIR   A : SE CONNECTER   X : ESSAI SANS MOT DE PASSE", self.lines())

    def test_result_page_and_masked_log(self):
        self.listed()
        self.assertEqual(self.lib.xo_wifi_join_page(0), OK)
        self.assertEqual(self.lines(), ["ESSAI D'ASSOCIATION", "Maison-Test", "ASSOCIATION ACCEPTEE PAR LA BOX.",
                                        "PREMIER MESSAGE DE SECURITE RECU.", "DECONNEXION FAITE.",
                                        "ESSAI SANS MOT DE PASSE : IL S'ARRETE AVANT LA CONNEXION.",
                                        "B : RETOUR AU MENU"])
        log = self.log()
        self.assertEqual(log, ["WIFI : ASSOCIATION, RESULTAT 0000, CAPACITES 0011, IDENTIFIANT 5",
                               "WIFI : EVENEMENTS 002B",
                               "WIFI : TRAME DE 121 OCTETS, TYPE 888E, EAPOL 3, INFO 008A, DONNEES 0",
                               "WIFI : DECONNEXION, RESULTAT 0000"])
        text = "".join(log).replace(" ", "")
        self.assertNotIn("MAISON", text)
        for secret in [WifiModule.MAC] + [net["bssid"] for net in HOME]:
            self.assertNotIn(secret.hex().upper(), text)

    def test_result_pages_for_failures(self):
        module = self.listed()
        module.join_status = 17
        self.assertEqual(self.lib.xo_wifi_join_page(0), REFUSED)
        self.assertEqual(self.lines()[2], "ASSOCIATION REFUSEE, CODE 00000011")
        self.assertEqual(self.log(), ["WIFI : ASSOCIATION, RESULTAT 0011, CAPACITES 0011, IDENTIFIANT 5"])
        self.assertEqual(self.lib.xo_wifi_join_page(2), UNFIT)       # The open network.
        self.assertEqual(self.lines()[1:4], ["Invites", "CE RESEAU NE PEUT PAS ETRE ESSAYE : IL FAUT UN NOM VISIBLE",
                                             "ET UNE SECURITE WPA2 A MOT DE PASSE."])
        module.join_status = 0
        module.sends_first_message = False
        self.log()
        self.assertEqual(self.lib.xo_wifi_join_page(0), NO_FRAME)
        self.assertEqual(self.lines()[2:5], ["ASSOCIATION ACCEPTEE PAR LA BOX.", "AUCUN MESSAGE DE SECURITE RECU.",
                                             "DECONNEXION FAITE."])
        self.assertEqual(self.log()[2], "WIFI : AUCUNE TRAME RECUE, CODE 00000000")
        module.mute = {0x0012}
        self.assertEqual(self.lib.xo_wifi_join_page(0), SILENT)
        self.assertEqual(self.lines()[2], "LE MODULE N'A PAS REPONDU A LA DEMANDE (ECHEC 3).")
        self.assertEqual(self.log(), ["WIFI : ASSOCIATION, ECHEC 3, CODE 00000000"])

    def test_addresses_stay_inside(self):
        self.listed()
        out = self.join(0)
        raw = bytes(out)
        for secret in [WifiModule.MAC] + [net["bssid"] for net in HOME]:
            self.assertNotIn(secret, raw)

    def press(self, buttons=0):
        state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
        action = self.lib.xo_menu_input(ctypes.byref(state))
        released = PadState(1, 0, 0, 0, 0, 0, 0, 0)
        self.assertEqual(self.lib.xo_menu_input(ctypes.byref(released)), 0)
        return action

    def test_from_the_menu(self):
        module = self.start(HOME, "rom")
        s, c = snapshot(1280, 720, 1280), Config()
        self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c))
        info = MenuInfo(0, 0x1000, 0, c)
        self.lib.xo_menu_start(ctypes.byref(info))
        menu_goto(self.press, self.lines, "RESEAUX WIFI", PAD_DOWN, 0x0200)
        self.assertIn("> RESEAUX WIFI", self.lines())
        self.press(PAD_A)
        self.assertEqual(self.press(PAD_A), ACTION_WIFI_SCAN)
        self.assertEqual(self.lib.xo_wifi_scan_page(), 0)           # What the kernel does for that action.
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_list_row()), (MENU_WIFI_LIST, 0))
        self.assertEqual(self.press(PAD_UP), 0)                     # Wraps to the last row.
        self.assertEqual(self.lib.xo_menu_list_row(), 3)
        self.assertTrue([l for l in self.lines() if l.startswith(">")][0].startswith("> atelier"))
        self.press(PAD_DOWN)
        self.press(PAD_DOWN)
        self.assertEqual(self.lib.xo_menu_list_row(), 1)
        self.assertEqual(self.press(PAD_X), ACTION_WIFI_JOIN)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_private()), (MENU_WIFI_RESULT, 1))
        self.assertEqual(self.lib.xo_wifi_join_page(self.lib.xo_menu_list_row()), OK)
        self.assertEqual(module.joins[0]["bssid"], HOME[3]["bssid"])    # "Bureau 2", the row pointed at.
        self.assertEqual(self.press(PAD_A), 0)                      # Only B leaves the result.
        self.assertEqual(self.lib.xo_menu_screen(), MENU_WIFI_RESULT)
        self.assertEqual(self.press(PAD_B), 0)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_private()), (MENU_MAIN, 0))
        self.assertEqual(self.lib.xo_wifi_listed(), 0)              # The list is forgotten.
        self.assertEqual(self.join(1).outcome, UNFIT)

    def test_leaving_the_list_forgets_it(self):
        self.start(HOME, "firmware")
        s, c = snapshot(1280, 720, 1280), Config()
        self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c))
        info = MenuInfo(0, 0x1000, 0, c)
        self.lib.xo_menu_start(ctypes.byref(info))
        menu_goto(self.press, self.lines, "RESEAUX WIFI", PAD_DOWN, 0x0200)
        self.press(PAD_A)
        self.press(PAD_A)
        self.lib.xo_wifi_scan_page()
        self.assertEqual(self.lib.xo_wifi_listed(), 4)
        self.press(PAD_B)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_wifi_listed()), (MENU_MAIN, 0))


if __name__ == "__main__":
    unittest.main()

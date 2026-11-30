"""Execute the real menu, pad LED and power-off code on Windows x64.
The pad, the USB controllers and the power controller are simulated.
"""
import ctypes
import os
import unittest
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, MenuInfo,
                          PadState, load_renderer, screen_text, snapshot)
from fat_image import FatImage
from usb_sim import OHCI, SMC, Simulator, UsbKey, plain_device, wifi_module, wired_pad, wireless_receiver

UP, DOWN, START, BACK, A, B, X = 0x0001, 0x0002, 0x0010, 0x0020, 0x1000, 0x2000, 0x4000
MAIN, PAD, INFO, ASK_FAULT, ASK_OFF, FILES, ASK_WIFI, ASK_SCAN, WIFI_LIST = range(9)
NONE, FAULT, POWER_OFF, RUN, SOUND, PICTURE, WIFI, WIFI_SCAN = range(8)
ASK_FORGET, WIFI_FORGET = 12, 11


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class MenuTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        s, c = snapshot(1280, 720, 1280), Config()
        self.assertEqual(self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)), 0)
        self.config = c
        self.buf = (ctypes.c_uint32 * (c.bytes // 4))()
        self.assertEqual(self.lib.xo_console_init(ctypes.byref(c), self.buf, c.bytes, BACKGROUND), 0)
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write),
                      DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        self.lib.xo_console_puts(b"ANCIEN JOURNAL\n" * 30)
        self.info = MenuInfo(0, 0x1000, 0, c)
        self.lib.xo_menu_start(ctypes.byref(self.info))

    def lines(self):
        return [line for line in screen_text(self.lib)[:-1] if line]

    def press(self, buttons=0, ly=0, connected=1):
        """One pad report, then everything released."""
        state = PadState(connected, buttons, 0, 0, 0, ly, 0, 0)
        action = self.lib.xo_menu_input(ctypes.byref(state))
        released = PadState(connected, 0, 0, 0, 0, 0, 0, 0)
        self.assertEqual(self.lib.xo_menu_input(ctypes.byref(released)), NONE)
        return action

    def test_main_menu_replaces_the_log(self):
        self.assertEqual(self.lines(), ["XENONOS M35", "> ESSAI DE LA MANETTE", "  INFORMATIONS",
                                        "  ESSAI DE L'ECRAN D'ERREUR", "  FICHIERS DE LA CLE USB",
                                        "  FICHIERS DU DISQUE",
                                        "  ESSAI DU SON", "  ESSAI DU MODULE WIFI", "  RESEAUX WIFI",
                                        "  ESSAI DU CLAVIER", "  OUBLIER LES RESEAUX WIFI",
                                        "  ESSAI DES COEURS", "  ETEINDRE LA CONSOLE",
                                        "CROIX OU STICK GAUCHE : CHOISIR     A : VALIDER"])
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_selection()), (MAIN, 0))

    def test_cross_and_stick_move_and_wrap(self):
        for buttons, ly, expected in ((DOWN, 0, 1), (DOWN, 0, 2), (0, 0x9000, 3), (DOWN, 0, 4),
                                      (DOWN, 0, 5), (DOWN, 0, 6), (DOWN, 0, 7), (DOWN, 0, 8), (DOWN, 0, 9),
                                      (DOWN, 0, 10), (DOWN, 0, 11), (DOWN, 0, 0), (UP, 0, 11), (UP, 0, 10), (UP, 0, 9), (UP, 0, 8), (UP, 0, 7), (UP, 0, 6), (UP, 0, 5),
                                      (UP, 0, 4),
                                      (0, 0x7000, 3), (UP, 0, 2),
                                      (0, 0x3fff, 2), (0, 0xc001, 2)):
            self.assertEqual(self.press(buttons, ly), NONE)
            self.assertEqual(self.lib.xo_menu_selection(), expected)
        self.assertEqual(self.lines()[3], "> ESSAI DE L'ECRAN D'ERREUR")
        self.assertEqual(len([l for l in self.lines() if l.startswith(">")]), 1)

    def test_held_button_acts_once(self):
        state = PadState(1, DOWN, 0, 0, 0, 0, 0, 0)
        for _ in range(5):
            self.lib.xo_menu_input(ctypes.byref(state))
        self.assertEqual(self.lib.xo_menu_selection(), 1)

    def test_information_screen(self):
        self.lib.xo_usb_start()                     # Fresh controllers: nothing plugged in.
        self.lib.xo_menu_start(ctypes.byref(self.info))
        self.press(DOWN)
        self.assertEqual(self.press(A), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), INFO)
        self.assertEqual(self.lines(), ["XENONOS M35", "BONJOUR ! NOYAU DEMARRE", "TEST MEMOIRE OK",
                                        "VIDEO 1280X720 PAS 1280  TEXTE 64X23", "MSR 00001000  PIR 0",
                                        "APPAREILS USB", "AUCUN APPAREIL IDENTIFIE",
                                        "Y : REPOS DES FILS, OUI OU NON     B : RETOUR AU MENU"])
        self.assertEqual(self.press(0x8000), 13)                    # Y: XO_ACTION_REST, still on the page.
        self.assertEqual(self.lib.xo_menu_screen(), INFO)
        self.assertEqual(self.press(A), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), INFO)
        self.press(B)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_selection()), (MAIN, 1))
        self.assertEqual(self.lines()[2], "> INFORMATIONS")

    def test_information_lists_usb_devices(self):
        hub = self.sim.devices[OHCI[1]]
        hub.plug(1, UsbKey(FatImage({"A.TXT": b"x"})))
        hub.plug(2, wifi_module())
        hub.plug(3, wireless_receiver())
        self.sim.devices[OHCI[0]].plug(0, plain_device())
        self.sim.devices[OHCI[0]].plug(2, wired_pad())
        self.assertEqual(self.lib.xo_usb_start(), 2)
        self.lib.xo_usb_poll()
        self.lib.xo_menu_start(ctypes.byref(self.info))
        self.press(DOWN)
        self.press(A)
        self.assertEqual(self.lines()[5:], ["APPAREILS USB", "USB0 PORT 1 : 0781:5567  NON GERE",
                                            "USB0 PORT 3 : 045E:028E  MANETTE FILAIRE",
                                            "USB1 PORT 2 : 0951:1666  CLE USB",
                                            "USB1 PORT 3 : 045E:0765  MODULE WIFI (NON GERE)",
                                            "USB1 PORT 4 : 045E:0291  RECEPTEUR DES MANETTES",
                                            "Y : REPOS DES FILS, OUI OU NON     B : RETOUR AU MENU"])
        # The raw descriptors of each device are kept exactly as it sent them.
        device, config, size = ctypes.c_void_p(), ctypes.c_void_p(), ctypes.c_uint32()
        self.assertEqual(self.lib.xo_usb_descriptors(1, 2, ctypes.byref(device), ctypes.byref(config),
                                                     ctypes.byref(size)), 1)
        module = hub.device[2]
        self.assertEqual(ctypes.string_at(device.value, 18), module.descriptor)
        self.assertEqual(ctypes.string_at(config.value, size.value), module.config)
        self.assertEqual(self.lib.xo_usb_descriptors(1, 0, ctypes.byref(device), ctypes.byref(config),
                                                     ctypes.byref(size)), 0)       # Empty port.
        self.assertEqual(self.lib.xo_usb_descriptors(1, 9, ctypes.byref(device), ctypes.byref(config),
                                                     ctypes.byref(size)), 0)
        receiver = hub.device[3]                                                   # Longer than what is kept.
        self.assertEqual(self.lib.xo_usb_descriptors(1, 3, ctypes.byref(device), ctypes.byref(config),
                                                     ctypes.byref(size)), 1)
        self.assertEqual(size.value, min(len(receiver.config), 192))
        self.assertEqual(ctypes.string_at(config.value, size.value), receiver.config[:192])
        # The module is identified and then left alone: never configured.
        self.assertEqual(hub.device[2].configured, 0)
        self.assertEqual([r[:2] for r in hub.device[2].requests], [(0x80, 6), (0x00, 5), (0x80, 6),
                                                                   (0x80, 6), (0x80, 6)])
        # Unplugged devices leave the list.
        hub.unplug(2)
        self.sim.devices[OHCI[0]].unplug(0)
        self.lib.xo_usb_poll()
        self.press(B)
        self.press(A)
        listed = [line for line in self.lines() if line.startswith("USB")]
        self.assertEqual(len(listed), 3)
        self.assertFalse(any("WIFI" in line or "NON GERE" in line for line in listed))

    def test_pad_test_screen(self):
        self.assertEqual(self.press(A), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), PAD)
        # Releasing the A that opened the screen prints nothing.
        self.assertEqual(self.lines(), ["ESSAI DE LA MANETTE", "BACK ET START ENSEMBLE : RETOUR AU MENU"])
        self.press(X | UP)
        self.press(B)                                               # B does not leave this screen.
        self.assertEqual(self.lines()[2:], ["MANETTE : HAUT X", "MANETTE : RELACHEE",
                                            "MANETTE : B", "MANETTE : RELACHEE"])
        self.assertEqual(self.lib.xo_menu_screen(), PAD)
        self.press(BACK)
        self.assertEqual(self.lib.xo_menu_screen(), PAD)
        self.press(BACK | START)
        self.assertEqual(self.lib.xo_menu_screen(), MAIN)
        self.assertEqual(len(self.lines()), 14)                     # Test lines are gone.

    def test_fault_needs_confirmation(self):
        self.press(DOWN)
        self.press(DOWN)
        self.assertEqual(self.press(A), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), ASK_FAULT)
        self.assertIn("A : CONTINUER     B : ANNULER", self.lines())
        self.assertEqual(self.press(B), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), MAIN)
        self.press(A)
        self.assertEqual(self.press(X | START | UP), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), ASK_FAULT)
        self.assertEqual(self.press(A), FAULT)
        self.assertEqual(self.lib.xo_menu_screen(), MAIN)

    def test_forgetting_networks_needs_confirmation(self):
        self.press(UP)
        self.press(UP)
        self.press(UP)
        self.assertEqual(self.lines()[10], "> OUBLIER LES RESEAUX WIFI")
        self.assertEqual(self.press(A), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), ASK_FORGET)
        self.assertEqual(self.lines(), ["OUBLIER LES RESEAUX WIFI",
                                        "LES RESEAUX RETENUS SUR LA CLE (FICHIER WIFI.SAV) VONT",
                                        "ETRE EFFACES. LA CONSOLE NE S'Y RECONNECTERA PLUS SEULE.",
                                        "A : EFFACER     B : ANNULER"])
        self.assertEqual(self.press(B), NONE)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_selection()), (MAIN, 9))
        self.press(A)
        self.assertEqual(self.press(A), WIFI_FORGET)
        self.assertEqual(self.lib.xo_menu_screen(), MAIN)
        self.assertEqual(self.sim.writes, [])                       # The menu itself writes nothing.

    def test_wifi_scan_needs_confirmation_and_b_comes_back(self):
        self.press(UP)
        self.press(UP)
        self.press(UP)
        self.press(UP)
        self.press(UP)
        self.assertEqual(self.lib.xo_menu_selection(), 7)
        self.assertEqual(self.lines()[8], "> RESEAUX WIFI")
        self.assertEqual(self.lib.xo_menu_private(), 0)
        self.assertEqual(self.press(A), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), ASK_SCAN)
        self.assertEqual(self.lines(), ["RESEAUX WIFI",
                                        "LE NOYAU VA LANCER LE MICROLOGICIEL DU MODULE WIFI S'IL NE",
                                        "TOURNE PAS, PUIS LUI FAIRE ECOUTER LES RESEAUX VOISINS.",
                                        "LE MODULE ECOUTE SANS EMETTRE ; RIEN N'Y EST ECRIT.",
                                        "SI LE WIFI EST CONNECTE, IL EST D'ABORD DECONNECTE.",
                                        "L'ECRAN PEUT RESTER FIGE UNE DIZAINE DE SECONDES.",
                                        "A : CONTINUER     B : ANNULER"])
        self.assertEqual(self.press(B), NONE)                       # Cancelled.
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_selection()), (MAIN, 7))
        self.press(A)
        held = PadState(1, A, 0, 0, 0, 0, 0, 0)
        self.assertEqual(self.lib.xo_menu_input(ctypes.byref(held)), WIFI_SCAN)
        self.assertEqual(self.lib.xo_menu_screen(), WIFI_LIST)
        self.assertEqual(self.lib.xo_menu_private(), 1)             # Names on screen: not for the PC.
        self.assertEqual(self.sim.writes, [])                       # The menu itself sends nothing.
        # On the result page only B does something, and a held A starts nothing again.
        for _ in range(5):
            self.assertEqual(self.lib.xo_menu_input(ctypes.byref(held)), NONE)
        self.press()
        for buttons in (A, X, START, UP, DOWN):
            self.assertEqual(self.press(buttons), NONE)
            self.assertEqual(self.lib.xo_menu_screen(), WIFI_LIST)
        self.assertEqual(self.press(B), NONE)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_selection()), (MAIN, 7))

    def test_wifi_probe_needs_confirmation(self):
        self.press(UP)
        self.press(UP)
        self.press(UP)
        self.press(UP)
        self.press(UP)
        self.press(UP)
        self.assertEqual(self.lib.xo_menu_selection(), 6)
        self.assertEqual(self.lines()[7], "> ESSAI DU MODULE WIFI")
        self.assertEqual(self.press(A), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), ASK_WIFI)
        self.assertEqual(self.lines(), ["ESSAI DU MODULE WIFI",
                                        "LE NOYAU VA DEMANDER SON ETAT AU MODULE WIFI INTERNE, PUIS",
                                        "LANCER SON MICROLOGICIEL S'IL NE TOURNE PAS ENCORE.",
                                        "RIEN N'EST ECRIT DANS LE MODULE : ETEINDRE LA CONSOLE LE",
                                        "REMET DANS SON ETAT D'ORIGINE.",
                                        "L'ECRAN PEUT RESTER FIGE UNE VINGTAINE DE SECONDES.",
                                        "A : CONTINUER     B : ANNULER"])
        self.assertEqual(self.press(X | START | DOWN), NONE)
        self.assertEqual(self.press(B), NONE)                       # Cancelled.
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_selection()), (MAIN, 6))
        self.press(A)
        self.assertEqual(self.press(A), WIFI)
        self.assertEqual(self.lib.xo_menu_screen(), MAIN)
        self.assertEqual(self.sim.writes, [])                       # The menu itself sends nothing.
        # One long press cannot both open the question and confirm it.
        held = PadState(1, A, 0, 0, 0, 0, 0, 0)
        for _ in range(10):
            self.assertEqual(self.lib.xo_menu_input(ctypes.byref(held)), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), ASK_WIFI)

    def test_cores_test_stays_on_the_menu(self):
        self.press(UP)
        self.press(UP)
        self.assertEqual(self.lib.xo_menu_selection(), 10)
        self.assertEqual(self.lines()[11], "> ESSAI DES COEURS")
        self.assertEqual(self.press(A), 12)                         # XO_ACTION_CORES
        self.assertEqual(self.lib.xo_menu_screen(), 13)             # Its own page, drawn by the caller.
        self.assertEqual(self.lib.xo_menu_private(), 0)
        # On that page nothing but B acts: A must never reach another action.
        for buttons in (A, UP, DOWN, 0x0010, 0x4000, 0x8000):
            self.assertEqual(self.press(buttons), NONE)
            self.assertEqual(self.lib.xo_menu_screen(), 13)
        self.assertEqual(self.press(0x2000), NONE)                  # B
        self.assertEqual(self.lib.xo_menu_screen(), MAIN)
        self.assertEqual(self.lib.xo_menu_selection(), 10)

    # ---- temperature sensors
    def sensors(self):
        out = (ctypes.c_uint32 * 4)(999, 999, 999, 999)
        return self.lib.xo_smc_sensors(out), list(out)

    def test_sensors_are_read_in_whole_degrees(self):
        smc = self.sim.devices[SMC]
        smc.sensors = [62 * 256 + 200, 55 * 256, 49 * 256 + 1, 38 * 256 + 255]
        self.assertEqual(self.sensors(), (0, [62, 55, 49, 38]))
        self.assertEqual([(a - SMC, v) for a, v, _ in self.sim.writes],
                         [(0x84, 4), (0x80, 0x00000007), (0x80, 0), (0x80, 0), (0x80, 0), (0x84, 0),
                          (0x94, 4), (0x94, 0)])              # Query, then the answer taken.
        self.assertEqual(smc.inbox, [])

    def test_sensors_skip_other_messages(self):
        smc = self.sim.devices[SMC]
        smc.sensors = [70 * 256, 60 * 256, 50 * 256, 40 * 256]
        smc.inbox = [b"\x83\x11" + bytes(14), b"\x83\x01" + bytes(14)]   # Arrived before the query.
        self.assertEqual(self.sensors(), (0, [70, 60, 50, 40]))
        self.assertEqual(smc.inbox, [])

    def test_sensors_give_up_without_answer(self):
        smc = self.sim.devices[SMC]
        self.assertEqual(self.sensors()[0], 2)                      # Never answers.
        self.assertLessEqual(self.sim.time, 101)
        self.assertEqual(smc.queries, 1)
        smc.ready = False
        self.sim.writes.clear()
        self.assertEqual(self.sensors()[0], 1)                      # Not ready: nothing is written.
        self.assertEqual(self.sim.writes, [])

    def test_unbelievable_sensor_values_are_refused(self):
        smc = self.sim.devices[SMC]
        for values in ([0, 50 * 256, 50 * 256, 50 * 256], [60 * 256, 151 * 256, 50 * 256, 50 * 256],
                       [60 * 256, 50 * 256, 50 * 256, 0xffff]):
            smc.sensors = values
            self.assertEqual(self.sensors()[0], 3, values)

    def test_sound_test_stays_on_the_menu(self):
        self.press(UP)
        self.press(UP)
        self.press(UP)
        self.press(UP)
        self.press(UP)
        self.press(UP)
        self.press(UP)
        self.assertEqual(self.lib.xo_menu_selection(), 5)
        self.assertEqual(self.press(A), SOUND)
        self.assertEqual(self.lib.xo_menu_screen(), MAIN)
        self.assertEqual(self.press(A), SOUND)                      # Can be repeated at will.
        self.assertEqual(self.lines()[6], "> ESSAI DU SON")

    def test_power_off_needs_confirmation(self):
        self.press(UP)
        self.assertEqual(self.press(A), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), ASK_OFF)
        self.assertEqual(self.press(B), NONE)
        self.press(A)
        self.assertEqual(self.press(A), POWER_OFF)
        self.assertEqual(self.sim.writes, [])                       # The menu itself sends nothing.

    def test_one_long_press_cannot_select_and_confirm(self):
        self.press(UP)
        held = PadState(1, A, 0, 0, 0, 0, 0, 0)
        for _ in range(10):
            self.assertEqual(self.lib.xo_menu_input(ctypes.byref(held)), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), ASK_OFF)

    def test_button_held_while_pad_disconnects_is_not_replayed(self):
        self.press(UP)
        self.press(A)
        self.assertEqual(self.lib.xo_menu_screen(), ASK_OFF)
        held = PadState(1, A, 0, 0, 0, 0, 0, 0)
        self.assertEqual(self.lib.xo_menu_input(ctypes.byref(held)), POWER_OFF)
        self.press()                                                # Release.
        self.press(A)                                               # Back on the same entry.
        self.assertEqual(self.lib.xo_menu_screen(), ASK_OFF)
        # The pad goes away, then comes back with A still held: no action.
        self.assertEqual(self.lib.xo_menu_input(None), NONE)
        off = PadState(0, A, 0, 0, 0, 0, 0, 0)
        self.assertEqual(self.lib.xo_menu_input(ctypes.byref(off)), NONE)
        for _ in range(3):
            self.assertEqual(self.lib.xo_menu_input(ctypes.byref(held)), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), ASK_OFF)
        self.press()
        self.assertEqual(self.press(A), POWER_OFF)                  # Released, pressed again.

    def test_page_redraw_blanks_previous_contents(self):
        self.lib.xo_console_puts(b"MESSAGE USB TARDIF\n")
        self.assertIn("MESSAGE USB TARDIF", self.lines())
        self.press(DOWN)
        self.assertNotIn("MESSAGE USB TARDIF", self.lines())
        self.assertEqual(len(self.lines()), 14)

    # ---- power controller
    def test_power_off_message(self):
        self.assertEqual(self.lib.xo_smc_power_off(), 0)
        self.assertEqual([(a - SMC, v) for a, v, _ in self.sim.writes],
                         [(0x84, 4), (0x80, 0x00000182), (0x80, 0), (0x80, 0), (0x80, 0), (0x84, 0)])

    def test_power_off_gives_up_when_controller_is_busy(self):
        self.sim.devices[SMC].ready = False
        self.assertEqual(self.lib.xo_smc_power_off(), 1)
        self.assertEqual(self.sim.writes, [])
        self.assertLessEqual(self.sim.time, 101)

    # ---- pad LED
    def attach(self, device):
        self.sim.devices[OHCI[1]].plug(3, device)
        self.assertGreaterEqual(self.lib.xo_usb_start(), 1)
        self.lib.xo_usb_poll()
        return device

    def test_wired_pad_led_is_set_when_attached(self):
        device = self.attach(wired_pad())
        self.sim.delay(3)
        self.assertEqual(device.sent, [(1, bytes([0x01, 0x03, 0x02]))])
        self.sim.delay(10)
        self.assertEqual(len(device.sent), 1)                       # Sent once, not repeated.

    def test_wireless_led_is_sent_on_request_and_can_repeat(self):
        device = self.attach(wireless_receiver())
        self.sim.delay(3)
        self.assertEqual(device.sent, [])                           # Nothing until a pad links.
        self.lib.xo_usb_pad_led()
        self.lib.xo_usb_pad_led()                                   # Second one: still busy, dropped.
        self.sim.delay(3)
        self.assertEqual(device.sent, [(1, bytes([0, 0, 8, 0x42]) + bytes(8))])
        for _ in range(5):
            self.lib.xo_usb_pad_led()
            self.sim.delay(2)
        self.assertEqual(len(device.sent), 6)
        # Reports still arrive while packets go out.
        device.reports.append(bytes([0x08, 0x80]))
        self.sim.delay(1)
        self.assertEqual(self.lib.xo_usb_poll_pad(), 2)

    def test_led_request_without_pad_is_ignored(self):
        self.assertGreaterEqual(self.lib.xo_usb_start(), 1)
        writes = len(self.sim.writes)
        self.lib.xo_usb_pad_led()
        self.assertEqual(len(self.sim.writes), writes)


if __name__ == "__main__":
    unittest.main()

"""Execute the real menu, pad LED and power-off code on Windows x64.
The pad, the USB controllers and the power controller are simulated.
"""
import ctypes
import os
import unittest
from native_video import VERSION  # The title's number.
from native_video import menu_goto  # M124: the main menu in sections.
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, MenuInfo,
                          PadState, load_renderer, screen_text, snapshot)
from fat_image import FatImage
from usb_sim import OHCI, SMC, Simulator, UsbKey, plain_device, wifi_module, wired_pad, wireless_receiver

UP, DOWN, START, BACK, A, B, X = 0x0001, 0x0002, 0x0010, 0x0020, 0x1000, 0x2000, 0x4000
LB, RB = 0x0100, 0x0200
WORKSHOP = 29                   # M124: XO_MENU_WORKSHOP.
MAIN_HINT = "LB RB : SECTIONS   CROIX : CHOISIR   A : OUVRIR"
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

    def goto(self, text):
        menu_goto(self.press, self.lines, text)

    def to_workshop(self, text):
        """M124: Réglages, Atelier, then the cursor on `text`."""
        self.goto("ATELIER")
        self.assertEqual(self.press(A), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), WORKSHOP)
        for _ in range(8):
            if "> " + text in self.lines():
                return
            self.press(DOWN)
        self.fail("no %r in the Workshop" % text)

    def test_main_menu_replaces_the_log(self):
        self.assertEqual(self.lines(), ["XENONOS " + VERSION, "ACCUEIL   LB : SYSTEME   RB : PROGRAMMES",
                                        "> FICHIERS DE LA CLE USB", "  PROGRAMMES", "  RESEAUX WIFI",
                                        "  MATERIEL ET TEMPERATURES", "  ETEINDRE LA CONSOLE", MAIN_HINT])
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_selection()), (MAIN, 0))

    def test_cross_and_stick_move_and_wrap(self):
        for buttons, ly, expected in ((DOWN, 0, 1), (DOWN, 0, 2), (0, 0x9000, 3), (DOWN, 0, 4), (DOWN, 0, 0),
                                      (UP, 0, 4), (0, 0x7000, 3), (UP, 0, 2), (0, 0x3fff, 2), (0, 0xc001, 2)):
            self.assertEqual(self.press(buttons, ly), NONE)
            self.assertEqual(self.lib.xo_menu_selection(), expected)
        self.assertEqual(self.lines()[4], "> RESEAUX WIFI")
        self.assertEqual(len([l for l in self.lines() if l.startswith(">")]), 1)

    def test_sections_turn_with_lb_and_rb(self):
        # M124: RB to the next section, LB to the one before, round; the choice starts at the first entry.
        self.press(DOWN)
        self.assertEqual(self.press(RB), 63)                       # XO_ACTION_PROGRAMS: the caller looks at the key.
        self.assertEqual((self.lib.xo_menu_section(), self.lib.xo_menu_selection()), (1, 0))
        self.assertEqual(self.lines()[1], "PROGRAMMES   LB : ACCUEIL   RB : MULTIMEDIA")
        self.assertEqual(self.press(LB), NONE)
        self.assertEqual(self.press(LB), NONE)
        self.assertEqual(self.lib.xo_menu_section(), 6)
        self.assertEqual(self.lines()[2:5], ["> MATERIEL ET TEMPERATURES", "  A PROPOS", "  ETEINDRE LA CONSOLE"])
        for s in range(7):
            self.assertGreater(self.lib.xo_menu_entries(s), 0)
            self.assertLessEqual(self.lib.xo_menu_entries(s), 9)
        # Every entry of the menu of M34 can still be reached.
        for text in ("ESSAI DE LA MANETTE", "FICHIERS DE LA CLE USB", "FICHIERS DU DISQUE", "FICHIERS DU DISQUE DUR",
                     "ESSAI DU MODULE WIFI", "RESEAUX WIFI", "ESSAI DU CLAVIER",
                     "OUBLIER LES RESEAUX WIFI", "ETEINDRE LA CONSOLE"):
            self.goto(text)
            self.assertIn("> " + text, self.lines())
        self.goto("ATELIER")
        self.press(A)
        self.assertEqual([l[2:] for l in self.lines()[2:10]], ["INFORMATIONS ET ESSAIS", "ESSAI DES COEURS",
                                                               "ESSAI DE L'ECRAN D'ERREUR", "ESSAI DU SON",
                                                               "SON SANS XELL (ESSAI)", "ESSAI DU MODULE WIFI",
                                                               "LA PUCE POUR L'INTERFACE (ESSAI)",
                                                               "LE LECTEUR PAR INTERRUPTION (ESSAI)"])
        self.assertEqual(self.press(B), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), MAIN)

    def test_the_settings_and_the_programs(self):
        # M124: A on a setting changes it and asks the caller to keep it; the key's programs are entries.
        self.lib.xo_menu_set_settings(0, 1)                         # The start's values, whatever ran before.
        self.goto("FOND ANIME")
        self.assertIn("> FOND ANIME : LES DEUX", self.lines())
        self.assertEqual(self.press(A), 65)                         # XO_ACTION_SETTINGS
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_backdrop()), (MAIN, 1))
        self.assertIn("> FOND ANIME : VAGUES", self.lines())
        for expected in (2, 3, 4, 0):
            self.press(A)
            self.assertEqual(self.lib.xo_menu_backdrop(), expected)
        self.press(DOWN)
        self.assertEqual(self.press(A), 65)
        self.assertEqual(self.lib.xo_menu_motion(), 0)
        self.assertIn("> ANIMATIONS DES PAGES : NON", self.lines())
        self.lib.xo_menu_set_settings(9, 7)                         # Nonsense read back: the start's values.
        self.assertEqual((self.lib.xo_menu_backdrop(), self.lib.xo_menu_motion()), (0, 1))
        names = b"COMETE.XOA".ljust(16, b"\0") + b"CUBE3D.XOA".ljust(16, b"\0")
        self.lib.xo_menu_set_programs(names, 2)
        self.goto("LANCER CUBE3D")
        self.assertEqual(self.lib.xo_menu_entry_label(1, 1), b"Cube3d")
        self.assertEqual(self.press(A), 64)                         # XO_ACTION_PROGRAM
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_program()), (FILES, b"CUBE3D.XOA"))
        # Without a key (the caller's word, each image), its cards are greyed, "Pas de clé" under them.
        self.assertEqual((self.lib.xo_menu_entry_ready(0, 0), self.lib.xo_menu_entry_detail(0, 0)), (1, None))
        self.lib.xo_menu_set_key(0)
        try:
            self.assertEqual([self.lib.xo_menu_entry_ready(0, i) for i in range(5)], [0, 1, 1, 1, 1])
            self.assertEqual(self.lib.xo_menu_entry_detail(0, 0), "Pas de cl\xe9".encode("latin-1"))
            self.assertEqual([self.lib.xo_menu_entry_ready(1, i) for i in range(3)], [0, 0, 0])     # Programs, files.
            self.assertEqual([self.lib.xo_menu_entry_ready(5, i) for i in range(5)], [1] * 5)       # Settings.
            self.assertEqual(self.lib.xo_menu_entry_ready(5, 9), 0)                                # No such card.
        finally:
            self.lib.xo_menu_set_key(1)
        self.assertEqual(self.lib.xo_menu_entry_ready(0, 0), 1)

    def test_held_button_acts_once(self):
        state = PadState(1, DOWN, 0, 0, 0, 0, 0, 0)
        for _ in range(5):
            self.lib.xo_menu_input(ctypes.byref(state))
        self.assertEqual(self.lib.xo_menu_selection(), 1)

    def test_information_screen(self):
        self.lib.xo_usb_start()                     # Fresh controllers: nothing plugged in.
        self.lib.xo_menu_start(ctypes.byref(self.info))
        self.to_workshop("INFORMATIONS ET ESSAIS")
        self.assertEqual(self.press(A), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), INFO)
        self.assertEqual(self.lines(), ["XENONOS " + VERSION, "BONJOUR ! NOYAU DEMARRE", "TEST MEMOIRE OK",
                                        "VIDEO 1280X720 PAS 1280  TEXTE 64X23", "MSR 00001000  PIR 0",
                                        "APPAREILS USB", "AUCUN APPAREIL IDENTIFIE",
                                        "X : MATERIEL   Y : REPOS DES FILS   B : ATELIER"])
        self.assertEqual(self.press(0x8000), 13)                    # Y: XO_ACTION_REST, still on the page.
        self.assertEqual(self.lib.xo_menu_screen(), INFO)
        self.assertEqual(self.press(A), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), INFO)
        self.press(B)
        self.assertEqual(self.lib.xo_menu_screen(), WORKSHOP)      # M124: back to the Workshop.
        self.assertIn("> INFORMATIONS ET ESSAIS", self.lines())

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
        self.to_workshop("INFORMATIONS ET ESSAIS")
        self.press(A)
        self.assertEqual(self.lines()[5:], ["APPAREILS USB", "USB0 PORT 1 : 0781:5567  NON GERE",
                                            "USB0 PORT 3 : 045E:028E  MANETTE FILAIRE",
                                            "USB1 PORT 2 : 0951:1666  CLE USB",
                                            "USB1 PORT 3 : 045E:0765  MODULE WIFI (NON GERE)",
                                            "USB1 PORT 4 : 045E:0291  RECEPTEUR DES MANETTES",
                                            "X : MATERIEL   Y : REPOS DES FILS   B : ATELIER"])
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
        self.goto("ESSAI DE LA MANETTE")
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
        self.assertEqual(len(self.lines()), 12)                     # Test lines are gone (nine in Réglages, V1.14.0).

    def test_fault_needs_confirmation(self):
        self.to_workshop("ESSAI DE L'ECRAN D'ERREUR")
        self.assertEqual(self.press(A), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), ASK_FAULT)
        self.assertIn("A : CONTINUER     B : ANNULER", self.lines())
        self.assertEqual(self.press(B), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), WORKSHOP)      # M124: back to the Workshop.
        self.press(A)
        self.assertEqual(self.press(X | START | UP), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), ASK_FAULT)
        self.assertEqual(self.press(A), FAULT)
        self.assertEqual(self.lib.xo_menu_screen(), WORKSHOP)

    def test_forgetting_networks_needs_confirmation(self):
        self.goto("OUBLIER LES RESEAUX WIFI")
        self.assertIn("> OUBLIER LES RESEAUX WIFI", self.lines())
        self.assertEqual(self.press(A), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), ASK_FORGET)
        self.assertEqual(self.lines(), ["OUBLIER LES RESEAUX WIFI",
                                        "LES RESEAUX RETENUS SUR LA CLE (FICHIER WIFI.SAV) VONT",
                                        "ETRE EFFACES. LA CONSOLE NE S'Y RECONNECTERA PLUS SEULE.",
                                        "A : EFFACER     B : ANNULER"])
        self.assertEqual(self.press(B), NONE)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_selection()), (MAIN, 3))
        self.press(A)
        self.assertEqual(self.press(A), WIFI_FORGET)
        self.assertEqual(self.lib.xo_menu_screen(), MAIN)
        self.assertEqual(self.sim.writes, [])                       # The menu itself writes nothing.

    def test_wifi_scan_needs_confirmation_and_b_comes_back(self):
        self.goto("RESEAUX WIFI")
        self.assertEqual(self.lib.xo_menu_selection(), 2)
        self.assertEqual(self.lines()[4], "> RESEAUX WIFI")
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
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_selection()), (MAIN, 2))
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
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_selection()), (MAIN, 2))

    def test_wifi_probe_needs_confirmation(self):
        self.goto("ESSAI DU MODULE WIFI")
        self.assertEqual(self.lib.xo_menu_selection(), 2)
        self.assertIn("> ESSAI DU MODULE WIFI", self.lines())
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
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_selection()), (MAIN, 2))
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
        self.to_workshop("ESSAI DES COEURS")
        self.assertEqual(self.press(A), 12)                         # XO_ACTION_CORES
        self.assertEqual(self.lib.xo_menu_screen(), 13)             # Its own page, drawn by the caller.
        self.assertEqual(self.lib.xo_menu_private(), 0)
        # On that page nothing but B acts: A must never reach another action.
        for buttons in (A, UP, DOWN, 0x0010, 0x4000, 0x8000):
            self.assertEqual(self.press(buttons), NONE)
            self.assertEqual(self.lib.xo_menu_screen(), 13)
        self.assertEqual(self.press(0x2000), NONE)                  # B
        self.assertEqual(self.lib.xo_menu_screen(), WORKSHOP)      # M124: back to the Workshop.
        self.assertIn("> ESSAI DES COEURS", self.lines())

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

    # ---- what the console is made of
    def hardware(self, pvr, places):
        """The report, with simple devices answering at the given places."""
        class Block:
            def __init__(self, identity, kind): self.identity, self.kind = identity, kind
            def read(self, off): return {0: self.identity, 8: self.kind}.get(off, 0)
            def write(self, off, value): raise AssertionError("description registers are only read")
        for place, (identity, kind) in places.items():
            self.sim.devices[place] = Block(identity, kind)

        class Report(ctypes.Structure):
            _fields_ = [("pvr", ctypes.c_uint32), ("bridge", ctypes.c_uint32), ("gpu", ctypes.c_uint32),
                        ("cable", ctypes.c_uint32), ("cable_read", ctypes.c_uint32), ("count", ctypes.c_uint32),
                        ("pci", ctypes.c_uint32 * 3 * 16)]
        report = Report()
        self.sim.writes.clear()
        self.lib.xo_hardware_read(ctypes.byref(report), pvr)
        return report

    def test_hardware_report_of_a_slim_console(self):
        smc = self.sim.devices[SMC]
        smc.cable = 0x1f
        report = self.hardware(0x00710800, {0xd0000000: (0x58301414, 0x06000070), 0xd0010000: (0x58411414, 0x03000000),
                                            0xd0110000: (0x58031414, 0x01060000)})
        self.assertEqual((report.pvr, report.bridge, report.gpu, report.cable, report.cable_read),
                         (0x00710800, 0x70, 0x5841, 0x1f, 1))
        seen = [(row[0], row[1], row[2]) for row in list(report.pci)[:report.count]]
        # The three placed here, and the two OHCI functions the simulator always has.
        self.assertEqual(seen, [(0xd0000000, 0x58301414, 0x06000070), (0xd0010000, 0x58411414, 0x03000000),
                                (0xd0110000, 0x58031414, 0x01060000), (0xd0120000, 0x58061414, 0),
                                (0xd0128000, 0x58061414, 0)])
        # Nothing was written anywhere but the question to the controller.
        self.assertTrue(all(SMC <= address < SMC + 0x100 for address, _, _ in self.sim.writes))
        self.assertEqual(smc.asked, [0x0f])
        # Only the places of the reference code were read.
        allowed = {0xd0000000, 0xd0010000, 0xd0108000, 0xd0110000, 0xd0120000, 0xd0121000, 0xd0128000, 0xd0129000}
        self.assertLessEqual({a & ~0xfff for a in self.sim.reads if 0xd0000000 <= a < 0xe0000000}, allowed)

    def test_hardware_report_without_answers(self):
        report = self.hardware(0x00710200, {})
        self.assertEqual((report.cable_read, report.count), (0, 2))     # The controller is silent; only the USB.
        self.lib.xo_hardware_read(None, 0)

    def test_names_of_processors_boards_and_cables(self):
        cpu, board = self.lib.xo_hardware_cpu, self.lib.xo_hardware_board
        self.assertEqual([cpu(v) for v in (0x00710200, 0x00710300, 0x00710500, 0x00710800, 0x00710a00)],
                         [b"XENON (90 NM)", b"XENON (90 NM)", b"LOKI (65 NM)",
                          b"VEJLE (45 NM, AVEC LA PUCE GRAPHIQUE)", b"OBAN (32 NM)"])
        self.assertEqual([cpu(v) for v in (0, 0x00700800, 0x00710a01, 0x00720000, 0xffffffff)], [b"INCONNU"] * 5)
        self.assertEqual([board(0x00710200, 0x10), board(0x00710500, 0x5f), board(0x00710500, 0x60),
                          board(0x00710800, 0x70), board(0x00710a00, 0x70), board(0x12345678, 0)],
                         [b"XENON OU ZEPHYR", b"FALCON", b"JASPER", b"TRINITY OU CORONA (SLIM)",
                          b"WINCHESTER (MODELE E)", b"INCONNUE"])
        cable, hdmi = self.lib.xo_hardware_cable, self.lib.xo_hardware_hdmi
        self.assertEqual([cable(code << 2) for code in range(8)],
                         [b"COMPOSANTES (TV)", b"PERITEL RVB", b"S-VIDEO", b"COMPOSANTES (HD)", b"AUDIO SEUL",
                          b"COMPOSITE", b"VGA", b"AUCUN CABLE ANALOGIQUE"])
        self.assertEqual((hdmi(0x1f), hdmi(0x5f), cable(0xffffffff)), (1, 0, b"AUCUN CABLE ANALOGIQUE"))
        self.assertEqual(self.lib.xo_hardware_device(0xd0110000), b"DISQUE DUR (SATA)")
        self.assertEqual(self.lib.xo_hardware_device(0x12345678), b"APPAREIL INCONNU")

    def test_cable_question(self):
        smc = self.sim.devices[SMC]
        code = ctypes.c_uint32(0x99)
        self.assertEqual((self.lib.xo_smc_cable(ctypes.byref(code)), code.value), (2, 0x99))   # No answer.
        smc.cable = 0x47
        smc.inbox = [b"\x83\x11" + bytes(14), b"\x07" + bytes(15)]       # Other messages first.
        self.assertEqual((self.lib.xo_smc_cable(ctypes.byref(code)), code.value), (0, 0x47))
        self.assertEqual(self.lib.xo_smc_cable(None), 2)
        smc.ready = False
        self.assertEqual(self.lib.xo_smc_cable(ctypes.byref(code)), 1)

    def test_network_page_from_the_hardware_page(self):
        # M101: RB on the hardware page; X reads again, Y asks the addresses again.
        self.lib.xo_menu_start(ctypes.byref(self.info))
        self.to_workshop("INFORMATIONS ET ESSAIS")
        self.press(A)
        self.assertEqual(self.press(X), 16)                         # The hardware page.
        self.assertEqual(self.press(0x0200), 50)                    # RB: XO_ACTION_NET_PAGE.
        self.assertEqual(self.lib.xo_menu_screen(), 23)             # XO_MENU_NETWORK
        self.assertEqual(self.lib.xo_menu_private(), 0)
        self.assertEqual(self.press(X), 50)                         # Read again.
        self.assertEqual(self.press(0x8000), 51)                    # Y: XO_ACTION_NET_RENEW.
        self.assertEqual(self.lib.xo_menu_screen(), 23)
        self.assertEqual(self.press(A), 54)                         # M103: A, XO_ACTION_NET_LOOKUP.
        self.assertEqual(self.press(START), 52)                     # M103: START, XO_ACTION_NET_SWITCH.
        self.assertEqual(self.lib.xo_menu_screen(), 23)             # The caller decides what comes next.
        self.assertEqual(self.press(BACK), 55)                      # M108: BACK, XO_ACTION_NET_REMOTE.
        for button in (0x0100, 0x0200, UP, DOWN):                   # Nothing else on that page.
            self.assertEqual(self.press(button), 0, hex(button))
        self.assertEqual(self.lib.xo_menu_screen(), 23)
        self.assertEqual(self.press(B), 16)                         # Back: the hardware page drawn again.
        self.assertEqual(self.lib.xo_menu_screen(), 14)

    def test_the_question_before_opening_the_internet(self):
        # M103: drawn by the caller's START when closed; A opens (the caller checks it is the pad), B cancels.
        self.lib.xo_menu_start(ctypes.byref(self.info))
        self.to_workshop("INFORMATIONS ET ESSAIS")
        self.press(A)
        self.press(X)
        self.press(0x0200)
        self.lib.xo_menu_ask_internet()
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_private()), (24, 0))     # XO_MENU_ASK_INTERNET
        lines = [line for line in screen_text(self.lib) if line]
        self.assertEqual(lines[0], "OUVRIR INTERNET ?")
        self.assertIn("GNUDB.GNUDB.ORG, LE SERVICE DES TITRES DES CD.", lines)
        self.assertIn("SEULE LA MANETTE PEUT L'OUVRIR, JAMAIS LE PC.", lines)
        self.assertIn("A : OUVRIR     B : ANNULER", lines)
        self.assertTrue(all(len(line) <= 64 for line in lines))
        for button in (X, 0x8000, START, BACK, UP, DOWN, 0x0100, 0x0200):
            self.assertEqual(self.press(button), 0, hex(button))
            self.assertEqual(self.lib.xo_menu_screen(), 24)
        self.assertEqual(self.press(B), 50)                         # Cancelled: the network's page again.
        self.assertEqual(self.lib.xo_menu_screen(), 23)
        self.lib.xo_menu_ask_internet()
        self.assertEqual(self.press(A), 53)                         # XO_ACTION_NET_OPEN.
        self.assertEqual(self.lib.xo_menu_screen(), 23)

    def test_hardware_page_is_reached_from_the_information_page(self):
        self.lib.xo_menu_start(ctypes.byref(self.info))
        self.to_workshop("INFORMATIONS ET ESSAIS")
        self.press(A)
        self.assertEqual(self.lib.xo_menu_screen(), INFO)
        self.assertEqual(self.press(X), 16)                         # XO_ACTION_HARDWARE: the caller draws it.
        self.assertEqual(self.lib.xo_menu_screen(), 14)             # XO_MENU_HARDWARE
        self.assertEqual(self.lib.xo_menu_private(), 0)
        self.assertEqual(self.press(X), 21)                         # XO_ACTION_MEMORY: the memory page.
        self.assertEqual(self.lib.xo_menu_screen(), 16)             # XO_MENU_MEMORY
        self.assertEqual(self.lib.xo_menu_private(), 0)
        self.assertEqual(self.press(X), 17)                         # XO_ACTION_RAM_TEST
        self.assertEqual(self.press(0x8000), 22)                    # Y: XO_ACTION_HEAP_TRIAL
        self.assertEqual(self.lib.xo_menu_screen(), 16)
        self.assertEqual(self.press(START), 0)                      # Nothing else on that page.
        self.assertEqual(self.press(B), 16)                         # Back: the hardware page is drawn again.
        self.assertEqual(self.lib.xo_menu_screen(), 14)
        self.assertEqual(self.press(START), 20)                     # XO_ACTION_USB_FAST, still on this page.
        self.assertEqual(self.press(0x0100), 24)                    # LB: XO_ACTION_GPU_PAGE, the graphics chip.
        self.assertEqual(self.lib.xo_menu_screen(), 18)             # XO_MENU_GPU
        self.assertEqual(self.lib.xo_menu_private(), 0)
        self.assertEqual(self.press(X), 24)                         # Measures again.
        self.assertEqual(self.press(0x8000), 25)                    # Y: XO_ACTION_GPU_SYNC
        self.assertEqual(self.lib.xo_menu_screen(), 18)
        self.assertEqual(self.press(START), 26)                     # XO_ACTION_GPU_FLIP: the trial of another image.
        self.assertEqual(self.lib.xo_menu_screen(), 18)
        self.assertEqual(self.press(0x0020), 27)                    # BACK: XO_ACTION_GPU3D_PAGE, the 3D steps.
        self.assertEqual(self.lib.xo_menu_screen(), 19)             # XO_MENU_GPU3D
        self.assertEqual(self.lib.xo_menu_private(), 0)
        self.assertEqual(self.press(X), 28)                         # XO_ACTION_GPU3D_STEP
        self.assertEqual(self.lib.xo_menu_screen(), 19)
        self.assertEqual(self.press(START), 0)                      # Nothing else there.
        self.assertEqual(self.press(B), 24)                         # Back to the chip's page, measured again.
        self.assertEqual(self.lib.xo_menu_screen(), 18)
        self.assertEqual(self.press(B), 16)                         # Back to the hardware page.
        self.assertEqual(self.lib.xo_menu_screen(), 14)
        self.assertEqual(self.press(0x0020), 23)                    # BACK: XO_ACTION_POWER_PAGE, the controller.
        self.assertEqual(self.lib.xo_menu_screen(), 17)             # XO_MENU_POWER
        self.assertEqual(self.lib.xo_menu_private(), 0)
        self.assertEqual(self.press(X), 23)                         # Read again.
        self.assertEqual(self.press(START), 0)
        self.assertEqual(self.press(B), 16)                         # Back to the hardware page.
        self.assertEqual(self.lib.xo_menu_screen(), 14)
        self.assertEqual(self.lib.xo_menu_screen(), 14)
        self.assertEqual(self.press(0x8000), 18)                    # Y: XO_ACTION_IRQ_TEST, the processor page.
        self.assertEqual(self.lib.xo_menu_screen(), 15)             # XO_MENU_PROCESSOR
        self.assertEqual(self.press(X), 18)                         # Measures again.
        self.assertEqual(self.press(0x8000), 19)                    # Y: XO_ACTION_SLEEP
        self.assertEqual(self.lib.xo_menu_screen(), 15)
        self.assertEqual(self.press(START), 29)                     # START: XO_ACTION_VM_PAGE, memory protection.
        self.assertEqual(self.lib.xo_menu_screen(), 20)             # XO_MENU_VM
        self.assertEqual(self.lib.xo_menu_private(), 0)
        self.assertEqual(self.press(X), 30)                         # XO_ACTION_VM_STEP: the trial.
        self.assertEqual(self.lib.xo_menu_screen(), 20)
        self.assertEqual(self.press(START), 0)                      # Nothing else there.
        self.assertEqual(self.press(B), 18)                         # Back: the processor page is drawn again.
        self.assertEqual(self.lib.xo_menu_screen(), 15)
        self.assertEqual(self.press(0x0020), 31)                    # BACK: XO_ACTION_COPIES_PAGE, 64-bit copies.
        self.assertEqual(self.lib.xo_menu_screen(), 21)             # XO_MENU_COPIES
        self.assertEqual(self.lib.xo_menu_private(), 0)
        self.assertEqual(self.press(X), 32)                         # XO_ACTION_COPIES_TRIAL
        self.assertEqual(self.lib.xo_menu_screen(), 21)
        self.assertEqual(self.press(0x8000), 33)                    # Y: XO_ACTION_COPIES_SWITCH
        self.assertEqual(self.lib.xo_menu_screen(), 21)
        self.assertEqual(self.press(START), 0)                      # Nothing else there.
        self.assertEqual(self.press(0x0020), 0)
        self.assertEqual(self.press(B), 18)
        self.assertEqual(self.lib.xo_menu_screen(), 15)
        self.assertEqual(self.press(B), 16)                         # Back: the hardware page is drawn again.
        self.assertEqual(self.lib.xo_menu_screen(), 14)
        self.assertEqual(self.press(B), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), INFO)           # Back to where it came from.

    def test_memory_test_finds_what_is_wrong(self):
        words = 5000
        memory = (ctypes.c_uint32 * (words + 2))()
        memory[0] = memory[words + 1] = 0xdeadbeef
        target = ctypes.cast(ctypes.byref(memory, 4), ctypes.c_void_p)
        first = ctypes.c_uint32(777)
        self.assertEqual((self.lib.xo_ramtest(target, words, ctypes.byref(first)), first.value), (0, 777))
        self.assertEqual((memory[0], memory[words + 1]), (0xdeadbeef, 0xdeadbeef))   # Nothing outside.
        self.assertEqual(len(set(memory[1:words + 1])), words)      # Every word its own value.
        self.assertEqual(self.lib.xo_ramtest(target, 0, None), 0)
        self.assertEqual(self.lib.xo_ramtest(None, 100, None), 0)
        self.assertEqual(self.lib.xo_ramtest(target, words, None), 0)

    # ---- the timer interrupt: the decisions (the processor side is not run here)
    PERIOD = 49875000 // 100

    def test_decrementer_is_put_back_one_period_after_zero(self):
        reload = self.lib.xo_irq_reload
        period = self.PERIOD
        self.assertEqual(period, 498750)
        # Taken 1, 200 and 400 000 ticks after zero: the rest of the period.
        for late in (1, 200, 400000, period - 1):
            self.assertEqual(reload((-late) & 0xffffffff), period - late, late)
        # Held up a whole period or more: a fresh period, never zero or less.
        for late in (period, period + 1, 10 * period, 0x7fffffff, 0x80000000):
            self.assertEqual(reload((-late) & 0xffffffff), period, late)
        # Not past zero yet (the first interrupt after switching on): a fresh period.
        for now in (0, 1, period, 0x7fffffff):
            self.assertEqual(reload(now), period, now)
        for now in range(0, 1 << 32, 9973 * 4099):                  # Always something to count down from.
            self.assertTrue(0 < reload(now) <= period, now)

    def test_timer_interrupts_are_counted_for_each_thread(self):
        lib = self.lib
        lib.xo_irq_reset()
        for _ in range(250):
            self.assertEqual(lib.xo_irq_taken(0, 0x900), 0)         # XO_IRQ_GO_ON
        for _ in range(7):
            lib.xo_irq_taken(3, 0x900)
        self.assertEqual([lib.xo_irq_ticks(t) for t in range(8)], [250, 0, 0, 7, 0, 0, 0, 0])
        self.assertEqual([lib.xo_irq_stopped(t) for t in range(8)], [0] * 8)
        self.assertEqual((lib.xo_irq_ticks(8), lib.xo_irq_ticks(0xffffffff), lib.xo_irq_stopped(99)), (0, 0, 0))
        lib.xo_irq_reset()
        self.assertEqual(lib.xo_irq_ticks(0), 0)

    def test_any_other_interrupt_masks_the_thread_and_is_remembered(self):
        lib = self.lib
        lib.xo_irq_reset()
        lib.xo_irq_taken(0, 0x900)
        self.assertEqual(lib.xo_irq_taken(0, 0x500), 1)             # XO_IRQ_MASK
        self.assertEqual(lib.xo_irq_taken(0, 0x980), 1)
        self.assertEqual(lib.xo_irq_stopped(0), 0x500)              # The first one is the one reported.
        self.assertEqual(lib.xo_irq_ticks(0), 1)                    # Not counted as time.
        self.assertEqual(lib.xo_irq_taken(2, 0), 1)                 # Even a vector that makes no sense.
        self.assertEqual(lib.xo_irq_stopped(2), 1)
        self.assertEqual(lib.xo_irq_stopped(1), 0)
        self.assertEqual(lib.xo_irq_taken(13, 0x900), 0)            # A thread number out of range stays inside.
        self.assertEqual(lib.xo_irq_ticks(5), 1)
        lib.xo_irq_reset()

    def test_during_the_trial_a_signal_is_counted_and_ended(self):
        """Row 1, step 1 (M71): 0x78 counted and noted, 0x7C counted apart, both go on;
        anything else, outside the trial or past the limit, masks the thread as before."""
        lib = self.lib
        lib.xo_irq_reset()
        self.addCleanup(lib.xo_irq_reset)
        self.addCleanup(lib.xo_irq_signal_arm, 0, 0)
        self.assertEqual(lib.xo_irq_signal_armed(0), 0)
        self.assertEqual(lib.xo_irq_external(0, 0x78, 5), 1)        # Not armed: as before.
        self.assertEqual((lib.xo_irq_stopped(0), lib.xo_irq_signals(0)), (0x500, 0))
        lib.xo_irq_reset()
        lib.xo_irq_signal_arm(0, 1)
        self.assertEqual(lib.xo_irq_signal_armed(0), 1)
        for now in range(100, 110):
            self.assertEqual(lib.xo_irq_external(0, 0x78, now), 0)  # XO_IRQ_GO_ON
        self.assertEqual(lib.xo_irq_external(0, 0x7c, 999), 0)
        self.assertEqual((lib.xo_irq_signals(0), lib.xo_irq_signal_none(0), lib.xo_irq_signal_at(0)), (10, 1, 109))
        self.assertEqual(lib.xo_irq_stopped(0), 0)
        self.assertEqual(lib.xo_irq_signal_armed(1), 0)              # Only the thread armed.
        number, after = ctypes.c_uint32(), ctypes.c_uint32()
        self.assertEqual(lib.xo_irq_signal_odd(0, ctypes.byref(number), ctypes.byref(after)), 0)
        for value in (0x14, 0x4c, 0x74, 0x70, 0x08, 0):           # A device, another signal: never served.
            lib.xo_irq_reset()
            self.assertEqual(lib.xo_irq_external(0, value, 1), 1, value)
            self.assertEqual(lib.xo_irq_stopped(0), 0x500, value)
        # The first one that was not expected is kept, with the signals before it (M72).
        self.assertEqual(lib.xo_irq_signal_odd(0, ctypes.byref(number), ctypes.byref(after)), 1)
        self.assertEqual((number.value, after.value), (0x14, 10))
        lib.xo_irq_signal_arm(0, 1)                                 # Arming clears the counts.
        self.assertEqual(lib.xo_irq_signals(0), 0)
        lib.xo_irq_reset()
        for _ in range(200):
            lib.xo_irq_external(0, 0x78, 1)
        self.assertEqual(lib.xo_irq_external(0, 0x78, 1), 1)        # A storm ends masked.
        self.assertEqual(lib.xo_irq_signals(0), 200)
        lib.xo_irq_signal_arm(0, 0)
        self.assertEqual((lib.xo_irq_signal_armed(0), lib.xo_irq_signals(0)), (0, 200))   # Disarmed, counts kept.
        self.assertEqual(lib.xo_irq_signal_armed(8), 0)

    def test_during_the_trial_of_the_clock_it_is_counted(self):
        """Row 1, step 3 (M75): 0x74 counted, first and last noted, both go on; the signal is
        not expected then, nor any device; outside the trial, 0x74 masks as before."""
        lib = self.lib
        lib.xo_irq_reset()
        self.addCleanup(lib.xo_irq_reset)
        self.addCleanup(lib.xo_irq_clock_arm, 0, 0)
        self.assertEqual(lib.xo_irq_external(0, 0x74, 5), 1)        # Not armed: as before.
        lib.xo_irq_reset()
        lib.xo_irq_clock_arm(0, 1)
        self.assertEqual(lib.xo_irq_clock_armed(0), 1)
        for now in (1000, 2000, 3500):
            self.assertEqual(lib.xo_irq_external(0, 0x74, now), 0)
        self.assertEqual(lib.xo_irq_external(0, 0x7c, 9), 0)
        self.assertEqual((lib.xo_irq_clocks(0), lib.xo_irq_clock_first(0), lib.xo_irq_clock_at(0)), (3, 1000, 3500))
        self.assertEqual(lib.xo_irq_external(0, 0x78, 1), 1)        # No signal is sent meanwhile.
        number, after = ctypes.c_uint32(), ctypes.c_uint32()
        self.assertEqual(lib.xo_irq_signal_odd(0, ctypes.byref(number), ctypes.byref(after)), 1)
        self.assertEqual(number.value, 0x78)
        lib.xo_irq_reset()
        self.assertEqual(lib.xo_irq_external(0, 0x14, 1), 1)        # The system controller: never served.
        lib.xo_irq_clock_arm(0, 0)
        self.assertEqual((lib.xo_irq_clock_armed(0), lib.xo_irq_clocks(0)), (0, 3))

    def test_during_the_trial_of_the_system_controller_it_is_counted(self):
        """Row 1, step 4 (M76): 0x14 counted and goes on, the clock too when armed with it;
        anything else masks, a storm too; outside the trial, 0x14 masks as before."""
        lib = self.lib
        lib.xo_irq_reset()
        self.addCleanup(lib.xo_irq_reset)
        self.addCleanup(lib.xo_irq_smc_arm, 0, 0)
        self.addCleanup(lib.xo_irq_clock_arm, 0, 0)
        self.assertEqual(lib.xo_irq_external(0, 0x14, 5), 1)        # Not armed: as before.
        lib.xo_irq_reset()
        lib.xo_irq_smc_arm(0, 1)
        self.assertEqual(lib.xo_irq_smc_armed(0), 1)
        for now in (1, 2, 3):
            self.assertEqual(lib.xo_irq_external(0, 0x14, now), 0)
        self.assertEqual(lib.xo_irq_external(0, 0x7c, 9), 0)
        self.assertEqual(lib.xo_irq_smcs(0), 3)
        self.assertEqual(lib.xo_irq_external(0, 0x74, 1), 1)        # The clock, not armed with it: unexpected.
        lib.xo_irq_reset()
        lib.xo_irq_clock_arm(0, 1)
        lib.xo_irq_smc_arm(0, 1)
        self.assertEqual(lib.xo_irq_smcs(0), 0)                      # Arming clears.
        self.assertEqual(lib.xo_irq_external(0, 0x74, 1), 0)        # Armed with it: counted.
        self.assertEqual(lib.xo_irq_clocks(0), 1)
        self.assertEqual(lib.xo_irq_external(0, 0x58, 1), 1)        # Anything else: masked.
        lib.xo_irq_reset()
        for _ in range(5000):
            lib.xo_irq_external(0, 0x14, 1)
        self.assertEqual(lib.xo_irq_external(0, 0x14, 1), 1)        # A storm ends masked.
        lib.xo_irq_smc_arm(0, 0)
        self.assertEqual((lib.xo_irq_smc_armed(0), lib.xo_irq_smcs(0)), (0, 5000))   # Disarmed, count kept.
        self.assertEqual(lib.xo_irq_smc_armed(8), 0)

    def test_while_the_system_controller_is_served_no_limit(self):
        """Row 1, step 5 (M78): serving counts 0x14 and "none" past the trial's limits
        (the loop's count by the second replaces them); anything else still masks;
        the trial's arming is not serving; stopping disarms and keeps the count."""
        lib = self.lib
        lib.xo_irq_reset()
        self.addCleanup(lib.xo_irq_reset)
        self.addCleanup(lib.xo_irq_smc_serve, 0, 0)
        lib.xo_irq_smc_serve(0, 1)
        self.assertEqual((lib.xo_irq_smc_armed(0), lib.xo_irq_smc_serving(0), lib.xo_irq_smcs(0)), (1, 1, 0))
        for _ in range(6000):
            self.assertEqual(lib.xo_irq_external(0, 0x14, 1), 0)
        for _ in range(300):
            self.assertEqual(lib.xo_irq_external(0, 0x7c, 1), 0)
        self.assertEqual(lib.xo_irq_smcs(0), 6000)
        self.assertEqual(lib.xo_irq_external(0, 0x58, 1), 1)        # Another number: masked, as before.
        lib.xo_irq_reset()
        lib.xo_irq_smc_arm(0, 1)                                     # The trial's arming does not serve.
        self.assertEqual(lib.xo_irq_smc_serving(0), 0)
        lib.xo_irq_smc_serve(0, 1)
        lib.xo_irq_external(0, 0x14, 1)
        lib.xo_irq_smc_serve(0, 0)
        self.assertEqual((lib.xo_irq_smc_armed(0), lib.xo_irq_smc_serving(0), lib.xo_irq_smcs(0)), (0, 0, 1))
        self.assertEqual(lib.xo_irq_external(0, 0x14, 1), 1)        # Not served any more: as before.
        self.assertEqual(lib.xo_irq_smc_serving(8), 0)

    def test_during_the_trial_of_the_hard_disk_it_is_counted(self):
        """The next devices, step 3 (M82): 0x20 counted and goes on, up to its limit; the
        system controller is not expected then; outside the trial, 0x20 masks as before."""
        lib = self.lib
        lib.xo_irq_reset()
        self.addCleanup(lib.xo_irq_reset)
        self.addCleanup(lib.xo_irq_hdd_arm, 0, 0)
        self.assertEqual(lib.xo_irq_external(0, 0x20, 1), 1)        # Not armed: as before.
        lib.xo_irq_reset()
        lib.xo_irq_hdd_arm(0, 1)
        self.assertEqual((lib.xo_irq_hdd_armed(0), lib.xo_irq_hdds(0)), (1, 0))
        for _ in range(3):
            self.assertEqual(lib.xo_irq_external(0, 0x20, 1), 0)
        self.assertEqual(lib.xo_irq_hdds(0), 3)
        self.assertEqual(lib.xo_irq_external(0, 0x14, 1), 1)        # The system controller: not then.
        lib.xo_irq_reset()
        lib.xo_irq_hdd_arm(0, 1)
        for _ in range(1000):
            lib.xo_irq_external(0, 0x20, 1)
        self.assertEqual(lib.xo_irq_external(0, 0x20, 1), 1)        # A storm ends masked.
        lib.xo_irq_hdd_arm(0, 0)
        self.assertEqual((lib.xo_irq_hdd_armed(0), lib.xo_irq_hdds(0)), (0, 1000))
        self.assertEqual(lib.xo_irq_hdd_armed(8), 0)

    def test_pace_of_the_timer_can_change(self):
        lib = self.lib
        self.addCleanup(lib.xo_irq_rate, 100)
        self.assertEqual(lib.xo_irq_hz(), 100)
        lib.xo_irq_rate(1000)
        self.assertEqual(lib.xo_irq_hz(), 1000)
        period = 49875000 // 1000
        self.assertEqual(lib.xo_irq_reload((-300) & 0xffffffff), period - 300)
        self.assertEqual(lib.xo_irq_reload((-period) & 0xffffffff), period)        # A whole period late: afresh.
        self.assertEqual(lib.xo_irq_reload(5), period)
        for asked, kept in ((0, 10), (9, 10), (10, 10), (2000, 2000), (2001, 2000), (0xffffffff, 2000)):
            lib.xo_irq_rate(asked)
            self.assertEqual(lib.xo_irq_hz(), kept, asked)
            self.assertTrue(0 < lib.xo_irq_reload(0) <= 49875000 // 10)

    def test_a_thread_only_stops_while_its_timer_is_still_to_come(self):
        may = self.lib.xo_irq_may_pause
        self.assertEqual([may(v) for v in (2001, 49875, 498750, 0x7fffffff)], [1, 1, 1, 1])
        # About to pass zero, at zero, or already past it: the thread must not stop,
        # nothing would wake it before the decrementer has gone all the way round.
        self.assertEqual([may(v) for v in (2000, 1, 0, 0xffffffff, 0xfffffc18, 0x80000000)], [0] * 6)

    def test_wake_ups_are_counted_and_the_first_one_is_kept(self):
        lib = self.lib
        lib.xo_irq_reset()
        srr0 = ctypes.c_uint32(7)
        self.assertEqual((lib.xo_irq_wakes(2), lib.xo_irq_wake_first(2, ctypes.byref(srr0)), srr0.value), (0, 0, 0))
        lib.xo_irq_woken(2, 0x00101234, 0x00180000 | 0x1000)
        lib.xo_irq_woken(2, 0x00105678, 0x00200000 | 0x1000)
        lib.xo_irq_woken(4, 0x00100000, 0x00180000)
        self.assertEqual((lib.xo_irq_wakes(2), lib.xo_irq_wakes(4), lib.xo_irq_wakes(1)), (2, 1, 0))
        self.assertEqual(lib.xo_irq_wake_first(2, ctypes.byref(srr0)), 0x00181000)
        self.assertEqual(srr0.value, 0x00101234)
        self.assertEqual(lib.xo_irq_wake_last(2) & 0x00380000, 0x00200000)     # A device, the second time.
        self.assertEqual(lib.xo_irq_wake_last(4) & 0x00380000, 0x00180000)     # The thread's timer.
        self.assertEqual((lib.xo_irq_wakes(8), lib.xo_irq_wake_last(99), lib.xo_irq_wake_first(8, None)), (0, 0, 0))
        self.assertEqual(lib.xo_irq_ticks(2), 0)                    # A wake-up is not a tick.
        lib.xo_irq_reset()
        self.assertEqual(lib.xo_irq_wakes(2), 0)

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
        # M125: in the Workshop now (it left Multimédia); it stays there, again and again.
        self.to_workshop("ESSAI DU SON")
        self.assertEqual(self.press(A), SOUND)
        self.assertEqual(self.lib.xo_menu_screen(), WORKSHOP)
        self.assertEqual(self.press(A), SOUND)                      # Can be repeated at will.
        self.assertIn("> ESSAI DU SON", self.lines())

    def test_the_chip_for_the_interface_is_asked_first(self):
        # M127: the Workshop's row opens a question; B goes back; A asks the caller, back to the Workshop.
        self.to_workshop("LA PUCE POUR L'INTERFACE (ESSAI)")
        self.assertEqual(self.press(A), NONE)
        self.assertEqual(self.lines()[0], "ESSAYER LA PUCE POUR L'INTERFACE ?")
        self.assertEqual(self.lines()[-1], "A : ESSAYER     B : ANNULER")
        self.assertEqual(self.press(B), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), WORKSHOP)
        self.assertEqual(self.press(A), NONE)
        self.assertEqual(self.press(A), 67)                         # XO_ACTION_CHIP_UI
        self.assertEqual(self.lib.xo_menu_screen(), WORKSHOP)

    def test_advanced_and_its_lights(self):
        # M129: Réglages › Avancé › Voyants (essai); A gives the caller the row, the page stays; B goes back.
        self.goto("AVANCE")
        self.assertEqual(self.press(A), NONE)
        self.assertEqual(self.lines()[0], "AVANCE")
        self.assertIn("> VOYANTS (ESSAI)", self.lines())
        self.assertEqual(self.press(A), NONE)
        self.assertEqual(self.lines()[0], "VOYANTS (ESSAI)")
        self.assertIn("> QUATRE LUMIERES : COMME LA CONSOLE", self.lines())
        self.assertEqual(self.lines()[-1], "CROIX : CHOISIR   A : ESSAYER   B : RETOUR")
        self.assertEqual(self.press(A), 69)                         # XO_ACTION_LEDS
        self.assertEqual(self.lib.xo_menu_led_choice(), 0)
        self.press(DOWN)
        self.assertIn("> QUATRE LUMIERES : ALLUMEES", self.lines())
        self.assertEqual(self.press(A), 69)
        self.assertEqual(self.lib.xo_menu_led_choice(), 1)
        self.press(UP)
        self.press(UP)
        self.assertIn("> LUMIERE CENTRALE : ETEINTE", self.lines())
        self.assertEqual(self.press(A), 69)
        self.assertEqual(self.lib.xo_menu_led_choice(), 10)
        self.assertEqual(self.press(B), NONE)
        self.assertEqual(self.lines()[0], "AVANCE")
        self.assertEqual(self.press(B), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), MAIN)

    def test_the_backup_is_warned_first_and_never_read_from_the_pc(self):
        # M130: Avancé's second row opens the warning; B goes back to Avancé; A asks the caller (70), whose page
        # follows; both pages are private (the PC's TEXTE command refuses them).
        self.goto("AVANCE")
        self.assertEqual(self.press(A), NONE)
        self.press(DOWN)
        self.assertIn("> SAUVEGARDE DES CLES ET DE LA NAND", self.lines())
        self.assertEqual(self.lib.xo_menu_private(), 0)
        self.assertEqual(self.press(A), NONE)
        self.assertEqual(self.lines()[0], "SAUVEGARDER LES CLES ET LA NAND ?")
        self.assertEqual(self.lines()[-1], "A : SAUVEGARDER     B : ANNULER")
        self.assertEqual(self.lib.xo_menu_private(), 1)
        self.assertEqual(self.press(B), NONE)
        self.assertEqual(self.lines()[0], "AVANCE")
        self.assertEqual(self.press(A), NONE)
        self.assertEqual(self.press(A), 70)                         # XO_ACTION_BACKUP
        self.assertEqual(self.lib.xo_menu_private(), 1)
        self.assertEqual(self.press(B), NONE)
        self.assertEqual(self.lines()[0], "AVANCE")
        self.assertEqual(self.lib.xo_menu_private(), 0)

    def test_the_drive_by_interrupt_is_asked_first(self):
        # M128: the Workshop's row opens a question; B goes back; A asks the caller, back to the Workshop.
        self.to_workshop("LE LECTEUR PAR INTERRUPTION (ESSAI)")
        self.assertEqual(self.press(A), NONE)
        self.assertEqual(self.lines()[0], "ESSAYER LE LECTEUR PAR INTERRUPTION ?")
        self.assertEqual(self.lines()[-1], "A : ESSAYER     B : ANNULER")
        self.assertEqual(self.press(B), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), WORKSHOP)
        self.assertEqual(self.press(A), NONE)
        self.assertEqual(self.press(A), 68)                         # XO_ACTION_DISC_IRQ
        self.assertEqual(self.lib.xo_menu_screen(), WORKSHOP)

    def test_multimedia_opens_the_hard_disks_folders(self):
        # M125: "dans l'onglet multimedia ils faut les 3 dossiers du hdd plus cd et cle usb et enlever essais du son".
        self.press(RB)
        self.press(RB)
        self.assertEqual(self.lib.xo_menu_section(), 2)
        self.assertEqual([l[2:] for l in self.lines()[2:7]], ["IMAGES DU DISQUE DUR", "MUSIQUE DU DISQUE DUR",
                                                              "VIDEOS DU DISQUE DUR", "CD ET DVD", "FICHIERS DE LA CLE USB"])
        labels = [self.lib.xo_menu_entry_label(2, i).decode("latin-1") for i in range(5)]
        self.assertEqual(labels, ["Images", "Musique", "Vidéos", "CD et DVD", "Clé USB"])
        self.assertEqual(self.press(A), NONE)                       # No hard disk here: its problem, then B.
        self.assertEqual(self.lib.xo_menu_screen(), FILES)
        self.assertEqual(self.press(B), NONE)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_section(), self.lib.xo_menu_selection()), (MAIN, 2, 0))

    def test_b_goes_straight_back_to_the_section(self):
        # M125: "quand on rentre dans les écrans ... et qu'on appuie sur B pour retour on ne revient pas au menu
        # tout de suite, idem pour réseau et d'autres aussi". Every card that opens a page: A, then one B.
        settings = {"FOND ANIME", "ANIMATIONS DES PAGES", "COULEUR DE L'INTERFACE", "VEILLE"}
        opened = 0
        for section in range(7):
            for entry in range(self.lib.xo_menu_entries(section)):
                self.lib.xo_menu_start(ctypes.byref(self.info))
                while self.lib.xo_menu_section() != section:
                    self.press(RB)
                for _ in range(entry):
                    self.press(DOWN)
                text = [l[2:] for l in self.lines() if l.startswith("> ")][0]
                if text.split(" : ")[0] in settings or text in ("PROGRAMMES", "ESSAI DE LA MANETTE") or text.startswith("LANCER "):
                    continue                                        # A setting, the programs' section, the pad's test.
                self.press(A)
                if self.lib.xo_menu_screen() == MAIN:
                    continue
                opened += 1
                self.press(B)
                self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_section(), self.lib.xo_menu_selection()),
                                 (MAIN, section, entry), text)
        self.assertGreaterEqual(opened, 18)
        # From the Workshop's pages, B goes back one page at a time, as before.
        self.to_workshop("INFORMATIONS ET ESSAIS")
        self.press(A)
        self.press(X)                                               # The hardware's page.
        self.assertEqual(self.press(RB), 50)                       # XO_ACTION_NET_PAGE: the network's page from there.
        self.assertEqual(self.press(B), 16)                        # XO_ACTION_HARDWARE: back to the hardware's page.

    def test_the_interfaces_colour_and_rest(self):
        # M125: Réglages, Couleur and Veille; each A changes it and asks the caller to keep it.
        self.lib.xo_menu_set_look(0, 0)
        self.goto("COULEUR DE L'INTERFACE")
        self.assertIn("> COULEUR DE L'INTERFACE : VIOLET", self.lines())
        for colour, label in (("BLEU", "Bleu"), ("VERT", "Vert"), ("ORANGE", "Orange"), ("ROSE", "Rose"), ("VIOLET", "Violet")):
            self.assertEqual(self.press(A), 65)                     # XO_ACTION_SETTINGS
            self.assertIn("> COULEUR DE L'INTERFACE : " + colour, self.lines())
            self.assertEqual(self.lib.xo_menu_entry_detail(5, 2).decode("latin-1"), label)
        self.goto("VEILLE")
        for text, minutes in (("15 MIN", 15), ("JAMAIS", 0), ("5 MIN", 5)):
            self.assertEqual(self.press(A), 65)
            self.assertIn("> VEILLE : " + text, self.lines())
            self.assertEqual(self.lib.xo_menu_rest_minutes(), minutes)
        self.lib.xo_menu_set_look(9, 9)                             # Out of range: the start's values.
        self.assertEqual((self.lib.xo_menu_accent(), self.lib.xo_menu_rest()), (0, 0))

    def test_a_press_that_woke_the_screen_does_nothing(self):
        # M125: the caller takes the press that ends the rest as seen (xo_menu_hold); it does nothing then.
        held = PadState(1, A, 0, 0, 0, 0, 0, 0)
        self.lib.xo_menu_hold(ctypes.byref(held))
        self.assertEqual(self.lib.xo_menu_input(ctypes.byref(held)), NONE)
        self.assertEqual(self.lib.xo_menu_screen(), MAIN)
        released = PadState(1, 0, 0, 0, 0, 0, 0, 0)
        self.assertEqual(self.lib.xo_menu_input(ctypes.byref(released)), NONE)
        self.assertEqual(self.press(A), NONE)                       # Released, then pressed again: it acts.
        self.assertEqual(self.lib.xo_menu_screen(), FILES)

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
        self.assertEqual(len(self.lines()), 8)                      # M124: Accueil, five entries.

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
        # The receiver is asked who is there as soon as it is taken, as libxenon's
        # usbctrl_poll does: a pad already linked is announced again (it was not on
        # the console, after the receiver had been found a second time).
        asked = (1, bytes([0, 0, 0, 0x40]) + bytes(8))
        first = [s for s in device.sent if s[0] == 1]               # V1.14.0: its other places are asked too.
        self.assertEqual(first, [asked])
        self.assertEqual(sorted(s for s in device.sent if s[0] != 1), [(n, asked[1]) for n in (3, 5, 7)])
        self.lib.xo_usb_pad_led()
        self.lib.xo_usb_pad_led()                                   # Second one: still busy, dropped.
        self.sim.delay(3)
        self.assertEqual([s for s in device.sent if s[0] == 1], [asked, (1, bytes([0, 0, 8, 0x42]) + bytes(8))])
        for _ in range(5):
            self.lib.xo_usb_pad_led()
            self.sim.delay(2)
        self.assertEqual(len([s for s in device.sent if s[0] == 1]), 7)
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

"""V1.28.0 (the user's requests of 8 December 2026: "l'onglet Réseau me dérange : ses paramètres devraient se
trouver dans Réglages › Réseau", "il faut revoir tout l'onglet Réglages avec des sous-menus (Réseau, Affichage,
Son, Paramètres linguistiques, Personnalisation, etc.)", "dans l'onglet Multimédia, en dessous de Images,
Musique et Vidéos, il faudrait noter Disque dur, ou alors que ça scanne le hdd et les usb, puis le dossier
correspondant"), against the kernel's own menu and browser built for the PC:

- seven sections, Réseau no longer one of them; Réglages: six sub-menus, the Workshop and Avancé;
- each sub-menu: its rows and values, A opens or changes, what it opens comes back to it, B to its card;
- Multimédia: each of Images, Musique, Vidéos looked for on the hard disk and on the key (the key's own names),
  a choice when both have it, the place opened; nothing written anywhere."""
import ctypes
import os
from pathlib import Path
import re
import unittest

from fat_image import FatImage
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, MenuInfo, PadState, load_renderer,
                          screen_text, snapshot)
from usb_sim import OHCI, Simulator, UsbKey

ROOT = Path(__file__).resolve().parents[1]
HEADER = (ROOT / "include/menu.h").read_text(encoding="utf-8")
MAIN_C = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
UP, DOWN, A, B, LB, RB = 0x0001, 0x0002, 0x1000, 0x2000, 0x0100, 0x0200
RIGHT = 0x0008                          # V1.51.1: the next card; DOWN, the row of cards below.


def number(enum_start, name):
    body = HEADER[HEADER.index(enum_start):]
    names = re.findall(r"\bXO_[A-Z0-9_]+\b", re.sub(r"/\*.*?\*/", "", body[:body.index("};")], flags=re.S))
    return names.index(name)


SCREEN = lambda name: number("enum { XO_MENU_MAIN", name)
ACTION = lambda name: number("enum { XO_ACTION_NONE", name)
GROUPS = [("RESEAU", ["ETAT DU RESEAU", "INTERNET AU DEMARRAGE : OUI", "RESEAUX WIFI", "OUBLIER LES RESEAUX WIFI",
                      "LECTEUR RESEAU (NAS)"]),
          # V1.29.0: Internet au démarrage; V1.35.0: the Wi-Fi module's trial and the sub-menu Son gone;
          # V1.36.0: the network drive's own sub-menu, opened from there.
          ("AFFICHAGE", ["RESOLUTION : 720P", "VEILLE : 5 MIN"]),
          ("PERSONNALISATION", ["FOND ANIME : LES DEUX", "ANIMATIONS DES PAGES : OUI", "COULEUR DE L'INTERFACE : VIOLET",
                                "THEME : CLASSIQUE",                                # V1.52.0.
                                "MESURES DANS LA BARRE DU HAUT : OUI", "OUBLIER CE QUI A ETE LANCE",      # V1.78.0.
                                "FICHIERS SYSTEME : CACHES"]),                      # V1.86.0.
          ("LANGUE ET REGION", ["LANGUE DE L'INTERFACE : FRANCAIS", "FUSEAU HORAIRE : PARIS, BRUXELLES (UTC+1)",
                                "LANGUE DU CLAVIER : AZERTY FRANCE",                     # V1.30.0.
                                "LIEU DE LA METEO : AUCUN", "DEGRES : CELSIUS"]),        # V1.78.0.
          ("MANETTE, CLAVIER ET SOURIS", ["ESSAI DE LA MANETTE", "ESSAI DU CLAVIER", "VITESSE DE LA SOURIS : NORMALE",
                                          "BOUTON PRINCIPAL DE LA SOURIS : GAUCHE"]),
          ("SON", ["SONS DU MENU : DOUX", "SON DU DEMARRAGE : OUI", "TITRES DES CD (INTERNET) : OUI"])]         # V1.78.0: the interface's own sounds.


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class Base(unittest.TestCase):
    TREE = {"A.TXT": b"x"}

    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        s, c = snapshot(1280, 720, 1280), Config()
        self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c))
        self.buf = (ctypes.c_uint32 * (c.bytes // 4))()
        self.lib.xo_console_init(ctypes.byref(c), self.buf, c.bytes, BACKGROUND)
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write), DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        self.image = FatImage(self.TREE)
        self.key = UsbKey(self.image)
        self.sim.devices[OHCI[1]].plug(1, self.key)
        self.lib.xo_usb_start()
        self.lib.xo_usb_poll()
        self.lib.xo_menu_set_settings(0, 1)
        self.lib.xo_menu_set_look(0, 0)
        self.lib.xo_menu_set_resolution(0, 0)
        self.lib.xo_menu_start(ctypes.byref(MenuInfo(0, 0x1000, 0, c)))

    def press(self, buttons):
        state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
        action = self.lib.xo_menu_input(ctypes.byref(state))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))
        return action

    def lines(self):
        return [line for line in screen_text(self.lib)[:-1] if line]

    def rows(self):
        return [l[2:] for l in self.lines() if l.startswith(("> ", "  "))]

    def section(self, index):
        while self.lib.xo_menu_section() != index:
            self.press(RB)


class SettingsTests(Base):
    def test_seven_sections_and_reseau_inside_reglages(self):
        names = [self.lib.xo_menu_section_label(s).decode("latin-1") for s in range(7)]
        self.assertEqual(names, ["Accueil", "Programmes", "Jeux", "Multim\xe9dia", "Fichiers", "R\xe9glages", "Syst\xe8me"])
        self.assertNotIn("XO_MENU_SECTION_NETWORK", HEADER)
        self.section(5)
        self.assertEqual(self.rows(), [g for g, _ in GROUPS] + ["AVANCE", "EMULATEURS"])    # V1.35.0: no Workshop; V1.72.0; V1.78.0: Son.
        self.assertEqual([self.lib.xo_menu_entry_label(5, i).decode("latin-1") for i in range(7)],
                         ["R\xe9seau", "Affichage", "Personnalisation", "Langue et r\xe9gion", "Manette", "Son", "Avanc\xe9"])

    def test_each_sub_menu_and_back_to_its_card(self):
        self.section(5)
        for card, (name, rows) in enumerate(GROUPS):
            with self.subTest(name):
                self.assertEqual(self.press(A), 0)
                self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_GROUP"))
                self.assertEqual(self.lines()[0], name)
                self.assertEqual(self.rows(), rows)
                self.assertEqual(self.lines()[-1], "CROIX : CHOISIR   A : OUVRIR   LB RB : SOUS-MENU   B : RETOUR")   # V1.78.0.
                for _ in range(len(rows)):                           # Round, one by one.
                    self.press(DOWN)
                self.assertTrue(self.lines()[1].startswith("> "))
                self.press(UP)
                self.assertTrue(self.lines()[len(rows)].startswith("> "))
                self.assertEqual(self.press(B), 0)
                self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_section(), self.lib.xo_menu_selection()),
                                 (SCREEN("XO_MENU_MAIN"), 5, card))
                self.press(RIGHT)                                    # V1.51.1: the next card (DOWN: the row below).

    def open_group(self, card):
        self.section(5)
        for _ in range(card):
            self.press(RIGHT)                                       # V1.51.1: card after card.
        self.press(A)

    def test_a_setting_changes_and_stays_in_its_sub_menu(self):
        self.open_group(2)                                           # Personnalisation.
        self.assertEqual(self.press(A), ACTION("XO_ACTION_SETTINGS"))
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_GROUP"))
        self.assertIn("> FOND ANIME : VAGUES", self.lines())
        self.press(DOWN)
        self.press(DOWN)
        self.assertEqual(self.press(A), ACTION("XO_ACTION_SETTINGS"))
        self.assertIn("> COULEUR DE L'INTERFACE : BLEU", self.lines())
        self.assertEqual(self.lib.xo_menu_accent(), 1)

    def test_what_a_sub_menu_opens_comes_back_to_it(self):
        for card, row, screen in ((0, 0, "XO_MENU_NETWORK"), (0, 3, "XO_MENU_ASK_FORGET"), (1, 0, "XO_MENU_RESOLUTION"),
                                  (4, 1, "XO_MENU_KEYBOARD")):
            with self.subTest(screen):
                self.lib.xo_menu_start(ctypes.byref(MenuInfo(0, 0x1000, 0, Config())))
                self.open_group(card)
                for _ in range(row):
                    self.press(DOWN)
                self.press(A)
                self.assertEqual(self.lib.xo_menu_screen(), SCREEN(screen))
                self.press(B)
                self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_GROUP"))
                self.assertTrue(self.lines()[1 + row].startswith("> "), self.lines())
                self.press(B)
                self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_selection()), (0, card))

    def test_the_language(self):
        self.open_group(3)                                           # V1.35.0: the fourth card now.
        self.assertEqual(self.rows()[0], "LANGUE DE L'INTERFACE : FRANCAIS")      # V1.30.0: Langue et région.
        self.assertIn("AUTRES LANGUES : LEURS FICHIERS DANS APP\\LANGUES, SUR LA CLE.", self.lines())   # V1.51.0.
        self.assertEqual(self.press(A), 0)                           # The only one: nothing changes.
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_GROUP"))

    def test_the_wifi_card_of_accueil_comes_back_to_accueil(self):
        self.press(DOWN)
        self.press(DOWN)                                             # Accueil, Wi-Fi.
        self.assertEqual(self.lines()[4], "> RESEAUX WIFI")
        self.press(A)
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_ASK_SCAN"))
        self.press(B)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_section(), self.lib.xo_menu_selection()), (0, 0, 2))


class MediaTests(Base):
    TREE = {"Pictures": {"vacances.png": b"png"}, "Audio": {"chanson.mp3": b"mp3"}, "A.TXT": b"x"}

    def test_where_each_kind_is_on_the_key(self):
        self.assertEqual([self.lib.xo_files_media_places(k) for k in range(3)], [2, 2, 0])   # No hard disk here.
        self.assertEqual(self.lib.xo_files_media_places(9), 0)

    def test_the_keys_folder_opened(self):
        self.lib.xo_menu_files()
        self.assertEqual(self.lib.xo_files_open_media(0, 2), 1)
        self.assertIn("vacances.png", " ".join(self.lines()))
        self.assertEqual(self.press(B), 0)                           # B there leaves the browser.
        self.assertEqual(self.lib.xo_menu_screen(), 0)
        self.lib.xo_menu_files()
        self.assertEqual(self.lib.xo_files_open_media(2, 2), 0)      # No video folder on the key: its root.
        self.assertIn("Pictures", " ".join(self.lines()))

    def test_no_hard_disk_says_so(self):
        self.lib.xo_menu_files()
        self.assertEqual(self.lib.xo_files_open_media(2, 1), 0)
        self.assertIn("PAS DE DISQUE DUR INTERNE", " ".join(self.lines()))   # tests/test_hdd_write.py: on a disk.

    def test_nothing_written(self):
        for k in range(3):
            self.lib.xo_files_media_places(k)
            self.lib.xo_files_open_media(k, 2)
        self.assertEqual(self.key.written, [])
        self.assertNotIn(0x2A, [op for op in self.key.opcodes])      # Never a WRITE (10).


class FormTests(unittest.TestCase):
    def test_the_caller_looks_then_asks_or_opens(self):
        body = MAIN_C[MAIN_C.index("        } else if (action == XO_ACTION_MEDIA_PLACES) {"):]
        body = body[:body.index("        } else if (action == XO_ACTION_MEDIA_OPEN) {")]
        marks = ["u32 kind = xo_menu_media_kind(), places = xo_files_media_places(kind);",
                 "if (places == (XO_MEDIA_HARD | XO_MEDIA_KEY)) {", "xo_menu_media_choice(places);",
                 "xo_files_open_media(kind, places == XO_MEDIA_KEY ? XO_MEDIA_KEY : XO_MEDIA_HARD);"]
        at = [body.index(m) for m in marks]
        self.assertEqual(at, sorted(at))
        self.assertIn("xo_files_open_media(xo_menu_media_kind(), xo_menu_media_place());", MAIN_C)


if __name__ == "__main__":
    unittest.main()

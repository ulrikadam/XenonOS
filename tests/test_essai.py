"""scripts/essai.py, the trials played from the PC (docs/ESSAIS-A-DISTANCE.md),
against a fake console that answers like the kernel's menu: the pages of
Informations, Matériel, Processeur, Mémoire and Alimentation, the two
confirmation screens, a program in front. What is checked is the script's
own logic and its rules, which no trial file can change; the real console
and its network are not involved.
"""
import json
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import essai  # noqa: E402

MAIN_ITEMS = ["ESSAI DE LA MANETTE", "INFORMATIONS", "ESSAI DE L'ECRAN D'ERREUR", "FICHIERS DE LA CLE USB",
              "FICHIERS DU DISQUE", "FICHIERS DU DISQUE DUR", "ESSAI DU SON", "ESSAI DU MODULE WIFI", "RESEAUX WIFI",
              "ESSAI DU CLAVIER", "OUBLIER LES RESEAUX WIFI", "ESSAI DES COEURS", "ETEINDRE LA CONSOLE"]


class FakeConsole:
    def __init__(self, start="MAIN", kernel="M77", timer=100, move_at_read=None, private=False, scrolled=False):
        self.page, self.kernel, self.timer, self.scrolled = start, kernel, timer, scrolled
        self.selection, self.reads, self.move_at_read, self.private = 0, 0, move_at_read, private
        self.now, self.lines, self.sequence, self.pending = 0.0, [], 0, []
        self.presses, self.off, self.power_tried = [], False, False

    # ---- what the script uses
    def clock(self):
        return self.now

    def pump(self, seconds):
        self.now += seconds
        for when, line in [item for item in self.pending if item[0] <= self.now]:
            self.pending.remove((when, line))
            self.log(line)

    def read_screen(self):
        self.reads += 1
        if self.off:
            return essai.Screen({})
        if self.private:
            return essai.Screen({}, private=True)
        if self.move_at_read == self.reads:           # The user at the pad meanwhile.
            self.selection = MAIN_ITEMS.index("ETEINDRE LA CONSOLE")
        return essai.Screen(dict(enumerate(self.rows())))

    def press(self, button):
        if self.off:
            return False
        self.presses.append(button)
        self.act(button)
        self.pump(0.6)
        return True

    # ---- the fake menu
    def log(self, line, later=0.0):
        if later:
            self.pending.append((self.now + later, line))
            return
        self.sequence += 1
        self.lines.append((self.sequence, line))

    def rows(self):
        title = "XENONOS " + self.kernel
        if self.page == "MAIN":
            menu = [title, ""] + [("> " if i == self.selection else "  ") + item for i, item in enumerate(MAIN_ITEMS)] \
                + ["", "CROIX OU STICK GAUCHE : CHOISIR     A : VALIDER"]
            if self.scrolled:                           # As seen on the console at power-on (M77, 2026-12-02).
                return menu[7:] + ["ALLUME LA MANETTE (BOUTON GUIDE)", "USB1 PORT 4 : APPAREIL PLEINE VITESSE",
                                   "MANETTE CONNECTEE"]
            return menu
        if self.page == "OFF?":
            return ["ETEINDRE LA CONSOLE", "", "LA CONSOLE VA S'ETEINDRE.", "", "A : ETEINDRE     B : ANNULER"]
        if self.page == "INFO":
            return [title, "", "TEST MEMOIRE OK", "", "X : MATERIEL   Y : REPOS DES FILS   B : RETOUR AU MENU"]
        if self.page == "HARDWARE":
            return ["MATERIEL DE LA CONSOLE", "", "PROCESSEUR 00710800",
                    "", "X : MEMOIRE   Y : PROCESSEUR   BACK : ALIMENTATION   B : RETOUR"]
        if self.page == "PROCESSOR":
            return ["PROCESSEUR : MINUTERIE ET SOMMEIL", "", "INTERRUPTIONS EN UNE SECONDE : %d" % self.timer,
                    "", "X : MESURER   LB : SIGNAL   B : RETOUR"]
        if self.page == "BRIDGE":
            orient = ("ORIENTATION (Y) : AVANT 01C00488 RELUE 01C00188 REMISE 01C00488"
                      if getattr(self, "oriented", False) else "ORIENTATION (Y) : PAS ESSAYEE")
            disk = ("DISQUE DUR (LB) : 130A 50  1320 02  A DEMANDE : NON"
                    if getattr(self, "disk_looked", False) else "DISQUE DUR (LB) : PAS REGARDE")
            if getattr(self, "disk_served", False):
                disk = "DISQUE DUR (RB) : 9 INTERRUPTIONS POUR 9 COMMANDES"
            return ["PONT : LES LIGNES DES APPAREILS ET LEURS ESSAIS", "LIGNE  2  DISQUE DUR        01C00488  NUMERO 20",
                    "HORLOGE (A) : PAS ESSAYEE", orient, disk,
                    "X : RELIRE A : HORLOGE Y : LIGNE 2 LB/RB : DISQUE B : RETOUR"]
        if self.page == "MEMORY":
            return ["MEMOIRE DE LA CONSOLE", "", "NOYAU : 2018 KO DE LIBRES, INTACTS", "", "B : RETOUR"]
        if self.page == "POWER":
            lines = ["PAR INTERRUPTION (A) : PAS ESSAYE"] if not self.power_tried else \
                ["PAR INTERRUPTION (A) : 12 EN 10 SECONDES, 5 MESSAGES LUS", "  ACQUITTEES 6, SANS MESSAGE 7, HORLOGE 1"]
            serve = getattr(self, "serve", None)
            if serve is None:
                lines.append("EN CONTINU (Y) : ARRET")
            elif serve == "on":
                lines += ["EN CONTINU (Y) : MARCHE DEPUIS 3 S", "  DEMANDES 6  ACQUITTEES 6  MESSAGES 5  DOUBLES 0"]
            else:
                lines += ["EN CONTINU (Y) : ARRET (A LA DEMANDE) APRES 21 S",
                          "  DEMANDES 6  ACQUITTEES 6  MESSAGES 5  DOUBLES 0"]
            disk = getattr(self, "hdd", None)
            lines.append("DISQUE DUR (LB) : RELIE, 0 INTERRUPTIONS" if disk == "on"
                         else "DISQUE DUR (LB) : RELIE AU DEMARRAGE, 1 INTERRUPTIONS" if disk == "boot"
                         else "DISQUE DUR (LB) : PAS RELIE (37 LA DERNIERE FOIS)" if disk == "off" else "DISQUE DUR (LB) : PAS RELIE")
            return ["CONTROLEUR D'ALIMENTATION", ""] + lines + ["", "X : RELIRE A : ESSAI Y : CONTINU LB : DISQUE B : RETOUR"]
        if self.page == "PROGRAM":
            return ["TACHES", "", "Y : UNE TACHE   X : TOUTES   START : FIN"]
        raise AssertionError(self.page)

    def act(self, button):
        page = self.page
        if page == "MAIN":
            if button in ("BAS", "HAUT"):
                self.scrolled = False                   # Drawn again: the messages go.
            if button == "BAS":
                self.selection = (self.selection + 1) % len(MAIN_ITEMS)
            elif button == "HAUT":
                self.selection = (self.selection - 1) % len(MAIN_ITEMS)
            elif button == "A" and MAIN_ITEMS[self.selection] == "INFORMATIONS":
                self.page = "INFO"
            elif button == "A" and MAIN_ITEMS[self.selection] == "ETEINDRE LA CONSOLE":
                self.page = "OFF?"
        elif page == "OFF?":
            if button == "A":
                self.off = True
            elif button == "B":
                self.page = "MAIN"
        elif page == "INFO":
            self.page = {"X": "HARDWARE", "B": "MAIN"}.get(button, page)
        elif page == "HARDWARE":
            self.page = {"X": "MEMORY", "Y": "PROCESSOR", "BACK": "POWER", "B": "INFO"}.get(button, page)
            if self.page == "PROCESSOR":
                self.log("MINUTERIE : INTERRUPTIONS EN UNE SECONDE %d" % self.timer, later=1.0)
        elif page == "PROCESSOR":
            if button == "X":
                self.log("MINUTERIE : INTERRUPTIONS EN UNE SECONDE %d" % self.timer, later=1.0)
            elif button == "LB":
                self.log("SIGNAL : LE FIL 0 S'ENVOIE 100 SIGNAUX, SEUIL 74 LE TEMPS DE L'ESSAI")
                self.log("SIGNAL : RECUS 100 SUR 100, PERDUS 0, AUCUN 0, DE 0 A 1 MICROSECONDES", later=0.5)
            elif button == "RB":
                self.page = "BRIDGE"
            elif button == "B":
                self.page = "HARDWARE"
        elif page == "BRIDGE":
            if button == "Y":
                self.oriented = True
                self.log("PONT : LA LIGNE DU DISQUE DUR VERS LE FIL 0, PUIS REMISE (RIEN N'ENTRE)")
                self.log("PONT : LIGNE 2 AVANT 01C00488, ECRITE 00800188, RELUE 01C00188, 100 MS APRES 01C00188", later=0.4)
                self.log("PONT : LIGNE 2 REMISE 01C00488 : COMME AVANT", later=0.4)
            elif button == "LB":
                self.disk_looked = True
                self.log("DISQUE DUR : REGARDE (LIGNE 2 VERS LE FIL 0, UNE IDENTIFICATION, RIEN N'ENTRE)")
                self.log("DISQUE DUR : CONTROLE 130A 50 PUIS 50, 1320 02 PUIS 02, IDENTIFICATION 0", later=0.5)
                self.log("DISQUE DUR : LIGNE 2 AVANT 01C00488, VIDEE 00800188, APRES 00800188 : LE DISQUE N'A RIEN DEMANDE",
                         later=0.5)
                self.log("DISQUE DUR : LIGNE 2 REMISE 01C00488 : COMME AVANT", later=0.5)
            elif button == "RB":
                self.disk_served = True
                self.log("DISQUE DUR : SERVI PAR INTERRUPTION LE TEMPS DE 9 COMMANDES (NIVEAU 14, HORLOGE ARRETEE)")
                self.log("DISQUE DUR : 9 COMMANDES (9 REUSSIES), 9 INTERRUPTIONS, HORLOGE 0", later=0.5)
                self.log("DISQUE DUR : PAR COMMANDE 1 1 1 1 1 1 1 1 1, APRES LA DERNIERE 0", later=0.5)
                self.log("DISQUE DUR : LIGNE 2 AVANT 01C00488, A LA FIN 01C00188, REMISE 01C00488 : COMME AVANT", later=0.5)
            elif button == "B":
                self.page = "PROCESSOR"
        elif page == "MEMORY":
            self.page = {"B": "HARDWARE"}.get(button, page)
        elif page == "POWER":
            if button == "A":
                self.log("ALIMENTATION : LE FIL 0 LA LAISSE ENTRER 10 S, ACQUITTEE COMME LINUX (NIVEAU 0)")
                self.log("ALIMENTATION : 12 INTERRUPTIONS EN 10 S, 5 MESSAGES, 7 SANS MESSAGE, HORLOGE 1", later=11)
                self.log("ALIMENTATION : ACQUITTEES 6, ETAT (+50) AVANT 10000000, APRES 00000000", later=11)
                self.power_tried = True
            elif button == "LB" and getattr(self, "serve", None) == "on":
                if getattr(self, "hdd", None) in ("on", "boot"):
                    self.hdd = "off"
                    self.log("DISQUE DUR : EN CONTINU, RENDU COMME AVANT, 37 INTERRUPTIONS")
                else:
                    self.hdd = "on"
                    self.log("DISQUE DUR : EN CONTINU, RELIE, 0 INTERRUPTIONS")
            elif button == "Y" and getattr(self, "serve", None) != "on":
                self.serve = "on"
                self.log("ALIMENTATION : EN CONTINU, MARCHE (NIVEAU 0, HORLOGE ARRETEE)")
            elif button == "Y":
                self.serve = "off"
                self.log("ALIMENTATION : EN CONTINU, ARRET (A LA DEMANDE) APRES 21 S, HORLOGE 0")
                self.log("ALIMENTATION : CONTINU, DEMANDES 6, ACQUITTEES 6, MESSAGES 5, DOUBLES 0")
            elif button == "B":
                self.page = "HARDWARE"


def trial_file(name):
    return essai.load(str(ROOT / "scripts/essais" / name))


def play(console, trial, kernel="M77"):
    said = []
    runner = essai.Runner(console, trial, kernel, out=said.append)
    return runner.run(), said, runner


def inline(*steps):
    return {"titre": "essai du test", "etapes": list(steps)}


class TrialTests(unittest.TestCase):
    def test_the_health_check(self):
        console = FakeConsole()
        code, said, _ = play(console, trial_file("sante.json"))
        self.assertEqual(code, 0, said)
        self.assertEqual(console.presses, ["BAS", "A", "X", "Y", "LB", "B", "X", "B", "B", "B"])
        self.assertEqual(console.page, "MAIN")
        self.assertIn("ÉTAPE 12 : à l'écran « NOYAU : 2018 KO DE LIBRES, INTACTS »", said)
        self.assertEqual(said[-1], "RÉSULTAT : RÉUSSI, 10 APPUI(S)")

    def test_the_power_controller_trial(self):
        console = FakeConsole()
        code, said, _ = play(console, trial_file("alimentation.json"))
        self.assertEqual(code, 0, said)
        self.assertIn("BACK", console.presses)
        self.assertTrue(any("À FAIRE PAR L'UTILISATEUR" in line for line in said))
        self.assertTrue(any("ACQUITTEES 6" in line for line in said))
        self.assertEqual(console.page, "MAIN")

    def test_the_switch_of_m78(self):
        console = FakeConsole(kernel="M78")
        code, said, _ = play(console, trial_file("continu.json"), kernel="M78")
        self.assertEqual(code, 0, said)
        self.assertEqual(console.presses.count("Y"), 2)
        self.assertEqual((console.serve, console.page), ("off", "MAIN"))

    def test_after_a_power_on_of_m79(self):
        console = FakeConsole(kernel="M79")
        console.serve = "on"                                  # Switched on by itself at power-on.
        code, said, _ = play(console, trial_file("demarrage.json"), kernel="M79")
        self.assertEqual(code, 0, said)
        self.assertNotIn("Y", console.presses)                # Looked at, never touched.
        self.assertEqual((console.serve, console.page), ("on", "MAIN"))
        console = FakeConsole(kernel="M79")                   # Not on: the trial says so and stops.
        code, said, _ = play(console, trial_file("demarrage.json"), kernel="M79")
        self.assertEqual(code, 1, said)

    def test_the_bridge_of_m80(self):
        console = FakeConsole(kernel="M80")
        code, said, _ = play(console, trial_file("pont.json"), kernel="M80")
        self.assertEqual(code, 0, said)
        self.assertEqual(console.presses.count("Y"), 2)        # Processor page from Matériel, then the bridge's.
        self.assertEqual(console.page, "MAIN")

    def test_the_hard_disk_looked_at_in_m81(self):
        console = FakeConsole(kernel="M81")
        code, said, _ = play(console, trial_file("disque.json"), kernel="M81")
        self.assertEqual(code, 0, said)
        self.assertEqual(console.presses.count("LB"), 1)
        self.assertEqual(console.page, "MAIN")

    def test_the_hard_disk_served_in_m82(self):
        console = FakeConsole(kernel="M82")
        code, said, _ = play(console, trial_file("disque-irq.json"), kernel="M82")
        self.assertEqual(code, 0, said)
        self.assertEqual(console.presses.count("RB"), 2)      # To the bridge's page, then its trial.
        self.assertEqual(console.page, "MAIN")

    def test_the_disk_joined_in_m84(self):
        console = FakeConsole(kernel="M84")
        console.serve = "on"
        code, said, _ = play(console, trial_file("disque-continu-marche.json"), kernel="M84")
        self.assertEqual((code, console.hdd, console.page), (0, "on", "MAIN"), said)
        code, said, _ = play(console, trial_file("disque-continu-arret.json"), kernel="M84")
        self.assertEqual((code, console.hdd, console.page), (0, "off", "MAIN"), said)
        self.assertEqual(console.presses.count("LB"), 2)

    def test_the_disk_joined_at_power_on_in_m85(self):
        console = FakeConsole(kernel="M85")
        console.serve, console.hdd = "on", "boot"
        code, said, _ = play(console, trial_file("disque-demarrage.json"), kernel="M85")
        self.assertEqual((code, console.hdd, console.page), (0, "boot", "MAIN"), said)
        self.assertNotIn("LB", console.presses)                # Only looked at.
        code, said, _ = play(console, trial_file("disque-continu-arret.json"), kernel="M85")
        self.assertEqual((code, console.hdd, console.page), (0, "off", "MAIN"), said)
        self.assertEqual(console.presses.count("LB"), 1)

    def test_the_m84_trial_stops_when_already_joined(self):
        console = FakeConsole(kernel="M85")
        console.serve, console.hdd = "on", "boot"
        code, said, _ = play(console, trial_file("disque-continu-marche.json"), kernel="M85")
        self.assertNotEqual(code, 0, said)
        self.assertNotIn("LB", console.presses)

    def test_a_surprise_stops_everything(self):
        console = FakeConsole(timer=99)
        code, said, _ = play(console, trial_file("sante.json"))
        self.assertEqual(code, 1)
        self.assertEqual(console.presses, ["BAS", "A", "X", "Y"])       # Nothing after the step that failed.
        self.assertTrue(said[-2].startswith("SURPRISE : pas de ligne"), said)

    def test_a_main_menu_pushed_up_at_power_on(self):
        """The messages written under the menu at power-on push its top off the
        screen: BAS then HAUT draw it again, the cursor where it was."""
        console = FakeConsole(scrolled=True)
        code, said, _ = play(console, trial_file("sante.json"))
        self.assertEqual(code, 0, said)
        self.assertEqual(console.presses[:4], ["BAS", "HAUT", "BAS", "A"])
        self.assertIn("MENU PRINCIPAL RECOUVERT PAR DES MESSAGES : BAS PUIS HAUT POUR LE REDESSINER", said)

    def test_only_from_the_main_menu(self):
        console = FakeConsole(start="PROCESSOR")
        code, said, _ = play(console, trial_file("sante.json"))
        self.assertEqual((code, console.presses), (1, []))
        self.assertIn("SURPRISE : l'essai part du menu principal : ce n'est pas lui à l'écran", said)

    def test_only_on_the_kernel_it_was_told(self):
        console = FakeConsole(kernel="M76")
        code, said, _ = play(console, trial_file("sante.json"), kernel="M77")
        self.assertEqual((code, console.presses), (1, []))

    def test_a_private_screen_is_not_read(self):
        console = FakeConsole(private=True)
        code, _, _ = play(console, trial_file("sante.json"))
        self.assertEqual((code, console.presses), (1, []))

    def test_a_console_that_stops_answering(self):
        console = FakeConsole()
        console.off = True
        code, said, _ = play(console, trial_file("sante.json"))
        self.assertEqual((code, console.presses), (1, []))
        self.assertIn("SURPRISE : la console ne répond pas à TEXTE", said)


class RuleTests(unittest.TestCase):
    def test_never_a_on_the_power_off(self):
        console = FakeConsole()
        code, said, _ = play(console, inline({"choisir": "ETEINDRE LA CONSOLE"}, {"appui": "A", "sur": "A : VALIDER"}))
        self.assertEqual(code, 2)
        self.assertNotIn("A", console.presses)
        self.assertFalse(console.off)
        self.assertIn("REFUSÉ, RIEN D'ENVOYÉ : A interdit sur « ETEINDRE LA CONSOLE »", said)

    def test_the_user_at_the_pad_meanwhile(self):
        """The screen is read again just before each press: a cursor moved since is seen."""
        console = FakeConsole(move_at_read=5)                # After the cursor was found on INFORMATIONS.
        code, _, _ = play(console, inline({"choisir": "INFORMATIONS"}, {"appui": "A", "sur": "A : VALIDER"}))
        self.assertEqual(code, 2)
        self.assertEqual(console.presses, ["BAS"])
        self.assertFalse(console.off)

    def test_the_confirmation_screens_take_only_b(self):
        for title in ("ETEINDRE LA CONSOLE", "ESSAI DE L'ECRAN D'ERREUR", "OUBLIER LES RESEAUX WIFI",
                      "ECRIRE SUR LE DISQUE DUR ?"):
            screen = essai.Screen({0: title, 2: "TEXTE", 4: "A : OUI     B : ANNULER"})
            for button in essai.BUTTONS:
                self.assertEqual(essai.judge(screen, button) is None, button == "B", (title, button))

    def test_never_x_nor_y_on_the_hard_disk(self):
        screen = essai.Screen({0: "DISQUE DUR INTERNE (LECTURE SEULE)", 2: "DOSSIER : XENONOS",
                               9: "A : OUVRIR  X : CREER LES DOSSIERS  Y : BONJOUR.TXT  B : RETOUR"})
        self.assertIsNotNone(essai.judge(screen, "Y"))
        self.assertIsNotNone(essai.judge(screen, "X"))
        self.assertIsNone(essai.judge(screen, "B"))
        screen = essai.Screen({0: "FICHIERS DE LA CLE USB", 2: "DOSSIER : RACINE DE LA CLE",
                               9: "A : OUVRIR     Y : COPIER SUR LE DISQUE DUR     B : RETOUR"})
        self.assertIsNotNone(essai.judge(screen, "Y"))
        self.assertIsNone(essai.judge(screen, "BAS"))
        self.assertIsNone(essai.judge(essai.Screen({0: "XENONOS M88", 3: "> INFORMATIONS"}), "Y"))

    def test_never_start_on_the_files_pages(self):
        # M97: START offers to delete or move inside XENONOS.
        for title in ("DISQUE DUR INTERNE (LECTURE SEULE)", "FICHIERS DE LA CLE USB"):
            screen = essai.Screen({0: title, 2: "DOSSIER : XENONOS", 9: "A : OUVRIR     B : RETOUR"})
            self.assertIsNotNone(essai.judge(screen, "START"), title)
            self.assertIsNone(essai.judge(screen, "BAS"), title)
        screen = essai.Screen({0: "ECRIRE SUR LE DISQUE DUR ?", 2: "QUE FAIRE DE CE FICHIER ?", 6: "> EFFACER",
                               9: "A : CHOISIR     B : ANNULER"})
        for button in essai.BUTTONS:
            self.assertEqual(essai.judge(screen, button) is None, button == "B", button)

    def test_the_entries_that_a_never_opens(self):
        for item in ("ESSAI DE L'ECRAN D'ERREUR", "ETEINDRE LA CONSOLE", "OUBLIER LES RESEAUX WIFI",
                     "ESSAI DE LA MANETTE", "COMETE.XOA", "TACHES.XOA"):
            screen = essai.Screen({0: "XENONOS M77", 3: "> " + item, 9: "A : VALIDER"})
            self.assertIsNotNone(essai.judge(screen, "A"), item)
            self.assertIsNone(essai.judge(screen, "BAS"), item)
        screen = essai.Screen({0: "XENONOS M77", 3: "> INFORMATIONS", 9: "A : VALIDER"})
        self.assertIsNone(essai.judge(screen, "A"))

    def test_nothing_while_a_program_is_in_front(self):
        screen = essai.Screen(dict(enumerate(FakeConsole(start="PROGRAM").rows())))
        for button in essai.BUTTONS:
            self.assertIsNotNone(essai.judge(screen, button), button)

    def test_no_guide_and_the_kernels_codes(self):
        pad = (ROOT / "include/pad.h").read_text(encoding="utf-8")
        names = {"HAUT": "UP", "BAS": "DOWN", "GAUCHE": "LEFT", "DROITE": "RIGHT", "START": "START", "BACK": "BACK",
                 "LB": "LB", "RB": "RB", "A": "A", "B": "B", "X": "X", "Y": "Y"}
        self.assertEqual(set(essai.BUTTONS), set(names))
        for name, code in essai.BUTTONS.items():
            self.assertRegex(pad, r"#define XO_PAD_%s\s+0x%04xu" % (names[name], code))
        self.assertNotIn("GUIDE", essai.BUTTONS)

    def test_at_most_so_many_presses(self):
        console = FakeConsole()
        steps = [{"appui": "HAUT", "sur": "A : VALIDER"}] * (essai.MAX_PRESSES + 1)
        code, said, _ = play(console, inline(*steps))
        self.assertEqual((code, len(console.presses)), (2, essai.MAX_PRESSES))

    def test_addresses_are_masked(self):
        console = FakeConsole()
        console.log("RESEAU : ADRESSE 192.168.1.23 MATERIEL 00:11:22:AA:BB:CC", later=1.0)
        code, said, _ = play(console, inline({"appui": "HAUT", "sur": "A : VALIDER"}, {"journal": "RESEAU"}))
        self.assertEqual(code, 0, said)
        self.assertIn("ÉTAPE 2 : journal « RESEAU : ADRESSE 192.168.0.x MATERIEL MAC-MASQUEE »", said)
        self.assertFalse(any("192.168.1.23" in line or "AA:BB" in line for line in said))

    def test_only_two_commands_leave_the_pc(self):
        console = object.__new__(essai.Console)
        console.lines = []
        for command in ("PING", "USB", "SON", "INFO", "MANETTE 1000", "MANETTE 1000 150 ; TEXTE", "#5 TEXTE",
                        "MANETTE 1000 99999", "MANETTE 0400 150", "MANETTE 1100 150", "MANETTE 0000 150"):
            with self.assertRaises(essai.Refused, msg=command):
                console.command(command)


class FileTests(unittest.TestCase):
    def test_every_trial_file_is_correct(self):
        files = sorted((ROOT / "scripts/essais").glob("*.json"))
        self.assertGreaterEqual(len(files), 2)
        for path in files:
            trial = essai.load(str(path))
            for step in trial["etapes"]:
                if "appui" in step:
                    self.assertNotEqual(step["appui"], "GUIDE")

    def test_bad_files_are_refused(self):
        bad = [
            {"etapes": []},
            inline({"appui": "GUIDE", "sur": "X"}),
            inline({"appui": "A+B", "sur": "X"}),
            inline({"appui": "A"}),
            inline({"appui": "A", "sur": "X", "longtemps": 3}),
            inline({"envoyer": "PING"}),
            inline({"voir": "X", "appui": "A", "sur": "X"}),
            inline({"attendre": 600}),
            inline({"journal": "("}),
        ]
        out = ROOT / "build/host-tests"
        out.mkdir(parents=True, exist_ok=True)
        for number, trial in enumerate(bad):
            path = out / ("essai-mauvais-%d.json" % number)
            path.write_text(json.dumps(trial), encoding="utf-8")
            with self.assertRaises((ValueError, re.error), msg=trial):
                essai.load(str(path))


if __name__ == "__main__":
    unittest.main()

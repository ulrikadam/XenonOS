"""Plays a trial on the console from the PC, through the command port, and
writes a report (docs/ESSAIS-A-DISTANCE.md).

    python scripts/essai.py scripts/essais/sante.json --noyau M77
    python scripts/essai.py scripts/essais/sante.json --verifier
    python scripts/essai.py FILE --journal JOURNAL.txt --rapport RAPPORT.txt

A trial is a JSON file: a title and a list of steps (see STEPS below). The
script sends only two commands, a press of one pad button ("MANETTE") and
the reading of the screen's text ("TEXTE"), exactly what the pad and the
existing remote reading can do. Before every press it reads the screen
again and checks that it is the one the trial expects; it stops at the
first surprise and presses nothing more.

Rules that no trial file can change (RULES, judge):
- the buttons of BUTTONS only, one at a time, for PRESS_MS: never GUIDE,
  never two together;
- never A on "ESSAI DE L'ECRAN D'ERREUR", "ETEINDRE LA CONSOLE", "OUBLIER
  LES RESEAUX WIFI", "ESSAI DE LA MANETTE" (it only ends with two buttons
  together) or a program of the key (.XOA);
- on the confirmation screens of the first three, only B;
- never X, Y, START nor BACK on the hard disk's files, nor on the USB key's
  (they offer to write on the hard disk, M88 to M92; START to delete or
  move, M97; since V1.31.0 on the key too, BACK a new folder), nor on the disc's (X measures it and, since M99, asks the drive for
  its highest speed: the user's to send), and only B on the screens that
  ask to write: writing is the user's;
- never Y on the network's page (M101: it asks the addresses again, and the
  console's own could change in the middle of the trial), nor A or START
  there (M103: a lookup outside, the Internet switch); only B on
  "OUVRIR INTERNET ?";
- nothing at all while a program is in front (TACHES: its Y, X and START
  are pressed by the user only);
- it starts only from the main menu, and only on the kernel it was told;
- at most MAX_PRESSES presses and MAX_SECONDS seconds.

It is run only when the user said "prends la main" and is not using the
pad. Addresses are masked in what it prints. Standard library only.
"""
import argparse
import json
import re
import socket
import sys
import time

import netlog

BUTTONS = {"HAUT": 0x0001, "BAS": 0x0002, "GAUCHE": 0x0004, "DROITE": 0x0008, "START": 0x0010, "BACK": 0x0020,
           "LB": 0x0100, "RB": 0x0200, "A": 0x1000, "B": 0x2000, "X": 0x4000, "Y": 0x8000}
NEVER_A_ON = ("ESSAI DE L'ECRAN D'ERREUR", "ETEINDRE LA CONSOLE", "OUBLIER LES RESEAUX WIFI", "ESSAI DE LA MANETTE",
              ".XOA", "LANCER ",            # M124: a program of the section Programmes.
              "FOND ANIME", "ANIMATIONS DES PAGES",    # M124: A writes REGLAGES.SAV on the key: the user's.
              "COULEUR DE L'INTERFACE", "VEILLE",      # M125: the same.
              "QUATRE LUMIERES", "LUMIERE CENTRALE",  # M129: the front's lights are the user's.
              "SAUVEGARDE DES CLES",                  # M130: the backup of the keys is the user's.
              "DESSIN PAR LA PUCE",                   # V1.8.0: A switches the chip and writes REGLAGES.SAV.
              "INTERRUPTIONS DES APPAREILS",          # V1.9.0: A joins or lets go the devices and writes REGLAGES.SAV.
              "720P : LE MODE", "1080P : LE MODE",    # V1.14.0: A changes the screen and writes REGLAGES.SAV.
              "INTERNET AU DEMARRAGE",                # V1.29.0: A opens the way out at power-on: the user's.
              "FUSEAU HORAIRE", "LANGUE DU CLAVIER",   # V1.30.0: A writes REGLAGES.SAV: the user's.
              "VITESSE DE LA SOURIS", "BOUTON PRINCIPAL DE LA SOURIS",
              # V1.36.0: the network drive's: what to reach, the password, NAS.SAV, a connection at home.
              "ADRESSE DU NAS", "DOSSIER PARTAGE", "UTILISATEUR", "MOT DE PASSE", "OUBLIER LE LECTEUR RESEAU",
              "LECTEUR RESEAU",
              "SERVEUR")                              # V1.38.0: which of the four the page shows.
ONLY_B_ON = ("ESSAI DE L'ECRAN D'ERREUR", "ETEINDRE LA CONSOLE", "OUBLIER LES RESEAUX WIFI", "ECRIRE SUR LE DISQUE DUR",
             "ECRIRE SUR LA CLE USB",     # V1.31.0: the key's own commands, the user's.
             "OUVRIR INTERNET", "PREPARER L'ECRAN", "PREPARER LE DISQUE",
             "PREPARER LE SON",    # M111, M114, M116: the user's.
             "ESSAYER LA PUCE",    # M127: the chip for the interface, the user's.
             "ESSAYER LE LECTEUR",     # M128: the drive by interrupt, the user's.
             "SAUVEGARDER LES CLES")   # M130: the keys and the NAND, the user's.
NEVER_A_ON_TITLE = ("PUCE GRAPHIQUE", "MATERIEL DE LA CONSOLE")     # M111, M114: A asks for those set-ups.
NEVER_X_Y_ON = ("DISQUE DUR INTERNE", "FICHIERS DE LA CLE USB", "FICHIERS DU DISQUE",
                "CD AUDIO")     # M105: Y copies a track to the hard disk.
NEVER_Y_ON = ("RESEAU",)    # M101: the exact title; the console's address could change under the trial.
NEVER_ON_NETWORK = ("Y", "A", "START", "BACK")     # M103: A looks a name up outside, START opens the Internet;
                                                  # M108: BACK closes the PC's commands under the trial.
PROGRAM_IN_FRONT = ("TACHES",)
MAX_PRESSES = 80
MAX_SECONDS = 15 * 60
PRESS_MS = 150
MAIN_MENU_HINT = "A : OUVRIR"          # M124: the main menu and the Workshop.
MAIN_MENU_ONLY = "LB RB : SECTIONS"     # kernel/menu.c draws it on the main menu only (M124).
COMMAND = re.compile(r"^(TEXTE|MANETTE [0-9A-F]{4} \d{1,4})$")

# Each kind of step, with the words it may carry.
STEPS = {
    "voir": {"voir", "ligne", "delai"},                 # This text on the screen (in that row), within delai s.
    "choisir": {"choisir"},                             # Move the cursor (BAS, and RB between the main menu's
                                                        # sections, M124) to the row with this text.
    "appui": {"appui", "sur", "puis_voir", "delai"},    # Press, on the screen that shows "sur".
    "journal": {"journal", "delai", "nom"},             # A journal line since the last press matches.
    "pas_dans_journal": {"pas_dans_journal", "depuis"},  # No such line since the last press (or "debut").
    "noter": {"noter"},                                 # Copy the screen's row matching this into the report.
    "attendre": {"attendre"},                           # Wait, at most 30 s.
    "consigne": {"consigne"},                           # What the user does meanwhile, said in the report.
}


class Refused(Exception):
    """A press the rules forbid: nothing was sent."""


class Surprise(Exception):
    """The console did not do or show what the trial expected."""


def mask(text):
    text = re.sub(r"192\.168\.\d+\.\d+", "192.168.0.x", text)
    text = re.sub(r"(?i)\b([0-9a-f]{2}[:-]){5}[0-9a-f]{2}\b", "MAC-MASQUEE", text)
    return text


class Screen:
    def __init__(self, rows, complete=True, private=False):
        self.rows, self.complete, self.private = dict(rows), complete, private

    def title(self):
        return self.rows.get(0, "")

    def cursor(self):
        for number in sorted(self.rows):
            if self.rows[number].startswith("> "):
                return self.rows[number]
        return None

    def has(self, text, row=None):
        if row is not None:
            return text in self.rows.get(row, "")
        return any(text in line for line in self.rows.values())

    def lines(self):
        return ["E%02d %s" % (number, self.rows[number]) for number in sorted(self.rows)]


def judge(screen, button):
    """None when the press is allowed on that screen, else why not (in French)."""
    if button not in BUTTONS:
        return "touche %r interdite (seules : %s)" % (button, " ".join(BUTTONS))
    if screen.private:
        return "écran privé : rien n'est lu, rien n'est appuyé"
    everything = " ".join(screen.rows.values())
    if any(re.search(r"\b%s\b(?!\.XOA)" % word, everything) for word in PROGRAM_IN_FRONT):    # Not its file's name.
        return "un programme est devant (TACHES) : ses touches sont pour l'utilisateur"
    title = screen.title()
    if button in NEVER_ON_NETWORK and title in NEVER_Y_ON:
        return ("%s interdit sur « %s » : les adresses, ou Internet, sont pour l'utilisateur" % (button, title))
    if button == "X" and "ESSAI DU SON" in (screen.cursor() or ""):
        return "X interdit sur « ESSAI DU SON » : préparer le son est pour l'utilisateur"    # M116.
    if button == "A" and title in NEVER_A_ON_TITLE:
        return "A interdit sur « %s » : préparer l'écran est pour l'utilisateur" % title
    if button in ("X", "Y", "START", "BACK") and any(word in title for word in NEVER_X_Y_ON):    # V1.31.0: BACK.
        return "%s interdit sur « %s » : écrire sur le disque dur ou la clé est pour l'utilisateur" % (button, title)
    for word in ONLY_B_ON:
        if word in title and button != "B":
            return "écran de confirmation « %s » : seul B est permis" % word
    if button == "A":
        row = screen.cursor() or ""
        for word in NEVER_A_ON:
            if word in row:
                return "A interdit sur « %s »" % row[2:].strip()
    return None


def load(path):
    """The trial, checked: every step of a known kind, every press with its screen."""
    with open(path, encoding="utf-8") as source:
        trial = json.load(source)
    if not isinstance(trial, dict) or not isinstance(trial.get("titre"), str) or not isinstance(trial.get("etapes"), list):
        raise ValueError("un essai a un « titre » et des « etapes »")
    for number, step in enumerate(trial["etapes"], 1):
        kinds = [kind for kind in STEPS if isinstance(step, dict) and kind in step]
        if len(kinds) != 1:
            raise ValueError("étape %d : une seule sorte parmi %s" % (number, ", ".join(STEPS)))
        extra = set(step) - STEPS[kinds[0]]
        if extra:
            raise ValueError("étape %d : mots inconnus %s" % (number, ", ".join(sorted(extra))))
        if kinds[0] == "appui":
            if step["appui"] not in BUTTONS:
                raise ValueError("étape %d : touche %r interdite" % (number, step["appui"]))
            if not step.get("sur"):
                raise ValueError("étape %d : un appui dit sur quel écran (« sur »)" % number)
        if kinds[0] == "attendre" and not 0 < step["attendre"] <= 30:
            raise ValueError("étape %d : attendre de 0 à 30 s" % number)
        if kinds[0] in ("journal", "pas_dans_journal", "noter"):
            re.compile(step[kinds[0]])
    return trial


class Console:
    """The real console, through the cable: the only two commands of COMMAND."""

    def __init__(self, journal=None):
        self.sock = netlog.listener()
        self.sock.settimeout(0.1)
        self.lines = []                     # (sequence, text), copies dropped, in arrival order.
        self.recent = {}
        self.journal = open(journal, "a", encoding="ascii", errors="replace") if journal else None

    def clock(self):
        return time.monotonic()

    def pump(self, seconds):
        end = time.monotonic() + seconds
        while True:
            try:
                data, _ = self.sock.recvfrom(2048)
            except socket.timeout:
                if time.monotonic() >= end:
                    return
                continue
            text = data.decode("ascii", errors="replace")
            if text.startswith("XO "):
                sequence, _, line = text[3:].partition(" ")
                now = time.monotonic()
                previous = self.recent.get(sequence)
                if sequence.isdigit() and not (previous and previous[0] == line and now - previous[1] < 2.0):
                    self.recent[sequence] = (line, now)
                    if len(self.recent) > 400:
                        self.recent = {k: v for k, v in self.recent.items() if now - v[1] < 2.0}
                    self.lines.append((int(sequence), line))
                    if self.journal:
                        self.journal.write("%s %05d %s\n" % (time.strftime("%H:%M:%S"), int(sequence), line))
                        self.journal.flush()
            if time.monotonic() >= end:
                return

    def command(self, text):
        """Sends it until the console says it received it: the receipt's sequence, or None."""
        if not COMMAND.match(text) or (text.startswith("MANETTE") and int(text[8:12], 16) not in BUTTONS.values()):
            raise Refused("commande %r : seules TEXTE et MANETTE (une touche permise) sont envoyées" % text)
        number, start = netlog.new_number(), len(self.lines)
        for wait in netlog.ATTEMPT_WAITS:              # Later and later: fewer copies pile up (M83).
            netlog.send("#%d %s" % (number, text))
            deadline = time.monotonic() + wait
            while time.monotonic() < deadline:
                self.pump(0.1)
                for sequence, line in self.lines[start:]:
                    if netlog.acknowledges(line, number):
                        return sequence
        return None

    def read_screen(self):
        rows = {}
        for _ in range(4):
            start = len(self.lines)
            receipt = self.command("TEXTE")
            if receipt is None:
                continue
            end, last = time.monotonic() + 3.0, None
            while last is None and time.monotonic() < end:
                self.pump(0.1)
                last = next((s for s, line in self.lines[start:] if line == "E FIN" and s > receipt), None)
            if any(line.startswith("E-- ECRAN PRIVE") for _, line in self.lines[start:]):
                return Screen({}, private=True)
            got = {s: line for s, line in self.lines[start:] if s > receipt and (last is None or s <= last)}
            for line in got.values():
                if line[:1] == "E" and line[1:3].isdigit():
                    rows[int(line[1:3])] = line[4:]
            if last is not None and set(range(receipt + 1, last + 1)) <= set(got):
                return Screen({int(l[1:3]): l[4:] for l in got.values() if l[:1] == "E" and l[1:3].isdigit()})
        return Screen(rows, complete=False)

    def press(self, button):
        sent = self.command("MANETTE %04X %d" % (BUTTONS[button], PRESS_MS)) is not None
        self.pump(0.6)                      # The page is drawn again.
        return sent


class Runner:
    def __init__(self, console, trial, kernel=None, out=print):
        self.console, self.trial, self.kernel, self.out = console, trial, kernel, out
        self.report, self.presses, self.mark, self.started = [], 0, 0, None

    def say(self, text):
        text = mask(text)
        self.report.append(text)
        self.out(text)

    def screen(self):
        screen = self.console.read_screen()
        if screen.private:
            raise Surprise("écran privé : rien n'est lu")
        if not screen.rows:
            raise Surprise("la console ne répond pas à TEXTE")
        return screen

    def press(self, button, on):
        if self.presses >= MAX_PRESSES:
            raise Refused("plus de %d appuis : l'essai s'arrête" % MAX_PRESSES)
        if self.console.clock() - self.started > MAX_SECONDS:
            raise Refused("plus de %d s : l'essai s'arrête" % MAX_SECONDS)
        screen = self.screen()                  # Read again just before: someone may have moved it.
        if not screen.has(on):
            raise Surprise("avant d'appuyer sur %s, l'écran ne montre pas « %s »" % (button, on), screen)
        why = judge(screen, button)
        if why:
            raise Refused(why)
        self.mark = len(self.console.lines)
        if not self.console.press(button):
            raise Surprise("appui %s : la console n'a pas répondu" % button)
        self.presses += 1

    def wait_screen(self, text, row=None, delay=8):
        deadline = self.console.clock() + delay
        while True:
            screen = self.screen()
            if screen.has(text, row):
                return screen
            if self.console.clock() >= deadline:
                raise Surprise("attendu à l'écran : « %s »" % text, screen)
            self.console.pump(1.0)

    def journal_since(self, start):
        return [line for _, line in self.console.lines[start:]]

    def step(self, number, step):
        if "voir" in step:
            self.wait_screen(step["voir"], step.get("ligne"), step.get("delai", 8))
            self.say("ÉTAPE %d : vu « %s »" % (number, step["voir"]))
        elif "choisir" in step:
            first, sections = None, 0
            for _ in range(80):
                screen = self.screen()
                row = screen.cursor()
                if row is None:
                    raise Surprise("pas de curseur à l'écran", screen)
                if step["choisir"] in row:
                    self.say("ÉTAPE %d : curseur sur « %s »" % (number, step["choisir"]))
                    return
                if row == first and screen.has(MAIN_MENU_ONLY):
                    # The whole section seen (M124): the next one, at most seven.
                    sections += 1
                    if sections >= 7:
                        break
                    self.press("RB", MAIN_MENU_ONLY)
                    first = None
                    continue
                if row == first:
                    break
                if first is None:
                    first = row
                self.press("BAS", MAIN_MENU_HINT if screen.has(MAIN_MENU_HINT) else row)
            raise Surprise("« %s » introuvable dans la liste" % step["choisir"])
        elif "appui" in step:
            self.press(step["appui"], step["sur"])
            if step.get("puis_voir"):
                self.wait_screen(step["puis_voir"], None, step.get("delai", 8))
                self.say("ÉTAPE %d : %s, puis vu « %s »" % (number, step["appui"], step["puis_voir"]))
            else:
                self.say("ÉTAPE %d : %s (sur « %s »)" % (number, step["appui"], step["sur"]))
        elif "journal" in step:
            pattern, deadline = re.compile(step["journal"]), self.console.clock() + step.get("delai", 15)
            while True:
                found = [line for line in self.journal_since(self.mark) if pattern.search(line)]
                if found:
                    self.say("ÉTAPE %d : journal « %s »" % (number, found[0]))
                    return
                if self.console.clock() >= deadline:
                    raise Surprise("pas de ligne « %s » dans le journal" % step["journal"])
                self.console.pump(0.5)
        elif "pas_dans_journal" in step:
            start = 0 if step.get("depuis") == "debut" else self.mark
            pattern = re.compile(step["pas_dans_journal"])
            found = [line for line in self.journal_since(start) if pattern.search(line)]
            if found:
                raise Surprise("ligne inattendue dans le journal : « %s »" % found[0])
            self.say("ÉTAPE %d : rien de « %s » dans le journal" % (number, step["pas_dans_journal"]))
        elif "noter" in step:
            screen, pattern = self.screen(), re.compile(step["noter"])
            rows = [line for line in screen.rows.values() if pattern.search(line)]
            if not rows:
                raise Surprise("rien de « %s » à l'écran" % step["noter"], screen)
            self.say("ÉTAPE %d : à l'écran « %s »" % (number, rows[0]))
        elif "attendre" in step:
            self.console.pump(float(step["attendre"]))
            self.say("ÉTAPE %d : attendu %s s" % (number, step["attendre"]))
        elif "consigne" in step:
            self.say("ÉTAPE %d : À FAIRE PAR L'UTILISATEUR : %s" % (number, step["consigne"]))

    def run(self):
        """0: done; 1: stopped by a surprise; 2: a press refused by the rules."""
        self.started = self.console.clock()
        self.say("ESSAI : %s" % self.trial["titre"])
        try:
            screen = self.screen()
            if screen.has(MAIN_MENU_ONLY) and not (screen.title().startswith("XENONOS") and screen.cursor()):
                # The main menu, pushed up by the messages written under it at
                # power-on: they go at its next drawing. BAS then HAUT draw it
                # again and leave the cursor where it was.
                self.say("MENU PRINCIPAL RECOUVERT PAR DES MESSAGES : BAS PUIS HAUT POUR LE REDESSINER")
                self.press("BAS", MAIN_MENU_ONLY)
                self.press("HAUT", MAIN_MENU_ONLY)
                screen = self.screen()
            if not (screen.title().startswith("XENONOS") and screen.has(MAIN_MENU_HINT) and screen.cursor()):
                raise Surprise("l'essai part du menu principal : ce n'est pas lui à l'écran", screen)
            if self.kernel and screen.title().strip() != "XENONOS " + self.kernel:
                raise Surprise("le noyau à l'écran n'est pas %s" % self.kernel, screen)
            for number, step in enumerate(self.trial["etapes"], 1):
                self.step(number, step)
        except Refused as refusal:
            self.say("REFUSÉ, RIEN D'ENVOYÉ : %s" % refusal)
            self.say("RÉSULTAT : ARRÊTÉ PAR LES RÈGLES, APRÈS %d APPUI(S)" % self.presses)
            return 2
        except Surprise as surprise:
            self.say("SURPRISE : %s" % surprise.args[0])
            if len(surprise.args) > 1:
                for line in surprise.args[1].lines():
                    self.say("  " + line)
            self.say("RÉSULTAT : ARRÊTÉ, APRÈS %d APPUI(S)" % self.presses)
            return 1
        self.say("RÉSULTAT : RÉUSSI, %d APPUI(S)" % self.presses)
        return 0


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")      # The report's accents, on any terminal.
    parser = argparse.ArgumentParser(description="Essai joué à distance sur la console")
    parser.add_argument("essai", help="fichier d'essai (scripts/essais/*.json)")
    parser.add_argument("--noyau", help="le noyau attendu à l'écran, par exemple M77")
    parser.add_argument("--journal", help="ajouter le journal reçu à ce fichier")
    parser.add_argument("--rapport", help="écrire aussi le compte rendu dans ce fichier")
    parser.add_argument("--verifier", action="store_true", help="vérifier le fichier seulement, rien n'est envoyé")
    args = parser.parse_args()
    try:
        trial = load(args.essai)
    except (OSError, ValueError, re.error) as error:
        print("ESSAI REFUSÉ : %s" % error)
        return 3
    if args.verifier:
        print("ESSAI : %s (%d étapes, fichier correct, rien n'est envoyé)" % (trial["titre"], len(trial["etapes"])))
        for number, step in enumerate(trial["etapes"], 1):
            print("  %d. %s" % (number, json.dumps(step, ensure_ascii=False)))
        return 0
    runner = Runner(Console(args.journal), trial, args.noyau)
    code = runner.run()
    if args.rapport:
        with open(args.rapport, "w", encoding="utf-8") as report:
            report.write("\n".join(runner.report) + "\n")
    return code


if __name__ == "__main__":
    sys.exit(main())

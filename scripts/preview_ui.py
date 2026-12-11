"""The interface of V1.0.0 (M125) and after, rendered on the PC by the kernel's own code
(paint.c, shell.c, menu.c, view.c, french.c, keyboard.c), drawn in six bands
of rows from the kept drawing orders as the console does, untiled and
written as PNG. NOT a console screenshot. The pages the PC cannot open (the
hard disk's files, the system's page, the Wi-Fi networks) are described here
as the kernel describes them, with made-up names and sizes.
Optional dependency: Pillow, to write the pictures.

    python scripts/preview_ui.py
"""
import ctypes
import sys
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
from native_video import (BACKGROUND, VERSION, Config, MenuInfo, PadState, load_renderer, menu_goto,  # noqa: E402
                          screen_text, snapshot, untile)

PAD = {"A": 0x1000, "B": 0x2000, "X": 0x4000, "Y": 0x8000, "LB": 0x0100, "RB": 0x0200, "DOWN": 0x0002, "UP": 0x0001,
       "RIGHT": 0x0008, "LEFT": 0x0004}
LIST_BYTES = 128 * 1024
BANDS = 6

# include/view.h
VIEW_LIST, VIEW_TEXT, VIEW_DIALOG, VIEW_INFO = 1, 2, 3, 4
BUTTON = {"A": 0, "B": 1, "X": 2, "Y": 3, "LB": 4, "RB": 5, "START": 6, "BACK": 7, "CROSS": 8}
CHOSEN = 1


class Status(ctypes.Structure):
    _fields_ = [("clock", ctypes.c_char * 8), ("version", ctypes.c_char * 12), ("date", ctypes.c_char * 24),
                ("wifi", ctypes.c_uint32), ("degrees", ctypes.c_uint32), ("load", ctypes.c_uint32),
                ("memory", ctypes.c_uint32), ("rest", ctypes.c_uint32), ("notice", ctypes.c_char * 80)]


def icon(lib, name):
    """XO_ICON_<name>'s number, from include/ui_assets.h."""
    names = [line.strip().rstrip(",") for line in (ROOT / "include/ui_assets.h").read_text(encoding="utf-8").splitlines()
             if line.strip().startswith("XO_ICON_") and not line.strip().startswith("XO_ICON_COUNT")]
    return names.index("XO_ICON_" + name)


def latin(text):
    return text.encode("latin-1")


class Screen:
    def __init__(self, width=1280, height=720):
        self.lib = load_renderer()
        u32, text = ctypes.c_uint32, ctypes.c_char_p
        for name, args in (("xo_view_begin", [u32, u32, text]), ("xo_view_place", [text]), ("xo_view_row", [u32, text, text, u32]),
                           ("xo_view_line", [text, u32]), ("xo_view_gauge", [text, u32, u32, text, u32]),
                           ("xo_view_key", [u32, text]), ("xo_shell_note", [text, u32, u32]),
                           ("xo_menu_set_look", [u32, u32]), ("xo_shell_goodbye", [ctypes.c_void_p, u32])):
            getattr(self.lib, name).argtypes = args
            getattr(self.lib, name).restype = None
        s, self.c = snapshot(width, height, width), Config()
        assert self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(self.c)) == 0
        self.buf = (ctypes.c_uint32 * (self.c.bytes // 4))()
        self.text = (ctypes.c_uint32 * (self.c.bytes // 4))()
        assert self.lib.xo_console_init(ctypes.byref(self.c), self.text, self.c.bytes, BACKGROUND) == 0
        self.lib.xo_console_hold(1)
        self.canvas = ctypes.create_string_buffer(4096)
        self.bands = [ctypes.create_string_buffer(4096) for _ in range(BANDS)]
        self.list = ctypes.create_string_buffer(LIST_BYTES)
        self.backdrop = ctypes.create_string_buffer(64 * 1024)
        assert self.lib.xo_canvas_begin(self.canvas, ctypes.byref(self.c), self.buf) == 0
        self.lib.xo_menu_start(ctypes.byref(MenuInfo(0, 0x1000, 0, self.c)))
        self.lib.xo_menu_set_settings(0, 1)
        self.lib.xo_menu_set_look(0, 0)
        self.status = Status(b"21:30", VERSION.encode(), latin("sam. 5 déc."), 1, 54, 12, 23, 0, b"")
        self.lib.xo_shell_reset()

    def press(self, name):
        state = PadState(1, PAD[name] if isinstance(name, str) else name, 0, 0, 0, 0, 0, 0)
        action = self.lib.xo_menu_input(ctypes.byref(state))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))
        return action

    def goto(self, text):
        """V1.18.0: from the main menu, the cursor on the card named `text` on the text screen (the cards
        moved since V1.0.0: Résolution and Avancé came; counting presses picked the wrong pages)."""
        menu_goto(self.press, lambda: [line for line in screen_text(self.lib)[:-1] if line], text)

    def frame(self, now, style=0, face=None):
        """One image, as kernel/main.c draws it: the orders kept, then six bands."""
        lib = self.lib
        lib.xo_backdrop_prepare(self.backdrop, self.c.width, self.c.height, now, style)
        lib.xo_paint_list_start(self.canvas, self.list)
        lib.xo_backdrop_lights(self.canvas, self.backdrop)
        if face is None:
            face = 0 if lib.xo_menu_screen() == 0 else 1
        lib.xo_shell_face(self.canvas, now, face, ctypes.byref(self.status), 1)
        lib.xo_paint_list_stop(self.canvas)
        rows = (self.c.height + 31) // 32
        per = (rows + BANDS - 1) // BANDS
        for k, band in enumerate(self.bands):
            y0, y1 = min(k * per * 32, self.c.height), min((k + 1) * per * 32, self.c.height)
            lib.xo_canvas_band(band, self.canvas, y0, y1)
            lib.xo_backdrop_rows(band, self.backdrop, y0, y1)
            lib.xo_paint_replay(band, self.list)

    def save(self, name):
        pixels = bytearray()
        for row in untile(self.c, self.buf):
            for word in row:
                pixels.extend(((word >> 8) & 255, (word >> 16) & 255, (word >> 24) & 255))
        dest = ROOT / "build" / name
        Image.frombytes("RGB", (self.c.width, self.c.height), bytes(pixels)).save(dest)
        print("Simulated PC rendering, NOT a console capture: " + str(dest))
        return dest

    def settle(self, t, name, style=0):
        self.frame(t, style)
        self.frame(t + 1000, style)
        self.save(name)
        return t + 2000

    # A page described as the kernel's pages describe themselves (include/view.h).
    def page(self, kind, icon_name, title, place=None):
        self.lib.xo_console_home()                  # A new page on the text screen.
        self.lib.xo_console_puts(latin(title.upper()))
        self.lib.xo_view_begin(kind, icon(self.lib, icon_name), latin(title))
        if place:
            self.lib.xo_view_place(latin(place))

    def row(self, icon_name, label, detail="", flags=0):
        self.lib.xo_view_row(icon(self.lib, icon_name) if icon_name else 0xffffffff, latin(label), latin(detail), flags)

    def key(self, button, label):
        self.lib.xo_view_key(BUTTON[button], latin(label))


def main():
    s = Screen()
    lib = s.lib
    # V1.22.0: the programs of the kit's folder APP, with the names and pictograms they carry
    # (scripts/make_icones.py), as the kernel reads them from the key.
    sys.path.insert(0, str(ROOT / "scripts"))
    import build
    import make_icones
    folders = ["lecteur", "video", "navigue", "comete", "cube3d", "chrono", "taches", "bonjour", "garde"]
    names = b"".join((build.app_name(ROOT / "apps" / f) + ".XOA").encode().ljust(16, b"\0") for f in folders)
    labels = b"".join(make_icones.LABELS[f].encode("latin-1").ljust(24, b"\0") for f in folders)
    s.pictograms = [ctypes.create_string_buffer(make_icones.section(f)[32:]) for f in folders]       # Kept alive.
    table = (ctypes.c_void_p * len(folders))(*[ctypes.addressof(b) for b in s.pictograms])
    lib.xo_menu_set_programs(names, labels, table, len(folders))
    t = 5000
    s.frame(t)
    t += 1000
    s.press("DOWN")
    t = s.settle(t, "apercu-interface-accueil.png")
    # V1.26.0: Jeux after Programmes; V1.28.0: Réseau inside Réglages (each picture named after its section).
    for name in ("programmes", "jeux", "multimedia", "fichiers", "reglages", "systeme"):
        s.press("RB")
        t = s.settle(t, "apercu-interface-%s.png" % name)
    # The slide, caught halfway: Système -> Accueil.
    s.press("RB")
    s.frame(t)
    s.frame(t + 110)
    s.save("apercu-interface-glissement.png")
    t += 2000
    # A note, on the home section.
    lib.xo_shell_note(latin("Réglages gardés sur la clé"), icon(lib, "CHECK"), t)
    s.frame(t + 300)
    s.save("apercu-interface-note.png")
    t += 5000
    # V1.35.0: no Workshop. V1.36.0: Réglages › Réseau, then its network drive, with made-up values.
    lib.xo_menu_set_nas(b"192.168.1.20", b"Musique", b"console", 1, 1, 1)   # V1.38.0: one server at least.
    s.goto("RESEAU")
    s.press("A")
    t = s.settle(t, "apercu-interface-reglages-reseau.png")
    s.press("UP")                                  # Round to its last row: Lecteur réseau (NAS).
    s.press("A")
    t = s.settle(t, "apercu-interface-lecteur-reseau.png")
    s.press("B")
    s.press("B")
    # The keyboard (Réglages, Clavier).
    s.goto("ESSAI DU CLAVIER")
    s.press("A")
    for k in ("A", "RIGHT", "A", "DOWN", "A"):
        s.press(k)
    t = s.settle(t, "apercu-interface-clavier.png")
    state = PadState(1, 0x2000, 0, 0, 0, 0, 0, 0)  # B: cancelled, back to the menu.
    lib.xo_menu_input(ctypes.byref(state))
    state.buttons = 0
    lib.xo_menu_input(ctypes.byref(state))
    # Système: À propos, then the question before switching off.
    s.goto("A PROPOS")
    s.press("A")
    t = s.settle(t, "apercu-interface-a-propos.png")
    s.press("B")
    s.goto("ETEINDRE LA CONSOLE")
    s.press("A")
    t = s.settle(t, "apercu-interface-eteindre.png")
    s.press("B")
    # Pages the PC cannot open, described as the kernel describes them (made-up names and sizes).
    lib.xo_menu_files()
    s.page(VIEW_LIST, "HARDDISK", "Disque dur", "Disque dur  /  XENONOS  /  IMAGES")
    for i, (kind, name, detail) in enumerate((("FOLDER", "VACANCES", "Dossier"), ("IMAGE", "MIRE.PNG", "5 Ko"),
                                               ("IMAGE", "PLAGE.JPG", "2,4 Mo"), ("IMAGE", "ETOILE.BMP", "4 Ko"),
                                               ("TEXT", "NOTES.TXT", "1 Ko"), ("VIDEO", "FILM.MP4", "712,5 Mo"))):
        s.row(kind, name, detail, CHOSEN if i == 2 else 0)
    s.key("A", "Ouvrir")
    s.key("B", "Retour")
    t = s.settle(t, "apercu-interface-fichiers-disque.png")
    s.page(VIEW_TEXT, "TEXT", "LIVRE.TXT", "Taille : 15 Ko   \xb7   page 1")
    for line in ("Il était une fois une console qui voulait apprendre à lire.",
                 "Elle lisait les clés USB, les disques, puis le disque dur.", "",
                 "Un soir, elle découvrit les accents : é, è, à, ç, ô.", "Elle les trouva très beaux."):
        lib.xo_view_line(latin(line), 0)
    s.key("CROSS", "Page suivante")
    s.key("B", "Retour")
    t = s.settle(t, "apercu-interface-texte.png")
    s.page(VIEW_DIALOG, "PLAY", "Lancer COMETE.XOA ?")
    lib.xo_view_line(b"Un programme XenonOS de 13 Ko.", 0)
    lib.xo_view_line(latin("S'il demande tous les droits, tu seras prévenu ensuite."), 0)
    lib.xo_view_line(b"Ne lance que ceux dont tu connais l'origine.", 2)
    s.key("A", "Lancer")
    s.key("B", "Annuler")
    t = s.settle(t, "apercu-interface-lancer.png")
    s.page(VIEW_INFO, "CPU", "Matériel et températures", "Lu sur la console, rien n'y est réglé.")
    s.row("CPU", "Processeur", "Vejle (45 nm)  \xb7  6 fils sur 6")
    s.row("MEMORY", "Mémoire", "512 Mo, 402 Mo libres")
    s.row("WIFI", "Wi-Fi", "Connecté")
    s.row("PLAY", "En marche depuis", "0 h 36 min")
    for label, value in (("Processeur", 54), ("Puce graphique", 50), ("Mémoire", 46), ("Carte", 31)):
        lib.xo_view_gauge(latin(label), value, 100, latin("%d \xb0C" % value), 0)
    lib.xo_view_gauge(b"Charge du processeur", 12, 100, b"12 %", 0)
    lib.xo_view_gauge(latin("Mémoire utilisée"), 110, 512, b"110 Mo", 0)
    s.key("X", "Relire")
    s.key("B", "Retour")
    t = s.settle(t, "apercu-interface-materiel.png")
    # V1.18.0: the audio CD's page (kernel/main.c play_page, written the same way here): it has no description,
    # the interface reads its text screen. Track 3 of 12, 1:42 of 4:05, volume 8.
    lib.xo_view_drop()
    lib.xo_console_home()
    for colour, text in ((1, b"CD AUDIO\n\n"), (0, b"PISTE 3 SUR 12"), (4, b"\n\n"), (0, b"1:42 SUR 4:05\n")):
        lib.xo_console_color(colour)
        lib.xo_console_puts(text)
    done = 102 * 40 // 245
    lib.xo_console_color(2)
    lib.xo_console_puts(b"=" * done)
    lib.xo_console_color(5)
    lib.xo_console_puts(b"-" * (40 - done))
    lib.xo_console_color(0)
    lib.xo_console_puts(b"\n\nVOLUME 8 SUR 10\n")
    lib.xo_console_color(5)
    lib.xo_console_puts(b"\nA : PAUSE     GAUCHE, DROITE : PISTE     HAUT, BAS : VOLUME\n")
    lib.xo_console_puts(b"LB, RB : 10 SECONDES EN ARRIERE, EN AVANT     B : ARRETER\n")
    lib.xo_console_color(0)
    lib.xo_console_clear_below()
    t = s.settle(t, "apercu-interface-cd.png")
    s.page(VIEW_LIST, "WIFI", "Réseaux Wi-Fi", "Écoute seule : le module n'a rien émis.")
    for i, (name, detail, locked) in enumerate((("Maison", "Canal 6 \xb7 -48 dBm \xb7 WPA2", 1),
                                                 ("Voisin-5G", "Canal 11 \xb7 -71 dBm \xb7 WPA2", 1),
                                                 ("Cafe libre", "Canal 1 \xb7 -80 dBm \xb7 Ouvert", 0))):
        s.row("LOCK" if locked else "WIFI", name, detail, CHOSEN if i == 0 else 0)
    s.key("CROSS", "Choisir")
    s.key("A", "Se connecter")
    s.key("B", "Retour au menu")
    t = s.settle(t, "apercu-interface-wifi.png")
    s.press("B")
    lib.xo_view_drop()
    # Back on the menu: another colour, then the rest, then goodbye.
    lib.xo_menu_set_look(2, 0)
    t = s.settle(t, "apercu-interface-vert.png")
    lib.xo_menu_set_look(0, 0)
    s.status.rest = 256
    t = s.settle(t, "apercu-interface-veille.png")
    s.status.rest = 0
    for style, name in ((1, "vagues"), (2, "lumieres"), (3, "aurore"), (4, "arrete")):
        s.frame(t + 3000, style)
        s.save("apercu-fond-%s.png" % name)
    # No key: its cards greyed, "Pas de clé" under them (on Accueil, where they are).
    s.goto("FICHIERS DE LA CLE USB")
    lib.xo_menu_set_key(0)
    s.frame(t + 4000)
    s.frame(t + 5000)                               # The slide to Accueil over.
    s.save("apercu-interface-sans-cle.png")
    lib.xo_menu_set_key(1)
    lib.xo_shell_goodbye(s.canvas, 96)
    s.save("apercu-interface-au-revoir.png")


if __name__ == "__main__":
    main()

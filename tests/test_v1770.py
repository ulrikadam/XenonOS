"""V1.77.0 (16 December 2026, the user's "les films et la musique dans « Reprendre », et les barres d'avancement ; les
pages en grille avec leurs onglets ; le lancement où la carte prend tout l'écran ; le démarrage animé. Tu continues"):
four more parts of the draft "Arc".

- what was played last is of every kind: a game, a film, a sound, kept in the key's APP\\DERNIERS.TXT (kernel/games.c:
  read, written, the latest first, five of them); a film's line under its card is how far the film player's own save
  says it was left;
- a film or a sound is found again by its folders (kernel/files.c): the browser opened on it, or on the folder
  reached when it is not there any more;
- in the layout "arc" a console's games are tiles, four across and three rows a page; the cross goes both ways, and
  left of the first column are the tabs (the favourites and every console), each a list one goes to from there;
- before a program starts, the picture of what is launched grows over the screen (the chip's part, kernel/main.c:
  not run here) and the launch's own face says its name; the interface gives that picture and where it starts from;
- the start-up's animation is tried in tests/test_v1550.py.
Nothing here was observed on a console.
"""
import ctypes
import os
import re
import struct
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
from native_video import FatEntry, PadState, load_renderer  # noqa: E402
from test_files import FilesTests  # noqa: E402
from test_interface import reference_index  # noqa: E402
from test_v1630 import FaceTests  # noqa: E402

SHELL = (ROOT / "kernel/shell.c").read_text(encoding="utf-8")
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
MENU = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
ARC = (ROOT / "themes/Arc/THEME.TXT").read_bytes()
UP, DOWN, LEFT, RIGHT, A, B, LB, RB = 0x0001, 0x0002, 0x0004, 0x0008, 0x1000, 0x2000, 0x0100, 0x0200
CARD, TILE = 2, 5                                       # include/shell.h
GAME, FILM, MUSIC = 1, 2, 3                             # include/games.h
KEY, DISC, HARD, NAS = 0, 1, 2, 3                       # include/disk.h
CHOSEN, POINTED = 1, 4                                  # include/view.h
FILES_SCREEN = 5
NL = chr(10)


def actions():
    """The menu's actions in their order (include/menu.h): an action's number is its place."""
    text = (ROOT / "include/menu.h").read_text(encoding="utf-8")
    body = text[text.index("enum { XO_ACTION_NONE"):]
    return re.findall(r"XO_ACTION_[A-Z0-9_]+", body[:body.index("};")])


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


class Recent(ctypes.Structure):                         # include/games.h, struct xo_recent
    _fields_ = [("kind", ctypes.c_uint32), ("source", ctypes.c_uint32), ("size", ctypes.c_uint32), ("place", ctypes.c_char * 160),
                ("file", ctypes.c_char * 64), ("label", ctypes.c_char * 64)]

    def said(self):
        return (self.kind, self.source, self.size, self.place.decode("latin-1"), self.file.decode("latin-1"), self.label.decode("latin-1"))


class Row(ctypes.Structure):                            # include/view.h
    _fields_ = [("icon", ctypes.c_uint32), ("flags", ctypes.c_uint32), ("label", ctypes.c_char * 64), ("detail", ctypes.c_char * 32)]


class Line(ctypes.Structure):
    _fields_ = [("tone", ctypes.c_uint32), ("text", ctypes.c_char * 112)]


class Gauge(ctypes.Structure):
    _fields_ = [("value", ctypes.c_uint32), ("most", ctypes.c_uint32), ("alert", ctypes.c_uint32), ("label", ctypes.c_char * 40),
                ("text", ctypes.c_char * 32)]


class Key(ctypes.Structure):
    _fields_ = [("button", ctypes.c_uint32), ("label", ctypes.c_char * 32)]


class View(ctypes.Structure):
    _fields_ = [("kind", ctypes.c_uint32), ("generation", ctypes.c_uint32), ("icon", ctypes.c_uint32), ("title", ctypes.c_char * 72),
                ("place", ctypes.c_char * 112), ("rows", ctypes.c_uint32), ("first", ctypes.c_uint32), ("total", ctypes.c_uint32),
                ("more", ctypes.c_uint32), ("row", Row * 16), ("lines", ctypes.c_uint32), ("line", Line * 24), ("gauges", ctypes.c_uint32),
                ("gauge", Gauge * 6), ("keys", ctypes.c_uint32), ("key", Key * 6), ("empty", ctypes.c_char * 64),
                ("picture", ctypes.c_void_p), ("picture_width", ctypes.c_uint32), ("picture_height", ctypes.c_uint32),
                ("picture_state", ctypes.c_uint32), ("badge_logo", ctypes.c_void_p), ("badge_width", ctypes.c_uint32),
                ("badge_height", ctypes.c_uint32), ("badge_favorite", ctypes.c_uint32), ("badge", ctypes.c_char * 112),
                ("grid", ctypes.c_uint32), ("tabs", ctypes.c_uint32), ("tab", Row * 8)]


def film_sum(name):
    """The film player's own sum of a name (apps/video/reprise.c): FNV-1a, the case aside."""
    h = 2166136261
    for c in name.upper().encode("latin-1"):
        h = ((h ^ c) * 16777619) & 0xffffffff
    return h


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class RecentsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def read(self, text, most=5):
        out = (Recent * 8)()
        data = text.encode("latin-1")
        count = self.lib.xo_recents_read(data, len(data), out, most)
        return [out[k].said() for k in range(count)]

    def test_a_line_a_thing_of_three_kinds(self):
        text = ("J|Emulator/Nintendo/SNES|Aventure.sfc|Aventure des Lucioles (Europe)\r\n"
                "F|3|734003200|Serveur/Films/Vacances|ete.mp4\r\n"
                "M|0|5120000||piste.mp3\n"
                "F|2|42|XENONOS/VIDEOS|court.avi\r\n")
        self.assertEqual(self.read(text), [
            (GAME, 0, 0, "Emulator/Nintendo/SNES", "Aventure.sfc", "Aventure des Lucioles (Europe)"),
            (FILM, NAS, 734003200, "Serveur/Films/Vacances", "ete.mp4", ""),
            (MUSIC, KEY, 5120000, "", "piste.mp3", ""),                        # At the volume's top: no folder.
            (FILM, HARD, 42, "XENONOS/VIDEOS", "court.avi", "")])
        self.assertEqual(len(self.read(text, most=2)), 2)

    def test_what_says_anything_else_is_passed_over(self):
        good = "J|place|jeu.nes|Jeu\r\n"
        for bad in ("X|0|1|a|b\r\n", "F|1|10|Disque|film.vob\r\n",            # A disc: never kept.
                    "F|4|10|a|b\r\n", "F|0|dix|a|b\r\n", "F|0|10|a\r\n", "F|0|10|a|\r\n", "J|place|jeu.nes\r\n", "J||jeu.nes|Jeu\r\n",
                    "F|0|99999999999|a|b\r\n", "J|pla\tce|jeu.nes|Jeu\r\n", "\r\n", "Emulator|jeu.nes|Jeu\r\n"):
            self.assertEqual(self.read(bad + good), [(GAME, 0, 0, "place", "jeu.nes", "Jeu")], bad)
        self.assertEqual(self.read(""), [])

    def test_written_as_it_is_read(self):
        text = ("J|Emulator/Sega/MD|Course.md|Course du Ciel\r\nF|3|734003200|Serveur/Films|ete.mp4\r\n"
                "M|2|77|XENONOS/MUSIQUE|air.wav\r\nJ|HomeBrew/NES|demo.nes|\r\n")
        out = (Recent * 8)()
        data = text.encode("latin-1")
        count = self.lib.xo_recents_read(data, len(data), out, 5)
        self.assertEqual(count, 4)
        room = ctypes.create_string_buffer(1024)
        written = self.lib.xo_recents_write(out, count, room, 1024)
        self.assertEqual(room.raw[:written].decode("latin-1"), text)
        self.assertEqual(self.lib.xo_recents_write(out, count, room, written - 1), 0)       # It does not fit: nothing.
        self.assertEqual(self.lib.xo_recents_write(out, 0, room, 16), 0)

    def test_the_latest_first_five_at_most(self):
        kept = (Recent * 5)()
        count = 0

        def note(kind, source, place, name):
            nonlocal count
            fresh = Recent(kind, source, 7, place, name, b"")
            got = self.lib.xo_recents_note(kept, count, 5, ctypes.byref(fresh))
            if got != 0xffffffff:
                count = got
            return got

        def names():
            return [kept[k].file.decode("latin-1") for k in range(count)]

        self.assertEqual(note(GAME, 0, b"NES", b"a.nes"), 1)
        self.assertEqual(note(GAME, 0, b"NES", b"a.nes"), 0xffffffff)          # The head already: nothing to write.
        self.assertEqual(note(FILM, KEY, b"Video", b"b.mp4"), 2)
        self.assertEqual(note(MUSIC, KEY, b"Audio", b"c.mp3"), 3)
        self.assertEqual(names(), ["c.mp3", "b.mp4", "a.nes"])
        self.assertEqual(note(GAME, 0, b"NES", b"a.nes"), 3)                   # Played again: back to the head, once.
        self.assertEqual(names(), ["a.nes", "c.mp3", "b.mp4"])
        self.assertEqual(note(FILM, HARD, b"Video", b"b.mp4"), 4)              # The same name on another volume: another thing.
        self.assertEqual(note(GAME, 0, b"SNES", b"a.nes"), 5)                  # In another folder too.
        self.assertEqual(note(MUSIC, NAS, b"M", b"f.mp3"), 5)                  # Full: the last one leaves.
        self.assertEqual(names(), ["f.mp3", "a.nes", "b.mp4", "a.nes", "c.mp3"])
        self.assertEqual((kept[2].source, kept[4].kind), (HARD, MUSIC))

    def test_how_far_a_film_was_left(self):
        films = [("ete.mp4", 734003200, 1440, 5400), ("Court.AVI", 42, 30, 60), ("sans-duree.mkv", 9, 100, 0), ("fini.mp4", 5, 60, 60)]
        save = struct.pack(">II", 0x58565231, len(films)) + b"".join(struct.pack(">IIII", film_sum(n), s, at, of) for n, s, at, of in films)
        part = lambda name, size, data=save: self.lib.xo_film_part(data, len(data), name, size)    # noqa: E731
        self.assertEqual(part(b"ete.mp4", 734003200), 1440 * 1000 // 5400)     # 266 thousandths.
        self.assertEqual(part(b"ETE.MP4", 734003200), 266)                     # The case aside, as the player's sum.
        self.assertEqual(part(b"court.avi", 42), 500)
        self.assertEqual(part(b"ete.mp4", 734003201), 0)                       # Another size: another film.
        self.assertEqual(part(b"autre.mp4", 734003200), 0)
        self.assertEqual(part(b"sans-duree.mkv", 9), 0)                        # Its length is not known.
        self.assertEqual(part(b"fini.mp4", 5), 0)
        self.assertEqual(part(b"ete.mp4", 734003200, b"XVR2" + save[4:]), 0)   # Not the player's save.
        self.assertEqual(part(b"ete.mp4", 734003200, struct.pack(">II", 0x58565231, 31) + save[8:]), 0)
        self.assertEqual(part(b"Court.AVI", 42, save[:8 + 16]), 0)             # Cut before it.
        self.assertEqual(part(b"ete.mp4", 734003200, save[:6]), 0)

    def test_the_menu_is_told_what_each_is(self):
        lib = self.lib
        try:
            lib.xo_menu_set_recent(0, b"Aventure", b"Super Nintendo", 64)
            lib.xo_menu_set_recent(1, b"ete", b"Film", 64)
            lib.xo_menu_set_recent(2, b"piste", b"Musique", 64)
            self.assertEqual([lib.xo_menu_recent_kind(k) for k in range(4)], [GAME, GAME, GAME, 0])   # A game, until said.
            lib.xo_menu_set_recent_more(1, FILM, 266)
            lib.xo_menu_set_recent_more(2, MUSIC, 5000)
            self.assertEqual([lib.xo_menu_recent_kind(k) for k in range(3)], [GAME, FILM, MUSIC])
            self.assertEqual([lib.xo_menu_recent_part(k) for k in range(4)], [0, 266, 1000, 0])       # A thousand at most.
            lib.xo_menu_set_recent(1, b"autre", b"Film", 64)                   # Said again: a game until said again.
            self.assertEqual((lib.xo_menu_recent_kind(1), lib.xo_menu_recent_part(1)), (GAME, 0))
        finally:
            lib.xo_menu_set_resume(b"", b"", 64)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class FoundAgainTests(unittest.TestCase):
    """A film or a sound kept is found again by its folders, on a key simulated as tests/test_files.py's."""
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    setUp = FilesTests.setUp
    tearDown = FilesTests.tearDown
    plug = FilesTests.plug
    boot = FilesTests.boot
    TREE = {"Video": {"Vacances": {"ete.mp4": b"film" * 300, "hiver.mp4": b"neige" * 100}, "seul.avi": b"x" * 64},
            "Audio": {"piste.mp3": b"son" * 50}, "racine.wav": b"RIFF" + bytes(60)}

    def path(self, room=160):
        out = ctypes.create_string_buffer(room)
        return out.value.decode("latin-1") if self.lib.xo_files_path(out, room) else None

    def chosen(self):
        pointer = self.lib.xo_files_selected()
        return ctypes.cast(pointer, ctypes.POINTER(FatEntry)).contents.name.decode("latin-1") if pointer else None

    def test_the_browser_on_it(self):
        self.plug(self.TREE)
        self.boot()
        self.assertEqual(self.lib.xo_files_open_file(KEY, b"Video/Vacances", b"ete.mp4"), 1)
        self.assertEqual((self.path(), self.chosen().lower()), ("Video/Vacances", "ete.mp4"))
        self.assertEqual(self.lib.xo_files_direct(), 1)                        # B goes back to the section.
        self.assertEqual(self.lib.xo_files_open_file(KEY, b"video/vacances", b"HIVER.MP4"), 1)       # The case aside.
        self.assertEqual(self.chosen().lower(), "hiver.mp4")
        self.assertEqual(self.lib.xo_files_open_file(KEY, b"", b"racine.wav"), 1)                    # At the key's top.
        self.assertEqual((self.path(), self.chosen().lower()), ("", "racine.wav"))
        self.assertEqual(self.lib.xo_files_open_file(KEY, b"Audio", b"piste.mp3"), 1)
        self.assertEqual(self.path(), "Audio")

    def test_not_there_any_more(self):
        self.plug(self.TREE)
        self.boot()
        self.assertEqual(self.lib.xo_files_open_file(KEY, b"Video/Vacances", b"parti.mp4"), 0)
        self.assertEqual(self.path(), "Video/Vacances")                        # Its folder is shown,
        self.assertEqual(self.lib.xo_files_direct(), 1)
        self.assertEqual(self.lib.xo_files_open_file(KEY, b"Video/Disparu", b"ete.mp4"), 0)
        self.assertEqual(self.path(), "Video")                                 # or the one reached.
        self.assertEqual(self.lib.xo_files_open_file(KEY, b"Video", b"Vacances"), 0)                 # A folder is not a file.
        self.assertEqual(self.lib.xo_files_open_file(KEY, None, b"ete.mp4"), 0)

    def test_the_folders_must_fit(self):
        self.plug(self.TREE)
        self.boot()
        self.lib.xo_files_open_file(KEY, b"Video/Vacances", b"ete.mp4")
        self.assertEqual(self.path(15), "Video/Vacances")
        self.assertIsNone(self.path(14))                                       # A sign short: not said at all.
        self.assertEqual(self.lib.xo_files_path(None, 16), 0)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class GridTests(FaceTests):
    CONSOLES = (("Super Nintendo", 61), ("Mega Drive", 48), ("PlayStation", 2), ("Game Boy", 37), ("NES", 44), ("Master System", 20))

    def setUp(self):
        self.lib.xo_shell_reset()
        self.set_consoles(self.CONSOLES)
        self.lib.xo_menu_set_favorites(14)
        self.resume = actions()

    def tearDown(self):
        self.lib.xo_shell_art_room(None, 0)
        self.lib.xo_menu_set_favorites(0)
        self.lib.xo_menu_set_consoles(None, None, 0)
        self.lib.xo_menu_set_resume(b"", b"", 64)
        super().tearDown()

    def set_consoles(self, consoles):
        self.labels = b"".join(("%s \xb7 %d jeux" % c).encode("latin-1").ljust(40, b"\0") for c in consoles)
        self.texts = b"".join(c[0].upper().encode("latin-1").ljust(40, b"\0") for c in consoles)
        self.lib.xo_menu_set_consoles(self.labels, self.texts, len(consoles))

    def games(self, count, heading=b"Super Nintendo", marks=None, consoles=None):
        self.rows = (ctypes.c_char * (64 * count))()
        for n in range(count):
            name = ("Jeu %02d (Europe)" % n).encode("latin-1")
            self.rows[n * 64:n * 64 + len(name)] = name
        self.heading = ctypes.create_string_buffer(heading)
        self.marks = (ctypes.c_char * count)(*(marks or [0] * count)) if marks is not None else None
        self.row_consoles = (ctypes.c_char * count)(*consoles) if consoles is not None else None
        self.section(2)
        self.lib.xo_menu_game_list_consoles(self.heading, ctypes.cast(self.rows, ctypes.c_void_p), 64, count, 0, self.marks, self.row_consoles)

    def view(self):
        return ctypes.cast(self.lib.xo_view_now(), ctypes.POINTER(View)).contents

    def console(self, index):
        """The menu's console (the one whose games are listed), as going to its tab makes it: by the tabs themselves."""
        self.use(ARC)
        self.games(1)
        self.press(LEFT)
        for _ in range(20):
            v = self.view()
            pointed = [k for k in range(v.tabs) if v.tab[k].flags & POINTED]
            if pointed and v.tab[pointed[0]].label == self.CONSOLES[index][0].encode("latin-1"):
                break
            self.press(DOWN)
        self.action(A)
        self.assertEqual(self.lib.xo_menu_console(), index)

    def at(self):
        v = self.view()
        return v.first + [k for k in range(v.rows) if v.row[k].flags & CHOSEN][0]

    def action(self, buttons):
        state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
        got = self.lib.xo_menu_input(ctypes.byref(state))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))
        return got

    def hit(self, x, y):
        kind, index, chosen = ctypes.c_uint32(0), ctypes.c_uint32(0), ctypes.c_uint32(0)
        found = self.lib.xo_shell_hit(x, y, ctypes.byref(kind), ctypes.byref(index), ctypes.byref(chosen))
        return (kind.value, index.value) if found else None

    def test_twelve_tiles_a_page_in_the_arc_fourteen_rows_elsewhere(self):
        self.games(30)
        v = self.view()
        self.assertEqual((v.grid, v.tabs, v.rows), (0, 0, 14))                 # Classique: rows, as before.
        self.assertIn(b"page 1 sur 3", v.place)
        self.use(ARC)
        self.games(30)
        v = self.view()
        self.assertEqual((v.grid, v.rows, v.first, v.total), (4, 12, 0, 30))
        self.assertIn(b"30 jeux", v.place)
        self.assertIn(b"page 1 sur 3", v.place)
        self.press(RB)
        self.assertEqual((self.view().first, self.at()), (12, 12))
        self.press(RB)
        self.assertEqual((self.view().first, self.view().rows), (24, 6))
        self.press(RB)
        self.assertEqual(self.view().first, 0)                                 # Round to the first page.

    def test_the_cross_goes_both_ways(self):
        self.use(ARC)
        self.games(30)
        for button, there in ((RIGHT, 1), (DOWN, 5), (UP, 1), (UP, 1), (LEFT, 0), (DOWN, 4), (DOWN, 8), (DOWN, 12), (RIGHT, 13),
                              (UP, 9), (RIGHT, 10), (RIGHT, 11), (RIGHT, 12),  # Past a row's end: the next row's first.
                              (RIGHT, 13), (LEFT, 12), (DOWN, 16), (DOWN, 20), (DOWN, 24), (DOWN, 28), (DOWN, 28),
                              (RIGHT, 29), (RIGHT, 29), (LEFT, 28), (UP, 24), (RIGHT, 25), (RIGHT, 26),
                              (DOWN, 29)):                                     # The last row is cut short: its last tile.
            self.press(button)
            self.assertEqual(self.at(), there, (button, there))
        self.assertEqual(self.lib.xo_menu_game_row(), 29)

    def test_the_tabs_the_favourites_and_every_console(self):
        self.console(0)
        self.games(30)
        v = self.view()
        self.assertEqual(v.tabs, 7)
        self.assertEqual([(v.tab[k].label, v.tab[k].detail) for k in range(7)],
                         [(b"Favoris", b"14")] + [(name.encode("latin-1"), str(count).encode()) for name, count in self.CONSOLES])
        self.assertEqual([v.tab[k].flags for k in range(7)], [0, CHOSEN, 0, 0, 0, 0, 0])      # The console shown: the first.
        self.press(RIGHT)
        self.press(LEFT)                                                       # Not from the first column: the tile before.
        self.assertEqual([self.view().tab[k].flags for k in range(7)], [0, CHOSEN, 0, 0, 0, 0, 0])
        self.press(LEFT)                                                       # From the first column: among the tabs,
        self.assertEqual(self.view().tab[1].flags, CHOSEN | POINTED)           # on the one shown.
        self.press(DOWN)
        self.press(DOWN)
        self.assertEqual([self.view().tab[k].flags for k in range(7)], [0, CHOSEN, 0, POINTED, 0, 0, 0])
        self.assertEqual(self.at(), 0)                                         # The tiles did not move.
        self.assertEqual(self.action(A), self.resume.index("XO_ACTION_CONSOLE"))
        self.assertEqual(self.lib.xo_menu_console(), 2)                        # The caller reads PlayStation's games.
        self.games(2, b"PlayStation")
        self.assertEqual([self.view().tab[k].flags for k in range(7)], [0, 0, 0, CHOSEN, 0, 0, 0])
        self.press(LEFT)
        self.press(UP)
        self.press(UP)
        self.press(UP)
        self.assertEqual(self.view().tab[0].flags, POINTED)
        self.assertEqual(self.action(A), self.resume.index("XO_ACTION_FAVORITES"))

    def test_leaving_the_tabs_and_the_tab_shown(self):
        self.console(0)
        self.games(30)
        self.press(LEFT)
        self.assertEqual(self.action(A), 0)                                    # The one shown: back to its tiles, nothing asked.
        self.assertEqual(self.view().tab[1].flags, CHOSEN)
        self.press(LEFT)
        self.press(DOWN)
        self.press(B)                                                          # B: back to the tiles, the list as it was.
        self.assertEqual([self.view().tab[k].flags for k in range(7)], [0, CHOSEN, 0, 0, 0, 0, 0])
        self.press(LEFT)
        self.press(UP)
        self.press(UP)                                                         # Round: past the first, the last.
        self.assertEqual(self.view().tab[6].flags, POINTED)
        self.press(RIGHT)                                                      # Right: the tiles again.
        self.assertEqual(self.view().tab[6].flags, 0)
        self.press(RIGHT)
        self.assertEqual(self.at(), 1)

    def test_the_favourites_list_and_the_last_games_card(self):
        self.console(0)
        self.games(3, b"Favoris", consoles=[0, 1, 4])
        v = self.view()
        self.assertEqual([v.tab[k].flags for k in range(7)], [CHOSEN, 0, 0, 0, 0, 0, 0])
        self.assertEqual([v.row[k].detail for k in range(3)], [b"Super Nintendo", b"Mega Drive", b"NES"])
        self.games(1, b"Reprendre", consoles=[3])
        self.assertEqual([self.view().tab[k].flags for k in range(7)], [0] * 7)                    # None of them.
        self.lib.xo_menu_set_favorites(0)
        self.games(5)
        v = self.view()
        self.assertEqual((v.tabs, v.tab[0].label, v.tab[0].flags), (6, b"Super Nintendo", CHOSEN))  # No favourite: no such tab.

    def test_more_consoles_than_tabs_shown(self):
        self.use(ARC)
        self.set_consoles([("Console %02d" % n, n + 1) for n in range(12)])
        self.games(4, b"Console 00")
        self.assertEqual(self.view().tabs, 8)
        self.press(LEFT)
        for _ in range(10):
            self.press(DOWN)
        v = self.view()                                                        # The eleventh tab (the favourites, then ten consoles).
        pointed = [v.tab[k].label for k in range(v.tabs) if v.tab[k].flags & POINTED]
        self.assertEqual((v.tabs, pointed), (8, [b"Console 10"]))
        self.assertEqual(self.action(A), self.resume.index("XO_ACTION_CONSOLE"))
        self.assertEqual(self.lib.xo_menu_console(), 10)

    def test_the_tiles_drawn_where_a_mouse_finds_them(self):
        self.use(ARC)
        self.games(30, marks=[1 if n in (1, 4) else 0 for n in range(30)])
        room = (ctypes.c_uint32 * (48 * 200 * 128))()
        self.lib.xo_shell_art_room(room, len(room))
        made = self.lib.xo_shell_art_made()
        for turn in range(16):
            self.draw(900000 + 16 * turn, 1, 0)
        self.assertEqual(self.lib.xo_shell_art_made(), made + 12)              # Each tile its picture, made once.
        for i in range(12):
            x, y = 376 + (i % 4) * 208, 172 + (i // 4) * 158
            self.assertEqual(self.hit(x + 95, y + 51), (TILE, i), i)
            self.assertEqual(self.hit(x + 95, y + 130), (TILE, i), i)          # Its name under it too.
        self.assertIsNone(self.hit(200, 250))                                  # The tabs: the pad's (no click yet).
        self.assertIsNone(self.hit(640, 120))
        self.lib.xo_theme_use(None)                                            # Another layout: rows, no tile.
        self.games(30)
        self.draw(910000, 1, 0)
        self.assertNotEqual((self.hit(376 + 95, 172 + 51) or (0, 0))[0], TILE)

    def test_a_click_is_the_cross_then_a(self):
        click = function(MAIN, "static void pointer_click(")
        self.assertIn("} else if (kind == XO_SHELL_HIT_TILE && chosen != 0xffffffffu) {", click)
        self.assertLess(click.index("if (row < row_now) pointer_queue(XO_PAD_UP, row_now - row);"),
                        click.index("if (col > col_now) pointer_queue(XO_PAD_RIGHT, col - col_now);"))
        self.assertLess(click.index("else if (col < col_now) pointer_queue(XO_PAD_LEFT, col_now - col);"),
                        click.index("if (row > row_now) pointer_queue(XO_PAD_DOWN, row - row_now);"))
        # The same presses here: from any tile of a page to any other, never to the tabs.
        self.use(ARC)
        self.games(11)
        for start in range(11):
            for target in range(11):
                self.games(11)
                for _ in range(start):
                    self.press(RIGHT)
                self.assertEqual(self.at(), start)
                row, col, row_now, col_now = target // 4, target % 4, start // 4, start % 4
                presses = [UP] * max(0, row_now - row) + [RIGHT] * max(0, col - col_now) + [LEFT] * max(0, col_now - col) \
                    + [DOWN] * max(0, row - row_now)
                for button in presses:
                    self.press(button)
                self.assertEqual(self.at(), target, (start, target))
                self.assertFalse(any(self.view().tab[k].flags & POINTED for k in range(self.view().tabs)), (start, target))


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class LaunchTests(FaceTests):
    def setUp(self):
        self.lib.xo_shell_reset()
        self.room = (ctypes.c_uint32 * (48 * 200 * 128))()
        self.lib.xo_shell_art_room(self.room, len(self.room))

    def tearDown(self):
        self.lib.xo_shell_launching(b"", b"")
        self.lib.xo_shell_art_room(None, 0)
        self.lib.xo_menu_set_consoles(None, None, 0)
        super().tearDown()

    def launch(self, name, w=200, h=128):
        words = (ctypes.c_uint32 * (w * h))()
        x, y, sw, sh = ctypes.c_int(0), ctypes.c_int(0), ctypes.c_uint32(0), ctypes.c_uint32(0)
        self.lib.xo_shell_launch_from(name, words, w, h, ctypes.byref(x), ctypes.byref(y), ctypes.byref(sw), ctypes.byref(sh))
        return list(words), (x.value, y.value, sw.value, sh.value)

    def hit(self, x, y):
        kind, index, chosen = ctypes.c_uint32(0), ctypes.c_uint32(0), ctypes.c_uint32(0)
        return self.lib.xo_shell_hit(x, y, ctypes.byref(kind), ctypes.byref(index), ctypes.byref(chosen))

    def test_from_the_card_chosen(self):
        self.use(ARC)
        self.section(3)
        self.press(RIGHT)                                                      # Its second card.
        self.draw(1000000, 0, 0)
        words, place = self.launch(b"CINEMA.XOA")
        self.assertEqual(place, (96 + 222, 298 - 6, 200, 128))                 # Where that card is: raised, as chosen.
        self.assertEqual(words[0] >> 24, 0)                                    # Square corners: it will fill the screen.
        self.assertEqual({w >> 24 for w in words}, {0})
        again, _ = self.launch(b"AUTRE.XOA")
        self.assertEqual(words, again)                                         # The card's own picture, whatever the name.
        self.section(4)
        self.draw(1002000, 0, 0)
        other, place = self.launch(b"CINEMA.XOA")
        self.assertEqual(place, (96, 292, 200, 128))
        self.assertNotEqual(words, other)

    def test_from_the_middle_when_no_card_was_drawn(self):
        self.lib.xo_theme_use(None)                                            # Another layout: no card of the arc.
        self.section(3)
        self.draw(1010000, 0, 0)
        words, place = self.launch(b"Aventure des Lucioles (Europe)")
        self.assertEqual(place, (640 - 100, 360 - 64, 200, 128))
        self.assertEqual({w >> 24 for w in words}, {0})
        same, _ = self.launch(b"Aventure des Lucioles [!]")
        self.assertEqual(words, same)                                          # The name up to its first mark.
        other, _ = self.launch(b"Baie des Com\xe8tes")
        self.assertNotEqual(words, other)

    def test_from_the_tile_chosen_its_own_picture(self):
        self.use(ARC)
        labels = b"Super Nintendo \xb7 61 jeux".ljust(40, b"\0")
        self.lib.xo_menu_set_consoles(labels, b"SUPER NINTENDO".ljust(40, b"\0"), 1)
        rows = (ctypes.c_char * (64 * 6))()
        for n in range(6):
            name = ("Jeu %02d (Europe)" % n).encode("latin-1")
            rows[n * 64:n * 64 + len(name)] = name
        heading = ctypes.create_string_buffer(b"Super Nintendo")
        self.section(2)
        self.lib.xo_menu_game_list_consoles(heading, ctypes.cast(rows, ctypes.c_void_p), 64, 6, 0, None, None)
        for _ in range(5):
            self.press(RIGHT)
        self.draw(1020000, 1, 0)
        words, place = self.launch(b"Jeu 05 (Europe)")
        self.assertEqual(place, (376 + 208, 172 + 158 - 4, 190, 102))          # The sixth tile: second row, second column.
        self.lib.xo_theme_use(None)
        self.section(3)
        self.draw(1021000, 0, 0)                                               # No tile drawn any more:
        named, _ = self.launch(b"Jeu 05 (Europe)")
        self.assertEqual(words, named)                                         # the picture its name gives is the same one.

    def test_the_launchs_own_face(self):
        self.use(ARC)
        self.section(3)
        menu = self.draw(1030000, 0, 0)
        self.assertTrue(self.hit(96 + 100, 360))
        self.lib.xo_shell_launching(b"Aventure des Lucioles (Europe)", b"Super Nintendo")
        face = self.draw(1030100, 0, 0)
        self.assertNotEqual(face, menu)
        self.assertFalse(self.hit(96 + 100, 360))                              # Nothing of the menu: no card, no bar,
        pitch = self.k.c.pitch
        for x, y in ((100, 40), (1180, 40), (640, 200), (196, 360)):
            self.assertEqual(self.k.buf[reference_index(x, y, pitch)], 0, (x, y))
        ink = [x for y in range(520, 570, 3) for x in range(96, 1184) if self.k.buf[reference_index(x, y, pitch)] >> 8 == 0xffffff]
        self.assertTrue(ink)
        self.assertLess(abs(min(ink) + max(ink) - 1280), 40)                   # the name, about the middle,
        self.lib.xo_shell_launching(b"Aventure des Lucioles", b"Super Nintendo")
        self.assertEqual(self.draw(1030100, 0, 0), face)                       # up to its first mark.
        self.lib.xo_shell_launching(b"Baie des Com\xe8tes", b"NES")
        self.assertNotEqual(self.draw(1030100, 0, 0), face)
        self.lib.xo_shell_launching(b"", b"")
        self.assertEqual(self.draw(1030000, 0, 0), menu)                       # "": the menu again.


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class CardTests(FaceTests):
    def tearDown(self):
        self.lib.xo_shell_art_room(None, 0)
        self.lib.xo_menu_set_resume(b"", b"", 64)
        super().tearDown()

    def test_a_films_line_under_its_card(self):
        self.lib.xo_shell_reset()
        self.use(ARC)
        self.lib.xo_menu_set_recent(0, b"ete", b"Film", 64)
        self.lib.xo_menu_set_recent(1, b"piste", b"Musique", 64)
        self.lib.xo_menu_set_recent_more(0, FILM, 0)
        self.lib.xo_menu_set_recent_more(1, MUSIC, 0)
        self.section(1)
        self.section(0)
        self.press(RIGHT)                                                      # The second card chosen: the first is plain.
        without = self.draw(1100000, 0, 0)
        self.lib.xo_menu_set_recent_more(0, FILM, 500)
        half = self.draw(1100000, 0, 0)
        self.assertNotEqual(half, without)
        pitch = self.k.c.pitch
        y = 298 + 128 - 6                                                      # The line: 7 points above the card's bottom.
        lit = lambda frame: [x for x in range(96, 296) if frame[reference_index(x, y, pitch) * 4:reference_index(x, y, pitch) * 4 + 4]  # noqa: E731
                             != without[reference_index(x, y, pitch) * 4:reference_index(x, y, pitch) * 4 + 4]]
        changed = lit(half)
        self.assertLess(abs(min(changed) - 110), 3)                            # From 14 inside the card,
        self.assertLess(abs(max(changed) - (110 + 172)), 3)                    # the whole line's way (what is left is paler).
        # A in a film's card: the files' screen, for the caller to open the browser on it; in a game's: the menu's.
        resume = actions().index("XO_ACTION_RESUME")
        self.press(LEFT)
        state = PadState(1, A, 0, 0, 0, 0, 0, 0)
        self.assertEqual(self.lib.xo_menu_input(ctypes.byref(state)), resume)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_recent_chosen()), (FILES_SCREEN, 0))

    def test_a_film_or_a_sound_given_to_its_player_is_kept(self):
        for start, kind in (("static void open_media(void) {", "XO_RECENT_MUSIC"), ("static void open_video(void) {", "XO_RECENT_FILM")):
            body = function(MAIN, start)
            self.assertEqual(body.count("media_played(file, %s);" % kind), 2, start)      # A new player, and one that waited.
        played = function(MAIN, "static void media_played(const struct xo_fat_entry *file, u32 kind) {")
        self.assertIn("if (!file || source == XO_DISK_DISC) return;", played)             # Never from a disc.
        self.assertIn("if (!xo_files_path(r.place, sizeof(r.place))) return;", played)
        again = MAIN[MAIN.index("} else if (action == XO_ACTION_RESUME) {"):]
        again = again[:again.index("} else if (action == XO_ACTION_GAME_FAVORITE) {")]
        self.assertIn("if (xo_files_open_file(r->source, r->place, r->file)) {", again)
        self.assertLess(again.index("xo_nas_focus(&nas, XO_NAS_ALL);"), again.index("xo_files_open_file("))
        parts = function(MAIN, "static void recent_parts(void) {")
        self.assertIn('xo_save_read(fs, folder, "CINEMA.SAV", save, sizeof(save), &length);', parts)
        self.assertIn("if (!films || !fs) return;", parts)                                # Nothing read without a film kept.
        self.assertIn("if (recent_parts_due && !loop.app_running && !loop.working && !ui_quiet) recent_parts();", MAIN)


class SourceTests(unittest.TestCase):
    def test_the_launch_is_the_chips(self):
        compose = function(MAIN, "static u32 chip_ui_compose(u32 target) {")
        layer = compose.index("xo_xe_scene_draw(chip_ui.mesh, chip_pose, chip_light, (u32)chip_ui.layer)")
        self.assertLess(compose.index("if (launch.on == 2u && !chip_launch_draw()) return 0xf8u;"), layer)      # There: under the words.
        self.assertGreater(compose.index("if (launch.on == 1u && !chip_launch_draw()) return 0xf8u;"), layer)   # On its way: over the menu.
        start = "static void launch_show(const char *file) {"                    # The second one: the first is the build without a menu.
        show = MAIN[MAIN.index(start, MAIN.index(start) + 1):]
        show = show[:show.index(NL + "}" + NL) + 3]
        self.assertIn("if (!ui.on || ui.resting || !chip_ui.on || chip_ui.lost || !slide.tint_right || !xo_menu_motion()", show)
        self.assertIn("|| xo_theme_value(XO_THEME_LAYOUT) != 3u || loop.app_running)", show)
        self.assertLess(show.index("launch.on = 1;"), show.index("launch.on = 2;"))
        self.assertLess(show.index("launch.on = 2;"), show.index("xo_shell_launching(launch.name, launch.detail);"))
        run = function(MAIN, "static void run_program(struct xo_fat *fs, const struct xo_fat_entry *file, u32 source, u32 directory, u32 media) {")
        self.assertLess(run.index("launch_show(name);"), run.index("lost_came_back();"))
        self.assertEqual(MAIN.count("launch_end();                               /* V1.77.0. */"), 4)     # After each launch.
        discs = function(MAIN, "static u32 chip_arc_discs_draw(void) {")
        self.assertIn("if (!arc.on || launch.on == 2u) return 1;", discs)
        self.assertIn('xo_netlog_line("LANCEMENT : L\'IMAGE A PRIS L\'ECRAN");', show)

    def test_a_film_the_new_word_in_every_language(self):
        for path in sorted((ROOT / "langues").glob("*.TXT")):
            lines = path.read_bytes().decode("latin-1").splitlines()
            self.assertEqual(len([line for line in lines if line.startswith("Film=") and len(line) > 5]), 1, path.name)

    def test_the_version(self):
        self.assertIn('#define XO_VERSION "V1.', (ROOT / "include/version.h").read_text(encoding="utf-8"))
        self.assertIn("static u32 list_grid(void) { return xo_theme_value(XO_THEME_LAYOUT) == 3u; }", MENU)


if __name__ == "__main__":
    unittest.main()

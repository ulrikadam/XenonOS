"""V1.34.0 (the user's "dans les listes des ROM c'est difficile de naviguer : ajoute les boutons RB/LB pour changer
de page et aussi une touche pour ouvrir le clavier et lancer une recherche (on réutilisera ça aussi quand on
implémentera les connexions serveur/réseau)", "en haut près de CPU et RAM ajouter des pictos si un clavier ou une
souris est connecté et le nombre de manettes connectées"), against the kernel's own code built for the PC:

- a name and a search (kernel/games.c, xo_games_match): every word, anywhere, the case and the accents aside;
- the list of a console's games (kernel/menu.c): LB and RB from page to page, the last to the first and back;
  X opens the keyboard on the screen, START searches, B gives it up; the rows found, their pages, the game each
  one is; B gives the whole list back, the cursor on its game; a new list has no search; without its room X does
  nothing; the keyboard's screens, said once (xo_menu_typing) for the drawing and the USB keyboard;
- a key of two buttons in a page's description ("LB RB : Page");
- the top bar (kernel/shell.c): a keyboard, a mouse and the number of pads, each drawn in the bar only;
- what is plugged in (kernel/usb.c): a mouse followed, the pads that have a player's light, with the USB
  simulator; by the form, kernel/main.c: the top bar told, the search's room borrowed with the list, the search
  never in the journal.
The names here are made up: never a user's games."""
import ctypes
import os
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import test_menu  # noqa: E402
from native_video import Config, MenuInfo, load_renderer  # noqa: E402
from test_interface import Canvas, Status, View, reference_index  # noqa: E402
from test_v1140 import UsbBase  # noqa: E402
from test_v1260 import Game  # noqa: E402
from usb_sim import OHCI, Mouse, wired_pad, Keyboard  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
MENU = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
MENU_H = (ROOT / "include/menu.h").read_text(encoding="utf-8")
USB = (ROOT / "kernel/usb.c").read_text(encoding="utf-8")
NL = chr(10)
A, B, X, Y, START, UP, DOWN, LEFT, RIGHT, LB, RB = (0x1000, 0x2000, 0x4000, 0x8000, 0x0010, 0x0001, 0x0002, 0x0004,
                                                     0x0008, 0x0100, 0x0200)
GAMES_SECTION = 2
XO_TEXT_SEARCH = 1
VIEW_BUTTONS = 0x80000000
BUTTON_A, BUTTON_B, BUTTON_X, BUTTON_Y, BUTTON_LB, BUTTON_RB, BUTTON_START = 0, 1, 2, 3, 4, 5, 6


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


def number_of(enum_start, name):
    body = MENU_H[MENU_H.index(enum_start):]
    names = re.findall(r"\bXO_[A-Z0-9_]+\b", re.sub(r"/\*.*?\*/", "", body[:body.index("};")], flags=re.S))
    return names.index(name)


SCREEN = lambda name: number_of("enum { XO_MENU_MAIN", name)
ACTION = lambda name: number_of("enum { XO_ACTION_NONE", name)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class MatchTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def match(self, label, query):
        return self.lib.xo_games_match(label.encode("latin-1"), query.encode("latin-1"))

    def test_every_word_anywhere_the_case_and_the_accents_aside(self):
        for label, query, want in (("Aventure de l'\xe9t\xe9 (E) [!]", "aventure", 1), ("Aventure de l'\xe9t\xe9", "ETE", 1),
                                   ("Aventure de l'\xe9t\xe9", "\xe9t\xe9 aventure", 1), ("Aventure", "aventures", 0),
                                   ("Course 2", "course 3", 0), ("Course 2", "  course   2  ", 1), ("Course", "", 1),
                                   ("Course", "   ", 1), ("Course", "cours", 1), ("", "a", 0), ("Les 3 Rois", "3", 1),
                                   ("a" * 70 + "zz", "zz", 0)):                    # 63 characters looked at.
            self.assertEqual(self.match(label, query), want, (label, query))
        self.assertEqual(self.lib.xo_games_match(None, b"a"), 0)
        self.assertEqual(self.lib.xo_games_match(b"a", None), 0)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ListTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        test_menu.MenuTests.setUpClass.__func__(cls)

    def setUp(self):
        test_menu.MenuTests.setUp(self)
        self.kept = []
        self.room = (ctypes.c_uint32 * 64)()
        self.lib.xo_menu_set_search_room(self.room, 64)

    def tearDown(self):
        self.lib.xo_menu_set_search_room(None, 0)

    lines = test_menu.MenuTests.lines
    press = test_menu.MenuTests.press

    def list(self, labels, marks=None):
        games = (Game * max(len(labels), 1))()
        for i, label in enumerate(labels):
            games[i].label = label.encode("latin-1")
        self.kept.append(games)
        start = ctypes.cast(ctypes.byref(games, Game.label.offset), ctypes.c_void_p)
        if marks is None:
            self.lib.xo_menu_game_list(b"NES", start, ctypes.sizeof(Game), len(labels), 0)
        else:
            self.kept.append(marks)
            self.lib.xo_menu_game_list_marked(b"NES", start, ctypes.sizeof(Game), len(labels), 0, marks)

    def forty(self):
        self.list(["Course %02d" % i if i % 4 == 0 else "Jeu %02d" % i for i in range(40)])

    def rows(self):
        return [l[2:] for l in self.lines() if l.startswith(("> ", "  "))]

    def chosen(self):
        return next(l[2:] for l in self.lines() if l.startswith("> "))

    def search(self, text):
        self.assertEqual(self.press(X), 0)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_typing(), self.lib.xo_menu_text_for()),
                         (SCREEN("XO_MENU_ASK_TEXT"), 1, XO_TEXT_SEARCH))
        for _ in range(70):                                         # What was there, erased.
            self.press(X)
        for ch in text:
            self.lib.xo_keyboard_type(ord(ch))
        self.assertEqual(self.press(START), 0)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_typing()), (SCREEN("XO_MENU_GAME_LIST"), 0))

    def test_lb_and_rb_from_page_to_page(self):
        self.forty()
        self.assertEqual(self.lines()[1], "40 JEUX   PAGE 1 SUR 3")
        for buttons, row, page in ((RB, 14, 2), (RB, 28, 3), (RB, 0, 1), (LB, 28, 3), (DOWN, 29, 3), (LB, 14, 2),
                                   (LB, 0, 1), (UP, 39, 3)):
            self.press(buttons)
            self.assertEqual(self.lib.xo_menu_game_row(), row, buttons)
            self.assertEqual(self.lines()[1], "40 JEUX   PAGE %d SUR 3" % page)
        self.assertIn("LB RB : PAGE   X : CHERCHER", self.lines())
        self.list(["Jeu %d" % i for i in range(5)])                       # One page: not said.
        self.assertEqual(self.lines()[1], "5 JEUX")
        self.press(RB)
        self.assertEqual(self.lib.xo_menu_game_row(), 0)

    def test_a_search_its_rows_and_back_to_the_whole_list(self):
        self.forty()
        self.press(DOWN)
        self.search("course")
        self.assertEqual(self.lines()[1:3], ["RECHERCHE : COURSE", "10 JEUX SUR 40"])
        self.assertEqual(self.rows(), ["COURSE %02d" % i for i in range(0, 40, 4)])
        self.assertEqual(self.lib.xo_menu_search(), b"course")
        self.assertEqual(self.lib.xo_menu_game_row(), 0)                   # The first found.
        self.press(DOWN)
        self.assertEqual((self.lib.xo_menu_game_row(), self.chosen()), (4, "COURSE 04"))   # The game it is.
        self.assertEqual((self.lib.xo_menu_game_near(1), self.lib.xo_menu_game_near(-1), self.lib.xo_menu_game_near(2)),
                         (8, 0, 12))
        self.press(UP)
        self.press(UP)
        self.assertEqual(self.lib.xo_menu_game_row(), 36)                  # Round, among those found.
        self.assertEqual(self.lib.xo_menu_game_near(1), 0xffffffff)
        self.assertEqual(self.press(A), ACTION("XO_ACTION_GAME_CARD"))
        self.assertEqual(self.press(START), ACTION("XO_ACTION_GAME_PLAY"))
        self.assertEqual(self.lib.xo_menu_game_row(), 36)
        self.assertEqual(self.lines()[-1], "A : FICHE   START : JOUER   Y : FAVORI   B : TOUTE LA LISTE")
        self.assertEqual(self.press(B), 0)                                 # The whole list, on its game.
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_search(), self.chosen()),
                         (SCREEN("XO_MENU_GAME_LIST"), b"", "COURSE 36"))
        self.assertEqual(self.lines()[1], "40 JEUX   PAGE 3 SUR 3")
        self.assertEqual(self.lib.xo_menu_game_near(1), 37)
        self.assertEqual(self.press(B), 0)
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_MAIN"))

    def test_words_accents_nothing_found_and_given_up(self):
        self.list(["\xc9t\xe9 indien", "Hiver", "Un \xe9t\xe9 de plus", "Printemps"], marks=b"\x00\x00\x01\x00")
        self.search("ete")
        self.assertEqual(self.rows(), ["ETE INDIEN", "* UN ETE DE PLUS"])          # Its mark kept.
        self.search("\xc9t\xe9 plus")
        self.assertEqual(self.rows(), ["* UN ETE DE PLUS"])
        self.assertEqual(self.lib.xo_menu_game_row(), 2)
        self.search("automne")
        self.assertEqual(self.rows(), [])
        self.assertIn("AUCUN JEU NE CORRESPOND A LA RECHERCHE.", self.lines())
        for buttons in (A, START, Y, DOWN, RB):
            self.assertEqual(self.press(buttons), 0)
        self.assertEqual(self.lib.xo_menu_game_row(), 2)                   # The game chosen before stays.
        self.search("")                                                   # Nothing typed: the whole list.
        self.assertEqual((len(self.rows()), self.lib.xo_menu_search()), (4, b""))
        self.press(X)
        self.lib.xo_keyboard_type(ord("h"))
        self.assertEqual(self.press(B), 0)                                 # Given up: nothing changes.
        self.assertEqual((self.lib.xo_menu_screen(), len(self.rows())), (SCREEN("XO_MENU_GAME_LIST"), 4))
        self.search("hiver")
        self.list(["A", "B"])                                              # A new list: no search.
        self.assertEqual((self.rows(), self.lib.xo_menu_search()), (["A", "B"], b""))

    def test_more_found_than_its_room(self):
        self.lib.xo_menu_set_search_room(self.room, 3)
        self.forty()
        self.search("jeu")
        self.assertEqual(self.lines()[2], "3 JEUX SUR 40")

    def test_without_its_room_x_does_nothing(self):
        self.lib.xo_menu_set_search_room(None, 0)
        self.forty()
        self.assertEqual(self.press(X), 0)
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_GAME_LIST"))
        self.assertIn("LB RB : PAGE", self.lines())
        self.assertNotIn("LB RB : PAGE   X : CHERCHER", self.lines())

    def test_the_keys_described_for_the_drawing(self):
        self.forty()
        v = View.from_address(self.lib.xo_view_now())
        keys = [(v.key[i].button, v.key[i].label.decode("latin-1")) for i in range(v.keys)]
        self.assertEqual(keys, [(BUTTON_A, "Fiche"), (BUTTON_START, "Jouer"), (BUTTON_Y, "Favori"), (BUTTON_X, "Chercher"),
                                (VIEW_BUTTONS | 1 << BUTTON_LB | 1 << BUTTON_RB, "Page"), (BUTTON_B, "Retour")])
        self.assertEqual(v.place, b"40 jeux \xb7 page 1 sur 3")
        self.search("course")
        v = View.from_address(self.lib.xo_view_now())
        self.assertEqual(v.place, b"\xab course \xbb : 10 jeux sur 40")
        self.assertEqual(v.key[v.keys - 1].label, b"Toute la liste")

    def test_a_key_of_several_buttons_and_what_is_refused(self):
        self.lib.xo_view_begin(1, 16, b"Essai")
        for button in (VIEW_BUTTONS | 1 << BUTTON_LB | 1 << BUTTON_RB, VIEW_BUTTONS, VIEW_BUTTONS | 1 << 12, 10, BUTTON_A):
            self.lib.xo_view_key(button, b"x")
        v = View.from_address(self.lib.xo_view_now())
        self.assertEqual([v.key[i].button for i in range(v.keys)], [VIEW_BUTTONS | 1 << BUTTON_LB | 1 << BUTTON_RB, BUTTON_A])


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class TopBarTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        self.k = Canvas(self.lib, 1280, 720)
        self.text_config = Config(0x1e000000, 1280, 720, 1280, 1280 * 736 * 4)
        self.text = (ctypes.c_uint32 * (self.text_config.bytes // 4))()
        self.assertEqual(self.lib.xo_console_init(ctypes.byref(self.text_config), self.text, self.text_config.bytes,
                                                  0x00102030), 0)
        self.lib.xo_menu_start(ctypes.byref(MenuInfo(0, 0x1000, 0, self.k.c)))
        self.lib.xo_shell_reset()

    def face(self, keyboard=0, mouse=0, pads=0):
        status = Status(b"21:30", b"V1.34.0", b"", 1, 54, 12, 23, 0, b"", 0, 0, 0, keyboard, mouse, pads)
        for now in (5000, 65000):
            ctypes.memset(self.k.buf, 0, ctypes.sizeof(self.k.buf))
            self.lib.xo_shell_face(self.k.canvas, now, 0, ctypes.byref(status), 0)
        return bytes(self.k.buf)

    def changed(self, a, b):
        pitch = self.k.c.pitch
        at = {i // 4 for i in range(0, len(a), 4) if a[i:i + 4] != b[i:i + 4]}
        where = {}
        for y in range(720):
            for x in range(1280):
                if reference_index(x, y, pitch) in at:
                    where.setdefault("x", []).append(x)
                    where.setdefault("y", []).append(y)
        return (min(where["x"]), max(where["x"]), min(where["y"]), max(where["y"])) if where else None

    def test_a_keyboard_a_mouse_and_the_pads_in_the_bar_only(self):
        nothing = self.face()
        self.assertEqual(self.face(), nothing)
        boxes = {}
        for name, args in (("pads", (0, 0, 2)), ("mouse", (0, 1, 0)), ("keyboard", (1, 0, 0))):
            box = self.changed(nothing, self.face(*args))
            self.assertIsNotNone(box, name)
            self.assertTrue(28 <= box[2] and box[3] < 28 + 36, (name, box))          # The bar's height.
            self.assertTrue(box[1] < 1280 - 64 - 200, (name, box))                  # Left of the clock and the Wi-Fi.
            boxes[name] = box
        self.assertNotEqual(self.face(0, 0, 1), self.face(0, 0, 3))               # Their number.
        every = self.changed(nothing, self.face(1, 1, 2))                       # All three, side by side.
        self.assertGreater(every[1] - every[0], sum(b[1] - b[0] for b in boxes.values()), (every, boxes))


class PluggedTests(UsbBase):
    """kernel/usb.c: what the top bar is told, with the USB simulator."""

    def test_a_mouse_a_keyboard_and_the_pads(self):
        self.sim.devices[OHCI[0]].plug(0, wired_pad())
        self.sim.devices[OHCI[0]].plug(1, wired_pad())
        self.sim.devices[OHCI[0]].plug(2, Mouse(), low_speed=True)
        self.sim.devices[OHCI[1]].plug(0, Keyboard())
        self.start()
        self.sim.delay(3)
        self.turns(3)
        self.assertEqual((self.lib.xo_usb_mouse_there(), self.lib.xo_usb_keyboard(), self.lib.xo_usb_pads()), (1, 1, 2))
        self.sim.devices[OHCI[0]].unplug(1)
        self.sim.devices[OHCI[0]].unplug(2)
        self.lib.xo_usb_poll()
        self.assertEqual((self.lib.xo_usb_mouse_there(), self.lib.xo_usb_pads()), (0, 1))
        self.sim.devices[OHCI[0]].unplug(0)
        self.lib.xo_usb_poll()
        self.assertEqual((self.lib.xo_usb_mouse_there(), self.lib.xo_usb_pads()), (0, 0))     # Nothing left.


class FormTests(unittest.TestCase):
    def test_the_top_bar_told_and_read_only(self):
        status = function(MAIN, "static void ui_status(struct xo_shell_status *s, u32 page) {")
        for line in ("s->keyboard = xo_usb_keyboard();", "s->mouse = xo_usb_mouse_there();", "s->pads = xo_usb_pads();"):
            self.assertIn(line, status)
        self.assertIn("u32 xo_usb_mouse_there(void) { return mouse.bound; }", USB)
        pads = function(USB, "u32 xo_usb_pads(void) {")
        self.assertIn("count += xo_usb_player(player) != 0;", pads)
        block = USB[USB.rindex("#ifndef XO_IN_LOADER", 0, USB.index("u32 xo_usb_pads(void) {")):USB.index("u32 xo_usb_pads(void) {")]
        self.assertNotIn("#endif", block)                                         # Out of the small loader.

    def test_the_search_s_room_and_never_in_the_journal(self):
        room = function(MAIN, "static void search_room(void) {")
        self.assertIn("xo_heap_take(XO_GAMES_MOST * sizeof(u32), XO_OWNER_KERNEL);", room)
        self.assertIn("xo_menu_set_search_room(shelf.found, shelf.found ? XO_GAMES_MOST : 0u);", room)
        self.assertEqual(MAIN.count("    search_room();\n"), 2)                       # With the list's, both ways.
        self.assertNotIn("xo_menu_search(", MAIN)                                     # Never read by the kernel,
        self.assertNotIn("netlog", MENU)                                              # nor logged by the menu.
        asked = function(MENU, "    case XO_MENU_ASK_TEXT: {")
        self.assertIn("xo_keyboard_close();", asked)
        self.assertIn("for (u32 i = 0; i <= n; ++i) typed[i] = 0;", asked)          # The copy wiped.

    def test_the_keyboard_s_screens_said_once(self):
        typing = function(MENU, "u32 xo_menu_typing(void) {")
        for screen in ("XO_MENU_KEYBOARD", "XO_MENU_WIFI_PASSWORD", "XO_MENU_RENAME", "XO_MENU_ASK_TEXT"):
            self.assertIn(screen, typing)
        self.assertIn("u32 typing = !loop.app_running && xo_menu_typing();", MAIN)
        shell = (ROOT / "kernel/shell.c").read_text(encoding="utf-8")
        self.assertIn("    if (xo_menu_typing()) {", shell)
        self.assertNotIn("screen == XO_MENU_RENAME", shell)


if __name__ == "__main__":
    unittest.main()

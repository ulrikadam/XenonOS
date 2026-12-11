"""V1.50.0 (the user's "je veux que tu améliores l'affichage des fiches ROM et pour les favoris aussi, et afficher de
quelle console elles viennent"), against the kernel's own code built for the PC:

- a game's card (kernel/menu.c): the console it comes from said under its title ("Nintendo · Super Nintendo"), its
  logo (else its platform's) and its name under the picture, a favourite marked there; its facts as rows (the
  fact's name, its value), then its summary; the text screen says the same; the card of before
  (xo_menu_game_card) as it was;
- the favourites' list: each row's console on its row and on the text screen, how many consoles above the list,
  the chosen one's console above its picture's lines; a console's own list as before;
- the drawing (kernel/shell.c): the facts in a table, the summary one paragraph cut with "..." where the room
  ends, the saved game's line kept at the bottom; the logo drawn whole, once, under the picture; one room for the
  lines cut, the summary read where it is, nothing copied;
- by the form, kernel/main.c: the facts, the summary cut into the card's lines before the facts are written where
  it was; the favourites' consoles given; the journal names nothing.
The names, pictures and logos here are made up: never a user's games, cards or logos."""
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
from test_interface import Canvas, Status, View  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
SHELL = (ROOT / "kernel/shell.c").read_text(encoding="utf-8")
NL = chr(10)
WIDTH = 64                                      # XO_MENU_CARD_WIDTH
NORMAL, DIM, ALERT, GOOD, STRONG = range(5)     # XO_TONE_*
VIEW_LIST, VIEW_TEXT = 1, 2
SHOWN = 2
ORDER_TEXT, ORDER_PICTURE = 5, 9                # kernel/paint.c
LOGO_WORD = 0x00123456


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


class Tail(ctypes.Structure):                   # include/view.h, after `empty`.
    _fields_ = [("picture", ctypes.c_void_p), ("picture_width", ctypes.c_uint32), ("picture_height", ctypes.c_uint32),
                ("picture_state", ctypes.c_uint32), ("badge_logo", ctypes.c_void_p), ("badge_width", ctypes.c_uint32),
                ("badge_height", ctypes.c_uint32), ("badge_favorite", ctypes.c_uint32), ("badge", ctypes.c_char * 112)]


class Order(ctypes.Structure):                  # include/paint.h
    _fields_ = [("kind", ctypes.c_uint32), ("x", ctypes.c_int), ("y", ctypes.c_int), ("w", ctypes.c_int),
                ("h", ctypes.c_int), ("r", ctypes.c_int), ("t", ctypes.c_int), ("rgb", ctypes.c_uint32),
                ("alpha", ctypes.c_uint32), ("index", ctypes.c_uint32), ("text", ctypes.c_uint32),
                ("data", ctypes.c_void_p)]


class Orders(ctypes.Structure):
    _fields_ = [("orders", ctypes.c_uint32), ("text_used", ctypes.c_uint32), ("lost", ctypes.c_uint32),
                ("order", Order * 1024), ("text", ctypes.c_char * 16384)]


class Shelf:
    """Three consoles of two platforms; a made-up logo for the second (and the first's platform's, maybe)."""

    def __init__(self, lib, platform_logo=False):
        self.lib, self.kept = lib, []
        labels = ["NES \xb7 3 jeux", "Super Nintendo \xb7 5 jeux", "Mega Drive \xb7 1 jeu"]
        lib.xo_menu_set_consoles(self.texts(labels, 40), self.texts([l.split(" \xb7")[0].upper() for l in labels], 40), 3)
        lib.xo_menu_set_console_places(self.texts(["Nintendo", "Nintendo", "Sega"], 40), bytes(3), 3)
        self.logo = (ctypes.c_uint32 * (30 * 12))(*([LOGO_WORD] * (30 * 12)))
        self.platform = (ctypes.c_uint32 * (20 * 10))(*([0x00654321] * 200))
        consoles = (ctypes.c_void_p * 3)(None, ctypes.cast(self.logo, ctypes.c_void_p), None)
        sizes = (ctypes.c_uint32 * 3)(0, 30 | 12 << 16, 0)
        makers = (ctypes.c_void_p * 3)(ctypes.cast(self.platform, ctypes.c_void_p) if platform_logo else None, None, None)
        maker_sizes = (ctypes.c_uint32 * 3)(20 | 10 << 16 if platform_logo else 0, 0, 0)
        self.kept += [consoles, sizes, makers, maker_sizes]
        lib.xo_menu_set_logos(consoles, sizes, makers, maker_sizes, 3)

    def texts(self, texts, width=WIDTH):
        data = b"".join(t.encode("latin-1").ljust(width, b"\0") for t in texts)
        self.kept.append(data)
        return data

    def keep(self, data):
        self.kept.append(data)
        return data

    def console_list(self, marks=(1, 0, 0)):
        self.lib.xo_menu_game_list_marked(b"Super Nintendo", self.texts(["Jeu un", "Jeu deux", "Jeu trois"]), WIDTH, 3, 0,
                                          self.keep(bytes(marks)))

    def card(self, console=1, saved=1, summary=("Un r\xe9sum\xe9", "en deux.")):
        facts = self.texts(["Ann\xe9e", "1993", "Joueurs", "1 \xe0 2", "Genre", "Plateforme", "Fichier", "UN.SFC"])
        self.lib.xo_menu_game_card_facts(b"Jeu un", b"ancien lieu", facts, 4, console, self.texts(summary), len(summary), saved)

    def favourites(self, first=0):
        self.lib.xo_menu_game_list_consoles(b"Favoris", self.texts(["Jeu un", "Jeu deux", "\xc9cho", "Jeu quatre"]), WIDTH, 4,
                                            first, self.keep(bytes((1, 1, 1, 1))), self.keep(bytes((1, 1, 2, 0))))


def described(lib):
    address = lib.xo_view_now()
    view = View.from_address(address)
    tail = ctypes.sizeof(View)
    tail += (-tail) % 8
    return view, Tail.from_address(address + tail)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class MenuTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        test_menu.MenuTests.setUpClass.__func__(cls)

    def setUp(self):
        test_menu.MenuTests.setUp(self)

    lines = test_menu.MenuTests.lines

    def test_a_card_its_console_its_facts_its_summary(self):
        shelf = Shelf(self.lib)
        shelf.console_list()
        shelf.card()
        view, tail = described(self.lib)
        self.assertEqual(view.kind, VIEW_TEXT)
        self.assertEqual(view.title, b"Jeu un")
        self.assertEqual(view.place.decode("latin-1"), "Nintendo \xb7 Super Nintendo")     # Where it comes from.
        self.assertEqual([(view.row[i].detail.decode("latin-1"), view.row[i].label.decode("latin-1"))
                          for i in range(view.rows)],
                         [("Ann\xe9e", "1993"), ("Joueurs", "1 \xe0 2"), ("Genre", "Plateforme"), ("Fichier", "UN.SFC")])
        self.assertEqual([(view.line[i].text.decode("latin-1"), view.line[i].tone) for i in range(view.lines)],
                         [("Un r\xe9sum\xe9", NORMAL), ("en deux.", NORMAL),
                          ("Partie sauvegard\xe9e : A la reprend, X recommence.", GOOD)])
        self.assertEqual((tail.badge.decode("latin-1"), tail.badge_logo, tail.badge_width, tail.badge_height),
                         ("Super Nintendo", ctypes.addressof(shelf.logo), 30, 12))
        self.assertEqual(tail.badge_favorite, 1)                                # The first row: a favourite.
        self.assertEqual(self.lines()[:6], ["JEU UN", "CONSOLE : NINTENDO - SUPER NINTENDO   * FAVORI", "ANNEE : 1993",
                                            "JOUEURS : 1 A 2", "GENRE : PLATEFORME", "FICHIER : UN.SFC"])
        self.assertEqual(self.lines()[6:8], ["UN RESUME", "EN DEUX."])

    def test_the_logo_its_platform_s_else_none_and_a_game_not_a_favourite(self):
        shelf = Shelf(self.lib, platform_logo=True)
        shelf.console_list(marks=(0, 0, 0))
        shelf.card(console=0, saved=0)                                          # NES: its platform's logo.
        view, tail = described(self.lib)
        self.assertEqual((tail.badge, tail.badge_logo, tail.badge_width, tail.badge_height, tail.badge_favorite),
                         (b"NES", ctypes.addressof(shelf.platform), 20, 10, 0))
        self.assertIn("CONSOLE : NINTENDO - NES", self.lines())
        self.assertEqual(view.line[view.lines - 1].tone, NORMAL)                # No saved game: no line for it.
        shelf.card(console=2, saved=0)                                          # Mega Drive: none.
        view, tail = described(self.lib)
        self.assertEqual((view.place, tail.badge, tail.badge_logo), (b"Sega \xb7 Mega Drive", b"Mega Drive", None))
        shelf.card(console=3, saved=0)                                          # No such console: the place given.
        view, tail = described(self.lib)
        self.assertEqual((view.place, tail.badge, tail.badge_logo), (b"ancien lieu", b"", None))
        self.assertFalse([l for l in self.lines() if l.startswith("CONSOLE")])

    def test_the_card_of_before_as_it_was(self):
        shelf = Shelf(self.lib)
        shelf.console_list()
        self.lib.xo_menu_game_card(b"Jeu 03", b"NES", shelf.texts(["Genre : Plateforme", "", "Un r\xe9sum\xe9."]), 3)
        view, tail = described(self.lib)
        self.assertEqual((view.place, view.rows, tail.badge, tail.badge_logo), (b"NES", 0, b"", None))
        self.assertEqual([view.line[i].tone for i in range(view.lines)], [STRONG, STRONG, NORMAL])
        self.assertEqual(self.lines()[:3], ["JEU 03", "GENRE : PLATEFORME", "UN RESUME."])

    def test_the_favourites_say_their_consoles(self):
        shelf = Shelf(self.lib)
        shelf.favourites()
        view, _ = described(self.lib)
        self.assertEqual(view.kind, VIEW_LIST)
        self.assertEqual(view.place.decode("latin-1"), "4 jeux \xb7 3 consoles")
        self.assertEqual([(view.row[i].label.decode("latin-1"), view.row[i].detail.decode("latin-1")) for i in range(view.rows)],
                         [("Jeu un", "Super Nintendo"), ("Jeu deux", "Super Nintendo"), ("\xc9cho", "Mega Drive"),
                          ("Jeu quatre", "NES")])
        self.assertEqual(self.lines()[1:6], ["4 JEUX", "> * JEU UN  -  SUPER NINTENDO", "  * JEU DEUX  -  SUPER NINTENDO",
                                             "  * ECHO  -  MEGA DRIVE", "  * JEU QUATRE  -  NES"])
        self.lib.xo_menu_game_side(0, shelf.texts(["1993 \xb7 Plateforme", "2 joueurs"]), 2)
        view, _ = described(self.lib)
        self.assertEqual([(view.line[i].text.decode("latin-1"), view.line[i].tone) for i in range(view.lines)],
                         [("Nintendo \xb7 Super Nintendo", STRONG), ("1993 \xb7 Plateforme", NORMAL), ("2 joueurs", DIM)])
        shelf.favourites(first=2)                                               # The chosen one's own.
        view, _ = described(self.lib)
        self.assertEqual((view.line[0].text, view.line[0].tone), (b"Sega \xb7 Mega Drive", STRONG))

    def test_a_console_s_own_list_as_before(self):
        shelf = Shelf(self.lib)
        shelf.console_list()
        view, _ = described(self.lib)
        self.assertEqual(view.place, b"3 jeux")
        self.assertEqual([view.row[i].detail for i in range(view.rows)], [b"Favori", b"", b""])
        self.assertEqual(self.lines()[2:5], ["> * JEU UN", "  JEU DEUX", "  JEU TROIS"])
        self.lib.xo_menu_game_side(0, shelf.texts(["1993"]), 1)
        view, _ = described(self.lib)
        self.assertEqual([view.line[i].text for i in range(view.lines)], [b"1993"])     # No console line.


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class DrawingTests(unittest.TestCase):
    """kernel/shell.c: the card drawn, its orders kept as the console keeps them."""

    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    W, H = 1280, 720

    def setUp(self):
        self.k = Canvas(self.lib, self.W, self.H)
        self.text_config = Config(0x1e000000, self.W, self.H, self.W, self.W * ((self.H + 31) // 32 * 32) * 4)
        self.text = (ctypes.c_uint32 * (self.text_config.bytes // 4))()
        self.assertEqual(self.lib.xo_console_init(ctypes.byref(self.text_config), self.text, self.text_config.bytes,
                                                  0x00102030), 0)
        self.lib.xo_menu_start(ctypes.byref(MenuInfo(0, 0x1000, 0, self.k.c)))
        self.lib.xo_shell_reset()
        self.status = Status(b"21:30", b"V1.50.0", b"", 1, 54, 12, 23, 0, b"", 0, 0, 0)
        self.shelf = Shelf(self.lib)
        self.shelf.console_list()
        pw, ph = (640, 480) if self.W > 1280 else (426, 320)
        self.picture = (ctypes.c_uint32 * (pw * ph))(*([0x00334455] * (pw * ph)))
        self.lib.xo_menu_game_picture(0, self.picture, pw, ph, SHOWN)

    def orders(self):
        kept = Orders()
        for now in (5000, 65000):                                               # Then faded in.
            self.lib.xo_paint_list_start(self.k.canvas, ctypes.byref(kept))
            self.lib.xo_shell_face(self.k.canvas, now, 1, ctypes.byref(self.status), 0)
            self.lib.xo_paint_list_stop(self.k.canvas)
        self.assertEqual(kept.lost, 0)
        texts, raw = [], ctypes.string_at(ctypes.addressof(kept) + Orders.text.offset, 16384)
        for i in range(kept.orders):
            o = kept.order[i]
            if o.kind == ORDER_TEXT:
                end = raw.index(b"\0", o.text)
                texts.append((o.x, o.y, o.rgb, raw[o.text:end].decode("latin-1")))
        pictures = [(o.x, o.y, o.w, o.h, o.data) for o in kept.order[:kept.orders] if o.kind == ORDER_PICTURE]
        return texts, pictures

    def test_the_table_the_paragraph_the_saved_line_and_the_logo(self):
        words = ("Un petit h\xe9ros traverse sept mondes remplis de lucioles pour rallumer le grand phare de son village, "
                 "et chaque monde cache des passages, des boss et des objets.").split(" ")
        summary, line = [], ""
        for w in words * 6:                                                     # Far too long for its room.
            if len(line) + len(w) + 1 > 59:
                summary.append(line)
                line = w
            else:
                line = (line + " " + w).strip()
        summary.append(line)
        self.assertGreater(len(summary), 12)
        self.shelf.card(summary=summary[:18])
        summary = summary[:18]
        texts, pictures = self.orders()
        said = [t for _, _, _, t in texts]
        for name, value in (("Ann\xe9e", "1993"), ("Joueurs", "1 \xe0 2"), ("Genre", "Plateforme"), ("Fichier", "UN.SFC")):
            (nx, ny, _, _), = [t for t in texts if t[3] == name]
            (vx, vy, _, _), = [t for t in texts if t[3] == value]
            self.assertLess(nx, vx)                                            # Its name, then its value, one row.
            self.assertLess(abs(ny - vy), 12)
        rows = sorted(t[1] for t in texts if t[3] in ("Ann\xe9e", "Joueurs", "Genre", "Fichier"))
        self.assertEqual(rows, sorted(rows))
        saved = [t for t in texts if t[3].startswith("Partie sauvegard")]
        self.assertEqual(len(saved), 1)
        body = [t for t in texts if t[1] > rows[-1] and t is not saved[0] and t[0] == saved[0][0]]
        self.assertGreater(len(body), 2)
        self.assertTrue(all(b[1] < saved[0][1] for b in body))                 # The summary above the saved line.
        self.assertTrue(body[-1][3].endswith("..."))                           # Cut where its room ends.
        self.assertFalse([b for b in body[:-1] if b[3].endswith("...")])
        joined = " ".join(b[3] for b in body)[:-3].rstrip()
        self.assertTrue(" ".join(summary).startswith(joined), joined)           # One paragraph, in its order.
        self.assertGreater(saved[0][1], 560)                                    # At the bottom.
        self.assertIn("Super Nintendo", said)                                   # The console under the picture...
        logo = [p for p in pictures if p[4] == ctypes.addressof(self.shelf.logo)]
        self.assertEqual(len(logo), 1)                                          # ...its logo once, whole, below it.
        (lx, ly, lw, lh, _), = logo
        (px, py, _, ph, _), = [p for p in pictures if p[4] == ctypes.addressof(self.picture)]
        self.assertEqual((lw, lh), (30, 12))
        self.assertGreater(ly, py + ph)
        self.assertLess(lx, 640)
        name, = [t for t in texts if t[3] == "Super Nintendo"]
        self.assertGreater(name[0], lx + lw)
        self.assertEqual([t for t in texts if t[3] == "Favori" and t[1] > py + ph and t[0] < 640][0][3], "Favori")

    def test_a_short_summary_whole(self):
        self.shelf.card(summary=("Court r\xe9sum\xe9", "en deux lignes."), saved=0)
        texts, _ = self.orders()
        self.assertIn("Court r\xe9sum\xe9 en deux lignes.", [t[3] for t in texts])  # Its lines joined, whole.
        self.assertFalse([t for t in texts if t[3].endswith("...")])


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class WideTests(DrawingTests):
    """In 1080p a line of the summary holds more than a view's line (111 signs): never a word cut in two."""

    W, H = 1920, 1080

    def test_the_table_the_paragraph_the_saved_line_and_the_logo(self):
        pass                                                                    # Its places are 720p's.

    def test_no_word_cut(self):
        words = ("Un petit h\xe9ros traverse sept mondes remplis de lucioles pour rallumer le grand phare de son village. "
                 "Chaque monde cache des passages secrets, des boss et des objets \xe0 collectionner.").split(" ")
        summary, line = [], ""
        for w in words * 3:
            if len(line) + len(w) + 1 > 59:
                summary.append(line)
                line = w
            else:
                line = (line + " " + w).strip()
        summary.append(line)
        self.shelf.card(summary=summary, saved=0)
        texts, _ = self.orders()
        (_, fy, _, _), = [t for t in texts if t[3] == "UN.SFC"]
        (nx, _, _, _), = [t for t in texts if t[3] == "Fichier"]
        body = [t[3] for t in texts if t[1] > fy + 10 and t[0] == nx]          # The summary: under the table, at its left.
        self.assertGreater(len(body), 2)
        self.assertGreater(max(len(b) for b in body), 100)                     # Up to a view's line (111 signs)...
        for b in body:
            for w in b.rstrip(".").split(" ")[:-1] + [b.split(" ")[-1]]:
                self.assertIn(w.rstrip("."), [x.rstrip(".") for x in words], b)  # ...and each word whole.


# ---- by the form ----
class FormTests(unittest.TestCase):
    def test_the_card_s_facts_after_its_summary_is_cut(self):
        card = function(MAIN, "static void game_card(void) {")
        self.assertLess(card.index("card_field(card, XO_CARD_DESC, shelf.text, sizeof(shelf.text))"),
                        card.index('card_fact(&facts, "Ann\\xe9" "e", date);'))
        self.assertIn('card_fact(&facts, "Fichier", g->file);', card)
        self.assertIn("xo_menu_game_card_facts(shelf.title, shelf.place, shelf.text, facts, shelf_console(row), "
                      "&shelf.lines[0][0],", card)
        fact = function(MAIN, "static void card_fact(u32 *count, const char *name, const char *value) {")
        self.assertIn("if (*count >= XO_MENU_CARD_FACTS || !value[0]) return;", fact)
        self.assertIn("typedef char card_facts_fit[XO_MENU_CARD_FACTS * 2u * XO_MENU_CARD_WIDTH <= sizeof(shelf.text) "
                      "? 1 : -1];", MAIN)

    def test_the_favourites_consoles_given(self):
        opened = function(MAIN, "static void favorites_open(void) {")
        self.assertIn("xo_menu_game_list_consoles(shelf.heading, shelf.games->label, sizeof(struct xo_game), shelf.count, "
                      "0, fav_marks,\n                               shelf.row_console);", opened)
        self.assertNotIn("xo_menu_game_list_marked", opened)

    def test_one_room_for_the_lines_cut(self):
        self.assertEqual(SHELL.count("static char wrapped[WRAPPED][XO_VIEW_LINE_BYTES];"), 1)
        self.assertNotIn("static char lines[WRAPPED]", SHELL)
        self.assertNotIn("paragraph[", SHELL)

    def test_the_journal_names_nothing(self):
        for name in ("static void game_card(void) {", "static void favorites_open(void) {"):
            body = function(MAIN, name)
            for line in re.findall(r"xo_netlog_line\([^;]*;|put\(line[^;]*;", body):
                for word in ("file", "label", "place", "title", "facts", "text"):
                    self.assertNotIn(word, line, (name, line))


if __name__ == "__main__":
    unittest.main()

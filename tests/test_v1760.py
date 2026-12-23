"""V1.76.0 (16 December 2026, the user's "ok ça tourne bien" of V1.75.0 on the console, after "continue et essaie de
faire tout en une fois"): the home of the draft "Arc": the section's name in large light letters, its cards as
pictures, five across, and the games played last.

- kernel/art.c draws a card's picture in shapes: twelve motifs between two colours, the bottom darkened for the words,
  the corners rounded (a word's top byte), never twice the same (a seed), whole numbers of 32 bits only;
- the interface keeps the pictures in memory lent to it (xo_shell_art_room): a face makes one at most and moves until
  its cards have theirs; without memory the cards are their two colours, plain; one can be made ahead for a card of
  another section (xo_shell_art_ahead), in a free place only;
- the arc's cards are one row: 200 by 128 from 96, five across, the row sliding to keep the chosen one among them;
- the menu keeps five games played (xo_menu_set_recent): the arc's Accueil begins with a card for each, the other
  layouts with the last one as before, A says which was chosen;
- the name of the section is in the large light letters (scripts/make_ui_assets.py: the font's one weight, drawn four
  times as large and eaten by a point and a half), 87 points high;
- the kernel keeps the games in Games\\DERNIER.TXT, the latest first (a file of V1.54.0 is a list of one).
Nothing here was observed on a console: what a picture costs to make there is not known.
"""
import ctypes
import os
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
sys.path.insert(0, str(ROOT / "scripts"))
from native_video import PadState, load_renderer  # noqa: E402
from test_v1630 import FaceTests  # noqa: E402

SHELL = (ROOT / "kernel/shell.c").read_text(encoding="utf-8")
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
ART = (ROOT / "kernel/art.c").read_text(encoding="utf-8")
ARC = (ROOT / "themes/Arc/THEME.TXT").read_bytes()
RB, RIGHT, LEFT, A = 0x0200, 0x0008, 0x0004, 0x1000
CARD = 2                                                # include/shell.h
W, H = 200, 128


def actions():
    """The menu's actions in their order (include/menu.h): an action's number is its place."""
    text = (ROOT / "include/menu.h").read_text(encoding="utf-8")
    body = text[text.index("enum { XO_ACTION_NONE"):]
    return re.findall(r"XO_ACTION_[A-Z0-9_]+", body[:body.index("};")])


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ArtTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def picture(self, motif, high=0xff5f6d, low=0x3a1c71, seed=7, radius=18, w=W, h=H):
        words = (ctypes.c_uint32 * (w * h))()
        self.lib.xo_art_draw(words, w, h, motif, high, low, seed, radius)
        return list(words)

    @staticmethod
    def light(word):
        return ((word >> 16) & 0xff) + ((word >> 8) & 0xff) + (word & 0xff)

    def test_twelve_motifs_each_its_own(self):
        seen = set()
        for motif in range(12):
            p = self.picture(motif)
            seen.add(tuple(p))
            self.assertEqual(p, self.picture(motif), motif)                    # The same seed: the same picture.
            self.assertNotEqual(p, self.picture(motif, seed=8), motif)         # Another: another.
            # The corners are away (255: not drawn), their edge between, the middle whole.
            for x, y in ((0, 0), (W - 1, 0), (0, H - 1), (W - 1, H - 1)):
                self.assertEqual(p[y * W + x] >> 24, 255, (motif, x, y))
            self.assertTrue(any(0 < (p[y * W + x] >> 24) < 255 for y in range(18) for x in range(18)), motif)
            self.assertTrue(all(p[y * W + x] >> 24 == 0 for y in range(18, H - 18) for x in range(W)), motif)
            # The bottom is dark for the words: its last rows much darker than the gradient's own end.
            bottom = sum(self.light(p[y * W + x]) for y in range(H - 12, H - 2) for x in range(30, W - 30)) / (10 * (W - 60))
            self.assertLess(bottom, 110, motif)
        self.assertEqual(len(seen), 12)
        # V1.86.0: past the last, a pictogram's real object (kernel/art.c); without one (the first, the home's,
        # has none), the crystal.
        self.assertEqual(self.picture(12), self.picture(7))

    def test_from_one_colour_to_the_other(self):
        # A sheet's picture leaves its top row and its sides to the gradient: the first colour up there.
        p = self.picture(11, high=0x40c0ff, low=0x102040)
        top = p[2 * W + 30]
        for shift, wanted in ((16, 0x40), (8, 0xc0), (0, 0xff)):
            self.assertLess(abs(((top >> shift) & 0xff) - wanted), 14)
        self.assertGreater(self.light(p[2 * W + 30]), self.light(p[40 * W + 30]) + 60)

    def test_any_size_and_nothing_too_wide(self):
        for w, h in ((300, 192), (100, 64), (512, 128)):
            p = self.picture(0, w=w, h=h)
            self.assertEqual(p[0] >> 24, 255)
            self.assertNotEqual(p[(h // 2) * w + w // 2], 0)
        words = (ctypes.c_uint32 * (513 * 8))()
        self.lib.xo_art_draw(words, 513, 8, 0, 0xffffff, 0x000000, 1, 4)
        self.assertEqual(set(words), {0})
        self.lib.xo_art_draw(None, 16, 16, 0, 0xffffff, 0x000000, 1, 4)        # No picture: nothing done.

    def test_whole_numbers_of_32_bits(self):
        code = re.sub(r"/\*.*?\*/", "", ART, flags=re.S)
        for word in ("float", "double", "long long", "u64", "uint64"):
            self.assertNotIn(word, code)
        self.assertIn("static u32 inverse(int radius)", ART)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class RowTests(FaceTests):
    def setUp(self):
        self.room = (ctypes.c_uint32 * (48 * W * H))()
        self.lib.xo_shell_reset()

    def tearDown(self):
        self.lib.xo_shell_art_room(None, 0)
        self.lib.xo_menu_set_resume(b"", b"", 64)
        super().tearDown()

    def hit(self, x, y):
        kind, index, chosen = ctypes.c_uint32(0), ctypes.c_uint32(0), ctypes.c_uint32(0)
        found = self.lib.xo_shell_hit(x, y, ctypes.byref(kind), ctypes.byref(index), ctypes.byref(chosen))
        return (kind.value, index.value) if found else None

    def action(self, buttons):
        state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
        got = self.lib.xo_menu_input(ctypes.byref(state))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))
        return got

    def test_one_picture_a_face_until_all_are_made(self):
        self.use(ARC)
        self.section(3)                                                        # Multimédia: six cards, five shown and a sixth leaving.
        self.draw(100000, 0, 1)
        before = self.lib.xo_shell_art_made()
        plain = self.draw(101000, 0, 1)
        self.assertEqual(self.lib.xo_shell_art_made(), before)                 # No memory lent: none made, the cards plain.
        self.assertEqual(self.lib.xo_shell_moving(102000, 1), 0)
        self.lib.xo_shell_art_room(self.room, len(self.room))
        now, faces = 103000, 0
        while True:
            made = self.lib.xo_shell_art_made()
            self.draw(now, 0, 1)
            faces += 1
            if self.lib.xo_shell_art_made() == made:
                break
            self.assertEqual(self.lib.xo_shell_art_made(), made + 1)           # One a face, never two.
            now += 16
            self.assertLess(faces, 10)
        self.assertEqual(self.lib.xo_shell_art_made(), before + 6)
        self.assertEqual(faces, 7)                                             # Six faces made one each; the seventh had them all.
        self.assertEqual(self.lib.xo_shell_moving(now + 2000, 1), 0)           # Nothing left to make: the face rests.
        self.assertNotEqual(self.draw(now + 2000, 0, 1), plain)                # Pictures, where the plain cards were.
        again = self.lib.xo_shell_art_made()
        self.draw(now + 3000, 0, 1)
        self.section(4)
        self.section(3)
        self.draw(now + 9000, 0, 1)
        self.assertEqual(self.lib.xo_shell_art_made(), again)                  # Kept: coming back makes none.

    def test_the_face_moves_while_pictures_are_left_to_make(self):
        self.use(ARC)
        self.section(4)
        self.draw(199000, 0, 1)                                                # The first face of all: before this one.
        self.lib.xo_shell_art_room(self.room, len(self.room))
        self.section(5)
        self.draw(200000, 0, 1)
        self.assertNotEqual(self.lib.xo_shell_moving(205000, 1), 0)            # Five more to make.
        for k in range(8):
            self.draw(205000 + 16 * k, 0, 1)
        self.assertEqual(self.lib.xo_shell_moving(209000, 1), 0)

    def test_the_first_face_of_all_makes_every_picture_it_shows(self):
        # At power-on the menu may be drawn only when it changes (the Wi-Fi being joined behind it): its first face
        # does not leave four cards plain.
        self.use(ARC)
        self.lib.xo_shell_art_room(self.room, len(self.room))
        self.section(3)
        made = self.lib.xo_shell_art_made()
        self.draw(250000, 0, 1)
        self.assertEqual(self.lib.xo_shell_art_made(), made + 6)
        self.section(5)
        self.draw(252000, 0, 1)                                                # The next ones: one a face again.
        self.assertEqual(self.lib.xo_shell_art_made(), made + 7)

    def test_made_ahead_for_the_other_sections(self):
        self.use(ARC)
        self.lib.xo_shell_art_room(self.room, len(self.room))
        self.section(0)
        for k in range(8):
            self.draw(300000 + 16 * k, 0, 1)
        made, turns = self.lib.xo_shell_art_made(), 0
        while self.lib.xo_shell_art_ahead():
            turns += 1
            self.assertEqual(self.lib.xo_shell_art_made(), made + turns)       # One a call.
            self.assertLess(turns, 48)
        self.assertGreater(turns, 10)                                          # The other sections' cards.
        ahead = self.lib.xo_shell_art_made()
        for s in (3, 4, 5):
            self.section(s)
            self.draw(310000 + s * 3000, 0, 1)
            self.assertEqual(self.lib.xo_shell_art_made(), ahead, s)           # Already there when the arc turns to it.
        self.lib.xo_theme_use(None)
        self.assertEqual(self.lib.xo_shell_art_ahead(), 0)                     # Another layout: nothing to make.

    def test_no_room_no_picture_made_ahead(self):
        self.use(ARC)
        small = (ctypes.c_uint32 * (3 * W * H))()                              # Room for three.
        self.lib.xo_shell_art_room(small, len(small))
        self.section(4)                                                        # Fichiers: four cards.
        made = self.lib.xo_shell_art_made()
        for k in range(12):
            self.draw(400000 + 16 * k, 0, 1)
        self.assertEqual(self.lib.xo_shell_art_made(), made + 3)               # Three have theirs, the fourth stays plain:
        self.assertEqual(self.lib.xo_shell_moving(405000, 1), 0)               # the face does not move for ever,
        self.assertEqual(self.lib.xo_shell_art_ahead(), 0)                     # and nothing is given away for one ahead.

    def test_the_row_slides_to_the_chosen_card(self):
        self.use(ARC)
        self.section(5)                                                        # Réglages: eight cards (V1.78.0: Son).
        self.assertEqual(self.lib.xo_menu_entries(5), 8)
        self.draw(500000, 0, 0)
        self.assertEqual([self.hit(96 + i * 222 + 100, 360) for i in range(5)], [(CARD, i) for i in range(5)])
        self.assertIsNone(self.hit(1250, 360))                                 # The sixth is leaving the image: not a card to click.
        for _ in range(3):
            self.press(RIGHT)
        self.draw(501000, 0, 0)                                                # The fourth chosen: the row one card on.
        self.assertEqual([self.hit(96 + i * 222 + 100, 360) for i in range(5)], [(CARD, i + 1) for i in range(5)])
        for _ in range(4):
            self.press(RIGHT)
        self.assertEqual(self.lib.xo_menu_selection(), 7)
        self.draw(502000, 0, 0)                                                # The last one: the row at its end.
        self.assertEqual([self.hit(96 + i * 222 + 100, 360) for i in range(5)], [(CARD, i + 3) for i in range(5)])
        self.press(RIGHT)                                                      # Past the last: the first again.
        self.assertEqual(self.lib.xo_menu_selection(), 0)
        self.draw(503000, 0, 0)
        self.assertEqual(self.hit(96 + 100, 360), (CARD, 0))
        # With movement, the row is on its way just after the press, and there 220 ms later.
        self.press(LEFT)
        self.assertEqual(self.lib.xo_menu_selection(), 7)
        self.draw(504000, 0, 1)
        self.assertNotEqual(self.lib.xo_shell_moving(504100, 1), 0)
        self.draw(504020, 0, 1)
        self.assertNotEqual(self.hit(96 + 100, 360), (CARD, 3))
        self.draw(504400, 0, 1)
        self.assertEqual(self.hit(96 + 100, 360), (CARD, 3))

    def test_the_games_played_last(self):
        games = (("Aventure des Lucioles (Europe)", "Super Nintendo"), ("Baie des Com\xe8tes", "NES"), ("Course du Ciel [!]", "Mega Drive"))
        for at, (name, console) in enumerate(games):
            self.lib.xo_menu_set_recent(at, name.encode("latin-1"), console.encode("latin-1"), 64)
        self.lib.xo_theme_use(None)
        self.assertEqual(self.lib.xo_menu_recents(), 0)                        # Classique: none.
        self.assertEqual(self.lib.xo_menu_entries(0), 5)
        self.use(b"disposition=vitrine\n")
        self.assertEqual(self.lib.xo_menu_recents(), 1)                        # The other layouts: the last one, as before.
        self.assertEqual(self.lib.xo_menu_entries(0), 6)
        self.use(ARC)
        self.assertEqual(self.lib.xo_menu_recents(), 3)
        self.assertEqual(self.lib.xo_menu_entries(0), 8)
        self.assertEqual([self.lib.xo_menu_recent_label(k).decode("latin-1") for k in range(4)], [g[0] for g in games] + [""])
        self.assertEqual(self.lib.xo_menu_recent_console(2), b"Mega Drive")
        self.assertEqual(self.lib.xo_menu_entry_label(0, 3).decode("latin-1"), "Cl\xe9 USB")      # Then the cards of before.
        self.section(1)
        self.section(0)
        self.draw(600000, 0, 0)
        self.assertEqual([self.hit(96 + i * 222 + 100, 360) for i in range(5)], [(CARD, i) for i in range(5)])
        self.press(RIGHT)
        resume = actions().index("XO_ACTION_RESUME")
        self.assertEqual(self.action(A), resume)
        self.assertEqual(self.lib.xo_menu_recent_chosen(), 1)                  # The second game kept.
        self.home()
        self.lib.xo_menu_set_recent(1, b"", b"", 64)                           # The list ends there: one left.
        self.assertEqual(self.lib.xo_menu_recents(), 1)
        self.assertEqual(self.lib.xo_menu_recent_chosen(), 0)
        self.lib.xo_menu_set_resume(b"", b"", 64)
        self.assertEqual(self.lib.xo_menu_recents(), 0)
        self.assertEqual(self.lib.xo_menu_entries(0), 5)

    def test_a_game_played_is_named_without_its_marks(self):
        look = SHELL[SHELL.index("static void arc_look_of("):SHELL.index("/* V1.76.0: small capitals set apart")]
        plain = SHELL[SHELL.index("static void plain_name(char *out, u32 room, const char *name) {"):SHELL.index("/* What a card of the arc shows")]
        self.assertIn("!(n && name[n] == ' ' && (name[n + 1u] == '(' || name[n + 1u] == '['))", plain)
        self.assertIn("plain_name(l->named, sizeof(l->named), xo_menu_recent_label(entry));", look)
        self.assertIn("l->detail = xo_lang(xo_menu_recent_console(entry));", look)     # V1.77.0: "Film", in the chosen language.
        self.lib.xo_shell_art_room(self.room, len(self.room))
        self.use(ARC)
        self.section(1)
        self.section(0)
        frames = []
        for name in (b"Aventure des Lucioles (Europe)", b"Aventure des Lucioles [!]", b"Aventure des Lucioles"):
            self.lib.xo_menu_set_recent(0, name, b"NES", 64)
            for k in range(8):
                frame = self.draw(700000 + 16 * k, 0, 0)
            frames.append(frame)
        self.assertEqual(frames[0], frames[2])                                 # The same card: the same name, the same picture.
        self.assertEqual(frames[1], frames[2])


class SourceTests(unittest.TestCase):
    def test_the_large_light_letters(self):
        import make_ui_assets
        self.assertIn(("display", 72, 0, 0), make_ui_assets.FONTS)
        self.assertEqual(make_ui_assets.THIN, {"display": 1.45})
        header = (ROOT / "include/ui_assets.h").read_text(encoding="utf-8")
        self.assertIn("extern const struct xo_font xo_font_small, xo_font_body;", header)
        self.assertIn("extern struct xo_font xo_font_title, xo_font_display;", header)     # V1.85.0: the file's.
        import ui_arrays
        self.assertEqual(ui_arrays.metrics()["display"], (71, 87, 70))
        face = SHELL[SHELL.index("static void arc_face("):SHELL.index("static void sections_face(")]
        self.assertIn("const struct xo_font *display = c->height >= 720u ? &xo_font_display : f->title;", face)
        self.assertIn("xo_paint_text(c, display, left - scaled(c, 4) + shift, title_y, xo_lang(xo_menu_section_label(section)), WHITE, a);", face)

    def test_the_kernel_lends_the_room_and_makes_ahead_at_rest(self):
        self.assertIn("#define ARC_ART_BYTES 0x500000u", MAIN)
        self.assertIn("u32 *room = xo_heap_take(ARC_ART_BYTES, XO_OWNER_KERNEL);", MAIN)
        self.assertIn("xo_shell_art_room(room, room ? ARC_ART_BYTES / 4u : 0u);", MAIN)
        self.assertIn("if (art_lent && !moving && !face.pending && !ui_quiet && !page) xo_shell_art_ahead();", MAIN)
        self.assertIn('u32 n = put(line, 0, "ARC : IMAGES DES CARTES FAITES ");', MAIN)

    def test_five_things_kept(self):
        # V1.77.0: the five are of every kind, in the key's APP\\DERNIERS.TXT (tests/test_v1770.py); the last game's own
        # file is read only when that list is not there yet.
        self.assertIn("static struct xo_recent recents[XO_MENU_RECENTS];", MAIN)
        self.assertIn("#define XO_MENU_RECENTS 5u", (ROOT / "include/menu.h").read_text(encoding="utf-8"))
        self.assertIn("u32 count = xo_recents_note(recents, recent_count, XO_MENU_RECENTS, fresh);", MAIN)
        self.assertIn("recent_count = xo_recents_read(text, size, recents, XO_MENU_RECENTS);", MAIN)
        at = MAIN.index("static void last_load(struct xo_fat *fs, u32 games) {")
        self.assertIn("if (!recents_read && fs && file_in(fs, games, LAST_FILE, &cluster, &size)", MAIN[at:MAIN.index("\n}\n", at)])

    def test_built_with_the_kernel_and_the_version(self):
        build = (ROOT / "scripts/build.py").read_text(encoding="utf-8")
        self.assertIn('"kernel/paint.c", "kernel/art.c", ', build)
        self.assertIn('"include/paint.h", "include/art.h", ', build)
        self.assertIn('#define XO_VERSION "V1.', (ROOT / "include/version.h").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()

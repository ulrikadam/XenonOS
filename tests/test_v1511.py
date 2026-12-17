"""V1.51.1 (the user's trial of V1.51.0: "pour le français c'est bien noté Français, mais pour l'anglais c'est E,
pour l'italien IT : il faudrait noter les langues en toutes lettres", and "quand on survole les onglets ils sont tous
fluides sans l'onglet Jeux"):

- every language file names itself on its first line ("@nom="), and the kernel reads that line whole among the
  file's first 512 bytes (it read 256: "@nom=E" cut at the window's end gave "E"; a name further on, its code);
- the Games tab reads the key's games again only when the key is another one or was written since (each pass read
  every console's folder on the thread that draws: 881 sectors for 2 800 games on the PC, work/mesure_onglet_jeux.py);
  the key's writer counts what it writes, the saves rewritten in place do not count;
- the cards of a section and the tiles of a platform's page (the user's "s'il y a deux lignes d'icônes ou plus, il
  faut passer par la droite ou la gauche pour atteindre la deuxième ligne : il faut pouvoir se déplacer dans les
  4 directions"): up and down go to the row above or below, to the nearest card as they are drawn (each row
  centred), round past the first or the last row; left and right to the card before or after, as before; on one
  row, up and down as before; the drawing lays the cards out by the same rule (xo_menu_grid)."""
import ctypes
import os
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
DISK = (ROOT / "kernel/disk.c").read_text(encoding="utf-8")
NL = chr(10)


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


class NameTests(unittest.TestCase):
    def test_each_file_names_itself_first(self):
        for path in sorted((ROOT / "langues").glob("*.TXT")):
            with self.subTest(path.name):
                raw = path.read_bytes()
                self.assertTrue(raw.startswith(b"@nom="))
                line = raw.split(b"\n", 1)[0]
                self.assertLess(len(line), 512)                         # Whole in what the kernel reads.
                name = line[5:].decode("latin-1")
                self.assertTrue(2 < len(name) <= 23, name)              # In full, in the menu's room.
                self.assertEqual(raw.count(b"\n@nom="), 0)              # Once.

    def test_the_kernel_reads_the_whole_line(self):
        scan = function(MAIN, "LITTLE static void languages_scan(void) {")
        self.assertIn("u8 head[512];", scan)
        self.assertIn("xo_fat_read(fs, e->cluster, e->size, 0, head, sizeof(head), &done)", scan)
        self.assertIn("while (at < done && head[at] != '\\r' && head[at] != '\\n') at++;", scan)
        self.assertIn("if (at == done && done < e->size) break;", scan)     # Its end not read: its code stays.
        self.assertLess(scan.index("language_code(e->name, name);"), scan.index("xo_fat_read("))


class GamesTabTests(unittest.TestCase):
    def test_read_again_only_when_the_key_changed(self):
        act = MAIN[MAIN.index("} else if (action == XO_ACTION_GAMES) {"):]
        act = act[:act.index("} else if (action == XO_ACTION_GAME) {")]
        self.assertIn("u32 key = xo_usb_storage_generation(), writes = xo_disk_key_writes();", act)
        self.assertIn("if (!key || key != games_key || writes != games_writes) {", act)
        self.assertLess(act.index("games_scan();"), act.index("games_key = key;"))
        self.assertEqual(MAIN.count("games_scan();"), 1)

    def test_the_writer_counts_what_it_writes(self):
        self.assertIn("u32 xo_disk_key_writes(void) { return key_written; }", DISK)
        for door in ("static u32 key_write(u32 lba, const u8 *data) {", "static u32 key_write_many(u32 lba, u32 count, const u8 *data) {"):
            self.assertIn("key_written", function(DISK, door))
        plain = function(DISK, "u32 xo_disk_write(u32 lba, const u8 *data) {")
        self.assertNotIn("key_written", plain)                          # A save rewritten in place: no.


sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
UP, DOWN, LEFT, RIGHT, A, B, RB = 0x0001, 0x0002, 0x0004, 0x0008, 0x1000, 0x2000, 0x0200


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class GridTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        import test_menu
        test_menu.MenuTests.setUpClass.__func__(cls)

    def setUp(self):
        import test_menu
        test_menu.MenuTests.setUp(self)

    def press(self, buttons):
        import test_menu
        return test_menu.MenuTests.press(self, buttons)

    def grid(self, count, tiles):
        rows, per = ctypes.c_uint32(), ctypes.c_uint32()
        self.lib.xo_menu_grid(count, tiles, ctypes.byref(rows), ctypes.byref(per))
        return rows.value, per.value

    def test_the_layout(self):
        self.assertEqual([self.grid(n, 0) for n in (1, 5, 6, 7, 9)], [(1, 1), (1, 5), (2, 3), (2, 4), (2, 5)])
        self.assertEqual([self.grid(n, 1) for n in (5, 7, 10, 11, 16)], [(1, 5), (2, 4), (2, 5), (3, 4), (3, 6)])

    def walk(self, moves, where):
        seen = []
        for button in moves:
            self.press(button)
            seen.append(where())
        return seen

    def test_two_rows_of_cards(self):
        while self.lib.xo_menu_section() != 5:                              # Réglages: V1.78.0: eight cards, four and four.
            self.press(RB)
        self.assertEqual(self.lib.xo_menu_entries(5), 8)
        self.assertEqual(self.walk([DOWN, DOWN, UP, RIGHT, DOWN, LEFT, LEFT, UP, RIGHT, RIGHT], self.lib.xo_menu_selection),
                         [4, 0, 4, 5, 1, 0, 7, 3, 4, 5])

    def test_one_row_as_before(self):
        self.assertLessEqual(self.lib.xo_menu_entries(0), 5)               # Accueil: one row.
        count = self.lib.xo_menu_entries(0)
        self.assertEqual(self.walk([DOWN, DOWN, UP, RIGHT, LEFT], self.lib.xo_menu_selection), [1, 2, 1, 2, 1])
        self.walk([UP] * 3, self.lib.xo_menu_selection)
        self.assertEqual(self.lib.xo_menu_selection(), count - 2)            # Round, as before.

    def tiles(self, count):
        import test_v1330
        consoles = tuple(("C%d \xb7 %d jeux" % (i, i + 1), "C%d : %d JEUX" % (i, i + 1), "Nintendo", 0) for i in range(count))
        self.shelf = test_v1330.Shelf(self, consoles=consoles, games=())
        while self.lib.xo_menu_section() != 2:
            self.press(RB)
        self.assertEqual(self.press(A), 0)                                  # Nintendo's page: its tiles.
        self.assertEqual(self.lib.xo_menu_page_count(), count)

    def test_uneven_rows_the_nearest_tile(self):
        self.tiles(7)                                                       # 4 above, 3 below, centred.
        self.assertEqual(self.walk([RIGHT, RIGHT, RIGHT, DOWN, UP, LEFT, LEFT, LEFT, DOWN, UP, RIGHT, DOWN],
                                   self.lib.xo_menu_page_row), [1, 2, 3, 6, 2, 1, 0, 6, 2, 5, 6, 2])
        # Below the fourth: the third of three (the nearest); between two, the left one; LEFT past the first: round.

    def test_three_rows(self):
        self.tiles(11)                                                      # 4, 4, 3.
        self.assertEqual(self.walk([UP, DOWN, DOWN, RIGHT, DOWN, DOWN], self.lib.xo_menu_page_row), [8, 0, 4, 5, 8, 0])

    def test_the_drawing_asks_the_same_rule(self):
        shell = (Path(__file__).resolve().parents[1] / "kernel/shell.c").read_text(encoding="utf-8")
        self.assertIn("xo_menu_grid(count, 1, &rows, &per_row);", shell)
        self.assertIn("xo_menu_grid(count, 0, &grid_rows, &per_row);", shell)
        self.assertNotIn("count <= 10u ? 2u : 3u", shell)


if __name__ == "__main__":
    unittest.main()

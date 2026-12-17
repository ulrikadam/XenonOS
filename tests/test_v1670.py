"""V1.67.0 (the journal of the trial of V1.66.2, then the user's "Oui, les pages", 15 December 2026): the chosen
row of a page's list, laid apart by the chip as the chosen card is since V1.66.0. The user moves mostly along the
lists of the pages, and each row chosen had the whole face drawn again (11 ms).

- a page's list is drawn with its chosen row as any other, and that row alone, chosen, on the chip's layer; it
  does not grow: the one before fades as the new one comes through;
- what the list shows, the chosen row aside, is summed (xo_shell_page_rest): the same sum, another row: the chip's;
- not for a question, a text, a keyboard, the tiles of a console.
Nothing here was observed on a console.
"""
import ctypes
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
from test_v1630 import function  # noqa: E402
from test_v1660 import ApartTests  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
SHELL = (ROOT / "kernel/shell.c").read_text(encoding="utf-8")
NL = chr(10)
DOWN, RIGHT, A = 0x0002, 0x0008, 0x1000


class RowTests(ApartTests):
    def rest(self):
        chosen = ctypes.c_uint32(77)
        return self.lib.xo_shell_page_rest(ctypes.byref(chosen)), chosen.value

    def open_list(self):
        """Réglages, its fifth card (Manette): a list of four rows, nothing said under it."""
        self.use(None)
        self.section(4)                                                     # From its first card, wherever the menu was.
        self.section(5)
        for _ in range(4):
            self.press(RIGHT)
        self.press(A)
        self.assertNotEqual(self.lib.xo_menu_screen(), 0)

    def test_the_sum_knows_the_list_but_not_which_row(self):
        self.assertEqual(self.rest(), (0, 0xffffffff))                      # The main menu: not a list.
        self.open_list()
        first = self.rest()
        self.assertNotEqual(first[0], 0)
        self.assertEqual(first[1], 0)
        seen = {first[1]}
        for _ in range(3):
            self.press(DOWN)
            rest, chosen = self.rest()
            self.assertEqual(rest, first[0])                                # The same list,
            seen.add(chosen)
        self.assertEqual(seen, {0, 1, 2, 3})                                # another row each time.
        self.press(A)                                                       # Another page.
        self.assertNotEqual(self.rest()[0], first[0])

    def test_the_page_apart_differs_inside_the_chosen_row_only(self):
        self.open_list()
        self.press(DOWN)
        self.lib.xo_shell_reset()
        self.lib.xo_shell_apart(0)
        self.draw(1000, 1, 0)
        before = self.draw(9000, 1, 0)
        self.lib.xo_shell_apart(1)
        apart = self.draw(9000, 1, 0)
        where = self.place()
        self.assertIsNotNone(where)
        x, y, wide, grow = where
        self.assertEqual(grow, 0)                                           # A row does not grow.
        self.assertGreater(wide, 900)
        box = self.rows_and_columns(before, apart)
        self.assertTrue(x <= box[0] and box[2] <= x + wide and y <= box[1] and box[3] <= y + 52, (box, where))
        self.lib.xo_shell_chosen(self.k.canvas)                             # The chosen row laid over it:
        both = bytes(self.k.buf)
        again = self.rows_and_columns(before, both)                         # the page as before, to a level of colour
        if again:                                                           # where the row's glass lets the other through.
            self.assertTrue(y <= again[1] and again[3] <= y + 52, (again, where))

    def test_the_chosen_row_follows_the_list_without_the_face(self):
        self.open_list()
        self.lib.xo_shell_reset()
        self.lib.xo_shell_apart(1)
        self.draw(1000, 1, 0)
        self.draw(9000, 1, 0)
        tops = [self.place()[1]]
        for _ in range(3):
            self.press(DOWN)                                                # The face is not drawn again.
            ctypes.memset(self.k.buf, 0, ctypes.sizeof(self.k.buf))
            self.lib.xo_shell_chosen(self.k.canvas)
            self.assertTrue(any(self.k.buf))
            tops.append(self.place()[1])
            drawn = [y for y in range(720) if any(self.k.buf[i] for i in self.index_all[y][::8])]
            self.assertTrue(tops[-1] <= drawn[0] and drawn[-1] < tops[-1] + 52, (tops, drawn[0], drawn[-1]))
        self.assertEqual([b - a for a, b in zip(tops, tops[1:])], [52, 52, 52])        # A row lower each time.
        kind, index, chosen = ctypes.c_uint32(), ctypes.c_uint32(), ctypes.c_uint32()
        self.assertEqual(self.lib.xo_shell_hit(640, tops[0] + 10, ctypes.byref(kind), ctypes.byref(index), ctypes.byref(chosen)), 1)
        self.assertEqual((kind.value, index.value, chosen.value), (3, 0, 3))            # A click knows the row chosen now.


class FormTests(unittest.TestCase):
    def test_summed_only_when_the_menu_changed(self):
        draw = function(MAIN, "static void ui_draw(u32 now) {")
        self.assertIn("        if (sum != face.sum || !focus.page_known) {" + NL
                      + "            focus.page_rest = xo_shell_page_rest(&focus.page_chosen);", draw)
        self.assertIn("        rest = focus.page_rest ? rest * 31u + focus.page_rest : 0u;", draw)
        self.assertIn("    focus.selection = chosen_now;", draw)
        rows = function(SHELL, "static void list_rows(struct xo_canvas *c, const struct fonts *f, const struct xo_view *v, int x, int y, int w, int h, u32 alpha) {")
        self.assertIn("row_draw(c, f, p, row, x, ry, w, rh, font, chosen && !apart.on, alpha);", rows)
        self.assertIn("apart.valid = alpha == 255u;", rows)                 # Once the page is whole.
        now = function(SHELL, "static const struct xo_view *list_now(void) {")
        self.assertIn("xo_menu_typing() || xo_menu_screen() == XO_MENU_PLATFORM", now)


if __name__ == "__main__":
    unittest.main()

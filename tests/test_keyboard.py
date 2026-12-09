"""Execute the real on-screen keyboard on Windows x64, alone and from the menu."""
import ctypes
import os
import unittest
from native_video import menu_goto, screen_text  # M124: the main menu in sections.
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, MenuInfo, PadState,
                          load_renderer, screen_text, snapshot)
from usb_sim import Simulator

UP, DOWN, LEFT, RIGHT, ADD, ERASE, PAGE, DONE, CANCEL = (1 << i for i in range(9))
TYPING, FINISHED, CANCELLED = range(3)
PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_START, PAD_A, PAD_B, PAD_X, PAD_Y = (
    0x0001, 0x0002, 0x0004, 0x0008, 0x0010, 0x1000, 0x2000, 0x4000, 0x8000)
MENU_MAIN, MENU_KEYBOARD = 0, 9
MENU_GROUP = 45                 # V1.28.0: XO_MENU_GROUP.
LAYOUT = (("abcdefghijklm", "nopqrstuvwxyz", "0123456789 .-"),
          ("ABCDEFGHIJKLM", "NOPQRSTUVWXYZ", "0123456789 .-"),
          ("!\"#$%&'()*+,/", ":;<=>?@[\\]^_`", "{|}~"))


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class KeyboardTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        s, c = snapshot(1280, 720, 1280), Config()
        self.assertEqual(self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)), 0)
        self.config = c
        self.buf = (ctypes.c_uint32 * (c.bytes // 4))()
        self.assertEqual(self.lib.xo_console_init(ctypes.byref(c), self.buf, c.bytes, BACKGROUND), 0)
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write), DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        self.lib.xo_console_tap(None)
        self.lib.xo_netlog_reset()
        self.lib.xo_keyboard_open(b"MOT DE PASSE", 8)
        self.at = [0, 0, 0]                                        # Page, row, column.
        self.send = self.lib.xo_keyboard_input

    def tearDown(self):
        self.lib.xo_keyboard_close()
        self.lib.xo_console_tap(None)

    def lines(self):
        return [line for line in screen_text(self.lib)[:-1] if line]

    def text(self):
        out = ctypes.create_string_buffer(64)
        length = self.lib.xo_keyboard_text(out, 64)
        return out.raw[:length]

    def type(self, text):
        """Moves to each character by the shortest presses and adds it."""
        for ch in text:
            page, row, column = next((p, r, LAYOUT[p][r].index(ch)) for p in range(3) for r in range(3)
                                     if ch in LAYOUT[p][r] and (p == self.at[0] or ch not in "".join(LAYOUT[self.at[0]])))
            while self.at[0] != page:
                self.assertEqual(self.send(PAGE), TYPING)
                self.at[0] = (self.at[0] + 1) % 3
            while self.at[1] != row:
                self.assertEqual(self.send(DOWN), TYPING)
                self.at[1] = (self.at[1] + 1) % 3
            while self.at[2] != column:
                self.assertEqual(self.send(RIGHT), TYPING)
                self.at[2] = (self.at[2] + 1) % 13
            self.assertEqual(self.send(ADD), TYPING)

    def log(self):
        out, lines = ctypes.create_string_buffer(1600), []
        while True:
            length = self.lib.xo_netlog_take(out, 1600)
            if not length: return lines
            lines.append(out.raw[51:length].decode("ascii"))

    # ---- the keyboard itself
    def test_empty_keyboard(self):
        self.assertEqual(self.lines(), [
            "MOT DE PASSE", "<", "0 CARACTERE",
            "[a] b  c  d  e  f  g  h  i  j  k  l  m", " n  o  p  q  r  s  t  u  v  w  x  y  z",
            " 0  1  2  3  4  5  6  7  8  9  _  .  -",
            "MINUSCULES", "MINUSCULES EN BLANC, MAJUSCULES EN COULEUR, _ = ESPACE",
            "CROIX : CHOISIR   A : AJOUTER   X : EFFACER   Y : AUTRES SIGNES",
            "LB / RB : DEPLACER LE CURSEUR   START : VALIDER   B : ANNULER", "CLAVIER USB : AZERTY FRANCE   (F2 OU BACK : CHANGER)"])
        self.assertEqual((self.text(), self.lib.xo_keyboard_length()), (b"", 0))

    def test_every_printable_character_can_be_typed(self):
        for wanted in ("".join(LAYOUT[0]), "".join(LAYOUT[1][:2]), "".join(LAYOUT[2])):
            self.lib.xo_keyboard_open(b"MOT DE PASSE", 8)
            self.at = [0, 0, 0]
            self.type(wanted)
            self.assertEqual(self.text(), wanted.encode())
        every = set("".join(row for page in LAYOUT for row in page))
        self.assertEqual(every, set(chr(c) for c in range(32, 127)))    # All of printable ASCII.

    def test_typing_a_passphrase(self):
        phrase = "Ma phrase-Secrete 42 !{~}"
        self.type(phrase)
        self.assertEqual(self.text(), phrase.encode())
        lines = self.lines()
        self.assertEqual(lines[1], "Ma_phrase-Secrete_42_!{~}<")     # The font has small letters since M30.
        self.assertEqual(lines[2], "25 CARACTERES")
        self.assertEqual(lines[6], "SIGNES")
        self.assertTrue(all(len(line) <= 64 for line in lines))
        self.assertEqual(lines[0], "MOT DE PASSE")                  # The page did not scroll.

    def test_moving_wraps_and_pages_cycle(self):
        self.send(LEFT)
        self.assertIn("[m]", self.lines()[3])
        self.send(UP)
        self.assertIn("[-]", self.lines()[5])
        self.send(RIGHT)
        self.send(DOWN)
        self.assertTrue(self.lines()[3].startswith("[a]"))
        for name in ("MAJUSCULES", "SIGNES", "MINUSCULES"):
            self.send(PAGE)
            self.assertEqual(self.lines()[6], name)
        self.assertEqual(self.text(), b"")                          # Moving types nothing.

    def test_erasing(self):
        self.type("abc")
        self.assertEqual(self.send(ERASE), TYPING)
        self.assertEqual(self.text(), b"ab")
        for _ in range(5):
            self.send(ERASE)                                        # More than there is: harmless.
        self.assertEqual((self.text(), self.lines()[1:3]), (b"", ["<", "0 CARACTERE"]))
        self.type("z")
        self.assertEqual(self.lines()[2], "1 CARACTERE")

    def test_length_limits(self):
        self.type("abcdefg")
        self.assertEqual(self.send(DONE), TYPING)                   # Seven: one short.
        self.assertEqual(self.lines()[2], "7 CARACTERES   IL EN FAUT AU MOINS 8")
        self.type("h")
        self.assertEqual(self.lines()[2], "8 CARACTERES")
        self.assertEqual(self.send(DONE), FINISHED)
        self.assertEqual(self.text(), b"abcdefgh")                  # Still there for the caller.
        for _ in range(60):
            self.send(ADD)
        self.assertEqual(self.lib.xo_keyboard_length(), 63)
        self.assertEqual(self.lines()[2], "63 CARACTERES   PAS PLUS DE 63")
        self.assertEqual(len(self.lines()[1]), 63)                  # No cursor left, no wrap.
        self.assertEqual(self.lines()[0], "MOT DE PASSE")
        self.assertEqual(self.text(), b"abcdefgh" + b"h" * 55)

    def test_filler_cells_add_nothing(self):
        self.send(PAGE)
        self.send(PAGE)
        self.send(UP)                                               # Last row of signs.
        for _ in range(4):
            self.send(RIGHT)
        for _ in range(9):
            self.assertEqual(self.send(ADD), TYPING)
            self.send(RIGHT)
        self.assertEqual(self.text(), b"")

    def test_cancel_and_close_erase_the_text(self):
        self.type("secret12")
        self.assertEqual(self.send(CANCEL), CANCELLED)
        self.lib.xo_keyboard_close()
        self.assertEqual((self.text(), self.lib.xo_keyboard_length()), (b"", 0))
        self.type("autre mot")
        self.lib.xo_keyboard_open(b"ENCORE", 1)                     # Opening again starts from nothing.
        self.assertEqual(self.text(), b"")
        self.assertEqual(self.lines()[:3], ["ENCORE", "<", "0 CARACTERE"])

    def test_text_is_only_given_to_a_large_enough_buffer(self):
        self.type("abcdefgh")
        out = ctypes.create_string_buffer(b"\xa5" * 16, 16)
        self.assertEqual(self.lib.xo_keyboard_text(out, 7), 0)
        self.assertEqual(self.lib.xo_keyboard_text(None, 64), 0)
        self.assertEqual(out.raw, b"\xa5" * 16)
        self.assertEqual(self.lib.xo_keyboard_text(out, 8), 8)
        self.assertEqual(out.raw, b"abcdefgh" + b"\xa5" * 8)

    def test_nothing_typed_reaches_the_network_log(self):
        self.lib.xo_console_tap(self.lib.xo_netlog_char)            # As in the running kernel.
        self.lib.xo_keyboard_open(b"MOT DE PASSE", 8)
        self.at = [0, 0, 0]
        self.type("Secret-99")
        self.send(ERASE)
        self.send(DONE)
        self.assertEqual(self.log(), [])

    # ---- from the menu
    def press(self, buttons=0):
        state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
        action = self.lib.xo_menu_input(ctypes.byref(state))
        released = PadState(1, 0, 0, 0, 0, 0, 0, 0)
        self.assertEqual(self.lib.xo_menu_input(ctypes.byref(released)), 0)
        return action

    def open_from_menu(self):
        info = MenuInfo(0, 0x1000, 0, self.config)
        self.lib.xo_menu_start(ctypes.byref(info))
        menu_goto(self.press, self.lines, "ESSAI DU CLAVIER", PAD_DOWN, 0x0200)
        self.assertIn("> ESSAI DU CLAVIER", self.lines())
        self.assertEqual(self.lib.xo_menu_private(), 0)
        self.assertEqual(self.press(PAD_A), 0)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_private()), (MENU_KEYBOARD, 1))
        self.assertEqual(self.lines()[0], "ESSAI DU CLAVIER (RIEN N'EST GARDE NI TRANSMIS)")

    def test_menu_entry_types_validates_and_forgets(self):
        self.lib.xo_console_tap(self.lib.xo_netlog_char)
        self.open_from_menu()
        self.log()
        for buttons in (PAD_A, PAD_RIGHT, PAD_A, PAD_DOWN, PAD_A, PAD_Y, PAD_A, PAD_X, PAD_LEFT, PAD_A):
            self.assertEqual(self.press(buttons), 0)
        self.assertEqual(self.text(), b"aboN")
        self.assertEqual(self.press(PAD_START), 0)                  # Too short: stays here.
        self.assertEqual(self.lib.xo_menu_screen(), MENU_KEYBOARD)
        for _ in range(5):
            self.press(PAD_A)
        self.assertEqual(self.press(PAD_START), 0)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_private()), (MENU_GROUP, 0))      # V1.28.0.
        self.assertEqual(self.lines()[-1], "CLAVIER : 9 CARACTERES SAISIS, TEXTE EFFACE")
        self.assertEqual((self.text(), self.lib.xo_keyboard_length()), (b"", 0))
        self.assertEqual(self.log(), ["CLAVIER : 9 CARACTERES SAISIS, TEXTE EFFACE"])    # The length, nothing else.
        self.assertFalse(any("ABON" in line for line in self.lines()))

    def test_menu_entry_can_be_cancelled(self):
        self.open_from_menu()
        for _ in range(10):
            self.press(PAD_A)
        self.assertEqual(self.press(PAD_B), 0)
        # V1.28.0: back to Réglages › Manettes et clavier, on its row.
        self.assertEqual(self.lib.xo_menu_screen(), MENU_GROUP)
        self.assertIn("> ESSAI DU CLAVIER", self.lines())
        self.assertEqual(self.lines()[-1], "CLAVIER : SAISIE ANNULEE, TEXTE EFFACE")
        self.assertEqual(self.text(), b"")

    def test_held_button_types_one_character(self):
        self.open_from_menu()
        held = PadState(1, PAD_A, 0, 0, 0, 0, 0, 0)
        for _ in range(20):
            self.lib.xo_menu_input(ctypes.byref(held))
        self.assertEqual(self.text(), b"a")


if __name__ == "__main__":
    unittest.main()

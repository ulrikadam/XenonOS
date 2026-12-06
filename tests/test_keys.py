"""Runs the USB keyboard path on Windows x64: the driver against a simulated
keyboard (tests/usb_sim.py), the French layout, and the typing into the
on-screen keyboard page. The simulated keyboard behaves as the USB HID
"boot" protocol describes: none of it was observed on a console, and no
real keyboard was ever plugged in. How the keys reach the menus is in
kernel/main.c and is not run here.
"""
import ctypes
import os
import struct
import unittest
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, PadState, load_renderer,
                          screen_text, snapshot)
from usb_sim import OHCI, POOL_BUS, Keyboard, Simulator, wired_pad

BLOCK = 4096
ENTER, ESCAPE, BACKSPACE, UP, DOWN, LEFT, RIGHT = range(0x100, 0x107)
SHIFT, RIGHT_SHIFT, ALTGR = 0x02, 0x20, 0x40


def code(text):
    return text.encode("latin-1")[0]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class KeyTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        s, c = snapshot(1280, 720, 1280), Config()
        self.assertEqual(self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)), 0)
        self.buf = (ctypes.c_uint32 * (c.bytes // 4))()
        self.assertEqual(self.lib.xo_console_init(ctypes.byref(c), self.buf, c.bytes, BACKGROUND), 0)
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write), DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))

    def lines(self):
        return [line for line in screen_text(self.lib)[:-1] if line]

    def attach(self, device, port=2, low_speed=False, controller=0):
        self.sim.devices[OHCI[controller]].plug(port, device, low_speed=low_speed)
        self.assertGreaterEqual(self.lib.xo_usb_start(), 1)
        self.lib.xo_console_home()
        self.lib.xo_console_clear_below()
        self.lib.xo_usb_poll()
        return device

    def keys(self, frames=4):
        """Let the controllers run, then take what the driver queued."""
        taken = []
        for _ in range(frames):
            self.sim.delay(1)
            self.lib.xo_usb_poll_keyboard()
            usage, modifiers = ctypes.c_uint32(), ctypes.c_uint32()
            while self.lib.xo_usb_key_take(ctypes.byref(usage), ctypes.byref(modifiers)):
                taken.append((usage.value, modifiers.value))
        return taken

    # ---- the driver
    def test_keyboard_is_recognised_and_set_up(self):
        keyboard = self.attach(Keyboard())
        self.assertEqual(self.lines(), ["USB0 PORT 3 : APPAREIL PLEINE VITESSE", "  IDENTITE 046D:C31C CLASSE 00",
                                        "  CLAVIER USB"])
        self.assertEqual((self.lib.xo_usb_keyboard(), keyboard.configured), (1, 1))
        # The simple protocol, then "only when a key changes", for interface 0.
        self.assertEqual(keyboard.class_requests, [(0x0b, 0, 0), (0x0a, 0, 0)])
        block = POOL_BUS
        # The end of the periodic list now leads to the keyboard: address 1, endpoint 1 IN, 8 bytes.
        self.assertEqual(self.sim.get32(block + 2304 + 12), block + 2432)
        self.assertEqual(self.sim.get32(block + 2432), 1 | (1 << 7) | 0x1000 | (8 << 16))
        self.assertEqual(self.sim.get32(block + 2432 + 12), block + 2816)     # V1.14.0: then the other pipes.

    def test_low_speed_keyboard(self):
        self.attach(Keyboard(), low_speed=True)
        self.assertEqual(self.lines()[0], "USB0 PORT 3 : APPAREIL BASSE VITESSE")
        self.assertEqual(self.sim.get32(POOL_BUS + 2432) & 0x2000, 0x2000)
        self.assertEqual(self.lib.xo_usb_keyboard(), 1)

    def test_a_keyboard_that_refuses_the_two_requests_still_works(self):
        keyboard = self.attach(Keyboard(accepts=False))
        self.assertEqual(self.lib.xo_usb_keyboard(), 1)
        keyboard.press(0x04)
        self.assertEqual(self.keys(), [(0x04, 0)])

    def test_each_key_counts_once_however_long_it_is_held(self):
        keyboard = self.attach(Keyboard())
        self.assertEqual(self.keys(), [])                           # Nothing pressed: nothing reported.
        keyboard.press(0x04)
        keyboard.press(0x04)                                        # Still held.
        keyboard.press(0x04, 0x05, modifiers=SHIFT)                 # A second key joins.
        keyboard.press(0x05, modifiers=SHIFT)                       # The first is released.
        keyboard.press()                                            # All released.
        keyboard.press(0x04)                                        # Pressed again: counts again.
        self.assertEqual(self.keys(12), [(0x04, 0), (0x05, SHIFT), (0x04, 0)])

    def test_rollover_and_empty_codes_are_not_keys(self):
        keyboard = self.attach(Keyboard())
        keyboard.press(1, 1, 1, 1, 1, 1)                            # "Too many keys": six times code 1.
        keyboard.press(0, 2, 3)
        self.assertEqual(self.keys(6), [])

    def test_many_keys_at_once_do_not_overflow(self):
        keyboard = self.attach(Keyboard())
        for start in (0x04, 0x0a, 0x10):
            keyboard.press(*range(start, start + 6))
        self.assertEqual(len(self.keys(1)) <= 8, True)
        taken = self.keys(8)
        self.assertLessEqual(len(taken), 16)
        self.assertTrue(all(4 <= usage < 0x16 for usage, _ in taken))

    def test_nothing_typed_stays_in_the_driver_memory(self):
        keyboard = self.attach(Keyboard())
        keyboard.press(0x17, 0x18, 0x19, modifiers=SHIFT)
        self.assertEqual(len(self.keys()), 3)
        self.assertEqual(self.sim.get(POOL_BUS + 2560, 16), bytes(16))  # The report was erased.

    def test_unplug_and_replug(self):
        keyboard = self.attach(Keyboard())
        hub = self.sim.devices[OHCI[0]]
        hub.unplug(2)
        self.lib.xo_usb_poll()
        self.assertIn("CLAVIER DEBRANCHE", self.lines())
        self.assertEqual(self.lib.xo_usb_keyboard(), 0)
        self.assertEqual(self.sim.get32(POOL_BUS + 2304 + 12), POOL_BUS + 2816)     # V1.14.0: the other pipes.
        self.assertEqual(self.keys(), [])
        fresh = Keyboard()
        hub.plug(2, fresh)
        self.lib.xo_usb_poll()
        fresh.press(0x2c)
        self.assertEqual(self.keys(), [(0x2c, 0)])

    def test_pad_and_keyboard_on_the_same_controller(self):
        pad = wired_pad()
        self.sim.devices[OHCI[0]].plug(0, pad)
        keyboard = self.attach(Keyboard())
        block = POOL_BUS
        # idle -> pad -> pad OUT -> keyboard's idle -> keyboard.
        self.assertEqual(self.sim.get32(block + 256 + 12), block + 512)
        self.assertEqual(self.sim.get32(block + 512 + 12), block + 272)
        self.assertEqual(self.sim.get32(block + 272 + 12), block + 2304)
        self.assertEqual(self.sim.get32(block + 2304 + 12), block + 2432)
        keyboard.press(0x28)
        pad.reports.append(bytes([0x00, 0x14, 0x00, 0x10]) + bytes(16))    # A on the pad.
        self.sim.delay(1)
        self.assertEqual(self.lib.xo_usb_poll_pad(), 1)
        state = ctypes.cast(self.lib.xo_usb_pad(), ctypes.POINTER(PadState)).contents
        self.assertEqual(state.buttons, 0x1000)
        self.assertEqual(self.keys(), [(0x28, 0)])

    # ---- the French layout
    def test_letters_are_where_a_french_keyboard_has_them(self):
        key = self.lib.xo_keymap
        self.assertEqual([chr(key(u, 0, 0)) for u in (0x14, 0x1a, 0x08, 0x15, 0x17, 0x1c)], list("azerty"))
        self.assertEqual([chr(key(u, 0, 0)) for u in (0x04, 0x16, 0x07, 0x33)], list("qsdm"))
        self.assertEqual([chr(key(u, 0, 0)) for u in (0x1d, 0x1b, 0x06, 0x10)], list("wxc,"))
        self.assertEqual([chr(key(u, SHIFT, 0)) for u in (0x14, 0x33, 0x10)], list("AM?"))
        self.assertEqual(chr(key(0x14, RIGHT_SHIFT, 0)), "A")

    def test_top_row_signs_digits_and_altgr(self):
        key = self.lib.xo_keymap
        top = range(0x1e, 0x28)
        self.assertEqual(bytes(key(u, 0, 0) for u in top).decode("latin-1"), "&\xe9\"'(-\xe8_\xe7\xe0")
        self.assertEqual("".join(chr(key(u, SHIFT, 0)) for u in top), "1234567890")
        self.assertEqual("".join(chr(key(u, ALTGR, 0)) for u in range(0x1f, 0x28)), "~#{[|`\\^@")
        self.assertEqual((chr(key(0x2d, ALTGR, 0)), chr(key(0x2e, ALTGR, 0)), chr(key(0x2e, SHIFT, 0))), ("]", "}", "+"))

    def test_caps_lock_touches_letters_only(self):
        key = self.lib.xo_keymap
        self.assertEqual((chr(key(0x14, 0, 1)), chr(key(0x14, SHIFT, 1))), ("A", "a"))
        self.assertEqual((chr(key(0x09, 0, 1)), chr(key(0x09, SHIFT, 1))), ("F", "f"))
        self.assertEqual((chr(key(0x1e, 0, 1)), chr(key(0x1e, SHIFT, 1))), ("&", "1"))

    def test_keys_that_are_not_characters(self):
        key = self.lib.xo_keymap
        self.assertEqual([key(u, 0, 0) for u in (0x28, 0x58, 0x29, 0x2a, 0x52, 0x51, 0x50, 0x4f)],
                         [ENTER, ENTER, ESCAPE, BACKSPACE, UP, DOWN, LEFT, RIGHT])
        for usage in (0, 1, 3, 0x39, 0x3a, 0x45, 0x65, 0xe0, 0xff, 0x1234):
            self.assertEqual(key(usage, 0, 0), 0, usage)           # Function keys and the rest: nothing.
        self.assertEqual(key(0x14, ALTGR, 0), 0)                    # AltGr + a letter: nothing.

    def test_every_printable_ascii_character_can_be_typed(self):
        key = self.lib.xo_keymap
        reachable = set()
        for usage in range(0x04, 0x68):
            for modifiers in (0, SHIFT, ALTGR):
                reachable.add(key(usage, modifiers, 0))
        missing = [chr(c) for c in range(32, 127) if c not in reachable]
        self.assertEqual(missing, [])                               # A Wi-Fi password can use any of them.

    # ---- typing into the on-screen keyboard page
    def test_typed_characters_go_into_the_text(self):
        self.lib.xo_keyboard_open(b"MOT DE PASSE", 8)
        for ch in b"Ab3 {~}":
            self.assertEqual(self.lib.xo_keyboard_type(ch), 0)
        for ch in (0, 7, 0x1f, 0x7f, code("\xe9"), 0xdf, 0x100, 0x12345):  # Not printable ASCII: ignored.
            self.lib.xo_keyboard_type(ch)
        out = ctypes.create_string_buffer(64)
        length = self.lib.xo_keyboard_text(out, 64)
        self.assertEqual(out.raw[:length], b"Ab3 {~}")
        self.assertEqual(self.lines()[1], "Ab3_{~}<")
        self.lib.xo_keyboard_close()

    def test_typing_stops_at_the_longest_password(self):
        self.lib.xo_keyboard_open(b"MOT DE PASSE", 8)
        for _ in range(70):
            self.lib.xo_keyboard_type(ord("x"))
        self.assertEqual(self.lib.xo_keyboard_length(), 63)
        self.assertTrue(any("PAS PLUS DE 63" in line for line in self.lines()))
        self.lib.xo_keyboard_close()

    def test_accents_only_where_they_are_allowed(self):
        self.lib.xo_keyboard_open(b"ESSAI", 1)
        self.lib.xo_keyboard_accents(1)
        for ch in "a\xe9\xf1\xdf\xa9\x80":                     # The last two cannot be drawn: ignored.
            self.lib.xo_keyboard_type(code(ch))
        out = ctypes.create_string_buffer(64)
        length = self.lib.xo_keyboard_text(out, 64)
        self.assertEqual(out.raw[:length], "a\xe9\xf1\xdf".encode("latin-1"))
        self.lib.xo_keyboard_open(b"MOT DE PASSE", 8)           # Opening again forbids them.
        self.lib.xo_keyboard_type(code("\xe9"))
        self.assertEqual(self.lib.xo_keyboard_length(), 0)
        self.lib.xo_keyboard_close()

    # ---- the other keyboards
    def layout(self, index):
        self.lib.xo_keymap_select(index)
        self.addCleanup(self.lib.xo_keymap_select, 0)
        return self.lib.xo_keymap

    def typed(self, key, usages, modifiers=0):
        return bytes(key(u, modifiers, 0) for u in usages).decode("latin-1")

    def test_names_and_choice(self):
        names = [self.lib.xo_keymap_name(i).decode() for i in range(7)]
        self.assertEqual(names, ["AZERTY FRANCE", "AZERTY BELGIQUE", "QWERTY ETATS-UNIS", "QWERTY ROYAUME-UNI",
                                 "QWERTZ ALLEMAGNE", "QWERTY ESPAGNE", "QWERTY ITALIE"])
        self.assertEqual(self.lib.xo_keymap_name(99), b"AZERTY FRANCE")
        self.layout(99)
        self.assertEqual(self.lib.xo_keymap_selected(), 0)      # Unknown: France.
        self.layout(4)
        self.assertEqual(self.lib.xo_keymap_selected(), 4)

    def test_letter_rows_of_each_keyboard(self):
        top, middle, bottom = range(0x14, 0x14 + 1), None, None
        rows = {0: ("azerty", "qsdfgh", "wxcvbn"), 1: ("azerty", "qsdfgh", "wxcvbn"), 2: ("qwerty", "asdfgh", "zxcvbn"),
                3: ("qwerty", "asdfgh", "zxcvbn"), 4: ("qwertz", "asdfgh", "yxcvbn"), 5: ("qwerty", "asdfgh", "zxcvbn"),
                6: ("qwerty", "asdfgh", "zxcvbn")}
        places = ((0x14, 0x1a, 0x08, 0x15, 0x17, 0x1c), (0x04, 0x16, 0x07, 0x09, 0x0a, 0x0b),
                  (0x1d, 0x1b, 0x06, 0x19, 0x05, 0x11))
        for index, expected in rows.items():
            key = self.layout(index)
            self.assertEqual(tuple(self.typed(key, row) for row in places), expected, index)
            self.assertEqual(self.typed(key, places[0], SHIFT), expected[0].upper(), index)

    def test_digit_rows(self):
        digits = range(0x1e, 0x28)
        self.assertEqual(self.typed(self.layout(1), digits), "&\xe9\x22'(\xa7\xe8!\xe7\xe0")
        self.assertEqual(self.typed(self.layout(1), digits, SHIFT), "1234567890")
        for index in (2, 3, 4, 5, 6):
            self.assertEqual(self.typed(self.layout(index), digits), "1234567890", index)
        self.assertEqual(self.typed(self.layout(2), digits, SHIFT), "!@#$%^&*()")
        self.assertEqual(self.typed(self.layout(3), digits, SHIFT), "!\x22\xa3$%^&*()")
        self.assertEqual(self.typed(self.layout(4), digits, SHIFT), "!\x22\xa7$%&/()=")
        self.assertEqual(self.typed(self.layout(5), digits, SHIFT), "!\x22\xb7$%&/()=")
        self.assertEqual(self.typed(self.layout(6), digits, SHIFT), "!\x22\xa3$%&/()=")

    def test_letters_of_their_own(self):
        key = self.layout(4)                                    # Germany.
        self.assertEqual(self.typed(key, (0x2f, 0x33, 0x34, 0x2d)), "\xfc\xf6\xe4\xdf")
        self.assertEqual(self.typed(key, (0x2f, 0x33, 0x34), SHIFT), "\xdc\xd6\xc4")
        self.assertEqual((chr(key(0x2f, 0, 1)), chr(key(0x2f, SHIFT, 1))), ("\xdc", "\xfc"))   # Caps Lock.
        self.assertEqual((chr(key(0x14, ALTGR, 0)), chr(key(0x24, ALTGR, 0)), chr(key(0x2d, ALTGR, 0))),
                         ("@", "{", "\\"))
        key = self.layout(5)                                    # Spain.
        self.assertEqual(self.typed(key, (0x33, 0x31, 0x2e)), "\xf1\xe7\xa1")
        self.assertEqual(self.typed(key, (0x33, 0x31, 0x2e), SHIFT), "\xd1\xc7\xbf")
        self.assertEqual((chr(key(0x1e, ALTGR, 0)), chr(key(0x1f, ALTGR, 0))), ("|", "@"))
        key = self.layout(6)                                    # Italy.
        self.assertEqual(self.typed(key, (0x2f, 0x33, 0x34, 0x31, 0x2e)), "\xe8\xf2\xe0\xf9\xec")
        self.assertEqual(self.typed(key, (0x2f, 0x33), SHIFT), "\xe9\xe7")
        self.assertEqual(chr(key(0x2f, 0, 1)), "\xe8")           # Two different letters: Caps Lock leaves them.
        key = self.layout(3)                                    # United Kingdom.
        self.assertEqual((chr(key(0x34, SHIFT, 0)), chr(key(0x31, 0, 0)), chr(key(0x64, SHIFT, 0))), ("@", "#", "|"))

    def test_control_and_alt_together_are_altgr(self):
        key = self.layout(0)
        for modifiers in (0x40, 0x01 | 0x04, 0x10 | 0x04):
            self.assertEqual(chr(key(0x27, modifiers, 0)), "@")
        self.assertEqual(chr(key(0x27, 0x04, 0)), "\xe0")        # Alt alone changes nothing.

    def test_every_printable_ascii_character_on_every_keyboard(self):
        for index in range(7):
            key = self.layout(index)
            reachable = set()
            for usage in range(0x04, 0x68):
                for modifiers in (0, SHIFT, ALTGR):
                    got = key(usage, modifiers, 0)
                    reachable.add(self.lib.xo_keymap_compose(got, 32) if got >= 0x200 else got)
            missing = [chr(c) for c in range(32, 127) if c not in reachable]
            self.assertEqual(missing, [], index)

    def test_every_character_of_every_keyboard_can_be_drawn(self):
        for index in range(7):
            key = self.layout(index)
            for usage in range(0x04, 0x68):
                for modifiers in (0, SHIFT, ALTGR):
                    got = key(usage, modifiers, 0)
                    if 0 < got < 0x100:
                        self.assertEqual(self.lib.xo_video_printable(got), 1, (index, usage, modifiers, got))

    # ---- accents typed in two keys
    def test_dead_accents(self):
        compose = self.lib.xo_keymap_compose
        grave, acute, circumflex, tilde, diaeresis = range(0x201, 0x206)
        table = {circumflex: ("aeiouAEIOU", "\xe2\xea\xee\xf4\xfb\xc2\xca\xce\xd4\xdb"),
                 diaeresis: ("aeiouyAEIOU", "\xe4\xeb\xef\xf6\xfc\xff\xc4\xcb\xcf\xd6\xdc"),
                 grave: ("aeiouAEIOU", "\xe0\xe8\xec\xf2\xf9\xc0\xc8\xcc\xd2\xd9"),
                 acute: ("aeiouyAEIOUY", "\xe1\xe9\xed\xf3\xfa\xfd\xc1\xc9\xcd\xd3\xda\xdd"),
                 tilde: ("anoANO", "\xe3\xf1\xf5\xc3\xd1\xd5")}
        for dead, (letters, expected) in table.items():
            self.assertEqual(bytes(compose(dead, ord(c)) for c in letters).decode("latin-1"), expected, dead)
        self.assertEqual(bytes(compose(d, 32) for d in range(0x201, 0x206)).decode("latin-1"), "`\xb4^~\xa8")
        for dead, letter in ((tilde, "e"), (tilde, "u"), (circumflex, "n"), (grave, "y"), (diaeresis, "Y"),
                             (circumflex, "1"), (0x200, "a"), (0x206, "a"), (0, "a"), (65, "a")):
            self.assertEqual(compose(dead, ord(letter)), 0, (dead, letter))

    def follow(self, keys):
        pending, out, typed = ctypes.c_uint32(0), (ctypes.c_uint32 * 2)(), []
        for key in keys:
            count = self.lib.xo_keymap_type(ctypes.byref(pending), key, out)
            typed += [out[i] for i in range(count)]
        return bytes(typed).decode("latin-1"), pending.value

    def test_an_accent_waits_for_its_letter(self):
        circumflex, diaeresis = 0x203, 0x205
        self.assertEqual(self.follow([ord("a"), circumflex, ord("e"), ord("b")]), ("a\xeab", 0))
        self.assertEqual(self.follow([circumflex]), ("", circumflex))             # Nothing typed yet.
        self.assertEqual(self.follow([circumflex, ord("t")]), ("^t", 0))           # No such letter: both.
        self.assertEqual(self.follow([circumflex, 32]), ("^", 0))
        self.assertEqual(self.follow([circumflex, circumflex]), ("^", 0))          # Twice: the accent.
        self.assertEqual(self.follow([circumflex, diaeresis, ord("o")]), ("\xf6", 0))   # The last one counts.
        self.assertEqual(self.follow([circumflex, ENTER, 0, ord("o")]), ("\xf4", 0))    # Other keys do not break it.
        key = self.layout(0)                                    # On the French keyboard: the key right of P.
        self.assertEqual(self.follow([key(0x2f, 0, 0), key(0x08, 0, 0), key(0x2f, SHIFT, 0), key(0x0c, 0, 0)]),
                         ("\xea\xef", 0))

    # ---- a key kept down
    def test_repeat_after_a_delay_then_steadily(self):
        state = (ctypes.c_uint32 * 2)()
        repeat = lambda held, now: self.lib.xo_key_repeat(state, held, now)
        self.assertEqual(repeat(0x04, 1000), 0)                 # Just pressed: typed once elsewhere.
        self.assertEqual([repeat(0x04, t) for t in range(1001, 1450, 7)].count(1), 0)
        self.assertEqual(repeat(0x04, 1450), 1)
        times = [t for t in range(1451, 2451) if repeat(0x04, t)]
        self.assertEqual(times, list(range(1540, 2451, 90)))    # Eleven a second.
        self.assertEqual(repeat(0x05, 2500), 0)                 # Another key: the delay starts again.
        self.assertEqual(repeat(0x05, 2949), 0)
        self.assertEqual(repeat(0x05, 2950), 1)
        self.assertEqual(repeat(0, 2960), 0)                    # Released.
        self.assertEqual(repeat(0, 9000), 0)
        self.assertEqual(repeat(0x05, 9001), 0)
        self.assertEqual(self.lib.xo_key_repeat(None, 4, 0), 0)

    def test_repeat_survives_the_clock_wrapping(self):
        state = (ctypes.c_uint32 * 2)()
        self.assertEqual(self.lib.xo_key_repeat(state, 4, 0xffffff00), 0)
        self.assertEqual(self.lib.xo_key_repeat(state, 4, 0xffffffff), 0)
        self.assertEqual(self.lib.xo_key_repeat(state, 4, 0x000000c2), 1)   # 450 ms later.

    def test_driver_tells_which_key_is_kept_down(self):
        keyboard = self.attach(Keyboard())
        modifiers = ctypes.c_uint32(0)
        held = lambda: self.lib.xo_usb_key_held(ctypes.byref(modifiers))
        self.assertEqual(held(), 0)
        keyboard.press(0x04)
        self.keys()
        self.assertEqual((held(), modifiers.value), (0x04, 0))
        keyboard.press(0x04, 0x05, modifiers=SHIFT)             # The newest one is the one that repeats.
        self.keys()
        self.assertEqual((held(), modifiers.value), (0x05, SHIFT))
        keyboard.press(0x04, modifiers=SHIFT)                   # Released: nothing repeats, though A is down.
        self.keys()
        self.assertEqual(held(), 0)
        keyboard.press(0x06)
        self.keys()
        self.assertEqual(held(), 0x06)
        self.sim.devices[OHCI[0]].unplug(2)
        self.lib.xo_usb_poll()
        self.assertEqual(held(), 0)                             # Unplugged while held: no endless repeat.
        self.assertEqual(self.lib.xo_usb_key_held(None), 0)


if __name__ == "__main__":
    unittest.main()

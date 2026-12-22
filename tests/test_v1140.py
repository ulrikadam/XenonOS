"""V1.14.0 (M144), on Windows x64, the user's "ok pour le 1080 mais dans
reglage ils faut ajouter un menu RESOLUTION / et on travail ca dans la meme
etape / Le hub, la souris, plusieurs manettes" (6 December 2026):

- more pads (kernel/usb.c): the wireless receiver's other three places, a
  second and third wired pad, players 2 to 4 with their lights as
  libxenon's usbctrl.c sends them;
- a boot mouse (libxenon's usbhid.c: the boot protocol), its pointer and
  its clicks (kernel/main.c, kernel/shell.c's hits);
- one hub on a console's plug (libxenon's usbhub.c: its descriptor, each
  port powered, reset and identified on a change);
- Réglages › Résolution (kernel/menu.c), the 1080p kept for the power-ons
  in REGLAGES.SAV version 5, the way back (LB + RB + B held 3 s);
- the programs' version 10: another player's pad, the mouse.

The devices are tests/usb_sim.py's, written from the USB 2.0 standard and
libxenon's drivers; nothing here was seen on a console. kernel/main.c is
checked by its form.
"""
import ctypes
import os
import re
import unittest
from pathlib import Path
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, MenuInfo, OfProgram, PadState,
                          load_renderer, menu_goto, screen_text, snapshot)
from test_interface import Canvas, Status, reference_index
from test_usb import wired_report
from usb_sim import BLOCK, OHCI, POOL_BUS, Hub, Keyboard, Mouse, Simulator, UsbKey, wired_pad, wireless_receiver

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
USB = (ROOT / "kernel/usb.c").read_text(encoding="utf-8")
A, B, X, UP, DOWN, LB, RB = 0x1000, 0x2000, 0x4000, 0x0001, 0x0002, 0x0100, 0x0200
PIPES_AT, PIPE_BYTES = 2816, 256
HIT_TAB, HIT_CARD, HIT_ROW, HIT_KEY = 1, 2, 3, 4
MENU_MAIN = 0


def function(text, head):
    start = text.index(head)
    return text[start:text.index("\n}\n", start) + 2]


def radio(buttons=0):
    """A pad's report as the receiver sends it: the wired report from byte 4."""
    return bytes([0x00, 0x01, 0x00, 0xf0, 0x00, 0x13]) + wired_report(buttons)[2:]


class MouseState(ctypes.Structure):
    _fields_ = [("buttons", ctypes.c_uint32), ("changed", ctypes.c_uint32), ("dx", ctypes.c_int), ("dy", ctypes.c_int),
                ("wheel", ctypes.c_int)]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class UsbBase(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        s, c = snapshot(1280, 720, 1280), Config()
        self.assertEqual(self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)), 0)
        self.config = c
        self.buf = (ctypes.c_uint32 * (c.bytes // 4))()
        self.clear()
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write), DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))

    def tearDown(self):
        for base in OHCI:
            if base in self.sim.devices:
                self.assertEqual(self.sim.devices[base].bad_dma, [])

    def clear(self):
        self.assertEqual(self.lib.xo_console_init(ctypes.byref(self.config), self.buf, self.config.bytes, BACKGROUND), 0)

    def lines(self):
        return [line for line in screen_text(self.lib)[:-1] if line]

    def start(self):
        self.assertGreaterEqual(self.lib.xo_usb_start(), 1)
        self.clear()
        self.lib.xo_usb_poll()

    def turns(self, count=1):
        """The kernel's millisecond: the first pad, then the others."""
        events = 0
        for _ in range(count):
            self.sim.delay(1)
            events |= self.lib.xo_usb_poll_pad() | self.lib.xo_usb_poll_more()
        return events

    def player(self, n):
        pointer = self.lib.xo_usb_player(n)
        return ctypes.cast(pointer, ctypes.POINTER(PadState)).contents if pointer else None

    def mouse(self):
        state = MouseState()
        return state if self.lib.xo_usb_mouse_take(ctypes.byref(state)) else None

    def pipe_ed(self, controller, i):
        return self.sim.get32s(POOL_BUS + controller * BLOCK + PIPES_AT + i * PIPE_BYTES + 16, 4)

    def pipe_linked(self, controller, i):
        line = POOL_BUS + controller * BLOCK + PIPES_AT + i * PIPE_BYTES
        return self.sim.get32(line + 12) == line + 16


class PadTests(UsbBase):
    def test_the_receivers_four_places_players_2_to_4(self):
        receiver = self.sim.devices[OHCI[1]].plug(3, wireless_receiver()) or self.sim.devices[OHCI[1]].device[3]
        self.start()
        self.sim.delay(3)
        poll = bytes([0, 0, 0, 0x40]) + bytes(8)
        self.assertEqual(sorted(receiver.sent), [(n, poll) for n in (1, 3, 5, 7)])      # Who is there, each place.
        self.assertEqual([self.pipe_linked(1, i) for i in range(5)], [True, True, True, False, False])
        receiver.queues[3] = [bytes([0x08, 0x80])]                                 # The second place links.
        self.assertTrue(self.turns(3) & 2)
        self.assertIn("MANETTE 2 CONNECTEE", self.lines())
        self.sim.delay(3)
        self.assertIn((3, bytes([0, 0, 8, 0x43]) + bytes(8)), receiver.sent)      # libxenon's 0x40 + 2 + 1.
        receiver.reports.append(bytes([0x08, 0x80]))                              # The first place: player 1.
        receiver.queues[7] = [bytes([0x08, 0x80])]                                # The fourth: player 3.
        self.turns(3)
        self.sim.delay(3)
        self.assertIsNotNone(self.player(1))
        self.assertIn((7, bytes([0, 0, 8, 0x44]) + bytes(8)), receiver.sent)
        receiver.queues[7].append(radio(A))
        receiver.queues[3].append(radio(B))
        self.turns(3)
        self.assertEqual((self.player(2).buttons, self.player(3).buttons), (B, A))
        self.assertIsNone(self.player(4))
        receiver.queues[3].append(bytes([0x08, 0x00]))                            # Switched off: player 2 free.
        self.turns(3)
        self.assertIn("MANETTE 2 ETEINTE", self.lines())
        self.assertIsNone(self.player(2))
        receiver.queues[5] = [bytes([0x08, 0x80])]                                # The third place takes it.
        self.turns(3)
        self.assertEqual(self.player(2).connected, 1)

    def test_a_second_and_third_wired_pad(self):
        pads = [wired_pad(), wired_pad(), wired_pad()]
        for port, pad in enumerate(pads):
            self.sim.devices[OHCI[0]].plug(port, pad)
        self.start()
        self.sim.delay(3)
        self.assertEqual([p.sent for p in pads], [[(1, bytes([1, 3, 2]))], [(1, bytes([1, 3, 3]))], [(1, bytes([1, 3, 4]))]])
        pads[2].reports.append(wired_report(X))
        self.turns(2)
        self.assertEqual(self.player(3).buttons, X)
        self.sim.devices[OHCI[0]].unplug(1)
        self.lib.xo_usb_poll()
        self.assertIn("MANETTE 2 DEBRANCHEE", self.lines())
        self.assertIsNone(self.player(2))
        self.assertEqual(self.pipe_ed(0, 0)[0] & 0x7f, 2)                         # Its line left as it was...
        self.assertFalse(self.pipe_linked(0, 0))                                  # ...but out of the list.

    def test_five_pipes_a_controller_no_more(self):
        hub = Hub(ports=7)
        self.sim.devices[OHCI[0]].plug(0, hub)
        for port in range(1, 8):
            hub.plug_below(port, wired_pad())
        self.start()
        self.assertEqual(self.lib.xo_usb_hub_ports(), 7)
        text = self.lines()
        self.assertIn("  PLUS DE PLACE POUR UNE MANETTE", text)
        self.assertEqual(sum(self.pipe_linked(0, i) for i in range(5)), 5)       # The hub's and four pads'.
        self.assertIsNotNone(self.player(1))
        self.assertIsNotNone(self.player(4))


class MouseTests(UsbBase):
    def test_a_boot_mouse_its_moves_and_its_wheel(self):
        mouse = Mouse()
        self.sim.devices[OHCI[0]].plug(2, mouse, low_speed=True)
        self.start()
        self.assertIn("  SOURIS USB", self.lines())
        self.assertEqual((mouse.configured, mouse.class_requests), (1, [(0x0b, 0, 0)]))     # The boot protocol.
        self.assertEqual(self.pipe_ed(0, 0)[0] & 0x2000, 0x2000)                  # Low speed: said in its ED.
        mouse.move(5, -3, 1, 1)
        mouse.move(2, 1, 1, 0)
        self.turns(4)
        m = self.mouse()
        self.assertEqual((m.buttons, m.dx, m.dy, m.wheel, m.changed), (1, 7, -2, 1, 1))
        m = self.mouse()
        self.assertEqual((m.dx, m.dy, m.wheel, m.changed), (0, 0, 0, 0))         # Taken once.
        self.sim.devices[OHCI[0]].plug(3, Mouse())
        self.lib.xo_usb_poll()
        self.assertIn("  UNE SOURIS EST DEJA SUIVIE", self.lines())
        self.sim.devices[OHCI[0]].unplug(2)
        self.lib.xo_usb_poll()
        self.assertIn("SOURIS DEBRANCHEE", self.lines())
        self.assertIsNone(self.mouse())

    def test_without_a_wheel(self):
        mouse = Mouse(wheel=False)
        self.sim.devices[OHCI[1]].plug(0, mouse)
        self.start()
        mouse.move(-4, 9, 2)
        self.turns(3)
        m = self.mouse()
        self.assertEqual((m.buttons, m.dx, m.dy, m.wheel), (2, -4, 9, 0))


class HubTests(UsbBase):
    def hub_with(self, **below):
        hub = Hub(ports=4)
        self.sim.devices[OHCI[0]].plug(1, hub)
        for port, device in below.items():
            low = isinstance(device, (Keyboard, Mouse))
            hub.plug_below(int(port[1:]), device, low_speed=low)
        self.start()
        return hub

    def test_what_is_behind_it_is_followed(self):
        pad, keyboard, mouse = wired_pad(), Keyboard(), Mouse()
        hub = self.hub_with(p2=pad, p3=keyboard, p4=mouse)
        requests = hub.hub_requests
        self.assertEqual(requests[0], (0xa0, 6, 0x2900, 0))                       # Its descriptor.
        self.assertEqual([r for r in requests if r[:3] == (0x23, 3, 8)], [(0x23, 3, 8, k) for k in range(1, 5)])
        self.assertEqual(sorted(r[3] for r in requests if r[:3] == (0x23, 3, 4)), [2, 3, 4])     # Each one reset.
        self.assertEqual(sorted(r[3] for r in requests if r[:3] == (0x23, 1, 20)), [2, 3, 4])
        self.assertEqual((pad.configured, keyboard.configured, mouse.configured), (1, 1, 1))
        self.assertEqual(self.lib.xo_usb_keyboard(), 1)
        pad.reports.append(wired_report(A))
        mouse.move(3, 3)
        self.turns(3)
        self.assertEqual(self.player(1).buttons, A)
        self.assertEqual(self.mouse().dx, 3)
        self.assertEqual(len({d.address for d in (hub, pad, keyboard, mouse)}), 4)   # An address each.

    def test_a_port_emptied_then_used_again(self):
        pad = wired_pad()
        hub = self.hub_with(p2=pad, p4=Mouse())
        hub.unplug_below(2)
        self.turns(3)                                                             # Its interrupt says port 2.
        self.lib.xo_usb_poll()
        self.assertIn("HUB PORT 2 : DEBRANCHE", self.lines())
        self.assertIn("MANETTE DEBRANCHEE", self.lines())
        self.assertIsNone(self.lib.xo_usb_pad())
        self.assertIsNotNone(self.mouse())                                       # The rest stays.
        fresh = wired_pad()
        hub.plug_below(2, fresh)
        self.turns(3)
        self.lib.xo_usb_poll()
        self.assertEqual(fresh.configured, 1)
        fresh.reports.append(wired_report(B))
        self.turns(2)
        self.assertEqual(self.player(1).buttons, B)

    def test_no_key_and_no_hub_behind_it(self):
        image = bytearray(512 * 64)
        self.hub_with(p1=UsbKey(image), p2=Hub(ports=2))
        text = self.lines()
        self.assertIn("  CLE USB SUR UN HUB : BRANCHEZ-LA SUR LA CONSOLE", text)
        self.assertIn("  UN HUB SUR UN HUB N'EST PAS SUIVI", text)
        self.assertEqual(self.lib.xo_usb_storage_blocks(), 0)

    def test_the_hub_unplugged_lets_everything_go(self):
        self.hub_with(p1=wired_pad(), p2=Keyboard(), p3=Mouse(), p4=wired_pad())
        self.assertIsNotNone(self.player(2))
        self.sim.devices[OHCI[0]].unplug(1)
        self.lib.xo_usb_poll()
        self.assertEqual((self.lib.xo_usb_keyboard(), self.lib.xo_usb_hub_ports()), (0, 0))
        self.assertIsNone(self.lib.xo_usb_pad())
        self.assertIsNone(self.player(2))
        self.assertIsNone(self.mouse())
        self.assertFalse(any(self.pipe_linked(0, i) for i in range(5)))


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ResolutionMenuTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        s, c = snapshot(1280, 720, 1280), Config()
        self.assertEqual(self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)), 0)
        self.config = c
        self.buf = (ctypes.c_uint32 * (c.bytes // 4))()
        self.assertEqual(self.lib.xo_console_init(ctypes.byref(c), self.buf, c.bytes, BACKGROUND), 0)
        self.lib.xo_menu_set_resolution(0, 0)
        self.lib.xo_menu_start(ctypes.byref(MenuInfo(0, 0x1000, 0, c)))

    def lines(self):
        return [line for line in screen_text(self.lib)[:-1] if line]

    def press(self, buttons):
        state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
        action = self.lib.xo_menu_input(ctypes.byref(state))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))
        return action

    def test_its_card_its_page_its_choice(self):
        settings = 5                                                              # Réglages (V1.28.0: Réseau inside).
        self.assertEqual(self.lib.xo_menu_entries(settings), 8)   # V1.78.0: Son.                  # V1.35.0: no Workshop, no Son; V1.72.0: Émulateurs.
        self.assertEqual(self.lib.xo_menu_entry_label(settings, 1), b"Affichage")    # V1.28.0: its sub-menu.
        menu_goto(self.press, self.lines, "RESOLUTION")
        self.assertIn("> RESOLUTION : 720P", self.lines())
        self.press(A)
        text = "\n".join(self.lines())
        self.assertIn("> 720P : LE MODE DE LIBXENON (ACTUEL, AU DEMARRAGE)", text)
        self.assertIn("  1080P : LE MODE DU TABLEAU DE BORD", text)
        self.assertIn("LB + RB + B TENUS 3 SECONDES", text)
        self.press(DOWN)
        self.assertEqual(self.lib.xo_menu_resolution_choice(), 1)
        action = self.press(A)
        self.assertEqual(action, self.action_number("XO_ACTION_RESOLUTION"))
        self.press(B)
        self.assertEqual(self.lib.xo_menu_screen(), 45)                         # V1.28.0: XO_MENU_GROUP, Affichage.
        self.lib.xo_menu_set_resolution(1, 1)
        self.press(DOWN)
        self.press(DOWN)
        self.assertIn("> RESOLUTION : 1080P", self.lines())
        self.lib.xo_menu_resolution_page()
        self.assertIn("1080P : LE MODE DU TABLEAU DE BORD (ACTUEL, AU DEMARRAGE)", "\n".join(self.lines()))

    @staticmethod
    def action_number(name):
        header = (ROOT / "include/menu.h").read_text(encoding="utf-8")
        names = re.findall(r"XO_ACTION_\w+", header[header.index("enum { XO_ACTION_NONE"):].split("};")[0])
        return names.index(name)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class HitTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        self.k = Canvas(self.lib, 1280, 720)
        self.text_config = Config(0x1e000000, 1280, 720, 1280, 1280 * 736 * 4)
        self.text = (ctypes.c_uint32 * (self.text_config.bytes // 4))()
        self.assertEqual(self.lib.xo_console_init(ctypes.byref(self.text_config), self.text, self.text_config.bytes,
                                                  BACKGROUND), 0)
        self.lib.xo_menu_start(ctypes.byref(MenuInfo(0, 0x1000, 0, self.k.c)))
        self.lib.xo_menu_set_settings(4, 0)
        self.lib.xo_shell_reset()
        self.status = Status(b"21:30", b"V1.14.0", b"", 1, 54, 12, 23, 0, b"", 0, 0, 0)

    def face(self, page=0, now=5000):
        ctypes.memset(self.k.buf, 0, ctypes.sizeof(self.k.buf))          # The same ground under each face.
        self.lib.xo_shell_face(self.k.canvas, now, page, ctypes.byref(self.status), 0)
        return bytes(self.k.buf)

    def hits(self):
        found = {}
        for y in range(0, 720, 6):
            for x in range(0, 1280, 6):
                kind, index, chosen = ctypes.c_uint32(), ctypes.c_uint32(), ctypes.c_uint32()
                if self.lib.xo_shell_hit(x, y, ctypes.byref(kind), ctypes.byref(index), ctypes.byref(chosen)):
                    found.setdefault((kind.value, index.value), (x, y, chosen.value))
        return found

    def test_the_sections_cards_and_buttons(self):
        self.face()
        found = self.hits()
        self.assertEqual(sorted(i for k, i in found if k == HIT_TAB), list(range(7)))   # V1.26.0: Jeux; V1.28.0: Réseau in Réglages.
        self.assertEqual(sorted(i for k, i in found if k == HIT_CARD), list(range(self.lib.xo_menu_entries(0))))
        self.assertIn((HIT_KEY, 0), found)                                        # "A : Ouvrir".
        self.assertTrue(all(found[(HIT_CARD, i)][2] == self.lib.xo_menu_selection() for k, i in found if k == HIT_CARD))

    def test_a_lists_rows_and_the_chosen_one(self):
        self.lib.xo_menu_set_resolution(0, 0)
        self.lib.xo_menu_resolution_page()
        self.face(page=1)
        found = self.hits()
        self.assertEqual(sorted(i for k, i in found if k == HIT_ROW), [0, 1])
        self.assertEqual({found[(HIT_ROW, i)][2] for i in (0, 1)}, {0})          # Row 0 is the chosen one.
        self.assertIn((HIT_KEY, 1), found)                                        # "B : Retour".

    def test_the_pointer_is_drawn_last(self):
        without = self.face()
        self.status.pointer, self.status.pointer_x, self.status.pointer_y = 1, 640, 400
        self.lib.xo_shell_reset()
        drawn = self.face()
        changed = {i // 4 for i in range(0, len(drawn), 4) if drawn[i:i + 4] != without[i:i + 4]}
        inside = {reference_index(x, y, self.k.c.pitch) for x in range(640, 664) for y in range(400, 426)}
        self.assertTrue(changed)
        self.assertLessEqual(changed, inside)                                     # The arrow, nothing else.


    def test_the_classic_arrow(self):
        """V1.14.1: the user found the first one badly drawn."""
        arrow = ["B", "BB", "BWB", "BWWB", "BWWWB", "BWWWWB", "BWWWWWB", "BWWWWWWB", "BWWWWWWWB", "BWWWWWWWWB",
                 "BWWWWWWWWWB", "BWWWWWWBBBBB", "BWWWBWWB", "BWWBBWWB", "BWB  BWWB", "BB   BWWB", "B     BWWB",
                 "      BWWB", "       BB"]
        without = self.face()
        self.status.pointer, self.status.pointer_x, self.status.pointer_y = 1, 2, 300
        self.lib.xo_shell_reset()
        drawn = self.face()
        changed = {i // 4 for i in range(0, len(drawn), 4) if drawn[i:i + 4] != without[i:i + 4]}
        pitch = self.k.c.pitch
        want = {reference_index(2 + x, 300 + y, pitch) for y, row in enumerate(arrow) for x, ink in enumerate(row) if ink != " "}
        self.assertEqual(changed, want)
        dark = {drawn[4 * reference_index(2 + x, 300 + y, pitch):][:4] for y, row in enumerate(arrow)
                for x, ink in enumerate(row) if ink == "B"}
        light = {drawn[4 * reference_index(2 + x, 300 + y, pitch):][:4] for y, row in enumerate(arrow)
                 for x, ink in enumerate(row) if ink == "W"}
        self.assertEqual((len(dark), len(light)), (1, 1))                       # Two colours, one each.
        self.assertNotEqual(dark, light)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class RequestTests(unittest.TestCase):
    """Version 10's two requests, as kernel/user.c checks them."""

    SHIFT, BASE, END = 0x30000000, 0x00400000, 0x00800000

    def setUp(self):
        self.lib = OfProgram(load_renderer(), 0)
        for program in (0, 1): load_renderer().xo_user_reset(program)
        self.window = self.lib.xo_test_app_window() + 16
        self.lib.xo_user_reset()
        self.assertEqual(self.lib.xo_vm_user_map(self.SHIFT + self.BASE, self.BASE, self.END - self.BASE, 0x190), 0)
        self.addCleanup(self.lib.xo_user_reset)

    def check(self, number, *given):
        request = (ctypes.c_uint32 * 7)(number, *(list(given) + [0] * (6 - len(given))))
        values = (ctypes.c_uint32 * 6)()
        return list(values) if self.lib.xo_user_check(request, values) else None

    def test_a_players_pad_and_the_mouse(self):
        header = (ROOT / "include/xo_app.h").read_text(encoding="utf-8")
        names = re.findall(r"XO_REQUEST_\w+", header[header.index("XO_REQUEST_TASKS"):].split("};")[0])
        player, mouse = 65 + names.index("XO_REQUEST_PLAYER_PAD"), 65 + names.index("XO_REQUEST_MOUSE")
        self.assertEqual((player, mouse), (70, 71))
        low = self.SHIFT + self.BASE
        self.assertEqual(self.check(player, 2, low + 0x100)[:2], [2, self.BASE + 0x100])
        for bad in (0, 5, 0xffffffff):
            self.assertIsNone(self.check(player, bad, low + 0x100), bad)
        for address in (self.SHIFT + self.END - 8, 0, self.BASE, low + 2):     # Past its end, not its own, crooked.
            self.assertIsNone(self.check(player, 1, address), hex(address))
            self.assertIsNone(self.check(mouse, address), hex(address))
        self.assertEqual(self.check(mouse, low + 0x40)[0], self.BASE + 0x40)


class FormTests(unittest.TestCase):
    def test_all_of_it_out_of_the_small_loader(self):
        block = USB[USB.index("/* ---- V1.14.0 (M144"):USB.index("/* Resets the port, gives the device an address")]
        self.assertTrue(block.startswith("/* ---- V1.14.0") and block.rstrip().endswith("#endif"))
        self.assertIn("#ifndef XO_IN_LOADER\n/* ---- V1.14.0 (M144", USB)
        self.assertIn("#ifdef XO_IN_LOADER\n#define LIST_END(memory) 0u", USB)
        self.assertIn("#ifdef XO_IN_LOADER\n    if (pad.bound) { xo_console_puts(\"  UNE MANETTE EST DEJA SUIVIE\\n\"); return; }", USB)

    def test_the_lights_are_libxenons(self):
        light = function(USB, "static void pipe_light(u32 c, u32 i) {")
        self.assertIn("u8 wired[3] = {0x01, 0x03, (u8)(0x02u + p->player - 1u)};", light)
        self.assertIn("u8 radio[12] = {0x00, 0x00, 0x08, (u8)(0x40u + 0x02u + p->player - 1u)};", light)

    def test_the_clicks_become_presses_one_at_a_time(self):
        feed = function(MAIN, "static void pointer_feed(void) {")
        self.assertNotIn("gap", feed)                                             # V1.14.1: no wait between two.
        self.assertIn("if (!pointer.count || loop.action || loop.app_running || loop.working || ui.app) return;", feed)
        self.assertLess(feed.index("u32 action = xo_menu_input(&s);"), feed.index("u32 after = xo_menu_input(&s);"))
        turn = function(MAIN, "static void pointer_turn(void) {")
        self.assertLess(turn.index("if (ui.resting) {"), turn.index("pointer_click();"))   # Waking takes the click.
        self.assertIn("pointer.app_wheel += m.wheel;", turn)
        click = function(MAIN, "static void pointer_click(void) {")
        for kind in ("XO_SHELL_HIT_KEY", "XO_SHELL_HIT_TAB", "XO_SHELL_HIT_CARD", "XO_SHELL_HIT_ROW"):
            self.assertIn(kind, click)

    def test_the_way_back_and_the_power_on(self):
        escape = function(MAIN, "static void hd_escape_turn(void) {")
        self.assertIn("xo_usb_player(n)", escape)                                 # Real pads only, any of them.
        self.assertNotIn("remote", escape)
        self.assertIn("loop.uptime_ms - hd_try.escape_since < HD_ESCAPE_MS", escape)
        self.assertIn("hd_try.escape_due = 1;", escape)
        self.assertIn("#define HD_ESCAPE (XO_PAD_LB | XO_PAD_RB | XO_PAD_B)", MAIN)
        now = function(MAIN, "static void hd_escape_now(void) {")
        self.assertLess(now.index("if (programs_open() || loop.working) {"), now.index("hd_back(\"SECOURS\");"))
        self.assertIn("hd_wanted = 0;", now)
        boot = function(MAIN, "static void hd_boot(void) {")
        self.assertLess(boot.index("if (code || !tv.p1080_60) {"), boot.index("xo_xenos_hd("))
        self.assertLess(boot.index("xo_xenos_hd("), boot.index("hd_sound_again();"))
        loop = MAIN[MAIN.index("    u32 guide_before = 1;\n    for (;;) {"):]
        self.assertLess(loop.index("hd_boot();"), loop.index("chip_ui_boot();"))
        choose = function(MAIN, "static void resolution_choose(void) {")
        self.assertLess(choose.index("if (loop.remote_until) {"), choose.index("hd_set();"))
        self.assertNotIn("hd_try.from_settings = 0;", MAIN)                       # V1.35.0: the Workshop is gone.
        keep = function(MAIN, "static void hd_keep(void) {")
        self.assertLess(keep.index("if (loop.remote_until) {"), keep.index("hd_wanted = 1;"))

    def test_the_settings_version_5(self):
        load = function(MAIN, "static void settings_load(void) {")
        self.assertIn("if (data[4] >= 5u) hd_wanted = data[11] == 1u;", load)
        self.assertIn("(data[4] == 4u && length >= 11u)", load)                  # Version 4 still read.

    def test_the_programs_version_10(self):
        header = (ROOT / "include/xo_app.h").read_text(encoding="utf-8")
        self.assertRegex(header, r"#define XO_API_VERSION (1[0-9]|[2-9][0-9])u")             # 10, or later (V1.15.0: 11).
        self.assertTrue(header.index("u32 (*task_wait)(u32 task);") < header.index("u32 (*player_pad)(u32 player")
                        < header.index("u32 (*mouse)(struct xo_app_mouse *state);"))
        for table in ("static struct xo_api api = {", "static struct xo_api remote_api = {"):
            body = MAIN[MAIN.index(table):]
            self.assertIn("_player_pad, ", body[:body.index("};")])

    def test_the_journal_lines_fit(self):
        for text in ("1080P : AU DEMARRAGE, NON (LE TELEVISEUR NE PREND PAS LE 1080P A 60 HZ)",
                     "1080P : AU DEMARRAGE (REGLAGES, SECOURS : LB + RB + B TENUS 3 S)",
                     "1080P : SECOURS (LB + RB + B TENUS 3 S), RETOUR AU 720P",
                     "1080P : GARDE, AUSSI AUX DEMARRAGES SUIVANTS (REGLAGES)"):
            self.assertLess(len(text), 100, text)


if __name__ == "__main__":
    unittest.main()

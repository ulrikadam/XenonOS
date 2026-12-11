"""The USB key at high speed, on Windows x64: the real driver (kernel/ehci.c,
kernel/usb.c) against a simulated high-speed controller (tests/usb_sim.py,
class Ehci) that shares its plugs with the simulated ordinary one.

The simulated controller follows the EHCI 1.0 specification as the driver
reads it. None of it was observed on a console: what the tests prove is
that the driver does what was intended, and that it falls back to ordinary
speed whenever the controller or the key does not play along.
"""
import ctypes
import os
import random
import unittest
from fat_image import FatImage
from native_video import (BACKGROUND, DELAY_HOOK, READ_HOOK, WRITE_HOOK, Config, FatEntry, PadState, load_renderer,
                          screen_text, snapshot)
from usb_sim import EHCI, OHCI, Keyboard, Simulator, UsbKey, plain_device, wifi_module, wireless_receiver

OK, ALREADY, NO_KEY, SHARED, START, NO_DEVICE, NOT_A_KEY, REFUSED = range(8)
READ_ONLY = {0x00, 0x03, 0x12, 0x25, 0x28}
EHCI_REGISTERS = {0x20, 0x24, 0x28, 0x38, 0x60} | {0x64 + 4 * i for i in range(8)}


class Fast(ctypes.Structure):
    _fields_ = [("controller", ctypes.c_uint32), ("stage_code", ctypes.c_uint32), ("plugs", ctypes.c_uint32),
                ("fast_plugs", ctypes.c_uint32), ("packet", ctypes.c_uint32), ("shares", ctypes.c_uint32)]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class FastKeyTests(unittest.TestCase):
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
        self.keys = []
        rng = random.Random(42)
        self.big = bytes(rng.randrange(256) for _ in range(70000))

    def tearDown(self):
        self.lib.xo_ehci_stop()                                     # The next test starts from ordinary speed.
        for key in self.keys:
            self.assertLessEqual(set(key.opcodes), READ_ONLY | set(key.allowed))
            self.assertTrue(all(lba < key.image.blocks for lba in key.image.reads))
        for base in OHCI + EHCI:
            self.assertEqual(self.sim.devices[base].bad_dma, [], hex(base))
        for base in EHCI:                                           # Nothing written outside the registers it has.
            self.assertLessEqual({off for off, _ in self.sim.devices[base].writes}, EHCI_REGISTERS)

    def lines(self):
        return [line for line in screen_text(self.lib)[:-1] if line]

    def key(self, controller=0, port=1, high_speed=True, tree=None, **options):
        key = UsbKey(FatImage(tree or {"GROS.BIN": self.big, "NOTE.TXT": b"bonjour"}, sectors_per_cluster=8), **options)
        key.high_speed, key.allowed = high_speed, ()
        self.keys.append(key)
        self.sim.devices[OHCI[controller]].plug(port, key)
        return key

    def boot(self):
        self.assertGreaterEqual(self.lib.xo_usb_start(), 1)
        self.lib.xo_usb_poll()

    def fast(self, shared_allowed=0):
        report = Fast()
        return self.lib.xo_usb_storage_fast(ctypes.byref(report), shared_allowed), report

    def file(self, name=b"GROS.BIN"):
        fs = self.lib.xo_disk_volume(None)
        if not fs: return None
        entry = FatEntry()
        if self.lib.xo_app_find(fs, 0, name, ctypes.byref(entry)): return None
        out = ctypes.create_string_buffer(entry.size + 1)
        done = ctypes.c_uint32()
        if self.lib.xo_fat_read(fs, entry.cluster, entry.size, 0, out, entry.size, ctypes.byref(done)): return None
        return out.raw[:done.value]

    # ---- the switch
    def test_key_goes_to_high_speed_and_reads_the_same(self):
        key = self.key()
        self.boot()
        self.assertEqual(self.file(), self.big)                     # At ordinary speed first.
        ordinary = len(self.sim.devices[EHCI[0]].transfers)
        self.assertEqual(ordinary, 0)
        code, report = self.fast()
        self.assertEqual((code, report.controller, report.plugs, report.fast_plugs, report.packet), (OK, 0, 4, 1, 512))
        self.assertEqual((self.lib.xo_usb_storage_is_fast(), self.lib.xo_ehci_on()), (1, 1))
        self.assertEqual(self.file(), self.big)
        self.assertEqual(self.file(b"NOTE.TXT"), b"bonjour")
        fast = self.sim.devices[EHCI[0]]
        self.assertGreater(len(fast.transfers), 20)
        self.assertTrue(all(address in (0, 1) for address, *_ in fast.transfers))
        self.assertEqual(key.address, 1)
        self.assertTrue(key.fast)
        self.assertEqual(self.fast()[0], ALREADY)                   # A second request changes nothing.
        self.assertEqual(self.file(), self.big)

    def test_the_ordinary_controller_does_not_take_the_key_for_unplugged(self):
        self.key()
        self.boot()
        self.assertEqual(self.fast()[0], OK)
        self.lib.xo_console_home()
        self.lib.xo_console_clear_below()
        self.lib.xo_usb_poll()
        self.assertEqual(self.lines(), [])                          # Its plug is empty on that side: nothing to say.
        self.assertEqual(self.lib.xo_usb_storage_is_fast(), 1)
        self.assertEqual(self.file(), self.big)
        for _ in range(5):
            self.lib.xo_usb_poll()
        self.assertEqual(self.file(b"NOTE.TXT"), b"bonjour")

    def test_a_keyboard_on_the_same_controller_comes_back_by_itself(self):
        keyboard = Keyboard()
        self.sim.devices[OHCI[0]].plug(2, keyboard)
        self.key()
        self.boot()
        self.assertEqual(self.lib.xo_usb_keyboard(), 1)
        self.assertEqual(self.fast()[0], OK)
        self.lib.xo_console_home()
        self.lib.xo_console_clear_below()
        self.lib.xo_usb_poll()
        text = self.lines()
        self.assertIn("CLAVIER USB", [line.strip() for line in text])        # Recognised again.
        self.assertEqual(self.lib.xo_usb_keyboard(), 1)
        keyboard.press(0x04)
        taken = []
        for _ in range(4):
            self.sim.delay(1)
            self.lib.xo_usb_poll_keyboard()
            usage, modifiers = ctypes.c_uint32(), ctypes.c_uint32()
            while self.lib.xo_usb_key_take(ctypes.byref(usage), ctypes.byref(modifiers)):
                taken.append(usage.value)
        self.assertEqual(taken, [0x04])
        self.assertEqual(self.file(), self.big)

    def test_refused_when_the_pad_or_the_wifi_shares_the_controller_unless_allowed(self):
        for other, bit in ((wireless_receiver, 1), (wifi_module, 2), (plain_device, 4)):
            self.setUp()
            self.sim.devices[OHCI[1]].plug(3, other())
            self.key(controller=1, port=0)
            self.boot()
            writes = len(self.sim.devices[EHCI[1]].writes)
            self.assertEqual(self.lib.xo_usb_storage_shares(), bit, other.__name__)
            code, report = self.fast()
            self.assertEqual((code, report.controller, report.shares), (SHARED, 1, bit), other.__name__)
            self.assertEqual(len(self.sim.devices[EHCI[1]].writes), writes)      # Nothing was touched.
            self.assertEqual(self.lib.xo_usb_storage_is_fast(), 0)
            self.assertEqual(self.file(), self.big)                 # Still there, at ordinary speed.
            self.tearDown()
        self.setUp()

    def test_the_front_plugs_of_the_console(self):
        """As on the user's console: the key in a front plug, on the
        controller that also carries the Wi-Fi module and the receiver of
        the pads. Allowed, everything is let go of and found again; V1.41.0:
        the module, high speed too, stays beside the key."""
        ordinary = self.sim.devices[OHCI[1]]
        module, receiver = wifi_module(), wireless_receiver()
        module.high_speed = True                        # It is one: two high-speed plugs counted on the console.
        ordinary.plug(2, module)
        ordinary.plug(3, receiver)
        key = self.key(controller=1, port=1)
        self.boot()
        self.assertEqual(self.lib.xo_usb_storage_shares(), 1 | 2)
        opened = (ctypes.c_uint32(), ctypes.c_uint32(), ctypes.c_uint32())
        self.assertEqual(self.lib.xo_usb_wifi_open(*(ctypes.byref(v) for v in opened)), 0)
        code, report = self.fast(shared_allowed=1)
        self.assertEqual((code, report.controller, report.plugs, report.packet), (OK, 1, 5, 512))
        self.assertEqual(report.fast_plugs, 2)                      # The key, and the module.
        self.assertEqual(self.lib.xo_usb_storage_shares(), 0)       # Nothing more to ask once it is done.
        self.lib.xo_console_home()
        self.lib.xo_console_clear_below()
        self.lib.xo_usb_poll()
        text = [line.strip() for line in self.lines()]
        self.assertIn("RECEPTEUR DE MANETTES SANS FIL, ENTREE 81", text)     # Found again, as at start.
        self.assertNotIn("IDENTITE 045E:0765 CLASSE 00", text)                # Not on the ordinary one.
        self.assertNotIn("CLE USB DEBRANCHEE", text)
        self.assertEqual((module.fast, module.address), (True, 2))
        self.assertFalse(self.sim.devices[EHCI[1]].portsc[2] & 0x2000)      # Its plug stays the fast one's.
        self.assertEqual(self.lib.xo_usb_wifi_open(*(ctypes.byref(v) for v in opened)), 0)
        self.assertEqual((opened[0].value, opened[1].value), (1, 2))
        before = len(module.sent)                                   # V1.7.0: and a message reaches it.
        self.assertEqual(self.lib.xo_usb_wifi_send(bytes(16), 16, 100), 0)
        self.assertEqual(len(module.sent), before + 1)
        self.assertEqual(self.file(), self.big)
        self.assertTrue(key.fast)
        for _ in range(5):
            self.lib.xo_usb_poll()
        self.assertEqual(self.file(b"NOTE.TXT"), b"bonjour")
        self.assertTrue(module.fast)

    def test_a_module_that_does_not_play_along_at_high_speed_goes_back(self):
        """V1.41.0: its high-speed description without a data pipe: the
        module goes back to the ordinary controller, as before V1.41.0. Its
        plug was in service when it was asked back: it changed hands all
        the same (it did not on the console with M43B, and the module was
        lost until restart)."""
        ordinary = self.sim.devices[OHCI[1]]
        module, receiver = wifi_module(), wireless_receiver()
        module.high_speed = True
        module.config_fast = bytes.fromhex("0902200001010480FA" "0904000002FFFFFF05"
                                           "07050102000200" "07058102000200")
        ordinary.plug(2, module)
        ordinary.plug(3, receiver)
        key = self.key(controller=1, port=1)
        self.boot()
        code, report = self.fast(shared_allowed=1)
        self.assertEqual((code, report.fast_plugs), (OK, 2))
        self.lib.xo_console_home()
        self.lib.xo_console_clear_below()
        self.lib.xo_usb_poll()
        text = [line.strip() for line in self.lines()]
        self.assertIn("IDENTITE 045E:0765 CLASSE 00", text)
        self.assertFalse(module.fast)                               # Back at ordinary speed.
        self.assertTrue(self.sim.devices[EHCI[1]].portsc[2] & 0x2000)
        self.assertFalse(self.sim.devices[EHCI[1]].portsc[2] & 4)
        opened = (ctypes.c_uint32(), ctypes.c_uint32(), ctypes.c_uint32())
        self.assertEqual(self.lib.xo_usb_wifi_open(*(ctypes.byref(v) for v in opened)), 0)   # And it opens again.
        before = len(module.sent)
        self.assertEqual(self.lib.xo_usb_wifi_send(bytes(16), 16, 100), 0)
        self.assertEqual(len(module.sent), before + 1)
        self.assertEqual(self.file(), self.big)
        self.assertTrue(key.fast)

    def test_the_wifi_opened_after_the_key_went_fast_at_the_front(self):
        """V1.6.0 on the console: the key taken fast at power-on beside the
        module, the Wi-Fi opened only afterwards. Its pipes were appended to
        the key's EDs, which had left that controller: the bulk list stayed
        off and every message timed out ("MODULE WIFI : ECHEC ENVOI 00000001")."""
        ordinary = self.sim.devices[OHCI[1]]
        module, receiver = wifi_module(), wireless_receiver()
        module.high_speed = True
        ordinary.plug(2, module)
        ordinary.plug(3, receiver)
        key = self.key(controller=1, port=1)
        self.boot()
        self.assertEqual(self.fast(shared_allowed=1)[0], OK)
        self.lib.xo_usb_poll()
        opened = (ctypes.c_uint32(), ctypes.c_uint32(), ctypes.c_uint32())
        self.assertEqual(self.lib.xo_usb_wifi_open(*(ctypes.byref(v) for v in opened)), 0)
        # V1.41.0: the module, high speed too, stays beside the key on the fast controller (named 2).
        self.assertEqual((opened[0].value, opened[1].value, module.fast, module.address), (1, 2, True, 2))
        self.assertFalse(ordinary.control & 0x20)                   # Nothing left for the ordinary one.
        for size in (16, 64, 200, 512):
            message = bytes(i * 7 & 255 for i in range(size))
            before = len(module.sent)
            self.assertEqual(self.lib.xo_usb_wifi_send(message, size, 100), 0)
            self.assertEqual(b"".join(data for _, data in module.sent[before:]), message)
            self.assertEqual(module.received[-1], message)          # One message, whole.
        self.assertEqual(self.file(), self.big)                     # The key goes on at high speed.
        self.assertTrue(key.fast)
        self.assertEqual(self.file(b"NOTE.TXT"), b"bonjour")

    def test_a_failed_switch_on_the_shared_controller_gives_everything_back(self):
        ordinary = self.sim.devices[OHCI[1]]
        ordinary.plug(2, wifi_module())
        ordinary.plug(3, wireless_receiver())
        key = self.key(controller=1, port=1, high_speed=False)
        self.boot()
        self.assertEqual(self.fast(shared_allowed=1)[0], NO_DEVICE)
        self.assertEqual(self.sim.devices[EHCI[1]].configured, 0)
        self.lib.xo_console_home()
        self.lib.xo_console_clear_below()
        self.lib.xo_usb_poll()
        text = [line.strip() for line in self.lines()]
        self.assertIn("RECEPTEUR DE MANETTES SANS FIL, ENTREE 81", text)
        self.assertTrue(any(line.startswith("CLE USB") for line in text))
        self.assertEqual(self.file(), self.big)
        self.assertFalse(key.fast)

    def test_unplugging_the_key_no_longer_cuts_the_wifi_pipe(self):
        """Until M43 the Wi-Fi pipe was closed whenever the key left or
        came back on the same controller (seen on the console: the journal
        stopped when the key was moved)."""
        ordinary = self.sim.devices[OHCI[1]]
        module = wifi_module()
        ordinary.plug(2, module)
        key = self.key(controller=1, port=1)
        self.boot()
        opened = (ctypes.c_uint32(), ctypes.c_uint32(), ctypes.c_uint32())
        self.assertEqual(self.lib.xo_usb_wifi_open(*(ctypes.byref(v) for v in opened)), 0)
        configured = [r for r in module.requests if r[:2] == (0x00, 9)]
        self.assertEqual(len(configured), 1)

        def still_open():
            # Opening again does nothing when the pipe never closed: no new request to the module.
            self.assertEqual(self.lib.xo_usb_wifi_open(*(ctypes.byref(v) for v in opened)), 0)
            self.assertEqual(len([r for r in module.requests if r[:2] == (0x00, 9)]), 1)
            # And a message still reaches the module.
            before = len(module.sent)
            self.assertEqual(self.lib.xo_usb_wifi_send(bytes(16), 16, 100), 0)
            self.assertEqual(len(module.sent), before + 1)

        still_open()
        ordinary.unplug(1)
        self.lib.xo_usb_poll()
        self.assertIsNone(self.file())
        still_open()                                                # The key gone: the pipe goes on.
        ordinary.plug(1, key)
        self.lib.xo_usb_poll()
        self.assertEqual(self.file(), self.big)
        still_open()                                                # The key back: still the same pipe.
        self.assertEqual(self.file(b"NOTE.TXT"), b"bonjour")

    def test_no_key_no_switch(self):
        self.boot()
        self.assertEqual(self.fast()[0], NO_KEY)
        self.assertEqual(self.lib.xo_usb_storage_fast(None, 1), NO_KEY)
        self.assertEqual(self.lib.xo_usb_storage_shares(), 0)
        self.assertEqual(self.sim.devices[EHCI[0]].writes[-1][0], 0x20)          # Only the reset of the start.

    # ---- falling back
    def back_to_ordinary(self, key):
        """After a failed switch: the key is found again by the next poll."""
        self.assertEqual((self.lib.xo_usb_storage_is_fast(), self.lib.xo_ehci_on()), (0, 0))
        self.assertEqual(self.sim.devices[EHCI[0]].configured, 0)   # Every plug went back.
        self.lib.xo_usb_poll()
        self.assertEqual(self.file(), self.big)
        self.assertFalse(key.fast)

    def test_a_key_that_is_not_high_speed_stays_as_it_was(self):
        key = self.key(high_speed=False)
        self.boot()
        code, report = self.fast()
        self.assertEqual((code, report.fast_plugs), (NO_DEVICE, 0))
        self.back_to_ordinary(key)

    def test_a_controller_that_does_not_start(self):
        key = self.key()
        self.boot()
        self.sim.devices[EHCI[0]].dead = True
        code, report = self.fast()
        self.assertEqual((code, report.stage_code), (START, 0x12))  # XO_EHCI_NO_START
        self.sim.devices[EHCI[0]].dead = False
        self.back_to_ordinary(key)

    def test_a_controller_that_is_not_where_it_should_be(self):
        key = self.key()
        self.boot()
        fast = self.sim.devices[EHCI[0]]
        writes, opcodes = len(fast.writes), len(key.opcodes)
        for caps, stage in ((0xffffffff, 0x10), (0x01000004, 0x10), (0x00950020, 0x10)):
            fast.caps = caps
            code, report = self.fast()
            self.assertEqual((code, report.stage_code), (START, stage), hex(caps))
        fast.caps = 0x01000020
        fast.sts = 0                                                # There, but running: not as the kernel left it.
        code, report = self.fast()
        self.assertEqual((code, report.stage_code), (START, 0x11))
        fast.sts = 0x1000
        # Nothing was written, and the key was never let go of.
        self.assertEqual((len(fast.writes), len(key.opcodes)), (writes, opcodes))
        self.assertEqual(self.file(), self.big)
        self.assertEqual(self.fast()[0], OK)

    def test_a_plug_that_never_comes_out_of_reset_enabled(self):
        key = self.key()
        self.boot()
        self.sim.devices[EHCI[0]].never_enables = True
        self.assertEqual(self.fast()[0], NO_DEVICE)
        self.assertLess(self.sim.time, 5000)                        # Four tries, not for ever.
        self.back_to_ordinary(key)

    def test_a_key_that_refuses_its_configuration(self):
        key = self.key()
        self.boot()
        key.stall_config = True
        code, report = self.fast()
        self.assertEqual((code, report.stage_code), (REFUSED, 0x104))
        key.stall_config = False
        self.back_to_ordinary(key)

    def test_a_key_that_stops_answering_scsi(self):
        key = self.key()
        self.boot()
        key.silent = True
        code, report = self.fast()
        self.assertEqual(code, REFUSED)
        self.assertLess(self.sim.time, 60000)
        key.silent = False
        self.back_to_ordinary(key)

    def test_a_high_speed_device_that_is_not_a_key_goes_back(self):
        other = plain_device()
        other.high_speed = True
        self.sim.devices[OHCI[0]].plug(3, other)
        key = self.key(high_speed=False)
        self.boot()
        ordinary = self.sim.devices[OHCI[0]]
        # A device nobody knows shares the controller: not even tried.
        self.assertEqual(self.fast()[0], SHARED)
        ordinary.unplug(3)
        self.lib.xo_usb_poll()
        # Alone, a key that is not high speed and nothing else: nothing found.
        self.assertEqual(self.fast()[0], NO_DEVICE)
        self.back_to_ordinary(key)

    def test_damaged_descriptions_at_high_speed_never_reach_outside(self):
        rng = random.Random(8)
        for _ in range(40):
            self.setUp()
            key = self.key()
            self.boot()
            bad = bytearray(key.config_fast)
            for _ in range(rng.randrange(1, 6)):
                bad[rng.randrange(len(bad))] = rng.randrange(256)
            key.config_fast = bytes(bad)
            code, _ = self.fast()
            self.assertIn(code, (OK, NOT_A_KEY, REFUSED, NO_DEVICE))
            if code == OK:
                self.assertEqual(self.file(), self.big)
            key.allowed = ()
            self.tearDown()
        self.setUp()

    # ---- once at high speed
    def test_a_refused_read_is_asked_again_once(self):
        key = self.key()
        self.boot()
        self.assertEqual(self.fast()[0], OK)
        block = ctypes.create_string_buffer(16 * 512)
        key.bad_reads = 1
        self.assertEqual(self.lib.xo_usb_storage_read_many(40, 16, block), 0)
        self.assertEqual(block.raw, b"".join(key.image.read(40 + i) for i in range(16)))
        self.assertIn((0x02, 1, 0x81, 0), key.requests)             # The stall was cleared on the right endpoint.
        key.bad_reads = 2
        self.assertNotEqual(self.lib.xo_usb_storage_read_many(40, 16, block), 0)
        self.assertEqual(self.lib.xo_usb_storage_read_many(40, 16, block), 0)
        self.assertEqual(self.file(), self.big)

    def test_one_sector_and_runs_at_the_edges(self):
        key = self.key()
        self.boot()
        self.assertEqual(self.fast()[0], OK)
        one = ctypes.create_string_buffer(512 + 4)
        last = key.image.blocks - 1
        self.assertEqual(self.lib.xo_usb_storage_read(last, one), 0)
        self.assertEqual(one.raw, key.image.read(last) + bytes(4))
        self.assertEqual(self.lib.xo_usb_storage_read(last + 1, one), 1)
        many = ctypes.create_string_buffer(16 * 512)
        self.assertEqual(self.lib.xo_usb_storage_read_many(last - 15, 16, many), 0)
        self.assertEqual(many.raw, b"".join(key.image.read(last - 15 + i) for i in range(16)))
        self.assertEqual(self.lib.xo_usb_storage_read_many(last - 14, 16, many), 1)

    def test_a_save_is_written_at_high_speed_too(self):
        key = self.key(tree={"GROS.BIN": self.big, "NOTE.TXT": b"bonjour", "JEU.SAV": bytes(512)})
        key.allowed = (0x2a, 0x35)
        self.boot()
        self.assertEqual(self.fast()[0], OK)
        fs = self.lib.xo_disk_volume(None)
        entry = FatEntry()
        self.assertEqual(self.lib.xo_app_find(fs, 0, b"JEU.SAV", ctypes.byref(entry)), 0)
        sector = key.image.cluster_lba(entry.cluster)
        before = dict(key.image.sectors) if isinstance(key.image.sectors, dict) else list(key.image.sectors)
        payload = bytes(range(256)) * 2
        self.assertEqual(self.lib.xo_usb_storage_write(sector, payload), 0)
        self.assertEqual(key.written, [(sector, payload)])
        after = dict(key.image.sectors) if isinstance(key.image.sectors, dict) else list(key.image.sectors)
        changed = [i for i in (range(len(after)) if isinstance(after, list) else after) if after[i] != before[i]]
        self.assertEqual(changed, [sector])                         # One sector, and no other.
        check = ctypes.create_string_buffer(512)
        self.assertEqual(self.lib.xo_usb_storage_read(sector, check), 0)
        self.assertEqual(check.raw, payload)

    def test_unplugged_at_high_speed_then_plugged_again(self):
        key = self.key()
        self.boot()
        self.assertEqual(self.fast()[0], OK)
        self.sim.devices[OHCI[0]].unplug(1)
        self.lib.xo_console_home()
        self.lib.xo_console_clear_below()
        self.lib.xo_usb_poll()
        self.assertIn("CLE USB DEBRANCHEE", self.lines())
        self.assertEqual((self.lib.xo_usb_storage_is_fast(), self.lib.xo_ehci_on()), (0, 0))
        self.assertIsNone(self.file())
        block = ctypes.create_string_buffer(512)
        self.assertEqual(self.lib.xo_usb_storage_read(0, block), 1)
        # Plugged again: found by the ordinary controller, as before the switch.
        self.sim.devices[OHCI[0]].plug(1, key)
        self.lib.xo_usb_poll()
        self.assertEqual(self.file(), self.big)
        self.assertFalse(key.fast)
        self.assertEqual(self.fast()[0], OK)                        # And the switch can be made again.
        self.assertEqual(self.file(), self.big)

    def test_a_key_that_dies_at_high_speed_gives_errors_not_a_hang(self):
        key = self.key()
        self.boot()
        self.assertEqual(self.fast()[0], OK)
        key.silent = True
        block = ctypes.create_string_buffer(16 * 512)
        start = self.sim.time
        self.assertNotEqual(self.lib.xo_usb_storage_read_many(0, 16, block), 0)
        self.assertLess(self.sim.time - start, 30000)
        key.silent = False

    def test_transfers_name_whole_pages_and_stay_in_the_pool(self):
        self.key()
        self.boot()
        self.assertEqual(self.fast()[0], OK)
        self.assertEqual(self.file(), self.big)
        fast = self.sim.devices[EHCI[0]]
        reads = [t for t in fast.transfers if t[1] == 1 and t[2] == 1 and t[3] == 8192]
        self.assertGreaterEqual(len(reads), 70000 // 8192)          # Runs of sixteen sectors, in one transfer each.
        self.assertTrue(all(done == asked for *_, asked, done in reads))


if __name__ == "__main__":
    unittest.main()

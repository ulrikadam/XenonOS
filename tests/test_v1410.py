"""V1.41.0 (the user's "Oui, prépare-le", 9 December 2026): the Wi-Fi module at high speed.

When the key goes fast, the module (a high-speed device too: seen on the console with M43B) stays beside it on
the fast controller instead of going back to the ordinary one: 512-byte packets, its data read by a queue that
stays (kernel/ehci.c), its messages and frames sent and read whole, handed to the readers 64 bytes at a time as
before. Here the whole way at high speed, against the simulated module (tests/usb_sim.py) and the access point
of tests/wpa_ap.py: the firmware started, the networks heard, the key exchange, an address, pings and frames of
every size, the key read beside it, the key unplugged and plugged again, a join again; and the ordinary way for
a module that is not high speed. Nothing of it was observed on a console."""
import ctypes
import os
import random
import struct
import unittest
import test_wificonnect as wc
from fat_image import FatImage
from native_video import FatEntry
from usb_sim import EHCI, OHCI, UsbKey, WifiModule, wireless_receiver

OK = 0
BIG = bytes(random.Random(14).randrange(256) for _ in range(70000))


class Fast(ctypes.Structure):
    _fields_ = [("controller", ctypes.c_uint32), ("stage_code", ctypes.c_uint32), ("plugs", ctypes.c_uint32),
                ("fast_plugs", ctypes.c_uint32), ("packet", ctypes.c_uint32), ("shares", ctypes.c_uint32)]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class FastWifiTests(unittest.TestCase):
    setUpClass = classmethod(lambda cls: setattr(cls, "lib", wc.base.load_renderer()))
    setUp = wc.ConnectTests.setUp
    log = wc.ConnectTests.log
    lines = wc.ConnectTests.lines
    wrap = wc.ConnectTests.wrap
    listed = wc.ConnectTests.listed
    connect = wc.ConnectTests.connect
    online = wc.ConnectTests.online
    serve = wc.ConnectTests.serve
    ping = wc.ConnectTests.ping
    LAN = wc.ConnectTests.LAN
    module_fast = True

    def tearDown(self):
        wc.ConnectTests.tearDown(self)
        self.lib.xo_ehci_stop()                         # The next test starts from ordinary speed.
        for base in OHCI + EHCI:
            self.assertEqual(self.sim.devices[base].bad_dma, [], hex(base))

    def start(self, networks=wc.HOME, mode="rom"):
        """As on the user's console: the key in a front plug, the module and the receiver on the same
        controller; the key goes fast, the module with it."""
        self.key = UsbKey(FatImage({"A.TXT": b"x" * 600, "GROS.BIN": BIG}, sectors_per_cluster=8))
        self.key.high_speed = True
        self.hub.plug(0, self.key)
        self.module = WifiModule(mode)
        self.module.networks = [dict(n) for n in networks]
        self.module.high_speed = self.module_fast
        self.hub.plug(2, self.module)
        self.hub.plug(3, wireless_receiver())
        self.assertEqual(self.lib.xo_usb_start(), 2)
        self.lib.xo_usb_poll()
        self.lib.xo_console_home()
        self.lib.xo_console_clear_below()
        report = Fast()
        self.assertEqual(self.lib.xo_usb_storage_fast(ctypes.byref(report), 1), OK)
        self.switch_text = [line.strip() for line in self.lines()]
        self.lib.xo_usb_poll()
        return self.module

    def fast(self):
        return self.sim.devices[EHCI[1]]

    def file(self, name=b"GROS.BIN"):
        fs = self.lib.xo_disk_volume(None)
        if not fs: return None
        entry = FatEntry()
        if self.lib.xo_app_find(fs, 0, name, ctypes.byref(entry)): return None
        out = ctypes.create_string_buffer(entry.size + 1)
        done = ctypes.c_uint32()
        if self.lib.xo_fat_read(fs, entry.cluster, entry.size, 0, out, entry.size, ctypes.byref(done)): return None
        return out.raw[:done.value]

    def echo(self, module, index, size):
        """A ping of `size` bytes of payload, as test_wificonnect's."""
        body = struct.pack(">BBHHH", 8, 0, 0, 9, index) + bytes([index & 255]) * size
        body = body[:2] + struct.pack(">H", module.checksum(body)) + body[4:]
        return module.delivered(module.HOST_MAC, module.ipv4(1, module.HOST_IP, self.LAN["address"], body), 0x0800)

    # ---- the whole way at high speed
    def test_online_at_high_speed(self):
        module = self.online()
        self.assertIn("MODULE WIFI : HAUTE VITESSE, PAQUETS DE 512 OCTETS", self.switch_text)
        self.assertEqual((module.fast, module.address, self.key.fast), (True, 2, True))
        self.assertTrue(self.hub.away[2])                           # The ordinary controller never saw it again.
        to_module = [t for t in self.fast().transfers if t[0] == 2]
        self.assertTrue(any(number == 2 and pid == 1 and done for _, number, pid, _, done in to_module))   # Frames.
        self.assertTrue(any(number == 1 and pid == 0 for _, number, pid, _, _ in to_module))              # Commands.
        self.assertTrue(all(asked <= 4096 for *_, asked, _ in to_module))      # V1.41.1: 4 KiB, as Linux.
        self.assertEqual(self.lib.xo_wifi_online(), 1)
        for index in range(3):
            self.ping(module, index)
        self.serve(20)
        self.assertEqual([r[42:] for r in module.ping_replies], [bytes([i]) * 24 for i in range(3)])

    def test_frames_of_every_size_in_their_order(self):
        module = self.online()
        self.serve(10)
        overhead = len(self.echo(module, 0, 0))
        sizes = [24, 512 - overhead, 1024 - overhead, 1536 - overhead, 1400, 64 * 7 - overhead, 1]
        for index, size in enumerate(sizes):
            module.data_pending.append(self.echo(module, index, size))
        self.assertEqual([len(f) % 512 for f in module.data_pending[1:4]], [0, 0, 0])   # Whole packets, three.
        self.serve(60)
        self.assertEqual([r[42:] for r in module.ping_replies], [bytes([i]) * s for i, s in enumerate(sizes)])
        self.assertEqual(self.lib.xo_wifi_online(), 1)

    def test_six_frames_held_while_the_kernel_is_away(self):
        module = self.online()
        self.serve(10)
        for index in range(12):
            self.ping(module, index)
        self.sim.delay(20)                                          # No turn of the kernel: the queue stays.
        self.assertEqual(12 - len(module.data_pending), 6)          # V1.41.1: six reads armed, as Linux.
        self.serve(60)
        self.assertEqual([r[42:] for r in module.ping_replies], [bytes([i]) * 24 for i in range(12)])

    def test_the_key_read_beside_it(self):
        module = self.online()
        for index in range(8):
            self.ping(module, index)
        self.assertEqual(self.file(), BIG)                          # At high speed, the queue running beside.
        self.assertTrue(self.key.fast)
        self.serve(60)
        self.assertEqual([r[42:] for r in module.ping_replies], [bytes([i]) * 24 for i in range(8)])
        self.assertEqual(self.file(b"A.TXT"), b"x" * 600)

    def test_the_key_unplugged_and_plugged_again_the_wifi_stays(self):
        module = self.online()
        self.hub.unplug(0)
        self.lib.xo_usb_poll()
        self.assertIsNone(self.file())
        self.assertTrue(self.fast().running())                      # Still running, for the module.
        self.ping(module, 1)
        self.serve(20)
        self.assertEqual(len(module.ping_replies), 1)
        self.hub.plug(0, self.key)                                  # Back: at ordinary speed, its plug given back.
        for _ in range(3):
            self.lib.xo_usb_poll()
        self.assertEqual(self.file(), BIG)
        self.assertFalse(self.key.fast)
        self.ping(module, 2)
        self.serve(20)
        self.assertEqual([r[42:] for r in module.ping_replies], [bytes([1]) * 24, bytes([2]) * 24])
        self.assertEqual((self.lib.xo_wifi_online(), module.fast), (1, True))

    def test_a_join_again_at_high_speed(self):
        module = self.online()
        self.ping(module, 1)
        self.serve(15)
        out = self.connect()                                        # The join reads its frames packet by packet.
        self.assertEqual((out.outcome, self.lib.xo_wifi_online()), (OK, 1))
        for index in range(2, 7):
            self.ping(module, index)
        self.serve(60)
        self.assertEqual([r[42:] for r in module.ping_replies[1:]], [bytes([i]) * 24 for i in range(2, 7)])

    def test_many_networks_answers_of_whole_packets(self):
        """Answers longer than one read (1 KiB) and of whole packets, with the empty packet that ends them."""
        many = [wc.base.ap(index, b"Reseau %02d" % index, 6, 40 + index) for index in range(1, 21)]  # One channel.
        module = self.start(many)
        module.zero_packet = True
        out = wc.base.ScanTests.scan(self)
        self.assertEqual((out.outcome, out.count), (0, len(many)))
        names = sorted(bytes(n.name[:n.name_bytes]) for n in out.network[:out.count])
        self.assertEqual(names, sorted(n["name"] for n in many))
        answers = [done for a, number, pid, _, done in self.fast().transfers if a == 2 and number == 1 and pid == 1]
        self.assertEqual(1024 in answers, self.module_fast)        # At high speed, an answer read in two (1 KiB).


    def test_a_module_deaf_at_high_speed_goes_back_to_the_ordinary_way(self):
        module = self.start()
        module.deaf_fast = True
        module.passphrase, module.wrap = wc.PHRASE, self.wrap
        self.lib.xo_console_home()
        self.lib.xo_console_clear_below()
        out = wc.base.ScanTests.scan(self)                          # Heard all the same.
        self.assertEqual((out.outcome, out.count), (0, 3))
        text = [line.strip() for line in self.lines()]
        self.assertIn("MODULE WIFI : RIEN A HAUTE VITESSE, RETOUR A 12 MBIT/S", text)
        self.assertEqual(self.lib.xo_wifi_scan_page(), 0)
        self.assertFalse(module.fast)
        self.assertEqual(self.lib.xo_usb_wifi_is_fast(), 0)
        self.assertTrue(self.key.fast)                              # The key stays fast.
        out = self.connect()
        self.assertEqual(out.outcome, OK)
        self.assertEqual(self.file(), BIG)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class OrdinaryModuleTests(FastWifiTests):
    """A module that is not high speed: the ordinary controller's, as before V1.41.0."""
    module_fast = False

    def test_online_at_high_speed(self):
        module = self.online()
        self.assertNotIn("MODULE WIFI : HAUTE VITESSE, PAQUETS DE 512 OCTETS", self.switch_text)
        self.assertEqual((module.fast, self.key.fast), (False, True))
        self.assertFalse(any(t[0] == 2 for t in self.fast().transfers))
        for index in range(3):
            self.ping(module, index)
        self.serve(20)
        self.assertEqual([r[42:] for r in module.ping_replies], [bytes([i]) * 24 for i in range(3)])

    def test_six_frames_held_while_the_kernel_is_away(self):
        pass                                                        # The ordinary way's batch: tests/test_v1401.py.

    def test_the_key_unplugged_and_plugged_again_the_wifi_stays(self):
        pass                                                        # tests/test_ehci.py, the ordinary way.

    def test_a_module_deaf_at_high_speed_goes_back_to_the_ordinary_way(self):
        pass


if __name__ == "__main__":
    unittest.main()

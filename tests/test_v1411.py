"""V1.41.1, as V1.41.2 left it (9 December 2026): the module at high speed, a module that falls silent seen.

V1.41.1 read the module the way Linux's mwifiex does on both of its IN endpoints (six reads of 4 KiB on the data
one, reads always armed on the commands and events one) and asked a silent module its status on its control pipe:
on the console the whole fast controller stopped 25 s after the start. V1.41.2 keeps the six reads of 4 KiB and
the watch, reads the answers and the events when asked for (V1.41.0's way, which had run), and asks a silent
module what it always answers: its characteristics. Here: the event that says the link is lost still seen, a
frame too big dropped without losing the link, a module that hangs (as the console's did) found within seconds,
an alive module that is only quiet left alone, and never a status request; at high speed and at ordinary speed."""
import ctypes
import os
import struct
import unittest
import test_v1410 as fast
import test_wificonnect as wc
from usb_sim import EHCI

OK = 0
EVENT = 0xbeefface


class Stats(ctypes.Structure):
    _fields_ = [(name, ctypes.c_uint32) for name in ("fast", "frames", "too_big", "restarts", "recovered",
                                                     "kept", "full")]         # V1.43.0: the last two.


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class HighSpeedTests(fast.FastWifiTests):
    """At high speed beside the fast key (test_v1410's start), the tests of this file only."""
    for _name in [n for n in dir(fast.FastWifiTests) if n.startswith("test_")]:
        locals()[_name] = None
    del _name

    def stats(self):
        s = Stats()
        self.lib.xo_usb_wifi_take_stats(ctypes.byref(s))
        return s

    def turns(self, count, at, journal=False):
        """`count` turns of 50 ms: the lease's clock, a frame sent (a connection's, to a machine that never
        answers; or a journal line), the link served."""
        module = self.module
        datagram = struct.pack(">HHHH", 40000, 9, 8 + 16, 0) + bytes(16)
        frame = bytes.fromhex("0e0102030499") + module.MAC + b"\x08\x00" \
            + module.ipv4(17, self.LAN["address"], bytes([192, 168, 1, 99]), datagram)
        for _ in range(count):
            at += 50
            self.lib.xo_wifi_lease(at)
            if journal:
                self.lib.xo_netlog_line(b"VIVANT")
                self.lib.xo_wifi_log()
            else:
                self.lib.xo_wifi_send(frame, len(frame))            # Refused once the link is called lost.
            self.lib.xo_wifi_service(ctypes.byref(wc.NetCommand()))
            self.sim.delay(50)
        return at

    def test_the_link_lost_event_still_seen(self):
        module = self.online()
        self.serve(10)
        losses = self.lib.xo_wifi_losses()
        module.pending.append(struct.pack("<II", EVENT, 3) + bytes(8))     # Link lost.
        self.serve(20)
        self.lib.xo_wifi_watch()
        self.assertEqual((self.lib.xo_wifi_online(), self.lib.xo_wifi_losses()), (0, losses + 1))
        self.assertIn("WIFI : LIAISON PERDUE (LA BOX A COUPE)", self.log())

    def test_a_frame_too_big_does_not_cut_the_link(self):
        module = self.online()
        self.serve(10)
        module.data_pending.append(self.echo(module, 1, 2600))     # 2 690 bytes: more than a frame may be.
        self.ping(module, 2)
        self.serve(40)
        self.assertEqual(self.lib.xo_wifi_online(), 1)
        self.assertEqual([r[42:] for r in module.ping_replies], [bytes([2]) * 24])
        if self.module_fast:
            self.assertEqual(self.stats().too_big, 1)

    def test_a_module_that_hangs_is_found_at_once(self):
        module = self.online()
        at = self.turns(20, 100000)
        self.assertEqual(self.lib.xo_wifi_online(), 1)
        losses = self.lib.xo_wifi_losses()
        self.log()
        module.hung = True                                         # As on the console at 21:07.
        at = self.turns(160, at)                                   # Eight seconds.
        self.assertEqual((self.lib.xo_wifi_online(), self.lib.xo_wifi_losses()), (0, losses + 1))
        said = self.log()
        self.assertIn("WIFI : LIAISON PERDUE (LE MODULE NE REPOND PLUS)", said)
        self.assertFalse(any(r[:2] == (0x80, 0) for r in module.requests))     # V1.41.2: never its status.
        text = " ".join(self.lines())
        self.assertEqual("USB RAPIDE : ETAT" in text, self.module_fast)        # The controller's state, told.

    def test_a_quiet_module_that_answers_is_left_alone(self):
        module = self.online()
        before = len(module.received)
        at = self.turns(240, 200000)                               # Twelve seconds of sends, nothing back.
        self.assertEqual(self.lib.xo_wifi_online(), 1)
        self.assertNotIn("WIFI : LIAISON PERDUE (LE MODULE NE REPOND PLUS)", self.log())
        asked = [m for m in module.received[before:] if m[4:6] == b"\x03\x00"]
        self.assertTrue(1 <= len(asked) <= 3, len(asked))          # Its characteristics, every five seconds at most.
        self.assertFalse(any(r[:2] == (0x80, 0) for r in module.requests))
        del at

    def test_the_journal_alone_never_asks(self):
        """At rest only the journal's lines leave: the module is asked nothing (V1.41.1 asked, at rest)."""
        module = self.online()
        before = len(module.received)
        self.turns(240, 300000, journal=True)                      # Twelve seconds, nothing back.
        self.assertEqual(self.lib.xo_wifi_online(), 1)
        self.assertEqual([m for m in module.received[before:] if m[4:6] == b"\x03\x00"], [])


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class OrdinarySpeedTests(HighSpeedTests):
    """The same watch at ordinary speed."""
    module_fast = False


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class SourceTests(unittest.TestCase):
    def test_as_linux_reads_its_data(self):
        from pathlib import Path
        root = Path(fast.wc.base.__file__).resolve().parents[1]
        usb = (root / "kernel/usb.c").read_text(encoding="utf-8")
        self.assertIn("enum { WIFI_STAGE_BYTES = 1024, WIFI_FAST_FRAME = 4096 };", usb)
        self.assertIn("enum { AT_WIFI_FAST = AT_WIFI_RING + (WIFI_RX_SLOTS - 2) * 2048, WIFI_FAST_SLOTS = 7 };", usb)
        self.assertNotIn("xo_usb_wifi_alive", usb)
        main = (root / "kernel/main.c").read_text(encoding="utf-8")
        beat = main[main.index("static void wifi_fast_beat(void) {"):]
        beat = beat[:beat.index("\n}\n")]
        texts = beat.split('"')[1::2]
        self.assertLessEqual(sum(len(t) for t in texts) + 10 * 2, 99)         # Its widest line.


if __name__ == "__main__":
    unittest.main()

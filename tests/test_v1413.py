"""V1.41.3 (9 December 2026, after V1.41.2 on the console: 26 s on the menu and 1 min 30 of a film at high speed,
then "WIFI : LIAISON PERDUE (VOIE DE DONNEES)", the fast controller still running and the module's plug still in
service; nothing said which transfer had failed, nor how).

A hard error on one of the module's pipes at high speed is written first (its code, its pipe, the controller's and
the queue's state taken before anything is closed), then the pipes are taken up again in place and the link goes
on; three times in a row at most. Here, against the simulated module: a read of its data refused (STALL), then a
frame sent refused: the link stays, the pings before and after are answered, it is counted and written; a module
that refuses again and again: the link lost after the third time, with its code; and the journal's lines twice on
the cable when nobody commands."""
import ctypes
import os
import unittest
from pathlib import Path
import test_v1410 as fast
import test_v1411 as watch

ROOT = Path(__file__).resolve().parents[1]
STALL = 0x104


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class RecoverTests(fast.FastWifiTests):
    for _name in [n for n in dir(fast.FastWifiTests) if n.startswith("test_")]:
        locals()[_name] = None
    del _name

    def stats(self):
        s = watch.Stats()
        self.lib.xo_usb_wifi_take_stats(ctypes.byref(s))
        return s

    def written(self):
        return [line.strip() for line in self.lines()]

    def test_a_read_refused_the_link_goes_on(self):
        module = self.online()
        for index in range(3):
            self.ping(module, index)
        self.serve(20)
        self.stats()
        self.lib.xo_console_home()
        self.lib.xo_console_clear_below()
        configured = len([r for r in module.requests if r[:2] == (0x00, 9)])
        module.stall_data = 1                                       # Its next read: refused.
        for index in range(3, 9):
            self.ping(module, index)
        self.serve(60)
        self.assertEqual(self.lib.xo_wifi_online(), 1)              # The link never called lost.
        self.assertEqual([r[42:] for r in module.ping_replies], [bytes([i]) * 24 for i in range(9)])
        s = self.stats()
        self.assertEqual((s.fast, s.recovered), (1, 1))
        self.assertEqual(len([r for r in module.requests if r[:2] == (0x00, 9)]), configured + 1)   # Selected again.
        text = self.written()
        self.assertIn("USB RAPIDE : ERREUR %08X 00000001 00000001" % STALL, text)   # Its code, the queue, once.
        self.assertIn("MODULE WIFI : VOIES REPRISES", text)
        state = [line for line in text if line.startswith("USB RAPIDE : FILE ")]
        self.assertEqual(len(state), 1)
        self.assertNotEqual(state[0].split()[4:7], ["00000000"] * 3)                # Taken before the queue closed.
        self.assertNotIn("WIFI : LIAISON PERDUE (VOIE DE DONNEES)", self.log())
        self.assertEqual(self.file(), fast.BIG)                     # The key beside it.

    def test_a_frame_refused_the_link_goes_on(self):
        module = self.online()
        self.serve(10)
        self.stats()
        module.stall_out = True                                     # The next thing sent: refused.
        for index in range(2):
            self.ping(module, index)
        self.serve(40)
        self.assertEqual(self.lib.xo_wifi_online(), 1)
        self.assertEqual(self.stats().recovered, 1)
        lost = 2 - len(module.ping_replies)                         # What was in flight went with it: the
        self.assertGreaterEqual(lost, 1)                            # connections send it again, a ping does not.
        for index in range(2, 8):                                   # And the link works on.
            self.ping(module, index)
        self.serve(60)
        self.assertEqual([r[42:] for r in module.ping_replies][-6:], [bytes([i]) * 24 for i in range(2, 8)])
        self.assertTrue(any(line.startswith("USB RAPIDE : ERREUR %08X 00000004" % STALL) for line in self.written()))

    def test_refused_again_and_again_the_link_is_lost_and_said(self):
        module = self.online()
        self.serve(10)
        self.log()
        module.stall_data = 50
        self.serve(60)
        self.assertEqual(self.lib.xo_wifi_online(), 0)
        said = self.log()
        self.assertIn("WIFI : LIAISON PERDUE (VOIE DE DONNEES)", said)
        self.assertIn("WIFI : VOIE DE DONNEES, CODE %08X" % (0x100 | (STALL & 0xff)), said)
        self.assertEqual(self.stats().recovered, 3)                 # Three times, not more.
        self.assertEqual(50 - module.stall_data, 4)

    def test_forgotten_after_two_hundred_frames(self):
        module = self.online()
        self.serve(10)
        for round_ in range(5):                                     # Five refusals, 220 frames between two.
            module.stall_data = 1
            for index in range(220):
                self.ping(module, index)
                if index % 4 == 3:
                    self.serve(8)
            self.serve(40)
            self.assertEqual(self.lib.xo_wifi_online(), 1, round_)
        self.assertEqual(self.stats().recovered, 5)


class FormTests(unittest.TestCase):
    def test_written_before_anything_is_closed(self):
        usb = (ROOT / "kernel/usb.c").read_text(encoding="utf-8")
        fail = usb[usb.index("static u32 wifi_fast_fail(u32 where, u32 code) {"):]
        fail = fail[:fail.index("\n}\n")]
        self.assertLess(fail.index("xo_ehci_state(&wfail.state);"), fail.index("wifi_close();"))
        self.assertLess(fail.index("wifi_close();"), fail.index("wifi_fast_open()"))
        self.assertIn("if (++wfail.strikes > WIFI_STRIKES || wifi_fast_open()) return 0;", fail)
        self.assertEqual(usb.count("wifi_fast_fail("), 5)                      # Its four pipes, and itself.

    def test_the_journal(self):
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        self.assertIn("        if (wired && !length) length = xo_netlog_peek(outgoing, sizeof(outgoing));", main)
        beat = main[main.index("static void wifi_fast_beat(void) {"):]
        beat = beat[:beat.index("\n}\n")]
        texts = beat.split('"')[1::2]
        self.assertLessEqual(sum(len(t) for t in texts) + 10 * 3, 99)
        wifi = (ROOT / "kernel/wifiscan.c").read_text(encoding="utf-8")
        self.assertIn('say_code("WIFI : VOIE DE DONNEES, CODE ", code);', wifi)
        self.assertIn('say_code("WIFI : DERNIER ENVOI, CODE ", code);', wifi)


if __name__ == "__main__":
    unittest.main()

"""V1.41.2 (the user's "règle-moi ce foutu problème de wifi instable et lent", 9 December 2026).

Unstable. On the console V1.41.0 ran three minutes of a film at high speed, then the module's data stopped for
good; V1.41.1 lost the whole fast controller 25 s after the start. V1.41.2: V1.41.0's way again (one queue that
stays for the data, the answers read when asked for), a read armed in two steps (its pointers reach memory while
it is still inactive, then its token alone changes, as Linux's ehci-q.c fills its dummy), a queue the controller
has stopped serving started again by itself with its data toggle, a transfer given up left alone two
milliseconds, and the controller's state told when the link is lost.

Slow. At home (the network drive) a segment not acknowledged is sent again after 250 ms, not a second: on the
console every request lost on the way cost a second of film.

Here: a queue cut by the simulated controller (tests/usb_sim.py, `cut_queue`) and started again without a frame
lost; the order of the two steps, by the form; the wait before a segment is sent again, at home and away; the
journal's lines held when the cable comes up, and the unexpected interrupt's number in one line."""
import ctypes
import os
import unittest
from pathlib import Path
import test_v1210 as socks
import test_v1410 as fast
import test_v1411 as watch

ROOT = Path(__file__).resolve().parents[1]
OK = 0


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class QueueTests(fast.FastWifiTests):
    for _name in [n for n in dir(fast.FastWifiTests) if n.startswith("test_")]:
        locals()[_name] = None
    del _name

    def stats(self):
        s = watch.Stats()
        self.lib.xo_usb_wifi_take_stats(ctypes.byref(s))
        return s

    def test_a_queue_cut_is_started_again(self):
        module = self.online()
        self.serve(10)
        self.stats()
        for index in range(10):
            self.ping(module, index)
        self.fast().cut_queue = 2                                   # After its next frame: "nothing more".
        self.serve(80)
        self.assertEqual([r[42:] for r in module.ping_replies], [bytes([i]) * 24 for i in range(10)])
        s = self.stats()
        self.assertEqual((s.fast, s.restarts), (1, 1))
        self.assertEqual(self.stats().restarts, 0)                  # Counted once.
        self.assertEqual(self.lib.xo_wifi_online(), 1)
        for index in range(10, 22):                                 # And it goes on, cut again.
            self.ping(module, index)
        self.fast().cut_queue = 2
        self.serve(80)
        self.assertEqual(len(module.ping_replies), 22)
        self.assertEqual(self.stats().restarts, 1)
        self.assertEqual(self.file(), fast.BIG)                     # The key beside it, as before.

    def test_untouched_when_nothing_is_wrong(self):
        module = self.online()
        for index in range(30):
            self.ping(module, index)
        self.serve(120)
        self.assertEqual(len(module.ping_replies), 30)
        self.assertEqual(self.stats().restarts, 0)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ResendTests(unittest.TestCase):
    """Our request lost once on the way: when is it sent again?"""

    def resent_after(self, home):
        w = socks.World(self)
        if home:
            w.lib.xo_socks_home(w.n)
        where = bytes([192, 168, 1, 20]) if home else socks.SERVER
        w.listen[(where, 445)] = (b"REPONSE", False)
        lost = {"data": 1}

        def drop(kind, s):
            if kind == "tcp" and s["data"] and lost["data"]:
                lost["data"] -= 1
                return True
            return False
        w.drop = drop
        c = w.open("192.168.1.20" if home else "example.com", 445)
        w.run(200)
        self.assertEqual(w.state(c), socks.OPEN)
        w.send(c, b"DEMANDE")
        start = w.now
        w.run(4000, until=lambda: w.peer().received == b"DEMANDE")
        self.assertEqual(w.peer().received, b"DEMANDE")
        return w.now - start

    def test_a_quarter_of_a_second_at_home(self):
        at_home = self.resent_after(True)
        self.assertTrue(240 <= at_home <= 330, at_home)

    def test_a_second_away(self):
        away = self.resent_after(False)
        self.assertTrue(990 <= away <= 1100, away)


class FormTests(unittest.TestCase):
    def test_a_read_armed_in_two_steps(self):
        ehci = (ROOT / "kernel/ehci.c").read_text(encoding="utf-8")
        arm = ehci[ehci.index("static void stay_arm(u32 slot, u32 next) {"):]
        arm = arm[:arm.index("\n}\n")]
        first = arm.index("xo_dma_sync(t, LINE);")
        active = arm.index("put32_whole(t + 8, TD_IN | (stay.bytes << 16) | TD_ACTIVE);")   # V1.42.1: one store.
        second = arm.index("xo_dma_sync(t, LINE);", first + 1)
        self.assertLess(arm.index("put32(t, stay_td_bus(next));"), first)      # Where it leads, first...
        self.assertLess(arm.index("put32(t + 12, at);"), first)                # ...and where it reads,
        self.assertLess(first, active)                                          # in memory before it is active,
        self.assertLess(active, second)
        self.assertEqual(arm.count("TD_ACTIVE"), 1)
        # A queue head is written before it is linked, and only there.
        self.assertEqual(ehci.count("u8 *qh = e.memory + AT_STAY;"), 3)        # stay_start writes; the others read.
        poll = ehci[ehci.index("u32 xo_ehci_stay_poll("):]
        poll = poll[:poll.index("\n}\n")]
        self.assertNotIn("put32(qh", poll)

    def test_a_transfer_given_up_is_left_alone(self):
        ehci = (ROOT / "kernel/ehci.c").read_text(encoding="utf-8")
        run = ehci[ehci.index("static u32 run("):ehci.index("u32 xo_ehci_control(")]
        self.assertIn("if (outcome != XO_EHCI_OK && outcome != XO_EHCI_GONE) xo_delay_ms(2);", run)
        stop = ehci[ehci.index("static void stay_stop(void) {"):]
        self.assertIn("xo_delay_ms(2);", stop[:stop.index("\n}\n")])

    def test_the_journal(self):
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        self.assertIn("    if (loop.net_up && loop.uptime_ms - loop.net_up_at < 2000u) return;", main)
        stop = main[main.index("static void smcserve_stop(u32 why) {"):]
        stop = stop[:stop.index("\n}\n")]
        self.assertLess(stop.index("n = put_hex(line, n, smcserve.odd, 8);"), stop.index('n = put(line, n, ") APRES ");'))
        usb = (ROOT / "kernel/usb.c").read_text(encoding="utf-8")
        tell = usb[usb.index("static void tell_state(const struct xo_ehci_state *s) {"):]      # V1.41.3: its place.
        tell = tell[:tell.index("\n}\n")]
        for label, words in (("USB RAPIDE : ETAT", 5), ("USB RAPIDE : PRISES", 5), ("USB RAPIDE : FILE", 5),
                             ("USB RAPIDE : LECTURES", 4)):
            self.assertIn('"%s"' % label, tell)
            self.assertLessEqual(len(label) + 9 * words, 64)        # The console's width.
        wifi = (ROOT / "kernel/wifiscan.c").read_text(encoding="utf-8")
        self.assertEqual(wifi.count("xo_usb_wifi_tell();"), 3)


del OK

if __name__ == "__main__":
    unittest.main()

"""V1.43.0 (the user's "Oui, lot 3", 10 December 2026): the Wi-Fi's reception at high speed.

On the console with V1.42.1 the fast controller held, and the film still came by fits: 8 % of the segments out
of order, sends of up to a second, five of the six armed reads full when V1.42.0 had stopped. Three things:

1. While a transfer of the fast controller waits (a frame the module does not take yet), the frames the module
   has for the console are taken and kept (kernel/ehci.c calls kernel/usb.c's wifi_fast_keep): here a module
   that takes nothing while three of its own frames wait to be read. Before, each answer waited a second and
   failed, and the link was called lost after five; now every ping is answered, in order, in milliseconds.
2. Every frame that came is taken in one turn of the main loop (xo_wifi_took).
3. What is refused is counted: frames not whole (xo_wifi_broken), frames cut short or with a wrong checksum
   (xo_net_health), the times every armed read was full, the frames kept while a transfer waited; two lines of
   the journal beside "WIFI 5S".

Whether the module on the console behaves as the one simulated here is NOT known: its refusal to take frames
while it waits to be read is deduced from the journal. Nothing here was observed on a console.
"""
import ctypes
import os
import struct
import unittest
from pathlib import Path

import native_video
import test_v1210 as tcp
import test_v1410 as fast
import test_v1411 as watch
import test_wificonnect as wc

ROOT = Path(__file__).resolve().parents[1]
NL = chr(10)
NO_KEEPING = ("    xo_ehci_waiting(wifi_fast_keep);",                 # As before V1.43.0.
              "    (void)wifi_fast_keep;" + NL + "    xo_ehci_waiting(0);")
FINE, BAD_HEADER, CUT_SHORT, BAD_SUM = range(4)


class Bench(fast.FastWifiTests):
    for _name in [n for n in dir(fast.FastWifiTests) if n.startswith("test_")]:
        locals()[_name] = None
    del _name

    def stats(self):
        s = watch.Stats()
        self.lib.xo_usb_wifi_take_stats(ctypes.byref(s))
        return s

    def counters(self):
        out = (ctypes.c_uint32 * 5)()
        self.lib.xo_wifi_counters(out)
        return list(out)                                # Received, sent, failed, the last failure, logged.

    def turn(self):
        """One turn of the main loop as kernel/main.c's network() does it: every frame that came, eight at
        most. The frames taken."""
        command, taken = wc.NetCommand(), 0
        while taken < 8:
            self.lib.xo_wifi_service(ctypes.byref(command))
            if not self.lib.xo_wifi_took(): break
            taken += 1
        self.sim.delay(1)
        return taken

    def tearDown(self):
        self.lib.xo_usb_wifi_room(None, 0)              # The driver's own twelve again.
        fast.FastWifiTests.tearDown(self)

    def crowded(self, pings=14, full_at=3, turns=40, room=0):
        """A module that takes no frame of ours while `full_at` of its own wait to be read, and `pings` frames
        for us at once: six go into the armed reads, the others wait in the module. `room`: bytes lent for
        the frames kept, as kernel/main.c lends them."""
        module = self.online()
        self.serve(10)
        self.stats()
        if room:
            self.room = ctypes.create_string_buffer(room)
            self.assertEqual(self.lib.xo_usb_wifi_room(self.room, room), 1)
        module.full_at = full_at
        for index in range(pings):
            self.ping(module, index)
        before = self.sim.time
        for _ in range(turns):
            self.turn()
            if len(module.ping_replies) == pings or not self.lib.xo_wifi_online(): break
        return module, self.sim.time - before


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class HoldTests(Bench):
    def test_frames_taken_while_a_send_waits(self):
        module, took = self.crowded()
        self.assertEqual(self.lib.xo_wifi_online(), 1)
        self.assertEqual([r[42:] for r in module.ping_replies], [bytes([i]) * 24 for i in range(14)])   # In order.
        self.assertLess(took, 100)                                  # Milliseconds, not seconds.
        self.assertEqual(self.counters()[2], 0)                     # Not one send failed.
        s = self.stats()
        self.assertGreater(s.kept, 0)                               # Taken while the answer waited,
        self.assertGreater(s.full, 0)                               # the reads having all been full.
        self.assertEqual((s.too_big, s.restarts, s.recovered), (0, 0, 0))

    def test_a_module_that_takes_everything_keeps_nothing_waiting(self):
        module, took = self.crowded(full_at=None)
        self.assertEqual([r[42:] for r in module.ping_replies], [bytes([i]) * 24 for i in range(14)])
        self.assertEqual(self.stats().kept, 0)                      # No transfer ever waited.
        self.assertLess(took, 100)

    def test_a_whole_window_at_once(self):
        """Fifty frames at once (more than a window of the network drive), the module taking nothing until
        it holds fewer than two: with the room the kernel lends, all are kept and every answer leaves."""
        module, took = self.crowded(pings=50, full_at=2, turns=400, room=128 * 1024)
        self.assertEqual(self.lib.xo_wifi_online(), 1)
        self.assertEqual([r[42:] for r in module.ping_replies], [bytes([i]) * 24 for i in range(50)])
        self.assertLess(took, 200)
        self.assertEqual(self.counters()[2], 0)
        self.assertGreater(self.stats().kept, 12)                   # More than the driver's own twelve.

    def test_the_room_is_taken_only_while_none_is_kept(self):
        usb = (ROOT / "kernel/usb.c").read_text(encoding="utf-8")
        room = usb[usb.index("u32 xo_usb_wifi_room(u8 *memory, u32 bytes) {"):]
        room = room[:room.index(NL + "}" + NL)]
        self.assertIn("    if (wfast.held_count) return 0;", room)
        module = self.online()
        buffer = ctypes.create_string_buffer(4096)
        refused = self.lib.xo_usb_wifi_room(buffer, 4096) == 0           # Frames of the join still kept: later.
        self.serve(10)
        self.assertEqual(self.lib.xo_usb_wifi_room(buffer, 4096), 1)     # Too small for more than twelve:
        for index in range(14):                                          # the driver's own are used.
            self.ping(module, index)
        module.full_at = 3
        for _ in range(40):
            self.turn()
        self.assertEqual(len(module.ping_replies), 14)
        self.assertEqual(buffer.raw, bytes(4096))                        # Never written.
        self.assertIn(refused, (True, False))
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        self.assertIn("#define WIFI_ROOM_BYTES (128u * 1024u)", main)
        self.assertIn("        if (wifi_room && xo_usb_wifi_room(wifi_room, WIFI_ROOM_BYTES)) wifi_room_lent = 1;", main)

    def test_the_key_read_beside_it(self):
        module, _ = self.crowded()
        self.assertEqual(self.file(), fast.BIG)
        for index in range(14, 20):
            self.ping(module, index)
        for _ in range(20):
            self.turn()
        self.assertEqual(len(module.ping_replies), 20)

    def test_nothing_kept_once_the_link_is_closed(self):
        module, _ = self.crowded()
        usb = (ROOT / "kernel/usb.c").read_text(encoding="utf-8")
        close = usb[usb.index("static void wifi_close(void) {"):]
        close = close[:close.index(NL + "}" + NL)]
        self.assertIn("        xo_ehci_waiting(0);", close)
        self.assertIn("        wfast.held_first = wfast.held_count = 0;", close)
        self.assertLess(close.index("xo_ehci_waiting(0);"), close.index("xo_ehci_stay_close();"))
        del module


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class BeforeTests(Bench):
    """The driver as it was: nothing read while a transfer waits."""

    @classmethod
    def setUpClass(cls):
        cls.lib = native_video.load_variant("kernel/usb.c", *NO_KEEPING)

    def test_each_answer_waited_a_second_and_the_link_was_lost(self):
        module, took = self.crowded()
        self.assertGreaterEqual(took, 1000)                         # A whole second for one answer,
        self.assertGreater(self.counters()[2], 0)                   # which failed,
        self.assertLess(len(module.ping_replies), 14)
        self.assertEqual(self.lib.xo_wifi_online(), 0)              # and after five the link was called lost.
        self.assertIn("WIFI : LIAISON PERDUE (ENVOIS SANS REPONSE)", self.log())
        self.assertEqual(self.stats().kept, 0)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class TurnTests(Bench):
    def test_every_frame_that_came_in_one_turn(self):
        module = self.online()
        self.serve(10)
        for index in range(5):
            self.ping(module, index)
        self.assertEqual(self.turn(), 5)                            # All five, one turn (one each until now).
        self.assertEqual(len(module.ping_replies), 5)
        self.assertEqual(self.turn(), 0)
        self.assertEqual(self.lib.xo_wifi_took(), 0)                # Asked once: back to zero.

    def test_eight_at_most(self):
        module = self.online()
        self.serve(10)
        for index in range(11):
            self.ping(module, index)
        self.assertEqual(self.turn(), 8)
        self.assertEqual(self.turn(), 3)
        self.assertEqual(len(module.ping_replies), 11)

    def test_a_frame_that_is_not_whole_is_counted(self):
        module = self.online()
        self.serve(10)
        before = self.lib.xo_wifi_broken()
        whole = self.echo(module, 0, 200)
        module.data_pending.append(whole[:-40])                     # Shorter than its own header says.
        module.data_pending.append(whole[:6])                       # No frame at all.
        self.ping(module, 1)
        for _ in range(5):
            self.turn()
        self.assertEqual(self.lib.xo_wifi_broken() - before, 2)
        self.assertEqual([r[42:] for r in module.ping_replies], [bytes([1]) * 24])     # The whole one: answered.
        self.assertEqual(self.lib.xo_wifi_online(), 1)

    def test_every_read_full_is_counted(self):
        module = self.online()
        self.serve(10)
        self.stats()
        for index in range(12):
            self.ping(module, index)
        self.sim.delay(20)                                          # No turn of the kernel: the six reads fill.
        for _ in range(10):
            self.turn()
        s = self.stats()
        self.assertGreater(s.full, 0)
        self.assertEqual(len(module.ping_replies), 12)
        for index in range(12, 14):                                 # One or two at a time: never full.
            self.ping(module, index)
            self.turn()
        self.assertEqual(self.stats().full, 0)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class HealthTests(unittest.TestCase):
    setUpClass = classmethod(lambda cls: setattr(cls, "lib", native_video.load_renderer()))
    ADDRESS = struct.unpack(">I", tcp.LAN)[0]

    def judge(self, frame, address=None):
        return self.lib.xo_net_health(frame, len(frame), self.ADDRESS if address is None else address)

    def test_a_whole_segment(self):
        frame = tcp.tcp_segment(1000, 2000, tcp.ACK | tcp.PSH, bytes(range(256)) * 5, port=50000)
        self.assertEqual(self.judge(frame), FINE)
        self.assertEqual(self.judge(tcp.tcp_segment(1, 2, tcp.ACK, port=50000)), FINE)         # No data.

    def test_what_is_wrong_with_it(self):
        frame = bytearray(tcp.tcp_segment(1000, 2000, tcp.ACK, bytes(range(256)) * 5, port=50000))
        payload = bytearray(frame)
        payload[700] ^= 0x10                                        # One bit of its data.
        self.assertEqual(self.judge(bytes(payload)), BAD_SUM)
        self.assertEqual(self.judge(tcp.tcp_segment(1, 2, tcp.ACK, b"abc", port=50000, damage=True)), BAD_SUM)
        self.assertEqual(self.judge(bytes(frame[:-100])), CUT_SHORT)          # Fewer bytes than it says.
        self.assertEqual(self.judge(bytes(frame[:60])), CUT_SHORT)
        header = bytearray(frame)
        header[14 + 8] ^= 1                                         # Its time to live: the header's sum is wrong.
        self.assertEqual(self.judge(bytes(header)), BAD_HEADER)

    def test_what_is_not_judged(self):
        frame = tcp.tcp_segment(1000, 2000, tcp.ACK, b"x" * 300, port=50000)
        damaged = bytearray(frame)
        damaged[200] ^= 1
        self.assertEqual(self.judge(bytes(damaged), self.ADDRESS + 1), FINE)   # Not for this address.
        self.assertEqual(self.judge(bytes(damaged), 0), FINE)                  # No address yet.
        self.assertEqual(self.judge(frame[:30]), FINE)                         # Too short to be read at all.
        arp = frame[:12] + b"\x08\x06" + frame[14:]
        self.assertEqual(self.judge(arp), FINE)                                # Not IPv4.
        self.assertEqual(self.lib.xo_net_health(None, 100, self.ADDRESS), FINE)
        # A datagram without a checksum (allowed), then one whose checksum is wrong.
        body = tcp.udp(b"hello there", port=3600, source_port=53, source=tcp.ROUTER, destination=tcp.LAN)
        datagram = tcp.frame(tcp.ip(17, body, source=tcp.ROUTER, destination=tcp.LAN), destination=tcp.CONSOLE_MAC,
                             source=tcp.BOX_MAC)
        self.assertEqual(self.judge(datagram), FINE)
        wrong = bytearray(datagram)
        wrong[-1] ^= 0x40
        self.assertEqual(self.judge(bytes(wrong)), BAD_SUM if struct.unpack_from(">H", datagram, 40)[0] else FINE)


class FormTests(unittest.TestCase):
    def test_the_fast_controller(self):
        ehci = (ROOT / "kernel/ehci.c").read_text(encoding="utf-8")
        run = ehci[ehci.index("static u32 run("):ehci.index("u32 xo_ehci_control(")]
        self.assertIn("        if (waiting_hook && ((spins & 31u) == 31u || spins >= PATIENCE(limit_ms))) waiting_hook();", run)
        self.assertLess(run.index("    in_run = 1;"), run.index("waiting_hook();"))
        self.assertLess(run.index("waiting_hook();"), run.index("    in_run = 0;"))
        poll = ehci[ehci.index("u32 xo_ehci_stay_poll("):]
        poll = poll[:poll.index(NL + "}" + NL)]
        # While a transfer is linked the queue that stays is never taken out and put back: the head's link
        # is the transfer's.
        self.assertLess(poll.index("    if ((token & TD_ACTIVE) && in_run) return 1;"), poll.index("stay_stop();"))
        self.assertIn("        if (!(get32(stay_td(newest) + 8) & TD_ACTIVE)) stay.full++;", poll)
        loader = ehci[ehci.index("static u32 run("):]
        self.assertEqual(ehci.count("waiting_hook();"), 1)
        self.assertIn("#ifndef XO_IN_LOADER" + NL + "        /* V1.43.0: not done yet", loader)

    def test_the_module_s_frames(self):
        usb = (ROOT / "kernel/usb.c").read_text(encoding="utf-8")
        self.assertIn("enum { WIFI_HELD = 12, WIFI_HELD_STRIDE = WIFI_FRAME_TD + 8 };", usb)
        self.assertIn(NO_KEEPING[0], usb)
        self.assertEqual(usb.count("xo_ehci_stay_poll("), 2)        # Kept while waiting; taken when none is kept.
        self.assertEqual(usb.count("wifi_fast_frame("), 3)          # Its definition; a whole frame; by packets.
        keep = usb[usb.index("static void wifi_fast_keep(void) {"):]
        keep = keep[:keep.index(NL + "}" + NL)]
        self.assertIn("while (wfast.held_count < held_most)", keep)
        self.assertNotIn("wifi_fast_fail", keep)                    # An error is left for the next reader.

    def test_the_main_loop_and_the_journal(self):
        main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        network = main[main.index("static void network(void) {"):]
        network = network[:network.index(NL + "}" + NL)]
        self.assertIn("    for (; taken < 8u; ++taken) {" + NL + "        xo_wifi_service(&command);", network)
        self.assertIn("        if (!xo_wifi_took() || !xo_wifi_online()) break;", network)
        self.assertEqual(network.count("xo_wifi_service(&command);"), 1)
        beat = main[main.index("static void nas_beat(void) {"):]
        beat = beat[:beat.index(NL + "}" + NL)]
        for text in ('"WIFI 5S : PIRE ENVOI "', '" RATES, PLEINES "', '", GARDEES "', '"WIFI 5S : TRAMES COURTES "',
                     '", SOMMES FAUSSES "'):
            self.assertIn(text, beat)
        self.assertLessEqual(len("WIFI 5S : PIRE ENVOI 4294967295 MS, 4294967295 RATES, PLEINES 4294967295, GARDEES "
                                 "4294967295"), 99)
        self.assertIn("    if (broken < wifi_broken_seen) wifi_broken_seen = 0;", beat)
        frame = main[main.index("static void inet_wifi_frame(const u8 *frame, u32 length) {"):]
        frame = frame[:frame.index(NL + "}" + NL)]
        self.assertIn("xo_net_health(frame, length, xo_wifi_dhcp()->address)", frame)
        send = main[main.index("static void nas_send(u32 size) {"):]
        send = send[:send.index(NL + "}" + NL)]
        self.assertIn("    if (took > nas_out_worst) nas_out_worst = took;", send)
        self.assertIn("    if (failed) nas_out_failed += 1u;", send)

    def test_the_documents(self):
        for name in ("AGENTS.md", "docs/VALIDATION.md", "docs/JALONS.md", "docs/WIFI.md"):
            self.assertIn("V1.43.0", (ROOT / name).read_text(encoding="utf-8"), name)
        agents = (ROOT / "AGENTS.md").read_text(encoding="utf-8")
        for word in ("wifi_fast_keep", "xo_ehci_waiting", "xo_net_health", "xo_wifi_took"):
            self.assertIn(word, agents)


if __name__ == "__main__":
    unittest.main()

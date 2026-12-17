"""V1.42.1 (the user's "Oui, cherche", 10 December 2026, after V1.42.0 on the console: five minutes of a film
by the Wi-Fi at high speed, then the fast controller stopped on a host system error, its list register holding
an address that is no queue of the kernel's; the key, on the same controller, gone with it).

The review of kernel/ehci.c found no single wrong write, and three weaknesses, corrected here:
1. The working queue was written again in place for each transfer, right after it was taken out of the list,
   on the word of the list register alone. EHCI 1.0 (4.8.2) allows a controller to pass once more through a
   queue just taken out. Here a simulated controller does so at the worst moment (tests/usb_sim.py, `late`):
   with one queue, a command meant for the key goes to the Wi-Fi module; with two used in turn, the visit
   finds the queue as it was and does nothing.
2. The head's link and an armed read's token were written a byte at a time (seen in the built kernel).
3. A stopped controller was not seen: it is now (its halted bit, the fatal error its interrupt acknowledged),
   by a transfer and by the queue of reads; and when it fails the journal says what tells where the wild
   address came from: its PCI state, where each queue leads, the working queue, the first words of the memory.
Also: a read that waits one millisecond no longer looks 20 000 times first.

What caused the error on the console is NOT known: nothing here was observed there.
"""
import ctypes
import hashlib
import os
import struct
import unittest
from pathlib import Path

import native_video
import test_v1410 as fast
import test_wificonnect as wc
from usb_sim import EHCI, EhciConfig, POOL_BUS

ROOT = Path(__file__).resolve().parents[1]
SYNC = ctypes.CFUNCTYPE(None, ctypes.c_uint32, ctypes.c_uint32)
FAST_PAGE = POOL_BUS + 16384                # kernel/usb.c, AT_FAST: the fast controller's page.
AT_HEAD, AT_WORK, AT_STAY, AT_WORK2, SET_BYTES = 0, 128, 1024, 2048, 512
ONE_QUEUE = ("#define WORK_SET() (work_turn)", "#define WORK_SET() (0u)")      # As before V1.42.1.
MODULE, KEY = 2, 1                          # Their addresses on the fast controller (tests/test_v1410.py).
GONE = 3
NL = chr(10)


class Bench(fast.FastWifiTests):
    for _name in [n for n in dir(fast.FastWifiTests) if n.startswith("test_")]:
        locals()[_name] = None
    del _name

    def told(self, late=False):
        """The kernel's flushes told to the simulator; the fast controller a late visitor when asked."""
        self.fast().late = late
        self.flushes, self.trouble = [], []

        def flushed(address, length):
            self.flushes.append((address, length))
            try:
                self.sim.synced(address, length)
            except Exception as e:                      # A device given what was meant for another.
                self.trouble.append(repr(e))
        self.sync_hook = SYNC(flushed)
        self.lib.xo_test_set_sync_hook(ctypes.cast(self.sync_hook, ctypes.c_void_p))

    def tearDown(self):
        self.lib.xo_test_set_sync_hook(None)
        self.lib.xo_test_set_low(None)
        fast.FastWifiTests.tearDown(self)

    def mixed(self, rounds=6):
        """A ping answered, then a file of the key read at once: a frame sent to the module, a command to the
        key right behind it, no millisecond between the two."""
        module = self.online()
        self.serve(10)
        self.told(late=True)
        self.mixed_from = len(self.fast().transfers)
        files = []
        for index in range(rounds):
            self.ping(module, index)
            command = wc.NetCommand()
            for _ in range(3):
                self.lib.xo_wifi_service(ctypes.byref(command))
            files.append(self.file(b"A.TXT"))
        self.lib.xo_test_set_sync_hook(None)
        self.fast().late = False
        return module, files

    def written(self):
        return [line.strip() for line in self.lines()]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class TurnTests(Bench):
    def test_the_two_queues_take_turns(self):
        module = self.online()
        self.serve(5)
        self.told()
        for index in range(4):
            self.ping(module, index)
        self.serve(30)
        self.assertEqual(self.file(), fast.BIG)
        # Each transfer flushes its queue and its three descriptors together, before it is linked and after
        # it is taken out: the two places, one after the other, never the same twice.
        sets = [address - FAST_PAGE for address, length in self.flushes
                if length == SET_BYTES and address - FAST_PAGE in (AT_WORK, AT_WORK2)]
        self.assertTrue(set(sets) == {AT_WORK, AT_WORK2}, sorted(set(sets)))
        turns = [a for i, a in enumerate(sets) if i == 0 or sets[i - 1] != a]
        self.assertGreater(len(turns), 40)
        self.assertTrue(all(a != b for a, b in zip(turns, turns[1:])))
        self.assertTrue(all(sets.count(a) >= 40 for a in (AT_WORK, AT_WORK2)))
        self.assertEqual([r[42:] for r in module.ping_replies], [bytes([i]) * 24 for i in range(4)])

    def test_the_queue_taken_out_is_left_as_it_was(self):
        """While a transfer runs on one queue, not a byte of the other one changes: the queue, its descriptors."""
        module = self.online()
        self.serve(5)
        kept, changed, pool = {}, [], self.lib.xo_test_pool()

        def flushed(address, length):
            at = address - FAST_PAGE
            if length != SET_BYTES or at not in (AT_WORK, AT_WORK2): return
            other = AT_WORK2 if at == AT_WORK else AT_WORK
            now = ctypes.string_at(pool + 16384 + other, SET_BYTES)
            if other in kept and kept[other] != now: changed.append(other)
            kept[at] = ctypes.string_at(pool + 16384 + at, SET_BYTES)
        hook = SYNC(flushed)
        self.lib.xo_test_set_sync_hook(ctypes.cast(hook, ctypes.c_void_p))
        for index in range(4):
            self.ping(module, index)
        self.serve(30)
        self.assertEqual(self.file(b"A.TXT"), b"x" * 600)
        self.lib.xo_test_set_sync_hook(None)
        self.assertEqual(changed, [])
        self.assertEqual(set(kept), {AT_WORK, AT_WORK2})

    def test_a_late_visit_finds_the_queue_as_it_was(self):
        module, files = self.mixed()
        self.assertEqual(self.fast().late_visits, [])               # Nothing done by a visit out of turn.
        self.assertEqual(self.trouble, [])
        self.assertEqual(files, [b"x" * 600] * 6)                   # The key, each time.
        self.serve(40)
        self.assertEqual([r[42:] for r in module.ping_replies], [bytes([i]) * 24 for i in range(6)])
        self.assertEqual(self.lib.xo_wifi_online(), 1)
        # Every transfer went to an endpoint of the device it was meant for.
        for address, number, pid, asked, done in self.fast().transfers[self.mixed_from:]:
            self.assertIn((address, number), {(MODULE, 0), (MODULE, 1), (MODULE, 2), (KEY, 0), (KEY, 1), (KEY, 2)})
        self.assertTrue(all(len(f) != 31 for f in module.frames))   # Never a command of the key's.


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class OneQueueTests(Bench):
    """The driver as it was (one working queue, written again in place), against the same late visitor."""

    @classmethod
    def setUpClass(cls):
        cls.lib = native_video.load_variant("kernel/ehci.c", *ONE_QUEUE)

    def test_a_late_visit_sends_the_key_s_command_to_the_module(self):
        module, files = self.mixed()
        visits = self.fast().late_visits
        self.assertTrue(visits)                                     # It acted out of turn,
        # and what it did: the 31 bytes of a command of the key's (OUT), given to the module's data endpoint.
        self.assertIn((MODULE, 2, 0, 31, 31), visits)
        self.assertTrue(any(len(f) == 31 and f[:4] == b"USBC" for f in module.frames))
        self.assertNotEqual(files, [b"x" * 600] * 6)                # The key never had that command.

    def test_without_a_late_visitor_it_ran(self):
        """The same driver against a controller that never comes back: as the tests saw it until now."""
        module = self.online()
        self.serve(10)
        for index in range(3):
            self.ping(module, index)
        self.serve(30)
        self.assertEqual(self.file(b"A.TXT"), b"x" * 600)
        self.assertEqual([r[42:] for r in module.ping_replies], [bytes([i]) * 24 for i in range(3)])


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class StoppedTests(Bench):
    def stop(self, fatal=True):
        """As a host system error leaves it: no longer running, halted, the error said."""
        controller = self.fast()
        controller.cmd &= ~1
        controller.sts |= 0x1000 | (0x10 if fatal else 0)

    def test_a_stopped_controller_is_seen_at_once(self):
        module = self.online()
        for index in range(3):
            self.ping(module, index)
        self.serve(20)
        self.lib.xo_console_home()
        self.lib.xo_console_clear_below()
        self.sim.devices[0xd0129000] = EhciConfig()                 # The fast function's configuration block,
        self.sim.devices[0xd0129000].word = 0x22900006              # an address nobody answered (bit 29).
        low = (ctypes.c_uint32 * 4)(0xb7d1c5a0, 0x11111111, 0x22222222, 0x33333333)
        self.lib.xo_test_set_low(low)
        self.stop()
        before = self.sim.time
        self.serve(5)
        self.assertEqual(self.lib.xo_wifi_online(), 0)              # Not waited on for seconds.
        self.assertLess(self.sim.time - before, 100)
        text = self.written()
        self.assertIn("USB RAPIDE : ERREUR %08X 00000001 00000001" % GONE, text)       # The queue of reads, first.
        self.assertIn("USB RAPIDE : PCI 22900006", text)
        self.assertIn("USB RAPIDE : BAS B7D1C5A0 11111111 22222222 33333333", text)
        heads = [line.split()[4:] for line in text if line.startswith("USB RAPIDE : TETES ")]
        self.assertEqual(len(heads), 1)
        head, one, two, stay = (int(word, 16) for word in heads[0])
        # Where each queue leads, as the memory holds it: the head to the queue that stays, which leads back;
        # each working queue to the queue that stays (taken out, they keep a link that holds).
        self.assertEqual((head, stay), (FAST_PAGE + AT_STAY | 2, FAST_PAGE + AT_HEAD | 2))
        self.assertEqual((one, two), (FAST_PAGE + AT_STAY | 2, FAST_PAGE + AT_STAY | 2))
        work = [line.split()[4:] for line in text if line.startswith("USB RAPIDE : TRAVAIL ")]
        self.assertEqual(len(work), 1)
        self.assertEqual(len(work[0]), 5)
        self.assertEqual(int(work[0][0], 16) & 0x7f, MODULE)        # Its last transfer: to the module.
        self.assertIn("WIFI : LIAISON PERDUE (VOIE DE DONNEES)", self.log())
        for line in text:
            self.assertLessEqual(len(line), 99, line)

    def test_halted_without_its_error_bit(self):
        """The interrupt's service acknowledged the error before the driver looked: the driver still knows."""
        module = self.online()
        self.serve(10)
        self.stop(fatal=True)
        self.assertEqual(self.lib.xo_ehci_irq_ack() & 0x10, 0x10)   # Acknowledged: the bit is gone,
        self.assertEqual(self.fast().sts & 0x10, 0)
        self.fast().sts &= ~0x1000                                  # and say the halted bit had not come yet.
        self.ping(module, 0)
        self.serve(5)
        self.assertEqual(self.lib.xo_wifi_online(), 0)
        self.assertIn("USB RAPIDE : ERREUR %08X" % GONE, " ".join(self.written()))

    def test_a_transfer_sees_it_too(self):
        module = self.online()
        self.serve(10)
        self.stop(fatal=False)                                      # Halted only.
        before = self.sim.time
        self.assertIsNone(self.file(b"A.TXT"))                      # The key: refused, not waited on.
        self.assertLess(self.sim.time - before, 2000)
        del module


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class PatienceTests(Bench):
    def looks(self, call):
        before = len(self.sim.reads)
        call()
        return sum(1 for address in self.sim.reads[before:] if address & ~0xfff == EHCI[1])

    def test_a_read_of_one_millisecond_looks_a_little(self):
        self.online()
        self.serve(10)
        # The module's events, looked for once a second (kernel/wifiscan.c, xo_wifi_watch): nothing to read.
        looks = self.looks(self.lib.xo_wifi_watch)
        self.assertLess(looks, 2000)                                # 40 000 and more until V1.42.0.
        self.assertGreater(looks, 300)
        self.assertEqual(self.lib.xo_wifi_online(), 1)

    def test_an_event_is_still_read(self):
        module = self.online()
        self.serve(10)
        module.pending.append(struct.pack("<III", 0xbeefface, 9, 0))     # An event: disassociated.
        self.lib.xo_wifi_watch()
        self.assertEqual(self.lib.xo_wifi_online(), 0)
        self.assertIn("WIFI : LIAISON PERDUE (LA BOX A COUPE)", self.log())


class FormTests(unittest.TestCase):
    def test_the_driver(self):
        text = (ROOT / "kernel/ehci.c").read_text(encoding="utf-8")
        loader = text[text.index("#ifdef XO_IN_LOADER" + NL + "#define WORK_AT() AT_WORK"):]
        loader = loader[:loader.index("#else")]
        for line in ("#define WORK_AT() AT_WORK", "#define TD_AT() AT_TD", "#define PATIENCE(limit_ms) 20000u",
                     "#define put32_whole put32"):                  # The small loader: as it was.
            self.assertIn(line + NL, loader)
        self.assertIn(ONE_QUEUE[0] + NL, text)
        self.assertIn("#define PATIENCE(limit_ms) ((limit_ms) <= 1u ? 300u : 20000u)", text)
        self.assertIn("    *(volatile word_in_place *)(void *)p = value;", text)
        self.assertEqual(text.count("    work_turn ^= 1u;"), 2)     # A control transfer, a bulk one.
        # What the controller may be reading, written whole: the head's link (linked, taken out, the queue
        # that stays put in and taken out) and an armed read's token.
        self.assertEqual(text.count("put32_whole(head, "), 4)
        self.assertEqual(text.count("put32_whole(t + 8, TD_IN | (stay.bytes << 16) | TD_ACTIVE);"), 1)
        self.assertNotIn("put32(head, (e.bus + AT_WORK)", text)
        self.assertEqual(text.count("if (stopped("), 2)             # A transfer, the queue of reads.
        self.assertIn("    if (status & STS_FATAL) fatal_seen = 1;", text)

    def test_the_small_loader_is_untouched(self):
        loader = ROOT / "build/xenon-loader.elf"
        if not loader.is_file(): self.skipTest("the loader is not built")
        # V1.81.0 (the user's "il faut aussi changer l'écran de démarrage du chargeur"): its screen is the filament
        # (kernel/logo.c, tests/test_logo.py, tests/test_v1810.py); nothing else of it changed.
        self.assertEqual(hashlib.sha256(loader.read_bytes()).hexdigest()[:8], "dce3d08f")

    def test_the_built_kernel_writes_them_whole(self):
        """In the kernel as built: the head's link and the read's token leave by one byte-reversed store."""
        import sys
        sys.path.insert(0, str(ROOT / "scripts"))
        from verify_elf import verify
        elf = ROOT / "build/xenon.elf"
        if not elf.is_file(): self.skipTest("the kernel is not built")
        data = elf.read_bytes()
        symbols = verify(data)["symbols"]
        offset, base = struct.unpack_from(">II", data, struct.unpack_from(">I", data, 28)[0] + 4)
        starts = sorted(v for v in symbols.values() if 0x100000 <= v < 0x200000)
        for name, most in (("run", 2), ("stay_arm", 1), ("stay_start", 1)):
            at = symbols[name]
            end = min(v for v in starts if v > at)
            words = struct.unpack_from(">%dI" % ((end - at) // 4), data, offset + at - base)
            whole = sum(1 for w in words if w >> 26 == 31 and (w >> 1) & 1023 == 662)       # stwbrx
            self.assertGreaterEqual(whole, most, name)

    def test_the_documents(self):
        for name in ("AGENTS.md", "docs/VALIDATION.md", "docs/JALONS.md", "docs/WIFI.md"):
            self.assertIn("V1.42.1", (ROOT / name).read_text(encoding="utf-8"), name)
        agents = (ROOT / "AGENTS.md").read_text(encoding="utf-8")
        for word in ("work_turn", "put32_whole", "USB RAPIDE : TETES"):
            self.assertIn(word, agents)


if __name__ == "__main__":
    unittest.main()

"""Execute the real sound code on Windows x64 against a simulated audio
controller (tests/usb_sim.py, class Smc). The simulation follows what the
libxenon driver assumes about the hardware; it is not the console and says
nothing about what will actually be heard.
"""
import ctypes
import os
import struct
import unittest
from native_video import DELAY_HOOK, READ_HOOK, WRITE_HOOK, load_renderer
from usb_sim import SMC, Simulator

TABLE, POSITION, CONTROL, EXTRA = 0x600, 0x604, 0x608, 0x60c
BUFFER_BUS, TABLE_BUS = 0x00300000, 0x00320000


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class SoundTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def setUp(self):
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write), DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        self.audio = self.sim.devices[SMC]
        buffer = self.lib.xo_test_sound_buffer()
        self.audio.fetch = lambda offset, length: ctypes.string_at(buffer + offset, length)
        self.assertEqual(self.lib.xo_sound_start(), 0)

    def run_ms(self, milliseconds):
        """The kernel loop: pump, then one millisecond of playback."""
        for _ in range(milliseconds):
            self.lib.xo_sound_pump()
            self.sim.delay(1)

    def samples(self):
        """Left channel as signed numbers; checks left == right."""
        data = bytes(self.audio.played)
        values = struct.unpack("<%dh" % (len(data) // 2), data)
        self.assertEqual(values[0::2], values[1::2])
        return values[0::2]

    def test_start_sequence_and_descriptor_table(self):
        self.assertEqual(self.audio.sound_writes, [(CONTROL, 0), (CONTROL, 0x02000000), (TABLE, TABLE_BUS),
                                                   (CONTROL, 0x1d08001c), (EXTRA, 0x1c)])
        self.assertEqual([w for w in self.sim.writes if w[0] & ~0xfff != SMC], [])   # Nothing elsewhere.
        table = ctypes.string_at(self.lib.xo_test_sound_table(), 256)
        for i in range(32):
            self.assertEqual(struct.unpack_from("<II", table, i * 8),
                             (BUFFER_BUS + i * 2048, 0x80000000 | 2048))
        self.assertEqual(ctypes.string_at(self.lib.xo_test_sound_buffer(), 65536), bytes(65536))
        self.assertEqual(BUFFER_BUS % 256, 0)
        self.assertEqual(TABLE_BUS % 256, 0)

    def test_idle_driver_touches_nothing(self):
        reads, writes = len(self.sim.reads), len(self.audio.sound_writes)
        self.run_ms(50)
        self.assertEqual((len(self.sim.reads), len(self.audio.sound_writes)), (reads, writes))
        self.assertEqual(self.lib.xo_sound_busy(), 0)
        self.assertEqual(self.audio.played, b"")

    def test_one_note_has_the_right_pitch_length_and_level(self):
        self.assertEqual(self.lib.xo_sound_note(440, 500, 100), 0)
        self.assertEqual(self.lib.xo_sound_busy(), 1)
        self.run_ms(700)
        self.assertEqual(self.lib.xo_sound_busy(), 0)
        values = self.samples()
        self.assertEqual(len(values) % 512, 0)                       # Whole descriptors only.
        sounding = [i for i, v in enumerate(values) if v]
        self.assertEqual(sounding[0], 1)                             # Fades in from zero.
        self.assertTrue(24000 - 2 <= sounding[-1] - sounding[0] + 2 <= 24000)   # 500 ms at 48 kHz.
        self.assertEqual(max(values), 12000)
        self.assertEqual(min(values), -12000)
        # A square wave: sign changes twice per period.
        body = values[100:23900]
        changes = sum(1 for a, b in zip(body, body[1:]) if (a > 0) != (b > 0))
        self.assertTrue(abs(changes - 2 * 440 * len(body) / 48000) <= 2)
        # No click: the first and last sounding samples are small.
        self.assertLess(abs(values[sounding[0]]), 500)
        self.assertLess(abs(values[sounding[-1]]), 500)
        self.assertEqual(set(values[sounding[-1] + 1:]), {0} if len(values) > sounding[-1] + 1 else set())

    def test_notes_follow_each_other_and_rests_are_silent(self):
        for hz, ms, volume in ((262, 100, 50), (0, 50, 50), (523, 100, 25)):
            self.assertEqual(self.lib.xo_sound_note(hz, ms, volume), 0)
        self.run_ms(400)
        values = self.samples()
        first, rest, second = values[:4800], values[4800:7200], values[7200:12000]
        self.assertEqual(max(first), 6000)
        self.assertEqual(set(rest), {0})
        self.assertEqual(max(second), 3000)
        self.assertEqual(set(values[12000:]), {0})

        def changes(part):
            return sum(1 for a, b in zip(part, part[1:]) if (a > 0) != (b > 0))
        self.assertTrue(abs(changes(first[100:4700]) - 2 * 262 * 4600 / 48000) <= 2)
        self.assertTrue(abs(changes(second[100:4700]) - 2 * 523 * 4600 / 48000) <= 2)

    def test_little_ahead_of_the_reader_and_ring_wraps(self):
        self.assertEqual(self.lib.xo_sound_note(1000, 5000, 80), 0)
        most = 0
        for _ in range(4000):                                        # 4 s: several times the ring.
            self.lib.xo_sound_pump()
            status = self.audio.read(POSITION)
            queued = (((status >> 8) & 31) - (status & 31)) % 32 * 2048 + (status >> 16)
            most = max(most, queued)
            self.sim.delay(1)
        self.assertLessEqual(most, 4 * 2048)                         # About 40 ms of latency at most.
        values = self.samples()
        self.assertGreater(len(values), 3.9 * 48000)                 # Never ran dry.
        body = values[100:180000]
        self.assertNotIn(0, body)                                    # No gap of silence inside the note.
        positions = [value for offset, value in self.audio.sound_writes if offset == POSITION]
        self.assertEqual({value & ~0x1f00 for value in positions}, {0})
        self.assertEqual({value >> 8 for value in positions}, set(range(32)))

    def test_limits_and_refusals(self):
        for _ in range(16):
            self.assertEqual(self.lib.xo_sound_note(300, 10, 50), 0)
        self.assertEqual(self.lib.xo_sound_note(300, 10, 50), 1)     # Queue full.
        self.lib.xo_sound_stop()
        self.assertEqual(self.lib.xo_sound_busy(), 0)
        self.assertEqual(self.lib.xo_sound_note(300, 0, 50), 1)
        self.assertEqual(self.lib.xo_sound_note(300, 5001, 50), 1)
        # Out-of-range values are brought back in range, never louder than 100 %.
        self.assertEqual(self.lib.xo_sound_note(50000, 100, 1000), 0)
        self.assertEqual(self.lib.xo_sound_note(3, 100, 100), 0)
        self.run_ms(400)
        values = self.samples()
        self.assertEqual((max(values), min(values)), (12000, -12000))
        high = values[100:4700]
        changes = sum(1 for a, b in zip(high, high[1:]) if (a > 0) != (b > 0))
        self.assertTrue(abs(changes - 2 * 12000 * len(high) / 48000) <= 4)       # Capped at 12 kHz.

    def test_stop_cuts_the_queue(self):
        for _ in range(8):
            self.lib.xo_sound_note(440, 1000, 100)
        self.run_ms(200)
        self.lib.xo_sound_stop()
        self.run_ms(300)
        values = self.samples()
        self.assertLess(len(values), 0.3 * 48000)                    # Far less than 8 seconds.
        writes = len(self.audio.sound_writes)
        self.run_ms(100)
        self.assertEqual(len(self.audio.sound_writes), writes)       # Quiet again.
        self.assertEqual(self.lib.xo_sound_note(880, 100, 100), 0)   # Usable afterwards.
        self.run_ms(300)
        self.assertGreater(len(self.samples()), len(values))


if __name__ == "__main__":
    unittest.main()

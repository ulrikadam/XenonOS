"""The graphics chip, read only (kernel/gpu.c), on Windows x64.

The simulated chip holds the five registers libxenon's xe.c reads. That a
real chip raises bit 0x1000 of 0x6534 during the vertical blank is
libxenon's word (Xe_IsVBlank), not something observed here.
"""
import ctypes
import os
import unittest

from native_video import DELAY_HOOK, READ_HOOK, WRITE_HOOK, load_renderer
from usb_sim import GPU, Simulator

HZ = 49875000                                       # Ticks of the console's clock in a second.


class Screen(ctypes.Structure):
    _fields_ = [(name, ctypes.c_uint32) for name in ("surface", "pitch", "width", "height")]


class Count(ctypes.Structure):
    _fields_ = [(name, ctypes.c_uint32) for name in ("samples", "blanks", "was_blank", "last_time",
                                                     "first_edge", "last_edge", "started", "blank_ticks")]


@unittest.skipUnless(os.name == "nt", "native harness currently targets Windows x64")
class GpuTests(unittest.TestCase):
    def setUp(self):
        self.lib = load_renderer()
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write), DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        self.gpu = self.sim.devices[GPU]

    def watch(self, images_per_second, blank_share=0.05, seconds=1.0, readings=20000, start=1000, phase=0.37):
        """Feeds the counter with readings of a screen that refreshes at
        that rate; returns (rate in tenths, share in thousandths, count)."""
        period = HZ / images_per_second
        count = Count()

        def blank(tick):
            return ((tick - start) / period + phase) % 1.0 < blank_share

        self.lib.xo_gpu_count_start(ctypes.byref(count), int(blank(start)), start & 0xffffffff)
        for index in range(1, readings + 1):
            tick = start + int(index * seconds * HZ / readings)
            self.lib.xo_gpu_count_sample(ctypes.byref(count), int(blank(tick)), tick & 0xffffffff)
        return (self.lib.xo_gpu_count_rate(ctypes.byref(count), HZ),
                self.lib.xo_gpu_count_blank_share(ctypes.byref(count)), count)

    def test_the_image_shown_is_read_from_four_registers(self):
        self.gpu.regs.update({0x110: 0x1e000000, 0x120: 1280, 0x134: 1280, 0x138: 720})
        shown = Screen()
        self.lib.xo_gpu_screen(ctypes.byref(shown))
        self.assertEqual((shown.surface, shown.pitch, shown.width, shown.height), (0x1e000000, 1280, 1280, 720))
        self.assertEqual(self.gpu.reads, [0x110, 0x120, 0x134, 0x138])
        self.lib.xo_gpu_screen(None)

    def test_the_blank_is_one_bit_of_one_register(self):
        self.gpu.blank = lambda: False
        self.assertEqual(self.lib.xo_gpu_in_blank(), 0)             # The other bits are set in the simulator.
        self.gpu.blank = lambda: True
        self.assertEqual(self.lib.xo_gpu_in_blank(), 1)
        self.assertEqual(set(self.gpu.reads), {0x534})

    def test_nothing_is_ever_written_to_the_chip(self):
        shown = Screen()
        self.lib.xo_gpu_screen(ctypes.byref(shown))
        for _ in range(50): self.lib.xo_gpu_in_blank()
        self.assertEqual(self.gpu.writes, [])
        self.assertEqual(self.sim.writes, [])
        # And only the five registers of the reference are ever read.
        self.assertLessEqual(set(self.gpu.reads), {0x110, 0x120, 0x134, 0x138, 0x534})

    def test_showing_another_image_is_four_writes_in_the_order_of_the_reference(self):
        other = Screen(0x00800000, 1280, 1280, 720)
        self.assertEqual(self.lib.xo_gpu_show(ctypes.byref(other)), 0x00800000)
        self.assertEqual(self.gpu.writes, [(0x110, 0x00800000), (0x120, 1280), (0x134, 1280), (0x138, 720)])
        self.assertEqual([(a - GPU, v) for a, v, _ in self.sim.writes],
                         [(0x110, 0x00008000), (0x120, 0x00050000), (0x134, 0x00050000), (0x138, 0xd0020000)])
        shown = Screen()
        self.lib.xo_gpu_screen(ctypes.byref(shown))
        self.assertEqual((shown.surface, shown.pitch, shown.width, shown.height), (0x00800000, 1280, 1280, 720))
        # A chip that does not take it: the caller learns it from what is read back.
        self.gpu.deaf = True
        back = Screen(0x1e000000, 1280, 1280, 720)
        self.assertEqual(self.lib.xo_gpu_show(ctypes.byref(back)), 0x00800000)

    def test_an_image_that_makes_no_sense_is_not_written(self):
        for surface, pitch, width, height in ((0x00800000, 1280, 0, 720), (0x00800000, 1280, 1280, 0),
                                              (0x00800000, 1279, 1280, 720),         # Lines shorter than the image.
                                              (0x20000000, 1280, 1280, 720),         # Beyond the memory.
                                              (0x1ff00000, 1280, 1280, 720),         # Runs past its end.
                                              (0x00800000, 0x8000, 1280, 720), (0x00800000, 1280, 1280, 0x8000),
                                              (0xfff00000, 1280, 1280, 720)):
            self.assertEqual(self.lib.xo_gpu_show(ctypes.byref(Screen(surface, pitch, width, height))), 0xffffffff)
        self.assertEqual(self.lib.xo_gpu_show(None), 0xffffffff)
        self.assertEqual(self.gpu.writes, [])
        # The image XeLL set up, right against the end of the memory, is accepted.
        self.assertEqual(self.lib.xo_gpu_show(ctypes.byref(Screen(0x1e000000, 1280, 1280, 720))), 0x1e000000)

    def test_usual_screens(self):
        for images, expected in ((60, 600), (59.94, 599), (50, 500), (30, 300), (25, 250), (75, 750)):
            rate, share, count = self.watch(images)
            self.assertAlmostEqual(rate, expected, delta=1, msg=str(images))
            self.assertAlmostEqual(share, 50, delta=4)
            self.assertIn(count.blanks, (int(images) - 1, int(images), int(images) + 1))

    def test_the_share_of_the_blank(self):
        for wanted in (0.02, 0.1, 0.25):
            self.assertAlmostEqual(self.watch(60, blank_share=wanted)[1], wanted * 1000, delta=4)

    def test_the_clock_may_wrap(self):
        rate, share, count = self.watch(60, start=0xffffffff - HZ // 3)
        self.assertAlmostEqual(rate, 600, delta=1)
        self.assertAlmostEqual(share, 50, delta=4)

    def test_few_readings_still_give_the_rate(self):
        # Four readings an image: the edges are late by up to a quarter of an image.
        self.assertAlmostEqual(self.watch(60, blank_share=0.3, readings=240)[0], 600, delta=6)

    def test_a_signal_that_does_not_move(self):
        for share in (0.0, 1.0):
            rate, _, count = self.watch(60, blank_share=share)
            self.assertEqual((rate, count.blanks), (0, 0))
        # One blank only: no rate either.
        rate, _, count = self.watch(0.6, blank_share=0.5, phase=0.9)
        self.assertEqual((rate, count.blanks), (0, 1))

    def test_waiting_for_the_blank(self):
        """At once when the screen is already between two images, else
        until the blank begins; never longer than the limit."""
        CLOCK = ctypes.CFUNCTYPE(ctypes.c_uint32)
        now = [0xfffffff0]                                          # The clock wraps during the wait.

        def tick():
            now[0] += 100
            return now[0] & 0xffffffff

        clock = CLOCK(tick)
        wait = lambda limit: self.lib.xo_gpu_wait_blank(ctypes.cast(clock, ctypes.c_void_p), limit)
        began = now[0]
        self.gpu.blank = lambda: True
        self.assertEqual(wait(100000), 1)
        self.assertLessEqual(now[0] - began, 100)                   # Already there: one look at the clock.
        began = now[0]
        self.gpu.blank = lambda: now[0] - began >= 30000            # Begins a little later.
        self.assertEqual(wait(100000), 1)
        self.assertTrue(30000 <= now[0] - began <= 30300)
        began = now[0]
        self.gpu.blank = lambda: False                              # A signal that never moves.
        self.assertEqual(wait(50000), 0)
        self.assertTrue(50000 <= now[0] - began <= 50300)
        self.assertEqual(self.lib.xo_gpu_wait_blank(None, 50000), 0)
        self.assertEqual(self.gpu.writes, [])

    def test_refusals(self):
        self.lib.xo_gpu_count_start(None, 0, 0)
        self.lib.xo_gpu_count_sample(None, 0, 0)
        self.assertEqual(self.lib.xo_gpu_count_rate(None, HZ), 0)
        self.assertEqual(self.lib.xo_gpu_count_blank_share(None), 0)
        count = Count()
        self.lib.xo_gpu_count_start(ctypes.byref(count), 0, 5)
        self.assertEqual(self.lib.xo_gpu_count_blank_share(ctypes.byref(count)), 0)     # Nothing watched yet.
        _, _, count = self.watch(60)
        self.assertEqual(self.lib.xo_gpu_count_rate(ctypes.byref(count), 0xffffffff), 0)  # A clock too fast to compute with.


if __name__ == "__main__":
    unittest.main()

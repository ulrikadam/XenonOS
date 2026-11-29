"""Execute the real ticker logic on Windows x64 with a simulated time base.
Does not read the PowerPC time base or test Xbox hardware.
"""
import ctypes
import os
from pathlib import Path
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig

HZ = 49875000
STALL = 4000000


class Ticker(ctypes.Structure):
    _fields_ = [(n, ctypes.c_uint32) for n in
                ("last_tick", "previous", "stalled", "count", "fallback")]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class TickerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        zig = find_zig()
        out = ROOT / "build/host-tests"
        out.mkdir(parents=True, exist_ok=True)
        obj, dll = out / "ticker.obj", out / "ticker.dll"
        subprocess.run([zig, "clang", "--target=x86_64-pc-windows-msvc", "-ffreestanding",
                        "-fno-builtin", "-fno-stack-protector", "-nostdinc", "-std=c11",
                        "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT / "include"),
                        "-c", str(ROOT / "kernel/ticker.c"), "-o", str(obj)], check=True)
        subprocess.run([zig, "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64",
                        "/out:" + str(dll), "/export:xo_ticker_init", "/export:xo_ticker_step",
                        "/export:xo_ticker_run_stalled", str(obj)], check=True)
        cls.lib = ctypes.CDLL(str(dll))
        cls.lib.xo_ticker_init.argtypes = [ctypes.POINTER(Ticker), ctypes.c_uint32]
        cls.lib.xo_ticker_init.restype = None
        cls.lib.xo_ticker_step.argtypes = [ctypes.POINTER(Ticker), ctypes.c_uint32]
        cls.lib.xo_ticker_step.restype = ctypes.c_uint32
        cls.lib.xo_ticker_run_stalled.argtypes = [ctypes.POINTER(Ticker), ctypes.c_uint32,
                                                  ctypes.c_uint32]
        cls.lib.xo_ticker_run_stalled.restype = ctypes.c_uint32

    def start(self, timebase=0):
        t = Ticker(1, 2, 3, 4, 5)
        self.lib.xo_ticker_init(ctypes.byref(t), timebase)
        self.assertEqual((t.last_tick, t.previous, t.stalled, t.count, t.fallback),
                         (timebase, timebase, 0, 0, 0))
        return t

    def step(self, t, timebase):
        return self.lib.xo_ticker_step(ctypes.byref(t), timebase & 0xffffffff)

    def test_one_second_boundary(self):
        t = self.start(1000)
        self.assertEqual(self.step(t, 1000 + HZ - 1), 0)
        self.assertEqual(t.count, 0)
        self.assertEqual(self.step(t, 1000 + HZ), 1)
        self.assertEqual(t.count, 1)
        self.assertEqual(self.step(t, 1000 + HZ + 1), 0)

    def test_ten_minutes_across_wraps(self):
        # 600 s is about seven wraps of the 32-bit time base.
        start = 0xfff00000
        t = self.start(start)
        ticks, now, increment = 0, start, HZ // 7 + 13
        while now - start < 600 * HZ:
            now += increment
            ticks += self.step(t, now)
        self.assertEqual(ticks, (now - start) // HZ)
        self.assertEqual(t.count, ticks)
        self.assertEqual(t.fallback, 0)

    def test_late_step_catches_up_without_losing_seconds(self):
        t = self.start(0)
        self.assertEqual(self.step(t, 3 * HZ + 5), 1)
        self.assertEqual(self.step(t, 3 * HZ + 6), 1)
        self.assertEqual(self.step(t, 3 * HZ + 7), 1)
        self.assertEqual(self.step(t, 3 * HZ + 8), 0)
        self.assertEqual(t.count, 3)

    def test_backward_glitch_does_not_burst(self):
        t = self.start(10 * HZ)
        self.assertEqual(self.step(t, 11 * HZ + 3), 1)
        # Readings earlier than the last tick (including a transient zero).
        for glitch in (11 * HZ - 1, 10 * HZ, 5, 0):
            self.assertEqual(self.step(t, glitch), 0)
        self.assertEqual(t.count, 1)
        self.assertEqual(self.step(t, 12 * HZ - 1), 0)
        self.assertEqual(self.step(t, 12 * HZ), 1)
        self.assertEqual((t.count, t.fallback), (2, 0))

    def test_occasional_identical_reading_is_not_a_stall(self):
        t = self.start(50)
        for _ in range(1000):
            self.assertEqual(self.step(t, 50), 0)
        self.assertEqual(self.step(t, 51), 0)
        self.assertEqual((t.stalled, t.fallback), (0, 0))

    def test_stopped_timebase_switches_to_loop_periods(self):
        t = self.start(77)
        run = self.lib.xo_ticker_run_stalled
        self.assertEqual(run(ctypes.byref(t), 77, STALL - 1), 0)
        self.assertEqual((t.fallback, t.count), (0, 0))
        # Entering the fallback asks for a redraw without inventing a tick.
        self.assertEqual(self.step(t, 77), 1)
        self.assertEqual((t.fallback, t.count), (1, 0))
        self.assertEqual(run(ctypes.byref(t), 77, STALL - 1), 0)
        self.assertEqual(self.step(t, 77), 1)
        self.assertEqual((t.fallback, t.count), (1, 1))
        # Sticky: a time base that moves again does not change the unit shown.
        self.assertEqual(run(ctypes.byref(t), 77 + 5 * HZ, STALL), 1)
        self.assertEqual((t.fallback, t.count), (1, 2))


if __name__ == "__main__":
    unittest.main()

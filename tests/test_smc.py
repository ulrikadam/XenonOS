"""The system management controller, read only: its clock and what it says
by itself (kernel/smc.c), on Windows x64 against the simulated port.

The simulated controller answers as libxenon's driver expects. That a real
console's clock counts from 15 November 2001 is libxenon's word, not
something observed here.
"""
import ctypes
import datetime
import os
import random
import unittest

from native_video import DELAY_HOOK, READ_HOOK, WRITE_HOOK, load_renderer
from usb_sim import SMC, Simulator

BASE = 1005782400                                   # 15 November 2001, 0 h UTC.
OTHER, POWER, REMOTE, TRAY = range(4)


class Date(ctypes.Structure):
    _fields_ = [(name, ctypes.c_uint32) for name in ("year", "month", "day", "hour", "minute", "second", "weekday")]


class Event(ctypes.Structure):
    _fields_ = [(name, ctypes.c_uint32) for name in ("kind", "code", "first", "second")]


@unittest.skipUnless(os.name == "nt", "native harness currently targets Windows x64")
class ClockTests(unittest.TestCase):
    def setUp(self):
        self.lib = load_renderer()
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write), DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        self.smc = self.sim.devices[SMC]
        while self.lib.xo_smc_event(ctypes.byref(Event())): pass

    def clock(self):
        seconds, milliseconds = ctypes.c_uint32(111), ctypes.c_uint32(222)
        code = self.lib.xo_smc_clock(ctypes.byref(seconds), ctypes.byref(milliseconds))
        return code, seconds.value, milliseconds.value

    def date(self, seconds):
        date = Date()
        self.lib.xo_date_from_seconds(seconds, ctypes.byref(date))
        return (date.year, date.month, date.day, date.hour, date.minute, date.second, date.weekday)

    def test_the_question_is_message_four_and_nothing_else(self):
        self.smc.clock = 1234567
        self.assertEqual(self.clock(), (0, 1234, 567))
        self.assertEqual(self.smc.asked, [0x04])
        self.assertEqual([(a - SMC, v) for a, v, _ in self.sim.writes],
                         [(0x84, 4), (0x80, 0x00000004), (0x80, 0), (0x80, 0), (0x80, 0), (0x84, 0),
                          (0x94, 4), (0x94, 0)])

    def test_forty_bits_of_milliseconds(self):
        rng = random.Random(4)
        values = [0, 999, 1000, 0xffffffff, 0x100000000, 0x100000000 + 703, 0xffffffffff,
                  (datetime.datetime(2026, 11, 30, 21, 41, 7, tzinfo=datetime.timezone.utc).timestamp() - BASE) * 1000]
        values += [rng.randrange(1 << 40) for _ in range(300)]
        for value in values:
            value = int(value)
            self.smc.clock = value
            self.assertEqual(self.clock(), (0, value // 1000, value % 1000), hex(value))

    def test_no_answer_and_not_ready(self):
        self.assertEqual(self.clock(), (2, 111, 222))               # Never answers: nothing written.
        self.smc.ready = False
        self.assertEqual(self.clock()[0], 1)
        self.smc.ready, self.smc.clock = True, 5000
        self.assertEqual(self.lib.xo_smc_clock(None, None), 2)
        self.assertEqual(self.smc.asked, [0x04])                    # The refused call asked nothing.

    def test_dates_match_the_calendar(self):
        rng = random.Random(1970)
        moments = [0, 86399, 86400, BASE, 951782400, 951868800, 1709164800, 4107542400, 0xffffffff]
        moments += [rng.randrange(1 << 32) for _ in range(2000)]
        for seconds in moments:
            real = datetime.datetime.fromtimestamp(seconds, datetime.timezone.utc)
            expected = (real.year, real.month, real.day, real.hour, real.minute, real.second,
                        (real.weekday() + 1) % 7)                   # Sunday is 0 here.
            self.assertEqual(self.date(seconds), expected, seconds)
        self.assertEqual(self.date(BASE)[:3], (2001, 11, 15))
        self.lib.xo_date_from_seconds(0, None)                      # Refused quietly.

    def test_the_clock_of_a_console(self):
        """From the controller's answer to a date."""
        moment = datetime.datetime(2026, 11, 30, 21, 41, 7, 250000, tzinfo=datetime.timezone.utc)
        self.smc.clock = round((moment.timestamp() - BASE) * 1000)
        code, seconds, milliseconds = self.clock()
        self.assertEqual((code, milliseconds), (0, 250))
        self.assertEqual(self.date(seconds + BASE), (2026, 11, 30, 21, 41, 7, 1))   # A Monday.


@unittest.skipUnless(os.name == "nt", "native harness currently targets Windows x64")
class EventTests(unittest.TestCase):
    def setUp(self):
        self.lib = load_renderer()
        self.sim = Simulator(self.lib.xo_test_pool())
        self.hooks = (READ_HOOK(self.sim.read), WRITE_HOOK(self.sim.write), DELAY_HOOK(self.sim.delay))
        self.lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in self.hooks))
        self.smc = self.sim.devices[SMC]
        while self.lib.xo_smc_event(ctypes.byref(Event())): pass
        self.lost = self.lib.xo_smc_events_lost()

    def events(self):
        found, event = [], Event()
        while self.lib.xo_smc_event(ctypes.byref(event)):
            found.append((event.kind, event.code, event.first, event.second))
        return found

    @staticmethod
    def said(code, first=0, second=0):
        return bytes([0x83, code, first, second]) + bytes(12)

    def test_the_kinds_libxenon_knows(self):
        self.smc.inbox = [self.said(0x11), self.said(0x23, 0, 0x1e), self.said(0x62)]
        self.lib.xo_smc_poll()
        self.assertEqual(self.events(), [(POWER, 0x11, 0, 0), (REMOTE, 0x23, 0, 0x1e), (TRAY, 0x62, 0, 0)])
        self.assertEqual(self.events(), [])
        self.assertEqual(self.lib.xo_smc_event(None), 0)
        for code, kind in ((0x20, POWER), (0x60, TRAY), (0x65, TRAY), (0x66, OTHER), (0x5f, OTHER), (0x01, OTHER),
                           (0x22, OTHER), (0x24, OTHER), (0x12, OTHER)):
            self.smc.inbox = [self.said(code, 7, 9)]
            self.lib.xo_smc_poll()
            self.assertEqual(self.events(), [(kind, code, 7, 9)])

    def test_listening_writes_nothing_but_the_acknowledgement(self):
        self.smc.inbox = [self.said(0x23, 0, 0x22)]
        self.lib.xo_smc_poll()
        self.assertEqual([(a - SMC, v) for a, v, _ in self.sim.writes], [(0x94, 4), (0x94, 0)])
        self.assertEqual(self.smc.asked, [])                        # Nothing was sent to the controller.
        self.sim.writes.clear()
        self.lib.xo_smc_poll()                                      # Nothing waiting: nothing touched.
        self.assertEqual(self.sim.writes, [])

    def test_a_few_at_a_time_and_in_order(self):
        self.smc.inbox = [self.said(0x23, 0, key) for key in range(10)]
        self.lib.xo_smc_poll()
        self.assertEqual(len(self.smc.inbox), 6)                    # Four taken at each look.
        for _ in range(3): self.lib.xo_smc_poll()
        self.assertEqual([event[3] for event in self.events()], list(range(10)))

    def test_messages_met_while_asking_are_kept(self):
        """Until M44 a button pressed just before a question was thrown away."""
        self.smc.sensors = [70 * 256, 60 * 256, 50 * 256, 40 * 256]
        self.smc.inbox = [self.said(0x11), self.said(0x23, 0, 0x1f)]
        out = (ctypes.c_uint32 * 4)()
        self.assertEqual(self.lib.xo_smc_sensors(out), 0)
        self.assertEqual(self.events(), [(POWER, 0x11, 0, 0), (REMOTE, 0x23, 0, 0x1f)])
        # An answer nobody waits for is not an event.
        self.smc.inbox = [b"\x07" + bytes(15), self.said(0x64)]
        self.lib.xo_smc_poll()
        self.assertEqual(self.events(), [(TRAY, 0x64, 0, 0)])

    def test_sixteen_wait_at_most(self):
        for round_ in range(6):
            self.smc.inbox = [self.said(0x23, 0, round_ * 4 + index) for index in range(4)]
            self.lib.xo_smc_poll()
        self.assertEqual(self.lib.xo_smc_events_lost() - self.lost, 8)
        self.assertEqual([event[3] for event in self.events()], list(range(16)))    # The oldest are the ones kept.


if __name__ == "__main__":
    unittest.main()

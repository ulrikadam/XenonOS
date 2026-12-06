"""What the loader left (M113, kernel/leftover.c): read once at power-on,
written to the journal, nothing written anywhere. Run on Windows x64: the
places read (only those libxenon itself reads), no write, and the reading
of XeLL's values; then the form of kernel/main.c (once, at power-on, the
time bases read by each thread into its own word, no network address).

Nothing here was observed on a console.
"""
import ctypes
import os
import re
import unittest

from native_video import ROOT, load_renderer, READ_HOOK, WRITE_HOOK, DELAY_HOOK

PLACES = [0x00061188, 0xd0110060, 0xd0110080, 0xea001318, 0xd0108060, 0xd0108080, 0xea001218,
          0xea001020, 0xea001034, 0xea001038,
          # V1.11.0, the sound's lead: the audio controller's words libxenon or Linux read, the bridge's line 12.
          0xea001600, 0xea001604, 0xea001608, 0xea001614, 0xea001618, 0xea000040]
XELL = {0x00061188: 0x1, 0xd0110060: 0x00112400, 0xd0110080: 0x407231be, 0xea001318: 0x12345670,
        0xd0108060: 0x00112400, 0xd0108080: 0x407231be, 0xea001218: 0x00000000,
        0xea001020: 0x0000f300, 0xea001034: 0x00011000, 0xea001038: 0x00001000}
_kept = []


class Leftover(ctypes.Structure):
    _fields_ = [(name, ctypes.c_uint32) for name in ("speed", "hdd_config", "hdd_timing", "hdd_control", "dvd_config",
                                                     "dvd_timing", "dvd_control", "gpio_enable", "gpio_out",
                                                     "gpio_other")] + [("sound", ctypes.c_uint32 * 5),
                                                                       ("sound_line", ctypes.c_uint32)]


def read_with(lib, values):
    reads, writes = [], []

    def read(address):
        reads.append(address)
        return values.get(address, 0xdeadbeef)

    def write(address, value):
        writes.append((address, value))
    hooks = (READ_HOOK(read), WRITE_HOOK(write), DELAY_HOOK(lambda ms: None))
    _kept.append(hooks)
    lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in hooks))
    out = Leftover()
    lib.xo_leftover_read(ctypes.byref(out))
    return out, reads, writes


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class LeftoverTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def test_only_libxenons_places_and_no_write(self):
        out, reads, writes = read_with(self.lib, XELL)
        self.assertEqual(reads, PLACES)
        self.assertEqual(writes, [])
        self.assertEqual((out.speed, out.hdd_config, out.dvd_timing, out.gpio_other), (1, 0x00112400, 0x407231be, 0x1000))

    def test_as_xell(self):
        out, _, _ = read_with(self.lib, XELL)
        self.assertEqual(self.lib.xo_leftover_as_xell(ctypes.byref(out)), 0xf)
        for address, value, bit in ((0x00061188, 0x2, 1), (0x00061188, 0x9, 0), (0xd0110060, 0x0, 2),
                                    (0xea001318, 0x1, 2), (0xd0108080, 0x0, 4), (0xea001218, 0xf, 4),
                                    (0xea001034, 0xefff, 8), (0xea001020, 0x0, 8)):
            out, _, _ = read_with(self.lib, {**XELL, address: value})
            seen = self.lib.xo_leftover_as_xell(ctypes.byref(out))
            if bit:
                self.assertEqual(seen, 0xf & ~bit, hex(address))
            else:
                self.assertEqual(seen, 0xf, hex(address))       # 9 & 7 = 1: still full speed.
        self.assertEqual(self.lib.xo_leftover_as_xell(None), 0)


class FormTests(unittest.TestCase):
    def setUp(self):
        self.main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
        self.leftover = (ROOT / "kernel/leftover.c").read_text(encoding="utf-8")

    def test_nothing_written(self):
        self.assertEqual(re.findall(r"xo_mmio_write\w*\(", self.leftover), [])
        self.assertEqual(len(re.findall(r"xo_mmio_read\w*\(", self.leftover)), 12)    # V1.11.0: the sound, line 12.

    def test_once_at_power_on(self):
        self.assertEqual(self.main.count("leftover_log();"), 1)
        self.assertIn("    copies_start();                         /* Faults already end on the report screen. */\n"
                      "    boot_screen_show(5);\n"                  # M122: the start-up screen's bar.
                      "    leftover_log();", self.main)
        self.assertEqual(self.main.count("xo_leftover_read("), 1)
        # M119: read first, before anything is prepared at power-on; logged later.
        boot = self.main[self.main.index("void kernel_main(u32 dtb, u32 entry, u32 pir) {"):]
        self.assertLess(boot.index("    xo_leftover_read(&leftover_seen);"), boot.index("    smc_preinit();"))
        body = self.main[self.main.index("static void leftover_log(void) {"):]
        body = body[:body.index("\n}\n")]
        for word in ("xo_enet_mac", "mac[", "MAC"):              # M115: what was found, never the address.
            self.assertNotIn(word, body)
        self.assertIn("    u32 found = xo_enet_found();", body)
        job = self.main[self.main.index("static u32 leftover_tb_job(void *argument) {"):]
        job = job[:job.index("\n}\n")]
        self.assertIn("    *(volatile u32 *)argument = timebase_low();     /* Its own memory only. */", job)
        self.assertEqual(job.count("="), 1)


if __name__ == "__main__":
    unittest.main()

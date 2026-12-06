"""V1.9.1 (M139), on Windows x64: the correction of what V1.9.0 showed on
the console ("Oui, cherche", then "ok pour tout", 6 December 2026).

- The ordinary USB controllers never interrupted: every transfer
  descriptor said "never raise an interrupt" (delay-interrupt 7). The
  kernel's say 1 now, libxenon's own value (drivers/usb/ohci.c); the small
  loader keeps 7, its code unchanged.
- The screen's blank gave nothing in its tenth of a second: what the chip
  says meanwhile is read (0x6534 whole, as libxenon reads it) and logged,
  with the PCI command and state of its block and of the two ordinary
  controllers' blocks (read only; the kernel already reads those blocks).

Nothing here was seen on a console: the journal will say whether the
ordinary controllers interrupt now, and what the chip shows.
"""
import ctypes
import os
import re
import unittest
from pathlib import Path

from native_video import DELAY_HOOK, READ_HOOK, WRITE_HOOK, load_renderer
from usb_sim import GPU, Simulator

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
USB = (ROOT / "kernel/usb.c").read_text(encoding="utf-8")


def function(text, head):
    start = text.index(head)
    return text[start:text.index("\n}\n", start) + 2]


class DescriptorTests(unittest.TestCase):
    def test_libxenons_delay_in_the_kernel_the_old_one_in_the_loader(self):
        self.assertIn("#ifndef XO_IN_LOADER\n#define TD_FRESH 0xf0200000u\n#else\n#define TD_FRESH 0xf0e00000u\n#endif", USB)
        self.assertEqual((0xf0200000 >> 21) & 7, 1)                     # V_OHCI_TD_DI(1), as libxenon.
        self.assertEqual((0xf0e00000 >> 21) & 7, 7)
        self.assertEqual(0xf0200000 >> 28, 15)                          # Not accessed yet, as before.
        self.assertEqual(USB.count("#define TD_FRESH"), 2)

    def test_every_descriptor_is_made_from_it(self):
        """One place makes a transfer descriptor's word 0; no other word with a delay is written."""
        self.assertEqual(USB.count("TD_FRESH |"), 1)
        self.assertIn("    put32(td, TD_FRESH | flags);", USB)
        self.assertEqual(re.findall(r"0xf0[0-9a-f]{6}u", USB), ["0xf0200000u", "0xf0e00000u"])


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ScreenReadTests(unittest.TestCase):
    def test_the_whole_register_read_only(self):
        lib = load_renderer()
        sim = Simulator(lib.xo_test_pool())
        hooks = (READ_HOOK(sim.read), WRITE_HOOK(sim.write), DELAY_HOOK(sim.delay))
        lib.xo_test_set_hooks(*(ctypes.cast(h, ctypes.c_void_p) for h in hooks))
        gpu = sim.devices[GPU]
        del gpu.writes[:]
        del gpu.reads[:]
        gpu.blank = lambda: True
        self.assertEqual(lib.xo_gpu_blank_status(), 0x00020efd | 0x1000)
        gpu.blank = lambda: False
        self.assertEqual(lib.xo_gpu_blank_status(), 0x00020efd)
        self.assertEqual((gpu.reads, gpu.writes), ([0x534, 0x534], []))


class FormTests(unittest.TestCase):
    def test_the_screens_check_reads_and_logs_writing_nothing_new(self):
        join = function(MAIN, "static void devices_join(void) {")
        self.assertIn("u32 state = xo_gpu_blank_status();", join)
        for text in ("occurred += state & 1u;", "raised += state >> 16 & 1u;", "inside += state >> 12 & 1u;",
                     "xo_mmio_read32le(DEVICE_PCI_GPU)"):
            self.assertIn(text, join)
        self.assertNotIn("xo_mmio_write", join)
        self.assertLess(join.index("u32 state = xo_gpu_blank_status();"), join.index("smcserve_turn();"))
        device = function(MAIN, "static void device_join(u32 which) {")
        self.assertLess(device.index("devices.screen_before = xo_gpu_blank_status();"), device.index("device_clear(which);"))

    def test_only_the_announced_pci_words(self):
        places = sorted(set(re.findall(r"#define DEVICE_PCI_\w+ (0x[0-9a-f]+)u", MAIN)))
        self.assertEqual(places, ["0xd0010004", "0xd0120004", "0xd0128004"])
        hardware = (ROOT / "kernel/hardware.c").read_text(encoding="utf-8")
        for block in ("0xd0010000u", "0xd0120000u", "0xd0128000u"):  # Blocks the inventory already reads.
            self.assertIn(block, hardware)
        for line in re.findall(r'put\(text, 0, "([^"]*)"\)', function(MAIN, "static void devices_join(void) {")):
            self.assertLess(len("APPAREILS : ECRAN, " + line), 40)
        # The longest line: "APPAREILS : ECRAN, AVANT 00000000, BIT0 100 BIT16 100 RETOUR 100 SUR 100, PCI 00000000".
        self.assertLess(len("APPAREILS : ECRAN, AVANT 00000000, BIT0 100 BIT16 100 RETOUR 100 SUR 100, PCI 00000000"), 100)


if __name__ == "__main__":
    unittest.main()

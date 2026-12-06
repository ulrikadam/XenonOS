"""V1.10.0 (M140), on Windows x64: "on fait la mémoire", and "écris déjà
dans l'os une batterie de test pour la 1080" (6 December 2026).

- The memory: the distributor ends at 0x1E000000 (32 MiB more, never seen
  changed since M126), the memory test goes as far; the interface's orders
  are borrowed from it, to make room in the kernel's window.
- The 1080's trials: the EDID libxenon reads at power-on, read by
  kernel/edid.c (the public VESA and CEA-861 standards), with damaged
  ones; the rest of the battery (kernel/main.c, not built for the PC) by its
  form: it never writes to a device and never changes the screen.

The EDIDs here are made up from the standards; nothing was seen on a
console.
"""
import ctypes
import os
import random
import re
import unittest
from pathlib import Path

from native_video import load_renderer
from test_hdmi_sound import trial
from test_hdd_write import action_number
from xenos_model import edid_block

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")


class Modes(ctypes.Structure):
    """struct xo_edid_modes of include/edid.h."""
    _fields_ = [(name, ctypes.c_uint32) for name in (
        "blocks", "digital", "pref_width", "pref_height", "pref_hz", "pref_interlaced", "max_mhz",
        "p1080_60", "p1080_50", "p1080_24", "i1080", "p720", "timings", "codes")]


def dtd(clock, width, hblank, height, vblank, interlaced=False):
    """A detailed timing of the E-EDID standard; `clock` in 10 kHz."""
    d = bytearray(18)
    d[0:2] = clock.to_bytes(2, "little")
    d[2], d[3], d[4] = width & 0xff, hblank & 0xff, (width >> 8) << 4 | hblank >> 8
    d[5], d[6], d[7] = height & 0xff, vblank & 0xff, (height >> 8) << 4 | vblank >> 8
    d[17] = 0x80 if interlaced else 0x18
    return bytes(d)


P1080_60 = dtd(14850, 1920, 280, 1080, 45)
P1080_50 = dtd(14850, 1920, 720, 1080, 45)
P720_60 = dtd(7425, 1280, 370, 720, 30)
I1080_60 = dtd(7425, 1920, 280, 540, 22, interlaced=True)


def ranges(mhz):
    d = bytearray(18)
    d[3], d[9] = 0xfd, mhz // 10
    return bytes(d)


def sealed(block):
    block = bytearray(block)
    block[127] = (-sum(block[:127])) & 0xff
    return bytes(block)


def base(descriptors, extensions=0, digital=True):
    block = bytearray(edid_block())
    block[20] = 0x80 if digital else 0
    for k, d in enumerate(descriptors[:4]):
        block[54 + 18 * k:72 + 18 * k] = d
    block[126] = extensions
    return sealed(block)


def cea(vics, timings=(), hdmi=True):
    block = bytearray(128)
    block[0], block[1] = 0x02, 3
    data = bytes([0x40 | len(vics)] + list(vics))
    if hdmi:
        data += bytes([0x65, 0x03, 0x0c, 0x00, 0x10, 0x00])
    block[4:4 + len(data)] = data
    block[2] = 4 + len(data)
    at = block[2]
    for t in timings:
        block[at:at + 18] = t
        at += 18
    return sealed(block)


FULL_HD = base([P1080_60, ranges(150)], 1) + cea([16 | 0x80, 31, 4, 19, 5, 20], [P720_60])


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class EdidTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def read(self, data, room=None):
        modes = Modes()
        code = self.lib.xo_edid_read(data, len(data) if room is None else room, ctypes.byref(modes))
        return code, modes

    def test_a_full_hd_television(self):
        code, m = self.read(FULL_HD)
        self.assertEqual(code, 0)
        self.assertEqual((m.blocks, m.digital, m.pref_width, m.pref_height, m.pref_hz, m.pref_interlaced, m.max_mhz),
                         (2, 1, 1920, 1080, 60, 0, 150))
        self.assertEqual((m.p1080_60, m.p1080_50, m.p1080_24, m.i1080, m.p720), (1, 1, 0, 1, 1))
        self.assertEqual((m.timings, m.codes), (2, 6))

    def test_a_set_of_720_lines_only(self):
        code, m = self.read(base([P720_60, I1080_60]))
        self.assertEqual(code, 0)
        self.assertEqual((m.pref_width, m.pref_height, m.pref_hz), (1280, 720, 60))
        self.assertEqual((m.p1080_60, m.p1080_50, m.i1080, m.p720), (0, 0, 1, 1))   # 1080i, from its own timing.

    def test_a_monitor_that_says_1080_by_its_timings_alone(self):
        code, m = self.read(base([P1080_50, P1080_60], digital=False))
        self.assertEqual(code, 0)
        self.assertEqual((m.digital, m.pref_hz, m.p1080_50, m.p1080_60, m.codes), (0, 50, 1, 1, 0))

    def test_damaged_descriptions(self):
        good = bytearray(FULL_HD)
        self.assertEqual(self.read(bytes(good[:127]))[0], 1)                       # Short.
        self.assertEqual(self.read(b"")[0], 1)
        wrong = bytearray(good)
        wrong[0] = 1
        self.assertEqual(self.read(bytes(wrong))[0], 2)                            # Not an EDID.
        wrong = bytearray(good)
        wrong[60] ^= 1
        self.assertEqual(self.read(bytes(wrong))[0], 3)                            # Its sum.
        wrong = bytearray(good[:128])
        wrong[18] = 2
        self.assertEqual(self.read(sealed(wrong))[0], 4)                           # Version 2.
        wrong = bytearray(good)
        wrong[200] ^= 1                                                            # A damaged extension says nothing.
        code, m = self.read(bytes(wrong))
        self.assertEqual((code, m.blocks, m.codes, m.p1080_50), (0, 1, 0, 0))
        code, m = self.read(bytes(good[:128]))                                     # One extension said, none read.
        self.assertEqual((code, m.blocks), (0, 1))
        for offset in (0, 1, 2, 3, 128, 200, 255):                                 # Where the timings would start.
            ext = bytearray(good[128:])
            ext[2] = offset & 0xff
            code, m = self.read(bytes(good[:128]) + sealed(ext))
            self.assertEqual(code, 0, offset)
            if offset < 4 or offset > 127:
                self.assertEqual(m.codes, 0, offset)
        ext = bytearray(good[128:])
        ext[4] = 0x40 | 31                                                         # A block longer than the collection.
        code, m = self.read(bytes(good[:128]) + sealed(ext))
        self.assertEqual((code, m.codes), (0, 0))

    def test_any_bytes_at_all(self):
        rng = random.Random(1080)
        for _ in range(3000):
            blocks = rng.randrange(1, 6)
            data = bytearray(rng.randbytes(128 * blocks))
            data[0:8] = b"\x00\xff\xff\xff\xff\xff\xff\x00"
            data[18] = 1
            data[0:128] = sealed(data[0:128])
            for k in range(1, blocks):
                if rng.random() < 0.7:
                    data[128 * k] = 2
                    data[128 * k:128 * k + 128] = sealed(data[128 * k:128 * k + 128])
            code, m = self.read(bytes(data))
            self.assertEqual(code, 0)
            self.assertLessEqual(m.blocks, blocks)
            self.assertLessEqual(m.timings, 4 + 7 * (blocks - 1))
            self.assertLessEqual(m.codes, 123 * (blocks - 1))

    def test_what_libxenon_read_at_power_on_is_what_the_battery_reads(self):
        code, report, sent = trial(self.lib, edid=FULL_HD)                   # The HDMI sound's preparation.
        self.assertEqual(report.monitor, 1)
        room = ctypes.c_uint32()
        at = self.lib.xo_xenos_edid(ctypes.byref(room))
        self.assertTrue(at)
        self.assertEqual(room.value, 640)
        self.assertEqual(ctypes.string_at(at, len(FULL_HD)), FULL_HD)
        modes = Modes()
        self.assertEqual(self.lib.xo_edid_read(ctypes.cast(at, ctypes.c_char_p), room.value, ctypes.byref(modes)), 0)
        self.assertEqual((modes.p1080_60, modes.p720, modes.blocks), (1, 1, 2))


def function_of(text, head):
    start = text.index(head)
    return text[start:text.index("\n}\n", start) + 2]


def block(head):
    start = MAIN.index(head)
    return MAIN[start:MAIN.index("\n}\n", start) + 2]


class BatteryFormTests(unittest.TestCase):
    def setUp(self):
        start = MAIN.index("/* V1.10.0 (the user's request of 6 December 2026: \"écris déjà dans l'os")
        self.hd = MAIN[start:MAIN.index("/* V1.12.0 (the user's decision of 6 December 2026, \"Oui, \u00e9cris l'essai\")")]

    def test_it_never_writes_to_a_device_nor_changes_the_screen(self):
        for word in ("xo_mmio_write", "xo_smc_", "xo_gpu_", "xo_xe_", "xenos_init", "video_prepare", "xo_spread_",
                     "BRIDGE", "IRQ_"):
            self.assertNotIn(word, self.hd, word)
        self.assertIn("xo_xenos_edid(&bytes)", self.hd)
        self.assertIn("xo_edid_read(edid, bytes, &hd.tv)", self.hd)

    def test_from_the_workshop_only_its_memory_given_back(self):
        boot = function_of(MAIN, "void kernel_main(")
        self.assertNotIn("hd_trial", boot[:boot.index("    for (;;) {")])         # Never before the loop: from its page.
        self.assertIn("            hd_trial();                         /* V1.10.0: Réglages › Atelier. */", MAIN)
        self.assertIn("} else if (action == XO_ACTION_HD_TRIAL) {\n#ifndef XO_CRASH_TEST\n            hd_try.from_settings = 0;", MAIN)   # V1.14.0: then hd_trial().
        trial_ = block("static void hd_trial(void) {")
        self.assertLess(trial_.index("if (programs_open()) {"), trial_.index("xo_heap_take(HD_BYTES, XO_OWNER_KERNEL)"))
        self.assertEqual(trial_.count("xo_heap_take("), trial_.count("xo_heap_give("))
        self.assertLess(trial_.index("loop.working++;"), trial_.index("hd_draw_us("))
        self.assertLess(trial_.rindex("hd_draw_us("), trial_.index("loop.working--;"))
        menu = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
        self.assertIn('{"LE 1080 (ESSAIS, L\'ECRAN NE CHANGE PAS)", ', menu)
        self.assertIn("    case DO_HD:\n        menu.screen = XO_MENU_HD;", menu)
        self.assertGreater(action_number("XO_ACTION_HD_TRIAL"), action_number("XO_ACTION_DEVICE_IRQ"))

    def test_the_journal_lines_fit(self):
        for text in re.findall(r'"(1080 : [^"]*)"', self.hd):
            self.assertLess(len(text) + 30, 100, text)
        self.assertNotRegex(self.hd, r"put_hex\(line, n, edid")            # Never the set's own bytes.

    def test_the_sums_of_the_battery(self):
        self.assertIn("#define HD_ROWS ((HD_HEIGHT + 31u) & ~31u)", self.hd)
        self.assertEqual((1920 * 4 * ((1080 + 31) & ~31) + 0xfffff) >> 20, 8)
        self.assertLessEqual(1920 * 4 * 1080, 10 << 20)                  # The chip's 10 MiB hold it.


class MemoryFormTests(unittest.TestCase):
    def test_the_distributor_ends_below_the_screen(self):
        zones = (ROOT / "include/zones.h").read_text(encoding="utf-8")
        self.assertIn("#define XO_HEAP_END 0x1e000000u", zones)
        self.assertIn("#define XO_RAM_TEST_END 0x1e000000u", MAIN)
        self.assertIn('{XO_RAM_TEST_END, XO_MEMORY_BYTES - XO_RAM_TEST_END, XO_ZONE_KEPT, "LAISSEE A XELL ET A L\'ECRAN"}', MAIN)
        video = (ROOT / "kernel/video.c").read_text(encoding="utf-8")
        self.assertIn("if (base != 0x1e000000u) return 0;", video)       # The screen is always above it.
        self.assertEqual((0x1E000000 - 0x01E00000) >> 20, 450)
        user = (ROOT / "kernel/user.c").read_text(encoding="utf-8")
        self.assertIn("_Static_assert(XO_HEAP_END + XO_USER_HEAP_SHIFT <= XO_VM_USER_END", user)   # Programs see it all.

    def test_the_interfaces_orders_borrowed(self):
        self.assertIn("static struct xo_paint_list *ui_list;", MAIN)
        draw = block("static void ui_draw(u32 now) {")
        self.assertLess(draw.index("ui_list = (struct xo_paint_list *)xo_heap_take("), draw.index("ui.on = 1;"))
        self.assertIn("if (!ui_list) return;", draw)


if __name__ == "__main__":
    unittest.main()

"""V1.85.0 (the user's "Libérer de la place", 23 December 2026): the large letters and three sizes of pictograms
are in APP\\INTERFACE.DAT, no longer in the kernel.

- scripts/make_ui_assets.py writes kernel/ui_assets.c and interface/INTERFACE.DAT together, byte for byte as
  committed; the moved arrays are the very ones the kernel held before;
- kernel/ui_file.c takes the file only when its length, SHA-256 and every place match, and turns its u32 arrays
  to the processor's order; until then (and when refused) the body's letters and the tiny pictograms are used;
- the kernel reads it once the key is read, before the language and the theme, and logs what it did;
- the start-up screen's name keeps its own letters in the kernel; the file goes to the key with APP.
"""
import ctypes
import hashlib
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
sys.path.insert(0, str(ROOT / "tests"))
import ui_arrays  # noqa: E402

DATA = (ROOT / "interface/INTERFACE.DAT").read_bytes()
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
ASSETS = (ROOT / "kernel/ui_assets.c").read_text(encoding="utf-8")
HEADER = (ROOT / "include/ui_assets.h").read_text(encoding="utf-8")


class Font(ctypes.Structure):
    _fields_ = [("width", ctypes.c_uint32), ("height", ctypes.c_uint32), ("baseline", ctypes.c_uint32),
                ("glyphs", ctypes.c_void_p), ("advance", ctypes.c_void_p), ("slot", ctypes.c_void_p),
                ("box", ctypes.c_void_p), ("offset", ctypes.c_void_p)]


class Icons(ctypes.Structure):
    _fields_ = [("size", ctypes.c_uint32), ("count", ctypes.c_uint32), ("data", ctypes.c_void_p),
                ("slot", ctypes.c_void_p), ("box", ctypes.c_void_p), ("offset", ctypes.c_void_p)]


def build_loader(name):
    """kernel/ui_assets.c, kernel/ui_file.c and kernel/digest.c alone, for Windows x64 (a fresh copy each time)."""
    import build
    zig = build.find_zig()
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    objects = []
    for source in ("ui_assets", "ui_file", "digest"):
        obj = out / ("%s-%s.obj" % (name, source))
        subprocess.run([zig, "clang", "--target=x86_64-pc-windows-msvc", "-ffreestanding", "-fno-builtin",
                        "-fno-stack-protector", "-nostdinc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Wshadow",
                        "-Werror", "-I", str(ROOT / "include"), "-c", str(ROOT / "kernel" / (source + ".c")),
                        "-o", str(obj)], check=True)
        objects.append(str(obj))
    dll = out / ("%s.dll" % name)
    exports = ["xo_ui_assets_take", "xo_ui_assets_taken"]
    data = ["xo_font_title", "xo_font_display", "xo_font_body", "xo_icons_big", "xo_icons_small", "xo_icons_arc",
            "xo_icons_tiny"]
    subprocess.run([zig, "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64", "/out:" + str(dll),
                    *("/export:" + e for e in exports), *("/export:%s,DATA" % d for d in data), *objects], check=True)
    lib = ctypes.CDLL(str(dll))
    lib.xo_ui_assets_take.restype = ctypes.c_uint32
    lib.xo_ui_assets_take.argtypes = [ctypes.c_void_p, ctypes.c_uint32]
    lib.xo_ui_assets_taken.restype = ctypes.c_uint32
    return lib


def aligned(data, shift=0):
    buffer = (ctypes.c_uint32 * ((len(data) + shift + 7) // 4))()
    ctypes.memmove(ctypes.addressof(buffer) + shift, data, len(data))
    return buffer, ctypes.addressof(buffer) + shift


@unittest.skipUnless(os.name == "nt", "the loader is compiled for Windows x64")
class LoaderTests(unittest.TestCase):
    def test_until_read_the_body_and_the_tiny_ones_then_the_files(self):
        lib = build_loader("uifile1")
        title, body = Font.in_dll(lib, "xo_font_title"), Font.in_dll(lib, "xo_font_body")
        big, tiny = Icons.in_dll(lib, "xo_icons_big"), Icons.in_dll(lib, "xo_icons_tiny")
        self.assertEqual((title.width, title.height, title.glyphs), (body.width, body.height, body.glyphs))
        self.assertEqual((big.size, big.data), (tiny.size, tiny.data))
        keep = []

        def refused(data, shift=0, length=None):
            buffer, at = aligned(data, shift)
            keep.append(buffer)
            self.assertEqual(lib.xo_ui_assets_take(at, len(data) if length is None else length), 0)
            self.assertEqual((title.width, title.glyphs, big.size), (body.width, body.glyphs, tiny.size))

        changed = bytearray(DATA)
        changed[len(DATA) // 2] ^= 1
        refused(bytes(changed))                                     # one bit: another SHA-256
        refused(DATA[:-4])                                          # shorter
        refused(DATA + b"\0\0\0\0")                                 # longer
        refused(b"XOUI0002" + DATA[8:])                             # another version
        refused(DATA, shift=2)                                      # not on 4 bytes
        self.assertEqual(lib.xo_ui_assets_taken(), 0)

        buffer, at = aligned(DATA)
        keep.append(buffer)
        self.assertEqual(lib.xo_ui_assets_take(at, len(DATA)), 1)
        self.assertEqual(lib.xo_ui_assets_taken(), 1)
        metrics = ui_arrays.metrics()
        self.assertEqual((title.width, title.height, title.baseline), metrics["title"])
        self.assertEqual((big.size, big.count), metrics["big"][:2])
        places = {p[1]: p for p in ui_arrays.places()}
        self.assertEqual(title.glyphs, at + places["title"][5][0])
        self.assertEqual(big.data, at + places["big"][5][0])
        every = ui_arrays.arrays()
        # The offsets turned to the processor's order, the drawings untouched.
        offset = (ctypes.c_uint32 * len(every["offset_display"][1])).from_address(Font.in_dll(lib, "xo_font_display").offset)
        self.assertEqual(list(offset), every["offset_display"][1])
        glyphs = ctypes.string_at(Font.in_dll(lib, "xo_font_display").glyphs, 64)
        self.assertEqual(list(glyphs), every["glyphs_display"][1][:64])
        # Taken once: a second file is not taken.
        self.assertEqual(lib.xo_ui_assets_take(at, len(DATA)), 0)


class FileTests(unittest.TestCase):
    def test_written_with_the_kernel(self):
        self.assertEqual(DATA[:8], b"XOUI0001")
        self.assertEqual(int(re.search(r"const u32 xo_ui_file_bytes = (\d+)u;", ASSETS).group(1)), len(DATA))
        self.assertEqual(bytes(ui_arrays.source_arrays(ASSETS)["xo_ui_file_sha256"][1]), hashlib.sha256(DATA).digest())
        self.assertEqual({p[1] for p in ui_arrays.places()}, {"title", "display", "big", "small", "arc"})
        for name in ("glyphs_title", "glyphs_display", "icons_big", "icons_small", "icons_arc"):
            self.assertNotIn("const u8 %s[" % name, ASSETS)           # no longer in the kernel
        self.assertGreater(len(DATA), 240000)

    @unittest.skipUnless(os.name == "nt", "Pillow draws the letters as the committed file was drawn")
    def test_the_script_writes_the_same(self):
        import make_ui_assets
        source, data = make_ui_assets.build()
        self.assertEqual(source, ASSETS)
        self.assertEqual(data, DATA)
        self.assertEqual(make_ui_assets.header(), HEADER)

    def test_the_names_letters_stay_in_the_kernel(self):
        anim = (ROOT / "kernel/bootanim.c").read_text(encoding="utf-8")
        self.assertIn("&xo_font_word_display : &xo_font_word_title", anim)
        self.assertNotIn("&xo_font_display", anim)
        self.assertNotIn("&xo_font_title", anim)
        slots = ui_arrays.source_arrays(ASSETS)["slot_word_display"][1]
        drawn = {chr(32 + i) for i, s in enumerate(slots[:95]) if s != slots[0]}
        self.assertEqual(drawn, set("XenonOS"))


class KernelTests(unittest.TestCase):
    def test_read_once_the_key_is_read_before_the_language(self):
        block = MAIN[MAIN.index("                settings_load();\n"):]
        self.assertLess(block.index("interface_start();"), block.index("languages_start();"))
        start = MAIN[MAIN.index("LITTLE static void interface_start(void) {"):]
        start = start[:start.index("\n}\n")]
        self.assertIn('file_in(fs, app, "INTERFACE.DAT", &cluster, &size)', start)
        self.assertIn("size == xo_ui_file_bytes", start)
        self.assertIn("if (file && !taken) xo_heap_give(file);", start)
        for line in re.findall(r'"(INTERFACE : [^"]*)"', start):
            self.assertLessEqual(len(line), 100)
        build_py = (ROOT / "scripts/build.py").read_text(encoding="utf-8")
        self.assertIn('"kernel/ui_file.c"', build_py)

    def test_the_kernels_room(self):
        import json
        report = ROOT / "build/build-report.json"
        if not report.is_file():
            self.skipTest("kernel not built")
        symbols = json.loads(report.read_text(encoding="utf-8"))["symbols"]
        free = 0x00400000 - symbols["__reserve_start"]
        self.assertGreater(free, 900 * 1024)                         # 721 KiB in V1.84.0


class RumbleTests(unittest.TestCase):
    """The pads' motors (version 21): the bytes are tested in tests/test_menu.py with tests/usb_sim.py's pads."""
    USB = (ROOT / "kernel/usb.c").read_text(encoding="utf-8")
    APP = (ROOT / "include/xo_app.h").read_text(encoding="utf-8")

    def test_libxenons_bytes_and_out_of_the_small_loader(self):
        start = self.USB.index("/* V1.85.0: the two motors, libxenon's usbctrl_set_rumble")
        self.assertEqual(self.USB[self.USB.rindex("\n", 0, start - 1) + 1:start], "#ifndef XO_IN_LOADER\n")
        body = self.USB[start:self.USB.index("\n}\n", start)]
        self.assertIn("out[1] = 0x01; out[2] = 0x0f; out[3] = 0xc0; out[5] = (u8)big; out[6] = (u8)small;", body)
        self.assertIn("out[1] = 0x08; out[3] = (u8)big; out[4] = (u8)small;", body)
        self.assertIn("static void pad_send(const u8 *bytes, u32 count) {", self.USB)     # as the loader has it

    def test_the_motors_stop_by_themselves(self):
        self.assertIn("#define RUMBLE_HOLD_MS 1000u", MAIN)
        step = MAIN[MAIN.index("static void step(void) {"):]
        self.assertIn("rumble_watch();", step[:step.index("\n}\n")])
        ended = MAIN[MAIN.index("static void program_ended(u32 program, u32 result) {"):]
        self.assertIn("rumble_stop_all();", ended[:400])
        api = MAIN[MAIN.index("static u32 api_pad_rumble(u32 player, u32 big, u32 small) {"):]
        api = api[:api.index("\n}\n")]
        self.assertIn("if (player < 1u || player > 4u) return 0;", api)
        self.assertIn("rumble_until[player] = loop.uptime_ms + RUMBLE_HOLD_MS;", api)

    def test_version_21(self):
        self.assertIn("#define XO_API_VERSION 23u", self.APP)
        self.assertIn("    u32 (*pad_rumble)(u32 player, u32 big, u32 small);\n", self.APP)    # V1.87.0: more after.
        self.assertIn("xo_user_chip_end, xo_user_pad_rumble, ", self.APP)
        self.assertIn("XO_REQUEST_PAD_RUMBLE == CALL_PAD_RUMBLE", MAIN)
        self.assertIn("case CALL_PAD_RUMBLE: return api_pad_rumble(v[0], v[1], v[2]);", MAIN)
        sim = (ROOT / "sdk/simulateur/sim.c").read_text(encoding="utf-8")
        self.assertIn("table.pad_rumble = s_pad_rumble;", sim)


# ---- pads of other makers (kernel/hidpad.c) ----
UP, DOWN, LEFT, RIGHT, START, BACK, LS, RS, LB, RB, GUIDE, A, B, X, Y = (
    0x0001, 0x0002, 0x0004, 0x0008, 0x0010, 0x0020, 0x0040, 0x0080, 0x0100, 0x0200, 0x0400, 0x1000, 0x2000,
    0x4000, 0x8000)


class PadState(ctypes.Structure):
    _fields_ = [(n, ctypes.c_uint32) for n in ("connected", "buttons", "lt", "rt", "lx", "ly", "rx", "ry")]


def signed16(v):
    return v - 65536 if v >= 32768 else v


# A joystick of another kind, no report numbers: X and Y on 16 signed bits, a hat numbered 1 to 8, 12 buttons.
JOYSTICK = bytes([
    0x05, 0x01, 0x09, 0x04, 0xA1, 0x01,
    0x09, 0x30, 0x09, 0x31, 0x16, 0x00, 0x80, 0x26, 0xFF, 0x7F, 0x75, 0x10, 0x95, 0x02, 0x81, 0x02,
    0x09, 0x39, 0x15, 0x01, 0x25, 0x08, 0x75, 0x04, 0x95, 0x01, 0x81, 0x42,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x0C, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x0C, 0x81, 0x02,
    0xC0])
# A keyboard's other interface: consumer keys, not a pad.
CONSUMER = bytes([0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x15, 0x00, 0x26, 0xFF, 0x03, 0x19, 0x00, 0x2A, 0xFF, 0x03,
                  0x75, 0x10, 0x95, 0x01, 0x81, 0x00, 0xC0])


def build_hidpad():
    import build
    zig = build.find_zig()
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    obj, dll = out / "hidpad-alone.obj", out / "hidpad-alone.dll"
    subprocess.run([zig, "clang", "--target=x86_64-pc-windows-msvc", "-ffreestanding", "-fno-builtin",
                    "-fno-stack-protector", "-nostdinc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Wshadow", "-Werror",
                    "-I", str(ROOT / "include"), "-c", str(ROOT / "kernel/hidpad.c"), "-o", str(obj)], check=True)
    subprocess.run([zig, "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64", "/out:" + str(dll),
                    "/export:xo_hidpad_parse", "/export:xo_hidpad_decode", str(obj)], check=True)
    lib = ctypes.CDLL(str(dll))
    lib.xo_hidpad_parse.restype = lib.xo_hidpad_decode.restype = ctypes.c_uint32
    lib.xo_hidpad_parse.argtypes = [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]
    lib.xo_hidpad_decode.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint32, ctypes.c_void_p]
    return lib


@unittest.skipUnless(os.name == "nt", "compiled for Windows x64")
class HidDecodeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = build_hidpad()

    def parse(self, descriptor, vendor=0x054c):
        pad = ctypes.create_string_buffer(1024)
        return self.lib.xo_hidpad_parse(descriptor, len(descriptor), vendor, pad), pad

    def decode(self, pad, report):
        s = PadState()
        return self.lib.xo_hidpad_decode(pad, report, len(report), ctypes.byref(s)), s

    def test_the_dualshock_layout(self):
        from usb_sim import PAD_REPORT_DESCRIPTOR, HidPad
        ok, pad = self.parse(PAD_REPORT_DESCRIPTOR)
        self.assertEqual(ok, 1)
        self.assertEqual(struct.unpack_from("<II", pad.raw, 0), (1, 10))          # report 1, 10 bytes
        sim = HidPad()
        sim.press()                                                                # at rest
        code, s = self.decode(pad, sim.reports[-1])
        self.assertEqual((code, s.connected, s.buttons, s.lt, s.rt), (1, 1, 0, 0, 0))
        self.assertTrue(all(abs(signed16(v)) <= 128 for v in (s.lx, s.ly, s.rx, s.ry)))
        sim.press(lx=255, ly=0, rx=0, ry=255, hat=0, buttons=0b11_1111_1111_1111, l2=255, r2=128)
        code, s = self.decode(pad, sim.reports[-1])
        self.assertEqual(signed16(s.lx), 32767)
        self.assertEqual(signed16(s.ly), 32767)                                    # up is positive
        self.assertEqual(signed16(s.rx), -32768)
        self.assertEqual(signed16(s.ry), -32767)
        self.assertEqual((s.lt, s.rt), (255, 128))
        self.assertEqual(s.buttons, UP | X | A | B | Y | LB | RB | BACK | START | LS | RS | GUIDE)
        for hat, want in ((2, RIGHT), (3, DOWN | RIGHT), (6, LEFT), (8, 0), (15, 0)):
            sim.press(hat=hat)
            self.assertEqual(self.decode(pad, sim.reports[-1])[1].buttons, want, hat)
        sim.press(buttons=0b0010)                                                  # button 2: the bottom one
        self.assertEqual(self.decode(pad, sim.reports[-1])[1].buttons, A)
        self.assertEqual(self.decode(pad, b"\x02" + bytes(9))[0], 0)                # another report: not this pad's

    def test_a_joystick_without_numbers(self):
        ok, pad = self.parse(JOYSTICK, vendor=0x1234)
        self.assertEqual(ok, 1)
        self.assertEqual(struct.unpack_from("<II", pad.raw, 0), (0, 6))
        report = struct.pack("<hh", -32768, 32767) + bytes([0x03 | (0b1100_0100 << 4) & 0xF0, (0b1100_0100 >> 4) & 0xFF])
        code, s = self.decode(pad, report)
        self.assertEqual(code, 1)
        self.assertEqual((signed16(s.lx), signed16(s.ly)), (-32768, -32767))
        self.assertEqual(s.buttons & (UP | DOWN | LEFT | RIGHT), RIGHT)            # 3 of 1..8: east
        # buttons 3, 7 and 8 pressed: B, and triggers that are only buttons all the way.
        self.assertEqual(s.buttons & ~(UP | DOWN | LEFT | RIGHT), B)
        self.assertEqual((s.lt, s.rt), (255, 255))

    def test_cut_short_and_not_a_pad(self):
        from usb_sim import PAD_REPORT_DESCRIPTOR
        self.assertEqual(self.parse(PAD_REPORT_DESCRIPTOR[:56])[0], 1)            # the axes, the hat, the buttons
        self.assertEqual(self.parse(PAD_REPORT_DESCRIPTOR[:30])[0], 0)            # no buttons yet
        self.assertEqual(self.parse(CONSUMER)[0], 0)
        self.assertEqual(self.parse(b"")[0], 0)
        self.assertEqual(self.parse(bytes([0x05]))[0], 0)                          # an item cut in two


try:
    from test_v1140 import UsbBase
except ImportError:                                 # pragma: no cover
    UsbBase = unittest.TestCase


class HidUsbTests(UsbBase):
    """The whole way, with tests/usb_sim.py's pad of another maker."""

    def test_a_dualshock_on_the_console_then_on_a_hub(self):
        from usb_sim import OHCI, HidPad
        pad = HidPad()
        self.sim.devices[OHCI[1]].plug(2, pad)
        self.start()
        self.assertIn("  MANETTE USB 054C:05C4", self.lines())
        self.assertIn("MANETTE 2 CONNECTEE", self.lines())
        self.assertIn((0x81, 6, 0x2200, len(pad.report_descriptor)), pad.requests)
        self.assertEqual(pad.configured, 1)
        pad.press(buttons=0b0010, hat=0, l2=200)
        self.assertTrue(self.turns(3) & 1)
        state = self.player(2)
        self.assertEqual((state.connected, state.buttons, state.lt), (1, A | UP, 200))
        self.sim.devices[OHCI[1]].unplug(2)
        self.lib.xo_usb_poll()
        self.assertIn("MANETTE 2 DEBRANCHEE", self.lines())
        self.assertIsNone(self.player(2))

    def test_the_playstation_3s_pad_is_asked_to_start(self):
        from usb_sim import OHCI, HidPad
        pad = HidPad(product=0x0268)
        self.sim.devices[OHCI[0]].plug(1, pad)
        self.start()
        self.assertIn((0x09, 0x03f4, 0, 4), pad.class_requests)

    def test_a_keyboards_other_interface_is_left(self):
        from usb_sim import OHCI, HidPad
        other = HidPad(vendor=0x046d, product=0xc31c, descriptor=CONSUMER)
        self.sim.devices[OHCI[0]].plug(1, other)
        self.start()
        self.assertNotIn("  MANETTE USB 046D:C31C", self.lines())
        self.assertIsNone(self.player(2))


class HidFormTests(unittest.TestCase):
    USB = (ROOT / "kernel/usb.c").read_text(encoding="utf-8")

    def test_out_of_the_small_loader_and_in_both_builds(self):
        block = self.USB[self.USB.index("/* ---- V1.14.0 (M144"):self.USB.index("/* Resets the port, gives the device an address")]
        self.assertIn("static u32 hidpad_attach(", block)                          # inside #ifndef XO_IN_LOADER
        self.assertIn('"kernel/hidpad.c"', (ROOT / "scripts/build.py").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()

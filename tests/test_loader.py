"""XenonOS's own small loader (M118, loader/, arch/powerpc/loader_start.S,
docs/DEMARRAGE-SANS-XELL.md).

On Windows x64: loader/elfload.c, the part that judges the kernel's file
and puts it in place, run against the real build/xenon.elf (placed byte
for byte, what the file lacks zeroed, nothing else touched) and against
damaged copies (refused, nothing written); each rule taken out (FAULTS).
By form: the loader's start and jump (threads 1 to 5 to entry + 0x60 with
their PIR, thread 0 to the entry in 64-bit real mode with r3 = 0, r4 =
the entry), libxenon's usb_shutdown before the jump, the file's name,
nothing but the USB key touched; and its size, small enough for XeLL's
256 KiB image.

Nothing here was observed on a console.
"""
import ctypes
import gzip
import os
import re
import struct
import subprocess
import unittest
from pathlib import Path

from native_video import find_zig

ROOT = Path(__file__).resolve().parents[1]
OK, SHORT, SIZE, NOT_ELF, KIND, ENTRY, HEADERS, PLACE, READ, MARK = range(10)
WINDOW = 0x00100000
WINDOW_BYTES = 0x00300000
READ_FN = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32)
PLACE_FN = ctypes.CFUNCTYPE(ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32)
XELL_STAGE2_ROOM = 256 * 1024 - 16 * 1024 - 16 - 18      # xell-reloaded source/lv1/main.c.
_built = 0


class Segment(ctypes.Structure):
    _fields_ = [(n, ctypes.c_uint32) for n in ("address", "offset", "file", "memory")]


class Plan(ctypes.Structure):
    _fields_ = [("count", ctypes.c_uint32), ("entry", ctypes.c_uint32), ("segment", Segment * 4)]


def build(change=None):
    global _built
    text = (ROOT / "loader/elfload.c").read_text(encoding="utf-8")
    if change:
        assert text.count(change[0]) == 1, change[0]
        text = text.replace(*change)
    _built += 1
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source, obj, dll = out / ("elfload%d.c" % _built), out / ("elfload%d.obj" % _built), out / ("elfload%d.dll" % _built)
    source.write_text(text, encoding="utf-8", newline="\n")
    zig = find_zig()
    subprocess.run([zig, "clang", "--target=x86_64-pc-windows-msvc", "-ffreestanding", "-fno-builtin", "-nostdinc",
                    "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT / "include"), "-c", str(source),
                    "-o", str(obj)], check=True)
    subprocess.run([zig, "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64", "/out:" + str(dll),
                    "/export:xo_elf_plan", "/export:xo_elf_load", str(obj)], check=True)
    lib = ctypes.CDLL(str(dll))
    lib.xo_elf_plan.argtypes = [ctypes.c_char_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]
    lib.xo_elf_load.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]
    lib.xo_elf_plan.restype = lib.xo_elf_load.restype = ctypes.c_uint32
    return lib


def segments(data):
    phoff, = struct.unpack(">I", data[28:32])
    phnum, = struct.unpack(">H", data[44:46])
    out = []
    for i in range(phnum):
        kind, offset, vaddr, paddr, filesz, memsz = struct.unpack(">6I", data[phoff + 32 * i:phoff + 32 * i + 24])
        if kind == 1:
            out.append((vaddr, offset, filesz, memsz))
    return out


def load(lib, data, short_read=None):
    """(plan code, load code, memory of the window as it ends)."""
    memory = ctypes.create_string_buffer(b"\xaa" * WINDOW_BYTES, WINDOW_BYTES)
    base = ctypes.addressof(memory)

    def read(context, offset, out, size):
        if short_read is not None and offset + size > short_read:
            size = max(0, short_read - offset)
        size = max(0, min(size, len(data) - offset))
        ctypes.memmove(out, data[offset:offset + size], size)
        return size

    def place(address, size):
        if address < WINDOW or address + size > WINDOW + WINDOW_BYTES:
            return None
        return base + address - WINDOW
    hooks = (READ_FN(read), PLACE_FN(place))
    plan = Plan()
    head = data[:4096]
    code = lib.xo_elf_plan(head, len(head), len(data), ctypes.byref(plan))
    if code:
        return code, None, memory.raw
    return code, lib.xo_elf_load(ctypes.byref(plan), ctypes.cast(hooks[0], ctypes.c_void_p), None,
                                 ctypes.cast(hooks[1], ctypes.c_void_p)), memory.raw


def put32(data, at, value):
    data = bytearray(data)
    data[at:at + 4] = struct.pack(">I", value)
    return bytes(data)


def damaged(kernel):
    """(what, data, expected code) for each damage."""
    phoff, = struct.unpack(">I", kernel[28:32])
    ph = lambda i, field: phoff + 32 * i + 4 * field
    seg = segments(kernel)
    entry_file = seg[0][1] + 4                                       # The mark's place in the file.
    out = [("not ELF", b"\x7fELG" + kernel[4:], NOT_ELF), ("64 bits", kernel[:4] + b"\x02" + kernel[5:], KIND),
           ("little-endian", kernel[:5] + b"\x01" + kernel[6:], KIND),
           ("another processor", kernel[:18] + b"\x00\x03" + kernel[20:], KIND),
           ("not executable", kernel[:16] + b"\x00\x03" + kernel[18:], KIND),
           ("entered elsewhere", put32(kernel, 24, 0x00100004), ENTRY),
           ("headers of another size", kernel[:42] + b"\x00\x38" + kernel[44:], HEADERS),
           ("no header", kernel[:44] + b"\x00\x00" + kernel[46:], HEADERS),
           ("read elsewhere", put32(kernel, ph(0, 3), 0x00200000), PLACE),
           ("below the window", put32(put32(kernel, ph(0, 2), 0x000ff000), ph(0, 3), 0x000ff000), PLACE),
           ("beyond the window", put32(kernel, ph(1, 5), WINDOW_BYTES), PLACE),
           ("more in the file than in memory", put32(kernel, ph(1, 4), seg[1][3] + 4), PLACE),
           ("beyond the file", put32(kernel, ph(1, 1), len(kernel)), SIZE),
           ("two segments on one place", put32(put32(kernel, ph(1, 2), seg[0][0] + 0x1000), ph(1, 3), seg[0][0] + 0x1000),
            PLACE),
           ("not XenonOS", kernel[:entry_file] + b"_ARG" + kernel[entry_file + 4:], MARK),
           ("too large", kernel + bytes(4 * 1024 * 1024), SIZE),
           ("too short", kernel[:40], SHORT)]
    return out


def scenario(lib):
    kernel = (ROOT / "build/xenon.elf").read_bytes()
    plan_code, load_code, memory = load(lib, kernel)
    if (plan_code, load_code) != (OK, OK):
        return "the real kernel: %d %d" % (plan_code, load_code)
    covered = bytearray(WINDOW_BYTES)
    for address, offset, filesz, memsz in segments(kernel):
        at = address - WINDOW
        if memory[at:at + filesz] != kernel[offset:offset + filesz]:
            return "a segment not copied byte for byte"
        if memory[at + filesz:at + memsz] != bytes(memsz - filesz):
            return "what the file lacks not zeroed"
        covered[at:at + memsz] = b"\x01" * memsz
    if any(memory[i] != 0xaa for i in range(0, WINDOW_BYTES, 97) if not covered[i]):
        return "a byte outside the segments changed"
    for what, data, code in damaged(kernel):
        got_plan, got_load, memory = load(lib, data)
        if (got_load if got_plan == OK else got_plan) != code:
            return "%s: code %r, expected %d" % (what, (got_plan, got_load), code)
        if memory != b"\xaa" * WINDOW_BYTES:
            return what + ": something written"
    last = max(offset + filesz for _, offset, filesz, _ in segments(kernel))
    plan_code, load_code, memory = load(lib, kernel, short_read=last - 16)
    if load_code != READ:
        return "a file cut short not seen"
    return None


FAULTS = [
    ("the entry not checked", "    if (entry != WINDOW_START) return XO_ELF_ENTRY;\n", ""),
    ("below the window let in", "if (address < WINDOW_START || address > WINDOW_END", "if (address > WINDOW_END"),
    ("beyond the window let in", " || memory > WINDOW_END - address) return XO_ELF_PLACE;", ") return XO_ELF_PLACE;"),
    ("more in the file than in memory", "    if (address != physical || file > memory) return XO_ELF_PLACE;",
     "    if (address != physical) return XO_ELF_PLACE;"),
    ("beyond the file let in", "        if (offset > file_bytes || file > file_bytes - offset) return XO_ELF_SIZE;\n", ""),
    ("overlaps let in", "            if (address < s->address + s->memory && s->address < address + memory) return XO_ELF_PLACE;",
     "            (void)s;"),
    ("nothing zeroed", "        for (u32 k = s->file; k < s->memory; ++k) to[k] = 0;\n", ""),
    ("the mark not checked", "    if (be32(first + 4) != MARK) return XO_ELF_MARK;\n", ""),
    ("the machine not checked", "be16(head + 18) != 20u", "be16(head + 18) == 0u"),
    ("a short read taken", "        if (read(context, s->offset, to, s->file) != s->file) return XO_ELF_READ;",
     "        (void)read(context, s->offset, to, s->file);"),
]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class PlacingTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = build()

    def test_the_kernel_placed_and_damaged_files_refused(self):
        self.assertIsNone(scenario(self.lib))

    def test_each_rule_taken_out_is_noticed(self):
        for name, old, new in FAULTS:
            with self.subTest(fault=name):
                self.assertIsNotNone(scenario(build((old, new))), name)


class FormTests(unittest.TestCase):
    def setUp(self):
        self.start = (ROOT / "arch/powerpc/loader_start.S").read_text(encoding="utf-8")
        self.loader = (ROOT / "loader/loader.c").read_text(encoding="utf-8")

    def test_entered_and_left_as_xell_does(self):
        start = self.start
        self.assertLess(start.index("_start:\n    b loader_primary\n    .long 0x5f617267"), start.index("    b loader_secondary"))
        secondary = start[start.index("loader_secondary:"):start.index("loader_park:")]
        for line in ("    mfspr 30, 1023", "    addi 8, 8, 0x60", "    mtctr 8", "    mr 3, 30", "    mr 4, 8",
                     "    li 5, 0", "    bctr"):
            self.assertIn(line, secondary)
        jump = start[start.index("loader_jump:"):start.index(".size loader_jump")]
        self.assertLess(jump.index("    stw 31, 0(6)"), jump.index("    rfid"))          # The others first.
        for line in ("    clrldi 31, 3, 32", "    rldicr 12, 12, 63, 0", "    or 11, 11, 12", "    mtsrr0 31",
                     "    lwz 3, loader_tree@l(6)", "    mr 4, 31", "    li 5, 0"):
            self.assertIn(line, jump)
        # XeLL's r3 kept before anything touches it, in .data (not cleared with BSS).
        primary = start[start.index("loader_primary:"):start.index("loader_secondary:")]
        self.assertNotRegex(primary[:primary.index("    stw 3, loader_tree@l(6)")], r"\n    \w+ 3,")
        data = start[start.index("\n.data\n"):]
        self.assertIn("loader_tree:\n    .long 0", data)
        layout = (ROOT / "arch/powerpc/loader.ld").read_text(encoding="utf-8")
        self.assertIn("    . = 0x01000000;", layout)

    def test_libxenons_usb_shutdown_then_the_jump(self):
        quiet = self.loader[self.loader.index("static void usb_quiet(void) {"):]
        quiet = quiet[:quiet.index("\n}\n")]
        self.assertEqual(re.findall(r"xo_mmio_\w+\((0x[0-9a-f]+)u", quiet),
                         ["0xea003028", "0xea005028", "0xea003020", "0xea005020", "0xea002014", "0xea004014",
                          "0xea002004", "0xea002004", "0xea004004", "0xea004004"])
        main = self.loader[self.loader.index("void loader_main(void) {"):]
        self.assertLess(main.index("usb_quiet();"), main.index("loader_jump(plan.entry);"))
        self.assertLess(main.index("loader_sync_code("), main.index("usb_quiet();"))
        self.assertIn('static const char wanted[] = "NOYAU.ELF";', self.loader)

    def test_the_key_and_since_m123_the_screen(self):
        for word in ("xo_hdd", "xo_dvd_", "xo_enet", "xo_smc", "xo_wifi", "0xea0013", "0xea0012", "0xea0014",
                     "xo_fatxw", "xo_hdmi_sound", "xo_gpu_"):
            self.assertNotIn(word, self.loader)
        # The system controller's registers: only XeLL's three settings (M117), the kernel's values and order.
        self.assertEqual(re.findall(r"xo_mmio_write32be\((0x[0-9a-f]+)u, (0x[0-9a-f]+)u\)", self.loader),
                         [("0xea00106c", "0x01000000"), ("0xea001064", "0x00000010"), ("0xea00105c", "0x0c000000")])
        self.assertEqual(re.findall(r"0xea0010\w+", self.loader), ["0xea00106cu", "0xea001064u", "0xea00105cu"])
        build_script = (ROOT / "scripts/build.py").read_text(encoding="utf-8")
        sources = build_script[build_script.index("loader_sources = ["):]
        sources = sources[:sources.index("]")]
        self.assertEqual(re.findall(r'"([^"]+)"', sources),
                         ["arch/powerpc/loader_start.S", "arch/powerpc/mmio.S", "arch/powerpc/video_capture.S",
                          "kernel/usb.c", "kernel/ehci.c", "kernel/pad.c", "kernel/fat.c", "kernel/video.c",
                          "kernel/smc.c", "kernel/xenos_init.c", "kernel/logo.c", "kernel/logo_data.c",
                          "loader/elfload.c", "loader/loader.c"])

    def test_the_screen_only_when_not_ready(self):
        start = self.loader[self.loader.index("static void screen_start(void) {"):]
        start = start[:start.index("\n}\n")]
        ready = start.index("    if (xo_video_validate(&s, &screen)) {")
        self.assertLess(start.index("    screen_read(&s);"), ready)
        # Not ready: the three settings, then xenos_init, then the screen read again; else kept as it is.
        self.assertLess(ready, start.index("xo_mmio_write32be(0xea00106cu"))
        self.assertLess(start.index("xo_mmio_write32be(0xea00105cu"), start.index("xo_xenos_trial(cpu_version(), &screen_report);"))
        self.assertIn("        if (code != XO_XENOS_OK && code != XO_XENOS_TROUBLE && code != XO_XENOS_FAILED) return;", start)
        self.assertEqual(self.loader.count("xo_xenos_trial("), 1)
        self.assertLess(start.rindex("screen_read(&s);"), start.index("    screen_on = 1;"))
        # The logo first, then four steps, before the jump.
        main = self.loader[self.loader.index("void loader_main(void) {"):]
        marks = ["    screen_start();", "    if (!xo_usb_start()) stop(1);", "    screen_step(1);", "    screen_step(2);",
                 "    screen_step(3);", "    usb_quiet();", "    screen_step(4);", "    loader_jump(plan.entry);"]
        at = [main.index(m) for m in marks]
        self.assertEqual(at, sorted(at))
        step = self.loader[self.loader.index("static void screen_step(u32 done) {"):]
        step = step[:step.index("\n}\n")]
        self.assertIn('LOADER_STEPS, done == 0u, "")', step)                    # V1.81.0: no word.
        self.assertIn("xo_flush_framebuffer(screen.base, screen.bytes);", step)
        self.assertIn("#define LOADER_STEPS 4u", self.loader)

    def test_small_enough_for_xells_image(self):
        data = (ROOT / "build/xenon-loader.elf").read_bytes()
        loaded = b"".join(data[offset:offset + filesz] for _, offset, filesz, _ in segments(data))
        self.assertLess(len(gzip.compress(loaded, 9, mtime=0)), XELL_STAGE2_ROOM)
        entry, = struct.unpack(">I", data[24:28])
        self.assertEqual(entry, 0x01000000)
        first = segments(data)[0]
        body = data[first[1]:first[1] + 0x64]
        self.assertEqual(body[4:8], b"_arg")                         # The same contract as the kernel's entry.
        self.assertEqual(body[0x60] >> 2, 0x12)                      # A branch at entry + 0x60.

    def test_no_small_data_nor_tables(self):
        data = (ROOT / "build/xenon-loader.elf").read_bytes()
        shoff, = struct.unpack(">I", data[32:36])
        shnum, shstrndx = struct.unpack(">HH", data[48:52])
        header = lambda i: struct.unpack(">10I", data[shoff + 40 * i:shoff + 40 * i + 40])
        names = header(shstrndx)[4]
        sizes = {}
        for i in range(shnum):
            h = header(i)
            name = data[names + h[0]:data.index(b"\0", names + h[0])].decode()
            sizes[name] = h[5]
        self.assertEqual(sizes.get(".forbidden", 0), 0)
        self.assertGreater(sizes[".bss"], 0)
        # All of it, stack included, between 16 MiB and 17 MiB: clear of the kernel's window.
        layout = (ROOT / "build/xenon-loader.map").read_text(encoding="utf-8")
        start, = re.findall(r"^\s*([0-9a-f]+)\s.*\b__loader_start = \.", layout, re.M)
        end, = re.findall(r"^\s*([0-9a-f]+)\s.*\b__loader_end = \.", layout, re.M)
        self.assertEqual(int(start, 16), 0x01000000)
        self.assertLess(int(end, 16), 0x01100000)


if __name__ == "__main__":
    unittest.main()

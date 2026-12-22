"""V1.20.0 (M152): the vector unit for programs without rights (include/xo_app.h, version 13).

The user's decision (6 December 2026, "Oui, VMX permis (Recommandé)"): a program that needs version 13 has
the processor's vector unit, every register of it emptied when it starts and VSCR set, on its own thread
and its tasks'; the kernel's copies (arch/powerpc/vmx.S) leave nothing in v0 to v7 when a request comes
back. Checked here: the words the assembler made of arch/powerpc/vm_entry.S, decoded with libxenon's own
binutils patch's arithmetic (VMX128 has no other public description); the kernel's C side; the loader's
new number (`xo_app_needs`, run natively); scripts/build.py's and sdk/xoa.py's check of the AltiVec
instructions the Xenon does not have (programs built here and refused); VIDEO.XOA built with FFmpeg's
AltiVec functions the Xenon can run, and its switch (Y then X, or X held at launch, kept in VIDEO.SAV),
played on the PC. No PowerPC code runs here: what the vector unit does on the console is not tried."""
import ctypes
import os
from pathlib import Path
import random
import re
import struct
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
sys.path.insert(0, str(ROOT / "tests"))
sys.path.insert(0, str(ROOT / "sdk"))
import build  # noqa: E402
import xoa  # noqa: E402
import test_app  # noqa: E402
from test_app import A, B, X, make_elf  # noqa: E402
import test_v1190 as video  # noqa: E402
from test_v1190 import VideoBase, VideoKernel, VIDEOS, seconds  # noqa: E402

Y, RIGHT = 0x8000, 0x0008
ENTRY = (ROOT / "arch/powerpc/vm_entry.S").read_text(encoding="utf-8")
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
APP_C = (ROOT / "kernel/app.c").read_text(encoding="utf-8")
HEADER = (ROOT / "include/xo_app.h").read_text(encoding="utf-8")


def part(text, start, end):
    return text[text.index(start):text.index(end, text.index(start))]


def code_words(data):
    """[(section, offset, word)] of the sections of code of an ELF32 big-endian file (object or program)."""
    shoff, = struct.unpack(">I", data[32:36])
    size, count, names_at = struct.unpack(">HHH", data[46:52])
    sections = [struct.unpack(">10I", data[shoff + i * size: shoff + i * size + 40]) for i in range(count)]
    names = sections[names_at]
    out = []
    for s in sections:
        if s[1] != 1 or not s[2] & 4:
            continue
        name = data[names[4] + s[0]:].split(b"\0")[0].decode()
        out += [(name, at, struct.unpack(">I", data[s[4] + at: s[4] + at + 4])[0]) for at in range(0, s[5] - s[5] % 4, 4)]
    return out


# VMX128's register fields, as libxenon's binutils patch reads them back (extract_vds128, extract_va128,
# extract_vb128 of toolchain/binutils-2.28-vmx128.diff), and writes them (insert_*): two ways, compared.
def vd128(w): return ((w << 3) & 0x60) | ((w >> 21) & 0x1f)
def va128(w): return ((w >> 4) & 0x40) | (w & 0x20) | ((w >> 16) & 0x1f)
def vb128(w): return ((w << 5) & 0x60) | ((w >> 11) & 0x1f)


def vxor128(d, a, b):
    word = (5 << 26) | (784 & 0x3d0)                                    # VX128(5, 784)
    word |= ((d & 0x60) >> 3) | ((d & 0x1f) << 21)                      # insert_vds128
    word |= ((a & 0x40) << 4) | (a & 0x20) | ((a & 0x1f) << 16)         # insert_va128
    word |= ((b & 0x60) >> 5) | ((b & 0x1f) << 11)                      # insert_vb128
    return word


def vx(xo, d=0, a=0, b=0): return (4 << 26) | (d << 21) | (a << 16) | (b << 11) | xo
def va(xo, d=0, a=0, b=0, c=0): return (4 << 26) | (d << 21) | (a << 16) | (b << 11) | (c << 6) | xo
def x31(xo, d=0, a=0, b=0): return (31 << 26) | (d << 21) | (a << 16) | (b << 11) | (xo << 1)


def assemble(name):
    """arch/powerpc/NAME assembled as scripts/build.py assembles it (vmx.S with -maltivec): its object's bytes."""
    import subprocess
    work = tempfile.TemporaryDirectory()
    try:
        obj = Path(work.name) / (Path(name).stem + ".o")
        flags = ["--target=powerpc-none-elf", "-mbig-endian", "-m32", "-ffreestanding", "-fno-builtin",
                 "-fno-stack-protector", "-fno-pic", "-fno-pie", "-fno-unwind-tables", "-fno-asynchronous-unwind-tables",
                 "-nostdinc", "-I", str(ROOT / "include"), "-mcpu=ppc64"] + (["-maltivec"] if name == "vmx.S" else [])
        subprocess.run([build.find_zig(), "clang", *flags, "-c", str(ROOT / "arch/powerpc" / name), "-o", str(obj)],
                       check=True, capture_output=True)
        return obj.read_bytes()
    finally:
        work.cleanup()


class EntryWordsTests(unittest.TestCase):
    """The words of arch/powerpc/vm_entry.S as the assembler makes them, as scripts/build.py does."""

    @classmethod
    def setUpClass(cls):
        cls.objects = {name: assemble(name) for name in ("vm_entry.S", "vmx.S")}
        cls.words = [w for _, _, w in code_words(cls.objects["vm_entry.S"])]

    def test_the_96_registers_only_the_xenon_has_are_emptied_once_each(self):
        made = [w for w in self.words if w >> 26 == 5]
        self.assertEqual(len(made), 96)
        self.assertTrue(all(w & 0x3d0 == 0x310 for w in made))                 # vxor128, nothing else.
        registers = [(vd128(w), va128(w), vb128(w)) for w in made]
        self.assertEqual(sorted(registers), [(n, n, n) for n in range(32, 128)])
        self.assertEqual(made, [vxor128(n, n, n) for n in range(32, 128)])       # Written as binutils writes them.

    def test_the_patch_s_two_ways_agree(self):
        for _ in range(2000):
            d, a, b = (random.randrange(128) for _ in range(3))
            w = vxor128(d, a, b)
            self.assertEqual((vd128(w), va128(w), vb128(w), w >> 26, w & 0x3d0), (d, a, b, 5, 0x310))

    def test_the_32_altivec_registers_and_after_each_request_v0_to_v7(self):
        self_xor = [(w >> 21) & 31 for w in self.words
                    if w >> 26 == 4 and w & 0x7ff == 0x4c4 and (w >> 21) & 31 == (w >> 16) & 31 == (w >> 11) & 31]
        counts = {n: self_xor.count(n) for n in range(32)}
        # Once at the start; v0 and v1 again after VSCR; v0 to v7 after each request.
        self.assertEqual(counts, {n: (3 if n < 2 else 2 if n < 8 else 1) for n in range(32)})
        self.assertEqual(len([w for w in self.words if w >> 26 == 4]), 42 + 4)      # Nothing else of the unit.

    def test_vscr_non_java_and_nothing_saturated(self):
        sequence = [0x1001038c, 0x1030038c, 0x10000984, 0x10000644]       # vspltisw 0,1; vspltisw 1,-16; vslw 0,0,1; mtvscr 0
        at = self.words.index(sequence[0])
        self.assertEqual(self.words[at:at + 4], sequence)
        self.assertEqual(self.words[at + 4:at + 6], [vx(0x4c4, 0, 0, 0), vx(0x4c4, 1, 1, 1)])
        self.assertEqual(1 << ((-16) & 31), 0x00010000)                      # NJ, VSCR's bit 15.

    def test_no_word_the_xenon_lacks_in_the_kernel_s_vector_code(self):
        for name, data in self.objects.items():
            self.assertEqual([w for _, _, w in code_words(data) if build.missing_on_xenon(w)], [], name)


class EntryTextTests(unittest.TestCase):
    """What the entry and the kernel's C say."""

    def test_the_unit_is_the_program_s_only_when_it_asked(self):
        call = part(ENTRY, "\nxo_user_call:", ".size xo_user_call")
        self.assertRegex(call, r"mfcr 0\n\s*stw 0, 88\(1\)\n\s*mr 10, 5 ")       # `vector` kept before r5 is used.
        self.assertRegex(call, r"lis 6, 0x0200\n\s*andc 5, 5, 6\n\s*cmplwi 10, 0\n\s*beq 1f\n")
        asked = call[call.index("beq 1f"):call.index("\n1:\n")]
        self.assertRegex(asked, r"or 5, 5, 6\n\s*mfmsr 7\n\s*or 7, 7, 6\n\s*mtmsrd 7\n\s*isync\n\s*VMX_EMPTY$")
        self.assertLess(call.index("\n1:\n"), call.index("mtsrr1 5"))
        self.assertLess(call.index("std 5, 8(9)"), call.index("mtmsrd 7"))   # The kernel's own state kept first.
        self.assertEqual(ENTRY.count("VMX_EMPTY"), 2)                          # The macro and its one use.

    def test_a_request_gives_back_nothing_of_the_kernel_s_copies(self):
        entry = part(ENTRY, "xo_user_syscall:", ".size xo_user_syscall")
        after = entry.index("bl xo_user_service")
        back = entry[after:entry.index("USER_FRAME 4", after)]
        self.assertRegex(back, r"mfmsr 5\n\s*andis\. 5, 5, 0x0200\n\s*beq 3f\n\s*\.irp reg, 0, 1, 2, 3, 4, 5, 6, 7\n"
                               r"\s*VXOR_SELF \\reg\n\s*\.endr\n3:\n\s*$")
        self.assertNotRegex(back, r"\b(li|mr|addi|lwz) 3,")                       # The answer stays in r3.
        copies = (ROOT / "arch/powerpc/vmx.S").read_text(encoding="utf-8")
        used = {int(n) for n in re.findall(r"\b(?:lvx|stvx|vor|vxor|vspltw|lvewx|vperm|lvsl|lvsr) (\d+),", copies)}
        self.assertTrue(used and used <= set(range(8)), used)                   # What vmx.S says it uses.

    def test_the_kernel_gives_it_from_the_header(self):
        self.assertRegex(HEADER, r"#define XO_API_VERSION (1[3-9]|[2-9][0-9])u")         # 13, or later (V1.21.0: 14).
        self.assertIn("#define XO_API_VECTOR 13u", HEADER)
        load = part(APP_C, "u32 xo_app_load(", "return XO_APP_OK;")
        self.assertLess(load.index("needs[program] = 0;"), load.index("if (!fs || !file"))      # Forgotten first,
        self.assertLess(load.index("be32(header + 4) > XO_API_VERSION) return XO_APP_BAD_VERSION;"),
                        load.index("needs[program] = be32(header + 4);"))                         # kept once judged.
        self.assertLess(load.index("xo_flush_code("), load.index("needs[program] = be32(header + 4);"))
        start = part(MAIN, "static u32 user_start(", "static void user_end(")
        self.assertIn("programs[program].vector = xo_app_needs(program) >= XO_API_VECTOR;", start)
        self.assertLess(start.index("programs[program].vector"), start.index("programs[program].running = 1;"))
        self.assertIn("xo_user_call(programs[program].entry, XO_APP_USER_SHIFT + XO_APP_END, programs[program].vector)",
                      MAIN)
        member = part(MAIN, "static u32 user_member(", "static u32 user_job(")
        self.assertIn("u32 vector = programs[program].vector;", member)
        self.assertIn("xo_user_call(task.entry, task.stack, vector)", member)
        self.assertEqual(MAIN.count("xo_user_call("), 2)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class NeedsTests(unittest.TestCase):
    """xo_app_needs, the loader's real code run on the PC (tests/test_app.py's harness)."""
    volume, find, fill, untouched, load, refused = (test_app.LoaderTests.volume, test_app.LoaderTests.find,
                                                    test_app.LoaderTests.fill, test_app.LoaderTests.untouched,
                                                    test_app.LoaderTests.load, test_app.LoaderTests.refused)

    @classmethod
    def setUpClass(cls):
        cls.lib = test_app.load_renderer()
        cls.window = cls.lib.xo_test_app_window()

    def test_the_version_each_program_needs(self):
        tail = bytes(64)

        def up(version): return test_app.header(test_app.SHIFT + test_app.BASE + 16, magic=test_app.USER_MAGIC,
                                                version=version) + tail
        for version in (8, 12, 13):
            self.assertEqual(self.load(make_elf([(test_app.SHIFT + test_app.BASE, up(version), None, None)]))[0], test_app.OK)
            self.assertEqual(self.lib.xo_app_needs(0), version)
        self.refused(make_elf([(test_app.SHIFT + test_app.BASE, up(99), None, None)]), test_app.BAD_VERSION)
        self.assertEqual(self.lib.xo_app_needs(0), 0)                     # Not the program's before.
        self.assertEqual(self.lib.xo_app_needs(7), 0)
        for name, version in (("CINEMA.XOA", 13), ("PULSAR.XOA", 12), ("GARDE.XOA", 8)):
            built = ROOT / "build" / name
            if built.is_file():
                self.assertEqual(self.load(built.read_bytes(), name=name, sectors_per_cluster=8)[0], test_app.OK, name)
                self.assertEqual(self.lib.xo_app_needs(0), version, name)


class BuildTests(unittest.TestCase):
    """The check of scripts/build.py and sdk/xoa.py, and programs built and refused by the kit."""

    def test_what_the_xenon_lacks(self):
        lacks = [(va(xo, 3, 4, 5, 6), name) for xo, name in build.NO_VA.items()]
        lacks += [(vx(xo, 7, 8, 9), name) for xo, name in build.NO_VX.items()]
        lacks += [(x31(xo, 0, 3, 4), name) for xo, name in build.NO_X31.items()]
        self.assertEqual(len(lacks), 9 + 13 + 3)
        for word, name in lacks:
            self.assertEqual(build.missing_on_xenon(word), name, hex(word))
            self.assertEqual(xoa.missing_on_xenon(word), name, hex(word))
        kept = [va(42, 1, 2, 3, 4), va(43, 1, 2, 3, 4), va(44, 1, 2, 3, 4), va(46, 1, 2, 3, 4), va(47, 1, 2, 3, 4)]
        kept += [vx(xo, 1, 2, 3) for xo in (0, 2, 10, 12, 14, 142, 526, 1026, 1028, 1092, 1156, 1220, 1540, 1604,
                                            6, 70, 266, 842, 908, 970, 388, 644, 900)]
        kept += [x31(xo, 1, 2, 3) for xo in (103, 231, 6, 38, 71, 199, 278, 359, 487)]
        kept += [vxor128(40, 50, 60), 0x7c0802a6, 0x4e800020, 0x38600000]   # VMX128 itself, mflr, blr, li.
        for word in kept:
            self.assertIsNone(build.missing_on_xenon(word), hex(word))
        for table in ("NO_VA", "NO_VX", "NO_X31"):
            self.assertEqual(getattr(build, table), getattr(xoa, table), table)

    def test_only_the_code_is_looked_at(self):
        code = struct.pack(">4I", vx(1220, 1, 1, 1), va(34, 1, 2, 3, 4), x31(103, 1, 0, 3), va(40, 5, 6, 7, 8))
        data = struct.pack(">2I", va(34), vx(8))                             # The same words as data: nothing.
        elf = minimal_elf([(".text", 0x30400100, 6, code), (".rodata", 0x30500000, 2, data)])
        self.assertEqual(build.vector_problems(elf), [(0x30400104, "vmladduhm"), (0x3040010C, "vmsumshm")])
        self.assertEqual(xoa.vector_problems(elf), build.vector_problems(elf))

    def kit(self, source, name="ESSAIVEC"):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        folder = Path(work.name) / name.lower()
        folder.mkdir()
        (folder / "main.c").write_text(source, encoding="utf-8")
        out = Path(work.name) / "out"
        return folder, out

    PROGRAM = """#define XO_APP_FLOAT 1
#define XO_APP_VECTOR 1
#include "xo_app.h"
#include <altivec.h>
static vector %s a, b, c;
static %s out[%d];
static u32 run(const struct xo_api *api) {
    a = vec_splats((%s)api->uptime_ms()); b = vec_splats((%s)%s); c = vec_splats((%s)api->uptime_ms());
    vec_st(%s, 0, out);
    api->puts("ok");
    return (u32)out[0];
}
XO_APP(run);
"""

    def test_a_program_with_vectors_is_built_and_one_with_a_lacking_one_refused(self):
        zig = build.find_zig()
        good = self.PROGRAM % ("float", "float", 4, "float", "float", "2.5f", "float", "vec_madd(a, b, c)")
        folder, out = self.kit(good)
        target = xoa.compile_program(folder, out, zig, quiet=True)
        data = target.read_bytes()
        self.assertEqual(struct.unpack(">I", data[struct.unpack(">I", data[28:32])[0] + 4:][:4])[0] & 0, 0)
        self.assertRegex(xoa.describe(data, in_french=False), r"services version (1[3-9]|[2-9][0-9])")     # V1.21.0: 14.
        words = [w for _, _, w in code_words(data)]
        self.assertTrue(any(w >> 26 == 4 and w & 0x3f == 46 for w in words))            # vmaddfp.
        self.assertEqual(build.vector_problems(data), [])
        bad = self.PROGRAM % ("signed short", "short", 8, "short", "short", "5", "short", "vec_mladd(a, b, c)")
        folder, out = self.kit(bad, "MAUVAIS")
        with self.assertRaises(xoa.Refused) as said:
            xoa.compile_program(folder, out, zig, quiet=True)
        self.assertIn("vmladduhm", str(said.exception))
        self.assertIn("(", str(said.exception))
        self.assertFalse((out / "MAUVAIS.XOA").exists())                    # Nothing left that would be copied.

    def test_ordinary_code_is_not_made_vector_by_the_compiler(self):
        source = """#define XO_APP_VECTOR 1
#include "xo_app.h"
static int t[256], u[256];
static u32 run(const struct xo_api *api) {
    for (int i = 0; i < 256; ++i) t[i] = (int)api->uptime_ms() + i;
    for (int i = 0; i < 256; ++i) u[i] = t[i] * t[(i + 7) & 255] * 13;
    int s = 0;
    for (int i = 0; i < 256; ++i) s += u[i];
    return (u32)s;
}
XO_APP(run);
"""
        folder, out = self.kit(source, "BOUCLE")
        data = xoa.compile_program(folder, out, build.find_zig(), quiet=True).read_bytes()
        self.assertEqual(build.vector_problems(data), [])                   # Multiplied by the processor, not vmulouh.

    def test_the_vector_unit_needs_version_13(self):
        source = "#define XO_APP_NEEDS 12\n#define XO_APP_VECTOR 1\n#include \"xo_app.h\"\n" \
                 "static u32 run(const struct xo_api *api) { (void)api; return 0; }\nXO_APP(run);\n"
        folder, out = self.kit(source, "VIEUX")
        with self.assertRaises(xoa.Refused):
            xoa.compile_program(folder, out, build.find_zig(), quiet=True)

    def test_the_others_keep_their_bytes_and_have_no_vectors(self):
        for name in ("BONJOUR", "CHRONO", "COMETE", "CUBE3D", "GARDE", "PULSAR", "TACHES"):
            data = (ROOT / "build" / (name + ".XOA")).read_bytes()
            version = struct.unpack(">I", program_header(data)[4:8])[0]
            self.assertLess(version, 13, name)
        modele = (ROOT / "sdk/modele/main.c").read_text(encoding="utf-8")
        self.assertIn("#define XO_APP_NEEDS 12\n#include \"xo_app.h\"", modele)
        self.assertNotIn("XO_APP_VECTOR", modele)


def minimal_elf(sections):
    """An ELF32 big-endian file with these (name, address, flags, bytes) sections, for the check."""
    names = b"\0" + b"".join(n.encode() + b"\0" for n, _, _, _ in sections) + b".shstrtab\0"
    body, places = b"", []
    at = 52
    for _, _, _, data in sections:
        places.append(at + len(body))
        body += data
    names_at = at + len(body)
    body += names
    shoff = at + len(body)
    head = b"\x7fELF\x01\x02\x01" + bytes(9) + struct.pack(">HHIIIIIHHHHHH", 2, 20, 1, 0, 0, shoff, 0, 52, 32, 0, 40,
                                                          len(sections) + 2, len(sections) + 1)
    table = bytes(40)
    offset = 1
    for (name, address, flags, data), place in zip(sections, places):
        table += struct.pack(">10I", offset, 1, flags, address, place, len(data), 0, 0, 4, 0)
        offset += len(name) + 1
    table += struct.pack(">10I", offset, 3, 0, 0, names_at, len(names), 0, 0, 1, 0)
    return head + body + table


def program_header(data):
    """The 16 bytes of a .XOA's header (its first segment's start)."""
    phoff, = struct.unpack(">I", data[28:32])
    offset, = struct.unpack(">I", data[phoff + 4:phoff + 8])
    return data[offset:offset + 16]


class VideoBuildTests(unittest.TestCase):
    """VIDEO.XOA as built: FFmpeg's AltiVec functions the Xenon can run, the eight others left in C."""
    APP = ROOT / "apps/video"
    LEFT = ["h264chroma_init", "h264dsp", "h264qpel", "idctdsp", "me_cmp", "mpeg4videodsp", "mpegvideo_altivec",
            "vp8dsp_altivec"]

    def test_the_program(self):
        data = (ROOT / "build/CINEMA.XOA").read_bytes()
        magic, version, _, tasks = struct.unpack(">4I", program_header(data))
        self.assertEqual((magic, version, tasks), (0x584f4155, 13, 3))
        self.assertEqual(build.vector_problems(data), [])
        words = [w for _, _, w in code_words(data)]
        self.assertGreater(len([w for w in words if w >> 26 == 4]), 100)
        self.assertGreater(len([w for w in words if w >> 26 == 31 and (w >> 1) & 0x3ff in (103, 231)]), 100)  # lvx, stvx.

    def test_the_files_built_and_left(self):
        text = (self.APP / "sources.txt").read_text(encoding="utf-8")
        lines = [l for l in text.splitlines() if l and not l.startswith("#")]
        last = max(i for i, l in enumerate(lines) if l.startswith("options"))
        self.assertTrue(lines[last].endswith(" -maltivec"))
        self.assertEqual(lines[:last].count("options -Os " + lines[last][len("options -O2 "):-len(" -maltivec")]), 1)
        after = [l.split()[1] for l in lines[last + 1:]]
        self.assertEqual(sorted(Path(a).stem for a in after),
                         sorted(["blockdsp", "fdctdsp", "hpeldsp_altivec", "mpegaudiodsp_altivec", "videodsp",
                                 "vorbisdsp_altivec", "cpu", "float_dsp_init", "float_dsp_altivec"]))
        self.assertFalse(any("/ppc/" in l for l in lines[:last]))
        for stem in self.LEFT:
            self.assertNotIn("/ppc/%s.c" % stem, text)
        # Each of the eight left: its set-up function, empty, in ffppc.c with the same parameters.
        own = (self.APP / "ffppc.c").read_text(encoding="utf-8")
        given = dict(re.findall(r"^void (ff_\w+_ppc)\(([^)]*)\)", own, re.M))
        wanted = {}
        for stem in self.LEFT:
            original = (self.APP / "third_party/ffmpeg/libavcodec/ppc" / (stem + ".c")).read_text(encoding="utf-8")
            name, params = re.search(r"^av_cold void (ff_\w+_ppc)\(([^)]*)\)", original, re.M).groups()
            wanted[name] = " ".join(params.split())
        self.assertEqual({k: " ".join(v.split()) for k, v in given.items()}, wanted)
        config = (self.APP / "ffconfig/config-console.h").read_text(encoding="utf-8")
        for line in ("#define HAVE_ALTIVEC 1\n", "#define HAVE_SIMD_ALIGN_16 1\n", "#define HAVE_VSX 0\n",
                     "#define HAVE_POWER8 0\n", "#define HAVE_VEC_XL 0\n", "#define HAVE_PPC4XX 0\n",
                     "#define HAVE_DCBZL 0\n", "#define HAVE_FAST_UNALIGNED 0\n", "#define CONFIG_RUNTIME_CPUDETECT 0\n"):
            self.assertIn(line, config)
        main = (self.APP / "main.c").read_text(encoding="utf-8")
        self.assertIn("#define XO_APP_VECTOR 1", main)
        self.assertIn("#define XO_APP_NEEDS 13 ", main)                    # V1.21.0: 13, not the newest.


class SwitchTests(VideoBase):
    """Y then X: FFmpeg's AltiVec functions cut (or put back), the film opened again where it was; X held at
    launch cuts them too; kept in VIDEO.SAV after the places (byte 488). On the PC there is no AltiVec: the
    card says so, and the switch works the same."""

    @staticmethod
    def word(save): return struct.unpack("=I", save["data"][488:492])[0] if len(save.get("data", b"")) >= 492 else 0

    def test_y_then_x(self):
        save = {}
        self.video("long.mp4", save=save, most_polls=100000,
                   driver=self.presses((300, RIGHT), (350, RIGHT), (400, RIGHT), (1500, Y), (1800, X), (4000, B)))
        seen = set(VideoKernel.seen)
        self.assertIn("Calcul vectoriel : absent ici (X : couper)", seen)
        self.assertNotIn("Reprendre la lecture ?", seen)                    # Opened again without the question,
        times = sorted(t for t in (seconds(x) for x in seen) if t is not None and t < 100000)
        self.assertTrue(any(31000 <= t <= 36000 for t in times), times)      # where it was (30 s and on).
        self.assertEqual(self.word(save), 1)
        self.assertEqual(struct.unpack("=2I", save["data"][:8])[0], 0x58565231)
        # Kept: the next time, the card says it is cut; Y then X puts it back.
        VideoKernel.seen.clear()
        self.video("long.mp4", save=save, most_polls=100000,
                   driver=self.presses((300, B), (600, Y), (900, X), (1200, Y), (2500, B)))
        self.assertIn("Calcul vectoriel : coup\xe9 (X : remettre)", VideoKernel.seen)
        self.assertIn("Calcul vectoriel : absent ici (X : couper)", VideoKernel.seen)
        self.assertEqual(self.word(save), 0)

    def test_x_alone_does_nothing(self):
        save = {}
        k = self.video("h264-aac.mp4", save=save, driver=self.presses((500, X), (900, X)))
        self.assertEqual(self.word(save), 0)
        self.assertAlmostEqual(k.frames() / 48000, 3, delta=0.08)            # Played once, to its end.

    def test_x_held_at_launch(self):
        save = {}
        steps = self.presses((800, Y), (1500, B))

        def held(kernel):
            if kernel.time - 5000 < 50: return (1, X)
            return steps(kernel)
        self.video("h264-aac.mp4", save=save, driver=held)
        self.assertEqual(self.word(save), 1)
        self.assertIn("Calcul vectoriel : coup\xe9 (X : remettre)", VideoKernel.seen)

    def test_an_older_save_is_read_as_before(self):
        place = struct.pack("=2I", 0x58565231, 1) + bytes(16)                 # V1.19.0's: 24 bytes written.
        save = {"data": place}
        self.video("h264-aac.mp4", save=save, driver=self.presses((300, B)))
        self.assertEqual(len(save["data"]), 492)                               # Written whole now,
        self.assertEqual(self.word(save), 0)                                   # the switch on.


if __name__ == "__main__":
    unittest.main()

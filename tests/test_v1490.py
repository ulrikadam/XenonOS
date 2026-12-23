"""V1.49.0 (the user's "A, par la puce" then "Oui, commence", 10 December 2026): the graphics chip for programs
(docs/PUCE-PROGRAMMES.md, services chip_* of version 18). kernel/chip_check.c, built for the PC as the kernel
builds it, against real shaders (libxenon's cube example, carried in kernel/xe_draw.c) and the same made wrong on
purpose, one way at a time; chip_run's lists; and how the services are wired."""
import ctypes
import re
import struct
import unittest
from pathlib import Path

from native_video import load_renderer

ROOT = Path(__file__).resolve().parents[1]
XE_DRAW = (ROOT / "kernel/xe_draw.c").read_text(encoding="utf-8")
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
USER = (ROOT / "kernel/user.c").read_text(encoding="utf-8")
TEAM = (ROOT / "kernel/team.c").read_text(encoding="utf-8")
APP = (ROOT / "include/xo_app.h").read_text(encoding="utf-8")
CHECK = (ROOT / "kernel/chip_check.c").read_text(encoding="utf-8")

(OK, BAD_HEADER, BAD_CONSTANTS, BAD_PATCHES, BAD_FORMAT, BAD_CODE, MEMORY_EXPORT, FLOW, FETCH, EXPORT, RANGE, LIST,
 VALUE, ADDRESS, STATE) = range(15)
VERTEX, PIXEL = 0, 1
TEXTURE, STREAM, SHADERS, VS_CONSTANTS, PS_CONSTANTS, BOOL, BLEND, DEPTH, ALPHA, CULL, FILL, SCISSOR, CLEAR, DRAW, \
    SHOW = range(1, 16)
# libxenon's cube: position, normal, tangent (float3), colour (4 bytes), place in the picture (float2).
CUBE_FORMAT = [0, 0, 57, 3, 0, 57, 6, 0, 57, 10, 0, 6, 5, 0, 37]


def kernel_shader(name):
    body = re.search(r"static const u32 " + name + r"\[\d+\] = \{(.*?)\};", XE_DRAW, re.S).group(1)
    return b"".join(int(w, 16).to_bytes(4, "big") for w in re.findall(r"0x[0-9a-f]{8}", body))


CUBE_PS = kernel_shader("shader_3d_ps")
CUBE_VS = kernel_shader("shader_3d_vs")


class Layout(ctypes.Structure):
    _fields_ = [("code_at", ctypes.c_uint32), ("code_bytes", ctypes.c_uint32), ("program_control", ctypes.c_uint32),
                ("context_misc", ctypes.c_uint32), ("stride", ctypes.c_uint32)]


MEMORY = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32)
SHADER = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32,
                          ctypes.POINTER(ctypes.c_uint32))


class Rules(ctypes.Structure):
    _fields_ = [("context", ctypes.c_void_p), ("memory", MEMORY), ("shader", SHADER)]


# The program's memory for the lists: 1 MiB at 0x31000000, the chip's 0x10000000.
PROGRAM, CHIP_BASE, PROGRAM_BYTES = 0x31000000, 0x10000000, 0x100000


@MEMORY
def program_memory(context, address, size, align):
    if not address or not size or address % align or address < PROGRAM or address + size > PROGRAM + PROGRAM_BYTES:
        return 0
    return address - PROGRAM + CHIP_BASE


@SHADER
def two_shaders(context, number, kind, stride):
    if number == 1 and kind == VERTEX:
        stride[0] = 48
        return 1
    return 1 if number == 2 and kind == PIXEL else 0


def be(data, at):
    return struct.unpack_from(">I", data, at)[0]


def put(data, at, value):
    struct.pack_into(">I", data, at, value & 0xffffffff)


def cf_words(code, index):
    """(w0, w1) of control word `index`, as kernel/chip_check.c unpacks them."""
    d0, d1, d2 = struct.unpack_from(">III", code, (index // 2) * 12)
    return (d0, d1 & 0xffff) if index % 2 == 0 else ((d1 >> 16) | ((d2 << 16) & 0xffffffff), d2 >> 16)


def set_cf(code, index, w0, w1):
    at = (index // 2) * 12
    d0, d1, d2 = struct.unpack_from(">III", code, at)
    if index % 2 == 0:
        d0, d1 = w0, (d1 & 0xffff0000) | (w1 & 0xffff)
    else:
        d1 = (d1 & 0xffff) | ((w0 & 0xffff) << 16)
        d2 = ((w1 & 0xffff) << 16) | (w0 >> 16)
    struct.pack_into(">III", code, at, d0, d1, d2)


def control(code):
    """Every control word up to the first exec's code: (index, op, w0, w1)."""
    limit, out, index = len(code) // 12, [], 0
    while index < limit * 2:
        w0, w1 = cf_words(code, index)
        op = (w1 >> 12) & 15
        if op in (1, 2, 3, 4, 5, 6, 13, 14) and (w0 >> 12) & 7:
            limit = min(limit, w0 & 0xfff)
        out.append((index, op, w0, w1))
        index += 1
    return [c for c in out if c[0] < limit * 2]


def instructions(code):
    """(slot, is_fetch) of every instruction an exec runs."""
    found = []
    for _, op, w0, _ in control(code):
        if op in (1, 2, 3, 4, 5, 6, 13, 14):
            for i in range((w0 >> 12) & 7):
                found.append(((w0 & 0xfff) + i, ((w0 >> 16) >> (2 * i)) & 1))
    return found


class ChipCheck(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def layout(self, blob, kind, fmt=()):
        lay = Layout()
        f = (ctypes.c_uint32 * max(1, len(fmt)))(*fmt) if fmt else None
        return self.lib.xo_chip_shader_layout(bytes(blob), len(blob), kind, f, len(fmt) // 3, ctypes.byref(lay)), lay

    def code(self, blob, kind, fmt=()):
        code, lay = self.layout(blob, kind, fmt)
        self.assertEqual(code, OK)
        return bytearray(blob[lay.code_at:lay.code_at + lay.code_bytes])

    def micro(self, code, kind):
        at = ctypes.c_uint32(0)
        return self.lib.xo_chip_microcode(bytes(code), len(code), kind, ctypes.byref(at)), at.value

    # ---- the real shaders pass ----
    def test_real_shaders_pass(self):
        code, lay = self.layout(CUBE_PS, PIXEL)
        self.assertEqual((code, lay.stride), (OK, 0))
        self.assertEqual(self.micro(self.code(CUBE_PS, PIXEL), PIXEL)[0], OK)
        code, lay = self.layout(CUBE_VS, VERTEX, CUBE_FORMAT)
        self.assertEqual((code, lay.stride), (OK, 48))      # 12 * 3 + 4 + 8
        self.assertEqual(self.micro(self.code(CUBE_VS, VERTEX, CUBE_FORMAT), VERTEX)[0], OK)
        # Each kind is checked for its own: the pixel shader's code is not a vertex shader's, and back.
        self.assertNotEqual(self.micro(self.code(CUBE_VS, VERTEX, CUBE_FORMAT), PIXEL)[0], OK)

    # ---- what would make the chip write memory ----
    def test_memory_export_refused(self):
        code = self.code(CUBE_PS, PIXEL)
        exports = [s for s, fetch in instructions(code) if not fetch and (be(code, s * 12) >> 15) & 1]
        self.assertTrue(exports)
        for dest, verdict in ((32, MEMORY_EXPORT), (33, MEMORY_EXPORT), (37, MEMORY_EXPORT), (38, EXPORT),
                              (62, EXPORT), (61, OK), (3, OK)):
            bad = bytearray(code)
            put(bad, exports[0] * 12, (be(bad, exports[0] * 12) & ~0x3f) | dest)
            self.assertEqual(self.micro(bad, PIXEL)[0], verdict, dest)
        bad = bytearray(code)
        put(bad, exports[0] * 12, be(bad, exports[0] * 12) | 0x40)         # A relative export.
        self.assertEqual(self.micro(bad, PIXEL)[0], EXPORT)

    def test_alloc_of_memory_refused(self):
        for blob, kind, fmt in ((CUBE_PS, PIXEL, ()), (CUBE_VS, VERTEX, CUBE_FORMAT)):
            code = self.code(blob, kind, fmt)
            allocs = [c for c in control(code) if c[1] == 12]
            self.assertTrue(allocs)
            index, _, w0, w1 = allocs[0]
            set_cf(code, index, w0, (w1 & ~(3 << 9)) | (3 << 9))
            self.assertEqual(self.micro(code, kind), (MEMORY_EXPORT, index))

    def test_vertex_export_places(self):
        code = self.code(CUBE_VS, VERTEX, CUBE_FORMAT)
        exports = [s for s, fetch in instructions(code) if not fetch and (be(code, s * 12) >> 15) & 1]
        for dest, verdict in ((62, OK), (63, OK), (15, OK), (16, EXPORT), (61, EXPORT), (34, MEMORY_EXPORT)):
            bad = bytearray(code)
            put(bad, exports[0] * 12, (be(bad, exports[0] * 12) & ~0x3f) | dest)
            self.assertEqual(self.micro(bad, VERTEX)[0], verdict, dest)

    # ---- the flow ----
    def test_flow(self):
        code = self.code(CUBE_PS, PIXEL)
        words = control(code)
        last = [c for c in words if c[1]][-1]
        self.assertEqual(last[1], 2)                        # exec_end
        for op in (7, 8, 9, 10):                            # loops, calls, returns
            bad = bytearray(code)
            set_cf(bad, last[0], last[2], (last[3] & 0x0fff) | (op << 12))
            self.assertEqual(self.micro(bad, PIXEL)[0], FLOW, op)
        bad = bytearray(code)                               # No end: an exec instead of exec_end.
        set_cf(bad, last[0], last[2], (last[3] & 0x0fff) | (1 << 12))
        self.assertEqual(self.micro(bad, PIXEL)[0], FLOW)
        # A conditional jump (mupen64-360's shaders have one): to a word that was read, taken; past them, refused.
        spare = [c for c in words if c[1] in (0, 12) and c[0] < last[0]]      # A word before the end.
        self.assertTrue(spare)
        if spare:
            index = spare[0][0]
            for target, verdict in ((0, OK), (len(words) - 1, OK), (len(words), FLOW), (0x1fff, FLOW)):
                bad = bytearray(code)
                set_cf(bad, index, target, 11 << 12)
                self.assertEqual(self.micro(bad, PIXEL)[0], verdict, target)

    def test_range(self):
        code = self.code(CUBE_PS, PIXEL)
        index, op, w0, w1 = [c for c in control(code) if c[1] in (1, 2)][0]
        set_cf(code, index, (w0 & ~0xfff) | (len(code) // 12 - ((w0 >> 12) & 7) + 1), w1)
        self.assertEqual(self.micro(code, PIXEL)[0], RANGE)

    # ---- what the chip may read ----
    def test_texture_fetch_constants(self):
        code = self.code(CUBE_PS, PIXEL)
        fetches = [s for s, fetch in instructions(code) if fetch]
        self.assertTrue(fetches)
        at = fetches[0] * 12
        self.assertEqual(be(code, at) & 31, 1)              # A texture fetch.
        for constant, verdict in ((0, OK), (15, OK), (16, FETCH), (31, FETCH)):
            bad = bytearray(code)
            put(bad, at, (be(bad, at) & ~(31 << 20)) | (constant << 20))
            self.assertEqual(self.micro(bad, PIXEL)[0], verdict, constant)
        for op, verdict in ((24, OK), (2, FETCH), (20, FETCH), (0, FETCH)):    # A vertex fetch in a pixel shader.
            bad = bytearray(code)
            put(bad, at, (be(bad, at) & ~31) | op)
            self.assertEqual(self.micro(bad, PIXEL)[0], verdict, op)

    def test_vertex_fetch_constant(self):
        code = self.code(CUBE_VS, VERTEX, CUBE_FORMAT)
        full = [s for s, fetch in instructions(code) if fetch and be(code, s * 12) & 31 == 0
                and not (be(code, s * 12 + 4) >> 30) & 1]
        self.assertTrue(full)
        at = full[0] * 12
        self.assertEqual(((be(code, at) >> 20) & 31) * 3 + ((be(code, at) >> 25) & 3), 95)
        for index, sel, verdict in ((31, 2, OK), (31, 1, FETCH), (0, 0, FETCH), (31, 3, FETCH)):
            bad = bytearray(code)
            put(bad, at, (be(bad, at) & ~(127 << 20)) | (index << 20) | (sel << 25))
            self.assertEqual(self.micro(bad, VERTEX)[0], verdict, (index, sel))
        bad = bytearray(code)                               # The first fetch made "mini": nothing to inherit.
        put(bad, at + 4, be(bad, at + 4) | (1 << 30))
        self.assertEqual(self.micro(bad, VERTEX)[0], FETCH)

    # ---- libxenon's header, its constants, its patches ----
    def test_header(self):
        self.assertEqual(self.layout(b"\x10\x2b" + CUBE_PS[2:], PIXEL)[0], BAD_HEADER)
        self.assertEqual(self.layout(CUBE_PS[:32], PIXEL)[0], BAD_HEADER)
        self.assertEqual(self.layout(CUBE_PS + b"\0\0", PIXEL)[0], BAD_HEADER)
        self.assertEqual(self.layout(CUBE_PS, 2)[0], BAD_HEADER)
        bad = bytearray(CUBE_PS)
        put(bad, 24, len(bad) - 28)                         # Its data past the end.
        self.assertEqual(self.layout(bad, PIXEL)[0], BAD_HEADER)
        data = be(CUBE_PS, 24)
        for size, verdict in ((13, BAD_CODE), (0, BAD_CODE), (0x2004, BAD_CODE), (len(CUBE_PS) + 12 * 4, BAD_HEADER)):
            bad = bytearray(CUBE_PS)
            put(bad, data + 4, size - size % 12 if verdict == BAD_HEADER else size)
            self.assertEqual(self.layout(bad, PIXEL)[0], verdict, size)
        bad = bytearray(CUBE_PS)
        put(bad, 4, 0xfffffff0)                             # Its offset wraps.
        self.assertEqual(self.layout(bad, PIXEL)[0], BAD_HEADER)

    def test_constants(self):
        # The cube's shaders have no table of constants: one is added after the blob, as libxenon reads it
        # (Xe_pUploadShaderConstants: 20 bytes on, numbers then integers, each list ended by a count of 0).
        self.assertEqual(be(CUBE_PS, 20), 0)
        table = len(CUBE_PS) - 20
        good = bytearray(CUBE_PS + struct.pack(">HHI", 0, 4, 0) + struct.pack(">HH", 0, 0)
                         + struct.pack(">HH", 0x2300, 2) + bytes(12) + struct.pack(">HH", 0, 0))
        put(good, 20, table)
        self.assertEqual(self.layout(good, PIXEL)[0], OK)
        first = table + 20
        cases = [
            (first, ">HH", (600, 1)),                       # 600 * 4 numbers: past the chip's 2048.
            (first, ">HHI", (0, 4, 0x7ffffff0)),            # Read from past the blob.
            (first + 12, ">HH", (0x2200, 2)),               # An integer below the chip's first.
            (first + 12, ">HH", (0x2300 + 4 * 39, 2)),      # Past its forty words.
            (first + 12, ">HH", (0x2300, 40)),              # Its words past the blob.
        ]
        for at, form, values in cases:
            bad = bytearray(good)
            struct.pack_into(form, bad, at, *values)
            self.assertEqual(self.layout(bad, PIXEL)[0], BAD_CONSTANTS, values)
        bad = bytearray(good)
        put(bad, 20, len(bad) - 8)                          # The table itself past the end.
        self.assertEqual(self.layout(bad, PIXEL)[0], BAD_CONSTANTS)

    def test_format_and_patches(self):
        self.assertEqual(self.layout(CUBE_VS, VERTEX)[0], BAD_FORMAT)                       # No format.
        self.assertEqual(self.layout(CUBE_PS, PIXEL, CUBE_FORMAT)[0], BAD_FORMAT)           # A pixel shader's.
        self.assertEqual(self.layout(CUBE_VS, VERTEX, CUBE_FORMAT[:-1] + [99])[0], BAD_FORMAT)
        self.assertEqual(self.layout(CUBE_VS, VERTEX, CUBE_FORMAT * 3)[0], BAD_FORMAT)     # Fifteen elements.
        # A fetch of an element the format does not have: libxenon would stop (Xe_Fatal), and the chip with it.
        self.assertEqual(self.layout(CUBE_VS, VERTEX, CUBE_FORMAT[:-3])[0], BAD_PATCHES)
        data = be(CUBE_VS, 24)
        skip, count = be(CUBE_VS, data + 24), be(CUBE_VS, data + 28)
        self.assertTrue(count)
        patch = data + 32 + skip * 8
        bad = bytearray(CUBE_VS)
        put(bad, patch, (be(bad, patch) & ~0xfff) | 0xfff)     # An instruction past the code.
        self.assertEqual(self.layout(bad, VERTEX, CUBE_FORMAT)[0], BAD_PATCHES)
        bad = bytearray(CUBE_VS)
        put(bad, data + 28, 100)
        self.assertEqual(self.layout(bad, VERTEX, CUBE_FORMAT)[0], BAD_PATCHES)

    # ---- chip_run's lists ----
    def run_list(self, words):
        rules = Rules(None, program_memory, two_shaders)
        array = (ctypes.c_uint32 * max(1, len(words)))(*words)
        at = ctypes.c_uint32(0)
        code = self.lib.xo_chip_list(ctypes.cast(array, ctypes.c_void_p), len(words), ctypes.byref(rules),
                                     ctypes.byref(at))
        return code, at.value, list(array)

    @staticmethod
    def order(op, *values):
        return [(op << 24) | len(values), *values]

    def good(self):
        o = self.order
        return (o(TEXTURE, 0, PROGRAM, 64, 64, 64, 1, 0x221) + o(STREAM, PROGRAM + 0x10000, 48 * 6)
                + o(SHADERS, 1, 2) + o(VS_CONSTANTS, 0, 2, *range(8)) + o(PS_CONSTANTS, 255, 1, 1, 2, 3, 4)
                + o(BOOL, 1, 127, 1) + o(BLEND, 4, 0, 5, 1, 0, 0) + o(DEPTH, 1, 1, 3) + o(ALPHA, 1, 4, 0x3f000000)
                + o(CULL, 2) + o(FILL, 0, 0) + o(SCISSOR, 1, 0, 0, 1279, 719) + o(CLEAR, 0xff000000, 3)
                + o(DRAW, 4, 0, 2) + o(TEXTURE, 3, 0, 0, 0, 0, 0, 0) + o(SHOW, 0xff203040))

    def test_good_list_and_addresses(self):
        code, at, words = self.run_list(self.good())
        self.assertEqual((code, at), (OK, 0))
        self.assertEqual(words[2], CHIP_BASE)               # The texture's address: the chip's own now.
        self.assertEqual(words[9], CHIP_BASE + 0x10000)     # The vertices'.

    def test_lists_refused(self):
        o, g = self.order, self.good()
        cases = [
            ([0x63000000], LIST),                                               # Unknown order.
            (o(CULL, 1, 2), LIST),                                              # Too long.
            (o(TEXTURE, 0, PROGRAM, 64, 64, 64, 1), LIST),                      # Too short.
            ([(CULL << 24) | 5, 1], LIST),                                      # Past the list.
            (o(TEXTURE, 16, PROGRAM, 64, 64, 64, 1, 0), VALUE),
            (o(TEXTURE, 0, PROGRAM + 0x800, 64, 64, 64, 1, 0), ADDRESS),        # Not on a page of the chip.
            (o(TEXTURE, 0, PROGRAM + 0xff000, 64, 64, 64, 1, 0), ADDRESS),      # Past the program's memory.
            (o(TEXTURE, 0, PROGRAM, 64, 64, 48, 1, 0), VALUE),                  # Its row shorter than its width.
            (o(TEXTURE, 0, PROGRAM, 64, 64, 80, 1, 0), VALUE),                  # Not a multiple of 32.
            (o(TEXTURE, 0, PROGRAM, 64, 64, 64, 2, 0), VALUE),                  # Unknown format.
            (o(TEXTURE, 0, PROGRAM, 64, 64, 64, 1, 0x1000), VALUE),             # Unknown setting.
            (o(TEXTURE, 0, PROGRAM, 5000, 64, 5024, 1, 0), VALUE),
            (o(STREAM, 0x20000000, 64), ADDRESS),
            (o(STREAM, PROGRAM + 2, 64), ADDRESS),
            (o(SHADERS, 2, 1), VALUE),                                          # Kinds swapped.
            (o(SHADERS, 1, 3), VALUE),
            (o(VS_CONSTANTS, 255, 2, *range(8)), VALUE),
            (o(VS_CONSTANTS, 0, 2, *range(4)), VALUE),
            (o(BOOL, 0, 128, 1), VALUE),
            (o(BLEND, 32, 0, 0, 0, 0, 0), VALUE),
            (o(BLEND, 0, 8, 0, 0, 0, 0), VALUE),
            (o(DEPTH, 2, 0, 0), VALUE),
            (o(ALPHA, 0, 8, 0), VALUE),
            (o(CULL, 8), VALUE),
            (o(FILL, 0, 9), VALUE),
            (o(SCISSOR, 1, 10, 0, 5, 10), VALUE),
            (o(CLEAR, 0, 4), VALUE),
            (o(DRAW, 4, 0, 1), STATE),                                          # Nothing to draw with yet.
            (o(SHOW, 0) + o(CULL, 0), LIST),                                    # SHOW is the last order.
        ]
        for words, verdict in cases:
            self.assertEqual(self.run_list(words)[0], verdict, words)
        base = o(STREAM, PROGRAM, 48 * 6) + o(SHADERS, 1, 2)
        self.assertEqual(self.run_list(base + o(DRAW, 4, 0, 2))[0], OK)
        self.assertEqual(self.run_list(base + o(DRAW, 4, 0, 3))[0], ADDRESS)   # 9 vertices of 48 bytes: past 288.
        self.assertEqual(self.run_list(base + o(DRAW, 4, 1, 2))[0], ADDRESS)
        self.assertEqual(self.run_list(base + o(DRAW, 6, 0, 4))[0], OK)        # A strip: 2 + 4 vertices.
        self.assertEqual(self.run_list(base + o(DRAW, 6, 1, 4))[0], ADDRESS)
        self.assertEqual(self.run_list(base + o(DRAW, 7, 0, 1))[0], VALUE)     # Not a type libxenon draws.
        self.assertEqual(self.run_list(base + o(DRAW, 4, 0, 0))[0], VALUE)
        code, at, _ = self.run_list(g[:-2] + o(SHOW, 1) + o(CULL, 0))
        self.assertEqual((code, at), (LIST, len(g) - 2))
        self.assertEqual(self.run_list([0] * 0x40001)[0], LIST)

    def test_vertices(self):
        for kind, count, vertices in ((1, 5, 5), (2, 5, 10), (3, 5, 6), (4, 5, 15), (5, 5, 7), (6, 5, 7), (8, 5, 15),
                                      (13, 5, 20), (7, 5, 0), (4, 0, 0), (4, 0x100001, 0)):
            self.assertEqual(self.lib.xo_chip_vertices(kind, count), vertices, (kind, count))


class Wiring(unittest.TestCase):
    def test_version_and_requests(self):
        self.assertIn("#define XO_API_VERSION 23u", APP)
        self.assertIn("XO_REQUEST_DOC_SIZE_FAR, XO_REQUEST_DOC_READ_FAR,\n", APP)
        self.assertIn("XO_REQUEST_CHIP_START, XO_REQUEST_CHIP_SHADER, XO_REQUEST_CHIP_RUN, XO_REQUEST_CHIP_END,\n", APP)   # V1.85.0: one after.
        self.assertIn("xo_user_chip_start, xo_user_chip_shader, xo_user_chip_run,", APP)
        self.assertIn("XO_REQUEST_CHIP_RUN == CALL_CHIP_RUN", MAIN)

    def test_program_memory_checked(self):
        """A program without rights: the shader, its format and the list in its own memory (kernel/user.c); the
        addresses in the list its own too, checked by thread 0 for the program served."""
        case = USER[USER.index("case XO_REQUEST_CHIP_SHADER:"):USER.index("case XO_REQUEST_CHIP_RUN:")]
        self.assertIn("values[0] = xo_user_memory(program, a, b, 4);", case)
        self.assertIn("values[3] = e ? xo_user_memory(program, d, e * 12u, 4) : 0;", case)
        run = USER[USER.index("case XO_REQUEST_CHIP_RUN:"):]
        self.assertIn("values[0] = xo_user_memory(program, a, b * 4u, 4);", run[:400])
        self.assertIn("case CALL_CHIP_RUN: return api_chip_run(v[0], v[1], serving);", MAIN)
        memory = MAIN[MAIN.index("static u32 chip_memory("):MAIN.index("static u32 chip_shader_of(")]
        self.assertIn("opened[program].protected) return xo_user_memory(program, address, bytes, align);", memory)
        self.assertNotIn("XO_REQUEST_CHIP", TEAM)          # Never while the program's tasks run.

    def test_read_once_then_checked(self):
        run = MAIN[MAIN.index("static u32 api_chip_run(u32 list, u32 words, u32 program) {"):MAIN.index("static void api_chip_end(void) {")]
        copy = run.index("chip_copy[i] = ((const volatile u32 *)list)[i];")
        self.assertLess(copy, run.index("xo_chip_list(chip_copy"))
        self.assertLess(run.index("xo_chip_list(chip_copy"), run.index("xo_xe_chip_run(chip_copy"))
        shader = XE_DRAW[XE_DRAW.index("u32 xo_xe_chip_shader("):XE_DRAW.index("u32 xo_xe_chip_kind(")]
        order = [shader.index(s) for s in ("memcpy(copy, given, bytes);", "xo_chip_shader_layout(copy",
                                           "Xe_LoadShaderFromMemory(xe, copy)", "Xe_ShaderApplyVFetchPatches",
                                           "xo_chip_microcode((const u8 *)sh->shader_instance[0]")]
        self.assertEqual(order, sorted(order))

    def test_chip_code_outside_libxenon(self):
        """The new code stands after libxenon's marks, calls libxenon's functions only, and sets every slot a
        program's shader may read at each list; the chip is done before the answer."""
        chip = XE_DRAW[XE_DRAW.index("/* ---- V1.49.0 (the user's \"A, par la puce\""):]
        self.assertGreater(XE_DRAW.index("/* ---- V1.49.0 (the user's \"A, par la puce\""),
                           XE_DRAW.rindex("LIBXENON-END"))
        for forbidden in ("rput", "xo_xe_put(", "xo_mmio", "__asm__"):
            self.assertNotIn(forbidden, chip)
        run = chip[chip.index("u32 xo_xe_chip_run("):]
        self.assertIn("for (int slot = 0; slot < (int)XO_CHIP_TEXTURES; ++slot) Xe_SetTexture(xe, slot, &chip->empty);",
                      run)
        self.assertIn("Xe_SetStreamSource(xe, 0, &chip->nothing, 0, 4);", run)
        self.assertIn("if (!shown) Xe_Sync(xe);", run)
        self.assertIn("chip_off();", XE_DRAW[XE_DRAW.index("void xo_xe_scene_end(void) {"):][:200])

    def test_refused_flow_ops(self):
        micro = CHECK[CHECK.index("u32 xo_chip_microcode("):CHECK.index("/* ---- a list of orders ---- */")]
        self.assertIn("default:                    /* Loops, calls, returns: not taken yet. */", micro)
        self.assertIn("if (((w1[half] >> 9) & 3u) == 3u) return refuse_at(at, where, XO_CHIP_MEMORY_EXPORT);", micro)


if __name__ == "__main__":
    unittest.main()

"""GC.XOA (GPL-2.0): the test pattern ("mire") of the trials essai_dol.py and essai_disque.py, and of GC.XOA in the
kit's simulator: its build, its disc file, the picture it must give and the comparison.

  build() -> Built: essais/programmes/mire.c (with crt0.S and demo_asm.S) compiled by Zig for the Gekko with
      -target powerpc-freestanding-eabi -mcpu=750 (integers only, no C library), linked by ld.lld from 0x80003100
      with a script of its own (code, constants, data, then the BSS and a 64 KiB stack), and made a .dol of three
      sections (.text, .rodata, .data) and a BSS, as YAGCD chapter 14 lays it out (ppc.dol). Kept in
      build/gc-mire.dol.
  block_file() -> bytes: MIRE.BIN, the 128 x 96 picture (YUV 4:2:2) the program reads from a disc.
  expected(count, block) -> numpy (480, 640, 3) uint8: the picture the program shows after its handler counted
      `count` fields; `block` the file's bytes when it read it, else None (the blue block). Each point's YUV is
      what mire.c writes (the same integer formula for the bars: the pattern's own definition); its colour by the
      BT.601 conversion in floating point here, rounded, never by src/vi.c's integers: a point may differ by 1.
  compare(image, want) -> [(region, largest difference, points off by more than 1)].
  RESULTS: the words the program leaves at physical 0x1800 (results(lib))."""
import struct
import subprocess
import sys
from pathlib import Path

import numpy

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path.insert(0, str(HERE))
import ppc  # noqa: E402

ZIG = ppc.ZIG
BUILD = ROOT / "build"
WORK = BUILD / "mire"
PROGRAMMES = HERE / "programmes"
ORIGIN = 0x80003100
TARGET = ["-target", "powerpc-freestanding-eabi", "-mcpu=750"]
FLAGS = ["-O2", "-g0", "-fomit-frame-pointer", "-ffreestanding", "-fno-builtin", "-nostdinc", "-fno-pic", "-std=c11",
         "-Wall", "-Wextra", "-Wshadow", "-Werror"]
SOURCES = ("crt0.S", "demo_asm.S", "mire.c")
WIDTH, HEIGHT = 640, 480
BLOCK_X, BLOCK_Y, BLOCK_W, BLOCK_H = 256, 372, 128, 96
BLOCK_BYTES = BLOCK_W * BLOCK_H * 2
RESULTS_AT = 0x1800
RESULTS = ["magic", "fields", "disc", "bytes", "crc", "disr", "code", "drawn", "ready", "arena", "fst", "data", "bss"]
MAGIC = 0x4D495245
DATA_SUM = sum((0x13579BDF, 0x2468ACE0, 0x0F1E2D3C, 0x4B5A6978, 0x8796A5B4, 0xC3D2E1F0, 0x01234567, 0x89ABCDEF)) & 0xFFFFFFFF
CRC_TABLE_1 = 0x77073096                # the CRC-32 table's word 1
REGIONS = [("barres de couleur", 0, 120), ("rampe de gris", 120, 200), ("damier", 200, 280),
           ("lignes d'un point", 280, 320), ("compteur des demi-images", 320, 360), ("bas, bloc du disque", 360, 480)]
BARS = [(255, 255, 255), (255, 255, 0), (0, 255, 255), (0, 255, 0), (255, 0, 255), (255, 0, 0), (0, 0, 255), (0, 0, 0)]

SCRIPT = """/* GC.XOA (GPL-2.0): the test pattern's sections (essais/mire.py): a .dol of code, constants and data. */
SECTIONS
{
  . = 0x%08X;
  .text : { *(.text.crt0) *(.text .text.*) }
  . = ALIGN(32);
  .rodata : { *(.rodata .rodata.*) *(.sdata2 .sdata2.*) *(.sbss2 .sbss2.*) }
  . = ALIGN(32);
  .data : { *(.data .data.*) *(.sdata .sdata.*) }
  . = ALIGN(32);
  .bss : {
    __bss_start = .;
    *(.sbss .sbss.*) *(.bss .bss.*) *(COMMON)
    . = ALIGN(32);
    __bss_end = .;
    . += 0x10000;
    _stack_top = .;
  }
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.gnu.attributes) *(.PPC.EMB.apuinfo) }
}
""" % ORIGIN


class Built:
    """The program: its .dol, its sections [(name, address, bytes)], its BSS (address, size), entry, symbols."""

    def __init__(self, dol, sections, bss, entry, symbols, commands):
        self.dol = dol
        self.sections = sections
        self.bss = bss
        self.entry = entry
        self.symbols = symbols
        self.commands = commands


def _run(command):
    r = subprocess.run([str(c) for c in command], capture_output=True, text=True)
    if r.returncode or r.stderr.strip():
        raise RuntimeError(" ".join(str(c) for c in command[:6]) + " ...\n" + r.stdout + r.stderr)


def _sections(data):
    """A linked ELF's sections (32-bit, big-endian): {name: (type, address, offset, size)}."""
    shoff, = struct.unpack_from(">I", data, 0x20)
    shentsize, shnum, shstrndx = struct.unpack_from(">HHH", data, 0x2E)
    heads = [struct.unpack_from(">IIIIIIIIII", data, shoff + i * shentsize) for i in range(shnum)]
    names_at = heads[shstrndx][4]
    out = {}
    for name, kind, _, address, offset, size, _, _, _, _ in heads:
        end = data.index(b"\0", names_at + name)
        out[data[names_at + name:end].decode()] = (kind, address, offset, size)
    return out


def build():
    """mire.c and its assembly built for the Gekko with -target powerpc-freestanding-eabi, linked, made a .dol."""
    WORK.mkdir(parents=True, exist_ok=True)
    objects, commands = [], []
    for i, name in enumerate(SOURCES):
        obj = WORK / ("%02d_%s.o" % (i, Path(name).stem))
        command = [ZIG, "cc", *TARGET, *FLAGS, "-c", PROGRAMMES / name, "-o", obj]
        _run(command)
        objects.append(obj)
        commands.append(command)
    script = WORK / "mire.ld"
    script.write_text(SCRIPT, encoding="utf-8")
    elf = WORK / "mire.elf"
    command = [ZIG, "ld.lld", "-m", "elf32ppc", "--build-id=none", "--no-undefined", "-T", script, *objects, "-o", elf]
    _run(command)
    commands.append(command)
    data = elf.read_bytes()
    if data[:6] != b"\x7fELF\x01\x02":
        raise RuntimeError("mire.elf : pas un ELF 32 bits poids fort d'abord")
    machine, = struct.unpack_from(">H", data, 0x12)
    if machine != 20:                                   # EM_PPC
        raise RuntimeError("mire.elf : pas du PowerPC (machine %d)" % machine)
    found = _sections(data)
    sections = []
    for name in (".text", ".rodata", ".data"):
        kind, address, offset, size = found.get(name, (0, 0, 0, 0))
        if size:
            sections.append((name, address, data[offset:offset + size]))
    _, symbols = ppc.read_elf(data, ORIGIN)
    bss = (symbols["__bss_start"], symbols["_stack_top"] - symbols["__bss_start"])
    entry = symbols["_start"]
    dol = ppc.dol([(address, body + bytes(-len(body) % 32), name == ".text") for name, address, body in sections],
                  entry, bss)
    (BUILD / "gc-mire.dol").write_bytes(dol)
    return Built(dol, sections, bss, entry, symbols, commands)


# ---------------------------------------------------------------- the pattern's colours
def yuv(r, g, b):
    """mire.c's integer BT.601 (the pattern's definition): (Y, U, V) of a colour."""
    y = ((16 << 16) + 16829 * r + 33039 * g + 6416 * b + 32768) >> 16
    u = ((128 << 16) + 28784 * b + 32768 - 9714 * r - 19071 * g) >> 16
    v = ((128 << 16) + 28784 * r + 32768 - 24103 * g - 4681 * b) >> 16
    return y, u, v


def rgb_of(Y, U, V):
    """YUV 4:2:2 planes (Y (h, w), U and V (h, w / 2)) as RGB by BT.601 (Y 16-235, U and V 16-240) in floating
    point: numpy (h, w, 3) uint8."""
    y = Y.astype(numpy.float64) - 16.0
    u = numpy.repeat(U, 2, axis=1).astype(numpy.float64) - 128.0
    v = numpy.repeat(V, 2, axis=1).astype(numpy.float64) - 128.0
    k = 255.0 / 219.0
    r = k * y + 1.596026786 * v
    g = k * y - 0.391762290 * u - 0.812967647 * v
    b = k * y + 2.017232143 * u
    out = numpy.stack([r, g, b], axis=-1)
    return numpy.clip(numpy.floor(out + 0.5), 0, 255).astype(numpy.uint8)


def block_file():
    """MIRE.BIN: 128 x 96 points of a smooth picture of ours (red across, green down, blue on the diagonal),
    YUV 4:2:2: each point its Y, each pair the U and V of its left point; 24 576 bytes."""
    out = bytearray()
    for line in range(BLOCK_H):
        for x in range(0, BLOCK_W, 2):
            pair = []
            for k in (0, 1):
                r = (2 * (x + k)) & 255
                g = line * 255 // (BLOCK_H - 1)
                b = (255 - abs(x + k - line) * 2) if abs(x + k - line) < 128 else 0
                pair.append((r, g, b))
            y0, u, v = yuv(*pair[0])
            y1, _, _ = yuv(*pair[1])
            out += bytes((y0, u, y1, v))
    return bytes(out)


def planes(count, block):
    """The YUV planes the program writes after `count` fields: Y (480, 640), U and V (480, 320)."""
    Y = numpy.zeros((HEIGHT, WIDTH), dtype=numpy.int32)
    U = numpy.full((HEIGHT, WIDTH // 2), 128, dtype=numpy.int32)
    V = numpy.full((HEIGHT, WIDTH // 2), 128, dtype=numpy.int32)
    xs = numpy.arange(WIDTH)
    for i, colour in enumerate(BARS):
        y, u, v = yuv(*colour)
        Y[0:120, 80 * i:80 * i + 80] = y
        U[0:120, 40 * i:40 * i + 40] = u
        V[0:120, 40 * i:40 * i + 40] = v
    Y[120:200, :] = 16 + (219 * xs + 319) // 639
    rows = numpy.arange(200, 280)[:, None]
    Y[200:280, :] = numpy.where(((xs[None, :] // 16 + (rows - 200) // 16) & 1) == 1, 16, 235)
    Y[280:320, :] = numpy.where(xs % 2 == 0, 235, 16)
    lit = 640 if count > 160 else 4 * count
    Y[320:360, :] = numpy.where(xs < lit, 235, 64)
    Y[360:480, :] = 16
    if block is None:
        Y[BLOCK_Y:BLOCK_Y + BLOCK_H, BLOCK_X:BLOCK_X + BLOCK_W] = 41
        U[BLOCK_Y:BLOCK_Y + BLOCK_H, BLOCK_X // 2:(BLOCK_X + BLOCK_W) // 2] = 240
        V[BLOCK_Y:BLOCK_Y + BLOCK_H, BLOCK_X // 2:(BLOCK_X + BLOCK_W) // 2] = 110
    else:
        raw = numpy.frombuffer(block, dtype=numpy.uint8).reshape(BLOCK_H, BLOCK_W // 2, 4).astype(numpy.int32)
        Y[BLOCK_Y:BLOCK_Y + BLOCK_H, BLOCK_X:BLOCK_X + BLOCK_W:2] = raw[:, :, 0]
        Y[BLOCK_Y:BLOCK_Y + BLOCK_H, BLOCK_X + 1:BLOCK_X + BLOCK_W:2] = raw[:, :, 2]
        U[BLOCK_Y:BLOCK_Y + BLOCK_H, BLOCK_X // 2:(BLOCK_X + BLOCK_W) // 2] = raw[:, :, 1]
        V[BLOCK_Y:BLOCK_Y + BLOCK_H, BLOCK_X // 2:(BLOCK_X + BLOCK_W) // 2] = raw[:, :, 3]
    return Y, U, V


def expected(count, block=None):
    return rgb_of(*planes(count, block))


def compare(image, want):
    """`image` (a Pillow RGB picture of 640 x 480) against `want`: [(region, largest difference, points off by more
    than 1)] for each band of rows, then the whole."""
    got = numpy.asarray(image.convert("RGB"), dtype=numpy.int32)
    if got.shape != want.shape:
        return [("taille %dx%d au lieu de %dx%d" % (got.shape[1], got.shape[0], want.shape[1], want.shape[0]), 255,
                 want.shape[0] * want.shape[1])]
    diff = numpy.abs(got - want.astype(numpy.int32)).max(axis=-1)
    out = [(name, int(diff[a:b].max()), int((diff[a:b] > 1).sum())) for name, a, b in REGIONS]
    out.append(("toute l'image", int(diff.max()), int((diff > 1).sum())))
    return out


def lit_points(image, row=340):
    """The bar of the counter in the picture: its white points (all channels above 200) on `row`."""
    got = numpy.asarray(image.convert("RGB"), dtype=numpy.int32)[row]
    return int((got.min(axis=-1) > 200).sum())


def results(lib):
    """The program's words at physical 0x1800, by name."""
    import ctypes
    out = ctypes.create_string_buffer(4 * len(RESULTS))
    lib.m_save(RESULTS_AT, out, 4 * len(RESULTS))
    return dict(zip(RESULTS, struct.unpack(">%dI" % len(RESULTS), out.raw)))

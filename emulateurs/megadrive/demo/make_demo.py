"""Makes essais/DEMO.MD: a Mega Drive program of our own (no one's game), to try MD.XOA with: a blue screen with
white bands and a green bar, a red square moved by the pad's cross, the PSG's note while A, B or C is held, the
YM2612's note (FM) while START is held. Written in 68000 machine code by a small assembler of the few instructions
it needs (below), checked by running it in MD.XOA on the PC (essai_pc.py -).

    python make_demo.py      -> essais/DEMO.MD (32 KiB) and its SHA-256's start

Written for XenonOS, GPL-2.0.
"""
import hashlib
import struct
from pathlib import Path

HERE = Path(__file__).resolve().parent
SIZE = 32 * 1024
ENTRY = 0x200
# Work RAM: the square's place and the picture's flag (set by the vertical blank's interrupt).
X, Y, VBL = 0xFF0000, 0xFF0002, 0xFF0004
VDP_DATA, VDP_CTRL, PSG, YM_A0, YM_D0 = 0xC00000, 0xC00004, 0xC00011, 0xA04000, 0xA04001
PAD_DATA, PAD_CTRL = 0xA10003, 0xA10009

MOVE_SIZE = {"b": 1, "w": 3, "l": 2}
SIZE_BITS = {"b": 0, "w": 1, "l": 2}
COND = {"ra": 0, "hi": 2, "ls": 3, "cc": 4, "cs": 5, "ne": 6, "eq": 7, "pl": 10, "mi": 11, "ge": 12, "lt": 13,
        "gt": 14, "le": 15}


class Asm:
    """68000 machine code at `base`. Operands: ("d", n) Dn, ("a", n) An, ("ind", n) (An), ("abs", address)
    (a long absolute address), ("imm", value)."""

    def __init__(self, base):
        self.base, self.code, self.labels, self.fixups = base, bytearray(), {}, []

    def here(self):
        return self.base + len(self.code)

    def word(self, v):
        self.code += struct.pack(">H", v & 0xFFFF)

    def long(self, v):
        self.code += struct.pack(">I", v & 0xFFFFFFFF)

    def label(self, name):
        self.labels[name] = self.here()

    @staticmethod
    def ea(op):
        kind = op[0]
        if kind == "d":
            return 0, op[1]
        if kind == "a":
            return 1, op[1]
        if kind == "ind":
            return 2, op[1]
        if kind == "abs":
            return 7, 1
        if kind == "imm":
            return 7, 4
        raise ValueError(op)

    def ext(self, op, size):
        if op[0] == "abs":
            self.long(op[1])
        elif op[0] == "imm":
            self.long(op[1]) if size == "l" else self.word(op[1] & (0xFF if size == "b" else 0xFFFF))

    def move(self, size, src, dst):
        sm, sr = self.ea(src)
        dm, dr = self.ea(dst)
        self.word(MOVE_SIZE[size] << 12 | dr << 9 | dm << 6 | sm << 3 | sr)
        self.ext(src, size)
        self.ext(dst, size)

    def moveq(self, value, dn):
        self.word(0x7000 | dn << 9 | (value & 0xFF))

    def lea(self, address, an):
        self.word(0x41F9 | an << 9)
        self.long(address)

    def quick(self, sub, size, q, dst):
        m, r = self.ea(dst)
        self.word(0x5000 | (q & 7) << 9 | sub << 8 | SIZE_BITS[size] << 6 | m << 3 | r)
        self.ext(dst, size)

    def immediate(self, base, size, value, dst):
        m, r = self.ea(dst)
        self.word(base | SIZE_BITS[size] << 6 | m << 3 | r)
        self.ext(("imm", value), size)
        self.ext(dst, size)

    def unary(self, base, size, dst):
        m, r = self.ea(dst)
        self.word(base | SIZE_BITS[size] << 6 | m << 3 | r)
        self.ext(dst, size)

    def btst(self, bit, dst):
        m, r = self.ea(dst)
        self.word(0x0800 | m << 3 | r)
        self.word(bit)
        self.ext(dst, "b")

    def or_d(self, size, src_dn, dst_dn):
        self.word(0x8000 | dst_dn << 9 | SIZE_BITS[size] << 6 | src_dn)

    def branch(self, cond, target):
        at = self.here()
        self.word(0x6000 | COND[cond] << 8)
        self.fixups.append((len(self.code), target, at + 2))
        self.word(0)

    def dbra(self, dn, target):
        at = self.here()
        self.word(0x51C8 | dn)
        self.fixups.append((len(self.code), target, at + 2))
        self.word(0)

    def finish(self):
        for offset, target, pc in self.fixups:
            struct.pack_into(">h", self.code, offset, self.labels[target] - pc)
        return bytes(self.code)

    # Shorthands.
    def addq(self, size, q, dst): self.quick(0, size, q, dst)
    def subq(self, size, q, dst): self.quick(1, size, q, dst)
    def addi(self, size, v, dst): self.immediate(0x0600, size, v, dst)
    def andi(self, size, v, dst): self.immediate(0x0200, size, v, dst)
    def tst(self, size, dst): self.unary(0x4A00, size, dst)
    def clr(self, size, dst): self.unary(0x4200, size, dst)
    def not_(self, size, dst): self.unary(0x4600, size, dst)
    def move_sr(self, value): self.word(0x46FC); self.word(value)
    def nop(self): self.word(0x4E71)
    def rte(self): self.word(0x4E73)


def D(n): return ("d", n)
def I(v): return ("imm", v)
def ABS(a): return ("abs", a)
A0_IND, A1_IND = ("ind", 0), ("ind", 1)


def vram_write(address):
    """The VDP's command to write its video memory from `address` on."""
    return 0x40000000 | (address & 0x3FFF) << 16 | address >> 14


def program():
    a = Asm(ENTRY)
    a.move_sr(0x2700)                               # No interrupts while starting.
    a.move("b", ABS(0xA10001), D(0))                # TMSS: a console with it wants "SEGA" written first.
    a.andi("b", 0x0F, D(0))
    a.branch("eq", "no_tmss")
    a.move("l", I(0x53454741), ABS(0xA14000))
    a.label("no_tmss")
    a.move("w", I(0x0100), ABS(0xA11100))           # The Z80 stopped, its bus ours (the YM2612 is reached so).
    a.move("w", I(0x0100), ABS(0xA11200))
    a.lea(VDP_DATA, 0)
    a.lea(VDP_CTRL, 1)
    # The VDP: display on, vertical interrupt, mode 5, 320 points; planes A 0xC000, B 0xE000, sprites 0xD800,
    # horizontal scroll 0xDC00, planes of 64 x 32, step 2, background colour 0.
    for reg in (0x8004, 0x8174, 0x8230, 0x8407, 0x856C, 0x8700, 0x8AFF, 0x8B00, 0x8C81, 0x8D37, 0x8F02, 0x9001,
                0x9100, 0x9200):
        a.move("w", I(reg), A1_IND)
    a.move("l", I(vram_write(0)), A1_IND)           # Video memory cleared.
    a.move("w", I(0x7FFF), D(0))
    a.label("clear")
    a.clr("w", A0_IND)
    a.dbra(0, "clear")
    a.move("l", I(0xC0000000), A1_IND)              # Colours: blue, white, red, green (----BBB-GGG-RRR-).
    for colour in (0x0A20, 0x0EEE, 0x000E, 0x00E0):
        a.move("w", I(colour), A0_IND)
    a.move("l", I(vram_write(0x20)), A1_IND)        # Tile 1 white, tiles 2 to 17 red, tile 18 green.
    for value, count in ((0x1111, 16), (0x2222, 256), (0x3333, 16)):
        a.move("w", I(count - 1), D(0))
        a.label("tiles%x" % value)
        a.move("w", I(value), A0_IND)
        a.dbra(0, "tiles%x" % value)
    for row, tile in ((1, 1), (26, 1), (20, 18)):   # Plane A: white bands at rows 1 and 26, a green bar at 20.
        a.move("l", I(vram_write(0xC000 + row * 128)), A1_IND)
        a.move("w", I(39), D(0))
        a.label("row%d" % row)
        a.move("w", I(tile), A0_IND)
        a.dbra(0, "row%d" % row)
    # The YM2612's channel 1: algorithm 7 (four operators heard), a plain bright sound, A4.
    ym = [(0x22, 0x00), (0x27, 0x00), (0x28, 0x00), (0x2B, 0x00)]
    ym += [(0x30 + 4 * k, v) for k, v in enumerate((0x01, 0x02, 0x01, 0x04))]          # Multiples.
    ym += [(0x40 + 4 * k, v) for k, v in enumerate((0x20, 0x28, 0x24, 0x1C))]          # Levels.
    ym += [(0x50 + 4 * k, 0x1F) for k in range(4)] + [(0x60 + 4 * k, 0x04) for k in range(4)]
    ym += [(0x70 + 4 * k, 0x02) for k in range(4)] + [(0x80 + 4 * k, 0x25) for k in range(4)]
    ym += [(0x90 + 4 * k, 0x00) for k in range(4)]
    ym += [(0xB0, 0x07), (0xB4, 0xC0), (0xA4, 0x22), (0xA0, 0x69)]
    for n, (reg, value) in enumerate(ym):
        ym_write(a, reg, value, "init%d" % n)
    a.move("w", I(150), ABS(X))
    a.move("w", I(100), ABS(Y))
    a.move("b", I(0x40), ABS(PAD_CTRL))             # The pad's TH line is ours.
    a.move_sr(0x2000)                               # Interrupts on.

    a.label("main")
    a.clr("w", ABS(VBL))
    a.label("wait")
    a.tst("w", ABS(VBL))
    a.branch("eq", "wait")
    a.move("b", I(0x40), ABS(PAD_DATA))             # TH high: C B right left down up.
    a.nop()
    a.nop()
    a.move("b", ABS(PAD_DATA), D(1))
    a.move("b", I(0x00), ABS(PAD_DATA))             # TH low: START A 0 0 down up.
    a.nop()
    a.nop()
    a.move("b", ABS(PAD_DATA), D(2))
    a.not_("b", D(1))                               # Pressed = 1.
    a.not_("b", D(2))
    for bit, size_op, place, name in ((0, "sub", Y, "up"), (1, "add", Y, "down"), (2, "sub", X, "left"),
                                      (3, "add", X, "right")):
        a.btst(bit, D(1))
        a.branch("eq", "not_" + name)
        (a.subq if size_op == "sub" else a.addq)("w", 2, ABS(place))
        a.label("not_" + name)
    a.move("b", D(1), D(3))                         # B or C (TH high), A (TH low): the PSG's note.
    a.andi("b", 0x30, D(3))
    a.move("b", D(2), D(4))
    a.andi("b", 0x10, D(4))
    a.or_d("b", 4, 3)
    a.branch("eq", "psg_off")
    for value in (0x8E, 0x0F, 0x90):                # Channel 1 of the PSG: about 440 Hz, loudest.
        a.move("b", I(value), ABS(PSG))
    a.branch("ra", "psg_done")
    a.label("psg_off")
    a.move("b", I(0x9F), ABS(PSG))
    a.label("psg_done")
    a.btst(5, D(2))                                 # START: the YM2612's note on, else off.
    a.branch("eq", "fm_off")
    ym_write(a, 0x28, 0xF0, "keyon")
    a.branch("ra", "fm_done")
    a.label("fm_off")
    ym_write(a, 0x28, 0x00, "keyoff")
    a.label("fm_done")
    a.move("l", I(vram_write(0xD800)), A1_IND)      # The square: sprite 0, 4 x 4 tiles from tile 2.
    a.move("w", ABS(Y), D(0))
    a.addi("w", 128, D(0))
    a.move("w", D(0), A0_IND)
    a.move("w", I(0x0F00), A0_IND)
    a.move("w", I(0x0002), A0_IND)
    a.move("w", ABS(X), D(0))
    a.addi("w", 128, D(0))
    a.move("w", D(0), A0_IND)
    a.branch("ra", "main")

    a.label("vblank")                               # Level 6: the vertical blank.
    a.move("w", I(1), ABS(VBL))
    a.rte()
    a.label("other")
    a.rte()
    return a


def ym_write(a, reg, value, name):
    """A register of the YM2612's first part, once it is no longer busy."""
    a.label("busy1_" + name)
    a.btst(7, ABS(YM_A0))
    a.branch("ne", "busy1_" + name)
    a.move("b", I(reg), ABS(YM_A0))
    a.label("busy2_" + name)
    a.btst(7, ABS(YM_A0))
    a.branch("ne", "busy2_" + name)
    a.move("b", I(value), ABS(YM_D0))


def text(value, length):
    return value.encode("ascii").ljust(length, b" ")[:length]


def main():
    a = program()
    code = a.finish()
    rom = bytearray(SIZE)
    vectors = [0x00FFFE00, ENTRY] + [a.labels["other"]] * 62
    vectors[30] = a.labels["vblank"]                # 0x78: level 6 autovector.
    struct.pack_into(">64I", rom, 0, *vectors)
    header = (text("SEGA MEGA DRIVE", 16) + text("(C)XENO 2026.DEC", 16) + text("XENONOS DEMO", 48) +
              text("XENONOS DEMO", 48) + text("GM 00000000-00", 14) + b"\0\0" + text("J", 16) +
              struct.pack(">IIII", 0, SIZE - 1, 0xFF0000, 0xFFFFFF) + text("", 12) + text("", 12) +
              text("", 40) + text("JUE", 16))
    assert len(header) == 0x100
    rom[0x100:0x200] = header
    rom[ENTRY:ENTRY + len(code)] = code
    checksum = sum(struct.unpack(">%dH" % ((SIZE - 0x200) // 2), rom[0x200:])) & 0xFFFF
    struct.pack_into(">H", rom, 0x18E, checksum)
    out = HERE / "DEMO.MD"
    out.write_bytes(rom)
    print("%s : %d octets (code %d), empreinte %s" % (out, len(rom), len(code), hashlib.sha256(rom).hexdigest()[:8]))


if __name__ == "__main__":
    main()

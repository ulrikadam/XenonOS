"""DEMO.SMS: a small Master System program of our own (no game of anyone), to try SMS.XOA on the PC and on the
console: coloured bars (the VDP's mode 4: its registers, palette, patterns, name table), a white square moved by
the first pad (a sprite, the pad's port, the frame interrupt), a note while button 1 is held (the PSG).

    python make_demo.py [out.sms]          -> DEMO.SMS beside this script by default

Written for XenonOS, GPL-2.0. A tiny Z80 assembler: each instruction as its bytes, the jumps by labels.
"""
import struct
import sys
from pathlib import Path


class Asm:
    def __init__(self):
        self.rom = bytearray(32768)
        self.at = 0
        self.labels = {}
        self.fixes = []                     # (where, label, kind: "rel" or "abs")

    def org(self, address):
        self.at = address

    def label(self, name):
        self.labels[name] = self.at

    def b(self, *data):
        for x in data:
            self.rom[self.at] = x & 0xFF
            self.at += 1

    def w(self, value):
        self.b(value & 0xFF, value >> 8)

    def abs16(self, opcode, label):         # JP nn, CALL nn, LD HL,nn ... with a label
        self.b(opcode)
        self.fixes.append((self.at, label, "abs"))
        self.w(0)

    def jr(self, opcode, label):            # JR e, JR NZ,e, JR Z,e
        self.b(opcode)
        self.fixes.append((self.at, label, "rel"))
        self.b(0)

    def finish(self):
        for where, label, kind in self.fixes:
            target = self.labels[label]
            if kind == "abs":
                self.rom[where:where + 2] = struct.pack("<H", target)
            else:
                offset = target - (where + 1)
                assert -128 <= offset <= 127, label
                self.rom[where] = offset & 0xFF


# Mnemonics used (their bytes): DI F3, EI FB, IM 1 ED56, HALT 76, RETI ED4D, RETN ED45, PUSH AF F5, POP AF F1,
# LD SP,nn 31, LD A,n 3E, LD B,n 06, LD C,n 0E, LD B,A 47, LD A,(nn) 3A, LD (nn),A 32, INC A 3C, DEC A 3D,
# OUT (n),A D3, IN A,(n) DB, OTIR EDB3, BIT b,B CB(40+8b), JR e 18, JR NZ,e 20, JP nn C3, LD HL,nn 21.
VDP_DATA, VDP_CTRL, PSG, PAD1 = 0xBE, 0xBF, 0x7F, 0xDC
X_AT, Y_AT = 0xC000, 0xC001


def out(a, port, value):
    a.b(0x3E, value, 0xD3, port)            # LD A,value ; OUT (port),A


def vdp_address(a, address):                # the VDP's address, then what is written goes there
    out(a, VDP_CTRL, address & 0xFF)
    out(a, VDP_CTRL, address >> 8)


def otir(a, label, count, port):            # LD HL,label ; LD C,port ; (LD B,n ; OTIR) as many as needed
    a.abs16(0x21, label)
    a.b(0x0E, port)
    while count > 0:
        n = min(count, 256)
        a.b(0x06, n & 0xFF, 0xED, 0xB3)
        count -= n


def build():
    a = Asm()
    a.org(0x0000)
    a.b(0xF3, 0xED, 0x56)                   # DI ; IM 1
    a.abs16(0xC3, "main")
    a.org(0x0038)                           # The frame interrupt: its status read (which acknowledges it).
    a.b(0xF5, 0xDB, VDP_CTRL, 0xF1, 0xFB, 0xED, 0x4D)
    a.org(0x0066)                           # PAUSE: nothing.
    a.b(0xED, 0x45)

    a.org(0x0100)
    a.label("main")
    a.b(0x31, 0xF0, 0xDF)                   # LD SP,$DFF0
    otir(a, "registers", 22, VDP_CTRL)
    vdp_address(a, 0xC000)                  # The palette.
    otir(a, "palette", 32, VDP_DATA)
    vdp_address(a, 0x4000)                  # The patterns, from 0.
    otir(a, "patterns", 512, VDP_DATA)
    vdp_address(a, 0x7800)                  # The name table, at $3800.
    otir(a, "names", 32 * 24 * 2, VDP_DATA)
    out(a, PSG, 0x8E)                       # Tone 0: period $0FE (about 440 Hz); every voice silent.
    out(a, PSG, 0x0F)
    for silent in (0x9F, 0xBF, 0xDF, 0xFF):
        out(a, PSG, silent)
    a.b(0x3E, 124, 0x32, X_AT & 0xFF, X_AT >> 8)
    a.b(0x3E, 90, 0x32, Y_AT & 0xFF, Y_AT >> 8)
    out(a, VDP_CTRL, 0xE0)                  # Register 1: the display on, the frame interrupt on.
    out(a, VDP_CTRL, 0x81)
    a.b(0xFB)                               # EI

    a.label("loop")
    a.b(0x76)                               # HALT: until the frame interrupt.
    a.b(0xDB, PAD1, 0x47)                   # IN A,($DC) ; LD B,A   (a button held reads 0)
    for bit, at, step in ((0, Y_AT, 0x3D), (1, Y_AT, 0x3C), (2, X_AT, 0x3D), (3, X_AT, 0x3C)):
        skip = "skip%d" % bit
        a.b(0xCB, 0x40 + 8 * bit)           # BIT bit,B
        a.jr(0x20, skip)                    # JR NZ: not held
        a.b(0x3A, at & 0xFF, at >> 8, step, 0x32, at & 0xFF, at >> 8)   # LD A,(at) ; INC/DEC A ; LD (at),A
        a.label(skip)
    a.b(0xCB, 0x40 + 8 * 4)                 # BIT 4,B: button 1
    a.b(0x3E, 0x9F)                         # LD A,$9F (silent)
    a.jr(0x20, "quiet")
    a.b(0x3E, 0x90)                         # LD A,$90 (loudest)
    a.label("quiet")
    a.b(0xD3, PSG)
    vdp_address(a, 0x7F00)                  # The sprites' table at $3F00: the first one's line, then the end.
    a.b(0x3A, Y_AT & 0xFF, Y_AT >> 8, 0xD3, VDP_DATA)
    out(a, VDP_DATA, 0xD0)
    vdp_address(a, 0x7F80)                  # Its column and pattern.
    a.b(0x3A, X_AT & 0xFF, X_AT >> 8, 0xD3, VDP_DATA)
    out(a, VDP_DATA, 15)
    a.abs16(0xC3, "loop")

    a.org(0x1000)
    a.label("registers")                    # Mode 4, 192 lines, display off; tables at $3800 and $3F00.
    for number, value in enumerate((0x06, 0x80, 0xFF, 0xFF, 0xFF, 0xFF, 0xFB, 0x00, 0x00, 0x00, 0xFF)):
        a.b(value, 0x80 | number)
    a.label("palette")                      # --BBGGRR: the bars, then the sprites' (16: the border, 31: white).
    a.b(0x00, 0x03, 0x0B, 0x0F, 0x0C, 0x3C, 0x30, 0x33, 0x23, 0x2B, 0x15, 0x2A, 0x3A, 0x0E, 0x38, 0x3F)
    a.b(0x00, *([0x15] * 14), 0x3F)
    a.label("patterns")                     # Pattern n: every point of colour n (4 planes a row, 8 rows).
    for n in range(16):
        for _ in range(8):
            a.b(*[0xFF if n >> plane & 1 else 0x00 for plane in range(4)])
    a.label("names")                        # 32 x 24: bars of two columns; the middle rows the other way.
    for row in range(24):
        for col in range(32):
            n = 1 + (col // 2) % 15
            if 10 <= row < 14:
                n = 16 - n
            a.b(n, 0x00)

    a.finish()
    rom = a.rom
    rom[0x7FF0:0x7FF8] = b"TMR SEGA"
    total = sum(rom[0:0x7FF0]) & 0xFFFF
    rom[0x7FFA:0x7FFC] = struct.pack("<H", total)
    rom[0x7FFF] = 0x4C                      # Master System, export; 32 KiB.
    return bytes(rom)


def main():
    target = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parent / "DEMO.SMS"
    target.write_bytes(build())
    print("%s : %d octets" % (target, target.stat().st_size))


if __name__ == "__main__":
    main()

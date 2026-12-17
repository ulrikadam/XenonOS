"""Makes essais/DEMO.GB: a Game Boy program of ours (32 KiB), no one's game, for GB.XOA's essays and for the console
(beside GB.XOA, it is played when no game is given). Written by a small assembler of the Game Boy's processor (the
SM83) below, for the few instructions it needs.

    python make_demo.py

What it does: a background of light and dark bands, a black square that the cross moves, a note (the first sound
channel, 440 Hz) while A is held. The square's place is kept in the cartridge's memory (MBC1, 8 KiB with a
battery): the game started again (with its memory kept by GB.XOA) puts the square back where it was. Its header
has no Nintendo logo (no boot program reads it: Gambatte starts the game where the boot program would leave it).
Written for XenonOS, GPL-2.0.
"""
from pathlib import Path

HERE = Path(__file__).resolve().parent


class Asm:
    def __init__(self, origin):
        self.code = bytearray()
        self.origin = origin
        self.labels = {}
        self.fixes = []                         # (offset, label, kind)

    def here(self):
        return self.origin + len(self.code)

    def label(self, name):
        self.labels[name] = self.here()

    def b(self, *values):
        self.code += bytes(values)

    def jr(self, opcode, label):                # 0x18 jr, 0x20 nz, 0x28 z, 0x30 nc, 0x38 c
        self.b(opcode, 0)
        self.fixes.append((len(self.code) - 1, label, "rel"))

    def jp(self, label):
        self.b(0xC3, 0, 0)
        self.fixes.append((len(self.code) - 2, label, "abs"))

    def ld_hl(self, value):
        self.b(0x21, value & 0xFF, value >> 8)

    def ld_de_label(self, label):
        self.b(0x11, 0, 0)
        self.fixes.append((len(self.code) - 2, label, "abs"))

    def ld_a_mem(self, address):
        self.b(0xFA, address & 0xFF, address >> 8)

    def ld_mem_a(self, address):
        self.b(0xEA, address & 0xFF, address >> 8)

    def ldh_a(self, port):                      # ld a,(0xFF00+port)
        self.b(0xF0, port)

    def ldh_to(self, port):                     # ld (0xFF00+port),a
        self.b(0xE0, port)

    def finish(self):
        for at, label, kind in self.fixes:
            target = self.labels[label]
            if kind == "rel":
                delta = target - (self.origin + at + 1)
                assert -128 <= delta <= 127, label
                self.code[at] = delta & 0xFF
            else:
                self.code[at] = target & 0xFF
                self.code[at + 1] = target >> 8
        return bytes(self.code)


LY, LCDC, P1, NR10, NR11, NR12, NR13, NR14, NR50, NR51, NR52, BGP, OBP0, OBP1 = (
    0x44, 0x40, 0x00, 0x10, 0x11, 0x12, 0x13, 0x14, 0x24, 0x25, 0x26, 0x47, 0x48, 0x49)


def program():
    a = Asm(0x150)
    a.b(0xF3)                                   # di
    a.b(0x31, 0xFE, 0xFF)                       # ld sp,0xFFFE
    a.label("wait_vblank")
    a.ldh_a(LY)
    a.b(0xFE, 144)                              # cp 144
    a.jr(0x38, "wait_vblank")                   # jr c (LY < 144)
    a.b(0xAF)                                   # xor a
    a.ldh_to(LCDC)                              # the screen off
    # Three tiles at 0x8000: 0 blank, 1 solid (colour 3), 2 lines of colour 1.
    a.ld_hl(0x8000)
    a.ld_de_label("tiles")
    a.b(0x06, 48)                               # ld b,48
    a.label("copy_tiles")
    a.b(0x1A, 0x13, 0x22, 0x05)                 # ld a,(de); inc de; ld (hl+),a; dec b
    a.jr(0x20, "copy_tiles")
    # The background (0x9800, 32 rows of 32): bands, tile 2 on odd rows, 0 on even ones.
    a.ld_hl(0x9800)
    a.b(0x0E, 32)                               # ld c,32
    a.label("row")
    a.b(0x79, 0xE6, 1)                          # ld a,c; and 1
    a.jr(0x28, "even")
    a.b(0x3E, 2)                                # ld a,2
    a.jr(0x18, "fill")
    a.label("even")
    a.b(0xAF)
    a.label("fill")
    a.b(0x06, 32)
    a.label("col")
    a.b(0x22, 0x05)                             # ld (hl+),a; dec b
    a.jr(0x20, "col")
    a.b(0x0D)                                   # dec c
    a.jr(0x20, "row")
    # The sprites' memory cleared.
    a.ld_hl(0xFE00)
    a.b(0x06, 160, 0xAF)
    a.label("clear_oam")
    a.b(0x22, 0x05)
    a.jr(0x20, "clear_oam")
    a.b(0x3E, 0xE4)                             # the palettes: 3 2 1 0
    a.ldh_to(BGP)
    a.ldh_to(OBP0)
    a.ldh_to(OBP1)
    # The cartridge's memory on; the square's place there (0xA001 x, 0xA002 y), kept since the last time when the
    # mark 0x5A is at 0xA000.
    a.b(0x3E, 0x0A)
    a.ld_mem_a(0x0000)
    a.ld_a_mem(0xA000)
    a.b(0xFE, 0x5A)
    a.jr(0x28, "have_place")
    a.b(0x3E, 0x5A)
    a.ld_mem_a(0xA000)
    a.b(0x3E, 76)
    a.ld_mem_a(0xA001)
    a.b(0x3E, 68)
    a.ld_mem_a(0xA002)
    a.label("have_place")
    # The sound on, the first channel to both sides, silent (its DAC off) until A.
    a.b(0x3E, 0x80)
    a.ldh_to(NR52)
    a.b(0x3E, 0x77)
    a.ldh_to(NR50)
    a.b(0x3E, 0x11)
    a.ldh_to(NR51)
    a.b(0xAF)
    a.ldh_to(NR10)
    a.b(0x3E, 0x80)
    a.ldh_to(NR11)
    a.b(0xAF)
    a.ldh_to(NR12)
    a.b(0xAF, 0xE0, 0x80)                       # xor a; ldh (0x80),a: A not held
    a.b(0x3E, 0x93)                             # the screen on: background, sprites, tiles at 0x8000
    a.ldh_to(LCDC)
    a.label("main")
    a.label("not_144")                          # wait until LY leaves 144, then comes back to it: once a picture
    a.ldh_a(LY)
    a.b(0xFE, 144)
    a.jr(0x28, "not_144")
    a.label("to_144")
    a.ldh_a(LY)
    a.b(0xFE, 144)
    a.jr(0x20, "to_144")
    # The cross (P1 bit 4 low), then the buttons (bit 5 low): pressed = 0.
    a.b(0x3E, 0x20)
    a.ldh_to(P1)
    a.ldh_a(P1)
    a.ldh_a(P1)
    a.b(0x2F, 0xE6, 0x0F, 0x47)                 # cpl; and 15; ld b,a: right 1, left 2, up 4, down 8
    a.b(0x3E, 0x10)
    a.ldh_to(P1)
    a.ldh_a(P1)
    a.ldh_a(P1)
    a.b(0x2F, 0xE6, 0x0F, 0x4F)                 # c: A 1, B 2, SELECT 4, START 8
    a.b(0x3E, 0x30)
    a.ldh_to(P1)
    a.ld_hl(0xA001)
    a.b(0xCB, 0x40)                             # bit 0,b: right
    a.jr(0x28, "no_right")
    a.b(0x34)                                   # inc (hl)
    a.label("no_right")
    a.b(0xCB, 0x48)                             # bit 1,b: left
    a.jr(0x28, "no_left")
    a.b(0x35)
    a.label("no_left")
    a.b(0x23)                                   # inc hl: y
    a.b(0xCB, 0x50)                             # bit 2,b: up
    a.jr(0x28, "no_up")
    a.b(0x35)
    a.label("no_up")
    a.b(0xCB, 0x58)                             # bit 3,b: down
    a.jr(0x28, "no_down")
    a.b(0x34)
    a.label("no_down")
    # Sprite 0: the square (tile 1) at its place.
    a.ld_a_mem(0xA002)
    a.b(0xC6, 16)
    a.ld_mem_a(0xFE00)
    a.ld_a_mem(0xA001)
    a.b(0xC6, 8)
    a.ld_mem_a(0xFE01)
    a.b(0x3E, 1)
    a.ld_mem_a(0xFE02)
    a.b(0xAF)
    a.ld_mem_a(0xFE03)
    # The note: when A changes, on (volume 15, 440 Hz: 2048 - 131072 / 440 = 1750 = 0x6D6) or off.
    a.b(0x79, 0xE6, 1)                          # ld a,c; and 1
    a.ld_hl(0xFF80)
    a.b(0xBE)                                   # cp (hl)
    a.jr(0x28, "main")
    a.b(0x77, 0xB7)                             # ld (hl),a; or a
    a.jr(0x28, "note_off")
    a.b(0x3E, 0xF0)
    a.ldh_to(NR12)
    a.b(0x3E, 0xD6)
    a.ldh_to(NR13)
    a.b(0x3E, 0x86)
    a.ldh_to(NR14)
    a.jp("main")
    a.label("note_off")
    a.b(0xAF)
    a.ldh_to(NR12)                              # the DAC off: the channel stops
    a.jp("main")
    a.label("tiles")
    a.b(*([0x00] * 16))
    a.b(*([0xFF] * 16))
    a.b(*([0xFF, 0x00, 0x00, 0x00] * 4))
    return a.finish()


def main():
    rom = bytearray(32768)
    rom[0x100:0x104] = bytes([0x00, 0xC3, 0x50, 0x01])          # nop; jp 0x150
    title = b"XENONOS DEMO"
    rom[0x134:0x134 + len(title)] = title
    rom[0x143] = 0x00                                           # a Game Boy game (not Color)
    rom[0x147] = 0x03                                           # MBC1 + memory + battery
    rom[0x148] = 0x00                                           # 32 KiB
    rom[0x149] = 0x02                                           # 8 KiB of memory
    rom[0x14A] = 0x01
    code = program()
    rom[0x150:0x150 + len(code)] = code
    check = 0
    for i in range(0x134, 0x14D):
        check = (check - rom[i] - 1) & 0xFF
    rom[0x14D] = check
    total = sum(rom) - rom[0x14E] - rom[0x14F]
    rom[0x14E] = (total >> 8) & 0xFF
    rom[0x14F] = total & 0xFF
    (HERE / "DEMO.GB").write_bytes(bytes(rom))
    import hashlib
    print("DEMO.GB : %d octets (%d de code), empreinte %s" % (len(rom), len(code),
                                                               hashlib.sha256(rom).hexdigest()[:8]))


if __name__ == "__main__":
    main()

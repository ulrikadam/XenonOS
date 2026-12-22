"""XBOX.XOA : les essais du processeur (src/x86.c, src/x87.c, src/sse.c) sur le PC.

Le processeur seul est construit en bibliotheque (build/x86/x86.dll, avec essais/x86_portes.c qui tient la memoire,
les ports et un noyau simule) ; toute la machine aussi (essais/banc.py, build/x86_machine.dll : la vraie memoire de
mem.c, sa table des pages, ses chemins rapide et lent). Trois parties :
  - l'essai differentiel : des familles de cas (chaque instruction entiere, x87, MMX et SSE qu'un programme 32 bits peut
    lancer, dans chaque taille et chaque forme d'adresse, avec des valeurs limites et des valeurs au hasard) executes
    par l'emulateur et par le vrai processeur du PC (build/x86ref.exe, essais/x86ref.c), compares registre par registre,
    drapeau par drapeau, octet par octet ; un dixieme des cas est aussi execute une instruction a la fois ; et chaque
    cas execute une seconde fois par toute la machine, dont le resultat doit etre le meme a l'octet pres ;
  - les essais unitaires (l'emulateur seul) : CPUID, RDTSC, le piege du noyau, les fautes de page, FS, la reprise d'un
    REP coupe, le code qui s'ecrit lui-meme, ce que le PC ne peut pas comparer ;
  - la vitesse (python essais/essai_x86.py vitesse) : du code C ordinaire compile ici pour x86, en millions
    d'instructions par seconde sur ce PC, et l'estimation pour la console (le PC divise par 17).
Usage : python essais/essai_x86.py [vitesse] [graine=N] [nombre=N] [famille ...]
Ecrit ses resultats en francais ; finit par REUSSI (avec son accent) ou par la liste de ce qui est faux (code de sortie
0 ou 1)."""
import ctypes
import math
import os
import random
import struct
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
SRC = ROOT / "src"
OUT = ROOT / "build"
MINE = OUT / "processeur"
DLL = OUT / "x86" / "x86.dll"
from zig_du_depot import ZIG                       # the repository's compiler (scripts/build.py)

CODE_AT = 0x30000000
DATA_AT = 0x30100000
CASE_CODE = 240
CASE_DATA = 1024
CASE_BYTES = 3404
EFLAGS_IN = 0x00000CD5
M32 = 0xFFFFFFFF
CF, PF, AF, ZF, SF, TF, IF, DF, OF = 0x1, 0x4, 0x10, 0x40, 0x80, 0x100, 0x200, 0x400, 0x800
ARITH = CF | PF | AF | ZF | SF | OF
STACK_TOP = DATA_AT + 0x8000          # ESP when a case does not use the stack (far from the compared window)
EDGES = [0, 1, 0x7F, 0x80, 0xFF, 0x7FFF, 0x8000, 0xFFFF, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF]
FAULT_NAMES = {0: "#DE", 1: "#DB", 3: "#BP", 4: "#OF", 5: "#BR", 6: "#UD", 13: "#GP", 14: "#PF", 16: "#MF", 19: "#XM"}


# ================================================================ construction
def run(command, **kw):
    r = subprocess.run(command, capture_output=True, text=True, **kw)
    if r.returncode:
        sys.exit("ECHEC : " + " ".join(str(c) for c in command[:4]) + " ...\n" + r.stderr + r.stdout)
    return r


def build():
    """build/x86/x86.dll, construite quand elle manque ou qu'une source est plus recente."""
    sources = [HERE / "x86_portes.c", SRC / "x86.c", SRC / "x87.c", SRC / "sse.c"]
    headers = [SRC / "xbox.h", SRC / "x86_interne.h"]
    DLL.parent.mkdir(parents=True, exist_ok=True)
    if not DLL.is_file() or DLL.stat().st_mtime < max(p.stat().st_mtime for p in sources + headers):
        run([ZIG, "cc", "-shared", "-O2", "-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Werror", "-I", str(SRC)] +
            [str(p) for p in sources] + ["-o", str(DLL)])
    lib = ctypes.CDLL(str(DLL))
    for name in ("m_info", "m_reg", "m_run", "m_put", "m_get", "m_cases", "m_kernel", "m_port", "m_device"):
        getattr(lib, name).restype = ctypes.c_uint32
    lib.m_put.argtypes = [ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32]
    lib.m_get.argtypes = [ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32]
    lib.m_cases.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32]
    return lib


def x86ref_exe():
    """build/x86ref.exe : par banc.x86ref() quand essais/banc.py est la (l'importer ne construit rien), sinon ici."""
    source = HERE / "x86ref.c"
    if not source.is_file():
        return None
    if (HERE / "banc.py").is_file():
        sys.path.insert(0, str(HERE))
        import banc
        return Path(banc.x86ref())
    exe = OUT / "x86ref.exe"
    if not exe.is_file() or exe.stat().st_mtime < max(source.stat().st_mtime, (SRC / "xbox.h").stat().st_mtime):
        run([ZIG, "cc", "-target", "x86-windows-gnu", "-O1", "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", str(SRC),
             str(source), "-o", str(exe)])
    return exe


HELPER_DIED, FAULT_OTHER, FAULT_ENDLESS = 0xFFFFFFFE, 0x100, 0xFFFFFFFF     # src/xbox.h, X86_CASE_FAULT_*


def native(exe, blob):
    """Les cas executes par le processeur du PC ; un cas qui tue l'aide est retrouve en coupant en deux."""
    MINE.mkdir(parents=True, exist_ok=True)
    given, found = MINE / "cas.bin", MINE / "resultats.bin"
    given.write_bytes(blob)
    if found.exists():
        found.unlink()
    r = subprocess.run([str(exe), str(given), str(found)], capture_output=True, text=True)
    if r.returncode == 1:
        sys.exit("x86ref : " + (r.stderr or r.stdout).strip())
    if r.returncode == 0 and found.is_file() and found.stat().st_size == len(blob):
        return found.read_bytes()
    n = len(blob) // CASE_BYTES
    if n == 1:
        dead = bytearray(blob)
        dead[1820:] = bytes(CASE_BYTES - 1820)
        struct.pack_into("<I", dead, 1860, HELPER_DIED)
        return bytes(dead)
    half = n // 2 * CASE_BYTES
    return native(exe, blob[:half]) + native(exe, blob[half:])


# ================================================================ the numbers
def p8(v): return struct.pack("<B", v & 0xFF)
def p16(v): return struct.pack("<H", v & 0xFFFF)
def p32(v): return struct.pack("<I", v & M32)
def p64(v): return struct.pack("<Q", v & 0xFFFFFFFFFFFFFFFF)
def dbits(d): return struct.unpack("<Q", struct.pack("<d", d))[0]
def dval(b): return struct.unpack("<d", struct.pack("<Q", b))[0]
def fbits(f): return struct.unpack("<I", struct.pack("<f", f))[0]
def fval(b): return struct.unpack("<f", struct.pack("<I", b & M32))[0]


def to80(d):
    """A double's exact 80-bit form, as x87.c writes it."""
    v = dbits(d) if isinstance(d, float) else d
    s, e, f = v >> 63, (v >> 52) & 0x7FF, v & ((1 << 52) - 1)
    if e == 0x7FF:
        se, m = 0x7FFF, (1 << 63) | (f << 11)
    elif e == 0:
        if not f:
            se, m = 0, 0
        else:
            k = 64 - f.bit_length()
            m, se = f << k, 16383 + (63 - 1074 - k)
    else:
        se, m = e - 1023 + 16383, (1 << 63) | (f << 11)
    return struct.pack("<QH", m, se | (s << 15))


def from80(b):
    """An 80-bit value as a Python float (to compare with a tolerance)."""
    m, se = struct.unpack("<QH", bytes(b[:10]))
    s, e = se >> 15, se & 0x7FFF
    if e == 0x7FFF:
        return float("nan") if m << 1 & 0xFFFFFFFFFFFFFFFF else (-math.inf if s else math.inf)
    if m == 0:
        return -0.0 if s else 0.0
    try:
        v = math.ldexp(m, e - 16383 - 63)
    except OverflowError:
        v = math.inf
    return -v if s else v


def close(a, b, tol):
    if a == b or (math.isnan(a) and math.isnan(b)):
        return True
    if math.isinf(a) or math.isinf(b) or math.isnan(a) or math.isnan(b):
        return False
    return abs(a - b) <= tol * max(abs(a), abs(b))


# ================================================================ a case
class Case:
    """A struct x86_case and what is compared of it."""
    def __init__(self, family, code, regs=None, eflags=0, data=None, fx=None, most=0):
        self.family = family
        self.code = bytes(code)
        assert 1 <= len(self.code) <= CASE_CODE, len(self.code)
        self.regs = [v & M32 for v in (regs or [0] * 8)]
        self.eflags = eflags & EFLAGS_IN
        self.data = bytearray(data if data is not None else bytes(CASE_DATA))
        self.fx = bytes(fx if fx is not None else fx_image())
        self.most = most
        self.flags = ARITH | DF               # the flags compared (the defined ones)
        self.skip_regs = set()                # registers not compared (undefined results)
        self.fsw = 0x3800                     # the FSW bits compared: TOP, and C0 C2 C3 (0x4500) and C1 (0x200)
        self.st_tol = 0.0                     # a relative tolerance on the x87 registers (transcendental results)
        self.xmm_tol = 0.0                    # the same on the XMM registers (RCPPS, RSQRTPS)
        self.images = []                      # (offset, kind) of FXSAVE/FNSTENV/FNSAVE images stored in the window
        self.native = True
        self.data_tol = []                    # (offset, kind) of results in the window compared with a tolerance

    def pack(self):
        return (struct.pack("<II8II", len(self.code), self.most, *self.regs, self.eflags) +
                self.code.ljust(CASE_CODE, b"\0") + bytes(self.data) + self.fx + bytes(CASE_BYTES - 1820))


class Result:
    def __init__(self, raw):
        self.regs = list(struct.unpack_from("<8I", raw, 1820))
        self.eflags, self.eip, self.fault, self.executed = struct.unpack_from("<4I", raw, 1852)
        self.data = raw[1868:1868 + CASE_DATA]
        self.fx = raw[2892:2892 + 512]


def fault_name(f):
    if f == 0:
        return "aucune"
    if f == FAULT_ENDLESS:
        return "sans fin"
    if f == FAULT_OTHER:
        return "exception d'une autre sorte"
    if f == HELPER_DIED:
        return "l'aide native est morte"
    if 1 <= f <= 0x100:
        return FAULT_NAMES.get(f - 1, "vecteur %d" % (f - 1))
    return "0x%X" % f


def image_mask(kind, cc):
    """(offset in the image, length, keep mask or None for ignored) of an FPU image's fields not compared."""
    fsw_keep = 0x3800 | (0x4500 if cc else 0) | (0x200 if cc == 2 else 0)
    if kind == "fxsave":
        return [(2, 2, fsw_keep), (6, 2, None), (8, 4, None), (12, 4, None), (16, 4, None), (20, 4, None),
                (24, 4, 0xFFC5), (28, 4, None)] + [(32 + 16 * i + 10, 6, None) for i in range(8)] + [(288, 224, None)]
    if kind == "env32" or kind == "save32":
        return [(2, 2, None), (4, 2, fsw_keep), (6, 2, None), (10, 2, None), (12, 16, None)]
    return [(2, 2, fsw_keep), (6, 8, None)]           # env16, save16


def differences(case, emu, nat):
    """What differs between the emulator's result and the PC's, as short French phrases (empty: the same)."""
    out = []
    if emu.fault != nat.fault:
        out.append("faute %s au lieu de %s" % (fault_name(emu.fault), fault_name(nat.fault)))
        return out
    if emu.eip != nat.eip:
        out.append("EIP %08X au lieu de %08X" % (emu.eip, nat.eip))
    names = ["EAX", "ECX", "EDX", "EBX", "ESP", "EBP", "ESI", "EDI"]
    for i in range(8):
        if i not in case.skip_regs and emu.regs[i] != nat.regs[i]:
            out.append("%s %08X au lieu de %08X" % (names[i], emu.regs[i], nat.regs[i]))
    d = (emu.eflags ^ nat.eflags) & case.flags
    if d:
        out.append("drapeaux %03X au lieu de %03X (masque %03X)" % (emu.eflags & case.flags, nat.eflags & case.flags,
                                                                     case.flags))
    if not nat.fault:
        ed, nd = bytearray(emu.data), bytearray(nat.data)
        for at, kind, cc in case.images:
            for off, length, keep in image_mask(kind, cc):
                for k in range(length):
                    j = at + off + k
                    if j >= CASE_DATA:
                        continue
                    if keep is None:
                        ed[j] = nd[j] = 0
                    else:
                        byte_keep = (keep >> (8 * (k % 2))) & 0xFF if length == 2 else (keep >> (8 * k)) & 0xFF
                        ed[j] &= byte_keep
                        nd[j] &= byte_keep
        for at, kind in case.data_tol:
            if kind == "m64":
                a, b = dval(struct.unpack_from("<Q", ed, at)[0]), dval(struct.unpack_from("<Q", nd, at)[0])
                n = 8
            else:
                a, b = from80(ed[at:at + 10]), from80(nd[at:at + 10])
                n = 10
            if close(a, b, case.st_tol or 2.0 ** -50):
                ed[at:at + n] = nd[at:at + n]
        if ed != nd:
            first = next(i for i in range(CASE_DATA) if ed[i] != nd[i])
            out.append("memoire +%03X : %s au lieu de %s" % (first, ed[first:first + 8].hex(), nd[first:first + 8].hex()))
    ef, nf = emu.fx, nat.fx
    if struct.unpack_from("<H", ef, 0) != struct.unpack_from("<H", nf, 0):
        out.append("FCW %04X au lieu de %04X" % (struct.unpack_from("<H", ef, 0)[0], struct.unpack_from("<H", nf, 0)[0]))
    fe, fn = struct.unpack_from("<H", ef, 2)[0], struct.unpack_from("<H", nf, 2)[0]
    if (fe ^ fn) & case.fsw:
        out.append("FSW %04X au lieu de %04X (masque %04X)" % (fe & case.fsw, fn & case.fsw, case.fsw))
    if ef[4] != nf[4]:
        out.append("etiquettes %02X au lieu de %02X" % (ef[4], nf[4]))
    me, mn = struct.unpack_from("<I", ef, 24)[0], struct.unpack_from("<I", nf, 24)[0]
    if (me ^ mn) & 0xFFC5:
        out.append("MXCSR %04X au lieu de %04X" % (me & 0xFFC5, mn & 0xFFC5))
    for i in range(8):
        a, b = ef[32 + 16 * i:42 + 16 * i], nf[32 + 16 * i:42 + 16 * i]
        if a != b and not (case.st_tol and close(from80(a), from80(b), case.st_tol)):
            out.append("ST%d %s au lieu de %s" % (i, a[::-1].hex(), b[::-1].hex()))
    for i in range(8):
        for j in range(4):
            a = struct.unpack_from("<I", ef, 160 + 16 * i + 4 * j)[0]
            b = struct.unpack_from("<I", nf, 160 + 16 * i + 4 * j)[0]
            if a != b and not (case.xmm_tol and close(fval(a), fval(b), case.xmm_tol)):
                out.append("XMM%d[%d] %08X au lieu de %08X" % (i, j, a, b))
    return out


# ================================================================ the guest's state given to a case
def fx_image(st=(), fcw=0x027F, mxcsr=0x1F80, xmm=None, others=None, fsw=0, top=None):
    """An FXSAVE image: st the values of ST0, ST1... (floats, or bytes of an 80-bit form, or ("mm", value)); the other
    registers empty, holding `others` (floats) or zeros."""
    img = bytearray(512)
    n = len(st)
    t = (8 - n) & 7 if top is None else top
    struct.pack_into("<HH", img, 0, fcw, (fsw & ~0x3800) | (t << 11))
    tag = 0
    for j in range(n):
        tag |= 1 << ((t + j) & 7)
    img[4] = tag
    struct.pack_into("<I", img, 24, mxcsr)
    for j in range(8):
        v = st[j] if j < n else (others[j] if others else 0.0)
        if isinstance(v, tuple):
            raw = struct.pack("<QH", v[1] & 0xFFFFFFFFFFFFFFFF, 0xFFFF)
        elif isinstance(v, (bytes, bytearray)):
            raw = bytes(v)
        else:
            raw = to80(float(v))
        img[32 + 16 * j:42 + 16 * j] = raw
    if xmm:
        for i, lanes in enumerate(xmm):
            for k, w in enumerate(lanes):
                struct.pack_into("<I", img, 160 + 16 * i + 4 * k, w & M32)
    return bytes(img)


def value(rng, size=32):
    """An edge value or a random one, of `size` bits."""
    mask = (1 << size) - 1
    r = rng.random()
    if r < 0.45:
        return rng.choice(EDGES) & mask
    if r < 0.55:
        return (rng.choice(EDGES) + rng.choice((-1, 1, 2))) & mask
    return rng.getrandbits(size)


def regs_random(rng, esp=STACK_TOP):
    r = [value(rng) for _ in range(8)]
    r[4] = esp
    return r


def data_random(rng):
    return bytearray(rng.getrandbits(8) for _ in range(CASE_DATA))


def modrm(mod, reg, rm):
    return bytes([(mod << 6) | ((reg & 7) << 3) | (rm & 7)])


def mem32(rng, regs, reg_field, target, avoid=()):
    """ModRM, SIB and displacement (32-bit addressing) naming `target`; regs gets the base and index registers'
    values. avoid: the registers the instruction uses otherwise (kept)."""
    avoid = set(avoid) | {4}
    free = [r for r in range(8) if r not in avoid]
    form = rng.randrange(12) if len(free) >= 2 else rng.choice((0, 8))
    d8 = rng.randrange(-128, 128)
    d32 = rng.randrange(-0x20000, 0x20000)
    if form == 0:                                                   # [disp32]
        return modrm(0, reg_field, 5) + p32(target)
    if form in (1, 2, 3):                                           # [base], [base+d8], [base+d32]
        b = rng.choice([r for r in free if form != 1 or r != 5])
        if form == 1:
            regs[b] = target
            return modrm(0, reg_field, b)
        if form == 2:
            regs[b] = (target - d8) & M32
            return modrm(1, reg_field, b) + p8(d8)
        regs[b] = (target - d32) & M32
        return modrm(2, reg_field, b) + p32(d32)
    if form == 8:                                                   # [esp+disp32]
        return modrm(2, reg_field, 4) + bytes([0x24]) + p32(target - regs[4])
    if form == 9:                                                   # [index*scale+disp32]: SIB without a base
        i, s = rng.choice([r for r in free]), rng.randrange(4)
        v = rng.randrange(-0x400, 0x400)
        regs[i] = v & M32
        return modrm(0, reg_field, 4) + bytes([(s << 6) | (i << 3) | 5]) + p32(target - (v << s))
    if form == 10:                                                  # SIB with no index (100)
        b = rng.choice([r for r in free if r != 5])
        regs[b] = target
        return modrm(0, reg_field, 4) + bytes([(rng.randrange(4) << 6) | (4 << 3) | b])
    if form == 11:                                                  # the same register as base and index
        r = rng.choice(free)
        s = rng.randrange(4)
        v = rng.randrange(-0x1000, 0x1000)
        regs[r] = v & M32
        return modrm(2, reg_field, 4) + bytes([(s << 6) | (r << 3) | r]) + p32(target - v - (v << s))
    b, i = rng.sample(free, 2)                                      # base + index*scale (+ disp8, disp32)
    s = rng.randrange(4)
    iv = rng.randrange(-0x100, 0x100)
    regs[i] = iv & M32
    if form in (4, 7) and b == 5:
        form = 5
    if form in (4, 7):
        regs[b] = (target - (iv << s)) & M32
        return modrm(0, reg_field, 4) + bytes([(s << 6) | (i << 3) | b])
    if form == 5:
        regs[b] = (target - (iv << s) - d8) & M32
        return modrm(1, reg_field, 4) + bytes([(s << 6) | (i << 3) | b]) + p8(d8)
    regs[b] = (target - (iv << s) - d32) & M32
    return modrm(2, reg_field, 4) + bytes([(s << 6) | (i << 3) | b]) + p32(d32)


def mem16(rng, regs, reg_field):
    """ModRM and displacement of a 16-bit address (67): the address is below 64 KiB, so an access faults (#PF)."""
    rm, mod = rng.randrange(8), rng.randrange(3)
    for r in (3, 5, 6, 7):                                          # BX BP SI DI: small values
        regs[r] = (regs[r] & 0xFFFF0000) | rng.randrange(0x10000)
    if mod == 0 and rm == 6:
        return modrm(0, reg_field, 6) + p16(rng.randrange(0x10000))
    return modrm(mod, reg_field, rm) + (p8(rng.randrange(256)) if mod == 1 else p16(rng.randrange(0x10000)) if mod == 2 else b"")


def target_in(rng, size, align=1):
    return DATA_AT + (rng.randrange(0, CASE_DATA - size + 1) // align) * align


def gpr8(i):
    return ["AL", "CL", "DL", "BL", "AH", "CH", "DH", "BH"][i]


# ================================================================ the families
FAMILIES = []


def family(name, count=1):
    def deco(f):
        FAMILIES.append((name, f, count))
        return f
    return deco


def size_prefix(size):
    return b"\x66" if size == 16 else b""


def alu_mask(op):
    return (CF | PF | ZF | SF | OF | DF) if op in (1, 4, 6) else (ARITH | DF)


@family("ADD/OR/ADC/SBB/AND/SUB/XOR/CMP", 6000)
def fam_alu(rng, n):
    out = []
    for _ in range(n):
        op, size, form = rng.randrange(8), rng.choice((8, 16, 32)), rng.randrange(9)
        regs, data = regs_random(rng), data_random(rng)
        w = 0 if size == 8 else 1
        pre = size_prefix(size)
        if form == 0:                                               # E, G with registers
            a, b = rng.choice([r for r in range(8) if r != 4 or size == 8]), rng.randrange(8)
            if size != 8 and a == 4:
                a = 0
            code = pre + bytes([op * 8 + w + rng.choice((0, 2)) * (0 if a == 4 and size != 8 else 1)]) + modrm(3, b if size == 8 or b != 4 else 1, a)
        elif form in (1, 2):                                        # E, G / G, E with memory
            g = rng.randrange(8) if size == 8 else rng.choice([0, 1, 2, 3, 5, 6, 7])
            t = target_in(rng, size // 8)
            struct.pack_into("<I", data, t - DATA_AT, value(rng)) if t - DATA_AT <= CASE_DATA - 4 else None
            avoid = {g} if size != 8 else {g & 3}
            code = pre + bytes([op * 8 + w + (2 if form == 2 else 0)]) + mem32(rng, regs, g, t, avoid)
        elif form == 3:                                             # AL/eAX, imm
            imm = value(rng, size)
            code = pre + bytes([op * 8 + 4 + w]) + (p8(imm) if size == 8 else p16(imm) if size == 16 else p32(imm))
        else:                                                       # group 1, register or memory
            g1 = rng.choice((0x80, 0x82, 0x81, 0x83)) if size != 8 else rng.choice((0x80, 0x82))
            if size != 8 and g1 in (0x80, 0x82):
                g1 = 0x81
            imm = value(rng, 8 if g1 != 0x81 else size)
            immb = p8(imm) if g1 != 0x81 else (p16(imm) if size == 16 else p32(imm))
            if form <= 5:
                r = rng.choice([q for q in range(8) if q != 4 or size == 8])
                code = pre + bytes([g1]) + modrm(3, op, r) + immb
            else:
                t = target_in(rng, size // 8)
                code = pre + bytes([g1]) + mem32(rng, regs, op, t) + immb
        c = Case("alu", code, regs, rng.getrandbits(12), data)
        c.flags = alu_mask(op)
        out.append(c)
    return out


@family("INC/DEC/NEG/NOT/TEST", 2500)
def fam_unary(rng, n):
    out = []
    for _ in range(n):
        size, kind = rng.choice((8, 16, 32)), rng.randrange(7)
        regs, data = regs_random(rng), data_random(rng)
        pre, w = size_prefix(size), 0 if size == 8 else 1
        mem = rng.random() < 0.4
        r = rng.choice([q for q in range(8) if q != 4 or size == 8])
        t = target_in(rng, size // 8)
        def operand(reg_field):
            return mem32(rng, regs, reg_field, t) if mem else modrm(3, reg_field, r)
        if kind == 0 and size != 8 and not mem and rng.random() < 0.5:
            code = pre + bytes([0x40 + rng.choice((0, 8)) + r])     # INC/DEC r (40-4F)
            mask = ARITH | DF
        elif kind <= 1:
            code = pre + bytes([0xFE + w]) + operand(kind)           # INC/DEC r/m
            mask = ARITH | DF
        elif kind == 2:
            code = pre + bytes([0xF6 + w]) + operand(2)             # NOT
            mask = ARITH | DF
        elif kind == 3:
            code = pre + bytes([0xF6 + w]) + operand(3)             # NEG
            mask = ARITH | DF
        elif kind == 4:                                             # TEST r/m, imm (/0 and /1)
            imm = value(rng, size)
            code = pre + bytes([0xF6 + w]) + operand(rng.choice((0, 1))) + (p8(imm) if size == 8 else p16(imm) if size == 16 else p32(imm))
            mask = CF | PF | ZF | SF | OF | DF
        elif kind == 5:                                             # TEST r/m, r
            g = rng.choice([q for q in range(8) if q != 4 or size == 8])
            code = pre + bytes([0x84 + w]) + (mem32(rng, regs, g, t, {g}) if mem else modrm(3, g, r))
            mask = CF | PF | ZF | SF | OF | DF
        else:                                                       # TEST AL/eAX, imm
            imm = value(rng, size)
            code = pre + bytes([0xA8 + w]) + (p8(imm) if size == 8 else p16(imm) if size == 16 else p32(imm))
            mask = CF | PF | ZF | SF | OF | DF
        c = Case("unaire", code, regs, rng.getrandbits(12), data)
        c.flags = mask
        out.append(c)
    return out


@family("MUL/IMUL/DIV/IDIV", 3500)
def fam_muldiv(rng, n):
    out = []
    for _ in range(n):
        size, kind = rng.choice((8, 16, 32)), rng.randrange(4)
        regs, data = regs_random(rng), data_random(rng)
        pre, w = size_prefix(size), 0 if size == 8 else 1
        mem = rng.random() < 0.3
        r = rng.choice([q for q in (1, 3, 5, 6, 7)])
        t = target_in(rng, 4)
        if kind >= 2 and rng.random() < 0.75:                       # a division that fits, most of the time
            mask = (1 << size) - 1
            dv = rng.getrandbits(size) or 1
            q = rng.getrandbits(size - 1 if kind == 3 else size)
            if kind == 3 and rng.random() < 0.5:
                dv, q = (-dv) & mask, q
            sd = dv - (1 << size) if kind == 3 and dv >> (size - 1) else dv
            sq = q - (1 << size) if kind == 3 and q >> (size - 1) else q
            rem = rng.randrange(abs(sd)) if sd else 0
            nval = sq * sd + (rem if sq * sd >= 0 else -rem)
            nval &= (1 << (2 * size)) - 1
            if size == 8:
                regs[0] = (regs[0] & ~0xFFFF) | nval
            elif size == 16:
                regs[0] = (regs[0] & ~0xFFFF) | (nval & 0xFFFF)
                regs[2] = (regs[2] & ~0xFFFF) | (nval >> 16)
            else:
                regs[0], regs[2] = nval & M32, nval >> 32
            if mem:
                struct.pack_into("<I", data, t - DATA_AT, dv)
            else:
                regs[r] = (regs[r] & ~mask) | dv if size != 8 else (regs[r] & ~0xFF) | dv
        op = 4 + kind
        operand = mem32(rng, regs, op, t, {0, 2}) if mem else modrm(3, op, r if size != 8 else rng.choice((1, 3, 5, 7)))
        code = pre + bytes([0xF6 + w]) + operand
        c = Case("muldiv", code, regs, rng.getrandbits(12), data)
        c.flags = (CF | OF | DF) if kind < 2 else DF
        out.append(c)
    for _ in range(n // 7):                                         # IMUL r, r/m (0F AF) and IMUL r, r/m, imm (69 6B)
        size = rng.choice((16, 32))
        regs, data = regs_random(rng), data_random(rng)
        pre = size_prefix(size)
        g = rng.choice((0, 1, 2, 3, 5, 6, 7))
        mem = rng.random() < 0.4
        e = mem32(rng, regs, g, target_in(rng, 4), {g}) if mem else modrm(3, g, rng.choice((0, 1, 2, 3, 5, 6, 7)))
        k = rng.randrange(3)
        if k == 0:
            code = pre + b"\x0F\xAF" + e
        elif k == 1:
            code = pre + b"\x6B" + e + p8(value(rng, 8))
        else:
            imm = value(rng, size)
            code = pre + b"\x69" + e + (p16(imm) if size == 16 else p32(imm))
        c = Case("imul", code, regs, rng.getrandbits(12), data)
        c.flags = CF | OF | DF
        out.append(c)
    return out


@family("ROL/ROR/RCL/RCR/SHL/SHR/SAL/SAR/SHLD/SHRD", 5000)
def fam_shift(rng, n):
    out = []
    for _ in range(n):
        size, op = rng.choice((8, 16, 32)), rng.randrange(8)
        regs, data = regs_random(rng), data_random(rng)
        pre, w = size_prefix(size), 0 if size == 8 else 1
        how = rng.randrange(3)
        count = rng.choice((0, 1, 1, 2, 3, 7, 8, 9, 15, 16, 17, 31, 32, 33, rng.randrange(256)))
        mem = rng.random() < 0.3
        r = rng.choice([q for q in range(8) if q not in (1, 4)]) if size != 8 else rng.choice((0, 2, 3, 4, 6, 7))
        t = target_in(rng, 4)
        e = mem32(rng, regs, op, t, {1}) if mem else modrm(3, op, r)
        if how == 0:
            count = 1
            code = pre + bytes([0xD0 + w]) + e
        elif how == 1:
            regs[1] = (regs[1] & ~0xFF) | (count & 0xFF)
            code = pre + bytes([0xD2 + w]) + e
        else:
            code = pre + bytes([0xC0 + w]) + e + p8(count)
        masked = count & 31
        bits = size
        if masked == 0:
            mask = ARITH | DF
        elif op in (0, 1, 2, 3):                                    # the rotations: CF, OF for 1; others unaffected
            mask = (ARITH | DF) & ~(0 if masked == 1 else OF)
            if op in (0, 1) and size != 32 and masked % size == 0:
                mask &= ~(CF | OF)                                  # a whole turn: the processors differ
        else:
            mask = CF | PF | ZF | SF | OF | DF
            if masked > 1:
                mask &= ~OF
            if op in (4, 5, 6) and masked >= bits:
                mask &= ~CF
        c = Case("decalage", code, regs, rng.getrandbits(12), data)
        c.flags = mask
        out.append(c)
    for _ in range(n // 3):                                         # SHLD SHRD
        size = rng.choice((16, 32))
        regs, data = regs_random(rng), data_random(rng)
        pre = size_prefix(size)
        g = rng.choice((0, 2, 3, 5, 6, 7))
        mem = rng.random() < 0.3
        r = rng.choice([q for q in (0, 2, 3, 5, 6, 7) if q != g])
        e = mem32(rng, regs, g, target_in(rng, 4), {g, 1}) if mem else modrm(3, g, r)
        count = rng.choice((0, 1, 2, 5, 15, 16, 17, 31, 32, rng.randrange(256)))
        right = rng.random() < 0.5
        if rng.random() < 0.5:
            regs[1] = (regs[1] & ~0xFF) | (count & 0xFF)
            code = pre + bytes([0x0F, 0xAD if right else 0xA5]) + e
        else:
            code = pre + bytes([0x0F, 0xAC if right else 0xA4]) + e + p8(count)
        masked = count & 31
        c = Case("shld", code, regs, rng.getrandbits(12), data)
        if masked == 0:
            c.flags = ARITH | DF
        else:
            c.flags = CF | PF | ZF | SF | OF | DF
            if masked > 1:
                c.flags &= ~OF
            if size == 16 and masked > 16:
                c.flags = DF
                if mem:
                    c.native = False
                else:
                    c.skip_regs.add(r)
        out.append(c)
    return out


@family("BT/BTS/BTR/BTC/BSF/BSR/BSWAP", 3000)
def fam_bits(rng, n):
    out = []
    for _ in range(n):
        size = rng.choice((16, 32))
        regs, data = regs_random(rng), data_random(rng)
        pre = size_prefix(size)
        kind = rng.randrange(4)
        if kind == 0:                                               # BT* r/m, r
            op = rng.randrange(4)
            g = rng.choice((0, 1, 2, 3, 5, 6, 7))
            if rng.random() < 0.5:
                regs[g] = rng.randrange(-200, 200) & M32 if size == 32 else (regs[g] & ~0xFFFF) | (rng.randrange(-200, 200) & 0xFFFF)
                t = DATA_AT + 512
                e = mem32(rng, regs, g, t, {g})
            else:
                e = modrm(3, g, rng.choice([q for q in (0, 1, 2, 3, 5, 6, 7) if q != g]))
            code = pre + bytes([0x0F, [0xA3, 0xAB, 0xB3, 0xBB][op]]) + e
            mask = CF | ZF | DF
        elif kind == 1:                                             # BT* r/m, imm8
            op = rng.randrange(4)
            mem = rng.random() < 0.4
            e = mem32(rng, regs, 4 + op, target_in(rng, 4)) if mem else modrm(3, 4 + op, rng.choice((0, 1, 2, 3, 5, 6, 7)))
            code = pre + b"\x0F\xBA" + e + p8(rng.randrange(256))
            mask = CF | ZF | DF
        elif kind == 2:                                             # BSF BSR
            g = rng.choice((0, 1, 2, 3, 5, 6, 7))
            mem = rng.random() < 0.3
            src = rng.choice([q for q in (0, 1, 2, 3, 5, 6, 7) if q != g])
            if rng.random() < 0.2:
                regs[src] = 0 if size == 32 else regs[src] & 0xFFFF0000
            e = mem32(rng, regs, g, target_in(rng, 4), {g}) if mem else modrm(3, g, src)
            if mem and rng.random() < 0.2:
                pass
            code = pre + bytes([0x0F, rng.choice((0xBC, 0xBD))]) + e
            mask = ZF | DF
        else:                                                       # BSWAP r32
            code = bytes([0x0F, 0xC8 + rng.choice((0, 1, 2, 3, 5, 6, 7))])
            mask = ARITH | DF
        c = Case("bits", code, regs, rng.getrandbits(12), data)
        c.flags = mask
        out.append(c)
    return out


@family("MOV/MOVZX/MOVSX/LEA/XCHG/XADD/CMPXCHG/CMOV/SETcc", 6000)
def fam_data(rng, n):
    out = []
    for _ in range(n):
        regs, data = regs_random(rng), data_random(rng)
        k = rng.randrange(16)
        size = rng.choice((8, 16, 32))
        pre, w = size_prefix(size), 0 if size == 8 else 1
        g = rng.choice((0, 1, 2, 3, 5, 6, 7))
        r = rng.choice([q for q in (0, 1, 2, 3, 5, 6, 7) if q != g])
        mem = rng.random() < 0.5
        t = target_in(rng, 8)
        def e(reg_field, avoid=()):
            return mem32(rng, regs, reg_field, t, set(avoid) | {reg_field}) if mem else modrm(3, reg_field, r)
        mask = ARITH | DF
        if k == 0:
            code = pre + bytes([0x88 + w + rng.choice((0, 2))]) + e(g)
        elif k == 1:
            imm = value(rng, size)
            code = pre + bytes([0xC6 + w]) + e(0) + (p8(imm) if size == 8 else p16(imm) if size == 16 else p32(imm))
        elif k == 2:
            imm = value(rng, size)
            code = pre + bytes([(0xB0 if size == 8 else 0xB8) + g]) + (p8(imm) if size == 8 else p16(imm) if size == 16 else p32(imm))
        elif k == 3:                                                # MOV moffs
            a = target_in(rng, 4)
            code = pre + bytes([0xA0 + w + rng.choice((0, 2))]) + p32(a)
        elif k == 4:                                                # MOVZX MOVSX
            code = rng.choice((b"", b"\x66")) + bytes([0x0F, rng.choice((0xB6, 0xB7, 0xBE, 0xBF))]) + e(g)
        elif k == 5:                                                # LEA, 32-bit addressing
            code = rng.choice((b"", b"\x66")) + b"\x8D" + mem32(rng, regs, g, (DATA_AT + rng.getrandbits(16)) & M32, {g})
        elif k == 6:                                                # LEA, 16-bit addressing
            code = rng.choice((b"", b"\x66")) + b"\x67\x8D" + mem16(rng, regs, g)
            if code[-1:] == b"" or code[2] >> 6 == 3:
                code = b"\x67\x8D\x00"
        elif k == 7:                                                # XCHG
            if not mem and size != 8 and rng.random() < 0.5:
                code = pre + bytes([0x90 + r])
            else:
                code = pre + bytes([0x86 + w]) + e(g)
        elif k == 8:                                                # XADD
            code = pre + bytes([0x0F, 0xC0 + w]) + e(g)
        elif k == 9:                                                # CMPXCHG
            if rng.random() < 0.5:                                  # equal, sometimes
                if mem:
                    regs[0] = struct.unpack_from("<I", data, 0)[0]
            code = pre + bytes([0x0F, 0xB0 + w]) + e(g, {0})
            if mem and rng.random() < 0.5:
                tt = DATA_AT + 64
                code = pre + bytes([0x0F, 0xB0 + w]) + mem32(rng, regs, g, tt, {g, 0})
                struct.pack_into("<I", data, 64, regs[0] if rng.random() < 0.5 else rng.getrandbits(32))
        elif k == 10:                                               # CMOVcc
            code = rng.choice((b"", b"\x66")) + bytes([0x0F, 0x40 + rng.randrange(16)]) + e(g)
        elif k == 11:                                               # SETcc
            code = bytes([0x0F, 0x90 + rng.randrange(16)]) + (mem32(rng, regs, 0, t) if mem else modrm(3, 0, rng.randrange(8)))
        elif k == 12:                                               # CBW CWDE CWD CDQ
            code = rng.choice((b"", b"\x66")) + bytes([rng.choice((0x98, 0x99))])
        elif k == 13:                                               # LAHF SAHF
            code = bytes([rng.choice((0x9E, 0x9F))])
        elif k == 14:                                               # XLAT
            regs[3] = target_in(rng, 256) if rng.random() < 0.5 else DATA_AT
            code = b"\xD7"
        else:                                                       # CMPXCHG8B
            tt = target_in(rng, 8)
            if rng.random() < 0.5:
                regs[0], regs[2] = struct.unpack_from("<II", data, tt - DATA_AT)
            code = b"\x0F\xC7" + mem32(rng, regs, 1, tt, {0, 1, 2, 3})
        c = Case("donnees", code, regs, rng.getrandbits(12), data)
        c.flags = mask
        out.append(c)
    return out


@family("PUSH/POP/PUSHA/POPA/PUSHF/POPF/ENTER/LEAVE", 3000)
def fam_stack(rng, n):
    out = []
    for _ in range(n):
        esp = DATA_AT + 0x300 + 4 * rng.randrange(0, 0x30)
        regs, data = regs_random(rng, esp), data_random(rng)
        k = rng.randrange(12)
        o16 = rng.random() < 0.25
        pre = b"\x66" if o16 else b""
        r = rng.choice((0, 1, 2, 3, 5, 6, 7))
        if k == 0:
            code = pre + bytes([0x50 + rng.randrange(8)])
        elif k == 1:
            code = pre + bytes([0x58 + r])
        elif k == 2:
            code = pre + (b"\x6A" + p8(rng.getrandbits(8)) if rng.random() < 0.5 else b"\x68" + (p16(rng.getrandbits(16)) if o16 else p32(rng.getrandbits(32))))
        elif k == 3:                                                # PUSH r/m
            code = pre + b"\xFF" + mem32(rng, regs, 6, target_in(rng, 4))
        elif k == 4:                                                # POP r/m (ESP-based too)
            if rng.random() < 0.3:
                code = pre + b"\x8F\x44\x24" + p8(rng.randrange(-32, 32) * 4)
            else:
                code = pre + b"\x8F" + mem32(rng, regs, 0, target_in(rng, 4))
        elif k == 5:
            code = pre + b"\x60"
        elif k == 6:
            code = pre + b"\x61"
        elif k == 7:
            code = pre + b"\x9C"
        elif k == 8:                                                # POPF: CF PF AF ZF SF DF OF and ID
            v = (rng.getrandbits(32) & (0xCD5 | 0x200000)) | 0x202
            if o16:
                struct.pack_into("<H", data, esp - DATA_AT, v & 0xFFFF)
            else:
                struct.pack_into("<I", data, esp - DATA_AT, v)
            code = pre + b"\x9D"
        elif k == 9:                                                # ENTER size, level
            regs[5] = DATA_AT + 0x380 + 4 * rng.randrange(0, 0x10)
            code = pre + b"\xC8" + p16(rng.randrange(0, 64)) + p8(rng.choice((0, 1, 2, 3, 5, rng.randrange(32))))
        elif k == 10:                                               # LEAVE
            regs[5] = DATA_AT + 0x200 + 4 * rng.randrange(0, 0x40)
            code = pre + b"\xC9"
        else:                                                       # PUSH ESP, POP ESP
            code = pre + rng.choice((b"\x54", b"\x5C"))
        c = Case("pile", code, regs, rng.getrandbits(12), data)
        c.flags = ARITH | DF | (0x200000 if k == 8 else 0)
        out.append(c)
    return out


@family("JMP/Jcc/CALL/RET/LOOP/JECXZ", 3000)
def fam_control(rng, n):
    out = []
    for _ in range(n):
        esp = DATA_AT + 0x300 + 4 * rng.randrange(0, 0x30)
        regs, data = regs_random(rng, esp), data_random(rng)
        k = rng.randrange(8)
        filler = bytes([0x40 + rng.randrange(8) if rng.random() < 0.5 else 0x90 for _ in range(rng.randrange(1, 6))])
        if k == 0:                                                  # Jcc rel8 over a filler
            code = bytes([0x70 + rng.randrange(16), len(filler)]) + filler
        elif k == 1:                                                # Jcc rel32
            code = bytes([0x0F, 0x80 + rng.randrange(16)]) + p32(len(filler)) + filler
        elif k == 2:                                                # JMP rel8, rel32
            code = (bytes([0xEB, len(filler)]) if rng.random() < 0.5 else b"\xE9" + p32(len(filler))) + filler
        elif k == 3:                                                # CALL rel32, then RET (imm16) at its target
            n_pop = rng.choice((0, 0, 4, 8))
            ret = b"\xC3" if not n_pop else b"\xC2" + p16(n_pop)
            code = b"\xE8" + p32(2) + b"\xEB" + bytes([len(ret)]) + ret
        elif k == 4:                                                # CALL r/m, JMP r/m
            tgt = CODE_AT + 8
            r = rng.choice((0, 1, 2, 3, 5, 6, 7))
            regs[r] = tgt
            if rng.random() < 0.5:
                code = b"\xFF" + modrm(3, 4, r) + b"\x90" * 6 + b"\x90"
            else:
                code = b"\xFF" + modrm(3, 2, r) + b"\x90" * 6 + b"\x90"
        elif k == 5:                                                # LOOP LOOPE LOOPNE JECXZ (and 67: CX)
            regs[1] = rng.choice((0, 1, 2, 0x10000, 0x10001, rng.getrandbits(32)))
            a16 = rng.random() < 0.3
            code = (b"\x67" if a16 else b"") + bytes([0xE0 + rng.randrange(4), len(filler)]) + filler
        elif k == 6:                                                # a small loop: DEC ECX, JNZ back
            regs[1] = rng.randrange(1, 40)
            code = b"\x40\x49\x75\xFC"
        else:                                                       # CALL then POP (the return address)
            code = b"\xE8" + p32(0) + bytes([0x58 + rng.choice((0, 1, 2, 3, 5, 6, 7))])
        c = Case("controle", code, regs, rng.getrandbits(12), data)
        out.append(c)
    return out


@family("MOVS/CMPS/STOS/LODS/SCAS (REP, REPE, REPNE)", 4000)
def fam_string(rng, n):
    out = []
    for _ in range(n):
        regs, data = regs_random(rng), data_random(rng)
        op = rng.choice((0xA4, 0xA5, 0xA6, 0xA7, 0xAA, 0xAB, 0xAC, 0xAD, 0xAE, 0xAF))
        size = 1 if op & 1 == 0 else rng.choice((2, 4))
        pre = b"\x66" if size == 2 else b""
        rep = rng.choice((b"", b"\xF3", b"\xF2"))
        down = rng.random() < 0.4
        count = rng.choice((0, 1, 2, 3, 5, 8, 17, rng.randrange(0, 100)))
        span = size * (count + 1)
        if down:
            si = DATA_AT + rng.randrange(span, CASE_DATA - size)
            di = DATA_AT + rng.randrange(span, CASE_DATA - size)
        else:
            si = DATA_AT + rng.randrange(0, CASE_DATA - span)
            di = DATA_AT + rng.randrange(0, CASE_DATA - span)
        if rng.random() < 0.3:                                      # overlapping
            di = max(DATA_AT, min(DATA_AT + CASE_DATA - span, si + rng.choice((-1, 1, 2, 3, 4, -4)) * size))
        regs[6], regs[7], regs[1] = si, di, count if rep else regs[1]
        if op in (0xA6, 0xA7, 0xAE, 0xAF) and rng.random() < 0.5:   # long equal runs for REPE
            for j in range(min(span, CASE_DATA - (di - DATA_AT))):
                if si - DATA_AT + j < CASE_DATA and rng.random() < 0.9:
                    data[di - DATA_AT + j] = data[si - DATA_AT + j]
            if op in (0xAE, 0xAF):
                regs[0] = struct.unpack_from("<I", data, di - DATA_AT)[0] if di - DATA_AT <= CASE_DATA - 4 else regs[0]
        flags = rng.getrandbits(12) & ~DF | (DF if down else 0)
        c = Case("chaines", pre + rep + bytes([op]), regs, flags, data)
        out.append(c)
    return out


@family("DAA/DAS/AAA/AAS/AAM/AAD", 2000)
def fam_bcd(rng, n):
    out = []
    for _ in range(n):
        regs = regs_random(rng)
        k = rng.randrange(6)
        regs[0] = (regs[0] & ~0xFFFF) | rng.getrandbits(16)
        if k < 4:
            code = bytes([(0x27, 0x2F, 0x37, 0x3F)[k]])
            mask = (CF | PF | AF | ZF | SF | DF) if k < 2 else (CF | AF | DF)
        else:
            base = rng.choice((10, 10, 0, 1, 16, 255, rng.randrange(256)))
            code = bytes([0xD4 if k == 4 else 0xD5, base])
            mask = PF | ZF | SF | DF
        c = Case("bcd", code, regs, rng.getrandbits(12))
        c.flags = mask
        out.append(c)
    return out


@family("CLC/STC/CMC/CLD/STD/SALC/NOP", 600)
def fam_flags(rng, n):
    out = []
    for _ in range(n):
        code = bytes([rng.choice((0xF8, 0xF9, 0xF5, 0xFC, 0xFD, 0x90))])
        if rng.random() < 0.2:
            code = rng.choice((b"\xF3\x90", b"\x0F\x1F\x00", b"\x0F\x1F\x44\x00\x00", b"\x66\x90", b"\x0F\x18\x00"))
            regs = regs_random(rng)
            regs[0] = DATA_AT
        else:
            regs = regs_random(rng)
        out.append(Case("drapeaux", code, regs, rng.getrandbits(12)))
    return out


@family("FAUTES (#DE, #UD, #BR, #PF)", 1500)
def fam_faults(rng, n):
    out = []
    for _ in range(n):
        regs, data = regs_random(rng), data_random(rng)
        k = rng.randrange(7)
        if k == 0:                                                  # #DE: by zero, overflow
            size = rng.choice((8, 16, 32))
            w = 0 if size == 8 else 1
            regs[1] = regs[1] & ~((1 << size) - 1) if rng.random() < 0.5 else regs[1] | ((1 << size) - 1)
            if rng.random() < 0.5:
                regs[2] = M32
                regs[0] = 0x80000000 if size == 32 else regs[0]
            code = size_prefix(size) + bytes([0xF6 + w]) + modrm(3, rng.choice((6, 7)), 1)
        elif k == 1:
            code = rng.choice((b"\x0F\x0B", b"\xFE\x10", b"\xFF\x38", b"\xC6\x08\x00", b"\xF0\x90", b"\xF0\x8B\x00",
                               b"\xF0\x01\xC0", b"\xF0\x83\x38\x01", b"\xF0\x0F\xA3\x00", b"\x8D\xC0", b"\x8C\xF0",
                               b"\x0F\xC7\xC8", b"\x0F\xB2\xC0"))
            regs[0] = DATA_AT
        elif k == 2:                                                # BOUND
            t = target_in(rng, 8)
            lo, hi = sorted((rng.randrange(-100, 100), rng.randrange(-100, 100)))
            struct.pack_into("<ii", data, t - DATA_AT, lo, hi)
            g = rng.choice((0, 2, 3, 5, 6, 7))
            regs[g] = rng.randrange(-120, 120) & M32
            code = b"\x62" + mem32(rng, regs, g, t, {g})
        elif k == 3:                                                # AAM 0
            code = b"\xD4\x00"
        elif k == 4:                                                # 16-bit addressing: below 64 KiB, #PF
            g = rng.choice((0, 1, 2))
            code = b"\x67" + bytes([rng.choice((0x8B, 0x03, 0x89, 0x33, 0x85))]) + mem16(rng, regs, g)
            if code[2] >> 6 == 3:
                code = b"\x67\x8B\x07"
                regs[7] = 0
        elif k == 5:                                                # a read of a missing page, things left as they were
            g = rng.choice((0, 1, 2, 3, 5, 6, 7))
            op = rng.choice((0x8B, 0x03, 0x23, 0x0B, 0x85, 0x87, 0x3B))
            code = bytes([op]) + modrm(0, g, 5) + p32(rng.choice((0, 0x1000, 0xFFF0, 0x8000)))
        else:                                                       # IDIV of the most negative by -1
            regs[0], regs[2], regs[1] = 0, 0x80000000, M32
            code = b"\xF7\xF9"
        c = Case("fautes", code, regs, rng.getrandbits(12), data)
        if k in (0, 6):
            c.flags = DF                                            # a DIV that does not fault leaves them undefined
        out.append(c)
    return out


@family("LOCK, PREFIXES REPETES, SALC, SFENCE, CHAINES EN 67", 3000)
def fam_prefixes(rng, n):
    out = []
    lockable = [(0x00, None), (0x01, None), (0x08, None), (0x09, None), (0x10, None), (0x11, None), (0x18, None),
                (0x19, None), (0x20, None), (0x21, None), (0x28, None), (0x29, None), (0x30, None), (0x31, None),
                (0x86, None), (0x87, None), (0x80, 0), (0x81, 0), (0x83, 0), (0xF6, 2), (0xF7, 3), (0xFE, 0), (0xFF, 1),
                (0x0FAB, None), (0x0FB3, None), (0x0FBB, None), (0x0FBA, 5), (0x0FB0, None), (0x0FB1, None),
                (0x0FC0, None), (0x0FC1, None), (0x0FC7, 1)]
    for _ in range(n):
        regs, data = regs_random(rng), data_random(rng)
        k = rng.randrange(6)
        if k <= 2:                                                  # LOCK with a memory destination
            op, sub = rng.choice(lockable)
            if sub is not None and op in (0x80, 0x81, 0x83):
                sub = rng.randrange(7)
            elif sub is not None and op in (0xF6, 0xF7):
                sub = rng.choice((2, 3))
            elif sub is not None and op in (0xFE, 0xFF):
                sub = rng.choice((0, 1))
            elif op == 0x0FBA:
                sub = rng.choice((5, 6, 7))
            g = rng.choice((0, 1, 2, 3, 5, 6, 7)) if sub is None else sub
            size = rng.choice((16, 32)) if op not in (0x00, 0x08, 0x10, 0x18, 0x20, 0x28, 0x30, 0x86, 0x80, 0xF6, 0xFE, 0x0FB0, 0x0FC0) else 8
            if op == 0x0FC7:
                size = 32
            t = target_in(rng, 8)
            avoid = {g} if sub is None else set()
            if op == 0x0FC7:
                avoid = {0, 1, 2, 3}
            if op == 0x0FB0 or op == 0x0FB1:
                avoid |= {0}
            body = (bytes([0x0F, op & 0xFF]) if op > 0xFF else bytes([op])) + mem32(rng, regs, g, t, avoid)
            if op in (0x80, 0x83, 0x0FBA):
                body += p8(rng.getrandbits(8))
            elif op == 0x81:
                body += p16(rng.getrandbits(16)) if size == 16 else p32(rng.getrandbits(32))
            code = b"\xF0" + size_prefix(size if op != 0x0FC7 else 32) + body
            mask = ARITH | DF
            if op in (0x08, 0x09, 0x20, 0x21, 0x30, 0x31) or (op in (0x80, 0x81, 0x83) and sub in (1, 4, 6)):
                mask &= ~AF
            if op in (0x0FAB, 0x0FB3, 0x0FBB, 0x0FBA):
                mask = CF | ZF | DF
            c = Case("lock", code, regs, rng.getrandbits(12), data)
            c.flags = mask
        elif k == 3:                                                # redundant prefixes, segment overrides
            pre = bytes(rng.choice((0x2E, 0x3E, 0x26, 0x36, 0x66, 0x3E)) for _ in range(rng.randrange(1, 5)))
            pre = bytes(b for b in pre if b != 0x66) or b"\x3E"
            g = rng.choice((0, 1, 2, 3, 5, 6, 7))
            code = pre + bytes([rng.choice((0x8B, 0x03, 0x2B, 0x33, 0x39))]) + mem32(rng, regs, g, target_in(rng, 4), {g})
            c = Case("prefixes", code, regs, rng.getrandbits(12), data)
        elif k == 4:                                                # SALC, SFENCE, a REP before RET
            code = rng.choice((b"\xD6", b"\x0F\xAE\xF8", b"\xF9\xD6", b"\xF5\xD6"))
            c = Case("prefixes", code, regs, rng.getrandbits(12), data)
        else:                                                       # strings with 16-bit addressing (CX, SI, DI)
            op = rng.choice((0xA4, 0xA5, 0xAA, 0xAB, 0xAC, 0xAD, 0xA6, 0xAE))
            regs[1] = (regs[1] & 0xFFFF0000) | rng.choice((0, 0, 1, 5))
            code = b"\x67" + rng.choice((b"\xF3", b"\xF2", b"")) + bytes([op])
            c = Case("prefixes", code, regs, rng.getrandbits(12), data)
        out.append(c)
    return out


# ================================================================ the x87
def x87_value(rng, lo=-40, hi=40, special=0.15, single=False):
    """A double for the x87: mostly normal, its exponent in [lo, hi]; sometimes 0, infinities, NaNs, ties."""
    r = rng.random()
    if r < special:
        return rng.choice((0.0, -0.0, 1.0, -1.0, 0.5, -0.5, 1.5, 2.5, -2.5, 3.0, math.inf, -math.inf,
                           dval(0x7FF8000000000000 | rng.getrandbits(20) << 10),       # QNaN
                           dval(0xFFF8000000000000 | rng.getrandbits(20) << 10),
                           dval(0x7FF0000000000000 | (rng.getrandbits(20) << 10) | 1)))  # SNaN
    if r < special + 0.1:
        return float(rng.randrange(-100000, 100000)) + rng.choice((0.0, 0.5, 0.25, 0.75))
    m = rng.getrandbits(23 if single else 52)
    e = rng.randrange(lo, hi)
    v = math.ldexp(1.0 + m / float(1 << (23 if single else 52)), e)
    return -v if rng.random() < 0.5 else v


def x87_stack(rng, n=None, **kw):
    n = rng.randrange(1, 8) if n is None else n
    return [x87_value(rng, **kw) for _ in range(n)]


def x87_others(rng):
    return [x87_value(rng, special=0.0) for _ in range(8)]


def x87_case(name, code, rng, st, fcw=0x027F, data=None, regs=None, cc=0, tol=0.0, flags=None, fsw=0):
    regs = regs or regs_random(rng)
    c = Case(name, code, regs, rng.getrandbits(12), data if data is not None else data_random(rng),
             fx_image(st, fcw=fcw, others=x87_others(rng), fsw=fsw))
    c.fsw = 0x3800 | (0x4500 if cc else 0) | (0x200 if cc == 2 else 0)
    c.st_tol = tol
    if flags is not None:
        c.flags = flags
    return c


PE_C1 = 0x0220                                                  # FSW's PE and C1
ARITH_OPS = (0, 1, 4, 5, 6, 7)                                  # FADD FMUL FSUB FSUBR FDIV FDIVR


@family("x87 FADD/FSUB/FSUBR/FMUL/FDIV/FDIVR (53 et 24 bits)", 5000)
def fam_x87_arith(rng, n):
    out = []
    for _ in range(n):
        single = rng.random() < 0.3
        fcw = 0x007F if single else 0x027F
        op = rng.choice(ARITH_OPS)
        k = rng.randrange(7)
        lo, hi = (-60, 60) if single else (-400, 400)
        st = x87_stack(rng, rng.randrange(2, 8), lo=lo, hi=hi, single=single)
        regs, data = regs_random(rng), data_random(rng)
        i = rng.randrange(len(st))
        t = target_in(rng, 8)
        if k == 0:
            code = bytes([0xD8, 0xC0 | op << 3 | i])                 # ST(0) = ST(0) op ST(i)
        elif k == 1:
            code = bytes([0xDC, 0xC0 | op << 3 | i])                 # ST(i) = ST(i) op ST(0)
        elif k == 2:
            code = bytes([0xDE, 0xC0 | op << 3 | max(i, 1)])         # ... and pop
        elif k == 3:                                                # m32
            v = x87_value(rng, -60, 60, single=True)
            struct.pack_into("<f", data, t - DATA_AT, v) if not math.isnan(v) else struct.pack_into("<I", data, t - DATA_AT, 0x7FC00000 | rng.getrandbits(22))
            code = b"\xD8" + mem32(rng, regs, op, t)
        elif k == 4:                                                # m64
            v = x87_value(rng, lo, hi, single=single)
            struct.pack_into("<Q", data, t - DATA_AT, dbits(v))
            code = b"\xDC" + mem32(rng, regs, op, t)
        elif k == 5:                                                # m32int
            struct.pack_into("<i", data, t - DATA_AT, rng.choice((0, 1, -1, 2, 3, 7, 10, -1000, 1 << 24, rng.randrange(-(1 << 31), 1 << 31))) if not single else rng.randrange(-(1 << 24), 1 << 24))
            code = b"\xDA" + mem32(rng, regs, op, t)
        else:                                                       # m16int
            struct.pack_into("<h", data, t - DATA_AT, rng.randrange(-32768, 32768))
            code = b"\xDE" + mem32(rng, regs, op, t)
        c = x87_case("x87-arith", code, rng, st, fcw, data, regs)
        c.fsw |= PE_C1                                              # PE and C1 (rounded up): exact
        out.append(c)
    return out


@family("x87 FLD/FST/FSTP/FILD/FIST/FISTP/FBLD/FBSTP/FXCH/FFREE (arrondis RC)", 5000)
def fam_x87_move(rng, n):
    out = []
    for _ in range(n):
        rc = rng.randrange(4)
        fcw = 0x027F | rc << 10
        st = x87_stack(rng, rng.randrange(0, 8), lo=-80, hi=80)
        regs, data = regs_random(rng), data_random(rng)
        t = target_in(rng, 10)
        k = rng.randrange(18)
        cc = 0
        wider = k == 2                                              # an operand wider than a double (see below)
        if k == 0:                                                  # FLD m32
            struct.pack_into("<I", data, t - DATA_AT, fbits(x87_value(rng, -60, 60, single=True)) if rng.random() < 0.8 else rng.getrandbits(32))
            code = b"\xD9" + mem32(rng, regs, 0, t)
        elif k == 1:                                                # FLD m64
            struct.pack_into("<Q", data, t - DATA_AT, dbits(x87_value(rng, -900, 900)))
            code = b"\xDD" + mem32(rng, regs, 0, t)
        elif k == 2:                                                # FLD m80, then FSTP m64, then the register cleaned
            raw = bytearray(to80(x87_value(rng, -900, 900)))
            if rng.random() < 0.5:
                raw[0:8] = p64(rng.getrandbits(64) | (1 << 63))      # more bits than a double
            if rng.random() < 0.1:
                raw[0:8] = p64(rng.getrandbits(63))                  # an unnormal (invalid)
            data[t - DATA_AT:t - DATA_AT + 10] = raw
            code = b"\xDB" + mem32(rng, regs, 5, t) + b"\xDD\x1D" + p32(DATA_AT + 0x3F0) + b"\xD9\xEE\xDD\xD8"
            st = st[:6]
        elif k == 3:                                                # FST/FSTP m32, m64
            code = bytes([rng.choice((0xD9, 0xDD))]) + mem32(rng, regs, rng.choice((2, 3)), t)
        elif k == 4:                                                # FSTP m80
            code = b"\xDB" + mem32(rng, regs, 7, t)
        elif k == 5:                                                # FST/FSTP ST(i), and the aliases
            i = rng.randrange(8)
            code = bytes(rng.choice(([0xDD, 0xD0 | i], [0xDD, 0xD8 | i], [0xD9, 0xD8 | i], [0xDF, 0xD0 | i], [0xDF, 0xD8 | i])))
        elif k == 6:                                                # FLD ST(i)
            code = bytes([0xD9, 0xC0 | rng.randrange(8)])
        elif k == 7:                                                # FILD m16, m32, m64
            w = rng.choice((2, 4, 8))
            v = rng.choice((0, 1, -1, rng.randrange(-(1 << (8 * w - 1)), 1 << (8 * w - 1))))
            if w == 8 and rng.random() < 0.7:
                v = rng.randrange(-(1 << 53), 1 << 53)
            data[t - DATA_AT:t - DATA_AT + w] = v.to_bytes(w, "little", signed=True)
            code = {2: b"\xDF", 4: b"\xDB", 8: b"\xDF"}[w] + mem32(rng, regs, {2: 0, 4: 0, 8: 5}[w], t)
            if w == 8 and abs(v) > 1 << 53:
                code += b"\xDD\x1D" + p32(DATA_AT + 0x3F0) + b"\xD9\xEE\xDD\xD8"
                st = st[:6]
                wider = True
        elif k == 8:                                                # FIST/FISTP m16, m32, FISTP m64, by RC
            if st:
                st[0] = rng.choice((x87_value(rng, -5, 66), float(rng.randrange(-40000, 40000)) + rng.choice((0.5, -0.5, 0.25, 0.75, 0.0)), 2147483647.5, -2147483648.5, 32767.5, -32768.5, 9.3e18, -9.2233720368547758e18))
            form = rng.randrange(5)
            code = [b"\xDF" + mem32(rng, regs, 2, t), b"\xDF" + mem32(rng, regs, 3, t), b"\xDB" + mem32(rng, regs, 2, t),
                    b"\xDB" + mem32(rng, regs, 3, t), b"\xDF" + mem32(rng, regs, 7, t)][form]
        elif k == 9:                                                # FBSTP by RC
            if st:
                st[0] = rng.choice((float(rng.randrange(-10 ** 15, 10 ** 15)) + rng.choice((0.0, 0.5, -0.5, 0.25)), 1e18, -1e18, 999999999999999999.0, rng.uniform(-1e17, 1e17), -0.0, 0.4, -0.4))
            code = b"\xDF" + mem32(rng, regs, 6, t)
        elif k == 10:                                               # FBLD (15 digits: exact in a double)
            v = rng.randrange(10 ** 15)
            digits = "%018d" % v
            bcd = bytes(int(digits[17 - 2 * j]) | int(digits[16 - 2 * j]) << 4 for j in range(9)) + bytes([0x80 if rng.random() < 0.5 else 0])
            data[t - DATA_AT:t - DATA_AT + 10] = bcd
            code = b"\xDF" + mem32(rng, regs, 4, t)
        elif k == 11:                                               # the constants, stored as doubles, then cleaned
            j = rng.choice((0, 1, 2, 3, 4, 5, 6))
            code = bytes([0xD9, 0xE8 + j])
            if j in (1, 2, 3, 4, 5):
                code += b"\xDD\x1D" + p32(t) + b"\xD9\xEE\xDD\xD8"
                wider = True
            st = st[:6]
        elif k == 12:                                               # FXCH, and the aliases
            i = rng.randrange(8)
            code = bytes(rng.choice(([0xD9, 0xC8 | i], [0xDD, 0xC8 | i], [0xDF, 0xC8 | i])))
        elif k == 13:                                               # FFREE FFREEP FINCSTP FDECSTP FNOP
            i = rng.randrange(8)
            code = bytes(rng.choice(([0xDD, 0xC0 | i], [0xDF, 0xC0 | i], [0xD9, 0xF7], [0xD9, 0xF6], [0xD9, 0xD0])))
        elif k == 14:                                               # FLDCW FNSTCW FNSTSW
            struct.pack_into("<H", data, t - DATA_AT, rng.choice((0x027F, 0x037F, 0x007F, 0x0E7F, 0x0C7F, 0x0A7F, 0x067F,
                                                               0x1F7F, 0xF07F, 0x003F, 0x103F, 0x027F | rng.getrandbits(16) & 0xF080)))
            code = rng.choice((b"\xD9" + mem32(rng, regs, 5, t), b"\xD9" + mem32(rng, regs, 7, t), b"\xDD" + mem32(rng, regs, 7, t), b"\xDF\xE0"))
        elif k == 15:                                               # FNINIT FNCLEX FWAIT
            code = rng.choice((b"\xDB\xE3", b"\xDB\xE2", b"\x9B", b"\x9B\xDB\xE2"))
        elif k == 16:                                               # FRNDINT by RC
            if st:
                st[0] = rng.choice((x87_value(rng, -3, 60), float(rng.randrange(-100, 100)) + rng.choice((0.5, -0.5, 0.25, 0.75, 0.0))))
            code = b"\xD9\xFC"
        else:                                                       # a full stack: FLD overflows; an empty one
            st = x87_stack(rng, rng.choice((0, 8)))
            code = rng.choice((b"\xD9\xE8", b"\xD9\xC0", b"\xDE\xC1", b"\xD9\xC9", b"\xDD" + mem32(rng, regs, 3, t)))
        if k not in (3, 8, 9, 16):
            fcw = 0x027F                                            # the others round to nearest whatever RC says
        c = x87_case("x87-transferts", code, rng, st, fcw, data, regs, cc)
        # PE: not where the PC rounds at the store a 64-bit significand the emulator rounded at the load (FLD m80,
        # FILD m64 beyond 2^53, the constants); C1: not after FFREE, FNOP, FLDCW, FNSTCW, FNSTSW, FNCLEX (undefined).
        c.fsw |= (0 if wider else 0x0020) | (0 if k in (13, 14, 15) else 0x0200)
        out.append(c)
    return out


@family("x87 FCOM/FUCOM/FCOMI/FUCOMI/FICOM/FTST/FXAM/FCMOVcc", 4000)
def fam_x87_compare(rng, n):
    out = []
    for _ in range(n):
        st = x87_stack(rng, rng.randrange(1, 8), lo=-30, hi=30, special=0.3)
        if len(st) > 1 and rng.random() < 0.2:
            st[1] = st[0]
        regs, data = regs_random(rng), data_random(rng)
        t = target_in(rng, 8)
        i = rng.randrange(8)
        k = rng.randrange(10)
        flags = None
        cc = 2
        if k == 0:
            code = bytes(rng.choice(([0xD8, 0xD0 | i], [0xD8, 0xD8 | i], [0xDC, 0xD0 | i], [0xDC, 0xD8 | i], [0xDE, 0xD0 | i], [0xDE, 0xD9])))
        elif k == 1:
            code = bytes(rng.choice(([0xDD, 0xE0 | i], [0xDD, 0xE8 | i], [0xDA, 0xE9])))
        elif k == 2:                                                # FCOMI FCOMIP FUCOMI FUCOMIP
            code = bytes([rng.choice((0xDB, 0xDF)), rng.choice((0xF0, 0xE8)) | i])
            flags = ARITH | DF
        elif k == 3:                                                # FCOM m32/m64
            struct.pack_into("<Q", data, t - DATA_AT, dbits(x87_value(rng, -30, 30, special=0.3)))
            if rng.random() < 0.5:
                struct.pack_into("<f", data, t - DATA_AT, st[0] if rng.random() < 0.3 and not math.isnan(st[0]) and abs(st[0]) < 1e30 else rng.uniform(-100, 100))
                code = b"\xD8" + mem32(rng, regs, rng.choice((2, 3)), t)
            else:
                code = b"\xDC" + mem32(rng, regs, rng.choice((2, 3)), t)
        elif k == 4:                                                # FICOM m16/m32
            struct.pack_into("<i", data, t - DATA_AT, rng.randrange(-1000, 1000))
            code = bytes([rng.choice((0xDA, 0xDE))]) + mem32(rng, regs, rng.choice((2, 3)), t)
        elif k == 5:
            code = b"\xD9\xE4"                                      # FTST
        elif k == 6:
            code = b"\xD9\xE5"                                      # FXAM
            if rng.random() < 0.3:
                st = x87_stack(rng, rng.randrange(0, 3))
        elif k == 7:                                                # FCMOVcc
            code = bytes([rng.choice((0xDA, 0xDB)), rng.choice((0xC0, 0xC8, 0xD0, 0xD8)) | i])
            cc = 0
        elif k == 8:                                                # FNSTSW AX after a compare
            code = bytes([0xD8, 0xD0 | i, 0xDF, 0xE0])
        else:                                                       # the usual: FCOMP, FNSTSW AX, TEST AH, JP
            code = bytes([0xD8, 0xD9, 0xDF, 0xE0, 0xF6, 0xC4, 0x05, 0x7A, 0x01, 0x40])
        c = x87_case("x87-comparaisons", code, rng, st, 0x027F, data, regs, cc, flags=flags)
        c.fsw |= 0x0020                                             # PE: no comparison rounds
        out.append(c)
    return out


@family("x87 FCHS/FABS/FSQRT/FSCALE/FXTRACT/FPREM/FPREM1", 4000)
def fam_x87_func(rng, n):
    out = []
    for _ in range(n):
        single = rng.random() < 0.2
        fcw = 0x007F if single else 0x027F
        st = x87_stack(rng, rng.randrange(2, 8), lo=-200, hi=200, single=single)
        k = rng.randrange(7)
        cc = 0
        if k == 0:
            code = b"\xD9\xE0"
        elif k == 1:
            code = b"\xD9\xE1"
        elif k == 2:
            code = b"\xD9\xFA"
            if rng.random() < 0.7:
                st[0] = abs(st[0]) if not math.isnan(st[0]) else st[0]
        elif k == 3:                                                # FSCALE: results inside the double's range
            st[1] = float(rng.randrange(-300, 300)) + rng.choice((0.0, 0.5, -0.75, 0.25))
            if rng.random() < 0.1:
                st[1] = rng.choice((math.inf, -math.inf, 0.0, -0.0))
            code = b"\xD9\xFD"
        elif k == 4:                                                # FXTRACT (a free register for its push)
            st = st[:7]
            code = b"\xD9\xF4"
        else:                                                       # FPREM FPREM1: exponents less than 64 apart
            a = x87_value(rng, -20, 60, special=0.1)
            b = x87_value(rng, -20, 30, special=0.1)
            if rng.random() < 0.3:
                b = float(rng.choice((1, 2, 3, 7, 10))) * rng.choice((1.0, -1.0))
                a = float(rng.randrange(-1000, 1000)) + rng.choice((0.0, 0.5))
            st[0], st[1] = a, b
            code = rng.choice((b"\xD9\xF8", b"\xD9\xF5"))
            cc = 2
        c = x87_case("x87-fonctions", code, rng, st, fcw, cc=cc)
        c.fsw |= PE_C1                                              # FSQRT's rounding; the others exact
        if k >= 5:
            ea = dbits(st[0]) >> 52 & 0x7FF
            eb = dbits(st[1]) >> 52 & 0x7FF
            if ea - eb >= 64:
                c.fsw = 0x3800 | 0x400
                c.st_tol = 1.0                                      # a partial remainder: only C2 compared
        out.append(c)
    return out


@family("x87 FSIN/FCOS/FSINCOS/FPTAN/FPATAN/F2XM1/FYL2X/FYL2XP1 (a 2^-50 pres)", 3000)
def fam_x87_trans(rng, n):
    out = []
    for _ in range(n):
        k = rng.randrange(8)
        st = x87_stack(rng, rng.randrange(2, 7), lo=-10, hi=10, special=0.0)
        if k <= 3:                                                  # an argument whose results are not near 0
            while True:
                x = rng.uniform(-1000, 1000) if rng.random() < 0.7 else rng.uniform(-4, 4)
                if min(abs(math.sin(x)), abs(math.cos(x))) > 0.01:
                    break
            st[0] = x
            code = [b"\xD9\xFE", b"\xD9\xFF", b"\xD9\xFB", b"\xD9\xF2"][k]
        elif k == 4:                                                # FPATAN
            st[0] = rng.choice((rng.uniform(-100, 100), rng.uniform(-1, 1), 0.0, -0.0, math.inf, -math.inf))
            st[1] = rng.choice((rng.uniform(-100, 100), rng.uniform(-1, 1), 0.0, -0.0, math.inf, -math.inf))
            code = b"\xD9\xF3"
        elif k == 5:                                                # F2XM1 in [-1, 1]
            st[0] = rng.choice((rng.uniform(-1, 1), rng.uniform(-1e-5, 1e-5), 0.0, -0.0, 1.0, -1.0, 0.5))
            code = b"\xD9\xF0"
        elif k == 6:                                                # FYL2X
            st[0] = rng.choice((math.ldexp(rng.uniform(1, 2), rng.randrange(-60, 60)), rng.uniform(0.5, 2.0), 1.0, 2.0))
            st[1] = rng.choice((rng.uniform(-100, 100), 1.0, -1.0, 2.5))
            if abs(math.log2(st[0])) < 1e-3:
                st[0] = 3.0
            code = b"\xD9\xF1"
        else:                                                       # FYL2XP1 in its range
            st[0] = rng.choice((rng.uniform(-0.29, 0.29), rng.uniform(-1e-6, 1e-6), 0.0, -0.0))
            st[1] = rng.choice((rng.uniform(-100, 100), 1.0, -1.0))
            code = b"\xD9\xF9"
        c = x87_case("x87-transcendantes", code, rng, st, cc=0)
        c.st_tol = 2.0 ** -50
        if k <= 3:
            c.fsw = 0x3800 | 0x400
        out.append(c)
    return out


@family("x87 FNSTENV/FLDENV/FNSAVE/FRSTOR/FXSAVE/FXRSTOR", 1200)
def fam_x87_env(rng, n):
    out = []
    for _ in range(n):
        st = x87_stack(rng, rng.randrange(0, 9), lo=-100, hi=100)
        regs, data = regs_random(rng), data_random(rng)
        k = rng.randrange(6)
        o16 = rng.random() < 0.3 and k < 4
        pre = b"\x66" if o16 else b""
        images = []
        if k == 0:                                                  # FNSTENV
            t = target_in(rng, 28)
            code = pre + b"\xD9" + mem32(rng, regs, 6, t)
            images.append((t - DATA_AT, "env16" if o16 else "env32", 0))
        elif k == 1:                                                # FLDENV of a stored one (then FNSTENV again)
            t = DATA_AT + 0x100
            code = pre + b"\xD9\x35" + p32(t) + b"\xD9\xE8" + pre + b"\xD9\x25" + p32(t) + pre + b"\xD9\x35" + p32(DATA_AT + 0x200)
            images += [(0x100, "env16" if o16 else "env32", 0), (0x200, "env16" if o16 else "env32", 0)]
        elif k == 2:                                                # FNSAVE
            t = target_in(rng, 108)
            code = pre + b"\xDD" + mem32(rng, regs, 6, t)
            images.append((t - DATA_AT, "save16" if o16 else "save32", 0))
        elif k == 3:                                                # FNSAVE, FLD1, FRSTOR, FNSAVE
            code = pre + b"\xDD\x35" + p32(DATA_AT + 0x100) + b"\xD9\xE8" + pre + b"\xDD\x25" + p32(DATA_AT + 0x100) + pre + b"\xDD\x35" + p32(DATA_AT + 0x200)
            images += [(0x100, "save16" if o16 else "save32", 0), (0x200, "save16" if o16 else "save32", 0)]
        elif k == 4:                                                # FXSAVE
            t = DATA_AT + 16 * rng.randrange(0, (CASE_DATA - 512) // 16)
            code = b"\x0F\xAE" + mem32(rng, regs, 0, t)
            images.append((t - DATA_AT, "fxsave", 0))
        else:                                                       # FXSAVE, change, FXRSTOR
            code = b"\x0F\xAE\x05" + p32(DATA_AT + 0x100) + b"\xD9\xEE\xDB\xE3\x0F\x57\xC0" + b"\x0F\xAE\x0D" + p32(DATA_AT + 0x100)
            images.append((0x100, "fxsave", 0))
        c = Case("x87-environnement", code, regs, rng.getrandbits(12), data,
                 fx_image(st, others=x87_others(rng), xmm=[[rng.getrandbits(32) for _ in range(4)] for _ in range(8)]))
        c.images = images
        out.append(c)
    return out


# ================================================================ MMX
MMX_OPS = [0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x6B, 0x6F, 0x74, 0x75, 0x76,
           0xD1, 0xD2, 0xD3, 0xD5, 0xD8, 0xD9, 0xDA, 0xDB, 0xDC, 0xDD, 0xDE, 0xDF, 0xE0, 0xE1, 0xE2, 0xE3, 0xE4, 0xE5,
           0xE8, 0xE9, 0xEA, 0xEB, 0xEC, 0xED, 0xEE, 0xEF, 0xF1, 0xF2, 0xF3, 0xF5, 0xF6, 0xF8, 0xF9, 0xFA, 0xFC, 0xFD,
           0xFE]


def mmx_value(rng):
    r = rng.random()
    if r < 0.3:
        return int.from_bytes(bytes(rng.choice((0, 1, 0x7F, 0x80, 0xFF, 0xFE)) for _ in range(8)), "little")
    if r < 0.4:
        return rng.choice((0, 0xFFFFFFFFFFFFFFFF, 0x8000800080008000, 0x7FFF7FFF7FFF7FFF, 64, 15, 16, 31, 32, 63))
    return rng.getrandbits(64)


@family("MMX et SSE entier (PADD... PSHUFW PMOVMSKB MASKMOVQ...)", 5000)
def fam_mmx(rng, n):
    out = []
    for _ in range(n):
        regs, data = regs_random(rng), data_random(rng)
        st = [("mm", mmx_value(rng)) if rng.random() < 0.85 else x87_value(rng) for _ in range(8)]
        k = rng.randrange(10)
        reg, rm = rng.randrange(8), rng.randrange(8)
        t = target_in(rng, 8)
        mem = rng.random() < 0.35
        if k <= 4:
            op = rng.choice(MMX_OPS)
            if op in (0xD1, 0xD2, 0xD3, 0xE1, 0xE2, 0xF1, 0xF2, 0xF3) and rng.random() < 0.7:
                st[rm] = ("mm", rng.choice((0, 1, 3, 7, 8, 15, 16, 17, 31, 32, 33, 63, 64, 65, 1 << 40)))
                if mem:
                    struct.pack_into("<Q", data, t - DATA_AT, st[rm][1])
            code = bytes([0x0F, op]) + (mem32(rng, regs, reg, t) if mem else modrm(3, reg, rm))
        elif k == 5:                                                # shifts by an immediate
            op = rng.choice((0x71, 0x72, 0x73))
            sub = rng.choice((2, 6) if op == 0x73 else (2, 4, 6))
            code = bytes([0x0F, op]) + modrm(3, sub, rm) + p8(rng.choice((0, 1, 7, 8, 15, 16, 31, 32, 63, 64, 200)))
        elif k == 6:                                                # MOVD MOVQ
            g = rng.choice((0, 1, 2, 3, 5, 6, 7))
            code = rng.choice((bytes([0x0F, 0x6E]) + (mem32(rng, regs, reg, t) if mem else modrm(3, reg, g)),
                               bytes([0x0F, 0x7E]) + (mem32(rng, regs, reg, t) if mem else modrm(3, reg, g)),
                               bytes([0x0F, 0x6F]) + (mem32(rng, regs, reg, t) if mem else modrm(3, reg, rm)),
                               bytes([0x0F, 0x7F]) + (mem32(rng, regs, reg, t) if mem else modrm(3, reg, rm)),
                               bytes([0x0F, 0xE7]) + mem32(rng, regs, reg, t)))
        elif k == 7:                                                # PSHUFW PINSRW PEXTRW PMOVMSKB
            g = rng.choice((0, 1, 2, 3, 5, 6, 7))
            code = rng.choice((bytes([0x0F, 0x70]) + (mem32(rng, regs, reg, t) if mem else modrm(3, reg, rm)) + p8(rng.getrandbits(8)),
                               bytes([0x0F, 0xC4]) + (mem32(rng, regs, reg, t) if mem else modrm(3, reg, g)) + p8(rng.getrandbits(8)),
                               bytes([0x0F, 0xC5]) + modrm(3, g, rm) + p8(rng.getrandbits(8)),
                               bytes([0x0F, 0xD7]) + modrm(3, g, rm)))
        elif k == 8:                                                # MASKMOVQ to DS:EDI
            regs[7] = target_in(rng, 8)
            code = bytes([0x0F, 0xF7]) + modrm(3, reg, rm)
        else:                                                       # EMMS, then x87 again
            code = rng.choice((b"\x0F\x77", b"\x0F\x77\xD9\xE8", bytes([0x0F, 0xEF]) + modrm(3, reg, rm) + b"\x0F\x77"))
        c = Case("mmx", code, regs, rng.getrandbits(12), data, fx_image(st, others=x87_others(rng)))
        out.append(c)
    return out


# ================================================================ SSE
def sse_value(rng, ints=False):
    r = rng.random()
    if ints and r < 0.4:
        return fbits(rng.choice((float(rng.randrange(-100000, 100000)) + rng.choice((0.5, -0.5, 0.25, 0.75, 0.0)),
                                 2147483520.0, -2147483648.0, 2147483648.0, -2147483904.0, 0.5, 1.5, 2.5, -1.5)))
    if r < 0.12:
        return rng.choice((0, 0x80000000, 0x3F800000, 0xBF800000, 0x7F800000, 0xFF800000, 0x7FC00000, 0xFFC00000,
                           0x7FC00000 | rng.getrandbits(22), 0x7F800001 | rng.getrandbits(21) << 1,
                           rng.getrandbits(23), 0x80000000 | rng.getrandbits(23), 0x00800000, 0x7F7FFFFF))
    if r < 0.2:
        return rng.getrandbits(32)
    e = rng.randrange(-30, 31) if r < 0.9 else rng.randrange(-126, 128)
    m = rng.getrandbits(23)
    return ((rng.getrandbits(1) << 31) | ((e + 127) << 23) | m) & M32


SSE_PS = [0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5C, 0x5D, 0x5E, 0x5F]
SSE_SS = [0x51, 0x52, 0x53, 0x58, 0x59, 0x5C, 0x5D, 0x5E, 0x5F]


@family("SSE (MOVAPS... ADDPS... CMPPS COMISS CVT... SHUFPS)", 7000)
def fam_sse(rng, n):
    out = []
    for _ in range(n):
        regs, data = regs_random(rng), data_random(rng)
        rc = rng.randrange(4) if rng.random() < 0.3 else 0
        mxcsr = rng.choice((0x1F80, 0x9F80)) | rc << 13
        xmm = [[sse_value(rng, ints=rng.random() < 0.2) for _ in range(4)] for _ in range(8)]
        st = [("mm", rng.getrandbits(64)) for _ in range(8)] if rng.random() < 0.5 else x87_stack(rng, rng.randrange(0, 8))
        reg, rm = rng.randrange(8), rng.randrange(8)
        mem = rng.random() < 0.35
        t = target_in(rng, 16, 16)
        for j in range(4):
            struct.pack_into("<I", data, t - DATA_AT + 4 * j, sse_value(rng))
        operand = mem32(rng, regs, reg, t) if mem else modrm(3, reg, rm)
        k = rng.randrange(12)
        tol = 0.0
        flags = None
        if k <= 3:
            op = rng.choice(SSE_PS)
            code = bytes([0x0F, op]) + operand
            if op in (0x52, 0x53):
                tol = 3 * 2.0 ** -12
        elif k <= 5:
            op = rng.choice(SSE_SS)
            code = bytes([0xF3, 0x0F, op]) + operand
            if op in (0x52, 0x53):
                tol = 3 * 2.0 ** -12
        elif k == 6:                                                # CMPPS CMPSS
            code = rng.choice((b"", b"\xF3")) + bytes([0x0F, 0xC2]) + operand + p8(rng.randrange(8))
        elif k == 7:                                                # COMISS UCOMISS
            code = bytes([0x0F, rng.choice((0x2E, 0x2F))]) + operand
            flags = ARITH | DF
        elif k == 8:                                                # the moves
            op = rng.choice((0x10, 0x11, 0x28, 0x29, 0x12, 0x13, 0x16, 0x17, 0x14, 0x15, 0x2B, 0x50, 0xC6))
            if op in (0x13, 0x17, 0x2B) and not mem:
                operand = mem32(rng, regs, reg, t)
            if op == 0x50:
                operand = modrm(3, rng.choice((0, 1, 2, 3, 5, 6, 7)), rm)
            code = (b"\xF3" if op in (0x10, 0x11) and rng.random() < 0.4 else b"") + bytes([0x0F, op]) + operand
            if op == 0xC6:
                code += p8(rng.getrandbits(8))
        elif k == 9:                                                # CVTSI2SS CVTSS2SI CVTTSS2SI
            g = rng.choice((0, 1, 2, 3, 5, 6, 7))
            op = rng.choice((0x2A, 0x2C, 0x2D))
            if op == 0x2A:
                code = b"\xF3\x0F\x2A" + (mem32(rng, regs, reg, t) if mem else modrm(3, reg, g))
                regs[g] = rng.choice((value(rng), rng.getrandbits(32), 16777217, -16777217 & M32))
            else:
                code = b"\xF3\x0F" + bytes([op]) + (mem32(rng, regs, g, t, {g}) if mem else modrm(3, g, rm))
                xmm[rm][0] = sse_value(rng, ints=True)
        elif k == 10:                                               # CVTPI2PS CVTPS2PI CVTTPS2PI
            op = rng.choice((0x2A, 0x2C, 0x2D))
            if op == 0x2A:
                st = [("mm", rng.getrandbits(64)) for _ in range(8)]
            else:
                xmm[rm][0], xmm[rm][1] = sse_value(rng, ints=True), sse_value(rng, ints=True)
            code = bytes([0x0F, op]) + operand
        else:                                                       # LDMXCSR STMXCSR
            struct.pack_into("<I", data, t - DATA_AT, rng.choice((0x1F80, 0x9F80, 0x3F80, 0x5F80, 0x7F80, 0x1F81, 0x1FBF)))
            code = b"\x0F\xAE" + mem32(rng, regs, rng.choice((2, 3)), t)
        if k not in (9, 10, 11):
            mxcsr &= ~0x6000                                        # arithmetic rounds to nearest (a known limit)
        c = Case("sse", code, regs, rng.getrandbits(12), data, fx_image(st, mxcsr=mxcsr, xmm=xmm, others=x87_others(rng)))
        c.xmm_tol = tol
        if flags is not None:
            c.flags = flags
        out.append(c)
    return out


# ================================================================ sequences: several instructions one after the other
# EBP holds the data window's middle (never written), ESP the top of the window (pushes and pops in pairs); the others
# (EAX ECX EDX EBX ESI EDI) are the sequence's own. After every instruction that leaves a flag undefined comes a CMP of
# two registers, which defines them all again: every flag is compared at the end, and none undefined is ever read.
SEQ = (0, 1, 2, 3, 6, 7)
SEQ_BASE = DATA_AT + 512                                            # EBP


def seq_mem(rng, reg_field, size):
    """[EBP + disp] naming `size` bytes inside the window (disp8 or disp32)."""
    d = rng.randrange(0, CASE_DATA - size + 1) - 512
    if -128 <= d <= 127 and rng.random() < 0.7:
        return modrm(1, reg_field, 5) + p8(d)
    return modrm(2, reg_field, 5) + p32(d)


def seq_san(rng):
    """CMP r32, r32: CF PF AF ZF SF OF defined again."""
    return b"\x39" + modrm(3, rng.choice(SEQ), rng.choice(SEQ))


def seq_one(rng):
    """One piece of a sequence: an instruction, or a few that belong together (each piece ends with every flag
    defined)."""
    k = rng.randrange(30)
    a, b = rng.choice(SEQ), rng.choice(SEQ)
    size = rng.choice((8, 16, 32))
    pre = size_prefix(size)
    w = 0 if size == 8 else 1
    ra = a if size != 8 else rng.randrange(8)                       # AL..BH are all the sequence's
    rb = b if size != 8 else rng.randrange(8)
    if k <= 4:                                                      # ALU r, r / r, imm / with memory
        op = rng.randrange(8)
        form = rng.randrange(5)
        if form == 0:
            code = pre + bytes([op * 8 + w + rng.choice((0, 2))]) + modrm(3, rb, ra)
        elif form == 1:
            imm = value(rng, size)
            if size == 8:
                code = bytes([0x80]) + modrm(3, op, ra) + p8(imm)
            elif rng.random() < 0.5:
                code = pre + bytes([0x83]) + modrm(3, op, ra) + p8(rng.randrange(256))
            else:
                code = pre + bytes([0x81]) + modrm(3, op, ra) + (p16(imm) if size == 16 else p32(imm))
        elif form == 2:
            code = pre + bytes([op * 8 + w + rng.choice((0, 2))]) + seq_mem(rng, rb, size // 8)
        elif form == 3:
            code = pre + bytes([0x80 if size == 8 else 0x83]) + seq_mem(rng, op, size // 8) + p8(rng.randrange(256))
        else:
            code = bytes([op * 8 + 5]) + p32(value(rng))                # EAX, imm32
        if op in (1, 4, 6):
            code += seq_san(rng)
        return code
    if k == 5:                                                      # INC DEC NEG NOT
        sub = rng.choice((0, 1, 2, 3))
        if sub < 2 and size == 32 and rng.random() < 0.5:
            return bytes([0x40 + 8 * sub + a])
        operand = modrm(3, sub if sub < 2 else sub, ra) if rng.random() < 0.6 else seq_mem(rng, sub, size // 8)
        return pre + bytes([0xFE + w if sub < 2 else 0xF6 + w]) + operand
    if k == 6:                                                      # MOV in every form
        form = rng.randrange(5)
        if form == 0:
            return pre + bytes([0x88 + w + rng.choice((0, 2))]) + modrm(3, rb, ra)
        if form == 1:
            imm = value(rng, size)
            return pre + bytes([(0xB0 if size == 8 else 0xB8) + ra]) + (p8(imm) if size == 8 else p16(imm) if size == 16 else p32(imm))
        if form == 2:
            return pre + bytes([0x8A + w]) + seq_mem(rng, rb, size // 8)
        if form == 3:
            return pre + bytes([0x88 + w]) + seq_mem(rng, rb, size // 8)
        imm = value(rng, size)
        return pre + bytes([0xC6 + w]) + seq_mem(rng, 0, size // 8) + (p8(imm) if size == 8 else p16(imm) if size == 16 else p32(imm))
    if k == 7:                                                      # MOVZX MOVSX, register or memory
        op = rng.choice((0xB6, 0xB7, 0xBE, 0xBF))
        src = seq_mem(rng, a, 1 if op in (0xB6, 0xBE) else 2) if rng.random() < 0.4 else modrm(3, a, rng.randrange(8) if op in (0xB6, 0xBE) else b)
        return rng.choice((b"", b"\x66")) + bytes([0x0F, op]) + src
    if k == 8:                                                      # LEA with SIB (no access)
        idx = rng.choice([q for q in range(8) if q != 4])
        return b"\x8D" + modrm(2, a, 4) + bytes([(rng.randrange(4) << 6) | (idx << 3) | rng.choice((0, 1, 2, 3, 5, 6, 7))]) + p32(value(rng))
    if k == 9:                                                      # an index set, then [EBP + index*scale + disp]
        s = rng.randrange(4)
        i = rng.randrange(0, 64)
        idx = rng.choice([q for q in SEQ if q != a])
        d = rng.randrange(0, CASE_DATA - 4 - (i << s) + 1) - 512
        return (bytes([0xB8 + idx]) + p32(i) + rng.choice((b"\x8B", b"\x03", b"\x2B", b"\x89")) + modrm(2, a, 4) +
                bytes([(s << 6) | (idx << 3) | 5]) + p32(d))
    if k == 10:                                                     # shifts and rotations: by 1, CL, imm8
        op = rng.choice((0, 1, 2, 3, 4, 5, 7))
        how = rng.randrange(3)
        if how == 0:
            code = pre + bytes([0xD0 + w]) + modrm(3, op, ra)
        elif how == 1:
            code = pre + bytes([0xD2 + w]) + modrm(3, op, ra if ra != 1 or size == 8 else 0)
        else:
            code = pre + bytes([0xC0 + w]) + modrm(3, op, ra) + p8(rng.choice((0, 1, 2, 3, 7, 8, 15, 16, 31, 33, rng.randrange(256))))
        return code + seq_san(rng)
    if k == 11:                                                     # SHLD SHRD 32 bits
        return bytes([0x0F, rng.choice((0xA4, 0xAC))]) + modrm(3, b, a) + p8(rng.randrange(32)) + seq_san(rng)
    if k == 12:                                                     # MUL IMUL (one, two, three operands)
        form = rng.randrange(4)
        if form == 0:
            code = pre + bytes([0xF6 + w]) + modrm(3, rng.choice((4, 5)), ra)
        elif form == 1:
            code = b"\x0F\xAF" + modrm(3, a, b)
        elif form == 2:
            code = b"\x6B" + modrm(3, a, b) + p8(rng.randrange(256))
        else:
            code = b"\x69" + modrm(3, a, b) + p32(value(rng))
        return code + seq_san(rng)
    if k == 13:                                                     # DIV IDIV that cannot fault
        signed = rng.random() < 0.5
        if size == 8:
            setup = (b"\x66\x0F\xBE\xC0" if signed else b"\x25\xFF\x00\x00\x00") + b"\x80\xC9\x01" + \
                    (b"\x80\xE1\x7F" if signed else b"")             # MOVSX AX,AL / AND EAX,FF; OR CL,1; AND CL,7F
            return setup + bytes([0xF6]) + modrm(3, 7 if signed else 6, 1) + seq_san(rng)
        if size == 16:
            setup = (b"\x66\x99" if signed else b"\x31\xD2") + b"\x83\xC9\x01" + (b"\x81\xE1\xFF\x7F\x00\x00" if signed else b"")
            return setup + b"\x66\xF7" + modrm(3, 7 if signed else 6, 1) + seq_san(rng)
        setup = (b"\x99" if signed else b"\x31\xD2") + b"\x83\xC9\x01" + (b"\x81\xE1\xFF\xFF\xFF\x7F" if signed else b"")
        return setup + b"\xF7" + modrm(3, 7 if signed else 6, 1) + seq_san(rng)
    if k == 14:                                                     # SETcc, CMOVcc
        if rng.random() < 0.5:
            return bytes([0x0F, 0x90 + rng.randrange(16)]) + (modrm(3, 0, rng.randrange(8)) if rng.random() < 0.6 else seq_mem(rng, 0, 1))
        src = modrm(3, a, b) if rng.random() < 0.6 else seq_mem(rng, a, 4)
        return rng.choice((b"", b"\x66")) + bytes([0x0F, 0x40 + rng.randrange(16)]) + src
    if k == 15:                                                     # Jcc, JMP over a few instructions
        filler = b"".join(bytes([0x40 + 8 * rng.randrange(2) + rng.choice(SEQ)]) for _ in range(rng.randrange(1, 4)))
        if rng.random() < 0.6:
            return bytes([0x70 + rng.randrange(16), len(filler)]) + filler
        if rng.random() < 0.5:
            return bytes([0x0F, 0x80 + rng.randrange(16)]) + p32(len(filler)) + filler
        return bytes([0xEB, len(filler)]) + filler
    if k == 16:                                                     # a small loop: DEC ECX, JNZ (or LOOP)
        body = b"".join(bytes([0x01 + 8 * rng.choice((0, 5, 2)), 0xC0 | (rng.choice((0, 2, 3, 6, 7)) << 3) | rng.choice((0, 2, 3, 6, 7))]) for _ in range(rng.randrange(1, 3)))
        turns = rng.randrange(1, 20)
        if rng.random() < 0.5:
            return b"\xB9" + p32(turns) + body + b"\x49\x75" + bytes([(-(len(body) + 3)) & 0xFF])
        return b"\xB9" + p32(turns) + body + b"\xE2" + bytes([(-(len(body) + 2)) & 0xFF]) + seq_san(rng)
    if k == 17:                                                     # XCHG XADD CMPXCHG BSWAP
        form = rng.randrange(5)
        if form == 0:
            return pre + bytes([0x86 + w]) + (modrm(3, rb, ra) if rng.random() < 0.5 else seq_mem(rng, rb, size // 8))
        if form == 1:
            return pre + bytes([0x0F, 0xC0 + w]) + (modrm(3, rb, ra) if rng.random() < 0.5 else seq_mem(rng, rb, size // 8))
        if form == 2:
            return pre + bytes([0x0F, 0xB0 + w]) + (modrm(3, rb, ra) if rng.random() < 0.5 else seq_mem(rng, rb, size // 8))
        if form == 3:
            return bytes([0x90 + a])
        return bytes([0x0F, 0xC8 + a])
    if k == 18:                                                     # BT* (then CMP), BSF BSR on a source not zero
        if rng.random() < 0.6:
            if rng.random() < 0.5:
                return b"\x0F\xBA" + modrm(3, rng.choice((4, 5, 6, 7)), a) + p8(rng.randrange(256)) + seq_san(rng)
            return bytes([0x0F, rng.choice((0xA3, 0xAB, 0xB3, 0xBB))]) + modrm(3, b, a) + seq_san(rng)
        return b"\x81" + modrm(3, 1, b) + p32(1 << rng.randrange(32)) + bytes([0x0F, rng.choice((0xBC, 0xBD))]) + modrm(3, a, b) + seq_san(rng)
    if k == 19:                                                     # PUSH then POP (registers, immediates, memory)
        first = rng.choice((bytes([0x50 + a]), b"\x6A" + p8(rng.randrange(256)), b"\x68" + p32(value(rng)),
                            b"\xFF" + seq_mem(rng, 6, 4), b"\x9C"))
        middle = b"".join(seq_one_simple(rng) for _ in range(rng.randrange(0, 3)))
        last = rng.choice((bytes([0x58 + b]), b"\x8F" + seq_mem(rng, 0, 4)))
        return first + middle + last
    if k == 20:                                                     # CALL, then POP its return address
        return b"\xE8" + p32(0) + bytes([0x58 + a])
    if k == 21:                                                     # strings: REP MOVS, STOS, LODS, CMPS, SCAS
        op = rng.choice((0xA4, 0xA5, 0xAA, 0xAB, 0xAC, 0xAD, 0xA6, 0xA7, 0xAE, 0xAF))
        each = 1 if not op & 1 else 4
        count = rng.randrange(0, 24)
        down = rng.random() < 0.4
        span = each * (count + 1)
        lo, hi = (span, CASE_DATA - each) if down else (0, CASE_DATA - span)
        si, di = rng.randrange(lo, hi + 1) - 512, rng.randrange(lo, hi + 1) - 512
        rep = rng.choice((b"\xF3", b"\xF2", b"")) if op in (0xA6, 0xA7, 0xAE, 0xAF) else rng.choice((b"\xF3", b""))
        code = b"\x8D\xB5" + p32(si) + b"\x8D\xBD" + p32(di) + b"\xB9" + p32(count) + (b"\xFD" if down else b"\xFC")
        return code + rep + bytes([op])
    if k == 22:                                                     # CBW CWDE CWD CDQ LAHF SAHF CMC STC CLC
        return rng.choice((b"\x98", b"\x66\x98", b"\x99", b"\x66\x99", b"\x9F", b"\x9E", b"\xF5", b"\xF9", b"\xF8"))
    if k == 23:                                                     # XLAT from a table inside the window
        return b"\x8D\x9D" + p32(rng.randrange(0, CASE_DATA - 256) - 512) + b"\xD7"
    if k == 24:                                                     # ENTER, a few instructions, LEAVE
        middle = b"".join(seq_one_simple(rng) for _ in range(rng.randrange(0, 3)))
        return b"\xC8" + p16(rng.randrange(0, 64)) + b"\x00" + middle + b"\xC9"
    if k == 25:                                                     # TEST (then CMP for AF)
        return pre + bytes([0x84 + w]) + modrm(3, rb, ra) + seq_san(rng)
    if k == 26:                                                     # ADC SBB chains on 64-bit numbers
        return b"\x01" + modrm(3, b, a) + b"\x11" + modrm(3, rng.choice(SEQ), rng.choice(SEQ)) + \
            rng.choice((b"\x29", b"\x19")) + modrm(3, rng.choice(SEQ), rng.choice(SEQ))
    return seq_one_simple(rng)


def seq_one_simple(rng):
    """A register-only instruction that defines every flag it changes (inside PUSH...POP, ENTER...LEAVE)."""
    a, b = rng.choice(SEQ), rng.choice(SEQ)
    return rng.choice((b"\x01" + modrm(3, b, a), b"\x29" + modrm(3, b, a), b"\x89" + modrm(3, b, a),
                       bytes([0x40 + a]), bytes([0x48 + a]), b"\xF7" + modrm(3, 3, a), b"\x0F" + bytes([0xC8 + a])))


@family("SEQUENCES DE 4 A 15 MORCEAUX ENTIERS DE SUITE (sauts, boucles, pile, chaines, divisions...)", 3000)
def fam_sequences(rng, n):
    out = []
    for _ in range(n):
        regs, data = regs_random(rng, DATA_AT + 0x3F0), data_random(rng)
        regs[5] = SEQ_BASE
        code, pieces = b"", 0
        want = rng.randrange(4, 16)
        while pieces < want:
            piece = seq_one(rng)
            if len(code) + len(piece) > CASE_CODE:
                break
            code += piece
            pieces += 1
        if not code:
            code = b"\x90"
        c = Case("sequences", code, regs, rng.getrandbits(12) & ~DF, data)
        out.append(c)
    return out


# ================================================================ the x87's images a double cannot carry
def raw80(rng):
    """An 80-bit image the emulator keeps whole: an unnormal, a pseudo-infinity, a pseudo-NaN, or exponent 0xFFFF as
    MMX leaves it (a NaN's or an infinity's low 11 bits cleared: the emulator's NaNs keep their 52 top bits only)."""
    k = rng.randrange(4)
    sign = rng.getrandbits(1) << 15
    if k == 0:                                                      # unnormal: an exponent, no integer bit
        return struct.pack("<QH", rng.getrandbits(63) | rng.choice((0, 1 << 62)), sign | rng.randrange(1, 0x7FFF))
    if k == 1:                                                      # pseudo-infinity
        return struct.pack("<QH", 0, sign | 0x7FFF)
    if k == 2:                                                      # pseudo-NaN
        return struct.pack("<QH", rng.randrange(1, 1 << 63), sign | 0x7FFF)
    m = rng.getrandbits(64)
    if m >> 63:
        m &= ~0x7FF
    return struct.pack("<QH", m, 0xFFFF)


@family("x87 IMAGES GARDEES TELLES QUELLES (non normalises, pseudo-infinis, pseudo-NaN, exposant FFFF)", 2000)
def fam_x87_raw(rng, n):
    out = []
    for _ in range(n):
        st = [raw80(rng) if rng.random() < 0.6 else x87_value(rng, -60, 60) for _ in range(rng.randrange(1, 8))]
        regs, data = regs_random(rng), data_random(rng)
        t = target_in(rng, 10)
        i = rng.randrange(len(st))
        k = rng.randrange(14)
        images = []
        if k == 0:                                                  # FLD ST(i)
            code = bytes([0xD9, 0xC0 | i])
        elif k == 1:                                                # FXCH and its aliases
            code = bytes(rng.choice(([0xD9, 0xC8 | i], [0xDD, 0xC8 | i], [0xDF, 0xC8 | i])))
        elif k == 2:                                                # FST, FSTP ST(i) and the aliases
            code = bytes(rng.choice(([0xDD, 0xD0 | i], [0xDD, 0xD8 | i], [0xD9, 0xD8 | i], [0xDF, 0xD0 | i],
                                     [0xDF, 0xD8 | i])))
        elif k == 3:                                                # FCHS FABS FXAM FTST
            code = rng.choice((b"\xD9\xE0", b"\xD9\xE1", b"\xD9\xE5", b"\xD9\xE4"))
        elif k == 4:                                                # FADD FMUL FSUB FDIV with a register
            code = bytes([rng.choice((0xD8, 0xDC)), 0xC0 | rng.choice((0, 1, 4, 6)) << 3 | i])
        elif k == 5:                                                # FCOM FUCOM FCOMI FUCOMI
            code = bytes(rng.choice(([0xD8, 0xD0 | i], [0xDD, 0xE0 | i], [0xDB, 0xF0 | i], [0xDB, 0xE8 | i])))
        elif k == 6:                                                # FCMOVcc
            code = bytes([rng.choice((0xDA, 0xDB)), rng.choice((0xC0, 0xC8, 0xD0, 0xD8)) | i])
        elif k == 7:                                                # FSTP m80, FSTP m64, FST m32, FISTP m32
            code = rng.choice((b"\xDB" + mem32(rng, regs, 7, t), b"\xDD" + mem32(rng, regs, 3, t),
                               b"\xD9" + mem32(rng, regs, 2, t), b"\xDB" + mem32(rng, regs, 3, t)))
        elif k == 8:                                                # FLD m80 of an image, then FSTP m80 elsewhere
            data[t - DATA_AT:t - DATA_AT + 10] = raw80(rng)
            st = st[:7]
            code = b"\xDB" + mem32(rng, regs, 5, t) + b"\xDB\x3D" + p32(DATA_AT + 0x3F0)
        elif k == 9:                                                # FNSAVE, FRSTOR (the images back), FNSAVE
            code = b"\xDD\x35" + p32(DATA_AT + 0x100) + b"\xDD\x25" + p32(DATA_AT + 0x100) + b"\xDD\x35" + \
                p32(DATA_AT + 0x200)
            images = [(0x100, "save32", 2), (0x200, "save32", 2)]
        elif k == 10:                                               # FXSAVE, FNINIT, FXRSTOR
            code = b"\x0F\xAE\x05" + p32(DATA_AT + 0x100) + b"\xDB\xE3" + b"\x0F\xAE\x0D" + p32(DATA_AT + 0x100)
            images = [(0x100, "fxsave", 2)]
        elif k == 11:                                               # FFREE FINCSTP FDECSTP
            code = bytes(rng.choice(([0xDD, 0xC0 | i], [0xD9, 0xF7], [0xD9, 0xF6])))
        elif k == 12:                                               # MMX: MOVQ to memory (an image's significand)
            code = b"\x0F\x7F" + mem32(rng, regs, rng.randrange(8), t)
        else:                                                       # FSQRT FRNDINT (they read it)
            code = rng.choice((b"\xD9\xFA", b"\xD9\xFC"))
        c = Case("x87-images", code, regs, rng.getrandbits(12), data, fx_image(st, others=x87_others(rng)))
        c.fsw = 0x3800 | 0x4500 | PE_C1 | 0x0041                    # TOP, C0 C2 C3, PE C1, IE SF
        c.images = images
        out.append(c)
    return out


# ================================================================ C1 worked out when FSW is read
@family("x87 C1 DE LA DERNIERE OPERATION LU PLUS TARD (PE deja leve ; FNSTSW, FNSTENV, FNSAVE, FXSAVE)", 2000)
def fam_x87_c1_later(rng, n):
    out = []
    for _ in range(n):
        single = rng.random() < 0.25
        fcw = 0x007F if single else 0x027F
        st = x87_stack(rng, rng.randrange(2, 8), lo=-150, hi=150, single=single, special=0.05)
        regs, data = regs_random(rng), data_random(rng)
        code = b""
        for _ in range(rng.randrange(1, 4)):                        # one to three operations, nothing popped
            i = rng.randrange(len(st))
            op = rng.choice(ARITH_OPS)
            code += rng.choice((bytes([0xD8, 0xC0 | op << 3 | i]), bytes([0xDC, 0xC0 | op << 3 | i]), b"\xD9\xFA"))
        flags = None
        images = []
        k = rng.randrange(8)
        if k == 0:                                                  # FNSTSW AX, then TOP, C1 and PE kept
            code += b"\xDF\xE0\x25" + p32(0x3A20)
            flags = ARITH & ~AF | DF
        elif k == 1:                                                # FNSTSW m16 (then its TOP, C1, PE kept)
            code += b"\xDD\x3D" + p32(DATA_AT + 0x10) + b"\x66\x81\x25" + p32(DATA_AT + 0x10) + p16(0x3A20)
            flags = ARITH & ~AF | DF
        elif k == 2:                                                # FNSTENV (its FSW: TOP, C0 C2 C3, C1)
            code += b"\xD9\x35" + p32(DATA_AT + 0x100)
            images = [(0x100, "env32", 2)]
        elif k == 3:                                                # FNSAVE, then FRSTOR (all back)
            code += b"\xDD\x35" + p32(DATA_AT + 0x100) + b"\xDD\x25" + p32(DATA_AT + 0x100)
            images = [(0x100, "save32", 2)]
        elif k == 4:                                                # FXSAVE
            code += b"\x0F\xAE\x05" + p32(DATA_AT + 0x100)
            images = [(0x100, "fxsave", 2)]
        elif k == 5:                                                # what leaves C1 as it is: FNOP, FNCLEX, FCMOVcc
            code += rng.choice((b"\xD9\xD0", b"\xDB\xE2", bytes([rng.choice((0xDA, 0xDB)),
                                                                     rng.choice((0xC0, 0xC8, 0xD0, 0xD8)) | 1])))
        elif k == 6:                                                # MMX, then EMMS (C1 as it is)
            code += b"\x0F\x6F\xC1\x0F\x77"
        c = x87_case("x87-c1-plus-tard", code, rng, st, fcw, data, regs, flags=flags,
                     fsw=rng.choice((0x20, 0x20, 0x220, 0x220, 0x200, 0)))
        c.fsw = 0x3800 | PE_C1
        c.images = images
        out.append(c)
    return out


# ================================================================ ARPL; the selectors that name nothing
@family("ARPL ; VERR VERW LAR LSL DE SELECTEURS QUI NE DESIGNENT RIEN (nuls, de la LDT, au-dela de la GDT)", 1500)
def fam_selectors(rng, n):
    out = []
    for _ in range(n):
        regs, data = regs_random(rng), data_random(rng)
        k = rng.randrange(7)
        g, r = rng.choice((0, 1, 2, 3, 5, 6, 7)), rng.choice((0, 1, 2, 3, 5, 6, 7))
        t = target_in(rng, 2)
        sel = rng.choice((rng.randrange(4), (rng.getrandbits(13) << 3) | 4 | rng.randrange(4),
                          0xF000 | (rng.getrandbits(9) << 3) | rng.randrange(4)))
        if k == 0:                                                  # ARPL r16, r16 (66: the same)
            code = (b"\x66" if rng.random() < 0.2 else b"") + b"\x63" + modrm(3, g, r)
        elif k == 1:                                                # ARPL m16, r16
            struct.pack_into("<H", data, t - DATA_AT, rng.getrandbits(16))
            code = b"\x63" + mem32(rng, regs, g, t, {g})
        elif k in (2, 3):                                           # VERR VERW r/m16
            if rng.random() < 0.5:
                regs[r] = (regs[r] & 0xFFFF0000) | sel
                code = b"\x0F\x00" + modrm(3, 4 + k - 2, r)
            else:
                struct.pack_into("<H", data, t - DATA_AT, sel)
                code = b"\x0F\x00" + mem32(rng, regs, 4 + k - 2, t)
        else:                                                       # LAR LSL r16/32, r/m16 (nothing written)
            op = rng.choice((0x02, 0x03))
            pre = b"\x66" if rng.random() < 0.3 else b""
            if k == 4:
                regs[r] = (regs[r] & 0xFFFF0000) | sel
                code = pre + bytes([0x0F, op]) + modrm(3, g, r)
            else:
                struct.pack_into("<H", data, t - DATA_AT, sel)
                code = pre + bytes([0x0F, op]) + mem32(rng, regs, g, t, {g})
        out.append(Case("selecteurs", code, regs, rng.getrandbits(12), data))
    return out


# ================================================================ running the cases
def run_emulator(lib, cases, one_by_one=0):
    blob = b"".join(c.pack() for c in cases)
    buf = ctypes.create_string_buffer(blob, len(blob))
    if lib.m_cases(buf, len(cases), one_by_one) != len(cases):
        sys.exit("ECHEC : m_cases n'a pas tout execute")
    raw = buf.raw
    return [raw[i * CASE_BYTES:(i + 1) * CASE_BYTES] for i in range(len(cases))]


def describe(case):
    return "code %s" % case.code.hex(" ")


def run_family(lib, exe, name, cases, machine=None):
    """The family's cases by the emulator (in one call and, for a tenth, one instruction at a time), by the whole
    machine (the same results to the byte) and by the PC."""
    emu = run_emulator(lib, cases)
    wrong = []
    same = 0
    if machine is not None:
        whole = run_emulator(machine, cases)
        for c, a, b in zip(cases, emu, whole):
            if a[1820:] == b[1820:]:
                same += 1
            else:
                ra, rb = Result(a), Result(b)
                wrong.append((c, ["toute la machine : " + (", ".join(differences(c, rb, ra)) or
                                                       "executees %d au lieu de %d" % (rb.executed, ra.executed))]))
    tenth = cases[::10]
    again = run_emulator(lib, tenth, 1)
    for k, (c, raw) in enumerate(zip(tenth, again)):
        if raw[1820:] != emu[10 * k][1820:]:
            a, b = Result(emu[10 * k]), Result(raw)
            wrong.append((c, ["une instruction a la fois : " + (", ".join(differences(c, b, a)) or "executed %d/%d" % (b.executed, a.executed))]))
    sent = [i for i, c in enumerate(cases) if c.native]
    compared = 0
    if exe is not None and sent:
        nat = native(exe, b"".join(cases[i].pack() for i in sent))
        for j, i in enumerate(sent):
            r = nat[j * CASE_BYTES:(j + 1) * CASE_BYTES]
            n = Result(r)
            if n.fault in (HELPER_DIED, FAULT_OTHER, FAULT_ENDLESS):
                wrong.append((cases[i], ["le PC n'a pas pu l'executer (faute %X)" % n.fault]))
                continue
            d = differences(cases[i], Result(emu[i]), n)
            compared += 1
            if d:
                wrong.append((cases[i], d))
    return compared, len(tenth), same, wrong


# ================================================================ the unit trials (the emulator alone)
class Unit:
    """A machine of the bench for one trial: the code at CODE, the data at DATA, a stack below STACK."""
    CODE, DATA, STACK = 0x00400000, 0x00500000, 0x00700000

    def __init__(self, lib, code=b"", data=b""):
        self.lib = lib
        lib.m_start()
        lib.m_map(self.CODE, 4, 0)
        lib.m_map(self.DATA, 4, 0)
        lib.m_map(self.STACK - 0x4000, 4, 0)
        self.put(self.CODE, code)
        if data:
            self.put(self.DATA, data)
        lib.m_thread(self.CODE, self.STACK - 0x100, 0)

    def put(self, va, b):
        if b and not self.lib.m_put(va, bytes(b), len(b)):
            raise RuntimeError("m_put %08X" % va)

    def get(self, va, n):
        out = ctypes.create_string_buffer(n)
        if not self.lib.m_get(va, out, n):
            raise RuntimeError("m_get %08X" % va)
        return out.raw

    def reg(self, i):
        return self.lib.m_reg(i)

    def set(self, i, v):
        self.lib.m_set_reg(i, v & M32)

    def run(self, n=10000):
        return self.lib.m_run(n)

    def info(self, i):
        return self.lib.m_info(i)


STOP_DONE, STOP_KERNEL, STOP_INT3, STOP_HALT, STOP_FAULT, STOP_REQUEST = range(6)


def unit_trials(lib):
    """Each trial: (its name, a function returning a list of what is wrong)."""
    trials = []

    def trial(f):
        trials.append(f)
        return f

    def expect(errs, what, got, want):
        if got != want:
            errs.append("%s %s au lieu de %s" % (what, hex(got) if isinstance(got, int) else got,
                                                hex(want) if isinstance(want, int) else want))

    @trial
    def cpuid():
        errs = []
        want = {0: (2, 0x756E6547, 0x6C65746E, 0x49656E69), 1: (0x0000068A, 0, 0, 0x0383F9FF),
                2: (0x03020101, 0, 0, 0x0C040841), 3: (0x03020101, 0, 0, 0x0C040841),
                0x80000000: (0x03020101, 0, 0, 0x0C040841)}
        for leaf, w in want.items():
            u = Unit(lib, b"\x0F\xA2\xCC")
            u.set(0, leaf)
            expect(errs, "arret", u.run(), STOP_INT3)
            expect(errs, "CPUID %X" % leaf, (u.reg(0), u.reg(3), u.reg(1), u.reg(2)), w)
        return errs

    @trial
    def rdtsc():
        errs = []
        u = Unit(lib, b"\x0F\x31\x89\xC6" + b"\x90" * 50 + b"\x0F\x31\xCC")
        lib.m_set_cycles(1000, 7)
        u.run()
        expect(errs, "premier RDTSC", (u.reg(2) << 32) | u.reg(6), (7 << 32) + 1000 + 1)
        expect(errs, "ecart", u.reg(0) - u.reg(6), 52)
        expect(errs, "cycles apres", (u.info(7) << 32) | u.info(6), (7 << 32) + 1000 + 54)
        expect(errs, "instructions", u.info(5), 54)
        return errs

    @trial
    def kernel_trap():
        errs = []
        trap = Unit.CODE + 0x100
        u = Unit(lib, b"\xE8" + p32(trap - (Unit.CODE + 5)) + b"\x89\xC3\xE8" + p32(trap + 4 - (Unit.CODE + 12)) + b"\xCC")
        u.put(trap, b"\xFE\x38\x34\x12\xFE\x38\xFF\xFF")
        lib.m_kernel_time(500)
        stop = u.run()
        expect(errs, "arret apres le second piege", stop, STOP_KERNEL)
        expect(errs, "numero", lib.m_kernel(0, 0), 0x1234)
        expect(errs, "EIP vu par le noyau", lib.m_kernel(0, 1), trap + 4)
        expect(errs, "cycles vus par le noyau", lib.m_kernel(0, 2), 2)
        expect(errs, "EAX rendu", u.reg(3), 0x4B001234)
        expect(errs, "second numero", lib.m_kernel(1, 0), 0xFFFF)
        expect(errs, "EIP apres le second", u.reg(8), Unit.CODE + 12)
        expect(errs, "cycles (le temps ajoute par le noyau)", u.info(6), 5 + 500 * 2)
        u.run()
        expect(errs, "reprise jusqu'a INT3", u.reg(8), Unit.CODE + 13)
        return errs

    @trial
    def int3_hlt():
        errs = []
        u = Unit(lib, b"\x90\xCC\x90\xF4\x90\xCD\x03")
        expect(errs, "INT3", u.run(), STOP_INT3)
        expect(errs, "EIP apres INT3", u.reg(8), Unit.CODE + 2)
        expect(errs, "HLT", u.run(), STOP_HALT)
        expect(errs, "EIP apres HLT", u.reg(8), Unit.CODE + 4)
        expect(errs, "INT 3 (CD 03)", u.run(), STOP_INT3)
        expect(errs, "EIP apres CD 03", u.reg(8), Unit.CODE + 7)
        return errs

    @trial
    def page_faults():
        errs = []
        u = Unit(lib, b"\x40\x8B\x05\x00\x00\x00\x50")
        expect(errs, "lecture absente", u.run(), STOP_FAULT)
        expect(errs, "vecteur", u.info(1), 14)
        expect(errs, "code", u.info(2), 0)
        expect(errs, "adresse", u.info(3), 0x50000000)
        expect(errs, "eip de la faute", u.info(4), Unit.CODE + 1)
        expect(errs, "EIP", u.reg(8), Unit.CODE + 1)
        expect(errs, "instructions", u.info(5), 1)
        lib.m_map(0x00600000, 1, 1)
        u2 = Unit(lib, b"\xC7\x05\x10\x00\x60\x00\x01\x00\x00\x00")
        lib.m_map(0x00600000, 1, 1)
        expect(errs, "ecriture en lecture seule", u2.run(), STOP_FAULT)
        expect(errs, "code (presente, ecriture)", u2.info(2), 3)
        expect(errs, "adresse", u2.info(3), 0x00600010)
        u3 = Unit(lib, b"\xE9" + p32(0x60000000 - (Unit.CODE + 5)))
        expect(errs, "saut vers une page absente", u3.run(), STOP_FAULT)
        expect(errs, "code (lecture d'instruction)", u3.info(2), 0x10)
        expect(errs, "adresse", u3.info(3), 0x60000000)
        expect(errs, "eip", u3.info(4), 0x60000000)
        u4 = Unit(lib, b"\x8B\x05\x00\x00\x00\x50")             # nothing changed by the faulting read
        u4.set(0, 0x11111111)
        u4.run()
        expect(errs, "EAX inchange", u4.reg(0), 0x11111111)
        return errs

    @trial
    def across_pages():
        errs = []
        u = Unit(lib)
        lib.m_map(Unit.CODE + 0x4000, 1, 3)
        u.put(Unit.CODE + 0x3FFF, b"\x90")                         # a NOP at the last byte, nothing after: runs
        u.set(8, Unit.CODE + 0x3FFF)
        stop = u.run()
        expect(errs, "NOP en fin de page", stop, STOP_FAULT)
        expect(errs, "faute a la page suivante", u.info(3), Unit.CODE + 0x4000)
        expect(errs, "instructions", u.info(5), 1)
        u.put(Unit.CODE + 0x3FFE, b"\xB8\x01")                     # MOV EAX, imm32 across the edge: needs the bytes
        u.set(8, Unit.CODE + 0x3FFE)
        stop = u.run()
        expect(errs, "MOV a cheval", stop, STOP_FAULT)
        expect(errs, "code", u.info(2), 0x10)
        expect(errs, "eip", u.info(4), Unit.CODE + 0x3FFE)
        lib.m_map(Unit.CODE + 0x4000, 1, 0)
        u.put(Unit.CODE + 0x3FFA, b"\xB8\x78\x56\x34\x12\x05\x01\x00\x00\x00\xCC")
        u.set(8, Unit.CODE + 0x3FFA)
        u.run()
        expect(errs, "a cheval sur deux pages presentes", u.reg(0), 0x12345679)
        return errs

    @trial
    def fs_relative():
        errs = []
        u = Unit(lib, b"\x64\xA1\x08\x00\x00\x00\x64\x89\x1D\x10\x00\x00\x00\x64\x8B\x4E\x04\x65\x8B\x16\xCC")
        u.put(Unit.DATA, struct.pack("<IIII", 0xA, 0xB, 0xC, 0xD))
        u.set(10, Unit.DATA)
        u.set(11, Unit.DATA + 4)
        u.set(3, 0xFEEDFACE)
        u.set(6, 4)
        u.run()
        expect(errs, "MOV EAX, FS:[8]", u.reg(0), 0xC)
        expect(errs, "MOV FS:[16], EBX", struct.unpack("<I", u.get(Unit.DATA + 16, 4))[0], 0xFEEDFACE)
        expect(errs, "MOV ECX, FS:[ESI+4]", u.reg(1), 0xC)
        expect(errs, "MOV EDX, GS:[ESI]", u.reg(2), 0xC)
        return errs

    @trial
    def rep_resumed():
        errs = []
        src = bytes(random.Random(5).getrandbits(8) for _ in range(8000))
        results = []
        for cut in (0, 1, 7, 300, 1999):
            u = Unit(lib, b"\xF3\xA5\xCC")
            u.put(Unit.DATA, src)
            u.set(6, Unit.DATA)
            u.set(7, Unit.DATA + 0x2000 + 2)
            u.set(1, 2000)
            if cut:
                stop = u.run(cut)
                expect(errs, "arret au budget (%d)" % cut, stop, STOP_DONE)
                expect(errs, "EIP sur l'instruction (%d)" % cut, u.reg(8), Unit.CODE)
                expect(errs, "ECX (%d)" % cut, u.reg(1), 2000 - cut)
            while u.run(cut or 100000) == STOP_DONE:
                pass
            results.append(u.get(Unit.DATA + 0x2000, 8008))
            expect(errs, "ECX final", u.reg(1), 0)
        if any(r != results[0] for r in results):
            errs.append("la memoire differe selon la coupure")
        expect(errs, "copie", results[0][2:8002] == src, True)
        u = Unit(lib, b"\xF3\xA4\xCC")                              # overlapping, forward: the byte repeated
        u.put(Unit.DATA, b"\x5A" + bytes(99))
        u.set(6, Unit.DATA)
        u.set(7, Unit.DATA + 1)
        u.set(1, 99)
        u.run()
        expect(errs, "MOVSB qui se recouvre", u.get(Unit.DATA, 100), b"\x5A" * 100)
        return errs

    @trial
    def invalid():
        errs = []
        for code, vec, what in ((b"\xF0\x90", 6, "LOCK NOP"), (b"\xF0\x8B\x00", 6, "LOCK MOV"), (b"\xF0\x01\xC0", 6, "LOCK ADD reg"),
                                (b"\x66\x0F\x58\xC1", 6, "ADDPD"), (b"\xF2\x0F\x58\xC1", 6, "ADDSD"), (b"\x66\x0F\xEF\xC1", 6, "PXOR xmm"),
                                (b"\xF3\x0F\x6F\xC1", 6, "MOVDQU"), (b"\x0F\xC3\x00", 6, "MOVNTI"), (b"\x0F\xAE\x38", 6, "CLFLUSH"),
                                (b"\x0F\xAE\xE8", 6, "LFENCE"), (b"\x0F\xAE\xF0", 6, "MFENCE"), (b"\xDB\x08", 6, "FISTTP m32"),
                                (b"\xDD\x08", 6, "FISTTP m64"), (b"\xDF\x08", 6, "FISTTP m16"), (b"\x0F\x0F\xC1\x9E", 6, "3DNow!"),
                                (b"\x0F\x0D\x00", 6, "PREFETCH 3DNow!"), (b"\x0F\x34", 6, "SYSENTER"), (b"\x0F\x00\x30", 6, "0F 00 /6"),
                                (b"\x0F\x00\xF8", 6, "0F 00 /7"), (b"\x0F\x0B", 6, "UD2"),
                                (b"\x8E\xC8", 6, "MOV CS"), (b"\xFE\x20", 6, "FE /4"), (b"\x0F\x38\x00\xC0", 6, "PSHUFB"),
                                (b"\xF1", 1, "ICEBP"), (b"\xCD\x21", 0x21, "INT 21"), (b"\xD4\x00", 0, "AAM 0"),
                                (b"\x66" * 14 + b"\x90", None, "15 octets"), (b"\x66" * 15 + b"\x90", 13, "16 octets"),
                                (b"\x0F\x28\x05" + p32(Unit.DATA + 8), 13, "MOVAPS mal aligne"),
                                (b"\x0F\xAE\x15" + p32(Unit.DATA), 13, "LDMXCSR bit 6"),
                                (b"\x0F\xAE\x05" + p32(Unit.DATA + 8), 13, "FXSAVE mal aligne"),
                                (b"\x0F\x18\x00\x0F\x1F\x00\x0F\x19\x00", None, "PREFETCH et NOP longs sans lecture")):
            u = Unit(lib, code + b"\xCC")
            u.put(Unit.DATA, struct.pack("<I", 0x1FC0))
            u.set(0, 0x50000000)
            stop = u.run()
            if vec is None:
                expect(errs, what, stop, STOP_INT3)
            else:
                expect(errs, what + " (arret)", stop, STOP_FAULT)
                expect(errs, what + " (vecteur)", u.info(1), vec)
                expect(errs, what + " (eip)", u.info(4), Unit.CODE)
        u = Unit(lib, b"\xB0\x7F\x04\x01\xCE\x90")                  # INTO after an overflow: a trap
        expect(errs, "INTO", u.run(), STOP_FAULT)
        expect(errs, "INTO vecteur", u.info(1), 4)
        expect(errs, "INTO EIP apres", u.reg(8), Unit.CODE + 5)
        u = Unit(lib, b"\x9C\x81\x0C\x24\x00\x01\x00\x00\x9D\x40\x40\x40")  # PUSHF, OR TF, POPF: #DB after the next
        u.run()
        expect(errs, "TF : vecteur", u.info(1), 1)
        expect(errs, "TF : EIP apres l'instruction suivante", u.reg(8), Unit.CODE + 10)
        expect(errs, "TF : EAX", u.reg(0), 1)
        return errs

    @trial
    def fx_round_trip():
        errs = []
        rng = random.Random(9)
        for k in range(200):
            st = [("mm", rng.getrandbits(64)) if rng.random() < 0.3 else x87_value(rng, -1000, 1000) for _ in range(8)]
            img = bytearray(fx_image(st, fcw=rng.choice((0x027F, 0x037F, 0x007F)), mxcsr=rng.choice((0x1F80, 0x9F80, 0x7F80)),
                                     xmm=[[rng.getrandbits(32) for _ in range(4)] for _ in range(8)], top=rng.randrange(8)))
            img[4] = rng.getrandbits(8)
            struct.pack_into("<HIH", img, 6, rng.getrandbits(11), rng.getrandbits(32), 0)
            struct.pack_into("<I", img, 16, rng.getrandbits(32))
            struct.pack_into("<I", img, 28, 0x0000FFBF)
            lib.m_start()
            lib.m_set_fx(bytes(img))
            out = ctypes.create_string_buffer(512)
            lib.m_fx(out)
            if out.raw[:288] != bytes(img[:288]):
                first = next(i for i in range(288) if out.raw[i] != img[i])
                errs.append("image %d : octet %d %02X au lieu de %02X" % (k, first, out.raw[first], img[first]))
                break
        return errs

    @trial
    def self_modifying():
        errs = []
        u = Unit(lib, b"\xC6\x05" + p32(Unit.CODE + 8) + b"\x05\xB8\x01\x00\x00\x00\xCC")
        u.run()
        expect(errs, "l'immediat change avant d'etre lu", u.reg(0), 5)
        u = Unit(lib, b"\xC7\x05" + p32(Unit.CODE + 10) + b"\x90\x90\x90\xCC" + b"\x40" * 4 + b"\xCC")
        u.set(0, 0)
        u.run()
        expect(errs, "des instructions remplacees", u.reg(0), 0)
        return errs

    @trial
    def cmpxchg8b_enter():
        errs = []
        u = Unit(lib, b"\x0F\xC7\x0D" + p32(Unit.DATA) + b"\x0F\xC7\x0D" + p32(Unit.DATA) + b"\xCC")
        u.put(Unit.DATA, struct.pack("<II", 0x11111111, 0x22222222))
        for i, v in ((0, 0x11111111), (2, 0x22222222), (3, 0xAAAAAAAA), (1, 0xBBBBBBBB)):
            u.set(i, v)
        u.run()
        expect(errs, "CMPXCHG8B : memoire", u.get(Unit.DATA, 8), struct.pack("<II", 0xAAAAAAAA, 0xBBBBBBBB))
        expect(errs, "CMPXCHG8B : EDX:EAX apres l'echec", (u.reg(2), u.reg(0)), (0xBBBBBBBB, 0xAAAAAAAA))
        u = Unit(lib, b"\xC8\x10\x00\x03\xCC")
        sp, bp = Unit.STACK - 0x100, Unit.STACK - 0x80
        u.set(5, bp)
        u.put(bp - 8, struct.pack("<II", 0x55555555, 0x44444444))
        u.run()
        expect(errs, "ENTER 16, 3 : EBP", u.reg(5), sp - 4)
        expect(errs, "ENTER 16, 3 : ESP", u.reg(4), sp - 4 - 12 - 16)
        expect(errs, "ENTER 16, 3 : la pile", struct.unpack("<IIII", u.get(sp - 16, 16)), (sp - 4, 0x55555555, 0x44444444, bp))
        return errs

    @trial
    def system():
        errs = []
        code = (b"\x0F\x20\xC0\x0F\x20\xE3\x0F\x22\xD9\x0F\x20\xDA\x89\x15" + p32(Unit.DATA + 16) +   # MOV EAX,CR0  EBX,CR4  CR3,ECX  EDX,CR3
                b"\x0F\x01\x05" + p32(Unit.DATA) + b"\x0F\x01\x0D" + p32(Unit.DATA + 8) +
                b"\xB9\x34\x12\x00\x00\xB8\x78\x56\x00\x00\xBA\xBC\x9A\x00\x00\x0F\x30" +   # WRMSR 0x1234
                b"\x31\xC0\x31\xD2\x0F\x32\x89\xC6\x89\xD7" +                         # RDMSR 0x1234
                b"\xB9\x10\x00\x00\x00\x0F\x32\x89\xC5" +                             # RDMSR 0x10 (the TSC)
                b"\x66\xB8\x23\x00\x8E\xD8\x8C\xD9\x0F\xA0\x5A\x0F\x01\xE0\xCC")      # MOV DS,AX; MOV ECX,DS; PUSH FS; POP EDX; SMSW EAX
        u = Unit(lib, code)
        u.set(1, 0x00ABC000)
        u.run()
        expect(errs, "CR4", u.reg(3), 0x610)
        expect(errs, "CR3 ecrit puis lu", struct.unpack("<I", u.get(Unit.DATA + 16, 4))[0], 0x00ABC000)
        expect(errs, "SGDT", u.get(Unit.DATA, 6), b"\xFF\x03\x00\xF0\x00\x80")
        expect(errs, "SIDT", u.get(Unit.DATA + 8, 6), b"\xFF\x03\x00\xF0\x00\x80")
        expect(errs, "RDMSR apres WRMSR", (u.reg(7), u.reg(6)), (0x9ABC, 0x5678))
        expect(errs, "RDMSR 0x10", u.reg(5) > 0, True)
        expect(errs, "MOV ECX, DS", u.reg(1), 0x23)
        expect(errs, "PUSH FS", u.reg(2), 0x20)
        expect(errs, "SMSW", u.reg(0) & 0xFFFF, 0x0033)
        return errs

    @trial
    def ports():
        errs = []
        code = b"\xE4\x60\xB0\x11\xE6\x80\x66\xBA\xF8\x0C\xED\x66\xEF\xBF" + p32(Unit.DATA) + b"\xB9\x03\x00\x00\x00\xF3\x6C\xCC"
        u = Unit(lib, code)
        lib.m_port_value(0xA1B2C3D4)
        u.run()
        expect(errs, "IN AL, 60h", lib.m_port(0, 1), 0x60)
        expect(errs, "OUT 80h, AL", (lib.m_port(1, 0), lib.m_port(1, 1), lib.m_port(1, 3)), (1, 0x80, 0x11))
        expect(errs, "IN EAX, DX", (lib.m_port(2, 1), lib.m_port(2, 2)), (0xCF8, 4))
        expect(errs, "OUT DX, AX", (lib.m_port(3, 2), lib.m_port(3, 3)), (2, 0xC3D4))
        expect(errs, "REP INSB", u.get(Unit.DATA, 3), b"\xD4\xD4\xD4")
        expect(errs, "acces aux ports", u.info(16), 7)
        return errs

    @trial
    def devices():
        errs = []
        lib.m_start()
        u = Unit(lib, b"\xA3\x04\x00\x00\xFD\x8B\x1D\x04\x00\x00\xFD\xF7\x05\x04\x00\x00\xFD\x00\x00\x00\x80\xCC")
        lib.m_map(0xFD000000, 1, 2)
        u.set(0, 0x89ABCDEF)
        u.set(9, 0x202)
        u.run()
        expect(errs, "relu d'un peripherique", u.reg(3), 0x89ABCDEF)
        expect(errs, "ecritures", u.info(14), 1)
        expect(errs, "lectures", u.info(13), 2)
        expect(errs, "SF apres TEST", u.reg(9) & SF, SF)
        u = Unit(lib, b"\x90\x90\xCC")
        lib.m_stop(STOP_REQUEST)
        expect(errs, "x->stop avant", u.run(), STOP_REQUEST)
        expect(errs, "x->stop efface", u.info(8), 0)
        return errs

    @trial
    def misc():
        errs = []
        u = Unit(lib, b"\x66\x0F\xC8\xF9\xD6\x88\xC4\xBB" + p32(Unit.DATA) + b"\xB0\x03\xD7\xCC")
        u.put(Unit.DATA, b"\x10\x20\x30\x40")
        u.set(0, 0x12345678)
        u.run()
        expect(errs, "BSWAP AX (66) donne 0", u.reg(0) & 0xFFFF0000, 0x12340000)
        expect(errs, "SALC apres STC puis XLAT", u.reg(0) & 0xFFFF, 0xFF40)
        return errs

    @trial
    def segments():
        errs = []
        D = Unit.DATA
        code = (b"\xC5\x05" + p32(D) + b"\xC4\x1D" + p32(D + 6) + b"\x0F\xB4\x0D" + p32(D + 12) + b"\x0F\xB5\x15" + p32(D + 18) +
                b"\x0F\xB2\x35" + p32(D + 24) + b"\xCC")
        u = Unit(lib, code)
        u.put(D, struct.pack("<IHIHIHIHIH", 0x11111111, 0x23, 0x22222222, 0x2B, 0x33333333, 0x53, 0x44444444, 0x63,
                             0x55555555, 0x10))
        u.set(10, 0xABC000)
        u.run()
        expect(errs, "LDS LES LFS LGS LSS : registres", tuple(u.reg(i) for i in (0, 3, 1, 2, 6)),
               (0x11111111, 0x22222222, 0x33333333, 0x44444444, 0x55555555))
        expect(errs, "selecteurs ES CS SS DS FS GS", tuple(u.reg(12 + i) for i in range(6)), (0x2B, 0x08, 0x10, 0x23, 0x53, 0x63))
        expect(errs, "base de FS inchangee", u.reg(10), 0xABC000)
        u = Unit(lib, b"\x66\xB8\x2B\x00\x8E\xD8\x8E\xE0\x06\x0F\xA9\x0E\x58\x8C\xD9\x66\x8C\xDA\x8C\x1D" + p32(D) + b"\xCC")
        u.set(2, 0xFFFFFFFF)
        u.run()
        expect(errs, "MOV DS, AX ; MOV FS, AX", (u.reg(15), u.reg(16)), (0x2B, 0x2B))
        expect(errs, "PUSH ES ; POP GS", u.reg(17), 0x10)
        expect(errs, "PUSH CS ; POP EAX", u.reg(0), 0x08)
        expect(errs, "MOV ECX, DS (zero au-dessus)", u.reg(1), 0x2B)
        expect(errs, "MOV DX, DS (66)", u.reg(2), 0xFFFF002B)
        expect(errs, "MOV [m], DS", u.get(D, 2), b"\x2B\x00")
        u = Unit(lib, b"\x8E\xCA\xCC")
        expect(errs, "MOV CS, DX", u.run(), STOP_FAULT)
        expect(errs, "MOV CS, DX (vecteur)", u.info(1), 6)
        return errs

    @trial
    def selectors():
        errs = []
        # The machine's descriptors: 0x08 code, 0x10 data, 0x20 FS (one page); every other selector: ZF 0.
        for sel, rights, limit, readable, writable in ((0x08, 0x00CF9B00, 0xFFFFFFFF, 1, 0),
                                                       (0x10, 0x00CF9300, 0xFFFFFFFF, 1, 1),
                                                       (0x20, 0x00409300, 0x00000FFF, 1, 1),
                                                       (0x0B, None, None, 0, 0), (0x13, None, None, 0, 0),
                                                       (0x18, None, None, 0, 0), (0x00, None, None, 0, 0),
                                                       (0x23, None, None, 0, 0), (0x0C, None, None, 0, 0)):
            # LAR EAX, CX ; PUSHF ; POP EDX ; LSL EBX, CX ; PUSHF ; POP ESI ; 66 LAR DI, CX (EDI kept above)
            u = Unit(lib, b"\x0F\x02\xC1\x9C\x5A\x0F\x03\xD9\x9C\x5E\x66\x0F\x02\xF9\xCC")
            for i, v in ((0, 0x11111111), (1, 0x5A5A0000 | sel), (3, 0x33333333), (7, 0x77777777)):
                u.set(i, v)
            u.run()
            ok = rights is not None
            expect(errs, "LAR %02X : ZF" % sel, (u.reg(2) >> 6) & 1, 1 if ok else 0)
            expect(errs, "LAR %02X" % sel, u.reg(0), rights if ok else 0x11111111)
            expect(errs, "LSL %02X : ZF" % sel, (u.reg(6) >> 6) & 1, 1 if ok else 0)
            expect(errs, "LSL %02X" % sel, u.reg(3), limit if ok else 0x33333333)
            expect(errs, "LAR DI, CX %02X (66)" % sel, u.reg(7), (0x77770000 | (rights & 0xFF00)) if ok else 0x77777777)
            # VERR CX ; PUSHF ; POP EDX ; VERW [mem] ; PUSHF ; POP ESI
            u = Unit(lib, b"\x0F\x00\xE1\x9C\x5A\x0F\x00\x2D" + p32(Unit.DATA) + b"\x9C\x5E\xCC")
            u.put(Unit.DATA, struct.pack("<H", sel))
            u.set(1, sel)
            u.run()
            expect(errs, "VERR %02X" % sel, (u.reg(2) >> 6) & 1, readable)
            expect(errs, "VERW %02X" % sel, (u.reg(6) >> 6) & 1, writable)
        # ARPL: the example of the review (AX 0x0010, CX 0x0003: AX 0x0013, ZF 1), then one already high enough.
        u = Unit(lib, b"\x63\xC8\x9C\x5A\x63\x1D" + p32(Unit.DATA) + b"\x9C\x5E\xCC")
        u.put(Unit.DATA, struct.pack("<H", 0x002B))
        u.set(0, 0xABCD0010)
        u.set(1, 0x00000003)
        u.set(3, 0x00000001)
        u.run()
        expect(errs, "ARPL AX, CX", u.reg(0), 0xABCD0013)
        expect(errs, "ARPL AX, CX : ZF", (u.reg(2) >> 6) & 1, 1)
        expect(errs, "ARPL [m], BX (rien a changer)", u.get(Unit.DATA, 2), b"\x2B\x00")
        expect(errs, "ARPL [m], BX : ZF", (u.reg(6) >> 6) & 1, 0)
        return errs

    @trial
    def far_and_iret():
        errs = []
        C = Unit.CODE
        code = bytearray(b"\x90" * 0x60)
        code[0:7] = b"\xEA" + p32(C + 0x20) + p16(0x1B)
        code[0x20:0x27] = b"\x9A" + p32(C + 0x40) + p16(0x08)
        code[0x27:0x28] = b"\xCC"
        code[0x40:0x41] = b"\xCB"
        u = Unit(lib, bytes(code))
        sp = u.reg(4)
        u.run()
        expect(errs, "JMP FAR, CALL FAR, RETF : EIP", u.reg(8), C + 0x28)
        expect(errs, "CS", u.reg(13), 0x1B)
        expect(errs, "ESP", u.reg(4), sp)
        expect(errs, "la pile du CALL FAR", u.get(sp - 8, 8), struct.pack("<II", C + 0x27, 0x1B))
        frame = struct.pack("<III", C + 0x30, 0x08, 0x00207AD7 | 0x10000 | 0x20000)
        u = Unit(lib, b"\xCF" + b"\x90" * 0x2F + b"\xCC")
        u.put(u.reg(4), frame)
        u.run()
        expect(errs, "IRET : EIP", u.reg(8), C + 0x31)
        expect(errs, "IRET : EFLAGS (RF et VM restent 0)", u.reg(9), 0x00207AD7)
        u = Unit(lib, b"\x66\xE9\x00\x10")
        expect(errs, "JMP rel16 (66)", u.run(), STOP_FAULT)
        expect(errs, "JMP rel16 : EIP coupe a 16 bits", u.info(4), (C + 4 + 0x1000) & 0xFFFF)
        expect(errs, "JMP rel16 : lecture d'instruction", u.info(2), 0x10)
        return errs

    @trial
    def control_registers():
        errs = []
        D = Unit.DATA
        code = (b"\x0F\x23\xF8\x0F\x21\xFB\x0F\x06\x0F\x08\x0F\x09\x0F\x01\x38" +
                b"\x0F\x01\x15" + p32(D) + b"\x0F\x01\x1D" + p32(D) + b"\x0F\x00\xD0\x0F\x00\xD8\x0F\x01\xF0" +
                b"\x0F\x00\xC1\x0F\x00\xCA\x0F\x33\xFA\x9C\x5D\xFB\x68\x00\x70\x03\x00\x9D\x9C\x5E\xCC")
        u = Unit(lib, code)
        u.set(0, 0x400)
        u.set(1, 0x12345678)
        u.set(2, 0x9ABCDEF0)
        u.run()
        expect(errs, "MOV DR7 puis lu", u.reg(3), 0x400)
        expect(errs, "compte des ecritures de controle", u.info(17 + 3), 5)
        expect(errs, "compte LGDT LIDT LLDT LTR LMSW", u.info(17 + 2), 5)
        expect(errs, "SLDT STR", (u.reg(1), u.reg(2) & 0xFFFF), (0, 0))
        expect(errs, "RDPMC", (u.reg(0), u.reg(2)), (0, 0))
        expect(errs, "CLI", u.reg(5) & IF, 0)
        expect(errs, "POPF a CPL 0 : IOPL NT, IF ecrit (RF VM restent 0)", u.reg(6), 0x00007002)
        return errs

    @trial
    def unmasked():
        errs = []
        D = Unit.DATA
        code = (b"\xD9\x2D" + p32(D) + b"\xD9\xE8\xD9\xEE\xDE\xF9" +                   # FLDCW 0x0340, 1 / 0
                b"\x0F\xAE\x15" + p32(D + 4) + b"\x0F\x57\xC0\x0F\x5E\xC8" + b"\xCC")  # LDMXCSR 0, DIVPS by 0
        u = Unit(lib, code)
        u.put(D, struct.pack("<HHI", 0x0340, 0, 0x0000))
        expect(errs, "arret (aucun #MF ni #XM)", u.run(), STOP_INT3)
        expect(errs, "exception x87 demasquee comptee", u.info(17 + 0), 1)
        expect(errs, "exceptions SSE demasquees comptees", u.info(17 + 1) >= 1, True)
        return errs

    @trial
    def call_outs():
        errs = []
        lib.m_device_seen.restype = ctypes.c_uint32
        # CMP sets the flags, a device read then sees them whole, EIP on its instruction, the time so far
        u = Unit(lib, b"\x90\x39\xD8\x8B\x0D\x00\x00\x00\xFD\xCC")
        lib.m_map(0xFD000000, 1, 2)
        u.set(0, 5)
        u.set(3, 7)
        u.set(9, 0x202)
        u.run()
        expect(errs, "EIP vu par le peripherique", lib.m_device_seen(0), Unit.CODE + 3)
        expect(errs, "EFLAGS vus (CMP 5, 7)", lib.m_device_seen(1) & 0x8D5, CF | AF | SF)
        expect(errs, "temps vu", lib.m_device_seen(2), 2)
        # a device write sets x->stop: the run ends after that instruction
        u = Unit(lib, b"\xA3\x00\x00\x00\xFD\x40\x40\xCC")
        lib.m_map(0xFD000000, 1, 2)
        lib.m_device_stop(STOP_REQUEST)
        expect(errs, "x->stop pendant un appel", u.run(), STOP_REQUEST)
        expect(errs, "EIP apres l'instruction", u.reg(8), Unit.CODE + 5)
        expect(errs, "instructions", u.info(5), 1)
        expect(errs, "x->stop efface", u.info(8), 0)
        # the kernel changes the page table under the running code: its new bytes are run
        u = Unit(lib, b"\xE8" + p32(0xFB) + b"\xB8\x01\x00\x00\x00\xCC")
        u.put(Unit.CODE + 0x100, b"\xFE\x38\xFE\x0F")
        lib.m_map(0x00450000, 1, 0)
        page = bytearray(b"\x90" * 0x1000)
        page[5:11] = b"\xB8\x02\x00\x00\x00\xCC"
        page[0x100:0x104] = b"\xFE\x38\x00\x00"
        u.put(0x00450000, bytes(page))
        lib.m_kernel_alias(0x00450000)
        u.run()
        expect(errs, "code change par le noyau", u.reg(0), 2)
        return errs

    @trial
    def transcendantes():
        """FSIN FCOS FPTAN FPATAN F2XM1 FYL2X FYL2XP1 against mpmath (200 bits): under 1e-15 relative error, at any
        argument below 2^63 for the trigonometric ones."""
        errs = []
        try:
            import mpmath
        except ImportError:
            return errs                                             # (mpmath missing: nothing to compare with)
        mpmath.mp.prec = 200
        rng = random.Random(11)

        def st_after(code, st, slot):
            u = Unit(lib, code + b"\xCC")
            lib.m_set_fx(fx_image(st))
            u.run()
            out = ctypes.create_string_buffer(512)
            lib.m_fx(out)
            return from80(out.raw[32 + 16 * slot:42 + 16 * slot])

        def relative(got, want):
            return abs((mpmath.mpf(got) - want) / want)

        worst = {}
        for lo, hi in ((0, 4), (4, 2 ** 20), (2 ** 20, 2 ** 40), (2 ** 40, 2 ** 62)):
            for name, code, f, slot in (("FSIN", b"\xD9\xFE", mpmath.sin, 0), ("FCOS", b"\xD9\xFF", mpmath.cos, 0),
                                        ("FPTAN", b"\xD9\xF2", mpmath.tan, 1)):
                for _ in range(60):
                    x = rng.uniform(lo, hi) * rng.choice((1, -1))
                    want = f(mpmath.mpf(x))
                    if abs(want) < 1e-3:
                        continue
                    e = relative(st_after(code, [x], slot), want)
                    worst[name] = max(worst.get(name, 0), e)
        for _ in range(150):
            y, x = rng.uniform(-100, 100), rng.uniform(-100, 100)
            worst["FPATAN"] = max(worst.get("FPATAN", 0), relative(st_after(b"\xD9\xF3", [x, y], 0), mpmath.atan2(y, x)))
            x = rng.uniform(-1, 1)
            w = mpmath.power(2, mpmath.mpf(x)) - 1
            if w:
                worst["F2XM1"] = max(worst.get("F2XM1", 0), relative(st_after(b"\xD9\xF0", [x], 0), w))
            x, y = rng.uniform(1e-3, 1e3), rng.uniform(-10, 10)
            w = mpmath.mpf(y) * mpmath.log(mpmath.mpf(x), 2)
            if abs(w) > 1e-6:
                worst["FYL2X"] = max(worst.get("FYL2X", 0), relative(st_after(b"\xD9\xF1", [x, y], 0), w))
            x = rng.uniform(-0.29, 0.29)
            w = mpmath.mpf(y) * mpmath.log(1 + mpmath.mpf(x), 2)
            if w:
                worst["FYL2XP1"] = max(worst.get("FYL2XP1", 0), relative(st_after(b"\xD9\xF9", [x, y], 0), w))
        for name, e in sorted(worst.items()):
            if e > 1e-15:
                errs.append("%s : erreur relative %.2e" % (name, e))
        print("UNITAIRE transcendantes : erreurs relatives maximales %s" %
              ", ".join("%s %.1e" % (k, float(v)) for k, v in sorted(worst.items())))
        return errs

    out = []
    for f in trials:
        try:
            errs = f()
        except Exception as e:                                      # a trial that cannot run is wrong
            errs = ["exception : %r" % e]
        out.append((f.__name__, errs))
    return out


# ================================================================ the speed
SPEED_C = r"""
static unsigned crc_entry(unsigned c) {
    for (int k = 0; k < 8; k++) c = (c & 1u) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
    return c;
}
static __attribute__((noinline)) unsigned crc32(const unsigned char *p, unsigned n, const unsigned *table) {
    unsigned c = 0xFFFFFFFFu;
    for (unsigned i = 0; i < n; i++) c = table[(c ^ p[i]) & 0xFFu] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}
static __attribute__((noinline)) void sort(int *a, unsigned n) {
    for (unsigned i = 1; i < n; i++) {
        int v = a[i];
        unsigned j = i;
        while (j > 0 && a[j - 1] > v) { a[j] = a[j - 1]; j--; }
        a[j] = v;
    }
}
unsigned work(unsigned char *buf, unsigned *table, int *arr, unsigned rounds) {
    unsigned acc = 0;
    for (unsigned i = 0; i < 256u; i++) table[i] = crc_entry(i);
    for (unsigned r = 0; r < rounds; r++) {
        for (unsigned i = 0; i < 4096u; i++) buf[i] = (unsigned char)(i * 7u + r);
        acc += crc32(buf, 4096u, table);
        for (unsigned i = 0; i < 256u; i++) arr[i] = (int)((i * 2654435761u + r * 40503u) >> 8);
        sort(arr, 256u);
        acc += (unsigned)arr[17] ^ (unsigned)arr[200];
    }
    return acc;
}
"""


def speed_expected(rounds):
    table = []
    for i in range(256):
        c = i
        for _ in range(8):
            c = 0xEDB88320 ^ (c >> 1) if c & 1 else c >> 1
        table.append(c)
    acc = 0
    for r in range(rounds):
        buf = bytes((i * 7 + r) & 0xFF for i in range(4096))
        c = 0xFFFFFFFF
        for b in buf:
            c = table[(c ^ b) & 0xFF] ^ (c >> 8)
        acc = (acc + (c ^ 0xFFFFFFFF)) & M32
        arr = sorted(((((i * 2654435761) & M32) + ((r * 40503) & M32)) & M32) >> 8 for i in range(256))
        arr = [v - (1 << 32) if v >> 31 else v for v in arr]
        arr.sort()
        acc = (acc + ((arr[17] & M32) ^ (arr[200] & M32))) & M32
    return acc


def speed(lib):
    MINE.mkdir(parents=True, exist_ok=True)
    src, obj = MINE / "vitesse.c", MINE / "vitesse.o"
    src.write_text(SPEED_C, encoding="utf-8")
    run([ZIG, "cc", "-target", "x86-freestanding-none", "-mcpu=pentium3", "-O2", "-ffreestanding", "-fno-pic",
         "-fno-stack-protector", "-fno-jump-tables", "-fno-builtin", "-c", str(src), "-o", str(obj)])
    d = obj.read_bytes()
    shoff, = struct.unpack_from("<I", d, 0x20)
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", d, 0x2E)
    secs = [struct.unpack_from("<IIIIIIIIII", d, shoff + i * shentsize) for i in range(shnum)]
    names = secs[shstrndx]
    def sname(s):
        return d[names[4] + s[0]:d.index(b"\0", names[4] + s[0])].decode()
    text = next(s for s in secs if sname(s) == ".text")
    if any(sname(s).startswith(".rel") and ".text" in sname(s) for s in secs):
        sys.exit("ECHEC : le code de la mesure a des relocations")
    code = d[text[4]:text[4] + text[5]]
    entry = None
    for s in secs:
        if s[1] == 2:
            strtab = secs[s[6]]
            for k in range(s[5] // s[9]):
                nm, val = struct.unpack_from("<II", d, s[4] + k * s[9])
                if d[strtab[4] + nm:d.index(b"\0", strtab[4] + nm)] == b"work":
                    entry = val
    rounds = 1500
    lib.m_start()
    code_at, buf, table, arr, stack = 0x00400000, 0x00600000, 0x00610000, 0x00620000, 0x00800000
    lib.m_map(code_at, (len(code) + 0x2FFF) // 0x1000, 0)
    for va in (buf, table, arr):
        lib.m_map(va, 4, 0)
    lib.m_map(stack - 0x10000, 16, 0)
    lib.m_put(code_at, code, len(code))
    lib.m_put(code_at + 0x1FF0, b"\xCC", 1)
    sp = stack - 0x100
    lib.m_put(sp, struct.pack("<IIIII", code_at + 0x1FF0, buf, table, arr, rounds), 20)
    lib.m_thread(code_at + entry, sp, 0)
    total, t0 = 0, time.perf_counter()
    while True:
        stop = lib.m_run(50000000)
        total += lib.m_info(5)
        if stop != STOP_DONE:
            break
    dt = time.perf_counter() - t0
    acc = lib.m_reg(0)
    want = speed_expected(rounds)
    mips = total / dt / 1e6
    print("VITESSE : %d instructions en %.2f s : %.0f millions d'instructions par seconde sur ce PC" % (total, dt, mips))
    print("VITESSE : sur la console, estimation (le PC divise par 17) : %.1f millions par seconde" % (mips / 17))
    print("VITESSE : resultat du programme %08X, attendu %08X : %s" % (acc, want, "bon" if acc == want and stop == STOP_INT3 else "FAUX"))
    return acc == want and stop == STOP_INT3 and total >= 200000000


# ================================================================ main
# What the differential trial does not compare, and why (printed with the results).
NOT_COMPARED = [
    "ADD... XOR, AND, OR, TEST : AF apres AND, OR, XOR et TEST (indefini)",
    "MUL, IMUL (toutes les formes) : SF, ZF, AF, PF (indefinis)",
    "DIV, IDIV : CF, OF, SF, ZF, AF, PF (tous indefinis)",
    "SHL, SHR, SAL, SAR : AF ; OF quand le compte (sur 5 bits) depasse 1 ; CF quand il atteint la taille (8, 16 bits)",
    "ROL, ROR, RCL, RCR : OF quand le compte depasse 1 ; ROL et ROR en 8 et 16 bits, CF et OF quand le compte est un"
    " multiple de la taille (les processeurs different)",
    "SHLD, SHRD : AF ; OF quand le compte depasse 1 ; en 16 bits avec un compte de 17 a 31 : le resultat et les"
    " drapeaux (en memoire, le cas n'est pas envoye au PC)",
    "BT, BTS, BTR, BTC : OF, SF, AF, PF ; BSF, BSR : CF, OF, SF, AF, PF",
    "DAA, DAS : OF ; AAA, AAS : OF, SF, ZF, PF ; AAM, AAD : OF, AF, CF",
    "x87 : les drapeaux d'exception de FSW (DE ZE OE UE ES B ; IE et SF seulement pour les images gardees telles"
    " quelles ; PE partout sauf apres les transcendantes et la ou le PC arrondit au rangement un nombre de 64 bits que"
    " l'emulateur a arrondi au chargement : FLD m80, FILD m64 au-dela de 2^53, les constantes), C0 a C3 la ou ils sont"
    " indefinis (C1 apres FFREE, FNOP, FLDCW, FNSTCW, FNSTSW, FNCLEX ; C1 des transcendantes), FIP, FDP et FOP"
    " (adresses et code de la derniere instruction), les etiquettes des images FNSTENV/FNSAVE",
    "x87 : l'arithmetique comparee en precision 53 et 24 bits (64 bits : approchee, registres en double) ; les"
    " transcendantes (FSIN, FCOS, FPTAN, FPATAN, F2XM1, FYL2X, FYL2XP1) a 2^-50 pres",
    "SSE : les drapeaux DE, OE, UE, PE de MXCSR ; RCPPS, RCPSS, RSQRTPS, RSQRTSS a 3 x 2^-12 pres (approximations du"
    " materiel) ; l'arithmetique comparee en arrondi au plus pres (les autres arrondis : conversions seulement)",
    "CPUID et RDTSC : jamais compares au PC (un Pentium III a 733 MHz ici) : essais unitaires",
]


def finish(faults):
    """The last lines: REUSSI, or what is wrong."""
    print()
    if faults:
        print("CE QUI EST FAUX (%d) :" % len(faults))
        for f in faults:
            print("  - " + f)
    else:
        print("R\u00c9USSI")
    sys.exit(1 if faults else 0)


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except (AttributeError, ValueError):
        pass
    args = sys.argv[1:]
    seed, scale, wanted = 1234, 1.0, []
    for a in args:
        if a.startswith("graine="):
            seed = int(a[7:])
        elif a.startswith("nombre="):
            scale = float(a[7:])
        elif a != "vitesse":
            wanted.append(a.lower())
    lib = build()
    if "vitesse" in args:
        finish([] if speed(lib) else ["la mesure de vitesse"])
    faults = []
    total = cases_total = same_total = 0
    for name, errs in unit_trials(lib):
        if errs:
            faults.append("unitaire %s : %s" % (name, " ; ".join(errs[:2])))
            print("UNITAIRE %-18s : FAUX : %s" % (name, " ; ".join(errs[:4])))
        else:
            print("UNITAIRE %-18s : bon" % name)
    machine = None
    if (HERE / "banc.py").is_file() and all((SRC / f).is_file() for f in ("mem.c", "kernel.c", "kthread.c", "xbe.c",
                                                                          "xiso.c")):
        sys.path.insert(0, str(HERE))
        import banc
        machine = banc.core("x86_machine")
        machine.m_start()
    else:
        print("LES AUTRES PARTIES DE LA MACHINE MANQUENT : les cas ne sont pas refaits par toute la machine")
    exe = x86ref_exe()
    if exe is None:
        print("L'AIDE NATIVE essais/x86ref.c MANQUE : seule la partie unitaire a tourne")
        faults.append("l'aide native manque")
    else:
        print("NON COMPARE (indefini selon le manuel d'Intel, ou limite connue de l'emulateur) :")
        for line in NOT_COMPARED:
            print("  - " + line)
        rng = random.Random(seed)
        for name, f, count in FAMILIES:
            if wanted and not any(w in name.lower() for w in wanted):
                continue
            cases = f(rng, max(1, int(count * scale)))
            t0 = time.perf_counter()
            compared, single, same, wrong = run_family(lib, exe, name, cases, machine)
            total += compared
            cases_total += len(cases)
            same_total += same
            whole = (", %d identiques dans toute la machine" % same) if machine is not None else ""
            if wrong:
                faults.append("%s : %d cas faux sur %d" % (name, len(wrong), len(cases)))
                print("%s : %d cas : FAUX : %d differents" % (name, len(cases), len(wrong)))
                for c, d in wrong[:3]:
                    print("    %s : %s" % (describe(c), " ; ".join(d[:4])))
            else:
                print("%s : %d cas (%d compares au PC, %d une instruction a la fois%s), bons (%.1f s)" %
                      (name, len(cases), compared, single, whole, time.perf_counter() - t0))
        print("CAS COMPARES AU PROCESSEUR DU PC : %d" % total)
        if machine is not None:
            print("CAS REFAITS PAR TOUTE LA MACHINE (src/*.c, memoire de mem.c) : %d sur %d identiques a l'octet pres"
                  % (same_total, cases_total))
    finish(faults)


if __name__ == "__main__":
    main()

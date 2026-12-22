"""GC.XOA (GPL-2.0) : les essais du processeur, le Gekko de src/gekko.c, sur le PC.

Chaque instruction est essayée seule (posée en mémoire basse, les registres mis par les portes du banc, lancée,
les registres relus) ou dans un petit programme (exceptions, traduction des adresses, temps), assemblé par
essais/ppc.py. Les valeurs attendues sont calculées ici en Python d'après la documentation (le manuel des
processeurs PowerPC 32 bits, celui du 750CL pour les paires et les chargements quantifiés), jamais d'après gekko.c.

Un programme C (essais/gekko/c_essai.c : CRC, tri, divisions, produits de 64 bits, doubles et simples) est aussi
compilé pour le Gekko par Zig (ppc.cc) et lancé ; ses seize résultats sont recalculés ici.

Le banc : essais/banc.py (toute la machine) quand il est là et se construit ; sinon le banc privé du processeur
(essais/gekko : gekko.c seul et un bus de remplacement). Deux essais n'existent qu'avec le banc privé, qui garde un
journal du bus : l'ordre et la taille exacte des rangements vers le tuyau d'écriture, et gc_soon (un appareil lu en
chemin qui rapproche la fin de la course) ; avec banc.py, seul le bit WPAR du tuyau est essayé.

Le dernier mot : RÉUSSI, ou ÉCHEC et les essais faux.

Usage : python essais/essai_gekko.py [seul] [vitesse] [vite] [detail]
  seul     le banc privé, même quand banc.py est là
  vitesse  mesure aussi la vitesse (deux boucles de plus de 100 millions d'instructions)
  vite     moins de cas, pour aller vite pendant le travail
  detail   jusqu'à 12 fautes par essai au lieu de la première"""
import ctypes
import math
import random
import struct
import sys
import time
import zlib
from decimal import Decimal, getcontext
from fractions import Fraction
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import ppc  # noqa: E402

M = 0xFFFFFFFF
M64 = (1 << 64) - 1
SIGN = 1 << 63
EXP = 0x7FF << 52
QUIET = 1 << 51
DNAN = 0x7FF8000000000000
ONE = 0x3FF0000000000000
FROM_FPSCR = 0xFFF8000000000000
INF, NINF = EXP, SIGN | EXP
QNAN, SNAN, NQNAN, NSNAN = 0x7FF8000000000123, 0x7FF0000000000456, 0xFFF8000000000789, 0xFFF0000000000001

MSR_EE, MSR_PR, MSR_FP, MSR_IP, MSR_IR, MSR_DR, MSR_RI = 0x8000, 0x4000, 0x2000, 0x40, 0x20, 0x10, 0x2
IPL_MSR = 0x2032
CODE = 0x3000           # physique : l'instruction essayée, en mode réel
DATA = 0x10000          # physique : ses données
HC_END = 0x04000000

FX, FEX, VX, OX, UX, ZX, XX = 0x80000000, 0x40000000, 0x20000000, 0x10000000, 0x08000000, 0x04000000, 0x02000000
VXSNAN, VXISI, VXIDI, VXZDZ, VXIMZ, VXVC = 0x01000000, 0x00800000, 0x00400000, 0x00200000, 0x00100000, 0x00080000
VXSOFT, VXSQRT, VXCVI = 0x400, 0x200, 0x100
VX_ALL = VXSNAN | VXISI | VXIDI | VXZDZ | VXIMZ | VXVC | VXSOFT | VXSQRT | VXCVI
EXC_ALL = OX | UX | ZX | XX | VX_ALL
STICKY = FX | OX | UX | ZX | XX | VX_ALL

SPR_DSISR, SPR_DAR, SPR_DEC, SPR_SDR1, SPR_SRR0, SPR_SRR1 = 18, 19, 22, 25, 26, 27
SPR_IBAT0U, SPR_DBAT0U, SPR_GQR0, SPR_HID2, SPR_WPAR, SPR_DMAU, SPR_DMAL = 528, 536, 912, 920, 921, 922, 923

QUICK = "vite" in sys.argv[1:]
rng = random.Random(20261219)
RESULTS = {"bon": 0, "faux": 0}
FAILED = []                             # the names of the trials found wrong


# ---------------------------------------------------------------- le banc
def choose_bench():
    """Le vrai banc (banc.py) s'il est là et se construit, sinon le banc privé."""
    if "seul" not in sys.argv[1:] and (HERE / "banc.py").exists():
        try:
            import banc
            lib = banc.core()
            return banc, lib, "banc.py (la machine entière)"
        except (SystemExit, Exception) as e:     # les autres parties pas encore finies
            why = (str(e).strip().splitlines() or ["?"])[0][:90]
            print("banc.py ne se construit pas encore (%s) : banc privé" % why)
    sys.path.insert(0, str(HERE / "gekko"))
    import banc_seul
    return banc_seul, banc_seul.core(), "banc privé (essais/gekko : gekko.c et un bus de remplacement)"


def report(name, cases, bad):
    if bad:
        more = " (et %d autres)" % (len(bad) - 1) if len(bad) > 1 else ""
        print("%-44s FAUX : %s%s" % (name, bad[0], more))
        if "detail" in sys.argv[1:]:
            for line in bad[1:12]:
                print("    aussi : " + line)
        RESULTS["faux"] += 1
        FAILED.append(name)
    else:
        print("%-44s bon (%d cas)" % (name, cases))
        RESULTS["bon"] += 1


# ---------------------------------------------------------------- les nombres
def s32(x):
    x &= M
    return x - (1 << 32) if x & 0x80000000 else x


def f2b(x):
    return struct.unpack(">Q", struct.pack(">d", x))[0]


def b2f(u):
    return struct.unpack(">d", struct.pack(">Q", u & M64))[0]


def is_nan(u):
    return (u & ~SIGN & M64) > EXP


def is_snan(u):
    return is_nan(u) and not u & QUIET


def is_inf(u):
    return (u & ~SIGN & M64) == EXP


def is_zero(u):
    return not u & ~SIGN & M64


def sign_of(u):
    return 1 if u & SIGN else 0


def single_bits(x):
    """Un nombre (float Python) arrondi au plus près en simple précision, rendu en bits de double."""
    try:
        y = struct.unpack(">f", struct.pack(">f", x))[0]
    except OverflowError:
        y = math.copysign(math.inf, x)
    return f2b(y)


def round_single(u):
    """L'arrondi en simple d'un double (ses bits) ; un NaN garde son signe et le haut de sa fraction."""
    if is_nan(u):
        return u & 0xFFFFFFFFE0000000
    return single_bits(b2f(u))


def s2d(w):
    """lfs : une simple (ses bits) en double, exact ; un NaN garde sa fraction (le signalant reste signalant)."""
    if (w >> 23) & 0xFF == 0xFF:
        return ((w >> 31) << 63) | EXP | ((w & 0x7FFFFF) << 29)
    return f2b(struct.unpack(">f", struct.pack(">I", w))[0])


def d2s(d):
    """stfs : les bits que l'architecture range (sans arrondi) ; exposants 874 à 896 : une simple dénormale."""
    e = (d >> 52) & 0x7FF
    if e > 896 or e < 874 or is_zero(d):
        return ((d >> 32) & 0xC0000000) | ((d >> 29) & 0x3FFFFFFF)
    mantissa = (d & ((1 << 52) - 1)) | (1 << 52)
    return ((d >> 32) & 0x80000000) | ((mantissa >> 29) >> (897 - e))


def fpscr_after(old, flags):
    """FPSCR après une opération qui lève `flags` : collants, FX si l'un passe de 0 à 1, VX leur OU, FEX 0."""
    new = old | flags
    if flags & ~old & EXC_ALL:
        new |= FX
    new &= ~(VX | FEX)
    if new & VX_ALL:
        new |= VX
    return new


def nan_rule(ops):
    """Le premier NaN des opérandes (dans l'ordre frA, frB, frC), rendu tranquille ; VXSNAN si l'un signale."""
    flags = VXSNAN if any(is_snan(o) for o in ops) else 0
    for o in ops:
        if is_nan(o):
            return o | QUIET, flags
    return None, 0


def m_add(a, b, sub=False):
    r, fl = nan_rule([a, b])
    if r is not None:
        return r, fl
    bb = b ^ SIGN if sub else b
    if is_inf(a) and is_inf(bb) and sign_of(a) != sign_of(bb):
        return DNAN, VXISI
    return f2b(b2f(a) + b2f(bb)), 0


def m_mul(a, c):
    r, fl = nan_rule([a, c])
    if r is not None:
        return r, fl
    if (is_zero(a) and is_inf(c)) or (is_inf(a) and is_zero(c)):
        return DNAN, VXIMZ
    return f2b(b2f(a) * b2f(c)), 0


def m_div(a, b):
    r, fl = nan_rule([a, b])
    if r is not None:
        return r, fl
    if is_zero(b):
        if is_zero(a):
            return DNAN, VXZDZ
        return ((a ^ b) & SIGN) | EXP, (0 if is_inf(a) else ZX)
    if is_inf(a) and is_inf(b):
        return DNAN, VXIDI
    return f2b(b2f(a) / b2f(b)), 0


def single_of(exact):
    """Une valeur exacte non nulle (Fraction) arrondie une seule fois en simple, au plus près (au pair à égalité),
    dénormales et dépassement compris (au-delà : l'infini ; en dessous de la moitié de la plus petite : zéro de son
    signe) ; rendue en bits de double."""
    sign = SIGN if exact < 0 else 0
    m = -exact if exact < 0 else exact
    e = m.numerator.bit_length() - m.denominator.bit_length()      # 2^e <= m < 2^(e+1), à un près
    if Fraction(2) ** e > m:
        e -= 1
    weight = Fraction(2) ** (max(e, -126) - 23)                     # le poids du dernier bit d'une simple là
    value = round(m / weight) * weight                              # Fraction : la moitié va au pair
    if value >= 2 ** 128:
        return sign | EXP
    return sign | f2b(float(value))


def m_fma(a, c, b, minus_b=False, negate=False, single=False):
    """a x c + b (ou - b) arrondi une seule fois (en double, ou en simple avec `single`, comme le manuel du 750CL
    décrit fmadds et ps_madd), calculé exactement (Fraction) ; puis l'opposé pour fnmadd."""
    r, fl = nan_rule([a, b, c])
    if r is not None:
        return (round_single(r) if single else r), fl
    bb = b ^ SIGN if minus_b else b
    if (is_zero(a) and is_inf(c)) or (is_inf(a) and is_zero(c)):
        return DNAN, VXIMZ
    psign = sign_of(a) ^ sign_of(c)
    if is_inf(a) or is_inf(c):
        if is_inf(bb) and sign_of(bb) != psign:
            return DNAN, VXISI
        res = (psign << 63) | EXP
    elif is_inf(bb):
        res = bb
    else:
        exact = Fraction(b2f(a)) * Fraction(b2f(c)) + Fraction(b2f(bb))
        if exact == 0:
            product_zero = is_zero(a) or is_zero(c)
            res = SIGN if (product_zero and is_zero(bb) and psign and sign_of(bb)) else 0
        elif single:
            res = single_of(exact)
        else:
            try:
                res = f2b(float(exact))
            except OverflowError:
                res = (SIGN if exact < 0 else 0) | EXP
    if negate:
        res ^= SIGN
    return res, 0


def m_res(b):
    r, fl = nan_rule([b])
    if r is not None:
        return r, fl
    if is_zero(b):
        return (b & SIGN) | EXP, ZX
    if is_inf(b):
        return b & SIGN, 0
    return f2b(1.0 / b2f(b)), 0


def m_ctiw(u, mode):
    """fctiw : entier signé de 32 bits, arrondi selon RN (0 au plus près pair, 1 vers 0, 2 vers +inf, 3 vers -inf)."""
    if is_nan(u):
        return 0x80000000, VXCVI | (VXSNAN if is_snan(u) else 0)
    if is_inf(u):
        return (0x80000000 if sign_of(u) else 0x7FFFFFFF), VXCVI
    x = Fraction(b2f(u))
    n = [round(x), int(x), math.ceil(x), math.floor(x)][mode]
    if n > 0x7FFFFFFF:
        return 0x7FFFFFFF, VXCVI
    if n < -0x80000000:
        return 0x80000000, VXCVI
    return n & M, 0


def m_compare(a, b, ordered):
    if is_nan(a) or is_nan(b):
        flags = (VXVC if ordered else 0) | (VXSNAN if is_snan(a) or is_snan(b) else 0)
        return 1, flags
    x, y = b2f(a), b2f(b)
    return (8 if x < y else 4 if x > y else 2), 0


def cr0(v, xer):
    return (8 if s32(v) < 0 else 4 if v else 2) | (xer >> 31)


def set_field(cr, n, v):
    shift = (7 - n) * 4
    return (cr & ~(0xF << shift) & M) | (v << shift)


# ---------------------------------------------------------------- le processeur pas à pas
class Cpu:
    """Le processeur par les portes du banc : une instruction (ou quelques-unes) à CODE, en mode réel, puis
    hostcall 0. `clean` : la course s'est arrêtée sur ce hostcall sans exception."""

    def __init__(self, lib):
        self.lib = lib
        self.words = {}
        self.clean = False

    def encode(self, text, address=CODE):
        key = (text, address)
        if key not in self.words:
            self.words[key] = ppc.encode(text, address)
        return self.words[key]

    def step(self, texts, gpr=None, fpr=None, cr=0, xer=0, fpscr=0, msr=MSR_FP, ctr=0, lr=0, extra=4):
        lib = self.lib
        if isinstance(texts, (str, int)):
            texts = [texts]
        words = [t if isinstance(t, int) else self.encode(t, CODE + 4 * i) for i, t in enumerate(texts)] + [HC_END]
        code = b"".join(struct.pack(">I", w) for w in words)
        lib.m_load(CODE, code, len(code))
        for i, v in (gpr or {}).items():
            lib.m_set_gpr(i, v & M)
        for i, (v0, v1) in (fpr or {}).items():
            lib.m_set_fpr(i, 0, v0)
            lib.m_set_fpr(i, 1, v1)
        lib.m_set_cpu(2, cr & M)
        lib.m_set_cpu(3, xer & M)
        lib.m_set_cpu(6, fpscr & M)
        lib.m_set_cpu(4, lr & M)
        lib.m_set_cpu(5, ctr & M)
        before = lib.m_cpu(14)
        lib.m_go(CODE, msr)
        stopped = run_until(lib, len(words) + extra)
        self.clean = (stopped == 1 and lib.m_cpu(8) == 0 and lib.m_cpu(14) == before
                      and lib.m_cpu(0) == CODE + 4 * len(words))
        return self.clean

    def mem(self, address, data):
        self.lib.m_load(address, bytes(data), len(data))

    def read(self, address, n):
        out = ctypes.create_string_buffer(n)
        self.lib.m_save(address, out, n)
        return out.raw

    def gpr(self, i):
        return self.lib.m_gpr(i)

    def fpr(self, i):
        return self.lib.m_fpr(i, 0), self.lib.m_fpr(i, 1)


VALS = [0, 1, 2, 0x7FFFFFFF, 0x80000000, 0x80000001, 0xFFFFFFFF, 0xFFFFFFFE, 0x12345678, 0xDEADBEEF, 0x0000FFFF,
        0x00010000, 0xFFFF8000, 0x7FFF0001]
if QUICK:
    VALS = VALS[:8]


# ---------------------------------------------------------------- les entiers
XO_NAMES = ["add", "addc", "adde", "addme", "addze", "subf", "subfc", "subfe", "subfme", "subfze", "neg", "mullw",
            "mulhw", "mulhwu", "divw", "divwu"]
UNARY = {"addme", "addze", "subfme", "subfze", "neg"}
CARRYING = {"addc", "adde", "addme", "addze", "subfc", "subfe", "subfme", "subfze"}


def xo_model(name, a, b, ca):
    """(rD, CA rendu ou None, débordement signé) d'une instruction de forme XO, d'après l'architecture."""
    sa, sb, na = s32(a), s32(b), ~a & M
    if name in ("add", "addc"):
        u, t = a + b, sa + sb
    elif name == "adde":
        u, t = a + b + ca, sa + sb + ca
    elif name == "addme":
        u, t = a + ca + M, sa + ca - 1
    elif name == "addze":
        u, t = a + ca, sa + ca
    elif name in ("subf", "subfc"):
        u, t = na + b + 1, sb - sa
    elif name == "subfe":
        u, t = na + b + ca, s32(na) + sb + ca
    elif name == "subfme":
        u, t = na + ca + M, s32(na) + ca - 1
    elif name == "subfze":
        u, t = na + ca, s32(na) + ca
    elif name == "neg":
        u, t = na + 1, -sa
    elif name == "mullw":
        return (sa * sb) & M, None, not -2 ** 31 <= sa * sb < 2 ** 31
    elif name == "mulhw":
        return ((sa * sb) >> 32) & M, None, False
    elif name == "mulhwu":
        return (a * b) >> 32, None, False
    elif name == "divw":
        if b == 0 or (a == 0x80000000 and b == M):
            return (M if sa < 0 else 0), None, True
        q = abs(sa) // abs(sb)
        return (q if (sa < 0) == (sb < 0) else -q) & M, None, False
    else:                                               # divwu
        return (a // b if b else 0), None, b == 0
    return u & M, ((u >> 32) & 1 if name in CARRYING else None), not -2 ** 31 <= t < 2 ** 31


def trial_arithmetic(cpu):
    lib, bad, n = cpu.lib, [], 0
    for name in XO_NAMES:
        forms = [name, name + "."] + ([] if name in ("mulhw", "mulhwu") else [name + "o", name + "o."])
        for form in forms:
            text = form + (" r3, r4" if name in UNARY else " r3, r4, r5")
            for a in VALS:
                for b in ([0] if name in UNARY else VALS):
                    for xer in (0, 0xA0000000):
                        cr = 0x13572468
                        cpu.step(text, gpr={3: 0xCAFEBABE, 4: a, 5: b}, xer=xer, cr=cr)
                        r, carry, ovf = xo_model(name, a, b, (xer >> 29) & 1)
                        x = xer
                        if carry is not None:
                            x = (x & ~0x20000000) | (carry << 29)
                        if "o" in form[len(name):]:
                            x = (x | 0xC0000000) if ovf else (x & ~0x40000000)
                        c = (cr & 0x0FFFFFFF) | (cr0(r, x) << 28) if form.endswith(".") else cr
                        got = (lib.m_gpr(3), lib.m_cpu(2), lib.m_cpu(3))
                        n += 1
                        if not cpu.clean or got != (r, c, x):
                            bad.append("%s a=%08x b=%08x xer=%08x : %s au lieu de %s" % (
                                form, a, b, xer, "/".join("%08x" % v for v in got), "/".join("%08x" % v for v in (r, c, x))))
    report("entiers : forme XO (XER CA OV SO, CR0)", n, bad)

    bad, n = [], 0
    for a in VALS:
        for imm in (-32768, -1, 0, 1, 2, 0x1234, 32767):
            sa = s32(a)
            cases = [
                ("addi r3, r4, %d" % imm, (a + imm) & M, None, False),
                ("addi r3, r0, %d" % imm, imm & M, None, False),             # rA = 0 : la valeur 0
                ("addis r3, r4, %d" % imm, (a + (imm << 16)) & M, None, False),
                ("addis r3, r0, %d" % imm, (imm << 16) & M, None, False),
                ("addic r3, r4, %d" % imm, (a + imm) & M, (a + (imm & M)) >> 32, False),
                ("addic. r3, r4, %d" % imm, (a + imm) & M, (a + (imm & M)) >> 32, True),
                ("subfic r3, r4, %d" % imm, ((~a & M) + (imm & M) + 1) & M, ((~a & M) + (imm & M) + 1) >> 32, False),
                ("mulli r3, r4, %d" % imm, (sa * imm) & M, None, False),
            ]
            for text, r, carry, dot in cases:
                xer, cr = 0x80000000, 0x8ACE1357
                cpu.step(text, gpr={0: 0x5555AAAA, 4: a}, xer=xer, cr=cr)
                x = xer if carry is None else (xer & ~0x20000000) | (carry << 29)
                c = (cr & 0x0FFFFFFF) | (cr0(r, x) << 28) if dot else cr
                got = (lib.m_gpr(3), lib.m_cpu(2), lib.m_cpu(3))
                n += 1
                if not cpu.clean or got != (r, c, x):
                    bad.append("%s a=%08x : %s au lieu de %08x/%08x/%08x" % (text, a, "/".join("%08x" % v for v in got), r, c, x))
    report("entiers : immédiats (addi addis addic subfic mulli)", n, bad)


def mask(mb, me):
    """Le masque de rlwinm : les bits mb à me (0 le plus fort), en faisant le tour quand mb > me."""
    m, i = 0, mb
    while True:
        m |= 1 << (31 - i)
        if i == me:
            return m
        i = (i + 1) % 32


def rotl(v, n):
    n %= 32
    return ((v << n) | (v >> (32 - n))) & M


def trial_logic(cpu):
    lib, bad, n = cpu.lib, [], 0
    logic = {"and": lambda s, b: s & b, "andc": lambda s, b: s & ~b, "or": lambda s, b: s | b,
             "orc": lambda s, b: s | ~b, "xor": lambda s, b: s ^ b, "nand": lambda s, b: ~(s & b),
             "nor": lambda s, b: ~(s | b), "eqv": lambda s, b: ~(s ^ b)}
    for op, f in logic.items():
        for dot in ("", "."):
            for s in VALS:
                for b in VALS:
                    cr = 0x2468ACE0
                    cpu.step("%s%s r3, r4, r5" % (op, dot), gpr={4: s, 5: b}, cr=cr, xer=0x80000000)
                    r = f(s, b) & M
                    c = (cr & 0x0FFFFFFF) | (cr0(r, 0x80000000) << 28) if dot else cr
                    n += 1
                    if not cpu.clean or (lib.m_gpr(3), lib.m_cpu(2)) != (r, c):
                        bad.append("%s%s %08x %08x : %08x" % (op, dot, s, b, lib.m_gpr(3)))
    unary = {"extsb": lambda s: (s & 0xFF) - ((s & 0x80) << 1), "extsh": lambda s: (s & 0xFFFF) - ((s & 0x8000) << 1),
             "cntlzw": lambda s: 32 - s.bit_length()}
    for op, f in unary.items():
        for dot in ("", "."):
            for s in VALS + [0x80, 0x7F, 0x8000, 0x7FFF, 0x00800000]:
                cpu.step("%s%s r3, r4" % (op, dot), gpr={4: s}, cr=0)
                r = f(s) & M
                c = cr0(r, 0) << 28 if dot else 0
                n += 1
                if not cpu.clean or (lib.m_gpr(3), lib.m_cpu(2)) != (r, c):
                    bad.append("%s%s %08x : %08x" % (op, dot, s, lib.m_gpr(3)))
    for s in VALS:
        for imm in (0, 1, 0x8000, 0xFFFF, 0x1234):
            for text, r, dot in (("andi. r3, r4, %d" % imm, s & imm, True), ("andis. r3, r4, %d" % imm, s & (imm << 16), True),
                                 ("ori r3, r4, %d" % imm, s | imm, False), ("oris r3, r4, %d" % imm, s | (imm << 16), False),
                                 ("xori r3, r4, %d" % imm, s ^ imm, False), ("xoris r3, r4, %d" % imm, s ^ (imm << 16), False)):
                cpu.step(text, gpr={4: s}, cr=0x11111111)
                c = (0x01111111 | (cr0(r, 0) << 28)) if dot else 0x11111111
                n += 1
                if not cpu.clean or (lib.m_gpr(3), lib.m_cpu(2)) != (r & M, c):
                    bad.append("%s s=%08x : %08x" % (text, s, lib.m_gpr(3)))
    report("logique (and... eqv, ext, cntlzw, immédiats)", n, bad)

    bad, n = [], 0
    amounts = [0, 1, 15, 31, 32, 33, 63, 64, 0xFFFFFFE0, 0x3F, 0x20, 0x1F]
    for s in VALS:
        neg = s & 0x80000000
        for amount in amounts:
            k = amount & 0x3F
            for dot in ("", "."):
                slw = 0 if k & 32 else (s << k) & M
                srw = 0 if k & 32 else s >> k
                if k & 32:
                    sraw, ca = (M if neg else 0), 1 if neg else 0
                else:
                    sraw, ca = (s32(s) >> k) & M, 1 if neg and s & ((1 << k) - 1) else 0
                for op, r, carry in (("slw", slw, None), ("srw", srw, None), ("sraw", sraw, ca)):
                    cpu.step("%s%s r3, r4, r5" % (op, dot), gpr={4: s, 5: amount}, xer=0x20000000 if carry == 0 else 0)
                    x = (0x20000000 if carry == 0 else 0) if carry is None else carry << 29
                    c = cr0(r, x) << 28 if dot else 0
                    n += 1
                    if not cpu.clean or (lib.m_gpr(3), lib.m_cpu(3), lib.m_cpu(2)) != (r, x, c):
                        bad.append("%s%s %08x par %d : %08x xer %08x" % (op, dot, s, amount, lib.m_gpr(3), lib.m_cpu(3)))
        for sh in (0, 1, 4, 15, 31):
            r = (s32(s) >> sh) & M
            ca = 1 if neg and s & ((1 << sh) - 1) else 0
            cpu.step("srawi. r3, r4, %d" % sh, gpr={4: s}, xer=0)
            n += 1
            if not cpu.clean or (lib.m_gpr(3), lib.m_cpu(3), lib.m_cpu(2)) != (r, ca << 29, cr0(r, 0) << 28):
                bad.append("srawi %08x par %d : %08x xer %08x" % (s, sh, lib.m_gpr(3), lib.m_cpu(3)))
    report("décalages (slw srw sraw srawi : 0, 31, 32, 63)", n, bad)

    bad, n = [], 0
    shapes = [(0, 0, 31), (5, 30, 2), (31, 7, 3), (16, 16, 15), (1, 0, 0), (8, 24, 31), (24, 0, 7), (3, 31, 31), (0, 31, 0)]
    shapes += [(rng.randrange(32), rng.randrange(32), rng.randrange(32)) for _ in range(8 if QUICK else 40)]
    for s in VALS:
        for sh, mb, me in shapes:
            m = mask(mb, me)
            base = 0xA5C3F00F
            for text, gpr, r in (
                    ("rlwinm r3, r4, %d, %d, %d" % (sh, mb, me), {4: s}, rotl(s, sh) & m),
                    ("rlwimi r3, r4, %d, %d, %d" % (sh, mb, me), {3: base, 4: s}, (rotl(s, sh) & m) | (base & ~m & M)),
                    ("rlwnm r3, r4, r5, %d, %d" % (mb, me), {4: s, 5: 0xFFFFFFE0 | sh}, rotl(s, sh) & m)):
                for dot in ("", "."):
                    t = text.replace(" ", dot + " ", 1)
                    cpu.step(t, gpr=gpr, cr=0)
                    n += 1
                    if not cpu.clean or (lib.m_gpr(3), lib.m_cpu(2)) != (r, cr0(r, 0) << 28 if dot else 0):
                        bad.append("%s s=%08x : %08x au lieu de %08x" % (t, s, lib.m_gpr(3), r))
    report("rotations (rlwinm rlwimi rlwnm, mb > me compris)", n, bad)


def trial_compare(cpu):
    lib, bad, n = cpu.lib, [], 0
    for crf in range(8):
        for a in VALS:
            for b in VALS[::2] if not QUICK else VALS[:4]:
                for xer in (0, 0x80000000):
                    cr = 0x5A5A5A5A
                    so = xer >> 31
                    sa, sb = s32(a), s32(b)
                    imm = s32(b) if -32768 <= s32(b) <= 32767 else 0x1234
                    uimm = b & 0xFFFF
                    for text, field in (
                            ("cmpw cr%d, r4, r5" % crf, (8 if sa < sb else 4 if sa > sb else 2) | so),
                            ("cmplw cr%d, r4, r5" % crf, (8 if a < b else 4 if a > b else 2) | so),
                            ("cmpwi cr%d, r4, %d" % (crf, imm), (8 if sa < imm else 4 if sa > imm else 2) | so),
                            ("cmplwi cr%d, r4, %d" % (crf, uimm), (8 if a < uimm else 4 if a > uimm else 2) | so)):
                        cpu.step(text, gpr={4: a, 5: b}, cr=cr, xer=xer)
                        n += 1
                        if not cpu.clean or lib.m_cpu(2) != set_field(cr, crf, field):
                            bad.append("%s a=%08x b=%08x : cr %08x" % (text, a, b, lib.m_cpu(2)))
    report("comparaisons (cmp cmpl cmpi cmpli, cr0-cr7)", n, bad)

    bad, n = [], 0
    ops = {"crand": lambda x, y: x & y, "crandc": lambda x, y: x & ~y, "creqv": lambda x, y: ~(x ^ y),
           "crnand": lambda x, y: ~(x & y), "crnor": lambda x, y: ~(x | y), "cror": lambda x, y: x | y,
           "crorc": lambda x, y: x | ~y, "crxor": lambda x, y: x ^ y}
    for op, f in ops.items():
        for _ in range(20 if QUICK else 80):
            cr, bt, ba, bb = rng.getrandbits(32), rng.randrange(32), rng.randrange(32), rng.randrange(32)
            x, y = (cr >> (31 - ba)) & 1, (cr >> (31 - bb)) & 1
            want = (cr & ~(1 << (31 - bt)) & M) | ((f(x, y) & 1) << (31 - bt))
            cpu.step("%s %d, %d, %d" % (op, bt, ba, bb), cr=cr)
            n += 1
            if not cpu.clean or lib.m_cpu(2) != want:
                bad.append("%s %d,%d,%d cr=%08x : %08x au lieu de %08x" % (op, bt, ba, bb, cr, lib.m_cpu(2), want))
    for _ in range(40):
        cr, d, s = rng.getrandbits(32), rng.randrange(8), rng.randrange(8)
        cpu.step("mcrf cr%d, cr%d" % (d, s), cr=cr)
        n += 1
        if not cpu.clean or lib.m_cpu(2) != set_field(cr, d, (cr >> ((7 - s) * 4)) & 0xF):
            bad.append("mcrf cr%d, cr%d : %08x" % (d, s, lib.m_cpu(2)))
        xer = rng.getrandbits(32) & 0xE000007F
        cpu.step("mcrxr cr%d" % d, cr=cr, xer=xer)
        n += 1
        if not cpu.clean or (lib.m_cpu(2), lib.m_cpu(3)) != (set_field(cr, d, xer >> 28), xer & 0x0FFFFFFF):
            bad.append("mcrxr cr%d xer=%08x : %08x %08x" % (d, xer, lib.m_cpu(2), lib.m_cpu(3)))
        crm, v = rng.getrandbits(8), rng.getrandbits(32)
        m = sum(0xF << (4 * (7 - i)) for i in range(8) if crm & (0x80 >> i))
        cpu.step("mtcrf %d, r4" % crm, gpr={4: v}, cr=cr)
        n += 1
        if not cpu.clean or lib.m_cpu(2) != ((cr & ~m) | (v & m)) & M:
            bad.append("mtcrf %02x : %08x" % (crm, lib.m_cpu(2)))
        cpu.step("mfcr r3", cr=cr)
        n += 1
        if not cpu.clean or lib.m_gpr(3) != cr:
            bad.append("mfcr : %08x au lieu de %08x" % (lib.m_gpr(3), cr))
    report("CR : logique, mcrf, mcrxr, mtcrf, mfcr", n, bad)


# ---------------------------------------------------------------- les branchements
def run_until(lib, cycles, slice_=None):
    """Fait tourner le processeur jusqu'à un arrêt (rendu) ou au bout de `cycles`."""
    left = cycles
    while left > 0:
        step = min(left, slice_ or left)
        before = lib.m_cpu(10)
        if lib.m_run(step):
            return 1
        spent = (lib.m_cpu(10) - before) & M
        left -= max(spent, 1)
    return 0


def trial_branches(cpu):
    lib, bad, n = cpu.lib, [], 0
    for bo in range(32):
        for lk in ("", "l"):
            prog = ppc.assemble("bc%s %d, 6, taken\nhostcall 1\ntaken: hostcall 2\n" % (lk, bo), origin=CODE)
            for crbit in (0, 1):
                for ctr in (0, 1, 2):
                    lib.m_load(CODE, bytes(prog.code), len(prog.code))
                    lib.m_set_cpu(2, crbit << (31 - 6))
                    lib.m_set_cpu(5, ctr)
                    lib.m_set_cpu(4, 0x1111)
                    lib.m_go(CODE, MSR_FP)
                    run_until(lib, 10)
                    ctr2 = ctr if bo & 4 else (ctr - 1) & M
                    ctr_ok = bo & 4 or ((ctr2 == 0) == bool(bo & 2))
                    cond_ok = bo & 16 or (crbit == (1 if bo & 8 else 0))
                    want = (2 if ctr_ok and cond_ok else 1, ctr2, CODE + 4 if lk else 0x1111)
                    got = (lib.m_cpu(8), lib.m_cpu(5), lib.m_cpu(4))
                    n += 1
                    if got != want:
                        bad.append("bc%s BO=%d cr=%d ctr=%d : %s au lieu de %s" % (lk, bo, crbit, ctr, got, want))
    report("bc : les 32 BO, CTR, LK", n, bad)

    bad, n = [], 0
    target = CODE + 8
    for text, ctr, lr, cr, want_call, want_lr, want_ctr in (
            ("b taken", 0, 0x77, 0, 2, 0x77, 0), ("bl taken", 0, 0x77, 0, 2, CODE + 4, 0),
            ("ba 0x%x" % target, 0, 0x77, 0, 2, 0x77, 0), ("bla 0x%x" % target, 0, 0x77, 0, 2, CODE + 4, 0),
            ("bclr 20, 0", 0, target + 3, 0, 2, target + 3, 0), ("bclrl 20, 0", 0, target, 0, 2, CODE + 4, 0),
            ("bcctr 20, 0", target + 2, 0x77, 0, 2, 0x77, target + 2), ("bcctrl 20, 0", target, 0x77, 0, 2, CODE + 4, target),
            ("bclr 12, 2", 0, target, 0x20000000, 2, target, 0), ("bclr 12, 2", 0, target, 0, 1, target, 0),
            ("bclr 16, 0", 1, target, 0, 1, target, 0), ("bclr 16, 0", 2, target, 0, 2, target, 1),
            ("bcctr 4, 1", target, 0x77, 0x40000000, 1, 0x77, target), ("bcctr 4, 1", target, 0x77, 0, 2, 0x77, target),
            ("bca 20, 0, 0x%x" % target, 0, 0x77, 0, 2, 0x77, 0), ("bcla 20, 0, 0x%x" % target, 0, 0x77, 0, 2, CODE + 4, 0)):
        prog = ppc.assemble("%s\nhostcall 1\ntaken: hostcall 2\n" % text, origin=CODE)
        lib.m_load(CODE, bytes(prog.code), len(prog.code))
        lib.m_set_cpu(2, cr)
        lib.m_set_cpu(4, lr)
        lib.m_set_cpu(5, ctr)
        lib.m_go(CODE, MSR_FP)
        run_until(lib, 10)
        got = (lib.m_cpu(8), lib.m_cpu(4), lib.m_cpu(5))
        n += 1
        if got != (want_call, want_lr, want_ctr):
            bad.append("%s : %s au lieu de %s" % (text, got, (want_call, want_lr, want_ctr)))
    # Une boucle bdnz, en arrière ; bl puis blr (aller et retour).
    prog = ppc.assemble("""
        li r3, 0
        li r4, 100
        mtctr r4
    loop:
        addi r3, r3, 1
        bdnz loop
        bl sub
        addi r3, r3, 1000
        hostcall 0
    sub:
        addi r3, r3, 10
        blr
    """, origin=CODE)
    lib.m_load(CODE, bytes(prog.code), len(prog.code))
    lib.m_go(CODE, MSR_FP)
    stopped = run_until(lib, 1000)
    n += 1
    if (stopped, lib.m_gpr(3), lib.m_cpu(5)) != (1, 1110, 0):
        bad.append("boucle bdnz : r3=%d ctr=%d" % (lib.m_gpr(3), lib.m_cpu(5)))
    report("b ba bl bla, bclr(l), bcctr(l), bdnz", n, bad)


# ---------------------------------------------------------------- chargements et rangements
def trial_memory(cpu):
    lib, bad, n = cpu.lib, [], 0
    mem = bytes(rng.getrandbits(8) for _ in range(0x1100))
    cpu.mem(DATA, mem)

    def be(off, k):
        return int.from_bytes(mem[off:off + k], "big")

    loads = {
        "lbz": lambda o: mem[o], "lhz": lambda o: be(o, 2), "lha": lambda o: (be(o, 2) - ((be(o, 2) & 0x8000) << 1)) & M,
        "lwz": lambda o: be(o, 4)}
    for off in (0, 1, 2, 3, 4, 5, 7, 0x41, 0xFFD, 0xFFE, 0xFFF):        # les trois derniers : à cheval sur deux pages
        for op, f in loads.items():
            want = f(off)
            for text, gpr, ra_after in (
                    ("%s r3, %d(r4)" % (op, off), {4: DATA}, DATA),
                    ("%su r3, %d(r4)" % (op, off), {4: DATA}, DATA + off),
                    ("%sx r3, r4, r5" % op, {4: DATA, 5: off}, DATA),
                    ("%sux r3, r4, r5" % op, {4: DATA, 5: off}, DATA + off),
                    ("%sx r3, r0, r5" % op, {0: 0x7777, 5: DATA + off}, None)):
                cpu.step(text, gpr={**gpr, 3: 0xCAFEBABE})
                n += 1
                if not cpu.clean or lib.m_gpr(3) != want or (ra_after is not None and lib.m_gpr(4) != ra_after):
                    bad.append("%s (+%x) : %08x au lieu de %08x" % (text, off, lib.m_gpr(3), want))
        for text, want in (("lhbrx r3, r4, r5", int.from_bytes(mem[off:off + 2], "little")),
                           ("lwbrx r3, r4, r5", int.from_bytes(mem[off:off + 4], "little"))):
            cpu.step(text, gpr={4: DATA, 5: off})
            n += 1
            if not cpu.clean or lib.m_gpr(3) != want:
                bad.append("%s (+%x) : %08x au lieu de %08x" % (text, off, lib.m_gpr(3), want))
    stores = {"stb": 1, "sth": 2, "stw": 4}
    value = 0x89ABCDEF
    for off in (0, 1, 2, 3, 5, 0x22, 0xFFE, 0xFFF):
        for op, size in stores.items():
            for text, gpr, ra_after, rev in (
                    ("%s r6, %d(r4)" % (op, off), {4: DATA}, DATA, False),
                    ("%su r6, %d(r4)" % (op, off), {4: DATA}, DATA + off, False),
                    ("%sx r6, r4, r5" % op, {4: DATA, 5: off}, DATA, False),
                    ("%sux r6, r4, r5" % op, {4: DATA, 5: off}, DATA + off, False),
                    ("%sbrx r6, r4, r5" % op, {4: DATA, 5: off}, DATA, True)):
                if rev and op == "stb":
                    continue
                cpu.mem(DATA, mem)
                cpu.step(text, gpr={**gpr, 6: value})
                field = (value & ((1 << (8 * size)) - 1)).to_bytes(size, "little" if rev else "big")
                want = mem[:off] + field + mem[off + size:]
                got = cpu.read(DATA, len(mem))
                n += 1
                if not cpu.clean or got != want or lib.m_gpr(4) != ra_after:
                    bad.append("%s (+%x) : mémoire fausse" % (text, off))
    cpu.mem(DATA, mem)
    cpu.step("lmw r27, 4(r4)", gpr={4: DATA})
    n += 1
    if not cpu.clean or [lib.m_gpr(i) for i in range(27, 32)] != [be(4 + 4 * k, 4) for k in range(5)]:
        bad.append("lmw r27")
    regs = {i: rng.getrandbits(32) for i in range(28, 32)}
    cpu.step("stmw r28, 6(r4)", gpr={**regs, 4: DATA})
    want = bytearray(mem)
    for k, i in enumerate(range(28, 32)):
        want[6 + 4 * k:10 + 4 * k] = regs[i].to_bytes(4, "big")
    n += 1
    if not cpu.clean or cpu.read(DATA, len(mem)) != bytes(want):
        bad.append("stmw r28 (non aligné)")
    report("chargements, rangements (u, x, ux, brx, lmw, stmw)", n, bad)

    bad, n = [], 0
    for rd, count, how in ((5, 1, "i"), (5, 3, "i"), (5, 4, "i"), (5, 5, "i"), (5, 7, "i"), (5, 8, "i"), (29, 13, "i"),
                           (6, 32, "i"), (5, 0, "x"), (5, 1, "x"), (7, 6, "x"), (30, 11, "x"), (8, 23, "x")):
        cpu.mem(DATA, mem)
        start = {i: 0x5A5A5A5A + i for i in range(32) if i != 4}
        off = 3
        if how == "i":
            text, gpr, xer = "lswi r%d, r4, %d" % (rd, count), {**start, 4: DATA + off}, 0
        else:
            text, gpr, xer = "lswx r%d, r4, r9" % rd, {**start, 4: DATA, 9: off}, count
            if rd <= 9 < rd + (count + 3) // 4:
                continue
        cpu.step(text, gpr=gpr, xer=xer)
        want = dict(gpr)
        for i in range(count):
            reg = (rd + i // 4) % 32
            if i % 4 == 0:
                want[reg] = 0
            want[reg] |= mem[off + i] << (24 - 8 * (i % 4))
        got = {i: lib.m_gpr(i) for i in want}
        n += 1
        if not cpu.clean or got != want:
            wrong = [i for i in want if got[i] != want[i]]
            bad.append("%s : r%d = %08x au lieu de %08x" % (text, wrong[0], got[wrong[0]], want[wrong[0]]) if wrong else text)
    for rs, count, how in ((5, 1, "i"), (5, 4, "i"), (5, 6, "i"), (30, 12, "i"), (6, 32, "i"), (5, 0, "x"), (7, 9, "x"), (29, 15, "x")):
        cpu.mem(DATA, mem)
        regs = {i: rng.getrandbits(32) for i in range(32)}
        off = 5
        if how == "i":
            regs[4] = DATA + off
            text, xer = "stswi r%d, r4, %d" % (rs, count), 0
        else:
            regs[4], regs[9] = DATA, off
            text, xer = "stswx r%d, r4, r9" % rs, count
        cpu.step(text, gpr=regs, xer=xer)
        want = bytearray(mem)
        for i in range(count):
            want[off + i] = (regs[(rs + i // 4) % 32] >> (24 - 8 * (i % 4))) & 0xFF
        n += 1
        if not cpu.clean or cpu.read(DATA, len(mem)) != bytes(want):
            bad.append("%s : mémoire fausse" % text)
    report("chaînes (lswi lswx stswi stswx, tour de r31 à r0)", n, bad)

    bad, n = [], 0
    cpu.mem(DATA, bytes([0xAA]) * 0x80)
    cpu.step("dcbz r4, r5", gpr={4: DATA, 5: 0x25})
    want = bytes([0xAA]) * 0x20 + bytes(0x20) + bytes([0xAA]) * 0x40
    n += 1
    if not cpu.clean or cpu.read(DATA, 0x80) != want:
        bad.append("dcbz r4, r5 (+0x25)")
    cpu.mem(DATA, bytes([0xAA]) * 0x80)
    cpu.step("dcbz r0, r5", gpr={0: 0x1000, 5: DATA + 0x5F})
    want = bytes([0xAA]) * 0x40 + bytes(0x20) + bytes([0xAA]) * 0x20
    n += 1
    if not cpu.clean or cpu.read(DATA, 0x80) != want:
        bad.append("dcbz r0, r5 (rA = 0)")
    for text in ("dcbf r4, r5", "dcbst r4, r5", "dcbt r4, r5", "dcbtst r4, r5", "icbi r4, r5", "sync", "isync", "eieio",
                 "ecowx r3, r4, r5", "dcbi r4, r5", "tlbie r5", "tlbsync"):
        cpu.mem(DATA, bytes([0xAA]) * 0x80)
        cpu.step(text, gpr={3: 0x1234, 4: DATA, 5: 0x40})
        n += 1
        if not cpu.clean or cpu.read(DATA, 0x80) != bytes([0xAA]) * 0x80:
            bad.append(text + " : a changé quelque chose")
    cpu.step("eciwx r3, r4, r5", gpr={3: 0x1234, 4: DATA, 5: 0})
    n += 1
    if not cpu.clean or lib.m_gpr(3) != 0:
        bad.append("eciwx : %08x" % lib.m_gpr(3))
    report("dcbz, caches et ordre (sans effet)", n, bad)

    bad, n = [], 0
    cpu.mem(DATA, (0x11223344).to_bytes(4, "big") + bytes(60))
    prog = ppc.assemble("""
        lwarx r3, 0, r4
        addi r3, r3, 1
        stwcx. r3, 0, r4
        mfcr r10
        stwcx. r3, 0, r4
        mfcr r11
        lwarx r5, 0, r4
        stwcx. r5, 0, r6
        mfcr r12
        lwarx r5, 0, r4
        addi r5, r5, 0x100
        stwcx. r5, 0, r7
        mfcr r13
        hostcall 0
    """, origin=CODE)
    for xer in (0, 0x80000000):
        cpu.mem(DATA, (0x11223344).to_bytes(4, "big") + bytes(60))
        lib.m_load(CODE, bytes(prog.code), len(prog.code))
        for i, v in {4: DATA, 6: DATA + 32, 7: DATA + 16}.items():
            lib.m_set_gpr(i, v)
        lib.m_set_cpu(2, 0)
        lib.m_set_cpu(3, xer)
        lib.m_go(CODE, MSR_FP)
        run_until(lib, 100)
        so = (xer >> 31) << 28
        got = [lib.m_gpr(i) for i in (10, 11, 12, 13)]
        want = [0x20000000 | so, so, so, 0x20000000 | so]
        memory = cpu.read(DATA, 36)
        n += 1
        if got != want or memory[0:4] != (0x11223345).to_bytes(4, "big") or memory[16:20] != (0x11223445).to_bytes(4, "big") \
                or memory[32:36] != bytes(4):
            bad.append("xer=%08x : cr %s" % (xer, ["%08x" % v for v in got]))
    report("lwarx / stwcx. (réservation, granule de 32 octets)", n, bad)


# ---------------------------------------------------------------- virgule flottante
FV = [0.0, -0.0, 1.0, -1.0, 1.5, 3.0, 0.1, -2.5, 1e300, -1e300, 1e-300, 2.0 ** -1074 * 3, 2.0 ** -1022,
      3.4028234663852886e38, 1.0 / 3.0, 1e-40]
FB = [f2b(x) for x in FV] + [INF, NINF, QNAN, SNAN, NQNAN, NSNAN]
MARK = 0x0123456789ABCDEF


def fp_case(cpu, text, a, b, c, fpscr=0):
    cpu.step(text, fpr={1: (MARK, MARK ^ M64), 2: (a, MARK), 3: (b, MARK), 4: (c, MARK)}, fpscr=fpscr, cr=0)
    return cpu.fpr(1), cpu.lib.m_cpu(6), cpu.lib.m_cpu(2)


def trial_estimates(cpu):
    """fres, frsqrte, ps_res and ps_rsqrte against the accuracy the 750's manual promises for these estimates:
    within one part in 4096 of 1/b (fres, ps_res) and of 1/sqrt(b) (frsqrte, ps_rsqrte), for numbers drawn at
    random over the whole range of singles (fres, ps_res) or of doubles (frsqrte). The largest error found is said."""
    getcontext().prec = 60
    bad, n, worst = [], 0, Decimal(0)
    limit = Decimal(1) / 4096
    draws = 100 if QUICK else 600
    for k in range(draws):
        single = struct.unpack(">f", struct.pack(">I", rng.randrange(0x00800000, 0x7F000000)))[0]
        if k & 1:
            single = -single
        wide = b2f(rng.randrange(0x0010000000000000, 0x7FE0000000000000))
        b = f2b(single)
        for text, value, slot_pair, root in (("fres f1, f3", single, False, False), ("ps_res f1, f3", single, True, False),
                                             ("frsqrte f1, f3", abs(wide), False, True),
                                             ("ps_rsqrte f1, f3", abs(single), True, True)):
            bits = f2b(value)
            if slot_pair:
                cpu.step(text, fpr={1: (MARK, MARK), 3: (bits, bits)})
            else:
                fp_case(cpu, text, 0, bits, 0)
            got = cpu.fpr(1)
            exact = 1 / (Decimal(value).sqrt() if root else Decimal(value))
            n += 1
            for half in ((0, 1) if slot_pair else (0,)):
                if is_nan(got[half]) or is_inf(got[half]):
                    bad.append("%s %r : %016x" % (text, value, got[half]))
                    continue
                error = abs((Decimal(b2f(got[half])) - exact) / exact)
                worst = max(worst, error)
                if error > limit or not cpu.clean:
                    bad.append("%s %r : %r, écart relatif %.3g" % (text, value, b2f(got[half]), float(error)))
    print("  estimations : le plus grand écart relatif trouvé %.3g (le 750 promet 1/4096 = %.3g)"
          % (float(worst), 1 / 4096))
    report("fres, ps_res, frsqrte, ps_rsqrte : à 1/4096 près", n, bad)


def trial_float(cpu):
    lib = cpu.lib
    bad, n = [], 0
    pairs = [(a, b) for a in FB for b in FB]
    if QUICK:
        pairs = pairs[::7]
    ops = {"fadd": lambda a, b: m_add(a, b), "fsub": lambda a, b: m_add(a, b, sub=True),
           "fmul": lambda a, b: m_mul(a, b), "fdiv": lambda a, b: m_div(a, b)}
    for name, f in ops.items():
        for single in (False, True):
            text = "%s%s f1, f2, %s" % (name, "s" if single else "", "f4" if name == "fmul" else "f3")
            for a, b in pairs:
                r, flags = f(a, b)
                if single:
                    r = round_single(r)
                (p0, p1), fpscr, _ = fp_case(cpu, text, a, b, b)
                want = (r, r if single else MARK ^ M64, fpscr_after(0, flags))
                n += 1
                if not cpu.clean or (p0, p1, fpscr) != want:
                    bad.append("%s %016x %016x : %016x %016x fpscr %08x au lieu de %016x %08x" % (
                        text.split()[0], a, b, p0, p1, fpscr, r, want[2]))
    report("fadd fsub fmul fdiv (et simples), NaN, FPSCR", n, bad)

    bad, n = [], 0
    tv = [f2b(x) for x in (0.0, -0.0, 1.0, -1.5, 1e300, 1e-300, 1.0 / 3.0, 2.0 ** -1074)] + [INF, NINF, QNAN, SNAN]
    triples = [(a, b, c) for a in tv for b in tv for c in tv]
    triples += [tuple(f2b(rng.uniform(-4, 4) * 2.0 ** rng.randrange(-60, 60)) for _ in range(3)) for _ in range(300)]
    if QUICK:
        triples = triples[::11]
    fused = {"fmadd": (False, False), "fmsub": (True, False), "fnmadd": (False, True), "fnmsub": (True, True)}
    for name, (minus, negate) in fused.items():
        for single in (False, True):
            text = "%s%s f1, f2, f4, f3" % (name, "s" if single else "")
            for a, b, c in triples:
                r, flags = m_fma(a, c, b, minus, negate, single)
                (p0, p1), fpscr, _ = fp_case(cpu, text, a, b, c)
                want = (r, r if single else MARK ^ M64, fpscr_after(0, flags))
                n += 1
                if not cpu.clean or (p0, p1, fpscr) != want:
                    bad.append("%s a=%016x b=%016x c=%016x : %016x fpscr %08x au lieu de %016x %08x" % (
                        text.split()[0], a, b, c, p0, fpscr, r, want[2]))
    report("fmadd fmsub fnmadd fnmsub (et simples)", n, bad)

    # L'opération fusionnée : (1 + 2^-30) x (1 - 2^-30) - 1 vaut -2^-60 en une seule fois, 0 en deux.
    bad, n = [], 0
    a, c, b = f2b(1 + 2.0 ** -30), f2b(1 - 2.0 ** -30), f2b(1.0)
    exact = f2b(-(2.0 ** -60))
    unfused = f2b(b2f(a) * b2f(c) - 1.0)            # Python : deux arrondis
    (fused, _), _, _ = fp_case(cpu, "fmsub f1, f2, f4, f3", a, b, c)
    n += 1
    if fused != exact or unfused != 0:
        bad.append("fmsub : %r (non fusionné : %r)" % (b2f(fused), b2f(unfused)))
    for text in ("fmsubs f1, f2, f4, f3", "fmadd f1, f2, f4, f3"):
        want = round_single(exact) if text.startswith("fmsubs") else f2b(b2f(m_fma(a, c, f2b(-1.0))[0]))
        (p0, _), _, _ = fp_case(cpu, text, a, f2b(-1.0) if text.startswith("fmadd") else b, c)
        n += 1
        if p0 != want:
            bad.append("%s : %r" % (text, b2f(p0)))
    cpu.step("ps_msub f1, f2, f4, f3", fpr={2: (a, a), 3: (b, b), 4: (c, c)})
    n += 1
    if cpu.fpr(1) != (round_single(exact), round_single(exact)):
        bad.append("ps_msub : %r %r" % tuple(b2f(x) for x in cpu.fpr(1)))
    cpu.step("ps_madds0 f1, f2, f4, f3", fpr={2: (a, a), 3: (f2b(-1.0), f2b(-1.0)), 4: (c, f2b(2.0))})
    n += 1
    if cpu.fpr(1) != (round_single(exact), round_single(exact)):
        bad.append("ps_madds0 : %r %r" % tuple(b2f(x) for x in cpu.fpr(1)))
    print("  fusion : (1+2^-30)(1-2^-30)-1 = %r par fmsub ; %r en deux opérations" % (b2f(fused), b2f(unfused)))
    report("opération fusionnée (une seule fois arrondie)", n, bad)

    bad, n = [], 0
    for b in FB + [f2b(x) for x in (2.0 ** -1074, 1e39, 1e-39, 7.0, -0.1)]:
        r, flags = m_res(b)
        r = round_single(r)
        (p0, p1), fpscr, _ = fp_case(cpu, "fres f1, f3", 0, b, 0)
        n += 1
        if not cpu.clean or (p0, p1, fpscr) != (r, r, fpscr_after(0, flags)):
            bad.append("fres %016x : %016x fpscr %08x au lieu de %016x" % (b, p0, fpscr, r))
    getcontext().prec = 60
    for b in [f2b(x) for x in (4.0, 2.0, 0.25, 1e-300, 5e-324, 1e300, 1.7976931348623157e308, 3.0, 0.1, 12345.678, 2.0 ** -1022)] + \
             [f2b(-1.0), f2b(-1e-300), f2b(0.0), f2b(-0.0), INF, NINF, QNAN, SNAN]:
        (p0, p1), fpscr, _ = fp_case(cpu, "frsqrte f1, f3", 0, b, 0)
        n += 1
        if is_nan(b):
            want, flags = nan_rule([b])
            ok = p0 == want and fpscr == fpscr_after(0, flags)
        elif is_zero(b):
            ok = p0 == (b & SIGN) | EXP and fpscr == fpscr_after(0, ZX)
        elif b & SIGN:
            ok = p0 == DNAN and fpscr == fpscr_after(0, VXSQRT)
        elif is_inf(b):
            ok = p0 == 0 and fpscr == 0
        else:
            true = 1 / Decimal(b2f(b)).sqrt()
            ok = abs((Decimal(b2f(p0)) - true) / true) < Decimal(2) ** -50 and fpscr == 0
        ok = ok and p1 == MARK ^ M64
        if not ok or not cpu.clean:
            bad.append("frsqrte %016x : %016x fpscr %08x" % (b, p0, fpscr))
    report("fres, frsqrte (exact à 2^-50 près, cas limites)", n, bad)
    trial_estimates(cpu)

    bad, n = [], 0
    values = [0.5, 1.5, 2.5, -0.5, -1.5, -2.5, 0.49999999999999994, 2147483647.4, 2147483647.5, 2147483647.6,
              2147483648.0, -2147483648.4, -2147483648.5, -2147483648.6, -2147483649.0, 1e10, -1e10, 0.0, -0.0,
              1e-300, -7.75, 123456.5, 3.999999]
    for b in [f2b(x) for x in values] + [INF, NINF, QNAN, SNAN]:
        for mode in range(4):
            for text, m in (("fctiw f1, f3", mode), ("fctiwz f1, f3", 1)):
                r, flags = m_ctiw(b, m)
                (p0, p1), fpscr, _ = fp_case(cpu, text, 0, b, 0, fpscr=mode)
                want = (FROM_FPSCR | r, MARK ^ M64, fpscr_after(mode, flags))
                n += 1
                if not cpu.clean or (p0, p1, fpscr) != want:
                    bad.append("%s %r mode %d : %016x fpscr %08x au lieu de %016x %08x" % (
                        text.split()[0], b2f(b) if not is_nan(b) else "NaN", mode, p0, fpscr, want[0], want[2]))
    report("fctiw (quatre arrondis), fctiwz, saturation", n, bad)

    bad, n = [], 0
    for b in FB + [f2b(x) for x in (1.0 + 2.0 ** -40, 1e39, -1e39, 1e-46, 2.0 ** -149, 2.0 ** -150, 3.0 * 2.0 ** -151,
                                    1.0000000596046448, 1.0000001788139343)]:
        want, flags = nan_rule([b])
        want = round_single(want if want is not None else b)
        (p0, p1), fpscr, _ = fp_case(cpu, "frsp f1, f3", 0, b, 0)
        n += 1
        if not cpu.clean or (p0, p1, fpscr) != (want, want, fpscr_after(0, flags)):
            bad.append("frsp %016x : %016x au lieu de %016x" % (b, p0, want))
    for a in FB:
        for text, want in (("fmr f1, f2", a), ("fneg f1, f2", a ^ SIGN), ("fabs f1, f2", a & ~SIGN),
                           ("fnabs f1, f2", a | SIGN)):
            (p0, p1), fpscr, _ = fp_case(cpu, text, a, 0, 0)
            n += 1
            if not cpu.clean or (p0, p1, fpscr) != (want, MARK ^ M64, 0):
                bad.append("%s %016x : %016x" % (text, a, p0))
        for b, c in ((f2b(1.0), f2b(2.0)), (QNAN, SNAN)):
            x = b2f(a) if not is_nan(a) else math.nan
            want = c if (not is_nan(a) and x >= 0.0) else b
            (p0, p1), fpscr, _ = fp_case(cpu, "fsel f1, f2, f4, f3", a, b, c)
            n += 1
            if not cpu.clean or (p0, p1, fpscr) != (want, MARK ^ M64, 0):
                bad.append("fsel %016x : %016x" % (a, p0))
    report("frsp, fmr fneg fabs fnabs, fsel", n, bad)

    bad, n = [], 0
    for a in FB:
        for b in FB[::3]:
            for ordered in (False, True):
                crf = rng.randrange(8)
                field, flags = m_compare(a, b, ordered)
                text = "fcmp%s cr%d, f2, f3" % ("o" if ordered else "u", crf)
                (p0, p1), fpscr, cr = fp_case(cpu, text, a, b, 0, fpscr=0x0000F000)
                want = (set_field(0, crf, field), fpscr_after(field << 12, flags))
                n += 1
                if not cpu.clean or (cr, fpscr) != want:
                    bad.append("%s %016x %016x : cr %08x fpscr %08x au lieu de %08x %08x" % (text, a, b, cr, fpscr, *want))
    report("fcmpu fcmpo (CR, FPCC, VXSNAN, VXVC)", n, bad)

    bad, n = [], 0
    for _ in range(40 if QUICK else 200):
        old = rng.getrandbits(32) & ~(FEX | VX | 0x800)
        old = fpscr_after(old, 0) if old & VX_ALL else old
        fm, v = rng.getrandbits(8), rng.getrandbits(32)
        m = sum(0xF << (4 * (7 - i)) for i in range(8) if fm & (0x80 >> i))
        new = (old & ~m) | (v & m)          # FX : seulement si le champ 0 est écrit (« altered only if FM[0] = 1 »)
        new &= ~(VX | FEX)
        if new & VX_ALL:
            new |= VX
        (_, _), fpscr, cr = fp_case(cpu, "mtfsf %d, f3" % fm, 0, 0xFFF8000000000000 | v, 0, fpscr=old)
        n += 1
        if not cpu.clean or fpscr != new:
            bad.append("mtfsf %02x v=%08x vieux=%08x : %08x au lieu de %08x" % (fm, v, old, fpscr, new))
        (p0, p1), fpscr2, cr = fp_case(cpu, "mffs. f1", 0, 0, 0, fpscr=old)
        n += 1
        if not cpu.clean or (p0, p1, fpscr2, cr) != (FROM_FPSCR | old, MARK ^ M64, old, ((old >> 28) & 0xF) << 24):
            bad.append("mffs. %08x : %016x cr %08x" % (old, p0, cr))
        crf, imm = rng.randrange(8), rng.randrange(16)
        shift = (7 - crf) * 4
        new = (old & ~(0xF << shift)) | (imm << shift)    # FX : seulement si crfD = 0
        new &= ~(VX | FEX)
        if new & VX_ALL:
            new |= VX
        (_, _), fpscr, cr = fp_case(cpu, "mtfsfi %d, %d" % (crf, imm), 0, 0, 0, fpscr=old)
        n += 1
        if not cpu.clean or fpscr != new:
            bad.append("mtfsfi %d, %d vieux=%08x : %08x au lieu de %08x" % (crf, imm, old, fpscr, new))
        bit = rng.randrange(32)
        for set_ in (0, 1):
            new = old
            if bit not in (1, 2):
                if set_:
                    if (0x80000000 >> bit) & ~old & EXC_ALL:
                        new |= FX
                    new |= 0x80000000 >> bit
                else:
                    new &= ~(0x80000000 >> bit)
                new &= ~(VX | FEX)
                if new & VX_ALL:
                    new |= VX
            (_, _), fpscr, cr = fp_case(cpu, "mtfsb%d %d" % (set_, bit), 0, 0, 0, fpscr=old)
            n += 1
            if not cpu.clean or fpscr != new:
                bad.append("mtfsb%d %d vieux=%08x : %08x au lieu de %08x" % (set_, bit, old, fpscr, new))
        crd, crs = rng.randrange(8), rng.randrange(8)
        shift = (7 - crs) * 4
        new = old & ~((0xF << shift) & STICKY)
        new &= ~(VX | FEX)
        if new & VX_ALL:
            new |= VX
        (_, _), fpscr, cr = fp_case(cpu, "mcrfs cr%d, cr%d" % (crd, crs), 0, 0, 0, fpscr=old)
        n += 1
        if not cpu.clean or (fpscr, cr) != (new, set_field(0, crd, (old >> shift) & 0xF)):
            bad.append("mcrfs %d, %d vieux=%08x : %08x cr %08x" % (crd, crs, old, fpscr, cr))
    # Rc = 1 : CR1 reçoit le haut du FPSCR.
    (p0, _), fpscr, cr = fp_case(cpu, "fadd. f1, f2, f3", INF, NINF, 0)
    n += 1
    if cr != ((fpscr >> 28) << 24) or fpscr != fpscr_after(0, VXISI):
        bad.append("fadd. : cr %08x fpscr %08x" % (cr, fpscr))
    # Les cas de la relecture, écrits à la main : ZX écrit hors du champ 0 ne touche pas FX (« FPSCR[FX] is altered
    # only if FM[0] = 1 », « only if crfD = 0 ») ; le champ 0 écrit : FX est celui de la valeur.
    for text, value, old, want in (("mtfsf 64, f3", 0x04000000, 0, 0x04000000), ("mtfsf. 64, f3", 0x04000000, 0, 0x04000000),
                                   ("mtfsfi 1, 4", 0, 0, 0x04000000), ("mtfsfi. 1, 4", 0, 0, 0x04000000),
                                   ("mtfsf 192, f3", 0x04000000, 0, 0x04000000), ("mtfsf 128, f3", 0x90000000, 0, 0x90000000),
                                   ("mtfsfi 0, 0", 0, 0x92000000, 0x02000000), ("mtfsf 2, f3", 0x00000080, 0x80000000, 0x80000080)):
        (_, _), fpscr, cr = fp_case(cpu, text, 0, 0xFFF8000000000000 | value, 0, fpscr=old)
        n += 1
        if not cpu.clean or fpscr != want or ("." in text and cr != (want >> 28) << 24):
            bad.append("%s (vieux %08x) : %08x cr %08x au lieu de %08x" % (text, old, fpscr, cr, want))
    report("FPSCR : mffs mtfsf mtfsfi mtfsb0/1 mcrfs, Rc", n, bad)

    bad, n = [], 0
    singles = [0, 0x80000000, 0x3F800000, 0xBF800000, 0x00000001, 0x007FFFFF, 0x80000003, 0x00400000, 0x7F7FFFFF,
               0x7F800000, 0xFF800000, 0x7FC00001, 0x7F800001, 0xFF800005, 0x7FFFFFFF, 0x3EAAAAAB, 0x00800000]
    for w in singles:
        want = s2d(w)
        cpu.mem(DATA, w.to_bytes(4, "big") + bytes(4))
        for text, gpr in (("lfs f1, 0(r4)", {4: DATA}), ("lfsx f1, r4, r5", {4: DATA - 8, 5: 8}),
                          ("lfsu f1, 8(r4)", {4: DATA - 8}), ("lfsux f1, r4, r5", {4: DATA - 8, 5: 8})):
            cpu.step(text, gpr=gpr, fpr={1: (MARK, MARK)})
            n += 1
            if not cpu.clean or cpu.fpr(1) != (want, want):
                bad.append("%s %08x : %016x %016x au lieu de %016x" % (text, w, *cpu.fpr(1), want))
    doubles = [s2d(w) for w in singles] + [f2b(x) for x in (0.1, 1e300, -1e-300, 1.0 + 2.0 ** -40, 2.0 ** -127,
                                                              2.0 ** -149, 2.0 ** -150, 3 * 2.0 ** -140, 1e-320)] + [QNAN, SNAN]
    for d in doubles:
        want = d2s(d)
        # Le modèle lui-même : pour un double qui est exactement une simple, les bits de struct (C, sans NaN).
        exact_single = not is_nan(d) and not is_inf(d) and single_bits(b2f(d)) == d
        if exact_single and want != struct.unpack(">I", struct.pack(">f", b2f(d)))[0]:
            bad.append("modèle d2s %016x" % d)
        for text, gpr in (("stfs f1, 0(r4)", {4: DATA}), ("stfsx f1, r4, r5", {4: DATA - 4, 5: 4}),
                          ("stfsu f1, 4(r4)", {4: DATA - 4}), ("stfsux f1, r4, r5", {4: DATA - 4, 5: 4})):
            cpu.mem(DATA, bytes(8))
            cpu.step(text, gpr=gpr, fpr={1: (d, MARK)})
            n += 1
            if not cpu.clean or cpu.read(DATA, 8) != want.to_bytes(4, "big") + bytes(4):
                bad.append("%s %016x : %s au lieu de %08x" % (text, d, cpu.read(DATA, 4).hex(), want))
        cpu.mem(DATA, bytes(8))
        cpu.step("stfiwx f1, r4, r5", gpr={4: DATA, 5: 0}, fpr={1: (d, MARK)})
        n += 1
        if not cpu.clean or cpu.read(DATA, 4) != (d & M).to_bytes(4, "big"):
            bad.append("stfiwx %016x" % d)
    for d in doubles[:6] + [SNAN]:
        cpu.mem(DATA, d.to_bytes(8, "big"))
        for text, gpr in (("lfd f1, 0(r4)", {4: DATA}), ("lfdx f1, r4, r5", {4: DATA, 5: 0}),
                          ("lfdu f1, 16(r4)", {4: DATA - 16}), ("lfdux f1, r4, r5", {4: DATA - 16, 5: 16})):
            cpu.step(text, gpr=gpr, fpr={1: (MARK, MARK)})
            n += 1
            if not cpu.clean or cpu.fpr(1) != (d, MARK):
                bad.append("%s %016x" % (text, d))
        for text, gpr in (("stfd f1, 0(r4)", {4: DATA}), ("stfdx f1, r4, r5", {4: DATA, 5: 0}),
                          ("stfdu f1, 8(r4)", {4: DATA - 8}), ("stfdux f1, r4, r5", {4: DATA - 8, 5: 8})):
            cpu.mem(DATA, bytes(8))
            cpu.step(text, gpr=gpr, fpr={1: (d, MARK)})
            n += 1
            if not cpu.clean or cpu.read(DATA, 8) != d.to_bytes(8, "big"):
                bad.append("%s %016x" % (text, d))
    report("lfs/stfs (dénormales, NaN signalant gardé), lfd/stfd", n, bad)


# ---------------------------------------------------------------- les paires
PS = [f2b(x) for x in (0.0, -0.0, 1.0, -2.0, 0.5, 3.0, 1e30, -1e-30, 3.4028234663852886e38, 0.333333343267, -7.25)]
PS += [INF, NINF, QNAN, SNAN]


def ps_slot(kind, a, b, c):
    """Une case d'une instruction de paires, arrondie en simple."""
    if kind == "add":
        r, f = m_add(a, b)
    elif kind == "sub":
        r, f = m_add(a, b, sub=True)
    elif kind == "mul":
        r, f = m_mul(a, c)
    elif kind == "div":
        r, f = m_div(a, b)
    elif kind == "madd":
        r, f = m_fma(a, c, b, single=True)
    elif kind == "msub":
        r, f = m_fma(a, c, b, minus_b=True, single=True)
    elif kind == "nmadd":
        r, f = m_fma(a, c, b, negate=True, single=True)
    elif kind == "nmsub":
        r, f = m_fma(a, c, b, minus_b=True, negate=True, single=True)
    elif kind == "res":
        r, f = m_res(b)
    return round_single(r), f


def trial_paired(cpu):
    lib, bad, n = cpu.lib, [], 0
    count = 60 if QUICK else 300

    def pick():
        return rng.choice(PS) if rng.random() < 0.4 else f2b(struct.unpack(">f", struct.pack(">f", rng.uniform(-100, 100)))[0])

    slotwise = {"ps_add": ("add", "f1, f2, f3"), "ps_sub": ("sub", "f1, f2, f3"), "ps_mul": ("mul", "f1, f2, f4"),
                "ps_div": ("div", "f1, f2, f3"), "ps_madd": ("madd", "f1, f2, f4, f3"), "ps_msub": ("msub", "f1, f2, f4, f3"),
                "ps_nmadd": ("nmadd", "f1, f2, f4, f3"), "ps_nmsub": ("nmsub", "f1, f2, f4, f3"), "ps_res": ("res", "f1, f3")}
    for name, (kind, operands) in slotwise.items():
        for k in range(count):
            a, b, c = (pick(), pick()), (pick(), pick()), (pick(), pick())
            r0, f0 = ps_slot(kind, a[0], b[0], c[0])
            r1, f1 = ps_slot(kind, a[1], b[1], c[1])
            dot = "." if k % 5 == 0 else ""
            cpu.step("%s%s %s" % (name, dot, operands), fpr={1: (MARK, MARK), 2: a, 3: b, 4: c}, cr=0)
            fpscr = fpscr_after(fpscr_after(0, f0), f1)
            want = (r0, r1, fpscr, ((fpscr >> 28) << 24) if dot else 0)
            got = cpu.fpr(1) + (lib.m_cpu(6), lib.m_cpu(2))
            n += 1
            if not cpu.clean or got != want:
                bad.append("%s a=%s b=%s c=%s : %s au lieu de %s" % (name, a, b, c, ["%x" % v for v in got], ["%x" % v for v in want]))
    for k in range(count):
        a, b, c = (pick(), pick()), (pick(), pick()), (pick(), pick())
        cases = {}
        s, f = ps_slot("add", a[0], b[1], 0)
        cases["ps_sum0 f1, f2, f4, f3"] = (s, c[1], f)
        cases["ps_sum1 f1, f2, f4, f3"] = (c[0], s, f)
        m0, g0 = ps_slot("mul", a[0], 0, c[0])
        m1, g1 = ps_slot("mul", a[1], 0, c[0])
        cases["ps_muls0 f1, f2, f4"] = (m0, m1, g0 | g1)
        m0, g0 = ps_slot("mul", a[0], 0, c[1])
        m1, g1 = ps_slot("mul", a[1], 0, c[1])
        cases["ps_muls1 f1, f2, f4"] = (m0, m1, g0 | g1)
        m0, g0 = ps_slot("madd", a[0], b[0], c[0])
        m1, g1 = ps_slot("madd", a[1], b[1], c[0])
        cases["ps_madds0 f1, f2, f4, f3"] = (m0, m1, g0 | g1)
        m0, g0 = ps_slot("madd", a[0], b[0], c[1])
        m1, g1 = ps_slot("madd", a[1], b[1], c[1])
        cases["ps_madds1 f1, f2, f4, f3"] = (m0, m1, g0 | g1)

        def sel(x, yes, no):
            return yes if not is_nan(x) and b2f(x) >= 0.0 else no
        cases["ps_sel f1, f2, f4, f3"] = (sel(a[0], c[0], b[0]), sel(a[1], c[1], b[1]), 0)
        cases["ps_neg f1, f3"] = (b[0] ^ SIGN, b[1] ^ SIGN, 0)
        cases["ps_abs f1, f3"] = (b[0] & ~SIGN, b[1] & ~SIGN, 0)
        cases["ps_nabs f1, f3"] = (b[0] | SIGN, b[1] | SIGN, 0)
        cases["ps_mr f1, f3"] = (b[0], b[1], 0)
        cases["ps_merge00 f1, f2, f3"] = (a[0], b[0], 0)
        cases["ps_merge01 f1, f2, f3"] = (a[0], b[1], 0)
        cases["ps_merge10 f1, f2, f3"] = (a[1], b[0], 0)
        cases["ps_merge11 f1, f2, f3"] = (a[1], b[1], 0)
        for text, (w0, w1, flags) in cases.items():
            cpu.step(text, fpr={1: (MARK, MARK), 2: a, 3: b, 4: c}, cr=0)
            fpscr = fpscr_after(0, flags)
            got = cpu.fpr(1) + (lib.m_cpu(6),)
            want = (w0, w1, fpscr)
            n += 1
            if not cpu.clean or got != want:
                bad.append("%s a=%s b=%s c=%s : %s au lieu de %s" % (text.split()[0], a, b, c, ["%x" % v for v in got], ["%x" % v for v in want]))
    for k in range(count):
        a, b = (pick(), pick()), (pick(), pick())
        for text, slot, ordered in (("ps_cmpu0", 0, False), ("ps_cmpo0", 0, True), ("ps_cmpu1", 1, False), ("ps_cmpo1", 1, True)):
            crf = rng.randrange(8)
            field, flags = m_compare(a[slot], b[slot], ordered)
            cpu.step("%s cr%d, f2, f3" % (text, crf), fpr={2: a, 3: b}, cr=0)
            want = (set_field(0, crf, field), fpscr_after(field << 12, flags))
            n += 1
            if not cpu.clean or (lib.m_cpu(2), lib.m_cpu(6)) != want:
                bad.append("%s cr%d %s %s : %08x %08x" % (text, crf, a, b, lib.m_cpu(2), lib.m_cpu(6)))
    for k in range(count // 3):
        b = (pick(), pick())
        cpu.step("ps_rsqrte f1, f3", fpr={1: (MARK, MARK), 3: b})
        got = cpu.fpr(1)
        for slot in (0, 1):
            x = b[slot]
            if is_nan(x):
                ok = got[slot] == round_single(x | QUIET)
            elif is_zero(x):
                ok = got[slot] == (x & SIGN) | EXP
            elif x & SIGN:
                ok = got[slot] == DNAN
            elif is_inf(x):
                ok = got[slot] == 0
            else:
                true = 1 / Decimal(b2f(x)).sqrt()
                ok = abs((Decimal(b2f(got[slot])) - true) / true) < Decimal(2) ** -23 and got[slot] == round_single(got[slot])
            n += 1
            if not ok or not cpu.clean:
                bad.append("ps_rsqrte %016x : %016x" % (x, got[slot]))
    report("paires : ps_* (cases, sommes, muls, madds, sel, cmp)", n, bad)


# ---------------------------------------------------------------- fusionnées en simple : un seul arrondi
def tie_case(denormal):
    """Deux simples a et c dont le produit tombe pile au milieu de deux simples voisines (normales, ou dénormales avec
    `denormal`) : (a, c, l'exposant du produit). Un produit impair M x 2^-150 est un milieu dénormal ; un M impair de
    25 bits fois une puissance de 2, un milieu normal."""
    while True:
        m1, m2 = rng.randrange(1 << 11, 1 << 13) | 1, rng.randrange(1 << 11, 1 << 13) | 1
        if denormal and m1 * m2 < 1 << 24:
            total = -150
            break
        if not denormal and (m1 * m2).bit_length() == 25:
            total = rng.randrange(-90, 30)
            break
    ea = total // 2
    a, c = f2b(m1 * 2.0 ** ea), f2b(m2 * 2.0 ** (total - ea))
    if rng.random() < 0.5:
        a ^= SIGN
    return a, c, (m1 * m2).bit_length() - 1 + total


def trial_fused_ties(cpu):
    """fmadds, fmsubs, fnmadds, fnmsubs et les six fusionnées des paires arrondies une seule fois, en simple (le manuel
    du 750CL : « the result is rounded to single-precision »). Arrondir d'abord en double puis en simple ne diffère
    que là où le double tombe pile au milieu de deux simples alors que la valeur exacte n'y est pas : l'exemple de la
    relecture, puis des milieux fabriqués (un produit de deux simples qui tombe sur un milieu, normal ou dénormal),
    plus un reste minuscule de chaque signe, ou rien (une vraie égalité : au pair). Attendu : l'arrondi exact (Fraction)."""
    lib, bad, n = cpu.lib, [], 0
    once, twice = 0x3FF8000020000000, 0x3FF8000000000000
    a, c, b = f2b(1.5625), f2b(1006633 * 2.0 ** -20), f2b(2.0 ** -60)
    exact = Fraction(b2f(a)) * Fraction(b2f(c)) + Fraction(b2f(b))
    if single_of(exact) != once or round_single(f2b(float(exact))) != twice:
        bad.append("modèle : l'exemple de la relecture")
    for text in ("fmadds f1, f2, f4, f3", "fmadds. f1, f2, f4, f3"):
        (p0, p1), fpscr, _ = fp_case(cpu, text, a, b, c)
        n += 1
        if not cpu.clean or (p0, p1, fpscr) != (once, once, 0):
            bad.append("%s de l'exemple : %016x %016x au lieu de %016x" % (text.split()[0], p0, p1, once))
    for text in ("ps_madd f1, f2, f4, f3", "ps_madds0 f1, f2, f4, f3", "ps_madds1 f1, f2, f4, f3"):
        cpu.step(text, fpr={1: (MARK, MARK), 2: (a, a), 3: (b, b), 4: (c, c)})
        n += 1
        if not cpu.clean or cpu.fpr(1) != (once, once):
            bad.append("%s de l'exemple : %016x %016x" % ((text.split()[0],) + cpu.fpr(1)))
    print("  fusion en simple : 1,5625 x 0,96000003814697265625 + 2^-60 = %r une fois arrondi (%r en deux fois)"
          % (b2f(once), b2f(twice)))

    count = 40 if QUICK else 160
    differ = 0
    singles = (("fmadds", False, False), ("fmsubs", True, False), ("fnmadds", False, True), ("fnmsubs", True, True))
    for k in range(count):
        a, c, e = tie_case(k % 4 == 3)
        for b in (0, f2b(2.0 ** (e - 60)), f2b(-(2.0 ** (e - 60))), f2b(2.0 ** (e - 30))):
            for name, minus, negate in singles:
                want, flags = m_fma(a, c, b, minus, negate, single=True)
                exact = Fraction(b2f(a)) * Fraction(b2f(c)) + Fraction(b2f(b ^ SIGN if minus else b))
                if exact and round_single(f2b(float(exact))) != (want ^ SIGN if negate else want):
                    differ += 1
                (p0, p1), fpscr, _ = fp_case(cpu, "%s f1, f2, f4, f3" % name, a, b, c)
                n += 1
                if not cpu.clean or (p0, p1, fpscr) != (want, want, fpscr_after(0, flags)):
                    bad.append("%s a=%016x b=%016x c=%016x : %016x au lieu de %016x" % (name, a, b, c, p0, want))
    # Des milieux faits par l'erreur du produit : a et c doubles (53 bits), b = T - RN(a x c) où T est le milieu de
    # deux simples le plus proche ; a x c + b = T + l'erreur du produit : seul le calcul exact de cette erreur
    # (fusionné) dit de quel côté arrondir.
    for k in range(count // 4):
        a = f2b(1.0 + rng.getrandbits(52) * 2.0 ** -52)
        c = f2b(1.0 + rng.getrandbits(52) * 2.0 ** -52)
        product = Fraction(b2f(a)) * Fraction(b2f(c))
        rounded = Fraction(b2f(a) * b2f(c))
        if product == rounded:
            continue
        unit = Fraction(2) ** ((1 if rounded >= 2 else 0) - 23)
        tie = (rounded // unit) * unit + unit / 2
        for name, minus, negate in singles:
            gap = tie - rounded
            b = f2b(float(-gap if minus else gap))
            want, flags = m_fma(a, c, b, minus, negate, single=True)
            if round_single(f2b(float(product + gap))) != (want ^ SIGN if negate else want):
                differ += 1
            (p0, p1), fpscr, _ = fp_case(cpu, "%s f1, f2, f4, f3" % name, a, b, c)
            n += 1
            if not cpu.clean or (p0, p1, fpscr) != (want, want, fpscr_after(0, flags)):
                bad.append("%s (erreur du produit) a=%016x b=%016x c=%016x : %016x au lieu de %016x" % (
                    name, a, b, c, p0, want))
    paired = {"ps_madd": (False, False, None), "ps_msub": (True, False, None), "ps_nmadd": (False, True, None),
              "ps_nmsub": (True, True, None), "ps_madds0": (False, False, 0), "ps_madds1": (False, False, 1)}
    for k in range(count // 2):
        a0, c0, e0 = tie_case(k % 3 == 2)
        a1, c1, e1 = tie_case(k % 5 == 4)
        b0 = rng.choice((0, f2b(2.0 ** (e0 - 60)), f2b(-(2.0 ** (e0 - 60)))))
        b1 = rng.choice((0, f2b(2.0 ** (e1 - 60)), f2b(-(2.0 ** (e1 - 60)))))
        for name, (minus, negate, scalar) in paired.items():
            cs = (c0, c1) if scalar is None else ((c0, c0) if scalar == 0 else (c1, c1))
            w0, f0 = m_fma(a0, cs[0], b0, minus, negate, single=True)
            w1, f1 = m_fma(a1, cs[1], b1, minus, negate, single=True)
            cpu.step("%s f1, f2, f4, f3" % name, fpr={1: (MARK, MARK), 2: (a0, a1), 3: (b0, b1), 4: (c0, c1)})
            n += 1
            if not cpu.clean or cpu.fpr(1) + (lib.m_cpu(6),) != (w0, w1, fpscr_after(fpscr_after(0, f0), f1)):
                bad.append("%s a=%016x,%016x b=%016x,%016x c=%016x,%016x : %016x %016x au lieu de %016x %016x" % (
                    name, a0, a1, b0, b1, c0, c1, *cpu.fpr(1), w0, w1))
    print("  fusion en simple : %d cas sur des milieux, dont %d où deux arrondis donneraient autre chose" % (n, differ))
    if not differ:
        bad.append("aucun cas où les deux arrondis diffèrent : l'essai ne prouve rien")
    report("fusionnées en simple : un seul arrondi (milieux)", n, bad)


# ---------------------------------------------------------------- FPSCR[NI] : le mode non IEEE
def trial_non_ieee(cpu):
    """FPSCR[NI] (le manuel du 750CL, tableaux 2-24 et 2-25) : un opérande dénormal est pris pour zéro, un résultat
    dénormal avant son arrondi est un zéro de son signe ; « dénormal » d'après la précision de l'instruction (sous
    2^-126 pour les simples et les paires, une dénormale de double pour les autres) ; comparaisons et sélections
    aussi ; les copies (fmr, ps_merge) jamais. Chaque cas avec NI = 1 puis NI = 0 (les dénormales de l'IEEE)."""
    lib, bad, n = cpu.lib, [], 0
    NI = 0x4
    p = lambda k: f2b(2.0 ** k)                     # noqa: E731
    m = lambda k: f2b(-(2.0 ** k))                  # noqa: E731
    keep = MARK ^ M64                               # ps1 que les instructions doubles ne touchent pas
    # (texte, frA, frB, frC, mode d'arrondi, avec NI (ps0, ps1), sans NI (ps0, ps1))
    cases = [
        ("fmuls f1, f2, f4", p(-70), 0, p(-70), 0, (0, 0), (p(-140), p(-140))),
        ("fmuls f1, f2, f4", m(-70), 0, p(-70), 0, (SIGN, SIGN), (m(-140), m(-140))),
        ("fmuls f1, f2, f4", p(-130), 0, p(20), 0, (0, 0), (p(-110), p(-110))),
        ("fadds f1, f2, f3", p(-140), 0, 0, 0, (0, 0), (p(-140), p(-140))),
        ("fadds f1, f2, f3", f2b(1.5), f2b(2.25), 0, 0, (f2b(3.75), f2b(3.75)), (f2b(3.75), f2b(3.75))),
        ("fmadds f1, f2, f4, f3", p(-70), 0, p(-70), 0, (0, 0), (p(-140), p(-140))),
        ("fnmadds f1, f2, f4, f3", p(-70), 0, p(-70), 0, (SIGN, SIGN), (m(-140), m(-140))),
        ("fmul f1, f2, f4", p(-600), 0, p(-450), 0, (0, keep), (p(-1050), keep)),
        ("fadd f1, f2, f3", p(-1074), 0, 0, 0, (0, keep), (p(-1074), keep)),
        ("fmul f1, f2, f4", p(-1060), 0, p(100), 0, (0, keep), (p(-960), keep)),
        ("fmul f1, f2, f4", p(-140), 0, p(20), 0, (p(-120), keep), (p(-120), keep)),
        ("frsp f1, f3", 0, p(-140), 0, 0, (0, 0), (p(-140), p(-140))),
        ("fsel f1, f2, f4, f3", m(-1074), f2b(1.0), f2b(2.0), 0, (f2b(2.0), keep), (f2b(1.0), keep)),
        ("fsel f1, f2, f4, f3", f2b(1.0), f2b(1.0), p(-1074), 0, (0, keep), (p(-1074), keep)),
        ("fctiw f1, f3", 0, p(-1074), 0, 2, (FROM_FPSCR, keep), (FROM_FPSCR | 1, keep)),
        ("fmr f1, f2", p(-1074), 0, 0, 0, (p(-1074), keep), (p(-1074), keep)),
        ("fneg f1, f2", p(-1074), 0, 0, 0, (m(-1074), keep), (m(-1074), keep)),
    ]
    for text, a, b, c, mode, with_ni, without in cases:
        for fpscr, want in ((NI | mode, with_ni), (mode, without)):
            (p0, p1), got_fpscr, _ = fp_case(cpu, text, a, b, c, fpscr=fpscr)
            n += 1
            if not cpu.clean or (p0, p1) != want or got_fpscr != fpscr:
                bad.append("%s NI=%d : %016x %016x fpscr %08x au lieu de %016x %016x" % (
                    text.split()[0], fpscr & NI and 1, p0, p1, got_fpscr, *want))
    # fres d'un opérande sous 2^-126 : pris pour zéro, l'infini et ZX ; sans NI : 2^130, l'infini sans ZX.
    for fpscr, flags in ((NI, ZX), (0, 0)):
        (p0, p1), got, _ = fp_case(cpu, "fres f1, f3", 0, p(-130), 0, fpscr=fpscr)
        n += 1
        if (p0, p1, got) != (INF, INF, fpscr_after(fpscr, flags)):
            bad.append("fres NI=%d : %016x fpscr %08x" % (fpscr and 1, p0, got))
    # fcmpu : une dénormale contre zéro, égale avec NI (CR 2), plus grande sans (4).
    for fpscr, field in ((NI, 2), (0, 4)):
        (_, _), got, cr = fp_case(cpu, "fcmpu cr0, f2, f3", p(-1074), 0, 0, fpscr=fpscr)
        n += 1
        if (cr >> 28, got) != (field, fpscr | (field << 12)):
            bad.append("fcmpu NI=%d : cr %08x fpscr %08x" % (fpscr and 1, cr, got))
    # Les paires : ps_mul, ps_sum0 (la copie de frC aussi), ps_cmpu0, ps_sel ; ps_merge00 copie.
    pairs = [
        ("ps_mul f1, f2, f4", (p(-70), p(-60)), (0, 0), (p(-70), p(-60)), (0, p(-120)), (p(-140), p(-120))),
        ("ps_sum0 f1, f2, f4, f3", (p(-140), 0), (0, 0), (0, p(-130)), (0, 0), (p(-140), p(-130))),
        ("ps_sel f1, f2, f4, f3", (m(-140), f2b(1.0)), (f2b(1.0), f2b(3.0)), (f2b(2.0), p(-130)), (f2b(2.0), 0),
         (f2b(1.0), p(-130))),
        ("ps_merge00 f1, f2, f3", (p(-140), 0), (p(-130), 0), (0, 0), (p(-140), p(-130)), (p(-140), p(-130))),
        ("ps_madd f1, f2, f4, f3", (p(-70), p(-60)), (0, 0), (p(-70), p(-60)), (0, p(-120)), (p(-140), p(-120))),
    ]
    for text, a, b, c, with_ni, without in pairs:
        for fpscr, want in ((NI, with_ni), (0, without)):
            cpu.step(text, fpr={1: (MARK, MARK), 2: a, 3: b, 4: c}, fpscr=fpscr)
            n += 1
            if not cpu.clean or cpu.fpr(1) != want or lib.m_cpu(6) != fpscr:
                bad.append("%s NI=%d : %016x %016x au lieu de %016x %016x" % (
                    text.split()[0], fpscr and 1, *cpu.fpr(1), *want))
    for fpscr, field in ((NI, 2), (0, 4)):
        cpu.step("ps_cmpu0 cr0, f2, f3", fpr={2: (p(-140), 0), 3: (0, 0)}, fpscr=fpscr, cr=0)
        n += 1
        if lib.m_cpu(2) >> 28 != field:
            bad.append("ps_cmpu0 NI=%d : cr %08x" % (fpscr and 1, lib.m_cpu(2)))
    report("FPSCR[NI] : dénormales prises pour zéro", n, bad)


# ---------------------------------------------------------------- chargements quantifiés
RANGES = {4: (0, 255), 5: (0, 65535), 6: (-128, 127), 7: (-32768, 32767)}


def q_size(t):
    return 4 if t < 4 else 2 if t & 1 else 1


def q_load(t, scale, raw):
    if t < 4:
        return s2d(raw)
    v = {4: raw & 0xFF, 5: raw & 0xFFFF, 6: (raw & 0xFF) - ((raw & 0x80) << 1), 7: (raw & 0xFFFF) - ((raw & 0x8000) << 1)}[t]
    return f2b(v * 2.0 ** (-scale))


def q_store(t, scale, bits):
    """Le manuel du 750CL (la quantification des rangements de paires) : tronqué vers 0, borné au type ; +Inf et un NaN
    de bit de signe 0 donnent la plus grande valeur, -Inf et un NaN de bit de signe 1 la plus petite."""
    if t < 4:
        return d2s(bits)
    lo, hi = RANGES[t]
    if is_nan(bits):
        k = lo if bits & SIGN else hi
    else:
        v = b2f(bits) * 2.0 ** scale
        k = hi if v >= hi else lo if v <= lo else int(v)
    return k & ((1 << (8 * q_size(t))) - 1)


def gqr(ld_type, ld_scale, st_type, st_scale):
    return ((ld_scale & 0x3F) << 24) | (ld_type << 16) | ((st_scale & 0x3F) << 8) | st_type


def trial_quantized(cpu):
    lib, bad, n = cpu.lib, [], 0
    scales = [-32, -1, 0, 1, 31, 5, -7]
    for t in (0, 1, 4, 5, 6, 7):
        size = q_size(t)
        for scale in scales:
            lib.m_set_spr(SPR_GQR0 + 3, gqr(t, scale, 0, 0))
            for _ in range(4 if QUICK else 12):
                raw = bytes(rng.getrandbits(8) for _ in range(16))
                if t < 4:
                    raw = struct.pack(">II", *[rng.choice([0x3F800000, 0x7F800001, 0x00000005, 0xC0490FDB, 0x7FC00000,
                                                            rng.getrandbits(32)]) for _ in range(2)]) + raw[8:]
                cpu.mem(DATA, raw)
                x0 = int.from_bytes(raw[4:4 + size], "big")
                x1 = int.from_bytes(raw[4 + size:4 + 2 * size], "big")
                for text, gpr, w, ra_after in (
                        ("psq_l f1, 4(r4), 0, 3", {4: DATA}, 0, DATA), ("psq_l f1, 4(r4), 1, 3", {4: DATA}, 1, DATA),
                        ("psq_lu f1, 4(r4), 0, 3", {4: DATA}, 0, DATA + 4), ("psq_lu f1, 4(r4), 1, 3", {4: DATA}, 1, DATA + 4),
                        ("psq_lx f1, r4, r5, 0, 3", {4: DATA, 5: 4}, 0, DATA), ("psq_lx f1, r4, r5, 1, 3", {4: DATA, 5: 4}, 1, DATA),
                        ("psq_lux f1, r4, r5, 0, 3", {4: DATA, 5: 4}, 0, DATA + 4), ("psq_lux f1, r4, r5, 1, 3", {4: DATA, 5: 4}, 1, DATA + 4),
                        ("psq_l f1, -4(r4), 0, 3", {4: DATA + 8}, 0, DATA + 8)):
                    cpu.step(text, gpr=gpr, fpr={1: (MARK, MARK)})
                    want = (q_load(t, scale, x0), ONE if w else q_load(t, scale, x1))
                    n += 1
                    if not cpu.clean or cpu.fpr(1) != want or lib.m_gpr(4) != ra_after:
                        bad.append("%s type %d échelle %d %s : %016x %016x au lieu de %016x %016x" % (
                            text, t, scale, raw[4:12].hex(), *cpu.fpr(1), *want))
    report("psq_l, psq_lu, psq_lx, psq_lux (types, échelles, W)", n, bad)

    bad, n = [], 0
    values = [0.0, -0.0, 1.0, -1.0, 2.7, -2.7, 127.5, 128.0, 255.9, 256.0, -128.5, -129.0, 32767.9, 32768.0, -32768.9,
              65535.5, 65536.0, 1e10, -1e10, 0.3, 1e-10, 3.4028234663852886e38]
    vbits = [f2b(x) for x in values] + [QNAN, SNAN, INF, NINF, NQNAN, NSNAN]
    for t in (0, 4, 5, 6, 7):
        size = q_size(t)
        for scale in scales:
            lib.m_set_spr(SPR_GQR0 + 5, gqr(0, 0, t, scale))
            for k in range(len(vbits) if not QUICK else 6):
                p = (vbits[k], vbits[(k * 7 + 3) % len(vbits)])
                for text, gpr, w, ra_after, at in (
                        ("psq_st f1, 4(r4), 0, 5", {4: DATA}, 0, DATA, 4), ("psq_st f1, 4(r4), 1, 5", {4: DATA}, 1, DATA, 4),
                        ("psq_stu f1, 4(r4), 0, 5", {4: DATA}, 0, DATA + 4, 4), ("psq_stu f1, 4(r4), 1, 5", {4: DATA}, 1, DATA + 4, 4),
                        ("psq_stx f1, r4, r5, 0, 5", {4: DATA, 5: 6}, 0, DATA, 6), ("psq_stx f1, r4, r5, 1, 5", {4: DATA, 5: 6}, 1, DATA, 6),
                        ("psq_stux f1, r4, r5, 0, 5", {4: DATA, 5: 6}, 0, DATA + 6, 6),
                        ("psq_stux f1, r4, r5, 1, 5", {4: DATA, 5: 6}, 1, DATA + 6, 6)):
                    cpu.mem(DATA, bytes([0xEE]) * 24)
                    cpu.step(text, gpr=gpr, fpr={1: p})
                    field = q_store(t, scale, p[0]).to_bytes(size, "big")
                    if not w:
                        field += q_store(t, scale, p[1]).to_bytes(size, "big")
                    want = bytes([0xEE]) * at + field + bytes([0xEE]) * (24 - at - len(field))
                    n += 1
                    if not cpu.clean or cpu.read(DATA, 24) != want or lib.m_gpr(4) != ra_after:
                        bad.append("%s type %d échelle %d %r : %s au lieu de %s" % (
                            text, t, scale, [b2f(x) if not is_nan(x) else "NaN" for x in p], cpu.read(DATA, 24)[at:at + 8].hex(),
                            field.hex()))
    # Les cas du manuel, écrits à la main : un NaN se range comme l'infini de son signe.
    for t, pair, want in ((4, (0x7FF8000000000000, 0x7FF8000000000000), "ffff"),
                          (7, (0x7FF8000000000000, 0x7FF8000000000000), "7fff7fff"),
                          (6, (0xFFF8000000000000, 0xFFF0000000000001), "8080"),
                          (5, (0xFFF8000000000000, 0x7FF0000000000001), "0000ffff"),
                          (4, (INF, NINF), "ff00")):
        lib.m_set_spr(SPR_GQR0 + 5, gqr(0, 0, t, 0))
        cpu.mem(DATA, bytes([0xEE]) * 8)
        cpu.step("psq_st f1, 0(r4), 0, 5", gpr={4: DATA}, fpr={1: pair})
        n += 1
        got = cpu.read(DATA, len(want) // 2).hex()
        if not cpu.clean or got != want:
            bad.append("psq_st type %d %016x %016x : %s au lieu de %s" % (t, pair[0], pair[1], got, want))
    report("psq_st, psq_stu, psq_stx, psq_stux (saturation, troncature, NaN)", n, bad)


# ---------------------------------------------------------------- exceptions
def image(parts):
    """{adresse: source} : une image depuis 0 (mode réel), assemblée d'un seul tenant par ppc.py."""
    source = []
    for at in sorted(parts):
        source += [".org 0x%x" % at, parts[at]]
    return ppc.assemble("\n".join(source), origin=0)


def start_image(lib, prog, entry, msr, gpr=None, ipl=False, spr=None, dec=0x7FFFFFFF):
    """Une machine neuve, l'image chargée depuis 0, le processeur à `entry`. DEC est mis loin (sinon, à 0 après
    la mise sous tension, il passe sous zéro au premier pas et son exception attendrait MSR[EE])."""
    lib.m_start()
    lib.m_set_spr(SPR_DEC, dec)
    if ipl:
        lib.m_ipl()
    lib.m_load(0, bytes(prog.code), len(prog.code))
    for i, v in (gpr or {}).items():
        lib.m_set_gpr(i, v & M)
    for i, v in (spr or {}).items():
        lib.m_set_spr(i, v & M)
    lib.m_go(entry, msr)


RECORD = """
    mfsrr0 r20
    mfsrr1 r21
    mfdar r22
    mfdsisr r23
"""


def trial_exceptions(cpu):
    lib, bad, n = cpu.lib, [], 0
    sym = lambda p, s: p.symbols[s]                 # noqa: E731

    # sc puis rfi : SRR0 = l'instruction suivante, retour au bon endroit.
    prog = image({0xC00: RECORD + "rfi", 0x3000: "main:\n li r3, 1\n sc\nafter:\n li r4, 2\n hostcall 0"})
    start_image(lib, prog, 0x3000, MSR_FP | MSR_RI)
    stopped = run_until(lib, 100)
    n += 1
    if (stopped, lib.m_gpr(4), lib.m_gpr(20), lib.m_gpr(21) & 0xFFFF, lib.m_cpu(15), lib.m_cpu(1)) != \
            (1, 2, sym(prog, "after"), MSR_FP | MSR_RI, 0xC00, MSR_FP | MSR_RI):
        bad.append("sc/rfi : r4=%d srr0=%08x srr1=%08x" % (lib.m_gpr(4), lib.m_gpr(20), lib.m_gpr(21)))

    # Instruction interdite, privilégiée en mode problème, trap : 0x700 et SRR1 ; le gestionnaire saute l'instruction.
    skip = RECORD + "addi r20, r20, 4\n mtsrr0 r20\n addi r30, r30, 1\n rfi"
    for words, msr, gpr, why in (
            # mots interdits : 0 ; fsqrt et fsqrts (absentes du Gekko) ; des codes étendus vides des opcodes 31, 19,
            # 4, 59, 63 ; mulhw avec OE ; mftb d'un autre numéro que 268/269 ; les opcodes primaires vides
            ([0x00000000], MSR_FP, {}, 0x00080000), ([0xFC20102C], MSR_FP, {}, 0x00080000),
            ([0xEC20102C], MSR_FP, {}, 0x00080000), ([0x7C000002], MSR_FP, {}, 0x00080000),
            ([0x4C000002], MSR_FP, {}, 0x00080000), ([0x10000012], MSR_FP, {}, 0x00080000),
            ([0x1000002C], MSR_FP, {}, 0x00080000), ([0xEC00002E], MSR_FP, {}, 0x00080000),
            ([0xFC000010], MSR_FP, {}, 0x00080000), ([0x7C640496], MSR_FP, {}, 0x00080000),
            ([0x7C6E42E6], MSR_FP, {}, 0x00080000), ([0x08000000], MSR_FP, {}, 0x00080000),
            ([0x14000000], MSR_FP, {}, 0x00080000), ([0x58000000], MSR_FP, {}, 0x00080000),
            ([0xE8000000], MSR_FP, {}, 0x00080000), ([0xF8000000], MSR_FP, {}, 0x00080000),
            ([0x44000000], MSR_FP, {}, 0x00080000),
            ([ppc.encode("mfmsr r3")], MSR_FP | MSR_PR, {}, 0x00040000),
            ([ppc.encode("mtmsr r3")], MSR_FP | MSR_PR, {}, 0x00040000), ([ppc.encode("rfi")], MSR_FP | MSR_PR, {}, 0x00040000),
            ([ppc.encode("mtsrr0 r3")], MSR_FP | MSR_PR, {}, 0x00040000), ([ppc.encode("mfspr r3, 1008")], MSR_FP | MSR_PR, {}, 0x00040000),
            ([ppc.encode("mtsr 3, r3")], MSR_FP | MSR_PR, {}, 0x00040000), ([ppc.encode("tlbie r3")], MSR_FP | MSR_PR, {}, 0x00040000),
            ([ppc.encode("dcbi r3, r4")], MSR_FP | MSR_PR, {}, 0x00040000),
            ([ppc.encode("twi 4, r3, 5")], MSR_FP, {3: 5}, 0x00020000), ([ppc.encode("tw 31, r0, r0")], MSR_FP, {}, 0x00020000),
            ([ppc.encode("twi 16, r3, 0")], MSR_FP, {3: M}, 0x00020000), ([ppc.encode("twi 2, r3, 0")], MSR_FP, {3: 0}, 0),
            ([ppc.encode("tw 1, r3, r4")], MSR_FP, {3: M, 4: 1}, 0x00020000), ([ppc.encode("tw 8, r3, r4")], MSR_FP, {3: M, 4: 1}, 0),
            ([ppc.encode("mflr r3")], MSR_FP | MSR_PR, {}, 0), ([ppc.encode("mftb r3")], MSR_FP | MSR_PR, {}, 0),
            ([ppc.encode("mfspr r3, 936")], MSR_FP | MSR_PR, {}, 0), ([ppc.encode("mtxer r3")], MSR_FP | MSR_PR, {}, 0)):
        prog = image({0x700: skip, 0x3000: "\n".join(".long 0x%08x" % w for w in words) + "\nhostcall 0"})
        start_image(lib, prog, 0x3000, msr, gpr={**gpr, 30: 0})
        stopped = run_until(lib, 100)
        taken = lib.m_gpr(30)
        n += 1
        if not stopped or taken != (1 if why else 0) or (why and (lib.m_gpr(21) & 0x001F0000) != why) \
                or (why and lib.m_gpr(21) & 0xFFFF != msr):
            bad.append("%08x msr=%04x : prise %d srr1=%08x" % (words[0], msr, taken, lib.m_gpr(21)))

    # Un appel à l'hôte refusé : une instruction interdite.
    prog = image({0x700: skip, 0x3000: "hostcall 5\n li r31, 77\nwait:\n b wait"})
    start_image(lib, prog, 0x3000, MSR_FP, gpr={30: 0, 31: 0})
    lib.m_set_cpu(18, 0)
    lib.m_run(50)
    n += 1
    if (lib.m_gpr(30), lib.m_gpr(31), lib.m_gpr(21) & 0x001F0000, lib.m_cpu(7)) != (1, 77, 0x00080000, 0):
        bad.append("hostcall refusé : r30=%d r31=%d srr1=%08x" % (lib.m_gpr(30), lib.m_gpr(31), lib.m_gpr(21)))
    lib.m_set_cpu(18, 1)

    # La virgule indisponible : 0x800, le gestionnaire allume MSR[FP] et rend la main : l'instruction repart.
    fpu = RECORD + "ori r21, r21, 0x2000\n mtsrr1 r21\n addi r30, r30, 1\n rfi"
    for text in ("lfd f1, 0(r4)", "fadd f1, f2, f3", "ps_add f1, f2, f3", "psq_l f1, 0(r4), 0, 0", "mffs f1", "stfiwx f1, 0, r4",
                 "fmadds f1, f2, f3, f4", "lfsux f1, r4, r5"):
        prog = image({0x800: fpu, 0x3000: "main:\n %s\nback:\n hostcall 0" % text})
        start_image(lib, prog, 0x3000, MSR_RI, gpr={4: DATA, 5: 0, 30: 0})
        lib.m_load(DATA, f2b(2.5).to_bytes(8, "big"), 8)
        stopped = run_until(lib, 100)
        n += 1
        if (stopped, lib.m_gpr(30), lib.m_gpr(20), lib.m_cpu(1) & MSR_FP) != (1, 1, 0x3000, MSR_FP):
            bad.append("%s : r30=%d srr0=%08x" % (text, lib.m_gpr(30), lib.m_gpr(20)))
    prog = image({0x800: fpu, 0x3000: "dcbz_l r4, r5\n hostcall 0"})
    start_image(lib, prog, 0x3000, MSR_RI, gpr={4: DATA, 5: 0, 30: 0})
    run_until(lib, 100)
    n += 1
    if lib.m_gpr(30) != 0:
        bad.append("dcbz_l a demandé la virgule")

    # Le décompteur : MSR[EE], DEC = 10 posé au cycle 1 : pris au cycle 132 (11 pas de 12 cycles), avant l'instruction
    # qui serait venue (SRR0, r4 = 65 tours) ; son gestionnaire fait 4 instructions puis hostcall : arrêt au cycle 137.
    for slices in (1000, 7):
        prog = image({0x900: RECORD + "hostcall 9", 0x3000: "li r3, 10\n mtdec r3\nloop:\n addi r4, r4, 1\n b loop"})
        start_image(lib, prog, 0x3000, MSR_FP | MSR_EE, gpr={4: 0})
        stopped = run_until(lib, 2000, slices)
        n += 1
        got = (stopped, lib.m_cpu(8), lib.m_cpu(10), lib.m_gpr(4), lib.m_gpr(20), lib.m_cpu(15), lib.m_cpu(13))
        want = (1, 9, 137, 65, 0x3008, 0x900, M)
        if got != want:
            bad.append("décompteur (tranches de %d) : %s au lieu de %s" % (slices, got, want))
    # MSR[EE] éteint : il attend ; mtmsr l'allume : pris juste après.
    prog = image({0x900: RECORD + "hostcall 9", 0x3000: "li r3, 5\n mtdec r3\n li r5, 200\n mtctr r5\nw:\n bdnz w\n mtmsr r6\nafter:\n hostcall 0"})
    start_image(lib, prog, 0x3000, MSR_FP, gpr={6: MSR_FP | MSR_EE})
    stopped = run_until(lib, 5000)
    n += 1
    if (stopped, lib.m_cpu(8), lib.m_gpr(20), lib.m_cpu(19)) != (1, 9, sym(prog, "after"), 0):
        bad.append("décompteur en attente : arrêt %d srr0=%08x" % (lib.m_cpu(8), lib.m_gpr(20)))
    # mtdec qui fait passer le bit 0 de DEC de 0 à 1 : l'écriture elle-même demande l'exception (l'architecture
    # PowerPC) ; avec MSR[EE], prise avant l'instruction suivante (SRR0 = mtdec + 4).
    prog = image({0x900: RECORD + "hostcall 9", 0x3000: "li r3, -1\n mtdec r3\nafter:\n li r4, 7\n hostcall 0"})
    start_image(lib, prog, 0x3000, MSR_FP | MSR_EE, gpr={4: 0}, dec=0x7FFFFFF0)
    stopped = run_until(lib, 100)
    n += 1
    got = (stopped, lib.m_cpu(8), lib.m_gpr(20), lib.m_gpr(4), lib.m_cpu(15), lib.m_cpu(19))
    if got != (1, 9, sym(prog, "after"), 0, 0x900, 0):
        bad.append("mtdec -1 (EE) : %s au lieu de srr0=%08x avant li r4" % (got, sym(prog, "after")))
    # Sans MSR[EE], la demande attend ; mtmsr l'allume : prise juste après.
    prog = image({0x900: RECORD + "hostcall 9", 0x3000: "li r3, -1\n mtdec r3\n li r4, 5\n mtmsr r6\nafter:\n hostcall 0"})
    start_image(lib, prog, 0x3000, MSR_FP, gpr={4: 0, 6: MSR_FP | MSR_EE}, dec=0x7FFFFFF0)
    stopped = run_until(lib, 100)
    n += 1
    if (stopped, lib.m_cpu(8), lib.m_gpr(20), lib.m_gpr(4)) != (1, 9, sym(prog, "after"), 5):
        bad.append("mtdec -1 puis mtmsr : arrêt %d srr0=%08x r4=%d" % (lib.m_cpu(8), lib.m_gpr(20), lib.m_gpr(4)))
    # DEC déjà négatif : y écrire 0x80000000 ne demande rien, une valeur positive non plus.
    prog = image({0x900: RECORD + "hostcall 9", 0x3000: "lis r3, 0x8000\n mtdec r3\n li r3, 100\n mtdec r3\n hostcall 0"})
    start_image(lib, prog, 0x3000, MSR_FP | MSR_EE, dec=0xFFFFFF00)
    stopped = run_until(lib, 100)
    n += 1
    if (stopped, lib.m_cpu(8), lib.m_cpu(14), lib.m_cpu(19)) != (1, 0, 0, 0):
        bad.append("mtdec sans passage de 0 à 1 : arrêt %d, %d exceptions" % (lib.m_cpu(8), lib.m_cpu(14)))

    # L'interruption externe (m_irq) : prise au début de la course, avant l'instruction pas encore faite.
    prog = image({0x500: RECORD + "hostcall 5", 0x3000: "loop:\n addi r4, r4, 1\n b loop"})
    start_image(lib, prog, 0x3000, MSR_FP | MSR_EE, gpr={4: 0})
    lib.m_irq(0)
    lib.m_run(101)
    pc = lib.m_cpu(0)
    lib.m_irq(1)
    run_until(lib, 100)
    lib.m_irq(0)
    n += 1
    if (lib.m_cpu(8), lib.m_gpr(20), lib.m_gpr(4), lib.m_cpu(15)) != (5, pc, 51, 0x500):
        bad.append("externe : srr0=%08x (au lieu de %08x) r4=%d" % (lib.m_gpr(20), pc, lib.m_gpr(4)))
    prog = image({0x500: RECORD + "hostcall 5", 0x3000: "li r4, 1\n li r4, 2\n mtmsr r6\nafter:\n li r4, 3\n hostcall 0"})
    start_image(lib, prog, 0x3000, MSR_FP, gpr={6: MSR_FP | MSR_EE})
    lib.m_irq(1)
    run_until(lib, 100)
    lib.m_irq(0)
    n += 1
    if (lib.m_cpu(8), lib.m_gpr(20), lib.m_gpr(4)) != (5, sym(prog, "after"), 2):
        bad.append("externe après mtmsr : srr0=%08x r4=%d" % (lib.m_gpr(20), lib.m_gpr(4)))

    # La réservation est perdue à une exception.
    prog = image({0xC00: "rfi", 0x3000: "lwarx r3, 0, r4\n sc\n stwcx. r3, 0, r4\n mfcr r5\n hostcall 0"})
    start_image(lib, prog, 0x3000, MSR_FP, gpr={4: DATA})
    run_until(lib, 100)
    n += 1
    if lib.m_gpr(5) & 0x20000000:
        bad.append("réservation gardée après sc")
    report("exceptions : sc, interdite, privilégiée, trap, FP, DEC, externe", n, bad)


def trial_translation(cpu):
    lib, bad, n = cpu.lib, [], 0
    dsi = RECORD + "addi r20, r20, 4\n mtsrr0 r20\n addi r30, r30, 1\n rfi"
    isi = RECORD + "hostcall 4"

    # Le mode réel ; les BAT de l'IPL.
    lib.m_start()
    lib.m_go(0x3000, 0)
    n += 1
    if lib.m_translate(0x12345678, 1) != 0x12345678 or lib.m_translate(0x9ABCDEF0, 0) != 0x9ABCDEF0:
        bad.append("mode réel")
    lib.m_ipl()
    for ea, data, want in ((0x80001234, 1, 0x1234), (0xC0001234, 1, 0x1234), (0x81234567, 0, 0x01234567),
                           (0x8FFFFFFC, 1, 0x0FFFFFFC), (0xC0001234, 0, M), (0x00001234, 1, M), (0x90000000, 1, M)):
        n += 1
        if lib.m_translate(ea, data) != want:
            bad.append("BAT de l'IPL : %08x (%d) -> %08x au lieu de %08x" % (ea, data, lib.m_translate(ea, data), want))
    # Un programme ordinaire sous les BAT de l'IPL, et 0xC... (non caché) qui voit la même mémoire.
    prog = ppc.assemble("lis r4, 0x8001\n li r3, 0x77\n stw r3, 0x10(r4)\n lis r5, 0xC001\n lwz r6, 0x10(r5)\n hostcall 0",
                        origin=0x80003100)
    lib.m_load(0x3100, bytes(prog.code), len(prog.code))
    lib.m_go(0x80003100, IPL_MSR)
    run_until(lib, 100)
    n += 1
    if (lib.m_gpr(6), lib.m_cpu(0)) != (0x77, 0x80003100 + len(prog.code)):
        bad.append("programme sous les BAT de l'IPL : r6=%x" % lib.m_gpr(6))

    # Un BAT de 128 Kio (DBAT2 : 0x40000000 -> 0x00100000) ; à cheval sur deux pages ; sur sa fin ; protections.
    def bat_world(pp=2, upper_bits=2):
        prog = image({0x300: dsi, 0x400: isi, 0x3000: "main:\n .long 0\n hostcall 0"})
        start_image(lib, prog, 0x3000, IPL_MSR, ipl=True, gpr={30: 0},
                    spr={SPR_DBAT0U + 4: 0x40000000 | upper_bits, SPR_DBAT0U + 5: 0x00100000 | pp})
        return prog

    def one(text, gpr, msr=IPL_MSR):
        lib.m_load(0x3000, ppc.encode(text, 0x80003000).to_bytes(4, "big"), 4)
        for i, v in gpr.items():
            lib.m_set_gpr(i, v & M)
        lib.m_set_gpr(30, 0)
        lib.m_go(0x80003000, msr)
        return run_until(lib, 20)

    bat_world()
    n += 1
    if lib.m_translate(0x40001234, 1) != 0x00101234 or lib.m_translate(0x40021234, 1) != M or lib.m_translate(0x40001234, 0) != M:
        bad.append("BAT de 128 Kio : traduction")
    pattern = bytes(range(256)) * 32
    lib.m_load(0x100F00, pattern[:0x200], 0x200)
    for ea, size in ((0x40000F00, 4), (0x40000FFE, 4), (0x40000FFF, 2), (0x40000FFD, 8)):
        text = {2: "lhz r3, 0(r4)", 4: "lwz r3, 0(r4)", 8: "lfd f1, 0(r4)"}[size]
        one(text, {4: ea, 3: 0})
        off = ea - 0x40000F00
        want = int.from_bytes(pattern[off:off + size], "big")
        got = lib.m_fpr(1, 0) if size == 8 else lib.m_gpr(3)
        n += 1
        if got != want or lib.m_gpr(30):
            bad.append("%s à %08x : %x au lieu de %x" % (text, ea, got, want))
    one("stw r3, 0(r4)", {4: 0x40000FFE, 3: 0xA1B2C3D4})
    buf = ctypes.create_string_buffer(8)
    lib.m_save(0x100FFC, buf, 8)
    n += 1
    if buf.raw[2:6] != bytes.fromhex("a1b2c3d4"):
        bad.append("stw à cheval : %s" % buf.raw.hex())
    one("lwz r3, 0(r4)", {4: 0x4001FFFE, 3: 0x5555})                 # la fin du BAT : la page suivante manque
    n += 1
    if (lib.m_gpr(30), lib.m_gpr(22), lib.m_gpr(23), lib.m_gpr(3)) != (1, 0x40020000, 0x40000000, 0x5555):
        bad.append("lwz sur la fin du BAT : dar=%08x dsisr=%08x r3=%x" % (lib.m_gpr(22), lib.m_gpr(23), lib.m_gpr(3)))
    one("stwu r3, 0x10(r4)", {4: 0x50000000, 3: 1})                  # rien ne traduit : DSI, rA inchangé
    n += 1
    if (lib.m_gpr(30), lib.m_gpr(22), lib.m_gpr(23), lib.m_gpr(4)) != (1, 0x50000010, 0x42000000, 0x50000000):
        bad.append("stwu sans traduction : dar=%08x dsisr=%08x r4=%08x" % (lib.m_gpr(22), lib.m_gpr(23), lib.m_gpr(4)))
    bat_world(pp=1)
    one("lwz r3, 0(r4)", {4: 0x40000000})
    one("stw r3, 0(r4)", {4: 0x40000004})
    n += 1
    if (lib.m_gpr(30), lib.m_gpr(23), lib.m_gpr(22)) != (1, 0x0A000000, 0x40000004):
        bad.append("BAT en lecture seule : dsisr=%08x" % lib.m_gpr(23))
    bat_world(pp=0)
    one("lbz r3, 0(r4)", {4: 0x40000003})
    n += 1
    if (lib.m_gpr(30), lib.m_gpr(23), lib.m_gpr(22)) != (1, 0x08000000, 0x40000003):
        bad.append("BAT sans accès : dsisr=%08x" % lib.m_gpr(23))
    bat_world(upper_bits=1)                                          # Vp seul : invisible en superviseur
    one("lwz r3, 0(r4)", {4: 0x40000000})
    n += 1
    if (lib.m_gpr(30), lib.m_gpr(23)) != (1, 0x40000000):
        bad.append("BAT Vp seul : dsisr=%08x" % lib.m_gpr(23))
    # ISI : un saut là où rien ne traduit les instructions.
    bat_world()
    lib.m_load(0x3000, ppc.encode("mtctr r4", 0x80003000).to_bytes(4, "big") + ppc.encode("bctr", 0x80003004).to_bytes(4, "big"), 8)
    lib.m_set_gpr(4, 0x40000000)                                     # un DBAT seulement : pas d'instructions
    lib.m_go(0x80003000, IPL_MSR)
    run_until(lib, 20)
    n += 1
    if (lib.m_cpu(8), lib.m_gpr(20), lib.m_gpr(21) & 0x40000000, lib.m_cpu(15)) != (4, 0x40000000, 0x40000000, 0x400):
        bad.append("ISI : srr0=%08x srr1=%08x" % (lib.m_gpr(20), lib.m_gpr(21)))
    report("traduction : mode réel, BAT (IPL, 128 Kio), DSI, ISI", n, bad)

    # La table des pages : SDR1 = 0x00200000 (64 Kio), SR5 = VSID 0x123 ; 0x50003000 -> 0x00345000 (premier hachage),
    # 0x50005000 -> 0x00346000 (second hachage) ; R puis C posés ; 0x50004000 manque ; tlbie.
    bad, n = [], 0
    sdr1, vsid = 0x00200000, 0x123

    def pteg(ea, secondary):
        page = (ea >> 12) & 0xFFFF
        h = (vsid & 0x7FFFF) ^ page
        if secondary:
            h = ~h & 0x7FFFF
        return (sdr1 & 0xFFFF0000) | ((((h >> 10) & 0x1FF) & (sdr1 & 0x1FF)) << 16) | ((h & 0x3FF) << 6)

    def pte_words(ea, rpn, secondary, pp=2):
        api = ((ea >> 12) & 0xFFFF) >> 10
        return (0x80000000 | (vsid << 7) | (0x40 if secondary else 0) | api), (rpn | pp)

    def page_world(ks=0, pp=2):
        prog = image({0x300: dsi, 0x400: isi, 0x3000: "main:\n .long 0\n hostcall 0"})
        start_image(lib, prog, 0x3000, IPL_MSR, ipl=True, spr={SPR_SDR1: sdr1})
        lib.m_set_cpu(20 + 5, vsid | (0x40000000 if ks else 0))
        for ea, rpn, sec, slot in ((0x50003000, 0x00345000, False, 3), (0x50005000, 0x00346000, True, 6)):
            w0, w1 = pte_words(ea, rpn, sec, pp)
            at = pteg(ea, sec) + 8 * slot
            lib.m_load(at, w0.to_bytes(4, "big") + w1.to_bytes(4, "big"), 8)
        lib.m_load(0x00345000, bytes(range(16)) * 8, 128)
        lib.m_load(0x00346000, bytes(range(100, 116)) * 8, 128)
        lib.m_go(0x80003000, IPL_MSR)

    def word_at(address):
        buf = ctypes.create_string_buffer(4)
        lib.m_save(address, buf, 4)
        return int.from_bytes(buf.raw, "big")

    page_world()
    n += 1
    if lib.m_translate(0x50003010, 1) != 0x00345010 or lib.m_translate(0x50005ABC, 1) != 0x00346ABC or lib.m_translate(0x50004000, 1) != M:
        bad.append("table des pages : traduction %08x %08x" % (lib.m_translate(0x50003010, 1), lib.m_translate(0x50005ABC, 1)))
    w1_at = pteg(0x50003000, False) + 8 * 3 + 4
    n += 1
    if word_at(w1_at) != 0x00345002:
        bad.append("gc_cpu_translate a touché R/C")
    one("lwz r3, 0x10(r4)", {4: 0x50003000})
    n += 1
    if (lib.m_gpr(3), lib.m_gpr(30), word_at(w1_at)) != (0x00010203, 0, 0x00345102):
        bad.append("lecture par la table : r3=%08x pte=%08x" % (lib.m_gpr(3), word_at(w1_at)))
    one("stw r3, 0x20(r4)", {4: 0x50003000, 3: 0xDEADBEEF})
    n += 1
    if (word_at(0x00345020), word_at(w1_at)) != (0xDEADBEEF, 0x00345182):
        bad.append("écriture par la table : %08x pte=%08x" % (word_at(0x00345020), word_at(w1_at)))
    one("lbz r3, 5(r4)", {4: 0x50005000})
    n += 1
    if (lib.m_gpr(3), lib.m_gpr(30)) != (105, 0):
        bad.append("second hachage : r3=%d" % lib.m_gpr(3))
    one("lwz r3, 0(r4)", {4: 0x50004008, 3: 7})
    n += 1
    if (lib.m_gpr(30), lib.m_gpr(22), lib.m_gpr(23), lib.m_gpr(3)) != (1, 0x50004008, 0x40000000, 7):
        bad.append("page absente : dar=%08x dsisr=%08x" % (lib.m_gpr(22), lib.m_gpr(23)))
    # Le PTE change d'adresse : tlbie fait voir la nouvelle.
    w0, w1 = pte_words(0x50003000, 0x00346000, False)
    lib.m_load(pteg(0x50003000, False) + 8 * 3, w0.to_bytes(4, "big") + w1.to_bytes(4, "big"), 8)
    one("tlbie r4", {4: 0x50003000})
    one("lbz r3, 1(r4)", {4: 0x50003000})
    n += 1
    if lib.m_gpr(3) != 101:
        bad.append("tlbie : r3=%d" % lib.m_gpr(3))
    # La clé de protection : Ks = 1 et PP = 1 : lecture permise, écriture refusée ; PP = 0 : rien.
    page_world(ks=1, pp=1)
    one("lwz r3, 0(r4)", {4: 0x50003000})
    one("stw r3, 0(r4)", {4: 0x50003004})
    n += 1
    if (lib.m_gpr(3), lib.m_gpr(30), lib.m_gpr(23)) != (0x00010203, 1, 0x0A000000):
        bad.append("clé 1, PP 1 : r3=%08x dsisr=%08x" % (lib.m_gpr(3), lib.m_gpr(23)))
    page_world(ks=1, pp=0)
    one("lwz r3, 0(r4)", {4: 0x50003000})
    n += 1
    if (lib.m_gpr(30), lib.m_gpr(23)) != (1, 0x08000000):
        bad.append("clé 1, PP 0 : dsisr=%08x" % lib.m_gpr(23))
    # Du code dans une page de la table : il tourne ; une page absente : ISI.
    page_world()
    code = b"".join(ppc.encode(t, 0x50003040 + 4 * i).to_bytes(4, "big") for i, t in enumerate(["li r7, 42", "hostcall 0"]))
    lib.m_load(0x00345040, code, len(code))
    lib.m_load(0x3000, ppc.encode("mtctr r4", 0x80003000).to_bytes(4, "big") + ppc.encode("bctr", 0x80003004).to_bytes(4, "big"), 8)
    lib.m_set_gpr(4, 0x50003040)
    lib.m_go(0x80003000, IPL_MSR)
    run_until(lib, 20)
    n += 1
    if (lib.m_cpu(8), lib.m_gpr(7), lib.m_cpu(0)) != (0, 42, 0x50003048):
        bad.append("code dans la table : arrêt %d r7=%d pc=%08x" % (lib.m_cpu(8), lib.m_gpr(7), lib.m_cpu(0)))
    lib.m_set_gpr(4, 0x50004000)
    lib.m_go(0x80003000, IPL_MSR)
    run_until(lib, 20)
    n += 1
    if (lib.m_cpu(8), lib.m_gpr(20), lib.m_gpr(21) & 0x40000000) != (4, 0x50004000, 0x40000000):
        bad.append("ISI par la table : srr0=%08x" % lib.m_gpr(20))
    report("table des pages : hachages, R et C, tlbie, clés, ISI", n, bad)

    # Le cache verrouillé : DBAT3 0xE0000000 -> 0xE0000000 ; rangements, dcbz_l, son DMA dans les deux sens.
    bad, n = [], 0
    prog = image({0x300: dsi, 0x3000: "main:\n .long 0\n hostcall 0"})
    start_image(lib, prog, 0x3000, IPL_MSR, ipl=True, gpr={30: 0}, spr={SPR_DBAT0U + 6: 0xE0000002, SPR_DBAT0U + 7: 0xE0000002})
    source = """
        lis r4, 0xE000
        lis r3, 0x1122
        ori r3, r3, 0x3344
        stw r3, 0x10(r4)
        lwz r5, 0x10(r4)
        li r6, 0x40
        stw r3, 0x44(r4)
        dcbz_l r4, r6
        lwz r7, 0x44(r4)
        lwz r8, 0x10(r4)
        hostcall 0
    """
    p = ppc.assemble(source, origin=0x80003000)
    lib.m_load(0x3000, bytes(p.code), len(p.code))
    lib.m_go(0x80003000, IPL_MSR)
    run_until(lib, 100)
    n += 1
    if (lib.m_gpr(5), lib.m_gpr(7), lib.m_gpr(8), lib.m_gpr(30)) != (0x11223344, 0, 0x11223344, 0):
        bad.append("cache verrouillé : r5=%08x r7=%08x" % (lib.m_gpr(5), lib.m_gpr(7)))
    pattern = bytes(rng.getrandbits(8) for _ in range(0x1000))
    lib.m_load(0x120000, pattern, len(pattern))
    lib.m_load(0x130000, bytes(0x1000), 0x1000)
    dma = """
        lis r3, 0x8012
        mtspr 922, r3          # DMAU : la mémoire, 0 ligne en haut
        lis r4, 0xE000
        ori r4, r4, 0x0118     # DMAL : 0x100 dans le cache, 2 lignes (0x8), LD (0x10)... T (0x2) ci-dessous
        ori r4, r4, 0x0002
        mtspr 923, r4
        lis r5, 0xE000
        lwz r6, 0x100(r5)
        lwz r7, 0x13C(r5)
        lwz r8, 0x140(r5)
        lis r3, 0x8013
        mtspr 922, r3
        lis r4, 0xE000
        ori r4, r4, 0x010A     # dans l'autre sens : 2 lignes, T
        mtspr 923, r4
        mfspr r9, 923
        lis r3, 0x8012
        ori r3, r3, 0x0001     # 4 lignes par DMAU (1 << 2), offset 0x3FE0 : le cache fait le tour
        mtspr 922, r3
        lis r4, 0xE000
        ori r4, r4, 0x3FF2     # 0x3FE0 | LD | T, 0 ligne en bas
        mtspr 923, r4
        lwz r10, 0(r5)         # la 2e ligne est revenue au début du cache
        hostcall 0
    """
    p = ppc.assemble(dma, origin=0x80003000)
    lib.m_load(0x3000, bytes(p.code), len(p.code))
    lib.m_go(0x80003000, IPL_MSR)
    run_until(lib, 200)
    out = ctypes.create_string_buffer(0x80)
    lib.m_save(0x130000, out, 0x80)
    n += 1
    if (lib.m_gpr(6), lib.m_gpr(7)) != (int.from_bytes(pattern[0:4], "big"), int.from_bytes(pattern[0x3C:0x40], "big")) \
            or out.raw[:0x40] != pattern[:0x40] or out.raw[0x40:] != bytes(0x40) or lib.m_gpr(9) != 0xE0000108 \
            or lib.m_gpr(10) != int.from_bytes(pattern[0x20:0x24], "big") or lib.m_gpr(8) != 0:
        bad.append("DMA du cache : r6=%08x r7=%08x r9=%08x r10=%08x" % (lib.m_gpr(6), lib.m_gpr(7), lib.m_gpr(9), lib.m_gpr(10)))
    report("cache verrouillé : BAT, rangements, dcbz_l, DMA", n, bad)


# ---------------------------------------------------------------- le temps, les appels à l'hôte, le bus
def trial_time(cpu, private):
    lib, bad, n = cpu.lib, [], 0
    prog = ppc.assemble("""
        mftb r3
        mftbu r4
        li r5, 1000
        mtctr r5
    loop:
        bdnz loop
        mftb r6
        mfspr r7, 268
        hostcall 0
    """, origin=CODE)
    for slices in (100000, 7, 1):
        lib.m_start()
        lib.m_load(CODE, bytes(prog.code), len(prog.code))
        lib.m_go(CODE, MSR_FP)
        run_until(lib, 5000, slices)
        n += 1
        got = (lib.m_gpr(3), lib.m_gpr(4), lib.m_gpr(6), lib.m_gpr(7), lib.m_cpu(10), lib.m_cpu(11))
        want = (0, 0, 1004 // 12, 1005 // 12, 1007, 1007 // 12)
        if got != want:
            bad.append("base de temps (tranches de %d) : %s au lieu de %s" % (slices, got, want))
    # TBL et TBU écrits ; la retenue passe dans TBU ; DEC lu.
    prog = ppc.assemble("""
        li r3, -16
        mttbl r3
        li r4, 5
        mttbu r4
        li r5, 1000
        mtdec r5
        li r6, 50
        mtctr r6
    loop:
        bdnz loop
        mftb r7
        mftbu r8
        mfdec r9
        hostcall 0
    """, origin=CODE)
    lib.m_start()
    lib.m_load(CODE, bytes(prog.code), len(prog.code))
    lib.m_go(CODE, MSR_FP)
    run_until(lib, 1000)
    t_tbl, t_tbu, t_dec, t_end = 1, 3, 5, 58        # les cycles de mttbl, mttbu, mtdec, mftb / mfdec (58, 60)
    low = (0xFFFFFFF0 + (t_end // 12 - t_tbl // 12)) & M
    n += 1
    want = (low, 5 + (1 if 0xFFFFFFF0 + (t_end // 12 - t_tbl // 12) > M else 0), (1000 - (60 // 12 - t_dec // 12)) & M)
    if (lib.m_gpr(7), lib.m_gpr(8), lib.m_gpr(9)) != want:
        bad.append("TBL/TBU/DEC : %08x %08x %08x au lieu de %08x %08x %08x" % (lib.m_gpr(7), lib.m_gpr(8), lib.m_gpr(9), *want))
    report("base de temps et décompteur (mftb = cycles / 12)", n, bad)

    bad, n = [], 0
    # b . : le temps saute à la fin de la course ; bc toujours vers lui-même aussi ; avec DEC, il s'arrête à son échéance.
    # Après la mise sous tension DEC vaut 0 : il passe sous zéro au premier pas (cycle 12), la course finit là ;
    # ensuite, DEC négatif ne borne plus rien : le temps saute au bout.
    for text in ("b .", "bc 20, 0, ."):
        lib.m_start()
        lib.m_load(CODE, ppc.encode(text, CODE).to_bytes(4, "big"), 4)
        lib.m_go(CODE, MSR_FP)
        lib.m_run(1000000)
        first = (lib.m_cpu(10), lib.m_cpu(19))
        lib.m_run(1000000)
        n += 1
        got = (first, lib.m_cpu(10), lib.m_cpu(9), lib.m_cpu(17), lib.m_cpu(0))
        want = ((12, 1), 1000012, 2, 1000010, CODE)
        if got != want:
            bad.append("%s : %s au lieu de %s" % (text, got, want))
    prog = image({0x900: "hostcall 9", 0x3000: "li r3, 100\n mtdec r3\nwait:\n b wait"})
    start_image(lib, prog, 0x3000, MSR_FP | MSR_EE)
    lib.m_run(1000000)
    first = lib.m_cpu(10)
    lib.m_run(1000000)
    n += 1
    if (first, lib.m_cpu(8), lib.m_cpu(10), lib.m_cpu(16)) != (1212, 9, 1213, sym_or(prog, "wait")):
        bad.append("b . et DEC : fin %d puis %d, srr0=%08x" % (first, lib.m_cpu(10), lib.m_cpu(16)))
    # hostcall : arrêt, pc = son adresse + 4, un cycle.
    lib.m_start()
    lib.m_load(CODE, struct.pack(">III", ppc.encode("li r3, 1"), 0x04000007, ppc.encode("li r3, 2")), 12)
    lib.m_go(CODE, MSR_FP)
    stopped = lib.m_run(1000)
    n += 1
    if (stopped, lib.m_cpu(7), lib.m_cpu(8), lib.m_cpu(0), lib.m_cpu(10), lib.m_gpr(3)) != (1, 1, 7, CODE + 8, 2, 1):
        bad.append("hostcall 7 : %s" % [lib.m_cpu(k) for k in (7, 8, 0, 10)])
    stopped = lib.m_run(1000)
    n += 1
    if stopped != 1 or lib.m_cpu(10) != 2:
        bad.append("arrêté : la course doit rendre la main tout de suite")
    lib.m_continue()
    lib.m_load(CODE + 12, struct.pack(">I", HC_END | 1), 4)
    lib.m_run(1000)
    n += 1
    if (lib.m_gpr(3), lib.m_cpu(8)) != (2, 1):
        bad.append("reprise après hostcall : r3=%d" % lib.m_gpr(3))
    report("b . saute le temps, hostcall arrête au bon pc", n, bad)

    # WPAR : le bit « octets en attente » du tuyau ; mtspr WPAR le vide.
    bad, n = [], 0
    source = """
        lis r4, 0xCC00
        ori r4, r4, 0x8000
        li r3, 0x11
        stb r3, 0(r4)
        sth r3, 0(r4)
        stw r3, 0(r4)
        stfd f1, 0(r4)
        psq_st f1, 0(r4), 0, 1
        psq_st f1, 0(r4), 0, 0
        stfs f1, 0(r4)
        mfspr r10, 921
        stb r3, 0(r4)
        sth r3, 0(r4)
        mfspr r11, 921
        stw r3, 0(r4)
        lis r5, 0x0C00
        ori r5, r5, 0x8000
        mtspr 921, r5
        mfspr r12, 921
        hostcall 0
    """
    p = ppc.assemble(source, origin=0x80003000)
    lib.m_start()
    lib.m_ipl()
    lib.m_load(0x3000, bytes(p.code), len(p.code))
    lib.m_set_spr(SPR_GQR0 + 1, gqr(0, 0, 4, 0))                     # GQR1 : rangement en u8
    lib.m_set_fpr(1, 0, f2b(3.0))
    lib.m_set_fpr(1, 1, f2b(4.0))
    if private:
        lib.m_log_clear()
    lib.m_go(0x80003000, IPL_MSR)
    run_until(lib, 100)
    n += 1
    if (lib.m_gpr(10) & 1, lib.m_gpr(11) & 1, lib.m_gpr(12)) != (1, 0, 0x0C008000):
        bad.append("WPAR : %08x %08x %08x" % (lib.m_gpr(10), lib.m_gpr(11), lib.m_gpr(12)))
    if private:
        sizes = [lib.m_log(i, 3) for i in range(lib.m_log_count())]
        places = {lib.m_log(i, 0) for i in range(lib.m_log_count())}
        values = [(lib.m_log(i, 2) << 32) | lib.m_log(i, 1) for i in range(lib.m_log_count())]
        want_sizes = [0x101, 0x102, 0x104, 0x108, 0x102, 0x108, 0x104, 0x101, 0x102, 0x104]
        want_values = [0x11, 0x11, 0x11, f2b(3.0), 0x0304, (0x40400000 << 32) | 0x40800000, 0x40400000, 0x11, 0x11, 0x11]
        n += 1
        if sizes != want_sizes or places != {0x0C008000} or values != want_values:
            bad.append("tuyau : tailles %s valeurs %s" % ([s & 0xFF for s in sizes], ["%x" % v for v in values]))
        report("tuyau d'écriture : ordre et taille exacts, WPAR", n, bad)
    else:
        report("WPAR (le bit des octets en attente)", n, bad)

    if not private:
        return
    # gc_soon : un appareil lu en chemin rapproche la fin ; la course s'arrête juste après cet accès.
    bad, n = [], 0
    p = ppc.assemble("lis r4, 0xCC00\n ori r4, r4, 0xF000\nloop:\n lwz r3, 0(r4)\n addi r5, r5, 1\n b loop", origin=0x80003000)
    lib.m_start()
    lib.m_ipl()
    lib.m_load(0x3000, bytes(p.code), len(p.code))
    lib.m_soon(0x0C00F000)
    lib.m_go(0x80003000, IPL_MSR)
    lib.m_set_gpr(5, 0)
    lib.m_run(1000)
    n += 1
    if (lib.m_cpu(10), lib.m_gpr(5), lib.m_cpu(0)) != (3, 0, 0x8000300C):
        bad.append("gc_soon : cycles %d r5=%d pc=%08x" % (lib.m_cpu(10), lib.m_gpr(5), lib.m_cpu(0)))
    lib.m_run(1000)
    n += 1
    if (lib.m_cpu(10), lib.m_gpr(5)) != (6, 1):
        bad.append("gc_soon (2e course) : cycles %d r5=%d" % (lib.m_cpu(10), lib.m_gpr(5)))
    # Les registres d'appareils par le bus, avec leurs tailles ; MEM1 ne passe jamais par le bus.
    p = ppc.assemble("""
        lis r4, 0xCC00
        lis r6, 0x8000
        li r3, 0x1234
        sth r3, 0x2002(r4)
        lhz r5, 0x2002(r4)
        stw r3, 0x3004(r4)
        lwz r7, 0x3004(r4)
        stw r3, 0x100(r6)
        lwz r8, 0x100(r6)
        lwz r9, 0x3003(r4)
        hostcall 0
    """, origin=0x80003000)
    lib.m_start()
    lib.m_ipl()
    lib.m_load(0x3000, bytes(p.code), len(p.code))
    lib.m_log_clear()
    lib.m_go(0x80003000, IPL_MSR)
    run_until(lib, 100)
    log = [(lib.m_log(i, 0), lib.m_log(i, 3)) for i in range(lib.m_log_count())]
    want = [(0x0C002002, 0x102), (0x0C002002, 2), (0x0C003004, 0x104), (0x0C003004, 4)] + \
           [(0x0C003003 + k, 1) for k in range(4)]
    n += 1
    if log != want or (lib.m_gpr(5), lib.m_gpr(7), lib.m_gpr(8), lib.m_gpr(9)) != (0x1234, 0x1234, 0x1234, 0x00000012):
        bad.append("bus : %s r9=%08x" % (["%08x/%x" % e for e in log], lib.m_gpr(9)))
    report("bus : gc_soon, tailles, MEM1 jamais sur le bus", n, bad)


def sym_or(prog, name):
    return prog.symbols[name]


# ---------------------------------------------------------------- un programme C compilé pour le Gekko
def c_expected():
    """Ce que essais/gekko/c_essai.c doit laisser dans `results`, calculé ici avec les mêmes arrondis."""
    seed = [12345]

    def nxt():
        seed[0] = (seed[0] * 1103515245 + 12345) & M
        return seed[0]

    def trunc_div(a, b):
        q = abs(a) // abs(b)
        return q if (a < 0) == (b < 0) else -q

    def rs(v):
        return struct.unpack(">f", struct.pack(">f", v))[0]

    def sbits(v):
        return struct.unpack(">I", struct.pack(">f", v))[0]

    text = bytes((nxt() >> 16) & 0xFF for _ in range(4096))
    out = [zlib.crc32(text)]
    numbers = sorted(((nxt() >> 8) % 2001) - 1000 for _ in range(200))
    out.append(sum(v * (i + 1) for i, v in enumerate(numbers)) & M)
    q = r = 0
    for _ in range(100):
        a, b = s32(nxt()), (nxt() >> 20) - 2048
        if b in (0, -1):
            b = 7
        quo = trunc_div(a, b)
        q, r = (q + quo) & M, (r + a - quo * b) & M
    out += [q, r]
    dc = 0
    for _ in range(100):
        v = nxt()
        sv = s32(v)
        dc = (dc + v // 10 + v % 7 + trunc_div(sv, 3) + (sv - trunc_div(sv, 5) * 5)) & M
    out.append(dc)
    h = 0x0123456789ABCDEF
    for i in range(64):
        h = (h * 6364136223846793005 + 1442695040888963407) & M64
        h ^= h >> (i % 31 + 1)
    out += [h & M, h >> 32]
    s = 0.0
    for k in range(1, 1001):
        s += 1.0 / (float(k) * float(k))
    out += [f2b(s) >> 32, f2b(s) & M]
    x, y = 2.0, 1.0
    for _ in range(6):
        y = 0.5 * (y + x / y)
    out += [f2b(y) >> 32, f2b(y) & M]
    f = 0.0
    for k in range(1, 301):
        f = rs(f + rs(1.0 / float(k)))
    out.append(sbits(f))
    g = 1.0
    for _ in range(20):
        g = rs(rs(g * 1.0625) - 0.03125)
    out.append(sbits(g))
    conv = 0
    for _ in range(50):
        conv = (conv + int(float(s32(nxt())) * 0.001)) & M
    out.append(conv)
    out.append(sbits(rs(s)))
    out.append(0x600DC0DE)
    return out


def trial_c(cpu):
    """Le programme C compilé par Zig pour le Gekko (-mcpu=750, virgule du processeur), lancé sous les BAT de l'IPL."""
    lib, bad, n = cpu.lib, [], 0
    try:
        prog = ppc.cc([HERE / "gekko" / "c_essai.c"], origin=0x80003100, flags=("-ffp-contract=off",))
    except (SystemExit, Exception) as e:
        report("programme C (Zig, pour le Gekko)", 0, ["compilation : %s" % (str(e).strip().splitlines() or ["?"])[0][:100]])
        return
    lib.m_start()
    lib.m_ipl()
    lib.m_set_spr(SPR_DEC, 0x7FFFFFFF)
    lib.m_load(prog.origin & 0x1FFFFFFF, bytes(prog.code), len(prog.code))
    lib.m_go(prog.entry, IPL_MSR)
    stopped = run_until(lib, 50000000)
    out = ctypes.create_string_buffer(64)
    lib.m_save(prog.symbols["results"] & 0x1FFFFFFF, out, 64)
    got = list(struct.unpack(">16I", out.raw))
    want = c_expected()
    names = ["crc", "tri", "quotients", "restes", "constantes", "64 bits bas", "64 bits haut", "série haut", "série bas",
             "racine haut", "racine bas", "simple série", "simple suite", "conversions", "frsp", "fin"]
    for k, (a, b) in enumerate(zip(got, want)):
        n += 1
        if a != b:
            bad.append("%s : %08x au lieu de %08x" % (names[k], a, b))
    n += 1
    if (stopped, lib.m_cpu(8), lib.m_cpu(14)) != (1, 0, 0):
        bad.append("arrêt %d appel %d exceptions %d" % (stopped, lib.m_cpu(8), lib.m_cpu(14)))
    print("  programme C : image de %d octets (code, données, pile), %d instructions" % (len(prog.code), lib.m_cpu(9)))
    report("programme C (Zig, pour le Gekko)", n, bad)


# ---------------------------------------------------------------- la vitesse
def trial_speed(cpu):
    lib = cpu.lib
    integer = """
    start:
        li r9, 0
    outer:
        lis r3, 0x8010
        li r4, 1024
        mtctr r4
    inner:
        lwz r5, 0(r3)
        add r5, r5, r9
        rlwinm r6, r5, 3, 0, 28
        xor r6, r6, r5
        stw r6, 0(r3)
        cmpwi r6, 0
        beq skip
        addi r9, r9, 1
    skip:
        addi r3, r3, 4
        bdnz inner
        b outer
    """
    floating = """
    start:
        lis r7, 0x8000
        lfs f10, 0x100(r7)
    outer:
        lis r3, 0x8010
        lis r5, 0x8020
        li r4, 512
        mtctr r4
    inner:
        psq_l f1, 0(r3), 0, 0
        psq_l f2, 8(r3), 0, 0
        ps_madd f3, f1, f2, f10
        ps_add f4, f3, f1
        ps_mul f5, f4, f2
        lfs f6, 16(r3)
        fmadds f7, f6, f6, f10
        fadd f8, f7, f6
        psq_st f5, 0(r5), 0, 0
        stfs f8, 8(r5)
        addi r3, r3, 8
        addi r5, r5, 16
        bdnz inner
        b outer
    """
    results = []
    for name, source, cycles in (("entiers, chargements, branchements", integer, 150000000),
                                 ("virgule et paires", floating, 120000000)):
        p = ppc.assemble(source, origin=0x80003100)
        lib.m_start()
        lib.m_ipl()
        lib.m_load(0x3100, bytes(p.code), len(p.code))
        lib.m_load(0x100, struct.pack(">f", 0.125), 4)
        lib.m_load(0x100000, struct.pack(">f", 0.75) * 4200, 4 * 4200)
        lib.m_set_spr(SPR_DEC, 0x7FFFFFFF)          # DEC loin : la course n'est pas coupée
        lib.m_go(p.entry, IPL_MSR)
        start = time.perf_counter()
        run_until(lib, cycles)
        spent = time.perf_counter() - start
        done = lib.m_cpu(9)
        rate = done / spent / 1e6
        results.append(rate)
        print("vitesse (%s) : %.0f millions d'instructions en %.2f s : %.0f millions par seconde sur ce PC ;"
              " console estimée (PC / 17) : %.1f millions par seconde" % (name, done / 1e6, spent, rate, rate / 17))
        if lib.m_cpu(14):
            print("  (attention : %d exceptions pendant la mesure)" % lib.m_cpu(14))
    return results


# ---------------------------------------------------------------- les encodages des paires (d'après le manuel)
def trial_encodings(cpu):
    bad, n = [], 0

    def a_form(xo, d, a, b, c, rc=0):
        return (4 << 26) | (d << 21) | (a << 16) | (b << 11) | (c << 6) | (xo << 1) | rc

    def x_form(xo, d, a, b, rc=0):
        return (4 << 26) | (d << 21) | (a << 16) | (b << 11) | (xo << 1) | rc

    want = {
        "ps_add f1, f2, f3": a_form(21, 1, 2, 3, 0), "ps_sub. f5, f6, f7": a_form(20, 5, 6, 7, 0, 1),
        "ps_mul f1, f2, f4": a_form(25, 1, 2, 0, 4), "ps_div f1, f2, f3": a_form(18, 1, 2, 3, 0),
        "ps_madd f1, f2, f4, f3": a_form(29, 1, 2, 3, 4), "ps_nmsub f1, f2, f4, f3": a_form(30, 1, 2, 3, 4),
        "ps_sum0 f1, f2, f4, f3": a_form(10, 1, 2, 3, 4), "ps_sum1 f1, f2, f4, f3": a_form(11, 1, 2, 3, 4),
        "ps_muls0 f1, f2, f4": a_form(12, 1, 2, 0, 4), "ps_madds1 f1, f2, f4, f3": a_form(15, 1, 2, 3, 4),
        "ps_sel f1, f2, f4, f3": a_form(23, 1, 2, 3, 4), "ps_res f1, f3": a_form(24, 1, 0, 3, 0),
        "ps_rsqrte f1, f3": a_form(26, 1, 0, 3, 0), "ps_neg f1, f3": x_form(40, 1, 0, 3), "ps_mr f1, f3": x_form(72, 1, 0, 3),
        "ps_nabs f1, f3": x_form(136, 1, 0, 3), "ps_abs f1, f3": x_form(264, 1, 0, 3),
        "ps_merge00 f1, f2, f3": x_form(528, 1, 2, 3), "ps_merge11 f1, f2, f3": x_form(624, 1, 2, 3),
        "ps_cmpu0 cr1, f2, f3": x_form(0, 4, 2, 3), "ps_cmpo1 cr7, f2, f3": x_form(96, 28, 2, 3),
        "dcbz_l r4, r5": x_form(1014, 0, 4, 5),
        "psq_l f1, 4(r4), 0, 3": (56 << 26) | (1 << 21) | (4 << 16) | (3 << 12) | 4,
        "psq_stu f1, -8(r4), 1, 5": (61 << 26) | (1 << 21) | (4 << 16) | (1 << 15) | (5 << 12) | 0xFF8,
        "psq_lx f1, r4, r5, 1, 3": (4 << 26) | (1 << 21) | (4 << 16) | (5 << 11) | (1 << 10) | (3 << 7) | (6 << 1),
        "psq_stux f1, r4, r5, 0, 5": (4 << 26) | (1 << 21) | (4 << 16) | (5 << 11) | (5 << 7) | (39 << 1),
    }
    for text, word in want.items():
        n += 1
        if ppc.encode(text) != word:
            bad.append("%s : %08x au lieu de %08x" % (text, ppc.encode(text), word))
    report("encodages des paires (ppc.py contre le manuel)", n, bad)


def main():
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    module, lib, what = choose_bench()
    private = hasattr(lib, "m_log")
    print("essais du processeur Gekko, sur le %s" % what)
    cpu = Cpu(lib)
    lib.m_start()
    start = time.perf_counter()
    trial_encodings(cpu)
    trial_arithmetic(cpu)
    trial_logic(cpu)
    trial_compare(cpu)
    trial_branches(cpu)
    trial_memory(cpu)
    trial_float(cpu)
    trial_paired(cpu)
    trial_fused_ties(cpu)
    trial_non_ieee(cpu)
    trial_quantized(cpu)
    trial_exceptions(cpu)
    trial_translation(cpu)
    trial_time(cpu, private)
    trial_c(cpu)
    print("%d essais bons, %d faux (%.1f s)" % (RESULTS["bon"], RESULTS["faux"], time.perf_counter() - start))
    if "vitesse" in sys.argv[1:]:
        trial_speed(cpu)
    if RESULTS["faux"]:
        print("ÉCHEC : %d essai(s) faux : %s" % (RESULTS["faux"], " ; ".join(FAILED)))
        return 1
    print("RÉUSSI")
    return 0


if __name__ == "__main__":
    sys.exit(main())

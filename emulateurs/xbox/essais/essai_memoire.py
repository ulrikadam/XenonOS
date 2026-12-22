"""XBOX.XOA (GPL-2.0): the trials of the memory (src/mem.c) on the module's own bench (essais/memoire_portes.c: mem.c,
xbe.c and xiso.c alone, with guard areas of 64 KiB around the RAM, the page table and the machine's struct).

Checked: the fixed windows and their mirrors, the devices' windows, the faults of an empty address space; the
processor's slow path against a model written here (random 1, 2 and 4-byte reads and writes, many across two pages);
NtAllocateVirtualMemory, NtFreeVirtualMemory, NtProtectVirtualMemory and NtQueryVirtualMemory against a table of
expected results; running out of memory (nothing left behind); the contiguous and system allocations (alignments,
bounds, physical addresses, freeing); the statistics; the devices' and the I/O ports' stubs; the picture shown;
then 100 000 calls with random arguments, the guards and the invariants checked all along (every frame inside the
memory, no physical page given twice, the bitmap matching the pages in use, the regions in order).

Output in French; its last line says TOUT EST BON or DES ESSAIS SONT FAUX (exit code 0 or 1).
Usage, from emulateurs/xbox: python essais/essai_memoire.py [seed]

essai_chargeurs.py imports this file for its bench (construire, Banc, C, Bilan)."""
import ctypes
import os
import random
import re
import subprocess
import sys
import time
from collections import Counter
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
from zig_du_depot import ZIG                       # the repository's compiler (scripts/build.py)
OUT = ROOT / "build" / "memoire"
DLL = OUT / "memoire.dll"
SOURCES = [HERE / "memoire_portes.c", ROOT / "src" / "mem.c", ROOT / "src" / "xbe.c", ROOT / "src" / "xiso.c"]
HEADERS = [ROOT / "src" / "xbox.h", ROOT / "src" / "mem_interne.h"]
M32 = 0xFFFFFFFF


def _constants():
    """The numbers of src/xbox.h and src/mem_interne.h: their simple #defines and their unnamed enums."""
    found = {}
    for path in HEADERS:
        text = path.read_text(encoding="utf-8")
        for m in re.finditer(r"^#define[ \t]+([A-Z][A-Z0-9_]*)[ \t]+([^\n]*?)[ \t]*(?:/\*[^\n]*)?$", text, re.M):
            name, expr = m.group(1), m.group(2)
            expr = re.sub(r"\b(0x[0-9A-Fa-f]+|\d+)(?:ull|ul|u|ll)\b", r"\1", expr)
            expr = re.sub(r"\b([A-Z][A-Z0-9_]*)\b",
                          lambda k: str(found[k.group(1)]) if k.group(1) in found else k.group(0), expr)
            if expr and re.fullmatch(r"[0-9a-fA-Fx ()<>+\-*/|&]+", expr):
                try:
                    found[name] = int(eval(expr.replace("/", "//"), {"__builtins__": {}}))
                except (SyntaxError, ValueError, ZeroDivisionError, TypeError):
                    pass
        for body in re.findall(r"\benum\s*\{([^}]*)\}", text):
            value = -1
            for item in re.sub(r"/\*.*?\*/", "", body, flags=re.S).split(","):
                item = item.strip()
                if not item:
                    continue
                m = re.fullmatch(r"([A-Z][A-Z0-9_]*)\s*(?:=\s*(0x[0-9A-Fa-f]+|\d+))?", item)
                if not m:
                    break
                value = int(m.group(2), 0) if m.group(2) else value + 1
                found[m.group(1)] = value
    return found


C = _constants()
PAGE = C["XBOX_PAGE"]
RAM_BYTES = C["XBOX_RAM_BYTES"]
RAM_PAGES = C["XBOX_RAM_PAGES"]
P_PRESENT, P_WRITE, P_RAM, P_DEVICE, P_CODE, P_RESERVED = (
    C["XBOX_PTE_" + k] for k in ("PRESENT", "WRITE", "RAM", "DEVICE", "CODE", "RESERVED"))
RAM_FRAME = C["XBOX_PTE_RAM_FRAME"]
S = {k[len("XBOX_STATUS_"):]: v for k, v in C.items() if k.startswith("XBOX_STATUS_")}
STATUS_NAME = {v: k for k, v in S.items()}
COMMIT, RESERVE, DECOMMIT, RELEASE = C["XBOX_MEM_COMMIT"], C["XBOX_MEM_RESERVE"], C["XBOX_MEM_DECOMMIT"], C["XBOX_MEM_RELEASE"]
MEM_FREE, PRIVATE, RESET, TOP_DOWN = C["XBOX_MEM_FREE"], C["XBOX_MEM_PRIVATE"], C["XBOX_MEM_RESET"], C["XBOX_MEM_TOP_DOWN"]
NOZERO, MEM_IMAGE = C["XBOX_MEM_NOZERO"], C["XBOX_MEM_IMAGE"]
NOACCESS, RO, RW, WCOPY = (C["XBOX_PAGE_" + k] for k in ("NOACCESS", "READONLY", "READWRITE", "WRITECOPY"))
X, XR, XRW, XWCOPY = (C["XBOX_PAGE_" + k] for k in ("EXECUTE", "EXECUTE_READ", "EXECUTE_READWRITE", "EXECUTE_WRITECOPY"))
GUARD, NOCACHE, WCOMBINE = C["XBOX_PAGE_GUARD"], C["XBOX_PAGE_NOCACHE"], C["XBOX_PAGE_WRITECOMBINE"]
CONTIGUOUS, COMBINED = C["XBOX_CONTIGUOUS"], C["XBOX_WRITE_COMBINED"]
USER_LOWEST, USER_HIGHEST = C["XBOX_USER_LOWEST"], C["XBOX_USER_HIGHEST"]
KERNEL_BASE = C["XBOX_KERNEL_BASE"]
GPU_FIRST_PAGE = (RAM_BYTES - C["XBOX_GPU_INSTANCE_BYTES"]) // PAGE
DEVICE_WINDOWS = [(C["XBOX_NV2A"], C["XBOX_NV2A_BYTES"]), (C["XBOX_APU"], C["XBOX_APU_BYTES"]), (C["XBOX_ACI"], PAGE),
                  (C["XBOX_USB0"], PAGE), (C["XBOX_USB1"], PAGE), (C["XBOX_NIC"], PAGE), (C["XBOX_FLASH"], 0x01000000)]
REGION_RESERVED, REGION_IMAGE = C["XBOX_REGION_RESERVED"], C["XBOX_REGION_IMAGE"]
REGION_CONTIGUOUS, REGION_SYSTEM = C["XBOX_REGION_CONTIGUOUS"], C["XBOX_REGION_SYSTEM"]
# mem.c's protection codes (src/mem.c): the PAGE_* of each, and those that may be written.
CODE_PROTECT = [RW, NOACCESS, RO, X, XR, XRW, NOCACHE | RO, NOCACHE | RW, NOCACHE | X, NOCACHE | XR, NOCACHE | XRW,
                WCOMBINE | RO, WCOMBINE | RW, WCOMBINE | X, WCOMBINE | XR, WCOMBINE | XRW]
WRITABLE_CODES = (0, 5, 7, 10, 12, 15)
VALID_PROTECTS = [NOACCESS] + [b | m for b in (RO, RW, WCOPY, X, XR, XRW, XWCOPY) for m in (0, NOCACHE, WCOMBINE)]


def normal(protect):
    """A valid protection as the memory keeps it (the WRITECOPY forms as their READWRITE forms)."""
    base, extra = protect & 0xFF, protect & ~0xFF
    return {WCOPY: RW, XWCOPY: XRW}.get(base, base) | extra


def construire():
    """The bench (build/memoire/memoire.dll), built again when a source is newer. The environment's MEMOIRE_DLL, when
    set, names another build of it to load instead (a copy of the sources with a fault put in on purpose: the trials'
    own check, build/memoire/mutants.py)."""
    other = os.environ.get("MEMOIRE_DLL")
    if other:
        return Banc(ctypes.CDLL(other))
    OUT.mkdir(parents=True, exist_ok=True)
    newest = max(p.stat().st_mtime for p in SOURCES + HEADERS)
    if not DLL.exists() or DLL.stat().st_mtime < newest:
        command = [ZIG, "cc", "-shared", "-O2", "-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Werror",
                   "-I", str(ROOT / "src"), *[str(p) for p in SOURCES], "-o", str(DLL)]
        r = subprocess.run(command, capture_output=True, text=True)
        if r.returncode:
            sys.exit("le banc de la mémoire ne se construit pas :\n" + r.stdout + r.stderr)
    return Banc(ctypes.CDLL(str(DLL)))


U32 = ctypes.c_uint32
VP = ctypes.c_void_p


class Banc:
    """The doors of essais/memoire_portes.c, with Python's numbers."""

    SIGNATURES = {
        "m_start": ([], None), "m_guards": ([], U32), "m_struct_bytes": ([], U32),
        "m_ram": ([], ctypes.POINTER(ctypes.c_uint8)), "m_pages": ([], ctypes.POINTER(U32)),
        "m_used": ([], ctypes.POINTER(U32)), "m_region_table": ([], ctypes.POINTER(U32)),
        "m_cell_table": ([], ctypes.POINTER(U32)), "m_pte": ([U32], U32), "m_exports": ([], U32),
        "m_fault": ([U32], U32), "m_fault_clear": ([], None), "m_video": ([U32], U32), "m_video_set": ([U32, U32], None),
        "m_cycles_set": ([ctypes.c_uint64], None), "m_mem": ([U32], U32), "m_region": ([U32, VP], None),
        "m_read": ([U32, U32], U32), "m_write": ([U32, U32, U32], None), "m_host": ([U32, U32], ctypes.c_longlong),
        "m_port_read": ([U32, U32], U32), "m_port_write": ([U32, U32, U32], None), "m_get": ([U32, VP, U32], U32),
        "m_put": ([U32, VP, U32], U32), "m_put_count": ([U32, VP, U32], U32), "m_fill": ([U32, U32, U32], U32),
        "m_valloc": ([VP, U32, U32], U32), "m_vfree": ([VP, U32], U32), "m_vprotect": ([VP, U32], U32),
        "m_vquery": ([U32, VP], U32), "m_calloc": ([U32] * 5, U32), "m_salloc": ([U32, U32], U32),
        "m_free": ([U32], U32), "m_asize": ([U32], U32), "m_phys": ([U32], U32), "m_prot": ([U32], U32),
        "m_setprot": ([U32, U32, U32], U32), "m_mapio": ([U32, U32, U32], U32), "m_stats": ([VP], None), "m_bench": ([U32, U32], U32),
        "m_mark_image": ([U32], U32), "m_display": ([VP], U32), "m_disc": ([ctypes.c_char_p], U32),
        "m_disc_memory": ([VP, ctypes.c_uint64], None), "m_disc_none": ([], None),
        "m_disc_bytes": ([ctypes.c_uint64], None), "m_disc_most": ([U32], None),
        "m_disc_found": ([U32, ctypes.c_uint64], None), "m_xiso_open": ([], U32), "m_disc_info": ([U32], U32),
        "m_root": ([U32], None), "m_find": ([U32, ctypes.c_char_p, U32], U32), "m_list": ([U32, VP, U32], U32),
        "m_ent": ([U32, VP, VP], None), "m_ent_set": ([U32, U32, U32, U32], None),
        "m_xread": ([U32, U32, VP, U32], U32), "m_xread_guest": ([U32] * 4, U32), "m_xbe_load": ([U32], U32),
        "m_xbe_load_self": ([], U32), "m_xbe_section": ([U32], U32), "m_xbe": ([U32], U32),
        "m_xbe_sec": ([U32, VP], None), "m_xbe_lib": ([U32, VP, VP], None)}

    def __init__(self, lib):
        self.lib = lib
        for name, (args, result) in self.SIGNATURES.items():
            f = getattr(lib, name)
            f.argtypes = args
            f.restype = result
        self.pages = np.ctypeslib.as_array(lib.m_pages(), shape=(C["XBOX_PAGE_ENTRIES"],))
        self.ram = np.ctypeslib.as_array(lib.m_ram(), shape=(RAM_BYTES,))
        self.used = np.ctypeslib.as_array(lib.m_used(), shape=(RAM_PAGES // 32,))
        self.region_table = np.ctypeslib.as_array(lib.m_region_table(), shape=(C["XBOX_REGIONS"], 4))
        self.cell_table = np.ctypeslib.as_array(lib.m_cell_table(), shape=(C["XBOX_MMIO_CELLS"], 2))

    # the machine
    def start(self):
        self.lib.m_start()

    def guards(self):
        return self.lib.m_guards() == 1

    def mem(self, i):
        return self.lib.m_mem(i)

    def regions(self):
        return [tuple(int(v) for v in self.region_table[i]) for i in range(self.lib.m_mem(1))]

    def fault(self):
        return tuple(self.lib.m_fault(i) for i in range(4))

    def clear(self):
        self.lib.m_fault_clear()

    def video(self, i):
        return self.lib.m_video(i)

    def video_set(self, i, value):
        self.lib.m_video_set(i, value & M32)

    # mem.c
    def read(self, va, n):
        return self.lib.m_read(va & M32, n)

    def write(self, va, n, value):
        self.lib.m_write(va & M32, n, value & M32)

    def host(self, va, write):
        return self.lib.m_host(va & M32, write)

    def get(self, va, n):
        buf = ctypes.create_string_buffer(max(n, 1))
        ok = self.lib.m_get(va & M32, buf, n)
        return ok, buf.raw[:n]

    def put(self, va, data):
        buf = ctypes.create_string_buffer(bytes(data), max(len(data), 1))
        return self.lib.m_put(va & M32, buf, len(data))

    def valloc(self, base, size, kind, protect):
        io = (U32 * 2)(base & M32, size & M32)
        status = self.lib.m_valloc(io, kind & M32, protect & M32)
        return status, io[0], io[1]

    def vfree(self, base, size, kind):
        io = (U32 * 2)(base & M32, size & M32)
        status = self.lib.m_vfree(io, kind & M32)
        return status, io[0], io[1]

    def vprotect(self, base, size, protect):
        io = (U32 * 3)(base & M32, size & M32, M32)
        status = self.lib.m_vprotect(io, protect & M32)
        return status, io[0], io[1], io[2]

    def vquery(self, va):
        info = (U32 * 7)()
        status = self.lib.m_vquery(va & M32, info)
        return status, tuple(info)

    def stats(self):
        out = (U32 * 9)()
        self.lib.m_stats(out)
        return tuple(out)

    def display(self):
        out = (U32 * 6)()
        shown = self.lib.m_display(out)
        return shown, tuple(out)

    def frame_bytes(self, va, n):
        """n bytes of a committed page (even a NOACCESS one) read in the RAM through its entry."""
        e = int(self.pages[va >> 12])
        at = (e & RAM_FRAME) | (va & 0xFFF)
        return bytes(self.ram[at:at + n])


class Bilan:
    """The checks of the trials: counted; the false ones printed (the first 40) and kept."""

    def __init__(self):
        self.checks = 0
        self.false = []

    def ok(self, condition, what):
        self.checks += 1
        if not condition:
            self.false.append(what)
            if len(self.false) <= 40:
                print("  FAUX :", what)
        return bool(condition)

    def eq(self, got, want, what):
        if got == want:
            return self.ok(True, what)
        return self.ok(False, "%s : %s au lieu de %s%s" % (what, fmt(got), fmt(want), first_difference(got, want)))


def first_difference(got, want):
    """Where two runs of bytes (alone or inside equal-length tuples) first differ, for the message."""
    pairs = list(zip(got, want)) if isinstance(got, tuple) and isinstance(want, tuple) else [(got, want)]
    for g, w in pairs:
        if isinstance(g, (bytes, bytearray)) and isinstance(w, (bytes, bytearray)) and g != w:
            at = next((i for i in range(min(len(g), len(w))) if g[i] != w[i]), min(len(g), len(w)))
            return " (premier octet différent à +0x%X : %s au lieu de %s)" % (
                at, "0x%02X" % g[at] if at < len(g) else "rien", "0x%02X" % w[at] if at < len(w) else "rien")
    return ""


def fmt(v):
    if isinstance(v, bool) or v is None:
        return str(v)
    if isinstance(v, int):
        return "%s" % STATUS_NAME[v] if v in STATUS_NAME and v >= 0x80000000 else "0x%X" % v
    if isinstance(v, (tuple, list)):
        return "(" + ", ".join(fmt(x) for x in v) + ")"
    if isinstance(v, (bytes, bytearray)):
        return "%d octets" % len(v)
    return repr(v)


def thousands(n):
    return "{:,}".format(n).replace(",", " ")


# ================================================================ the fixed windows

def essai_fenetres(b, r, bilan):
    b.start()
    P = b.pages
    E = bilan.eq
    E(b.mem(2), 1, "génération au départ")
    E(b.mem(0), RAM_PAGES - 16 - 64 - 16, "pages libres au départ")
    E(b.regions(), [(KERNEL_BASE, 64, REGION_SYSTEM, RW)], "régions au départ : celle du noyau")
    E(b.lib.m_free(KERNEL_BASE), 0, "la mémoire du noyau n'est jamais rendue")
    used = np.unpackbits(b.used.view(np.uint8), bitorder="little")
    want = np.zeros(RAM_PAGES, np.uint8)
    want[:80] = 1
    want[GPU_FIRST_PAGE:] = 1
    E(int((used != want).sum()), 0, "pages gardées au départ (64 Kio, le noyau, la puce graphique)")
    frames = np.arange(RAM_PAGES, dtype=np.uint32) << 12
    for first, name in ((CONTIGUOUS >> 12, "0x80000000"), (COMBINED >> 12, "0xF0000000")):
        E(int((P[first:first + RAM_PAGES] != (frames | P_PRESENT | P_WRITE | P_RAM)).sum()), 0, "fenêtre " + name)
    expected = np.zeros(1 << 20, np.uint32)
    expected[CONTIGUOUS >> 12:(CONTIGUOUS >> 12) + RAM_PAGES] = frames | P_PRESENT | P_WRITE | P_RAM
    expected[COMBINED >> 12:(COMBINED >> 12) + RAM_PAGES] = frames | P_PRESENT | P_WRITE | P_RAM
    for base, size in DEVICE_WINDOWS:
        idx = np.arange(base >> 12, (base + size) >> 12 if base + size <= 1 << 32 else 1 << 20, dtype=np.uint32)
        expected[idx] = (idx << 12) | P_PRESENT | P_WRITE | P_DEVICE
    E(int((P != expected).sum()), 0, "toute la table des pages au départ (fenêtres, puces, rien ailleurs)")
    # A byte written through one window is read through the other, and through the processor's slow path.
    for _ in range(3000):
        p = r.randrange(RAM_BYTES)
        n = r.choice((1, 2, 4))
        p = min(p, RAM_BYTES - n)
        v = r.getrandbits(8 * n)
        src, dst = r.choice(((CONTIGUOUS, COMBINED), (COMBINED, CONTIGUOUS)))
        b.clear()
        b.write(src + p, n, v)
        if not E(b.read(dst + p, n), v, "reflet %08X" % (dst + p)):
            break
        E(int.from_bytes(bytes(b.ram[p:p + n]), "little"), v, "octets de la mémoire en %08X" % p)
    E(b.fault()[0], 0, "aucune faute dans les fenêtres")
    # Faults of an empty space.
    for va, n, write, fault in ((0x12340000, 4, 0, (1, 14, 0, 0x12340000)), (0x12340000, 4, 1, (1, 14, 2, 0x12340000)),
                                (0x00000000, 1, 0, (1, 14, 0, 0)), (0x0000FFFF, 2, 0, (1, 14, 0, 0xFFFF)),
                                (0x7FFF0000, 4, 1, (1, 14, 2, 0x7FFF0000)), (0x84000000, 1, 0, (1, 14, 0, 0x84000000)),
                                (0x83FFFFFE, 4, 0, (1, 14, 0, 0x84000000)), (0xF3FFFFFF, 2, 1, (1, 14, 2, 0xF4000000)),
                                (0xFFFFFFFE, 4, 0, (1, 14, 0, 0x00000000)), (0xFCFFFFFE, 4, 0, (1, 14, 0, 0xFCFFFFFE))):
        b.clear()
        before = bytes(b.ram[0x3FFFFF0:])
        if write:
            b.write(va, n, 0x5A5A5A5A)
        else:
            E(b.read(va, n), 0, "lecture fautive %08X : 0" % va)
        E(b.fault(), fault, "faute en %08X (%d octets, %s)" % (va, n, "écriture" if write else "lecture"))
        E(bytes(b.ram[0x3FFFFF0:]), before, "écriture fautive %08X : rien d'écrit" % va)
    b.clear()
    b.read(0x12340000, 1)
    b.read(0x55550000, 1)
    E(b.fault(), (1, 14, 0, 0x12340000), "la première faute de l'instruction est gardée")
    b.clear()
    E(b.host(0x80001234, 0), 0x1234, "mem_host 0x80001234")
    E(b.host(0xF0001234, 1), 0x1234, "mem_host 0xF0001234 (écriture)")
    E(b.host(0xFD000000, 0), -1, "mem_host d'une puce : 0")
    E(b.host(0x12340000, 0), -1, "mem_host d'une page absente : 0")
    E(b.lib.m_phys(0x83456789), 0x03456789, "MmGetPhysicalAddress 0x83456789")
    E(b.lib.m_phys(0xF3456789), 0x03456789, "MmGetPhysicalAddress 0xF3456789")
    E(b.lib.m_phys(0xFD000010), 0, "MmGetPhysicalAddress d'une puce")
    E(b.lib.m_prot(0x80000000), RW, "MmQueryAddressProtect de la fenêtre")
    E(b.lib.m_prot(0xFD000000), RW | NOCACHE, "MmQueryAddressProtect d'une puce")
    E(b.lib.m_prot(0x12340000), 0, "MmQueryAddressProtect d'une adresse absente")
    # mem_get, mem_put, mem_fill through the windows; devices count as absent.
    data = bytes(r.getrandbits(8) for _ in range(10000))
    E(b.put(0x80123F00, data), 1, "mem_put dans la fenêtre")
    E(b.get(0xF0123F00, len(data)), (1, data), "mem_get par l'autre fenêtre")
    E(b.lib.m_fill(0x80123F00, 0x1A7, 100), 1, "mem_fill")
    E(b.get(0x80123F00, 100), (1, b"\xA7" * 100), "mem_fill : l'octet bas de la valeur")
    E(b.get(0xFD000000, 4)[0], 0, "mem_get d'une puce : refusé")
    E(b.put(0xFD000000, b"1234"), 0, "mem_put d'une puce : refusé")
    E(b.get(0x83FFFFF0, 32)[0], 0, "mem_get au-delà de la fenêtre : refusé")
    E(b.get(0x83FFFFF0, 16), (1, bytes(b.ram[RAM_BYTES - 16:])), "mem_get jusqu'au bout de la fenêtre")
    buf = ctypes.create_string_buffer(b"\xEE" * 0x3000, 0x3000)
    E(b.lib.m_put_count(0x83FFE800, buf, 0x3000), 0x1800, "mem_put s'arrête à la première page refusée")
    E(b.lib.m_mapio(0xFD000000, 0x1000, RW), 0xFD000000, "MmMapIoSpace de la NV2A")
    E(b.lib.m_mapio(0xFEC00000, 0x2000, RW), 0, "MmMapIoSpace qui passe la fin d'AC97")
    E(b.lib.m_mapio(0xFF000000, 0x01000000, RW), 0xFF000000, "MmMapIoSpace de toute la mémoire flash")
    E(b.lib.m_mapio(0x00001000, 0x1000, RW), 0x80001000, "MmMapIoSpace de la mémoire")
    E(b.lib.m_mapio(0x03FFF000, 0x1000, RW), 0x83FFF000, "MmMapIoSpace de la dernière page")
    E(b.lib.m_mapio(0x03FFF000, 0x1001, RW), 0, "MmMapIoSpace au-delà de la mémoire")
    E(b.lib.m_mapio(0x10000000, 0x1000, RW), 0, "MmMapIoSpace de rien")
    E(b.lib.m_mapio(0xFFFFFFFF, 2, RW), 0, "MmMapIoSpace qui tourne à 4 Gio")
    E(b.lib.m_mapio(0x1000, 0, RW), 0, "MmMapIoSpace de 0 octet")
    # A page that holds translated code (later): written by the slow path, not by the fast path.
    b.pages[0x80500] |= P_CODE
    E(b.host(0x80500010, 1), -1, "mem_host d'une page de code, en écriture : 0")
    E(b.host(0x80500010, 0), 0x500010, "mem_host d'une page de code, en lecture")
    b.clear()
    b.write(0x80500010, 4, 0xCAFEF00D)
    E((b.fault()[0], b.read(0x80500010, 4)), (0, 0xCAFEF00D), "écriture dans une page de code : faite")
    b.pages[0x80500] &= ~P_CODE & M32
    E(b.guards(), True, "zones de garde intactes")


# ================================================================ the slow path against a model

def essai_chemin_lent(b, r, bilan, turns=20000):
    b.start()
    E = bilan.eq
    R = 0x00400000
    E(b.valloc(R, 16 * PAGE, RESERVE, RW), (S["SUCCESS"], R, 16 * PAGE), "réserve du modèle")
    plan = [RW, RW, RO, NOACCESS, None, XRW, X, XR, RW | NOCACHE, RW | WCOMBINE, RO | WCOMBINE, RW, RW, XRW, RW, NOACCESS]
    model = {}
    for p, protect in enumerate(plan):
        if protect is None:
            continue
        data = bytearray(r.getrandbits(8) for _ in range(PAGE))
        E(b.valloc(R + p * PAGE, PAGE, COMMIT, RW)[0], S["SUCCESS"], "engage la page %d" % p)
        E(b.put(R + p * PAGE, data), 1, "remplit la page %d" % p)
        if protect != RW:
            E(b.vprotect(R + p * PAGE, PAGE, protect)[:3], (S["SUCCESS"], R + p * PAGE, PAGE), "protège la page %d" % p)
        model[p] = (protect != NOACCESS, (protect & 0xFF) in (RW, XRW), data)

    def state(va):
        return model.get(((va - R) & M32) >> 12 if va >= R else -1, (False, False, None))

    def expect(va, n, write, value):
        first = min(n, PAGE - (va & 0xFFF))
        parts = [(va, first)] + ([((va + first) & M32, n - first)] if first < n else [])
        for a, _k in parts:
            present, writable, _data = state(a)
            if write and not (present and writable):
                return ("faute", a, 3 if present else 2)
            if not write and not present:
                return ("faute", a, 0)
        if write:
            for i in range(n):
                a = (va + i) & M32
                state(a)[2][a & 0xFFF] = (value >> (8 * i)) & 0xFF
            return ("bon", None)
        return ("bon", sum(state((va + i) & M32)[2][(va + i) & 0xFFF] << (8 * i) for i in range(n)))

    crossings = faults = 0
    for _ in range(turns):
        p = r.randrange(-1, 17)
        off = r.choice((0xFFD, 0xFFE, 0xFFF)) if r.random() < 0.5 else r.randrange(PAGE)
        va = (R + p * PAGE + off) & M32
        n = r.choice((1, 2, 4))
        write = r.random() < 0.5
        value = r.getrandbits(8 * n)
        want = expect(va, n, write, value)
        crossings += (va & 0xFFF) + n > PAGE
        b.clear()
        got = None
        if write:
            b.write(va, n, value)
        else:
            got = b.read(va, n)
        f = b.fault()
        if want[0] == "faute":
            faults += 1
            if not E(f, (1, 14, want[2], want[1]), "faute de %s %d octets en %08X" % ("l'écriture" if write else "la lecture", n, va)):
                break
            if not write:
                E(got, 0, "lecture fautive %08X : 0" % va)
        else:
            if not E(f[0], 0, "%s %d octets en %08X : pas de faute" % ("écriture" if write else "lecture", n, va)):
                break
            if not write and not E(got, want[1], "lecture %d octets en %08X" % (n, va)):
                break
    for p, (_present, _writable, data) in sorted(model.items()):
        E(b.frame_bytes(R + p * PAGE, PAGE), bytes(data), "octets de la page %d après %d accès" % (p, turns))
    E(b.guards(), True, "zones de garde intactes")
    return crossings, faults


# ================================================================ NtAllocateVirtualMemory and its family

def essai_nt(b, r, bilan):
    b.start()
    E = bilan.eq
    OK = S["SUCCESS"]
    gen = b.mem(2)
    E(b.valloc(0, 0x12345, RESERVE, RW), (OK, 0x10000, 0x13000), "réserve sans adresse (de bas en haut)")
    E(b.mem(2) > gen, True, "la génération change avec la table")
    E(int(b.pages[0x10]), P_RESERVED, "page réservée : RESERVED seul")
    E(int(b.pages[0x22]), P_RESERVED, "dernière page réservée")
    E(int(b.pages[0x23]), 0, "page suivante : rien")
    b.clear()
    b.read(0x10000, 4)
    E(b.fault(), (1, 14, 0, 0x10000), "lecture d'une page réservée : faute")
    E(b.valloc(0, 0x1000, RESERVE, RW), (OK, 0x30000, 0x1000), "deuxième réserve : 64 Kio plus loin")
    E(b.valloc(0, 0x10000, RESERVE | TOP_DOWN, RW), (OK, 0x7FFE0000, 0x10000), "réserve de haut en bas")
    E(b.valloc(0, 0x20001, RESERVE | TOP_DOWN, RO), (OK, 0x7FFB0000, 0x21000), "réserve de haut en bas, taille arrondie")
    E(b.valloc(0x456789, 0x1000, RESERVE, RW), (OK, 0x450000, 0x8000), "réserve à une adresse (64 Kio, page)")
    for base, size, what in ((0x457000, 0x1000, "sur une autre"), (0x458000, 0x1000, "dans le même bloc de 64 Kio"),
                             (0x44F000, 0x2000, "qui déborde sur une autre"), (0x400000, 0x60000, "qui en couvre une")):
        gen = b.mem(2)
        E(b.valloc(base, size, RESERVE, RW)[0], S["CONFLICTING_ADDRESSES"], "réserve " + what)
        E(b.mem(2), gen, "réserve refusée : la génération ne change pas")
    E(b.valloc(0x460000, 0x10000, RESERVE, RW), (OK, 0x460000, 0x10000), "réserve d'un bloc entier")
    E(b.valloc(0x470000, 0x1000, RESERVE, RW), (OK, 0x470000, 0x1000), "réserve collée à la précédente")
    free0 = b.mem(0)
    E(b.valloc(0x452345, 0x2000, COMMIT, RW), (OK, 0x452000, 0x3000), "engage : début et fin arrondis aux pages")
    E(b.mem(0), free0 - 3, "engage : trois pages physiques prises")
    E(b.get(0x452000, 0x3000), (1, bytes(0x3000)), "pages engagées : des zéros")
    for base, size, status, what in ((0x500000, 0x1000, "CONFLICTING_ADDRESSES", "hors de toute réserve"),
                                     (0x457000, 0x2000, "CONFLICTING_ADDRESSES", "qui dépasse la réserve"),
                                     (0x456000, 0x10000, "CONFLICTING_ADDRESSES", "sur deux réserves"),
                                     (0x80001000, 0x1000, "INVALID_PARAMETER", "hors de l'espace du programme"),
                                     (0x452000, 0, "INVALID_PARAMETER", "de 0 octet")):
        E(b.valloc(base, size, COMMIT, RW)[0], S[status], "engage " + what)
    for bad in (0, 0x03, 0x06, GUARD, RW | GUARD, NOACCESS | NOCACHE, NOACCESS | WCOMBINE, RW | NOCACHE | WCOMBINE,
                0x800, RO | 0x1000, M32, 0x41, 0x90):
        E(b.valloc(0x452000, 0x1000, COMMIT, bad)[0], S["INVALID_PAGE_PROTECTION"], "protection 0x%X refusée" % bad)
    for bad in (0, TOP_DOWN, NOZERO, DECOMMIT, RELEASE, RESERVE | RESET, COMMIT | 0x40, COMMIT | DECOMMIT,
                RESERVE | RELEASE, M32):
        E(b.valloc(0x452000, 0x1000, bad, RW)[0], S["INVALID_PARAMETER"], "sorte 0x%X refusée" % bad)
    for base, size, what in ((0x1000, 0x1000, "sous 0x10000"), (0x7FFF0000, 0x1000, "au-dessus de 0x7FFEFFFF"),
                             (0x7FFEF000, 0x2000, "qui passe 0x7FFEFFFF"), (0, 0x7FFE0001, "plus grande que l'espace"),
                             (0x10000, M32, "qui tourne à 4 Gio"), (0xFFFF0000, 0x1000, "tout en haut")):
        E(b.valloc(base, size, RESERVE, RW)[0], S["INVALID_PARAMETER"], "réserve " + what)
    E(b.valloc(0, 0x7FFE0000, RESERVE, RW)[0], S["NO_MEMORY"], "réserve de tout l'espace (déjà pris en partie)")
    # Committed again: the bytes stay, the protection changes, no page taken.
    pattern = bytes(r.getrandbits(8) for _ in range(64))
    b.put(0x452000, pattern)
    free1 = b.mem(0)
    E(b.valloc(0x452000, 0x1000, COMMIT, RO), (OK, 0x452000, 0x1000), "engage de nouveau en lecture seule")
    E((b.get(0x452000, 64), b.mem(0)), ((1, pattern), free1), "engage de nouveau : octets gardés, aucune page prise")
    b.clear()
    b.write(0x452010, 4, 1)
    E(b.fault(), (1, 14, 3, 0x452010), "écriture en lecture seule : faute (présente)")
    E(b.valloc(0x452000, 0x1000, COMMIT, WCOPY)[0], OK, "PAGE_WRITECOPY")
    E(b.vquery(0x452000)[1][5], RW, "PAGE_WRITECOPY gardée comme PAGE_READWRITE")
    E(b.valloc(0x452000, 0x1000, COMMIT, XWCOPY | NOCACHE)[0], OK, "PAGE_EXECUTE_WRITECOPY | NOCACHE")
    E(b.vquery(0x452000)[1][5], XRW | NOCACHE, "gardée comme PAGE_EXECUTE_READWRITE | NOCACHE")
    E(b.valloc(0, 0x3000, COMMIT, RW), (OK, 0x40000, 0x3000), "engage sans adresse : réserve aussi")
    E(b.vquery(0x41000)[1][4], COMMIT, "engage sans adresse : pages engagées")
    # Fresh pages are zeros even when the physical memory was not (NOZERO too).
    used = np.unpackbits(b.used.view(np.uint8), bitorder="little")
    for p in np.nonzero(used == 0)[0]:
        b.ram[p * PAGE:(p + 1) * PAGE] = 0xEE
    E(b.valloc(0x460000, 0x4000, COMMIT | NOZERO, RW), (OK, 0x460000, 0x4000), "engage avec NOZERO")
    E(b.get(0x460000, 0x4000), (1, bytes(0x4000)), "engage avec NOZERO : des zéros quand même")
    E(b.valloc(0x46C000, 0x4000, COMMIT, XR), (OK, 0x46C000, 0x4000), "engage sur de la mémoire sale")
    E(b.get(0x46C000, 0x4000), (1, bytes(0x4000)), "engage sur de la mémoire sale : des zéros")
    # Decommit and release.
    E(b.vfree(0x453800, 0x800, DECOMMIT), (OK, 0x453000, 0x1000), "rend une page")
    E((b.vquery(0x453000)[1][4], int(b.pages[0x453])), (RESERVE, P_RESERVED), "page rendue : réservée")
    E(b.vfree(0x454000, 0, DECOMMIT), (OK, 0x454000, 0x4000), "rend jusqu'à la fin de la réserve (taille 0)")
    for base, size, kind, status, what in (
            (0x457000, 0x2000, DECOMMIT, "UNABLE_TO_FREE_VM", "rend au-delà de la réserve"),
            (0x450000, 0x1000, RELEASE, "INVALID_PARAMETER", "libère avec une taille"),
            (0x451000, 0, RELEASE, "FREE_VM_NOT_AT_BASE", "libère loin du début"),
            (0x500000, 0, RELEASE, "MEMORY_NOT_ALLOCATED", "libère hors de toute réserve"),
            (0x500000, 0, DECOMMIT, "MEMORY_NOT_ALLOCATED", "rend hors de toute réserve"),
            (0x450000, 0, 0, "INVALID_PARAMETER", "ni rendre ni libérer"),
            (0x450000, 0, DECOMMIT | RELEASE, "INVALID_PARAMETER", "rendre et libérer"),
            (0x450000, 0, RELEASE | 0x10, "INVALID_PARAMETER", "libère avec un bit de trop"),
            (0x80010000, 0, RELEASE, "INVALID_PARAMETER", "libère la mémoire du noyau"),
            (0x7FFEF000, 0x2000, DECOMMIT, "INVALID_PARAMETER", "rend au-delà de l'espace")):
        E(b.vfree(base, size, kind)[0], S[status], what)
    before, committed = b.mem(0), int(((b.pages[0x450:0x458] & P_RAM) != 0).sum())
    E(b.vfree(0x450123, 0, RELEASE), (OK, 0x450000, 0x8000), "libère (adresse dans la première page)")
    E((b.mem(0), int(b.pages[0x450:0x458].any())), (before + committed, 0), "libérée : pages rendues, entrées vides")
    # NtQueryVirtualMemory: every field, in each state.
    E(b.vquery(0x450000), (OK, (0x450000, 0, 0, 0x10000, MEM_FREE, NOACCESS, 0)), "interroge l'espace libre")
    E(b.vfree(0x460000, 0, DECOMMIT)[0], OK, "rend toute la réserve 0x460000")
    E(b.valloc(0x462000, 0x3000, COMMIT, RW)[0], OK, "engage 3 pages")
    E(b.valloc(0x465000, 0x1000, COMMIT, RO)[0], OK, "engage 1 page en lecture seule")
    E(b.valloc(0x466000, 0x1000, COMMIT, NOACCESS)[0], OK, "engage 1 page sans accès")
    for va, info, what in (
            (0x460000, (0x460000, 0x460000, RW, 0x2000, RESERVE, 0, PRIVATE), "les deux pages réservées"),
            (0x462ABC, (0x462000, 0x460000, RW, 0x3000, COMMIT, RW, PRIVATE), "les trois engagées"),
            (0x465FFF, (0x465000, 0x460000, RW, 0x1000, COMMIT, RO, PRIVATE), "la page en lecture seule"),
            (0x466000, (0x466000, 0x460000, RW, 0x1000, COMMIT, NOACCESS, PRIVATE), "la page sans accès"),
            (0x467000, (0x467000, 0x460000, RW, 0x9000, RESERVE, 0, PRIVATE), "les réservées jusqu'à la fin"),
            (0x46FFFF, (0x46F000, 0x460000, RW, 0x1000, RESERVE, 0, PRIVATE), "la dernière page"),
            (0x7FFEFFFF, (0x7FFEF000, 0x7FFE0000, RW, 0x1000, RESERVE, 0, PRIVATE), "la plus haute page"),
            (0x7FFB0000, (0x7FFB0000, 0x7FFB0000, RO, 0x21000, RESERVE, 0, PRIVATE), "une réserve en lecture seule"),
            (0, (0, 0, 0, 0x10000, MEM_FREE, NOACCESS, 0), "l'adresse 0"),
            (0x23456, (0x23000, 0, 0, 0xD000, MEM_FREE, NOACCESS, 0), "un trou entre deux réserves"),
            (0x471000, (0x471000, 0, 0, 0x7FB3F000, MEM_FREE, NOACCESS, 0), "le grand trou")):
        E(b.vquery(va), (OK, info), "interroge " + what)
    for va in (0x7FFF0000, 0x80000000, M32):
        E(b.vquery(va)[0], S["INVALID_PARAMETER"], "interroge %08X" % va)
    E(b.valloc(0x480000, 0x2000, RESERVE | COMMIT, XR), (OK, 0x480000, 0x2000), "une image (réservée et engagée)")
    E(b.lib.m_mark_image(0x480000), 1, "marquée image")
    E(b.lib.m_mark_image(0x480000), 0, "marquée image deux fois : non")
    E(b.lib.m_mark_image(0x462000), 0, "marquer image hors d'un début : non")
    E(b.vquery(0x481000), (OK, (0x481000, 0x480000, XR, 0x1000, COMMIT, XR, MEM_IMAGE)), "interroge l'image")
    # NtProtectVirtualMemory.
    E(b.vprotect(0x462000, 0x3000, RO), (OK, 0x462000, 0x3000, RW), "protège en lecture seule (avant : lecture-écriture)")
    b.clear()
    b.write(0x463000, 1, 1)
    E((b.fault(), b.read(0x463000, 1)), ((1, 14, 3, 0x463000), 0), "lecture seule : l'écriture faute, la lecture non")
    E(b.vprotect(0x462800, 0x10, XRW), (OK, 0x462000, 0x1000, RO), "protège une page (avant : lecture seule)")
    b.clear()
    b.write(0x462000, 4, 0x11223344)
    E((b.fault()[0], b.read(0x462000, 4)), (0, 0x11223344), "écrite de nouveau")
    for base, size, protect, status, what in (
            (0x461000, 0x2000, RW, "NOT_COMMITTED", "une page réservée"),
            (0x500000, 0x1000, RW, "CONFLICTING_ADDRESSES", "hors de toute réserve"),
            (0x46F000, 0x2000, RW, "CONFLICTING_ADDRESSES", "au-delà de la réserve"),
            (0x462000, 0x1000, RW | GUARD, "INVALID_PAGE_PROTECTION", "avec PAGE_GUARD"),
            (0x462000, 0, RW, "INVALID_PARAMETER", "0 octet"),
            (0x80000000, 0x1000, RW, "INVALID_PARAMETER", "la fenêtre")):
        gen = b.mem(2)
        E(b.vprotect(base, size, protect)[0], S[status], "protège " + what)
        E(b.mem(2), gen, "protection refusée : rien de changé")
    pattern = b.frame_bytes(0x465000, 64)
    E(b.vprotect(0x465000, 0x1000, NOACCESS), (OK, 0x465000, 0x1000, RO), "protège sans accès")
    b.clear()
    b.read(0x465004, 4)
    E(b.fault(), (1, 14, 0, 0x465004), "sans accès : la lecture faute (page absente)")
    E((b.lib.m_prot(0x465000), b.frame_bytes(0x465000, 64)), (0, pattern), "sans accès : MmQueryAddressProtect 0, octets gardés")
    E(b.vprotect(0x466000, 0x1000, RW | WCOMBINE), (OK, 0x466000, 0x1000, NOACCESS), "protège de nouveau (avant : sans accès)")
    E(b.lib.m_prot(0x466000), RW | WCOMBINE, "MmQueryAddressProtect : PAGE_READWRITE | PAGE_WRITECOMBINE")
    # MmSetAddressProtect on user pages: all committed, else nothing.
    E(b.lib.m_setprot(0x462000, 0x3000, RO), 1, "MmSetAddressProtect sur trois pages engagées")
    E([b.lib.m_prot(0x462000 + i * PAGE) for i in range(3)], [RO] * 3, "MmSetAddressProtect fait")
    gen = b.mem(2)
    E(b.lib.m_setprot(0x461000, 0x2000, RW), 0, "MmSetAddressProtect sur une page réservée : rien")
    E((b.lib.m_prot(0x462000), b.mem(2)), (RO, gen), "MmSetAddressProtect refusé : rien de changé")
    E(b.lib.m_setprot(0x462000, 0x1000, 0x800), 0, "MmSetAddressProtect d'une protection inconnue")
    E(b.lib.m_asize(0x460000), 0x10000, "MmQueryAllocationSize d'une réserve")
    E(b.lib.m_asize(0x461000), 0, "MmQueryAllocationSize hors d'un début")
    E(b.guards(), True, "zones de garde intactes")


# ================================================================ running out of memory

def snapshot(b):
    return b.pages.copy(), b.used.copy(), b.mem(0), b.regions()


def same(b, snap):
    pages, used, free, regions = snap
    return (bool((b.pages == pages).all()) and bool((b.used == used).all()) and b.mem(0) == free
            and b.regions() == regions)


def essai_epuisement(b, r, bilan):
    b.start()
    E = bilan.eq
    OK = S["SUCCESS"]
    free0 = b.mem(0)
    snap = snapshot(b)
    E(b.valloc(0, 100 << 20, RESERVE | COMMIT, RW)[0], S["NO_MEMORY"], "réserve et engage 100 Mio")
    E(same(b, snap), True, "100 Mio refusés : rien de laissé")
    E(b.valloc(0x01000000, 1 << 30, RESERVE, RW), (OK, 0x01000000, 1 << 30), "réserve 1 Gio")
    E(b.valloc(0x01000000, 0x2000, COMMIT, RW)[0], OK, "engage 2 pages")
    snap = snapshot(b)
    E(b.valloc(0x01000000, 70 << 20, COMMIT, RW)[0], S["NO_MEMORY"], "engage 70 Mio")
    E(same(b, snap), True, "70 Mio refusés : rien de laissé, les 2 pages gardées")
    free = b.mem(0)
    E(b.valloc(0x01002000, free * PAGE, COMMIT, RW), (OK, 0x01002000, free * PAGE), "engage toutes les pages libres")
    E(b.mem(0), 0, "plus aucune page libre")
    snap = snapshot(b)
    E(b.valloc(0x01800000 + free * PAGE, PAGE, COMMIT, RW)[0], S["NO_MEMORY"], "engage une page de plus")
    E(b.valloc(0, PAGE, RESERVE | COMMIT, RW)[0], S["NO_MEMORY"], "réserve et engage une page")
    E(b.lib.m_calloc(PAGE, 0, M32, 0, RW), 0, "mémoire contiguë : rien")
    E(b.lib.m_salloc(PAGE, RW), 0, "mémoire du système : rien")
    E(same(b, snap), True, "tout refusé : rien de laissé")
    E(b.valloc(0, PAGE, RESERVE, RW)[0], OK, "une réserve sans pages reste possible")
    E(b.vfree(0x01000000, 0, RELEASE), (OK, 0x01000000, 1 << 30), "libère le gigaoctet")
    E(b.mem(0), free0, "pages libres revenues au départ")
    used = np.unpackbits(b.used.view(np.uint8), bitorder="little")
    E(int(used.sum()), RAM_PAGES - free0, "le relevé des pages revenu au départ")
    # Exactly as many regions as the table holds: the next is refused.
    b.start()
    regions = C["XBOX_REGIONS"]
    n = 1
    while n < regions:
        if b.valloc(0, PAGE, RESERVE, RW)[0] != OK:
            break
        n += 1
    E(n, regions, "réserves jusqu'à remplir la table des régions")
    snap = snapshot(b)
    E(b.valloc(0, PAGE, RESERVE, RW)[0], S["NO_MEMORY"], "une réserve de plus : refusée")
    E(b.lib.m_calloc(PAGE, 0, M32, 0, RW), 0, "table pleine : mémoire contiguë refusée")
    E(same(b, snap), True, "table pleine : rien de laissé")
    E(b.guards(), True, "zones de garde intactes")


# ================================================================ contiguous and system memory

def essai_contigue(b, r, bilan):
    E = bilan.eq
    top = GPU_FIRST_PAGE - 1
    count = 0
    for align in (0, 1, 0x800, 0x1000, 0x2000, 0x3000, 0x4000, 0x8000, 0x10000, 0x20000, 0x40000, 0x80000, 0x100000):
        b.start()
        step = 1
        while step * PAGE < align:
            step *= 2
        first = (top - 1) // step * step
        va = b.lib.m_calloc(0x1234, 0, M32, align, RW)
        E(va, CONTIGUOUS + first * PAGE, "MmAllocateContiguousMemoryEx alignée sur 0x%X" % align)
        E([b.lib.m_phys(va + d) for d in (0, 0x123, 0x1FFF)], [va - CONTIGUOUS + d for d in (0, 0x123, 0x1FFF)],
          "MmGetPhysicalAddress = adresse - 0x80000000")
        E((b.lib.m_asize(va), b.lib.m_asize(va + PAGE)), (0x2000, 0), "MmQueryAllocationSize")
        E((b.lib.m_free(va + PAGE), b.lib.m_free(va), b.lib.m_free(va)), (0, 0x2000, 0), "rendue une fois, pas deux")
        count += 1
    b.start()
    for lowest, highest, size, align, want, what in (
            (0x01000000, 0x01FFFFFF, 0x1000, 0, 0x01FFF000, "entre 16 et 32 Mio : la plus haute"),
            (0x01000000, 0x01000FFF, 0x1000, 0, 0x01000000, "une seule page possible"),
            (0x01000000, 0x01000FFF, 0x2000, 0, None, "pas la place"),
            (0x01000001, 0x01001FFF, 0x1000, 0, 0x01001000, "plus basse non alignée"),
            (0x01000000, 0x01001FFE, 0x1000, 0, 0x01000000, "plus haute au milieu d'une page"),
            (0x02000000, 0x01000000, 0x1000, 0, None, "bornes à l'envers"),
            (0, 0x00000FFE, 0x1000, 0, None, "moins d'une page"),
            (0, 0x0004FFFF, 0x1000, 0, None, "seulement des pages gardées"),
            (0x03FF0000, M32, 0x1000, 0, None, "seulement les pages de la puce graphique"),
            (0, M32, 0, 0, None, "0 octet"),
            (0, M32, M32, 0, None, "4 Gio"),
            (0, M32, 0x1000, 0x80000000, None, "alignée sur 2 Gio"),
            (0, M32, 0x1000, 0x80000001, None, "alignée au-delà de 2 Gio")):
        va = b.lib.m_calloc(size, lowest, highest, align, RW)
        E(va, 0 if want is None else CONTIGUOUS + want, "mémoire contiguë : " + what)
        if va:
            E(b.lib.m_free(va), size, "rendue : " + what)
    # Not cleared; the system's memory is.
    va = b.lib.m_calloc(0x3000, 0, M32, 0, RW)
    pattern = bytes(r.getrandbits(8) for _ in range(0x3000))
    E(b.put(va, pattern), 1, "remplit la mémoire contiguë")
    E(b.lib.m_free(va), 0x3000, "rendue")
    E(b.lib.m_calloc(0x3000, 0, M32, 0, RW), va, "reprise à la même place")
    E(b.get(va, 0x3000), (1, pattern), "mémoire contiguë : pas effacée")
    E(b.lib.m_free(va), 0x3000, "rendue encore")
    stats = b.stats()
    sva = b.lib.m_salloc(0x3000, RW)
    E(sva, va, "MmAllocateSystemMemory : la même place (du haut)")
    E(b.get(sva, 0x3000), (1, bytes(0x3000)), "mémoire du système : des zéros")
    E((b.stats()[2], b.stats()[6]), (stats[2] - 3, stats[6] + 3), "statistiques : pages libres et pages du système")
    E(b.lib.m_free(sva), 0x3000, "mémoire du système rendue")
    # Its protection, set and given back.
    va = b.lib.m_calloc(0x2000, 0, M32, 0, RW | WCOMBINE)
    E(b.lib.m_prot(va), RW | WCOMBINE, "protection donnée à l'allocation")
    E(b.lib.m_setprot(va, 0x2000, RO), 1, "MmSetAddressProtect en lecture seule")
    b.clear()
    b.write(va + 0x1000, 4, 7)
    E((b.fault(), b.lib.m_prot(va + 0x1FFF)), ((1, 14, 3, va + 0x1000), RO), "lecture seule : l'écriture faute")
    E(b.lib.m_setprot(va, 0x1000, NOACCESS), 1, "MmSetAddressProtect sans accès")
    b.clear()
    b.read(va, 1)
    E(b.fault(), (1, 14, 0, va), "sans accès : la lecture faute")
    E(b.lib.m_free(va), 0x2000, "rendue")
    E([int(b.pages[(va >> 12) + i]) for i in range(2)],
      [((va - CONTIGUOUS) + i * PAGE) | P_PRESENT | P_WRITE | P_RAM for i in range(2)], "rendue : pages de nouveau en lecture-écriture")
    va = b.lib.m_calloc(0x1000, 0, M32, 0, 0)
    E((va != 0, b.lib.m_prot(va)), (True, RW), "protection 0 : lecture-écriture")
    b.lib.m_free(va)
    # The big ones.
    big = b.lib.m_calloc(32 << 20, 0, M32, 0, RW)
    E(big != 0, True, "32 Mio contigus")
    E(b.lib.m_calloc(32 << 20, 0, M32, 0, RW), 0, "32 Mio de plus : pas la place")
    E(b.lib.m_free(big), 32 << 20, "32 Mio rendus")
    E(b.mem(0), RAM_PAGES - 96, "toutes les pages revenues")
    E(b.guards(), True, "zones de garde intactes")
    return count


def statistics_model(b):
    """MM_STATISTICS as the regions and the page table say it should be."""
    committed = reserved = image = system = 0
    for base, pages, kind, _protect in b.regions():
        entries = b.pages[base >> 12:(base >> 12) + pages]
        if kind == REGION_RESERVED:
            reserved += pages
            committed += int(((entries & P_RAM) != 0).sum())
        elif kind == REGION_IMAGE:
            image += int(((entries & P_RAM) != 0).sum())
        elif kind == REGION_SYSTEM:
            system += pages
    return (36, RAM_PAGES, b.mem(0), committed * PAGE, reserved * PAGE, 0, system, 0, image)


def essai_statistiques(b, r, bilan):
    b.start()
    E = bilan.eq
    E(b.stats(), (36, RAM_PAGES, RAM_PAGES - 96, 0, 0, 0, 64, 0, 0), "statistiques au départ")
    turns = 0
    for _ in range(400):
        what = r.randrange(6)
        if what == 0:
            b.valloc(0, r.randrange(1, 1 << 22), RESERVE | (COMMIT if r.random() < 0.5 else 0), RW)
        elif what == 1:
            regions = [g for g in b.regions() if g[0] < CONTIGUOUS]
            if regions:
                g = r.choice(regions)
                b.valloc(g[0] + r.randrange(g[1]) * PAGE, r.randrange(1, 8) * PAGE, COMMIT, r.choice(VALID_PROTECTS))
        elif what == 2:
            regions = [g for g in b.regions() if g[0] < CONTIGUOUS]
            if regions:
                g = r.choice(regions)
                b.vfree(g[0], 0, RELEASE if r.random() < 0.5 else DECOMMIT)
        elif what == 3:
            b.lib.m_salloc(r.randrange(1, 1 << 18), RW)
        elif what == 4:
            b.lib.m_calloc(r.randrange(1, 1 << 18), 0, M32, 0, RW)
        else:
            regions = [g for g in b.regions() if g[0] < CONTIGUOUS and g[2] == REGION_RESERVED]
            if regions:
                b.lib.m_mark_image(r.choice(regions)[0])
        turns += 1
        if turns % 20 == 0 and not E(b.stats(), statistics_model(b), "statistiques après %d opérations" % turns):
            break
    E(b.stats(), statistics_model(b), "statistiques à la fin")
    return turns


# ================================================================ the devices and the ports

def essai_puces(b, r, bilan):
    b.start()
    E = bilan.eq
    NV2A = C["XBOX_NV2A"]
    E(b.read(C["XBOX_NV2A_PMC_BOOT_0"], 4), C["MEMI_NV2A_IDENTITY"], "identité de la NV2A")
    E(b.read(C["XBOX_NV2A_PMC_BOOT_0"] + 2, 2), C["MEMI_NV2A_IDENTITY"] >> 16, "identité, 2 octets du haut")
    start = C["XBOX_NV2A_PCRTC_START"]
    b.write(start, 4, 0x01234560)
    E((b.video(5), b.video(6), b.read(start, 4)), (0x01234560, 1, 0x01234560), "PCRTC_START écrit")
    b.write(start, 2, 0xBEEF)
    E((b.video(5), b.video(6)), (0x0123BEEF, 2), "PCRTC_START, 2 octets mêlés")
    b.write(start + 2, 1, 0x77)
    E((b.video(5), b.video(6)), (0x0177BEEF, 3), "PCRTC_START, 1 octet mêlé")
    put, get = C["XBOX_NV2A_DMA_PUT"], C["XBOX_NV2A_DMA_GET"]
    b.write(put, 4, 0x00012340)
    E((b.mem(3), b.mem(4), b.read(get, 4), b.read(put, 4)), (0x12340, 0x12340, 0x12340, 0x12340), "DMA_PUT puis DMA_GET")
    b.write(get, 4, 0x500)
    E((b.read(get, 4), b.mem(4)), (0x500, 0x500), "DMA_GET écrit")
    t0, t1 = C["XBOX_NV2A_PTIMER_TIME_0"], C["XBOX_NV2A_PTIMER_TIME_1"]
    last = -1
    for cycles in (0, 1, 11, 23, 733333333, 2 ** 32 + 5, 3 * 2 ** 32 - 1, 2 ** 40 + 12345, 2 ** 50 + 7, 2 ** 56):
        b.lib.m_cycles_set(cycles)
        ns = cycles * 15 // 11
        got = (b.read(t1, 4), b.read(t0, 4))
        E(got, ((ns >> 32) & M32, ns & 0xFFFFFFE0), "PTIMER après %d cycles" % cycles)
        now = (got[0] << 32) | got[1]
        E(now >= last, True, "PTIMER avance")
        last = now
    intr = C["XBOX_NV2A_PCRTC_INTR"]
    seen = []
    for action, value in (("lit", 0), ("vbl", 1), ("lit", 0), ("ecrit", 1), ("lit", 0), ("vbl", 2), ("lit", 0),
                          ("ecrit", 0), ("lit", 0), ("ecrit", 0xFFFFFFFE), ("lit", 0), ("ecrit", 1), ("lit", 0)):
        if action == "vbl":
            b.video_set(7, value)
        elif action == "ecrit":
            b.write(intr, 4, value)
        else:
            seen.append(b.read(intr, 4))
    E(seen, [0, 1, 0, 1, 1, 1, 0], "PCRTC_INTR : bit 0 à chaque image, effacé en écrivant 1")
    E(b.mem(5), 0, "crtc_intr suit")
    # Unknown registers: what was written is read back, 1 and 2-byte writes mixed in.
    model = {}
    reads = writes = 0
    windows = [w for w in DEVICE_WINDOWS if w[0] != C["XBOX_FLASH"]]
    known = {C["XBOX_NV2A_PMC_BOOT_0"], put, get, t0, t1, intr, start}
    addresses = []
    while len(addresses) < 500:
        base, size = r.choice(windows)
        a = base + r.randrange(size // 4) * 4
        if a not in known and a not in addresses and not 0xFD100000 <= a < 0xFD102000:   # (kept for the next ones)
            addresses.append(a)
    d0, w0 = b.mem(7), b.mem(8)
    for _ in range(5000):
        a = r.choice(addresses) + r.randrange(4)
        n = r.choice((1, 2, 4))
        if (a & 3) + n > 4 and (a & ~3) + 4 not in addresses:
            continue                        # (its neighbour may be a known register)
        if r.random() < 0.5:
            v = r.getrandbits(8 * n)
            b.write(a, n, v)
            writes += 1
            for i in range(n):
                model[a + i] = (v >> (8 * i)) & 0xFF
        else:
            want = sum(model.get(a + i, 0) << (8 * i) for i in range(n))
            reads += 1
            if not E(b.read(a, n), want, "registre %08X, %d octets" % (a, n)):
                break
            E(b.mem(11), a, "dernier registre touché")
    E((b.mem(7) - d0, b.mem(8) - w0), (reads, writes), "accès aux puces comptés")
    E(b.mem(64 + C["MEMI_OWN_EVICTED"]), 0, "aucune cellule reprise")
    b.write(0xFD100002, 4, 0xAABBCCDD)
    E((b.read(0xFD100000, 4), b.read(0xFD100004, 4)), (0xCCDD0000, 0x0000AABB), "mot à cheval sur deux registres")
    b.write(0xFD100FFE, 4, 0x11223344)
    E((b.read(0xFD100FFC, 4), b.read(0xFD101000, 4)), (0x33440000, 0x00001122), "mot à cheval sur deux pages de la puce")
    flash = C["XBOX_FLASH"]
    b.write(flash + 0x100, 4, 0x12345678)
    E((b.read(flash + 0x100, 4), b.read(0xFFFFFFFC, 4)), (0, 0), "mémoire flash : des zéros, écritures oubliées")
    E(b.fault()[0], 0, "aucune faute sur les puces")
    # The I/O ports.
    p0 = (b.mem(9), b.mem(10))
    b.lib.m_port_write(0xCF8, 4, 0x80000810)
    E((b.mem(6), b.lib.m_port_read(0xCF8, 4)), (0x80000810, 0x80000810), "port 0xCF8")
    b.lib.m_port_write(0xCFA, 2, 0x1234)
    E(b.mem(6), 0x12340810, "port 0xCFA, 2 octets")
    E([b.lib.m_port_read(0xCFC, n) for n in (1, 2, 4)], [0xFF, 0xFFFF, M32], "port 0xCFC : aucune carte ne répond")
    b.lib.m_port_write(0xCFC, 4, 0)
    E((b.lib.m_port_read(0xCFE, 2), b.lib.m_port_read(0xCFF, 1)), (0xFFFF, 0xFF), "ports 0xCFE, 0xCFF")
    b.lib.m_port_write(0x60, 1, 0x1AB)
    E((b.lib.m_port_read(0x60, 1), b.lib.m_port_read(0x61, 1)), (0xAB, 0), "port 0x60 relu, 0x61 jamais écrit")
    b.lib.m_port_write(0x8000, 4, 0xDEADBEEF)
    E((b.lib.m_port_read(0x8000, 4), b.lib.m_port_read(0x8000, 2)), (0xDEADBEEF, 0xBEEF), "port 0x8000 relu")
    b.lib.m_port_write(0x10060, 1, 0x42)
    E((b.lib.m_port_read(0x60, 1), b.mem(12)), (0x42, 0x60), "numéro de port pris sur 16 bits")
    E((b.mem(9) - p0[0], b.mem(10) - p0[1]), (11, 6), "ports comptés")
    # More registers than cells: the store never fails, the last one written is always read back.
    b.start()
    lost = 0
    for i in range(6000):
        a = C["XBOX_APU"] + 8 * i           # (no known register there)
        b.write(a, 4, i ^ 0x5A5A0000)
        if b.read(a, 4) != i ^ 0x5A5A0000:
            lost += 1
    E(lost, 0, "6000 registres : le dernier écrit toujours relu")
    E((b.mem(64 + C["MEMI_OWN_CELLS"]) <= C["XBOX_MMIO_CELLS"], b.mem(64 + C["MEMI_OWN_EVICTED"]) > 0), (True, True),
      "cellules : au plus 4096, des reprises")
    E(b.guards(), True, "zones de garde intactes")
    return reads, writes


# ================================================================ the picture shown

def essai_image(b, r, bilan):
    b.start()
    E = bilan.eq
    E(b.display(), (0, (0,) * 6), "rien avant AvSetDisplayMode")
    b.video_set(4, 1)
    b.video_set(1, 0x12)
    b.video_set(5, 0x00100000)
    E(b.display(), (1, (0x100000, 640, 480, 2560, 0x12, 4)), "A8R8G8B8, pas 0 : 640 x 480")
    for fmt_, n in ((0x1E, 4), (0x10, 2), (0x11, 2), (0x1C, 2)):
        b.video_set(1, fmt_)
        E(b.display(), (1, (0x100000, 640, 480, 640 * n, fmt_, n)), "format 0x%X" % fmt_)
    for fmt_ in (0x13, 0, 0x20, M32):
        b.video_set(1, fmt_)
        E(b.display()[0], 0, "format inconnu 0x%X" % fmt_)
    b.video_set(1, 0x12)
    for pitch, want in ((5120, (1280, 720)), (2880, (720, 480)), (2896, (724, 720)), (5124, (1281, 1080)),
                        (8192, (1920, 1080)), (4, (1, 480)), (7, (1, 480)), (3, None), (8193, None)):
        b.video_set(2, pitch)
        got = b.display()
        if want is None:
            E(got[0], 0, "pas %d : rien" % pitch)
        else:
            E((got[0], got[1][1], got[1][2], got[1][3]), (1, want[0], want[1], pitch), "pas %d" % pitch)
    b.video_set(2, 2560)
    for crtc, want in ((RAM_BYTES - 2560 * 100, (RAM_BYTES - 2560 * 100, 100)), (RAM_BYTES - 2560, (RAM_BYTES - 2560, 1)),
                       (RAM_BYTES - 2561, (RAM_BYTES - 2561, 1)), (RAM_BYTES - 2559, None), (RAM_BYTES - 100, None),
                       (0x80200000, (0x200000, 480)), (0xF0000123, (0x123, 480)), (0xFFFFFFFF, None)):
        b.video_set(5, crtc)
        got = b.display()
        if want is None:
            E(got[0], 0, "départ %08X : pas une ligne" % crtc)
        else:
            E((got[0], got[1][0], got[1][2]), (1, want[0], want[1]), "départ %08X" % crtc)
    b.video_set(4, 0)
    b.video_set(5, 0)
    b.write(C["XBOX_NV2A_PCRTC_START"], 4, 0x80300000)
    E(b.display(), (1, (0x300000, 640, 480, 2560, 0x12, 4)), "sans AvSetDisplayMode, après PCRTC_START")


# ================================================================ the invariants, and 100 000 random calls

INTERESTING = [0, 1, 0xFFF, 0x1000, 0xFFFF, 0x10000, 0x10001, 0x12345, 0x7FFEFFFF, 0x7FFF0000, 0x7FFEF000,
               0x7FFE0000, 0x80000000, 0x80010000, 0x8004FFFF, 0x83FFFFFF, 0x83FFF000, 0x84000000, 0xEFFFFFFF,
               0xF0000000, 0xF3FFFFFF, 0xFD000000, 0xFD003240, 0xFD600800, 0xFD600100, 0xFE800000, 0xFEC00000,
               0xFED00000, 0xFED08000, 0xFEF00000, 0xFF000000, 0xFFFFF000, 0xFFFFFFFC, 0xFFFFFFFF]


def invariants(b, devices):
    """Every rule the page table, the bitmap and the regions must keep; the broken ones' names."""
    broken = []
    P = b.pages.copy()
    code = (P >> 8) & 15
    writable = np.isin(code, WRITABLE_CODES)
    ram = (P & P_RAM) != 0
    if ((P[ram] & 0xFFFFF000) >= RAM_BYTES).any():
        broken.append("un cadre hors de la mémoire")
    if (ram & (((P & P_PRESENT) != 0) != (code != 1))).any():
        broken.append("PRESENT ne suit pas la protection")
    if (ram & (((P & P_WRITE) != 0) != writable)).any():
        broken.append("WRITE ne suit pas la protection")
    user = P[USER_LOWEST >> 12:(USER_HIGHEST >> 12) + 1]
    uram = (user & P_RAM) != 0
    if not ((user == 0) | (user == P_RESERVED) | (uram & ((user & (P_DEVICE | P_RESERVED)) == 0))).all():
        broken.append("une entrée de l'espace du programme d'une autre sorte")
    frames = (user[uram] & RAM_FRAME) >> 12
    if len(np.unique(frames)) != len(frames):
        broken.append("une page physique donnée deux fois")
    idx = np.arange(RAM_PAGES, dtype=np.uint32)
    for first in (CONTIGUOUS >> 12, COMBINED >> 12):
        w = P[first:first + RAM_PAGES]
        if ((w & P_RAM) == 0).any() or ((w & 0xFFFFF000) != (idx << 12)).any():
            broken.append("une fenêtre abîmée")
    if (P[devices[0]] != devices[1]).any():
        broken.append("une page de puce changée")
    rest = np.ones(1 << 20, bool)
    rest[USER_LOWEST >> 12:(USER_HIGHEST >> 12) + 1] = False
    rest[CONTIGUOUS >> 12:(CONTIGUOUS >> 12) + RAM_PAGES] = False
    rest[COMBINED >> 12:(COMBINED >> 12) + RAM_PAGES] = False
    rest[devices[0]] = False
    if P[rest].any():
        broken.append("une entrée hors des fenêtres et de l'espace du programme")
    regions = b.regions()
    inside = np.zeros(len(user), bool)
    window_pages = []
    last_end = -1
    for base, pages, kind, _protect in regions:
        if pages == 0 or base <= last_end:
            broken.append("régions dans le désordre ou vides")
            break
        last_end = base + pages * PAGE - 1
        if kind in (REGION_RESERVED, REGION_IMAGE):
            if base < USER_LOWEST or last_end > USER_HIGHEST or base & 0xFFFF:
                broken.append("une réserve hors de l'espace du programme")
                break
            inside[(base - USER_LOWEST) >> 12:((base - USER_LOWEST) >> 12) + pages] = True
        elif kind in (REGION_CONTIGUOUS, REGION_SYSTEM):
            if base < CONTIGUOUS or last_end >= CONTIGUOUS + RAM_BYTES:
                broken.append("une allocation hors de la fenêtre")
                break
            window_pages.append(np.arange((base - CONTIGUOUS) >> 12, ((base - CONTIGUOUS) >> 12) + pages))
        else:
            broken.append("une région d'une sorte inconnue")
    if ((user != 0) & ~inside).any():
        broken.append("une page hors de toute réserve")
    if (inside & (user == 0)).any():
        broken.append("une page de réserve vide")
    want = np.zeros(RAM_PAGES, bool)
    want[:80] = True                    # the first 64 KiB and the kernel's area
    want[GPU_FIRST_PAGE:] = True        # the graphics chip's instance memory
    taken = np.concatenate(window_pages) if window_pages else np.zeros(0, np.int64)
    kernel_area = (taken >= 16) & (taken < 80)          # (the kernel's own region: kept pages, rightly)
    if want[frames].any() or want[taken[~kernel_area]].any():
        broken.append("une page physique gardée donnée")
    if len(taken) and np.isin(frames, taken).any():
        broken.append("une page physique à la fois du programme et du noyau")
    if len(np.unique(taken)) != len(taken):
        broken.append("deux allocations du noyau sur une même page")
    want[frames] = True
    want[taken] = True
    used = np.unpackbits(b.used.view(np.uint8), bitorder="little").astype(bool)
    if (used != want).any():
        broken.append("le relevé des pages ne suit pas les pages données")
    if b.mem(0) != RAM_PAGES - int(used.sum()):
        broken.append("le compte des pages libres")
    if b.stats() != statistics_model(b):
        broken.append("les statistiques")
    return broken


def device_pages(b):
    idx = np.concatenate([np.arange(base >> 12, min((base + size) >> 12, 1 << 20)) for base, size in DEVICE_WINDOWS])
    return idx, b.pages[idx].copy()


def essai_hasard(b, r, bilan, calls=100_000):
    b.start()
    devices = device_pages(b)
    buf = ctypes.create_string_buffer(1 << 20)
    counts = Counter()
    recent = [0x10000, 0x80010000]
    statuses = Counter()

    def address():
        k = r.random()
        if k < 0.35:
            return (r.choice(recent) + r.choice((0, 0, 0, 0x1000, -0x1000, 0x10000, r.randrange(-0x20000, 0x20000)))) & M32
        if k < 0.5:
            return r.choice(INTERESTING)
        if k < 0.75:
            return r.randrange(0x10000, 0x80000000)
        return r.getrandbits(32)

    def size(most=M32):
        k = r.random()
        if k < 0.3:
            v = r.randrange(0, 0x3000)
        elif k < 0.55:
            v = r.randrange(0, 0x100000)
        elif k < 0.7:
            v = r.choice((0, 1, 0xFFF, 0x1000, 0x1001, 0xFFFF, 0x10000, 0x7FFE0000, 0x7FFF0000, 0x80000000, M32))
        elif k < 0.9:
            v = r.randrange(0, 0x04000000)
        else:
            v = r.getrandbits(32)
        return min(v, most)

    def kind(free=False):
        if r.random() < 0.1:
            return r.getrandbits(32)
        bits = (DECOMMIT, RELEASE) if free else (COMMIT, RESERVE)
        v = 0
        for bit in bits + (TOP_DOWN, NOZERO, RESET, 0x40, DECOMMIT if not free else COMMIT):
            if r.random() < (0.6 if bit in bits else 0.05):
                v |= bit
        return v

    def protection():
        k = r.random()
        if k < 0.8:
            return r.choice(VALID_PROTECTS)
        if k < 0.9:
            return r.choice(VALID_PROTECTS) | r.choice((NOCACHE, WCOMBINE, GUARD, NOCACHE | WCOMBINE))
        return r.getrandbits(32) & r.choice((0xFF, 0x7FF, M32))

    started = time.perf_counter()
    for call in range(1, calls + 1):
        op = r.random()
        if op < 0.22:
            st, base, n = b.valloc(address() if r.random() < 0.6 else 0, size(), kind(), protection())
            statuses["alloc " + STATUS_NAME.get(st, hex(st))] += 1
            if st == S["SUCCESS"]:
                recent.append(base)
            counts["NtAllocateVirtualMemory"] += 1
        elif op < 0.34:
            base = r.choice(recent) if r.random() < 0.7 else address()
            st = b.vfree(base, size() if r.random() < 0.4 else 0, kind(free=True))[0]
            statuses["free " + STATUS_NAME.get(st, hex(st))] += 1
            counts["NtFreeVirtualMemory"] += 1
        elif op < 0.40:
            b.vprotect(address(), size(), protection())
            counts["NtProtectVirtualMemory"] += 1
        elif op < 0.45:
            b.vquery(address())
            counts["NtQueryVirtualMemory"] += 1
        elif op < 0.49:
            va = b.lib.m_calloc(size(), r.getrandbits(32) if r.random() < 0.3 else 0,
                                r.getrandbits(32) if r.random() < 0.5 else M32,
                                r.choice((0, 0x1000, 0x10000, r.getrandbits(32))), protection())
            if va:
                recent.append(va)
            counts["MmAllocateContiguousMemoryEx"] += 1
        elif op < 0.52:
            va = b.lib.m_salloc(size(), protection())
            if va:
                recent.append(va)
            counts["MmAllocateSystemMemory"] += 1
        elif op < 0.56:
            b.lib.m_free(r.choice(recent) if r.random() < 0.7 else address())
            counts["mem_free"] += 1
        elif op < 0.58:
            b.lib.m_asize(address())
            b.lib.m_phys(address())
            b.lib.m_prot(address())
            counts["MmQuery*"] += 1
        elif op < 0.61:
            b.lib.m_setprot(address(), size(), protection())
            counts["MmSetAddressProtect"] += 1
        elif op < 0.62:
            b.lib.m_mapio(r.getrandbits(32), size(), RW)
            b.stats()
            counts["MmMapIoSpace"] += 1
        elif op < 0.80:
            n = r.choice((1, 2, 4, 3, 0, 5))
            b.clear()
            if r.random() < 0.5:
                b.read(address(), n)
            else:
                b.write(address(), n, r.getrandbits(32))
            counts["mem_read/mem_write"] += 1
        elif op < 0.88:
            n = size(1 << 20)
            if r.random() < 0.5:
                b.lib.m_get(address(), buf, n)
            else:
                b.lib.m_put(address(), buf, n)
            counts["mem_get/mem_put"] += 1
        elif op < 0.90:
            b.lib.m_fill(address(), r.getrandbits(32), size() if r.random() < 0.05 else size(1 << 20))
            counts["mem_fill"] += 1
        elif op < 0.93:
            b.host(address(), r.getrandbits(1))
            counts["mem_host"] += 1
        elif op < 0.96:
            port = r.choice((0xCF8, 0xCFC, 0xCFE, 0x60, r.getrandbits(16), r.getrandbits(32)))
            if r.random() < 0.5:
                b.lib.m_port_read(port, r.choice((1, 2, 4, 0, 7)))
            else:
                b.lib.m_port_write(port, r.choice((1, 2, 4, 0, 7)), r.getrandbits(32))
            counts["ports"] += 1
        elif op < 0.98:
            b.video_set(r.randrange(8), r.choice((0, 1, 0x12, 0x1E, 0x11, r.getrandbits(32), r.randrange(9000))))
            b.lib.m_cycles_set(r.getrandbits(r.choice((8, 32, 48, 63))))
            b.display()
            counts["xbox_display"] += 1
        else:
            b.lib.m_mark_image(r.choice(recent))
            counts["memi_mark_image"] += 1
        if len(recent) > 64:
            del recent[:32]
        if call % 50 == 0 and not bilan.ok(b.guards(), "zones de garde abîmées après %d appels" % call):
            break
        if call % 1000 == 0:
            broken = invariants(b, devices)
            if not bilan.ok(not broken, "après %d appels : %s" % (call, ", ".join(broken))):
                break
    elapsed = time.perf_counter() - started
    bilan.ok(b.guards(), "zones de garde à la fin")
    broken = invariants(b, devices)
    bilan.ok(not broken, "invariants à la fin : " + ", ".join(broken))
    return counts, statuses, elapsed


# ================================================================ speed

def essai_vitesse(b, r, bilan):
    """What the processor's slow path and the copies cost on this PC; the console runs such C about 17 times slower
    (PS1.XOA's measure): estimates, not promises."""
    b.start()
    for p in range(256):                                    # (the pages the slow path crosses: plain RAM)
        b.write(0x80100FFE + (p << 12), 4, p)
    rates = {}
    for kind, n, what in ((0, 4_000_000, "lectures à cheval sur deux pages"), (1, 4_000_000, "écritures à cheval"),
                          (2, 4_000_000, "registres de puce lus"), (3, 4_000_000, "registres de puce écrits"),
                          (4, 40_000_000, "lectures du chemin rapide (xbox_read32)"),
                          (5, 40_000_000, "écritures du chemin rapide (xbox_write32)")):
        t = time.perf_counter()
        b.lib.m_bench(kind, n)
        rates[what] = n / (time.perf_counter() - t)
    buf = ctypes.create_string_buffer(32 << 20)
    t = time.perf_counter()
    for _ in range(4):
        b.lib.m_get(0x80000000, buf, 32 << 20)
    rates["octets copiés par mem_get"] = 4 * (32 << 20) / (time.perf_counter() - t)
    bilan.ok(b.guards(), "zones de garde après les mesures")
    return rates


# ================================================================ all

def main():
    seed = int(sys.argv[1]) if len(sys.argv) > 1 else 20261219
    r = random.Random(seed)
    b = construire()
    bilan = Bilan()
    print("Banc de la mémoire : build/memoire/memoire.dll (mem.c, xbe.c, xiso.c), struct xbox de %s octets, graine %d"
          % (thousands(b.lib.m_struct_bytes()), seed))

    def part(title, f, *args):
        before_checks, before_false = bilan.checks, len(bilan.false)
        t = time.perf_counter()
        out = f(b, r, bilan, *args)
        print("%s : %s vérifications, %d fausses (%.1f s)" % (title, thousands(bilan.checks - before_checks),
                                                               len(bilan.false) - before_false, time.perf_counter() - t))
        return out

    part("fenêtres, reflets, fautes d'un espace vide", essai_fenetres)
    crossings, faults = part("chemin lent contre le modèle (20 000 accès)", essai_chemin_lent)
    print("  dont %s à cheval sur deux pages, %s fautes attendues et données" % (thousands(crossings), thousands(faults)))
    part("NtAllocateVirtualMemory, NtFree, NtProtect, NtQuery (tableau des règles)", essai_nt)
    part("mémoire épuisée, table des régions pleine", essai_epuisement)
    aligned = part("mémoire contiguë et du système", essai_contigue)
    print("  %d alignements de 0 à 1 Mio, bornes, effacement, protection, rendue" % aligned)
    turns = part("statistiques", essai_statistiques)
    print("  comparées au modèle toutes les 20 opérations sur %d" % turns)
    reads, writes = part("puces et ports", essai_puces)
    print("  registres inconnus : %s lectures, %s écritures relues contre le modèle" % (thousands(reads), thousands(writes)))
    part("image montrée (xbox_display)", essai_image)
    counts, statuses, elapsed = part("100 000 appels au hasard", essai_hasard)
    print("  %s ; %.0f appels par seconde" % (", ".join("%s %s" % (k, thousands(v)) for k, v in sorted(counts.items())),
                                              100000 / elapsed))
    print("  NtAllocateVirtualMemory : " + ", ".join("%s %s" % (k[6:], thousands(v)) for k, v in sorted(statuses.items())
                                                       if k.startswith("alloc ")))
    print("  NtFreeVirtualMemory : " + ", ".join("%s %s" % (k[5:], thousands(v)) for k, v in sorted(statuses.items())
                                                   if k.startswith("free ")))
    print("  invariants vérifiés tous les 1 000 appels, zones de garde tous les 50 : aucun plantage")
    rates = part("vitesse sur ce PC (la console : environ 17 fois moins)", essai_vitesse)
    for what, rate in rates.items():
        print("  %s : %s par seconde sur le PC, environ %s sur la console"
              % (what, thousands(int(rate)), thousands(int(rate / 17))))
    print("Total : %s vérifications, %d fausses" % (thousands(bilan.checks), len(bilan.false)))
    print("DES ESSAIS SONT FAUX" if bilan.false else "TOUT EST BON")
    return 1 if bilan.false else 0


if __name__ == "__main__":
    sys.exit(main())

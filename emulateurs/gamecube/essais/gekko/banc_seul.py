"""GC.XOA, le processeur : le banc privé (essais/gekko), tant que essais/banc.py et les autres parties n'y sont pas.
src/gekko.c seul et le bus de remplacement (bouchon.c), construits par Zig en bibliothèque et chargés par ctypes,
avec les portes que le plan promet à banc.py (mêmes noms, mêmes sens) et quelques-unes à lui (m_log, m_soon...).
Mêmes aides Python que banc.py : core(), gc_phys(), load_program(), run_program()."""
import ctypes
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
from zig_du_depot import ZIG                       # the repository's compiler (scripts/build.py)
OUT = HERE / "build"
GC_HC_PRINT = 3
printed = []


def _run(command):
    r = subprocess.run(command, capture_output=True, text=True)
    if r.returncode:
        sys.exit(" ".join(command[:3]) + " ...\n" + r.stderr)
    return r


def core(optimise="-O2", name="gekko_seul"):
    """src/gekko.c et le bouchon en bibliothèque ; ses portes avec leurs types."""
    OUT.mkdir(exist_ok=True)
    dll = OUT / (name + ".dll")
    _run([ZIG, "cc", "-shared", optimise, "-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Werror", "-I", str(ROOT / "src"),
          str(ROOT / "src" / "gekko.c"), str(HERE / "bouchon.c"), "-o", str(dll)])
    lib = ctypes.CDLL(str(dll))
    u32, u64, p = ctypes.c_uint32, ctypes.c_uint64, ctypes.c_char_p
    doors = {
        "m_start": ([], None), "m_ipl": ([], None), "m_load": ([u32, p, u32], None), "m_save": ([u32, p, u32], None),
        "m_put": ([u32, p, u32], None), "m_get": ([u32, p, u32], None), "m_read": ([u32, u32], u32),
        "m_write": ([u32, u32, u32], None), "m_go": ([u32, u32], None), "m_run": ([u32], u32), "m_run_all": ([u32], u32),
        "m_continue": ([], None), "m_gpr": ([u32], u32), "m_set_gpr": ([u32, u32], None), "m_fpr": ([u32, u32], u64),
        "m_set_fpr": ([u32, u32, u64], None), "m_spr": ([u32], u32), "m_set_spr": ([u32, u32], None),
        "m_cpu": ([u32], u32), "m_set_cpu": ([u32, u32], None), "m_irq": ([u32], None), "m_translate": ([u32, u32], u32),
        "m_tty": ([], p),
        "m_log_count": ([], u32), "m_log_clear": ([], None), "m_log": ([u32, u32], u32), "m_soon": ([u32], None),
        "m_own": ([u32], u32), "m_wgp": ([u32], u32), "m_end": ([], u32), "m_lc_byte": ([u32], u32),
        "m_lc_set": ([u32, u32], None), "m_exception": ([u32], None), "m_unknown": ([], u32),
    }
    for door, (args, result) in doors.items():
        f = getattr(lib, door)
        f.argtypes = args
        f.restype = result
    return lib


def gc_phys(a):
    """Comme gc_phys de gc.h : les adresses de l'IPL (0x8..., 0x9..., 0xC..., 0xD...) vers la mémoire physique."""
    return a & 0x1FFFFFFF if (a >> 28) in (0x8, 0x9, 0xC, 0xD) else a


def load_program(lib, program):
    lib.m_load(gc_phys(program.origin), bytes(program.code), len(program.code))


def _string(lib, address):
    out = ctypes.create_string_buffer(256)
    lib.m_save(gc_phys(address), out, 256)
    return out.raw.split(b"\0")[0].decode("latin-1")


def run_program(lib, program, entry=None, msr=0x2032, ipl=True, devices=False, most=200000000):
    """Une machine neuve, le programme chargé, lancé à son entrée ; rend l'appel à l'hôte qui l'a arrêté (None si
    les cycles sont épuisés). GC_HC_PRINT est servi (la chaîne de r3 va dans `printed`) et la course continue."""
    lib.m_start()
    if ipl:
        lib.m_ipl()
    load_program(lib, program)
    lib.m_go(program.entry if entry is None else entry, msr)
    spent = 0
    while spent < most:
        slice_ = min(most - spent, 10000000)
        before = lib.m_cpu(10)
        stopped = (lib.m_run_all if devices else lib.m_run)(slice_)
        spent += (lib.m_cpu(10) - before) & 0xFFFFFFFF
        if stopped:
            call = lib.m_cpu(8)
            if call == GC_HC_PRINT:
                printed.append(_string(lib, lib.m_gpr(3)))
                lib.m_continue()
                continue
            return call
    return None

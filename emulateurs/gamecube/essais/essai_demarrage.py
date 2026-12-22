"""GC.XOA : essais du demarrage sans IPL (src/boot.c). Les valeurs attendues sont calculees ici, en Python.

What is tried:
  1. a disc made here (ppc.disc) around a small .dol and an FST of two files, started by the bench's own apploader
     run by the emulated processor: the answer, the boot's counts, the low memory byte for byte, the processor
     (BATs, HIDs, GQRs, MSR, PVR, r1, r2, r13, pc), the apploader's report, bi2.bin and the FST in memory, the
     arena on the FST, the XF's identity rows, the video interface as the IPL leaves it, the host's boot_wait
     called, the stubs; then the program runs to its end and its words are there;
     the host's choice of host calls kept; an FST reserved larger than it is (below bi2.bin, left whole);
  2. a European disc (PAL, the PAL IPL's r2 and r13), a Japanese one, the TV mode forced by the host;
  3. the disc's refusals: none, too short, not a GameCube's, the apploader too large or outside the disc, its entry
     outside itself;
  4. apploaders of ours (essais/demarrage/apploaders.py): many small reads (the program they load then runs), 4096
     reads (the most) and 4097, reads out of MEM1 or past the disc's end, one that never gives back (in bounded
     time), one that never ends by short steps (the whole boot's budget of cycles), one that reads 1 MiB again and
     again (the budget of bytes), one stopped on itself, one that faults (DSI: vector 0x300, where), one with an illegal instruction
     (vector 0x700, where), bad function pointers, close giving an address out of MEM1 or not on a word, another
     host call, the FST's place moving the arena;
  5. .dol files: a good one (four sections, the BSS emptied before them, one section inside it, the entry, r1, the
     TV mode) that then runs; every refusal;
  6. gc_boot_call alone: the result, the reports (printable characters and newlines only, 255 at most), the budget
     (a loop, a branch on itself), a fault (the MSR and the exception vectors put back), another host call, the
     host's choice of host calls kept.
Usage: python essais/essai_demarrage.py [--seul [--mini]]
  --seul: before the devices exist (src/mem.c, hw.c, vi.c), the private build essais/demarrage/seul.py: the bench's
  doors over boot.c, the real processor (src/gekko.c) and stand-ins for the devices (a bus of MEM1 alone);
  --mini: a small stand-in processor instead of gekko.c. Without --seul: banc.core(), the whole machine."""
import ctypes
import struct
import sys
import time
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE / "demarrage"))
sys.path.insert(1, str(HERE))
SEUL = "--seul" in sys.argv[1:]
MINI = "--mini" in sys.argv[1:]
import banc
import ppc
import apploaders as A

MEM1 = 0x01800000
STUBS = 0x81300000
BI2 = 0x817FE000
STACK = 0x816FFFF0
BOOT_MSR = 0x2032
APPLOADER_AT = 0x81200000
APPLOADER_MOST = 0x00100000
R2_NTSC, R13_NTSC, R2_PAL, R13_PAL = 0x81465CC0, 0x81465320, 0x814B5B20, 0x814B4FC0
(OK, NO_DISC, NOT_GAMECUBE, SHORT_DISC, A_SIZE, A_ENTRY, A_READ, A_STUCK, A_FAULT, BAD_ENTRY, DOL_HEADER,
 DOL_SECTION, DOL_ENTRY) = range(13)
CODES = ["OK", "PAS DE DISQUE", "PAS UN DISQUE GAMECUBE", "DISQUE TROP COURT", "APPLOADER TROP GRAND",
         "FONCTION D'APPLOADER HORS DE LUI", "LECTURE REFUSEE", "APPLOADER SANS FIN", "FAUTE DE L'APPLOADER",
         "ENTREE DU JEU HORS DE MEM1", "EN-TETE DU DOL", "SECTION DU DOL", "ENTREE DU DOL"]
INFO = ["kind", "error", "region", "tv_mode", "disc_crc", "apploader_bytes", "apploader_calls", "reads",
        "read_bytes", "entry", "sections", "image_bytes", "fst_at", "fst_bytes", "exception", "exception_pc"]
TIME = 851990400                        # the trials' date: seconds since 1 January 2000
PROGRAM_AT, FUNCTION_AT, DATA_AT = 0x80003100, 0x80005000, 0x80200000
RESULTS = 0x00100000                    # where the program writes its words (physical)

results = []
failed = []                             # the names of the checks found wrong


# ---------------------------------------------------------------- small helpers

def check(name, ok, detail=""):
    results.append(bool(ok))
    if not ok:
        failed.append(name)
    print(("bon : " + name) if ok else ("FAUX : " + name + (" : " + detail if detail else "")))
    return bool(ok)


def code_name(code):
    return CODES[code] if code < len(CODES) else "%d" % code


def check_code(name, got, want):
    return check(name, got == want, "%s au lieu de %s" % (code_name(got), code_name(want)))


def be32(data, at):
    return struct.unpack_from(">I", data, at)[0]


def put32(data, at, value):
    struct.pack_into(">I", data, at, value & 0xFFFFFFFF)


def info(lib):
    return {k: lib.m_boot_info(i) for i, k in enumerate(INFO)}


def check_info(name, lib, want):
    got = info(lib)
    bad = ["%s %#x au lieu de %#x" % (k, got[k], v) for k, v in want.items() if got[k] != v]
    return check(name, not bad, ", ".join(bad))


def read(lib, physical, n):
    out = ctypes.create_string_buffer(n)
    lib.m_save(physical, out, n)
    return out.raw


def load(lib, physical, data):
    lib.m_load(physical, bytes(data), len(data))


def tty(lib):
    return (lib.m_tty() or b"").decode("latin-1")


def call(lib, address, r3, r4, r5, most):
    result = ctypes.c_uint32(0xDEADBEEF)
    code = lib.m_call(address, r3, r4, r5, most, ctypes.byref(result))
    return code, result.value


def differences(got, want, base):
    bad = [i for i in range(min(len(got), len(want))) if got[i] != want[i]]
    if len(got) != len(want):
        return "longueurs %d et %d" % (len(got), len(want))
    return "" if not bad else "%d octets differents, le premier a %#x (%02x au lieu de %02x)" % (
        len(bad), base + bad[0], got[bad[0]], want[bad[0]])


def run_to_end(lib, frames=300):
    """The machine run field after field until a host call stops the processor: (stopped, host call)."""
    for _ in range(frames):
        if lib.m_frame() == 0:
            break
    return lib.m_cpu(7), lib.m_cpu(8)


def low_memory(tv, identity=None, bi2=False, arena=0x81800000, fst=0, fst_max=0, console=3, date=TIME):
    """What the IPL leaves (boot.c, section 1), then the disc's and the apploader's own words."""
    low = bytearray(0x100)
    if identity:
        low[0:0x20] = identity[0:0x20]
    for at, value in ((0x20, 0x0D15EA5E), (0x24, 1), (0x28, MEM1), (0x2C, console), (0x34, arena), (0x38, fst),
                      (0x3C, fst_max), (0xCC, tv), (0xD0, 0x01000000), (0xEC, 0x81800000), (0xF0, MEM1),
                      (0xF4, BI2 if bi2 else 0), (0xF8, 162000000), (0xFC, 486000000)):
        put32(low, at, value)
    os_ = bytearray(0x100)
    struct.pack_into(">Q", os_, 0xD8, (-date * 40500000) & 0xFFFFFFFFFFFFFFFF)   # the system time's adjustment
    return bytes(low), bytes(os_)


def check_low(name, lib, low, os_):
    bad = differences(read(lib, 0, 0x100), low, 0) or differences(read(lib, 0x3000, 0x100), os_, 0x3000)
    vectors = [be32(read(lib, v, 4), 0) for v in (0x300, 0x800, 0xC00)]
    if vectors != [0x4C000064] * 3:
        bad += " vecteurs 0x300/0x800/0xC00 : %s" % ["%08x" % v for v in vectors]
    return check(name, not bad, bad)


def check_processor(name, lib, pc, r2, r13):
    want = {528: 0x80001FFF, 529: 2, 536: 0x80001FFF, 537: 2, 538: 0xC0001FFF, 539: 0x2A}
    bad = []
    for n in range(528, 544):
        if lib.m_spr(n) != want.get(n, 0):
            bad.append("BAT spr %d %#x" % (n, lib.m_spr(n)))
    for n, v in ((1008, 0x0011C464), (920, 0xE0000000), (287, 0x00083214)):
        if lib.m_spr(n) != v:
            bad.append("spr %d %#x au lieu de %#x" % (n, lib.m_spr(n), v))
    bad += ["GQR%d %#x" % (n - 912, lib.m_spr(n)) for n in range(912, 920) if lib.m_spr(n)]
    for what, got, value in (("MSR", lib.m_cpu(1), BOOT_MSR), ("pc", lib.m_cpu(0), pc), ("r1", lib.m_gpr(1), STACK),
                             ("r2", lib.m_gpr(2), r2), ("r13", lib.m_gpr(13), r13)):
        if got != value:
            bad.append("%s %#x au lieu de %#x" % (what, got, value))
    return check(name, not bad, ", ".join(bad))


def check_xf(name, lib):
    rows = [lib.m_gx(2, i) for i in (0x5F4, 0x5F9, 0x5FE)]
    return check(name, rows == [0x3F800000] * 3, "%s" % ["%08x" % v for v in rows])


def check_vi(name, lib, tv):
    """The video interface as the IPL leaves it (boot.c, vi_preset): on in `tv` (DCR ENB, FMT), interlaced, that
    mode's timings (VTR, HTR0, VTO, VTE: a field of 525 or 625 half-lines), DI0 and DI1 allowed at the start of each
    field, no picture read (PICCONF 0). Only on the whole machine (the private bench has no VI)."""
    if SEUL:
        return True
    if tv == 1:
        want = {0x00: 0x11F5, 0x02: 0x0101, 0x04: 0x4B6A, 0x06: 432, 0x0C: 1, 0x0E: 35, 0x10: 0, 0x12: 36,
                0x30: 0x1000 | 313, 0x32: 433, 0x34: 0x1001, 0x36: 1, 0x48: 0}
        field = 432 * 36 * 625
    else:
        want = {0x00: 0x0F06, 0x02: 0x0001, 0x04: 0x4769, 0x06: 429, 0x0C: 3, 0x0E: 24, 0x10: 2, 0x12: 25,
                0x30: 0x1000 | 263, 0x32: 430, 0x34: 0x1001, 0x36: 1, 0x48: 0}
        field = 429 * 36 * 525
    bad = ["VI %#04x %#06x au lieu de %#06x" % (at, lib.m_read(0x0C002000 + at, 2), v) for at, v in want.items()
           if lib.m_read(0x0C002000 + at, 2) != v]
    if lib.m_vi_field_cycles() != field:
        bad.append("demi-image de %d cycles au lieu de %d" % (lib.m_vi_field_cycles(), field))
    return check(name, not bad, ", ".join(bad))


def check_run(name, lib, r2, r13):
    stopped, hostcall = run_to_end(lib)
    words = struct.unpack(">7I", read(lib, RESULTS, 28))
    want = (0x12345678, 0x9ABCDEF0, 0xCAFEBABE, STACK, r2, r13, 0x5EC70001)
    return check(name, stopped == 1 and hostcall == 0 and words == want,
                 "arret %d appel %d mots %s" % (stopped, hostcall, ["%08x" % w for w in words]))


# ---------------------------------------------------------------- the programs

def the_dol():
    """The trials' .dol: the program at 0x80003100, its function at 0x80005000, its data at 0x80200000."""
    program = ppc.assemble(A.program(FUNCTION_AT), PROGRAM_AT)
    function = ppc.assemble(A.FUNCTION, FUNCTION_AT)
    data = struct.pack(">I", 0xCAFEBABE) + bytes((i * 7 + 3) & 0xFF for i in range(0x5C))
    sections = [(PROGRAM_AT, program.code, True), (FUNCTION_AT, function.code, True), (DATA_AT, data, False)]
    return ppc.dol(sections, PROGRAM_AT), sections


DOL, DOL_SECTIONS = the_dol()


def default_requests(image):
    """The reads the bench's apploader asks for, from its description: the 0x20 bytes at 0x420, the .dol's header,
    each section in use, the FST: (length, disc offset)."""
    dol_at, fst_disc, fst_size, fst_max = struct.unpack_from(">IIII", image, 0x420)
    head = image[dol_at:dol_at + 0x100]
    out = [(0x20, 0x420), (0x100, dol_at)]
    for i in range(18):
        if be32(head, 0x90 + 4 * i):
            out.append((be32(head, 0x90 + 4 * i), dol_at + be32(head, 4 * i)))
    if fst_size:
        out.append((fst_size, fst_disc))
    return out


def our_disc(lib, source, name, extra=(), size=0x100000, country=1):
    """A disc around the trials' .dol with an apploader of ours (source at 0x81200000), `extra` bytes written at
    their offsets, `size` bytes at least: (program, image)."""
    program = ppc.assemble(source, APPLOADER_AT)
    image = bytearray(ppc.disc(DOL, apploader_bytes=ppc.apploader(program), country=country))
    if len(image) < size:
        image += bytes(size - len(image))
    for offset, data in extra:
        image[offset:offset + len(data)] = data
    banc.disc_file(lib, bytes(image), name)
    return program, bytes(image)


def fresh(tv=0, force=0, date=TIME):
    lib.m_start()
    lib.m_config(tv, force, 0, date)


# ---------------------------------------------------------------- 1. the bench's own disc

def trial_disc():
    print("-- 1. un disque d'essai demarre par son apploader")
    fresh()
    files = [(b"UN.BIN", bytes(range(256)) * 4), (b"DEUX.DAT", b"GC" * 3000)]
    image = ppc.disc(DOL, files=files)
    banc.disc_file(lib, image, "demarrage-ntsc.gcm")
    started = time.perf_counter()
    code = lib.m_boot_disc()
    spent = time.perf_counter() - started
    check_code("disque NTSC demarre (%.3f s)" % spent, code, OK)
    dol_at, fst_disc, fst_size, fst_max = struct.unpack_from(">IIII", image, 0x420)
    asked = default_requests(image)
    fst = (BI2 - fst_max) & ~31
    loader = be32(image, 0x2454) + be32(image, 0x2458)
    check_info("compte rendu du demarrage (%d lectures, %d octets, FST %#x)" % (len(asked), sum(n for n, _ in asked), fst),
               lib, {"kind": 1, "error": OK, "region": 1, "tv_mode": 0, "disc_crc": zlib.crc32(image[:0x20]),
                     "apploader_bytes": loader, "apploader_calls": len(asked) + 4, "reads": len(asked),
                     "read_bytes": sum(n for n, _ in asked), "entry": PROGRAM_AT, "sections": 0, "image_bytes": 0,
                     "fst_at": fst, "fst_bytes": fst_max, "exception": 0, "exception_pc": 0})
    check_low("memoire basse 0x00-0xFF et 0x3000-0x30FF octet par octet, vecteurs",
              lib, *low_memory(0, image, True, fst, fst, fst_max))
    check_processor("processeur : BAT, HID0, HID2, GQR, PVR, MSR, pc, r1, r2, r13", lib, PROGRAM_AT, R2_NTSC, R13_NTSC)
    check("rapport de l'apploader dans le tty", "APPLOADER D ESSAI\n" in tty(lib), repr(tty(lib)[-80:]))
    fst_bytes = read(lib, banc.gc_phys(fst), fst_size)
    check("FST en memoire egale a celle du disque (%d octets)" % fst_size, fst_bytes == image[fst_disc:fst_disc + fst_size],
          differences(fst_bytes, image[fst_disc:fst_disc + fst_size], banc.gc_phys(fst)))
    check("haut de l'arene sur la FST", be32(read(lib, 0x34, 4), 0) == fst, "%#x" % be32(read(lib, 0x34, 4), 0))
    check("bi2.bin entier en memoire a 0x817FE000, la FST dessous",
          read(lib, 0x017FE000, 0x2000) == image[0x440:0x2440] and banc.gc_phys(fst) + fst_size <= 0x017FE000,
          differences(read(lib, 0x017FE000, 0x2000), image[0x440:0x2440], 0x017FE000))
    check_xf("XF : lignes identite 0x5F4, 0x5F9, 0x5FE", lib)
    check_vi("VI allumee comme l'IPL la laisse (NTSC : DCR, VTR, HTR0, VTO, VTE, DI0, DI1)", lib, 0)
    check("l'hote appele pendant le demarrage (boot_wait) : %d fois, au moins une par appel et par lecture"
          % lib.m_boot_waits(), lib.m_boot_waits() >= 2 * len(asked) + 4, "attendu %d au moins" % (2 * len(asked) + 4))
    stubs = struct.unpack(">3I", read(lib, 0x01300000, 12))
    check("page des bouche-trous a 0x81300000", stubs == (0x04000002, 0x4E800020, 0x04000001), "%s" % ["%08x" % w for w in stubs])
    bad = [hex(a) for a, data, _ in DOL_SECTIONS if read(lib, banc.gc_phys(a), len(data)) != bytes(data)]
    check("sections du .dol chargees par l'apploader", not bad, " ".join(bad))
    check("appels a l'hote laisses comme l'hote les avait (1)", lib.m_cpu(18) == 1 and lib.m_cpu(7) == 0,
          "%d %d" % (lib.m_cpu(18), lib.m_cpu(7)))
    check_run("le programme tourne jusqu'a son appel 0, ses mots sont la", lib, R2_NTSC, R13_NTSC)

    fresh()
    lib.m_hostcalls(0)
    banc.disc_file(lib, image, "demarrage-ntsc.gcm")
    code = lib.m_boot_disc()
    check("demarrage avec les appels a l'hote coupes par l'hote : %s, coupes apres" % code_name(code),
          code == OK and lib.m_cpu(18) == 0, "appels %d" % lib.m_cpu(18))

    fresh()
    wide = ppc.disc(DOL, files=files, fst_max=0x3000)
    banc.disc_file(lib, wide, "demarrage-fst.gcm")
    code = lib.m_boot_disc()
    fst = (BI2 - 0x3000) & ~31
    got = info(lib)
    check("FST reservee plus grande (0x3000) : %s, FST a %#x, %#x octets, arene dessus" % (code_name(code), got["fst_at"], got["fst_bytes"]),
          code == OK and got["fst_at"] == fst and got["fst_bytes"] == 0x3000 and be32(read(lib, 0x34, 4), 0) == fst
          and read(lib, banc.gc_phys(fst), fst_size) == wide[fst_disc:fst_disc + fst_size])
    check("bi2.bin entier sous la FST reservee", read(lib, 0x017FE000, 0x2000) == wide[0x440:0x2440],
          differences(read(lib, 0x017FE000, 0x2000), wide[0x440:0x2440], 0x017FE000))
    return image


# ---------------------------------------------------------------- 2. regions and TV modes

def trial_regions():
    print("-- 2. regions et modes d'image")
    for country, tv, force, want_tv, r2, r13, name in (
            (2, 0, 0, 1, R2_PAL, R13_PAL, "disque europeen : PAL, r2 et r13 de l'IPL PAL"),
            (0, 0, 0, 0, R2_NTSC, R13_NTSC, "disque japonais : NTSC"),
            (2, 0, 1, 0, R2_PAL, R13_PAL, "disque europeen, NTSC impose par l'hote"),
            (1, 1, 1, 1, R2_NTSC, R13_NTSC, "disque americain, PAL impose par l'hote")):
        fresh(tv, force)
        image = ppc.disc(DOL, country=country)
        banc.disc_file(lib, image, "demarrage-region.gcm")
        code = lib.m_boot_disc()
        got = info(lib)
        tv_word = be32(read(lib, 0xCC, 4), 0)
        ok = code == OK and got["region"] == country and got["tv_mode"] == want_tv and tv_word == want_tv
        ok = ok and lib.m_gpr(2) == r2 and lib.m_gpr(13) == r13
        check(name, ok, "%s region %d tv %d 0xCC %d r2 %#x r13 %#x" % (code_name(code), got["region"], got["tv_mode"],
                                                                         tv_word, lib.m_gpr(2), lib.m_gpr(13)))
        check_vi("  la VI allumee comme l'IPL la laisse, en %s" % ("PAL" if want_tv else "NTSC"), lib, want_tv)
        if country == 2 and not force:
            check_run("le programme du disque europeen tourne (r2 et r13 PAL)", lib, R2_PAL, R13_PAL)


# ---------------------------------------------------------------- 3. the disc's refusals

def trial_refusals(image):
    print("-- 3. refus du disque")
    fresh()
    lib.m_disc(None)
    check_code("pas de disque", lib.m_boot_disc(), NO_DISC)
    for n in (0x2000, 0x245F):
        fresh()
        banc.disc_file(lib, image[:n], "demarrage-court.gcm")
        check_code("disque de %#x octets" % n, lib.m_boot_disc(), SHORT_DISC)
    fresh()
    banc.disc_file(lib, ppc.disc(DOL, magic=0x12345678), "demarrage-magie.gcm")
    code = lib.m_boot_disc()
    check_code("mauvais mot magique", code, NOT_GAMECUBE)
    check_info("compte rendu du refus", lib, {"kind": 1, "error": NOT_GAMECUBE, "entry": 0, "reads": 0})
    size = be32(image, 0x2454)
    for name, at, value, cut, want in (
            ("apploader de 1 Mo + 1", 0x2454, 0x00100001, None, A_SIZE),
            ("apploader et sa fin : debordement de 32 bits", 0x2458, 0xFFFFFFF0, None, A_SIZE),
            ("apploader plus long que le disque", None, None, 0x2460 + size - 4, A_SIZE),
            ("entree de l'apploader apres lui", 0x2450, APPLOADER_AT + size, None, A_ENTRY),
            ("entree de l'apploader avant lui", 0x2450, APPLOADER_AT - 4, None, A_ENTRY),
            ("entree de l'apploader pas sur un mot", 0x2450, APPLOADER_AT + 2, None, A_ENTRY)):
        bad = bytearray(image)
        if at is not None:
            put32(bad, at, value)
        if cut is not None:
            bad = bad[:cut]
        fresh()
        banc.disc_file(lib, bytes(bad), "demarrage-refus.gcm")
        check_code(name, lib.m_boot_disc(), want)


# ---------------------------------------------------------------- 4. apploaders of ours

def trial_apploaders():
    print("-- 4. apploaders d'essai")
    program = [(a, bytes(data)) for a, data, _ in DOL_SECTIONS]
    pattern = bytes((i * 131 + (i >> 8) * 17) & 0xFF for i in range(0x10000))
    extra, table, at = [], [], 0x80000
    for address, data in program:                       # the program and its sections, a word at a time
        extra.append((at, data))
        table += [(address + k, 4, at + k) for k in range(0, len(data), 4)]
        at += (len(data) + 0xFF) & ~0xFF
    extra.append((0x90000, pattern))                    # then 64 KiB in 2048 reads of 32 bytes
    table += [(0x80400000 + 32 * k, 32, 0x90000 + 32 * k) for k in range(2048)]
    fresh()
    _, image = our_disc(lib, A.apploader(table), "demarrage-lectures.gcm", extra)
    started = time.perf_counter()
    code = lib.m_boot_disc()
    check_code("%d petites lectures (%.3f s)" % (len(table), time.perf_counter() - started), code, OK)
    check_info("comptes des lectures", lib, {"reads": len(table), "read_bytes": sum(n for _, n, _ in table),
                                             "apploader_calls": len(table) + 4, "entry": PROGRAM_AT, "fst_at": 0,
                                             "fst_bytes": 0})
    check("64 Ko lus par morceaux egaux au disque", read(lib, 0x400000, 0x10000) == pattern,
          differences(read(lib, 0x400000, 0x10000), pattern, 0x400000))
    check("rapport de l'apploader a nous", "APPLOADER A NOUS\n" in tty(lib), repr(tty(lib)[-60:]))
    check_low("memoire basse sans FST : arene sous bi2.bin (0x817FE000)", lib, *low_memory(0, image, True, BI2))
    check_run("le programme charge mot par mot tourne", lib, R2_NTSC, R13_NTSC)

    for n, want in ((4096, OK), (4097, A_STUCK)):
        fresh()
        our_disc(lib, A.apploader([(0x80400000 + 32 * (k % 2048), 32, 0x90000 + 32 * (k % 2048)) for k in range(n)]),
                 "demarrage-limite.gcm", [(0x90000, pattern)])
        code = lib.m_boot_disc()
        check("%d demandes de lecture : %s, %d servies" % (n, code_name(code), info(lib)["reads"]),
              code == want and info(lib)["reads"] == 4096, "attendu %s" % code_name(want))

    fresh()
    _, image = our_disc(lib, A.apploader(), "demarrage-taille.gcm")
    end = len(image)
    for name, table, want in (
            ("lecture qui deborde de MEM1", [(0x817FFFF0, 0x20, 0x90000)], A_READ),
            ("lecture vers les registres (0xCC000000)", [(0xCC000000, 4, 0x90000)], A_READ),
            ("lecture vers une adresse sans MEM1 (0x01800000)", [(0x01800000, 4, 0x90000)], A_READ),
            ("lecture apres la fin du disque", [(0x80400000, 0x20, end - 0x10)], A_READ),
            ("lecture dont la fin deborde 32 bits", [(0x80400000, 0x20, 0xFFFFFFF0)], A_READ),
            ("lecture de 16 Mo hors du disque", [(0x80400000, 0x01000000, 0x10000)], A_READ),
            ("lecture vide au bout exact du disque", [(0x80400000, 0, end)], OK)):
        fresh()
        our_disc(lib, A.apploader(table), "demarrage-lecture.gcm", size=end)
        check_code(name, lib.m_boot_disc(), want)

    fresh()
    program_, _ = our_disc(lib, A.apploader(main_body=A.MAIN_SPINS), "demarrage-sans-fin.gcm")
    started = time.perf_counter()
    code = lib.m_boot_disc()
    spent = time.perf_counter() - started
    turns = lib.m_gpr(6)
    check("apploader sans fin arrete : %s en %.2f s, %d tours (budget de 50 000 000 cycles)" % (code_name(code), spent, turns),
          code == A_STUCK and info(lib)["apploader_calls"] == 3 and abs(turns - 25000000) <= 250000 and spent < 60,
          "appels %d" % info(lib)["apploader_calls"])
    # Le budget de tout le demarrage : un main qui tourne 40 millions de cycles (sous le budget d'un appel) puis
    # demande une lecture vide, sans jamais finir ; arrete quand les appels ont pris 500 millions de cycles en tout.
    fresh()
    our_disc(lib, A.apploader(main_body=A.MAIN_SLOW), "demarrage-lent.gcm")
    started = time.perf_counter()
    code = lib.m_boot_disc()
    spent = time.perf_counter() - started
    got = info(lib)
    cycles = lib.m_cpu(10)
    check("apploader qui ne finit jamais, par petits pas : %s en %.2f s, %d appels, %d lectures, %d millions de cycles"
          % (code_name(code), spent, got["apploader_calls"], got["reads"], cycles // 1000000),
          code == A_STUCK and got["apploader_calls"] == 15 and got["reads"] == 12 and 499000000 <= cycles <= 500000000
          and spent < 60, "attendu 15 appels, 12 lectures, 500 millions de cycles")
    check("l'hote appele pendant ce temps : %d fois (au moins une par million de cycles)" % lib.m_boot_waits(),
          lib.m_boot_waits() >= 500)
    # Le volume lu : 96 Mo en tout au plus (des lectures de 1 Mo d'un disque de 1 Mo).
    fresh()
    our_disc(lib, A.apploader([(0x80400000, 0x00100000, 0)] * 100), "demarrage-volume.gcm", size=0x00100000)
    code = lib.m_boot_disc()
    got = info(lib)
    check("lectures de 1 Mo sans fin : %s apres %d lectures, %d Mo" % (code_name(code), got["reads"], got["read_bytes"] >> 20),
          code == A_STUCK and got["reads"] == 96 and got["read_bytes"] == 96 << 20, "attendu 96 lectures, 96 Mo")
    check("l'hote appele apres chaque lecture et chaque appel : %d fois" % lib.m_boot_waits(),
          lib.m_boot_waits() >= got["reads"] + got["apploader_calls"],
          "attendu %d au moins" % (got["reads"] + got["apploader_calls"]))

    fresh()
    our_disc(lib, A.apploader(entry_body=A.ENTRY_STAYS), "demarrage-sur-place.gcm")
    started = time.perf_counter()
    code = lib.m_boot_disc()
    spent = time.perf_counter() - started
    check("apploader arrete sur lui-meme : %s en %.3f s" % (code_name(code), spent), code == A_STUCK and spent < 5)

    fresh()
    program_, _ = our_disc(lib, A.apploader(main_body=A.MAIN_FAULTS), "demarrage-faute.gcm")
    code = lib.m_boot_disc()
    got = info(lib)
    check("apploader en faute : %s, vecteur %#x a %#x" % (code_name(code), got["exception"], got["exception_pc"]),
          code == A_FAULT and got["exception"] == 0x300 and got["exception_pc"] == program_.symbols["fault"],
          "attendu 0x300 a %#x" % program_.symbols["fault"])
    fresh()
    program_, _ = our_disc(lib, A.apploader(main_body=A.MAIN_ILLEGAL), "demarrage-interdite.gcm")
    code = lib.m_boot_disc()
    got = info(lib)
    check("apploader avec une instruction interdite : %s, vecteur %#x a %#x" % (code_name(code), got["exception"], got["exception_pc"]),
          code == A_FAULT and got["exception"] == 0x700 and got["exception_pc"] == program_.symbols["illegal"],
          "attendu 0x700 a %#x" % program_.symbols["illegal"])
    fresh()
    program_, _ = our_disc(lib, A.apploader(init_body=A.INIT_CALLS_HOST), "demarrage-appel.gcm")
    code = lib.m_boot_disc()
    got = info(lib)
    check("apploader qui fait un autre appel a l'hote : %s, %#x a %#x" % (code_name(code), got["exception"], got["exception_pc"]),
          code == A_FAULT and got["exception"] == 0x700 and got["exception_pc"] == program_.symbols["init"])

    for name, pointers, body in (("init hors de l'apploader", ("0x80001000", "main", "close"), None),
                                 ("main pas sur un mot", ("init", "main+2", "close"), None),
                                 ("close sur la page des bouche-trous", ("init", "main", "0x81300000"), None),
                                 ("entree qui ne donne rien", ("init", "main", "close"), A.ENTRY_GIVES_NOTHING)):
        fresh()
        our_disc(lib, A.apploader(pointers=pointers, entry_body=body), "demarrage-pointeurs.gcm")
        check_code("mauvais pointeur : " + name, lib.m_boot_disc(), A_ENTRY)
    for entry in (0x81800000, 0x80003102, 0xCC000000):
        fresh()
        our_disc(lib, A.apploader(entry=entry), "demarrage-entree.gcm")
        check_code("close donne %#x" % entry, lib.m_boot_disc(), BAD_ENTRY)

    for name, values, arena, fst, size in (
            ("FST posee sous l'arene : l'arene descend dessus", [(0x38, 0x81700000), (0x3C, 0x1234)], 0x81700000, 0x81700000, 0x1234),
            ("arene deja sous la FST : elle reste", [(0x34, 0x81600000), (0x38, 0x81700000), (0x3C, 0x40)], 0x81600000, 0x81700000, 0x40)):
        fresh()
        our_disc(lib, A.apploader(close_body=A.close_writing(PROGRAM_AT, values)), "demarrage-arene.gcm")
        code = lib.m_boot_disc()
        got = info(lib)
        high = be32(read(lib, 0x34, 4), 0)
        check(name, code == OK and high == arena and got["fst_at"] == fst and got["fst_bytes"] == size,
              "%s arene %#x FST %#x %#x" % (code_name(code), high, got["fst_at"], got["fst_bytes"]))


# ---------------------------------------------------------------- 5. .dol files

def dol_with(changes):
    data = bytearray(DOL)
    for at, value in changes:
        put32(data, at, value)
    return bytes(data)


def trial_dol():
    print("-- 5. programmes .dol")
    inside = bytes((0xA0 + i) & 0xFF for i in range(0x40))
    sections = DOL_SECTIONS + [(0x80300040, inside, False)]
    dol = ppc.dol(sections, PROGRAM_AT, bss=(0x80300000, 0x1000))
    fresh(tv=1)
    load(lib, 0x300000, b"\xEE" * 0x1010)
    load(lib, 0, b"\x55" * 0x100)
    load(lib, 0x3000, b"\x66" * 0x100)
    check("gc_dol_check : %d sections" % lib.m_dol_check(dol, len(dol)), lib.m_dol_check(dol, len(dol)) == 4)
    code = lib.m_boot_dol(dol, len(dol))
    check_code(".dol demarre", code, OK)
    image = sum(len(data) for _, data, _ in sections)
    check_info("compte rendu du .dol", lib, {"kind": 2, "error": OK, "region": 0xFF, "tv_mode": 1, "disc_crc": 0,
                                            "apploader_bytes": 0, "apploader_calls": 0, "reads": 0, "read_bytes": 0,
                                            "entry": PROGRAM_AT, "sections": 4, "image_bytes": image, "fst_at": 0,
                                            "fst_bytes": 0, "exception": 0, "exception_pc": 0})
    check_low("memoire basse du .dol (PAL donne par l'hote, pas de bi2)", lib, *low_memory(1))
    check_vi("VI du .dol allumee en PAL (le mode de l'hote)", lib, 1)
    bss = read(lib, 0x300000, 0x1010)
    want = bytes(0x40) + inside + bytes(0x1000 - 0x80) + b"\xEE" * 0x10
    check("BSS videe avant les sections : la section qui y est reste, rien au-dela", bss == want, differences(bss, want, 0x300000))
    bad = [hex(a) for a, data, _ in sections if read(lib, banc.gc_phys(a), len(data)) != bytes(data)]
    check("sections du .dol en memoire", not bad, " ".join(bad))
    check_processor("processeur au depart du .dol", lib, PROGRAM_AT, R2_NTSC, R13_NTSC)
    check_xf("XF : lignes identite apres un .dol", lib)
    check_run("le .dol tourne jusqu'a son appel 0, ses mots sont la", lib, R2_NTSC, R13_NTSC)

    end = len(DOL)
    for name, data, want in (
            ("plus court que l'en-tete", DOL[:0xFF], DOL_HEADER),
            ("sans section", dol_with([(0x90 + 4 * i, 0) for i in range(18)]), DOL_HEADER),
            ("section apres la fin du fichier", dol_with([(0x00, end)]), DOL_SECTION),
            ("section qui deborde de la fin du fichier", dol_with([(0x90, end)]), DOL_SECTION),
            ("section dans l'en-tete", dol_with([(0x00, 0x80)]), DOL_SECTION),
            ("section hors de MEM1", dol_with([(0x48, 0x81800000)]), DOL_SECTION),
            ("section a cheval sur la fin de MEM1", dol_with([(0x48, 0x817FFFFC)]), DOL_SECTION),
            ("taille qui deborde 32 bits", dol_with([(0x90, 0xFFFFFF00)]), DOL_SECTION),
            ("section vers les registres", dol_with([(0x64, 0xCC000000)]), DOL_SECTION),
            ("BSS hors de MEM1", dol_with([(0xD8, 0x81700000), (0xDC, 0x00200000)]), DOL_SECTION),
            ("entree hors de MEM1", dol_with([(0xE0, 0x81800000)]), DOL_ENTRY),
            ("entree pas sur un mot", dol_with([(0xE0, 0x80003102)]), DOL_ENTRY),
            ("entree vers les registres", dol_with([(0xE0, 0xCC000000)]), DOL_ENTRY)):
        fresh()
        code = lib.m_boot_dol(data, len(data))
        checked = lib.m_dol_check(data, len(data))
        check(".dol refuse : %s (%s, gc_dol_check %d)" % (name, code_name(code), checked), code == want and checked == 0,
              "attendu %s" % code_name(want))
        if want == DOL_SECTION and name == "taille qui deborde 32 bits":
            check_info("compte rendu du refus du .dol", lib, {"kind": 2, "error": DOL_SECTION, "entry": 0, "sections": 0})


# ---------------------------------------------------------------- 6. gc_boot_call alone

def trial_call():
    print("-- 6. gc_boot_call seul")
    plain = b"BONJOUR DU GEKKO\n"
    mixed = b"\x01\x02 BIP\x07\x7f\xc3\xa9!\r\n"
    long = b"0123456789" * 30
    fresh()
    lib.m_ipl()
    function = ppc.assemble(A.called(plain, mixed, long), 0x80004000)
    banc.load_program(lib, function)
    code, result = call(lib, 0x80004000, 1000, 200, 30, 10000000)
    check("fonction appelee : %s, resultat %d" % (code_name(code), result), code == OK and result == 1230)
    want = (plain + b" BIP!\n" + long[:255]).decode("latin-1")
    check("rapports servis : imprimables et retours a la ligne seulement, 255 au plus", tty(lib) == want,
          repr(tty(lib)[:80]))
    check("appels a l'hote rendus (1), processeur pas arrete", lib.m_cpu(18) == 1 and lib.m_cpu(7) == 0,
          "%d %d" % (lib.m_cpu(18), lib.m_cpu(7)))
    lib.m_hostcalls(0)
    code, result = call(lib, 0x80004000, 1, 2, 3, 10000000)
    check("avec les appels a l'hote coupes par l'hote : %s, %d, coupes apres" % (code_name(code), result),
          code == OK and result == 6 and lib.m_cpu(18) == 0)
    lib.m_hostcalls(1)

    for name, source, address, most in (("boucle", A.LOOPS, 0x80006000, 3000000), ("budget nul", A.LOOPS, 0x80006000, 0)):
        banc.load_program(lib, ppc.assemble(source, address))
        lib.m_set_gpr(3, 0)
        started = time.perf_counter()
        code, result = call(lib, address, 0, 0, 0, most)
        spent = time.perf_counter() - started
        turns = lib.m_gpr(3)
        check("%s : %s en %.3f s, %d tours pour %d cycles" % (name, code_name(code), spent, turns, most),
              code == A_STUCK and abs(turns - most // 2) <= max(1000, most // 100) and spent < 30)
    banc.load_program(lib, ppc.assemble(A.STAYS, 0x80007000))
    started = time.perf_counter()
    code, _ = call(lib, 0x80007000, 0, 0, 0, 2000000000)
    spent = time.perf_counter() - started
    check("branchement sur lui-meme, budget de 2 milliards : %s en %.3f s" % (code_name(code), spent), code == A_STUCK and spent < 10)
    faults = ppc.assemble(A.FAULTS, 0x80008000)
    banc.load_program(lib, faults)
    vectors = (0x100, 0x200, 0x300, 0x400, 0x500, 0x600, 0x700, 0x800, 0x900, 0xC00, 0xD00, 0xF00, 0x1300, 0x1400, 0x1700)
    load(lib, 0x1300, struct.pack(">I", 0x60000000))   # a word of the program's own at one vector: kept too
    before = [be32(read(lib, v, 4), 0) for v in vectors]
    code, _ = call(lib, 0x80008000, 0, 0, 0, 10000000)
    got = info(lib)
    check("faute : %s, vecteur %#x a %#x" % (code_name(code), got["exception"], got["exception_pc"]),
          code == A_FAULT and got["exception"] == 0x300 and got["exception_pc"] == faults.symbols["fault"])
    check("MSR du depart remis apres la faute (%#x)" % lib.m_cpu(1), lib.m_cpu(1) == BOOT_MSR)
    after = [be32(read(lib, v, 4), 0) for v in vectors]
    check("vecteurs d'exception remis comme avant l'appel", after == before,
          " ".join("%x:%08x" % (v, w) for v, w, b in zip(vectors, after, before) if w != b))
    banc.load_program(lib, ppc.assemble(A.CALLS_HOST, 0x80009000))
    code, _ = call(lib, 0x80009000, 0, 0, 0, 10000000)
    got = info(lib)
    check("autre appel a l'hote : %s, %#x a %#x" % (code_name(code), got["exception"], got["exception_pc"]),
          code == A_FAULT and got["exception"] == 0x700 and got["exception_pc"] == 0x80009000)
    check("appels a l'hote rendus apres les fautes", lib.m_cpu(18) == 1 and lib.m_cpu(7) == 0)


def main():
    global lib
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    if SEUL:
        import seul
        lib = seul.core(MINI)
    else:
        lib = banc.core()
    print("GC.XOA : essai du demarrage%s" % ((" (banc prive : boot.c, %s, appareils bouche-trous)" % lib.processor) if SEUL else ""))
    image = trial_disc()
    trial_regions()
    trial_refusals(image)
    trial_apploaders()
    trial_dol()
    trial_call()
    lib.m_disc(None)
    bad = results.count(False)
    if bad:
        print("ÉCHEC : %d essai(s) faux sur %d : %s" % (bad, len(results), " ; ".join(failed)))
        return 1
    print("%d essais bons" % len(results))
    print("RÉUSSI")
    return 0


if __name__ == "__main__":
    sys.exit(main())

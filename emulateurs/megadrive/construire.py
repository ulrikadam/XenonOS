"""Builds the Mega Drive emulator program (MD.XOA) apart from the kernel's build, with the very flags of
scripts/build.py for a program that computes with floating point numbers (XO_APP_FLOAT), protected (app_user.ld).
Work in progress: it joins outputs/XenonOS/apps/ only once it works.

    python preparer.py              -> port/third_party/ (once, or after a change of preparer.py)
    python construire.py            -> port/build/MD.XOA (and its map, port/build/MD.map)
    python construire.py --liste    -> also the list of sources

The code of others (third_party/: Mednafen's Mega Drive module, 68000 and Z80, GPL-2.0-or-later; ymfm,
BSD-3-Clause; CrabEmu's PSG, GPL-2.0) is built without its warnings; the port's own files with every warning.
C++ without exceptions nor run-time types, on the port's own small C++ library (port/cxx).
Written for XenonOS, GPL-2.0.
"""
import argparse
import concurrent.futures
import hashlib
import os
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
PORT = HERE / "port"
TP = PORT / "third_party"
ROOT = HERE.parent.parent                         # emulateurs/<console>/ -> the XenonOS repository
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig, vector_problems  # noqa: E402

MDFN = TP / "mednafen" / "mednafen"
MD = MDFN / "md"
THEIRS = [MD / (n + ".cpp") for n in ("genesis", "genio", "header", "mem68k", "membnk", "memvdp", "memz80",
                                      "system", "vdp")]
THEIRS += [MD / "cart" / (n + ".cpp") for n in ("cart", "map_eeprom", "map_ff", "map_realtec", "map_rmx3",
                                                "map_rom", "map_sbb", "map_sram", "map_ssf2", "map_svp",
                                                "map_yase")]
THEIRS += [MD / "input" / (n + ".cpp") for n in ("4way", "gamepad", "megamouse", "multitap")]
THEIRS += [MDFN / "hw_cpu" / "m68k" / "m68k.cpp", MDFN / "hw_cpu" / "z80-fuse" / "z80.cpp",
           MDFN / "hw_cpu" / "z80-fuse" / "z80_ops.cpp"]
THEIRS += [TP / "ymfm" / "src" / (n + ".cpp") for n in ("ymfm_opn", "ymfm_adpcm", "ymfm_ssg")]
THEIRS += [TP / "crabemu_sn76489" / "sn76489.c"]

COMMON = ["--target=powerpc-none-elf", "-mbig-endian", "-m32", "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
          "-fno-pic", "-fno-pie", "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-nostdinc"]
FLAGS = ["-mcpu=powerpc", "-mhard-float", "-mno-altivec", "-O2", "-DXO_APP_BUILD=1"]
OWN_C = ["-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Werror"]
OWN_CXX = ["-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter"]
CXX = ["-x", "c++", "-std=gnu++14", "-fno-exceptions", "-fno-rtti"]
# Big-endian: Mednafen's MSB_FIRST (the Z80's register pairs).
DEFINES = ["-DMSB_FIRST=1", "-DXENONOS_PORT=1"]
# The C++ library first (its <ctype.h> wraps the C library's), the C library, then Mednafen's (shim/mednafen in
# the place of the parts of Mednafen not taken), the kernel's headers last.
INCLUDES = ["-I", str(TP / "mednafen"), "-I", str(TP / "ymfm" / "src"), "-I", str(TP / "crabemu_sn76489"),
            "-I", str(PORT), "-isystem", str(PORT / "shim")]
SYSTEM_C = ["-isystem", str(PORT / "libc"), "-isystem", str(ROOT / "include")]
SYSTEM_CXX = ["-isystem", str(PORT / "cxx"), "-isystem", str(PORT / "libc"), "-isystem", str(ROOT / "include")]


def jobs_for(out, only=None):
    jobs = []
    own = sorted(PORT.glob("*.c")) + sorted(PORT.glob("*.cpp"))
    for number, source in enumerate(THEIRS + own):
        mine = source.parent == PORT
        cplusplus = source.suffix == ".cpp"
        flags = list(FLAGS)
        if cplusplus:
            flags += CXX + (OWN_CXX if mine else ["-w"]) + SYSTEM_CXX
        else:
            flags += (OWN_C if mine else ["-std=gnu99", "-w"]) + SYSTEM_C
        obj = out / ("%03d-%s.o" % (number, source.stem))
        jobs.append((source, ["clang", *COMMON, *flags, *DEFINES, *INCLUDES, "-MD", "-MF", str(obj.with_suffix(".d")),
                              "-c", str(source), "-o", str(obj)], obj))
    if only:
        jobs = [j for j in jobs if only in j[0].name]
    return jobs


def up_to_date(command, obj):
    """The object is kept when it was made by the same command and nothing it read (its .d file, written by the
    compiler: the source and every header) changed since: Mednafen's 68000 alone takes minutes to build."""
    stamp, deps = obj.with_suffix(".cmd"), obj.with_suffix(".d")
    if not (obj.is_file() and stamp.is_file() and deps.is_file()):
        return False
    if stamp.read_text(encoding="utf-8") != "\n".join(command):
        return False
    made = obj.stat().st_mtime
    text = deps.read_text(encoding="utf-8", errors="replace").replace("\\\n", " ")
    names = text.split(": ", 1)[1] if ": " in text else ""
    for name in names.replace("\\ ", "\0").split():
        path = Path(name.replace("\0", " "))
        if not path.is_file() or path.stat().st_mtime > made:
            return False
    return True


def run_jobs(zig, jobs):
    def run(job):
        source, command, obj = job
        if up_to_date(command, obj):
            return source, 0, ""
        r = subprocess.run([zig, *command], capture_output=True, text=True)
        if r.returncode == 0:
            obj.with_suffix(".cmd").write_text("\n".join(command), encoding="utf-8")
        return source, r.returncode, r.stderr

    failed = 0
    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 2) as pool:
        for source, code, err in pool.map(run, jobs):
            if code or err.strip():
                print("==== %s" % source.relative_to(PORT))
                print(err[:5000])
            failed += 1 if code else 0
    return failed


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--liste", action="store_true")
    parser.add_argument("--seulement", help="compile only the files whose name holds this")
    args = parser.parse_args()
    zig = find_zig(None)
    out = PORT / "build"
    out.mkdir(exist_ok=True)
    jobs = jobs_for(out, args.seulement)
    if args.liste:
        for source, _, _ in jobs:
            print(source.relative_to(PORT))
    failed = run_jobs(zig, jobs)
    print("%d fichiers, %d en echec" % (len(jobs), failed))
    if failed or args.seulement:
        return 1 if failed else 0
    target = out / "MD.XOA"
    link = [zig, "ld.lld", "-m", "elf32ppc", "--build-id=none", "--no-undefined", "--fatal-warnings", "--strip-all",
            "-z", "max-page-size=4096", "--gc-sections", "-T", str(ROOT / "apps" / "app_user.ld"),
            "-Map=" + str(out / "MD.map"), "-o", str(target),
            *[str(obj) for _, _, obj in jobs]]
    r = subprocess.run(link, capture_output=True, text=True)
    if r.returncode:
        print(r.stderr[-6000:])
        return 1
    data = target.read_bytes()
    missing = vector_problems(data)
    if missing:
        print("%d instructions absentes du Xenon, la premiere : %s a 0x%08X" % (len(missing), missing[0][1], missing[0][0]))
        return 1
    print("%s : %d octets, empreinte %s, aucune instruction absente du Xenon" %
          (target, len(data), hashlib.sha256(data).hexdigest()[:8]))
    return 0


if __name__ == "__main__":
    sys.exit(main())

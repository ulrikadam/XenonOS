"""Builds the Master System emulator program (SMS.XOA) apart from the kernel's build, with the very flags of
scripts/build.py for a program that computes with floating point numbers (XO_APP_FLOAT), protected (app_user.ld).
Work in progress: it joins outputs/XenonOS/apps/ only once it works.

    python construire.py            -> port/build/SMS.XOA (and its map, port/build/SMS.map)
    python construire.py --liste    -> also the list of sources

The code of others (third_party/smsplus-gx: SMS Plus GX, GPL-2.0-or-later, its Z80 BSD-3-Clause, its PSG
CrabEmu's, GPL-2.0) is built without its warnings; the port's own files with every warning.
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
ROOT = HERE.parent.parent                         # emulateurs/<console>/ -> the XenonOS repository
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig  # noqa: E402

SRC = PORT / "third_party" / "smsplus-gx" / "source"
# SMS Plus GX's core as its Makefile.common builds it, without the zip reader (the kernel unpacks a .zip), the
# NTSC filter, the scalers and the ports; its PSG is CrabEmu's (Makefile.common's SOUND_ENGINE=crabemu_sn76489),
# never Maxim's (no licence).
THEIRS = [SRC / name for name in ("loadrom.c", "memz80.c", "pio.c", "render.c", "sms.c", "system.c", "tms.c",
                                  "vdp.c", "cpu_cores/z80/z80.c", "sound/fmintf.c", "sound/sound.c",
                                  "sound/ym2413.c", "sound/crabemu_sn76489/sn76489.c")]

COMMON = ["--target=powerpc-none-elf", "-mbig-endian", "-m32", "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
          "-fno-pic", "-fno-pie", "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-nostdinc"]
FLAGS = ["-mcpu=powerpc", "-mhard-float", "-mno-altivec", "-O2", "-DXO_APP_BUILD=1"]
OWN = ["-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Werror"]
# Big-endian (no LSB_FIRST); words read byte by byte where they may be unaligned (ALIGN_DWORD), as its ports for
# small processors do.
DEFINES = ["-DUSE_Z80", "-DNOZIP_SUPPORT", "-DALIGN_DWORD", "-DXENONOS_PORT=1"]
INCLUDES = ["-isystem", str(PORT / "libc"), "-isystem", str(PORT / "shim"), "-I", str(SRC),
            "-I", str(SRC / "cpu_cores" / "z80"), "-I", str(SRC / "sound"), "-I", str(SRC / "sound" / "crabemu_sn76489"),
            "-I", str(PORT), "-I", str(ROOT / "include")]
# The kernel's headers last: its sound.h is not SMS Plus GX's.


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--liste", action="store_true")
    parser.add_argument("--seulement", help="compile only the files whose name holds this")
    args = parser.parse_args()
    zig = find_zig(None)
    out = PORT / "build"
    out.mkdir(exist_ok=True)
    jobs = []
    for number, source in enumerate(THEIRS + sorted(PORT.glob("*.c"))):
        own = source.parent == PORT
        flags = FLAGS + (OWN if own else ["-std=gnu99", "-w"])
        obj = out / ("%03d-%s.o" % (number, source.stem))
        jobs.append((source, [zig, "clang", *COMMON, *flags, *DEFINES, *INCLUDES, "-c", str(source), "-o", str(obj)], obj))
    if args.seulement:
        jobs = [j for j in jobs if args.seulement in j[0].name]
    if args.liste:
        for source, _, _ in jobs:
            print(source.relative_to(PORT))

    def run(job):
        source, command, obj = job
        r = subprocess.run(command, capture_output=True, text=True)
        return source, r.returncode, r.stderr

    failed = 0
    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 2) as pool:
        for source, code, err in pool.map(run, jobs):
            if code or err.strip():
                print("==== %s" % source.relative_to(PORT))
                print(err[:4000])
            failed += 1 if code else 0
    print("%d fichiers, %d en echec" % (len(jobs), failed))
    if failed or args.seulement:
        return 1 if failed else 0
    target = out / "SMS.XOA"
    link = [zig, "ld.lld", "-m", "elf32ppc", "--build-id=none", "--no-undefined", "--fatal-warnings", "--strip-all",
            "-z", "max-page-size=4096", "--gc-sections", "-T", str(ROOT / "apps" / "app_user.ld"),
            "-Map=" + str(out / "SMS.map"), "-o", str(target),
            *[str(obj) for _, _, obj in jobs]]
    r = subprocess.run(link, capture_output=True, text=True)
    if r.returncode:
        print(r.stderr[-6000:])
        return 1
    data = target.read_bytes()
    print("%s : %d octets, empreinte %s" % (target, len(data), hashlib.sha256(data).hexdigest()[:8]))
    return 0


if __name__ == "__main__":
    sys.exit(main())

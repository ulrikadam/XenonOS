"""Builds the Game Boy and Game Boy Color emulator program (GB.XOA) apart from the kernel's build, with the very
flags of scripts/build.py for a program that computes with floating point numbers (XO_APP_FLOAT), protected
(app_user.ld). Work in progress: it joins outputs/XenonOS/apps/ only once it works.

    python preparer.py              -> port/third_party/ (once, or after a change of preparer.py)
    python construire.py            -> port/build/GB.XOA (and its map, port/build/GB.map)
    python construire.py --liste    -> also the list of sources

The code of others (third_party/gambatte: libretro's fork of Gambatte, GPL-2.0) is built without its warnings;
the port's own files with every warning. C++ without exceptions nor run-time types, on the port's own small C++
library (port/cxx, from MD.XOA's). Written for XenonOS, GPL-2.0.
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

GAMBATTE = TP / "gambatte"
SRC = GAMBATTE / "libgambatte" / "src"
# Makefile.common's list (SOURCES_CXX), without libretro's front end and its network link.
THEIRS = [SRC / (n + ".cpp") for n in ("bootloader", "cpu", "gambatte", "initstate", "interrupter",
                                       "interruptrequester", "gambatte-memory", "sound", "statesaver", "tima",
                                       "video", "video_libretro")]
THEIRS += [SRC / "mem" / (n + ".cpp") for n in ("cartridge", "cartridge_libretro", "huc3", "memptrs", "rtc")]
THEIRS += [SRC / "sound" / (n + ".cpp") for n in ("channel1", "channel2", "channel3", "channel4", "duty_unit",
                                                  "envelope_unit", "length_counter")]
THEIRS += [SRC / "video" / (n + ".cpp") for n in ("ly_counter", "lyc_irq", "next_m0_time", "ppu", "sprite_mapper")]

COMMON = ["--target=powerpc-none-elf", "-mbig-endian", "-m32", "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
          "-fno-pic", "-fno-pie", "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-nostdinc"]
FLAGS = ["-mcpu=powerpc", "-mhard-float", "-mno-altivec", "-O2", "-DXO_APP_BUILD=1"]
OWN_C = ["-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Werror"]
OWN_CXX = ["-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter"]
CXX = ["-x", "c++", "-std=gnu++14", "-fno-exceptions", "-fno-rtti"]
# libretro's defines (Makefile.libretro) without VIDEO_RGB565 (32-bit colours, as the chip takes them); big-endian:
# WORDS_BIGENDIAN (sound.cpp: which half of a word is the left channel).
CORE_DEFINES = ["-D__LIBRETRO__", "-DHAVE_STDINT_H", "-DHAVE_INTTYPES_H", "-DXENONOS_PORT=1"]
DEFINES = CORE_DEFINES + ["-DWORDS_BIGENDIAN=1"]
# The C++ library first (its <ctype.h> wraps the C library's), the C library, then Gambatte's folders (src for its
# own, include and common for the interface, libretro for the palettes), shim (gambatte_log.h), the kernel's last.
INCLUDES = ["-I", str(SRC), "-I", str(GAMBATTE / "libgambatte" / "include"), "-I", str(GAMBATTE / "common"),
            "-I", str(GAMBATTE / "libgambatte" / "libretro"), "-I", str(PORT), "-isystem", str(PORT / "shim")]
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
    compiler: the source and every header) changed since."""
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
    target = out / "GB.XOA"
    link = [zig, "ld.lld", "-m", "elf32ppc", "--build-id=none", "--no-undefined", "--fatal-warnings", "--strip-all",
            "-z", "max-page-size=4096", "--gc-sections", "-T", str(ROOT / "apps" / "app_user.ld"),
            "-Map=" + str(out / "GB.map"), "-o", str(target),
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

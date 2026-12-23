"""Build with Clang/LLD from Zig 0.14.1. No SDK, libc or libxenon linked."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys

from verify_elf import verify
import cache_compilation
import make_assets

ROOT = Path(__file__).resolve().parents[1]
SIZE_FILES = ("kernel/files.c", "kernel/menu.c", "kernel/hfs.c", "kernel/udf.c", "kernel/wifiscan.c",
              "kernel/fatx_write.c",      # V1.17.1: the hard disk's writer, logic only, for the reserve.
              "kernel/fat_write.c",       # V1.31.0: the key's writer, the same.
              "kernel/sock.c",            # V1.21.0: the programs' connections, a protocol only, for the reserve.
              # V1.23.0: more logic without a device's timing or a drawing loop, for the room V1.23.0 needs:
              # the network's protocols, the programs' checks and loader, the pages' words and descriptions.
              "kernel/net.c", "kernel/dns.c", "kernel/tcp.c", "kernel/http.c", "kernel/inet.c", "kernel/wpa.c",
              "kernel/user.c", "kernel/app.c", "kernel/keyboard.c", "kernel/edid.c", "kernel/view.c",
              "kernel/french.c", "kernel/cdaudio.c", "kernel/iso.c", "kernel/zones.c",
              "kernel/vob.c",             # V1.40.0: a DVD's films, names and sums only.
              "kernel/lang.c")            # V1.51.0: the interface's other languages, texts only.
# libxenon's screen set-up (kernel/xenos_init.c, M111) is built as it stands: the values
# it only prints are never used, and its loops compare signed and unsigned numbers.
XENOS_INIT_FLAGS = ["-Wno-unused-variable", "-Wno-unused-but-set-variable", "-Wno-unused-function",
                    "-Wno-unused-parameter", "-Wno-sign-compare", "-Wno-missing-field-initializers",
                    "-Wno-unused-value", "-Wno-unused-label", "-Wno-implicit-fallthrough",
                    "-Wno-return-type"]                 # xenos_is_overscan ends on exit(), never called here.


def find_zig(explicit=None):
    value = explicit or os.environ.get("XENONOS_ZIG")
    candidate = Path(value) if value else ROOT / "tools/zig/zig.exe"
    if not value and not candidate.is_file():
        candidate = ROOT.parents[1] / "work/zig/zig-x86_64-windows-0.14.1/zig.exe"
    if not candidate.is_file():
        raise RuntimeError("Missing Zig; use scripts/bootstrap.py or --zig PATH")
    return str(candidate.resolve())


def app_sources(folder):
    """A program's C files (V1.16.0): main.c, the others of its folder, then those its sources.txt names:
    (path, extra flags, its own code or not). "noyau" lines are kernel files built with it as they stand,
    "tiers" lines code of others kept as it stands and built without its warnings, with the flags of the
    last "options" line (paths after -I taken from the program's folder)."""
    import shlex
    found = [(folder / "main.c", [], True)] + [(p, [], True) for p in sorted(folder.glob("*.c")) if p.name != "main.c"]
    listed = folder / "sources.txt"
    options, searched = [], []
    if listed.is_file():
        for line in listed.read_text(encoding="utf-8").splitlines():
            words = shlex.split(line, comments=True, posix=True)
            if not words:
                continue
            if words[0] == "options":
                options = [("-I" + str((folder / w[2:]).resolve())) if w.startswith("-I") else w for w in words[1:]]
            elif words[0] in ("noyau", "tiers") and len(words) == 2:
                found.append(((folder / words[1]).resolve(), list(options) if words[0] == "tiers" else [],
                              words[0] == "noyau"))
            elif words[0] == "inclure" and len(words) == 2:
                # V1.19.0: a folder of headers for every file of the program, its own too (VIDEO.XOA's main.c
                # includes FFmpeg's), searched as the system's: their warnings are not the program's.
                searched += ["-isystem", str((folder / words[1]).resolve())]
            elif words[0] in ("lien", "nom"):
                pass                                # app_link's, app_name's.
            else:
                raise ValueError("%s: line not understood: %s" % (listed, line))
    if searched:
        found = [(source, searched + extra, own) for source, extra, own in found]
    return found


# V1.20.0: the AltiVec instructions the Xenon's vector unit (VMX128) does not have: the integer
# multiplications and the sums across, whose encodings VMX128 took for its own (libxenon's GCC patch of
# 2007 takes them out of the compiler), and the data streams, which neither VMX128 nor Cell kept.
# A program that asks for the vector unit is refused when it holds one.
NO_VA = {32: "vmhaddshs", 33: "vmhraddshs", 34: "vmladduhm", 36: "vmsumubm", 37: "vmsummbm", 38: "vmsumuhm",
         39: "vmsumuhs", 40: "vmsumshm", 41: "vmsumshs"}
NO_VX = {8: "vmuloub", 72: "vmulouh", 264: "vmulosb", 328: "vmulosh", 520: "vmuleub", 584: "vmuleuh",
         776: "vmulesb", 840: "vmulesh", 1544: "vsum4ubs", 1608: "vsum4shs", 1672: "vsum2sws", 1800: "vsum4sbs",
         1928: "vsumsws"}
NO_X31 = {342: "dst", 374: "dstst", 822: "dss"}


def missing_on_xenon(word):
    """The name of the instruction `word` when the Xenon does not have it, else None."""
    op = word >> 26
    if op == 4:
        return NO_VA.get(word & 0x3f) or NO_VX.get(word & 0x7ff)
    if op == 31:
        return NO_X31.get((word >> 1) & 0x3ff)
    return None


def vector_problems(data):
    """[(address, name)] of every instruction of a program (ELF32, big-endian) that the Xenon does not have:
    the words of its sections of code."""
    import struct
    shoff, = struct.unpack(">I", data[32:36])
    size, count = struct.unpack(">HH", data[46:50])
    found = []
    for i in range(count):
        _, kind, flags, address, offset, length = struct.unpack(">6I", data[shoff + i * size: shoff + i * size + 24])
        if kind != 1 or not flags & 4:                  # SHT_PROGBITS, SHF_EXECINSTR.
            continue
        for at in range(0, length - length % 4, 4):
            name = missing_on_xenon(struct.unpack(">I", data[offset + at: offset + at + 4])[0])
            if name:
                found.append((address + at, name))
    return found


def app_name(folder):
    """V1.22.0: a program's file name, NAME.XOA: its sources.txt's "nom" line (the user's names: PULSAR,
    CINEMA, BOUSSOLE, chosen on 7 December 2026), else its folder's name."""
    import shlex
    listed = folder / "sources.txt"
    if listed.is_file():
        for line in listed.read_text(encoding="utf-8").splitlines():
            parts = shlex.split(line, comments=True, posix=True)
            if parts and parts[0] == "nom" and len(parts) == 2:
                return parts[1].upper()
    return folder.name.upper()


def app_link(folder):
    """V1.19.0: the words of a program's "lien" lines (sources.txt), added to its link (VIDEO.XOA:
    --gc-sections, so that FFmpeg's functions never called take no room in the program's 4 MiB)."""
    import shlex
    listed, words = folder / "sources.txt", []
    if listed.is_file():
        for line in listed.read_text(encoding="utf-8").splitlines():
            parts = shlex.split(line, comments=True, posix=True)
            if parts and parts[0] == "lien":
                words += parts[1:]
    return words


def loader_report(data):
    """The small loader (M118): its size, and the size of its loaded bytes compressed, which must fit
    in XeLL's 256 KiB image beside a first stage (docs/DEMARRAGE-SANS-XELL.md)."""
    import gzip, struct
    phoff, = struct.unpack(">I", data[28:32])
    phnum, = struct.unpack(">H", data[44:46])
    loaded = b""
    for i in range(phnum):
        kind, offset, _, _, filesz, _ = struct.unpack(">6I", data[phoff + 32 * i:phoff + 32 * i + 24])
        if kind == 1:
            loaded += data[offset:offset + filesz]
    return {"sha256": hashlib.sha256(data).hexdigest(), "bytes": len(data), "loaded_bytes": len(loaded),
            "loaded_gzip_bytes": len(gzip.compress(loaded, 9, mtime=0))}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--zig", type=Path)
    args = parser.parse_args()
    zig = find_zig(args.zig)

    # Every compile through the compilation cache (scripts/cache_compilation.py): the same command, source
    # and headers give back the object made before, byte for byte the same; anything else runs as it is.
    def run(command):
        return cache_compilation.run(command, check=True, capture_output=True, text=True).stdout

    # V1.21.1: every compile of a step side by side (the kernel's, its listings, the loader's, each
    # program's); the same commands, the objects linked in the same order.
    import concurrent.futures
    pool = concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 2)

    def run_all(commands):
        list(pool.map(run, commands))

    clang, linker = [zig, "clang"], [zig, "ld.lld"]
    require_targets = run([*clang, "--print-targets"])
    if "ppc32" not in require_targets:
        raise RuntimeError("This LLVM build does not include PowerPC")
    out = ROOT / "build"
    out.mkdir(exist_ok=True)
    common = ["--target=powerpc-none-elf", "-mbig-endian", "-m32", "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fno-pic", "-fno-pie", "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-nostdinc", "-I", str(ROOT / "include")]
    sources = ["arch/powerpc/start.S", "arch/powerpc/video_capture.S", "arch/powerpc/vectors.S", "arch/powerpc/mmio.S", "arch/powerpc/appcall.S", "arch/powerpc/cpu.S", "arch/powerpc/vm_entry.S", "arch/powerpc/wide.S", "arch/powerpc/vmx.S", "arch/powerpc/fuses.S", "kernel/main.c", "kernel/memory.c", "kernel/video.c", "kernel/ticker.c", "kernel/console.c", "kernel/screen.c", "kernel/usb.c", "kernel/pad.c", "kernel/menu.c", "kernel/smc.c", "kernel/fat.c", "kernel/disk.c", "kernel/files.c", "kernel/app.c", "kernel/gfx.c", "kernel/sound.c", "kernel/image.c", "kernel/save.c", "kernel/enet.c", "kernel/net.c", "kernel/dns.c", "kernel/inet.c", "kernel/tcp.c", "kernel/http.c", "kernel/sock.c", "kernel/digest.c", "kernel/smb.c", "kernel/nas.c", "kernel/netlog.c", "kernel/wifi.c", "kernel/wifiscan.c", "kernel/crypto.c", "kernel/keyboard.c", "kernel/wpa.c", "kernel/wifistore.c", "kernel/smp.c", "kernel/stack.c", "kernel/watch.c", "kernel/spread.c", "kernel/dvd.c", "kernel/iso.c", "kernel/udf.c", "kernel/hfs.c", "kernel/hdd.c", "kernel/fatx.c", "kernel/fatx_write.c", "kernel/fat_write.c", "kernel/cdaudio.c", "kernel/keymap.c", "kernel/png.c", "kernel/jpeg.c", "kernel/picture.c", "kernel/wav.c", "kernel/hardware.c", "kernel/irq.c", "kernel/ehci.c", "kernel/zones.c", "kernel/gpu.c", "kernel/xe.c", "kernel/xe_ucode.c", "kernel/xe_edram.c", "kernel/xe_draw.c", "kernel/xenos_init.c", "kernel/leftover.c", "kernel/atainit.c", "kernel/vm.c", "kernel/user.c", "kernel/words.c", "kernel/team.c", "kernel/logo.c", "kernel/bootanim.c", "kernel/logo_data.c", "kernel/ui_assets.c", "kernel/ui_file.c", "kernel/hidpad.c", "kernel/sign.c", "kernel/update.c", "kernel/paint.c", "kernel/art.c", "kernel/chime.c", "kernel/weather.c", "kernel/cdinfo.c", "kernel/film.c", "kernel/games.c", "kernel/vob.c", "kernel/shell.c", "kernel/french.c", "kernel/view.c", "kernel/lang.c", "kernel/theme.c", "kernel/backup.c", "kernel/edid.c", "kernel/chip_check.c"]
    headers = ["include/xenonos.h", "include/video.h", "include/ticker.h", "include/console.h", "include/screen.h", "include/usb.h", "include/pad.h", "include/menu.h", "include/smc.h", "include/fat.h", "include/disk.h", "include/files.h", "include/app.h", "include/xo_app.h", "include/gfx.h", "include/sound.h", "include/image.h", "include/save.h", "include/enet.h", "include/net.h", "include/dns.h", "include/inet.h", "include/tcp.h", "include/http.h", "include/smp.h", "include/spread.h", "include/dvd.h", "include/iso.h", "include/udf.h", "include/hfs.h", "include/hdd.h", "include/fatx.h", "include/cdaudio.h", "include/keymap.h", "include/picture.h", "include/wav.h", "include/hardware.h", "include/irq.h", "include/cpu.h", "include/ehci.h", "include/zones.h", "include/gpu.h", "include/xe.h", "include/xe_inner.h", "include/vm.h", "include/user.h", "include/wide.h", "include/team.h", "include/logo.h", "include/ui_assets.h", "include/paint.h", "include/art.h", "include/chime.h", "include/weather.h", "include/cdinfo.h", "include/film.h", "include/games.h", "include/shell.h", "include/edid.h"]

    def link(name, defines, listings):
        # Each variant has its own objects: no stale mix of the two builds.
        objdir = out / ("obj-" + name)
        objdir.mkdir(exist_ok=True)
        objects, commands = [], []
        for source in sources:
            obj = objdir / (Path(source).stem + ".o")
            flags = ["-mcpu=ppc64"] if source.endswith(".S") else ["-mcpu=powerpc", "-msoft-float", "-mno-altivec", "-std=c11", "-O2", "-Wall", "-Wextra", "-Wshadow", "-Werror"]
            # V1.9.0: the vector unit's copies, the one file with vector instructions (the C stays without).
            if source.endswith("vmx.S"): flags = flags + ["-maltivec"]
            # libxenon's edram.c, taken as it stands, relies on signed arithmetic that wraps.
            if source.endswith("xe_edram.c"): flags = flags + ["-fwrapv"]
            # libxenon's drawing code, taken as it stands, computes a few numbers at run time: this one
            # file uses the processor's floating point. It also reads the same memory as floats and as
            # words, and shifts into the sign bit.
            if source.endswith("xe_draw.c"):
                flags = [f for f in flags if f != "-msoft-float"] + ["-mhard-float", "-fwrapv", "-fno-strict-aliasing"]
            # libxenon's screen set-up (M111), taken as it stands: what it only prints is never used.
            # V1.14.0: five files of control logic (the browser, the menu, the HFS and UDF readers, the
            # Wi-Fi's scans and joins), never in a drawing's loop, built for size: the room the hub, the
            # mouse, the pads and the resolution needed in the kernel's window (tests/test_elf.py).
            if source.endswith(SIZE_FILES): flags = [f if f != "-O2" else "-Os" for f in flags]
            if source.endswith("xenos_init.c"):
                flags = [f for f in flags if f != "-Wshadow"] + XENOS_INIT_FLAGS
            commands.append([*clang, *common, *flags, *defines, "-c", str(ROOT / source), "-o", str(obj)])
            if listings and source.endswith(".c"):
                commands.append([*clang, *common, *flags, *defines, "-S", str(ROOT / source), "-o",
                                 str(out / (Path(source).stem + ".s"))])
            objects.append(str(obj))
        run_all(commands)
        target = out / (name + ".elf")
        run([*linker, "-m", "elf32ppc", "--build-id=none", "--no-undefined", "--fatal-warnings", "-T", str(ROOT / "arch/powerpc/kernel.ld"), "-Map=" + str(out / (name + ".map")), "-o", str(target), *objects])
        return target

    elf = link("xenon", [], True)
    # Same kernel plus a deliberate illegal instruction after 10 s, to check
    # the exception report on hardware. Never the file for normal use.
    crash = link("xenon-crashtest", ["-DXO_CRASH_TEST=1"], False)
    verify(crash.read_bytes())
    # XenonOS's own small loader (M118, loader/, docs/DEMARRAGE-SANS-XELL.md): the kernel's USB
    # and FAT code with the loader's own start, linked apart at 16 MiB.
    # Since M123 also the screen's preparation and the logo.
    loader_sources = ["arch/powerpc/loader_start.S", "arch/powerpc/mmio.S", "arch/powerpc/video_capture.S",
                      "kernel/usb.c", "kernel/ehci.c", "kernel/pad.c", "kernel/fat.c", "kernel/video.c", "kernel/smc.c",
                      "kernel/xenos_init.c", "kernel/logo.c", "kernel/logo_data.c", "loader/elfload.c", "loader/loader.c"]
    loader_dir = out / "obj-loader"
    loader_dir.mkdir(exist_ok=True)
    loader_objects, commands = [], []
    for source in loader_sources:
        obj = loader_dir / (Path(source).stem + ".o")
        flags = ["-mcpu=ppc64"] if source.endswith(".S") else ["-mcpu=powerpc", "-msoft-float", "-mno-altivec", "-std=c11",
                                                              "-O2", "-Wall", "-Wextra", "-Wshadow", "-Werror"]
        if source == "kernel/xenos_init.c":                     # As the kernel's build (M111).
            flags = [f for f in flags if f != "-Wshadow"] + XENOS_INIT_FLAGS
        if source.endswith(".c"):                               # M129-V1.6.0: the kernel's own stay out.
            flags = flags + ["-DXO_IN_LOADER=1"]
        commands.append([*clang, *common, *flags, "-c", str(ROOT / source), "-o", str(obj)])
        loader_objects.append(str(obj))
    run_all(commands)
    loader = out / "xenon-loader.elf"
    run([*linker, "-m", "elf32ppc", "--build-id=none", "--no-undefined", "--fatal-warnings", "-T",
         str(ROOT / "arch/powerpc/loader.ld"), "-Map=" + str(out / "xenon-loader.map"), "-o", str(loader), *loader_objects])
    # Programs loaded from the USB key: one folder per program under apps/.
    c_flags = ["-mcpu=powerpc", "-msoft-float", "-mno-altivec", "-std=c11", "-O2", "-Wall", "-Wextra", "-Wshadow", "-Werror"]
    programs = {}
    for folder in sorted(p for p in (ROOT / "apps").iterdir() if (p / "main.c").is_file()):
        objdir = out / ("obj-app-" + folder.name)
        objdir.mkdir(exist_ok=True)
        flags = c_flags
        # A program that computes with floating point numbers says so (include/xo_app.h, version 7):
        # it is built with the processor's own, since nothing here brings a library that imitates it.
        if "#define XO_APP_FLOAT" in (folder / "main.c").read_text(encoding="utf-8"):
            flags = [f for f in c_flags if f != "-msoft-float"] + ["-mhard-float"]
        # V1.20.0: one that asks for the vector unit (include/xo_app.h, version 13) is built with it, its
        # own files, without the compiler's own vectorizing (the Xenon lacks the integer multiplications
        # it would use: only what the source says is vector); the files of others only when their
        # "options" line says -maltivec; with the processor's floating point, which the compiler's vectors
        # need. altivec.h is the compiler's own, in Zig, searched last.
        vector = "#define XO_APP_VECTOR" in (folder / "main.c").read_text(encoding="utf-8")
        own_flags = flags
        if vector:
            flags = flags + ["-idirafter", str(Path(zig).parent / "lib" / "include")]
            own_flags = [{"-mno-altivec": "-maltivec", "-msoft-float": "-mhard-float"}.get(f, f) for f in flags]
            own_flags = own_flags + ["-fno-vectorize", "-fno-slp-vectorize"]
        # V1.15.0: a program may be made of several C files beside main.c (LECTEUR.XOA: one per decoder,
        # whose names would meet), and bring its own small C library's headers in its folder libc/.
        # V1.16.0: and the files its sources.txt names (app_sources).
        includes = ["-isystem", str(folder / "libc")] if (folder / "libc").is_dir() else []
        # V1.19.0: the file names a program keeps (FFmpeg's av_assert writes __FILE__) start at its folder's
        # name, never at the PC's folders: the same bytes wherever it is built, and nobody's name inside.
        includes += ["-ffile-prefix-map=%s=%s" % (folder, folder.name)]
        objects_here, commands = [], []
        for number, (source, extra, own) in enumerate(app_sources(folder)):
            obj = objdir / ("%03d-%s.o" % (number, source.stem))
            quiet = own_flags if own else [f for f in flags if f not in ("-Wall", "-Wextra", "-Wshadow", "-Werror")] + ["-w"]
            # V1.37.0: never with a table of lines (-g...): on the PowerPC it changes a few instructions, and these
            # programs keep the bytes tried on the console. The kit adds it to its own builds ("xoa.py build"),
            # and builds these very bytes with "--sans-lignes" (tests/test_sdk.py).
            commands.append([*clang, *common, *quiet, *includes, *extra, "-DXO_APP_BUILD=1", "-c",
                             str(source), "-o", str(obj)])
            objects_here.append(str(obj))
        # V1.19.0: compiled side by side (VIDEO.XOA brings some 340 of FFmpeg's files); the same commands.
        run_all(commands)
        target = out / (app_name(folder) + ".XOA")
        # A program without rights (docs/PROTECTION.md) is linked where translation will show it:
        # every one that does not ask for all rights (include/xo_app.h).
        protected = "#define XO_APP_ALL_RIGHTS" not in (folder / "main.c").read_text(encoding="utf-8")
        script = ROOT / ("apps/app_user.ld" if protected else "apps/app.ld")
        run([*linker, "-m", "elf32ppc", "--build-id=none", "--no-undefined", "--fatal-warnings",
             "--strip-all", "-z", "max-page-size=4096", *app_link(folder), "-T", str(script), "-o", str(target),
             *objects_here])
        problems = vector_problems(target.read_bytes()) if vector else []
        if problems:
            target.unlink()
            raise RuntimeError("%s: %d AltiVec instructions the Xenon does not have, the first: %s at 0x%08X"
                               % (target.name, len(problems), problems[0][1], problems[0][0]))
        programs[target.name] = hashlib.sha256(target.read_bytes()).hexdigest()
    pool.shutdown()
    make_assets.made_if_needed()        # Sample pictures: MIRE, ETOILE, TETE (.BMP).
    report = verify(elf.read_bytes())
    report["programs_sha256"] = programs
    report["sha256"] = hashlib.sha256(elf.read_bytes()).hexdigest()
    report["compiler"] = run([*clang, "--version"]).strip()
    report["linker"] = run([*linker, "--version"]).strip()
    report["zig_version"] = run([zig, "version"]).strip()
    report["crash_test_sha256"] = hashlib.sha256(crash.read_bytes()).hexdigest()
    report["loader"] = loader_report(loader.read_bytes())
    report["source_sha256"] = {p: hashlib.sha256((ROOT / p).read_bytes()).hexdigest() for p in [*sources, *headers, "arch/powerpc/kernel.ld"]}
    (out / "build-report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"Built and structurally verified: {elf}\nSHA256 {report['sha256']}\nCrash-test variant: {crash}\nSHA256 {report['crash_test_sha256']}\nHardware execution NOT tested.")


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as exc:
        print(exc.stderr, file=sys.stderr)
        sys.exit(exc.returncode)
    except (RuntimeError, ValueError) as exc:
        sys.exit(str(exc))

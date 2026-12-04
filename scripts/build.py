"""Build with Clang/LLD from Zig 0.14.1. No SDK, libc or libxenon linked."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys

from verify_elf import verify
import make_assets

ROOT = Path(__file__).resolve().parents[1]


def find_zig(explicit=None):
    value = explicit or os.environ.get("XENONOS_ZIG")
    candidate = Path(value) if value else ROOT / "tools/zig/zig.exe"
    if not value and not candidate.is_file():
        candidate = ROOT.parents[1] / "work/zig/zig-x86_64-windows-0.14.1/zig.exe"
    if not candidate.is_file():
        raise RuntimeError("Missing Zig; use scripts/bootstrap.py or --zig PATH")
    return str(candidate.resolve())


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--zig", type=Path)
    args = parser.parse_args()
    zig = find_zig(args.zig)

    def run(command):
        return subprocess.run(command, check=True, capture_output=True, text=True).stdout

    clang, linker = [zig, "clang"], [zig, "ld.lld"]
    require_targets = run([*clang, "--print-targets"])
    if "ppc32" not in require_targets:
        raise RuntimeError("This LLVM build does not include PowerPC")
    out = ROOT / "build"
    out.mkdir(exist_ok=True)
    common = ["--target=powerpc-none-elf", "-mbig-endian", "-m32", "-ffreestanding", "-fno-builtin", "-fno-stack-protector", "-fno-pic", "-fno-pie", "-fno-unwind-tables", "-fno-asynchronous-unwind-tables", "-nostdinc", "-I", str(ROOT / "include")]
    sources = ["arch/powerpc/start.S", "arch/powerpc/video_capture.S", "arch/powerpc/vectors.S", "arch/powerpc/mmio.S", "arch/powerpc/appcall.S", "arch/powerpc/cpu.S", "arch/powerpc/vm_entry.S", "arch/powerpc/wide.S", "kernel/main.c", "kernel/memory.c", "kernel/video.c", "kernel/ticker.c", "kernel/console.c", "kernel/screen.c", "kernel/usb.c", "kernel/pad.c", "kernel/menu.c", "kernel/smc.c", "kernel/fat.c", "kernel/disk.c", "kernel/files.c", "kernel/app.c", "kernel/gfx.c", "kernel/sound.c", "kernel/image.c", "kernel/save.c", "kernel/enet.c", "kernel/net.c", "kernel/netlog.c", "kernel/wifi.c", "kernel/wifiscan.c", "kernel/crypto.c", "kernel/keyboard.c", "kernel/wpa.c", "kernel/wifistore.c", "kernel/smp.c", "kernel/spread.c", "kernel/dvd.c", "kernel/iso.c", "kernel/launcher.c", "kernel/hdd.c", "kernel/fatx.c", "kernel/fatx_write.c", "kernel/cdaudio.c", "kernel/skin.c", "kernel/keymap.c", "kernel/png.c", "kernel/jpeg.c", "kernel/picture.c", "kernel/wav.c", "kernel/hardware.c", "kernel/irq.c", "kernel/ehci.c", "kernel/zones.c", "kernel/gpu.c", "kernel/xe.c", "kernel/xe_ucode.c", "kernel/xe_edram.c", "kernel/xe_draw.c", "kernel/vm.c", "kernel/user.c", "kernel/words.c", "kernel/team.c"]
    headers = ["include/xenonos.h", "include/video.h", "include/ticker.h", "include/console.h", "include/screen.h", "include/usb.h", "include/pad.h", "include/menu.h", "include/smc.h", "include/fat.h", "include/disk.h", "include/files.h", "include/app.h", "include/xo_app.h", "include/gfx.h", "include/sound.h", "include/image.h", "include/save.h", "include/enet.h", "include/net.h", "include/smp.h", "include/spread.h", "include/dvd.h", "include/iso.h", "include/launcher.h", "include/hdd.h", "include/fatx.h", "include/cdaudio.h", "include/skin.h", "include/keymap.h", "include/picture.h", "include/wav.h", "include/hardware.h", "include/irq.h", "include/cpu.h", "include/ehci.h", "include/zones.h", "include/gpu.h", "include/xe.h", "include/xe_inner.h", "include/vm.h", "include/user.h", "include/wide.h", "include/team.h"]

    def link(name, defines, listings):
        # Each variant has its own objects: no stale mix of the two builds.
        objdir = out / ("obj-" + name)
        objdir.mkdir(exist_ok=True)
        objects = []
        for source in sources:
            obj = objdir / (Path(source).stem + ".o")
            flags = ["-mcpu=ppc64"] if source.endswith(".S") else ["-mcpu=powerpc", "-msoft-float", "-mno-altivec", "-std=c11", "-O2", "-Wall", "-Wextra", "-Wshadow", "-Werror"]
            # libxenon's edram.c, taken as it stands, relies on signed arithmetic that wraps.
            if source.endswith("xe_edram.c"): flags = flags + ["-fwrapv"]
            # libxenon's drawing code, taken as it stands, computes a few numbers at run time: this one
            # file uses the processor's floating point. It also reads the same memory as floats and as
            # words, and shifts into the sign bit.
            if source.endswith("xe_draw.c"):
                flags = [f for f in flags if f != "-msoft-float"] + ["-mhard-float", "-fwrapv", "-fno-strict-aliasing"]
            run([*clang, *common, *flags, *defines, "-c", str(ROOT / source), "-o", str(obj)])
            if listings and source.endswith(".c"):
                run([*clang, *common, *flags, *defines, "-S", str(ROOT / source), "-o", str(out / (Path(source).stem + ".s"))])
            objects.append(str(obj))
        target = out / (name + ".elf")
        run([*linker, "-m", "elf32ppc", "--build-id=none", "--no-undefined", "--fatal-warnings", "-T", str(ROOT / "arch/powerpc/kernel.ld"), "-Map=" + str(out / (name + ".map")), "-o", str(target), *objects])
        return target

    elf = link("xenon", [], True)
    # Same kernel plus a deliberate illegal instruction after 10 s, to check
    # the exception report on hardware. Never the file for normal use.
    crash = link("xenon-crashtest", ["-DXO_CRASH_TEST=1"], False)
    verify(crash.read_bytes())
    # Programs loaded from the USB key: one folder per program under apps/.
    c_flags = ["-mcpu=powerpc", "-msoft-float", "-mno-altivec", "-std=c11", "-O2", "-Wall", "-Wextra", "-Wshadow", "-Werror"]
    programs = {}
    for folder in sorted(p for p in (ROOT / "apps").iterdir() if (p / "main.c").is_file()):
        objdir = out / ("obj-app-" + folder.name)
        objdir.mkdir(exist_ok=True)
        obj = objdir / "main.o"
        flags = c_flags
        # A program that computes with floating point numbers says so (include/xo_app.h, version 7):
        # it is built with the processor's own, since nothing here brings a library that imitates it.
        if "#define XO_APP_FLOAT" in (folder / "main.c").read_text(encoding="utf-8"):
            flags = [f for f in c_flags if f != "-msoft-float"] + ["-mhard-float"]
        run([*clang, *common, *flags, "-DXO_APP_BUILD=1", "-c", str(folder / "main.c"), "-o", str(obj)])
        target = out / (folder.name.upper() + ".XOA")
        # A program without rights (docs/PROTECTION.md) is linked where translation will show it:
        # every one that does not ask for all rights (include/xo_app.h).
        protected = "#define XO_APP_ALL_RIGHTS" not in (folder / "main.c").read_text(encoding="utf-8")
        script = ROOT / ("apps/app_user.ld" if protected else "apps/app.ld")
        run([*linker, "-m", "elf32ppc", "--build-id=none", "--no-undefined", "--fatal-warnings",
             "--strip-all", "-z", "max-page-size=4096", "-T", str(script), "-o", str(target), str(obj)])
        programs[target.name] = hashlib.sha256(target.read_bytes()).hexdigest()
    make_assets.main()                  # Sample pictures: MIRE, ETOILE, TETE (.BMP).
    report = verify(elf.read_bytes())
    report["programs_sha256"] = programs
    report["sha256"] = hashlib.sha256(elf.read_bytes()).hexdigest()
    report["compiler"] = run([*clang, "--version"]).strip()
    report["linker"] = run([*linker, "--version"]).strip()
    report["zig_version"] = run([zig, "version"]).strip()
    report["crash_test_sha256"] = hashlib.sha256(crash.read_bytes()).hexdigest()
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

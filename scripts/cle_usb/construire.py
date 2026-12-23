"""Builds XenonOS-Cle-vX.Y.Z.exe: the USB key tool with a release's files inside.

    python scripts/cle_usb/construire.py build/XenonOS-v1.84.0-USB.zip [--sortie FILE] [--zig PATH]

The tool (cle_usb.c) is compiled for Windows with Zig, then the files of the
USB zip are appended to it, followed by a 16-byte trailer: where the list
starts (8 bytes, little-endian) and the mark XOSCLEFN. Files made only of
zeros (the empty .SAV files) are stored as their size alone.

Every file of the zip has a place: the kernel, the loader, APP, samples,
saves, or left out (the crash test kernel and the guides). A file nobody
placed stops the build, so a new release file is never dropped silently.
"""
import argparse
import hashlib
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile
import zipfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "scripts"))

KERNEL, LOADER, APP, SAMPLE, SAVE, SAVE_OPT = range(6)
# V1.86.0 (the user's "Dossier XENONOS"): the key's system in XENONOS, its saves in XENONOS/Sauvegardes, the
# samples in the user's own folders (Audio, Video, Pictures).
SAVES = {"COMETE.SAV", "REGLAGES.SAV", "WIFI.SAV", "CINEMA.SAV", "NAS.SAV", "RADIO.SAV"}
KEPT = {"XENONOS/Programmes/RADIOS.TXT"}       # V1.88.0: the user's own list of radios: written only when absent.
SAVES_OPT = {"CLES.SAV", "NAND.SAV"}
SAVES_FOLDER = "XENONOS/Sauvegardes/"
SAMPLES = re.compile(r"^(Video/DEMO\.MP4|Audio/GAMME[0-9]*\.[A-Z0-9]+|Pictures/MIRE\.[A-Z]+)$")
LEFT_OUT = {"xenon-crashtest.elf", "GUIDE.txt", "THIRD_PARTY.txt", "INSTALL.txt", "INSTALLATION.txt",
            "LICENSE.txt", "SHA256SUMS.txt"}


def group_of(name):
    """The group of a zip member, None when it stays out of the tool."""
    if name in LEFT_OUT:
        return None
    if name == "xenon.elf":
        return KERNEL
    if name == "xenon-loader.elf":
        return LOADER
    if (name.startswith(SAVES_FOLDER) and name[len(SAVES_FOLDER):] in SAVES) or name in KEPT:
        return SAVE
    if name.startswith(SAVES_FOLDER) and name[len(SAVES_FOLDER):] in SAVES_OPT:
        return SAVE_OPT
    if name.startswith("XENONOS/") and not name.startswith(SAVES_FOLDER):
        return APP
    if SAMPLES.match(name):
        return SAMPLE
    raise SystemExit(f"fichier du zip sans place dans l'outil : {name}")


def check_sums(archive):
    """The zip's own SHA256SUMS.txt must match every file it lists."""
    if "SHA256SUMS.txt" not in archive.namelist():
        return 0
    checked = 0
    for line in archive.read("SHA256SUMS.txt").decode("utf-8").splitlines():
        if not line.strip():
            continue
        digest, name = line.split(None, 1)
        name = name.lstrip("*").strip()
        if name in archive.namelist():
            if hashlib.sha256(archive.read(name)).hexdigest() != digest.lower():
                raise SystemExit(f"empreinte fausse dans le zip : {name}")
            checked += 1
    return checked


def payload(zip_path, version):
    with zipfile.ZipFile(zip_path) as archive:
        checked = check_sums(archive)
        entries = []
        for info in archive.infolist():
            if info.is_dir():
                continue
            group = group_of(info.filename)
            if group is None:
                continue
            data = archive.read(info.filename)
            entries.append((info.filename, group, data))
    if not any(g == KERNEL for _, g, _ in entries) or not any(g == LOADER for _, g, _ in entries):
        raise SystemExit("le zip n'a pas xenon.elf et xenon-loader.elf")
    out = bytearray(b"XOSCLE01")
    out += version.encode("ascii")[:31].ljust(32, b"\0")
    out += struct.pack("<I", len(entries))
    for name, group, data in entries:
        path = name.encode("utf-8")
        zeros = len(data) > 0 and data.count(0) == len(data)
        out += struct.pack("<H", len(path)) + path
        out += struct.pack("<BBQ", 1 if zeros else 0, group, len(data))
        out += hashlib.sha256(data).digest()
        if not zeros:
            out += data
    return bytes(out), len(entries), checked


def compile_tool(zig, output):
    command = [zig, "cc", "-target", "x86_64-windows-gnu", "-O2", "-municode", "-Wl,--subsystem,windows", "-Wall", "-Wextra",
               "-Wno-unused-parameter", str(HERE / "cle_usb.c"), str(HERE / "formateur.c"), str(HERE / "cle_usb.rc"), "-o", str(output),
               "-luser32", "-lgdi32", "-lshell32", "-lole32", "-lkernel32"]
    subprocess.run(command, check=True)


def build(zip_path, output, zig, version=None):
    zip_path = Path(zip_path)
    if version is None:
        found = re.search(r"v(\d+\.\d+\.\d+)", zip_path.name)
        version = found.group(1) if found else "?"
    blob, count, checked = payload(zip_path, version)
    output = Path(output)
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as work:
        exe = Path(work) / "outil.exe"
        compile_tool(zig, exe)
        tool = exe.read_bytes()
    start = len(tool)
    output.write_bytes(tool + blob + struct.pack("<Q", start) + b"XOSCLEFN")
    return count, checked, version


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("zip", help="le zip USB d'une version (XenonOS-vX.Y.Z-USB.zip)")
    parser.add_argument("--sortie", help="l'exe à écrire (par défaut build/XenonOS-Cle-vX.Y.Z.exe)")
    parser.add_argument("--zig", help="chemin de zig.exe")
    parser.add_argument("--version", help="numéro de version, sinon lu dans le nom du zip")
    args = parser.parse_args()
    import build as kernel_build
    zig = kernel_build.find_zig(args.zig)
    version = args.version
    if version is None:
        found = re.search(r"v(\d+\.\d+\.\d+)", Path(args.zip).name)
        version = found.group(1) if found else "?"
    output = Path(args.sortie) if args.sortie else ROOT / "build" / f"XenonOS-Cle-v{version}.exe"
    count, checked, version = build(args.zip, output, zig, version)
    digest = hashlib.sha256(output.read_bytes()).hexdigest()
    print(f"{output} : {count} fichiers, {checked} empreintes du zip vérifiées, "
          f"{output.stat().st_size} octets, sha256 {digest}")


if __name__ == "__main__":
    main()

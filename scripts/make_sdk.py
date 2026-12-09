"""The developers' kit (V1.18.0, sdk/README.md): everything needed to build .XOA programs without the
kernel's sources, in one zip, build/XenonOS-SDK-vX.Y.Z.zip. Run it after scripts/build.py; tests/test_sdk.py
builds the examples from the zip and compares them with build/*.XOA byte for byte."""
import argparse
import hashlib
from pathlib import Path
import re
import zipfile

ROOT = Path(__file__).resolve().parents[1]
EXAMPLES = ("bonjour", "chrono", "comete", "cube3d", "garde", "taches")
STAMP = (2026, 12, 6, 0, 0, 0)          # Every entry carries the same date: the same files give the same zip.


def version():
    found = re.search(r'#define XO_VERSION "V([0-9.]+)"', (ROOT / "include/version.h").read_text(encoding="utf-8"))
    return found.group(1)


def contents():
    """{name in the kit: bytes}, in the kit's order."""
    files = {
        "xoa.py": ROOT / "sdk/xoa.py",
        "README.md": ROOT / "sdk/README.md",
        "LISEZMOI.md": ROOT / "sdk/LISEZMOI.md",
        "LICENSE.txt": ROOT / "LICENSE",
        "include/xo_app.h": ROOT / "include/xo_app.h",
        "include/pad.h": ROOT / "include/pad.h",
        "include/xenonos.h": ROOT / "include/xenonos.h",
        "ld/app_user.ld": ROOT / "apps/app_user.ld",
        "ld/app.ld": ROOT / "apps/app.ld",
        "modele/main.c": ROOT / "sdk/modele/main.c",
        "outils.py": ROOT / "sdk/outils.py",                    # V1.37.0: pictures, pictograms, sounds, lines.
    }
    # V1.37.0: libxo, the templates (python xoa.py new NAME --modele ...) and the PC simulator (xoa.py run).
    for folder in ("libxo", "modeles", "simulateur"):
        for path in sorted((ROOT / "sdk" / folder).rglob("*")):
            if path.is_file() and "__pycache__" not in path.parts:
                files[path.relative_to(ROOT / "sdk").as_posix()] = path
    for name in EXAMPLES:
        for path in sorted((ROOT / "apps" / name).iterdir()):
            if path.is_file():
                files["exemples/%s/%s" % (name, path.name)] = path
    data = {name: path.read_bytes() for name, path in files.items()}
    data["SHA256SUMS.txt"] = "".join(hashlib.sha256(v).hexdigest() + "  " + k + "\n" for k, v in data.items()).encode()
    return data


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", type=Path, default=ROOT / "build")
    args = parser.parse_args()
    top = "XenonOS-SDK-v" + version()
    data = contents()
    args.out.mkdir(parents=True, exist_ok=True)
    archive = args.out / (top + ".zip")
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as output:
        for name, content in data.items():
            entry = zipfile.ZipInfo(top + "/" + name, STAMP)
            entry.compress_type = zipfile.ZIP_DEFLATED
            entry.external_attr = (0o100755 if name == "xoa.py" else 0o100644) << 16
            output.writestr(entry, content)
    with zipfile.ZipFile(archive) as check:
        assert check.testzip() is None
        assert check.namelist() == [top + "/" + name for name in data]
        for name, content in data.items():
            assert check.read(top + "/" + name) == content
    print("SDK: %s, %d files, %d bytes\nSHA256 %s" % (archive, len(data), archive.stat().st_size,
                                                      hashlib.sha256(archive.read_bytes()).hexdigest()))
    return archive


if __name__ == "__main__":
    main()

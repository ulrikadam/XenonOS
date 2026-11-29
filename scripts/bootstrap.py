"""Install a pinned portable Zig/Clang/LLD locally; no system changes."""
import argparse
import hashlib
from pathlib import Path
import shutil
import urllib.request
import zipfile

ROOT = Path(__file__).resolve().parents[1]
ARCHIVE = "zig-x86_64-windows-0.14.1.zip"
URL = "https://ziglang.org/download/0.14.1/" + ARCHIVE
SHA256 = "554f5378228923ffd558eac35e21af020c73789d87afeabf4bfd16f2e6feed2c"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--archive", type=Path)
    parser.add_argument("--destination", type=Path, default=ROOT / "tools/zig")
    args = parser.parse_args()
    archive = args.archive or ROOT / "build/downloads" / ARCHIVE
    if not archive.is_file():
        if args.archive:
            parser.error("archive not found")
        archive.parent.mkdir(parents=True, exist_ok=True)
        temporary = archive.with_suffix(".partial")
        print("Downloading official Zig 0.14.1 (82 MB)...", flush=True)
        urllib.request.urlretrieve(URL, temporary)
        temporary.replace(archive)
    with archive.open("rb") as stream:
        actual = hashlib.file_digest(stream, "sha256").hexdigest()
    if actual != SHA256:
        parser.error("SHA256 mismatch; nothing extracted")
    dest = args.destination.resolve()
    print("SHA256 verified. Extracting portable tools...", flush=True)
    with zipfile.ZipFile(archive) as zipped:
        for member in zipped.infolist():
            parts = member.filename.split("/")
            if len(parts) < 2 or member.is_dir():
                continue
            target = dest.joinpath(*parts[1:]).resolve()
            if not target.is_relative_to(dest):
                parser.error("unsafe archive path")
            target.parent.mkdir(parents=True, exist_ok=True)
            with zipped.open(member) as source, target.open("wb") as output:
                shutil.copyfileobj(source, output)
    if not (dest / "zig.exe").is_file():
        parser.error("missing zig.exe")
    (dest / "PROVENANCE.txt").write_text(URL + "\nSHA256 " + SHA256 + "\n", encoding="utf-8")
    print("Toolchain ready: " + str(dest))


if __name__ == "__main__":
    main()

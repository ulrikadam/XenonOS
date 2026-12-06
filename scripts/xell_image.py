"""XenonOS's 256 KiB image for FreeMyXe (M120, docs/DEMARRAGE-SANS-XELL.md).

FreeMyXe launches `xell-2f.bin`, 256 KiB built by XeLL Reloaded's Makefile:
its first stage (source/lv1) in the first 16 KiB, its second stage (the
blue screen) gzipped from 16 KiB on, zeros, and a footer of sixteen "x". The
first stage takes the six threads from the dashboard, inflates the second
stage into a 1 MiB buffer (puff, raw deflate after a 10-byte gzip header),
places it by its SECTION headers (load_elf_image: every allocated section at
its address, the NOBITS ones zeroed) and enters it: thread 0 at the entry
with r3 = 0, threads 1 to 5 at entry + 0x60 with r3 = their PIR.

This image keeps the first 16 KiB of the original byte for byte and puts
XenonOS's small loader (build/xenon-loader.elf, M118) in place of the blue
screen. It is made and checked on the PC; putting it on the key is M121's,
with the user's express yes.

    python scripts/xell_image.py ORIGINAL [OUT]

ORIGINAL is FreeMyXe 1.2.1's xell-2f.bin, or the zip it comes in. OUT
defaults to build/xell-xenonos.bin. Nothing is written unless every check
holds.
"""
import gzip
import hashlib
import struct
import sys
import zipfile
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SIZE = 256 * 1024
STAGE1 = 16 * 1024
FOOTER = b"x" * 16
GZIP_HEADER, GZIP_FOOTER = 10, 8
STAGE2_MOST = SIZE - STAGE1 - len(FOOTER) - GZIP_HEADER - GZIP_FOOTER    # XELL_STAGE2_SIZE, source/lv1/main.c.
INFLATED_MOST = 1024 * 1024                                              # stage2_elf[1024*1024].
SHF_ALLOC, SHT_NOBITS = 2, 8
LOADER_WINDOW = (0x01000000, 0x01100000)                                 # arch/powerpc/loader.ld.
XELL_WINDOW = (0x00000000, 0x1c000000)                                   # Below the first stage (0x1c040000).
# FreeMyXe 1.2.1 (bundled with XeLL Reloaded b1bb00b): the whole file, and its first 16 KiB.
ORIGINAL_SHA256 = "9400b8ca03445d4837390509fcbe2f5899d44d3c90e8adaddca71bb30bde6b18"
STAGE1_SHA256 = "516446739415bb98d38f96f7743f647f92cb04a5affd10793c8d89f7f797c315"


def read_original(path):
    path = Path(path)
    if zipfile.is_zipfile(path):
        with zipfile.ZipFile(path) as z:
            return z.read("xell-2f.bin")
    return path.read_bytes()


def make(original, loader):
    """The image: the original's first 16 KiB, the loader gzipped, zeros, the footer."""
    body = gzip.compress(loader, 9, mtime=0)
    if len(original) < STAGE1 or len(body) > SIZE - STAGE1 - len(FOOTER):
        return None
    image = original[:STAGE1] + body
    return image + bytes(SIZE - len(FOOTER) - len(image)) + FOOTER


def inflate(image):
    """What the first stage inflates (puff over STAGE2_MOST bytes after the header), or None."""
    if image[STAGE1:STAGE1 + 4] != b"\x1f\x8b\x08\x00":                # main.c: the only header it takes.
        return None
    d = zlib.decompressobj(-15)
    try:
        out = d.decompress(image[STAGE1 + GZIP_HEADER:STAGE1 + GZIP_HEADER + STAGE2_MOST], INFLATED_MOST + 1)
    except zlib.error:
        return None
    if not d.eof or len(out) > INFLATED_MOST:
        return None
    used = STAGE2_MOST - len(d.unused_data)                              # Deflate bytes the stream took.
    return out, STAGE1 + GZIP_HEADER + used


def lv1_place(elf):
    """load_elf_image: [(address, bytes)] for every allocated section, NOBITS as zeros; and the entry."""
    if len(elf) < 52 or elf[:4] != b"\x7fELF" or elf[4] != 1 or elf[5] != 2:
        return None
    entry, = struct.unpack(">I", elf[24:28])
    shoff, = struct.unpack(">I", elf[32:36])
    shentsize, shnum, shstrndx = struct.unpack(">HHH", elf[46:52])
    if shentsize != 40 or not shnum or shoff + 40 * shnum > len(elf) or shstrndx >= shnum:
        return None
    pieces = []
    for i in range(shnum):
        _, kind, flags, address, offset, size = struct.unpack(">6I", elf[shoff + 40 * i:shoff + 40 * i + 24])
        if not (flags & SHF_ALLOC) or not size:
            continue
        if kind == SHT_NOBITS:
            pieces.append((address, bytes(size)))
        else:
            if offset + size > len(elf):
                return None
            pieces.append((address, elf[offset:offset + size]))
    return pieces, entry


def segments_place(elf):
    """What a program-header loader places (XeLL's second stage, our loader): {address: byte} as runs."""
    phoff, = struct.unpack(">I", elf[28:32])
    phnum, = struct.unpack(">H", elf[44:46])
    runs = []
    for i in range(phnum):
        kind, offset, vaddr, _, filesz, memsz = struct.unpack(">6I", elf[phoff + 32 * i:phoff + 32 * i + 24])
        if kind == 1:
            runs.append((vaddr, elf[offset:offset + filesz] + bytes(memsz - filesz)))
    return runs


def problem(image, original, loader=None, window=LOADER_WINDOW):
    """None when the image holds, else what is wrong. loader: the ELF it must carry."""
    if len(image) != SIZE:
        return "not 256 KiB"
    if image[:STAGE1] != original[:STAGE1]:
        return "the first stage is not the original's"
    if image[-len(FOOTER):] != FOOTER:
        return "not the original's footer"
    got = inflate(image)
    if not got:
        return "the first stage could not inflate it"
    elf, end = got
    if any(image[end + GZIP_FOOTER:SIZE - len(FOOTER)]):
        return "not zeros between the stage and the footer"
    if loader is not None and elf != loader:
        return "it does not inflate to the loader"
    placed = lv1_place(elf)
    if not placed:
        return "the first stage could not place it"
    pieces, entry = placed
    for address, data in pieces:
        if address < window[0] or address + len(data) > window[1]:
            return "a section outside its place"
    if loader is None:
        return None
    # The first stage places by sections, the loader was tried placed by segments (M118): the same bytes.
    memory = {}
    for address, data in pieces:
        for k, b in enumerate(data):
            if memory.setdefault(address + k, b) != b:
                return "two sections on one byte"
    expected = {}
    for address, data in segments_place(elf):
        for k, b in enumerate(data):
            expected[address + k] = b
    if any(expected.get(address) != b for address, b in memory.items()):
        return "placed by sections, it is not what its segments hold"
    # Between two sections the segments hold only padding, which the first stage leaves as it is.
    if any(b for address, b in expected.items() if address not in memory):
        return "a byte of its segments the first stage would not place"
    if entry != window[0]:
        return "not entered at its start"
    start = memory
    if bytes(start[entry + k] for k in range(4, 8)) != b"_arg" or start[entry + 0x60] >> 2 != 0x12:
        return "not the kernel's entry contract (_arg, a branch at entry + 0x60)"
    return None


def main():
    if len(sys.argv) not in (2, 3):
        print(__doc__)
        return 2
    original = read_original(sys.argv[1])
    if hashlib.sha256(original).hexdigest() != ORIGINAL_SHA256:
        print("Not FreeMyXe 1.2.1's xell-2f.bin: nothing written.")
        return 1
    if problem(original, original, None, XELL_WINDOW):
        print("The original does not pass the checks: nothing written.")
        return 1
    loader = (ROOT / "build/xenon-loader.elf").read_bytes()
    image = make(original, loader)
    if image is None or problem(image, original, loader):
        print("The image does not hold: nothing written. " + (problem(image, original, loader) if image else "too large"))
        return 1
    out = Path(sys.argv[2]) if len(sys.argv) == 3 else ROOT / "build/xell-xenonos.bin"
    out.write_bytes(image)
    elf, end = inflate(image)
    print("Image: %s, %d bytes, SHA256 %s" % (out.name, len(image), hashlib.sha256(image).hexdigest()))
    print("First stage: the original's 16 KiB (SHA256 %s)" % hashlib.sha256(image[:STAGE1]).hexdigest())
    print("Loader: %d bytes, %d gzipped (room %d), SHA256 %s" % (len(elf), end + GZIP_FOOTER - STAGE1, SIZE - STAGE1 - len(FOOTER),
                                                                  hashlib.sha256(elf).hexdigest()))
    return 0


if __name__ == "__main__":
    sys.exit(main())

"""XenonOS's 256 KiB image for FreeMyXe (M120, scripts/xell_image.py,
docs/DEMARRAGE-SANS-XELL.md): XeLL Reloaded's first stage, the first 16 KiB
of FreeMyXe 1.2.1's xell-2f.bin byte for byte, with XenonOS's small loader
in place of the blue screen.

On the PC: the original passes the same checks (so they say what the first
stage does); the image keeps the first stage, its size and footer; it
inflates as puff would to the very loader built (M118; since M123 with the
screen and the logo); placed by sections
as the first stage places it, every byte is what the loader's segments hold;
the entry and its contract. Damaged images are refused, each for its own
reason. The script's assumptions are read again in XeLL's source.

Needs the original (work/downloads, outside the project): skipped without it.
Nothing here was observed on a console.
"""
import gzip
import struct
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import xell_image as xi  # noqa: E402

PACKAGE = ROOT.parents[1] / "work/downloads/FreeMyXe-1.2.1-xell-b1bb00b.zip"
LV1 = ROOT.parents[1] / "work/xell-reloaded/source/lv1"


def section_header(elf, name):
    shoff, = struct.unpack(">I", elf[32:36])
    shnum, shstrndx = struct.unpack(">HH", elf[48:52])
    names = struct.unpack(">I", elf[shoff + 40 * shstrndx + 16:shoff + 40 * shstrndx + 20])[0]
    for i in range(shnum):
        at = shoff + 40 * i
        n, = struct.unpack(">I", elf[at:at + 4])
        if elf[names + n:elf.index(b"\0", names + n)].decode() == name:
            return at
    raise KeyError(name)


def put32(data, at, value):
    return data[:at] + struct.pack(">I", value) + data[at + 4:]


@unittest.skipUnless(PACKAGE.is_file(), "FreeMyXe 1.2.1's package is not on this PC")
class ImageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.original = xi.read_original(PACKAGE)
        cls.loader = (ROOT / "build/xenon-loader.elf").read_bytes()
        cls.image = xi.make(cls.original, cls.loader)

    def test_the_original_is_the_one_studied(self):
        import hashlib
        self.assertEqual(hashlib.sha256(self.original).hexdigest(), xi.ORIGINAL_SHA256)
        self.assertEqual(hashlib.sha256(self.original[:xi.STAGE1]).hexdigest(), xi.STAGE1_SHA256)
        # The checks describe the first stage: XeLL's own image passes them, its blue screen below the first stage.
        self.assertIsNone(xi.problem(self.original, self.original, None, xi.XELL_WINDOW))

    def test_the_image_holds(self):
        self.assertIsNotNone(self.image)
        self.assertIsNone(xi.problem(self.image, self.original, self.loader))
        self.assertEqual(len(self.image), 262144)
        self.assertEqual(self.image[:16384], self.original[:16384])
        elf, end = xi.inflate(self.image)
        self.assertEqual(elf, self.loader)
        self.assertLess(end, 262144 - 16)

    def test_the_image_built_is_this_one(self):
        built = ROOT / "build/xell-xenonos.bin"
        if built.is_file():
            self.assertEqual(built.read_bytes(), self.image)

    def damaged(self):
        o, loader, image = self.original, self.loader, self.image
        text = section_header(loader, ".text")
        padding = struct.unpack(">I", loader[section_header(loader, ".boot") + 16:section_header(loader, ".boot") + 20])[0] + 356
        mark = struct.unpack(">I", loader[section_header(loader, ".boot") + 16:section_header(loader, ".boot") + 20])[0] + 4
        same = lambda new: (xi.make(o, new), new)
        return [
            ("a byte of the first stage", (image[:100] + bytes([image[100] ^ 1]) + image[101:], loader)),
            ("the footer", (image[:-1] + b"y", loader)),
            ("one byte short", (image[:-17] + image[-16:], loader)),
            ("one byte more", (image[:-16] + b"\0" + image[-16:], loader)),
            ("a gzip header with a name", (image[:16387] + b"\x08" + image[16388:], loader)),
            ("the stream cut", (image[:16384 + 2000] + bytes(262144 - 16 - 16384 - 2000) + image[-16:], loader)),
            ("a byte between the stage and the footer", (image[:200000] + b"\1" + image[200001:], loader)),
            ("another loader", (image, loader[:-4] + b"XXXX")),
            ("a section outside its place", same(put32(loader, text + 12, 0x00100000))),
            ("a section past its place", same(put32(loader, section_header(loader, ".stack") + 20, 0x00200000))),
            ("two sections on one byte", same(put32(loader, text + 12, 0x01000100))),
            ("entered elsewhere", same(put32(loader, 24, 0x01000170))),
            ("not the kernel's mark", same(loader[:mark] + b"_ARG" + loader[mark + 4:])),
            ("a byte the first stage would not place", same(loader[:padding] + b"\1" + loader[padding + 1:])),
            ("not an ELF", same(b"\x7fELG" + loader[4:])),
        ]

    def test_damaged_images_refused(self):
        damaged = self.damaged()
        self.assertEqual(len(damaged), 15)
        for name, (image, loader) in damaged:
            with self.subTest(damage=name):
                self.assertNotEqual((image, loader), (self.image, self.loader), name)
                self.assertIsNotNone(xi.problem(image, self.original, loader), name)

    def test_too_large_refused(self):
        import os
        noise = os.urandom(300 * 1024)                    # Does not compress: more than the room.
        self.assertIsNone(xi.make(self.original, noise))
        big = gzip.compress(bytes(2 * 1024 * 1024), 9, mtime=0)   # Fits, but inflates past the 1 MiB buffer.
        image = self.original[:16384] + big + bytes(262144 - 16 - 16384 - len(big)) + b"x" * 16
        self.assertIsNone(xi.inflate(image))


@unittest.skipUnless((LV1 / "main.c").is_file(), "XeLL Reloaded's source is not on this PC")
class SourceTests(unittest.TestCase):
    """What the script assumes, read again in XeLL Reloaded's first stage and Makefile."""

    def setUp(self):
        self.main = (LV1 / "main.c").read_text(encoding="utf-8", errors="replace")
        self.make = (LV1.parents[1] / "Makefile").read_text(encoding="utf-8", errors="replace")

    def test_layout(self):
        for line in ("#define GZIP_HEADER_SIZE 10", "#define GZIP_FOOTER_SIZE 8", "#define XELL_SIZE (256*1024)",
                     "#define XELL_FOOTER_SIZE 16", "#define XELL_STAGE1_SIZE (16*1024)",
                     "static unsigned char stage2_elf[1024*1024];"):
            self.assertIn(line, self.main)
        self.assertIn('@echo -n "xxxxxxxxxxxxxxxx" >> $@', self.make)
        self.assertIn("@dd if=stage2.elf32.gz of=$@ conv=notrunc bs=16384 seek=1", self.make)
        self.assertEqual(xi.STAGE2_MOST, 256 * 1024 - 16 * 1024 - 16 - 10 - 8)

    def test_how_it_places_and_enters(self):
        self.assertIn("if (stage2[0]!=0x1f || stage2[1]!=0x8b || stage2[2]!=0x08 || stage2[3]!=0x00){", self.main)
        self.assertIn("int res=puff(stage2_elf,&destsize,&stage2[GZIP_HEADER_SIZE],&srcsize);", self.main)
        self.assertIn("if (!(shdr->sh_flags & SHF_ALLOC) || shdr->sh_size == 0)", self.main)
        self.assertIn("if (shdr->sh_type == SHT_NOBITS) {", self.main)
        self.assertIn("secondary_hold_addr = ((long)entry) | 0x8000000000000060UL;", self.main)
        self.assertIn("jump(0, (long)entry, 0, (long)entry, 0);", self.main)


class FormTests(unittest.TestCase):
    def test_never_the_key(self):
        script = (ROOT / "scripts/xell_image.py").read_text(encoding="utf-8")
        for word in ("BadUpdatePayload", "D:\\\\", "D:/", "FreeMyXe.ini"):
            self.assertNotIn(word, script)
        self.assertEqual(script.count(".write_bytes("), 1)


if __name__ == "__main__":
    unittest.main()

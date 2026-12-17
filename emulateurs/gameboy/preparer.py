"""Copies the parts of Gambatte (libretro's fork, revision b14881d3 of 27 November 2026) that GB.XOA builds, from
sources/ (the archive, unpacked as it came) into port/third_party/gambatte/, then makes there the changes the port
needs, each marked "XenonOS:" in the code. Run again, it starts from the archive's files each time: what is in
port/third_party/ is always these files and these changes, nothing else.

    python preparer.py

Kept (each file's licence read in its header, LISEZMOI.md): libgambatte/src, libgambatte/include, common/ (Sindre
Aamas, "GNU General Public License version 2"; the few files without a header, and bootloader.cpp/.h and
cartridge_libretro.cpp added by libretro, fall under the project's COPYING, GPL-2.0), libretro/gbcpalettes.h (the
Game Boy Color's own colours for Game Boy games; Sindre Aamas, GPL-2.0); COPYING.
Not kept: libretro.cpp (libretro's front end, replaced by port/main.c and port/gb_glue.cpp), cc_resampler (GPLv3),
blipper (MIT, not needed), gambatte_log.c, net_serial, libretro-common, the core options and their translations.
Written for XenonOS, GPL-2.0.
"""
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
SOURCES = HERE / "sources" / "gambatte-libretro-b14881d382d251c75dcf465ccc9e0f1e1bb39ca9"
OUT = HERE / "port" / "third_party"
G = "gambatte/"
STAGE = {}

NOT_KEPT_IN_SRC = set()          # Every file of libgambatte/src is kept.


def copy_all():
    global STAGE
    plan = [(SOURCES / "COPYING", OUT / "gambatte" / "COPYING"),
            (SOURCES / "libgambatte" / "libretro" / "gbcpalettes.h",
             OUT / "gambatte" / "libgambatte" / "libretro" / "gbcpalettes.h")]
    for folder in ("common", "libgambatte/include", "libgambatte/src"):
        for source in sorted((SOURCES / folder).rglob("*")):
            if source.is_file() and source.name not in NOT_KEPT_IN_SRC:
                plan.append((source, OUT / "gambatte" / source.relative_to(SOURCES)))
    STAGE = {target.relative_to(OUT).as_posix(): source.read_bytes() for source, target in plan}
    return len(plan)


def write_out():
    changed = 0
    for relative, data in STAGE.items():
        target = OUT / relative
        if not target.is_file() or target.read_bytes() != data:
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(data)
            changed += 1
    for old in [p for p in OUT.rglob("*") if p.is_file()]:
        if old.relative_to(OUT).as_posix() not in STAGE:
            old.unlink()
    return changed


def read(relative):
    text = STAGE[relative].decode("latin-1")
    return text.replace("\r\n", "\n"), "\r\n" in text


def write(relative, text, crlf):
    STAGE[relative] = (text.replace("\n", "\r\n") if crlf else text).encode("latin-1")


def patch(relative, old, new, count=1):
    """Replaces `old` by `new` in one file of third_party/, `count` times exactly (or stops everything)."""
    relative = G + relative
    text, crlf = read(relative)
    found = text.count(old)
    if found != count:
        sys.exit("preparer : %s : %d fois au lieu de %d : %r" % (relative, found, count, old[:80]))
    write(relative, text.replace(old, new), crlf)


def cut(relative, start, end, new):
    """Replaces what lies from `start` up to `end` (kept) by `new`; each found once exactly."""
    relative = G + relative
    text, crlf = read(relative)
    if text.count(start) != 1 or text.count(end) != 1:
        sys.exit("preparer : %s : bornes %r / %r introuvables ou doubles" % (relative, start[:60], end[:60]))
    a = text.index(start)
    b = text.index(end, a)
    write(relative, text[:a] + new + text[b:], crlf)


def patch_all():
    # 1. No string streams nor files: the game, its saves and its state come and go through memory (GB.XOA).
    patch("libgambatte/src/gambatte.cpp", "#include <sstream>\n",
          "/* XenonOS: <sstream> not included (nothing of it is used). */\n")
    patch("libgambatte/src/mem/cartridge_libretro.cpp", "#include <fstream>\n\n#include <libretro.h>\n",
          "/* XenonOS: no files, no libretro (the cartridge's memory goes to GB.XOA, which keeps it). */\n")

    # 2. The colours in 32 bits: libretro builds Gambatte in 16 bits (RGB565), and its 32-bit path gave each colour
    # its 5 bits as they are (0 to 31 of 255: a picture almost black). Each is widened to 8 bits here. And each
    # colour computed is kept (32 768 at most): the colour correction raises numbers to powers six times a colour,
    # and a Game Boy Color game may change its colours on every line.
    patch("libgambatte/src/video_libretro.cpp",
          "#else\n      return rFinal << 16 | gFinal << 8 | bFinal;\n#endif\n   }\n",
          "#else\n      /* XenonOS: 5 bits widened to 8 (they were given as they are: 0 to 31 of 255). */\n"
          "      return (rFinal << 3 | rFinal >> 2) << 16 | (gFinal << 3 | gFinal >> 2) << 8 | (bFinal << 3 | bFinal >> 2);\n"
          "#endif\n   }\n")
    patch("libgambatte/src/video_libretro.cpp",
          "   video_pixel_t LCD::gbcToRgb32(const unsigned bgr15)\n   {\n",
          "   /* XenonOS: each colour computed once while the settings stay (a word: the colour, and bit 24 set). */\n"
          "   static uint_least32_t xenonos_colours[0x8000];\n"
          "   static unsigned long xenonos_colours_for = 0xFFFFFFFFul;\n"
          "   video_pixel_t LCD::gbcToRgb32(const unsigned bgr15)\n   {\n"
          "      union { float f; uint_least32_t u; } light;\n"
          "      light.f = colorCorrectionBrightness;\n"
          "      unsigned long settings = (colorCorrection ? 1ul : 0ul) | (unsigned long)(colorCorrectionMode & 1u) << 1\n"
          "         | (unsigned long)(darkFilterLevel & 0xFFu) << 2 | (unsigned long)(light.u >> 10) << 10;\n"
          "      if (settings != xenonos_colours_for)\n"
          "      {\n"
          "         std::memset(xenonos_colours, 0, sizeof xenonos_colours);\n"
          "         xenonos_colours_for = settings;\n"
          "      }\n"
          "      uint_least32_t &kept = xenonos_colours[bgr15 & 0x7FFF];\n"
          "      if (!kept)\n"
          "         kept = (uint_least32_t)gbcToRgb32Computed(bgr15 & 0x7FFF) | 0x1000000ul;\n"
          "      return (video_pixel_t)(kept & 0xFFFFFFul);\n"
          "   }\n\n"
          "   video_pixel_t LCD::gbcToRgb32Computed(const unsigned bgr15)\n   {\n")
    patch("libgambatte/src/video.h", "      video_pixel_t gbcToRgb32(const unsigned bgr15);\n",
          "      video_pixel_t gbcToRgb32(const unsigned bgr15);\n"
          "      /* XenonOS: the colour computed (gbcToRgb32 keeps each). */\n"
          "      video_pixel_t gbcToRgb32Computed(const unsigned bgr15);\n")

    # 3. The palettes' tables: found by a search through the lists themselves, without libretro-common's hash map
    # (rhmap.h, not kept).
    patch("libgambatte/libretro/gbcpalettes.h", "#include <array/rhmap.h>\n",
          "/* XenonOS: no libretro-common (array/rhmap.h): the lists are searched (findPal, below). */\n#include <string.h>\n")
    cut("libgambatte/libretro/gbcpalettes.h", "static const unsigned short **gbcDirPaletteMap   = NULL;", "#if 0\n",
        "/* XenonOS: a search through each list, in the place of the hash maps (and their initPaletteMaps). */\n"
        "static const unsigned short *findPal(const GbcPaletteEntry *list, unsigned n, const char *title)\n"
        "{\n"
        "\tfor (unsigned i = 0; i < n; i++)\n"
        "\t\tif (strcmp(list[i].title, title) == 0)\n"
        "\t\t\treturn list[i].p;\n"
        "\treturn NULL;\n"
        "}\n\n"
        "static const unsigned short *findGbcDirPal(const char *const title)\n"
        "{\n"
        "\treturn findPal(gbcDirPalettes, sizeof gbcDirPalettes / sizeof gbcDirPalettes[0], title);\n"
        "}\n\n"
        "static const unsigned short *findGbcTitlePal(const char *const title)\n"
        "{\n"
        "\treturn findPal(gbcTitlePalettes, sizeof gbcTitlePalettes / sizeof gbcTitlePalettes[0], title);\n"
        "}\n\n"
        "static const unsigned short *findSgbTitlePal(const char *const title)\n"
        "{\n"
        "\treturn findPal(sgbTitlePalettes, sizeof sgbTitlePalettes / sizeof sgbTitlePalettes[0], title);\n"
        "}\n\n")


def main():
    n = copy_all()
    patch_all()
    changed = write_out()
    print("%d fichiers gardes, %d ecrits (les autres n'ont pas change)" % (n, changed))
    return 0


if __name__ == "__main__":
    sys.exit(main())

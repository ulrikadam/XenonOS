"""Writes sdk/libxo/xo_tables.c: the kernel's 6 x 9 letters (kernel/video.c's glyph(), compiled for the PC and
asked for every code), and the tables of libxo's integer maths (the sine of a quarter turn, the arc tangent of
0 to 1), so that a program without floating point needs none.

    python scripts/make_libxo_tables.py
"""
import math
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig  # noqa: E402


def glyphs():
    """[(code, 8 rows)] for 32 to 255: rows 1 to 8 of the kernel's cell (row 0 stays empty), 5 bits each."""
    text = (ROOT / "kernel/video.c").read_text(encoding="utf-8")
    start = text.index("/* Original minimal 5x7 uppercase font.")
    end = text.index("u32 xo_video_printable(u32 code)")
    harness = ("typedef unsigned char u8;\ntypedef unsigned int u32;\n#include <stdio.h>\n" + text[start:end]
               + "\nint main(void) {\n    for (u32 c = 32; c < 256; ++c) {\n        for (u32 r = 0; r < 8; ++r)"
                 " printf(\"%u \", glyph((char)c, r));\n        printf(\"\\n\");\n    }\n    return 0;\n}\n")
    with tempfile.TemporaryDirectory() as work:
        source, program = Path(work) / "font.c", Path(work) / "font.exe"
        source.write_text(harness, encoding="utf-8")
        subprocess.run([find_zig(), "cc", "-O1", "-w", str(source), "-o", str(program)], check=True)
        lines = subprocess.run([str(program)], check=True, capture_output=True, text=True).stdout.split("\n")
    return [[int(v) for v in line.split()] for line in lines if line.strip()]


def main():
    rows = glyphs()
    assert len(rows) == 224 and all(len(r) == 8 for r in rows)
    sines = [round(math.sin(i * math.pi / 512) * 65536) for i in range(257)]    # 0 to a quarter turn, 4 by 4.
    tangents = [round(math.atan(i / 256) / (2 * math.pi) * 4096 * 16) for i in range(257)]   # 1/16 of a 4096th.
    out = ["/* libxo's tables (include \"xo.h\"), written by scripts/make_libxo_tables.py: do not edit. */",
           "#define XO_APP_LIBRARY 1                       /* One of libxo's own files (xo_app.h). */",
           "#include \"xo.h\"", "",
           "/* The kernel's letters (kernel/video.c), codes 32 to 255: rows 1 to 8 of the 6 x 9 cell, the left",
           " * point at bit 4. */",
           "const u8 xo_font[224][8] = {"]
    for i in range(0, 224, 4):
        out.append("    " + " ".join("{%s}," % ",".join(str(v) for v in rows[i + k]) for k in range(4)))
    out += ["};", "",
            "/* sin(i / 1024 of a turn) * 65536, i = 0, 4, ... 1024 (257 values). */",
            "const int xo_sine_table[257] = {"]
    for i in range(0, 257, 12):
        out.append("    " + ", ".join(str(v) for v in sines[i:i + 12]) + ",")
    out += ["};", "",
            "/* atan(i / 256), in 4096ths of a turn times 16, i = 0 to 256. */",
            "const unsigned short xo_atan_table[257] = {"]
    for i in range(0, 257, 14):
        out.append("    " + ", ".join(str(v) for v in tangents[i:i + 14]) + ",")
    out += ["};", ""]
    target = ROOT / "sdk/libxo/xo_tables.c"
    target.write_text("\n".join(out), encoding="utf-8", newline="\n")
    print("written:", target.relative_to(ROOT))


if __name__ == "__main__":
    main()

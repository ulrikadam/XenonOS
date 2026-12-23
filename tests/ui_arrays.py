"""The interface's arrays by their names (glyphs_title, icons_big...), wherever they are since V1.85.0: in
kernel/ui_assets.c, or in interface/INTERFACE.DAT at the place kernel/ui_assets.c gives (xo_ui_places).
Read apart from the kernel's loader (kernel/ui_file.c) and from the script that writes both."""
import hashlib
from pathlib import Path
import re
import struct

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "kernel/ui_assets.c"
FILE = ROOT / "interface/INTERFACE.DAT"
FONT_PARTS = ("glyphs_", "advance_", "slot_", "box_", "offset_")
ICON_PARTS = ("icons_", "slots_", "icon_box_", "icon_offset_")


def source_arrays(text):
    out = {}
    for m in re.finditer(r"const (u8|u32|short) (\w+)\[(\d+)\] = \{(.*?)\};", text, re.S):
        kind, name, n, body = m.groups()
        values = [int(v.rstrip("u"), 0) for v in re.findall(r"-?0x[0-9a-fA-F]+|-?\d+u?", body)]
        assert len(values) == int(n), name
        out[name] = (kind, values)
    return out


def places(text=None):
    """(font?, name, a, b, c, at, count) for each moved font or set of pictograms."""
    text = SOURCE.read_text(encoding="utf-8") if text is None else text
    found = []
    for m in re.finditer(r"\{([01])u, &xo_(?:font|icons)_(\w+), (\d+)u, (\d+)u, (\d+)u, \{([^}]*)\}, \{([^}]*)\}\}", text):
        font, name, a, b, c, at, count = m.groups()
        found.append((font == "1", name, int(a), int(b), int(c), [int(x.rstrip("u")) for x in at.split(",")],
                      [int(x.rstrip("u")) for x in count.split(",")]))
    return found


def arrays():
    """{name: (kind, values)} of every array, from the kernel's file and from INTERFACE.DAT."""
    text = SOURCE.read_text(encoding="utf-8")
    out = source_arrays(text)
    data = FILE.read_bytes()
    want = re.search(r"const u32 xo_ui_file_bytes = (\d+)u;", text)
    assert want and int(want.group(1)) == len(data), "INTERFACE.DAT is not this kernel's (length)"
    assert hashlib.sha256(data).digest() == bytes(out["xo_ui_file_sha256"][1]), "INTERFACE.DAT is not this kernel's"
    for font, name, _, _, _, at, count in places(text):
        parts = FONT_PARTS if font else ICON_PARTS
        for j, prefix in enumerate(parts):
            if j == len(parts) - 1:
                out[prefix + name] = ("u32", list(struct.unpack_from(">%dI" % count[j], data, at[j])))
            else:
                out[prefix + name] = ("u8", list(data[at[j]:at[j] + count[j]]))
    return out


def metrics():
    """{name: (a, b, c)} of the moved fonts (width, height, baseline) and pictograms (size, count, 0)."""
    return {name: (a, b, c) for _, name, a, b, c, _, _ in places()}

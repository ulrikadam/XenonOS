"""V1.86.0 (the user's "Changer toutes les petites images par de vraies", 23 December 2026): the real objects of
the menu's cards (scripts/objets_reels.py) as the kernel draws them, written to interface/objets.bin, which
scripts/make_ui_assets.py puts in APP\\INTERFACE.DAT. Slow (some 45 s): run it when objets_reels.py changes.

For each card pictogram (make_ui_assets.CARD_ICONS):
- the card's picture, CARD_SIZE points a side, its ink only: for each point its colour with no plastic (the
  accent black), how much the plastic adds (D, for an accent of 128 on each colour: the kernel adds D x accent
  / 128), and its coverage. The plastic thus takes any theme's colour;
- the tile's picture for the interface "Arc" (the user's choice B): the object in dark plastic, turned a little,
  ARC_SIZE points a side for a tile ARC_TILE_HEIGHT high, its ink only, colour and coverage.

objets.bin: b"XOOB0001", the count (u32 big-endian), then for each: its name (12 bytes, zeros after), the card's
box (x, y, w, h: a byte each) and its w x h x 5 bytes (R, G, B, D, A), the tile's box and its w x h x 4 bytes
(R, G, B, A).

    python scripts/make_objets.py
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import objets_reels  # noqa: E402
from make_ui_assets import CARD_ICONS  # noqa: E402

CARD_SIZE = 96
ARC_SIZE = 124
ARC_TILE_HEIGHT = 128
ARC_ACCENT = (92, 90, 110)
ARC_TURN = -14
MAGIC = b"XOOB0001"
OUT = ROOT / "interface" / "objets.bin"


def straight(img, size, turn=0):
    if turn:
        img = img.rotate(turn, resample=Image.BICUBIC, expand=True)
    return np.asarray(img.resize((size, size), Image.LANCZOS).convert("RGBA")).astype(int)


def box_of(alpha):
    rows, cols = np.nonzero(alpha.max(axis=1))[0], np.nonzero(alpha.max(axis=0))[0]
    return int(cols[0]), int(rows[0]), int(cols[-1]) + 1 - int(cols[0]), int(rows[-1]) + 1 - int(rows[0])


def card(name):
    none = straight(objets_reels.draw_premultiplied(name, (0, 0, 0)), CARD_SIZE)
    grey = straight(objets_reels.draw_premultiplied(name, (128, 128, 128)), CARD_SIZE)
    alpha = none[..., 3]
    adds = np.clip(np.rint((grey[..., :3] - none[..., :3]).mean(axis=2)), 0, 255)
    x, y, w, h = box_of(alpha)
    points = np.dstack([none[..., :3], adds, alpha])[y:y + h, x:x + w]
    points[points[..., 4] == 0] = 0
    return bytes([x, y, w, h]) + points.astype(np.uint8).tobytes()


def tile(name):
    rgba = straight(objets_reels.draw_premultiplied(name, ARC_ACCENT), ARC_SIZE, ARC_TURN)
    x, y, w, h = box_of(rgba[..., 3])
    points = rgba[y:y + h, x:x + w]
    points[points[..., 3] == 0] = 0
    return bytes([x, y, w, h]) + points.astype(np.uint8).tobytes()


def build():
    out = bytearray(MAGIC) + len(CARD_ICONS).to_bytes(4, "big")
    for name in CARD_ICONS:
        out += name.encode("ascii").ljust(12, b"\0") + card(name) + tile(name)
    return bytes(out)


def read(data=None):
    """objets.bin's entries: name -> (card box, card bytes, tile box, tile bytes)."""
    data = OUT.read_bytes() if data is None else data
    assert data[:8] == MAGIC
    count, at, got = int.from_bytes(data[8:12], "big"), 12, {}
    for _ in range(count):
        name = data[at:at + 12].rstrip(b"\0").decode("ascii")
        at += 12
        parts = []
        for each in (5, 4):
            x, y, w, h = data[at:at + 4]
            parts += [(x, y, w, h), data[at + 4:at + 4 + w * h * each]]
            at += 4 + w * h * each
        got[name] = tuple(parts)
    assert at == len(data)
    return got


def main():
    data = build()
    OUT.parent.mkdir(exist_ok=True)
    OUT.write_bytes(data)
    print("interface/objets.bin (%d bytes, %d objects) written" % (len(data), len(CARD_ICONS)))


if __name__ == "__main__":
    main()

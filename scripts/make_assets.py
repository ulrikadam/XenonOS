"""Draws the sample pictures with plain arithmetic and writes them as BMP.

No picture is taken from anywhere: a test card for the picture viewer and two
32 x 32 drawings for the game COMETE. Standard library only.
"""
import math
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BACK = (0x0a, 0x10, 0x20)           # Same as C_BACK in apps/comete/main.c.


def bmp24(width, height, pixel):
    """24-bit bottom-up BMP; pixel(x, y) returns (r, g, b), y = 0 at the top."""
    stride = (width * 3 + 3) // 4 * 4
    rows = []
    for y in range(height - 1, -1, -1):
        row = bytearray()
        for x in range(width):
            r, g, b = pixel(x, y)
            row += bytes((b, g, r))
        rows.append(bytes(row).ljust(stride, b"\0"))
    data = b"".join(rows)
    header = struct.pack("<2sIHHI", b"BM", 54 + len(data), 0, 0, 54)
    info = struct.pack("<IiiHHIIiiII", 40, width, height, 1, 24, 0, len(data), 2835, 2835, 0, 0)
    return header + info + data


def blend(a, b, t):
    t = max(0.0, min(1.0, t))
    return tuple(round(a[i] + (b[i] - a[i]) * t) for i in range(3))


def test_card(x, y, width=320, height=180):
    """Colour bars, a grey ramp, a circle and a frame: easy to judge on screen."""
    if x in (0, width - 1) or y in (0, height - 1):
        return (255, 255, 255)                              # Frame: shows any cropping.
    bars = ((255, 255, 255), (255, 255, 0), (0, 255, 255), (0, 255, 0),
            (255, 0, 255), (255, 0, 0), (0, 0, 255), (0, 0, 0))
    if y < 100:
        colour = bars[x * 8 // width]
    elif y < 130:
        level = x * 255 // (width - 1)                      # Smooth grey ramp.
        colour = (level, level, level)
    else:
        colour = blend((20, 30, 90), (200, 80, 30), x / (width - 1))
    distance = math.hypot(x - width / 2, y - height / 2)
    if 58 <= distance < 60:
        colour = (255, 255, 255)                            # Must look round, not oval.
    if abs(x - width // 2) == abs(y - height // 2) and distance < 58:
        colour = (0, 0, 0)
    return colour


def star(x, y):
    """A four-pointed yellow star with a soft halo."""
    dx, dy = abs(x - 15.5), abs(y - 15.5)
    shape = (dx / 14.0) ** 0.55 + (dy / 14.0) ** 0.55       # Below 1: inside the star.
    glow = math.hypot(dx, dy) / 15.0
    if shape < 1.0:
        return blend((255, 255, 235), (255, 196, 40), shape)
    return blend((70, 60, 30), BACK, glow * 1.4)


def head(x, y):
    """A bright ball lit from the upper left."""
    distance = math.hypot(x - 15.5, y - 15.5)
    if distance > 14.5:
        return blend((60, 110, 150), BACK, (distance - 14.5) / 2.0)
    light = math.hypot(x - 11.0, y - 10.0) / 18.0
    return blend((255, 255, 250), (255, 190, 90), light)


def main():
    out = ROOT / "build"
    out.mkdir(exist_ok=True)
    (out / "MIRE.BMP").write_bytes(bmp24(320, 180, test_card))
    (out / "ETOILE.BMP").write_bytes(bmp24(32, 32, star))
    (out / "TETE.BMP").write_bytes(bmp24(32, 32, head))
    # An empty save file: exactly one sector of zeros (see docs/SAUVEGARDE.md).
    (out / "COMETE.SAV").write_bytes(bytes(512))
    (out / "WIFI.SAV").write_bytes(bytes(512))      # Blank: the kernel keeps known Wi-Fi networks there.


if __name__ == "__main__":
    main()

"""Draws the sample pictures with plain arithmetic and writes them as BMP,
PNG and JPEG, and makes a sample sound and a sample text.

Nothing is taken from anywhere: a test card for the picture viewer, two
32 x 32 drawings for the game COMETE, a scale of notes, numbered paragraphs.
Standard library only, except the JPEG, which needs Pillow and is skipped
without it.
"""
import io
import math
import struct
import zlib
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


def png24(width, height, pixel):
    """Plain 8-bit colour PNG, every row stored as it is (filter 0)."""
    def piece(name, body):
        return struct.pack(">I", len(body)) + name + body + struct.pack(">I", zlib.crc32(name + body))
    rows = b"".join(b"\0" + b"".join(bytes(pixel(x, y)) for x in range(width)) for y in range(height))
    return (b"\x89PNG\r\n\x1a\n" + piece(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
            + piece(b"IDAT", zlib.compress(rows, 9)) + piece(b"IEND", b""))


def jpeg(width, height, pixel):
    """Ordinary (not progressive) JPEG, or None when Pillow is not there."""
    try:
        from PIL import Image
    except ImportError:
        return None
    image = Image.new("RGB", (width, height))
    image.putdata([pixel(x, y) for y in range(height) for x in range(width)])
    out = io.BytesIO()
    image.save(out, "JPEG", quality=90, progressive=False)
    return out.getvalue()


def scale_of_notes(rate, channels):
    """Eight notes going up (with two channels: going down on the right):
    16-bit WAV, about five seconds."""
    notes = (262, 294, 330, 349, 392, 440, 494, 523)
    frames = bytearray()
    length = rate * 6 // 10
    for index in range(len(notes)):
        for n in range(length):
            fade = min(1.0, n / 400.0, (length - n) / 2000.0)       # No click at either end.
            left = math.sin(2 * math.pi * notes[index] * n / rate)
            right = math.sin(2 * math.pi * notes[-1 - index] * n / rate)
            frames += struct.pack("<h", int(9000 * fade * left))
            if channels == 2:
                frames += struct.pack("<h", int(9000 * fade * right))
    head = struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", 36 + len(frames), b"WAVE", b"fmt ", 16, 1, channels, rate,
                       rate * channels * 2, channels * 2, 16, b"data", len(frames))
    return head + bytes(frames)


def sample_text():
    """A few pages of French with its accents, written the usual way of
    today (UTF-8), each paragraph numbered so that a missing one shows."""
    lines = ["XenonOS : texte d'essai du lecteur", "",
             "Chaque paragraphe porte son numéro. En tournant les pages, on doit les voir tous, "
             "dans l'ordre, sans mot coupé en fin de ligne.", ""]
    for n in range(1, 61):
        lines.append("Paragraphe %d. Voilà une phrase assez longue pour dépasser la largeur de l'écran et "
                     "obliger le lecteur à la couper entre deux mots : élève, où, çà et là, Noël, maïs, "
                     "« guillemets », cœur écrit sans sa ligature, 100 °C." % n)
        lines.append("")
    lines.append("Fin du texte d'essai.")
    return "\r\n".join(lines).encode("utf-8")


def big_card(width, height):
    return lambda x, y: test_card(x * 320 // width, y * 180 // height)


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
    # The same card as PNG (enlarged on a 1280 x 720 screen) and as a large
    # JPEG (reduced), a sound and a text: docs/IMAGES.md, docs/SON.md.
    (out / "MIRE.PNG").write_bytes(png24(480, 270, big_card(480, 270)))
    picture = jpeg(1600, 900, big_card(1600, 900))
    if picture:
        (out / "MIRE.JPG").write_bytes(picture)
    # A light sound (44 KiB a second) and one as heavy as a CD (172 KiB a second).
    (out / "GAMME.WAV").write_bytes(scale_of_notes(22050, 1))
    (out / "GAMME44.WAV").write_bytes(scale_of_notes(44100, 2))
    (out / "LIVRE.TXT").write_bytes(sample_text())
    # An empty save file: exactly one sector of zeros (see docs/SAUVEGARDE.md).
    (out / "COMETE.SAV").write_bytes(bytes(512))
    (out / "WIFI.SAV").write_bytes(bytes(512))      # Blank: the kernel keeps known Wi-Fi networks there.
    (out / "REGLAGES.SAV").write_bytes(bytes(512))  # Blank: the interface's settings (M124, docs/INTERFACE.md).


NAMES = ("MIRE.BMP", "ETOILE.BMP", "TETE.BMP", "MIRE.PNG", "GAMME.WAV", "GAMME44.WAV", "LIVRE.TXT",
         "COMETE.SAV", "WIFI.SAV", "REGLAGES.SAV")


def made_if_needed():
    """main(), unless the files are there as this script made them (V1.21.1: 1.6 s saved a build). The
    mark holds the script's own SHA-256, whether Pillow made the JPEG, and each file's SHA-256."""
    import hashlib
    import json
    out = ROOT / "build"
    mark = out / "assets-faits.json"
    try:
        from PIL import Image  # noqa: F401
        names = NAMES + ("MIRE.JPG",)
    except ImportError:
        names = NAMES

    def state():
        return {"script": hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
                "files": {n: hashlib.sha256((out / n).read_bytes()).hexdigest() for n in names}}
    try:
        if json.loads(mark.read_text(encoding="utf-8")) == state():
            return False
    except (OSError, ValueError):
        pass
    main()
    mark.write_text(json.dumps(state(), indent=1), encoding="utf-8")
    return True


if __name__ == "__main__":
    main()

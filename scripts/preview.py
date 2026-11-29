"""Render the actual C code on the PC and untile it. NOT a console screenshot.
Optional dependency: Pillow, used only to encode PNG (not for compilation/tests).
"""
import ctypes
from pathlib import Path
import sys
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
from native_video import (BACKGROUND, Config, CrashFrame, load_renderer, snapshot, untile)

lib = load_renderer()
s, c = snapshot(1280, 720, 1280), Config()
assert lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)) == 0
buf = (ctypes.c_uint32 * (c.bytes // 4))()


def save(name):
    pixels = bytearray()
    for row in untile(c, buf):
        for word in row:
            pixels.extend(((word >> 8) & 255, (word >> 16) & 255, (word >> 24) & 255))
    dest = ROOT / "build" / name
    Image.frombytes("RGB", (c.width, c.height), bytes(pixels)).save(dest)
    print("Simulated PC rendering, NOT a console capture: " + str(dest))


assert lib.xo_console_init(ctypes.byref(c), buf, c.bytes, BACKGROUND) == 0
lib.xo_screen_boot(0, ctypes.byref(c), 0x00001000, 0)
lib.xo_console_puts(b"VECTEURS D'EXCEPTION INSTALLES\n")
lib.xo_screen_status(42, 0, None)
save("apercu-simule.png")

# Invented register values, only to show the layout of the report.
frame = CrashFrame(vector=0x700, srr0=0x00100abc, srr1_high=0x90000000, srr1=0x00081000,
                   lr=0x00100a40, r1=0x0010bfd0, nesting=1, last_vector=0x700)
assert lib.xo_screen_crash(ctypes.byref(frame), ctypes.byref(c), buf, c.bytes) == 0
save("apercu-exception-simule.png")

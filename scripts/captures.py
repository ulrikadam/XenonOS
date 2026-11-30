"""Renders a few screens of the real kernel code on the PC, for the
documentation. These are SIMULATIONS (the C code compiled for the PC, a
simulated USB bus and made-up Wi-Fi networks), NOT photographs of a console.
Needs Pillow. Usage: python scripts/captures.py"""
import ctypes
import sys
from pathlib import Path
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
import test_wificonnect as full
from native_video import Config, CrashFrame, MenuInfo, snapshot, untile

OUT = ROOT / "docs" / "images"
case = full.ConnectTests("test_twice_in_a_row")
full.ConnectTests.setUpClass()
case.setUp()
lib = case.lib
s, c = snapshot(1280, 720, 1280), Config()
assert lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)) == 0


def save(name):
    pixels = bytearray()
    for row in untile(c, case.buf):
        for word in row:
            pixels.extend(((word >> 8) & 255, (word >> 16) & 255, (word >> 24) & 255))
    Image.frombytes("RGB", (c.width, c.height), bytes(pixels)).resize((960, 540)).save(OUT / name, optimize=True)
    print("simulation:", name)


ap = full.ap
full.HOME[:] = [ap(1, b"Maison-Test", 6, 48), ap(2, b"Atelier", 1, 57), ap(3, b"Invites", 11, 63, "open"),
                ap(4, b"", 1, 66), ap(5, b"Ancienne box", 13, 78, "wpa")]
module = case.listed()                                  # Boot log, firmware start, passive scan.
lib.xo_screen_status(42, 0, None)
save("reseaux-wifi.png")

lib.xo_keyboard_open(b"MOT DE PASSE DU RESEAU CHOISI", 8)
for key in (0x10, 0x08, 0x10, 0x40, 0x08, 0x10, 0x02, 0x10):     # A few characters of no meaning.
    lib.xo_keyboard_input(key)
save("clavier.png")
lib.xo_keyboard_close()

module.dhcp = dict(case.LAN)
lib.xo_wifi_connect_page(0, full.PHRASE, len(full.PHRASE))
save("connexion-wifi.png")
lib.xo_wifi_disconnect()
lib.xo_wifi_forget()

info = MenuInfo(0, 0x1000, 0, c)
lib.xo_menu_start(ctypes.byref(info))
lib.xo_screen_status(42, 0, None)
save("menu.png")

# The graphical main menu, with an invented address and temperature.
assert lib.xo_gfx_begin(ctypes.byref(c), case.buf, c.bytes) == 0
lib.xo_launcher_forget()
lib.xo_launcher_show(c.width, c.height, 4, "M34   Wifi connect\xe9   62 \xb0C".encode("latin-1"),
                     b"WIFI : RECONNECTE, ADRESSE 192.168.1.20")
pixels = bytearray()
for row in untile(c, case.buf):
    for word in row:
        pixels.extend(((word >> 8) & 255, (word >> 16) & 255, (word >> 24) & 255))
Image.frombytes("RGB", (c.width, c.height), bytes(pixels)).save(OUT / "lanceur.png", optimize=True)
print("simulation: lanceur.png")
lib.xo_gfx_stop()

frame = CrashFrame(vector=0x700, srr0=0x00100abc, srr1_high=0x90000000, srr1=0x00081000,
                   lr=0x00100a40, r1=0x0010bfd0, nesting=1, last_vector=0x700)   # Invented values.
assert lib.xo_screen_crash(ctypes.byref(frame), ctypes.byref(c), case.buf, c.bytes) == 0
save("ecran-erreur.png")

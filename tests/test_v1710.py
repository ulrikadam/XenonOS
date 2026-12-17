"""V1.71.0 (the user's "je souhaite que tu dessines tout le thème ... un système 100 % fini", 16 December 2026): thirteen
themes, each with its own picture drawn from nothing (work/fonds_themes.py), its colours and its frosted glass
(work/themes_ecrits.py); Horizon stays as the user chose it.

- every folder is a theme the kernel reads whole, its picture one the kernel's own decoder reads, the screen's size;
- every theme is readable: the contrast of its texts (WCAG's ratio) against what is under them: the picture under
  the top bar, the tabs, the title and the keys' line; a plate of frosted glass anywhere on the picture;
- the tiles of the home in tiles say their words whole ("Programmes", not "Progra.").
Nothing here was observed on a console.
"""
import ctypes
import os
import sys
import unittest
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
from native_video import load_renderer  # noqa: E402
from test_v1630 import FaceTests, function  # noqa: E402

SHELL = (ROOT / "kernel/shell.c").read_text(encoding="utf-8")
THEMES = ROOT / "themes"
NAMES = {"Abysses": "Abysses", "Arc": "Arc", "Aurore": "Aurore",       # V1.74.0: Arc, the fourteenth.
         "Braise": "Braise", "Clair": "Clair", "Cosmos": "N\xe9buleuse",
         "Couchant": "Coucher de soleil", "Douce": "\xc9volution douce", "Foret": "For\xeat", "Horizon": "Horizon",
         "Minuit": "Minuit", "Neon": "N\xe9on", "Tuiles": "Tuiles vivantes", "Vitrine": "Vitrine"}
CLASSIC = {"texte": "#E8ECF8", "texte_vif": "#FFFFFF", "texte_doux": "#8090B0", "carte": "#17183F", "panneau": "#0E1230",
           "ligne_choisie": "#4C3FC2", "verre": "200"}
SW, SH = 160, 90                                        # The picture, small: a point for eight by eight.


def values(folder):
    out = dict(CLASSIC)
    for line in (folder / "THEME.TXT").read_bytes().decode("latin-1").splitlines():
        if "=" in line and not line.startswith(";"):
            key, value = line.split("=", 1)
            out[key.strip()] = value.strip()
    return out


def colour(text):
    return tuple(int(text[i:i + 2], 16) for i in (1, 3, 5))


def light(rgb):
    parts = [c / 255.0 for c in rgb]
    parts = [c / 12.92 if c <= 0.03928 else ((c + 0.055) / 1.055) ** 2.4 for c in parts]
    return parts[0] * 0.2126 + parts[1] * 0.7152 + parts[2] * 0.0722


def contrast(a, b):
    la, lb = light(a), light(b)
    return (max(la, lb) + 0.05) / (min(la, lb) + 0.05)


def worst(ink, points, part):
    """The contrast of an ink with the worst `part` of the points under it."""
    found = sorted(contrast(ink, p) for p in points)
    return found[int(len(found) * part)]


def mixed(a, b, t):
    return tuple(x + (y - x) * t for x, y in zip(a, b))


def rows(image, top, bottom):
    """The points of the rows `top` to `bottom` (of 720), the image's margins left out."""
    return [image.getpixel((x, y)) for y in range(top * SH // 720, max(top * SH // 720 + 1, bottom * SH // 720)) for x in range(5, SW - 5)]


def measures(folder):
    v = values(folder)
    whole = Image.open(folder / "FOND.JPG").convert("RGB")
    small = whole.resize((SW, SH), Image.BOX)
    blurred = whole.resize((32, 18), Image.BOX).resize((SW, SH), Image.BILINEAR)            # As through frosted glass.
    text, dim, bright = colour(v["texte"]), colour(v["texte_doux"]), colour(v["texte_vif"])
    tint = int(v["verre"]) * 3 // 5 / 255.0
    plates = [mixed(p, colour(v["carte"]), tint) for p in rows(blurred, 210, 600)]
    panels = [mixed(p, colour(v["panneau"]), 0.6) for p in rows(blurred, 185, 640)]
    mean = tuple(sum(p[i] for p in panels) / len(panels) for i in range(3))
    return {"barre": worst(text, rows(small, 24, 70), 0.1), "onglets": worst(dim, rows(small, 92, 124), 0.1),
            "titre": worst(text, rows(small, 150, 200), 0.1), "touches": worst(text, rows(small, 660, 696), 0.1),
            "carte": worst(text, plates, 0.05), "panneau": worst(text, panels, 0.05), "doux": worst(dim, panels, 0.05),
            "ligne": contrast(bright, mixed(mean, colour(v["ligne_choisie"]), 0.84))}


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ThemesTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()
        cls.folders = sorted(f for f in THEMES.iterdir() if f.is_dir())

    def tearDown(self):
        self.lib.xo_theme_use(None)

    def test_thirteen_of_them(self):
        self.assertEqual([f.name for f in self.folders], sorted(NAMES))
        self.assertLessEqual(len(self.folders), 16)                         # XO_MENU_THEMES.
        for folder in self.folders:
            self.assertTrue(folder.name.isascii() and folder.name.isalnum() and len(folder.name) <= 8, folder.name)
            self.assertEqual(sorted(p.name for p in folder.iterdir()), ["FOND.JPG", "THEME.TXT"], folder.name)
            self.assertEqual(values(folder)["nom"], NAMES[folder.name])
            self.assertLessEqual(len(NAMES[folder.name]), 23)               # XO_THEME_NAME, its end.

    def test_each_is_read_whole(self):
        for folder in self.folders:
            data = (folder / "THEME.TXT").read_bytes()
            lines = [l for l in data.decode("latin-1").splitlines() if l.strip() and not l.startswith(";") and not l.startswith("nom=")]
            t = ctypes.create_string_buffer(256)
            self.assertEqual(self.lib.xo_theme_read(data, len(data), t), len(lines), folder.name)      # Every line understood.
            self.assertEqual(values(folder).get("verre_depoli"), "oui", folder.name)

    def test_each_picture_is_one_the_kernel_reads(self):
        points = 1920 * 1080
        out = (ctypes.c_uint32 * points)()
        for folder in self.folders:
            data = (folder / "FOND.JPG").read_bytes()
            self.assertLess(len(data), 512 * 1024, folder.name)             # A light file: read at power-on.
            work = ctypes.create_string_buffer(len(data) + 5 * points)
            width, height = ctypes.c_uint32(), ctypes.c_uint32()
            code = self.lib.xo_picture_decode(data, len(data), out, points, work, len(work), ctypes.byref(width), ctypes.byref(height))
            self.assertEqual((code, width.value, height.value), (0, 1280, 720), folder.name)           # The screen's own size.
            reference = Image.open(folder / "FOND.JPG").convert("RGB")
            for x, y in ((0, 0), (640, 360), (1279, 719), (333, 111), (901, 577), (64, 700), (1200, 40)):
                got = out[y * 1280 + x]                                     # 0x00RRGGBB.
                want = reference.getpixel((x, y))
                apart = max(abs(((got >> (16 - 8 * i)) & 0xff) - want[i]) for i in range(3))
                self.assertLessEqual(apart, 6, (folder.name, x, y))        # Two decoders: a few levels apart.

    def test_each_is_readable(self):
        least = {"barre": 4.5, "onglets": 3.0, "titre": 4.5, "touches": 4.5, "carte": 4.5, "panneau": 4.5, "doux": 4.0, "ligne": 4.5}
        for folder in self.folders:
            found = measures(folder)
            for what, floor in least.items():
                if folder.name == "Horizon" and what in ("carte", "doux"):
                    floor = 3.0                                             # The user's own choice ("Oui, garde-le"), kept as it is.
                self.assertGreaterEqual(found[what], floor, (folder.name, what, round(found[what], 1)))


class TilesTests(FaceTests):
    def test_the_tiles_say_their_words_whole(self):
        self.use((THEMES / "Tuiles/THEME.TXT").read_bytes())
        self.section(0)
        self.lib.xo_shell_reset()
        self.orders(1000, 0)
        raw = self.orders(9000, 0).raw
        for words in (b"Programmes\0", "54 \xb0C \xb7 12 %\0".encode("latin-1"), "Cl\xe9 USB\0".encode("latin-1"), b"Wi-Fi\0"):
            self.assertIn(words, raw)
        self.assertNotIn(b"Progra.\0", raw)

    def test_the_largest_letters_that_fit(self):
        tile = function(SHELL, "static void home_tile(struct xo_canvas *c, const struct fonts *f, int x, int y, int w, int h, u32 entry, u32 chosen, u32 grow,")
        self.assertIn("fit(cut, sizeof(cut), head, f->small, (u32)(w - 2 * pad - mark - scaled(c, 8)));", tile)
        self.assertIn("if (font == f->title && (int)xo_text_width(font, line1) > room) font = f->body;", tile)
        self.assertIn("if (font == f->body && (int)xo_text_width(font, line1) > room) font = f->small;", tile)


if __name__ == "__main__":
    unittest.main()

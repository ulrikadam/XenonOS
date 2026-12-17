"""V1.18.0 (M150), the user's "il faut refaire tout le menu du bouton guide, il a encore l'ancienne interface"
(and V1.17.1, M149, which it carries):

- the guide button's panel drawn by the interface (kernel/shell.c xo_shell_panel), in the dialogs' style, over
  the image as it was: here the real shell.c and paint.c on the PC, over the player's screen, at 720 and 480
  lines; the previews docs/images/panneau-guide.png and panneau-attente.png are these drawings;
- kernel/main.c's panel, program_panel and kept_panel: what each offers, with its pictogram, and the image put
  back before each drawing (tests/test_panel.py runs the panel itself);
- the panel's three pictograms (pause, next, previous), at the tiny size only (scripts/make_ui_assets.py);
- the launcher of M34 (its grid, kernel/launcher.c, and its look for the pages, kernel/skin.c) taken out: dead
  since M124 (docs/A-FAIRE.md, 31), and the room for the kernel's reserve.
"""
import ctypes
import os
import unittest
from pathlib import Path

from native_video import Config, load_renderer, reference_index
from test_interface import Status
from test_v1150 import MAIN, function

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build"
HEADER = (ROOT / "include/ui_assets.h").read_text(encoding="utf-8")
ICONS = [line.strip().rstrip(",")[len("XO_ICON_"):].lower() for line in HEADER.splitlines()
         if line.strip().startswith("XO_ICON_") and "COUNT" not in line]
ICON = {name: number for number, name in enumerate(ICONS)}


class Panel(ctypes.Structure):
    _fields_ = [("icon", ctypes.c_uint32), ("label", ctypes.c_char * 48), ("name", ctypes.c_char * 64),
                ("choices", ctypes.c_char_p * 6), ("icons", ctypes.c_uint32 * 6), ("count", ctypes.c_uint32),
                ("chosen", ctypes.c_uint32), ("danger", ctypes.c_uint32)]


PLAYER = [("Reprendre le lecteur", "play"), ("Pause ou reprise", "pause"), ("Morceau suivant", "next"),
          ("Morceau pr\xe9c\xe9dent", "previous"), ("Garder ouvert, revenir au menu", "home"),
          ("Arr\xeater le lecteur", "power")]
WAITING = [("Revenir au programme", "play"), ("Arr\xeater le programme", "power")]


def panel(icon, label, name, rows, chosen=0):
    p = Panel(icon=ICON[icon], label=label.encode("latin-1"), name=name.encode("latin-1"), count=len(rows),
              chosen=chosen, danger=len(rows) - 1)
    for i, (text, pictogram) in enumerate(rows):
        p.choices[i] = text.encode("latin-1")
        p.icons[i] = ICON[pictogram]
    return p


def word(r, g, b):
    return (r << 8) | (g << 16) | (b << 24)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class PanelDrawingTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def canvas(self, width=1280, height=720, picture=None):
        lines = (height + 31) // 32 * 32
        config = Config(0x1e000000, width, height, width, width * lines * 4)
        buf = (ctypes.c_uint32 * (config.bytes // 4))()
        if picture:                                             # The player's screen, as it was.
            data = picture.convert("RGB").resize((width, height)).tobytes()
            for y in range(height):
                for x in range(width):
                    at = (y * width + x) * 3
                    buf[reference_index(x, y, config.pitch)] = word(data[at], data[at + 1], data[at + 2])
        else:
            for y in range(height):
                for x in range(width):
                    buf[reference_index(x, y, config.pitch)] = word(200, 180 + (x & 15), 90)
        canvas = ctypes.create_string_buffer(4096)
        self.assertEqual(self.lib.xo_canvas_begin(canvas, ctypes.byref(config), buf), 0)
        return config, buf, canvas

    def status(self):
        s = Status()
        s.clock, s.version, s.wifi, s.degrees, s.load, s.memory = b"21:30", b"V1.18.0", 1, 61, 12, 23
        return s

    def at(self, config, buf, x, y):
        w = buf[reference_index(x, y, config.pitch)]
        return (w >> 8) & 255, (w >> 16) & 255, (w >> 24) & 255

    def draw(self, p, **options):
        config, buf, canvas = self.canvas(**options)
        before = list(buf)
        self.lib.xo_shell_panel(canvas, ctypes.byref(self.status()), ctypes.byref(p))
        return config, buf, before

    def save(self, config, buf, name):
        from PIL import Image
        pixels = bytearray()
        for y in range(config.height):
            for x in range(config.width):
                pixels.extend(self.at(config, buf, x, y))
        Image.frombytes("RGB", (config.width, config.height), bytes(pixels)).save(OUT / name, optimize=True)

    def test_over_the_image_dimmed_a_card_in_the_middle(self):
        p = panel("music", "En lecture \xb7 3 / 12", "Gamme d'essai \xe9t\xe9", PLAYER)
        config, buf, before = self.draw(p)
        corner = self.at(config, buf, 5, 5)
        self.assertTrue(0 < corner[0] < 200 and corner[0] < 120, corner)       # The picture, dimmed, still there.
        self.assertTrue(all(c < 60 for c in self.at(config, buf, 640, 360)), self.at(config, buf, 640, 360))  # The card.
        changed = [y for y in range(config.height) if any(buf[reference_index(x, y, config.pitch)] != before[reference_index(x, y, config.pitch)]
                                                          for x in range(600, 680, 8))]
        self.assertEqual((changed[0], changed[-1]), (0, config.height - 1))     # The whole image dimmed,
        self.assertEqual(buf[config.bytes // 4 - 1], before[config.bytes // 4 - 1])   # nothing past it.

    def test_the_chosen_row_moves(self):
        rows = []
        for chosen in range(len(PLAYER)):
            config, buf, _ = self.draw(panel("music", "En lecture", "Gamme", PLAYER, chosen))
            # The accent's chosen colour (violet, 0x4c3fc2) at the row's left: which rows have it.
            rows.append([y for y in range(0, config.height, 2) if self.at(config, buf, 338, y)[2] > 150
                         and self.at(config, buf, 338, y)[0] < 110])
        self.assertTrue(all(rows))
        tops = [r[0] for r in rows]
        self.assertEqual(tops, sorted(tops))                                    # Lower and lower,
        gaps = {b - a for a, b in zip(tops, tops[1:])}
        self.assertTrue(all(40 <= g <= 52 for g in gaps), gaps)                 # one row (46 points) each time.

    def test_480_lines_and_a_long_name(self):
        p = panel("programs", "Programme ouvert \xb7 fil 2 \xb7 un autre attend", "UN-NOM-DE-PROGRAMME-BIEN-TROP-LONG-POUR-LA-CARTE-DU-PANNEAU.XOA",
                  PLAYER)
        config, buf, before = self.draw(p, width=640, height=480)       # 480 lines: no row past the image.
        top = next(y for y in range(480) if self.at(config, buf, 320, y)[0] < 40)
        bottom = max(y for y in range(480) if self.at(config, buf, 320, y)[0] < 40)
        self.assertTrue(0 < top < bottom < 479, (top, bottom))                  # The card fits.

    def test_the_previews(self):
        from PIL import Image
        picture = Image.open(ROOT / "docs/images/lecteur.png")
        config, buf, _ = self.canvas(picture=picture)
        self.lib.xo_shell_panel(self.canvas_of(config, buf), ctypes.byref(self.status()),
                                ctypes.byref(panel("music", "En lecture \xb7 3 / 12", "Gamme d'essai \xe9t\xe9", PLAYER)))
        self.save(config, buf, "apercu-panneau-guide.png")
        config, buf, _ = self.canvas(picture=Image.open(ROOT / "docs/images/interface-accueil.png"))
        self.lib.xo_shell_panel(self.canvas_of(config, buf), ctypes.byref(self.status()),
                                ctypes.byref(panel("programs", "En attente derri\xe8re le menu", "COMETE.XOA", WAITING)))
        self.save(config, buf, "apercu-panneau-attente.png")
        self.assertTrue((OUT / "apercu-panneau-guide.png").is_file())

    def canvas_of(self, config, buf):
        canvas = ctypes.create_string_buffer(4096)
        self.assertEqual(self.lib.xo_canvas_begin(canvas, ctypes.byref(config), buf), 0)
        return canvas


class FormTests(unittest.TestCase):
    def test_the_kernels_panel_is_the_interfaces(self):
        body = function(MAIN, "static u32 panel(struct xo_shell_panel *p, u32 helper) {")
        self.assertIn("if (drawable) xo_shell_panel(&canvas, &status, p);", body)
        redraw = body[body.index("if (redraw) {"):body.index("redraw = 0;")]
        self.assertLess(redraw.index("xo_spread_copy((volatile u32 *)XO_BACK_BASE, (const u32 *)XO_ASIDE_BASE, words);"),
                        redraw.index("xo_shell_panel("))                       # The image as it was, each time.
        self.assertIn("xo_gfx_touch_all();", redraw)
        self.assertIn("if ((chip_ui.on && !chip_ui.lost && !ui.app) || film.on) {", body)   # The chip's menu followed first; V1.25.0: a film's picture too.
        self.assertNotIn("xo_launcher", MAIN)
        status = function(MAIN, "static void panel_status(struct xo_shell_status *s) {")
        self.assertIn("#ifndef XO_CRASH_TEST\n    ui_status(s, 1);\n#endif", status)

    def test_what_each_panel_offers(self):
        front = function(MAIN, "static u32 program_panel(u32 program, u32 helper) {")
        for text in ('"Reprendre le lecteur" : "Reprendre le programme", XO_ICON_PLAY, PANEL_RESUME',
                     '"Pause ou reprise", XO_ICON_PAUSE, PANEL_PAUSE', 'media_next(), XO_ICON_NEXT, PANEL_NEXT',
                     'XO_ICON_PREVIOUS, PANEL_PREVIOUS', "XO_ICON_PROGRAMS, PANEL_SWITCH", "XO_ICON_HOME, PANEL_KEEP",
                     "p.danger = p.count;", "XO_ICON_POWER, PANEL_STOP", "panel_about(&p, program, 0);"):
            self.assertIn(text, front)
        kept = function(MAIN, "static void kept_panel(void) {")
        for text in ('"Revenir au lecteur" : "Revenir au programme", XO_ICON_PLAY', "XO_ICON_PAUSE, 2u", "XO_ICON_NEXT, 3u",
                     "XO_ICON_PREVIOUS, 4u", "XO_ICON_POWER, media ? 5u : 2u", "panel_about(&p, program, 1);"):
            self.assertIn(text, kept)
        about = function(MAIN, "static void panel_about(struct xo_shell_panel *p, u32 program, u32 behind) {")
        for text in ('"En lecture"', "if (document.places) {", '"En attente derri\\xe8re le menu"', '"Programme ouvert \\xb7 fil "'):
            self.assertIn(text, about)
        doc_next = function(MAIN, "static u32 api_doc_next(int step, char *name, u32 capacity, u32 *where) {")
        self.assertIn("document.place = target + 1u;", doc_next)

    def test_the_panels_pictograms_at_the_tiny_size_only(self):
        assets = (ROOT / "kernel/ui_assets.c").read_text(encoding="utf-8")
        small = assets[assets.index("const u8 slots_small["):]
        small = [int(v, 16) for v in small[small.index("{") + 1:small.index("}")].replace(",", " ").split()]
        tiny = assets[assets.index("const u8 slots_tiny["):]
        tiny = [int(v, 16) for v in tiny[tiny.index("{") + 1:tiny.index("}")].replace(",", " ").split()]
        for name in ("pause", "next", "previous", "mouse"):                   # V1.34.0: the mouse of the top bar.
            self.assertEqual(small[ICON[name]], 255, name)
            self.assertNotEqual(tiny[ICON[name]], 255, name)
        at = ICONS.index("pause")                                              # Added after the others, which keep their numbers;
        self.assertEqual(ICONS[at:], ["pause", "next", "previous", "mouse",    # V1.78.0: the sky's, for the weather, after them.
                                      "sun", "partly", "cloud", "rain", "snow", "storm", "fog"])

    def test_the_launcher_of_m34_is_gone(self):
        for rel in ("kernel/launcher.c", "kernel/skin.c", "include/launcher.h", "include/skin.h", "tests/test_launcher.py",
                    "tests/test_skin.py"):
            self.assertFalse((ROOT / rel).exists(), rel)
        build = (ROOT / "scripts/build.py").read_text(encoding="utf-8")
        for name in ("launcher.c", "skin.c", "launcher.h", "skin.h"):
            self.assertNotIn(name, build)
        self.assertIn("#define XO_SHELL_PANEL_CHOICES 6u", (ROOT / "include/shell.h").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()

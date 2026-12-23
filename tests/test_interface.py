"""The interface of M124 and V1.0.0 (M125) (kernel/paint.c, kernel/shell.c,
kernel/ui_assets.c, kernel/french.c, kernel/view.c, scripts/make_ui_assets.py,
docs/INTERFACE.md).

On Windows x64, the kernel's own drawing: blending, rectangles, rounded
corners, outlines, discs and letters compared point by point with a model
written here from the rules of paint.c; the clip; the background drawn the
same in bands as at once, a band touching its own rows only, the same time
giving the same image, its waves where the model puts them even after 30
days; the faces: the fade from the dark, a section sliding in then still,
nothing moving when movements are off. The generated letters and
pictograms are the script's. M125: an image kept as drawing orders, then
drawn in six bands, is the image drawn at once, and a band touches its own
rows only; orders that do not fit are counted, never drawn; the text
screen's words written back in French (the table in order, each form its
word); a page's description holds while its page is shown; a short question
is drawn as a question, the Workshop's measures in columns, a list as a
list. Each rule taken out (FAULTS) is noticed. By form: how main.c draws an
image and keeps the settings.

Nothing here was observed on a console.
"""
import ctypes
import math
import os
import re
import sys
import unittest
from pathlib import Path

from native_video import BACKGROUND, Config, MenuInfo, PadState, load_renderer, load_variant, reference_index

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import make_ui_assets  # noqa: E402

W, H = 256, 128
GARBAGE = 0x13572468
KEPT = []           # What a library's text screen still points at: never freed.


class Status(ctypes.Structure):
    _fields_ = [("clock", ctypes.c_char * 8), ("version", ctypes.c_char * 12), ("date", ctypes.c_char * 24),
                ("wifi", ctypes.c_uint32), ("degrees", ctypes.c_uint32), ("load", ctypes.c_uint32),
                ("memory", ctypes.c_uint32), ("rest", ctypes.c_uint32), ("notice", ctypes.c_char * 80),
                ("pointer", ctypes.c_uint32), ("pointer_x", ctypes.c_uint32), ("pointer_y", ctypes.c_uint32),   # V1.14.0.
                ("keyboard", ctypes.c_uint32), ("mouse", ctypes.c_uint32), ("pads", ctypes.c_uint32),           # V1.34.0.
                ("bare", ctypes.c_uint32), ("sky", ctypes.c_uint32), ("fahrenheit", ctypes.c_uint32),           # V1.78.0.
                ("outside", ctypes.c_int)]


class ViewRow(ctypes.Structure):
    _fields_ = [("icon", ctypes.c_uint32), ("flags", ctypes.c_uint32), ("label", ctypes.c_char * 64),
                ("detail", ctypes.c_char * 32)]


class ViewLine(ctypes.Structure):
    _fields_ = [("tone", ctypes.c_uint32), ("text", ctypes.c_char * 112)]


class ViewGauge(ctypes.Structure):
    _fields_ = [("value", ctypes.c_uint32), ("most", ctypes.c_uint32), ("alert", ctypes.c_uint32),
                ("label", ctypes.c_char * 40), ("text", ctypes.c_char * 32)]


class ViewKey(ctypes.Structure):
    _fields_ = [("button", ctypes.c_uint32), ("label", ctypes.c_char * 32)]


class View(ctypes.Structure):           # include/view.h
    _fields_ = [("kind", ctypes.c_uint32), ("generation", ctypes.c_uint32), ("icon", ctypes.c_uint32),
                ("title", ctypes.c_char * 72), ("place", ctypes.c_char * 112), ("rows", ctypes.c_uint32),
                ("first", ctypes.c_uint32), ("total", ctypes.c_uint32), ("more", ctypes.c_uint32),
                ("row", ViewRow * 16), ("lines", ctypes.c_uint32), ("line", ViewLine * 24),
                ("gauges", ctypes.c_uint32), ("gauge", ViewGauge * 6), ("keys", ctypes.c_uint32),
                ("key", ViewKey * 6), ("empty", ctypes.c_char * 64)]


LIST_BYTES = 128 * 1024


# ---- the model, from paint.c's rules
def word(rgb):
    return ((rgb & 0xff) << 24) | ((rgb & 0xff00) << 8) | ((rgb & 0xff0000) >> 8)


def blend(w, rgb, alpha):
    if alpha >= 255:
        return word(rgb)
    if not alpha:
        return w
    a = alpha + (alpha >> 7)
    b, src = 256 - a, word(rgb)
    rb = ((((w >> 8) & 0x00ff00ff) * b + ((src >> 8) & 0x00ff00ff) * a) >> 8) & 0x00ff00ff
    g = ((((w >> 8) & 0x0000ff00) * b + ((src >> 8) & 0x0000ff00) * a) >> 8) & 0x0000ff00
    return ((rb | g) << 8) & 0xffffffff


def disc_cover(px, py, cx16, cy16, r16):
    dx, dy = px * 16 + 8 - cx16, py * 16 + 8 - cy16
    edge = r16 + 8 - math.isqrt(dx * dx + dy * dy)
    return 0 if edge <= 0 else 256 if edge >= 16 else edge * 16


def round_cover(px, py, x, y, w, h, r):
    if w <= 0 or h <= 0 or px < x or py < y or px >= x + w or py >= y + h:
        return 0
    if r <= 0:
        return 256
    if px < x + r:
        cx = x + r
    elif px >= x + w - r:
        cx = x + w - r
    else:
        return 256
    if py < y + r:
        cy = y + r
    elif py >= y + h - r:
        cy = y + h - r
    else:
        return 256
    return disc_cover(px, py, cx * 16, cy * 16, r * 16)


class Model:
    def __init__(self):
        self.p = [[GARBAGE] * W for _ in range(H)]
        self.clip = (0, 0, W, H)

    def put(self, x, y, rgb, alpha):
        x0, y0, x1, y1 = self.clip
        if x0 <= x < x1 and y0 <= y < y1 and alpha:
            self.p[y][x] = blend(self.p[y][x], rgb, alpha)

    def fill(self, x, y, w, h, rgb, alpha):
        for py in range(y, y + h):
            for px in range(x, x + w):
                self.put(px, py, rgb, alpha)

    def round(self, x, y, w, h, r, rgb, alpha):
        r = min(r, w // 2, h // 2)
        for py in range(y, y + h):
            for px in range(x, x + w):
                k = round_cover(px, py, x, y, w, h, r)
                if k:
                    self.put(px, py, rgb, alpha if k == 256 else (alpha * k) >> 8)

    def frame(self, x, y, w, h, r, t, rgb, alpha):
        r = min(r, w // 2, h // 2)
        inner = r - t if r > t else 0
        for py in range(y, y + h):
            for px in range(x, x + w):
                k = round_cover(px, py, x, y, w, h, r) - round_cover(px, py, x + t, y + t, w - 2 * t, h - 2 * t, inner)
                if k > 0:
                    self.put(px, py, rgb, (alpha * k) >> 8)

    def disc(self, cx16, cy16, r16, rgb, alpha):
        for py in range((cy16 - r16) // 16 - 1, (cy16 + r16) // 16 + 2):
            for px in range((cx16 - r16) // 16 - 1, (cx16 + r16) // 16 + 2):
                k = disc_cover(px, py, cx16, cy16, r16)
                if k:
                    self.put(px, py, rgb, (alpha * k) >> 8)

    def mask(self, x, y, levels, rgb, alpha):
        for row, line in enumerate(levels):
            for col, level in enumerate(line):
                if level:
                    self.put(x + col, y + row, rgb, (alpha * int(level) * 17) // 255)


class Canvas:
    def __init__(self, lib, width=W, height=H):
        self.lib = lib
        lines = (height + 31) // 32 * 32
        self.c = Config(0x1e000000, width, height, width, width * lines * 4)
        self.buf = (ctypes.c_uint32 * (self.c.bytes // 4))(*([GARBAGE] * (self.c.bytes // 4)))
        self.canvas = ctypes.create_string_buffer(4096)
        assert lib.xo_canvas_begin(self.canvas, ctypes.byref(self.c), self.buf) == 0

    def rows(self):
        return [[self.buf[reference_index(x, y, self.c.pitch)] for x in range(self.c.width)] for y in range(self.c.height)]


def drawing(lib):
    """Problem with the primitives, or None."""
    k, m = Canvas(lib), Model()
    if any(lib.xo_paint_blend(w, rgb, a) != blend(w, rgb, a)
           for w, rgb, a in ((0x12345600, 0xabcdef, 0), (0x12345600, 0xabcdef, 1), (0x12345600, 0xabcdef, 128),
                             (0xffffff00, 0x000000, 254), (0x00000000, 0xffffff, 255), (0x80402000, 0x102040, 77))):
        return "blending"
    for args in ((5, 3, 40, 20, 0x102030, 255), (30, 10, 50, 30, 0xff8000, 120), (-6, -4, 20, 12, 0x00ff00, 200),
                 (240, 120, 40, 40, 0x0000ff, 90)):
        lib.xo_paint_fill(k.canvas, *args)
        m.fill(*args)
    for args in ((60, 40, 70, 50, 14, 0x8f7bff, 200), (150, 8, 30, 30, 40, 0x36b8ff, 255), (200, 70, 50, 40, 6, 0xffffff, 60)):
        lib.xo_paint_round(k.canvas, *args)
        m.round(*args)
    for args in ((12, 60, 60, 50, 12, 3, 0xffc857, 255), (100, 90, 70, 30, 20, 2, 0x7fe08a, 180)):
        lib.xo_paint_frame(k.canvas, *args)
        m.frame(*args)
    for args in ((180 * 16 + 5, 100 * 16 + 9, 37, 0xb9b0ff, 150), (3 * 16, 120 * 16, 90, 0xff6b6b, 255)):
        lib.xo_paint_disc(k.canvas, *args)
        m.disc(*args)
    if k.rows() != m.p:
        return "the shapes"
    _, _, _, advances, glyphs = make_ui_assets.glyphs(18)
    font = ctypes.cast(lib.xo_font_small, ctypes.c_void_p)          # The data's address, exported.
    text = "Accès É9 Wi"
    lib.xo_paint_text(k.canvas, font, 180, 50, text.encode("latin-1"), 0xe8ecf8, 220)
    pen = 0
    for ch in text.encode("latin-1"):
        index = make_ui_assets.CODES.index(ch)
        if ch != 32:
            m.mask(180 + pen - 1, 50, glyphs[index], 0xe8ecf8, 220)
        pen += advances[index]
    if k.rows() != m.p:
        return "the letters"
    # The clip: nothing outside it.
    lib.xo_canvas_clip(k.canvas, 20, 20, 30, 30)
    lib.xo_paint_fill(k.canvas, 0, 0, W, H, 0x000000, 255)
    lib.xo_canvas_unclip(k.canvas)
    m.clip = (20, 20, 50, 50)
    m.fill(0, 0, W, H, 0x000000, 255)
    if k.rows() != m.p:
        return "the clip"
    return None


def backdrop(lib):
    """Problem with the background, or None."""
    size = 64 * 1024
    for style in range(5):
        whole, bands = Canvas(lib, 320, 96), Canvas(lib, 320, 96)
        b = ctypes.create_string_buffer(size)
        lib.xo_backdrop_prepare(b, 320, 96, 123456, style)
        lib.xo_backdrop_rows(whole.canvas, b, 0, 96)
        for y0, y1 in ((0, 32), (32, 64), (64, 96)):
            lib.xo_backdrop_rows(bands.canvas, b, y0, y1)
        if whole.rows() != bands.rows():
            return "bands differ from the whole (style %d)" % style
        alone = Canvas(lib, 320, 96)
        lib.xo_backdrop_rows(alone.canvas, b, 32, 64)
        rows = alone.rows()
        if any(w != GARBAGE for y in list(range(0, 32)) + list(range(64, 96)) for w in rows[y]):
            return "a band wrote outside its rows"
        again = ctypes.create_string_buffer(size)
        lib.xo_backdrop_prepare(again, 320, 96, 123456, style)
        if again.raw != b.raw:
            return "the same time, another background"
        lit = Canvas(lib, 320, 96)
        lib.xo_backdrop_rows(lit.canvas, b, 0, 96)
        before = lit.rows()
        lib.xo_backdrop_lights(lit.canvas, b)
        changed = lit.rows() != before
        if changed != (style in (0, 2)):
            return "lights where they should not be, or none (style %d)" % style
        if style == 4 and len({w for w in rows[40]}) != 1:
            return "the still background is not a plain gradient"
    # The waves where the model puts them, at a time past 30 days.
    sine = [int(round(16384 * math.sin(2 * math.pi * i / 1024))) for i in range(1024)]
    for t in (5000, 30 * 86400 * 1000 + 777):
        b = ctypes.create_string_buffer(size)
        lib.xo_backdrop_prepare(b, 640, 360, t, 0)
        line = [int.from_bytes(b.raw[16 + 4 * x:20 + 4 * x], "little", signed=True) for x in range(640)]
        def turns(speed):
            return (t // 1000) * speed + (t % 1000) * speed // 1000

        def cdiv(a, b):                                    # C's division: towards zero.
            q = abs(a) // abs(b)
            return q if (a >= 0) == (b > 0) else -q

        def lift(s, amplitude):
            return cdiv(cdiv(s * amplitude, 8) * 360, 46080)
        for x in (0, 101, 639):
            mock = x * 640 // 640
            p1 = (mock * 1024 // 565 + turns(147)) % 1024
            p2 = (mock * 1024 // 258 + 4096 - turns(98) % 1024) % 1024
            want = 198 * 16 + lift(sine[p1], 26) + lift(sine[p2], 6)
            if line[x] != want:
                return "a wave's crest at %d ms, column %d: %d, the model says %d" % (t, x, line[x], want)
    return None


class Face:
    def __init__(self, lib):
        self.lib = lib
        self.k = Canvas(lib, 1280, 720)
        self.b = ctypes.create_string_buffer(64 * 1024)
        self.status = Status(b"21:30", b"V1.0.0", "sam. 5 déc.".encode("latin-1"), 1, 54, 12, 23, 0, b"")
        # The menu writes its text screen: give it one of its own, or it would
        # write wherever an earlier test's screen was (freed since).
        self.text_config = Config(0x1e000000, 1280, 720, 1280, 1280 * 736 * 4)
        self.text = (ctypes.c_uint32 * (self.text_config.bytes // 4))()
        assert lib.xo_console_init(ctypes.byref(self.text_config), self.text, self.text_config.bytes, BACKGROUND) == 0
        KEPT.append(self)
        lib.xo_menu_start(ctypes.byref(MenuInfo(0, 0x1000, 0, self.k.c)))
        lib.xo_menu_set_settings(4, 1)                      # Still: only the face moves.
        lib.xo_shell_reset()

    def press(self, bit):
        state = PadState(1, bit, 0, 0, 0, 0, 0, 0)
        self.lib.xo_menu_input(ctypes.byref(state))
        state.buttons = 0
        self.lib.xo_menu_input(ctypes.byref(state))

    def frame(self, now, motion=1):
        self.lib.xo_backdrop_prepare(self.b, 1280, 720, now, 4)
        self.lib.xo_backdrop_rows(self.k.canvas, self.b, 0, 720)
        self.lib.xo_shell_face(self.k.canvas, now, 0, ctypes.byref(self.status), motion)
        return bytes(self.k.buf)


def faces(lib):
    f = Face(lib)
    first, later = f.frame(10000), f.frame(11000)
    if sum(first[1::64]) >= sum(later[1::64]):
        return "no fade from the dark"
    if f.frame(12000) != later:
        return "a still face moves"
    f.press(0x0200)                                         # RB
    moving, settled = f.frame(12001), f.frame(13000)
    if moving == settled or f.frame(14000) != settled:
        return "the section does not slide in, or never stops"
    f.press(0x0200)
    still = f.frame(14001, motion=0) == f.frame(15000, motion=0)
    lib.xo_menu_set_settings(0, 1)                          # The start's values back, for the tests after.
    if not still:
        return "something moves while movements are off"
    return None


def banded(lib):
    """Problem with drawing kept as orders and drawn in bands, or None."""
    f = Face(lib)
    f.frame(10000)
    lib.xo_shell_note("Cl\xe9 USB branch\xe9e".encode("latin-1"), 6, 10000)
    f.press(0x0200)
    for page in (0, 1):
        if page:
            # A page with a description: a list, a gauge, buttons; and one without (the Workshop's measures).
            lib.xo_console_home()
            lib.xo_console_puts(b"FICHIERS DE LA CLE USB\n\nDOSSIER : RACINE\n")
            lib.xo_view_begin(1, 5, "Cl\xe9 USB".encode("latin-1"))
            lib.xo_view_row(5, b"IMAGES", b"Dossier", 1)
            lib.xo_view_row(3, b"MIRE.PNG", b"5 Ko", 0)
            lib.xo_view_key(0, b"Ouvrir")
            lib.xo_view_key(1, b"Retour")
        now = 10120
        whole, bands = Canvas(lib, 1280, 720), Canvas(lib, 1280, 720)
        b = ctypes.create_string_buffer(64 * 1024)
        lib.xo_backdrop_prepare(b, 1280, 720, now, 0)
        lib.xo_backdrop_rows(whole.canvas, b, 0, 720)
        lib.xo_backdrop_lights(whole.canvas, b)
        lib.xo_shell_face(whole.canvas, now, page, ctypes.byref(f.status), 1)
        lib.xo_canvas_clip(whole.canvas, 100, 0, 200, 720)          # A clip's order too.
        lib.xo_paint_fill(whole.canvas, 0, 0, 1280, 720, 0x123456, 100)
        lib.xo_canvas_unclip(whole.canvas)
        kept = ctypes.create_string_buffer(LIST_BYTES)
        lib.xo_paint_list_start(bands.canvas, kept)
        lib.xo_backdrop_lights(bands.canvas, b)
        lib.xo_shell_face(bands.canvas, now, page, ctypes.byref(f.status), 1)
        lib.xo_canvas_clip(bands.canvas, 100, 0, 200, 720)
        lib.xo_paint_fill(bands.canvas, 0, 0, 1280, 720, 0x123456, 100)
        lib.xo_canvas_unclip(bands.canvas)
        lib.xo_paint_list_stop(bands.canvas)
        if int.from_bytes(kept.raw[8:12], "little"):
            return "orders lost on an ordinary image"
        if bytes(bands.buf) == bytes(whole.buf):
            return "keeping the orders drew already"
        band = ctypes.create_string_buffer(4096)
        for y0 in range(0, 720, 128):
            y1 = min(y0 + 128, 720)
            lib.xo_canvas_band(band, bands.canvas, y0, y1)
            lib.xo_backdrop_rows(band, b, y0, y1)
            lib.xo_paint_replay(band, kept)
        if bytes(bands.buf) != bytes(whole.buf):
            return "the bands' image is not the image drawn at once (%s)" % ("a page" if page else "the sections")
        # One band alone touches its own rows only.
        alone = Canvas(lib, 1280, 720)
        lib.xo_canvas_band(band, alone.canvas, 256, 384)
        lib.xo_paint_replay(band, kept)
        rows = alone.rows()
        if any(w != GARBAGE for y in list(range(0, 256)) + list(range(384, 720)) for w in rows[y][::7]):
            return "a band drew outside its rows"
    # A full list: the orders that do not fit are counted, none drawn half.
    small = Canvas(lib, 64, 64)
    kept = ctypes.create_string_buffer(LIST_BYTES)
    lib.xo_paint_list_start(small.canvas, kept)
    for i in range(1100):
        lib.xo_paint_fill(small.canvas, i % 60, 0, 1, 1, 0xffffff, 255)
    lib.xo_paint_list_stop(small.canvas)
    if int.from_bytes(kept.raw[0:4], "little") != 1024 or int.from_bytes(kept.raw[8:12], "little") != 76:
        return "a full list: %d kept, %d lost" % (int.from_bytes(kept.raw[0:4], "little"), int.from_bytes(kept.raw[8:12], "little"))
    lib.xo_view_drop()
    lib.xo_menu_set_settings(0, 1)
    return None


FRENCH = [
    ("ETEINDRE LA CONSOLE", "Éteindre la console"),
    ("LA CONSOLE VA S'ETEINDRE.", "La console va s'éteindre."),
    ("ELEMENTS 1 A 14, LA SUITE EN DESCENDANT", "Éléments 1 à 14, la suite en descendant"),
    ("MANETTE : A", "Manette : A"),
    ("IL A ETE ARRETE. B : RETOUR", "Il a été arrêté. B : retour"),
    ("FICHIERS DE LA CLE USB", "Fichiers de la clé USB"),
    ("COMETE.XOA ET BONJOUR.TXT", "COMETE.XOA et BONJOUR.TXT"),
    ("CLE SanDisk Ultra", "Clé SanDisk Ultra"),
    ("XENONOS V1.0.0, UN SYSTEME LIBRE (GPL-2.0)", "XenonOS V1.0.0, un système libre (GPL-2.0)"),
    ("LE WIFI EST CONNECTE A XELL", "Le Wi-Fi est connecté à XeLL"),
    ("RIEN N'EST GARDE NI TRANSMIS", "Rien n'est gardé ni transmis"),
    ("TEMPERATURES : 48 44 40 23 C", "Températures : 48 44 40 23 °C"),
    ("EN-TETE DE PROGRAMME", "En-tête de programme"),
    ("IL N'Y A PAS DE CLE. TACHES : 3", "Il n'y a pas de clé. Tâches : 3"),
    ("DOSSIER XENONOS/IMAGES", "Dossier XENONOS/IMAGES"),
]


def french(lib):
    """Problem with the words written back in French, or None."""
    out = ctypes.create_string_buffer(160)
    for upper, written in FRENCH:
        lib.xo_french_line(upper.encode("latin-1"), out, 160, 1)
        if out.value.decode("latin-1") != written:
            return "%r gives %r, not %r" % (upper, out.value.decode("latin-1"), written)
    # A line that goes on a sentence does not start with a capital; one that ends it says so.
    if lib.xo_french_line(b"LANCER SON MICROLOGICIEL", out, 160, 0) or out.value != b"lancer son micrologiciel":
        return "a line going on a sentence"
    if not lib.xo_french_line(b"IL NE TOURNE PAS.", out, 160, 0):
        return "a sentence's end not said"
    # Cut to its room, ended.
    lib.xo_french_line(b"TEMPERATURES TEMPERATURES", out, 10, 1)
    if len(out.value) != 9:
        return "a line not cut to its room"
    return None


def views(lib):
    """Problem with the pages' descriptions, or None."""
    lib.xo_console_home()
    lib.xo_console_puts(b"ATELIER\n")
    lib.xo_view_begin(1, 16, b"Atelier")
    lib.xo_view_keys_text(b"CROIX : CHOISIR   A : OUVRIR  X : MESURER LA LECTURE  ZZZ : RIEN     B : RETOUR")
    address = lib.xo_view_now()
    if not address:
        return "a description just made is not there"
    v = View.from_address(address)
    keys = [(v.key[i].button, v.key[i].label.decode("latin-1")) for i in range(v.keys)]
    if keys != [(8, "Choisir"), (0, "Ouvrir"), (2, "Mesurer la lecture"), (1, "Retour")]:
        return "the buttons of a line: %r" % keys
    lib.xo_console_home()                                   # Another page: the description no longer holds.
    if lib.xo_view_now():
        return "a description held over another page"
    lib.xo_view_begin(1, 16, b"Atelier")
    lib.xo_view_row(5, b"VACANCES", b"Dossier", 1)
    lib.xo_view_drop()
    if lib.xo_view_now() or any(View.from_address(address).row[0].label):
        return "a description dropped is still there"
    return None


def layouts(lib):
    """Problem with how a page without a description is read, or None."""
    f = Face(lib)
    pages = [
        (b"ETEINDRE LA CONSOLE\n\nLA CONSOLE VA S'ETEINDRE.\n\nA : ETEINDRE     B : ANNULER\n", 1),
        (b"ATELIER\n\n> INFORMATIONS ET ESSAIS\n  ESSAI DES COEURS\n\nCROIX : CHOISIR   A : OUVRIR   B : RETOUR\n", 2),
        (b"MATERIEL\n\nPROCESSEUR  MSR 1000  PIR 0\nPONT       60\n\nX : MATERIEL   B : ATELIER\n", 0),
        (b"ESSAI DE LA MANETTE\n\nMANETTE : A\nMANETTE : RELACHEE\n\nBACK ET START ENSEMBLE : RETOUR AU MENU\n", 0),
    ]
    for text, layout in pages:
        lib.xo_console_home()
        lib.xo_console_puts(text)
        lib.xo_console_clear_below()
        got = lib.xo_shell_page_layout()
        if got != layout:
            return "%r read as %d, not %d" % (text.split(b"\n")[0], got, layout)
    return None


def table(path):
    """The table of kernel/french.c, as (word, form)."""
    import re as _re
    text = path.read_text(encoding="utf-8")
    body = text[text.index("static const struct form forms[] = {"):text.index("#define FORMS")]
    out = []
    for word, form in _re.findall(r'\{"([A-Z]+)", "((?:[^"\\]|\\[0-7]{3})*)"\}', body):
        out.append((word, _re.sub(r"\\([0-7]{3})", lambda m: chr(int(m.group(1), 8)), form)))
    return out


FAULTS = [
    ("blending's weights", "u32 a = alpha + (alpha >> 7), b = 256u - a;", "u32 a = alpha, b = 256u - a;", drawing),
    ("a corner's edge", "    int edge = r16 + 8 - (int)d;", "    int edge = r16 - (int)d;", drawing),
    ("the clip's left edge forgotten", "    c->clip_x0 = x < 0 ? 0 : x;", "    c->clip_x0 = 0;", drawing),
    ("a letter's level", "weight[level] = (alpha * level * 17u) / 255u;", "weight[level] = (alpha * level * 16u) / 255u;",
     drawing),
    ("an outline's inside", "    int inner = radius > thickness ? radius - thickness : 0;", "    int inner = radius;", drawing),
    ("a band past its end", "    for (u32 y = y0; y < y1; ++y) {", "    for (u32 y = y0; y <= y1 && y < c->height; ++y) {", backdrop),
    ("lights on the still background", "    if (b->style != XO_BACKDROP_BOTH && b->style != XO_BACKDROP_LIGHTS) return;",
     "    if (b->style == XO_BACKDROP_WAVES) return;", backdrop),
    ("time overflowing", "    return (time_ms / 1000u) * speed + (time_ms % 1000u) * speed / 1000u;",
     "    return time_ms * speed / 1000u;", backdrop),
]
BAND_FAULTS = [
    ("a band's clip from the top", "    band->clip_y0 = (int)y0;", "    band->clip_y0 = 0;"),
    ("an order's clip outside the band", "            c->clip_y0 = y0 > by0 ? y0 : by0;", "            c->clip_y0 = y0;"),
    ("orders past the end kept", "    if (l->orders >= XO_PAINT_ORDERS) {", "    if (l->orders >= XO_PAINT_ORDERS + 64u) {"),
]
FRENCH_FAULTS = [
    ("kernel/french.c", "a button's A as a word", "            if (word[0] == 'A' && !after_colon) {", "            if (word[0] == 'A') {", french),
    ("kernel/french.c", "names put in small letters", "        if (name) {\n            while (i < scan", "        if (0) {\n            while (i < scan",
     french),
    ("kernel/view.c", "a description over another page",
     "    return view.kind != XO_VIEW_NONE && view.generation == xo_console_generation() ? &view : 0;",
     "    return view.kind != XO_VIEW_NONE ? &view : 0;", views),
    ("kernel/shell.c", "a measure taken for a question", "                : (!tabular && body && body <= 10u && ((has_a && has_b) || cancel)) ? LAYOUT_DIALOG : LAYOUT_COLUMNS;",
     "                : (body && body <= 10u && ((has_a && has_b) || cancel || page.keys)) ? LAYOUT_DIALOG : LAYOUT_COLUMNS;", layouts),
]
SHELL_FAULTS = [
    ("the cards never stand still", "    int shift = scaled(c, 120) * (int)(256u - e) / 256 * (shell.slide_dir ? 1 : -1);",
     "    int shift = scaled(c, 120) * (int)(256u - e) / 256 * (shell.slide_dir ? 1 : -1) + (int)(now - shell.slide_ms) / 400;"),
    ("movements off ignored", "    if (!motion || now - since >= length) return 256u;", "    if (now - since >= length) return 256u;"),
]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class DrawingTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def test_the_shapes_and_letters_point_by_point(self):
        self.assertIsNone(drawing(self.lib))

    def test_the_background(self):
        self.assertIsNone(backdrop(self.lib))

    def test_the_faces_move_then_stand_still(self):
        self.assertIsNone(faces(self.lib))

    def test_drawing_in_bands_is_drawing_at_once(self):
        self.assertIsNone(banded(self.lib))

    def test_the_words_in_french(self):
        self.assertIsNone(french(self.lib))

    def test_the_pages_descriptions(self):
        self.assertIsNone(views(self.lib))

    def test_a_page_read_as_a_question_a_list_or_columns(self):
        self.assertIsNone(layouts(self.lib))

    def test_each_rule_taken_out_is_noticed(self):
        for name, old, new, check in FAULTS:
            with self.subTest(fault=name):
                self.assertIsNotNone(check(load_variant("kernel/paint.c", old, new)), name)
        for name, old, new in SHELL_FAULTS:
            with self.subTest(fault=name):
                self.assertIsNotNone(faces(load_variant("kernel/shell.c", old, new)), name)
        for name, old, new in BAND_FAULTS:
            with self.subTest(fault=name):
                self.assertIsNotNone(banded(load_variant("kernel/paint.c", old, new)), name)
        for path, name, old, new, check in FRENCH_FAULTS:
            with self.subTest(fault=name):
                self.assertIsNotNone(check(load_variant(path, old, new)), name)


class FrenchTableTests(unittest.TestCase):
    """kernel/french.c's table: in order for the binary search; each form is
    its word with accents, or an acronym, or a name's capitals."""
    OWN = {"WIFI": "Wi-Fi", "US": "\xb5s"}

    def test_in_order_and_each_form_its_word(self):
        import unicodedata
        rows = table(ROOT / "kernel/french.c")
        words = [w for w, _ in rows]
        self.assertGreater(len(rows), 400)
        self.assertEqual(words, sorted(set(words)))
        for word, form in rows:
            if word in self.OWN:
                self.assertEqual(form, self.OWN[word])
                continue
            plain = "".join(ch for ch in unicodedata.normalize("NFD", form) if unicodedata.category(ch) != "Mn").upper()
            self.assertEqual(plain, word, (word, form))


class AssetTests(unittest.TestCase):
    def test_every_cards_pictogram_at_the_big_size(self):
        menu = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
        table = menu[menu.index("static const struct section sections[XO_MENU_SECTIONS] = {"):menu.index("/* V1.28.0: R\u00e9glages' sub-menus")]
        used = {name.lower() for name in re.findall(r"XO_ICON_(\w+)", table)} | {"play"}      # And the programs'.
        self.assertTrue(used <= set(make_ui_assets.CARD_ICONS), used - set(make_ui_assets.CARD_ICONS))

    def test_the_scripts_letters_and_pictograms(self):
        self.assertEqual((ROOT / "kernel/ui_assets.c").read_text(encoding="utf-8"), make_ui_assets.c_source())
        self.assertEqual((ROOT / "include/ui_assets.h").read_text(encoding="utf-8"), make_ui_assets.header())


class FormTests(unittest.TestCase):
    def setUp(self):
        self.main = (ROOT / "kernel/main.c").read_text(encoding="utf-8")

    def body(self, name):
        text = self.main[self.main.index(name):]
        return text[:text.index("\n}\n")]

    def test_a_helper_draws_its_rows_only(self):
        job = self.body("static u32 ui_band_job(void *argument) {")
        self.assertEqual(re.findall(r"\bxo_\w+\(", job),                # V1.8.0: a layer emptied, the lights.
                         ["xo_canvas_clear_rows(", "xo_backdrop_rows(", "xo_backdrop_lights(", "xo_paint_replay_timed("])   # V1.70.2: timed.
        draw = self.body("static u32 bands_run(struct ui_band *set, u32 count) {")       # V1.8.0: shared.
        self.assertIn("launched[k] = xo_smp_run(ui_band_job, &set[k]);", draw)
        self.assertIn("if (launched[k] && !xo_smp_wait(launched[k], &result, 200u)) {", draw)
        self.assertIn("face.helpers_off = 1;", draw)
        self.assertIn("xo_canvas_band(&set[k].canvas, whole, y0, y1);", self.body("static u32 bands_of("))
        self.assertIn("bands_of(ui_bands, &ui_canvas, video.height, ui_backdrop, ui_list, 0, 0)",   # V1.10.0: borrowed.
                      self.body("static u32 ui_bands_draw(void) {"))
        self.assertIn("#define UI_BANDS 6u", self.main)
        # The orders are kept by thread 0 before any band is drawn; what is typed leaves them at once.
        frame = self.body("static void ui_draw(u32 now) {")
        self.assertLess(frame.index("xo_paint_list_stop(&ui_canvas);"), frame.index("ok = ui_bands_draw();"))
        self.assertLess(frame.index("xo_paint_list_stop(&chip_layer_canvas);"), frame.index("ok = chip_ui_bands(layer_due);"))
        self.assertIn("if (xo_menu_private()) xo_paint_list_wipe(ui_list);", frame)

    def test_a_press_that_wakes_does_nothing_else(self):
        step = self.body("static void step(void) {")
        self.assertIn("if (woken) {\n                ui.resting = 0;\n                xo_menu_hold(state);", step)
        self.assertLess(step.index("xo_menu_hold(state);"), step.index("u32 action = xo_menu_input(state);"))

    def test_the_memory_in_use_and_the_pictures_borrowed(self):
        # V1.0.0: the memory in use is what the distributor has handed out; since M126 (V1.1.0) the pictures'
        # three areas are borrowed from it for one picture, on every way out given back.
        used = self.body("static u32 memory_used_mb(void) {")
        self.assertIn("u32 idle = (heap.total >= heap.taken ? heap.total - heap.taken : 0) >> 20;", used)
        view = self.body("static void view_picture(void) {")
        self.assertIn("decoded && picture_memory(1) ? XO_FILES_NO_MEMORY", view)
        self.assertEqual(view.count("picture_memory(0);"), 3)                 # Failed, no image, shown.
        self.assertEqual(view.count("return;"), 2)
        self.assertNotIn("XO_FILE_BASE", self.main)
        self.assertNotIn("XO_PIXELS_BASE", self.main)
        self.assertIn("xo_smp_run(decode_job, &shot)", self.main)
        boot = self.body("static void zones_boot(void) {")
        self.assertNotIn("XO_ZONE_WORK", boot)
        self.assertIn("xo_heap_take_above(bytes, XO_OWNER_OF(serving), XO_LEND_BASE)", self.main)

    def test_the_top_of_the_memory_only_read(self):
        # M126: the 64 MiB above the distributor are looked at, never written; the screen left out.
        watch = self.body("static void top_watch(void) {")
        self.assertIn("const volatile u32 *words = (const volatile u32 *)base;", watch)
        self.assertNotRegex(watch, r"words\[[^\]]*\]\s*=[^=]")
        self.assertIn("if (!top_on_screen(base)) {", watch)
        self.assertIn("#define TOP_CHUNKS ((XO_MEMORY_BYTES - XO_HEAP_END) >> 20)", self.main)
        self.assertIn("u32 used = memory_used_mb();", self.body("static void ui_status(struct xo_shell_status *s, u32 page) {"))
        self.assertIn("u32 used = memory_used_mb();", self.body("static void system_page(void) {"))

    def test_the_settings_version_2_and_1(self):
        save = self.body("static void settings_write(u32 quiet) {")
        self.assertIn("{'X', 'O', 'U', 'I', 15u, (u8)xo_menu_backdrop(), (u8)xo_menu_motion(),", save)   # V1.51.0 (V1.52.0: 9).
        self.assertIn("(u8)xo_menu_accent(), (u8)xo_menu_rest(), (u8)chip_ui.wanted,\n", save)
        self.assertIn("(u8)devices_wanted_get(), (u8)hd_wanted, (u8)xo_menu_net_boot(),\n", save)
        self.assertIn('xo_save_write(fs, saves_folder(fs, "REGLAGES.SAV"), "REGLAGES.SAV", data, SETTINGS_LAST, xo_disk_write)', save)
        load = self.body("static void settings_load(void) {")
        self.assertIn("if (ours && (data[4] == 1u || (data[4] == 2u && length >= 9u) || (data[4] == 3u && length >= 10u)\n"
                      "                 || (data[4] == 4u && length >= 11u) || (data[4] == 5u && length >= 12u)\n"
                      "                 || (data[4] == 6u && length >= 13u) || (data[4] == 7u && length >= 17u)\n"
                      "                 || (data[4] == 8u && length >= 19u) || (data[4] == 9u && length >= 31u)", load)
        # V1.29.0: Internet at power-on, yes unless the file says otherwise (versions 1 to 5 say nothing).
        self.assertIn("xo_menu_set_net_boot(data[4] >= 6u ? data[12] != 0 : 1u);", load)
        self.assertIn("#define SETTINGS_OLD 39u", self.main)                   # V1.72.0: version 12, the emulators after.                 # V1.51.0: version 8; V1.52.0: 9.
        self.assertIn("if (data[4] >= 2u) xo_menu_set_look(data[7], data[8]);", load)
        self.assertIn("if (data[4] >= 3u) chip_ui.wanted = data[9] != 0;", load)
        self.assertIn("if (data[4] >= 4u) devices_wanted_set(data[10] != 0);", load)

    def test_the_settings_only_rewritten_in_place(self):
        self.assertEqual(re.findall(r'xo_save_\w+\(fs, saves_folder\(fs, "[A-Z.]+"\), "([A-Z.]+)"', self.body("static void settings_write(u32 quiet) {")),
                         ["REGLAGES.SAV"])
        self.assertEqual(re.findall(r'xo_save_\w+\(fs, saves_folder\(fs, "[A-Z.]+"\), "([A-Z.]+)"', self.body("static void settings_load(void) {")),
                         ["REGLAGES.SAV"])
        for line in re.findall(r'xo_netlog_line\("((?:REGLAGES|INTERFACE)[^"]*)"', self.main):
            self.assertLess(len(line), 100, line)

    def test_programs_from_the_keys_root_only(self):
        # V1.22.0: the key's folder APP first, then its root; never anything else.
        scan = self.body("static void programs_scan(void) {")
        self.assertIn("if (fs && xo_app_folder(fs, &folders[0])) folder_count = 1;", scan)
        self.assertIn("folders[folder_count++] = 0;", scan)
        self.assertIn("xo_fat_list(fs, folders[f], skip, list, 16u, &listed, &more)", scan)
        self.assertIn("struct xo_fat *fs = xo_disk_volume(&problem);", scan)
        self.assertIn("xo_app_is_program(list[i].name)", scan)
        self.assertNotIn("xo_disk_write", scan)


if __name__ == "__main__":
    unittest.main()

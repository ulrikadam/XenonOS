"""V1.25.0 (the user's "fais ça en même temps", 8 December 2026): the video by the graphics chip, step 2.

After the trial of V1.24.0 on the console (a film's picture put on the screen by the chip in 1.06 ms,
against 9 to 10 ms of copying by the processor): the services of version 15 (film_show), and Cinéma, which
turns the film's picture into points at its own size, straight into a picture the chip reads.

On the PC:
- Cinéma's own converter, compiled for the PC: the same picture written the ordinary way and in the screen's
  layout (tiles of 32 x 32 points), compared point by point through a model of that layout written here;
- Cinéma itself against a fake kernel of version 15 that takes the pictures, refuses them, or stops taking
  them: two pictures each in its turn, what it asks is always right, and a film always plays to its end;
- the kernel's checks of what a program asks (kernel/user.c), and by the form what goes to the chip.
The chip itself is seen on the console only."""
import ctypes
import os
from pathlib import Path
import random
import re
import unittest

import test_user
import test_v1190 as video
from test_v1150 import Api12
from test_v1190 import VIDEOS, VideoBase, VideoKernel, compile_video, fresh

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
USER = (ROOT / "kernel/user.c").read_text(encoding="utf-8")
CINEMA = (ROOT / "apps/video/main.c").read_text(encoding="utf-8")
HEADER = (ROOT / "include/xo_app.h").read_text(encoding="utf-8")
NL = chr(10)


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


def request_number(name):
    """A request's number, as include/xo_app.h counts them (some say their own)."""
    body = re.sub(r"/\*.*?\*/", "", HEADER[HEADER.index("enum {" + NL + "    XO_REQUEST_EXIT"):].split("};")[0], flags=re.S)
    value = -1
    for found in re.finditer(r"(XO_REQUEST_[A-Z0-9_]+)(?:\s*=\s*([0-9]+))?", body):
        value = int(found.group(2)) if found.group(2) else value + 1
        if found.group(1) == "XO_REQUEST_" + name: return value
    raise KeyError(name)


def offset(x, y, pitch):
    """The screen's layout, written a second time (xo_video_offset, and include/xo_app.h's own words)."""
    tile = (y // 32) * (pitch * 32) + (x // 32) * 1024
    local = (x & 3) + (y & 1) * 4 + ((x & 31) // 4) * 8 + ((y & 31) // 2) * 64
    return (tile + local) ^ ((y & 8) * 4)


def swapped(word):
    """A canvas's point (zero, red, green, blue) as the screen keeps it (blue, green, red, zero)."""
    word &= 0xffffff
    return (word & 0xff) << 24 | (word & 0xff00) << 8 | (word & 0xff0000) >> 8


# ---- Cinéma's converter, alone
class Source(ctypes.Structure):
    _fields_ = [("plan", ctypes.c_void_p * 3), ("pas", ctypes.c_int * 3), ("largeur", ctypes.c_int),
                ("hauteur", ctypes.c_int), ("sorte", ctypes.c_int), ("bits", ctypes.c_int), ("pleine", ctypes.c_int),
                ("bt709", ctypes.c_int)]


class Band(ctypes.Structure):
    _fields_ = [("source", ctypes.POINTER(Source)), ("points", ctypes.c_void_p), ("pas", ctypes.c_uint32),
                ("premiere", ctypes.c_int), ("derniere", ctypes.c_int), ("numero", ctypes.c_int),
                ("tuiles", ctypes.c_int)]


def aligned(size, to=4096):
    """(what keeps it alive, its address): memory starting on a multiple of `to`."""
    block = (ctypes.c_char * (size + to))()
    return block, (ctypes.addressof(block) + to - 1) & ~(to - 1)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ConverterTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = fresh(compile_video())
        cls.heap = (ctypes.c_char * (48 << 20))()
        cls.lib.video_heap.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
        cls.lib.video_heap(cls.heap, len(cls.heap))
        cls.lib.image_oublie()
        cls.lib.image_prepare.argtypes = [ctypes.POINTER(Source), ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int]
        cls.lib.image_bande.argtypes = [ctypes.POINTER(Band)]

    def film(self, width, height, seed):
        r = random.Random(seed)
        step, half = (width + 63) & ~31, ((width + 63) & ~31) // 2      # 32 points more than needed, at least.
        keep, source = [], Source(largeur=width, hauteur=height, sorte=0, bits=8, pleine=0, bt709=seed & 1)
        for i, (row, rows) in enumerate(((step, height), (half, height // 2), (half, height // 2))):
            block, address = aligned(row * rows + 64, 16)
            ctypes.memmove(address, r.randbytes(row * rows), row * rows)
            keep.append(block)
            source.plan[i], source.pas[i] = address, row
        return keep, source

    def convert(self, source, width, height, pitch, tiled, bands):
        rows = (height + 31) & ~31
        block, address = aligned(pitch * rows * 4 + 256)
        edges = [0] + sorted(bands) + [height]
        for number in range(len(edges) - 1):
            band = Band(ctypes.pointer(source), address, pitch, edges[number], edges[number + 1], number % 4, tiled)
            self.assertEqual(self.lib.image_bande(ctypes.byref(band)), 0)
        return (ctypes.c_uint32 * (pitch * rows + 64)).from_buffer_copy(ctypes.string_at(address, pitch * rows * 4 + 256))

    def test_the_same_points_in_the_screens_layout(self):
        for width, height, bands, seed in ((1280, 720, (180, 360, 540), 1), (720, 576, (144, 288, 432), 2),
                                           (350, 240, (60,), 3), (64, 32, (), 4), (18, 34, (16,), 5)):
            with self.subTest(size=(width, height)):
                keep, source = self.film(width, height, seed)
                pitch = (width + 31) & ~31
                self.assertEqual(self.lib.image_prepare(ctypes.byref(source), 0, 0, width, height), 1)
                self.assertEqual(self.lib.image_rapide(), 1)        # The vectors' way, the only one for the chip.
                plain = self.convert(source, width, height, pitch, 0, bands)
                tiles = self.convert(source, width, height, pitch, 1, bands)
                rows = (height + 31) & ~31
                step = 1 if width * height < 200000 else 7
                for y in range(0, height, 1 if step == 1 else 3):
                    for x in range(y % step if step > 1 else 0, width, step):
                        self.assertEqual(tiles[offset(x, y, pitch)], swapped(plain[y * pitch + x]), (x, y))
                    for x in (0, 1, 2, 3, width - 4, width - 3, width - 2, width - 1):     # Both ends of every row seen.
                        self.assertEqual(tiles[offset(x, y, pitch)], swapped(plain[y * pitch + x]), (x, y))
                    for x in range(width, pitch):                    # Past the picture's width: black.
                        self.assertEqual(tiles[offset(x, y, pitch)], 0, (x, y))
                for y in range(height, rows):                        # And past its rows: untouched.
                    for x in range(0, pitch, 5):
                        self.assertEqual(tiles[offset(x, y, pitch)], 0, (x, y))
                self.assertEqual(list(tiles[pitch * rows:]), [0] * 64)
                self.assertTrue(any(plain[i] for i in range(0, width, 3)))     # A picture, not nothing.
                del keep

    def test_the_layout_is_the_one_the_kernel_reads(self):
        video_c = (ROOT / "kernel/video.c").read_text(encoding="utf-8")
        self.assertIn("    u32 tile = (y / 32u) * (pitch * 32u) + (x / 32u) * 1024u;", video_c)
        self.assertIn("    return (tile + local) ^ ((y & 8u) * 4u);", video_c)
        for part in ("(y / 32) * pitch * 32 + (x / 32) * 1024",
                     "(((x & 3) + (y & 1) * 4 + ((x & 31) / 4) * 8 + ((y & 31) / 2) * 64) ^ ((y & 8) * 4))"):
            self.assertIn(part, HEADER)                             # What a program is told.
        seen = {offset(x, y, 64) for y in range(64) for x in range(64)}
        self.assertEqual(seen, set(range(64 * 64)))                 # Each point its own word, none left.
        for y in range(0, 64, 2):                                   # Two rows of a tile: 64 words in a row.
            words = sorted(offset(x, y + k, 64) for k in (0, 1) for x in range(32))
            self.assertEqual(words, list(range(words[0], words[0] + 64)))


# ---- Cinéma against a kernel of version 15
FILM = ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32,
                        ctypes.c_uint32, ctypes.c_uint32)


class Api15(ctypes.Structure):
    """struct xo_api up to version 15: version 13 adds nothing here, version 14 seven services of the
    Internet (never asked by the player), version 15 film_show."""
    _fields_ = Api12._fields_ + [(name, ctypes.c_void_p) for name in ("net_open", "net_state", "net_send", "net_receive",
                                                                     "net_close", "net_random", "clock_utc")] \
        + [("film_show", FILM)]


class ChipKernel(VideoKernel):
    """`takes`: how many pictures the chip takes before it refuses for good (None: all)."""

    def __init__(self, *args, takes=None, **options):
        super().__init__(*args, **options)
        old, self.takes, self.asked, self.taken, self.pictures, self.sizes, self.wrong = self.api, takes, 0, 0, [], set(), []
        self.blocks = {}
        self.api = Api15()
        ctypes.memmove(ctypes.byref(self.api), ctypes.byref(old), ctypes.sizeof(old))
        self.api.version = 15
        self.film_callback = FILM(self.film_show)
        self.api.film_show = self.film_callback
        self.last = None

    def memory_take(self, size):                    # As the console's: whole pages.
        self.memory_asked.append(size)
        if not self.memory or size > (192 << 20): return None
        block, address = aligned(size, 65536)
        self.held_memory.append(block)
        self.blocks[address] = size
        return address

    def film_show(self, picture, width, height, pitch, shown_width, shown_height):
        self.asked += 1
        room = pitch * 4 * ((height + 31) & ~31)
        if not self.graphics: self.wrong.append("before gfx_start")
        if picture & 4095 or self.blocks.get(picture, 0) < room: self.wrong.append("not a picture of its own memory")
        if not (16 <= width <= 1920 and 16 <= height <= 1088 and pitch % 32 == 0 and width <= pitch <= 2048):
            self.wrong.append("its size %r" % ((width, height, pitch),))
        if not (0 < shown_width <= self.width and 0 < shown_height <= self.height):
            self.wrong.append("shown at %r" % ((shown_width, shown_height),))
        if self.takes is not None and self.taken >= self.takes: return 0
        self.taken += 1
        self.pictures.append(picture)
        self.sizes.add((width, height, pitch, shown_width, shown_height))
        self.last = (width, height, pitch, ctypes.string_at(picture, room))
        return 1

    def point(self, x, y):
        width, height, pitch, data = self.last
        return int.from_bytes(data[offset(x, y, pitch) * 4:offset(x, y, pitch) * 4 + 4], "little")


class PlayerTests(VideoBase):
    def chip(self, name, **options):
        return self.play(ChipKernel(name, (VIDEOS / name).read_bytes(), save={}, **options))

    def test_a_film_goes_by_the_chip(self):
        # The interface stays over a film's first four seconds (the processor's way): a film longer than that.
        for name, size, shown in (("long.mp4", None, None),):
            with self.subTest(name):
                k = self.chip(name)
                self.assertEqual(k.wrong, [])
                self.assertGreater(k.taken, 5, name)
                self.assertEqual(k.asked, k.taken)
                self.assertEqual(len(k.sizes), 1)                   # One film, one size, one place.
                width, height, pitch, shown_width, shown_height = next(iter(k.sizes))
                if size: self.assertEqual(((width, height, pitch), (shown_width, shown_height)), (size, shown))
                self.assertEqual(pitch, (width + 31) & ~31)
                self.assertTrue(shown_width == 1280 or shown_height == 720)        # As large as the screen takes.
                # Two pictures, each in its turn: never the one the chip may still be reading.
                self.assertEqual(len(set(k.pictures)), 2)
                self.assertTrue(all(a != b for a, b in zip(k.pictures, k.pictures[1:])))
                # A picture, in the screen's layout: blue, green, red, zero; black past its width.
                points = [k.point(x, y) for y in range(8, height - 8, 37) for x in range(8, width - 8, 41)]
                self.assertTrue(all(p & 0xff == 0 for p in points))
                self.assertGreater(len(set(points)), 4)
                for x in range(width, pitch): self.assertEqual(k.point(x, height // 2), 0)
                # The film's end, its messages and its interface are the processor's, as before.
                self.assertGreater(k.blits_seen, 0)

    def test_a_chip_that_refuses(self):
        k = self.chip("long.mp4", takes=0)                          # From the first one: the processor's way.
        self.assertEqual((k.wrong, k.taken), ([], 0))
        self.assertTrue(1 <= k.asked <= 3)                          # Asked again twice at most, then no more.
        self.assertGreater(k.blits_seen, 10)
        self.assertTrue(any(k.image))
        k = self.chip("long.mp4", takes=7)                          # In the middle of the film.
        self.assertEqual((k.wrong, k.taken), ([], 7))
        self.assertTrue(8 <= k.asked <= 10)
        self.assertGreater(k.blits_seen, 10)                        # The film went on, to its end.

    def test_an_older_kernel_is_never_asked(self):
        k = self.video("mpeg2-ac3.mpg", save={})                    # Version 12: the table ends before film_show.
        self.assertGreater(k.blits_seen, 10)
        self.assertIn("if (xo->version < 15u) return;", function(CINEMA, "static void puce_memoire(void) {"))


def point_of_image(self, x, y):
    at = (y * self.width + x) * 4
    return int.from_bytes(self.image[at:at + 4], "little") & 0xffffff


ChipKernel.point_of_image = point_of_image


# ---- the kernel
@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class CheckTests(unittest.TestCase):
    """What a program without rights asks, as kernel/user.c judges it (test_user's own memory)."""
    PROGRAM = 0
    LOW, BASE, END = test_user.LOW, test_user.BASE, test_user.END

    def setUp(self):
        test_user.RequestTests.setUp(self)

    def check(self, *given):
        return test_user.RequestTests.check(self, request_number("FILM_SHOW"), *given)

    def test_a_picture_wholly_in_the_programs_own_memory(self):
        low, base, room = self.LOW, self.BASE, self.END - self.BASE
        self.assertEqual(self.check(low, 1280, 720, 1280, 1280, 720), [base, 1280, 720, 1280, 1280, 720])
        self.assertEqual(self.check(low + 0x10000, 720, 576, 736, 900, 720)[0], base + 0x10000)
        self.assertEqual(self.check(low + 0x1000, 16, 16, 32, 2, 2)[0], base + 0x1000)
        top = low + room
        self.assertIsNotNone(self.check(top - 64 * 4 * 32, 64, 32, 64, 64, 32))            # Its last byte the area's last.
        self.assertIsNone(self.check(top - 64 * 4 * 32 + 4096, 64, 32, 64, 64, 32))        # One page too far.
        self.assertIsNone(self.check(top - 4096, 64, 33, 64, 64, 33))                      # The rows up to the next 32 count.
        self.assertIsNone(self.check(low + 0x100000, 1280, 720, 1280, 1280, 720))          # 3.7 MiB do not fit there.
        for address in (low + 4, low + 2048, low + 0x10800, 0, self.BASE, 0x1e000000, 0xea001000):
            self.assertIsNone(self.check(address, 64, 32, 64, 64, 32), hex(address))       # A page of the chip, of its own.
        for width, height, pitch in ((15, 32, 32), (1921, 32, 1952), (64, 15, 64), (64, 1089, 64), (64, 32, 60),
                                     (64, 32, 48), (65, 32, 64), (64, 32, 2080), (64, 32, 0), (0, 32, 64)):
            self.assertIsNone(self.check(low, width, height, pitch, 64, 32), (width, height, pitch))
        self.assertIsNone(self.check(low, 64, 32, 64, 0, 32))
        self.assertIsNone(self.check(low, 64, 32, 64, 64, 0))

    def test_its_number_and_who_may_ask_while_tasks_run(self):
        self.assertEqual(request_number("FILM_SHOW"), request_number("CLOCK") + 1)      # Added last: the others keep theirs.
        self.assertEqual(request_number("INFO"), 64)
        team = (ROOT / "kernel/team.c").read_text(encoding="utf-8")
        may = function(team, "u32 xo_team_may(u32 program, u32 thread, u32 request) {")
        self.assertLess(may.index("    case XO_REQUEST_FILM_SHOW:"), may.index("        return 1;"))
        self.assertIn("#define XO_API_VERSION 23u", HEADER)       # V1.49.0 (17 before).
        self.assertIn("xo_user_net_random, xo_user_clock, xo_user_film_show, xo_user_game_store, xo_user_game_fetch, \\", HEADER)


class FormTests(unittest.TestCase):
    SHOW = "static u32 api_film_show(u32 points, u32 width, u32 height, u32 pitch, u32 shown_width, u32 shown_height) {"

    def test_what_goes_to_the_chip_and_in_what_order(self):
        show = function(MAIN, self.SHOW)
        marks = ["    if (!may_draw() || g3d.on || film.broken || !display || !hidden_image()) return 0;",
                 "    if (!points || (points & 0xfffu) || width < 16u || width > 1920u || height < 16u || height > 1088u",
                 "    if (!film.on && !film_start()) return 0;", "xo_film_corners(film_quad, shown_width, shown_height,",
                 "    xo_flush_framebuffer(points, pitch * 4u * ((height + 31u) & ~31u));",
                 "    if (present_sync) present_wait();",                         # V1.82.8: kept ones, film_pending_show.
                 "xo_xe_scene_picture(points, width, height, pitch, smooth)",
                 "xo_xe_scene_draw(film.mesh, chip_pose, chip_light, points)",
                 "xo_xe_scene_show_into(0xff000000u, (u32)video.base, &draw_report);",
                 '    if (code) return film_stop("ARRET", code);', "    film.images++;"]
        at = [show.index(m) for m in marks]
        self.assertEqual(at, sorted(at))                # Checked, the cache emptied, the screen's blank, then the chip.
        # Seen on the console with V1.24.0: at its own size a smoothed picture is not sharp to the point.
        self.assertIn("    u32 smooth = !sharp && (shown_width != width || shown_height != height), code;", show)
        # V1.26.1: XO_FILM_SHARP taken off the width first, before any check of it.
        self.assertLess(show.index("    shown_width &= ~(XO_FILM_SHARP | XO_FILM_NOW);"), show.index("if (!may_draw()"))   # V1.82.7: both.
        self.assertIn("#define XO_FILM_SHARP 0x80000000u", (ROOT / "include/xo_app.h").read_text(encoding="utf-8"))
        whole = show + function(MAIN, "static u32 film_start(void) {") + function(MAIN, "static void film_let_go(void) {") \
            + function(MAIN, "static u32 film_stop(const char *why, u32 code) {")
        self.assertEqual(set(re.findall(r"\bxo_xe_\w+", whole)),
                         {"xo_xe_scene_mesh", "xo_xe_scene_picture", "xo_xe_scene_draw", "xo_xe_scene_show_into",
                          "xo_xe_scene_end", "xo_xe_edram_ready"})          # What the trial sent, nothing more.
        self.assertEqual(re.findall(r"\bxo_gpu_\w+\(", whole), [])

    def test_only_where_the_chip_was_checked_and_never_twice_after_a_refusal(self):
        start = function(MAIN, "static u32 film_start(void) {")
        marks = ["    if (!chip_ui.checked) {", "    if (!chip_shows_ours(&shown)) {",
                 'xo_netlog_line(xo_xe_edram_ready() ? "VIDEO PAR LA PUCE : LA PUCE EST DEJA EN ROUTE"',
                 "    u32 code = chip_scene(&shown, 0xff000000u);", "    film.on = 1;"]
        at = [start.index(m) for m in marks]
        self.assertEqual(at, sorted(at))                # The journal speaks before the chip is touched.
        self.assertEqual(start.count("film.broken = 1;"), 3)
        boot = function(MAIN, "static void chip_ui_boot(void) {")
        self.assertLess(boot.index("    if (!right) {"), boot.index("    chip_ui.checked = 1;"))
        self.assertEqual(MAIN.count("chip_ui.checked = 1;"), 1)
        stop = function(MAIN, "static u32 film_stop(const char *why, u32 code) {")
        self.assertLess(stop.index("    film_let_go();"), stop.index("    film.broken = 1;"))

    def test_let_go_wherever_the_chip_is_no_longer_the_programs(self):
        end = function(MAIN, "static void api_gfx_end(void) {")
        self.assertLess(end.index("    film_let_go();"), end.index("    film.broken = 0;"))
        self.assertIn("    film_let_go();", function(MAIN, "static u32 api_g3d_start(u32 rgb) {"))
        attend = function(MAIN, "static u32 attend_program(u32 program, u32 helper, u32 *leave) {")
        self.assertIn("                g3d_let_go();                   /* V1.23.0: never behind with the chip. */" + NL
                      + "                film_let_go();", attend)
        self.assertEqual(len(re.findall(r"\bfilm_let_go\(\);", MAIN)), 5)   # Stopped, these three, V1.88.0's B.
        go = function(MAIN, "static void film_let_go(void) {")
        for line in ("    if (!film.on) return;", "    xo_xe_scene_picture(0, 0, 0, 0, 0);", "    xo_xe_scene_end();",
                     "    xo_gfx_touch_all();"):
            self.assertIn(line, go)
        # The panel over a film: the hidden image follows the one the chip wrote first.
        self.assertIn("    if ((chip_ui.on && !chip_ui.lost && !ui.app) || film.on) {",
                      function(MAIN, "static u32 panel(struct xo_shell_panel *p, u32 helper) {"))

    def test_taken_before_it_is_shown_and_never_waited_for_behind(self):
        attend = function(MAIN, "static u32 attend_program(u32 program, u32 helper, u32 *leave) {")
        marks = ["            u32 early = call == CALL_GFX_PRESENT;", "            if (early) xo_smp_answer(program, 0);",
                 "            if (call == CALL_FILM_SHOW && film.on) {", "                xo_smp_answer(program, 1);",
                 "                early = 1;", "            u32 answer = serve(call, values);",
                 "            if (!early) xo_smp_answer(program, answer);"]
        at = [attend.index(m) for m in marks]
        self.assertEqual(at, sorted(at))                # Answered once, whichever way.
        aside = function(MAIN, "static void serve_aside(u32 program) {")
        first = "        if (xo_smp_asked(program, &call, values) && call == CALL_FILM_SHOW) {" + NL \
                + "            xo_smp_answer(program, 0);" + NL + "            continue;"
        self.assertLess(aside.index(first), aside.index("behind_may(call)"))
        self.assertIn("    case CALL_FILM_SHOW: return api_film_show(v[0], v[1], v[2], v[3], v[4], v[5]);", MAIN)
        self.assertIn("&& XO_REQUEST_CLOCK == CALL_CLOCK && XO_REQUEST_FILM_SHOW == CALL_FILM_SHOW", MAIN)

    def test_the_player_keeps_the_processors_way(self):
        can = function(CINEMA, "static int puce_peut(const struct image_source *s, const struct etat_ecran *e) {")
        self.assertIn("    if (e || !puce.image[0] || puce.abandon) return 0;", can)       # Never with the interface.
        self.assertIn("s->largeur <= (int)toile.width && s->hauteur <= (int)toile.height;", can)
        draw = function(CINEMA, "static int dessine(AVFrame *f, const struct etat_ecran *e, uint32_t serie) {")
        self.assertLess(draw.index("xo->film_show(puce.image[puce.tour ^ 1],"), draw.index("puce.tour ^= 1;"))
        self.assertLess(draw.index("puce_refusee();"), draw.index("if (apres_la_puce) nouvelle_place = 1;"))
        refused = function(CINEMA, "static void puce_refusee(void) {")
        self.assertIn("    if (++puce.refus >= 3) puce.abandon = 1;", refused)
        self.assertIn("#define XO_APP_NEEDS 13", CINEMA)            # It still runs on the kernels since V1.20.0.


if __name__ == "__main__":
    unittest.main()

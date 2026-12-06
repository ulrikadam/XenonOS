"""Execute the real console and screen code on Windows x64.
The framebuffer is ordinary PC memory: no GPU, cache or PowerPC behaviour.
"""
import ctypes
import os
import unittest
from native_video import VERSION  # The title's number.
from native_video import (AMBER, BACKGROUND, CRASH_BACKGROUND, GREEN, PALETTE, RED,
                          WHITE, Config, CrashFrame, load_renderer, screen_text,
                          snapshot, untile)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ConsoleTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def start(self, width=640, height=480, pitch=640, background=BACKGROUND):
        s, c = snapshot(width, height, pitch), Config()
        self.assertEqual(self.lib.xo_video_validate(ctypes.byref(s), ctypes.byref(c)), 0)
        words = c.bytes // 4
        raw = (ctypes.c_uint32 * (words + 2))()
        raw[0] = raw[-1] = 0xdeadbeef
        buf = ctypes.cast(ctypes.byref(raw, 4), ctypes.POINTER(ctypes.c_uint32))
        self.assertEqual(self.lib.xo_console_init(ctypes.byref(c), buf, c.bytes, background), 0)
        self.config, self.raw, self.buf = c, raw, buf
        return c

    def pixels(self):
        self.assertEqual((self.raw[0], self.raw[-1]), (0xdeadbeef, 0xdeadbeef))
        return list(self.raw[1:-1])

    def text(self):
        return screen_text(self.lib)

    def test_geometry_fits_all_modes(self):
        for w, h, p in ((320, 240, 320), (640, 480, 640), (1280, 720, 1280),
                        (1920, 1080, 1920), (1360, 768, 1376), (1920, 1200, 2048)):
            with self.subTest(mode=(w, h, p)):
                c = self.start(w, h, p)
                cols, rows = self.lib.xo_console_cols(), self.lib.xo_console_rows()
                scale = 3 if w >= 1280 else 2 if w >= 640 else 1
                self.assertGreaterEqual(cols, 48)
                self.assertGreaterEqual(rows, 23)
                self.assertLessEqual(cols, 128)
                self.assertLessEqual(rows + 1, 64)
                self.assertLessEqual(cols * 6 * scale, w * 9 // 10)
                self.assertLessEqual((rows + 1) * 9 * scale, h * 9 // 10)
                self.assertEqual(set(self.pixels()), {BACKGROUND})
                self.assertEqual(self.lib.xo_console_take_dirty(), 1)
                self.assertEqual(self.lib.xo_console_take_dirty(), 0)

    def test_text_stays_inside_safe_area(self):
        c = self.start(1280, 720, 1280)
        cols, rows = self.lib.xo_console_cols(), self.lib.xo_console_rows()
        for r in range(rows):
            self.lib.xo_console_puts(b"#" * cols)   # Unknown glyph: a full box.
        self.lib.xo_console_status(b"#" * cols, AMBER)
        image = untile(c, self.raw[1:-1])
        lit = [(x, y) for y, row in enumerate(image) for x, word in enumerate(row)
               if word != BACKGROUND]
        xs, ys = [x for x, _ in lit], [y for _, y in lit]
        self.assertGreaterEqual(min(xs), c.width // 20)
        self.assertLess(max(xs), c.width - c.width // 20)
        self.assertGreaterEqual(min(ys), c.height // 20)
        self.assertLess(max(ys), c.height - c.height // 20)
        # Nothing was written in the rows rounded up to the 32-line tile.
        self.pixels()

    def test_lines_wrap_and_keep_their_case(self):
        self.start()
        cols = self.lib.xo_console_cols()
        self.lib.xo_console_puts(b"abc\n" + b"x" * (cols + 3) + b"\nfin")
        lines = self.text()
        self.assertEqual(lines[:4], ["abc", "x" * cols, "xxx", "fin"])

    def test_numbers(self):
        self.start()
        for value in (0, 9, 10, 4294967295, 0x1e000000, 12345):
            self.lib.xo_console_dec(value)
            self.lib.xo_console_putc(b" ")
            self.lib.xo_console_hex(value)
            self.lib.xo_console_putc(b"\n")
        self.assertEqual(self.text()[:6], [f"{v} {v:08X}" for v in
                                           (0, 9, 10, 4294967295, 0x1e000000, 12345)])

    def test_unprintable_characters_become_question_marks(self):
        self.start()
        self.lib.xo_console_puts(bytes([1, 127, 0x80, 0xa9, 0xc6, 0xf0, 65]))
        self.assertEqual(self.text()[0], "??????A")

    def test_french_accents_and_signs_are_kept(self):
        self.start()
        text = "\u00e0\u00e2\u00e4\u00e7\u00e8\u00e9\u00ea\u00eb\u00ee\u00ef\u00f4\u00f6\u00f9\u00fb\u00fc\u00c9\u00c0\u00c7\u00b0\u00ab\u00bb[]{}|~#@&;$^`\\\""
        self.lib.xo_console_puts(text.encode("latin-1"))
        self.assertEqual(self.text()[0], text)
        # The letters and signs of the other keyboards of Europe.
        more = bytes.fromhex("e1e3ecedf1f2f3f5fafdff a1bfa3a7b2b3b5aca6a4b7baaab4a8df d1c1").decode("latin-1")
        self.lib.xo_console_puts(b"\n" + more.encode("latin-1"))
        self.assertEqual(self.text()[1], more)
        text += more
        for code in range(256):
            wanted = 32 <= code <= 126 or chr(code) in text or (code < 0xdf and chr(code + 32) in text
                                                                 and code >= 0xc0)
            self.assertEqual(self.lib.xo_video_printable(code), int(wanted), code)

    def test_every_printable_character_has_its_own_drawing(self):
        """Pixels of each character cell, read back from the image: no two
        characters look the same, except accented capitals, which are drawn
        as the plain capital, and none is the box of unknown characters."""
        self.start()
        cols = self.lib.xo_console_cols()
        codes = [c for c in range(33, 256) if self.lib.xo_video_printable(c)]
        shapes = {}
        for start in range(0, len(codes), cols // 2 - 1):
            chunk = codes[start:start + cols // 2 - 1]
            self.lib.xo_console_home()
            self.lib.xo_console_puts(b"H" + b"".join(bytes([c]) + b" " for c in chunk))
            self.lib.xo_console_clear_below()
            lit = set((x, y) for y, row in enumerate(untile(self.config, self.pixels())) for x, word in enumerate(row)
                      if word != BACKGROUND)
            left = min(x for x, _ in lit)
            top = min(y for x, y in lit if x == left)       # Top left corner of the H.
            run = 1
            while (left, top + run) in lit: run += 1
            scale = run // 7                                # Its left bar is seven rows high.
            self.assertGreaterEqual(scale, 1)
            for index, code in enumerate(chunk):
                x0 = left + (1 + 2 * index) * 6 * scale
                shapes[code] = tuple((r, c) for r in range(8) for c in range(5)
                                     if (x0 + c * scale, top + r * scale) in lit)
                self.assertTrue(shapes[code], code)
        box_shape = tuple((r, c) for r in range(7) for c in range(5) if r in (0, 6) or c in (0, 4))
        plain = {}
        for code, shape in shapes.items():
            self.assertNotEqual(shape, box_shape, code)
            if 0xc0 <= code <= 0xdf:
                continue                    # Drawn as the plain capital.
            self.assertNotIn(shape, plain, (code, plain.get(shape)))
            plain[shape] = code
        self.assertEqual(shapes[0xc9], shapes[ord("E")])
        self.assertEqual(shapes[0xc7], shapes[ord("C")])

    def test_scroll_equals_fresh_console_with_last_lines(self):
        c = self.start()
        rows = self.lib.xo_console_rows()
        total = rows + 17
        lines = [f"LIGNE {i}" + "=" * (i % 9) for i in range(total)]
        colors = [i % 5 for i in range(total)]
        for line, color in zip(lines, colors):
            self.lib.xo_console_color(color)
            self.lib.xo_console_puts(line.encode() + b"\n")
        self.lib.xo_screen_status(7, 0, None)
        scrolled_text, scrolled = self.text(), self.pixels()
        # The cursor sits on an empty last row: rows - 1 lines remain visible.
        self.assertEqual(scrolled_text[:rows - 1], lines[-(rows - 1):])
        self.assertEqual(scrolled_text[rows - 1], "")
        self.assertEqual(scrolled_text[rows], "SECONDES 00007")
        self.start()
        for line, color in list(zip(lines, colors))[-(rows - 1):]:
            self.lib.xo_console_color(color)
            self.lib.xo_console_puts(line.encode() + b"\n")
        self.lib.xo_screen_status(7, 0, None)
        self.assertEqual(self.pixels(), scrolled)
        self.assertEqual(c.bytes, self.config.bytes)

    def test_a_page_put_aside_comes_back_as_it_was(self):
        """A program that waits behind another (docs/PROTECTION.md, step 7)."""
        for held in (0, 1):
            self.start()
            rows, cols = self.lib.xo_console_rows(), self.lib.xo_console_cols()
            self.lib.xo_console_hold(held)
            for i in range(rows - 2):
                self.lib.xo_console_color(i % 6)
                self.lib.xo_console_puts(("PROGRAMME %d " % i).encode() + b"#" * (i % 40) + b"\n")
            self.lib.xo_console_color(4)
            self.lib.xo_console_puts(b"SANS FIN")
            cells = [[self.lib.xo_console_peek(r, k) for k in range(cols)] for r in range(rows)]
            kept = ctypes.create_string_buffer(2 * 64 * 128 + 12)
            self.lib.xo_console_keep(kept)
            self.lib.xo_console_home()
            self.lib.xo_console_puts(b"LE MENU, PAR DESSUS\n")
            self.lib.xo_console_clear_below()
            self.lib.xo_console_status(b"ETAT DU NOYAU", 2)
            self.lib.xo_console_bring(kept)
            self.assertEqual([[self.lib.xo_console_peek(r, k) for k in range(cols)] for r in range(rows)], cells, held)
            self.assertEqual(self.text()[rows], "ETAT DU NOYAU")         # Its own row stays the kernel's.
            self.lib.xo_console_puts(b" ET LA SUITE")                    # The cursor and the colour, as they were.
            self.assertEqual(self.text()[rows - 2], "SANS FIN ET LA SUITE")
            self.assertEqual(self.lib.xo_console_peek(rows - 2, 10) >> 8, 4)
            self.lib.xo_console_hold(0)
            if held:                                                    # Held, nothing was drawn meanwhile.
                drawn = self.pixels()
                self.start()
                self.lib.xo_console_bring(kept)
                self.lib.xo_console_puts(b" ET LA SUITE")
                self.lib.xo_console_status(b"ETAT DU NOYAU", 2)
                self.assertEqual(self.pixels(), drawn)

    def test_a_page_brought_back_never_draws_outside_the_screen(self):
        self.start(320, 240, 320)
        rows, cols = self.lib.xo_console_rows(), self.lib.xo_console_cols()
        kept = ctypes.create_string_buffer(b"\x41" * (2 * 64 * 128) + bytes(12), 2 * 64 * 128 + 12)
        ctypes.memset(ctypes.addressof(kept) + 64 * 128, 0x7f, 64 * 128)    # Colours that do not exist.
        self.lib.xo_console_bring(kept)                 # Raw borders 0xdeadbeef are checked by pixels().
        self.pixels()
        self.assertEqual({self.lib.xo_console_peek(r, k) for r in range(rows) for k in range(cols)}, {0x41})
        ctypes.memmove(ctypes.addressof(kept) + 2 * 64 * 128, (ctypes.c_uint32 * 3)(999, 999, 999), 12)
        self.lib.xo_console_bring(kept)                 # A cursor out of the screen starts at the top.
        self.lib.xo_console_puts(b"Z")
        self.assertEqual(self.lib.xo_console_peek(0, 0), ord("Z"))

    def test_scroll_does_not_move_status_row(self):
        self.start()
        rows = self.lib.xo_console_rows()
        self.lib.xo_console_status(b"ETAT FIXE", GREEN)
        for i in range(rows * 3):
            self.lib.xo_console_puts(b"X\n")
        self.assertEqual(self.text()[rows], "ETAT FIXE")
        self.assertEqual(self.lib.xo_console_peek(rows, 0) >> 8, GREEN)

    def test_status_overwrites_and_truncates(self):
        self.start()
        cols, rows = self.lib.xo_console_cols(), self.lib.xo_console_rows()
        self.lib.xo_console_status(b"Z" * (cols + 40), WHITE)
        self.assertEqual(self.text()[rows], "Z" * cols)
        self.lib.xo_console_status(b"COURT", RED)
        self.assertEqual(self.text()[rows], "COURT")
        long_then_short = self.pixels()
        self.start()
        self.lib.xo_console_status(b"COURT", RED)
        self.assertEqual(self.pixels(), long_then_short)

    def test_counter_values_and_fallback(self):
        self.start()
        rows = self.lib.xo_console_rows()
        for value, fallback, expected in ((0, 0, "SECONDES 00000"), (42, 0, "SECONDES 00042"),
                                          (99999, 0, "SECONDES 99999"), (100007, 0, "SECONDES 00007"),
                                          (3, 1, "BOUCLES  00003")):
            self.lib.xo_screen_status(value, fallback, None)
            self.assertEqual(self.text()[rows], expected)
            self.assertEqual(self.lib.xo_console_peek(rows, 0) >> 8, AMBER if fallback else WHITE)

    def test_dirty_only_when_pixels_change(self):
        self.start()
        self.lib.xo_console_take_dirty()
        self.lib.xo_screen_status(5, 0, None)
        self.assertEqual(self.lib.xo_console_take_dirty(), 1)
        before = self.pixels()
        self.lib.xo_screen_status(5, 0, None)
        self.assertEqual(self.lib.xo_console_take_dirty(), 0)
        self.assertEqual(self.pixels(), before)

    def test_colors_come_from_palette(self):
        self.start()
        for index in range(len(PALETTE)):
            self.lib.xo_console_color(index)
            self.lib.xo_console_puts(b"COULEUR\n")
        self.lib.xo_console_color(99)        # Out of range: white.
        self.lib.xo_console_puts(b"X")
        self.assertEqual(set(self.pixels()), {BACKGROUND, *PALETTE})

    def test_boot_screen(self):
        c = self.start(1280, 720, 1280)
        self.lib.xo_screen_boot(0, ctypes.byref(c), 0x00001000, 0)
        lines = self.text()
        self.assertEqual(lines[0], "XENONOS " + VERSION)
        self.assertEqual(lines[2:6], ["BONJOUR ! NOYAU DEMARRE", "TEST MEMOIRE OK",
                                      "VIDEO 1280X720 PAS 1280  TEXTE 64X23",
                                      "MSR 00001000  PIR 0"])
        self.assertNotIn(PALETTE[RED], set(self.pixels()))
        self.start()
        self.lib.xo_screen_boot(2, ctypes.byref(self.config), 0, 0)
        self.assertEqual(self.text()[3], "TEST MEMOIRE ECHEC 2")
        self.assertIn(PALETTE[RED], set(self.pixels()))
        self.assertNotIn(PALETTE[GREEN], set(self.pixels()))

    def test_crash_screen(self):
        for w, h, p in ((320, 240, 320), (640, 480, 640), (1280, 720, 1280)):
            with self.subTest(mode=(w, h, p)):
                c = self.start(w, h, p)
                self.lib.xo_console_puts(b"AVANT LA FAUTE\n" * 40)
                frame = CrashFrame(0x300, 0, 0x11111111, 0x00100abc, 0x90000000, 0x00081000,
                                   0x22222222, 0xdeadbee0, 0x42000000, 0x00100a40, 7,
                                   0x0010bfd0, 3, 4, 0xa0, 1, 0x300)
                self.assertEqual(self.lib.xo_screen_crash(ctypes.byref(frame), ctypes.byref(c),
                                                          self.buf, c.bytes), 0)
                lines = self.text()
                self.assertEqual(lines[0], "*** XENONOS : EXCEPTION 00000300 ***")
                self.assertEqual(lines[1], "ACCES DONNEES")
                self.assertEqual(lines[3:9], ["ADRESSE (SRR0) 11111111 00100ABC",
                                              "ETAT    (SRR1) 90000000 00081000",
                                              "DONNEE  (DAR)  22222222 DEADBEE0",
                                              "DSISR 42000000  PIR 00000000",
                                              "LR 00100A40  CTR 00000007  R1 0010BFD0",
                                              "R0 000000A0  R3 00000003  R4 00000004"])
                self.assertNotIn("AVANT LA FAUTE", lines)
                self.assertEqual(lines[-1], "ARRET SUR EXCEPTION")
                colors = set(self.pixels())
                self.assertIn(CRASH_BACKGROUND, colors)
                self.assertNotIn(BACKGROUND, colors)

    def test_crash_screen_names_and_bad_arguments(self):
        c = self.start()
        for vector, name in ((0x200, "ERREUR MACHINE"), (0x400, "ACCES CODE"),
                             (0x600, "ALIGNEMENT"), (0x700, "PROGRAMME"), (0x1380, "AUTRE")):
            frame = CrashFrame(vector=vector, nesting=1)
            self.assertEqual(self.lib.xo_screen_crash(ctypes.byref(frame), ctypes.byref(c),
                                                      self.buf, c.bytes), 0)
            self.assertEqual(self.text()[1], name)
        frame = CrashFrame(vector=0x700)
        small = (ctypes.c_uint32 * 4)(1, 2, 3, 4)
        self.assertNotEqual(self.lib.xo_screen_crash(ctypes.byref(frame), ctypes.byref(c), small, 16), 0)
        self.assertNotEqual(self.lib.xo_screen_crash(None, ctypes.byref(c), small, c.bytes), 0)
        self.assertEqual(list(small), [1, 2, 3, 4])

    def test_failed_init_writes_nothing_and_disables_output(self):
        c = self.start()
        small = (ctypes.c_uint32 * 4)(1, 2, 3, 4)
        self.assertNotEqual(self.lib.xo_console_init(ctypes.byref(c), small, 16, BACKGROUND), 0)
        self.assertNotEqual(self.lib.xo_console_init(ctypes.byref(c), None, c.bytes, BACKGROUND), 0)
        self.assertNotEqual(self.lib.xo_console_init(None, small, c.bytes, BACKGROUND), 0)
        before = self.pixels()
        self.lib.xo_console_puts(b"IGNORE")
        self.lib.xo_console_status(b"IGNORE", WHITE)
        self.assertEqual(list(small), [1, 2, 3, 4])
        self.assertEqual(self.pixels(), before)
        self.assertEqual((self.lib.xo_console_cols(), self.lib.xo_console_rows()), (0, 0))


if __name__ == "__main__":
    unittest.main()

"""Execute the real console and screen code on Windows x64.
The framebuffer is ordinary PC memory: no GPU, cache or PowerPC behaviour.
"""
import ctypes
import os
import unittest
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

    def test_lines_wrap_and_uppercase(self):
        self.start()
        cols = self.lib.xo_console_cols()
        self.lib.xo_console_puts(b"abc\n" + b"x" * (cols + 3) + b"\nfin")
        lines = self.text()
        self.assertEqual(lines[:4], ["ABC", "X" * cols, "XXX", "FIN"])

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
        self.lib.xo_console_puts(bytes([1, 127, 200, 65]))
        self.assertEqual(self.text()[0], "???A")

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
        self.assertEqual(lines[0], "XENONOS M26")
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

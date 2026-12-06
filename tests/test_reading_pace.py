"""V1.5.1 (M131), by the form: what the console showed with V1.5.0.

- Reading a picture: since V1.0.0 each image of the interface waits for the
  screen's blank, and load_picture drew one after each piece of 32 KiB: a
  picture of the hard disk took 9 s to read. The screen is now drawn four
  times a second while reading and while the picture is prepared.
- The background alone is drawn every fourth blank (15 images a second):
  it held thread 0 about half of the time.
- During the backup, the red screen hides the registers that may carry a
  piece of a key.
"""
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
SCREEN = (ROOT / "kernel/screen.c").read_text(encoding="utf-8")
NL = chr(10)


def function(text, name):
    start = text.index(name)
    return text[start:text.index(NL + "}" + NL, start) + 3]


class PaceTests(unittest.TestCase):
    def test_a_picture_is_read_with_the_screen_four_times_a_second(self):
        body = function(MAIN, "static u32 load_picture(struct xo_fat *fs, const struct xo_fat_entry *file) {")
        reading = body[body.index("for (u32 at = 0; at < file->size;) {"):body.index("IMAGE : FICHIER LU EN MS")]
        self.assertIn("if (timebase_low() - drawn < XO_TIMEBASE_HZ / 4u && at < file->size) continue;", reading)
        self.assertLess(reading.index("continue;"), reading.index("step();"))
        self.assertEqual(reading.count("step();"), 1)
        start = body.index("u32 code = 0, helper = xo_smp_run(decode_job, &shot);")
        waiting = body[start:body.index('"IMAGE : PREPAREE EN MS "', start)]       # V1.17.1: clock() is called inside.
        self.assertIn("if (timebase_low() - drawn < XO_TIMEBASE_HZ / 4u) continue;", waiting)
        self.assertNotIn("while (!xo_smp_done(helper, &code)) step();", body)

    def test_the_background_alone_every_fourth_blank(self):
        self.assertIn("u32 wanted = moving || face.pending ? period : animated ? 4u * period : XO_TIMEBASE_HZ;", MAIN)

    def test_a_sound_says_when_it_started(self):
        body = function(MAIN, "static void play_file(void) {")
        self.assertIn('log_number(line, "SON : PREMIER BLOC EN MS ", loop.uptime_ms - begun, "");', body)


class PadTests(unittest.TestCase):
    def test_a_report_of_the_pad_forces_no_image(self):
        # V1.5.2: until V1.5.1 each report of the pad (a stick's least move) called publish(), so ui_draw(1): the
        # interface stayed at 30 images a second and the processor at 40 %.
        step = function(MAIN, "static void step(void) {")
        branch = step[step.index("xo_screen_status(loop.ticker.count, loop.ticker.fallback, state);"):]
        branch = branch[:branch.index("if (!state && !loop.app_running")]
        self.assertIn("if (!ui.on) publish();", branch)
        self.assertEqual(branch.count("publish();"), 1)
        self.assertIn("+ xo_console_generation() * 0x9e3779b1u;", MAIN)       # A page written again still shows.


class UsbTurnTests(unittest.TestCase):
    def test_the_usb_and_the_ticker_ask_for_no_image(self):
        # V1.5.4: the journal said "POURQUOI : DEMANDE 170" each 10 s at rest: the USB's turn asked an image
        # 20 times a second. With the interface, publish() there only without it.
        step = function(MAIN, "static void step(void) {")
        usb = step[step.index("xo_usb_poll();"):]
        self.assertTrue(usb.startswith("xo_usb_poll();"))
        self.assertIn("if (!ui.on) publish();", usb[:usb.index("}")])
        self.assertNotIn("        xo_usb_poll();\n        publish();", step)

    def test_the_wifi_left_on_purpose_is_joined_again(self):
        # V1.5.4: the module's trial and the scan leave the link ("WIFI : DECONNECTE"); it is joined again at once
        # from the menu or the network's page, the M107 way.
        rejoin = function(MAIN, "static void wifi_rejoin_later(u32 was_online) {")
        self.assertIn("if (!was_online || xo_wifi_online()) return;", rejoin)
        self.assertIn("loop.wifi_retry_wait = 0;", rejoin)
        self.assertIn("            xo_wifi_report(1);\n            wifi_rejoin_later(was);", MAIN)
        self.assertIn("            xo_wifi_scan_page();\n            wifi_rejoin_later(was);", MAIN)


class BackupPaceTests(unittest.TestCase):
    def test_the_wifi_served_four_times_a_second_and_caught_again(self):
        # V1.5.3: during the backup the kernel's turn four times a second (once every 16 blocks until V1.5.2: the
        # Wi-Fi was lost), the NAND written by runs, and a Wi-Fi lost meanwhile joined again at once.
        progress = function(MAIN, "static u32 backup_progress(u32 done, u32 total) {")
        self.assertIn("if (timebase_low() - backup_stepped >= XO_TIMEBASE_HZ / 4u || done == total) {", progress)
        run = function(MAIN, "static void backup_run(void) {")
        self.assertIn("xo_backup_nand(fs, xo_disk_write_many, work, backup_progress, &backup);", run)
        self.assertLess(run.index("u32 wifi_before = xo_wifi_online();"), run.index("xo_backup_keys("))
        self.assertIn("if (wifi_before && !xo_wifi_online()) {", run)
        self.assertLess(run.index("xo_backup_restore(&backup);"), run.index("wifi_retry_now();"))

    def test_why_each_image_is_drawn(self):
        self.assertIn("    u32 why = face.pending ? face.cause : moving ? 2u : animated ? 3u : 4u;\n"
                      "    face.causes[why]++;", MAIN)
        self.assertIn('"INTERFACE : POURQUOI : DEMANDE "', MAIN)


class RedScreenTests(unittest.TestCase):
    def test_the_registers_hidden_while_the_backup_runs(self):
        crash = function(SCREEN, "u32 xo_screen_crash(")
        hidden = crash[crash.index("if (xo_screen_hide_registers) {"):crash.index("} else {")]
        self.assertIn("CACHES (SAUVEGARDE)", hidden)
        shown = crash[crash.index("} else {"):]
        for register in ("f->r0", "f->r3", "f->r4"):
            self.assertEqual(crash.count(register), 1, register)
            self.assertIn(register, shown)
        self.assertEqual(crash.count("f->ctr"), 1)
        self.assertIn('if (!xo_screen_hide_registers) word("  CTR ", f->ctr);', crash)
        run = function(MAIN, "static void backup_run(void) {")
        self.assertLess(run.index("xo_screen_hide_registers = 1;"), run.index("xo_backup_keys("))
        self.assertLess(run.index("xo_backup_nand("), run.index("xo_screen_hide_registers = 0;"))


if __name__ == "__main__":
    unittest.main()

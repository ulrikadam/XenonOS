"""V1.30.0 (the user's "dans Réglages il faut changer Langue en Langue et région, avec dans ce menu langue de
l'interface, fuseau horaire, langue du clavier ; et pour Manette changer en Manette/clavier/souris ; et pour la
souris pouvoir changer la vitesse de déplacement et si clic droit ou gauche"), against the kernel's own code:

- the date in each time zone (kernel/main.c's local_date, kernel/smc.c's dates, kernel/menu.c's zones), against the
  known changes of 2026 and a model written here from the rules (Europe: last Sundays of March and October, 1 h
  universal time; America: second Sunday of March and first of November, 2 h local time);
- the menu: Langue et région, Manette, clavier et souris; left and right change a setting, A too; the keyboard's
  language chosen there is the keyboard's;
- by the form: REGLAGES.SAV version 7, the mouse's speed and main button."""
import ctypes
import datetime
import os
from pathlib import Path
import re
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig  # noqa: E402
from test_v1280 import Base, SCREEN, ACTION  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
MENU = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
SMC = (ROOT / "kernel/smc.c").read_text(encoding="utf-8")
NL = chr(10)
LEFT, RIGHT, UP, DOWN, A, B = 0x0004, 0x0008, 0x0001, 0x0002, 0x1000, 0x2000
# Each zone: its offset in minutes and its summer time, as the rules say (not as kernel/menu.c says).
ZONES = [(60, "eu"), (0, "eu"), (120, "eu"), (0, None), (-300, "us"), (-240, None), (-180, None), (180, None),
         (240, None), (660, None), (-600, None)]


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


def last_sunday(year, month):
    day = datetime.date(year, month + 1, 1) - datetime.timedelta(days=1) if month < 12 else datetime.date(year, 12, 31)
    return day - datetime.timedelta(days=(day.weekday() + 1) % 7)


def nth_sunday(year, month, n):
    first = datetime.date(year, month, 1)
    return first + datetime.timedelta(days=(6 - first.weekday()) % 7 + 7 * (n - 1))


def model(utc, minutes, rule):
    """The local time of the instant `utc` (seconds since 1970) in a zone, from the rules."""
    when = datetime.datetime(1970, 1, 1) + datetime.timedelta(seconds=utc)
    summer = False
    if rule == "eu":
        start = datetime.datetime.combine(last_sunday(when.year, 3), datetime.time(1))
        end = datetime.datetime.combine(last_sunday(when.year, 10), datetime.time(1))
        summer = start <= when < end
    elif rule == "us":
        local = when + datetime.timedelta(minutes=minutes)
        start = datetime.datetime.combine(nth_sunday(when.year, 3, 2), datetime.time(2))
        end = datetime.datetime.combine(nth_sunday(when.year, 11, 1), datetime.time(1))      # 2 h summer = 1 h standard.
        summer = start <= local < end
    return when + datetime.timedelta(minutes=minutes + (60 if summer else 0))


HARNESS = r'''
#include <stdio.h>
#include <stdlib.h>
typedef unsigned int u32;
typedef unsigned char u8;
struct xo_date { u32 year, month, day, hour, minute, second; u32 weekday; };
@DATES@
enum { XO_SUMMER_NONE, XO_SUMMER_EUROPE, XO_SUMMER_AMERICA };
struct xo_timezone { const char *text, *label; int minutes; u32 summer; };
#define XO_TIMEZONES 11u
@ZONES@
static u32 zone_now;
static const struct xo_timezone *xo_menu_timezone_info(u32 zone) { return &zones[zone < XO_TIMEZONES ? zone : 0u]; }
static u32 xo_menu_timezone(void) { return zone_now; }
#define XO_SMC_CLOCK_BASE 1005782400u
static struct { u32 known, at_zero; } net_time;
static struct { u32 uptime_ms; } loop;
static u32 xo_smc_clock(u32 *s, u32 *ms) { (void)s; (void)ms; return 1; }
@LOCAL@
int main(int argc, char **argv) {
    struct xo_date d;
    net_time.known = 1;
    for (int i = 1; i + 1 < argc; i += 2) {
        zone_now = (u32)atoi(argv[i]);
        net_time.at_zero = (u32)strtoul(argv[i + 1], 0, 10);
        if (local_date(&d)) { printf("none\n"); continue; }
        printf("%u-%02u-%02u %02u:%02u %u\n", d.year, d.month, d.day, d.hour, d.minute, d.weekday);
    }
    return 0;
}
'''


def build_harness():
    zones = MENU[MENU.index("static const struct xo_timezone zones[XO_TIMEZONES] = {"):]
    zones = zones[:zones.index("};") + 2]
    local = function(MAIN, "static u32 american_summer(u32 seconds, int minutes) {") + function(
        MAIN, "static u32 local_date(struct xo_date *local) {")
    text = HARNESS.replace("@DATES@", function(SMC, "void xo_date_from_seconds(u32 seconds, struct xo_date *out) {"))
    text = text.replace("@ZONES@", zones).replace("@LOCAL@", local)
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source, program = out / "v1300_zones.c", out / "v1300_zones.exe"
    source.write_text(text, encoding="utf-8", newline=NL)
    built = subprocess.run([find_zig(), "cc", "-O1", "-w", str(source), "-o", str(program)], capture_output=True, text=True)
    assert not built.returncode, built.stderr[-3000:]
    return program


def utc(*when):
    return int((datetime.datetime(*when) - datetime.datetime(1970, 1, 1)).total_seconds())


@unittest.skipUnless(os.name == "nt", "a Windows program")
class ZoneTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.program = build_harness()

    def run_dates(self, pairs):
        lines = []
        for at in range(0, len(pairs), 300):                       # A command line has its length.
            args = [str(x) for zone, seconds in pairs[at:at + 300] for x in (zone, seconds)]
            out = subprocess.run([str(self.program), *args], capture_output=True, text=True, timeout=60).stdout
            lines += [line for line in out.split(NL) if line]
        return lines

    def test_the_changes_of_2026(self):
        cases = [  # (zone, instant in universal time, local time expected)
            (0, utc(2026, 3, 29, 0, 59), "2026-03-29 01:59"), (0, utc(2026, 3, 29, 1, 0), "2026-03-29 03:00"),
            (0, utc(2026, 10, 25, 0, 59), "2026-10-25 02:59"), (0, utc(2026, 10, 25, 1, 0), "2026-10-25 02:00"),
            (0, utc(2026, 12, 8, 18, 30), "2026-12-08 19:30"), (1, utc(2026, 7, 1, 12, 0), "2026-07-01 13:00"),
            (2, utc(2026, 7, 1, 12, 0), "2026-07-01 15:00"), (3, utc(2026, 7, 1, 12, 0), "2026-07-01 12:00"),
            (4, utc(2026, 3, 8, 6, 59), "2026-03-08 01:59"), (4, utc(2026, 3, 8, 7, 0), "2026-03-08 03:00"),
            (4, utc(2026, 11, 1, 5, 59), "2026-11-01 01:59"), (4, utc(2026, 11, 1, 6, 0), "2026-11-01 01:00"),
            (5, utc(2026, 7, 1, 12, 0), "2026-07-01 08:00"), (8, utc(2026, 12, 31, 22, 0), "2027-01-01 02:00"),
            (9, utc(2026, 12, 31, 13, 0), "2027-01-01 00:00"), (10, utc(2027, 1, 1, 5, 0), "2026-12-31 19:00")]
        got = self.run_dates([(z, s) for z, s, _ in cases])
        self.assertEqual([g[:16] for g in got], [want for _, _, want in cases])

    def test_every_zone_against_the_rules(self):
        import random
        r = random.Random(1300)
        pairs = [(z, r.randrange(utc(2002, 1, 1), utc(2099, 12, 1))) for _ in range(300) for z in range(11)]
        got = self.run_dates(pairs)
        for (zone, seconds), line in zip(pairs, got):
            minutes, rule = ZONES[zone]
            want = model(seconds, minutes, rule)
            self.assertEqual(line[:16], want.strftime("%Y-%m-%d %H:%M"), (zone, seconds))
            self.assertEqual(int(line.split()[-1]), (want.weekday() + 1) % 7, (zone, seconds))


class MenuTests(Base):
    def open_group(self, card):
        self.section(5)
        for _ in range(card):
            self.press(RIGHT)                                       # V1.51.1: card after card.
        self.press(A)

    def test_langue_et_region(self):
        self.assertEqual(self.lib.xo_menu_entry_label(5, 3).decode("latin-1"), "Langue et r\xe9gion")
        self.open_group(3)                                           # V1.35.0: no Son before it.
        self.assertEqual(self.lines()[0], "LANGUE ET REGION")
        self.assertEqual(self.rows(), ["LANGUE DE L'INTERFACE : FRANCAIS", "FUSEAU HORAIRE : PARIS, BRUXELLES (UTC+1)",
                                       "LANGUE DU CLAVIER : AZERTY FRANCE",
                                       "LIEU DE LA METEO : AUCUN", "DEGRES : CELSIUS"])        # V1.78.0.
        self.assertIn("AUTRES LANGUES : LEURS FICHIERS DANS APP\\LANGUES, SUR LA CLE.", self.lines())   # V1.51.0.
        self.press(DOWN)
        self.assertEqual(self.press(RIGHT), ACTION("XO_ACTION_SETTINGS"))
        self.assertIn("> FUSEAU HORAIRE : LONDRES, LISBONNE (UTC)", self.lines())
        self.assertEqual(self.lib.xo_menu_timezone(), 1)
        self.press(LEFT)
        self.press(LEFT)
        self.assertIn("> FUSEAU HORAIRE : POLYNESIE (UTC-10)", self.lines())
        self.assertEqual(self.press(A), ACTION("XO_ACTION_SETTINGS"))      # A: the next one, round.
        self.assertEqual(self.lib.xo_menu_timezone(), 0)
        self.press(DOWN)
        self.press(RIGHT)
        self.assertIn("> LANGUE DU CLAVIER : AZERTY BELGIQUE", self.lines())
        self.assertEqual(self.lib.xo_keymap_selected(), 1)                  # The keyboard's own.
        self.press(LEFT)
        self.assertEqual(self.lib.xo_keymap_selected(), 0)
        self.press(UP)
        self.press(UP)
        self.assertEqual(self.press(RIGHT), 0)                              # The language: nothing to change yet.

    def test_manette_clavier_et_souris(self):
        self.assertEqual((self.lib.xo_menu_entry_label(5, 4), self.lib.xo_menu_entry_detail(5, 4)),
                         (b"Manette", b"Clavier, souris"))
        self.open_group(4)                                           # V1.35.0.
        self.assertEqual(self.lines()[0], "MANETTE, CLAVIER ET SOURIS")
        self.assertEqual(self.rows(), ["ESSAI DE LA MANETTE", "ESSAI DU CLAVIER", "VITESSE DE LA SOURIS : NORMALE",
                                       "BOUTON PRINCIPAL DE LA SOURIS : GAUCHE"])
        self.press(DOWN)
        self.press(DOWN)
        for want in ("RAPIDE", "TRES RAPIDE", "LENTE", "NORMALE"):
            self.assertEqual(self.press(RIGHT), ACTION("XO_ACTION_SETTINGS"))
            self.assertIn("> VITESSE DE LA SOURIS : " + want, self.lines())
        self.press(LEFT)
        self.assertEqual(self.lib.xo_menu_mouse_speed(), 0)
        self.press(DOWN)
        self.assertEqual(self.press(A), ACTION("XO_ACTION_SETTINGS"))
        self.assertIn("> BOUTON PRINCIPAL DE LA SOURIS : DROIT", self.lines())
        self.assertEqual(self.lib.xo_menu_mouse_left_handed(), 1)
        self.lib.xo_menu_set_region(99, 99, 99, 99)                         # Out of range: the start's.
        self.assertEqual((self.lib.xo_menu_timezone(), self.lib.xo_keymap_selected(), self.lib.xo_menu_mouse_speed(),
                          self.lib.xo_menu_mouse_left_handed()), (0, 0, 1, 0))
        self.lib.xo_menu_set_region(4, 2, 3, 1)
        self.assertEqual((self.lib.xo_menu_timezone(), self.lib.xo_keymap_selected(), self.lib.xo_menu_mouse_speed(),
                          self.lib.xo_menu_mouse_left_handed()), (4, 2, 3, 1))
        self.lib.xo_menu_set_region(0, 0, 1, 0)


class FormTests(unittest.TestCase):
    def test_kept_in_version_7(self):
        save = function(MAIN, "static void settings_write(u32 quiet) {")
        self.assertIn("{'X', 'O', 'U', 'I', 15u,", save)                    # V1.51.0: version 8, the language after (V1.72.0: 12).
        self.assertIn("(u8)xo_menu_timezone(), (u8)xo_keymap_selected(), (u8)xo_menu_mouse_speed(),\n", save)
        self.assertIn("#define SETTINGS_OLD 39u", MAIN)                     # V1.72.0: version 12, the emulators after.
        load = function(MAIN, "static void settings_load(void) {")
        self.assertIn("u8 data[SETTINGS_LAST + 1u] = {0};", load)          # Room for all of it (V1.52.0: the theme too).
        self.assertIn("if (data[4] >= 7u) xo_menu_set_region(data[13], data[14], data[15], data[16]);", load)

    def test_the_mouse(self):
        turn = function(MAIN, "static void pointer_turn(void) {")
        marks = ["static const int quarters[XO_MOUSE_SPEEDS] = {2, 4, 6, 8};", "pointer.rest_x += m.dx * q;",
                 "if (xo_menu_mouse_left_handed()) m.buttons = (m.buttons & ~3u) | ((m.buttons & 1u) << 1) | ((m.buttons & 2u) >> 1);",
                 "u32 pressed = m.buttons & ~pointer.buttons;", "pointer.buttons = m.buttons;"]
        at = [turn.index(m) for m in marks]
        self.assertEqual(at, sorted(at))                                    # Swapped before the menu and the programs.


if __name__ == "__main__":
    unittest.main()

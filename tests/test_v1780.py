"""V1.78.0 (the user's "ok continue le reste : les sous-menus, le bouton guide, sons de démarrage et de menu, les
petites options que tu vas réfléchir, la météo (avec une option de localisation dans Réglages)", 16 December 2026).

- the interface's own sounds (kernel/chime.c), made from nothing, block by block as the sound driver takes them:
  their lengths, their blocks, both ears alike, never past the range, louder when asked louder;
- the weather's words (kernel/weather.c): the two requests to Open-Meteo, byte for byte, and what is read of its
  two answers (the temperature, the sky, the place found), an answer cut short or of another world refused;
- the weather's turn in the kernel (kernel/main.c, compiled as it is against stand-ins for the connections): the
  place looked for once, then the weather there every half hour; nothing asked while the Internet is closed or a
  program has the console; a service that does not answer; the journal never says the place; a rule taken out
  on purpose is noticed;
- Réglages: the sub-menu Son, the small options (the bar's measures, "Reprendre" forgotten, the degrees), the
  place typed; LB and RB from a sub-menu to the next, B back on its card; the tabs of the layout "arc";
- the top bar's weather and the guide's panel of the layout "arc", drawn;
- what is kept with the settings (version 13).
Nothing here was observed on a console: the sound heard, the weather read over the real network and the look on
the television are the console's to say.
"""
import ctypes
import os
import re
import struct
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig  # noqa: E402
from native_video import Config, load_renderer  # noqa: E402
from test_interface import Status, reference_index  # noqa: E402
from test_v1180 import Panel, panel  # noqa: E402
from test_v1280 import ACTION, SCREEN, Base  # noqa: E402
from test_v1630 import FaceTests  # noqa: E402
from test_v1770 import View  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
MENU = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
MENU_H = (ROOT / "include/menu.h").read_text(encoding="utf-8")
SHELL = (ROOT / "kernel/shell.c").read_text(encoding="utf-8")
CHIME = (ROOT / "kernel/chime.c").read_text(encoding="utf-8")
WEATHER = (ROOT / "kernel/weather.c").read_text(encoding="utf-8")
BUILD = (ROOT / "scripts/build.py").read_text(encoding="utf-8")
ARC = (ROOT / "themes/Arc/THEME.TXT").read_bytes()
NL = chr(10)
CR = chr(13)
UP, DOWN, LEFT, RIGHT, START, LB, RB, A, B, X = 0x0001, 0x0002, 0x0004, 0x0008, 0x0010, 0x0100, 0x0200, 0x1000, 0x2000, 0x4000
CHOSEN = 1
MOVE, TURN, OPEN, BACK, BEGIN = range(5)
TEXT_WEATHER = re.findall(r"\bXO_TEXT_[A-Z_]+\b", MENU_H[MENU_H.index("enum { XO_TEXT_NONE"):].split("};")[0]).index("XO_TEXT_WEATHER")
# The place of these essays: a capital anyone names, never the user's.
PLACE_ANSWER = ("HTTP/1.1 200 OK\r\nContent-Type: application/json; charset=utf-8\r\nConnection: close\r\n\r\n"
                '{"results":[{"id":2988507,"name":"Paris","latitude":48.85341,"longitude":2.3488,"elevation":42.0,'
                '"feature_code":"PPLC","country_code":"FR","timezone":"Europe/Paris","population":2138551,'
                '"country":"France"}],"generationtime_ms":0.6}')
WEATHER_ANSWER = ("HTTP/1.1 200 OK\r\nContent-Type: application/json; charset=utf-8\r\n\r\n"
                  '{"latitude":48.86,"longitude":2.3399997,"generationtime_ms":0.05,"utc_offset_seconds":0,"timezone":"GMT",'
                  '"timezone_abbreviation":"GMT","elevation":43.0,"current_weather_units":{"time":"iso8601","interval":"seconds",'
                  '"temperature":"°C","windspeed":"km/h","winddirection":"°","is_day":"","weathercode":"wmo code"},'
                  '"current_weather":{"time":"2026-12-16T18:45","interval":900,"temperature":6.4,"windspeed":11.2,'
                  '"winddirection":215,"is_day":0,"weathercode":61}}')


class Weather(ctypes.Structure):                        # include/weather.h
    _fields_ = [("tenths", ctypes.c_int), ("code", ctypes.c_uint32), ("day", ctypes.c_uint32)]


class Place(ctypes.Structure):
    _fields_ = [("name", ctypes.c_char * 32), ("latitude", ctypes.c_int), ("longitude", ctypes.c_int)]


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


# ---------------------------------------------------------------------------------------------------- the sounds
@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class ChimeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def tearDown(self):
        self.lib.xo_chime_play(0, 0)

    def sound(self, which, volume):
        """All of a sound: its frames (one ear's), how many blocks."""
        self.lib.xo_chime_play(which, volume)
        block, frames, blocks = ctypes.create_string_buffer(2048), [], 0
        while self.lib.xo_chime_block(block):
            words = struct.unpack("<1024h", block.raw)
            self.assertEqual(words[0::2], words[1::2])          # Both ears alike.
            frames.extend(words[0::2])
            blocks += 1
            self.assertLess(blocks, 400)
        return frames, blocks

    def test_how_long_each_is(self):
        self.assertEqual([self.lib.xo_chime_length(k) for k in range(5)], [45, 128, 205, 190, 3000])
        self.assertEqual(self.lib.xo_chime_length(5), 0)                # No such sound.
        for which in (MOVE, TURN, OPEN, BACK):                          # The menu's: over before the next press.
            self.assertLessEqual(self.lib.xo_chime_length(which), 220)

    def test_given_block_by_block_then_over(self):
        for which in range(5):
            with self.subTest(which):
                frames, blocks = self.sound(which, 256)
                self.assertEqual(blocks, -(-self.lib.xo_chime_length(which) * 48 // 512))      # 512 frames a block, 48 a ms.
                self.assertEqual(self.lib.xo_chime_busy(), 0)
                self.assertEqual(self.lib.xo_chime_block(ctypes.create_string_buffer(2048)), 0)
                self.assertEqual(frames[0], 0)                          # From silence: no click.
                self.assertGreater(max(abs(v) for v in frames), 1500)   # Heard.
                tail = frames[self.lib.xo_chime_length(which) * 48 - 48:self.lib.xo_chime_length(which) * 48]
                self.assertLess(max(abs(v) for v in tail), 60)          # And back to silence at its end.
                self.assertFalse(any(frames[self.lib.xo_chime_length(which) * 48:]))    # The last block's rest: nothing.

    def test_never_past_the_range(self):
        for which, volume in ((MOVE, 230), (TURN, 230), (OPEN, 230), (BACK, 230), (BEGIN, 210), (BEGIN, 256)):
            frames, _ = self.sound(which, volume)
            self.assertLess(max(abs(v) for v in frames), 32767, (which, volume))

    def test_louder_when_asked_louder(self):
        soft, _ = self.sound(OPEN, 110)                                 # "Doux",
        loud, _ = self.sound(OPEN, 230)                                 # "Forts".
        self.assertGreater(max(abs(v) for v in loud), max(abs(v) for v in soft) * 2 - 8)
        self.assertEqual(len(soft), len(loud))
        more, _ = self.sound(OPEN, 1000)                                # Past full: full.
        full, _ = self.sound(OPEN, 256)
        self.assertEqual(more, full)

    def test_no_sound_at_no_volume_and_one_at_a_time(self):
        self.lib.xo_chime_play(BEGIN, 0)
        self.assertEqual((self.lib.xo_chime_busy(), self.lib.xo_chime_block(ctypes.create_string_buffer(2048))), (0, 0))
        self.lib.xo_chime_play(9, 200)
        self.assertEqual(self.lib.xo_chime_busy(), 0)
        self.assertEqual(self.lib.xo_chime_block(None), 0)
        block = ctypes.create_string_buffer(2048)
        self.lib.xo_chime_play(BEGIN, 200)
        self.assertEqual((self.lib.xo_chime_block(block), self.lib.xo_chime_busy()), (1, 1))
        alone, blocks = self.sound(MOVE, 200)                           # Another takes its place, from its own start.
        self.assertEqual(blocks, 5)
        again, _ = self.sound(MOVE, 200)
        self.assertEqual(alone, again)

    def test_the_start_is_a_chord_that_rises(self):
        frames, _ = self.sound(BEGIN, 210)

        def loud(ms_from, ms_to):
            return max(abs(v) for v in frames[ms_from * 48:ms_to * 48])
        self.assertGreater(loud(700, 1000), loud(0, 100))               # Note after note: louder once all are in,
        self.assertLess(loud(2600, 3000), loud(700, 1000) // 6)         # then a long fall.

    def test_whole_numbers_and_nobody_s_recording(self):
        for word in ("float", "double", "long long", "u64", "malloc"):
            self.assertNotIn(word, CHIME)
        self.assertNotIn("#include <", CHIME)
        self.assertIn('"kernel/chime.c"', BUILD)


# ------------------------------------------------------------------------------------------- the weather's words
@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class WeatherWordsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def request(self, latitude, longitude, room=320):
        out = ctypes.create_string_buffer(room + 8)
        n = self.lib.xo_weather_request(out, room, latitude, longitude)
        return out.raw[:n]

    def place_request(self, typed, room=320):
        out = ctypes.create_string_buffer(room + 8)
        n = self.lib.xo_weather_place_request(out, room, typed)
        return out.raw[:n]

    def read(self, answer):
        w = Weather(999, 999, 999)
        raw = answer if isinstance(answer, bytes) else answer.encode("utf-8")
        return (w.tenths, w.code, w.day) if self.lib.xo_weather_read(raw, len(raw), ctypes.byref(w)) else None

    def read_place(self, answer):
        p = Place()
        raw = answer if isinstance(answer, bytes) else answer.encode("utf-8")
        return (p.name, p.latitude, p.longitude) if self.lib.xo_weather_place_read(raw, len(raw), ctypes.byref(p)) else None

    def test_the_request_for_the_weather(self):
        self.assertEqual(self.request(488534, 23488),
                         b"GET /v1/forecast?latitude=48.8534&longitude=2.3488&current_weather=true HTTP/1.0\r\n"
                         b"Host: api.open-meteo.com\r\nUser-Agent: XenonOS\r\nConnection: close\r\n\r\n")
        for value, said in ((-338688, b"-33.8688"), (5, b"0.0005"), (-5000, b"-0.5000"), (0, b"0.0000"), (900000, b"90.0000")):
            self.assertIn(b"latitude=" + said + b"&", self.request(value, 0), value)
        self.assertIn(b"&longitude=-180.0000&", self.request(0, -1800000))
        for latitude, longitude in ((900001, 0), (-900001, 0), (0, 1800001), (0, -1800001)):      # Nowhere on Earth.
            self.assertEqual(self.request(latitude, longitude), b"")
        whole = len(self.request(488534, 23488))
        self.assertEqual(self.request(488534, 23488, whole), self.request(488534, 23488))
        for room in (0, 10, 60, whole - 1):                             # No room: nothing, and nothing past it.
            out = ctypes.create_string_buffer(b"\xee" * 400, 400)
            self.assertEqual(self.lib.xo_weather_request(out, room, 488534, 23488), 0)
            self.assertEqual(out.raw[room:], b"\xee" * (400 - room))

    def test_the_request_for_a_place(self):
        self.assertEqual(self.place_request(b"Paris"),
                         b"GET /v1/search?name=Paris&count=1&language=fr&format=json HTTP/1.0\r\n"
                         b"Host: geocoding-api.open-meteo.com\r\nUser-Agent: XenonOS\r\nConnection: close\r\n\r\n")
        typed = "Saint-\xc9tienne du Rouvray, 76".encode("latin-1")        # Latin-1 typed, UTF-8 said, escaped.
        self.assertIn(b"name=Saint-%C3%89tienne%20du%20Rouvray%2C%2076&count=1", self.place_request(typed))
        self.assertIn(b"name=a%26b%3Dc%3F%2F%23&count", self.place_request(b"a&b=c?/#"))        # Nothing typed adds a field.
        self.assertIn(b"name=x%20y&", self.place_request(b"x\ny"))
        self.assertEqual(self.place_request(b""), b"")
        self.assertEqual(self.place_request(None), b"")
        self.assertNotEqual(self.place_request(b"a" * 40), b"")
        self.assertEqual(self.place_request(b"a" * 41), b"")
        self.assertEqual(self.place_request(b"Paris", 80), b"")
        for request in (self.place_request(typed), self.request(488534, 23488)):
            head = request.split(b"\r\n")
            self.assertEqual([h.split(b":")[0] for h in head[1:4]], [b"Host", b"User-Agent", b"Connection"])   # And no other:
            self.assertEqual(head[4:], [b"", b""])                      # no cookie, no identifier, nothing of the user.

    def test_what_the_weather_s_answer_says(self):
        self.assertEqual(self.read(WEATHER_ANSWER), (64, 61, 0))        # 6.4 degrees, rain, at night: not the units before it.
        day = WEATHER_ANSWER.replace('"temperature":6.4', '"temperature":-7.35').replace('"is_day":0', '"is_day":1')
        self.assertEqual(self.read(day), (-73, 61, 1))                  # What is finer than a tenth is left out.
        self.assertEqual(self.read(WEATHER_ANSWER.replace('"temperature":6.4', '"temperature":3')), (30, 61, 0))
        self.assertEqual(self.read(WEATHER_ANSWER.replace(',"is_day":0', "")), (64, 61, 1))       # Not said: day.
        self.assertEqual(self.read(WEATHER_ANSWER.replace("HTTP/1.1", "HTTP/1.0")), (64, 61, 0))
        for wrong in (WEATHER_ANSWER.replace("200 OK", "404 Not Found"), WEATHER_ANSWER.replace("200 OK", "500 Oops"),
                      WEATHER_ANSWER.replace('"current_weather":{', '"current":{'),
                      WEATHER_ANSWER.replace('"weathercode":61', '"weather":61'),
                      WEATHER_ANSWER.replace('"temperature":6.4', '"temperature":null'),
                      WEATHER_ANSWER.replace('"temperature":6.4', '"temperature":90.5'),          # Not of this world.
                      WEATHER_ANSWER.replace('"temperature":6.4', '"temperature":-120'),
                      WEATHER_ANSWER.replace('"weathercode":61', '"weathercode":612'),
                      WEATHER_ANSWER.replace("\r\n\r\n", "\r\n"), "", "HTTP/1.1 200 OK\r\n\r\n", "nothing at all, for a while"):
            self.assertIsNone(self.read(wrong), wrong[:60])
        whole = WEATHER_ANSWER.encode("utf-8")
        for cut in range(0, len(whole)):                                # Cut anywhere: refused, or what the whole says.
            self.assertIn(self.read(whole[:cut]), (None, (64, 61, 0), (64, 61, 1)), cut)
        self.assertIsNone(self.read(whole[:whole.index(b'"temperature":6.4') + 16]))              # In the middle of a number.
        self.assertEqual(self.lib.xo_weather_read(whole, len(whole), None), 0)
        self.assertEqual(self.lib.xo_weather_read(None, 40, ctypes.byref(Weather())), 0)

    def test_where_the_place_is(self):
        self.assertEqual(self.read_place(PLACE_ANSWER), (b"Paris", 488534, 23488))
        south = PLACE_ANSWER.replace('"name":"Paris","latitude":48.85341,"longitude":2.3488',
                                     '"name":"São Paulo","latitude":-23.5475,"longitude":-46.63611')
        self.assertEqual(self.read_place(south), ("S\xe3o Paulo".encode("latin-1"), -235475, -466361))       # UTF-8 to Latin-1.
        other = PLACE_ANSWER.replace('"name":"Paris"', '"name":"Łódź 東京 \\u00e9 \\"x\\""')
        self.assertEqual(self.read_place(other)[0], "?\xf3" "d? ?? ? \"x\"".encode("latin-1"))    # No such sign: '?'.
        long_name = PLACE_ANSWER.replace('"name":"Paris"', '"name":"' + "Llanfairpwllgwyngyll" * 3 + '"')
        self.assertEqual(self.read_place(long_name)[0], ("Llanfairpwllgwyngyll" * 3)[:31].encode())           # Cut, ended.
        for wrong in ('HTTP/1.1 200 OK\r\n\r\n{"generationtime_ms":0.4}',                           # No such place.
                      PLACE_ANSWER.replace("200 OK", "400 Bad Request"),
                      PLACE_ANSWER.replace('"latitude":48.85341', '"latitude":148.85341'),
                      PLACE_ANSWER.replace('"longitude":2.3488', '"longitude":-200.5'),
                      PLACE_ANSWER.replace('"name":"Paris"', '"name":""'),
                      PLACE_ANSWER.replace('"latitude":48.85341,', ""), ""):
            self.assertIsNone(self.read_place(wrong), wrong[:70])
        whole = PLACE_ANSWER.encode("utf-8")
        for cut in range(0, len(whole)):
            got = self.read_place(whole[:cut])
            self.assertTrue(got is None or got == (b"Paris", 488534, 23488), cut)

    def test_the_sky_and_the_degrees(self):
        sky = lambda code, day=1: self.lib.xo_weather_sky(code, day)
        CLEAR, NIGHT, PARTLY, CLOUDS, FOG, RAIN, SNOW, STORM = range(8)
        self.assertEqual([sky(0), sky(1), sky(2), sky(3), sky(45), sky(48)], [CLEAR, PARTLY, PARTLY, CLOUDS, FOG, FOG])
        self.assertEqual([sky(0, 0), sky(1, 0), sky(2, 0), sky(3, 0)], [NIGHT, NIGHT, NIGHT, CLOUDS])
        for code in (51, 53, 55, 56, 57, 61, 63, 65, 66, 67, 80, 81, 82):
            self.assertEqual(sky(code), RAIN, code)
        for code in (71, 73, 75, 77, 85, 86):
            self.assertEqual(sky(code), SNOW, code)
        for code in (95, 96, 99):
            self.assertEqual(sky(code), STORM, code)
        for code in range(100):                                         # Every code has its sky, among the eight.
            self.assertLess(sky(code), 8)
            self.assertLess(sky(code, 0), 8)
        fahrenheit = self.lib.xo_weather_fahrenheit
        self.assertEqual([fahrenheit(t) for t in (0, 100, 215, -400, -5, 1000, -178)], [320, 500, 707, -400, 311, 2120, 0])

    def test_the_words_only(self):
        for word in ("xo_netlog", "xo_sock", "float", "double", "u64"):                 # Pure: no network, no journal.
            self.assertNotIn(word, WEATHER)
        self.assertEqual(re.findall(r"#include (\S+)", WEATHER), ['"weather.h"'])
        self.assertIn('"kernel/weather.c"', BUILD)
        self.assertEqual(WEATHER.count("User-Agent: XenonOS\\r\\n"), 1)                # Says what asks, never who.


# ------------------------------------------------------------------------------ the weather's turn in the kernel
TURN_SOURCE = r'''
#include <stdio.h>
#include <string.h>
#include "weather.h"
#define XO_KEYBOARD_MAX 64u
#define XO_TEXT_WEATHER 7u
#define XO_ICON_ALERT 1u
#define XO_ICON_GLOBE 2u
#define XO_SOCK_MEMORY 4096u
#define XO_OWNER_KERNEL 0u
enum { XO_NET_NONE, XO_NET_FINDING, XO_NET_CONNECTING, XO_NET_OPEN, XO_NET_ENDED };
static struct { u32 uptime_ms, app_running, working, remote_until; } loop;
static struct { u32 open; } inet;
static struct { u32 unused; } socks;
static u8 *socks_memory;
static u8 pool[16];
static u32 heap_open = 1, heap_has = 1;
static void *xo_heap_take(u32 bytes, u32 owner) { (void)bytes; (void)owner; return heap_has ? pool : 0; }
static u32 xo_heap_is_open(void) { return heap_open; }
static void xo_socks_init(void *s, u8 *m) { (void)s; (void)m; printf("INIT\n"); }
static void xo_socks_switch(void *s, u32 on) { (void)s; if (!on) printf("SWITCHED OFF\n"); }
static u32 xo_socks_busy(void *s) { (void)s; return 0; }
static void socks_way(u32 on) { (void)on; }
static void entropy_take(u8 *out, u32 n) { memset(out, 0x5a, n); }
static u32 sock_state, sock_open_ok = 1, sock_sends = 1, piece = 100;
static const char *incoming = "";
static u32 incoming_left;
static u32 xo_sock_open(void *s, u32 owner, const char *host, u32 port, const u8 *random, u32 now) {
    (void)s; (void)now;
    if (!sock_open_ok) { printf("OPEN REFUSED\n"); return 0; }
    printf("OPEN %s %u owner %u random %u\n", host, port, owner, random[0] == 0x5a && random[15] == 0x5a);
    sock_state = XO_NET_FINDING;
    return 7;
}
static u32 xo_sock_state(void *s, u32 owner, u32 sock) { (void)s; return owner == 9u && sock == 7u ? sock_state : 99u; }
static u32 xo_sock_send(void *s, u32 owner, u32 sock, const u8 *data, u32 bytes) {
    (void)s; (void)owner; (void)sock;
    u32 line = 0;
    while (line < bytes && data[line] != '\r') ++line;
    printf("SEND %.*s (%u)\n", (int)line, (const char *)data, bytes);
    return sock_sends ? bytes : 0;
}
static u32 xo_sock_receive(void *s, u32 owner, u32 sock, u8 *out, u32 room) {
    (void)s; (void)owner; (void)sock;
    u32 n = incoming_left < piece ? incoming_left : piece;
    if (n > room) n = room;
    memcpy(out, incoming, n);
    incoming += n;
    incoming_left -= n;
    return n;
}
static void xo_sock_close(void *s, u32 owner, u32 sock, u32 now) { (void)s; (void)now; printf("CLOSE %u %u\n", owner, sock); sock_state = XO_NET_NONE; }
static void xo_netlog_line(const char *t) { printf("LOG %s\n", t); }
static void xo_shell_note(const char *t, u32 icon, u32 now) { (void)now; printf("NOTE %u %s\n", icon, t); }
static void xo_menu_set_weather(const char *p, u32 f) { printf("MENU [%s] %u\n", p, f); }
static u32 xo_menu_fahrenheit(void) { return 0; }
static char answer_text[XO_KEYBOARD_MAX + 1u];
static u32 answer_for = XO_TEXT_WEATHER;
static u32 xo_menu_answer(char *out, u32 room) { (void)room; strcpy(out, answer_text); return answer_for; }
static void settings_save(void) { printf("SAVE\n"); }
static void publish(void) { printf("PUBLISH\n"); }
@STATE@
@TURN@
static const char place_answer[] = @PLACE_ANSWER@;
static const char weather_answer[] = @WEATHER_ANSWER@;
static void turn(u32 ms) { loop.uptime_ms += ms; weather_turn(); }
static void ask(const char *typed) { strcpy(answer_text, typed); weather_asked(); }
/* The other side answers `text`, a piece a turn, then closes. */
static void served(const char *text) {
    sock_state = XO_NET_OPEN;
    turn(16);                                   /* The request. */
    incoming = text;
    incoming_left = (u32)strlen(text);
    while (incoming_left) turn(16);
    sock_state = XO_NET_ENDED;
    turn(16);
}
static void say(void) {
    printf("IS set %u [%s] %d %d typed [%s] known %u %d %u %u state %u tries %u\n", weather.set, weather.place, weather.latitude,
           weather.longitude, weather.typed, weather.known, weather.now.tenths, weather.now.code, weather.now.day, weather.state,
           weather.tries);
}
static void there(void) {                       /* A place known, as the settings give it at power-on. */
    weather.set = 1;
    strcpy(weather.place, "Paris");
    weather.latitude = 488534;
    weather.longitude = 23488;
}
int main(int argc, char **argv) {
    const char *what = argc > 1 ? argv[1] : "";
    loop.uptime_ms = 100000u;
    inet.open = 1;
    if (!strcmp(what, "place")) {
        ask("  Paris");
        say();
        turn(16);
        turn(16);
        sock_state = XO_NET_CONNECTING;
        turn(16);
        served(place_answer);
        say();
        turn(16);
        served(weather_answer);
        say();
        turn(1799000u);
        printf("-- half an hour\n");
        turn(2000u);
        served(weather_answer);
        say();
    } else if (!strcmp(what, "closed")) {       /* The Internet closed: nothing asked of anyone. */
        inet.open = 0;
        ask("Paris");
        strcpy(weather.typed, "Paris");
        for (u32 i = 0; i < 400u; ++i) turn(10000u);
        weather.typed[0] = 0;
        there();
        for (u32 i = 0; i < 400u; ++i) turn(10000u);
        say();
    } else if (!strcmp(what, "busy")) {         /* A program has the console; the kernel is at work; the memory lent. */
        there();
        loop.app_running = 1;
        for (u32 i = 0; i < 300u; ++i) turn(10000u);
        loop.app_running = 0;
        loop.working = 1;
        for (u32 i = 0; i < 300u; ++i) turn(10000u);
        loop.working = 0;
        heap_open = 0;
        for (u32 i = 0; i < 300u; ++i) turn(10000u);
        heap_open = 1;
        heap_has = 0;
        for (u32 i = 0; i < 300u; ++i) turn(10000u);
        heap_has = 1;
        printf("-- free\n");
        turn(16);
        say();
    } else if (!strcmp(what, "no place")) {     /* No place: never anything. */
        for (u32 i = 0; i < 1000u; ++i) turn(60000u);
        say();
    } else if (!strcmp(what, "silent")) {       /* The service not found, three times: given up, said. */
        ask("Paris");
        for (u32 k = 0; k < 3u; ++k) {
            turn(16);
            sock_state = XO_NET_ENDED;
            turn(16);
            turn(2900u);
            printf("-- 3 s\n");
            turn(200u);
        }
        for (u32 i = 0; i < 100u; ++i) turn(10000u);
        say();
    } else if (!strcmp(what, "weather silent")) {   /* The weather: tried again two minutes later, never a note. */
        there();
        turn(16);
        sock_state = XO_NET_ENDED;
        turn(16);
        turn(119000u);
        printf("-- 2 min\n");
        turn(1100u);
        sock_open_ok = 0;
        sock_state = XO_NET_ENDED;
        turn(16);
        turn(121000u);
        sock_open_ok = 1;
        turn(121000u);
        say();
    } else if (!strcmp(what, "slow")) {         /* Fifteen seconds to connect, fifteen to answer. */
        there();
        turn(16);
        turn(14900u);
        printf("-- 15 s\n");
        turn(200u);
        turn(121000u);
        sock_state = XO_NET_OPEN;
        turn(16);
        incoming = "HTTP/1.1 200 OK\r\n";
        incoming_left = 17;
        turn(16);
        turn(14900u);
        printf("-- 15 s\n");
        turn(200u);
        say();
    } else if (!strcmp(what, "unsent")) {
        there();
        turn(16);
        sock_state = XO_NET_OPEN;
        sock_sends = 0;
        turn(16);
        say();
    } else if (!strcmp(what, "not found")) {    /* No such place: said, the place of before kept. */
        there();
        weather.known = 1;
        weather.known_at = loop.uptime_ms;
        ask("Qwrtzp");
        turn(16);
        served("HTTP/1.1 200 OK\r\n\r\n{\"generationtime_ms\":0.4}");
        say();
        turn(16);
    } else if (!strcmp(what, "garbled")) {
        there();
        turn(16);
        served("HTTP/1.1 503 Service Unavailable\r\n\r\nlater");
        say();
        turn(119000u);
        printf("-- 2 min\n");
        turn(1100u);
    } else if (!strcmp(what, "too much")) {     /* More than the answer's room: read to its end, nothing past it. */
        static char much[6001];
        memset(much, 'x', 6000);
        memcpy(much, "HTTP/1.1 200 OK\r\n\r\n", 19);
        there();
        piece = 700;
        turn(16);
        sock_state = XO_NET_OPEN;
        turn(16);
        incoming = much;
        incoming_left = 6000;
        for (u32 i = 0; i < 6u && weather.state; ++i) turn(16);
        say();
        printf("GOT %u left %u\n", weather.got, incoming_left);
    } else if (!strcmp(what, "none")) {         /* Nothing typed: no place any more, a lookup under way let go. */
        there();
        turn(16);
        ask("   ");
        say();
        for (u32 i = 0; i < 400u; ++i) turn(10000u);
    } else if (!strcmp(what, "remote")) {       /* A press sent by the PC: the place is the user's to say. */
        loop.remote_until = 1;
        ask("Paris");
        ask("");
        say();
        turn(16);
    } else if (!strcmp(what, "other")) {        /* Another question's answer: not taken for a place. */
        answer_for = 3;
        ask("Paris");
        say();
    } else if (!strcmp(what, "long")) {         /* More letters than a place has: the first forty. */
        ask("abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz");
        say();
        turn(16);
        sock_state = XO_NET_OPEN;
        turn(16);
    }
    return 0;
}
'''


def c_text(text):
    """A C string of the text's UTF-8 bytes, every one written as a number."""
    return '"' + "".join("\\%03o" % b for b in text.encode("utf-8")) + '"'


def turn_program(name, change=None):
    """The kernel's own weather (its state and its turn, as kernel/main.c has them) against stand-ins."""
    state = MAIN[MAIN.index("#define WEATHER_OWNER 9u"):MAIN.index("} weather;") + len("} weather;")]
    turn = MAIN[MAIN.index("static void weather_fail(const char *why) {"):MAIN.index("/* R\xe9glages › Personnalisation › Oublier")]
    if change:
        assert turn.count(change[0]) == 1, change[0]
        turn = turn.replace(change[0], change[1])
    source = (TURN_SOURCE.replace("@STATE@", state).replace("@TURN@", turn)
              .replace("@PLACE_ANSWER@", c_text(PLACE_ANSWER)).replace("@WEATHER_ANSWER@", c_text(WEATHER_ANSWER)))
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    path = out / (name + ".c")
    path.write_text(source, encoding="utf-8", newline=NL)
    exe = out / (name + ".exe")
    built = subprocess.run([find_zig(), "cc", "-std=c11", "-O1", "-w", "-I", str(ROOT / "include"), str(path),
                            str(ROOT / "kernel/weather.c"), "-o", str(exe)], capture_output=True, text=True)
    assert built.returncode == 0, built.stderr[-3000:]
    return exe


def told(exe, what):
    done = subprocess.run([str(exe), what], capture_output=True, timeout=60)
    assert done.returncode == 0, (what, done.returncode)
    return done.stdout.decode("latin-1").replace(CR, "").split(NL)[:-1]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class WeatherTurnTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.exe = turn_program("v1780_weather")

    def told(self, what):
        return told(self.exe, what)

    def test_a_place_then_its_weather_then_every_half_hour(self):
        self.assertEqual(self.told("place"), [
            "NOTE 2 Recherche du lieu...",
            "IS set 0 [] 0 0 typed [Paris] known 0 0 0 0 state 0 tries 0",              # The spaces before it left out.
            "INIT",
            "OPEN geocoding-api.open-meteo.com 80 owner 9 random 1",
            "SEND GET /v1/search?name=Paris&count=1&language=fr&format=json HTTP/1.0 (146)",
            "CLOSE 9 7",
            "MENU [Paris] 0",
            "SAVE",                                                                     # Kept with the settings.
            "LOG METEO : LIEU TROUVE",
            "PUBLISH",
            "IS set 1 [Paris] 488534 23488 typed [] known 0 0 0 0 state 0 tries 0",
            "OPEN api.open-meteo.com 80 owner 9 random 1",
            "SEND GET /v1/forecast?latitude=48.8534&longitude=2.3488&current_weather=true HTTP/1.0 (150)",
            "CLOSE 9 7",
            "LOG METEO : LUE",
            "IS set 1 [Paris] 488534 23488 typed [] known 1 64 61 0 state 0 tries 0",
            "-- half an hour",                                                          # Nothing asked before it,
            "OPEN api.open-meteo.com 80 owner 9 random 1",                              # one lookup after.
            "SEND GET /v1/forecast?latitude=48.8534&longitude=2.3488&current_weather=true HTTP/1.0 (150)",
            "CLOSE 9 7",
            "LOG METEO : LUE",
            "IS set 1 [Paris] 488534 23488 typed [] known 1 64 61 0 state 0 tries 0"])

    def test_nothing_asked_when_it_may_not_be(self):
        self.assertEqual(self.told("closed"), ["NOTE 1 M\xe9t\xe9o : Internet est ferm\xe9",
                                                "IS set 1 [Paris] 488534 23488 typed [] known 0 0 0 0 state 0 tries 0"])
        self.assertEqual(self.told("busy"), ["-- free", "INIT", "OPEN api.open-meteo.com 80 owner 9 random 1",
                                              "IS set 1 [Paris] 488534 23488 typed [] known 0 0 0 0 state 1 tries 0"])
        self.assertEqual(self.told("no place"), ["IS set 0 [] 0 0 typed [] known 0 0 0 0 state 0 tries 0"])
        self.assertEqual(self.told("remote"), ["LOG METEO : REFUSE (APPUI VENU DU PC)", "LOG METEO : REFUSE (APPUI VENU DU PC)",
                                                "IS set 0 [] 0 0 typed [] known 0 0 0 0 state 0 tries 0"])
        self.assertEqual(self.told("other"), ["IS set 0 [] 0 0 typed [] known 0 0 0 0 state 0 tries 0"])

    def test_a_service_that_does_not_answer(self):
        tried = ["OPEN geocoding-api.open-meteo.com 80 owner 9 random 1", "CLOSE 9 7", "LOG METEO : PAS DE CONNEXION AU SERVICE"]
        self.assertEqual(self.told("silent"), ["NOTE 2 Recherche du lieu...", "INIT"] + tried + ["-- 3 s"] + tried + ["-- 3 s"]
                         + tried + ["NOTE 1 M\xe9t\xe9o : pas de r\xe9ponse", "-- 3 s",
                                    "IS set 0 [] 0 0 typed [] known 0 0 0 0 state 0 tries 0"])    # Given up: asked no more.
        self.assertEqual(self.told("weather silent"), [
            "INIT", "OPEN api.open-meteo.com 80 owner 9 random 1", "CLOSE 9 7", "LOG METEO : PAS DE CONNEXION AU SERVICE",
            "-- 2 min", "OPEN api.open-meteo.com 80 owner 9 random 1", "CLOSE 9 7", "LOG METEO : PAS DE CONNEXION AU SERVICE",
            "OPEN REFUSED", "OPEN api.open-meteo.com 80 owner 9 random 1",              # No connection to have: later too.
            "IS set 1 [Paris] 488534 23488 typed [] known 0 0 0 0 state 1 tries 3"])
        self.assertEqual(self.told("slow"), [
            "INIT", "OPEN api.open-meteo.com 80 owner 9 random 1", "-- 15 s", "CLOSE 9 7", "LOG METEO : PAS DE CONNEXION AU SERVICE",
            "OPEN api.open-meteo.com 80 owner 9 random 1",
            "SEND GET /v1/forecast?latitude=48.8534&longitude=2.3488&current_weather=true HTTP/1.0 (150)",
            "-- 15 s", "CLOSE 9 7", "LOG METEO : REPONSE TROP LENTE",
            "IS set 1 [Paris] 488534 23488 typed [] known 0 0 0 0 state 0 tries 2"])
        self.assertEqual(self.told("unsent")[-3:], ["CLOSE 9 7", "LOG METEO : DEMANDE NON ENVOYEE",
                                                    "IS set 1 [Paris] 488534 23488 typed [] known 0 0 0 0 state 0 tries 1"])

    def test_an_answer_that_says_nothing(self):
        self.assertEqual(self.told("not found"), [
            "NOTE 2 Recherche du lieu...", "INIT", "OPEN geocoding-api.open-meteo.com 80 owner 9 random 1",
            "SEND GET /v1/search?name=Qwrtzp&count=1&language=fr&format=json HTTP/1.0 (147)", "CLOSE 9 7",
            "LOG METEO : LIEU INTROUVABLE", "NOTE 1 M\xe9t\xe9o : lieu introuvable", "PUBLISH",
            "IS set 1 [Paris] 488534 23488 typed [] known 1 0 0 0 state 0 tries 0"])    # The place of before: kept, not asked again.
        self.assertEqual(self.told("garbled"), [
            "INIT", "OPEN api.open-meteo.com 80 owner 9 random 1",
            "SEND GET /v1/forecast?latitude=48.8534&longitude=2.3488&current_weather=true HTTP/1.0 (150)", "CLOSE 9 7",
            "LOG METEO : REPONSE NON COMPRISE", "IS set 1 [Paris] 488534 23488 typed [] known 0 0 0 0 state 0 tries 1",
            "-- 2 min", "OPEN api.open-meteo.com 80 owner 9 random 1"])
        much = self.told("too much")
        self.assertEqual(much[-4:], ["CLOSE 9 7", "LOG METEO : REPONSE NON COMPRISE",
                                     "IS set 1 [Paris] 488534 23488 typed [] known 0 0 0 0 state 0 tries 1",
                                     "GOT 2048 left 3952"])                             # The room and no more.

    def test_no_place_any_more_and_a_long_one(self):
        self.assertEqual(self.told("none"), ["INIT", "OPEN api.open-meteo.com 80 owner 9 random 1", "CLOSE 9 7", "MENU [] 0", "SAVE",
                                              "LOG METEO : PLUS DE LIEU",
                                              "IS set 0 [] 488534 23488 typed [] known 0 0 0 0 state 0 tries 0"])
        long_one = self.told("long")
        self.assertIn("typed [abcdefghijklmnopqrstuvwxyzabcdefghijklmn] ", long_one[1])
        self.assertIn("SEND GET /v1/search?name=abcdefghijklmnopqrstuvwxyzabcdefghijklmn&count=1", long_one[-1])

    def test_the_journal_never_says_where(self):
        for what in ("place", "closed", "busy", "silent", "weather silent", "slow", "unsent", "not found", "garbled", "too much",
                     "none", "remote", "other", "long"):
            for line in self.told(what):
                if line.startswith("LOG "):
                    self.assertRegex(line, r"^LOG (METEO : [A-Z ()]+)$", what)          # Its own words: no place, no number.
        block = MAIN[MAIN.index("static void weather_fail(const char *why) {"):MAIN.index("static void recents_forget(void) {")]
        said = re.findall(r"xo_netlog_line\(([^;]*)\);", block)
        self.assertEqual(len(said), 7)
        for words in said:
            self.assertTrue(words == "why" or re.fullmatch(r'"METEO : [A-Z ()]+"', words), words)
        self.assertEqual(sorted(set(re.findall(r'weather_fail\(("[^"]*")\)', block))),
                         ['"METEO : DEMANDE NON ENVOYEE"', '"METEO : PAS DE CONNEXION AU SERVICE"', '"METEO : REPONSE TROP LENTE"'])

    def test_a_rule_taken_out_is_noticed(self):
        for name, what, change in (
                ("internet", "closed", ("!what || !inet.open || ", "!what || ")),
                ("program", "busy", ("|| loop.app_running ", "")),
                ("work", "busy", ("|| loop.working ", "")),
                ("remote", "remote", ("if (loop.remote_until) {", "if (0) {")),
                ("closed_asked", "closed", ("if (!inet.open) {", "if (0) {")),
                ("again", "weather silent", ("WEATHER_AGAIN_MS)) return;", "0u)) return;")),
                ("half_hour", "place", (">= WEATHER_EVERY_MS", ">= 60000u")),
                ("given_up", "silent", ("weather.tries >= 3u", "weather.tries >= 99u")),
                ("slow", "slow", ("else if (loop.uptime_ms - weather.since > WEATHER_WAIT_MS) weather_fail", "else if (0) weather_fail")),
                ("kept", "place", ("        settings_save();" + NL + '        xo_netlog_line("METEO : LIEU TROUVE");',
                                   '        xo_netlog_line("METEO : LIEU TROUVE");'))):
            with self.subTest(name):
                self.assertNotEqual(told(turn_program("v1780_weather_" + name, change), what), self.told(what))


# ------------------------------------------------------------------------------------------------------ Réglages
@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class MenuTests(Base):
    def setUp(self):
        super().setUp()
        self.lib.xo_menu_set_sounds(1, 1, 0)
        self.lib.xo_menu_set_weather(b"", 0)

    def tearDown(self):
        self.lib.xo_menu_set_sounds(1, 1, 0)
        self.lib.xo_menu_set_weather(b"", 0)
        self.lib.xo_theme_use(None)

    def open_group(self, card):
        self.section(5)
        for _ in range(card):
            self.press(RIGHT)
        self.press(A)
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_GROUP"))

    def row(self, text):
        for _ in range(8):
            if any(l.startswith("> " + text) for l in self.lines()):
                return
            self.press(DOWN)
        self.fail(text)

    def chosen(self):
        return [l[2:] for l in self.lines() if l.startswith("> ")][0]

    def view(self):
        return View.from_address(self.lib.xo_view_now())

    def test_the_sub_menu_son(self):
        self.assertEqual(self.lib.xo_menu_entry_label(5, 5), b"Son")
        self.open_group(5)
        self.assertEqual(self.lines()[0], "SON")
        self.assertEqual(self.rows(), ["SONS DU MENU : DOUX", "SON DU DEMARRAGE : OUI", "TITRES DES CD (INTERNET) : OUI"])   # V1.80.0.
        v = self.view()
        self.assertEqual((v.title, v.place), (b"Son", "Les sons de l'interface. Gauche et droite : changer.".encode("latin-1")))
        self.assertEqual([(v.row[i].label, v.row[i].detail) for i in range(v.rows)],
                         [(b"Sons du menu", b"Doux"), ("Son du d\xe9marrage".encode("latin-1"), b"Oui"),
                          (b"Titres des CD (Internet)", b"Oui")])
        settings = ACTION("XO_ACTION_SETTINGS")                         # Each change: kept by the caller.
        heard = []
        for buttons in (RIGHT, RIGHT, RIGHT, LEFT, A, A):
            self.assertEqual(self.press(buttons), settings)
            heard.append((self.lib.xo_menu_sounds(), self.chosen()))
        self.assertEqual(heard, [(2, "SONS DU MENU : FORTS"), (0, "SONS DU MENU : NON"), (1, "SONS DU MENU : DOUX"),
                                 (0, "SONS DU MENU : NON"), (1, "SONS DU MENU : DOUX"), (2, "SONS DU MENU : FORTS")])
        self.press(DOWN)
        self.assertEqual((self.press(A), self.lib.xo_menu_boot_sound(), self.chosen()), (settings, 0, "SON DU DEMARRAGE : NON"))
        self.assertEqual((self.press(LEFT), self.lib.xo_menu_boot_sound()), (settings, 1))
        self.lib.xo_menu_set_sounds(7, 5, 3)                            # A file that says anything: soft, yes, yes.
        self.assertEqual((self.lib.xo_menu_sounds(), self.lib.xo_menu_boot_sound(), self.lib.xo_menu_bare_bar()), (1, 1, 1))
        self.lib.xo_menu_set_sounds(0, 0, 0)
        self.assertEqual((self.lib.xo_menu_sounds(), self.lib.xo_menu_boot_sound(), self.lib.xo_menu_bare_bar()), (0, 0, 0))

    def test_the_small_options_of_personnalisation(self):
        self.open_group(2)
        self.row("MESURES DANS LA BARRE DU HAUT")
        self.assertEqual(self.chosen(), "MESURES DANS LA BARRE DU HAUT : OUI")
        self.assertEqual((self.press(A), self.lib.xo_menu_bare_bar()), (ACTION("XO_ACTION_SETTINGS"), 1))
        self.assertEqual(self.chosen(), "MESURES DANS LA BARRE DU HAUT : NON")
        self.assertEqual((self.press(RIGHT), self.lib.xo_menu_bare_bar()), (ACTION("XO_ACTION_SETTINGS"), 0))
        self.row("OUBLIER CE QUI A ETE LANCE")
        self.assertEqual(self.press(RIGHT), 0)                          # Not a setting: A alone.
        self.assertEqual(self.press(A), ACTION("XO_ACTION_FORGET_RECENTS"))
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_GROUP"))
        v = self.view()
        self.assertEqual(v.row[v.rows - 2].label, "Oublier \xab Reprendre \xbb".encode("latin-1"))
        self.assertEqual(v.row[v.rows - 1].label, "Fichiers syst\xe8me".encode("latin-1"))         # V1.86.0.

    def test_the_degrees_and_whose_data(self):
        self.open_group(3)
        note = "METEO : OPEN-METEO (CC BY 4.0). SEUL LE LIEU LUI EST ENVOYE."
        said = "M\xe9t\xe9o : donn\xe9" "es d'Open-Meteo (open-meteo.com, CC BY 4.0). Seul le lieu lui est envoy\xe9.".encode("latin-1")
        seen = []
        for _ in range(5):
            v = self.view()
            seen.append((self.chosen().split(" : ")[0], note in self.lines(), said in [v.line[i].text for i in range(v.lines)]))
            self.press(DOWN)
        self.assertEqual(seen, [("LANGUE DE L'INTERFACE", False, False), ("FUSEAU HORAIRE", False, False),
                                ("LANGUE DU CLAVIER", False, False), ("LIEU DE LA METEO", True, True), ("DEGRES", True, True)])
        self.row("DEGRES")
        self.assertEqual((self.press(A), self.lib.xo_menu_fahrenheit(), self.chosen()), (ACTION("XO_ACTION_SETTINGS"), 1, "DEGRES : FAHRENHEIT"))
        v = self.view()
        self.assertEqual((v.row[4].label, v.row[4].detail), ("Temp\xe9rature en".encode("latin-1"), b"\xb0F"))
        self.assertEqual((self.press(LEFT), self.lib.xo_menu_fahrenheit(), self.chosen()), (ACTION("XO_ACTION_SETTINGS"), 0, "DEGRES : CELSIUS"))

    def test_the_place_typed(self):
        self.open_group(3)
        self.row("LIEU DE LA METEO")
        self.assertEqual(self.chosen(), "LIEU DE LA METEO : AUCUN")
        self.assertEqual(self.press(RIGHT), 0)
        self.assertEqual(self.press(A), 0)
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_text_for(), self.lib.xo_menu_private()),
                         (SCREEN("XO_MENU_ASK_TEXT"), TEXT_WEATHER, 1))             # Where the user is: never read from the PC.
        for ch in "Quimper":
            self.lib.xo_keyboard_type(ord(ch))
        self.assertEqual(self.press(START), ACTION("XO_ACTION_WEATHER_PLACE"))
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_GROUP"))
        out = ctypes.create_string_buffer(80)
        self.assertEqual((self.lib.xo_menu_answer(out, 80), out.value), (TEXT_WEATHER, b"Quimper"))
        self.assertEqual((self.lib.xo_menu_answer(out, 80), out.value), (0, b""))   # Once.
        self.assertEqual(self.chosen(), "LIEU DE LA METEO : AUCUN")                 # Until the caller has found it:
        self.lib.xo_menu_set_weather(b"Quimper", 0)                                 # (shown at once: no press needed)
        self.assertEqual(self.chosen(), "LIEU DE LA METEO : CHOISI")                # the text screen never says where,
        self.assertFalse(any("QUIMPER" in l for l in self.lines()))
        v = self.view()
        self.assertEqual((v.row[3].label, v.row[3].detail), ("Lieu de la m\xe9t\xe9o".encode("latin-1"), b"Quimper"))  # the user's screen does.
        self.press(A)                                                               # Asked again: what it is, to change.
        self.assertEqual(self.lib.xo_menu_screen(), SCREEN("XO_MENU_ASK_TEXT"))
        self.assertEqual(self.press(B), 0)                                          # B: nothing changes, nothing to take.
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_answer(out, 80)), (SCREEN("XO_MENU_GROUP"), 0))
        self.lib.xo_menu_set_weather(b"x" * 60, 1)                                  # A name longer than its room: cut, ended.
        self.assertEqual(self.view().row[3].detail, b"x" * 31)

    def test_lb_and_rb_from_a_sub_menu_to_the_next(self):
        names = ["RESEAU", "AFFICHAGE", "PERSONNALISATION", "LANGUE ET REGION", "MANETTE, CLAVIER ET SOURIS", "SON"]
        self.open_group(0)
        self.press(DOWN)
        seen = []
        for _ in range(7):
            self.assertEqual(self.press(RB), 0)
            seen.append(self.lines()[0])
            self.assertTrue(self.lines()[1].startswith("> "))                       # Its first row.
        self.assertEqual(seen, names[1:] + names[:2])                               # Round.
        seen = []
        for _ in range(3):
            self.press(LB)
            seen.append(self.lines()[0])
        self.assertEqual(seen, ["RESEAU", "SON", "MANETTE, CLAVIER ET SOURIS"])
        self.assertEqual(self.press(B), 0)                                          # Back on the card of the one left.
        self.assertEqual((self.lib.xo_menu_screen(), self.lib.xo_menu_section(), self.lib.xo_menu_selection()), (0, 5, 4))
        self.assertIn("> MANETTE, CLAVIER ET SOURIS", self.lines())
        # The network drive's page is Réseau's own: LB and RB change nothing there.
        self.section(4)
        self.open_group(0)
        self.row("LECTEUR RESEAU (NAS)")
        self.press(A)
        title = self.lines()[0]
        self.assertNotIn(title, names)
        for buttons in (RB, LB):
            self.press(buttons)
            self.assertEqual(self.lines()[0], title)
        self.press(B)
        self.assertEqual(self.lines()[0], "RESEAU")

    def test_what_was_pressed_for_the_sounds(self):
        from native_video import PadState
        self.section(5)
        seen = []
        for buttons in (RIGHT, A, DOWN, RB, B, 0):
            state = PadState(1, buttons, 0, 0, 0, 0, 0, 0)
            self.lib.xo_menu_input(ctypes.byref(state))
            seen.append(self.lib.xo_menu_pressed())
            self.lib.xo_menu_input(ctypes.byref(state))                             # Held: not pressed again.
            seen.append(self.lib.xo_menu_pressed())
            state.buttons = 0
            self.lib.xo_menu_input(ctypes.byref(state))
        self.assertEqual(seen, [RIGHT, 0, A, 0, DOWN, 0, RB, 0, B, 0, 0, 0])

    def test_the_tabs_of_the_layout_arc(self):
        self.open_group(1)
        self.assertEqual(self.view().tabs, 0)                                       # Classique: none.
        self.press(B)
        t = ctypes.create_string_buffer(256)
        self.lib.xo_theme_read(ARC, len(ARC), t)
        self.lib.xo_theme_use(t)
        self.press(A)
        v = self.view()
        tabs = [v.tab[k].label for k in range(v.tabs)]
        self.assertEqual(tabs, ["R\xe9seau".encode("latin-1"), b"Affichage", b"Personnalisation", "Langue et r\xe9gion".encode("latin-1"),
                                b"Manette", b"Son"])
        self.assertEqual([v.tab[k].flags for k in range(v.tabs)], [0, CHOSEN, 0, 0, 0, 0])
        self.assertIn(b"Sous-menu", [v.key[k].label for k in range(v.keys)])
        self.press(RB)
        v = self.view()
        self.assertEqual(([v.tab[k].flags for k in range(v.tabs)], v.title), ([0, 0, CHOSEN, 0, 0, 0], b"Personnalisation"))
        self.press(B)
        self.assertEqual(self.lib.xo_menu_selection(), 2)
        self.press(LEFT)
        self.press(LEFT)
        self.press(A)                                                               # Réseau, then its network drive:
        self.row("LECTEUR RESEAU (NAS)")
        self.press(A)
        v = self.view()
        self.assertEqual([v.tab[k].flags for k in range(v.tabs)], [CHOSEN, 0, 0, 0, 0, 0])      # under Réseau's tab,
        self.assertNotIn(b"Sous-menu", [v.key[k].label for k in range(v.keys)])                 # which LB and RB do not leave.


# -------------------------------------------------------------------------------------------------------- drawn
@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class BarTests(FaceTests):
    def bar(self, **said):
        s = Status(b"21:30", b"V1.78.0", "mer. 16 d\xe9c.".encode("latin-1"), 1, 54, 12, 23, 0, b"", 0, 0, 0)
        for name, value in said.items():
            setattr(s, name, value)
        ctypes.memset(self.k.buf, 0, ctypes.sizeof(self.k.buf))
        self.lib.xo_shell_face(self.k.canvas, 900000, 0, ctypes.byref(s), 0)
        buf = self.k.buf
        return [tuple(buf[i] for i in self.index[y]) for y in range(H_BAR)], bytes(buf)

    def lit(self, rows):
        return sum(1 for row in rows for w in row if w)

    def test_the_weather_beside_the_date(self):
        for name, data in (("Classique", None), ("Arc", ARC)):
            with self.subTest(name):
                self.use(data)
                self.section(0)
                none, whole_none = self.bar()
                rain, whole_rain = self.bar(sky=6, outside=64)
                self.assertNotEqual(none, rain)
                self.assertGreater(self.lit(rain), self.lit(none))                  # A sky and its degrees more.
                rows = [y for y in range(H_BAR) if none[y] != rain[y]]
                self.assertTrue(28 <= rows[0] and rows[-1] < 64, (rows[0], rows[-1]))       # In the bar, nowhere else:
                self.assertEqual(self.face_below(whole_none), self.face_below(whole_rain))
                self.assertTrue(any(self.face_below(whole_rain)))                   # (the face is there, under it).
                self.assertEqual(self.bar(sky=6, outside=65)[0], self.bar(sky=6, outside=74)[0])     # 7 degrees both,
                self.assertNotEqual(self.bar(sky=6, outside=64)[0], self.bar(sky=6, outside=65)[0])  # 6 and 7.
                self.assertEqual(self.bar(sky=6, outside=-4)[0], self.bar(sky=6, outside=0)[0])      # 0, without a sign;
                self.assertNotEqual(self.bar(sky=6, outside=-36)[0], self.bar(sky=6, outside=36)[0])  # -4 and 4.
                self.assertNotEqual(self.bar(sky=6, outside=440, fahrenheit=1)[0], self.bar(sky=6, outside=440)[0])
                skies = [self.bar(sky=k, outside=64)[0] for k in range(1, 9)]
                self.assertEqual(len(set(map(str, skies))), 8)                      # Eight skies, eight pictograms.
                self.assertEqual(self.bar(sky=9, outside=64)[0], none)              # No such sky: nothing.

    def face_below(self, whole):
        words = struct.unpack("<%dI" % (len(whole) // 4), whole)
        return [words[i] for y in range(96, 720, 5) for i in self.index[y]]

    def test_the_bar_without_its_measures(self):
        for name, data in (("Classique", None), ("Arc", ARC)):
            with self.subTest(name):
                self.use(data)
                self.section(0)
                full, _ = self.bar()
                bare, _ = self.bar(bare=1)
                self.assertLess(self.lit(bare), self.lit(full))                     # No heat, no load, no memory;
                self.assertEqual(bare, self.bar(bare=1, load=77, memory=3, degrees=60)[0])
                hot, _ = self.bar(bare=1, degrees=85)
                self.assertGreater(self.lit(hot), self.lit(bare))                   # a console too hot is still said.
                self.assertEqual(self.bar(bare=1, degrees=79)[0], bare)


H_BAR = 96


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class PanelTests(FaceTests):
    def setUp(self):
        self.room = (ctypes.c_uint32 * (48 * 200 * 128))()
        self.lib.xo_shell_reset()
        self.lib.xo_shell_art_room(self.room, len(self.room))
        self.use(ARC)
        self.section(0)
        self.draw(700000, 0, 0)                                         # The menu was there first: its cards' pictures, their size.

    def tearDown(self):
        self.lib.xo_shell_art_room(None, 0)
        super().tearDown()

    def drawn(self, p, **said):
        config = Config(0x1e000000, 1280, 720, 1280, 1280 * 736 * 4)
        buf = (ctypes.c_uint32 * (config.bytes // 4))()
        ground = (200 << 8) | (180 << 16) | (90 << 24)
        for i in range(len(buf)):
            buf[i] = ground
        canvas = ctypes.create_string_buffer(4096)
        self.assertEqual(self.lib.xo_canvas_begin(canvas, ctypes.byref(config), buf), 0)
        s = Status()
        s.clock, s.version, s.date, s.wifi, s.degrees, s.load, s.memory = b"21:30", b"V1.78.0", b"mer. 16", 1, 61, 12, 23
        for name, value in said.items():
            setattr(s, name, value)
        self.lib.xo_shell_panel(canvas, ctypes.byref(s), ctypes.byref(p))

        def at(x, y):
            w = buf[reference_index(x, y, config.pitch)]
            return (w >> 8) & 255, (w >> 16) & 255, (w >> 24) & 255
        return at

    def player(self, chosen=0):
        return panel("music", "Lecteur audio", "PULSAR.XOA", [("Reprendre le lecteur", "play"), ("Pause ou reprise", "pause"),
                                                              ("Morceau suivant", "next"), ("Morceau pr\xe9c\xe9dent", "previous"),
                                                              ("Garder ouvert, revenir au menu", "home"), ("Arr\xeater le lecteur", "power")],
                     chosen)

    def test_a_sheet_at_the_right_over_what_was_there(self):
        at = self.drawn(self.player())
        for y in range(0, 720, 9):
            for x in (20, 300, 640, 860):                               # What was there: darker, still there.
                r, g, b = at(x, y)
                self.assertTrue(90 < r < 200 and g > b, (x, y, r, g, b))
            self.assertEqual(at(20, y), at(640, y))
        dark = sum(1 for y in range(0, 720, 3) for x in range(876, 1280, 3) if sum(at(x, y)) < 160)
        self.assertGreater(dark * 100, (720 // 3) * (404 // 3 + 1) * 55)                # The sheet: 408 wide, all the height.
        self.assertNotEqual(at(20, 300), at(1000, 700))
        bright = [(x, y) for y in range(0, 720, 2) for x in range(876, 1280, 2) if min(at(x, y)) > 215]
        self.assertGreater(len(bright), 300)                            # Words on it,
        self.assertLess(min(y for _, y in bright), 80)                  # from its top (XenonOS, the hour)
        self.assertGreater(max(y for _, y in bright), 640)              # to its foot (the keys).

    def test_the_choice_and_the_console_s_measures(self):
        first, second = self.drawn(self.player(0)), self.drawn(self.player(1))
        rows = [y for y in range(0, 720) if any(first(x, y) != second(x, y) for x in range(880, 1280, 4))]
        self.assertTrue(rows and rows[-1] - rows[0] < 100 and 200 < rows[0] < 320, rows[:1] + rows[-1:])   # Two rows, one below the other.
        cool, hot = self.drawn(self.player(), degrees=40), self.drawn(self.player(), degrees=92)
        gauge = [y for y in range(0, 720) if any(cool(x, y) != hot(x, y) for x in range(880, 1280, 2))]
        self.assertTrue(gauge and 480 < gauge[0] and gauge[-1] < 640, gauge[:1] + gauge[-1:])   # Under the choices, over the keys.
        low, high = self.drawn(self.player(), memory=5), self.drawn(self.player(), memory=95)
        self.assertTrue(any(low(x, y) != high(x, y) for y in range(gauge[-1], 660) for x in range(880, 1280, 2)))
        self.assertEqual([low(x, y) for y in range(0, 470, 3) for x in range(880, 1280, 3)],
                         [high(x, y) for y in range(0, 470, 3) for x in range(880, 1280, 3)])

    def test_what_is_open_has_its_picture(self):
        with_picture = self.drawn(self.player())
        self.lib.xo_shell_art_room(None, 0)                             # No room for pictures: a plain card, the same place.
        self.lib.xo_shell_reset()
        plain = self.drawn(self.player())
        box = [(x, y) for y in range(100, 240) for x in range(880, 1280, 2) if with_picture(x, y) != plain(x, y)]
        self.assertTrue(box)
        xs, ys = [x for x, _ in box], [y for _, y in box]
        self.assertTrue(max(xs) - min(xs) <= 96 and max(ys) - min(ys) <= 54, (min(xs), max(xs), min(ys), max(ys)))
        other = self.drawn(panel("video", "Lecteur vid\xe9o", "CINEMA.XOA", [("Reprendre", "play"), ("Arr\xeater", "power")]))
        self.assertNotEqual([other(x, y) for x, y in box[::7]], [plain(x, y) for x, y in box[::7]])

    def test_elsewhere_the_panel_of_before(self):
        arc = self.drawn(self.player())
        self.lib.xo_theme_use(None)
        classic = self.drawn(self.player())
        self.assertNotEqual([arc(x, 360) for x in range(0, 1280, 8)], [classic(x, 360) for x in range(0, 1280, 8)])
        self.assertIn("u32 sheet = xo_theme_value(XO_THEME_LAYOUT) == 3u;", function(SHELL, "void xo_shell_panel("))
        self.assertIn("arc_panel(c, &f, s, p);", function(SHELL, "void xo_shell_panel("))


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class PageTests(FaceTests):
    """A sub-menu's page in the layout "arc": its tabs down the left, drawn."""
    def page(self, card, now):
        self.section(5)
        for _ in range(card):
            self.press(RIGHT)
        self.press(A)
        self.draw(now, 0, 0)
        buf = self.k.buf
        return [tuple(buf[i] for i in self.index[y]) for y in range(720)]

    def test_the_tabs_down_the_left(self):
        self.use(ARC)
        one = self.page(1, 800000)
        two = self.page(2, 802000)
        left = slice(96 // 4, 300 // 4)
        rows = [y for y in range(180, 600) if any(one[y][left])]
        self.assertGreater(len(rows), 100)                              # Six names, one under the other.
        changed = [y for y in range(180, 600) if one[y][left] != two[y][left]]
        self.assertTrue(changed and changed[-1] - changed[0] < 140, changed[:1] + changed[-1:])   # The tab shown: the next one down.
        self.use(None)
        classic = self.page(1, 804000)
        self.assertNotEqual([r[left] for r in classic[180:600]], [r[left] for r in one[180:600]])


# ------------------------------------------------------------------------------------------------- the kernel's
class SourceTests(unittest.TestCase):
    def test_kept_in_version_13(self):
        self.assertIn("#define SETTINGS_NEW (SETTINGS_BYTES + 5u + 8u + XO_WEATHER_PLACE_BYTES)", MAIN)
        load = function(MAIN, "static void settings_load(void) {")
        save = function(MAIN, "static void settings_write(u32 quiet) {")
        self.assertIn("u8 data[SETTINGS_LAST + 1u] = {0};", load)              # V1.80.0: one more.
        self.assertIn("if (data[4] >= 13u) {", load)                    # An older file: the sounds on, no place.
        self.assertIn("xo_menu_set_sounds(more[0], more[1], more[2]);", load)
        self.assertIn("weather.set = more[4] == 1u;", load)
        self.assertIn("if (!n) weather.set = 0;", load)                 # A place without its name: none.
        for line in ("more[0] = (u8)xo_menu_sounds();", "more[1] = (u8)xo_menu_boot_sound();", "more[2] = (u8)xo_menu_bare_bar();",
                     "more[3] = (u8)xo_menu_fahrenheit();", "more[4] = (u8)weather.set;",
                     'xo_save_write(fs, saves_folder(fs, "REGLAGES.SAV"), "REGLAGES.SAV", data, SETTINGS_LAST, xo_disk_write)'):
            self.assertIn(line, save)
        self.assertIn("{'X', 'O', 'U', 'I', 15u,", save)
        self.assertIn(".sounds = 1, .boot_sound = 1, .cd_titles = 1};", MENU)

    def test_the_sounds_in_the_loop(self):
        feed = function(MAIN, "static void chime_feed(u32 most) {")
        self.assertIn("for (; most && xo_chime_busy() && xo_sound_room(); --most) {", feed)        # As the driver has room: never waiting.
        turn = function(MAIN, "static void chime_turn(void) {" + NL)
        self.assertIn("if (!started && ui.on && !boot_screen_on) {", turn)          # The start's: once, when the menu comes,
        self.assertIn("if (xo_menu_boot_sound() && !programs_open()) xo_chime_play(XO_CHIME_START, 210u);", turn)
        self.assertLess(turn.index("if (programs_open()) {"), turn.index("chime_feed(8u);"))       # A program's sound is its own:
        self.assertIn("if (xo_chime_busy()) xo_chime_play(0, 0);", turn)            # what was left of the start's is let go.
        sound = function(MAIN, "static void menu_sound(void) {" + NL)
        self.assertIn("if (!level || !pressed || programs_open() || loop.working) return;", sound)
        self.assertIn("chime_feed(24u);", sound)                                    # A menu's sound whole at once:
        longest = max(205, 190, 128, 45) * 48 // 512 + 1                            # its blocks fit what is fed, and the driver's
        self.assertLessEqual(longest, 24)                                           # buffer (32 blocks, 4 kept free).
        self.assertEqual(len(re.findall(r"^ +menu_sound\(\);", MAIN, re.M)), 2)    # After the menu's two readings of the pad.
        self.assertEqual(MAIN.count("    chime_turn();"), 1)
        self.assertEqual(MAIN.count("    weather_turn();"), 1)
        self.assertIn("static void chime_turn(void) {}" + NL + "static void menu_sound(void) {}" + NL + "static void weather_turn(void) {}", MAIN)

    def test_the_weather_shown_and_forgotten(self):
        status = MAIN[MAIN.index("s->bare = xo_menu_bare_bar();"):]
        self.assertIn("if (weather.set && weather.known && loop.uptime_ms - weather.known_at < WEATHER_OLD_MS) {", status[:400])
        self.assertIn("#define WEATHER_OLD_MS 10800000u", MAIN)         # Three hours without news: not shown.
        self.assertIn("#define WEATHER_EVERY_MS 1800000u", MAIN)
        self.assertIn("#define WEATHER_OWNER 9u", MAIN)
        actions = MAIN[MAIN.index("weather_asked();                    /* V1.78.0"):]
        self.assertIn("recents_forget();", actions[:300])
        forget = function(MAIN, "static void recents_forget(void) {")
        self.assertIn("recent_count = 0;", forget)
        self.assertIn("xo_disk_key_replace(recents_path(), RECENTS_FILE, blank, sizeof(blank), fatx_stamp(), &written);", forget)

    def test_the_words_in_every_language(self):
        keys = ["Sous-menu", "Son", "Les sons de l'interface. Gauche et droite : changer.", "Sons du menu", "Son du d\xe9marrage",
                "Doux", "Forts", "Mesures dans la barre du haut", "Oublier \xab Reprendre \xbb", "Lieu de la m\xe9t\xe9o",
                "Temp\xe9rature en", "En cours", "Temp\xe9rature", "M\xe9t\xe9o : pas de r\xe9ponse", "M\xe9t\xe9o : lieu introuvable",
                "M\xe9t\xe9o : Internet est ferm\xe9", "Recherche du lieu...", "\xab Reprendre \xbb est vide",
                "Liste non effac\xe9" "e : erreur de la cl\xe9",
                "M\xe9t\xe9o : donn\xe9" "es d'Open-Meteo (open-meteo.com, CC BY 4.0). Seul le lieu lui est envoy\xe9."]
        files = sorted((ROOT / "langues").glob("*.TXT"))
        self.assertEqual(len(files), 21)
        for path in files:
            have = dict(line.split("=", 1) for line in path.read_bytes().decode("latin-1").split(NL) if "=" in line and line[0] not in ";@")
            for key in keys:
                self.assertTrue(have.get(key), (path.name, key))
            self.assertIn("Open-Meteo", have[keys[-1]])                 # Whose data: said in every language,
            self.assertIn("CC BY 4.0", have[keys[-1]])                  # and under which licence.

    def test_said_in_the_documents(self):
        third = (ROOT / "THIRD_PARTY.md").read_text(encoding="utf-8")
        self.assertIn("Open-Meteo", third)
        self.assertIn("CC BY 4.0", third)
        agents = (ROOT / "AGENTS.md").read_text(encoding="utf-8")
        self.assertIn("Open-Meteo", agents)
        self.assertIn('#define XO_VERSION "V1.', (ROOT / "include/version.h").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()

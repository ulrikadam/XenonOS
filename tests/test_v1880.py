"""V1.88.0: the radio of the web (RADIO.XOA), B keeps the music (Pulsar), ten seconds further or back.

The user's "pour le lecteur audio (Pulsar) si on appuie sur B ça quitte le lecteur : il faut absolument garder la
lecture active avec un appui sur B, et c'est le bouton guide qui prend le relais pour play/pause/avance/retour",
then "dans l'onglet Multimédia il faut créer un lecteur de radio via le web" and "annuaire plus la liste"
(23 December 2026).

- RADIO.XOA compiled for the PC (its own files, PULSAR.XOA's decoders and drawing, BOUSSOLE.XOA's connection
  twice) plays stations served here: MP3 over http with ICY titles, chunked, behind a playlist; refuses HLS;
  reads the directory's answer (radio-browser.info's JSON, here from site.test over TLS) and keeps only what it
  can play; says when Internet is closed. On the real Internet it was tried apart (France Inter MP3, FIP AAC,
  Europe 1 https, NRJ Hits HE-AAC, Skyrock, the directory's France list): not here, no test needs the Internet.
- The kernel: version 23's program_behind, the radio as a player for the guide's panel, the panel of 8 choices,
  ten seconds further or back, Multimédia › Radio; Pulsar's B.
"""
import concurrent.futures
import ctypes
import http.server
import json
import math
import os
import ssl
import struct
import subprocess
import sys
import threading
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
sys.path.insert(0, str(ROOT / "tests"))

from build import app_sources, find_zig  # noqa: E402
import test_navigue as nav  # noqa: E402
import test_v1190 as video  # noqa: E402
from test_app import A, B  # noqa: E402

APP = ROOT / "apps/radio"
HOST = ROOT / "build/host-tests"
CERTS = ROOT / "tests/navigue"
GAMME = (ROOT / "apps/lecteur/sons/GAMME.MP3").read_bytes()
DOWN, RB = 0x2, 0x200
ICY_EVERY = 8192
TITLE = "Gamme d\u00e9couverte"
_COMPILED = []


def compile_radio():
    if _COMPILED:
        return _COMPILED[0]
    HOST.mkdir(parents=True, exist_ok=True)
    zig = find_zig()
    jobs = []
    for number, (source, extra, own) in enumerate(app_sources(APP)):
        obj = HOST / ("radio-%03d-%s.obj" % (number, source.stem))
        flags = ["-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Werror"] if own else ["-std=c11", "-w"]
        jobs.append([zig, "clang", *video.PC_FLAGS, *flags, *extra, '-DRADIO_ANNUAIRE="site.test"',
                     "-idirafter", str(Path(zig).parent / "lib" / "include"), "-c", str(source), "-o", str(obj)])
    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        results = list(pool.map(lambda c: subprocess.run(c, capture_output=True, text=True), jobs))
    failed = [r.stderr for r in results if r.returncode]
    if failed:
        raise RuntimeError("RADIO.XOA for the PC:\n" + "\n".join(failed[:5]))
    dll = HOST / "radio.dll"
    subprocess.run([zig, "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64", "/out:" + str(dll),
                    "/export:xo_app_test_entry", "/export:radio_textes", "/export:radio_etat",
                    "/export:video_test_textes=radio_textes", *[j[-1] for j in jobs]], check=True, capture_output=True)
    _COMPILED.append(dll)
    return dll


# ---- the stations, here
def icy(data, title):
    """`data` with an ICY title every ICY_EVERY bytes."""
    meta = ("StreamTitle='%s';" % title).encode("utf-8")
    meta += bytes(-len(meta) % 16)
    out = bytearray()
    for at in range(0, len(data), ICY_EVERY):
        piece = data[at:at + ICY_EVERY]
        out += piece
        if len(piece) == ICY_EVERY:
            out += bytes([len(meta) // 16]) + meta
    return bytes(out)


STATIONS = [
    {"name": "Radio \u00e9t\u00e9 \u201cessai\u201d", "url_resolved": "http://radio.test/flux.mp3", "codec": "MP3",
     "bitrate": 128, "hls": 0, "countrycode": "FR", "tags": "pop,rock", "votes": 3},
    {"name": "Une HLS", "url_resolved": "http://radio.test/hls.m3u8", "codec": "AAC", "bitrate": 64, "hls": 1,
     "countrycode": "FR"},
    {"name": "Une Ogg", "url_resolved": "http://radio.test/x.ogg", "codec": "OGG", "bitrate": 96, "hls": 0,
     "countrycode": "DE"},
    {"name": "Morceaux \\ \"guillemets\"", "url_resolved": "http://radio.test/morceaux.mp3", "codec": "MP3",
     "bitrate": 0, "hls": 0, "countrycode": "", "extra": {"a": [1, 2, {"b": None}], "c": True}},
]


class Station(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.0"
    seen = []
    directory = json.dumps(STATIONS).encode("utf-8")

    def log_message(self, *args): pass

    def stream(self, chunked=False, title=True):
        self.send_response(200)
        self.send_header("Content-Type", "audio/mpeg")
        if title and self.headers.get("Icy-MetaData") == "1":
            self.send_header("icy-metaint", str(ICY_EVERY))
        if chunked:
            self.send_header("Transfer-Encoding", "chunked")
        self.end_headers()
        body = icy(GAMME * 3, TITLE) if title and self.headers.get("Icy-MetaData") == "1" else GAMME * 3
        try:
            for at in range(0, len(body), 4096):
                piece = body[at:at + 4096]
                self.wfile.write(b"%x\r\n" % len(piece) + piece + b"\r\n" if chunked else piece)
            if chunked:
                self.wfile.write(b"0\r\n\r\n")
        except OSError:
            pass

    def answer(self, status, kind, body):
        self.send_response(status)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        Station.seen.append((self.headers.get("Host"), self.path, self.headers.get("User-Agent")))
        if self.path == "/flux.mp3":
            return self.stream()
        if self.path == "/morceaux.mp3":
            return self.stream(chunked=True, title=False)
        if self.path == "/liste.m3u":
            return self.answer(200, "audio/x-mpegurl", b"#EXTM3U\r\n#EXTINF:-1,Essai\r\nhttp://radio.test/flux.mp3\r\n")
        if self.path == "/liste.pls":
            return self.answer(200, "audio/x-scpls", b"[playlist]\nNumberOfEntries=1\nFile1=http://radio.test/flux.mp3\n")
        if self.path == "/hls.m3u8":
            return self.answer(200, "application/vnd.apple.mpegurl", b"#EXTM3U\n#EXT-X-VERSION:3\n#EXT-X-TARGETDURATION:6\n")
        if self.path == "/ailleurs":
            self.send_response(302)
            self.send_header("Location", "/flux.mp3")
            self.end_headers()
            return
        if self.path.startswith("/json/stations/search?"):
            return self.answer(200, "application/json", Station.directory)
        return self.answer(404, "text/plain", b"absent")


def serve(certificate=None):
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Station)
    server.daemon_threads = True
    if certificate:
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(str(CERTS / (certificate + ".pem")), str(CERTS / (certificate + ".key")))
        server.socket = context.wrap_socket(server.socket, server_side=True)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server


class RadioKernel(nav.BrowserKernel):
    """test_navigue's kernel (version 14, real connections to the servers here); its sound queue empties as time
    goes, as Pulsar's tests' does."""

    def sleep_ms(self, milliseconds):
        self.time += milliseconds
        self.queue = max(0.0, self.queue - milliseconds)
        time.sleep(0.0005)


def loudness(pcm):
    samples = struct.unpack("<%dh" % (len(pcm) // 2), pcm)[::5]
    return math.sqrt(sum(x * x for x in samples) / max(1, len(samples)))


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class RadioTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dll = compile_radio()
        cls.plain, cls.site = serve(), serve("site")
        cls.hosts = {("radio.test", 80): cls.plain.server_address[1], ("site.test", 443): cls.site.server_address[1]}

    @classmethod
    def tearDownClass(cls):
        cls.plain.shutdown()
        cls.site.shutdown()

    def run_radio(self, plan, radios=b"", internet=True, most_s=120):
        """`plan`: steps (what to wait for, the button then pressed); what to wait for: a text on the screen, a
        number of frames heard since the last step ("+N"), "ERREUR" (the sound stopped), or None (a moment)."""
        lib = video.fresh(self.dll)
        lib.radio_textes.restype = ctypes.c_uint32
        lib.radio_textes.argtypes = [ctypes.c_char_p, ctypes.c_uint32]
        lib.radio_etat.restype = ctypes.c_uint32
        self.lib = lib
        state = {"i": 0, "polls": 0, "frames": 0, "release": False}
        seen = []

        def texts():
            out = ctypes.create_string_buffer(65536)
            n = lib.radio_textes(out, 65536)
            return [l.split(" ", 2)[2] for l in out.raw[:n].decode("latin-1").splitlines() if l.count(" ") >= 2]

        def driver(kernel):
            state["polls"] += 1
            if state["release"]:
                state["release"] = False
                return (1, 0)
            if state["i"] >= len(plan):
                return (1, B if state["polls"] % 2 else 0)
            wait, button = plan[state["i"]]
            now = texts()
            if wait is None:
                ready = state["polls"] > 5
            elif wait.startswith("+"):
                ready = kernel.frames() - state["frames"] >= int(wait[1:])
            elif wait == "ERREUR":
                ready = lib.radio_etat() & 0xff == 5
            else:                                   # One of several texts: "a|b".
                ready = any(w in t for t in now for w in wait.split("|"))
            if not ready:
                return (1, 0)
            seen.append((wait, lib.radio_etat(), kernel.frames() - state["frames"], now))
            state["i"] += 1
            state["polls"] = 0
            state["frames"] = kernel.frames()
            state["release"] = True
            return (1, button)

        files = {"CACERT.PEM": (CERTS / "ca.pem").read_bytes()}
        if radios is not None:
            files["RADIOS.TXT"] = radios
        kernel = RadioKernel(self.hosts, files=files, driver=driver, internet=internet)
        box = {}
        before = threading.stack_size(16 << 20)
        try:
            worker = threading.Thread(target=lambda: box.setdefault("r", lib.xo_app_test_entry(ctypes.byref(kernel.api))),
                                      daemon=True)
            worker.start()
        finally:
            threading.stack_size(before)
        worker.join(most_s)
        self.assertFalse(worker.is_alive(), "the radio never ended; steps done: %d of %d" % (state["i"], len(plan)))
        self.assertEqual(box["r"], 0)
        self.assertEqual(state["i"], len(plan), seen[-1:] if seen else "nothing")
        self.assertEqual(kernel.violations, 0)
        return kernel, seen

    def test_a_station_of_radios_txt_its_sound_and_its_title(self):
        radios = "# mes stations\r\nEssai \u00e9t\u00e9 | http://radio.test/flux.mp3\r\nhttp://radio.test/liste.m3u\n".encode("utf-8")
        kernel, seen = self.run_radio([("Ma liste", 0), (None, A), ("+66150", 0), (TITLE.encode("latin-1").decode("latin-1"), B)], radios)
        self.assertEqual(seen[2][1] & 0xff, 3)                     # Heard (S_ECOUTE), MP3 (1 << 8).
        self.assertEqual(seen[2][1] >> 8, 1)
        self.assertGreater(loudness(bytes(kernel.pcm[-88200:])), 500)
        self.assertIn("Essai \xe9t\xe9", seen[0][3])               # The name made Latin-1, the letters' own.
        self.assertIn("http://radio.test/liste.m3u", seen[0][3])   # An address alone is its own name.
        asked = [s for s in Station.seen if s[1] == "/flux.mp3"]
        self.assertTrue(asked and asked[-1][2].startswith("XenonOS-Radio/"))

    def test_a_playlist_a_redirection_and_chunks(self):
        radios = (b"M3U | http://radio.test/liste.m3u\nPLS | http://radio.test/liste.pls\n"
                  b"Ailleurs | http://radio.test/ailleurs\nMorceaux | http://radio.test/morceaux.mp3\n")
        plan = [("Ma liste", 0), (None, A), ("+44100", DOWN), (None, A), ("+44100", DOWN), (None, A), ("+44100", DOWN),
                (None, A), ("+44100", B)]
        kernel, seen = self.run_radio(plan, radios)
        for step in (2, 4, 6, 8):
            self.assertEqual(seen[step][1] & 0xff, 3, seen[step][3][:3])

    def test_hls_and_a_missing_station_are_said(self):
        radios = b"HLS | http://radio.test/hls.m3u8\nAbsente | http://radio.test/rien.mp3\n"
        kernel, seen = self.run_radio([("Ma liste", 0), (None, A), ("HLS", DOWN), (None, A), ("404", B)], radios)
        self.assertEqual(kernel.frames(), 0)

    def test_the_directory_keeps_what_it_can_play(self):
        kernel, seen = self.run_radio([("Ma liste", 0), (None, RB), ("kbps", A), ("+44100", B)])
        shown = seen[2][3]
        self.assertTrue(any("Radio \xe9t\xe9 \"essai\"" in t for t in shown), shown)    # \u, UTF-8, quotes made plain.
        self.assertTrue(any("MP3 \xb7 128 kbps \xb7 FR" in t for t in shown))
        self.assertTrue(any("Morceaux \\ \"guillemets\"" in t for t in shown))
        self.assertFalse(any("Une HLS" in t or "Une Ogg" in t for t in shown))
        self.assertEqual(seen[3][1] & 0xff, 3)
        asked = [s for s in Station.seen if s[1].startswith("/json/")]
        self.assertTrue(any("countrycode=FR" in s[1] for s in asked))

    def test_a_damaged_directory(self):
        good = Station.directory
        try:
            for damaged in (good[:len(good) // 2], b"{\"pas\": \"une liste\"}", b"[{\"name\": \"x\", \"url_resolved\": \"htt",
                            b"[" + b"[" * 64, b"\xff\xfe" * 100):
                Station.directory = damaged
                with self.subTest(damaged=damaged[:20]):
                    self.run_radio([("Ma liste", 0), (None, RB), ("annuaire|Aucune station|Radio \xe9t\xe9", B)])   # Said, or kept so far.
        finally:
            Station.directory = good

    def test_without_radios_txt_the_stations_it_starts_with(self):
        self.run_radio([("France Inter", 0), ("Mouv", B)], radios=None)     # The seven of RADIOS.TXT, built in.

    def test_internet_closed_is_said(self):
        self.run_radio([("Ma liste", 0), (None, RB), ("Internet est ferm", B)], internet=False)

    def test_genres(self):
        kernel, seen = self.run_radio([("Ma liste", 0), (None, RB), (None, RB), (None, RB), ("Jazz", DOWN), (None, DOWN), (None, A),
                                       ("Retour aux genres", B), ("Rock", B)])
        asked = [s for s in Station.seen if "tag=" in s[1]]
        self.assertTrue(any("tag=jazz" in s[1] for s in asked), asked)


class SourceTests(unittest.TestCase):
    MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
    APPH = (ROOT / "include/xo_app.h").read_text(encoding="utf-8")
    PULSAR = (ROOT / "apps/lecteur/main.c").read_text(encoding="utf-8")
    RADIO = (ROOT / "apps/radio/main.c").read_text(encoding="utf-8")

    def test_program_behind_of_version_23(self):
        self.assertIn("#define XO_API_VERSION 23u", self.APPH)
        self.assertIn("u32 (*program_behind)(void);\n};", self.APPH)
        self.assertIn("XO_ORDER_FORWARD, XO_ORDER_BACKWARD };", self.APPH)
        ask = self.MAIN[self.MAIN.index("static u32 api_program_behind(void) {"):]
        ask = ask[:ask.index("\n}\n")]
        self.assertIn("!keepable(serving) || opened[serving ^ 1u].state == OPEN_KEPT", ask)
        attend = self.MAIN[self.MAIN.index("static u32 attend_program("):]
        self.assertIn("if (behind_now(program, leave)) return 0;", attend[:attend.index("\n}\n")])
        now = self.MAIN[self.MAIN.index("static u32 behind_now(u32 program, u32 *leave) {"):]
        now = now[:now.index("\n}\n")]
        self.assertIn("if (loop.app_stop || !keepable(program) || opened[program ^ 1u].state == OPEN_KEPT) return 0;", now)
        self.assertIn("*leave = PANEL_KEEP;", now)
        self.assertIn("case XO_REQUEST_PROGRAM_BEHIND:", (ROOT / "kernel/user.c").read_text(encoding="utf-8"))

    def test_pulsar_keeps_the_music_on_b(self):
        self.assertIn("if (state == ENDED || kernel->version < 23u || !kernel->program_behind()) return 0;", self.PULSAR)
        self.assertIn("order == XO_ORDER_FORWARD ? 10 : order == XO_ORDER_BACKWARD ? -10", self.PULSAR)
        self.assertIn("#define XO_APP_NEEDS 12", self.PULSAR)            # It still runs on older kernels.

    def test_the_guides_panel(self):
        self.assertIn("#define XO_SHELL_PANEL_CHOICES 8u", (ROOT / "include/shell.h").read_text(encoding="utf-8"))
        self.assertIn('"Avancer de 10 s", XO_ICON_NEXT, PANEL_FORWARD', self.MAIN)
        self.assertIn('"Station suivante"', self.MAIN)
        self.assertIn("name_is(opened[program].name, \"RADIO.XOA\")", self.MAIN)
        self.assertIn("if (radio_program(program)) return;", self.MAIN)

    def test_multimedia_radio(self):
        menu = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
        self.assertIn('{"RADIO PAR INTERNET", "Radio", XO_ICON_GLOBE, DO_RADIO},', menu)
        self.assertIn("radio_open();", self.MAIN)
        self.assertIn('xo_app_locate(key, "RADIO.XOA", &program, &where)', self.MAIN)

    def test_the_radio_asks_only_its_directory_and_its_stations(self):
        self.assertIn('#define RADIO_ANNUAIRE "all.api.radio-browser.info"', self.RADIO)
        self.assertIn("kernel->version >= 23u && kernel->program_behind()", self.RADIO)
        self.assertIn("Code from FAAD2 is copyright (c) Nero AG", self.RADIO)      # The GPL's section 2c.
        self.assertTrue((ROOT / "apps/radio/RADIOS.TXT").is_file())


if __name__ == "__main__":
    unittest.main()

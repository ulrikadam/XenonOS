"""V1.21.0 (M153): NAVIGUE.XOA, the light web browser (docs/NAVIGATEUR.md).

The whole program compiled for the PC (its own files, VIDEO.XOA's small C library and drawing, and
BearSSL 0.6's files, with the console's settings) and run against test_v1150's fake kernel given the
services of version 14: its connections are real ones, to web servers started here on 127.0.0.1, in
plain HTTP and in TLS (Python's ssl), with test authorities and sites made by tests/navigue/make_certs.sh.
Driven at the pad: the home page, an address typed on the screen's keyboard, links chosen and opened, back,
pages in chunks, redirected, in Latin-1, plain text, too big, of another kind; certificates of an unknown
authority, of another name, out of date, none at all; the Internet closed; searches. BearSSL's files are
checked unchanged against their manifest. Nothing here leaves this PC.

V1.22.0 (the user's "j'arrive bien sur google mais pas de mise en page", then "oui avec les images"):
a page centred and set on the right where it asks, its hidden parts left out, links side by side
spaced, empty lines not repeated, attributes read as text is; a form sent by GET from the keyboard and
one by POST with two fields, a box and a button; a link to a place of the page, and to a place of
another; PNG, JPEG and "data:" pictures fetched and shown, a GIF never asked for, a missing one giving
its words back; the mouse pointing, opening, going back and scrolling."""
import concurrent.futures
import ctypes
import hashlib
import http.server
import os
from pathlib import Path
import socket
import ssl
import sys
import threading
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
sys.path.insert(0, str(ROOT / "tests"))
from build import app_sources, find_zig  # noqa: E402
import test_v1150 as lecteur  # noqa: E402
import test_v1190 as video  # noqa: E402
from test_app import A, B, X  # noqa: E402
import make_assets  # noqa: E402
import base64  # noqa: E402
import random  # noqa: E402

APP = ROOT / "apps/navigue"
CERTS = ROOT / "tests/navigue"
HOST = ROOT / "build/host-tests"
UP, DOWN, LEFT, RIGHT, START, BACK, LB, RB, Y = 0x1, 0x2, 0x4, 0x8, 0x10, 0x20, 0x100, 0x200, 0x8000
CLOSED_STATE, NO_SUCH_NAME = 16, 19
MANIFEST_SHA256 = "758d4117ae62bf8211859e974331487ddf9999be7261612ecd3f76a8c63e5b9f"
CLOCK_2027 = 1804032000                         # 1 March 2027: within the test certificates' days.
_COMPILED = []


def compile_navigue():
    """apps/navigue for the PC, as scripts/build.py builds it (app_sources), once a process."""
    if _COMPILED:
        return _COMPILED[0]
    HOST.mkdir(parents=True, exist_ok=True)
    zig = find_zig()
    jobs = []
    for number, (source, extra, own) in enumerate(app_sources(APP)):
        obj = HOST / ("navigue-%03d-%s.obj" % (number, source.stem))
        flags = ["-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Werror"] if own else ["-std=c11", "-w"]
        # BearSSL's x86 files include the compiler's intrinsics' headers on the PC (unused: BR_AES_X86NI=0).
        jobs.append([zig, "clang", *video.PC_FLAGS, *flags, *extra, "-idirafter", str(Path(zig).parent / "lib" / "include"),
                     "-c", str(source), "-o", str(obj)])
    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        results = list(pool.map(lambda c: subprocess_run(c), jobs))
    failed = [r.stderr for r in results if r.returncode]
    if failed:
        raise RuntimeError("NAVIGUE.XOA for the PC:\n" + "\n".join(failed[:5]))
    dll = HOST / "navigue.dll"
    import subprocess
    subprocess.run([zig, "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64", "/out:" + str(dll),
                    "/export:xo_app_test_entry", "/export:navigue_test_etat", "/export:video_test_textes",
                    "/export:navigue_test_place", "/export:navigue_test_mot", "/export:navigue_test_html",
                    "/export:navigue_test_image",
                    *[j[-1] for j in jobs]], check=True)
    _COMPILED.append(dll)
    return dll


def subprocess_run(command):
    import subprocess
    return subprocess.run(command, capture_output=True, text=True)


# ---- the web servers, here
PAGE = ("<!DOCTYPE html><html><head><title>Essai &amp; découverte</title><style>p { color: red }</style>"
        "<script>var x = '<b>pas du texte</b>';</script></head><body>"
        "<h1>Bonjour</h1><p>Un paragraphe avec un <a href=\"suite.html\">lien relatif</a>, "
        "<a href=\"/dossier/page.html?x=1&amp;y=2\">un absolu</a> et des caractères : été, "
        "‘guillemets’, — tiret, 3 &euro;, &#233;&#x41;.</p><noscript>Sans script</noscript>"
        "<ul><li>Premier</li><li>Second</li></ul><ol><li>Un</li><li>Deux</li></ol>"
        "<p><img src=\"x.png\" alt=\"une image\"> <a href=\"mailto:a@b.c\">courriel</a></p>"
        "<!-- <a href=\"cache.html\">commentaire</a> --></body></html>")
# V1.22.0: what the page asks of its layout, its forms, its places, its pictures.
MISE = ("<title>Mise</title><center><p>Au milieu</p></center><p align=\"right\">A droite</p>"
        "<div style=\"text-align: center\">Centre aussi</div>"
        "<div hidden>secret un</div><p>Visible<span style=\"display:none\"> secret deux</span> fin</p>"
        "<p><a href=\"/a\">Premier</a><a href=\"/b\">Second</a></p>"
        "<p>Avant</p><br><br><br><br><br><br><p>Apres</p>"
        "<p><img alt=\"caf&eacute; &#039;noir&#039;\"> <input type=\"submit\" value=\"Suite &gt;\"></p>"
        "<table><tr><td>&nbsp;</td><td>Cellule</td></tr></table><input type=\"checkbox\" name=\"truc\">")
FORMES = ("<title>Formulaires</title>"
          "<form action=\"/cherche\"><input type=\"hidden\" name=\"h\" value=\"1\">"
          "<input name=\"q\" placeholder=\"Que chercher ?\"><input type=\"submit\" name=\"go\" value=\"Chercher\"></form>"
          "<form action=\"/envoi\" method=\"post\"><input name=\"nom\"><input name=\"ville\" value=\"Paris\">"
          "<input type=\"checkbox\" name=\"abonne\"><button type=\"submit\" name=\"ok\" value=\"oui\">Envoyer</button>"
          "</form>")
ANCRES = ("<title>Ancres</title><p><a href=\"#bas\">En bas</a></p>" + "<p>ligne</p>" * 80
          + "<h2 id=\"bas\">Le bas</h2><p><a href=\"/ancres#bas\">encore</a></p>" + "<p>fin</p>" * 20)
ROUGE = make_assets.png24(40, 20, lambda x, y: (255, 0, 0))
VERT = make_assets.png24(8, 8, lambda x, y: (0, 255, 0))
BLEU = make_assets.jpeg(30, 10, lambda x, y: (0, 0, 255))           # None without Pillow.
IMAGES = ("<title>Images</title><p><img src=\"/rouge.png\" width=\"40\" height=\"20\" alt=\"rouge\"></p>"
          + ("<p><img src=\"/bleu.jpg\" alt=\"bleu\"></p>" if BLEU else "")
          + "<p><img src=\"data:image/png;base64," + base64.b64encode(VERT).decode("ascii") + "\"></p>"
          "<p><img src=\"/anim.gif\" alt=\"anim\"></p><p><img src=\"/absente.png\" alt=\"perdue\"></p>"
          "<p><img src=\"/pixel.png\" width=\"1\" height=\"1\"></p>")
ROUTES = {
    "/mise": (200, "text/html; charset=utf-8", MISE.encode("utf-8")),
    "/formes": (200, "text/html; charset=utf-8", FORMES.encode("utf-8")),
    "/cherche?h=1&q=xbox+360&go=Chercher": (200, "text/html", b"<title>Resultat</title><p>Trouve.</p>"),
    "/ancres": (200, "text/html", ANCRES.encode("utf-8")),
    "/images": (200, "text/html", IMAGES.encode("utf-8")),
    "/rouge.png": (200, "image/png", ROUGE),
    "/bleu.jpg": (200, "image/jpeg", BLEU or b""),
    "/": (200, "text/html; charset=utf-8", PAGE.encode("utf-8")),
    "/suite.html": (200, "text/html", b"<title>Suite</title><p>La page suivante.</p><a href=\"/\">retour</a>"),
    "/dossier/page.html?x=1&y=2": (200, "text/html", b"<title>Dossier</title><p>Bien re\xc3\xa7u.</p>"),
    "/texte": (200, "text/plain; charset=utf-8", "Du texte brut\n  gardé tel quel <b>.\n".encode("utf-8")),
    "/image": (200, "image/png", b"\x89PNG\r\n\x1a\n" + bytes(100)),
    "/latin1": (200, "text/html; charset=iso-8859-1", b"<title>Latin</title><p>\xe9t\xe9 \x93cit\xe9\x94</p>"),
    "/grande": (200, "text/html", b"<title>Grande</title>" + b"".join(
        b"<p>Ligne %d <a href=\"/l%d\">lien %d</a></p>" % (i, i, i) for i in range(3000))),
    "/absente": (404, "text/html", b"<title>Introuvable</title><p>Pas ici.</p>"),
}


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    seen = []
    posts = []

    def log_message(self, *args): pass

    def do_POST(self):
        """V1.22.0: a form's fields, kept; the answer a page."""
        length = int(self.headers.get("Content-Length") or 0)
        Handler.posts.append((self.path, self.rfile.read(length), self.headers.get("Content-Type")))
        body = b"<title>Recu</title><p>Bien recu.</p>"
        self.send_response(200)
        self.send_header("Content-Type", "text/html")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        Handler.seen.append((self.headers.get("Host"), self.path, self.headers.get("User-Agent"),
                             self.headers.get("Accept-Encoding"), self.headers.get("Accept")))
        if self.path == "/redirige":
            self.send_response(302)
            self.send_header("Location", "/suite.html")
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        if self.path == "/boucle":
            self.send_response(301)
            self.send_header("Location", "/boucle")
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        if self.path == "/morceaux":
            body = b"<title>Morceaux</title><p>" + b"mot " * 3000 + b"fin.</p>"
            self.send_response(200)
            self.send_header("Content-Type", "text/html")
            self.send_header("Transfer-Encoding", "chunked")
            self.end_headers()
            for i in range(0, len(body), 777):
                piece = body[i:i + 777]
                self.wfile.write(b"%x\r\n" % len(piece) + piece + b"\r\n")
            self.wfile.write(b"0\r\n\r\n")
            return
        status, kind, body = ROUTES.get(self.path, (404, "text/html", b"<title>404</title>"))
        self.send_response(status)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(body)


def serve(certificate=None):
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    if certificate:
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(str(CERTS / (certificate + ".pem")), str(CERTS / (certificate + ".key")))
        server.socket = context.wrap_socket(server.socket, server_side=True)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server


# ---- the fake kernel, with real connections
V14 = [("net_open", ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_char_p, ctypes.c_uint32)),
       ("net_state", ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32)),
       ("net_send", ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32)),
       ("net_receive", ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32)),
       ("net_close", ctypes.CFUNCTYPE(None, ctypes.c_uint32)),
       ("net_random", ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32)),
       ("clock_utc", ctypes.CFUNCTYPE(ctypes.c_uint32))]


class Api14(ctypes.Structure):
    _fields_ = lecteur.Api12._fields_ + V14


class MouseState(ctypes.Structure):
    _fields_ = [("buttons", ctypes.c_uint32), ("x", ctypes.c_uint32), ("y", ctypes.c_uint32), ("wheel", ctypes.c_int32)]


class Connection:
    def __init__(self, port):
        self.sock = socket.socket()
        self.sock.setblocking(False)
        self.sock.connect_ex(("127.0.0.1", port))
        self.buffer, self.ended, self.open = bytearray(), False, False

    def pump(self):
        try:
            while True:
                data = self.sock.recv(65536)
                if not data:
                    self.ended = True
                    return
                self.buffer += data
                self.open = True
        except (BlockingIOError, InterruptedError):
            self.open = True
        except OSError:
            if not self.open:
                return
            self.ended = True


class BrowserKernel(lecteur.Kernel):
    """test_v1150's kernel with version 14: `hosts` maps (name, port) to a port here; `files` holds the
    key's files (CACERT.PEM); `clock` is what clock_utc says; `internet` False: every connection CLOSED."""

    def __init__(self, hosts, files=None, clock=CLOCK_2027, internet=True, driver=None, **options):
        super().__init__(None, b"", driver=driver, **options)
        self.files = dict(files or {})
        self.hosts, self.clock, self.internet = hosts, clock, internet
        self.connections, self.asked = {}, []
        self.callbacks.update({name: kind(getattr(self, name)) for name, kind in V14})
        fields = {name: self.callbacks[name] for name, _ in lecteur.Api12._fields_ if name in self.callbacks}
        fields.update({name: self.callbacks[name] for name, _ in V14})
        self.api = Api14(version=14, columns=64, rows=23, width=self.api.width, height=self.api.height, tasks=0,
                         **fields)

    def sleep_ms(self, milliseconds):
        self.time += milliseconds
        time.sleep(0.0005)                         # The servers here have their turn.

    def net_open(self, host, port):
        name = host.decode("latin-1")
        self.asked.append((name, port))
        free = next((k for k in range(1, 5) if k not in self.connections), 0)
        if not free:
            return 0
        if not self.internet:
            self.connections[free] = CLOSED_STATE
        elif (name, port) not in self.hosts:
            self.connections[free] = NO_SUCH_NAME
        else:
            self.connections[free] = Connection(self.hosts[(name, port)])
        return free

    def net_state(self, c):
        k = self.connections.get(c)
        if k is None: return 0
        if isinstance(k, int): return k
        k.pump()
        if not k.open and not k.ended: return 2
        return 4 if k.ended else 3

    def net_send(self, c, data, size):
        k = self.connections.get(c)
        if not isinstance(k, Connection): return 0
        try:
            return k.sock.send(ctypes.string_at(data, size))
        except (BlockingIOError, InterruptedError):
            return 0
        except OSError:
            k.ended = True
            return 0

    def net_receive(self, c, out, capacity):
        k = self.connections.get(c)
        if not isinstance(k, Connection): return 0
        k.pump()
        n = min(capacity, len(k.buffer))
        ctypes.memmove(out, bytes(k.buffer[:n]), n)
        del k.buffer[:n]
        return n

    def net_close(self, c):
        k = self.connections.pop(c, None)
        if isinstance(k, Connection): k.sock.close()

    def net_random(self, out, size):
        ctypes.memmove(out, os.urandom(size), size)
        return size

    def clock_utc(self): return self.clock

    # V1.22.0: a mouse, when the test gives one: (x, y, buttons, wheel), the wheel's notches given once.
    souris = None

    def mouse(self, state):
        if self.souris is None:
            return 0
        x, y, buttons, wheel = self.souris
        m = ctypes.cast(state, ctypes.POINTER(MouseState)).contents
        m.buttons, m.x, m.y, m.wheel = buttons, x, y, wheel
        self.souris = (x, y, buttons, 0)
        return 1


class Pilot:
    """A driver: each step waits for its text in what the browser shows, then presses its buttons (one
    look down, the next up); at the end, or after too long, BACK leaves."""

    def __init__(self, steps, most=20000):
        self.steps, self.most, self.down, self.looks, self.log = list(steps), most, False, 0, []
        self.lib = None

    buffer = ctypes.create_string_buffer(1 << 20)

    def state(self):
        n = self.lib.navigue_test_etat(Pilot.buffer, len(Pilot.buffer))
        return ctypes.string_at(Pilot.buffer, n).decode("latin-1")

    def __call__(self, kernel):
        self.looks += 1
        if self.looks < 4:                          # A button held at the start is not taken (main.c).
            return (1, 0)
        if self.down:
            self.down = False
            return (1, 0)
        if self.looks > self.most:
            self.log.append("TOO LONG:\n" + self.state()[:2000])
            return (1, BACK)
        if not self.steps:
            return (1, BACK)
        wait, buttons = self.steps[0]
        if wait is None or (wait in self.state() if isinstance(wait, str) else wait(self.state())):
            self.steps.pop(0)
            if buttons:
                self.down = True
                return (1, buttons)
        return (1, 0)


ROWS = ["1234567890-=", "azertyuiop/:", "qsdfghjklm.?", "wxcvbn,'_@&%"]
SPECIALS = 7


def typing(text):
    """The presses that type `text` on the screen's keyboard (main.c's clavier_touche), then START."""
    presses, row, col = [], 0, 0

    def columns(r): return SPECIALS if r == 4 else len(ROWS[r])
    for ch in text:
        if ch == " ":
            presses.append(Y)
            continue
        target = next((r, ROWS[r].index(ch)) for r in range(4) if ch in ROWS[r])
        while row != target[0]:
            before = columns(row)
            row = (row + 1) % 5
            col = min(col * columns(row) // before, columns(row) - 1)
            presses.append(DOWN)
        while col != target[1]:
            step = RIGHT if (target[1] - col) % columns(row) <= columns(row) // 2 else LEFT
            col = (col + (1 if step == RIGHT else -1)) % columns(row)
            presses.append(step)
        presses.append(A)
    presses.append(START)
    return presses


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class BrowserTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dll = compile_navigue()
        cls.plain = serve()
        cls.site = serve("site")
        cls.courbe = serve("courbe")
        cls.inconnu = serve("inconnu")
        port = lambda s: s.server_address[1]
        cls.hosts = {("plain.test", 80): port(cls.plain), ("site.test", 443): port(cls.site),
                     ("courbe.test", 443): port(cls.courbe), ("inconnu.test", 443): port(cls.inconnu),
                     ("faux.test", 443): port(cls.site)}
        cls.cacert = (CERTS / "ca.pem").read_bytes()

    @classmethod
    def tearDownClass(cls):
        for s in (cls.plain, cls.site, cls.courbe, cls.inconnu):
            s.shutdown()

    def browse(self, steps, cacert=True, **options):
        lib = video.fresh(self.dll)
        lib.navigue_test_etat.restype = ctypes.c_uint32
        lib.navigue_test_etat.argtypes = [ctypes.c_char_p, ctypes.c_uint32]
        pilot = Pilot(steps)
        pilot.lib = lib
        files = {"CACERT.PEM": self.cacert} if cacert else {}
        kernel = BrowserKernel(self.hosts, files=files, driver=pilot, **options)
        pilot.kernel = kernel
        self.current, self.kernel = lib, kernel
        box = {}
        worker = threading.Thread(target=lambda: box.setdefault("r", lib.xo_app_test_entry(ctypes.byref(kernel.api))),
                                  daemon=True)
        before = threading.stack_size(16 << 20)
        try:
            worker.start()
        finally:
            threading.stack_size(before)
        worker.join(240)
        self.assertFalse(worker.is_alive(), "the browser never ended")
        self.assertEqual(box["r"], 0)
        self.assertEqual(pilot.log, [], pilot.log[:1])
        return kernel, pilot

    def visit(self, address, then=(), **options):
        """Types `address`, waits for the page (its title), then `then`."""
        steps = [("TITRE:Accueil", Y)] + [(None, b) for b in typing(address)]
        return self.browse(steps + list(then), **options)

    def test_the_home_page(self):
        seen = {}
        self.browse([(lambda s: seen.setdefault("home", s) and False or "TITRE:Accueil" in s, 0)])
        home = seen["home"]
        self.assertIn("LIENS:7", home)
        self.assertIn("Certificats : 1 autorit\xe9s lues dans CACERT.PEM.", home)
        seen.clear()
        self.browse([(lambda s: seen.setdefault("home", s) and False or "TITRE:Accueil" in s, 0)], cacert=False)
        self.assertIn("Pas de fichier CACERT.PEM", seen["home"])

    def test_a_page_in_https_its_links_and_back(self):
        states = []

        def keep(text):
            return lambda s: (text in s) and (states.append(s) or True)
        kernel, _ = self.visit("site.test", [
            (keep("TITRE:Essai & d\xe9couverte"), RB),          # The first link,
            (keep("CHOISI:0"), A),                               # opened:
            (keep("TITRE:Suite"), B),                            # its page, then back.
            (keep("TITRE:Essai & d\xe9couverte"), RB), (None, RB),
            (keep("CHOISI:1"), A),
            (keep("TITRE:Dossier"), 0)])
        page = states[0]
        self.assertIn("ADRESSE:https://site.test/", page)
        for words in ("Bonjour", "Un paragraphe avec un lien relatif, un absolu et des caract\xe8res : \xe9t\xe9,",
                      "'guillemets', - tiret, 3 EUR, \xe9A.", "Sans script", "\xb7 Premier", "1. Un", "2. Deux",
                      "[une image]"):
            self.assertIn(words, page)
        for hidden in ("pas du texte", "color: red", "commentaire"):
            self.assertNotIn(hidden, page)
        self.assertIn("LIENS:3", page)                                  # mailto: is a link, not a page.
        self.assertIn("ADRESSE:https://site.test/suite.html", states[2])
        self.assertIn("Bien re\xe7u.", states[-1])
        self.assertIn("ADRESSE:https://site.test/dossier/page.html?x=1&y=2", states[-1])
        hosts = [h for h in Handler.seen if h[0] == "site.test"]
        self.assertTrue(hosts)
        self.assertTrue(all(h[2] == "Mozilla/5.0 (compatible; XenonOS-Boussole/1.22)" and h[3] == "identity"
                            for h in hosts))

    def test_an_elliptic_curve_site_and_plain_http(self):
        got = {}
        self.visit("courbe.test/latin1", [(lambda s: "TITRE:Latin" in s and got.setdefault("c", s), 0)])
        self.assertIn('\xe9t\xe9 "cit\xe9"', got["c"])
        self.visit("http://plain.test/texte", [(lambda s: "Du texte brut" in s and got.setdefault("t", s), 0)])
        self.assertIn("  gard\xe9 tel quel <b>.", got["t"])

    def test_chunks_redirections_and_other_kinds(self):
        got = {}
        for address, wait, key in (("site.test/morceaux", "TITRE:Morceaux", "m"), ("site.test/redirige", "TITRE:Suite", "r"),
                                   ("site.test/image", "n'est pas montr", "i"), ("site.test/boucle", "Trop de redirections", "b"),
                                   ("site.test/absente", "TITRE:Introuvable", "a")):
            self.visit(address, [(lambda s, w=wait, k=key: w in s and got.setdefault(k, s), 0)])
        self.assertTrue(got["m"].rstrip().endswith("mot fin."))
        self.assertEqual(got["m"].split("PAGE:")[1].split().count("mot"), 3000)     # Every word, the lines cut.
        self.assertIn("ADRESSE:https://site.test/suite.html", got["r"])
        self.assertIn("image/png", got["i"])
        self.assertIn("404 : page introuvable", got["a"])

    def test_certificates_that_are_refused(self):
        got = {}
        cases = [("inconnu.test", "aucune autorit\xe9", {}), ("faux.test", "celui d'un autre nom", {}),
                 ("site.test", "p\xe9rim\xe9", {"clock": 2208988800}),               # 2040.
                 ("site.test", "Pas de certificats d'autorit\xe9s", {"cacert": False})]
        for address, said, options in cases:
            with self.subTest(address=address, said=said):
                self.visit(address, [(lambda s, w=said: w in s and got.setdefault(w, s), 0)], **options)
                self.assertIn("TITRE:Erreur", got[said])

    def test_closed_unknown_and_searched(self):
        got = {}
        self.visit("site.test", [(lambda s: "Internet est ferm\xe9" in s and got.setdefault("f", s), 0)], internet=False)
        self.visit("nulle.part", [(lambda s: "n'existe pas" in s and got.setdefault("n", s), 0)])
        kernel, _ = self.visit("xenon os", [(lambda s: "ADRESSE:https://lite.duckduckgo.com" in s and
                                             got.setdefault("s", s) and "TITRE:Erreur" in s, 0)])
        self.assertIn("ADRESSE:https://lite.duckduckgo.com/lite/?q=xenon+os", got["s"])
        self.assertIn(("lite.duckduckgo.com", 443), kernel.asked)

    def test_a_long_page_scrolls(self):
        got = []
        self.visit("site.test/grande", [("TITRE:Grande", 0)] + [(None, RT) for RT in [0x20000] * 0] +
                   [(None, DOWN)] * 40 + [(None, RB), (lambda s: got.append(s) or True, 0)])
        self.assertIn("LIENS:3000", got[0])
        choisi = int(got[0].split("CHOISI:")[1].split("\n")[0])
        self.assertGreater(choisi, 20)                                  # Chosen among what is now shown.

    # ---- V1.22.0 ----
    def where(self, lib, text):
        x, w, page, y = ctypes.c_int(), ctypes.c_int(), ctypes.c_int(), ctypes.c_int()
        lib.navigue_test_mot.argtypes = [ctypes.c_char_p] + [ctypes.POINTER(ctypes.c_int)] * 4
        self.assertTrue(lib.navigue_test_mot(text.encode("latin-1"), ctypes.byref(x), ctypes.byref(w), ctypes.byref(page),
                                             ctypes.byref(y)), text)
        return x.value, w.value, page.value, y.value

    def test_the_page_set_as_it_asks(self):
        got = {}

        def keep(s):
            if "TITRE:Mise" not in s:
                return False
            got["s"] = s
            lib = self.current
            for word in ("Au milieu", "A droite", "Centre aussi", "Avant", "Apres", "Premier"):
                got[word] = self.where(lib, word)
            return True
        self.visit("site.test/mise", [(keep, 0)])
        page = got["s"].split("PAGE:\n")[1]
        for hidden in ("secret", "[ ]", "\xa0\n"):
            self.assertNotIn(hidden, page)
        for shown in ("Visible fin", "Premier Second", "[caf\xe9 'noir']", "[Suite >]", "Cellule"):
            self.assertIn(shown, page)
        for word in ("Au milieu", "Centre aussi"):                       # In the middle of the page.
            x, w, width, _ = got[word]
            self.assertLessEqual(abs(x + w / 2 - width / 2), 2, word)
        x, w, width, _ = got["A droite"]                                # On the right.
        self.assertEqual(x + w, width)
        self.assertEqual(got["Premier"][0], 0)                          # The rest where it was.
        self.assertLess(got["Apres"][3] - got["Avant"][3], 4 * 40)      # Six <br>: one empty line.

    def test_a_form_sent_by_get_and_one_by_post(self):
        Handler.posts.clear()
        got = {}
        self.visit("site.test/formes", [("TITRE:Formulaires", RB), ("CHOISI:1", A)] + [(None, b) for b in typing("xbox 360")]
                   + [(lambda s: "TITRE:Resultat" in s and got.setdefault("get", s), 0)])
        self.assertIn("ADRESSE:https://site.test/cherche?h=1&q=xbox+360&go=Chercher", got["get"])
        steps = [("TITRE:Formulaires", RB), (None, RB), (None, RB), ("CHOISI:3", A)] + [(None, b) for b in typing("alice")]
        steps += [("Champ rempli", RB), ("CHOISI:4", A)] + [(None, X)] * 5 + [(None, b) for b in typing("lyon")]
        steps += [("Champ rempli", RB), ("CHOISI:5", A), (lambda s: "[x]" in s, RB), ("CHOISI:6", A),
                  (lambda s: "TITRE:Recu" in s and got.setdefault("post", s), 0)]
        self.visit("site.test/formes", steps)
        self.assertEqual(Handler.posts, [("/envoi", b"nom=alice&ville=lyon&abonne=on&ok=oui",
                                          "application/x-www-form-urlencoded")])
        self.assertIn("ADRESSE:https://site.test/envoi", got["post"])

    def test_a_place_of_the_page(self):
        got = {}

        def defile(s):
            return int(s.split("DEFILE:")[1].split("\n")[0])
        self.visit("site.test/ancres", [("TITRE:Ancres", RB), ("CHOISI:0", A),
                                        (lambda s: defile(s) > 1000 and got.setdefault("ici", s), RB),
                                        ("CHOISI:1", A), (lambda s: "Ko en" in s and got.setdefault("la", s), 0)])
        self.assertIn("ADRESSE:https://site.test/ancres", got["ici"])
        self.assertGreater(defile(got["la"]), 1000)                     # The other page, at its place.
        self.assertEqual(defile(got["ici"]), defile(got["la"]))

    def test_its_pictures(self):
        Handler.seen.clear()
        got = {}
        total = 4 if BLEU else 3
        self.visit("site.test/images", [(lambda s: "IMAGES:%d/%d/%d" % (total - 1, total, total) in s
                                         and got.setdefault("s", s) and got.setdefault("image", bytes(self.kernel.image)), 0)])
        page = got["s"].split("PAGE:\n")[1]
        self.assertIn("[anim]", page)                                   # A GIF: its words, never asked for.
        self.assertIn("[perdue]", page)                                 # Missing: its words back.
        paths = [h[1] for h in Handler.seen]
        self.assertNotIn("/anim.gif", paths)
        self.assertNotIn("/pixel.png", paths)                           # A point counting visits: not fetched.
        self.assertIn("/absente.png", paths)
        accept = [h[4] for h in Handler.seen if h[1] == "/rouge.png"]
        self.assertEqual(accept, ["image/png,image/jpeg;q=0.9,*/*;q=0.5"])
        words = [int.from_bytes(got["image"][i:i + 4], "little") & 0xffffff for i in range(0, len(got["image"]), 4)]
        self.assertGreaterEqual(words.count(0xff0000), 40 * 20)
        self.assertGreaterEqual(words.count(0x00ff00), 8 * 8)
        if BLEU:
            blue = sum(1 for w in words if (w & 0xff) > 200 and (w >> 16) < 40 and (w >> 8 & 0xff) < 40)
            self.assertGreaterEqual(blue, 30 * 10 * 8 // 10)

    def test_the_mouse(self):
        got = {}

        def point_at(c):
            def step(s):
                x, y = ctypes.c_int(), ctypes.c_int()
                self.current.navigue_test_place.argtypes = [ctypes.c_int, ctypes.POINTER(ctypes.c_int),
                                                            ctypes.POINTER(ctypes.c_int)]
                if not self.current.navigue_test_place(c, ctypes.byref(x), ctypes.byref(y)):
                    return False
                self.kernel.souris = (x.value, y.value, 0, 0)
                return True
            return step

        def press(buttons, wheel=0):
            def step(s):
                x, y, _, _ = self.kernel.souris
                self.kernel.souris = (x, y, buttons, wheel)
                return True
            return step
        self.visit("site.test/mise", [("TITRE:Mise", 0), (point_at(1), 0), ("CHOISI:1", 0), (press(1), 0),
                                      (press(0), 0), ("TITRE:404", 0), (press(2), 0), (press(0), 0),
                                      (lambda s: "TITRE:Mise" in s and got.setdefault("back", s), 0)])
        self.assertIn("ADRESSE:https://site.test/mise", got["back"])
        self.visit("site.test/ancres", [("TITRE:Ancres", 0), (point_at(0), 0), (press(0, -6), 0),
                                        (lambda s: int(s.split("DEFILE:")[1].split("\n")[0]) > 0
                                         and got.setdefault("roue", s), 0)])
        self.assertIn("DEFILE:480", got["roue"])                         # Six notches down, 80 points each.


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class DamagedTests(unittest.TestCase):
    """V1.22.0: every page and every picture comes from the Internet: damaged ones are laid out and read
    (html.c, images.c and the "data:" pictures, alone) without a fault, and a picture whose header
    claims too much is refused before anything is taken."""

    @classmethod
    def setUpClass(cls):
        cls.lib = video.fresh(compile_navigue())
        for name in ("navigue_test_html", "navigue_test_image"):
            getattr(cls.lib, name).restype = ctypes.c_uint32
            getattr(cls.lib, name).argtypes = [ctypes.c_char_p, ctypes.c_uint32]

    def test_damaged_pages(self):
        chance = random.Random(1220)
        bases = [MISE, FORMES, ANCRES, IMAGES, PAGE]
        pieces = [b"<", b">", b"\"", b"'", b"&", b"&#", b"&#x", b"<a href=", b"<img src=", b"<form>", b"</div>",
                  b"<input ", b" style=\"display:none", b" hidden ", b"<center>", b"</", b"=", b"\xff\xfe", b"<button>",
                  b" align=right", b" id=", b"data:image/png;base64,", b"<br>" * 5, b"&nbsp;"]
        for number in range(300):
            data = bytearray(chance.choice(bases).encode("utf-8"))
            for _ in range(chance.randint(1, 30)):
                kind, at = chance.randrange(4), chance.randrange(max(1, len(data)))
                if kind == 0 and data:
                    data[at] = chance.randrange(256)
                elif kind == 1:
                    data[at:at] = chance.choice(pieces)
                elif kind == 2:
                    del data[at:at + chance.randint(1, 50)]
                else:
                    data = data[:at]
            with self.subTest(number=number):
                self.lib.navigue_test_html(bytes(data), len(data))
        for data in (b"<" * 100000, b"<div>" * 20000, b"</div>" * 20000, b"<a href=#x>a" * 40000,
                     b"<img src=a.png width=99999 height=99999>" * 100, b"<input>" * 40000, b"<form>" * 1000,
                     b"<p style=\"" + b"x" * 9000 + b"\">", b"&#" + b"9" * 50, b"<a name=" + b"x" * 5000 + b">",
                     b"<center>" * 200 + b"mot " * 2000, b"<input type=checkbox>" * 100, b""):
            with self.subTest(data=data[:30]):
                self.lib.navigue_test_html(data, len(data))

    def test_damaged_pictures(self):
        chance = random.Random(1221)
        good = [ROUGE, VERT] + ([BLEU] if BLEU else [])
        for picture in good:
            self.assertGreater(self.lib.navigue_test_image(picture, len(picture)), 0)
        for number in range(200):
            data = bytearray(chance.choice(good))
            for _ in range(chance.randint(1, 12)):
                if chance.randrange(3):
                    data[chance.randrange(len(data))] = chance.randrange(256)
                else:
                    data = data[:chance.randrange(max(1, len(data)))] or bytearray(b"\x89")
            with self.subTest(number=number):
                self.lib.navigue_test_image(bytes(data), len(data))
        huge = bytearray(ROUGE)
        huge[16:24] = (60000).to_bytes(4, "big") + (60000).to_bytes(4, "big")
        flat = bytearray(ROUGE)
        flat[16:20] = bytes(4)
        jpeg = b"\xff\xd8\xff\xc0\x00\x11\x08\xff\xff\xff\xff\x03" + bytes(20)
        for refused in (bytes(huge), bytes(flat), jpeg, b"GIF89a" + bytes(40), b"", b"\x89PNG"):
            with self.subTest(refused=refused[:12]):
                self.assertEqual(self.lib.navigue_test_image(refused, len(refused)), 0)


class ManifestTests(unittest.TestCase):
    def test_bearssl_is_as_it_came(self):
        manifest = APP / "third_party/BEARSSL-0.6-SHA256.txt"
        self.assertEqual(hashlib.sha256(manifest.read_bytes()).hexdigest(), MANIFEST_SHA256)
        lines = manifest.read_text(encoding="utf-8").splitlines()
        self.assertEqual(len(lines), 294)
        for line in lines:
            digest, name = line.split("  ", 1)
            self.assertEqual(hashlib.sha256((APP / "third_party/bearssl" / name).read_bytes()).hexdigest(), digest, name)
        listed = {l.split("  ", 1)[1] for l in lines}
        present = {p.relative_to(APP / "third_party/bearssl").as_posix()
                   for p in (APP / "third_party/bearssl").rglob("*") if p.is_file()}
        self.assertEqual(present, listed)

    def test_how_it_is_built(self):
        text = (APP / "sources.txt").read_text(encoding="utf-8")
        for word in ("-DBR_USE_URANDOM=0", "-DBR_USE_UNIX_TIME=0", "-DBR_RDRAND=0", "-DBR_POWER8=0",
                     "-DBR_BE_UNALIGNED=0", "-DBR_64=0"):
            self.assertIn(word, text)
        built = [l.split()[1] for l in text.splitlines() if l.startswith("tiers ")]
        self.assertEqual(len(built), 277)
        main = (APP / "main.c").read_text(encoding="utf-8")
        self.assertIn("#define XO_APP_NEEDS 14", main)
        flux = (APP / "flux.c").read_text(encoding="utf-8")
        self.assertIn("br_ssl_client_reset(&cc, u->hote, 0)", flux)              # The name checked.
        self.assertIn("br_x509_minimal_set_time(", flux)
        self.assertNotIn("br_x509_knownkey", flux)                                 # Never a key taken on trust.


if __name__ == "__main__":
    unittest.main()

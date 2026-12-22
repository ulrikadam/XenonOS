"""V1.80.0 (the user's "comme on a le https on peut ajouter la détection du CD audio ? ; dans les rom toutes les
petites cards sont des images génériques, on peut remplacer par les images de rom", 16 December 2026).

- an audio CD's identifier as MusicBrainz counts it, against the example its own documentation gives; the request
  byte for byte; its answer read (the medium that has this disc, else as many tracks, else the first), cut at every
  byte; the WAV head that carries the titles, read back as a RIFF file is;
- the kernel's turn that asks (kernel/main.c, compiled as it is against stand-ins for the connections and the
  disc): asked once a disc, the titles given to the window, the disc page and the WAV's head; a disc unknown to it,
  a busy service tried again then given up, the Internet closed, Réglages saying no; the journal never says which;
- a track read with that head against the simulated drive; the disc page's rows named, forgotten on another mount;
- a game's tile: cut to the tile's shape, its corners rounded; given to the menu by row, shown on its tile, only
  in the layout "arc"; the page's rows asked for;
- Réglages › Son › Titres des CD; REGLAGES.SAV version 14; the sound's table where the console heard it.
Nothing here was observed on a console: the drive, MusicBrainz over the console's own network, the games' pictures
read from the key and the time it all takes are the console's to say.
"""
import ctypes
import json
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
from dvd_sim import AudioDisc  # noqa: E402
from native_video import load_renderer  # noqa: E402
from test_disc_copy import ONE, TWO, Bench  # noqa: E402
from test_v1280 import ACTION, SCREEN, Base  # noqa: E402
from test_v1770 import GridTests, View  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
MENU = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
NL = chr(10)
CR = chr(13)
A, B, DOWN, RIGHT, RB = 0x1000, 0x2000, 0x0002, 0x0008, 0x0200
FOUND, UNKNOWN, BUSY, WRONG = range(4)
ARC = (ROOT / "themes/Arc/THEME.TXT").read_bytes()
# MusicBrainz's own example (its documentation of the disc identifier), not anyone's disc.
EXAMPLE = [150, 22767, 41887, 58317, 72102, 91375, 104652, 115380, 132165, 143932, 159870, 174597]
EXAMPLE_END = 267257
EXAMPLE_ID = "I5l9cCSFccLKFEKS.7wqSZAorPU-"


class Toc(ctypes.Structure):                            # include/dvd.h
    _fields_ = [("tracks", ctypes.c_uint32), ("start", ctypes.c_uint32 * 100), ("data", ctypes.c_uint8 * 99)]


class CdInfo(ctypes.Structure):                         # include/cdinfo.h
    _fields_ = [("album", ctypes.c_char * 48), ("artist", ctypes.c_char * 48), ("tracks", ctypes.c_uint32),
                ("title", (ctypes.c_char * 48) * 99)]


class ViewTiles(View):                                  # include/view.h: the tiles after the tabs.
    _fields_ = [("tile", ctypes.c_void_p * 16)]


def toc_of(starts, end, data=()):
    t = Toc()
    t.tracks = len(starts)
    for i, s in enumerate(starts):
        t.start[i] = s
        t.data[i] = 1 if i in data else 0
    t.start[len(starts)] = end
    return t


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


def answer(body, status="200 OK"):
    head = "HTTP/1.1 %s\r\nContent-Type: application/json; charset=utf-8\r\nConnection: close\r\n\r\n" % status
    return head.encode("ascii") + body.encode("utf-8")


def releases(disc_id):
    """An answer as MusicBrainz shapes it, with invented albums: the disc is the second release's second medium."""
    return {"offsets": EXAMPLE, "releases": [
        {"title": "Autre Édition", "artist-credit": [{"name": "Les Lucioles", "joinphrase": ""}],
         "media": [{"position": 1, "track-count": 12, "discs": [{"id": "AAAAAAAAAAAAAAAAAAAAAAAAAAA-"}],
                    "tracks": [{"title": "Lueur %d" % n, "position": n} for n in range(1, 13)]}]},
        {"title": "Nuits d’été", "id": "x", "artist-credit": [
            {"name": "Léa Martin", "joinphrase": " & "}, {"name": "Les Comètes", "joinphrase": ""}],
         "media": [{"position": 1, "track-count": 3, "discs": [{"id": "BBBBBBBBBBBBBBBBBBBBBBBBBBB-"}],
                    "tracks": [{"title": "Prologue %d" % n} for n in range(1, 4)]},
                   {"position": 2, "track-count": 12, "discs": [{"id": "CCCCCCCCCCCCCCCCCCCCCCCCCCC-"}, {"id": disc_id}],
                    "tracks": [{"title": "Première \"vraie\" \\ chanson", "position": 1},
                               {"position": 2, "recording": {"title": "Sans titre à elle"}}]
                              + [{"title": "Chanson %d" % n, "position": n} for n in range(3, 13)]}]}]}


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class WordsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def disc(self, toc):
        did, table = ctypes.create_string_buffer(32), ctypes.create_string_buffer(1024)
        sound = self.lib.xo_cdinfo_disc(ctypes.byref(toc), did, table)
        return sound, did.value.decode(), table.value.decode()

    def read(self, raw, did=EXAMPLE_ID, tracks=12):
        out = CdInfo()
        code = self.lib.xo_cdinfo_read(raw, len(raw), did.encode(), tracks, ctypes.byref(out))
        return code, out

    def test_the_identifier_of_musicbrainz_s_own_example(self):
        toc = toc_of([s - 150 for s in EXAMPLE], EXAMPLE_END - 150)
        self.assertEqual(self.disc(toc), (12, EXAMPLE_ID, "+".join(map(str, [1, 12, EXAMPLE_END] + EXAMPLE))))
        # An Enhanced CD: its data track last, the sound ending 11 400 sectors before it; not in the sum.
        enhanced = toc_of([s - 150 for s in EXAMPLE] + [EXAMPLE_END - 150 + 11400], EXAMPLE_END - 150 + 11400 + 30000, data={12})
        self.assertEqual(self.disc(enhanced), (12, EXAMPLE_ID, "+".join(map(str, [1, 12, EXAMPLE_END] + EXAMPLE))))
        self.assertEqual(self.disc(toc_of([0, 100], 200, data={0, 1}))[0], 0)                    # No sound: nothing.
        self.assertEqual(self.disc(Toc())[0], 0)
        self.assertEqual(self.lib.xo_cdinfo_disc(None, ctypes.create_string_buffer(32), ctypes.create_string_buffer(1024)), 0)
        other = toc_of([s - 150 for s in EXAMPLE[:-1]] + [EXAMPLE[-1] - 149], EXAMPLE_END - 150)
        self.assertNotEqual(self.disc(other)[1], EXAMPLE_ID)                            # A sector apart: another disc.

    def test_the_request(self):
        out = ctypes.create_string_buffer(1600)
        table = "+".join(map(str, [1, 12, EXAMPLE_END] + EXAMPLE))
        n = self.lib.xo_cdinfo_request(out, 1600, EXAMPLE_ID.encode(), table.encode(), b"XenonOS/1.80.0")
        self.assertEqual(out.raw[:n].decode("ascii"),
                         "GET /ws/2/discid/" + EXAMPLE_ID + "?toc=" + table + "&cdstubs=no&inc=artist-credits+recordings&fmt=json"
                         " HTTP/1.0\r\nHost: musicbrainz.org\r\nUser-Agent: XenonOS/1.80.0\r\nAccept: application/json\r\n"
                         "Connection: close\r\n\r\n")
        for did, tab in ((b"I5l9 cC", table.encode()), (b"x\r\nCookie: y", table.encode()), (EXAMPLE_ID.encode(), b"1+2&x=y"),
                         (b"", table.encode())):
            self.assertEqual(self.lib.xo_cdinfo_request(out, 1600, did, tab, b"XenonOS/1.80.0"), 0, did)     # Nothing else on the line.
        self.assertEqual(self.lib.xo_cdinfo_request(out, n, EXAMPLE_ID.encode(), table.encode(), b"XenonOS/1.80.0"), 0)  # No room.
        self.assertEqual(self.lib.xo_cdinfo_request(out, n + 1, EXAMPLE_ID.encode(), table.encode(), b"XenonOS/1.80.0"), n)

    def test_the_answer(self):
        for ascii_only in (False, True):                # UTF-8 as it comes, and every sign as \\u.
            body = json.dumps(releases(EXAMPLE_ID), ensure_ascii=ascii_only, indent=None if ascii_only else 1)
            code, out = self.read(answer(body))
            self.assertEqual(code, FOUND)
            self.assertEqual((out.album, out.artist, out.tracks),
                             ("Nuits d?\xe9t\xe9".encode("latin-1"), "L\xe9a Martin & Les Com\xe8tes".encode("latin-1"), 12))
            self.assertEqual([out.title[k].value for k in range(3)],
                             ["Premi\xe8re \"vraie\" \\ chanson".encode("latin-1"), "Sans titre \xe0 elle".encode("latin-1"), b"Chanson 3"])
        body = json.dumps(releases("ZZZZZZZZZZZZZZZZZZZZZZZZZZZ-"))         # Not this disc's: as many tracks,
        self.assertEqual(self.read(answer(body))[1].album, "Autre \xc9dition".encode("latin-1"))
        self.assertEqual(self.read(answer(body), tracks=3)[1].title[0].value, b"Prologue 1")
        self.assertEqual(self.read(answer(body), tracks=7)[1].album, "Autre \xc9dition".encode("latin-1"))   # else the first.
        self.assertEqual(self.read(answer('{"error": "Not Found"}', "404 Not Found"))[0], UNKNOWN)
        self.assertEqual(self.read(answer('{"releases": []}'))[0], UNKNOWN)
        self.assertEqual(self.read(answer('{"offsets": [150]}'))[0], UNKNOWN)
        self.assertEqual(self.read(answer('{"error": "busy"}', "503 Service Unavailable"))[0], BUSY)
        for wrong in (b"", b"nothing at all here, really", answer("{}", "500 Oops"), b"HTTP/1.1 200 OK\r\n"):
            self.assertEqual(self.read(wrong)[0], WRONG, wrong[:30])
        self.assertEqual(self.lib.xo_cdinfo_read(answer(body), len(answer(body)), EXAMPLE_ID.encode(), 12, None), WRONG)

    def test_an_answer_cut_anywhere(self):
        raw = answer(json.dumps(releases(EXAMPLE_ID)))
        albums = {"Nuits d?\xe9t\xe9".encode("latin-1"), "Autre \xc9dition".encode("latin-1")}
        for cut in range(0, len(raw), 3):
            code, out = self.read(raw[:cut])
            if code == FOUND:                           # What is read is whole and is one of the releases'.
                self.assertIn(out.album, albums, cut)
                self.assertLessEqual(out.tracks, 12)

    def test_the_wav_head(self):
        def chunks(head):
            self.assertEqual((head[:4], head[8:12]), (b"RIFF", b"WAVE"))
            at, seen = 12, {}
            while at + 8 <= len(head):
                kind, size = head[at:at + 4], struct.unpack("<I", head[at + 4:at + 8])[0]
                seen[kind] = (at + 8, size)
                if kind == b"data":
                    break
                at += 8 + size + (size & 1)
            return seen
        out = ctypes.create_string_buffer(256)
        n = self.lib.xo_cdinfo_wav_head(out, 256, 2352 * 30, None, None, None)
        plain = out.raw[:n]
        self.assertEqual(plain, b"RIFF" + struct.pack("<I", 36 + 2352 * 30) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 2, 44100, 176400, 4, 16)
                         + b"data" + struct.pack("<I", 2352 * 30))            # The plain WAV, as a track's copy is.
        n = self.lib.xo_cdinfo_wav_head(out, 256, 1000, "Premi\xe8re".encode("latin-1"), b"Lea", b"Album !")
        head = out.raw[:n]
        seen = chunks(head)
        self.assertEqual(struct.unpack("<I", head[4:8])[0], n - 8 + 1000)       # The RIFF's size: all of it.
        self.assertEqual(seen[b"data"], (n, 1000))
        start, size = seen[b"LIST"]
        info, tags, at = head[start:start + size], {}, 4
        self.assertEqual(info[:4], b"INFO")
        while at + 8 <= len(info):
            kind, length = info[at:at + 4], struct.unpack("<I", info[at + 4:at + 8])[0]
            tags[kind] = info[at + 8:at + 8 + length]
            at += 8 + length + (length & 1)
        self.assertEqual(tags, {b"INAM": "Premi\xe8re\0".encode("latin-1"), b"IART": b"Lea\0", b"IPRD": b"Album !\0"})
        self.assertEqual(n % 2, 0)
        self.assertEqual(self.lib.xo_cdinfo_wav_head(out, n - 1, 1000, b"Premiere", b"Lea", b"Album !"), 0)   # No room: nothing.
        self.assertEqual(self.lib.xo_cdinfo_wav_head(out, 43, 1000, None, None, None), 0)


# ----------------------------------------------------------------- the kernel's turn, compiled as it stands
TURN = r'''
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "cdinfo.h"
#define XO_VERSION "V1.80.0"
#define XO_NETLOG_WIDTH 100u
#define XO_DISK_DISC 1u
#define XO_DISK_WAV_HEADER 44u
#define XO_MENU_FILES 5u
#define XO_ICON_DISC 3u
#define XO_SOCK_MEMORY 4096u
#define XO_OWNER_KERNEL 0u
enum { XO_NET_NONE, XO_NET_FINDING, XO_NET_CONNECTING, XO_NET_OPEN, XO_NET_ENDED };
#define ROOM(out) ((u32)sizeof(out))
static u32 put_in(char *out, u32 room, u32 n, const char *text) { while (*text && n + 1u < room) out[n++] = *text++; out[n] = 0; return n; }
#define put(out, n, text) put_in((out), ROOM(out), (n), (text))
static u32 put_dec_in(char *out, u32 room, u32 n, u32 value) { char d[12]; snprintf(d, sizeof(d), "%u", value); return put_in(out, room, n, d); }
#define put_dec(out, n, value) put_dec_in((out), ROOM(out), (n), (value))
static void log_number_in(char *out, u32 room, const char *label, u32 value, const char *tail) { snprintf(out, room, "%s%u%s", label, value, tail); }
#define log_number(out, label, value, tail) log_number_in((out), ROOM(out), (label), (value), (tail))
static struct { u32 uptime_ms, working; } loop;
static struct { u32 open; } inet;
static struct { u32 unused; } socks;
static struct { u32 cluster; } document;
static u8 *socks_memory, pool[16];
static u32 heap_open = 1, titles_on = 1, shown_window, screen, names_given, refreshes;
static void *xo_heap_take(u32 bytes, u32 owner) { (void)owner; return bytes == XO_SOCK_MEMORY ? pool : malloc(bytes); }
static u32 xo_heap_give(void *p) { if (p != pool) free(p); return 0; }
static u32 xo_heap_is_open(void) { return heap_open; }
static void xo_socks_init(void *s, u8 *m) { (void)s; (void)m; }
static void xo_socks_switch(void *s, u32 on) { (void)s; (void)on; }
static u32 xo_socks_busy(void *s) { (void)s; return 0; }
static void socks_way(u32 on) { (void)on; }
static void entropy_take(u8 *out, u32 n) { memset(out, 0x5a, n); }
static void publish(void) {}
static u32 sock_state, open_ok = 1, piece = 700;
static const char *incoming = "";
static u32 incoming_left;
static u32 xo_sock_open(void *s, u32 owner, const char *host, u32 port, const u8 *random, u32 now) {
    (void)s; (void)random; (void)now;
    if (!open_ok) { printf("OPEN REFUSED\n"); return 0; }
    printf("OPEN %s %u owner %u\n", host, port, owner);
    sock_state = XO_NET_FINDING;
    return 7;
}
static u32 xo_sock_state(void *s, u32 owner, u32 sock) { (void)s; return owner == 10u && sock == 7u ? sock_state : 99u; }
static u32 xo_sock_send(void *s, u32 owner, u32 sock, const u8 *data, u32 bytes) {
    (void)s; (void)owner; (void)sock;
    u32 line = 0;
    while (line < bytes && data[line] != '\r') ++line;
    printf("SEND %.*s\n", (int)(line > 60 ? 60 : line), (const char *)data);
    const char *agent = strstr((const char *)data, "User-Agent: ");
    if (agent) printf("AGENT %.*s\n", (int)(strchr(agent, '\r') - agent - 12), agent + 12);
    return bytes;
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
static void xo_shell_note(const char *t, u32 icon, u32 now) { (void)now; printf("NOTE %u [%s]\n", icon, t); }
static u32 xo_menu_disc_titles(const char *album, const char *artist) { printf("WINDOW [%s] [%s] %u\n", album, artist, shown_window); return shown_window; }
static u32 xo_menu_cd_titles(void) { return titles_on; }
static u32 xo_menu_screen(void) { return screen; }
static u32 xo_files_names_changed(void) { ++refreshes; return 1; }
/* The disc mounted for the page. */
static u32 mounts = 1, mounted = 1;
static struct xo_dvd_toc toc = {3, {0, 1000, 2500, 4000}, {0, 0, 0}};
static u32 xo_disk_source(void) { return mounted ? XO_DISK_DISC : 0u; }
static u32 xo_disk_audio(void) { return mounted; }
static const struct xo_dvd_toc *xo_disk_toc(void) { return mounted ? &toc : 0; }
static u32 xo_disk_mounts(void) { return mounts; }
static void xo_disk_track_names(const char *names, u32 stride, u32 count) {
    ++names_given;
    printf("NAMES %u:", count);
    for (u32 t = 0; t < count; ++t) printf(" [%s]", names + t * stride);
    printf("\n");
}
static void xo_disk_album(const char *album) { (void)album; }      /* V1.82.0 (its own trial: test_v1820.py). */
static u32 xo_disk_track_size(u32 track) { return track && track <= toc.tracks && !toc.data[track - 1u] ? 44u + 2352u * (toc.start[track] - toc.start[track - 1u]) : 0u; }
static u32 xo_disk_track_read_with(u32 track, const u8 *head, u32 head_bytes, u32 offset, u8 *out, u32 bytes) {
    (void)track;
    for (u32 i = 0; i < bytes; ++i) out[i] = offset + i < head_bytes ? head[offset + i] : 0x77;
    return 0;
}
@KERNEL@
static char answer_text[8192];
static void turn(u32 ms) { loop.uptime_ms += ms; cd_turn(); }
static void served(const char *text) {
    sock_state = XO_NET_OPEN;
    turn(16);
    incoming = text;
    incoming_left = (u32)strlen(text);
    while (incoming_left) turn(16);
    sock_state = XO_NET_ENDED;
    turn(16);
}
static void know(const char *status, const char *body) { snprintf(answer_text, sizeof(answer_text), "HTTP/1.1 %s\r\nContent-Type: application/json\r\n\r\n%s", status, body); }
static void say(void) { printf("IS id %u done %u tries %u state %u named %u\n", cd.id[0] != 0, cd.done, cd.tries, cd.state, cd.mounts_named); }
int main(int argc, char **argv) {
    const char *what = argc > 1 ? argv[1] : "";
    char id[XO_CDINFO_ID_BYTES], table[XO_CDINFO_TOC_BYTES];
    xo_cdinfo_disc(&toc, id, table);
    char found[2048];
    snprintf(found, sizeof(found), "{\"releases\":[{\"title\":\"Nuits d\\u00e9t\\u00e9\",\"artist-credit\":[{\"name\":\"L\\u00e9a\",\"joinphrase\":\"\"}],"
             "\"media\":[{\"track-count\":3,\"discs\":[{\"id\":\"%s\"}],\"tracks\":[{\"title\":\"Un\"},{\"title\":\"Deux\"},{\"title\":\"Trois\"}]}]}]}", id);
    loop.uptime_ms = 100000u;
    inet.open = 1;
    if (!strcmp(what, "found")) {
        know("200 OK", found);
        turn(16);
        say();
        turn(16);
        sock_state = XO_NET_CONNECTING;
        turn(16);
        served(answer_text);
        say();
        document.cluster = 2;
        u32 size = track_head_make(2);
        u8 head[64];
        track_piece(0, head, 64);
        printf("HEAD %u %u %.4s %.4s %.4s\n", size, track_head_bytes, (const char *)head + 36, (const char *)head + 48, (const char *)head + 56);
        printf("TITLE2 [%s]\n", cd_title(&toc, 2));
        for (u32 i = 0; i < 100u; ++i) turn(60000u);         /* Never asked again. */
        mounts = 2;                                         /* Mounted again, not looked at yet: no titles in a head. */
        track_head_make(2);
        printf("HEAD-OTHER %u\n", track_head_bytes);
        turn(16);                                           /* The same disc mounted again: named again, not asked. */
        say();
        toc.start[3] = 4100;                                /* Another disc. */
        mounts = 3;
        turn(16);
        say();
    } else if (!strcmp(what, "window")) {
        shown_window = 1;
        know("200 OK", found);
        turn(16);
        served(answer_text);
    } else if (!strcmp(what, "unknown")) {
        know("404 Not Found", "{\"error\":\"Not Found\"}");
        turn(16);
        served(answer_text);
        say();
        for (u32 i = 0; i < 100u; ++i) turn(60000u);
        say();
    } else if (!strcmp(what, "busy")) {
        know("503 Service Unavailable", "{\"error\":\"busy\"}");
        turn(16);
        served(answer_text);
        turn(2900u);
        printf("-- 3 s\n");
        turn(200u);
        for (u32 k = 0; k < 30u && !cd.done; ++k) {
            served(answer_text);
            turn(3100u);
        }
        say();
        for (u32 i = 0; i < 100u; ++i) turn(60000u);
        say();
    } else if (!strcmp(what, "busy then found")) {
        know("503 Service Unavailable", "{\"error\":\"busy\"}");
        turn(16);
        served(answer_text);
        turn(3100u);
        served(answer_text);
        turn(3100u);
        know("200 OK", found);
        served(answer_text);
        say();
    } else if (!strcmp(what, "off")) {
        titles_on = 0;
        for (u32 i = 0; i < 100u; ++i) turn(60000u);
        say();
        titles_on = 1;
        inet.open = 0;
        for (u32 i = 0; i < 100u; ++i) turn(60000u);
        say();
        inet.open = 1;
        loop.working = 1;
        for (u32 i = 0; i < 100u; ++i) turn(60000u);
        loop.working = 0;
        printf("-- free\n");
        turn(16);
        say();
    } else if (!strcmp(what, "slow")) {
        turn(16);
        turn(19000u);
        printf("-- 20 s\n");
        turn(2000u);
        say();
        turn(1000u);                                        /* Not asked again so soon. */
        say();
        open_ok = 0;
        turn(31000u);
        say();
    } else if (!strcmp(what, "nothing came")) {         /* V1.82.4 (tests/test_v1824.py): no answer at all, */
        turn(16);
        served("");
        say();
        turn(3100u);
        know("200 OK", found);
        served(answer_text);
        say();
    } else if (!strcmp(what, "gateway")) {              /* its gateway's trouble, */
        know("502 Bad Gateway", "<html>bad gateway</html>");
        turn(16);
        served(answer_text);
        say();
        turn(3100u);
        know("200 OK", found);
        served(answer_text);
        say();
    } else if (!strcmp(what, "teapot")) {               /* a status it does not expect, */
        know("418 I'm a teapot", "{}");
        turn(16);
        served(answer_text);
        say();
    } else if (!strcmp(what, "tray")) {                 /* the tray moved while it was asked; */
        turn(16);
        cd_tray();
        say();
        for (u32 i = 0; i < 10u; ++i) turn(60000u);
        say();
        printf("-- put back\n");
        mounts = 2;
        turn(16);
        say();
        know("200 OK", found);
        served(answer_text);
        cd_tray();                                      /* titles found: kept. */
        say();
    } else if (!strcmp(what, "nothing")) {
        mounted = 0;
        for (u32 i = 0; i < 100u; ++i) turn(60000u);
        say();
        track_head_make(1);
        printf("HEAD %u\n", track_head_bytes);
    }
    return 0;
}
'''


def turn_program(name, change=None):
    block = MAIN[MAIN.index("/* ---- V1.80.0 (the user's \"comme on a le https"):]
    block = block[:block.index(NL + "}" + NL, block.index("static u32 track_piece(u32 offset, u8 *out, u32 bytes) {")) + 3]   # The real one, not the crash test's.
    if change:
        assert block.count(change[0]) == 1, change[0]
        block = block.replace(change[0], change[1])
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    path = out / (name + ".c")
    path.write_text(TURN.replace("@KERNEL@", block), encoding="utf-8", newline=NL)
    exe = out / (name + ".exe")
    built = subprocess.run([find_zig(), "cc", "-std=gnu11", "-O1", "-w", "-I", str(ROOT / "include"), str(path),
                            str(ROOT / "kernel/cdinfo.c"), str(ROOT / "kernel/crypto.c"), "-o", str(exe)], capture_output=True, text=True)
    assert built.returncode == 0, built.stderr[-3000:]
    return exe


def told(exe, what):
    done = subprocess.run([str(exe), what], capture_output=True, timeout=60)
    assert done.returncode == 0, (what, done.returncode)
    return done.stdout.decode("latin-1").replace(CR, "").split(NL)[:-1]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class TurnTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.exe = turn_program("v1800_cd")

    def told(self, what):
        return told(self.exe, what)

    def test_asked_once_then_named_everywhere(self):
        said = self.told("found")
        self.assertEqual(said[:2], ["OPEN musicbrainz.org 80 owner 10", "IS id 1 done 0 tries 0 state 1 named 0"])   # At once.
        self.assertIn("OPEN musicbrainz.org 80 owner 10", said)
        self.assertIn("AGENT XenonOS/1.80.0", said)                      # The program and its version: nothing of the user.
        self.assertTrue(any(l.startswith("SEND GET /ws/2/discid/") for l in said))
        self.assertIn("WINDOW [Nuits d\xe9t\xe9] [L\xe9a] 0", said)
        self.assertIn("NOTE 3 [Nuits d\xe9t\xe9]", said)                   # The window not shown: a note.
        self.assertIn("NAMES 3: [Un] [Deux] [Trois]", said)
        self.assertIn("LOG CD AUDIO : TITRES TROUVES (MUSICBRAINZ), PISTES 3", said)
        self.assertIn("TITLE2 [Deux]", said)
        self.assertIn("HEAD-OTHER 44", said)                             # A disc not looked at yet: a plain head.
        head = [l for l in said if l.startswith("HEAD ")][0].split()
        self.assertEqual(head[3:], ["LIST", "INAM", "Deux"])            # Its head carries the titles,
        self.assertEqual(int(head[1]), int(head[2]) + 2352 * 1500)        # the document is that much longer.
        self.assertEqual(sum(l.startswith("OPEN ") for l in said), 2)     # Once for this disc, once for the other one.
        after = said[said.index("HEAD-OTHER 44"):]
        self.assertEqual(after[1:3], ["NAMES 3: [Un] [Deux] [Trois]", "IS id 1 done 1 tries 0 state 0 named 2"])   # Not asked again.
        self.assertEqual(after[3:5], ["OPEN musicbrainz.org 80 owner 10", "IS id 1 done 0 tries 0 state 1 named 0"])  # Another disc: asked.

    def test_the_window_shown_says_it(self):
        said = self.told("window")
        self.assertIn("WINDOW [Nuits d\xe9t\xe9] [L\xe9a] 1", said)
        self.assertFalse(any(l.startswith("NOTE") for l in said))

    def test_unknown_busy_slow(self):
        unknown = self.told("unknown")
        self.assertIn("LOG CD AUDIO : DISQUE INCONNU DE MUSICBRAINZ, PISTES 3", unknown)
        self.assertEqual(unknown[-2:], ["IS id 1 done 2 tries 0 state 0 named 0"] * 2)      # Not asked again.
        self.assertEqual(sum(l.startswith("OPEN") for l in unknown), 1)
        busy = self.told("busy")
        self.assertEqual(busy.count("LOG CD AUDIO : MUSICBRAINZ OCCUPE, REDEMANDE DANS 3 S"), 1)        # Said once,
        self.assertEqual(busy.count("LOG CD AUDIO : MUSICBRAINZ TOUJOURS OCCUPE, ABANDON"), 1)          # and when given up.
        first = busy.index("-- 3 s")
        self.assertEqual(sum(l.startswith("OPEN") for l in busy[:first]), 1)                 # Not before 3 s,
        self.assertEqual(sum(l.startswith("OPEN") for l in busy), 20)                        # twenty times (a minute),
        self.assertEqual(busy[-2:], ["IS id 1 done 3 tries 0 state 0 named 0"] * 2)          # then given up for this disc.
        later = self.told("busy then found")                                                # Busy twice, then it answers.
        self.assertIn("LOG CD AUDIO : TITRES TROUVES (MUSICBRAINZ), PISTES 3", later)
        self.assertEqual(later[-1], "IS id 1 done 1 tries 0 state 0 named 1")
        slow = self.told("slow")
        self.assertIn("LOG CD AUDIO : PAS DE CONNEXION A MUSICBRAINZ", slow)
        self.assertLess(slow.index("-- 20 s"), slow.index("LOG CD AUDIO : PAS DE CONNEXION A MUSICBRAINZ"))
        self.assertIn("LOG CD AUDIO : PAS DE CONNEXION POUR MUSICBRAINZ", slow)

    def test_nothing_asked_when_it_may_not_be(self):
        off = self.told("off")
        self.assertEqual(off[:2], ["IS id 1 done 0 tries 0 state 0 named 0"] * 2)            # Réglages says no; Internet closed;
        self.assertEqual(off[2], "-- free")                                                 # the kernel at work: nothing,
        self.assertEqual(off[3], "OPEN musicbrainz.org 80 owner 10")                        # then at once.
        nothing = self.told("nothing")
        self.assertEqual(nothing, ["IS id 0 done 0 tries 0 state 0 named 0", "HEAD 44"])

    def test_the_journal_never_says_which(self):
        for what in ("found", "window", "unknown", "busy", "busy then found", "off", "slow", "nothing"):
            for line in self.told(what):
                if line.startswith("LOG "):
                    self.assertRegex(line, r"^LOG CD AUDIO : [A-Z0-9 ,()]+$", what)          # Its own words and a count.
        block = MAIN[MAIN.index("/* ---- V1.80.0 (the user's \"comme on a le https"):MAIN.index("static u32 track_piece(u32 offset")]
        for words in re.findall(r"xo_netlog_line\(([^;]*)\);", block):
            self.assertTrue(words in ("why", "line") or re.fullmatch(r'"CD AUDIO : [A-Z0-9 ,()]+"', words), words)

    def test_a_rule_taken_out_is_noticed(self):
        for name, what, change in (("off", "off", ("!xo_menu_cd_titles() || ", "")),
                                   ("closed", "off", ("if (!inet.open || ", "if (")),
                                   ("again", "busy", ("cd.again = CDINFO_BUSY_AGAIN_MS;", "cd.again = 0u;")),
                                   ("tries", "busy", ("if (cd.busy >= CDINFO_BUSY_TRIES) {", "if (0) {")),
                                   ("slow_again", "slow", ("    cd.again = CDINFO_AGAIN_MS;\n", "")),
                                   ("same", "found", ("    if (same) return;\n", "")),
                                   ("other", "found", ("    if (cd.mounts_seen != xo_disk_mounts()) title = 0;", ""))):
            with self.subTest(name):
                self.assertNotEqual(told(turn_program("v1800_cd_" + name, change), what), self.told(what))


# ------------------------------------------------------------------------- the disc: a track with its head, names
@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class DiscTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def test_a_track_read_with_its_head(self):
        bench = Bench(self.lib, AudioDisc([ONE, TWO]))
        self.addCleanup(bench.close)
        head = ctypes.create_string_buffer(256)
        n = self.lib.xo_cdinfo_wav_head(head, 256, len(TWO), b"Deux", b"Lea", b"Nuits")
        whole = head.raw[:n] + TWO
        got, at = b"", 0
        while at < len(whole):
            want = min(3001, len(whole) - at)
            out = ctypes.create_string_buffer(want)
            self.assertEqual(self.lib.xo_disk_track_read_with(2, head, n, at, out, want), 0, at)
            got += out.raw
            at += want
        self.assertEqual(got, whole)
        out = ctypes.create_string_buffer(16)
        self.assertNotEqual(self.lib.xo_disk_track_read_with(2, head, n, len(whole) - 8, out, 9), 0)   # Never past its end.
        plain = ctypes.create_string_buffer(44)
        self.assertEqual(self.lib.xo_disk_track_read(2, 0, plain, 44), 0)                         # The copy's own: as before.
        self.assertEqual(plain.raw[:4], b"RIFF")
        self.assertEqual(struct.unpack("<I", plain.raw[40:44])[0], len(TWO))

    def test_the_disc_page_s_rows_named(self):
        bench = Bench(self.lib, AudioDisc([ONE, None, TWO]))
        self.addCleanup(bench.close)
        before = [l for l in bench.lines() if "PISTE" in l.upper()]
        self.assertEqual(len(before), 2)
        names = b"".join(n.ljust(48, b"\0") for n in ("Premi\xe8re".encode("latin-1"), b"", b"La / Troisi\x01eme"))
        self.lib.xo_disk_track_names(names, 48, 3)
        self.assertEqual(self.lib.xo_files_names_changed(), 1)
        rows = [l for l in bench.lines() if l.startswith(("> ", "  "))]
        self.assertTrue(rows[0][2:].startswith("01 PREMI") or rows[0][2:].startswith("01 Premi"), rows[0])
        self.assertTrue("03 " in rows[1][:6], rows[1])                    # The data track has no row: the third is the second.
        self.lib.xo_disk_track_names(None, 0, 0)                         # Forgotten:
        self.lib.xo_files_names_changed()
        rows = [l for l in bench.lines() if l.startswith(("> ", "  "))]
        self.assertTrue(rows[0][2:].upper().startswith("PISTE 01"), rows[0])


# ----------------------------------------------------------------------------------------------- the tiles
@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class CoverTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def cover(self, pixels, w, h, ow, oh, radius=0):
        src = (ctypes.c_uint32 * (w * h))(*pixels)
        out = (ctypes.c_uint32 * (ow * oh))()
        return self.lib.xo_games_cover(src, w, h, out, ow, oh, radius), list(out)

    def test_cut_to_the_tile_s_shape(self):
        # A wide picture: its middle kept (left third red, middle green, right third blue).
        wide = [0xff0000 if x < 100 else 0x00ff00 if x < 200 else 0x0000ff for y in range(50) for x in range(300)]
        ok, out = self.cover(wide, 300, 50, 10, 5)
        self.assertEqual(ok, 1)
        self.assertEqual(set(out), {0x00ff00})                          # 50 high: 100 wide kept, the green.
        tall = [0xff0000 if y < 100 else 0x00ff00 if y < 200 else 0x0000ff for y in range(300) for x in range(50)]
        ok, out = self.cover(tall, 50, 300, 10, 5)
        self.assertEqual(set(out), {0x00ff00})                          # 25 high kept of 300: the middle.
        ok, out = self.cover([0x000000, 0xffffff] * 2, 2, 2, 1, 1)
        self.assertEqual(out, [0x808080])                               # The mean of what it covers.
        ok, out = self.cover([0x123456] * (190 * 102), 190, 102, 190, 102, 14)
        self.assertEqual(out[0] >> 24, 255)                             # Its corners clear,
        self.assertEqual(out[190 * 102 - 1] >> 24, 255)
        self.assertEqual(out[51 * 190 + 95], 0x123456)                  # its middle as it was.
        self.assertEqual(out[14 * 190 + 14] >> 24, 0)
        for bad in ((None, 2, 2, 2, 2), ("x", 0, 2, 2, 2), ("x", 2, 2, 0, 2), ("x", 5000, 2, 2, 2), ("x", 2, 2, 2000, 2)):
            src = None if bad[0] is None else (ctypes.c_uint32 * 4)()
            out = (ctypes.c_uint32 * 4)()
            self.assertEqual(self.lib.xo_games_cover(src, bad[1], bad[2], out, bad[3], bad[4], 0), 0, bad)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class TileTests(GridTests):
    def tile_view(self):
        return ViewTiles.from_address(self.lib.xo_view_now())

    def tearDown(self):
        self.lib.xo_menu_game_tile(0xffffffff, None)
        super().tearDown()

    def test_a_game_s_tile_by_its_row(self):
        self.use(ARC)
        self.games(30)
        page = (ctypes.c_uint32 * 16)()
        self.assertEqual(self.lib.xo_menu_game_page(page, 16), 12)
        self.assertEqual(list(page[:12]), list(range(12)))
        points = (ctypes.c_uint32 * (190 * 102))(*([0x00aa3355] * (190 * 102)))
        self.lib.xo_menu_game_tile(2, points)
        v = self.tile_view()
        self.assertEqual([v.tile[k] or 0 for k in range(v.rows)], [0, 0, ctypes.addressof(points)] + [0] * 9)
        self.lib.xo_menu_game_tile(20, points)                          # Not on the page: not shown.
        self.assertEqual(sum(1 for k in range(v.rows) if self.tile_view().tile[k]), 1)
        self.action(RB)                                                 # The next page: its rows.
        self.assertEqual(self.lib.xo_menu_game_page(page, 16), 12)
        self.assertEqual(list(page[:12]), list(range(12, 24)))
        v = self.tile_view()
        self.assertEqual([k for k in range(v.rows) if v.tile[k]], [8])  # Row 20.
        self.assertEqual(self.lib.xo_menu_game_page(page, 4), 4)        # No more than asked.
        self.lib.xo_menu_game_tile(0xffffffff, None)                    # Every one forgotten.
        v = self.tile_view()
        self.assertFalse(any(v.tile[k] for k in range(v.rows)))
        self.use(None)                                                  # Classique: rows, no tiles, no page.
        self.games(30)
        self.lib.xo_menu_game_tile(2, points)
        v = self.tile_view()
        self.assertFalse(any(v.tile[k] for k in range(v.rows)))
        self.assertEqual(self.lib.xo_menu_game_page(page, 16), 0)

    def test_drawn_on_its_tile(self):
        self.use(ARC)
        self.games(30)
        self.action(RIGHT)                                              # The second chosen: the first drawn as it is.
        plain = self.draw(900000, 1, 0)
        colour = 0x00aa3355
        points = (ctypes.c_uint32 * (190 * 102))(*([colour] * (190 * 102)))
        self.lib.xo_menu_game_tile(0, points)
        drawn = self.draw(900000, 1, 0)
        words_a = struct.unpack("<%dI" % (len(plain) // 4), plain)
        words_b = struct.unpack("<%dI" % (len(drawn) // 4), drawn)
        diff = [(y, i) for y in range(720) for i, k in enumerate(self.index[y]) if words_a[k] != words_b[k]]
        self.assertTrue(diff)
        ys = [y for y, _ in diff]
        xs = [i * 4 for _, i in diff]
        self.assertLessEqual(max(ys) - min(ys), 102)                    # Within the first tile only,
        self.assertLessEqual(max(xs) - min(xs), 190)
        self.assertGreaterEqual(min(xs), 370)
        want = ((colour & 0xff) << 24) | ((colour & 0xff00) << 8) | ((colour & 0xff0000) >> 8)
        middle = self.index[(min(ys) + max(ys)) // 2][(min(xs) + max(xs)) // 2 // 4]
        self.assertEqual(words_b[middle], want)                          # its own picture.


# ------------------------------------------------------------------------------------------------- Réglages
@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class MenuTests(Base):
    def tearDown(self):
        self.lib.xo_menu_set_cd_titles(1)

    def test_the_titles_of_the_cds_in_son(self):
        self.section(5)
        for _ in range(5):
            self.press(RIGHT)
        self.press(A)
        self.assertEqual(self.lines()[0], "SON")
        self.press(DOWN)
        self.press(DOWN)
        self.assertIn("> TITRES DES CD (INTERNET) : OUI", self.lines())
        self.assertIn("TITRES DES CD : MUSICBRAINZ. SEUL L'ID DU DISQUE EST ENVOYE.", self.lines())
        self.assertEqual((self.press(A), self.lib.xo_menu_cd_titles()), (ACTION("XO_ACTION_SETTINGS"), 0))
        self.assertIn("> TITRES DES CD (INTERNET) : NON", self.lines())
        self.assertEqual((self.press(RIGHT), self.lib.xo_menu_cd_titles()), (ACTION("XO_ACTION_SETTINGS"), 1))
        self.lib.xo_menu_set_cd_titles(7)
        self.assertEqual(self.lib.xo_menu_cd_titles(), 1)

    def test_the_window_says_the_album(self):
        from test_v1770 import View as V
        self.assertEqual(self.lib.xo_menu_disc_titles(b"Nuits", b"Lea"), 0)        # No window: not shown.
        self.assertEqual(self.lib.xo_menu_disc(1), 1)
        v = V.from_address(self.lib.xo_view_now())
        self.assertEqual((v.title, v.line[0].text), (b"CD audio", b"Un disque est dans le lecteur."))   # Not the one before.
        self.assertEqual(self.lib.xo_menu_disc_titles("Nuits d'\xe9t\xe9".encode("latin-1"), b"Lea Martin"), 1)
        v = V.from_address(self.lib.xo_view_now())
        self.assertEqual((v.title, v.line[0].text, v.line[1].text),
                         ("Nuits d'\xe9t\xe9".encode("latin-1"), b"Lea Martin", b"Titres : MusicBrainz"))
        self.assertIn("TITRES : TROUVES (MUSICBRAINZ).", self.lines())
        self.assertFalse(any("NUITS" in l.upper() for l in self.lines()))          # The text screen never says which.
        self.press(B)


class SourceTests(unittest.TestCase):
    def test_kept_in_version_14(self):
        self.assertIn("#define SETTINGS_LAST (SETTINGS_NEW + 1u)", MAIN)
        self.assertIn("if (data[4] >= 14u) xo_menu_set_cd_titles(data[SETTINGS_NEW]);", MAIN)
        self.assertIn("data[SETTINGS_NEW] = (u8)xo_menu_cd_titles();", MAIN)
        self.assertIn(".cd_titles = 1};", MENU)                         # Yes until Réglages says no.

    def test_asked_when_a_disc_comes(self):
        watch = function(MAIN, "static void disc_watch(void) {" + NL)
        self.assertIn("if (audio) cd_ask(&toc);", watch)
        turn = function(MAIN, "static void cd_turn(void) {" + NL)
        self.assertIn("if (!inet.open || !xo_menu_cd_titles() || loop.working || !xo_heap_is_open()) return;", turn)
        self.assertIn("xo_sock_open(&socks, CDINFO_OWNER, XO_CDINFO_HOST, 80u, random, loop.uptime_ms);", turn)
        self.assertEqual(MAIN.count("    cd_turn();"), 1)
        self.assertIn("static void cd_turn(void) {}", MAIN)             # The crash test's build: none.

    def test_the_tiles_made_with_the_pictures(self):
        job = function(MAIN, "static u32 game_picture_job(void *argument) {")
        self.assertIn("xo_games_cover(p->decoded, width, height, p->tile_out, XO_VIEW_TILE_W, XO_VIEW_TILE_H, 14u);", job)
        self.assertLess(job.index("xo_games_cover"), job.index("xo_games_fit"))     # From the whole picture, first.
        go = function(MAIN, "static void game_picture_let_go(void) {")
        self.assertLess(go.index("xo_menu_game_tile(0xffffffffu, 0);"), go.index("xo_heap_give") if "xo_heap_give" in go[go.index("xo_menu_game_tile"):] else len(go))
        self.assertIn("xo_menu_game_tile(0xffffffffu, 0);", function(MAIN, "static void game_picture_new_list(void) {"))
        self.assertIn("GAME_TILES * GAME_TILE_POINTS", MAIN)
        shell = (ROOT / "kernel/shell.c").read_text(encoding="utf-8")
        self.assertIn("v->tile[i] && gw == (int)XO_VIEW_TILE_W && gh == (int)XO_VIEW_TILE_H ? v->tile[i] : 0", shell)

    def test_the_sound_s_place(self):
        link = (ROOT / "arch/powerpc/kernel.ld").read_text(encoding="utf-8")
        self.assertIn("        . = ALIGN(0x1000);\n        . += 0x600;\n        KEEP(*(.bss.sound_buffer))\n        KEEP(*(.bss.sound_table))", link)
        self.assertLess(link.index("KEEP(*(.bss.sound_table))"), link.index("*(.bss .bss.*) *(COMMON)"))
        elf = ROOT / "build/xenon.elf"
        if elf.exists():
            from verify_elf import verify
            s = verify(elf.read_bytes())["symbols"]
            self.assertEqual((s["xo_sound_buffer"] & 0xfff, s["xo_sound_table"] - s["xo_sound_buffer"]), (0x600, 0x10000))

    def test_said_in_every_language_and_the_documents(self):
        for path in sorted((ROOT / "langues").glob("*.TXT")):
            raw = path.read_bytes()
            for key in ("Titres des CD (Internet)=", "Titres : MusicBrainz=",
                        "Titres des CD : MusicBrainz (musicbrainz.org). Seul l'identifiant du disque lui est envoy\xe9.="):
                self.assertIn(("\n" + key).encode("latin-1"), raw, (path.name, key))
        self.assertIn("MusicBrainz", (ROOT / "THIRD_PARTY.md").read_text(encoding="utf-8"))
        self.assertIn("MusicBrainz", (ROOT / "AGENTS.md").read_text(encoding="utf-8"))
        self.assertIn('#define XO_VERSION "V1.', (ROOT / "include/version.h").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()

"""V1.79.0 (the user's "quand un CD audio est dans le lecteur ce n'est pas Pulsar qui lit la musique ; dans le menu
quand un CD/DVD est détecté il faudrait une notif ou un pop-up", 16 December 2026).

- a sound track of an audio disc read as the WAV file its copy would be (kernel/disk.c xo_disk_track_size and
  xo_disk_track_read), against the simulated drive: whole, in pieces that cut the sectors, from one track to
  another, a data track and what is past its end refused;
- the track given to a program (kernel/main.c's document_track and track_next, compiled as they stand): its name,
  the track after and the one before, data tracks passed over, nothing for another program or another disc;
- the drive asked once what it holds (kernel/dvd.c xo_dvd_peek): an audio disc, a data disc, no disc;
- the menu's question when a disc is put in (kernel/menu.c xo_menu_disc): on the main menu only, A opens the
  disc's page (an audio disc: the caller plays its first track), B closes;
- what kernel/main.c does of it, read in its source.
Nothing here was observed on a console: the real drive's answers while a disc spins up, Pulsar playing a track
and the sound heard are the console's to say.
"""
import ctypes
import os
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig  # noqa: E402
from dvd_sim import AudioDisc, IsoImage  # noqa: E402
from native_video import load_renderer  # noqa: E402
from test_disc_copy import ONE, SONG, TWO, Bench, wav  # noqa: E402
from test_v1280 import ACTION, SCREEN  # noqa: E402
from test_v1770 import View  # noqa: E402

MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
NL = chr(10)
CR = chr(13)
A, B, RIGHT = 0x1000, 0x2000, 0x0008
REFUSED = 101                                           # XO_DISK_COPY_REFUSED
DVD_OK, DVD_NO_DISC = 0, 4


class Toc(ctypes.Structure):                            # include/dvd.h, struct xo_dvd_toc
    _fields_ = [("tracks", ctypes.c_uint32), ("start", ctypes.c_uint32 * 100), ("data", ctypes.c_uint8 * 99)]


def function(text, start):
    at = text.index(start)
    return text[at:text.index(NL + "}" + NL, at) + 3]


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class TrackTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def bench(self, disc, **options):
        bench = Bench(self.lib, disc, **options)
        self.addCleanup(bench.close)
        return bench

    def read(self, track, offset, bytes_):
        out = ctypes.create_string_buffer(b"\xee" * (bytes_ + 8), bytes_ + 8)
        code = self.lib.xo_disk_track_read(track, offset, out, bytes_)
        self.assertEqual(out.raw[bytes_:], b"\xee" * 8)                 # Nothing past what was asked.
        return code, out.raw[:bytes_]

    def whole(self, track, pieces):
        size, got, at = self.lib.xo_disk_track_size(track), b"", 0
        while at < size:
            n = min(pieces[len(got) % len(pieces)], size - at)
            code, data = self.read(track, at, n)
            self.assertEqual(code, 0, (track, at, n))
            got += data
            at += n
        return got

    def test_a_track_is_the_wav_its_copy_would_be(self):
        self.bench(AudioDisc([ONE, TWO, None]))
        size = self.lib.xo_disk_track_size
        self.assertEqual([size(t) for t in range(0, 6)], [0, 44 + len(ONE), 44 + len(TWO), 0, 0, 0])    # The third: data.
        self.assertEqual(self.whole(2, [len(TWO) + 44]), wav(TWO))                  # At once,
        self.assertEqual(self.whole(2, [1000, 37, 5000, 2352, 44, 7]), wav(TWO))    # in pieces that cut the sectors,
        self.assertEqual(self.whole(1, [4096]), wav(ONE))                           # another track,
        self.assertEqual(self.whole(2, [32768]), wav(TWO))                          # and back.
        self.assertEqual(self.read(2, 0, 44), (0, wav(TWO)[:44]))                   # Its header alone;
        at = 44 + 3 * 2352 + 100
        self.assertEqual(self.read(2, at, 5000), (0, wav(TWO)[at:at + 5000]))       # anywhere in it,
        self.assertEqual(self.read(1, at, 900), (0, wav(ONE)[at:at + 900]))         # in the other one,
        self.assertEqual(self.read(2, at + 7, 900), (0, wav(TWO)[at + 7:at + 907]))
        end = 44 + len(TWO)
        self.assertEqual(self.read(2, end - 10, 10), (0, wav(TWO)[-10:]))           # up to its end,
        for track, offset, bytes_ in ((2, end - 10, 11), (2, end + 1, 0), (3, 0, 44), (0, 0, 44), (9, 0, 1)):
            self.assertEqual(self.read(track, offset, bytes_)[0], REFUSED, (track, offset, bytes_))     # never past it.
        self.assertEqual(self.lib.xo_disk_track_read(2, 0, None, 44), REFUSED)

    def test_a_drive_that_gives_one_sector_at_a_time(self):
        self.bench(AudioDisc([ONE, TWO]), audio_most=1)
        self.assertEqual(self.whole(2, [50000, 3000]), wav(TWO))
        self.assertEqual(self.whole(1, [50000, 3000]), wav(ONE))

    def test_not_a_data_disc_and_not_a_disc_that_left(self):
        bench = self.bench(IsoImage({"Chanson.mp3": SONG}, joliet=True))
        self.assertEqual([self.lib.xo_disk_track_size(t) for t in (0, 1, 2)], [0, 0, 0])
        self.assertEqual(self.read(1, 0, 44)[0], REFUSED)
        bench.close()
        bench = self.bench(AudioDisc([ONE, TWO]))
        self.assertEqual(self.read(1, 0, 44), (0, wav(ONE)[:44]))
        bench.drive.disc = None                                         # Taken out while it was read:
        self.assertNotEqual(self.read(1, 44 + 2352 * 5, 2352 * 4)[0], 0)        # said, nothing given for sound.

    def test_the_drive_asked_once(self):
        bench = self.bench(AudioDisc([ONE, None, TWO]))
        toc = Toc()
        self.assertEqual(self.lib.xo_dvd_peek(ctypes.byref(toc)), DVD_OK)
        self.assertEqual((toc.tracks, list(toc.data[:3]), list(toc.start[:4])), (3, [0, 1, 0], [0, 20, 120, 181]))
        before = bench.sim.drive.disc
        bench.drive.disc = None
        self.assertEqual((self.lib.xo_dvd_peek(ctypes.byref(toc)), toc.tracks), (DVD_NO_DISC, 0))        # A tray open, no disc.
        bench.drive.disc = before
        self.assertEqual((self.lib.xo_dvd_peek(ctypes.byref(toc)), toc.tracks), (DVD_OK, 3))
        self.assertNotEqual(self.lib.xo_dvd_peek(None), DVD_OK)
        bench.close()
        self.bench(IsoImage({"Chanson.mp3": SONG}, joliet=True))
        self.assertEqual(self.lib.xo_dvd_peek(ctypes.byref(toc)), DVD_OK)
        self.assertEqual((toc.tracks, toc.data[0]), (1, 1))             # A data disc: one track, not sound.

    def test_the_question_when_a_disc_is_put_in(self):
        bench = self.bench(AudioDisc([ONE, TWO]))
        lib = self.lib
        self.assertEqual(lib.xo_menu_disc(1), 0)                        # The browser has the screen: not asked.
        for _ in range(4):
            if lib.xo_menu_screen() == SCREEN("XO_MENU_MAIN"):
                break
            bench.press(B)
        where = (lib.xo_menu_section(), lib.xo_menu_selection())
        self.assertEqual(lib.xo_menu_disc(1), 1)
        self.assertEqual(lib.xo_menu_screen(), SCREEN("XO_MENU_ASK_DISC"))
        self.assertEqual(bench.lines(), ["CD AUDIO", "UN DISQUE EST DANS LE LECTEUR.", "A : JOUER     B : FERMER"])
        v = View.from_address(lib.xo_view_now())
        self.assertEqual((v.title, v.line[0].text), (b"CD audio", b"Un disque est dans le lecteur."))
        self.assertEqual([v.key[k].label for k in range(v.keys)], [b"Jouer", b"Fermer"])
        self.assertEqual(lib.xo_menu_disc(1), 0)                        # Asked already.
        self.assertEqual(bench.press(B), 0)                             # B: closed, the menu as it was.
        self.assertEqual((lib.xo_menu_screen(), lib.xo_menu_section(), lib.xo_menu_selection()), (SCREEN("XO_MENU_MAIN"),) + where)
        self.assertEqual(lib.xo_menu_disc(1), 1)
        self.assertEqual(bench.press(A), ACTION("XO_ACTION_TRACK"))            # A: the disc's page, its first track chosen:
        self.assertEqual(lib.xo_menu_screen(), SCREEN("XO_MENU_FILES"))
        from native_video import FatEntry
        self.assertEqual(FatEntry.from_address(lib.xo_files_selected()).cluster, 1)             # the caller plays it.
        for _ in range(4):
            if lib.xo_menu_screen() == SCREEN("XO_MENU_MAIN"):
                break
            bench.press(B)
        self.assertEqual(lib.xo_menu_disc(0), 1)                        # A disc without sound: opened, nothing played.
        self.assertEqual(bench.lines(), ["CD ET DVD", "UN DISQUE EST DANS LE LECTEUR.", "A : OUVRIR     B : FERMER"])
        v = View.from_address(lib.xo_view_now())
        self.assertEqual((v.title, [v.key[k].label for k in range(v.keys)]), (b"CD et DVD", [b"Ouvrir", b"Fermer"]))
        self.assertEqual(bench.press(A), 0)
        self.assertEqual(lib.xo_menu_screen(), SCREEN("XO_MENU_FILES"))


# -------------------------------------------------------------------- the track given to a program, in the kernel
GIVEN = r'''
#include <stdio.h>
#include <string.h>
typedef unsigned int u32;
typedef unsigned char u8;
#define XO_FAT_NAME_BYTES 64u
#define XO_DVD_TRACKS 99u
#define DOCUMENT_TRACK 9u
struct xo_vob { u32 parts; };
struct xo_dvd_toc { u32 tracks; u32 start[XO_DVD_TRACKS + 1u]; u8 data[XO_DVD_TRACKS]; };
static struct { u32 given, program, source, generation, mounts, cluster, size, folder, place, places; char name[XO_FAT_NAME_BYTES]; struct xo_vob vob; } document;
static u32 serving = 1, mounts = 5, has_toc = 1;
static struct xo_dvd_toc toc = {5, {0, 100, 200, 300, 400, 500}, {0, 1, 0, 0, 1}};      /* Sound: 1, 3 and 4. */
static u32 put_in(char *out, u32 room, u32 n, const char *text) { for (; *text && n + 1u < room; ++text) out[n++] = *text; out[n] = 0; return n; }
#define put(out, n, text) put_in((out), sizeof(out), (n), (text))
static u32 xo_disk_mounts(void) { return mounts; }
static const struct xo_dvd_toc *xo_disk_toc(void) { return has_toc ? &toc : 0; }
static u32 xo_disk_track_size(u32 track) { return has_toc && track && track <= toc.tracks && !toc.data[track - 1u] ? 44u + 2352u * track : 0u; }
static u32 track_head_make(u32 track) { return xo_disk_track_size(track); }     /* V1.80.0: the head with the titles. */
static u32 api_doc_name(char *name, u32 capacity) { (void)capacity; strcpy(name, document.name); return document.size; }
@KERNEL@
static void go(int step) {
    char name[64] = "";
    u32 where[2] = {0, 0};
    u32 size = track_next(step, name, sizeof(name), where);
    printf("%d: %u [%s] %u/%u track %u place %u/%u\n", step, size, name, where[0], where[1], document.cluster, document.place, document.places);
}
int main(void) {
    document.given = 1;
    document.program = 1;
    document_track(1);
    printf("given: source %u mounts %u track %u size %u [%s] parts %u\n", document.source, document.mounts, document.cluster, document.size, document.name, document.vob.parts);
    go(0); go(1); go(1); go(1); go(-1); go(-1); go(-1); go(0);
    document_track(12);
    printf("[%s]\n", document.name);
    document_track(3);
    serving = 2; go(1); serving = 1;            /* Another program's request. */
    mounts = 6; go(1); mounts = 5;              /* Another disc since. */
    has_toc = 0; go(1); has_toc = 1;            /* No audio disc any more. */
    document.given = 0; go(1); document.given = 1;
    char name[8]; u32 where[2];
    printf("%u %u\n", track_next(1, 0, 8, where), track_next(1, name, 8, 0));
    document.cluster = 2; go(1);                /* Not a sound track: nowhere. */
    return 0;
}
'''


class GivenTests(unittest.TestCase):
    def test_the_track_after_and_the_one_before(self):
        kernel = MAIN[MAIN.index("/* V1.79.0: the document becomes the sound track `track`"):MAIN.index("/* V1.79.0 (the user's \"quand un CD audio est dans le lecteur ce n'est pas Pulsar")]
        out = ROOT / "build/host-tests"
        out.mkdir(parents=True, exist_ok=True)
        path = out / "v1790_given.c"
        path.write_text(GIVEN.replace("@KERNEL@", kernel), encoding="utf-8", newline=NL)
        exe = out / "v1790_given.exe"
        built = subprocess.run([find_zig(), "cc", "-std=c11", "-O1", "-w", str(path), "-o", str(exe)], capture_output=True, text=True)
        self.assertEqual(built.returncode, 0, built.stderr[-2000:])
        said = subprocess.run([str(exe)], capture_output=True, text=True, timeout=60).stdout.replace(CR, "").split(NL)[:-1]
        self.assertEqual(said, [
            "given: source 9 mounts 5 track 1 size 2396 [Piste 01.wav] parts 0",
            "0: 2396 [Piste 01.wav] 1/3 track 1 place 1/3",                 # Where it is: the first of three sounds.
            "1: 7100 [Piste 03.wav] 2/3 track 3 place 2/3",                 # The data track passed over.
            "1: 9452 [Piste 04.wav] 3/3 track 4 place 3/3",
            "1: 0 [] 0/0 track 4 place 3/3",                                # The last: nothing after, it stays.
            "-1: 7100 [Piste 03.wav] 2/3 track 3 place 2/3",
            "-1: 2396 [Piste 01.wav] 1/3 track 1 place 1/3",
            "-1: 0 [] 0/0 track 1 place 1/3",                               # The first: nothing before.
            "0: 2396 [Piste 01.wav] 1/3 track 1 place 1/3",
            "[Piste 12.wav]",
            "1: 0 [] 0/0 track 3 place 0/0",                                # Another program: nothing,
            "1: 0 [] 0/0 track 3 place 0/0",                                # another disc: nothing,
            "1: 0 [] 0/0 track 3 place 0/0",                                # no audio disc: nothing,
            "1: 0 [] 0/0 track 3 place 0/0",                                # not given: nothing.
            "0 0",
            "1: 0 [] 0/0 track 2 place 0/0"])


class SourceTests(unittest.TestCase):
    def test_a_track_goes_to_pulsar(self):
        self.assertIn("} else if (action == XO_ACTION_TRACK) {" + NL + "            open_track();", MAIN)
        track = function(MAIN, "static void open_track(void) {" + NL)
        self.assertIn('xo_app_locate(key, "PULSAR.XOA", &player, &where)', track)
        self.assertLess(track.index('"CD AUDIO : PULSAR.XOA ABSENT DE LA CLE, LE LECTEUR DU NOYAU"'), track.index("play_track();"))  # Without it: as before.
        self.assertIn("if (!xo_disk_track_size(track)) {", track)                   # Not a sound track: the list again.
        self.assertIn("run_program(key, &player, XO_DISK_KEY, where, 1);", track)
        self.assertNotIn("media_played", track)                                     # Nothing of a disc is kept for "Reprendre".
        self.assertEqual(track.count("log_number(line,"), 2)                        # The journal: the track's number, no title.
        read = function(MAIN, "static u32 api_doc_read(u32 offset, void *out, u32 bytes) {")
        self.assertLess(read.index("if (document.source == DOCUMENT_TRACK) {"), read.index("document_volume()"))
        self.assertIn("document.program != serving || document.mounts != xo_disk_mounts()", read)       # Its program, its disc.
        self.assertIn("return track_piece(offset, (u8 *)out, bytes) ? 0u : bytes;", read)
        nxt = function(MAIN, "static u32 api_doc_next(int step, char *name, u32 capacity, u32 *where) {")
        self.assertLess(nxt.index("if (document.source == DOCUMENT_TRACK) return track_next(step, name, capacity, where);"),
                        nxt.index("document_volume()"))
        self.assertIn("#define DOCUMENT_TRACK 9u", MAIN)                            # No file's source (XO_DISK_KEY to XO_DISK_NAS).
        menu = (ROOT / "kernel/menu.c").read_text(encoding="utf-8")
        self.assertIn("if (menu.disc_audio && xo_files_input(XO_KEY_OK) == 4u) return XO_ACTION_TRACK;", menu)

    def test_a_disc_put_in_is_said(self):
        self.assertIn("disc_seen.due = 1;                  /* V1.79.0: and the menu says what was put in. */", MAIN)
        watch = function(MAIN, "static void disc_watch(void) {" + NL)
        self.assertIn("if (programs_open() || loop.app_running || loop.working || ui.resting || xo_menu_screen() == XO_MENU_FILES) {",
                      watch)                                                        # Never while something may use the drive.
        self.assertLess(watch.index("xo_menu_screen() == XO_MENU_FILES"), watch.index("xo_dvd_peek(&toc)"))
        # A disc that spins up: later (V1.82.2: after the tray moved, disc_heard says until when, tests/test_v1822.py).
        self.assertIn("if (disc_seen.from_boot ? code == XO_DVD_NOT_READY && disc_seen.tries < DISC_SEEN_TRIES", watch)
        self.assertIn("if (code != XO_DVD_OK) return;", watch)                      # No disc: nothing said.
        self.assertIn("if (disc_seen.from_boot || !xo_menu_disc(audio))", watch)    # There at power-on, or not on the main menu: a note.
        self.assertEqual(watch.count("xo_netlog_line("), 1)                         # The kind, never what the disc is.
        self.assertEqual(MAIN.count("    disc_watch();"), 1)
        self.assertIn("static void disc_watch(void) {}", MAIN)                      # The crash test's build: none.
        files = sorted((ROOT / "langues").glob("*.TXT"))
        self.assertEqual(len(files), 21)
        for path in files:
            self.assertIn(b"\nUn disque est dans le lecteur.=", path.read_bytes(), path.name)
        self.assertIn('#define XO_VERSION "V1.', (ROOT / "include/version.h").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()

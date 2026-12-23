"""V1.17.0 (M148), the user's "ok pour tout" and "les fichiers .wav doivent s'ouvrir aussi avec lecteur.xoa":

- the mouse plugged in after a power-on where the key went fast: the high-speed controller's other plugs
  are watched (kernel/ehci.c xo_ehci_watch, kernel/usb.c fast_watch), each given power and each device that
  arrives there handed to the ordinary controller, against tests/usb_sim.py's Ehci with EHCI 1.0's routing
  (4.2.2) and a plug given back without power, both read in the specification, neither observed;
- the programs' version 12 (include/xo_app.h): `orders` (the guide button's, and whether it waits behind)
  and `doc_next` (the folder's other sounds), checked in kernel/user.c and run here from kernel/main.c;
- LECTEUR.XOA: the folder's sounds one after the other, left and right, the triggers a minute, the guide's
  orders, playing on behind the menu without drawing or looking at the pad;
- the kernel's side: the player behind served for its sound, the guide's panel and the picture shown
  serving it too, its choices; WAV files to the player, the kernel's own player without it.

The player is compiled for the PC (tests/test_v1150.py): its logic, not its PowerPC code.
"""
import ctypes
import os
import re
import subprocess
import sys
import unittest
import vob_shim  # noqa: E402
from pathlib import Path

import test_ehci
import test_v1150
from native_video import OfProgram, load_renderer
from test_v1150 import (BEHIND, ENDED, HOST, MAIN, ORDER_NEW, ORDER_NEXT, ORDER_PAUSE, Kernel, function, link,
                        wav_file, zig_cc)
from usb_sim import EHCI, OHCI, Mouse

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from make_sounds import steps  # noqa: E402

LEFT, RIGHT, A, B = 0x0004, 0x0008, 0x1000, 0x2000
RATE = 22050


NAS_STUB = """/* V1.36.0: the network drive, absent here. */
__attribute__((unused)) static struct { u32 none; } nas;
__attribute__((unused)) static u32 xo_nas_generation(const void *drive) { (void)drive; return 0; }
__attribute__((unused)) static struct xo_fat *nas_volume_get(u32 *problem) { if (problem) *problem = 0; return 0; }
"""


def pure(hz, seconds, rate=RATE):
    """Mono, a tone of `hz`, a short fade at both ends: which song it is, by its pitch."""
    import math
    import struct
    frames, fade = int(rate * seconds), rate // 100
    return b"".join(struct.pack("<h", int(9000 * min(1.0, i / fade, (frames - 1 - i) / fade)
                                           * math.sin(2 * math.pi * hz * i / rate))) for i in range(frames))


def stereo(mono):
    return b"".join(mono[i:i + 2] * 2 for i in range(0, len(mono), 2))


SONGS = {name: pure(hz, 0.6) for name, hz in (("UN.WAV", 400), ("DEUX.WAV", 800), ("TROIS.WAV", 1200))}
FILES = {name: wav_file(RATE, 1, 16, pcm) for name, pcm in SONGS.items()}
GARBAGE = b"Ceci n'est pas un son, seulement des lettres. " * 300


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class FolderTests(test_v1150.PlayerBase):
    """The folder's sounds: one after the other, left and right, what cannot be played passed over."""

    def kernel(self, first, folder, **options):
        return Kernel(first, dict(folder)[first], folder=folder, **options)

    def test_one_after_the_other_without_a_silence(self):
        folder = list(FILES.items())
        seen = set()

        def driver(kernel):
            if kernel.polls % 8 == 0: seen.update(t for t in kernel.drawn_texts() if t.startswith("Pulsar"))
            return Kernel.until_the_end(kernel)
        kernel = self.play(self.kernel("UN.WAV", folder, driver=driver))
        self.assertEqual(kernel.opened, ["UN.WAV", "DEUX.WAV", "TROIS.WAV"])
        self.assertEqual(bytes(kernel.pcm), b"".join(stereo(pcm) for pcm in SONGS.values()))     # Each sample, once.
        self.assertTrue(kernel.says(ENDED))
        self.assertEqual(kernel.flushes, 1)                         # At the very end only.
        self.assertTrue({"Pulsar \xb7 1 / 3", "Pulsar \xb7 3 / 3"} <= seen, seen)

    def test_what_cannot_be_played_is_passed_over(self):
        folder = [("UN.WAV", FILES["UN.WAV"]), ("RIEN.MP3", GARBAGE), ("TROIS.WAV", FILES["TROIS.WAV"])]
        kernel = self.play(self.kernel("UN.WAV", folder))
        self.assertEqual(kernel.opened, ["UN.WAV", "RIEN.MP3", "TROIS.WAV"])
        self.assertEqual(bytes(kernel.pcm), stereo(SONGS["UN.WAV"]) + stereo(SONGS["TROIS.WAV"]))

    def test_right_then_left_then_left_again_three_seconds_in(self):
        long = {name: pure(hz, 5.0) for name, hz in (("UN.WAV", 400), ("DEUX.WAV", 800), ("TROIS.WAV", 1200))}
        folder = [(name, wav_file(RATE, 1, 16, pcm)) for name, pcm in long.items()]

        def driver(kernel):
            stage = getattr(kernel, "stage", 0)
            if stage == 0 and kernel.frames() >= RATE // 2:
                kernel.stage = 1
                return (1, RIGHT)                                   # TROIS.
            if stage == 1 and kernel.frames() >= RATE:
                kernel.stage = 2
                return (1, LEFT)                                    # Back to DEUX: TROIS was only begun.
            if stage == 2 and kernel.opened[-1] == "DEUX.WAV":
                kernel.stage, kernel.from_two = 3, kernel.frames()
            if stage == 3 and kernel.frames() - kernel.from_two >= 4 * RATE:
                kernel.stage, kernel.mark = 4, kernel.frames()
                return (1, LEFT)                                    # Four seconds in: DEUX from its start.
            if stage == 4 and kernel.frames() - kernel.mark >= RATE:
                return (1, B if kernel.polls % 2 else 0)
            return (1, 0)
        kernel = self.play(self.kernel("DEUX.WAV", folder, driver=driver))
        self.assertEqual(kernel.opened, ["DEUX.WAV", "TROIS.WAV", "DEUX.WAV"])
        start = stereo(long["DEUX.WAV"][:4000])
        again = bytes(kernel.pcm).find(start, kernel.mark * 4)
        self.assertGreaterEqual(again, kernel.mark * 4)
        self.assertLess(again - kernel.mark * 4, RATE * 4)           # Within what the queue held.
        self.assertEqual(bytes(kernel.pcm).find(start), 0)

    def test_left_on_the_first_starts_it_again_and_right_on_the_last_changes_nothing(self):
        folder = [("UN.WAV", wav_file(RATE, 1, 16, pure(400, 3.0)))]

        def driver(kernel):
            stage = getattr(kernel, "stage", 0)
            if stage == 0 and kernel.frames() >= RATE // 2:
                kernel.stage = 1
                return (1, RIGHT)
            if stage == 1:
                kernel.stage, kernel.mark = 2, kernel.frames()
                return (1, LEFT)
            return Kernel.until_the_end(kernel) if stage == 2 else (1, 0)
        kernel = self.play(self.kernel("UN.WAV", folder, driver=driver))
        self.assertEqual(kernel.opened, ["UN.WAV"])
        start = stereo(pure(400, 3.0)[:4000])
        self.assertGreater(bytes(kernel.pcm).find(start, kernel.mark * 4), 0)     # Heard again from its start.

    def test_right_when_only_unreadable_sounds_follow(self):
        song = pure(400, 2.0)
        folder = [("UN.WAV", wav_file(RATE, 1, 16, song)), ("RIEN.MP3", GARBAGE), ("COURT.FLAC", b"fLaC")]

        def driver(kernel):
            if not hasattr(kernel, "mark") and kernel.frames() >= RATE // 2:
                kernel.mark = kernel.frames()
                return (1, RIGHT)
            return Kernel.until_the_end(kernel)
        kernel = self.play(self.kernel("UN.WAV", folder, driver=driver))
        # Over there and back; and once more at its end (the folder may have changed meanwhile).
        self.assertEqual(kernel.opened, ["UN.WAV"] + ["RIEN.MP3", "COURT.FLAC", "RIEN.MP3", "UN.WAV"] * 2)
        self.assertTrue(kernel.says(ENDED))
        self.assertTrue(kernel.says("Pulsar \xb7 1 / 3"))
        self.assertGreaterEqual(kernel.frames(), len(song) // 2)                    # On where it was,
        self.assertLess(kernel.frames(), len(song) // 2 + RATE * 45 // 100)        # not from its start.

    def test_the_triggers_a_minute(self):
        source = steps(RATE, 12)

        def driver(kernel):
            if not hasattr(kernel, "mark") and kernel.frames() >= RATE * 5:
                kernel.mark = kernel.frames()
                kernel.lt = 255                                      # Back a minute: the start.
                return (1, 0)
            return Kernel.until_the_end(kernel)
        kernel = self.play(Kernel("ESCALIER.WAV", wav_file(RATE, 1, 16, source), driver=driver))
        self.assertGreater(bytes(kernel.pcm).find(stereo(source[:8000]), kernel.mark * 4), 0)
        self.assertGreaterEqual(kernel.frames(), kernel.mark + len(source) // 2)


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class OrderTests(test_v1150.PlayerBase):
    """The guide button's orders, and behind the menu."""

    def test_behind_it_plays_on_pauses_and_goes_to_the_next(self):
        one, two = pure(400, 3.0), pure(800, 1.0)
        folder = [("UN.WAV", wav_file(RATE, 1, 16, one)), ("DEUX.WAV", wav_file(RATE, 1, 16, two))]
        kernel = Kernel("UN.WAV", folder[0][1], folder=folder)
        log = {}

        def meanwhile(k):
            stage = log.setdefault("stage", 0)
            if stage == 0 and k.frames() >= RATE // 3:
                log.update(stage=1, behind_at=k.frames(), blits=k.blits_seen)
                k.behind = True                                      # Kept open: the menu in front.
            elif stage == 1 and k.frames() >= log["behind_at"] + RATE:
                log.update(stage=2, calls=0)
                k.order = ORDER_PAUSE
            elif stage == 2:
                log["calls"] += 1
                if log["calls"] == 5: log["paused_at"] = k.frames()
                if log["calls"] == 40:
                    log.update(stage=3, still=k.frames())
                    k.order = ORDER_PAUSE                            # Again: on.
            elif stage == 3 and k.frames() >= log["still"] + RATE // 2:
                log.update(stage=4)
                k.order = ORDER_NEXT
            elif stage == 4 and k.opened[-1] == "DEUX.WAV":
                log.update(stage=5, blits_behind=k.blits_seen)
                k.behind = False                                     # Back in front.
        kernel.on_orders = meanwhile
        self.play(kernel)
        self.assertEqual(log["stage"], 5)
        self.assertEqual(kernel.behind_looks, 0)                     # Neither the pad nor the image behind,
        self.assertEqual(log["blits_behind"], log["blits"])          # nothing drawn there,
        self.assertGreater(kernel.blits_seen, log["blits_behind"])   # all of it again in front.
        self.assertGreaterEqual(log["paused_at"], log["behind_at"] + RATE)   # Behind, it played on.
        self.assertEqual(log["still"], log["paused_at"])             # Paused: nothing given.
        self.assertEqual(kernel.opened, ["UN.WAV", "DEUX.WAV"])
        self.assertTrue(kernel.says("Pulsar \xb7 2 / 2"))
        self.assertTrue(kernel.says(ENDED))
        heard = bytes(kernel.pcm)
        self.assertEqual(heard[:log["paused_at"] * 4], stereo(one)[:log["paused_at"] * 4])
        self.assertTrue(heard.endswith(stereo(two)))

    def test_another_sound_opened_meanwhile(self):
        other = pure(1200, 0.5)
        kernel = Kernel("UN.WAV", FILES["UN.WAV"], folder=list(FILES.items()))

        def meanwhile(k):
            if not k.behind and not getattr(k, "done", False) and k.frames() >= RATE // 4:
                k.behind = True
            elif k.behind and not getattr(k, "done", False):
                k.done = True                                        # The browser opens AUTRE.WAV: brought back.
                k.folder, k.at = [("AUTRE.WAV", wav_file(RATE, 1, 16, other))], 0
                k.name, k.data = k.folder[0]
                k.behind, k.order = False, ORDER_NEW
        kernel.on_orders = meanwhile
        self.play(kernel)
        self.assertEqual(kernel.opened[-1:], ["AUTRE.WAV"])
        self.assertTrue(bytes(kernel.pcm).endswith(stereo(other)))
        self.assertTrue(kernel.says("Pulsar \xb7 1 / 1"))

    def test_another_sound_while_it_says_what_went_wrong(self):
        kernel = Kernel("RIEN.MP3", GARBAGE, folder=[("RIEN.MP3", GARBAGE)])

        def meanwhile(k):
            if not getattr(k, "done", False):
                k.done = True
                k.folder, k.at = [("UN.WAV", FILES["UN.WAV"])], 0
                k.name, k.data = k.folder[0]
                k.order = ORDER_NEW
        kernel.on_orders = meanwhile
        self.play(kernel)
        self.assertEqual(bytes(kernel.pcm), stereo(SONGS["UN.WAV"]))


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class DocNextTests(unittest.TestCase):
    """kernel/main.c's api_orders and api_doc_next, compiled as they stand, over a folder the test writes."""

    HARNESS = r"""
#include "xenonos.h"
#include "fat.h"
#include "disk.h"
#include "xo_app.h"
#define EXPORT __declspec(dllexport)
%s
static u32 put_in(char *out, u32 room, u32 n, const char *text) {
    if (n >= room) n = room - 1u;
    while (*text && n < room - 1u) out[n++] = *text++;
    out[n] = 0;
    return n;
}
enum { OPEN_NONE, OPEN_FRONT, OPEN_KEPT, OPEN_LOST };
static struct { u32 state, orders; } opened[XO_PROGRAMS];
static u32 serving, source, generation, mount_count, mounted = 1, lists, fail_list;
static struct xo_fat volume;
static struct xo_fat_entry folder[200];
static u32 entries, folder_cluster = 77;
u32 xo_disk_source(void) { return source; }
u32 xo_usb_storage_generation(void) { return generation; }
u32 xo_disk_mounts(void) { return mount_count; }
#define DOCUMENT_TRACK 9u                       /* V1.79.0: a track of an audio disc (never one here). */
#define DOCUMENT_DISC 10u                       /* V1.82.0: a PlayStation disc in the drive (never one here). */
static u32 disc_piece(u32 o, u8 *out, u32 b) { (void)o; (void)out; (void)b; return 1; }
static u32 track_piece(u32 o, u8 *out, u32 b) { (void)o; (void)out; (void)b; return 1; }       /* V1.80.0. */
static u32 track_next(int step, char *name, u32 capacity, u32 *where) { (void)step; (void)name; (void)capacity; (void)where; return 0; }
struct xo_fat *xo_disk_current(u32 *problem) { *problem = 0; return mounted ? &volume : 0; }
/* V1.17.1: a document on the key is read through the key itself. */
struct xo_fat *xo_disk_volume(u32 *problem) { if (problem) *problem = 0; return mounted ? &volume : 0; }
struct xo_fat *xo_disk_hard_document(u32 *problem) { if (problem) *problem = 0; return 0; }
u32 xo_fat_read(struct xo_fat *fs, u32 cluster, u32 size, u32 offset, u8 *out, u32 bytes, u32 *done) {
    (void)fs; (void)cluster; (void)size; (void)offset; (void)out; *done = 0; return bytes ? 1u : 0u;
}
u32 xo_fat_list(struct xo_fat *fs, u32 directory, u32 skip, struct xo_fat_entry *out, u32 max, u32 *count, u32 *more) {
    (void)fs;
    ++lists;
    *count = *more = 0;
    if (directory != folder_cluster || fail_list) return 1;
    for (u32 i = skip; i < entries && *count < max; ++i) out[(*count)++] = folder[i];
    *more = skip + *count < entries;
    return 0;
}
/* The browser's, as files.c says it (its own test: tests/test_v1150.py, BrowserTests). */
u32 xo_files_playable(const char *name) {
    u32 n = 0;
    while (name[n]) ++n;
    return !(n > 4 && name[n - 4] == '.' && name[n - 3] == 'T' && name[n - 2] == 'X' && name[n - 1] == 'T');
}
/* V1.19.0: the films (documents of VIDEO.XOA): none in these folders. */
u32 xo_files_watchable(const char *name) { (void)name; return 0; }
%s
%s
%s
EXPORT void test_folder(u32 index, const char *name, u32 directory, u32 cluster, u32 size) {
    struct xo_fat_entry *e = &folder[index];
    u32 n = 0;
    for (; name[n] && n + 1u < XO_FAT_NAME_BYTES; ++n) e->name[n] = name[n];
    e->name[n] = 0;
    e->directory = directory;
    e->cluster = cluster;
    e->size = size;
    if (index + 1u > entries) entries = index + 1u;
}
EXPORT void test_give(u32 program, const char *name, u32 cluster, u32 size) {
    document.given = 1;
    document.program = program;
    document.source = source;
    document.generation = generation;
    document.mounts = mount_count;
    document.cluster = cluster;
    document.size = size;
    document.folder = folder_cluster;
    u32 n = 0;
    for (; name[n] && n + 1u < XO_FAT_NAME_BYTES; ++n) document.name[n] = name[n];
    document.name[n] = 0;
}
EXPORT void test_world(u32 here, u32 g, u32 fail) { mounted = here; generation = g; fail_list = fail; }
EXPORT void test_serving(u32 program, u32 state) { serving = program; opened[program].state = state; }
EXPORT void test_order(u32 program, u32 order) { opened[program].orders = order; }
EXPORT u32 test_orders(void) { return api_orders(); }
EXPORT u32 test_next(int step, char *name, u32 capacity, u32 *where) { return api_doc_next(step, name, capacity, where); }
EXPORT u32 test_lists(void) { return lists; }
EXPORT u32 test_cluster(void) { return document.cluster; }
EXPORT u32 test_read(u32 offset, void *out, u32 bytes) { return api_doc_read(offset, out, bytes); }
"""

    @classmethod
    def setUpClass(cls):
        room = MAIN[MAIN.index("#define ROOM(out)"):]
        room = room[:room.index("\n#define put_hex(")]
        room = room.replace("static u32 put_hex_in(char *out, u32 room, u32 n, u32 value, u32 digits);\n", "") \
                   .replace("static u32 put_dec_in(char *out, u32 room, u32 n, u32 value);\n", "") \
                   .replace("static void log_number_in(char *out, u32 room, const char *label, u32 value, "
                            "const char *tail);\n", "")
        record = MAIN[MAIN.index("static struct {\n    u32 given, program;"):]
        record = record[:record.index("} document;") + len("} document;")]
        record = vob_shim.TEXT + record                  # V1.40.0: a DVD's film.
        part = NAS_STUB + MAIN[MAIN.index("/* V1.15.0: the document (version 11)."):MAIN.index("/* V1.15.0: sound made by a program")]
        head = "static u32 api_doc_next(int step, char *name, u32 capacity, u32 *where) {"
        new = MAIN[MAIN.index("/* V1.17.0: the guide button's last order, given once"):MAIN.index(head)] + function(MAIN, head)
        HOST.mkdir(parents=True, exist_ok=True)
        source = HOST / "v1170_folder.c"
        source.write_text(cls.HARNESS % (room, record, part, new), encoding="utf-8")
        zig_cc(source, HOST / "v1170_folder.obj")
        cls.lib = link(HOST / "v1170_folder.dll", [HOST / "v1170_folder.obj"],
                       ["test_folder", "test_give", "test_world", "test_serving", "test_order", "test_orders",
                        "test_next", "test_lists", "test_cluster"])
        for name in ("test_orders", "test_next", "test_lists", "test_cluster"):
            getattr(cls.lib, name).restype = ctypes.c_uint32
        cls.lib.test_next.argtypes = [ctypes.c_int32, ctypes.c_char_p, ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32)]

    def setUp(self):
        lib = self.lib
        names = [("MUSIQUE", 1, 50, 0), ("A.MP3", 0, 10, 100), ("NOTES.TXT", 0, 11, 101), ("B.WAV", 0, 12, 102)]
        names += [("C%02d.FLAC" % i, 0, 20 + i, 200 + i) for i in range(40)]         # Read 16 at a time.
        for index, (name, directory, cluster, size) in enumerate(names):
            lib.test_folder(index, name.encode(), directory, cluster, size)
        lib.test_world(1, 5, 0)
        lib.test_give(1, b"B.WAV", 12, 102)
        lib.test_serving(1, 1)
        self.name = ctypes.create_string_buffer(64)
        self.where = (ctypes.c_uint32 * 2)()

    def next(self, step, capacity=64):
        size = self.lib.test_next(step, self.name, capacity, self.where)
        return size, self.name.value.decode(), list(self.where)

    def test_the_folders_sounds_in_its_order(self):
        self.assertEqual(self.next(0), (102, "B.WAV", [2, 42]))      # Neither the folder nor the text.
        self.assertEqual(self.next(-1), (100, "A.MP3", [1, 42]))
        self.where[0] = self.where[1] = 0
        self.assertEqual(self.next(-1)[0], 0)                        # None before the first:
        self.assertEqual(list(self.where), [0, 0])                   # nothing written,
        self.assertEqual(self.next(0)[:2], (100, "A.MP3"))           # the document unchanged.
        self.assertEqual(self.next(1)[:2], (102, "B.WAV"))
        for i in range(40):
            self.assertEqual(self.next(1), (200 + i, "C%02d.FLAC" % i, [3 + i, 42]))
        self.assertEqual(self.next(1)[0], 0)
        self.assertEqual(self.lib.test_cluster(), 59)
        self.assertEqual(self.next(0, capacity=4)[:2], (239, "C39"))  # Cut, with its zero.

    def test_only_its_program_and_only_where_it_was(self):
        self.lib.test_serving(0, 1)
        self.assertEqual(self.next(1)[0], 0)
        self.lib.test_serving(1, 1)
        self.lib.test_world(1, 6, 0)                                 # The key came back.
        self.assertEqual(self.next(1)[0], 0)
        self.lib.test_world(0, 5, 0)                                 # Nothing mounted.
        self.assertEqual(self.next(1)[0], 0)
        self.lib.test_world(1, 5, 1)                                 # The folder cannot be read.
        self.assertEqual(self.next(1)[0], 0)
        self.lib.test_world(1, 5, 0)
        self.lib.test_give(1, b"B.WAV", 99, 102)                     # Not there any more (another cluster).
        self.assertEqual(self.next(1)[0], 0)
        self.assertEqual(self.lib.test_next(1, None, 64, self.where), 0)
        self.assertEqual(self.lib.test_next(1, self.name, 64, None), 0)

    def test_the_folder_is_read_twice_at_most(self):
        before = self.lib.test_lists()
        self.next(1)
        self.assertLessEqual(self.lib.test_lists() - before, 2 * 3)  # 44 entries: 3 pieces a pass.

    def test_the_orders_given_once_and_behind(self):
        lib = self.lib
        lib.test_serving(1, 1)                                       # In front.
        lib.test_order(1, ORDER_NEXT)
        self.assertEqual(lib.test_orders(), ORDER_NEXT)
        self.assertEqual(lib.test_orders(), 0)                       # Once.
        lib.test_serving(1, 2)                                       # Kept, behind the menu.
        self.assertEqual(lib.test_orders(), BEHIND)
        lib.test_order(1, ORDER_PAUSE)
        self.assertEqual(lib.test_orders(), BEHIND | ORDER_PAUSE)
        lib.test_order(0, ORDER_PAUSE)
        self.assertEqual(lib.test_orders(), BEHIND)                  # Another program's are its own.


BEHIND_SOURCE = r"""
#include <stdio.h>
#include <stdlib.h>
#include "xenonos.h"
#include "xo_app.h"
#include "pad.h"
#include "smp.h"
@CALLS@
enum { OPEN_NONE, OPEN_FRONT, OPEN_KEPT, OPEN_LOST };
static struct { u32 state; } opened[XO_PROGRAMS];
static struct { u32 given, program, game; } document;    /* V1.26.0: a game is no player. */
static struct { u32 uptime_ms; } loop;
static struct { u32 noted, since; } behind_sleep[XO_PROGRAMS];
static u32 serving = 7;
/* Each program's requests in order (the call, its first value), and what came back. */
static u32 asks[XO_PROGRAMS][32][2], asked[XO_PROGRAMS], answered[XO_PROGRAMS], answers[XO_PROGRAMS][32];
static u32 served[64][2], served_count;
static struct xo_pad_state pad;
static struct xo_app_mouse mouse;
#define CHECK(c) do { if (!(c)) { printf("FAIL %d\n", __LINE__); exit(3); } } while (0)
u32 xo_smp_asked(u32 program, u32 *call, u32 values[XO_SMP_ASK_VALUES]) {
    if (answered[program] >= asked[program]) return 0;
    *call = asks[program][answered[program]][0];
    for (u32 i = 0; i < XO_SMP_ASK_VALUES; ++i) values[i] = 0;
    values[0] = *call == CALL_PAD ? (u32)&pad : *call == CALL_MOUSE ? (u32)&mouse : asks[program][answered[program]][1];
    return 1;
}
void xo_smp_answer(u32 program, u32 answer) { answers[program][answered[program]++] = answer; }
static u32 serve(u32 call, const u32 *values) {
    (void)values;
    served[served_count][0] = serving;
    served[served_count++][1] = call;
    return 100u + call;
}
static void ask(u32 program, u32 call, u32 value) {
    asks[program][asked[program]][0] = call;
    asks[program][asked[program]++][1] = value;
}
static void world(u32 state0, u32 state1, u32 given, u32 holder) {
    opened[0].state = state0;
    opened[1].state = state1;
    document.given = given;
    document.program = holder;
    for (u32 p = 0; p < XO_PROGRAMS; ++p) asked[p] = answered[p] = 0;
    served_count = 0;
}
@KERNEL@
int main(void) {
    /* An ordinary program behind: what it always had, one a turn; nothing of the player's. */
    world(OPEN_KEPT, OPEN_NONE, 0, 0);
    ask(0, CALL_UPTIME, 0);
    ask(0, CALL_FILE_READ, 0);
    serve_behind();
    CHECK(answered[0] == 1 && served_count == 1 && served[0][0] == 0 && served[0][1] == CALL_UPTIME && serving == 7);
    serve_behind();
    CHECK(answered[0] == 2 && answers[0][1] == 100u + CALL_FILE_READ);
    u32 never[] = {CALL_SOUND_PCM, CALL_SOUND_WAITING, CALL_DOC_READ, CALL_DOC_NEXT, CALL_ORDERS, CALL_PAD, CALL_GFX_BLIT,
                   CALL_PUTS, CALL_MOUSE};
    for (u32 i = 0; i < sizeof(never) / sizeof(never[0]); ++i) {
        world(OPEN_KEPT, OPEN_NONE, 1, 1);                      /* The document is the other's. */
        ask(0, never[i], 0);
        serve_behind();
        serve_media();
        CHECK(answered[0] == 0 && served_count == 0);
    }
    /* The player behind: its sound, document, orders, up to eight a turn; its pad (V1.22.0: and its mouse)
     * empty, its drawing let go. */
    world(OPEN_NONE, OPEN_KEPT, 1, 1);
    u32 calls[] = {CALL_ORDERS, CALL_SOUND_PCM, CALL_SOUND_WAITING, CALL_PAD, CALL_DOC_READ, CALL_GFX_BLIT,
                   CALL_GFX_PRESENT, CALL_DOC_NEXT, CALL_DOC_NAME, CALL_SAVE_WRITE, CALL_MOUSE};
    for (u32 i = 0; i < 11u; ++i) ask(1, calls[i], 0);
    for (u32 i = 0; i < sizeof(pad); ++i) ((u8 *)&pad)[i] = 0xff;
    for (u32 i = 0; i < sizeof(mouse); ++i) ((u8 *)&mouse)[i] = 0xff;
    serve_behind();
    CHECK(answered[1] == 8);
    serve_behind();
    CHECK(answered[1] == 11);
    for (u32 i = 0; i < 11u; ++i)
        CHECK(answers[1][i] == (calls[i] == CALL_PAD || calls[i] == CALL_MOUSE || calls[i] == CALL_GFX_BLIT
                                || calls[i] == CALL_GFX_PRESENT ? 0u : 100u + calls[i]));
    CHECK(served_count == 7);                                   /* Neither the pad, the mouse nor the drawing reached serve. */
    for (u32 i = 0; i < served_count; ++i)
        CHECK(served[i][0] == 1 && served[i][1] != CALL_PAD && served[i][1] != CALL_MOUSE && served[i][1] != CALL_GFX_BLIT);
    CHECK(pad.connected == 0 && pad.buttons == 0 && pad.lt == 0 && pad.ry == 0);
    CHECK(mouse.buttons == 0 && mouse.x == 0 && mouse.y == 0 && mouse.wheel == 0);
    /* Nor anything else of the screen, the text, the 3D: it waits. */
    world(OPEN_NONE, OPEN_KEPT, 1, 1);
    ask(1, CALL_PUTS, 0);
    ask(1, CALL_UPTIME, 0);
    serve_behind();
    CHECK(answered[1] == 0);
    /* Another program in front: its sound is refused (none taken), the rest still answered. */
    world(OPEN_FRONT, OPEN_KEPT, 1, 1);
    ask(1, CALL_SOUND_PCM, 0);
    ask(1, CALL_SOUND_WAITING, 0);
    serve_behind();
    CHECK(answered[1] == 2 && answers[1][0] == 0 && served_count == 1 && served[0][1] == CALL_SOUND_WAITING);
    /* Its wait: answered once its time has come, the turn ends meanwhile. */
    world(OPEN_NONE, OPEN_KEPT, 1, 1);
    loop.uptime_ms = 1000;
    ask(1, CALL_SLEEP, 50);
    ask(1, CALL_ORDERS, 0);
    serve_behind();
    CHECK(answered[1] == 0);
    loop.uptime_ms = 1049;
    serve_behind();
    CHECK(answered[1] == 0);
    loop.uptime_ms = 1050;
    serve_behind();
    CHECK(answered[1] == 2);
    /* The guide's panel over the player in front: served, its sound taken; another behind served too. */
    world(OPEN_KEPT, OPEN_FRONT, 1, 1);
    ask(1, CALL_SOUND_PCM, 0);
    ask(1, CALL_GFX_BLIT, 0);
    ask(0, CALL_UPTIME, 0);
    serve_media();
    CHECK(answered[1] == 2 && answers[1][0] == 100u + CALL_SOUND_PCM && answers[1][1] == 0 && answered[0] == 1);
    /* An ordinary program in front is not served there. */
    world(OPEN_NONE, OPEN_FRONT, 0, 0);
    ask(1, CALL_UPTIME, 0);
    serve_media();
    CHECK(answered[1] == 0);
    /* V1.17.1, while a picture is read and prepared: the player behind alone. */
    world(OPEN_KEPT, OPEN_NONE, 0, 0);
    ask(0, CALL_UPTIME, 0);
    serve_player();
    CHECK(answered[0] == 0);
    world(OPEN_KEPT, OPEN_NONE, 1, 0);
    ask(0, CALL_SOUND_PCM, 0);
    ask(0, CALL_DOC_READ, 0);
    serve_player();
    CHECK(answered[0] == 2 && answers[0][0] == 100u + CALL_SOUND_PCM);
    printf("ALL GOOD\n");
    return 0;
}
"""

BEHIND_FAULTS = [
    ("the player one request a turn", "turn < (media ? 8u : 1u)", "turn < 1u"),
    ("an ordinary one eight a turn", "turn < (media ? 8u : 1u)", "turn < 8u"),
    ("an ordinary one served as the player", "behind_may(call) || (media && media_behind_may(call))",
     "behind_may(call) || media_behind_may(call)"),
    ("its pad not emptied", "state[i] = 0;", "state[i] = state[i];"),
    ("its drawing done", "(media && call >= CALL_GFX_START && call <= CALL_GFX_END) || ", ""),
    ("its sound over another program's", "(call == CALL_SOUND_PCM && other_in_front(program))", "0"),
    ("the panel stops the music", "media_program(p)) serve_aside(p);", "media_program(p)) {}"),
    ("any program in front served by the panel", "opened[p].state == OPEN_FRONT && media_program(p)",
     "opened[p].state == OPEN_FRONT"),
    ("the player's pad left waiting", " || call == CALL_PAD || call == CALL_MOUSE\n", " || call == CALL_MOUSE\n"),
    ("the player's mouse left waiting", " || call == CALL_PAD || call == CALL_MOUSE\n", " || call == CALL_PAD\n"),
    ("its mouse given what the program had", "call == CALL_PAD ? sizeof(struct xo_pad_state) : sizeof(struct xo_app_mouse)",
     "sizeof(struct xo_pad_state) - sizeof(struct xo_pad_state)"),
    ("its text answered", "|| (call >= CALL_GFX_START && call <= CALL_GFX_END);",
     "|| (call >= CALL_GFX_START && call <= CALL_GFX_END) || call == CALL_PUTS;"),
    ("served as the kernel", "        serving = program;                      /* Whose memory, files and save. */\n", ""),
    ("a picture's wait serves any program behind", "    if (media_program(program)) serve_aside(program);",
     "    serve_aside(program);"),
    ("a picture's wait serves nothing", "    if (media_program(program)) serve_aside(program);", ""),
]


def build_behind(name, change=None):
    main = MAIN
    start = main.index("enum {\n    CALL_CLEAR = 1")
    calls = main[start:main.index("};", start) + 2]
    media = re.search(r"static u32 media_program\(u32 program\) \{[^\n]*\}\n", main).group(0)
    media = "static u32 radio_program(u32 program) { (void)program; return 0; }   /* V1.88.0: no radio here. */\n" + media
    start = main.index("/* The program that waits behind the menu, or XO_PROGRAMS. */")
    end = main.index("static void serve_media(void) {", start)
    kernel = media + main[start:end] + function(main, "static void serve_media(void) {")
    if change:
        assert kernel.count(change[0]) == 1, change[0]
        kernel = kernel.replace(*change)
    out = HOST
    out.mkdir(parents=True, exist_ok=True)
    source, program = out / (name + ".c"), out / (name + ".exe")
    source.write_text(BEHIND_SOURCE.replace("@CALLS@", calls).replace("@KERNEL@", kernel), encoding="utf-8")
    result = subprocess.run([test_v1150.find_zig(), "cc", "-target", "x86-windows-gnu", "-O1", "-w", "-I",
                             str(ROOT / "include"), str(source), "-o", str(program)], capture_output=True, text=True)
    assert not result.returncode, result.stderr[-3000:]
    return program


@unittest.skipUnless(os.name == "nt", "a Windows program")
class BehindServiceTests(unittest.TestCase):
    """kernel/main.c's serve_aside, serve_behind and serve_media, compiled as they stand (32 bits: the
    requests' values are addresses), against programs that ask what the test says; then each rule taken out."""

    def run_model(self, program):
        result = subprocess.run([str(program)], capture_output=True, text=True, timeout=60)
        return result.returncode, result.stdout

    def test_who_is_answered_behind(self):
        self.assertEqual(self.run_model(build_behind("v1170_behind")), (0, "ALL GOOD\n"))

    def test_each_rule_taken_out_is_seen(self):
        names = [fault[0] for fault in BEHIND_FAULTS]
        self.assertEqual(len(set(names)), len(names))
        for number, (name, *change) in enumerate(BEHIND_FAULTS):
            with self.subTest(name):
                code, said = self.run_model(build_behind("v1170_behind_fault%d" % number, change))
                self.assertEqual(code, 3, (name, said))


class RequestTests(unittest.TestCase):
    """Version 12's two requests, as kernel/user.c checks them."""

    SHIFT, BASE, END = 0x30000000, 0x00400000, 0x00800000

    setUp = test_v1150.RequestTests.setUp
    check = test_v1150.RequestTests.check

    def test_the_two_requests(self):
        header = (ROOT / "include/xo_app.h").read_text(encoding="utf-8")
        names = re.findall(r"XO_REQUEST_\w+", header[header.index("XO_REQUEST_TASKS"):].split("};")[0])
        orders, doc_next = (65 + names.index("XO_REQUEST_" + n) for n in ("ORDERS", "DOC_NEXT"))
        self.assertEqual((orders, doc_next), (76, 77))
        low, top = self.SHIFT + self.BASE, self.SHIFT + self.END
        self.assertIsNotNone(self.check(orders))
        for step in (0, 1, 0xffffffff):
            self.assertEqual(self.check(doc_next, step, low + 8, 256, low + 0x100)[:4],
                             [step, self.BASE + 8, 256, self.BASE + 0x100])
        for bad in ((2, low + 8, 256, low + 0x100), (0xfffffffe, low + 8, 256, low + 0x100),
                    (1, low + 8, 0, low + 0x100), (1, low + 8, 4097, low + 0x100), (1, top - 100, 256, low + 0x100),
                    (1, 0, 256, low + 0x100), (1, low + 8, 256, low + 0x102), (1, low + 8, 256, top - 4),
                    (1, low + 8, 256, self.BASE)):
            self.assertIsNone(self.check(doc_next, *bad), [hex(v) for v in bad])


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class MouseLaterTests(unittest.TestCase):
    """The fast key's controller: a device plugged in later on one of its other plugs reaches the
    ordinary controller (the console: the mouse only worked after a power-on with it)."""

    setUp = test_ehci.FastKeyTests.setUp
    tearDown = test_ehci.FastKeyTests.tearDown
    key = test_ehci.FastKeyTests.key
    boot = test_ehci.FastKeyTests.boot
    fast = test_ehci.FastKeyTests.fast
    file = test_ehci.FastKeyTests.file
    lines = test_ehci.FastKeyTests.lines

    @classmethod
    def setUpClass(cls):
        cls.lib = load_renderer()

    def polls(self, count):
        for _ in range(count):
            self.sim.delay(5)
            self.lib.xo_usb_poll()

    def key_writes(self, ehci):
        return [value for off, value in ehci.writes if off == 0x64 + 4 * 1]

    def test_unplugged_then_plugged_again_beside_the_key(self):
        ehci, ohci = self.sim.devices[EHCI[0]], self.sim.devices[OHCI[0]]
        ehci.routing = True                                         # EHCI 1.0, 4.2.2.
        key = self.key()
        self.boot()
        self.assertEqual(self.fast()[0], test_ehci.OK)
        written = len(self.key_writes(ehci))
        first = Mouse()
        ohci.plug(2, first, low_speed=True)                          # On a plug given back at the switch:
        self.polls(1)
        self.assertEqual(first.configured, 1)                        # seen, as before.
        ohci.unplug(2)
        self.polls(1)
        self.assertTrue(ohci.away[2])                                # The plug went back to the fast controller.
        mouse = Mouse()
        ohci.plug(2, mouse, low_speed=True)
        self.polls(1)
        self.assertEqual(mouse.configured, 0)                        # Unseen there, until the watch's turn:
        self.polls(10)
        self.assertEqual(mouse.configured, 1)                        # given back, found.
        self.assertIn("USB RAPIDE : PRISE 3 RENDUE AU CONTROLEUR ORDINAIRE", [l.strip() for l in self.lines()])
        self.assertTrue(key.fast)
        self.assertEqual(self.file(), self.big)
        self.assertEqual(len(self.key_writes(ehci)), written)        # The key's plug never touched.

    def test_a_plug_given_back_without_power(self):
        ehci, ohci = self.sim.devices[EHCI[0]], self.sim.devices[OHCI[0]]
        key = self.key()
        self.boot()
        self.assertEqual(self.fast()[0], test_ehci.OK)
        ehci.portsc[3], ohci.dark[3] = 0x2000, True                  # As the console may leave an empty plug.
        mouse = Mouse()
        ohci.plug(3, mouse, low_speed=True)
        self.polls(1)
        self.assertEqual(mouse.configured, 0)
        self.polls(10)
        self.assertIn((0x64 + 4 * 3, 0x3000), ehci.writes)          # Powered, still the companion's,
        self.assertEqual(mouse.configured, 1)                        # and the mouse is found.
        self.assertTrue(key.fast)
        self.assertEqual(self.file(), self.big)

    def test_what_each_plug_said_once_in_the_journal(self):
        self.key()
        self.boot()
        self.assertEqual(self.fast()[0], test_ehci.OK)
        self.lib.xo_console_home()
        self.lib.xo_console_clear_below()
        self.polls(15)
        said = [line.strip() for line in self.lines() if line.strip().startswith("USB RAPIDE : PRISES")]
        self.assertEqual(len(said), 1, self.lines())
        self.assertEqual(len(said[0].split()), 4 + 4)                # Four plugs, eight digits each.
        self.assertLess(len(said[0]), 100)

    def test_nothing_while_the_key_is_not_fast(self):
        self.key(high_speed=False)
        self.boot()
        self.assertEqual(self.fast()[0], test_ehci.NO_DEVICE)
        ehci = self.sim.devices[EHCI[0]]
        before = len(ehci.writes)
        self.polls(12)
        self.assertEqual(len(ehci.writes), before)


class FormTests(unittest.TestCase):
    """What the code must keep saying."""

    def test_version_12(self):
        header = (ROOT / "include/xo_app.h").read_text(encoding="utf-8")
        self.assertRegex(header, r"#define XO_API_VERSION (1[2-9]|[2-9][0-9])u")              # 12, or later (V1.20.0: 13).
        self.assertTrue(header.index("u32 (*sound_waiting)(void);") < header.index("u32 (*orders)(void);")
                        < header.index("u32 (*doc_next)(int step, char *name, u32 capacity, u32 *where);"))
        self.assertIn("xo_user_waiting, xo_user_orders, xo_user_doc_next", header)     # V1.21.0: more after.
        for table, prefix in (("static struct xo_api api = {", "api_"), ("static struct xo_api remote_api = {", "remote_")):
            body = MAIN[MAIN.index(table):]
            body = body[:body.index("};")]
            self.assertIn(prefix + "sound_waiting, " + prefix + "orders, " + prefix + "doc_next", body)   # V1.21.0: more after.
        serve = function(MAIN, "static u32 serve(u32 call, const u32 *v) {")
        for call in ("CALL_ORDERS", "CALL_DOC_NEXT"):
            self.assertIn("case " + call + ":", serve)
            self.assertIn("XO_REQUEST_" + call[5:] + " == " + call, MAIN)
        lecteur = (ROOT / "apps/lecteur/main.c").read_text(encoding="utf-8")
        self.assertIn("#define XO_APP_NEEDS 12", lecteur)

    def test_the_program_behind_and_its_music(self):
        behind = function(MAIN, "static u32 behind_may(u32 call) {")
        for word in ("DOC", "PCM", "PAD", "GFX", "ORDERS"):
            self.assertNotIn(word, behind)                           # An ordinary program behind: as before.
        media = function(MAIN, "static u32 media_behind_may(u32 call) {")
        for call in ("CALL_SOUND_PCM", "CALL_SOUND_WAITING", "CALL_DOC_NAME", "CALL_DOC_READ", "CALL_DOC_NEXT",
                     "CALL_ORDERS", "CALL_PAD", "CALL_GFX_START", "CALL_GFX_END", "CALL_MOUSE"):
            self.assertIn(call, media)
        for call in ("CALL_SAVE", "CALL_IMAGE", "CALL_G3D", "CALL_TASK", "CALL_PLAYER_PAD", "CALL_PUTS"):
            self.assertNotIn(call, media)
        aside = function(MAIN, "static void serve_aside(u32 program) {")
        self.assertIn("u32 media = media_program(program);", aside)
        self.assertIn("turn < (media ? 8u : 1u)", aside)
        self.assertIn("behind_may(call) || (media && media_behind_may(call))", aside)
        self.assertIn("if (media && (call == CALL_PAD || call == CALL_MOUSE)) {", aside)                       # Its pad says nothing,
        self.assertIn("state[i] = 0;", aside)
        self.assertIn("(media && call >= CALL_GFX_START && call <= CALL_GFX_END)", aside)   # its drawing let go,
        self.assertIn("(call == CALL_SOUND_PCM && other_in_front(program))", aside)  # its sound refused then.
        self.assertIn("static u32 media_program(u32 program) { return program < XO_PROGRAMS && ((document.given && document.program == program "
                      "&& !document.game) || radio_program(program)); }", MAIN)      # V1.26.0: a game's emulator is no player.
        panel = function(MAIN, "static u32 panel(struct xo_shell_panel *p, u32 helper) {")
        self.assertIn("serve_media();", panel)
        self.assertIn("serve_media();", function(MAIN, "static u32 picture_progress(void) {"))
        self.assertIn("#define XO_SHELL_PANEL_CHOICES 8u", (ROOT / "include/shell.h").read_text(encoding="utf-8"))   # V1.88.0.

    def test_the_guides_choices(self):
        kept = function(MAIN, "static void kept_panel(void) {")
        for text in ('"Revenir au lecteur"', '"Pause ou reprise"', 'media_next(program)', '"Arr\\xeater le lecteur"',
                     "panel_about(&p, program, 1);", "XO_ORDER_PAUSE + (chosen - 2u)"):
            self.assertIn(text, kept)
        front = function(MAIN, "static u32 program_panel(u32 program, u32 helper) {")
        for text in ("media = media_program(program)", "PANEL_PAUSE", "PANEL_NEXT", "PANEL_PREVIOUS"):
            self.assertIn(text, front)
        attend = function(MAIN, "static u32 attend_program(u32 program, u32 helper, u32 *leave) {")
        self.assertIn("if (chosen >= PANEL_PAUSE) opened[program].orders = XO_ORDER_PAUSE + (chosen - PANEL_PAUSE);",
                      attend)
        self.assertIn("opened[program].orders = XO_ORDER_NONE;",
                      function(MAIN, "static void run_program(struct xo_fat *fs, const struct xo_fat_entry *file, "
                                     "u32 source, u32 directory, u32 media) {"))

    def test_wav_files_go_to_the_player_or_the_kernels_own(self):
        files = (ROOT / "kernel/files.c").read_text(encoding="utf-8")
        self.assertIn("u32 xo_files_playable(const char *name) { return name && (media(name) || xo_wav_is(name)); }",
                      files)
        self.assertIn("} else if (!entry->directory && xo_files_playable(entry->name)) {", files)
        media = function(MAIN, "static void open_media(void) {")
        self.assertLess(media.index("if (file && !file->directory && xo_wav_is(file->name)) {"),
                        media.index("xo_files_after_picture(XO_FILES_NO_PLAYER);"))
        self.assertIn("play_file();", media)
        # A player waiting behind takes the new sound: its document changed, the order, back in front.
        waiting = media[media.index("u32 waiting = waiting_program();"):media.index("if (!file || file->directory || !key")]
        for text in ("document.folder = xo_files_directory();", "opened[waiting].orders = XO_ORDER_NEW;",
                     "bring_back(waiting);", "front(waiting, 0);"):
            self.assertIn(text, waiting)

    def test_the_watch_is_the_kernels_only(self):
        ehci = (ROOT / "kernel/ehci.c").read_text(encoding="utf-8")
        watch = ehci[ehci.index("#ifndef XO_IN_LOADER\n/* V1.17.0"):]
        self.assertLess(watch.index("u32 xo_ehci_watch(u32 keep, u32 *states) {"), watch.index("#endif"))
        body = function(ehci, "u32 xo_ehci_watch(u32 keep, u32 *states) {")
        self.assertIn("if (port == keep || status == 0xffffffffu) continue;", body)
        self.assertIn("set(at, (status | PORT_POWER) & ~(PORT_ENABLED | PORT_CHANGES));", body)
        self.assertIn("xo_ehci_release(port);", body)
        usb = (ROOT / "kernel/usb.c").read_text(encoding="utf-8")
        poll = function(usb, "void xo_usb_poll(void) {")
        self.assertIn("fast_watch();", poll[poll.index("#ifndef XO_IN_LOADER"):])
        for text in ("USB RAPIDE : PRISES", "USB RAPIDE : PRISE ", " RENDUE AU CONTROLEUR ORDINAIRE"):
            self.assertIn(text, usb)
        self.assertLess(len("USB RAPIDE : PRISES") + 4 * 9, 100)

    def test_the_journal_lines_fit(self):
        for text in ("LECTEUR : UN AUTRE SON EST DONNE AU LECTEUR QUI ATTENDAIT",
                     "USB RAPIDE : PRISE 4 RENDUE AU CONTROLEUR ORDINAIRE"):
            self.assertLess(len(text), 100)


if __name__ == "__main__":
    unittest.main()

"""V1.23.7 (the review of the kernel, the user's "Continue l'amélioration du noyau"): the network of programs.

A segment that followed a lost one was thrown away and came again with all that followed it
(kernel/sock.c, point f of the review). It is now kept where it will be read, in the ring past what is
missing (four stretches at most), and what is expected is said once for each such segment (three times at
most), so that the other side sends the missing one without waiting.

Here the test is the server of one connection, against the kernel's own sock.c built as a library:
segments in any order, twice, astride, old, past the ring's room, more stretches than places, the end
seen ahead, a server that lies about its end; what the program has not read is never written over. Every
rule taken out on purpose is noticed. And against a server that sends again as a real one does, a page with
one segment lost in twenty-five: how long it takes, with what came ahead kept and as before."""
import ctypes
import os
from pathlib import Path
import random
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
sys.path.insert(0, str(ROOT / "tests"))
from build import find_zig  # noqa: E402
import test_v1210  # noqa: E402
from test_v1210 import ACK, ENDED, EXPORTS, FIN, OPEN, OWNER, RST, SERVER, World, tcp_segment  # noqa: E402

SOCK = (ROOT / "kernel/sock.c").read_text(encoding="utf-8")
STREAM = random.Random(1237).randbytes(400000)
NL = chr(10)
_BUILT = {}


def variant(name, old, new):
    """kernel/sock.c with one rule changed, as a library of its own."""
    if name in _BUILT:
        return _BUILT[name]
    assert SOCK.count(old) == 1, old
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source = out / ("v1237-%s-%d.c" % (name, os.getpid()))
    source.write_text(SOCK.replace(old, new), encoding="utf-8", newline=NL)
    objects = []
    for path in (ROOT / "kernel/net.c", ROOT / "kernel/dns.c", source):
        obj = out / ("v1237-%s-%s-%d.obj" % (name, path.stem[:8], os.getpid()))
        result = subprocess.run([find_zig(), "clang", "--target=x86_64-pc-windows-msvc", "-ffreestanding",
                                 "-fno-builtin", "-fno-stack-protector", "-nostdinc", "-std=c11", "-Os", "-w",
                                 "-I", str(ROOT / "include"), "-c", str(path), "-o", str(obj)],
                                capture_output=True, text=True)
        assert not result.returncode, result.stderr[-3000:]
        objects.append(str(obj))
    dll = out / ("v1237-%s-%d.dll" % (name, os.getpid()))
    result = subprocess.run([find_zig(), "lld-link", "/dll", "/noentry", "/nodefaultlib", "/machine:x64",
                             "/out:" + str(dll), *("/export:" + e for e in EXPORTS), *objects],
                            capture_output=True, text=True)
    assert not result.returncode, result.stdout[-3000:] + result.stderr[-3000:]
    lib = ctypes.CDLL(str(dll))
    for export, (restype, argtypes) in EXPORTS.items():
        function = getattr(lib, export)
        function.restype, function.argtypes = restype, argtypes
    _BUILT[name] = lib
    return lib


def check(right, what):
    if not right:
        raise AssertionError(what)


class Link:
    """One connection opened to a server that says nothing by itself: the test is the server."""

    def __init__(self, lib=None):
        test_v1210.library()
        saved = test_v1210._LIB[:]
        if lib is not None: test_v1210._LIB[:] = [lib]
        try:
            self.w = World(unittest.TestCase())
        finally:
            test_v1210._LIB[:] = saved
        self.w.listen[(SERVER, 443)] = (b"", False)
        self.c = self.w.open("example.com")
        self.w.run(100)
        check(self.w.state(self.c) == OPEN, "the connection opens")
        self.p = self.w.peer()

    def give(self, offset, data=b"", flags=ACK, far=0):
        seq = (self.p.isn + 1 + offset + far) & 0xffffffff
        self.w.deliver(tcp_segment(seq, self.p.rcv, flags, data, source=self.p.address, source_port=self.p.port,
                                   port=self.p.console_port))

    def said(self):
        """What the console sends now: for each segment, what it expects (from the first byte) and its window."""
        before = len(self.w.sent)
        self.w.pump()
        return [((i[1]["ack"] - self.p.isn - 1) & 0xffffffff, i[1]["window"]) for i in self.w.sent[before:]
                if i[0] == "tcp"]

    def read(self, capacity=200000):
        return self.w.receive(self.c, capacity)

    def state(self):
        return self.w.state(self.c)


# ---- what must hold, each against any library ----
def ahead_waits(lib):
    k = Link(lib)
    k.give(1360, STREAM[1360:2720])
    check(k.read() == b"", "nothing is read before the missing segment")
    check([a for a, _ in k.said()] == [0], "what is expected, said again")
    k.give(0, STREAM[:1360])
    check([a for a, _ in k.said()] == [2720], "both acknowledged at once")
    check(k.read() == STREAM[:2720], "both read, in order")


def any_order(lib, seed, total=150000):
    r = random.Random(seed)
    k = Link(lib)
    got, acked, window = bytearray(), 0, 65535
    for _ in range(6000):
        if len(got) == total: break
        for _ in range(r.randrange(1, 6)):
            if acked and r.random() < 0.1: start = r.randrange(0, acked)               # Had already.
            elif r.random() < 0.3: start = acked                                        # The one expected.
            else: start = acked + r.randrange(0, max(1, window))                        # Anywhere ahead.
            end = min(start + r.randrange(1, 1361), total, max(acked + max(window, 1), start))
            if end > start: k.give(start, STREAM[start:end])
        for a, w in k.said(): acked, window = a, w
        if r.random() < 0.5: got += k.read(r.randrange(1, 30000))
    got += k.read()
    check(bytes(got) == STREAM[:total], "the same bytes in order, seed %d (%d of %d)" % (seed, len(got), total))


def places(lib):
    k, size = Link(lib), 1000
    piece = lambda n: k.give(n * size, STREAM[n * size:(n + 1) * size])
    for n in (1, 3, 5, 7, 9): piece(n)                  # Five stretches: the fifth has no place.
    k.said()
    for n, reached in ((0, 2), (2, 4), (4, 6), (6, 8), (8, 9), (9, 10)):
        piece(n)
        check(k.said()[-1][0] == reached * size, "after piece %d, %d pieces" % (n, reached))
    check(k.read() == STREAM[:10 * size], "the ten pieces")
    k = Link(lib)
    for n in (1, 3, 2, 5, 7, 9): piece(n)               # 1, 2 and 3 are one stretch: all have a place.
    k.said()
    for n, reached in ((0, 4), (4, 6), (6, 8), (8, 10)):
        piece(n)
        check(k.said()[-1][0] == reached * size, "stretches that touch are one: after piece %d" % n)
    check(k.read() == STREAM[:10 * size], "the ten pieces again")


def unread_kept(lib):
    k, junk = Link(lib), b"\xee" * 1300
    kept = 126000                                       # V1.42.0: the ring is 131072 bytes (it was 65536,
    room = test_v1210.RING - kept                       # with 60 000 kept and the same last 536 bytes).
    split = room - 536
    for at in range(0, kept, 1000): k.give(at, STREAM[at:at + 1000])
    check(k.said()[-1] == (kept, room), "126 000 bytes kept, room for 5 072")
    k.give(kept + room, junk)                           # Just past the room.
    k.give(kept + room + 30000, junk)                   # Far past it: would land in what is not read.
    k.give(kept + split, junk)                          # Astride the end of the room: 536 bytes fit.
    k.give(kept - 3000, junk)                           # Had already,
    k.give(0, junk)
    k.give(kept, junk, far=0x7fffffff)                  # and half the numbers away, either way.
    k.give(kept, junk, far=-0x7fffffff)
    k.said()
    check(k.read(kept) == STREAM[:kept], "what was not read yet is untouched")
    for at in range(kept, kept + split, 1000): k.give(at, STREAM[at:min(at + 1000, kept + split)])
    check(k.said()[-1][0] == test_v1210.RING, "the stretch cut at the room's end follows")
    check(k.read() == STREAM[kept:kept + split] + junk[:536], "and no byte more")


def end_ahead(lib):
    k = Link(lib)
    k.give(1360, STREAM[1360:2000], FIN | ACK)
    check(k.said()[-1][0] == 0 and k.state() == OPEN, "an end ahead is not the end yet")
    k.give(0, STREAM[:1360])
    check(k.said()[-1][0] == 2001 and k.state() == ENDED, "the end taken once all before it came")
    check(k.read() == STREAM[:2000], "all of it read")
    k = Link(lib)
    k.give(1360, b"", FIN | ACK)                        # "My end is at 1360",
    k.give(0, STREAM[:1000])                            # then more than that.
    k.give(1000, STREAM[1000:2000])
    check(k.said()[-1][0] == 2000 and k.state() == OPEN, "an end it went past is forgotten")
    k.give(2000, b"", FIN | ACK)
    check(k.said()[-1][0] == 2001 and k.state() == ENDED, "its real end")


def said_for_each(lib):
    k = Link(lib)
    k.give(0, STREAM[:1000])
    check([a for a, _ in k.said()] == [1000], "one acknowledgement")
    k.give(2000, STREAM[2000:3000])
    check([a for a, _ in k.said()] == [1000], "one segment ahead: said once")
    for n in (3, 4, 5, 6, 7): k.give(n * 1000, STREAM[n * 1000:(n + 1) * 1000])
    again = k.said()
    check([a for a, _ in again] == [1000] * 3 and len(set(again)) == 1, "five ahead in one turn: said three times, alike")
    k.give(0, STREAM[:1000])                            # Had already, twice in one turn.
    k.give(0, STREAM[:500])
    check([a for a, _ in k.said()] == [1000], "had already: said once")
    k.give(1000, STREAM[1000:2000])
    check([a for a, _ in k.said()] == [8000], "the missing one: all acknowledged, once")
    check(k.said() == [], "and nothing more")
    check(k.read() == STREAM[:8000], "the eight pieces")


def let_go(lib):
    k = Link(lib)
    k.give(5000, STREAM[5000:6000], FIN | ACK)
    k.w.lib.xo_sock_close(k.w.n, OWNER, k.c, k.w.now)
    sent = len(k.w.sent)
    k.w.pump()
    check(any(i[0] == "tcp" and i[1]["flags"] & RST for i in k.w.sent[sent:]), "let go in the middle: reset")
    check(k.w.lib.xo_socks_busy(k.w.n) == 0, "and forgotten")
    k.give(0, STREAM[:1000])                            # Whatever comes after is nobody's.
    check(k.said() == [], "nothing answered")


SCENES = [ahead_waits, lambda lib: any_order(lib, 1), lambda lib: any_order(lib, 2), places, unread_kept, end_ahead,
          said_for_each, let_go]

FAULTS = [
    ("past the room", "    if (first >= room) return;                  /* Behind us, or past what the ring can hold. */", ""),
    ("astride the room, not cut", "    if (length > room - first) length = room - first;", ""),
    ("stretches that touch stay apart", "        if (a <= last && first <= b) {", "        if (0) {"),
    ("a stretch joined over a hole", "        if (first && first < 0x80000000u) {     /* Something is still missing before it. */", "        if (0) {"),
    ("what a stretch holds is not counted", "            s->rx_count += last;", ""),
    ("written at the wrong place", "(s->rx_head + s->rx_count + from + i) % XO_SOCK_RING] = data[i];", "(s->rx_head + s->rx_count + i) % XO_SOCK_RING] = data[i];"),
    ("a fifth stretch noted", "    if (kept == XO_SOCK_AHEAD) return;          /* No place to note it (none was touched): it comes again. */", ""),
    ("an old segment said three times", "        if (s->state != OPEN || s->peer_fin || first >= 0x80000000u) return;       /* Had already. */",
     "        if (s->state != OPEN || s->peer_fin) return;"),
    ("an end ahead taken at once", "            s->fin_ahead = 1;                   /* Its end, ahead too: remembered, not taken yet. */", "            peer_ended(s);"),
    ("an end it went past still taken", "    if (s->fin_ahead && s->fin_at == s->rcv) peer_ended(s);", "    if (s->fin_ahead) peer_ended(s);"),
    ("said without end", "        if (s->again) --s->again;", ""),
    ("said more than three times", "            if (s->again < XO_SOCK_AGAIN) ++s->again;", "            ++s->again;"),
]
AS_BEFORE = ("        if (s->state != OPEN || s->peer_fin || first >= 0x80000000u) return;       /* Had already. */", "        return;")


def transfer(lib, total=300000, lose_every=25, segment=1360):
    """A server that sends again as a real one does (RFC 5681 and 6582: the missing segment alone after
    three acknowledgements alike, then the next one at each partial acknowledgement; from the first one
    not acknowledged after a second of silence), four frames a turn as the kernel's loop takes them, one
    segment in `lose_every` lost on the way. The console's milliseconds, and the bytes the server sent."""
    k = Link(lib)
    w = k.w
    una = nxt = alike = sent_bytes = count = 0
    recover, window, got, start, heard = -1, 65535, 0, w.now, w.now

    def send(at):
        nonlocal count, sent_bytes
        data = STREAM[at:min(at + segment, total)]
        count += 1
        sent_bytes += len(data)
        if count % lose_every: k.give(at, data)

    while got < total and w.now - start < 900000:
        for _ in range(4):
            if nxt >= total or nxt - una >= window: break
            send(nxt)
            nxt = min(nxt + segment, total)
        for a, win in k.said():
            window = win
            if a > una:
                una, alike, heard = a, 0, w.now
                nxt = max(nxt, una)
                if una < recover: send(una)
            elif a == una and una < nxt:
                alike += 1
                if alike == 3:
                    recover = nxt
                    send(una)
        if una < nxt and w.now - heard >= 1000:
            heard, alike, nxt = w.now, 0, una
        got += len(k.read())
        w.now += 1
    check(got == total, "the page came (%d of %d)" % (got, total))
    return w.now - start, sent_bytes


@unittest.skipUnless(os.name == "nt", "native harness targets Windows x64")
class AheadTests(unittest.TestCase):
    def test_a_segment_ahead_waits_for_the_missing_one(self):
        ahead_waits(None)

    def test_any_order(self):
        for seed in range(1, 13):
            with self.subTest(seed=seed):
                any_order(None, seed)

    def test_more_stretches_than_places(self):
        places(None)

    def test_what_was_not_read_is_never_written_over(self):
        unread_kept(None)

    def test_the_end_seen_ahead(self):
        end_ahead(None)

    def test_what_is_expected_is_said_for_each_segment_ahead(self):
        said_for_each(None)

    def test_let_go_with_something_ahead(self):
        let_go(None)

    def test_every_fault_is_noticed(self):
        # Each in a process of its own: a rule taken out may write where it must not, and end the process.
        from concurrent.futures import ThreadPoolExecutor

        def trial(number):
            return subprocess.run([sys.executable, str(Path(__file__).resolve()), "--fault", str(number)],
                                  capture_output=True, text=True, timeout=600)
        with ThreadPoolExecutor(max_workers=4) as pool:
            results = list(pool.map(trial, range(len(FAULTS))))
        for (what, _, _), result in zip(FAULTS, results):
            with self.subTest(what):
                self.assertIn("BUILT", result.stdout, result.stderr[-2000:])       # The library was made,
                self.assertNotEqual(result.returncode, 0, what)                     # and a scene failed, or it died.

    def test_a_page_with_segments_lost(self):
        """One segment in twenty-five lost: at least three times faster than when what came ahead was thrown
        away, and fewer bytes sent by the server (measured here: 56 ms and 312 240 bytes, against 10 181 ms
        and 1 040 880 bytes as before; 56 ms with nothing lost)."""
        now, now_bytes = transfer(None)
        before, before_bytes = transfer(variant("before", *AS_BEFORE))
        self.assertLess(now * 3, before, (now, before))
        self.assertLess(now_bytes, before_bytes, (now_bytes, before_bytes))
        clean, clean_bytes = transfer(None, lose_every=10 ** 9)
        self.assertEqual(clean_bytes, 300000)           # Nothing lost: nothing sent twice.
        self.assertLessEqual(clean, now)


class FormTests(unittest.TestCase):
    def test_the_places_are_counted_from_what_is_expected(self):
        keep = SOCK[SOCK.index("static void keep_ahead("):SOCK.index("static void join_ahead(")]
        self.assertLess(keep.index("if (first >= room) return;"), keep.index("s->rx[("))
        self.assertLess(keep.index("if (length > room - first) length = room - first;"), keep.index("s->rx[("))
        self.assertLess(keep.index("if (kept == XO_SOCK_AHEAD) return;"), keep.index("s->ahead[kept][0] = s->rcv + first;"))
        self.assertEqual(SOCK.count("s->ahead_count = s->fin_ahead = s->again = 0;"), 4)       # Ended, let go (twice), its end.
        header = (ROOT / "include/sock.h").read_text(encoding="utf-8")
        self.assertIn("#define XO_SOCK_AHEAD 4u", header)
        self.assertIn("u32 ahead_count, ahead[XO_SOCK_AHEAD][2], fin_ahead, fin_at, again;", header)


# ---- a helper of the interface that does not come back in time: the kernel's own two functions ----
MAIN = (ROOT / "kernel/main.c").read_text(encoding="utf-8")
LATE_SOURCE = r"""
#include <stdio.h>
typedef unsigned int u32;
#define UI_BANDS 6u
#define XO_SMP_THREADS 6u
#define BANDS_LATE_MS 5000u
struct ui_band { u32 unused, mine; };       /* V1.70.2: whether thread 0 drew it, for the journal. */
typedef u32 (*xo_smp_job)(void *);
static struct { u32 helpers_off, helped, late, late_since; } face;
static struct { u32 uptime_ms; } loop;
static u32 busy[XO_SMP_THREADS], drawn, stuck;
static u32 ui_band_job(void *argument) { (void)argument; drawn++; return 0; }
/* Thread 2 takes every band; `stuck`: it does not finish. */
static u32 xo_smp_run(xo_smp_job job, void *argument) {
    if (stuck) busy[2] = 1;
    else job(argument);
    return 2u;
}
static u32 xo_smp_done(u32 thread, u32 *result) { *result = 0; return !busy[thread]; }
static u32 xo_smp_wait(u32 thread, u32 *result, u32 limit_ms) {
    *result = 0;
    if (busy[thread]) loop.uptime_ms += limit_ms;
    return !busy[thread];
}
@FUNCTIONS@
int main(void) {
    static struct ui_band set[UI_BANDS * 2u];
    u32 wrong = 0;
    loop.uptime_ms = 10000u;
    wrong += bands_run(set, 2) != 1u || drawn != 2u || face.late || bands_late();     /* All came back. */
    stuck = 1;
    wrong += (bands_run(set, 2) != 0u || !face.helpers_off) << 1;                      /* One did not, in 200 ms. */
    wrong += (face.late != 4u || loop.uptime_ms != 10200u || face.late_since != 10200u) << 2;
    wrong += (bands_late() != 1u) << 3;                                                 /* Still at work: no image. */
    loop.uptime_ms += 3000u;
    wrong += (bands_late() != 1u) << 4;
    busy[2] = 0;                                                                        /* It came back. */
    wrong += (bands_late() != 0u || face.late) << 5;
    stuck = 1;                                                                          /* Another that never does. */
    bands_run(set, 2);
    loop.uptime_ms += 4999u;
    wrong += (bands_late() != 1u) << 6;
    loop.uptime_ms += 1u;
    wrong += (bands_late() != 0u || face.late) << 7;                                    /* Taken for lost after 5 s. */
    printf("%u", wrong);
    return 0;
}
"""
LATE_FAULTS = [
    ("the late helper is not noted", "            face.late |= 1u << launched[k];\n", ""),
    ("when it was late is not noted", "            face.late_since = loop.uptime_ms;\n", ""),
    ("it is forgotten without having come back", " && xo_smp_done(thread, &result)) face.late", ") face.late"),
    ("it is never forgotten", "    if (face.late && loop.uptime_ms - face.late_since >= BANDS_LATE_MS) face.late = 0;\n", ""),
    ("an image is drawn all the same", "    return face.late != 0;", "    return 0;"),
]


def late_trial(name, change=None):
    def function(start):
        at = MAIN.index(start)
        return MAIN[at:MAIN.index(NL + "}" + NL, at) + 3]
    body = function("static u32 bands_run(struct ui_band *set, u32 count) {") + NL + function("static u32 bands_late(void) {")
    if change:
        assert body.count(change[0]) == 1, change[0]
        body = body.replace(*change)
    out = ROOT / "build/host-tests"
    out.mkdir(parents=True, exist_ok=True)
    source, program = out / (name + ".c"), out / (name + ".exe")
    source.write_text(LATE_SOURCE.replace("@FUNCTIONS@", body), encoding="utf-8", newline=NL)
    built = subprocess.run([find_zig(), "cc", "-O2", "-w", str(source), "-o", str(program)], capture_output=True, text=True)
    assert not built.returncode, built.stderr
    return subprocess.run([str(program)], capture_output=True, text=True, timeout=60).stdout


@unittest.skipUnless(os.name == "nt", "a Windows program")
class LateHelperTests(unittest.TestCase):
    def test_no_image_while_a_late_helper_is_at_work(self):
        self.assertEqual(late_trial("v1237_late"), "0")

    def test_every_fault_is_noticed(self):
        for number, (what, old, new) in enumerate(LATE_FAULTS):
            with self.subTest(what):
                self.assertNotEqual(late_trial("v1237_late_fault%d" % number, (old, new)), "0")

    def test_asked_before_anything_a_helper_reads_is_written(self):
        at = MAIN.index("static void ui_draw(u32 now) {")
        draw = MAIN[at:MAIN.index(NL + "}" + NL, at)]
        late = draw.index("    if (bands_late()) return;")
        for written in ("xo_backdrop_prepare(ui_backdrop,", "xo_paint_list_start(&chip_layer_canvas, ui_list);",
                        "xo_paint_list_start(&ui_canvas, ui_list);", "ok = chip_ui_bands(layer_due);", "ok = ui_bands_draw();",
                        "face.pending = 0;"):
            self.assertLess(late, draw.index(written), written)
        self.assertIn("#define BANDS_LATE_MS 5000u", MAIN)


def fault_trial(number):
    """0: every scene passed with this rule taken out (nobody noticed); 3: one failed."""
    what, old, new = FAULTS[number]
    lib = variant("fault%d" % number, old, new)
    print("BUILT", flush=True)
    for scene in SCENES:
        try:
            scene(lib)
        except Exception as error:
            print("noticed:", what, "-", error, flush=True)
            return 3
    return 0


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--fault":
        sys.exit(fault_trial(int(sys.argv[2])))
    unittest.main()

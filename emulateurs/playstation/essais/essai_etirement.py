"""PS1.XOA: the sound stretched to a slow console (port/PS1/stretch.c, built here from the same text as the
program's), tried without a BIOS or a game: a pure note of 440 Hz, as a sound chip would make it picture by
picture, given to a model of the kernel's queue (a third of a second, 44 100 frames a second, silence when empty)
by a console running at 100, 59 and 44 % of a real machine, then at a speed that changes. Checked: at full speed,
what is heard is what the program gave before V1.82.2, to the byte; slower, the note stays at 440 Hz, the sound
lasts as long as the console takes, and nothing is left silent once it has started.
Usage: python essais/essai_etirement.py"""
import ctypes
import math
from pathlib import Path

import banc

ROOT = Path(__file__).resolve().parent.parent

SIM = r'''
#include "stretch.h"
#define OUT __declspec(dllexport)
#define QUEUE 14700u                            /* A third of a second, as the kernel keeps. */
static struct stretch st;
static s16 queue[2u * 16384u];
static u32 q_first, q_have, play_fraction, gaps, heard_n, heard_most, given;
static s16 *heard;
static u32 k_pcm(const short *samples, u32 frames, u32 rate, u32 channels) {
    u32 take = QUEUE - q_have < frames ? QUEUE - q_have : frames;
    (void)rate; (void)channels;
    for (u32 i = 0; i < take; ++i) {
        u32 at = (q_first + q_have + i) & 16383u;
        queue[2u * at] = samples[2u * i];
        queue[2u * at + 1u] = samples[2u * i + 1u];
    }
    q_have += take;
    given += take;
    return take;
}
static u32 k_waiting(void) { return q_have * 1000u / 44100u; }
static const struct stretch_out to = {k_pcm, k_waiting};
OUT void sim_start(s16 *out, u32 most, u32 now_ms) {
    heard = out; heard_most = most; heard_n = gaps = q_first = q_have = play_fraction = given = 0;
    stretch_reset(&st, now_ms);
}
OUT void sim_play(u32 ms) {                     /* The kernel plays `ms` milliseconds. */
    u32 frames = (ms * 441u + play_fraction) / 10u;
    play_fraction = (ms * 441u + play_fraction) % 10u;
    for (u32 i = 0; i < frames && heard_n < heard_most; ++i, ++heard_n) {
        if (q_have) {
            heard[2u * heard_n] = queue[2u * q_first];
            heard[2u * heard_n + 1u] = queue[2u * q_first + 1u];
            q_first = (q_first + 1u) & 16383u;
            q_have--;
        } else {
            heard[2u * heard_n] = heard[2u * heard_n + 1u] = 0;
            gaps++;
        }
    }
}
OUT void sim_give(const s16 *pcm, u32 frames, u32 now_ms) { stretch_give(&st, pcm, frames, now_ms, &to); }
OUT void sim_old(const s16 *pcm, u32 frames) { if (frames && k_waiting() < 150u) k_pcm(pcm, frames, 44100u, 2u); }
OUT u32 sim_gaps(void) { return gaps; }
OUT u32 sim_heard(void) { return heard_n; }
OUT u32 sim_given(void) { return given; }
OUT u32 sim_percent(void) { return stretch_percent(&st); }
'''


def build_sim():
    """The model and stretch.c as a library (build/sim_etirer.dll)."""
    out = ROOT / "build"
    out.mkdir(exist_ok=True)
    (out / "sim_etirer.c").write_text(SIM, encoding="utf-8")
    banc.run([banc.ZIG, "cc", "-shared", "-O2", "-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Werror",
              "-I", str(ROOT / "src"), "-I", str(ROOT / "port" / "PS1"), str(out / "sim_etirer.c"),
              str(ROOT / "port" / "PS1" / "stretch.c"), "-o", str(out / "sim_etirer.dll")])
    lib = ctypes.CDLL(str(out / "sim_etirer.dll"))
    u32 = ctypes.c_uint32
    lib.sim_start.argtypes = [ctypes.c_void_p, u32, u32]
    lib.sim_play.argtypes = [u32]
    lib.sim_give.argtypes = [ctypes.c_char_p, u32, u32]
    lib.sim_old.argtypes = [ctypes.c_char_p, u32]
    for name in ("sim_gaps", "sim_heard", "sim_given", "sim_percent"):
        getattr(lib, name).restype = u32
    return lib


def note(pictures, per_picture=882, hz=440.0):
    """A pure note as a sound chip makes it, picture by picture (882 frames: a PAL picture)."""
    out = []
    for k in range(pictures):
        frames = bytearray()
        for i in range(per_picture):
            v = int(12000 * math.sin(2 * math.pi * hz * (k * per_picture + i) / 44100))
            frames += v.to_bytes(2, "little", signed=True) * 2
        out.append(bytes(frames))
    return out


def play(sim, chunks, speeds, stretched):
    """The console: each picture takes (its sound's length) / speed of real time. Returns the frames heard, the
    silent frames of the queue counted from 2 s on until 1 s before the end of what was given, and the percents."""
    lasts = [len(c) / 4 / 44.1 for c in chunks]
    total_ms = int(sum(lasts[k] / speeds[k] for k in range(len(chunks))))
    most = (total_ms + 3000) * 45
    heard = (ctypes.c_int16 * (2 * most))()
    sim.sim_start(heard, most, 0)
    now, from_gaps, to_gaps, percents = 0.0, None, None, set()
    for k, chunk in enumerate(chunks):
        later = now + lasts[k] / speeds[k]
        sim.sim_play(int(later) - int(now))
        now = later
        if from_gaps is None and now >= 2000:
            from_gaps = sim.sim_gaps()
        if to_gaps is None and now >= total_ms - 1000:
            to_gaps = sim.sim_gaps()
        if stretched:
            sim.sim_give(chunk, len(chunk) // 4, int(now))
            percents.add(sim.sim_percent())
        else:
            sim.sim_old(chunk, len(chunk) // 4)
    sim.sim_play(500)
    n = sim.sim_heard()
    return bytes(memoryview(heard).cast("B")[:n * 4]), to_gaps - from_gaps, percents


def loudest(pcm, start_s, seconds=1.5):
    """The frequency heard most, by a discrete Fourier sum around 440 Hz (no library): 400 to 480 Hz by 0.5 Hz."""
    frames = memoryview(pcm).cast("h")
    first, count = int(start_s * 44100), int(seconds * 44100)
    left = [frames[2 * (first + i)] for i in range(0, count, 2)]          # 22 050 a second is enough here.
    best, at = 0.0, 0.0
    for tenth in range(800, 961):
        hz = tenth / 2
        w = 2 * math.pi * hz * 2 / 44100
        c = sum(v * math.cos(w * i) for i, v in enumerate(left))
        s = sum(v * math.sin(w * i) for i, v in enumerate(left))
        if c * c + s * s > best:
            best, at = c * c + s * s, hz
    return at


def main():
    sim = build_sim()
    bad = []
    chunks = note(1500)                                         # 30 s of sound.
    made = sum(len(c) for c in chunks) // 4 / 44100
    old, _, _ = play(sim, chunks, [1.0] * len(chunks), False)
    new, gaps, percents = play(sim, chunks, [1.0] * len(chunks), True)
    print("100 %% : entendu comme avant, à l'octet : %s ; étiré à %s %%" % ("oui" if new == old else "NON", sorted(percents)))
    if new != old or percents != {100}:
        bad.append("100 %")
    for speed in (0.59, 0.44):
        heard, gaps, percents = play(sim, chunks, [speed] * len(chunks), True)
        lasts = len(heard) / 4 / 44100 - 0.5
        hz = loudest(heard, lasts / 2)
        print("%d %% : note %.1f Hz (440 donnée), %.1f s entendues pour %.1f s de son (%.1f attendues), trames muettes %d, étiré à %s %%"
              % (speed * 100, hz, lasts, made, made / speed, gaps, sorted(percents)[0]))
        if abs(hz - 440) > 1 or abs(lasts - made / speed) > 0.05 * made / speed or gaps:
            bad.append("%d %%" % (speed * 100))
    speeds = [0.59] * 500 + [0.44] * 500 + [1.0] * 500
    heard, gaps, percents = play(sim, chunks, speeds, True)
    hz = loudest(heard, 20.0)
    print("59, 44 puis 100 %% : note %.1f Hz, trames muettes %d (%.0f ms), étiré à %s %%"
          % (hz, gaps, gaps / 44.1, sorted(percents)))
    if abs(hz - 440) > 1 or gaps > 44 * 100:                    # The return to the sound as made: 100 ms at most.
        bad.append("vitesse qui change")
    print("TOUT EST BON" if not bad else "PROBLEMES : " + ", ".join(bad))


if __name__ == "__main__":
    main()

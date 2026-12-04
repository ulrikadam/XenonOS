"""Brings over from libxenon what the 3D code must not retype by hand.

    python scripts/xe_from_libxenon.py <libxenon>/libxenon/drivers/xenos <work folder>

libxenon is not part of this repository (BSD licence, Free60 project). From
its drivers/xenos folder this script:

1. copies the two microcode tables of ucode.c into kernel/xe_ucode.c, word
   for word;
2. takes the functions of xe.c that send the chip its settings
   (Xe_pSetSurfaceClip, Xe_pGInit0..10, Xe_pGInit, Xe_pInvalidateGpuCache),
   renames what must be renamed, and puts them between the two GENERATED
   marks of kernel/xe.c;
3. builds those ORIGINAL functions for the PC, runs them, and prints the
   number of command words they produce and their SHA-256: the figures
   tests/test_xe.py compares the kernel's output with;
4. puts the whole of edram.c, unchanged, behind a short adaptation layer in
   kernel/xe_edram.c, and prints the SHA-256 of that unchanged part, which
   tests/test_xe_edram.py checks;
5. does the same for the drawing code of xe.c and writes what the original
   sends to tests/xe_draw_golden.json (scripts/xe_draw_from_libxenon.py).

It is run by hand when one of those parts must be redone, never by the
build. The work folder receives the small test program; nothing in it is
kept.
"""
import hashlib
import pathlib
import re
import struct
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig

NAMES = ["Xe_pSetSurfaceClip"] + ["Xe_pGInit%d" % n for n in range(11)] + ["Xe_pGInit", "Xe_pInvalidateGpuCache"]


def microcode(xenos):
    source = (xenos / "ucode.c").read_text(encoding="utf-8", errors="replace")

    def table(name):
        body = re.search(r"u32\s+" + name + r"\[\]\s*=\s*\{(.*?)\};", source, re.S).group(1)
        # Some words are written in decimal (0, 4, 6): every token counts.
        return [int(token, 0) for token in (t.strip() for t in body.split(",")) if token]

    first, second = table("xenos_ucode0"), table("xenos_ucode1")
    assert len(first) == 0x120 and len(second) == 0x900, (len(first), len(second))

    def lines(words):
        return "\n".join("    " + " ".join("0x%08x," % word for word in words[at:at + 8])
                         for at in range(0, len(words), 8))

    digest = hashlib.sha256(struct.pack(">%dI" % (len(first) + len(second)), *(first + second))).hexdigest()
    (ROOT / "kernel/xe_ucode.c").write_text("""#include "xe.h"

/* The microcode of the graphics chip's command processor: the two tables
 * of libxenon's drivers/xenos/ucode.c (xenos_ucode0, xenos_ucode1), copied
 * word for word by a script, not by hand. libxenon is under a BSD licence
 * (its devkitxenon/LICENSE). The chip does nothing without them; they are
 * loaded by xo_xe_start and never changed.
 * SHA-256 of all the words, big-endian, first table then second:
 * %s
 */
const u32 xo_xe_ucode0[XO_XE_UCODE0_WORDS] = {
%s
};

const u32 xo_xe_ucode1[XO_XE_UCODE1_WORDS] = {
%s
};
""" % (digest, lines(first), lines(second)), encoding="utf-8", newline="\n")
    print("microcode :", len(first), "+", len(second), "mots, sha256", digest)


def settings(xenos, work):
    reference = (xenos / "xe.c").read_text(encoding="utf-8", errors="replace").splitlines()

    def function(name):
        starts = [i for i, line in enumerate(reference) if re.match(r"void " + re.escape(name) + r"\(", line)]
        assert len(starts) == 1, (name, starts)
        end = next(i for i in range(starts[0], len(reference)) if reference[i] == "}")
        return reference[starts[0]:end + 1]

    original = {name: function(name) for name in NAMES}

    def renamed(name, lines):
        text = "\n".join(lines).replace("\t", "    ")
        text = re.sub(r"^void Xe_pSetSurfaceClip\(struct XenosDevice \*xe, (.*)\)",
                      lambda m: "static void set_surface_clip(" + m.group(1).replace("int ", "u32 ") + ")", text)
        text = re.sub(r"^void Xe_pGInit1\(struct XenosDevice \*xe, int arg\)", "static void ginit1(u32 arg)", text)
        text = re.sub(r"^void Xe_pGInit(\d*)\(struct XenosDevice \*xe\)", r"static void ginit\1(void)", text)
        text = re.sub(r"^void Xe_pInvalidateGpuCache\(struct XenosDevice \*xe, int base, int size\)",
                      "static void invalidate_gpu_cache(u32 base, u32 size)", text)
        text = text.replace("Xe_pSetSurfaceClip(xe, ", "set_surface_clip(")
        text = re.sub(r"Xe_pGInit1\(xe, ", "ginit1(", text)
        text = re.sub(r"Xe_pGInit(\d*)\(xe\)", r"ginit\1()", text)
        text = re.sub(r"\bint i;", "u32 i;", text)
        assert not re.search(r"\bxe\b", text), name
        return "/* libxenon: %s. */\n" % name + "\n".join(line.rstrip() for line in text.split("\n")) + "\n"

    block = ["/* ---- generated from libxenon's xe.c by a script: do not edit by hand ----",
             " * The functions below are libxenon's own, renamed; every number in them",
             " * is as it stands there. (BSD licence, see the top of this file.) */",
             "static u32 xy32(u32 x, u32 y) { return x | (y << 16); }",
             ""]
    block += [renamed(name, original[name]) for name in NAMES]
    block.append("/* ---- end of the generated part ---- */")
    kernel = ROOT / "kernel/xe.c"
    source = kernel.read_text(encoding="utf-8")
    begin, end = "/* GENERATED-GINIT-BEGIN */\n", "/* GENERATED-GINIT-END */\n"
    assert source.count(begin) == 1 and source.count(end) == 1
    head, rest = source.split(begin)
    _, tail = rest.split(end)
    kernel.write_text(head + begin + "\n".join(block) + "\n" + end + tail, encoding="utf-8", newline="\n")

    # The original code, run on the PC.
    (work / "ref_snippet.c").write_text("\n\n".join("\n".join(original[name]) for name in NAMES) + "\n",
                                        encoding="utf-8", newline="\n")
    (work / "ref_harness.c").write_text("""#include <stdio.h>
#include <stdint.h>
typedef uint32_t u32;
struct XenosDevice { int unused; };
static u32 out[1 << 16];
static int count;
#define rput32(d) out[count++] = (u32)(d);
static inline u32 xy32(int x, int y) { return x | (y << 16); }
#include "ref_snippet.c"
int main(void) {
    struct XenosDevice device, *xe = &device;
    Xe_pGInit(xe);
    Xe_pInvalidateGpuCache(xe, 0, 0x20000000);
    for (int i = 0; i < count; ++i) printf("%08x\\n", out[i]);
    return 0;
}
""", encoding="utf-8", newline="\n")
    exe = work / "ref_harness.exe"
    subprocess.run([find_zig(), "cc", "-O0", "-w", "-o", str(exe), str(work / "ref_harness.c")], check=True, cwd=str(work))
    words = [int(line, 16) for line in subprocess.run([str(exe)], check=True, capture_output=True, text=True).stdout.split()]
    digest = hashlib.sha256(struct.pack(">%dI" % len(words), *words)).hexdigest()
    print("reglages  :", len(words), "mots, sha256", digest)


EDRAM_HEAD = """#include "usb.h"
#include "xe.h"
#include "xe_inner.h"

/* The graphics chip's own image memory (docs/3D.md, step 3).
 *
 * Below the mark "LIBXENON" this file is libxenon's drivers/xenos/edram.c
 * as it stands, from its first definition to its last line: not a
 * character is changed (scripts/xe_from_libxenon.py copies it, and the
 * tests check its SHA-256). libxenon is under a BSD licence. That code
 * trains the link between the chip and its memory, draws test patterns in
 * it, compares the checksums the chip computes, and tries again, up to
 * four times.
 *
 * Above the mark is what that code expects around it, written for this
 * kernel. Three things differ from libxenon, on purpose:
 *   - where libxenon stops the program (assert, abort, Xe_Fatal), the
 *     chip is left alone from then on: every read answers by turns 0 and
 *     all ones, so that every wait of that code ends, nothing is written
 *     any more, and the code runs dry to its end;
 *   - a wait cannot last for ever: past a number of register reads, the
 *     same happens;
 *   - printf prints nothing, but its arguments are still evaluated: one of
 *     them reads a register.
 * Signed arithmetic wraps in this file (-fwrapv): the test patterns come
 * from a generator that relies on it.
 */
typedef u32 uint32_t;
typedef unsigned short uint16_t;

struct XenosDevice {
    u32 unused;
};

static struct {
    u32 stopped, why, line, flip, id;
    u32 reads, budget;
    u8 *memory;
    u32 bus;
} gate;

extern u32 edram_id;                            /* libxenon's own, defined below. */

static void stop(u32 why, u32 line) {
    if (gate.stopped) return;
    gate.stopped = 1;
    gate.why = why;
    gate.line = line;
    gate.id = edram_id;                         /* As it stood: what runs dry afterwards reads nothing real. */
}

static u32 xenos_read32(int reg) {
    if (gate.stopped) return (gate.flip ^= 1u) ? 0u : 0xffffffffu;
    if (++gate.reads > gate.budget) {
        stop(XO_EDRAM_ENDLESS, (u32)reg);
        return 0;
    }
    return xo_xe_read((u32)reg);
}

static void xenos_write32(int reg, u32 val) {
    if (!gate.stopped) xo_xe_write((u32)reg, val);
}

static void put_word(u32 word) {
    if (!gate.stopped) xo_xe_put(word);
}

static void udelay(u32 microseconds) {
    if (!gate.stopped) xo_delay_ms((microseconds + 999u) / 1000u);
}

static void note(const char *format, ...) { (void)format; }

static void *Xe_pAlloc(struct XenosDevice *xe, u32 *phys, int size, int align) {
    (void)xe;
    (void)size;
    (void)align;
    *phys = gate.bus;
    return gate.memory;
}

static void Xe_pSyncToDevice(struct XenosDevice *xe, volatile void *data, int len) {
    (void)xe;
    if (!gate.stopped) xo_dma_sync((const void *)data, (u32)len);
}

static void Xe_pSyncFromDevice(struct XenosDevice *xe, volatile void *data, int len) {
    (void)xe;
    if (!gate.stopped) xo_dma_sync((const void *)data, (u32)len);
}

static void Xe_pDebugSync(struct XenosDevice *xe) {
    (void)xe;
    if (!gate.stopped && xo_xe_round_trip()) stop(XO_EDRAM_SILENT, 0);
}

/* The compiler calls these two by name for the tables of that code. */
void *memcpy(void *to, const void *from, __SIZE_TYPE__ count) {
    volatile u8 *d = to;
    const volatile u8 *s = from;
    while (count--) *d++ = *s++;
    return to;
}

void *memset(void *to, int value, __SIZE_TYPE__ count) {
    volatile u8 *d = to;
    while (count--) *d++ = (u8)value;
    return to;
}

#define r32(o) xenos_read32(o)
#define w32(o, v) xenos_write32((o), (v))
#define rput32(d) put_word(d);
#define printf note
#define assert(x) do { if (!(x)) stop(XO_EDRAM_ASSERT, __LINE__); } while (0)
#define abort() do { stop(XO_EDRAM_ABORT, __LINE__); return; } while (0)
#define Xe_Fatal(xe, ...) do { stop(XO_EDRAM_FATAL, __LINE__); return; } while (0)

u32 xenos_id;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-parameter"
#pragma clang diagnostic ignored "-Wunused-variable"
#pragma clang diagnostic ignored "-Wunused-but-set-variable"
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wsign-compare"
#pragma clang diagnostic ignored "-Wmissing-braces"
#pragma clang diagnostic ignored "-Wparentheses"
#pragma clang diagnostic ignored "-Wmisleading-indentation"
#pragma clang diagnostic ignored "-Wpointer-sign"
#pragma clang diagnostic ignored "-Wunused-label"
/* LIBXENON: drivers/xenos/edram.c, unchanged from here to the mark END. */
"""

EDRAM_TAIL = """/* END of libxenon's edram.c. */
#pragma clang diagnostic pop
#undef abort
#undef assert
#undef printf

static u32 ready, ready_start, budget = 20000000u;

/* Done, on this start of the processor: started again, it is to be done again. */
u32 xo_xe_edram_ready(void) { return ready && ready_start == xo_xe_starts() && xo_xe_settled(); }

void xo_xe_edram_budget(u32 reads) { budget = reads; }

/* edram_init, with the kernel's memory and the kernel's limits around it. */
u32 xo_xe_edram(u8 *memory, u32 bus, u32 chip, struct xo_edram_report *report) {
    static struct XenosDevice device;
    struct xo_edram_report unused;
    if (!report) report = &unused;
    report->code = report->line = report->id = report->reads = 0;
    ready = 0;
    if (!xo_xe_settled() || !memory || !bus || (bus % XO_EDRAM_MEMORY_ALIGN)
        || (gate.memory && gate.memory != memory)) {
        report->code = XO_EDRAM_NOT_READY;
        return XO_EDRAM_NOT_READY;
    }
    gate.stopped = gate.why = gate.line = gate.flip = gate.reads = 0;
    gate.budget = budget;
    gate.memory = memory;                       /* That code keeps it for good: always the same one. */
    gate.bus = bus;
    xenos_id = chip;
    edram_init(&device);
    report->id = gate.stopped ? gate.id : edram_id;
    report->reads = gate.reads;
    report->code = gate.stopped ? gate.why : XO_EDRAM_OK;
    report->line = gate.line;
    ready = !gate.stopped;
    ready_start = xo_xe_starts();
    return report->code;
}
"""


def edram(xenos):
    lines = (xenos / "edram.c").read_text(encoding="utf-8", errors="replace").split("\n")
    first = next(i for i, line in enumerate(lines) if line.startswith("u32 edram_id"))
    assert all(line.startswith("#include") or line.startswith("extern") or not line.strip() for line in lines[:first])
    body = "\n".join(lines[first:])
    if not body.endswith("\n"): body += "\n"
    digest = hashlib.sha256(body.encode("utf-8")).hexdigest()
    (ROOT / "kernel/xe_edram.c").write_text(
        EDRAM_HEAD + "#line %d \"libxenon/drivers/xenos/edram.c\"\n" % (first + 1) + body + EDRAM_TAIL,
        encoding="utf-8", newline="\n")
    print("edram     :", len(lines) - first, "lignes reprises telles quelles, sha256", digest)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    xenos_folder, work_folder = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
    work_folder.mkdir(parents=True, exist_ok=True)
    microcode(xenos_folder)
    settings(xenos_folder, work_folder)
    edram(xenos_folder)
    import xe_draw_from_libxenon
    xe_draw_from_libxenon.drawing(xenos_folder, work_folder)

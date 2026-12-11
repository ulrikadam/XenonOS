"""Brings over from libxenon what clears the screen and draws (docs/3D.md,
steps 4 to 7). Called by scripts/xe_from_libxenon.py, never by the build.

From libxenon's drivers/xenos folder and from its cube example
(devkitxenon/examples/xenon/graphics/cube) this script:

1. writes kernel/xe_draw.c: the kernel's adaptation layer, then, unchanged,
   the declarations of xe.h, the FLOAT helper of xe_internal.h and the
   functions of xe.c that drawing needs; then the example's two shader
   programs, its vertex format, its cube and its indices; then the calls
   the example makes, in its order;
2. builds libxenon's WHOLE, ORIGINAL xe.c for the PC, with the example's own
   matrix code, runs the same calls through it, and writes what it sent
   (every command word, and the memory the chip is given to read) to
   tests/xe_draw_golden.json. tests/test_xe_draw.py compares the kernel's
   output with that file.

The matrices of the example are computed by its own code, on the PC, and
kept as bit patterns: the kernel does no trigonometry. For step 6 those are
the matrices of CUBE_POSES turns of the example's loop, one in CUBE_STEP
(the example turns its cube by a hundredth of a degree a turn: its turns
CUBE_STEP, 2 * CUBE_STEP... are one whole turn of the cube in CUBE_POSES
images); the original code draws all of them here, and the hash of what it
sends for each is kept. In step 6 the cube carries an image that is kept
aside (PICTURE) instead of the image shown, which the example uses: drawn
into at every image, that one soon holds nothing but the clear colour.

Step 7 gives the same calls to the programs of the key, with their own
triangles and poses ("scene"). The original code goes through one such
scene here, in a run of its own, and what it sends is kept too.
"""
import hashlib
import json
import pathlib
import re
import shutil
import struct
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build import find_zig

# The functions of xe.c carried into the kernel, as they stand.
FUNCTIONS = [
    "Xe_pSetSurfaceClip", "Xe_pDrawNonIndexed", "Xe_pDrawIndexedPrimitive", "Xe_pSetIndexOffset",
    "Xe_DirtyAluConstant", "Xe_DirtyFetch", "Xe_LoadShaderFromMemory", "Xe_pUploadShaderConstants",
    "Xe_VBFCalcSize", "Xe_pVBFNrComponents", "Xe_VBFCalcStride", "Xe_pInvalidateGpuCache",
    "Xe_pInvalidateGpuCacheAll", "Xe_pUnlock", "Xe_pLock", "Xe_ShaderApplyVFetchPatches",
    "Xe_InstantiateShader", "Xe_SetRenderTarget", "Xe_pSetEDRAMLayout", "Xe_pSetClearValues",
    "Xe_ResolveInto", "Xe_Resolve", "VERTEX_FETCH", "TEXTURE_FETCH", "Xe_pLoadShader", "Xe_pAlign",
    "Xe_pStuff", "Xe_GetFramebufferSurface", "Xe_Sync", "Xe_pUploadALUConstants",
    "Xe_pUploadFetchConstants", "Xe_pUploadClipPlane", "Xe_pUploadIntegerConstants", "Xe_pUploadControl",
    "Xe_pUploadShader", "Xe_pInitControl", "Xe_InvalidateState", "Xe_SetShader", "Xe_pSetState",
    "Xe_SetTexture", "Xe_SetClearColor", "Xe_CreateVertexBuffer", "Xe_VBPoolAlloc", "Xe_VBPoolAdd",
    "Xe_VBReclaim", "Xe_VBBegin", "Xe_VBPut", "Xe_VBEnd", "Xe_pCalcVtxCount", "Xe_DrawIndexedPrimitive",
    "Xe_DrawPrimitive", "Xe_SetStreamSource", "Xe_SetIndices", "Xe_CreateIndexBuffer", "Xe_VB_Lock",
    "Xe_VB_Unlock", "Xe_IB_Lock", "Xe_IB_Unlock", "Xe_SetVertexShaderConstantF",
    "Xe_SetPixelShaderConstantF",
    "Xe_SetSrcBlend", "Xe_SetDestBlend", "Xe_SetBlendOp",          # M127: the interface's trial.
    # V1.49.0: the chip for the programs (docs/PUCE-PROGRAMMES.md), what Rice_GX_Xenos asks for.
    "Xe_SetZFunc", "Xe_SetZWrite", "Xe_SetZEnable", "Xe_SetFillMode", "Xe_SetBlendControl", "Xe_SetCullMode",
    "Xe_SetAlphaTestEnable", "Xe_SetAlphaFunc", "Xe_SetAlphaRef", "Xe_SetScissor", "Xe_SetVertexShaderConstantB",
    "Xe_SetPixelShaderConstantB", "Xe_Clear",
]

# What the reference program and the tests agree on.
BUS = 0x10600000            # Where the kernel's block would be.
SCREEN = (0x1e000000, 1280, 1280, 720)      # Address, points in a line of memory, width, height.
COLOR = 0xff1e5aa8
# The example turns the cube by f / 100 DEGREES on its turn f (its glRotate
# counts in degrees). Its turns 60, 120... 36000: one whole turn in 600 images.
CUBE_POSES = 600
CUBE_STEP = 60
PICTURE = 0x00800000        # Where the image the cube carries would be (the kernel's hidden image).
SCENE_COLOR = 0xff203040    # The colour between the images of the scene of step 7.


def batch_hash(words):
    """SHA-256 of one batch of commands, without the number of its round
    trip (the word after the scratch register's header), which is the
    sender's own count."""
    words = list(words)
    assert words[-4] == 0x578 and words[-2:] == [0x5c8, 0x20000], [hex(w) for w in words[-4:]]
    words[-3] = 0
    return hashlib.sha256(struct.pack(">%dI" % len(words), *words)).hexdigest()


def read_lines(path):
    return [line.rstrip("\r") for line in path.read_text(encoding="utf-8", errors="replace").split("\n")]


def find(lines, test, start=0):
    hits = [i for i in range(start, len(lines)) if test(lines[i])]
    assert hits, "not found"
    return hits[0]


def region(name, lines, first, last):
    return "#line %d \"libxenon/drivers/xenos/%s\"\n" % (first + 1, name) + "\n".join(lines[first:last + 1]) + "\n"


def pieces_of_xe_c(lines):
    """(first, last) of each piece of xe.c that is kept, in the file's order."""
    ranges = []
    first = find(lines, lambda l: l.startswith("#define WRITEBACK_ZONE_SIZE"))
    last = find(lines, lambda l: l == "}", find(lines, lambda l: l.startswith("static inline u32 xy32(")))
    ranges.append((first, last))        # Its constants and its three small helpers.
    for name in FUNCTIONS:
        pattern = re.compile(r"[A-Za-z_][A-Za-z0-9_ ]*[ \*]" + re.escape(name) + r"\(")
        starts = [i for i, l in enumerate(lines) if pattern.match(l) and not l.rstrip().endswith(";")]
        assert len(starts) == 1, (name, starts)
        ranges.append((starts[0], find(lines, lambda l: l == "}", starts[0])))
    counter = find(lines, lambda l: l.startswith("int stat_alu_uploaded"))
    ranges.append((counter, counter))
    ranges.sort()
    for (_, end), (begin, _) in zip(ranges, ranges[1:]):
        assert end < begin, "pieces overlap"
    return ranges


def words_of(data):
    assert len(data) % 4 == 0
    return list(struct.unpack(">%dI" % (len(data) // 4), data))


def c_words(name, words):
    lines = "\n".join("    " + " ".join("0x%08x," % w for w in words[at:at + 8]) for at in range(0, len(words), 8))
    return "static const u32 %s[%d] = {\n%s\n};\n" % (name, len(words), lines)


LAYER_HEAD = r"""#include "gpu.h"
#include "usb.h"
#include "video.h"
#include "xe.h"
#include "xe_inner.h"
#include "chip_check.h"                /* V1.49.0: the chip for programs. */
#include "xo_app.h"

/* Drawing with the graphics chip (docs/3D.md, steps 4 to 7).
 *
 * Between each pair of marks "LIBXENON-BEGIN" and "LIBXENON-END" this file
 * is libxenon's own text, not a character changed: the declarations of its
 * xe.h, the FLOAT helper of its xe_internal.h, and the functions of its
 * xe.c that drawing needs (scripts/xe_draw_from_libxenon.py copies them and
 * the tests check their SHA-256). libxenon is under a BSD licence. The
 * shader programs, the vertex format, the cube and its indices are those
 * of libxenon's cube example; the matrices were computed by that example's
 * own code on a PC and are kept as bit patterns.
 *
 * Around it is what that code expects, written for this kernel:
 *   - its commands go to the kernel's own command buffer (kernel/xe.c), and
 *     its Xe_pDebugSync is the kernel's round trip, which gives up after a
 *     while instead of waiting for ever;
 *   - its memory comes out of one block handed over by the caller, and is
 *     never given back;
 *   - where libxenon stops the program (assert, abort, Xe_Fatal, a chip
 *     that does not answer), nothing more is sent to the chip and the code
 *     runs dry to its end;
 *   - printf prints nothing.
 * This file is built with the processor's floating point (libxenon computes
 * a few numbers at run time) and without the strict aliasing rule (it reads
 * the same memory as floats and as words).
 */
typedef unsigned short u16;
#define NULL ((void *)0)
void *memcpy(void *to, const void *from, __SIZE_TYPE__ count);     /* Both are in kernel/xe_edram.c. */
void *memset(void *to, int value, __SIZE_TYPE__ count);

#define SMALL_BYTES 0x40000u                    /* For libxenon's malloc: its small records (V1.49.0: 0x8000 before). */
#define SPARE_BYTES 0x4000u                     /* Where a request that cannot be met ends up. */
#define DEVICE_BYTES (XO_DRAW_MEMORY_BYTES - SMALL_BYTES)

static struct {
    u32 stopped, why, line;
    u8 *memory;
    u32 bus;
    u32 small_used, device_used;
    u32 frames;
} gate;

static void draw_stop(u32 why, u32 line) {
    if (gate.stopped) return;
    gate.stopped = 1;
    gate.why = why;
    gate.line = line;
}

static int draw_fatal(u32 line) {
    draw_stop(XO_DRAW_FATAL, line);
    return 0;
}

/* libxenon's malloc. Nothing is ever given back. A request that does not
 * fit cannot happen (the callers check the room left before they start);
 * if it did, everything stops and the request gets the spare room. */
static void *small_take(u32 size) {
    u32 at = (gate.small_used + 15u) & ~15u;
    if (size > SPARE_BYTES || at + size > SMALL_BYTES - SPARE_BYTES) {
        draw_stop(XO_DRAW_MEMORY, size);
        return gate.memory + SMALL_BYTES - SPARE_BYTES;
    }
    gate.small_used = at + size;
    return gate.memory + at;
}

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
#pragma clang diagnostic ignored "-Wreturn-type"
#pragma clang diagnostic ignored "-Wunused-value"
#pragma clang diagnostic ignored "-Wimplicit-fallthrough"
#pragma clang diagnostic ignored "-Wincompatible-pointer-types-discards-qualifiers"
#pragma clang diagnostic ignored "-Wshift-negative-value"
#pragma clang diagnostic ignored "-Wsometimes-uninitialized"
/* LIBXENON-BEGIN: xe.h */
"""

LAYER_MIDDLE = r"""/* LIBXENON-END: xe.h */

/* rput32 and rput: a word, or several, to the kernel's command buffer. The
 * device's own count of them follows the kernel's (Xe_pAlign reads it), and
 * goes on alone once everything is stopped, so that Xe_pAlign still ends. */
static void put_word(struct XenosDevice *xe, u32 word) {
    if (gate.stopped) {
        xe->rb_secondary_wptr++;
        return;
    }
    xo_xe_put(word);
    xe->rb_secondary_wptr = (int)xo_xe_position();
}

static void put_words(struct XenosDevice *xe, const u32 *words, u32 count) {
    for (u32 i = 0; i < count; ++i) put_word(xe, words[i]);
}

/* Xe_pAlloc: memory the chip reads, out of the caller's block. As in
 * libxenon, no alignment asked means "aligned on its own size". */
static void *Xe_pAlloc(struct XenosDevice *xe, u32 *phys, int size, int align) {
    (void)xe;
    if (!align) align = size;
    u32 at = (gate.device_used + (u32)align - 1u) / (u32)align * (u32)align;
    if ((u32)size > SPARE_BYTES || at + (u32)size > DEVICE_BYTES - SPARE_BYTES) {
        draw_stop(XO_DRAW_MEMORY, (u32)size);
        at = DEVICE_BYTES - SPARE_BYTES;
    } else {
        gate.device_used = at + (u32)size;
    }
    if (phys) *phys = gate.bus + SMALL_BYTES + at;
    return gate.memory + SMALL_BYTES + at;
}

static void Xe_pSyncToDevice(struct XenosDevice *xe, volatile void *data, int len) {
    (void)xe;
    if (!gate.stopped) xo_dma_sync((const void *)data, (u32)len);
}

static void Xe_pSyncFromDevice(struct XenosDevice *xe, volatile void *data, int len) {
    (void)xe;
    if (!gate.stopped) xo_dma_sync((const void *)data, (u32)len);
}

/* Xe_pDebugSync (with Xe_Execute): the kernel's round trip. */
static void Xe_pDebugSync(struct XenosDevice *xe) {
    if (!gate.stopped) {
        if (xo_xe_round_trip()) draw_stop(XO_DRAW_SILENT, 0);
        else gate.frames++;
    }
    xe->rb_secondary_wptr = (int)xo_xe_position();
}

#define rput32(d) put_word(xe, (u32)(d));
#define rput(base, len) put_words(xe, (const u32 *)(base), (u32)(len));
#define rputf(d) rput32(FLOAT(d));
#define printf(...) ((void)0)
#define malloc(size) small_take((u32)(size))
#define assert(x) do { if (!(x)) draw_stop(XO_DRAW_ASSERT, __LINE__); } while (0)
#define abort() draw_stop(XO_DRAW_ABORT, __LINE__)
#define Xe_Fatal(xe, ...) draw_fatal(__LINE__)

/* LIBXENON-BEGIN: xe_internal.h */
"""

LAYER_BEFORE_XE_C = r"""/* LIBXENON-END: xe_internal.h */

/* LIBXENON-BEGIN: xe.c */
"""

SHARED_HEAD = r"""/* ---- generated: the data of libxenon's cube example ----
 * (devkitxenon/examples/xenon/graphics/cube: files/ps.psu and files/vs.vsu,
 * and source/main.c.) The two programs are kept as words: on the console
 * that is the files' own bytes. */
"""

SHARED_CALLS = r"""
/* ---- the calls of the example's main(), in its order ---- */

/* What Xe_Init leaves in the device besides starting the chip: the image
 * shown, as the chip describes it, and the two clear values. */
static void draw_device(struct XenosDevice *xe, u32 ptr, u32 pitch, u32 width, u32 height, void *base) {
    xe->default_fb.ptr = ptr;
    xe->default_fb.wpitch = pitch * 4;
    xe->default_fb.width = width;
    xe->default_fb.height = height;
    xe->default_fb.bypp = 4;
    xe->default_fb.base = base;
    xe->default_fb.format = XE_FMT_BGRA | XE_FMT_8888;
    xe->default_fb.tiled = 1;
    xe->tex_fb = xe->default_fb;
    xe->clear_color = 0;
    xe->clear_stencil_z = 0xffffff00;
}

/* "create a render target (the framebuffer)". */
static void draw_target(struct XenosDevice *xe) {
    struct XenosSurface *fb = Xe_GetFramebufferSurface(xe);
    Xe_SetRenderTarget(xe, fb);
}

/* One turn of the example's loop with nothing drawn in it: the chip copies
 * its image memory to the screen, then clears it to the colour. */
static void draw_empty_frame(struct XenosDevice *xe, u32 color) {
    Xe_InvalidateState(xe);
    Xe_SetClearColor(xe, color);
    Xe_Resolve(xe);
    Xe_Sync(xe);
}

static struct XenosShader *draw_ps, *draw_vs;
static struct XenosVertexBuffer *draw_vb;
static struct XenosIndexBuffer *draw_ib;

/* The shaders, the vertex buffer and the index buffer, once. */
static void draw_prepare(struct XenosDevice *xe) {
    draw_ps = Xe_LoadShaderFromMemory(xe, (void *)shader_3d_ps);
    Xe_InstantiateShader(xe, draw_ps, 0);

    draw_vs = Xe_LoadShaderFromMemory(xe, (void *)shader_3d_vs);
    Xe_InstantiateShader(xe, draw_vs, 0);
    Xe_ShaderApplyVFetchPatches(xe, draw_vs, 0, &vbf);

    draw_vb = Xe_CreateVertexBuffer(xe, sizeof(cube));
    void *v = Xe_VB_Lock(xe, draw_vb, 0, sizeof(cube), XE_LOCK_WRITE);
    memcpy(v, cube, sizeof(cube));
    Xe_VB_Unlock(xe, draw_vb);

    draw_ib = Xe_CreateIndexBuffer(xe, sizeof(cube_indices), XE_FMT_INDEX16);
    unsigned short *i = Xe_IB_Lock(xe, draw_ib, 0, sizeof(cube_indices), XE_LOCK_WRITE);
    memcpy(i, cube_indices, sizeof(cube_indices));
    Xe_IB_Unlock(xe, draw_ib);
}

/* One turn of the example's loop. `pose` is what its M_LoadMV(xe, 0) and
 * M_LoadMW(xe, 4) load: eight rows of four numbers. The example draws the
 * twelve triangles of the cube; `nr_primitives` says how many of them. It
 * gives them the image shown as their texture; `texture` says which image. */
static void draw_frame(struct XenosDevice *xe, const u32 *pose, struct XenosSurface *texture, int nr_primitives,
                       u32 color) {
    Xe_InvalidateState(xe);

    Xe_SetVertexShaderConstantF(xe, 0, (const float *)pose, 4);
    Xe_SetVertexShaderConstantF(xe, 4, (const float *)(pose + 16), 4);

    static const float lightDirection[] = {0, 0, -1, 0};
    Xe_SetPixelShaderConstantF(xe, 0, lightDirection, 1);

    int max_vertices = sizeof(cube)/(sizeof(*cube)*12);

    Xe_SetShader(xe, SHADER_TYPE_PIXEL, draw_ps, 0);
    Xe_SetShader(xe, SHADER_TYPE_VERTEX, draw_vs, 0);
    Xe_SetStreamSource(xe, 0, draw_vb, 0, 12);
    Xe_SetIndices(xe, draw_ib);
    Xe_SetTexture(xe, 0, texture);
    Xe_DrawIndexedPrimitive(xe, XE_PRIMTYPE_TRIANGLELIST, 0, 0, max_vertices, 0, nr_primitives);

    Xe_SetClearColor(xe, color);
    Xe_Resolve(xe);
    Xe_Sync(xe);
}

/* ---- the same calls for a program of the key (step 7): its own triangles,
 * in the example's vertex format, and its own poses ---- */
#define DRAW_MESHES 8
static struct draw_mesh {
    struct XenosVertexBuffer *vb;
    struct XenosIndexBuffer *ib;
    int vertices, primitives;
} draw_meshes[DRAW_MESHES];

/* The two shader programs, once: draw_prepare without the cube. */
static void draw_shaders(struct XenosDevice *xe) {
    draw_ps = Xe_LoadShaderFromMemory(xe, (void *)shader_3d_ps);
    Xe_InstantiateShader(xe, draw_ps, 0);

    draw_vs = Xe_LoadShaderFromMemory(xe, (void *)shader_3d_vs);
    Xe_InstantiateShader(xe, draw_vs, 0);
    Xe_ShaderApplyVFetchPatches(xe, draw_vs, 0, &vbf);
}

/* "create and fill vertex buffer", "create and fill index buffer". */
static void draw_mesh_fill(struct XenosDevice *xe, struct draw_mesh *mesh, const void *vertices, int vertex_count,
                           const void *indices, int index_count) {
    int vertex_bytes = vertex_count * 12 * (int)sizeof(float);
    int index_bytes = index_count * (int)sizeof(unsigned short);

    mesh->vb = Xe_CreateVertexBuffer(xe, vertex_bytes);
    void *v = Xe_VB_Lock(xe, mesh->vb, 0, vertex_bytes, XE_LOCK_WRITE);
    memcpy(v, vertices, vertex_bytes);
    Xe_VB_Unlock(xe, mesh->vb);

    mesh->ib = Xe_CreateIndexBuffer(xe, index_bytes, XE_FMT_INDEX16);
    unsigned short *i = Xe_IB_Lock(xe, mesh->ib, 0, index_bytes, XE_LOCK_WRITE);
    memcpy(i, indices, index_bytes);
    Xe_IB_Unlock(xe, mesh->ib);

    mesh->vertices = vertex_count;
    mesh->primitives = index_count / 3;
}

/* The start of one turn of the loop. */
static void draw_open(struct XenosDevice *xe) {
    Xe_InvalidateState(xe);
}

/* What the loop does for its cube, for one object: `pose` as in draw_frame,
 * `light` the four numbers of the example's lightDirection. */
static void draw_object(struct XenosDevice *xe, const struct draw_mesh *mesh, const u32 *pose, const u32 *light,
                        struct XenosSurface *texture) {
    Xe_SetVertexShaderConstantF(xe, 0, (const float *)pose, 4);
    Xe_SetVertexShaderConstantF(xe, 4, (const float *)(pose + 16), 4);
    Xe_SetPixelShaderConstantF(xe, 0, (const float *)light, 1);

    Xe_SetShader(xe, SHADER_TYPE_PIXEL, draw_ps, 0);
    Xe_SetShader(xe, SHADER_TYPE_VERTEX, draw_vs, 0);
    Xe_SetStreamSource(xe, 0, mesh->vb, 0, 12);
    Xe_SetIndices(xe, mesh->ib);
    Xe_SetTexture(xe, 0, texture);
    Xe_DrawIndexedPrimitive(xe, XE_PRIMTYPE_TRIANGLELIST, 0, 0, mesh->vertices, 0, mesh->primitives);
}

/* The end of the turn: "clear to...", "resolve (and clear)", "wait for render finish". */
static void draw_close(struct XenosDevice *xe, u32 color) {
    Xe_SetClearColor(xe, color);
    Xe_Resolve(xe);
    Xe_Sync(xe);
}

/* M127 (V1.2.0): for the interface's trial. What follows is drawn over what
 * is there with the picture's own transparency (libxenon's blend settings,
 * colour only), or not; the control packet goes back to libxenon's default
 * at the start of each image (Xe_InvalidateState). */
static void draw_blend(struct XenosDevice *xe, int on) {
    Xe_SetSrcBlend(xe, on ? XE_BLEND_SRCALPHA : XE_BLEND_ONE);
    Xe_SetDestBlend(xe, on ? XE_BLEND_INVSRCALPHA : XE_BLEND_ZERO);
    Xe_SetBlendOp(xe, XE_BLENDOP_ADD);
}

/* The end of an image that is not shown: libxenon's Xe_Resolve, into
 * another image of the same size (Xe_ResolveInto, colour, both cleared). */
static void draw_close_into(struct XenosDevice *xe, struct XenosSurface *into, u32 color) {
    Xe_SetClearColor(xe, color);
    Xe_ResolveInto(xe, into, XE_SOURCE_COLOR, XE_CLEAR_COLOR | XE_CLEAR_DS);
    Xe_Sync(xe);
}
"""

GUARD = "#ifdef XO_XE_CUBE       /* V1.35.0: step 6, the turning cube, for the PC's tests only (the Workshop is gone). */\n"
LAYER_TAIL = r"""/* ---- end of what the script brings ---- */
#pragma clang diagnostic pop
#undef rput32
#undef rput
#undef rputf
#undef printf
#undef malloc
#undef assert
#undef abort
#undef Xe_Fatal

static struct XenosDevice device;
static u32 cleared, cleared_start, prepared, drawn, turned;
#ifdef XO_XE_CUBE       /* V1.35.0: step 6, the turning cube, for the PC's tests only (the Workshop is gone). */
static u32 cube_before;
static struct XenosSurface cube_picture;
#endif
static struct {
    u32 on, opened, meshes, draws;      /* Step 7: a program's scene. */
} scene;
static struct XenosSurface scene_picture;
static struct {
    volatile u32 *pixels;
    u32 pitch, width, height, bytes;
} image;

/* One point of the image shown, as memory holds it now: the processor's
 * own copy of that line is dropped first. */
static u32 point(u32 x, u32 y) {
    volatile u32 *at = image.pixels + xo_video_offset(x, y, image.pitch);
    xo_dma_sync((const void *)at, 4);
    return *at;
}

static u32 corner(void) { return point(image.width / 16u, image.height / 12u); }

/* What the chip left in the image: a point near a corner, the point in the
 * middle of the triangle of step 5, and forty-eight points all over. */
static void look(struct xo_draw_report *report) {
    report->corner = corner();
    report->centre = point(image.width * 44u / 100u, image.height * 42u / 100u);
    report->points = report->same = 0;
    for (u32 j = 0; j < 6u; ++j)
        for (u32 i = 0; i < 8u; ++i) {
            report->points++;
            if (point((2u * i + 1u) * image.width / 16u, (2u * j + 1u) * image.height / 12u) == report->corner)
                report->same++;
        }
}

static u32 refuse(struct xo_draw_report *report, u32 code) {
    report->code = code;
    return code;
}

static u32 finish(struct xo_draw_report *report, u32 *done) {
    report->frames = gate.frames;
    if (gate.stopped) {
        *done = 0;
        report->line = gate.line;
        return refuse(report, gate.why);
    }
    look(report);
    *done = 1;
    return XO_DRAW_OK;
}

static void blank(struct xo_draw_report *report) {
    report->code = report->line = report->frames = report->before = 0;
    report->corner = report->centre = report->points = report->same = 0;
}

/* Half of each room must be left before anything is started: what one call
 * takes is far below that, so libxenon's code never runs out half way. */
static u32 room(void) {
    return gate.small_used <= (SMALL_BYTES - SPARE_BYTES) / 2u && gate.device_used <= (DEVICE_BYTES - SPARE_BYTES) / 2u;
}

/* The image as the processor left it goes to memory and leaves its cache:
 * the chip reads it (step 5 uses it as a texture), and what is read back
 * afterwards is what the chip wrote. */
static void hand_over(struct XenosDevice *xe) {
    xe->rb_secondary_wptr = (int)xo_xe_position();
    xo_dma_sync((const void *)image.pixels, image.bytes);
}

/* Done, on this start of the processor: started again, everything here is done again. */
u32 xo_xe_cleared(void) {
    return cleared && cleared_start == xo_xe_starts() && !gate.stopped && xo_xe_edram_ready();
}

u32 xo_xe_drawn(void) { return drawn && xo_xe_cleared(); }

#ifdef XO_XE_CUBE       /* V1.35.0: step 6, the turning cube, for the PC's tests only (the Workshop is gone). */
u32 xo_xe_cube_poses(void) { return sizeof(draw_cube_poses) / sizeof(draw_cube_poses[0]); }

u32 xo_xe_turned(void) { return turned && xo_xe_drawn(); }
#endif

static void chip_off(void);                     /* V1.49.0, at the end. */

void xo_xe_draw_forget(void) {
    chip_off();
    cleared = prepared = drawn = turned = 0;
    scene.on = scene.opened = scene.meshes = scene.draws = 0;
    gate.stopped = 0;
    gate.memory = 0;
}

/* Step 4: two turns of the example's loop with nothing drawn. The first
 * copies to the screen whatever the chip's image memory held; the second
 * copies the colour the first one cleared it to. */
u32 xo_xe_clear(u8 *memory, u32 bus, const struct xo_gpu_screen *shown, volatile u32 *pixels, u32 color,
                struct xo_draw_report *report) {
    struct xo_draw_report unused;
    struct XenosDevice *xe = &device;
    if (!report) report = &unused;
    blank(report);
    if (!xo_xe_edram_ready() || !memory || !bus || (bus % XO_DRAW_MEMORY_ALIGN) || !shown || !pixels
        || !shown->surface || !shown->width || !shown->height || shown->width > shown->pitch
        || (shown->pitch & 31u) || shown->pitch > 4096u || shown->height > 2048u)
        return refuse(report, XO_DRAW_NOT_READY);
    if (!xo_xe_cleared() || gate.memory != memory) {
        gate.stopped = gate.why = gate.line = 0;
        gate.small_used = gate.device_used = gate.frames = 0;
        gate.memory = memory;
        gate.bus = bus;
        cleared = prepared = drawn = turned = 0;
        memset(xe, 0, sizeof(*xe));
        draw_device(xe, shown->surface, shown->pitch, shown->width, shown->height, (void *)(__UINTPTR_TYPE__)pixels);
        draw_target(xe);
    }
    if (!room()) return refuse(report, XO_DRAW_MEMORY);
    image.pixels = pixels;
    image.pitch = shown->pitch;
    image.width = shown->width;
    image.height = shown->height;
    image.bytes = shown->pitch * 4u * ((shown->height + 31u) & ~31u);
    hand_over(xe);
    report->before = corner();
    draw_empty_frame(xe, color);
    draw_empty_frame(xe, color);
    cleared_start = xo_xe_starts();
    return finish(report, &cleared);
}

/* Step 5: one turn of the example's loop, with the first of the cube's
 * twelve triangles, the cube not turned. The triangle carries the image
 * that was on the screen, as the cube of the example does. */
u32 xo_xe_triangle(u32 color, struct xo_draw_report *report) {
    struct xo_draw_report unused;
    struct XenosDevice *xe = &device;
    if (!report) report = &unused;
    blank(report);
    if (!xo_xe_cleared()) return refuse(report, XO_DRAW_NOT_READY);
    if (!room()) return refuse(report, XO_DRAW_MEMORY);
    hand_over(xe);
    report->before = corner();
    if (!prepared) {
        draw_prepare(xe);
        prepared = 1;
    }
    draw_frame(xe, draw_pose_0, Xe_GetFramebufferSurface(xe), 1, color);
    return finish(report, &drawn);
}

#ifdef XO_XE_CUBE       /* V1.35.0: step 6, the turning cube, for the PC's tests only (the Workshop is gone). */
/* Step 6: one turn of the example's loop, whole: the twelve triangles of
 * the cube, turned a little more on each turn; turn 0 to the last is one
 * whole turn of the cube. The example gives the cube the image shown as
 * its texture; drawn into at every turn, that image soon holds nothing but
 * the clear colour, and a cube seen from the front is no longer seen (the
 * console trial of M52). So the cube carries `picture` instead: an image
 * kept aside, laid out as the one shown and never drawn into by the chip;
 * 0 is the example's way. The caller makes the turns one after the other,
 * from 0; the step is done once the last one came back. */
u32 xo_xe_cube(u32 turn, u32 color, u32 picture, volatile u32 *picture_pixels, struct xo_draw_report *report) {
    struct xo_draw_report unused;
    struct XenosDevice *xe = &device;
    u32 done = 0;
    if (!report) report = &unused;
    blank(report);
    if (!xo_xe_drawn() || turn >= xo_xe_cube_poses() || (picture & 0xfffu) || (picture && !picture_pixels))
        return refuse(report, XO_DRAW_NOT_READY);
    if (!room()) return refuse(report, XO_DRAW_MEMORY);
    if (!turn) {
        turned = 0;
        hand_over(xe);
        if (picture) xo_dma_sync((const void *)picture_pixels, image.bytes);
        cube_before = corner();
    } else {
        xe->rb_secondary_wptr = (int)xo_xe_position();   /* The processor wrote nothing in the images since. */
    }
    report->before = cube_before;
    struct XenosSurface *texture = Xe_GetFramebufferSurface(xe);
    if (picture) {
        memcpy(&cube_picture, texture, sizeof(cube_picture));
        cube_picture.ptr = picture;
        cube_picture.base = (void *)(__UINTPTR_TYPE__)picture_pixels;
        texture = &cube_picture;
    }
    draw_frame(xe, draw_cube_poses[turn], texture, (int)(sizeof(cube_indices) / sizeof(*cube_indices) / 3), color);
    u32 code = finish(report, &done);
    if (done && turn + 1u == xo_xe_cube_poses()) turned = 1;
    return code;
}
#endif

/* ---- step 7: a scene, for a program of the key ----
 * The program gives its triangles (a "mesh": corners in the example's
 * format of twelve numbers, and indices), then for each image says which
 * mesh to draw with which pose, and asks for the image to be shown.
 * Everything a program gives is checked before libxenon's code sees it. */
static u32 scene_ready(void) { return scene.on && xo_xe_cleared(); }

u32 xo_xe_scene_on(void) { return scene_ready(); }

/* Always from nothing: the room given to libxenon's code is used again from
 * its start, so that one program after another never fills it. Then the
 * two empty images of step 4, and the two shader programs. */
u32 xo_xe_scene_start(u8 *memory, u32 bus, const struct xo_gpu_screen *shown, volatile u32 *pixels, u32 color,
                      struct xo_draw_report *report) {
    struct xo_draw_report unused;
    if (!report) report = &unused;
    cleared = prepared = drawn = turned = 0;
    scene.on = scene.opened = scene.meshes = scene.draws = 0;
    u32 code = xo_xe_clear(memory, bus, shown, pixels, color, report);
    if (code) return code;
    draw_shaders(&device);
    if (gate.stopped) {
        cleared = 0;
        report->line = gate.line;
        return refuse(report, gate.why);
    }
    scene.on = 1;
    return XO_DRAW_OK;
}

/* A mesh: its number, from 1, or 0 when it cannot be taken. */
u32 xo_xe_scene_mesh(const void *vertices, u32 vertex_count, const unsigned short *indices, u32 index_count) {
    struct XenosDevice *xe = &device;
    if (!scene_ready() || !vertices || !indices || scene.meshes >= DRAW_MESHES) return 0;
    if (vertex_count < 3u || vertex_count > XO_SCENE_VERTICES) return 0;
    if (index_count < 3u || index_count > XO_SCENE_INDICES || index_count % 3u) return 0;
    for (u32 i = 0; i < index_count; ++i)
        if (indices[i] >= vertex_count) return 0;
    /* Room for both buffers as Xe_pAlloc will place them, and for libxenon's small records. */
    u32 at = ((gate.device_used + 0xfffu) & ~0xfffu) + vertex_count * 48u;
    at = ((at + 31u) & ~31u) + index_count * 2u;
    if (at > DEVICE_BYTES - SPARE_BYTES || gate.small_used + 0x400u > SMALL_BYTES - SPARE_BYTES) return 0;
    xe->rb_secondary_wptr = (int)xo_xe_position();
    draw_mesh_fill(xe, &draw_meshes[scene.meshes], vertices, (int)vertex_count, indices, (int)index_count);
    if (gate.stopped) return 0;
    return ++scene.meshes;
}

/* One object of the image being made. `pose`: thirty-two numbers, `light`:
 * four, as bit patterns. `picture` is what the object carries, as in step 6. */
static struct XenosSurface scene_custom;           /* V1.8.0: a picture of its own size. */
static u32 scene_custom_on;

u32 xo_xe_scene_draw(u32 mesh, const u32 *pose, const u32 *light, u32 picture) {
    struct XenosDevice *xe = &device;
    if (!scene_ready() || !mesh || mesh > scene.meshes || !pose || !light || (picture & 0xfffu)) return 0;
    if (scene.draws >= XO_SCENE_DRAWS) return 0;
    xe->rb_secondary_wptr = (int)xo_xe_position();
    if (!scene.opened) {
        draw_open(xe);
        scene.opened = 1;
    }
    struct XenosSurface *texture = Xe_GetFramebufferSurface(xe);
    if (picture && scene_custom_on && picture == scene_custom.ptr) {
        texture = &scene_custom;                    /* V1.8.0. */
    } else if (picture) {
        memcpy(&scene_picture, texture, sizeof(scene_picture));
        scene_picture.ptr = picture;
        scene_picture.base = (void *)(__UINTPTR_TYPE__)picture;
        texture = &scene_picture;
    }
    draw_object(xe, &draw_meshes[mesh - 1u], pose, light, texture);
    scene.draws++;
    return !gate.stopped;
}

/* The image is finished: the chip copies it to the screen, and its image
 * memory takes `color` for the next one. */
u32 xo_xe_scene_show(u32 color, struct xo_draw_report *report) {
    struct xo_draw_report unused;
    struct XenosDevice *xe = &device;
    if (!report) report = &unused;
    blank(report);
    if (!scene_ready()) return refuse(report, XO_DRAW_NOT_READY);
    xe->rb_secondary_wptr = (int)xo_xe_position();
    if (!scene.opened) draw_open(xe);
    draw_close(xe, color);
    scene.opened = scene.draws = 0;
    report->frames = gate.frames;
    if (gate.stopped) {
        scene.on = 0;
        report->line = gate.line;
        return refuse(report, gate.why);
    }
    return XO_DRAW_OK;
}

/* The program is done with it: steps 4 to 6 are to be done again too, since
 * the room they worked in was used for something else. */
void xo_xe_scene_end(void) {
    chip_off();                                 /* V1.49.0: the program's chip ends with it. */
    scene.on = scene.opened = scene.meshes = scene.draws = 0;
    cleared = prepared = drawn = turned = 0;
}

/* ---- M127 (V1.2.0): the interface's trial ----
 * What is drawn next in the image being made is laid over what is there
 * with its picture's transparency (1), or covers it (0). */
u32 xo_xe_scene_blend(u32 on) {
    struct XenosDevice *xe = &device;
    if (!scene_ready() || on > 1u) return 0;
    xe->rb_secondary_wptr = (int)xo_xe_position();
    if (!scene.opened) {
        draw_open(xe);
        scene.opened = 1;
    }
    draw_blend(xe, (int)on);
    return !gate.stopped;
}

/* The image is finished, but not shown: the chip copies it into the image
 * at `target` (the address it uses, a multiple of 4096, laid out as the
 * image shown), and its image memory takes `color` for the next one. */
static struct XenosSurface scene_into;
u32 xo_xe_scene_show_into(u32 color, u32 target, struct xo_draw_report *report) {
    struct xo_draw_report unused;
    struct XenosDevice *xe = &device;
    if (!report) report = &unused;
    blank(report);
    if (!scene_ready() || !target || (target & 0xfffu)) return refuse(report, XO_DRAW_NOT_READY);
    xe->rb_secondary_wptr = (int)xo_xe_position();
    if (!scene.opened) draw_open(xe);
    memcpy(&scene_into, Xe_GetFramebufferSurface(xe), sizeof(scene_into));
    scene_into.ptr = target;
    scene_into.base = (void *)(__UINTPTR_TYPE__)target;
    draw_close_into(xe, &scene_into, color);
    scene.opened = scene.draws = 0;
    report->frames = gate.frames;
    if (gate.stopped) {
        scene.on = 0;
        report->line = gate.line;
        return refuse(report, gate.why);
    }
    return XO_DRAW_OK;
}

/* ---- V1.8.0 (the user's decision, 5 December 2026: the chip draws the
 * interface): a picture of its own size, and laying over with colours
 * already weighed by their transparency. Only libxenon's functions and
 * values (Xe_GetFramebufferSurface's description with its size changed,
 * libxenon's use_filtering; Xe_SetSrcBlend, Xe_SetDestBlend, Xe_SetBlendOp). */
u32 xo_xe_scene_picture(u32 address, u32 width, u32 height, u32 pitch, u32 smooth) {
    if (!address) {
        scene_custom_on = 0;
        return 1;
    }
    if ((address & 0xfffu) || !width || !height || pitch < width || (pitch & 31u) || width > 4096u || height > 4096u)
        return 0;
    memcpy(&scene_custom, Xe_GetFramebufferSurface(&device), sizeof(scene_custom));
    scene_custom.ptr = address;
    scene_custom.base = (void *)(__UINTPTR_TYPE__)address;
    scene_custom.width = (int)width;
    scene_custom.height = (int)height;
    scene_custom.wpitch = (int)(pitch * 4u);
    scene_custom.use_filtering = smooth ? 1 : 0;
    scene_custom_on = 1;
    return 1;
}

u32 xo_xe_scene_blend_over(void) {
    struct XenosDevice *xe = &device;
    if (!scene_ready()) return 0;
    xe->rb_secondary_wptr = (int)xo_xe_position();
    if (!scene.opened) {
        draw_open(xe);
        scene.opened = 1;
    }
    Xe_SetSrcBlend(xe, XE_BLEND_ONE);
    Xe_SetDestBlend(xe, XE_BLEND_INVSRCALPHA);
    Xe_SetBlendOp(xe, XE_BLENDOP_ADD);
    return !gate.stopped;
}


/* ---- V1.49.0 (the user's "A, par la puce" then "Oui, commence", 10 December 2026): the chip for a program
 * (docs/PUCE-PROGRAMMES.md, services chip_* of version 18). libxenon's own functions only, as for the scene;
 * what reaches them was checked first (kernel/chip_check.c): a shader's file, then its code as the chip will
 * run it, each order of a list, every address (the chip's own, given by the kernel). Textures 0 to 15 and the
 * vertices' constant 95, the only ones a program's shader may read, are all set at each list: the
 * program's, or an empty picture of the kernel's. Each list ends with the chip done (Xe_Sync): it never
 * reads a program's memory after chip_run has answered. */
struct chip_room {
    u32 on, shaders, empty_phys;
    struct XenosShader *shader[XO_CHIP_SHADERS_MOST];
    u8 kind[XO_CHIP_SHADERS_MOST];
    u16 stride[XO_CHIP_SHADERS_MOST];
    struct XenosSurface empty, texture[XO_CHIP_TEXTURES];
    struct XenosVertexBuffer nothing, stream;
};
/* Taken out of libxenon's room when a program starts the chip (4.8 KiB the kernel's window keeps), forgotten
 * when it ends: the room is used again from its start by whoever starts the chip next. */
static struct chip_room *chip;

static void chip_off(void) { chip = NULL; }

static u32 chip_ready(void) { return chip && xo_xe_cleared() && chip->on; }

u32 xo_xe_chip_on(void) { return chip_ready(); }

/* As the scene starts: libxenon's room from its start, the two empty images of step 4; then the empty picture
 * (4 KiB of nothing, 32 x 32 points) that every slot the program leaves empty shows, and its vertices too. */
u32 xo_xe_chip_start(u8 *memory, u32 bus, const struct xo_gpu_screen *shown, volatile u32 *pixels, u32 color,
                     struct xo_draw_report *report) {
    struct xo_draw_report unused;
    struct XenosDevice *xe = &device;
    if (!report) report = &unused;
    cleared = prepared = drawn = turned = 0;
    scene.on = scene.opened = scene.meshes = scene.draws = 0;
    chip_off();
    u32 code = xo_xe_clear(memory, bus, shown, pixels, color, report);
    if (code) return code;
    chip = small_take(sizeof(*chip));
    memset(chip, 0, sizeof(*chip));
    void *empty = Xe_pAlloc(xe, &chip->empty_phys, 4096, 4096);
    memset(empty, 0, 4096);
    Xe_pSyncToDevice(xe, empty, 4096);
    if (gate.stopped) {
        chip_off();
        cleared = 0;
        report->line = gate.line;
        return refuse(report, gate.why);
    }
    chip->empty.width = chip->empty.height = 32;
    chip->empty.wpitch = 32 * 4;
    chip->empty.hpitch = 32;
    chip->empty.bypp = 4;
    chip->empty.format = XE_FMT_8888 | XE_FMT_BGRA;
    chip->empty.ptr = chip->empty_phys;
    chip->empty.base = empty;
    chip->nothing.phys_base = chip->empty_phys;
    chip->nothing.space = 4096 / 4;                  /* In words: the chip's limit for the vertices it fetches. */
    chip->nothing.base = empty;
    chip->on = 1;
    return XO_DRAW_OK;
}

/* A program's shader: its number from 1, or 0 with the reason in *why (XO_CHIP_*, or XO_CHIP_LIST + 100 when
 * the room is used up). The kernel's own copy is read, never the program's memory again. */
u32 xo_xe_chip_shader(const u8 *given, u32 bytes, u32 kind, const u32 *format, u32 elements, u32 *why) {
    struct XenosDevice *xe = &device;
    struct xo_chip_layout layout;
    u32 code, at = 0, phys = 0;
    *why = XO_CHIP_STATE;
    if (!chip_ready() || !given || chip->shaders >= XO_CHIP_SHADERS_MOST) return 0;
    *why = XO_CHIP_BAD_HEADER;
    if (bytes < 36u || bytes > XO_CHIP_BLOB_MOST || (bytes & 3u) || kind > XO_CHIP_KIND_PIXEL) return 0;
    /* Room for the copy, its code and libxenon's record, leaving half of each room as every call does. */
    *why = XO_CHIP_LIST + 100u;
    if (gate.device_used + bytes + XO_CHIP_CODE_MOST + 0x200u > (DEVICE_BYTES - SPARE_BYTES) / 2u
        || gate.small_used + 0x200u > (SMALL_BYTES - SPARE_BYTES) / 2u)
        return 0;
    u8 *copy = Xe_pAlloc(xe, &phys, (int)bytes, 16);
    memcpy(copy, given, bytes);                     /* Read once: what is checked is what libxenon reads. */
    code = xo_chip_shader_layout(copy, bytes, kind, format, elements, &layout);
    if (code) {
        *why = code;
        return 0;
    }
    xe->rb_secondary_wptr = (int)xo_xe_position();
    struct XenosShader *sh = Xe_LoadShaderFromMemory(xe, copy);
    Xe_InstantiateShader(xe, sh, 0);
    if (kind == XO_CHIP_KIND_VERTEX) {
        struct XenosVBFFormat given_format;     /* Not vbf: the example's own, above. */
        memset(&given_format, 0, sizeof(given_format));
        given_format.num = (int)elements;
        for (u32 e = 0; e < elements; ++e) {
            given_format.e[e].usage = (int)format[3u * e];
            given_format.e[e].index = (int)format[3u * e + 1u];
            given_format.e[e].fmt = (int)format[3u * e + 2u];
        }
        Xe_ShaderApplyVFetchPatches(xe, sh, 0, &given_format);
    }
    *why = XO_CHIP_STATE;
    if (gate.stopped) return 0;
    /* The code as the chip will run it: libxenon rewrote parts of its vertex fetches. */
    code = xo_chip_microcode((const u8 *)sh->shader_instance[0], sh->shader_phys_size, kind, &at);
    if (code) {
        *why = code | (at << 8);
        return 0;
    }
    chip->shader[chip->shaders] = sh;
    chip->kind[chip->shaders] = (u8)kind;
    chip->stride[chip->shaders] = (u16)layout.stride;
    *why = XO_CHIP_OK;
    return ++chip->shaders;
}

/* For the list's check: 1 when `number` is a shader of `kind` that passed both checks. */
u32 xo_xe_chip_kind(u32 number, u32 kind, u32 *stride) {
    if (!chip_ready() || !number || number > chip->shaders || chip->kind[number - 1u] != kind) return 0;
    *stride = chip->stride[number - 1u];
    return 1;
}

static float chip_number(u32 bits) {
    float f;
    memcpy(&f, &bits, sizeof(f));
    return f;
}

/* A list that passed xo_chip_list (its addresses already the chip's): each order is one of libxenon's calls. */
u32 xo_xe_chip_run(const u32 *list, u32 words, struct xo_draw_report *report) {
    struct xo_draw_report unused;
    struct XenosDevice *xe = &device;
    u32 shown = 0;
    if (!report) report = &unused;
    blank(report);
    if (!chip_ready() || !list || !words) return refuse(report, XO_DRAW_NOT_READY);
    if (gate.device_used > DEVICE_BYTES - SPARE_BYTES || gate.small_used > SMALL_BYTES - SPARE_BYTES)
        return refuse(report, XO_DRAW_MEMORY);
    xe->rb_secondary_wptr = (int)xo_xe_position();
    Xe_InvalidateState(xe);
    for (int slot = 0; slot < (int)XO_CHIP_TEXTURES; ++slot) Xe_SetTexture(xe, slot, &chip->empty);
    Xe_SetStreamSource(xe, 0, &chip->nothing, 0, 4);
    for (u32 i = 0; i < words && !gate.stopped;) {
        u32 order = list[i] >> 24, n = list[i] & 0xffffffu;
        const u32 *v = list + i + 1u;
        switch (order) {
        case XO_CHIP_TEXTURE:
            if (!v[1]) {
                Xe_SetTexture(xe, (int)v[0], &chip->empty);
            } else {
                struct XenosSurface *t = &chip->texture[v[0]];
                *t = chip->empty;
                t->ptr = v[1];
                t->base = NULL;
                t->width = (int)v[2];
                t->height = (int)v[3];
                t->wpitch = (int)(v[4] * 4u);
                t->hpitch = (int)((v[3] + 31u) & ~31u);
                t->format = XE_FMT_8888 | (v[5] == XO_CHIP_FORMAT_ARGB ? XE_FMT_ARGB : XE_FMT_BGRA);
                t->use_filtering = (int)(v[6] & XO_CHIP_SMOOTH);
                t->u_addressing = (int)((v[6] >> 4) & 7u);
                t->v_addressing = (int)((v[6] >> 8) & 7u);
                Xe_SetTexture(xe, (int)v[0], t);
            }
            /* libxenon marks the constants from (slot * 4) / 3 on: slots 3, 6, 9... would not be sent again
             * within a list. Their own group too (three of the vertices' constants each). */
            Xe_DirtyFetch(xe, (int)(v[0] * 3u), 3);
            break;
        case XO_CHIP_STREAM:
            chip->stream = chip->nothing;
            chip->stream.phys_base = v[0];
            chip->stream.space = (int)(v[1] / 4u);   /* In words, as the chip counts them. */
            chip->stream.base = NULL;
            Xe_SetStreamSource(xe, 0, &chip->stream, 0, 4);
            break;
        case XO_CHIP_SHADERS:
            Xe_SetShader(xe, SHADER_TYPE_VERTEX, chip->shader[v[0] - 1u], 0);
            Xe_SetShader(xe, SHADER_TYPE_PIXEL, chip->shader[v[1] - 1u], 0);
            break;
        case XO_CHIP_VS_CONSTANTS:
            Xe_SetVertexShaderConstantF(xe, (int)v[0], (const float *)(v + 2), (int)v[1]);
            break;
        case XO_CHIP_PS_CONSTANTS:
            Xe_SetPixelShaderConstantF(xe, (int)v[0], (const float *)(v + 2), (int)v[1]);
            break;
        case XO_CHIP_BOOL:
            if (v[0] == XO_CHIP_KIND_PIXEL) Xe_SetPixelShaderConstantB(xe, (int)v[1], (int)v[2]);
            else Xe_SetVertexShaderConstantB(xe, (int)v[1], (int)v[2]);
            break;
        case XO_CHIP_BLEND:
            Xe_SetBlendControl(xe, (int)v[0], (int)v[1], (int)v[2], (int)v[3], (int)v[4], (int)v[5]);
            break;
        case XO_CHIP_DEPTH:
            Xe_SetZEnable(xe, (int)v[0]);
            Xe_SetZWrite(xe, (int)v[1]);
            Xe_SetZFunc(xe, (int)v[2]);
            break;
        case XO_CHIP_ALPHA:
            Xe_SetAlphaTestEnable(xe, (int)v[0]);
            Xe_SetAlphaFunc(xe, v[1]);
            Xe_SetAlphaRef(xe, chip_number(v[2]));
            break;
        case XO_CHIP_CULL:
            Xe_SetCullMode(xe, v[0]);
            break;
        case XO_CHIP_FILL:
            Xe_SetFillMode(xe, (int)v[0], (int)v[1]);
            break;
        case XO_CHIP_SCISSOR:
            Xe_SetScissor(xe, (int)v[0], (int)v[1], (int)v[2], (int)v[3], (int)v[4]);
            break;
        case XO_CHIP_CLEAR:
            Xe_SetClearColor(xe, v[0]);
            Xe_Clear(xe, (int)v[1]);
            break;
        case XO_CHIP_DRAW:
            Xe_DrawPrimitive(xe, (int)v[0], (int)v[1], (int)v[2]);
            break;
        case XO_CHIP_SHOW:
            draw_close(xe, v[0]);                   /* Resolve to the screen, then the chip done. */
            shown = 1;
            break;
        default:
            draw_stop(XO_DRAW_FATAL, __LINE__);     /* Cannot be: the list was checked. */
            break;
        }
        i += 1u + n;
    }
    if (!shown) Xe_Sync(xe);                        /* Done with the program's memory before the answer. */
    report->frames = gate.frames;
    if (gate.stopped) {
        chip_off();
        report->line = gate.line;
        return refuse(report, gate.why);
    }
    return XO_DRAW_OK;
}
"""

HARNESS = r"""/* libxenon's whole, original xe.c, run on a PC for the tests. Written by
 * scripts/xe_draw_from_libxenon.py; nothing of it is kept. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <malloc.h>
#include <assert.h>
#include <time.h>
#include <stdint.h>
#include <stddef.h>
#include <math.h>
#include <xetypes.h>

#define __asm__(x)                      /* Its one instruction for the console's processor. */
#include "xe.c"
#undef __asm__
#include "xee.h"

#define BLOCK_BUS @@BUS@@u
#define SMALL_BYTES 0x40000u
#define BLOCK_BYTES 0x400000u
void *VirtualAlloc(void *, size_t, unsigned long, unsigned long);

static unsigned char *arena;            /* At the very address the kernel's block would have. */
static unsigned arena_used;
static struct XenosDevice *the_xe;

void *memalign(size_t align, size_t size) {
    unsigned at = (arena_used + (unsigned)align - 1u) / (unsigned)align * (unsigned)align;
    if (at + size > BLOCK_BYTES - SMALL_BYTES) {
        fprintf(stderr, "the block is full\n");
        exit(2);
    }
    arena_used = at + (unsigned)size;
    return arena + at;
}

/* Commands handed over: printed. */
void memdcbst(void *addr, int len) {
    unsigned char *a = addr, *s = (unsigned char *)the_xe->rb_secondary;
    if (!s || a < s || a >= s + RINGBUFFER_SECONDARY_SIZE * 4) return;
    printf("B");
    for (int i = 0; i < len / 4; ++i) printf(" %08x", ((u32 *)a)[i]);
    printf("\n");
}

/* The chip's answer to a round trip: the number that was sent. */
void memdcbf(void *addr, int len) {
    if (len == 4 && addr == (void *)((char *)the_xe->rb + SCRATCH_WRITEBACK)) *(u32 *)addr = the_xe->frameidx;
}

static void pose(struct XenosDevice *xe, int f) {
    glLoadIdentity();
    glPushMatrix();
    glTranslate(0, 0, -3);
    glRotate(f / 100.0, .5, .1, 1);
    M_LoadMV(xe, 0);
    M_LoadMW(xe, 4);
    glPopMatrix();
}

#ifndef POSE_ONLY
@@SHARED@@
static void dump(const char *name) {
    printf("A %s ", name);
    for (unsigned i = 0; i < arena_used; ++i) printf("%02x", arena[i]);
    printf("\n");
}
#endif

#ifdef SCENE
/* What a program could give: the example's cube, and a square of its own. */
static const float scene_square[] = {
    -1.0, -1.0, 0.0,   0.0, 0.0, -1.0,   1.0, 0.0, 0.0,   0.0,   0.0, 1.0,
    -1.0,  1.0, 0.0,   0.0, 0.0, -1.0,   1.0, 0.0, 0.0,   0.0,   0.0, 0.0,
     1.0,  1.0, 0.0,   0.0, 0.0, -1.0,   1.0, 0.0, 0.0,   0.0,   1.0, 0.0,
     1.0, -1.0, 0.0,   0.0, 0.0, -1.0,   1.0, 0.0, 0.0,   0.0,   1.0, 1.0,
};
static const unsigned short scene_square_indices[] = {0, 1, 2, 0, 2, 3};
static const float scene_light_0[] = {0, 0, -1, 0};
static const float scene_light_1[] = {0, 0.5, -0.5, 0};

static void data(const char *name, const void *bytes, unsigned count) {
    printf("D %s ", name);
    for (unsigned i = 0; i < count; ++i) printf("%02x", ((const unsigned char *)bytes)[i]);
    printf("\n");
}
#endif

int main(void) {
    static struct XenosDevice device;
    struct XenosDevice *xe = &device;
    the_xe = xe;
    void *block = VirtualAlloc((void *)(size_t)BLOCK_BUS, BLOCK_BYTES, 0x3000, 4);
    if (block != (void *)(size_t)BLOCK_BUS) {
        fprintf(stderr, "no memory at the wanted address\n");
        return 3;
    }
    arena = (unsigned char *)block + SMALL_BYTES;
    memset(xe, 0, sizeof(*xe));
    xe->regs = calloc(0x10000, 1);
    xe->rb = calloc(WRITEBACK_ZONE_SIZE, 1);
    xe->rb_primary = calloc(RINGBUFFER_PRIMARY_SIZE, 4);
    xe->rb_secondary = calloc(RINGBUFFER_SECONDARY_SIZE, 4);
    xe->rb_secondary_base = 0x0a000000;
    M_BuildPersp(&g_proj, 45.0 / 180.0 * M_PI, 640.0/480.0, 1, 200.0);
#ifdef SCENE
    data("cube", cube, sizeof(cube));
    data("cube_indices", cube_indices, sizeof(cube_indices));
    data("square", scene_square, sizeof(scene_square));
    data("square_indices", scene_square_indices, sizeof(scene_square_indices));
    data("pose_a", draw_cube_poses[10], sizeof(draw_cube_poses[0]));
    data("pose_b", draw_cube_poses[200], sizeof(draw_cube_poses[0]));
    data("pose_c", draw_cube_poses[400], sizeof(draw_cube_poses[0]));
    data("light_0", scene_light_0, sizeof(scene_light_0));
    data("light_1", scene_light_1, sizeof(scene_light_1));
    draw_device(xe, @@FB@@u, @@PITCH@@, @@WIDTH@@, @@HEIGHT@@, (void *)(size_t)@@FB@@u);
    draw_target(xe);
    draw_empty_frame(xe, @@COLOR@@u);
    draw_empty_frame(xe, @@COLOR@@u);
    draw_shaders(xe);
    draw_mesh_fill(xe, &draw_meshes[0], cube, sizeof(cube) / (12 * sizeof(float)), cube_indices,
                   sizeof(cube_indices) / sizeof(*cube_indices));
    draw_mesh_fill(xe, &draw_meshes[1], scene_square, 4, scene_square_indices, 6);
    dump("scene-meshes");
    static struct XenosSurface picture;         /* The image shown, somewhere else. */
    picture = *Xe_GetFramebufferSurface(xe);
    picture.ptr = @@PICTURE@@u;
    picture.base = (void *)(size_t)@@PICTURE@@u;
    /* One object. */
    draw_open(xe);
    draw_object(xe, &draw_meshes[0], draw_cube_poses[10], (const u32 *)scene_light_0, &picture);
    draw_close(xe, @@COLOR2@@u);
    /* Two objects. */
    draw_open(xe);
    draw_object(xe, &draw_meshes[0], draw_cube_poses[200], (const u32 *)scene_light_0, &picture);
    draw_object(xe, &draw_meshes[1], draw_cube_poses[400], (const u32 *)scene_light_1, &picture);
    draw_close(xe, @@COLOR2@@u);
    /* None. */
    draw_open(xe);
    draw_close(xe, @@COLOR2@@u);
    /* M127: the square laid over the cube with its transparency, copied into the picture. */
    draw_open(xe);
    draw_object(xe, &draw_meshes[0], draw_cube_poses[10], (const u32 *)scene_light_0, &picture);
    draw_blend(xe, 1);
    draw_object(xe, &draw_meshes[1], draw_cube_poses[400], (const u32 *)scene_light_1, &picture);
    draw_blend(xe, 0);
    draw_close_into(xe, &picture, @@COLOR2@@u);
    dump("scene");
#elif defined(POSE_ONLY)
    for (int f = 0; f <= @@POSES@@ * @@STEP@@; f += @@STEP@@) {
        pose(xe, f);
        printf("P");
        for (int i = 0; i < 32; ++i) printf(" %08x", ((u32 *)xe->alu_constants)[i]);
        printf("\n");
    }
#else
    draw_device(xe, @@FB@@u, @@PITCH@@, @@WIDTH@@, @@HEIGHT@@, (void *)(size_t)@@FB@@u);
    draw_target(xe);
    draw_empty_frame(xe, @@COLOR@@u);
    draw_empty_frame(xe, @@COLOR@@u);
    dump("clear");
    draw_prepare(xe);
    pose(xe, 0);
    if (memcmp(xe->alu_constants, draw_pose_0, sizeof(draw_pose_0))) {
        fprintf(stderr, "the pose kept differs from the one the example computes\n");
        return 4;
    }
    draw_frame(xe, draw_pose_0, Xe_GetFramebufferSurface(xe), 1, @@COLOR@@u);
    dump("triangle");
    draw_frame(xe, draw_pose_0, Xe_GetFramebufferSurface(xe), 1, @@COLOR@@u);
    dump("triangle-again");
    static struct XenosSurface picture;         /* The image shown, somewhere else. */
    picture = *Xe_GetFramebufferSurface(xe);
    picture.ptr = @@PICTURE@@u;
    picture.base = (void *)(size_t)@@PICTURE@@u;
    for (int k = 1; k <= @@POSES@@; ++k) {      /* The example's loop, one turn in @@STEP@@. */
        pose(xe, k * @@STEP@@);
        if (memcmp(xe->alu_constants, draw_cube_poses[k - 1], sizeof(draw_cube_poses[0]))) {
            fprintf(stderr, "a pose kept differs from the one the example computes\n");
            return 4;
        }
        draw_frame(xe, draw_cube_poses[k - 1], &picture, sizeof(cube_indices)/sizeof(*cube_indices) / 3, @@COLOR@@u);
    }
    dump("cube");
    /* Once more the example's own way: the image shown as the texture. */
    draw_frame(xe, draw_cube_poses[0], Xe_GetFramebufferSurface(xe), sizeof(cube_indices)/sizeof(*cube_indices) / 3,
               @@COLOR@@u);
#endif
    return 0;
}
"""


def drawing(xenos, work):
    xenos, work = xenos.resolve(), work.resolve()
    example =xenos.parents[2] / "devkitxenon/examples/xenon/graphics/cube"
    assert (example / "source/main.c").is_file(), example
    zig = find_zig()

    # ---- what is carried unchanged
    header = read_lines(xenos / "xe.h")
    h_first = find(header, lambda l: l.startswith("#define XE_MAX_INDICES_PER_DRAW"))
    h_last = find(header, lambda l: l.startswith("int Xe_IsVBlank("))
    xe_h = region("xe.h", header, h_first, h_last)
    inner = read_lines(xenos / "xe_internal.h")
    i_first = find(inner, lambda l: l.startswith("static inline int FLOAT("))
    xe_internal = region("xe_internal.h", inner, i_first, find(inner, lambda l: l == "}", i_first))
    source = read_lines(xenos / "xe.c")
    ranges = pieces_of_xe_c(source)
    xe_c = "\n".join(region("xe.c", source, first, last) for first, last in ranges)
    digest = hashlib.sha256((xe_h + xe_internal + xe_c).encode("utf-8")).hexdigest()

    # ---- the example's data
    main_c = (example / "source/main.c").read_text(encoding="utf-8", errors="replace").replace("\r", "")

    def bytes_of(name, path):
        body = re.search(r"static unsigned char " + name + r"\[\] = \{(.*?)\};", main_c, re.S).group(1)
        data = bytes(int(token, 16) for token in re.findall(r"0x[0-9a-fA-F]{2}", body))
        assert data == path.read_bytes(), name      # The array of main.c is the file next to it.
        return data

    ps = bytes_of("shader_3d_ps", example / "files/ps.psu")
    vs = bytes_of("shader_3d_vs", example / "files/vs.vsu")
    vbf = re.search(r"static const struct XenosVBFFormat vbf =.*?\n\t\};", main_c, re.S).group(0)
    cube = re.search(r"float cube\[\] = \{.*?\n\t\};", main_c, re.S).group(0)
    indices = re.search(r"unsigned short cube_indices\[\] = \{.*?\};", main_c, re.S).group(0)
    data = (SHARED_HEAD + c_words("shader_3d_ps", words_of(ps)) + "\n" + c_words("shader_3d_vs", words_of(vs))
            + "\n" + vbf + "\n\nstatic const " + cube + "\n\nstatic const " + indices + "\n")

    # ---- the original code, built for the PC
    stubs = work / "draw_stubs"
    for folder in ("xenos", "xenon_smc", "time"):
        (stubs / folder).mkdir(parents=True, exist_ok=True)
    (stubs / "xetypes.h").write_text(
        "#ifndef STUB_XETYPES_H\n#define STUB_XETYPES_H\n#include <stdint.h>\n#include <stddef.h>\n"
        "typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;\n"
        "typedef int8_t s8; typedef int16_t s16; typedef int32_t s32; typedef int64_t s64;\n"
        "void *memalign(size_t align, size_t size);\n#endif\n", encoding="utf-8", newline="\n")
    (stubs / "cache.h").write_text("void memdcbst(void *addr, int len);\nvoid memdcbf(void *addr, int len);\n",
                                   encoding="utf-8", newline="\n")
    for empty in ("xenon_smc/xenon_smc.h", "debug.h"):
        (stubs / empty).write_text("", encoding="utf-8", newline="\n")
    # Only the starting of the chip waits, and it is not run here.
    (stubs / "time/time.h").write_text("static inline void udelay(int microseconds) { (void)microseconds; }\n",
                                       encoding="utf-8", newline="\n")
    shutil.copyfile(xenos / "xe.h", stubs / "xenos/xe.h")

    def build(name, shared, defines):
        text = HARNESS.replace("@@SHARED@@", shared)
        for key, value in (("BUS", "0x%08x" % BUS), ("FB", "0x%08x" % SCREEN[0]), ("PITCH", str(SCREEN[1])),
                           ("WIDTH", str(SCREEN[2])), ("HEIGHT", str(SCREEN[3])), ("COLOR", "0x%08x" % COLOR),
                           ("POSES", str(CUBE_POSES)), ("STEP", str(CUBE_STEP)), ("PICTURE", "0x%08x" % PICTURE),
                           ("COLOR2", "0x%08x" % SCENE_COLOR)):
            text = text.replace("@@" + key + "@@", value)
        (work / (name + ".c")).write_text(text, encoding="utf-8", newline="\n")
        exe = work / (name + ".exe")
        # libxenon shifts a one into the sign bit ("1 << 31"): as on the console, that is no fault here.
        subprocess.run([zig, "cc", "-O0", "-w", "-fwrapv", "-fno-sanitize=undefined", *defines,
                        "-I", str(stubs), "-I", str(xenos),
                        "-I", str(example / "source"), "-o", str(exe), str(work / (name + ".c")),
                        str(example / "source/engine.c"), str(example / "source/xee.c"), str(xenos / "ucode.c")],
                       check=True, cwd=str(work))
        return subprocess.run([str(exe)], check=True, capture_output=True, text=True).stdout.splitlines()

    poses = [[int(word, 16) for word in line.split()[1:]] for line in build("draw_pose", "", ["-DPOSE_ONLY"])]
    assert len(poses) == CUBE_POSES + 1 and all(len(pose) == 32 for pose in poses)
    assert len({tuple(pose) for pose in poses}) == len(poses), "two turns alike"
    turns = "static const u32 draw_cube_poses[%d][32] = {\n" % CUBE_POSES + "".join(
        "    {" + "\n     ".join(" ".join("0x%08x," % w for w in pose[at:at + 8]) for at in range(0, 32, 8)) + "},\n"
        for pose in poses[1:]) + "};\n"
    shared = data + "\n/* What the example's M_LoadMV(xe, 0) and M_LoadMW(xe, 4) load when the cube\n" \
        " * is not turned: computed by the example's own code, on a PC. */\n" + c_words("draw_pose_0", poses[0]) \
        + "\n/* The same for the example's turns %d, %d... %d of its loop (the cube turned by\n" \
          " * f / 100 degrees on its turn f): one whole turn of the cube. */\n" \
          % (CUBE_STEP, 2 * CUBE_STEP, CUBE_POSES * CUBE_STEP) + turns + SHARED_CALLS
    lines = build("draw_ref", shared, [])
    batches = [[int(word, 16) for word in line.split()[1:]] for line in lines if line.startswith("B")]
    arenas = {line.split()[1]: line.split()[2] for line in lines if line.startswith("A")}
    assert len(batches) == 5 + CUBE_POSES and sorted(arenas) == ["clear", "cube", "triangle", "triangle-again"], \
        (len(batches), arenas.keys())
    cube_batches = batches[4:-1]

    # ---- a scene, as a program of the key could ask for it (step 7)
    lines = build("draw_scene", shared, ["-DSCENE"])
    scene_batches = [[int(word, 16) for word in line.split()[1:]] for line in lines if line.startswith("B")]
    scene_arenas = {line.split()[1]: line.split()[2] for line in lines if line.startswith("A")}
    scene_data = {line.split()[1]: line.split()[2] for line in lines if line.startswith("D")}
    assert len(scene_batches) == 6 and sorted(scene_arenas) == ["scene", "scene-meshes"] and len(scene_data) == 9
    arenas.update(scene_arenas)

    (ROOT / "kernel/xe_draw.c").write_text(
        LAYER_HEAD + xe_h + LAYER_MIDDLE + xe_internal + LAYER_BEFORE_XE_C + xe_c + "/* LIBXENON-END: xe.c */\n\n"
        + shared.replace(turns, GUARD + turns + "#endif\n") + "\n" + LAYER_TAIL, encoding="utf-8", newline="\n")
    (ROOT / "tests/xe_draw_golden.json").write_text(json.dumps({
        "about": "What libxenon's original xe.c sends for the calls of kernel/xe_draw.c; written by "
                 "scripts/xe_draw_from_libxenon.py, not by hand.",
        "bus": BUS, "screen": list(SCREEN), "color": COLOR, "libxenon_sha256": digest,
        "batches": {"clear-1": batches[0], "clear-2": batches[1], "triangle": batches[2], "triangle-again": batches[3],
                    "cube-1": cube_batches[0], "cube-2": cube_batches[1], "cube-3": cube_batches[2]},
        "cube_poses": CUBE_POSES,
        "picture": PICTURE,
        "cube-example": batches[-1],
        "scene": {"about": "Bytes as the PC that ran the script holds them (floats, 16-bit indices, words).",
                  "color": SCENE_COLOR, "data": scene_data, "batches": scene_batches},
        "cube_sha256": [batch_hash(batch) for batch in cube_batches],
        "memory": arenas,
    }, indent=1) + "\n", encoding="utf-8", newline="\n")
    print("dessin    :", sum(last - first + 1 for first, last in ranges), "lignes de xe.c reprises telles quelles,",
          "sha256", digest)
    print("            lots de", ", ".join(str(len(batch)) for batch in batches[:4]), "mots")
    print("            scene : lots de", ", ".join(str(len(batch)) for batch in scene_batches), "mots")
    print("            cube :", CUBE_POSES, "images, lots de", min(len(b) for b in cube_batches), "a",
          max(len(b) for b in cube_batches), "mots,", sum(len(b) for b in cube_batches), "mots en tout")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    work_folder = pathlib.Path(sys.argv[2])
    work_folder.mkdir(parents=True, exist_ok=True)
    drawing(pathlib.Path(sys.argv[1]), work_folder)

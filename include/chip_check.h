#ifndef XO_CHIP_CHECK_H
#define XO_CHIP_CHECK_H
/* V1.49.0 (the user's "A, par la puce" then "Oui, commence", 10 December 2026; docs/PUCE-PROGRAMMES.md): what a
 * program gives the graphics chip, checked before anything of it reaches libxenon's code (kernel/xe_draw.c),
 * which believes all it is given. Pure: bytes in, a verdict out. kernel/chip_check.c, built as it is for the
 * PC's tests (tests/test_v1490.py).
 *
 * A shader is a program the chip runs. Some of its instructions can make the chip WRITE memory ("memory
 * export": an allocation of the memory kind, or an export to the registers eA and eM0 to eM4), and its fetch
 * instructions read memory through the chip's fetch constants. The layout of its words is that of the
 * emulator Xenia's description of the chip's instructions (src/xenia/gpu/ucode.h, BSD licence: read for the
 * format, nothing of it copied). Every instruction is read; anything not known to be harmless is refused:
 * memory export, loops, calls, jumps and returns, a fetch through any constant but the ones the kernel fills
 * for the program (textures 0 to 15, the vertices' constant 95), an export a shader of its kind does not
 * make. The words are read big-endian, as the console keeps them. */
#include "xenonos.h"

#define XO_CHIP_KIND_VERTEX 0u          /* libxenon's SHADER_TYPE_VERTEX */
#define XO_CHIP_KIND_PIXEL 1u           /* libxenon's SHADER_TYPE_PIXEL */
#define XO_CHIP_TEXTURES 16u            /* Texture fetch constants a program's shader may read: 0 to 15. */
#define XO_CHIP_VERTEX_CONSTANT 95u     /* The one vertex fetch constant: libxenon's stream 0. */
#define XO_CHIP_BLOB_MOST 0x8000u       /* A shader as libxenon's format holds it: header, data, code. */
#define XO_CHIP_CODE_MOST 0x2000u       /* Its code: well below libxenon's spare room (Xe_pAlloc). */
#define XO_CHIP_ELEMENTS_MOST 10u       /* A vertex's elements: libxenon's XenosVBFFormat holds ten. */

/* Why a shader or a list was refused (0: taken). */
enum {
    XO_CHIP_OK,
    XO_CHIP_BAD_HEADER,                 /* libxenon's header: its magic, an offset or a size out of the blob. */
    XO_CHIP_BAD_CONSTANTS,              /* Its table of constants: out of the blob or of the chip's registers. */
    XO_CHIP_BAD_PATCHES,                /* Its table of vertex fetches to patch: out of the code or of the format. */
    XO_CHIP_BAD_FORMAT,                 /* The vertex format: an element libxenon does not know, or too many. */
    XO_CHIP_BAD_CODE,                   /* Its code: empty, too long, not whole instructions. */
    XO_CHIP_MEMORY_EXPORT,              /* An instruction that would make the chip write memory. */
    XO_CHIP_FLOW,                       /* A loop, call, jump, return, or no end where the flow is. */
    XO_CHIP_FETCH,                      /* A fetch through a constant the kernel does not fill, or unknown. */
    XO_CHIP_EXPORT,                     /* An export a shader of its kind does not make. */
    XO_CHIP_RANGE,                      /* An exec's instructions outside the code. */
    XO_CHIP_LIST,                       /* A list's order: unknown, too short or too long. */
    XO_CHIP_VALUE,                      /* A list's number out of what the order allows. */
    XO_CHIP_ADDRESS,                    /* A list's memory: not the program's own, in one piece, aligned. */
    XO_CHIP_STATE                       /* An order that needs what was not given before it (shaders, vertices). */
};

/* What libxenon's code will read of a shader that passed xo_chip_shader_layout: all inside the blob. */
struct xo_chip_layout {
    u32 code_at, code_bytes;            /* Its code, from the blob's start. */
    u32 program_control, context_misc;  /* What libxenon sends the chip for it, as given. */
    u32 stride;                         /* A vertex shader's vertex, in bytes, from its format (0 for a pixel one). */
};

/* libxenon's shader file (struct XenosShaderHeader, XenosShaderData, its constants as
 * Xe_pUploadShaderConstants reads them, the vertex fetches Xe_ShaderApplyVFetchPatches patches), checked word
 * by word. `format`: for a vertex shader, `elements` triples (usage, index, type) as libxenon's
 * XenosVBFElement; none for a pixel shader. */
u32 xo_chip_shader_layout(const u8 *blob, u32 bytes, u32 kind, const u32 *format, u32 elements,
                          struct xo_chip_layout *out);
/* The code as the chip will run it (after libxenon patched its vertex fetches). `at` (may be 0): the
 * instruction or control word found wrong. */
u32 xo_chip_microcode(const u8 *code, u32 bytes, u32 kind, u32 *at);

/* ---- a list of orders (chip_run): words in the kernel's own copy ----
 * Each order is a word (its number << 24 | how many words follow), then those words. The check reads the
 * whole list before anything is drawn; the program's addresses are replaced, in the copy, by the chip's
 * own (rules->memory gives them, 0 when refused). */
struct xo_chip_rules {
    void *context;
    u32 (*memory)(void *context, u32 address, u32 bytes, u32 align);
    /* 1 when `number` is a shader of `kind` that passed both checks; its vertex's bytes in *stride. */
    u32 (*shader)(void *context, u32 number, u32 kind, u32 *stride);
};
u32 xo_chip_list(u32 *list, u32 words, const struct xo_chip_rules *rules, u32 *at);
/* The vertices a draw of `count` primitives reads (libxenon's Xe_pCalcVtxCount), 0 for a type it refuses. */
u32 xo_chip_vertices(u32 type, u32 count);

#endif

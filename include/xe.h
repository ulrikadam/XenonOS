#ifndef XENONOS_XE_H
#define XENONOS_XE_H
#include "xenonos.h"
#include "gpu.h"

/* The graphics chip's command processor: the first step towards 3D
 * (docs/3D.md). Every register write, every value and every packet comes
 * from libxenon's drivers/xenos/xe.c (Xe_Init and what it calls), which is
 * under a BSD licence; nothing here is from memory. The user decided this
 * work on 2026-12-01. It is started from a page, never at power-on.
 *
 * The chip is given three pieces of memory, in one block:
 *   - what it writes back to (131072 bytes),
 *   - the primary ring of commands (32768 bytes),
 *   - the secondary buffer, where commands are written (4 MiB).
 */
#define XO_XE_MEMORY_BYTES 0x00430000u
#define XO_XE_MEMORY_ALIGN 0x00020000u  /* The block starts on a multiple of this, as in libxenon. */
#define XO_XE_UCODE0_WORDS 0x120u
#define XO_XE_UCODE1_WORDS 0x900u
extern const u32 xo_xe_ucode0[XO_XE_UCODE0_WORDS];
extern const u32 xo_xe_ucode1[XO_XE_UCODE1_WORDS];

/* Where a start or a round trip stopped; 0 is "went through". */
enum {
    XO_XE_OK,
    XO_XE_MEMORY,           /* No block, or not where it must be: nothing was written to the chip. */
    XO_XE_BUSY,             /* The chip was busy before anything was asked: nothing was written. */
    XO_XE_UCODE,            /* The microcode read back differs; `detail` is the word's number. */
    XO_XE_BUSY_LOADED,      /* Busy for good after the microcode. */
    XO_XE_RESET_BUSY,       /* Busy for good after the processor's reset. */
    XO_XE_RESET_FLAG,       /* libxenon's "something wrong (1)"; `detail` is register 0x07d8. */
    XO_XE_RESET_BUSY_AGAIN,
    XO_XE_RESET_WRITE,      /* The write pointer is not zero after the reset; `detail` is its value. */
    XO_XE_RESET_READ,       /* The read pointer is not zero after the reset. */
    XO_XE_SETUP_BUSY,
    XO_XE_MASTER_FIRST,     /* Register 0x3c4c stays busy, first time. */
    XO_XE_MASTER_SECOND,
    XO_XE_GUARD,            /* The secondary buffer is full: libxenon's "increase guardband". */
    XO_XE_SILENT            /* Commands were handed over and nothing came back. */
};

struct xo_xe_report {
    u32 stage, detail;
    u32 check;              /* Register 0x0e6c before the start: libxenon expects 0xF00 in it. */
    u32 scratch;            /* What the chip last wrote back for a round trip. */
    u32 read, written;      /* The ring's read pointer as the chip wrote it back, and the write pointer given. */
    u32 trips;              /* Round trips that came back since the start. */
};

/* Starts the command processor as Xe_Init does (microcode, ring, write-back)
 * and makes one round trip: a number is sent through the commands and must
 * come back in memory, written by the chip. `bus` is the address the chip
 * uses for `memory`. Already started: only the round trip. */
u32 xo_xe_start(u8 *memory, u32 bus, struct xo_xe_report *report);
/* One more round trip (libxenon's Xe_Sync, with nothing drawn). */
u32 xo_xe_trip(struct xo_xe_report *report);
/* Step 2: the settings libxenon sends before any drawing, and the chip's
 * cache dropped; nothing is drawn. Needs a started processor. */
u32 xo_xe_settings(struct xo_xe_report *report);
u32 xo_xe_settled(void);
u32 xo_xe_on(void);

/* Step 3: the chip's own image memory, as libxenon's edram_init prepares
 * and checks it (kernel/xe_edram.c). Needs steps 1 and 2. `memory` is
 * 16 KiB at a bus address that is a multiple of 1 MiB, as libxenon asks;
 * always the same block. `chip` is the graphics chip's device number
 * (0x5841 on the consoles tried). */
#define XO_EDRAM_MEMORY_BYTES 0x4000u
#define XO_EDRAM_MEMORY_ALIGN 0x100000u
enum {
    XO_EDRAM_OK,
    XO_EDRAM_NOT_READY,     /* Steps 1 and 2 not done, or no usable block: nothing was written. */
    XO_EDRAM_ASSERT,        /* A check of libxenon's failed; `line` is its line in edram.c. */
    XO_EDRAM_ABORT,         /* libxenon gives up there ("edram_p2 failed"). */
    XO_EDRAM_FATAL,         /* Four tries, none good ("EDRAM init failed, again and again"). */
    XO_EDRAM_SILENT,        /* Commands were handed over and nothing came back. */
    XO_EDRAM_ENDLESS        /* A wait that does not end; `line` is the register waited on. */
};
struct xo_edram_report {
    u32 code, line;
    u32 id;                 /* What the memory says it is (libxenon's edram_id). */
    u32 reads;              /* Register reads it took. */
};
u32 xo_xe_edram(u8 *memory, u32 bus, u32 chip, struct xo_edram_report *report);
u32 xo_xe_edram_ready(void);
void xo_xe_edram_budget(u32 reads);     /* For the tests: how many register reads before a wait is called endless. */
void xo_xe_forget(void);    /* For the tests: as before any start. Touches nothing. */

/* Steps 4 to 6: the chip clears the screen, then draws a triangle, with
 * libxenon's own drawing code (kernel/xe_draw.c) and the shaders, the cube
 * and the calls of its cube example. Needs steps 1 to 3. `memory` is the
 * room that code works in, at a bus address that is a multiple of 64 KiB;
 * always the same block. `shown` is the image the chip shows, as it says
 * itself (xo_gpu_screen), and `pixels` that image as the processor sees it:
 * the chip writes its drawing there. */
#define XO_DRAW_MEMORY_BYTES 0x400000u /* V1.49.0: 4 MiB (256 KiB before): the programs' shaders (docs/PUCE-PROGRAMMES.md). */
#define XO_DRAW_MEMORY_ALIGN 0x10000u
enum {
    XO_DRAW_OK,
    XO_DRAW_NOT_READY,      /* The steps before are not done, or nothing usable was given: nothing was sent. */
    XO_DRAW_ASSERT,         /* A check of libxenon's failed; `line` is its line in xe.c. */
    XO_DRAW_ABORT,
    XO_DRAW_FATAL,          /* libxenon gives up there; `line` is its line in xe.c. */
    XO_DRAW_SILENT,         /* Commands were handed over and nothing came back. */
    XO_DRAW_MEMORY          /* The room is used up: nothing was sent. */
};
struct xo_draw_report {
    u32 code, line;
    u32 frames;             /* Images the chip finished since step 4 began. */
    u32 before;             /* A point near the top left corner, before. */
    u32 corner, centre;     /* That point afterwards, and the one in the middle of step 5's triangle. */
    u32 points, same;       /* Points read all over the image, and how many hold the corner's value. */
};
u32 xo_xe_clear(u8 *memory, u32 bus, const struct xo_gpu_screen *shown, volatile u32 *pixels, u32 color,
                struct xo_draw_report *report);
u32 xo_xe_triangle(u32 color, struct xo_draw_report *report);
u32 xo_xe_cleared(void);
u32 xo_xe_drawn(void);
/* Step 6: the whole cube of the example, turning. One call is one image:
 * one turn of the example's loop, with a pose its own code computed. The
 * caller makes the calls one after the other from 0 to
 * xo_xe_cube_poses() - 1 (one whole turn of the cube) and waits between
 * them as it sees fit; the step is done once the last one came back.
 * `picture` is the image the cube carries, at the address the chip uses
 * (a multiple of 4096), laid out as the image shown, and `picture_pixels`
 * that image as the processor sees it; 0 is the example's way, the image
 * shown itself. Needs step 5. In the report, `before` is the corner before
 * the first turn. */
u32 xo_xe_cube_poses(void);
u32 xo_xe_cube(u32 turn, u32 color, u32 picture, volatile u32 *picture_pixels, struct xo_draw_report *report);
u32 xo_xe_turned(void);
/* Step 7: the same drawing for a program of the key, with its own
 * triangles and poses (docs/3D.md). xo_xe_scene_start is step 4 done anew,
 * in a room used again from its start, plus the two shader programs.
 * A mesh is corners in the format of libxenon's cube example (twelve
 * numbers: place, normal, tangent, one unused, and where in the picture)
 * and 16-bit indices, three for each triangle; its number, from 1, comes
 * back, or 0. For each image: xo_xe_scene_draw for each object (`pose`:
 * thirty-two numbers, the two matrices the example loads; `light`: four;
 * `picture` as in step 6), then xo_xe_scene_show, which shows it and gives
 * the chip's image memory `color` for the next one. Numbers are given as
 * bit patterns: only kernel/xe_draw.c computes with them. */
#define XO_SCENE_MESHES 8u
#define XO_SCENE_VERTICES 340u          /* In one mesh. */
#define XO_SCENE_INDICES 2040u
#define XO_SCENE_DRAWS 32u              /* Objects in one image. */
u32 xo_xe_scene_start(u8 *memory, u32 bus, const struct xo_gpu_screen *shown, volatile u32 *pixels, u32 color,
                      struct xo_draw_report *report);
u32 xo_xe_scene_mesh(const void *vertices, u32 vertex_count, const unsigned short *indices, u32 index_count);
/* M127 (V1.2.0), for the interface's trial: what is drawn next in the image
 * is laid over what is there with its picture's transparency (1) or covers
 * it (0); and the image finished without being shown, copied by the chip
 * into the image at `target` (a multiple of 4096, laid out as the image
 * shown). libxenon's Xe_SetSrcBlend, Xe_SetDestBlend, Xe_SetBlendOp and
 * Xe_ResolveInto. */
u32 xo_xe_scene_blend(u32 on);
u32 xo_xe_scene_show_into(u32 color, u32 target, struct xo_draw_report *report);
/* V1.8.0 (the interface drawn by the chip): what the next object carries
 * when it carries `address`: a picture `width` x `height` points, `pitch`
 * points a row (a multiple of 32), laid out as the image shown, smoothed
 * when drawn larger (`smooth`); 0 for the address: the image's own size
 * again. 1 when taken. */
u32 xo_xe_scene_picture(u32 address, u32 width, u32 height, u32 pitch, u32 smooth);
/* What is drawn next is laid over what is there, its colours already
 * weighed by its transparency (libxenon's settings: one, one less the
 * source's transparency, added). */
u32 xo_xe_scene_blend_over(void);
/* V1.65.0: the next objects' picture times the four numbers given as their light (0: lit as before). */
u32 xo_xe_scene_tint(u32 on);
u32 xo_xe_scene_draw(u32 mesh, const u32 *pose, const u32 *light, u32 picture);
u32 xo_xe_scene_show(u32 color, struct xo_draw_report *report);
void xo_xe_scene_end(void);
u32 xo_xe_scene_on(void);
/* V1.49.0 (docs/PUCE-PROGRAMMES.md): the chip for a program, services chip_* of version 18. Started as the
 * scene is (libxenon's room from its start); a shader in libxenon's file format, read once from `given` and
 * checked (kernel/chip_check.c) before and after libxenon instantiates it: its number from 1, or 0 and why
 * (XO_CHIP_*); the kind and vertex size of a shader, for the list's check; a list that passed xo_chip_list,
 * its addresses the chip's own, each order one of libxenon's calls, the chip done when it returns. */
u32 xo_xe_chip_start(u8 *memory, u32 bus, const struct xo_gpu_screen *shown, volatile u32 *pixels, u32 color,
                     struct xo_draw_report *report);
u32 xo_xe_chip_shader(const u8 *given, u32 bytes, u32 kind, const u32 *format, u32 elements, u32 *why);
u32 xo_xe_chip_kind(u32 number, u32 kind, u32 *stride);
u32 xo_xe_chip_run(const u32 *list, u32 words, struct xo_draw_report *report);
u32 xo_xe_chip_on(void);
void xo_xe_draw_forget(void);       /* For the tests. */

#endif

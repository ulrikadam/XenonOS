#ifndef XENONOS_XO_APP_H
#define XENONOS_XO_APP_H
#include "pad.h"

/* Interface between XenonOS and a program loaded from the USB key.
 * A program is an ELF32 big-endian PowerPC executable linked with
 * apps/app_user.ld, which runs without rights: see XO_APP_PROTECTED below.
 * One that says "#define XO_APP_ALL_RIGHTS 1" before including this header
 * is linked with apps/app.ld instead, lives at XO_APP_BASE and runs with
 * the kernel's privileges and no memory protection; the kernel asks the
 * user before it starts one.
 */
#define XO_APP_BASE 0x00400000u         /* Programs are linked here. */
#define XO_APP_END 0x00800000u          /* End of the 4 MiB program area. */
#define XO_APP_STACK_BYTES 0x00010000u  /* Top of the area: program stack. */
#define XO_APP_MAGIC 0x584f4150u        /* "XOAP" */
#define XO_API_VERSION 12u              /* 2 graphics, 3 sound, 4 pictures, 5 saves, 6 memory, 7 3D,
                                         * 8 all of them for programs without rights, 9 tasks,
                                         * 10 the other players' pads and the mouse, 11 the
                                         * document opened and sound made by the program, 12 the
                                         * guide button's orders and the folder's other sounds. */

/* A program without rights (docs/PROTECTION.md): what scripts/build.py
 * makes of every program that does not ask for all rights. It is linked
 * with apps/app_user.ld, XO_APP_USER_SHIFT higher, starts with the other
 * magic number, and runs in the processor's problem state: it sees its own
 * 4 MiB and the memory it was lent, nothing else, and every service is a
 * request to the kernel, which checks each address it is given. Its source
 * is written as any program's: the table of services it receives is made
 * of small functions of its own that send the requests. It has all the
 * services of version 8. What differs: a text may be 4095 characters long
 * at most, a file whose name ends with .SAV is reached through the save
 * services only, 64 pieces of memory may be held at once, no vector
 * instruction is allowed, and a result of 0xfffffff0 or more becomes
 * 0xffffffef. */
#if defined(XO_APP_BUILD) && !defined(XO_APP_ALL_RIGHTS) && !defined(XO_APP_PROTECTED)
#define XO_APP_PROTECTED 1
#endif
#define XO_APP_USER_SHIFT 0x30000000u
#define XO_APP_USER_MAGIC 0x584f4155u   /* "XOAU" */
/* The requests: a number in r0, up to six values in r3 to r8, the "system
 * call" instruction, the answer in r3. XO_REQUEST_EXIT ends the program
 * with its result; XO_REQUEST_INFO fills five words: the kernel's version,
 * the text screen's columns and rows, the image's width and height. */
enum {
    XO_REQUEST_EXIT, XO_REQUEST_CLEAR, XO_REQUEST_LOCATE, XO_REQUEST_COLOR, XO_REQUEST_PUTS, XO_REQUEST_DEC,
    XO_REQUEST_HEX, XO_REQUEST_PAD, XO_REQUEST_SLEEP, XO_REQUEST_UPTIME, XO_REQUEST_FILE_READ,
    XO_REQUEST_GFX_START, XO_REQUEST_GFX_FILL, XO_REQUEST_GFX_BLIT, XO_REQUEST_GFX_TEXT,
    XO_REQUEST_GFX_PRESENT, XO_REQUEST_GFX_END, XO_REQUEST_NOTE, XO_REQUEST_SOUND_STOP,
    XO_REQUEST_IMAGE_LOAD, XO_REQUEST_SAVE_READ, XO_REQUEST_SAVE_WRITE, XO_REQUEST_MEMORY_TAKE,
    XO_REQUEST_MEMORY_GIVE, XO_REQUEST_G3D_START, XO_REQUEST_G3D_MESH, XO_REQUEST_G3D_DRAW,
    XO_REQUEST_G3D_SHOW, XO_REQUEST_G3D_END, XO_REQUEST_INFO = 64,
    /* Version 9: how many tasks; start one (where it begins, the function,
     * its argument); whether it ended; wait for its result; and, from a
     * task, the two words of what it has to do. */
    XO_REQUEST_TASKS, XO_REQUEST_TASK_START, XO_REQUEST_TASK_DONE, XO_REQUEST_TASK_WAIT, XO_REQUEST_TASK_WORK,
    /* Version 10: another player's pad (the player, where to copy it); the
     * mouse (where to copy it). */
    XO_REQUEST_PLAYER_PAD, XO_REQUEST_MOUSE,
    /* Version 11: the document's name (where to copy it, how many bytes at
     * most), a piece of it (where in it, where to copy it, how many bytes);
     * sound made by the program (the samples, how many frames, frames a
     * second, channels), how much of it is still to be heard. */
    XO_REQUEST_DOC_NAME, XO_REQUEST_DOC_READ, XO_REQUEST_SOUND_PCM, XO_REQUEST_SOUND_WAITING,
    /* Version 12: the orders of the guide button; the folder's next or
     * previous sound (the step, where to copy its name, how many bytes at
     * most, where to write its place and how many there are). */
    XO_REQUEST_ORDERS, XO_REQUEST_DOC_NEXT
};
/* Version 12: what `orders` returns: this bit while the program waits
 * behind the menu, and the last order the guide button gave it. */
#define XO_ORDER_BEHIND 0x80000000u
enum { XO_ORDER_NONE, XO_ORDER_PAUSE, XO_ORDER_NEXT, XO_ORDER_PREVIOUS, XO_ORDER_NEW };
/* Version 11: frames given to sound_pcm at once, at most; frames a second. */
#define XO_PCM_MOST 4096u
#define XO_PCM_RATE_LEAST 4000u
#define XO_PCM_RATE_MOST 192000u
/* A program without rights may ask for up to this many tasks: it says so
 * before including this header (#define XO_APP_TASKS 3). */
#define XO_TASKS_MOST 3u
#ifndef XO_APP_TASKS
#define XO_APP_TASKS 0
#endif

/* Colours accepted by xo_api.color. */
enum { XO_COLOR_WHITE, XO_COLOR_TITLE, XO_COLOR_GREEN, XO_COLOR_RED, XO_COLOR_AMBER, XO_COLOR_GREY };

/* Version 10: the mouse as a program sees it. Its buttons (1 left, 2
 * right, 4 middle), where its pointer is on the image (it starts in the
 * middle), and the wheel's notches since the last call (up: more). */
struct xo_app_mouse {
    u32 buttons, x, y;
    int wheel;
};

/* Services offered by the kernel. Functions may only be called from the
 * program's own code, never after it returned. */
struct xo_api {
    u32 version;                        /* XO_API_VERSION of the running kernel. */
    u32 columns, rows;                  /* Size of the text screen. */
    void (*clear)(void);                /* Empty screen, cursor at the top left. */
    void (*locate)(u32 row, u32 column);
    void (*color)(u32 index);
    void (*puts)(const char *text);     /* '\n' starts a new line. */
    void (*put_dec)(u32 value);
    void (*put_hex)(u32 value);         /* Eight digits. */
    /* Refreshes the screen, lets USB work, and copies the pad state.
     * Returns 1 when a pad is connected. Call it regularly: nothing else
     * updates the display or the pad while the program runs. */
    u32 (*pad)(struct xo_pad_state *state);
    void (*sleep_ms)(u32 milliseconds); /* Also refreshes screen and USB. */
    u32 (*uptime_ms)(void);             /* Milliseconds since the kernel started. */
    /* Reads from a file in the folder the program was started from.
     * Returns the number of bytes read (0 if absent or on error). */
    u32 (*file_read)(const char *name, u32 offset, void *out, u32 bytes);

    /* ---- Version 2: pixel graphics. Colours are 0x00RRGGBB. ---- */
    u32 width, height;                  /* Size of the image in pixels. */
    /* Leaves the text screen and fills the image with one colour. The text
     * functions above keep working but stay invisible until gfx_end. */
    void (*gfx_start)(u32 rgb);
    /* Rectangles aligned on multiples of 32 pixels are the fastest. */
    void (*gfx_fill)(u32 x, u32 y, u32 w, u32 h, u32 rgb);
    void (*gfx_blit)(u32 x, u32 y, u32 w, u32 h, const u32 *rgb);
    /* Characters are 6 x 9 pixels times scale (1 to 8), drawn opaque. */
    void (*gfx_text)(u32 x, u32 y, u32 scale, u32 rgb, u32 background, const char *text);
    /* Shows what was drawn since the last call. Nothing appears before it. */
    void (*gfx_present)(void);
    void (*gfx_end)(void);              /* Back to the text screen. */

    /* ---- Version 3: sound. ---- */
    /* Adds a square-wave note to a queue of 16, played one after another:
     * 20 to 12000 Hz (0 = silence), up to 5000 ms, volume 0 to 100. Notes
     * are produced while the program calls pad, sleep_ms or uptime_ms. */
    void (*sound_note)(u32 frequency_hz, u32 duration_ms, u32 volume);
    void (*sound_stop)(void);           /* Drops the notes not yet played. */

    /* ---- Version 4: pictures. ---- */
    /* Reads a BMP file (8, 24 or 32 bits, uncompressed) from the folder the
     * program was started from into `pixels`, as 0x00RRGGBB, top row first,
     * ready for gfx_blit. Returns 1 on success and stores the size; returns
     * 0, writing nothing, when the file is absent, unreadable, unsupported
     * or larger than `capacity` pixels. */
    u32 (*image_load)(const char *name, u32 *pixels, u32 capacity, u32 *width, u32 *height);

    /* ---- Version 5: saved data. ---- */
    /* Each program has at most one save: the file with the program's name
     * and the extension .SAV, in the same folder, created beforehand on a PC
     * as exactly 512 zero bytes. The kernel never creates it. Up to 496
     * bytes can be kept. save_read returns the number of bytes copied (0
     * when there is no file or nothing saved yet); save_write returns 1 when
     * the data was written and read back correctly, 0 otherwise. */
    u32 (*save_read)(void *out, u32 capacity);
    u32 (*save_write)(const void *data, u32 bytes);

    /* ---- Version 6: memory on request. ---- */
    /* More memory than the 4 MiB the program is loaded in: whole blocks of
     * 64 KiB, filled with zeros, out of 192 MiB shared by everything.
     * memory_take returns 0 when nothing that large is left. memory_give
     * takes back what memory_take returned; anything else is ignored. What
     * a program still holds when it ends is taken back by the kernel. */
    void *(*memory_take)(u32 bytes);
    void (*memory_give)(void *base);

    /* ---- Version 7: 3D, drawn by the graphics chip (docs/3D.md). ---- */
    /* The numbers below are 32-bit floating point numbers. A program that
     * computes with them says "#define XO_APP_FLOAT 1" before including
     * this header: it is then built with the processor's floating point
     * (apps/cube3d is an example, with the matrices in g3d_math.h).
     *
     * g3d_start takes the image as gfx_start does, starts the graphics chip
     * if it was not yet, and gives it the screen; `rgb` is the background
     * of every image. Returns 1 when 3D is ready, 0 when it is not to be
     * had: the program then goes on with gfx_ alone. While 3D is on, what
     * the program draws with the gfx_ functions is no longer shown: it is
     * the picture its triangles carry, and gfx_present does nothing. */
    u32 (*g3d_start)(u32 rgb);
    /* Triangles. `vertices`: twelve numbers for each corner (x, y, z; the
     * normal's x, y, z; four unused; u, v: the place in the picture, 0 to 1
     * across and down, repeated beyond). `indices`: three corner numbers
     * for each triangle. At most 8 meshes, of 340 corners and 2040 indices
     * each. Returns the mesh's number, from 1, or 0 when it is refused. */
    u32 (*g3d_mesh)(const float *vertices, u32 vertex_count, const unsigned short *indices, u32 index_count);
    /* Adds one object to the image being made: a mesh, placed by `pose` (32
     * numbers: the 4 x 4 matrix that takes a corner to the screen, then the
     * 4 x 4 matrix that turns its normal) and lit along `light` (4 numbers:
     * a direction, then 0). A side facing the light shows the picture as it
     * is, a side turned away is dark. At most 32 objects in an image.
     * Returns 1 when it was taken. */
    u32 (*g3d_draw)(u32 mesh, const float *pose, const float *light);
    /* Shows the image made of the objects drawn since the last call, as the
     * screen ends an image (sixty a second). Returns 0 when the chip no
     * longer answers: 3D is then over, as after g3d_end. */
    u32 (*g3d_show)(void);
    void (*g3d_end)(void);              /* Back to what the gfx_ functions draw. */

    /* ---- Version 9: work shared between processor threads. ---- */
    /* For a program without rights that asked for tasks (XO_APP_TASKS):
     * how many it was given, 0 to XO_TASKS_MOST. It may be fewer than it
     * asked for, or none: it then does the work itself. The threads are
     * its own until it ends, and no longer help the kernel with the image:
     * ask for no more than are used. */
    u32 tasks;
    /* Runs work(argument) on another thread, beside the program. It shares
     * the program's memory and has a stack of its own, 64 KiB. It may call
     * no service at all. Returns the task's number, from 1, or 0 when none
     * is free: every task must be waited for before its thread is free
     * again.
     *
     * While a task runs, the program itself may only use pad, sleep_ms,
     * uptime_ms and the three functions here: every other service does
     * nothing and answers 0 (memory_take and memory_give too). What a task
     * wrote is there for the program once task_done or task_wait says so;
     * until then, neither may use what the other writes.
     *
     * A fault in a task stops the whole program, and tasks still running
     * when the program ends are stopped. */
    u32 (*task_start)(u32 (*work)(void *argument), void *argument);
    u32 (*task_done)(u32 task);         /* 1 once it has ended. */
    /* Waits for its end and returns what it returned (as for a program, a
     * result of 0xfffffff0 or more becomes 0xffffffef), or 0 when there is
     * no such task. */
    u32 (*task_wait)(u32 task);
    /* Version 10 (V1.14.0): the pad of player 2, 3 or 4 (1: the first pad
     * alone; `pad` above gives them all together), as `pad` copies it; and
     * the mouse. Each refreshes the screen and USB as `pad` does, and returns
     * 1 when that pad, or a mouse, is there. Programs without rights and
     * their tasks have both (only written, never read). */
    u32 (*player_pad)(u32 player, struct xo_pad_state *state);
    u32 (*mouse)(struct xo_app_mouse *state);

    /* ---- Version 11 (V1.15.0): the document, and sound made by the program. ---- */
    /* The document: the file the user opened in the file browser that the
     * kernel gave to this program (a sound, for LECTEUR.XOA), on whatever
     * volume it is (the key, a disc, the hard disk); read only. doc_name
     * copies its name, cut to `capacity` bytes with the final zero, and
     * returns its size in bytes: 0 when the program was given none (the
     * name is then ""). doc_read reads from it as file_read does: the bytes
     * read, 0 when there is none, past its end, or once its volume changed. */
    u32 (*doc_name)(char *name, u32 capacity);
    u32 (*doc_read)(u32 offset, void *out, u32 bytes);
    /* Sound made by the program: `frames` frames of 16-bit samples in the
     * processor's own order, one or two channels (left then right),
     * XO_PCM_RATE_LEAST to XO_PCM_RATE_MOST frames a second, at most
     * XO_PCM_MOST frames at once. The kernel turns them into what the
     * console plays (48 000 frames a second) and queues them: about a third
     * of a second can wait. Returns the frames taken, from 0 (the queue is
     * full: call pad or sleep_ms, then give the rest again) to `frames`.
     * With frames = 0 (the end of a sound, or a pause): what is left of the
     * last piece is queued too, completed with silence; it returns 1 once
     * that is done, 0 while the queue is full. Not to be mixed with
     * sound_note. sound_waiting: the milliseconds of it still to be heard. */
    u32 (*sound_pcm)(const short *samples, u32 frames, u32 rate, u32 channels);
    u32 (*sound_waiting)(void);

    /* ---- Version 12 (V1.17.0): for a program holding a document (LECTEUR.XOA). ---- */
    /* What the kernel tells it: XO_ORDER_BEHIND while it waits behind the
     * menu (it is then served for its sound, its document and these, and
     * its pad says nothing and its drawing is not shown: it had better not
     * draw), with the last order the guide button gave it (XO_ORDER_PAUSE,
     * _NEXT, _PREVIOUS; _NEW: another sound was opened, its document is now
     * that one), each given once. */
    u32 (*orders)(void);
    /* The document becomes the next (step 1) or previous (-1) sound of its
     * folder, in the browser's order (0: it stays); its name is copied as
     * doc_name does, where[0] gets its place (from 1) and where[1] how many
     * sounds the folder holds. Returns its size, 0 when there is no such
     * sound (the document is then unchanged). */
    u32 (*doc_next)(int step, char *name, u32 capacity, u32 *where);
};

typedef u32 (*xo_app_main)(const struct xo_api *api);

struct xo_app_header {
    u32 magic;                          /* XO_APP_MAGIC */
    u32 api_version;                    /* Version the program needs (1 to current). */
    xo_app_main entry;                  /* Its return value is shown by the kernel. */
    u32 tasks;                          /* How many tasks it asks for; 0 before version 9. */
};

/* Put XO_APP(function); once in the program. A program that only uses the
 * services of an older version may say so before including this header
 * (#define XO_APP_NEEDS 1) and then also runs on older kernels. */
#ifndef XO_APP_NEEDS
#define XO_APP_NEEDS XO_API_VERSION
#endif
#if defined(__powerpc__) && defined(XO_APP_PROTECTED)
/* The program's side of a request. */
u32 xo_request(u32 number, u32 a, u32 b, u32 c, u32 d, u32 e, u32 f);
__asm__(".section .text.xo_request,\"ax\",@progbits\n.globl xo_request\n.type xo_request,@function\nxo_request:\n"
        "    mr 0, 3\n    mr 3, 4\n    mr 4, 5\n    mr 5, 6\n    mr 6, 7\n    mr 7, 8\n    mr 8, 9\n    sc\n    blr\n"
        ".size xo_request, .-xo_request\n.text\n");
#define XO_USER_UNUSED __attribute__((unused)) static
XO_USER_UNUSED void xo_user_clear(void) { xo_request(XO_REQUEST_CLEAR, 0, 0, 0, 0, 0, 0); }
XO_USER_UNUSED void xo_user_locate(u32 row, u32 column) { xo_request(XO_REQUEST_LOCATE, row, column, 0, 0, 0, 0); }
XO_USER_UNUSED void xo_user_color(u32 index) { xo_request(XO_REQUEST_COLOR, index, 0, 0, 0, 0, 0); }
XO_USER_UNUSED void xo_user_puts(const char *text) { xo_request(XO_REQUEST_PUTS, (u32)text, 0, 0, 0, 0, 0); }
XO_USER_UNUSED void xo_user_dec(u32 value) { xo_request(XO_REQUEST_DEC, value, 0, 0, 0, 0, 0); }
XO_USER_UNUSED void xo_user_hex(u32 value) { xo_request(XO_REQUEST_HEX, value, 0, 0, 0, 0, 0); }
XO_USER_UNUSED u32 xo_user_pad(struct xo_pad_state *state) { return xo_request(XO_REQUEST_PAD, (u32)state, 0, 0, 0, 0, 0); }
XO_USER_UNUSED void xo_user_sleep(u32 ms) { xo_request(XO_REQUEST_SLEEP, ms, 0, 0, 0, 0, 0); }
XO_USER_UNUSED u32 xo_user_uptime(void) { return xo_request(XO_REQUEST_UPTIME, 0, 0, 0, 0, 0, 0); }
XO_USER_UNUSED u32 xo_user_file(const char *name, u32 offset, void *out, u32 bytes) {
    return xo_request(XO_REQUEST_FILE_READ, (u32)name, offset, (u32)out, bytes, 0, 0);
}
XO_USER_UNUSED void xo_user_gfx_start(u32 rgb) { xo_request(XO_REQUEST_GFX_START, rgb, 0, 0, 0, 0, 0); }
XO_USER_UNUSED void xo_user_fill(u32 x, u32 y, u32 w, u32 h, u32 rgb) {
    xo_request(XO_REQUEST_GFX_FILL, x, y, w, h, rgb, 0);
}
XO_USER_UNUSED void xo_user_blit(u32 x, u32 y, u32 w, u32 h, const u32 *rgb) {
    xo_request(XO_REQUEST_GFX_BLIT, x, y, w, h, (u32)rgb, 0);
}
XO_USER_UNUSED void xo_user_gfx_text(u32 x, u32 y, u32 scale, u32 rgb, u32 background, const char *text) {
    xo_request(XO_REQUEST_GFX_TEXT, x, y, scale, rgb, background, (u32)text);
}
XO_USER_UNUSED void xo_user_present(void) { xo_request(XO_REQUEST_GFX_PRESENT, 0, 0, 0, 0, 0, 0); }
XO_USER_UNUSED void xo_user_gfx_end(void) { xo_request(XO_REQUEST_GFX_END, 0, 0, 0, 0, 0, 0); }
XO_USER_UNUSED void xo_user_note(u32 hz, u32 ms, u32 volume) { xo_request(XO_REQUEST_NOTE, hz, ms, volume, 0, 0, 0); }
XO_USER_UNUSED void xo_user_quiet(void) { xo_request(XO_REQUEST_SOUND_STOP, 0, 0, 0, 0, 0, 0); }
XO_USER_UNUSED u32 xo_user_image(const char *name, u32 *pixels, u32 capacity, u32 *width, u32 *height) {
    return xo_request(XO_REQUEST_IMAGE_LOAD, (u32)name, (u32)pixels, capacity, (u32)width, (u32)height, 0);
}
XO_USER_UNUSED u32 xo_user_save_read(void *out, u32 capacity) {
    return xo_request(XO_REQUEST_SAVE_READ, (u32)out, capacity, 0, 0, 0, 0);
}
XO_USER_UNUSED u32 xo_user_save_write(const void *data, u32 bytes) {
    return xo_request(XO_REQUEST_SAVE_WRITE, (u32)data, bytes, 0, 0, 0, 0);
}
XO_USER_UNUSED void *xo_user_take(u32 bytes) { return (void *)xo_request(XO_REQUEST_MEMORY_TAKE, bytes, 0, 0, 0, 0, 0); }
XO_USER_UNUSED void xo_user_give(void *base) { xo_request(XO_REQUEST_MEMORY_GIVE, (u32)base, 0, 0, 0, 0, 0); }
XO_USER_UNUSED u32 xo_user_g3d_start(u32 rgb) { return xo_request(XO_REQUEST_G3D_START, rgb, 0, 0, 0, 0, 0); }
XO_USER_UNUSED u32 xo_user_mesh(const float *vertices, u32 count, const unsigned short *indices, u32 index_count) {
    return xo_request(XO_REQUEST_G3D_MESH, (u32)vertices, count, (u32)indices, index_count, 0, 0);
}
XO_USER_UNUSED u32 xo_user_draw(u32 mesh, const float *pose, const float *light) {
    return xo_request(XO_REQUEST_G3D_DRAW, mesh, (u32)pose, (u32)light, 0, 0, 0);
}
XO_USER_UNUSED u32 xo_user_show(void) { return xo_request(XO_REQUEST_G3D_SHOW, 0, 0, 0, 0, 0, 0); }
XO_USER_UNUSED void xo_user_g3d_end(void) { xo_request(XO_REQUEST_G3D_END, 0, 0, 0, 0, 0, 0); }
/* Where each task begins, on its own thread: it asks what it has to do,
 * does it, and its result goes back with its last request. */
XO_USER_UNUSED void xo_user_task_run(void) {
    u32 todo[2] = {0, 0};
    if (!xo_request(XO_REQUEST_TASK_WORK, (u32)todo, 0, 0, 0, 0, 0)) xo_request(XO_REQUEST_EXIT, 0, 0, 0, 0, 0, 0);
    xo_request(XO_REQUEST_EXIT, ((u32 (*)(void *))todo[0])((void *)todo[1]), 0, 0, 0, 0, 0);
    for (;;) {}
}
XO_USER_UNUSED u32 xo_user_task_start(u32 (*work)(void *argument), void *argument) {
    return xo_request(XO_REQUEST_TASK_START, (u32)xo_user_task_run, (u32)work, (u32)argument, 0, 0, 0);
}
XO_USER_UNUSED u32 xo_user_task_done(u32 task) { return xo_request(XO_REQUEST_TASK_DONE, task, 0, 0, 0, 0, 0); }
XO_USER_UNUSED u32 xo_user_task_wait(u32 task) { return xo_request(XO_REQUEST_TASK_WAIT, task, 0, 0, 0, 0, 0); }
XO_USER_UNUSED u32 xo_user_player_pad(u32 player, struct xo_pad_state *state) {
    return xo_request(XO_REQUEST_PLAYER_PAD, player, (u32)state, 0, 0, 0, 0);
}
XO_USER_UNUSED u32 xo_user_mouse(struct xo_app_mouse *state) { return xo_request(XO_REQUEST_MOUSE, (u32)state, 0, 0, 0, 0, 0); }
XO_USER_UNUSED u32 xo_user_doc_name(char *name, u32 capacity) {
    return xo_request(XO_REQUEST_DOC_NAME, (u32)name, capacity, 0, 0, 0, 0);
}
XO_USER_UNUSED u32 xo_user_doc_read(u32 offset, void *out, u32 bytes) {
    return xo_request(XO_REQUEST_DOC_READ, offset, (u32)out, bytes, 0, 0, 0);
}
XO_USER_UNUSED u32 xo_user_pcm(const short *samples, u32 frames, u32 rate, u32 channels) {
    return xo_request(XO_REQUEST_SOUND_PCM, (u32)samples, frames, rate, channels, 0, 0);
}
XO_USER_UNUSED u32 xo_user_waiting(void) { return xo_request(XO_REQUEST_SOUND_WAITING, 0, 0, 0, 0, 0, 0); }
XO_USER_UNUSED u32 xo_user_orders(void) { return xo_request(XO_REQUEST_ORDERS, 0, 0, 0, 0, 0, 0); }
XO_USER_UNUSED u32 xo_user_doc_next(int step, char *name, u32 capacity, u32 *where) {
    return xo_request(XO_REQUEST_DOC_NEXT, (u32)step, (u32)name, capacity, (u32)where, 0, 0);
}
#define XO_APP(function) \
    static struct xo_api xo_user_api = { \
        0, 0, 0, xo_user_clear, xo_user_locate, xo_user_color, xo_user_puts, xo_user_dec, xo_user_hex, \
        xo_user_pad, xo_user_sleep, xo_user_uptime, xo_user_file, \
        0, 0, xo_user_gfx_start, xo_user_fill, xo_user_blit, xo_user_gfx_text, xo_user_present, xo_user_gfx_end, \
        xo_user_note, xo_user_quiet, xo_user_image, xo_user_save_read, xo_user_save_write, \
        xo_user_take, xo_user_give, \
        xo_user_g3d_start, xo_user_mesh, xo_user_draw, xo_user_show, xo_user_g3d_end, \
        0, xo_user_task_start, xo_user_task_done, xo_user_task_wait, xo_user_player_pad, xo_user_mouse, \
        xo_user_doc_name, xo_user_doc_read, xo_user_pcm, xo_user_waiting, xo_user_orders, xo_user_doc_next}; \
    /* Where the kernel starts the program: the table is completed, the \
     * program runs, and its result goes back with the last request. */ \
    static u32 xo_user_start(const struct xo_api *unused) { \
        u32 info[5] = {0, 0, 0, 0, 0}; \
        (void)unused; \
        xo_request(XO_REQUEST_INFO, (u32)info, 0, 0, 0, 0, 0); \
        xo_user_api.version = info[0]; \
        xo_user_api.columns = info[1]; \
        xo_user_api.rows = info[2]; \
        xo_user_api.width = info[3]; \
        xo_user_api.height = info[4]; \
        xo_user_api.tasks = xo_request(XO_REQUEST_TASKS, 0, 0, 0, 0, 0, 0); \
        xo_request(XO_REQUEST_EXIT, function(&xo_user_api), 0, 0, 0, 0, 0); \
        for (;;) {} \
    } \
    __attribute__((section(".xo_header"), used)) \
    const struct xo_app_header xo_app_header = { \
        XO_APP_USER_MAGIC, (XO_APP_NEEDS) < 8u ? 8u : (XO_APP_NEEDS), xo_user_start, XO_APP_TASKS}
#elif defined(__powerpc__)
#define XO_APP(function) \
    __attribute__((section(".xo_header"), used)) \
    const struct xo_app_header xo_app_header = {XO_APP_MAGIC, XO_APP_NEEDS, function, 0}
#else
/* PC test builds call the function directly: no header needed. */
#define XO_APP(function) u32 xo_app_test_entry(const struct xo_api *api) { return function(api); }
#endif

#endif

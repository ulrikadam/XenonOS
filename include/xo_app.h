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
#define XO_FILM_SHARP 0x80000000u       /* V1.26.1: film_show's shown width, not smoothed. */
#define XO_FILM_NOW 0x40000000u         /* V1.82.7: film_show's shown width: no waiting (version 19). */
#define XO_API_VERSION 23u              /* 2 graphics, 3 sound, 4 pictures, 5 saves, 6 memory, 7 3D,
                                         * 8 all of them for programs without rights, 9 tasks,
                                         * 10 the other players' pads and the mouse, 11 the
                                         * document opened and sound made by the program, 12 the
                                         * guide button's orders and the folder's other sounds,
                                         * 13 the vector unit (V1.20.0), 14 the Internet (V1.21.0),
                                         * 15 a film's picture shown by the chip (V1.25.0), 16 a
                                         * game's state and battery memory, and the order to
                                         * keep them and end (V1.32.0), 17 a document bigger
                                         * than 4 GiB, a DVD's film (V1.40.0), 18 the graphics
                                         * chip for the program (V1.49.0), 19 a film's picture
                                         * shown at once, XO_FILM_NOW (V1.82.7), 20 a game's
                                         * state of up to 8 MiB (V1.83.0), 21 the pads'
                                         * motors (V1.85.0), 22 the update package given to
                                         * the kernel (V1.87.0). */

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
 * instruction is allowed before version 13 (below), and a result of
 * 0xfffffff0 or more becomes 0xffffffef. */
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
    XO_REQUEST_ORDERS, XO_REQUEST_DOC_NEXT,
    /* Version 14: a connection opened (the name, the port), its state,
     * bytes sent and received (the connection, where, how many), closed;
     * unpredictable bytes (where, how many); the time of day. */
    XO_REQUEST_NET_OPEN, XO_REQUEST_NET_STATE, XO_REQUEST_NET_SEND, XO_REQUEST_NET_RECEIVE,
    XO_REQUEST_NET_CLOSE, XO_REQUEST_NET_RANDOM, XO_REQUEST_CLOCK,
    /* Version 15: a picture of the program's, shown by the graphics chip (the picture, its width,
     * its height, the points of a row, the width and height it is shown at). */
    XO_REQUEST_FILM_SHOW,
    /* Version 16: a game's file kept (its kind, the bytes, how many), given back (its kind, where, room). */
    XO_REQUEST_GAME_STORE, XO_REQUEST_GAME_FETCH,
    /* Version 17: the document's size (where to write its high word); a piece of it (where in it, low word
     * then high word, where to copy it, how many bytes). */
    XO_REQUEST_DOC_SIZE_FAR, XO_REQUEST_DOC_READ_FAR,
    /* Version 18: the graphics chip (the background); a shader (its bytes, how many, its kind, the vertex
     * format, its elements); a list of orders (where, how many words); the chip given back. */
    XO_REQUEST_CHIP_START, XO_REQUEST_CHIP_SHADER, XO_REQUEST_CHIP_RUN, XO_REQUEST_CHIP_END,
    /* Version 21: a pad's motors (the player, the left one, the right one). */
    XO_REQUEST_PAD_RUMBLE,
    /* Version 22: the update package (its bytes); a part (where, its bytes, how many); its list checked (where
     * the version goes, its room, where the whole size goes); installed (where the files written go). */
    XO_REQUEST_UPDATE_BEGIN, XO_REQUEST_UPDATE_PART, XO_REQUEST_UPDATE_CHECK, XO_REQUEST_UPDATE_INSTALL,
    /* Version 23: Internet opened at the user's press (nothing); the program sent behind the menu (nothing). */
    XO_REQUEST_NET_ASK_OPEN, XO_REQUEST_PROGRAM_BEHIND
};
/* Version 13 (V1.20.0): the processor's vector unit (VMX) for a program
 * without rights that needs version 13 or more: AltiVec's 32 registers
 * and the 96 more of the Xenon's VMX128, all of them empty and VSCR in
 * non-Java mode when it starts, on its own thread and its tasks'. Its
 * source says "#define XO_APP_VECTOR 1" before including this header:
 * scripts/build.py (and sdk/xoa.py) then build its own files with
 * -maltivec and the processor's floating point (as XO_APP_FLOAT), without
 * the compiler's own vectorizing, those of others when their options say
 * -maltivec, and
 * refuse it when it holds an AltiVec instruction the Xenon does not have:
 * the integer multiplications (vmladduhm, vmhaddshs, vmhraddshs, vmsum*,
 * vmule*, vmulo*), the sums across (vsum*) and the data streams (dst,
 * dstst, dss). A call to a service may change v0 to v19, as any call. */
#define XO_API_VECTOR 13u
#if defined(XO_APP_VECTOR) && defined(XO_APP_NEEDS) && (XO_APP_NEEDS) < 13
#error "XO_APP_VECTOR: the vector unit needs XO_APP_NEEDS 13 or more"
#endif
/* Version 14 (V1.21.0): what net_state says of a connection. While it is
 * looked up and opened, then open (ENDED: the other side has sent all it
 * will; what came can still be read). From XO_NET_CLOSED on, it is over,
 * and says why: the Internet's switch is off (or went off), no way out
 * (no address from the home router, no answer from it), a name that
 * cannot be one, one that does not exist, one without a public IPv4
 * address, a name server that failed, refused, never answered, cut. */
enum { XO_NET_NONE, XO_NET_FINDING, XO_NET_CONNECTING, XO_NET_OPEN, XO_NET_ENDED,
       XO_NET_CLOSED = 16, XO_NET_NO_WAY, XO_NET_BAD_NAME, XO_NET_NO_SUCH_NAME, XO_NET_NO_ADDRESS,
       XO_NET_NAME_FAILED, XO_NET_REFUSED, XO_NET_NO_ANSWER, XO_NET_CUT };
#define XO_NET_CONNECTIONS 4u            /* At once, for all programs. */
#define XO_NET_MOST 65536u                /* Bytes sent or received in one call, at most. */
#define XO_NET_RANDOM_MOST 256u          /* Unpredictable bytes in one call, at most. */
/* Version 12: what `orders` returns: this bit while the program waits
 * behind the menu, and the last order the guide button gave it. */
#define XO_ORDER_BEHIND 0x80000000u
enum { XO_ORDER_NONE, XO_ORDER_PAUSE, XO_ORDER_NEXT, XO_ORDER_PREVIOUS, XO_ORDER_NEW,
       XO_ORDER_QUIT,           /* Version 16: the user stops the game: keep its state (game_store), then end. */
       XO_ORDER_FORWARD, XO_ORDER_BACKWARD };  /* Version 23: ten seconds further, ten seconds back. */
/* Version 16: what game_store and game_fetch keep, and how much at most. */
#define XO_GAME_STATE 0u
#define XO_GAME_BATTERY 1u
#define XO_GAME_STORE_MOST (8u << 20)     /* Version 20 (V1.83.0); 1 MiB before. */
/* Version 18 (V1.49.0, docs/PUCE-PROGRAMMES.md): chip_run's orders. Each is a word, the order << 24 with
 * the number of words that follow it, then those words. Addresses are the program's own: all of what they
 * name in one piece of its memory. Numbers (constants, the alpha reference) are 32-bit floating point. */
enum {
    XO_CHIP_TEXTURE = 1,    /* slot (0-15), address (a multiple of 4096; 0: none), width, height (1-4096), points
                             * a row (a multiple of 32, 4096 at most), XO_CHIP_FORMAT_*, settings
                             * (XO_CHIP_SMOOTH, the addressing across << 4 and down << 8, libxenon's XE_TEXADDR_*) */
    XO_CHIP_STREAM,         /* the vertices: address (a multiple of 4), bytes */
    XO_CHIP_SHADERS,        /* vertex shader, pixel shader: numbers chip_shader gave */
    XO_CHIP_VS_CONSTANTS,   /* first (0-255), count, then 4 numbers for each */
    XO_CHIP_PS_CONSTANTS,   /* the same for the pixel shader */
    XO_CHIP_BOOL,           /* kind (XO_CHIP_VERTEX_SHADER, _PIXEL_), index (0-127), value (0 or 1) */
    XO_CHIP_BLEND,          /* colour: source, operation, destination; alpha: the same (libxenon's XE_BLEND*) */
    XO_CHIP_DEPTH,          /* test (0 or 1), write (0 or 1), function (0-7) */
    XO_CHIP_ALPHA,          /* test (0 or 1), function (0-7), reference */
    XO_CHIP_CULL,           /* mode (0-7, libxenon's XE_CULL_*) */
    XO_CHIP_FILL,           /* front, back (0-7) */
    XO_CHIP_SCISSOR,        /* on (0 or 1), left, top, right, bottom (points of the screen) */
    XO_CHIP_CLEAR,          /* colour, what (1 the colour, 2 the depth, 3 both) */
    XO_CHIP_DRAW,           /* type (libxenon's XE_PRIMTYPE_*), first vertex, primitives */
    XO_CHIP_SHOW            /* the colour the next image starts from: the image goes to the screen (last) */
};
#define XO_CHIP_VERTEX_SHADER 0u
#define XO_CHIP_PIXEL_SHADER 1u
#define XO_CHIP_FORMAT_ARGB 0u      /* 32 bits a point: libxenon's XE_FMT_8888 | XE_FMT_ARGB */
#define XO_CHIP_FORMAT_BGRA 1u      /* XE_FMT_8888 | XE_FMT_BGRA, as the screen holds it */
#define XO_CHIP_SMOOTH 1u
#define XO_CHIP_SETTINGS 0x771u     /* The settings' bits that mean something. */
#define XO_CHIP_LIST_MOST 0x40000u  /* Words in one list. */
#define XO_CHIP_SHADERS_MOST 512u   /* Shaders a program may give. */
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

    /* ---- Version 14 (V1.21.0): the Internet (docs/RESEAU.md). ---- */
    /* Only while the user has opened the Internet from the pad (Réseau,
     * "Ouvrir Internet"; closed at every power-on), and only to a public
     * address: never the home network. TCP only; XenonOS carries the
     * bytes and sends nothing about the user: what goes out is what the
     * program gives. Nothing here waits: call pad or sleep_ms meanwhile.
     *
     * net_open looks `host` up (a name, or a dotted address) and opens a
     * connection to it on `port`: its number, 1 to XO_NET_CONNECTIONS,
     * whose net_state tells how it goes (XO_NET_FINDING, _CONNECTING,
     * _OPEN...); 0 when all are in use. net_send takes up to `bytes` of
     * them (XO_NET_MOST at most) and returns how many it took: give the
     * rest again later. net_receive copies what came, up to `capacity`,
     * and returns how many; 0 when nothing waits now (net_state says
     * whether more will come). net_close lets it go: gently once the
     * other side has ended and everything was read, else at once (a
     * reset); every connection is let go when the program ends. */
    u32 (*net_open)(const char *host, u32 port);
    u32 (*net_state)(u32 connection);
    u32 (*net_send)(u32 connection, const void *data, u32 bytes);
    u32 (*net_receive)(u32 connection, void *out, u32 capacity);
    void (*net_close)(u32 connection);
    /* `bytes` unpredictable bytes (XO_NET_RANDOM_MOST at most), for keys:
     * the console has no hardware for it, so they come from the moments
     * things happen (frames, pads, the clock), stirred by SHA-1 with
     * everything before. Returns how many were written. */
    u32 (*net_random)(void *out, u32 bytes);
    /* Seconds since 1 January 1970, universal time, from the system
     * controller's clock (set by the console's dashboard); 0 unknown. */
    u32 (*clock_utc)(void);
    /* Version 15 (V1.25.0, the video by the graphics chip): a picture of
     * the program's own is put on the screen by the chip, centred, at the
     * size asked (`shown_width` x `shown_height`, within the screen), black
     * around; enlarged or reduced, it is smoothed. Nothing is copied by the
     * processor: the chip reads the program's memory, so the picture must
     * stay as it is until the next film_show has returned (two pictures,
     * each in its turn). After gfx_start, instead of gfx_blit and
     * gfx_present for that image; both may still be used for another image.
     * `picture`: memory from memory_take (its start a multiple of 4096), in
     * the screen's layout: `pitch` points a row (a multiple of 32, at least
     * `width`), rows up to the next multiple of 32 (those past `height`
     * black), in tiles of 32 x 32 points; a point (x, y) is the word
     *   (y / 32) * pitch * 32 + (x / 32) * 1024
     *   + (((x & 3) + (y & 1) * 4 + ((x & 31) / 4) * 8 + ((y & 31) / 2) * 64) ^ ((y & 8) * 4))
     * holding blue, green, red and zero, from its first byte to its last.
     * `width` 16 to 1920, `height` 16 to 1088. Returns 1 when taken; 0 when
     * the chip cannot be used (now, or on this console): draw the image
     * with gfx_blit instead. The first call takes about half a second.
     * Since V1.26.1, `shown_width | XO_FILM_SHARP`: enlarged without being
     * smoothed, each point repeated (a game's pixels); a kernel before that
     * refuses it (0). Since version 19 (V1.82.7, the user's "La vitesse
     * d'abord"), `shown_width | XO_FILM_NOW`: the program does not wait for
     * the screen (an emulator slower than the screen otherwise loses up to a
     * whole image of the screen at each of its own). Since V1.82.8 the kernel
     * keeps the picture and draws it at the screen's next blank, while the
     * program goes on; a newer one takes its place if the blank has not come
     * yet: `picture` must stay as it is until the program's next film_show
     * (two pictures used in turn). V1.82.7 drew it at once (a line where two
     * images met could be seen). Use it only when `version` is 19 or more: a
     * kernel before that refuses it (0). */
    u32 (*film_show)(const u32 *picture, u32 width, u32 height, u32 pitch, u32 shown_width, u32 shown_height);
    /* Version 16 (V1.32.0, the user's "il faut pouvoir enregistrer l'état du jeu quand on le quitte"): for
     * the emulator given a game by the section Jeux (doc_name names it), and no other program. game_store
     * keeps `bytes` (XO_GAME_STORE_MOST at most) as the game's state (XO_GAME_STATE: the whole machine, to
     * take the game up where it was left) or its battery memory (XO_GAME_BATTERY: what the cartridge keeps),
     * on the key beside the game's console, in place of what was kept before; the kernel names the file,
     * the program never does. Returns 0 when kept. game_fetch copies what was kept into `out` (`room` bytes)
     * and returns how many bytes, 0 when there is none, it does not fit, or (the state) the user asked for a
     * new game. When the user stops the game from the guide button, `orders` gives XO_ORDER_QUIT: keep the
     * state, then end; after 15 s the kernel stops it. Since version 20 (V1.83.0, the user's "le système de
     * reprise comme pour NES et SNES", for PS1.XOA's games of 1 to 2 MiB): up to 8 MiB, where a kernel
     * before it refuses more than 1 MiB, `room` too; and the PlayStation disc in the drive is kept for as a
     * game of Jeux is (its files named by the disc's own number). */
    u32 (*game_store)(u32 kind, const void *data, u32 bytes);
    u32 (*game_fetch)(u32 kind, void *out, u32 room);
    /* Version 17 (V1.40.0, the user's "tu vas implémenter la lecture de DVD vidéo"): a document may be bigger
     * than 4 GiB, a DVD's film made of its pieces (VTS_nn_1.VOB, VTS_nn_2.VOB...) one after the other.
     * doc_size_far returns its size's low word and writes the high one at `high`; doc_read_far reads as
     * doc_read does, at the offset (low, high). doc_name then returns 0xffffffff for a document of 4 GiB or
     * more, and doc_read reads its first 4 GiB. */
    u32 (*doc_size_far)(u32 *high);
    u32 (*doc_read_far)(u32 low, u32 high, void *out, u32 bytes);
    /* Version 18 (V1.49.0, docs/PUCE-PROGRAMMES.md): the graphics chip for the program, as libxenon's
     * programs have it on XeLL, everything checked before the chip sees it. chip_start takes the image and
     * the chip as g3d_start does (1 when ready; `rgb` the first background). chip_shader gives a shader in
     * libxenon's file format (what Xe_LoadShaderFromMemory reads), of XO_CHIP_VERTEX_SHADER (with its
     * vertex format: `elements` triples usage, index, type, libxenon's XenosVBFElement) or
     * XO_CHIP_PIXEL_SHADER (none); the kernel keeps its own copy and reads every instruction: one that would
     * make the chip write memory, jump, or read through a constant the kernel does not fill for the
     * program (textures 0 to 15, the vertices' 95), and the shader is refused. Returns its number, from 1,
     * or 0. chip_run gives a list of orders (XO_CHIP_*), all checked before any is sent; the chip has
     * finished with the program's memory when it returns. Returns 0, or the reason it was refused (1 and
     * up) with the refused order's word in the high half. The program empties its processor's cache of
     * what the chip reads (dcbst) before chip_run. chip_end gives the image back to the gfx_ functions. */
    u32 (*chip_start)(u32 rgb);
    u32 (*chip_shader)(const void *shader, u32 bytes, u32 kind, const u32 *format, u32 elements);
    u32 (*chip_run)(const u32 *list, u32 words);
    void (*chip_end)(void);
    /* Version 21 (V1.85.0, the user's "Manettes d'abord"): player 1 to 4's pad vibrates, `big` its left
     * (heavy) motor and `small` its right one, 0 to 255 each (libxenon's usbctrl_set_rumble). The motors
     * stop by themselves one second after the last call, and whenever the program ends: call it again
     * (every frame is fine) to keep them going, with 0, 0 to stop at once. Returns 1 when that player has
     * a pad that takes it. Use it only when `version` is 21 or more. */
    u32 (*pad_rumble)(u32 player, u32 big, u32 small);
    /* Version 22 (V1.87.0, the user's "mettre à jour XenonOS via internet"; docs/MISE-A-JOUR.md): the update
     * package fetched by a program (MAJ.XOA) given to the kernel, which alone checks and installs it.
     * update_begin: a package of `bytes` to come (1 when the kernel took the memory; any earlier one is
     * forgotten). update_part: its next `bytes` (64 KiB at most), from `offset`, in order: 1 when taken.
     * update_check: once its list and signature have come, 0 when they are not there or not the project's;
     * else 1 newer than this kernel, 2 the same, 3 older, its version written in `version` (ended by 0) and
     * its whole size in *total. update_install: the whole package checked (the signature, every file) and
     * written on the key (NOYAU.ELF and XENONOS only): 0 when done, else a reason (include/update.h), the files
     * written in *files. Nothing of the package is trusted before the kernel has checked it. */
    u32 (*update_begin)(u32 bytes);
    u32 (*update_part)(u32 offset, const void *data, u32 bytes);
    u32 (*update_check)(char *version, u32 capacity, u32 *total);
    u32 (*update_install)(u32 *files);
    /* Version 23 (V1.87.2): Internet opened for this session, as État du réseau opens it, only while A is held
     * on a pad of the console (the program asks right after the user's press; a press sent by the PC never
     * opens it). 1 when Internet is open, 0 when refused. REGLAGES.SAV is not changed. */
    u32 (*net_ask_open)(void);
    /* Version 23 (V1.88.0, the user's "il faut absolument garder la lecture active avec un appui sur B"): the
     * program goes behind the menu, as the guide's "Garder ouvert, revenir au menu" sends it, and goes on there
     * (orders() then says XO_ORDER_BEHIND). 1 when it goes, 0 when it cannot (a program with all rights, or
     * another one already waits): it stays in front. */
    u32 (*program_behind)(void);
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
/* V1.37.0: XO_APP_LIBRARY (libxo's own files, sdk/libxo): the services come through the table the program
 * was given; the request and the table are its main.c's only. */
#if defined(__powerpc__) && defined(XO_APP_PROTECTED) && !defined(XO_APP_LIBRARY)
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
XO_USER_UNUSED u32 xo_user_net_open(const char *host, u32 port) {
    return xo_request(XO_REQUEST_NET_OPEN, (u32)host, port, 0, 0, 0, 0);
}
XO_USER_UNUSED u32 xo_user_net_state(u32 c) { return xo_request(XO_REQUEST_NET_STATE, c, 0, 0, 0, 0, 0); }
XO_USER_UNUSED u32 xo_user_net_send(u32 c, const void *data, u32 bytes) {
    return xo_request(XO_REQUEST_NET_SEND, c, (u32)data, bytes, 0, 0, 0);
}
XO_USER_UNUSED u32 xo_user_net_receive(u32 c, void *out, u32 capacity) {
    return xo_request(XO_REQUEST_NET_RECEIVE, c, (u32)out, capacity, 0, 0, 0);
}
XO_USER_UNUSED void xo_user_net_close(u32 c) { xo_request(XO_REQUEST_NET_CLOSE, c, 0, 0, 0, 0, 0); }
XO_USER_UNUSED u32 xo_user_net_random(void *out, u32 bytes) {
    return xo_request(XO_REQUEST_NET_RANDOM, (u32)out, bytes, 0, 0, 0, 0);
}
XO_USER_UNUSED u32 xo_user_clock(void) { return xo_request(XO_REQUEST_CLOCK, 0, 0, 0, 0, 0, 0); }
XO_USER_UNUSED u32 xo_user_film_show(const u32 *picture, u32 width, u32 height, u32 pitch, u32 shown_width, u32 shown_height) {
    return xo_request(XO_REQUEST_FILM_SHOW, (u32)picture, width, height, pitch, shown_width, shown_height);
}
XO_USER_UNUSED u32 xo_user_game_store(u32 kind, const void *data, u32 bytes) {
    return xo_request(XO_REQUEST_GAME_STORE, kind, (u32)data, bytes, 0, 0, 0);
}
XO_USER_UNUSED u32 xo_user_game_fetch(u32 kind, void *out, u32 room) {
    return xo_request(XO_REQUEST_GAME_FETCH, kind, (u32)out, room, 0, 0, 0);
}
XO_USER_UNUSED u32 xo_user_doc_size_far(u32 *high) { return xo_request(XO_REQUEST_DOC_SIZE_FAR, (u32)high, 0, 0, 0, 0, 0); }
XO_USER_UNUSED u32 xo_user_doc_read_far(u32 low, u32 high, void *out, u32 bytes) {
    return xo_request(XO_REQUEST_DOC_READ_FAR, low, high, (u32)out, bytes, 0, 0);
}
XO_USER_UNUSED u32 xo_user_chip_start(u32 rgb) { return xo_request(XO_REQUEST_CHIP_START, rgb, 0, 0, 0, 0, 0); }
XO_USER_UNUSED u32 xo_user_chip_shader(const void *shader, u32 bytes, u32 kind, const u32 *format, u32 elements) {
    return xo_request(XO_REQUEST_CHIP_SHADER, (u32)shader, bytes, kind, (u32)format, elements, 0);
}
XO_USER_UNUSED u32 xo_user_chip_run(const u32 *list, u32 words) {
    return xo_request(XO_REQUEST_CHIP_RUN, (u32)list, words, 0, 0, 0, 0);
}
XO_USER_UNUSED void xo_user_chip_end(void) { xo_request(XO_REQUEST_CHIP_END, 0, 0, 0, 0, 0, 0); }
XO_USER_UNUSED u32 xo_user_pad_rumble(u32 player, u32 big, u32 small) {
    return xo_request(XO_REQUEST_PAD_RUMBLE, player, big, small, 0, 0, 0);
}
XO_USER_UNUSED u32 xo_user_update_begin(u32 bytes) { return xo_request(XO_REQUEST_UPDATE_BEGIN, bytes, 0, 0, 0, 0, 0); }
XO_USER_UNUSED u32 xo_user_update_part(u32 offset, const void *data, u32 bytes) {
    return xo_request(XO_REQUEST_UPDATE_PART, offset, (u32)data, bytes, 0, 0, 0);
}
XO_USER_UNUSED u32 xo_user_update_check(char *version, u32 capacity, u32 *total) {
    return xo_request(XO_REQUEST_UPDATE_CHECK, (u32)version, capacity, (u32)total, 0, 0, 0);
}
XO_USER_UNUSED u32 xo_user_update_install(u32 *files) {
    return xo_request(XO_REQUEST_UPDATE_INSTALL, (u32)files, 0, 0, 0, 0, 0);
}
XO_USER_UNUSED u32 xo_user_net_ask_open(void) { return xo_request(XO_REQUEST_NET_ASK_OPEN, 0, 0, 0, 0, 0, 0); }
XO_USER_UNUSED u32 xo_user_program_behind(void) { return xo_request(XO_REQUEST_PROGRAM_BEHIND, 0, 0, 0, 0, 0, 0); }
#define XO_APP(function) \
    static struct xo_api xo_user_api = { \
        0, 0, 0, xo_user_clear, xo_user_locate, xo_user_color, xo_user_puts, xo_user_dec, xo_user_hex, \
        xo_user_pad, xo_user_sleep, xo_user_uptime, xo_user_file, \
        0, 0, xo_user_gfx_start, xo_user_fill, xo_user_blit, xo_user_gfx_text, xo_user_present, xo_user_gfx_end, \
        xo_user_note, xo_user_quiet, xo_user_image, xo_user_save_read, xo_user_save_write, \
        xo_user_take, xo_user_give, \
        xo_user_g3d_start, xo_user_mesh, xo_user_draw, xo_user_show, xo_user_g3d_end, \
        0, xo_user_task_start, xo_user_task_done, xo_user_task_wait, xo_user_player_pad, xo_user_mouse, \
        xo_user_doc_name, xo_user_doc_read, xo_user_pcm, xo_user_waiting, xo_user_orders, xo_user_doc_next, \
        xo_user_net_open, xo_user_net_state, xo_user_net_send, xo_user_net_receive, xo_user_net_close, \
        xo_user_net_random, xo_user_clock, xo_user_film_show, xo_user_game_store, xo_user_game_fetch, \
        xo_user_doc_size_far, xo_user_doc_read_far, xo_user_chip_start, xo_user_chip_shader, xo_user_chip_run, \
        xo_user_chip_end, xo_user_pad_rumble, xo_user_update_begin, xo_user_update_part, xo_user_update_check, \
        xo_user_update_install, xo_user_net_ask_open, xo_user_program_behind}; \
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
#elif defined(__powerpc__) && !defined(XO_APP_LIBRARY)
#define XO_APP(function) \
    __attribute__((section(".xo_header"), used)) \
    const struct xo_app_header xo_app_header = {XO_APP_MAGIC, XO_APP_NEEDS, function, 0}
#else
/* PC test builds call the function directly: no header needed. */
#define XO_APP(function) u32 xo_app_test_entry(const struct xo_api *api) { return function(api); }
#endif

#endif

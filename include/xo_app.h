#ifndef XENONOS_XO_APP_H
#define XENONOS_XO_APP_H
#include "pad.h"

/* Interface between XenonOS and a program loaded from the USB key.
 * A program is an ELF32 big-endian PowerPC executable linked with
 * apps/app.ld: it lives at XO_APP_BASE and starts with xo_app_header.
 * It runs with the kernel's privileges and no memory protection.
 */
#define XO_APP_BASE 0x00400000u         /* Programs are linked here. */
#define XO_APP_END 0x00800000u          /* End of the 4 MiB program area. */
#define XO_APP_STACK_BYTES 0x00010000u  /* Top of the area: program stack. */
#define XO_APP_MAGIC 0x584f4150u        /* "XOAP" */
#define XO_API_VERSION 5u               /* 2 graphics, 3 sound, 4 pictures, 5 saves. */

/* Colours accepted by xo_api.color. */
enum { XO_COLOR_WHITE, XO_COLOR_TITLE, XO_COLOR_GREEN, XO_COLOR_RED, XO_COLOR_AMBER, XO_COLOR_GREY };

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
};

typedef u32 (*xo_app_main)(const struct xo_api *api);

struct xo_app_header {
    u32 magic;                          /* XO_APP_MAGIC */
    u32 api_version;                    /* Version the program needs (1 to current). */
    xo_app_main entry;                  /* Its return value is shown by the kernel. */
    u32 reserved;
};

/* Put XO_APP(function); once in the program. A program that only uses the
 * services of an older version may say so before including this header
 * (#define XO_APP_NEEDS 1) and then also runs on older kernels. */
#ifndef XO_APP_NEEDS
#define XO_APP_NEEDS XO_API_VERSION
#endif
#if defined(__powerpc__)
#define XO_APP(function) \
    __attribute__((section(".xo_header"), used)) \
    const struct xo_app_header xo_app_header = {XO_APP_MAGIC, XO_APP_NEEDS, function, 0}
#else
/* PC test builds call the function directly: no header needed. */
#define XO_APP(function) u32 xo_app_test_entry(const struct xo_api *api) { return function(api); }
#endif

#endif

#ifndef XO_LIBXO_H
#define XO_LIBXO_H
/* libxo, the library of XenonOS programs (SDK V1.37.0). Include it instead of xo_app.h:
 *
 *     #include "xo.h"
 *     static u32 run(const struct xo_api *api) {
 *         xo_begin(api);
 *         ...
 *     }
 *     XO_APP(run);
 *
 * and "python xoa.py build" adds it to the program by itself. It only calls the services of
 * xo_app.h: it runs with or without rights, on the console and in the PC simulator
 * ("python xoa.py run"). Only what the program uses is kept in its .XOA.
 *
 * Its parts: texts and numbers (xo_format, the printf of XenonOS), memory (and the C library's memcpy,
 * memset, memmove, memcmp, so that the compiler's own copies work), random numbers, integer maths with
 * angles and fixed point (and float functions for XO_APP_FLOAT programs), time and frames, the pad and
 * the mouse (pressed, released, repeated), a canvas to draw on (lines, rectangles, circles, triangles,
 * pictures, the kernel's letters at any size) shown at once, BMP pictures, sounds (notes and WAV
 * files), the save, whole files. */
#include "xo_app.h"

typedef __SIZE_TYPE__ xo_size;
typedef int s32;

/* ---- Start ------------------------------------------------------------------------------------ */
/* Call it first: it keeps the services, starts the random numbers from the time, reads the pad once. */
void xo_begin(const struct xo_api *api);
extern const struct xo_api *xo;                 /* The services themselves, for what libxo does not wrap. */

/* ---- Memory ----------------------------------------------------------------------------------- */
void *memcpy(void *to, const void *from, xo_size bytes);
void *memmove(void *to, const void *from, xo_size bytes);
void *memset(void *at, int value, xo_size bytes);
int memcmp(const void *a, const void *b, xo_size bytes);
/* Memory beyond the program's 4 MiB (memory_take): 0 when there is none. Given back with xo_free. */
void *xo_alloc(u32 bytes);
void xo_free(void *memory);

/* ---- Texts and numbers ------------------------------------------------------------------------ */
u32 xo_strlen(const char *text);
/* Copies `text` into `out` (`size` bytes, with its zero, cut if needed); returns the characters written. */
u32 xo_strcopy(char *out, u32 size, const char *text);
/* Adds `text` at the end of what `out` holds, the same way; returns the new length. */
u32 xo_strappend(char *out, u32 size, const char *text);
int xo_strcmp(const char *a, const char *b);
int xo_strequal_nocase(const char *a, const char *b);   /* 1 when equal, capitals aside (ASCII). */
int xo_atoi(const char *text);                  /* "-12" -> -12; stops at the first non-digit. */
/* printf's way, into `out` (`size` bytes, always ended by a zero): %d %i %u %x %X %c %s %%, with '-'
 * (left), '0' (zeros), a width and, for %s, a precision (%.5s); %f only in XO_APP_FLOAT programs.
 * Returns the length written. */
u32 xo_format(char *out, u32 size, const char *format, ...);
u32 xo_vformat(char *out, u32 size, const char *format, __builtin_va_list args);
/* To the text screen (puts): at most 511 characters at once. */
void xo_printf(const char *format, ...);

/* ---- Random numbers (xorshift: fast, not for secrets) -------------------------------------- */
void xo_random_seed(u32 seed);
u32 xo_random(void);
u32 xo_random_below(u32 limit);                 /* 0 to limit - 1; 0 when limit is 0. */
int xo_random_between(int low, int high);       /* low to high, both included. */

/* ---- Integer maths ---------------------------------------------------------------------------- */
static inline int xo_abs(int v) { return v < 0 ? -v : v; }
static inline int xo_min(int a, int b) { return a < b ? a : b; }
static inline int xo_max(int a, int b) { return a > b ? a : b; }
static inline int xo_clamp(int v, int low, int high) { return v < low ? low : v > high ? high : v; }
static inline int xo_sign(int v) { return (v > 0) - (v < 0); }
u32 xo_isqrt(u32 value);                        /* The integer square root. */
/* Angles in 4096ths of a turn (1024: a right angle); sines in 65536ths (16.16 fixed point). */
#define XO_TURN 4096u
#define XO_ONE 65536
int xo_sin(u32 angle);
int xo_cos(u32 angle);
u32 xo_atan2(int y, int x);                     /* The angle of (x, y), 0 to 4095; 0 for (0, 0). */
static inline int xo_fixed_mul(int a, int b) { return (int)(((long long)a * b) >> 16); }
#ifdef XO_APP_FLOAT
float xo_sinf(float radians);
float xo_cosf(float radians);
float xo_sqrtf(float value);
float xo_atan2f(float y, float x);
#define XO_PI 3.14159265f
#endif

/* ---- Time ------------------------------------------------------------------------------------- */
u32 xo_now(void);                               /* Milliseconds since the console started. */
/* The program's beat: waits until it is time for the next frame (`per_second` a second, 60 for a game),
 * then reads the pad and the mouse and feeds the sound (xo_sound_play). */
void xo_frame(u32 per_second);
u32 xo_frame_ms(void);                          /* Milliseconds between the last two frames. */

/* ---- The pad and the mouse -------------------------------------------------------------------- */
/* The buttons are xo_app.h's XO_PAD_A, XO_PAD_B, XO_PAD_UP... and may be put together (A | B). */
void xo_pad_update(void);                       /* xo_frame calls it; else call it once a turn. */
u32 xo_held(u32 buttons);                       /* 1 while one of them is down. */
u32 xo_pressed(u32 buttons);                    /* 1 the turn one of them went down. */
u32 xo_released(u32 buttons);                   /* 1 the turn one of them went up. */
/* Pressed, then again every 80 ms after 400 ms held: for lists and menus. */
u32 xo_repeat(u32 buttons);
/* The left stick, -100 (left, up) to 100 (right, down), 0 near the middle; the right one; the cross
 * and the left stick together, as XO_PAD_UP, DOWN, LEFT, RIGHT bits; the triggers, 0 to 255. */
int xo_stick_x(void);
int xo_stick_y(void);
int xo_stick2_x(void);
int xo_stick2_y(void);
u32 xo_direction(void);
u32 xo_trigger_left(void);
u32 xo_trigger_right(void);
u32 xo_pad_connected(void);
const struct xo_pad_state *xo_pad_state(void);
/* The mouse: its point on the screen, its buttons (1 left, 2 right, 4 middle), the wheel's notches. */
int xo_mouse_x(void);
int xo_mouse_y(void);
u32 xo_mouse_held(u32 button);
u32 xo_mouse_pressed(u32 button);
int xo_mouse_wheel(void);

/* ---- The canvas: drawn in memory, shown at once ------------------------------------------------ */
/* Colours are 0x00RRGGBB. */
#define XO_RGB(r, g, b) ((((u32)(r) & 255u) << 16) | (((u32)(g) & 255u) << 8) | ((u32)(b) & 255u))
#define XO_BLACK 0x00000000u
#define XO_WHITE 0x00ffffffu
#define XO_RED 0x00e04040u
#define XO_GREEN 0x0040c060u
#define XO_BLUE 0x004070e0u
#define XO_YELLOW 0x00f0d040u
#define XO_ORANGE 0x00f09030u
#define XO_PURPLE 0x008060d0u
#define XO_GREY 0x00808080u
#define XO_NONE 0xffffffffu                     /* "No transparent colour" for xo_draw_image_part. */
/* Opens a canvas of `width` x `height` points (0, 0: the screen's size) and leaves the text screen.
 * Smaller than the screen, it is enlarged to fill it (`sharp` 1: each point repeated, for pixel art;
 * 0: smoothed). Returns 1, or 0 when there is no memory for it. */
u32 xo_canvas_open(u32 width, u32 height, u32 sharp);
void xo_canvas_close(void);                     /* Back to the text screen; its memory given back. */
u32 xo_width(void);
u32 xo_height(void);
u32 *xo_pixels(void);                           /* Its points, row after row (width points a row). */
void xo_show(void);                             /* Puts what was drawn on the screen. */
void xo_clear(u32 color);
void xo_pixel(int x, int y, u32 color);
u32 xo_get_pixel(int x, int y);
void xo_line(int x0, int y0, int x1, int y1, u32 color);
void xo_rect(int x, int y, int w, int h, u32 color);           /* Its outline. */
void xo_fill_rect(int x, int y, int w, int h, u32 color);
void xo_circle(int cx, int cy, int radius, u32 color);
void xo_fill_circle(int cx, int cy, int radius, u32 color);
void xo_fill_triangle(int x0, int y0, int x1, int y1, int x2, int y2, u32 color);
u32 xo_blend(u32 a, u32 b, u32 amount);         /* amount 0: a, 255: b. */
/* The kernel's letters (6 x 9 points, ASCII and Latin-1 accents), `scale` times bigger, transparent
 * around; '\n' goes down a line. Returns the width drawn. */
u32 xo_text(int x, int y, u32 scale, u32 color, const char *text);
u32 xo_textf(int x, int y, u32 scale, u32 color, const char *format, ...);
u32 xo_text_width(const char *text, u32 scale);
#define XO_CHAR_WIDTH 6u
#define XO_CHAR_HEIGHT 9u

/* ---- Pictures --------------------------------------------------------------------------------- */
struct xo_image {
    u32 width, height;
    u32 *pixels;                                /* Row after row, 0x00RRGGBB. */
};
/* A BMP file (8, 24 or 32 bits) of the program's folder: 1 when read ("python xoa.py image" makes one
 * from a PNG). Given back with xo_image_free. */
u32 xo_image_load(struct xo_image *image, const char *name);
void xo_image_free(struct xo_image *image);
void xo_draw_image(const struct xo_image *image, int x, int y);
/* A part of it (a sprite sheet's frame): the points of colour `transparent` are not drawn (XO_NONE:
 * all are). */
void xo_draw_image_part(const struct xo_image *image, int sx, int sy, int w, int h, int x, int y,
                        u32 transparent);
void xo_draw_image_scaled(const struct xo_image *image, int x, int y, int w, int h);

/* ---- Sound ------------------------------------------------------------------------------------ */
void xo_beep(u32 frequency_hz, u32 duration_ms);     /* A square-wave note, queued. */
struct xo_sound {
    short *samples;                             /* 16-bit, the processor's order, left then right. */
    u32 frames, rate, channels;
};
/* A WAV file (16-bit PCM, mono or stereo) of the program's folder: 1 when read. */
u32 xo_sound_load(struct xo_sound *sound, const char *name);
void xo_sound_free(struct xo_sound *sound);
void xo_sound_play(const struct xo_sound *sound);   /* Starts it (in place of another); xo_frame feeds it. */
void xo_sound_stop(void);
u32 xo_sound_playing(void);
void xo_sound_update(void);                     /* xo_frame calls it; else call it often. */

/* ---- Files and the save ----------------------------------------------------------------------- */
/* A whole file of the program's folder in memory (xo_alloc): its bytes, or 0; `bytes` gets its size. A zero
 * byte always follows its end: a text file is a C string as it is. Given back with xo_free. */
void *xo_file_load(const char *name, u32 *bytes);
/* The save (NAME.SAV, 496 bytes at most): xo_save_load fills `data` and returns 1 only when the save
 * holds `bytes` bytes written by xo_save_store with the same `mark` (a number of your choice). */
u32 xo_save_load(void *data, u32 bytes, u32 mark);
u32 xo_save_store(const void *data, u32 bytes, u32 mark);
#define XO_SAVE_MOST 488u                       /* What xo_save_store keeps at most (8 bytes for the mark). */

#endif

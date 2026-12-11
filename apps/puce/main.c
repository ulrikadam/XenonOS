/* PUCE.XOA (V1.49.0, the user's "A, par la puce" then "Oui, commence", 10 December 2026): the first program
 * that draws with the graphics chip's own calls (include/xo_app.h, version 18; docs/PUCE-PROGRAMMES.md). It is
 * libxenon's cube example once more, as CUBE3D shows it through the 3D services, but everything is the
 * program's: the example's two shaders handed to the kernel (chip_shader), the picture the faces carry and the
 * corners in its own memory, and a list of orders for each image (chip_run). What the kernel refused is said
 * on the text screen at the end (and why, in the journal).
 *
 *   left stick : turn the cube
 *   A          : let it turn by itself, or stop it
 *   B          : leave
 *
 * The cube (corners, normals, places in the picture) and the shaders are libxenon's, under a BSD licence. The
 * program's result is the number of images it showed. */
#define XO_APP_NEEDS 18                 /* The chip's own calls. */
#define XO_APP_FLOAT 1
#include "xo_app.h"
#include "../cube3d/g3d_math.h"
#include "shaders.h"

#define BACK 0xff1e5aa8u                /* The chip's colour: alpha, then red, green, blue as it stores them. */
#define SIDE 64u                        /* The picture: SIDE x SIDE points. */
#define CORNERS 36u                     /* Twelve triangles, each corner its own (no indices in chip_run). */
#define CORNER_BYTES 48u                /* Twelve numbers: libxenon's example's vertex. */

/* libxenon's cube: place, normal, tangent, an unused word (its colour of four bytes), place in the picture. */
static const float cube[24 * 12] = {
    -0.5f, -0.5f, -0.5f,   +0.0f, +0.0f, -1.0f,   +1.0f, +0.0f, +0.0f,   +0.0f,   +1.0f, +1.0f,
    -0.5f, +0.5f, -0.5f,   +0.0f, +0.0f, -1.0f,   +1.0f, +0.0f, +0.0f,   +0.0f,   +1.0f, +0.0f,
    +0.5f, +0.5f, -0.5f,   +0.0f, +0.0f, -1.0f,   +1.0f, +0.0f, +0.0f,   +0.0f,   +2.0f, +0.0f,
    +0.5f, -0.5f, -0.5f,   +0.0f, +0.0f, -1.0f,   +1.0f, +0.0f, +0.0f,   +0.0f,   +2.0f, +1.0f,
    -0.5f, -0.5f, +0.5f,   -1.0f, +0.0f, +0.0f,   +0.0f, +0.0f, -1.0f,   +0.0f,   +0.0f, +1.0f,
    -0.5f, +0.5f, +0.5f,   -1.0f, +0.0f, +0.0f,   +0.0f, +0.0f, -1.0f,   +0.0f,   +0.0f, +0.0f,
    -0.5f, +0.5f, -0.5f,   -1.0f, +0.0f, +0.0f,   +0.0f, +0.0f, -1.0f,   +0.0f,   +1.0f, +0.0f,
    -0.5f, -0.5f, -0.5f,   -1.0f, +0.0f, +0.0f,   +0.0f, +0.0f, -1.0f,   +0.0f,   +1.0f, +1.0f,
    +0.5f, -0.5f, +0.5f,   +0.0f, +0.0f, +1.0f,   -1.0f, +0.0f, +0.0f,   +0.0f,   +3.0f, +1.0f,
    +0.5f, +0.5f, +0.5f,   +0.0f, +0.0f, +1.0f,   -1.0f, +0.0f, +0.0f,   +0.0f,   +3.0f, +0.0f,
    -0.5f, +0.5f, +0.5f,   +0.0f, +0.0f, +1.0f,   -1.0f, +0.0f, +0.0f,   +0.0f,   +4.0f, +0.0f,
    -0.5f, -0.5f, +0.5f,   +0.0f, +0.0f, +1.0f,   -1.0f, +0.0f, +0.0f,   +0.0f,   +4.0f, +1.0f,
    +0.5f, -0.5f, -0.5f,   +1.0f, +0.0f, +0.0f,   +0.0f, +0.0f, +1.0f,   +0.0f,   +2.0f, +1.0f,
    +0.5f, +0.5f, -0.5f,   +1.0f, +0.0f, +0.0f,   +0.0f, +0.0f, +1.0f,   +0.0f,   +2.0f, +0.0f,
    +0.5f, +0.5f, +0.5f,   +1.0f, +0.0f, +0.0f,   +0.0f, +0.0f, +1.0f,   +0.0f,   +3.0f, +0.0f,
    +0.5f, -0.5f, +0.5f,   +1.0f, +0.0f, +0.0f,   +0.0f, +0.0f, +1.0f,   +0.0f,   +3.0f, +1.0f,
    -0.5f, +0.5f, -0.5f,   +0.0f, +1.0f, +0.0f,   +1.0f, +0.0f, +0.0f,   +0.0f,   +0.0f, +1.0f,
    -0.5f, +0.5f, +0.5f,   +0.0f, +1.0f, +0.0f,   +1.0f, +0.0f, +0.0f,   +0.0f,   +0.0f, +0.0f,
    +0.5f, +0.5f, +0.5f,   +0.0f, +1.0f, +0.0f,   +1.0f, +0.0f, +0.0f,   +0.0f,   +1.0f, +0.0f,
    +0.5f, +0.5f, -0.5f,   +0.0f, +1.0f, +0.0f,   +1.0f, +0.0f, +0.0f,   +0.0f,   +1.0f, +1.0f,
    +0.5f, -0.5f, -0.5f,   +0.0f, -1.0f, +0.0f,   -1.0f, +0.0f, +0.0f,   +0.0f,   +0.0f, +1.0f,
    +0.5f, -0.5f, +0.5f,   +0.0f, -1.0f, +0.0f,   -1.0f, +0.0f, +0.0f,   +0.0f,   +0.0f, +0.0f,
    -0.5f, -0.5f, +0.5f,   +0.0f, -1.0f, +0.0f,   -1.0f, +0.0f, +0.0f,   +0.0f,   +1.0f, +0.0f,
    -0.5f, -0.5f, -0.5f,   +0.0f, -1.0f, +0.0f,   -1.0f, +0.0f, +0.0f,   +0.0f,   +1.0f, +1.0f,
};
static const unsigned short cube_indices[CORNERS] = {
    0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7, 8, 9, 10, 8, 10, 11,
    12, 13, 14, 12, 14, 15, 16, 17, 18, 16, 18, 19, 20, 21, 22, 20, 22, 23,
};
/* The example's vertex format (libxenon's XenosVBFElement: usage, index, type): position, normal and tangent
 * (three numbers), colour (four bytes), place in the picture (two numbers). */
static const u32 cube_format[15] = {0, 0, 57, 3, 0, 57, 6, 0, 57, 10, 0, 6, 5, 0, 37};
static const float light[4] = {0.0f, 0.0f, -1.0f, 0.0f};

/* A point of the picture as the chip reads XO_CHIP_FORMAT_BGRA: blue, green, red, alpha. */
static u32 point(u32 red, u32 green, u32 blue) { return blue << 24 | green << 16 | red << 8 | 0xffu; }

/* What every face carries: four coloured quarters in a white frame, a darker cross. */
static void picture(u32 *pixels) {
    for (u32 y = 0; y < SIDE; ++y)
        for (u32 x = 0; x < SIDE; ++x) {
            u32 c = y < SIDE / 2u ? (x < SIDE / 2u ? point(0xc8, 0x40, 0x2c) : point(0x2c, 0x9c, 0x50))
                                  : (x < SIDE / 2u ? point(0x2c, 0x58, 0xc8) : point(0xd8, 0xa8, 0x24));
            if (x < 4u || y < 4u || x >= SIDE - 4u || y >= SIDE - 4u) c = point(0xff, 0xff, 0xff);
            if (x == SIDE / 2u || y == SIDE / 2u) c = point(0x10, 0x18, 0x20);
            pixels[y * SIDE + x] = c;
        }
}

/* What the chip reads leaves the processor's cache for memory first (a user's instruction). */
static void to_memory(const void *at, u32 bytes) {
#if defined(__powerpc__)
    for (u32 p = (u32)at & ~127u; p < (u32)at + bytes; p += 128u) __asm__ volatile("dcbst 0, %0" : : "r"(p) : "memory");
    __asm__ volatile("sync" : : : "memory");
#else
    (void)at;
    (void)bytes;
#endif
}

static float stick(u32 raw) {
    int value = (short)(unsigned short)raw;
    if (value > -8000 && value < 8000) return 0.0f;
    return (float)value / 32768.0f;
}

static float wrapped(float degrees) {
    while (degrees >= 360.0f) degrees -= 360.0f;
    while (degrees < 0.0f) degrees += 360.0f;
    return degrees;
}

static u32 bits(float f) {
    u32 b;
    __builtin_memcpy(&b, &f, sizeof(b));
    return b;
}

static u32 list[64];
static u32 used;

static void order(u32 op, u32 count) { list[used++] = op << 24 | count; }
static void word(u32 w) { list[used++] = w; }

static void say(const struct xo_api *api, const char *what, u32 value) {
    api->color(XO_COLOR_AMBER);
    api->puts(what);
    api->put_dec(value);
    api->puts("\n");
}

static u32 run(const struct xo_api *api) {
    struct xo_pad_state pad;
    g3d_m44 projection;
    g3d_m43 model;
    float pose[32], turn_x = 25.0f, turn_y = 35.0f;
    u32 held = 0xffffffffu, alone = 1, frames = 0, refused = 0;

    /* The program's memory: the picture on a page of the chip, then the corners. */
    u8 *memory = api->memory_take(0x20000u);
    u32 *pixels = (u32 *)memory;
    float *corners = (float *)(memory + 0x10000u);
    if (!memory || !api->chip_start(0x1e5aa8u)) {
        api->gfx_end();
        api->clear();
        api->color(XO_COLOR_TITLE);
        api->puts("PUCE\n\n");
        api->color(XO_COLOR_AMBER);
        api->puts("LA PUCE N'EST PAS DISPONIBLE.\n");
        api->sleep_ms(3000);
        return 0;
    }
    picture(pixels);
    for (u32 i = 0; i < CORNERS; ++i)
        for (u32 k = 0; k < 12u; ++k) corners[i * 12u + k] = cube[cube_indices[i] * 12u + k];
    to_memory(pixels, SIDE * SIDE * 4u);
    to_memory(corners, CORNERS * CORNER_BYTES);

    u32 vs = api->chip_shader(puce_vs, sizeof(puce_vs), XO_CHIP_VERTEX_SHADER, cube_format, 5);
    u32 ps = api->chip_shader(puce_ps, sizeof(puce_ps), XO_CHIP_PIXEL_SHADER, 0, 0);
    g3d_perspective(projection, 45.0f, (float)api->width / (float)api->height, 1.0f, 200.0f);

    while (vs && ps) {
        u32 connected = api->pad(&pad);
        u32 buttons = connected ? pad.buttons : 0, pressed = buttons & ~held;
        held = buttons;
        if (pressed & XO_PAD_B) break;
        if (pressed & XO_PAD_A) alone = !alone;
        float across = connected ? stick(pad.lx) : 0.0f, up = connected ? stick(pad.ly) : 0.0f;
        if (across != 0.0f || up != 0.0f) {
            turn_y = wrapped(turn_y + across * 3.0f);
            turn_x = wrapped(turn_x - up * 3.0f);
        } else if (alone) {
            turn_y = wrapped(turn_y + 0.6f);
            turn_x = wrapped(turn_x + 0.2f);
        }
        g3d_identity(model);
        g3d_translate(model, 0.0f, 0.0f, -3.0f);
        g3d_rotate(model, turn_x, 1.0f, 0.0f, 0.0f);
        g3d_rotate(model, turn_y, 0.0f, 1.0f, 0.0f);
        g3d_pose(pose, projection, model);

        used = 0;
        order(XO_CHIP_TEXTURE, 7);
        word(0); word((u32)pixels); word(SIDE); word(SIDE); word(SIDE); word(XO_CHIP_FORMAT_BGRA); word(XO_CHIP_SMOOTH);
        order(XO_CHIP_STREAM, 2);
        word((u32)corners); word(CORNERS * CORNER_BYTES);
        order(XO_CHIP_SHADERS, 2);
        word(vs); word(ps);
        order(XO_CHIP_VS_CONSTANTS, 2u + 32u);          /* The example's two matrices: c0 to c7. */
        word(0); word(8);
        for (u32 i = 0; i < 32u; ++i) word(bits(pose[i]));
        order(XO_CHIP_PS_CONSTANTS, 2u + 4u);           /* Its light: c0. */
        word(0); word(1);
        for (u32 i = 0; i < 4u; ++i) word(bits(light[i]));
        order(XO_CHIP_DRAW, 3);
        word(4); word(0); word(CORNERS / 3u);           /* libxenon's XE_PRIMTYPE_TRIANGLELIST. */
        order(XO_CHIP_SHOW, 1);
        word(BACK);
        to_memory(list, used * 4u);
        refused = api->chip_run(list, used);
        if (refused) break;
        frames++;
    }
    api->chip_end();
    api->gfx_end();
    api->clear();
    api->color(XO_COLOR_TITLE);
    api->puts("PUCE\n\n");
    if (!vs || !ps) {
        api->color(XO_COLOR_AMBER);
        api->puts(!vs ? "PROGRAMME DE SOMMETS REFUSE (VOIR LE JOURNAL).\n" : "PROGRAMME DE POINTS REFUSE (VOIR LE JOURNAL).\n");
    }
    if (refused) {
        say(api, "LISTE REFUSEE, RAISON ", refused & 0xffffu);
        say(api, "A L'ORDRE DU MOT ", refused >> 16);
    }
    api->color(XO_COLOR_WHITE);
    api->puts("IMAGES MONTREES : ");
    api->put_dec(frames);
    api->puts("\n");
    api->sleep_ms(refused || !vs || !ps ? 6000 : 1500);
    return frames;
}

XO_APP(run);

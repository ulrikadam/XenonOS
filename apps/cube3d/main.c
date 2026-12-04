/* CUBE3D.XOA: a cube drawn by the console's graphics chip, turned with the
 * left stick. The first program to use the 3D services of XenonOS
 * (include/xo_app.h, version 7).
 *
 *   left stick : turn the cube
 *   A          : let it turn by itself, or stop it
 *   B          : leave
 *
 * What the faces carry is drawn here with the ordinary 2D services: while
 * 3D is on, that picture is not shown, the chip lays it on the triangles.
 * The cube itself (corners, normals, places in the picture) is the one of
 * libxenon's cube example, which is under a BSD licence. The program's
 * result is the number of images it showed.
 */
#define XO_APP_NEEDS 7                   /* 3D. */
#define XO_APP_FLOAT 1
#include "xo_app.h"
#include "g3d_math.h"

#ifndef __powerpc__
int _fltused = 0;                       /* The PC's linker asks for it wherever floating point is used. */
#endif

#define C_BACK 0x1e5aa8u

static const float cube[24 * 12] = {
    /*      place            |          normal           |         unused            | unused |  in the picture */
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
static const unsigned short cube_indices[36] = {
    0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7, 8, 9, 10, 8, 10, 11,
    12, 13, 14, 12, 14, 15, 16, 17, 18, 16, 18, 19, 20, 21, 22, 20, 22, 23,
};
static const float light[4] = {0.0f, 0.0f, -1.0f, 0.0f};

/* What every face carries: four coloured quarters in a white frame, and a
 * name, so that one sees which way up a face is. */
static void picture(const struct xo_api *api) {
    u32 w = api->width, h = api->height;
    u32 scale = w >= 1000u ? 8u : 4u, letters = 7u * 6u * scale;
    api->gfx_fill(0, 0, w, h, 0xffffffu);
    api->gfx_fill(32, 32, w / 2u - 32u, h / 2u - 32u, 0xc8402cu);
    api->gfx_fill(w / 2u, 32, w / 2u - 32u, h / 2u - 32u, 0x2c9c50u);
    api->gfx_fill(32, h / 2u, w / 2u - 32u, h / 2u - 32u, 0x2c58c8u);
    api->gfx_fill(w / 2u, h / 2u, w / 2u - 32u, h / 2u - 32u, 0xd8a824u);
    if (w > letters) api->gfx_text((w - letters) / 2u, h / 2u - 9u * scale / 2u, scale, 0xffffffu, 0x101820u, "XENONOS");
}

/* The stick as a number from -1 to 1, nothing near its rest. */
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

static u32 without_3d(const struct xo_api *api) {
    struct xo_pad_state pad;
    u32 held = 0xffffffffu;
    api->gfx_end();
    api->clear();
    api->color(XO_COLOR_TITLE);
    api->puts("CUBE3D\n\n");
    api->color(XO_COLOR_AMBER);
    api->puts("LA 3D N'EST PAS DISPONIBLE.\n");
    api->color(XO_COLOR_GREY);
    api->puts("\nB : RETOUR\n");
    for (;;) {
        u32 buttons = api->pad(&pad) ? pad.buttons : 0;
        if (buttons & ~held & XO_PAD_B) return 0;
        held = buttons;
        api->sleep_ms(20);
    }
}

static u32 run(const struct xo_api *api) {
    struct xo_pad_state pad;
    g3d_m44 projection;
    g3d_m43 model;
    float pose[32], turn_x = 25.0f, turn_y = 35.0f;
    u32 held = 0xffffffffu, alone = 1, frames = 0;      /* The A that started the program is still held. */

    if (!api->g3d_start(C_BACK)) return without_3d(api);
    picture(api);
    u32 mesh = api->g3d_mesh(cube, 24, cube_indices, 36);
    g3d_perspective(projection, 45.0f, (float)api->width / (float)api->height, 1.0f, 200.0f);

    while (mesh) {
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
        if (!api->g3d_draw(mesh, pose, light) || !api->g3d_show()) break;
        frames++;
    }
    api->g3d_end();
    api->gfx_end();
    return frames;
}

XO_APP(run);

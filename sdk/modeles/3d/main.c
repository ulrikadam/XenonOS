/* NOM.XOA: a turning cube drawn by the graphics chip, from "python xoa.py new NOM --modele 3d" (the guide:
 * README.md or LISEZMOI.md beside xoa.py; the 3D services: section 5 there). Its faces are the picture drawn
 * first with the gfx_ services. The left stick turns it, A lets it turn alone, B leaves.
 *
 * What it shows: the 3D services (g3d_start, g3d_mesh, g3d_draw, g3d_show), the matrices of g3d_math.h,
 * floating point (XO_APP_FLOAT), and libxo for the pad.
 * Try it on the PC first: python xoa.py run NOM */
#define XO_APP_NEEDS 7                          /* 3D. */
#define XO_APP_FLOAT 1                          /* The processor's floating point. */
#include "xo.h"
#include "g3d_math.h"

#ifndef __powerpc__
int _fltused = 0;                               /* The PC's linker asks for it wherever floating point is used. */
#endif

#define BACKGROUND 0x1e5aa8u

/* 24 corners, 12 numbers each: place (x, y, z), normal, two unused groups, and where it is in the picture. */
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

/* The picture the faces show: what gfx_fill and gfx_text draw after g3d_start. */
static void picture(void) {
    u32 w = xo->width, h = xo->height, scale = w >= 1000u ? 8u : 4u;
    xo->gfx_fill(0, 0, w, h, 0xffffffu);
    xo->gfx_fill(32, 32, w / 2u - 32u, h / 2u - 32u, 0xc8402cu);
    xo->gfx_fill(w / 2u, 32, w / 2u - 32u, h / 2u - 32u, 0x2c9c50u);
    xo->gfx_fill(32, h / 2u, w / 2u - 32u, h / 2u - 32u, 0x2c58c8u);
    xo->gfx_fill(w / 2u, h / 2u, w / 2u - 32u, h / 2u - 32u, 0xd8a824u);
    xo->gfx_text(w / 2u - 3u * 6u * scale / 2u, h / 2u - 9u * scale / 2u, scale, 0xffffffu, 0x101820u, "NOM");
}

static u32 run(const struct xo_api *api) {
    g3d_m44 projection;
    g3d_m43 model;
    float pose[32], turn_x = 25.0f, turn_y = 35.0f;
    u32 alone = 1, frames = 0;
    xo_begin(api);
    if (!api->g3d_start(BACKGROUND)) {
        xo_printf("LA 3D N'EST PAS DISPONIBLE ICI.\n");
        api->sleep_ms(3000);
        return 0;
    }
    picture();
    u32 mesh = api->g3d_mesh(cube, 24, cube_indices, 36);
    g3d_perspective(projection, 45.0f, (float)api->width / (float)api->height, 1.0f, 200.0f);
    while (mesh) {
        xo_pad_update();
        if (xo_pressed(XO_PAD_B)) break;
        if (xo_pressed(XO_PAD_A)) alone = !alone;
        int across = xo_stick_x(), up = xo_stick_y();
        if (across || up) {
            turn_y += (float)across * 0.03f;
            turn_x += (float)up * 0.03f;
        } else if (alone) {
            turn_y += 0.6f;
            turn_x += 0.2f;
        }
        g3d_identity(model);
        g3d_translate(model, 0.0f, 0.0f, -3.0f);
        g3d_rotate(model, turn_x, 1.0f, 0.0f, 0.0f);
        g3d_rotate(model, turn_y, 0.0f, 1.0f, 0.0f);
        g3d_pose(pose, projection, model);
        if (!api->g3d_draw(mesh, pose, light) || !api->g3d_show()) break;    /* g3d_show waits for the screen. */
        ++frames;
    }
    api->g3d_end();
    api->gfx_end();
    return frames;
}

XO_APP(run);

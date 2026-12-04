#ifndef XENONOS_G3D_MATH_H
#define XENONOS_G3D_MATH_H
/* Matrices for the 3D services of XenonOS (include/xo_app.h, version 7).
 *
 * The arithmetic is that of libxenon's cube example (engine.c and xee.c in
 * devkitxenon/examples/xenon/graphics/cube, under a BSD licence): a pose
 * built here is the one that example would load, which is what the two
 * shader programs of the kernel expect. tests/test_app.py compares the two.
 * Sines and square roots are computed here: a program has no library.
 *
 * For a program built with the processor's floating point
 * ("#define XO_APP_FLOAT 1" before xo_app.h). Angles are in degrees, as in
 * the example.
 */
typedef float g3d_m43[3][4];            /* Three rows: a turn, and a move in the last column. */
typedef float g3d_m44[4][4];

#define G3D_PI 3.14159265358979323846

/* Sine, to better than a float can tell. */
static double g3d_sin(double x) {
    const double turn = 2.0 * G3D_PI;
    int turns = (int)(x / turn);
    x -= turn * (double)turns;                          /* Now between minus one turn and one turn. */
    if (x > G3D_PI) x -= turn;
    if (x < -G3D_PI) x += turn;
    if (x > G3D_PI / 2.0) x = G3D_PI - x;               /* Now between minus a quarter turn and a quarter turn. */
    if (x < -G3D_PI / 2.0) x = -G3D_PI - x;
    double square = x * x, term = x, sum = x;
    for (int n = 1; n <= 9; ++n) {
        term = -term * square / (double)((2 * n) * (2 * n + 1));
        sum += term;
    }
    return sum;
}

static double g3d_cos(double x) { return g3d_sin(x + G3D_PI / 2.0); }

static float g3d_sqrt(float value) {
    if (!(value > 0.0f)) return 0.0f;
    double x = value, guess = x > 1.0 ? x : 1.0;
    for (int i = 0; i < 60; ++i) guess = 0.5 * (guess + x / guess);
    return (float)guess;
}

static void g3d_identity(g3d_m43 m) {
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 4; ++j) m[i][j] = i == j ? 1.0f : 0.0f;
}

/* The example's multiply_matrix, with its FIX. */
static void g3d_multiply(g3d_m43 d, g3d_m43 a, g3d_m43 b) {
    for (int i = 0; i < 3; ++i) {
        float ai0 = a[i][0], ai1 = a[i][1], ai2 = a[i][2], ai3 = a[i][3];
        d[i][0] = ai0 * b[0][0] + ai1 * b[1][0] + ai2 * b[2][0];
        d[i][1] = ai0 * b[0][1] + ai1 * b[1][1] + ai2 * b[2][1];
        d[i][2] = ai0 * b[0][2] + ai1 * b[1][2] + ai2 * b[2][2];
        d[i][3] = ai0 * b[0][3] + ai1 * b[1][3] + ai2 * b[2][3] + ai3;
        for (int j = 0; j < 4; ++j)
            if (d[i][j] < 1e-16f && d[i][j] > -1e-16f) d[i][j] = 0.0f;
    }
}

/* The example's glTranslate. */
static void g3d_translate(g3d_m43 m, float x, float y, float z) {
    m[0][3] += m[0][0] * x + m[0][1] * y + m[0][2] * z;
    m[1][3] += m[1][0] * x + m[1][1] * y + m[1][2] * z;
    m[2][3] += m[2][0] * x + m[2][1] * y + m[2][2] * z;
}

/* The example's glRotate: `degrees` around the line (x, y, z). */
static void g3d_rotate(g3d_m43 matrix, float degrees, float x, float y, float z) {
    float xx, yy, zz, xy, yz, zx, xs, ys, zs, one_c, s, c;
    int optimized = 0;
    g3d_m43 m;

    s = (float)g3d_sin((double)degrees * G3D_PI / 180.0);
    c = (float)g3d_cos((double)degrees * G3D_PI / 180.0);

    g3d_identity(m);
    if (x == 0.0f) {
        if (y == 0.0f) {
            if (z != 0.0f) {
                optimized = 1;
                m[0][0] = c;
                m[1][1] = c;
                if (z < 0.0f) {
                    m[0][1] = s;
                    m[1][0] = -s;
                } else {
                    m[0][1] = -s;
                    m[1][0] = s;
                }
            }
        } else if (z == 0.0f) {
            optimized = 1;
            m[0][0] = c;
            m[2][2] = c;
            if (y < 0.0f) {
                m[0][2] = -s;
                m[2][0] = s;
            } else {
                m[0][2] = s;
                m[2][0] = -s;
            }
        }
    } else if (y == 0.0f) {
        if (z == 0.0f) {
            optimized = 1;
            m[1][1] = c;
            m[2][2] = c;
            if (x < 0.0f) {
                m[1][2] = s;
                m[2][1] = -s;
            } else {
                m[1][2] = -s;
                m[2][1] = s;
            }
        }
    }

    if (!optimized) {
        const float mag = g3d_sqrt(x * x + y * y + z * z);
        if (mag <= 1.0e-4f) return;

        x /= mag; y /= mag; z /= mag;
        xx = x * x;
        yy = y * y;
        zz = z * z;
        xy = x * y;
        yz = y * z;
        zx = z * x;
        xs = x * s;
        ys = y * s;
        zs = z * s;

        one_c = 1.0f - c;

        m[0][0] = one_c * xx + c;
        m[0][1] = one_c * xy - zs;
        m[0][2] = one_c * zx + ys;

        m[1][0] = one_c * xy + zs;
        m[1][1] = one_c * yy + c;
        m[1][2] = one_c * yz - xs;

        m[2][0] = one_c * zx - ys;
        m[2][1] = one_c * yz + xs;
        m[2][2] = one_c * zz + c;
    }

    g3d_multiply(matrix, matrix, m);
}

/* The example's M_BuildPersp, with its names: it is called there with
 * f = 1 and n = 200. `fovy` is in degrees here. */
static void g3d_perspective(g3d_m44 m, float fovy, float aspect, float f, float n) {
    double half = (double)fovy * G3D_PI / 360.0;
    float cot = (float)(g3d_cos(half) / g3d_sin(half));
    float tmp = 1.0f / (f - n);
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) m[i][j] = 0.0f;
    m[0][0] = cot / aspect;
    m[1][1] = cot;
    m[2][2] = -n * tmp;
    m[2][3] = 1.0f;
    m[3][2] = -(f * n) * tmp;
}

/* What the example's M_LoadMV and M_LoadMW load, one after the other: the
 * thirty-two numbers g3d_draw takes. */
static void g3d_pose(float pose[32], g3d_m44 projection, g3d_m43 model) {
    g3d_m44 world;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) world[i][j] = i < 3 ? model[i][j] : (j == 3 ? 1.0f : 0.0f);
    for (int i = 0; i < 4; ++i) {
        float ai0 = projection[i][0], ai1 = projection[i][1], ai2 = projection[i][2], ai3 = projection[i][3];
        pose[4 * i + 0] = ai0 * world[0][0] + ai1 * world[1][0] + ai2 * world[2][0] + ai3 * world[3][0];
        pose[4 * i + 1] = ai0 * world[0][1] + ai1 * world[1][1] + ai2 * world[2][1] + ai3 * world[3][1];
        pose[4 * i + 2] = ai0 * world[0][2] + ai1 * world[1][2] + ai2 * world[2][2] + ai3 * world[3][2];
        pose[4 * i + 3] = -(ai0 * world[0][3] + ai1 * world[1][3] + ai2 * world[2][3] + ai3 * world[3][3]);
    }
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) pose[16 + 4 * i + j] = world[i][j];
}

#endif

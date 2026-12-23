/* The XenonOS SDK's PC simulator (V1.37.0, "python xoa.py run"): every service of xo_app.h, imitated on the PC
 * with its own C library, for a program compiled for the PC (its XO_APP() then defines xo_app_test_entry).
 * xoa.py shows the screen in a window and gives the keyboard, the mouse and a pad (sim.py).
 *
 * What differs from the console is said in the guide (README.md, LISEZMOI.md): the PC's processor (64-bit
 * pointers, little-endian), the 3D drawn by the PC's processor, the sound written to a WAV file. */
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#define EXPORT __declspec(dllexport)
#else
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#define EXPORT __attribute__((visibility("default")))
#endif
#include <math.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "xo_app.h"

u32 xo_app_test_entry(const struct xo_api *api);    /* The program's, from its XO_APP(). */
extern const u8 xo_font[224][8];                    /* libxo's tables: the kernel's letters. */

#define TEXT_COLS 64u                           /* The console's text screen in 720p: cells of 18 x 27 points. */
#define TEXT_ROWS 23u
#define TEXT_SCALE 3u
#define MEMORY_MOST (192u << 20)
#define MESHES 64u
#define DRAWS 256u
#define NOTES_RATE 48000u

static const u32 palette[6] = {0xffffffu, 0x4bc9e5u, 0x80d980u, 0xff5050u, 0xffb040u, 0x90a0b0u};
enum { TEXT, GFX, G3D };

static struct xo_api api;
static char folder[1024], out[1024], name[16], document[1024];
static u32 width = 1280, height = 720, mode = TEXT, frames, finished, result, stopping;
static u32 *screen, *back, *work;               /* What is shown; what gfx_ draws (also the 3D's picture); a
                                                 * screen being made, copied whole onto `screen` when done. */
static u8 text[TEXT_ROWS][TEXT_COLS], attr[TEXT_ROWS][TEXT_COLS];
static u32 row, col, color, text_dirty = 1;
static struct xo_pad_state pad;
static struct xo_app_mouse mouse;
static u32 mouse_there;
static jmp_buf escape;
static u32 memory_held;
static char report[4096];
static FILE *log_file;

#ifdef _WIN32
static DWORD program_thread;
static LARGE_INTEGER started, ticks;
static void sleep_for(u32 ms) { Sleep(ms); }
static u32 on_program_thread(void) { return GetCurrentThreadId() == program_thread; }
#else
static pthread_t program_thread;
static struct timeval started;
static void sleep_for(u32 ms) { usleep(ms * 1000u); }
static u32 on_program_thread(void) { return pthread_equal(pthread_self(), program_thread); }
#endif

static void note(const char *line) {
    if (strlen(report) + strlen(line) + 2u < sizeof(report)) {
        strcat(report, line);
        strcat(report, "\n");
    }
}

/* Every service starts here: when the window closed, the program is ended where it stands. */
static void turn(void) {
    if (stopping && on_program_thread()) longjmp(escape, 1);
}

/* ---- The text screen ---- */
static void draw_text_screen(void) {
    u32 left = (width - TEXT_COLS * 6u * TEXT_SCALE) / 2u, top = (height - (TEXT_ROWS + 1u) * 9u * TEXT_SCALE) / 2u;
    for (u32 i = 0; i < width * height; ++i) work[i] = 0x101828u;
    for (u32 r = 0; r < TEXT_ROWS; ++r)
        for (u32 c = 0; c < TEXT_COLS; ++c) {
            u32 ch = text[r][c];
            if (ch <= 32u) continue;
            const u8 *rows = xo_font[ch - 32u];
            for (u32 y = 0; y < 8u; ++y)
                for (u32 x = 0; x < 5u; ++x)
                    if (rows[y] & (16u >> x))
                        for (u32 dy = 0; dy < TEXT_SCALE; ++dy)
                            for (u32 dx = 0; dx < TEXT_SCALE; ++dx)
                                work[(top + r * 27u + (y + 1u) * TEXT_SCALE + dy) * width + left + c * 18u
                                       + x * TEXT_SCALE + dx] = palette[attr[r][c] % 6u];
        }
    memcpy(screen, work, width * height * 4u);
    ++frames;
}

/* What the console does at each pad, sleep_ms and uptime_ms: the screen is refreshed. */
static void refresh(void) {
    if (mode == TEXT && text_dirty) {
        text_dirty = 0;
        draw_text_screen();
    }
}

static void scroll(void) {
    memmove(text[0], text[1], (TEXT_ROWS - 1u) * TEXT_COLS);
    memmove(attr[0], attr[1], (TEXT_ROWS - 1u) * TEXT_COLS);
    memset(text[TEXT_ROWS - 1u], ' ', TEXT_COLS);
    row = TEXT_ROWS - 1u;
}

static void s_clear(void) {
    turn();
    memset(text, ' ', sizeof(text));
    memset(attr, 0, sizeof(attr));
    row = col = 0;
    text_dirty = 1;
}
static void s_locate(u32 r, u32 c) {
    turn();
    row = r < TEXT_ROWS ? r : TEXT_ROWS - 1u;
    col = c < TEXT_COLS ? c : TEXT_COLS - 1u;
}
static void s_color(u32 index) {
    turn();
    color = index < 6u ? index : 0u;
}
static void s_puts(const char *t) {
    turn();
    if (!t) return;
    if (strlen(t) > 4095u) note("ATTENTION : un texte de plus de 4095 caracteres (la console le refuse a un programme sans droits).");
    for (u32 i = 0; t[i]; ++i) {
        if (t[i] == '\n') {
            col = 0;
            if (++row >= TEXT_ROWS) scroll();
            continue;
        }
        if (col >= TEXT_COLS) {
            col = 0;
            if (++row >= TEXT_ROWS) scroll();
        }
        text[row][col] = (u8)t[i];
        attr[row][col] = (u8)color;
        ++col;
    }
    text_dirty = 1;
    if (log_file) fputs(t, log_file);
}
static void s_dec(u32 v) {
    char b[16];
    snprintf(b, sizeof(b), "%u", v);
    s_puts(b);
}
static void s_hex(u32 v) {
    char b[16];
    snprintf(b, sizeof(b), "%08X", v);
    s_puts(b);
}

/* ---- Time, the pad, files ---- */
static u32 s_uptime(void) {
    turn();
    refresh();
#ifdef _WIN32
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return (u32)((now.QuadPart - started.QuadPart) * 1000 / ticks.QuadPart);
#else
    struct timeval now;
    gettimeofday(&now, 0);
    return (u32)((now.tv_sec - started.tv_sec) * 1000 + (now.tv_usec - started.tv_usec) / 1000);
#endif
}
static void s_sleep(u32 ms) {
    turn();
    refresh();
    sleep_for(ms > 5000u ? 5000u : ms);
    turn();
}
static u32 s_pad(struct xo_pad_state *s) {
    turn();
    refresh();
    sleep_for(1);                               /* As the console's USB polling: never a busy loop. */
    if (s) *s = pad;
    return pad.connected;
}
static u32 s_player_pad(u32 player, struct xo_pad_state *s) {
    turn();
    if (player <= 1u) return s_pad(s);
    if (s) memset(s, 0, sizeof(*s));
    return 0;
}
/* V1.85.0 (version 21): no pad vibrates on the PC: 0, as for a player without a pad. */
static u32 s_pad_rumble(u32 player, u32 big, u32 small) {
    turn();
    (void)player; (void)big; (void)small;
    return 0;
}
/* V1.87.0 (version 22): no update is installed on the PC: the package is refused (0 / 1). */
static u32 s_update_begin(u32 bytes) {
    turn();
    (void)bytes;
    return 0;
}
static u32 s_update_part(u32 offset, const void *data, u32 bytes) {
    (void)offset; (void)data; (void)bytes;
    return 0;
}
static u32 s_update_check(char *version, u32 capacity, u32 *total) {
    if (version && capacity) version[0] = 0;
    if (total) *total = 0;
    return 0;
}
static u32 s_update_install(u32 *files) {
    if (files) *files = 0;
    return 1;
}
static u32 s_net_ask_open(void) { return 0; }    /* V1.87.2: no Internet in the simulator. */
static u32 s_mouse(struct xo_app_mouse *s) {
    turn();
    refresh();
    if (s) *s = mouse;
    mouse.wheel = 0;
    return mouse_there;
}

/* A file of the program's folder: its name alone, never a path. */
static FILE *open_file(const char *file, const char *how) {
    char path[1200];
    if (!file || !file[0] || strchr(file, '/') || strchr(file, '\\') || strstr(file, "..")) return 0;
    snprintf(path, sizeof(path), "%s/%s", folder, file);
    return fopen(path, how);
}

static u32 s_file_read(const char *file, u32 offset, void *to, u32 bytes) {
    turn();
    u32 n = (u32)strlen(file ? file : "");
    if (n >= 4u && !strcmp(file + n - 4u, ".SAV")) {
        note("ATTENTION : file_read d'un .SAV (la console le refuse : utiliser save_read).");
        return 0;
    }
    FILE *f = open_file(file, "rb");
    if (!f) {
        char line[200];
        snprintf(line, sizeof(line), "fichier absent : %.60s (il doit etre dans le dossier du programme)", file);
        note(line);
        return 0;
    }
    fseek(f, (long)offset, SEEK_SET);
    u32 got = (u32)fread(to, 1, bytes, f);
    fclose(f);
    return got;
}

/* ---- Pictures (BMP: 8, 24 or 32 bits, uncompressed) ---- */
static u32 le(const u8 *p, u32 n) {
    u32 v = 0;
    for (u32 i = 0; i < n; ++i) v |= (u32)p[i] << (8u * i);
    return v;
}
static u32 s_image(const char *file, u32 *pixels, u32 capacity, u32 *w, u32 *h) {
    turn();
    FILE *f = open_file(file, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    u8 *data = (u8 *)malloc((size_t)size + 4u);
    u32 ok = 0;
    if (data && fread(data, 1, (size_t)size, f) == (size_t)size && size > 54 && data[0] == 'B' && data[1] == 'M') {
        u32 start = le(data + 10, 4), header = le(data + 14, 4), bits = le(data + 28, 2), packed = le(data + 30, 4);
        int bw = (int)le(data + 18, 4), bh = (int)le(data + 22, 4);
        u32 down = bh > 0, ww = (u32)bw, hh = (u32)(bh < 0 ? -bh : bh);
        u32 stride = ((ww * bits + 31u) / 32u) * 4u;
        if ((bits == 8u || bits == 24u || bits == 32u) && (packed == 0u || packed == 3u) && bw > 0 && hh
            && (unsigned long long)ww * hh <= capacity && start + (unsigned long long)stride * hh <= (unsigned long long)size) {
            const u8 *colours = data + 14 + header;
            for (u32 y = 0; y < hh; ++y) {
                const u8 *line = data + start + (down ? hh - 1u - y : y) * stride;
                for (u32 x = 0; x < ww; ++x) {
                    const u8 *p = bits == 8u ? colours + 4u * line[x] : line + x * (bits / 8u);
                    pixels[y * ww + x] = (u32)p[2] << 16 | (u32)p[1] << 8 | p[0];
                }
            }
            *w = ww;
            *h = hh;
            ok = 1;
        }
    }
    free(data);
    fclose(f);
    return ok;
}

/* ---- Drawing ---- */
static void s_gfx_start(u32 rgb) {
    turn();
    if (mode == TEXT) mode = GFX;
    for (u32 i = 0; i < width * height; ++i) back[i] = rgb;
    if (mode == GFX) {
        memcpy(screen, back, width * height * 4u);
        ++frames;
    }
}
static void s_fill(u32 x, u32 y, u32 w, u32 h, u32 rgb) {
    turn();
    for (u32 j = y; j < y + h && j < height; ++j)
        for (u32 i = x; i < x + w && i < width; ++i) back[j * width + i] = rgb;
}
static void s_blit(u32 x, u32 y, u32 w, u32 h, const u32 *rgb) {
    turn();
    for (u32 j = 0; j < h && y + j < height; ++j)
        for (u32 i = 0; i < w && x + i < width; ++i) back[(y + j) * width + x + i] = rgb[j * w + i] & 0xffffffu;
}
static void s_gfx_text(u32 x, u32 y, u32 scale, u32 rgb, u32 background, const char *t) {
    turn();
    if (scale < 1u) scale = 1u;
    if (scale > 8u) scale = 8u;
    for (u32 i = 0; t && t[i]; ++i, x += 6u * scale) {
        u32 ch = (u8)t[i] < 32u ? '?' : (u8)t[i];
        for (u32 r = 0; r < 9u; ++r)
            for (u32 c = 0; c < 6u; ++c) {
                u32 on = r >= 1u && c < 5u && (xo_font[ch - 32u][r - 1u] & (16u >> c));
                s_fill(x + c * scale, y + r * scale, scale, scale, on ? rgb : background);
            }
    }
}
static void s_present(void) {
    turn();
    if (mode != GFX) return;
    memcpy(screen, back, width * height * 4u);
    ++frames;
}
static void s_gfx_end(void) {
    turn();
    mode = TEXT;
    text_dirty = 1;
}

/* film_show: a picture in the chip's tiles, put centred at the size asked, black around. */
static u32 s_film_show(const u32 *picture, u32 w, u32 h, u32 pitch, u32 shown_w, u32 shown_h) {
    turn();
    u32 sharp = shown_w & XO_FILM_SHARP;
    shown_w &= ~(XO_FILM_SHARP | XO_FILM_NOW);          /* V1.82.7: shown at once; here every picture is. */
    if (!picture || w < 16u || h < 16u || w > 1920u || h > 1088u || pitch < w || pitch % 32u || !shown_w || !shown_h
        || shown_w > width || shown_h > height || ((size_t)picture & 4095u))
        return 0;
    (void)sharp;                                /* Each point repeated or smoothed: the PC repeats them. */
    u32 left = (width - shown_w) / 2u, top = (height - shown_h) / 2u;
    for (u32 i = 0; i < width * height; ++i) work[i] = 0;
    for (u32 y = 0; y < shown_h; ++y) {
        u32 py = y * h / shown_h, base = (py / 32u) * pitch * 32u, yl = (py & 1u) * 4u + ((py & 31u) / 2u) * 64u,
            flip = (py & 8u) * 4u;
        for (u32 x = 0; x < shown_w; ++x) {
            u32 px = x * w / shown_w;
            u32 word = picture[base + (px / 32u) * 1024u + (((px & 3u) + ((px & 31u) / 4u) * 8u + yl) ^ flip)];
            work[(top + y) * width + left + x] = word & 0xffffffu;     /* Blue, green, red, zero in memory. */
        }
    }
    memcpy(screen, work, width * height * 4u);
    ++frames;
    return 1;
}

/* ---- 3D, drawn by the PC's processor: triangles with depth, the light, the picture on their faces ---- */
static struct {
    float *vertices;
    unsigned short *indices;
    u32 count, index_count;
} meshes[MESHES];
static struct {
    u32 mesh;
    float pose[32], light[4];
} draws[DRAWS];
static u32 draw_count, background_3d;
static float *depth;

static u32 s_g3d_start(u32 rgb) {
    turn();
    mode = G3D;
    background_3d = rgb;
    draw_count = 0;
    if (!depth) depth = (float *)malloc(width * height * sizeof(float));
    return depth != 0;
}
static u32 s_mesh(const float *v, u32 count, const unsigned short *index, u32 index_count) {
    turn();
    for (u32 m = 1; m < MESHES; ++m)
        if (!meshes[m].vertices) {
            meshes[m].vertices = (float *)malloc(count * 12u * sizeof(float));
            meshes[m].indices = (unsigned short *)malloc(index_count * sizeof(unsigned short) + 2u);
            memcpy(meshes[m].vertices, v, count * 12u * sizeof(float));
            memcpy(meshes[m].indices, index, index_count * sizeof(unsigned short));
            meshes[m].count = count;
            meshes[m].index_count = index_count;
            return m;
        }
    return 0;
}
static u32 s_draw(u32 mesh, const float *pose, const float *light) {
    turn();
    if (mesh >= MESHES || !meshes[mesh].vertices || draw_count >= DRAWS) return 0;
    draws[draw_count].mesh = mesh;
    memcpy(draws[draw_count].pose, pose, sizeof(draws[0].pose));
    memcpy(draws[draw_count].light, light, sizeof(draws[0].light));
    ++draw_count;
    return 1;
}

struct corner {
    float sx, sy, inv_w, u, v, shade;
};

static void triangle(const struct corner *a, const struct corner *b, const struct corner *c) {
    float minx = fminf(a->sx, fminf(b->sx, c->sx)), maxx = fmaxf(a->sx, fmaxf(b->sx, c->sx));
    float miny = fminf(a->sy, fminf(b->sy, c->sy)), maxy = fmaxf(a->sy, fmaxf(b->sy, c->sy));
    float area = (b->sx - a->sx) * (c->sy - a->sy) - (c->sx - a->sx) * (b->sy - a->sy);
    if (fabsf(area) < 1e-6f) return;
    int x0 = (int)fmaxf(minx, 0.0f), x1 = (int)fminf(maxx, (float)width - 1.0f);
    int y0 = (int)fmaxf(miny, 0.0f), y1 = (int)fminf(maxy, (float)height - 1.0f);
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            float px = (float)x + 0.5f, py = (float)y + 0.5f;
            float wa = ((b->sx - px) * (c->sy - py) - (c->sx - px) * (b->sy - py)) / area;
            float wb = ((c->sx - px) * (a->sy - py) - (a->sx - px) * (c->sy - py)) / area;
            float wc = 1.0f - wa - wb;
            if (wa < 0 || wb < 0 || wc < 0) continue;
            float iw = wa * a->inv_w + wb * b->inv_w + wc * c->inv_w;   /* Nearer: larger. */
            u32 at = (u32)y * width + (u32)x;
            if (iw <= depth[at]) continue;
            depth[at] = iw;
            float u = (wa * a->u * a->inv_w + wb * b->u * b->inv_w + wc * c->u * c->inv_w) / iw;
            float v = (wa * a->v * a->inv_w + wb * b->v * b->inv_w + wc * c->v * c->inv_w) / iw;
            float shade = wa * a->shade + wb * b->shade + wc * c->shade;
            u -= floorf(u);
            v -= floorf(v);
            u32 t = back[(u32)(v * (float)(height - 1u)) * width + (u32)(u * (float)(width - 1u))];
            u32 r = (u32)((float)((t >> 16) & 255u) * shade), g = (u32)((float)((t >> 8) & 255u) * shade),
                bl = (u32)((float)(t & 255u) * shade);
            work[at] = (r > 255u ? 255u : r) << 16 | (g > 255u ? 255u : g) << 8 | (bl > 255u ? 255u : bl);
        }
}

static u32 s_show(void) {
    turn();
    if (mode != G3D) return 0;
    for (u32 i = 0; i < width * height; ++i) {
        work[i] = background_3d;
        depth[i] = 0.0f;
    }
    for (u32 d = 0; d < draw_count; ++d) {
        const float *p = draws[d].pose, *world = p + 16;     /* pose[16..31]: the object's place (g3d_math.h). */
        /* The perspective's two scales, from what the pose holds of it (projection x world). */
        float sx = 1.0f, sy = 1.0f;
        for (u32 k = 0; k < 3u; ++k)
            if (fabsf(world[k]) > 1e-3f) { sx = p[k] / world[k]; break; }
        for (u32 k = 0; k < 3u; ++k)
            if (fabsf(world[4u + k]) > 1e-3f) { sy = p[4u + k] / world[4u + k]; break; }
        const float *light = draws[d].light;
        struct corner *c = (struct corner *)malloc(meshes[draws[d].mesh].count * sizeof(struct corner));
        if (!c) continue;
        for (u32 i = 0; i < meshes[draws[d].mesh].count; ++i) {
            const float *v = meshes[draws[d].mesh].vertices + 12u * i;
            float ex = world[0] * v[0] + world[1] * v[1] + world[2] * v[2] + world[3];
            float ey = world[4] * v[0] + world[5] * v[1] + world[6] * v[2] + world[7];
            float ez = world[8] * v[0] + world[9] * v[1] + world[10] * v[2] + world[11];
            float nx = world[0] * v[3] + world[1] * v[4] + world[2] * v[5];
            float ny = world[4] * v[3] + world[5] * v[4] + world[6] * v[5];
            float nz = world[8] * v[3] + world[9] * v[4] + world[10] * v[5];
            float facing = -(nx * light[0] + ny * light[1] + nz * light[2]);
            float w = -ez < 0.05f ? 0.05f : -ez;
            c[i].sx = ((ex * sx / w) * 0.5f + 0.5f) * (float)width;
            c[i].sy = (0.5f - (ey * sy / w) * 0.5f) * (float)height;
            c[i].inv_w = 1.0f / w;
            c[i].u = v[10];
            c[i].v = v[11];
            c[i].shade = 0.35f + 0.65f * (facing > 0 ? facing : 0.0f);
        }
        const unsigned short *index = meshes[draws[d].mesh].indices;
        for (u32 t = 0; t + 2u < meshes[draws[d].mesh].index_count; t += 3u)
            triangle(&c[index[t]], &c[index[t + 1u]], &c[index[t + 2u]]);
        free(c);
    }
    draw_count = 0;
    memcpy(screen, work, width * height * 4u);
    ++frames;
    sleep_for(16);                              /* The console's g3d_show waits for the screen. */
    return 1;
}
static void s_g3d_end(void) {
    turn();
    mode = GFX;
    memcpy(screen, back, width * height * 4u);
    ++frames;
}

/* ---- Sound: written to NAME-son.wav (48 000 frames a second, stereo) ---- */
static short *sound;
static u32 sound_frames, sound_room, notes;

static void sound_add(short left, short right) {
    if (sound_frames >= sound_room) {
        u32 more = sound_room ? sound_room * 2u : NOTES_RATE * 4u;
        short *bigger = (short *)realloc(sound, (size_t)more * 4u);
        if (!bigger) return;
        sound = bigger;
        sound_room = more;
    }
    sound[2u * sound_frames] = left;
    sound[2u * sound_frames + 1u] = right;
    ++sound_frames;
}
static void s_note(u32 hz, u32 ms, u32 volume) {
    turn();
    ++notes;
    u32 count = NOTES_RATE * (ms > 5000u ? 5000u : ms) / 1000u, period = hz ? NOTES_RATE / hz : 0u;
    short level = (short)(volume > 100u ? 8000 : volume * 80u);
    for (u32 i = 0; i < count; ++i) {
        short v = period ? ((i % period) < period / 2u ? level : (short)-level) : 0;
        sound_add(v, v);
    }
}
static void s_quiet(void) { turn(); }
static u32 s_pcm(const short *samples, u32 count, u32 rate, u32 channels) {
    turn();
    if (!count) return 1;
    if (!samples || rate < XO_PCM_RATE_LEAST || rate > XO_PCM_RATE_MOST || channels < 1u || channels > 2u) return 0;
    if (count > XO_PCM_MOST) count = XO_PCM_MOST;
    u32 out_frames = (u32)((unsigned long long)count * NOTES_RATE / rate);
    for (u32 i = 0; i < out_frames; ++i) {
        u32 at = (u32)((unsigned long long)i * rate / NOTES_RATE);
        sound_add(samples[at * channels], samples[at * channels + channels - 1u]);
    }
    return count;
}
static u32 s_waiting(void) {
    turn();
    return 0;
}
static void write_sound(void) {
    char path[1200];
    if (!sound_frames) return;
    snprintf(path, sizeof(path), "%s/%s-son.wav", out, name);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    u32 bytes = sound_frames * 4u, v;
    fwrite("RIFF", 1, 4, f);
    v = 36u + bytes;
    fwrite(&v, 4, 1, f);
    fwrite("WAVEfmt ", 1, 8, f);
    u32 fmt[4] = {16u, 1u | 2u << 16, NOTES_RATE, NOTES_RATE * 4u};
    fwrite(fmt, 4, 4, f);
    u32 align = 4u | 16u << 16;
    fwrite(&align, 4, 1, f);
    fwrite("data", 1, 4, f);
    fwrite(&bytes, 4, 1, f);
    fwrite(sound, 4, sound_frames, f);
    fclose(f);
    char line[1400];
    snprintf(line, sizeof(line), "son : %u notes, %.1f s ecrits dans %s", notes, sound_frames / (double)NOTES_RATE, path);
    note(line);
}

/* ---- The save, memory ---- */
static u32 s_save_read(void *to, u32 capacity) {
    turn();
    char path[1200];
    snprintf(path, sizeof(path), "%s/%s-simulateur.sav", out, name);
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    u32 got = (u32)fread(to, 1, capacity < 496u ? capacity : 496u, f);
    fclose(f);
    return got;
}
static u32 s_save_write(const void *data, u32 bytes) {
    turn();
    char path[1200];
    if (bytes > 496u) return 0;
    snprintf(path, sizeof(path), "%s/%s-simulateur.sav", out, name);
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    fwrite(data, 1, bytes, f);
    fclose(f);
    return 1;
}
static void *s_take(u32 bytes) {
    turn();
    u32 size = (bytes + 65535u) & ~65535u;
    if (!bytes || size > MEMORY_MOST - memory_held) return 0;
#ifdef _WIN32
    void *p = _aligned_malloc(size, 65536);
#else
    void *p = 0;
    if (posix_memalign(&p, 65536, size)) p = 0;
#endif
    if (p) {
        memset(p, 0, size);
        memory_held += size;
    }
    return p;
}
static void s_give(void *base) {
    turn();
    if (!base) return;
#ifdef _WIN32
    _aligned_free(base);
#else
    free(base);
#endif
}

/* ---- Tasks: the PC's threads ---- */
struct task {
    u32 (*work)(void *);
    void *argument;
    volatile u32 done;
    u32 result;
#ifdef _WIN32
    HANDLE thread;
#else
    pthread_t thread;
#endif
};
static struct task tasks[4];
#ifdef _WIN32
static DWORD WINAPI task_body(LPVOID t) {
#else
static void *task_body(void *t) {
#endif
    struct task *k = (struct task *)t;
    k->result = k->work(k->argument);
    k->done = 1;
    return 0;
}
static u32 s_task_start(u32 (*work)(void *), void *argument) {
    turn();
    for (u32 i = 1; i < 4u; ++i)
        if (!tasks[i].work || tasks[i].done == 2u) {
            tasks[i].work = work;
            tasks[i].argument = argument;
            tasks[i].done = 0;
#ifdef _WIN32
            tasks[i].thread = CreateThread(0, 0, task_body, &tasks[i], 0, 0);
            if (!tasks[i].thread) return 0;
#else
            if (pthread_create(&tasks[i].thread, 0, task_body, &tasks[i])) return 0;
#endif
            return i;
        }
    return 0;
}
static u32 s_task_done(u32 t) { return t >= 1u && t < 4u && tasks[t].done; }
static u32 s_task_wait(u32 t) {
    if (t < 1u || t >= 4u || !tasks[t].work) return 0;
    while (!tasks[t].done) sleep_for(1);
#ifdef _WIN32
    WaitForSingleObject(tasks[t].thread, INFINITE);
    CloseHandle(tasks[t].thread);
#else
    pthread_join(tasks[t].thread, 0);
#endif
    tasks[t].done = 2;
    return tasks[t].result;
}

/* ---- The document, orders ---- */
static u32 s_doc_name(char *to, u32 capacity) {
    turn();
    const char *n = document[0] ? (strrchr(document, '/') ? strrchr(document, '/') + 1 : document) : "";
    if (to && capacity) snprintf(to, capacity, "%s", n);
    if (!document[0]) return 0;
    FILE *f = fopen(document, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    u32 size = (u32)ftell(f);
    fclose(f);
    return size;
}
static u32 s_doc_read(u32 offset, void *to, u32 bytes) {
    turn();
    if (!document[0]) return 0;
    FILE *f = fopen(document, "rb");
    if (!f) return 0;
    fseek(f, (long)offset, SEEK_SET);
    u32 got = (u32)fread(to, 1, bytes, f);
    fclose(f);
    return got;
}
/* V1.40.0: version 17, a document of 4 GiB or more (its size's two words, a piece from (low, high)). */
#ifdef _WIN32
#define S_SEEK _fseeki64
#define S_TELL _ftelli64
#else
#define S_SEEK fseeko
#define S_TELL ftello
#endif
static u32 s_doc_size_far(u32 *high) {
    turn();
    unsigned long long size = 0;
    FILE *f = document[0] ? fopen(document, "rb") : 0;
    if (f) {
        S_SEEK(f, 0, SEEK_END);
        size = (unsigned long long)S_TELL(f);
        fclose(f);
    }
    if (high) *high = (u32)(size >> 32);
    return (u32)size;
}
static u32 s_doc_read_far(u32 low, u32 high, void *to, u32 bytes) {
    turn();
    FILE *f = document[0] ? fopen(document, "rb") : 0;
    if (!f) return 0;
    S_SEEK(f, (long long)(((unsigned long long)high << 32) | low), SEEK_SET);
    u32 got = (u32)fread(to, 1, bytes, f);
    fclose(f);
    return got;
}
static u32 s_orders(void) {
    turn();
    return 0;
}
static u32 s_doc_next(int step, char *n, u32 capacity, u32 *where) {
    turn();
    (void)step;
    (void)n;
    (void)capacity;
    if (where) *where = 0;
    return 0;
}

/* ---- The Internet: the PC's own connections ---- */
#ifdef _WIN32
typedef SOCKET sock_t;
#define NO_SOCKET INVALID_SOCKET
#define CLOSE closesocket
#else
typedef int sock_t;
#define NO_SOCKET (-1)
#define CLOSE close
#endif
static struct {
    sock_t s;
    u32 state;
} links[5];

static u32 s_net_open(const char *host, u32 port) {
    turn();
    for (u32 i = 1; i < 5u; ++i) {
        if (links[i].state) continue;
        char service[8];
        struct addrinfo hints, *found = 0;
        memset(&hints, 0, sizeof(hints));
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        snprintf(service, sizeof(service), "%u", port);
        links[i].state = XO_NET_NO_SUCH_NAME;
        if (getaddrinfo(host, service, &hints, &found) || !found) return i;
        links[i].s = socket(AF_INET, SOCK_STREAM, 0);
        links[i].state = XO_NET_REFUSED;
        if (links[i].s != NO_SOCKET && !connect(links[i].s, found->ai_addr, (int)found->ai_addrlen)) {
#ifdef _WIN32
            u_long yes = 1;
            ioctlsocket(links[i].s, FIONBIO, &yes);
#else
            fcntl(links[i].s, F_SETFL, fcntl(links[i].s, F_GETFL) | O_NONBLOCK);
#endif
            links[i].state = XO_NET_OPEN;
        }
        freeaddrinfo(found);
        return i;
    }
    return 0;
}
static u32 s_net_state(u32 c) {
    turn();
    return c && c < 5u ? links[c].state : XO_NET_NONE;
}
static u32 s_net_send(u32 c, const void *data, u32 bytes) {
    turn();
    if (!c || c >= 5u || links[c].state != XO_NET_OPEN) return 0;
    int n = send(links[c].s, (const char *)data, (int)(bytes > XO_NET_MOST ? XO_NET_MOST : bytes), 0);
    return n > 0 ? (u32)n : 0u;
}
static u32 s_net_receive(u32 c, void *to, u32 capacity) {
    turn();
    if (!c || c >= 5u || (links[c].state != XO_NET_OPEN && links[c].state != XO_NET_ENDED)) return 0;
    int n = recv(links[c].s, (char *)to, (int)(capacity > XO_NET_MOST ? XO_NET_MOST : capacity), 0);
    if (n == 0) links[c].state = XO_NET_ENDED;
    return n > 0 ? (u32)n : 0u;
}
static void s_net_close(u32 c) {
    turn();
    if (!c || c >= 5u || !links[c].state) return;
    if (links[c].state == XO_NET_OPEN || links[c].state == XO_NET_ENDED) CLOSE(links[c].s);
    links[c].state = 0;
}
static u32 s_net_random(void *to, u32 bytes) {
    turn();
    if (bytes > XO_NET_RANDOM_MOST) return 0;
    for (u32 i = 0; i < bytes; ++i) ((u8 *)to)[i] = (u8)(rand() >> 4);
    return bytes;
}
static u32 s_clock(void) {
    turn();
    return (u32)time(0);
}

/* ---- Version 16: what a game keeps ---- */
static u32 s_game_store(u32 kind, const void *data, u32 bytes) {
    turn();
    char path[1200];
    if (bytes > XO_GAME_STORE_MOST) return 1;
    snprintf(path, sizeof(path), "%s/%s-%s.bin", out, name, kind == XO_GAME_STATE ? "etat" : "pile");
    FILE *f = fopen(path, "wb");
    if (!f) return 1;
    fwrite(data, 1, bytes, f);
    fclose(f);
    return 0;
}
static u32 s_game_fetch(u32 kind, void *to, u32 room) {
    turn();
    char path[1200];
    snprintf(path, sizeof(path), "%s/%s-%s.bin", out, name, kind == XO_GAME_STATE ? "etat" : "pile");
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    u32 size = (u32)ftell(f);
    fseek(f, 0, SEEK_SET);
    u32 got = size <= room ? (u32)fread(to, 1, size, f) : 0u;
    fclose(f);
    return got;
}

/* ---- A crash: where it happened, for "xoa.py run" to name the line (NAME-plantage.txt) ---- */
#ifdef _WIN32
static LONG WINAPI crashed(EXCEPTION_POINTERS *e) {
    DWORD code = e->ExceptionRecord->ExceptionCode;
    HMODULE self = 0;
    if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_INT_DIVIDE_BY_ZERO
        && code != EXCEPTION_ILLEGAL_INSTRUCTION && code != EXCEPTION_PRIV_INSTRUCTION)
        return EXCEPTION_CONTINUE_SEARCH;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCSTR)crashed, &self))
        return EXCEPTION_CONTINUE_SEARCH;
    u8 *base = (u8 *)self;
    u32 image = *(u32 *)(base + *(u32 *)(base + 60) + 24 + 56);     /* SizeOfImage. */
    u8 *at = (u8 *)e->ExceptionRecord->ExceptionAddress;
    if (at < base || at >= base + image) return EXCEPTION_CONTINUE_SEARCH;     /* Not the program's. */
    char path[1200];
    snprintf(path, sizeof(path), "%s/%s-plantage.txt", out, name);
    FILE *f = fopen(path, "w");
    if (f) {
        fprintf(f, "%lx %llx\n", (unsigned long)code, (unsigned long long)(at - base));
        /* What looks like return addresses on the stack, into this library: the callers, nearest first. */
        ULONG_PTR low = 0, high = 0;
        GetCurrentThreadStackLimits(&low, &high);       /* Never past the thread's own stack. */
        unsigned long long *stack = (unsigned long long *)e->ContextRecord->Rsp;
        for (u32 i = 0, found = 0; i < 2048u && found < 12u && (ULONG_PTR)(stack + i + 1) <= high; ++i) {
            u8 *word = (u8 *)stack[i];
            if (word > base + 0x1000 && word < base + image) {
                fprintf(f, "%llx\n", (unsigned long long)(word - base));
                ++found;
            }
        }
        fclose(f);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif

/* ---- What xoa.py (sim.py) calls ---- */
EXPORT void xo_sim_setup(const char *program_folder, const char *out_folder, const char *program_name,
                         const char *opened, u32 w, u32 h) {
    snprintf(folder, sizeof(folder), "%s", program_folder);
    snprintf(out, sizeof(out), "%s", out_folder);
    snprintf(name, sizeof(name), "%s", program_name);
    snprintf(document, sizeof(document), "%s", opened ? opened : "");
    width = w;
    height = h;
    screen = (u32 *)calloc(width * height, 4);
    back = (u32 *)calloc(width * height, 4);
    work = (u32 *)calloc(width * height, 4);
    s_clear();
    pad.connected = 1;
    mouse.x = width / 2u;
    mouse.y = height / 2u;
#ifdef _WIN32
    char crash_file[1200];
    snprintf(crash_file, sizeof(crash_file), "%s/%s-plantage.txt", out, name);
    remove(crash_file);
    AddVectoredExceptionHandler(1, crashed);
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    QueryPerformanceFrequency(&ticks);
    QueryPerformanceCounter(&started);
#else
    gettimeofday(&started, 0);
#endif
    srand((unsigned)time(0));
    char path[1200];
    snprintf(path, sizeof(path), "%s/%s-ecran.txt", out, name);
    log_file = fopen(path, "w");
}

EXPORT u32 xo_sim_run(void) {
    static struct xo_api table;
    table.version = XO_API_VERSION;
    table.columns = TEXT_COLS;
    table.rows = TEXT_ROWS;
    table.clear = s_clear;
    table.locate = s_locate;
    table.color = s_color;
    table.puts = s_puts;
    table.put_dec = s_dec;
    table.put_hex = s_hex;
    table.pad = s_pad;
    table.sleep_ms = s_sleep;
    table.uptime_ms = s_uptime;
    table.file_read = s_file_read;
    table.width = width;
    table.height = height;
    table.gfx_start = s_gfx_start;
    table.gfx_fill = s_fill;
    table.gfx_blit = s_blit;
    table.gfx_text = s_gfx_text;
    table.gfx_present = s_present;
    table.gfx_end = s_gfx_end;
    table.sound_note = s_note;
    table.sound_stop = s_quiet;
    table.image_load = s_image;
    table.save_read = s_save_read;
    table.save_write = s_save_write;
    table.memory_take = s_take;
    table.memory_give = s_give;
    table.g3d_start = s_g3d_start;
    table.g3d_mesh = s_mesh;
    table.g3d_draw = s_draw;
    table.g3d_show = s_show;
    table.g3d_end = s_g3d_end;
    table.tasks = 3;
    table.task_start = s_task_start;
    table.task_done = s_task_done;
    table.task_wait = s_task_wait;
    table.player_pad = s_player_pad;
    table.pad_rumble = s_pad_rumble;
    table.update_begin = s_update_begin;               /* V1.87.0. */
    table.update_part = s_update_part;
    table.update_check = s_update_check;
    table.update_install = s_update_install;
    table.net_ask_open = s_net_ask_open;               /* V1.87.2. */
    table.mouse = s_mouse;
    table.doc_name = s_doc_name;
    table.doc_read = s_doc_read;
    table.sound_pcm = s_pcm;
    table.sound_waiting = s_waiting;
    table.orders = s_orders;
    table.doc_next = s_doc_next;
    table.net_open = s_net_open;
    table.net_state = s_net_state;
    table.net_send = s_net_send;
    table.net_receive = s_net_receive;
    table.net_close = s_net_close;
    table.net_random = s_net_random;
    table.clock_utc = s_clock;
    table.film_show = s_film_show;
    table.game_store = s_game_store;
    table.game_fetch = s_game_fetch;
    table.doc_size_far = s_doc_size_far;                /* V1.40.0. */
    table.doc_read_far = s_doc_read_far;
    memcpy(&api, &table, sizeof(api));
#ifdef _WIN32
    program_thread = GetCurrentThreadId();
#else
    program_thread = pthread_self();
#endif
    if (!setjmp(escape)) {
        result = xo_app_test_entry(&api);
        note("le programme s'est termine");
    } else {
        note("le programme a ete arrete (fenetre fermee)");
    }
    refresh();
    write_sound();
    if (log_file) fclose(log_file);
    log_file = 0;
    finished = 1;
    return result;
}

EXPORT u32 *xo_sim_screen(void) { return screen; }
EXPORT u32 xo_sim_frames(void) { return frames; }
EXPORT u32 xo_sim_finished(void) { return finished; }
EXPORT u32 xo_sim_result(void) { return result; }
EXPORT const char *xo_sim_report(void) { return report; }
EXPORT void xo_sim_stop(void) { stopping = 1; }
EXPORT void xo_sim_pad(u32 buttons, u32 lt, u32 rt, int lx, int ly, int rx, int ry, u32 connected) {
    pad.buttons = buttons;
    pad.lt = lt;
    pad.rt = rt;
    pad.lx = (u32)lx & 0xffffu;
    pad.ly = (u32)ly & 0xffffu;
    pad.rx = (u32)rx & 0xffffu;
    pad.ry = (u32)ry & 0xffffu;
    pad.connected = connected;
}
EXPORT void xo_sim_mouse(u32 buttons, int x, int y, int wheel, u32 there) {
    mouse.buttons = buttons;
    mouse.x = (u32)(x < 0 ? 0 : x >= (int)width ? (int)width - 1 : x);
    mouse.y = (u32)(y < 0 ? 0 : y >= (int)height ? (int)height - 1 : y);
    mouse.wheel += wheel;
    mouse_there = there;
}
/* The screen as a PPM picture (P6), every `step`th point: what the window shows. Returns its length. */
EXPORT u32 xo_sim_ppm(u8 *to, u32 step) {
    if (!step) step = 1;
    u32 w = width / step, h = height / step;
    u32 n = (u32)sprintf((char *)to, "P6\n%u %u\n255\n", w, h);
    for (u32 y = 0; y < h; ++y)
        for (u32 x = 0; x < w; ++x) {
            u32 c = screen[y * step * width + x * step];
            to[n++] = (u8)(c >> 16);
            to[n++] = (u8)(c >> 8);
            to[n++] = (u8)c;
        }
    return n;
}

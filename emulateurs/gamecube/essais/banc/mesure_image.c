/* GC.XOA (GPL-2.0): a private measure of the bench: what showing one picture costs GC.XOA's processor. */
/* Never part of GC.XOA. The whole machine (every file of src) runs DEMO.DOL until its video interface shows a picture, then
 * the work port/GC/main.c does for each picture before film_show (gc_vi_picture, then every row by gc_vi_row in
 * the chip's order put in the chip's tiles, as its to_tiles) is timed on this PC, and the machine's own field
 * (gc_run_frame) too. Usage: mesure_image DEMO.DOL */
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
#include "gc.h"

static struct gc machine;
static u8 mem1[GC_MEM1_BYTES], aram[GC_ARAM_BYTES];
static u32 tiles[736u * 576u], row_a[736], row_b[736];

static double now(void) {
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return (double)t.QuadPart / (double)f.QuadPart;
}

/* As port/GC/main.c's to_tiles. */
static void to_tiles(const struct gc_picture *p, u32 w, u32 h, u32 pitch, u32 rows) {
    for (u32 y = 0; y < rows; y += 2u) {
        u32 *out = tiles + (y / 32u) * pitch * 32u + ((y & 31u) / 2u) * 64u, flip = (y & 8u) ? 32u : 0u;
        u32 has_a = y < h, has_b = y + 1u < h;
        if (has_a) gc_vi_row(&machine, p, y, row_a, GC_RGB_CHIP);
        if (has_b) gc_vi_row(&machine, p, y + 1u, row_b, GC_RGB_CHIP);
        for (u32 x = 0; x < pitch; x += 4u) {
            u32 *o = out + (x / 32u) * 1024u + ((((x & 31u) / 4u) * 8u) ^ flip);
            for (u32 k = 0; k < 4u; ++k) {
                u32 in = x + k < w;
                o[k] = has_a && in ? row_a[x + k] : 0u;
                o[4u + k] = has_b && in ? row_b[x + k] : 0u;
            }
        }
    }
}

int main(int argc, char **argv) {
    static u8 dol[1u << 20];
    struct gc_host host = {0};
    struct gc_picture p;
    FILE *f = argc > 1 ? fopen(argv[1], "rb") : 0;
    size_t n = f ? fread(dol, 1, sizeof(dol), f) : 0;
    double t0, t1, t2;
    u32 sum = 0;
    if (f) fclose(f);
    if (!n) {
        printf("DEMO.DOL absent\n");
        return 1;
    }
    gc_start(&machine, mem1, aram, &host);
    if (gc_boot_dol(&machine, dol, (u32)n) != GC_BOOT_OK) {
        printf("demarrage refuse\n");
        return 1;
    }
    for (u32 i = 0; i < 30u; ++i) gc_run_frame(&machine);
    if (!gc_vi_picture(&machine, &p)) {
        printf("pas d'image\n");
        return 1;
    }
    t0 = now();
    for (u32 i = 0; i < 200u; ++i) {
        gc_vi_picture(&machine, &p);
        to_tiles(&p, p.width, p.height, (p.width + 31u) & ~31u, (p.height + 31u) & ~31u);
        sum += tiles[i * 997u % (736u * 576u)];
    }
    t1 = now();
    for (u32 i = 0; i < 2000u; ++i) gc_run_frame(&machine);
    t2 = now();
    printf("image %ux%u : %.3f ms par image sur ce PC ; demi-image de la demonstration : %.4f ms (%u)\n", p.width,
           p.height, (t1 - t0) * 1000.0 / 200.0, (t2 - t1) * 1000.0 / 2000.0, sum & 1u);
    t0 = now();                                          /* the rows alone (src/vi.c's part) */
    for (u32 i = 0; i < 200u; ++i)
        for (u32 y = 0; y < p.height; ++y) {
            gc_vi_row(&machine, &p, y, row_a, GC_RGB_CHIP);
            sum += row_a[y & 511u];
        }
    t1 = now();
    printf("dont les lignes seules (gc_vi_row) : %.3f ms par image (%u)\n", (t1 - t0) * 1000.0 / 200.0, sum & 1u);
    return 0;
}

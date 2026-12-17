/* XNES 1.1: a game's state kept and taken up again gives the very same machine (PC test).
 *   zig cc -std=c11 -O2 -Wall -Wextra -Werror -I <XenonOS>/include tests/test_state.c XNES/nes.c XNES/state.c -o test_state
 *   ./test_state USB/GAME.NES */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../XNES/nes.h"
#include "../XNES/state.h"

static Nes a, b;
static u8 kept[XNES_STATE_MOST];

static int load(Nes *n, const char *path) {
    FILE *f = fopen(path, "rb");
    u8 h[16];
    if (!f || fread(h, 1, 16, f) != 16 || !nes_header(n, h)) return 0;
    if (h[6] & 4) fseek(f, 512, SEEK_CUR);
    if (fread(n->prg, 1, n->prgsize, f) != n->prgsize) return 0;
    if (!n->chr_ram && fread(n->chr, 1, n->chrsize, f) != n->chrsize) return 0;
    fclose(f);
    nes_reset(n);
    return 1;
}

static unsigned picture(const Nes *n) {
    unsigned h = 2166136261u;
    for (unsigned i = 0; i < 256u * 240u; ++i) h = (h ^ n->pixels[i]) * 16777619u;
    return h;
}

int main(int argc, char **argv) {
    if (argc < 2 || !load(&a, argv[1])) {
        puts("no ROM");
        return 1;
    }
    for (int f = 0; f < 120; ++f) {
        a.pad[0] = (u8)(f & 0x90);
        nes_frame(&a);
    }
    u32 bytes = nes_state_save(&a, kept, sizeof(kept));
    if (!bytes || bytes > XNES_STATE_MOST) {
        puts("FAIL: not saved");
        return 1;
    }
    for (int f = 0; f < 60; ++f) {
        a.pad[0] = (u8)(f & 0x41);
        nes_frame(&a);
    }
    unsigned after = picture(&a);
    if (!load(&b, argv[1]) || !nes_state_load(&b, kept, bytes)) {
        puts("FAIL: not taken up");
        return 1;
    }
    for (int f = 0; f < 60; ++f) {
        b.pad[0] = (u8)(f & 0x41);
        nes_frame(&b);
    }
    if (picture(&b) != after || memcmp(b.ram, a.ram, sizeof(a.ram)) || b.pc != a.pc) {
        puts("FAIL: not the same machine");
        return 1;
    }
    /* Refused: a state cut short, one of another game, one of another build. */
    if (nes_state_load(&b, kept, bytes - 1)) { puts("FAIL: cut short"); return 1; }
    kept[8] ^= 1;
    if (nes_state_load(&b, kept, bytes)) { puts("FAIL: another game"); return 1; }
    kept[8] ^= 1;
    kept[4] ^= 1;
    if (nes_state_load(&b, kept, bytes)) { puts("FAIL: another build"); return 1; }
    kept[4] ^= 1;
    if (!nes_state_load(&b, kept, bytes)) { puts("FAIL: the right one refused"); return 1; }
    printf("OK: %u bytes, the same picture after 60 frames\n", (unsigned)bytes);
    return 0;
}

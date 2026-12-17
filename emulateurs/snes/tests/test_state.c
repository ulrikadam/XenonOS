/* XSNES 0.6: a game's state kept and taken up again gives the very same machine (PC test).
 *   zig cc -std=c11 -O2 -Wall -Wextra -Werror -I <XenonOS>/include tests/test_state.c XSNES/snes.c XSNES/apu.c XSNES/state.c -o test_state
 *   ./test_state USB/GAME.SFC */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../XSNES/snes.h"
#include "../XSNES/state.h"

static Snes a, b;
static u8 rom[4194304 + 512];
static u8 kept[XSNES_STATE_MOST];

static unsigned picture(const Snes *n) {
    unsigned h = 2166136261u;
    for (unsigned i = 0; i < 256u * 239u; ++i) h = (h ^ n->pixels[i]) * 16777619u;
    return h;
}

int main(int argc, char **argv) {
    FILE *f = argc > 1 ? fopen(argv[1], "rb") : 0;
    u32 size = f ? (u32)fread(rom, 1, sizeof(rom), f) : 0;
    if (f) fclose(f);
    if (!size || !snes_load(&a, rom, size)) {
        puts("no ROM");
        return 1;
    }
    for (int i = 0; i < 120; ++i) {
        a.pad[0] = (u16)((i & 16) ? 0x100 : 0);
        snes_frame(&a);
    }
    u32 bytes = snes_state_save(&a, kept, sizeof(kept));
    if (!bytes) {
        puts("FAIL: not saved");
        return 1;
    }
    for (int i = 0; i < 60; ++i) {
        a.pad[0] = (u16)((i & 8) ? 0x200 : 0);
        snes_frame(&a);
    }
    unsigned after = picture(&a);
    if (!snes_load(&b, rom, size) || !snes_state_load(&b, kept, bytes)) {
        puts("FAIL: not taken up");
        return 1;
    }
    for (int i = 0; i < 60; ++i) {
        b.pad[0] = (u16)((i & 8) ? 0x200 : 0);
        snes_frame(&b);
    }
    if (picture(&b) != after || memcmp(b.ram, a.ram, sizeof(a.ram)) || b.pc != a.pc) {
        puts("FAIL: not the same machine");
        return 1;
    }
    if (snes_state_load(&b, kept, bytes - 1)) { puts("FAIL: cut short"); return 1; }
    kept[8] ^= 1;
    if (snes_state_load(&b, kept, bytes)) { puts("FAIL: another game"); return 1; }
    kept[8] ^= 1;
    if (!snes_state_load(&b, kept, bytes)) { puts("FAIL: the right one refused"); return 1; }
    printf("OK: %u bytes, the same picture after 60 frames\n", (unsigned)bytes);
    return 0;
}

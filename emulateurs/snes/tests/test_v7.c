/* XSNES 0.7: Vblank and its NMI as the console times them (PC test, a made-up ROM).
 *   zig cc -std=c11 -O2 -Wall -Wextra -I <XenonOS>/include tests/test_v7.c XSNES/apu.c -o test_v7
 * - the NMI begins at line 225 (the picture is lines 1 to 224);
 * - an NMI is taken once the instruction in progress is done;
 * - enabling NMI in $4200 gives one only while the flag of $4210 is still up;
 * - a LoROM header whose checksum is wrong loses to a HiROM one that is right. */
#include <stdio.h>
#include <assert.h>
#include <string.h>
#include "../XSNES/snes.c"
static Snes n;
static u8 rom[65536];
int main(void) {
    /* Emulation mode. Main: LDA #$80, STA $4200, then BRA -2. NMI at $8100: LDA $2137, LDA $213D, STA $12, LDA $213D, RTI. */
    static const u8 main_code[] = {0xa9, 0x80, 0x8d, 0x00, 0x42, 0x80, 0xfe};
    static const u8 nmi_code[] = {0xad, 0x37, 0x21, 0xad, 0x3d, 0x21, 0x85, 0x12, 0xad, 0x3d, 0x21, 0x40};
    memcpy(rom, main_code, sizeof main_code);
    memcpy(rom + 0x100, nmi_code, sizeof nmi_code);
    rom[0x7ffc] = 0x00; rom[0x7ffd] = 0x80; rom[0x7ffa] = 0x00; rom[0x7ffb] = 0x81;
    assert(snes_load(&n, rom, 32768) && !n.hirom);
    snes_frame(&n); snes_frame(&n);
    assert(n.ram[0x12] == 225);
    /* The NMI after the instruction in progress. */
    n.pc = 0x8005; n.nmi = 2;
    snes_step(&n);
    assert(n.pc == 0x8005 && n.nmi == 1);
    snes_step(&n);
    assert(n.pc == 0x8100 && !n.nmi);
    /* $4200: no NMI once $4210 was read, one while its flag is up. */
    write8(&n, 0x4200, 0); n.nmi = 0; n.io[0xf0] = 128;
    read8(&n, 0x4210);
    write8(&n, 0x4200, 0x80);
    assert(!n.nmi);
    write8(&n, 0x4200, 0); n.io[0xf0] = 128;
    write8(&n, 0x4200, 0x80);
    assert(n.nmi == 2);
    /* Header: both look right, only the HiROM one has its checksum and complement. */
    memset(rom, 0, sizeof rom);
    rom[0x7fd5] = 0x20; rom[0x7ffd] = 0x80;
    rom[0xffd5] = 0x21; rom[0xfffd] = 0x80; rom[0xffdc] = 0x34; rom[0xffdd] = 0x12; rom[0xffde] = 0xcb; rom[0xffdf] = 0xed;
    memset(&n, 0, sizeof n);
    assert(snes_load(&n, rom, 65536) && n.hirom);
    puts("PASS: NMI at line 225, after the instruction in progress, $4200 and the flag of $4210, header by its checksum");
    return 0;
}

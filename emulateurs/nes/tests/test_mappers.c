/* XNES 1.2: the mappers added (30, 32, 37, 69, 118, 119, 144, 232) on made-up cartridges (PC test, no game).
 *   zig cc -std=c11 -O2 -Wall -Wextra -I <XenonOS>/include tests/test_mappers.c XNES/state.c -o test_mappers
 * Each 8 KiB of PRG holds its own number, each 1 KiB of CHR ROM its own number. */
#include <stdio.h>
#include <assert.h>
#include <string.h>
#include "../XNES/nes.c"
#include "../XNES/state.h"
static Nes n;
static u8 kept[XNES_STATE_MOST];
static void init(u32 mapper, u32 prg16, u32 chr8, u8 flags6) {
    memset(&n, 0, sizeof n);
    u8 h[16] = {'N', 'E', 'S', 26, (u8)prg16, (u8)chr8, 0, 0};
    h[6] = (u8)(((mapper & 15) << 4) | flags6);
    h[7] = mapper & 240;
    assert(nes_header(&n, h));
    for (u32 i = 0; i < n.prgsize; i++) n.prg[i] = (u8)(i / 8192);
    if (!n.chr_ram) for (u32 i = 0; i < n.chrsize; i++) n.chr[i] = (u8)(i / 1024);
    nes_reset(&n);
}
static void setmmc3(u8 reg, u8 v) { wr(&n, 0x8000, reg); wr(&n, 0x8001, v); }
static void fme7(u8 cmd, u8 v) { wr(&n, 0x8000, cmd); wr(&n, 0xa000, v); }
int main(void) {
    /* 30, UNROM 512: 32 KiB of CHR RAM in 4 banks, one screen chosen by bit 7, flashable board (no conflicts). */
    init(30, 8, 0, 8 | 2);
    assert(n.chrsize == 32768 && n.chr_ram && n.mirror == 3);
    wr(&n, 0xc000, 0xa3);
    assert(rd(&n, 0x8000) == 6 && rd(&n, 0xc000) == 14 && n.mirror == 4);
    pw(&n, 0x0005, 0x77);
    assert(n.chr[8192 + 5] == 0x77 && pr(&n, 0x0005) == 0x77);
    u32 bytes = nes_state_save(&n, kept, sizeof kept);
    n.chr[8192 + 5] = 0;
    assert(bytes && nes_state_load(&n, kept, bytes) && n.chr[8192 + 5] == 0x77);
    /* 32, Irem G-101. */
    init(32, 8, 8, 0);
    wr(&n, 0x8000, 5); wr(&n, 0xa000, 6);
    assert(rd(&n, 0x8000) == 5 && rd(&n, 0xa000) == 6 && rd(&n, 0xc000) == 14 && rd(&n, 0xe000) == 15);
    wr(&n, 0x9000, 3);
    assert(rd(&n, 0x8000) == 14 && rd(&n, 0xc000) == 5 && n.mirror == 0);
    wr(&n, 0xb003, 9);
    assert(pr(&n, 0x0c00) == 9);
    /* 37, MMC3 with an outer bank at $6000. */
    init(37, 16, 32, 0);
    wr(&n, 0xa001, 0x80);
    setmmc3(6, 2);
    assert(rd(&n, 0x8000) == 2 && rd(&n, 0xe000) == 7);
    wr(&n, 0x6000, 3);
    assert(rd(&n, 0x8000) == 10 && rd(&n, 0xe000) == 15);
    wr(&n, 0x6000, 4);
    setmmc3(2, 5);
    assert(rd(&n, 0x8000) == 18 && rd(&n, 0xe000) == 31 && pr(&n, 0x1000) == 133);
    /* 69, Sunsoft FME-7: banks, $6000 as ROM or RAM, mirroring, the counter's IRQ. */
    init(69, 16, 32, 0);
    fme7(9, 5); fme7(10, 6); fme7(11, 7);
    assert(rd(&n, 0x8000) == 5 && rd(&n, 0xa000) == 6 && rd(&n, 0xc000) == 7 && rd(&n, 0xe000) == 31);
    fme7(8, 3);
    assert(rd(&n, 0x6000) == 3);
    fme7(8, 0xc0);
    wr(&n, 0x6000, 42);
    assert(rd(&n, 0x6000) == 42);
    fme7(8, 0x40);
    assert(rd(&n, 0x6000) == 0);
    fme7(0, 7); fme7(7, 200);
    assert(pr(&n, 0) == 7 && pr(&n, 0x1c00) == 200);
    fme7(12, 1);
    assert(n.mirror == 0);
    fme7(14, 10); fme7(15, 0); fme7(13, 0x81);
    tick(&n, 10);
    assert(!n.irqrequest);
    tick(&n, 1);
    assert(n.irqrequest);
    fme7(13, 0);
    assert(!n.irqrequest);
    /* 118, TxSROM: the nametables from bit 7 of the CHR banks, $A000 does nothing. */
    init(118, 8, 16, 0);
    setmmc3(0, 0x80); setmmc3(1, 0x00);
    assert(na(&n, 0x2000) == 1024 && na(&n, 0x2400) == 1024 + 0 && na(&n, 0x2800) == 0 && na(&n, 0x2c05) == 5);
    setmmc3(0x82, 0x80); setmmc3(0x83, 0); setmmc3(0x84, 0x80); setmmc3(0x85, 0);
    assert(na(&n, 0x2000) == 1024 && na(&n, 0x2400) == 0 && na(&n, 0x2800) == 1024 && na(&n, 0x2c00) == 0);
    /* 119, TQROM: bit 6 of a CHR bank takes the 8 KiB of RAM instead of the ROM. */
    init(119, 8, 8, 0);
    assert(n.chrram_at == 65536 && n.chrram_size == 8192);
    setmmc3(2, 0x41); setmmc3(3, 5);
    pw(&n, 0x1000, 0x99); pw(&n, 0x1400, 1);
    assert(pr(&n, 0x1000) == 0x99 && n.chr[65536 + 1024] == 0x99 && pr(&n, 0x1400) == 5);
    bytes = nes_state_save(&n, kept, sizeof kept);
    n.chr[65536 + 1024] = 0;
    assert(bytes && nes_state_load(&n, kept, bytes) && pr(&n, 0x1000) == 0x99);
    /* 144: mapper 11 where the ROM gives bit 0 of the value written. */
    init(144, 8, 8, 0);
    n.prg[0] = 0x31;
    wr(&n, 0x8000, 0x30);
    assert(n.bank == 1 && n.chrbank == 3 && rd(&n, 0x8001) == 4 && pr(&n, 0) == 24);
    /* 232, Camerica Quattro: an outer 64 KiB and an inner 16 KiB. */
    init(232, 8, 0, 0);
    wr(&n, 0x8000, 0x08); wr(&n, 0xc000, 2);
    assert(rd(&n, 0x8000) == 12 && rd(&n, 0xc000) == 14);
    /* "Mapper 0" headers with too much PRG: MMC1 with CHR ROM, else UxROM, or AxROM when each 32 KiB has the vectors. */
    init(0, 8, 2, 0);
    assert(n.mapper == 1 && n.guessed);
    init(0, 8, 0, 0);
    assert(n.mapper == 2);
    n.prg[0x7ffc] = 0x22; n.prg[0x7ffd] = 0xff; n.prg[n.prgsize - 4] = 0x22; n.prg[n.prgsize - 3] = 0xff;
    nes_reset(&n);
    assert(n.mapper == 7);
    init(0, 2, 1, 0);
    assert(n.mapper == 0 && !n.guessed);
    /* 1.2: the NMI waits for the end of the next instruction (here a NOP at $0000). */
    init(0, 2, 1, 0);
    n.pc = 0; n.ram[0] = 0xea; n.p = I | U; n.nmi = 2;
    nes_step(&n);
    assert(n.pc == 1 && n.nmi == 1);
    nes_step(&n);
    assert(n.pc == (rd(&n, 0xfffa) | (rd(&n, 0xfffb) << 8)) && !n.nmi);
    puts("PASS: mappers 30, 32, 37, 69, 118, 119, 144 and 232, CHR RAM kept in the state, wrong headers, NMI timing");
    return 0;
}

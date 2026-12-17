/* XSNES 0.7: the SPC700's boot protocol as games use it (PC test, no game needed).
 *   zig cc -std=c11 -O2 -Wall -Wextra -I <XenonOS>/include tests/test_ipl.c XSNES/apu.c -o test_ipl
 * The main processor's side is played here: blocks sent with 16-bit writes (port 0 then port 1 at the same
 * moment) and with 8-bit writes (data first), the jump, and a sound program that jumps back to $FFC0 to take
 * a second program. */
#include <stdio.h>
#include <string.h>
#include "../XSNES/apu.h"
typedef unsigned short u16;

static Apu a;
static int failed;

static void check(int ok, const char *what) {
    if (!ok) { printf("FAIL: %s\n", what); failed = 1; }
}

static int wait_port(u32 port, u8 v) {
    for (u32 k = 0; k < 20000u; ++k) {
        if (a.out[port] == v) return 1;
        apu_run(&a, 8);
    }
    return 0;
}

/* 16-bit write to $2140: the low byte reaches port 0 before the high byte reaches port 1. */
static void write16(u8 index, u8 data) { apu_port(&a, 0, index); apu_port(&a, 1, data); }

static u8 send(u16 at, const u8 *bytes, u32 count, u8 kick, int first, int wide) {
    apu_port(&a, 2, (u8)at); apu_port(&a, 3, (u8)(at >> 8));
    if (wide) write16(first ? 0xcc : kick, 1); else { apu_port(&a, 1, 1); apu_port(&a, 0, first ? 0xcc : kick); }
    check(wait_port(0, first ? 0xcc : kick), "the block's start is not echoed");
    for (u32 i = 0; i < count; ++i) {
        if (wide) write16((u8)i, bytes[i]); else { apu_port(&a, 1, bytes[i]); apu_port(&a, 0, (u8)i); }
        if (!wait_port(0, (u8)i)) { check(0, "a byte is not echoed"); return 0; }
    }
    u8 next = (u8)(count + 1);
    return next ? next : 1;
}

static u8 jump(u16 at, u8 kick) {
    apu_port(&a, 2, (u8)at); apu_port(&a, 3, (u8)(at >> 8));
    write16(kick, 0);
    check(wait_port(0, kick), "the jump is not echoed");
    return kick;
}

int main(void) {
    static u8 big[600];
    for (u32 i = 0; i < sizeof big; ++i) big[i] = (u8)(i * 7u + 3u);
    /* At $0600: MOV $F5,#$5A ; MOV $F6,A ; MOV $F7,X ; MOV $F1,#$B0 ; JMP $FFC0 (back to the boot program). */
    static const u8 back[] = {0x8f, 0x5a, 0xf5, 0xc4, 0xf6, 0xd8, 0xf7, 0x8f, 0xb0, 0xf1, 0x5f, 0xc0, 0xff};
    /* At $0700: MOV $F6,#$42 ; MOV $F1,#$B0 ; MOV X,#0 ; JMP [$FFFE+X]: back to the boot program through its
       reset vector, as some games do (0.7). */
    static const u8 second[] = {0x8f, 0x42, 0xf6, 0x8f, 0xb0, 0xf1, 0xcd, 0x00, 0x1f, 0xfe, 0xff};
    /* At $0800: MOV A,#$42 ; MOV $F4,A ; BRA -2 (a third program, after that). */
    static const u8 third[] = {0xe8, 0x42, 0xc4, 0xf4, 0x2f, 0xfe};

    apu_reset(&a);
    check(a.out[0] == 0xaa && a.out[1] == 0xbb, "no $AA/$BB at reset");
    u8 kick = send(0x0200, big, sizeof big, 0, 1, 1);
    check(!memcmp(a.ram + 0x200, big, sizeof big), "the 16-bit upload is wrong");
    kick = send(0x0600, back, sizeof back, kick, 0, 0);
    check(!memcmp(a.ram + 0x600, back, sizeof back), "the 8-bit upload is wrong");
    jump(0x0600, kick);
    check(wait_port(1, 0x5a), "the program sent did not run");
    check(a.out[2] == 0 && a.out[3] == 0 && a.s == 0xef, "A, X or SP not as the boot program leaves them");
    check(wait_port(0, 0xaa) && a.out[1] == 0xbb, "no $AA/$BB after a jump back to $FFC0");
    check(!memcmp(a.ram + 0x200, big, sizeof big), "memory above $00EF cleared by the boot program");
    kick = send(0x0700, second, sizeof second, 0, 1, 1);
    jump(0x0700, kick);
    check(wait_port(2, 0x42), "the second program did not run");
    check(wait_port(0, 0xaa) && a.out[1] == 0xbb, "no $AA/$BB after JMP [$FFFE+X]");
    kick = send(0x0800, third, sizeof third, 0, 1, 1);
    jump(0x0800, kick);
    check(wait_port(0, 0x42), "the third program did not run");
    check(!a.halt, "the SPC700 stopped");
    if (failed) return 1;
    puts("PASS: IPL protocol with 16-bit and 8-bit writes, jump, back by JMP $FFC0 and by JMP [$FFFE+X], new uploads");
    return 0;
}

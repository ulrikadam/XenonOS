/* Original XenonOS: memory copied and filled eight bytes at a time; see
 * include/wide.h and docs/COEURS.md. Called from 32-bit code, in real mode
 * or translated: "ld" and "std" move whole 64-bit registers in that mode
 * too, and addresses stay 32 bits wide. Only r0 and r3 to r12 and CTR are
 * changed, which a function may do. The C code around them only keeps the
 * low half of a register, which is all it ever uses; an interrupt puts
 * every register back whole (cpu.S). Ordinary memory only, never a device.
 * tests/test_wide.py follows these instructions one by one.
 */
.section .text.wide,"ax",@progbits

/* void xo_wide_copy(volatile u32 *to, const u32 *from, u32 blocks)
 * Blocks of 128 bytes; both addresses are multiples of 8. */
.globl xo_wide_copy
.type xo_wide_copy,@function
xo_wide_copy:
    cmplwi 5, 0
    beqlr
    mtctr 5
1:
    ld 0, 0(4)
    ld 6, 8(4)
    ld 7, 16(4)
    ld 8, 24(4)
    ld 9, 32(4)
    ld 10, 40(4)
    ld 11, 48(4)
    ld 12, 56(4)
    std 0, 0(3)
    std 6, 8(3)
    std 7, 16(3)
    std 8, 24(3)
    std 9, 32(3)
    std 10, 40(3)
    std 11, 48(3)
    std 12, 56(3)
    ld 0, 64(4)
    ld 6, 72(4)
    ld 7, 80(4)
    ld 8, 88(4)
    ld 9, 96(4)
    ld 10, 104(4)
    ld 11, 112(4)
    ld 12, 120(4)
    std 0, 64(3)
    std 6, 72(3)
    std 7, 80(3)
    std 8, 88(3)
    std 9, 96(3)
    std 10, 104(3)
    std 11, 112(3)
    std 12, 120(3)
    addi 4, 4, 128
    addi 3, 3, 128
    bdnz 1b
    blr
.size xo_wide_copy, .-xo_wide_copy

/* void xo_wide_fill(volatile u32 *to, u32 blocks, u32 value) */
.globl xo_wide_fill
.type xo_wide_fill,@function
xo_wide_fill:
    cmplwi 4, 0
    beqlr
    mtctr 4
    rldimi 5, 5, 32, 0          /* The value in both halves. */
1:
    std 5, 0(3)
    std 5, 8(3)
    std 5, 16(3)
    std 5, 24(3)
    std 5, 32(3)
    std 5, 40(3)
    std 5, 48(3)
    std 5, 56(3)
    std 5, 64(3)
    std 5, 72(3)
    std 5, 80(3)
    std 5, 88(3)
    std 5, 96(3)
    std 5, 104(3)
    std 5, 112(3)
    std 5, 120(3)
    addi 3, 3, 128
    bdnz 1b
    blr
.size xo_wide_fill, .-xo_wide_fill
.section .note.GNU-stack,"",@progbits

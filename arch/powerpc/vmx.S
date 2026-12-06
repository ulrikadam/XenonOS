/* Original XenonOS (V1.9.0, M138): memory copied and filled sixteen bytes
 * at a time with the processor's vector unit; see include/wide.h and
 * docs/COEURS.md. Called from 32-bit code like wide.S: addresses stay 32
 * bits wide. Only r0, r3 to r12, CTR, CR0 and the vector registers v0 to v7
 * are changed, which a function may change (v0 to v19 are the vector ABI's
 * volatile ones); the kernel's C code is built without vectors, and an
 * interrupt touches none. A thread whose vector unit is off (MSR[VEC],
 * 0x02000000, set at start by start.S as libxenon sets it) goes the 64-bit
 * way instead (wide.S), with the same arguments. Ordinary memory only,
 * never a device. tests/test_v190.py follows these instructions one by one.
 */
.section .text.vmx,"ax",@progbits

/* void xo_vmx_copy(volatile u32 *to, const u32 *from, u32 blocks)
 * Blocks of 128 bytes; both addresses are multiples of 16. */
.globl xo_vmx_copy
.type xo_vmx_copy,@function
xo_vmx_copy:
    cmplwi 5, 0
    beqlr
    mfmsr 0
    andis. 0, 0, 0x0200
    bne 1f
    b xo_wide_copy              /* No vectors on this thread. */
1:
    mtctr 5
    li 6, 16
    li 7, 32
    li 8, 48
    li 9, 64
    li 10, 80
    li 11, 96
    li 12, 112
2:
    lvx 0, 0, 4
    lvx 1, 6, 4
    lvx 2, 7, 4
    lvx 3, 8, 4
    lvx 4, 9, 4
    lvx 5, 10, 4
    lvx 6, 11, 4
    lvx 7, 12, 4
    stvx 0, 0, 3
    stvx 1, 6, 3
    stvx 2, 7, 3
    stvx 3, 8, 3
    stvx 4, 9, 3
    stvx 5, 10, 3
    stvx 6, 11, 3
    stvx 7, 12, 3
    addi 4, 4, 128
    addi 3, 3, 128
    bdnz 2b
    blr
.size xo_vmx_copy, .-xo_vmx_copy

/* void xo_vmx_fill(volatile u32 *to, u32 blocks, u32 value)
 * The value reaches a vector through four words of the function's own
 * frame: sixteen bytes on a multiple of 16, above its first two words. */
.globl xo_vmx_fill
.type xo_vmx_fill,@function
xo_vmx_fill:
    cmplwi 4, 0
    beqlr
    mfmsr 0
    andis. 0, 0, 0x0200
    bne 1f
    b xo_wide_fill              /* No vectors on this thread. */
1:
    stwu 1, -48(1)
    addi 6, 1, 31
    rlwinm 6, 6, 0, 0, 27       /* Rounded down to a multiple of 16: from r1 + 16 to r1 + 44 at most. */
    stw 5, 0(6)
    stw 5, 4(6)
    stw 5, 8(6)
    stw 5, 12(6)
    lvx 0, 0, 6
    addi 1, 1, 48
    mtctr 4
    li 6, 16
    li 7, 32
    li 8, 48
    li 9, 64
    li 10, 80
    li 11, 96
    li 12, 112
2:
    stvx 0, 0, 3
    stvx 0, 6, 3
    stvx 0, 7, 3
    stvx 0, 8, 3
    stvx 0, 9, 3
    stvx 0, 10, 3
    stvx 0, 11, 3
    stvx 0, 12, 3
    addi 3, 3, 128
    bdnz 2b
    blr
.size xo_vmx_fill, .-xo_vmx_fill

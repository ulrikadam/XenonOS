/* GC.XOA (GPL-2.0): the demonstration's paired singles, as words, since LLVM does not know the Gekko's. */
/* paired_singles(a, b, c, out): with GQR1 set to unsigned bytes (load and store, scale 0), the two bytes at a,
 * b and c are loaded as pairs (psq_l ..., 0, 1), out = merge10(a * b + c) stored as two bytes: for a = (10, 20),
 * b = (3, 4), c = (1, 2), out = (82, 31). Each .long was computed with essais/ppc.py's encode() from the text
 * beside it, and essais/essai_banc.py checks them again. */
        .text
        .globl paired_singles
        .p2align 2
paired_singles:
        lis %r7, 0x0004                 /* GQR1 = 0x00040004: loads and stores of unsigned bytes. */
        ori %r7, %r7, 0x0004
        mtspr 913, %r7
        isync
        .long 0xE0231000                /* psq_l f1, 0(r3), 0, 1 */
        .long 0xE0441000                /* psq_l f2, 0(r4), 0, 1 */
        .long 0xE0651000                /* psq_l f3, 0(r5), 0, 1 */
        .long 0x108118BA                /* ps_madd f4, f1, f2, f3 */
        .long 0x10A424A0                /* ps_merge10 f5, f4, f4 */
        .long 0xF0A61000                /* psq_st f5, 0(r6), 0, 1 */
        blr

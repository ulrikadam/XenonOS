/* GC.XOA (GPL-2.0): the start of the trials' C programs for the Gekko: stack, small data, BSS, FP, main. */
/* Linked first by essais/ppc.py (cc), whose linker script gives _stack_top (a 64 KiB stack after the BSS),
 * __bss_start and __bss_end (both word aligned) and the small data's bases. No C library: main is called once;
 * if it returns, the processor waits here on a branch to itself. */
        .section .text.crt0, "ax"
        .globl _start
        .weak _SDA_BASE_
        .weak _SDA2_BASE_
_start:
        lis %r1, _stack_top@ha          /* The stack: 16 bytes below its top, with an empty back chain. */
        addi %r1, %r1, _stack_top@l
        li %r0, 0
        stwu %r0, -16(%r1)
        lis %r2, _SDA2_BASE_@ha         /* The small data (0 when the script gives none). */
        addi %r2, %r2, _SDA2_BASE_@l
        lis %r13, _SDA_BASE_@ha
        addi %r13, %r13, _SDA_BASE_@l
        lis %r3, __bss_start@ha         /* The BSS emptied, a word at a time. */
        addi %r3, %r3, __bss_start@l
        lis %r4, __bss_end@ha
        addi %r4, %r4, __bss_end@l
        li %r0, 0
1:      cmplw %r3, %r4
        bge 2f
        stw %r0, 0(%r3)
        addi %r3, %r3, 4
        b 1b
2:      mfmsr %r3                       /* The floating point allowed (MSR[FP]). */
        ori %r3, %r3, 0x2000
        mtmsr %r3
        isync
        bl main
3:      b 3b
